// package.cpp: the commands that fetch a project's libraries (see
// package.h): where a file:// URL's archive is, and an https:// one's on
// its host, fetching a library's files, rig fetch, and rig get, with how it
// names a library and edits a lock; the lock rebuilt from the libraries'
// own locks (lock_resolve, its Lock_Readers, library_lock_url) and what
// changed in it (lock_changes, lock_lines_equal); rig remove; and rig
// vendor.

#include "package.h"

#include "cache.h"
#include "load.h"
#include "net.h"
#include "os.h"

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
            int high = i + 2 < rest.count ? url_hex_digit(rest.data[i + 1]) : -1;
            int low = i + 2 < rest.count ? url_hex_digit(rest.data[i + 2]) : -1;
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
// RFC 3986's pchar (url_pchar) escaped (url_escape), and each '/' as
// `slash`: itself between a path's segments, '-' in GitLab's file name.
static void package_append_url_tag(Array<u8> *out, String tag, u8 slash) {
    for (s64 i = 0; i < tag.count; i++) {
        u8 c = tag.data[i];
        if (c == '/') {
            array_add(out, slash);
        } else if (url_pchar(c)) {
            array_add(out, c);
        } else {
            url_escape(out, c);
        }
    }
}

bool host_archive_url(Arena *a, const Library_Source *library, const Fetch_Command *command, String *archive_url,
                      String *why) {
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
        *why = string_printf(a,
                             command->get ? "'" STR_FMT "' is a host rig knows; leave out --gitea"
                                          : "'" STR_FMT "' is a host rig knows, so its line in rig.lock takes no gitea",
                             STR_ARG(url.host));
        return false;
    }
    if (host == REPO_HOST_UNKNOWN && !library->gitea) {
        if (command->get) {
            // The command to type: the URL in its lock form, --gitea
            // added, its `as NAME` kept when it's a module's name and not
            // Preload (which command_get checks only after the fetch), so
            // the command isn't one that's then refused for its name.
            bool name_taken = is_module_name(command->as_name) && !string_eq(command->as_name, str("Preload"));
            String as = name_taken ? string_printf(a, " as " STR_FMT, STR_ARG(command->as_name)) : String{};
            *why = string_printf(a,
                                 "'" STR_FMT "' isn't a host rig knows %s; for a Gitea or Forgejo server, write rig "
                                 "get --gitea " STR_FMT "@" STR_FMT STR_FMT,
                                 STR_ARG(url.host), known, STR_ARG(normal), STR_ARG(load_shown_name(a, library->tag)),
                                 STR_ARG(as));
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

bool fetch_files(Arena *a, String project_directory, const Library_Source *library, const Fetch_Command *command,
                 Array<Archive_File> *files, String *source, String *why, Net_Get_Once get_once) {
    *source = {};
    String url = library->url, tag = library->tag;
    // An https:// URL's archive is on its host, at the host's own URL; a
    // host that isn't one rig knows, or a URL that names no repository on
    // it, is said before anything is asked of the network.
    if (package_starts_with(url, "https://")) {
        String archive_url = {}, reason = {};
        if (host_archive_url(a, library, command, &archive_url, &reason)) {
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
        *why = command->get ? reason : string_printf(a, ": " STR_FMT, STR_ARG(reason));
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

// How rig fetch's messages, and rig get's of the lines it fetches, name the
// library of lock line `dependency`: by its name and tag, as the lock and
// a build's messages name it, `'json' (v0.1.0)`. Both are a lock's checked
// words, so they need no showing.
static String dependency_shown(Arena *a, const Lock_Dependency *dependency) {
    return string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(dependency->name), STR_ARG(dependency->tag));
}

// Fetches the files of lock line `dependency` (fetch_files, with
// `get_once`) and checks them against its checksum, into *files, on the
// heap, which the caller frees, and *source: rig fetch's work for a line
// the cache lacks, and rig get's for a library whose own lock it must read
// (read_library_lock). False with *why, the whole message, said as rig
// fetch says it: a failure to fetch after the archive's path or URL, or
// after the library's name and tag when there's none yet; and files whose
// checksum isn't the line's, which `lock` names the lock of (`rig.lock`,
// the project's, or `json's rig.lock`), so nothing is stored under a name
// its files don't have.
static bool fetch_checked(Arena *a, String project_directory, const Lock_Dependency *dependency, String lock,
                          Net_Get_Once get_once, Array<Archive_File> *files, String *source, String *why) {
    String reason = {};
    Library_Source library = {dependency->url, dependency->tag, dependency->gitea};
    Fetch_Command fetch = {false, {}};
    if (!fetch_files(a, project_directory, &library, &fetch, files, source, &reason, get_once)) {
        if (source->count) {
            *why = string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(*source), STR_ARG(reason));
        } else {
            *why = string_printf(a, STR_FMT STR_FMT, STR_ARG(dependency_shown(a, dependency)), STR_ARG(reason));
        }
        return false;
    }
    String checksum = tree_hash(a, *files);
    if (!string_eq(checksum, dependency->checksum)) {
        *why = string_printf(a,
                             STR_FMT " from " STR_FMT " has the checksum " STR_FMT ", but " STR_FMT " says " STR_FMT
                             "; nothing was stored",
                             STR_ARG(dependency_shown(a, dependency)), STR_ARG(load_shown_name(a, dependency->url)),
                             STR_ARG(checksum), STR_ARG(lock), STR_ARG(dependency->checksum));
        return false;
    }
    return true;
}

// Whether the tree in the cache of lock line `dependency`, at `tree`, still
// has its checksum, hashed from the disk (tree_hash_directory): rig fetch
// --verify's check, and rig vendor's before it copies a tree into the
// project, where it gets committed. False with *why, the whole message: a
// tree that can't be hashed, `'json' (v0.1.0): REASON`, or whose files
// changed, `'json' (v0.1.0) has changed in the cache, at TREE: its files'
// checksum is sha256-X; delete it and run rig fetch`.
static bool tree_verified(Arena *a, const Lock_Dependency *dependency, String tree, String *why) {
    String shown = dependency_shown(a, dependency);
    String checksum = {}, reason = {};
    if (!tree_hash_directory(a, tree, {}, str("in the cache"), &checksum, &reason)) {
        *why = string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(shown), STR_ARG(reason));
        return false;
    }
    if (!string_eq(checksum, dependency->checksum)) {
        *why = string_printf(a,
                             STR_FMT " has changed in the cache, at " STR_FMT ": its files' checksum is " STR_FMT
                                     "; delete it and run rig fetch",
                             STR_ARG(shown), STR_ARG(tree), STR_ARG(checksum));
        return false;
    }
    return true;
}

// rig fetch's work for one dependency line (command_fetch): verifies its
// tree when the cache holds it (with --verify), else fetches, checks and
// installs it, saying what it did or why it couldn't. False when it failed.
// Everything is in `a`, which the caller frees once the line is done.
static bool fetch_dependency(Arena *a, String project_directory, String cache, const Lock_Dependency *dependency,
                             bool verify) {
    String shown = dependency_shown(a, dependency);
    String tree = cache_tree_path(a, cache, dependency->checksum);
    String why = {};

    // A tree is trusted by its name (cache.h), so one that's there is the
    // library already: fetching it again would change nothing. Only
    // --verify looks inside.
    if (os_file_kind(tree) == FILE_KIND_DIRECTORY) {
        if (!verify) return true;
        if (!tree_verified(a, dependency, tree, &why)) {
            package_error(why);
            return false;
        }
        package_said("verified", dependency);
        return true;
    }

    // The files are checked against the lock before anything is written:
    // a tree whose checksum isn't the lock's never reaches the cache.
    Array<Archive_File> files = {};
    String source = {};
    bool ok = fetch_checked(a, project_directory, dependency, str("rig.lock"), net_get_once, &files, &source, &why);
    if (!ok) package_error(why);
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

// One line of a lock that lock_write_dependencies writes again: kept as it
// is, or a dependency line's place, which the sorted lines take in turn.
struct Lock_Line {
    String text;      // without its line break
    String ending;    // "\n", "\r\n", or empty for a last line with none
    bool dependency;  // a dependency line's place
    bool dropped;     // a dependency line's place left over, when there are fewer lines now: not written
};

// A dependency line's words, as lock_write_dependencies writes them.
struct Lock_Words {
    String name, url, tag, checksum;
    String via;  // the names after via, joined by ','; empty for a line without one
    bool gitea;  // the gitea marker after the URL
};

// Orders two strings by their bytes, as rig get orders a lock's names and
// a via's: an upper-case letter before every lower-case one, and a name
// before a longer one it starts.
static int package_compare(String a, String b) {
    s64 n = a.count < b.count ? a.count : b.count;
    int c = n ? memcmp(a.data, b.data, (size_t)n) : 0;
    if (c) return c;
    return a.count < b.count ? -1 : a.count > b.count ? 1 : 0;
}

// Orders Strings by their bytes (package_compare), for qsort: a lock's
// names, and a via's, which the lock keeps in that order on every host.
static int compare_names(const void *x, const void *y) {
    return package_compare(*(const String *)x, *(const String *)y);
}

// Orders dependency lines by their names' bytes, as rig get writes them.
static int compare_lock_words(const void *x, const void *y) {
    return package_compare(((const Lock_Words *)x)->name, ((const Lock_Words *)y)->name);
}

// Orders lock lines by their names' bytes, for qsort.
static int compare_lock_dependencies(const void *x, const void *y) {
    return package_compare(((const Lock_Dependency *)x)->name, ((const Lock_Dependency *)y)->name);
}

// Sorts `items` in place with qsort and `compare`. An array of one item or
// none is sorted already, and none may have no data at all, which qsort
// must never be given, even for no items (C11 7.22.5).
template<typename T>
static void package_sort(Array<T> items, int (*compare)(const void *, const void *)) {
    if (items.count > 1) qsort(items.data, (size_t)items.count, sizeof(T), compare);
}

// `items`, an array on the heap, copied into the arena as a view that's
// never grown or freed, as Project.dependencies is; {} for none. The heap's
// copy is the caller's to free.
template<typename T>
static Array<T> package_in_arena(Arena *a, Array<T> items) {
    if (!items.count) return {};
    T *copied = arena_new_array<T>(a, items.count);
    memcpy(copied, items.data, (size_t)items.count * sizeof(T));
    return {copied, items.count, items.count};
}

// The lock text `text` read for writing again (lock_write_dependencies):
// its lines, the dependency lines' places marked, and those lines' words.
struct Lock_Text {
    String bom;                // a UTF-8 byte-order mark first, or empty
    Array<Lock_Line> lines;    // on the heap
    Array<Lock_Words> words;   // the dependency lines', in the lock's order, on the heap
    s64 format_at, module_at;  // the format line's index in lines, and the module line's; -1 for none
    s64 last_dependency_at;    // the last dependency line's index; -1 for none
};

// Reads `text` into *read, which the caller frees (lock_text_free), its
// strings views of `text`.
static void lock_text_read(String text, Lock_Text *read) {
    *read = {{}, {}, {}, -1, -1, -1};
    if (text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0) {
        read->bom = string_slice(text, 0, 3);
        text = string_slice(text, 3, text.count - 3);
    }
    // The lines, read as project_read_lock reads them: the first that
    // isn't blank or a comment is the format line, a module line may come
    // right after it, and every other line of a dependency's words is a
    // dependency's. Any other line, which a lock project_read_lock accepts
    // hasn't, is kept as it is too, never written as a dependency's.
    bool after_format = false;
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        Lock_Line line = {string_slice(text, start, end - start), {}, false, false};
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
        } else if (read->format_at < 0) {
            read->format_at = read->lines.count;
            after_format = true;
        } else {
            bool first = after_format;
            after_format = false;
            bool module_line = string_eq(words[0], str("module")) && !(dependency_shape && lock_url_scheme(words[1]));
            if (module_line) {
                if (first) read->module_at = read->lines.count;
            } else if (dependency_shape) {
                line.dependency = true;
                read->last_dependency_at = read->lines.count;
                array_add(&read->words,
                          Lock_Words{words[0], words[1], words[2], words[3], n == 6 ? words[5] : String{}, gitea});
            }
        }
        array_add(&read->lines, line);
    }
}

static void lock_text_free(Lock_Text *read) {
    array_free(&read->lines);
    array_free(&read->words);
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

// lock_write_dependencies' work, the lines given as their words, `entries`,
// which it sorts in place.
static String lock_write_words(Arena *a, String text, Array<Lock_Words> entries) {
    Lock_Text read = {};
    lock_text_read(text, &read);

    // No format line: a new lock, after whatever the text holds (nothing,
    // when there's no lock yet), which then has one to put the lines after.
    if (read.format_at < 0) {
        // Whether the text after its byte order mark, if it has one, is
        // empty or ends its last line: else the header starts a line of
        // its own.
        bool broken = text.count == read.bom.count || text.data[text.count - 1] == '\n';
        lock_text_free(&read);
        String header = string_printf(a, STR_FMT "%s# rig.lock: written by rig get; commit it\nrig.lock 1\n",
                                      STR_ARG(text), broken ? "" : "\n");
        return lock_write_words(a, header, entries);
    }

    // The places: the old lines', the last ones dropped when there are
    // fewer lines now, so a comment between two lines that stay stays
    // between them; and a new one for each line more, right after the last
    // dependency line, else after the module line, else after the format
    // line. In a sorted lock a single new line so goes right before the
    // first line whose name sorts after its own, below any comment above
    // that line, or after the last line.
    Array<Lock_Line> lines = read.lines;
    s64 places = read.words.count;
    for (s64 i = lines.count - 1; i >= 0 && places > entries.count; i--) {
        if (!lines[i].dependency) continue;
        lines[i].dropped = true;
        places--;
    }
    if (places < entries.count) {
        s64 at = 1 + (read.last_dependency_at >= 0 ? read.last_dependency_at
                      : read.module_at >= 0        ? read.module_at
                                                   : read.format_at);
        s64 more = entries.count - places;
        for (s64 i = 0; i < more; i++) array_add(&lines, Lock_Line{});
        memmove(lines.data + at + more, lines.data + at, (size_t)(lines.count - more - at) * sizeof(Lock_Line));
        for (s64 i = 0; i < more; i++) lines.data[at + i] = {{}, {}, true, false};
    }
    package_sort(entries, compare_lock_words);

    // The columns' widths, and the file's line break: its first one's. The
    // marker's column is there only when some line has the marker, so a
    // lock of known hosts alone reads as it did before there was one.
    String marker = str("gitea");
    s64 name_width = 0, url_width = 0, marker_width = 0, tag_width = 0, checksum_width = 0;
    for (s64 i = 0; i < entries.count; i++) {
        Lock_Words entry = entries[i];
        if (entry.gitea) marker_width = lock_width(marker);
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

    // The last line written: a last line without a line break gets one
    // when a line now follows it, as the one before a line added at the end
    // does.
    s64 last_written = -1;
    for (s64 i = 0; i < lines.count; i++) {
        if (!lines[i].dropped) last_written = i;
    }

    Array<u8> out = {};
    package_append(&out, read.bom);
    s64 next = 0;
    for (s64 i = 0; i < lines.count; i++) {
        if (lines[i].dropped) continue;
        if (lines[i].dependency) {
            Lock_Words entry = entries[next++];
            lock_column(&out, entry.name, name_width);
            lock_column(&out, entry.url, url_width);
            if (marker_width) lock_column(&out, entry.gitea ? marker : String{}, marker_width);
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
            bool followed = i < last_written;
            package_append(&out, lines[i].text);
            package_append(&out, lines[i].ending.count || !followed ? lines[i].ending : line_break);
        }
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    read.lines = lines;  // grown here, so freed as it is now
    lock_text_free(&read);
    return result;
}

// `via`'s names joined by ',', as the lock writes them, in the arena: the
// one place that says how (lock_words_of, lock_changes).
static String via_text(Arena *a, Array<String> via) {
    String text = str("");
    for (s64 i = 0; i < via.count; i++) {
        text = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(text), i ? "," : "", STR_ARG(via.data[i]));
    }
    return text;
}

// A lock line's words as lock_write_words takes them, its via names joined
// by ',' (via_text), in the arena.
static Lock_Words lock_words_of(Arena *a, const Lock_Dependency *line) {
    return {line->name, line->url, line->tag, line->checksum, via_text(a, line->via), line->gitea};
}

String lock_write_dependencies(Arena *a, String text, Array<Lock_Dependency> lines) {
    Array<Lock_Words> entries = {};
    for (s64 i = 0; i < lines.count; i++) array_add(&entries, lock_words_of(a, &lines.data[i]));
    String result = lock_write_words(a, text, entries);
    array_free(&entries);
    return result;
}

String lock_set_dependency(Arena *a, String text, const Lock_Dependency *dependency) {
    // The text's lines as their words, which every line but the one set
    // keeps as it is, its marker and its via included; the line of the
    // name is replaced by the one asked for, its own via and marker gone,
    // or the one asked for added.
    Lock_Text read = {};
    lock_text_read(text, &read);
    Array<Lock_Words> entries = {};
    Lock_Words asked = lock_words_of(a, dependency);
    bool replaced = false;
    for (s64 i = 0; i < read.words.count; i++) {
        bool named = string_eq(read.words[i].name, asked.name);
        array_add(&entries, named ? asked : read.words[i]);
        replaced = replaced || named;
    }
    if (!replaced) array_add(&entries, asked);
    lock_text_free(&read);
    String result = lock_write_words(a, text, entries);
    array_free(&entries);
    return result;
}

bool lock_lines_equal(Array<Lock_Dependency> x, Array<Lock_Dependency> y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        const Lock_Dependency *p = &x.data[i], *q = nullptr;
        for (s64 j = 0; j < y.count && !q; j++) {
            if (string_eq(y.data[j].name, p->name)) q = &y.data[j];
        }
        if (!q || !string_eq(p->url, q->url) || !string_eq(p->tag, q->tag) || !string_eq(p->checksum, q->checksum) ||
            p->gitea != q->gitea || p->via.count != q->via.count) {
            return false;
        }
        for (s64 k = 0; k < p->via.count; k++) {
            if (!string_eq(p->via.data[k], q->via.data[k])) return false;
        }
    }
    return true;
}

// Whether the via lists `x` and `y` hold the same names, in any order.
static bool via_same_names(Array<String> x, Array<String> y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        bool found = false;
        for (s64 j = 0; j < y.count && !found; j++) found = string_eq(x.data[i], y.data[j]);
        if (!found) return false;
    }
    return true;
}

// The URL, the marker when it has one, and the checksum of the line `line`,
// as the lock writes them, one space between them, in the arena.
static String lock_words_shown(Arena *a, const Lock_Dependency *line) {
    return string_printf(a, STR_FMT "%s " STR_FMT, STR_ARG(load_shown_name(a, line->url)),
                         line->gitea ? " gitea" : "", STR_ARG(line->checksum));
}

// Whether lines `x` and `y`, of one name, are another library or tree:
// another tag, URL, marker or checksum, which lock_changes says as
// `updated` or `changed`, whatever their via (rig remove's `; it's no
// longer a direct dependency` follows that line).
static bool lock_line_moved(const Lock_Dependency *x, const Lock_Dependency *y) {
    return !string_eq(x->tag, y->tag) || !string_eq(x->url, y->url) || x->gitea != y->gitea ||
           !string_eq(x->checksum, y->checksum);
}

Array<String> lock_changes(Arena *a, Array<Lock_Dependency> before, Array<Lock_Dependency> after, String skip) {
    // Every name of either, once, in byte order.
    Array<String> names = {};
    for (s64 i = 0; i < before.count; i++) array_add(&names, before.data[i].name);
    for (s64 i = 0; i < after.count; i++) {
        if (!lock_line_named(before, after.data[i].name)) array_add(&names, after.data[i].name);
    }
    package_sort(names, compare_names);

    Array<String> said = {};
    for (s64 i = 0; i < names.count; i++) {
        String name = names[i];
        if (string_eq(name, skip)) continue;
        const Lock_Dependency *old = lock_line_named(before, name), *now = lock_line_named(after, name);
        String via = now ? via_text(a, now->via) : String{};
        String after_via = via.count ? string_printf(a, " via " STR_FMT, STR_ARG(via)) : str("");
        if (!old) {
            array_add(&said, string_printf(a, "added " STR_FMT " " STR_FMT STR_FMT, STR_ARG(name), STR_ARG(now->tag),
                                           STR_ARG(after_via)));
        } else if (!now) {
            array_add(&said, string_printf(a, "removed " STR_FMT " " STR_FMT ", which nothing needs now", STR_ARG(name),
                                           STR_ARG(old->tag)));
        } else if (!string_eq(old->tag, now->tag)) {
            array_add(&said, string_printf(a, "updated " STR_FMT " " STR_FMT " (was " STR_FMT ")" STR_FMT,
                                           STR_ARG(name), STR_ARG(now->tag), STR_ARG(old->tag), STR_ARG(after_via)));
        } else if (lock_line_moved(old, now)) {
            // The tag's the same, but not the library or its files: a mirror,
            // or a tag that moved since. Its words are said as the lock has
            // them, the marker between the URL and the checksum.
            array_add(&said, string_printf(a, "changed " STR_FMT " " STR_FMT ": " STR_FMT " (was " STR_FMT ")" STR_FMT,
                                           STR_ARG(name), STR_ARG(now->tag), STR_ARG(lock_words_shown(a, now)),
                                           STR_ARG(lock_words_shown(a, old)), STR_ARG(after_via)));
        } else if (!old->via.count && now->via.count) {
            array_add(&said, string_printf(a,
                                           STR_FMT " " STR_FMT " is no longer a direct dependency; it stays via "
                                                   STR_FMT,
                                           STR_ARG(name), STR_ARG(now->tag), STR_ARG(via)));
        } else if (old->via.count && !now->via.count) {
            array_add(&said, string_printf(a, STR_FMT " " STR_FMT " is a direct dependency now", STR_ARG(name),
                                           STR_ARG(now->tag)));
        } else if (!via_same_names(old->via, now->via)) {
            array_add(&said, string_printf(a, STR_FMT " " STR_FMT " is via " STR_FMT " now", STR_ARG(name),
                                           STR_ARG(now->tag), STR_ARG(via)));
        }
    }
    Array<String> result = package_in_arena(a, said);
    array_free(&said);
    array_free(&names);
    return result;
}

// The notes rig get and rig remove print last, after the lines that
// changed, about the copies rig vendor made in the project at
// `project_directory`'s modules/, each on a line of its own after a "\n",
// appended to *out, in their names' order: for each line of `before` that
// `after` hasn't, whose copy is still there, a module of the project's
// own now, which its programs find in modules/ before rig's, so the user
// must know it's there (`modules/json, which rig vendor made, is still
// there; delete it, or the project keeps using it`); and for each line of
// `after` whose copy isn't of its tree any more (vendored_copy's message,
// `modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to
// copy v0.2.0`), which a build refuses until rig vendor copies the line
// again. Nothing of the project's is deleted or written.
static void vendor_notes(Arena *a, String project_directory, Array<Lock_Dependency> before,
                         Array<Lock_Dependency> after, Array<u8> *out) {
    Array<Lock_Dependency> lines = {};
    for (s64 i = 0; i < after.count; i++) array_add(&lines, after.data[i]);
    for (s64 i = 0; i < before.count; i++) {
        if (!lock_line_named(after, before.data[i].name)) array_add(&lines, before.data[i]);
    }
    package_sort(lines, compare_lock_dependencies);
    for (s64 i = 0; i < lines.count; i++) {
        const Lock_Dependency *line = &lines.data[i];
        String stale = {};
        if (!lock_line_named(after, line->name)) {
            String marker = path_join(a, path_join(a, path_join(a, project_directory, str("modules")), line->name),
                                      str(VENDOR_MARKER));
            if (os_file_kind(marker) == FILE_KIND_NONE) continue;
            package_append(out, string_printf(a,
                                              "\nmodules/" STR_FMT ", which rig vendor made, is still there; delete "
                                              "it, or the project keeps using it",
                                              STR_ARG(line->name)));
        } else if (vendored_copy(a, project_directory, line, &stale) == VENDORED_STALE) {
            array_add(out, (u8)'\n');
            package_append(out, stale);
        }
    }
    array_free(&lines);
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
            url_escape(&out, c);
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

// How many of the first bytes of `path`, a file:// URL's directory decoded
// (file_url_path), are its root, by the host's rules and its text alone: on
// Linux a '/'; on Windows a drive with the separator after it, "C:/", or a
// separator, the current drive's root. 0 for a relative path. A drive
// alone, "C:" in "C:m", is no root: the path is relative to a directory
// its text doesn't say (path_absolute takes the project's on the
// project's drive, the drive's root on another), so it counts as one,
// kept as it is, which no ".." can pass. file_url_path refuses a Windows
// path that starts with two separators, a share's or a device's, so
// there's no other root.
static s64 file_path_root(String path) {
    if (HOST_IS_WINDOWS && starts_with_drive(path)) return path.count > 2 && is_separator(path.data[2], true) ? 3 : 2;
    return path.count > 0 && is_separator(path.data[0], HOST_IS_WINDOWS) ? 1 : 0;
}

bool library_lock_url(Arena *a, String library_url, String line_url, String *url, String *why) {
    if (package_starts_with(line_url, "https://")) return repo_url_normal(a, line_url, url, why);
    if (!package_starts_with(line_url, "file://")) {
        *url = line_url;
        return true;
    }
    String line_path = {};
    if (!file_url_path(a, line_url, &line_path, why)) return false;
    if (file_path_root(line_path)) {
        *url = line_url;
        return true;
    }
    // A relative directory is beside the library's own, which an https://
    // library hasn't: on its host it would name nothing anyone can reach.
    String shown = load_shown_name(a, line_url);
    if (!package_starts_with(library_url, "file://")) {
        *why = string_printf(a,
                             "'" STR_FMT "' is a relative file:// URL, which only a library from a file:// directory "
                             "can use",
                             STR_ARG(shown));
        return false;
    }
    String base = {};
    if (!file_url_path(a, library_url, &base, why)) return false;

    // The two joined, segment by segment: "." and empty ones dropped, and
    // each ".." taking away the segment before it, or kept when there's
    // none to take and the base is relative, so it still means the
    // project's lock's own "..".
    s64 root = file_path_root(base);
    Array<String> segments = {};
    String parts[] = {string_slice(base, root, base.count - root), line_path};
    bool above = false;
    for (String part : parts) {
        for (s64 start = 0; start <= part.count && !above;) {
            s64 end = start;
            while (end < part.count && !is_separator(part.data[end], HOST_IS_WINDOWS)) end++;
            String segment = string_slice(part, start, end - start);
            start = end + 1;
            if (segment.count == 0 || string_eq(segment, str("."))) continue;
            bool back = string_eq(segment, str(".."));
            if (back && segments.count && !string_eq(segments[segments.count - 1], str(".."))) {
                segments.count--;
            } else if (back && root) {
                above = true;
            } else {
                array_add(&segments, segment);
            }
        }
    }
    // What a ".." can't pass, as the messages name it: the base's root, or
    // the drive a drive-relative base starts with (file_path_root's 2).
    String library_shown = load_shown_name(a, library_url);
    String start = root == 2 ? string_printf(a, "the " STR_FMT " that " STR_FMT " starts with",
                                             STR_ARG(string_slice(base, 0, 2)), STR_ARG(library_shown))
                             : string_printf(a, STR_FMT "'s root", STR_ARG(library_shown));
    if (above) {
        array_free(&segments);
        *why = string_printf(a, "'" STR_FMT "' reaches above " STR_FMT, STR_ARG(shown), STR_ARG(start));
        return false;
    }
    // Nothing left of an absolute path is its root, '/' or a drive, which
    // is no library's directory (file_url_archive refuses '/' too); nor is
    // a drive alone, which a tag's "/TAG.tar.gz" after it would put at the
    // drive's root.
    if (root && !segments.count) {
        array_free(&segments);
        *why = string_printf(a, "'" STR_FMT "' names " STR_FMT ", not a library's directory", STR_ARG(shown),
                             STR_ARG(start));
        return false;
    }
    // Written back from the root, '/' between the segments: nothing left of
    // a relative path is the project's own directory, ".".
    Array<u8> joined = {};
    package_append(&joined, str("file://"));
    package_append(&joined, string_slice(base, 0, root));
    for (s64 i = 0; i < segments.count; i++) {
        if (i) array_add(&joined, (u8)'/');
        package_append(&joined, segments[i]);
    }
    if (!root && !segments.count) array_add(&joined, (u8)'.');
    *url = file_url_written(a, {joined.data, joined.count});
    array_free(&joined);
    array_free(&segments);
    return true;
}

// A line of the lock lock_resolve rebuilds, while it's rebuilt.
struct Resolved_Line {
    Lock_Dependency line;  // its words, its via unused until the end
    bool direct;           // one of the direct lines given
    Array<String> via;     // the direct lines that need it, in the order they were walked, on the heap
};

// Orders Resolved_Lines by their names' bytes, for qsort.
static int compare_resolved_lines(const void *x, const void *y) {
    return package_compare(((const Resolved_Line *)x)->line.name, ((const Resolved_Line *)y)->line.name);
}

// The line of `lines` named `name`, or null.
static Resolved_Line *resolved_named(Array<Resolved_Line> lines, String name) {
    for (s64 i = 0; i < lines.count; i++) {
        if (string_eq(lines.data[i].line.name, name)) return &lines.data[i];
    }
    return nullptr;
}

// The command a clash's message tells the user to type for the line `line`:
// rig get, --gitea when it's marked, then its URL as the lock writes it.
static String resolve_get_command(Arena *a, const Lock_Dependency *line) {
    return string_printf(a, "rig get %s" STR_FMT, line->gitea ? "--gitea " : "",
                         STR_ARG(load_shown_name(a, line->url)));
}

// Why `line`, in the closure of the direct line `direct`, can't join the
// lines `lines` (lock_resolve's clashes), into *why; true when it can,
// *settled then saying whether a direct line settles it (it joins nothing),
// and *joined the line of its name it joins, or null for a new one.
static bool resolve_meet(Arena *a, String project_directory, String own_module, Array<Resolved_Line> lines,
                         const Lock_Dependency *direct, const Lock_Dependency *line, String last, Array<String> *notes,
                         bool *settled, Resolved_Line **joined, String *why) {
    *settled = false;
    *joined = nullptr;
    String d = direct->name, name = line->name;
    String url = load_shown_name(a, line->url);
    if (string_eq(name, own_module)) {
        *why = string_printf(a, STR_FMT " wants a library named '" STR_FMT "', which is this project's own module",
                             STR_ARG(d), STR_ARG(name));
        return false;
    }
    Resolved_Line *other = resolved_named(lines, name);
    if (other && other->direct) {
        // The project's own line of the name settles it, at any tag, as the
        // user chose it; only another library under the name is a clash.
        const Lock_Dependency *r = &other->line;
        if (!same_library(a, project_directory, r->url, line->url)) {
            *why = string_printf(a,
                                 STR_FMT " wants " STR_FMT " from " STR_FMT ", but this project's " STR_FMT
                                 " is " STR_FMT "; to have both, rig remove " STR_FMT ", then " STR_FMT "@" STR_FMT
                                 " as NAME",
                                 STR_ARG(d), STR_ARG(name), STR_ARG(url), STR_ARG(name),
                                 STR_ARG(load_shown_name(a, r->url)), STR_ARG(name),
                                 STR_ARG(resolve_get_command(a, r)), STR_ARG(r->tag));
            return false;
        }
        bool told = last.count && (string_eq(last, d) || string_eq(last, name));
        if (told && !string_eq(r->tag, line->tag)) {
            array_add(notes, string_printf(a, "kept " STR_FMT " " STR_FMT ", which " STR_FMT " wants at " STR_FMT,
                                           STR_ARG(name), STR_ARG(r->tag), STR_ARG(d), STR_ARG(line->tag)));
        }
        *settled = true;
        return true;
    }
    if (other) {
        // An earlier direct line's: the same library, tag and files, or a
        // clash, said with the earlier one's words first.
        const Lock_Dependency *r = &other->line;
        String earlier = other->via[0];
        if (!same_library(a, project_directory, r->url, line->url)) {
            *why = string_printf(a,
                                 STR_FMT " wants " STR_FMT " from " STR_FMT " but " STR_FMT " wants it from " STR_FMT
                                 "; two libraries can't share a name in a project",
                                 STR_ARG(earlier), STR_ARG(name), STR_ARG(load_shown_name(a, r->url)), STR_ARG(d),
                                 STR_ARG(url));
            return false;
        }
        if (!string_eq(r->tag, line->tag)) {
            *why = string_printf(a,
                                 STR_FMT " wants " STR_FMT " " STR_FMT " but " STR_FMT " wants " STR_FMT " " STR_FMT
                                 "; run " STR_FMT "@TAG to choose one",
                                 STR_ARG(earlier), STR_ARG(name), STR_ARG(r->tag), STR_ARG(d), STR_ARG(name),
                                 STR_ARG(line->tag), STR_ARG(resolve_get_command(a, r)));
            return false;
        }
        if (!string_eq(r->checksum, line->checksum)) {
            *why = string_printf(a,
                                 STR_FMT " and " STR_FMT " want " STR_FMT " " STR_FMT
                                 " with different checksums, " STR_FMT " and " STR_FMT
                                 "; its tag has moved since one of them locked it",
                                 STR_ARG(earlier), STR_ARG(d), STR_ARG(name), STR_ARG(r->tag), STR_ARG(r->checksum),
                                 STR_ARG(line->checksum));
            return false;
        }
        *joined = other;
        return true;
    }
    // A new line: unless another name has the library already, its URL or
    // its files (#253: a library has one name in a project), or is its
    // name in another case (project_read_lock refuses both in a lock).
    for (s64 i = 0; i < lines.count; i++) {
        const Lock_Dependency *r = &lines.data[i].line;
        if (lock_names_differ_in_case_alone(r->name, name)) {
            *why = string_printf(a,
                                 STR_FMT " wants a library named '" STR_FMT "', which differs from '" STR_FMT
                                 "', in rig.lock, only in case; names in a lock must differ in more",
                                 STR_ARG(d), STR_ARG(name), STR_ARG(r->name));
            return false;
        }
        if (same_library(a, project_directory, r->url, line->url) || string_eq(r->checksum, line->checksum)) {
            *why = string_printf(a,
                                 STR_FMT " wants " STR_FMT " " STR_FMT " as '" STR_FMT "', which rig.lock has as '"
                                         STR_FMT "'; a library has one name in a project",
                                 STR_ARG(d), STR_ARG(url), STR_ARG(line->tag), STR_ARG(name), STR_ARG(r->name));
            return false;
        }
    }
    return true;
}

bool lock_resolve(Arena *a, String project_directory, String own_module, Array<Lock_Dependency> direct, String last,
                  Lock_Reader read, void *context, Array<Lock_Dependency> *lines, Array<String> *notes, String *why) {
    *lines = {};
    *notes = {};
    // The direct lines first, as given but their via, in the order they're
    // walked: by name, `last` after the others.
    Array<Resolved_Line> resolved = {};
    for (s64 i = 0; i < direct.count; i++) {
        Lock_Dependency line = direct.data[i];
        line.via = {};
        array_add(&resolved, Resolved_Line{line, true, {}});
    }
    package_sort(resolved, compare_resolved_lines);
    for (s64 i = 0; i + 1 < resolved.count; i++) {
        if (!string_eq(resolved[i].line.name, last)) continue;
        Resolved_Line target = resolved[i];
        memmove(resolved.data + i, resolved.data + i + 1, (size_t)(resolved.count - 1 - i) * sizeof(Resolved_Line));
        resolved[resolved.count - 1] = target;
        break;
    }

    // Each direct line's closure, breadth first: `queue` the lines met, the
    // lines of each lock read after them, and `met` their names, D's own
    // first, so a line of a name met already under D is skipped (a cycle,
    // or a farther lock's line of a name a nearer one has).
    Array<String> notes_found = {};
    Array<Lock_Dependency> queue = {};
    Array<String> met = {};
    bool ok = true;
    s64 directs = resolved.count;
    for (s64 d = 0; d < directs && ok; d++) {
        Lock_Dependency walked = resolved[d].line;
        queue.count = 0;
        met.count = 0;
        array_add(&met, walked.name);
        Array<Lock_Dependency> read_lines = {};
        ok = read(context, a, &walked, &read_lines, why);
        for (s64 i = 0; ok && i < read_lines.count; i++) array_add(&queue, read_lines.data[i]);
        for (s64 q = 0; ok && q < queue.count; q++) {
            Lock_Dependency line = queue[q];
            bool seen = false;
            for (s64 i = 0; i < met.count && !seen; i++) seen = string_eq(met[i], line.name);
            if (seen) continue;
            array_add(&met, line.name);
            bool settled = false;
            Resolved_Line *joined = nullptr;
            ok = resolve_meet(a, project_directory, own_module, resolved, &walked, &line, last, &notes_found, &settled,
                              &joined, why);
            if (!ok || settled) continue;
            if (joined) {
                array_add(&joined->via, walked.name);
            } else {
                line.via = {};
                line.line = 0;
                Resolved_Line added = {line, false, {}};
                array_add(&added.via, walked.name);
                array_add(&resolved, added);
            }
            // Followed: the lines its own lock reaches are D's too.
            ok = read(context, a, &line, &read_lines, why);
            for (s64 i = 0; ok && i < read_lines.count; i++) array_add(&queue, read_lines.data[i]);
        }
    }

    // The lines, sorted by name, each via's names sorted by bytes, into the
    // arena.
    Array<Lock_Dependency> result = {};
    if (ok) {
        for (s64 i = 0; i < resolved.count; i++) {
            Lock_Dependency line = resolved[i].line;
            line.via = package_in_arena(a, resolved[i].via);
            package_sort(line.via, compare_names);
            array_add(&result, line);
        }
        package_sort(result, compare_lock_dependencies);
        *lines = package_in_arena(a, result);
        *notes = package_in_arena(a, notes_found);
    }
    for (s64 i = 0; i < resolved.count; i++) array_free(&resolved[i].via);
    array_free(&resolved);
    array_free(&result);
    array_free(&notes_found);
    array_free(&queue);
    array_free(&met);
    return ok;
}

// A library's tree rig get fetched (Lock_Trees): the target's, or one whose
// own lock it read and the cache lacked. Installed once the lock resolves.
struct Fetched_Tree {
    String name, tag;           // its lock line's, for the order it's installed in and its messages
    String checksum;            // its files', checked against its line's
    String source;              // fetch_files' *source: the archive's path or URL
    Array<Archive_File> files;  // the target's: get_library's *files, its caller's to free; the others' in the arena
};

// The lock that gave a line its checksum, for the message of a fetched
// tree whose files have another (read_library_lock): `library`'s own, or,
// when it's empty, the project's, which gives the direct lines theirs.
struct Lock_Giver {
    String checksum;
    String library;
};

// rig get's and rig remove's Lock_Reader context (issue #255): where a
// library's own lock is read from, and the trees rig get fetched to read
// theirs, which get_library installs once the lock resolves, so a clash,
// or a dependency that can't be fetched, stores nothing.
struct Lock_Trees {
    String cache;              // the cache's directory (cache_directory)
    bool fetch;                // rig get: a tree the cache lacks is fetched; rig remove: it's refused
    String project_directory;  // which relative file:// URLs are the project's from
    Net_Get_Once get_once;     // how an https:// archive is fetched (fetch_files)
    Array<Fetched_Tree> fetched;  // on the heap; the target's files get_library's caller's, the others' in the arena
    // On the heap: the direct lines' checksums, then each one a library's
    // lock gave first.
    Array<Lock_Giver> givers;
};

// Reads the rig.lock of the library of lock line `library`, from the first
// of these places that has its tree (Lock_Reader; spec 10.9):
//   - the trees rig get fetched (the target's, and those fetched below),
//     whose lock is named `SOURCE's rig.lock` in messages, as library_name
//     names it;
//   - the cache, CACHE/sha256-X/rig.lock, trusted by its directory's name,
//     as a build trusts it;
//   - in rig get, fetched and checked (fetch_checked), said as rig fetch
//     says it, the lock named in a checksum's mismatch being the one that
//     gave the line (`json's rig.lock`), or the project's (`rig.lock`); in
//     rig remove, `'chess' (v1.1.0) isn't in the cache, and rig remove
//     reads its rig.lock; run rig fetch first` (remove_read_library_lock
//     says a tree rig fetch can't fetch before this is reached).
// A tree with no rig.lock has no dependencies. One that isn't right is said
// as project_read_lock says it, after its place; its module line and its
// lines' via are ignored, as the project's lock settles who needs what.
// Each line's URL is made the project's (library_lock_url), a refusal said
// at the line, `PLACE:LINE: REASON`.
static bool read_library_lock(void *context, Arena *a, const Lock_Dependency *library, Array<Lock_Dependency> *lines,
                              String *why) {
    Lock_Trees *trees = (Lock_Trees *)context;
    *lines = {};
    const Fetched_Tree *tree = nullptr;
    for (s64 i = 0; i < trees->fetched.count && !tree; i++) {
        if (string_eq(trees->fetched[i].checksum, library->checksum)) tree = &trees->fetched.data[i];
    }
    String lock = {}, text = {};
    bool has_lock = false;
    String directory = cache_tree_path(a, trees->cache, library->checksum);
    if (!tree && os_file_kind(directory) == FILE_KIND_DIRECTORY) {
        lock = path_join(a, directory, str("rig.lock"));
        has_lock = os_file_kind(lock) != FILE_KIND_NONE;
        if (has_lock && !os_read_file(a, lock, &text)) {
            *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(lock),
                                 STR_ARG(os_error_message(a)));
            return false;
        }
    } else {
        if (!tree && !trees->fetch) {
            *why = string_printf(a,
                                 STR_FMT " isn't in the cache, and rig remove reads its rig.lock; run rig fetch "
                                         "first",
                                 STR_ARG(dependency_shown(a, library)));
            return false;
        }
        if (!tree) {
            // The lock that gave the line its checksum: a library's, or,
            // for a direct line, the project's.
            String giver = str("rig.lock");
            for (s64 i = 0; i < trees->givers.count; i++) {
                const Lock_Giver *g = &trees->givers.data[i];
                if (!string_eq(g->checksum, library->checksum)) continue;
                if (g->library.count) giver = string_printf(a, STR_FMT "'s rig.lock", STR_ARG(g->library));
                break;
            }
            Array<Archive_File> files = {};
            String source = {};
            if (!fetch_checked(a, trees->project_directory, library, giver, trees->get_once, &files, &source, why)) {
                array_free(&files);
                return false;
            }
            Array<Archive_File> kept = package_in_arena(a, files);
            array_free(&files);
            array_add(&trees->fetched, Fetched_Tree{library->name, library->tag, library->checksum, source, kept});
            tree = &trees->fetched.data[trees->fetched.count - 1];
        }
        lock = string_printf(a, STR_FMT "'s rig.lock", STR_ARG(tree->source));
        for (s64 i = 0; i < tree->files.count && !has_lock; i++) {
            if (!string_eq(tree->files.data[i].path, str("rig.lock"))) continue;
            text = tree->files.data[i].data;
            has_lock = true;
        }
    }
    if (!has_lock) return true;

    Project own = {};
    if (!project_read_lock(a, lock, text, &own, why)) return false;
    Array<Lock_Dependency> read = {};
    for (s64 i = 0; i < own.dependencies.count; i++) {
        Lock_Dependency line = own.dependencies[i];
        String reason = {};
        if (!library_lock_url(a, library->url, line.url, &line.url, &reason)) {
            array_free(&read);
            *why = string_printf(a, STR_FMT ":%lld: " STR_FMT, STR_ARG(lock), (long long)line.line, STR_ARG(reason));
            return false;
        }
        line.via = {};
        array_add(&read, line);
        bool given = false;
        for (s64 k = 0; k < trees->givers.count && !given; k++) {
            given = string_eq(trees->givers[k].checksum, line.checksum);
        }
        if (!given) array_add(&trees->givers, Lock_Giver{line.checksum, library->name});
    }
    *lines = package_in_arena(a, read);
    array_free(&read);
    return true;
}

// Orders Fetched_Trees by their names' bytes, for qsort: the order
// get_library installs them in.
static int compare_fetched_trees(const void *x, const void *y) {
    return package_compare(((const Fetched_Tree *)x)->name, ((const Fetched_Tree *)y)->name);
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

// Writes `project`'s lock with its dependency lines replaced by `lines`
// (lock_write_dependencies), as rig get and rig remove write it: beside
// itself, rig.lock.partial-PID, then renamed over itself (os_replace_file),
// so a build reading it meanwhile reads the old one or the new one. With no
// lock, the project is the current directory, and rig get's lock is made
// there. A lock that is a link (to a lock kept elsewhere, as some keep their
// dotfiles) is written beside the file it reaches, and renamed over that,
// so the link stays a link and the file is the one that changes, its mode
// kept (os_replace_file). False with *why, the whole of a message, the
// partial file removed and the lock left as it was.
static bool lock_write_file(Arena *a, const Project *project, Array<Lock_Dependency> lines, String *why) {
    String lock = project->lock_path.count ? project->lock_path : path_join(a, project->directory, str("rig.lock"));
    String text = {};
    if (project->lock_path.count && !os_read_file(a, lock, &text)) {
        *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(lock), STR_ARG(os_error_message(a)));
        return false;
    }
    String target = project->lock_path.count ? os_real_path(a, lock) : lock;
    String partial = string_printf(a, STR_FMT ".partial-%llu", STR_ARG(target), (unsigned long long)os_process_id());
    if (!os_write_file(partial, lock_write_dependencies(a, text, lines)) || !os_replace_file(partial, target)) {
        // A link's target is named, as it's beside the target that the
        // writing failed.
        String reason = os_error_message(a);
        if (os_file_kind(lock) != FILE_KIND_LINK) {
            *why = string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(lock), STR_ARG(reason));
        } else {
            *why = string_printf(a, "cannot write '" STR_FMT "', which '" STR_FMT "' links to: " STR_FMT,
                                 STR_ARG(target), STR_ARG(lock), STR_ARG(reason));
        }
        os_remove_tree(partial);
        return false;
    }
    return true;
}

// Says rig get failed with `message`, into *error (command_get_in's), which
// command_get prints after `rig: error: `: one message for each failure.
static void get_error(String *error, String message) {
    *error = message;
}

// rig get's work once its words are read (command_get): `asked`, its URL
// as the lock writes it, marked a Gitea or Forgejo server's when its gitea
// is set (--gitea), named `name` when `named` (as NAME), into the lock of
// `project`, with the lines its own lock reaches (lock_resolve). Its files
// are added to *files, which the caller frees. Its archive, and those of
// the libraries whose locks it must read and the cache lacks, are fetched
// with `get_once` (fetch_files), and what it did is *said, or why it
// failed *error (command_get_in). Returns the exit status.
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
    Fetch_Command get = {true, named ? name : String{}};
    if (!fetch_files(a, project->directory, &library, &get, files, &source, &why, get_once)) {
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
        // A name of other case alone, which no lock may hold beside it
        // (project_read_lock), as rig vendor's copies would share a
        // directory on Windows.
        if (lock_names_differ_in_case_alone(other->name, name)) {
            get_error(error, string_printf(a,
                                           "'" STR_FMT "' differs from '" STR_FMT "', which rig.lock has, only in "
                                           "case; choose another name with as NAME",
                                           STR_ARG(name), STR_ARG(other->name)));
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

    String cache = {};
    if (!cache_directory(a, &cache, &why)) {
        get_error(error, why);
        return 1;
    }

    // The lock rebuilt (lock_resolve): its direct lines, the ones without
    // via, the name's replaced by the line asked for, and every line their
    // libraries' own locks reach. Their locks are read from the trees
    // fetched, the target's first, then the cache's, and the trees the
    // cache lacks are fetched; a clash, or a tree that can't be fetched or
    // checked, stops it here, with nothing stored.
    Lock_Dependency line = {};
    Get_Change change = get_lock_line(old, name, &library, checksum, &line);
    Lock_Trees trees = {cache, true, project->directory, get_once, {}, {}};
    array_add(&trees.fetched, Fetched_Tree{name, tag, checksum, source, *files});
    Array<Lock_Dependency> direct = {};
    for (s64 i = 0; i < project->dependencies.count; i++) {
        const Lock_Dependency *other = &project->dependencies.data[i];
        if (other->via.count || string_eq(other->name, name)) continue;
        array_add(&direct, *other);
        array_add(&trees.givers, Lock_Giver{other->checksum, {}});
    }
    array_add(&direct, line);
    Array<Lock_Dependency> lines = {};
    Array<String> notes = {};
    bool resolved = lock_resolve(a, project->directory, project->own_module, direct, name, read_library_lock, &trees,
                                 &lines, &notes, &why);
    array_free(&direct);
    array_free(&trees.givers);
    if (!resolved) {
        array_free(&trees.fetched);
        get_error(error, why);
        return 1;
    }

    // The trees first, in their names' order, so the lock never names one
    // that couldn't be stored. One that fails stops it before the lock is
    // written; those installed already stay, checked and harmless.
    package_sort(trees.fetched, compare_fetched_trees);
    for (s64 i = 0; i < trees.fetched.count; i++) {
        const Fetched_Tree *tree = &trees.fetched.data[i];
        if (!cache_install(a, cache, tree->checksum, tree->files, &why)) {
            Lock_Dependency installed = {};
            installed.name = tree->name;
            installed.tag = tree->tag;
            get_error(error, string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(dependency_shown(a, &installed)),
                                           STR_ARG(why)));
            array_free(&trees.fetched);
            return 1;
        }
    }
    array_free(&trees.fetched);

    // What changed: the line asked for, said first, then each other line,
    // then the clashes a direct line settled that concern it.
    Array<u8> out = {};
    if (change == GET_ALREADY) {
        package_append(&out, string_printf(a, STR_FMT " " STR_FMT " is in rig.lock already", STR_ARG(name),
                                           STR_ARG(tag)));
    } else if (change == GET_DIRECT) {
        package_append(&out, string_printf(a, STR_FMT " " STR_FMT " is a direct dependency now", STR_ARG(name),
                                           STR_ARG(tag)));
    } else if (change == GET_MARKED) {
        package_append(&out, string_printf(a, STR_FMT " " STR_FMT " is marked gitea now", STR_ARG(name),
                                           STR_ARG(tag)));
    } else if (change == GET_UNMARKED) {
        package_append(&out, string_printf(a, STR_FMT " " STR_FMT " is no longer marked gitea", STR_ARG(name),
                                           STR_ARG(tag)));
    } else if (change == GET_UPDATED) {
        package_append(&out, string_printf(a, "updated " STR_FMT " " STR_FMT " (was " STR_FMT ")", STR_ARG(name),
                                           STR_ARG(tag), STR_ARG(old->tag)));
    } else {
        package_append(&out, string_printf(a, "added " STR_FMT " " STR_FMT, STR_ARG(name), STR_ARG(tag)));
    }
    // A line that was via another library, marked or moved to another tag,
    // is a direct one now too, which GET_DIRECT's own text says.
    if (old && old->via.count && change != GET_DIRECT) package_append(&out, str("; it's a direct dependency now"));
    Array<String> changes = lock_changes(a, project->dependencies, lines, name);
    for (s64 i = 0; i < changes.count; i++) {
        array_add(&out, (u8)'\n');
        package_append(&out, changes[i]);
    }
    for (s64 i = 0; i < notes.count; i++) {
        array_add(&out, (u8)'\n');
        package_append(&out, notes[i]);
    }
    // Then the copies rig vendor made of lines that went, or of a tree
    // another than their line's now (vendor_notes).
    vendor_notes(a, project->directory, project->dependencies, lines, &out);
    String told = string_copy(a, {out.data, out.count});
    array_free(&out);

    // The lines rebuilt are the lock's already: nothing to write, even in a
    // lock whose lines aren't aligned.
    if (lock_lines_equal(project->dependencies, lines)) {
        *said = told;
        return 0;
    }
    if (!lock_write_file(a, project, lines, &why)) {
        get_error(error, why);
        return 1;
    }
    *said = told;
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
    // hand, and rig fetch fetches it. The VS Code extension's Add Library
    // makes this check and the URL's scheme's below, in these words
    // (validateTarget in editors/vscode/libraries.js): a change to either
    // goes there too.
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

// rig remove's Lock_Reader context (command_remove_in): read_library_lock's,
// with no fetching, the project's lock's lines, which rig fetch fetches, and
// whether it failed, so a lock that can't be read is told from
// lock_resolve's clashes.
struct Remove_Reader {
    Lock_Trees trees;
    Array<Lock_Dependency> locked;
    bool failed;
};

// rig remove's Lock_Reader: read_library_lock, from the cache alone,
// noting a failure in the context's Remove_Reader. A tree the cache lacks
// of a line no line of the project's lock has the checksum of is one rig
// fetch can't fetch: only a library's lock names it, as json's names its
// utf8 v1.2.0 once the direct utf8 v2.0.0 that settled it is gone. So it's
// said with the rig get that can, `'utf8' (v1.2.0), which json's rig.lock
// names, isn't in the cache, and rig fetch fetches only rig.lock's lines;
// run rig get URL@v1.2.0 first`.
static bool remove_read_library_lock(void *context, Arena *a, const Lock_Dependency *library,
                                     Array<Lock_Dependency> *lines, String *why) {
    Remove_Reader *reader = (Remove_Reader *)context;
    bool locked = false;
    for (s64 i = 0; i < reader->locked.count && !locked; i++) {
        locked = string_eq(reader->locked[i].checksum, library->checksum);
    }
    if (!locked && os_file_kind(cache_tree_path(a, reader->trees.cache, library->checksum)) != FILE_KIND_DIRECTORY) {
        // A line the project's lock hasn't came from a library's lock, which
        // read_library_lock noted as its giver.
        String giver = {};
        for (s64 i = 0; i < reader->trees.givers.count && !giver.count; i++) {
            if (string_eq(reader->trees.givers[i].checksum, library->checksum)) giver = reader->trees.givers[i].library;
        }
        *lines = {};
        *why = string_printf(a,
                             STR_FMT ", which " STR_FMT "'s rig.lock names, isn't in the cache, and rig fetch fetches "
                                     "only rig.lock's lines; run rig get %s" STR_FMT "@" STR_FMT " first",
                             STR_ARG(dependency_shown(a, library)), STR_ARG(giver), library->gitea ? "--gitea " : "",
                             STR_ARG(library->url), STR_ARG(library->tag));
        reader->failed = true;
        return false;
    }
    bool ok = read_library_lock(&reader->trees, a, library, lines, why);
    if (!ok) reader->failed = true;
    return ok;
}

int command_remove(Arena *a, Array<String> words, void (*print_usage)()) {
    // No net_permit: rig remove reads the cache alone, and net.h's gate
    // stops any connection it would open.
    String said = {}, error = {};
    int status = command_remove_in(a, words, print_usage, str("."), &said, &error);
    if (said.count) printf(STR_FMT "\n", STR_ARG(said));
    if (error.count) package_error(error);
    return status;
}

int command_remove_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error) {
    *said = {};
    *error = {};
    if (words.count != 1) {
        print_usage();
        return 2;
    }
    String name = words[0];

    Project project = {};
    String why = {};
    if (!project_find_in(a, directory, &project, &why)) {
        *error = why;
        return 1;
    }
    if (!project.lock_path.count) {
        *error = string_printf(a, "there's no rig.lock in '" STR_FMT "' or above it; there's nothing to remove",
                               STR_ARG(project.directory));
        return 1;
    }
    // Only a direct line is the user's to remove: a via line is the
    // libraries' that need it, and goes with the last of them.
    const Lock_Dependency *old = lock_line_named(project.dependencies, name);
    if (!old) {
        *error = string_printf(a, "there's no '" STR_FMT "' in rig.lock", STR_ARG(load_shown_name(a, name)));
        return 1;
    }
    if (old->via.count) {
        *error = string_printf(a,
                               "'" STR_FMT "' is " STR_FMT " dependency, not this program's; rig remove takes it out "
                               "once nothing needs it",
                               STR_ARG(name), STR_ARG(lock_via_owners(a, old->via)));
        return 1;
    }

    // The lock rebuilt (lock_resolve) from the direct lines left, each
    // library's own lock read from the cache: a tree it lacks, or a clash,
    // stops it here, with nothing written. With no direct line left, no
    // lock is read, and no cache is needed, as rig fetch needs none for a
    // lock with nothing to fetch. No line is rig get's target, so there are
    // no notes.
    Array<Lock_Dependency> direct = {};
    for (s64 i = 0; i < project.dependencies.count; i++) {
        const Lock_Dependency *line = &project.dependencies.data[i];
        if (!line->via.count && line != old) array_add(&direct, *line);
    }
    String cache = {};
    if (direct.count && !cache_directory(a, &cache, &why)) {
        array_free(&direct);
        *error = why;
        return 1;
    }
    Remove_Reader reader = {{cache, false, project.directory, nullptr, {}, {}}, project.dependencies, false};
    Array<Lock_Dependency> lines = {};
    Array<String> notes = {};
    bool resolved = lock_resolve(a, project.directory, project.own_module, direct, {}, remove_read_library_lock,
                                 &reader, &lines, &notes, &why);
    array_free(&reader.trees.fetched);
    array_free(&reader.trees.givers);
    if (!resolved && !reader.failed) {
        // A clash is NAME's line's to answer for, `utf8 can't go: `, only
        // when the lock with it resolves: it's the one NAME settled. One
        // the lock has already, as a hand merge can leave it, is said as rig
        // get says it. When the lock with NAME's line can't be read (NAME's
        // own tree not in the cache), which it is can't be told, so that's
        // said: it says what to fetch first.
        array_add(&direct, *old);
        Remove_Reader again = {{cache, false, project.directory, nullptr, {}, {}}, project.dependencies, false};
        Array<Lock_Dependency> kept = {};
        String also = {};
        bool settled = lock_resolve(a, project.directory, project.own_module, direct, {}, remove_read_library_lock,
                                    &again, &kept, &notes, &also);
        array_free(&again.trees.fetched);
        array_free(&again.trees.givers);
        if (settled) {
            why = string_printf(a, STR_FMT " can't go: " STR_FMT, STR_ARG(name), STR_ARG(why));
        } else if (again.failed) {
            why = also;
        }
    }
    array_free(&direct);
    if (!resolved) {
        *error = why;
        return 1;
    }

    // What changed: NAME's line first, gone, or kept via a library that
    // needs it, said as lock_changes says a line that's no longer direct,
    // and when that library's lock has it at another tag, URL or checksum,
    // as lock_changes says that, then that it's no longer direct.
    Array<u8> out = {};
    const Lock_Dependency *now = lock_line_named(lines, name);
    if (!now) {
        package_append(&out, string_printf(a, "removed " STR_FMT " " STR_FMT, STR_ARG(name), STR_ARG(old->tag)));
    } else {
        Lock_Dependency before = *old, after = *now;
        Array<String> changed = lock_changes(a, {&before, 1, 1}, {&after, 1, 1}, {});
        package_append(&out, changed[0]);
        if (lock_line_moved(old, now)) package_append(&out, str("; it's no longer a direct dependency"));
    }
    // Then each other line that changed.
    Array<String> changes = lock_changes(a, project.dependencies, lines, name);
    for (s64 i = 0; i < changes.count; i++) {
        array_add(&out, (u8)'\n');
        package_append(&out, changes[i]);
    }
    // Then the copies rig vendor made of the lines that went, or of a tree
    // another than their line's now (vendor_notes).
    vendor_notes(a, project.directory, project.dependencies, lines, &out);
    String told = string_copy(a, {out.data, out.count});
    array_free(&out);

    // The lock always changes: NAME's line goes, or loses being direct.
    if (!lock_write_file(a, &project, lines, &why)) {
        *error = why;
        return 1;
    }
    *said = told;
    return 0;
}

String vendor_marker(Arena *a, const Lock_Dependency *line) {
    return string_printf(a, "%s" STR_FMT " " STR_FMT " " STR_FMT " " STR_FMT "\n", VENDOR_MARKER_START,
                         STR_ARG(line->name), STR_ARG(line->url), STR_ARG(line->tag), STR_ARG(line->checksum));
}

// What rig vendor does with one line of the lock (command_vendor_in),
// decided before anything is written.
enum Vendor_Action {
    VENDOR_ALREADY,  // its copy is there, unchanged, at its checksum: left
    VENDOR_NEW,      // there's nothing at PROJECT/modules/NAME: copied there
    VENDOR_REPLACE,  // its copy is there, unchanged, at another checksum: replaced
};

struct Vendor_Line {
    const Lock_Dependency *line;
    Vendor_Action action;
    String old_tag, old_checksum;  // VENDOR_REPLACE's: those the old copy's marker gives
};

// Decides what rig vendor does with lock line `line` (Vendor_Action), into
// *plan, looking at PROJECT/modules/NAME, `modules`'s NAME, and, for a
// line to copy, its tree in the cache, *cache, found once one is needed
// (cache_directory), so a project whose copies are all there needs none.
// False with *why, the whole message, for a line rig vendor refuses:
//   - a NAME that is no directory holding a marker of the line's name, a
//     module of the project's own or a file: `'PROJECT/modules/json' isn't a
//     copy rig vendor made; move it away to vendor json`;
//   - a copy whose files, the marker left out, no longer have the marker's
//     checksum, edited since: `'PROJECT/modules/json' has changed since rig
//     vendor wrote it; move it away to vendor json again`, or one that can't
//     be hashed, `cannot check 'PROJECT/modules/json': REASON`
//     (tree_hash_directory's, a link in it say);
//   - the cache directory (cache_directory);
//   - a tree the cache lacks: `'json' (v0.1.0) isn't in the cache; run rig
//     fetch, then rig vendor` (it never fetches: only rig get and rig fetch
//     reach the network); a link at the tree's name, or a file, as a build
//     says it: `'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX;
//     delete it and run rig fetch`, or `... isn't a directory in the cache,
//     at CACHE/sha256-HEX; ...`;
//   - a tree that isn't its checksum's any more, tree_verified's message, as
//     rig fetch --verify says it: what's copied gets committed, so it's
//     hashed from the disk, not trusted by its name as a build trusts it;
//   - a tree holding a .rig-vendor of its own at its top, as a vendored
//     copy published as a library would: `'json' (v0.1.0) has a .rig-vendor
//     at its top, the name of rig vendor's marker; it can't be vendored`.
//     The marker would take its place in the copy, which then never hashes
//     back to the line's checksum. On Windows the name is found in any
//     case, as the marker's write would land on a .RIG-VENDOR too.
static bool vendor_check(Arena *a, String modules, String *cache, const Lock_Dependency *line, Vendor_Line *plan,
                         String *why) {
    *plan = {line, VENDOR_NEW, {}, {}};
    String copy = path_join(a, modules, line->name);
    File_Kind kind = os_file_kind(copy);
    if (kind != FILE_KIND_NONE) {
        String text = {};
        Lock_Dependency marker = {};
        bool made = kind == FILE_KIND_DIRECTORY &&
                    os_read_file(a, path_join(a, copy, str(VENDOR_MARKER)), &text) &&
                    vendor_marker_read(a, text, &marker) && string_eq(marker.name, line->name);
        if (!made) {
            *why = string_printf(a, "'" STR_FMT "' isn't a copy rig vendor made; move it away to vendor " STR_FMT,
                                 STR_ARG(copy), STR_ARG(line->name));
            return false;
        }
        String checksum = {}, reason = {};
        if (!tree_hash_directory(a, copy, str(VENDOR_MARKER), {}, &checksum, &reason)) {
            *why = string_printf(a, "cannot check '" STR_FMT "': " STR_FMT, STR_ARG(copy), STR_ARG(reason));
            return false;
        }
        if (!string_eq(checksum, marker.checksum)) {
            *why = string_printf(a,
                                 "'" STR_FMT "' has changed since rig vendor wrote it; move it away to vendor " STR_FMT
                                 " again",
                                 STR_ARG(copy), STR_ARG(line->name));
            return false;
        }
        if (string_eq(marker.checksum, line->checksum)) {
            plan->action = VENDOR_ALREADY;
            return true;
        }
        plan->action = VENDOR_REPLACE;
        plan->old_tag = marker.tag;
        plan->old_checksum = marker.checksum;
    }
    if (!cache->count && !cache_directory(a, cache, why)) return false;
    String tree = cache_tree_path(a, *cache, line->checksum);
    File_Kind tree_kind = os_file_kind(tree);
    if (tree_kind == FILE_KIND_NONE) {
        *why = string_printf(a, STR_FMT " isn't in the cache; run rig fetch, then rig vendor",
                             STR_ARG(dependency_shown(a, line)));
        return false;
    }
    // Anything else there that isn't a directory, a link or a file put by
    // hand, is said as a build says it: rig fetch would only refuse it.
    if (tree_kind == FILE_KIND_LINK) {
        *why = string_printf(a, STR_FMT " is a link in the cache, at " STR_FMT "; delete it and run rig fetch",
                             STR_ARG(dependency_shown(a, line)), STR_ARG(tree));
        return false;
    }
    if (tree_kind != FILE_KIND_DIRECTORY) {
        *why = string_printf(a, STR_FMT " isn't a directory in the cache, at " STR_FMT "; delete it and run rig fetch",
                             STR_ARG(dependency_shown(a, line)), STR_ARG(tree));
        return false;
    }
    if (!tree_verified(a, line, tree, why)) return false;
    if (os_file_kind(path_join(a, tree, str(VENDOR_MARKER))) != FILE_KIND_NONE) {
        *why = string_printf(a,
                             STR_FMT " has a .rig-vendor at its top, the name of rig vendor's marker; it can't be "
                                     "vendored",
                             STR_ARG(dependency_shown(a, line)));
        return false;
    }
    return true;
}

// `cannot write 'PATH': MESSAGE`, the system's MESSAGE for what just failed.
static String vendor_cannot_write(Arena *a, String path) {
    return string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
}

// Copies the files below `from`, a tree in the cache, into `to`, which is
// made, with the directories they need, byte for byte. Each file is read
// in an arena of its own, freed once it's written, so a tree of many files
// holds one's bytes at a time. False with *why, the path that failed and
// the system's reason. The tree was hashed just before (vendor_check), so
// it holds files and directories alone; anything else met, the cache
// having changed since, a link or an entry gone say, is refused as `'PATH'
// in the cache isn't a file or a directory`.
static bool vendor_copy_files(Arena *a, String from, String to, String *why) {
    if (!os_make_directory(to)) {
        *why = vendor_cannot_write(a, to);
        return false;
    }
    Array<String> names = {};
    if (!os_list_directory(a, from, &names)) {
        *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(from), STR_ARG(os_error_message(a)));
        array_free(&names);
        return false;
    }
    bool ok = true;
    for (s64 i = 0; ok && i < names.count; i++) {
        String source = path_join(a, from, names[i]);
        String target = path_join(a, to, names[i]);
        File_Kind kind = os_file_kind(source);
        if (kind == FILE_KIND_DIRECTORY) {
            ok = vendor_copy_files(a, source, target, why);
        } else if (kind == FILE_KIND_FILE) {
            Arena file = arena_make();
            String data = {};
            if (!os_read_file(&file, source, &data)) {
                *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(source),
                                     STR_ARG(os_error_message(a)));
                ok = false;
            } else if (!os_write_file(target, data)) {
                *why = vendor_cannot_write(a, target);
                ok = false;
            }
            arena_free(&file);
        } else {
            *why = string_printf(a, "'" STR_FMT "' in the cache isn't a file or a directory", STR_ARG(source));
            ok = false;
        }
    }
    array_free(&names);
    return ok;
}

void (*vendor_install_after_write)(String partial) = nullptr;
void (*vendor_install_before_rename)(String partial, String copy) = nullptr;

// Puts `plan`'s line's tree from `cache` in `modules`, as NAME, by these
// steps, so PROJECT/modules/NAME is always a whole copy, the old or the
// new, never part of one, and no build ever finds a half-written one:
//   1. its files go into modules/.NAME.partial-PID/ (a name that's no
//      module's, a '.' first, so never found by an #import), then its
//      marker, and that directory is hashed back, the marker left out,
//      which must give the line's checksum, as cache_install checks what it
//      wrote;
//   2. an old copy (VENDOR_REPLACE) is renamed to modules/.NAME.old-PID;
//   3. the new one is renamed to modules/NAME;
//   4. the old one is removed.
// False with *why when a step failed: the partial directory is removed and
// the old copy put back, as it was (cannot write 'PATH': MESSAGE, the path
// that failed, or `what was written has the checksum sha256-X, not
// sha256-Y`). When step 3 failed and the old copy can't be renamed back
// either, it's left where it is, which *why then says, after the reason:
// `; the old copy is at 'PROJECT/modules/.json.old-PID': move it back to
// modules/json`. True with *left set when it's done but the old copy
// couldn't be removed: `cannot remove 'PATH': MESSAGE; delete it`, the copy
// in place.
static bool vendor_install(Arena *a, String modules, String cache, const Vendor_Line *plan, String *why,
                           String *left) {
    const Lock_Dependency *line = plan->line;
    unsigned long long pid = (unsigned long long)os_process_id();
    String copy = path_join(a, modules, line->name);
    String partial = path_join(a, modules, string_printf(a, "." STR_FMT ".partial-%llu", STR_ARG(line->name), pid));
    String old = path_join(a, modules, string_printf(a, "." STR_FMT ".old-%llu", STR_ARG(line->name), pid));
    if (!os_make_directories(modules)) {
        *why = vendor_cannot_write(a, modules);
        return false;
    }
    // One of this process's id can only be a killed rig's that had it.
    os_remove_tree(partial);
    bool ok = vendor_copy_files(a, cache_tree_path(a, cache, line->checksum), partial, why);
    if (ok && vendor_install_after_write) vendor_install_after_write(partial);
    String marker = path_join(a, partial, str(VENDOR_MARKER));
    if (ok && !os_write_file(marker, vendor_marker(a, line))) {
        *why = vendor_cannot_write(a, marker);
        ok = false;
    }
    String written = {};
    if (ok) ok = tree_hash_directory(a, partial, str(VENDOR_MARKER), {}, &written, why);
    if (ok && !string_eq(written, line->checksum)) {
        *why = string_printf(a, "what was written has the checksum " STR_FMT ", not " STR_FMT, STR_ARG(written),
                             STR_ARG(line->checksum));
        ok = false;
    }
    bool replace = plan->action == VENDOR_REPLACE;
    if (ok && replace) {
        os_remove_tree(old);
        if (!os_rename_directory(copy, old)) {
            *why = vendor_cannot_write(a, copy);
            ok = false;
        }
    }
    if (ok && vendor_install_before_rename) vendor_install_before_rename(partial, copy);
    if (ok && !os_rename_directory(partial, copy)) {
        *why = vendor_cannot_write(a, copy);
        if (replace && !os_rename_directory(old, copy)) {
            *why = string_printf(a, STR_FMT "; the old copy is at '" STR_FMT "': move it back to modules/" STR_FMT,
                                 STR_ARG(*why), STR_ARG(old), STR_ARG(line->name));
        }
        ok = false;
    }
    if (!ok) {
        os_remove_tree(partial);
        return false;
    }
    if (replace && !os_remove_tree(old)) {
        *left = string_printf(a, "cannot remove '" STR_FMT "': " STR_FMT "; delete it", STR_ARG(old),
                              STR_ARG(os_error_message(a)));
    }
    return true;
}

int command_vendor(Arena *a, Array<String> words, void (*print_usage)()) {
    // No net_permit: rig vendor copies from the cache alone, and net.h's
    // gate stops any connection it would open.
    String said = {}, error = {};
    int status = command_vendor_in(a, words, print_usage, str("."), &said, &error);
    if (said.count) printf(STR_FMT "\n", STR_ARG(said));
    if (error.count) package_error(error);
    return status;
}

int command_vendor_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error) {
    *said = {};
    *error = {};
    if (words.count) {
        print_usage();
        return 2;
    }
    Project project = {};
    String why = {};
    if (!project_find_in(a, directory, &project, &why)) {
        *error = why;
        return 1;
    }
    if (!project.lock_path.count) {
        *error = string_printf(a, "there's no rig.lock in '" STR_FMT "' or above it; rig get makes one",
                               STR_ARG(project.directory));
        return 1;
    }

    // Every line is checked before anything is written: one refused stops
    // rig vendor with modules/ as it was.
    String modules = path_join(a, project.directory, str("modules"));
    String cache = {};
    Array<Vendor_Line> plan = {};
    for (s64 i = 0; i < project.dependencies.count; i++) {
        Vendor_Line line = {};
        if (!vendor_check(a, modules, &cache, &project.dependencies.data[i], &line, &why)) {
            array_free(&plan);
            *error = why;
            return 1;
        }
        array_add(&plan, line);
    }

    // Then each line, in the lock's order, said as it's done. A failure
    // stops it there, the copies made before it staying: each is whole and
    // the lock's. It's said after the library's name and tag, as rig fetch
    // says a tree it can't install, since a checksum or a path in the
    // cache doesn't name the library. A copy made whose old copy can't be
    // removed stops it there too, with status 1, its line said: the lines
    // after it are left undone, for the user to delete the old copy first.
    Array<u8> out = {};
    int status = 0;
    for (s64 i = 0; i < plan.count && !status; i++) {
        const Lock_Dependency *line = plan[i].line;
        String told = {};
        if (plan[i].action == VENDOR_ALREADY) {
            told = string_printf(a, STR_FMT " " STR_FMT " is vendored already", STR_ARG(line->name),
                                 STR_ARG(line->tag));
        } else {
            String left = {};
            if (!vendor_install(a, modules, cache, &plan[i], &why, &left)) {
                *error = string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(dependency_shown(a, line)), STR_ARG(why));
                status = 1;
                break;
            }
            told = string_printf(a, "vendored " STR_FMT " " STR_FMT, STR_ARG(line->name), STR_ARG(line->tag));
            // The old copy's tag, or, at the line's tag (a tag that moved,
            // a mirror's other files), its checksum, which tells it apart.
            if (plan[i].action == VENDOR_REPLACE) {
                String was = string_eq(plan[i].old_tag, line->tag) ? plan[i].old_checksum : plan[i].old_tag;
                told = string_printf(a, STR_FMT " (was " STR_FMT ")", STR_ARG(told), STR_ARG(load_shown_name(a, was)));
            }
            if (left.count) {
                *error = left;
                status = 1;
            }
        }
        if (out.count) array_add(&out, (u8)'\n');
        package_append(&out, told);
    }
    *said = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&plan);
    return status;
}
