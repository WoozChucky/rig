// test_cache.cpp: the cache of libraries' trees (issue #253): where it is
// (cache_directory_from, for both hosts on either, since it only reads the
// values it's given), where a tree is in it, and installing one. Uses
// test_os.cpp's SEPARATOR, variable_save, variable_set, variable_restore,
// make_directory_link and reason, and helpers.cpp's starts_with and
// contains.

#include "test.h"

#include "../../src/cache.h"

#ifndef _WIN32
#include <sys/stat.h>  // mkfifo, chmod
#include <unistd.h>    // geteuid
#endif

// cache_directory_from with these values; *directory, or *why when it
// fails, as a C string for CHECK_STR, and whether it succeeded.
static const char *cache_place(Arena *a, bool windows, const char *rig_cache, const char *local_app_data,
                               const char *xdg_cache_home, const char *home, bool *found) {
    String directory = {}, why = {};
    *found = cache_directory_from(a, windows, str(rig_cache), str(local_app_data), str(xdg_cache_home), str(home),
                                  &directory, &why);
    return string_cstr(a, *found ? directory : why);
}

TEST(cache_directory_rules) {
    Arena a = arena_make();
    bool found = false;

    // Windows: RIG_CACHE first, which must be absolute; then LOCALAPPDATA's
    // rig\cache, when it's absolute. XDG_CACHE_HOME and HOME are Linux's,
    // and count for nothing here.
    const char *relative_on_windows = "RIG_CACHE must be an absolute path, as in C:\\rig-cache";
    const char *relatives_on_windows[] = {"x\\c", "C:x", "\\x", "."};
    for (const char *relative : relatives_on_windows) {
        CHECK_STR(cache_place(&a, true, relative, "C:\\Users\\me\\AppData\\Local", "", "", &found),
                  relative_on_windows);
        CHECK(!found);
    }
    CHECK_STR(cache_place(&a, true, "C:\\c\\..\\d/", "C:\\Users\\me\\AppData\\Local", "", "", &found), "C:\\d");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "D:/cache", "", "", "", &found), "D:\\cache");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "", "C:\\Users\\Jo\xC3\xA3o Silva\\AppData\\Local", "", "", &found),
              "C:\\Users\\Jo\xC3\xA3o Silva\\AppData\\Local\\rig\\cache");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "", "\\\\server\\share\\me", "", "", &found),
              "\\\\server\\share\\me\\rig\\cache");
    CHECK(found);
    const char *none_on_windows = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
    CHECK_STR(cache_place(&a, true, "", "AppData\\Local", "/x", "/home/me", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "", "C:AppData", "", "", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "", "\\Users\\me\\AppData\\Local", "", "", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "", "", "", "", &found), none_on_windows);
    CHECK(!found);

    // Linux: RIG_CACHE first; then XDG_CACHE_HOME's rig, when it's absolute
    // (the XDG spec ignores a relative one); then HOME's .cache/rig.
    // LOCALAPPDATA is Windows', and counts for nothing here.
    const char *relative_on_linux = "RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache";
    const char *relatives_on_linux[] = {"c", "./c", "C:\\x", "~/c"};
    for (const char *relative : relatives_on_linux) {
        CHECK_STR(cache_place(&a, false, relative, "", "/x", "/home/me", &found), relative_on_linux);
        CHECK(!found);
    }
    CHECK_STR(cache_place(&a, false, "/w/./c/", "C:\\x", "/x", "/home/me", &found), "/w/c");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "", "", "/x", "/home/me", &found), "/x/rig");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "", "", "rel", "/home/me", &found), "/home/me/.cache/rig");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "", "", "", "/home/Jo\xC3\xA3o Silva/", &found),
              "/home/Jo\xC3\xA3o Silva/.cache/rig");
    CHECK(found);
    const char *none_on_linux = "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set";
    CHECK_STR(cache_place(&a, false, "", "C:\\x", "", "", &found), none_on_linux);
    CHECK(!found);
    CHECK_STR(cache_place(&a, false, "", "", "rel", "home", &found), none_on_linux);
    CHECK(!found);

    // A tree's directory: the cache, the host's separator, the checksum.
    String expected = string_printf(&a, "cache%csha256-0f0f", SEPARATOR);
    CHECK_STR(cache_tree_path(&a, str("cache"), str("sha256-0f0f")), string_cstr(&a, expected));
    // A cache that ends in its separator already, as one at a root does,
    // doesn't get a second.
    String ending = string_printf(&a, "cache%c", SEPARATOR);
    CHECK_STR(cache_tree_path(&a, ending, str("sha256-0f0f")), string_cstr(&a, expected));
#ifdef _WIN32
    CHECK_STR(cache_tree_path(&a, str("C:\\"), str("sha256-0f0f")), "C:\\sha256-0f0f");
    CHECK_STR(cache_tree_path(&a, str("C:/"), str("sha256-0f0f")), "C:/sha256-0f0f");
#else
    CHECK_STR(cache_tree_path(&a, str("/"), str("sha256-0f0f")), "/sha256-0f0f");
#endif
    arena_free(&a);
}

TEST(cache_directory_from_the_environment) {
    // cache_directory reads the environment the unit tests run in, the
    // user's own (bin/run-tests doesn't run them): RIG_CACHE when it's set,
    // else the host's place, or none. Whatever it is, it's absolute, or its
    // reason is said. Only the path is computed; nothing in the cache is
    // read or written.
    Arena a = arena_make();
    String directory = {}, why = {};
    if (cache_directory(&a, &directory, &why)) {
        CHECK(directory.count > 0);
        CHECK_STR(path_absolute(&a, os_current_directory(&a), directory, HOST_IS_WINDOWS),
                  string_cstr(&a, directory));
    } else {
        CHECK(why.count > 0);
    }

    // RIG_CACHE, set, is the cache, outside ASCII too, and refused when
    // it's relative; with it unset, the
    // host's place is (LOCALAPPDATA's rig\cache; XDG_CACHE_HOME's rig, else
    // HOME's .cache/rig). What each held before is put back.
    Saved_Variable rig_cache = variable_save(&a, "RIG_CACHE");
#ifdef _WIN32
    const char *absolute = "C:\\Jo\xC3\xA3o\\c";
    Saved_Variable local_app_data = variable_save(&a, "LOCALAPPDATA");
#else
    const char *absolute = "/Jo\xC3\xA3o/c";
    Saved_Variable xdg_cache_home = variable_save(&a, "XDG_CACHE_HOME");
    Saved_Variable home = variable_save(&a, "HOME");
#endif
    variable_set(&a, "RIG_CACHE", absolute);
    directory = {};
    CHECK(cache_directory(&a, &directory, &why));
    CHECK_STR(directory, absolute);
    variable_set(&a, "RIG_CACHE", "rel");
    directory = {};
    CHECK(!cache_directory(&a, &directory, &why));
    CHECK_STR(why, HOST_IS_WINDOWS ? "RIG_CACHE must be an absolute path, as in C:\\rig-cache"
                                   : "RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache");
    variable_set(&a, "RIG_CACHE", nullptr);
    directory = {};
#ifdef _WIN32
    variable_set(&a, "LOCALAPPDATA", "C:\\Users\\Jo\xC3\xA3o\\AppData\\Local");
    CHECK(cache_directory(&a, &directory, &why));
    CHECK_STR(directory, "C:\\Users\\Jo\xC3\xA3o\\AppData\\Local\\rig\\cache");
#else
    variable_set(&a, "XDG_CACHE_HOME", "/x");
    variable_set(&a, "HOME", "/home/Jo\xC3\xA3o");
    CHECK(cache_directory(&a, &directory, &why));
    CHECK_STR(directory, "/x/rig");
    variable_set(&a, "XDG_CACHE_HOME", nullptr);
    directory = {};
    CHECK(cache_directory(&a, &directory, &why));
    CHECK_STR(directory, "/home/Jo\xC3\xA3o/.cache/rig");
#endif
    variable_restore(&a, rig_cache);
#ifdef _WIN32
    variable_restore(&a, local_app_data);
#else
    variable_restore(&a, xdg_cache_home);
    variable_restore(&a, home);
#endif

    arena_free(&a);
}

// Installing a tree (cache_install). Each test has a cache of its own under
// .build/tests/cache_install, its name with a space and a letter outside
// ASCII, as a user's directory may have (C:\Users\João Silva\...), removed
// first.

// The tree of Fact 10 in the plan: module.rig, a/b.rig and an empty
// a/empty.rig, and its checksum.
static const char *const TREE_CHECKSUM = "sha256-7a97f02e5e505e45632ffbe5b0a162bb767d91ebb06b9af935efe0c8abc0d0ad";

// The checksum of a tree with no files: the SHA-256 of no lines.
static const char *const EMPTY_CHECKSUM = "sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

static Array<Archive_File> tree_files() {
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{str("module.rig"), str("x :: 1;\n")});
    array_add(&files, Archive_File{str("a/b.rig"), str("y\n")});
    array_add(&files, Archive_File{str("a/empty.rig"), str("")});
    return files;
}

// A cache of the test's own, `name` under .build/tests/cache_install, with
// a space and an ã in its last name, not there yet: what a run before left
// there is removed.
static String fresh_cache(Arena *a, const char *name) {
    String cache = string_printf(a, ".build%ctests%ccache_install%c%s%cJo\xC3\xA3o cache", SEPARATOR, SEPARATOR,
                                 SEPARATOR, name, SEPARATOR);
    CHECK(os_remove_tree(cache));
    return cache;
}

// The names in the cache, as one string, "a b c", sorted: what a test
// expects the cache to hold, its temporary directories among them.
static String cache_names(Arena *a, String cache) {
    Array<String> names = {};
    os_list_directory(a, cache, &names);
    String all = {};
    for (s64 i = 0; i < names.count; i++) {
        all = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(all), i ? " " : "", STR_ARG(names[i]));
    }
    array_free(&names);
    return all;
}

// A file of a tree in the cache, `path` with '/' between its names.
static String cache_file(Arena *a, String tree, const char *path) {
    String file = string_printf(a, STR_FMT "%c%s", STR_ARG(tree), SEPARATOR, path);
    String text = {};
    if (!os_read_file(a, file, &text)) return str("(not there)");
    return text;
}

// How many times cache_install's hook was called: how many trees it wrote.
static int writes_seen = 0;

static void count_a_write([[maybe_unused]] String partial) {
    writes_seen++;
}

TEST(cache_install_writes_the_tree) {
    Arena a = arena_make();
    String cache = fresh_cache(&a, "writes");
    Array<Archive_File> files = tree_files();
    String why = {};
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(why, "");
    // The tree, byte for byte, in its checksum's directory, and nothing
    // else: no temporary directory left.
    CHECK_STR(cache_names(&a, cache), TREE_CHECKSUM);
    String tree = cache_tree_path(&a, cache, str(TREE_CHECKSUM));
    CHECK_STR(cache_file(&a, tree, "module.rig"), "x :: 1;\n");
    CHECK_STR(cache_file(&a, tree, "a/b.rig"), "y\n");
    CHECK_STR(cache_file(&a, tree, "a/empty.rig"), "");
    String checksum = {};
    CHECK(tree_hash_directory(&a, tree, {}, str("in the cache"), &checksum, &why));
    CHECK_STR(checksum, TREE_CHECKSUM);
    // Installed again, it's there already: true, nothing is written, and
    // nothing changes.
    writes_seen = 0;
    cache_install_after_write = count_a_write;
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    cache_install_after_write = nullptr;
    CHECK_EQ(writes_seen, 0);
    CHECK_STR(cache_names(&a, cache), TREE_CHECKSUM);
    // A cache that isn't there yet is made, with its parents.
    String deeper = string_printf(&a, STR_FMT "%cmore%ccache", STR_ARG(cache), SEPARATOR, SEPARATOR);
    CHECK(cache_install(&a, deeper, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(cache_file(&a, cache_tree_path(&a, deeper, str(TREE_CHECKSUM)), "a/b.rig"), "y\n");
    // A tree with no files is a directory with none.
    Array<Archive_File> none = {};
    CHECK(cache_install(&a, cache, str(EMPTY_CHECKSUM), none, &why));
    CHECK_STR(cache_names(&a, cache), string_cstr(&a, string_printf(&a, "more %s %s", TREE_CHECKSUM, EMPTY_CHECKSUM)));
    // A file two directories down: both are made, and the file is hashed
    // by its whole path from the top, a/c/d.rig (the checksum is Fact
    // 10's sha256sum recipe's for this tree).
    Array<Archive_File> deep = {};
    array_add(&deep, Archive_File{str("module.rig"), str("x :: 1;\n")});
    array_add(&deep, Archive_File{str("a/c/d.rig"), str("d\n")});
    const char *deep_checksum = "sha256-051d0dc635cbff25d296b6fb5f3097432eda62a9216ed97ea7d42c845dbc27f6";
    CHECK(cache_install(&a, cache, str(deep_checksum), deep, &why));
    CHECK_STR(why, "");
    String deep_tree = cache_tree_path(&a, cache, str(deep_checksum));
    CHECK_STR(cache_file(&a, deep_tree, "module.rig"), "x :: 1;\n");
    CHECK_STR(cache_file(&a, deep_tree, "a/c/d.rig"), "d\n");
    CHECK(tree_hash_directory(&a, deep_tree, {}, str("in the cache"), &checksum, &why));
    CHECK_STR(checksum, deep_checksum);
    array_free(&deep);
    array_free(&files);
    arena_free(&a);
}

// The tree's directory, made by "another rig" from cache_install's hook,
// after this one wrote its files and before it renamed them into place.
static String another_target;

static void another_got_there_first([[maybe_unused]] String partial) {
    Arena scratch = arena_make(1024);
    os_make_directories(another_target);
    os_write_file(string_printf(&scratch, STR_FMT "%cother.rig", STR_ARG(another_target), SEPARATOR), str("other\n"));
    arena_free(&scratch);
}

// A file at the tree's name, put there by "something else" from the hook.
static void a_file_got_there_first([[maybe_unused]] String partial) {
    os_write_file(another_target, str("not a tree\n"));
}

// What's at the tree's name is the file put there, nothing else is in the
// cache, and the install failed, saying it's no directory.
static void check_the_file_is_left(Arena *a, String cache, String target, String why) {
    String text = {};
    CHECK(os_read_file(a, target, &text));
    CHECK_STR(text, "not a tree\n");
    CHECK_STR(cache_names(a, cache), TREE_CHECKSUM);
    CHECK_STR(why, string_cstr(a, string_printf(a, "'" STR_FMT "' in the cache isn't a directory", STR_ARG(target))));
}

TEST(cache_install_when_another_got_there_first) {
    Arena a = arena_make();
    String cache = fresh_cache(&a, "another");
    Array<Archive_File> files = tree_files();
    String why = {};
    String target = cache_tree_path(&a, cache, str(TREE_CHECKSUM));
    // Before it starts: it's there, so it's done, and what's there is left
    // as it is (a tree is trusted by its name).
    CHECK(os_make_directories(target));
    CHECK(os_write_file(string_printf(&a, STR_FMT "%cother.rig", STR_ARG(target), SEPARATOR), str("other\n")));
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(cache_names(&a, cache), TREE_CHECKSUM);
    CHECK_STR(cache_file(&a, target, "other.rig"), "other\n");
    CHECK_STR(cache_file(&a, target, "module.rig"), "(not there)");

    // While it writes: its rename finds the other's tree there, which it
    // takes for its own, removing its temporary directory.
    CHECK(os_remove_tree(target));
    another_target = target;
    cache_install_after_write = another_got_there_first;
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    cache_install_after_write = nullptr;
    CHECK_STR(cache_names(&a, cache), TREE_CHECKSUM);
    CHECK_STR(cache_file(&a, target, "other.rig"), "other\n");
    CHECK_STR(cache_file(&a, target, "module.rig"), "(not there)");

    // A file at the tree's name, before it starts or while it writes, is
    // no tree: the rename is refused, which fails the install, and the
    // file is left as it was.
    CHECK(os_remove_tree(target));
    CHECK(os_write_file(target, str("not a tree\n")));
    why = {};
    CHECK(!cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    check_the_file_is_left(&a, cache, target, why);
    CHECK(os_remove_tree(target));
    cache_install_after_write = a_file_got_there_first;
    why = {};
    CHECK(!cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    cache_install_after_write = nullptr;
    check_the_file_is_left(&a, cache, target, why);

    // A link at the tree's name (on Windows a junction), put there by hand,
    // is no tree either, and never followed: what it reaches is left.
    CHECK(os_remove_tree(target));
    String elsewhere = string_printf(&a, STR_FMT "%celsewhere", STR_ARG(cache), SEPARATOR);
    CHECK(os_make_directories(elsewhere));
    CHECK(make_directory_link(&a, target, elsewhere));
    why = {};
    CHECK(!cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "'" STR_FMT "' in the cache is a link", STR_ARG(target))));
    CHECK_EQ(os_file_kind(target), FILE_KIND_LINK);
    CHECK_STR(cache_names(&a, elsewhere), "");
    CHECK(os_remove_tree(target));
    array_free(&files);
    arena_free(&a);
}

TEST(cache_install_leaves_nothing_on_failure) {
    Arena a = arena_make();
    String cache = fresh_cache(&a, "failure");
    Array<Archive_File> files = tree_files();
    String why = {};
    // The checksum asked for isn't the files': nothing is stored.
    const char *other = "sha256-0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f";
    CHECK(!cache_install(&a, cache, str(other), files, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "what was written has the checksum %s, not %s", TREE_CHECKSUM,
                                                 other)));
    CHECK_STR(cache_names(&a, cache), "");
    // A file that can't be written (a/b.rig, where a is a file): its path
    // and the system's reason, and nothing stored.
    Array<Archive_File> clash = {};
    array_add(&clash, Archive_File{str("a"), str("a file\n")});
    array_add(&clash, Archive_File{str("a/b.rig"), str("y\n")});
    why = {};
    CHECK(!cache_install(&a, cache, str(TREE_CHECKSUM), clash, &why));
    CHECK(starts_with(why, string_cstr(&a, string_printf(&a, "cannot write '" STR_FMT "%c%s.partial-", STR_ARG(cache),
                                                         SEPARATOR, TREE_CHECKSUM))));
    // The file's path below the temporary directory has the host's
    // separators too, as it writes them: a\b.rig on Windows.
    CHECK(contains(why, string_cstr(&a, string_printf(&a, "%ca%cb.rig': ", SEPARATOR, SEPARATOR))));
    CHECK_STR(cache_names(&a, cache), "");
#ifndef _WIN32
    // A cache it can't write in (unless it runs as root, whom a mode
    // doesn't stop): its temporary directory can't be made, for a reason
    // other than a name that's taken, which fails the install at once
    // rather than trying the next name.
    if (geteuid() != 0) {
        CHECK(chmod(string_cstr(&a, cache), 0555) == 0);
        why = {};
        bool installed = cache_install(&a, cache, str(TREE_CHECKSUM), files, &why);
        CHECK(chmod(string_cstr(&a, cache), 0755) == 0);
        CHECK(!installed);
        CHECK(starts_with(why, string_cstr(&a, string_printf(&a, "cannot write '" STR_FMT "/%s.partial-",
                                                             STR_ARG(cache), TREE_CHECKSUM))));
        String end = string_printf(&a, "': %s", reason(&a, EACCES));
        CHECK(why.count > end.count && string_eq(string_slice(why, why.count - end.count, end.count), end));
        CHECK_STR(cache_names(&a, cache), "");
    }
#endif
    // A cache that can't be made, below a file: the cache's path and the
    // system's reason, and the file is left as it was.
    String file = string_printf(&a, STR_FMT "%cf", STR_ARG(cache), SEPARATOR);
    CHECK(os_write_file(file, str("a file\n")));
    String below = string_printf(&a, STR_FMT "%ccache", STR_ARG(file), SEPARATOR);
#ifdef _WIN32
    const u32 NOT_A_DIRECTORY = ERROR_DIRECTORY;
#else
    const u32 NOT_A_DIRECTORY = ENOTDIR;
#endif
    why = {};
    CHECK(!cache_install(&a, below, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "cannot write '" STR_FMT "': %s", STR_ARG(below),
                                                 reason(&a, NOT_A_DIRECTORY))));
    String text = {};
    CHECK(os_read_file(&a, file, &text));
    CHECK_STR(text, "a file\n");
    CHECK_STR(cache_names(&a, cache), "f");
    array_free(&clash);
    array_free(&files);
    arena_free(&a);
}

// The temporary directory cache_install wrote a tree into, as its hook saw
// it, copied into `noted_in`.
static Arena *noted_in;
static String noted_partial;

static void note_the_partial(String partial) {
    noted_partial = string_copy(noted_in, partial);
}

TEST(cache_install_passes_over_a_name_that_is_taken) {
    // A temporary directory left by a rig that was killed, whose id this
    // process has now, or made by a rig in another PID namespace with the
    // same id and machine's name, is never written into: its name is passed over, and what's
    // in it is left as it is.
    Arena a = arena_make();
    String cache = fresh_cache(&a, "taken");
    Array<Archive_File> files = tree_files();
    String why = {};
    noted_in = &a;
    cache_install_after_write = note_the_partial;
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    cache_install_after_write = nullptr;
    CHECK(contains(noted_partial, string_cstr(&a, string_printf(&a, ".partial-" STR_FMT "-%llu-", STR_ARG(cache_host(&a)),
                                                                (unsigned long long)os_process_id()))));
    // That one was CACHE/TREE_CHECKSUM.partial-HOST-PID-N, HOST this
    // machine's name as the cache writes it; the next one, for the tree
    // with no files, would be EMPTY_CHECKSUM.partial-HOST-PID-N+1, which a
    // leftover has, with a file in it. Its process, this one, is running,
    // so it isn't removed as one a killed rig left.
    s64 dash = noted_partial.count;
    while (dash > 0 && noted_partial.data[dash - 1] != '-') dash--;
    unsigned long long n = 0;
    for (s64 i = dash; i < noted_partial.count; i++) n = n * 10 + (unsigned long long)(noted_partial.data[i] - '0');
    s64 after_checksum = cache.count + 1 + (s64)strlen(TREE_CHECKSUM);
    String leftover_name = string_printf(&a, "%s" STR_FMT "%llu", EMPTY_CHECKSUM,
                                         STR_ARG(string_slice(noted_partial, after_checksum, dash - after_checksum)),
                                         n + 1);
    String leftover = cache_tree_path(&a, cache, leftover_name);
    CHECK(os_make_directories(leftover));
    CHECK(os_write_file(string_printf(&a, STR_FMT "%cjunk.rig", STR_ARG(leftover), SEPARATOR), str("junk\n")));
    // The tree with no files goes in under a name of its own.
    Array<Archive_File> none = {};
    CHECK(cache_install(&a, cache, str(EMPTY_CHECKSUM), none, &why));
    CHECK_STR(why, "");
    CHECK_STR(cache_names(&a, cache), string_cstr(&a, string_printf(&a, "%s %s " STR_FMT, TREE_CHECKSUM,
                                                                    EMPTY_CHECKSUM, STR_ARG(leftover_name))));
    CHECK_STR(cache_names(&a, leftover), "junk.rig");
    CHECK_STR(cache_file(&a, leftover, "junk.rig"), "junk\n");
    CHECK_STR(cache_names(&a, cache_tree_path(&a, cache, str(EMPTY_CHECKSUM))), "");
    array_free(&files);
    arena_free(&a);
}

// Sets the modification time of `path`, its own when it's a link, to
// `seconds` before now: as a temporary directory a rig made that long ago
// would have.
static bool make_old(Arena *a, String path, s64 seconds) {
#ifdef _WIN32
    HANDLE file = CreateFileW(to_wide_path(a, path), FILE_WRITE_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    u64 ticks = ((u64)now.dwHighDateTime << 32 | now.dwLowDateTime) - (u64)seconds * 10000000;
    FILETIME then = {(DWORD)ticks, (DWORD)(ticks >> 32)};
    bool ok = SetFileTime(file, nullptr, nullptr, &then);
    CloseHandle(file);
    return ok;
#else
    struct timespec times[2];
    clock_gettime(CLOCK_REALTIME, &times[0]);
    times[0].tv_sec -= seconds;
    times[1] = times[0];
    return utimensat(AT_FDCWD, string_cstr(a, path), times, AT_SYMLINK_NOFOLLOW) == 0;
#endif
}

// CACHE/TREE_CHECKSUM.partial-HOST-REST: a temporary directory's path, its
// machine's name HOST, REST its process's id and number.
static String partial_of(Arena *a, String cache, String host, const char *rest) {
    return cache_tree_path(a, cache, string_printf(a, "%s.partial-" STR_FMT "-%s", TREE_CHECKSUM, STR_ARG(host), rest));
}

TEST(cache_install_removes_what_a_killed_rig_left) {
    // A temporary directory is removed by a later install once it's an
    // hour old, by its own time, and, when it's this machine's, its process
    // is gone. Removed: one of this machine's two hours old, with a file
    // and a directory in it, whose process, 999999999, no process has
    // (os_process_alive_tells_a_running_process); and one of another
    // machine's two hours old, whatever its id, since that machine's
    // processes can't be seen from here. Kept: one of this machine's whose
    // process is gone but which is new; one two hours old whose process,
    // this one, is running; another machine's that's new; and names that
    // only look like one, two hours old too. The other machine's name has
    // capitals, which this machine's, as the cache writes it, never has.
    Arena a = arena_make();
    String cache = fresh_cache(&a, "killed");
    String host = cache_host(&a), other = str("Other-Machine");
    const s64 two_hours = 2 * 60 * 60;
    String stale = partial_of(&a, cache, host, "999999999-0");
    CHECK(os_make_directories(string_printf(&a, STR_FMT "%ca", STR_ARG(stale), SEPARATOR)));
    CHECK(os_write_file(string_printf(&a, STR_FMT "%ca%cb.rig", STR_ARG(stale), SEPARATOR, SEPARATOR), str("b\n")));
    String elsewhere = partial_of(&a, cache, other, string_cstr(&a, string_printf(&a, "%llu-0", (unsigned long long)
                                                                                                   os_process_id())));
    String gone_but_new = partial_of(&a, cache, host, "999999999-1");
    String running = partial_of(&a, cache, host, string_cstr(&a, string_printf(&a, "%llu-999", (unsigned long long)
                                                                                                 os_process_id())));
    String elsewhere_new = partial_of(&a, cache, other, "999999999-2");
    String look_alikes[] = {
        cache_tree_path(&a, cache, str("x.partial-999999999-0")),
        // The form before the machine's name was in it.
        cache_tree_path(&a, cache, string_printf(&a, "%s.partial-999999999-0", TREE_CHECKSUM)),
        partial_of(&a, cache, host, "999999999-"),
        partial_of(&a, cache, host, "99999999999999999999-0"),
    };
    String made[] = {elsewhere, gone_but_new, running, elsewhere_new};
    for (String path : made) CHECK(os_make_directories(path));
    for (String path : look_alikes) CHECK(os_make_directories(path));
    String old[] = {stale, elsewhere, running, look_alikes[0], look_alikes[1], look_alikes[2], look_alikes[3]};
    for (String path : old) CHECK(make_old(&a, path, two_hours));
    CHECK(!os_process_alive(999999999));
    CHECK(os_process_alive(os_process_id()));

    Array<Archive_File> none = {};
    String why = {};
    CHECK(cache_install(&a, cache, str(EMPTY_CHECKSUM), none, &why));
    CHECK_STR(why, "");
    CHECK_EQ(os_file_kind(stale), FILE_KIND_NONE);
    CHECK_EQ(os_file_kind(elsewhere), FILE_KIND_NONE);
    String kept[] = {gone_but_new, running, elsewhere_new};
    for (String path : kept) CHECK_EQ(os_file_kind(path), FILE_KIND_DIRECTORY);
    for (String path : look_alikes) CHECK_EQ(os_file_kind(path), FILE_KIND_DIRECTORY);
    CHECK_EQ(os_file_kind(cache_tree_path(&a, cache, str(EMPTY_CHECKSUM))), FILE_KIND_DIRECTORY);
    Array<String> names = {};
    CHECK(os_list_directory(&a, cache, &names));
    CHECK_EQ(names.count, 8);
    array_free(&names);

    // Once the new one of this machine's is two hours old too, the next
    // install removes it. A tree there already installs nothing, so
    // removes nothing.
    CHECK(make_old(&a, gone_but_new, two_hours));
    CHECK(os_make_directories(stale));
    CHECK(make_old(&a, stale, two_hours));
    CHECK(cache_install(&a, cache, str(EMPTY_CHECKSUM), none, &why));
    CHECK_EQ(os_file_kind(stale), FILE_KIND_DIRECTORY);
    CHECK_EQ(os_file_kind(gone_but_new), FILE_KIND_DIRECTORY);
    Array<Archive_File> files = tree_files();
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    CHECK_STR(why, "");
    CHECK_EQ(os_file_kind(stale), FILE_KIND_NONE);
    CHECK_EQ(os_file_kind(gone_but_new), FILE_KIND_NONE);
    CHECK_EQ(os_file_kind(running), FILE_KIND_DIRECTORY);
    array_free(&files);
    arena_free(&a);
}

TEST(cache_partial_owner_reads_the_names_it_writes) {
    // A temporary directory's name gives its machine and its process: a
    // machine's name may hold '-', and may be empty.
    Arena a = arena_make();
    String host = {};
    u64 pid = 0;
    String name = string_printf(&a, "%s.partial-build-7.example-123-4", TREE_CHECKSUM);
    CHECK(cache_partial_owner(name, &host, &pid));
    CHECK_STR(host, "build-7.example");
    CHECK_EQ(pid, 123);
    CHECK(cache_partial_owner(string_printf(&a, "%s.partial--5-0", TREE_CHECKSUM), &host, &pid));
    CHECK_STR(host, "");
    CHECK_EQ(pid, 5);
    String own = cache_partial_name(&a, str(TREE_CHECKSUM));
    CHECK(cache_partial_owner(own, &host, &pid));
    CHECK_STR(host, string_cstr(&a, cache_host(&a)));
    CHECK_EQ(pid, os_process_id());
    // Not a temporary directory's: no number, no id, no machine's part, or
    // another start.
    const char *not_partials[] = {".partial-h-1-", ".partial-h--1", ".partial-1-2", ".partial-h-1-x", ".partial-"};
    for (const char *rest : not_partials) {
        CHECK(!cache_partial_owner(string_printf(&a, "%s%s", TREE_CHECKSUM, rest), &host, &pid));
    }
    CHECK(!cache_partial_owner(str("x.partial-h-1-2"), &host, &pid));
    arena_free(&a);
}

TEST(cache_install_reaches_long_paths) {
    // A tree whose paths run past Windows' 260 characters once in the cache
    // (an absolute one, as RIG_CACHE must be), as Linux's run to 4096
    // bytes: installed, read back at its own name, and listed.
    Arena a = arena_make();
    String cache = path_absolute(&a, os_current_directory(&a), fresh_cache(&a, "long"), HOST_IS_WINDOWS);
    String deep = str("module.rig");
    String directory = {};
    for (int i = 0; i < 6; i++) {
        directory = string_printf(&a, STR_FMT "%sdirectory-%d-with-a-name-long-enough-to-add-up-quickly",
                                  STR_ARG(directory), i ? "/" : "", i);
    }
    String path = string_printf(&a, STR_FMT "/file-with-a-long-name-too.rig", STR_ARG(directory));
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{deep, str("x :: 1;\n")});
    array_add(&files, Archive_File{path, str("long :: 2;\n")});
    String checksum = tree_hash(&a, files);
    String why = {};
    CHECK(cache_install(&a, cache, checksum, files, &why));
    CHECK_STR(why, "");
    String tree = cache_tree_path(&a, cache, checksum);
    String file = string_printf(&a, STR_FMT "%c" STR_FMT, STR_ARG(tree), SEPARATOR, STR_ARG(path));
    CHECK(file.count > 300);
    CHECK_STR(cache_file(&a, tree, string_cstr(&a, path)), "long :: 2;\n");
    String again = {};
    CHECK(tree_hash_directory(&a, tree, {}, str("in the cache"), &again, &why));
    CHECK_STR(again, string_cstr(&a, checksum));
    CHECK_EQ(os_file_kind(file), FILE_KIND_FILE);
    CHECK(os_remove_tree(cache));
    CHECK_EQ(os_file_kind(cache), FILE_KIND_NONE);
    array_free(&files);
    arena_free(&a);
}

TEST(cache_install_writes_the_longest_path_on_either_host) {
    // A path as long as an archive's may be below its top directory, 3072
    // bytes (archive.h), installed in a cache whose own path is 200 bytes
    // long, on Linux as on Windows: within PATH_MAX, 4096 bytes, with the
    // temporary directory's name between them.
    Arena a = arena_make();
    String cache = path_absolute(&a, os_current_directory(&a), fresh_cache(&a, "longest"), HOST_IS_WINDOWS);
    String pad = string_printf(&a, "%c", SEPARATOR);
    while (cache.count + pad.count < 200) pad = string_printf(&a, STR_FMT "c", STR_ARG(pad));
    cache = string_printf(&a, STR_FMT STR_FMT, STR_ARG(cache), STR_ARG(pad));
    CHECK(cache.count >= 200);
    // Segments of 99 bytes, then the last's ".rig".
    String path = {};
    for (int i = 0; i < 3068; i++) path = string_printf(&a, STR_FMT "%c", STR_ARG(path), i % 100 == 99 ? '/' : 'x');
    path = string_printf(&a, STR_FMT ".rig", STR_ARG(path));
    CHECK_EQ(path.count, 3072);
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{path, str("longest :: 3;\n")});
    String checksum = tree_hash(&a, files);
    String why = {};
    CHECK(cache_install(&a, cache, checksum, files, &why));
    CHECK_STR(why, "");
    String tree = cache_tree_path(&a, cache, checksum);
    CHECK_STR(cache_file(&a, tree, string_cstr(&a, path)), "longest :: 3;\n");
    String again = {};
    CHECK(tree_hash_directory(&a, tree, {}, str("in the cache"), &again, &why));
    CHECK_STR(again, string_cstr(&a, checksum));
    CHECK(os_remove_tree(cache));
    array_free(&files);
    arena_free(&a);
}

// Changes a file of the tree cache_install has just written, before it
// hashes it back: as a file system that changed a name or the bytes would.
static void change_a_file(String partial) {
    Arena scratch = arena_make(1024);
    os_write_file(string_printf(&scratch, STR_FMT "%ca%cb.rig", STR_ARG(partial), SEPARATOR, SEPARATOR),
                  str("changed\n"));
    arena_free(&scratch);
}

TEST(cache_install_checks_what_it_wrote) {
    // The checksum is the one the files on disk have, not the one of the
    // files it was given: what's renamed into place is what was asked for.
    Arena a = arena_make();
    String cache = fresh_cache(&a, "checks");
    Array<Archive_File> files = tree_files();
    String why = {};
    cache_install_after_write = change_a_file;
    CHECK(!cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    cache_install_after_write = nullptr;
    // The changed tree's checksum, Fact 10's sha256sum recipe's for
    // module.rig, a/b.rig as "changed\n" and an empty a/empty.rig.
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "what was written has the checksum sha256-2a695b48c8d0e8380a2cb90b"
                                                     "7394429cfa90f0eea009ac7c62239f68a8beba6e, not %s",
                                                 TREE_CHECKSUM)));
    CHECK_STR(cache_names(&a, cache), "");
    array_free(&files);
    arena_free(&a);
}

TEST(tree_hash_directory_refuses_links) {
    // A tree in the cache holds files and directories only, as an archive
    // does: a link (put there by hand; on Windows a junction) is refused,
    // never followed, as is anything else that's neither.
    Arena a = arena_make();
    String cache = fresh_cache(&a, "links");
    Array<Archive_File> files = tree_files();
    String why = {};
    CHECK(cache_install(&a, cache, str(TREE_CHECKSUM), files, &why));
    String tree = cache_tree_path(&a, cache, str(TREE_CHECKSUM));
    String link = string_printf(&a, STR_FMT "%ca%clink", STR_ARG(tree), SEPARATOR, SEPARATOR);
    CHECK(make_directory_link(&a, link, string_printf(&a, STR_FMT "%ca", STR_ARG(tree), SEPARATOR)));
    String checksum = {};
    CHECK(!tree_hash_directory(&a, tree, {}, str("in the cache"), &checksum, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "'" STR_FMT "' in the cache is a link", STR_ARG(link))));
    CHECK(os_remove_tree(link));
#ifndef _WIN32
    // A pipe is refused too, being neither a file nor a directory.
    String pipe = string_printf(&a, STR_FMT "/a/p", STR_ARG(tree));
    CHECK(mkfifo(string_cstr(&a, pipe), 0644) == 0);
    CHECK(!tree_hash_directory(&a, tree, {}, str("in the cache"), &checksum, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "'" STR_FMT "' in the cache isn't a file or a directory",
                                                 STR_ARG(pipe))));
    CHECK(os_remove_tree(pipe));
#endif
    // Removed, the tree is the files it was.
    CHECK(tree_hash_directory(&a, tree, {}, str("in the cache"), &checksum, &why));
    CHECK_STR(checksum, TREE_CHECKSUM);
    // A file that can't be read is named, with the system's reason: on
    // Windows one another program holds open sharing nothing, on Linux one
    // with no permissions (unless it runs as root, whom a mode doesn't
    // stop).
    String unreadable = string_printf(&a, STR_FMT "%ca%cb.rig", STR_ARG(tree), SEPARATOR, SEPARATOR);
#ifdef _WIN32
    HANDLE holder = CreateFileW(to_wide(&a, unreadable), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(holder != INVALID_HANDLE_VALUE);
    bool refused = holder != INVALID_HANDLE_VALUE;
    const u32 CANNOT_READ = ERROR_SHARING_VIOLATION;
#else
    CHECK(chmod(string_cstr(&a, unreadable), 0) == 0);
    bool refused = geteuid() != 0;
    const u32 CANNOT_READ = EACCES;
#endif
    if (refused) {
        why = {};
        CHECK(!tree_hash_directory(&a, tree, {}, str("in the cache"), &checksum, &why));
        CHECK_STR(why, string_cstr(&a, string_printf(&a, "cannot read '" STR_FMT "': %s", STR_ARG(unreadable),
                                                     reason(&a, CANNOT_READ))));
    }
#ifdef _WIN32
    if (holder != INVALID_HANDLE_VALUE) CloseHandle(holder);
#else
    CHECK(chmod(string_cstr(&a, unreadable), 0644) == 0);
#endif
    // A directory that isn't there can't be read.
    String missing = string_printf(&a, STR_FMT "%cmissing", STR_ARG(cache), SEPARATOR);
    CHECK(!tree_hash_directory(&a, missing, {}, str("in the cache"), &checksum, &why));
    CHECK(starts_with(why, string_cstr(&a, string_printf(&a, "cannot read '" STR_FMT "': ", STR_ARG(missing)))));
    CHECK(os_remove_tree(cache));
    array_free(&files);
    arena_free(&a);
}

TEST(tree_hash_directory_skips_a_top_file) {
    // rig vendor's copy of a library in modules/ holds its marker,
    // .rig-vendor, beside the library's files: hashed with it skipped, the
    // copy has the library's checksum. Only the top's file of that name is
    // skipped: one further down is the library's own.
    Arena a = arena_make();
    String tree = fresh_cache(&a, "skip");
    Array<Archive_File> files = tree_files();
    CHECK(os_make_directories(string_printf(&a, STR_FMT "%ca", STR_ARG(tree), SEPARATOR)));
    for (s64 i = 0; i < files.count; i++) {
        String path = string_printf(&a, STR_FMT "%c" STR_FMT, STR_ARG(tree), SEPARATOR, STR_ARG(files[i].path));
        CHECK(os_write_file(path, files[i].data));
    }
    String marker = string_printf(&a, STR_FMT "%c.rig-vendor", STR_ARG(tree), SEPARATOR);
    CHECK(os_write_file(marker, string_printf(&a, "# made by rig vendor; x file://m/x v1 %s\n", TREE_CHECKSUM)));
    String checksum = {}, why = {};
    CHECK(tree_hash_directory(&a, tree, str(".rig-vendor"), {}, &checksum, &why));
    CHECK_STR(checksum, TREE_CHECKSUM);
    CHECK(tree_hash_directory(&a, tree, {}, {}, &checksum, &why));
    CHECK(!string_eq(checksum, str(TREE_CHECKSUM)));
    String deeper = string_printf(&a, STR_FMT "%ca%c.rig-vendor", STR_ARG(tree), SEPARATOR, SEPARATOR);
    CHECK(os_write_file(deeper, str("")));
    CHECK(tree_hash_directory(&a, tree, str(".rig-vendor"), {}, &checksum, &why));
    CHECK(!string_eq(checksum, str(TREE_CHECKSUM)));
    CHECK(os_remove_tree(deeper));
    // With no `where`, a refusal names the path alone: a copy in modules/
    // isn't in the cache.
    String link = string_printf(&a, STR_FMT "%ca%clink", STR_ARG(tree), SEPARATOR, SEPARATOR);
    CHECK(make_directory_link(&a, link, string_printf(&a, STR_FMT "%ca", STR_ARG(tree), SEPARATOR)));
    CHECK(!tree_hash_directory(&a, tree, str(".rig-vendor"), {}, &checksum, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a, "'" STR_FMT "' is a link", STR_ARG(link))));
    CHECK(os_remove_tree(link));
    CHECK(os_remove_tree(tree));
    array_free(&files);
    arena_free(&a);
}
