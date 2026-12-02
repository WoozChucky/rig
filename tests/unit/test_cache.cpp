// test_cache.cpp: the cache of libraries' trees (issue #253): where it is
// (cache_directory_from, for both hosts on either, since it only reads the
// values it's given), and where a tree is in it. Uses test_os.cpp's
// SEPARATOR.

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
    arena_free(&a);
}

TEST(cache_directory_from_the_environment) {
    // cache_directory reads the environment rig runs in: RIG_CACHE, when
    // it's set, as the runner sets it for every test it runs, or else the
    // host's own place, or none. Whatever it is, it's absolute, or its
    // reason is said.
    Arena a = arena_make();
    String directory = {}, why = {};
    if (cache_directory(&a, &directory, &why)) {
        CHECK(directory.count > 0);
        CHECK_STR(path_absolute(&a, os_current_directory(&a), directory, CACHE_HOST_IS_WINDOWS),
                  string_cstr(&a, directory));
    } else {
        CHECK(why.count > 0);
    }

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
