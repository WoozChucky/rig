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

#pragma once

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
