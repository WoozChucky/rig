// bindings_check.cpp: rig bindings' layout check (spec 10.10, bindings.h):
// the text it is about to write is loaded and checked as Rig, in-process,
// as part of a program that declares the library and #loads it; each type
// the options file gives a parameter, result or field is compared with its
// C type's size and kind; and every struct and union Rig then lays out is
// compared with clang's layout, its size, alignment and fields' offsets, so
// a binding whose layout isn't C's is never written.

#include "bindings.h"
#include "checker.h"  // check
#include "diag.h"
#include "load.h"  // load_program
#include "os.h"
#include "types.h"  // type_find_member, type_path_offset

// `name`, a file's name, as a Rig string literal, quotes included, in the
// arena: escaped as the AST's dump writes a literal (ast.cpp's out_quoted,
// which the unity build has before this file), a line feed or a carriage
// return among them, so the line can't be read as ending there; every
// other byte stands for itself (spec 2.10), as a file's name has it.
static String bindings_load_literal(Arena *a, String name) {
    Array<u8> out = {};
    out_quoted(&out, name);
    String text = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return text;
}

// "1 byte", "5 bytes".
static const char *bindings_bytes(s64 count) {
    return count == 1 ? "byte" : "bytes";
}

// Where record `d`'s fields are in C and in Rig, in bytes from the start of
// `outer`, Rig's struct the top-level record is: `base` is where d starts in
// it, in C, for an anonymous member's fields, whose offsets clang gives
// from the member's start. Each named field, and each run of bit-fields
// (each piece of a split run is one), at the byte its _bitfields_N starts
// at in C (bindings_bitfield_run's: its first bit-field's, a later piece's
// first bit-field's storage unit's, or where the field before it ends when
// the run keeps the padding C leaves there), is found in Rig by its Rig
// name, through the anonymous members as Rig reaches them
// (type_find_member, type_path_offset). True at the first that differs,
// with its name as a message gives it, its C name (a run's first
// bit-field's, or its Rig name when that one has none), and both offsets.
static bool bindings_field_differs(const Bindings *b, const Bind_Decl *d, s64 base, Type *outer, String *field,
                                   s64 *in_c, s64 *in_rig) {
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (bindings_is_anonymous_member(b, f)) {
            if (bindings_field_differs(b, &b->decls.data[f->type->decl], base + f->offset_bits / 8, outer, field,
                                       in_c, in_rig)) {
                return true;
            }
            continue;
        }
        // A bit-field that doesn't start a run, or that starts one keeping
        // no byte (: 0 bit-fields alone, where C leaves no padding Rig
        // wouldn't), has no field of its own in Rig.
        if (!f->rig_name.count) continue;
        s64 c_offset = base + f->offset_bits / 8;
        String name = f->name;
        if (f->bit_width >= 0) {
            c_offset = base + bindings_bitfield_run(b, d, k).start_byte;
            if (!name.count) name = f->rig_name;
        }
        Array<s32> path = {};
        type_find_member(outer, f->rig_name, &path);
        // bindings_text wrote the field under this name: Rig has it.
        RIG_ASSERT(path.count > 0);
        s64 rig_offset = type_path_offset(outer, path);
        array_free(&path);
        if (c_offset != rig_offset) {
            *field = name;
            *in_c = c_offset;
            *in_rig = rig_offset;
            return true;
        }
    }
    return false;
}

// The first difference between record `d`'s layout in C and `t`, its
// struct's type in Rig, as the check's message says it, in the arena; {}
// when they agree. Its size first, then its alignment, then its fields in
// order.
static String bindings_layout_difference(Arena *a, const Bindings *b, const Bind_Decl *d, Type *t) {
    String shown = d->shown_name;
    // A record written after the struct it's named after (Anon_pos) goes
    // when that one does: the skip is that one's.
    String skip = d->outer >= 0 ? b->decls.data[d->outer].shown_name : shown;
    String what = {};
    String field = {};
    s64 in_c = 0, in_rig = 0;
    if (d->size != t->size) {
        what = string_printf(a, "is %lld %s in C but %lld in Rig", (long long)d->size, bindings_bytes(d->size),
                             (long long)t->size);
    } else if (d->align != t->align) {
        what = string_printf(a, "is aligned to %lld %s in C but %lld in Rig", (long long)d->align,
                             bindings_bytes(d->align), (long long)t->align);
    } else if (bindings_field_differs(b, d, 0, t, &field, &in_c, &in_rig)) {
        what = string_printf(a, "puts '" STR_FMT "' at byte %lld in C but %lld in Rig", STR_ARG(field),
                             (long long)in_c, (long long)in_rig);
    } else {
        return {};
    }
    return string_printf(a, STR_FMT "'s '" STR_FMT "' " STR_FMT "; skip it with the options file, as in skip " STR_FMT,
                         STR_ARG(b->header_name), STR_ARG(shown), STR_ARG(what), STR_ARG(skip));
}

// "a 4-byte", "an 8-byte": the article English reads before the number,
// "an" before one said starting with a vowel, as 8, 11, 18, 80 to 89 and
// 11000 are.
static String bindings_sized(Arena *a, s64 size) {
    char digits[32];
    snprintf(digits, sizeof digits, "%lld", (long long)size);
    size_t count = strlen(digits);
    bool an = digits[0] == '8' || (count % 3 == 2 && digits[0] == '1' && (digits[1] == '1' || digits[1] == '8'));
    return string_printf(a, "%s %s-byte", an ? "an" : "a", digits);
}

// The line that says a type line's type is of another size than C's, in
// the arena: `raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but
// 'u8' is 1 byte`, the C type as C spells it.
static String bindings_type_size_line(Arena *a, const Bindings *b, const Bindings_Option *o, String spelling,
                                      s64 c_size, s64 rig_size) {
    return string_printf(a,
                         STR_FMT ":%d: '" STR_FMT "." STR_FMT "' is " STR_FMT " '" STR_FMT "' in C, but '" STR_FMT
                         "' is %lld %s",
                         STR_ARG(b->options_shown), (int)o->line, STR_ARG(o->name), STR_ARG(o->member),
                         STR_ARG(bindings_sized(a, c_size)), STR_ARG(spelling), STR_ARG(o->value), (long long)rig_size,
                         bindings_bytes(rig_size));
}

// The line that says a type line's parameter or result is of a C type
// with no size, a struct C declares but doesn't define, passed by value,
// in the arena: no Rig type is passed as C passes it, so only a skip of
// `d`, the function, by its C name, binds the header. `raylib.options:5:
// 'f.s' is 'struct Inc' in C, which has no size; skip it with the options
// file, as in skip f`.
static String bindings_no_size_line(Arena *a, const Bindings *b, const Bind_Decl *d, const Bindings_Option *o,
                                    String spelling) {
    return string_printf(a,
                         STR_FMT ":%d: '" STR_FMT "." STR_FMT "' is '" STR_FMT
                         "' in C, which has no size; skip it with the options file, as in skip " STR_FMT,
                         STR_ARG(b->options_shown), (int)o->line, STR_ARG(o->name), STR_ARG(o->member),
                         STR_ARG(spelling), STR_ARG(d->c_name));
}

// The line that says a type line's parameter or result is of a struct or
// union that the target's C passes without its unnamed bit-fields
// (bindings_passed_otherwise, bindings.cpp's, which the unity build has
// before this file), in the arena: no Rig type that the kind check takes
// is passed as C passes it (bindings_passed_otherwise says why), so only
// a skip of `d`, the function, by its C name, binds the header.
// `raylib.options:5: 'f.v' is 'struct F' in C, which System V's C passes
// without its unnamed bit-fields; skip it with the options file, as in
// skip f`.
static String bindings_passed_otherwise_line(Arena *a, const Bindings *b, const Bind_Decl *d,
                                             const Bindings_Option *o, String spelling) {
    return string_printf(a,
                         STR_FMT ":%d: '" STR_FMT "." STR_FMT "' is '" STR_FMT
                         "' in C, which %s C passes without its unnamed bit-fields; skip it with the "
                         "options file, as in skip " STR_FMT,
                         STR_ARG(b->options_shown), (int)o->line, STR_ARG(o->name), STR_ARG(o->member),
                         STR_ARG(spelling), b->aapcs64 ? "arm64's" : "System V's", STR_ARG(d->c_name));
}

// How C passes a value of a type, and holds it in a struct C passes: the
// kinds the options file's type must keep (spec 10.10). KIND_NONE for a
// type whose kind isn't told here (va_list, a type Rig has none for), of
// which only the size is compared.
enum Bindings_Kind { KIND_NONE, KIND_INTEGER, KIND_FLOAT, KIND_AGGREGATE };

// A C type's kind, through typedefs: an integer, a _Bool, a pointer and an
// enum are passed as integers; a float as a float; a struct, a union and a
// field's array as a struct.
static Bindings_Kind bindings_c_kind(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if (!t) return KIND_NONE;
    switch (t->kind) {
    case C_BOOL:
    case C_INT:
    case C_POINTER:
        return KIND_INTEGER;
    case C_FLOAT:
        return KIND_FLOAT;
    case C_ARRAY:
        return KIND_AGGREGATE;
    case C_NAMED:
        return b->decls.data[t->decl].kind == DECL_ENUM ? KIND_INTEGER : KIND_AGGREGATE;
    default:
        return KIND_NONE;
    }
}

// A Rig type's kind, as bindings_c_kind's, and in *what, what it is as the
// check's message says it ("a float", "a struct").
static Bindings_Kind bindings_rig_kind(const Type *t, const char **what) {
    switch (t->kind) {
    case TYPE_INTEGER:
        *what = "an integer";
        return KIND_INTEGER;
    case TYPE_BOOL:
        *what = "a bool";
        return KIND_INTEGER;
    case TYPE_POINTER:
        *what = "a pointer";
        return KIND_INTEGER;
    case TYPE_PROC:
        *what = "a procedure type";
        return KIND_INTEGER;
    case TYPE_ENUM:
        *what = "an enum";
        return KIND_INTEGER;
    case TYPE_FLOAT:
        *what = "a float";
        return KIND_FLOAT;
    case TYPE_STRUCT:
        *what = t->is_union ? "a union" : "a struct";
        return KIND_AGGREGATE;
    case TYPE_STRING:
        *what = "a string";
        return KIND_AGGREGATE;
    case TYPE_ARRAY:
        *what = "an array";
        return KIND_AGGREGATE;
    case TYPE_VIEW:
        *what = "a view";
        return KIND_AGGREGATE;
    case TYPE_RESIZABLE:
        *what = "a resizable array";
        return KIND_AGGREGATE;
    default:
        *what = "neither a number, a pointer nor a struct";
        return KIND_NONE;
    }
}

// What a type holds at a place, as a message of the kind check says it:
// "a 4-byte integer", "nothing".
static String bindings_holds(Arena *a, s64 size, String noun) {
    return string_printf(a, STR_FMT " " STR_FMT, STR_ARG(bindings_sized(a, size)), STR_ARG(noun));
}

// "array of 4", what an array of `count` elements is, as bindings_holds
// says it.
static String bindings_array_noun(Arena *a, s64 count) {
    return string_printf(a, "array of %lld", (long long)count);
}

// What C's `t`, through typedefs, is, as bindings_holds says it.
static String bindings_c_noun(Arena *a, const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED && b->decls.data[t->decl].kind == DECL_TYPEDEF) t = b->decls.data[t->decl].type;
    if (!t) return str("value");
    switch (t->kind) {
    case C_BOOL:
        return str("bool");
    case C_INT:
        return str("integer");
    case C_POINTER:
        return str("pointer");
    case C_FLOAT:
        return str("float");
    case C_ARRAY:
        return bindings_array_noun(a, t->count);
    case C_NAMED: {
        Decl_Kind kind = b->decls.data[t->decl].kind;
        return str(kind == DECL_ENUM ? "enum" : kind == DECL_UNION ? "union" : "struct");
    }
    default:
        return str("value");
    }
}

// What Rig's `t` is, as bindings_holds says it.
static String bindings_rig_noun(Arena *a, const Type *t) {
    switch (t->kind) {
    case TYPE_INTEGER:
        return str("integer");
    case TYPE_BOOL:
        return str("bool");
    case TYPE_POINTER:
        return str("pointer");
    case TYPE_PROC:
        return str("procedure type");
    case TYPE_ENUM:
        return str("enum");
    case TYPE_FLOAT:
        return str("float");
    case TYPE_STRUCT:
        return str(t->is_tagged ? "tagged union" : t->is_union ? "union" : "struct");
    case TYPE_STRING:
        return str("string");
    case TYPE_ARRAY:
        return bindings_array_noun(a, t->count);
    case TYPE_VIEW:
        return str("view");
    case TYPE_RESIZABLE:
        return str("resizable array");
    default:
        return str("value");
    }
}

// Where the kind check found a type line's type's contents to differ from
// C's: the byte, from the start of the parameter, result or field, and
// what each holds there, as bindings_holds says it.
struct Bindings_Kind_Difference {
    s64 offset;
    String c_holds;
    String rig_holds;
};

// One of a C struct's or union's fields as Rig holds it: a field, an
// anonymous member, or a run of bit-fields' bytes (bindings_bitfield_run),
// whose type is null; each piece of a split run is a run of its own.
struct Bindings_C_Part {
    const C_Type *type;
    s64 offset;
    s64 size;
};

// Record `d`'s fields as Rig holds them (Bindings_C_Part), in order, each
// piece of a split run as a run of its own: a run of bit-fields that keeps
// no byte has none, and a flexible array member, whose C type has no size,
// is of 0 bytes, as Rig's [0]T is.
static Array<Bindings_C_Part> bindings_c_parts(const Bindings *b, const Bind_Decl *d) {
    Array<Bindings_C_Part> parts = {};
    for (s64 k = 0; k < d->fields.count;) {
        const C_Field *f = &d->fields.data[k];
        if (f->bit_width >= 0) {
            Bindings_Bitfield_Run run = bindings_bitfield_run(b, d, k);
            if (run.count) array_add(&parts, Bindings_C_Part{nullptr, run.start_byte, run.count * run.element_size});
            k = run.end;
            continue;
        }
        array_add(&parts, Bindings_C_Part{f->type, f->offset_bits / 8, f->size < 0 ? 0 : f->size});
        k++;
    }
    return parts;
}

// Whether Rig's `t` is an integer, or an array of them, at any depth, as a
// run of bit-fields' bytes is.
static bool bindings_rig_integers(const Type *t) {
    while (t->kind == TYPE_ARRAY) t = t->element;
    return t->kind == TYPE_INTEGER;
}

// Whether a type line's Rig type `t`, at byte `at` of the parameter, result
// or field, differs in kind from C's `c`, of `c_size` bytes: the first
// difference, in *out. A number, a pointer and an enum are of C's kind
// (bindings_c_kind), and of its size; an array is an array of as many
// elements, each of the element's kind; a struct or a union is one of
// as many fields, Rig's anonymous members and a run of bit-fields' bytes
// among them (bindings_c_parts), each at C's offset, of its size and of
// its kind; a run's bytes are integers. A C type whose kind isn't told
// (KIND_NONE) is of any.
static bool bindings_kind_differs(Arena *a, const Bindings *b, const C_Type *c, s64 c_size, const Type *t, s64 at,
                                  Bindings_Kind_Difference *out);

// Record `d`'s fields against Rig's struct or union `t`'s (bindings_kind_differs).
static bool bindings_fields_differ(Arena *a, const Bindings *b, const Bind_Decl *d, const Type *t, s64 at,
                                   Bindings_Kind_Difference *out) {
    Array<Bindings_C_Part> parts = bindings_c_parts(b, d);
    bool differs = false;
    s64 count = parts.count > t->fields.count ? parts.count : t->fields.count;
    for (s64 k = 0; k < count && !differs; k++) {
        const Bindings_C_Part *part = k < parts.count ? &parts[k] : nullptr;
        const Type_Field *field = k < t->fields.count ? &t->fields.data[k] : nullptr;
        if (part && field && part->offset == field->offset) {
            if (part->type) {
                differs = bindings_kind_differs(a, b, part->type, part->size, field->type, at + part->offset, out);
            } else if (field->type->size != part->size || !bindings_rig_integers(field->type)) {
                *out = {at + part->offset, bindings_holds(a, part->size, str("run of bit-fields")),
                        bindings_holds(a, field->type->size, bindings_rig_noun(a, field->type))};
                differs = true;
            }
        } else if (part && (!field || part->offset < field->offset)) {
            String noun = part->type ? bindings_c_noun(a, b, part->type) : str("run of bit-fields");
            *out = {at + part->offset, bindings_holds(a, part->size, noun), str("nothing")};
            differs = true;
        } else {
            *out = {at + field->offset, str("nothing"),
                    bindings_holds(a, field->type->size, bindings_rig_noun(a, field->type))};
            differs = true;
        }
    }
    array_free(&parts);
    return differs;
}

// C's `c`, through typedefs.
static const C_Type *bindings_c_resolved(const Bindings *b, const C_Type *c) {
    while (c && c->kind == C_NAMED && b->decls.data[c->decl].kind == DECL_TYPEDEF) c = b->decls.data[c->decl].type;
    return c;
}

// The struct or union C's `c` is, through typedefs, or null.
static const Bind_Decl *bindings_c_record(const Bindings *b, const C_Type *c) {
    c = bindings_c_resolved(b, c);
    if (!c || c->kind != C_NAMED) return nullptr;
    const Bind_Decl *d = &b->decls.data[c->decl];
    return d->kind == DECL_STRUCT || d->kind == DECL_UNION ? d : nullptr;
}

// Whether Rig's `t` is what C's `c`, of `c_size` bytes, is, leaving their
// contents aside: of its kind (bindings_c_kind) and its size, an array of
// as many elements for an array, and a struct for a struct, a union for a
// union.
static bool bindings_shape_same(const Bindings *b, const C_Type *c, s64 c_size, const Type *t) {
    const char *what = "";
    if (bindings_rig_kind(t, &what) != bindings_c_kind(b, c) || t->size != c_size) return false;
    const C_Type *resolved = bindings_c_resolved(b, c);
    if (resolved->kind == C_ARRAY) return t->kind == TYPE_ARRAY && t->count == resolved->count;
    if (const Bind_Decl *record = bindings_c_record(b, c)) {
        return t->kind == TYPE_STRUCT && !t->is_tagged && t->is_union == (record->kind == DECL_UNION);
    }
    return true;
}

static bool bindings_kind_differs(Arena *a, const Bindings *b, const C_Type *c, s64 c_size, const Type *t, s64 at,
                                  Bindings_Kind_Difference *out) {
    if (bindings_c_kind(b, c) == KIND_NONE) return false;
    if (!bindings_shape_same(b, c, c_size, t)) {
        *out = {at, bindings_holds(a, c_size, bindings_c_noun(a, b, c)),
                bindings_holds(a, t->size, bindings_rig_noun(a, t))};
        return true;
    }
    const C_Type *resolved = bindings_c_resolved(b, c);
    if (resolved->kind == C_ARRAY && resolved->count) {
        return bindings_kind_differs(a, b, resolved->element, c_size / resolved->count, t->element, at, out);
    }
    if (const Bind_Decl *record = bindings_c_record(b, c)) return bindings_fields_differ(a, b, record, t, at, out);
    return false;
}

// The line that says a type line's type, of C's size, is of another kind
// than C's, which C passes otherwise, in the arena, or {} when it is of
// C's kind: `raylib.options:5: 'twice.x' is a 4-byte 'int' in C, but
// 'float32' is a float`; for a type of C's kind whose contents aren't C's
// (bindings_kind_differs), where they first differ: `'sum.s' is an 8-byte
// 'S' in C, but 'Sf' differs from it at byte 0: a 4-byte float where C has
// a 4-byte integer`.
static String bindings_type_kind_line(Arena *a, const Bindings *b, const Bindings_Option *o, const C_Type *c_type,
                                      String spelling, s64 c_size, const Type *rig_type) {
    if (bindings_c_kind(b, c_type) == KIND_NONE) return {};
    const char *what = "";
    String head = string_printf(a, STR_FMT ":%d: '" STR_FMT "." STR_FMT "' is " STR_FMT " '" STR_FMT "' in C, but '" STR_FMT
                                   "'",
                                STR_ARG(b->options_shown), (int)o->line, STR_ARG(o->name), STR_ARG(o->member),
                                STR_ARG(bindings_sized(a, c_size)), STR_ARG(spelling), STR_ARG(o->value));
    if (bindings_rig_kind(rig_type, &what) != bindings_c_kind(b, c_type)) {
        return string_printf(a, STR_FMT " is %s", STR_ARG(head), what);
    }
    Bindings_Kind_Difference difference = {};
    if (!bindings_kind_differs(a, b, c_type, c_size, rig_type, 0, &difference)) return {};
    return string_printf(a, STR_FMT " differs from it at byte %lld: " STR_FMT " where C has " STR_FMT, STR_ARG(head),
                         (long long)difference.offset, STR_ARG(difference.rig_holds), STR_ARG(difference.c_holds));
}

// Adds `line` to `lines`, after a "\n" when there are lines already, and
// nothing for an empty one (bindings_append is bindings.cpp's, which the
// unity build has before this file).
static void bindings_add_line(Array<u8> *lines, String line) {
    if (!line.count) return;
    if (lines->count) array_add(lines, (u8)'\n');
    bindings_append(lines, line);
}

// The line for a type line's type, `rig_type`, in place of C's, `c_type`
// spelt `spelling`, of `c_size` bytes, added to `lines` when it differs:
// of another size, or of C's size and another kind.
static void bindings_compare_type(Arena *a, const Bindings *b, const Bindings_Option *o, const C_Type *c_type,
                                  String spelling, s64 c_size, const Type *rig_type, Array<u8> *lines) {
    if (rig_type->size != c_size) {
        bindings_add_line(lines, bindings_type_size_line(a, b, o, spelling, c_size, rig_type->size));
    } else {
        bindings_add_line(lines, bindings_type_kind_line(a, b, o, c_type, spelling, c_size, rig_type));
    }
}

// The fields of record `d` the options file gives a type, its anonymous
// members' among them, each of another size or kind than C's said in
// `lines`: `outer` is Rig's struct the top-level record is, where each is
// found by its Rig name (type_find_member), as the layout check finds
// them. A field whose C type has no size (a flexible array member's) has
// none to compare. A record with a name of its own that is an anonymous
// member (Microsoft's C, struct tagInner;) is compared as itself, once.
static void bindings_field_types(Arena *a, const Bindings *b, const Bind_Decl *d, Type *outer, Array<u8> *lines) {
    for (s64 k = 0; k < d->fields.count; k++) {
        const C_Field *f = &d->fields.data[k];
        if (bindings_is_anonymous_member(b, f) && !b->decls.data[f->type->decl].anonymous_member) continue;
        if (bindings_is_anonymous_member(b, f)) {
            bindings_field_types(a, b, &b->decls.data[f->type->decl], outer, lines);
            continue;
        }
        if (!f->type_option || f->size < 0) continue;
        Array<s32> path = {};
        type_find_member(outer, f->rig_name, &path);
        // bindings_text wrote the field under this name, and it checked.
        RIG_ASSERT(path.count > 0);
        Type *t = outer;
        for (s64 i = 0; i < path.count; i++) t = t->fields[path[i]].type;
        array_free(&path);
        RIG_ASSERT(t);
        bindings_compare_type(a, b, f->type_option, f->type, f->spelling, f->size, t, lines);
    }
}

// Every parameter, result and field the options file gives a type,
// compared with its C type's size and kind, in the header's order (spec
// 10.10): one line in `lines` for each of another size or kind, or for a
// parameter or result whose C type has no size, or that System V's C
// passes without its unnamed bit-fields. `structs` and `procs` are the
// output's top-level structs and procedures, by name.
static void bindings_type_sizes(Arena *a, const Bindings *b, Table<Ast_Struct *> *structs, Table<Ast_Proc *> *procs,
                                Array<u8> *lines) {
    for (s32 i = 0; i < (s32)b->decls.count; i++) {
        const Bind_Decl *d = &b->decls.data[i];
        if (!bindings_written(b, i)) continue;
        if (d->kind == DECL_FUNCTION) {
            // Each parameter's and result's own type, which the checker
            // keeps on them: a variadic one, C's '..' last, has no procedure
            // type (Ast_Proc.type), which can't take that '..'.
            Ast_Proc **found = table_get(procs, d->rig_name);
            // bindings_text wrote it under its Rig name, and it checked.
            RIG_ASSERT(found && (*found)->params.count == d->type->params.count);
            Ast_Proc *proc = *found;
            for (s64 k = 0; k < d->type->params.count; k++) {
                const C_Param *p = &d->type->params.data[k];
                Type *t = proc->params[k]->type;
                RIG_ASSERT(t);
                if (!p->type_option) continue;
                if (p->size < 0) {
                    bindings_add_line(lines, bindings_no_size_line(a, b, d, p->type_option, p->spelling));
                } else if (bindings_passed_otherwise(b, p->type)) {
                    bindings_add_line(lines,
                                      bindings_passed_otherwise_line(a, b, d, p->type_option, p->spelling));
                } else {
                    bindings_compare_type(a, b, p->type_option, p->type, p->spelling, p->size, t, lines);
                }
            }
            if (d->result_option) {
                RIG_ASSERT(proc->results.count == 1 && proc->results[0]->type);
                Type *t = proc->results[0]->type;
                if (d->result_size < 0) {
                    bindings_add_line(lines, bindings_no_size_line(a, b, d, d->result_option, d->result_spelling));
                } else if (bindings_passed_otherwise(b, d->type->result)) {
                    bindings_add_line(
                        lines, bindings_passed_otherwise_line(a, b, d, d->result_option, d->result_spelling));
                } else {
                    bindings_compare_type(a, b, d->result_option, d->type->result, d->result_spelling,
                                          d->result_size, t, lines);
                }
            }
        } else if ((d->kind == DECL_STRUCT || d->kind == DECL_UNION) && !d->anonymous_member && d->size >= 0) {
            Ast_Struct **found = table_get(structs, d->rig_name);
            RIG_ASSERT(found && (*found)->declared);
            bindings_field_types(a, b, d, (*found)->declared, lines);
        }
    }
}

bool bindings_check_quiet(Arena *a, const Bindings *b, String output, String library, String text,
                          String *diagnostics, String *error) {
    *diagnostics = {};
    *error = {};
    // Everything the check loads and makes is in an arena of its own, and
    // check() makes and frees its own compile-time world: all of it is gone
    // before the bindings are written.
    Arena arena = arena_make();
    String here = os_current_directory(&arena);
    // The main file beside the output, so its #load of the output's name
    // reaches the output's path as given (load_path), which the loader
    // finds the text for and messages name the file by. Its name is never
    // the output's, as the system compares names: the output's text would
    // then be the main file's too.
    String name = path_last_name(output, HOST_IS_WINDOWS);
    String main_name = str("__rig_bindings_check.rig");
    bool folds = os_folds_case(output);  // the names are in the output's directory
    if (string_eq(os_fold_case_as(&arena, name, folds), os_fold_case_as(&arena, main_name, folds))) {
        main_name = str("__rig_bindings_check_main.rig");
    }
    String main_path = string_printf(&arena, STR_FMT STR_FMT,
                                     STR_ARG(string_slice(output, 0, output.count - name.count)), STR_ARG(main_name));
    String main_text = string_printf(&arena,
                                     STR_FMT " :: #system_library \"" STR_FMT "\";\n"
                                     "#load " STR_FMT ";\n"
                                     "main :: () {}\n",
                                     STR_ARG(library), STR_ARG(library), STR_ARG(bindings_load_literal(&arena, name)));
    // The output's directory alone is the project, with no rig.lock: the
    // bindings #import nothing, and a lock above them, broken or not, is
    // no business of theirs.
    Project project = {};
    String main_absolute = path_absolute(&arena, here, main_path, HOST_IS_WINDOWS);
    project.directory = path_absolute(&arena, here, path_join(&arena, main_absolute, str("..")), HOST_IS_WINDOWS);
    Load_Options options = {};
    bool reached = false;
    options.stdin_for = output;
    options.stdin_text = text;
    options.stdin_for_reached = &reached;
    options.project = &project;
    Diagnostics d = {};
    Ast_File *tree = load_program(&arena, &d, main_path, main_text, &options);
    bool ok = true;
    if (tree->load_failure.count) {
        // Preload not found or not read: what rig build would say.
        *error = string_copy(a, tree->load_failure);
        ok = false;
    } else {
        check(tree, &arena, &d);
        if (d.error_count || d.messages.count) {
            diag_sort(&d);
            *diagnostics = diag_render(a, &d);
            *error = string_printf(a, "the bindings of " STR_FMT " don't check as Rig (above); skip or rename those "
                                      "declarations with the options file",
                                   STR_ARG(b->header_name));
            ok = false;
        }
    }
    if (ok) {
        // A program that checked has reached the output, whose text is the
        // one given: one the check didn't see could pass it otherwise.
        RIG_ASSERT(reached);
        // The output's structs, unions and procedures, by name: the
        // program's own top level, which only the output declares them in
        // (but the main file's main). Procedures are in the tree's procs,
        // the rest in its globals.
        Table<Ast_Struct *> structs = {};
        Table<Ast_Proc *> procs = {};
        for (s64 i = 0; i < tree->globals.count; i++) {
            Ast *g = tree->globals[i];
            if (g->kind == AST_STRUCT && ast_scope_of(tree, g->pos.file) == 0) {
                table_put(&structs, ((Ast_Struct *)g)->name, (Ast_Struct *)g);
            }
        }
        for (s64 i = 0; i < tree->procs.count; i++) {
            Ast_Proc *p = tree->procs[i];
            if (ast_scope_of(tree, p->pos.file) == 0) table_put(&procs, p->name, p);
        }
        // The options file's types first: one of another size makes its
        // struct's layout differ too, which would say the same again.
        Array<u8> lines = {};
        bindings_type_sizes(a, b, &structs, &procs, &lines);
        bool types_differ = lines.count > 0;
        for (s32 i = 0; i < (s32)b->decls.count && !types_differ; i++) {
            const Bind_Decl *r = &b->decls.data[i];
            // Every record written whole, at the top level; an anonymous
            // member is checked through its record, and an incomplete one
            // is written struct {}, which C has no layout for.
            bool record = r->kind == DECL_STRUCT || r->kind == DECL_UNION;
            if (!record || r->anonymous_member || r->size < 0 || !bindings_written(b, i)) continue;
            Ast_Struct **found = table_get(&structs, r->rig_name);
            // bindings_text wrote it under its Rig name, and it checked.
            RIG_ASSERT(found && (*found)->declared);
            String line = bindings_layout_difference(a, b, r, (*found)->declared);
            if (line.count) bindings_add_line(&lines, line);
        }
        if (lines.count) {
            *error = string_copy(a, String{lines.data, lines.count});
            ok = false;
        }
        array_free(&lines);
        table_free(&structs);
        table_free(&procs);
    }
    diag_free(&d);
    arena_free(&arena);
    return ok;
}

bool bindings_check(Arena *a, const Bindings *b, String output, String library, String text, String *error) {
    String diagnostics = {};
    bool ok = bindings_check_quiet(a, b, output, library, text, &diagnostics, error);
    if (diagnostics.count) {
        // After stdout, as diag_print writes them.
        fflush(stdout);
        fwrite(diagnostics.data, 1, (size_t)diagnostics.count, stderr);
    }
    return ok;
}
