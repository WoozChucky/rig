// test_package.cpp: the commands that fetch libraries (issue #253): where a
// file:// URL's archive is (file_url_archive), on the host the tests run
// on, as rig fetch finds it there; how rig get edits a lock
// (lock_set_dependency), writes a file:// URL into one (file_url_written),
// and names a library (library_name); and (issue #254) an https:// URL's
// lock form (repo_url_normal), its tag's archive on its host
// (host_archive_url), and the line rig get writes for it, its gitea marker
// (get_marks_gitea, get_lock_line), what fetch_files makes of its archive,
// or says when it can't be had, and what rig get writes and says for it
// (command_get_in), through test_net.cpp's fake transport; and (issue #255)
// how a lock is rebuilt from its libraries' own locks (lock_resolve, with a
// fake reader of those locks), the URLs of their lines
// (library_lock_url), the lock written with its dependency lines replaced
// (lock_write_dependencies), what rig get and rig remove say changed
// (lock_changes), whether two sets of lines are one lock's in any order
// (lock_lines_equal), and rig get's refusal of an https:// library whose
// lock has a relative file:// line (command_get_in); what rig remove
// refuses, writes and says (command_remove_in), its notes of rig vendor's
// copies among it, in a project and a cache of the test's own; and rig
// vendor's marker (vendor_marker, vendor_marker_read), and what rig vendor
// refuses, writes and says (command_vendor_in), when its writing fails too,
// through its hooks (vendor_install_after_write,
// vendor_install_before_rename). Uses test_os.cpp's
// make_directory_link and reason. The commands themselves are tested end
// to end, by bin/run-tests's lock cases (tests/runner.cpp).

#include "test.h"

#include "../../src/package.h"

#ifndef _WIN32
#include <sys/stat.h>  // chmod
#include <unistd.h>    // geteuid
#endif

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
    // On Windows, a share on a server, reached over the network, and a
    // device's path are refused, however their separators are written:
    // only a drive's directory, or the project's, is read.
    const char *not_local[] = {"file:////h/s/x", "file://\\\\h\\s\\x", "file:///\\h/s", "file:////./pipe/x",
                               "file:////?/C:/x", "file://%5C%5Ch%5Cs"};
    for (const char *url : not_local) {
        CHECK_STR(url_archive(&a, project, url, "v1", &found),
                  string_cstr(&a, string_printf(&a,
                                                "'%s' names a network share or a device; rig reads file:// "
                                                "archives only from local directories",
                                                url)));
        CHECK(!found);
    }
    // A path that starts with one separator is the current drive's root's.
    CHECK_STR(url_archive(&a, project, "file:///m", "v1", &found), "C:\\m\\v1.tar.gz");
    CHECK(found);
#else
    // On Linux two separators are one, and a share's is a directory like
    // any other.
    CHECK_STR(url_archive(&a, project, "file:////h/s/x", "v1", &found), "/h/s/x/v1.tar.gz");
    CHECK(found);
#endif
    // Only a file:// URL names an archive on the disk.
    CHECK_STR(url_archive(&a, project, "https://github.com/WoozChucky/rig-json", "v1", &found),
              "'https://github.com/WoozChucky/rig-json' isn't a file:// URL");
    CHECK(!found);
    arena_free(&a);
}

// Checksums for the lock lines below: any 64 lowercase hex digits will do,
// as writing a lock hashes nothing; but each line of a lock has its own, as
// project_read_lock wants.
#define LOCK_SUM_1 "sha256-1111111111111111111111111111111111111111111111111111111111111111"
#define LOCK_SUM_2 "sha256-2222222222222222222222222222222222222222222222222222222222222222"
#define LOCK_SUM_3 "sha256-3333333333333333333333333333333333333333333333333333333333333333"
#define LOCK_SUM_4 "sha256-4444444444444444444444444444444444444444444444444444444444444444"
#define LOCK_SUM_5 "sha256-5555555555555555555555555555555555555555555555555555555555555555"
#define LOCK_SUM_6 "sha256-6666666666666666666666666666666666666666666666666666666666666666"
#define LOCK_SUM_7 "sha256-7777777777777777777777777777777777777777777777777777777777777777"
#define LOCK_SUM_8 "sha256-8888888888888888888888888888888888888888888888888888888888888888"
#define LOCK_SUM_9 "sha256-9999999999999999999999999999999999999999999999999999999999999999"
#define LOCK_SUM_10 "sha256-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"

// lock_set_dependency's answer for lock `text` and the direct dependency
// NAME URL TAG CHECKSUM, with the gitea marker when `gitea`, as a C string
// for CHECK_STR.
static const char *lock_set(Arena *a, const char *text, const char *name, const char *url, const char *tag,
                            const char *checksum, bool gitea = false) {
    Lock_Dependency dependency = {str(name), str(url), str(tag), str(checksum), {}, 0, gitea};
    return string_cstr(a, lock_set_dependency(a, str(text), &dependency));
}

TEST(lock_set_dependency_inserts_in_order) {
    Arena a = arena_make();
    const char *lock = "rig.lock 1\n"
                       "b  file://b  v1  " LOCK_SUM_1 "\n"
                       "d  file://d  v1  " LOCK_SUM_1 "\n";
    // A new line goes where its name sorts: first, between, and last.
    CHECK_STR(lock_set(&a, lock, "a", "file://a", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "a  file://a  v1  " LOCK_SUM_2 "\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n"
              "d  file://d  v1  " LOCK_SUM_1 "\n");
    CHECK_STR(lock_set(&a, lock, "c", "file://c", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n"
              "c  file://c  v1  " LOCK_SUM_2 "\n"
              "d  file://d  v1  " LOCK_SUM_1 "\n");
    CHECK_STR(lock_set(&a, lock, "e", "file://e", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n"
              "d  file://d  v1  " LOCK_SUM_1 "\n"
              "e  file://e  v1  " LOCK_SUM_2 "\n");
    // A name the lock has is replaced in its place.
    CHECK_STR(lock_set(&a, lock, "b", "file://b", "v2", LOCK_SUM_3),
              "rig.lock 1\n"
              "b  file://b  v2  " LOCK_SUM_3 "\n"
              "d  file://d  v1  " LOCK_SUM_1 "\n");
    // A last line goes right after the last dependency line, before what
    // follows it.
    CHECK_STR(lock_set(&a,
                       "rig.lock 1\n"
                       "b  file://b  v1  " LOCK_SUM_1 "\n"
                       "# the end\n",
                       "e", "file://e", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n"
              "e  file://e  v1  " LOCK_SUM_2 "\n"
              "# the end\n");
    // With no dependency line, the first goes after the module line, else
    // after the format line, which gets a line break when it had none.
    CHECK_STR(lock_set(&a, "rig.lock 1\nmodule m\n# mine\n", "x", "file://x", "v1", LOCK_SUM_2),
              "rig.lock 1\nmodule m\nx  file://x  v1  " LOCK_SUM_2 "\n# mine\n");
    CHECK_STR(lock_set(&a, "rig.lock 1", "x", "file://x", "v1", LOCK_SUM_2),
              "rig.lock 1\nx  file://x  v1  " LOCK_SUM_2 "\n");
    // Right after the format line, before a comment that follows it.
    CHECK_STR(lock_set(&a, "rig.lock 1\n# end\n", "x", "file://x", "v1", LOCK_SUM_2),
              "rig.lock 1\nx  file://x  v1  " LOCK_SUM_2 "\n# end\n");
    // No lock yet: a new one, its header, then the line, its words two
    // spaces apart.
    CHECK_STR(lock_set(&a, "", "x", "file://x", "v1", LOCK_SUM_2),
              "# rig.lock: written by rig get; commit it\n"
              "rig.lock 1\n"
              "x  file://x  v1  " LOCK_SUM_2 "\n");
    arena_free(&a);
}

TEST(lock_set_dependency_sorts_and_aligns) {
    Arena a = arena_make();
    // Lines out of order, as a hand edit or a merge leaves them, a comment
    // between them, and words a space apart: the comment keeps its place,
    // and the dependency lines, the new one among them, are sorted into
    // the dependency lines' places, then the new one's, right after the
    // last. Each column is as wide as its longest entry, then two spaces;
    // a line's last column has no space after it, and via is the last.
    CHECK_STR(lock_set(&a,
                       "rig.lock 1\n"
                       "ddd file://d v1 " LOCK_SUM_1 " via bb\n"
                       "# about bb\n"
                       "bb file://bb/rig-bb v10.2 " LOCK_SUM_2 "\n",
                       "c", "file://cccc", "v3", LOCK_SUM_3),
              "rig.lock 1\n"
              "bb   file://bb/rig-bb  v10.2  " LOCK_SUM_2 "\n"
              "# about bb\n"
              "c    file://cccc       v3     " LOCK_SUM_3 "\n"
              "ddd  file://d          v1     " LOCK_SUM_1 "  via bb\n");
    // By the names' bytes, not their letters: an upper-case letter before
    // every lower-case one, and a name before a longer one it starts.
    CHECK_STR(lock_set(&a,
                       "rig.lock 1\n"
                       "ab file://ab v1 " LOCK_SUM_1 "\n"
                       "Zed file://z v1 " LOCK_SUM_1 "\n",
                       "a", "file://a", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "Zed  file://z   v1  " LOCK_SUM_1 "\n"
              "a    file://a   v1  " LOCK_SUM_2 "\n"
              "ab   file://ab  v1  " LOCK_SUM_1 "\n");
    // A library may be named module: right after the format line, a line
    // of a dependency's words is its line, not the module line, so it's
    // sorted and aligned with the others, and replaced as any other is.
    const char *module_named = "rig.lock 1\nmodule file://m v1 " LOCK_SUM_1 "\n";
    CHECK_STR(lock_set(&a, module_named, "b", "file://b", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "b       file://b  v1  " LOCK_SUM_2 "\n"
              "module  file://m  v1  " LOCK_SUM_1 "\n");
    CHECK_STR(lock_set(&a, module_named, "module", "file://m", "v2", LOCK_SUM_3),
              "rig.lock 1\nmodule  file://m  v2  " LOCK_SUM_3 "\n");
    // A column is as wide as its longest entry's characters, not its
    // bytes: ã, two bytes in UTF-8, takes one place, as João takes four.
    CHECK_STR(lock_set(&a, "rig.lock 1\nb file://m/abcd v1 " LOCK_SUM_1 "\n", "a", "file://m/Jo\xC3\xA3o", "v1",
                       LOCK_SUM_2),
              "rig.lock 1\n"
              "a  file://m/Jo\xC3\xA3o  v1  " LOCK_SUM_2 "\n"
              "b  file://m/abcd  v1  " LOCK_SUM_1 "\n");
    // The line set has its via, the names joined by ',', aligned with the
    // others' columns.
    Lock_Dependency needed = {str("a"), str("file://a"), str("v1"), str(LOCK_SUM_2), {}, 0, false};
    array_add(&needed.via, str("b"));
    array_add(&needed.via, str("cc"));
    CHECK_STR(lock_set_dependency(&a, str("rig.lock 1\nbb file://bb v10 " LOCK_SUM_1 "\n"), &needed),
              "rig.lock 1\n"
              "a   file://a   v1   " LOCK_SUM_2 "  via b,cc\n"
              "bb  file://bb  v10  " LOCK_SUM_1 "\n");
    array_free(&needed.via);
    arena_free(&a);
}

TEST(lock_set_dependency_keeps_the_rest) {
    Arena a = arena_make();
    // A byte-order mark, CRLF line breaks, comments with spaces after them,
    // one between the dependency lines, tabs between a line's words, and
    // via on the line replaced and on another. All but the dependency
    // lines is kept byte for byte; those are aligned, each ending as the
    // file's first line does, the replaced one without its via (rig get
    // makes it a direct dependency), the other with its own.
    CHECK_STR(lock_set(&a,
                       "\xEF\xBB\xBF# my lock  \r\n"
                       "rig.lock 1\r\n"
                       "module app\r\n"
                       "json\thttps://x/rig-json\tv1\t" LOCK_SUM_1 " via utf8\r\n"
                       "# between  \r\n"
                       "utf8 file://utf8/x v2 " LOCK_SUM_2 " via json \r\n",
                       "json", "file://j", "v1.5", LOCK_SUM_3),
              "\xEF\xBB\xBF# my lock  \r\n"
              "rig.lock 1\r\n"
              "module app\r\n"
              "json  file://j       v1.5  " LOCK_SUM_3 "\r\n"
              "# between  \r\n"
              "utf8  file://utf8/x  v2    " LOCK_SUM_2 "  via json\r\n");
    // A new line in a CRLF lock ends in "\r\n" too.
    CHECK_STR(lock_set(&a, "rig.lock 1\r\nb file://b v1 " LOCK_SUM_1 "\r\n", "a", "file://a", "v1", LOCK_SUM_2),
              "rig.lock 1\r\n"
              "a  file://a  v1  " LOCK_SUM_2 "\r\n"
              "b  file://b  v1  " LOCK_SUM_1 "\r\n");
    // The file's line break is its first one's: the dependency lines take
    // "\n" here, though the old one ended in "\r\n".
    CHECK_STR(lock_set(&a, "rig.lock 1\nb file://b v1 " LOCK_SUM_1 "\r\n", "a", "file://a", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "a  file://a  v1  " LOCK_SUM_2 "\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n");
    // A last line without a line break stays so when no line comes after
    // it.
    CHECK_STR(lock_set(&a, "rig.lock 1\nb file://b v1 " LOCK_SUM_1 "\n# end", "c", "file://c", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "b  file://b  v1  " LOCK_SUM_1 "\n"
              "c  file://c  v1  " LOCK_SUM_2 "\n"
              "# end");
    arena_free(&a);
}

TEST(lock_set_dependency_gitea_column) {
    Arena a = arena_make();
    // A line with the gitea marker gives the lock a column for it, after
    // the URLs, which the lines without it fill with spaces, so the tags
    // stay aligned; no line ends in a space. The spaces are written apart
    // here: a column's padding, then the two between columns.
    const char *marked = "rig.lock 1\n"
                         "a  https://h/a" "    " "  " "     " "  " "v1  " LOCK_SUM_1 "\n"
                         "b  https://h/bb" "   " "  " "     " "  " "v2  " LOCK_SUM_2 "\n"
                         "c  https://x.org/c" "" "  " "gitea" "  " "v3  " LOCK_SUM_3 "\n";
    CHECK_STR(lock_set(&a,
                       "rig.lock 1\n"
                       "a https://h/a v1 " LOCK_SUM_1 "\n"
                       "b https://h/bb v2 " LOCK_SUM_2 "\n",
                       "c", "https://x.org/c", "v3", LOCK_SUM_3, true),
              marked);
    // The same line without the marker: no line has one, so the column
    // goes.
    CHECK_STR(lock_set(&a, marked, "c", "https://x.org/c", "v3", LOCK_SUM_3),
              "rig.lock 1\n"
              "a  https://h/a" "    " "  " "v1  " LOCK_SUM_1 "\n"
              "b  https://h/bb" "   " "  " "v2  " LOCK_SUM_2 "\n"
              "c  https://x.org/c" "" "  " "v3  " LOCK_SUM_3 "\n");
    // A line read with the marker keeps it, and its via; a tag named gitea
    // is a tag (its fifth word isn't a checksum), and lines up with the
    // others.
    CHECK_STR(lock_set(&a,
                       "rig.lock 1\n"
                       "e https://z/e gitea " LOCK_SUM_3 "\n"
                       "d https://y/d gitea v1 " LOCK_SUM_1 " via e\n",
                       "a", "file://a", "v1", LOCK_SUM_2),
              "rig.lock 1\n"
              "a  file://a" "   " "  " "     " "  " "v1" "   " "  " LOCK_SUM_2 "\n"
              "d  https://y/d" "" "  " "gitea" "  " "v1" "   " "  " LOCK_SUM_1 "  via e\n"
              "e  https://z/e" "" "  " "     " "  " "gitea" "" "  " LOCK_SUM_3 "\n");
    arena_free(&a);
}

// The dependency lines of the lock whose lines after its format line are
// `body`, read as a build reads them (project_read_lock), in the arena: a
// test's way to write lock lines.
static Array<Lock_Dependency> lock_lines(Arena *a, const char *body) {
    Project project = {};
    String why = {};
    String text = string_printf(a, "rig.lock 1\n%s", body);
    CHECK(project_read_lock(a, str("TEST"), text, &project, &why));
    CHECK_STR(why, "");
    return project.dependencies;
}

// lock_write_dependencies' answer for lock `text` and the lines `body`
// (lock_lines'), as a C string for CHECK_STR.
static const char *lock_written(Arena *a, const char *text, const char *body) {
    return string_cstr(a, lock_write_dependencies(a, str(text), lock_lines(a, body)));
}

TEST(lock_write_dependencies_places) {
    Arena a = arena_make();
    const char *three = "# mine\n"
                        "rig.lock 1\n"
                        "module app\n"
                        "a  file://a  v1  " LOCK_SUM_1 "\n"
                        "# about b\n"
                        "b  file://b  v1  " LOCK_SUM_2 "\n"
                        "c  file://c  v1  " LOCK_SUM_3 "\n"
                        "# the end\n";
    // Three lines become two: the two take the first two places, sorted,
    // and the third place goes; the comment between them stays.
    CHECK_STR(lock_written(&a, three,
                           "c file://c v1 " LOCK_SUM_3 "\n"
                           "a file://a v1 " LOCK_SUM_1 "\n"),
              "# mine\n"
              "rig.lock 1\n"
              "module app\n"
              "a  file://a  v1  " LOCK_SUM_1 "\n"
              "# about b\n"
              "c  file://c  v1  " LOCK_SUM_3 "\n"
              "# the end\n");
    // None: every place goes, and the rest stays byte for byte.
    CHECK_STR(lock_written(&a, three, ""), "# mine\nrig.lock 1\nmodule app\n# about b\n# the end\n");
    // Two become four: the new ones go right after the last place, before
    // what follows it (a last line with no line break, which keeps none),
    // and all four are sorted into the places, aligned, the via and the
    // gitea marker in their columns. The spaces are written apart: a
    // column's padding, then the two between columns.
    const char *four = "d file://d v1 " LOCK_SUM_2 " via b\n"
                       "c https://h/c gitea v2 " LOCK_SUM_3 "\n"
                       "a file://a v1 " LOCK_SUM_4 "\n"
                       "b file://b v1 " LOCK_SUM_1 "\n";
    const char *written = lock_written(&a,
                                       "rig.lock 1\n"
                                       "b file://b v1 " LOCK_SUM_1 "\n"
                                       "# about d\n"
                                       "d file://d v1 " LOCK_SUM_2 "\n"
                                       "# the end",
                                       four);
    CHECK_STR(written,
              "rig.lock 1\n"
              "a  file://a" "   " "  " "     " "  " "v1  " LOCK_SUM_4 "\n"
              "# about d\n"
              "b  file://b" "   " "  " "     " "  " "v1  " LOCK_SUM_1 "\n"
              "c  https://h/c" "" "  " "gitea" "  " "v2  " LOCK_SUM_3 "\n"
              "d  file://d" "   " "  " "     " "  " "v1  " LOCK_SUM_2 "  via b\n"
              "# the end");
    // Read back, it's the lines it was given.
    Project project = {};
    String why = {};
    CHECK(project_read_lock(&a, str("TEST"), str(written), &project, &why));
    CHECK(lock_lines_equal(project.dependencies, lock_lines(&a, four)));
    // A CRLF lock keeps its line breaks.
    CHECK_STR(lock_written(&a, "rig.lock 1\r\nb file://b v1 " LOCK_SUM_1 "\r\n",
                           "a file://a v1 " LOCK_SUM_2 "\nb file://b v1 " LOCK_SUM_1 "\n"),
              "rig.lock 1\r\n"
              "a  file://a  v1  " LOCK_SUM_2 "\r\n"
              "b  file://b  v1  " LOCK_SUM_1 "\r\n");
    // No format line: a new lock, its header after whatever the text has,
    // then the lines; with none, the header alone.
    CHECK_STR(lock_written(&a, "", "b file://b v1 " LOCK_SUM_1 " via a\na file://a v1 " LOCK_SUM_2 "\n"),
              "# rig.lock: written by rig get; commit it\n"
              "rig.lock 1\n"
              "a  file://a  v1  " LOCK_SUM_2 "\n"
              "b  file://b  v1  " LOCK_SUM_1 "  via a\n");
    CHECK_STR(lock_written(&a, "# mine", ""), "# mine\n# rig.lock: written by rig get; commit it\nrig.lock 1\n");
    // A byte order mark alone is kept, and the header follows it on its
    // first line.
    CHECK_STR(lock_written(&a, "\xEF\xBB\xBF", ""), "\xEF\xBB\xBF# rig.lock: written by rig get; commit it\nrig.lock 1\n");
    arena_free(&a);
}

// The lines `before` and `after` (lock_lines'), and lock_changes' lines for
// them, but `skip`'s, each ending in "\n", as a C string for CHECK_STR.
static const char *lock_changed(Arena *a, const char *before, const char *after, const char *skip) {
    Array<String> said = lock_changes(a, lock_lines(a, before), lock_lines(a, after), str(skip));
    String all = str("");
    for (s64 i = 0; i < said.count; i++) all = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(all), STR_ARG(said[i]));
    return string_cstr(a, all);
}

TEST(lock_changes_lines) {
    Arena a = arena_make();
    // Each change, in name order: a line added (with a via and without), one
    // removed, one at another tag (with a via and without), a direct line
    // that stays via another, a via line that is direct now, a via that
    // changed alone, and lines that didn't change, which say nothing, a via
    // in another order among them.
    const char *before = "app file://app v1 " LOCK_SUM_1 "\n"
                         "bytes file://bytes v1.0.0 " LOCK_SUM_2 " via json\n"
                         "chess file://chess v1.0.0 " LOCK_SUM_3 "\n"
                         "old file://old v1 " LOCK_SUM_4 " via json\n"
                         "same file://same v1 " LOCK_SUM_5 " via b,a\n"
                         "utf8 file://utf8 v1.2.0 " LOCK_SUM_6 " via json\n"
                         "xml file://xml v1 " LOCK_SUM_7 "\n"
                         "yaml file://yaml v1 " LOCK_SUM_8 " via chess\n";
    const char *after = "app file://app v2 " LOCK_SUM_1 "\n"
                        "bytes file://bytes v1.0.0 " LOCK_SUM_2 " via chess,json\n"
                        "chess file://chess v1.0.0 " LOCK_SUM_3 " via json\n"
                        "json file://json v0.1.0 " LOCK_SUM_9 "\n"
                        "new file://new v3 " LOCK_SUM_10 " via json\n"
                        "same file://same v1 " LOCK_SUM_5 " via a,b\n"
                        "utf8 file://utf8 v1.3.0 " LOCK_SUM_6 " via json\n"
                        "xml file://xml v1 " LOCK_SUM_7 "\n"
                        "yaml file://yaml v1 " LOCK_SUM_8 "\n";
    CHECK_STR(lock_changed(&a, before, after, "json"),
              "updated app v2 (was v1)\n"
              "bytes v1.0.0 is via chess,json now\n"
              "chess v1.0.0 is no longer a direct dependency; it stays via json\n"
              "added new v3 via json\n"
              "removed old v1, which nothing needs now\n"
              "updated utf8 v1.3.0 (was v1.2.0) via json\n"
              "yaml v1 is a direct dependency now\n");
    // At the same tag, another URL, marker or checksum (a mirror, a marker
    // written by hand, a tag that moved) is a change, its words said as
    // the lock has them, rather than a change of its via; at another tag,
    // `updated` says it.
    CHECK_STR(lock_changed(&a,
                           "forge https://h/forge v1 " LOCK_SUM_1 " via json\n"
                           "mirror file://a/mirror v1 " LOCK_SUM_2 " via json\n"
                           "moved file://moved v1 " LOCK_SUM_3 " via json\n"
                           "tagged file://a/tagged v1 " LOCK_SUM_4 " via json\n",
                           "forge https://h/forge gitea v1 " LOCK_SUM_1 " via json\n"
                           "mirror file://b/mirror v1 " LOCK_SUM_2 " via json\n"
                           "moved file://moved v1 " LOCK_SUM_5 " via chess,json\n"
                           "tagged file://b/tagged v2 " LOCK_SUM_6 " via json\n",
                           ""),
              "changed forge v1: https://h/forge gitea " LOCK_SUM_1 " (was https://h/forge " LOCK_SUM_1 ") via json\n"
              "changed mirror v1: file://b/mirror " LOCK_SUM_2 " (was file://a/mirror " LOCK_SUM_2 ") via json\n"
              "changed moved v1: file://moved " LOCK_SUM_5 " (was file://moved " LOCK_SUM_3 ") via chess,json\n"
              "updated tagged v2 (was v1) via json\n");
    // Not skipped, json's line is said too: added, and with no via.
    CHECK_STR(lock_changed(&a, "", "json file://json v0.1.0 " LOCK_SUM_9 "\n", ""), "added json v0.1.0\n");
    // Nothing changed, nothing said.
    CHECK_STR(lock_changed(&a, before, before, ""), "");
    arena_free(&a);
}

TEST(lock_lines_equal_words) {
    Arena a = arena_make();
    const char *lines = "a file://a v1 " LOCK_SUM_1 " via b,c\n"
                        "b https://h/b gitea v1 " LOCK_SUM_2 "\n";
    // In any order, the same words.
    CHECK(lock_lines_equal(lock_lines(&a, lines), lock_lines(&a, "b https://h/b gitea v1 " LOCK_SUM_2 "\n"
                                                                 "a file://a v1 " LOCK_SUM_1 " via b,c\n")));
    // Any word changed is another line: the URL, the tag, the checksum, the
    // marker, the via, and its order; and a line more or less.
    const char *others[] = {
        "a file://A v1 " LOCK_SUM_1 " via b,c\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v2 " LOCK_SUM_1 " via b,c\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_3 " via b,c\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_1 " via b,c\nb https://h/b v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_1 " via b\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_1 " via c,b\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_1 "\nb https://h/b gitea v1 " LOCK_SUM_2 "\n",
        "a file://a v1 " LOCK_SUM_1 " via b,c\n",
        "a file://a v1 " LOCK_SUM_1 " via b,c\nc https://h/b gitea v1 " LOCK_SUM_2 "\n",
    };
    for (const char *other : others) CHECK(!lock_lines_equal(lock_lines(&a, lines), lock_lines(&a, other)));
    arena_free(&a);
}

// host_archive_url's answer for `repo_url` at `tag`: the archive's URL, or
// why there's none, as a C string, and whether there's one.
static const char *archive_url(Arena *a, const char *repo_url, const char *tag, bool gitea, bool from_get,
                               bool *found) {
    String url = {}, why = {};
    Library_Source library = {str(repo_url), str(tag), gitea};
    Fetch_Command command = {from_get, {}};
    *found = host_archive_url(a, &library, &command, &url, &why);
    return string_cstr(a, *found ? url : why);
}

TEST(host_archive_url_rules) {
    Arena a = arena_make();
    bool found = false;
    // Each host's archive of a tag.
    CHECK_STR(archive_url(&a, "https://github.com/WoozChucky/rig-json", "v0.1.0", false, true, &found),
              "https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz");
    CHECK(found);
    // GitLab's groups nest: the project is the last segment, which names
    // the file.
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/b/c", "v1", false, true, &found),
              "https://gitlab.com/a/b/c/-/archive/v1/c-v1.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/b", "v1", false, false, &found),
              "https://gitlab.com/a/b/-/archive/v1/b-v1.tar.gz");
    CHECK(found);
    // A tag's '/' stays in a path, and is '-' in GitLab's file name.
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/b/c", "release/1.0", false, true, &found),
              "https://gitlab.com/a/b/c/-/archive/release/1.0/c-release-1.0.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://github.com/o/r", "release/1.0", false, true, &found),
              "https://github.com/o/r/archive/refs/tags/release/1.0.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://codeberg.org/dnkl/tllist", "1.1.0", false, true, &found),
              "https://codeberg.org/dnkl/tllist/archive/1.1.0.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://gitea.com/gitea/act_runner", "v0.2.11", false, false, &found),
              "https://gitea.com/gitea/act_runner/archive/v0.2.11.tar.gz");
    CHECK(found);
    // A Gitea or Forgejo server of the user's, port and all.
    CHECK_STR(archive_url(&a, "https://git.example.org:3000/me/x", "v1", true, true, &found),
              "https://git.example.org:3000/me/x/archive/v1.tar.gz");
    CHECK(found);
    // The repository's URL is taken in its lock's form: the host in lower
    // case, no ".git" or '/' after it, no :443.
    CHECK_STR(archive_url(&a, "https://GitHub.com:443/o/r.git/", "v1", false, false, &found),
              "https://github.com/o/r/archive/refs/tags/v1.tar.gz");
    CHECK(found);
    // A byte of the tag outside a path's characters is escaped.
    CHECK_STR(archive_url(&a, "https://github.com/o/r", "v1#2", false, true, &found),
              "https://github.com/o/r/archive/refs/tags/v1%232.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://codeberg.org/o/r", "v1%\xC3\xA9+@", false, true, &found),
              "https://codeberg.org/o/r/archive/v1%25%C3%A9+@.tar.gz");
    CHECK(found);
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/b", "x#y/z", false, true, &found),
              "https://gitlab.com/a/b/-/archive/x%23y/z/b-x%23y-z.tar.gz");
    CHECK(found);

    // An unknown host, in rig get's words and in a lock line's.
    const char *hosts = "(github.com, gitlab.com, codeberg.org, gitea.com)";
    CHECK_STR(archive_url(&a, "https://git.example.org/me/rig-x", "v1", false, true, &found),
              string_cstr(&a, string_printf(&a,
                                            "'git.example.org' isn't a host rig knows %s; for a Gitea or Forgejo "
                                            "server, write rig get --gitea https://git.example.org/me/rig-x@v1",
                                            hosts)));
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://git.example.org/me/rig-x", "v1", false, false, &found),
              string_cstr(&a, string_printf(&a,
                                            "'git.example.org' isn't a host rig knows %s; a Gitea or Forgejo "
                                            "server's line in rig.lock has gitea after its URL, as rig get --gitea "
                                            "writes it",
                                            hosts)));
    CHECK(!found);
    // rig get's suggested command keeps the name its `as NAME` gave.
    Library_Source unknown = {str("https://git.example.org/me/rig-x"), str("v1"), false};
    Fetch_Command get_as = {true, str("foo")};
    String suggested = {}, why = {};
    CHECK(!host_archive_url(&a, &unknown, &get_as, &suggested, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                                 "'git.example.org' isn't a host rig knows %s; for a Gitea or "
                                                 "Forgejo server, write rig get --gitea "
                                                 "https://git.example.org/me/rig-x@v1 as foo",
                                                 hosts)));
    // But not a name rig get would then refuse: one that isn't a module's,
    // or Preload.
    const char *refused_names[] = {"a b", "x-y", "program", "Preload"};
    for (const char *name : refused_names) {
        get_as = {true, str(name)};
        CHECK(!host_archive_url(&a, &unknown, &get_as, &suggested, &why));
        CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                                     "'git.example.org' isn't a host rig knows %s; for a Gitea or "
                                                     "Forgejo server, write rig get --gitea "
                                                     "https://git.example.org/me/rig-x@v1",
                                                     hosts)));
    }
    // www.github.com is another host.
    CHECK_STR(archive_url(&a, "https://www.github.com/o/r", "v1", false, false, &found),
              string_cstr(&a, string_printf(&a,
                                            "'www.github.com' isn't a host rig knows %s; a Gitea or Forgejo "
                                            "server's line in rig.lock has gitea after its URL, as rig get --gitea "
                                            "writes it",
                                            hosts)));
    CHECK(!found);
    // The repository's shape.
    CHECK_STR(archive_url(&a, "https://github.com/me", "v1", false, true, &found),
              "'https://github.com/me' isn't a repository on github.com; write https://github.com/OWNER/REPO");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://github.com/a/b/c", "v1", false, false, &found),
              "'https://github.com/a/b/c' isn't a repository on github.com; write https://github.com/OWNER/REPO");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://github.com/a//b", "v1", false, false, &found),
              "'https://github.com/a//b' isn't a repository on github.com; write https://github.com/OWNER/REPO");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://gitlab.com/a", "v1", false, true, &found),
              "'https://gitlab.com/a' isn't a repository on gitlab.com; write https://gitlab.com/GROUP/PROJECT");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/-/b", "v1", false, true, &found),
              "'https://gitlab.com/a/-/b' isn't a repository on gitlab.com; write https://gitlab.com/GROUP/PROJECT");
    CHECK(!found);
    // A "." or ".." segment, which a server would take out, so that one
    // repository would have two URLs in a lock.
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/../b/c", "v1", false, true, &found),
              "'https://gitlab.com/a/../b/c' isn't a repository on gitlab.com; write "
              "https://gitlab.com/GROUP/PROJECT");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://github.com/../r", "v1", false, false, &found),
              "'https://github.com/../r' isn't a repository on github.com; write https://github.com/OWNER/REPO");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://gitlab.com/a/./b", "v1", false, true, &found),
              "'https://gitlab.com/a/./b' isn't a repository on gitlab.com; write https://gitlab.com/GROUP/PROJECT");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://codeberg.org/a/b/c", "v1", false, true, &found),
              "'https://codeberg.org/a/b/c' isn't a repository on codeberg.org; write "
              "https://codeberg.org/OWNER/REPO");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://git.example.org:3000/x", "v1", true, true, &found),
              "'https://git.example.org:3000/x' isn't a repository on git.example.org:3000; write "
              "https://git.example.org:3000/OWNER/REPO");
    CHECK(!found);
    // The gitea marker on a host rig knows, in both words.
    CHECK_STR(archive_url(&a, "https://codeberg.org/o/r", "v1", true, true, &found),
              "'codeberg.org' is a host rig knows; leave out --gitea");
    CHECK(!found);
    CHECK_STR(archive_url(&a, "https://codeberg.org/o/r", "v1", true, false, &found),
              "'codeberg.org' is a host rig knows, so its line in rig.lock takes no gitea");
    CHECK(!found);
    // A URL that isn't one rig fetches from is url_parse's reason.
    CHECK_STR(archive_url(&a, "https://me@github.com/o/r", "v1", false, true, &found),
              "'https://me@github.com/o/r' holds a user name; rig fetches only public repositories");
    CHECK(!found);
    arena_free(&a);
}

TEST(repo_url_normal_rules) {
    Arena a = arena_make();
    String normal = {}, why = {};
    // The host in lower case, no :443, no '/' or ".git" after it.
    CHECK(repo_url_normal(&a, str("https://GitHub.com/o/r.git/"), &normal, &why));
    CHECK_STR(normal, "https://github.com/o/r");
    CHECK(repo_url_normal(&a, str("https://h:443/o/r//"), &normal, &why));
    CHECK_STR(normal, "https://h/o/r");
    // Until none is left, so the form is its own form.
    CHECK(repo_url_normal(&a, str("https://github.com/o/r/.git"), &normal, &why));
    CHECK_STR(normal, "https://github.com/o/r");
    CHECK(repo_url_normal(&a, str("https://h/o/r.git.git/"), &normal, &why));
    CHECK_STR(normal, "https://h/o/r");
    CHECK(repo_url_normal(&a, str("https://h:3000/o/R"), &normal, &why));
    CHECK_STR(normal, "https://h:3000/o/R");
    // A repository's URL has no query or fragment, nor a user.
    CHECK(!repo_url_normal(&a, str("https://h/o/r?x=1"), &normal, &why));
    CHECK_STR(why, "'https://h/o/r?x=1' has a query or a fragment; a repository's URL has neither");
    CHECK(!repo_url_normal(&a, str("https://h/o/r#readme"), &normal, &why));
    CHECK_STR(why, "'https://h/o/r#readme' has a query or a fragment; a repository's URL has neither");
    CHECK(!repo_url_normal(&a, str("https://me@h/o/r"), &normal, &why));
    CHECK_STR(why, "'https://me@h/o/r' holds a user name; rig fetches only public repositories");
    // A control byte is shown escaped, as url_parse shows one, so the
    // message stays one line and can't move the terminal's cursor.
    CHECK(!repo_url_normal(&a, str("https://h/o/r?\x1b]0;t\x07"), &normal, &why));
    CHECK_STR(why, "'https://h/o/r?%1B]0;t%07' has a query or a fragment; a repository's URL has neither");
    Library_Source fragment = {str("https://github.com/o/r#\x1b[2J"), str("v1"), false};
    Fetch_Command get = {true, {}}, fetch = {false, {}};
    CHECK(!host_archive_url(&a, &fragment, &get, &normal, &why));
    CHECK_STR(why, "'https://github.com/o/r#%1B[2J' has a query or a fragment; a repository's URL has neither");
    Library_Source owner = {str("https://github.com/\x1b[2J"), str("v1"), false};
    CHECK(!host_archive_url(&a, &owner, &fetch, &normal, &why));
    CHECK_STR(why, "'https://github.com/%1B[2J' isn't a repository on github.com; write https://github.com/OWNER/REPO");
    arena_free(&a);
}

// fetch_files' failure for the https:// URL `url` at `tag`, its archive
// asked of test_net.cpp's fake transport, which gives `answers`: *why, as
// a C string, in rig get's words when `from_get`, else rig fetch's. A
// fetch that doesn't fail, or that names a source, fails the test.
static const char *fetch_failed(Arena *a, const char *url, const char *tag, bool from_get, const Fake_Answer *answers,
                                s64 count) {
    fake_answers = answers;
    fake_answer_count = count;
    fake_asked = {};
    Array<Archive_File> files = {};
    String source = {}, why = {};
    Library_Source library = {str(url), str(tag), false};
    Fetch_Command command = {from_get, {}};
    CHECK(!fetch_files(a, str("/p"), &library, &command, &files, &source, &why, fake_get_once));
    CHECK_EQ(source.count, 0);
    array_free(&files);
    return string_cstr(a, why);
}

TEST(fetch_files_failures) {
    net_permit();
    Arena a = arena_make();
    static const Fake_Answer answers[] = {
        {"https://github.com/o/rig-x/archive/refs/tags/v9.tar.gz", 302,
         "https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9", nullptr, nullptr, "", NET_ANSWER},
        {"https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9", 404, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://codeberg.org/o/gone/archive/v1.tar.gz", 301, "https://codeberg.org/o/moved/archive/v1.tar.gz",
         nullptr, nullptr, "", NET_ANSWER},
        {"https://codeberg.org/o/moved/archive/v1.tar.gz", 410, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://gitlab.com/a/b/-/archive/v1/b-v1.tar.gz", 503, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://gitea.com/o/r/archive/v1.tar.gz", 403, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://github.com/o/r/archive/refs/tags/v1.tar.gz", 0, nullptr, nullptr, nullptr,
         "github.com refused the connection", NET_NO_CONNECTION},
    };
    s64 count = sizeof answers / sizeof answers[0];
    // A 404 is said as the tag, with the URL that answered after the
    // redirect, not the archive's; rig get says it alone, rig fetch after
    // the name and tag.
    CHECK_STR(fetch_failed(&a, "https://github.com/o/rig-x", "v9", true, answers, count),
              "https://github.com/o/rig-x has no tag 'v9', or isn't a public repository (HTTP 404 from "
              "https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9)");
    CHECK_STR(fake_asked, "https://github.com/o/rig-x/archive/refs/tags/v9.tar.gz\n"
                          "https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9\n");
    CHECK_STR(fetch_failed(&a, "https://github.com/o/rig-x", "v9", false, answers, count),
              ": https://github.com/o/rig-x has no tag 'v9', or isn't a public repository (HTTP 404 from "
              "https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9)");
    // So is a 410, a repository that's gone.
    CHECK_STR(fetch_failed(&a, "https://codeberg.org/o/gone", "v1", true, answers, count),
              "https://codeberg.org/o/gone has no tag 'v1', or isn't a public repository (HTTP 410 from "
              "https://codeberg.org/o/moved/archive/v1.tar.gz)");
    CHECK_STR(fetch_failed(&a, "https://codeberg.org/o/gone", "v1", false, answers, count),
              ": https://codeberg.org/o/gone has no tag 'v1', or isn't a public repository (HTTP 410 from "
              "https://codeberg.org/o/moved/archive/v1.tar.gz)");
    // Any other status, and the transport's failure, is the archive's URL
    // and https_get's reason.
    CHECK_STR(fetch_failed(&a, "https://gitlab.com/a/b", "v1", true, answers, count),
              "cannot fetch https://gitlab.com/a/b/-/archive/v1/b-v1.tar.gz: HTTP 503 (service unavailable); the "
              "host failed, so try again later");
    CHECK_STR(fetch_failed(&a, "https://gitlab.com/a/b", "v1", false, answers, count),
              ": cannot fetch https://gitlab.com/a/b/-/archive/v1/b-v1.tar.gz: HTTP 503 (service unavailable); the "
              "host failed, so try again later");
    CHECK_STR(fetch_failed(&a, "https://gitea.com/o/r", "v1", false, answers, count),
              ": cannot fetch https://gitea.com/o/r/archive/v1.tar.gz: HTTP 403 (forbidden); the host may be "
              "limiting how often it's asked, so try again later");
    CHECK_STR(fetch_failed(&a, "https://github.com/o/r", "v1", true, answers, count),
              "cannot fetch https://github.com/o/r/archive/refs/tags/v1.tar.gz: github.com refused the connection");

    // GitLab answers a project that isn't there, or isn't public, with a
    // redirect to its sign-in page, not a 404: said as a 404 is, whatever
    // the page answers (a 403 to rig's User-Agent, a 200 to a browser's),
    // never as the host limiting how often it's asked.
    static const Fake_Answer sign_in[] = {
        {"https://gitlab.com/no-such/nope/-/archive/v1/nope-v1.tar.gz", 302, "https://gitlab.com/users/sign_in",
         nullptr, nullptr, "", NET_ANSWER},
        {"https://gitlab.com/users/sign_in", 403, nullptr, nullptr, nullptr, "", NET_ANSWER},
    };
    CHECK_STR(fetch_failed(&a, "https://gitlab.com/no-such/nope", "v1", true, sign_in, 2),
              "https://gitlab.com/no-such/nope has no tag 'v1', or isn't a public repository (redirected to "
              "https://gitlab.com/users/sign_in)");
    CHECK_STR(fetch_failed(&a, "https://gitlab.com/no-such/nope", "v1", false, sign_in, 2),
              ": https://gitlab.com/no-such/nope has no tag 'v1', or isn't a public repository (redirected to "
              "https://gitlab.com/users/sign_in)");
    static const Fake_Answer sign_in_page[] = {
        {"https://gitlab.com/g/private/-/archive/v1/private-v1.tar.gz", 302, "/users/sign_in", nullptr, nullptr, "",
         NET_ANSWER},
        {"https://gitlab.com/users/sign_in", 200, nullptr, nullptr, nullptr, "<!DOCTYPE html>", NET_ANSWER},
    };
    CHECK_STR(fetch_failed(&a, "https://gitlab.com/g/private", "v1", true, sign_in_page, 2),
              "https://gitlab.com/g/private has no tag 'v1', or isn't a public repository (redirected to "
              "https://gitlab.com/users/sign_in)");
    arena_free(&a);
}

// The .tar.gz of `count` entries (tests/archive_writer.cpp), with no
// global header, as the fake transport serves it (fake_archive).
static String served_archive(Arena *a, const Tar_Entry *entries, s64 count) {
    Array<Tar_Entry> list = {};
    for (s64 i = 0; i < count; i++) array_add(&list, entries[i]);
    String archive = tar_gz(a, list, String{});
    array_free(&list);
    return archive;
}

TEST(fetch_files_archives) {
    net_permit();
    Arena a = arena_make();
    static const Fake_Answer answers[] = {
        {"https://git.example.org/me/rig-x/archive/v1.tar.gz", 200, nullptr, nullptr, nullptr, nullptr, NET_ANSWER},
        {"https://github.com/o/rig-l/archive/refs/tags/v1.tar.gz", 200, nullptr, nullptr, nullptr, nullptr,
         NET_ANSWER},
        {"https://codeberg.org/o/r/archive/v2.tar.gz", 200, nullptr, nullptr, nullptr, "not an archive", NET_ANSWER},
    };
    fake_answers = answers;
    fake_answer_count = sizeof answers / sizeof answers[0];
    Array<Archive_File> files = {};
    String source = {}, why = {};

    // A 200's body is the archive, of at most ARCHIVE_MAX_BYTES, as much as
    // archive_files unpacks; its files are archive_files', and its source
    // is the archive's URL. A host rig doesn't know, marked gitea, is asked
    // for its Gitea archive.
    Tar_Entry module[] = {entry("rig-x-v1/", '5'), entry("rig-x-v1/module.rig", '0', "x :: 1;\n")};
    fake_archive = served_archive(&a, module, 2);
    fake_asked = {};
    Library_Source marked = {str("https://git.example.org/me/rig-x"), str("v1"), true};
    Fetch_Command get = {true, {}}, fetch = {false, {}};
    CHECK(fetch_files(&a, str("/p"), &marked, &get, &files, &source, &why, fake_get_once));
    CHECK_STR(fake_asked, "https://git.example.org/me/rig-x/archive/v1.tar.gz\n");
    CHECK_EQ(fake_limit, ARCHIVE_MAX_BYTES);
    CHECK_STR(source, "https://git.example.org/me/rig-x/archive/v1.tar.gz");
    CHECK_EQ(files.count, 1);
    if (files.count == 1) {
        CHECK_STR(files[0].path, "module.rig");
        CHECK_STR(files[0].data, "x :: 1;\n");
    }
    array_free(&files);

    // An archive rig refuses is named by its URL, archive_files' reason
    // after it, in rig get's words and rig fetch's alike.
    Tar_Entry link[] = {entry("rig-l-1/", '5'), entry("rig-l-1/l.rig", '2', "", "x.rig")};
    fake_archive = served_archive(&a, link, 2);
    Library_Source linked = {str("https://github.com/o/rig-l"), str("v1"), false};
    for (int from_get = 0; from_get < 2; from_get++) {
        source = {};
        CHECK(!fetch_files(&a, str("/p"), &linked, from_get ? &get : &fetch, &files, &source, &why, fake_get_once));
        CHECK_STR(source, "https://github.com/o/rig-l/archive/refs/tags/v1.tar.gz");
        CHECK_STR(why, "'rig-l-1/l.rig' is a symbolic link; rig unpacks only files and directories");
        array_free(&files);
    }
    // A body that isn't gzip at all.
    source = {};
    Library_Source plain = {str("https://codeberg.org/o/r"), str("v2"), false};
    CHECK(!fetch_files(&a, str("/p"), &plain, &fetch, &files, &source, &why, fake_get_once));
    CHECK_STR(source, "https://codeberg.org/o/r/archive/v2.tar.gz");
    CHECK_STR(why, "it isn't gzip-compressed");
    CHECK_EQ(fake_limit, ARCHIVE_MAX_BYTES);
    array_free(&files);
    fake_archive = {};
    arena_free(&a);
}

static void get_no_usage() {}

// command_get_in in the project `project`, for the words `first` and
// `second` (none when null), its archives from the fake transport: what it
// says it did, or "status N: ERROR" when it fails, ERROR what rig get says
// after `rig: error: `.
static const char *get_said(Arena *a, String project, const char *first, const char *second) {
    String words[] = {str(first), second ? str(second) : String{}};
    String said = {}, error = {};
    int status = command_get_in(a, {words, second ? 2 : 1, 2}, get_no_usage, project, fake_get_once, &said, &error);
    return string_cstr(a, status ? string_printf(a, "status %d: " STR_FMT, status, STR_ARG(error)) : said);
}

// The text of the file at `path`, as a C string for CHECK_STR.
static const char *file_text(Arena *a, String path) {
    String text = {};
    CHECK(os_read_file(a, path, &text));
    return string_cstr(a, text);
}

TEST(command_get_https) {
    // rig get of an https:// URL, its archive from the fake transport: the
    // line it writes, its URL in its lock form and its gitea marker, and
    // what it says. A project of the test's own, under .build/tests, and a
    // cache of its own beside it (RIG_CACHE), never the user's.
    net_permit();
    Arena a = arena_make();
    String root = string_printf(&a, ".build%ctests%ccommand_get_https", SEPARATOR, SEPARATOR);
    CHECK(os_remove_tree(root));
    String project = path_join(&a, root, str("p"));
    CHECK(os_make_directories(project));
    String lock = path_join(&a, project, str("rig.lock"));
    Saved_Variable rig_cache = variable_save(&a, "RIG_CACHE");
    variable_set(&a, "RIG_CACHE", string_cstr(&a, path_join(&a, os_current_directory(&a), path_join(&a, root,
                                                                                                    str("cache")))));
    static const Fake_Answer answers[] = {
        {"https://git.example.org/me/rig-x/archive/v1.tar.gz", 200, nullptr, nullptr, nullptr, nullptr, NET_ANSWER},
        {"https://git.example.org/me/rig-x/archive/v2.tar.gz", 200, nullptr, nullptr, nullptr, nullptr, NET_ANSWER},
        {"https://codeberg.org/me/rig-x/archive/v1.tar.gz", 200, nullptr, nullptr, nullptr, nullptr, NET_ANSWER},
    };
    fake_answers = answers;
    fake_answer_count = sizeof answers / sizeof answers[0];
    Tar_Entry module[] = {entry("rig-x-v1/", '5'), entry("rig-x-v1/module.rig", '0', "x :: 1;\n")};
    fake_archive = served_archive(&a, module, 2);
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{str("module.rig"), str("x :: 1;\n")});
    String checksum = tree_hash(&a, files);
    array_free(&files);

    // --gitea, in a new lock: the line has the URL's lock form, however it
    // was typed, and the marker.
    CHECK(os_write_file(lock, str("")));
    fake_asked = {};
    CHECK_STR(get_said(&a, project, "--gitea", "https://Git.Example.org/me/rig-x.git/@v1"), "added x v1");
    CHECK_STR(fake_asked, "https://git.example.org/me/rig-x/archive/v1.tar.gz\n");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a,
                                            "# rig.lock: written by rig get; commit it\n"
                                            "rig.lock 1\n"
                                            "x  https://git.example.org/me/rig-x  gitea  v1  " STR_FMT "\n",
                                            STR_ARG(checksum))));
    // Without --gitea, the lock's line keeps its marker: the line it is.
    CHECK_STR(get_said(&a, project, "https://git.example.org/me/rig-x@v1", nullptr), "x v1 is in rig.lock already");

    // --gitea on the line without the marker, at its tag, adds it.
    String unmarked = string_printf(&a, "rig.lock 1\nx https://git.example.org/me/rig-x v1 " STR_FMT "\n",
                                    STR_ARG(checksum));
    CHECK(os_write_file(lock, unmarked));
    CHECK_STR(get_said(&a, project, "--gitea", "https://git.example.org/me/rig-x@v1"), "x v1 is marked gitea now");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a, "rig.lock 1\nx  https://git.example.org/me/rig-x  gitea  v1  " STR_FMT
                                                "\n",
                                            STR_ARG(checksum))));

    // A host rig knows, its line marked by hand: the marker is dropped.
    String marked = string_printf(&a, "rig.lock 1\nx https://codeberg.org/me/rig-x gitea v1 " STR_FMT "\n",
                                  STR_ARG(checksum));
    CHECK(os_write_file(lock, marked));
    CHECK_STR(get_said(&a, project, "https://codeberg.org/me/rig-x@v1", nullptr), "x v1 is no longer marked gitea");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a, "rig.lock 1\nx  https://codeberg.org/me/rig-x  v1  " STR_FMT "\n",
                                            STR_ARG(checksum))));

    // A line via another library, asked for at its tag with the marker
    // changed, is a direct one too, written without its via.
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\nx https://git.example.org/me/rig-x v1 " STR_FMT
                                                " via y\n",
                                            STR_ARG(checksum))));
    CHECK_STR(get_said(&a, project, "--gitea", "https://git.example.org/me/rig-x@v1"),
              "x v1 is marked gitea now; it's a direct dependency now");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a, "rig.lock 1\nx  https://git.example.org/me/rig-x  gitea  v1  " STR_FMT
                                                "\n",
                                            STR_ARG(checksum))));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\nx https://codeberg.org/me/rig-x gitea v1 " STR_FMT
                                                " via y\n",
                                            STR_ARG(checksum))));
    CHECK_STR(get_said(&a, project, "https://codeberg.org/me/rig-x@v1", nullptr),
              "x v1 is no longer marked gitea; it's a direct dependency now");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a, "rig.lock 1\nx  https://codeberg.org/me/rig-x  v1  " STR_FMT "\n",
                                            STR_ARG(checksum))));

    // A line spelling the repository another way is the same library: at
    // its tag, the line it is; at another, its URL as the lock spells it.
    String spelled = string_printf(&a, "rig.lock 1\nx https://Git.Example.org/me/rig-x.git gitea v1 " STR_FMT "\n",
                                   STR_ARG(checksum));
    CHECK(os_write_file(lock, spelled));
    CHECK_STR(get_said(&a, project, "https://git.example.org/me/rig-x@v1", nullptr), "x v1 is in rig.lock already");
    CHECK_STR(file_text(&a, lock), string_cstr(&a, spelled));
    CHECK_STR(get_said(&a, project, "https://git.example.org/me/rig-x@v2", nullptr), "updated x v2 (was v1)");
    CHECK_STR(file_text(&a, lock),
              string_cstr(&a, string_printf(&a, "rig.lock 1\nx  https://Git.Example.org/me/rig-x.git  gitea  v2  " STR_FMT
                                                "\n",
                                            STR_ARG(checksum))));

    // Another repository serving the files a line of the lock has is
    // refused, the lock left as it was: one tree, which two names would
    // load twice.
    String other = string_printf(&a, "rig.lock 1\ny https://codeberg.org/me/rig-y v1 " STR_FMT "\n",
                                 STR_ARG(checksum));
    CHECK(os_write_file(lock, other));
    CHECK_STR(get_said(&a, project, "--gitea", "https://git.example.org/me/rig-x@v1"),
              "status 1: 'x' (v1) has the files of 'y', which rig.lock has already, its checksum the same; a library "
              "has one name in a project");
    CHECK_STR(file_text(&a, lock), string_cstr(&a, other));

    fake_archive = {};
    variable_restore(&a, rig_cache);
    arena_free(&a);
}

TEST(command_get_https_with_a_relative_dependency) {
    // rig get of an https:// library whose own lock has a relative file://
    // line: beside a library on a host is nowhere anyone can reach, so it's
    // refused, after the lock's place, the archive's URL, and its line;
    // nothing is written, neither the lock nor the cache.
    net_permit();
    Arena a = arena_make();
    String root = string_printf(&a, ".build%ctests%ccommand_get_https_relative", SEPARATOR, SEPARATOR);
    CHECK(os_remove_tree(root));
    String project = path_join(&a, root, str("p"));
    CHECK(os_make_directories(project));
    String lock = path_join(&a, project, str("rig.lock"));
    String cache = path_join(&a, os_current_directory(&a), path_join(&a, root, str("cache")));
    Saved_Variable rig_cache = variable_save(&a, "RIG_CACHE");
    variable_set(&a, "RIG_CACHE", string_cstr(&a, cache));
    static const Fake_Answer answers[] = {
        {"https://codeberg.org/me/rig-x/archive/v1.tar.gz", 200, nullptr, nullptr, nullptr, nullptr, NET_ANSWER},
    };
    fake_answers = answers;
    fake_answer_count = sizeof answers / sizeof answers[0];
    const char *library_lock = "rig.lock 1\nmodule x\nutf8  file://../utf8  v1.2.0  " LOCK_SUM_1 "\n";
    Tar_Entry module[] = {entry("rig-x-v1/", '5'), entry("rig-x-v1/module.rig", '0', "x :: 1;\n"),
                          entry("rig-x-v1/rig.lock", '0', library_lock)};
    fake_archive = served_archive(&a, module, 3);

    CHECK(os_write_file(lock, str("rig.lock 1\n")));
    CHECK_STR(get_said(&a, project, "https://codeberg.org/me/rig-x@v1", nullptr),
              "status 1: https://codeberg.org/me/rig-x/archive/v1.tar.gz's rig.lock:3: 'file://../utf8' is a "
              "relative file:// URL, which only a library from a file:// directory can use");
    CHECK_STR(file_text(&a, lock), "rig.lock 1\n");
    CHECK(os_file_kind(cache) == FILE_KIND_NONE);

    fake_archive = {};
    variable_restore(&a, rig_cache);
    arena_free(&a);
}

// A lock line of the library `name` at `url`, tag `tag`, marked when
// `gitea`, for get_marks_gitea and get_lock_line.
static Lock_Dependency get_old_line(const char *name, const char *url, const char *tag, bool gitea) {
    return {str(name), str(url), str(tag), str(LOCK_SUM_1), {}, 0, gitea};
}

// get_marks_gitea's answer for `url` in `project`, --gitea given when
// `gitea`.
static bool marks_gitea(Arena *a, const Project *project, const char *url, bool gitea) {
    Library_Source library = {str(url), str("v1"), gitea};
    return get_marks_gitea(a, project, &library);
}

TEST(get_marks_gitea) {
    Arena a = arena_make();
    Lock_Dependency lines[] = {
        get_old_line("x", "https://git.example.org/me/rig-x", "v1", true),
        get_old_line("y", "https://git.example.org/me/rig-y", "v1", false),
        get_old_line("z", "https://codeberg.org/o/rig-z", "v1", true),
    };
    Project project = {str("/p"), str("/p/rig.lock"), {}, {lines, 3, 3}, {}, {}, nullptr};
    // --gitea marks it.
    CHECK(marks_gitea(&a, &project, "https://git.example.org/me/rig-new", true));
    CHECK(marks_gitea(&a, &project, "https://git.example.org/me/rig-y", true));
    // A line rig get --gitea wrote keeps its marker without it, however its
    // URL is spelled.
    CHECK(marks_gitea(&a, &project, "https://git.example.org/me/rig-x", false));
    CHECK(marks_gitea(&a, &project, "https://Git.Example.org/me/rig-x.git/", false));
    // An unmarked line, another repository, and a known host's marked line
    // (a hand edit) give none.
    CHECK(!marks_gitea(&a, &project, "https://git.example.org/me/rig-y", false));
    CHECK(!marks_gitea(&a, &project, "https://git.example.org/me/rig-new", false));
    CHECK(!marks_gitea(&a, &project, "https://codeberg.org/o/rig-z", false));
    arena_free(&a);
}

TEST(get_lock_line) {
    Lock_Dependency line = {};
    // The library at its tag and the next, marked and not.
    String url = str("https://git.example.org/me/rig-x");
    Library_Source marked_v1 = {url, str("v1"), true}, unmarked_v1 = {url, str("v1"), false};
    Library_Source marked_v2 = {url, str("v2"), true};
    // No line of the name: a new one, with the marker asked for.
    CHECK_EQ(get_lock_line(nullptr, str("x"), &marked_v1, str(LOCK_SUM_2), &line), GET_ADDED);
    CHECK_STR(line.name, "x");
    CHECK_STR(line.url, "https://git.example.org/me/rig-x");
    CHECK_STR(line.tag, "v1");
    CHECK_STR(line.checksum, LOCK_SUM_2);
    CHECK(line.gitea);
    CHECK_EQ(line.via.count, 0);
    // The same tag and marker: the line it is.
    Lock_Dependency marked = get_old_line("x", "https://git.example.org/me/rig-x", "v1", true);
    Lock_Dependency unmarked = get_old_line("x", "https://git.example.org/me/rig-x", "v1", false);
    CHECK_EQ(get_lock_line(&marked, str("x"), &marked_v1, str(LOCK_SUM_1), &line), GET_ALREADY);
    CHECK_EQ(get_lock_line(&unmarked, str("x"), &unmarked_v1, str(LOCK_SUM_1), &line), GET_ALREADY);
    // Another tag, the marker kept.
    CHECK_EQ(get_lock_line(&marked, str("x"), &marked_v2, str(LOCK_SUM_2), &line), GET_UPDATED);
    CHECK_STR(line.tag, "v2");
    CHECK(line.gitea);
    // The same tag with another marker is a change of its own: --gitea adds
    // it, and a known host's hand-written one is dropped.
    CHECK_EQ(get_lock_line(&unmarked, str("x"), &marked_v1, str(LOCK_SUM_1), &line), GET_MARKED);
    CHECK(line.gitea);
    CHECK_EQ(get_lock_line(&marked, str("x"), &unmarked_v1, str(LOCK_SUM_1), &line), GET_UNMARKED);
    CHECK(!line.gitea);
    // A line with a via, asked for at its tag, is a direct dependency now.
    String via_names[] = {str("a")};
    Lock_Dependency needed = marked;
    needed.via = {via_names, 1, 1};
    CHECK_EQ(get_lock_line(&needed, str("x"), &marked_v1, str(LOCK_SUM_1), &line), GET_DIRECT);
    CHECK_EQ(line.via.count, 0);
    CHECK(line.gitea);
}

TEST(file_url_written) {
    Arena a = arena_make();
#ifdef _WIN32
    // '\' is a separator, written '/'; a space is %20; a letter outside
    // ASCII is its UTF-8 bytes, as they are.
    CHECK_STR(file_url_written(&a, str("file://C:\\Users\\Jo\xC3\xA3o Silva\\m")),
              "file://C:/Users/Jo\xC3\xA3o%20Silva/m");
#else
    CHECK_STR(file_url_written(&a, str("file:///home/Jo\xC3\xA3o Silva/m")), "file:///home/Jo\xC3\xA3o%20Silva/m");
    // On Linux '\' is a name's byte like any other.
    CHECK_STR(file_url_written(&a, str("file://a\\b")), "file://a\\b");
#endif
    // A '%' is %25, so the URL reads back as the directory it names, and a
    // control byte is %XX, so the line stays one line of words.
    CHECK_STR(file_url_written(&a, str("file://a%20b")), "file://a%2520b");
    CHECK_STR(file_url_written(&a, str("file://a\tb\x7f")), "file://a%09b%7F");
    CHECK_STR(file_url_written(&a, str("file://archives/rig-json")), "file://archives/rig-json");
    // Each written URL names the directory it was written from.
    String archive = {}, why = {};
    CHECK(file_url_archive(&a, str(HOST_IS_WINDOWS ? "C:\\p" : "/p"), file_url_written(&a, str("file://a %b")),
                           str("v1"), &archive, &why));
    CHECK_STR(archive, HOST_IS_WINDOWS ? "C:\\p\\a %b\\v1.tar.gz" : "/p/a %b/v1.tar.gz");
    arena_free(&a);
}

// library_name's answer for the library at `url`, whose archive `source`
// holds the files `files` (a module.rig, and the rig.lock `lock` when it
// isn't null): the name, or why there's none, as a C string for CHECK_STR,
// and whether there's one.
static const char *named(Arena *a, const char *url, const char *source, const char *lock, bool *found) {
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{str("module.rig"), str("x :: 1;\n")});
    if (lock) array_add(&files, Archive_File{str("rig.lock"), str(lock)});
    String name = {}, why = {};
    *found = library_name(a, str(url), str(source), files, &name, &why);
    array_free(&files);
    return string_cstr(a, *found ? name : why);
}

TEST(library_name_rules) {
    Arena a = arena_make();
    bool found = false;
    // The library's own lock names it, whatever its URL.
    CHECK_STR(named(&a, "file://x/greetings", "A", "rig.lock 1\nmodule greet\n", &found), "greet");
    CHECK(found);
    // Else its URL's last segment, without rig-, a '/' after it ignored.
    CHECK_STR(named(&a, "file://x/rig-shout", "A", nullptr, &found), "shout");
    CHECK(found);
    CHECK_STR(named(&a, "file://x/greetings/", "A", nullptr, &found), "greetings");
    CHECK(found);
    CHECK_STR(named(&a, "https://github.com/WoozChucky/rig-json", "A", nullptr, &found), "json");
    CHECK(found);
    // A lock with no module line names nothing.
    CHECK_STR(named(&a, "file://x/rig-shout", "A", "# none\nrig.lock 1\n", &found), "shout");
    CHECK(found);
    // A segment that is rig- alone keeps it, and isn't a module's name.
    CHECK_STR(named(&a, "file://x/rig-", "A", nullptr, &found),
              "'rig-', from file://x/rig-, isn't a module's name; choose one with as NAME");
    CHECK(!found);
    CHECK_STR(named(&a, "file://x/rig-my-lib", "A", nullptr, &found),
              "'my-lib', from file://x/rig-my-lib, isn't a module's name; choose one with as NAME");
    CHECK(!found);
    // A library's lock that isn't right is said as the archive's.
    CHECK_STR(named(&a, "file://x/greetings", "ARCHIVE", "rig.lock 2\n", &found),
              "ARCHIVE's rig.lock:1: rig.lock format 2 isn't one this rig reads; it reads 1");
    CHECK(!found);
    arena_free(&a);
}

// library_lock_url's answer for the line URL `line` in the lock of the
// library at `library`: the project's URL, or why there's none, as a C
// string for CHECK_STR, and whether there's one.
static const char *lock_url(Arena *a, const char *library, const char *line, bool *found) {
    String url = {}, why = {};
    *found = library_lock_url(a, str(library), str(line), &url, &why);
    return string_cstr(a, *found ? url : why);
}

TEST(library_lock_url_rules) {
    Arena a = arena_make();
    bool found = false;
    // A relative file:// URL is beside the library: its directory joined to
    // the library's, "." and ".." folded.
#ifdef _WIN32
    CHECK_STR(lock_url(&a, "file://C:/m/json", "file://../utf8", &found), "file://C:/m/utf8");
    CHECK(found);
    // A drive written after file:///, and '\', which separates on Windows.
    CHECK_STR(lock_url(&a, "file:///C:/m/json", "file://../utf8", &found), "file://C:/m/utf8");
    CHECK(found);
    CHECK_STR(lock_url(&a, "file://C:\\m\\json", "file://..\\utf8", &found), "file://C:/m/utf8");
    CHECK(found);
    // ".." can't take a drive's root away.
    CHECK_STR(lock_url(&a, "file://C:/m", "file://../../x", &found),
              "'file://../../x' reaches above file://C:/m's root");
    CHECK(!found);
    // Another drive is absolute, and stays as it is.
    CHECK_STR(lock_url(&a, "file://C:/m/json", "file://D:/u", &found), "file://D:/u");
    CHECK(found);
    // Nothing left of a drive's path is its root, the whole disk.
    CHECK_STR(lock_url(&a, "file://C:/json", "file://..", &found),
              "'file://..' names file://C:/json's root, not a library's directory");
    CHECK(!found);
    // A drive with no separator after it is relative to a directory the
    // text doesn't say: joined after its "C:", which ".." can't pass, and
    // which alone names no library's directory.
    CHECK_STR(lock_url(&a, "file://C:m/json", "file://../utf8", &found), "file://C:m/utf8");
    CHECK(found);
    CHECK_STR(lock_url(&a, "file://C:m", "file://../../x", &found),
              "'file://../../x' reaches above the C: that file://C:m starts with");
    CHECK(!found);
    CHECK_STR(lock_url(&a, "file://C:json", "file://..", &found),
              "'file://..' names the C: that file://C:json starts with, not a library's directory");
    CHECK(!found);
#else
    CHECK_STR(lock_url(&a, "file:///srv/m/json", "file://../utf8", &found), "file:///srv/m/utf8");
    CHECK(found);
    // '\' separates nothing on Linux: "..\u" is one segment, a name.
    CHECK_STR(lock_url(&a, "file://m/json", "file://..\\u", &found), "file://m/json/..\\u");
    CHECK(found);
    // Nor is "C:" a drive: file://C:/m/json is relative, its ".." folded.
    CHECK_STR(lock_url(&a, "file://C:/m/json", "file://../utf8", &found), "file://C:/m/utf8");
    CHECK(found);
#endif
    // A project-relative library's: a ".." the base can't take away is
    // kept, as the project's lock means it.
    CHECK_STR(lock_url(&a, "file://../../a/json", "file://../utf8", &found), "file://../../a/utf8");
    CHECK(found);
    CHECK_STR(lock_url(&a, "file://json", "file://../../u", &found), "file://../u");
    CHECK(found);
    // Nothing left is the project's own directory.
    CHECK_STR(lock_url(&a, "file://a/json", "file://../..", &found), "file://.");
    CHECK(found);
    // A directory inside the library's, and "." and a '/' at the end.
    CHECK_STR(lock_url(&a, "file://m/json", "file://u", &found), "file://m/json/u");
    CHECK(found);
    CHECK_STR(lock_url(&a, "file://a/./json", "file://./../u/./v/", &found), "file://a/u/v");
    CHECK(found);
    // Escapes are decoded to join, then written again: a space %20, a '%'
    // %25.
    CHECK_STR(lock_url(&a, "file://m%20x/json", "file://../u%25/v", &found), "file://m%20x/u%25/v");
    CHECK(found);
    // An absolute file:// URL stays as it is, in any library's lock.
    CHECK_STR(lock_url(&a, "file://m/json", "file:///x/u", &found), "file:///x/u");
    CHECK(found);
    CHECK_STR(lock_url(&a, "https://github.com/o/json", "file:///x/u", &found), "file:///x/u");
    CHECK(found);
    // An https:// URL is taken in its lock form.
    CHECK_STR(lock_url(&a, "file://m/json", "https://GitHub.com/o/u.git", &found), "https://github.com/o/u");
    CHECK(found);
    CHECK_STR(lock_url(&a, "file://m/json", "https://h/o/r?x=1", &found),
              "'https://h/o/r?x=1' has a query or a fragment; a repository's URL has neither");
    CHECK(!found);
    // A relative one means nothing in an https:// library's lock.
    CHECK_STR(lock_url(&a, "https://github.com/o/json", "file://../utf8", &found),
              "'file://../utf8' is a relative file:// URL, which only a library from a file:// directory can use");
    CHECK(!found);
    // Past the root of an absolute library's directory.
    CHECK_STR(lock_url(&a, "file:///m/json", "file://../../../u", &found),
              "'file://../../../u' reaches above file:///m/json's root");
    CHECK(!found);
    // At the root, '/', which names no library's directory.
    CHECK_STR(lock_url(&a, "file:///json", "file://..", &found),
              "'file://..' names file:///json's root, not a library's directory");
    CHECK(!found);
    // A URL file_url_archive refuses is refused so.
    CHECK_STR(lock_url(&a, "file://m/json", "file://x%2", &found), "'file://x%2' has a bad escape");
    CHECK(!found);
    arena_free(&a);
}

// Checksums of lock_resolve's test libraries: "sha256-" and `x`, eight hex
// digits, eight times.
#define RESOLVE_SUM(x) "sha256-" x x x x x x x x
#define SUM_BYTES_1 RESOLVE_SUM("b1b1b1b1")
#define SUM_BYTES_2 RESOLVE_SUM("b2b2b2b2")
#define SUM_UTF8_12 RESOLVE_SUM("0f812000")
#define SUM_UTF8_20 RESOLVE_SUM("0f820000")
#define SUM_UTF8_MOVED RESOLVE_SUM("0f8e0000")
#define SUM_UTF8_N RESOLVE_SUM("0f8f0000")
#define SUM_JSON RESOLVE_SUM("15015000")
#define SUM_CHESS_10 RESOLVE_SUM("c4e55100")
#define SUM_CHESS_11 RESOLVE_SUM("c4e55110")
#define SUM_OTHER RESOLVE_SUM("07e40000")
#define SUM_X_1 RESOLVE_SUM("a1a1a1a1")
#define SUM_X_2 RESOLVE_SUM("a2a2a2a2")

// The m directory of lock_resolve's tests' project (resolved's, C:\p or
// /p) as an absolute file:// URL: file://m, written another way.
#ifdef _WIN32
#define RESOLVE_M_ABSOLUTE "file://C:/p/m"
#else
#define RESOLVE_M_ABSOLUTE "file:///p/m"
#endif

// A library's own rig.lock, as lock_resolve's tests' reader has it: the
// library's name and tag, then its dependency lines (lock_lines' body), or
// why it can't be read.
struct Fake_Library_Lock {
    const char *name, *tag;
    const char *lines;
    const char *why;  // when not null, the reader fails with it
};

// The test libraries, at file://m/NAME but where a line says otherwise. A
// library that isn't here has no lock.
static const Fake_Library_Lock fake_library_locks[] = {
    // json needs utf8, which needs bytes; chess needs utf8 v2.0.0, and at
    // v1.1.0 utf8 v1.2.0, without naming bytes (the depth rule).
    {"json", "v0.1.0",
     "bytes file://m/bytes v1.0.0 " SUM_BYTES_1 " via utf8\n"
     "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 "\n",
     nullptr},
    {"utf8", "v1.2.0", "bytes file://m/bytes v1.0.0 " SUM_BYTES_1 "\n", nullptr},
    {"chess", "v1.0.0", "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n", nullptr},
    {"chess", "v1.1.0", "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 "\n", nullptr},
    // near's own lock says bytes v2.0.0, utf8's v1.0.0: the nearer wins.
    // utf8 comes first, so a walk that followed it at once, depth first,
    // would meet utf8's bytes before near's own.
    {"near", "v1",
     "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 "\n"
     "bytes file://m/bytes v2.0.0 " SUM_BYTES_2 "\n",
     nullptr},
    // Cycles: yin and yang need each other, and ring1, ring2 and ring3 go
    // round.
    {"yin", "v1", "yang file://m/yang v1 " RESOLVE_SUM("7a000000") "\n", nullptr},
    {"yang", "v1", "yin file://m/yin v1 " RESOLVE_SUM("71000000") "\n", nullptr},
    {"ring1", "v1", "ring2 file://m/ring2 v1 " RESOLVE_SUM("20000002") "\n", nullptr},
    {"ring2", "v1", "ring3 file://m/ring3 v1 " RESOLVE_SUM("20000003") "\n", nullptr},
    {"ring3", "v1", "ring1 file://m/ring1 v1 " RESOLVE_SUM("20000001") "\n", nullptr},
    // Cycles back to loop at another tag (v1's, through back), and from
    // another URL (v2's, through away).
    {"loop", "v1", "back file://m/back v1 " RESOLVE_SUM("bac00001") "\n", nullptr},
    {"back", "v1", "loop file://m/loop v0 " RESOLVE_SUM("10000000") "\n", nullptr},
    {"loop", "v2", "away file://m/away v1 " RESOLVE_SUM("a0a00001") "\n", nullptr},
    {"away", "v1", "loop file://n/loop v2 " RESOLVE_SUM("10000002") "\n", nullptr},
    // utf8 at another tag, from a third library, and written as an
    // absolute URL to the test project's m directory.
    {"later", "v1", "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n", nullptr},
    {"absolute", "v1", "utf8 " RESOLVE_M_ABSOLUTE "/utf8 v2.0.0 " SUM_UTF8_20 "\n", nullptr},
    // Clashes with json's utf8: its tag at other files, another library
    // named utf8, and the project's own module's name.
    {"moved", "v1", "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_MOVED "\n", nullptr},
    {"elsewhere", "v1", "utf8 file://n/utf8 v1.2.0 " SUM_UTF8_N "\n", nullptr},
    {"rogue", "v1", "app file://m/app v1 " SUM_OTHER "\n", nullptr},
    // Another library, named as json's utf8 in another case.
    {"shouty", "v1", "UTF8 file://n/shouty_utf8 v1 " SUM_UTF8_N "\n", nullptr},
    // json's utf8 v1.2.0 under another name: its URL (v1), or its files
    // at another URL (v2).
    {"wide", "v1", "unicode file://m/utf8 v1.2.0 " SUM_UTF8_12 "\n", nullptr},
    {"wide", "v2", "unicode file://u/x v9 " SUM_UTF8_12 "\n", nullptr},
    // Two locks with a Gitea server's library at two tags.
    {"forge_a", "v1", "x https://git.example.org/o/x gitea v1 " SUM_X_1 "\n", nullptr},
    {"forge_b", "v1", "x https://git.example.org/o/x gitea v2 " SUM_X_2 "\n", nullptr},
    // A lock that can't be read, and one that needs its library.
    {"broken", "v1", nullptr, "B's rig.lock:2: 'x-y' isn't a module's name"},
    {"wraps", "v1", "broken file://m/broken v1 " SUM_OTHER "\n", nullptr},
};

// The reader's context: the locks it read, `NAME TAG` each, in order.
struct Fake_Lock_Reader {
    String asked;
};

// lock_resolve's tests' Lock_Reader: the library's lines from
// fake_library_locks, by its name and tag.
static bool fake_read_library_lock(void *context, Arena *a, const Lock_Dependency *library,
                                   Array<Lock_Dependency> *lines, String *why) {
    Fake_Lock_Reader *reader = (Fake_Lock_Reader *)context;
    reader->asked = string_printf(a, STR_FMT STR_FMT " " STR_FMT "\n", STR_ARG(reader->asked), STR_ARG(library->name),
                                  STR_ARG(library->tag));
    *lines = {};
    for (const Fake_Library_Lock &lock : fake_library_locks) {
        if (!string_eq(library->name, str(lock.name)) || !string_eq(library->tag, str(lock.tag))) continue;
        if (lock.why) {
            *why = str(lock.why);
            return false;
        }
        *lines = lock_lines(a, lock.lines);
    }
    return true;
}

// lock_resolve's answer for the project whose direct lines are `direct`
// (lock_lines' body), rig get's target `last`, its own module `own_module`:
// its lines, `NAME TAG`, then ` gitea` when marked and ` via LIST` when it
// has one, each ending in "\n", then its notes, `note: NOTE` each; or
// `error: WHY`. *asked, when given, gets the locks it read (Fake_Lock_Reader).
static const char *resolved(Arena *a, const char *direct, const char *last, const char *own_module = "",
                            String *asked = nullptr) {
    Fake_Lock_Reader reader = {str("")};
    Array<Lock_Dependency> lines = {};
    Array<String> notes = {};
    String why = {};
    String project = str(HOST_IS_WINDOWS ? "C:\\p" : "/p");
    bool ok = lock_resolve(a, project, str(own_module), lock_lines(a, direct), str(last), fake_read_library_lock,
                           &reader, &lines, &notes, &why);
    if (asked) *asked = reader.asked;
    if (!ok) {
        CHECK_EQ(lines.count, 0);
        return string_cstr(a, string_printf(a, "error: " STR_FMT, STR_ARG(why)));
    }
    String all = str("");
    for (s64 i = 0; i < lines.count; i++) {
        Lock_Dependency line = lines[i];
        all = string_printf(a, STR_FMT STR_FMT " " STR_FMT "%s", STR_ARG(all), STR_ARG(line.name), STR_ARG(line.tag),
                            line.gitea ? " gitea" : "");
        for (s64 j = 0; j < line.via.count; j++) {
            all = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(all), j ? "," : " via ", STR_ARG(line.via[j]));
        }
        all = string_printf(a, STR_FMT "\n", STR_ARG(all));
    }
    for (s64 i = 0; i < notes.count; i++) {
        all = string_printf(a, STR_FMT "note: " STR_FMT "\n", STR_ARG(all), STR_ARG(notes[i]));
    }
    return string_cstr(a, all);
}

// The direct lines of lock_resolve's tests.
#define DIRECT_JSON "json file://m/json v0.1.0 " SUM_JSON "\n"
#define DIRECT_CHESS_10 "chess file://m/chess v1.0.0 " SUM_CHESS_10 "\n"
#define DIRECT_CHESS_11 "chess file://m/chess v1.1.0 " SUM_CHESS_11 "\n"

TEST(lock_resolve_merges) {
    Arena a = arena_make();
    String asked = {};
    // json's own lock's lines join the project's, each via json, with their
    // words; json's, a direct line's, has no via. Each lock is read once:
    // json's, then those of the lines it adds.
    CHECK_STR(resolved(&a, DIRECT_JSON, "", "", &asked),
              "bytes v1.0.0 via json\n"
              "json v0.1.0\n"
              "utf8 v1.2.0 via json\n");
    CHECK_STR(asked, "json v0.1.0\nbytes v1.0.0\nutf8 v1.2.0\n");
    Array<Lock_Dependency> lines = {};
    Array<String> notes = {};
    String why = {};
    Fake_Lock_Reader reader = {str("")};
    CHECK(lock_resolve(&a, str("/p"), {}, lock_lines(&a, DIRECT_JSON), {}, fake_read_library_lock, &reader, &lines,
                       &notes, &why));
    CHECK_EQ(lines.count, 3);
    if (lines.count == 3) {
        CHECK_STR(lines[0].url, "file://m/bytes");
        CHECK_STR(lines[0].checksum, SUM_BYTES_1);
        CHECK_STR(lines[1].url, "file://m/json");
        CHECK_STR(lines[1].checksum, SUM_JSON);
        CHECK_STR(lines[2].url, "file://m/utf8");
        CHECK_STR(lines[2].checksum, SUM_UTF8_12);
    }
    CHECK_EQ(notes.count, 0);
    // chess v1.1.0 wants utf8 at the tag json does: each line it needs is
    // via both, sorted.
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_11, ""),
              "bytes v1.0.0 via chess,json\n"
              "chess v1.1.0\n"
              "json v0.1.0\n"
              "utf8 v1.2.0 via chess,json\n");
    // Its own lock names utf8 alone, whose own lock names bytes: a line at
    // any depth is via the direct line it's under.
    CHECK_STR(resolved(&a, DIRECT_CHESS_11, ""),
              "bytes v1.0.0 via chess\n"
              "chess v1.1.0\n"
              "utf8 v1.2.0 via chess\n");
    // A line keeps its gitea marker.
    CHECK_STR(resolved(&a, "forge_a file://m/forge_a v1 " SUM_OTHER "\n", ""), "forge_a v1\nx v1 gitea via forge_a\n");
    // No direct line, no line.
    CHECK_STR(resolved(&a, "", ""), "");
    arena_free(&a);
}

TEST(lock_resolve_refusals) {
    Arena a = arena_make();
    // Two tags of one library: the line walked first is named first, so
    // rig get's target, walked last, second, and otherwise the first in
    // name order first.
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_10, "chess"),
              "error: json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get file://m/utf8@TAG to choose "
              "one");
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_10, ""),
              "error: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get file://m/utf8@TAG to choose "
              "one");
    // A marked line's command has --gitea.
    CHECK_STR(resolved(&a,
                       "forge_a file://m/forge_a v1 " SUM_CHESS_10 "\n"
                       "forge_b file://m/forge_b v1 " SUM_CHESS_11 "\n",
                       ""),
              "error: forge_a wants x v1 but forge_b wants x v2; run rig get --gitea https://git.example.org/o/x@TAG "
              "to choose one");
    // The earlier line is named by the direct line walked first that
    // needs it: chess, before json, both wanting utf8 v1.2.0.
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_11 "later file://m/later v1 " SUM_OTHER "\n", ""),
              "error: chess wants utf8 v1.2.0 but later wants utf8 v2.0.0; run rig get file://m/utf8@TAG to choose "
              "one");
    // One library written two ways, relative and absolute, at two tags:
    // the command's URL is the earlier line's, as it's written.
    CHECK_STR(resolved(&a, DIRECT_JSON "absolute file://m/absolute v1 " SUM_OTHER "\n", "absolute"),
              "error: json wants utf8 v1.2.0 but absolute wants utf8 v2.0.0; run rig get file://m/utf8@TAG to choose "
              "one");
    CHECK_STR(resolved(&a, DIRECT_JSON "absolute file://m/absolute v1 " SUM_OTHER "\n", ""),
              "error: absolute wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get " RESOLVE_M_ABSOLUTE
              "/utf8@TAG to choose one");
    // One tag with two checksums.
    CHECK_STR(resolved(&a, DIRECT_JSON "moved file://m/moved v1 " SUM_OTHER "\n", ""),
              "error: json and moved want utf8 v1.2.0 with different checksums, " SUM_UTF8_12 " and " SUM_UTF8_MOVED
              "; its tag has moved since one of them locked it");
    // Two libraries under one name.
    CHECK_STR(resolved(&a, DIRECT_JSON "elsewhere file://m/elsewhere v1 " SUM_OTHER "\n", ""),
              "error: elsewhere wants utf8 from file://n/utf8 but json wants it from file://m/utf8; two libraries "
              "can't share a name in a project");
    // A direct line of the name that's another library.
    CHECK_STR(resolved(&a, DIRECT_JSON "utf8 file://n/utf8 v1 " SUM_UTF8_N "\n", ""),
              "error: json wants utf8 from file://m/utf8, but this project's utf8 is file://n/utf8; to have both, rig "
              "remove utf8, then rig get file://n/utf8@v1 as NAME");
    // Its command has --gitea when the direct line is marked.
    CHECK_STR(resolved(&a, DIRECT_JSON "utf8 https://git.example.org/o/utf8 gitea v1 " SUM_UTF8_N "\n", ""),
              "error: json wants utf8 from file://m/utf8, but this project's utf8 is https://git.example.org/o/utf8; "
              "to have both, rig remove utf8, then rig get --gitea https://git.example.org/o/utf8@v1 as NAME");
    // One library under two names: its URL another line's, or its files,
    // the other a direct line, or a line another direct line's closure
    // added (json's utf8, walked before wide).
    CHECK_STR(resolved(&a, DIRECT_JSON "unicode file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n", ""),
              "error: json wants file://m/utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one "
              "name in a project");
    CHECK_STR(resolved(&a, DIRECT_JSON "unicode file://u/x v9 " SUM_UTF8_12 "\n", ""),
              "error: json wants file://m/utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one "
              "name in a project");
    CHECK_STR(resolved(&a, DIRECT_JSON "wide file://m/wide v1 " SUM_OTHER "\n", ""),
              "error: wide wants file://m/utf8 v1.2.0 as 'unicode', which rig.lock has as 'utf8'; a library has one "
              "name in a project");
    CHECK_STR(resolved(&a, DIRECT_JSON "wide file://m/wide v2 " SUM_OTHER "\n", ""),
              "error: wide wants file://u/x v9 as 'unicode', which rig.lock has as 'utf8'; a library has one name in "
              "a project");
    // The project's own module's name.
    CHECK_STR(resolved(&a, "rogue file://m/rogue v1 " SUM_JSON "\n", "", "app"),
              "error: rogue wants a library named 'app', which is this project's own module");
    // A name another line's in another case alone, a line another
    // library's lock added or a direct one: no lock may hold both
    // (project_read_lock), whatever the host.
    CHECK_STR(resolved(&a, DIRECT_JSON "shouty file://m/shouty v1 " SUM_OTHER "\n", ""),
              "error: shouty wants a library named 'UTF8', which differs from 'utf8', in rig.lock, only in case; "
              "names in a lock must differ in more");
    CHECK_STR(resolved(&a, DIRECT_JSON "UTF8 file://n/x v1 " SUM_OTHER "\n", ""),
              "error: json wants a library named 'utf8', which differs from 'UTF8', in rig.lock, only in case; names "
              "in a lock must differ in more");
    // The reader's failure, as it says it, a direct line's lock or one
    // further down.
    CHECK_STR(resolved(&a, "broken file://m/broken v1 " SUM_JSON "\n", ""),
              "error: B's rig.lock:2: 'x-y' isn't a module's name");
    CHECK_STR(resolved(&a, "wraps file://m/wraps v1 " SUM_JSON "\n", ""),
              "error: B's rig.lock:2: 'x-y' isn't a module's name");
    arena_free(&a);
}

TEST(lock_resolve_settles) {
    Arena a = arena_make();
    String asked = {};
    // A direct utf8 settles json's: it stays direct, with no via, and json's
    // utf8 v1.2.0 isn't followed, its lock never read.
    const char *direct = DIRECT_JSON "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n";
    const char *lines = "bytes v1.0.0 via json\n"
                        "json v0.1.0\n"
                        "utf8 v2.0.0\n";
    CHECK_STR(resolved(&a, direct, "", "", &asked), lines);
    CHECK_STR(asked, "json v0.1.0\nbytes v1.0.0\nutf8 v2.0.0\n");
    // However either is written: json's file://m/utf8 is the project's
    // directory's m/utf8, the direct line's absolute URL.
    CHECK_STR(resolved(&a, DIRECT_JSON "utf8 " RESOLVE_M_ABSOLUTE "/utf8 v2.0.0 " SUM_UTF8_20 "\n", ""), lines);
    // When rig get's target is either line, it's told what it kept.
    const char *noted = "bytes v1.0.0 via json\n"
                        "json v0.1.0\n"
                        "utf8 v2.0.0\n"
                        "note: kept utf8 v2.0.0, which json wants at v1.2.0\n";
    CHECK_STR(resolved(&a, direct, "json"), noted);
    CHECK_STR(resolved(&a, direct, "utf8"), noted);
    // At the tag json wants, there's nothing to tell; utf8, direct, needs
    // bytes too.
    CHECK_STR(resolved(&a, DIRECT_JSON "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 "\n", "utf8"),
              "bytes v1.0.0 via json,utf8\n"
              "json v0.1.0\n"
              "utf8 v1.2.0\n");
    // A direct utf8 v2.0.0 settles json's and chess v1.0.0's alike.
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_10 "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n", "chess"),
              "bytes v1.0.0 via json\n"
              "chess v1.0.0\n"
              "json v0.1.0\n"
              "utf8 v2.0.0\n");
    arena_free(&a);
}

TEST(lock_resolve_cycles_and_diamonds) {
    Arena a = arena_make();
    // A cycle ends where it comes back: a line named as the direct line, or
    // as any line on the way to it, is skipped.
    CHECK_STR(resolved(&a, "yin file://m/yin v1 " RESOLVE_SUM("71000000") "\n", ""), "yang v1 via yin\nyin v1\n");
    CHECK_STR(resolved(&a, "ring1 file://m/ring1 v1 " RESOLVE_SUM("20000001") "\n", ""),
              "ring1 v1\nring2 v1 via ring1\nring3 v1 via ring1\n");
    // Coming back at another tag, or from another URL, it's skipped too:
    // no note of the tag back wants loop at, though loop is rig get's
    // target, and no clash with the line from away's lock.
    CHECK_STR(resolved(&a, "loop file://m/loop v1 " RESOLVE_SUM("10000001") "\n", "loop"), "back v1 via loop\nloop v1\n");
    CHECK_STR(resolved(&a, "loop file://m/loop v2 " RESOLVE_SUM("10000002") "\n", "loop"), "away v1 via loop\nloop v2\n");
    // The nearer lock wins: near's own bytes, not the one utf8's lock has.
    CHECK_STR(resolved(&a, "near file://m/near v1 " SUM_OTHER "\n", ""),
              "bytes v2.0.0 via near\nnear v1\nutf8 v1.2.0 via near\n");
    // Two direct lines needing one line at one tag: via both, sorted
    // whichever is walked first.
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_11, "chess"),
              "bytes v1.0.0 via chess,json\nchess v1.1.0\njson v0.1.0\nutf8 v1.2.0 via chess,json\n");
    CHECK_STR(resolved(&a, DIRECT_JSON DIRECT_CHESS_11, "json"),
              "bytes v1.0.0 via chess,json\nchess v1.1.0\njson v0.1.0\nutf8 v1.2.0 via chess,json\n");
    // A cycle through two direct lines: each needs the other, which is
    // direct, so neither is via.
    CHECK_STR(resolved(&a,
                       "yang file://m/yang v1 " RESOLVE_SUM("7a000000") "\n"
                       "yin file://m/yin v1 " RESOLVE_SUM("71000000") "\n",
                       ""),
              "yang v1\nyin v1\n");
    arena_free(&a);
}

TEST(lock_resolve_repairs_via) {
    Arena a = arena_make();
    // The direct lines' via, as a hand edit or a merge leaves them, is
    // ignored: each is direct, and the other lines' via is computed again.
    CHECK_STR(resolved(&a,
                       "json file://m/json v0.1.0 " SUM_JSON " via gone\n"
                       "chess file://m/chess v1.1.0 " SUM_CHESS_11 " via json,zed\n",
                       ""),
              "bytes v1.0.0 via chess,json\nchess v1.1.0\njson v0.1.0\nutf8 v1.2.0 via chess,json\n");
    arena_free(&a);
}

// command_remove_in in the project `project` for the words `first` and
// `second` (none when null): what it says it did, or "status N: ERROR" when
// it fails, ERROR what rig remove says after `rig: error: ` (empty for the
// usage's 2), as get_said says rig get's.
static const char *remove_said(Arena *a, String project, const char *first, const char *second = nullptr) {
    String words[] = {first ? str(first) : String{}, second ? str(second) : String{}};
    s64 count = second ? 2 : first ? 1 : 0;
    String said = {}, error = {};
    int status = command_remove_in(a, {words, count, 2}, get_no_usage, project, &said, &error);
    return string_cstr(a, status ? string_printf(a, "status %d: " STR_FMT, status, STR_ARG(error)) : said);
}

// The rig.lock in `directory` or a directory above it, up to the root, or
// {} when there's none, as the runner's expect_no_lock_above looks: rig
// remove with no lock of the test's own would take that one, which isn't
// the test's to edit (a clone under a Rig project, or a ~/rig.lock).
static String lock_above(Arena *a, String directory) {
    String at = path_absolute(a, os_current_directory(a), directory, HOST_IS_WINDOWS);
    for (;;) {
        String lock = path_absolute(a, at, str("rig.lock"), HOST_IS_WINDOWS);
        if (os_file_exists(lock)) return lock;
        String parent = path_absolute(a, at, str(".."), HOST_IS_WINDOWS);
        if (string_eq(parent, at)) return {};
        at = parent;
    }
}

// A tree of command_remove_rules' cache, CACHE/CHECKSUM, holding `lock` as
// its rig.lock, or nothing when it's null: all rig remove reads of it.
static void cached_tree(Arena *a, String cache, const char *checksum, const char *lock) {
    String tree = path_join(a, cache, str(checksum));
    CHECK(os_make_directories(tree));
    if (lock) CHECK(os_write_file(path_join(a, tree, str("rig.lock")), str(lock)));
}

// json's lines in command_remove_rules' locks: json, and utf8 and bytes,
// which its own lock reaches, via it.
#define REMOVE_BYTES "bytes file://m/bytes v1.0.0 " SUM_BYTES_1 " via json\n"
#define REMOVE_JSON "json file://m/json v0.1.0 " SUM_JSON "\n"
#define REMOVE_UTF8 "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 " via json\n"

// More of command_remove_rules' trees: a utf8 v3.0.0 the cache lacks; a json
// v0.2.0 whose utf8 v1.2.0's rig.lock isn't right; and a json v0.3.0 and a
// v0.4.0 whose utf8 v1.2.0 the cache lacks, v0.4.0's line marked gitea;
// and a json v0.5.0 whose utf8 v1.2.0 is at an https:// URL, unmarked.
#define SUM_UTF8_30 RESOLVE_SUM("0f830000")
#define SUM_JSON_BAD RESOLVE_SUM("15015bad")
#define SUM_UTF8_BAD RESOLVE_SUM("0f812bad")
#define SUM_JSON_FAR RESOLVE_SUM("15015fa0")
#define SUM_JSON_GITEA RESOLVE_SUM("15015e1a")
#define SUM_UTF8_FAR RESOLVE_SUM("0f812fa0")
#define SUM_JSON_WEB RESOLVE_SUM("15015eb0")
#define SUM_UTF8_WEB RESOLVE_SUM("0f812eb0")

TEST(command_remove_rules) {
    // rig remove in a project of the test's own, under .build/tests, and a
    // cache of its own beside it (RIG_CACHE), never the user's. Its trees
    // are made by hand: each a directory named by its checksum, which rig
    // remove trusts as a build does, holding the library's rig.lock alone,
    // all rig remove reads of it. json needs utf8 v1.2.0, which needs bytes;
    // chess v1.0.0 needs utf8 v2.0.0; greet needs nothing; chess v1.1.0's
    // tree isn't there.
    Arena a = arena_make();
    String root = string_printf(&a, ".build%ctests%ccommand_remove_rules", SEPARATOR, SEPARATOR);
    CHECK(os_remove_tree(root));
    String project = path_join(&a, root, str("p"));
    CHECK(os_make_directories(project));
    String lock = path_join(&a, project, str("rig.lock"));
    String partial = string_printf(&a, STR_FMT ".partial-%llu", STR_ARG(path_join(&a, os_current_directory(&a), lock)),
                                   (unsigned long long)os_process_id());
    String cache = path_join(&a, os_current_directory(&a), path_join(&a, root, str("cache")));
    Saved_Variable rig_cache = variable_save(&a, "RIG_CACHE");
    variable_set(&a, "RIG_CACHE", string_cstr(&a, cache));
    cached_tree(&a, cache, SUM_JSON,
                "rig.lock 1\nmodule json\nbytes file://../bytes v1.0.0 " SUM_BYTES_1
                " via utf8\nutf8 file://../utf8 v1.2.0 " SUM_UTF8_12 "\n");
    cached_tree(&a, cache, SUM_UTF8_12, "rig.lock 1\nmodule utf8\nbytes file://../bytes v1.0.0 " SUM_BYTES_1 "\n");
    cached_tree(&a, cache, SUM_BYTES_1, nullptr);
    cached_tree(&a, cache, SUM_CHESS_10, "rig.lock 1\nmodule chess\nutf8 file://../utf8 v2.0.0 " SUM_UTF8_20 "\n");
    cached_tree(&a, cache, SUM_UTF8_20, nullptr);
    cached_tree(&a, cache, SUM_OTHER, nullptr);
    cached_tree(&a, cache, SUM_JSON_BAD,
                "rig.lock 1\nmodule json\nutf8 file://../utf8 v1.2.0 " SUM_UTF8_BAD "\n");
    cached_tree(&a, cache, SUM_UTF8_BAD, "rig.lock 1\nbad line\n");
    cached_tree(&a, cache, SUM_JSON_FAR,
                "rig.lock 1\nmodule json\nutf8 file://../utf8 v1.2.0 " SUM_UTF8_FAR "\n");
    cached_tree(&a, cache, SUM_JSON_GITEA,
                "rig.lock 1\nmodule json\nutf8 https://code.example.org/me/utf8 gitea v1.2.0 " SUM_UTF8_FAR "\n");
    cached_tree(&a, cache, SUM_JSON_WEB,
                "rig.lock 1\nmodule json\nutf8 https://code.example.org/me/utf8 v1.2.0 " SUM_UTF8_WEB "\n");
    cached_tree(&a, cache, SUM_UTF8_WEB, nullptr);

    // One name, no more and no fewer: 2, with the usage.
    CHECK(os_write_file(lock, str("rig.lock 1\n" REMOVE_BYTES REMOVE_JSON REMOVE_UTF8)));
    CHECK_STR(remove_said(&a, project, nullptr), "status 2: ");
    CHECK_STR(remove_said(&a, project, "json", "utf8"), "status 2: ");

    // No lock at or above the directory: nothing to remove. Not run when a
    // directory above the checkout has one, which rig remove would edit.
    String none = path_join(&a, root, str("none"));
    CHECK(os_make_directories(none));
    String above = lock_above(&a, none);
    CHECK_STR(above, "");
    if (!above.count) {
        CHECK_STR(remove_said(&a, none, "json"),
                  string_cstr(&a, string_printf(&a, "status 1: there's no rig.lock in '" STR_FMT
                                                    "' or above it; there's nothing to remove",
                                                STR_ARG(path_absolute(&a, os_current_directory(&a), none,
                                                                      HOST_IS_WINDOWS)))));
    }

    // A name the lock hasn't, and a via line, which only goes once nothing
    // needs it: refused, the lock as it was.
    const char *json_lock = "rig.lock 1\n" REMOVE_BYTES REMOVE_JSON REMOVE_UTF8;
    CHECK_STR(remove_said(&a, project, "nope"), "status 1: there's no 'nope' in rig.lock");
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: 'utf8' is json's dependency, not this program's; rig remove takes it out once nothing "
              "needs it");
    CHECK_STR(file_text(&a, lock), json_lock);
    // A via of two, as a hand edit leaves it, names both in its order.
    CHECK(os_write_file(lock, str("rig.lock 1\nutf8 file://m/utf8 v1.2.0 " SUM_UTF8_12 " via json,chess\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: 'utf8' is json's and chess's dependency, not this program's; rig remove takes it out once "
              "nothing needs it");

    // A direct line whose tree the cache lacks: its lock can't be read, so
    // nothing is decided, nor written.
    const char *missing = "rig.lock 1\n" REMOVE_BYTES "chess file://m/chess v1.1.0 " SUM_CHESS_11 "\n" REMOVE_JSON
                          REMOVE_UTF8;
    CHECK(os_write_file(lock, str(missing)));
    CHECK_STR(remove_said(&a, project, "json"),
              "status 1: 'chess' (v1.1.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch "
              "first");
    CHECK_STR(file_text(&a, lock), missing);

    // A direct utf8 v2.0.0 settles json's and chess v1.0.0's clash; without
    // it they clash again, chess first, the direct line walked first.
    const char *settled = "rig.lock 1\n" REMOVE_BYTES "chess file://m/chess v1.0.0 " SUM_CHESS_10 "\n" REMOVE_JSON
                          "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n";
    CHECK(os_write_file(lock, str(settled)));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get "
              "file://m/utf8@TAG to choose one");
    CHECK_STR(file_text(&a, lock), settled);
    CHECK(os_file_kind(partial) == FILE_KIND_NONE);

    // A clash the lock has already, as a hand merge leaves it (utf8 v2.0.0's
    // direct line dropped), isn't the removed line's, so it's said as rig
    // get says it, with no `greet can't go: `.
    const char *merged = "rig.lock 1\n" REMOVE_BYTES "chess file://m/chess v1.0.0 " SUM_CHESS_10 "\n"
                         "greet file://m/greet v0.1.0 " SUM_OTHER "\n" REMOVE_JSON REMOVE_UTF8;
    CHECK(os_write_file(lock, str(merged)));
    CHECK_STR(remove_said(&a, project, "greet"),
              "status 1: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get file://m/utf8@TAG to "
              "choose one");
    CHECK_STR(file_text(&a, lock), merged);

    // A direct utf8 v3.0.0 settling the clash, whose tree the cache lacks:
    // whether it settled it can't be told without its lock, so that's said,
    // not the clash as if the lock had it already.
    const char *unread = "rig.lock 1\n" REMOVE_BYTES "chess file://m/chess v1.0.0 " SUM_CHESS_10 "\n" REMOVE_JSON
                         "utf8 file://m/utf8 v3.0.0 " SUM_UTF8_30 "\n";
    CHECK(os_write_file(lock, str(unread)));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: 'utf8' (v3.0.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch "
              "first");
    CHECK_STR(file_text(&a, lock), unread);

    // A library's lock that isn't right, reached once NAME's line is gone,
    // is said alone: it's no clash for NAME's line to answer for.
    const char *broken = "rig.lock 1\njson file://m/json v0.2.0 " SUM_JSON_BAD "\nutf8 file://m/utf8 v2.0.0 "
                         SUM_UTF8_20 "\n";
    CHECK(os_write_file(lock, str(broken)));
    CHECK_STR(remove_said(&a, project, "utf8"),
              string_cstr(&a, string_printf(&a,
                                            "status 1: " STR_FMT ":2: expected a dependency, NAME URL TAG CHECKSUM, "
                                            "as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…'",
                                            STR_ARG(path_join(&a, path_join(&a, cache, str(SUM_UTF8_BAD)),
                                                              str("rig.lock"))))));
    CHECK_STR(file_text(&a, lock), broken);

    // A tree the cache lacks of a line only json's lock names, which rig
    // fetch doesn't fetch, says the rig get that does, `--gitea ` before a
    // marked line's URL.
    const char *distant = "rig.lock 1\njson file://m/json v0.3.0 " SUM_JSON_FAR "\nutf8 file://m/utf8 v2.0.0 "
                          SUM_UTF8_20 "\n";
    CHECK(os_write_file(lock, str(distant)));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: 'utf8' (v1.2.0), which json's rig.lock names, isn't in the cache, and rig fetch fetches "
              "only rig.lock's lines; run rig get file://m/utf8@v1.2.0 first");
    CHECK_STR(file_text(&a, lock), distant);
    const char *distant_gitea = "rig.lock 1\njson file://m/json v0.4.0 " SUM_JSON_GITEA
                                "\nutf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n";
    CHECK(os_write_file(lock, str(distant_gitea)));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "status 1: 'utf8' (v1.2.0), which json's rig.lock names, isn't in the cache, and rig fetch fetches "
              "only rig.lock's lines; run rig get --gitea https://code.example.org/me/utf8@v1.2.0 first");
    CHECK_STR(file_text(&a, lock), distant_gitea);

    // A direct utf8 that json needs at another tag stays, at json's tag,
    // via json, said as moved and no longer direct. Its copy rig vendor
    // made, of v2.0.0, is said last (vendor_notes): its line stays, but at
    // another tree, which a build refuses until rig vendor copies v1.2.0.
    const char *direct_utf8 = "rig.lock 1\n" REMOVE_BYTES REMOVE_JSON "utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n";
    CHECK(os_write_file(lock, str(direct_utf8)));
    String utf8_marker = path_join(&a, project, str("modules/utf8/.rig-vendor"));
    CHECK(os_make_directories(path_join(&a, project, str("modules/utf8"))));
    CHECK(os_write_file(utf8_marker, str("# made by rig vendor; utf8 file://m/utf8 v2.0.0 " SUM_UTF8_20 "\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "updated utf8 v1.2.0 (was v2.0.0) via json; it's no longer a direct dependency\n"
              "modules/utf8 is rig vendor's copy of utf8 v2.0.0; run rig vendor to copy v1.2.0");
    const char *json_aligned = "rig.lock 1\n"
                               "bytes  file://m/bytes  v1.0.0  " SUM_BYTES_1 "  via json\n"
                               "json   file://m/json   v0.1.0  " SUM_JSON "\n"
                               "utf8   file://m/utf8   v1.2.0  " SUM_UTF8_12 "  via json\n";
    CHECK_STR(file_text(&a, lock), json_aligned);
    // A copy of the tree the line has now, whatever its URL, isn't said;
    // one whose marker isn't a marker of utf8 is.
    CHECK(os_write_file(lock, str(direct_utf8)));
    CHECK(os_write_file(utf8_marker, str("# made by rig vendor; utf8 file://n/utf8 v1.2.0 " SUM_UTF8_12 "\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "updated utf8 v1.2.0 (was v2.0.0) via json; it's no longer a direct dependency");
    CHECK(os_write_file(lock, str(direct_utf8)));
    CHECK(os_write_file(utf8_marker, str("# made by rig vendor\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "updated utf8 v1.2.0 (was v2.0.0) via json; it's no longer a direct dependency\n"
              "modules/utf8's .rig-vendor isn't rig vendor's marker of utf8; move modules/utf8 away, then run rig "
              "vendor");
    CHECK_STR(file_text(&a, lock), json_aligned);
    CHECK(remove(string_cstr(&a, utf8_marker)) == 0);
    // At json's tag from another URL (a mirror), or with other files, it's
    // moved all the same.
    CHECK(os_write_file(lock, str("rig.lock 1\n" REMOVE_BYTES REMOVE_JSON "utf8 file://n/utf8 v1.2.0 " SUM_UTF8_12
                                  "\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "changed utf8 v1.2.0: file://m/utf8 " SUM_UTF8_12 " (was file://n/utf8 " SUM_UTF8_12
              ") via json; it's no longer a direct dependency");
    CHECK_STR(file_text(&a, lock), json_aligned);
    CHECK(os_write_file(lock, str("rig.lock 1\n" REMOVE_BYTES REMOVE_JSON "utf8 file://m/utf8 v1.2.0 " SUM_UTF8_N
                                  "\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "changed utf8 v1.2.0: file://m/utf8 " SUM_UTF8_12 " (was file://m/utf8 " SUM_UTF8_N
              ") via json; it's no longer a direct dependency");
    CHECK_STR(file_text(&a, lock), json_aligned);
    // Or with the gitea marker json's lock hasn't.
    CHECK(os_write_file(lock, str("rig.lock 1\njson file://m/json v0.5.0 " SUM_JSON_WEB
                                  "\nutf8 https://code.example.org/me/utf8 gitea v1.2.0 " SUM_UTF8_WEB "\n")));
    CHECK_STR(remove_said(&a, project, "utf8"),
              "changed utf8 v1.2.0: https://code.example.org/me/utf8 " SUM_UTF8_WEB
              " (was https://code.example.org/me/utf8 gitea " SUM_UTF8_WEB
              ") via json; it's no longer a direct dependency");
    CHECK_STR(file_text(&a, lock), "rig.lock 1\n"
                                   "json  file://m/json                     v0.5.0  " SUM_JSON_WEB "\n"
                                   "utf8  https://code.example.org/me/utf8  v1.2.0  " SUM_UTF8_WEB "  via json\n");

    // With no direct line left, no library's lock is read, so no cache is
    // needed: a relative RIG_CACHE, which names none, is no matter. With
    // one left, it's said, and nothing is written.
    variable_set(&a, "RIG_CACHE", "rel-cache");
    CHECK(os_write_file(lock, str("rig.lock 1\n" REMOVE_BYTES REMOVE_JSON REMOVE_UTF8)));
    CHECK_STR(remove_said(&a, project, "json"),
              "removed json v0.1.0\n"
              "removed bytes v1.0.0, which nothing needs now\n"
              "removed utf8 v1.2.0, which nothing needs now");
    CHECK_STR(file_text(&a, lock), "rig.lock 1\n");
    CHECK(os_write_file(lock, str(settled)));
    CHECK_STR(remove_said(&a, project, "json"),
              HOST_IS_WINDOWS ? "status 1: RIG_CACHE must be an absolute path, as in C:\\rig-cache"
                              : "status 1: RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache");
    CHECK_STR(file_text(&a, lock), settled);
    variable_set(&a, "RIG_CACHE", string_cstr(&a, cache));

    // json removed takes utf8 and bytes with it, the rest of the lock kept
    // byte for byte, from a directory below the project's top too. The
    // copies rig vendor made of json and bytes, lines that went, are left,
    // and said in their names' order, not the lock's (json's line above
    // bytes', as a hand edit leaves it); utf8's, with no marker, the
    // project's own, is neither.
    CHECK(os_write_file(lock, str("# mine\nrig.lock 1\n" REMOVE_JSON REMOVE_BYTES REMOVE_UTF8)));
    String vendored = path_join(&a, project, str("modules/json"));
    CHECK(os_make_directories(vendored));
    CHECK(os_write_file(path_join(&a, vendored, str(".rig-vendor")), str("# made by rig vendor\n")));
    String vendored_bytes = path_join(&a, project, str("modules/bytes"));
    CHECK(os_make_directories(vendored_bytes));
    CHECK(os_write_file(path_join(&a, vendored_bytes, str(".rig-vendor")), str("# made by rig vendor\n")));
    String below = path_join(&a, project, str("src"));
    CHECK(os_make_directories(below));
    CHECK_STR(remove_said(&a, below, "json"),
              "removed json v0.1.0\n"
              "removed bytes v1.0.0, which nothing needs now\n"
              "removed utf8 v1.2.0, which nothing needs now\n"
              "modules/bytes, which rig vendor made, is still there; delete it, or the project keeps using it\n"
              "modules/json, which rig vendor made, is still there; delete it, or the project keeps using it");
    CHECK_STR(file_text(&a, lock), "# mine\nrig.lock 1\n");
    CHECK(os_file_kind(path_join(&a, vendored, str(".rig-vendor"))) == FILE_KIND_FILE);
    CHECK(os_file_kind(path_join(&a, vendored_bytes, str(".rig-vendor"))) == FILE_KIND_FILE);
    CHECK(os_file_kind(partial) == FILE_KIND_NONE);

    variable_restore(&a, rig_cache);
    arena_free(&a);
}

// vendor_marker_read of `text`: "NAME URL TAG CHECKSUM" when it's a marker,
// or "not a marker".
static const char *marker_read(Arena *a, const char *text) {
    Lock_Dependency line = {};
    if (!vendor_marker_read(a, str(text), &line)) return "not a marker";
    return string_cstr(a, string_printf(a, STR_FMT " " STR_FMT " " STR_FMT " " STR_FMT, STR_ARG(line.name),
                                        STR_ARG(line.url), STR_ARG(line.tag), STR_ARG(line.checksum)));
}

TEST(vendor_marker_round_trip) {
    // The marker rig vendor writes in its copy, PROJECT/modules/json/
    // .rig-vendor, is the copy's lock line in a comment's line, read back
    // as the line it was: its URL as the lock writes it, escapes and all.
    Arena a = arena_make();
    Lock_Dependency line = {};
    line.name = str("json");
    line.url = str("file://m%20x/json");
    line.tag = str("v0.1.0");
    line.checksum = str(SUM_JSON);
    String text = vendor_marker(&a, &line);
    CHECK_STR(text, "# made by rig vendor; json file://m%20x/json v0.1.0 " SUM_JSON "\n");
    CHECK_STR(marker_read(&a, string_cstr(&a, text)), "json file://m%20x/json v0.1.0 " SUM_JSON);
    // An https:// line, its tag holding '/', and a marked one, whose marker
    // the copy needn't keep: its checksum is what a copy is known by.
    line.name = str("utf8");
    line.url = str("https://codeberg.org/me/utf8");
    line.tag = str("release/1.2");
    line.gitea = true;
    text = vendor_marker(&a, &line);
    CHECK_STR(text, "# made by rig vendor; utf8 https://codeberg.org/me/utf8 release/1.2 " SUM_JSON "\n");
    CHECK_STR(marker_read(&a, string_cstr(&a, text)), "utf8 https://codeberg.org/me/utf8 release/1.2 " SUM_JSON);
    // Checked out by git with CRLF line breaks, or with none at the end,
    // it's the same marker.
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON "\r\n"),
              "json file://m/json v0.1.0 " SUM_JSON);
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON),
              "json file://m/json v0.1.0 " SUM_JSON);
    arena_free(&a);
}

TEST(vendor_marker_read_refuses) {
    // Anything else is no marker: rig vendor then takes the directory for
    // one it didn't make, and leaves it.
    Arena a = arena_make();
    CHECK_STR(marker_read(&a, ""), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON " extra\n"),
              "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json  file://m/json v0.1.0 " SUM_JSON "\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor;  json file://m/json v0.1.0 " SUM_JSON "\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by me; json file://m/json v0.1.0 " SUM_JSON "\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 sha256-x\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON "\nmore\n"),
              "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON "\n\n"), "not a marker");
    CHECK_STR(marker_read(&a, "# made by rig vendor; j\xFF file://m/json v0.1.0 " SUM_JSON "\n"), "not a marker");
    // A "\r" with no "\n" after it is no line break.
    CHECK_STR(marker_read(&a, "# made by rig vendor; json file://m/json v0.1.0 " SUM_JSON "\r"), "not a marker");
    arena_free(&a);
}

// A tree of command_vendor_rules' cache, CACHE/CHECKSUM: module.rig holding
// `text`, and, when `extra` isn't null, a file of that name beside it,
// hashed from the disk and renamed to its checksum's name, as rig fetch
// installs one, so rig vendor's check of it passes. Returns the checksum.
static String vendor_tree(Arena *a, String cache, const char *text, const char *extra = nullptr) {
    String staging = path_join(a, cache, str("staging"));
    CHECK(os_remove_tree(staging));
    CHECK(os_make_directories(staging));
    CHECK(os_write_file(path_join(a, staging, str("module.rig")), str(text)));
    if (extra) CHECK(os_write_file(path_join(a, staging, str(extra)), str("# the library's own\n")));
    String checksum = {}, why = {};
    CHECK(tree_hash_directory(a, staging, {}, str("in the cache"), &checksum, &why));
    CHECK(os_rename_directory(staging, cache_tree_path(a, cache, checksum)));
    return checksum;
}

// A tree like vendor_tree's with directories below its top: module.rig
// holding `text`, src/parse.rig, and src/deep/.rig-vendor, the library's
// own file, since only the top's is the marker's name. Returns the
// checksum.
static String vendor_nested_tree(Arena *a, String cache, const char *text) {
    String staging = path_join(a, cache, str("staging"));
    String src = path_join(a, staging, str("src"));
    String deep = path_join(a, src, str("deep"));
    CHECK(os_remove_tree(staging));
    CHECK(os_make_directories(deep));
    CHECK(os_write_file(path_join(a, staging, str("module.rig")), str(text)));
    CHECK(os_write_file(path_join(a, src, str("parse.rig")), str("parse :: 1;\n")));
    CHECK(os_write_file(path_join(a, deep, str(".rig-vendor")), str("# the library's own\n")));
    String checksum = {}, why = {};
    CHECK(tree_hash_directory(a, staging, {}, str("in the cache"), &checksum, &why));
    CHECK(os_rename_directory(staging, cache_tree_path(a, cache, checksum)));
    return checksum;
}

// command_vendor_in in the project `project`, with the word `word` when it
// isn't null: what it says it did, then, when it fails, "status N: ERROR",
// ERROR what rig vendor says after `rig: error: ` (empty for the usage's
// 2), on a line of its own after what it said.
static const char *vendor_said(Arena *a, String project, const char *word = nullptr) {
    String words[] = {word ? str(word) : String{}};
    String said = {}, error = {};
    int status = command_vendor_in(a, {words, word ? 1 : 0, 1}, get_no_usage, project, &said, &error);
    if (!status) return string_cstr(a, said);
    String failed = string_printf(a, "status %d: " STR_FMT, status, STR_ARG(error));
    if (said.count) failed = string_printf(a, STR_FMT "\n" STR_FMT, STR_ARG(said), STR_ARG(failed));
    return string_cstr(a, failed);
}

// The names in `directory`, sorted, separated by spaces, rig vendor's
// .NAME.partial-PID and .NAME.old-PID among them, or "(none)" when it isn't
// there.
static const char *names_in(Arena *a, String directory) {
    Array<String> names = {};
    if (!os_list_directory(a, directory, &names)) return "(none)";
    String listed = {};
    for (s64 i = 0; i < names.count; i++) {
        listed = i ? string_printf(a, STR_FMT " " STR_FMT, STR_ARG(listed), STR_ARG(names[i])) : names[i];
    }
    array_free(&names);
    return string_cstr(a, listed);
}

// What command_vendor_rules' hooks into rig vendor's writing do: change
// module.rig in the new copy's temporary directory when it's
// vendor_changed, so it no longer hashes to its line's checksum; put a
// directory where its marker goes, so the marker can't be written; remove
// that temporary directory, so it can't be renamed into place; put a file
// where it goes, so neither it nor the old copy can be; or keep the old
// copy, renamed aside, from being removed after (on Linux a mode, on
// Windows a file in it held open without FILE_SHARE_DELETE).
static String vendor_changed;
static String vendor_old;
#ifdef _WIN32
static HANDLE vendor_held = INVALID_HANDLE_VALUE;
#endif

static void vendor_file_changed(String partial) {
    Arena scratch = arena_make(1024);
    if (string_eq(partial, vendor_changed)) {
        os_write_file(path_join(&scratch, partial, str("module.rig")), str("changed :: 1;\n"));
    }
    arena_free(&scratch);
}

static void vendor_marker_in_the_way(String partial) {
    Arena scratch = arena_make(1024);
    os_make_directory(path_join(&scratch, partial, str(".rig-vendor")));
    arena_free(&scratch);
}

static void vendor_partial_gone(String partial, [[maybe_unused]] String copy) {
    os_remove_tree(partial);
}

static void vendor_file_in_the_way([[maybe_unused]] String partial, String copy) {
    os_write_file(copy, str("in the way\n"));
}

static void vendor_old_kept([[maybe_unused]] String partial, [[maybe_unused]] String copy) {
    Arena scratch = arena_make(1024);
#ifdef _WIN32
    vendor_held = CreateFileW(to_wide_path(&scratch, path_join(&scratch, vendor_old, str("module.rig"))),
                              GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
#else
    chmod(string_cstr(&scratch, vendor_old), 0555);
#endif
    arena_free(&scratch);
}

TEST(command_vendor_rules) {
    // rig vendor in a project of the test's own, under .build/tests, and a
    // cache of its own beside it (RIG_CACHE), never the user's, its trees
    // made by hand, each hashed to its name: json v0.1.0 and v0.2.0, utf8,
    // two whose top holds a file named as rig vendor's marker, one with
    // directories below its top, and the one vendor_file_changed makes of a
    // copy, whose checksum it then has.
    Arena a = arena_make();
    String root = string_printf(&a, ".build%ctests%ccommand_vendor_rules", SEPARATOR, SEPARATOR);
    CHECK(os_remove_tree(root));
    String project = path_join(&a, root, str("p"));
    CHECK(os_make_directories(project));
    String lock = path_join(&a, project, str("rig.lock"));
    String cache = path_join(&a, os_current_directory(&a), path_join(&a, root, str("cache")));
    CHECK(os_make_directories(cache));
    Saved_Variable rig_cache = variable_save(&a, "RIG_CACHE");
    variable_set(&a, "RIG_CACHE", string_cstr(&a, cache));
    String json_1 = vendor_tree(&a, cache, "json :: 1;\n");
    String json_2 = vendor_tree(&a, cache, "json :: 2;\n");
    String utf8 = vendor_tree(&a, cache, "utf8 :: 1;\n");
    String marked = vendor_tree(&a, cache, "odd :: 1;\n", ".rig-vendor");
    String upper = vendor_tree(&a, cache, "odd :: 2;\n", ".RIG-VENDOR");
    String changed = vendor_tree(&a, cache, "changed :: 1;\n");
    String modules = path_join(&a, path_absolute(&a, os_current_directory(&a), project, HOST_IS_WINDOWS),
                               str("modules"));
    String json = path_join(&a, modules, str("json"));
    const char *json_line_1 = string_cstr(&a, string_printf(&a, "json file://m/json v0.1.0 " STR_FMT "\n",
                                                            STR_ARG(json_1)));
    const char *json_line_2 = string_cstr(&a, string_printf(&a, "json file://m/json v0.2.0 " STR_FMT "\n",
                                                            STR_ARG(json_2)));
    const char *utf8_line = string_cstr(&a, string_printf(&a, "utf8 file://m/utf8 v1.2.0 " STR_FMT " via json\n",
                                                          STR_ARG(utf8)));

    // A word: 2, with the usage.
    CHECK(os_write_file(lock, str("rig.lock 1\n")));
    CHECK_STR(vendor_said(&a, project, "x"), "status 2: ");

    // A lock with no dependency lines has nothing to copy: 0, nothing
    // said, and no modules/ made.
    CHECK_STR(vendor_said(&a, project), "");
    CHECK_STR(names_in(&a, modules), "(none)");

    // A file at modules/json is the project's own: refused, nothing
    // written, utf8's copy, a line after it, not made either.
    String lock_1 = string_printf(&a, "rig.lock 1\n%s%s", json_line_1, utf8_line);
    CHECK(os_write_file(lock, lock_1));
    CHECK(os_make_directories(modules));
    CHECK(os_write_file(json, str("a file\n")));
    const char *not_a_copy = string_cstr(
        &a, string_printf(&a, "status 1: '" STR_FMT "' isn't a copy rig vendor made; move it away to vendor json",
                          STR_ARG(json)));
    CHECK_STR(vendor_said(&a, project), not_a_copy);
    CHECK_STR(names_in(&a, modules), "json");
    CHECK(os_remove_tree(json));
    CHECK_STR(vendor_said(&a, project), "vendored json v0.1.0\nvendored utf8 v1.2.0");
    CHECK_STR(names_in(&a, modules), "json utf8");

    // A copy whose marker names another library, utf8's copy put at
    // modules/json, its files unchanged since: no copy of json's, so
    // refused, not replaced.
    String utf8_copy = path_join(&a, modules, str("utf8"));
    String utf8_marker = {};
    CHECK(os_read_file(&a, path_join(&a, utf8_copy, str(".rig-vendor")), &utf8_marker));
    CHECK(os_remove_tree(json));
    CHECK(os_make_directories(json));
    CHECK(os_write_file(path_join(&a, json, str("module.rig")), str("utf8 :: 1;\n")));
    CHECK(os_write_file(path_join(&a, json, str(".rig-vendor")), utf8_marker));
    CHECK_STR(vendor_said(&a, project), not_a_copy);
    CHECK_STR(names_in(&a, json), ".rig-vendor module.rig");
    CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "utf8 :: 1;\n");
    CHECK(os_remove_tree(json));
    CHECK_STR(vendor_said(&a, project), "vendored json v0.1.0\nutf8 v1.2.0 is vendored already");

    // A copy holding a link (on Windows a junction): its files can't be
    // hashed, which is said with no `in the cache`, and nothing is written.
    String link = path_join(&a, utf8_copy, str("link"));
    CHECK(make_directory_link(&a, link, root));
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a, "status 1: cannot check '" STR_FMT "': '" STR_FMT "' is a link",
                                            STR_ARG(utf8_copy), STR_ARG(link))));
    CHECK_STR(names_in(&a, modules), "json utf8");
    CHECK(os_remove_tree(link));

    // A tree whose top holds a .rig-vendor of its own, which the marker
    // would take the place of: refused, nothing written. On Windows its
    // name in another case is the same file, as on a volume of macOS's that
    // ignores case; on Linux it's another, which is copied as the
    // library's.
    String odd_line = string_printf(&a, "odd file://m/odd v1.0.0 " STR_FMT "\n", STR_ARG(marked));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n%s" STR_FMT "%s", json_line_1, STR_ARG(odd_line),
                                            utf8_line)));
    const char *clash = "status 1: 'odd' (v1.0.0) has a .rig-vendor at its top, the name of rig vendor's marker; it "
                        "can't be vendored";
    CHECK_STR(vendor_said(&a, project), clash);
    CHECK_STR(names_in(&a, modules), "json utf8");
    odd_line = string_printf(&a, "odd file://m/odd v1.0.0 " STR_FMT "\n", STR_ARG(upper));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n%s" STR_FMT "%s", json_line_1, STR_ARG(odd_line),
                                            utf8_line)));
    if (os_folds_case(modules)) {
        // Also on a volume that ignores case, as macOS's does by default.
        CHECK_STR(vendor_said(&a, project), clash);
        CHECK_STR(names_in(&a, modules), "json utf8");
    } else {
        CHECK_STR(vendor_said(&a, project),
                  "json v0.1.0 is vendored already\nvendored odd v1.0.0\nutf8 v1.2.0 is vendored already");
        CHECK_STR(names_in(&a, path_join(&a, modules, str("odd"))), ".RIG-VENDOR .rig-vendor module.rig");
        CHECK(os_remove_tree(path_join(&a, modules, str("odd"))));
    }

    // A tree with directories below its top is copied at every level, byte
    // for byte, a .rig-vendor below the top among its files, and hashed back
    // to its line's checksum, so a second run finds it vendored already.
    String nested = vendor_nested_tree(&a, cache, "nested :: 1;\n");
    String nested_line = string_printf(&a, "nested file://m/nested v1.0.0 " STR_FMT "\n", STR_ARG(nested));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n%s" STR_FMT "%s", json_line_1, STR_ARG(nested_line),
                                            utf8_line)));
    CHECK_STR(vendor_said(&a, project),
              "json v0.1.0 is vendored already\nvendored nested v1.0.0\nutf8 v1.2.0 is vendored already");
    String nested_copy = path_join(&a, modules, str("nested"));
    String nested_src = path_join(&a, nested_copy, str("src"));
    CHECK_STR(names_in(&a, nested_copy), ".rig-vendor module.rig src");
    CHECK_STR(names_in(&a, nested_src), "deep parse.rig");
    CHECK_STR(file_text(&a, path_join(&a, nested_src, str("parse.rig"))), "parse :: 1;\n");
    CHECK_STR(file_text(&a, path_join(&a, path_join(&a, nested_src, str("deep")), str(".rig-vendor"))),
              "# the library's own\n");
    CHECK_STR(vendor_said(&a, project),
              "json v0.1.0 is vendored already\nnested v1.0.0 is vendored already\nutf8 v1.2.0 is vendored already");
    CHECK(os_remove_tree(nested_copy));

    // json at its tag with other files, a tag that moved, or a mirror's:
    // its copy is replaced, said with the old copy's checksum, as its tag
    // is the line's; then the same back.
    String moved_line = string_printf(&a, "json file://m/json v0.1.0 " STR_FMT "\n", STR_ARG(json_2));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n" STR_FMT "%s", STR_ARG(moved_line), utf8_line)));
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a, "vendored json v0.1.0 (was " STR_FMT ")\nutf8 v1.2.0 is vendored "
                                                "already",
                                            STR_ARG(json_1))));
    CHECK(os_write_file(lock, lock_1));
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a, "vendored json v0.1.0 (was " STR_FMT ")\nutf8 v1.2.0 is vendored "
                                                "already",
                                            STR_ARG(json_2))));

    // A tree the cache lacks is to be fetched first. A link at its name
    // (on Windows a junction), or a file, put there by hand, is said as a
    // build says it, since rig fetch would only refuse it. Nothing is
    // written.
    String missing = str("sha256-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    String missing_tree = cache_tree_path(&a, cache, missing);
    String missing_line = string_printf(&a, "linked file://m/linked v1.0.0 " STR_FMT "\n", STR_ARG(missing));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n%s" STR_FMT "%s", json_line_1, STR_ARG(missing_line),
                                            utf8_line)));
    CHECK_STR(vendor_said(&a, project),
              "status 1: 'linked' (v1.0.0) isn't in the cache; run rig fetch, then rig vendor");
    CHECK(make_directory_link(&a, missing_tree, root));
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a,
                                            "status 1: 'linked' (v1.0.0) is a link in the cache, at " STR_FMT
                                            "; delete it and run rig fetch",
                                            STR_ARG(missing_tree))));
    CHECK(os_remove_tree(missing_tree));
    CHECK(os_write_file(missing_tree, str("a file\n")));
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a,
                                            "status 1: 'linked' (v1.0.0) isn't a directory in the cache, at " STR_FMT
                                            "; delete it and run rig fetch",
                                            STR_ARG(missing_tree))));
    CHECK(os_remove_tree(missing_tree));
    CHECK_STR(names_in(&a, modules), "json utf8");

    // A failure after a copy made in the same run leaves that copy: json's
    // made, then utf8's, changed once written, refused as it's hashed back,
    // with nothing of it left.
    CHECK(os_write_file(lock, lock_1));
    CHECK(os_remove_tree(modules));
    unsigned long long pid = (unsigned long long)os_process_id();
    vendor_changed = path_join(&a, modules, string_printf(&a, ".utf8.partial-%llu", pid));
    vendor_install_after_write = vendor_file_changed;
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a,
                                            "vendored json v0.1.0\nstatus 1: 'utf8' (v1.2.0): what was written has "
                                            "the checksum " STR_FMT ", not " STR_FMT,
                                            STR_ARG(changed), STR_ARG(utf8))));
    vendor_install_after_write = nullptr;
    CHECK_STR(names_in(&a, modules), "json");
    CHECK_STR(names_in(&a, json), ".rig-vendor module.rig");
    CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "json :: 1;\n");
    CHECK_STR(vendor_said(&a, project), "json v0.1.0 is vendored already\nvendored utf8 v1.2.0");

    // json moved to v0.2.0, its copy to be replaced. When the new copy's
    // files are changed once written, or its marker can't be written, or
    // it can't be renamed into place, the old one is left or put back, byte
    // for byte, and nothing else is left.
#ifdef _WIN32
    const u32 GONE = ERROR_FILE_NOT_FOUND, THERE = ERROR_ALREADY_EXISTS;
#else
    const u32 GONE = ENOENT, THERE = EEXIST;
#endif
    String old_marker = {};
    CHECK(os_read_file(&a, path_join(&a, json, str(".rig-vendor")), &old_marker));
    CHECK(os_write_file(lock, string_printf(&a, "rig.lock 1\n%s%s", json_line_2, utf8_line)));
    vendor_changed = path_join(&a, modules, string_printf(&a, ".json.partial-%llu", pid));
    vendor_install_after_write = vendor_file_changed;
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a,
                                            "status 1: 'json' (v0.2.0): what was written has the checksum " STR_FMT
                                            ", not " STR_FMT,
                                            STR_ARG(changed), STR_ARG(json_2))));
    CHECK_STR(names_in(&a, modules), "json utf8");
    CHECK_STR(names_in(&a, json), ".rig-vendor module.rig");
    CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "json :: 1;\n");
    CHECK_STR(file_text(&a, path_join(&a, json, str(".rig-vendor"))), string_cstr(&a, old_marker));
#ifdef _WIN32
    const u32 DIRECTORY = ERROR_ACCESS_DENIED;
#else
    const u32 DIRECTORY = EISDIR;
#endif
    vendor_install_after_write = vendor_marker_in_the_way;
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a, "status 1: 'json' (v0.2.0): cannot write '" STR_FMT "': %s",
                                            STR_ARG(path_join(&a, vendor_changed, str(".rig-vendor"))),
                                            reason(&a, DIRECTORY))));
    vendor_install_after_write = nullptr;
    CHECK_STR(names_in(&a, modules), "json utf8");
    CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "json :: 1;\n");
    vendor_install_before_rename = vendor_partial_gone;
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a, "status 1: 'json' (v0.2.0): cannot write '" STR_FMT "': %s",
                                            STR_ARG(json), reason(&a, GONE))));
    vendor_install_before_rename = nullptr;
    CHECK_STR(names_in(&a, modules), "json utf8");
    CHECK_STR(names_in(&a, json), ".rig-vendor module.rig");
    CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "json :: 1;\n");
    CHECK_STR(file_text(&a, path_join(&a, json, str(".rig-vendor"))), string_cstr(&a, old_marker));

    // When the old one can't be put back either, it's left under its
    // hidden name, which is said.
    vendor_old = path_join(&a, modules, string_printf(&a, ".json.old-%llu", (unsigned long long)os_process_id()));
    vendor_install_before_rename = vendor_file_in_the_way;
    CHECK_STR(vendor_said(&a, project),
              string_cstr(&a, string_printf(&a,
                                            "status 1: 'json' (v0.2.0): cannot write '" STR_FMT "': %s; the old "
                                            "copy is at '" STR_FMT "': move it back to modules/json",
                                            STR_ARG(json), reason(&a, THERE), STR_ARG(vendor_old))));
    vendor_install_before_rename = nullptr;
    CHECK_STR(names_in(&a, modules),
              string_cstr(&a, string_printf(&a, ".json.old-%llu json utf8", (unsigned long long)os_process_id())));
    CHECK_STR(file_text(&a, json), "in the way\n");
    CHECK_STR(file_text(&a, path_join(&a, vendor_old, str("module.rig"))), "json :: 1;\n");
    CHECK(os_remove_tree(json));
    CHECK(os_rename_directory(vendor_old, json));

    // When the new copy is in place but the old one can't be removed, the
    // line is said as done, then that, with status 1, and the lines after
    // it (utf8's copy, gone, to be made again) are left undone. Not run as
    // root on Linux, whom a mode doesn't stop.
    bool keeps = true;
#ifndef _WIN32
    keeps = geteuid() != 0;
    const u32 KEPT = EACCES;
#else
    const u32 KEPT = ERROR_SHARING_VIOLATION;
#endif
    if (keeps) {
        CHECK(os_remove_tree(utf8_copy));
        vendor_install_before_rename = vendor_old_kept;
        const char *said = vendor_said(&a, project);
        vendor_install_before_rename = nullptr;
#ifdef _WIN32
        CloseHandle(vendor_held);
        vendor_held = INVALID_HANDLE_VALUE;
#else
        chmod(string_cstr(&a, vendor_old), 0755);
#endif
        CHECK_STR(said, string_cstr(&a, string_printf(&a,
                                                      "vendored json v0.2.0 (was v0.1.0)\nstatus 1: cannot remove '" STR_FMT
                                                      "': %s; delete it",
                                                      STR_ARG(vendor_old), reason(&a, KEPT))));
        CHECK_STR(names_in(&a, modules),
                  string_cstr(&a, string_printf(&a, ".json.old-%llu json", (unsigned long long)os_process_id())));
        CHECK_STR(file_text(&a, path_join(&a, json, str("module.rig"))), "json :: 2;\n");
        CHECK(os_remove_tree(vendor_old));
        CHECK_STR(vendor_said(&a, project), "json v0.2.0 is vendored already\nvendored utf8 v1.2.0");
        CHECK_STR(names_in(&a, modules), "json utf8");
    }

    variable_restore(&a, rig_cache);
    arena_free(&a);
}
