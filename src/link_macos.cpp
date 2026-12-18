// link_macos.cpp: link_executable on macOS, with the ld64.lld beside rig,
// against the SDK of Apple's Command Line Tools and libSystem (see link.h).

#include "link.h"

// xcrun's output for one of its questions, its trailing newline gone; false
// with `said` what it wrote instead when it fails, or can't be run.
static bool xcrun(Arena *a, const char *question, String *answer, String *said) {
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/xcrun"));
    array_add(&argv, str(question));
    Process_Result r = {};
    bool ran = os_run(a, argv, &r);
    array_free(&argv);
    if (!ran) {
        *said = os_error_message(a);
        return false;
    }
    String out = r.out;
    while (out.count && (out.data[out.count - 1] == '\n' || out.data[out.count - 1] == '\r')) out.count--;
    if (r.exit_code != 0 || out.count == 0) {
        *said = r.err.count ? r.err : r.out;
        return false;
    }
    *answer = out;
    return true;
}

bool macos_sdk(Arena *a, String *path, String *version, String *error) {
    (void)a;  // what's kept outlives any arena: it's made once, below
    // Asked once: xcrun takes a moment, and the answer can't change while
    // rig runs. The strings are copied out of `a` into memory kept for it.
    static bool asked = false, found = false;
    static String sdk_path = {}, sdk_version = {}, failure = {};
    if (!asked) {
        asked = true;
        Arena scratch = arena_make();
        String p = {}, v = {}, said = {};
        found = xcrun(&scratch, "--show-sdk-path", &p, &said) && xcrun(&scratch, "--show-sdk-version", &v, &said);
        String kept = found ? string_printf(&scratch, STR_FMT "\n" STR_FMT, STR_ARG(p), STR_ARG(v))
                            : macos_sdk_message(&scratch, said);
        u8 *bytes = (u8 *)malloc(kept.count ? (size_t)kept.count : 1);
        memcpy(bytes, kept.data, (size_t)kept.count);
        if (found) {
            sdk_path = {bytes, p.count};
            sdk_version = {bytes + p.count + 1, v.count};
        } else {
            failure = {bytes, kept.count};
        }
        arena_free(&scratch);
    }
    if (!found) {
        *error = failure;
        return false;
    }
    *path = sdk_path;
    *version = sdk_version;
    return true;
}

bool link_executable(Arena *a, Target t, Array<String> objects, Array<Link_Library> libraries, String objects_dir,
                     String output, String *error) {
    RIG_ASSERT(t == TARGET_MACOS_ARM64);  // no cross-linking yet
    (void)objects_dir;
    Array<String> files = macos_rig_files(a, os_executable_directory(a));
    if (!check_rig_files(a, files, "build.sh", error)) {
        array_free(&files);
        return false;
    }
    String sdk = {}, version = {};
    if (!macos_sdk(a, &sdk, &version, error)) {
        array_free(&files);
        return false;
    }
    Array<String> argv = link_command_macos(a, files, sdk, version, objects, libraries, output);
    array_free(&files);
    bool ok = run_linker(a, argv, error);
    array_free(&argv);
    return ok;
}
