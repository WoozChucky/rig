// test_package.cpp: the commands that fetch libraries (issue #253): where a
// file:// URL's archive is (file_url_archive), on the host the tests run
// on, as rig fetch finds it there. The commands themselves are tested end to
// end, by bin/run-tests's lock cases (tests/runner.cpp).

#include "test.h"

#include "../../src/package.h"

// file_url_archive's answer for `url` and `tag` in the project `project`:
// the archive's path, or why there's none, as a C string for CHECK_STR, and
// whether there's one.
static const char *url_archive(Arena *a, const char *project, String url, const char *tag, bool *found) {
    String archive = {}, why = {};
    *found = file_url_archive(a, str(project), url, str(tag), &archive, &why);
    return string_cstr(a, *found ? archive : why);
}

static const char *url_archive(Arena *a, const char *project, const char *url, const char *tag, bool *found) {
    return url_archive(a, project, str(url), tag, found);
}

TEST(file_url_archive_rules) {
    Arena a = arena_make();
    bool found = false;
#ifdef _WIN32
    const char *project = "C:\\p";
    // A relative directory is the project's; the archive is DIR/TAG.tar.gz,
    // with the host's separators.
    CHECK_STR(url_archive(&a, project, "file://archives/rig-json", "v1", &found),
              "C:\\p\\archives\\rig-json\\v1.tar.gz");
    CHECK(found);
    // A drive is absolute, written after file:// or after file:///.
    CHECK_STR(url_archive(&a, project, "file://C:/m", "v1", &found), "C:\\m\\v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file:///C:/m", "v1", &found), "C:\\m\\v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file://D:\\m\\n", "v1", &found), "D:\\m\\n\\v1.tar.gz");
    CHECK(found);
    // Escapes are decoded: %20 a space, %25 a '%', and a byte outside
    // ASCII as itself.
    CHECK_STR(url_archive(&a, project, "file://a%20b/c%25d", "v1", &found), "C:\\p\\a b\\c%d\\v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file://C:/Users/Jo\xC3\xA3o%20Silva/m", "v1", &found),
              "C:\\Users\\Jo\xC3\xA3o Silva\\m\\v1.tar.gz");
    CHECK(found);
    // A tag with '/' is a subdirectory.
    CHECK_STR(url_archive(&a, project, "file://archives/rig-json", "release/1.0", &found),
              "C:\\p\\archives\\rig-json\\release\\1.0.tar.gz");
    CHECK(found);
    // ".." takes the project's parent.
    CHECK_STR(url_archive(&a, project, "file://../mirror/rig-json", "v1", &found), "C:\\mirror\\rig-json\\v1.tar.gz");
    CHECK(found);
#else
    const char *project = "/p";
    CHECK_STR(url_archive(&a, project, "file://archives/rig-json", "v1", &found), "/p/archives/rig-json/v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file:///srv/m", "v1", &found), "/srv/m/v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file://a%20b/c%25d", "v1", &found), "/p/a b/c%d/v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file:///home/Jo\xC3\xA3o%20Silva/m", "v1", &found),
              "/home/Jo\xC3\xA3o Silva/m/v1.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file://archives/rig-json", "release/1.0", &found),
              "/p/archives/rig-json/release/1.0.tar.gz");
    CHECK(found);
    CHECK_STR(url_archive(&a, project, "file://../mirror/rig-json", "v1", &found), "/mirror/rig-json/v1.tar.gz");
    CHECK(found);
    // On Linux a drive is a relative directory's name like any other.
    CHECK_STR(url_archive(&a, project, "file://C:/m", "v1", &found), "/p/C:/m/v1.tar.gz");
    CHECK(found);
#endif
    // Hex digits of either case: %2f is a '/', which separates.
    CHECK_STR(url_archive(&a, project, "file://a%2fb%2Fc", "v1", &found),
              HOST_IS_WINDOWS ? "C:\\p\\a\\b\\c\\v1.tar.gz" : "/p/a/b/c/v1.tar.gz");
    CHECK(found);
    // An escape may end the URL.
    CHECK_STR(url_archive(&a, project, "file://a%20", "v1", &found),
              HOST_IS_WINDOWS ? "C:\\p\\a \\v1.tar.gz" : "/p/a /v1.tar.gz");
    CHECK(found);

    // An escape is '%' and two hex digits; one cut short, or of other
    // characters, is refused.
    CHECK_STR(url_archive(&a, project, "file://x%2", "v1", &found), "'file://x%2' has a bad escape");
    CHECK(!found);
    CHECK_STR(url_archive(&a, project, "file://x%zz", "v1", &found), "'file://x%zz' has a bad escape");
    CHECK(!found);
    CHECK_STR(url_archive(&a, project, "file://x%", "v1", &found), "'file://x%' has a bad escape");
    CHECK(!found);
    // The escape's digits must be inside the URL: here the byte past its end
    // is a hex digit, so a check that reads one byte too far would decode it.
    CHECK_STR(url_archive(&a, project, String{(const u8 *)"file://x%2f", 10}, "v1", &found),
              "'file://x%2' has a bad escape");
    CHECK(!found);
    // A zero byte, escaped or as it is (a lock's word may hold one), would
    // end the path where the system reads it, naming another file.
    CHECK_STR(url_archive(&a, project, "file://x%00y", "v1", &found),
              "'file://x%00y' holds a zero byte, which no path can");
    CHECK(!found);
    CHECK_STR(url_archive(&a, project, String{(const u8 *)"file://x\0y", 10}, "v1", &found),
              "'file://x\\0y' holds a zero byte, which no path can");
    CHECK(!found);
    // file:// with nothing after it names no directory: not the project's,
    // nor the root.
    CHECK_STR(url_archive(&a, project, "file://", "v1", &found), "'file://' names no directory");
    CHECK(!found);
    // Nor does a directory of separators alone: it would be the root, and on
    // Windows "//TAG.tar.gz" would be a share on a server named by the tag.
    CHECK_STR(url_archive(&a, project, "file:///", "v1", &found), "'file:///' names no directory");
    CHECK(!found);
    CHECK_STR(url_archive(&a, project, "file:////%2F", "v1", &found), "'file:////%2F' names no directory");
    CHECK(!found);
#ifdef _WIN32
    CHECK_STR(url_archive(&a, project, "file://\\", "v1", &found), "'file://\\' names no directory");
    CHECK(!found);
#endif
    // Only a file:// URL names an archive on the disk.
    CHECK_STR(url_archive(&a, project, "https://github.com/WoozChucky/rig-json", "v1", &found),
              "'https://github.com/WoozChucky/rig-json' isn't a file:// URL");
    CHECK(!found);
    arena_free(&a);
}
