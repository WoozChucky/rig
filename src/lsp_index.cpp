// lsp_index.cpp: rig lsp-check's index read into memory (see lsp_index.h).
//
// The reader goes over the tree once, a section at a time, checking each
// entry as it copies it. An entry names entries of other sections (a
// reference its declaration, a declaration its scope), some of which come
// later in the text, so each section's length is taken from the tree first:
// an id is checked against the count of the section it names before that
// section is read.

#include "lsp_index.h"

// Where an entry is, for a refusal's message: section[i], or
// section[i].list[k] for an item of a list inside it; the section alone
// when i is negative.
struct Decode_Place {
    const char *section;
    s64 i;
    const char *list;
    s64 k;
};

struct Decoder {
    Lsp_Index *x;
    Arena *why_arena;
    String why;  // the first thing wrong, once it's found
    // How many entries the sections that others name hold.
    s64 files, modules, declarations, scopes;
};

// Says what's wrong, `said` after where it is ("files[0]" ".path must be a
// string"): false, for the caller to return.
static bool decode_refuse(Decoder *r, Decode_Place p, String said) {
    String where = str(p.section);
    if (p.i >= 0) where = string_printf(r->why_arena, "%s[%lld]", p.section, (long long)p.i);
    if (p.list) where = string_printf(r->why_arena, STR_FMT ".%s[%lld]", STR_ARG(where), p.list, (long long)p.k);
    r->why = string_printf(r->why_arena, STR_FMT STR_FMT, STR_ARG(where), STR_ARG(said));
    return false;
}

// A copy of `s` in the index's arena.
static String decode_copy(Decoder *r, String s) {
    return s.count ? string_copy(&r->x->arena, s) : String{};
}

// The section `name` of the index `j`: a list, or null when the index
// leaves it out, which reads as an empty one. False when it's there but
// isn't a list.
static bool decode_section(Decoder *r, const Json *j, const char *name, const Json **list) {
    *list = json_get(j, name);
    if (!*list || (*list)->kind == JSON_ARRAY) return true;
    return decode_refuse(r, {name, -1, nullptr, 0}, str(" must be a list"));
}

// The count of a section, which may be left out.
static s64 decode_count(const Json *list) {
    return list ? list->count : 0;
}

// A slice of `count` entries in the index's arena, zeroed.
template<typename T>
static Lsp_Slice<T> decode_slice(Decoder *r, s64 count) {
    Lsp_Slice<T> slice = {};
    if (count <= 0) return slice;
    slice.data = arena_new_array<T>(&r->x->arena, count);
    slice.count = count;
    return slice;
}

// Whether `j` is a whole number from `low` to `high`, into *out.
static bool decode_number(const Json *j, s64 low, s64 high, s64 *out) {
    return json_s64(j, out) && *out >= low && *out <= high;
}

// The largest offset (or length) an entry may have: 2^48, far past any
// file's end, yet small enough that an offset plus a length, or an offset
// moved through edits (lsp_edits_map), can't overflow an s64.
const s64 DECODE_FAR = (s64)1 << 48;

// Whether `j` is a hash as the index writes it, 16 hex digits, into *out.
static bool decode_hash_of(const Json *j, u64 *out) {
    String text = {};
    if (!json_string(j, &text) || text.count != 16) return false;
    u64 hash = 0;
    for (s64 i = 0; i < 16; i++) {
        u8 c = text.data[i];
        u64 digit = 0;
        if (c >= '0' && c <= '9') {
            digit = (u64)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (u64)(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = (u64)(c - 'A' + 10);
        } else {
            return false;
        }
        hash = hash << 4 | digit;
    }
    *out = hash;
    return true;
}

// Whether `j` is a range, [start, end] with 0 <= start <= end <= 2^48.
static bool decode_range_of(const Json *j, s64 *start, s64 *end) {
    if (!j || j->kind != JSON_ARRAY || j->count != 2) return false;
    return decode_number(j->items[0], 0, DECODE_FAR, start) && decode_number(j->items[1], *start, DECODE_FAR, end);
}

// The fields of an entry that is an object, each by its key: `required`
// says whether it may be left out, which leaves *out as the caller set it.

static bool decode_object(Decoder *r, Decode_Place p, const Json *e) {
    if (e->kind == JSON_OBJECT) return true;
    return decode_refuse(r, p, str(" must be an object"));
}

static bool decode_string(Decoder *r, Decode_Place p, const Json *e, const char *key, bool required, String *out) {
    const Json *v = json_get(e, key);
    if (!v && !required) return true;
    String text = {};
    if (!json_string(v, &text)) return decode_refuse(r, p, string_printf(r->why_arena, ".%s must be a string", key));
    *out = decode_copy(r, text);
    return true;
}

static bool decode_bool(Decoder *r, Decode_Place p, const Json *e, const char *key, bool required, bool *out) {
    const Json *v = json_get(e, key);
    if (!v && !required) return true;
    if (json_bool(v, out)) return true;
    return decode_refuse(r, p, string_printf(r->why_arena, ".%s must be true or false", key));
}

static bool decode_offset(Decoder *r, Decode_Place p, const Json *e, const char *key, bool required, s64 *out) {
    const Json *v = json_get(e, key);
    if (!v && !required) return true;
    if (decode_number(v, 0, DECODE_FAR, out)) return true;
    return decode_refuse(r, p, string_printf(r->why_arena, ".%s must be a whole number from 0 to 2^48", key));
}

static bool decode_hash(Decoder *r, Decode_Place p, const Json *e, const char *key, u64 *out) {
    if (decode_hash_of(json_get(e, key), out)) return true;
    return decode_refuse(r, p, string_printf(r->why_arena, ".%s must be 16 hex digits", key));
}

static bool decode_range(Decoder *r, Decode_Place p, const Json *e, const char *key, bool required, s64 *start,
                         s64 *end) {
    const Json *v = json_get(e, key);
    if (!v && !required) return true;
    if (decode_range_of(v, start, end)) return true;
    return decode_refuse(r, p,
                         string_printf(r->why_arena, ".%s must be [start, end], 0 <= start <= end <= 2^48", key));
}

// An id of one of the `count` entries `things` names ("files"), or with
// `none` -1 too.
static bool decode_id(Decoder *r, Decode_Place p, const Json *e, const char *key, bool required, s64 count,
                      const char *things, bool none, s32 *out) {
    const Json *v = json_get(e, key);
    if (!v && !required) return true;
    s64 id = 0;
    if (decode_number(v, none ? -1 : 0, count - 1, &id)) {
        *out = (s32)id;
        return true;
    }
    return decode_refuse(r, p, string_printf(r->why_arena, ".%s must name one of the %lld %s%s", key,
                                             (long long)count, things, none ? " or -1" : ""));
}

// A list of ids of the `count` entries `things` names (a module's imports,
// a struct's members), each said as `thing`.
static bool decode_ids(Decoder *r, Decode_Place p, const Json *e, const char *key, s64 count, const char *thing,
                       Lsp_Slice<s32> *out) {
    const Json *v = json_get(e, key);
    if (!v) return true;
    if (v->kind != JSON_ARRAY) return decode_refuse(r, p, string_printf(r->why_arena, ".%s must be a list", key));
    *out = decode_slice<s32>(r, v->count);
    for (s64 k = 0; k < v->count; k++) {
        Decode_Place at = {p.section, p.i, key, k};
        s64 id = 0;
        if (!json_s64(v->items[k], &id)) return decode_refuse(r, at, str(" must be a whole number"));
        if (id < 0 || id >= count) {
            return decode_refuse(r, at, string_printf(r->why_arena, " names %s %lld of %lld", thing, (long long)id,
                                                      (long long)count));
        }
        (*out)[k] = (s32)id;
    }
    return true;
}

// The entries that are lists of numbers ([file, at, length, declaration]):
// whether items [from, from + count) of `e`, a list, are whole numbers,
// into out[0..count).
static bool decode_numbers(const Json *e, s64 from, s64 count, s64 *out) {
    if (e->kind != JSON_ARRAY || e->count < from + count) return false;
    for (s64 k = 0; k < count; k++) {
        if (!json_s64(e->items[from + k], &out[k])) return false;
    }
    return true;
}

// Whether a list entry's [at, at + length) is a range from 0 to 2^48.
static bool decode_span(s64 at, s64 length) {
    return at >= 0 && at <= DECODE_FAR && length >= 0 && length <= DECODE_FAR - at;
}

// An id a list entry holds, of one of the `count` entries `thing` names,
// or with `none` -1 too.
static bool decode_names(Decoder *r, Decode_Place p, s64 id, s64 count, const char *thing, bool none, s32 *out) {
    if ((none && id == -1) || (id >= 0 && id < count)) {
        *out = (s32)id;
        return true;
    }
    return decode_refuse(r, p, string_printf(r->why_arena, " names %s %lld of %lld", thing, (long long)id,
                                             (long long)count));
}

// ---------------------------------------------------------------------------
// The sections

static bool decode_read_files(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->files = decode_slice<Lsp_Index_File>(r, decode_count(list));
    for (s64 i = 0; i < x->files.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"files", i, nullptr, 0};
        Lsp_Index_File *f = &x->files[i];
        f->module = -1;
        if (!decode_object(r, p, e) || !decode_string(r, p, e, "path", true, &f->path) ||
            !decode_bool(r, p, e, "project", true, &f->project) || !decode_bool(r, p, e, "made", false, &f->made) ||
            !decode_hash(r, p, e, "hash", &f->hash) ||
            !decode_id(r, p, e, "module", false, r->modules, "modules", false, &f->module) ||
            !decode_ids(r, p, e, "imports", r->modules, "module", &f->imports)) {
            return false;
        }
        f->key = os_fold_case(&x->arena, f->path);
    }
    return true;
}

static bool decode_read_modules(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->modules = decode_slice<Lsp_Index_Module>(r, decode_count(list));
    for (s64 i = 0; i < x->modules.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"modules", i, nullptr, 0};
        Lsp_Index_Module *m = &x->modules[i];
        if (!decode_object(r, p, e) || !decode_string(r, p, e, "name", true, &m->name) ||
            !decode_id(r, p, e, "file", true, r->files, "files", true, &m->file) ||
            !decode_ids(r, p, e, "imports", r->modules, "module", &m->imports)) {
            return false;
        }
    }
    return true;
}

// A diagnostic's related lines: each a message, and the place it names
// when it names one.
static bool decode_read_related(Decoder *r, Decode_Place p, const Json *e, Lsp_Index_Diagnostic *d) {
    const Json *list = json_get(e, "related");
    if (!list) return true;
    if (list->kind != JSON_ARRAY) return decode_refuse(r, p, str(".related must be a list"));
    d->related = decode_slice<Lsp_Index_Related>(r, list->count);
    for (s64 k = 0; k < list->count; k++) {
        const Json *line = list->items[k];
        Decode_Place at = {p.section, p.i, "related", k};
        Lsp_Index_Related *related = &d->related[k];
        related->file = -1;
        related->at = -1;
        if (!decode_object(r, at, line) || !decode_string(r, at, line, "message", true, &related->message) ||
            !decode_id(r, at, line, "file", false, r->files, "files", false, &related->file) ||
            !decode_offset(r, at, line, "at", related->file >= 0, &related->at)) {
            return false;
        }
        if (related->file < 0 && related->at >= 0) return decode_refuse(r, at, str(" has an 'at' but no 'file'"));
    }
    return true;
}

static bool decode_read_diagnostics(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->diagnostics = decode_slice<Lsp_Index_Diagnostic>(r, decode_count(list));
    for (s64 i = 0; i < x->diagnostics.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"diagnostics", i, nullptr, 0};
        Lsp_Index_Diagnostic *d = &x->diagnostics[i];
        d->file = -1;
        d->start = d->end = -1;
        if (!decode_object(r, p, e) || !decode_id(r, p, e, "file", false, r->files, "files", false, &d->file) ||
            !decode_range(r, p, e, "range", false, &d->start, &d->end)) {
            return false;
        }
        if ((d->file >= 0) != (d->start >= 0)) {
            return decode_refuse(r, p, str(" must have both a file and a range, or neither"));
        }
        if (!decode_string(r, p, e, "message", true, &d->message) || !decode_read_related(r, p, e, d)) return false;
    }
    return true;
}

// The words of Lsp_Declaration_Kind, in its order: names_kind's.
static const char *const DECODE_KINDS[] = {"procedure", "struct", "union", "enum",      "enum member", "field",
                                           "constant",  "global", "local", "parameter", "module",      "library"};

static bool decode_kind(Decoder *r, Decode_Place p, const Json *e, Lsp_Declaration_Kind *out) {
    String word = {};
    if (!json_string(json_get(e, "kind"), &word)) return decode_refuse(r, p, str(".kind must be a string"));
    for (s64 k = 0; k < (s64)(sizeof DECODE_KINDS / sizeof DECODE_KINDS[0]); k++) {
        if (string_eq(word, str(DECODE_KINDS[k]))) {
            *out = (Lsp_Declaration_Kind)k;
            return true;
        }
    }
    return decode_refuse(r, p, string_printf(r->why_arena, ".kind '" STR_FMT "' isn't one rig lsp-check writes",
                                             STR_ARG(word)));
}

static bool decode_visibility(Decoder *r, Decode_Place p, const Json *e, Lsp_Visibility *out) {
    const Json *v = json_get(e, "visibility");
    *out = LSP_VISIBILITY_NONE;
    if (!v) return true;
    String word = {};
    if (!json_string(v, &word)) return decode_refuse(r, p, str(".visibility must be a string"));
    if (string_eq(word, str("export"))) {
        *out = LSP_VISIBILITY_EXPORT;
    } else if (string_eq(word, str("module"))) {
        *out = LSP_VISIBILITY_MODULE;
    } else if (string_eq(word, str("file"))) {
        *out = LSP_VISIBILITY_FILE;
    } else {
        return decode_refuse(r, p,
                             string_printf(r->why_arena, ".visibility '" STR_FMT "' isn't one rig lsp-check writes",
                                           STR_ARG(word)));
    }
    return true;
}

// A procedure's parameters' display texts.
static bool decode_parameters(Decoder *r, Decode_Place p, const Json *e, Lsp_Slice<String> *out) {
    const Json *list = json_get(e, "parameters");
    if (!list) return true;
    if (list->kind != JSON_ARRAY) return decode_refuse(r, p, str(".parameters must be a list"));
    *out = decode_slice<String>(r, list->count);
    for (s64 k = 0; k < list->count; k++) {
        String text = {};
        if (!json_string(list->items[k], &text)) {
            return decode_refuse(r, {p.section, p.i, "parameters", k}, str(" must be a string"));
        }
        (*out)[k] = decode_copy(r, text);
    }
    return true;
}

// A procedure's parameters' types: one for each of its parameters, the
// declaration of each or -1.
static bool decode_parameter_types(Decoder *r, Decode_Place p, const Json *e, Lsp_Index_Declaration *d) {
    const Json *list = json_get(e, "parameter_types");
    if (!list) return true;
    if (list->kind != JSON_ARRAY) return decode_refuse(r, p, str(".parameter_types must be a list"));
    if (list->count != d->parameters.count) {
        return decode_refuse(r, p, str(".parameter_types must have one per parameter"));
    }
    d->parameter_types = decode_slice<s32>(r, list->count);
    for (s64 k = 0; k < list->count; k++) {
        Decode_Place at = {p.section, p.i, "parameter_types", k};
        s64 id = 0;
        if (!json_s64(list->items[k], &id)) return decode_refuse(r, at, str(" must be a whole number"));
        if (!decode_names(r, at, id, r->declarations, "declaration", true, &d->parameter_types[k])) return false;
    }
    return true;
}

static bool decode_read_declarations(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->declarations = decode_slice<Lsp_Index_Declaration>(r, decode_count(list));
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"declarations", i, nullptr, 0};
        Lsp_Index_Declaration *d = &x->declarations[i];
        d->scope = -1;
        d->comment_start = d->comment_end = -1;
        d->type_declaration = -1;
        d->result_declaration = -1;
        if (!decode_object(r, p, e) || !decode_string(r, p, e, "name", true, &d->name) ||
            !decode_kind(r, p, e, &d->kind) ||
            !decode_id(r, p, e, "file", true, r->files, "files", false, &d->file) ||
            !decode_offset(r, p, e, "at", true, &d->at) || !decode_range(r, p, e, "range", true, &d->start, &d->end) ||
            !decode_id(r, p, e, "scope", false, r->scopes, "scopes", false, &d->scope) ||
            !decode_visibility(r, p, e, &d->visibility) || !decode_string(r, p, e, "display", true, &d->display) ||
            !decode_range(r, p, e, "comment", false, &d->comment_start, &d->comment_end) ||
            !decode_id(r, p, e, "type_declaration", false, r->declarations, "declarations", false,
                       &d->type_declaration) ||
            !decode_string(r, p, e, "inferred", false, &d->inferred) ||
            !decode_ids(r, p, e, "members", r->declarations, "declaration", &d->members) ||
            !decode_parameters(r, p, e, &d->parameters) || !decode_bool(r, p, e, "using", false, &d->is_using) ||
            !decode_string(r, p, e, "result", false, &d->result) ||
            !decode_id(r, p, e, "result_declaration", false, r->declarations, "declarations", false,
                       &d->result_declaration) ||
            !decode_parameter_types(r, p, e, d)) {
            return false;
        }
    }
    return true;
}

static bool decode_read_references(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->references = decode_slice<Lsp_Index_Reference>(r, decode_count(list));
    for (s64 i = 0; i < x->references.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"references", i, nullptr, 0};
        Lsp_Index_Reference *ref = &x->references[i];
        // [file, at, length, declaration], then its flags when they aren't 0.
        s64 n[5] = {};
        bool flags = e->kind == JSON_ARRAY && e->count == 5;
        if (!decode_numbers(e, 0, flags ? 5 : 4, n) || e->count > 5 || n[4] < 0 || n[4] > INT32_MAX) {
            return decode_refuse(r, p, str(" must be [file, at, length, declaration(, flags)]"));
        }
        if (!decode_span(n[1], n[2])) return decode_refuse(r, p, str(" must have 0 <= at <= at + length <= 2^48"));
        if (!decode_names(r, p, n[0], r->files, "file", false, &ref->file) ||
            !decode_names(r, p, n[3], r->declarations, "declaration", false, &ref->declaration)) {
            return false;
        }
        ref->at = n[1];
        ref->length = n[2];
        ref->flags = (s32)n[4];
    }
    return true;
}

static bool decode_read_strings(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->strings = decode_slice<Lsp_Index_String>(r, decode_count(list));
    for (s64 i = 0; i < x->strings.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"strings", i, nullptr, 0};
        Lsp_Index_String *s = &x->strings[i];
        s64 n[4] = {};
        if (!decode_numbers(e, 0, 4, n) || e->count != 4) {
            return decode_refuse(r, p, str(" must be [file, at, length, target]"));
        }
        if (!decode_span(n[1], n[2])) return decode_refuse(r, p, str(" must have 0 <= at <= at + length <= 2^48"));
        if (!decode_names(r, p, n[0], r->files, "file", false, &s->file) ||
            !decode_names(r, p, n[3], r->files, "file", false, &s->target)) {
            return false;
        }
        s->at = n[1];
        s->length = n[2];
    }
    return true;
}

// A scope's names: each [declaration, from].
static bool decode_scope_names(Decoder *r, Decode_Place p, const Json *e, Lsp_Index_Scope *scope) {
    const Json *list = json_get(e, "names");
    if (!list || list->kind != JSON_ARRAY) return decode_refuse(r, p, str(".names must be a list"));
    scope->names = decode_slice<Lsp_Index_Scope_Name>(r, list->count);
    for (s64 k = 0; k < list->count; k++) {
        Decode_Place at = {p.section, p.i, "names", k};
        s64 n[2] = {};
        if (!decode_numbers(list->items[k], 0, 2, n) || list->items[k]->count != 2 || n[1] < 0 ||
            n[1] > DECODE_FAR) {
            return decode_refuse(r, at, str(" must be [declaration, from]"));
        }
        if (!decode_names(r, at, n[0], r->declarations, "declaration", false, &scope->names[k].declaration)) {
            return false;
        }
        scope->names[k].from = n[1];
    }
    return true;
}

// A scope's implicit names: each [name, type, declaration], the
// declaration -1 for none.
static bool decode_scope_implicit(Decoder *r, Decode_Place p, const Json *e, Lsp_Index_Scope *scope) {
    const Json *list = json_get(e, "implicit");
    if (!list) return true;
    if (list->kind != JSON_ARRAY) return decode_refuse(r, p, str(".implicit must be a list"));
    scope->implicit = decode_slice<Lsp_Index_Implicit>(r, list->count);
    for (s64 k = 0; k < list->count; k++) {
        const Json *item = list->items[k];
        Decode_Place at = {p.section, p.i, "implicit", k};
        Lsp_Index_Implicit *implicit = &scope->implicit[k];
        String name = {}, type = {};
        s64 declaration = 0;
        if (item->kind != JSON_ARRAY || item->count != 3 || !json_string(item->items[0], &name) ||
            !json_string(item->items[1], &type) || !json_s64(item->items[2], &declaration)) {
            return decode_refuse(r, at, str(" must be [name, type, declaration]"));
        }
        if (!decode_names(r, at, declaration, r->declarations, "declaration", true, &implicit->declaration)) {
            return false;
        }
        implicit->name = decode_copy(r, name);
        implicit->type = decode_copy(r, type);
    }
    return true;
}

static bool decode_read_scopes(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->scopes = decode_slice<Lsp_Index_Scope>(r, decode_count(list));
    for (s64 i = 0; i < x->scopes.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"scopes", i, nullptr, 0};
        Lsp_Index_Scope *scope = &x->scopes[i];
        if (!decode_object(r, p, e) || !decode_id(r, p, e, "file", true, r->files, "files", false, &scope->file) ||
            !decode_range(r, p, e, "range", true, &scope->start, &scope->end)) {
            return false;
        }
        // Only an earlier scope can hold it, so a walk up the parents ends.
        s64 parent = 0;
        if (!decode_number(json_get(e, "parent"), -1, i - 1, &parent)) {
            return decode_refuse(r, p, str(".parent must be an earlier scope or -1"));
        }
        scope->parent = (s32)parent;
        if (!decode_scope_names(r, p, e, scope) || !decode_scope_implicit(r, p, e, scope)) return false;
    }
    return true;
}

static bool decode_read_types(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->types = decode_slice<Lsp_Index_Type>(r, decode_count(list));
    for (s64 i = 0; i < x->types.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"types", i, nullptr, 0};
        Lsp_Index_Type *t = &x->types[i];
        // [file, start, end, type], then its declaration when it has one.
        s64 n[3] = {}, declaration = -1;
        String type = {};
        bool shaped = decode_numbers(e, 0, 3, n) && (e->count == 4 || e->count == 5) &&
                      json_string(e->items[3], &type) && (e->count == 4 || json_s64(e->items[4], &declaration));
        if (!shaped) return decode_refuse(r, p, str(" must be [file, start, end, type(, declaration)]"));
        if (n[1] < 0 || n[2] < n[1] || n[2] > DECODE_FAR) {
            return decode_refuse(r, p, str(" must have 0 <= start <= end <= 2^48"));
        }
        if (!decode_names(r, p, n[0], r->files, "file", false, &t->file)) return false;
        t->declaration = -1;
        if (e->count == 5 && !decode_names(r, p, declaration, r->declarations, "declaration", false, &t->declaration)) {
            return false;
        }
        t->start = n[1];
        t->end = n[2];
        t->type = decode_copy(r, type);
    }
    return true;
}

// A call's arguments: each [start, end, parameter], parameter -1 past the
// fixed parameters, else one of the parameters of the procedure called,
// which is read already.
static bool decode_arguments(Decoder *r, Decode_Place p, const Json *list, Lsp_Index_Call *call) {
    call->arguments = decode_slice<Lsp_Index_Argument>(r, list->count);
    s64 parameters = r->x->declarations[call->procedure].parameters.count;
    for (s64 k = 0; k < list->count; k++) {
        Decode_Place at = {p.section, p.i, "arguments", k};
        s64 n[3] = {};
        if (!decode_numbers(list->items[k], 0, 3, n) || list->items[k]->count != 3 || n[0] < 0 || n[1] < n[0] ||
            n[1] > DECODE_FAR || n[2] < -1) {
            return decode_refuse(r, at, str(" must be [start, end, parameter]"));
        }
        if (n[2] >= parameters) {
            return decode_refuse(r, at, string_printf(r->why_arena, " names parameter %lld of %lld", (long long)n[2],
                                                      (long long)parameters));
        }
        call->arguments[k] = {n[0], n[1], (s32)n[2]};
    }
    return true;
}

static bool decode_read_calls(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->calls = decode_slice<Lsp_Index_Call>(r, decode_count(list));
    for (s64 i = 0; i < x->calls.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"calls", i, nullptr, 0};
        Lsp_Index_Call *call = &x->calls[i];
        s64 n[4] = {};
        if (!decode_numbers(e, 0, 4, n) || e->count != 5 || e->items[4]->kind != JSON_ARRAY) {
            return decode_refuse(r, p, str(" must be [file, open_paren, end, procedure, arguments]"));
        }
        if (n[1] < 0 || n[2] < n[1] || n[2] > DECODE_FAR) {
            return decode_refuse(r, p, str(" must have 0 <= open_paren <= end <= 2^48"));
        }
        if (!decode_names(r, p, n[0], r->files, "file", false, &call->file) ||
            !decode_names(r, p, n[3], r->declarations, "declaration", false, &call->procedure) ||
            !decode_arguments(r, p, e->items[4], call)) {
            return false;
        }
        call->open_paren = n[1];
        call->end = n[2];
    }
    return true;
}

static bool decode_read_unchecked(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->unchecked = decode_slice<Lsp_Index_Unchecked>(r, decode_count(list));
    for (s64 i = 0; i < x->unchecked.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"unchecked", i, nullptr, 0};
        Lsp_Index_Unchecked *u = &x->unchecked[i];
        if (!decode_object(r, p, e) || !decode_id(r, p, e, "file", true, r->files, "files", false, &u->file) ||
            !decode_range(r, p, e, "range", true, &u->start, &u->end)) {
            return false;
        }
        String why = {};
        json_string(json_get(e, "why"), &why);
        if (!string_eq(why, str("if")) && !string_eq(why, str("generic"))) {
            return decode_refuse(r, p, str(".why must be \"if\" or \"generic\""));
        }
        u->generic = string_eq(why, str("generic"));
    }
    return true;
}

static bool decode_read_unchecked_files(Decoder *r, const Json *list) {
    Lsp_Index *x = r->x;
    x->unchecked_files = decode_slice<Lsp_Index_Unchecked_File>(r, decode_count(list));
    for (s64 i = 0; i < x->unchecked_files.count; i++) {
        const Json *e = list->items[i];
        Decode_Place p = {"unchecked_files", i, nullptr, 0};
        Lsp_Index_Unchecked_File *f = &x->unchecked_files[i];
        if (!decode_object(r, p, e) || !decode_string(r, p, e, "path", true, &f->path) ||
            !decode_hash(r, p, e, "hash", &f->hash)) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// The index

// Room for the index's strings and small lists: past it, a block of its
// own. Smaller than an arena's default, since a workspace keeps an index for
// each of its programs, most of them small, and the last block's room is
// lost.
const u64 DECODE_BLOCK = 16 * 1024;

bool lsp_index_read(Arena *why_arena, const Json *j, Lsp_Index **out, String *why) {
    *out = nullptr;
    Lsp_Index *x = (Lsp_Index *)heap_realloc(nullptr, sizeof(Lsp_Index));
    *x = {};
    x->arena = arena_make(DECODE_BLOCK);
    x->loaded = true;
    x->preload = -1;
    Decoder r = {};
    r.x = x;
    r.why_arena = why_arena;

    const Json *files = nullptr, *modules = nullptr, *diagnostics = nullptr, *declarations = nullptr,
               *references = nullptr, *strings = nullptr, *scopes = nullptr, *types = nullptr, *calls = nullptr,
               *unchecked = nullptr, *unchecked_files = nullptr;
    bool ok = decode_section(&r, j, "files", &files) && decode_section(&r, j, "modules", &modules) &&
              decode_section(&r, j, "diagnostics", &diagnostics) &&
              decode_section(&r, j, "declarations", &declarations) &&
              decode_section(&r, j, "references", &references) && decode_section(&r, j, "strings", &strings) &&
              decode_section(&r, j, "scopes", &scopes) && decode_section(&r, j, "types", &types) &&
              decode_section(&r, j, "calls", &calls) && decode_section(&r, j, "unchecked", &unchecked) &&
              decode_section(&r, j, "unchecked_files", &unchecked_files);
    // An id is an s32 (lsp_index.h): no section can hold more entries than
    // that, each a Json node of 48 bytes in memory.
    r.files = decode_count(files);
    r.modules = decode_count(modules);
    r.declarations = decode_count(declarations);
    r.scopes = decode_count(scopes);
    const Json *loaded = json_get(j, "loaded"), *preload = json_get(j, "preload");
    if (ok && loaded && !json_bool(loaded, &x->loaded)) {
        ok = decode_refuse(&r, {"loaded", -1, nullptr, 0}, str(" must be true or false"));
    }
    s64 module = -1;
    if (ok && preload) {
        if (decode_number(preload, -1, r.modules - 1, &module)) {
            x->preload = (s32)module;
        } else {
            String said = string_printf(why_arena, " must name one of the %lld modules or -1", (long long)r.modules);
            ok = decode_refuse(&r, {"preload", -1, nullptr, 0}, said);
        }
    }
    ok = ok && decode_read_files(&r, files) && decode_read_modules(&r, modules) &&
         decode_read_diagnostics(&r, diagnostics) && decode_read_declarations(&r, declarations) &&
         decode_read_references(&r, references) && decode_read_strings(&r, strings) && decode_read_scopes(&r, scopes) &&
         decode_read_types(&r, types) && decode_read_calls(&r, calls) && decode_read_unchecked(&r, unchecked) &&
         decode_read_unchecked_files(&r, unchecked_files);
    if (!ok) {
        *why = r.why;
        lsp_index_free(x);
        return false;
    }
    *out = x;
    return true;
}

void lsp_index_free(Lsp_Index *x) {
    if (!x) return;
    arena_free(&x->arena);
    free(x);
}

s32 lsp_index_file(const Lsp_Index *x, String key) {
    for (s64 i = 0; i < x->files.count; i++) {
        if (string_eq(x->files[i].key, key)) return (s32)i;
    }
    return -1;
}
