// package.h: the commands of a project's libraries (issue #253, spec 10.1
// and 10.9): rig fetch, which fills the cache (cache.h) with the trees a
// project's rig.lock names, each checked against its checksum; rig get,
// which adds a library to the lock, or moves it to another tag, fetching it
// as rig fetch does; and (issue #255) the lock rebuilt from the libraries'
// own locks, every line they reach marked via the direct lines that need
// it (lock_resolve, library_lock_url), with what changed in it
// (lock_changes); rig remove, which takes a library out, reading the cache
// alone; and rig vendor, which copies the locked trees from the cache into
// the project's modules/. This is the only code of rig
// that fetches anything: a build never calls it, so it never opens a
// connection (load.h finds a library in the cache alone), and the network
// code (net.h) is reached only from here, through fetch_files.
//
// A library is fetched from its lock line's URL at its tag. This rig takes
// file:// URLs, a directory holding one archive per tag, TAG.tar.gz, as a
// mirror or a test keeps them (file_url_archive), and https:// URLs of a
// repository on a host it knows, or on a Gitea or Forgejo server the line
// marks, whose archive of a tag is at a URL of the host's own
// (host_archive_url), fetched over HTTPS by net.h's https_get.

#pragma once

#include "archive.h"  // Archive_File
#include "base.h"
#include "load.h"  // Lock_Dependency, Project
#include "net.h"  // Net_Get_Once

// The archive the file:// URL `url` names for `tag`, in the arena: the
// directory after file://, then TAG.tar.gz in it, so a tag holding '/'
// (release/1.0) is in a subdirectory. The directory's %XX escapes are
// decoded, two hex digits of either case each, so a lock line, whose words
// a space would split, can name one holding a space (%20) or a '%' (%25).
// '/' separates on both hosts, '\' too on Windows. A relative directory is
// relative to `project_directory`, the project's (absolute), so a project
// can keep its archives beside its lock, and every checkout finds them:
// file://archives/rig-json. An absolute one stays as it is:
// file:///srv/mirror/rig-json, and on Windows file://C:/mirror/rig-json or
// file:///C:/mirror/rig-json (the '/' before a drive dropped). The result is
// absolute, with the host's separators (path_absolute), and the file needn't
// exist. False with *why, the URL shown as load_shown_name shows a name:
//   'file://x%2' has a bad escape            ('%' without two hex digits)
//   'file://x%00' holds a zero byte, which no path can
//   'file://' names no directory
//   'file:////h/s' names a network share or a device; rig reads file:// archives only from local directories
//   'https://x' isn't a file:// URL
// the network share or device on Windows alone, for a directory starting
// with two separators (\\server\share, \\.\pipe, \\?\C:): a committed
// lock must not reach a server, nor a device.
bool file_url_archive(Arena *a, String project_directory, String url, String tag, String *archive, String *why);

// The lock's form of the repository URL `url`, an https:// one, into
// *normal, in the arena (spec 10.9): url_parse's (net.h), its host in lower
// case and no :443, its path escaped, then without the '/'s after it and
// a ".git" after it, until neither is left, so https://GitHub.com/o/r.git/
// and https://github.com/o/r/.git are https://github.com/o/r. rig
// get writes a URL so into the lock, and two lines' URLs are one
// repository when their forms are one. False with *why: url_parse's
// reason, or for a query or a fragment, which name no repository, the URL
// shown as url_parse shows it (url_shown),
//   'https://h/o/r?x=1' has a query or a fragment; a repository's URL has neither
bool repo_url_normal(Arena *a, String url, String *normal, String *why);

// A library where rig get and rig fetch fetch it from (spec 10.9): the
// repository or directory at `url`, at the tag `tag`, and whether its line
// has the gitea marker, a Gitea or Forgejo server's (`gitea`,
// Lock_Dependency.gitea, rig get --gitea). rig fetch has one from each
// lock line, rig get from its words.
struct Library_Source {
    String url, tag;
    bool gitea;
};

// The command a library is fetched for, which chooses the words of
// fetch_files' and host_archive_url's messages: rig fetch's, for a lock
// line, or rig get's, which name no library (rig get may not know its name
// yet), and whose suggested command keeps the name `as NAME` gave, when
// it's a module's name and not Preload.
struct Fetch_Command {
    bool get;        // rig get; else rig fetch
    String as_name;  // rig get's `as NAME`; empty when it had none
};

// The archive URL of `library`, a repository's at an https:// URL, into
// *archive_url, in the arena (spec 10.9), the URL taken in its lock form
// (repo_url_normal) and its path's segments, between its '/'s, read:
//   github.com    OWNER/REPO             https://github.com/OWNER/REPO/archive/refs/tags/TAG.tar.gz
//   gitlab.com    GROUP/.../PROJECT      https://gitlab.com/GROUP/.../PROJECT/-/archive/TAG/PROJECT-TAG'.tar.gz
//   codeberg.org, gitea.com, and a host whose line has the gitea marker
//   (Library_Source.gitea), a Gitea or Forgejo server's:
//                 OWNER/REPO             https://HOST[:PORT]/OWNER/REPO/archive/TAG.tar.gz
// The host is known by its name alone, in lower case: www.github.com is
// another. GitLab's groups nest, so its PROJECT is the last segment, and
// none is `-`, which starts GitLab's own routes, nor empty, `.` or `..`,
// which a server would take out; TAG' is the tag with each
// '/' as '-', as the file's name is the host's to ignore. In a path the
// tag keeps its '/'s, and every byte outside RFC 3986's path characters
// (pchar) is '%' and two upper-case hex digits: `#` %23, `%` %25, a
// letter outside ASCII its UTF-8 bytes so.
//
// False with *why, the whole of a message. A host rig doesn't know, with
// no marker, and a host it knows, with one, are said in rig get's words
// when `command` is rig get, naming --gitea, the command it suggests with
// ` as NAME` after it when rig get had one that is a module's name and not
// Preload, else in a lock line's, which rig fetch says after the
// library's name and tag:
//   'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); for a Gitea or
//     Forgejo server, write rig get --gitea https://git.example.org/me/rig-x@v1
//   'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); a Gitea or
//     Forgejo server's line in rig.lock has gitea after its URL, as rig get --gitea writes it
//   'codeberg.org' is a host rig knows; leave out --gitea
//   'codeberg.org' is a host rig knows, so its line in rig.lock takes no gitea
// and alike from both, the URL as given (url_shown) and the host with its
// port:
//   'https://github.com/me' isn't a repository on github.com; write https://github.com/OWNER/REPO
//   (https://gitlab.com/GROUP/PROJECT for GitLab, https://HOST/OWNER/REPO for the others)
// or repo_url_normal's reason. A tag is a lock line's (lock_tag_is_valid),
// which the caller checked.
bool host_archive_url(Arena *a, const Library_Source *library, const Fetch_Command *command, String *archive_url,
                      String *why);

// The files of `library`, appended to *files: its archive read and
// unpacked, every entry checked (archive_files), its top directory
// removed. Nothing is written: the caller checks the files' checksum
// (tree_hash) and installs them (cache_install). *source is what messages
// name the archive by: for a file:// URL its path (file_url_archive), for
// an https:// one its archive's URL (host_archive_url). An https:// URL's
// archive is fetched (https_get, net.h, which only rig get and rig fetch
// may reach), whole, into the arena, as a file:// one is read. The files'
// bytes are in the arena, which the caller frees once the tree is
// installed (an archive may unpack to 1 GiB); *files itself grows on the
// heap, for the caller's array_free. `command` is the one that asks, for
// an https:// URL's messages (host_archive_url).
//
// False with *why. When the archive was read but isn't one rig takes,
// *source is set, and *why is archive_files' reason, which a message says
// as `SOURCE: WHY`. Otherwise *source is empty, and *why is the rest of a
// message that starts with the library's name and tag, `'greet' (v9)`,
// starting with its own ": ":
//   : cannot read 'PATH': MESSAGE                (the archive isn't there)
//   : 'file://x%2' has a bad escape              (file_url_archive's)
//   : 'h' isn't a host rig knows ...             (host_archive_url's, in a lock line's words)
//   : cannot fetch ARCHIVE_URL: REASON           (https_get's reason)
//   : https://github.com/o/rig-x has no tag 'v9', or isn't a public repository (HTTP 404 from URL)
//   : https://gitlab.com/o/x has no tag 'v9', or isn't a public repository (redirected to
//     https://gitlab.com/users/sign_in)
// the first of the last two for a 404 or a 410, URL being the one that
// answered, after any redirects (for GitHub, codeload.github.com's); the
// second for a fetch redirected to GitLab's sign-in page, whatever that
// answers, which is how gitlab.com answers for a project that isn't there
// or isn't public. An https:// URL's refusals and failures, when rig get
// asks, are the whole of a message, in rig get's words: rig get may not
// know the library's name yet, so it says them without one. `get_once` is
// the transport https_get is given: the host's (net_get_once), or a unit
// test's fake one.
bool fetch_files(Arena *a, String project_directory, const Library_Source *library, const Fetch_Command *command,
                 Array<Archive_File> *files, String *source, String *why, Net_Get_Once get_once);

// rig fetch [--verify] (spec 10.1, 10.9): `words`, the words after "fetch",
// are nothing or --verify. Its project is the nearest rig.lock from the
// current directory up (project_find_in); with none, it's
// `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one`,
// and a lock that can't be read or isn't right is said as a build says it.
// Then each dependency line, in the lock's order:
//   - a tree the cache holds already is left as it is; with --verify it's
//     hashed again from the disk (tree_hash_directory), and `verified NAME
//     TAG` printed when it has its checksum still, else
//     `rig: error: 'greet' (v0.1.0) has changed in the cache, at TREE: its
//     files' checksum is sha256-X; delete it and run rig fetch`, the tree
//     left as it is: a command asked to check changes nothing;
//   - else its files are fetched (fetch_files), their checksum must be the
//     lock's, `rig: error: 'greet' (v0.1.0) from URL has the checksum
//     sha256-X, but rig.lock says sha256-Y; nothing was stored` if it isn't,
//     and the tree is installed (cache_install), printing `fetched NAME
//     TAG`.
// A line that fails doesn't stop the others. The lines printed go to
// stdout, the errors, each `rig: error: ...`, to stderr. Returns the exit
// status: 0 when every line was fetched or was there (and verified), 1 when
// any failed, or there's no lock, or the lock can't be read or isn't
// right, or there's no cache directory (cache_directory's reason), and 2,
// with the usage, for any other words.
int command_fetch(Arena *a, Array<String> words, void (*print_usage)());

// The lock text `text`, one project_read_lock accepts, with `dependency`'s
// line set (spec 10.9), in the arena: the line of its name replaced, or a
// new one added. Everything but the dependency lines is kept byte for
// byte: a byte-order mark, comments and blank lines, the format line and
// the module line, each line's own line break, and a last line's lack of
// one (unless a line comes after it, when it gets the file's). The
// dependency lines are all written again, as rig get writes a lock:
//   - sorted by their names' bytes, into the places the dependency lines
//     had, and, for a new line, one more right after the last of them (else
//     after the module line, else after the format line). In a sorted lock
//     a new line so goes right before the first line whose name sorts after
//     its own, below any comment above that line, or after the last line;
//     a lock whose lines were out of order, after a hand edit or a merge,
//     comes out sorted;
//   - in aligned columns: name, URL, the gitea marker (a column only when
//     some line has it, spaces on the lines without), tag, checksum, then
//     `via LIST` (`via`, a space, the names joined by ',') when the line
//     has one, each column but a line's last padded with spaces to the
//     longest entry of the column in the lock (in UTF-8 characters, not
//     bytes), then two spaces, so no line ends in a space, and a lock of
//     one line has its words two spaces apart. A longer name or URL so
//     realigns every line, which the maintainer chose over smaller diffs,
//     for a lock that reads as a table;
//   - each ending in the file's line break: "\r\n" when its first line
//     break is, else "\n".
// The line set is `dependency`'s words, its marker and its via joined by
// ','; the line it replaces loses its own via (a library rig get was asked
// for is a direct dependency) and its own marker, and every other line
// keeps its words, its marker and its via included. A text with no format
// line, the empty one when there's no lock yet, is a new lock:
// "# rig.lock: written by rig get; commit it", "rig.lock 1", then the line.
// It's text's dependency lines with `dependency`'s set, written by
// lock_write_dependencies.
String lock_set_dependency(Arena *a, String text, const Lock_Dependency *dependency);

// The lock text `text`, one project_read_lock accepts, with its dependency
// lines replaced by `lines` (in any order), in the arena (issue #255): the
// lines sorted by their names' bytes into the places the old ones had, one
// more place right after the last of those for each line more (else after
// the module line, else after the format line, when there's none), and the
// places left over, the last ones, dropped, so a comment between two lines
// stays where it was. Everything else is kept byte for byte, and the lines
// are written as lock_set_dependency writes them: aligned, their via the
// names joined by ',' in the order given, ending in the file's line break.
// A text with no format line (none, or `touch rig.lock`'s) is a new lock,
// "# rig.lock: written by rig get; commit it" and "rig.lock 1" after it,
// then the lines; with none, the header alone.
String lock_write_dependencies(Arena *a, String text, Array<Lock_Dependency> lines);

// Whether the dependency lines `x` and `y` are the same words, in any
// order: one line of each name, with the same URL, tag, checksum, marker and
// via, its names in the same order. rig get writes nothing when the lines
// rebuilt are the ones read (lock_resolve), however the lock is aligned; a
// via in another order is written again, sorted. rig remove always changes
// the lock, as NAME's line goes or loses being direct.
bool lock_lines_equal(Array<Lock_Dependency> x, Array<Lock_Dependency> y);

// What changed from the dependency lines `before` to `after`, a line of
// text for each name whose line did, in the names' byte order, but
// `skip`'s (rig get's target, or the line rig remove takes out, which the
// command says on its own), in the arena:
//   added utf8 v1.2.0 via json                       (or `added utf8 v1.2.0`, a direct one)
//   removed utf8 v1.2.0, which nothing needs now
//   updated utf8 v1.3.0 (was v1.2.0) via json        (no via for a direct one)
//   changed utf8 v1.2.0: file://B/utf8 sha256-B (was file://A/utf8 sha256-A) via json
//   utf8 v1.2.0 is via chess,json now                (its via changed alone)
//   utf8 v1.2.0 is no longer a direct dependency; it stays via json
//   utf8 v1.2.0 is a direct dependency now
// the via names as `after` has them. `changed` is for a line at the same
// tag with another URL, marker or checksum (a mirror, or a tag that moved
// since), its words as the lock writes them, " gitea" after a marked
// line's URL, said instead of any change of its via; and `updated`, for a
// line at another tag, instead of any other change. A via whose names are
// the same in another order is no change.
Array<String> lock_changes(Arena *a, Array<Lock_Dependency> before, Array<Lock_Dependency> after, String skip);

// The URL in a project's lock of the line URL `line_url` of the rig.lock of
// the library at `library_url` (spec 10.9), into *url, in the arena:
//   - an https:// one is taken in its lock form (repo_url_normal);
//   - an absolute file:// one stays as it is: on Linux one whose directory
//     starts with '/', on Windows one with a drive or a separator first;
//   - a relative file:// one is beside the library: the directory of
//     `library_url`, a file:// one, and its own, each decoded
//     (file_url_archive's rules), joined with '/', "." dropped and each
//     ".." taking away the segment before it, then written back as
//     file_url_written writes one. By the text alone: nothing is looked at
//     on the disk. A ".." a relative library's directory can't take away
//     is kept, as the project's lock means it (file://../../a/json's
//     file://../utf8 is file://../../a/utf8), and nothing left is the
//     project's own directory, file://.; so a mirror, or a checkout,
//     keeps a library's dependencies beside it.
// Any other is returned as it is (project_read_lock takes none). False with
// *why, without the lock's path and line, which the caller adds:
// repo_url_normal's or file_url_archive's reason, or
//   'file://../utf8' is a relative file:// URL, which only a library from a file:// directory can use
//   'file://../../../x' reaches above file:///m/json's root
//   'file://..' names file:///json's root, not a library's directory
// the first in an https:// library's lock, whose relative directory would
// name nothing on its host; the second for a ".." past an absolute
// library directory's root, its drive or '/'; the third for a join that
// ends at that root, which file_url_archive would refuse too, or name a
// drive's whole disk.
bool library_lock_url(Arena *a, String library_url, String line_url, String *url, String *why);

// Reads the dependency lines of the rig.lock of `library`, a line of a
// project's lock or of a library's (spec 10.9), into *lines, in the arena,
// their URLs made the project's (library_lock_url); none for a library
// that has no lock. False with *why, the whole of a message. rig get's
// reads the cache, or the files it fetched; a unit test's reads a table.
// `context` is the reader's own.
typedef bool (*Lock_Reader)(void *context, Arena *a, const Lock_Dependency *library, Array<Lock_Dependency> *lines,
                            String *why);

// The dependency lines of a project's lock rebuilt (issue #255, spec
// 10.9) from `direct`, its direct lines, the ones the user chose (any via
// they have ignored), and each library's own rig.lock, read with `read`
// (given `context`): into *lines, in the arena, sorted by name, the direct
// lines with no via, and each line their libraries need, at any depth,
// via the direct lines it's under, their names sorted by bytes. So a via
// line never goes stale: rig get and rig remove both rebuild them, and a
// hand-merged via is repaired.
//
// The direct lines are walked in name order, but `last` (rig get's
// target; empty for rig remove), which is walked last, so a clash names it
// second. For each direct line D, its own lock's lines, then the lines of
// the locks of those it adds, breadth first, at any depth, each line L:
//   - named as D, or as a line already met under D (a cycle, or a nearer
//     lock's line of the name: the nearer wins), is skipped;
//   - named as a direct line R that is the same library (same_library, any
//     tag) is settled by it, and isn't followed: its lock isn't read, as
//     R's own stands for it. When the tags differ and `last` is D or R,
//     *notes gets `kept utf8 v2.0.0, which json wants at v1.2.0`;
//   - named as a line R an earlier D' added is D's too, R's via gaining D,
//     when it's the same library at the same tag and checksum, and is
//     followed, so the lines its lock reaches gain D too;
//   - named as no line, and the same library as none of another name,
//     joins as a line via D, its words and marker L's, and is followed.
// Anything else is a clash (one version of each library), false with
// *why, D' being R's first via name, and nothing in *lines:
//   json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get URL@TAG to choose one
//   json and chess want utf8 v1.2.0 with different checksums, sha256-A and sha256-B; its tag has moved since one
//     of them locked it
//   json wants utf8 from file://A/utf8 but chess wants it from file://B/utf8; two libraries can't share a name in
//     a project
//   json wants utf8 from file://A/utf8, but this project's utf8 is file://B/utf8; to have both, rig remove utf8,
//     then rig get file://B/utf8@v1 as NAME
//   json wants file://A/utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one name in a
//     project
//   json wants a library named 'chess', which is this project's own module
// the first three D' with R's words, then D with L's; the fourth R's
// direct line, its URL and tag the command to type; the fifth for a
// library another line has under another name (same_library, or the same
// checksum); the sixth for `own_module`, the project's own module's name.
// URL is R's as the lock writes it, with --gitea before it when R has the
// marker. Or the reader's *why, as it says it. `project_directory` is the
// project's, which relative file:// URLs are resolved from to compare them
// (same_library).
bool lock_resolve(Arena *a, String project_directory, String own_module, Array<Lock_Dependency> direct, String last,
                  Lock_Reader read, void *context, Array<Lock_Dependency> *lines, Array<String> *notes, String *why);

// `url` as a lock line keeps it, in the arena (spec 10.9): a file:// URL as
// rig get is given it, its directory as the user wrote it, its bytes as
// they are, written so that file_url_archive reads it back as that
// directory and it stays one word of its line: '\' (on Windows, where it
// separates) as '/', a space as %20, a '%' as %25, and a control byte as %
// and two upper-case hex digits (a tab %09, DEL %7F). Bytes outside ASCII
// stay as they are, UTF-8. Any other URL is returned as it is: an https://
// one is already written as a URL.
String file_url_written(Arena *a, String url);

// The name rig get gives the library at `url` whose files are `files`
// (fetch_files'), in the arena: the `module NAME` line of its own rig.lock,
// at the top of its tree, when it has one, else the last segment of its
// URL, a '/' after it ignored, without a "rig-" in front (file://m/rig-json
// is json) unless that would leave nothing. The library's lock is read as a
// project's (project_read_lock), its dependency lines checked too, which
// rig get then follows once the library is named (lock_resolve, through
// package.cpp's read_library_lock); one that isn't right is false with *why,
// `SOURCE's rig.lock:LINE: MESSAGE`, `source` being what messages name the
// archive by (fetch_files' *source). A name from the URL that isn't a
// module's is false with *why
//   'my-lib', from file://x/rig-my-lib, isn't a module's name; choose one with as NAME
// (a lock's module line is a module's name already).
bool library_name(Arena *a, String url, String source, Array<Archive_File> files, String *name, String *why);

// Whether rig get marks the line of `library`, at an https:// URL, in
// `project`'s lock as a Gitea or Forgejo server's (spec 10.9): when its
// gitea is set (--gitea), or when its host is one rig doesn't know and a
// line of the lock is the same repository (repo_url_normal) marked
// already, so a line rig get --gitea wrote is updated without it. A marked line of a
// host rig knows, which only a hand edit writes, gives no marker: rig get
// writes that line without it.
bool get_marks_gitea(Arena *a, const Project *project, const Library_Source *library);

// What rig get does to the lock (get_lock_line), and what it says of it on
// stdout.
enum Get_Change {
    GET_ADDED,     // a new line: `added NAME TAG`
    GET_UPDATED,   // the name's line, at another tag: `updated NAME TAG (was OLD)`
    GET_MARKED,    // the name's line at its tag, the marker added: `NAME TAG is marked gitea now`
    GET_UNMARKED,  // the name's line at its tag, the marker dropped: `NAME TAG is no longer marked gitea`
    GET_DIRECT,    // the name's line at its tag and marker, its via dropped: `NAME TAG is a direct dependency now`
    GET_ALREADY,   // the name's line is the one asked for: `NAME TAG is in rig.lock already`, nothing
                   // written unless the other lines, rebuilt, differ from the lock's (lock_lines_equal)
};

// The line rig get writes for `library`, named `name`, its files' checksum
// `checksum`, marked when its gitea is set (get_marks_gitea), into *line,
// with no via, where the lock's line of the name is `old` (nullptr when
// there's none). Returns what writing it changes: a line at its tag
// with another marker is GET_MARKED or GET_UNMARKED, its via, if it had
// one, dropped too.
Get_Change get_lock_line(const Lock_Dependency *old, String name, const Library_Source *library, String checksum,
                         Lock_Dependency *line);

// rig get [--gitea] URL@TAG [as NAME] (spec 10.1, 10.9): adds the library
// at URL, tag TAG, to the project's rig.lock, or moves the line of its name
// to TAG, fetching it as rig fetch does and putting its tree in the cache;
// and follows its own rig.lock (issue #255): the lines it reaches, at any
// depth, join the lock via the direct dependencies that need them, their
// trees fetched and stored too (lock_resolve).
// `words` are the words after "get". --gitea, only before the URL, says
// the URL's host is a Gitea or Forgejo server, which its line then marks
// (host_archive_url). The word splits at its last '@'; with none, or
// nothing after it, it's `'WORD' names no tag; write URL@TAG, as in rig get
// file://archives/rig-json@v0.1.0`. The URL is written into the lock as
// file_url_written writes a file:// one, and repo_url_normal an https://
// one, and a relative file:// one is the project's, as the lock's are, not
// the current directory's. The project is the nearest rig.lock from the
// current directory up (project_find_in); with none, rig.lock is made in
// the current directory.
//
// In order, each failure `rig: error: MESSAGE` with status 1 and nothing
// written, neither the lock nor the cache:
//   - the URL and the tag, each UTF-8, `the URL isn't UTF-8` or `the tag
//     isn't UTF-8`, and by a lock line's rules (load.h); --gitea with a
//     file:// URL, `--gitea marks a Gitea or Forgejo server's https:// URL,
//     not a file:// one`; an https:// URL's form (repo_url_normal);
//   - the project's lock, as rig fetch reads it;
//   - the library's files (fetch_files): for an https:// URL, its host and
//     its shape (host_archive_url), the URL marked as get_marks_gitea says,
//     then its archive fetched, each failure said alone, in rig get's
//     words, `cannot fetch ARCHIVE_URL: REASON`, or for a missing tag or
//     repository `URL has no tag 'TAG', or isn't a public repository (HTTP
//     404 from URL)` (fetch_files' forms); for a file:// URL, said as
//     rig fetch says them, the library named by as NAME or its URL's last
//     segment until its files name it; and for both, an archive rig doesn't
//     take, `SOURCE: WHY`, SOURCE its path or its URL; then a module.rig at
//     their top, `SOURCE: it has no module.rig in its top directory, so
//     it's no Rig module`;
//   - the name: as NAME's, else library_name's, which must be a module's,
//     `'x-y' isn't a module's name; choose another with as NAME`, not
//     `'Preload' is always rig's; choose another name with as NAME`, nor the
//     project's own module, `'shapes' is this project's own module; choose
//     another name with as NAME`;
//   - the lock's lines: another library under the name, `'greet' is
//     already URL; choose another name with as NAME`, or the library under
//     another name, `URL is already in rig.lock as 'greet'; a library has
//     one name in a project` (two names would compile it twice, with two
//     copies of its types that don't match). Two file:// URLs are one
//     library when they name one directory, however it's spelled (a '/'
//     after it, file:/// before a drive, relative or absolute, and on
//     Windows the case of its letters), and two https:// URLs when their
//     lock forms are one (repo_url_normal: a line written by hand may have
//     .git or upper-case letters in its host); the name's line then keeps
//     the lock's spelling. Another directory or repository holding the same
//     files, their checksum another line's, is the same library under
//     another name too, `'g2' (v1) has the files of 'greet', which rig.lock
//     has already, its checksum the same; a library has one name in a
//     project`;
//   - the name's line at the same URL and tag with another checksum: the
//     tag has moved since it was locked, which is what the checksum is
//     there to catch, so it's said as rig fetch says it, `'greet' (v0.1.0)
//     from URL has the checksum sha256-X, but rig.lock says sha256-Y;
//     nothing was stored`, and the line must be removed by hand to take the
//     new files;
//   - the cache directory (cache_directory);
//   - the lock rebuilt (lock_resolve): its direct lines, those without via,
//     the name's replaced by the line asked for (with no via: a library
//     asked for is a direct dependency), and each library's own lock, read
//     from the files fetched for it, else from the cache, else fetched and
//     checked as rig fetch does, said as it says it, but for a checksum
//     that isn't the one the library's lock gave, `'utf8' (v1.2.0) from URL
//     has the checksum sha256-X, but json's rig.lock says sha256-Y; nothing
//     was stored`; a lock that isn't right, `PLACE:LINE: MESSAGE`, PLACE
//     `SOURCE's rig.lock` for fetched files and the lock's path in the
//     cache; a line's URL the project's lock can't have (library_lock_url);
//     and lock_resolve's clashes, as `json wants utf8 v1.2.0 but chess wants
//     utf8 v2.0.0; run rig get URL@TAG to choose one`.
// Then each tree fetched, the library's and those of the lines its lock
// reaches, is installed (cache_install), in their names' order, and only
// then the lock written (lock_write_dependencies), so it never names a tree
// that couldn't be stored (one that fails stops it there, those installed
// already staying, checked and harmless): to rig.lock.partial-PID beside
// it, then renamed over it (os_replace_file), so a reader sees the old lock
// or the new one, never half of one. A lock that is a link is written
// beside the file it reaches, and renamed over that file (os_real_path), so
// the link stays a link. When the lines rebuilt are the lock's already
// (lock_lines_equal), nothing is written, even in a lock that isn't
// aligned; a line asked for that has a via is written without it. An empty
// rig.lock, as `touch rig.lock` makes, is taken for a new one.
//
// What it did, on stdout, a line each: first get_lock_line's Get_Change,
// `added NAME TAG`, `updated NAME TAG (was OLD)`, `NAME TAG is marked gitea
// now`, `NAME TAG is no longer marked gitea`, `NAME TAG is a direct
// dependency now` (its via dropped), or `NAME TAG is in rig.lock already`,
// with `; it's a direct dependency now` after the second to fourth when the
// line had a via; then lock_changes' lines for the others, `added utf8
// v1.2.0 via json` say; then lock_resolve's notes, `kept utf8 v2.0.0, which
// json wants at v1.2.0`; then the notes about the copies rig vendor made
// in PROJECT/modules, as rig remove says them (command_remove): of a line
// that went, `modules/json, which rig vendor made, is still there; delete
// it, or the project keeps using it`, and of a line whose tree isn't the
// copy's (vendored_copy, load.h), `modules/greet is rig vendor's copy of
// greet v0.1.0; run rig vendor to copy v0.2.0`, which a build refuses.
// Returns the exit status: 0, 1 on a failure, and 2, with the usage, for
// no URL (--gitea alone among them), `as` with no name after it, or any
// other word (--gitea after the URL, or twice, among them).
int command_get(Arena *a, Array<String> words, void (*print_usage)());

// command_get's work once the network is permitted, for its unit test: the
// project found from `directory` (rig get's is "."), an https:// URL's
// archive fetched with `get_once` (net_get_once, or a unit test's fake
// transport), what it did, the lines command_get prints on stdout, joined
// by "\n", in *said (empty on a failure), and why it failed, the message
// command_get prints after `rig: error: `, in *error (empty unless the
// status is 1).
// Returns command_get's exit status.
int command_get_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, Net_Get_Once get_once,
                   String *said, String *error);

// rig remove NAME (spec 10.1, 10.9; issue #255): takes the direct
// dependency NAME out of the project's rig.lock, with the lines nothing
// needs once it's gone, the via lines rebuilt (lock_resolve) from the
// direct lines left and their libraries' own locks, read from the cache.
// It never fetches anything (it doesn't call net_permit, so net.h's gate
// stops any connection), and never touches the cache, which every project
// shares and nothing prunes. `words` are the words after "remove": exactly
// one, NAME; any other count is 2, with the usage. The project is the
// nearest rig.lock from the current directory up (project_find_in).
//
// In order, each failure `rig: error: MESSAGE` with status 1 and nothing
// written:
//   - the lock: with none, `there's no rig.lock in 'DIR' or above it;
//     there's nothing to remove`, DIR the current directory, absolute; one
//     that can't be read or isn't right, as a build says it;
//   - NAME: not in the lock, `there's no 'json' in rig.lock` (NAME as
//     load_shown_name shows it); a via line, which goes once nothing needs
//     it, `'utf8' is json's dependency, not this program's; rig remove takes
//     it out once nothing needs it`, the via names as lock_via_owners lists
//     them;
//   - the cache directory (cache_directory), when a direct line is left
//     whose lock must be read;
//   - the lock rebuilt from the other direct lines: a tree the cache lacks,
//     `'chess' (v1.1.0) isn't in the cache, and rig remove reads its
//     rig.lock; run rig fetch first`, or, for a line no line of the lock
//     has the checksum of, which rig fetch can't fetch, as when NAME's line
//     kept json's utf8 v1.2.0 out, `'utf8' (v1.2.0), which json's rig.lock
//     names, isn't in the cache, and rig fetch fetches only rig.lock's
//     lines; run rig get URL@v1.2.0 first` (with `--gitea ` before a marked
//     line's URL); or a library lock that can't be read or isn't right, as
//     rig get says them; and a clash NAME's line settled (the lock with it
//     resolves), `utf8 can't go: ` and lock_resolve's message, as in `utf8
//     can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig
//     get URL@TAG to choose one`, the direct lines walked in name order, or
//     lock_resolve's message alone for one the lock has with NAME's line
//     too, as a hand merge can leave it; when the lock with NAME's line
//     can't be read (NAME's own tree not in the cache), that failure, which
//     says what to fetch first;
//   - the lock written as rig get writes it (lock_write_dependencies,
//     through rig.lock.partial-PID and os_replace_file), its failure said as
//     rig get says it.
//
// What it did, on stdout, a line each: NAME's first, `removed json v0.1.0`,
// or, when a library left still needs it, `utf8 v1.2.0 is no longer a direct
// dependency; it stays via json`, or, when that library needs it at
// another tag (or URL, or with other files), lock_changes' line for it with
// `; it's no longer a direct dependency` after it, `updated utf8 v1.2.0
// (was v2.0.0) via json; it's no longer a direct dependency`; then
// lock_changes' lines for the others, `removed utf8 v1.2.0, which nothing
// needs now` say; then the notes about the copies rig vendor made in
// PROJECT/modules, those it has a marker of, .rig-vendor (VENDOR_MARKER),
// in the lines' name order: of each line that went, `modules/json, which
// rig vendor made, is still there; delete it, or the project keeps using
// it`, as a copy whose line is gone is a module of the project's own,
// found before rig's, and rig remove never deletes one; and of each line
// whose tree isn't the copy's any more (vendored_copy, load.h), `modules/
// utf8 is rig vendor's copy of utf8 v2.0.0; run rig vendor to copy
// v1.2.0`, which a build refuses until rig vendor copies the line again.
// Returns the exit status: 0, 1 on a failure, 2 with the usage.
int command_remove(Arena *a, Array<String> words, void (*print_usage)());

// command_remove's work in `directory` (rig remove's is "."), for its unit
// test: what it did, the lines command_remove prints on stdout, joined by
// "\n", in *said (empty on a failure), and why it failed, the message
// command_remove prints after `rig: error: `, in *error (empty unless the
// status is 1). Returns command_remove's exit status.
int command_remove_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error);

// rig vendor (spec 10.1, 10.9; issue #255): copies the tree of every line
// of the project's rig.lock from the cache into PROJECT/modules/NAME, where
// a build finds a library before the cache (load.h), so a project can
// commit its libraries and build with no cache at all. It never fetches
// anything (it doesn't call net_permit, so net.h's gate stops any
// connection), and never writes rig.lock. `words` are the words after
// "vendor": none; any is 2, with the usage. The project is the nearest
// rig.lock from the current directory up (project_find_in).
//
// Each copy holds a marker beside the library's files, .rig-vendor
// (vendor_marker), which tells rig vendor's copies from the project's own
// modules, and says which line a copy is of. An existing PROJECT/modules/
// NAME is replaced only when it's a copy rig vendor made, its files
// unchanged since (hashed, the marker left out, to the marker's checksum),
// at another checksum than the line's; at the line's it's left as it is.
// Anything else there is the project's own, which rig vendor never touches.
//
// Every line is checked first, in the lock's order; any refusal is `rig:
// error: MESSAGE`, status 1, with nothing written:
//   - the lock: with none, `there's no rig.lock in 'DIR' or above it; rig
//     get makes one`, DIR the current directory, absolute; one that can't
//     be read or isn't right, as a build says it. A lock with no dependency
//     lines has nothing to copy: 0, saying nothing;
//   - each line, as vendor_check says it: a PROJECT/modules/NAME rig vendor
//     didn't make, `'PROJECT/modules/json' isn't a copy rig vendor made;
//     move it away to vendor json`, or one edited since, `'PROJECT/modules/
//     json' has changed since rig vendor wrote it; move it away to vendor
//     json again`, or one whose files can't be hashed, `cannot check
//     'PROJECT/modules/json': REASON`, a link in it say; and, for a line to
//     copy, the cache directory, a tree the cache lacks, `'json' (v0.1.0)
//     isn't in the cache; run rig fetch, then rig vendor`, a link or a file
//     at its name, as a build says it, one that has changed there, as rig
//     fetch --verify says it, or one holding a .rig-vendor of its own at
//     its top, `'json' (v0.1.0) has a .rig-vendor
//     at its top, the name of rig vendor's marker; it can't be vendored`.
// Then each line, in the lock's order, said on stdout as it's done: `json
// v0.1.0 is vendored already`, `vendored json v0.1.0`, or, for a copy
// replaced, `vendored json v0.2.0 (was v0.1.0)`, the old copy's tag from its
// marker, or its checksum when that's the line's tag, `vendored json
// v0.1.0 (was sha256-...)`. A copy is written beside NAME and renamed into place, the old one
// renamed aside first and removed after (vendor_install), so modules/NAME
// is always a whole copy. A failure, `'json' (v0.1.0): cannot write 'PATH':
// MESSAGE` say, stops it there, status 1, with the old copy put back and
// nothing of the new one left, the lines done before it staying; an old
// copy that can't be put back is named, `...; the old copy is at
// 'PROJECT/modules/.json.old-PID': move it back to modules/json`. A copy
// made whose old copy can't be removed is said, then `cannot remove
// 'PROJECT/modules/.json.old-PID': MESSAGE; delete it`, and stops it there
// too, status 1, the new copy in place. Copies of lines the lock no longer
// has are left: rig remove names them. Returns the exit status: 0, 1 on a
// failure, 2 with the usage.
int command_vendor(Arena *a, Array<String> words, void (*print_usage)());

// command_vendor's work in `directory` (rig vendor's is "."), for its unit
// test: the lines command_vendor prints on stdout, joined by "\n", in
// *said, the lines done before a failure too, and why it failed, the
// message command_vendor prints after `rig: error: `, in *error (empty
// unless the status is 1). Returns command_vendor's exit status.
int command_vendor_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error);

// A test's hook into rig vendor's writing of a copy: when it isn't null,
// it's called with the copy's temporary directory, PROJECT/modules/
// .NAME.partial-PID, once the library's files are written there, before
// the marker is written and they're hashed back, so a test can change
// them, as a file system might (cache_install_after_write's for a tree in
// the cache), or put something in the marker's way. Null in rig.
extern void (*vendor_install_after_write)(String partial);

// A test's hook into rig vendor's writing of a copy: when it isn't null,
// it's called with the copy's temporary directory, PROJECT/modules/
// .NAME.partial-PID, written and hashed back, and PROJECT/modules/NAME,
// once an old copy there is renamed aside, before the new one is renamed
// into place, so a test can make that rename, or what follows it, fail, as
// a file system might. Null in rig.
extern void (*vendor_install_before_rename)(String partial, String copy);

// The marker rig vendor writes in its copy of lock line `line`,
// PROJECT/modules/NAME/.rig-vendor, in the arena: one line, `# made by rig
// vendor; NAME URL TAG CHECKSUM` and "\n", the URL as the lock writes it.
// It isn't a .rig file, so no build reads it. The gitea marker isn't kept:
// a copy is known by its checksum.
String vendor_marker(Arena *a, const Lock_Dependency *line);

// (Its reading, vendor_marker_read, is load.h's, as a build reads it too.)
