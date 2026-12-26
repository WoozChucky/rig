// check_expr.cpp: the types of expressions, the constants the checker folds
// and the implicit conversions (checker.h has the rules, spec 6.4 the
// language's side of them).
//
// A constant's value is kept in Ast.constant as 64 bits: an untyped or
// signed one sign-extended, an unsigned one zero-extended. So the 64 bits,
// read as s64 or u64 by the type's sign, are always the constant's value as
// a number, whatever its width: an s8 holding -1 is all ones, a u8 holding
// 255 is 0xff. A bool constant is 1 for true, 0 for false. A float
// constant's 64 bits are a double's (f64_bits): an untyped float's value is
// any double, a float64's too, and a float32's is a double holding a float32
// value, rounded to it where the constant took that type, so folding sees
// the value the program would have at run time.

#include "check.h"

// Whether the number `value` is one of integer type t's values.
static bool fits(s64 value, Type *t) {
    s32 bits = (s32)t->size * 8;
    if (t->is_signed) {
        if (bits == 64) return true;
        s64 max = ((s64)1 << (bits - 1)) - 1;
        return value >= -max - 1 && value <= max;
    }
    if (value < 0) return false;
    return bits == 64 || (u64)value < ((u64)1 << bits);
}

// `bits` wrapped to t's width, the way t's arithmetic wraps at run time,
// then extended back to 64 bits by t's sign (the form Ast.constant keeps).
static u64 wrap_to(u64 bits, Type *t) {
    s32 width = (s32)t->size * 8;
    if (width == 64) return bits;
    u64 mask = ((u64)1 << width) - 1;
    u64 low = bits & mask;
    bool negative = t->is_signed && (low >> (width - 1)) & 1;
    return negative ? low | ~mask : low;
}

// Whether every value of integer type `from` is a value of `to`, so a
// `from` converts to a `to` implicitly (spec 6.4): the same sign and at
// least as wide, or unsigned into a wider signed type. int and s64 are the
// same size and sign, so each converts to the other.
static bool widens(Type *from, Type *to) {
    if (from->is_signed == to->is_signed) return to->size >= from->size;
    return !from->is_signed && to->size > from->size;
}

// A module's names reached through a named import, J.x (spec 2.14). The
// parser reads J.x as a member, which it can't tell from a field, v.x. The
// first look at it here that finds J naming a named import makes the
// member, in place, the name it is (Ast_Name.module): every stage after
// reads J.parse, J.Value or J.count as it reads parse, Value or count, a
// call's callee, an enum's name before its member, a place.

static_assert(sizeof(Ast_Name) <= sizeof(Ast_Member), "an Ast_Member has room for the Ast_Name it may become");

// Whether e is a module's name, J.x: an Ast_Name made from one already,
// or an Ast_Member whose operand, a name not in parentheses and no module's
// name itself, names a named import where it's written (check_lookup), which
// is then made that Ast_Name in place: x, at the member's name, its range
// the member's (J.x), its module J's Ast_Load and module_pos J's place,
// nothing else known yet. Only looked up: nothing is said. Any other e is
// left as it is.
static bool name_module_member(Checker *c, Ast *e) {
    if (e->kind == AST_NAME) return ((Ast_Name *)e)->module != nullptr;
    if (e->kind != AST_MEMBER) return false;
    Ast_Member *m = (Ast_Member *)e;
    if (m->operand->kind != AST_NAME || ast_in_parentheses(m->operand)) return false;
    Ast_Name *qualifier = (Ast_Name *)m->operand;
    if (qualifier->module) return false;  // J.Mode.A: J.Mode is the name, A its member
    Ast *found = check_lookup(c, qualifier->name, qualifier->pos, nullptr);
    if (!found || found->kind != AST_LOAD) return false;
    Ast_Name name = {};
    name.kind = AST_NAME;
    name.pos = m->pos;
    name.start = m->start;
    name.span_end = m->span_end;
    name.name = m->name;
    name.module = (Ast_Load *)found;
    name.module_pos = qualifier->pos;
    memcpy((void *)e, &name, sizeof name);
    return true;
}

// The declaration `name` means where it's used: check_lookup's, or for a
// module's name, J.x, its module's public one (checker.cpp's
// check_module_name), which no using parameter's field hides: *through,
// when given, then holds nothing to free. A bound name (Ast_Name.bound,
// rig test's made main's) means its decl, never looked up.
static Ast *lookup_name(Checker *c, Ast_Name *name, Using_Name *through) {
    if (name->bound) {
        if (through) *through = {};
        return name->decl;
    }
    if (!name->module) return check_lookup(c, name->name, name->pos, through);
    if (through) *through = {};
    return check_module_name(c, name->module, name->name, false);
}

// How `name` is written, for a message: x, or J.x for a module's name
// (ast_written_as).
static String written_name(Checker *c, Ast_Name *name) {
    return ast_written_as(c->file, c->arena, name, nullptr, name->name);
}

// How a message names procedure `proc`, which `name` names
// (ast_written_as): J.max for one reached through named import J, max for
// any other.
static String written_proc_name(Checker *c, Ast_Name *name, Ast_Proc *proc) {
    return ast_written_as(c->file, c->arena, name, proc, proc->name);
}

// A test (spec 7.14) used as a value or called, anywhere: only rig test runs it.
// Its callers pass over a bound name (Ast_Name.bound): rig test's made main
// is the one use of a test there is.
static void report_test_used(Checker *c, Ast_Name *name, Ast_Proc *proc) {
    diag_error(c->diag, name->pos, "'" STR_FMT "' is a test (#test): only rig test runs it",
               STR_ARG(written_proc_name(c, name, proc)));
}

Ast *check_named_decl(Checker *c, Ast *e) {
    name_module_member(c, e);
    return e->kind == AST_NAME ? lookup_name(c, (Ast_Name *)e, nullptr) : nullptr;
}

// Floats.

// The largest float32, (2 - 2^-23) * 2^127, about 3.4e38; and the smallest
// magnitude that rounds past it, to infinity: halfway from it to 2^128, the
// next value a float32 would have with a wider exponent. Halfway is a tie,
// which rounds to the even neighbour, 2^128 itself: infinity.
static const f64 FLOAT32_MAX = 0x1.fffffep+127;
static const f64 FLOAT32_OVERFLOW = 0x1.ffffffp+127;

// d rounded to the nearest float32 (ties to even, IEEE 754's default), as
// a double. C++ leaves converting a double far beyond float's range
// undefined, so those are done by hand: from the overflow point on, an
// infinity, and between it and the largest float32, that.
static f64 round_to_float32(f64 d) {
    if (__builtin_isnan(d)) return d;
    f64 magnitude = __builtin_fabs(d);
    if (magnitude >= FLOAT32_OVERFLOW) return d < 0 ? -__builtin_inf() : __builtin_inf();
    if (magnitude > FLOAT32_MAX) return d < 0 ? -FLOAT32_MAX : FLOAT32_MAX;
    return (f64)(f32)d;
}

// d as a value of float type t: rounded to float32's precision for a
// float32 (a float64, or an untyped float, is a double: unchanged).
static f64 round_to(f64 d, Type *t) {
    return t->size == 4 ? round_to_float32(d) : d;
}

// The value of number constant e as a double: a float's as it is, an
// integer's (read by its type's sign; an untyped one is signed) converted
// to the nearest double.
static f64 as_double(Ast *e) {
    Type *t = e->type;
    if (t->kind == TYPE_FLOAT) return f64_from_bits(e->constant);
    return t->is_signed ? (f64)(s64)e->constant : (f64)e->constant;
}

// Whether untyped float constant e is a float literal as written: the
// literal (in parentheses or not), a - before one, or the name of a
// constant whose value is one. Then *out is the literal's value as a
// float32, rounded once from its decimal text (Ast_Float.float32_value),
// negated by each -, which is exact.
static bool literal_float32(Ast *e, f32 *out) {
    switch (e->kind) {
    case AST_FLOAT: *out = ((Ast_Float *)e)->float32_value; return true;
    case AST_UNARY: {
        Ast_Unary *unary = (Ast_Unary *)e;
        if (unary->op != TOKEN_MINUS || !literal_float32(unary->operand, out)) return false;
        *out = -*out;
        return true;
    }
    case AST_NAME: {
        Ast *decl = ((Ast_Name *)e)->decl;
        return decl && decl->kind == AST_CONST && literal_float32(((Ast_Const *)decl)->value, out);
    }
    default: return false;
    }
}

// The bits of number constant e's value as float type `to`, rounded to
// nearest, once, from the value as written:
// - an untyped float that is a literal as written (literal_float32),
//   becoming a float32: the literal read as a float32 from its text. Its
//   double is already rounded once, from the decimal, and rounding that
//   again to a float32 could land on the other neighbour, when the double
//   is the halfway point between two float32s (1.0000000596046448 is just
//   above the halfway point 1 + 2^-24, and its double is that point
//   exactly, which rounds to even, 1, though the literal is nearer
//   1 + 2^-23);
// - any other float: the double rounded to to's precision. Untyped
//   arithmetic is done in double (fold_float), as written in the spec, so
//   its result is rounded here a second time; a float64 cast to a float32
//   rounds once, from the float64 it is;
// - an integer, converted straight to `to` (to a float32 directly, not by
//   way of a double, which would round twice).
static u64 float_bits(Ast *e, Type *to) {
    Type *t = e->type;
    u64 bits = e->constant;
    f64 value;
    f32 literal;
    if (t == &type_untyped_float && to->size == 4 && literal_float32(e, &literal)) {
        value = (f64)literal;
    } else if (t->kind == TYPE_FLOAT) {
        value = round_to(f64_from_bits(bits), to);
    } else if (to->size == 4) {
        value = t->is_signed ? (f64)(f32)(s64)bits : (f64)(f32)bits;
    } else {
        value = t->is_signed ? (f64)(s64)bits : (f64)bits;
    }
    return f64_bits(value);
}

// Whether untyped float constant e's value can be one of float type t's:
// every double is a float64; a float32 must not be so large that it rounds
// to infinity. Infinity and NaN themselves, which IEEE arithmetic on
// constants can give (1.0 / 0.0), are float32 values too.
//
// A literal as written (literal_float32) is rounded to a float32 once,
// from its text, so that rounding decides: it fits unless it's infinity.
// Its double can't: a literal just below the overflow point (a tenth below
// 0x1.ffffffp+127, say) has the overflow point itself as its nearest
// double, which would round on to infinity, while the literal rounds down,
// to the largest float32. Anything else, arithmetic folded in double, is
// rounded from its double (float_bits), so its double decides.
static bool float_fits(Ast *e, Type *t) {
    f64 d = f64_from_bits(e->constant);
    if (t->size == 8 || __builtin_isinf(d) || __builtin_isnan(d)) return true;
    f32 literal;
    if (literal_float32(e, &literal)) return !__builtin_isinf(literal);
    return __builtin_fabs(d) < FLOAT32_OVERFLOW;
}

// The integer of type t that the float value d converts to (spec 6.4): d
// truncated toward zero, then held to t's range, NaN giving 0, as LLVM's
// fptosi.sat and fptoui.sat do at run time. Kept as Ast.constant keeps an
// integer. The limits are powers of two, which doubles hold exactly, so
// the comparisons are exact, and a value within them converts as it is.
static u64 saturate(f64 d, Type *t) {
    if (__builtin_isnan(d)) return 0;
    f64 whole = __builtin_trunc(d);
    s32 bits = (s32)t->size * 8;
    if (t->is_signed) {
        f64 limit = __builtin_ldexp(1.0, bits - 1);  // t's range is -limit to limit - 1
        s64 max = bits == 64 ? INT64_MAX : ((s64)1 << (bits - 1)) - 1;
        if (whole >= limit) return (u64)max;
        if (whole < -limit) return (u64)(-max - 1);
        return (u64)(s64)whole;
    }
    f64 limit = __builtin_ldexp(1.0, bits);  // t's range is 0 to limit - 1
    if (whole >= limit) return bits == 64 ? ~(u64)0 : ((u64)1 << bits) - 1;
    if (whole < 0) return 0;
    return (u64)whole;
}

// Whether t is *u8, the type of a C string, which a string literal converts
// to.
static bool is_c_string(Type *t) {
    return type_is_pointer(t) && t->pointee == type_from_name(str("u8"));
}

// What a message about `value`, of type `from`, that doesn't convert to
// `to` adds, after the message:
// - why a string doesn't become a *u8 when a literal does (only a
//   literal's bytes are known to end with a zero, which C reads up to);
// - between two procedure types that differ only in #c_call (spec 7.6),
//   what to mark: "; mark 'compare' #c_call for C to call it" for a
//   procedure's name ("; only a procedure marked #c_call has a #c_call
//   type" for another value), and the other way, "; #c_call is part of the
//   type, as in '(*u8) -> s32 #c_call'";
// - between a procedure value and a *void, the cast that converts it (spec
//   3.15), as a C API taking a callback as a void * needs: "; cast it with
//   cast(*void)", "; cast it with cast((int) -> int)";
// - nothing for anything else.
static String conversion_hint(Checker *c, Ast *value, Type *from, Type *to) {
    if (from == &type_string && is_c_string(to)) return str("; its .data may not end with a zero");
    Type *void_pointer = type_pointer_to(&type_void);
    if (from && to &&
        ((from->kind == TYPE_PROC && to == void_pointer) || (from == void_pointer && to->kind == TYPE_PROC))) {
        return string_printf(c->arena, "; cast it with cast(" STR_FMT ")", STR_ARG(type_name(c->arena, to)));
    }
    if (!from || !to || from->kind != TYPE_PROC || to->kind != TYPE_PROC || from->is_c_call == to->is_c_call ||
        !type_proc_same_but_c_call(from, to)) {
        return {};
    }
    if (from->is_c_call) {
        return string_printf(c->arena, "; #c_call is part of the type, as in '" STR_FMT "'",
                             STR_ARG(type_name(c->arena, from)));
    }
    Ast_Proc *proc = procedure_address(value);
    if (!proc) return str("; only a procedure marked #c_call has a #c_call type");
    return string_printf(c->arena, "; mark '" STR_FMT "' #c_call for C to call it", STR_ARG(proc->name));
}

void report_no_conversion(Checker *c, Ast *value, Type *to) {
    String from_name, to_name;
    check_type_names(c, value->type, to, &from_name, &to_name);
    ast_error(c->diag, value,
              "a value of type '" STR_FMT "' doesn't convert to '" STR_FMT "' implicitly" STR_FMT,
              STR_ARG(from_name), STR_ARG(to_name), STR_ARG(conversion_hint(c, value, value->type, to)));
}

// Adds to *found, once each, the declared types type t names at any depth
// (those with a scope, Type.scope_name: a struct's, a union's, an enum's,
// an instance's): t's own innermost type, under its pointers, arrays,
// views and resizable arrays; a procedure type's parameters and results;
// an instance's type bindings and its constant bindings' types. Walked
// with a list of the types still to look at rather than a call per level,
// as type_name_of is in types.cpp: a type may be any number of levels
// deep. `seen` keeps the innermost types looked at, so a procedure type
// or an instance met twice is walked once.
static void add_declared_types(Type *t, Array<Type *> *found) {
    Array<Type *> to_see = {}, seen = {};
    array_add(&to_see, t);
    while (to_see.count) {
        Type *at = array_pop(&to_see);
        for (;;) {
            if (at->kind == TYPE_POINTER) {
                at = at->pointee;
            } else if (at->kind == TYPE_ARRAY || at->kind == TYPE_VIEW || at->kind == TYPE_RESIZABLE) {
                at = at->element;
            } else {
                break;
            }
        }
        bool walked = false;
        for (s64 i = 0; i < seen.count && !walked; i++) walked = seen[i] == at;
        if (walked) continue;
        array_add(&seen, at);
        if (at->kind == TYPE_PROC) {
            for (s64 i = 0; i < at->param_count; i++) array_add(&to_see, at->params[i]);
            for (s64 i = 0; i < at->result_count; i++) array_add(&to_see, at->results[i]);
            continue;
        }
        if (!at->scope_name.count) continue;
        array_add(found, at);
        Ast_Instance *inst = at->kind == TYPE_STRUCT && at->decl ? at->decl->instance : nullptr;
        if (!inst || inst->structure != at->decl) continue;
        for (s64 i = 0; i < inst->bindings.count; i++) {
            Ast *binding = inst->bindings[i];
            Type *bound = binding->kind == AST_ALIAS ? ((Ast_Alias *)binding)->aliased : binding->type;
            if (bound) array_add(&to_see, bound);
        }
    }
    array_free(&to_see);
    array_free(&seen);
}

// Whether types a and b, at any depth, name two different declared types
// that read alike (add_declared_types): '[2]Value' and '[]Value' with two
// scopes' Value, which a message must tell apart though the two names
// differ elsewhere.
static bool name_types_alike(Type *a, Type *b) {
    Array<Type *> in_a = {}, in_b = {};
    add_declared_types(a, &in_a);
    add_declared_types(b, &in_b);
    bool alike = false;
    for (s64 i = 0; i < in_a.count && !alike; i++) {
        for (s64 j = 0; j < in_b.count && !alike; j++) {
            alike = in_a[i] != in_b[j] && string_eq(in_a[i]->name, in_b[j]->name);
        }
    }
    array_free(&in_a);
    array_free(&in_b);
    return alike;
}

void check_type_names(Checker *c, Type *a, Type *b, String *a_name, String *b_name) {
    *a_name = type_name(c->arena, a);
    *b_name = type_name(c->arena, b);
    if (a == b || (!string_eq(*a_name, *b_name) && !name_types_alike(a, b))) return;
    *a_name = type_name_qualified(c->arena, a);
    *b_name = type_name_qualified(c->arena, b);
}

// Casts are walked through; a field or an element of constant data goes on
// from the node holding its value (constant_data), a procedure's name in a
// literal, or a cast of one, and so does a #run's baked value, a name bound
// to the procedure, alone or in a baked struct or array.
Ast_Proc *procedure_address(Ast *e) {
    for (;;) {
        Type *t = e->type;
        if (!t || (t->kind != TYPE_PROC && !type_is_pointer(t))) return nullptr;
        if (e->kind == AST_NAME) {
            Ast *decl = ((Ast_Name *)e)->decl;
            if (decl->kind == AST_PROC) return (Ast_Proc *)decl;
            return decl->kind == AST_CONST ? ((Ast_Const *)decl)->proc : nullptr;
        }
        if (e->kind == AST_CAST) {
            e = ((Ast_Cast *)e)->value;
            continue;
        }
        Ast *value;
        if (!constant_data(e, &value) || !value) return nullptr;
        e = value;
    }
}

// Casts are walked through, and so is .data, the address of the bytes of
// the string or view it's taken of (a .count is no pointer, and an array
// is no literal); constant data goes on from the node holding its value
// (constant_data): a string constant's literal, or the value a *u8 field
// of a constant holds, which may be a cast of a literal; and a #run's baked
// string, a literal (Ast_String.is_baked), alone or in a baked struct or
// array, or its baked []u8 cast to a string, whose value is its bytes'
// literal (Ast_Literal.text), where the []u8 itself is an array's.
Ast_String *literal_address(Ast *e) {
    for (;;) {
        Type *t = e->type;
        if (!t || (!type_is_view_or_string(t) && !type_is_pointer(t))) return nullptr;
        if (e->kind == AST_STRING) return (Ast_String *)e;
        Ast *text;
        if (e->kind == AST_CAST && t == &type_string && constant_data(e, &text)) {
            return text ? (Ast_String *)text : nullptr;
        }
        if (e->kind == AST_CAST) {
            e = ((Ast_Cast *)e)->value;
            continue;
        }
        if (e->kind == AST_MEMBER && ((Ast_Member *)e)->index < 0) {
            e = ((Ast_Member *)e)->operand;
            continue;
        }
        Ast *value;
        if (!constant_data(e, &value) || !value) return nullptr;
        e = value;
    }
}

bool is_literal_string(Ast *e) {
    return e->type == &type_string && e->kind != AST_CAST && literal_address(e);
}

// As is_literal_string, no cast is: only a #run, or a struct's field or an
// array's element (or a cast of one to its own type) on the way to it. Or
// constant data's element at an index with no value, whose strings are
// literals whichever it is.
bool might_be_literal_string(Ast *e) {
    if (e->type != &type_string || e->kind == AST_CAST) return false;
    for (;;) {
        switch (e->kind) {
        case AST_RUN: return has_failed_run(e);
        case AST_MEMBER: {
            Ast_Member *m = (Ast_Member *)e;
            Type *s = m->operand->type;
            if (!s || s->kind != TYPE_STRUCT || m->index < 0) return false;
            e = m->operand;
            break;
        }
        case AST_INDEX: {
            Ast_Index *ix = (Ast_Index *)e;
            Type *array = ix->operand->type;
            if (!array || array->kind != TYPE_ARRAY) return false;
            if (!ix->index->is_constant) {
                Ast *ignored;
                if (!has_failed_run(ix->index)) return false;
                if (constant_data(ix->operand, &ignored)) return true;
            }
            e = ix->operand;
            break;
        }
        case AST_CAST: {
            Ast *from = ((Ast_Cast *)e)->value;
            if (!e->type || from->type != e->type) return false;
            e = from;
            break;
        }
        default: return false;
        }
    }
}

// Whether a cast from `from` to `to` is between string and []u8, either
// way: the same view, retyped (spec 3.14), the same bytes.
static bool is_bytes_retyped(Type *from, Type *to) {
    Type *bytes = type_view_of(type_from_name(str("u8")));
    return (from == &type_string && to == bytes) || (from == bytes && to == &type_string);
}

Ast *literal_field_value(Ast_Literal *literal, s32 field) {
    // A value given twice met no field the second time (-1): an error,
    // reported, and it was never checked against the field.
    for (s64 i = 0; i < literal->fields.count; i++) {
        if (literal->fields[i] == field) return literal->values[i];
    }
    return nullptr;
}

// A literal's value, `part`, as constant_data reads it: the node holding its
// value when `part` is itself constant data (a constant holding data, or a
// field or an element of one), followed in turn; otherwise `part` itself, a
// scalar as the literal wrote it (a constant, a procedure's name, a string
// literal's address, a type's description's or a cast of one).
static Ast *part_value(Ast *part) {
    Ast *value;
    return constant_data(part, &value) ? value : part;
}

bool constant_data(Ast *e, Ast **value) {
    *value = nullptr;
    Type *t = e->type;
    if (!t) return false;
    switch (e->kind) {
    case AST_STRING: *value = e; return true;
    case AST_LITERAL: {
        if (t->kind != TYPE_STRUCT && t->kind != TYPE_ARRAY) return false;
        // Decided once, then kept: each field or element read of a literal
        // asks again, and a value that is itself such a read is walked
        // several times over, so in S.{p = S.{p = "x"}.p}.p, nested deeper,
        // walking the values each time would take three times as long for
        // every level.
        Ast_Literal *literal = (Ast_Literal *)e;
        if (!literal->is_data) {
            bool known = true;
            for (s64 i = 0; i < literal->values.count && known; i++) {
                // A value converted to an Any is none, though it may be a
                // constant: the Any holds an address, a place's or a copy's
                // in the procedure's frame, that only the code doing the
                // conversion gives it (spec 3.16).
                Ast *part = literal->values[i];
                Ast *ignored;
                known = part->to_any == ANY_NONE &&
                        (part->is_constant || procedure_address(part) || literal_address(part) ||
                         type_info_address(part) || constant_data(part, &ignored));
            }
            literal->is_data = known ? 1 : -1;
        }
        if (literal->is_data < 0) return false;
        *value = e;
        return true;
    }
    case AST_NAME: {
        Ast *decl = ((Ast_Name *)e)->decl;
        if (decl->kind != AST_CONST || !((Ast_Const *)decl)->is_data) return false;
        *value = ((Ast_Const *)decl)->data;
        return true;
    }
    case AST_MEMBER: {
        // Shape.empty, a tagged union's member that holds nothing written
        // as a value (spec 3.20), is the literal it means.
        Ast_Member *m = (Ast_Member *)e;
        if (m->made) {
            *value = m->made;
            return true;
        }
        // A struct's field, not a pointer's (whose struct is elsewhere), nor
        // an array's or a string's .count or .data (index -1).
        Type *s = m->operand->type;
        Ast *whole;
        if (!s || s->kind != TYPE_STRUCT || m->index < 0 || !constant_data(m->operand, &whole)) return false;
        if (!whole) return true;  // a struct left out: its fields are zero too
        // Anything but a literal of this struct is a value of the wrong
        // type, given a literal's field or element and reported: no data.
        if (whole->kind != AST_LITERAL || whole->type != s) return false;
        Ast_Literal *literal = (Ast_Literal *)whole;
        Ast *part = literal_field_value(literal, m->index);
        // A union's member its literal doesn't give is another member's
        // bytes, or a baked union's (Ast_Literal.bytes), reinterpreted: read
        // where it's used, not known here (spec 3.19). Only the member the
        // literal gives is, or any member of a literal giving none, whose
        // bytes are all zero.
        if (s->is_union && !part && (literal->values.count || literal->bytes.count)) return false;
        *value = part ? part_value(part) : nullptr;
        return true;
    }
    case AST_INDEX: {
        // An array's element at a constant index, which check_index has
        // found within its count. A string's element is a byte no node
        // holds.
        Ast_Index *ix = (Ast_Index *)e;
        Type *array = ix->operand->type;
        Ast *whole;
        if (!array || array->kind != TYPE_ARRAY || !ix->index->is_constant || !constant_data(ix->operand, &whole)) {
            return false;
        }
        if (!whole) return true;  // an array left out: its elements are zero too
        // As for a field: a value of the wrong type, reported.
        if (whole->kind != AST_LITERAL || whole->type != array) return false;
        Ast_Literal *literal = (Ast_Literal *)whole;
        // A literal that gives too few elements has been reported; the ones
        // it lacks are taken as zero, as left out.
        u64 i = ix->index->constant;
        *value = i < (u64)literal->values.count ? part_value(literal->values[i]) : nullptr;
        return true;
    }
    case AST_CAST: {
        // To its own type (cast(Vec2) .{1, 2}), or between string and []u8,
        // the same bytes: the value is the same. Any other cast makes
        // another value, a pointer or a view of it. A string's data is a
        // string literal, though: a #run's baked []u8 is the array literal
        // of its elements, which holds them as one too (Ast_Literal.text),
        // the value of its cast to a string. Any other array literal in a
        // []u8's slot (a struct literal's field, written) has none.
        Ast *from = ((Ast_Cast *)e)->value;
        bool same = from->type == t || is_bytes_retyped(from->type, t);
        if (!same || !constant_data(from, value)) return false;
        if (t == &type_string && *value && (*value)->kind != AST_STRING) {
            *value = (*value)->kind == AST_LITERAL ? ((Ast_Literal *)*value)->text : nullptr;
            return *value != nullptr;
        }
        return true;
    }
    case AST_RUN: {
        // A #run's baked value (run.cpp) that isn't a number, a bool or
        // null: the node holding it, a name bound to a procedure, a string
        // literal, or a struct or array literal of constant data; a view's
        // is the array literal of its elements. A number, a bool or null is
        // a constant (Ast.constant), and a #run with no value has none to
        // give.
        Ast_Run *run = (Ast_Run *)e;
        if (!run->value || run->is_constant) return false;
        *value = run->value;
        return true;
    }
    case AST_DOT_NAME: {
        // .empty meeting a tagged union, as Shape.empty; an enum's member
        // is a constant, no data.
        Ast_Literal *made = ((Ast_Dot_Name *)e)->made;
        if (!made) return false;
        *value = made;
        return true;
    }
    default: return false;
    }
}

static void check_literal_values(Checker *c, Ast_Literal *literal, Type *t);
static void check_element_values(Checker *c, Ast_Literal *literal, Type *element);
static void check_stray_value(Checker *c, Ast *value);

// .[...] meeting `to` (check_convert): an array type, whose count it must
// give exactly ("'[3]int' has 3 elements, but this literal gives 2", at the
// literal), or a view type, whose elements it then makes an array of its own
// count ([N]T for its N values; lowering makes the view of it where it's
// used). Its values are checked against the element type here. Any other
// type has no elements: "a '.[' literal needs an array or a view type, not
// 'int'".
static void convert_array_literal(Checker *c, Ast_Literal *literal, Type *to) {
    if (to->kind == TYPE_VIEW) {
        Type *array = check_array_type(c, to->element, (u64)literal->values.count, literal->start, literal->span_end);
        if (array) check_element_values(c, literal, to->element);
        literal->type = array;
        return;
    }
    if (to->kind != TYPE_ARRAY) {
        ast_error(c->diag, literal, "a '.[' literal needs an array or a view type, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, to)));
        literal->type = nullptr;
        return;
    }
    literal->type = to;
    if (literal->values.count != to->count) {
        ast_error(c->diag, literal, "'" STR_FMT "' has %lld element%s, but this literal gives %lld",
                  STR_ARG(type_name(c->arena, to)), (long long)to->count, to->count == 1 ? "" : "s",
                  (long long)literal->values.count);
        for (s64 i = 0; i < literal->values.count; i++) check_stray_value(c, literal->values[i]);
        return;
    }
    check_element_values(c, literal, to->element);
}

// e, of a type other than Any, going where an Any goes (check_convert,
// spec 3.16). Every value converts, keeping its own type; e->to_any says
// how the Any will hold it, for lowering and for the checks of constants
// and globals: a place's own address (expr_is_place), or a copy's, in a
// temporary of the procedure's. A value whose type comes from where it
// goes takes its default one first: an untyped constant an int or a
// float32, null a *void. A literal without its type has none to take
// ("this literal's type isn't known; write it before the '.', as in
// Vec2.{1, 2}", check_default_type), nor has a member without its enum,
// .FREE ("this member's enum isn't known; write it with its enum, as in
// Mode.FREE"): each is left with no type. Nor does a value of type Type,
// in a #modify block (spec 7.12): no Any holds a type, but its description
// says what the type is, "a value of type 'Type' can't be an 'Any';
// type_info(T) describes the type", at the value.
static void convert_to_any(Checker *c, Ast *e) {
    if (e->type == &type_null) e->type = type_pointer_to(&type_void);
    check_default_type(c, e);
    if (!e->type) return;
    if (e->type == &type_type) {
        ast_error(c->diag, e, "a value of type 'Type' can't be an 'Any'; type_info(T) describes the type");
        e->type = nullptr;
        return;
    }
    e->to_any = expr_is_place(e) ? ANY_PLACE : ANY_COPY;
    if (e->to_any == ANY_PLACE) mark_address_taken(e);  // the Any holds the place's address
}

// Enums (spec 3.18, checker.h's "Enums").

static u64 fold_typed(Token_Kind op, u64 left, u64 right, Type *t);
static Type *check_unify_enums(Checker *c, Ast_Binary *b, Type *left, Type *right, const char *op);

// The first member without its enum in e, a .NAME or an operator waiting
// for its flags type over them (.A | .B, ~.A, 0 | .A), in source order:
// where a message about all of e points.
static Ast_Dot_Name *first_dot_name(Ast *e) {
    for (;;) {
        if (e->kind == AST_DOT_NAME) return (Ast_Dot_Name *)e;
        if (e->kind == AST_UNARY) {
            e = ((Ast_Unary *)e)->operand;
        } else {
            // The operand that isn't a member is an untyped constant.
            Ast_Binary *b = (Ast_Binary *)e;
            e = b->left->type == &type_untyped_member ? b->left : b->right;
        }
    }
}

// Member `name` of enum type t, its values worked out first
// (check_enum_values), its index in *index (-1 when it has none): null
// after "'Mode' has no member 'FRE'", at `at`, and when the values can't
// be known (a circle) or this member's own had a mistake, said already. In
// the enum's own body, while its values are being worked out and nothing
// else is (the last of c->resolving), a member already worked out is a
// constant of the enum as it is outside: F.Q in `F :: enum { Q :: 3; P ::
// cast(int) F.Q + 1; }` is 3, and F.Z is "'F' has no member 'Z'". A
// member not yet worked out, the one being worked out included, needs the
// whole enum, a circle, as does any member reached through another
// declaration (an enum's or a global's) the enum's body needs: two enums
// that name each other's members are each worked out whole.
static Ast_Const *find_enum_member(Checker *c, Type *t, String name, Position at, s32 *index) {
    Ast_Enum *e = t->enum_decl;
    *index = enum_member_index(c, e, name);
    bool own_body = e->resolve == RESOLVE_UNDER_WAY && c->resolving.count > 0 &&
                    c->resolving[c->resolving.count - 1] == (Ast *)e;
    if (own_body && *index >= 0 && e->members[*index]->resolve == RESOLVE_DONE) {
        Ast_Const *member = e->members[*index];
        return member->type ? member : nullptr;
    }
    if (own_body && *index < 0) {
        diag_error(c->diag, at, "'" STR_FMT "' has no member '" STR_FMT "'", STR_ARG(type_name(c->arena, t)),
                   STR_ARG(name));
        return nullptr;
    }
    *index = -1;
    if (!check_enum_values(c, t)) return nullptr;
    *index = enum_member_index(c, e, name);
    if (*index < 0) {
        diag_error(c->diag, at, "'" STR_FMT "' has no member '" STR_FMT "'", STR_ARG(type_name(c->arena, t)),
                   STR_ARG(name));
        return nullptr;
    }
    Ast_Const *member = t->enum_decl->members[*index];
    return member->type ? member : nullptr;
}

// The index of tagged union t's member `name` (spec 3.20), in its fields;
// -1 after "'Shape' has no member 'z'", at `at`. t is laid out.
static s32 tagged_member_index(Checker *c, Type *t, String name, Position at) {
    for (s64 i = 0; i < t->fields.count; i++) {
        if (string_eq(t->fields[i].name, name)) return (s32)i;
    }
    diag_error(c->diag, at, "'" STR_FMT "' has no member '" STR_FMT "'", STR_ARG(type_name(c->arena, t)),
               STR_ARG(name));
    return -1;
}

// Tagged union t's member `name` written as a value, `e` (Shape.empty, or
// .empty meeting t; spec 3.20), the name at `at`: the value holding it,
// a literal of t made here, with that member's tag and no value, as
// Shape.{empty} would be if it didn't already mean a literal whose first
// field is the variable empty. Only a void member, which holds nothing,
// is written so: any other is "'Shape.circle' holds a 'Circle'; make one
// with Shape.{circle = ...}", at its name, and a name t has no member of
// is "'Shape' has no member 'z'"; null after either, and when t has no
// layout (said). *index is the member's, or -1. `written` is how the use
// wrote the union's name when it reached a module's, J.Shape (spec 2.14),
// which the program can write where it can't write Shape; empty otherwise.
// The hint's code is written so, and so is its quoted member, unless the
// member's type reads as the union does, which qualifies both (spec 9.1).
static Ast_Literal *void_member_value(Checker *c, Type *t, String name, Position at, Ast *e, s32 *index,
                                      String written) {
    *index = -1;
    if (!check_layout(c, t)) return nullptr;
    *index = tagged_member_index(c, t, name, at);
    if (*index < 0) return nullptr;
    // A member holding a pointer or a view has its type made late, after a
    // global's or a constant's value is checked: made here if it isn't yet.
    check_late_field(c, t, *index);
    Type *member = t->fields[*index].type;
    if (member != &type_void) {
        if (member) {
            String union_name, member_name;
            check_type_names(c, t, member, &union_name, &member_name);
            String code = written.count ? written : type_name(c->arena, t);
            if (written.count && string_eq(union_name, type_name(c->arena, t))) union_name = written;
            diag_error(c->diag, at,
                       "'" STR_FMT "." STR_FMT "' holds a '" STR_FMT "'; make one with " STR_FMT ".{" STR_FMT
                       " = ...}",
                       STR_ARG(union_name), STR_ARG(name), STR_ARG(member_name), STR_ARG(code), STR_ARG(name));
        }
        return nullptr;
    }
    Ast_Literal *literal = ast_new<Ast_Literal>(c->arena, AST_LITERAL, e->pos);
    literal->start = e->start;
    literal->type = t;
    literal->tag = *index;
    return literal;
}

// The declaration a name found as `decl` stands for where an enum's or a
// tagged union's members are named through it (Mode.FREE, Shape.empty): an
// instance's type parameter bound to an enum or a named struct (spec 7.11),
// or a type alias of one (spec 3.22), stands for that type's declaration, so
// T.FREE is Mode.FREE in reset(T = Mode); anything else for itself, a
// binding that lost its type (made again, checker.cpp's made_again) too.
static Ast *through_alias(Ast *decl) {
    if (!decl || decl->kind != AST_ALIAS) return decl;
    Type *t = ((Ast_Alias *)decl)->aliased;
    if (!t) return decl;
    if (t->kind == TYPE_ENUM) return t->enum_decl;
    if (t->kind == TYPE_STRUCT && t->decl && t->decl->name.count) return t->decl;
    return decl;
}

s32 tagged_member_named(Checker *c, Type *t, Ast *e) {
    String name;
    Position at;
    if (e->kind == AST_DOT_NAME) {
        name = ((Ast_Dot_Name *)e)->name;
        at = ((Ast_Dot_Name *)e)->name_pos;
    } else if (e->kind == AST_MEMBER) {
        Ast_Member *m = (Ast_Member *)e;
        name_module_member(c, m->operand);  // J.Shape in J.Shape.empty
        if (m->operand->kind != AST_NAME || ast_in_parentheses(m->operand)) return -2;
        Ast_Name *operand = (Ast_Name *)m->operand;
        Ast *found = lookup_name(c, operand, nullptr);
        Ast *decl = through_alias(found);
        if (!decl || decl->kind != AST_STRUCT || ((Ast_Struct *)decl)->declared != t) return -2;
        operand->decl = decl;
        if (found != decl) m->operand_alias = (Ast_Alias *)found;  // for an editor (Ast_Member.operand_alias)
        m->of_tagged = (Ast_Struct *)decl;
        name = m->name;
        at = m->pos;
    } else {
        return -2;
    }
    // A union reached only through a pointer may not be laid out yet, its
    // fields not filled in, in a global's value or a body a #run reaches.
    if (!check_layout(c, t)) return -1;  // said
    s32 index = tagged_member_index(c, t, name, at);
    if (index < 0) return -1;
    if (e->kind == AST_MEMBER) ((Ast_Member *)e)->index = index;
    e->type = t;
    return index;
}

// e, of type_untyped_member, meeting type `to` (check_convert): a .NAME
// becomes the member of that name of enum `to`, a constant of it; .A | .B
// (& ^ too, and .A | 0) and ~.A, which waited for a flags type, convert
// their operands and fold. Meeting a type that isn't an enum, "'.FREE'
// needs an enum type, not 'int'", at the first .NAME in e; an operator
// meeting an enum that isn't flags, its own message, at the operator ("'|'
// needs integers, not 'Mode'", "'~' needs an integer, not 'Mode'"), as for
// two values of it; .A | 1 meeting a flags type, a mismatch at the
// operator, as f | 1 is. After any of these, e has no type.
//
// A .NAME meeting a tagged union (spec 3.20) is its member that holds
// nothing, .empty, as Shape.empty is (void_member_value): the literal it
// means is in Ast_Dot_Name.made. An operator meeting one is refused as on
// an enum that isn't flags ("'|' needs integers, not 'Shape'").
static void convert_member(Checker *c, Ast *e, Type *to) {
    bool tagged = to->kind == TYPE_STRUCT && to->is_tagged;
    if (to->kind != TYPE_ENUM && !tagged) {
        Ast_Dot_Name *first = first_dot_name(e);
        diag_error(c->diag, first->pos, "'." STR_FMT "' needs an enum type, not '" STR_FMT "'", STR_ARG(first->name),
                   STR_ARG(type_name(c->arena, to)));
        e->type = nullptr;
        return;
    }
    e->type = nullptr;
    if (e->kind == AST_DOT_NAME && tagged) {
        Ast_Dot_Name *dot = (Ast_Dot_Name *)e;
        s32 index;
        dot->made = void_member_value(c, to, dot->name, dot->name_pos, e, &index, {});
        if (dot->made) e->type = to;
        return;
    }
    if (e->kind == AST_DOT_NAME) {
        Ast_Dot_Name *dot = (Ast_Dot_Name *)e;
        s32 index;
        Ast_Const *member = find_enum_member(c, to, dot->name, dot->name_pos, &index);
        if (!member) return;
        e->type = to;
        e->is_constant = true;
        e->constant = member->constant;
        return;
    }
    if (!to->is_flags) {
        bool tilde = e->kind == AST_UNARY;
        diag_error(c->diag, e->pos, "%s needs %s, not '" STR_FMT "'",
                   token_kind_name(tilde ? TOKEN_TILDE : ((Ast_Binary *)e)->op), tilde ? "an integer" : "integers",
                   STR_ARG(type_name(c->arena, to)));
        return;
    }
    if (e->kind == AST_UNARY) {
        Ast *operand = ((Ast_Unary *)e)->operand;
        convert_member(c, operand, to);
        if (!operand->type) return;
        e->constant = wrap_to(~operand->constant, to);
    } else {
        Ast_Binary *b = (Ast_Binary *)e;
        // An operand that isn't a member is an untyped constant, which
        // converts to a flags type only if it's the integer 0, its empty
        // set: .A | 1 is "mismatched types 'Look' and 'int' for '|'; cast
        // one of them", as f | 1 is (check_unify_enums).
        if (b->left->type == &type_untyped_member) convert_member(c, b->left, to);
        if (b->right->type == &type_untyped_member) convert_member(c, b->right, to);
        if (!b->left->type || !b->right->type) return;
        if (!check_unify_enums(c, b, b->left->type, b->right->type, token_kind_name(b->op))) return;
        b->operand_type = to;
        e->constant = fold_typed(b->op, b->left->constant, b->right->constant, to);
    }
    e->type = to;
    e->is_constant = true;
}

// Whether e is the constant 0 untyped, which a flags type takes as its empty
// set (spec 3.18). An integer with no value (has_failed_run) isn't known to
// be.
static bool is_untyped_zero(Ast *e) {
    return e->type == &type_untyped_int && e->is_constant && e->constant == 0;
}

bool check_convert(Checker *c, Ast *e, Type *to) {
    Type *from = e->type;
    if (!from || !to) return true;
    // Any value converts to Preload's Any (spec 3.16), which only Any
    // itself does: nothing converts from it, nor to a []Any or a *Any.
    if (to == c->any_type && from != to) {
        convert_to_any(c, e);
        return true;
    }
    // .{...} takes the struct type it meets, and its values are checked
    // against that struct's fields now, nested .{...} included. Any other
    // type has no fields to give it: reported here, as a constant that
    // doesn't fit is. .[...] takes an array type, or a view's elements
    // (convert_array_literal).
    if (from == &type_untyped_literal) {
        Ast_Literal *literal = (Ast_Literal *)e;
        if (literal->is_array) {
            convert_array_literal(c, literal, to);
            return true;
        }
        if (to->kind != TYPE_STRUCT) {
            ast_error(c->diag, e, "a '.{' literal needs a struct type, not '" STR_FMT "'",
                      STR_ARG(type_name(c->arena, to)));
            e->type = nullptr;
            return true;
        }
        check_literal_values(c, literal, to);
        e->type = to;
        return true;
    }
    // .FREE takes the enum it meets, the same way (convert_member).
    if (from == &type_untyped_member) {
        convert_member(c, e, to);
        return true;
    }
    // null takes the pointer type it meets, as an untyped constant takes a
    // number type: p : *int = null; makes it a *int, still the constant 0.
    // A procedure value may be null too: f : (int) -> int = null;.
    if (from == &type_null) {
        if (!type_is_pointer(to) && to->kind != TYPE_PROC) return false;
        e->type = to;
        return true;
    }
    if (type_is_untyped(from)) {
        // An untyped constant takes the number type it meets, if its value
        // is one of the type's: an integer one, any integer or float type;
        // a float one, a float type only (no float becomes an integer
        // implicitly, spec 6.4). Its value is converted to the type's.
        if (to->kind == TYPE_FLOAT) {
            // Only an untyped float's constant is a double's bits; an
            // untyped integer's is the integer, which fits any float type.
            if (from == &type_untyped_float && !float_fits(e, to)) {
                f64 value = f64_from_bits(e->constant);
                ast_error(c->diag, e, "%g doesn't fit in '" STR_FMT "'", value,
                          STR_ARG(type_name(c->arena, to)));
            }
            e->constant = float_bits(e, to);
            e->type = to;
            return true;
        }
        // The untyped 0 is a flags type's empty set (spec 3.18), since a
        // condition must be a bool: (f & .VISIBLE) != 0. No other number
        // converts to an enum, nor does one with no value (has_failed_run).
        if (to->kind == TYPE_ENUM) {
            if (!is_untyped_zero(e) || !to->is_flags) return false;
            e->type = to;
            return true;
        }
        if (from == &type_untyped_float || to->kind != TYPE_INTEGER) return false;
        if (!fits((s64)e->constant, to)) {
            ast_error(c->diag, e, "%lld doesn't fit in '" STR_FMT "'", (long long)e->constant,
                      STR_ARG(type_name(c->arena, to)));
        }
        e->type = to;
        return true;
    }
    // A string literal's bytes are stored with a zero after them, so C can
    // read them through a *u8 (spec 3.8): the literal converts to its bytes'
    // address, though its type stays string (lowering looks at where it
    // goes), and so does constant data holding one (is_literal_string): a
    // constant, or a string field or element of one. Any other string's
    // bytes may go on past its count, so it doesn't (type_converts). One a
    // #run with no value would have held (might_be_literal_string) might
    // have been a literal: it says nothing, nor does one at an index with no
    // value.
    if ((is_literal_string(e) || might_be_literal_string(e)) && is_c_string(to)) return true;
    // A *S whose struct S holds the struct `to` points at two ways through
    // using fields (spec 3.21) is said here, and the value's type cleared,
    // as a literal's mistake is, so nothing more is said of it.
    if (!check_base_conversion(c, from, to, e)) {
        e->type = nullptr;
        return true;
    }
    // An array place seen as a view is seen where it is (lowering's
    // lower_view_of): the view holds its address.
    bool converts = type_converts(from, to);
    if (!converts && might_hold_base(from, to)) {
        e->might_convert = true;
        return true;
    }
    if (converts && from->kind == TYPE_ARRAY && to->kind == TYPE_VIEW && expr_is_place(e)) mark_address_taken(e);
    return converts;
}

static String member_path_text(Checker *c, Type *t, Array<s32> path, String root);

// Whether struct s's braces declare a using field, an anonymous member's
// braces included: only then can a pointer to it convert to a pointer to
// another struct (spec 3.21).
static bool declares_using(Ast_Struct *s) {
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->is_using || (field->anonymous && declares_using(field->anonymous))) return true;
    }
    return false;
}

// The struct is laid out only when the conversion may go through its using
// fields: one into a *void, or from a struct declaring none, needs nothing
// of it, and laying it out in a body a #run reaches while the structs are
// being laid out could close a circle that isn't there. A field's place is
// decided by those before it, laid out by then even in a struct still under
// way, so whether it's a guess is known here.
bool check_base_conversion(Checker *c, Type *from, Type *to, Ast *value) {
    if (!from || !to || !type_is_pointer(from) || !type_is_pointer(to)) return true;
    Type *t = from->pointee;
    if (t->kind != TYPE_STRUCT || to->pointee->kind != TYPE_STRUCT || t == to->pointee) return true;
    if ((t->decl && !declares_using(t->decl)) || !check_layout(c, t)) return true;
    Array<s32> path = {}, other = {};
    s32 found = type_find_base(t, to->pointee, &path, &other);
    bool ambiguous = found == 2;
    if (found == 1 && t->size_unknown) value->might_convert = true;
    if (ambiguous) {
        String from_name, to_name;
        check_type_names(c, from, to, &from_name, &to_name);
        ast_error(c->diag, value,
                  "'" STR_FMT "' converts to '" STR_FMT "' two ways, through '" STR_FMT "' and through '" STR_FMT
                  "'; take the address of the one meant",
                  STR_ARG(from_name), STR_ARG(to_name), STR_ARG(member_path_text(c, t, path, {})),
                  STR_ARG(member_path_text(c, t, other, {})));
    }
    array_free(&path);
    array_free(&other);
    return !ambiguous;
}

// Whether struct t holds, through value using fields, one of unknown type
// (might_hold_base), an anonymous member's fields being its outer's. Each
// struct is searched once (`seen`). One not laid out, or still under way (a
// body a #run in one of its counts reaches), has no fields to go by: none.
static bool holds_unknown_base(Type *t, Array<Type *> *seen) {
    Ast_Struct *s = t->decl;
    if (!s || s->resolve != RESOLVE_DONE || s->declared != t) return false;
    for (s64 i = 0; i < seen->count; i++) {
        if ((*seen)[i] == t) return false;
    }
    array_add(seen, t);
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->index < 0) continue;
        Type_Field *held = &t->fields[field->index];
        if (!field->anonymous && (!held->is_using || holds_pointer_or_view(field->type_expr))) continue;
        if (!held->type) return true;
        if (held->type->kind == TYPE_STRUCT && holds_unknown_base(held->type, seen)) return true;
    }
    return false;
}

bool might_hold_base(Type *from, Type *to) {
    if (!type_is_pointer(from) || !type_is_pointer(to)) return false;
    if (from->pointee->kind != TYPE_STRUCT || to->pointee->kind != TYPE_STRUCT) return false;
    Array<Type *> seen = {};
    bool might = holds_unknown_base(from->pointee, &seen);
    array_free(&seen);
    return might;
}

bool type_converts(Type *from, Type *to) {
    if (!from || !to || from == to) return true;
    if (from->kind == TYPE_INTEGER && to->kind == TYPE_INTEGER) return widens(from, to);
    // A *void is a pointer to anything (C's void *), so malloc's result goes
    // into any pointer, and any pointer into free's argument. A pointer to a
    // struct becomes one to the struct it holds through value using fields
    // (spec 3.21), when exactly one is at the shallowest depth that has one
    // (type_find_base): a *Player is a *Entity, moved to its entity field
    // where it converts (lowering's convert_base_pointer). No other pointer
    // becomes another without a cast: a *u8 isn't a *int, a *Entity isn't
    // a *Player, and a **int isn't a **void (what it points at, a *int,
    // isn't a *void).
    if (type_is_pointer(from) && type_is_pointer(to)) {
        if (from->pointee == &type_void || to->pointee == &type_void) return true;
        Array<s32> path = {}, other = {};
        bool through_using = type_find_base(from->pointee, to->pointee, &path, &other) == 1;
        array_free(&path);
        array_free(&other);
        return through_using;
    }
    // An array is seen through a view of its elements (spec 3.13 and
    // 5.17): [N]T becomes the []T of its N T's, wherever it is (lowering).
    // Never the other way: a view's count isn't known while compiling.
    if (from->kind == TYPE_ARRAY && to->kind == TYPE_VIEW) return from->element == to->element;
    // So is a resizable array (spec 3.17): [..]T becomes the []T of its
    // count elements at its data, read where it converts (lowering). Never
    // the other way: a view has no allocator, and owns no memory.
    if (from->kind == TYPE_RESIZABLE && to->kind == TYPE_VIEW) return from->element == to->element;
    // Every float32 value is a float64 one, so a float32 widens; the other
    // way loses precision, and takes a cast.
    return from == &type_float32 && to == &type_float64;
}

void report_null_without_a_type(Checker *c, Ast *e) {
    ast_error(c->diag, e, "null needs a pointer type, as in p : *int = null;");
}

void check_default_type(Checker *c, Ast *e) {
    if (e->type == &type_untyped_int) {
        e->type = &type_int;
    } else if (e->type == &type_untyped_float) {
        check_convert(c, e, &type_float32);  // reports a value too large for it
    } else if (e->type == &type_untyped_literal) {
        // There's no default struct, nor element type: the type must be
        // written.
        const char *example = ((Ast_Literal *)e)->is_array ? "int.[1, 2]" : "Vec2.{1, 2}";
        ast_error(c->diag, e, "this literal's type isn't known; write it before the '.', as in %s", example);
        e->type = nullptr;
    } else if (e->type == &type_untyped_member) {
        // Nor a default enum: the member's must be written.
        diag_error(c->diag, first_dot_name(e)->pos,
                   "this member's enum isn't known; write it with its enum, as in Mode.FREE");
        e->type = nullptr;
    }
}

Type *check_value(Checker *c, Ast *e) {
    // In a #modify block (spec 7.12), a written type is a value wherever a
    // value goes, of type Type: `T = s64;`, `t := int;`.
    if (c->modify && expr_names_type(c, e)) return check_type_value(c, e) ? &type_type : nullptr;
    Type *t = check_expression(c, e);
    if (t == &type_void) {
        // Only a call has type void.
        Ast_Call *call = (Ast_Call *)e;
        ast_error(c->diag, e, "'" STR_FMT "' returns nothing, so it has no value",
                  STR_ARG(callee_name(c, call)));
        e->type = nullptr;
        return nullptr;
    }
    return t;
}

// The type of operand e of a built-in operator, e checked as a value to
// type t (null after a mistake): a literal, or a member without its enum
// unless `members` (== != | & ^ and ~ take one, spec 3.18), waits for a
// type no built-in operator gives it, said (check_default_type: .{...}
// meets no type here), and is null then. check_operand and
// check_member_operand are it, of e checked as a value.
static Type *builtin_operand(Checker *c, Ast *e, Type *t, bool members) {
    if (!t || !type_waits_for_one(t) || (members && t == &type_untyped_member)) return t;
    check_default_type(c, e);
    return nullptr;
}

Type *check_operand(Checker *c, Ast *e) {
    return builtin_operand(c, e, check_value(c, e), false);
}

// check_operand for the value beside a member's name in an == or a !=
// (check_binary's names_a_member path), a tag test when the value is a
// tagged union: the value may be a member without its enum itself, which
// then keeps type_untyped_member, to take the other operand's type (spec
// 3.18). The built-in operators' other operands are builtin_operand's.
static Type *check_member_operand(Checker *c, Ast *e) {
    return builtin_operand(c, e, check_value(c, e), true);
}

// An integer literal (spec 6.4): up to int's largest value it's an untyped
// constant; above, it can only be a u64 (the lexer refused anything past 64
// bits).
static Type *check_int(Ast_Int *number) {
    number->is_constant = true;
    number->constant = number->value;
    return number->value <= (u64)INT64_MAX ? &type_untyped_int : type_from_name(str("u64"));
}

// A float literal: an untyped float constant, the double the lexer read.
static Type *check_float(Ast_Float *number) {
    number->is_constant = true;
    number->constant = f64_bits(number->value);
    return &type_untyped_float;
}

// "'Vec2' is a type, not a value", at a struct's name used as a value; a
// module's as written, "'J.Vec2' is a type, not a value" (written_name).
static void report_type_as_value(Checker *c, Ast_Name *name) {
    diag_error(c->diag, name->pos, "'" STR_FMT "' is a type, not a value", STR_ARG(written_name(c, name)));
}

// A name nothing declares, used as a value: "unknown identifier 'foo'".
// A module's name, J.x, that its module doesn't make public is "'x' isn't
// one of json's public names" (checker.cpp's report_not_public) instead.
// A built-in type's name (int, string, ...) isn't declared, but isn't
// unknown either: it's said to be a type, as a struct's name is
// (report_type_as_value), or, being called, "'s64' isn't a procedure, so
// it can't be called". Any other name is nothing to report when a #load
// or a top-level #if's condition failed, or a block comment is never
// closed: the missing file, the branches never decided or the comment may
// declare it (Checker.lost_a_file); nor after a failed #if in the body, or
// a broken statement that may have been one: a branch may declare it
// (Checker.lost_a_local), as may a using parameter whose type is unknown,
// though not in a default value, which can't name its fields (spec 7.2).
// A decider, which knows only the base, says first whether a top-level #if's
// branch declares it (check_in_a_branch); not for a built-in type's name,
// which means the built-in type there, even when a branch declares a
// constant of that name.
static void report_undeclared(Checker *c, Ast_Name *name, bool called) {
    if (name->module) {
        // J.x, x none of J's module's public names, a built-in type's
        // name too (spec 2.14).
        report_not_public(c, name->module, name->name, name->pos);
    } else if (!type_from_name(name->name)) {
        // Two imports' declarations of it, said already: it means neither.
        if (check_said_ambiguous(c, name->pos)) return;
        if (c->deciding && check_in_a_branch(c, name->name, name->pos)) return;
        if (!c->lost_a_file && (!c->lost_a_local || c->default_of)) {
            diag_error(c->diag, name->pos, "unknown identifier '" STR_FMT "'", STR_ARG(name->name));
        }
    } else if (called) {
        diag_error(c->diag, name->pos, "'" STR_FMT "' isn't a procedure, so it can't be called", STR_ARG(name->name));
    } else {
        report_type_as_value(c, name);
    }
}

// "a default value can't use the parameter 'times'", at a parameter's name
// in one of its procedure's default values (Checker.default_of).
static void report_parameter_in_default(Checker *c, Ast_Name *name) {
    diag_error(c->diag, name->pos, "a default value can't use the parameter '" STR_FMT "'", STR_ARG(name->name));
}

static Type *check_using_name(Checker *c, Ast_Name *name, Using_Name *through);

// A name used as a value: a variable's or parameter's value, or a
// constant's, which is known while compiling, or a procedure, of its
// procedure type (a constant naming one too), one taking a '..T' last
// included, its type saying so (spec 3.15). One that takes C's bare '..' has
// no procedure type: "'printf' can't be a value: it takes C's '..', which no
// procedure type can say". Nor has one with parameters after its '..T'
// (issue #197): "'log' can't be a value: its parameters after '..' take only
// their default values, which a procedure type doesn't keep". Nor is main a
// value: "'main' can't be a value: it's where the program starts"; nor a
// #compiler one: "'create_workspace' can't be a value: the compiler does
// it", or for Preload's __runtime_error, which the compiler doesn't do,
// "'__runtime_error' can't be a value: it has no code of its own, only
// calls". In a default value, a parameter is "a default value can't use the
// parameter 'times'". Nor is a built-in procedure a value: "'array_add'
// can't be a value: it's built into the language". Nor a generic one (spec
// 7.11), which has no procedure type: "'max' is generic; call it, or wrap
// one instance in a procedure". A field of a using parameter's struct (spec
// 3.21) is the field, through the parameter (check_using_name).
//
// The name is looked up first, by check_name or by a caller that looks it
// up to see what it declares (check_callee, check_member): decl and
// *through are what check_lookup found, so the using parameters' fields are
// walked once. *through's paths are freed.
static Type *check_named(Checker *c, Ast_Name *name, Ast *decl, Using_Name *through) {
    name->decl = decl;
    if (!decl) {
        report_undeclared(c, name, false);
        return nullptr;
    }
    if (through->found) return check_using_name(c, name, through);
    switch (decl->kind) {
    case AST_VAR: return decl->type;
    case AST_PARAM:
        // A default value is worked out in the caller, before the call it
        // fills in, where none of the procedure's parameters exists yet
        // (spec 7.2). They hide the top level's names there all the same
        // (checker.cpp's check_defaults), so the name is the parameter, not
        // a global of its name, and is refused.
        if (c->default_of) {
            report_parameter_in_default(c, name);
            return nullptr;
        }
        return decl->type;
    case AST_CONST:
        name->is_constant = decl->is_constant;
        name->constant = decl->constant;
        return decl->type;
    case AST_PROC: {
        // A broken declaration may not even be a procedure (x :: 5 6; or
        // x : int = 1 2;): its type is unknown, so there's nothing to say.
        // Nor is there about a signature in a circle, said already. Each
        // refusal below names the procedure as written, J.max for a
        // module's reached through named import J (spec 2.14,
        // written_proc_name).
        Ast_Proc *proc = (Ast_Proc *)decl;
        if (proc->is_broken || !check_proc_signature(c, proc)) return nullptr;
        // A generic procedure (spec 7.11) is none of its instances until a
        // call says which, so it has no procedure type to be a value of.
        if (proc->is_generic) {
            diag_error(c->diag, name->pos, "'" STR_FMT "' is generic; call it, or wrap one instance in a procedure",
                       STR_ARG(written_proc_name(c, name, proc)));
            return nullptr;
        }
        // main is C's main, returning C's int to the program's start-up
        // code and, with Preload, taking C's argc and argv (lower.cpp, spec
        // 7.4), none of which its type, (), says: a call through a value of
        // it would call it as the wrong function. A direct call knows. So
        // too rig test's displaced main (Ast_Proc.is_displaced_main), as in
        // rig build's program, but where the made main names it (bound): a
        // main marked #test, which the test's own refusal says.
        if (proc->is_program_main || (proc->is_displaced_main && !name->bound)) {
            diag_error(c->diag, name->pos, "'main' can't be a value: it's where the program starts");
            return nullptr;
        }
        // A test (spec 7.14) is run by rig test alone, never by a program:
        // its made main names each (bound) to pass it to the runner.
        if (proc->is_test && !name->bound) {
            report_test_used(c, name, proc);
            return nullptr;
        }
        // One whose own check said a mistake (a test's signature refused,
        // check_test_signature) is passed over there: converting it to
        // Testing's Test.body would only say it again, at the main file's
        // 1:1, where nothing of it is written.
        if (name->bound && proc->had_errors) return nullptr;
        // A #compiler procedure (spec 7.9) has no code in any module, so it
        // has no address: only a direct call, which the compiler does, can
        // name it. Preload's __runtime_error is one the compiler doesn't do,
        // since lowering makes each call of it a panic, so its refusal says
        // what it lacks instead.
        if (proc->is_compiler) {
            if (proc == c->file->runtime_error) {
                diag_error(c->diag, name->pos, "'" STR_FMT "' can't be a value: it has no code of its own, only calls",
                           STR_ARG(written_proc_name(c, name, proc)));
            } else {
                diag_error(c->diag, name->pos, "'" STR_FMT "' can't be a value: the compiler does it",
                           STR_ARG(written_proc_name(c, name, proc)));
            }
            return nullptr;
        }
        if (proc->is_c_variadic) {
            diag_error(c->diag, name->pos,
                       "'" STR_FMT "' can't be a value: it takes C's '..', which no procedure type can say",
                       STR_ARG(written_proc_name(c, name, proc)));
        } else if (has_params_after_dots(proc) && !proc->is_foreign && !proc->is_c_call &&
                   proc->params[variadic_index(proc)]->type) {
            // A call through a value gives every parameter, but nothing
            // gives one after a '..T' parameter: only its default fills it,
            // which a procedure type doesn't keep (issue #197, spec 3.15).
            // A '..T' refused at its '..' (a foreign or #c_call
            // procedure's), or whose T is an error, was said already.
            diag_error(c->diag, name->pos,
                       "'" STR_FMT "' can't be a value: its parameters after '..' take only their default values, "
                       "which a procedure type doesn't keep",
                       STR_ARG(written_proc_name(c, name, proc)));
        }
        return proc->type;  // null when a part of its signature was an error, reported
    }
    // An instance's type parameter (spec 7.11) and a type alias (spec 3.22)
    // are types as a struct's name is: "'T' is a type, not a value". A
    // generic struct's name alone is no type (spec 3.23), and says so as
    // where a type goes.
    case AST_STRUCT:
        if (((Ast_Struct *)decl)->is_generic) {
            report_generic_struct(c, (Ast_Struct *)decl, name->pos, name->module ? name->module->alias : String{});
            return nullptr;
        }
        report_type_as_value(c, name);
        return nullptr;
    case AST_ENUM:
    case AST_ALIAS: report_type_as_value(c, name); return nullptr;
    // A built-in procedure (spec 3.17) has no procedure type, each call
    // being typed by its array, nor any code to point at: only a call names
    // it.
    case AST_BUILTIN:
        diag_error(c->diag, name->pos, "'" STR_FMT "' can't be a value: it's built into the language",
                   STR_ARG(name->name));
        return nullptr;
    // A named import's name (spec 2.14) is no value: only J.x is.
    case AST_LOAD: report_module_as_value(c, (Ast_Load *)decl, name->pos, {}, false); return nullptr;
    // A library's name (spec 7.6) is named only after #foreign.
    case AST_LIBRARY:
        report_library_named(c, (Ast_Library *)decl, name->pos, name->module ? name->module->alias : String{});
        return nullptr;
    default: RIG_ASSERT(!"not a declaration"); return nullptr;
    }
}

// A name used as a value (check_named), looked up here (lookup_name).
static Type *check_name(Checker *c, Ast_Name *name) {
    Using_Name through;
    Ast *decl = lookup_name(c, name, &through);
    return check_named(c, name, decl, &through);
}

// An extra argument (one after the fixed parameters of a procedure that
// takes C's '..') that has no type of its own yet takes Rig's default, as
// where it meets no type: an untyped integer an int; an untyped float a
// float64, though a float32 is the default elsewhere, since C receives a
// double either way and rounding it to a float32 first would only lose
// digits; null a *void, C's NULL. A member without its enum has none to
// take, and is reported as anywhere it meets no type (check_default_type).
// Anything else keeps its type.
static void give_extra_argument_a_type(Checker *c, Ast *arg) {
    Type *t = arg->type;
    if (t == &type_untyped_int) {
        check_default_type(c, arg);
    } else if (t == &type_untyped_float) {
        check_convert(c, arg, &type_float64);
    } else if (t == &type_null) {
        check_convert(c, arg, type_pointer_to(&type_void));
    } else if (t == &type_untyped_member) {
        check_default_type(c, arg);  // no parameter gives it its enum
    }
}

// Argument `index` (from 0), one after its fixed parameters, checked already
// (check_value), of a call of a foreign procedure that takes C's '..', named
// `name` as the call writes it (callee_name): what C's '...' receives. No
// parameter gives it a type, so it keeps its own, or takes a default
// (give_extra_argument_a_type), which must be one C can take: a number, an
// enum (as its integer type, spec 3.18), a bool or a pointer, which lowering
// passes after C's default argument promotions (type_c_promoted). A string
// literal goes as a C string, its bytes' address, as it does to a *u8
// (lowering looks at the literal, whose type stays string), and so does
// constant data holding one (is_literal_string): a constant, or a string
// field or element of one. C passes structs by rules Rig doesn't follow, and
// has no views or other Rig strings: each is refused, with what to pass
// instead, but one a #run with no value would have held
// (might_be_literal_string), which might have been a literal. So is a
// compound literal without its type: being told to write its type would
// only lead to the same refusal.
static void check_extra_argument(Checker *c, String name, Ast *arg, s64 index) {
    Type *t = arg->type;
    if (!t) return;  // its own mistake, reported already
    if (t == &type_untyped_literal) {
        bool is_array = ((Ast_Literal *)arg)->is_array;
        ast_error(c->diag, arg,
                  "argument %lld of '" STR_FMT "' is %s literal, which C's '...' can't take; pass %s a variable that "
                  "holds it",
                  (long long)(index + 1), STR_ARG(name), is_array ? "an array" : "a struct",
                  is_array ? "the .data of" : "a pointer to");
        arg->type = nullptr;
        return;
    }
    give_extra_argument_a_type(c, arg);
    t = arg->type;
    // A string a #run with no value would have held, its failure said
    // already, or never run (a generic's shadow,
    // Ast_File.no_compile_time_code), might have been a literal: it says
    // nothing. Any other type is refused whatever the #run gives.
    if (t && type_is_aggregate(t) && !is_literal_string(arg) && !might_be_literal_string(arg)) {
        const char *hint = t->kind == TYPE_STRUCT   ? "pass a pointer to it"
                           : t->kind == TYPE_STRING ? "pass its .data, which may not end with a zero, or a literal"
                                                    : "pass its .data";
        ast_error(c->diag, arg,
                  "argument %lld of '" STR_FMT "' has type '" STR_FMT "', which C's '...' can't take; %s",
                  (long long)(index + 1), STR_ARG(name), STR_ARG(type_name(c->arena, t)), hint);
    }
}

String callee_name(Checker *c, Ast_Call *call) {
    if (call->proc) return ast_written_as(c->file, c->arena, call->callee, call->proc, call->proc->name);
    if (call->callee->kind == AST_NAME) {
        return ast_written_as(c->file, c->arena, call->callee, nullptr, ((Ast_Name *)call->callee)->name);
    }
    return type_name(c->arena, call->callee_type);
}

s64 call_result_count(Ast_Call *call) {
    return call->proc ? call->proc->results.count : call->callee_type->result_count;
}

Type *call_result_type(Ast_Call *call, s64 i) {
    return call->proc ? call->proc->results[i]->type : call->callee_type->results[i];
}

s64 call_variadic_index(Ast_Call *call) {
    if (call->proc) return variadic_index(call->proc);
    return call->callee_type->is_variadic ? call->callee_type->param_count - 1 : -1;
}

Type *call_variadic_type(Ast_Call *call) {
    s64 dots = call_variadic_index(call);
    if (dots < 0) return nullptr;
    if (call->proc) return call->proc->params[dots]->type;
    return call->callee_type->params[dots];
}

// A spread that is one of a call's arguments, ..e: e is checked as an
// operand, so it keeps a type of its own, which a parameter never gives it
// (.. .[1, 2] is a literal whose type isn't known), and the spread has that
// type, for check_call to take or refuse. A spread anywhere else (a
// variable's value, an operand, a part of an argument) is check_spread's.
static void check_spread_argument(Checker *c, Ast_Spread *spread) {
    spread->type = check_operand(c, spread->operand);
}

// "only the arguments of a '..' parameter can be spread, as in
// f(..values)", at the spread's '..': a call's spread argument that no
// '..T' parameter takes, or that isn't the last argument (check_call; of a
// procedure with parameters after its '..T' one, a spread among the '..'
// arguments is kept, and the arguments after it are refused instead), or a
// spread anywhere else (check_spread). It then has no type, so nothing more
// is said about it; a call's argument counts as one of its own position.
static void refuse_spread(Checker *c, Ast *spread) {
    diag_error(c->diag, spread->pos, "only the arguments of a '..' parameter can be spread, as in f(..values)");
    spread->type = nullptr;
}

// The index, from 0, argument i of a call of proc had as the program wrote
// it, for a message: an instance's call lost the arguments of its
// generic's baked parameters (spec 7.11, check_generic_call), so its i-th
// comes after those of them before it. Every baked parameter is before any
// '..' one, so a '..' argument past the parameters comes after them all.
static s64 written_index(Ast_Proc *proc, s64 i) {
    if (!proc || !proc->instance) return i;
    Array<Ast_Param *> &params = proc->instance->generic->params;
    s64 kept = 0;
    for (s64 k = 0; k < params.count; k++) {
        if (params[k]->is_baked) continue;
        if (kept == i) return k;
        kept++;
    }
    return i + (params.count - kept);
}

// Argument `index` (from 0) of a call of `name`, checked already
// (check_value), converted to `to`, its parameter's type: "argument 2 of
// 'f' has type 'string', which can't be converted to 'int'", at it, with a
// hint where one helps (conversion_hint).
static void check_argument(Checker *c, Ast *arg, Type *to, s64 index, String name) {
    Type *from = arg->type;
    if (check_convert(c, arg, to)) return;
    String from_name, to_name;
    check_type_names(c, from, to, &from_name, &to_name);
    ast_error(c->diag, arg,
              "argument %lld of '" STR_FMT "' has type '" STR_FMT "', which can't be converted to '" STR_FMT
              "'" STR_FMT,
              (long long)(index + 1), STR_ARG(name), STR_ARG(from_name), STR_ARG(to_name),
              STR_ARG(conversion_hint(c, arg, from, to)));
}

// The '..' arguments of `call`, whose callee takes a '..T' parameter of
// type `view` (null when T is an error): the arguments from `fixed` to
// `given`, the call's count, or the end of a spread that more arguments
// follow, which check_call refuses (spec 5.10):
// - a spread, ..e, the last of them and the only one (check_call made sure),
//   passes e as the parameter's view: e's type must be exactly a []T, a
//   [N]T or a [..]T (the view of its elements, spec 3.17), its elements
//   never converted, or "'..' spreads a '[]int' into 'rest', which needs a
//   '[]Any'", at the '..'. Through a procedure value, whose type names no
//   parameter, the parameter is its type written ..T: "'..' spreads a
//   '[2]u8' into '..int', which needs a '[]int'";
// - otherwise each converts to T, as an argument to a T parameter does
//   ("argument 3 of 'sum' has type 'string', which can't be converted to
//   'int'", counted over all the arguments), and they go, in order, into a
//   [N]T of the caller's, call->gathered: made as any array type is, so too
//   many large T's are "'[3]Big' is too big", at the first of them.
static void check_variadic_arguments(Checker *c, Ast_Call *call, s64 fixed, s64 given, Type *view, String name) {
    Ast *last = given ? call->args[given - 1] : nullptr;
    if (last && last->kind == AST_SPREAD) {
        Type *from = last->type;
        if (!view || !from) return;  // T's mistake or the operand's, reported
        bool exact = from == view || ((from->kind == TYPE_ARRAY || from->kind == TYPE_RESIZABLE) &&
                                      from->element == view->element);
        if (!exact) {
            String from_name, view_name;
            check_type_names(c, from, view, &from_name, &view_name);
            String into = call->proc ? call->proc->params[fixed]->name
                                     : string_printf(c->arena, ".." STR_FMT,
                                                     STR_ARG(type_name(c->arena, view->element)));
            diag_error(c->diag, last->pos, "'..' spreads a '" STR_FMT "' into '" STR_FMT "', which needs a '" STR_FMT "'",
                       STR_ARG(from_name), STR_ARG(into), STR_ARG(view_name));
            last->type = nullptr;
            return;
        }
        // An array place spread is passed as a view of it where it is
        // (lowering's lower_view_of), which holds its address.
        Ast *operand = ((Ast_Spread *)last)->operand;
        if (from->kind == TYPE_ARRAY && expr_is_place(operand)) mark_address_taken(operand);
        return;
    }
    if (!view) return;
    Type *t = view->element;
    for (s64 i = fixed; i < given; i++) check_argument(c, call->args[i], t, written_index(call->proc, i), name);
    Position at = fixed < given ? call->args[fixed]->start : call->pos;
    call->gathered = check_array_type(c, t, (u64)(given - fixed), at, {});
}

// What a call's callee is (spec 5.10), filling in call->proc,
// call->builtin or call->callee_type; false when it's unknown or no
// procedure (reported):
// - a procedure's name, or a constant's that names one (OP :: add;): a call
//   of the procedure itself, call->proc; a generic one (spec 7.11) is
//   replaced there by the instance the call makes (check_generic_call);
// - a built-in procedure's name (spec 3.17): call->builtin, its signature
//   still to make from its arguments (check_builtin_call);
// - a value of a procedure type, a variable's or a parameter's (which hide
//   a procedure of their name), a field, an element, a call's result: a
//   call through the value, call->callee_type, checked as a call of the
//   procedure it holds would be;
// - anything else: "'x' isn't a procedure, so it can't be called" for a
//   name (a struct's, a built-in type's or a type parameter's too, spec
//   7.11; a module's as written, 'J.Mode', written_name), "a value of
//   type 'int' isn't a procedure, so it can't be called" for any other
//   value, at the callee.
static bool check_callee(Checker *c, Ast_Call *call) {
    Ast *callee = call->callee;
    Type *t = nullptr;
    name_module_member(c, callee);  // J.parse is a name, the module's
    if (callee->kind == AST_NAME) {
        Ast_Name *name = (Ast_Name *)callee;
        // A using parameter's field is a value, its walk's paths left for
        // check_named; a name that returns before, a procedure's, a
        // built-in's, a type's or none, wasn't found there, so has none to
        // free.
        Using_Name through;
        Ast *decl = lookup_name(c, name, &through);
        if (!decl || decl->kind == AST_STRUCT || decl->kind == AST_ENUM || decl->kind == AST_ALIAS) {
            name->decl = decl;
            if (decl) {
                diag_error(c->diag, name->pos, "'" STR_FMT "' isn't a procedure, so it can't be called",
                           STR_ARG(written_name(c, name)));
            } else {
                report_undeclared(c, name, true);
            }
            return false;
        }
        if (decl->kind == AST_PROC) {
            name->decl = decl;
            call->proc = (Ast_Proc *)decl;
            if (call->proc->is_test && !name->bound) report_test_used(c, name, call->proc);
            return true;
        }
        if (decl->kind == AST_BUILTIN) {
            name->decl = decl;
            call->builtin = (Ast_Builtin *)decl;
            return true;
        }
        // A variable's, a parameter's, a using parameter's field's or a
        // constant's value.
        t = name->type = check_named(c, name, decl, &through);
        if (decl->kind == AST_CONST && ((Ast_Const *)decl)->proc) {
            call->proc = ((Ast_Const *)decl)->proc;
            if (call->proc->is_test && !name->bound) report_test_used(c, name, call->proc);
            return true;
        }
        if (t && t->kind != TYPE_PROC) {
            diag_error(c->diag, name->pos, "'" STR_FMT "' isn't a procedure, so it can't be called",
                       STR_ARG(written_name(c, name)));
            return false;
        }
    } else {
        t = check_operand(c, callee);
        if (t && t->kind != TYPE_PROC) {
            ast_error(c->diag, callee, "a value of type '" STR_FMT "' isn't a procedure, so it can't be called",
                      STR_ARG(type_name(c->arena, t)));
            return false;
        }
    }
    call->callee_type = t;
    return t != nullptr;  // an unknown type was reported with its own mistake
}

// The fix every refusal of a #c_call body's use of a context ends with
// (spec 7.6): the push to write.
static const char *PUSH_A_CONTEXT = "as in push_context default_context { ... }";

// Whether a direct call of proc passes the context (spec 7.10): it has a
// body and is neither #c_call nor main, rig test's displaced one included
// (Ast_Proc.is_displaced_main; lower.cpp's takes_context says the same). A
// foreign or #compiler procedure takes none. False without Preload, whose
// programs have no context.
static bool needs_a_context(Checker *c, Ast_Proc *proc) {
    return c->file->context_type && proc->body && !proc->is_c_call && !proc->is_program_main &&
           !proc->is_displaced_main;
}

// Whether a call through a value of procedure type t does: t isn't #c_call.
// Every such value names a procedure that takes the context: main can't be
// a value, a foreign procedure's value is #c_call, a #compiler one is none
// (spec 3.15). False without Preload.
static bool type_needs_a_context(Checker *c, Type *t) {
    return c->file->context_type && t && t->kind == TYPE_PROC && !t->is_c_call;
}

// context (spec 7.10): the current context, a place of Preload's Context.
// It's in code that runs (Checker.in_code: a body, a #run's operand) and in
// a default value, worked out in each caller with the caller's context;
// anywhere else, a global's or a constant's value, an array's count outside
// a body, a top-level #if's condition, it's "'context' is only in a body,
// where a procedure runs". A #c_call body has none outside its pushes
// (Checker.contextless): "a #c_call procedure has no context until it
// pushes one, as in push_context default_context { ... }". Without Preload
// there is no Context, which is said first: "'context' needs Preload's
// 'Context', which the program doesn't have". In a default being checked,
// it makes the default need a context (Checker.needs_context).
static Type *check_context(Checker *c, Ast *e) {
    if (!c->file->context_type) {
        diag_error(c->diag, e->pos, "'context' needs Preload's 'Context', which the program doesn't have");
        return nullptr;
    }
    if (!c->in_code && !c->default_of) {
        diag_error(c->diag, e->pos, "'context' is only in a body, where a procedure runs");
        return nullptr;
    }
    if (c->contextless) {
        diag_error(c->diag, e->pos, "a #c_call procedure has no context until it pushes one, %s", PUSH_A_CONTEXT);
        return nullptr;
    }
    if (c->default_of) c->needs_context = true;
    return c->file->context_type;
}

// #caller_location where an expression is checked (spec 7.2): anywhere but
// a parameter's whole default value, which check_defaults types itself (its
// place is the call that leaves the parameter out, and nothing else has a
// call to be the place of). So a body's value, a global's or a constant's,
// an argument, a #run's operand and a part of a default (an argument of a
// call in one) are each refused at the '#', with Preload or without. It
// has no type, so nothing more is said of it.
static Type *check_caller_location(Checker *c, Ast *e) {
    diag_error(c->diag, e->pos,
               "'#caller_location' can only be a parameter's default value, as in loc: Source_Code_Location = "
               "#caller_location");
    return nullptr;
}

// How many arguments a direct call of proc must give at least (spec 5.10):
// its parameters up to and including the last one without a default value.
// After a gap, refused with the signature (check_defaults), only the
// trailing run of defaults can be left out: (a: int = 1, b: int, c: int =
// 3) takes 2 or 3 arguments. A #compiler procedure's defaults count the
// same, so their refusal is the one message; a procedure with a '..T'
// parameter or C's '..' is counted without them (check_call).
static s64 required_arguments(Ast_Proc *proc) {
    s64 required = proc->params.count;
    while (required > 0 && proc->params[required - 1]->default_value) required--;
    return required;
}

// What a call that matches its callee needs of the context (spec 7.6,
// 7.10): the callee takes one (needs_a_context, type_needs_a_context), or a
// parameter it leaves out has a default that needs one, worked out in the
// caller (Ast_Param.default_needs_context; the first such one is named). A
// #c_call body outside its pushes has none to give (Checker.contextless):
// "'twice' needs a context; ..." at the callee, or else "'sized' leaves out
// 'n', whose default value needs a context; ...", each ending in the push
// to write, once per call. In a default being checked, either makes the
// default need a context too (Checker.needs_context). The parameters left
// out are those from `left_out_from` on: after the arguments given, or
// after the '..T' parameter (issue #197).
static void check_call_context(Checker *c, Ast_Call *call, String name, s64 left_out_from) {
    Ast_Proc *proc = call->proc;
    bool takes = proc ? needs_a_context(c, proc) : type_needs_a_context(c, call->callee_type);
    Ast_Param *left_out = nullptr;
    if (proc) {
        for (s64 i = left_out_from; i < proc->params.count && !left_out; i++) {
            if (proc->params[i]->default_needs_context) left_out = proc->params[i];
        }
    }
    if (!takes && !left_out) return;
    if (c->default_of) c->needs_context = true;
    if (!c->contextless) return;
    if (takes) {
        ast_error(c->diag, call->callee,
                  "'" STR_FMT "' needs a context; a #c_call procedure has none until it pushes one, %s",
                  STR_ARG(name), PUSH_A_CONTEXT);
    } else {
        ast_error(c->diag, call->callee,
                  "'" STR_FMT "' leaves out '" STR_FMT
                  "', whose default value needs a context; a #c_call procedure has none until it pushes one, %s",
                  STR_ARG(name), STR_ARG(left_out->name), PUSH_A_CONTEXT);
    }
}

// A call of a built-in procedure (spec 3.17), call->builtin, whose
// arguments check_call has checked as values. A built-in has no '..'
// parameter, so a spread among them is refused (refuse_spread). They're
// counted against its parameters, as a procedure's are ("'array_add' takes
// 2 arguments, but 1 was given", at the callee). Then argument 1 must be a
// pointer to a resizable array: anything else is "argument 1 of
// 'array_add' must be a pointer to a resizable array (*[..]T), not
// '[..]int'", at it (an untyped one takes its default type first), and one
// with no type, its own mistake, says nothing more. Its T makes the call's
// signature, call->callee_type, never #c_call: the *[..]T, then an int
// when the built-in takes an index or a count, then a T when it takes an
// item, and a T result for array_pop (BUILTIN_PROCEDURES). From there the
// call is checked as a call through a value of that type would be: each
// other argument converts to its parameter's type (check_argument), and
// the call needs a context (check_call_context), the helper of Preload's it
// calls taking one. Its type is array_pop's T, void for the others, null
// after a mistake.
static Type *check_builtin_call(Checker *c, Ast_Call *call) {
    const Builtin_Procedure *entry = &BUILTIN_PROCEDURES[call->builtin->builtin];
    String name = call->builtin->name;
    s64 given = call->args.count;
    for (s64 i = 0; i < given; i++) {
        if (call->args[i]->kind == AST_SPREAD) refuse_spread(c, call->args[i]);
    }
    s64 n = entry->param_count();
    if (given != n) {
        ast_error(c->diag, call->callee, "'" STR_FMT "' takes %lld argument%s, but %lld %s given",
                  STR_ARG(name), (long long)n, n == 1 ? "" : "s", (long long)given, given == 1 ? "was" : "were");
        return nullptr;
    }
    Ast *array = call->args[0];
    check_default_type(c, array);
    Type *t = array->type;
    if (!t) return nullptr;
    if (!type_is_pointer(t) || t->pointee->kind != TYPE_RESIZABLE) {
        ast_error(c->diag, array,
                  "argument 1 of '" STR_FMT "' must be a pointer to a resizable array (*[..]T), not '" STR_FMT "'",
                  STR_ARG(name), STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    Type *element = t->pointee->element;
    Type *params[3];
    s64 count = 0;
    params[count++] = t;
    if (entry->takes_int) params[count++] = &type_int;
    if (entry->takes_item) params[count++] = element;
    call->callee_type = type_proc_of(params, count, &element, entry->returns_item ? 1 : 0, false, false);
    for (s64 i = 1; i < given; i++) check_argument(c, call->args[i], params[i], i, name);
    check_call_context(c, call, name, given);
    return entry->returns_item ? element : &type_void;
}

// "'f' takes 2 arguments, but 1 was given", at the callee of a call to
// `name` whose count doesn't fit its n parameters (count_arguments): "takes
// 1 to 3" ("1 or 2") when `required` of them must be given, "at least" its
// `fixed` ones when it takes `more` ('..T' or C's '..'), each counting the
// arguments as count_arguments does: `given`, or `before` a spread for "at
// least".
static void report_argument_count(Checker *c, Ast_Call *call, String name, s64 required, s64 n, s64 fixed, bool more,
                                  s64 given, s64 before) {
    if (required < n) {
        ast_error(c->diag, call->callee, "'" STR_FMT "' takes %lld %s %lld arguments, but %lld %s given",
                  STR_ARG(name), (long long)required, n - required == 1 ? "or" : "to", (long long)n, (long long)given,
                  given == 1 ? "was" : "were");
    } else {
        ast_error(c->diag, call->callee, "'" STR_FMT "' takes %s%lld argument%s, but %lld %s given",
                  STR_ARG(name), more ? "at least " : "", (long long)fixed, fixed == 1 ? "" : "s", (long long)before,
                  before == 1 ? "was" : "were");
    }
}

// Whether a call of `name` with `given` arguments fits its n parameters,
// counted as check_call and check_generic_call count them: the fixed ones,
// those before its '..T' one at `dots` (-1 when there's none), then any
// number more when it takes `more` ('..T' or C's '..'); a spread kept last
// stands for all of the '..T' ones, so it isn't counted (*spreads). A
// direct call of `proc` that takes no more may leave out the parameters
// with default values (spec 5.10); a call through a value, proc null,
// whose type keeps none, gives them all. Said when it doesn't fit
// (report_argument_count).
static bool count_arguments(Checker *c, Ast_Call *call, String name, Ast_Proc *proc, s64 n, s64 given, s64 dots,
                            bool more, bool *spreads) {
    s64 fixed = dots >= 0 ? dots : n;
    *spreads = dots >= 0 && given && call->args[given - 1]->kind == AST_SPREAD;
    s64 before = *spreads ? given - 1 : given;
    s64 required = proc && !more ? required_arguments(proc) : n;
    if (more ? before >= fixed : (given >= required && given <= n)) return true;
    report_argument_count(c, call, name, required, n, fixed, more, given, before);
    return false;
}

// Whether parameter i of `generic`, a baked one that isn't a $T: Type, has no
// type: its own is a mistake, or the parameter was refused before its type was
// looked at, said when the signature was checked, or its type is one a lost
// file may declare, and nothing was said (Checker.lost_a_file).
static bool mistyped_parameter(Ast_Proc *generic, s64 i) {
    return generic->had_errors && generic->params[i]->is_baked && !generic->params[i]->type;
}

// A call of a generic procedure (spec 7.11), call->proc the generic: its
// arguments checked, each as check_call checks one, a spread refused where
// check_call refuses one (refuse_spread), so it gives T nothing, then
// counted against the generic's parameters as check_call counts them
// (count_arguments), then the instance they make (check_generic.cpp's
// check_instance) taking the generic's place in call->proc, for check_call
// to go on with as with any call: each argument converts to its parameter's
// type in the instance, so once T is fixed, `max(x_s32, y_int)` is
// "argument 2 of 'max' has type 'int', which can't be converted to 's32'".
// False, the call having no type, after a count that doesn't fit or an
// inference that fails (said), or when the generic's signature isn't known
// (a circle, said) or had errors, said already: it makes no instance; and
// when check_instance makes none: the instance's own signature had errors,
// said once, or the generic's body has a syntax error
// (Ast_Proc.syntax_error), said by the parser. That one is asked only
// there, after the count, so a wrong count is said, as for a broken
// procedure's call (check_call), whether the call is before the generic or
// after it.
//
// A $T: Type parameter's argument (spec 7.11) is checked as a type value
// (check_type_value) when it names a type, and as a value otherwise, which
// check_instance refuses; so is that of one whose own type is a mistake,
// $T: Typo, said there, as it may have been meant to be a type's. Once the
// instance is known, the arguments of the baked parameters, $T: Type and $N:
// int, are dropped from the call: the instance has no parameter for them,
// and a type or a constant has no code (in editor mode they're kept in
// Ast_Call.baked, for the names written in them). Each such parameter is
// before any '..' one (check_generic_signature), so argument i is parameter
// i's. The messages about the arguments left count them as written
// (written_index).
static bool check_generic_call(Checker *c, Ast_Call *call) {
    Ast_Proc *generic = call->proc;
    s64 n = generic->params.count, given = call->args.count;
    for (s64 i = 0; i < given; i++) {
        Ast *arg = call->args[i];
        if (arg->kind == AST_SPREAD) {
            check_spread_argument(c, (Ast_Spread *)arg);
        } else if (i < n && (takes_a_type(generic->params[i]) || mistyped_parameter(generic, i)) &&
                   expr_names_type(c, arg)) {
            check_type_value(c, arg);
        } else {
            check_value(c, arg);
        }
    }
    if (!check_proc_signature(c, generic) || generic->had_errors) return false;
    s64 dots = variadic_index(generic);
    // A spread is kept as the last argument, or among the '..' arguments of
    // a generic with parameters after its '..T' one, which check_call says
    // more of; any other is refused here, and not again by check_call.
    for (s64 i = 0; i < given; i++) {
        bool kept = dots >= 0 && (i == given - 1 || (i >= dots && dots < n - 1));
        if (call->args[i]->kind == AST_SPREAD && !kept) refuse_spread(c, call->args[i]);
    }
    bool spreads;
    if (!count_arguments(c, call, callee_name(c, call), generic, n, given, dots, dots >= 0, &spreads)) return false;
    Ast_Proc *instance = check_instance(c, generic, call->args, call->callee, call->start);
    if (!instance) return false;
    call->proc = instance;
    s64 kept = 0;
    for (s64 i = 0; i < given; i++) {
        bool baked = i < n && (dots < 0 || i < dots) && generic->params[i]->is_baked;
        if (!baked) {
            call->args[kept++] = call->args[i];
        } else if (c->file->editor) {
            array_add(&call->baked, call->args[i]);  // their names, for an editor (Ast_Call.baked)
        }
    }
    call->args.count = kept;
    return true;
}

// The generic struct `name` names where a value goes (spec 3.23), or null:
// looked up as a value's name is (check_lookup), so a local of the struct's
// name hides it, and a built-in type's name never one, as it always means
// the type (spec 3.1). `at` is where the name is written.
static Ast_Struct *generic_struct_named(Checker *c, String name, Position at) {
    Ast *decl = type_from_name(name) ? nullptr : check_lookup(c, name, at, nullptr);
    if (!decl || decl->kind != AST_STRUCT || !((Ast_Struct *)decl)->is_generic) return nullptr;
    return (Ast_Struct *)decl;
}

// The generic struct a call names as its callee (spec 3.23, 5.20), whose
// instance, Map(string, int), it is, or null. The parser can't tell it
// from a call of a procedure: the callee's name, never in parentheses, as
// no type's is, is looked up as a callee's is (generic_struct_named); a
// module's, J.Box(int), among its module's public names.
static Ast_Struct *generic_struct_called(Checker *c, Ast *e) {
    if (e->kind != AST_CALL) return nullptr;
    Ast *callee = ((Ast_Call *)e)->callee;
    name_module_member(c, callee);
    if (callee->kind != AST_NAME || ast_in_parentheses(callee)) return nullptr;
    Ast_Name *name = (Ast_Name *)callee;
    if (!name->module) return generic_struct_named(c, name->name, callee->pos);
    Ast *decl = check_module_name(c, name->module, name->name, false);
    return decl && decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_generic ? (Ast_Struct *)decl : nullptr;
}

// Whether `callee`, a call's, checked and of no type, is a name that found
// no declaration: none has it, two imports do, or it's a module's, J.make,
// that isn't public. So is x.make when x is such a name, as x may be a named
// import that's missing. A built-in type's name is a type's.
static bool callee_undeclared(Ast *callee) {
    if (callee->kind == AST_MEMBER) callee = ((Ast_Member *)callee)->operand;
    if (callee->kind != AST_NAME || ((Ast_Name *)callee)->decl) return false;
    return ((Ast_Name *)callee)->module || !type_from_name(((Ast_Name *)callee)->name);
}

// A call: the callee (check_callee), then the arguments, whose own mistakes
// are reported even when the callee is wrong, after its: in source order (a
// spread argument's operand by check_spread_argument). A built-in's call is
// then check_builtin_call's, which matches its arguments itself; what
// follows is every other call's. Then the arguments against the
// parameters, the same for a procedure and for a value of a procedure
// type, named in the messages by callee_name: as many as there are
// ("'f' takes 2 arguments, but 1 was given", at the callee; a foreign
// procedure taking C's '..' "at least" its fixed ones), each converting to
// its parameter's type. A direct call of a procedure with default values
// (spec 5.10, 7.2) gives at least the parameters without one
// (required_arguments) and at most all of them: "'repeat' takes 1 to 3
// arguments, but 4 were given" ("1 or 2" when they differ by one). Only the
// arguments it gives convert; lowering passes the defaults of the others.
// A call through a value gives every argument, since a procedure type keeps
// no defaults. In a default value being checked (Checker.default_of), a
// direct call that leaves some out raises Checker.filled_depth to its
// callee's defaults_depth, which check_defaults counts in the default's
// depth. What the call needs of the context is check_call_context's, once
// the call matches. A callee with a '..T' parameter takes at least the
// fixed ones, those before it, and then any number more, or one spread
// (check_variadic_arguments), all of them its '..T' parameter's. A spread
// is only that: the last argument of such a call. Anywhere else among the
// arguments it's refused (refuse_spread), C's '..' included. With a spread
// kept, the arguments before it are exactly the fixed ones: fewer is the
// "at least" message, which doesn't count the spread; more is "'sum' takes
// its '..' arguments one by one or as one spread view, not both", at the
// spread's '..'. The parameters after the '..T' one (issue #197) take no
// argument: each is left out, and passed its default, at every call. So a
// spread among the '..' arguments of a call of such a procedure that more
// arguments follow is "'log' takes no argument after a spread: 'loc',
// after its '..' parameter, takes only its default value", at the first of
// them, and the arguments after the spread, checked as any expression is,
// are given to no parameter. The call's type is its first result's, void
// when there's none. A call of a generic procedure (spec 7.11) checks its
// arguments itself, and finds the instance they make, which it then calls
// (check_generic_call). A broken callee may have been a generic, whose $T:
// Type parameter takes a type: an argument that names one is checked as a
// type value (check_type_value), so it says nothing more. So may a name
// that found no declaration (callee_undeclared): one declared nowhere, a
// missing file's maybe; one its module keeps to itself; or one two imports
// have, said already (check_said_ambiguous), which means neither, nothing
// more being said of it (spec 2.14): Box(int), with two imports' generic
// Box.
static Type *check_call(Checker *c, Ast_Call *call) {
    // A call of a generic struct is its instance (spec 3.23), a type, which
    // is no value here: "'Map(string, int)' is a type, not a value", at its
    // name, where a type's name used as a value is said, once the instance
    // is worked out, its own mistakes (its count, its arguments') said
    // instead.
    Ast_Struct *generic_struct = generic_struct_called(c, call);
    if (generic_struct) {
        Position at = call->callee->pos;
        Ast_Name *callee = (Ast_Name *)call->callee;  // a name, generic_struct_called's
        String qualifier = callee->module ? callee->module->alias : String{};
        Type *t = check_struct_instance(c, generic_struct, qualifier, call->args, at, at);
        if (t) diag_error(c->diag, at, "'" STR_FMT "' is a type, not a value", STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    bool known = check_callee(c, call);
    bool generic = known && call->proc && call->proc->is_generic;
    bool broken = known && call->proc && call->proc->is_broken;
    bool undeclared = !known && callee_undeclared(call->callee);
    if (generic) {
        if (!check_generic_call(c, call)) {
            call->proc = nullptr;
            return nullptr;
        }
    } else {
        for (s64 i = 0; i < call->args.count; i++) {
            Ast *arg = call->args[i];
            if (arg->kind == AST_SPREAD) {
                check_spread_argument(c, (Ast_Spread *)arg);
            } else if ((broken || undeclared) && expr_names_type(c, arg)) {
                check_type_value(c, arg);
            } else {
                check_value(c, arg);
            }
        }
    }
    if (!known) return nullptr;
    if (call->builtin) return check_builtin_call(c, call);
    Ast_Proc *proc = call->proc;
    // A broken callee's parameters and return type are unknown: any
    // arguments may be right, and the call's type is unknown too. So is a
    // signature in a circle with this call (it needs the call's value), or
    // nested too deeply to check here: both were reported.
    if (proc && (proc->is_broken || !check_proc_signature(c, proc))) {
        call->proc = nullptr;
        return nullptr;
    }
    String name = callee_name(c, call);
    Type *callee = call->callee_type;
    s64 n = proc ? proc->params.count : callee->param_count, given = call->args.count;
    // The fixed parameters are those before the '..T' one, if any; those
    // after it (issue #197) take no argument, only their defaults.
    s64 dots = call_variadic_index(call);
    bool gathers = dots >= 0;
    s64 fixed = gathers ? dots : n;
    // A spread is all the '..' arguments, so a call of a procedure with
    // parameters after its '..T' one gives nothing after one: the first
    // argument after it is refused, and the call is checked as if it ended
    // at the spread, the others unchecked against any parameter.
    if (gathers && dots < n - 1) {
        for (s64 i = fixed; i < given - 1; i++) {
            if (call->args[i]->kind != AST_SPREAD) continue;
            ast_error(c->diag, call->args[i + 1],
                      "'" STR_FMT "' takes no argument after a spread: '" STR_FMT
                      "', after its '..' parameter, takes only its default value",
                      STR_ARG(name), STR_ARG(proc->params[dots + 1]->name));
            given = i + 1;
            break;
        }
    }
    // A generic's call refused its spreads before inference
    // (check_generic_call), these same ones.
    for (s64 i = 0; i < given && !generic; i++) {
        Ast *arg = call->args[i];
        if (arg->kind == AST_SPREAD && (!gathers || i != given - 1)) refuse_spread(c, arg);
    }
    // A procedure that takes C's '..' or a '..T' takes its fixed parameters
    // and any number more (count_arguments).
    bool more = gathers || (proc && proc->is_c_variadic);
    bool spreads;
    if (!count_arguments(c, call, name, proc, n, given, dots, more, &spreads)) {
        if (spreads) call->args[given - 1]->type = nullptr;  // not taken: nothing more to say of it
    } else if (spreads && given - 1 > fixed) {
        Ast *spread = call->args[given - 1];
        diag_error(c->diag, spread->pos,
                   "'" STR_FMT "' takes its '..' arguments one by one or as one spread view, not both",
                   STR_ARG(name));
        spread->type = nullptr;
    } else {
        // Only the arguments given convert: the default values were
        // converted with the signature.
        s64 converted = more ? fixed : given;
        for (s64 i = 0; i < converted; i++) {
            check_argument(c, call->args[i], proc ? proc->params[i]->type : callee->params[i],
                           written_index(proc, i), name);
        }
        // The parameters left out: those after the arguments given, or after
        // the '..T' one, whose arguments are all the others. Lowering puts
        // their defaults here, and theirs in turn: a default being checked
        // goes as deep as they do (check_defaults).
        s64 left_out_from = gathers ? dots + 1 : more ? n : given;
        if (c->default_of && proc && left_out_from < n && proc->defaults_depth > c->filled_depth) {
            c->filled_depth = proc->defaults_depth;
        }
        check_call_context(c, call, name, left_out_from);
        if (gathers) {
            check_variadic_arguments(c, call, fixed, given, call_variadic_type(call), name);
        } else {
            // A Rig procedure with C's bare '..' was reported, and takes C's
            // '..' only so its calls say nothing more: what C would refuse is
            // no mistake of theirs, since no C function receives it. Its
            // extra arguments just take their default types, and a literal
            // without one, or a member without its enum, stays unknown.
            for (s64 i = n; i < given; i++) {
                Ast *arg = call->args[i];
                if (proc->is_foreign) {
                    check_extra_argument(c, name, arg, i);
                } else if (arg->type && type_waits_for_one(arg->type)) {
                    arg->type = nullptr;
                } else {
                    give_extra_argument_a_type(c, arg);
                }
            }
        }
    }
    // A procedure whose return type is unknown gives an unknown type, so
    // nothing is said about it again.
    if (call_result_count(call)) return call_result_type(call, 0);
    return &type_void;
}

// Operators (spec 7.13): a use of an operator whose typed operand is of a
// type of the program's own, a struct's, a union's or an enum's, calls the
// operator declared for its operands' types, once the built-in operator
// has had them (checker.cpp's builtin_operator_takes). The call is made
// here, an ordinary direct call from then on. checker.h has the rules.

// Whether e, of type_untyped_member, would become a value of type t
// (convert_member), asked quietly: a .NAME, a member of enum t, or of
// tagged union t one that holds nothing (spec 3.20); ~ and | & ^ over
// them, which wait for a flags type (spec 3.18), when t is one and each
// .NAME in them is its member. What else convert_member refuses, .A | 1
// meeting t, it says once the operator is chosen.
static bool member_fits(Checker *c, Ast *e, Type *t) {
    if (e->kind == AST_DOT_NAME) {
        String name = ((Ast_Dot_Name *)e)->name;
        if (t->kind == TYPE_ENUM) return check_enum_values(c, t) && enum_member_index(c, t->enum_decl, name) >= 0;
        if (t->kind != TYPE_STRUCT || !t->is_tagged || !check_layout(c, t)) return false;
        for (s64 i = 0; i < t->fields.count; i++) {
            if (!string_eq(t->fields[i].name, name)) continue;
            check_late_field(c, t, (s32)i);
            return t->fields[i].type == &type_void;
        }
        return false;
    }
    if (t->kind != TYPE_ENUM || !t->is_flags) return false;
    if (e->kind == AST_UNARY) return member_fits(c, ((Ast_Unary *)e)->operand, t);
    // The operand that isn't a member is an untyped constant (first_dot_name).
    Ast_Binary *b = (Ast_Binary *)e;
    bool left = b->left->type != &type_untyped_member || member_fits(c, b->left, t);
    return left && (b->right->type != &type_untyped_member || member_fits(c, b->right, t));
}

// Whether operand e, checked as a value, matches parameter type t of an
// operator (spec 7.13), quietly: a typed operand only t itself, never a
// type it would convert to, a narrower integer or a pointer to a struct
// holding t's through a using field; an untyped integer constant an
// integer or float type; an untyped float a float type; a .NAME a type it
// names a member of (member_fits); a .{...} a struct or a union, a .[...]
// an array or a view, and null a pointer or a procedure type. *exact is
// cleared when the match converts: an untyped constant at a type but its
// default one, int or float32, or a value that waits for a type, null
// included. A generic operator's pattern that is a name is matched so too
// (check_generic.cpp's waiting_operand_fits, included after this file).
static bool operand_matches(Checker *c, Ast *e, Type *t, bool *exact) {
    Type *from = e->type;
    if (!t) return false;  // a parameter whose type is unknown, said with its declaration
    if (from == &type_untyped_int) {
        if (t != &type_int) *exact = false;
        return t->kind == TYPE_INTEGER || t->kind == TYPE_FLOAT;
    }
    if (from == &type_untyped_float) {
        if (t != &type_float32) *exact = false;
        return t->kind == TYPE_FLOAT;
    }
    if (from == &type_untyped_member) {
        *exact = false;
        return member_fits(c, e, t);
    }
    if (from == &type_untyped_literal) {
        *exact = false;
        if (((Ast_Literal *)e)->is_array) return t->kind == TYPE_ARRAY || t->kind == TYPE_VIEW;
        return t->kind == TYPE_STRUCT;
    }
    if (from == &type_null) {
        *exact = false;
        return type_is_pointer(t) || t->kind == TYPE_PROC;
    }
    return from == t;
}

// Whether operator proc's parameters match `operands`, `count` of them as
// written, left first (operand_matches each, in order), or, `swapped`, the
// two in the other order, for a #symmetric one; *exact whether every one
// matches exactly.
static bool operands_match(Checker *c, Ast_Proc *proc, Ast **operands, s64 count, bool swapped, bool *exact) {
    *exact = true;
    for (s64 i = 0; i < count; i++) {
        Ast *operand = operands[swapped ? count - 1 - i : i];
        if (!operand_matches(c, operand, proc->params[i]->type, exact)) return false;
    }
    return true;
}

// Whether type t, a typed operand's, may be of written type `written` of
// operator proc's parameter, whose name alone doesn't tell its type
// (operand_type_by_name), told without working it out: of the kind its
// shape tells (written_kind); a pointer's pointee as its written pointee
// tells, by name or by shape; and an instance's, Vec($N) or Vec(2), an
// instance of the generic struct it names (Ast_Instance.generic_struct),
// so no other struct is. One naming no generic struct, its signature's
// mistake, may be any struct. A name that tells nothing, $T or an alias
// under way, may be anything.
static bool type_may_be_written(Checker *c, Ast_Proc *proc, Type *t, Ast_Type *written) {
    Type_Kind kind;
    if (!written_kind(written, &kind)) return true;
    if (t->kind != kind) return false;
    if (kind == TYPE_POINTER) {
        Type *pointee = operand_type_by_name(c, proc, written->pointee);
        return pointee ? t->pointee == pointee : type_may_be_written(c, proc, t->pointee, written->pointee);
    }
    if (written->kind != AST_TYPE_INSTANCE) return true;
    bool built_in = !written->qualifier.count && type_from_name(written->name);
    Ast *found = built_in ? nullptr : check_written_top_level(c, written);
    if (!found || found->kind != AST_STRUCT || !((Ast_Struct *)found)->is_generic) return true;
    Ast_Struct *s = t->decl;
    return s && s->instance && s->instance->structure == s && s->instance->generic_struct == (Ast_Struct *)found;
}

// Whether operand e may match a parameter of operator proc written
// `written`, told without working that type out, so nothing is laid out
// for a declaration the use can't call (spec 7.13): by the type its name
// tells (checker.cpp's operand_type_by_name), as operand_matches matches
// it, but a .NAME, whose enum's members or tagged union's fields are read
// only once the type is worked out; else by what its shape tells: a typed
// operand's type as type_may_be_written has it, an untyped constant's
// never, a .NAME's or a .{...}'s only an instance's, a .[...]'s an
// array's or a view's, null's a pointer's or a procedure type's. A name
// that tells nothing, $T or an alias under way, may be anything.
static bool operand_may_match(Checker *c, Ast_Proc *proc, Ast *e, Ast_Type *written) {
    Type *from = e->type;
    Type *t = operand_type_by_name(c, proc, written);
    if (t) {
        if (from == &type_untyped_member) return t->kind == TYPE_ENUM || t->kind == TYPE_STRUCT;
        bool exact;
        return operand_matches(c, e, t, &exact);
    }
    Type_Kind kind;
    if (!written_kind(written, &kind)) return true;
    if (from == &type_untyped_int || from == &type_untyped_float) return false;
    if (from == &type_untyped_member) return kind == TYPE_STRUCT;
    if (from == &type_untyped_literal) {
        return ((Ast_Literal *)e)->is_array ? kind == TYPE_ARRAY || kind == TYPE_VIEW : kind == TYPE_STRUCT;
    }
    if (from == &type_null) return kind == TYPE_POINTER || kind == TYPE_PROC;
    return from && type_may_be_written(c, proc, from, written);
}

// Whether operator proc may serve `operands`, `count` of them as written,
// or, `swapped`, the two in the other order: each may match its parameter
// as written (operand_may_match). One that can't is passed over before its
// signature is checked.
static bool might_serve(Checker *c, Ast_Proc *proc, Ast **operands, s64 count, bool swapped) {
    for (s64 i = 0; i < count; i++) {
        Ast *operand = operands[swapped ? count - 1 - i : i];
        if (!operand_may_match(c, proc, operand, proc->params[i]->type_expr)) return false;
    }
    return true;
}

// Whether operator proc, which no use chooses, refused (Ast_Proc.refused)
// or with an operand's type unknown, its mistake said, would have served
// `operands`, `count` of them, had it been sound, as written or, a
// #symmetric one, swapped: each operand matches its parameter's type where
// that's known (operand_matches), quietly, an unknown one matching any. A
// generic one's patterns aren't matched, which could say its signature's
// mistakes again: one its parameters' written types may serve
// (might_serve, which the use asked already: an instance's operand only
// if it's an instance of that generic struct) would have. Its use then
// says nothing more (spec 7.13), as a call of a procedure whose signature
// has a mistake doesn't.
static bool would_have_served(Checker *c, Ast_Proc *proc, Ast **operands, s64 count) {
    if (proc->is_generic) return true;
    for (s64 order = 0; order < (proc->is_symmetric ? 2 : 1); order++) {
        bool matches = true, exact;
        for (s64 i = 0; i < count && matches; i++) {
            Type *t = proc->params[i]->type;
            matches = !t || operand_matches(c, operands[order ? count - 1 - i : i], t, &exact);
        }
        if (matches) return true;
    }
    return false;
}

// A declaration that matches a use (use_operator): whether its operands
// are swapped, #symmetric, and whether it matches exactly.
struct Operator_Match {
    Ast_Proc *proc;
    bool swapped;
    bool exact;
};

// Whether operator proc matches `operands`, `count` of them as written,
// left first, or, `swapped`, the two in the other order: a declaration
// that isn't generic by its parameters' types (operands_match), a generic
// one by its patterns (check_generic.cpp's match_operator_patterns, which
// takes them in its parameters' order). *exact as each says.
static bool operator_matches(Checker *c, Ast_Proc *proc, Ast **operands, s64 count, bool swapped, bool *exact) {
    if (!proc->is_generic) return operands_match(c, proc, operands, count, swapped, exact);
    Ast *ordered[2] = {operands[0], count == 2 ? operands[1] : nullptr};
    if (swapped) {
        ordered[0] = operands[1];
        ordered[1] = operands[0];
    }
    return match_operator_patterns(c, proc, ordered, count, exact);
}

// How a match ranks (spec 7.13): an exact one above one that converts, and
// at each, a declaration that isn't generic above a generic one.
static s32 match_rank(Operator_Match match) {
    return (match.exact ? 2 : 0) + (match.proc->is_generic ? 0 : 1);
}

// "'*' of 'Vec2' and 'int' matches 2 operators equally: 'operator*(Vec2,
// s32)' at PATH:L:C and 'operator*(Vec2, float32)' at PATH:L:C", at `at`:
// the operator as written, its operands' types as messages name them, an
// untyped integer's int (type_name), and every match left at the best
// rank, in declaration order, each at its 'operator' keyword, two whose
// names read alike with their types qualified (spec 9.1). An op=
// (`op`)'s first operand is the *x made for it (choose_assign_operator),
// named by x's type, as the op it may be worked out from names it: "'+='
// of 'Vec2' and 'int'" either way.
static void report_operators_equal(Checker *c, Token_Kind op, Token_Kind written, Ast **operands, s64 count,
                                   Array<Operator_Match> matches, Position at) {
    // The operands' types, two that read alike qualified (check_type_names).
    String names[2];
    Type *types[2] = {};
    for (s64 i = 0; i < count; i++) {
        Ast *operand = i == 0 && is_compound_assignment(op) ? ((Ast_Unary *)operands[0])->operand : operands[i];
        types[i] = operand->type;
        names[i] = type_name(c->arena, types[i]);
    }
    if (count == 2) check_type_names(c, types[0], types[1], &names[0], &names[1]);
    Array<u8> text = {};
    for (s64 i = 0; i < count; i++) {
        if (i > 0) add_text(&text, str(" and "));
        add_text(&text, string_printf(c->arena, "'" STR_FMT "'", STR_ARG(names[i])));
    }
    add_text(&text, string_printf(c->arena, " matches %lld operators equally: ", (long long)matches.count));
    // The matches' names, two that read alike qualified (check_operator_names).
    Array<Ast_Proc *> procs = {};
    for (s64 i = 0; i < matches.count; i++) array_add(&procs, matches[i].proc);
    String *names_of = arena_new_array<String>(c->arena, matches.count);
    check_operator_names(c, procs.data, procs.count, names_of);
    for (s64 i = 0; i < matches.count; i++) {
        if (i > 0) add_text(&text, str(i == matches.count - 1 ? " and " : ", "));
        Position p = matches[i].proc->pos;
        add_text(&text, string_printf(c->arena, "'" STR_FMT "' at " STR_FMT ":%d:%d", STR_ARG(names_of[i]),
                                      STR_ARG(c->diag->files[p.file].path), p.line, p.col));
    }
    diag_error(c->diag, at, "%s of %.*s", token_kind_name(written), (int)text.count, (const char *)text.data);
    array_free(&procs);
    array_free(&text);
}

Ast_Call *use_operator(Checker *c, Token_Kind op, Token_Kind written, Ast **operands, s64 count, Position at,
                       bool *said) {
    *said = false;
    // The candidates: op's declarations of `count` parameters, those
    // declared twice found first, a use in check()'s pass over the
    // declarations coming before that pass compares them. One whose
    // parameters' written types show it can't serve the use (might_serve)
    // is passed over before its parameters' types are checked, so a use
    // lays out no type only a parameter of an operator it doesn't call
    // names; any other's parameters' types are checked
    // (check_operator_params). One its declaration refused
    // (Ast_Proc.refused), or found declared twice, is never chosen, nor is
    // one whose operands' types aren't all known; one of those that would
    // have served the use (would_have_served), or one in a circle, said,
    // leaves the use quiet, when none other matches.
    check_operator_duplicates(c, op);
    Array<Operator_Match> matches = {};
    bool quiet = false;
    Array<Ast_Proc *> &declared = c->operators[op];
    for (s64 i = 0; i < declared.count; i++) {
        Ast_Proc *proc = declared[i];
        if (proc->params.count != count) continue;
        if (!might_serve(c, proc, operands, count, false) &&
            !(proc->is_symmetric && might_serve(c, proc, operands, count, true))) {
            continue;
        }
        if (!check_operator_params(c, proc)) {
            quiet = true;
            continue;
        }
        if (proc->refused || !operand_types_known(c, proc)) {
            quiet = quiet || would_have_served(c, proc, operands, count);
            continue;
        }
        // #symmetric serves the other order when the written one doesn't
        // match, so a declaration matches once.
        Operator_Match match = {proc, false, true};
        bool matched = operator_matches(c, proc, operands, count, false, &match.exact);
        if (!matched && proc->is_symmetric) {
            match.swapped = true;
            matched = operator_matches(c, proc, operands, count, true, &match.exact);
        }
        if (matched) array_add(&matches, match);
    }
    // The best are kept (match_rank): an exact match beats one that
    // converts, and then one that isn't generic beats a generic one, so a
    // generic makes no instance for a use another serves. Only those at
    // the best rank have the rest of their signatures checked, their
    // results' types laid out: one its rules refuse then, which matched,
    // leaves the use quiet if none is left, and the next rank's are taken.
    Array<Operator_Match> best = {};
    while (best.count == 0 && matches.count) {
        s32 top = 0;
        for (s64 i = 0; i < matches.count; i++) {
            if (match_rank(matches[i]) > top) top = match_rank(matches[i]);
        }
        s64 kept = 0;
        for (s64 i = 0; i < matches.count; i++) {
            Operator_Match match = matches[i];
            if (match_rank(match) != top) {
                matches[kept++] = match;
            } else if (!check_proc_signature(c, match.proc) || match.proc->refused) {
                quiet = true;
            } else {
                array_add(&best, match);
            }
        }
        matches.count = kept;
    }
    array_free(&matches);
    if (best.count == 0) {
        *said = quiet;
        return nullptr;
    }
    if (best.count > 1) {
        report_operators_equal(c, op, written, operands, count, best, at);
        array_free(&best);
        *said = true;
        return nullptr;
    }
    Operator_Match chosen = best[0];
    array_free(&best);
    // The call, at the operator, starting where the use does, its arguments
    // the operands in the parameters' order; its callee names the operator,
    // never checked as a value, as any call's isn't.
    Ast_Proc *proc = chosen.proc;
    Ast_Call *call = ast_new<Ast_Call>(c->arena, AST_CALL, at);
    call->start = count == 2 ? operands[0]->start : at;
    Ast_Name *callee = ast_new<Ast_Name>(c->arena, AST_NAME, at);
    call->callee = callee;
    call->reversed = chosen.swapped;
    for (s64 i = 0; i < count; i++) array_add(&call->args, operands[chosen.swapped ? count - 1 - i : i]);
    // A generic one calls the instance its operands make, as a call's
    // arguments make a generic's (check_generic.cpp's check_instance): one
    // per set of bindings, program-wide, its #modify run first. Its
    // refusal, said at the operator, is the use's error, never a reason to
    // choose another (spec 7.13); so is any reason it makes none, said.
    if (proc->is_generic) {
        proc = check_instance(c, proc, call->args, callee, at);
        if (!proc) {
            *said = true;
            return nullptr;
        }
    }
    callee->name = proc->name;
    callee->decl = proc;
    call->proc = proc;
    // Each operand converts to its parameter's type, an untyped one or one
    // waiting as an argument does: 300 doesn't fit in a u8.
    s64 errors = c->diag->error_count;
    for (s64 i = 0; i < count; i++) {
        Type *t = proc->params[i]->type;
        if (!check_convert(c, call->args[i], t)) report_no_conversion(c, call->args[i], t);
    }
    if (c->diag->error_count != errors) {
        *said = true;
        return nullptr;
    }
    check_call_context(c, call, proc->name, count);
    call->type = proc->results.count ? proc->results[0]->type : &type_void;
    return call;
}

// Whether operator op has a declaration of `count` parameters.
static bool declares_operator(Checker *c, Token_Kind op, s64 count) {
    Array<Ast_Proc *> &declared = c->operators[op];
    for (s64 i = 0; i < declared.count; i++) {
        if (declared[i]->params.count == count) return true;
    }
    return false;
}

// Whether one of a use's `count` operands is typed, of a type that takes
// operators (type_takes_operators, which no untyped constant, .NAME,
// .{...} or null has).
static bool has_own_operand(Ast **operands, s64 count) {
    bool own = false;
    for (s64 i = 0; i < count; i++) own = own || type_takes_operators(operands[i]->type);
    return own;
}

// Whether a use of `op` with `count` operands as written looks for a
// declared operator (spec 7.13): one of them is of a type that takes
// operators (has_own_operand), and op has a declaration of `count`
// parameters, or, for !=, == has one, which != is worked out from. && and
// || never look: neither can be declared.
static bool looks_for_operator(Checker *c, Token_Kind op, Ast **operands, s64 count) {
    if (!has_own_operand(operands, count)) return false;
    return declares_operator(c, op, count) ||
           (op == TOKEN_BANG_EQUAL && declares_operator(c, TOKEN_EQUAL_EQUAL, count));
}

// Whether what the program lacks (Checker.lost_a_file) may declare an
// operator for one of a use's `count` operands: for a type of the program's
// own files, only what they lack themselves (lost_declarations), as no
// module sees their names, unless one imports the program's scope (spec
// 2.14, Ast_Scope.imported_as), and then but for a #scope_file type's; for
// a module's type, or the predeclared Operating_System, which every module
// sees, anything.
static bool lost_operand_operator(Checker *c, Ast **operands, s64 count) {
    for (s64 i = 0; c->lost_a_file && i < count; i++) {
        Type *t = operands[i]->type;
        if (!type_takes_operators(t)) continue;
        Ast *decl = t->kind == TYPE_ENUM ? (Ast *)t->enum_decl : (Ast *)t->decl;
        if (decl == (Ast *)c->file->operating_system) return true;
        if (check_scope_of(c, decl->pos.file) != 0 || lost_declarations(c, 0)) return true;
        if (c->file->scopes[0].imported_as.count && ast_visibility(decl) != VISIBILITY_FILE) return true;
    }
    return false;
}

// Whether a use of `op` as written that no declared operator serves might
// have called a declaration of op the parser gave up on
// (Checker.operators_broken), or for !=, of ==, or one the program lacks
// (lost_operand_operator), when op can be declared: one of its operands is
// of a type that takes operators. It then says nothing more (spec 9.2), as
// a call of a broken procedure doesn't, its syntax error said.
static bool broken_operator_might_serve(Checker *c, Token_Kind op, Ast **operands, s64 count) {
    if (operator_can_be_declared(op) && lost_operand_operator(c, operands, count)) return true;
    bool broken = c->operators_broken[op] || (op == TOKEN_BANG_EQUAL && c->operators_broken[TOKEN_EQUAL_EQUAL]);
    return broken && has_own_operand(operands, count);
}

// The declared operator a use of `op` calls (spec 7.13), its `count` operands
// checked as values, as written, none null, the built-in operator not taking
// them: *call (use_operator); for a != only, *negated is set when it's worked
// out as !(a == b), no != matching but an == doing so, a declared != that
// matches coming first (negated may be null for a unary use). True when the
// use is decided here, *call null after a mistake, said: an ambiguity, an
// operand that doesn't convert, or, while a top-level #if's condition is
// decided, any use that looks for one (looks_for_operator), which would run
// code; and, *call null, nothing more said, when none matches, or the use
// doesn't look, but one that can't be chosen would have served
// (use_operator), or a broken declaration, or one the program lacks, might
// have (broken_operator_might_serve). False, nothing said, when none would:
// the built-in operator then says what it says.
static bool choose_operator(Checker *c, Token_Kind op, Ast **operands, s64 count, Position at, Ast_Call **call,
                            bool *negated) {
    if (!looks_for_operator(c, op, operands, count)) return broken_operator_might_serve(c, op, operands, count);
    if (c->deciding) {
        diag_error(c->diag, at, "a top-level #if's condition can't run code while compiling, for now");
        return true;
    }
    bool said;
    *call = use_operator(c, op, op, operands, count, at, &said);
    if (!*call && !said && op == TOKEN_BANG_EQUAL) {
        *call = use_operator(c, TOKEN_EQUAL_EQUAL, op, operands, count, at, &said);
        *negated = *call != nullptr;
    }
    return *call || said || broken_operator_might_serve(c, op, operands, count);
}

bool choose_assign_operator(Checker *c, Ast_Assign *assign, Type *to) {
    Ast *target = assign->targets[0], *value = assign->value;
    if (builtin_operator_takes(assign->op, to, value->type, is_untyped_zero(value))) return false;
    // The operands as written, x and e, which make the search as a binary
    // use's do: one of them typed, of a type of the program's own, and op=
    // or op declared with two parameters. With neither matching, nothing
    // more is said when a broken declaration of op= or op, or one the
    // program lacks, might have (broken_operator_might_serve).
    Token_Kind op = compound_operator(assign->op);
    Ast *operands[2] = {target, value};
    bool broken = broken_operator_might_serve(c, assign->op, operands, 2) ||
                  broken_operator_might_serve(c, op, operands, 2);
    bool declared = looks_for_operator(c, assign->op, operands, 2);
    if (!declared && !looks_for_operator(c, op, operands, 2)) return broken;
    bool said = false;
    if (declared) {
        // A declared op= changes what its first parameter points at: it is
        // given *x, made here at x, never checked again (check_target has
        // found x a place, which has an address), then e. x's address is
        // worked out first, then e, then the call (spec 5.18).
        Ast_Unary *address = ast_new<Ast_Unary>(c->arena, AST_UNARY, target->pos);
        address->start = target->start;
        address->op = TOKEN_STAR;
        address->operand = target;
        address->type = type_pointer_to(to);
        Ast *pointed[2] = {address, value};
        assign->call = use_operator(c, assign->op, assign->op, pointed, 2, assign->pos, &said);
        // The op= may keep the pointer, as any procedure given one may.
        if (assign->call) mark_address_taken(target);
        if (assign->call || said) return true;
    }
    // x = x op e, x read once (lowering's): op's call, a #symmetric one's
    // operands swapped too, x still worked out first. Its result is stored
    // back in x, so it must be of x's type, not one that converts to it.
    Ast_Call *call = use_operator(c, op, assign->op, operands, 2, assign->pos, &said);
    if (!call) return said || broken;
    if (!call->type) return true;  // the operator's result type is unknown, said with its declaration
    if (call->type != to) {
        String to_name, result_name;
        check_type_names(c, to, call->type, &to_name, &result_name);
        diag_error(c->diag, assign->pos,
                   "%s needs an operator that returns a '" STR_FMT "', and '" STR_FMT "' returns a '" STR_FMT "'",
                   token_kind_name(assign->op), STR_ARG(to_name), STR_ARG(call->proc->name), STR_ARG(result_name));
        return true;
    }
    assign->derived = call;
    return true;
}

// "constant overflows 'int'": untyped arithmetic is exact, and its result
// must still be one of int's values (spec 6.4).
static Type *overflows(Checker *c, Ast *e) {
    diag_error(c->diag, e->pos, "constant overflows 'int'");
    e->is_constant = false;
    return nullptr;
}

// - on a number, ~ on an integer, ! on a bool. On an untyped integer
// constant, - is exact (so only int's most negative value overflows) and ~
// flips every bit, as on an int; on a typed one both wrap as at run time.
// - on a float constant flips its sign, which is exact (0.0 gives -0.0). !
// on a constant flips it. * takes an address: *x is a *T for an x of type
// T that has one (check_addressable), never a constant. ~ also flips the
// flags of a flags value (spec 3.18), wrapping as its integer type does;
// ~.A waits for its flags type as .A does (check_convert). In a #modify
// block (spec 7.12), a variable of type Type has no address to take: no
// *Type exists, so *T is "can't take the address of 'T': it's a 'Type'",
// at T. A unary - or ~ of a struct, a union or an enum calls the operator
// a program declares for it (spec 7.13, choose_operator), when one
// matches, but ~ of a flags value, which is built in: the use is then that
// call, u->call, never a constant.
static Type *check_unary(Checker *c, Ast_Unary *u) {
    if (u->op == TOKEN_STAR) {
        if (!check_addressable(c, u->operand, false)) return nullptr;
        // The only place of type Type is such a variable's name: no
        // pointer, field or element holds a type, nor does an instance's
        // parameter or local (check_generic.cpp's infer_bindings refuses a
        // Type value as a type parameter's).
        if (u->operand->type == &type_type) {
            RIG_ASSERT(u->operand->kind == AST_NAME);
            diag_error(c->diag, u->operand->pos, "can't take the address of '" STR_FMT "': it's a 'Type'",
                       STR_ARG(((Ast_Name *)u->operand)->name));
            return nullptr;
        }
        mark_address_taken(u->operand);
        return type_pointer_to(u->operand->type);
    }
    // A declared - or ~ (spec 7.13) takes an operand of a type of the
    // program's own, but ~ of a flags value, which is built in.
    Type *t = check_value(c, u->operand);
    bool declarable = u->op == TOKEN_MINUS || u->op == TOKEN_TILDE;
    if (t && declarable && !builtin_operator_takes(u->op, t, nullptr, false) &&
        choose_operator(c, u->op, &u->operand, 1, u->pos, &u->call, nullptr)) {
        return u->call ? u->call->type : nullptr;
    }
    t = builtin_operand(c, u->operand, t, u->op == TOKEN_TILDE);
    if (!t || t == &type_untyped_member) return t;
    if (u->op == TOKEN_BANG) {
        if (t != &type_bool) {
            diag_error(c->diag, u->pos, "'!' needs a bool, not '" STR_FMT "'", STR_ARG(type_name(c->arena, t)));
            return nullptr;
        }
        if (u->operand->is_constant) {
            u->is_constant = true;
            u->constant = u->operand->constant ^ 1;
        }
        return t;
    }
    bool flags = t->kind == TYPE_ENUM && t->is_flags;
    if (u->op == TOKEN_TILDE ? t->kind != TYPE_INTEGER && !flags : !type_is_number(t)) {
        diag_error(c->diag, u->pos, "%s needs %s, not '" STR_FMT "'", token_kind_name(u->op),
                   u->op == TOKEN_TILDE ? "an integer" : "a number", STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    Ast *x = u->operand;
    if (!x->is_constant) return t;
    if (t->kind == TYPE_FLOAT) {
        u->is_constant = true;
        u->constant = f64_bits(-f64_from_bits(x->constant));
        return t;
    }
    u->is_constant = true;
    // - applied directly to a literal above int's range, which on its own is
    // a u64, writes a negative number: the literal one past int's largest
    // value gives int's most negative value, the untyped constant
    // -9223372036854775808 (it can't be written any other way); any larger
    // one is below int's range, an overflow (as in Go), not the u64 wrapped,
    // which would quietly make it positive. A u64 constant by its name
    // (N :: 18446744073709551615; -N) wraps as a u64's - does, below.
    if (u->op == TOKEN_MINUS && x->kind == AST_INT && ((Ast_Int *)x)->value > (u64)INT64_MAX) {
        if (((Ast_Int *)x)->value != (u64)1 << 63) return overflows(c, u);
        u->constant = (u64)INT64_MIN;
        return &type_untyped_int;
    }
    if (type_is_untyped(t)) {
        s64 value = (s64)x->constant;
        if (u->op == TOKEN_TILDE) {
            u->constant = ~x->constant;
        } else if (value == INT64_MIN) {
            return overflows(c, u);
        } else {
            u->constant = (u64)-value;
        }
        return t;
    }
    // Unsigned arithmetic on the 64 bits wraps, then wrap_to wraps to t.
    u->constant = wrap_to(u->op == TOKEN_MINUS ? 0 - x->constant : ~x->constant, t);
    return t;
}

static bool is_shift(Token_Kind op) {
    return op == TOKEN_SHIFT_LEFT || op == TOKEN_SHIFT_RIGHT;
}

bool is_division(Token_Kind op) {
    return op == TOKEN_SLASH || op == TOKEN_PERCENT;
}

bool takes_floats(Token_Kind op) {
    return op == TOKEN_PLUS || op == TOKEN_MINUS || op == TOKEN_STAR || op == TOKEN_SLASH;
}

// The value of an untyped constant expression `left op right`, exact, in
// b->constant; or the overflow reported. Shifts are check_shift's.
static Type *fold_untyped(Checker *c, Ast_Binary *b) {
    s64 left = (s64)b->left->constant, right = (s64)b->right->constant, result = 0;
    bool overflow = false;
    switch (b->op) {
    // The compiler's builtins do the arithmetic and say whether the exact
    // result fits in an s64, which is int's range.
    case TOKEN_PLUS: overflow = __builtin_add_overflow(left, right, &result); break;
    case TOKEN_MINUS: overflow = __builtin_sub_overflow(left, right, &result); break;
    case TOKEN_STAR: overflow = __builtin_mul_overflow(left, right, &result); break;
    // C's / truncates toward zero and its % takes the dividend's sign, which
    // is Rig's rule. The divisor isn't 0 (check_binary said so). The one
    // quotient outside int's range is int's most negative value divided by
    // -1, one past int's largest; its remainder, 0, is in range, but C
    // leaves INT64_MIN % -1 undefined (x86 traps on it), so a divisor of -1
    // is never given to C's %.
    case TOKEN_SLASH:
        if (left == INT64_MIN && right == -1) {
            overflow = true;
        } else {
            result = left / right;
        }
        break;
    case TOKEN_PERCENT: result = right == -1 ? 0 : left % right; break;
    // Bitwise operators on two's complement values in range stay in range.
    case TOKEN_AMP: result = left & right; break;
    case TOKEN_PIPE: result = left | right; break;
    case TOKEN_CARET: result = left ^ right; break;
    default: RIG_ASSERT(!"not an arithmetic operator");
    }
    if (overflow) return overflows(c, b);
    b->constant = (u64)result;
    return &type_untyped_int;
}

// left / right (op TOKEN_SLASH) or left % right (TOKEN_PERCENT), for two
// constants of a type with this sign, kept as Ast.constant keeps them; the
// divisor isn't 0. Unsigned, the 64 bits are the numbers themselves.
// Signed, they're the numbers sign-extended, so s64 division gives each
// type's quotient and remainder, except by -1: there the quotient is the
// negation, wrapping (the most negative value's is itself), and the
// remainder 0, as Rig's run time gives them. C leaves INT64_MIN / -1 and
// INT64_MIN % -1 undefined, so -1 is never handed to its / and %.
static u64 divide(Token_Kind op, u64 left, u64 right, bool is_signed) {
    bool quotient = op == TOKEN_SLASH;
    if (!is_signed) return quotient ? left / right : left % right;
    if ((s64)right == -1) return quotient ? 0 - left : 0;
    s64 l = (s64)left, r = (s64)right;
    return (u64)(quotient ? l / r : l % r);
}

// The value of a typed constant expression `left op right` of type t:
// computed on the 64 bits with unsigned arithmetic, which wraps, then
// wrapped to t's width, which gives the bits t's own arithmetic gives
// (two's complement: + - * and the bitwise operators don't depend on the
// sign; / and % do, and divide sees to it).
static u64 fold_typed(Token_Kind op, u64 left, u64 right, Type *t) {
    u64 result = 0;
    switch (op) {
    case TOKEN_PLUS: result = left + right; break;
    case TOKEN_MINUS: result = left - right; break;
    case TOKEN_STAR: result = left * right; break;
    case TOKEN_SLASH:
    case TOKEN_PERCENT: result = divide(op, left, right, t->is_signed); break;
    case TOKEN_AMP: result = left & right; break;
    case TOKEN_PIPE: result = left | right; break;
    case TOKEN_CARET: result = left ^ right; break;
    default: RIG_ASSERT(!"not an arithmetic operator");
    }
    return wrap_to(result, t);
}

// The value of a float constant expression `left op right` (+ - * /) of
// float type t: IEEE 754's double arithmetic, rounded to t's precision. A
// float32's operation is done on the doubles, then rounded once: for these
// four the result is the one float32 arithmetic gives (a double's 53 bits
// are at least 2 * 24 + 2, enough that rounding twice gives the once-rounded
// result for these four operations). A
// division by zero is an infinity, or NaN for 0 / 0, as at run time.
static u64 fold_float(Token_Kind op, f64 left, f64 right, Type *t) {
    f64 result = 0;
    switch (op) {
    case TOKEN_PLUS: result = left + right; break;
    case TOKEN_MINUS: result = left - right; break;
    case TOKEN_STAR: result = left * right; break;
    case TOKEN_SLASH: result = left / right; break;
    default: RIG_ASSERT(!"not a float operator");
    }
    return f64_bits(round_to(result, t));
}

// << and >> (spec 6.4). The result has the left operand's type: no
// promotion, and the right operand, the amount, may be any integer type.
// An untyped left operand stays untyped when the amount is a constant too
// (the whole shift is then a constant), or one with no value
// (has_failed_run), and is an int otherwise. The amount is masked to the
// left operand's width (an untyped one's is 64), at run time and here
// alike: x << 33 on an s32 shifts by 1.
static Type *check_shift(Checker *c, Ast_Binary *b, Type *left) {
    Type *t = left;
    if (type_is_untyped(left) && !b->right->is_constant && !has_failed_run(b->right)) {
        check_convert(c, b->left, &type_int);
        t = &type_int;
    }
    check_default_type(c, b->right);
    if (!b->left->is_constant || !b->right->is_constant) return t;

    b->is_constant = true;
    s32 width = type_is_untyped(t) ? 64 : (s32)t->size * 8;
    s32 amount = (s32)(b->right->constant & (u64)(width - 1));
    u64 value = b->left->constant;
    if (type_is_untyped(t)) {
        if (b->op == TOKEN_SHIFT_RIGHT) {
            b->constant = (u64)((s64)value >> amount);  // exact: rounds down, as dividing by 2^amount
        } else {
            // Exact when shifting back gives the value again: no bit, the
            // sign included, went past the top.
            u64 shifted = value << amount;
            if (((s64)shifted >> amount) != (s64)value) return overflows(c, b);
            b->constant = shifted;
        }
        return t;
    }
    if (b->op == TOKEN_SHIFT_LEFT) {
        b->constant = wrap_to(value << amount, t);
    } else {
        // The value is extended by its sign already, so shifting the 64 bits
        // brings in t's sign bit (signed) or zeros (unsigned), as t's >>.
        b->constant = t->is_signed ? (u64)((s64)value >> amount) : value >> amount;
    }
    return t;
}

bool check_both_integers(Checker *c, Type *left, Type *right, Position at, const char *op_name) {
    Type *not_integer = left->kind != TYPE_INTEGER ? left : right->kind != TYPE_INTEGER ? right : nullptr;
    if (!not_integer) return true;
    diag_error(c->diag, at, "%s needs integers, not '" STR_FMT "'", op_name,
               STR_ARG(type_name(c->arena, not_integer)));
    return false;
}

bool check_both_numbers(Checker *c, Type *left, Type *right, Position at, const char *op_name) {
    Type *not_number = !type_is_number(left) ? left : !type_is_number(right) ? right : nullptr;
    if (!not_number) return true;
    diag_error(c->diag, at, "%s needs numbers, not '" STR_FMT "'", op_name, STR_ARG(type_name(c->arena, not_number)));
    return false;
}

Type *check_unify_numbers(Checker *c, Ast *left, Ast *right, Position at, const char *op_name) {
    Type *l = left->type, *r = right->type;
    // Two untyped constants stay untyped, a float if either is one: 1 + 0.5
    // is the untyped float 1.5.
    if (type_is_untyped(l) && type_is_untyped(r)) {
        return l == &type_untyped_float || r == &type_untyped_float ? &type_untyped_float : l;
    }
    // One untyped: it takes the other's type, if it can (an untyped float
    // can't become an integer).
    if (type_is_untyped(l)) {
        if (check_convert(c, left, r)) return r;
    } else if (type_is_untyped(r)) {
        if (check_convert(c, right, l)) return l;
    } else {
        // Both typed: the type the other converts to implicitly.
        if (type_converts(r, l)) return l;
        if (type_converts(l, r)) return r;
    }
    String l_name, r_name;
    check_type_names(c, l, r, &l_name, &r_name);
    diag_error(c->diag, at, "mismatched types '" STR_FMT "' and '" STR_FMT "' for %s; cast one of them",
               STR_ARG(l_name), STR_ARG(r_name), op_name);
    return nullptr;
}

// The pointer type two operands of a comparison meet at, when either is a
// pointer or null: null takes the other's type; two pointers, the one the
// other converts to implicitly (a *void meets any pointer, and is what they
// meet at; a *Player meets a *Entity it holds through a using field at the
// *Entity, spec 3.21). Null after reporting: two nulls have no type to take
// ("null needs a pointer type, ..."), a pointer meeting a value that isn't
// one is "mismatched types '*int' and 'int' for '<'" (no cast suggested:
// only 64-bit integers cast to pointers), a pointer to a struct holding the
// other's two ways is said at it (check_base_conversion), and two pointers
// that don't convert "mismatched types '*int' and '*u8' for '=='; cast one
// of them". Null too, with nothing reported, for two that might convert if a
// using field's type were known (might_hold_base).
static Type *check_unify_pointers(Checker *c, Ast_Binary *b, Type *left, Type *right, const char *op) {
    if (left == &type_null && right == &type_null) {
        report_null_without_a_type(c, b->left);
        return nullptr;
    }
    bool left_fits = type_is_pointer(left) || left == &type_null;
    bool right_fits = type_is_pointer(right) || right == &type_null;
    const char *hint = "";
    if (left_fits && right_fits) {
        if (left == &type_null) {
            check_convert(c, b->left, right);
            return right;
        }
        if (right == &type_null) {
            check_convert(c, b->right, left);
            return left;
        }
        if (!check_base_conversion(c, right, left, b->right)) return nullptr;
        if (!check_base_conversion(c, left, right, b->left)) return nullptr;
        if (type_converts(right, left)) return left;
        if (type_converts(left, right)) return right;
        if (might_hold_base(left, right) || might_hold_base(right, left)) return nullptr;
        hint = "; cast one of them";
    }
    String left_name, right_name;
    check_type_names(c, left, right, &left_name, &right_name);
    diag_error(c->diag, b->pos, "mismatched types '" STR_FMT "' and '" STR_FMT "' for %s%s", STR_ARG(left_name),
               STR_ARG(right_name), op, hint);
    return nullptr;
}

bool check_pointer_move(Checker *c, Type *pointer, Ast *offset, Position at, const char *op_name) {
    if (pointer->pointee == &type_void) {
        diag_error(c->diag, at, "can't do arithmetic on a '*void'; cast it to a pointer to something first");
        return false;
    }
    if (offset->type->kind != TYPE_INTEGER) {
        diag_error(c->diag, at, "%s moves a pointer by an integer, not '" STR_FMT "'", op_name,
                   STR_ARG(type_name(c->arena, offset->type)));
        return false;
    }
    check_default_type(c, offset);
    return true;
}

// + and - with a pointer on either side (spec 6.5), as C has them:
// - p + n, n + p, p - n: p moved by n of what it points at, so p + 1 is the
//   next T after the one p points at (lowering scales n by T's size). The
//   result has p's type; n is any integer, read by its own sign.
// - p - q, two pointers of the same type *T: an int, how many T's apart they
//   are, rounded toward zero. Lowering divides the bytes between them by
//   T's size, so a T of size 0 (an empty struct) has no answer: "can't
//   subtract pointers to 'T': it has no size".
// Two pointers can't be added (what would the sum point at?), and an
// integer minus a pointer means nothing. A *void points at nothing with a
// size to move by. Nothing is checked at run time: an address wraps, as an
// integer does. b->operand_type is the pointer type (p's, or both's).
static Type *check_pointer_arithmetic(Checker *c, Ast_Binary *b, Type *left, Type *right) {
    bool left_pointer = type_is_pointer(left), right_pointer = type_is_pointer(right);
    if (b->op == TOKEN_PLUS && left_pointer && right_pointer) {
        diag_error(c->diag, b->pos, "can't add two pointers");
        return nullptr;
    }
    // n - p, n an integer. Anything else on the left (1.5 - p, null - p) is
    // reported below as p moved by what isn't an integer, as 1.5 + p is.
    if (b->op == TOKEN_MINUS && right_pointer && left->kind == TYPE_INTEGER) {
        diag_error(c->diag, b->pos, "can't subtract a pointer from an integer");
        return nullptr;
    }
    if (left_pointer && right_pointer) {
        // p - q
        if (left->pointee == &type_void || right->pointee == &type_void) {
            diag_error(c->diag, b->pos, "can't do arithmetic on a '*void'; cast it to a pointer to something first");
            return nullptr;
        }
        if (left != right) {
            String left_name, right_name;
            check_type_names(c, left, right, &left_name, &right_name);
            diag_error(c->diag, b->pos, "mismatched types '" STR_FMT "' and '" STR_FMT "' for '-'; cast one of them",
                       STR_ARG(left_name), STR_ARG(right_name));
            return nullptr;
        }
        // The size is the struct's layout's, which may not have had its
        // turn yet (check_layout); one found wrong has been said.
        if (left->pointee->kind == TYPE_STRUCT && !check_layout(c, left->pointee)) return nullptr;
        if (type_is_empty(left->pointee)) {
            diag_error(c->diag, b->pos, "can't subtract pointers to '" STR_FMT "': it has no size",
                       STR_ARG(type_name(c->arena, left->pointee)));
            return nullptr;
        }
        b->operand_type = left;
        return &type_int;
    }
    Type *pointer = left_pointer ? left : right;
    Ast *offset = left_pointer ? b->right : b->left;
    if (!check_pointer_move(c, pointer, offset, b->pos, token_kind_name(b->op))) return nullptr;
    b->operand_type = pointer;
    return pointer;
}

// && and ||: both operands bools, and so is the result. Two constants fold;
// a constant with a value known only at run time doesn't (true || f()
// isn't a constant, as in Go, though f() is never called: lowering's
// short-circuit sees to that).
static Type *check_logical(Checker *c, Ast_Binary *b, Type *left, Type *right) {
    Type *not_bool = left != &type_bool ? left : right != &type_bool ? right : nullptr;
    if (not_bool) {
        diag_error(c->diag, b->pos, "%s needs bools, not '" STR_FMT "'", token_kind_name(b->op),
                   STR_ARG(type_name(c->arena, not_bool)));
        return nullptr;
    }
    b->operand_type = &type_bool;
    if (b->left->is_constant && b->right->is_constant) {
        b->is_constant = true;
        u64 l = b->left->constant, r = b->right->constant;
        b->constant = b->op == TOKEN_AMP_AMP ? l & r : l | r;
    }
    return &type_bool;
}

// Whether `left op right` holds, for two constants compared as numbers of a
// type of this sign (Ast.constant keeps each one's value extended to 64
// bits by its own sign, so that's its number either way); bools are 0 and
// 1, and only equal or not.
static bool compare(Token_Kind op, u64 left, u64 right, bool is_signed) {
    bool less = is_signed ? (s64)left < (s64)right : left < right;
    switch (op) {
    case TOKEN_EQUAL_EQUAL: return left == right;
    case TOKEN_BANG_EQUAL: return left != right;
    case TOKEN_LESS: return less;
    case TOKEN_LESS_EQUAL: return less || left == right;
    case TOKEN_GREATER: return !less && left != right;
    case TOKEN_GREATER_EQUAL: return !less;
    default: RIG_ASSERT(!"not a comparison"); return false;
    }
}

// Whether `left op right` holds, for two float values. C's comparisons are
// IEEE 754's: NaN is unordered, neither less, greater nor equal to anything,
// itself included, so every comparison with it is false but !=, which is
// true. -0.0 == 0.0.
static bool compare_floats(Token_Kind op, f64 left, f64 right) {
    switch (op) {
    case TOKEN_EQUAL_EQUAL: return left == right;
    case TOKEN_BANG_EQUAL: return left != right;
    case TOKEN_LESS: return left < right;
    case TOKEN_LESS_EQUAL: return left <= right;
    case TOKEN_GREATER: return left > right;
    case TOKEN_GREATER_EQUAL: return left >= right;
    default: RIG_ASSERT(!"not a comparison"); return false;
    }
}

// Whether == and != take a value of type t: a number, a bool, a pointer
// (null too), a procedure value, a string or an enum. Not a struct: two of
// them could differ only in their padding, bytes no field owns, so
// comparing their bytes wouldn't say whether their fields are equal, and
// comparing field by field is a procedure's job (spec 6.5).
static bool takes_equality(Type *t) {
    return type_is_number(t) || t == &type_bool || type_is_pointer(t) || t == &type_null || t == &type_string ||
           t->kind == TYPE_PROC || t->kind == TYPE_ENUM;
}

// The procedure type two operands of == or != meet at, when either is a
// procedure value: null takes the other's type, and two procedure values
// must be of one type (a procedure is the same procedure only as one type).
// Null after reporting "mismatched types '(int) -> int' and '*void' for
// '=='": no cast is suggested, since only *void casts to a procedure type.
static Type *check_unify_procs(Checker *c, Ast_Binary *b, Type *left, Type *right, const char *op) {
    if (left == &type_null) {
        check_convert(c, b->left, right);
        return right;
    }
    if (right == &type_null) {
        check_convert(c, b->right, left);
        return left;
    }
    if (left == right) return left;
    String left_name, right_name;
    check_type_names(c, left, right, &left_name, &right_name);
    diag_error(c->diag, b->pos, "mismatched types '" STR_FMT "' and '" STR_FMT "' for %s", STR_ARG(left_name),
               STR_ARG(right_name), op);
    return nullptr;
}

// The enum type two operands of a comparison or of | & ^ (`op`) meet at,
// when either is an enum (spec 3.18): their one enum type, or a flags type
// the untyped 0 on the other side converts to (check_convert). Null after
// "mismatched types 'Mode' and 'int' for '=='; cast one of them": nothing
// else converts to or from an enum, and a cast says which is meant. Two
// enum types get no such hint ("mismatched types 'Mode' and 'Look' for
// '=='"): no cast makes one enum another (check_cast).
static Type *check_unify_enums(Checker *c, Ast_Binary *b, Type *left, Type *right, const char *op) {
    if (left == right) return left;
    if (left->kind == TYPE_ENUM && type_is_untyped(right) && check_convert(c, b->right, left)) return left;
    if (right->kind == TYPE_ENUM && type_is_untyped(left) && check_convert(c, b->left, right)) return right;
    bool two_enums = left->kind == TYPE_ENUM && right->kind == TYPE_ENUM;
    String left_name, right_name;
    check_type_names(c, left, right, &left_name, &right_name);
    diag_error(c->diag, b->pos, "mismatched types '" STR_FMT "' and '" STR_FMT "' for %s%s", STR_ARG(left_name),
               STR_ARG(right_name), op, two_enums ? "" : "; cast one of them");
    return nullptr;
}

// == != < <= > >=: the result is a bool. Two numbers meet at a type as an
// arithmetic operator's operands do (check_unify_numbers), and are compared
// as numbers of that type: integers signed or unsigned by its sign, floats
// as IEEE 754 compares them. == and != also compare two bools; a bool has no
// order, and isn't equal or unequal to a number, which is never one (spec
// 6.1). Two pointers meet at a pointer type (check_unify_pointers) and
// compare as addresses, unsigned numbers (a pointer type isn't signed).
// == and != compare two strings by their bytes (lowering): equal when their
// counts are and so is each byte. A string meets no other type, not even a
// *u8, whose bytes' count isn't known ("mismatched types 'string' and '*u8'
// for '=='"), and has no order ("'<' needs numbers, not 'string'"). Two
// procedure values of one type, or one and null, compare as addresses
// (check_unify_procs), with == and != only: they have no order ("'<' needs
// numbers, not '(int) -> int'"). Two values of one enum type compare as
// numbers of its integer type, with all six (check_unify_enums; spec 3.18),
// a flags value with 0 too. Anything else isn't compared: "'==' needs
// numbers, bools, pointers, procedure values, strings or enums, not
// 'Vec2'", "'<' needs numbers, not 'Vec2'".
//
// A tagged union (spec 3.20) is compared by == and != only with a member's
// name, a tag test (check_binary): with anything else, another tagged union
// too, "'==' compares a tagged union only with a member's name, as in s ==
// .empty". Its order operators are any struct's ("'<' needs numbers, not
// 'Shape'").
static Type *check_comparison(Checker *c, Ast_Binary *b, Type *left, Type *right) {
    const char *op = token_kind_name(b->op);
    bool equality = b->op == TOKEN_EQUAL_EQUAL || b->op == TOKEN_BANG_EQUAL;
    bool tagged = (left->kind == TYPE_STRUCT && left->is_tagged) || (right->kind == TYPE_STRUCT && right->is_tagged);
    if (equality && tagged) {
        diag_error(c->diag, b->pos, "%s compares a tagged union only with a member's name, as in s == .empty", op);
        return nullptr;
    }
    Type *t;
    Type *not_equatable = !takes_equality(left) ? left : !takes_equality(right) ? right : nullptr;
    if (equality && not_equatable) {
        diag_error(c->diag, b->pos,
                   "%s needs numbers, bools, pointers, procedure values, strings or enums, not '" STR_FMT "'", op,
                   STR_ARG(type_name(c->arena, not_equatable)));
        return nullptr;
    }
    // Bools and strings are equal only to their own type. No cast makes an
    // integer a bool, nor a pointer a string, so the message suggests none.
    bool bools = left == &type_bool || right == &type_bool;
    bool strings = left == &type_string || right == &type_string;
    Type *proc = left->kind == TYPE_PROC ? left : right->kind == TYPE_PROC ? right : nullptr;
    if (proc && !equality) {
        diag_error(c->diag, b->pos, "%s needs numbers, not '" STR_FMT "'", op, STR_ARG(type_name(c->arena, proc)));
        return nullptr;
    }
    if (proc) {
        t = check_unify_procs(c, b, left, right, op);
        if (!t) return nullptr;
    } else if (equality && (bools || strings)) {
        if (left != right) {
            String left_name, right_name;
            check_type_names(c, left, right, &left_name, &right_name);
            diag_error(c->diag, b->pos, "mismatched types '" STR_FMT "' and '" STR_FMT "' for %s", STR_ARG(left_name),
                       STR_ARG(right_name), op);
            return nullptr;
        }
        t = left;
    } else if (type_is_pointer(left) || type_is_pointer(right) || left == &type_null || right == &type_null) {
        t = check_unify_pointers(c, b, left, right, op);
        if (!t) return nullptr;
    } else if (left->kind == TYPE_ENUM || right->kind == TYPE_ENUM) {
        t = check_unify_enums(c, b, left, right, op);
        if (!t) return nullptr;
    } else {
        if (!check_both_numbers(c, left, right, b->pos, op)) return nullptr;
        t = check_unify_numbers(c, b->left, b->right, b->pos, op);
        if (!t) return nullptr;
    }
    b->operand_type = t;
    // Constants fold (never strings: a literal isn't a constant).
    if (b->left->is_constant && b->right->is_constant) {
        b->is_constant = true;
        if (t->kind == TYPE_FLOAT) {
            b->constant = compare_floats(b->op, as_double(b->left), as_double(b->right));
        } else {
            b->constant = compare(b->op, b->left->constant, b->right->constant, t->is_signed);
        }
    }
    return &type_bool;
}

// Whether e may be a member's name in a tag test (spec 3.20), as written:
// .NAME, or T.NAME where T is a name, not in parentheses, that declares a
// tagged union (a local of the name hiding it, as for an enum's member).
// Only looked up, not checked.
static bool names_a_member(Checker *c, Ast *e) {
    if (e->kind == AST_DOT_NAME) return true;
    if (e->kind != AST_MEMBER) return false;
    Ast *operand = ((Ast_Member *)e)->operand;
    name_module_member(c, operand);  // J.Shape in J.Shape.circle
    if (operand->kind != AST_NAME || ast_in_parentheses(operand)) return false;
    Ast *decl = through_alias(lookup_name(c, (Ast_Name *)operand, nullptr));
    return decl && decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_tagged;
}

void check_unmatched_case(Checker *c, Ast *value) {
    if (value->kind != AST_MEMBER || !names_a_member(c, value)) {
        check_value(c, value);
        return;
    }
    Ast *operand = ((Ast_Member *)value)->operand;
    Ast_Struct *s = (Ast_Struct *)through_alias(lookup_name(c, (Ast_Name *)operand, nullptr));
    if (s->declared) tagged_member_named(c, s->declared, value);
}

// Whether e, a T.NAME that names_a_member, names a member of tagged union
// T that holds nothing, so it may be a value (Shape.empty). Nothing said:
// a name T has no member of, or a T with no layout (said), is no such
// member.
static bool names_a_void_member(Checker *c, Ast_Member *e) {
    Ast_Struct *s = (Ast_Struct *)through_alias(lookup_name(c, (Ast_Name *)e->operand, nullptr));
    Type *t = s->declared;
    if (!t || !check_layout(c, t)) return false;
    for (s64 i = 0; i < t->fields.count; i++) {
        if (!string_eq(t->fields[i].name, e->name)) continue;
        check_late_field(c, t, (s32)i);
        return t->fields[i].type == &type_void;
    }
    return false;
}

// Whether source text `written` is all in one pair of parentheses: its
// first '(' closed by its last byte (a string literal's bytes skipped).
static bool in_one_pair_of_parentheses(String written) {
    if (written.count < 2 || written.data[0] != '(') return false;
    s64 depth = 0;
    for (s64 i = 0; i < written.count; i++) {
        u8 b = written.data[i];
        if (b == '"') {
            for (i++; i < written.count && written.data[i] != '"'; i++) {
                if (written.data[i] == '\\') i++;
            }
            continue;
        }
        if (b == '(') depth++;
        if (b == ')' && --depth == 0) return i == written.count - 1;
    }
    return false;
}

String pointer_text(Checker *c, Ast *e, Position end) {
    String written = source_text(c, e->start, end, 0);
    bool postfix = e->kind == AST_NAME || e->kind == AST_MEMBER || e->kind == AST_INDEX || e->kind == AST_CALL ||
                   e->kind == AST_DEREF;
    if (postfix || in_one_pair_of_parentheses(written)) return written;
    return string_printf(c->arena, "(" STR_FMT ")", STR_ARG(written));
}

bool report_member_on_pointer(Checker *c, Ast *e, Type *to, Ast_Binary *test, Ast_Switch *s) {
    if (!type_is_pointer(to) || to->pointee->kind != TYPE_STRUCT || !to->pointee->is_tagged) return false;
    if (!names_a_member(c, e)) return false;
    // Shape.NAME names a member only of Shape: Other.circle is no hint's.
    // An instance's T bound to Shape is Shape there (through_alias).
    Ast_Member *named = e->kind == AST_MEMBER ? (Ast_Member *)e : nullptr;
    if (named) {
        Ast_Struct *s = (Ast_Struct *)through_alias(lookup_name(c, (Ast_Name *)named->operand, nullptr));
        if (s->declared != to->pointee) return false;
    }
    // The member as written, J.Shape.circle for a module's union.
    String name = named ? string_printf(c->arena, STR_FMT "." STR_FMT,
                                        STR_ARG(written_name(c, (Ast_Name *)named->operand)), STR_ARG(named->name))
                        : string_printf(c->arena, "." STR_FMT, STR_ARG(((Ast_Dot_Name *)e)->name));
    String fix;
    if (test) {
        Ast *pointer = test->left == e ? test->right : test->left;
        String written = pointer_text(c, pointer, pointer == test->left ? test->pos : test->end);
        String op = str(token_kind_name(test->op));
        op = string_slice(op, 1, op.count - 2);  // without its quotes
        fix = pointer == test->left ? string_printf(c->arena, STR_FMT ".* " STR_FMT " " STR_FMT, STR_ARG(written),
                                                    STR_ARG(op), STR_ARG(name))
                                    : string_printf(c->arena, STR_FMT " " STR_FMT " " STR_FMT ".*", STR_ARG(name),
                                                    STR_ARG(op), STR_ARG(written));
    } else {
        fix = string_printf(c->arena, "if " STR_FMT ".* == {", STR_ARG(pointer_text(c, s->value, s->equals)));
    }
    String pointer_type = type_name(c->arena, to);
    if (named) {
        diag_error(c->diag, named->pos,
                   "'" STR_FMT "' names a member of '" STR_FMT "', not '" STR_FMT "'; write " STR_FMT,
                   STR_ARG(name), STR_ARG(type_name(c->arena, to->pointee)), STR_ARG(pointer_type), STR_ARG(fix));
    } else {
        diag_error(c->diag, e->pos, "'" STR_FMT "' needs an enum type, not '" STR_FMT "'; write " STR_FMT,
                   STR_ARG(name), STR_ARG(pointer_type), STR_ARG(fix));
    }
    e->type = nullptr;
    return true;
}

// A tag test, s == .empty or s != .circle (spec 3.20): b's operand `value`
// a tagged union of type t, its other operand naming t's member `member`
// (tagged_member_named). A bool, b->operand_type t and b->tag_member the
// member. When the union is constant data (constant_data), its literal's
// tag is known, zero for one left out, and the test folds: `#if E ==
// .empty` decides.
static Type *check_tag_test(Ast_Binary *b, Type *t, Ast *value, s32 member) {
    b->operand_type = t;
    b->tag_member = member;
    Ast *whole;
    if (constant_data(value, &whole) && (!whole || (whole->kind == AST_LITERAL && whole->type == t))) {
        s32 tag = whole ? ((Ast_Literal *)whole)->tag : 0;
        b->is_constant = true;
        b->constant = (tag == member) == (b->op == TOKEN_EQUAL_EQUAL);
    }
    return &type_bool;
}

// Types where a value goes (spec 5.20). A type written as a value, []int or
// #type (int) -> int, is an Ast_Type_Value. A name and *X are a name and an
// address as written, and a generic struct's instance, Map(string, int), is
// a call of it (spec 3.23): whether each names a type is the name's
// lookup's to say. A name is a type when it's a struct's, an enum's, an
// instance's type parameter's (spec 7.11) or a type alias's (spec 3.22),
// and a call when its callee's is a generic struct's
// (generic_struct_called); a built-in type's name is the type while the
// lookup finds nothing of that name, so a local `int := 5;` hides the type
// int, as it hides any top-level name (spec 4.7). A type in parentheses is
// no type, as nowhere else is one: (int) is a value. Only the places that
// take a type check one as such (check_type_value), for now == and !=
// between two types (check_binary), a $T: Type parameter's argument
// (check_generic_call), a generic struct's type argument
// (check_generic.cpp's bind_struct_argument), and a constant's value,
// which makes it an alias (checker.cpp's check_const_value). A type value
// is never a value at run time: it has type Type, never a constant
// (Ast.is_constant stays false, so nothing folds or lowers it), the type
// it denotes kept in Ast.constant's bits for type_value.

bool written_as_name(Ast *e) {
    if (e->kind == AST_NAME) return !ast_in_parentheses(e);
    if (e->kind != AST_MEMBER) return false;
    // A member is at its name, and starts where its operand does unless it
    // is in parentheses itself.
    Ast *operand = ((Ast_Member *)e)->operand;
    return operand->kind == AST_NAME && !((Ast_Name *)operand)->module && !ast_in_parentheses(operand) &&
           e->start.line == operand->start.line && e->start.col == operand->start.col;
}

bool written_as_type(Ast *e) {
    // A type is never in parentheses, as a literal's isn't ((Vec2).{1}):
    // (int) is a value, refused as one.
    if (e->kind == AST_NAME || e->kind == AST_MEMBER) return written_as_name(e);
    if (ast_in_parentheses(e)) return false;
    if (e->kind == AST_TYPE_VALUE) return true;
    // A call of a name may be a generic struct's instance (spec 3.23).
    if (e->kind == AST_CALL) return written_as_name(((Ast_Call *)e)->callee);
    return e->kind == AST_UNARY && ((Ast_Unary *)e)->op == TOKEN_STAR && written_as_type(((Ast_Unary *)e)->operand);
}

bool expr_names_type(Checker *c, Ast *e) {
    if (!written_as_type(e)) return false;
    // *X names a type when X does.
    while (e->kind == AST_UNARY) e = ((Ast_Unary *)e)->operand;
    if (e->kind == AST_TYPE_VALUE) return true;
    if (e->kind == AST_CALL) return generic_struct_called(c, e) != nullptr;
    // A name, or J.x made the module's name it is (check_named_decl): a
    // member that names no module's is a field, no type.
    Ast *decl = check_named_decl(c, e);
    if (!decl) return e->kind == AST_NAME && !((Ast_Name *)e)->module && type_from_name(((Ast_Name *)e)->name);
    return decl->kind == AST_STRUCT || decl->kind == AST_ENUM || decl->kind == AST_ALIAS;
}

// The type e, which expr_names_type holds for, would be written as where a
// type goes: an Ast_Type_Value's own, or one made here for a name, *X or a
// generic struct's call, at the same places, so resolving it says what a
// written type would. A call is an instance, AST_TYPE_INSTANCE, at its
// name, its arguments the call's expressions as they are, which the
// instance's check reads as types or constants (check_generic.cpp's
// bind_struct_argument), as a literal's instance's are. It has no `end`:
// a message writes out as written only types the parser read
// (check_generic.cpp's written_type_text: a parameter's, an instance's
// argument written as a type), never one made here, whose messages name
// its Type.
static Ast_Type *written_type_of(Checker *c, Ast *e) {
    if (e->kind == AST_TYPE_VALUE) return ((Ast_Type_Value *)e)->type_expr;
    if (e->kind == AST_UNARY) {
        Ast_Type *pointer = ast_new<Ast_Type>(c->arena, AST_TYPE_POINTER, e->pos);
        pointer->pointee = written_type_of(c, ((Ast_Unary *)e)->operand);
        return pointer;
    }
    // A module's name, J.Value or J.Box(int), is qualified, as written: it
    // was made the module's name (expr_names_type), or is made so here.
    bool call = e->kind == AST_CALL;
    name_module_member(c, call ? ((Ast_Call *)e)->callee : e);
    Ast_Name *name = (Ast_Name *)(call ? ((Ast_Call *)e)->callee : e);
    Ast_Type *named = ast_new<Ast_Type>(c->arena, call ? AST_TYPE_INSTANCE : AST_TYPE_NAME, name->pos);
    named->name = name->name;
    if (name->module) {
        named->qualifier = name->module->alias;
        named->qualifier_pos = name->module_pos;
    }
    if (call) named->args = ((Ast_Call *)e)->args;
    return named;
}

// In editor mode (Ast_File.editor), the declaration each name in type value
// e found, once `written`, the type written_type_of made of e, is resolved:
// kept on the name as the declaration it means (Ast_Name.decl), so an
// editor reaches Vec2's declaration from V :: Vec2; or make(Vec2) as from
// any written type (names.h). It's kept there because the names index
// reads Ast_Name.decl for every name, so the type value's name links as
// every other name does, and the throwaway Ast_Type isn't in the tree. A
// name that has a declaration already keeps it; a type value's own written
// type (Ast_Type_Value) keeps its own, as any written type does. Outside
// editor mode nothing is kept, so what rig build does is the same.
static void keep_type_value_decl(Checker *c, Ast *e, Ast_Type *written) {
    if (!c->file->editor) return;
    while (e->kind == AST_UNARY && written->kind == AST_TYPE_POINTER) {
        e = ((Ast_Unary *)e)->operand;
        written = written->pointee;
    }
    Ast *name = e->kind == AST_CALL ? ((Ast_Call *)e)->callee : e;
    if (name->kind == AST_NAME && !((Ast_Name *)name)->decl) ((Ast_Name *)name)->decl = written->decl;
}

Type *check_type_value(Checker *c, Ast *e) {
    Ast_Type *written = written_type_of(c, e);
    Type *t = resolve_type_value(c, written);
    keep_type_value_decl(c, e, written);
    e->type = t ? &type_type : nullptr;
    e->constant = (u64)(uintptr_t)t;
    return t;
}

Type *type_value(Ast *e) {
    RIG_ASSERT(e->type == &type_type);
    return (Type *)(uintptr_t)e->constant;
}

// A type written where a value goes, reached as a value, which it isn't:
// "'[]int' is a type, not a value", at its start, the type named as
// messages name types, as a struct's name used as a value is said
// (report_type_as_value). A mistake in the type itself is said instead.
// It has no type: only check_type_value gives one.
static Type *refuse_type_value(Checker *c, Ast_Type_Value *value) {
    Type *t = resolve_type_value(c, value->type_expr);
    if (t) {
        ast_error(c->diag, value, "'" STR_FMT "' is a type, not a value", STR_ARG(type_name(c->arena, t)));
    }
    return nullptr;
}

// Whether e, an operand of a type comparison in a #run's operand in a
// #modify block (spec 7.12), names one of the block's variables of type
// Type, which don't exist while the #run runs (check_type_comparison):
// said when it does.
static bool refuse_run_type_local(Checker *c, Ast *e) {
    if (c->modify || e->kind != AST_NAME || e->type != &type_type) return false;
    Ast_Name *name = (Ast_Name *)e;
    if (!name->decl || name->decl->kind != AST_VAR) return false;
    diag_error(c->diag, name->pos, "#run can't use '" STR_FMT "': it's a local, which doesn't exist while compiling",
               STR_ARG(name->name));
    return true;
}

// == or != with an operand that names a type (spec 5.20): the other must
// name one too, and the two are compared while compiling, equal when
// they're the same type (every type exists once, so when their Type *s
// are: float and float32 are one, int and s64 two). The result is a
// constant bool, so `#if T == int` decides and lowering sees only the
// constant. A type against a value is "'==' compares a type only with a
// type, as in T == int", at the operator, unless either operand had a
// mistake of its own, said instead: a type's as a written type's are, a
// value's as ever (one whose check still gives a type, a call with too
// many arguments, is compared too, both said). left_names and right_names
// say which operands name a type (expr_names_type), as check_binary found.
//
// In a #modify block (spec 7.12) a value of type Type, a variable's, is a
// type too, known only when the block runs: a comparison with one is a
// bool worked out then, no constant, its operand_type Type. Only two
// written types still compare while compiling. In a #run's operand in the
// block (check_run.cpp's check_run sets Checker.modify aside), which runs
// before the block does, such a variable is one of the block's locals, and
// doesn't exist yet: `#run (T == int)` is "#run can't use 'T': it's a
// local, which doesn't exist while compiling", at the name, as the #run
// says a local in it (check_run.cpp's uses_no_locals), not a value
// compared with a type (refuse_run_type_local).
static Type *check_type_comparison(Checker *c, Ast_Binary *b, bool left_names, bool right_names) {
    Type *left = left_names ? check_type_value(c, b->left) : check_value(c, b->left);
    Type *right = right_names ? check_type_value(c, b->right) : check_value(c, b->right);
    if (!left || !right) return nullptr;
    bool left_local = !left_names && refuse_run_type_local(c, b->left);
    bool right_local = !right_names && refuse_run_type_local(c, b->right);
    if (left_local || right_local) return nullptr;
    bool left_type = left_names || (c->modify && b->left->type == &type_type);
    bool right_type = right_names || (c->modify && b->right->type == &type_type);
    if (!left_type || !right_type) {
        diag_error(c->diag, b->pos, "%s compares a type only with a type, as in T == int", token_kind_name(b->op));
        return nullptr;
    }
    b->operand_type = &type_type;
    if (left_names && right_names) {
        b->is_constant = true;
        b->constant = (left == right) == (b->op == TOKEN_EQUAL_EQUAL);
    }
    return &type_bool;
}

// Whether e names a variable of type Type, which only a #modify block (spec
// 7.12) has: one of the block's variables, or a local holding a type. Looks
// only, as expr_names_type does. In a #run's operand in the block, it names
// one that doesn't exist yet (check_type_comparison says so); there, and
// anywhere else outside the block's own code, only the scopes are looked
// in, where such a variable would be, so a global isn't worked out here.
static bool names_type_variable(Checker *c, Ast *e) {
    if (e->kind != AST_NAME || ((Ast_Name *)e)->module) return false;  // a module's is a global
    String name = ((Ast_Name *)e)->name;
    Ast *decl = nullptr;
    if (c->modify) {
        decl = check_lookup(c, name, e->pos, nullptr);
    } else {
        for (s64 i = c->scopes.count - 1; i >= 0 && !decl; i--) {
            Ast **found = table_get(&c->scopes[i], name);
            if (found) decl = *found;
        }
    }
    return decl && decl->kind == AST_VAR && decl->type == &type_type;
}

// + - * / % & | ^ << >> (spec 6.4), and the comparisons and && || (above).
// + - * / take two numbers, the others two integers; they meet at a type
// (check_unify_numbers) that is also the result's. Untyped with untyped
// gives untyped (a float if either is); untyped with typed, the typed one's
// type, the untyped one taking it (it must fit, and an untyped float can't
// become an integer); typed with typed, the same type, or the type the
// other operand widens to (int with s64: the left one's; float32 with
// float64, float64). Anything else needs a cast, which says which type is
// meant. No integer promotion: u8 + u8 is a u8, wrapping at 8 bits. An
// integer divisor that is the constant 0 is an error here, at the operator;
// any other divisor not known while compiling is checked at run time
// (lowering's job). A float divided by zero is IEEE 754's: an infinity, or
// NaN for 0 / 0, with no check.
//
// Enums (spec 3.18): | & ^ take two values of one flags type, or one and the
// untyped 0, and give that type (check_unify_enums), folded as its integer
// type wraps; no other built-in one of these operators takes an enum, and
// says so as it says it of any type ("'+' needs numbers, not 'Mode'", "'|'
// needs integers, not 'Mode'" for an enum that isn't flags), but where a
// program declares one (below). A member without its enum may be an operand
// of == and != and of | & ^: it takes the other operand's type (check_convert
// says when it can't); with one on each side, .A | .B waits for its type as
// .A does, as 1 | 2 stays untyped, and .A == .B has none to take, which is
// said at the left one, nor has .A == 0 or .A == null, an untyped constant
// having no type to give. .A | 0 waits too, the untyped 0 being the empty set
// of the flags type it meets, and so do .A | 1 and .A | 1.5, which that type
// then refuses as it refuses f | 1 (convert_member). Anywhere else, it meets
// no type.
//
// A tag test (spec 3.20), == or != between a tagged union and a member's
// name, .NAME or Shape.NAME, either order, any member, void or not, is a
// bool: whether the union holds that member (check_tag_test), whatever
// operators a program declares (spec 7.13), so a .NAME it has no member of is
// "'Shape' has no member 'other'", never a declared operator's operand. The
// union may itself be written Shape.empty, beside a .NAME or a Shape.NAME. A
// member's name beside a pointer to one is "'.circle' needs an enum type, not
// '*Shape'; write p.* == .circle" (report_member_on_pointer).
//
// == and != with an operand that names a type compare types (spec 5.20,
// check_type_comparison), before anything else is looked at; so do they
// with a #modify block's variable of type Type (spec 7.12). The other
// operators take no type: a type operand is said to be one, as a value
// anywhere is ("'int' is a type, not a value").
//
// Any other use whose typed operand is a struct, a union or an enum, but
// those the built-in operator takes (builtin_operator_takes), calls the
// operator a program declares for its operands' types (spec 7.13,
// choose_operator), when one matches: the use is then that call, b->call,
// never a constant, and != may be !(a == b), b->negated.
static Type *check_binary(Checker *c, Ast_Binary *b) {
    bool equality = b->op == TOKEN_EQUAL_EQUAL || b->op == TOKEN_BANG_EQUAL;
    bool bitwise = b->op == TOKEN_PIPE || b->op == TOKEN_AMP || b->op == TOKEN_CARET;
    // Types compared (spec 5.20): T == int, []int != [..]int; in a #modify
    // block, a variable of type Type too (spec 7.12): T == x.
    if (equality) {
        bool left_type = expr_names_type(c, b->left);
        bool right_type = expr_names_type(c, b->right);
        if (left_type || right_type || names_type_variable(c, b->left) || names_type_variable(c, b->right)) {
            return check_type_comparison(c, b, left_type, right_type);
        }
    }
    Type *left = nullptr, *right = nullptr;
    bool left_checked = false, right_checked = false;
    // With a member's name on one side only, the other is checked first:
    // only once it's known to be a tagged union is the name looked up in
    // it, never checked as a value (Shape.circle as a value is refused).
    bool left_names = equality && names_a_member(c, b->left);
    bool right_names = equality && names_a_member(c, b->right);
    // Beside a .NAME, Shape.NAME is a value (Shape.empty), the .NAME the
    // member's name: .circle == Shape.empty is a tag test.
    if (left_names && right_names && (b->left->kind == AST_DOT_NAME) != (b->right->kind == AST_DOT_NAME)) {
        *(b->left->kind == AST_DOT_NAME ? &right_names : &left_names) = false;
    }
    // With Shape.NAME on both sides, the one naming a member that holds
    // nothing is the value, the left when both do: Shape.circle ==
    // Shape.empty is a tag test. With neither, both are values, refused.
    if (left_names && right_names && b->left->kind == AST_MEMBER && b->right->kind == AST_MEMBER) {
        if (names_a_void_member(c, (Ast_Member *)b->left)) {
            left_names = false;
        } else if (names_a_void_member(c, (Ast_Member *)b->right)) {
            right_names = false;
        }
    }
    if (left_names != right_names) {
        Ast *value = left_names ? b->right : b->left;
        Type *t = check_member_operand(c, value);
        if (!t) return nullptr;  // the name says nothing more
        // On a pointer to a tagged union, the test is on what it points at.
        if (report_member_on_pointer(c, left_names ? b->left : b->right, t, b, nullptr)) return nullptr;
        if (t->kind == TYPE_STRUCT && t->is_tagged) {
            s32 member = tagged_member_named(c, t, left_names ? b->left : b->right);
            if (member == -1) return nullptr;
            if (member >= 0) return check_tag_test(b, t, value, member);
            // Another tagged union's member: a value of that one, compared
            // below as any other value.
        }
        *(left_names ? &right : &left) = t;
        *(left_names ? &right_checked : &left_checked) = true;
    }
    // Each operand is checked as a value, a literal or a .NAME keeping the
    // type it waits for, which a declared operator may give it (spec
    // 7.13). What the built-in operator takes is its: an enum's
    // comparisons, a flags type's | & ^ (builtin_operator_takes). Any
    // other use whose typed operand is of a type of the program's own
    // calls the operator declared for its operands, if one matches
    // (choose_operator). Otherwise the built-in operator says what it
    // does, of a waiting operand first (builtin_operand).
    if (!left_checked) left = check_value(c, b->left);
    if (!right_checked) right = check_value(c, b->right);
    bool zero = is_untyped_zero(b->left) || is_untyped_zero(b->right);
    if (left && right && !builtin_operator_takes(b->op, left, right, zero)) {
        Ast *operands[2] = {b->left, b->right};
        if (choose_operator(c, b->op, operands, 2, b->pos, &b->call, &b->negated)) {
            return b->call ? b->call->type : nullptr;
        }
    }
    // Beside an operand of unknown type, said already, an operator declared
    // for it might give a waiting operand its type, so that says nothing.
    if ((!left || !right) && operator_can_be_declared(b->op)) return nullptr;
    left = builtin_operand(c, b->left, left, equality || bitwise);
    right = builtin_operand(c, b->right, right, equality || bitwise);
    if (!left || !right) return nullptr;
    if (left == &type_untyped_member || right == &type_untyped_member) {
        Ast *other = left == &type_untyped_member ? b->right : b->left;
        bool number = type_is_untyped(other->type);
        bool untyped = number || other->type == &type_null;
        if (left == right || (bitwise && number) || (equality && untyped)) {
            if (bitwise) return &type_untyped_member;
            check_default_type(c, left == &type_untyped_member ? b->left : b->right);
            return nullptr;
        }
        Ast *member = left == &type_untyped_member ? b->left : b->right;
        check_convert(c, member, left == &type_untyped_member ? right : left);
        if (!member->type) return nullptr;
        left = b->left->type;
        right = b->right->type;
    }
    if (b->op == TOKEN_AMP_AMP || b->op == TOKEN_PIPE_PIPE) return check_logical(c, b, left, right);
    if (is_comparison(b->op)) return check_comparison(c, b, left, right);
    bool flags = (left->kind == TYPE_ENUM && left->is_flags) || (right->kind == TYPE_ENUM && right->is_flags);
    if (bitwise && flags) {
        Type *t = check_unify_enums(c, b, left, right, token_kind_name(b->op));
        if (!t) return nullptr;
        b->operand_type = t;
        if (b->left->is_constant && b->right->is_constant) {
            b->is_constant = true;
            b->constant = fold_typed(b->op, b->left->constant, b->right->constant, t);
        }
        return t;
    }
    if ((b->op == TOKEN_PLUS || b->op == TOKEN_MINUS) && (type_is_pointer(left) || type_is_pointer(right))) {
        return check_pointer_arithmetic(c, b, left, right);
    }

    const char *op = token_kind_name(b->op);
    if (takes_floats(b->op) ? !check_both_numbers(c, left, right, b->pos, op)
                            : !check_both_integers(c, left, right, b->pos, op)) {
        return nullptr;
    }
    if (is_shift(b->op)) {
        b->operand_type = check_shift(c, b, left);
        return b->operand_type;
    }
    Type *t = check_unify_numbers(c, b->left, b->right, b->pos, op);
    if (!t) return nullptr;
    b->operand_type = t;
    bool is_float = t->kind == TYPE_FLOAT;
    if (!is_float && is_division(b->op) && b->right->is_constant && b->right->constant == 0) {
        diag_error(c->diag, b->pos, "division by zero");
        return nullptr;
    }

    if (!b->left->is_constant || !b->right->is_constant) return t;
    b->is_constant = true;
    if (is_float) {
        f64 left = as_double(b->left), right = as_double(b->right);
        b->constant = fold_float(b->op, left, right, t);
        // Untyped arithmetic overflows a double as integer arithmetic
        // overflows int: finite operands giving an infinity is an error
        // (1e300 * 1e300), rather than an infinity a float32 would take
        // where 1e300 itself doesn't fit. A division by zero is how a
        // constant infinity is written; typed constants fold as at run
        // time.
        bool finite = __builtin_isfinite(left) && __builtin_isfinite(right);
        bool by_zero = b->op == TOKEN_SLASH && right == 0;
        if (type_is_untyped(t) && finite && !by_zero && __builtin_isinf(f64_from_bits(b->constant))) {
            diag_error(c->diag, b->pos, "constant overflows 'float64'");
            b->is_constant = false;
            return nullptr;
        }
        return t;
    }
    if (type_is_untyped(t)) return fold_untyped(c, b);
    b->constant = fold_typed(b->op, b->left->constant, b->right->constant, t);
    return t;
}

// Whether `bits`, the value of a constant of integer type `from` (its 64
// bits as Ast.constant keeps them), is also one of integer type `to`'s
// values.
static bool constant_fits(u64 bits, Type *from, Type *to) {
    // An unsigned value above s64's range: only a u64 holds it.
    if (!from->is_signed && bits > (u64)INT64_MAX) return !to->is_signed && to->size == 8;
    return fits((s64)bits, to);
}

// cast(T) e where e or T is a float and the other a number (the float rule
// of spec 6.4; check_cast has seen to the rest):
// - float to float rounds to nearest (float32 to float64 is exact);
// - integer to float rounds to nearest (a large integer may not be one of
//   the float's values: 16777217 as a float32 is 16777216);
// - float to integer truncates toward zero, and saturates: a value beyond
//   T's range gives T's largest or smallest value, NaN gives 0. There's no
//   runtime check: every float has an answer.
// An untyped operand first takes a type: an untyped integer is an int, an
// untyped float a float64 (the double it already is, so the cast does the
// only rounding). A cast of a constant folds by the same rules, so
// cast(s32) 1e30 is the s32 constant 2147483647 and cast(float32) 1e300 is
// infinity: a cast converts, where an implicit conversion of a value that
// doesn't fit would be reported.
static Type *check_float_cast(Checker *c, Ast_Cast *cast, Type *to) {
    Ast *value = cast->value;
    if (value->type == &type_untyped_float) {
        value->type = &type_float64;
    } else {
        check_default_type(c, value);
    }
    if (!value->is_constant) return to;
    cast->is_constant = true;
    if (to->kind == TYPE_FLOAT) {
        cast->constant = float_bits(value, to);
    } else {
        cast->constant = saturate(as_double(value), to);
    }
    return to;
}

// cast(T) e where e or T is a procedure type (spec 3's "Procedure
// types"): a procedure value to its own type, or to *void and back, the
// same address; null to a procedure type. Nothing else: "can't cast '(int)
// -> int' to '(int) -> s32'; a procedure value casts only to and from
// *void". The signature is what makes a call through a value right, so no
// cast makes a procedure another type in one step (through *void it's on
// the program).
static Type *check_proc_cast(Checker *c, Ast_Cast *cast, Type *from, Type *to) {
    Type *void_pointer = type_pointer_to(&type_void);
    bool fine = from == to || (from->kind == TYPE_PROC && to == void_pointer) ||
                (from == void_pointer && to->kind == TYPE_PROC) || from == &type_null;
    if (!fine) {
        String from_name, to_name;
        check_type_names(c, from, to, &from_name, &to_name);
        diag_error(c->diag, cast->pos,
                   "can't cast '" STR_FMT "' to '" STR_FMT "'; a procedure value casts only to and from *void",
                   STR_ARG(from_name), STR_ARG(to_name));
        return nullptr;
    }
    check_convert(c, cast->value, from == &type_null ? to : from);
    cast->is_constant = cast->value->is_constant;  // null
    cast->constant = cast->value->constant;
    return to;
}

// cast(T) e where e is a pointer and T anything, or T a pointer and e a
// number or a bool (check_cast has seen to null and strings) (spec 6.5):
// - a pointer to a struct to one to the struct it holds through using
//   fields (spec 3.21): the implicit conversion, moved to the field
//   (lowering), as spec 3.14's first row says; one holding it two ways is
//   said at the value (check_base_conversion).
// - a pointer to any other pointer: the same address, taken to point at
//   something else. A null stays null, a constant.
// - a pointer to and from int, s64 or u64: the address as a number, and a
//   number as an address, unchecked. An untyped integer is an int.
// - anything else: "can't cast '*int' to 'u32'; a pointer casts to another
//   pointer or to a 64-bit integer". A narrower integer would lose most of
//   an address, and a float or a bool means nothing as one.
static Type *check_pointer_cast(Checker *c, Ast_Cast *cast, Type *from, Type *to) {
    Ast *value = cast->value;
    if (type_is_pointer(from) && type_is_pointer(to)) {
        if (!check_base_conversion(c, from, to, value)) return nullptr;
        cast->is_constant = value->is_constant;
        cast->constant = value->constant;
        return to;
    }
    Type *other = type_is_pointer(from) ? to : from;
    if (other->kind == TYPE_INTEGER && other->size == 8) {
        check_default_type(c, value);
        return to;
    }
    String from_name, to_name;
    check_type_names(c, from, to, &from_name, &to_name);
    diag_error(c->diag, cast->pos,
               "can't cast '" STR_FMT "' to '" STR_FMT "'; a pointer casts to another pointer or to a 64-bit integer",
               STR_ARG(from_name), STR_ARG(to_name));
    return nullptr;
}

// cast(T) e and cast,trunc(T) e (spec 3.14). The result has type T.
// - From an integer to an integer: cast keeps the number, so it's checked:
//   a constant that isn't one of T's values is reported here ("300 doesn't
//   fit in 'u8'", at the cast), and any other value is checked at run time
//   (lowering). cast,trunc is C's conversion, unchecked: narrowing keeps
//   the low bits, widening extends by the source's sign. An untyped
//   constant is an int here.
// - Between a float and a number: check_float_cast.
// - From a bool to an integer: 0 or 1.
// - To a bool, from a number: no cast; a comparison says which values
//   are true ("can't cast 'int' to 'bool': compare instead, as in
//   x != 0").
// - A pointer to or from a pointer, a number or a bool:
//   check_pointer_cast.
// - A procedure value to or from *void: check_proc_cast.
// - A string to a []u8 and a []u8 to a string: the same view, retyped
//   (spec 3.14), the same bytes (is_bytes_retyped).
// - Any value to Preload's Any: its conversion (check_convert, spec 3.16),
//   never a constant.
// - Anything else casts only where it converts implicitly: to its own
//   type, null to a pointer, an array or a resizable array to a view of it
//   (spec 3.17), or a string literal, or constant data holding one
//   (is_literal_string, spec 3.8), to *u8.
//   Otherwise "can't cast 'A' to 'B'".
// - cast,trunc takes integers only: "cast,trunc only takes integers".
// - Between an enum and an integer type, either way (spec 3.18): the
//   integer cast between their integer types, so checked as it is, and
//   cast,trunc takes them as it takes integers; whether the enum has a
//   member of the value is never asked. An enum to itself is the same.
//   Between two enum types there's none, checked or cast,trunc ("can't
//   cast 'Small' to 'Mode'"): cast(Mode) cast(int) s says what's meant.
//   A member without its enum takes T first, as where it meets T
//   (check_convert).
// A cast of a constant is a constant of T, but a cast to Any: a checked
// cast's is the same number, a cast,trunc's is wrapped to T as at run time
// (wrap_to).
static Type *check_cast(Checker *c, Ast_Cast *cast) {
    Type *to = resolve_type(c, cast->type_expr);
    Type *from = check_value(c, cast->value);
    if (!to || !from) return nullptr;
    Ast *value = cast->value;
    if (from == &type_untyped_member) {
        check_convert(c, value, to);
        from = value->type;
        if (!from) return nullptr;
    }
    if (from->kind == TYPE_ENUM && to->kind == TYPE_ENUM && from != to) {
        String from_name, to_name;
        check_type_names(c, from, to, &from_name, &to_name);
        diag_error(c->diag, cast->pos, "can't cast '" STR_FMT "' to '" STR_FMT "'", STR_ARG(from_name),
                   STR_ARG(to_name));
        return nullptr;
    }
    bool integers = type_integer_of(from) && type_integer_of(to);
    if (cast->is_trunc && !integers) {
        diag_error(c->diag, cast->pos, "cast,trunc only takes integers");
        return nullptr;
    }
    if (to == c->any_type && from != to) {
        // Any value's conversion to Any (spec 3.16), a pointer's and a
        // procedure value's too, which the cases below would refuse. The
        // Any holds an address, so it's no constant, its value's constant
        // or not.
        check_convert(c, value, to);
        return value->type ? to : nullptr;
    }
    if (from->kind == TYPE_PROC || to->kind == TYPE_PROC) return check_proc_cast(c, cast, from, to);
    if (type_is_number(from) && type_is_number(to) && !integers) return check_float_cast(c, cast, to);
    if (type_is_pointer(from) || (type_is_pointer(to) && (type_is_number(from) || from == &type_bool))) {
        return check_pointer_cast(c, cast, from, to);
    }
    if (integers) {
        check_default_type(c, value);
        from = value->type;
        if (!value->is_constant) return to;
        if (!cast->is_trunc && !constant_fits(value->constant, from, to)) {
            // The number, read by its type's sign: a u64 can be above s64's range.
            u64 v = value->constant;
            String number = from->is_signed ? string_printf(c->arena, "%lld", (long long)v)
                                            : string_printf(c->arena, "%llu", (unsigned long long)v);
            diag_error(c->diag, cast->pos, STR_FMT " doesn't fit in '" STR_FMT "'", STR_ARG(number),
                       STR_ARG(type_name(c->arena, to)));
            return nullptr;
        }
        cast->is_constant = true;
        cast->constant = wrap_to(value->constant, to);
        return to;
    }
    if (to == &type_bool && type_is_number(from)) {
        diag_error(c->diag, cast->pos, "can't cast '" STR_FMT "' to 'bool': compare instead, as in x != 0",
                   STR_ARG(type_name(c->arena, from)));
        return nullptr;
    }
    if (is_bytes_retyped(from, to)) return to;
    bool bool_to_integer = from == &type_bool && to->kind == TYPE_INTEGER;
    if (!bool_to_integer && !check_convert(c, value, to)) {
        String from_name, to_name;
        check_type_names(c, from, to, &from_name, &to_name);
        diag_error(c->diag, cast->pos, "can't cast '" STR_FMT "' to '" STR_FMT "'" STR_FMT, STR_ARG(from_name),
                   STR_ARG(to_name), STR_ARG(conversion_hint(c, value, from, to)));
        return nullptr;
    }
    // A bool constant's 1 or 0 is the integer's value too.
    cast->is_constant = value->is_constant;
    cast->constant = value->constant;
    return to;
}

const char *loop_variable_kind(Ast_Var *var) {
    if (var->is_case_member) return "a member of a switched value that isn't a place";
    // it_index is the only one by that name: check_for reports an iterator
    // called it_index and doesn't declare it.
    return string_eq(var->name, str("it_index")) ? "the loop's index" : "the loop's iterator";
}

// Whether the name `name`, whose declaration is known (Ast_Name.decl), is a
// place in memory (expr_is_place: a variable, but not a loop's iterator or
// index); otherwise false, after saying what it is instead, for an
// assignment (for_writing) or an address: "can't assign to 'x': it's a
// constant", a module's named as written, 'J.count' (written_name).
//
// A using parameter's field (Ast_Name.through, spec 3.21) is one when the
// chain it means is: through a pointer, the parameter's or a field's on
// the way. Otherwise it's part of a value parameter, read-only as the
// parameter is (spec 7.2): "can't assign to 'id': it's a field of the
// parameter 'e'".
static bool name_is_place(Checker *c, Ast_Name *name, bool for_writing) {
    if (expr_is_place(name)) return true;
    Ast *decl = name->decl;
    if (name->through) {
        diag_error(c->diag, name->pos, "can't %s '" STR_FMT "': it's a field of the parameter '" STR_FMT "'",
                   for_writing ? "assign to" : "take the address of", STR_ARG(name->name),
                   STR_ARG(((Ast_Param *)decl)->name));
        return false;
    }
    const char *what = nullptr;
    switch (decl->kind) {
    case AST_VAR: {
        // A variable has a slot, its place in memory (a global's in the
        // program's file), but a for loop's iterator and it_index are
        // read-only (spec 6.7): the loop sets them, each iteration, and a
        // pointer to one would let the body change it. So is a tagged
        // union's switch's it when what was switched on is no place (spec
        // 3.20): it's the member in a value that lives nowhere the program
        // could see a change, a parameter's, a call's or a constant's.
        what = loop_variable_kind((Ast_Var *)decl);
        break;
    }
    // A constant is a value known while compiling (spec 4.2): a scalar one
    // is kept nowhere, and one holding data is kept, if a use needs it, in
    // the program's read-only data, no part of which is a place
    // (constant_root).
    case AST_CONST: what = "a constant"; break;
    // Read-only (spec 7.2): copy it into a variable to change it. Lowering
    // gives a parameter no slot: it's the value the caller passed (for an
    // aggregate, a pointer to the caller's copy, which mustn't change).
    case AST_PARAM: what = "a parameter"; break;
    case AST_PROC:
        if (((Ast_Proc *)decl)->is_broken) return false;  // whatever it was, the syntax error said so
        what = "a procedure";
        break;
    case AST_BUILTIN: what = "a procedure"; break;  // built into the language (spec 3.17)
    case AST_STRUCT:
        // A generic struct's name alone is no type at all (spec 3.23).
        if (((Ast_Struct *)decl)->is_generic) {
            report_generic_struct(c, (Ast_Struct *)decl, name->pos, name->module ? name->module->alias : String{});
            return false;
        }
        report_type_as_value(c, name);
        return false;
    case AST_ENUM:
    case AST_ALIAS: report_type_as_value(c, name); return false;  // a type parameter's, an alias's too
    // A named import's name (spec 2.14), no value at all.
    case AST_LOAD: report_module_as_value(c, (Ast_Load *)decl, name->pos, {}, false); return false;
    case AST_LIBRARY:  // spec 7.6
        report_library_named(c, (Ast_Library *)decl, name->pos, name->module ? name->module->alias : String{});
        return false;
    default: RIG_ASSERT(!"not a declaration");
    }
    diag_error(c->diag, name->pos, for_writing ? "can't assign to '" STR_FMT "': it's %s"
                                               : "can't take the address of '" STR_FMT "': it's %s",
               STR_ARG(written_name(c, name)), what);
    return false;
}

// A field is a place when its struct is, or always when it's reached
// through a pointer (p.x is p.*.x, and p.* is a place whatever p is). An
// element is one when its array is; a view's, a string's, a resizable
// array's or a pointer's always is, its elements lying elsewhere (v[0] = 1
// for a view parameter v changes the elements it sees, not v; s[0] = 1 on a
// literal writes its read-only bytes, a memory error, spec 3.8 and 8.6),
// except a string's that is part of a constant (constant_root): its bytes
// are the constant's, and no part of a constant is a place, so NAME[0] = 65
// is refused, said of NAME (is_place). A view's or a string's count and
// data, and a resizable array's four members (spec 3.17), are fields like a
// struct's. An array's .count is a constant and its .data an address worked
// out on the spot, so neither is a place.
bool expr_is_place(Ast *e) {
    switch (e->kind) {
    case AST_NAME: {
        // A variable, but not a loop's iterator or index (name_is_place
        // says why); a using parameter's field when the chain it means is
        // one (spec 3.21).
        Ast_Name *name = (Ast_Name *)e;
        if (name->through) return expr_is_place(name->through);
        return name->decl->kind == AST_VAR && !((Ast_Var *)name->decl)->is_iterator;
    }
    case AST_DEREF: return true;
    case AST_CONTEXT: return true;  // the current context, wherever it lies (spec 7.10)
    case AST_MEMBER: {
        // An enum's member (Mode.FREE) is a constant, and its operand, the
        // enum's name, has no type; a tagged union's (Shape.empty) is a
        // value made on the spot, its operand a type's name too.
        if (((Ast_Member *)e)->of_enum || ((Ast_Member *)e)->of_tagged) return false;
        Type *t = ((Ast_Member *)e)->operand->type;
        return type_is_pointer(t) || (t->kind != TYPE_ARRAY && expr_is_place(((Ast_Member *)e)->operand));
    }
    case AST_INDEX: {
        Ast *operand = ((Ast_Index *)e)->operand;
        if (operand->type == &type_string && constant_root(operand)) return false;
        return operand->type->kind != TYPE_ARRAY || expr_is_place(operand);
    }
    default: return false;
    }
}

// The walk from a place down to the variable whose own memory it is part
// of: a struct's (or a view's, a string's or a resizable array's) field
// not reached through a pointer, an array's element, a using parameter's
// field's chain. A field through a pointer, a view's element and p.* lie
// elsewhere, in memory no variable's address is taken for, so they mark
// nothing. A global is marked too, harmlessly: lowering never gives one a
// result in place, nor passes one as an item where it is.
void mark_address_taken(Ast *place) {
    for (;;) {
        switch (place->kind) {
        case AST_NAME: {
            Ast_Name *name = (Ast_Name *)place;
            if (name->through) {
                place = name->through;
                break;
            }
            if (name->decl && name->decl->kind == AST_VAR) ((Ast_Var *)name->decl)->address_taken = true;
            return;
        }
        case AST_MEMBER: {
            Ast_Member *m = (Ast_Member *)place;
            Type *t = m->operand->type;
            if (m->of_enum || m->of_tagged || !t || type_is_pointer(t)) return;
            place = m->operand;
            break;
        }
        case AST_INDEX: {
            Ast *operand = ((Ast_Index *)place)->operand;
            if (!operand->type || operand->type->kind != TYPE_ARRAY) return;
            place = operand;
            break;
        }
        default: return;
        }
    }
}

Ast_Name *constant_root(Ast *e) {
    for (;;) {
        switch (e->kind) {
        case AST_NAME: {
            Ast *decl = ((Ast_Name *)e)->decl;
            return decl && decl->kind == AST_CONST && ((Ast_Const *)decl)->is_data ? (Ast_Name *)e : nullptr;
        }
        case AST_MEMBER: {
            // A struct's field: one reached through a pointer is elsewhere,
            // and a sequence's .count and .data aren't its bytes. An enum's
            // member is a scalar constant, no data; a tagged union's,
            // Shape.empty, no part of any.
            if (((Ast_Member *)e)->of_enum || ((Ast_Member *)e)->of_tagged) return nullptr;
            Ast *operand = ((Ast_Member *)e)->operand;
            if (!operand->type || operand->type->kind != TYPE_STRUCT) return nullptr;
            e = operand;
            break;
        }
        case AST_INDEX: {
            // An array's or a string's element: a view's or a pointer's is
            // elsewhere.
            Ast *operand = ((Ast_Index *)e)->operand;
            Type *t = operand->type;
            if (!t || (t->kind != TYPE_ARRAY && t != &type_string)) return nullptr;
            e = operand;
            break;
        }
        default: return nullptr;
        }
    }
}

// expr_is_place decides; this says why e isn't one, at the part of it that
// isn't: a name's own message (name_is_place), "can't assign to an array's
// 'count'" at the name, or else that only a variable, a field or an
// element is one.
bool is_place(Checker *c, Ast *e, bool for_writing) {
    if (expr_is_place(e)) return true;
    switch (e->kind) {
    case AST_NAME: return name_is_place(c, (Ast_Name *)e, for_writing);
    case AST_MEMBER: {
        Ast_Member *m = (Ast_Member *)e;
        if (m->of_enum) {
            // A constant, as a constant's name is (name_is_place).
            ast_error(c->diag, m,
                      for_writing ? "can't assign to '" STR_FMT "." STR_FMT "': it's an enum's member"
                                  : "can't take the address of '" STR_FMT "." STR_FMT "': it's an enum's member",
                      STR_ARG(m->of_enum->name), STR_ARG(m->name));
            return false;
        }
        // Shape.empty is a value made on the spot, as 1 + 2 is (below).
        if (m->of_tagged) break;
        if (m->operand->type->kind != TYPE_ARRAY) return is_place(c, m->operand, for_writing);
        if (for_writing) {
            diag_error(c->diag, m->pos, "can't assign to an array's '" STR_FMT "'", STR_ARG(m->name));
            return false;
        }
        break;
    }
    case AST_INDEX: return is_place(c, ((Ast_Index *)e)->operand, for_writing);
    default: break;
    }
    // A value computed on the spot (1 + 2, f(), *x, f().x) lives in no
    // variable, so it has no address to take or to store to.
    ast_error(c->diag, e, for_writing ? "only a variable, a field or an element can be assigned to"
                                      : "only a variable, a field or an element has an address");
    return false;
}

bool check_addressable(Checker *c, Ast *e, bool for_writing) {
    name_module_member(c, e);  // J.count, a module's global, is a name
    if (e->kind == AST_NAME) {
        // Looked up here rather than checked as a value, so a procedure's
        // name is "can't assign to 'f': it's a procedure" (name_is_place),
        // said of the name itself, not a mistake found in the procedure's
        // value, such as "'printf' can't be a value" for one taking C's '..'.
        Ast_Name *name = (Ast_Name *)e;
        Using_Name through;
        Ast *decl = lookup_name(c, name, &through);
        name->decl = decl;
        if (!decl) {
            report_undeclared(c, name, false);
            return false;
        }
        // A using parameter's field (spec 3.21): the chain it means, worked
        // out (or refused in a default value) as for its value, then a
        // place or not as the chain is.
        if (through.found) {
            Type *t = check_using_name(c, name, &through);
            if (!t || !name_is_place(c, name, for_writing)) return false;
            name->type = t;
            return true;
        }
        // In a default value a parameter is refused as check_named refuses
        // its value: it doesn't exist where the default is worked out, so
        // that it has no address isn't the mistake.
        if (decl->kind == AST_PARAM && c->default_of) {
            report_parameter_in_default(c, name);
            return false;
        }
        // A constant with no type had its own mistake said, or is in the
        // circle being said (`S :: *S;`, resolve_global): as any value of
        // no type, it says nothing more.
        if (decl->kind == AST_CONST && !decl->type) return false;
        if (!name_is_place(c, name, for_writing)) return false;
        name->type = decl->type;
        return decl->type != nullptr;
    }
    // Anything else is checked as a value first: its own mistakes come
    // first, and an unknown type says nothing more.
    if (!check_value(c, e)) return false;
    return is_place(c, e, for_writing);
}

// p.*: the T that p, a *T, points at. A *void points at nothing in
// particular, so there's no T to read; it's cast to a pointer to something
// first. Reported at the '.'.
static Type *check_deref(Checker *c, Ast_Deref *deref) {
    Type *t = check_operand(c, deref->operand);
    if (!t) return nullptr;
    if (!type_is_pointer(t)) {
        diag_error(c->diag, deref->pos, "'.*' needs a pointer, not '" STR_FMT "'", STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    if (t->pointee == &type_void) {
        diag_error(c->diag, deref->pos, "can't dereference a '*void'; cast it to a pointer to something first");
        return nullptr;
    }
    return t->pointee;
}

// Gives `part`, a field (check_member) or an element (check_index), its type
// t, and folds it when it's a part of constant data that is a number, a
// bool or null (spec 5.9): the value its literal gives, or zero when a
// literal leaves it out (constant_data, which also tells that only a
// struct's field and an array's element can be: one reached through a
// pointer, or a view's, never is). The type is set here, though
// check_expression sets it once the check returns, since constant_data
// reads it. An aggregate part, or a pointer to a string literal's bytes, a
// procedure or a type's description, doesn't fold: it stays a part of the
// data.
static void fold_constant_part(Ast *part, Type *t) {
    part->type = t;
    Ast *value;
    if (t && !type_is_aggregate(t) && constant_data(part, &value)) {
        part->is_constant = !value || value->is_constant;
        part->constant = value ? value->constant : 0;
    }
}

// a[i] (spec 5.11): element i of array, view, string or resizable array a
// (a string's, a u8; a resizable array's, as its view's, spec 3.17), or the
// T i T's on from where pointer a points (C's a[i], p.* moved by i,
// unchecked). i is any integer, read by its own sign; an untyped one
// becomes an int. Reported at the '[': "'[]' needs an array, a view, a
// string or a pointer, not 'int'", or "can't index a '*void'; ..." (it
// points at nothing with a size); at i: "an index must be an integer, not
// 'float32'". A constant i of an array is checked here, by its sign: "index
// 3 is out of bounds for '[3]int'"; and so is one of a string that is
// constant data, whose bytes are known: "index 5 is out of bounds for a
// string of 3 bytes". Any other index of an array, a view, a string or a
// resizable array is checked at run time (lowering), unless the procedure
// says #no_abc or the build --no-bounds-checks.
//
// An element of constant data at a constant index is known while compiling
// (spec 5.9) when it's a number, a bool or null: an array's, the value its
// literal gives (zero when it leaves it out, constant_data), and a string's,
// its byte, a u8. So it folds, as a constant's name does: N :: PRIMES[2];
// can size an array. An aggregate element, or a pointer to a string
// literal's bytes, a procedure or a type's description, stays a part of the
// data, read where it's used.
static Type *check_index(Checker *c, Ast_Index *ix) {
    Type *t = check_operand(c, ix->operand);
    Type *index = check_operand(c, ix->index);
    if (!t) return nullptr;
    Type *element = nullptr;
    if (t->kind == TYPE_ARRAY || type_has_view_fields(t)) {
        element = t->element;
    } else if (type_is_pointer(t) && t->pointee != &type_void) {
        element = t->pointee;
    } else if (type_is_pointer(t)) {
        diag_error(c->diag, ix->pos, "can't index a '*void'; cast it to a pointer to something first");
        return nullptr;
    } else {
        diag_error(c->diag, ix->pos, "'[]' needs an array, a view, a string or a pointer, not '" STR_FMT "'",
                   STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    if (!index) return nullptr;
    Ast *i = ix->index;
    check_default_type(c, i);
    if (!i->type) return nullptr;  // an untyped float too large for a float32, reported
    if (i->type->kind != TYPE_INTEGER) {
        ast_error(c->diag, i, "an index must be an integer, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, i->type)));
        return nullptr;
    }
    // A string's bytes are known when it's constant data: those of the
    // string literal holding it, or none when a literal leaves it out.
    Ast *bytes = nullptr;
    bool known_string = t == &type_string && i->is_constant && constant_data(ix->operand, &bytes) &&
                        (!bytes || bytes->kind == AST_STRING);
    if (i->is_constant && (t->kind == TYPE_ARRAY || known_string)) {
        s64 count = t->kind == TYPE_ARRAY ? t->count : bytes ? ((Ast_String *)bytes)->value.count : 0;
        bool is_signed = i->type->is_signed;
        u64 v = i->constant;
        bool outside = is_signed ? (s64)v < 0 || (s64)v >= count : v >= (u64)count;
        if (outside) {
            String number = is_signed ? string_printf(c->arena, "%lld", (long long)v)
                                      : string_printf(c->arena, "%llu", (unsigned long long)v);
            if (t->kind == TYPE_ARRAY) {
                ast_error(c->diag, i, "index " STR_FMT " is out of bounds for '" STR_FMT "'",
                          STR_ARG(number), STR_ARG(type_name(c->arena, t)));
            } else {
                ast_error(c->diag, i, "index " STR_FMT " is out of bounds for a string of %lld byte%s",
                          STR_ARG(number), (long long)count, count == 1 ? "" : "s");
            }
            return nullptr;
        }
    }
    if (known_string) {
        // Within its count, so the literal is there.
        ix->is_constant = true;
        ix->constant = ((Ast_String *)bytes)->value.data[i->constant];
        return element;
    }
    fold_constant_part(ix, element);
    return element;
}

// size_of(T): T's size in bytes (types.h has them), an untyped integer
// constant, so it takes the type it meets: malloc(10 * size_of(int)) passes
// the u64 80. void has no size, being nothing. A size a mistake hides
// (check_size_known) is an integer all the same, but no constant, and what
// needs its value says nothing more (has_failed_run), as for a #run's that
// failed.
static Type *check_size_of(Checker *c, Ast_Size_Of *size_of) {
    Type *t = resolve_type_or_void(c, size_of->type_expr);
    if (!t) return nullptr;
    if (t == &type_void) {
        diag_error(c->diag, size_of->type_expr->pos, "'void' has no size");
        return nullptr;
    }
    size_of->is_constant = check_size_known(c, t);
    if (size_of->is_constant) size_of->constant = (u64)t->size;
    return &type_untyped_int;
}

// type_info(T): the address of T's description (spec 5.19), a pointer to
// Preload's Type_Info, which lowering writes into the program's read-only
// data. T is any type, void included (what a *void points at). The address
// is the linker's to write, so it's no constant. Without Preload there is
// no Type_Info to point at: "'type_info' needs Preload's 'Type_Info', which
// the program doesn't have", at the name.
//
// In a #modify block (spec 7.12), type_info(t) of a variable t of type Type
// describes the type t holds when the block runs: `of` is t's name, checked
// as a value, and the block describes types (Ast_Modify.describes), so the
// types it's given are described before each run. Its argument is where a
// type goes, so a built-in type's name means that type there, as in `x:
// int;` (resolve_type_name), even after `int := u8;`, and a module's type,
// J.T (spec 2.14), is that type, never a variable named T.
static Type *check_type_info(Checker *c, Ast_Type_Info *info) {
    Ast_Type *written = info->type_expr;
    Ast *variable = nullptr;
    if (c->modify && written->kind == AST_TYPE_NAME && !written->declares && !written->qualifier.count &&
        !type_from_name(written->name)) {
        Ast_Name *name = ast_new<Ast_Name>(c->arena, AST_NAME, written->pos);
        name->name = written->name;
        if (names_type_variable(c, name)) variable = name;
    }
    Type *t = variable ? check_value(c, variable) : resolve_type_or_void(c, written);
    if (!t) return nullptr;
    if (!c->type_info_type) {
        diag_error(c->diag, info->pos, "'type_info' needs Preload's 'Type_Info', which the program doesn't have");
        return nullptr;
    }
    if (variable) {
        info->of = variable;
        written->decl = ((Ast_Name *)variable)->decl;  // for an editor, what the written name means (Ast_Type.decl)
        c->modify->describes = true;
    } else {
        info->described = t;
    }
    return type_pointer_to(c->type_info_type);
}

// Casts between pointers are walked through, and a field or an element of
// constant data goes on from the node holding its value (constant_data), as
// procedure_address does. A #modify block's type_info(t) of a Type
// variable (Ast_Type_Info.of, spec 7.12) is none: which description it is
// is known only when the block runs.
Ast_Type_Info *type_info_address(Ast *e) {
    for (;;) {
        if (!e->type || !type_is_pointer(e->type)) return nullptr;
        if (e->kind == AST_TYPE_INFO) return ((Ast_Type_Info *)e)->of ? nullptr : (Ast_Type_Info *)e;
        if (e->kind == AST_CAST) {
            e = ((Ast_Cast *)e)->value;
            continue;
        }
        Ast *value;
        if (!constant_data(e, &value) || !value) return nullptr;
        e = value;
    }
}

// a.count and a.data of an array, a view or a string a (spec 5.12), the only
// two names they have ("'[3]int' has no field 'size'", at the name);
// m->index stays -1, lowering knowing them by name. A view's are its fields:
// an int and a *T; a string's an int and a *u8. A string's .count is known
// while compiling when the string is constant data (spec 5.9), its literal's
// count, or 0 when a literal leaves it out: it folds, still an int; and so
// is its .data when a literal leaves it out, null, the empty string's. An
// array's .count is its N, an untyped integer constant as size_of is (so
// b : u8 = a.count; takes it), a isn't evaluated for it; its .data, a *T, is
// the address of its first element, so a must have one, as for *a[0]
// ("can't take the address of 'a': it's a parameter").
//
// A resizable array (spec 3.17) has four: a view's count and data, an int
// and a *T, then allocated, an int, and allocator, Preload's Allocator, the
// type of Resizable_Array's last field (type_resizable_allocator), read
// once that struct is laid out. Every [..]T is laid out as that struct,
// Ast_File.resizable_array_type, which resolve_written makes sure is there
// before it makes any [..]T. Each is a field as a view's are, so a place
// when the array is one.
static Type *check_sequence_member(Checker *c, Ast_Member *m, Type *t) {
    m->index = -1;
    bool count = string_eq(m->name, str("count"));
    if (t->kind == TYPE_RESIZABLE && string_eq(m->name, str("allocated"))) return &type_int;
    if (t->kind == TYPE_RESIZABLE && string_eq(m->name, str("allocator"))) {
        Type *layout = c->file->resizable_array_type;
        RIG_ASSERT(layout);
        if (!check_layout(c, layout)) return nullptr;  // Preload's mistake, reported
        return type_resizable_allocator(layout);  // null when Preload's has no fields
    }
    if (!count && !string_eq(m->name, str("data"))) {
        diag_error(c->diag, m->pos, "'" STR_FMT "' has no field '" STR_FMT "'", STR_ARG(type_name(c->arena, t)),
                   STR_ARG(m->name));
        return nullptr;
    }
    Ast *bytes = nullptr;
    bool known = t == &type_string && constant_data(m->operand, &bytes);
    if (count && known && (!bytes || bytes->kind == AST_STRING)) {
        m->is_constant = true;
        m->constant = bytes ? (u64)((Ast_String *)bytes)->value.count : 0;
    }
    if (!count && known && !bytes) {
        m->is_constant = true;
        m->constant = 0;
    }
    if (type_has_view_fields(t)) return count ? &type_int : type_pointer_to(t->element);
    if (count) {
        m->is_constant = true;
        m->constant = (u64)t->count;
        return &type_untyped_int;
    }
    if (!is_place(c, m->operand, false)) return nullptr;
    mark_address_taken(m->operand);  // the array's own address
    return type_pointer_to(t->element);
}

// Whether byte b is white space between tokens.
static bool is_blank(u8 b) {
    return b == ' ' || b == '\t' || b == '\r' || b == '\n';
}

String source_text(Checker *c, Position from, Position to, u8 drop) {
    if (from.file != to.file) return str("s");
    String text = c->diag->files[from.file].text;
    s64 start = diag_file_line_start(c->diag, from.file, from.line) + from.col - 1;
    s64 end = diag_file_line_start(c->diag, to.file, to.line) + to.col - 1;
    if (end > text.count) return str("s");
    while (end > start && is_blank(text.data[end - 1])) end--;
    if (drop && end > start && text.data[end - 1] == drop) end--;
    while (end > start && is_blank(text.data[end - 1])) end--;
    if (end <= start) return str("s");
    String written = string_slice(text, start, end - start);
    for (s64 i = 0; i < written.count; i++) {
        if (written.data[i] == '\n') return str("s");
    }
    return written;
}

// How a message writes member m's operand (check_member): its source text,
// from its start to the '.' before m's name, without that '.' or the white
// space on either side of it (source_text), as `s`, `shapes[0]` or `p`
// usually is.
static String operand_text(Checker *c, Ast_Member *m) {
    return source_text(c, m->start, m->pos, '.');
}

// How far a using walk for a name looks into a struct it reaches
// (using_reach): not at all, its declaration holding the name nowhere; at
// its own fields, which may hold it, and past them when the depth has none;
// or only past them, at the structs its using fields reach.
enum Using_Reach {
    REACH_NONE,
    REACH_OWN,
    REACH_DEEPER,
};

// Whether struct s's declaration has a field named `name` of its own: one
// of an anonymous member too, at any nesting, whose fields are s's (spec
// 3.19).
static bool declares_name(Ast_Struct *s, String name) {
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->anonymous ? declares_name(field->anonymous, name) : string_eq(field->name, name)) return true;
    }
    return false;
}

// Whether struct s's declaration may hold `name`, at any depth: a field of
// that name, in an anonymous member too (spec 3.19), or a using field whose
// struct may hold it, that struct found by the name written, as its layout
// finds it: among a struct instance's bindings, whose parameters hide the
// top level's names (spec 3.23), else at the top level. A using field whose
// type is written any other way, or names no struct declared or bound (an
// error, a builtin type, a pointer bound), may: its layout says what it
// is. Each struct is followed once (`seen`), which ends a cycle of using
// fields. Only names are read, so nothing is laid out or made here.
static bool may_hold_name(Checker *c, Ast_Struct *s, String name, Array<Ast_Struct *> *seen) {
    for (s64 i = 0; i < seen->count; i++) {
        if ((*seen)[i] == s) return false;
    }
    array_add(seen, s);
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->anonymous) {
            if (may_hold_name(c, field->anonymous, name, seen)) return true;
            continue;
        }
        if (string_eq(field->name, name)) return true;
        if (!field->is_using) continue;
        Ast_Type *written = field->type_expr;
        if (written->kind == AST_TYPE_POINTER) written = written->pointee;
        if (written->kind != AST_TYPE_NAME) return true;
        if (!written->qualifier.count && type_from_name(written->name)) return true;
        // In a struct instance's copy, a parameter hides the top level's
        // name (spec 3.23): its struct is the one bound, and anything else
        // bound may hold the name. A module's type, J.Inner, is no
        // parameter's.
        Ast *binding =
            s->instance && !written->qualifier.count ? instance_binding(s->instance, written->name) : nullptr;
        if (binding) {
            Type *bound = binding->kind == AST_ALIAS ? ((Ast_Alias *)binding)->aliased : nullptr;
            if (!bound || bound->kind != TYPE_STRUCT || !bound->decl) return true;
            if (may_hold_name(c, bound->decl, name, seen)) return true;
            continue;
        }
        Ast *decl = check_written_top_level(c, written);
        if (!decl || decl->kind != AST_STRUCT) return true;
        if (may_hold_name(c, (Ast_Struct *)decl, name, seen)) return true;
    }
    return false;
}

// How far a using walk for `name` looks into struct t, as its declaration
// says: at its own fields when they may hold the name (declares_name), or
// when it has none, a builtin's, taken as it is; past them only when a
// struct its using fields reach may (may_hold_name); not at all otherwise.
static Using_Reach using_reach(Checker *c, Type *t, String name) {
    if (!t->decl || declares_name(t->decl, name)) return REACH_OWN;
    Array<Ast_Struct *> seen = {};
    bool may = may_hold_name(c, t->decl, name, &seen);
    array_free(&seen);
    return may ? REACH_DEEPER : REACH_NONE;
}

// Takes step `at` of the walk for `name` as its depth is about to be
// searched, not before: a name found at a shallower depth needs nothing
// deeper, and making a type or a layout it doesn't need could meet a
// circle that isn't there (a #run during the layouts reading a field of
// its own). One reached through a using field is the field's type, or the
// struct it points at: a pointer using field's type is made first if it
// isn't yet (check_late_field), which says whether using takes it. How far
// the walk looks into it is then known (using_reach), and returned. It
// isn't searched (its step's type left null, and REACH_NONE) when the
// field's type is unknown (an error, a circle, a declaration given up on or
// missing), which may hold any name (*lost), or can't be made yet, its
// struct still under way, which is no error; nor when field_walk_needed
// says so, nor when its declaration can't hold the name: a name found
// nowhere, a global or a procedure a using body names, reaches every
// depth, and would lay out every struct the walk reaches. The struct
// itself isn't laid out here.
static Using_Reach take_using_struct(Checker *c, Field_Walk *w, s64 at, String name, bool *lost) {
    Type *held = w->list[at].type;  // one the walk starts at
    if (w->list[at].outer >= 0) {
        Type *outer = w->list[w->list[at].outer].type;
        s32 index = w->list[at].field;
        bool made = check_late_field(c, outer, index);
        Type_Field *field = &outer->fields[index];
        held = nullptr;
        if (made && field->is_using && !field->type) *lost = true;
        if (field->is_using && field->type) held = type_is_pointer(field->type) ? field->type->pointee : field->type;
        if (held && !field_walk_needed(w, held, w->list[at].depth)) held = nullptr;
    }
    Using_Reach reach = held ? using_reach(c, held, name) : REACH_NONE;
    w->list[at].type = reach == REACH_NONE ? nullptr : held;
    return reach;
}

// Searches step `at` of the walk, a struct at its depth, for `name`, or
// with `queue` queues its using fields for the next depth: each of its
// fields in order, an anonymous member searched in its place, as its fields
// are its outer's (spec 3.19). The name's places are counted
// (field_walk_found); a using field is queued for its struct, taken at the
// next depth (take_using_struct).
static void search_using_struct(Field_Walk *w, s64 at, String name, bool queue) {
    Type *t = w->list[at].type;
    s32 depth = w->list[at].depth;
    s32 root = w->list[at].root;
    for (s64 i = 0; i < t->fields.count; i++) {
        Type_Field *field = &t->fields[i];
        if (!field->name.count) {
            if (!field->type || field->type->kind != TYPE_STRUCT) continue;
            array_add(&w->list, Field_Step{field->type, at, (s32)i, depth, root});
            search_using_struct(w, w->list.count - 1, name, queue);
            continue;
        }
        if (queue) {
            if (!field->is_using) continue;
            array_add(&w->list, Field_Step{nullptr, at, (s32)i, depth + 1, root});
            array_add(&w->next, w->list.count - 1);
            continue;
        }
        // A late field's type may not be made yet: it's found all the
        // same, and its type made by the caller (check_late_field).
        if (string_eq(field->name, name)) field_walk_found(w, at, (s32)i);
    }
}

// Where member `name` is, from the `count` structs `roots`, searched at
// depth 0 together (spec 3.21): their own fields, their anonymous members'
// at any nesting included, in order; then, depth by depth, the structs
// their using fields hold or point at, in the order those fields were
// met. The first depth where the name is decides: how many paths it holds
// is returned, 0, 1 or 2 (two or more: ambiguous), *path getting the
// first's field indices and *path_root the root it starts at, *other and
// *other_root the second's (*other left empty otherwise).
//
// Each depth lays out (check_layout) only the structs whose own fields may
// hold the name (using_reach), and searches them; one still under way is
// searched as it is, its fields so far, as e.x's is. Only once the depth
// has no match are the others whose using fields may reach it laid out,
// as they then must be, to queue those fields for the next. So a struct
// the name is past isn't laid out when the name is found before it: that
// layout may be a circle (a #run during the layouts), one the name doesn't
// need. A layout that fails is a circle, or another mistake, said: -1 is
// returned, as e.y.x says nothing more when y's struct has none. So is a
// depth without the name that searches a struct still under way holding
// it in an anonymous member not in its fields yet, a circle, said
// (check_member_under_way) as e.x's is. A name found nowhere is -2 when a
// using field met on the way has an unknown type (take_using_struct), which
// may have it. check_find_member starts it at one struct; a procedure's
// using parameters start it at each one's struct, in parameter order.
static s32 find_through_using(Checker *c, Type **roots, s32 count, String name, Array<s32> *path, s32 *path_root,
                              Array<s32> *other, s32 *other_root) {
    path->count = 0;
    other->count = 0;
    if (!name.count) return 0;  // an anonymous member's, which is searched, not named
    Field_Walk w = {};
    for (s32 r = 0; r < count; r++) field_walk_add_root(&w, roots[r], r);
    // How far the walk looks into each struct of this depth: reach[i]
    // belongs to w.level[i].
    Array<Using_Reach> reach = {};
    bool said = false;  // a circle, or a layout found wrong
    bool lost = false;  // a using field's type is unknown
    while (w.level.count && !w.found && !said) {
        reach.count = 0;
        for (s64 i = 0; i < w.level.count && !said; i++) {
            array_add(&reach, take_using_struct(c, &w, w.level[i], name, &lost));
            if (reach[i] != REACH_OWN) continue;
            said = !check_layout(c, w.list[w.level[i]].type);
            if (!said) search_using_struct(&w, w.level[i], name, false);
        }
        // Not found here, it may be in a struct here still under way.
        for (s64 i = 0; i < w.level.count && !w.found && !said; i++) {
            if (reach[i] == REACH_OWN) said = check_member_under_way(c, w.list[w.level[i]].type, name);
        }
        // Not found at all, the next depth holds what this one's using
        // fields reach.
        for (s64 i = 0; i < w.level.count && !w.found && !said; i++) {
            if (reach[i] == REACH_NONE) continue;
            if (reach[i] == REACH_DEEPER) said = !check_layout(c, w.list[w.level[i]].type);
            if (!said) search_using_struct(&w, w.level[i], name, true);
        }
        field_walk_next_depth(&w);
    }
    s32 found = said ? -1 : field_walk_paths(&w, path, path_root, other, other_root);
    if (!found && lost) found = -2;
    array_free(&reach);
    field_walk_free(&w);
    return found;
}

s32 check_find_member(Checker *c, Type *t, String name, Array<s32> *path, Array<s32> *other) {
    s32 root;
    return find_through_using(c, &t, 1, name, path, &root, other, &root);
}

// How a message writes the field `path` reaches from struct t: the names
// of the fields on the way, anonymous members left out, joined by '.', as
// "entity.base.tag", after `root` and a '.' when root isn't empty (a using
// parameter's name).
static String member_path_text(Checker *c, Type *t, Array<s32> path, String root) {
    String text = root;
    for (s64 i = 0; i < path.count; i++) {
        Type_Field *field = &t->fields[path[i]];
        if (field->name.count) {
            text = text.count ? string_printf(c->arena, STR_FMT "." STR_FMT, STR_ARG(text), STR_ARG(field->name))
                              : field->name;
        }
        // Only a field on the way is stepped into: the last one's type may
        // not be known (an error, or a late field's not made yet).
        if (i + 1 < path.count) t = type_is_pointer(field->type) ? field->type->pointee : field->type;
    }
    return text;
}

// The struct whose fields a using parameter's body names (spec 3.21): the
// parameter's own, or the one it points at (check_signature made sure it's
// one or the other).
static Type *using_struct(Ast_Param *param) {
    return type_is_pointer(param->type) ? param->type->pointee : param->type;
}

// The roots are the parameters' structs, each laid out only as the walk
// needs it, as a pointer parameter's struct isn't laid out without using
// for a name it can't hold; a root is a parameter, by its index.
s32 check_find_using(Checker *c, String name, Array<s32> *path, s32 *root, Array<s32> *other, s32 *other_root) {
    Array<Type *> roots = {};
    for (s64 i = 0; i < c->using_params.count; i++) array_add(&roots, using_struct(c->using_params[i]));
    s32 found = find_through_using(c, roots.data, (s32)roots.count, name, path, root, other, other_root);
    array_free(&roots);
    if (found != -2) return found;
    c->lost_a_local = true;
    return 0;
}

// The member reaching field `index` of struct s from operand: named as the
// field (none for an anonymous member), its index and type the field's, at
// pos and start, ending at `end`. The caller makes a late field's type
// first (check_late_field).
static Ast_Member *member_link(Checker *c, Ast *operand, Type *s, s32 index, Position pos, Position start,
                               Position end) {
    Type_Field *field = &s->fields[index];
    Ast_Member *m = ast_new<Ast_Member>(c->arena, AST_MEMBER, pos);
    m->start = start;
    m->span_end = end;
    m->operand = operand;
    m->name = field->name;
    m->index = index;
    m->type = field->type;
    return m;
}

// operand followed through every field of path but the last, from struct
// *s: the chain (operand itself for a one-field path), *s left at the
// struct the last field is in, stepping through a pointer field to its
// pointee.
//
// Reached through anonymous members (spec 3.19), e.key is
// e.<anonymous>.key, and through using fields (spec 3.21), p.position is
// p.entity.position: a member for each field on the way but the last
// (member_link), each at pos, starting at start and ending at end, which
// lowering and the rest see as fields of fields. A one-field path makes
// none; the caller makes the member of the last field on the chain returned
// (check_member's own, check_using_name's member_link), and both pass the
// written name's position as pos; check_member passes the member's own
// start and end (its parentheses' when it has them), check_using_name the
// written name's. The first member made takes operand as written, so a
// pointer is followed once, there, as for a field of its own; a using
// field that is a pointer is followed by the member after it, as any
// pointer's field is.
static Ast *member_chain(Checker *c, Ast *operand, Type **s, Array<s32> path, Position pos, Position start,
                         Position end) {
    Ast *chain = operand;
    for (s64 k = 0; k + 1 < path.count; k++) {
        Ast_Member *m = member_link(c, chain, *s, path[k], pos, start, end);
        *s = type_is_pointer(m->type) ? m->type->pointee : m->type;
        chain = m;
    }
    return chain;
}

// A name check_lookup found among the fields of the procedure's using
// parameters (spec 3.21): position in move's body is e.position. The walk
// was check_lookup's (check_find_using), *through what it found, read here
// rather than walked again, and its paths freed. name->through gets the
// chain it means, made as check_member makes one through using fields
// (member_chain): an Ast_Name naming the parameter, then a member for each
// field on the way, each at the name written, so a null pointer followed on
// the way, the parameter's or a field's, is said there (spec 8.4).
// name->decl is the parameter, and the field's type is returned. Lowering,
// places and #run's walk follow the chain (checker.h's using section).
//
// Two at the first depth that has one, across the parameters or in one,
// are "'x' is ambiguous: 'a.x' or 'b.x'", at the name, each path written
// from its parameter's name; a circle or a layout found wrong on the way
// was said (check_layout, check_member_under_way). Either leaves the name
// with no declaration, as an unknown one, so nothing more is said of it.
// In a default value the field is refused as its parameter is
// (check_defaults): "a default value can't use 'id', a field of the
// parameter 'e'". Null after any.
static Type *check_using_name(Checker *c, Ast_Name *name, Using_Name *through) {
    Type *t = nullptr;
    name->decl = nullptr;
    if (through->found == 2) {
        Ast_Param *a = c->using_params[through->root], *b = c->using_params[through->other_root];
        diag_error(c->diag, name->pos, "'" STR_FMT "' is ambiguous: '" STR_FMT "' or '" STR_FMT "'",
                   STR_ARG(name->name), STR_ARG(member_path_text(c, using_struct(a), through->path, a->name)),
                   STR_ARG(member_path_text(c, using_struct(b), through->other, b->name)));
    } else if (through->found == 1) {
        Ast_Param *param = c->using_params[through->root];
        name->decl = param;
        if (c->default_of) {
            diag_error(c->diag, name->pos,
                       "a default value can't use '" STR_FMT "', a field of the parameter '" STR_FMT "'",
                       STR_ARG(name->name), STR_ARG(param->name));
        } else {
            // The base and every member, the last's too, are at the name
            // written, and span it, its parentheses left out as their
            // start leaves them.
            Position end = {name->pos.file, name->pos.line, name->pos.col + (s32)name->name.count};
            Ast_Name *base = ast_new<Ast_Name>(c->arena, AST_NAME, name->pos);
            base->span_end = end;
            base->name = param->name;
            base->decl = param;
            base->type = param->type;
            Type *s = using_struct(param);
            Ast *chain = member_chain(c, base, &s, through->path, name->pos, name->pos, end);
            s32 last = through->path[through->path.count - 1];
            // The last field's type may be a late one's, not made yet.
            check_late_field(c, s, last);
            name->through = member_link(c, chain, s, last, name->pos, name->pos, end);
            t = name->through->type;
        }
    }
    array_free(&through->path);
    array_free(&through->other);
    return t;
}

// Whether `name`, in parentheses before member `member`, (J).x, names a
// named import (spec 2.14): a module reached so is no value, and is said
// as one, its example the member written, "as in J.x"; then true, and the
// member has no type. False, nothing said, for any other name.
static bool refuse_module_in_parentheses(Checker *c, Ast_Name *name, String member) {
    Ast *found = check_lookup(c, name->name, name->pos, nullptr);
    if (!found || found->kind != AST_LOAD) return false;
    name->decl = found;
    report_module_as_value(c, (Ast_Load *)found, name->pos, member, false);
    return true;
}

// e.x: the field x of struct e, or of the struct e points at (p.x is
// p.*.x: one pointer, so a **Node needs .* first). Reported at the field's
// name: "'Vec2' has no field 'z'", or on anything else "'.x' needs a struct
// or a pointer to one, not 'int'". m->index is the field's, whose type is
// made now if it's a late field's not made yet (check_late_field). An
// array's, a view's or a string's .count and .data, and a resizable array's
// four members (spec 3.17), are check_sequence_member's, not reached
// through a pointer: on a pointer to one, "'.count' isn't reached through a
// pointer, '*string'; write .*.count".
//
// A union's members are found as a struct's fields are (spec 3.19), and so
// are the fields of anonymous members, which are e's own: x is looked up in
// e's fields in order, an anonymous member's searched in its place
// (check_find_member). A union's missing one is "'Value' has no member
// 'z'". One reached through anonymous members makes e the chain of them,
// which lowering and the rest see as fields of fields.
//
// Then, depth by depth, the fields of the structs e's using fields hold or
// point at (spec 3.21, check_find_member): p.position is p.entity.position,
// and s.x through `using transform: *Transform` is s.transform.x, the
// pointer followed and null-checked as any field's, at the name written.
// The chain is made the same way, a member for each field on the way,
// named as the field. Two at the first depth that has one are "'x' is
// ambiguous: 'a.x' or 'b.x'", at the name, the first two in the walk's
// order.
//
// A field of constant data is known while compiling (spec 5.9) when it's a
// number, a bool or null: the value its literal gives, or zero when it
// leaves it out, or leaves out the struct holding it (constant_data). So it
// folds, as a constant's name does: ORIGIN.y, LINE.b.y, Vec2.{5, 6}.y. An
// aggregate field, or a pointer to a string literal's bytes, a procedure or
// a type's description, stays a part of the data, read where it's used. A
// union's member folds only when its literal gives that one, or a written
// literal gives none (all zero); never a #run's baked union's, read from
// its bytes.
//
// e.x where e is a name, not in parentheses, that declares an enum (a
// local of the name hides it, as it hides any top-level name) is its
// member x (spec 3.18): Mode.FREE, a constant of the enum, m->of_enum the
// enum and m->index the member's; "'Mode' has no member 'FRE'", at the
// member's name, when it has none. The name is only looked up, not checked
// as a value: an enum's name is a type, so it has no type of its own. In
// parentheses, (Mode).FREE, it's an operand as any other, a type used as a
// value.
//
// Tagged unions (spec 3.20): e.x where e so names one, Shape.empty, is the
// value holding its member x, which must hold nothing (void_member_value),
// m->of_tagged the union and m->made the literal it means. A member of a
// tagged union value, or of one a pointer points at, is never reached by
// '.', reading or writing: which one the union holds is known only at run
// time, so it's read in a switch, whose case knows (checker.cpp's
// check_switch): "a tagged union's member is read in a switch: if s == {
// case .circle; ... it ... }", at the member's name, the operand as
// written (operand_text), with .* after it through a pointer. A void
// member, whose case declares no it, holds nothing to read: "'Shape.empty'
// holds nothing; test it with s == .empty" instead. A name the union has
// no member of is "'Shape' has no member 'z'" there.
//
// A module's name, J.x (spec 2.14), is no member: check_expression made it
// the Ast_Name it is before getting here. An operand that is one, J.Mode
// in J.Mode.FREE, is made so here, and is the enum's or the union's name as
// Mode is; a named import's name in parentheses, (J).x, is no value
// (refuse_module_in_parentheses).
static Type *check_member(Checker *c, Ast_Member *m) {
    Ast *operand = m->operand;
    name_module_member(c, operand);  // J.Mode in J.Mode.A is the module's enum's name
    Type *t;
    if (operand->kind == AST_NAME && !ast_in_parentheses(operand)) {
        Ast_Name *name = (Ast_Name *)operand;
        // An enum's or a tagged union's name wasn't found among the using
        // parameters' fields, so has no paths to free.
        Using_Name through;
        Ast *found = lookup_name(c, name, &through);
        Ast *decl = through_alias(found);
        // An alias the enum or union is reached through, for an editor
        // (Ast_Member.operand_alias).
        Ast_Alias *alias = found != decl ? (Ast_Alias *)found : nullptr;
        if (decl && decl->kind == AST_ENUM) {
            name->decl = decl;
            m->operand_alias = alias;
            Ast_Enum *e = (Ast_Enum *)decl;
            m->of_enum = e;
            Ast_Const *member = find_enum_member(c, e->declared, m->name, m->pos, &m->index);
            if (!member) return nullptr;
            m->is_constant = true;
            m->constant = member->constant;
            return e->declared;
        }
        if (decl && decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_tagged) {
            name->decl = decl;
            m->operand_alias = alias;
            Ast_Struct *s = (Ast_Struct *)decl;
            m->of_tagged = s;
            if (!s->declared) return nullptr;  // its layout failed, said: a circle, too big, or a tag too small
            t = s->declared;
            String written = name->module ? written_name(c, name) : String{};
            m->made = void_member_value(c, t, m->name, m->pos, m, &m->index, written);
            return m->made ? t : nullptr;
        }
        // Any other name is an operand, checked as check_operand checks
        // one (a name is never void, as only a call is), from the lookup
        // made here.
        t = name->type = check_named(c, name, decl, &through);
        if (t && type_waits_for_one(t)) {
            check_default_type(c, name);  // reports it
            t = nullptr;
        }
    } else if (operand->kind == AST_NAME && !((Ast_Name *)operand)->module &&
               refuse_module_in_parentheses(c, (Ast_Name *)operand, m->name)) {
        return nullptr;
    } else {
        t = check_operand(c, m->operand);
    }
    if (!t) return nullptr;
    if (t->kind == TYPE_ARRAY || type_has_view_fields(t)) return check_sequence_member(c, m, t);
    Type *s = type_is_pointer(t) && t->pointee->kind == TYPE_STRUCT ? t->pointee : t;
    bool sequence = type_is_pointer(t) && (t->pointee->kind == TYPE_ARRAY || type_has_view_fields(t->pointee));
    bool resizable = sequence && t->pointee->kind == TYPE_RESIZABLE;
    bool named = string_eq(m->name, str("count")) || string_eq(m->name, str("data")) ||
                 (resizable && (string_eq(m->name, str("allocated")) || string_eq(m->name, str("allocator"))));
    if (sequence && named) {
        diag_error(c->diag, m->pos, "'." STR_FMT "' isn't reached through a pointer, '" STR_FMT "'; write .*." STR_FMT,
                   STR_ARG(m->name), STR_ARG(type_name(c->arena, t)), STR_ARG(m->name));
        return nullptr;
    }
    if (s->kind != TYPE_STRUCT) {
        diag_error(c->diag, m->pos, "'." STR_FMT "' needs a struct or a pointer to one, not '" STR_FMT "'",
                   STR_ARG(m->name), STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    if (s->is_tagged) {
        // A name it doesn't have is said as that, not sent to a switch.
        if (!check_layout(c, s)) return nullptr;
        s32 index = tagged_member_index(c, s, m->name, m->pos);
        if (index < 0) return nullptr;
        // Through a pointer, the switch, or the tag test, is on what it
        // points at: `if p == {` would be on the pointer.
        check_late_field(c, s, index);
        if (s->fields[index].type == &type_void) {
            // Its case declares no it: there's nothing to read but whether
            // the union holds it.
            diag_error(c->diag, m->pos,
                       "'" STR_FMT "." STR_FMT "' holds nothing; test it with " STR_FMT "%s == ." STR_FMT,
                       STR_ARG(type_name(c->arena, s)), STR_ARG(m->name), STR_ARG(operand_text(c, m)),
                       s == t ? "" : ".*", STR_ARG(m->name));
            return nullptr;
        }
        diag_error(c->diag, m->pos,
                   "a tagged union's member is read in a switch: if " STR_FMT "%s == { case ." STR_FMT
                   "; ... it ... }",
                   STR_ARG(operand_text(c, m)), s == t ? "" : ".*", STR_ARG(m->name));
        return nullptr;
    }
    if (!check_layout(c, s)) return nullptr;
    Array<s32> path = {};
    Array<s32> other = {};
    s32 found = check_find_member(c, s, m->name, &path, &other);
    if (found != 1) {
        if (found == 2) {
            diag_error(c->diag, m->pos, "'" STR_FMT "' is ambiguous: '" STR_FMT "' or '" STR_FMT "'",
                       STR_ARG(m->name), STR_ARG(member_path_text(c, s, path, {})),
                       STR_ARG(member_path_text(c, s, other, {})));
        } else if (found == 0) {
            diag_error(c->diag, m->pos, "'" STR_FMT "' has no %s '" STR_FMT "'", STR_ARG(type_name(c->arena, s)),
                       s->is_union ? "member" : "field", STR_ARG(m->name));
        }
        array_free(&path);
        array_free(&other);
        return nullptr;
    }
    array_free(&other);
    // Reached through anonymous members or using fields, e becomes the
    // chain of the fields on the way (member_chain), each at the name
    // written, starting and ending where m does (its range, parentheses
    // included); m reaches the last.
    m->operand = member_chain(c, m->operand, &s, path, m->pos, m->start, m->span_end);
    m->index = path[path.count - 1];
    array_free(&path);
    check_late_field(c, s, m->index);
    Type *field = s->fields[m->index].type;
    fold_constant_part(m, field);
    return field;
}

// The value of field `field_type` given by `value`, in a literal: checked,
// and converting to the field's type as an assignment's value would (an
// untyped constant takes the type, .{...} the struct). When that is unknown,
// said already, a .{...} or a .FREE is given none, as check_stray_value does.
static void check_field_value(Checker *c, Ast *value, Type *field_type) {
    if (check_value(c, value) && !check_convert(c, value, field_type)) report_no_conversion(c, value, field_type);
    if (!field_type && value->type && type_waits_for_one(value->type)) value->type = nullptr;
}

// A literal's value that has no field to go to, after that was reported:
// checked for its own mistakes, but it has no type to meet. A .{...} there
// is given none (null, as after an error) and isn't looked into, so
// Vec2.{z = .{nope}} says only that Vec2 has no z: not that the inner
// literal's type isn't known, nor, in a global, that it isn't known while
// compiling. Nor is a member without its enum, .FREE.
static void check_stray_value(Checker *c, Ast *value) {
    Type *t = check_expression(c, value);
    if (t && type_waits_for_one(t)) value->type = nullptr;
}

// The named values of a literal of struct type t, each put where its name
// goes (Ast_Literal.fields), or nowhere (-1) after saying why: a name that
// isn't a field ("'Vec2' has no field 'z'"; a union's, "'Value' has no
// member 'z'"), or is given twice ("field 'x' is given twice"; a union's,
// "member 'i' is given twice"), or a union's second member ("a union's
// literal gives one member; 'i' is given already", spec 3.19; a tagged
// union's, "a tagged union's literal ...", spec 3.20), or a tagged union's
// member that holds nothing ("'Shape.empty' holds nothing; write
// Shape.empty"), each said at the name. A name reached through anonymous
// members (type_find_member), as C's designated initializers reach them,
// goes to the outermost of them: the values whose names go through one
// anonymous member are grouped, in order, into a literal of its type made
// here, untyped, `.{key = k}`, at the first of those names (its range from
// there to its last value's end, though the text there may hold others),
// which takes the member's place in the literal, as if written so.
// Checked in turn, the group puts its own names where they go, the same
// way, so an anonymous union reached by two names is a union given two
// members. A group moves its values away from where they were written,
// which is the order they're evaluated in (spec 5.17): so each value keeps
// that place, among the values the program wrote (Ast_Literal.written),
// the group's own passed on to the groups inside it. A name of an
// anonymous member still under way isn't found, a circle
// (check_member_under_way), as e.x's.
//
// A literal names its struct's own fields, its anonymous members'
// included, never one reached through a using field (spec 3.21): that one
// is "a literal can't name 'position', reached through 'entity'; name
// 'entity', as in Player.{entity = ...}", at the name: the struct's own
// using field the name is reached through is what the literal gives. An
// anonymous member's group has no type to write: "as in .{key = ...}".
//
// A hint's code names the type as the literal wrote it when it wrote a
// module's, J.Player (spec 2.14), which the program can write where it
// can't write Player.
static void place_named_values(Checker *c, Ast_Literal *literal, Type *t) {
    Ast_Type *before = literal->type_expr;
    String type_code = before && before->qualifier.count ? written_type_text(c, before) : type_name(c->arena, t);
    Array<Ast *> values = {};  // the literal's, grouped
    Array<String> names = {};
    Array<Position> positions = {};
    Array<s32> fields = {};
    Array<s32> written = {};
    Array<s32> path = {};
    Array<s32> through = {};  // a name's path through using fields, for its message
    Array<s32> other = {};
    bool grouped = literal->written.count > 0;  // a group, or a literal holding one
    s32 first_field = -1;  // where the first value that went to a field went, and its name
    String first_name = {};
    bool members = t->is_union || t->is_tagged;  // a union's words, "member", not "field"
    for (s64 i = 0; i < literal->values.count; i++) {
        String name = literal->names[i];
        Position at = literal->name_positions[i];
        Ast *value = literal->values[i];
        s32 place = literal->written.count ? literal->written[i] : (s32)i;
        type_find_member(t, name, &path);
        bool given_before = false;
        for (s64 j = 0; j < i; j++) given_before |= string_eq(literal->names[j], name);
        s32 field = -1;
        if (!path.count) {
            s32 reached = check_find_member(c, t, name, &through, &other);
            if (reached == -1) {
                // Said: a circle, or a layout found wrong.
            } else if (reached > 0) {
                // Reached through a using field (spec 3.21), which the
                // literal names instead: the first named field on the way.
                // Only anonymous members come before it, so each field's
                // type is the struct the next index is in.
                String outer = {};
                Type *in = t;
                for (s64 k = 0; k < through.count && !outer.count; k++) {
                    outer = in->fields[through[k]].name;
                    in = in->fields[through[k]].type;
                }
                String type = t->decl && !t->decl->name.count ? String{} : type_code;
                diag_error(c->diag, at,
                           "a literal can't name '" STR_FMT "', reached through '" STR_FMT "'; name '" STR_FMT
                           "', as in " STR_FMT ".{" STR_FMT " = ...}",
                           STR_ARG(name), STR_ARG(outer), STR_ARG(outer), STR_ARG(type), STR_ARG(outer));
            } else {
                // One a using field of unknown type may have (-2) too: a
                // literal couldn't name it either (spec 3.21).
                diag_error(c->diag, at, "'" STR_FMT "' has no %s '" STR_FMT "'", STR_ARG(type_name(c->arena, t)),
                           members ? "member" : "field", STR_ARG(name));
            }
        } else if (given_before) {
            diag_error(c->diag, at, "%s '" STR_FMT "' is given twice", members ? "member" : "field", STR_ARG(name));
        } else if (members && first_field >= 0 && path[0] != first_field) {
            diag_error(c->diag, at, "a %sunion's literal gives one member; '" STR_FMT "' is given already",
                       t->is_tagged ? "tagged " : "", STR_ARG(first_name));
        } else if (t->is_tagged && t->fields[path[0]].type == &type_void) {
            diag_error(c->diag, at, "'" STR_FMT "." STR_FMT "' holds nothing; write " STR_FMT "." STR_FMT,
                       STR_ARG(type_code), STR_ARG(name), STR_ARG(type_code), STR_ARG(name));
        } else {
            field = path[0];
        }
        if (field >= 0 && first_field < 0) {
            first_field = field;
            first_name = name;
        }
        bool through_anonymous = field >= 0 && path.count > 1;
        // A value for a field of an anonymous member joins the member's
        // group, made by the first of them.
        Ast_Literal *group = nullptr;
        for (s64 j = 0; j < values.count && through_anonymous && !group; j++) {
            if (fields[j] == field) group = (Ast_Literal *)values[j];
        }
        if (!group && through_anonymous) {
            group = ast_new<Ast_Literal>(c->arena, AST_LITERAL, at);
            array_add(&values, (Ast *)group);
            array_add(&names, String{});
            array_add(&positions, at);
            array_add(&fields, field);
            array_add(&written, -1);
            grouped = true;
        }
        if (group) {
            array_add(&group->names, name);
            array_add(&group->name_positions, at);
            array_add(&group->values, value);
            array_add(&group->written, place);
            // Its range: from its first name to its last value.
            group->span_end = value->span_end;
            continue;
        }
        array_add(&values, value);
        array_add(&names, name);
        array_add(&positions, at);
        array_add(&fields, field);
        array_add(&written, place);
    }
    array_free(&path);
    array_free(&through);
    array_free(&other);
    array_free(&literal->values);
    array_free(&literal->names);
    array_free(&literal->name_positions);
    array_free(&literal->fields);
    array_free(&literal->written);
    if (!grouped) array_free(&written);
    literal->values = values;
    literal->names = names;
    literal->name_positions = positions;
    literal->fields = fields;
    literal->written = written;
}

// The values of a literal of struct type t (its type written, T.{...}, or
// met, .{...}), each meeting the field it goes to (Ast_Literal.fields). In
// order, there may be fewer than the fields, never more: "'Vec2' has 2
// fields, but this literal gives 3", at the literal (a field declared twice
// may be given two, the second going nowhere: which is meant isn't known, and
// its mistake was said where it's declared); and a union's literal names its
// member (spec 3.19): one in order is "a union's literal names its one member,
// as in Value.{f = 1.5}", at the literal, whose values then go nowhere. By
// name, as place_named_values puts them. The fields not given are zeroed
// (lowering): Value.{} is a union's zero. After any of these, a value with no
// field to go to is still checked for its own mistakes (check_stray_value). A
// late field's type is made before its value meets it, if it isn't yet
// (check_late_field).
//
// A tagged union's literal (spec 3.20) gives exactly one member, by name,
// which it holds: Shape.{circle = c}. In order, and with no value at all,
// it's "a tagged union's literal names its one member, as in Shape.{circle
// = c}", at the literal: there is no tagged union's literal with no member,
// Shape.{} (a zeroed one holds its first member, but says so nowhere). Its
// member's index is its tag (Ast_Literal.tag), and its fields {index}.
static void check_literal_values(Checker *c, Ast_Literal *literal, Type *t) {
    if (!check_layout(c, t)) return;  // its fields aren't known: said already
    literal->fields.count = 0;
    if (!literal->names.count) {
        // The second field of a name isn't kept (checker.cpp's lay_out, its
        // Ast_Field.index -1): more values than the fields kept are in the
        // order the fields were written.
        s64 written = t->decl ? t->decl->fields.count : t->fields.count;
        bool as_written = written > t->fields.count && literal->values.count > t->fields.count;
        s64 n = as_written ? written : t->fields.count;
        bool fits = true;
        if (t->is_tagged) {
            ast_error(c->diag, literal,
                      "a tagged union's literal names its one member, as in Shape.{circle = c}");
            fits = false;
        } else if (t->is_union && literal->values.count) {
            ast_error(c->diag, literal, "a union's literal names its one member, as in Value.{f = 1.5}");
            fits = false;
        } else if (literal->values.count > n) {
            ast_error(c->diag, literal, "'" STR_FMT "' has %lld field%s, but this literal gives %lld",
                      STR_ARG(type_name(c->arena, t)), (long long)n, n == 1 ? "" : "s",
                      (long long)literal->values.count);
            fits = false;
        }
        for (s64 i = 0; i < literal->values.count; i++) {
            array_add(&literal->fields, !fits ? -1 : as_written ? t->decl->fields[i]->index : (s32)i);
        }
    } else {
        place_named_values(c, literal, t);
    }
    for (s64 i = 0; i < literal->values.count; i++) {
        s32 field = literal->fields[i];
        if (field >= 0 && t->is_tagged) literal->tag = field;
        if (field < 0) {
            check_stray_value(c, literal->values[i]);
            continue;
        }
        check_late_field(c, t, field);
        check_field_value(c, literal->values[i], t->fields[field].type);
    }
}

// The values of an array literal whose element type is `element`: each
// converts to it, as a struct literal's to its field's type.
static void check_element_values(Checker *c, Ast_Literal *literal, Type *element) {
    for (s64 i = 0; i < literal->values.count; i++) check_field_value(c, literal->values[i], element);
}

// A struct literal. With its type written, T.{...}, T must be a struct ("a
// '.{' literal needs a struct type, not 'int'"), and the values are checked
// against its fields here. Without, .{...} has type_untyped_literal until it
// meets a type, which checks its values then (check_convert), or meets none
// (check_default_type). An array literal, T.[...], is a [N]T of its N
// values, each converting to T; .[...] meets its type as .{...} does.
//
// A type that fails takes the values with it: they're never checked. But
// in a generic's shadow, where Box(T) fails as T has no type there, each
// value is checked for itself (check_stray_value), so an editor links what
// in them doesn't depend on T (names.h); what's said is withdrawn with the
// rest of the shadow's.
static Type *check_literal(Checker *c, Ast_Literal *literal) {
    if (!literal->type_expr) return &type_untyped_literal;
    Type *t = resolve_type(c, literal->type_expr);
    if (!t && in_shadow(c)) {
        for (s64 i = 0; i < literal->values.count; i++) check_stray_value(c, literal->values[i]);
    }
    if (!t) return nullptr;
    if (literal->is_array) {
        Type *array = check_array_type(c, t, (u64)literal->values.count, literal->start, literal->span_end);
        if (array) check_element_values(c, literal, t);
        return array;
    }
    if (t->kind != TYPE_STRUCT) {
        ast_error(c->diag, literal, "a '.{' literal needs a struct type, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, t)));
        return nullptr;
    }
    check_literal_values(c, literal, t);
    return t;
}

// A spread, ..e, where nothing takes it (spec 5.10): only a call's last
// argument can be one, for a '..T' parameter, and a call's arguments are
// check_call's, which takes or refuses each spread among them itself. So
// this is a spread anywhere else, refused at its '..': a variable's value,
// an operand, a part of an argument (f(-..xs)). Its operand is still
// checked, for mistakes of its own. It has no type, so nothing more is said
// about it.
static Type *check_spread(Checker *c, Ast_Spread *spread) {
    refuse_spread(c, spread);
    check_value(c, spread->operand);
    return nullptr;
}

Type *check_expression(Checker *c, Ast *e) {
    Type *t = nullptr;
    name_module_member(c, e);  // J.x is a name, the module's: checked as one
    switch (e->kind) {
    case AST_INT: t = check_int((Ast_Int *)e); break;
    case AST_FLOAT: t = check_float((Ast_Float *)e); break;
    case AST_STRING: t = &type_string; break;
    case AST_BOOL:
        e->is_constant = true;
        e->constant = ((Ast_Bool *)e)->value;
        t = &type_bool;
        break;
    case AST_NAME: t = check_name(c, (Ast_Name *)e); break;
    case AST_CALL: t = check_call(c, (Ast_Call *)e); break;
    case AST_UNARY: t = check_unary(c, (Ast_Unary *)e); break;
    case AST_BINARY: t = check_binary(c, (Ast_Binary *)e); break;
    case AST_CAST: t = check_cast(c, (Ast_Cast *)e); break;
    case AST_NULL:
        // The null pointer, the constant 0, of the type it meets.
        e->is_constant = true;
        e->constant = 0;
        t = &type_null;
        break;
    case AST_DEREF: t = check_deref(c, (Ast_Deref *)e); break;
    case AST_SIZE_OF: t = check_size_of(c, (Ast_Size_Of *)e); break;
    case AST_TYPE_INFO: t = check_type_info(c, (Ast_Type_Info *)e); break;
    case AST_CONTEXT: t = check_context(c, e); break;
    case AST_CALLER_LOCATION: t = check_caller_location(c, e); break;
    case AST_MEMBER: t = check_member(c, (Ast_Member *)e); break;
    case AST_LITERAL: t = check_literal(c, (Ast_Literal *)e); break;
    case AST_INDEX: t = check_index(c, (Ast_Index *)e); break;
    case AST_RUN: t = check_run(c, (Ast_Run *)e); break;
    case AST_SPREAD: t = check_spread(c, (Ast_Spread *)e); break;
    case AST_DOT_NAME: t = &type_untyped_member; break;  // check_convert gives it its enum
    case AST_TYPE_VALUE: t = refuse_type_value(c, (Ast_Type_Value *)e); break;
    // A broken declaration's or switch case's value (Ast_Error), its
    // syntax error said: with no type, whatever uses what it declared says
    // nothing more, nor a switch of the values no case covers.
    case AST_ERROR: t = nullptr; break;
    default: RIG_ASSERT(!"not an expression");
    }
    e->type = t;
    return t;
}
