// package.cpp: the commands that fetch a project's libraries (see
// package.h): where a file:// URL's archive is, fetching a library's files,
// rig fetch, and rig get, with how it names a library and edits a lock.

#include "package.h"

#include "cache.h"
#include "load.h"
#include "os.h"

// The value of hex digit `c`, of either case; -1 when it isn't one: a
// file:// URL's %XX escapes.
static int package_hex_digit(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Whether `s` starts with `prefix`: a URL with its scheme, file:// or
// https://.
static bool package_starts_with(String s, const char *prefix) {
    String p = str(prefix);
    return s.count >= p.count && string_eq(string_slice(s, 0, p.count), p);
}

// The directory the file:// URL `url` names, in the arena, as it's
// written, relative or absolute (file_url_archive): its escapes decoded,
// and on Windows without the '/' that file:/// puts before a drive. False
// with *why as file_url_archive says it.
static bool file_url_path(Arena *a, String url, String *directory_path, String *why) {
    String shown = load_shown_name(a, url);
    if (!package_starts_with(url, "file://")) {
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
            int high = i + 2 < rest.count ? package_hex_digit(rest.data[i + 1]) : -1;
            int low = i + 2 < rest.count ? package_hex_digit(rest.data[i + 2]) : -1;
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
    // On Windows, a path that starts with two separators is a share on a
    // server, \\server\share, reached over the network (where Windows may
    // send the user's credentials to whoever answers), or a device's,
    // \\.\pipe\x or \\?\...: a committed lock must not reach either, so
    // only a drive's path or one relative to the project is read. On Linux
    // "//x" is "/x".
    if (HOST_IS_WINDOWS && path.count >= 2 && is_separator(path.data[0], true) && is_separator(path.data[1], true)) {
        *why = string_printf(a,
                             "'" STR_FMT "' names a network share or a device; rig reads file:// archives only "
                             "from local directories",
                             STR_ARG(shown));
        return false;
    }
    *directory_path = path;
    return true;
}

bool file_url_archive(Arena *a, String project_directory, String url, String tag, String *archive, String *why) {
    String path = {};
    if (!file_url_path(a, url, &path, why)) return false;
    String file = string_printf(a, STR_FMT "/" STR_FMT ".tar.gz", STR_ARG(path), STR_ARG(tag));
    *archive = path_absolute(a, project_directory, file, HOST_IS_WINDOWS);
    return true;
}

bool fetch_files(Arena *a, String project_directory, String url, String tag, Array<Archive_File> *files,
                 String *source, String *why) {
    *source = {};
    // #254 fetches these; until then they're read and kept, never fetched.
    if (package_starts_with(url, "https://")) {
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

// Adds the bytes of `s` to *out.
static void package_append(Array<u8> *out, String s) {
    for (s64 i = 0; i < s.count; i++) array_add(out, s.data[i]);
}

// One line of a lock that lock_set_dependency writes again: kept as it is,
// or a dependency line's place, which the sorted lines take in turn.
struct Lock_Line {
    String text;      // without its line break
    String ending;    // "\n", "\r\n", or empty for a last line with none
    bool dependency;  // a dependency line's place
};

// A dependency line's words, as lock_set_dependency writes them.
struct Lock_Words {
    String name, url, tag, checksum;
    String via;  // the names after via, joined by ','; empty for a line without one
};

// Orders dependency lines by their names' bytes, as rig get writes them.
static int compare_lock_words(const void *x, const void *y) {
    String a = ((const Lock_Words *)x)->name, b = ((const Lock_Words *)y)->name;
    s64 n = a.count < b.count ? a.count : b.count;
    int c = n ? memcmp(a.data, b.data, (size_t)n) : 0;
    if (c) return c;
    return a.count < b.count ? -1 : a.count > b.count ? 1 : 0;
}

// The places `s` takes in a column: its UTF-8 characters, not its bytes,
// so a URL holding ã, two bytes, lines up with the others as an editor
// shows them. A byte that isn't 10xxxxxx starts a character.
static s64 lock_width(String s) {
    s64 width = 0;
    for (s64 i = 0; i < s.count; i++) width += (s.data[i] & 0xC0) != 0x80;
    return width;
}

// Adds `s` to *out as a column `width` places wide (lock_width), then the
// two spaces between columns.
static void lock_column(Array<u8> *out, String s, s64 width) {
    package_append(out, s);
    for (s64 i = lock_width(s); i < width + 2; i++) array_add(out, (u8)' ');
}

String lock_set_dependency(Arena *a, String text, const Lock_Dependency *dependency) {
    // The line asked for, its via names joined.
    Array<u8> joined = {};
    for (s64 i = 0; i < dependency->via.count; i++) {
        if (i) array_add(&joined, (u8)',');
        package_append(&joined, dependency->via.data[i]);
    }
    Lock_Words asked = {dependency->name, dependency->url, dependency->tag, dependency->checksum,
                        string_copy(a, {joined.data, joined.count})};
    array_free(&joined);

    String bom = {};
    if (text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0) {
        bom = string_slice(text, 0, 3);
        text = string_slice(text, 3, text.count - 3);
    }
    // The lines, read as project_read_lock reads them: the first that
    // isn't blank or a comment is the format line, a module line may come
    // right after it, and every other line of a dependency's words is a
    // dependency's. Any other line, which a lock project_read_lock accepts
    // hasn't, is kept as it is too, never written as a dependency's.
    Array<Lock_Line> lines = {};
    Array<Lock_Words> entries = {};
    s64 format_at = -1, module_at = -1, last_dependency_at = -1;
    bool after_format = false, replaced = false;
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        Lock_Line line = {string_slice(text, start, end - start), {}, false};
        if (end < text.count) {
            bool crlf = line.text.count > 0 && line.text.data[line.text.count - 1] == '\r';
            if (crlf) line.text.count--;
            line.ending = str(crlf ? "\r\n" : "\n");
        }
        start = end + 1;
        String words[6] = {};
        s64 n = lock_words(line.text, words, 6);
        bool skipped = n == 0 || words[0].data[0] == '#';
        bool dependency_shape = n == 4 || (n == 6 && string_eq(words[4], str("via")));
        if (skipped) {
            // a blank line or a comment
        } else if (format_at < 0) {
            format_at = lines.count;
            after_format = true;
        } else {
            bool first = after_format;
            after_format = false;
            bool module_line = string_eq(words[0], str("module")) && !(dependency_shape && lock_url_scheme(words[1]));
            if (module_line) {
                if (first) module_at = lines.count;
            } else if (dependency_shape) {
                line.dependency = true;
                last_dependency_at = lines.count;
                Lock_Words entry = {words[0], words[1], words[2], words[3], n == 6 ? words[5] : String{}};
                if (string_eq(entry.name, asked.name)) {
                    entry = asked;
                    replaced = true;
                }
                array_add(&entries, entry);
            }
        }
        array_add(&lines, line);
    }

    // No format line: a new lock, after whatever the text holds (nothing,
    // when there's no lock yet), which then has one to put the line after.
    if (format_at < 0) {
        array_free(&lines);
        array_free(&entries);
        bool broken = text.count == 0 || text.data[text.count - 1] == '\n';
        String header = string_printf(a, STR_FMT STR_FMT "%s# rig.lock: written by rig get; commit it\nrig.lock 1\n",
                                      STR_ARG(bom), STR_ARG(text), broken ? "" : "\n");
        return lock_set_dependency(a, header, dependency);
    }

    // A new line's place: right after the last dependency line, else after
    // the module line, else after the format line.
    if (!replaced) {
        s64 at = (last_dependency_at >= 0 ? last_dependency_at : module_at >= 0 ? module_at : format_at) + 1;
        array_add(&lines, Lock_Line{});
        memmove(lines.data + at + 1, lines.data + at, (size_t)(lines.count - 1 - at) * sizeof(Lock_Line));
        lines.data[at] = {{}, {}, true};
        array_add(&entries, asked);
    }
    qsort(entries.data, (size_t)entries.count, sizeof(Lock_Words), compare_lock_words);

    // The columns' widths, and the file's line break: its first one's.
    s64 name_width = 0, url_width = 0, tag_width = 0, checksum_width = 0;
    for (s64 i = 0; i < entries.count; i++) {
        Lock_Words entry = entries[i];
        if (lock_width(entry.name) > name_width) name_width = lock_width(entry.name);
        if (lock_width(entry.url) > url_width) url_width = lock_width(entry.url);
        if (lock_width(entry.tag) > tag_width) tag_width = lock_width(entry.tag);
        if (lock_width(entry.checksum) > checksum_width) checksum_width = lock_width(entry.checksum);
    }
    String line_break = str("\n");
    for (s64 i = 0; i < lines.count; i++) {
        if (lines[i].ending.count) {
            line_break = lines[i].ending;
            break;
        }
    }

    Array<u8> out = {};
    package_append(&out, bom);
    s64 next = 0;
    for (s64 i = 0; i < lines.count; i++) {
        if (lines[i].dependency) {
            Lock_Words entry = entries[next++];
            lock_column(&out, entry.name, name_width);
            lock_column(&out, entry.url, url_width);
            lock_column(&out, entry.tag, tag_width);
            if (entry.via.count) {
                lock_column(&out, entry.checksum, checksum_width);
                package_append(&out, str("via "));
                package_append(&out, entry.via);
            } else {
                package_append(&out, entry.checksum);
            }
            package_append(&out, line_break);
        } else {
            // A last line without a line break gets one when a line now
            // follows it.
            package_append(&out, lines[i].text);
            package_append(&out, lines[i].ending.count || i + 1 == lines.count ? lines[i].ending : line_break);
        }
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&lines);
    array_free(&entries);
    return result;
}

String file_url_written(Arena *a, String url) {
    if (!package_starts_with(url, "file://")) return url;
    Array<u8> out = {};
    package_append(&out, str("file://"));
    for (s64 i = 7; i < url.count; i++) {
        u8 c = url.data[i];
        if (HOST_IS_WINDOWS && c == '\\') {
            array_add(&out, (u8)'/');
        } else if (c == ' ' || c == '%' || c < 0x20 || c == 0x7f) {
            const char *hex = "0123456789ABCDEF";
            array_add(&out, (u8)'%');
            array_add(&out, (u8)hex[c >> 4]);
            array_add(&out, (u8)hex[c & 15]);
        } else {
            array_add(&out, c);
        }
    }
    String written = string_copy(a, {out.data, out.count});
    array_free(&out);
    return written;
}

// The last segment of `url`, '/'s after it ignored, without "rig-" in
// front unless that would leave nothing: the name a library's URL gives it
// (library_name). A view of `url`.
static String url_library_name(String url) {
    s64 end = url.count;
    while (end > 0 && url.data[end - 1] == '/') end--;
    s64 start = end;
    while (start > 0 && url.data[start - 1] != '/') start--;
    String segment = string_slice(url, start, end - start);
    if (segment.count > 4 && memcmp(segment.data, "rig-", 4) == 0) {
        segment = string_slice(segment, 4, segment.count - 4);
    }
    return segment;
}

bool library_name(Arena *a, String url, String source, Array<Archive_File> files, String *name, String *why) {
    for (s64 i = 0; i < files.count; i++) {
        if (!string_eq(files[i].path, str("rig.lock"))) continue;
        Project library = {};
        String lock = string_printf(a, STR_FMT "'s rig.lock", STR_ARG(source));
        if (!project_read_lock(a, lock, files[i].data, &library, why)) return false;
        if (library.own_module.count) {
            *name = library.own_module;
            return true;
        }
        break;
    }
    *name = url_library_name(url);
    if (!is_module_name(*name)) {
        *why = string_printf(a, "'" STR_FMT "', from " STR_FMT ", isn't a module's name; choose one with as NAME",
                             STR_ARG(load_shown_name(a, *name)), STR_ARG(load_shown_name(a, url)));
        return false;
    }
    return true;
}

// Whether the URLs `x` and `y`, a lock line's and the one rig get was
// given, name one library. Two file:// URLs do when they name one
// directory, each resolved from the project's, `project_directory`,
// however it's spelled: file://C:/m, file:///C:/m, file://C:/m/ and a
// relative URL to it are one, and on Windows, whose file systems ignore
// the case of letters, so is file://c:/M (ASCII's letters compared so, the
// rest byte for byte). Any other pair is one when its text is: an https://
// URL is written as it's fetched.
static bool same_library(Arena *a, String project_directory, String x, String y) {
    String x_path = {}, y_path = {}, why = {};
    if (!file_url_path(a, x, &x_path, &why) || !file_url_path(a, y, &y_path, &why)) return string_eq(x, y);
    x_path = path_absolute(a, project_directory, x_path, HOST_IS_WINDOWS);
    y_path = path_absolute(a, project_directory, y_path, HOST_IS_WINDOWS);
    if (x_path.count != y_path.count) return false;
    for (s64 i = 0; i < x_path.count; i++) {
        u8 p = x_path.data[i], q = y_path.data[i];
        if (HOST_IS_WINDOWS && p >= 'A' && p <= 'Z') p = (u8)(p | 0x20);
        if (HOST_IS_WINDOWS && q >= 'A' && q <= 'Z') q = (u8)(q | 0x20);
        if (p != q) return false;
    }
    return true;
}

// rig get's work once its words are read (command_get): the library at
// `url` (as the lock writes it), tag `tag`, named `name` when `named` (as
// NAME), into the lock of `project`. Its files are added to *files, which
// the caller frees. Returns the exit status, having said why it failed.
static int get_library(Arena *a, const Project *project, String url, String tag, bool named, String name,
                       Array<Archive_File> *files) {
    String shown_url = load_shown_name(a, url);
    // How the messages name the library until its files name it: by the
    // name `as NAME` gives it, else its URL's, and its tag, as rig fetch
    // does.
    if (!named) name = url_library_name(url);
    String library = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(load_shown_name(a, name)),
                                   STR_ARG(load_shown_name(a, tag)));
    String why = {}, source = {}, checksum = {};

    // The files, read and checked before anything is decided by them, of a
    // URL this rig can fetch; an https:// one is refused below, once its
    // name and the lock have had their say.
    bool https = package_starts_with(url, "https://");
    if (!https) {
        if (!fetch_files(a, project->directory, url, tag, files, &source, &why)) {
            if (source.count) {
                package_error(string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(why)));
            } else {
                package_error(string_printf(a, STR_FMT STR_FMT, STR_ARG(library), STR_ARG(why)));
            }
            return 1;
        }
        bool module = false;
        for (s64 i = 0; i < files->count; i++) module = module || string_eq((*files)[i].path, str("module.rig"));
        if (!module) {
            package_error(string_printf(a, STR_FMT ": it has no module.rig in its top directory, so it's no Rig module",
                                        STR_ARG(source)));
            return 1;
        }
        checksum = tree_hash(a, *files);
    }

    // The name: one #import can reach, so one the lock can hold
    // (project_read_lock's rules for a dependency's name).
    if (named && !is_module_name(name)) {
        package_error(string_printf(a, "'" STR_FMT "' isn't a module's name; choose another with as NAME",
                                    STR_ARG(load_shown_name(a, name))));
        return 1;
    }
    if (!named && !library_name(a, url, source, *files, &name, &why)) {
        package_error(why);
        return 1;
    }
    if (string_eq(name, str("Preload"))) {
        package_error(str("'Preload' is always rig's; choose another name with as NAME"));
        return 1;
    }
    if (string_eq(name, project->own_module)) {
        package_error(string_printf(a, "'" STR_FMT "' is this project's own module; choose another name with as NAME",
                                    STR_ARG(name)));
        return 1;
    }
    library = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(name), STR_ARG(tag));

    // The lock's lines: the name's, which this one replaces when it's the
    // same library, and the library under any other name.
    const Lock_Dependency *old = nullptr;
    for (s64 i = 0; i < project->dependencies.count; i++) {
        if (string_eq(project->dependencies.data[i].name, name)) old = &project->dependencies.data[i];
    }
    if (old && !same_library(a, project->directory, old->url, url)) {
        package_error(string_printf(a, "'" STR_FMT "' is already " STR_FMT "; choose another name with as NAME",
                                    STR_ARG(name), STR_ARG(load_shown_name(a, old->url))));
        return 1;
    }
    for (s64 i = 0; i < project->dependencies.count; i++) {
        const Lock_Dependency *other = &project->dependencies.data[i];
        if (other != old && same_library(a, project->directory, other->url, url)) {
            package_error(string_printf(a, STR_FMT " is already in rig.lock as '" STR_FMT
                                           "'; a library has one name in a project",
                                        STR_ARG(shown_url), STR_ARG(other->name)));
            return 1;
        }
        // Another directory holding the same files is the same library
        // too: one tree in the cache, which two names would load twice.
        if (other != old && !https && string_eq(other->checksum, checksum)) {
            package_error(string_printf(a,
                                        STR_FMT " has the files of '" STR_FMT "', which rig.lock has already, its "
                                                "checksum the same; a library has one name in a project",
                                        STR_ARG(library), STR_ARG(other->name)));
            return 1;
        }
    }
    // The name's line keeps the lock's spelling of its URL, so moving it to
    // another tag changes the tag and the checksum alone, and asking for
    // the tag it has is the line it is, however the URL was typed.
    if (old) {
        url = old->url;
        shown_url = load_shown_name(a, url);
    }
    if (https) {
        fetch_files(a, project->directory, url, tag, files, &source, &why);
        package_error(string_printf(a, STR_FMT STR_FMT, STR_ARG(library), STR_ARG(why)));
        return 1;
    }
    // The same tag with other files: the tag has moved since it was locked.
    if (old && string_eq(old->tag, tag) && !string_eq(old->checksum, checksum)) {
        package_error(string_printf(a,
                                    STR_FMT " from " STR_FMT " has the checksum " STR_FMT ", but rig.lock says " STR_FMT
                                            "; nothing was stored",
                                    STR_ARG(library), STR_ARG(shown_url), STR_ARG(checksum), STR_ARG(old->checksum)));
        return 1;
    }

    // The tree first, so the lock never names one that couldn't be stored.
    String cache = {};
    if (!cache_directory(a, &cache, &why)) {
        package_error(why);
        return 1;
    }
    if (!cache_install(a, cache, checksum, *files, &why)) {
        package_error(string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(library), STR_ARG(why)));
        return 1;
    }
    // The line asked for is the lock's already: nothing to write, even in a
    // lock whose lines aren't aligned. With a via, it's written without,
    // and rig get says the lock changed.
    bool already = old && string_eq(old->tag, tag);
    if (already && !old->via.count) {
        printf(STR_FMT " " STR_FMT " is in rig.lock already\n", STR_ARG(name), STR_ARG(tag));
        return 0;
    }

    // The lock, written beside itself and renamed over itself, so a build
    // reading it meanwhile reads the old one or the new one. With no lock,
    // the project is the current directory, and the lock is made there. A
    // lock that is a link (to a lock kept elsewhere, as some keep their
    // dotfiles) is written beside the file it reaches, and renamed over
    // that, so the link stays a link and the file is the one that changes,
    // its mode kept (os_replace_file).
    Lock_Dependency line = {name, url, tag, checksum, {}, 0};
    String lock = project->lock_path.count ? project->lock_path : path_join(a, project->directory, str("rig.lock"));
    String text = {};
    if (project->lock_path.count && !os_read_file(a, lock, &text)) {
        package_error(string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(lock),
                                    STR_ARG(os_error_message(a))));
        return 1;
    }
    String target = project->lock_path.count ? os_real_path(a, lock) : lock;
    String partial = string_printf(a, STR_FMT ".partial-%llu", STR_ARG(target), (unsigned long long)os_process_id());
    if (!os_write_file(partial, lock_set_dependency(a, text, &line)) || !os_replace_file(partial, target)) {
        // A link's target is named, as it's beside the target that the
        // writing failed.
        String reason = os_error_message(a);
        if (os_file_kind(lock) != FILE_KIND_LINK) {
            package_error(string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(lock), STR_ARG(reason)));
        } else {
            package_error(string_printf(a, "cannot write '" STR_FMT "', which '" STR_FMT "' links to: " STR_FMT,
                                        STR_ARG(target), STR_ARG(lock), STR_ARG(reason)));
        }
        os_remove_tree(partial);
        return 1;
    }
    if (already) {
        printf(STR_FMT " " STR_FMT " is a direct dependency now\n", STR_ARG(name), STR_ARG(tag));
    } else if (old) {
        printf("updated " STR_FMT " " STR_FMT " (was " STR_FMT ")\n", STR_ARG(name), STR_ARG(tag), STR_ARG(old->tag));
    } else {
        package_said("added", &line);
    }
    return 0;
}

int command_get(Arena *a, Array<String> words, void (*print_usage)()) {
    // URL@TAG, then nothing or `as NAME`.
    if ((words.count != 1 && words.count != 3) || (words.count == 3 && !string_eq(words[1], str("as")))) {
        print_usage();
        return 2;
    }
    bool named = words.count == 3;
    String name = named ? words[2] : String{};

    // The word splits at its last '@', since a URL may hold one, before a
    // host's name, and the tags of libraries seldom do. One that does, as
    // git allows (but for "@{"), can't be got so: its line is written by
    // hand, and rig fetch fetches it.
    String word = words[0];
    s64 at = word.count - 1;
    while (at >= 0 && word.data[at] != '@') at--;
    if (at < 0 || at == word.count - 1) {
        package_error(string_printf(a,
                                    "'" STR_FMT "' names no tag; write URL@TAG, as in rig get "
                                    "file://archives/rig-json@v0.1.0",
                                    STR_ARG(load_shown_name(a, word))));
        return 1;
    }
    String typed = string_slice(word, 0, at);
    String tag = string_slice(word, at + 1, word.count - at - 1);
    // As a lock line's are (load.h): neither could be shown or held as it
    // is otherwise.
    if (!utf8_valid(typed) || !utf8_valid(tag)) {
        package_error(str(utf8_valid(typed) ? "the tag isn't UTF-8" : "the URL isn't UTF-8"));
        return 1;
    }
    // The URL and the tag by a lock line's rules, so the line rig get
    // writes is one that a build reads.
    if (!lock_url_scheme(typed)) {
        package_error(string_printf(a, "'" STR_FMT "' isn't a URL rig fetches from; it takes https:// and file:// URLs",
                                    STR_ARG(load_shown_name(a, typed))));
        return 1;
    }
    if (!lock_tag_is_valid(tag)) {
        package_error(string_printf(a, "'" STR_FMT "' isn't a tag's name", STR_ARG(load_shown_name(a, tag))));
        return 1;
    }

    Project project = {};
    String why = {};
    if (!project_find_in(a, str("."), &project, &why)) {
        // An empty rig.lock, as `touch rig.lock` makes, is a new one: rig
        // get writes it as it would make it. Any other lock that isn't
        // right is said as a build says it.
        String text = {};
        bool empty = project.lock_path.count && os_read_file(a, project.lock_path, &text) && text.count == 0;
        if (!empty) {
            package_error(why);
            return 1;
        }
        project.own_module = {};
        project.dependencies = {};
    }
    Array<Archive_File> files = {};
    int status = get_library(a, &project, file_url_written(a, typed), tag, named, name, &files);
    array_free(&files);
    return status;
}
