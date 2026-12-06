// compiler_module.cpp: the Compiler module's procedures (see
// compiler_module.h).
//
// Each is a function of this file, found by the name the call's procedure
// has in the source (Build_Procedure), and given the call's arguments: the
// addresses of the structs and strings in the interpreter's memory, read and
// written in place. A string's bytes are read straight from where its data
// points, as C reads a string passed to it at compile time. Null data with
// a count above zero, as a zeroed string or view whose count was set
// afterwards has, is refused (build_string_at, build_strings_at); other
// data that isn't memory the compiler may read crashes the compiler, as
// there.

#include "compiler_module.h"
#include "load.h"
#include "os.h"

// Where module.rig's fields lie (compiler_module.h): a Workspace's id, and
// a Build_Options' four fields. A string's count and data, and a view's,
// are at VIEW_COUNT_OFFSET and VIEW_DATA_OFFSET within it (types.h).
static const u64 WORKSPACE_ID_OFFSET = 0;
static const u64 OPTIONS_OUTPUT_NAME_OFFSET = 0;
static const u64 OPTIONS_OPTIMIZE_OFFSET = 16;
static const u64 OPTIONS_BOUNDS_CHECKS_OFFSET = 17;
static const u64 OPTIONS_DYNAMIC_OFFSET = 24;

// The bytes of a string, its count and its data's address, as a []string
// lays its elements one after another.
static const u64 STRING_SIZE = 16;

void build_state_free(Build_State *s) {
    for (s64 i = 0; i < s->workspaces.count; i++) array_free(&s->workspaces[i].files);
    array_free(&s->workspaces);
    arena_free(&s->arena);
}

// The s64 at `address` in the interpreter's memory, and one written there:
// little-endian, as both of Rig's targets are, at any alignment.
static s64 build_read_s64(u64 address) {
    s64 x;
    memcpy(&x, (const void *)(uintptr_t)address, sizeof x);
    return x;
}

static void build_write_s64(u64 address, s64 x) {
    memcpy((void *)(uintptr_t)address, &x, sizeof x);
}

// The failure of `procedure` given `what`, a string or a view that can't
// be read: "'set_build_options' was given a string with a negative count".
static String build_given(Arena *a, String procedure, const char *what) {
    return string_printf(a, "'" STR_FMT "' was given %s", STR_ARG(procedure), what);
}

// The string whose 16 bytes are at `address`, as `procedure` was given it,
// into *out, pointing at its bytes, uncopied. Returns the failure, {} when
// there's none: a count below zero, which no string's can be, or a count
// above zero with null data, which has no bytes to read, as a zeroed
// string whose count was set afterwards has.
static String build_string_at(Arena *a, String procedure, u64 address, String *out) {
    s64 count = build_read_s64(address + VIEW_COUNT_OFFSET);
    u64 data = (u64)build_read_s64(address + VIEW_DATA_OFFSET);
    if (count < 0) return build_given(a, procedure, "a string with a negative count");
    if (count > 0 && !data) return build_given(a, procedure, "a string with a count but no data");
    *out = {(const u8 *)(uintptr_t)data, count};
    return {};
}

// The string `s` written into the 16 bytes at `address`.
static void build_write_string(u64 address, String s) {
    build_write_s64(address + VIEW_COUNT_OFFSET, s.count);
    build_write_s64(address + VIEW_DATA_OFFSET, (s64)(uintptr_t)s.data);
}

// The []string whose 16 bytes are at `address`, as `procedure` was given
// it, copied into *out: a view in the state's arena, never grown or freed,
// of copies of its strings, so the program may change or free its own
// afterwards. Returns the failure, {} when there's none: a view whose count
// is below zero, which no view's can be, or above zero with null data, as
// a zeroed view whose count was set afterwards has; then, string by
// string, one build_string_at refuses, or one that's empty, which names no
// library, as --dynamic "" is a usage error. Nothing is copied unless
// every string passes, so a refused call leaves *out as it was. The view's
// elements are strings one after another, 16 bytes each, read as data
// points at them, as a string's bytes are.
static String build_strings_at(Build_State *s, u64 address, String procedure, Arena *a, Array<String> *out) {
    s64 count = build_read_s64(address + VIEW_COUNT_OFFSET);
    u64 data = (u64)build_read_s64(address + VIEW_DATA_OFFSET);
    if (count < 0) return build_given(a, procedure, "a view with a negative count");
    if (count > 0 && !data) return build_given(a, procedure, "a view with a count but no data");
    for (s64 i = 0; i < count; i++) {
        String name = {};
        String message = build_string_at(a, procedure, data + (u64)i * STRING_SIZE, &name);
        if (message.count) return message;
        if (name.count == 0) return string_printf(a, "a dynamic name can't be empty");
    }
    Array<String> names = {};
    if (count) names = {arena_new_array<String>(&s->arena, count), count, count};
    for (s64 i = 0; i < count; i++) {
        String name = {};
        build_string_at(a, procedure, data + (u64)i * STRING_SIZE, &name);
        names[i] = string_copy(&s->arena, name);
    }
    *out = names;
    return {};
}

// The strings `names` written into the 16 bytes at `address`, as a
// []string: a view of fresh copies in the state's arena, the strings laid
// out 16 bytes each, aligned to 8, and each one's bytes copied too, so the
// program writing into either changes nothing kept here. An empty list is
// count 0 and data null, as a zeroed view is.
static void build_write_strings(Build_State *s, u64 address, Array<String> names) {
    u8 *elements = nullptr;
    if (names.count) elements = (u8 *)arena_alloc(&s->arena, (u64)names.count * STRING_SIZE, 8);
    for (s64 i = 0; i < names.count; i++) {
        build_write_string((u64)(uintptr_t)elements + (u64)i * STRING_SIZE, string_copy(&s->arena, names[i]));
    }
    build_write_s64(address + VIEW_COUNT_OFFSET, names.count);
    build_write_s64(address + VIEW_DATA_OFFSET, (s64)(uintptr_t)elements);
}

// The workspace whose Workspace is at `address`; null, with the failure in
// *message, when there's none of its id (a Workspace zeroed, or made up).
static Build_Workspace *build_workspace_at(Build_State *s, u64 address, Arena *a, String *message) {
    s64 id = build_read_s64(address + WORKSPACE_ID_OFFSET);
    if (id < 1 || id > s->workspaces.count) {
        *message = string_printf(a, "there's no workspace with id %lld", (long long)id);
        return nullptr;
    }
    return &s->workspaces[id - 1];
}

// create_workspace :: (name: string) -> Workspace: args are the result's
// address, then the name's. Only a build program makes workspaces: a
// program with main is one a build program builds, never both. Names are
// compared byte for byte, "" among them.
static String build_create_workspace(Build_State *s, String procedure, Array<u64> args, Position at, Arena *a) {
    if (!s->is_build_program) return string_printf(a, "a program with 'main' can't create workspaces");
    String name = {};
    String message = build_string_at(a, procedure, args[1], &name);
    if (message.count) return message;
    for (s64 i = 0; i < s->workspaces.count; i++) {
        if (string_eq(s->workspaces[i].name, name)) {
            // load_shown_name: a zero byte would end the message.
            return string_printf(a, "there's already a workspace '" STR_FMT "'",
                                 STR_ARG(load_shown_name(a, name)));
        }
    }
    Build_Workspace w = {};
    w.name = string_copy(&s->arena, name);
    w.made_at = at;
    w.bounds_checks = true;
    array_add(&s->workspaces, w);
    build_write_s64(args[0] + WORKSPACE_ID_OFFSET, s->workspaces.count);
    return {};
}

// get_build_options :: (w: Workspace) -> Build_Options: args are the
// result's address, then w's. The output name and the dynamic names given
// are copies of the workspace's, in the state's arena (build_write_strings
// copies the view and each name), so the program writing into their bytes,
// or into the view's elements, changes nothing kept here.
static String build_get_build_options(Build_State *s, String, Array<u64> args, Position, Arena *a) {
    String message = {};
    Build_Workspace *w = build_workspace_at(s, args[1], a, &message);
    if (!w) return message;
    build_write_string(args[0] + OPTIONS_OUTPUT_NAME_OFFSET, string_copy(&s->arena, w->output_name));
    *(u8 *)(uintptr_t)(args[0] + OPTIONS_OPTIMIZE_OFFSET) = w->optimize ? 1 : 0;
    *(u8 *)(uintptr_t)(args[0] + OPTIONS_BOUNDS_CHECKS_OFFSET) = w->bounds_checks ? 1 : 0;
    build_write_strings(s, args[0] + OPTIONS_DYNAMIC_OFFSET, w->dynamic);
    return {};
}

// set_build_options :: (w: Workspace, options: Build_Options): args are w's
// address, then the options'. An output name ending in .rig is refused, as
// rig build's -o refuses one: it's a mistake for the source's name, which
// the linker would overwrite. So is one that names a directory, its last
// name none, "." or "..", or on Windows only dots and spaces, a dot among
// them (path_names_directory: "bin/"), as -o's is: it names no file to
// write the program to. So is one holding a zero byte, which -o can't be
// given: the system would take the name as ending there, and "main.rig\0"
// would be main.rig. A bool is any byte but 0 (ir.h's "Memory"). The
// dynamic names are read after the output's checks (build_strings_at): a
// view or a name with a negative count, or a count but no data, or an
// empty name, is refused too.
// Whether a name is a library's is known only once the workspace's program
// has checked, so the driver judges that, as it does --dynamic's words; a
// name holding a zero byte reaches no system call, and simply names no
// library. Everything is checked before anything is assigned, so a call
// that's refused changes nothing, and each call's names replace the ones
// before.
static String build_set_build_options(Build_State *s, String procedure, Array<u64> args, Position, Arena *a) {
    String message = {};
    Build_Workspace *w = build_workspace_at(s, args[0], a, &message);
    if (!w) return message;
    String output = {};
    message = build_string_at(a, procedure, args[1] + OPTIONS_OUTPUT_NAME_OFFSET, &output);
    if (message.count) return message;
    if (output.count && memchr(output.data, 0, (size_t)output.count)) {
        return string_printf(a, "an output name can't contain a zero byte");
    }
    if (is_rig_file(output)) {
        return string_printf(a, "the output '" STR_FMT "' ends in .rig; is it the source file?",
                             STR_ARG(load_shown_name(a, output)));
    }
    if (output.count && path_names_directory(output, HOST_IS_WINDOWS)) {
        return string_printf(a, "the output '" STR_FMT "' names a directory, not a file",
                             STR_ARG(load_shown_name(a, output)));
    }
    Array<String> dynamic = {};
    message = build_strings_at(s, args[1] + OPTIONS_DYNAMIC_OFFSET, procedure, a, &dynamic);
    if (message.count) return message;
    w->output_name = string_copy(&s->arena, output);
    w->optimize = *(const u8 *)(uintptr_t)(args[1] + OPTIONS_OPTIMIZE_OFFSET) != 0;
    w->bounds_checks = *(const u8 *)(uintptr_t)(args[1] + OPTIONS_BOUNDS_CHECKS_OFFSET) != 0;
    w->dynamic = dynamic;
    return {};
}

// add_build_file :: (w: Workspace, path: string): args are w's address,
// then the path's. As a #load's path: a .rig file's (asked first, so a
// notes.txt is that error whether it's there or not), relative to the
// build program's directory (load_path, from its main file's path), and
// there when it's added. A zero byte would end the path the system is
// given, so a path holding one names no file. The messages name the path
// as given.
static String build_add_build_file(Build_State *s, String procedure, Array<u64> args, Position, Arena *a) {
    String message = {};
    Build_Workspace *w = build_workspace_at(s, args[0], a, &message);
    if (!w) return message;
    String path = {};
    message = build_string_at(a, procedure, args[1], &path);
    if (message.count) return message;
    if (!is_rig_file(path)) {
        return string_printf(a, "'" STR_FMT "' isn't a .rig file", STR_ARG(load_shown_name(a, path)));
    }
    // load.cpp's HOST_IS_WINDOWS: the files are the host's.
    String resolved = load_path(&s->arena, s->program_path, path, HOST_IS_WINDOWS);
    if (memchr(path.data, 0, (size_t)path.count) || !os_file_exists(resolved)) {
        return string_printf(a, "there's no file '" STR_FMT "'", STR_ARG(load_shown_name(a, path)));
    }
    array_add(&w->files, resolved);
    return {};
}

// A procedure of the module: its name in module.rig, its parameters in the
// IR, every one an address (the hidden result pointer counted), and the
// function doing it, which is given the name for its messages.
struct Build_Procedure {
    const char *name;
    s64 params;
    String (*call)(Build_State *s, String procedure, Array<u64> args, Position at, Arena *a);
};

static const Build_Procedure BUILD_PROCEDURES[] = {
    {"create_workspace", 2, build_create_workspace},
    {"get_build_options", 2, build_get_build_options},
    {"set_build_options", 2, build_set_build_options},
    {"add_build_file", 2, build_add_build_file},
};

// The procedure is found by its Rig name, its C name (ir_c_name), not its
// symbol, which is its module's: Compiler.create_workspace (spec 10.7). A
// declaration whose IR differs from what the function reads (another count
// of parameters, one that isn't an address, a result) is refused before
// anything is read, rather than read as what it isn't. Only rig's own
// modules declare #compiler procedures, and module.rig is written to match,
// so either failure means a module and the compiler disagree.
String compiler_module_call(void *context, Ir_Proc *proc, Array<u64> args, u64 *results, Position at, Arena *a) {
    (void)results;  // none of the module's procedures gives a scalar result
    Build_State *s = (Build_State *)context;
    String name = ir_c_name(proc);
    const Build_Procedure *known = nullptr;
    for (s64 i = 0; i < (s64)(sizeof BUILD_PROCEDURES / sizeof BUILD_PROCEDURES[0]) && !known; i++) {
        if (string_eq(name, str(BUILD_PROCEDURES[i].name))) known = &BUILD_PROCEDURES[i];
    }
    if (!known) return string_printf(a, "the compiler has no procedure '" STR_FMT "'", STR_ARG(name));
    bool matches = proc->params.count == known->params && proc->results.count == 0;
    for (s64 i = 0; matches && i < proc->params.count; i++) matches = proc->params[i].type == IR_PTR;
    if (!matches) {
        return string_printf(a, "'" STR_FMT "' isn't declared as the compiler implements it", STR_ARG(name));
    }
    RIG_ASSERT(args.count == known->params);
    return known->call(s, str(known->name), args, at, a);
}
