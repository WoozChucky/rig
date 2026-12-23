// names.cpp: what every name written in a program means (names.h).

#include "names.h"

// Places and the text at them.

// Whether byte b is a space or a tab.
static bool blank(u8 b) {
    return b == ' ' || b == '\t';
}

// Where each line of file `file` starts, in bytes (Names.line_starts),
// made the first time it's asked for: line 1 after the UTF-8 byte-order
// mark (diag_line_start), each later line after a '\n'. Every text has a
// line 1, so a file's list is empty only until it's made.
static Array<s64> *line_starts_of(Names *n, s32 file) {
    while (n->line_starts.count <= file) array_add(&n->line_starts, Array<s64>{});
    Array<s64> *starts = &n->line_starts[file];
    if (starts->count) return starts;
    String text = n->d->files[file].text;
    array_add(starts, diag_line_start(text, 1));
    for (s64 i = 0; i < text.count; i++) {
        if (text.data[i] == '\n') array_add(starts, i + 1);
    }
    return starts;
}

// The byte place `at` is at in its file's text, or -1 when it's at no
// line of it (a node the checker made with no place, 0:0), or past its
// line's end: a column may be its line's '\n', just past its last byte, or
// on the last line the text's end, but not on a later line.
static s64 offset_of(Names *n, Position at) {
    if (at.file < 0 || at.file >= n->d->files.count || at.line < 1 || at.col < 1) return -1;
    Array<s64> *starts = line_starts_of(n, at.file);
    if (at.line > starts->count) return -1;
    s64 offset = (*starts)[at.line - 1] + at.col - 1;
    if (at.line < starts->count && offset >= (*starts)[at.line]) return -1;
    return offset <= n->d->files[at.file].text.count ? offset : -1;
}

// Whether `name` is written at `at`, a whole identifier: the file's text
// there is the name, and no byte follows it that a name may hold (a
// letter, '_', a digit or a byte from 0x80 up: lexer.cpp's rule), so a
// using field's member made at `position`, pos, isn't. An empty name never
// is: an anonymous member's, or the entry of a literal's group of named
// values (check_expr.cpp's place_named_values), though an empty slice of
// the text would equal it.
static bool written_at(Names *n, Position at, String name) {
    if (!name.count) return false;
    s64 offset = offset_of(n, at);
    String text = offset >= 0 ? n->d->files[at.file].text : String{};
    if (offset < 0 || offset + name.count > text.count) return false;
    if (memcmp(text.data + offset, name.data, (size_t)name.count) != 0) return false;
    if (offset + name.count == text.count) return true;
    u8 next = text.data[offset + name.count];
    return !is_letter(next) && !is_digit(next) && !is_non_ascii(next);
}

// The longest name a declaration's key is made of on the stack: a longer
// one's is made on the heap (Declaration_Key).
const s64 KEY_ROOM = 128;

// A declaration's place and name as a Table key (Names.by_name): the
// place's three numbers, then the name's bytes. The name is part of it
// because a for's it and it_index are both at its 'for'. Made in `room`
// when it fits there, else on the heap, freed by key_free.
struct Declaration_Key {
    u8 room[3 * sizeof(s32) + KEY_ROOM];
    u8 *heap;
    String key;
};

static String key_make(Declaration_Key *k, Position at, String name) {
    s64 bytes = 3 * (s64)sizeof(s32) + name.count;
    k->heap = name.count > KEY_ROOM ? (u8 *)heap_realloc(nullptr, (u64)bytes) : nullptr;
    u8 *data = k->heap ? k->heap : k->room;
    s32 place[3] = {at.file, at.line, at.col};
    memcpy(data, place, sizeof place);
    memcpy(data + sizeof place, name.data, (size_t)name.count);
    k->key = {data, bytes};
    return k->key;
}

static void key_free(Declaration_Key *k) {
    free(k->heap);
}

// A place as a Table key (Names.by_reference), in `bytes`, which the caller
// keeps while it's used (as checker.cpp's position_key).
static String place_key(Position at, s32 bytes[3]) {
    bytes[0] = at.file;
    bytes[1] = at.line;
    bytes[2] = at.col;
    return {(u8 *)bytes, 3 * (s64)sizeof(s32)};
}

// Whether place a is before place b, both in one file.
static bool position_before(Position a, Position b) {
    return a.line != b.line ? a.line < b.line : a.col < b.col;
}

// Declarations.

// The name declaration `decl` declares, and its place in *at; {} for a node
// that declares none. A node whose place is a '$' (an instance's binding of
// $T or $N, a #modify block's variable for one) stands for the name after
// it, where the parameter declares it. A top-level #run's block and a
// #modify block are procedures the parser names after their directive,
// "#run" and "#modify", which no name is: they declare none.
static String declared_name(Names *n, Ast *decl, Position *at) {
    String name = {};
    *at = decl->pos;
    switch (decl->kind) {
    case AST_PROC:
        name = ((Ast_Proc *)decl)->name;
        if (name.count && name.data[0] == '#') name = {};
        break;
    case AST_PARAM: name = ((Ast_Param *)decl)->name; break;
    case AST_VAR: name = ((Ast_Var *)decl)->name; break;
    case AST_CONST: name = ((Ast_Const *)decl)->name; break;
    case AST_STRUCT: name = ((Ast_Struct *)decl)->name; break;
    case AST_FIELD: name = ((Ast_Field *)decl)->name; break;
    case AST_ENUM: name = ((Ast_Enum *)decl)->name; break;
    case AST_LIBRARY: name = ((Ast_Library *)decl)->name; break;
    case AST_ALIAS: name = ((Ast_Alias *)decl)->name; break;
    case AST_LOAD:
        name = ((Ast_Load *)decl)->alias;
        *at = ((Ast_Load *)decl)->alias_pos;
        break;
    case AST_TYPE_NAME:
        if (((Ast_Type *)decl)->declares) name = ((Ast_Type *)decl)->name;
        break;
    default: break;
    }
    if (!name.count || at->line < 1) return {};
    s64 offset = offset_of(n, *at);
    if (offset >= 0 && offset < n->d->files[at->file].text.count && n->d->files[at->file].text.data[offset] == '$') {
        at->col++;
    }
    return name;
}

// What a broken entry (Ast_Proc.is_broken), all the parser kept of a
// declaration it gave up on, declares, by the text after its name: `NAME ::
// struct`, union or enum is one, `NAME :: (` or `NAME (` a procedure,
// `NAME :` or `NAME :=` a global, anything else a constant.
static Name_Kind broken_kind(Names *n, Ast_Proc *broken) {
    s64 offset = offset_of(n, broken->pos);
    if (offset < 0) return NAME_CONSTANT;
    String text = n->d->files[broken->pos.file].text;
    s64 i = offset + broken->name.count;
    while (i < text.count && blank(text.data[i])) i++;
    if (i < text.count && text.data[i] == '(') return NAME_PROCEDURE;
    if (i >= text.count || text.data[i] != ':') return NAME_CONSTANT;
    if (i + 1 >= text.count || text.data[i + 1] != ':') return NAME_GLOBAL;
    i += 2;
    while (i < text.count && (blank(text.data[i]) || text.data[i] == '\r' || text.data[i] == '\n')) i++;
    if (i < text.count && text.data[i] == '(') return NAME_PROCEDURE;
    s64 end = i;
    while (end < text.count &&
           (is_letter(text.data[end]) || is_digit(text.data[end]) || is_non_ascii(text.data[end]))) {
        end++;
    }
    String word = string_slice(text, i, end - i);
    if (string_eq(word, str("struct"))) return NAME_STRUCT;
    if (string_eq(word, str("union"))) return NAME_UNION;
    if (string_eq(word, str("enum"))) return NAME_ENUM;
    return NAME_CONSTANT;
}

// What declaration `decl` is, for a node that declares a name
// (declared_name): an enum's member is said by its enum's walk.
static Name_Kind kind_of(Names *n, Ast *decl) {
    switch (decl->kind) {
    case AST_PROC: return ((Ast_Proc *)decl)->is_broken ? broken_kind(n, (Ast_Proc *)decl) : NAME_PROCEDURE;
    case AST_STRUCT: {
        Ast_Struct *s = (Ast_Struct *)decl;
        return s->is_union || s->is_tagged ? NAME_UNION : NAME_STRUCT;
    }
    case AST_ENUM: return NAME_ENUM;
    case AST_FIELD: return NAME_FIELD;
    case AST_VAR: return ((Ast_Var *)decl)->is_global ? NAME_GLOBAL : NAME_LOCAL;
    case AST_LOAD: return NAME_MODULE;
    case AST_LIBRARY: return NAME_LIBRARY;
    case AST_PARAM:
    case AST_TYPE_NAME: return NAME_PARAMETER;
    default: return NAME_CONSTANT;
    }
}

// The index of the declaration of `name` at `at`; -1 for none.
static s32 find_declaration(Names *n, Position at, String name) {
    Declaration_Key k;
    s32 *found = table_get(&n->by_name, key_make(&k, at, name));
    key_free(&k);
    return found ? *found : -1;
}

// Records `decl` as a declaration of kind `kind`, unless one is known at its
// name's place already (a clone's stands for the generic's own): the index
// of the one recorded or known; -1 for a node that declares no name.
static s32 declare(Names *n, Ast *decl, Name_Kind kind) {
    Position at;
    String name = declared_name(n, decl, &at);
    if (!name.count) return -1;
    s32 known = find_declaration(n, at, name);
    if (known >= 0) return known;
    s32 index = (s32)n->declarations.count;
    array_add(&n->declarations, Name_Declaration{decl, at, (s32)name.count, kind, -1});
    Declaration_Key k;
    table_put(&n->by_name, string_copy(&n->arena, key_make(&k, at, name)), index);
    key_free(&k);
    return index;
}

// The declaration of the index `decl` stands for (declare: the one at its
// name's place); -1 for a node that declares no name. One no walk met (a
// case's it, which no child holds, in an instance's body; the guessed it
// of a switch with no type to go by) is recorded as it's first reached,
// when its name is written at its place or it is a variable, which may be
// an implicit it.
static s32 declaration_of(Names *n, Ast *decl) {
    Position at;
    String name = declared_name(n, decl, &at);
    if (!name.count) return -1;
    s32 known = find_declaration(n, at, name);
    if (known >= 0) return known;
    if (decl->kind != AST_VAR && !written_at(n, at, name)) return -1;
    return declare(n, decl, kind_of(n, decl));
}

// The walk over the tree.

struct Names_Walk {
    Names *n;
    bool references;  // the second pass: the references; the first records the declarations
    u8 flags;         // the references' Name_Flags: NAME_DEPENDENT in the instances
    // What the first pass learns of the variables a statement declares
    // other than an Ast_Var of its own, by the variable's place (place_key):
    // the place it's visible from (visible_from), the end of its multiple
    // declaration, broken statement or broken header (an if's, a while's, a
    // switch's or a push_context's), or {} for a for's broken header's,
    // visible from its scope's start. A clone's (a shadow's) variable is at
    // its generic's place, so it finds its generic's.
    Table<Position> statement_ends;
    // Where each case's scope ends, by the case's place (place_key), as the
    // second pass notes it (note_case_ends).
    Table<Position> case_ends;
};

// Records a reference to `decl` where `name` is written at `at`, in the
// second pass: only when the name is written there, no reference is there
// already (the first wins), and `decl` is a declaration of the index, one
// not at `at` itself (a declaration's own name is no reference).
static void refer(Names_Walk *w, Position at, String name, Ast *decl) {
    Names *n = w->n;
    if (!w->references || !decl || !written_at(n, at, name)) return;
    s32 bytes[3];
    if (table_get(&n->by_reference, place_key(at, bytes))) return;
    s32 index = declaration_of(n, decl);
    if (index < 0) return;
    Name_Declaration *d = &n->declarations[index];
    if (d->name.file == at.file && d->name.line == at.line && d->name.col == at.col) return;
    u8 flags = w->flags;
    Position declared;
    String declared_as = declared_name(n, d->decl, &declared);
    if (!written_at(n, d->name, declared_as)) flags |= NAME_IMPLICIT;
    s32 reference = (s32)n->references.count;
    array_add(&n->references, Name_Reference{at, (s32)name.count, index, flags});
    table_put(&n->by_reference, string_copy(&n->arena, place_key(at, bytes)), reference);
}

// The field of struct s at `index` in its type's fields (Ast_Field.index);
// null for none.
static Ast_Field *field_of(Ast_Struct *s, s64 index) {
    if (!s || index < 0) return nullptr;
    for (s64 i = 0; i < s->fields.count; i++) {
        if (s->fields[i]->index == index) return s->fields[i];
    }
    return nullptr;
}

// The struct type t is, or points at (p.x is p.*.x); null for any other.
static Ast_Struct *struct_of(Type *t) {
    if (t && t->kind == TYPE_POINTER) t = t->pointee;
    return t && t->kind == TYPE_STRUCT ? t->decl : nullptr;
}

// The member of enum type, or tagged union type, t named `name`; null for
// none.
static Ast *member_named(Type *t, String name) {
    if (t && t->kind == TYPE_ENUM && t->enum_decl) {
        Ast_Enum *e = t->enum_decl;
        for (s64 i = 0; i < e->members.count; i++) {
            if (string_eq(e->members[i]->name, name)) return e->members[i];
        }
    }
    Ast_Struct *s = struct_of(t);
    if (s && s->is_tagged) {
        for (s64 i = 0; i < s->fields.count; i++) {
            if (string_eq(s->fields[i]->name, name)) return s->fields[i];
        }
    }
    return nullptr;
}

// What's written. A generic's shadow can't type a value whose type is an
// instance of a generic struct it can't find (check_generic.cpp's
// check_struct_instance makes none there): Box(T) with T bound to nothing,
// or Box(int) when nothing else in the program wrote it. Its members and
// its literal's field names are then linked by what's written: the struct
// the value's written type names, and its field of the name. That is the
// generic struct's own field, whatever its arguments, as every instance's
// is (a clone's field stands for the generic's: declare), so the link
// depends on no parameter and isn't marked dependent. The same reading
// links an enum's member, E.X, whose operand names the enum but has no
// type: in a generic struct's own field's type, which only its instances
// check (check_generic.cpp's link_field_names linked the names in it).

// How deep written_type follows a value to what's written: a variable's
// value may be another variable's, which is checked no deeper.
const s32 WRITTEN_DEPTH = 32;

// The written type of value e, as far as what's written says: a
// parameter's or a variable's own type (a := variable's, its value's), a
// field's (a member's, the field written_field finds), a cast's, a struct
// literal's, the one result of a procedure called by its name, an
// element's (a[i]: the array's, view's or resizable array's element; a
// pointer's, C's p[i], what it points at) and what a pointer points at
// (p.*). A value's address, *v, is taken to be v's, which a member reads
// as it reads a pointer to it: a member reaches its struct through one
// pointer at most (written_struct), so the address of a pointer is none of
// these. Null for anything else, a using parameter's field
// (Ast_Name.through) among them.
static Ast_Type *written_type(Ast *e, s32 depth);

// The struct written type t names, through `pointers` pointers at most (a
// member's operand, p.x, through one, as the checker's struct_of; a
// literal's type, through none): a struct's name, a generic struct's
// instance (Ast_Type.decl, the generic), or an alias of either (its
// Ast_Alias's type); null for any other.
static Ast_Struct *written_struct(Ast_Type *t, s32 pointers) {
    for (s32 i = 0; i < pointers && t && t->kind == AST_TYPE_POINTER; i++) t = t->pointee;
    if (!t || (t->kind != AST_TYPE_NAME && t->kind != AST_TYPE_INSTANCE) || !t->decl) return nullptr;
    if (t->decl->kind == AST_STRUCT) return (Ast_Struct *)t->decl;
    if (t->decl->kind == AST_ALIAS) return struct_of(((Ast_Alias *)t->decl)->aliased);
    return nullptr;
}

// The field of struct s named `name` among its own, its anonymous members'
// at any depth included (Ast_Field.anonymous): where a member's name is
// found first, before any using field's struct (check_expr.cpp's
// find_through_using), so it's the one every instance finds; null when
// none of them has it, as one a using field reaches, which may depend on
// the instance.
static Ast_Field *own_field_named(Ast_Struct *s, String name, s32 depth) {
    if (!s || !name.count || depth > WRITTEN_DEPTH) return nullptr;
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->anonymous) {
            Ast_Field *inside = own_field_named(field->anonymous, name, depth + 1);
            if (inside) return inside;
        } else if (string_eq(field->name, name)) {
            return field;
        }
    }
    return nullptr;
}

// The field member m names, found by its operand's written type, for a
// member whose operand has no type (above); null for none.
static Ast_Field *written_field(Ast_Member *m, s32 depth) {
    if (m->operand->type || depth > WRITTEN_DEPTH) return nullptr;
    return own_field_named(written_struct(written_type(m->operand, depth + 1), 1), m->name, 0);
}

static Ast_Type *written_type(Ast *e, s32 depth) {
    if (!e || depth > WRITTEN_DEPTH) return nullptr;
    switch (e->kind) {
    case AST_NAME: {
        Ast_Name *name = (Ast_Name *)e;
        if (!name->decl || name->through) return nullptr;
        if (name->decl->kind == AST_PARAM) {
            Ast_Param *param = (Ast_Param *)name->decl;
            return param->is_variadic ? nullptr : param->type_expr;  // ..T's is []T, written T
        }
        if (name->decl->kind != AST_VAR) return nullptr;
        Ast_Var *var = (Ast_Var *)name->decl;
        return var->type_expr ? var->type_expr : written_type(var->value, depth + 1);
    }
    case AST_MEMBER: {
        Ast_Member *m = (Ast_Member *)e;
        Ast_Field *field = written_field(m, depth);
        if (!field && !m->of_enum && !m->of_tagged) field = field_of(struct_of(m->operand->type), m->index);
        return field ? field->type_expr : nullptr;
    }
    case AST_CAST: return ((Ast_Cast *)e)->type_expr;
    case AST_LITERAL: return ((Ast_Literal *)e)->is_array ? nullptr : ((Ast_Literal *)e)->type_expr;
    case AST_DEREF: {
        Ast_Type *t = written_type(((Ast_Deref *)e)->operand, depth + 1);
        return t && t->kind == AST_TYPE_POINTER ? t->pointee : nullptr;
    }
    case AST_UNARY: {
        Ast_Unary *unary = (Ast_Unary *)e;
        Ast_Type *t = unary->op == TOKEN_STAR ? written_type(unary->operand, depth + 1) : nullptr;
        return t && t->kind != AST_TYPE_POINTER ? t : nullptr;
    }
    case AST_INDEX: {
        Ast_Type *t = written_type(((Ast_Index *)e)->operand, depth + 1);
        if (!t) return nullptr;
        if (t->kind == AST_TYPE_ARRAY || t->kind == AST_TYPE_VIEW || t->kind == AST_TYPE_RESIZABLE) return t->element;
        return t->kind == AST_TYPE_POINTER ? t->pointee : nullptr;
    }
    case AST_CALL: {
        Ast *callee = ((Ast_Call *)e)->callee;
        Ast *decl = callee->kind == AST_NAME && !((Ast_Name *)callee)->through ? ((Ast_Name *)callee)->decl : nullptr;
        if (!decl || decl->kind != AST_PROC || ((Ast_Proc *)decl)->results.count != 1) return nullptr;
        return ((Ast_Proc *)decl)->results[0];
    }
    default: return nullptr;
    }
}

// E.X with no type whose operand's name means enum E (Ast_Name.decl, as
// link_field_names left it): X, E's member; null for none.
static Ast *written_enum_member(Ast_Member *m) {
    if (m->operand->kind != AST_NAME) return nullptr;
    Ast *decl = ((Ast_Name *)m->operand)->decl;
    if (!decl || decl->kind != AST_ENUM) return nullptr;
    Ast_Enum *e = (Ast_Enum *)decl;
    for (s64 i = 0; i < e->members.count; i++) {
        if (string_eq(e->members[i]->name, m->name)) return e->members[i];
    }
    return nullptr;
}

// The field names of struct literal `literal`, which has no struct for its
// type, linked to struct s's own fields of their names (own_field_named);
// nothing for no s, or for an array's literal.
static void refer_written_fields(Names_Walk *w, Ast_Literal *literal, Ast_Struct *s) {
    if (literal->is_array) return;
    s64 count = literal->names.count;
    if (literal->name_positions.count < count) count = literal->name_positions.count;
    for (s64 i = 0; s && i < count; i++) {
        refer(w, literal->name_positions[i], literal->names[i], own_field_named(s, literal->names[i], 0));
    }
}

// Whether value is .{...}, a struct literal with no type written, that has
// no struct for its type: its field names link by the type of what it's
// given to, a variable or an assignment's target.
static bool written_untyped_literal(Ast *value) {
    if (!value || value->kind != AST_LITERAL) return false;
    Ast_Literal *literal = (Ast_Literal *)value;
    return !literal->type_expr && !literal->is_array && !struct_of(literal->type);
}

static void walk(Ast *node, void *data);

// Notes, in the first pass, the place variable `var` of a statement is
// visible from (Names_Walk.statement_ends), unless a walk noted it already:
// a for's broken header, met before the Ast_Error it holds, has its names'.
static void note_statement_end(Names_Walk *w, Ast_Var *var, Position from) {
    s32 bytes[3];
    String key = place_key(var->pos, bytes);
    if (!table_get(&w->statement_ends, key)) table_put(&w->statement_ends, string_copy(&w->n->arena, key), from);
}

// The declarations node itself makes, in the first pass. An enum's members
// are enum members, recorded with it; a case's it, which no child holds, is
// recorded with its case. And the places the variables of a multiple
// declaration, a broken statement and a broken header are visible from, for
// the scopes (statement_ends).
static void declare_node(Names_Walk *w, Ast *node) {
    Names *n = w->n;
    switch (node->kind) {
    case AST_MULTI_VAR: {
        Ast_Multi_Var *multi = (Ast_Multi_Var *)node;
        for (s64 i = 0; i < multi->vars.count; i++) note_statement_end(w, multi->vars[i], multi->span_end);
        break;
    }
    case AST_FOR: {
        Ast *header = ((Ast_For *)node)->sequence;
        if (!header || header->kind != AST_ERROR) break;
        Array<Ast_Var *> &guesses = ((Ast_Error *)header)->declares;
        for (s64 i = 0; i < guesses.count; i++) note_statement_end(w, guesses[i], {});
        break;
    }
    case AST_ERROR: {
        Array<Ast_Var *> &guesses = ((Ast_Error *)node)->declares;
        for (s64 i = 0; i < guesses.count; i++) note_statement_end(w, guesses[i], node->span_end);
        break;
    }
    case AST_PROC:
    case AST_PARAM:
    case AST_VAR:
    case AST_CONST:
    case AST_STRUCT:
    case AST_FIELD:
    case AST_LIBRARY:
    case AST_LOAD: declare(n, node, kind_of(n, node)); break;
    case AST_TYPE_NAME:
        if (((Ast_Type *)node)->declares) declare(n, node, NAME_PARAMETER);
        break;
    case AST_ENUM: {
        Ast_Enum *e = (Ast_Enum *)node;
        declare(n, e, NAME_ENUM);
        for (s64 i = 0; i < e->members.count; i++) declare(n, e->members[i], NAME_ENUM_MEMBER);
        break;
    }
    case AST_CASE: {
        Ast_Case *k = (Ast_Case *)node;
        if (k->it) declare(n, k->it, NAME_LOCAL);
        break;
    }
    default: break;
    }
}

// The string of a #load or an #import, in the first pass: from its
// opening quote to just past its closing one (lex_token_end), naming the
// module's module.rig for an import (or a #load of a module's module.rig,
// which imports it too), the file otherwise; nothing when the load failed.
static void load_string(Names *n, Ast_Load *load, Ast_File *file) {
    s32 target = load->file;
    if (load->imports >= 0 && load->imports < file->scopes.count) target = file->scopes[load->imports].module_file;
    s64 offset = offset_of(n, load->path_pos);
    String text = offset >= 0 ? n->d->files[load->path_pos.file].text : String{};
    if (target < 0 || offset < 0 || offset >= text.count || text.data[offset] != '"') return;
    s32 end = lex_token_end(text, load->path_pos);
    array_add(&n->strings, Name_String{load->path_pos, end - load->path_pos.col, target});
}

// Notes where the scope of each case of switch `s` ends, in the second pass
// (Names_Walk.case_ends): at the next case's 'case', the last case's at the
// switch's '}', so text typed after a case's last statement is in the
// case's scope, as the language server's completion asks there. A switch
// whose '}' was never read (Ast_Switch.end) ends its last case where the
// case ends.
static void note_case_ends(Names_Walk *w, Ast_Switch *s) {
    bool closed = s->end.line && position_before(s->end, s->span_end);
    for (s64 i = 0; i < s->cases.count; i++) {
        Ast_Case *k = s->cases[i];
        Position end = i + 1 < s->cases.count ? s->cases[i + 1]->start : closed ? s->end : k->span_end;
        s32 bytes[3];
        String key = place_key(k->pos, bytes);
        if (!table_get(&w->case_ends, key)) table_put(&w->case_ends, string_copy(&w->n->arena, key), end);
    }
}

// The references node itself makes, in the second pass.
static void refer_node(Names_Walk *w, Ast *node) {
    switch (node->kind) {
    case AST_NAME: {
        // A using parameter's field (Ast_Name.through) means the chain of
        // members it reaches, whose decl is the parameter: each member of
        // the chain whose name is written here links instead.
        // A name that means its decl through something else, which the
        // decl's own name isn't, links through that or not at all: the
        // enum or union an alias names (T.A, M.A: the member's
        // operand_alias, linked first), or a using parameter's field whose
        // chain was never made, its mistake said (a default value's).
        Ast_Name *name = (Ast_Name *)node;
        Position declared;
        if (name->through) {
            walk(name->through, w);
        } else if (name->decl && string_eq(declared_name(w->n, name->decl, &declared), name->name)) {
            refer(w, name->pos, name->name, name->decl);
        }
        if (name->module) refer(w, name->module_pos, name->module->alias, name->module);
        break;
    }
    case AST_MEMBER: {
        Ast_Member *m = (Ast_Member *)node;
        Ast *field = nullptr;
        if (m->of_enum) {
            if (m->index >= 0 && m->index < m->of_enum->members.count) field = m->of_enum->members[m->index];
        } else if (m->of_tagged) {
            field = field_of(m->of_tagged, m->index);
        } else {
            field = field_of(struct_of(m->operand->type), m->index);
            if (!field) field = written_field(m, 0);
            if (!field && !m->operand->type) field = written_enum_member(m);
        }
        refer(w, m->pos, m->name, field);
        if (m->operand_alias && m->operand->kind == AST_NAME) {
            refer(w, m->operand->pos, ((Ast_Name *)m->operand)->name, m->operand_alias);
        }
        break;
    }
    case AST_DOT_NAME: {
        Ast_Dot_Name *dot = (Ast_Dot_Name *)node;
        refer(w, dot->name_pos, dot->name, member_named(dot->type, dot->name));
        break;
    }
    case AST_LITERAL: {
        Ast_Literal *literal = (Ast_Literal *)node;
        Ast_Struct *s = struct_of(literal->type);
        s64 count = literal->names.count;
        if (literal->name_positions.count < count) count = literal->name_positions.count;
        if (literal->fields.count < count) count = literal->fields.count;
        for (s64 i = 0; s && i < count; i++) {
            refer(w, literal->name_positions[i], literal->names[i], field_of(s, literal->fields[i]));
        }
        // One with no struct for its type, its struct written
        // (Box(int).{count = 1}) or, for .{count = 1}, which stays untyped
        // (type_untyped_literal), its variable's (walked at the variable).
        if (!s) refer_written_fields(w, literal, written_struct(literal->type_expr, 0));
        break;
    }
    case AST_VAR: {
        // local: Box(int) = .{count = 1}; with no struct for the literal's
        // type: its names by the variable's written type (above). Only for
        // .{...}: a literal with its type written links by that.
        Ast_Var *var = (Ast_Var *)node;
        if (written_untyped_literal(var->value)) {
            refer_written_fields(w, (Ast_Literal *)var->value, written_struct(var->type_expr, 0));
        }
        break;
    }
    case AST_ASSIGN: {
        // local = .{count = 1}; the same, by its target's written type.
        Ast_Assign *assign = (Ast_Assign *)node;
        if (assign->targets.count == 1 && written_untyped_literal(assign->value)) {
            refer_written_fields(w, (Ast_Literal *)assign->value,
                                 written_struct(written_type(assign->targets[0], 0), 0));
        }
        break;
    }
    case AST_SWITCH: {
        // A tagged union's case names its member (Ast_Case.member): .circle,
        // or Shape.circle, which links as any member.
        Ast_Switch *s = (Ast_Switch *)node;
        note_case_ends(w, s);
        Ast_Struct *tagged = s->value ? struct_of(s->value->type) : nullptr;
        if (!tagged || !tagged->is_tagged) break;
        for (s64 i = 0; i < s->cases.count; i++) {
            Ast_Case *k = s->cases[i];
            if (k->member < 0 || !k->value || k->value->kind != AST_DOT_NAME) continue;
            Ast_Dot_Name *dot = (Ast_Dot_Name *)k->value;
            refer(w, dot->name_pos, dot->name, field_of(tagged, k->member));
        }
        break;
    }
    case AST_CALL: {
        // A generic's call's baked arguments, which args no longer holds
        // (Ast_Call.baked).
        Ast_Call *call = (Ast_Call *)node;
        for (s64 i = 0; i < call->baked.count; i++) walk(call->baked[i], w);
        break;
    }
    case AST_PROC: {
        Ast_Proc *proc = (Ast_Proc *)node;
        if (proc->library) refer(w, proc->library_pos, proc->foreign_library, proc->library);
        break;
    }
    case AST_TYPE_NAME:
    case AST_TYPE_INSTANCE: {
        Ast_Type *type = (Ast_Type *)node;
        refer(w, type->pos, type->name, type->decl);
        if (type->qualifier_decl) refer(w, type->qualifier_pos, type->qualifier, type->qualifier_decl);
        break;
    }
    default: break;
    }
}

// Walks node and all it holds (ast_each_child), following an if's or an
// #if's arms along a loop (ast_next_arm), so a long chain costs no depth.
static void walk(Ast *node, void *data) {
    Names_Walk *w = (Names_Walk *)data;
    for (Ast *arm = node; arm; arm = ast_next_arm(arm)) {
        if (w->references) {
            refer_node(w, arm);
        } else {
            declare_node(w, arm);
        }
        ast_each_child(arm, walk, w);
    }
}

// A #modify block (Ast_Proc.modify, Ast_Struct.modify), the generic's own
// code, checked once: its procedure.
static void walk_modify(Names_Walk *w, Ast_Modify *modify) {
    if (modify) walk(modify->proc, w);
}

// One pass over the program, in names_build's order: the generics as
// written, then the checked code, then (references only: a clone declares
// what its generic does) the generics' shadows, then the instances, marked
// dependent.
static void walk_program(Names_Walk *w, Ast_File *file) {
    w->flags = 0;
    for (s64 i = 0; i < file->procs.count; i++) {
        if (file->procs[i]->is_generic) walk(file->procs[i], w);
    }
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *g = file->globals[i];
        if (g->kind == AST_STRUCT && ((Ast_Struct *)g)->is_generic) walk(g, w);
    }
    for (s64 i = 0; i < file->procs.count; i++) {
        Ast_Proc *proc = file->procs[i];
        if (proc->is_generic) {
            walk_modify(w, proc->modify);
        } else if (proc == file->made_main) {
            // rig test's made main (Ast_File.made_main) declares no name, as
            // the checker has it: at the main file's 1:1, it would be taken
            // for a main written there. What it holds is walked.
            ast_each_child(proc, walk, w);
        } else {
            walk(proc, w);
        }
    }
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *g = file->globals[i];
        if (g->kind == AST_STRUCT && ((Ast_Struct *)g)->is_generic) {
            walk_modify(w, ((Ast_Struct *)g)->modify);
        } else {
            walk(g, w);
        }
    }
    for (s64 i = 0; i < file->runs.count; i++) walk(file->runs[i], w);
    for (s64 i = 0; i < file->loads.count; i++) walk(file->loads[i], w);
    // The top-level #ifs, for their conditions, and the branches not
    // taken: the taken one's declarations, among the globals already, are
    // known.
    for (s64 i = 0; i < file->ifs.count; i++) walk(file->ifs[i], w);
    if (!w->references) return;
    // The generics' shadows (Ast_File.shadows): what doesn't depend on
    // their parameters, as anywhere else. What does depends on them, and
    // only an instance links it.
    for (s64 i = 0; i < file->shadows.count; i++) walk(file->shadows[i]->proc, w);
    w->flags = NAME_DEPENDENT;
    for (s64 i = 0; i < file->instances.count; i++) walk(file->instances[i]->proc, w);
    for (s64 i = 0; i < file->struct_instances.count; i++) walk(file->struct_instances[i]->structure, w);
    w->flags = 0;
}

// Scopes.

// The range of the scope `owner` owns (names.h's Scopes): its body's for a
// procedure with one, a for or a while, its statement's for a defer, a
// case's own, or its block's (a tagged union's `case;` scopes its block,
// which starts at the 'case' too), on to where `case_ends` has it end
// (note_case_ends), its own for any other. False for a node with no range.
static bool scope_range(Table<Position> *case_ends, Ast *owner, Position *start, Position *end) {
    Ast *range = owner;
    switch (owner->kind) {
    case AST_PROC:
        if (((Ast_Proc *)owner)->body) range = ((Ast_Proc *)owner)->body;
        break;
    case AST_FOR: range = ((Ast_For *)owner)->body; break;
    case AST_WHILE: range = ((Ast_While *)owner)->body; break;
    case AST_DEFER: range = ((Ast_Defer *)owner)->statement; break;
    default: break;
    }
    if (!range || range->start.line < 1 || range->span_end.line < 1) return false;
    *start = range->start;
    *end = range->span_end;
    if (owner->kind == AST_CASE || owner->kind == AST_BLOCK) {
        s32 bytes[3];
        Position *noted = table_get(case_ends, place_key(owner->pos, bytes));
        if (noted) *end = *noted;
    }
    return true;
}

// What names_build knows of the scopes as it makes them: each one's index,
// by its range's five numbers (file, then each end's line and column), so
// owners of one range are one scope.
struct Scopes_Made {
    Names *n;
    Table<Position> *case_ends;  // Names_Walk.case_ends
    Table<s32> by_range;
};

static String range_key(Position start, Position end, s32 bytes[5]) {
    bytes[0] = start.file;
    bytes[1] = start.line;
    bytes[2] = start.col;
    bytes[3] = end.line;
    bytes[4] = end.col;
    return {(u8 *)bytes, 5 * (s64)sizeof(s32)};
}

// The index of the scope `owner` owns; -1 for none made, or one with no
// range.
static s32 scope_owned_by(Scopes_Made *made, Ast *owner) {
    Position start, end;
    if (!owner || !scope_range(made->case_ends, owner, &start, &end)) return -1;
    s32 bytes[5];
    s32 *found = table_get(&made->by_range, range_key(start, end, bytes));
    return found ? *found : -1;
}

// Makes the scope of kept scope `kept`, unless one of its range is made
// already: its parent the scope of its outer owner, which is opened, and so
// made, first.
static void make_scope(Scopes_Made *made, Kept_Scope kept) {
    Names *n = made->n;
    Position start, end;
    if (!scope_range(made->case_ends, kept.owner, &start, &end)) return;
    s32 bytes[5];
    String key = range_key(start, end, bytes);
    if (table_get(&made->by_range, key)) return;
    s32 index = (s32)n->scopes.count;
    array_add(&n->scopes, Name_Scope{start, end, scope_owned_by(made, kept.outer), {}});
    table_put(&made->by_range, string_copy(&n->arena, key), index);
}

// The place declaration `decl`, in a scope starting at `start`, is visible
// from (names.h's Scopes): a statement's declaration from its end, a
// variable of a statement other than its own Ast_Var as the first pass
// noted (statement_ends); anything else, a parameter, a binding, an
// iterator, a case's it, a #modify block's variable (the checker's, with no
// range), from the start.
static Position visible_from(Names_Walk *w, Ast *decl, Position start) {
    s32 bytes[3];
    Position *noted = table_get(&w->statement_ends, place_key(decl->pos, bytes));
    if (noted) return noted->line ? *noted : start;
    if (decl->kind == AST_VAR && (((Ast_Var *)decl)->is_iterator || ((Ast_Var *)decl)->is_case_member)) return start;
    if ((decl->kind == AST_VAR || decl->kind == AST_CONST) && decl->span_end.line) return decl->span_end;
    return start;
}

// The scopes the checker kept (Ast_File.kept_scopes), in the order opened,
// then what it declared in each (kept_declarations): each declaration of
// the index in every scope that holds it, once in each, though two owners
// of one range declared it (a procedure's parameters, which its default
// values' scope and its body's both declare); a generic's $T, which its
// #modify block's scope and its shadow's body's both hold, in both. Its
// own scope (Name_Declaration.scope) is the first.
static void make_scopes(Names_Walk *w, Ast_File *file) {
    Names *n = w->n;
    Scopes_Made made = {n, &w->case_ends, {}};
    Table<bool> listed = {};  // each scope's declarations so far, by scope and declaration
    for (s64 i = 0; i < file->kept_scopes.count; i++) make_scope(&made, file->kept_scopes[i]);
    for (s64 i = 0; i < file->kept_declarations.count; i++) {
        Kept_Declaration kept = file->kept_declarations[i];
        s32 scope = scope_owned_by(&made, kept.owner);
        s32 declaration = scope >= 0 ? declaration_of(n, kept.decl) : -1;
        if (declaration < 0) continue;
        s32 bytes[2] = {scope, declaration};
        String key = {(u8 *)bytes, (s64)sizeof bytes};
        if (table_get(&listed, key)) continue;
        table_put(&listed, string_copy(&n->arena, key), true);
        if (n->declarations[declaration].scope < 0) n->declarations[declaration].scope = scope;
        Name_Scope *s = &n->scopes[scope];
        array_add(&s->names, Name_Visible{declaration, visible_from(w, kept.decl, s->start)});
    }
    table_free(&listed);
    table_free(&made.by_range);
}

// Code never checked (names.h's Unchecked).

// What the walk for the #if branches never checked knows: the branches the
// clones of a generic took, its shadow and its instances (a generic's own
// tree is never checked, so its #ifs decide nothing), the conditions they
// checked, and the branches recorded so far, each by its range
// (range_key): a clone's branch or condition has its generic's. A
// top-level #if's branch taken holds declarations the program's lists hold
// too, and a top-level #if nested in it is in Ast_File.ifs too, so a
// branch may be met twice: it's recorded once.
struct Branches {
    Names *n;
    bool clones;            // walking the clones, noting the branches they took and the conditions checked
    Table<bool> taken;
    Table<bool> conditions;
    Table<bool> recorded;
};

// Notes node's range in table t, once.
static void note_range(Branches *b, Table<bool> *t, Ast *node) {
    if (!node || node->start.line < 1) return;
    s32 bytes[5];
    String key = range_key(node->start, node->span_end, bytes);
    if (!table_get(t, key)) table_put(t, string_copy(&b->n->arena, key), true);
}

// Whether node's range is noted in table t.
static bool noted_range(Table<bool> *t, Ast *node) {
    s32 bytes[5];
    return node && node->start.line >= 1 && table_get(t, range_key(node->start, node->span_end, bytes));
}

static void branch_walk(Ast *node, void *data);

// Branch `block` of the #if chain `first` begins: walked on when it was
// checked (the branch the #if took, or for a generic's own #if, one a
// clone took); recorded otherwise, all it holds with it. An arm's branch
// whose condition was never checked either (`condition`, an arm after the
// true one or the one that failed, or any of an #if never reached) is
// recorded from its condition, which links nothing; else from its '{'.
static void branch(Branches *b, Ast_If_Directive *first, Ast *block, Ast *condition) {
    if (!block || block->start.line < 1) return;
    s32 bytes[5];
    String key = range_key(block->start, block->span_end, bytes);
    bool checked = first->decided ? first->taken == block : table_get(&b->taken, key) != nullptr;
    if (checked) {
        branch_walk(block, b);
    } else if (!table_get(&b->recorded, key)) {
        table_put(&b->recorded, string_copy(&b->n->arena, key), true);
        Position start = condition && condition->start.line >= 1 ? condition->start : block->start;
        array_add(&b->n->unchecked, Name_Range{start, block->span_end});
    }
}

// Walks node and all it holds: noting each #if's branch taken and the
// conditions checked, for the clones; else following each #if's branches
// (branch), an arm's then_block and the last else block, along a loop
// (ast_next_arm).
static void branch_walk(Ast *node, void *data) {
    Branches *b = (Branches *)data;
    if (node->kind != AST_IF_DIRECTIVE) {
        ast_each_child(node, branch_walk, b);
        return;
    }
    Ast_If_Directive *first = (Ast_If_Directive *)node;
    if (b->clones) note_range(b, &b->taken, first->taken);
    s32 index = 0;
    for (Ast *arm = first; arm; arm = ast_next_arm(arm), index++) {
        Ast_If_Directive *directive = (Ast_If_Directive *)arm;
        Ast *last = ast_next_arm(arm) ? nullptr : directive->else_part;
        if (b->clones) {
            if (first->decided && index < first->checked) note_range(b, &b->conditions, directive->condition);
            branch_walk(directive->then_block, b);
            if (last) branch_walk(last, b);
        } else {
            bool checked = first->decided ? index < first->checked : noted_range(&b->conditions, directive->condition);
            branch(b, first, directive->then_block, checked ? nullptr : directive->condition);
            branch(b, first, last, nullptr);
        }
    }
}

// The #if branches never checked (Names.unchecked): the clones' first, for
// the branches they took; then the program's code, as walk_program walks
// it, the generics as written and their #modify blocks, the rest as
// checked.
static void find_unchecked(Names *n, Ast_File *file) {
    Branches b = {n, true, {}, {}, {}};
    for (s64 i = 0; i < file->shadows.count; i++) branch_walk(file->shadows[i]->proc, &b);
    for (s64 i = 0; i < file->instances.count; i++) branch_walk(file->instances[i]->proc, &b);
    b.clones = false;
    for (s64 i = 0; i < file->procs.count; i++) {
        Ast_Proc *proc = file->procs[i];
        branch_walk(proc, &b);
        if (proc->modify) branch_walk(proc->modify->proc, &b);
    }
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *g = file->globals[i];
        branch_walk(g, &b);
        if (g->kind == AST_STRUCT && ((Ast_Struct *)g)->modify) branch_walk(((Ast_Struct *)g)->modify->proc, &b);
    }
    for (s64 i = 0; i < file->runs.count; i++) branch_walk(file->runs[i], &b);
    for (s64 i = 0; i < file->ifs.count; i++) branch_walk(file->ifs[i], &b);
    table_free(&b.taken);
    table_free(&b.conditions);
    table_free(&b.recorded);
}

void names_build(Names *n, Ast_File *file, Diagnostics *d) {
    n->d = d;
    Names_Walk w = {n, false, 0, {}, {}};
    walk_program(&w, file);
    for (s64 i = 0; i < file->loads.count; i++) load_string(n, file->loads[i], file);
    w.references = true;
    walk_program(&w, file);
    make_scopes(&w, file);
    find_unchecked(n, file);
    table_free(&w.statement_ends);
    table_free(&w.case_ends);
}

s32 names_declaration_at(Names *n, Position at) {
    s32 bytes[3];
    s32 *reference = table_get(&n->by_reference, place_key(at, bytes));
    if (reference) return n->references[*reference].declaration;
    // A declaration's own name: the identifier there.
    s64 offset = offset_of(n, at);
    if (offset < 0) return -1;
    String text = n->d->files[at.file].text;
    s32 end = lex_token_end(text, at);
    if (offset + (end - at.col) > text.count) return -1;
    return find_declaration(n, at, string_slice(text, offset, end - at.col));
}

// Comments.

// The comment above the declaration at column `col` of the line that starts
// at byte `line` of `text`, whose line 1 starts at `lowest` (after a
// byte-order mark): its range, as names_comment_range gives it. False when
// it has none, or the declaration doesn't start its line.
static bool comment_range(String text, s64 lowest, s64 line, s32 col, s64 *from, s64 *to) {
    for (s64 i = line; i < line + col - 1 && i < text.count; i++) {
        if (!blank(text.data[i])) return false;  // the declaration doesn't start its line
    }
    // Up from the line above, while each line's first characters other
    // than blanks are //: `first` is where the run's first line starts.
    s64 first = line;
    while (first > lowest) {
        s64 above = first - 1;  // the '\n' that ends the line above
        while (above > lowest && text.data[above - 1] != '\n') above--;
        s64 i = above;
        while (i < first && blank(text.data[i])) i++;
        if (i + 1 >= first || text.data[i] != '/' || text.data[i + 1] != '/') break;
        first = above;
    }
    if (first == line) return false;
    // From the first line's //, to the last line's end: before the '\n'
    // that ends it, and a '\r' before that.
    while (blank(text.data[first])) first++;
    s64 end = line - 1;
    if (end > first && text.data[end - 1] == '\r') end--;
    *from = first;
    *to = end;
    return true;
}

bool names_comment_range(Names *n, Position start, s64 *from, s64 *to) {
    // A node the checker made, at no place, or at none of the file's lines.
    if (offset_of(n, start) < 0) return false;
    Array<s64> *starts = line_starts_of(n, start.file);
    return comment_range(n->d->files[start.file].text, (*starts)[0], (*starts)[start.line - 1], start.col, from, to);
}

String names_comment_text(Arena *a, String text, s64 from, s64 to) {
    // Each line, without its blanks, its // and one space after it.
    Array<u8> out = {};
    for (s64 at = from; at < to;) {
        s64 end = at;
        while (end < to && text.data[end] != '\n') end++;
        s64 i = at;
        while (i < end && blank(text.data[i])) i++;
        i += 2;
        if (i < end && text.data[i] == ' ') i++;
        s64 stop = end > i && text.data[end - 1] == '\r' ? end - 1 : end;
        if (out.count) array_add(&out, (u8)'\n');  // a run's first lines, if empty, are left out
        for (; i < stop; i++) array_add(&out, text.data[i]);
        at = end + 1;
    }
    String comment = string_copy(a, {out.data, out.count});
    array_free(&out);
    return comment;
}

String names_comment(Arena *a, String text, Position start) {
    if (start.line < 1 || start.col < 1) return {};  // a node the checker made, at no place
    s64 from = 0, to = 0;
    if (!comment_range(text, diag_line_start(text, 1), diag_line_start(text, start.line), start.col, &from, &to)) {
        return {};
    }
    return names_comment_text(a, text, from, to);
}

// The dump.

const char *names_kind(Name_Kind kind) {
    switch (kind) {
    case NAME_PROCEDURE: return "procedure";
    case NAME_STRUCT: return "struct";
    case NAME_UNION: return "union";
    case NAME_ENUM: return "enum";
    case NAME_ENUM_MEMBER: return "enum member";
    case NAME_FIELD: return "field";
    case NAME_CONSTANT: return "constant";
    case NAME_GLOBAL: return "global";
    case NAME_LOCAL: return "local";
    case NAME_PARAMETER: return "parameter";
    case NAME_MODULE: return "module";
    case NAME_LIBRARY: return "library";
    }
    return "";
}

// One line of the dump, before it's written: a declaration's, a
// reference's or a string's, by its index in its list.
enum Dump_What : u8 { DUMP_DECLARATION, DUMP_REFERENCE, DUMP_STRING, DUMP_UNCHECKED };
struct Dump_Entry {
    Position at;
    Dump_What what;
    s32 index;
};

static int compare_entries(const void *x, const void *y) {
    const Dump_Entry *a = (const Dump_Entry *)x, *b = (const Dump_Entry *)y;
    if (a->at.line != b->at.line) return a->at.line < b->at.line ? -1 : 1;
    if (a->at.col != b->at.col) return a->at.col < b->at.col ? -1 : 1;
    return a->what < b->what ? -1 : a->what > b->what ? 1 : 0;
}

// How the dump names file `file`: relative to `here`, the current
// directory, with '/', when it's under it; else as the loader named it.
static String dump_path(Arena *a, Names *n, String here, s32 file) {
    String path = n->d->files[file].path;
    String absolute = path_absolute(a, here, path, HOST_IS_WINDOWS);
    if (absolute.count <= here.count + 1 || memcmp(absolute.data, here.data, (size_t)here.count) != 0) return path;
    u8 separator = absolute.data[here.count];
    if (separator != '/' && separator != '\\') return path;
    s64 count = absolute.count - here.count - 1;
    u8 *relative = arena_new_array<u8>(a, count);
    for (s64 i = 0; i < count; i++) {
        u8 c = absolute.data[here.count + 1 + i];
        relative[i] = c == '\\' ? (u8)'/' : c;
    }
    return {relative, count};
}

String names_dump(Arena *a, Names *n, s32 file) {
    Array<Dump_Entry> entries = {};
    for (s64 i = 0; i < n->declarations.count; i++) {
        Name_Declaration *d = &n->declarations[i];
        Position at;
        String name = declared_name(n, d->decl, &at);
        if (d->name.file == file && written_at(n, d->name, name)) {
            array_add(&entries, Dump_Entry{d->name, DUMP_DECLARATION, (s32)i});
        }
    }
    for (s64 i = 0; i < n->references.count; i++) {
        if (n->references[i].at.file == file) array_add(&entries, Dump_Entry{n->references[i].at, DUMP_REFERENCE, (s32)i});
    }
    for (s64 i = 0; i < n->strings.count; i++) {
        if (n->strings[i].at.file == file) array_add(&entries, Dump_Entry{n->strings[i].at, DUMP_STRING, (s32)i});
    }
    for (s64 i = 0; i < n->unchecked.count; i++) {
        if (n->unchecked[i].start.file == file) {
            array_add(&entries, Dump_Entry{n->unchecked[i].start, DUMP_UNCHECKED, (s32)i});
        }
    }
    if (entries.count) qsort(entries.data, (size_t)entries.count, sizeof(Dump_Entry), compare_entries);
    String here = os_current_directory(a);
    String text = n->d->files[file].text;
    Array<u8> out = {};
    for (s64 e = 0; e < entries.count; e++) {
        Dump_Entry *entry = &entries[e];
        Position at = entry->at;
        s32 length = 0;
        String line = {};
        if (entry->what == DUMP_DECLARATION) {
            Name_Declaration *d = &n->declarations[entry->index];
            length = d->length;
            String comment = names_comment(a, text, d->decl->start);
            line = string_printf(a, " " STR_FMT " declares %s\n", STR_ARG(string_slice(text, offset_of(n, at), length)),
                                 names_kind(d->kind));
            for (s64 i = 0; i < comment.count;) {
                s64 end = i;
                while (end < comment.count && comment.data[end] != '\n') end++;
                line = string_printf(a, STR_FMT "    // " STR_FMT "\n", STR_ARG(line),
                                     STR_ARG(string_slice(comment, i, end - i)));
                i = end + 1;
            }
        } else if (entry->what == DUMP_REFERENCE) {
            Name_Reference *r = &n->references[entry->index];
            Name_Declaration *d = &n->declarations[r->declaration];
            length = r->length;
            line = string_printf(a, " " STR_FMT " -> " STR_FMT ":%d:%d %s%s%s\n",
                                 STR_ARG(string_slice(text, offset_of(n, at), length)),
                                 STR_ARG(dump_path(a, n, here, d->name.file)), d->name.line, d->name.col,
                                 names_kind(d->kind), r->flags & NAME_DEPENDENT ? " dependent" : "",
                                 r->flags & NAME_IMPLICIT ? " implicit" : "");
        } else if (entry->what == DUMP_STRING) {
            Name_String *s = &n->strings[entry->index];
            length = s->length;
            line = string_printf(a, " " STR_FMT " -> " STR_FMT "\n", STR_ARG(string_slice(text, offset_of(n, at), length)),
                                 STR_ARG(dump_path(a, n, here, s->file)));
        } else {
            Name_Range *r = &n->unchecked[entry->index];
            String place = string_printf(a, "%d:%d-%d:%d unchecked\n", r->start.line, r->start.col, r->end.line,
                                         r->end.col);
            for (s64 i = 0; i < place.count; i++) array_add(&out, place.data[i]);
            continue;
        }
        String place = string_printf(a, "%d:%d-%d:%d", at.line, at.col, at.line, at.col + length);
        for (s64 i = 0; i < place.count; i++) array_add(&out, place.data[i]);
        for (s64 i = 0; i < line.count; i++) array_add(&out, line.data[i]);
    }
    String dump = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&entries);
    return dump;
}

// The scopes' dump: an index of Names.scopes, sorted by its scope's start,
// an outer scope (ending later) first when two start together.
struct Scope_Order {
    Names *n;
    s32 index;
};

static int compare_scopes(const void *x, const void *y) {
    const Scope_Order *a = (const Scope_Order *)x, *b = (const Scope_Order *)y;
    Name_Scope *p = &a->n->scopes[a->index], *q = &b->n->scopes[b->index];
    if (position_before(p->start, q->start)) return -1;
    if (position_before(q->start, p->start)) return 1;
    if (position_before(q->end, p->end)) return -1;
    if (position_before(p->end, q->end)) return 1;
    return a->index < b->index ? -1 : a->index > b->index ? 1 : 0;
}

String names_scopes_dump(Arena *a, Names *n, s32 file) {
    Array<Scope_Order> order = {};
    for (s64 i = 0; i < n->scopes.count; i++) {
        if (n->scopes[i].start.file == file) array_add(&order, Scope_Order{n, (s32)i});
    }
    if (order.count) qsort(order.data, (size_t)order.count, sizeof(Scope_Order), compare_scopes);
    Array<u8> out = {};
    for (s64 i = 0; i < order.count; i++) {
        Name_Scope *s = &n->scopes[order[i].index];
        String line = string_printf(a, "%d:%d-%d:%d in ", s->start.line, s->start.col, s->end.line, s->end.col);
        if (s->parent < 0) {
            line = string_printf(a, STR_FMT "the top level:", STR_ARG(line));
        } else {
            Name_Scope *p = &n->scopes[s->parent];
            line = string_printf(a, STR_FMT "%d:%d-%d:%d:", STR_ARG(line), p->start.line, p->start.col, p->end.line,
                                 p->end.col);
        }
        if (!s->names.count) line = string_printf(a, STR_FMT " (none)", STR_ARG(line));
        for (s64 j = 0; j < s->names.count; j++) {
            Name_Visible *v = &s->names[j];
            Name_Declaration *d = &n->declarations[v->declaration];
            Position at;
            String name = declared_name(n, d->decl, &at);
            line = string_printf(a, STR_FMT "%s " STR_FMT " from %d:%d", STR_ARG(line), j ? "," : "", STR_ARG(name),
                                 v->from.line, v->from.col);
        }
        for (s64 j = 0; j < line.count; j++) array_add(&out, line.data[j]);
        array_add(&out, (u8)'\n');
    }
    String dump = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&order);
    return dump;
}

// The invariants.

// What names_check's walk over the tree knows: the first node found
// without a range, if any.
struct Range_Walk {
    Names *n;
    Ast *wrong;
};

static void check_ranges(Ast *node, void *data);

// node's own range: on a line of its file, its end on one too, at or after
// its start.
static bool has_range(Names *n, Ast *node) {
    Position start = node->start, end = node->span_end;
    if (offset_of(n, start) < 0 || offset_of(n, end) < 0 || start.file != end.file) return false;
    return end.line > start.line || (end.line == start.line && end.col >= start.col);
}

static void check_ranges(Ast *node, void *data) {
    Range_Walk *w = (Range_Walk *)data;
    for (Ast *arm = node; arm && !w->wrong; arm = ast_next_arm(arm)) {
        if (!has_range(w->n, arm)) {
            w->wrong = arm;
            return;
        }
        if (arm->kind == AST_ENUM) {
            // An implicit member's value, the checker's Ast_Int with no text
            // of its own, has no range: the rest of the enum has.
            Ast_Enum *e = (Ast_Enum *)arm;
            if (e->type_expr) check_ranges(e->type_expr, w);
            for (s64 i = 0; i < e->members.count && !w->wrong; i++) {
                Ast_Const *member = e->members[i];
                if (!has_range(w->n, member)) {
                    w->wrong = member;
                    return;
                }
                Ast *value = member->value;
                if (value && !(value->kind == AST_INT && value->span_end.line == 0)) check_ranges(value, w);
            }
            continue;
        }
        if (arm->kind == AST_RETURN) {
            // A #modify block's `return CONDITION;` takes an empty message,
            // the checker's Ast_String with no text of its own (checker.cpp's
            // check_return), which has no range: the rest of the return has.
            Ast_Return *ret = (Ast_Return *)arm;
            for (s64 i = 0; i < ret->values.count && !w->wrong; i++) {
                Ast *value = ret->values[i];
                if (!(value->kind == AST_STRING && value->span_end.line == 0)) check_ranges(value, w);
            }
            continue;
        }
        // What the index walks that no child holds: a generic's call's
        // baked arguments (Ast_Call.baked), and a generic's #modify block
        // (Ast_Proc.modify, Ast_Struct.modify).
        if (arm->kind == AST_CALL) {
            Ast_Call *call = (Ast_Call *)arm;
            for (s64 i = 0; i < call->baked.count && !w->wrong; i++) check_ranges(call->baked[i], w);
        }
        Ast_Modify *modify = nullptr;
        if (arm->kind == AST_PROC) modify = ((Ast_Proc *)arm)->modify;
        if (arm->kind == AST_STRUCT) modify = ((Ast_Struct *)arm)->modify;
        if (modify && !w->wrong) check_ranges(modify->proc, w);
        ast_each_child(arm, check_ranges, w);
    }
}

// *why, "PATH:L:C: WHAT", for a broken invariant at `at`.
static bool broken(Names *n, Position at, String *why, String what) {
    String path = at.file >= 0 && at.file < n->d->files.count ? n->d->files[at.file].path : str("?");
    *why = string_printf(&n->arena, STR_FMT ":%d:%d: " STR_FMT, STR_ARG(path), at.line, at.col, STR_ARG(what));
    return false;
}

bool names_check(Names *n, Ast_File *file, String *why) {
    Range_Walk w = {n, nullptr};
    for (s64 i = 0; i < file->procs.count && !w.wrong; i++) check_ranges(file->procs[i], &w);
    for (s64 i = 0; i < file->globals.count && !w.wrong; i++) check_ranges(file->globals[i], &w);
    for (s64 i = 0; i < file->runs.count && !w.wrong; i++) check_ranges(file->runs[i], &w);
    for (s64 i = 0; i < file->loads.count && !w.wrong; i++) check_ranges(file->loads[i], &w);
    for (s64 i = 0; i < file->ifs.count && !w.wrong; i++) check_ranges(file->ifs[i], &w);
    if (w.wrong) {
        Ast *node = w.wrong;
        return broken(n, node->pos, why,
                      string_printf(&n->arena, "a node of kind %d has no range on its file's lines from its start: "
                                               "%d:%d-%d:%d",
                                    (int)node->kind, node->start.line, node->start.col, node->span_end.line,
                                    node->span_end.col));
    }
    for (s64 i = 0; i < n->references.count; i++) {
        Name_Reference *r = &n->references[i];
        if (r->declaration < 0 || r->declaration >= n->declarations.count) {
            return broken(n, r->at, why, str("the reference names no declaration of the index"));
        }
        Position at;
        String name = declared_name(n, n->declarations[r->declaration].decl, &at);
        if (r->length != name.count || !written_at(n, r->at, name)) {
            return broken(n, r->at, why,
                          string_printf(&n->arena, "the reference's text isn't its declaration's name, '" STR_FMT "'",
                                        STR_ARG(name)));
        }
    }
    return true;
}

void names_free(Names *n) {
    array_free(&n->declarations);
    array_free(&n->references);
    array_free(&n->strings);
    array_free(&n->unchecked);
    for (s64 i = 0; i < n->scopes.count; i++) array_free(&n->scopes[i].names);
    array_free(&n->scopes);
    table_free(&n->by_name);
    table_free(&n->by_reference);
    for (s64 i = 0; i < n->line_starts.count; i++) array_free(&n->line_starts[i]);
    array_free(&n->line_starts);
    arena_free(&n->arena);
    *n = {};
}
