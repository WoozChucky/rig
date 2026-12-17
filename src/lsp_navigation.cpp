// lsp_navigation.cpp: what rig lsp's questions about the code read in one
// program's index (see lsp_navigation.h).

#include "lsp_navigation.h"

// ---------------------------------------------------------------------------
// What an index has at a place

// A name (a reference or a declaration's own) of file `file` that holds
// `offset` (start <= offset < end), or, with `at_end`, that ends at it. A
// reference first: no declaration's name is a reference too.
static bool lsp_name_at(const Lsp_Index *x, s32 file, s64 offset, bool at_end, Lsp_Hit *out) {
    for (s64 i = 0; i < x->references.count; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (r->file != file) continue;
        s64 end = r->at + r->length;
        if (at_end ? end == offset : (r->at <= offset && offset < end)) {
            *out = {LSP_HIT_REFERENCE, (s32)i, r->declaration, r->at, end};
            return true;
        }
    }
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->file != file) continue;
        s64 end = d->at + d->name.count;
        if (at_end ? end == offset : (d->at <= offset && offset < end)) {
            *out = {LSP_HIT_DECLARATION, (s32)i, (s32)i, d->at, end};
            return true;
        }
    }
    return false;
}

Lsp_Hit lsp_index_at(const Lsp_Index *x, s32 file, s64 offset, bool touching) {
    Lsp_Hit hit = {LSP_HIT_NONE, -1, -1, 0, 0};
    if (lsp_name_at(x, file, offset, false, &hit)) return hit;
    for (s64 i = 0; i < x->strings.count; i++) {
        const Lsp_Index_String *s = &x->strings[i];
        if (s->file == file && s->at <= offset && offset < s->at + s->length) {
            return {LSP_HIT_STRING, (s32)i, -1, s->at, s->at + s->length};
        }
    }
    if (touching && lsp_name_at(x, file, offset, true, &hit)) return hit;
    // The smallest expression around the offset: types' ranges nest (a
    // member of a call's result inside the member), so the innermost is
    // the one the place is on. Of two the same size, the first.
    for (s64 i = 0; i < x->types.count; i++) {
        const Lsp_Index_Type *t = &x->types[i];
        if (t->file != file || offset < t->start || offset >= t->end) continue;
        if (hit.kind == LSP_HIT_TYPE && t->end - t->start >= hit.end - hit.start) continue;
        hit = {LSP_HIT_TYPE, (s32)i, t->declaration, t->start, t->end};
    }
    return hit;
}

bool lsp_unchecked_at(const Lsp_Index *x, s32 file, s64 offset) {
    for (s64 i = 0; i < x->unchecked.count; i++) {
        const Lsp_Index_Unchecked *u = &x->unchecked[i];
        if (!u->generic && u->file == file && u->start <= offset && offset < u->end) return true;
    }
    return false;
}

s32 lsp_declaration_named(const Lsp_Index *x, s32 file, s64 at) {
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->file == file && d->at == at) return (s32)i;
    }
    return -1;
}

s32 lsp_enum_of(const Lsp_Index *x, s32 member) {
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->kind != LSP_DECL_ENUM) continue;
        for (s64 k = 0; k < d->members.count; k++) {
            if (d->members[k] == member) return (s32)i;
        }
    }
    return -1;
}

s32 lsp_type_definition(const Lsp_Index *x, s32 declaration) {
    const Lsp_Index_Declaration *d = &x->declarations[declaration];
    switch (d->kind) {
    case LSP_DECL_STRUCT:
    case LSP_DECL_UNION:
    case LSP_DECL_ENUM: return declaration;
    case LSP_DECL_ENUM_MEMBER: return lsp_enum_of(x, declaration);
    case LSP_DECL_PROCEDURE:
    case LSP_DECL_MODULE:
    case LSP_DECL_LIBRARY: return -1;
    case LSP_DECL_FIELD:
    case LSP_DECL_CONSTANT:
    case LSP_DECL_GLOBAL:
    case LSP_DECL_LOCAL:
    case LSP_DECL_PARAMETER: return d->type_declaration;
    }
    return -1;
}

s32 lsp_module_target(const Lsp_Index *x, s32 declaration) {
    const Lsp_Index_Declaration *d = &x->declarations[declaration];
    if (d->kind != LSP_DECL_MODULE) return -1;
    for (s64 i = 0; i < x->strings.count; i++) {
        const Lsp_Index_String *s = &x->strings[i];
        if (s->file == d->file && s->at >= d->start && s->at + s->length <= d->end) return s->target;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Still there

bool lsp_edits_untouched(const Lsp_Edit *edits, s64 count, s64 start, s64 end) {
    for (s64 i = 0; i < count; i++) {
        const Lsp_Edit *e = &edits[i];
        // Replaced bytes that overlap the range's, or an insert between two
        // of its bytes. An empty range stands for the byte after it, as
        // lsp_edits_map carries it as its start: replaced, it is gone.
        s64 last = end > start ? end : start + 1;
        bool inside = e->end > e->start ? (e->start < last && e->end > start) : (start < e->start && e->start < last);
        if (inside) return false;
        // Past it (at its end or after), the edit leaves it where it is;
        // before it (ending at its start or before), it moves it.
        if (e->end <= start) {
            s64 by = e->inserted - (e->end - e->start);
            start += by;
            end += by;
        }
    }
    return true;
}

// Whether `c` is a byte of a name: an ASCII letter, digit or '_', as
// lsp_name_end has them.
static bool lsp_name_byte(u8 c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

bool lsp_whole_name(String text, s64 start, s64 end) {
    if (start < 0 || start > end || end > text.count) return false;
    if (start > 0 && lsp_name_byte(text.data[start - 1])) return false;
    if (end < text.count && lsp_name_byte(text.data[end])) return false;
    return true;
}

// An ASCII letter in lower case; any other byte as it is.
static u8 lsp_fold_byte(u8 c) {
    return c >= 'A' && c <= 'Z' ? (u8)(c - 'A' + 'a') : c;
}

bool lsp_matches(String name, String query) {
    s64 k = 0;
    for (s64 i = 0; i < name.count && k < query.count; i++) {
        if (lsp_fold_byte(name.data[i]) == lsp_fold_byte(query.data[k])) k++;
    }
    return k == query.count;
}

s32 lsp_symbol_kind(Lsp_Declaration_Kind kind) {
    switch (kind) {
    case LSP_DECL_PROCEDURE: return 12;  // Function
    case LSP_DECL_STRUCT: return 23;     // Struct
    case LSP_DECL_UNION: return 23;
    case LSP_DECL_ENUM: return 10;
    case LSP_DECL_ENUM_MEMBER: return 22;
    case LSP_DECL_FIELD: return 8;
    case LSP_DECL_CONSTANT: return 14;
    case LSP_DECL_GLOBAL: return 13;  // Variable
    case LSP_DECL_LOCAL: return 13;
    case LSP_DECL_PARAMETER: return 13;
    case LSP_DECL_MODULE: return 2;
    case LSP_DECL_LIBRARY: return 4;  // Package
    }
    return 13;
}

String lsp_hover_value(Arena *a, String code, String comment, bool markdown) {
    String value = markdown ? string_printf(a, "```rig\n" STR_FMT "\n```", STR_ARG(code)) : code;
    if (!comment.count) return string_copy(a, value);
    return string_printf(a, STR_FMT "\n\n" STR_FMT, STR_ARG(value), STR_ARG(comment));
}

// ---------------------------------------------------------------------------
// Places joined

// By key, then start, then end: 0 for two that are the same place.
// lsp_compare_strings and lsp_compare_positions are lsp_diagnostics.cpp's,
// which the unity build has before this file.
static int lsp_compare_locations(const void *a, const void *b) {
    const Lsp_Location *x = (const Lsp_Location *)a, *y = (const Lsp_Location *)b;
    int c = lsp_compare_strings(x->key, y->key);
    if (!c) c = lsp_compare_positions(x->start, y->start);
    if (!c) c = lsp_compare_positions(x->end, y->end);
    return c;
}

void lsp_locations_join(Array<Lsp_Location> *ls) {
    if (ls->count < 2) return;
    qsort(ls->data, (size_t)ls->count, sizeof(Lsp_Location), lsp_compare_locations);
    s64 kept = 1;
    for (s64 i = 1; i < ls->count; i++) {
        if (lsp_compare_locations(&(*ls)[kept - 1], &(*ls)[i]) == 0) continue;
        (*ls)[kept++] = (*ls)[i];
    }
    ls->count = kept;
}

// ---------------------------------------------------------------------------
// The answers' JSON

void lsp_write_location(Json_Writer *w, const Lsp_Location *l) {
    json_begin_object(w);
    json_write_key(w, str("uri"));
    json_write_string(w, l->uri);
    json_write_key(w, str("range"));
    lsp_write_range(w, l->start, l->end);
    json_end_object(w);
}

void lsp_write_hover(Json_Writer *w, String value, bool markdown, Lsp_Position start, Lsp_Position end) {
    json_begin_object(w);
    json_write_key(w, str("contents"));
    json_begin_object(w);
    json_write_key(w, str("kind"));
    json_write_string(w, str(markdown ? "markdown" : "plaintext"));
    json_write_key(w, str("value"));
    json_write_string(w, value);
    json_end_object(w);
    json_write_key(w, str("range"));
    lsp_write_range(w, start, end);
    json_end_object(w);
}

void lsp_write_highlights(Json_Writer *w, Array<Lsp_Location> ls) {
    json_begin_array(w);
    for (s64 i = 0; i < ls.count; i++) {
        json_begin_object(w);
        json_write_key(w, str("range"));
        lsp_write_range(w, ls[i].start, ls[i].end);
        json_end_object(w);
    }
    json_end_array(w);
}

// Writes symbol `i` as a DocumentSymbol, with its children, which
// `first_child` and `next_sibling` list (-1 ending each list).
static void lsp_write_document_symbol(Json_Writer *w, Array<Lsp_Symbol> symbols, const s32 *first_child,
                                      const s32 *next_sibling, s32 i) {
    const Lsp_Symbol *s = &symbols[i];
    json_begin_object(w);
    json_write_key(w, str("name"));
    json_write_string(w, s->name);
    json_write_key(w, str("kind"));
    json_write_s64(w, s->kind);
    json_write_key(w, str("range"));
    lsp_write_range(w, s->start, s->end);
    json_write_key(w, str("selectionRange"));
    lsp_write_range(w, s->name_start, s->name_end);
    if (first_child[i] >= 0) {
        json_write_key(w, str("children"));
        json_begin_array(w);
        for (s32 k = first_child[i]; k >= 0; k = next_sibling[k]) {
            lsp_write_document_symbol(w, symbols, first_child, next_sibling, k);
        }
        json_end_array(w);
    }
    json_end_object(w);
}

void lsp_write_document_symbols(Json_Writer *w, Array<Lsp_Symbol> symbols, bool hierarchical) {
    json_begin_array(w);
    if (hierarchical) {
        // Each symbol's children, in order: lists built from the last
        // symbol back, each put at the front of its parent's, so every
        // list is in the array's order, at a cost of one pass.
        Array<s32> links = {};
        array_reserve(&links, 2 * symbols.count);
        links.count = 2 * symbols.count;
        s32 *first_child = links.data, *next_sibling = links.data + symbols.count;
        for (s64 i = 0; i < symbols.count; i++) first_child[i] = next_sibling[i] = -1;
        s32 first_top = -1;
        for (s64 i = symbols.count - 1; i >= 0; i--) {
            s32 parent = symbols[i].parent;
            RIG_ASSERT(parent >= -1 && parent < i);
            s32 *head = parent >= 0 ? &first_child[parent] : &first_top;
            next_sibling[i] = *head;
            *head = (s32)i;
        }
        for (s32 i = first_top; i >= 0; i = next_sibling[i]) {
            lsp_write_document_symbol(w, symbols, first_child, next_sibling, i);
        }
        array_free(&links);
    } else {
        for (s64 i = 0; i < symbols.count; i++) {
            const Lsp_Symbol *s = &symbols[i];
            json_begin_object(w);
            json_write_key(w, str("name"));
            json_write_string(w, s->name);
            json_write_key(w, str("kind"));
            json_write_s64(w, s->kind);
            json_write_key(w, str("location"));
            Lsp_Location l = {{}, s->uri, s->start, s->end};
            lsp_write_location(w, &l);
            if (s->parent >= 0) {
                json_write_key(w, str("containerName"));
                json_write_string(w, symbols[s->parent].name);
            }
            json_end_object(w);
        }
    }
    json_end_array(w);
}

void lsp_write_workspace_symbols(Json_Writer *w, Array<Lsp_Symbol> symbols) {
    json_begin_array(w);
    for (s64 i = 0; i < symbols.count; i++) {
        const Lsp_Symbol *s = &symbols[i];
        json_begin_object(w);
        json_write_key(w, str("name"));
        json_write_string(w, s->name);
        json_write_key(w, str("kind"));
        json_write_s64(w, s->kind);
        json_write_key(w, str("location"));
        Lsp_Location l = {{}, s->uri, s->name_start, s->name_end};
        lsp_write_location(w, &l);
        json_end_object(w);
    }
    json_end_array(w);
}
