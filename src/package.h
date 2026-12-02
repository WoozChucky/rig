// package.h: the commands that fetch a project's libraries (issue #253,
// spec 10.1 and 10.9): rig fetch, which fills the cache (cache.h) with the
// trees a project's rig.lock names, each checked against its checksum. This
// is the only code of rig that fetches anything: a build never calls it, so
// it never opens a connection (load.h finds a library in the cache alone),
// and #254's network code goes here, behind fetch_files.
//
// A library is fetched from its lock line's URL at its tag. This rig takes
// file:// URLs, a directory holding one archive per tag, TAG.tar.gz, as a
// mirror or a test keeps them (file_url_archive); an https:// line is read
// and kept, but fetching one is refused until #254.

#pragma once

#include "archive.h"  // Archive_File
#include "base.h"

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
//   'https://x' isn't a file:// URL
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
// any failed, or there's no lock, or no cache directory (cache_directory's
// reason), and 2, with the usage, for any other words.
int command_fetch(Arena *a, Array<String> words, void (*print_usage)());
