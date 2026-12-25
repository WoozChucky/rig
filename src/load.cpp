// load.cpp: reading a program's files (see load.h for the rules).

#include "load.h"

#include "cache.h"
#include "checker.h"
#include "os.h"

// How the loader knows a file (load.h). By its id (os_file_id) when it has
// one, `bytes` the id's 24 bytes. One with none is known by its path made
// absolute (path_absolute), its case folded as the system folds names'
// (os_fold_case: on Windows, where a name's case doesn't matter, Ä.rig is
// ä.rig): that's a file that isn't there, as the main file under rig check
// --stdin needn't be, or one on a file system with no ids to give (os.h).
// Its path is the best there is: ./x.rig and sub/../x.rig are x.rig,
// though a link to it isn't. An id and a path are never one key, even
// with the same bytes.
struct File_Key {
    bool by_id;
    String bytes;
};

// The key of the file at `path`, from `directory`, the directory rig runs
// in, made in `a`.
static File_Key file_key(Arena *a, String directory, String path) {
    u64 id[3];
    if (os_file_id(path, id)) return {true, string_copy(a, {(const u8 *)id, (s64)sizeof id})};
    return {false, os_fold_case(a, path_absolute(a, directory, path, HOST_IS_WINDOWS))};
}

static bool same_key(File_Key x, File_Key y) {
    return x.by_id == y.by_id && string_eq(x.bytes, y.bytes);
}

bool load_same_file(String a, String b) {
    Arena scratch = arena_make(1024);
    String directory = os_current_directory(&scratch);
    bool same = same_key(file_key(&scratch, directory, a), file_key(&scratch, directory, b));
    arena_free(&scratch);
    return same;
}

// The host's separator, which path_join puts between a directory and a
// name after it.
static const char MODULE_SEPARATOR = HOST_IS_WINDOWS ? '\\' : '/';

Module_Places module_places(Arena *a) {
    String rig_directory = os_executable_directory(a);
    Module_Places places = {};
    places.places[0] = path_absolute(a, rig_directory, str("modules"), HOST_IS_WINDOWS);
    places.places[1] = path_absolute(a, rig_directory, str("../modules"), HOST_IS_WINDOWS);
    return places;
}

// The module NAME's module.rig in `place`, a directory holding modules, or
// {}: place/NAME/module.rig when the place has an entry named exactly NAME
// and that file is there, in the arena.
static String module_in_place(Arena *a, String place, String name) {
    // The place's own entries, compared byte for byte: asking the system
    // whether place/NAME exists would find basic as Basic on Windows, whose
    // names are case-blind, and the program would then depend on the host.
    // A place that isn't there (or can't be listed) has none.
    Array<String> names = {};
    bool listed = os_list_directory(a, place, &names);
    bool found = false;
    for (s64 k = 0; listed && k < names.count && !found; k++) found = string_eq(names[k], name);
    array_free(&names);
    if (!found) return {};
    String module = path_join(a, path_join(a, place, name), str("module.rig"));
    return os_file_exists(module) ? module : String{};
}

String module_lookup(Arena *a, const Module_Places *places, String name) {
    for (s64 i = 0; i < 2; i++) {
        String module = module_in_place(a, places->places[i], name);
        if (module.count) return module;
    }
    return {};
}

// Whether `name` is a module's name: ASCII letters, digits and '_', a
// letter first. Such a name is a single directory's, never a path (no
// separator, no "..", nothing absolute), and holds no zero byte. program
// isn't one: it's what messages call the program's own scope (spec 9.1),
// so a module of that name would write its types as the program's.
static bool is_module_name(String name) {
    if (name.count == 0 || string_eq(name, str("program"))) return false;
    for (s64 i = 0; i < name.count; i++) {
        u8 c = name.data[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        bool digit = c >= '0' && c <= '9';
        if (!letter && (i == 0 || (!digit && c != '_'))) return false;
    }
    return true;
}

// The message for `name`, which isn't a module's name (is_module_name),
// shown as a string writes it, in the arena: program's says why it isn't.
static String not_a_module_name(Arena *a, String name) {
    if (string_eq(name, str("program"))) {
        return str("'program' isn't a module's name: it names the program's own scope");
    }
    return string_printf(a, "'" STR_FMT "' isn't a module's name", STR_ARG(load_shown_name(a, name)));
}

// The words of a lock's `line`, separated by spaces and tabs (and a \r,
// which a \r\n line break leaves at its end, and which separates words
// anywhere else too, as spec 10.9's blank says): the first `max` in
// words[], and how many there are, those past max counted too.
static s64 lock_words(String line, String *words, s64 max) {
    s64 n = 0;
    for (s64 i = 0; i < line.count;) {
        u8 c = line.data[i];
        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        s64 start = i;
        while (i < line.count && line.data[i] != ' ' && line.data[i] != '\t' && line.data[i] != '\r') i++;
        if (n < max) words[n] = string_slice(line, start, i - start);
        n++;
    }
    return n;
}

// Whether `checksum` is one a lock holds: "sha256-" and 64 lowercase hex
// digits, as the tree hash writes it (archive.h). Upper case is refused, so
// a tree has one spelling, which is its directory's name in the cache byte
// for byte, on Windows too, where the file system would take either.
static bool is_lock_checksum(String checksum) {
    if (checksum.count != 7 + 64 || memcmp(checksum.data, "sha256-", 7) != 0) return false;
    for (s64 i = 7; i < checksum.count; i++) {
        u8 c = checksum.data[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool lock_tag_is_valid(String tag) {
    if (tag.count == 0 || string_eq(tag, str("@"))) return false;
    if (tag.data[0] == '/' || tag.data[tag.count - 1] == '/' || tag.data[tag.count - 1] == '.') return false;
    for (s64 i = 0; i < tag.count; i++) {
        u8 c = tag.data[i];
        // Control characters (a zero byte among them, so strchr below never
        // matches the string's end), space, and git's special characters.
        if (c < 0x20 || c == 0x7f || c == ' ' || strchr("~^:?*[\\", c)) return false;
        u8 next = i + 1 < tag.count ? tag.data[i + 1] : 0;
        if ((c == '.' && next == '.') || (c == '@' && next == '{') || (c == '/' && next == '/')) return false;
    }
    // Each segment between the '/'s: none starts with '.' (a hidden file's
    // name, and "." and ".." among them), and none ends in ".lock", which
    // git keeps for its own lock files.
    for (s64 start = 0; start < tag.count;) {
        s64 end = start;
        while (end < tag.count && tag.data[end] != '/') end++;
        String segment = string_slice(tag, start, end - start);
        if (segment.data[0] == '.') return false;
        if (segment.count >= 5 && memcmp(segment.data + segment.count - 5, ".lock", 5) == 0) return false;
        start = end + 1;
    }
    return true;
}

// What a malformed dependency line is told: its shape, and an example.
static const char *const LOCK_DEPENDENCY_SHAPE =
    "expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 "
    "sha256-\xE2\x80\xA6'";

// Whether `url` starts as a lock's URL must, with https:// or file://.
static bool lock_url_scheme(String url) {
    bool https = url.count >= 8 && memcmp(url.data, "https://", 8) == 0;
    bool file = url.count >= 7 && memcmp(url.data, "file://", 7) == 0;
    return https || file;
}

// The most words a lock line has that's kept (lock_words): a dependency's
// seven, with the gitea marker and via; one past is counted, and wrong.
static const s64 LOCK_MAX_WORDS = 7;

// Whether the line whose `*n` words are words[] (lock_words, up to
// LOCK_MAX_WORDS kept) has the gitea marker after its URL (spec 10.9): five
// words or more, its third gitea and its fifth a checksum. When it has, the
// marker is taken out of words[] and *n, so the line reads as one without
// it, NAME URL TAG CHECKSUM and maybe via. A line whose third word is gitea
// but whose fifth isn't a checksum has a tag named gitea, and is left as it
// is: with four words, or six with via, it's a dependency's.
static bool lock_gitea_marker(String *words, s64 *n) {
    if (*n < 5 || !string_eq(words[2], str("gitea")) || !is_lock_checksum(words[4])) return false;
    for (s64 i = 2; i + 1 < LOCK_MAX_WORDS; i++) words[i] = words[i + 1];
    words[LOCK_MAX_WORDS - 1] = {};
    (*n)--;
    return true;
}

// Reads the dependency line whose `n` words are words[] (up to
// LOCK_MAX_WORDS of them kept, lock_words, the gitea marker taken out,
// `gitea` saying whether there was one) into *dependency, its strings
// copied into the arena, after the lines `earlier` read, of a lock whose
// own module `project` names. False with *message, the line's mistake
// without the lock's path and line (project_read_lock adds them), in the
// arena.
static bool read_dependency(Arena *a, const Project *project, Array<Lock_Dependency> earlier, const String *words,
                            s64 n, bool gitea, s64 line, Lock_Dependency *dependency, String *message) {
    // NAME URL TAG CHECKSUM, then `via LIST` or nothing.
    if (n != 4 && !(n == 6 && string_eq(words[4], str("via")))) {
        *message = str(LOCK_DEPENDENCY_SHAPE);
        return false;
    }
    String name = words[0], url = words[1], tag = words[2], checksum = words[3];
    // The name is the one #import gives, so it's a module's. Preload is
    // never looked for in a project (module_find), and the project's own
    // module is found first, so a dependency of either name would be
    // reached by no #import. A dependency named Basic takes the place of
    // rig's, as a project's modules/Basic does, and is no mistake.
    if (!is_module_name(name)) {
        *message = not_a_module_name(a, name);
        return false;
    }
    if (string_eq(name, str("Preload"))) {
        *message = str("'Preload' is always rig's, so no dependency can be named so");
        return false;
    }
    if (string_eq(name, project->own_module)) {
        *message = string_printf(a, "'" STR_FMT "' is the project's own module, so no dependency can be named so",
                                 STR_ARG(name));
        return false;
    }
    // The URL's scheme alone: the rest is the fetching's to judge (rig
    // fetch, rig get), never a build's, which doesn't use it.
    if (!lock_url_scheme(url)) {
        *message = string_printf(a, "'" STR_FMT "' isn't a URL rig fetches from; it takes https:// and file:// URLs",
                                 STR_ARG(load_shown_name(a, url)));
        return false;
    }
    // The marker says which server's archive URL to ask for, which a
    // directory on the disk hasn't.
    if (gitea && memcmp(url.data, "file://", 7) == 0) {
        *message = str("'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one");
        return false;
    }
    // The URL and the tag are shown in messages, and the tag is a path
    // where a file:// URL's archive is: bytes that aren't UTF-8 would
    // garble the one and name no file every host can hold. Neither is
    // shown, as it can't be shown as it is.
    if (!utf8_valid(url)) {
        *message = str("the line's URL isn't UTF-8");
        return false;
    }
    if (!utf8_valid(tag)) {
        *message = str("the line's tag isn't UTF-8");
        return false;
    }
    if (!lock_tag_is_valid(tag)) {
        *message = string_printf(a, "'" STR_FMT "' isn't a tag's name", STR_ARG(load_shown_name(a, tag)));
        return false;
    }
    if (!is_lock_checksum(checksum)) {
        *message = string_printf(a,
                                 "'" STR_FMT "' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits",
                                 STR_ARG(load_shown_name(a, checksum)));
        return false;
    }
    // The via names, split at their commas: a view in the arena, never
    // grown, of room for as many as there are commas and one.
    Array<String> via = {};
    if (n == 6) {
        String list = words[5];
        s64 names = 1;
        for (s64 i = 0; i < list.count; i++) names += list.data[i] == ',';
        via = {arena_new_array<String>(a, names), 0, names};
        for (s64 start = 0; start <= list.count;) {
            s64 end = start;
            while (end < list.count && list.data[end] != ',') end++;
            String needed_by = string_slice(list, start, end - start);
            if (needed_by.count == 0) {
                *message = string_printf(a, "via's list '" STR_FMT "' has an empty name; its names are joined by ','",
                                         STR_ARG(load_shown_name(a, list)));
                return false;
            }
            if (!is_module_name(needed_by)) {
                *message = not_a_module_name(a, needed_by);
                return false;
            }
            via.data[via.count++] = string_copy(a, needed_by);
            start = end + 1;
        }
    }
    // A name twice, as a merge of two branches that each added it leaves:
    // which line is meant is the user's to say. And a library under two
    // names, its URL and tag or its files another line's (spec 10.9): a
    // library has one name in a project, as two would compile it twice,
    // with two copies of its types that don't match. rig get never writes
    // either.
    for (s64 i = 0; i < earlier.count; i++) {
        const Lock_Dependency *other = &earlier.data[i];
        if (string_eq(other->name, name)) {
            *message = string_printf(a, "'" STR_FMT "' is in rig.lock twice; it's first at line %lld", STR_ARG(name),
                                     (long long)other->line);
            return false;
        }
        // Two names of other case alone: on Windows, whose names' case
        // doesn't count, rig vendor's copies of both would be one
        // directory, modules/lib. Refused on every host, so a lock that
        // reads on one reads on all, as names Windows can't hold are
        // refused everywhere in an archive (archive.h).
        if (lock_names_differ_in_case_alone(other->name, name)) {
            *message = string_printf(a,
                                     "'" STR_FMT "' differs from '" STR_FMT "', at line %lld, only in case; names in "
                                     "a lock must differ in more, as Windows holds modules/" STR_FMT " and modules/"
                                     STR_FMT " as one",
                                     STR_ARG(name), STR_ARG(other->name), (long long)other->line, STR_ARG(name),
                                     STR_ARG(other->name));
            return false;
        }
        if (string_eq(other->url, url) && string_eq(other->tag, tag)) {
            *message = string_printf(a,
                                     "'" STR_FMT "' is " STR_FMT " at " STR_FMT ", which is '" STR_FMT
                                     "' at line %lld; a library has one name in a project",
                                     STR_ARG(name), STR_ARG(load_shown_name(a, url)), STR_ARG(tag),
                                     STR_ARG(other->name), (long long)other->line);
            return false;
        }
        if (string_eq(other->checksum, checksum)) {
            *message = string_printf(a,
                                     "'" STR_FMT "' has the files of '" STR_FMT
                                     "', at line %lld, its checksum the same; a library has one name in a project",
                                     STR_ARG(name), STR_ARG(other->name), (long long)other->line);
            return false;
        }
    }
    dependency->name = string_copy(a, name);
    dependency->url = string_copy(a, url);
    dependency->tag = string_copy(a, tag);
    dependency->checksum = string_copy(a, checksum);
    dependency->via = via;
    dependency->line = line;
    dependency->gitea = gitea;
    return true;
}

bool project_read_lock(Arena *a, String lock_path, String text, Project *project, String *why) {
    project->own_module = {};
    project->dependencies = {};
    // A UTF-8 byte order mark first, which some Windows editors write, is
    // skipped, as the lexer skips one before a source file's text.
    if (text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0) text = string_slice(text, 3, text.count - 3);
    bool format_read = false;
    bool after_format = false;  // whether the line read is the first after the format's
    // The dependencies, on the heap while they're read, then copied into
    // the arena (Project.dependencies).
    Array<Lock_Dependency> dependencies = {};
    String message = {};  // the mistake of line `number`, when there's one
    s64 number = 0;
    for (s64 start = 0; start < text.count && !message.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, start, end - start);
        start = end + 1;
        number++;
        // Seven words at most are a line's; an eighth is counted, and wrong.
        String words[LOCK_MAX_WORDS] = {};
        s64 n = lock_words(line, words, LOCK_MAX_WORDS);
        if (n == 0 || words[0].data[0] == '#') continue;  // blank, or a comment
        if (!format_read) {
            // `rig.lock 1`, and nothing else: another number is another
            // format, one a later rig may read; anything else isn't a lock.
            bool lock_word = string_eq(words[0], str("rig.lock"));
            if (lock_word && n == 2 && !string_eq(words[1], str("1"))) {
                message = string_printf(a, "rig.lock format " STR_FMT " isn't one this rig reads; it reads 1",
                                        STR_ARG(load_shown_name(a, words[1])));
            } else if (!lock_word || n != 2) {
                message = str("expected 'rig.lock 1', the lock file's format");
            }
            format_read = true;
            after_format = true;
            continue;
        }
        bool first = after_format;
        after_format = false;
        // The line right after the format: the project's own module, when
        // it's a module line, which can be nowhere else, so that it's read
        // before the dependencies, whose names may not be its. A line of a
        // dependency's shape, four words or six with via, whose second word
        // starts as a URL must, is a dependency's though its first word is
        // module: a library may be named so. Another, `module shapes # mine`
        // say, with a comment a lock has no place for, is a module line,
        // whose mistake is said as a module line's. A dependency's gitea
        // marker is taken out first, so its line has that shape too.
        bool gitea = lock_gitea_marker(words, &n);
        bool dependency_shape = (n == 4 || (n == 6 && string_eq(words[4], str("via")))) && lock_url_scheme(words[1]);
        if (string_eq(words[0], str("module")) && !dependency_shape) {
            if (!first) {
                message = str("a module line comes right after 'rig.lock 1'");
            } else if (n != 2) {
                message = str("expected 'module NAME'");
            } else if (!is_module_name(words[1])) {
                message = not_a_module_name(a, words[1]);
            } else if (string_eq(words[1], str("Preload"))) {
                // Preload is always rig's: every program imports rig's, and
                // an #import "Preload" never looks in a project
                // (module_find), so a project's own module named so would
                // be no module, and a #load of its module.rig no #import
                // (spec 2.13, 2.14). rig's other modules, Basic, Compiler
                // and raylib, aren't refused: a project's own takes the
                // place of rig's, as one in PROJECT/modules does.
                message = str("'Preload' isn't a name for the project's own module: Preload is always rig's");
            } else {
                project->own_module = string_copy(a, words[1]);
            }
            continue;
        }
        // Every other line is a dependency's, in any order: rig get writes
        // them sorted, but a hand edit or a merge needn't leave them so,
        // and the build doesn't care.
        Lock_Dependency dependency = {};
        if (read_dependency(a, project, dependencies, words, n, gitea, number, &dependency, &message)) {
            array_add(&dependencies, dependency);
        }
    }
    if (!format_read) {
        number = 1;
        message = str("expected 'rig.lock 1', the lock file's format");
    }
    if (message.count) {
        *why = string_printf(a, STR_FMT ":%lld: " STR_FMT, STR_ARG(lock_path), (long long)number, STR_ARG(message));
        project->own_module = {};
    } else if (dependencies.count) {
        // A view in the arena, never grown or freed (load.h).
        Lock_Dependency *copied = arena_new_array<Lock_Dependency>(a, dependencies.count);
        memcpy(copied, dependencies.data, (size_t)dependencies.count * sizeof(Lock_Dependency));
        project->dependencies = {copied, dependencies.count, dependencies.count};
    }
    array_free(&dependencies);
    return !message.count;
}

bool project_find(Arena *a, String path, Project *project, String *why) {
    Arena scratch = arena_make(1024);
    String here = os_current_directory(&scratch);
    String main_file = path_absolute(&scratch, here, path, HOST_IS_WINDOWS);
    String start = path_absolute(&scratch, here, path_join(&scratch, main_file, str("..")), HOST_IS_WINDOWS);
    bool ok = project_find_in(a, start, project, why);
    arena_free(&scratch);
    return ok;
}

bool project_find_in(Arena *a, String directory, Project *project, String *why) {
    *project = {};
    Arena scratch = arena_make(1024);
    String here = os_current_directory(&scratch);
    String start = path_absolute(&scratch, here, directory, HOST_IS_WINDOWS);
    project->directory = string_copy(a, start);
    bool ok = true;
    for (String at = start;;) {
        String lock = path_join(&scratch, at, str("rig.lock"));
        if (os_is_file(lock)) {
            project->directory = string_copy(a, at);
            project->lock_path = string_copy(a, lock);
            String text = {};
            if (!os_read_file(&scratch, lock, &text)) {
                *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(lock),
                                     STR_ARG(os_error_message(&scratch)));
                ok = false;
            } else {
                ok = project_read_lock(a, project->lock_path, text, project, why);
            }
            break;
        }
        // The root is its own parent: ".." stays there (path_absolute).
        String parent = path_absolute(&scratch, here, path_join(&scratch, at, str("..")), HOST_IS_WINDOWS);
        if (string_eq(parent, at)) break;
        at = parent;
    }
    arena_free(&scratch);
    return ok;
}

// The module.rig of `dependency`'s tree in `project`'s cache (module_find's
// third place), trusted by its directory's name: nothing is hashed, and
// nothing fetched, so a build stays offline (spec 10.9). {} with *why when
// it can't be used: no cache, no tree there (never fetched), a link or
// anything else but a directory there, or a tree with no module.rig at its
// top, in the arena. The VS Code extension's Libraries view says no cache,
// a link, anything else and a tree with no module.rig in these words
// (cacheNote and treeState in editors/vscode/extension.js and
// libraries.js): a change here goes there too.
static String locked_module(Arena *a, const Project *project, const Lock_Dependency *dependency, String *why) {
    String shown = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(dependency->name),
                                 STR_ARG(dependency->tag));
    if (!project->cache.count) {
        *why = string_printf(a, STR_FMT " is in rig.lock, but " STR_FMT, STR_ARG(shown),
                             STR_ARG(project->cache_failure));
        return {};
    }
    String tree = cache_tree_path(a, project->cache, dependency->checksum);
    File_Kind kind = os_file_kind(tree);
    if (kind == FILE_KIND_NONE) {
        *why = string_printf(a, STR_FMT " isn't in the cache; run rig fetch", STR_ARG(shown));
        return {};
    }
    // A link there, put by hand, is never followed: rig fetch refuses to
    // install over it, and what it reaches has no checksum's name.
    if (kind == FILE_KIND_LINK) {
        *why = string_printf(a, STR_FMT " is a link in the cache, at " STR_FMT "; delete it and run rig fetch",
                             STR_ARG(shown), STR_ARG(tree));
        return {};
    }
    // Nor is a file there, or a pipe, which rig fetch refuses as no
    // directory, a tree: it says so, as rig fetch does.
    if (kind != FILE_KIND_DIRECTORY) {
        *why = string_printf(a, STR_FMT " isn't a directory in the cache, at " STR_FMT "; delete it and run rig fetch",
                             STR_ARG(shown), STR_ARG(tree));
        return {};
    }
    String module = path_join(a, tree, str("module.rig"));
    if (!os_file_exists(module)) {
        *why = string_printf(a, STR_FMT " has no module.rig in the cache, at " STR_FMT, STR_ARG(shown), STR_ARG(tree));
        return {};
    }
    return module;
}

bool lock_names_differ_in_case_alone(String x, String y) {
    if (x.count != y.count || string_eq(x, y)) return false;
    for (s64 i = 0; i < x.count; i++) {
        u8 c = x.data[i], d = y.data[i];
        if (c >= 'A' && c <= 'Z') c = (u8)(c - 'A' + 'a');
        if (d >= 'A' && d <= 'Z') d = (u8)(d - 'A' + 'a');
        if (c != d) return false;
    }
    return true;
}

const Lock_Dependency *lock_line_named(Array<Lock_Dependency> lines, String name) {
    for (s64 i = 0; i < lines.count; i++) {
        if (string_eq(lines.data[i].name, name)) return &lines.data[i];
    }
    return nullptr;
}

// The directory of lock line `line`'s files as module_find takes them: its
// copy in the project's modules/ when that's the line's and current (a
// direct line's with or without rig vendor's marker, a via line's with it;
// lock_copy_usable), else its tree in the cache; {} when there's no cache.
static String library_directory(Arena *a, const Project *project, const Lock_Dependency *line) {
    String modules = path_join(a, project->directory, str("modules"));
    if (module_in_place(a, modules, line->name).count) {
        String stale = {};
        Vendored_Copy copy = vendored_copy(a, project->directory, line, &stale);
        if (copy == VENDORED_CURRENT || (copy == VENDORED_NONE && !line->via.count)) {
            return path_join(a, modules, line->name);
        }
    }
    if (!project->cache.count) return {};
    return cache_tree_path(a, project->cache, line->checksum);
}

// The own rig.lock of the library of `project`'s line `index`, read from
// its files (library_directory), into the arena (lock_import_allowed).
static Library_Lock library_lock_read(Arena *a, const Project *project, s64 index) {
    Library_Lock own = {};
    own.read = true;
    String directory = library_directory(a, project, &project->dependencies.data[index]);
    if (!directory.count) return own;
    String path = path_join(a, directory, str("rig.lock"));
    if (os_file_kind(path) == FILE_KIND_NONE) return own;
    String text = {};
    if (!os_read_file(a, path, &text)) {
        own.failure = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(path),
                                    STR_ARG(os_error_message(a)));
        return own;
    }
    Project library = {};
    if (!project_read_lock(a, path, text, &library, &own.failure)) return own;
    s64 count = 0;
    for (s64 i = 0; i < library.dependencies.count; i++) count += library.dependencies.data[i].via.count == 0;
    if (count) own.names = {arena_new_array<String>(a, count), 0, count};
    for (s64 i = 0; i < library.dependencies.count; i++) {
        const Lock_Dependency *line = &library.dependencies.data[i];
        if (!line->via.count) own.names.data[own.names.count++] = line->name;
    }
    return own;
}

String lock_via_owners(Arena *a, Array<String> via) {
    String owners = str("");
    for (s64 i = 0; i < via.count; i++) {
        const char *before = i == 0 ? "" : i == via.count - 1 ? " and " : ", ";
        owners = string_printf(a, STR_FMT "%s" STR_FMT "'s", STR_ARG(owners), before, STR_ARG(via.data[i]));
    }
    return owners;
}

bool lock_import_allowed(Arena *a, const Project *project, s64 importer, const Lock_Dependency *dependency,
                         String *why) {
    if (!dependency->via.count) return true;
    // A library may import itself, its own project's own module.
    if (importer != IMPORTER_PROGRAM && &project->dependencies.data[importer] == dependency) return true;
    if (importer != IMPORTER_PROGRAM) {
        // The library's own lock, read once when the project keeps them.
        Library_Lock read = {};
        const Library_Lock *own = &read;
        if (project->library_locks) {
            Library_Lock *kept = &project->library_locks[importer];
            if (!kept->read) *kept = library_lock_read(a, project, importer);
            own = kept;
        } else {
            read = library_lock_read(a, project, importer);
        }
        if (own->failure.count) {
            *why = own->failure;
            return false;
        }
        for (s64 i = 0; i < own->names.count; i++) {
            if (string_eq(own->names.data[i], dependency->name)) return true;
        }
    }
    String owners = lock_via_owners(a, dependency->via);
    if (importer == IMPORTER_PROGRAM) {
        *why = string_printf(a,
                             "'" STR_FMT "' is " STR_FMT " dependency, not this program's; rig get %s" STR_FMT
                             "@" STR_FMT " to use it directly",
                             STR_ARG(dependency->name), STR_ARG(owners), dependency->gitea ? "--gitea " : "",
                             STR_ARG(dependency->url), STR_ARG(dependency->tag));
    } else {
        *why = string_printf(a, "'" STR_FMT "' is " STR_FMT " dependency, not " STR_FMT "'s", STR_ARG(dependency->name),
                             STR_ARG(owners), STR_ARG(project->dependencies.data[importer].name));
    }
    return false;
}

bool vendor_marker_read(Arena *a, String text, Lock_Dependency *line) {
    String start = str(VENDOR_MARKER_START);
    if (text.count < start.count || memcmp(text.data, start.data, (size_t)start.count) != 0 || !utf8_valid(text)) {
        return false;
    }
    String rest = string_slice(text, start.count, text.count - start.count);
    // One line: its break, "\n", or "\r\n" as git may check it out on
    // Windows, or none, and nothing after it. A "\r" with no "\n" after it
    // is no break.
    if (rest.count && rest.data[rest.count - 1] == '\n') {
        rest.count--;
        if (rest.count && rest.data[rest.count - 1] == '\r') rest.count--;
    }
    // NAME URL TAG CHECKSUM: four words, each one space after the last.
    String words[4] = {};
    s64 count = 0, begin = 0;
    for (s64 i = 0; i <= rest.count; i++) {
        if (i < rest.count && rest.data[i] == '\r') return false;
        if (i < rest.count && rest.data[i] == '\n') return false;
        if (i < rest.count && rest.data[i] != ' ') continue;
        if (i == begin || count == 4) return false;
        words[count++] = string_slice(rest, begin, i - begin);
        begin = i + 1;
    }
    if (count != 4 || !is_lock_checksum(words[3])) return false;
    *line = {};
    line->name = string_copy(a, words[0]);
    line->url = string_copy(a, words[1]);
    line->tag = string_copy(a, words[2]);
    line->checksum = string_copy(a, words[3]);
    return true;
}

// Whether `modules`/NAME, the project's modules/ and the name of a lock
// line, is rig vendor's copy of a lock line: there's something at its
// marker's name (VENDOR_MARKER), whatever it says. Without one it's a
// module of the project's own.
static bool vendored(Arena *a, String modules, String name) {
    String marker = path_join(a, path_join(a, modules, name), str(VENDOR_MARKER));
    return os_file_kind(marker) != FILE_KIND_NONE;
}

Vendored_Copy vendored_copy(Arena *a, String project_directory, const Lock_Dependency *line, String *stale) {
    String modules = path_join(a, project_directory, str("modules"));
    if (!vendored(a, modules, line->name)) return VENDORED_NONE;
    String marker_path = path_join(a, path_join(a, modules, line->name), str(VENDOR_MARKER));
    String text = {};
    if (!os_read_file(a, marker_path, &text)) {
        *stale = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(marker_path),
                               STR_ARG(os_error_message(a)));
        return VENDORED_STALE;
    }
    Lock_Dependency marker = {};
    if (!vendor_marker_read(a, text, &marker) || !string_eq(marker.name, line->name)) {
        *stale = string_printf(a,
                               "modules/" STR_FMT "'s .rig-vendor isn't rig vendor's marker of " STR_FMT
                               "; move modules/" STR_FMT " away, then run rig vendor",
                               STR_ARG(line->name), STR_ARG(line->name), STR_ARG(line->name));
        return VENDORED_STALE;
    }
    if (string_eq(marker.checksum, line->checksum)) return VENDORED_CURRENT;
    // The two tags, or, when they're the same, each with its checksum.
    String was = load_shown_name(a, marker.tag), now = line->tag;
    if (string_eq(marker.tag, line->tag)) {
        was = string_printf(a, STR_FMT " at " STR_FMT, STR_ARG(was), STR_ARG(marker.checksum));
        now = string_printf(a, STR_FMT " at " STR_FMT, STR_ARG(now), STR_ARG(line->checksum));
    }
    *stale = string_printf(a, "modules/" STR_FMT " is rig vendor's copy of " STR_FMT " " STR_FMT
                              "; run rig vendor to copy " STR_FMT,
                           STR_ARG(line->name), STR_ARG(line->name), STR_ARG(was), STR_ARG(now));
    return VENDORED_STALE;
}

// Whether `copy`, the module.rig found in the project's modules/ for lock
// line `line`, is the line's (module_find): any module there of a direct
// line, as it's the program's NAME too, but of a via line only a copy rig
// vendor made, its marker there. False with *why when it's rig vendor's
// copy of another tree, or its marker isn't the line's (vendored_copy):
// building it would build what the lock doesn't say, so it's refused, and
// the lookup ends there.
static bool lock_copy_usable(Arena *a, const Project *project, const Lock_Dependency *line, bool *usable,
                             String *why) {
    String stale = {};
    Vendored_Copy copy = vendored_copy(a, project->directory, line, &stale);
    if (copy == VENDORED_STALE) {
        *why = stale;
        return false;
    }
    *usable = copy == VENDORED_CURRENT || !line->via.count;
    return true;
}

String module_find(Arena *a, const Project *project, const Module_Places *places, String name, s64 importer,
                   Array<String> *looked, String *why, s64 *library) {
    if (library) *library = IMPORTER_PROGRAM;
    // Preload is rig's own, whatever the project holds, and whoever imports
    // it.
    bool preload = string_eq(name, str("Preload"));
    bool has_project = project->directory.count > 0 && !preload;
    bool from_library = has_project && importer != IMPORTER_PROGRAM;
    // The lock's line of NAME, if any, and whether the importer may import
    // it, asked before anything is looked for, so the answer doesn't depend
    // on where its tree is, or whether it's there. A line it may not import
    // is invisible to it: `locked` is null then, and the lookup goes on as
    // with no line of NAME, `refused` saying why when that finds nothing.
    const Lock_Dependency *line = has_project ? lock_line_named(project->dependencies, name) : nullptr;
    const Lock_Dependency *locked = line;
    String refused = {};
    if (line && !lock_import_allowed(a, project, importer, line, &refused)) locked = nullptr;
    s64 index = locked ? locked - project->dependencies.data : IMPORTER_PROGRAM;
    String modules = has_project ? path_join(a, project->directory, str("modules")) : String{};
    // From a library, a lock name is that library's copy kept in the
    // project's modules/, then its tree in the cache. A copy of a via line
    // is one only with rig vendor's marker: without one, it's the program's
    // own module, which the program sees in place of the line.
    if (from_library && locked) {
        String copy = module_in_place(a, modules, name);
        bool usable = false;
        if (copy.count && !lock_copy_usable(a, project, locked, &usable, why)) return {};
        if (usable) {
            if (library) *library = index;
            return copy;
        }
        String module = locked_module(a, project, locked, why);
        if (module.count && library) *library = index;
        return module;
    }
    // The project's own module is the program's side's alone.
    if (has_project && !from_library && project->own_module.count && string_eq(project->own_module, name)) {
        String own = path_join(a, project->directory, str("module.rig"));
        if (os_file_exists(own)) return own;
        array_add(looked, own);
    }
    String dirs[3] = {};
    s64 count = 0;
    if (has_project && !from_library) dirs[count++] = modules;
    // The lock's dependencies come right after the project's modules, so
    // dirs[first_place] is where they're looked in, before rig's places. A
    // library, whose lock names were looked at above, only names the lock
    // there.
    s64 first_place = count;
    dirs[count++] = places->places[0];
    dirs[count++] = places->places[1];
    for (s64 i = 0; i < count; i++) {
        if (i == first_place && has_project && project->dependencies.count) {
            array_add(looked, project->lock_path);
            if (locked) {
                String module = locked_module(a, project, locked, why);
                if (module.count && library) *library = index;
                return module;
            }
        }
        // A place that is an earlier one, as the names' case doesn't count
        // on Windows, is looked in, and named, once.
        bool repeated = false;
        for (s64 k = 0; k < i && !repeated; k++) {
            repeated = string_eq(os_fold_case(a, dirs[k]), os_fold_case(a, dirs[i]));
        }
        if (repeated) continue;
        array_add(looked, dirs[i]);
        String module = module_in_place(a, dirs[i], name);
        if (!module.count) continue;
        // The project's modules/NAME: the lock line's copy when the program
        // may import the line; when it may not, a copy rig vendor made of
        // the line is the line's library still, passed over, and any other
        // module there is the program's own.
        if (i < first_place && locked) {
            bool usable = false;
            if (!lock_copy_usable(a, project, locked, &usable, why)) return {};
            if (library) *library = index;
        } else if (i < first_place && line && vendored(a, modules, name)) {
            continue;
        }
        return module;
    }
    if (refused.count) *why = refused;
    return {};
}

// Whether the file at `absolute_path` (path_absolute's: absolute, with the
// host's separators) is inside one of the places, at any depth: a file of a
// module that ships with rig (Source_File.in_module), whichever #import or
// #load reached it. The text alone answers, as for the places themselves,
// its case folded on Windows (os_fold_case), where a name's case doesn't
// matter: C:\RIG\modules\Compiler\module.rig is inside C:\rig\modules.
static bool in_a_place(Arena *a, const Module_Places *places, String absolute_path) {
    String path = os_fold_case(a, absolute_path);
    for (s64 i = 0; i < 2; i++) {
        String place = os_fold_case(a, places->places[i]);
        if (path.count > place.count && memcmp(path.data, place.data, (size_t)place.count) == 0 &&
            path.data[place.count] == MODULE_SEPARATOR) {
            return true;
        }
    }
    return false;
}

String load_shown_name(Arena *a, String name) {
    String shown = string_printf(a, "");
    for (s64 start = 0, i = 0; i <= name.count; i++) {
        if (i < name.count && name.data[i] != 0) continue;
        shown = string_printf(a, STR_FMT STR_FMT "%s", STR_ARG(shown), STR_ARG(string_slice(name, start, i - start)),
                              i < name.count ? "\\0" : "");
        start = i + 1;
    }
    return shown;
}

// The files named so far, the main file and every #load's, read or not,
// each with its index in Diagnostics.files: a file that can't be read is
// recorded too, with -1, so it's reported at its first #load alone
// (load.h). A #load of a file named before finds here which file it is, so
// that a taken #if branch's #load can place it in load order
// (walk_in_load_order). The keys (File_Key) of those known by their ids are
// in `ids`, of those known by their paths in `paths`; the tables keep the
// keys' bytes, which stay where they are.
struct Seen_Files {
    Table<s32> ids;
    Table<s32> paths;
};

static Table<s32> *seen_table(Seen_Files *seen, File_Key key) {
    return key.by_id ? &seen->ids : &seen->paths;
}

// Where a file's own top-level #loads and #ifs are in the tree's lists, as
// parse_into appended them: loads[first_load, end_load) and ifs[first_if,
// end_if). A taken branch's, which join the lists later
// (ast_add_declaration), are in no file's.
struct File_Items {
    s64 first_load, end_load;
    s64 first_if, end_if;
};

// What load_program's helpers share.
struct Loading {
    Arena *a;  // the tree's, where the texts read go too
    Diagnostics *d;
    Ast_File *tree;
    // What the loading alone needs is in an arena of its own, freed at its
    // end: the directory rig runs in, each #load's path and key (the tables
    // keep the keys of the files first seen), the places #import and
    // add_preload look in and what they find there, and the system's
    // reasons for failing. d keeps copies of what it needs of them
    // (diag_add_file, diag_locate_file, diag_error).
    Arena arena;
    String directory;
    Seen_Files seen;
    // Rig's places: where #import looks after the project (module_find),
    // the only ones add_preload looks in, and the ones that say which files
    // are rig's own modules' (in_a_place): the main file's too.
    const Module_Places *places;
    // The program's project, where #import looks first (module_find), its
    // strings in the tree's arena; and its own module's module.rig, by its
    // key, when its lock names one (but Preload, which is rig's own), so a
    // #load of it is an #import of the module (module_loaded).
    Project project;
    bool has_own_module;
    File_Key own_module_key;
    // Which side of the lookup each scope's files are on, by the scope's
    // index (new_scope): a locked library's, its index in
    // project.dependencies, or the program's side's, IMPORTER_PROGRAM. A
    // module found as a lock line's, its tree in the cache or its copy in
    // the project's modules/, is that line's library; any other is the
    // program's side's, rig's Basic among them though a via line is named
    // Basic, as that line is invisible to whoever reached it (module_find).
    Array<s64> scope_library;
    // The file given with its text (rig check --stdin-for), when there's
    // one (substitute), known by its key as any file is, so it's found
    // however the program names it; whether the program reached it; and
    // whether a load in a branch not taken names it, or one in a branch of
    // a chain whose condition failed (note_not_taken).
    bool substitute;
    File_Key stdin_key;
    String stdin_text;
    bool reached;
    bool not_taken;
    bool undecided;
    // The files given with their texts beside it (rig lsp-check's
    // overlays), each known by its key as any file is, in the loading
    // arena; the texts are the caller's (Load_Options.overlay_texts).
    Array<File_Key> overlay_keys;
    Array<String> overlay_texts;
    // The caller's list of the files that the #loads of the branches left
    // as they are name (Load_Options.not_taken_loads), or null.
    Array<String> *not_taken_loads;
    // The Compiler module's module.rig, when the places have one (load.h).
    bool has_compiler;
    File_Key compiler_key;
    // The main file and the files added right after it, Preload's and a
    // workspace's further files: files[first_own, end_own). The main file
    // and the further files are the program's whatever they are, so an
    // #import of one that is a module's module.rig imports the program's
    // scope (follow_load).
    s32 first_own, end_own;
    s32 next;                  // the next file to parse: it and those after it are the queue (read_queued)
    Array<File_Items> items;   // each file's, by its index, once it's parsed
    Checker *decider;          // the top-level #ifs' (check_decider_new), made at the first; null until then
};

// Whether the file known by `key` is one given with its text, which is then
// *text: the --stdin-for file first, which the program has then reached,
// then the overlays, in their order.
static bool substitute_text(Loading *l, File_Key key, String *text) {
    if (l->substitute && same_key(key, l->stdin_key)) {
        *text = l->stdin_text;
        l->reached = true;
        return true;
    }
    for (s64 i = 0; i < l->overlay_keys.count; i++) {
        if (same_key(key, l->overlay_keys[i])) {
            *text = l->overlay_texts[i];
            return true;
        }
    }
    return false;
}

// Adds the file at `path`, known by `key`, with `text`: registered with d,
// located from the directory rig runs in, marked when it's one of rig's own
// modules' files (Source_File.in_module), put in `scope`
// (Ast_File.file_scope), and seen, with its index, which it returns. When
// it's the Compiler module's module.rig, the program reaches the module
// there: at `named_at`, the #import or #load that first named it, or at the
// file's own 1:1 when that's null (the main file, Preload's module.rig, a
// further file).
static s32 add_file(Loading *l, String path, String text, File_Key key, const Position *named_at, s32 scope) {
    Diagnostics *d = l->d;
    Ast_File *tree = l->tree;
    s32 added = diag_add_file(d, path, text);
    diag_locate_file(d, added, l->directory, HOST_IS_WINDOWS);
    d->files[added].in_module = in_a_place(&l->arena, l->places, d->files[added].absolute_path);
    table_put(seen_table(&l->seen, key), key.bytes, added);
    // The files before it, the caller's d's before the main file, if any,
    // are no part of the program, and the program's by default.
    while (tree->file_scope.count <= added) array_add(&tree->file_scope, 0);
    tree->file_scope[added] = scope;
    if (l->has_compiler && same_key(key, l->compiler_key)) {
        tree->reaches_compiler = true;
        tree->compiler_pos = named_at ? *named_at : Position{added, 1, 1};
    }
    return added;
}

// A new scope of the program, the module NAME's, copied into the tree's
// arena (the name may be in the loading's), its module.rig not yet known
// (-1, which the caller sets once the file is added); its index. Its side
// (Loading.scope_library) is `library`: the index of the lock line whose
// copy or tree its module.rig is (module_find's *library), or
// IMPORTER_PROGRAM. It's the file found that says, not the name: rig's
// Basic, which a library whose lock has a Basic of its own doesn't see,
// is on the program's side, beside that library's Basic. The tree's scope
// keeps whether it's a library's (Ast_Scope.library), for rig test.
static s32 new_scope(Loading *l, String name, s64 library) {
    Ast_Scope scope = {string_copy(l->a, name), {}, -1, library != IMPORTER_PROGRAM, false};
    array_add(&l->tree->scopes, scope);
    array_add(&l->scope_library, library);
    return (s32)(l->tree->scopes.count - 1);
}

// The side of the lookup the #imports of file `holder` are on
// (module_find's importer): its scope's.
static s64 importer_of(Loading *l, s32 holder) {
    return l->scope_library[l->tree->file_scope[holder]];
}

// The scope `scope` as a message names it: "the program", or the module's
// name.
static String scope_title(Loading *l, s32 scope) {
    return scope == 0 ? str("the program") : l->tree->scopes[scope].name;
}

// "there's no module 'NAME' (looked in A, B and C)", every place module_find
// looked in, in its order, in the arena: an #import's words (load_target),
// and Preload's when the places have none (add_preload). Two places are "A
// and B", and one alone is itself.
static String no_module_message(Arena *a, String name, Array<String> looked) {
    String places = string_printf(a, "");
    for (s64 i = 0; i < looked.count; i++) {
        const char *before = i == 0 ? "" : i == looked.count - 1 ? " and " : ", ";
        places = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(places), before, STR_ARG(looked[i]));
    }
    return string_printf(a, "there's no module '" STR_FMT "' (looked in " STR_FMT ")", STR_ARG(name), STR_ARG(places));
}

// The module whose module.rig the file at `loaded`, a #load's, known by
// `key`, is, by its identity: the project's own module, or the module that
// module_find gives for the name of the directory holding the file; {} for
// a file that is neither, a plain #load's. The name, as module_find took it,
// is in the loading arena. Only a file named module.rig (in any case on
// Windows, where it's the same file) is looked for, so a #load of any other
// costs no listing of a directory. module_find looks from `holder`, the
// file the #load is in, as an #import there would: from a library, the
// project's modules/util/module.rig is a plain file, no module. A file that
// is, by its identity, the module.rig of a locked library the holder's side
// may not import (lock_import_allowed), its copy in the project's modules/
// or its tree's in the cache, whatever directory the path names it by, is
// refused as that #import would be, *refused then the message, in the
// loading arena: a plain #load would put the library's file in the holder's
// scope, the via rule sidestepped. Its copy is one only when rig vendor
// made it (module_find): a modules/NAME without the marker is the
// program's own module. A copy rig vendor made of another tree than its
// line's (vendored_copy's VENDORED_STALE), by its identity, of a line the
// holder may import, is refused too, with the stale copy's message, as
// that #import would be: a plain #load would build the old files. *library
// is the module's side, module_find's.
static String module_loaded(Loading *l, String loaded, File_Key key, s32 holder, String *refused, s64 *library) {
    *library = IMPORTER_PROGRAM;
    if (l->has_own_module && same_key(key, l->own_module_key)) return l->project.own_module;
    Arena *arena = &l->arena;
    String absolute = path_absolute(arena, l->directory, loaded, HOST_IS_WINDOWS);
    s64 end = absolute.count;
    s64 name_start = end;
    while (name_start > 0 && absolute.data[name_start - 1] != MODULE_SEPARATOR) name_start--;
    String file_name = string_slice(absolute, name_start, end - name_start);
    bool folds = os_folds_case(absolute);  // as the file's own volume compares names
    if (!string_eq(os_fold_case_as(arena, file_name, folds), os_fold_case_as(arena, str("module.rig"), folds))) {
        return {};
    }
    // Each locked library the holder's side may not import: its two
    // module.rig files are compared with this one, as the directory's name
    // can be another spelling of the copy's (on Windows in another case, or
    // through a link), or the tree's sha256-HEX; and of each it may, its
    // copy, for a stale one. Any other module.rig in a directory of its
    // name is a plain #load's file (module_find, below, gives none).
    s64 importer = importer_of(l, holder);
    for (s64 k = 0; k < l->project.dependencies.count; k++) {
        const Lock_Dependency *line = &l->project.dependencies.data[k];
        String why = {};
        bool allowed = lock_import_allowed(arena, &l->project, importer, line, &why);
        String modules = path_join(arena, l->project.directory, str("modules"));
        String copy = module_in_place(arena, modules, line->name);
        bool is_copy = copy.count && vendored(arena, modules, line->name) &&
                       same_key(file_key(arena, l->directory, copy), key);
        // A line the holder may import: its copy rig vendor made of another
        // tree is refused, as its #import is (module_find), whatever path
        // names it, so the old files aren't built in the holder's scope.
        String stale = {};
        if (allowed && is_copy && vendored_copy(arena, l->project.directory, line, &stale) == VENDORED_STALE) {
            *refused = stale;
            return {};
        }
        if (allowed) continue;
        bool is_tree = false;
        if (l->project.cache.count) {
            String tree = path_join(arena, cache_tree_path(arena, l->project.cache, line->checksum), str("module.rig"));
            is_tree = same_key(file_key(arena, l->directory, tree), key);
        }
        if (is_copy || is_tree) {
            *refused = why;
            return {};
        }
    }
    s64 directory_end = name_start > 0 ? name_start - 1 : 0;
    s64 directory_start = directory_end;
    while (directory_start > 0 && absolute.data[directory_start - 1] != MODULE_SEPARATOR) directory_start--;
    String directory = string_slice(absolute, directory_start, directory_end - directory_start);
    if (!is_module_name(directory)) return {};
    // A locked module that can't be used (module_find's *why), but a stale
    // copy, refused above, is no module this file could be: the #load is a
    // plain one. A cached tree's module.rig is in a directory named
    // sha256-HEX, no module's name, so a #load of it is never an #import,
    // as above.
    Array<String> looked = {};
    String unused = {};
    s64 side = IMPORTER_PROGRAM;
    String module = module_find(arena, &l->project, l->places, directory, importer, &looked, &unused, &side);
    array_free(&looked);
    if (!module.count || !same_key(file_key(arena, l->directory, module), key)) return {};
    *library = side;
    return directory;
}

// The path of the file `load` names: an #import's module's module.rig, a
// #load's path from the directory of `holder`, the file the load is in;
// {} when it names none, with *why the message saying so, in the loading
// arena. Nothing is read, and nothing said: follow_load says *why, and
// note_not_taken asks it of the loads of a branch not taken, which say
// nothing. An #import's module's side is *library, when it isn't null
// (module_find's).
static String load_target(Loading *l, Ast_Load *load, s32 holder, String *why, s64 *library = nullptr) {
    Arena *arena = &l->arena;
    if (load->is_import) {
        // The module's module.rig, by its absolute path: from here on, the
        // #load of that path. A name that isn't a module's is looked for
        // nowhere, so "../x" can't reach outside the places.
        if (!is_module_name(load->path)) {
            *why = not_a_module_name(arena, load->path);
            return {};
        }
        // A locked module that can't be used, or can't be imported from
        // the holder's side, says why (module_find) in place of "there's no
        // module".
        Array<String> looked = {};
        String locked = {};
        String module = module_find(arena, &l->project, l->places, load->path, importer_of(l, holder), &looked,
                                    &locked, library);
        if (!module.count) *why = locked.count ? locked : no_module_message(arena, load->path, looked);
        array_free(&looked);
        return module;
    }
    // A string can hold a zero byte (\0), but the system takes a path as
    // ending at one, so "b.rig\0x.rig" would read b.rig: such a path, as an
    // empty one, names no file.
    if (load->path.count == 0) {
        *why = string_printf(arena, "a #load path can't be empty");
        return {};
    }
    if (memchr(load->path.data, 0, (size_t)load->path.count)) {
        *why = string_printf(arena, "a #load path can't contain a zero byte");
        return {};
    }
    String loaded = load_path(arena, l->d->files[holder].path, load->path, HOST_IS_WINDOWS);
    if (!is_rig_file(loaded)) {
        *why = string_printf(arena, "'" STR_FMT "' isn't a .rig file", STR_ARG(loaded));
        return {};
    }
    return loaded;
}

// Records that `load`, in file `holder`, failed (Ast_File.lost_a_file). The
// file a #load names is its holder's scope's, but an #import's is another
// module's, so the holder's scope lacks nothing of its own then.
static void lose_load(Ast_File *tree, Ast_Load *load, s32 holder) {
    if (load->is_import) {
        tree->lost_a_file = true;
    } else {
        ast_lose_file(tree, holder);
    }
}

// The load's file (an #import's module, a #load's path, the errors, a
// text given in place of the file's (substitute_text), the Compiler
// module): its index, read and added if new, or -1. Sets load->file, and
// load->imports when it's an #import, or a #load of a module's module.rig
// (module_loaded). `holder` is the file the load is in, whose directory a
// #load's path is relative to, and whose scope a plain #load's file is in.
// Each #load that fails leaves the program without the file it names,
// which the tree records (Ast_File.lost_a_file).
static s32 follow_load(Loading *l, Ast_Load *load, s32 holder) {
    Diagnostics *d = l->d;
    Ast_File *tree = l->tree;
    load->file = -1;
    load->imports = -1;
    String why = {};
    s64 library = IMPORTER_PROGRAM;
    String loaded = load_target(l, load, holder, &why, &library);
    if (!loaded.count) {
        diag_error(d, load->path_pos, STR_FMT, STR_ARG(why));
        lose_load(tree, load, holder);
        return -1;
    }
    File_Key key = file_key(&l->arena, l->directory, loaded);
    // The module the load imports, by name: an #import's, or the one whose
    // module.rig a #load names; {} for a plain #load, whose file is in its
    // holder's scope. A #load of a library's module.rig, its copy's or its
    // tree's, that the holder may not import fails as its #import would,
    // with its message.
    String refused = {};
    String module = load->is_import ? load->path : module_loaded(l, loaded, key, holder, &refused, &library);
    if (refused.count) {
        diag_error(d, load->path_pos, STR_FMT, STR_ARG(refused));
        lose_load(tree, load, holder);
        return -1;
    }
    // A file named before is the one it was then (-1 when it couldn't be
    // read): a file that can't be read is reported at its first #load
    // alone, as a file that can is read at its first alone. A module's
    // module.rig known already is its module's: the load imports its scope,
    // which the main file's is when that's the file, or a further file's.
    // One that a plain #load read first, naming it under another
    // directory's name (on Windows in another case, or through a link), is
    // its holder's, no module's: as a file belongs to one module, that's an
    // error here, as the other order's is, and this load fails. A plain
    // #load's file must be its holder's scope's: one that another scope has
    // is that error too. The file given with its text isn't read: it may
    // not be there, and what's there isn't its text.
    if (s32 *known = table_get(seen_table(&l->seen, key), key.bytes)) {
        s32 file = *known;
        if (file < 0) {
            lose_load(tree, load, holder);  // this scope lacks it too
            return -1;
        }
        s32 has = tree->file_scope[file];
        bool own = file >= l->first_own && file < l->end_own;
        String other = {};
        if (module.count && !own && tree->scopes[has].module_file != file) {
            other = module;
        } else if (!module.count && has != tree->file_scope[holder]) {
            other = scope_title(l, tree->file_scope[holder]);
        }
        if (other.count) {
            diag_error(d, load->path_pos, "'" STR_FMT "' is loaded by both " STR_FMT " and " STR_FMT
                                          "; a file belongs to one module",
                       STR_ARG(d->files[file].absolute_path), STR_ARG(scope_title(l, has)), STR_ARG(other));
            lose_load(tree, load, holder);
            return -1;
        }
        // The program's scope, imported, takes the module's name the first
        // load that imports it gives, an #import's or a #load's
        // (Ast_Scope.imported_as).
        if (module.count) load->imports = has;
        if (module.count && has == 0 && !tree->scopes[0].imported_as.count) {
            tree->scopes[0].imported_as = string_copy(l->a, module);
        }
        load->file = file;
        return load->file;
    }
    String loaded_text = {};
    if (!substitute_text(l, key, &loaded_text) && !os_read_file(l->a, loaded, &loaded_text)) {
        diag_error(d, load->path_pos, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(loaded),
                   STR_ARG(os_error_message(&l->arena)));
        table_put(seen_table(&l->seen, key), key.bytes, -1);
        lose_load(tree, load, holder);
        return -1;
    }
    // Added once, at the #import or #load that first named it: a module's
    // module.rig in a new scope, its module's, any other file in its
    // holder's.
    if (module.count) {
        s32 scope = new_scope(l, module, library);
        load->file = add_file(l, loaded, loaded_text, key, &load->pos, scope);
        tree->scopes[scope].module_file = load->file;
        load->imports = scope;
    } else {
        load->file = add_file(l, loaded, loaded_text, key, &load->pos, tree->file_scope[holder]);
    }
    return load->file;
}

// Preload's module.rig, which every program imports (load.h), added as
// follow_load adds a file: found in the places alone (module_find, which
// leaves the project out for Preload), named by its absolute path, known by
// its key, so nothing is added when it's the main file, seen already; its
// text the one given when it's a file given with its text (substitute_text:
// --stdin-for's or an overlay), else read. No load names it, so it's added
// at no load (named_at null). *preload is its index, the main file's when
// it's the main file. Its scope, Preload's, is the first module's, the
// tree's preload_scope; or the program's when it's the main file. False
// when the places have none or it can't be read: no #import's string can
// say so, so l->tree->load_failure says why, in l->a, the tree's arena, for
// the driver to say.
static bool add_preload(Loading *l, s32 *preload) {
    // Preload is never looked for in the lock (module_find), so there's no
    // locked module's *why to say.
    Array<String> looked = {};
    String unused = {};
    String module =
        module_find(&l->arena, &l->project, l->places, str("Preload"), IMPORTER_PROGRAM, &looked, &unused);
    if (!module.count) l->tree->load_failure = no_module_message(l->a, str("Preload"), looked);
    array_free(&looked);
    if (!module.count) return false;
    File_Key key = file_key(&l->arena, l->directory, module);
    if (s32 *known = table_get(seen_table(&l->seen, key), key.bytes)) {
        *preload = *known;
        l->tree->preload_scope = l->tree->file_scope[*known];
        return true;
    }
    String text = {};
    if (!substitute_text(l, key, &text) && !os_read_file(l->a, module, &text)) {
        l->tree->load_failure = string_printf(l->a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(module),
                                              STR_ARG(os_error_message(&l->arena)));
        return false;
    }
    s32 scope = new_scope(l, str("Preload"), IMPORTER_PROGRAM);
    *preload = add_file(l, module, text, key, nullptr, scope);
    l->tree->scopes[scope].module_file = *preload;
    l->tree->preload_scope = scope;
    return true;
}

// Lexes and parses each file added and not parsed yet, in order, following
// its top-level loads (follow_load). d->files is the queue: each file is
// lexed and parsed in turn, and the files its #loads name that weren't
// loaded yet are added at its end. The loads a file adds to the tree are
// those after the ones before it (File_Items); those in its #ifs' branches
// wait for the walk (walk_in_load_order).
static void read_queued(Loading *l) {
    Ast_File *tree = l->tree;
    for (; l->next < l->d->files.count; l->next++) {
        s32 file = l->next;
        // The tree keeps nothing of the tokens (its names and strings point
        // into the texts or are in the arena), so they go once it's parsed:
        // one file's at a time.
        Array<Token> tokens = lex(l->d, file, l->a);
        File_Items items = {tree->loads.count, 0, tree->ifs.count, 0};
        parse_into(tree, tokens, l->a, l->d);
        array_free(&tokens);
        items.end_load = tree->loads.count;
        items.end_if = tree->ifs.count;
        while (l->items.count <= file) array_add(&l->items, File_Items{});
        l->items[file] = items;
        for (s64 k = items.first_load; k < items.end_load; k++) follow_load(l, tree->loads[k], file);
    }
}

// The walk in load order (walk_in_load_order): the files placed so far, in
// load order, and, by index, whether each is placed.
struct Walk {
    Array<s32> files;
    Array<bool> placed;
};

// Places `file`, a load's (-1 for one that failed), after the files placed
// so far, unless it's placed already.
static void place_in_load_order(Walk *walk, s32 file) {
    if (file < 0) return;
    while (walk->placed.count <= file) array_add(&walk->placed, false);
    if (walk->placed[file]) return;
    walk->placed[file] = true;
    array_add(&walk->files, file);
}

static void note_not_taken(Loading *l, Ast_Block *branch, s32 holder, bool undecided);

// note_not_taken on each branch of the chain `first` begins but `taken`
// (null: every branch): the arms' blocks in order, then the last else's.
// A loop over the arms, so a chain of any length takes no more stack than
// one arm.
static void note_branches(Loading *l, Ast_If_Directive *first, Ast_Block *taken, s32 holder, bool undecided) {
    for (Ast_If_Directive *arm = first; arm;) {
        if (arm->then_block != taken) note_not_taken(l, arm->then_block, holder, undecided);
        Ast *rest = arm->else_part;
        arm = nullptr;
        if (rest && rest->kind == AST_IF_DIRECTIVE) {
            arm = (Ast_If_Directive *)rest;
        } else if (rest && rest != taken) {
            note_not_taken(l, (Ast_Block *)rest, holder, undecided);
        }
    }
}

// The loads of `branch`, a branch not taken (`undecided`: a branch of a
// chain whose condition failed), and of every branch of the #ifs in it,
// never decided, each resolved as follow_load would (load_target: unread,
// saying nothing). With --stdin-for, each is compared with its file by
// identity; a match sets the not-taken or the undecided flag (load.h).
// With not_taken_loads, each #load's file is added there, made absolute in
// the tree's arena: load_target's path is in the loading's, freed at its
// end. `holder` is the file the branch is in.
static void note_not_taken(Loading *l, Ast_Block *branch, s32 holder, bool undecided) {
    if (!branch) return;
    for (s64 i = 0; i < branch->statements.count; i++) {
        Ast *s = branch->statements[i];
        if (s->kind == AST_IF_DIRECTIVE) {
            note_branches(l, (Ast_If_Directive *)s, nullptr, holder, undecided);
            continue;
        }
        if (s->kind != AST_LOAD) continue;
        Ast_Load *load = (Ast_Load *)s;
        // An #import is resolved only for --stdin-for: finding its module
        // looks in the places, and not_taken_loads has no module.
        if (!l->substitute && load->is_import) continue;
        String why = {};
        String target = load_target(l, load, holder, &why);
        if (!target.count) continue;
        if (l->not_taken_loads && !load->is_import) {
            array_add(l->not_taken_loads, path_absolute(l->a, l->directory, target, HOST_IS_WINDOWS));
        }
        if (!l->substitute || !same_key(file_key(&l->arena, l->directory, target), l->stdin_key)) continue;
        if (undecided) {
            l->undecided = true;
        } else {
            l->not_taken = true;
        }
    }
}

// Decides the chain `first` begins, an #if of file `holder`'s top level or
// of a taken branch in it, with the decider, made at the first #if: by
// then every file outside every #if is read, and their declarations are
// its base. A condition with an error loses what the branches may have
// declared, as a failed #load loses a file. The taken branch's statements,
// in source order, then join the tree as if written in place of the #if: a
// #load or an #import is followed, the files it reaches read at once, and
// its file placed; a nested #if is decided there, the same way.
static void decide_in_load_order(Loading *l, Walk *walk, Ast_If_Directive *first, s32 holder) {
    Ast_File *tree = l->tree;
    if (!l->decider) l->decider = check_decider_new(tree, l->a, l->d);
    check_decide(l->decider, first);
    if (first->failed) ast_lose_file(tree, holder);
    // With rig check --stdin-for, whether the branches left as they are
    // name its file: every branch of a failed chain, else every one but
    // the taken one. With not_taken_loads, the files they name.
    if (l->substitute || l->not_taken_loads) note_branches(l, first, first->taken, holder, first->failed);
    if (!first->taken) return;
    Array<Ast *> statements = first->taken->statements;
    for (s64 i = 0; i < statements.count; i++) {
        Ast *s = statements[i];
        if (s->kind == AST_IF_DIRECTIVE) {
            decide_in_load_order(l, walk, (Ast_If_Directive *)s, holder);
            continue;
        }
        ast_add_declaration(tree, s);
        if (s->kind == AST_LOAD) {
            Ast_Load *load = (Ast_Load *)s;
            follow_load(l, load, holder);
            read_queued(l);
            place_in_load_order(walk, load->file);
        }
    }
}

// Whether position a comes before position b, in one file.
static bool earlier_in_file(Position a, Position b) {
    return a.line != b.line ? a.line < b.line : a.col < b.col;
}

// Walks the files placed from the walk's `from`th on, in turn, until none
// is left: each file's own top-level #loads, #imports and #ifs in source
// order (merged by position from its File_Items), a load placing its file,
// and an #if decided (decide_in_load_order). A queue, as the reading is,
// so a chain of loads of any length takes no more stack than one file.
static void walk_placed(Loading *l, Walk *walk, s64 from) {
    Ast_File *tree = l->tree;
    for (s64 w = from; w < walk->files.count; w++) {
        s32 file = walk->files[w];
        File_Items items = l->items[file];
        s64 k = items.first_load, i = items.first_if;
        while (k < items.end_load || i < items.end_if) {
            bool load_first = i == items.end_if ||
                              (k < items.end_load && earlier_in_file(tree->loads[k]->pos, tree->ifs[i]->pos));
            if (load_first) {
                place_in_load_order(walk, tree->loads[k++]->file);
            } else {
                decide_in_load_order(l, walk, tree->ifs[i++], file);
            }
        }
    }
}

// The walk of load.h: from `preload`, Preload's index (-1 when the program
// doesn't import it, Load_Options.no_preload), walked to its end first
// (walk_placed), so Preload and every file it reaches come before the main
// file, and their declarations first (load.h); then the main file and the
// `further_files` after it, among whose indexes Preload's is (it's skipped
// there, placed already), walked from where Preload's walk ended. Every
// file read is placed: those named here where said, each other one at its
// first #load in load order, at the latest at the #load that read it,
// which is in a file placed before it. Each file's place is then its order
// (Source_File.order, Ast_File.order), and the tree's lists are put in it.
static void walk_in_load_order(Loading *l, s32 preload, s32 main_file, s32 further_files) {
    Ast_File *tree = l->tree;
    Diagnostics *d = l->d;
    Walk walk = {};
    place_in_load_order(&walk, preload);
    walk_placed(l, &walk, 0);
    s64 program = walk.files.count;
    for (s32 f = main_file; f <= main_file + further_files; f++) place_in_load_order(&walk, f);
    walk_placed(l, &walk, program);
    RIG_ASSERT(walk.files.count == d->files.count - main_file);
    // The files before the main file, none unless the caller's d had some,
    // are no part of the program, and keep their indexes.
    array_free(&tree->order);
    for (s32 f = 0; f < (s32)d->files.count; f++) array_add(&tree->order, f);
    for (s64 w = 0; w < walk.files.count; w++) {
        s32 file = walk.files[w];
        tree->order[file] = main_file + (s32)w;
        d->files[file].order = main_file + (s32)w;
    }
    ast_sort_declarations(tree);
    if (l->decider) check_decider_free(l->decider);
    l->decider = nullptr;
    array_free(&walk.files);
    array_free(&walk.placed);
}

// `from` copied into the arena, its dependencies and their via lists too,
// as views never grown (Project): a workspace's project, which its build
// program's loading found, in an arena the workspace's tree may outlive.
static Project project_copy(Arena *a, const Project *from) {
    Project to = {};
    to.directory = string_copy(a, from->directory);
    to.lock_path = string_copy(a, from->lock_path);
    to.own_module = string_copy(a, from->own_module);
    to.cache = string_copy(a, from->cache);
    to.cache_failure = string_copy(a, from->cache_failure);
    s64 count = from->dependencies.count;
    if (count) to.dependencies = {arena_new_array<Lock_Dependency>(a, count), count, count};
    for (s64 i = 0; i < count; i++) {
        const Lock_Dependency *d = &from->dependencies.data[i];
        Lock_Dependency *copy = &to.dependencies.data[i];
        *copy = {string_copy(a, d->name), string_copy(a, d->url), string_copy(a, d->tag),
                 string_copy(a, d->checksum), {}, d->line, d->gitea};
        if (d->via.count) copy->via = {arena_new_array<String>(a, d->via.count), d->via.count, d->via.count};
        for (s64 k = 0; k < d->via.count; k++) copy->via.data[k] = string_copy(a, d->via.data[k]);
    }
    return to;
}

// Finds `project`'s cache (Project.cache, or cache_failure saying why
// there's none), into the arena, when its lock has dependencies and it
// isn't known yet: `given` when not empty (Load_Options.cache), else
// cache_directory()'s, which reads the environment, in `scratch`. Found
// whether or not the program imports a locked module, and never an error
// here: a program that imports none builds with no cache at all.
static void project_find_cache(Arena *a, Arena *scratch, Project *project, String given) {
    if (!project->dependencies.count || project->cache.count || project->cache_failure.count) return;
    if (given.count) {
        project->cache = string_copy(a, given);
        return;
    }
    String directory = {}, why = {};
    if (cache_directory(scratch, &directory, &why)) {
        project->cache = string_copy(a, directory);
    } else {
        project->cache_failure = string_copy(a, why);
    }
}

Ast_File *load_program(Arena *a, Diagnostics *d, String path, String text, const Load_Options *options) {
    Load_Options none = {};
    if (!options) options = &none;
    Loading l = {};
    l.a = a;
    l.d = d;
    l.tree = arena_new<Ast_File>(a);
    l.tree->system = options->system;
    l.tree->editor = options->editor;
    l.tree->preload_scope = -1;
    // Scope 0, the program's, which the main file and the further files are in.
    new_scope(&l, str("program"), IMPORTER_PROGRAM);
    l.arena = arena_make();
    l.directory = os_current_directory(&l.arena);
    Module_Places own_places = {};
    l.places = options->modules;
    if (!l.places) {
        own_places = module_places(&l.arena);
        l.places = &own_places;
    }

    // The files given with their texts are keyed once, from the same
    // directory as every file, before any file is read.
    l.substitute = options->stdin_for.count > 0;
    l.stdin_key = l.substitute ? file_key(&l.arena, l.directory, options->stdin_for) : File_Key{};
    l.stdin_text = options->stdin_text;
    Array<String> overlay_paths = options->overlay_paths;
    for (s64 i = 0; i < overlay_paths.count; i++) {
        array_add(&l.overlay_keys, file_key(&l.arena, l.directory, overlay_paths[i]));
    }
    l.overlay_texts = options->overlay_texts;
    l.not_taken_loads = options->not_taken_loads;

    // The Compiler module's module.rig, known by its key as any file is, so
    // that reaching it by #import, or by a #load of any spelling of its
    // path, makes the program a build program unless it declares main
    // (ast_is_build_program, spec 7.9). The main file may be that file
    // itself: rig check modules/Compiler/module.rig.
    String compiler = module_lookup(&l.arena, l.places, str("Compiler"));
    l.has_compiler = compiler.count > 0;
    l.compiler_key = l.has_compiler ? file_key(&l.arena, l.directory, compiler) : File_Key{};

    // The main file first, known before its #loads are followed, so a file
    // that loads it back loads nothing: by its id, or, when it isn't there
    // (rig check --stdin), by its path. When it's a file given with its
    // text, that text is its text, as for any file the program loads.
    File_Key main_key = file_key(&l.arena, l.directory, path);
    substitute_text(&l, main_key, &text);
    s32 main_file = add_file(&l, path, text, main_key, nullptr, 0);

    // The project, the one given (a workspace's, its build program's) or
    // the one the main file's path finds, its lock read. A lock that can't
    // be read, or isn't right, stops the loading as a missing Preload does,
    // the tree's load_failure saying why.
    bool project_read = true;
    if (options->project) {
        l.project = project_copy(a, options->project);
    } else {
        String why = {};
        project_read = project_find(a, path, &l.project, &why);
        if (!project_read) l.tree->load_failure = why;
    }
    // The cache, found once, before the driver is given the project for a
    // workspace, which then uses this one.
    if (project_read) project_find_cache(a, &l.arena, &l.project, options->cache);
    if (options->project_found) *options->project_found = l.project;
    // Each library's own lock, read once, in the loading arena, which every
    // ask of this loading's is in (lock_import_allowed); the copy given to
    // the caller above has none, as the arena is freed.
    if (l.project.dependencies.count) {
        l.project.library_locks = arena_new_array<Library_Lock>(&l.arena, l.project.dependencies.count);
    }
    // The project's own module's module.rig, known by its key, as for any
    // file, so a #load of it, however spelled, is an #import of the module.
    // Not Preload, which is always rig's own (module_find).
    l.has_own_module = l.project.own_module.count > 0 && !string_eq(l.project.own_module, str("Preload"));
    if (l.has_own_module) {
        String own = path_join(&l.arena, l.project.directory, str("module.rig"));
        l.own_module_key = file_key(&l.arena, l.directory, own);
    }

    // Preload right after the main file (load.h), so it's file 1, read
    // before the further files and the main file's #loads, and placed
    // first in load order by the walk. When it can't be found or read,
    // nothing more is read and nothing parsed: no error of the program's
    // means anything without it, and the tree's load_failure says why.
    s32 preload = -1;
    if (project_read && (options->no_preload || add_preload(&l, &preload))) {
        // A workspace's further files (spec 7.9), with the texts the caller
        // read, added right after the main file and Preload, so they're
        // walked before the files the main file's #loads add, as if it
        // #loaded each first. Each is known by its key as any file is: one
        // named twice, the main file or Preload's module.rig again, is added
        // once, and a file one of them #loads that was added already loads
        // nothing. The Compiler module's file among them is reached at its
        // own 1:1, as the main file is. further_files counts Preload too.
        Array<String> more_files = options->more_files, more_texts = options->more_texts;
        for (s64 k = 0; k < more_files.count; k++) {
            File_Key key = file_key(&l.arena, l.directory, more_files[k]);
            if (table_get(seen_table(&l.seen, key), key.bytes)) continue;
            add_file(&l, more_files[k], more_texts[k], key, nullptr, 0);
        }
        s32 further_files = (s32)(d->files.count - main_file - 1);
        l.first_own = main_file;
        l.end_own = (s32)d->files.count;

        // Every file outside every #if first, then the #ifs, decided in
        // load order, which may read more (load.h).
        l.next = main_file;
        read_queued(&l);
        walk_in_load_order(&l, preload, main_file, further_files);
    }

    table_free(&l.seen.ids);
    table_free(&l.seen.paths);
    array_free(&l.items);
    array_free(&l.scope_library);
    array_free(&l.overlay_keys);
    arena_free(&l.arena);
    if (options->stdin_for_reached) *options->stdin_for_reached = l.reached;
    if (options->stdin_for_not_taken) *options->stdin_for_not_taken = l.not_taken;
    if (options->stdin_for_undecided) *options->stdin_for_undecided = l.undecided;
    return l.tree;
}
