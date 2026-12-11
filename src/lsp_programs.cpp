// lsp_programs.cpp: the programs of rig lsp's workspace (see
// lsp_programs.h): the projects, the scan of one file's tokens, the globs
// of the exclude setting, the walk of the folders, and the workspace, its
// files and its programs.

#include "lsp_programs.h"

#include "cache.h"
#include "lexer.h"
#include "lsp_os.h"

const char *program_mode_name(Program_Mode mode) {
    switch (mode) {
    case PROGRAM_MODE_PROGRAM: return "program";
    case PROGRAM_MODE_TEST: return "test";
    case PROGRAM_MODE_MODULE: return "module";
    case PROGRAM_MODE_BUILD: return "build";
    }
    return "program";
}

// x before y, byte by byte, a shorter one first when it's the other's
// start: below 0, 0 or above.
static int lsp_compare_bytes(String x, String y) {
    s64 n = x.count < y.count ? x.count : y.count;
    int c = n ? memcmp(x.data, y.data, (size_t)n) : 0;
    if (c) return c;
    return x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
}

// Whether `path` is `directory` or a path below it, by the text (both
// folded alike, or neither): its start, then a separator, unless the
// directory ends in one, as a root does.
static bool lsp_path_within(String path, String directory) {
    if (directory.count == 0 || path.count < directory.count) return false;
    if (memcmp(path.data, directory.data, (size_t)directory.count) != 0) return false;
    if (path.count == directory.count) return true;
    return lsp_is_separator(directory.data[directory.count - 1], HOST_IS_WINDOWS) ||
           lsp_is_separator(path.data[directory.count], HOST_IS_WINDOWS);
}

// `path` relative to `directory`, which holds it (lsp_path_within): what
// comes after it and the separator between them; "" for the directory
// itself.
static String lsp_relative(String path, String directory) {
    s64 skip = directory.count;
    if (skip && skip < path.count && !lsp_is_separator(directory.data[directory.count - 1], HOST_IS_WINDOWS)) skip++;
    if (skip > path.count) skip = path.count;
    return string_slice(path, skip, path.count - skip);
}

// ---------------------------------------------------------------------------
// Projects

// A project, as project_find gave it, its strings in the projects' arena.
// When its lock couldn't be read, project_find's failure: the project then
// has the lock's directory and no own module, so a file's imports reach
// only its modules/.
struct Lsp_Project {
    Project project;
    bool found;
};

struct Lsp_Projects {
    Arena arena;
    // By the folded directory of the files each was looked for from; a
    // forgotten one keeps its key with a null value (Table has no removal),
    // looked for again when next asked. A key is copied into the arena once.
    Table<Lsp_Project *> by_directory;
};

Lsp_Projects *lsp_projects_make() {
    Lsp_Projects *p = (Lsp_Projects *)heap_realloc(nullptr, sizeof(Lsp_Projects));
    *p = {};
    return p;
}

void lsp_projects_free(Lsp_Projects *p) {
    if (!p) return;
    table_free(&p->by_directory);
    arena_free(&p->arena);
    free(p);
}

void lsp_projects_forget(Lsp_Projects *p, String directory) {
    Arena scratch = arena_make(1024);
    String folded = os_fold_case(&scratch, directory);
    for (s64 i = 0; i < p->by_directory.capacity; i++) {
        Table_Slot<Lsp_Project *> *slot = &p->by_directory.slots[i];
        if (slot->used && slot->value && lsp_path_within(slot->key, folded)) slot->value = nullptr;
    }
    arena_free(&scratch);
}

// The project of the file at `path`, found once for its directory.
static const Lsp_Project *lsp_project_of(Lsp_Projects *p, Arena *scratch, String path) {
    String key = os_fold_case(scratch, path_directory(path, HOST_IS_WINDOWS));
    Lsp_Project **known = table_get(&p->by_directory, key);
    if (known && *known) return *known;
    Lsp_Project *project = arena_new<Lsp_Project>(&p->arena);
    String why = {};
    project->found = project_find(&p->arena, path, &project->project, &why);
    if (known) {
        *known = project;
    } else {
        table_put(&p->by_directory, string_copy(&p->arena, key), project);
    }
    return project;
}

// ---------------------------------------------------------------------------
// One file's scan

// Whether `name` is a module's (letters, digits and '_', a letter first):
// one an #import can name, never a path.
static bool lsp_module_name(String name) {
    if (name.count == 0) return false;
    for (s64 i = 0; i < name.count; i++) {
        u8 c = name.data[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter && !(i > 0 && ((c >= '0' && c <= '9') || c == '_'))) return false;
    }
    return true;
}

// Whether two names are one on this system: on Windows in either case.
static bool lsp_same_name(Arena *scratch, String x, String y) {
    return string_eq(os_fold_case(scratch, x), os_fold_case(scratch, y));
}

void scan_text(Scanned_File *f, String path, String text, Lsp_Projects *projects) {
    *f = {};
    // Small blocks: a workspace may hold thousands of files, each with a
    // few short strings.
    f->arena = arena_make(1024);
    f->path = string_copy(&f->arena, path);
    f->key = os_fold_case(&f->arena, f->path);
    Arena scratch = arena_make();
    String directory = path_directory(f->path, HOST_IS_WINDOWS);

    // Its project, and whether it is the project's own module or one of
    // its modules/. With no rig.lock above it, its project is its own
    // directory; but a module.rig in DIR/modules/NAME/ is then a module of
    // a program in DIR, which the compiler reads with the main file's
    // project, DIR: its imports are looked for in DIR/modules.
    const Project *project = &lsp_project_of(projects, &scratch, f->path)->project;
    f->project = string_copy(&f->arena, project->directory);
    if (project->own_module.count) {
        f->project_module = lsp_same_name(&scratch, f->path, path_join(&scratch, project->directory, str("module.rig")));
    }
    String imports_from = project->directory;
    if (lsp_same_name(&scratch, path_last_name(f->path, HOST_IS_WINDOWS), str("module.rig"))) {
        String modules = path_directory(directory, HOST_IS_WINDOWS);
        if (!project->lock_path.count && lsp_same_name(&scratch, path_last_name(modules, HOST_IS_WINDOWS), str("modules"))) {
            imports_from = path_directory(modules, HOST_IS_WINDOWS);
        }
        f->modules_module = lsp_same_name(&scratch, modules, path_join(&scratch, imports_from, str("modules")));
    }

    // Its tokens, read as the compiler reads them; its errors go nowhere.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, f->path, text);
    Array<Token> tokens = lex(&d, file, &scratch);

    // Each open brace: whether it opens an #if's branch at the top level.
    // `outside` counts the open braces that don't: the top level is where
    // it's 0, inside nothing but such branches. After an #if, or an else,
    // at the top level, the next '{' opens a branch: a condition holds no
    // brace (spec 4.9: the branch's '{' ends it), and after else comes the
    // branch, or another #if and its condition.
    Array<bool> braces = {};
    s64 outside = 0;
    bool branch_next = false;
    for (s64 i = 0; i < tokens.count; i++) {
        const Token *t = &tokens[i];
        // The last token is TOKEN_EOF, so every other has one after it.
        const Token *next = i + 1 < tokens.count ? &tokens[i + 1] : t;
        switch (t->kind) {
        case TOKEN_LBRACE: {
            bool branch = branch_next && outside == 0;
            array_add(&braces, branch);
            if (!branch) outside++;
            branch_next = false;
            break;
        }
        case TOKEN_RBRACE:
            // One too many closes nothing: the parser's error, not the
            // scan's.
            if (braces.count && !array_pop(&braces)) outside--;
            break;
        case TOKEN_ELSE:
            if (outside == 0) branch_next = true;
            break;
        case TOKEN_IDENT:
            if (outside == 0 && next->kind == TOKEN_COLON_COLON && string_eq(t->text, str("main"))) {
                f->declares_main = true;
            }
            break;
        case TOKEN_DIRECTIVE:
            if (string_eq(t->text, str("if"))) {
                if (outside == 0) branch_next = true;
            } else if (string_eq(t->text, str("test"))) {
                f->has_tests = true;
            } else if (string_eq(t->text, str("load")) && next->kind == TOKEN_STRING && next->string_value.count) {
                // As the loader finds it, then absolute, its ".." gone.
                String loaded = load_path(&scratch, f->path, next->string_value, HOST_IS_WINDOWS);
                array_add(&f->reaches, path_absolute(&f->arena, directory, loaded, HOST_IS_WINDOWS));
            } else if (string_eq(t->text, str("import")) && next->kind == TOKEN_STRING) {
                String name = next->string_value;
                if (string_eq(name, str("Compiler"))) f->imports_compiler = true;
                // The project's files the import reaches: its own module,
                // or one of its modules/, whether it's there yet or not
                // (it's reached when it's a scanned file, so one made
                // later joins the program as it's scanned). Anything else
                // is a library's or rig's own.
                if (!lsp_module_name(name)) break;
                String modules = path_join(&scratch, imports_from, str("modules"));
                String module = path_join(&f->arena, path_join(&scratch, modules, name), str("module.rig"));
                if (project->own_module.count && string_eq(name, project->own_module)) {
                    // Its modules/NAME too, which the compiler looks in
                    // when there's no module.rig beside the lock
                    // (module_find).
                    array_add(&f->reaches, path_join(&f->arena, project->directory, str("module.rig")));
                    f->own_module_elsewhere = module;
                } else {
                    array_add(&f->imports, module);
                }
            }
            break;
        default:
            break;
        }
    }
    array_free(&braces);
    array_free(&tokens);
    diag_free(&d);
    arena_free(&scratch);
}

void scanned_file_free(Scanned_File *f) {
    array_free(&f->reaches);
    array_free(&f->imports);
    arena_free(&f->arena);
    *f = {};
}

// ---------------------------------------------------------------------------
// Globs

// Whether `c` separates names in a glob or a relative path.
static bool lsp_glob_separator(u8 c, bool windows) {
    return c == '/' || (windows && c == '\\');
}

// `s`'s names, slices of it, the empty ones dropped; the array on the heap.
static Array<String> lsp_glob_names(String s, bool windows) {
    Array<String> names = {};
    for (s64 at = 0; at < s.count;) {
        s64 end = at;
        while (end < s.count && !lsp_glob_separator(s.data[end], windows)) end++;
        if (end > at) array_add(&names, string_slice(s, at, end - at));
        at = end + 1;
    }
    return names;
}

// The length of the character starting at `at`: utf8_length's, or one for
// a byte that isn't part of valid UTF-8, as lsp_text.cpp counts it.
static s64 lsp_character_length(String s, s64 at) {
    int n = utf8_length(s, at);
    return n ? n : 1;
}

static u8 lsp_ascii_lower(u8 c) {
    return c >= 'A' && c <= 'Z' ? (u8)(c + ('a' - 'A')) : c;
}

// Whether the glob's name `pattern` matches the name `name`: `*` any run of
// characters, `?` one, anything else itself (an ASCII letter in either case
// with `windows`). The usual way, backtracking to the last `*` on a mismatch:
// each `*` only ever takes one more character, so it's quadratic at worst.
static bool lsp_glob_name_match(String pattern, String name, bool windows) {
    s64 p = 0, n = 0, star = -1, star_n = 0;
    while (n < name.count) {
        if (p < pattern.count && pattern.data[p] == '*') {
            star = p++;
            star_n = n;
        } else if (p < pattern.count && pattern.data[p] == '?') {
            p++;
            n += lsp_character_length(name, n);
        } else if (p < pattern.count && (pattern.data[p] == name.data[n] ||
                                         (windows && lsp_ascii_lower(pattern.data[p]) == lsp_ascii_lower(name.data[n])))) {
            p++;
            n++;
        } else if (star >= 0) {
            p = star + 1;
            star_n += lsp_character_length(name, star_n);
            n = star_n;
        } else {
            return false;
        }
    }
    while (p < pattern.count && pattern.data[p] == '*') p++;
    return p == pattern.count;
}

// Whether the glob's names from `g` on match the path's from `n` on: a `**`
// takes no name, or one and goes on taking.
static bool lsp_glob_names_match(Array<String> glob, s64 g, Array<String> names, s64 n, bool windows) {
    for (; g < glob.count; g++, n++) {
        if (string_eq(glob[g], str("**"))) {
            for (s64 k = n; k <= names.count; k++) {
                if (lsp_glob_names_match(glob, g + 1, names, k, windows)) return true;
            }
            return false;
        }
        if (n >= names.count || !lsp_glob_name_match(glob[g], names[n], windows)) return false;
    }
    return n == names.count;
}

bool lsp_glob_match(String glob, String relative, bool windows) {
    // With `windows` the case doesn't count: on Windows both are folded as
    // its names are (os_fold_case: every letter, ä as Ä), which leaves `*`,
    // `?` and the separators as they are; on another system, which has no
    // such fold, the match folds the ASCII letters alone.
    Arena scratch = {};
    if (windows && HOST_IS_WINDOWS) {
        glob = os_fold_case(&scratch, glob);
        relative = os_fold_case(&scratch, relative);
    }
    Array<String> glob_names = lsp_glob_names(glob, windows);
    Array<String> names = lsp_glob_names(relative, windows);
    bool match = lsp_glob_names_match(glob_names, 0, names, 0, windows);
    array_free(&glob_names);
    array_free(&names);
    arena_free(&scratch);
    return match;
}

// Whether one of `exclude`'s globs matches `relative`.
static bool lsp_excluded(Array<String> exclude, String relative) {
    for (s64 i = 0; i < exclude.count; i++) {
        if (lsp_glob_match(exclude[i], relative, HOST_IS_WINDOWS)) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// The walk

// Whether the walk leaves the directory at `path` (named `name`, within a
// folder) out: a name starting with '.', a vendored library's copy, or one
// of `skipped`, rig's own module places and the cache, folded.
static bool lsp_skips_directory(Arena *scratch, String path, String name, Array<String> skipped) {
    if (name.count && name.data[0] == '.') return true;
    String folded = os_fold_case(scratch, path);
    for (s64 i = 0; i < skipped.count; i++) {
        if (string_eq(folded, skipped[i])) return true;
    }
    return os_file_exists(path_join(scratch, path, str(VENDOR_MARKER)));
}

// The directories the walk leaves out besides those of its own rules:
// `places` and `cache`, those not empty, folded, in the arena.
static Array<String> lsp_skipped_places(Arena *a, const Module_Places *places, String cache) {
    Array<String> skipped = {};
    for (String place : places->places) {
        if (place.count) array_add(&skipped, os_fold_case(a, place));
    }
    if (cache.count) array_add(&skipped, os_fold_case(a, cache));
    return skipped;
}

// The file at `path` read, or an empty text when it can't be (its own
// check says why), and scanned, on the heap.
static Scanned_File *lsp_scan_from_disk(String path, Lsp_Projects *projects) {
    Arena scratch = arena_make();
    String text = {};
    if (!os_read_file(&scratch, path, &text)) text = {};
    Scanned_File *f = (Scanned_File *)heap_realloc(nullptr, sizeof(Scanned_File));
    scan_text(f, path, text, projects);
    arena_free(&scratch);
    return f;
}

void scan_folders(Array<String> folders, Array<String> exclude, const Module_Places *places, String cache,
                  Scan_Result *out) {
    *out = {};
    s64 start = lsp_milliseconds();
    out->projects = lsp_projects_make();
    Arena scratch = arena_make();
    Array<String> skipped = lsp_skipped_places(&scratch, places, cache);
    // The directories left to walk, a stack, so a tree of any depth takes
    // no more of the thread's stack than one directory.
    Array<String> left = {};
    for (s64 i = 0; i < folders.count && !out->capped; i++) {
        String folder = folders[i];
        array_add(&left, folder);
        while (left.count && !out->capped) {
            String directory = array_pop(&left);
            out->directories++;
            Array<String> names = {};
            if (!os_list_directory(&scratch, directory, &names)) continue;  // gone, or can't be read: none
            for (s64 k = 0; k < names.count && !out->capped; k++) {
                String path = path_join(&scratch, directory, names[k]);
                // A link to a directory isn't followed, so links can't make
                // the walk go round; a link to a .rig file is taken.
                File_Kind kind = os_file_kind(path);
                if (kind == FILE_KIND_DIRECTORY) {
                    if (!lsp_skips_directory(&scratch, path, names[k], skipped)) array_add(&left, path);
                    continue;
                }
                if (!is_rig_file(names[k])) continue;
                if (kind != FILE_KIND_FILE && !(kind == FILE_KIND_LINK && os_is_file(path))) continue;
                if (lsp_excluded(exclude, lsp_relative(path, folder))) continue;
                if (out->files.count == SCAN_MAX_FILES) {
                    out->capped = true;
                    break;
                }
                array_add(&out->files, lsp_scan_from_disk(path, out->projects));
            }
            array_free(&names);
        }
        left.count = 0;
    }
    array_free(&left);
    array_free(&skipped);
    arena_free(&scratch);
    out->milliseconds = lsp_milliseconds() - start;
}

void scan_result_free(Scan_Result *r) {
    for (s64 i = 0; i < r->files.count; i++) {
        scanned_file_free(r->files[i]);
        free(r->files[i]);
    }
    array_free(&r->files);
    lsp_projects_free(r->projects);
    *r = {};
}

// ---------------------------------------------------------------------------
// The workspace

void workspace_make(Lsp_Workspace *w) {
    *w = {};
    w->places = module_places(&w->arena);
    String why = {};
    if (!cache_directory(&w->arena, &w->cache, &why)) w->cache = {};
    w->projects = lsp_projects_make();
    w->next_id = 1;
}

// Frees one file, scanned on the heap.
static void lsp_file_free(Scanned_File *f) {
    scanned_file_free(f);
    free(f);
}

// Frees every file and empties the table.
static void lsp_files_free(Lsp_Workspace *w) {
    for (s64 i = 0; i < w->files.capacity; i++) {
        if (w->files.slots[i].used && w->files.slots[i].value) lsp_file_free(w->files.slots[i].value);
    }
    table_free(&w->files);
    arena_free(&w->keys);
}

static void lsp_programs_free(Array<Lsp_Program> *programs, Arena *arena) {
    for (s64 i = 0; i < programs->count; i++) array_free(&(*programs)[i].files);
    array_free(programs);
    arena_free(arena);
}

void workspace_free(Lsp_Workspace *w) {
    lsp_files_free(w);
    lsp_projects_free(w->projects);
    lsp_programs_free(&w->programs, &w->programs_arena);
    arena_free(&w->arena);
    *w = {};
}

// Puts `f` in the table, in place of the file it scans again, which is
// freed.
static void lsp_put_file(Lsp_Workspace *w, Scanned_File *f) {
    Scanned_File **known = table_get(&w->files, f->key);
    if (known) {
        if (*known) lsp_file_free(*known);
        *known = f;
    } else {
        table_put(&w->files, string_copy(&w->keys, f->key), f);
    }
}

void workspace_take_scan(Lsp_Workspace *w, Scan_Result *r) {
    lsp_files_free(w);
    // Two folders, one inside the other, give a file twice: the second
    // takes the first's place.
    for (s64 i = 0; i < r->files.count; i++) lsp_put_file(w, r->files[i]);
    array_free(&r->files);
    lsp_projects_free(w->projects);
    w->projects = r->projects;
    *r = {};
}

bool workspace_takes(Lsp_Workspace *w, String path) {
    if (!is_rig_file(path)) return false;
    Arena scratch = arena_make();
    Array<String> skipped = lsp_skipped_places(&scratch, &w->places, w->cache);
    String folded = os_fold_case(&scratch, path);
    bool takes = false;
    for (s64 i = 0; i < w->folders.count && !takes; i++) {
        String folder = w->folders[i];
        String folded_folder = os_fold_case(&scratch, folder);
        if (!lsp_path_within(folded, folded_folder) || folded.count == folded_folder.count) continue;
        // The relative path's names, each of a directory but the last: one
        // the walk enters, no link (to a directory, which it never follows)
        // and none it leaves out. One that's gone is no link: a file
        // deleted with its directory is taken away.
        String relative = lsp_relative(path, folder);
        takes = !lsp_excluded(w->exclude, relative);
        for (s64 at = 0; takes;) {
            s64 end = at;
            while (end < relative.count && !lsp_is_separator(relative.data[end], HOST_IS_WINDOWS)) end++;
            if (end == relative.count) break;
            String directory = string_slice(path, 0, path.count - relative.count + end);
            takes = os_file_kind(directory) != FILE_KIND_LINK &&
                    !lsp_skips_directory(&scratch, directory, string_slice(relative, at, end - at), skipped);
            at = end + 1;
        }
    }
    array_free(&skipped);
    arena_free(&scratch);
    return takes;
}

void workspace_rescan_file(Lsp_Workspace *w, String path, String text, bool exists) {
    Arena scratch = arena_make();
    if (workspace_takes(w, path)) {
        if (exists) {
            Scanned_File *f = (Scanned_File *)heap_realloc(nullptr, sizeof(Scanned_File));
            scan_text(f, path, text, w->projects);
            lsp_put_file(w, f);
        } else {
            Scanned_File **known = table_get(&w->files, os_fold_case(&scratch, path));
            if (known && *known) {
                lsp_file_free(*known);
                *known = nullptr;
            }
        }
    }
    arena_free(&scratch);
}

void workspace_lock_changed(Lsp_Workspace *w, String lock_path) {
    Arena scratch = arena_make();
    String directory = path_directory(lock_path, HOST_IS_WINDOWS);
    lsp_projects_forget(w->projects, directory);
    // Each file below it read again in its place: no key is added, so the
    // table's slots stay where they are while they're walked.
    String folded = os_fold_case(&scratch, directory);
    for (s64 i = 0; i < w->files.capacity; i++) {
        Table_Slot<Scanned_File *> *slot = &w->files.slots[i];
        if (!slot->used || !slot->value || !lsp_path_within(slot->key, folded)) continue;
        Scanned_File *old = slot->value;
        slot->value = os_file_exists(old->path) ? lsp_scan_from_disk(old->path, w->projects) : nullptr;
        lsp_file_free(old);
    }
    arena_free(&scratch);
}

// A scanned file, and where it goes in "by path" order: its folder's index
// (the folders' count for none), then its path relative to it.
struct Lsp_Ordered_File {
    Scanned_File *file;
    s64 folder;
    String relative;
};

static int lsp_compare_ordered(const void *x, const void *y) {
    const Lsp_Ordered_File *a = (const Lsp_Ordered_File *)x, *b = (const Lsp_Ordered_File *)y;
    if (a->folder != b->folder) return a->folder < b->folder ? -1 : 1;
    int c = lsp_compare_bytes(a->relative, b->relative);
    return c ? c : lsp_compare_bytes(a->file->key, b->file->key);
}

// What workspace_programs works with: the files in order, their edges, and
// the programs as they're listed.
struct Lsp_Programs_Work {
    Array<Lsp_Ordered_File> files;
    Table<s64> index;        // a file's key: its place in `files`
    Array<s64> edge_start;   // file i's edges: edges[edge_start[i]] to edges[edge_start[i + 1]]
    Array<s64> edges;        // the files it reaches, itself never among them
    Array<s64> visited;      // the closure that last visited each file
    s64 closures;
    Array<s64> closure;      // the last closure's files, in the order reached
    Array<bool> in_closure;  // in some listed program's closure
    Arena *arena;            // the new programs'
    Array<Lsp_Program> programs;
    Table<s64> listed;       // a main file's key: its program's place in `programs`
};

// The files file `i` reaches at any depth, itself first, into
// work->closure.
static void lsp_closure(Lsp_Programs_Work *work, s64 i) {
    work->closures++;
    work->closure.count = 0;
    array_add(&work->closure, i);
    work->visited[i] = work->closures;
    for (s64 next = 0; next < work->closure.count; next++) {
        s64 at = work->closure[next];
        for (s64 e = work->edge_start[at]; e < work->edge_start[at + 1]; e++) {
            s64 j = work->edges[e];
            if (work->visited[j] == work->closures) continue;
            work->visited[j] = work->closures;
            array_add(&work->closure, j);
        }
    }
}

// The mode of the program whose main file is file `root`, and whose
// closure is the last one worked out.
static Program_Mode lsp_mode_of(Lsp_Programs_Work *work, s64 root) {
    const Scanned_File *main_file = work->files[root].file;
    if (main_file->project_module || main_file->modules_module) return PROGRAM_MODE_MODULE;
    bool tests = false, compiler = false;
    for (s64 i = 0; i < work->closure.count; i++) {
        const Scanned_File *f = work->files[work->closure[i]].file;
        if (f->declares_main) return PROGRAM_MODE_PROGRAM;
        compiler = compiler || f->imports_compiler;
        tests = tests || f->has_tests;
    }
    return compiler ? PROGRAM_MODE_BUILD : tests ? PROGRAM_MODE_TEST : PROGRAM_MODE_PROGRAM;
}

// Lists a program whose main file is `main`, with `mode`: its files the
// last closure's when `scanned`, else its main file's alone. A main file
// listed already keeps its place, and its mode unless `program` (the main
// setting's) says otherwise.
static void lsp_list_program(Lsp_Programs_Work *work, String main, String key, Program_Mode mode, bool scanned,
                             bool program) {
    s64 *known = table_get(&work->listed, key);
    if (known) {
        if (program) work->programs[*known].mode = PROGRAM_MODE_PROGRAM;
        return;
    }
    Lsp_Program p = {};
    p.main = string_copy(work->arena, main);
    p.key = string_copy(work->arena, key);
    p.mode = mode;
    if (scanned) {
        for (s64 i = 0; i < work->closure.count; i++) {
            s64 j = work->closure[i];
            work->in_closure[j] = true;
            array_add(&p.files, string_copy(work->arena, work->files[j].file->key));
        }
    } else {
        array_add(&p.files, p.key);
    }
    table_put(&work->listed, p.key, work->programs.count);
    array_add(&work->programs, p);
}

// Lists the program of the scanned file `i`, with its closure's mode, or
// `mode` when it's given (not -1).
static void lsp_list_file(Lsp_Programs_Work *work, s64 i, s32 mode, bool program) {
    lsp_closure(work, i);
    Program_Mode m = mode >= 0 ? (Program_Mode)mode : lsp_mode_of(work, i);
    const Scanned_File *f = work->files[i].file;
    lsp_list_program(work, f->path, f->key, m, true, program);
}

// Whether two lists of programs are the same: each program, its id, main
// file, mode and files, in the same order.
static bool lsp_same_programs(Array<Lsp_Program> x, Array<Lsp_Program> y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        if (x[i].id != y[i].id || x[i].mode != y[i].mode || !string_eq(x[i].main, y[i].main) ||
            x[i].files.count != y[i].files.count) {
            return false;
        }
        for (s64 k = 0; k < x[i].files.count; k++) {
            if (!string_eq(x[i].files[k], y[i].files[k])) return false;
        }
    }
    return true;
}

bool workspace_programs(Lsp_Workspace *w, Array<String> open_paths, Array<s64> *added, Array<s64> *removed) {
    Arena scratch = arena_make();
    Arena arena = {};
    Lsp_Programs_Work work = {};
    work.arena = &arena;

    // The files, by path.
    Array<String> folders = {};
    for (s64 i = 0; i < w->folders.count; i++) array_add(&folders, os_fold_case(&scratch, w->folders[i]));
    for (s64 i = 0; i < w->files.capacity; i++) {
        Scanned_File *f = w->files.slots[i].used ? w->files.slots[i].value : nullptr;
        if (!f) continue;
        Lsp_Ordered_File o = {f, folders.count, f->path};
        for (s64 k = 0; k < folders.count && o.folder == folders.count; k++) {
            if (lsp_path_within(f->key, folders[k])) {
                o.folder = k;
                // '/' between names, as on every system.
                String relative = string_copy(&scratch, lsp_relative(f->path, w->folders[k]));
                for (s64 c = 0; c < relative.count; c++) {
                    if (relative.data[c] == '\\') ((u8 *)relative.data)[c] = '/';
                }
                o.relative = relative;
            }
        }
        array_add(&work.files, o);
    }
    if (work.files.count) {
        qsort(work.files.data, (size_t)work.files.count, sizeof(Lsp_Ordered_File), lsp_compare_ordered);
    }
    s64 n = work.files.count;
    for (s64 i = 0; i < n; i++) table_put(&work.index, work.files[i].file->key, i);

    // The edges, and the files some other file reaches.
    Array<bool> reached = {};
    for (s64 i = 0; i < n; i++) {
        array_add(&work.edge_start, work.edges.count);
        array_add(&reached, false);
        array_add(&work.visited, (s64)0);
        array_add(&work.in_closure, false);
    }
    for (s64 i = 0; i < n; i++) {
        work.edge_start[i] = work.edges.count;
        Scanned_File *f = work.files[i].file;
        // An import of the project's own module reaches its modules/NAME,
        // one more import, only when its module.rig is no scanned file, as
        // the compiler takes the module.rig when there is one.
        s64 imports = f->imports.count;
        if (f->own_module_elsewhere.count &&
            !table_get(&work.index, os_fold_case(&scratch, path_join(&scratch, f->project, str("module.rig"))))) {
            imports++;
        }
        for (s64 k = 0; k < f->reaches.count + imports; k++) {
            bool import = k >= f->reaches.count;
            String path = !import                                   ? f->reaches[k]
                          : k - f->reaches.count < f->imports.count ? f->imports[k - f->reaches.count]
                                                                    : f->own_module_elsewhere;
            s64 *j = table_get(&work.index, os_fold_case(&scratch, path));
            if (!j || *j == i) continue;
            // A module's directory is named as the import names it, byte
            // for byte, as the compiler finds it (module_in_place): on
            // Windows too, #import "Shapes" finds no modules/shapes.
            if (import && !string_eq(path_last_name(path_directory(work.files[*j].file->path, HOST_IS_WINDOWS),
                                                    HOST_IS_WINDOWS),
                                     path_last_name(path_directory(path, HOST_IS_WINDOWS), HOST_IS_WINDOWS))) {
                continue;
            }
            array_add(&work.edges, *j);
            reached[*j] = true;
        }
    }
    array_add(&work.edge_start, work.edges.count);

    // The closures of the scan roots, the project modules and the main
    // setting's files decide which files only a cycle reaches; they're
    // listed in order after.
    for (s64 i = 0; i < n; i++) {
        if (reached[i]) continue;
        lsp_closure(&work, i);
        for (s64 k = 0; k < work.closure.count; k++) work.in_closure[work.closure[k]] = true;
    }
    for (s64 i = 0; i < n; i++) {
        if (!work.files[i].file->project_module) continue;
        lsp_closure(&work, i);
        for (s64 k = 0; k < work.closure.count; k++) work.in_closure[work.closure[k]] = true;
    }
    for (s64 m = 0; m < w->mains.count; m++) {
        s64 *i = table_get(&work.index, os_fold_case(&scratch, w->mains[m]));
        if (!i) continue;
        lsp_closure(&work, *i);
        for (s64 k = 0; k < work.closure.count; k++) work.in_closure[work.closure[k]] = true;
    }
    Array<bool> cycle_only = {};
    for (s64 i = 0; i < n; i++) array_add(&cycle_only, !work.in_closure[i]);

    // The list: the scan roots and the files only a cycle reaches, by
    // path; the project modules; the main setting's; the open .rig
    // documents the scan doesn't hold, but for a library's (a client may
    // sync a rig.lock or any other file too).
    for (s64 i = 0; i < n; i++) {
        if (!reached[i] || cycle_only[i]) lsp_list_file(&work, i, -1, false);
    }
    for (s64 i = 0; i < n; i++) {
        if (work.files[i].file->project_module) lsp_list_file(&work, i, PROGRAM_MODE_MODULE, false);
    }
    for (s64 m = 0; m < w->mains.count; m++) {
        String key = os_fold_case(&scratch, w->mains[m]);
        s64 *i = table_get(&work.index, key);
        if (i) {
            lsp_list_file(&work, *i, PROGRAM_MODE_PROGRAM, true);
        } else {
            lsp_list_program(&work, w->mains[m], key, PROGRAM_MODE_PROGRAM, false, true);
        }
    }
    for (s64 d = 0; d < open_paths.count; d++) {
        String key = os_fold_case(&scratch, open_paths[d]);
        if (!is_rig_file(open_paths[d]) || table_get(&work.index, key) || workspace_is_library(w, open_paths[d])) {
            continue;
        }
        lsp_list_program(&work, open_paths[d], key, PROGRAM_MODE_PROGRAM, false, false);
    }

    // The ids: a program keeps its own while its main file's key and its
    // mode stay; any other gets a new one.
    Table<s64> old = {};
    Array<bool> kept = {};
    for (s64 i = 0; i < w->programs.count; i++) {
        table_put(&old, w->programs[i].key, i);
        array_add(&kept, false);
    }
    for (s64 i = 0; i < work.programs.count; i++) {
        Lsp_Program *p = &work.programs[i];
        s64 *was = table_get(&old, p->key);
        if (was && w->programs[*was].mode == p->mode) {
            p->id = w->programs[*was].id;
            kept[*was] = true;
        } else {
            p->id = w->next_id++;
            array_add(added, p->id);
        }
    }
    for (s64 i = 0; i < w->programs.count; i++) {
        if (!kept[i]) array_add(removed, w->programs[i].id);
    }
    bool changed = !lsp_same_programs(w->programs, work.programs);
    lsp_programs_free(&w->programs, &w->programs_arena);
    w->programs = work.programs;
    w->programs_arena = arena;

    table_free(&old);
    array_free(&kept);
    array_free(&cycle_only);
    array_free(&reached);
    array_free(&folders);
    array_free(&work.files);
    table_free(&work.index);
    array_free(&work.edge_start);
    array_free(&work.edges);
    array_free(&work.visited);
    array_free(&work.closure);
    array_free(&work.in_closure);
    table_free(&work.listed);
    arena_free(&scratch);
    return changed;
}

void workspace_programs_of(Lsp_Workspace *w, String path, Array<s64> *ids) {
    Arena scratch = arena_make(1024);
    String key = os_fold_case(&scratch, path);
    for (s64 i = 0; i < w->programs.count; i++) {
        Lsp_Program *p = &w->programs[i];
        for (s64 k = 0; k < p->files.count; k++) {
            if (string_eq(p->files[k], key)) {
                array_add(ids, p->id);
                break;
            }
        }
    }
    arena_free(&scratch);
}

bool workspace_is_library(Lsp_Workspace *w, String path) {
    Arena scratch = arena_make(1024);
    String folded = os_fold_case(&scratch, path);
    Array<String> skipped = lsp_skipped_places(&scratch, &w->places, w->cache);
    bool library = false;
    for (s64 i = 0; i < skipped.count && !library; i++) library = lsp_path_within(folded, skipped[i]);
    // A vendored copy: a directory above it holds the marker. The walk up
    // ends at the root, which is its own directory.
    for (String directory = path_directory(path, HOST_IS_WINDOWS); !library && directory.count;) {
        library = os_file_exists(path_join(&scratch, directory, str(VENDOR_MARKER)));
        String up = path_directory(directory, HOST_IS_WINDOWS);
        if (string_eq(up, directory)) break;
        directory = up;
    }
    array_free(&skipped);
    arena_free(&scratch);
    return library;
}
