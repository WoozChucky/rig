// cache.h: the cache of libraries' trees (issue #253, spec 10.9). A
// project's rig.lock names each library it depends on with the checksum of
// its files (the tree hash, archive.h), and the tree with that checksum is
// unpacked once, into the cache, a directory of the user's shared by every
// project: CACHE/sha256-HEX/, the checksum itself its name.
//
// A build trusts a tree by its directory's name, and hashes nothing: the
// loader (load.h) takes CACHE/sha256-HEX/module.rig for the library's
// module, and when that directory isn't there, the library hasn't been
// fetched. So a build reads the cache and never writes it, and opens no
// connection: only rig fetch and rig get (package.h) fill it.
//
// Where the cache is, in this order:
//   RIG_CACHE, when it's set and not empty, made absolute from the current
//     directory: for tests, which must never touch the user's own, and for
//     anyone who wants it elsewhere;
//   Windows: LOCALAPPDATA\rig\cache, when LOCALAPPDATA is absolute (the
//     place for a user's data that is no roaming profile's, as a cache
//     isn't);
//   Linux: $XDG_CACHE_HOME/rig, when XDG_CACHE_HOME is absolute (the XDG
//     Base Directory spec says a relative one is to be ignored), else
//     $HOME/.cache/rig, the spec's default, when HOME is absolute.
// With none of them there's no cache, which is no error until a build needs
// a locked library (load.h). The directory is made only when something is
// put in it.
//
// A tree goes into the cache whole or not at all (cache_install): written
// into a temporary directory of its own beside the trees,
// CACHE/.partial-PID-N/, hashed back from the disk, and only then renamed
// to its checksum's name, in one step. So a build, or another rig fetching
// the same tree, sees it whole or not at all, never half written, and a
// sha256-HEX directory holds the files with that checksum as they were on
// the disk when it was named so. A .partial-* directory is never read: one
// left by a rig that was killed may be deleted. Nothing is ever removed
// from the cache but those, and its files are left writable.

#pragma once

#include "archive.h"  // Archive_File
#include "base.h"

// The cache's directory, by the rules above, from the values given: the
// environment's (cache_directory), or a test's, for either host on either
// (`windows`). `current_directory` is what a relative RIG_CACHE is made
// absolute from. The result is absolute, with `windows`' separators
// (path_absolute), in the arena. False with *why when there's none:
//   there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set                (windows)
//   there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set        (Linux)
// a relative LOCALAPPDATA, XDG_CACHE_HOME or HOME counting as not set.
bool cache_directory_from(Arena *a, bool windows, String current_directory, String rig_cache, String local_app_data,
                          String xdg_cache_home, String home, String *directory, String *why);

// cache_directory_from with this process's environment (os_environment),
// its current directory, and the host's rules.
bool cache_directory(Arena *a, String *directory, String *why);

// The directory of the tree with `checksum` ("sha256-HEX") in `cache`: the
// cache, the host's separator, the checksum, in the arena. Whether it's
// there is the caller's to ask.
String cache_tree_path(Arena *a, String cache, String checksum);

// Puts the tree `files` (tar_files', whose paths are safe to write on every
// host) in `cache`, as the tree with `checksum`, by the steps above:
//   1. when CACHE/checksum is a directory, it's there already: done;
//   2. else the cache is made, with its parents, and the files are written
//      into a new CACHE/.partial-PID-N/, with the directories they need
//      (PID os_process_id's, N a number this process counts up for each
//      name it tries; a name that's taken, by anything, is passed over);
//   3. that directory is hashed from the disk (tree_hash_directory), which
//      catches whatever the file system did to the names or the bytes, and
//      must have `checksum`;
//   4. it's renamed to CACHE/checksum (os_rename_directory, which never
//      replaces);
//   5. should the rename fail because CACHE/checksum is a directory by now,
//      another rig installed the same tree meanwhile, and its is as good:
//      the temporary directory is removed, and it's done.
// True when the tree is there, now or already. False with *why, in the
// arena, when anything failed, the temporary directory then removed, so
// nothing of the tree is left:
//   cannot write 'PATH': MESSAGE                       (the system's MESSAGE)
//   what was written has the checksum sha256-X, not sha256-Y
// or tree_hash_directory's reasons. The caller has checked the files'
// checksum already (tree_hash); the second check is of what the disk holds.
bool cache_install(Arena *a, String cache, String checksum, Array<Archive_File> files, String *why);

// A test's hook into cache_install: when it isn't null, it's called with
// the temporary directory once the files are written there, before they're
// hashed back, so a test can change them, as a file system might, or put
// the tree's directory in place, as another rig might. Null in rig.
extern void (*cache_install_after_write)(String partial);

// The checksum of the tree of files in `directory` (tree_hash's), read from
// the disk: every regular file below it, at any depth, named by its path
// from `directory` with '/' between the names; directories count for
// nothing but what they hold. For cache_install's check, and for rig fetch
// --verify. False with *why, in the arena, for anything in it that isn't a
// file or a directory, which no tree from an archive has:
//   'PATH' in the cache is a link                     (on Windows a junction too)
//   'PATH' in the cache isn't a file or a directory    (a pipe, a device)
//   cannot read 'PATH': MESSAGE
// PATH as the host writes it, from `directory`.
bool tree_hash_directory(Arena *a, String directory, String *checksum, String *why);
