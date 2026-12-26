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

Lsp_Rename_Hit lsp_rename_place(const Lsp_Index *x, s32 d) {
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
    }
    return hit;
}

String lsp_rename_owner(const Lsp_Index *x, s32 d) {
    s32 module = x->files[x->declarations[d].file].module;
    return module >= 0 ? x->modules[module].name : String{};
}

s32 lsp_field_owner(const Lsp_Index *x, s32 field) {
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *s = &x->declarations[i];
        if (s->kind != LSP_DECL_STRUCT && s->kind != LSP_DECL_UNION) continue;
        for (s64 k = 0; k < s->members.count; k++) {
            if (s->members[k] == field) return (s32)i;
        }
    }
    return -1;
}

s32 lsp_top_level_at(const Lsp_Index *x, s32 file, s64 offset) {
    s32 at = -1;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->visibility != LSP_VISIBILITY_NONE && d->file == file && d->start <= offset && offset < d->end &&
            (at < 0 || d->start > x->declarations[at].start)) {
            at = (s32)i;
        }
    }
    return at;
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
    // The new name declared in an #if branch before a local, in its block:
    // a body's #if makes no scope (spec 4.9), so a program that took it
    // would declare the name twice. Its findings read the scope whole.
    if (!old_name && local && decl->kind != LSP_DECL_PARAMETER && decl->scope >= 0) {
        region.start = x->scopes[decl->scope].start;
    }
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

// ---------------------------------------------------------------------------
// The new name

Lsp_Refusal_Kind lsp_rename_name(String name) {
    if (name.count == 0 || (name.data[0] >= '0' && name.data[0] <= '9')) return LSP_REFUSE_NOT_A_NAME;
    for (s64 i = 0; i < name.count; i++) {
        if (!lsp_name_byte(name.data[i])) return LSP_REFUSE_NOT_A_NAME;
    }
    if (lsp_is_keyword(name)) return LSP_REFUSE_KEYWORD;
    if (lsp_is_predeclared(name)) return LSP_REFUSE_PREDECLARED;
    return LSP_REFUSE_NONE;
}

// Whether scope `scope` of `x` holds a name `name`: a declaration, *other,
// wherever it is visible from (one block's names are one set, though a
// name is visible only from its statement's end), or an implicit name,
// *other -1.
static bool lsp_scope_holds(const Lsp_Index *x, s32 scope, String name, s32 *other) {
    const Lsp_Index_Scope *s = &x->scopes[scope];
    for (s64 k = 0; k < s->names.count; k++) {
        if (string_eq(x->declarations[s->names[k].declaration].name, name)) {
            *other = s->names[k].declaration;
            return true;
        }
    }
    for (s64 k = 0; k < s->implicit.count; k++) {
        if (string_eq(s->implicit[k].name, name)) {
            *other = -1;
            return true;
        }
    }
    return false;
}

// The procedure, struct or union that parameter `p` of `x` is a parameter
// of: the innermost one of its file whose range holds p's name, or -1.
static s32 lsp_parameter_holder(const Lsp_Index *x, s32 p) {
    const Lsp_Index_Declaration *decl = &x->declarations[p];
    s32 holder = -1;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *h = &x->declarations[i];
        if (h->kind != LSP_DECL_PROCEDURE && h->kind != LSP_DECL_STRUCT && h->kind != LSP_DECL_UNION) continue;
        if (h->file != decl->file || decl->at < h->start || decl->at >= h->end) continue;
        if (holder < 0 || h->start >= x->declarations[holder].start) holder = (s32)i;
    }
    return holder;
}

// Whether `name` is declared already where declaration `d` is (the SCOPE
// rule, lsp_rename_clash), *other the declaration, or -1 for an implicit
// name.
static bool lsp_scope_clash(const Lsp_Index *x, s32 d, String name, s32 *other) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    *other = -1;
    // A field of a generic struct, or of an anonymous member of one: its
    // parameters, `Box :: struct (T: Type) { v: T; }`, are declared beside
    // its fields, so v renamed T would be T twice (a union takes none).
    // Any other member's are the member rule's.
    if (decl->kind == LSP_DECL_FIELD) {
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *p = &x->declarations[i];
            if (p->kind != LSP_DECL_PARAMETER || p->file != decl->file || !string_eq(p->name, name)) continue;
            s32 holder = lsp_parameter_holder(x, (s32)i);
            if (holder < 0 || x->declarations[holder].kind == LSP_DECL_PROCEDURE) continue;
            if (decl->at >= x->declarations[holder].start && decl->at < x->declarations[holder].end) {
                *other = (s32)i;
                return true;
            }
        }
        return false;
    }
    if (decl->kind == LSP_DECL_ENUM_MEMBER) return false;
    if (decl->visibility != LSP_VISIBILITY_NONE) {
        // The module's top level, every file's, and Preload's public names,
        // which no top-level declaration may take. One in an #if branch not
        // taken is declared too, but the new name's findings say where.
        s32 module = lsp_module_of(x, decl);
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *o = &x->declarations[i];
            if (o->visibility == LSP_VISIBILITY_NONE || !string_eq(o->name, name)) continue;
            if (lsp_branch_at(x, o->file, o->at) >= 0) continue;
            s32 m = lsp_module_of(x, o);
            if (m == module || (x->preload >= 0 && m == x->preload && lsp_public(x, o, true))) {
                *other = (s32)i;
                return true;
            }
        }
        return false;
    }
    if (decl->kind != LSP_DECL_PARAMETER) return decl->scope >= 0 && lsp_scope_holds(x, decl->scope, name, other);
    // A parameter: the scopes its procedure's parameters are in, its body's,
    // which its locals share (spec 4.7), and its #modify block's; then the
    // parameters of the declaration that holds it, and a generic struct's
    // fields, a parameter with no scope included (#foreign's).
    s32 holder = lsp_top_level_at(x, decl->file, decl->at);
    if (holder < 0) return decl->scope >= 0 && lsp_scope_holds(x, decl->scope, name, other);
    const Lsp_Index_Declaration *h = &x->declarations[holder];
    bool fields = h->kind == LSP_DECL_STRUCT || h->kind == LSP_DECL_UNION;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *p = &x->declarations[i];
        if (p->file != decl->file || p->at < h->start || p->at >= h->end) continue;
        if (p->kind == LSP_DECL_PARAMETER && p->scope >= 0 && lsp_scope_holds(x, p->scope, name, other)) return true;
    }
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *p = &x->declarations[i];
        if (p->file != decl->file || p->at < h->start || p->at >= h->end || !string_eq(p->name, name)) continue;
        if (p->kind == LSP_DECL_PARAMETER || (fields && p->kind == LSP_DECL_FIELD)) {
            *other = (s32)i;
            return true;
        }
    }
    return false;
}

// Whether a member named `name` is where declaration `d`, a field or an
// enum's member, is (the MEMBER rule, lsp_rename_clash): *other the member,
// *owner the struct, union or enum that has it.
static bool lsp_member_clash(const Lsp_Index *x, s32 d, String name, s32 *other, s32 *owner) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    *other = -1;
    *owner = -1;
    if (decl->kind != LSP_DECL_FIELD && decl->kind != LSP_DECL_ENUM_MEMBER) return false;
    // The structs, unions or enum whose members hold d (an anonymous
    // member's fields are its container's too); then, for a field, every
    // struct or union whose using fields reach one of them, at any depth:
    // `a.NEW` written on any of them would mean both.
    Array<s32> reached = {};
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *s = &x->declarations[i];
        if (s->kind != LSP_DECL_STRUCT && s->kind != LSP_DECL_UNION && s->kind != LSP_DECL_ENUM) continue;
        for (s64 k = 0; k < s->members.count; k++) {
            if (s->members[k] == d) {
                array_add(&reached, (s32)i);
                break;
            }
        }
    }
    for (s64 r = 0; decl->kind == LSP_DECL_FIELD && r < reached.count; r++) {
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *s = &x->declarations[i];
            if (s->kind != LSP_DECL_STRUCT && s->kind != LSP_DECL_UNION) continue;
            bool seen = false;
            for (s64 k = 0; k < reached.count && !seen; k++) seen = reached[k] == (s32)i;
            for (s64 k = 0; k < s->members.count && !seen; k++) {
                const Lsp_Index_Declaration *m = &x->declarations[s->members[k]];
                if (m->is_using && m->type_declaration == reached[r]) {
                    array_add(&reached, (s32)i);
                    seen = true;
                }
            }
        }
    }
    // Each one's members, its own and those its using fields bring, at any
    // depth (an enum's are its own).
    Array<Lsp_Member> members = {};
    for (s64 r = 0; r < reached.count && *other < 0; r++) {
        members.count = 0;
        lsp_struct_members(x, &reached.data[r], 1, true, &members);
        for (s64 k = 0; k < members.count; k++) {
            if (string_eq(members[k].name, name)) {
                *other = members[k].declaration;
                *owner = reached[r];
                break;
            }
        }
    }
    array_free(&members);
    array_free(&reached);
    return *other >= 0;
}

// The depth at which the structs and unions `roots` reach member `member`,
// as lsp_struct_members walks them, together, each struct once: 0 for one
// of their own, one more for each `using` field on the way; -1 for none.
static s32 lsp_using_depth(const Lsp_Index *x, Array<s32> roots, s32 member) {
    Array<s32> level = {}, next = {}, reached = {};
    for (s64 i = 0; i < roots.count; i++) lsp_reach(&reached, &level, roots[i]);
    s32 depth = -1;
    for (s32 at = 0; level.count > 0 && depth < 0; at++) {
        next.count = 0;
        for (s64 i = 0; i < level.count; i++) {
            const Lsp_Index_Declaration *s = &x->declarations[level[i]];
            for (s64 k = 0; k < s->members.count; k++) {
                if (s->members[k] == member) depth = at;
                const Lsp_Index_Declaration *m = &x->declarations[s->members[k]];
                if (!m->is_using || m->type_declaration < 0) continue;
                Lsp_Declaration_Kind kind = x->declarations[m->type_declaration].kind;
                if (kind == LSP_DECL_STRUCT || kind == LSP_DECL_UNION) lsp_reach(&reached, &next, m->type_declaration);
            }
        }
        Array<s32> swap = level;
        level = next;
        next = swap;
    }
    array_free(&level);
    array_free(&next);
    array_free(&reached);
    return depth;
}

// Whether fields `d` and `other` are both brought, at one depth, by the
// `using` parameters of one scope that holds `offset` of file `file`: the
// name of either, written there, is then ambiguous (spec 3.21), whichever
// parameter comes first.
static bool lsp_using_ambiguous(const Lsp_Index *x, s32 file, s64 offset, s32 d, s32 other) {
    Array<s32> structs = {};
    bool ambiguous = false;
    for (s64 i = 0; i < x->scopes.count && !ambiguous; i++) {
        const Lsp_Index_Scope *s = &x->scopes[i];
        if (s->file != file || offset < s->start || offset >= s->end) continue;
        structs.count = 0;
        for (s64 k = 0; k < s->names.count; k++) {
            const Lsp_Index_Declaration *p = &x->declarations[s->names[k].declaration];
            if (p->kind != LSP_DECL_PARAMETER || !p->is_using || p->type_declaration < 0) continue;
            Lsp_Declaration_Kind kind = x->declarations[p->type_declaration].kind;
            if (kind == LSP_DECL_STRUCT || kind == LSP_DECL_UNION) array_add(&structs, p->type_declaration);
        }
        if (structs.count == 0) continue;
        s32 depth = lsp_using_depth(x, structs, d);
        ambiguous = depth >= 0 && depth == lsp_using_depth(x, structs, other);
    }
    array_free(&structs);
    return ambiguous;
}

// lsp_visible_named's names `names` at `at` of file `file` of `x`, into
// *out, with each type or constant parameter, `$T`, `$N: int`, and each
// generic struct's parameter, `(T: Type)`, of those names whose holder
// (lsp_parameter_holder) holds `at` and that the walk left out. The
// checker reads such a parameter in its procedure's signature, #modify
// block and body and in its struct's fields, which its scope (the body's,
// the #modify block's, or none) doesn't all hold; it looks the parameters
// up after the blocks and the using parameters' fields, before the top
// level (spec 4.7), so each goes before the first name of another tier
// than LSP_TIER_SCOPE.
static void lsp_visible_here(const Lsp_Index *x, const String *texts, s32 file, s64 at, Array<String> names,
                             Array<Lsp_Name> *out) {
    lsp_visible_named(x, file, at, names, out);
    s64 top = 0;
    while (top < out->count && out->data[top].tier == LSP_TIER_SCOPE) top++;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *p = &x->declarations[i];
        if (p->kind != LSP_DECL_PARAMETER || p->file != file) continue;
        bool named = false;
        for (s64 k = 0; k < names.count && !named; k++) named = string_eq(p->name, names[k]);
        bool listed = false;
        for (s64 k = 0; k < out->count && !listed; k++) {
            listed = out->data[k].kind == LSP_NAME_DECLARATION && out->data[k].declaration == (s32)i;
        }
        if (!named || listed) continue;
        s32 holder = lsp_parameter_holder(x, (s32)i);
        if (holder < 0 || at < x->declarations[holder].start || at >= x->declarations[holder].end) continue;
        String text = texts[file];
        bool dollar = p->at > 0 && p->at <= text.count && text.data[p->at - 1] == '$';
        if (!dollar && x->declarations[holder].kind == LSP_DECL_PROCEDURE) continue;
        Lsp_Name n = {p->name, LSP_NAME_DECLARATION, (s32)i, LSP_TIER_SCOPE, {}, -1};
        array_add(out, n);
        for (s64 k = out->count - 1; k > top; k--) out->data[k] = out->data[k - 1];
        out->data[top] = n;
    }
}

// What renaming declaration `d` to `new_name` does to a name written at
// `at` of file `file`, from `visible`, lsp_visible_here's names there of
// the old name and the new: at a `reference` to d, HIDDEN when a
// declaration of the new name comes before d; at a use of the new name,
// HIDES when d is visible there before the declaration it names now, or it
// names none; BOTH when d and that declaration are two imported modules',
// which the checker refuses in either order, or two fields that one
// scope's using parameters bring at one depth, which it refuses as
// ambiguous (spec 3.21), *owner then the other field's struct (else -1).
// *other the new name's declaration there, or -1.
static Lsp_Refusal_Kind lsp_name_clash(const Lsp_Index *x, s32 file, s64 at, Array<Lsp_Name> visible, s32 d,
                                       String new_name, bool reference, s32 *other, s32 *owner) {
    s64 mine = -1, theirs = -1;
    for (s64 k = 0; k < visible.count; k++) {
        if (mine < 0 && visible[k].kind == LSP_NAME_DECLARATION && visible[k].declaration == d) mine = k;
        if (theirs < 0 && string_eq(visible[k].name, new_name)) theirs = k;
    }
    *other = theirs >= 0 ? visible[theirs].declaration : -1;
    *owner = -1;
    if (mine >= 0 && theirs >= 0 && visible[mine].tier == LSP_TIER_IMPORTED &&
        visible[theirs].tier == LSP_TIER_IMPORTED) {
        return LSP_REFUSE_BOTH;
    }
    if (mine >= 0 && *other >= 0 && x->declarations[d].kind == LSP_DECL_FIELD &&
        x->declarations[*other].kind == LSP_DECL_FIELD && lsp_using_ambiguous(x, file, at, d, *other)) {
        *owner = lsp_field_owner(x, *other);
        return LSP_REFUSE_BOTH;
    }
    if (reference) return theirs >= 0 && (mine < 0 || theirs < mine) ? LSP_REFUSE_HIDDEN : LSP_REFUSE_NONE;
    return mine >= 0 && (theirs < 0 || mine < theirs) ? LSP_REFUSE_HIDES : LSP_REFUSE_NONE;
}

Lsp_Rename_Hit lsp_rename_clash(Arena *a, const Lsp_Index *x, s32 d, String new_name, const String *texts) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    Lsp_Rename_Hit hit = {LSP_REFUSE_NONE, decl->file, decl->at, -1, -1};
    if (decl->visibility != LSP_VISIBILITY_NONE && lsp_module_of(x, decl) == 0 && string_eq(new_name, str("main"))) {
        hit.kind = LSP_REFUSE_MAIN;
        return hit;
    }
    if (lsp_scope_clash(x, d, new_name, &hit.other)) {
        hit.kind = LSP_REFUSE_SCOPE;
        return hit;
    }
    if (lsp_member_clash(x, d, new_name, &hit.other, &hit.owner)) {
        hit.kind = LSP_REFUSE_MEMBER;
        return hit;
    }

    // Where the old name and the new one are written as names, in d's
    // region, each file's text lexed once: every reference to d for the
    // hidden rule, every use of the new name for the hides one. The first
    // of each, by file and place, and a hidden one before any hides.
    Lsp_Region region = lsp_rename_region(x, d);
    bool local = region.file >= 0;
    Lsp_Rename_Hit hidden = {LSP_REFUSE_NONE, -1, -1, -1, -1}, hides = hidden;
    Array<Lsp_Token> tokens = {};
    Array<Lsp_Name> visible = {};
    Array<String> names = {};
    array_add(&names, decl->name);
    array_add(&names, new_name);
    for (s32 f = 0; f < (s32)x->files.count && hidden.kind == LSP_REFUSE_NONE; f++) {
        if (local ? f != region.file : !x->files[f].project) continue;
        lsp_tokens(a, texts[f], &tokens);
        // References to d: a dependent one is refused by the old name's
        // findings anyway, and a member's or a field name's isn't looked
        // up by scope.
        for (s64 i = 0; i < x->references.count; i++) {
            const Lsp_Index_Reference *r = &x->references[i];
            if (r->file != f || r->declaration != d || (r->flags & 1)) continue;
            if (hidden.kind != LSP_REFUSE_NONE && hidden.at <= r->at) continue;
            s64 k = lsp_token_starting(tokens, r->at);
            if (k >= 0 && lsp_token_use(tokens, k) != LSP_USE_NAME) continue;
            // A library is named only after #foreign, where libc is never
            // looked up: it's the C runtime always (spec 7.6), which a
            // library renamed libc would then name, no declaration.
            if (decl->kind == LSP_DECL_LIBRARY && string_eq(new_name, str("libc"))) {
                hidden = {LSP_REFUSE_HIDDEN, f, r->at, -1, -1};
                continue;
            }
            lsp_visible_here(x, texts, f, r->at, names, &visible);
            s32 other = -1, owner = -1;
            Lsp_Refusal_Kind kind = lsp_name_clash(x, f, r->at, visible, d, new_name, true, &other, &owner);
            if (kind != LSP_REFUSE_NONE) hidden = {kind, f, r->at, other, owner};
        }
        if (hides.kind != LSP_REFUSE_NONE) continue;
        // Uses of the new name: in an #if branch not taken, they are the new
        // name's findings; a declaration's own name is the scope rule's.
        for (s64 i = 0; i < tokens.count; i++) {
            const Lsp_Token *t = &tokens.data[i];
            if (t->kind != TOKEN_IDENT || !string_eq(t->text, new_name)) continue;
            if (local && (t->start < region.start || t->start >= region.end)) continue;
            if (lsp_token_use(tokens, i) != LSP_USE_NAME || lsp_unchecked_at(x, f, t->start)) continue;
            if (lsp_declaration_named(x, f, t->start) >= 0) continue;
            lsp_visible_here(x, texts, f, t->start, names, &visible);
            s32 other = -1, owner = -1;
            Lsp_Refusal_Kind kind = lsp_name_clash(x, f, t->start, visible, d, new_name, false, &other, &owner);
            if (kind != LSP_REFUSE_NONE) {
                hides = {kind, f, t->start, other, owner};
                break;
            }
        }
    }
    array_free(&tokens);
    array_free(&visible);
    array_free(&names);
    if (hidden.kind != LSP_REFUSE_NONE) return hidden;
    if (hides.kind != LSP_REFUSE_NONE) return hides;
    return {LSP_REFUSE_NONE, -1, -1, -1, -1};
}

// ---------------------------------------------------------------------------
// Messages

String lsp_seconds(Arena *a, s64 milliseconds) {
    String text = string_printf(a, "%lld.%03lld", (long long)(milliseconds / 1000), (long long)(milliseconds % 1000));
    while (text.data[text.count - 1] == '0') text.count--;
    if (text.data[text.count - 1] == '.') text.count--;
    return text;
}

// The other declaration as a message names it: a project one by its place,
// `the 'total' declared at main.rig:17`; a read-only one by its module,
// `Basic's 'print'`.
static String lsp_other_text(Arena *a, const Lsp_Refusal *r) {
    if (r->other_where.count > 0) {
        return string_printf(a, "the '" STR_FMT "' declared at " STR_FMT, STR_ARG(r->other_name),
                             STR_ARG(r->other_where));
    }
    if (r->owner.count > 0) {
        return string_printf(a, STR_FMT "'s '" STR_FMT "'", STR_ARG(r->owner), STR_ARG(r->other_name));
    }
    return string_printf(a, "'" STR_FMT "'", STR_ARG(r->other_name));
}

String lsp_rename_message(Arena *a, const Lsp_Refusal *r) {
    String name = r->name, new_name = r->new_name;
    switch (r->kind) {
    case LSP_REFUSE_NONE: return {};
    case LSP_REFUSE_READ_ONLY:
        if (r->owner.count == 0) {
            return string_printf(a, "'" STR_FMT "' is a library's; only the project's own names can be renamed",
                                 STR_ARG(name));
        }
        return string_printf(a, "'" STR_FMT "' is " STR_FMT "'s; only the project's own names can be renamed",
                             STR_ARG(name), STR_ARG(r->owner));
    case LSP_REFUSE_PREDECLARED_AT:
        return string_printf(a, "'" STR_FMT "' is predeclared; only the project's own names can be renamed",
                             STR_ARG(name));
    case LSP_REFUSE_MAIN:
        // main renamed, or a top-level declaration renamed main: both are
        // about main.
        return str("'main' is where the program starts; it can't be renamed");
    case LSP_REFUSE_FOREIGN:
        return string_printf(a,
                             "'" STR_FMT "' is also its C function's name; write that after its library, "
                             "#foreign " STR_FMT " \"" STR_FMT "\", to rename it",
                             STR_ARG(name), STR_ARG(r->owner), STR_ARG(name));
    case LSP_REFUSE_DECLARED_UNCHECKED:
        return string_printf(a, "'" STR_FMT "' is declared in an #if branch not checked here", STR_ARG(name));
    case LSP_REFUSE_WRITTEN_IF:
        return string_printf(a, "'" STR_FMT "' is also written at " STR_FMT ", in an #if branch not checked here",
                             STR_ARG(name), STR_ARG(r->where));
    case LSP_REFUSE_WRITTEN_EXCLUDED:
        return string_printf(a,
                             "'" STR_FMT "' is also written at " STR_FMT ", in a file the exclude setting leaves out",
                             STR_ARG(name), STR_ARG(r->where));
    case LSP_REFUSE_WRITTEN_UNREAD:
        return string_printf(a, "'" STR_FMT "' is also written at " STR_FMT ", in a file no program here reads",
                             STR_ARG(name), STR_ARG(r->where));
    case LSP_REFUSE_WRITTEN_UNLINKED:
        return string_printf(a,
                             "'" STR_FMT "' is also written at " STR_FMT
                             ", where the last check couldn't tell what it names",
                             STR_ARG(name), STR_ARG(r->where));
    case LSP_REFUSE_DEPENDENT:
    case LSP_REFUSE_GENERIC_UNCHECKED: {
        String generic = r->other_name.count > 0 ? string_printf(a, "generic '" STR_FMT "'", STR_ARG(r->other_name))
                                                 : str("a generic");
        const char *why = r->kind == LSP_REFUSE_DEPENDENT
                              ? "where what it names depends on the instance"
                              : "which no call instantiates, so what it names there isn't known";
        return string_printf(a, "'" STR_FMT "' is used in " STR_FMT " at " STR_FMT ", %s; rename it by hand",
                             STR_ARG(name), STR_ARG(generic), STR_ARG(r->where), why);
    }
    case LSP_REFUSE_OTHER_PROGRAM:
        return string_printf(a, "'" STR_FMT "' at " STR_FMT " names another declaration in " STR_FMT "'s program",
                             STR_ARG(name), STR_ARG(r->where), STR_ARG(r->path));
    case LSP_REFUSE_NOT_A_NAME:
        return string_printf(a,
                             "'" STR_FMT "' isn't a name: a name is ASCII letters, digits and '_', not starting "
                             "with a digit",
                             STR_ARG(new_name));
    case LSP_REFUSE_KEYWORD: return string_printf(a, "'" STR_FMT "' is a keyword", STR_ARG(new_name));
    case LSP_REFUSE_PREDECLARED: return string_printf(a, "'" STR_FMT "' is predeclared", STR_ARG(new_name));
    case LSP_REFUSE_SCOPE: {
        // The other by its place, or a read-only one by its module; an
        // implicit name has neither.
        String other = {};
        if (r->other_where.count > 0) {
            other = string_printf(a, ", at " STR_FMT, STR_ARG(r->other_where));
        } else if (r->owner.count > 0) {
            other = string_printf(a, ", as " STR_FMT "'s '" STR_FMT "'", STR_ARG(r->owner), STR_ARG(r->other_name));
        }
        return string_printf(a, "'" STR_FMT "' is already declared in this scope" STR_FMT, STR_ARG(new_name),
                             STR_ARG(other));
    }
    case LSP_REFUSE_MEMBER: {
        String at = r->other_where.count > 0 ? string_printf(a, ", at " STR_FMT, STR_ARG(r->other_where)) : String{};
        return string_printf(a, "'" STR_FMT "' is already a %s of " STR_FMT STR_FMT, STR_ARG(new_name),
                             r->enum_member ? "member" : "field", STR_ARG(r->owner), STR_ARG(at));
    }
    case LSP_REFUSE_HIDDEN:
        // With no other declaration: a library renamed libc, which
        // #foreign reads as the C runtime.
        if (r->other_name.count == 0 && string_eq(new_name, str("libc"))) {
            return string_printf(a, "'" STR_FMT "' at " STR_FMT " would then name the C runtime, as #foreign libc "
                                    "always does",
                                 STR_ARG(name), STR_ARG(r->where));
        }
        return string_printf(a, "'" STR_FMT "' at " STR_FMT " would then name " STR_FMT, STR_ARG(name),
                             STR_ARG(r->where), STR_ARG(lsp_other_text(a, r)));
    case LSP_REFUSE_HIDES: {
        // What the new name names there now, when it names anything.
        String now = r->other_name.count > 0 ? string_printf(a, ", not " STR_FMT, STR_ARG(lsp_other_text(a, r)))
                                             : String{};
        return string_printf(a, "'" STR_FMT "' at " STR_FMT " would then name the renamed '" STR_FMT "'" STR_FMT,
                             STR_ARG(new_name), STR_ARG(r->where), STR_ARG(name), STR_ARG(now));
    }
    case LSP_REFUSE_BOTH:
        return string_printf(a,
                             "'" STR_FMT "' at " STR_FMT " would then be both " STR_FMT "'s and " STR_FMT
                             "'s '" STR_FMT "'",
                             STR_ARG(name), STR_ARG(r->where), STR_ARG(r->renamed_owner), STR_ARG(r->owner),
                             STR_ARG(new_name));
    case LSP_REFUSE_CHECKS_OFF: return str("rename reads the last checks, and checking is off");
    case LSP_REFUSE_NO_ANSWER:
    case LSP_REFUSE_NOT_LOADED:
        return string_printf(a, "rename can't know " STR_FMT "'s program's uses of '" STR_FMT "': %s",
                             STR_ARG(r->path), STR_ARG(name),
                             r->kind == LSP_REFUSE_NO_ANSWER ? "its last check didn't answer"
                                                             : "it couldn't be loaded");
    case LSP_REFUSE_TIMED_OUT:
        return string_printf(a,
                             "rename waited " STR_FMT " s for the checks of " STR_FMT
                             "'s programs; try again once they've ended",
                             STR_ARG(lsp_seconds(a, r->milliseconds)), STR_ARG(r->path));
    case LSP_REFUSE_CHANGED:
        return string_printf(a, STR_FMT " changed while rename waited for its checks; try again", STR_ARG(r->path));
    case LSP_REFUSE_MOVED:
        return string_printf(a,
                             "'" STR_FMT "' at " STR_FMT
                             " isn't where the last check saw it; try again after the next check",
                             STR_ARG(name), STR_ARG(r->where));
    case LSP_REFUSE_TOO_MANY_FILES:
        return string_printf(a, "rename can't read every .rig file of " STR_FMT " (more than %lld%s)",
                             STR_ARG(r->path), (long long)r->most, r->directories ? " directories" : "");
    case LSP_REFUSE_UNREADABLE:
        return string_printf(a, "rename can't read " STR_FMT ", which may write '" STR_FMT "'", STR_ARG(r->path),
                             STR_ARG(name));
    }
    return {};
}

// ---------------------------------------------------------------------------
// JSON

// One file's edits: [{"range":R,"newText":NEW},...].
static void lsp_write_text_edits(Json_Writer *w, const Lsp_File_Edits *f, String new_name) {
    json_begin_array(w);
    for (s64 i = 0; i < f->edits.count; i++) {
        json_begin_object(w);
        json_write_key(w, str("range"));
        lsp_write_range(w, f->edits.data[i].start, f->edits.data[i].end);
        json_write_key(w, str("newText"));
        json_write_string(w, new_name);
        json_end_object(w);
    }
    json_end_array(w);
}

void lsp_write_workspace_edit(Json_Writer *w, Array<Lsp_File_Edits> files, String new_name, bool document_changes) {
    json_begin_object(w);
    if (document_changes) {
        json_write_key(w, str("documentChanges"));
        json_begin_array(w);
        for (s64 i = 0; i < files.count; i++) {
            const Lsp_File_Edits *f = &files.data[i];
            json_begin_object(w);
            json_write_key(w, str("textDocument"));
            json_begin_object(w);
            json_write_key(w, str("uri"));
            json_write_string(w, f->uri);
            json_write_key(w, str("version"));
            if (f->versioned) json_write_s64(w, f->version);
            else json_write_null(w);
            json_end_object(w);
            json_write_key(w, str("edits"));
            lsp_write_text_edits(w, f, new_name);
            json_end_object(w);
        }
        json_end_array(w);
    } else {
        json_write_key(w, str("changes"));
        json_begin_object(w);
        for (s64 i = 0; i < files.count; i++) {
            json_write_key(w, files[i].uri);
            lsp_write_text_edits(w, &files.data[i], new_name);
        }
        json_end_object(w);
    }
    json_end_object(w);
}

void lsp_write_prepare_rename(Json_Writer *w, Lsp_Position start, Lsp_Position end, String placeholder) {
    json_begin_object(w);
    json_write_key(w, str("range"));
    lsp_write_range(w, start, end);
    json_write_key(w, str("placeholder"));
    json_write_string(w, placeholder);
    json_end_object(w);
}
