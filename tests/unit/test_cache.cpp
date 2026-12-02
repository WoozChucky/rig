// test_cache.cpp: the cache of libraries' trees (issue #253): where it is
// (cache_directory_from, for both hosts on either, since it only reads the
// values it's given), and where a tree is in it. Uses test_os.cpp's
// SEPARATOR, variable_save, variable_set and variable_restore.

#include "test.h"

#include "../../src/cache.h"

// cache_directory_from with these values; *directory, or *why when it
// fails, as a C string for CHECK_STR, and whether it succeeded.
static const char *cache_place(Arena *a, bool windows, const char *current, const char *rig_cache,
                               const char *local_app_data, const char *xdg_cache_home, const char *home, bool *found) {
    String directory = {}, why = {};
    *found = cache_directory_from(a, windows, str(current), str(rig_cache), str(local_app_data), str(xdg_cache_home),
                                  str(home), &directory, &why);
    return string_cstr(a, *found ? directory : why);
}

TEST(cache_directory_rules) {
    Arena a = arena_make();
    bool found = false;

    // Windows: RIG_CACHE first, made absolute from the current directory;
    // then LOCALAPPDATA's rig\cache, when it's absolute. XDG_CACHE_HOME and
    // HOME are Linux's, and count for nothing here.
    CHECK_STR(cache_place(&a, true, "C:\\w", "x\\c", "C:\\Users\\me\\AppData\\Local", "", "", &found), "C:\\w\\x\\c");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "D:/cache", "", "", "", &found), "D:\\cache");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "C:\\Users\\Jo\xC3\xA3o Silva\\AppData\\Local", "", "", &found),
              "C:\\Users\\Jo\xC3\xA3o Silva\\AppData\\Local\\rig\\cache");
    CHECK(found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "\\\\server\\share\\me", "", "", &found),
              "\\\\server\\share\\me\\rig\\cache");
    CHECK(found);
    const char *none_on_windows = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "AppData\\Local", "/x", "/home/me", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "C:AppData", "", "", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "\\Users\\me\\AppData\\Local", "", "", &found), none_on_windows);
    CHECK(!found);
    CHECK_STR(cache_place(&a, true, "C:\\w", "", "", "", "", &found), none_on_windows);
    CHECK(!found);

    // Linux: RIG_CACHE first; then XDG_CACHE_HOME's rig, when it's absolute
    // (the XDG spec ignores a relative one); then HOME's .cache/rig.
    // LOCALAPPDATA is Windows', and counts for nothing here.
    CHECK_STR(cache_place(&a, false, "/w", "c", "C:\\x", "/x", "/home/me", &found), "/w/c");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "/w", "", "", "/x", "/home/me", &found), "/x/rig");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "/w", "", "", "rel", "/home/me", &found), "/home/me/.cache/rig");
    CHECK(found);
    CHECK_STR(cache_place(&a, false, "/w", "", "", "", "/home/Jo\xC3\xA3o Silva/", &found),
              "/home/Jo\xC3\xA3o Silva/.cache/rig");
    CHECK(found);
    const char *none_on_linux = "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set";
    CHECK_STR(cache_place(&a, false, "/w", "", "C:\\x", "", "", &found), none_on_linux);
    CHECK(!found);
    CHECK_STR(cache_place(&a, false, "/w", "", "", "rel", "home", &found), none_on_linux);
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
        CHECK_STR(path_absolute(&a, os_current_directory(&a), directory, CACHE_HOST_IS_WINDOWS),
                  string_cstr(&a, directory));
    } else {
        CHECK(why.count > 0);
    }

    // RIG_CACHE, set, is the cache, outside ASCII too, and made absolute
    // from the current directory when it's relative; with it unset, the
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
    CHECK(cache_directory(&a, &directory, &why));
    CHECK_STR(directory, string_cstr(&a, string_printf(&a, STR_FMT "%crel", STR_ARG(os_current_directory(&a)),
                                                       SEPARATOR)));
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

    // os_environment: a variable that isn't set is false; PATH is set on
    // every host the tests run on.
    String value = {};
    CHECK(!os_environment(&a, str("RIG_NO_SUCH_VARIABLE_FOR_THE_TESTS"), &value));
    CHECK(os_environment(&a, str("PATH"), &value));
    CHECK(value.count > 0);

    // One set to "" is set, and empty; one outside ASCII is UTF-8 (on
    // Windows set in UTF-16, as GetEnvironmentVariableW reads it).
#ifdef _WIN32
    CHECK(SetEnvironmentVariableW(L"RIG_CACHE_TEST_VALUE", L""));
#else
    CHECK(setenv("RIG_CACHE_TEST_VALUE", "", 1) == 0);
#endif
    value = str("x");
    CHECK(os_environment(&a, str("RIG_CACHE_TEST_VALUE"), &value));
    CHECK_EQ(value.count, 0);
#ifdef _WIN32
    CHECK(SetEnvironmentVariableW(L"RIG_CACHE_TEST_VALUE", L"C:\\Jo\u00E3o Silva\\\u65E5\u672C"));
#else
    CHECK(setenv("RIG_CACHE_TEST_VALUE", "C:\\Jo\xC3\xA3o Silva\\\xE6\x97\xA5\xE6\x9C\xAC", 1) == 0);
#endif
    CHECK(os_environment(&a, str("RIG_CACHE_TEST_VALUE"), &value));
    CHECK_STR(value, "C:\\Jo\xC3\xA3o Silva\\\xE6\x97\xA5\xE6\x9C\xAC");
#ifdef _WIN32
    SetEnvironmentVariableW(L"RIG_CACHE_TEST_VALUE", nullptr);
#else
    unsetenv("RIG_CACHE_TEST_VALUE");
#endif
    arena_free(&a);
}
