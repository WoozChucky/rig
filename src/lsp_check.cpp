// lsp_check.cpp: rig lsp-check, the language server's checker (lsp_check.h).
// It comes after driver.cpp and names.cpp in the unity build and calls
// their static functions: rig check's and rig test's steps (Compilation,
// compilation_load, compilation_check, test_target_of_module,
// test_module_is_given) and the names index's offset_of, so the index's
// offsets are the ones the names index finds its places at.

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

// The directory's own separators at its end are dropped first, so a root,
// "/" or "C:\", is followed by the separator after it in `main`. A path
// whose case folds to more or fewer bytes (a few letters outside ASCII
// do) can't be cut where the folded one is, and stays as it is.
String lsp_check_main_path(Arena *a, String main, String directory) {
    while (directory.count && is_separator(directory.data[directory.count - 1], HOST_IS_WINDOWS)) directory.count--;
    String folded_main = os_fold_case(a, main), folded_directory = os_fold_case(a, directory);
    if (folded_main.count != main.count || folded_directory.count != directory.count) return main;
    s64 n = directory.count;
    if (main.count <= n + 1 || memcmp(folded_main.data, folded_directory.data, (size_t)n) != 0 ||
        !is_separator(main.data[n], HOST_IS_WINDOWS)) {
        return main;
    }
    u8 *relative = (u8 *)arena_alloc(a, (u64)(main.count - n - 1), 1);
    for (s64 i = n + 1; i < main.count; i++) {
        relative[i - n - 1] = is_separator(main.data[i], HOST_IS_WINDOWS) ? '/' : main.data[i];
    }
    return {relative, main.count - n - 1};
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

void lsp_check_write_index(Json_Writer *w, Compilation *c, Names *n, bool main_is_made,
                           [[maybe_unused]] Array<Lsp_Unchecked_File> unchecked_files) {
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
        json_write_string(w, string_printf(c->arena, "%016llx", (unsigned long long)hash_string(file->text)));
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
    json_end_object(w);
    names_free(&places);
}

// ---------------------------------------------------------------------------
// The command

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
    if (module) {
        loaded = test_target_of_module(a, in->main, path_directory(in->main, HOST_IS_WINDOWS), &target);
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
    if (loaded && module) loaded = test_module_is_given(&c, &target, in->main, &only_scope);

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
        lsp_check_write_index(&w, &c, &n, module, {});
        names_free(&n);
    } else {
        lsp_check_write_index(&w, &c, nullptr, module && c.d.files.count, {});
    }
    if (c.tree) check_kept_free(c.tree);
    compilation_free(&c);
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
