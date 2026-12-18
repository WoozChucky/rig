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
    // a program in DIR, as rig test finds it from the directory around
    // modules/ (spec 10.1): as a main file it looks for its imports in
    // DIR/modules.
    const Project *project = &lsp_project_of(projects, &scratch, f->path)->project;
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
    f->project = string_copy(&f->arena, imports_from);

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
                array_add(&f->loads, path_absolute(&f->arena, directory, loaded, HOST_IS_WINDOWS));
            } else if (string_eq(t->text, str("import")) && next->kind == TOKEN_STRING) {
                String name = next->string_value;
                if (string_eq(name, str("Compiler"))) f->imports_compiler = true;
                // The name, which a program's files are looked for by from
                // its main file's project (workspace_programs): one that
                // isn't a module's, as the compiler has it (load.cpp's
                // is_module_name, `program` none), is looked for nowhere,
                // and Preload is always rig's (module_find).
                if (is_module_name(name) && !string_eq(name, str("Preload"))) {
                    array_add(&f->imports, string_copy(&f->arena, name));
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
    array_free(&f->loads);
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

// `s` copied to the heap, for a directory left to walk: the walk's memory
// is then what it has left to walk, not what it has walked.
static String lsp_heap_string(String s) {
    u8 *bytes = (u8 *)heap_realloc(nullptr, (u64)(s.count ? s.count : 1));
    if (s.count) memcpy(bytes, s.data, (size_t)s.count);
    return String{bytes, s.count};
}

// Whether `stop` (null: none) says to stop.
static bool lsp_stop_asked(const s32 *stop) {
    return stop && __atomic_load_n(stop, __ATOMIC_ACQUIRE) != 0;
}

// A walk of directories under a root it's given, as the scan walks them
// (lsp_programs.h): a workspace folder for scan_folders and
// walk_directories, a project's directory for walk_project. What it leaves
// out, where its files go and how it went.
struct Lsp_Walk {
    Array<String> exclude;
    Array<String> skipped;  // lsp_skipped_places'
    const s32 *stop;        // null: none
    s64 room;               // how many more files it may take
    s64 max_directories;    // the most it counts, 0 for no limit
    // The directories it counts apart (walk_project's), at most
    // max_directories of them too: those one of `uncounted`'s globs
    // matches, relative to the one of `uncounted_folders` that holds them,
    // and every one below them.
    Array<String> uncounted_folders;
    Array<String> uncounted;
    Lsp_Projects *projects;
    Array<Scanned_File *> *files;
    s64 directories;          // listed
    s64 counted;              // listed and counted, the rest counted apart
    bool capped;              // it found a file past its room
    bool directories_capped;  // it had a directory past max_directories, either count's
    bool stopped;             // `stop` ended it
};

// A directory a walk has left to list, on the heap, and whether it's
// counted apart (Lsp_Walk's `uncounted`).
struct Lsp_Walk_Left {
    String path;
    bool uncounted;
};

// Whether the walk counts the directory at `path` apart: one
// of its `uncounted` globs matches it, relative to one of its
// `uncounted_folders` that holds it.
static bool lsp_walk_uncounted(Lsp_Walk *walk, Arena *scratch, String path) {
    if (walk->uncounted.count == 0) return false;
    String folded = os_fold_case(scratch, path);
    for (s64 i = 0; i < walk->uncounted_folders.count; i++) {
        String folder = walk->uncounted_folders[i];
        String folded_folder = os_fold_case(scratch, folder);
        if (folded.count > folded_folder.count && lsp_path_within(folded, folded_folder) &&
            lsp_excluded(walk->uncounted, lsp_relative(path, folder))) {
            return true;
        }
    }
    return false;
}

// Walks `start`, `folder` or a directory below it that the walk enters,
// at any depth, adding the .rig files it takes to walk->files. Stop is
// looked at before each directory is listed and each file read, so a
// stop ends it within one directory's listing. The directories left are
// on the heap, a stack (so a tree of any depth takes no more of the
// thread's stack than one directory), and what a directory's listing
// needs is in an arena reset for the next: the memory doesn't grow with
// the entries walked.
static void lsp_walk(Lsp_Walk *walk, String folder, String start) {
    Arena scratch = arena_make();
    Array<Lsp_Walk_Left> left = {};
    array_add(&left, Lsp_Walk_Left{lsp_heap_string(start), lsp_walk_uncounted(walk, &scratch, start)});
    while (left.count && !walk->capped && !walk->directories_capped && !walk->stopped) {
        Lsp_Walk_Left popped = array_pop(&left);
        String directory = popped.path;
        arena_reset(&scratch);
        if (lsp_stop_asked(walk->stop)) {
            walk->stopped = true;
        } else if (walk->max_directories &&
                   (popped.uncounted ? walk->directories - walk->counted : walk->counted) >= walk->max_directories) {
            walk->directories_capped = true;
        } else {
            walk->directories++;
            if (!popped.uncounted) walk->counted++;
            Array<String> names = {};
            // One that's gone, or can't be read, has none.
            if (os_list_directory(&scratch, directory, &names)) {
                for (s64 k = 0; k < names.count && !walk->capped && !walk->stopped; k++) {
                    String path = path_join(&scratch, directory, names[k]);
                    // A link to a directory isn't followed, so links can't
                    // make the walk go round; a link to a .rig file is
                    // taken. A directory a glob matches holds nothing the
                    // scan takes, so it isn't entered.
                    File_Kind kind = os_file_kind(path);
                    if (kind == FILE_KIND_DIRECTORY) {
                        if (!lsp_skips_directory(&scratch, path, names[k], walk->skipped) &&
                            !lsp_excluded(walk->exclude, lsp_relative(path, folder))) {
                            bool uncounted = popped.uncounted || lsp_walk_uncounted(walk, &scratch, path);
                            array_add(&left, Lsp_Walk_Left{lsp_heap_string(path), uncounted});
                        }
                        continue;
                    }
                    if (!is_rig_file(names[k])) continue;
                    if (kind != FILE_KIND_FILE && !(kind == FILE_KIND_LINK && os_is_file(path))) continue;
                    if (lsp_excluded(walk->exclude, lsp_relative(path, folder))) continue;
                    if (walk->room <= 0) {
                        walk->capped = true;
                    } else if (lsp_stop_asked(walk->stop)) {
                        walk->stopped = true;
                    } else {
                        array_add(walk->files, lsp_scan_from_disk(path, walk->projects));
                        walk->room--;
                    }
                }
            }
            array_free(&names);
        }
        free((void *)directory.data);
    }
    for (s64 i = 0; i < left.count; i++) free((void *)left[i].path.data);
    array_free(&left);
    arena_free(&scratch);
}

// Walks each of `starts`, a directory in (or the whole of) the root of the
// same place in `folders`, into `out`, as scan_folders, walk_directories
// and walk_project do (a workspace folder for the first two, a project's
// directory for walk_project, Lsp_Walk), `uncounted` and
// `uncounted_folders` the walk's own.
static void lsp_walk_all(Array<String> folders, Array<String> starts, Array<String> exclude,
                         const Module_Places *places, String cache, s64 room, s64 max_directories,
                         Array<String> uncounted_folders, Array<String> uncounted, const s32 *stop,
                         Scan_Result *out) {
    *out = {};
    s64 start = lsp_milliseconds();
    out->projects = lsp_projects_make();
    Arena scratch = arena_make(1024);
    Lsp_Walk walk = {};
    walk.exclude = exclude;
    walk.skipped = lsp_skipped_places(&scratch, places, cache);
    walk.stop = stop;
    walk.room = room;
    walk.max_directories = max_directories;
    walk.uncounted_folders = uncounted_folders;
    walk.uncounted = uncounted;
    walk.projects = out->projects;
    walk.files = &out->files;
    for (s64 i = 0; i < starts.count && !walk.capped && !walk.directories_capped && !walk.stopped; i++) {
        lsp_walk(&walk, folders[i], starts[i]);
    }
    out->directories = walk.directories;
    out->capped = walk.capped;
    out->directories_capped = walk.directories_capped;
    out->stopped = walk.stopped;
    array_free(&walk.skipped);
    arena_free(&scratch);
    out->milliseconds = lsp_milliseconds() - start;
}

void scan_folders(Array<String> folders, Array<String> exclude, const Module_Places *places, String cache,
                  s64 max_files, const s32 *stop, Scan_Result *out) {
    lsp_walk_all(folders, folders, exclude, places, cache, max_files, 0, {}, {}, stop, out);
}

void walk_directories(Array<String> directories, Array<String> folders, Array<String> exclude,
                      const Module_Places *places, String cache, s64 room, s64 max_directories, const s32 *stop,
                      Scan_Result *out) {
    lsp_walk_all(folders, directories, exclude, places, cache, room, max_directories, {}, {}, stop, out);
}

void walk_project(Array<String> directories, Array<String> folders, Array<String> exclude,
                  const Module_Places *places, String cache, s64 room, s64 max_directories, Scan_Result *out) {
    lsp_walk_all(directories, directories, {}, places, cache, room, max_directories, folders, exclude, nullptr, out);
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
    w->max_files = SCAN_MAX_FILES;
}

// Frees one file, scanned on the heap.
static void lsp_file_free(Scanned_File *f) {
    scanned_file_free(f);
    free(f);
}

// Frees every file and empties the table, and the counts.
static void lsp_files_free(Lsp_Workspace *w) {
    for (s64 i = 0; i < w->files.capacity; i++) {
        if (w->files.slots[i].used && w->files.slots[i].value) lsp_file_free(w->files.slots[i].value);
    }
    table_free(&w->files);
    table_free(&w->below);
    w->held = 0;
    arena_free(&w->keys);
}

// Counts the file whose key is `key` in (`delta` 1) or out (-1): in the
// workspace's, and in each directory's above it, up to the root.
static void lsp_count_file(Lsp_Workspace *w, String key, s64 delta) {
    w->held += delta;
    for (String directory = path_directory(key, HOST_IS_WINDOWS); directory.count;) {
        s64 *n = table_get(&w->below, directory);
        if (n) {
            *n += delta;
        } else {
            table_put(&w->below, string_copy(&w->keys, directory), delta);
        }
        String up = path_directory(directory, HOST_IS_WINDOWS);
        if (string_eq(up, directory)) break;
        directory = up;
    }
}

// Takes the file of `slot`, one of the table's, away: freed, and counted
// out.
static void lsp_take_away(Lsp_Workspace *w, Table_Slot<Scanned_File *> *slot) {
    lsp_file_free(slot->value);
    slot->value = nullptr;
    lsp_count_file(w, slot->key, -1);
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
    if (known && *known) {
        lsp_file_free(*known);
        *known = f;
        return;
    }
    if (known) {
        *known = f;
    } else {
        table_put(&w->files, string_copy(&w->keys, f->key), f);
    }
    lsp_count_file(w, f->key, 1);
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

// Whether the scan would take the file at `path`, or with `directory` walk
// the directory at `path`, below a folder (lsp_programs.h): the folder
// holding it in *folder when it would.
static bool lsp_takes(Lsp_Workspace *w, String path, bool directory, String *folder) {
    if (!directory && !is_rig_file(path)) return false;
    Arena scratch = arena_make();
    Array<String> skipped = lsp_skipped_places(&scratch, &w->places, w->cache);
    String folded = os_fold_case(&scratch, path);
    bool takes = false;
    for (s64 i = 0; i < w->folders.count && !takes; i++) {
        *folder = w->folders[i];
        String folded_folder = os_fold_case(&scratch, *folder);
        if (!lsp_path_within(folded, folded_folder)) continue;
        // The folder itself, made again: the scan walks it whole.
        if (folded.count == folded_folder.count) {
            takes = directory;
            continue;
        }
        // The relative path's names, each of a directory but a file's own:
        // one the walk enters, no link (to a directory, which it never
        // follows), none it leaves out and none a glob matches. One that's
        // gone is no link: a file deleted with its directory is taken away.
        String relative = lsp_relative(path, *folder);
        takes = true;
        for (s64 at = 0; takes;) {
            s64 end = at;
            while (end < relative.count && !lsp_is_separator(relative.data[end], HOST_IS_WINDOWS)) end++;
            takes = !lsp_excluded(w->exclude, string_slice(relative, 0, end));
            if (end == relative.count && !directory) break;
            String place = string_slice(path, 0, path.count - relative.count + end);
            takes = takes && os_file_kind(place) != FILE_KIND_LINK &&
                    !lsp_skips_directory(&scratch, place, string_slice(relative, at, end - at), skipped);
            if (end == relative.count) break;
            at = end + 1;
        }
    }
    array_free(&skipped);
    arena_free(&scratch);
    return takes;
}

bool workspace_takes(Lsp_Workspace *w, String path) {
    String folder = {};
    return lsp_takes(w, path, false, &folder);
}

bool workspace_walks(Lsp_Workspace *w, String directory, String *folder) {
    return os_file_kind(directory) == FILE_KIND_DIRECTORY && lsp_takes(w, directory, true, folder);
}

bool workspace_leaves_out(Lsp_Workspace *w, String directory) {
    Arena scratch = arena_make(1024);
    String folded = os_fold_case(&scratch, directory);
    bool within = false;
    for (s64 i = 0; i < w->folders.count && !within; i++) {
        within = lsp_path_within(folded, os_fold_case(&scratch, w->folders[i]));
    }
    arena_free(&scratch);
    String folder = {};
    return within && !lsp_takes(w, directory, true, &folder);
}

s64 workspace_held_below(Lsp_Workspace *w, String directory) {
    Arena scratch = arena_make(1024);
    s64 *n = table_get(&w->below, os_fold_case(&scratch, directory));
    s64 held = n ? *n : 0;
    arena_free(&scratch);
    return held;
}

s64 workspace_walk_room(Lsp_Workspace *w, Array<String> directories) {
    s64 room = w->max_files - w->held;
    for (s64 i = 0; i < directories.count; i++) room += workspace_held_below(w, directories[i]);
    return room;
}

void workspace_take_walk(Lsp_Workspace *w, Array<String> directories, Scan_Result *r) {
    // A rig.lock may have come with them: the projects found from each
    // directory or below it are looked for again. One look at each project,
    // up its directories, whatever the count of directories walked.
    Arena scratch = arena_make(1024);
    Table<bool> walked = {};
    for (s64 i = 0; i < directories.count; i++) table_put(&walked, os_fold_case(&scratch, directories[i]), true);
    Lsp_Projects *p = w->projects;
    for (s64 i = 0; i < p->by_directory.capacity; i++) {
        Table_Slot<Lsp_Project *> *slot = &p->by_directory.slots[i];
        if (!slot->used || !slot->value) continue;
        for (String directory = slot->key; directory.count;) {
            if (table_get(&walked, directory)) {
                slot->value = nullptr;
                break;
            }
            String up = path_directory(directory, HOST_IS_WINDOWS);
            if (string_eq(up, directory)) break;
            directory = up;
        }
    }
    table_free(&walked);
    arena_free(&scratch);
    for (s64 i = 0; i < r->files.count; i++) lsp_put_file(w, r->files[i]);
    array_free(&r->files);
    lsp_projects_free(r->projects);
    *r = {};
}

bool workspace_forget_below(Lsp_Workspace *w, String directory) {
    if (workspace_held_below(w, directory) <= 0) return false;
    Arena scratch = arena_make(1024);
    String folded = os_fold_case(&scratch, directory);
    lsp_projects_forget(w->projects, directory);
    for (s64 i = 0; i < w->files.capacity; i++) {
        Table_Slot<Scanned_File *> *slot = &w->files.slots[i];
        if (slot->used && slot->value && lsp_path_within(slot->key, folded)) lsp_take_away(w, slot);
    }
    arena_free(&scratch);
    return true;
}

void workspace_rescan_file(Lsp_Workspace *w, String path, String text, bool exists) {
    Arena scratch = arena_make();
    if (workspace_takes(w, path)) {
        String key = os_fold_case(&scratch, path);
        Table_Slot<Scanned_File *> *known =
            w->files.capacity ? table_find_slot(&w->files, key, hash_string(key)) : nullptr;
        bool held = known && known->used && known->value;
        if (exists) {
            // By the name the scan found it by, when it holds it: an open
            // document's URI may spell it in another case, on Windows.
            if (held) path = string_copy(&scratch, known->value->path);
            Scanned_File *f = (Scanned_File *)heap_realloc(nullptr, sizeof(Scanned_File));
            scan_text(f, path, text, w->projects);
            lsp_put_file(w, f);
        } else if (held) {
            lsp_take_away(w, known);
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
        if (!os_file_exists(slot->value->path)) {
            lsp_take_away(w, slot);
            continue;
        }
        Scanned_File *old = slot->value;
        slot->value = lsp_scan_from_disk(old->path, w->projects);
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

// What an import finds, as module_find finds it: the scanned file it
// reaches, -1 for none (a library's file in the cache, rig's own, one the
// scan leaves out, or nothing there), and the side that file's own imports
// are looked for from (module_find's *library: IMPORTER_PROGRAM, or the
// index of the lock line whose copy it is).
struct Lsp_Found {
    s64 file;
    s64 side;
};

// Where a program's imports are looked for: the project of its main file,
// whose directory is the main file's Scanned_File.project; and what each
// import has found there, by the side it's looked for from (found[0] the
// program's, found[1 + K] lock line K's) and its name, a view of a scanned
// file's.
struct Lsp_Context {
    Project project;
    Array<Table<s64>> found;  // a name: its place in Lsp_Programs_Work.found
};

// What workspace_programs works with: the files in order, their #loads,
// the places their imports are looked for from, and the programs as
// they're listed.
struct Lsp_Programs_Work {
    Arena *scratch;
    const Module_Places *places;
    Array<Lsp_Ordered_File> files;
    Table<s64> index;            // a file's key: its place in `files`
    Array<s64> load_start;       // file i's #loads: loads[load_start[i]] to loads[load_start[i + 1]]
    Array<s64> loads;            // the files it loads, itself never among them
    Array<String> module_name;   // file i's directory's name, when it's a module.rig an #import could name; else empty
    Array<Lsp_Context> contexts;
    Table<s64> context_of;       // a context's folded directory: its place in `contexts`
    Array<s64> own_context;      // file i's as a main file
    Array<Lsp_Found> found;      // the contexts' imports' finds
    Array<s64> visited;          // the closure that last visited each file
    s64 closures;
    Array<s64> closure;          // the last closure's files, in the order reached
    Array<s64> closure_side;     // the side each of them is on
    Arena *arena;                // the new programs'
    Array<Lsp_Program> programs;
    Table<s64> listed;           // a main file's key: its program's place in `programs`
};

// What the import of `name` finds in context `c`, from a file on side
// `side`: module_find's answer, as the compiler finds it, from the disk
// (the project's own module.rig when it's there, scanned or not; a
// directory named NAME byte for byte; a lock line's copy, whose imports
// are the library's; Preload, never the project's), made one of the
// scanned files, or none. Each is looked for once.
static Lsp_Found lsp_import_reaches(Lsp_Programs_Work *work, s64 c, s64 side, String name) {
    Lsp_Context *context = &work->contexts[c];
    Arena *scratch = work->scratch;
    Table<s64> *by_name = &context->found[side + 1];
    s64 *known = table_get(by_name, name);
    if (known) return work->found[*known];
    Array<String> looked = {};
    String why = {};
    s64 library = IMPORTER_PROGRAM;
    String module = module_find(scratch, &context->project, work->places, name, side, &looked, &why, &library);
    array_free(&looked);
    Lsp_Found found = {-1, library};
    if (module.count) {
        s64 *j = table_get(&work->index, os_fold_case(scratch, module));
        if (j) found.file = *j;
    }
    table_put(by_name, name, work->found.count);
    array_add(&work->found, found);
    return found;
}

// The side file `j` is on when a file on side `side` loads it, in context
// `c`, as the compiler has it (load.cpp's module_loaded): the project's own
// module.rig is the program's; a module.rig that an #import of its
// directory's name finds from there is that module's, on the side the
// import finds it on; any other file is its loader's.
static s64 lsp_load_side(Lsp_Programs_Work *work, s64 c, s64 side, s64 j) {
    if (work->files[j].file->project_module && work->own_context[j] == c) return IMPORTER_PROGRAM;
    if (!work->module_name[j].count) return side;
    Lsp_Found found = lsp_import_reaches(work, c, side, work->module_name[j]);
    return found.file == j ? found.side : side;
}

// The files file `i` reaches at any depth, itself first, into
// work->closure, each with its side, as a program whose main file it is
// reaches them: its imports, and those of every file it reaches, looked
// for in context `c`, on the side of the file they're in.
static void lsp_closure(Lsp_Programs_Work *work, s64 i, s64 c) {
    // With no lock line, every module is found on the program's side.
    bool sides = work->contexts[c].project.dependencies.count > 0;
    work->closures++;
    work->closure.count = 0;
    work->closure_side.count = 0;
    array_add(&work->closure, i);
    array_add(&work->closure_side, (s64)IMPORTER_PROGRAM);
    work->visited[i] = work->closures;
    for (s64 next = 0; next < work->closure.count; next++) {
        s64 at = work->closure[next];
        s64 side = work->closure_side[next];
        for (s64 e = work->load_start[at]; e < work->load_start[at + 1]; e++) {
            s64 j = work->loads[e];
            if (work->visited[j] == work->closures) continue;
            work->visited[j] = work->closures;
            array_add(&work->closure, j);
            array_add(&work->closure_side, sides ? lsp_load_side(work, c, side, j) : side);
        }
        Scanned_File *f = work->files[at].file;
        for (s64 m = 0; m < f->imports.count; m++) {
            Lsp_Found found = lsp_import_reaches(work, c, side, f->imports[m]);
            if (found.file < 0 || work->visited[found.file] == work->closures) continue;
            work->visited[found.file] = work->closures;
            array_add(&work->closure, found.file);
            array_add(&work->closure_side, found.side);
        }
    }
}

// The strongly connected components of the graph whose edges from file i
// are edges[edge_start[i]] to edges[edge_start[i + 1]], among the files
// `open` marks (an edge to another goes nowhere): each one's component, in
// *component, and whether each component is a source, which no edge from
// another reaches, in *source. Tarjan's, with stacks of its own in place
// of recursion, so a chain of any length takes none of the thread's.
static void lsp_components(Array<s64> edge_start, Array<s64> edges, Array<bool> open, Array<s64> *component,
                           Array<bool> *source) {
    s64 n = open.count;
    Array<s64> number = {}, low = {}, stack = {}, frames = {}, frame_edge = {};
    Array<bool> on_stack = {};
    component->count = 0;
    source->count = 0;
    for (s64 i = 0; i < n; i++) {
        array_add(&number, (s64)-1);
        array_add(&low, (s64)0);
        array_add(&on_stack, false);
        array_add(component, (s64)-1);
    }
    s64 counter = 0, components = 0;
    for (s64 root = 0; root < n; root++) {
        if (!open[root] || number[root] >= 0) continue;
        number[root] = low[root] = counter++;
        array_add(&stack, root);
        on_stack[root] = true;
        array_add(&frames, root);
        array_add(&frame_edge, edge_start[root]);
        while (frames.count) {
            s64 u = frames[frames.count - 1];
            s64 e = frame_edge[frame_edge.count - 1];
            if (e < edge_start[u + 1]) {
                frame_edge[frame_edge.count - 1] = e + 1;
                s64 v = edges[e];
                if (!open[v]) continue;
                if (number[v] < 0) {
                    number[v] = low[v] = counter++;
                    array_add(&stack, v);
                    on_stack[v] = true;
                    array_add(&frames, v);
                    array_add(&frame_edge, edge_start[v]);
                } else if (on_stack[v] && number[v] < low[u]) {
                    low[u] = number[v];
                }
                continue;
            }
            frames.count--;
            frame_edge.count--;
            if (low[u] == number[u]) {
                for (;;) {
                    s64 v = array_pop(&stack);
                    on_stack[v] = false;
                    (*component)[v] = components;
                    if (v == u) break;
                }
                components++;
            }
            if (frames.count) {
                s64 parent = frames[frames.count - 1];
                if (low[u] < low[parent]) low[parent] = low[u];
            }
        }
    }
    for (s64 k = 0; k < components; k++) array_add(source, true);
    for (s64 u = 0; u < n; u++) {
        if (!open[u]) continue;
        for (s64 e = edge_start[u]; e < edge_start[u + 1]; e++) {
            s64 v = edges[e];
            if (open[v] && (*component)[v] != (*component)[u]) (*source)[(*component)[v]] = false;
        }
    }
    array_free(&number);
    array_free(&low);
    array_free(&stack);
    array_free(&frames);
    array_free(&frame_edge);
    array_free(&on_stack);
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
// setting's) says otherwise. `alone`: an open document's, checked alone
// (Lsp_Program.alone).
static void lsp_list_program(Lsp_Programs_Work *work, String main, String key, Program_Mode mode, bool scanned,
                             bool program, bool alone) {
    s64 *known = table_get(&work->listed, key);
    if (known) {
        if (program) work->programs[*known].mode = PROGRAM_MODE_PROGRAM;
        return;
    }
    Lsp_Program p = {};
    p.main = string_copy(work->arena, main);
    p.key = string_copy(work->arena, key);
    p.mode = mode;
    p.alone = alone;
    if (scanned) {
        for (s64 i = 0; i < work->closure.count; i++) {
            array_add(&p.files, string_copy(work->arena, work->files[work->closure[i]].file->key));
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
    lsp_closure(work, i, work->own_context[i]);
    Program_Mode m = mode >= 0 ? (Program_Mode)mode : lsp_mode_of(work, i);
    const Scanned_File *f = work->files[i].file;
    lsp_list_program(work, f->path, f->key, m, true, program, false);
}

// Whether two lists of programs are the same: each program, its id, main
// file, mode, files and whether it's checked alone, in the same order.
static bool lsp_same_programs(Array<Lsp_Program> x, Array<Lsp_Program> y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        if (x[i].id != y[i].id || x[i].mode != y[i].mode || !string_eq(x[i].main, y[i].main) ||
            x[i].alone != y[i].alone || x[i].files.count != y[i].files.count) {
            return false;
        }
        for (s64 k = 0; k < x[i].files.count; k++) {
            if (!string_eq(x[i].files[k], y[i].files[k])) return false;
        }
    }
    return true;
}

// Marks covered every file but `i` of the program whose main file is file
// `i`.
static void lsp_cover(Lsp_Programs_Work *work, s64 i, Array<bool> *covered) {
    lsp_closure(work, i, work->own_context[i]);
    for (s64 k = 1; k < work->closure.count; k++) (*covered)[work->closure[k]] = true;
}

bool workspace_programs(Lsp_Workspace *w, Array<String> open_paths, Array<s64> *added, Array<s64> *removed) {
    Arena scratch = arena_make();
    Arena arena = {};
    Lsp_Programs_Work work = {};
    work.arena = &arena;
    work.scratch = &scratch;
    work.places = &w->places;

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

    // Each file's #loads, the name an #import of it would take, and the
    // place it looks for imports from as a main file: one context for each
    // such place, with its project, as the compiler reads it.
    for (s64 i = 0; i < n; i++) {
        Scanned_File *f = work.files[i].file;
        array_add(&work.load_start, work.loads.count);
        for (s64 k = 0; k < f->loads.count; k++) {
            s64 *j = table_get(&work.index, os_fold_case(&scratch, f->loads[k]));
            if (j && *j != i) array_add(&work.loads, *j);
        }
        String directory_name = path_last_name(path_directory(f->path, HOST_IS_WINDOWS), HOST_IS_WINDOWS);
        bool module_file = lsp_same_name(&scratch, path_last_name(f->path, HOST_IS_WINDOWS), str("module.rig")) &&
                           is_module_name(directory_name);
        array_add(&work.module_name, module_file ? directory_name : String{});
        String directory = os_fold_case(&scratch, f->project);
        s64 *c = table_get(&work.context_of, directory);
        if (!c) {
            // Its project, but in the directory its imports are looked for
            // from: a lock-less module.rig's is the directory around
            // modules/, which has no lock either (lsp_programs.h).
            Lsp_Context context = {};
            context.project = lsp_project_of(w->projects, &scratch, f->path)->project;
            context.project.directory = f->project;
            context.project.cache = w->cache;
            context.project.cache_failure = {};
            context.project.library_locks = nullptr;
            for (s64 k = 0; k <= context.project.dependencies.count; k++) array_add(&context.found, Table<s64>{});
            array_add(&work.contexts, context);
            table_put(&work.context_of, directory, work.contexts.count - 1);
            c = table_get(&work.context_of, directory);
        }
        array_add(&work.own_context, *c);
        array_add(&work.visited, (s64)0);
    }
    array_add(&work.load_start, work.loads.count);

    // The graph of the files: each one's #loads, and the files its imports
    // find as a main file's, from its own project.
    Array<s64> edge_start = {}, edges = {};
    for (s64 i = 0; i < n; i++) {
        array_add(&edge_start, edges.count);
        for (s64 e = work.load_start[i]; e < work.load_start[i + 1]; e++) array_add(&edges, work.loads[e]);
        Scanned_File *f = work.files[i].file;
        for (s64 m = 0; m < f->imports.count; m++) {
            Lsp_Found found = lsp_import_reaches(&work, work.own_context[i], IMPORTER_PROGRAM, f->imports[m]);
            if (found.file >= 0 && found.file != i) array_add(&edges, found.file);
        }
    }
    array_add(&edge_start, edges.count);

    // The main files (lsp_programs.h). A file another reaches is no main
    // file, but which files a file reaches depends on the program it's in:
    // its imports are looked for from the program's main file's project,
    // on its own side. So the main files are found from the outside in.
    // The project modules and the main setting's files are programs
    // whatever reaches them: what they reach is covered first. Then, while
    // files are neither covered nor main files (open), those no other open
    // file reaches, by the graph, which looks for each file's imports as
    // its own, are main files, all of a cycle that no other reaches (the
    // graph's source components): but for one that another of them
    // reaches, as a program does, from another component (its imports
    // looked for from the other's project, which only the program finds);
    // and what each reaches is covered. Each round makes one main file at
    // least, so it ends.
    Array<bool> covered = {}, root = {}, open = {}, source = {};
    Array<s64> component = {}, reached_by = {}, candidates = {};
    for (s64 i = 0; i < n; i++) {
        array_add(&covered, false);
        array_add(&root, false);
        array_add(&open, false);
        array_add(&reached_by, (s64)-1);
    }
    for (s64 i = 0; i < n; i++) {
        if (work.files[i].file->project_module) lsp_cover(&work, i, &covered);
    }
    for (s64 m = 0; m < w->mains.count; m++) {
        s64 *i = table_get(&work.index, os_fold_case(&scratch, w->mains[m]));
        if (i) lsp_cover(&work, *i, &covered);
    }
    for (;;) {
        bool any = false;
        for (s64 i = 0; i < n; i++) {
            open[i] = !covered[i] && !root[i];
            any = any || open[i];
        }
        if (!any) break;
        lsp_components(edge_start, edges, open, &component, &source);
        candidates.count = 0;
        for (s64 i = 0; i < n; i++) {
            reached_by[i] = -1;
            if (open[i] && source[component[i]]) array_add(&candidates, i);
        }
        // reached_by: the one component whose candidates' programs reach
        // the file, or -2 for more than one.
        for (s64 k = 0; k < candidates.count; k++) {
            s64 t = candidates[k];
            lsp_closure(&work, t, work.own_context[t]);
            for (s64 r = 1; r < work.closure.count; r++) {
                s64 j = work.closure[r];
                if (reached_by[j] == -1) {
                    reached_by[j] = component[t];
                } else if (reached_by[j] != component[t]) {
                    reached_by[j] = -2;
                }
            }
        }
        bool kept = false;
        for (s64 k = 0; k < candidates.count && !kept; k++) {
            s64 by = reached_by[candidates[k]];
            kept = by == -1 || by == component[candidates[k]];
        }
        for (s64 k = 0; k < candidates.count; k++) {
            s64 s = candidates[k];
            s64 by = reached_by[s];
            if (kept && by != -1 && by != component[s]) continue;
            root[s] = true;
            lsp_cover(&work, s, &covered);
        }
    }

    // The list: the main files, by path; the project modules; the main
    // setting's; the open .rig documents the scan doesn't hold, but for a
    // library's (a client may sync a rig.lock or any other file too).
    for (s64 i = 0; i < n; i++) {
        if (root[i]) lsp_list_file(&work, i, -1, false);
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
            lsp_list_program(&work, w->mains[m], key, PROGRAM_MODE_PROGRAM, false, true, false);
        }
    }
    for (s64 d = 0; d < open_paths.count; d++) {
        String key = os_fold_case(&scratch, open_paths[d]);
        if (!is_rig_file(open_paths[d]) || table_get(&work.index, key) || workspace_is_library(w, open_paths[d])) {
            continue;
        }
        lsp_list_program(&work, open_paths[d], key, PROGRAM_MODE_PROGRAM, false, false, true);
    }

    // The ids: a program keeps its own while its main file's key, its mode
    // and whether it's checked alone stay; any other gets a new one. One
    // that comes to be checked alone, or stops, shows other files'
    // diagnostics than before: it goes, its answer with it, and comes.
    Table<s64> old = {};
    Array<bool> kept_id = {};
    for (s64 i = 0; i < w->programs.count; i++) {
        table_put(&old, w->programs[i].key, i);
        array_add(&kept_id, false);
    }
    for (s64 i = 0; i < work.programs.count; i++) {
        Lsp_Program *p = &work.programs[i];
        s64 *was = table_get(&old, p->key);
        if (was && w->programs[*was].mode == p->mode && w->programs[*was].alone == p->alone) {
            p->id = w->programs[*was].id;
            kept_id[*was] = true;
        } else {
            p->id = w->next_id++;
            array_add(added, p->id);
        }
    }
    for (s64 i = 0; i < w->programs.count; i++) {
        if (!kept_id[i]) array_add(removed, w->programs[i].id);
    }
    bool changed = !lsp_same_programs(w->programs, work.programs);
    lsp_programs_free(&w->programs, &w->programs_arena);
    w->programs = work.programs;
    w->programs_arena = arena;

    table_free(&old);
    array_free(&kept_id);
    array_free(&covered);
    array_free(&root);
    array_free(&open);
    array_free(&source);
    array_free(&component);
    array_free(&reached_by);
    array_free(&candidates);
    array_free(&edge_start);
    array_free(&edges);
    array_free(&folders);
    array_free(&work.files);
    table_free(&work.index);
    array_free(&work.load_start);
    array_free(&work.loads);
    array_free(&work.module_name);
    for (s64 c = 0; c < work.contexts.count; c++) {
        for (s64 k = 0; k < work.contexts[c].found.count; k++) table_free(&work.contexts[c].found[k]);
        array_free(&work.contexts[c].found);
    }
    array_free(&work.contexts);
    table_free(&work.context_of);
    array_free(&work.own_context);
    array_free(&work.found);
    array_free(&work.visited);
    array_free(&work.closure);
    array_free(&work.closure_side);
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
