// package.cpp: the commands that fetch a project's libraries (see
// package.h): where a file:// URL's archive is, and an https:// one's on
// its host, fetching a library's files, rig fetch, and rig get, with how it
// names a library and edits a lock.

#include "package.h"

#include "cache.h"
#include "load.h"
#include "net.h"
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

// Adds the bytes of `s` to *out.
static void package_append(Array<u8> *out, String s) {
    for (s64 i = 0; i < s.count; i++) array_add(out, s.data[i]);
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

bool repo_url_normal(Arena *a, String url, String *normal, String *why) {
    Url parsed = {};
    if (!url_parse(a, url, &parsed, why)) return false;
    // url_parse keeps a query, and drops a fragment, which a URL's '#'
    // starts: neither names a repository, so either is the user's mistake.
    bool fragment = false, query = false;
    for (s64 i = 0; i < url.count; i++) fragment = fragment || url.data[i] == '#';
    for (s64 i = 0; i < parsed.path.count; i++) query = query || parsed.path.data[i] == '?';
    if (fragment || query) {
        *why = string_printf(a, "'" STR_FMT "' has a query or a fragment; a repository's URL has neither",
                             STR_ARG(url_shown(a, url)));
        return false;
    }
    // The '/'s after it, then a ".git" after it, as the hosts' clone URLs
    // have one: neither changes which repository it is. Until neither is
    // left, so o/r/.git is o/r, and the form is its own form.
    String path = parsed.path;
    for (s64 before = -1; before != path.count;) {
        before = path.count;
        while (path.count > 0 && path.data[path.count - 1] == '/') path.count--;
        if (path.count >= 4 && memcmp(path.data + path.count - 4, ".git", 4) == 0) path.count -= 4;
    }
    parsed.path = path;
    *normal = url_text(a, &parsed);
    return true;
}

// Where a repository's host serves its tags' archives (host_archive_url):
// GitHub's routes, GitLab's, or Gitea's, which codeberg.org, gitea.com and
// a host its line marks serve; or none, for a host rig doesn't know.
enum Repo_Host {
    REPO_HOST_UNKNOWN,
    REPO_HOST_GITHUB,
    REPO_HOST_GITLAB,
    REPO_HOST_GITEA,
};

// Which host rig knows `host` (lower case, as url_parse keeps it) is; an
// exact name, so www.github.com is none.
static Repo_Host repo_host(String host) {
    if (string_eq(host, str("github.com"))) return REPO_HOST_GITHUB;
    if (string_eq(host, str("gitlab.com"))) return REPO_HOST_GITLAB;
    if (string_eq(host, str("codeberg.org")) || string_eq(host, str("gitea.com"))) return REPO_HOST_GITEA;
    return REPO_HOST_UNKNOWN;
}

// Adds `tag` to *out as an archive URL's path holds it: each byte outside
// RFC 3986's pchar (letters, digits, "-._~", "!$&'()*+,;=", ':' and '@') as
// '%' and two upper-case hex digits, and each '/' as `slash`: itself
// between a path's segments, '-' in GitLab's file name.
static void package_append_url_tag(Array<u8> *out, String tag, u8 slash) {
    for (s64 i = 0; i < tag.count; i++) {
        u8 c = tag.data[i];
        bool pchar = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                     (c != 0 && strchr("-._~!$&'()*+,;=:@", c) != nullptr);
        if (c == '/') {
            array_add(out, slash);
        } else if (pchar) {
            array_add(out, c);
        } else {
            const char *hex = "0123456789ABCDEF";
            array_add(out, (u8)'%');
            array_add(out, (u8)hex[c >> 4]);
            array_add(out, (u8)hex[c & 15]);
        }
    }
}

bool host_archive_url(Arena *a, const Library_Source *library, bool from_get, String *archive_url, String *why) {
    String normal = {};
    Url url = {};
    if (!repo_url_normal(a, library->url, &normal, why) || !url_parse(a, normal, &url, why)) return false;
    // The host is told by its name; it's shown with its port where a URL is
    // written for the user.
    String authority =
        url.port == 443 ? url.host : string_printf(a, STR_FMT ":%u", STR_ARG(url.host), (unsigned)url.port);
    Repo_Host host = repo_host(url.host);
    const char *known = "(github.com, gitlab.com, codeberg.org, gitea.com)";
    // A known host's line is never marked, so a lock has one spelling of
    // it, and the marker always means a host rig doesn't know.
    if (host != REPO_HOST_UNKNOWN && library->gitea) {
        *why = string_printf(a, from_get ? "'" STR_FMT "' is a host rig knows; leave out --gitea"
                                         : "'" STR_FMT "' is a host rig knows, so its line in rig.lock takes no gitea",
                             STR_ARG(url.host));
        return false;
    }
    if (host == REPO_HOST_UNKNOWN && !library->gitea) {
        if (from_get) {
            *why = string_printf(a,
                                 "'" STR_FMT "' isn't a host rig knows %s; for a Gitea or Forgejo server, write rig "
                                 "get --gitea " STR_FMT "@" STR_FMT,
                                 STR_ARG(url.host), known, STR_ARG(normal), STR_ARG(load_shown_name(a, library->tag)));
        } else {
            *why = string_printf(a,
                                 "'" STR_FMT "' isn't a host rig knows %s; a Gitea or Forgejo server's line in "
                                 "rig.lock has gitea after its URL, as rig get --gitea writes it",
                                 STR_ARG(url.host), known);
        }
        return false;
    }
    if (host == REPO_HOST_UNKNOWN) host = REPO_HOST_GITEA;

    // The path's segments: two, OWNER/REPO, but on GitLab, whose groups
    // nest, two or more, none of them "-", which starts GitLab's own routes
    // (/-/archive). None may be empty: "o//r" names no repository. Nor
    // "." or "..", which a server takes out, so a/../b/c would be b/c's
    // second URL, and one repository two libraries in a lock.
    s64 segments = 0;
    bool shaped = true;
    String project = {};
    for (s64 start = 1; start < url.path.count;) {
        s64 end = start;
        while (end < url.path.count && url.path.data[end] != '/') end++;
        String segment = string_slice(url.path, start, end - start);
        if (segment.count == 0 || string_eq(segment, str("-")) || string_eq(segment, str(".")) ||
            string_eq(segment, str(".."))) {
            shaped = false;
        }
        project = segment;
        segments++;
        start = end + 1;
    }
    shaped = shaped && (host == REPO_HOST_GITLAB ? segments >= 2 : segments == 2);
    if (!shaped) {
        *why = string_printf(a, "'" STR_FMT "' isn't a repository on " STR_FMT "; write https://" STR_FMT "/%s",
                             STR_ARG(url_shown(a, library->url)), STR_ARG(authority), STR_ARG(authority),
                             host == REPO_HOST_GITLAB ? "GROUP/PROJECT" : "OWNER/REPO");
        return false;
    }

    Array<u8> out = {};
    package_append(&out, normal);
    if (host == REPO_HOST_GITHUB) {
        package_append(&out, str("/archive/refs/tags/"));
        package_append_url_tag(&out, library->tag, '/');
    } else if (host == REPO_HOST_GITLAB) {
        // GitLab serves the archive under any file name: the one its own
        // pages link to is PROJECT-TAG, with a '-' for each '/' of the tag.
        package_append(&out, str("/-/archive/"));
        package_append_url_tag(&out, library->tag, '/');
        array_add(&out, (u8)'/');
        package_append(&out, project);
        array_add(&out, (u8)'-');
        package_append_url_tag(&out, library->tag, '-');
    } else {
        package_append(&out, str("/archive/"));
        package_append_url_tag(&out, library->tag, '/');
    }
    package_append(&out, str(".tar.gz"));
    *archive_url = string_copy(a, {out.data, out.count});
    array_free(&out);
    return true;
}

// Whether `url`, the URL a fetch asked last (Net_Result.last_url), is
// GitLab's sign-in page, https://gitlab.com/users/sign_in, with a query or
// none: where gitlab.com sends an archive's request for a project that
// isn't there or isn't public.
static bool package_is_sign_in(String url) {
    String page = str("https://gitlab.com/users/sign_in");
    return url.count >= page.count && memcmp(url.data, page.data, (size_t)page.count) == 0 &&
           (url.count == page.count || url.data[page.count] == '?');
}

bool fetch_files(Arena *a, String project_directory, const Library_Source *library, bool from_get,
                 Array<Archive_File> *files, String *source, String *why, Net_Get_Once get_once) {
    *source = {};
    String url = library->url, tag = library->tag;
    // An https:// URL's archive is on its host, at the host's own URL; a
    // host that isn't one rig knows, or a URL that names no repository on
    // it, is said before anything is asked of the network.
    if (package_starts_with(url, "https://")) {
        String archive_url = {}, reason = {};
        if (host_archive_url(a, library, from_get, &archive_url, &reason)) {
            // The archive, whole, in the arena: at most what archive_files
            // unpacks, as a file:// one is read whole too.
            Net_Result got = https_get(a, archive_url, ARCHIVE_MAX_BYTES, get_once);
            bool sign_in = package_is_sign_in(got.last_url);
            if (got.ok && !sign_in) {
                *source = archive_url;
                return archive_files(a, got.body, files, why);
            }
            // A host answers 404 for a tag it hasn't, and for a repository
            // that isn't there or isn't public, which it doesn't tell apart;
            // 410 for one that's gone; and GitLab, for a project that isn't
            // there or isn't public, a redirect to its sign-in page, which
            // then answers what it likes (a 403 to rig, a 200 to a
            // browser). Each is said as the tag, with the URL that answered,
            // which for GitHub is another host's (codeload.github.com).
            // Anything else is the archive's URL and why it couldn't be had.
            if (sign_in) {
                reason = string_printf(a,
                                       STR_FMT " has no tag '" STR_FMT "', or isn't a public repository (redirected "
                                               "to " STR_FMT ")",
                                       STR_ARG(url_shown(a, url)), STR_ARG(load_shown_name(a, tag)),
                                       STR_ARG(url_shown(a, got.last_url)));
            } else if (got.status == 404 || got.status == 410) {
                reason = string_printf(a,
                                       STR_FMT " has no tag '" STR_FMT "', or isn't a public repository (HTTP %d from "
                                               STR_FMT ")",
                                       STR_ARG(url_shown(a, url)), STR_ARG(load_shown_name(a, tag)), got.status,
                                       STR_ARG(url_shown(a, got.last_url)));
            } else {
                reason = string_printf(a, "cannot fetch " STR_FMT ": " STR_FMT, STR_ARG(archive_url), STR_ARG(got.why));
            }
        }
        // rig get says these alone, as it may not know the library's name
        // yet, and rig fetch after the name and tag.
        *why = from_get ? reason : string_printf(a, ": " STR_FMT, STR_ARG(reason));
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
    Library_Source library = {dependency->url, dependency->tag, dependency->gitea};
    bool ok = fetch_files(a, project_directory, &library, false, &files, &source, &why, net_get_once);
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
    // First thing: rig fetch is one of the two commands that may reach the
    // network (net.h's gate).
    net_permit();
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
    bool gitea;  // the gitea marker after the URL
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
                        string_copy(a, {joined.data, joined.count}), dependency->gitea};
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
        // The words as project_read_lock reads them (load.cpp), the gitea
        // marker taken out (lock_gitea_marker).
        String words[LOCK_MAX_WORDS] = {};
        s64 n = lock_words(line.text, words, LOCK_MAX_WORDS);
        bool skipped = n == 0 || words[0].data[0] == '#';
        bool gitea = lock_gitea_marker(words, &n);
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
                Lock_Words entry = {words[0], words[1], words[2], words[3], n == 6 ? words[5] : String{}, gitea};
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

    // The columns' widths, and the file's line break: its first one's. The
    // marker's column is there only when some line has the marker, so a
    // lock of known hosts alone reads as it did before there was one.
    s64 name_width = 0, url_width = 0, tag_width = 0, checksum_width = 0;
    bool marker_column = false;
    for (s64 i = 0; i < entries.count; i++) {
        Lock_Words entry = entries[i];
        marker_column = marker_column || entry.gitea;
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
            if (marker_column) lock_column(&out, entry.gitea ? str("gitea") : String{}, 5);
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
// rest byte for byte). Two https:// URLs are one when their lock forms are
// (repo_url_normal), so a line written by hand as https://GitHub.com/o/r.git
// is the repository rig get is given as https://github.com/o/r. Any other
// pair is one when its text is.
static bool same_library(Arena *a, String project_directory, String x, String y) {
    String x_path = {}, y_path = {}, why = {};
    String x_normal = {}, y_normal = {};
    if (repo_url_normal(a, x, &x_normal, &why) && repo_url_normal(a, y, &y_normal, &why)) {
        return string_eq(x_normal, y_normal);
    }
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

bool get_marks_gitea(Arena *a, const Project *project, const Library_Source *library) {
    // A marked line of a host rig knows, which only a hand edit writes, is
    // the line's mistake, not the user's, so its marker isn't taken (rig
    // get would say to leave out a --gitea never given).
    Url parsed = {};
    String why = {};
    bool unknown = url_parse(a, library->url, &parsed, &why) && repo_host(parsed.host) == REPO_HOST_UNKNOWN;
    bool gitea = library->gitea;
    for (s64 i = 0; i < project->dependencies.count; i++) {
        const Lock_Dependency *line = &project->dependencies.data[i];
        gitea = gitea || (unknown && line->gitea && same_library(a, project->directory, line->url, library->url));
    }
    return gitea;
}

Get_Change get_lock_line(const Lock_Dependency *old, String name, const Library_Source *library, String checksum,
                         Lock_Dependency *line) {
    *line = {name, library->url, library->tag, checksum, {}, 0, library->gitea};
    if (!old) return GET_ADDED;
    if (!string_eq(old->tag, library->tag)) return GET_UPDATED;
    // At its tag, a line whose marker isn't the one asked for is another
    // line: --gitea adds the marker rig fetch asks for, and a known host's
    // is dropped. Its via, if it had one, goes too.
    if (old->gitea != library->gitea) return library->gitea ? GET_MARKED : GET_UNMARKED;
    return old->via.count ? GET_DIRECT : GET_ALREADY;
}

// Says rig get failed with `message`, into *error (command_get_in's), which
// command_get prints after `rig: error: `: one message for each failure.
static void get_error(String *error, String message) {
    *error = message;
}

// rig get's work once its words are read (command_get): `asked`, its URL
// as the lock writes it, marked a Gitea or Forgejo server's when its gitea
// is set (--gitea), named `name` when `named` (as NAME), into the lock of
// `project`. Its files are added to *files, which the caller frees. Its
// archive is fetched with `get_once` (fetch_files), and what it did is
// *said, or why it failed *error (command_get_in). Returns the exit
// status.
static int get_library(Arena *a, const Project *project, const Library_Source *asked, bool named, String name,
                       Array<Archive_File> *files, Net_Get_Once get_once, String *said, String *error) {
    Library_Source library = *asked;
    String tag = library.tag;
    String shown_url = load_shown_name(a, library.url);
    // How the messages name the library until its files name it: by the
    // name `as NAME` gives it, else its URL's, and its tag, as rig fetch
    // does.
    if (!named) name = url_library_name(library.url);
    String shown = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(load_shown_name(a, name)),
                                   STR_ARG(load_shown_name(a, tag)));
    String why = {}, source = {}, checksum = {};

    // An https:// URL is fetched marked as its line will be: by --gitea, or
    // by the lock's line of it.
    bool https = package_starts_with(library.url, "https://");
    if (https) library.gitea = get_marks_gitea(a, project, &library);

    // The files, read and checked before anything is decided by them: an
    // https:// URL's host and shape are said first, before the network is
    // asked, and its failures alone, with no name (fetch_files).
    if (!fetch_files(a, project->directory, &library, true, files, &source, &why, get_once)) {
        if (source.count) {
            get_error(error, string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(why)));
        } else if (https) {
            get_error(error, why);
        } else {
            get_error(error, string_printf(a, STR_FMT STR_FMT, STR_ARG(shown), STR_ARG(why)));
        }
        return 1;
    }
    bool module = false;
    for (s64 i = 0; i < files->count; i++) module = module || string_eq((*files)[i].path, str("module.rig"));
    if (!module) {
        get_error(error, string_printf(a, STR_FMT ": it has no module.rig in its top directory, so it's no Rig module",
                                       STR_ARG(source)));
        return 1;
    }
    checksum = tree_hash(a, *files);

    // The name: one #import can reach, so one the lock can hold
    // (project_read_lock's rules for a dependency's name).
    if (named && !is_module_name(name)) {
        get_error(error, string_printf(a, "'" STR_FMT "' isn't a module's name; choose another with as NAME",
                                       STR_ARG(load_shown_name(a, name))));
        return 1;
    }
    if (!named && !library_name(a, library.url, source, *files, &name, &why)) {
        get_error(error, why);
        return 1;
    }
    if (string_eq(name, str("Preload"))) {
        get_error(error, str("'Preload' is always rig's; choose another name with as NAME"));
        return 1;
    }
    if (string_eq(name, project->own_module)) {
        get_error(error, string_printf(a,
                                       "'" STR_FMT "' is this project's own module; choose another name with as NAME",
                                       STR_ARG(name)));
        return 1;
    }
    shown = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(name), STR_ARG(tag));

    // The lock's lines: the name's, which this one replaces when it's the
    // same library, and the library under any other name.
    const Lock_Dependency *old = nullptr;
    for (s64 i = 0; i < project->dependencies.count; i++) {
        if (string_eq(project->dependencies.data[i].name, name)) old = &project->dependencies.data[i];
    }
    if (old && !same_library(a, project->directory, old->url, library.url)) {
        get_error(error, string_printf(a, "'" STR_FMT "' is already " STR_FMT "; choose another name with as NAME",
                                       STR_ARG(name), STR_ARG(load_shown_name(a, old->url))));
        return 1;
    }
    for (s64 i = 0; i < project->dependencies.count; i++) {
        const Lock_Dependency *other = &project->dependencies.data[i];
        if (other != old && same_library(a, project->directory, other->url, library.url)) {
            get_error(error, string_printf(a, STR_FMT " is already in rig.lock as '" STR_FMT
                                              "'; a library has one name in a project",
                                           STR_ARG(shown_url), STR_ARG(other->name)));
            return 1;
        }
        // Another directory or repository holding the same files is the
        // same library too: one tree in the cache, which two names would
        // load twice.
        if (other != old && string_eq(other->checksum, checksum)) {
            get_error(error, string_printf(a,
                                           STR_FMT " has the files of '" STR_FMT "', which rig.lock has already, its "
                                                   "checksum the same; a library has one name in a project",
                                           STR_ARG(shown), STR_ARG(other->name)));
            return 1;
        }
    }
    // The name's line keeps the lock's spelling of its URL, so moving it to
    // another tag changes the tag and the checksum alone, and asking for
    // the tag it has is the line it is, however the URL was typed.
    if (old) {
        library.url = old->url;
        shown_url = load_shown_name(a, library.url);
    }
    // The same tag with other files: the tag has moved since it was locked.
    if (old && string_eq(old->tag, tag) && !string_eq(old->checksum, checksum)) {
        get_error(error, string_printf(a,
                                       STR_FMT " from " STR_FMT " has the checksum " STR_FMT
                                               ", but rig.lock says " STR_FMT "; nothing was stored",
                                       STR_ARG(shown), STR_ARG(shown_url), STR_ARG(checksum), STR_ARG(old->checksum)));
        return 1;
    }

    // The tree first, so the lock never names one that couldn't be stored.
    String cache = {};
    if (!cache_directory(a, &cache, &why)) {
        get_error(error, why);
        return 1;
    }
    if (!cache_install(a, cache, checksum, *files, &why)) {
        get_error(error, string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(shown), STR_ARG(why)));
        return 1;
    }
    // The line asked for is the lock's already: nothing to write, even in a
    // lock whose lines aren't aligned.
    Lock_Dependency line = {};
    Get_Change change = get_lock_line(old, name, &library, checksum, &line);
    if (change == GET_ALREADY) {
        *said = string_printf(a, STR_FMT " " STR_FMT " is in rig.lock already", STR_ARG(name), STR_ARG(tag));
        return 0;
    }

    // The lock, written beside itself and renamed over itself, so a build
    // reading it meanwhile reads the old one or the new one. With no lock,
    // the project is the current directory, and the lock is made there. A
    // lock that is a link (to a lock kept elsewhere, as some keep their
    // dotfiles) is written beside the file it reaches, and renamed over
    // that, so the link stays a link and the file is the one that changes,
    // its mode kept (os_replace_file).
    String lock = project->lock_path.count ? project->lock_path : path_join(a, project->directory, str("rig.lock"));
    String text = {};
    if (project->lock_path.count && !os_read_file(a, lock, &text)) {
        get_error(error, string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(lock),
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
            get_error(error, string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(lock), STR_ARG(reason)));
        } else {
            get_error(error, string_printf(a, "cannot write '" STR_FMT "', which '" STR_FMT "' links to: " STR_FMT,
                                           STR_ARG(target), STR_ARG(lock), STR_ARG(reason)));
        }
        os_remove_tree(partial);
        return 1;
    }
    if (change == GET_DIRECT) {
        *said = string_printf(a, STR_FMT " " STR_FMT " is a direct dependency now", STR_ARG(name), STR_ARG(tag));
    } else if (change == GET_MARKED) {
        *said = string_printf(a, STR_FMT " " STR_FMT " is marked gitea now", STR_ARG(name), STR_ARG(tag));
    } else if (change == GET_UNMARKED) {
        *said = string_printf(a, STR_FMT " " STR_FMT " is no longer marked gitea", STR_ARG(name), STR_ARG(tag));
    } else if (change == GET_UPDATED) {
        *said = string_printf(a, "updated " STR_FMT " " STR_FMT " (was " STR_FMT ")", STR_ARG(name), STR_ARG(tag),
                              STR_ARG(old->tag));
    } else {
        *said = string_printf(a, "added " STR_FMT " " STR_FMT, STR_ARG(name), STR_ARG(tag));
    }
    return 0;
}

int command_get(Arena *a, Array<String> words, void (*print_usage)()) {
    // First thing: rig get is one of the two commands that may reach the
    // network (net.h's gate).
    net_permit();
    String said = {}, error = {};
    int status = command_get_in(a, words, print_usage, str("."), net_get_once, &said, &error);
    if (said.count) printf(STR_FMT "\n", STR_ARG(said));
    if (error.count) package_error(error);
    return status;
}

int command_get_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, Net_Get_Once get_once,
                   String *said, String *error) {
    *said = {};
    *error = {};
    // --gitea comes only before the URL, so the words after it are rig
    // get's without it; a second one is a malformed command, as with a URL
    // after it.
    bool gitea = words.count > 0 && string_eq(words[0], str("--gitea"));
    if (gitea) words = {words.data + 1, words.count - 1, words.count - 1};
    if (gitea && words.count > 0 && string_eq(words[0], str("--gitea"))) {
        print_usage();
        return 2;
    }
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
        get_error(error, string_printf(a,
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
        get_error(error, str(utf8_valid(typed) ? "the tag isn't UTF-8" : "the URL isn't UTF-8"));
        return 1;
    }
    // The URL and the tag by a lock line's rules, so the line rig get
    // writes is one that a build reads.
    if (!lock_url_scheme(typed)) {
        get_error(error,
                  string_printf(a, "'" STR_FMT "' isn't a URL rig fetches from; it takes https:// and file:// URLs",
                                STR_ARG(load_shown_name(a, typed))));
        return 1;
    }
    if (!lock_tag_is_valid(tag)) {
        get_error(error, string_printf(a, "'" STR_FMT "' isn't a tag's name", STR_ARG(load_shown_name(a, tag))));
        return 1;
    }
    // The URL as the lock writes it: a file:// one so it reads back as the
    // directory typed, an https:// one in its lock form, which the lock's
    // lines are compared in, and the marker only on an https:// one.
    String url = file_url_written(a, typed);
    if (package_starts_with(url, "https://")) {
        String why = {};
        if (!repo_url_normal(a, typed, &url, &why)) {
            get_error(error, why);
            return 1;
        }
    } else if (gitea) {
        get_error(error, str("--gitea marks a Gitea or Forgejo server's https:// URL, not a file:// one"));
        return 1;
    }

    Project project = {};
    String why = {};
    if (!project_find_in(a, directory, &project, &why)) {
        // An empty rig.lock, as `touch rig.lock` makes, is a new one: rig
        // get writes it as it would make it. Any other lock that isn't
        // right is said as a build says it.
        String text = {};
        bool empty = project.lock_path.count && os_read_file(a, project.lock_path, &text) && text.count == 0;
        if (!empty) {
            get_error(error, why);
            return 1;
        }
        project.own_module = {};
        project.dependencies = {};
    }
    Library_Source library = {url, tag, gitea};
    Array<Archive_File> files = {};
    int status = get_library(a, &project, &library, named, name, &files, get_once, said, error);
    array_free(&files);
    return status;
}
