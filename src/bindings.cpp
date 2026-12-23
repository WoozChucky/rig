// bindings.cpp: rig bindings (spec 10.10, bindings.h): its command line,
// and the command, which checks what it was given and reads the options
// file, then loads libclang, reads the header with it into the C model
// (bindings_clang.cpp), applies the options file to the model, and writes
// the model as Rig: the names it chooses, what it skips and why, and the
// file's text, written once it checks as Rig with C's layouts
// (bindings_check.cpp).

#include "bindings.h"
#include "diag.h"
#include "load.h"  // load_shown_name, load_program
#include "os.h"
#include "types.h"  // type_from_name
#include "version.h"  // build_stamp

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

static bool bindings_starts_with(String s, const char *prefix) {
    String p = str(prefix);
    return s.count >= p.count && string_eq(string_slice(s, 0, p.count), p);
}

// Why Rig keeps `name` for itself (rig_name_reserved), as a message says it
// after the name, or null when it doesn't: a keyword, one of Rig's own
// types (types.cpp's names, float included), another predeclared name, or
// one of `preload_names`, Preload's public names (preload_public_names),
// which every program sees.
static const char *bindings_reserved_why(String name, Array<String> preload_names) {
    if (bindings_is_keyword(name)) return "is a Rig keyword";
    if (type_from_name(name)) return "is Rig's own type";
    if (bindings_is_predeclared(name)) return "is predeclared in Rig";
    for (s64 i = 0; i < preload_names.count; i++) {
        if (string_eq(name, preload_names[i])) return "is declared by Preload";
    }
    return nullptr;
}

// Why a name a program would declare from the bindings, --library's or a
// Rig name the options file gives, can't be that name, as a message says it
// after the name, or null when it can: a name Rig keeps for itself, which a
// program can't declare or would mean another thing by
// (bindings_reserved_why); main, which the program declares as its entry
// point (spec 7.4); or one starting with __rig_, the prefix of the
// procedures the compiler adds (spec 10.5).
static const char *bindings_kept_why(String name, Array<String> preload_names) {
    if (const char *why = bindings_reserved_why(name, preload_names)) return why;
    if (string_eq(name, str("main"))) return "is where a Rig program starts";
    if (bindings_starts_with(name, "__rig_")) return "starts with __rig_, as the compiler's own names do";
    return nullptr;
}

// Why --library's `name` can't name the library the bindings call, or {}
// when it can, in the arena; `preload_names` are Preload's public names
// (preload_public_names). The program that loads the bindings declares the
// name, as `NAME :: #library "lib/raylib";` (spec 7.6), and every `#foreign
// NAME` of the bindings names it: so it must be an identifier, and one a
// program can declare (bindings_kept_why); nor libc, the C library's name,
// which Preload's own foreign procedures use (spec 7.6).
static String bindings_library_problem(Arena *a, String name, Array<String> preload_names) {
    const char *after = "it's the name of the library the bindings call, as in --library raylib";
    if (!bindings_is_identifier(name)) {
        return string_printf(a, "--library '" STR_FMT "' isn't a name; %s", STR_ARG(load_shown_name(a, name)), after);
    }
    if (const char *why = bindings_kept_why(name, preload_names)) {
        return string_printf(a, "--library " STR_FMT " %s; %s", STR_ARG(name), why, after);
    }
    if (string_eq(name, str("libc"))) {
        return string_printf(a, "--library libc is the C library's name; %s", after);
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
    // Preload's names, read once: --library's, the options file's renames
    // and the bindings' names may be none of them.
    Array<String> preload = preload_public_names(a);
    String problem = bindings_library_problem(a, command.library, preload);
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
    // The options file's own mistakes, which need no header, are said
    // before the header is read; what it names, once it is.
    Array<Bindings_Option> options = {};
    String error = {};
    if (command.options.count &&
        !bindings_read_options(a, command.options, options_text, preload, &options, &error)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    // libclang last: every mistake of the command line and its files is
    // said first, with or without it.
    Clang_Api api = {};
    if (!clang_api_load(a, libclang_path(a), &api, &error)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    // clang's own errors, as it prints them, then what they mean, and what
    // to install when the system's headers, which they may be about when the
    // header was read for macOS, aren't here.
    String sdk_said = {};
    bool sdk = clang_use_host_sdk(a, &sdk_said);
    Bindings bindings = {};
    String clang_errors = {};
    if (!bindings_read_header(a, &api, command.header, command.clang_args, clang_resource_dir(a), &bindings,
                              &clang_errors, &error)) {
        fprintf(stderr, STR_FMT "rig: error: " STR_FMT "\n", STR_ARG(clang_errors), STR_ARG(error));
        if (!sdk && clang_errors.count && bindings.symbol_prefix) {
            fprintf(stderr,
                    "rig: error: the C library's headers are in the macOS SDK, which rig didn't find; install "
                    "Apple's Command Line Tools with xcode-select --install (xcrun said: " STR_FMT ")\n",
                    STR_ARG(sdk_said));
        }
        return 1;
    }
    if (command.options.count && !bindings_apply_options(a, &bindings, command.options, options, &error)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    if (!bindings_name(a, &bindings, command.library, preload, &error)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    Bindings_Header header = {};
    header.library = command.library;
    if (command.options.count) header.options_name = path_last_name(command.options, HOST_IS_WINDOWS);
    header.version = build_stamp().version;
    header.clang_args = command.clang_args;
    String text = bindings_text(a, &bindings, &header);
    // Checked as Rig, then the options file's types' sizes and its layouts
    // against clang's, before anything is written: a binding whose layout
    // isn't C's is never written. A line for each options-file type of
    // another size than C's, or else for each struct whose layout differs,
    // each said as an error of its own.
    if (!bindings_check(a, &bindings, command.output, command.library, text, &error)) {
        for (s64 start = 0; start < error.count;) {
            s64 end = start;
            while (end < error.count && error.data[end] != '\n') end++;
            fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(string_slice(error, start, end - start)));
            start = end + 1;
        }
        return 1;
    }
    // Written whole beside the output, then renamed over it: a failure
    // leaves the old file as it was, never half of the new one. One of this
    // process's id can only be a killed rig's that had it.
    String partial = string_printf(a, STR_FMT ".tmp-%llu", STR_ARG(command.output),
                                   (unsigned long long)os_process_id());
    if (!os_write_file(partial, text) || !os_replace_file(partial, command.output)) {
        String message = os_error_message(a);
        os_remove_tree(partial);
        fprintf(stderr, "rig: error: cannot write '" STR_FMT "': " STR_FMT "\n", STR_ARG(command.output),
                STR_ARG(message));
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Names and skips (bindings_name, spec 10.10)
//
// In order: which record each anonymous member is in; which structs,
// unions and enums take their typedef's name; every declaration's Rig name;
// what Rig can't bind, by itself; which of a system header's types the
// header needs; what uses what is skipped; the names of fields, parameters
// and members; and last, two declarations that would have one name.

bool rig_name_reserved(String name, const Array<String> *preload_names) {
    return bindings_reserved_why(name, preload_names ? *preload_names : Array<String>{}) != nullptr;
}

static bool bindings_is_record(const Bind_Decl *d) {
    return d->kind == DECL_STRUCT || d->kind == DECL_UNION;
}

bool bindings_is_anonymous_member(const Bindings *b, const C_Field *f) {
    return !f->name.count && f->bit_width < 0 && f->type && f->type->kind == C_NAMED &&
           bindings_is_record(&b->decls.data[f->type->decl]);
}

// Whether field `f` is an anonymous member of a record with a name of its
// own, a top-level declaration too, as Microsoft's C has (struct tagInner;
// in a struct, windows.h's DUMMYSTRUCTNAME), whose fields are written in
// both places under the names the record's own naming gives them.
static bool bindings_is_shared_member(const Bindings *b, const C_Field *f) {
    return bindings_is_anonymous_member(b, f) && !b->decls.data[f->type->decl].anonymous_member;
}

// Whether `t` is C's void, itself or through typedefs (typedef void
// GLvoid;): a function returning it returns nothing.
static bool bindings_is_void(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    return !t || t->kind == C_VOID;
}

// A record named only by a field, `struct { int x; } pos;`, which is named
// after its record and the field (Anon_pos).
static bool bindings_named_by_field(const Bind_Decl *d) {
    return bindings_is_record(d) && d->parent >= 0 && d->parent_field.count;
}

// What the naming keeps beside the model, an entry per declaration.
struct Bindings_Namer {
    Arena *a;
    Bindings *b;
    Array<String> preload;   // Preload's public names
    Array<s32> container;    // an anonymous member's record; else -1
    Array<s32> merged;       // a struct, union or enum written under a typedef's name: that typedef; else -1
    Array<s32> merged_into;  // a typedef whose name a struct, union or enum takes: that one; else -1
    Array<bool> needed;      // a system header's declaration that the header's own declarations need
    Array<bool> fields_named; // a struct or union whose fields have their Rig names
    Array<s32> empty_inside;  // a struct or union: the empty one it holds (bindings_empty_inside), -1 for none, -2 unknown
};

// Whether a struct or union can't be named in Rig: no tag, no typedef that
// names it, no field it's named after, and not an anonymous member, written
// in its record. Only a typedef of a pointer to it or an array of it names
// it, or nothing does.
static bool bindings_unnameable(const Bindings_Namer *n, s32 i) {
    const Bind_Decl *d = &n->b->decls[i];
    return bindings_is_record(d) && !d->c_name.count && n->merged.data[i] < 0 && !d->anonymous_member &&
           !bindings_named_by_field(d);
}

// The record an anonymous member or a record named after its field is
// written in or after; -1 for any other.
static s32 bindings_enclosing(const Bindings_Namer *n, s32 i) {
    const Bind_Decl *d = &n->b->decls[i];
    if (d->anonymous_member) return n->container.data[i];
    if (bindings_named_by_field(d)) return d->parent;
    return -1;
}

// What a visit of a declaration's types calls for each declaration they
// name (C_NAMED), with its context.
typedef void (*Bindings_Visit)(void *context, s32 decl);

static void bindings_visit_type(const C_Type *t, Bindings_Visit visit, void *context) {
    if (!t) return;
    switch (t->kind) {
    case C_POINTER:
    case C_ARRAY:
        bindings_visit_type(t->element, visit, context);
        break;
    case C_FUNCTION:
        for (s64 k = 0; k < t->params.count; k++) bindings_visit_type(t->params.data[k].type, visit, context);
        bindings_visit_type(t->result, visit, context);
        break;
    case C_NAMED:
        visit(context, t->decl);
        break;
    default:
        break;
    }
}

static void bindings_visit_value(const C_Value *v, Bindings_Visit visit, void *context) {
    if (v->kind != VALUE_LITERAL) return;
    if (v->type_decl >= 0) visit(context, v->type_decl);
    for (s64 k = 0; k < v->elements.count; k++) bindings_visit_value(&v->elements.data[k], visit, context);
}

// Every declaration the text of `d` names: its fields' types (an anonymous
// member's record among them), what a typedef names, a function's
// parameters and result, a compound literal's struct. A field, parameter or
// result the options file gives a type is written with it, and names none
// of C's.
static void bindings_visit_decl(const Bind_Decl *d, Bindings_Visit visit, void *context) {
    switch (d->kind) {
    case DECL_STRUCT:
    case DECL_UNION:
        for (s64 k = 0; k < d->fields.count; k++) {
            if (!d->fields.data[k].type_option) bindings_visit_type(d->fields.data[k].type, visit, context);
        }
        break;
    case DECL_FUNCTION:
        if (!d->type) break;
        for (s64 k = 0; k < d->type->params.count; k++) {
            const C_Param *p = &d->type->params.data[k];
            if (!p->type_option) bindings_visit_type(p->type, visit, context);
        }
        if (!d->result_option) bindings_visit_type(d->type->result, visit, context);
        break;
    case DECL_TYPEDEF:
    case DECL_VARIABLE:
        bindings_visit_type(d->type, visit, context);
        break;
    case DECL_MACRO:
        if (!d->skip_reason.count) bindings_visit_value(&d->value, visit, context);
        break;
    case DECL_ENUM:
        break;
    }
}

// The anonymous members' records: each is the type of a field with no name.
static void bindings_find_containers(Bindings_Namer *n) {
    Bindings *b = n->b;
    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (!bindings_is_record(d)) continue;
        for (s64 k = 0; k < d->fields.count; k++) {
            const C_Field *f = &d->fields.data[k];
            if (bindings_is_anonymous_member(b, f) && !bindings_is_shared_member(b, f)) {
                n->container[f->type->decl] = i;
            }
        }
    }
}

// Counts a struct's, union's or enum's uses by its tag (struct Pair_s):
// the context is an array of counts, one per declaration.
static void bindings_count_tag_use(void *context, s32 decl) {
    ((s32 *)context)[decl]++;
}

// Spec 10.10: a struct, union or enum named by one typedef only, and never
// by its tag, takes the typedef's name (typedef struct Pair_s {...} Pair_t;
// is Pair_t), the typedef written as it; one with no tag takes its first
// typedef's name, whatever else names it. A use by its tag is any
// declaration's but the typedef's own naming of it: a field, a parameter, a
// pointer's target, another typedef's struct Pair_s *. One the options file
// renames to one name and its typedef to another keeps its own, the typedef
// an alias of it, so each rename is written.
static void bindings_find_merges(Bindings_Namer *n) {
    Bindings *b = n->b;
    s32 count = (s32)b->decls.count;
    s32 *tag_uses = arena_new_array<s32>(n->a, count ? count : 1);
    s32 *typedefs = arena_new_array<s32>(n->a, count ? count : 1);
    s32 *first = arena_new_array<s32>(n->a, count ? count : 1);
    for (s32 i = 0; i < count; i++) {
        tag_uses[i] = typedefs[i] = 0;
        first[i] = -1;
    }
    for (s32 i = 0; i < count; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (d->kind == DECL_TYPEDEF && d->type && d->type->kind == C_NAMED) {
            // Its own naming of the record isn't a use by the tag.
            s32 named = d->type->decl;
            if (b->decls[named].is_tag) {
                typedefs[named]++;
                if (first[named] < 0) first[named] = i;
            }
            continue;
        }
        bindings_visit_decl(d, bindings_count_tag_use, tag_uses);
    }
    for (s32 i = 0; i < count; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (!d->is_tag || d->anonymous_member || bindings_named_by_field(d) || first[i] < 0) continue;
        const Bind_Decl *t = &b->decls[first[i]];
        if (d->renamed.count && t->renamed.count && !string_eq(d->renamed, t->renamed)) continue;
        if (!d->c_name.count || (typedefs[i] == 1 && tag_uses[i] == 0)) {
            n->merged[i] = first[i];
            n->merged_into[first[i]] = i;
        }
    }
}

// Whether Rig keeps `name` for itself (rig_name_reserved), or, for a
// name that is also a top-level one (`top_level`), whether it's main, which
// the program that loads the bindings declares.
static bool bindings_name_kept(Bindings_Namer *n, String name, bool top_level) {
    return rig_name_reserved(name, &n->preload) || (top_level && string_eq(name, str("main")));
}

// `name` with a trailing _ when a top-level declaration can't have it
// (bindings_name_kept, spec 10.10).
static String bindings_top_name(Bindings_Namer *n, String name) {
    if (bindings_name_kept(n, name, true)) return string_printf(n->a, STR_FMT "_", STR_ARG(name));
    return name;
}

// Every declaration's Rig name and the name it's shown by (spec 10.10),
// and what isn't written as a declaration of its own: anonymous members, a
// record with no name, a typedef written as its record or as Rig's own type
// of its name.
static void bindings_choose_names(Bindings_Namer *n) {
    Bindings *b = n->b;
    s32 count = (s32)b->decls.count;
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *d = &b->decls[i];
        d->rig_name = {};
        d->left_out = false;
        d->outer = -1;
        for (s32 up = bindings_enclosing(n, i); up >= 0; up = bindings_enclosing(n, up)) d->outer = up;
        if (d->kind == DECL_TYPEDEF) continue;  // after the records, whose names they may be
        if (d->is_tag) {
            if (d->anonymous_member || bindings_unnameable(n, i)) {
                d->left_out = true;
            } else if (n->merged[i] >= 0) {
                // The options file's name for it, or for its typedef (one
                // name, when both are renamed: bindings_find_merges).
                Bind_Decl *t = &b->decls[n->merged[i]];
                d->rig_name = d->renamed.count ? d->renamed
                              : t->renamed.count ? t->renamed
                                                 : bindings_top_name(n, t->c_name);
                // Skipped by the typedef's name, which it's written under,
                // and shown by: so is it.
                if (!d->skip_reason.count) d->skip_reason = t->skip_reason;
            } else if (d->c_name.count) {
                d->rig_name = d->renamed.count ? d->renamed : bindings_top_name(n, d->c_name);
            }
            continue;
        }
        d->rig_name = d->renamed.count ? d->renamed : bindings_top_name(n, d->c_name);
    }
    // A record named after its field, after the record it's in: its
    // parent's name, an anonymous member's that of the record it's in, and
    // the field's. Parents come first in the model, so their names are
    // there.
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *d = &b->decls[i];
        if (!bindings_named_by_field(d)) continue;
        s32 named = d->parent;
        while (named >= 0 && !b->decls[named].rig_name.count) named = bindings_enclosing(n, named);
        String parent = named >= 0 ? b->decls[named].rig_name : str("");
        d->rig_name = bindings_top_name(n, string_printf(n->a, STR_FMT "_" STR_FMT, STR_ARG(parent),
                                                          STR_ARG(d->parent_field)));
    }
    // Typedefs, in order, so one naming another finds its name: written as
    // the record that takes its name; left out when what it names is
    // written as its own name, C's or the one Rig gives it (typedef
    // unsigned char u8;, or typedef struct X X; when X keeps its tag, X_
    // when Rig keeps X for itself, as typedef struct Context Context;), and
    // when it names void, directly or through another typedef, which Rig
    // writes only as itself (typedef void GLvoid;, its uses *void). One the
    // options file renames is written as its record only under that name;
    // one it skips is left out only as its record, or when it names its
    // record or enum under its own name and that is skipped too, whose skip
    // covers it (typedef struct X X; when skip X skips both), so one that
    // names Rig's own type or void, or a record renamed to its name that
    // isn't skipped (rename struct A B, skip B), is listed, and what uses it
    // is skipped (typedef unsigned char u8; skipped skips what takes a u8).
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *d = &b->decls[i];
        if (d->kind != DECL_TYPEDEF) continue;
        String text = d->type ? bindings_rig_type(n->a, b, d->type, false) : String{};
        bool own_name = d->renamed.count ? string_eq(text, d->renamed)
                                         : string_eq(text, d->c_name) ||
                                               string_eq(text, bindings_top_name(n, d->c_name));
        bool own_tag = own_name && d->type && d->type->kind == C_NAMED && b->decls[d->type->decl].is_tag &&
                       (!d->skip_reason.count || b->decls[d->type->decl].skip_reason.count);
        if (n->merged_into[i] >= 0) {
            d->rig_name = b->decls[n->merged_into[i]].rig_name;
            d->left_out = true;
        } else if (d->type && (own_tag || (!d->skip_reason.count && (own_name || bindings_is_void(b, d->type))))) {
            d->rig_name = text;
            d->left_out = true;
        } else {
            d->rig_name = d->renamed.count ? d->renamed : bindings_top_name(n, d->c_name);
        }
    }
    // An enum with no name and no typedef is shown by its first member, as
    // C would write it: enum { A, ... }.
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *d = &b->decls[i];
        if (n->merged[i] >= 0) {
            d->shown_name = b->decls[n->merged[i]].c_name;
        } else if (d->c_name.count || d->rig_name.count || d->kind != DECL_ENUM) {
            d->shown_name = d->c_name.count ? d->c_name : d->rig_name;
        } else if (d->members.count) {
            d->shown_name = string_printf(n->a, "enum { " STR_FMT "%s }", STR_ARG(d->members[0].name),
                                          d->members.count > 1 ? ", ..." : "");
        } else {
            d->shown_name = str("enum {}");
        }
    }
}

// The run of bit-fields from field `first` of a struct or union (spec
// 10.10): the fields it holds, up to `end`: in a struct, the next field
// that isn't a bit-field or, where its runs are split (bindings_split_runs),
// the bit-field the next piece starts at; in a union, the field after its
// one bit-field; the byte it starts at, its first bit-field's, a later
// piece's first bit-field's storage unit's, or the end of the field before
// it when it keeps the padding C leaves there
// (bindings_bitfield_run), and how many it keeps, as `count` elements of
// `element_size` bytes, no wider than the widest of its bit-fields' types
// nor than the record's alignment in C.
struct Bindings_Bitfield_Run {
    s64 end;
    s64 start_byte;
    s64 element_size;
    s64 count;
};

// A bit-field's type's size in bytes: its integer's, _Bool's, or its
// enum's integer's, through typedefs.
static s64 bindings_bitfield_size(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        t = d->kind == DECL_ENUM ? d->integer : d->type;
    }
    return t && (t->kind == C_INT || t->kind == C_BOOL) ? t->size : 1;
}

// A C type's size in bytes, as clang gives it: an integer's, _Bool's or
// float's own, a pointer's 8, an array's count times its element's, a
// typedef's type's, an enum's integer's, a struct's or union's (0 for one
// the header doesn't define); anything else's, which no field Rig binds
// has, 0.
static s64 bindings_c_size(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (bindings_is_record(d)) return d->size > 0 ? d->size : 0;
        t = d->kind == DECL_ENUM ? d->integer : d->type;
    }
    if (!t) return 0;
    switch (t->kind) {
    case C_BOOL:
    case C_INT:
    case C_FLOAT:
        return t->size;
    case C_POINTER:
        return 8;
    case C_ARRAY:
        return t->count * bindings_c_size(b, t->element);
    default:
        return 0;
    }
}

// A C type's alignment in bytes, as Rig aligns the type it writes for it,
// which is clang's for each of C's own types: an integer's, _Bool's or
// float's size, a pointer's 8, an array's element's, a typedef's type's,
// whatever C aligns the typedef to (typedef long long ll4
// __attribute__((aligned(4))); is ll4 :: s64;, aligned to 8 in Rig), an
// enum's integer's, a struct's or union's (1 for one the header doesn't
// define); anything else's, which no field Rig binds has, 1.
static s64 bindings_c_align(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (bindings_is_record(d)) return d->align > 0 ? d->align : 1;
        t = d->kind == DECL_ENUM ? d->integer : d->type;
    }
    if (!t) return 1;
    switch (t->kind) {
    case C_BOOL:
    case C_INT:
    case C_FLOAT:
        return t->size;
    case C_POINTER:
        return 8;
    case C_ARRAY:
        return bindings_c_align(b, t->element);
    default:
        return 1;
    }
}

// A plain field's size and alignment in bytes in Rig's struct, as the run
// rule takes them in deciding where a run of bit-fields starts and whether
// it is split (bindings_bitfield_run_split, bindings_split_runs), so that
// it models what the layout check compares: its C type's
// (bindings_c_size, bindings_c_align), the type Rig writes for it, so a
// field of typedef long long ll4 __attribute__((aligned(4))); is aligned
// to 8, as Rig's ll4 :: s64; is, though clang aligns it to 4; and, for a
// field the options file gives a type, whose Rig type this file doesn't
// lay out, clang's (C_Field.size, C_Field.align), which the type line's
// size matches: a field of a type Rig has none for, which only a type line
// binds, is one (struct { _Complex float z; ... }'s z, [2]float32 by type
// S.z [2]float32, is 8 bytes aligned to 4, of which bindings_c_size and
// bindings_c_align know nothing). Its C type's still where clang gives
// none, as for a flexible array member's size, or a unit test's model
// doesn't say.
static s64 bindings_field_size(const Bindings *b, const C_Field *f) {
    return f->type_option && f->size >= 0 ? f->size : bindings_c_size(b, f->type);
}

static s64 bindings_field_align(const Bindings *b, const C_Field *f) {
    return f->type_option && f->align > 0 ? f->align : bindings_c_align(b, f->type);
}

// The widest unsigned integer, of 8, 4, 2 or 1 bytes, no wider than
// `widest`, that divides both `start` and `bytes`: a run's element.
static s64 bindings_bitfield_element(s64 start, s64 bytes, s64 widest) {
    const s64 sizes[] = {8, 4, 2, 1};
    for (s64 size : sizes) {
        if (size <= widest && start % size == 0 && bytes % size == 0) return size;
    }
    return 1;
}

// Where bit-field `f`'s storage unit starts in C, in bytes: the unit of its
// type's size, at a multiple of it, that holds its first bit, as C keeps a
// bit-field in a unit of its type (spec 10.10). struct { short s; char a :
// 2; int b : 20; }'s b is in the int at byte 4, and a in the char at byte 2.
// Packing (#pragma pack, packed) lets a bit-field run on past that unit's
// end, which bindings_bitfield_run_split allows for.
static s64 bindings_unit_start(const Bindings *b, const C_Field *f) {
    s64 size = bindings_bitfield_size(b, f->type);
    return f->offset_bits / (8 * size) * size;
}

// The run of bit-fields from `first` (spec 10.10): in a struct, the
// bit-fields from `first` to the next field that isn't one, from the byte
// holding the first one's first bit to the next field's offset, or the
// struct's size after the last run; in a union, the bit-field alone, from 0
// to its type's size. Its elements are the widest unsigned integer, of 8,
// 4, 2 or 1 bytes, no wider than the widest of the run's bit-fields' types
// nor than the record's alignment in C, that divides both where the run
// starts and how many bytes it keeps (bindings_bitfield_element). The
// widest type, not the first's, since C keeps a wider later bit-field in a
// unit of its own type, which aligns the struct: struct { char a : 1; int
// b : 3; } is [1]u32 on Linux, where both share an int, and [2]u32 on
// Windows, where b's int is at byte 4; a [4]u8 or [8]u8 would leave it
// aligned to 1. A : 0's type counts too, since Microsoft's C aligns what
// follows it, and the struct, to that type: struct { char a : 1; long long
// : 0; char b : 1; } is 16 bytes aligned to 8 on Windows, b at byte 8, its
// run [2]u64. The record's alignment matters where C doesn't align it by
// its bit-fields: System V's C ignores unnamed bit-fields in aligning a
// struct or a union, and Microsoft's ignores every bit-field in aligning a
// union, so struct { long long : 64; } is aligned to 1 on Linux, its run
// [8]u8, where a u64 would align it to 8.
//
// A struct's run starts instead where the field before it ends in C (at 0
// for the struct's first field), when Rig, which puts the run's field at
// the first multiple of its element's size from there, would put what
// comes next before C does: C leaves padding there that the struct's
// alignment doesn't explain, after an unnamed bit-field that System V
// moves to the next unit of its type rather than straddle two (struct {
// int x; long long : 64; }, whose bit-field is at byte 8 on Linux), or a
// : 0, which moves what follows it to its type's next unit there (struct {
// char c; int : 0; char d; }, whose d is at byte 4). The run then keeps
// that padding too: x: s32; _bitfields_0: [3]u32;. A run that keeps bytes
// moves when Rig would put it before where it starts; one that keeps none,
// : 0 bit-fields alone, when Rig would put the next field, at a multiple
// of its alignment (bindings_field_align), or the struct's end, at one
// of the struct's, before C does (struct { char c; int : 0; int x; } keeps
// none on Linux, x's alignment putting it at byte 4 in Rig too). (align_up
// is checker.cpp's, which the unity build has before this file.)
//
// With `split` (bindings_split_runs), a struct's run is cut into pieces,
// each a run of its own: before each bit-field of nonzero width whose
// storage unit (bindings_unit_start) starts at or past the end of every
// unit before it in the run, and of every bit-field's bits before it. A : 0
// has no unit here: it never cuts, and stays in the piece before it. A
// later piece starts where its first bit-field's unit does, and the piece
// before it ends there, so the pieces cover the bytes one run would, and
// each holds all the bits of the bit-fields its comment names; the field
// before a later piece being a bit-field, the padding rule above is the
// first piece's alone. struct { short s; char a : 2; int b : 20; } is s:
// s16; then a's [2]u8 and b's [1]u32. A unit that starts inside one before
// it, as Linux's C puts struct { int a : 20; char c : 8; }'s c in a's int,
// cuts nothing; nor does one that starts before an earlier bit-field's bits
// end, as #pragma pack(2) lets Linux's C put struct { char c; char a : 6;
// char b : 6; short d : 4; }'s b across bytes 1 and 2, past its char.
static Bindings_Bitfield_Run bindings_bitfield_run_split(const Bindings *b, const Bind_Decl *d, s64 first,
                                                         bool split) {
    Bindings_Bitfield_Run run = {};
    // The widest of the run's bit-fields' types, : 0 ones' among them: in
    // a union, its one bit-field's.
    s64 widest_type = bindings_bitfield_size(b, d->fields.data[first].type);
    s64 end_byte = 0;
    // A piece after a cut: its first bit-field follows another.
    bool later_piece = false;
    if (d->kind == DECL_UNION) {
        run.end = first + 1;
        run.start_byte = 0;
        end_byte = widest_type;
    } else {
        later_piece = split && first > 0 && d->fields.data[first - 1].bit_width >= 0;
        // Where the units of the piece's bit-fields so far end, or their
        // bits, past their units where packing lets them run on, -1 before
        // the first: a cut's units and bits before the piece all end by its
        // start.
        s64 units_end = -1;
        run.end = first;
        while (run.end < d->fields.count && d->fields.data[run.end].bit_width >= 0) {
            const C_Field *f = &d->fields.data[run.end];
            s64 size = bindings_bitfield_size(b, f->type);
            if (split && f->bit_width > 0) {
                s64 unit = bindings_unit_start(b, f);
                if (units_end >= 0 && unit >= units_end) break;
                s64 bits_end = (f->offset_bits + f->bit_width + 7) / 8;
                if (unit + size > units_end) units_end = unit + size;
                if (bits_end > units_end) units_end = bits_end;
            }
            if (size > widest_type) widest_type = size;
            run.end++;
        }
        const C_Field *start = &d->fields.data[first];
        run.start_byte = later_piece ? bindings_unit_start(b, start) : start->offset_bits / 8;
        if (run.end == d->fields.count) {
            end_byte = d->size;
        } else {
            const C_Field *next = &d->fields.data[run.end];
            end_byte = next->bit_width >= 0 ? bindings_unit_start(b, next) : next->offset_bits / 8;
        }
    }
    s64 record_align = d->align > 0 ? d->align : 8;
    s64 widest = widest_type < record_align ? widest_type : record_align;
    s64 bytes = end_byte > run.start_byte ? end_byte - run.start_byte : 0;
    run.element_size = bindings_bitfield_element(run.start_byte, bytes, widest);
    if (d->kind != DECL_UNION && !later_piece) {
        s64 before_end = 0;
        if (first > 0) {
            const C_Field *before = &d->fields.data[first - 1];
            before_end = before->offset_bits / 8 + (before->size > 0 ? before->size : 0);
        }
        bool early = false;
        if (bytes > 0) {
            early = align_up(before_end, (s32)run.element_size) < run.start_byte;
        } else {
            s64 next_align =
                run.end < d->fields.count ? bindings_field_align(b, &d->fields.data[run.end]) : record_align;
            early = align_up(before_end, (s32)next_align) < end_byte;
        }
        if (early) {
            run.start_byte = before_end;
            bytes = end_byte - before_end;
            run.element_size = bindings_bitfield_element(run.start_byte, bytes, widest);
        }
    }
    run.count = bytes / run.element_size;
    return run;
}

// The alignment Rig would give record `d` with one field for each run of
// bit-fields, none split (bindings_bitfield_run_split): the largest of its
// runs' elements, its plain fields' alignments (bindings_field_align),
// and its anonymous members' alignments in this same layout.
static s64 bindings_unsplit_align(const Bindings *b, const Bind_Decl *d) {
    s64 most = 1;
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        s64 field_align = 1;
        if (f->bit_width >= 0) {
            Bindings_Bitfield_Run run = bindings_bitfield_run_split(b, d, k, false);
            k = run.end;
            if (run.count) field_align = run.element_size;
        } else {
            k++;
            field_align = bindings_is_anonymous_member(b, f) ? bindings_unsplit_align(b, &b->decls.data[f->type->decl])
                                                              : bindings_field_align(b, f);
        }
        if (field_align > most) most = field_align;
    }
    return most;
}

// Lays record `d` out as Rig would with one field for each run of
// bit-fields, none split (bindings_bitfield_run_split), its size in *size
// and its alignment (bindings_unsplit_align) in *align, and says whether a
// field, or a run's field, would be elsewhere than C puts it, `shift` bytes
// being where Rig puts d's start less where C does, in the outermost record
// the check compares (0 for that record itself). Each field is at the
// first multiple of its alignment from the end of the one before it, in a
// union at 0: a plain field of its size and alignment in Rig
// (bindings_field_size, bindings_field_align), a run of its element's,
// and an anonymous member of this same layout of its record, which its
// alignment places before it is laid out, once, its fields compared at
// their offsets from its start; the size is rounded up to the alignment,
// as Rig's checker lays a struct out. A run that keeps no byte has no
// field.
static bool bindings_unsplit_layout(const Bindings *b, const Bind_Decl *d, s64 shift, s64 *size, s64 *align) {
    bool differs = false;
    s64 end = 0, most = 1;
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        const Bind_Decl *member = nullptr;
        s64 c_offset = 0, field_size = 0, field_align = 1;
        if (f->bit_width >= 0) {
            Bindings_Bitfield_Run run = bindings_bitfield_run_split(b, d, k, false);
            k = run.end;
            if (!run.count) continue;
            c_offset = run.start_byte;
            field_size = run.count * run.element_size;
            field_align = run.element_size;
        } else {
            k++;
            c_offset = f->offset_bits / 8;
            if (bindings_is_anonymous_member(b, f)) {
                member = &b->decls.data[f->type->decl];
                field_align = bindings_unsplit_align(b, member);
            } else {
                field_size = bindings_field_size(b, f);
                field_align = bindings_field_align(b, f);
            }
        }
        s64 rig_offset = d->kind == DECL_UNION ? 0 : align_up(end, (s32)field_align);
        if (member) {
            if (bindings_unsplit_layout(b, member, shift + rig_offset - c_offset, &field_size, &field_align)) {
                differs = true;
            }
        } else if (rig_offset + shift != c_offset) {
            differs = true;
        }
        if (rig_offset + field_size > end) end = rig_offset + field_size;
        if (field_align > most) most = field_align;
    }
    *size = align_up(end, (s32)most);
    *align = most;
    return differs;
}

// Whether record `d` holds record `member` as an anonymous member, or in
// one of its own, at any depth, through anonymous members with no name of
// their own (a shared member's record, bindings_is_shared_member, holds its
// own).
static bool bindings_holds_member(const Bindings *b, const Bind_Decl *d, s32 member) {
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (!bindings_is_anonymous_member(b, f) || bindings_is_shared_member(b, f)) continue;
        if (f->type->decl == member || bindings_holds_member(b, &b->decls.data[f->type->decl], member)) return true;
    }
    return false;
}

// Whether struct `d`'s runs of bit-fields are split, one piece for each C
// storage unit (bindings_bitfield_run_split), which is when one field for
// each run can't lay it out as C does and the layout check would refuse
// it (spec 10.10): when Rig would align it less than C with one field for
// each run (bindings_unsplit_align), its runs' elements and its other
// fields' alignments in Rig, an anonymous member's in this same layout,
// all below d's alignment in C, so no field holds the unit that aligns it;
// and the check would refuse the struct it compares d in, with one field
// for each run in it (bindings_unsplit_layout), by its size, its alignment
// or an offset. For a record that isn't an anonymous member, that's d itself,
// which its alignment already refuses; for an anonymous member, the record
// holding it, through anonymous members, that isn't one. So struct O {
// int x; struct { short s; char a : 2; int b : 20; }; }'s member isn't
// split, though Rig would align it to 2 and C does to 4: x aligns O, which
// puts the member at byte 4 in Rig too, and the check passes O. A union,
// whose runs are its bit-fields one by one, is never split, nor a packed
// struct, aligned to 1, which nothing is aligned less than.
static bool bindings_split_runs(const Bindings *b, const Bind_Decl *d) {
    if (d->kind != DECL_STRUCT || bindings_unsplit_align(b, d) >= d->align) return false;
    if (!d->anonymous_member) return true;
    // Nothing links an anonymous member's record to the one holding it:
    // each record that isn't one is searched, which only a record that
    // Rig would align less than C costs.
    s32 member = (s32)(d - b->decls.data);
    for (s64 i = 0; i < b->decls.count; i++) {
        const Bind_Decl *holder = &b->decls.data[i];
        if (!bindings_is_record(holder) || holder->anonymous_member || !bindings_holds_member(b, holder, member)) {
            continue;
        }
        s64 size = 0, holder_align = 0;
        bool differs = bindings_unsplit_layout(b, holder, 0, &size, &holder_align);
        return differs || size != holder->size || holder_align != holder->align;
    }
    return false;
}

// The run of bit-fields from `first` of record `d`
// (bindings_bitfield_run_split), split when d's runs are
// (bindings_split_runs): the run every user of one sees, the namer, the
// writer, the layout check and the by-value walk, each stepping from a
// run's `end` to the next, a split run's pieces one by one.
static Bindings_Bitfield_Run bindings_bitfield_run(const Bindings *b, const Bind_Decl *d, s64 first) {
    return bindings_bitfield_run_split(b, d, first, bindings_split_runs(b, d));
}

// Where a type is met, for the reason a va_list in it gives: as a
// function's parameter (or anywhere inside one, a function pointer's result
// among them), as its result, in a record's field (anywhere inside it, so a
// struct isn't said to take or return one), or elsewhere.
enum Bindings_Use { USE_ELSEWHERE, USE_TAKES, USE_RETURNS, USE_FIELD };

static bool bindings_record_empty(const Bindings *b, const Bind_Decl *d, bool unnamed_bits);

// Whether a field of type `t` holds nothing (bindings_record_empty): an
// array of no elements or of what holds nothing, or such a struct or union.
static bool bindings_type_empty(const Bindings *b, const C_Type *t, bool unnamed_bits) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if (!t) return false;
    if (t->kind == C_ARRAY) return t->count == 0 || bindings_type_empty(b, t->element, unnamed_bits);
    if (t->kind == C_NAMED && bindings_is_record(&b->decls.data[t->decl])) {
        return bindings_record_empty(b, &b->decls.data[t->decl], unnamed_bits);
    }
    return false;
}

// Whether record `d` holds nothing a function can pass: no field (struct
// E {};), or only fields that hold nothing, an array of none (int a[0];) or
// an empty struct, and bit-fields of 0 bits, so Rig writes it as a struct
// of size 0, whatever C's size; or, with `unnamed_bits`, only unnamed
// bit-fields besides (struct B { int : 3; }), whose bytes Rig would pass
// (bindings_passed_as_nothing). An anonymous member is a field whose struct
// is checked so.
static bool bindings_record_empty(const Bindings *b, const Bind_Decl *d, bool unnamed_bits) {
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width >= 0) {
            if (f->bit_width > 0 && (f->name.count || !unnamed_bits)) return false;
            continue;
        }
        if (!bindings_type_empty(b, f->type, unnamed_bits)) return false;
    }
    return true;
}

static s32 bindings_empty_inside(Bindings_Namer *n, s32 i);

// The struct or union that a field of type `t` holds and Rig writes as one
// of size 0 (bindings_record_empty, without its `unnamed_bits`), itself or at
// any depth inside it, through typedefs, arrays of any count and anonymous
// members, as Rig's Type.empty_inside finds it: -1 for none.
static s32 bindings_empty_held(Bindings_Namer *n, const C_Type *t) {
    const Bindings *b = n->b;
    while (t && (t->kind == C_ARRAY || (t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF))) {
        t = t->kind == C_ARRAY ? t->element : b->decls.data[t->decl].type;
    }
    if (!t || t->kind != C_NAMED || !bindings_is_record(&b->decls.data[t->decl])) return -1;
    if (bindings_record_empty(b, &b->decls.data[t->decl], false)) return t->decl;
    return bindings_empty_inside(n, t->decl);
}

// The first struct or union of size 0 in Rig that record `i`'s fields hold
// (bindings_empty_held), once: -1 for none.
static s32 bindings_empty_inside(Bindings_Namer *n, s32 i) {
    if (n->empty_inside[i] != -2) return n->empty_inside[i];
    const Bind_Decl *d = &n->b->decls[i];
    s32 held = -1;
    for (s64 k = 0; k < d->fields.count && held < 0; k++) {
        if (d->fields.data[k].bit_width < 0) held = bindings_empty_held(n, d->fields.data[k].type);
    }
    n->empty_inside[i] = held;
    return held;
}

// The eightbytes of a record of up to 16 bytes that its bytes [from, to)
// touch, as bits: 1 the first, 2 the second; 0 for no byte.
static u32 bindings_eightbytes(s64 from, s64 to) {
    u32 eightbytes = 0;
    for (s64 e = 0; e < 2; e++) {
        if (from < to && from < (e + 1) * 8 && to > e * 8) eightbytes |= 1u << e;
    }
    return eightbytes;
}

static void bindings_system_v_record(const Bindings *b, const Bind_Decl *d, s64 at, u32 *c, u32 *runs);

// What a field of type `t` at byte `at` of a record of up to 16 bytes adds
// to the eightbytes of bindings_system_v_record: an integer, _Bool, enum or
// pointer its bytes' to *c; a struct or union its own fields' and runs', at
// their offsets from `at`; an array each element's. A float adds nothing:
// C and Rig both pass it in a float register, unless something else in its
// eightbyte is an integer.
static void bindings_system_v_field(const Bindings *b, const C_Type *t, s64 at, u32 *c, u32 *runs) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if (!t) return;
    switch (t->kind) {
    case C_BOOL:
    case C_INT:
    case C_POINTER:
        *c |= bindings_eightbytes(at, at + bindings_c_size(b, t));
        break;
    case C_ARRAY: {
        // An element of no size holds nothing, however many there are.
        s64 size = bindings_c_size(b, t->element);
        for (s64 i = 0; size > 0 && i < t->count && at + i * size < 16; i++) {
            bindings_system_v_field(b, t->element, at + i * size, c, runs);
        }
        break;
    }
    case C_NAMED: {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (d->kind == DECL_ENUM) *c |= bindings_eightbytes(at, at + bindings_c_size(b, t));
        if (bindings_is_record(d)) bindings_system_v_record(b, d, at, c, runs);
        break;
    }
    default:
        break;
    }
}

// The eightbytes of record `d`, at byte `at` of one of up to 16 bytes, that
// System V's C classes as INTEGER, in *c: those its fields of an integer,
// _Bool, enum or pointer touch, and its named bit-fields' bits (C ignores
// an unnamed one, and so a zero-width one); and those that Rig's bindings
// keep a run of bit-fields' bytes in (bindings_bitfield_run), as an
// integer's array, in *runs. Its anonymous members' fields and the records
// it holds are walked at their offsets (bindings_system_v_field).
static void bindings_system_v_record(const Bindings *b, const Bind_Decl *d, s64 at, u32 *c, u32 *runs) {
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width < 0) {
            bindings_system_v_field(b, f->type, at + f->offset_bits / 8, c, runs);
            k++;
            continue;
        }
        Bindings_Bitfield_Run run = bindings_bitfield_run(b, d, k);
        s64 start = at + run.start_byte;
        *runs |= bindings_eightbytes(start, start + run.count * run.element_size);
        for (; k < run.end; k++) {
            const C_Field *g = &d->fields.data[k];
            if (!g->name.count || g->bit_width == 0) continue;
            s64 bit = at * 8 + g->offset_bits;
            *c |= bindings_eightbytes(bit / 8, (bit + g->bit_width - 1) / 8 + 1);
        }
    }
}

// Whether System V's C passes record `d`, of up to 16 bytes, otherwise
// than Rig passes its bindings: C classes each eightbyte by what it holds,
// unnamed bit-fields ignored, where Rig counts a run of bit-fields' bytes
// as an integer's. So an eightbyte Rig keeps a run's bytes in, but that
// holds nothing else of an integer's class to C, only floats or nothing,
// C passes in a float register, or not at all, where Rig passes it in an
// integer one: struct F { float f; int : 32; } goes as a float. One whose
// run holds a named bit-field, or that an integer field shares, C passes
// as an integer too: struct N { float f; int : 16; int on : 16; }.
static bool bindings_system_v_differs(const Bindings *b, const Bind_Decl *d) {
    u32 c = 0, runs = 0;
    bindings_system_v_record(b, d, 0, &c, &runs);
    return (runs & ~c) != 0;
}

static bool bindings_aapcs64_floats(const Bindings *b, const Bind_Decl *d, s64 *base, s64 *count, bool *runs);

// Counts the floats of a field of type `t` for bindings_aapcs64_floats:
// false when it holds anything else.
static bool bindings_aapcs64_field(const Bindings *b, const C_Type *t, s64 *base, s64 *count, bool *runs) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if (!t) return false;
    if (t->kind == C_FLOAT) {
        if (*base && *base != t->size) return false;
        *base = t->size;
        *count = 1;
        return true;
    }
    if (t->kind == C_ARRAY) {
        // Each element has a float at least, so past 4 it's too many.
        if (t->count <= 0 || t->count > 4 || !bindings_aapcs64_field(b, t->element, base, count, runs)) return false;
        *count *= t->count;
        return true;
    }
    if (t->kind != C_NAMED || !bindings_is_record(&b->decls.data[t->decl])) return false;
    return bindings_aapcs64_floats(b, &b->decls.data[t->decl], base, count, runs);
}

// Whether record `d` holds only floats of one type to arm64's C, which
// passes up to 4 of them each in a float register (AAPCS64's homogeneous
// aggregate, clang's isHomogeneousAggregate): their size in *base, 0 before
// the first, and how many in *count, a union's being its largest member's.
// C ignores a bit-field of 0 bits and a member that is a struct or union of
// unnamed bit-fields alone, or an array of them, though not an array of
// none; *runs is set when Rig keeps the bytes of one so ignored.
static bool bindings_aapcs64_floats(const Bindings *b, const Bind_Decl *d, s64 *base, s64 *count, bool *runs) {
    *count = 0;
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width >= 0) {
            Bindings_Bitfield_Run run = bindings_bitfield_run(b, d, k);
            for (; k < run.end; k++) {
                if (d->fields.data[k].bit_width > 0) return false;
            }
            if (run.count > 0) *runs = true;
            continue;
        }
        k++;
        const C_Type *t = f->type;
        while (t && (t->kind == C_ARRAY || (t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF))) {
            if (t->kind == C_ARRAY && t->count <= 0) return false;
            t = t->kind == C_ARRAY ? t->element : b->decls.data[t->decl].type;
        }
        if (t && bindings_type_empty(b, t, true)) {
            if (bindings_c_size(b, t) > 0) *runs = true;
            continue;
        }
        s64 floats = 0;
        if (!bindings_aapcs64_field(b, f->type, base, &floats, runs)) return false;
        if (d->kind != DECL_UNION) *count += floats;
        else if (floats > *count) *count = floats;
    }
    // As many as fill it: no padding, and no ignored member that's larger.
    return *count > 0 && *count <= 4 && *base * *count == d->size;
}

// Whether arm64's C passes record `d` otherwise than Rig passes its
// bindings: as floats (bindings_aapcs64_floats), where Rig keeps bytes of
// unnamed bit-fields that C ignores, as integers, and so passes it in
// integer registers: union { float f; struct { int : 32; } b; }. Any other
// record C passes by its size, an unnamed bit-field's bytes counted, as Rig
// does: struct { float f; int : 32; }.
static bool bindings_aapcs64_differs(const Bindings *b, const Bind_Decl *d) {
    s64 base = 0, count = 0;
    bool runs = false;
    return bindings_aapcs64_floats(b, d, &base, &count, &runs) && runs;
}

// Whether the target's C passes record `d`, which holds more than unnamed
// bit-fields, without those it holds, otherwise than Rig would: System V's
// (bindings_system_v_differs, of up to 16 bytes) or arm64's
// (bindings_aapcs64_differs).
static bool bindings_target_differs(const Bindings *b, const Bind_Decl *d) {
    if (b->aapcs64) return bindings_aapcs64_differs(b, d);
    return b->system_v && d->size <= 16 && bindings_system_v_differs(b, d);
}

// Whose C that is, in a message.
static const char *bindings_target_c(const Bindings *b) {
    return b->aapcs64 ? "arm64's" : "System V's";
}

// Whether record `d`, a struct or union of unnamed bit-fields alone, is one
// the target's C passes as nothing (clang's empty record): System V's of up
// to 16 bytes, a bigger one going in memory, as Rig passes it, and arm64's
// of any size. Windows' C passes their bytes, as Rig does. A record that
// holds nothing at all is one for every target.
static bool bindings_passed_as_nothing(const Bindings *b, const Bind_Decl *d) {
    return bindings_record_empty(b, d, b->aapcs64 || (b->system_v && d->size <= 16));
}

// Whether `t`, through typedefs, is a struct or union of more than 0 bytes
// that the target's C passes without its unnamed bit-fields: one it passes
// as nothing (bindings_passed_as_nothing, struct B { int : 3; }), or one it
// passes otherwise than Rig would pass its bindings
// (bindings_target_differs), as System V's does struct F { float f; int :
// 32; }. A Rig type with those bytes as an integer is passed in
// an integer register, where C passes F in a float one; one with them as
// a float would be passed as C passes F, but the kind check refuses a
// float where C has a run of bit-fields; and one without them is too
// small. So a parameter or a result of it can't be given a type either,
// which the type line's check says (bindings_check.cpp).
static bool bindings_passed_otherwise(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if ((!b->system_v && !b->aapcs64) || !t || t->kind != C_NAMED) return false;
    const Bind_Decl *d = &b->decls.data[t->decl];
    if (!bindings_is_record(d) || d->size <= 0) return false;
    return bindings_passed_as_nothing(b, d) || bindings_target_differs(b, d);
}

// Why a function, or a function pointer, can't pass `t` by value, as a
// parameter or its result, or {}: `t` is, through typedefs, a struct or
// union the header declares but doesn't define (struct Inc;), which has no
// size C could pass it with; an empty one (bindings_passed_as_nothing):
// struct E {};, which GNU C makes of size 0 and Windows' C of 4 bytes, and
// Rig of size 0, which a foreign procedure refuses to pass; one that holds
// an empty one at any depth (bindings_empty_inside), which a foreign
// procedure refuses too: struct HX { struct E e; int x; }; or one that the
// target's C passes without its unnamed bit-fields, otherwise than Rig
// would (bindings_target_differs): struct F { float f; int : 32; }, which
// System V's C passes in a float register and Rig in an integer one.
// Windows' C passes a record by its size alone, as Rig does.
static String bindings_by_value_reason(Bindings_Namer *n, const C_Type *t) {
    while (t && t->kind == C_NAMED && n->b->decls[t->decl].kind == DECL_TYPEDEF) t = n->b->decls[t->decl].type;
    if (!t || t->kind != C_NAMED) return {};
    const Bind_Decl *d = &n->b->decls[t->decl];
    if (!bindings_is_record(d)) return {};
    const char *what = d->kind == DECL_UNION ? "union" : "struct";
    if (d->size < 0) {
        return string_printf(n->a, "it passes '" STR_FMT "', a %s the header doesn't define, by value",
                             STR_ARG(d->shown_name), what);
    }
    if (d->size == 0 || bindings_passed_as_nothing(n->b, d)) {
        return string_printf(n->a, "it passes '" STR_FMT "', an empty %s, by value", STR_ARG(d->shown_name), what);
    }
    s32 held = bindings_empty_inside(n, t->decl);
    if (held >= 0) {
        const Bind_Decl *e = &n->b->decls[held];
        const char *kind = e->kind == DECL_UNION ? "union" : "struct";
        if (e->anonymous_member) {
            return string_printf(n->a, "it passes '" STR_FMT "', which holds an empty anonymous %s, by value",
                                 STR_ARG(d->shown_name), kind);
        }
        return string_printf(n->a, "it passes '" STR_FMT "', which holds '" STR_FMT "', an empty %s, by value",
                             STR_ARG(d->shown_name), STR_ARG(e->shown_name), kind);
    }
    if (bindings_target_differs(n->b, d)) {
        return string_printf(n->a,
                             "it passes '" STR_FMT "', which %s C passes without its unnamed bit-fields, by value",
                             STR_ARG(d->shown_name), bindings_target_c(n->b));
    }
    return {};
}

// Whether enum `d`'s integer type is one Rig has: an integer or a _Bool,
// not one Rig has no type for (enum E : __int128).
static bool bindings_enum_integer_known(const Bind_Decl *d) {
    return !d->integer || d->integer->kind == C_INT || d->integer->kind == C_BOOL;
}

// Why Rig can't write `t` (spec 10.10), in the arena, or {} when it can:
// a type it has none for, a va_list, a pointer to a variadic function or
// one passing a struct the header doesn't define by value, a struct or
// union with no name, an enum with no name of an integer type Rig has none
// for, which is written as that type. What `t` names is told skipped
// later, once every declaration's own reasons are known.
static String bindings_type_reason(Bindings_Namer *n, const C_Type *t, Bindings_Use use) {
    if (!t) return {};
    switch (t->kind) {
    case C_UNSUPPORTED:
        return string_printf(n->a, "'" STR_FMT "', which Rig has no type for", STR_ARG(t->spelling));
    case C_VA_LIST:
        if (use == USE_TAKES) return str("it takes a va_list");
        if (use == USE_RETURNS) return str("it returns a va_list");
        return str("'va_list', which Rig has no type for");
    case C_POINTER:
    case C_ARRAY:
        return bindings_type_reason(n, t->element, use);
    case C_FUNCTION: {
        // A function pointer: Rig's #c_call procedure types take no '..'.
        if (t->variadic) return str("a pointer to a variadic function, which a #c_call procedure type can't be");
        for (s64 k = 0; k < t->params.count; k++) {
            String reason = bindings_by_value_reason(n, t->params.data[k].type);
            if (!reason.count) {
                reason = bindings_type_reason(n, t->params.data[k].type, use == USE_FIELD ? USE_FIELD : USE_TAKES);
            }
            if (reason.count) return reason;
        }
        String reason = bindings_by_value_reason(n, t->result);
        if (reason.count) return reason;
        // Inside a parameter, what its function pointer returns is still
        // something the declaration takes.
        return bindings_type_reason(n, t->result, use == USE_TAKES || use == USE_FIELD ? use : USE_RETURNS);
    }
    case C_NAMED: {
        const Bind_Decl *d = &n->b->decls[t->decl];
        if (bindings_unnameable(n, t->decl)) {
            return string_printf(n->a, "it uses a %s with no name", d->kind == DECL_UNION ? "union" : "struct");
        }
        if (d->kind == DECL_ENUM && !d->rig_name.count && !bindings_enum_integer_known(d)) {
            return bindings_type_reason(n, d->integer, use);
        }
        return {};
    }
    default:
        return {};
    }
}

// Why a record can't be bound by itself, its anonymous members' fields
// among its own: a field's type, or a field's name that isn't a Rig name.
static String bindings_record_reason(Bindings_Namer *n, s32 i) {
    const Bind_Decl *d = &n->b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (f->name.count && !bindings_is_identifier(f->name)) {
            return string_printf(n->a, "its field '" STR_FMT "' isn't a Rig name", STR_ARG(f->name));
        }
        if (bindings_is_anonymous_member(n->b, f)) {
            String reason = bindings_record_reason(n, f->type->decl);
            if (reason.count) return reason;
            continue;
        }
        if (f->type_option) continue;  // written with the options file's type, not C's
        String reason = bindings_type_reason(n, f->type, USE_FIELD);
        if (reason.count) return reason;
    }
    return {};
}

// A macro's value that Rig can't write: a string with a control byte, a
// float that is infinite or NaN, in itself or in a compound literal.
static String bindings_value_reason(Bindings_Namer *n, const C_Value *v) {
    String text = {};
    switch (v->kind) {
    case VALUE_STRING:
        if (!bindings_string_text(n->a, v->s, &text)) return str("a string Rig's literals can't write");
        return {};
    case VALUE_FLOAT32:
    case VALUE_FLOAT64:
        if (!__builtin_isfinite(v->f)) return str("a float Rig can't write");
        return {};
    case VALUE_LITERAL:
        for (s64 k = 0; k < v->elements.count; k++) {
            String reason = bindings_value_reason(n, &v->elements.data[k]);
            if (reason.count) return reason;
        }
        return {};
    default:
        return {};
    }
}

static String bindings_shared_clash(Bindings_Namer *n, s32 i);

// Why declaration `i` can't be bound by itself (spec 10.10), or {}: the
// reasons of spec 10.10's Numbers, Functions and Macros' constants, a
// name, a field's or a member's that isn't a Rig name, an enum's integer
// type Rig has none for, and a record's shared members' fields of one name
// (bindings_shared_clash), but for using what is skipped. A parameter or
// result the options file gives a type has none of its C type's: what no
// type binds, a struct with no size, or one System V's C passes without
// its unnamed bit-fields (bindings_passed_otherwise), the type line's
// check says (bindings_check.cpp).
static String bindings_own_reason(Bindings_Namer *n, s32 i) {
    Bind_Decl *d = &n->b->decls[i];
    // The reader's, for a macro, or the options file's skip.
    if (d->skip_reason.count) return d->skip_reason;
    if (d->rig_name.count && !bindings_is_identifier(d->rig_name)) {
        return string_printf(n->a, "'" STR_FMT "' isn't a Rig name", STR_ARG(d->shown_name));
    }
    String text = {};
    switch (d->kind) {
    case DECL_FUNCTION: {
        if (string_eq(d->c_name, str("main"))) return str("'main' is where a Rig program starts");
        if (bindings_starts_with(d->c_name, "__rig_")) return str("names starting with __rig_ are the compiler's own");
        if (d->is_static_or_inline) return str("an inline function, which the library doesn't export");
        if (!d->c_calling_convention) return str("its calling convention isn't C's");
        if (d->mangled) return str("an overloadable function, which the library exports by a mangled name");
        if (d->label_unprefixed) {
            return str("its asm label doesn't start with '_', as every C symbol Rig calls on macOS does");
        }
        if (d->symbol.count && !bindings_string_text(n->a, d->symbol, &text)) {
            return str("its asm label is a string Rig's literals can't write");
        }
        const C_Type *f = d->type;  // the reader's C_FUNCTION
        if (!f->params.count && f->variadic) return str("it takes only C's '...', and Rig needs a parameter before it");
        for (s64 k = 0; k < f->params.count; k++) {
            if (f->params.data[k].type_option) continue;
            String reason = bindings_by_value_reason(n, f->params.data[k].type);
            if (!reason.count) reason = bindings_type_reason(n, f->params.data[k].type, USE_TAKES);
            if (reason.count) return reason;
        }
        if (d->result_option) return {};
        String reason = bindings_by_value_reason(n, f->result);
        return reason.count ? reason : bindings_type_reason(n, f->result, USE_RETURNS);
    }
    case DECL_VARIABLE:
        return str("a variable; Rig binds C's functions, not its variables");
    case DECL_TYPEDEF: {
        // A pointer to a struct with no name, or an array of them: the
        // typedef can't name what it points at (typedef struct {...} *PFOO;).
        // Each level is said, after an array's in the plural: "an array of
        // pointers to a struct with no name".
        const C_Type *t = d->type;
        String how = str("");
        bool plural = false;
        while (t && (t->kind == C_POINTER || t->kind == C_ARRAY)) {
            const char *level = t->kind == C_POINTER ? (plural ? "pointers to " : "a pointer to ")
                                                     : (plural ? "arrays of " : "an array of ");
            how = string_printf(n->a, STR_FMT "%s", STR_ARG(how), level);
            plural = plural || t->kind == C_ARRAY;
            t = t->element;
        }
        if (t && t->kind == C_NAMED && bindings_unnameable(n, t->decl) && t != d->type) {
            return string_printf(n->a, STR_FMT "a %s with no name", STR_ARG(how),
                                 n->b->decls[t->decl].kind == DECL_UNION ? "union" : "struct");
        }
        return bindings_type_reason(n, d->type, USE_ELSEWHERE);
    }
    case DECL_STRUCT:
    case DECL_UNION:
        text = bindings_record_reason(n, i);
        return text.count ? text : bindings_shared_clash(n, i);
    case DECL_ENUM:
        // Its integer type, which Rig would write the enum with.
        if (!bindings_enum_integer_known(d)) return bindings_type_reason(n, d->integer, USE_ELSEWHERE);
        for (s64 k = 0; k < d->members.count; k++) {
            if (!bindings_is_identifier(d->members[k].name)) {
                return string_printf(n->a, "its member '" STR_FMT "' isn't a Rig name", STR_ARG(d->members[k].name));
            }
        }
        return {};
    case DECL_MACRO:
        return bindings_value_reason(n, &d->value);
    }
    return {};
}

// Marks a system header's declaration the header's need, and what it
// needs in turn: the context is the namer.
static void bindings_mark_needed(void *context, s32 decl) {
    Bindings_Namer *n = (Bindings_Namer *)context;
    if (n->needed[decl] || !n->b->decls[decl].from_system) return;
    n->needed[decl] = true;
    bindings_visit_decl(&n->b->decls[decl], bindings_mark_needed, n);
}

// Marks the system header's declarations a written declaration's text
// needs, through the typedefs written as what they name and anonymous
// members' fields, which aren't written as declarations of their own: the
// context is the namer.
static void bindings_mark_written_needs(void *context, s32 decl) {
    Bindings_Namer *n = (Bindings_Namer *)context;
    const Bind_Decl *d = &n->b->decls[decl];
    if (d->from_system) {
        bindings_mark_needed(n, decl);
    } else if ((d->kind == DECL_TYPEDEF && d->left_out) || d->anonymous_member) {
        bindings_visit_decl(d, bindings_mark_written_needs, n);
    }
}

// What bindings_find_skipped looks for a skipped declaration with.
struct Bindings_Skipped_Use {
    const Bindings *b;
    s32 found;
};

// The first declaration a use of `decl` reaches that is skipped, through
// typedefs written as what they name and anonymous members' fields, in
// the context's `found`; -1 for none. An enum with no name is used as its
// integer type, which needs nothing written.
static void bindings_find_skipped(void *context, s32 decl) {
    Bindings_Skipped_Use *use = (Bindings_Skipped_Use *)context;
    if (use->found >= 0) return;
    const Bind_Decl *d = &use->b->decls.data[decl];
    if (d->kind == DECL_TYPEDEF && d->left_out) {
        bindings_visit_type(d->type, bindings_find_skipped, use);
    } else if (d->anonymous_member) {
        bindings_visit_decl(d, bindings_find_skipped, use);
    } else if (d->skip_reason.count && !(d->kind == DECL_ENUM && !d->rig_name.count)) {
        use->found = decl;
    }
}

// Whether declaration `i` is written (spec 10.10): bound, not left out,
// and, for one written after or in another record, that one is too.
static bool bindings_written(const Bindings *b, s32 i) {
    const Bind_Decl *d = &b->decls.data[i];
    if (d->left_out || d->skip_reason.count) return false;
    return d->outer < 0 || bindings_written(b, d->outer);
}

// Whether enum `d`'s members' values are unsigned, as its integer type is:
// a _Bool's are (clang's signed value of true is -1, its one bit
// sign-extended).
static bool bindings_members_unsigned(const Bind_Decl *d) {
    return d->integer && (d->integer->kind == C_BOOL || (d->integer->kind == C_INT && !d->integer->is_signed));
}

// Whether macro `macro`'s value is enum `e`'s member `m`'s, as Rig writes
// both: the same integer.
static bool bindings_macro_is_member(const Bind_Decl *macro, const Bind_Decl *e, const C_Enum_Member *m) {
    const C_Value *v = &macro->value;
    if (v->kind != VALUE_INT && v->kind != VALUE_UNSIGNED) return false;
    if (bindings_members_unsigned(e)) {
        return v->kind == VALUE_UNSIGNED ? v->u == m->unsigned_value : v->i >= 0 && (u64)v->i == m->unsigned_value;
    }
    return v->kind == VALUE_INT ? v->i == m->value : m->value >= 0 && v->u == (u64)m->value;
}

// What isn't bound (spec 10.10): each declaration's own reason, then what
// uses a skipped declaration, until nothing more is. A system header's type
// that none of the header's own declarations needs is left out, said
// nowhere, before the uses are looked at: one that is needed and skipped is
// listed, for the declarations its skipping skips. Last, a system header's
// type that only skipped declarations needed is left out too, so only what
// is written decides what of the system headers is. And a macro whose value
// is a written enum's member's of its name, C's #define PROTO_IP PROTO_IP
// that lets #ifdef test for the member, is left out, said nowhere: the
// member's constant declares that name with that value already.
static void bindings_choose_skips(Bindings_Namer *n) {
    Bindings *b = n->b;
    s32 count = (s32)b->decls.count;
    // What is left out has no reasons of its own: an anonymous member's are
    // its record's, a typedef written as what it names has that one's.
    for (s32 i = 0; i < count; i++) {
        if (!b->decls[i].left_out) b->decls[i].skip_reason = bindings_own_reason(n, i);
    }
    for (s32 i = 0; i < count; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (!d->from_system && !d->skip_reason.count && !bindings_unnameable(n, i)) {
            bindings_visit_decl(d, bindings_mark_needed, n);
        }
    }
    for (s32 i = 0; i < count; i++) {
        if (b->decls[i].from_system && !n->needed[i]) b->decls[i].left_out = true;
    }
    for (bool more = true; more;) {
        more = false;
        for (s32 i = 0; i < count; i++) {
            Bind_Decl *d = &b->decls[i];
            if (d->skip_reason.count || d->left_out) continue;
            Bindings_Skipped_Use use = {b, -1};
            bindings_visit_decl(d, bindings_find_skipped, &use);
            if (use.found < 0) continue;
            d->skip_reason = string_printf(n->a, "it uses '" STR_FMT "', which is skipped",
                                           STR_ARG(b->decls[use.found].shown_name));
            more = true;
        }
    }
    for (s32 i = 0; i < count; i++) n->needed[i] = false;
    for (s32 i = 0; i < count; i++) {
        if (!b->decls[i].from_system && bindings_written(b, i)) {
            bindings_visit_decl(&b->decls[i], bindings_mark_written_needs, n);
        }
    }
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *d = &b->decls[i];
        if (d->from_system && !d->skip_reason.count && !n->needed[i]) d->left_out = true;
    }
    for (s32 i = 0; i < count; i++) {
        Bind_Decl *macro = &b->decls[i];
        if (macro->kind != DECL_MACRO || !bindings_written(b, i)) continue;
        for (s32 e = 0; e < count && !macro->left_out; e++) {
            const Bind_Decl *d = &b->decls[e];
            if (d->kind != DECL_ENUM || !bindings_written(b, e)) continue;
            for (s64 k = 0; k < d->members.count; k++) {
                const C_Enum_Member *m = &d->members.data[k];
                if (string_eq(m->name, macro->c_name) && bindings_macro_is_member(macro, d, m)) macro->left_out = true;
            }
        }
    }
}

// Rig names for a list of C names, `names`, in place in `rig_names`, unique
// among them (spec 10.10): each C name that is an identifier Rig doesn't
// keep stays; a reserved one gets a trailing _, as many as make it unique,
// and so does `generated`'s name for each C name that is empty or isn't an
// identifier, when it's one of the others (argN, _bitfields_N). `taken`
// holds the names already used where these go (an anonymous member's
// record's fields), and gets these. `top_level` for an enum's members,
// which are top-level constants too.
static void bindings_unique_names(Bindings_Namer *n, Table<s32> *taken, String *names, String *rig_names, s64 count,
                                  String *generated, bool top_level = false) {
    for (s64 k = 0; k < count; k++) {
        if (bindings_is_identifier(names[k]) && !bindings_name_kept(n, names[k], top_level)) {
            table_put(taken, names[k], 1);
        }
    }
    for (s64 k = 0; k < count; k++) {
        String name = names[k];
        if (bindings_is_identifier(name) && !bindings_name_kept(n, name, top_level)) {
            rig_names[k] = name;
            continue;
        }
        String candidate = bindings_is_identifier(name) ? name : generated[k];
        if (!candidate.count) continue;  // no name, none given (a bit-field's after a run's first)
        while (bindings_name_kept(n, candidate, top_level) || table_get(taken, candidate)) {
            candidate = string_printf(n->a, STR_FMT "_", STR_ARG(candidate));
        }
        table_put(taken, candidate, 1);
        rig_names[k] = candidate;
    }
}

static void bindings_name_type(Bindings_Namer *n, C_Type *t);

// A function's parameters' Rig names (spec 10.10): its C names, each one
// without a name argN, N its position from 1; for a function pointer's
// type (`unnamed_as_arg` false), only when C names every one, else none.
static void bindings_name_params(Bindings_Namer *n, C_Type *f, bool unnamed_as_arg) {
    s64 count = f->params.count;
    bool all_named = true;
    for (s64 k = 0; k < count; k++) all_named = all_named && bindings_is_identifier(f->params[k].name);
    String *names = arena_new_array<String>(n->a, count ? count : 1);
    String *rig_names = arena_new_array<String>(n->a, count ? count : 1);
    String *generated = arena_new_array<String>(n->a, count ? count : 1);
    for (s64 k = 0; k < count; k++) {
        names[k] = f->params[k].name;
        rig_names[k] = {};
        generated[k] = string_printf(n->a, "arg%lld", (long long)(k + 1));
    }
    if (unnamed_as_arg || all_named) {
        Table<s32> taken = {};
        bindings_unique_names(n, &taken, names, rig_names, count, generated);
        table_free(&taken);
    }
    for (s64 k = 0; k < count; k++) {
        f->params[k].rig_name = rig_names[k];
        bindings_name_type(n, f->params[k].type);
    }
    bindings_name_type(n, f->result);
}

// The parameters' names of every function pointer's type in `t`.
static void bindings_name_type(Bindings_Namer *n, C_Type *t) {
    if (!t) return;
    if (t->kind == C_POINTER || t->kind == C_ARRAY) bindings_name_type(n, t->element);
    if (t->kind == C_FUNCTION) bindings_name_params(n, t, false);
}

// The Rig names of a record's fields (spec 10.10), those of its anonymous
// members' records among them, which Rig reaches as the record's own, so
// all are unique together, in `taken`: C's, a reserved one with a trailing
// _, and so one that a shared member's record gives its own field, in
// `shared`, and each run of bit-fields' _bitfields_N, N counting the
// record's runs from 0, on the run's first bit-field, each piece of a split
// run its own, so a run may end at a bit-field (a run that keeps no byte
// has none: one of : 0 bit-fields alone, where C leaves no padding that Rig
// wouldn't, bindings_bitfield_run).
static void bindings_name_fields(Bindings_Namer *n, s32 i, Table<s32> *taken, Table<s32> *shared, s64 *runs) {
    Bind_Decl *d = &n->b->decls[i];
    s64 count = d->fields.count;
    String *names = arena_new_array<String>(n->a, count ? count : 1);
    String *rig_names = arena_new_array<String>(n->a, count ? count : 1);
    String *generated = arena_new_array<String>(n->a, count ? count : 1);
    for (s64 k = 0; k < count; k++) {
        const C_Field *f = &d->fields[k];
        names[k] = f->bit_width >= 0 ? String{} : f->name;  // a bit-field's own name isn't Rig's
        rig_names[k] = generated[k] = {};
        // A C name a shared member's record gives one of its fields already
        // is renamed as a reserved one is: context__ after its context_.
        if (names[k].count && table_get(shared, names[k])) {
            generated[k] = names[k];
            names[k] = {};
        }
    }
    for (s64 k = 0; k < count;) {
        if (d->fields[k].bit_width < 0) {
            k++;
            continue;
        }
        Bindings_Bitfield_Run run = bindings_bitfield_run(n->b, d, k);
        if (run.count) generated[k] = string_printf(n->a, "_bitfields_%lld", (long long)(*runs)++);
        k = run.end;
    }
    bindings_unique_names(n, taken, names, rig_names, count, generated);
    for (s64 k = 0; k < count; k++) {
        C_Field *f = &d->fields[k];
        f->rig_name = rig_names[k];
        // A shared member's fields keep its record's names, in `taken`
        // already (bindings_take_field_names).
        if (bindings_is_shared_member(n->b, f)) continue;
        if (bindings_is_anonymous_member(n->b, f)) {
            bindings_name_fields(n, f->type->decl, taken, shared, runs);
            f->rig_name = {};
            continue;
        }
        bindings_name_type(n, f->type);
    }
}

// The Rig names a shared member's record, `i`, gives its fields, its own
// anonymous members' among them (bindings_is_shared_member), in `names`,
// each with `owner`, the record the shared member holds. One there already
// is another shared member's, which `clash`, when not null, gets the first
// of as a reason (bindings_shared_clash).
static void bindings_take_written_names(Bindings_Namer *n, s32 i, s32 owner, Table<s32> *names, String *clash) {
    const Bind_Decl *d = &n->b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (bindings_is_anonymous_member(n->b, f)) {
            bindings_take_written_names(n, f->type->decl, owner, names, clash);
            continue;
        }
        if (!f->rig_name.count) continue;
        s32 *earlier = table_get(names, f->rig_name);
        if (!earlier) {
            table_put(names, f->rig_name, owner);
        } else if (clash && !clash->count) {
            *clash = string_printf(n->a, "its anonymous members '" STR_FMT "' and '" STR_FMT "' both have '" STR_FMT
                                   "'",
                                   STR_ARG(n->b->decls[*earlier].shown_name), STR_ARG(n->b->decls[owner].shown_name),
                                   STR_ARG(f->rig_name));
        }
    }
}

// The Rig names the records record `i`'s shared members hold give their
// fields (bindings_take_written_names), its anonymous members' among them,
// in `shared`, and the first two of them give alike, as a reason, in `clash`.
static void bindings_take_shared_names(Bindings_Namer *n, s32 i, Table<s32> *shared, String *clash) {
    const Bind_Decl *d = &n->b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (bindings_is_shared_member(n->b, f)) {
            bindings_take_written_names(n, f->type->decl, f->type->decl, shared, clash);
        } else if (bindings_is_anonymous_member(n->b, f)) {
            bindings_take_shared_names(n, f->type->decl, shared, clash);
        }
    }
}

// The C names a record's fields have, its anonymous members' among them,
// that Rig keeps as they are: taken before any is renamed, so a renamed
// field never takes one of them. A shared member's fields are taken by
// the Rig names its record gives them, which keeps them.
static void bindings_take_field_names(Bindings_Namer *n, s32 i, Table<s32> *taken) {
    const Bind_Decl *d = &n->b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width < 0 && bindings_is_identifier(f->name) && !rig_name_reserved(f->name, &n->preload)) {
            table_put(taken, f->name, 1);
        }
        if (bindings_is_shared_member(n->b, f)) {
            bindings_take_written_names(n, f->type->decl, f->type->decl, taken, nullptr);
        } else if (bindings_is_anonymous_member(n->b, f)) {
            bindings_take_field_names(n, f->type->decl, taken);
        }
    }
}

static void bindings_name_record(Bindings_Namer *n, s32 i);

// Names the records record `i`'s shared members hold, its anonymous
// members' among them.
static void bindings_name_shared_records(Bindings_Namer *n, s32 i) {
    const Bind_Decl *d = &n->b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (bindings_is_shared_member(n->b, f)) {
            bindings_name_record(n, f->type->decl);
        } else if (bindings_is_anonymous_member(n->b, f)) {
            bindings_name_shared_records(n, f->type->decl);
        }
    }
}

// Names record `i`'s fields (bindings_name_fields), once, after those of
// each record a shared member of it holds, whose names it takes.
static void bindings_name_record(Bindings_Namer *n, s32 i) {
    if (n->fields_named[i]) return;
    n->fields_named[i] = true;
    bindings_name_shared_records(n, i);
    // A record whose shared members give a field one name is skipped
    // (bindings_shared_clash), so its own fields' names aren't written.
    Table<s32> shared = {};
    String clash = {};
    bindings_take_shared_names(n, i, &shared, &clash);
    Table<s32> taken = {};
    s64 runs = 0;
    bindings_take_field_names(n, i, &taken);
    bindings_name_fields(n, i, &taken, &shared, &runs);
    table_free(&taken);
    table_free(&shared);
}

// Why record `i` can't be written (spec 10.10), or {}: the records two of
// its shared members hold give a field one Rig name, which it would declare
// twice, "its anonymous members 'A' and 'B' both have '_bitfields_0'".
static String bindings_shared_clash(Bindings_Namer *n, s32 i) {
    bindings_name_shared_records(n, i);
    Table<s32> shared = {};
    String clash = {};
    bindings_take_shared_names(n, i, &shared, &clash);
    table_free(&shared);
    return clash;
}

// The names inside what is written: fields, parameters and members.
static void bindings_name_members(Bindings_Namer *n) {
    Bindings *b = n->b;
    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        Bind_Decl *d = &b->decls[i];
        if (!bindings_written(b, i)) continue;
        switch (d->kind) {
        case DECL_STRUCT:
        case DECL_UNION:
            bindings_name_record(n, i);
            break;
        case DECL_ENUM: {
            s64 count = d->members.count;
            String *names = arena_new_array<String>(n->a, count ? count : 1);
            String *rig_names = arena_new_array<String>(n->a, count ? count : 1);
            String *generated = arena_new_array<String>(n->a, count ? count : 1);
            // A member the options file renames has that name, which is a
            // Rig name already (bindings_read_options).
            for (s64 k = 0; k < count; k++) {
                names[k] = d->members[k].renamed.count ? d->members[k].renamed : d->members[k].name;
                rig_names[k] = generated[k] = {};
            }
            Table<s32> taken = {};
            bindings_unique_names(n, &taken, names, rig_names, count, generated, true);
            table_free(&taken);
            for (s64 k = 0; k < count; k++) d->members[k].rig_name = rig_names[k];
            break;
        }
        case DECL_FUNCTION:
            bindings_name_params(n, d->type, true);
            break;
        case DECL_TYPEDEF:
            bindings_name_type(n, d->type);
            break;
        default:
            break;
        }
    }
}

// What a declaration is, for the messages of two declarations of one Rig
// name and of the options file: "a struct", "a function"...; `member` for
// an enum's member's constant.
static const char *bindings_kind_text(const Bind_Decl *d, bool member) {
    if (member) return "an enum member";
    switch (d->kind) {
    case DECL_STRUCT:
        return "a struct";
    case DECL_UNION:
        return "a union";
    case DECL_ENUM:
        return "an enum";
    case DECL_TYPEDEF:
        return "a typedef";
    case DECL_FUNCTION:
        return "a function";
    case DECL_VARIABLE:
        return "a variable";
    case DECL_MACRO:
        return "a macro";
    }
    return "a declaration";
}

// A top-level name the file declares: a declaration's, or an enum
// member's constant's (`member` its index, else -1).
struct Bindings_Top_Name {
    s32 decl;
    s32 member;
};

// A line of the options file as messages show it (below).
static String bindings_option_target(Arena *a, const Bindings_Option *o);

// The options file's rename that gives a top-level name its Rig name: its
// own, or, for a struct written under its typedef's name, the typedef's;
// null when it's named after its C name.
static const Bindings_Option *bindings_rename_of(const Bindings_Namer *n, Bindings_Top_Name name) {
    const Bind_Decl *d = &n->b->decls[name.decl];
    if (name.member >= 0) return d->members.data[name.member].rename_option;
    if (d->rename_option) return d->rename_option;
    s32 merged = n->merged.data[name.decl];
    return merged >= 0 ? n->b->decls.data[merged].rename_option : nullptr;
}

// Names that collide (spec 10.10): two top-level names alike, or one that
// is --library's, in the header's order, the first said. A name the options
// file gives is said by its line, the one to change, since renaming it
// again would be a second line for one target. False with *error.
static bool bindings_check_collisions(Bindings_Namer *n, String library, String *error) {
    Bindings *b = n->b;
    Table<s32> seen = {};
    Array<Bindings_Top_Name> names = {};
    bool ok = true;
    for (s32 i = 0; i < (s32)b->decls.count && ok; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (!bindings_written(b, i)) continue;
        Array<Bindings_Top_Name> here = {};
        if (d->rig_name.count) array_add(&here, Bindings_Top_Name{i, -1});
        if (d->kind == DECL_ENUM) {
            for (s32 k = 0; k < (s32)d->members.count; k++) array_add(&here, Bindings_Top_Name{i, k});
        }
        for (s64 k = 0; k < here.count && ok; k++) {
            Bindings_Top_Name name = here[k];
            String rig = name.member >= 0 ? d->members.data[name.member].rig_name : d->rig_name;
            String c = name.member >= 0 ? d->members.data[name.member].name : d->shown_name;
            const Bindings_Option *rename = bindings_rename_of(n, name);
            if (string_eq(rig, library) && rename) {
                *error = string_printf(n->a, STR_FMT ":%d: '" STR_FMT "' is renamed to '" STR_FMT
                                       "', --library's name; choose another name",
                                       STR_ARG(b->options_shown), (int)rename->line,
                                       STR_ARG(bindings_option_target(n->a, rename)), STR_ARG(library));
                ok = false;
            } else if (string_eq(rig, library)) {
                *error = string_printf(n->a, "--library " STR_FMT " names " STR_FMT "'s '" STR_FMT
                                       "' too; choose another library name",
                                       STR_ARG(library), STR_ARG(b->header_name), STR_ARG(c));
                ok = false;
            } else if (s32 *other = table_get(&seen, rig)) {
                Bindings_Top_Name first = names[*other];
                const Bind_Decl *f = &b->decls[first.decl];
                String first_c = first.member >= 0 ? f->members.data[first.member].name : f->shown_name;
                // The rename that would part them: the options file's line
                // that gives either its name, else, by its tag's keyword, a
                // tag's that is the name, whichever comes first, since one
                // without a tag renames every declaration of the C name, a
                // member of it too; else the first's, by its C name.
                const Bindings_Option *renamed = bindings_rename_of(n, first);
                if (!renamed) renamed = rename;
                String part = {};
                if (renamed) {
                    part = string_printf(n->a, "change the rename on " STR_FMT ":%d", STR_ARG(b->options_shown),
                                         (int)renamed->line);
                } else {
                    const char *tag = "";
                    String target = first_c;
                    const Bind_Decl *tagged = nullptr;
                    if (first.member < 0 && f->is_tag && n->merged[first.decl] < 0 && f->c_name.count) {
                        tagged = f;
                    } else if (name.member < 0 && d->is_tag && n->merged[name.decl] < 0 && d->c_name.count) {
                        tagged = d;
                        target = c;
                    }
                    if (tagged) {
                        tag = tagged->kind == DECL_STRUCT ? "struct " : tagged->kind == DECL_UNION ? "union " : "enum ";
                    }
                    part = string_printf(n->a, "rename one with the options file, as in rename %s" STR_FMT " " STR_FMT
                                         "_t",
                                         tag, STR_ARG(target), STR_ARG(target));
                }
                *error = string_printf(n->a, STR_FMT "'s '" STR_FMT "' (%s) and '" STR_FMT
                                       "' (%s) would both be '" STR_FMT "' in Rig; " STR_FMT,
                                       STR_ARG(b->header_name), STR_ARG(first_c),
                                       bindings_kind_text(f, first.member >= 0), STR_ARG(c),
                                       bindings_kind_text(d, name.member >= 0), STR_ARG(rig), STR_ARG(part));
                ok = false;
            } else {
                table_put(&seen, rig, (s32)names.count);
                array_add(&names, name);
            }
        }
        array_free(&here);
    }
    array_free(&names);
    table_free(&seen);
    return ok;
}

bool bindings_name(Arena *a, Bindings *b, String library, Array<String> preload_names, String *error) {
    *error = {};
    Bindings_Namer n = {};
    n.a = a;
    n.b = b;
    n.preload = preload_names;
    for (s64 i = 0; i < b->decls.count; i++) {
        array_add(&n.container, -1);
        array_add(&n.merged, -1);
        array_add(&n.merged_into, -1);
        array_add(&n.needed, false);
        array_add(&n.fields_named, false);
        array_add(&n.empty_inside, -2);
    }
    bindings_find_containers(&n);
    bindings_find_merges(&n);
    bindings_choose_names(&n);
    bindings_choose_skips(&n);
    bindings_name_members(&n);
    bool ok = bindings_check_collisions(&n, library, error);
    array_free(&n.container);
    array_free(&n.merged);
    array_free(&n.merged_into);
    array_free(&n.needed);
    array_free(&n.fields_named);
    array_free(&n.empty_inside);
    return ok;
}

// ---------------------------------------------------------------------------
// The options file (bindings_read_options, bindings_apply_options, spec
// 10.10 and Appendix A.5)

// Whether `word` is struct, union or enum: a tag's keyword, before a C
// name that is a tag.
static bool bindings_is_tag_word(String word) {
    return string_eq(word, str("struct")) || string_eq(word, str("union")) || string_eq(word, str("enum"));
}

// Whether `word` is a C name as the options file writes one: an
// identifier, and not a tag's keyword, which `skip struct` would otherwise
// take for a name.
static bool bindings_is_c_name(String word) {
    return bindings_is_identifier(word) && !bindings_is_tag_word(word);
}

// Whether `text` is one Rig type written without white space, as far as
// the options file checks it before the text it's written into does: names,
// numbers, *, ., -> and #c_call, the one directive a type has, and brackets
// and parentheses that match, a ',' or ':' only inside parentheses, as a
// procedure type's parameters have them. So it can't end its place in the
// text early, as s32;, s32) and s32,y:s32 would, adding to it what Rig would
// read as more fields or parameters, nor hold a #run that would run while
// it's checked; whether it is a type, and of C's size, the layout check
// says (bindings_check).
static bool bindings_is_type_text(String text) {
    if (!text.count) return false;
    u8 open[64];  // the brackets open, innermost last
    s64 depth = 0;
    for (s64 i = 0; i < text.count; i++) {
        u8 c = text.data[i];
        if (is_letter(c) || is_digit(c) || c == '*' || c == '.') continue;
        if (c == '-') {
            // -> alone: a '-' or a '>' by itself is no part of a type.
            if (i + 1 >= text.count || text.data[i + 1] != '>') return false;
            i++;
        } else if (c == '#') {
            String directive = str("#c_call");
            s64 end = i + directive.count;
            if (end > text.count || !string_eq(string_slice(text, i, directive.count), directive)) return false;
            if (end < text.count && (is_letter(text.data[end]) || is_digit(text.data[end]))) return false;
            i = end - 1;
        } else if (c == '(' || c == '[') {
            if (depth == (s64)sizeof open) return false;
            open[depth++] = c;
        } else if (c == ')' || c == ']') {
            if (!depth || open[depth - 1] != (c == ')' ? '(' : '[')) return false;
            depth--;
        } else if (c != ',' && c != ':') {
            return false;
        } else if (!depth || open[depth - 1] != '(') {
            return false;
        }
    }
    return depth == 0;
}

// A line's target, as messages show it: `struct stat`, `TraceLog`,
// `IsKeyDown.key`, in the arena.
static String bindings_option_target(Arena *a, const Bindings_Option *o) {
    if (o->kind == OPTION_TYPE) {
        return string_printf(a, STR_FMT "." STR_FMT, STR_ARG(o->name), STR_ARG(o->member));
    }
    if (o->tag.count) return string_printf(a, STR_FMT " " STR_FMT, STR_ARG(o->tag), STR_ARG(o->name));
    return o->name;
}

bool bindings_read_options(Arena *a, String shown, String text, Array<String> preload_names,
                           Array<Bindings_Option> *options, String *error) {
    *options = {};
    *error = {};
    // A UTF-8 byte order mark first, which some Windows editors write, is
    // skipped, as rig.lock's is (project_read_lock).
    if (text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0) text = string_slice(text, 3, text.count - 3);
    String message = {};
    s32 number = 0;
    for (s64 start = 0; start < text.count && !message.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, start, end - start);
        start = end + 1;
        number++;
        // Four words at most are a line's; a fifth is counted, and wrong.
        // Split as rig.lock's (load.cpp's lock_words, which the unity build
        // has before this file), a \r among the blanks.
        String words[5] = {};
        s64 n = lock_words(line, words, 5);
        if (n == 0 || words[0].data[0] == '#') continue;  // blank, or a comment
        Bindings_Option o = {};
        o.line = number;
        String first = words[0];
        if (string_eq(first, str("skip"))) {
            o.kind = OPTION_SKIP;
            if (n == 2 && bindings_is_c_name(words[1])) {
                o.name = words[1];
            } else if (n == 3 && bindings_is_tag_word(words[1]) && bindings_is_c_name(words[2])) {
                o.tag = words[1];
                o.name = words[2];
            } else {
                message = str("'skip' takes one C name, as in skip TraceLog");
            }
        } else if (string_eq(first, str("rename"))) {
            o.kind = OPTION_RENAME;
            if (n == 3 && bindings_is_c_name(words[1])) {
                o.name = words[1];
                o.value = words[2];
            } else if (n == 4 && bindings_is_tag_word(words[1]) && bindings_is_c_name(words[2])) {
                o.tag = words[1];
                o.name = words[2];
                o.value = words[3];
            } else {
                message = str("'rename' takes a C name and a Rig name, as in rename CloseWindow close_window");
            }
            if (!message.count && !bindings_is_identifier(o.value)) {
                message = string_printf(a, "'" STR_FMT "' isn't a Rig name", STR_ARG(load_shown_name(a, o.value)));
            } else if (const char *why = message.count ? nullptr : bindings_kept_why(o.value, preload_names)) {
                message = string_printf(a, "'" STR_FMT "' %s; a name needs another", STR_ARG(o.value), why);
            }
        } else if (string_eq(first, str("type"))) {
            o.kind = OPTION_TYPE;
            // FUNC.PARAM: one '.', a C name on each side.
            s64 dot = -1, dots = 0;
            for (s64 i = 0; n == 3 && i < words[1].count; i++) {
                if (words[1].data[i] != '.') continue;
                dot = i;
                dots++;
            }
            if (dots == 1) {
                o.name = string_slice(words[1], 0, dot);
                o.member = string_slice(words[1], dot + 1, words[1].count - dot - 1);
                o.value = words[2];
            }
            if (dots != 1 || !bindings_is_c_name(o.name) || !bindings_is_c_name(o.member)) {
                message = str("'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key "
                              "KeyboardKey");
            } else if (!bindings_is_type_text(o.value)) {
                message = string_printf(a, "'" STR_FMT "' isn't one Rig type, as in *Color or [4]u8",
                                        STR_ARG(load_shown_name(a, o.value)));
            }
        } else {
            message = string_printf(a, "unknown option '" STR_FMT "'; the options are skip, type and rename",
                                    STR_ARG(load_shown_name(a, first)));
        }
        // One line for each target: a skip and a rename of one C name (and
        // tag) are for one, and so are two types for one FUNC.PARAM.
        for (s64 k = 0; k < options->count && !message.count; k++) {
            const Bindings_Option *e = &options->data[k];
            bool same = (e->kind == OPTION_TYPE) == (o.kind == OPTION_TYPE) && string_eq(e->tag, o.tag) &&
                        string_eq(e->name, o.name) && string_eq(e->member, o.member);
            if (!same) continue;
            const char *done = e->kind == OPTION_SKIP ? "is skipped" : e->kind == OPTION_RENAME ? "is renamed"
                                                                                                : "is given a type";
            message = string_printf(a, "'" STR_FMT "' %s on line %d already", STR_ARG(bindings_option_target(a, &o)),
                                    done, (int)e->line);
        }
        if (message.count) break;
        o.tag = string_copy(a, o.tag);
        o.name = string_copy(a, o.name);
        o.member = string_copy(a, o.member);
        o.value = string_copy(a, o.value);
        array_add(options, o);
    }
    if (!message.count) return true;
    *error = string_printf(a, STR_FMT ":%d: " STR_FMT, STR_ARG(shown), (int)number, STR_ARG(message));
    return false;
}

// Whether the struct, union or enum `d` is the one a line's tag says.
static bool bindings_tag_matches(const Bind_Decl *d, String tag) {
    if (!d->is_tag) return false;
    if (string_eq(tag, str("struct"))) return d->kind == DECL_STRUCT;
    if (string_eq(tag, str("union"))) return d->kind == DECL_UNION;
    return d->kind == DECL_ENUM;
}

// Whether a declaration can be named by the options file: one with a C
// name of its own (an anonymous member, a record named after its field,
// and an enum with no tag have none).
static bool bindings_option_named(const Bind_Decl *d, String name) {
    return !d->anonymous_member && d->c_name.count && string_eq(d->c_name, name);
}

// Whether an enum of the model has a member named `name`.
static bool bindings_has_member(const Bindings *b, String name) {
    for (s64 i = 0; i < b->decls.count; i++) {
        const Bind_Decl *d = &b->decls.data[i];
        if (d->kind != DECL_ENUM) continue;
        for (s64 k = 0; k < d->members.count; k++) {
            if (string_eq(d->members.data[k].name, name)) return true;
        }
    }
    return false;
}

// The struct or union declaration `i` names: itself, or, for a typedef,
// what it names, through typedefs. -1 when it names none.
static s32 bindings_record_of(const Bindings *b, s32 i) {
    const Bind_Decl *d = &b->decls.data[i];
    while (d->kind == DECL_TYPEDEF && d->type && d->type->kind == C_NAMED) {
        i = d->type->decl;
        d = &b->decls.data[i];
    }
    return bindings_is_record(d) ? i : -1;
}

// The field of record `i` named `name` in C, or one of its anonymous
// members' (whose fields Rig reaches as its own), or null.
static C_Field *bindings_option_field(Bindings *b, s32 i, String name) {
    Bind_Decl *d = &b->decls[i];
    for (s64 k = 0; k < d->fields.count; k++) {
        C_Field *f = &d->fields[k];
        if (f->name.count && string_eq(f->name, name)) return f;
        if (bindings_is_anonymous_member(b, f)) {
            if (C_Field *found = bindings_option_field(b, f->type->decl, name)) return found;
        }
    }
    return nullptr;
}

// Why a skip or rename line has no target in the model, or {}: no
// declaration of its name, one of another kind than its tag says, for a
// skip, an enum's member, which can't be left out of its enum alone, and
// for a rename, a typedef that names void, which Rig writes as void itself
// wherever it's used (bindings_choose_names), so no name of its own would
// be written.
static String bindings_option_missing(Arena *a, const Bindings *b, const Bindings_Option *o) {
    s32 named = -1;
    bool matched = false, names_void = false;
    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        const Bind_Decl *d = &b->decls.data[i];
        if (!bindings_option_named(d, o->name)) continue;
        if (named < 0) named = i;
        matched = matched || !o->tag.count || bindings_tag_matches(d, o->tag);
        names_void = names_void || (d->kind == DECL_TYPEDEF && d->type && bindings_is_void(b, d->type));
    }
    bool member = bindings_has_member(b, o->name);
    if (!o->tag.count && o->kind == OPTION_SKIP && member) {
        return string_printf(a, "'" STR_FMT "' is an enum member, which skip can't leave out alone; skip its enum",
                             STR_ARG(o->name));
    }
    if (!o->tag.count && o->kind == OPTION_RENAME && names_void) {
        return string_printf(a, "'" STR_FMT "' names void, which Rig writes as itself, so it can't be renamed",
                             STR_ARG(o->name));
    }
    if (matched || (!o->tag.count && member)) return {};
    if (o->tag.count && (named >= 0 || member)) {
        const char *what = named >= 0 ? bindings_kind_text(&b->decls.data[named], false) : "an enum member";
        return string_printf(a, "'" STR_FMT "' is %s, not %s " STR_FMT, STR_ARG(o->name), what,
                             string_eq(o->tag, str("enum")) ? "an" : "a", STR_ARG(o->tag));
    }
    return string_printf(a, STR_FMT " declares no '" STR_FMT "'", STR_ARG(b->header_name),
                         STR_ARG(bindings_option_target(a, o)));
}

// Applies a type line, pointing its parameter, result or field at it
// (spec 10.10): FUNC a function's C name, STRUCT a struct's or union's tag
// or a typedef's name; a parameter by its C name, or, when none has it,
// argN for one C leaves unnamed. Why it can't be applied, or {}. A
// parameter or result has one name a line can give, which
// bindings_read_options allows once, so none has a line already; a field
// may, reached through its struct's tag and a typedef's name.
static String bindings_apply_type(Arena *a, Bindings *b, const Bindings_Option *o) {
    s32 named = -1, function = -1, record = -1;
    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        const Bind_Decl *d = &b->decls[i];
        if (!bindings_option_named(d, o->name)) continue;
        if (named < 0) named = i;
        if (d->kind == DECL_FUNCTION && function < 0) function = i;
        if (d->kind != DECL_FUNCTION && record < 0) record = bindings_record_of(b, i);
    }
    String target = bindings_option_target(a, o);
    if (function < 0 && record < 0) {
        if (named >= 0 || bindings_has_member(b, o->name)) {
            const char *what = named >= 0 ? bindings_kind_text(&b->decls[named], false) : "an enum member";
            return string_printf(a, "'" STR_FMT "' is %s, not a function, a struct or a union", STR_ARG(o->name), what);
        }
        return string_printf(a, STR_FMT " declares no '" STR_FMT "'", STR_ARG(b->header_name), STR_ARG(o->name));
    }
    if (string_eq(o->member, str("return"))) {
        if (function < 0) {
            return string_printf(a, "'" STR_FMT "' is %s, not a function", STR_ARG(o->name),
                                 bindings_kind_text(&b->decls[named], false));
        }
        Bind_Decl *d = &b->decls[function];
        if (bindings_is_void(b, d->type->result)) {
            return string_printf(a, "'" STR_FMT "' returns void, which 'type' can't change", STR_ARG(o->name));
        }
        RIG_ASSERT(!d->result_option);
        d->result_option = o;
        return {};
    }
    if (function >= 0) {
        // By its C name first, so void f(int, int arg1);'s arg1 is the one
        // C names so; then argN for one C leaves unnamed.
        C_Type *f = b->decls[function].type;
        C_Param *p = nullptr;
        for (s64 k = 0; k < f->params.count && !p; k++) {
            if (string_eq(f->params[k].name, o->member)) p = &f->params[k];
        }
        for (s64 k = 0; k < f->params.count && !p; k++) {
            String generated = string_printf(a, "arg%lld", (long long)(k + 1));
            if (!f->params[k].name.count && string_eq(generated, o->member)) p = &f->params[k];
        }
        if (p) {
            RIG_ASSERT(!p->type_option);
            p->type_option = o;
            return {};
        }
    }
    C_Field *field = record >= 0 ? bindings_option_field(b, record, o->member) : nullptr;
    if (!field) {
        return string_printf(a, "'" STR_FMT "' has no %s '" STR_FMT "'", STR_ARG(o->name),
                             function >= 0 ? "parameter" : "field", STR_ARG(o->member));
    }
    if (field->bit_width >= 0) {
        return string_printf(a, "'" STR_FMT "' is a bit-field, which has no field of its own in Rig", STR_ARG(target));
    }
    if (field->type_option) {
        return string_printf(a, "'" STR_FMT "' is given a type on line %d already", STR_ARG(target),
                             (int)field->type_option->line);
    }
    field->type_option = o;
    return {};
}

bool bindings_apply_options(Arena *a, Bindings *b, String shown, Array<Bindings_Option> options, String *error) {
    *error = {};
    b->options_shown = shown;
    // A copy, which the parameters, results and fields point into: made
    // whole before any points into it.
    b->options = {};
    for (s64 k = 0; k < options.count; k++) array_add(&b->options, options[k]);
    // In the file's order: each line's target found, a type line's
    // applied, the first that has none said.
    for (s64 k = 0; k < b->options.count; k++) {
        const Bindings_Option *o = &b->options[k];
        String why = o->kind == OPTION_TYPE ? bindings_apply_type(a, b, o) : bindings_option_missing(a, b, o);
        if (why.count) {
            *error = string_printf(a, STR_FMT ":%d: " STR_FMT, STR_ARG(shown), (int)o->line, STR_ARG(why));
            return false;
        }
    }
    // Then the skips and renames, those without a tag first, so that one
    // with a tag is what its declaration takes, wherever it is in the file.
    String file = path_last_name(shown, HOST_IS_WINDOWS);
    for (s32 tagged = 0; tagged < 2; tagged++) {
        for (s64 k = 0; k < b->options.count; k++) {
            const Bindings_Option *o = &b->options[k];
            if (o->kind == OPTION_TYPE || (o->tag.count > 0) != (tagged == 1)) continue;
            String reason = string_printf(a, "skipped by " STR_FMT ":%d", STR_ARG(file), (int)o->line);
            for (s32 i = 0; i < (s32)b->decls.count; i++) {
                Bind_Decl *d = &b->decls[i];
                if (!bindings_option_named(d, o->name) || (tagged && !bindings_tag_matches(d, o->tag))) continue;
                if (tagged) {
                    // A tag's own line takes the place of one without a
                    // tag. (A tag has no reason of the reader's.)
                    d->skip_reason = {};
                    d->renamed = {};
                    d->rename_option = nullptr;
                }
                if (o->kind == OPTION_SKIP) d->skip_reason = reason;
                if (o->kind == OPTION_RENAME) {
                    d->renamed = o->value;
                    d->rename_option = o;
                }
            }
            // An enum's member, by its name alone (a skip of one is refused).
            for (s64 i = 0; !tagged && o->kind == OPTION_RENAME && i < b->decls.count; i++) {
                Bind_Decl *d = &b->decls[i];
                if (d->kind != DECL_ENUM) continue;
                for (s64 m = 0; m < d->members.count; m++) {
                    if (!string_eq(d->members[m].name, o->name)) continue;
                    d->members[m].renamed = o->value;
                    d->members[m].rename_option = o;
                }
            }
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Rig's text (bindings_rig_type, bindings_text, spec 10.10)

// Rig's integer type of `size` bytes.
static const char *bindings_int_type(s64 size, bool is_signed) {
    switch (size) {
    case 1:
        return is_signed ? "s8" : "u8";
    case 2:
        return is_signed ? "s16" : "u16";
    case 8:
        return is_signed ? "s64" : "u64";
    default:
        return is_signed ? "s32" : "u32";
    }
}

// Whether `t` is a function's type as Rig writes it, a procedure type,
// which is a pointer already: a C_FUNCTION, or a typedef of one.
static bool bindings_is_function(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (d->kind != DECL_TYPEDEF) return false;
        t = d->type;
    }
    return t && t->kind == C_FUNCTION;
}

// Whether `t` is plain char, itself or a typedef of it through any
// typedefs (GLchar), which is u8 as text (spec 10.10).
static bool bindings_is_plain_char(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (d->kind != DECL_TYPEDEF) return false;
        t = d->type;
    }
    return t && t->kind == C_INT && t->is_char;
}

// Whether `t` is written as a procedure type's own text, which a pointer
// to it, an array of it and a procedure's result put in parentheses:
// (s32) -> s32 #c_call, for a pointer to a C_FUNCTION.
static bool bindings_is_procedure_text(const C_Type *t) {
    return t && t->kind == C_POINTER && t->element && t->element->kind == C_FUNCTION;
}

// An enum's Rig type (spec 10.10): from its values when clang's integer
// type is 32 bits, s32 when every one fits in int, else u32; its own for
// any other size, and u8 for a _Bool, the byte that holds 0 or 1. An
// integer type Rig has none for (__int128) is that type's C spelling, which
// no binding is written with: the enum and what uses it are skipped
// (bindings_own_reason, bindings_type_reason).
static String bindings_enum_type(const Bind_Decl *d) {
    const C_Type *integer = d->integer;
    if (!integer) return str("s32");
    if (integer->kind == C_BOOL) return str(bindings_int_type(integer->size, false));
    if (integer->kind != C_INT) return integer->spelling;
    if (integer->size != 4) return str(bindings_int_type(integer->size, integer->is_signed));
    for (s64 k = 0; k < d->members.count; k++) {
        const C_Enum_Member *m = &d->members.data[k];
        bool fits = integer->is_signed ? m->value >= -2147483648ll && m->value <= 2147483647ll
                                       : m->unsigned_value <= 2147483647ull;
        if (!fits) return str("u32");
    }
    return str("s32");
}

// An enum member's value, signed or not as its integer type is
// (bindings_members_unsigned).
static String bindings_member_value(Arena *a, const Bind_Decl *d, const C_Enum_Member *m) {
    if (bindings_members_unsigned(d)) {
        return string_printf(a, "%llu", (unsigned long long)m->unsigned_value);
    }
    return string_printf(a, "%lld", (long long)m->value);
}

// Adds the bytes of `s` to *out.
static void bindings_append(Array<u8> *out, String s) {
    for (s64 i = 0; i < s.count; i++) array_add(out, s.data[i]);
}

static void bindings_append(Array<u8> *out, const char *s) {
    bindings_append(out, str(s));
}

// A C_FUNCTION's parameters and result as a procedure's, added to *out:
// (level: s32, text: *u8, ..) -> bool, its parameters named when `named`,
// each written with the options file's type when a line gives it one (a
// function's), C's '...' as '..', no result for void (but one the options
// file gives, `result_option`), and a result that is a procedure type, which
// starts with '(', in parentheses, as C's is.
static void bindings_append_signature(Arena *a, const Bindings *b, Array<u8> *out, const C_Type *f, bool named,
                                      const Bindings_Option *result_option) {
    bindings_append(out, "(");
    for (s64 k = 0; k < f->params.count; k++) {
        const C_Param *p = &f->params.data[k];
        if (k) bindings_append(out, ", ");
        if (named) {
            bindings_append(out, p->rig_name);
            bindings_append(out, ": ");
        }
        bindings_append(out, p->type_option ? p->type_option->value : bindings_rig_type(a, b, p->type, false));
    }
    if (f->variadic) bindings_append(out, f->params.count ? ", .." : "..");
    bindings_append(out, ")");
    if (!result_option && bindings_is_void(b, f->result)) return;
    String result = result_option ? result_option->value : bindings_rig_type(a, b, f->result, false);
    bool parenthesised = result_option ? result.data[0] == '(' : bindings_is_procedure_text(f->result);
    bindings_append(out, parenthesised ? " -> (" : " -> ");
    bindings_append(out, result);
    if (parenthesised) bindings_append(out, ")");
}

// A C_FUNCTION as a #c_call procedure type: (level: s32, text: *u8) ->
// bool #c_call, its parameters named when bindings_name named every one.
static String bindings_procedure_type(Arena *a, const Bindings *b, const C_Type *f) {
    Array<u8> out = {};
    bool named = true;
    for (s64 k = 0; k < f->params.count; k++) named = named && f->params.data[k].rig_name.count;
    bindings_append_signature(a, b, &out, f, named, nullptr);
    bindings_append(&out, " #c_call");
    String text = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return text;
}

String bindings_rig_type(Arena *a, const Bindings *b, const C_Type *t, bool element_of_text) {
    if (!t) return str("void");
    switch (t->kind) {
    case C_VOID:
        return str("void");
    case C_BOOL:
        return str("bool");
    case C_INT:
        // Plain char is u8 as text, else of its own signedness, which
        // -funsigned-char changes.
        if (t->is_char && element_of_text) return str("u8");
        return str(bindings_int_type(t->size, t->is_signed));
    case C_FLOAT:
        return str(t->size == 4 ? "float32" : "float64");
    case C_POINTER:
    case C_ARRAY: {
        // A pointer to a function is the procedure type itself.
        if (t->kind == C_POINTER && bindings_is_function(b, t->element)) {
            return bindings_rig_type(a, b, t->element, false);
        }
        String element = bindings_rig_type(a, b, t->element, true);
        String before = t->kind == C_POINTER ? str("*") : string_printf(a, "[%lld]", (long long)t->count);
        if (bindings_is_procedure_text(t->element)) {
            return string_printf(a, STR_FMT "(" STR_FMT ")", STR_ARG(before), STR_ARG(element));
        }
        return string_printf(a, STR_FMT STR_FMT, STR_ARG(before), STR_ARG(element));
    }
    case C_FUNCTION:
        return bindings_procedure_type(a, b, t);
    case C_NAMED: {
        const Bind_Decl *d = &b->decls.data[t->decl];
        // A typedef of plain char is u8 as text, as char is: a string
        // literal passes for a const GLchar *.
        if (element_of_text && bindings_is_plain_char(b, t)) return str("u8");
        // An enum with no name, its members' constants alone: its type.
        if (d->kind == DECL_ENUM && !d->rig_name.count) return bindings_enum_type(d);
        return d->rig_name;
    }
    case C_VA_LIST:
        return str("va_list");
    case C_UNSUPPORTED:
        return t->spelling;
    }
    return str("void");
}

String bindings_float_text(Arena *a, f64 value, bool is_float32) {
    // The shortest of %.1g to %.9g (%.17g) that reads back as the value; of
    // two as short, the one with fewer digits.
    char best[64] = "";
    size_t best_length = 0;
    int most = is_float32 ? 9 : 17;
    for (int precision = 1; precision <= most; precision++) {
        char text[64];
        snprintf(text, sizeof text, "%.*g", precision, value);
        f64 back = strtod(text, nullptr);
        bool same = is_float32 ? (f32)back == (f32)value : back == value;
        size_t length = strlen(text);
        if (same && (!best_length || length < best_length)) {
            memcpy(best, text, length + 1);
            best_length = length;
        }
    }
    if (!best_length) snprintf(best, sizeof best, "%.17g", value);
    bool is_float = false;
    for (const char *c = best; *c; c++) is_float = is_float || *c == '.' || *c == 'e';
    return string_printf(a, "%s%s", best, is_float ? "" : ".0");
}

bool bindings_string_text(Arena *a, String bytes, String *text) {
    Array<u8> out = {};
    bool ok = true;
    bindings_append(&out, "\"");
    for (s64 i = 0; i < bytes.count && ok; i++) {
        u8 c = bytes.data[i];
        switch (c) {
        case '\n':
            bindings_append(&out, "\\n");
            break;
        case '\t':
            bindings_append(&out, "\\t");
            break;
        case '\r':
            bindings_append(&out, "\\r");
            break;
        case '\\':
            bindings_append(&out, "\\\\");
            break;
        case '"':
            bindings_append(&out, "\\\"");
            break;
        default:
            if (c < 0x20) ok = false;
            else array_add(&out, c);
            break;
        }
    }
    bindings_append(&out, "\"");
    *text = ok ? string_copy(a, String{out.data, out.count}) : String{};
    array_free(&out);
    return ok;
}

// A macro's constant as Rig writes it (spec 10.10): an integer in
// decimal, a float, a string, or a compound literal, T.{V1, V2, ...} with
// a nested one .{...} for a struct field and .[...] for an array's.
static String bindings_value_text(Arena *a, const Bindings *b, const C_Value *v, bool nested) {
    String text = {};
    switch (v->kind) {
    case VALUE_INT:
        return string_printf(a, "%lld", (long long)v->i);
    case VALUE_UNSIGNED:
        return string_printf(a, "%llu", (unsigned long long)v->u);
    case VALUE_FLOAT32:
    case VALUE_FLOAT64:
        return bindings_float_text(a, v->f, v->kind == VALUE_FLOAT32);
    case VALUE_STRING:
        bindings_string_text(a, v->s, &text);
        return text;
    case VALUE_LITERAL: {
        Array<u8> out = {};
        if (!nested) {
            C_Type named = {};
            named.kind = C_NAMED;
            named.decl = v->type_decl;
            bindings_append(&out, bindings_rig_type(a, b, &named, false));
        }
        bool array = v->type_decl < 0;
        bindings_append(&out, array ? ".[" : ".{");
        for (s64 k = 0; k < v->elements.count; k++) {
            if (k) bindings_append(&out, ", ");
            bindings_append(&out, bindings_value_text(a, b, &v->elements.data[k], true));
        }
        bindings_append(&out, array ? "]" : "}");
        text = string_copy(a, String{out.data, out.count});
        array_free(&out);
        return text;
    }
    }
    return text;
}

// The text being written, and how its last declaration ended, so a struct,
// union or enum has a blank line before and after it, and a run of
// one-line declarations none between them.
struct Bindings_Writer {
    Arena *a;
    const Bindings *b;
    const Bindings_Header *h;
    Array<u8> out;
    enum { START, LINE, BLOCK } last;
};

// Starts a declaration of one line (`block` false) or of several.
static void bindings_start(Bindings_Writer *w, bool block) {
    if (w->last == Bindings_Writer::START || w->last == Bindings_Writer::BLOCK || block) {
        bindings_append(&w->out, "\n");
    }
    w->last = block ? Bindings_Writer::BLOCK : Bindings_Writer::LINE;
}

static void bindings_indent(Bindings_Writer *w, s64 depth) {
    for (s64 i = 0; i < depth; i++) bindings_append(&w->out, "    ");
}

// The type a field, parameter or result is written with: the options
// file's, as its type line gives it, or C's as Rig writes it.
static String bindings_written_type(Bindings_Writer *w, const C_Type *t, const Bindings_Option *type_option) {
    return type_option ? type_option->value : bindings_rig_type(w->a, w->b, t, false);
}

// The comment before a run of bit-fields: "bit-fields a (3 bits) and b (5
// bits), which Rig doesn't have", each by its C name.
static String bindings_bitfield_comment(Arena *a, const Bind_Decl *d, s64 first, s64 end) {
    Array<String> items = {};
    for (s64 k = first; k < end; k++) {
        const C_Field *f = &d->fields.data[k];
        const char *bits = f->bit_width == 1 ? "bit" : "bits";
        if (f->name.count) {
            array_add(&items, string_printf(a, STR_FMT " (%d %s)", STR_ARG(f->name), (int)f->bit_width, bits));
        } else {
            array_add(&items, string_printf(a, "an unnamed one (%d %s)", (int)f->bit_width, bits));
        }
    }
    String text = {};
    const C_Field *only = &d->fields.data[first];
    if (items.count == 1 && !only->name.count) {
        text = string_printf(a, "an unnamed bit-field (%d %s), which Rig doesn't have", (int)only->bit_width,
                             only->bit_width == 1 ? "bit" : "bits");
    } else {
        text = string_printf(a, "%s " STR_FMT ", which Rig doesn't have", items.count == 1 ? "bit-field" : "bit-fields",
                             STR_ARG(string_list(a, items, " and ")));
    }
    array_free(&items);
    return text;
}

// A record's fields, one a line at `depth`, an anonymous member's as a
// struct { ... }; or union { ... }; of its own (spec 10.10), and each run
// of bit-fields' field after its comment, each piece of a split run so, as
// a run of its own: a run may end at a bit-field (bindings_bitfield_run).
static void bindings_write_fields(Bindings_Writer *w, const Bind_Decl *d, s64 depth) {
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width >= 0) {
            Bindings_Bitfield_Run run = bindings_bitfield_run(w->b, d, k);
            bindings_indent(w, depth);
            bindings_append(&w->out, "// ");
            bindings_append(&w->out, bindings_bitfield_comment(w->a, d, k, run.end));
            bindings_append(&w->out, "\n");
            if (f->rig_name.count) {
                bindings_indent(w, depth);
                bindings_append(&w->out, string_printf(w->a, STR_FMT ": [%lld]u%lld;\n", STR_ARG(f->rig_name),
                                                       (long long)run.count, (long long)(run.element_size * 8)));
            }
            k = run.end;
            continue;
        }
        bindings_indent(w, depth);
        if (bindings_is_anonymous_member(w->b, f)) {
            const Bind_Decl *member = &w->b->decls.data[f->type->decl];
            bindings_append(&w->out, member->kind == DECL_UNION ? "union {\n" : "struct {\n");
            bindings_write_fields(w, member, depth + 1);
            bindings_indent(w, depth);
            bindings_append(&w->out, "};\n");
        } else {
            bindings_append(&w->out, f->rig_name);
            bindings_append(&w->out, ": ");
            bindings_append(&w->out, bindings_written_type(w, f->type, f->type_option));
            bindings_append(&w->out, ";\n");
        }
        k++;
    }
}

// A struct or union: NAME :: struct { ... } over its lines, or on one when
// it has no field: NAME :: struct {} for a struct, or for an incomplete
// union (only pointed at), NAME :: union {} for a complete union.
static void bindings_write_record(Bindings_Writer *w, const Bind_Decl *d) {
    bool complete = d->size >= 0;
    bool block = complete && d->fields.count;
    bindings_start(w, block);
    const char *keyword = complete && d->kind == DECL_UNION ? "union" : "struct";
    bindings_append(&w->out, string_printf(w->a, STR_FMT " :: %s {", STR_ARG(d->rig_name), keyword));
    if (block) {
        bindings_append(&w->out, "\n");
        bindings_write_fields(w, d, 1);
    }
    bindings_append(&w->out, "}\n");
}

// An enum, then its members' constants; an enum with no name, the
// constants alone.
static void bindings_write_enum(Bindings_Writer *w, const Bind_Decl *d) {
    if (d->rig_name.count) {
        bool block = d->members.count;
        bindings_start(w, block);
        bindings_append(&w->out,
                        string_printf(w->a, STR_FMT " :: enum " STR_FMT " {", STR_ARG(d->rig_name),
                                      STR_ARG(bindings_enum_type(d))));
        if (block) bindings_append(&w->out, "\n");
        for (s64 k = 0; k < d->members.count; k++) {
            const C_Enum_Member *m = &d->members.data[k];
            bindings_append(&w->out, string_printf(w->a, "    " STR_FMT " :: " STR_FMT ";\n", STR_ARG(m->rig_name),
                                                   STR_ARG(bindings_member_value(w->a, d, m))));
        }
        bindings_append(&w->out, "}\n");
    }
    for (s64 k = 0; k < d->members.count; k++) {
        const C_Enum_Member *m = &d->members.data[k];
        bindings_start(w, false);
        bindings_append(&w->out, string_printf(w->a, STR_FMT " :: " STR_FMT ";\n", STR_ARG(m->rig_name),
                                               STR_ARG(bindings_member_value(w->a, d, m))));
    }
}

// Whether `t`'s text holds a procedure type: a pointer to a function, or
// a pointer to one or an array of them.
static bool bindings_holds_procedure(const C_Type *t) {
    while (t && (t->kind == C_POINTER || t->kind == C_ARRAY)) t = t->element;
    return t && t->kind == C_FUNCTION;
}

// A typedef: an alias, NAME :: TYPE;, a function pointer's with its
// parameters' names, or #type before it, which Rig's declaration needs to
// read it as a type, when they aren't all named, or when the procedure type
// is inside a pointer or an array (*((s32) #c_call)), which Rig would read
// as an expression.
static void bindings_write_typedef(Bindings_Writer *w, const Bind_Decl *d) {
    bindings_start(w, false);
    const C_Type *f = d->type && d->type->kind == C_POINTER ? d->type->element : d->type;
    bool is_type = false;
    if (f && f->kind == C_FUNCTION) {
        for (s64 k = 0; k < f->params.count; k++) is_type = is_type || !f->params.data[k].rig_name.count;
    } else {
        is_type = bindings_holds_procedure(d->type);
    }
    bindings_append(&w->out, string_printf(w->a, STR_FMT " :: %s" STR_FMT ";\n", STR_ARG(d->rig_name),
                                           is_type ? "#type " : "",
                                           STR_ARG(bindings_rig_type(w->a, w->b, d->type, false))));
}

// A function: NAME :: (PARAMS) -> RESULT #foreign LIBRARY;
// (bindings_append_signature, every parameter named), the name the library
// exports it by after the library when its Rig name differs: its symbol, an
// asm label's, or its C name.
static void bindings_write_function(Bindings_Writer *w, const Bind_Decl *d) {
    bindings_start(w, false);
    bindings_append(&w->out, d->rig_name);
    bindings_append(&w->out, " :: ");
    bindings_append_signature(w->a, w->b, &w->out, d->type, true, d->result_option);
    bindings_append(&w->out, string_printf(w->a, " #foreign " STR_FMT, STR_ARG(w->h->library)));
    String symbol = d->symbol.count ? d->symbol : d->c_name;
    if (!string_eq(d->rig_name, symbol)) {
        // A symbol bindings_name found Rig's literals can write.
        String literal = {};
        bool written = bindings_string_text(w->a, symbol, &literal);
        RIG_ASSERT(written);
        bindings_append(&w->out, " ");
        bindings_append(&w->out, literal);
    }
    bindings_append(&w->out, ";\n");
}

// A word of the clang arguments as the header comment shows it: as it is,
// or in double quotes, a quote in it as \" and a \ as \\, so the quotes
// read back as they were, when it holds a space, a quote or a control byte,
// DEL among them (which a line of the comment can't hold, written \xHH).
static String bindings_shown_argument(Arena *a, String word) {
    bool quoted = !word.count;
    for (s64 i = 0; i < word.count; i++) {
        quoted = quoted || word.data[i] <= ' ' || word.data[i] == 0x7F || word.data[i] == '"';
    }
    if (!quoted) return word;
    Array<u8> out = {};
    bindings_append(&out, "\"");
    for (s64 i = 0; i < word.count; i++) {
        u8 c = word.data[i];
        if (c == '"') bindings_append(&out, "\\\"");
        else if (c == '\\') bindings_append(&out, "\\\\");
        else if (c < ' ' || c == 0x7F) bindings_append(&out, string_printf(a, "\\x%02x", c));
        else array_add(&out, c);
    }
    bindings_append(&out, "\"");
    String text = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return text;
}

String bindings_text(Arena *a, const Bindings *b, const Bindings_Header *h) {
    Bindings_Writer w = {};
    w.a = a;
    w.b = b;
    w.h = h;
    w.last = Bindings_Writer::START;
    bindings_append(&w.out, string_printf(a,
                                          "// Bindings of " STR_FMT " for Rig, made by rig bindings " STR_FMT
                                          ": make them again rather than edit them.\n",
                                          STR_ARG(b->header_name), STR_ARG(h->version)));
    bindings_append(&w.out, string_printf(a, "// library: " STR_FMT "\n", STR_ARG(h->library)));
    bindings_append(&w.out, string_printf(a, "// options: " STR_FMT "\n",
                                          STR_ARG(h->options_name.count ? h->options_name : str("none"))));
    bindings_append(&w.out, "// clang arguments:");
    for (s64 i = 0; i < h->clang_args.count; i++) {
        bindings_append(&w.out, " ");
        bindings_append(&w.out, bindings_shown_argument(a, h->clang_args.data[i]));
    }
    bindings_append(&w.out, h->clang_args.count ? "\n" : " none\n");
    bindings_append(&w.out, "//\n");
    s64 skipped = 0;
    for (s64 i = 0; i < b->decls.count; i++) {
        const Bind_Decl *d = &b->decls.data[i];
        if (!d->skip_reason.count || d->left_out) continue;
        if (!skipped++) bindings_append(&w.out, "// skipped:\n");
        bindings_append(&w.out, string_printf(a, "//   " STR_FMT ": " STR_FMT "\n", STR_ARG(d->shown_name),
                                              STR_ARG(d->skip_reason)));
    }
    if (!skipped) bindings_append(&w.out, "// skipped: nothing\n");

    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        const Bind_Decl *d = &b->decls.data[i];
        if (d->outer >= 0 || !bindings_written(b, i)) continue;
        switch (d->kind) {
        case DECL_STRUCT:
        case DECL_UNION:
            bindings_write_record(&w, d);
            // The records named after their fields, written after it.
            for (s32 j = i + 1; j < (s32)b->decls.count; j++) {
                const Bind_Decl *inner = &b->decls.data[j];
                if (inner->outer == i && !inner->anonymous_member && bindings_written(b, j)) {
                    bindings_write_record(&w, inner);
                }
            }
            break;
        case DECL_ENUM:
            bindings_write_enum(&w, d);
            break;
        case DECL_TYPEDEF:
            bindings_write_typedef(&w, d);
            break;
        case DECL_FUNCTION:
            bindings_write_function(&w, d);
            break;
        case DECL_MACRO:
            bindings_start(&w, false);
            bindings_append(&w.out, string_printf(a, STR_FMT " :: " STR_FMT ";\n", STR_ARG(d->rig_name),
                                                  STR_ARG(bindings_value_text(a, b, &d->value, false))));
            break;
        case DECL_VARIABLE:
            break;
        }
    }
    String text = string_copy(a, String{w.out.data, w.out.count});
    array_free(&w.out);
    return text;
}
