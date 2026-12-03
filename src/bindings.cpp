// bindings.cpp: rig bindings (spec 10.10, bindings.h): its command line,
// and the command, which checks what it was given, then loads libclang and
// reads the header with it into the C model (bindings_clang.cpp).

#include "bindings.h"
#include "diag.h"
#include "load.h"  // load_shown_name, load_program
#include "os.h"
#include "types.h"  // type_from_name

bool bindings_parse_command(Arena *a, Array<String> words, Bindings_Command *command) {
    *command = {};
    bool have_header = false, have_output = false, have_library = false, have_options = false;
    s64 i = 0;
    for (; i < words.count; i++) {
        String word = words[i];
        if (string_eq(word, str("--"))) break;
        // An option with its value: the word after it, whatever it is,
        // but not missing nor empty, and the option given once.
        String *value = nullptr;
        bool *given = nullptr;
        if (string_eq(word, str("-o"))) {
            value = &command->output;
            given = &have_output;
        } else if (string_eq(word, str("--library"))) {
            value = &command->library;
            given = &have_library;
        } else if (string_eq(word, str("--options"))) {
            value = &command->options;
            given = &have_options;
        }
        if (value) {
            if (*given || i + 1 >= words.count || words[i + 1].count == 0) return false;
            *value = words[++i];
            *given = true;
        } else if (word.count > 0 && word.data[0] == '-') {
            return false;  // an option rig bindings hasn't got: clang's go after --
        } else if (!have_header) {
            command->header = word;
            have_header = true;
        } else {
            return false;  // a second header
        }
    }
    if (!have_header || !have_output || !have_library) return false;
    // Every word after the first --, in an array of the arena's.
    s64 first = i + 1, count = first < words.count ? words.count - first : 0;
    command->clang_args = {arena_new_array<String>(a, count ? count : 1), count, count};
    for (s64 k = 0; k < count; k++) command->clang_args.data[k] = words[first + k];
    return true;
}

// Whether `name` is an identifier (spec 2.5): ASCII letters, digits and
// '_', not starting with a digit. The lexer's own tests of each byte
// (lexer.cpp's, which the unity build has before this file).
static bool bindings_is_identifier(String name) {
    if (name.count == 0 || is_digit(name.data[0])) return false;
    for (s64 i = 0; i < name.count; i++) {
        if (!is_letter(name.data[i]) && !is_digit(name.data[i])) return false;
    }
    return true;
}

// Whether `name` is one of Rig's keywords, the lexer's (lexer.cpp's
// KEYWORDS).
static bool bindings_is_keyword(String name) {
    for (const Keyword &k : KEYWORDS) {
        if (string_eq(name, str(k.text))) return true;
    }
    return false;
}

// Whether `name` is predeclared (spec 2.5) beside Rig's own types: OS,
// Operating_System and the resizable arrays' procedures, which no
// top-level declaration may take (checker.cpp's predeclared_meaning, which
// the unity build has before this file), and size_of and type_info, which a
// call of either parses as Rig's own (parser.cpp), whatever is declared so.
static bool bindings_is_predeclared(String name) {
    return predeclared_meaning(name) || string_eq(name, str("size_of")) || string_eq(name, str("type_info"));
}

Array<String> preload_public_names(Arena *a) {
    Diagnostics d = {};
    Project none = {};
    Load_Options options = {};
    options.project = &none;
    Ast_File *tree = load_program(a, &d, str("bindings.rig"), str(""), &options);
    Array<String> names = {};
    if (!tree->load_failure.count && tree->preload_scope >= 0) names = ast_public_names(tree, tree->preload_scope, a);
    diag_free(&d);
    return names;
}

// Why --library's `name` can't name the library the bindings call, or {}
// when it can, in the arena; `preload_names` are Preload's public names
// (preload_public_names). The program that loads the bindings declares the
// name, as `NAME :: #library "lib/raylib";` (spec 7.6), and every `#foreign
// NAME` of the bindings names it: so it must be an identifier, and one Rig
// doesn't keep for itself, which a program can't declare or would mean
// another thing by: a keyword, one of Rig's own types (types.cpp's names,
// float included), another predeclared name, or one of Preload's, which
// every program sees; nor libc, the C library's name, which Preload's own
// foreign procedures use (spec 7.6); nor main, which the program declares
// as its entry point (spec 7.4), nor one starting with __rig_, the prefix
// of the procedures the compiler adds (spec 10.5).
static String bindings_library_problem(Arena *a, String name, Array<String> preload_names) {
    const char *after = "it's the name of the library the bindings call, as in --library raylib";
    if (!bindings_is_identifier(name)) {
        return string_printf(a, "--library '" STR_FMT "' isn't a name; %s", STR_ARG(load_shown_name(a, name)), after);
    }
    if (bindings_is_keyword(name)) {
        return string_printf(a, "--library " STR_FMT " is a Rig keyword; %s", STR_ARG(name), after);
    }
    if (type_from_name(name)) {
        return string_printf(a, "--library " STR_FMT " is Rig's own type; %s", STR_ARG(name), after);
    }
    if (bindings_is_predeclared(name)) {
        return string_printf(a, "--library " STR_FMT " is predeclared in Rig; %s", STR_ARG(name), after);
    }
    for (s64 i = 0; i < preload_names.count; i++) {
        if (string_eq(name, preload_names[i])) {
            return string_printf(a, "--library " STR_FMT " is declared by Preload; %s", STR_ARG(name), after);
        }
    }
    if (string_eq(name, str("libc"))) {
        return string_printf(a, "--library libc is the C library's name; %s", after);
    }
    if (string_eq(name, str("main"))) {
        return string_printf(a, "--library main is where a Rig program starts; %s", after);
    }
    if (name.count >= 6 && string_eq(string_slice(name, 0, 6), str("__rig_"))) {
        return string_printf(a, "--library " STR_FMT " starts with __rig_, as the compiler's own names do; %s",
                             STR_ARG(name), after);
    }
    return {};
}

int command_bindings(Arena *a, Array<String> words, void (*print_usage)()) {
    Bindings_Command command = {};
    if (!bindings_parse_command(a, words, &command)) {
        print_usage();
        return 2;
    }
    // The output is written over: one that doesn't end in .rig may be the
    // header itself, given twice by mistake.
    if (!is_rig_file(command.output)) {
        fprintf(stderr, "rig: error: the output '" STR_FMT "' doesn't end in .rig\n", STR_ARG(command.output));
        return 1;
    }
    String problem = bindings_library_problem(a, command.library, preload_public_names(a));
    if (problem.count) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(problem));
        return 1;
    }
    // Opened, not read: clang reads it. os_file_readable says why a file
    // can't be read as os_read_file does, a directory's included, as rig
    // build says it of its --link files.
    if (!os_file_readable(command.header)) {
        fprintf(stderr, "rig: error: cannot read '" STR_FMT "': " STR_FMT "\n", STR_ARG(command.header),
                STR_ARG(os_error_message(a)));
        return 1;
    }
    String options_text = {};
    if (command.options.count && !os_read_file(a, command.options, &options_text)) {
        fprintf(stderr, "rig: error: cannot read '" STR_FMT "': " STR_FMT "\n", STR_ARG(command.options),
                STR_ARG(os_error_message(a)));
        return 1;
    }
    // libclang last: every mistake of the command line and its files is
    // said first, with or without it.
    Clang_Api api = {};
    String error = {};
    if (!clang_api_load(a, libclang_path(a), &api, &error)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    // clang's own errors, as it prints them, then what they mean.
    Bindings bindings = {};
    String clang_errors = {};
    if (!bindings_read_header(a, &api, command.header, command.clang_args, clang_resource_dir(a), &bindings,
                              &clang_errors, &error)) {
        fprintf(stderr, STR_FMT "rig: error: " STR_FMT "\n", STR_ARG(clang_errors), STR_ARG(error));
        return 1;
    }
    fprintf(stderr, "rig: error: rig bindings read %lld declarations from " STR_FMT " but can't write them yet\n",
            (long long)bindings.decls.count, STR_ARG(bindings.header_name));
    return 1;
}
