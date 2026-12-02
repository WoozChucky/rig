// package.h: the commands that fetch a project's libraries (issue #253,
// spec 10.1 and 10.9): rig fetch, which fills the cache (cache.h) with the
// trees a project's rig.lock names, each checked against its checksum, and
// rig get, which adds a library to the lock, or moves it to another tag,
// fetching it as rig fetch does. This is the only code of rig that fetches
// anything: a build never calls it, so it never opens a connection (load.h
// finds a library in the cache alone), and #254's network code goes here,
// behind fetch_files.
//
// A library is fetched from its lock line's URL at its tag. This rig takes
// file:// URLs, a directory holding one archive per tag, TAG.tar.gz, as a
// mirror or a test keeps them (file_url_archive); an https:// line is read
// and kept, but fetching one is refused until #254.

#pragma once

#include "archive.h"  // Archive_File
#include "base.h"
#include "load.h"  // Lock_Dependency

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

// The files of the library at `url`, tag `tag`, appended to *files: its
// archive read and unpacked, every entry checked (archive_files), its top
// directory removed. Nothing is written: the caller checks the files'
// checksum (tree_hash) and installs them (cache_install). *source is what
// messages name the archive by: for a file:// URL its path
// (file_url_archive). The files' bytes are in the arena, which the caller
// frees once the tree is installed (an archive may unpack to 1 GiB); *files
// itself grows on the heap, for the caller's array_free.
//
// False with *why. When the archive was read but isn't one rig takes,
// *source is set, and *why is archive_files' reason, which a message says
// as `SOURCE: WHY`. Otherwise *source is empty, and *why is the rest of a
// message that starts with the library's name and tag, `'greet' (v9)`,
// starting with its own ": " or " ":
//   : cannot read 'PATH': MESSAGE                (the archive isn't there)
//   : 'file://x%2' has a bad escape              (file_url_archive's)
//    is at https://x; rig can't fetch https:// URLs yet, only file:// ones
bool fetch_files(Arena *a, String project_directory, String url, String tag, Array<Archive_File> *files,
                 String *source, String *why);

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
//   - in aligned columns: name, URL, tag, checksum, then `via LIST` (`via`,
//     a space, the names joined by ',') when the line has one, each column
//     but a line's last padded with spaces to the longest entry of the
//     column in the lock (in UTF-8 characters, not bytes), then two
//     spaces, so no line ends in a space, and a lock of one line has its
//     words two spaces apart. A longer name or URL so realigns every
//     line, which the maintainer chose over smaller diffs, for a lock that
//     reads as a table;
//   - each ending in the file's line break: "\r\n" when its first line
//     break is, else "\n".
// The line set is `dependency`'s words, its via joined by ','; the line it
// replaces loses its own via (a library rig get was asked for is a direct
// dependency), and every other line keeps its words, its via included. A
// text with no format line, the empty one when there's no lock yet, is a
// new lock: "# rig.lock: written by rig get; commit it", "rig.lock 1", then
// the line.
String lock_set_dependency(Arena *a, String text, const Lock_Dependency *dependency);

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
// project's (project_read_lock), its dependency lines checked too but not
// followed (#255 follows them); one that isn't right is false with *why,
// `SOURCE's rig.lock:LINE: MESSAGE`, `source` being what messages name the
// archive by (fetch_files' *source). A name from the URL that isn't a
// module's is false with *why
//   'my-lib', from file://x/rig-my-lib, isn't a module's name; choose one with as NAME
// (a lock's module line is a module's name already).
bool library_name(Arena *a, String url, String source, Array<Archive_File> files, String *name, String *why);

// rig get URL@TAG [as NAME] (spec 10.1, 10.9): adds the library at URL, tag
// TAG, to the project's rig.lock, or moves the line of its name to TAG,
// fetching it as rig fetch does and putting its tree in the cache. `words`
// are the words after "get". The word splits at its last '@'; with none,
// or nothing after it, it's `'WORD' names no tag; write URL@TAG, as in rig
// get file://archives/rig-json@v0.1.0`. The URL is written into the lock as
// file_url_written writes it, and a relative file:// one is the project's,
// as the lock's are, not the current directory's. The project is the
// nearest rig.lock from the current directory up (project_find_in); with
// none, rig.lock is made in the current directory.
//
// In order, each failure `rig: error: MESSAGE` with status 1 and nothing
// written, neither the lock nor the cache:
//   - the URL and the tag, each UTF-8, `the URL isn't UTF-8` or `the tag
//     isn't UTF-8`, and by a lock line's rules (load.h);
//   - the project's lock, as rig fetch reads it;
//   - for a file:// URL, the library's files (fetch_files), said as rig
//     fetch says them, the library named by as NAME or its URL's last
//     segment until its files name it; then a module.rig at their top,
//     `SOURCE: it has no module.rig in its top directory, so it's no Rig
//     module`;
//   - the name: as NAME's, else library_name's (for an https:// URL, whose
//     files can't be had, the URL's last segment without rig-), which must
//     be a module's, `'x-y' isn't a module's name; choose another with as
//     NAME`, not `'Preload' is always rig's; choose another name with as
//     NAME`, nor the project's own module, `'shapes' is this project's own
//     module; choose another name with as NAME`;
//   - the lock's lines: another library under the name, `'greet' is
//     already URL; choose another name with as NAME`, or the library under
//     another name, `URL is already in rig.lock as 'greet'; a library has
//     one name in a project` (two names would compile it twice, with two
//     copies of its types that don't match). Two file:// URLs are one
//     library when they name one directory, however it's spelled (a '/'
//     after it, file:/// before a drive, relative or absolute, and on
//     Windows the case of its letters); the name's line then keeps the
//     lock's spelling. Another directory holding the same files, their
//     checksum another line's, is the same library under another name too,
//     `'g2' (v1) has the files of 'greet', which rig.lock has already, its
//     checksum the same; a library has one name in a project`;
//   - an https:// URL, which this rig can't fetch yet (#254), as rig fetch
//     says it;
//   - the name's line at the same URL and tag with another checksum: the
//     tag has moved since it was locked, which is what the checksum is
//     there to catch, so it's said as rig fetch says it, `'greet' (v0.1.0)
//     from URL has the checksum sha256-X, but rig.lock says sha256-Y;
//     nothing was stored`, and the line must be removed by hand to take the
//     new files.
// Then the cache directory is found (cache_directory), the tree installed
// (cache_install), and only then the lock written (lock_set_dependency),
// so it never names a tree that couldn't be stored: to
// rig.lock.partial-PID beside it, then renamed over it (os_replace_file),
// so a reader sees the old lock or the new one, never half of one. A lock
// that is a link is written beside the file it reaches, and renamed over
// that file (os_real_path), so the link stays a link. When the name's line
// is the one asked for already (and has no via), nothing is written, even
// in a lock that isn't aligned; with a via, the lock is written, the line
// without it. An empty rig.lock, as `touch rig.lock` makes, is taken for a
// new one.
//
// What it did, on stdout: `added NAME TAG`, `updated NAME TAG (was OLD)`,
// `NAME TAG is a direct dependency now` (its via dropped), or `NAME TAG is
// in rig.lock already` (nothing written). Returns the exit status: 0, 1 on a
// failure, and 2, with the usage, for no word, `as` with no name after it,
// or any other word.
int command_get(Arena *a, Array<String> words, void (*print_usage)());
