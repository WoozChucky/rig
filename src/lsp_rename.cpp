// lsp_rename.cpp: what rig lsp's rename reads in one program's index (see
// lsp_rename.h).

#include "lsp_rename.h"

#include "lsp_navigation.h"

// ---------------------------------------------------------------------------
// Tokens and words

Lsp_Token_Use lsp_token_use(Array<Lsp_Token> tokens, s64 i) {
    if (i > 0 && tokens[i - 1].kind == TOKEN_DOT) return LSP_USE_MEMBER;
    if (i + 1 >= tokens.count) return LSP_USE_NAME;
    Token_Kind next = tokens[i + 1].kind;
    if (next != TOKEN_EQUAL && next != TOKEN_COLON) return LSP_USE_NAME;
    // The innermost bracket still open before it: walking back, a closing
    // bracket and everything back to its partner are passed whole, so the
    // first opening one met is open at the token.
    for (s64 k = i - 1; k >= 0; k--) {
        const Lsp_Token *t = &tokens.data[k];
        if (lsp_closes(t->kind)) {
            if (t->match >= 0 && t->match < k) k = t->match;
            continue;
        }
        if (!lsp_opens(t->kind)) continue;
        if (next == TOKEN_COLON) return t->kind == TOKEN_LPAREN ? LSP_USE_PARAMETER_NAME : LSP_USE_NAME;
        bool literal = t->kind == TOKEN_LBRACE && k > 0 && tokens[k - 1].kind == TOKEN_DOT;
        return literal ? LSP_USE_FIELD_NAME : LSP_USE_NAME;
    }
    return LSP_USE_NAME;
}

bool lsp_is_keyword(String name) {
    for (const Keyword &k : KEYWORDS) {
        if (string_eq(name, str(k.text))) return true;
    }
    return false;
}

bool lsp_is_predeclared(String name) {
    for (Type *t : NAMED_TYPES) {
        if (string_eq(name, t->name)) return true;
    }
    for (const Builtin_Procedure &b : BUILTIN_PROCEDURES) {
        if (string_eq(name, str(b.name))) return true;
    }
    // size_of and type_info, which the parser reads; a for's and a case's
    // implicit names; Operating_System, OS's enum.
    static const char *const OTHERS[] = {"size_of", "type_info", "it", "it_index", OPERATING_SYSTEM};
    for (const char *other : OTHERS) {
        if (string_eq(name, str(other))) return true;
    }
    // The predeclared constants, OS.
    for (const Predeclared_Constant &c : PREDECLARED_CONSTANTS) {
        if (string_eq(name, str(c.name))) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// The place

// Whether a procedure's display, `puts :: (s: *u8) -> s32 #foreign libc`,
// names its library with no C name after it, `#foreign libc "puts"`: then
// the procedure's name is its C function's too (spec 7.6), which a rename
// would change.
static bool lsp_foreign_without_c_name(String display) {
    String directive = str("#foreign");
    s64 at = -1;
    for (s64 i = 0; i + directive.count <= display.count; i++) {
        if (string_eq(string_slice(display, i, directive.count), directive)) at = i;
    }
    if (at < 0) return false;
    s64 i = at + directive.count;
    while (i < display.count && display.data[i] == ' ') i++;
    while (i < display.count && lsp_name_byte(display.data[i])) i++;
    while (i < display.count && display.data[i] == ' ') i++;
    return i >= display.count || display.data[i] != '"';
}

Lsp_Rename_Hit lsp_rename_place(const Lsp_Index *x, s32 d, bool everywhere_unchecked) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    Lsp_Rename_Hit hit = {LSP_REFUSE_NONE, decl->file, decl->at, -1, -1};
    bool top_level = decl->visibility != LSP_VISIBILITY_NONE;
    if (!x->files[decl->file].project) {
        hit.kind = LSP_REFUSE_READ_ONLY;
    } else if (decl->kind == LSP_DECL_PROCEDURE && top_level && x->files[decl->file].module == 0 &&
               string_eq(decl->name, str("main"))) {
        hit.kind = LSP_REFUSE_MAIN;
    } else if (decl->kind == LSP_DECL_PROCEDURE && lsp_foreign_without_c_name(decl->display)) {
        hit.kind = LSP_REFUSE_FOREIGN;
    } else if (everywhere_unchecked) {
        hit.kind = LSP_REFUSE_DECLARED_UNCHECKED;
    }
    return hit;
}

String lsp_rename_owner(const Lsp_Index *x, s32 d) {
    s32 module = x->files[x->declarations[d].file].module;
    return module >= 0 ? x->modules[module].name : String{};
}

s32 lsp_top_level_at(const Lsp_Index *x, s32 file, s64 offset) {
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->visibility != LSP_VISIBILITY_NONE && d->file == file && d->start <= offset && offset < d->end) {
            return (s32)i;
        }
    }
    return -1;
}

Lsp_Region lsp_rename_region(const Lsp_Index *x, s32 d) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    // A parameter's name is used in its signature too, `-> T`, `w: T`, and
    // a type parameter's in a #modify block and a generic struct's fields,
    // none of which its scope (the body's, the #modify block's, or none)
    // holds: the declaration that holds it, whole. For a nested procedure's
    // that is the top-level one around it, which is wider, and so refuses
    // more, never less.
    if (decl->kind == LSP_DECL_PARAMETER) {
        s32 holder = lsp_top_level_at(x, decl->file, decl->at);
        if (holder >= 0) return {decl->file, x->declarations[holder].start, x->declarations[holder].end};
    }
    // An enum's member is in its enum's scope, but `.FAST` and `Mode.FAST`
    // name it anywhere.
    if (decl->scope >= 0 && decl->kind != LSP_DECL_ENUM_MEMBER && decl->kind != LSP_DECL_PARAMETER) {
        const Lsp_Index_Scope *s = &x->scopes[decl->scope];
        s64 from = s->start;
        for (s64 k = 0; k < s->names.count; k++) {
            if (s->names[k].declaration == d) from = s->names[k].from;
        }
        return {s->file, from, s->end};
    }
    // Everything else, and a parameter no top-level declaration holds, which
    // the index never writes: everywhere, the widest region, which refuses
    // more, never less.
    return {-1, 0, 0};
}

// ---------------------------------------------------------------------------
// The old name's findings

// Whether `x` has a reference at `at` of file `file`.
static bool lsp_reference_at(const Lsp_Index *x, s32 file, s64 at) {
    for (s64 i = 0; i < x->references.count; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (r->file == file && r->at == at) return true;
    }
    return false;
}

// Whether `offset` of file `file` of `x` is in a generic's body no call
// instantiates (a "generic" unchecked range).
static bool lsp_generic_at(const Lsp_Index *x, s32 file, s64 offset) {
    for (s64 i = 0; i < x->unchecked.count; i++) {
        const Lsp_Index_Unchecked *u = &x->unchecked[i];
        if (u->generic && u->file == file && u->start <= offset && offset < u->end) return true;
    }
    return false;
}

// The token of `tokens` (in order, by start) that starts at `at`, or -1.
static s64 lsp_token_starting(Array<Lsp_Token> tokens, s64 at) {
    s64 low = 0, high = tokens.count;
    while (low < high) {
        s64 mid = low + (high - low) / 2;
        if (tokens[mid].start < at) low = mid + 1;
        else high = mid;
    }
    return low < tokens.count && tokens[low].start == at ? low : -1;
}

static int lsp_compare_hits(const void *a, const void *b) {
    const Lsp_Rename_Hit *x = (const Lsp_Rename_Hit *)a, *y = (const Lsp_Rename_Hit *)b;
    if (x->file != y->file) return x->file < y->file ? -1 : 1;
    if (x->at != y->at) return x->at < y->at ? -1 : 1;
    return (int)x->kind - (int)y->kind;
}

void lsp_rename_findings(Arena *a, const Lsp_Index *x, s32 d, String name, bool old_name, const String *texts,
                         Array<Lsp_Rename_Hit> *out) {
    out->count = 0;
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    Lsp_Region region = lsp_rename_region(x, d);
    bool local = region.file >= 0;
    // A member, `v.id`, and a literal's field name, `T.{id = 1}`, name only
    // a field or an enum's member; a name, `id`, may name either (a using's
    // field) or anything else.
    bool member = decl->kind == LSP_DECL_FIELD || decl->kind == LSP_DECL_ENUM_MEMBER;
    Array<Lsp_Token> tokens = {};
    Array<Lsp_Name> visible = {};
    Array<String> names = {};
    array_add(&names, name);
    for (s32 f = 0; f < (s32)x->files.count; f++) {
        if (local ? f != region.file : !x->files[f].project) continue;
        lsp_tokens(a, texts[f], &tokens);
        for (s64 i = 0; i < tokens.count; i++) {
            const Lsp_Token *t = &tokens.data[i];
            if (t->kind != TOKEN_IDENT || !string_eq(t->text, name)) continue;
            if (local && (t->start < region.start || t->start >= region.end)) continue;
            Lsp_Token_Use use = lsp_token_use(tokens, i);
            if (local && use != LSP_USE_NAME) continue;
            Lsp_Rename_Hit hit = {LSP_REFUSE_NONE, f, t->start, -1, -1};
            if (lsp_unchecked_at(x, f, t->start)) {
                hit.kind = LSP_REFUSE_WRITTEN_IF;
            } else if (!old_name || lsp_reference_at(x, f, t->start) || lsp_declaration_named(x, f, t->start) >= 0) {
                continue;
            } else if (lsp_generic_at(x, f, t->start)) {
                hit.kind = LSP_REFUSE_GENERIC_UNCHECKED;
                hit.other = lsp_top_level_at(x, f, t->start);
            } else if (use == LSP_USE_NAME) {
                // Where d is visible, among every declaration of the name
                // there: the name the check couldn't link may be d.
                lsp_visible_named(x, f, t->start, names, &visible);
                bool seen = false;
                for (s64 k = 0; k < visible.count && !seen; k++) seen = visible[k].declaration == d;
                if (!seen) continue;
                hit.kind = LSP_REFUSE_WRITTEN_UNLINKED;
            } else {
                continue;
            }
            array_add(out, hit);
        }
        if (!old_name) continue;
        // The dependent references in the file written as the name, in the
        // region: what each one names depends on the instance, and the
        // index links the first instance's alone.
        for (s64 i = 0; i < x->references.count; i++) {
            const Lsp_Index_Reference *r = &x->references[i];
            if (r->file != f || !(r->flags & 1) || r->declaration == d) continue;
            if (local && (r->at < region.start || r->at >= region.end)) continue;
            s64 k = lsp_token_starting(tokens, r->at);
            if (k < 0 || tokens[k].kind != TOKEN_IDENT || !string_eq(tokens[k].text, name)) continue;
            if (!member && lsp_token_use(tokens, k) != LSP_USE_NAME) continue;
            array_add(out, Lsp_Rename_Hit{LSP_REFUSE_DEPENDENT, f, r->at, lsp_top_level_at(x, f, r->at), -1});
        }
    }
    // Every dependent reference that links d, wherever it is, a library's
    // generic's too.
    for (s64 i = 0; old_name && i < x->references.count; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (!(r->flags & 1) || r->declaration != d) continue;
        array_add(out, Lsp_Rename_Hit{LSP_REFUSE_DEPENDENT, r->file, r->at, lsp_top_level_at(x, r->file, r->at), -1});
    }
    array_free(&tokens);
    array_free(&visible);
    array_free(&names);

    // By file and place, each place once.
    if (out->count > 1) qsort(out->data, (size_t)out->count, sizeof(Lsp_Rename_Hit), lsp_compare_hits);
    s64 kept = 0;
    for (s64 i = 0; i < out->count; i++) {
        const Lsp_Rename_Hit *h = &out->data[i];
        if (kept > 0 && out->data[kept - 1].file == h->file && out->data[kept - 1].at == h->at) continue;
        out->data[kept++] = *h;
    }
    out->count = kept;
}

bool lsp_rename_settles(const Lsp_Index *x, s32 file, const Lsp_Rename_Hit *hit) {
    switch (hit->kind) {
    case LSP_REFUSE_WRITTEN_IF:
        // A program that took the branch checked the place: what the name
        // means there is its findings' to say. A read-only file has no
        // unchecked ranges to tell, so only its references count.
        if (file >= 0 && file < x->files.count && x->files[file].project && !lsp_unchecked_at(x, file, hit->at)) {
            return true;
        }
        return lsp_reference_at(x, file, hit->at);
    case LSP_REFUSE_GENERIC_UNCHECKED:
    case LSP_REFUSE_WRITTEN_UNLINKED: return lsp_reference_at(x, file, hit->at);
    default: return false;
    }
}
