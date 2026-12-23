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

bool macos_sdk(Arena *a, String *path, String *version, String *error, String *said_alone) {
    (void)a;  // what's kept outlives any arena: it's made once, below
    // Asked once: xcrun takes a moment, and the answer can't change while
    // rig runs. The strings are copied out of `a` into memory kept for it.
    static bool asked = false, found = false;
    static String sdk_path = {}, sdk_version = {}, failure = {}, failure_said = {};
    if (!asked) {
        asked = true;
        Arena scratch = arena_make();
        String p = {}, v = {}, said = {};
        found = xcrun(&scratch, "--show-sdk-path", &p, &said) && xcrun(&scratch, "--show-sdk-version", &v, &said);
        // The two answers, or the message and what xcrun said, in one block.
        String first = found ? p : macos_sdk_message(&scratch, said);
        String second = found ? v : macos_sdk_said(said);
        String kept = string_printf(&scratch, STR_FMT "\n" STR_FMT, STR_ARG(first), STR_ARG(second));
        u8 *bytes = (u8 *)malloc(kept.count ? (size_t)kept.count : 1);
        memcpy(bytes, kept.data, (size_t)kept.count);
        (found ? sdk_path : failure) = {bytes, first.count};
        (found ? sdk_version : failure_said) = {bytes + first.count + 1, second.count};
        arena_free(&scratch);
    }
    if (!found) {
        *error = failure;
        if (said_alone) *said_alone = failure_said;
        return false;
    }
    *path = sdk_path;
    *version = sdk_version;
    return true;
}

// Gathers the debug information of `program`, just linked, into its .dSYM
// (link_dsym_path): the linker leaves it in the object files, naming them in
// the program, and Apple's dsymutil copies it from there, so that a debugger
// needs neither .build nor the --link files. dsymutil comes with the Command
// Line Tools, as the SDK does. Both paths are given absolute, since a name
// starting with '-' would be an option of its own. A .dSYM already there is
// written over. What dsymutil warns of, a linked file with no debug
// information, is no fault of the program's, and isn't said. False with
// `error` set, as rig's own, when it can't be run or written.
static bool write_dsym(Arena *a, String program, String *error) {
    String dsym = link_dsym_path(a, program);
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/xcrun"));
    array_add(&argv, str("dsymutil"));
    array_add(&argv, os_absolute_path(a, program));
    array_add(&argv, str("-o"));
    array_add(&argv, os_absolute_path(a, dsym));
    Process_Result r = {};
    bool ran = os_run(a, argv, &r);
    array_free(&argv);
    if (ran && r.exit_code == 0) return true;
    String said = !ran ? os_error_message(a) : r.err.count ? r.err : r.out;
    String prefix = str("error: ");
    if (said.count > prefix.count && string_eq(string_slice(said, 0, prefix.count), prefix)) {
        said = string_slice(said, prefix.count, said.count - prefix.count);
    }
    while (said.count && said.data[said.count - 1] == '\n') said.count--;
    *error = string_printf(a, "rig: error: couldn't write '" STR_FMT "': " STR_FMT, STR_ARG(dsym), STR_ARG(said));
    return false;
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
    return ok && write_dsym(a, output, error);
}
