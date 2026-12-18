// lsp_check.cpp: rig lsp-check, the language server's checker (lsp_check.h).
// It comes after base.cpp, cache.cpp, driver.cpp and names.cpp in the unity
// build and calls their static functions: base.cpp's is_separator, for
// paths; cache.cpp's cache_path_is_absolute, RIG_CACHE's rule for an
// absolute path; rig check's and rig test's steps (Compilation,
// compilation_load, compilation_check, compilation_free,
// test_target_of_module, test_module_is_given); and the names index's
// offset_of, so the index's offsets are the ones the names index finds its
// places at, and its declared_name, find_declaration and written_at, so a
// declaration is known as the names index knows it.

#include "lsp_check.h"

#include "lsp_os.h"
#include "lsp_text.h"
#include "test_build.h"

// ---------------------------------------------------------------------------
// The input

// Whether `word` is one of the four modes' words, *mode set to it when it
// is.
static bool lsp_check_mode(String word, Program_Mode *mode) {
    const Program_Mode modes[] = {PROGRAM_MODE_PROGRAM, PROGRAM_MODE_TEST, PROGRAM_MODE_MODULE, PROGRAM_MODE_BUILD};
    for (Program_Mode m : modes) {
        if (string_eq(word, str(program_mode_name(m)))) {
            *mode = m;
            return true;
        }
    }
    return false;
}

// Whether `path` is absolute, by the rule RIG_CACHE is held to
// (cache.cpp's cache_path_is_absolute): on Windows a drive and a separator,
// or a share's two separators, never "C:x" or "\x", which depend on what
// the process's current directories are; on Linux a '/' first.
static bool lsp_check_absolute(String path) {
    return cache_path_is_absolute(path, HOST_IS_WINDOWS);
}

bool lsp_check_read_input(Arena *a, String text, Lsp_Check_Input *in, String *why) {
    *in = {};
    Json *root = nullptr;
    if (!json_parse(a, text, &root, why)) return false;
    if (root->kind != JSON_OBJECT) {
        *why = str("it isn't a JSON object");
        return false;
    }
    Json *main = json_get(root, "main");
    if (!main) {
        *why = str("'main' is missing");
        return false;
    }
    if (!json_string(main, &in->main) || !lsp_check_absolute(in->main)) {
        *why = str("'main' must be an absolute path");
        return false;
    }
    String mode = {};
    if (!json_string(json_get(root, "mode"), &mode) || !lsp_check_mode(mode, &in->mode)) {
        *why = str("'mode' must be program, test, module or build");
        return false;
    }
    if (!json_bool(json_get(root, "run_compile_time_code"), &in->run_compile_time_code)) {
        *why = str("'run_compile_time_code' must be true or false");
        return false;
    }
    Json *overlays = json_get(root, "overlays");
    if (!overlays || overlays->kind != JSON_OBJECT) {
        *why = str("'overlays' must be an object, of paths and texts");
        return false;
    }
    for (s64 i = 0; i < overlays->count; i++) {
        String path = overlays->members[i].key, overlay = {};
        if (!lsp_check_absolute(path)) {
            *why = string_printf(a, "the overlay '" STR_FMT "' must be an absolute path", STR_ARG(path));
        } else if (!json_string(overlays->members[i].value, &overlay)) {
            *why = string_printf(a, "the overlay '" STR_FMT "' must be a text, a string", STR_ARG(path));
        } else {
            array_add(&in->overlay_paths, path);
            array_add(&in->overlay_texts, overlay);
            continue;
        }
        lsp_check_input_free(in);
        return false;
    }
    return true;
}

void lsp_check_input_free(Lsp_Check_Input *in) {
    array_free(&in->overlay_paths);
    array_free(&in->overlay_texts);
}

// Whether `path` is under `directory`, both absolute (on Windows by the
// system's case folding, os_fold_case), *rest then what follows the
// directory and the separator after it. The directory's own separators at
// its end are dropped first, so a root, "/" or "C:\", is followed by the
// separator after it in `path`. A path whose case folds to more or fewer
// bytes (a few letters outside ASCII do) can't be cut where the folded one
// is, and is under none.
static bool lsp_check_under(Arena *a, String path, String directory, String *rest) {
    while (directory.count && is_separator(directory.data[directory.count - 1], HOST_IS_WINDOWS)) directory.count--;
    String folded_path = os_fold_case(a, path), folded_directory = os_fold_case(a, directory);
    if (folded_path.count != path.count || folded_directory.count != directory.count) return false;
    s64 n = directory.count;
    if (path.count <= n + 1 || memcmp(folded_path.data, folded_directory.data, (size_t)n) != 0 ||
        !is_separator(path.data[n], HOST_IS_WINDOWS)) {
        return false;
    }
    *rest = string_slice(path, n + 1, path.count - n - 1);
    return true;
}

String lsp_check_main_path(Arena *a, String main, String directory) {
    String rest = {};
    if (!lsp_check_under(a, main, directory, &rest)) return main;
    u8 *relative = (u8 *)arena_alloc(a, (u64)rest.count, 1);
    for (s64 i = 0; i < rest.count; i++) relative[i] = is_separator(rest.data[i], HOST_IS_WINDOWS) ? '/' : rest.data[i];
    return {relative, rest.count};
}

// ---------------------------------------------------------------------------
// The index

// The offset of `at` in its file's text: offset_of's, the names index's,
// or, for a place it finds on no line (a column past its line's end, which
// no message should have), rig_offset's, which takes the nearest. Every
// place the index holds is one of these.
static s64 lsp_check_offset(Names *n, Position at) {
    s64 offset = offset_of(n, at);
    return offset >= 0 ? offset : rig_offset(n->d->files[at.file].text, at.line, at.col);
}

// The number of digits ending `text` at `end` (exclusive), read into
// *value: at most 9 digits, so it fits a line or a column.
static s64 trailing_number(String text, s64 end, s32 *value) {
    s64 start = end;
    while (start > 0 && end - start < 9 && is_digit(text.data[start - 1])) start--;
    *value = 0;
    for (s64 i = start; i < end; i++) *value = *value * 10 + (text.data[i] - '0');
    return end - start;
}

// Where a line printed after a message's caret (Diagnostic.lines and
// context, the index's "related") is, when it ends in PATH:L:C, after a
// space or at its start, or in (PATH:L:C), PATH one of d's files' paths as
// messages name them: the longest such that matches, since one path may
// end another (b.rig and sub/b.rig). False for a line with no place.
static bool related_place(Diagnostics *d, String line, Position *at) {
    s64 end = line.count;
    bool parenthesized = end && line.data[end - 1] == ')';
    if (parenthesized) end--;
    s32 col = 0, row = 0;
    s64 digits = trailing_number(line, end, &col);
    if (!digits || end - digits < 1 || line.data[end - digits - 1] != ':') return false;
    end -= digits + 1;
    digits = trailing_number(line, end, &row);
    if (!digits || end - digits < 1 || line.data[end - digits - 1] != ':') return false;
    end -= digits + 1;
    s32 found = -1;
    for (s64 f = 0; f < d->files.count; f++) {
        String path = d->files[f].path;
        if (!path.count || path.count > end || (found >= 0 && path.count <= d->files[found].path.count)) continue;
        s64 start = end - path.count;
        if (memcmp(line.data + start, path.data, (size_t)path.count) != 0) continue;
        bool alone = parenthesized ? start > 0 && line.data[start - 1] == '(' : start == 0 || line.data[start - 1] == ' ';
        if (alone) found = (s32)f;
    }
    if (found < 0 || row < 1 || col < 1) return false;
    *at = {found, row, col};
    return true;
}

// Writes each line of `lines` (a Diagnostic's lines or context, each
// ending in '\n') as a related entry: its text without the spaces and tabs
// around it, and its place when it has one, but none in a made file.
static void write_related_lines(Json_Writer *w, Names *n, String lines, s32 made_file) {
    for (s64 start = 0; start < lines.count;) {
        s64 end = start;
        while (end < lines.count && lines.data[end] != '\n') end++;
        s64 first = start, last = end;
        while (first < last && (lines.data[first] == ' ' || lines.data[first] == '\t')) first++;
        while (last > first && (lines.data[last - 1] == ' ' || lines.data[last - 1] == '\t' ||
                                lines.data[last - 1] == '\r')) {
            last--;
        }
        start = end + 1;
        if (first == last) continue;
        String line = string_slice(lines, first, last - first);
        json_begin_object(w);
        json_write_key(w, str("message"));
        json_write_string(w, line);
        Position at = {};
        if (related_place(n->d, line, &at) && at.file != made_file) {
            json_write_key(w, str("file"));
            json_write_s64(w, at.file);
            json_write_key(w, str("at"));
            json_write_s64(w, lsp_check_offset(n, at));
        }
        json_end_object(w);
    }
}

// Whether file `f` is the project's (the header's "project"): not made,
// found in no module's place, and, with the tree, in no library's module.
static bool lsp_check_project_file(Diagnostics *d, Ast_File *tree, s32 f, s32 made_file) {
    if (f == made_file || d->files[f].in_module) return false;
    if (!tree || !tree->scopes.count) return true;
    s32 scope = f < tree->file_scope.count ? tree->file_scope[f] : 0;
    return !tree->scopes[scope].library;
}

static void write_indexes(Json_Writer *w, Array<s32> indexes) {
    json_begin_array(w);
    for (s64 i = 0; i < indexes.count; i++) json_write_s64(w, indexes[i]);
    json_end_array(w);
}

// ---------------------------------------------------------------------------
// The names: declarations, references, strings and scopes

// A node's range as byte offsets into its file's text, in *start and *end:
// false for a node with none on its file's lines (one the checker made), or
// one that ends before it starts.
static bool node_range(Names *n, Ast *node, s64 *start, s64 *end) {
    if (node->start.file != node->span_end.file) return false;
    *start = offset_of(n, node->start);
    *end = offset_of(n, node->span_end);
    return *start >= 0 && *end >= *start;
}

// Where the comment that starts at text's byte i ends, as the lexer reads
// it, at most `to`: a line comment at its line's end, a block comment past
// its */, block comments nesting; i itself when none starts there.
static s64 past_comment(String text, s64 i, s64 to) {
    if (text.data[i] != '/' || i + 1 >= to) return i;
    if (text.data[i + 1] == '/') {
        while (i < to && text.data[i] != '\n') i++;
        return i;
    }
    if (text.data[i + 1] != '*') return i;
    s64 depth = 0;
    do {
        if (text.data[i] == '/' && i + 1 < to && text.data[i + 1] == '*') {
            i += 2;
            depth++;
        } else if (text.data[i] == '*' && i + 1 < to && text.data[i + 1] == '/') {
            i += 2;
            depth--;
        } else {
            i++;
        }
    } while (depth > 0 && i < to);
    return i;
}

// Where the string whose opening quote is text's byte i ends, past its
// escapes, at most `to`: just past its closing quote, or at its line's end
// when it has none there.
static s64 past_string(String text, s64 i, s64 to) {
    s64 close = i + 1;
    while (close < to && text.data[close] != '"' && text.data[close] != '\n') {
        close += text.data[close] == '\\' ? 2 : 1;
    }
    if (close < to && text.data[close] == '"') close++;
    return close > to ? to : close;
}

// text's bytes from `from` to `to` on one line, as a declaration's display
// text has them: each run of spaces, tabs, line breaks and comments one
// space, but none at either end, after a '(' or a '[' or before a ')' or a
// ']', so a parameter list written over lines reads as one written on one;
// a string's bytes as they are.
static String one_line(Arena *a, String text, s64 from, s64 to) {
    Array<u8> out = {};
    bool space = false;
    for (s64 i = from; i < to;) {
        u8 c = text.data[i];
        s64 past = past_comment(text, i, to);
        if (past > i || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            space = true;
            i = past > i ? past : i + 1;
            continue;
        }
        u8 last = out.count ? out[out.count - 1] : 0;
        if (space && out.count && last != '(' && last != '[' && c != ')' && c != ']') array_add(&out, (u8)' ');
        space = false;
        if (c == '"') {
            for (s64 close = past_string(text, i, to); i < close; i++) array_add(&out, text.data[i]);
            continue;
        }
        array_add(&out, c);
        i++;
    }
    String line = string_copy(a, {out.data, out.count});
    array_free(&out);
    return line;
}

// `line` without a ';' at its end, and the space before it.
static String without_semicolon(String line) {
    if (line.count && line.data[line.count - 1] == ';') line.count--;
    while (line.count && line.data[line.count - 1] == ' ') line.count--;
    return line;
}

// `line` cut to at most `most` bytes, at a UTF-8 character's start.
static String cut_to(String line, s64 most) {
    if (line.count <= most) return line;
    s64 end = most;
    while (end > 0 && (line.data[end] & 0xC0) == 0x80) end--;
    return string_slice(line, 0, end);
}

// The most bytes of a struct's, a union's or an enum's display text before
// its closing " }" or " ... }", and of a constant's value in its own.
const s64 DISPLAY_MEMBERS_MOST = 400;
const s64 DISPLAY_VALUE_MOST = 80;

// Whether t is a type a display text names: not unknown (null, after an
// error, or with no compile-time code run), and not a literal's or a
// member's still untyped.
static bool known_type(Type *t) {
    return t && t->kind != TYPE_UNTYPED_LITERAL && t->kind != TYPE_UNTYPED_MEMBER;
}

// The index of the declaration `decl` stands for, the names index's own
// (names.cpp's declared_name and find_declaration: a clone's is its
// generic's); -1 for none. Unlike declaration_of, it records nothing.
static s32 declaration_index(Names *n, Ast *decl) {
    if (!decl) return -1;
    Position at;
    String name = declared_name(n, decl, &at);
    return name.count ? find_declaration(n, at, name) : -1;
}

// What the writer knows of the names index (the header's declarations and
// scopes): which it writes, and the ids it writes them as.
struct Index_Names {
    Names *n;
    Arena *a;
    s32 made_file;
    Array<bool> project;      // by file: the project's (lsp_check_project_file)
    Table<bool> top_level;    // the program's top-level declarations, by their node's address (pointer_key)
    Table<s32> enum_of;       // by an enum member's address: its enum's index in Names.declarations
    Array<s32> declarations;  // by Names.declarations' index: its id in "declarations"; -1 left out
    Array<s32> scopes;        // by Names.scopes' index: its id in "scopes"; -1 left out
    s32 declaration_count, scope_count;
};

static void note_address(Index_Names *x, Table<bool> *t, Ast *node) {
    if (node) table_put(t, string_copy(x->a, pointer_key((const void *const *)&node)), true);
}

static bool noted_address(Table<bool> *t, Ast *node) {
    return node && table_get(t, pointer_key((const void *const *)&node));
}

// Notes what a top-level #if's branch `block` declares (an Ast_Block's
// statements), and what the #ifs in it declare, as top-level declarations:
// the taken branch's are in the program's lists too, the others' only here.
static void note_branch(Index_Names *x, Ast *block);

static void note_if(Index_Names *x, Ast *first) {
    for (Ast *arm = first; arm; arm = ast_next_arm(arm)) {
        Ast_If_Directive *directive = (Ast_If_Directive *)arm;
        note_branch(x, directive->then_block);
        if (!ast_next_arm(arm)) note_branch(x, directive->else_part);
    }
}

static void note_branch(Index_Names *x, Ast *block) {
    if (!block || block->kind != AST_BLOCK) return;
    Array<Ast *> &statements = ((Ast_Block *)block)->statements;
    for (s64 i = 0; i < statements.count; i++) {
        if (statements[i]->kind == AST_IF_DIRECTIVE) {
            note_if(x, statements[i]);
        } else {
            note_address(x, &x->top_level, statements[i]);
        }
    }
}

// Whether declaration `d` is written in the index (the header's
// declarations): its name written at its place, not in a made file; and in
// a read-only file only a top-level one, a field or an enum's member.
static bool index_keeps(Index_Names *x, Name_Declaration *d) {
    Position at;
    String name = declared_name(x->n, d->decl, &at);
    if (d->name.file == x->made_file || !written_at(x->n, d->name, name)) return false;
    if (x->project[d->name.file]) return true;
    return d->kind == NAME_FIELD || d->kind == NAME_ENUM_MEMBER || noted_address(&x->top_level, d->decl);
}

// Makes what x knows (Index_Names) of the program tree's names n.
static void index_names_make(Index_Names *x, Names *n, Compilation *c, Ast_File *tree, s32 made_file) {
    x->n = n;
    x->a = c->arena;
    x->made_file = made_file;
    for (s32 f = 0; f < (s32)n->d->files.count; f++) {
        array_add(&x->project, lsp_check_project_file(n->d, tree, f, made_file));
    }
    for (s64 i = 0; i < tree->procs.count; i++) note_address(x, &x->top_level, tree->procs[i]);
    for (s64 i = 0; i < tree->globals.count; i++) note_address(x, &x->top_level, tree->globals[i]);
    for (s64 i = 0; i < tree->loads.count; i++) note_address(x, &x->top_level, tree->loads[i]);
    for (s64 i = 0; i < tree->ifs.count; i++) note_if(x, tree->ifs[i]);
    for (s64 i = 0; i < n->declarations.count; i++) {
        Name_Declaration *d = &n->declarations[i];
        bool kept = index_keeps(x, d);
        array_add(&x->declarations, kept ? x->declaration_count++ : -1);
        if (d->kind != NAME_ENUM || d->decl->kind != AST_ENUM) continue;
        Ast_Enum *e = (Ast_Enum *)d->decl;
        for (s64 m = 0; m < e->members.count; m++) {
            Ast *member = e->members[m];
            table_put(&x->enum_of, string_copy(x->a, pointer_key((const void *const *)&member)), (s32)i);
        }
    }
    for (s64 i = 0; i < n->scopes.count; i++) {
        Name_Scope *s = &n->scopes[i];
        bool kept = x->project[s->start.file] && offset_of(n, s->start) >= 0 && offset_of(n, s->end) >= 0;
        array_add(&x->scopes, kept ? x->scope_count++ : -1);
    }
}

static void index_names_free(Index_Names *x) {
    array_free(&x->project);
    table_free(&x->top_level);
    table_free(&x->enum_of);
    array_free(&x->declarations);
    array_free(&x->scopes);
}

// The id the index writes declaration `decl` as; -1 when it's left out.
static s32 index_id(Index_Names *x, Ast *decl) {
    s32 index = declaration_index(x->n, decl);
    return index >= 0 ? x->declarations[index] : -1;
}

// The type written for variable, parameter or field `decl`; null for none
// (a := variable's).
static Ast *written_type(Ast *decl) {
    switch (decl->kind) {
    case AST_VAR: return ((Ast_Var *)decl)->type_expr;
    case AST_PARAM: return ((Ast_Param *)decl)->type_expr;
    case AST_FIELD: return ((Ast_Field *)decl)->type_expr;
    default: return nullptr;
    }
}

// A variable's, a parameter's or a field's display text: `NAME: TYPE`, its
// checked type's name; a ..T parameter's `NAME: ..T`. With its type
// unknown (an error, no compile-time code run, or a generic's own
// declaration, never checked: its instances are), its type as written,
// `a: $T`, or its name alone when none is written.
static String typed_display(Index_Names *x, String name, Ast *decl) {
    Type *t = decl->type;
    bool variadic = decl->kind == AST_PARAM && ((Ast_Param *)decl)->is_variadic;
    if (variadic && known_type(t) && t->kind == TYPE_VIEW) {
        return string_printf(x->a, STR_FMT ": .." STR_FMT, STR_ARG(name), STR_ARG(type_name(x->a, t->element)));
    }
    if (known_type(t)) return string_printf(x->a, STR_FMT ": " STR_FMT, STR_ARG(name), STR_ARG(type_name(x->a, t)));
    Ast *written = written_type(decl);
    s64 start = 0, end = 0;
    if (written && node_range(x->n, written, &start, &end)) {
        String text = x->n->d->files[written->start.file].text;
        return string_printf(x->a, STR_FMT ": %s" STR_FMT, STR_ARG(name), variadic ? ".." : "",
                             STR_ARG(one_line(x->a, text, start, end)));
    }
    return name;
}

// The first '{' outside comments and strings in text's bytes from `from`
// to `to`: the one that opens a struct's or an enum's members; -1 for
// none.
static s64 opening_brace(String text, s64 from, s64 to) {
    for (s64 i = from; i < to;) {
        s64 past = past_comment(text, i, to);
        if (past > i) {
            i = past;
        } else if (text.data[i] == '"') {
            i = past_string(text, i, to);
        } else if (text.data[i] == '{') {
            return i;
        } else {
            i++;
        }
    }
    return -1;
}

// The display text of a struct, a union or an enum, `decl`, its members
// `members` (fields, or an enum's constants): its text to its members'
// '{', then each member's own text, ending in ';', then '}', on one line.
// Past DISPLAY_MEMBERS_MOST bytes, the members that don't fit are left
// out, for " ... }". A generic struct's #modify block is left out too.
static String members_display(Index_Names *x, Ast *decl, Array<Ast *> members, Ast_Modify *modify) {
    Names *n = x->n;
    String text = n->d->files[decl->start.file].text;
    s64 start = 0, end = 0;
    if (!node_range(n, decl, &start, &end)) return {};
    s64 first = 0, ignored = 0;
    if (!members.count || !node_range(n, members[0], &first, &ignored)) {
        return without_semicolon(one_line(x->a, text, start, end));
    }
    // The members' '{' is the first after the #modify block's end.
    s64 modify_at = modify ? offset_of(n, modify->pos) : -1;
    s64 modify_end = modify && modify->proc ? offset_of(n, modify->proc->span_end) : -1;
    s64 brace = opening_brace(text, modify_end > start ? modify_end : start, first);
    if (brace < 0 || (modify && (modify_at < start || modify_end < modify_at))) {
        return without_semicolon(one_line(x->a, text, start, end));
    }
    String head = modify ? string_printf(x->a, STR_FMT " {", STR_ARG(one_line(x->a, text, start, modify_at)))
                         : one_line(x->a, text, start, brace + 1);
    Array<u8> out = {};
    for (s64 i = 0; i < head.count; i++) array_add(&out, head.data[i]);
    bool cut = false;
    for (s64 m = 0; m < members.count; m++) {
        s64 from = 0, to = 0;
        if (!node_range(n, members[m], &from, &to)) continue;
        String member = one_line(x->a, text, from, to);
        bool semicolon = member.count && member.data[member.count - 1] == ';';
        if (out.count + 1 + member.count + (semicolon ? 0 : 1) > DISPLAY_MEMBERS_MOST) {
            cut = true;
            break;
        }
        array_add(&out, (u8)' ');
        for (s64 i = 0; i < member.count; i++) array_add(&out, member.data[i]);
        if (!semicolon) array_add(&out, (u8)';');
    }
    const char *close = cut ? " ... }" : " }";
    for (const char *c = close; *c; c++) array_add(&out, (u8)*c);
    String display = string_copy(x->a, {out.data, out.count});
    array_free(&out);
    return display;
}

// An enum's members, its constants, which are both its display text's
// members and its "members".
static void enum_members(Ast_Enum *e, Array<Ast *> *members) {
    for (s64 i = 0; i < e->members.count; i++) array_add(members, (Ast *)e->members[i]);
}

// A struct's fields as declarations, its "members": an anonymous member's
// fields in its place, at any depth, in order, since each is reached as the
// struct's own (spec 3.19); the anonymous member itself declares no name.
static void struct_member_declarations(Ast_Struct *s, Array<Ast *> *members) {
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->anonymous) {
            struct_member_declarations(field->anonymous, members);
        } else {
            array_add(members, (Ast *)field);
        }
    }
}

// Declaration d's display text (the header's).
static String display_of(Index_Names *x, Name_Declaration *d) {
    Names *n = x->n;
    Ast *decl = d->decl;
    String text = n->d->files[d->name.file].text;
    String name = string_slice(text, offset_of(n, d->name), d->length);
    s64 start = 0, end = 0;
    bool ranged = node_range(n, decl, &start, &end);
    switch (decl->kind) {
    case AST_PROC: {
        Ast_Proc *proc = (Ast_Proc *)decl;
        if (proc->is_broken || !ranged) return name;
        // To its body's '{', or its #modify block's, else its end.
        s64 stop = end, at = 0, ignored = 0;
        if (proc->body && node_range(n, proc->body, &at, &ignored) && at >= start && at < stop) stop = at;
        at = proc->modify ? offset_of(n, proc->modify->pos) : -1;
        if (at >= start && at < stop) stop = at;
        return without_semicolon(one_line(x->a, text, start, stop));
    }
    case AST_STRUCT: {
        // Its fields as written, an anonymous member whole among them.
        Ast_Struct *s = (Ast_Struct *)decl;
        Array<Ast *> members = {};
        for (s64 i = 0; i < s->fields.count; i++) array_add(&members, (Ast *)s->fields[i]);
        String display = members_display(x, decl, members, s->modify);
        array_free(&members);
        return display.count ? display : name;
    }
    case AST_ENUM: {
        Array<Ast *> members = {};
        enum_members((Ast_Enum *)decl, &members);
        String display = members_display(x, decl, members, nullptr);
        array_free(&members);
        return display.count ? display : name;
    }
    case AST_CONST: {
        s32 *owner = table_get(&x->enum_of, pointer_key((const void *const *)&decl));
        if (owner) {
            Name_Declaration *e = &n->declarations[*owner];
            String enum_name = string_slice(n->d->files[e->name.file].text, offset_of(n, e->name), e->length);
            return string_printf(x->a, STR_FMT "." STR_FMT, STR_ARG(enum_name), STR_ARG(name));
        }
        if (!ranged) return name;
        // NAME :: VALUE, its value cut short.
        Ast *value = ((Ast_Const *)decl)->value;
        s64 from = 0, to = 0;
        if (!value || !node_range(n, value, &from, &to) || from < start || to > end) {
            return without_semicolon(one_line(x->a, text, start, end));
        }
        String shown = one_line(x->a, text, from, to);
        if (shown.count > DISPLAY_VALUE_MOST) {
            shown = string_printf(x->a, STR_FMT "...", STR_ARG(cut_to(shown, DISPLAY_VALUE_MOST)));
        }
        // A value that starts at the name (a struct, an enum or a procedure
        // in a body, which only the top level may declare) is all of it.
        if (from == start) return shown;
        return string_printf(x->a, STR_FMT " " STR_FMT, STR_ARG(one_line(x->a, text, start, from)), STR_ARG(shown));
    }
    case AST_LIBRARY:
    case AST_LOAD: return ranged ? without_semicolon(one_line(x->a, text, start, end)) : name;
    case AST_VAR:
    case AST_PARAM:
    case AST_FIELD: return typed_display(x, name, decl);
    default: return name;
    }
}

// The struct, union or enum declaration a value of type t is of, once its
// pointers, arrays, views and resizable arrays are peeled off: a struct
// instance's generic's; null for any other type, an anonymous member's.
static Ast *peeled_declaration(Type *t) {
    for (s32 depth = 0; t && depth < 64; depth++) {
        if (t->kind == TYPE_POINTER) {
            t = t->pointee;
        } else if (t->kind == TYPE_ARRAY || t->kind == TYPE_VIEW || t->kind == TYPE_RESIZABLE) {
            t = t->element;
        } else {
            break;
        }
    }
    if (!t) return nullptr;
    if (t->kind == TYPE_ENUM) return t->enum_decl;
    if (t->kind != TYPE_STRUCT || !t->decl || !t->decl->name.count) return nullptr;
    Ast_Struct *s = t->decl;
    return s->instance && s->instance->generic_struct ? s->instance->generic_struct : s;
}

// Whether variable `decl` is a := declaration's, its type inferred from
// its value: not a for's iterator, a case's it or a guess.
static bool inferred_variable(Ast *decl) {
    if (decl->kind != AST_VAR) return false;
    Ast_Var *var = (Ast_Var *)decl;
    return !var->type_expr && !var->is_iterator && !var->is_case_member && !var->is_guess;
}

// The visibility's word.
static const char *visibility_word(Visibility v) {
    switch (v) {
    case VISIBILITY_EXPORT: return "export";
    case VISIBILITY_MODULE: return "module";
    case VISIBILITY_FILE: return "file";
    }
    return "export";
}

static void write_range(Json_Writer *w, s64 start, s64 end) {
    json_begin_array(w);
    json_write_s64(w, start);
    json_write_s64(w, end);
    json_end_array(w);
}

// The declaration a parameter's type peels to, as "type_declaration"
// peels it, or -1: for its type unknown too (a generic's own, a $T: Type).
static s32 parameter_type(Index_Names *x, Ast_Param *param) {
    return known_type(param->type) ? index_id(x, peeled_declaration(param->type)) : -1;
}

// A procedure's "parameter_types", one for each of its "parameters", when
// one of them is a struct's, a union's or an enum's the index declares: a
// library's parameters aren't declarations of the index, so this is what
// tells what type an argument is, an enum's for a bare '.'.
static void write_parameter_types(Json_Writer *w, Index_Names *x, Ast_Proc *proc) {
    bool any = false;
    for (s64 i = 0; i < proc->params.count && !any; i++) any = parameter_type(x, proc->params[i]) >= 0;
    if (!any) return;
    json_write_key(w, str("parameter_types"));
    json_begin_array(w);
    for (s64 i = 0; i < proc->params.count; i++) json_write_s64(w, parameter_type(x, proc->params[i]));
    json_end_array(w);
}

static void write_declaration(Json_Writer *w, Index_Names *x, Name_Declaration *d) {
    Names *n = x->n;
    Ast *decl = d->decl;
    s64 at = offset_of(n, d->name), start = 0, end = 0;
    if (!node_range(n, decl, &start, &end) || decl->start.file != d->name.file || start > at || end < at) {
        start = at;
        end = at + d->length;
    }
    json_begin_object(w);
    json_write_key(w, str("name"));
    json_write_string(w, string_slice(n->d->files[d->name.file].text, at, d->length));
    json_write_key(w, str("kind"));
    json_write_string(w, str(names_kind(d->kind)));
    json_write_key(w, str("file"));
    json_write_s64(w, d->name.file);
    json_write_key(w, str("at"));
    json_write_s64(w, at);
    json_write_key(w, str("range"));
    write_range(w, start, end);
    s32 scope = d->scope >= 0 ? x->scopes[d->scope] : -1;
    if (scope >= 0) {
        json_write_key(w, str("scope"));
        json_write_s64(w, scope);
    }
    if (noted_address(&x->top_level, decl)) {
        json_write_key(w, str("visibility"));
        json_write_string(w, str(visibility_word(ast_visibility(decl))));
    }
    json_write_key(w, str("display"));
    json_write_string(w, display_of(x, d));
    // Bare // lines, with no text, are no comment.
    s64 from = 0, to = 0;
    if (names_comment_range(n, decl->start, &from, &to) &&
        names_comment_text(x->a, n->d->files[decl->start.file].text, from, to).count) {
        json_write_key(w, str("comment"));
        write_range(w, from, to);
    }
    bool typed = decl->kind == AST_VAR || decl->kind == AST_PARAM || decl->kind == AST_FIELD ||
                 (decl->kind == AST_CONST && !table_get(&x->enum_of, pointer_key((const void *const *)&decl)));
    s32 type = typed && known_type(decl->type) ? index_id(x, peeled_declaration(decl->type)) : -1;
    // A type alias's (spec 3.22), a constant the checker gave an Ast_Alias
    // (checker.cpp's check_const_value), is the struct, union or enum the
    // type it names is, its pointers, arrays and views peeled off as a
    // variable's type is: go to type definition goes there from the alias.
    Ast_Alias *alias = decl->kind == AST_ALIAS ? (Ast_Alias *)decl
                       : decl->kind == AST_CONST ? ((Ast_Const *)decl)->alias
                                                 : nullptr;
    if (alias && known_type(alias->aliased)) type = index_id(x, peeled_declaration(alias->aliased));
    if (type >= 0) {
        json_write_key(w, str("type_declaration"));
        json_write_s64(w, type);
    }
    if (inferred_variable(decl) && known_type(decl->type)) {
        json_write_key(w, str("inferred"));
        json_write_string(w, type_name(x->a, decl->type));
    }
    Array<Ast *> members = {};
    if (decl->kind == AST_STRUCT) struct_member_declarations((Ast_Struct *)decl, &members);
    if (decl->kind == AST_ENUM) enum_members((Ast_Enum *)decl, &members);
    if (decl->kind == AST_STRUCT || decl->kind == AST_ENUM) {
        json_write_key(w, str("members"));
        json_begin_array(w);
        for (s64 i = 0; i < members.count; i++) {
            s32 member = index_id(x, members[i]);
            if (member >= 0) json_write_s64(w, member);
        }
        json_end_array(w);
    }
    array_free(&members);
    if (decl->kind == AST_PROC && ((Ast_Proc *)decl)->params.count) {
        Ast_Proc *proc = (Ast_Proc *)decl;
        json_write_key(w, str("parameters"));
        json_begin_array(w);
        for (s64 i = 0; i < proc->params.count; i++) {
            json_write_string(w, typed_display(x, proc->params[i]->name, proc->params[i]));
        }
        json_end_array(w);
    }
    // What completion reads (issue #314): whether a field's or a
    // parameter's struct's fields are reached by their names alone (a
    // using's), what a call of a procedure is, and what each of its
    // arguments is, an enum's for a bare '.'.
    if ((decl->kind == AST_FIELD && ((Ast_Field *)decl)->is_using) ||
        (decl->kind == AST_PARAM && ((Ast_Param *)decl)->is_using)) {
        json_write_key(w, str("using"));
        json_write_bool(w, true);
    }
    if (decl->kind == AST_PROC && known_type(decl->type) && decl->type->kind == TYPE_PROC &&
        decl->type->result_count > 0 && known_type(decl->type->results[0])) {
        Type *result = decl->type->results[0];
        json_write_key(w, str("result"));
        json_write_string(w, type_name(x->a, result));
        s32 result_type = index_id(x, peeled_declaration(result));
        if (result_type >= 0) {
            json_write_key(w, str("result_declaration"));
            json_write_s64(w, result_type);
        }
    }
    if (decl->kind == AST_PROC) write_parameter_types(w, x, (Ast_Proc *)decl);
    json_end_object(w);
}

// The variable a scope's name is when it is an implicit one (the header's
// "implicit"): one index_keeps leaves out, as no declaration's name is
// written at its place, that a body still names (a for's it and it_index,
// a tagged case's it), its type known. Null for any other.
static Ast_Var *implicit_name(Index_Names *x, Name_Visible *name) {
    if (x->declarations[name->declaration] >= 0) return nullptr;
    Ast *decl = x->n->declarations[name->declaration].decl;
    if (decl->kind != AST_VAR || !known_type(decl->type)) return nullptr;
    Ast_Var *var = (Ast_Var *)decl;
    return var->is_iterator || var->is_case_member ? var : nullptr;
}

// A scope's "implicit", when it holds any: each implicit name with its
// type, so completion knows what `it.` is.
static void write_implicit(Json_Writer *w, Index_Names *x, Name_Scope *s) {
    bool any = false;
    for (s64 v = 0; v < s->names.count && !any; v++) any = implicit_name(x, &s->names[v]) != nullptr;
    if (!any) return;
    json_write_key(w, str("implicit"));
    json_begin_array(w);
    for (s64 v = 0; v < s->names.count; v++) {
        Ast_Var *var = implicit_name(x, &s->names[v]);
        if (!var) continue;
        json_begin_array(w);
        json_write_string(w, var->name);
        json_write_string(w, type_name(x->a, var->type));
        json_write_s64(w, index_id(x, peeled_declaration(var->type)));
        json_end_array(w);
    }
    json_end_array(w);
}

// The declarations, references, strings and scopes (the header's), from
// x's names index of the tree.
static void write_names(Json_Writer *w, Index_Names *x) {
    Names *n = x->n;
    json_write_key(w, str("declarations"));
    json_begin_array(w);
    for (s64 i = 0; i < n->declarations.count; i++) {
        if (x->declarations[i] >= 0) write_declaration(w, x, &n->declarations[i]);
    }
    json_end_array(w);

    json_write_key(w, str("references"));
    json_begin_array(w);
    for (s64 i = 0; i < n->references.count; i++) {
        Name_Reference *r = &n->references[i];
        s32 declaration = x->declarations[r->declaration];
        if (declaration < 0 || r->at.file == x->made_file) continue;
        json_begin_array(w);
        json_write_s64(w, r->at.file);
        json_write_s64(w, offset_of(n, r->at));
        json_write_s64(w, r->length);
        json_write_s64(w, declaration);
        if (r->flags) json_write_s64(w, r->flags);
        json_end_array(w);
    }
    json_end_array(w);

    json_write_key(w, str("strings"));
    json_begin_array(w);
    for (s64 i = 0; i < n->strings.count; i++) {
        Name_String *s = &n->strings[i];
        if (s->at.file == x->made_file) continue;
        json_begin_array(w);
        json_write_s64(w, s->at.file);
        json_write_s64(w, offset_of(n, s->at));
        json_write_s64(w, s->length);
        json_write_s64(w, s->file);
        json_end_array(w);
    }
    json_end_array(w);

    json_write_key(w, str("scopes"));
    json_begin_array(w);
    for (s64 i = 0; i < n->scopes.count; i++) {
        if (x->scopes[i] < 0) continue;
        Name_Scope *s = &n->scopes[i];
        s64 start = offset_of(n, s->start);
        json_begin_object(w);
        json_write_key(w, str("file"));
        json_write_s64(w, s->start.file);
        json_write_key(w, str("range"));
        write_range(w, start, offset_of(n, s->end));
        json_write_key(w, str("parent"));
        json_write_s64(w, s->parent >= 0 ? x->scopes[s->parent] : -1);
        json_write_key(w, str("names"));
        json_begin_array(w);
        for (s64 v = 0; v < s->names.count; v++) {
            s32 declaration = x->declarations[s->names[v].declaration];
            if (declaration < 0) continue;
            s64 from = offset_of(n, s->names[v].from);
            json_begin_array(w);
            json_write_s64(w, declaration);
            json_write_s64(w, from >= 0 ? from : start);
            json_end_array(w);
        }
        json_end_array(w);
        write_implicit(w, x, s);
        json_end_object(w);
    }
    json_end_array(w);
}

// ---------------------------------------------------------------------------
// The code: types, calls and what was never checked

// What a walk over the program's code for the types or the calls (the
// header's) knows.
struct Index_Code {
    Index_Names *x;
    Json_Writer *w;
    bool calls;           // writing "calls"; else "types"
    Table<bool> written;  // each range written, by its three numbers (file, start, end)
};

// Node's range, in one of the project's files, in *start and *end: false
// for one in a read-only file or a made one, one with no range of its own
// (the checker made it: an operator's call, rig test's made main's), and
// one written already, whose range a node met before has: a member the
// checker made on the way to a field reached through a using field
// (member_chain: p.position is p.entity.position) has the range of the
// member written, p.position's. The member made on the way through an
// anonymous member has no name, and write_type leaves it out before it
// gets here.
static bool code_range(Index_Code *k, Ast *node, s64 *start, s64 *end) {
    Index_Names *x = k->x;
    s32 file = node->start.file;
    if (file < 0 || file >= x->project.count || !x->project[file] || !node_range(x->n, node, start, end) ||
        *end == *start) {
        return false;
    }
    s64 numbers[3] = {file, *start, *end};
    String key = {(const u8 *)numbers, (s64)sizeof numbers};
    if (table_get(&k->written, key)) return false;
    table_put(&k->written, string_copy(x->a, key), true);
    return true;
}

// The type a hover on a call or a member shows: [file, start, end, name],
// then its declaration's id, as a declaration's type_declaration, when the
// index declares one. Not a void one, nor one unknown (an error, or what
// depends on a generic's parameters in its shadow), nor an anonymous
// member's, which isn't written.
static void write_type(Index_Code *k, Ast *node) {
    if (node->kind != AST_CALL && node->kind != AST_MEMBER) return;
    if (node->kind == AST_MEMBER && !((Ast_Member *)node)->name.count) return;
    if (!known_type(node->type) || node->type->kind == TYPE_VOID) return;
    s64 start = 0, end = 0;
    if (!code_range(k, node, &start, &end)) return;
    json_begin_array(k->w);
    json_write_s64(k->w, node->start.file);
    json_write_s64(k->w, start);
    json_write_s64(k->w, end);
    json_write_string(k->w, type_name(k->x->a, node->type));
    s32 declaration = index_id(k->x, peeled_declaration(node->type));
    if (declaration >= 0) json_write_s64(k->w, declaration);
    json_end_array(k->w);
}

// An argument written, by its range: where it is among the call's.
struct Index_Argument {
    s64 start, end;
};

// A call of a procedure the index declares: [file, open_paren, end,
// procedure, arguments], each argument written [start, end, parameter],
// the parameter of the declared procedure (a generic's own, its baked ones
// among them) it fills; -1 for one past the fixed parameters, a '..T'
// parameter's one by one or its spread, or one of C's '..'. A generic's
// call keeps its baked arguments apart (Ast_Call.baked): they're put back
// in their place among the others, by where they're written.
static void write_call(Index_Code *k, Ast *node) {
    if (node->kind != AST_CALL) return;
    Ast_Call *call = (Ast_Call *)node;
    Index_Names *x = k->x;
    Names *n = x->n;
    s32 index = call->proc ? declaration_index(n, call->proc) : -1;
    s32 procedure = index >= 0 ? x->declarations[index] : -1;
    if (procedure < 0) return;
    // Its '(' within its range, which a call the parser read has.
    s64 start = 0, end = 0, paren = offset_of(n, call->pos);
    if (paren < 0 || !node_range(n, node, &start, &end) || paren < start || paren >= end) return;
    if (!code_range(k, node, &start, &end)) return;
    // The declared procedure's fixed parameters: those before its '..T'.
    Ast *declared = n->declarations[index].decl;
    s64 fixed = 0;
    if (declared->kind == AST_PROC) {
        Ast_Proc *proc = (Ast_Proc *)declared;
        while (fixed < proc->params.count && !proc->params[fixed]->is_variadic) fixed++;
    }
    // The arguments written, in the order written.
    Array<Index_Argument> arguments = {};
    Array<Ast *> *lists[] = {&call->args, &call->baked};
    for (Array<Ast *> *list : lists) {
        for (s64 i = 0; i < list->count; i++) {
            Index_Argument argument = {};
            if (!node_range(n, (*list)[i], &argument.start, &argument.end)) continue;
            s64 at = arguments.count;
            array_add(&arguments, argument);
            while (at > 0 && arguments[at - 1].start > argument.start) {
                arguments[at] = arguments[at - 1];
                at--;
            }
            arguments[at] = argument;
        }
    }
    Json_Writer *w = k->w;
    json_begin_array(w);
    json_write_s64(w, node->start.file);
    json_write_s64(w, paren);
    json_write_s64(w, end);
    json_write_s64(w, procedure);
    json_begin_array(w);
    for (s64 i = 0; i < arguments.count; i++) {
        json_begin_array(w);
        json_write_s64(w, arguments[i].start);
        json_write_s64(w, arguments[i].end);
        json_write_s64(w, i < fixed ? i : -1);
        json_end_array(w);
    }
    json_end_array(w);
    json_end_array(w);
    array_free(&arguments);
}

// Writes node itself, then everything under it, at any depth
// (ast_each_child, following an if's or an #if's arms along a loop, as
// names.cpp's walk does), a generic's call's baked arguments too, which no
// child holds.
static void code_walk(Ast *node, void *data) {
    Index_Code *k = (Index_Code *)data;
    for (Ast *arm = node; arm; arm = ast_next_arm(arm)) {
        if (k->calls) {
            write_call(k, arm);
        } else {
            write_type(k, arm);
        }
        if (arm->kind == AST_CALL) {
            Ast_Call *call = (Ast_Call *)arm;
            for (s64 i = 0; i < call->baked.count; i++) code_walk(call->baked[i], k);
        }
        ast_each_child(arm, code_walk, k);
    }
}

// Writes the conditions of the #if chain `first`, and of each chain in its
// branches, at any depth, as names.cpp's walk reaches them: the loader
// keeps only a file's outermost chains (Ast_File.ifs), deciding a taken
// branch's own where it meets them. A condition never checked, in a
// branch not taken or past the one that decided, has no types and calls
// no procedure, so it writes nothing.
static void code_conditions(Ast_If_Directive *first, Index_Code *k) {
    for (Ast *arm = first; arm; arm = ast_next_arm(arm)) {
        Ast_If_Directive *directive = (Ast_If_Directive *)arm;
        if (directive->condition) code_walk(directive->condition, k);
        Ast *branches[] = {directive->then_block, ast_next_arm(arm) ? nullptr : directive->else_part};
        for (Ast *branch : branches) {
            if (!branch || branch->kind != AST_BLOCK) continue;
            Array<Ast *> statements = ((Ast_Block *)branch)->statements;
            for (s64 i = 0; i < statements.count; i++) {
                if (statements[i]->kind == AST_IF_DIRECTIVE) code_conditions((Ast_If_Directive *)statements[i], k);
            }
        }
    }
}

// The types, or the calls, of the program's code as it was checked: its
// procedures and globals, a generic's #modify block, its top-level #runs
// and its top-level #ifs' conditions, nested ones too (code_conditions; a
// taken branch's declarations are among the procedures and globals; one
// not taken was never checked). A generic's own tree is never checked:
// its shadow is (Ast_File.shadows), what doesn't depend on its parameters
// typed as anywhere else; an instance's types are its own, so none of them
// is written. Nor is rig test's made main.
static void write_code(Json_Writer *w, Index_Names *x, Ast_File *tree, bool calls) {
    Index_Code k = {x, w, calls, {}};
    json_write_key(w, str(calls ? "calls" : "types"));
    json_begin_array(w);
    for (s64 i = 0; i < tree->procs.count; i++) {
        Ast_Proc *proc = tree->procs[i];
        if (proc->is_generic) {
            if (proc->modify) code_walk(proc->modify->proc, &k);
        } else if (proc != tree->made_main) {
            code_walk(proc, &k);
        }
    }
    for (s64 i = 0; i < tree->globals.count; i++) {
        Ast *g = tree->globals[i];
        if (g->kind == AST_STRUCT && ((Ast_Struct *)g)->is_generic) {
            if (((Ast_Struct *)g)->modify) code_walk(((Ast_Struct *)g)->modify->proc, &k);
        } else {
            code_walk(g, &k);
        }
    }
    for (s64 i = 0; i < tree->runs.count; i++) code_walk(tree->runs[i], &k);
    for (s64 i = 0; i < tree->ifs.count; i++) code_conditions(tree->ifs[i], &k);
    for (s64 i = 0; i < tree->shadows.count; i++) code_walk(tree->shadows[i]->proc, &k);
    json_end_array(w);
    table_free(&k.written);
}

static void write_unchecked_range(Json_Writer *w, s32 file, s64 start, s64 end, const char *why) {
    json_begin_object(w);
    json_write_key(w, str("file"));
    json_write_s64(w, file);
    json_write_key(w, str("range"));
    write_range(w, start, end);
    json_write_key(w, str("why"));
    json_write_string(w, str(why));
    json_end_object(w);
}

// The code never checked, in the project's files (the header's
// "unchecked"): the names index's #if branches, then the body of each
// generic procedure with no instance.
static void write_unchecked(Json_Writer *w, Index_Names *x, Ast_File *tree) {
    Names *n = x->n;
    json_write_key(w, str("unchecked"));
    json_begin_array(w);
    for (s64 i = 0; i < n->unchecked.count; i++) {
        Name_Range *r = &n->unchecked[i];
        s32 file = r->start.file;
        s64 start = offset_of(n, r->start), end = offset_of(n, r->end);
        if (file < 0 || file >= x->project.count || !x->project[file] || r->end.file != file || start < 0 ||
            end < start) {
            continue;
        }
        write_unchecked_range(w, file, start, end, "if");
    }
    for (s64 i = 0; i < tree->procs.count; i++) {
        Ast_Proc *proc = tree->procs[i];
        s64 start = 0, end = 0;
        if (!proc->is_generic || proc->instances.count || !proc->body) continue;
        s32 file = proc->body->start.file;
        if (file < 0 || file >= x->project.count || !x->project[file] || !node_range(n, proc->body, &start, &end)) {
            continue;
        }
        write_unchecked_range(w, file, start, end, "generic");
    }
    json_end_array(w);
}

// A text's hash (hash_string), as the index writes it: 16 lower-case hex
// digits.
static String hash_hex(Arena *a, u64 hash) {
    return string_printf(a, "%016llx", (unsigned long long)hash);
}

// The project's files only #if branches not taken load (the header's
// "unchecked_files").
static void write_unchecked_files(Json_Writer *w, Arena *a, Array<Lsp_Unchecked_File> files) {
    json_write_key(w, str("unchecked_files"));
    json_begin_array(w);
    for (s64 i = 0; i < files.count; i++) {
        json_begin_object(w);
        json_write_key(w, str("path"));
        json_write_string(w, files[i].path);
        json_write_key(w, str("hash"));
        json_write_string(w, hash_hex(a, files[i].hash));
        json_end_object(w);
    }
    json_end_array(w);
}

void lsp_check_write_index(Json_Writer *w, Compilation *c, Names *n, bool main_is_made,
                           Array<Lsp_Unchecked_File> unchecked_files) {
    Diagnostics *d = &c->d;
    // Without an index, a names index of no names, for its offsets alone.
    Names places = {};
    places.d = d;
    Names *at = n ? n : &places;
    // The tree's modules and imports are said only of a program loaded; but
    // one refused once loaded (module mode's test_module_is_given) has its
    // tree all the same, which still tells a library's files.
    Ast_File *tree = n ? c->tree : nullptr;
    Checker *kept = tree ? tree->kept : nullptr;
    s32 made_file = main_is_made ? 0 : -1;

    json_begin_object(w);
    json_write_key(w, str("loaded"));
    json_write_bool(w, n != nullptr);

    json_write_key(w, str("files"));
    json_begin_array(w);
    for (s32 f = 0; f < (s32)d->files.count; f++) {
        const Source_File *file = &d->files[f];
        json_begin_object(w);
        json_write_key(w, str("path"));
        json_write_string(w, file->absolute_path);
        json_write_key(w, str("project"));
        json_write_bool(w, lsp_check_project_file(d, c->tree, f, made_file));
        if (f == made_file) {
            json_write_key(w, str("made"));
            json_write_bool(w, true);
        }
        json_write_key(w, str("hash"));
        json_write_string(w, hash_hex(c->arena, hash_string(file->text)));
        if (tree) {
            json_write_key(w, str("module"));
            json_write_s64(w, f < tree->file_scope.count ? tree->file_scope[f] : 0);
            if (kept && f < kept->file_imports.count && kept->file_imports[f].count) {
                json_write_key(w, str("imports"));
                write_indexes(w, kept->file_imports[f]);
            }
        }
        json_end_object(w);
    }
    json_end_array(w);

    if (tree) {
        json_write_key(w, str("modules"));
        json_begin_array(w);
        for (s64 i = 0; i < tree->scopes.count; i++) {
            json_begin_object(w);
            json_write_key(w, str("name"));
            json_write_string(w, i == 0 ? String{} : tree->scopes[i].name);
            json_write_key(w, str("file"));
            json_write_s64(w, tree->scopes[i].module_file);
            json_write_key(w, str("imports"));
            write_indexes(w, kept && i < kept->check_scopes.count ? kept->check_scopes[i].imports : Array<s32>{});
            json_end_object(w);
        }
        json_end_array(w);
        json_write_key(w, str("preload"));
        json_write_s64(w, tree->preload_scope);
    }

    json_write_key(w, str("diagnostics"));
    json_begin_array(w);
    for (s64 i = 0; i < d->messages.count; i++) {
        const Diagnostic &m = d->messages[i];
        json_begin_object(w);
        if (m.pos.line > 0 && m.pos.file >= 0 && m.pos.file < d->files.count && m.pos.file != made_file) {
            s64 start = lsp_check_offset(at, m.pos);
            // diag_fill_ends gave every message with a place an end; one in
            // another file than its start, which none is, is its start's.
            s64 end = m.end.line > 0 && m.end.file == m.pos.file ? lsp_check_offset(at, m.end) : start;
            json_write_key(w, str("file"));
            json_write_s64(w, m.pos.file);
            json_write_key(w, str("range"));
            json_begin_array(w);
            json_write_s64(w, start);
            json_write_s64(w, end > start ? end : start);
            json_end_array(w);
        }
        json_write_key(w, str("message"));
        json_write_string(w, m.message);
        if (m.lines.count || m.context.count) {
            json_write_key(w, str("related"));
            json_begin_array(w);
            write_related_lines(w, at, m.lines, made_file);
            write_related_lines(w, at, m.context, made_file);
            json_end_array(w);
        }
        json_end_object(w);
    }
    json_end_array(w);

    if (n && tree) {
        Index_Names x = {};
        index_names_make(&x, n, c, tree, made_file);
        write_names(w, &x);
        write_code(w, &x, tree, false);
        write_code(w, &x, tree, true);
        write_unchecked(w, &x, tree);
        index_names_free(&x);
        write_unchecked_files(w, c->arena, unchecked_files);
    }
    json_end_object(w);
    names_free(&places);
}

// ---------------------------------------------------------------------------
// The command

// The project files only #if branches not taken reach (the header's
// "unchecked_files"), in c, loaded: each file `named` names (the loader's
// not_taken_loads) and, at any depth, each file the #loads of one of them
// name, in any of its branches (lsp_programs.h's scan_text); but a file
// the program reads, one outside the project's directory or in a
// read-only module's (a library's copy there, or rig's own modules), and
// one that can't be read. Each is read once, its overlay's text when it has
// one (in), else the disk's, for its hash. `directory` is the child's, which
// a relative project directory is from. On the heap; the paths are the
// arena's.
static Array<Lsp_Unchecked_File> lsp_check_unchecked_files(Arena *a, Compilation *c, Array<String> named,
                                                           const Lsp_Check_Input *in, String directory) {
    Array<Lsp_Unchecked_File> found = {};
    if (!named.count) return found;
    Diagnostics *d = &c->d;
    Ast_File *tree = c->tree;
    String project = path_absolute(a, directory, c->project.directory, HOST_IS_WINDOWS);
    Array<String> read_only = {};  // the read-only modules' directories
    for (s64 i = 1; i < tree->scopes.count; i++) {
        s32 module_file = tree->scopes[i].module_file;
        if (module_file >= 0 && !lsp_check_project_file(d, tree, module_file, -1)) {
            array_add(&read_only, path_directory(d->files[module_file].absolute_path, HOST_IS_WINDOWS));
        }
    }
    Array<String> queue = {};
    for (s64 i = 0; i < named.count; i++) array_add(&queue, named[i]);
    Lsp_Projects *projects = nullptr;  // scan_text's, made for the first file found
    for (s64 i = 0; i < queue.count; i++) {
        String path = queue[i], rest = {};
        bool left_out = !lsp_check_under(a, path, project, &rest);
        for (s64 m = 0; m < read_only.count && !left_out; m++) left_out = lsp_check_under(a, path, read_only[m], &rest);
        for (s64 f = 0; f < d->files.count && !left_out; f++) left_out = load_same_file(path, d->files[f].absolute_path);
        for (s64 f = 0; f < found.count && !left_out; f++) left_out = load_same_file(path, found[f].path);
        if (left_out) continue;
        String text = {};
        bool given = false;
        for (s64 o = 0; o < in->overlay_paths.count && !given; o++) {
            given = load_same_file(path, in->overlay_paths.data[o]);
            if (given) text = in->overlay_texts.data[o];
        }
        if (!given && !os_read_file(a, path, &text)) continue;
        array_add(&found, Lsp_Unchecked_File{path, hash_string(text)});
        if (!projects) projects = lsp_projects_make();
        Scanned_File scanned = {};
        scan_text(&scanned, path, text, projects);
        for (s64 l = 0; l < scanned.loads.count; l++) array_add(&queue, string_copy(a, scanned.loads[l]));
        scanned_file_free(&scanned);
    }
    if (projects) lsp_projects_free(projects);
    array_free(&queue);
    array_free(&read_only);
    return found;
}

// Checks the program `in` names, in editor mode, from `directory` (the
// child's), as the header's modes say, and gives its index, in the arena.
// What can't be loaded is said on stderr as rig check and rig test say it,
// and the index then says "loaded": false.
static String lsp_check_index(Arena *a, const Lsp_Check_Input *in, String directory) {
    Compilation c = {};
    c.arena = a;
    c.editor = true;
    c.overlay_paths = in->overlay_paths;
    c.overlay_texts = in->overlay_texts;
    Array<String> not_taken = {};
    c.not_taken_loads = &not_taken;
    bool module = in->mode == PROGRAM_MODE_MODULE;
    bool tests = module || in->mode == PROGRAM_MODE_TEST;

    // The main file and its text: a module's made main file, as rig test
    // DIR makes it, from the directory of the module.rig given; or the main
    // file, its overlay's text when it has one, so it isn't read (and
    // needn't be on the disk).
    String path = in->main;
    const String *given_text = nullptr;
    Test_Target target = {};
    bool loaded = true;
    // A module's named by its directory, as rig test DIR names it: "'DIR'
    // has no module.rig", "'DIR' isn't the module 'N' this project finds".
    String dir = module ? path_directory(in->main, HOST_IS_WINDOWS) : String{};
    if (module) {
        loaded = test_target_of_module(a, dir, dir, &target);
        path = target.path;
        given_text = &target.text;
        c.given_project = &target.project;
    } else {
        for (s64 i = 0; i < in->overlay_paths.count && !given_text; i++) {
            if (load_same_file(in->main, in->overlay_paths.data[i])) given_text = &in->overlay_texts.data[i];
        }
    }
    s32 only_scope = -1;  // a module's: its tests alone
    if (loaded) loaded = compilation_load(&c, lsp_check_main_path(a, path, directory), false, {}, {}, given_text);
    if (loaded && module) loaded = test_module_is_given(&c, &target, dir, &only_scope);

    Json_Writer w = {};
    if (loaded) {
        c.tree->no_compile_time_code = !in->run_compile_time_code;
        // rig test's program (test_steps): its tests, and the main made to
        // run them, when there are any.
        if (tests) {
            Array<Test_Entry> found = test_collect(c.tree, &c.project, &c.d, a, only_scope);
            c.tree->test_program = true;
            if (found.count) test_add_main(c.tree, found, &c.d, a);
            array_free(&found);
        }
        compilation_check(&c);
    }
    // Never compilation_print, which empties the messages.
    diag_sort(&c.d);
    diag_fill_ends(&c.d);
    if (loaded) {
        Names n = {};
        names_build(&n, c.tree, &c.d);
        Array<Lsp_Unchecked_File> unchecked = lsp_check_unchecked_files(a, &c, not_taken, in, directory);
        lsp_check_write_index(&w, &c, &n, module, unchecked);
        array_free(&unchecked);
        names_free(&n);
    } else {
        lsp_check_write_index(&w, &c, nullptr, module && c.d.files.count, {});
    }
    if (c.tree) check_kept_free(c.tree);
    compilation_free(&c);
    array_free(&not_taken);
    return json_take(a, &w);
}

int command_lsp_check(Arena *a, Array<String> words, void (*usage)()) {
    if (words.count) {
        usage();
        return 2;
    }
    // First, before anything the program does can print.
    Lsp_Check_Out *out = nullptr;
    if (!lsp_check_stdio(&out)) {
        fprintf(stderr, "rig: error: lsp-check can't set its standard output aside: " STR_FMT "\n",
                STR_ARG(os_error_message(a)));
        return 1;
    }
    String text = {};
    if (!os_read_stdin(a, &text)) {
        fprintf(stderr, "rig: error: cannot read standard input: " STR_FMT "\n", STR_ARG(os_error_message(a)));
        return 1;
    }
    Lsp_Check_Input in = {};
    String why = {};
    if (!lsp_check_read_input(a, text, &in, &why)) {
        fprintf(stderr, "rig: error: lsp-check's input: " STR_FMT "\n", STR_ARG(why));
        return 1;
    }
    String index = lsp_check_index(a, &in, os_current_directory(a));
    lsp_check_input_free(&in);
    if (!lsp_check_write(out, index)) {
        fprintf(stderr, "rig: error: lsp-check can't write its index: " STR_FMT "\n", STR_ARG(os_error_message(a)));
        return 1;
    }
    return 0;
}
