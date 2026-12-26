// checker.cpp: declarations, statements and scopes (see checker.h for the
// rules). Expressions are check_expr.cpp's.

#include "check.h"

static Ast *find_name(Checker *c, String name, Position at);
static bool may_be_alias(Checker *c, Ast_Const *constant);
static bool may_call_instance(Checker *c, Ast *value);
static bool written_as_top_level_type(Checker *c, Ast *value);
static Ast *find_qualified(Checker *c, Ast_Type *written);
static Type *resolve_struct(Checker *c, Ast_Struct *s);
static bool resolve_enum(Checker *c, Ast_Enum *e);
static void check_enum_type(Checker *c, Ast_Enum *e);

Type *check_array_type(Checker *c, Type *element, u64 count, Position at, Position end) {
    // An array's size is its element's times its count, so a struct's
    // layout is needed first: a literal's element type, from a view's
    // ([]S), may name a struct whose turn hasn't come (check_layout), or an
    // enum whose integer type isn't known yet.
    if (element->kind == TYPE_STRUCT && !check_layout(c, element)) return nullptr;
    if (element->kind == TYPE_ENUM) check_enum_type(c, element->enum_decl);
    // Dividing, so the check can't overflow itself: count * size could.
    bool too_big = count > (u64)INT64_MAX || (element->size && (s64)count > TYPE_MAX_SIZE / element->size);
    if (too_big) {
        diag_error_range(c->diag, at, end, "'[%llu]" STR_FMT "' is too big", (unsigned long long)count,
                         STR_ARG(type_name(c->arena, element)));
        return nullptr;
    }
    return type_array_of(element, (s64)count);
}

// N in [N]T (spec 6.5): an integer known while compiling, from 0 up. True,
// with its value in *out (by its type's sign: a u64 may be above s64's
// range, which check_array_type finds too big); otherwise false after
// saying what it is instead, at it:
// - not an integer: "an array's count must be an integer, not 'float32'"
//   (an untyped constant named by the type it would take);
// - not known while compiling: "an array's count must be known while
//   compiling" (a variable, a call), unless it needs a #run or a size with
//   no value, whose mistake was said (has_failed_run);
// - below 0: "an array's count can't be negative (-1)".
// An untyped constant becomes an int, as one that meets no type does. In a
// #c_call body it needs no context, as a local constant's value doesn't
// (check_const).
static bool check_array_count(Checker *c, Ast *count, u64 *out) {
    bool outer_contextless = c->contextless;
    c->contextless = false;
    Type *checked = check_operand(c, count);
    c->contextless = outer_contextless;
    if (!checked) return false;
    check_default_type(c, count);
    Type *t = count->type;
    if (!t) return false;  // an untyped float too large for a float32, reported
    if (t->kind != TYPE_INTEGER) {
        ast_error(c->diag, count, "an array's count must be an integer, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, t)));
        return false;
    }
    if (!count->is_constant) {
        if (!has_failed_run(count)) ast_error(c->diag, count, "an array's count must be known while compiling");
        return false;
    }
    if (t->is_signed && (s64)count->constant < 0) {
        ast_error(c->diag, count, "an array's count can't be negative (%lld)", (long long)count->constant);
        return false;
    }
    *out = count->constant;
    return true;
}

// N of the written array type `written`, checked the first time it's
// needed (check_array_count) and kept: a struct's field may need it for the
// struct's layout before the field's type is made (lay_out), and its
// mistakes are said once.
static bool array_count(Checker *c, Ast_Type *written, u64 *out) {
    if (!written->count_checked) {
        written->count_checked = true;
        written->count_fine = check_array_count(c, written->count, &written->count_value);
    }
    *out = written->count_value;
    return written->count_fine;
}

static Type *resolve_written(Checker *c, Ast_Type *written, bool behind_pointer);

// T in [N]T, []T or [..]T: any type but void, which has no values to hold
// ("'void' is only a pointer's target, as in *void", at it).
static Type *resolve_element(Checker *c, Ast_Type *written, bool behind_pointer) {
    Type *t = resolve_written(c, written, behind_pointer);
    if (t == &type_void) {
        diag_error(c->diag, written->pos, "'void' is only a pointer's target, as in *void");
        return nullptr;
    }
    return t;
}

// The type of a '..T' parameter whose T is written `element` (spec 7.2):
// []T, T resolved as a view's element is (behind a pointer, so a struct
// named there needs no layout yet, and never void); null when T is an
// error, reported.
static Type *resolve_variadic(Checker *c, Ast_Type *element) {
    if (!element) return nullptr;
    Type *t = resolve_element(c, element, true);
    return t ? type_view_of(t) : nullptr;
}

// A '..T' parameter, of type `view` (its []T), that `who` ("a foreign
// procedure", "a #c_call procedure", "a #compiler procedure") can't take,
// refused at its '..' with T named in its ..T form (the type_name of the
// view's element) and `why` after it: "a #c_call procedure can't take
// '..int'" (issue #150).
static void report_variadic_refused(Checker *c, Type *view, Position dots, const char *who, const char *why) {
    diag_error(c->diag, dots, "%s can't take '.." STR_FMT "'%s", who, STR_ARG(type_name(c->arena, view->element)),
               why);
}

// Whether struct t's layout is worked out, so its size is there to read,
// though a mistake may hide part of it (check_size_known): false while it's
// under way or its turn hasn't come, and for one whose layout failed
// (said), which has no size.
static bool layout_known(Type *t) {
    Ast_Struct *s = t->decl;
    return !s || (s->resolve == RESOLVE_DONE && s->declared == t);
}

// Struct t, laid out, as check_c_part's part: refused when it's of size 0
// (a struct with no fields, or only empty structs, or a union with no
// members), which C has no way to pass: standard C has no empty struct.
// MSVC's C refuses one, and clang's for Windows makes it 4 bytes, passed
// as an i32, where Rig's is 0 (spec 3.9); GCC's and clang's extension on
// Linux makes it 0, passed as nothing. Refused on both, a program means
// the same on each: "a foreign procedure can't take 'Empty', a struct of
// size 0, which C has no way to pass" ("... can't return 'Empty', ... no
// way to return"). So is one that holds one, at any depth, among other
// fields (Type.empty_inside), whose layout is then not C's on Windows,
// where clang gives the empty one 4 bytes: "a foreign procedure can't take
// 'Holds': it holds 'Empty', a struct of size 0, which C has no way to
// pass", or "... it holds an anonymous union of size 0, ..." for an
// anonymous member, which has no name. One whose size isn't known isn't of
// size 0 (type_is_empty). True when t is refused.
static bool refuse_empty_c_part(Checker *c, Type *t, Position at, const char *who, bool result) {
    const char *verb = result ? "return" : "take";
    const char *pass = result ? "return" : "pass";
    if (type_is_empty(t)) {
        diag_error(c->diag, at, "%s can't %s '" STR_FMT "', a %s of size 0, which C has no way to %s", who, verb,
                   STR_ARG(type_name(c->arena, t)), t->is_union ? "union" : "struct", pass);
        return true;
    }
    Type *inside = t->empty_inside;
    if (!inside) return false;
    const char *kind = inside->is_union ? "union" : "struct";
    String held = inside->name.count
                      ? string_printf(c->arena, "'" STR_FMT "', a %s", STR_ARG(type_name(c->arena, inside)), kind)
                      : string_printf(c->arena, "an anonymous %s", kind);
    diag_error(c->diag, at, "%s can't %s '" STR_FMT "': it holds " STR_FMT " of size 0, which C has no way to %s",
               who, verb, STR_ARG(type_name(c->arena, t)), STR_ARG(held), pass);
    return true;
}

bool check_c_sizes(Checker *c, bool finish) {
    bool fine = true;
    s64 kept = 0;
    for (s64 i = 0; i < c->unsized_c_parts.count; i++) {
        Unsized_C_Part part = c->unsized_c_parts[i];
        if (finish) check_layout(c, part.type);
        if (!finish && !layout_known(part.type)) {
            c->unsized_c_parts[kept++] = part;
            continue;
        }
        if (layout_known(part.type) && refuse_empty_c_part(c, part.type, part.at, part.who, part.result)) {
            fine = false;
        }
    }
    c->unsized_c_parts.count = kept;
    return fine;
}

// A parameter's or, with `result`, a result's type t, at `at`, of `who`, "a
// foreign procedure" or "a #c_call procedure", which C calls or is called by
// (spec 7.6): what C can't take is reported.
// - A struct, a union or a tagged union passes, by value, as the C struct
//   or union of its layout (issue #236, spec 7.6), which lowering passes as
//   C does on each platform (c_abi.h); so does a pointer to one, a C
//   pointer to it. But not one of size 0, nor one holding one at any depth
//   (refuse_empty_c_part): C has no empty struct to pass. A struct named
//   before its layout is known, in a #c_call type (`visit: (n: Node) ->
//   int #c_call;` in Node), passes as well, and is sized once it's laid
//   out (check_c_sizes).
// - An array, a view, a resizable array or a string, at the top level (a
//   field of a struct passed by value is C's struct of its layout): C has
//   no views nor resizable arrays (spec 3.17), and takes an array as a
//   pointer to its first element: "a foreign procedure can't take a
//   '[3]int'; pass its .data" (or a view's or a resizable array's .data,
//   with its count if C needs it), and returns none: "... can't return a
//   '[2]int'". A C string is a pointer to bytes ending with a zero, which
//   a literal converts to, but another string's bytes needn't end with
//   one: "a foreign procedure can't take a 'string'; pass its .data, which
//   may not end with a zero, or a literal".
// - A procedure value that isn't #c_call: a Rig procedure, which C would
//   call as it calls its own, but which may come to expect more (#84's
//   context): "a foreign procedure can't take a '(int) -> int', which isn't
//   #c_call; C can call a '(int) -> int #c_call'". One whose last parameter
//   is a '..T' (issue #150) has no #c_call kind to suggest, a #c_call
//   procedure taking none: "a foreign procedure can't take a '(int, ..int)
//   -> int': C can't pass the view a '..' parameter takes".
static void check_c_part(Checker *c, Type *t, Position at, const char *who, bool result) {
    if (!t) return;  // its own mistake, reported
    const char *verb = result ? "return" : "take";
    if (t->kind == TYPE_PROC && t->is_variadic) {
        diag_error(c->diag, at, "%s can't %s a '" STR_FMT "': C can't pass the view a '..' parameter takes", who, verb,
                   STR_ARG(type_name(c->arena, t)));
        return;
    }
    if (t->kind == TYPE_PROC && !t->is_c_call) {
        Type *marked = type_proc_of(t->params, t->param_count, t->results, t->result_count, true, false);
        diag_error(c->diag, at, "%s can't %s a '" STR_FMT "', which isn't #c_call; C can call a '" STR_FMT "'", who,
                   verb, STR_ARG(type_name(c->arena, t)), STR_ARG(type_name(c->arena, marked)));
        return;
    }
    if (t->kind == TYPE_STRUCT) {
        if (layout_known(t)) {
            refuse_empty_c_part(c, t, at, who, result);
        } else if (t->decl->resolve != RESOLVE_DONE) {
            array_add(&c->unsized_c_parts, {t, at, who, result});
        }
        return;
    }
    if (!type_is_aggregate(t)) return;
    const char *hint = result                   ? ""
                       : t->kind == TYPE_STRING ? "; pass its .data, which may not end with a zero, or a literal"
                                                : "; pass its .data";
    diag_error(c->diag, at, "%s can't %s a '" STR_FMT "'%s", who, verb, STR_ARG(type_name(c->arena, t)), hint);
}

// A written procedure type, (params) -> results, its parts resolved in
// order: each is one a value can have, void none. A procedure value is an
// address, so they lie behind it, as a pointer's target does: a struct
// among them is named before its layout is known (behind_pointer). A last
// parameter written ..T is a []T (resolve_variadic), and the type is
// marked variadic (spec 3.15). Null when any part is an error, reported. A
// #c_call type's parts are what C takes (check_c_part), one result at most,
// as a #c_call procedure's are (check_signature); and, as a #c_call
// procedure, it takes no ..T, C passing no view: "a #c_call procedure
// can't take '..int'", at the '..', the type then having none.
static Type *resolve_proc_type(Checker *c, Ast_Type *written) {
    Array<Type *> parts = {};
    bool fine = true;
    s64 n = written->params.count;
    for (s64 i = 0; i < n + written->results.count; i++) {
        Ast_Type *part = i < n ? written->params[i] : written->results[i - n];
        bool dots = written->is_variadic && i == n - 1;
        Type *t = dots ? resolve_variadic(c, part) : resolve_element(c, part, true);
        fine = fine && t;
        array_add(&parts, t);
    }
    if (written->is_c_call) {
        for (s64 i = 0; i < parts.count; i++) {
            Ast_Type *part = i < n ? written->params[i] : written->results[i - n];
            if (written->is_variadic && i == n - 1) {
                if (parts[i]) report_variadic_refused(c, parts[i], written->dots, "a #c_call procedure", "");
                fine = false;
            } else {
                check_c_part(c, parts[i], part->pos, "a #c_call procedure", i >= n);
            }
        }
        if (written->results.count > 1) {
            diag_error(c->diag, written->results[1]->pos, "a #c_call procedure can return at most one value");
        }
    }
    Type *t = fine ? type_proc_of(parts.data, n, parts.data + n, written->results.count, written->is_c_call,
                                  written->is_variadic)
                   : nullptr;
    array_free(&parts);
    return t;
}

// A written type. A name is a built-in type, or a struct's, whose layout is
// worked out here if it isn't yet (resolve_struct), or an enum's, whose
// integer type is worked out here too (check_enum_type), but its members'
// values only where they're needed (resolve_enum). Any other name
// declared where the type is written isn't a type ("'foo' is not a type",
// a module's as written, "'J.count' is not a type", name_as_written):
// a constant's is taken back at the end of check(), or as a #run's exit()
// ends the process inside it (withdraw_at_exit), when the constant's own
// declaration said a mistake and left it with no type, which it would only
// repeat. A "'Y' is not a type" said there of a constant that has a type,
// `X :: cast(Y) 1;` with `Y :: 5;`, is X's own mistake; one said of a
// constant with no type isn't, nor is a mistake in another declaration X's
// value names, `X :: K + 1;` with `K :: 1 + "a";`. That's decided then,
// not at the use, which may come before the constant is worked out, so a
// use before the declaration and one after it get the same answer
// (withdraw_repeated_not_a_type). So is an alias's of what is no type taken
// back, when an earlier use says it (follow_alias). A name declared nowhere
// is "unknown type 'foo'", unless a #load or a top-level #if's condition
// failed, or a block comment is never closed: the missing file, the
// branches never decided or the comment may declare it
// (Checker.lost_a_file). A decider says instead, of a name a top-level #if's
// branch declares, "'foo' is declared in a top-level #if, so it can't decide
// another top-level #if" (check_in_a_branch). A broken entry's name may
// have been anything, so nothing is said about it. A struct found
// to contain itself has no type: its uses say nothing more. A generic
// struct's name alone is no type (spec 3.23): "'Map' is generic; write its
// arguments, as in Map(K, V)". An instance of one, Map(string, int), is
// the instance's struct (check_generic.cpp's check_written_instance), laid
// out here as a struct's name's is. In an instance of a generic procedure,
// a type parameter's name is the type it's bound to (spec 7.11, Ast_Alias),
// and a type alias's name is the type it names, wherever (spec 3.22); one
// that failed, its mistake said, says nothing more where it's used. Type,
// the type of types (spec 5.20), is written nowhere it resolves (a $T: Type
// parameter's type never is, check_generic.cpp's takes_a_type): "'Type'
// only names types while compiling; a *Type_Info describes one at run time".
//
// behind_pointer: the type is what a pointer points at, or a view's or a
// resizable array's elements, which lie elsewhere: a struct or an enum named
// right there needs only its Type, not its layout or its integer type, which
// isn't worked out here. An array's Type holds its size, so it needs its
// elements' layout, behind a pointer too: *[2]Node lays Node out. (A
// struct's own fields never need that while it's laid out: one holding a
// pointer or a view has its type made later, lay_out.)
static Type *resolve_type_name(Checker *c, Ast_Type *written, bool behind_pointer);

static Type *resolve_written_inner(Checker *c, Ast_Type *written, bool behind_pointer) {
    switch (written->kind) {
    case AST_TYPE_POINTER: {
        // *void is a pointer to anything, so void is fine here.
        Type *pointee = resolve_written(c, written->pointee, true);
        return pointee ? type_pointer_to(pointee) : nullptr;
    }
    case AST_TYPE_VIEW: {
        Type *element = resolve_element(c, written->element, true);
        return element ? type_view_of(element) : nullptr;
    }
    case AST_TYPE_RESIZABLE: {
        // A resizable array's elements lie elsewhere, as a view's do (spec
        // 3.17). Its allocator field is Preload's Allocator, which the
        // program has only with Preload's Resizable_Array (declare_top_level).
        Type *element = resolve_element(c, written->element, true);
        if (!element) return nullptr;
        if (!c->file->resizable_array_type) {
            diag_error(c->diag, written->pos,
                       "a resizable array needs Preload's 'Resizable_Array', which the program doesn't have");
            return nullptr;
        }
        return type_resizable_of(element);
    }
    case AST_TYPE_ARRAY: {
        // The count's mistakes first, then the element type's: source order.
        u64 count = 0;
        bool counted = array_count(c, written, &count);
        Type *element = resolve_element(c, written->element, false);
        if (!counted || !element) return nullptr;
        return check_array_type(c, element, count, written->pos, {});
    }
    case AST_TYPE_PROC: return resolve_proc_type(c, written);
    case AST_TYPE_INSTANCE: {
        Type *t = check_written_instance(c, written);
        if (!t) return nullptr;
        Ast_Struct *s = t->decl;
        if (behind_pointer && s->resolve != RESOLVE_DONE) return s->declared;
        return resolve_struct(c, s);
    }
    default: return resolve_type_name(c, written, behind_pointer);
    }
}

// resolve_written_inner, the type kept on the written type for an editor
// (Ast_Type.resolved): not in its Ast.type, which a result's written type
// holds for lowering (resolve_signature). A resolution that fails, its
// mistake said, leaves what an earlier one found. An enum's integer type is
// worked out here, where a struct's layout would be, whatever names the
// enum: its own name, a module's, an alias or a type parameter.
static Type *resolve_written(Checker *c, Ast_Type *written, bool behind_pointer) {
    Type *t = resolve_written_inner(c, written, behind_pointer);
    if (t && t->kind == TYPE_ENUM && !behind_pointer) check_enum_type(c, t->enum_decl);
    if (t) written->resolved = t;
    return t;
}

static Type *resolve_declared_type(Checker *c, Ast_Type *written, Ast *decl, bool behind_pointer);

// Written type `written`'s qualifier, J in J.Value, at its place, which
// `found` is what it names, a named import's or not: when it names none,
// "unknown identifier 'J'" (nothing when two imports have it, said already,
// or a decider's branch declares it, said there, or a file was lost: it may
// have declared it, as for any name); when it names something else, "'v'
// isn't a named import, so 'v.Value' names no type"; nothing for a broken
// entry, its syntax error said already.
static void report_not_a_named_import(Checker *c, Ast_Type *written, Ast *found) {
    String qualifier = written->qualifier;
    Position at = written->qualifier_pos;
    if (!found) {
        if (check_said_ambiguous(c, at)) return;
        if (c->deciding && check_in_a_branch(c, qualifier, at)) return;
        if (!c->lost_a_file) diag_error(c->diag, at, "unknown identifier '" STR_FMT "'", STR_ARG(qualifier));
        return;
    }
    if (found->kind == AST_PROC && ((Ast_Proc *)found)->is_broken) return;
    diag_error(c->diag, at, "'" STR_FMT "' isn't a named import, so '" STR_FMT "." STR_FMT "' names no type",
               STR_ARG(qualifier), STR_ARG(qualifier), STR_ARG(written->name));
}

// A module's type, J.Value (spec 2.14), as resolve_type_name says of a
// name: J must name a named import (report_not_a_named_import), and Value
// one of its module's public declarations ("'Value' isn't one of json's
// public names", report_not_public), a type. A built-in type's name is no
// module's: J.int is no public name of J's either.
static Type *resolve_qualified_name(Checker *c, Ast_Type *written, bool behind_pointer) {
    Ast *found = find_name(c, written->qualifier, written->qualifier_pos);
    if (!found || found->kind != AST_LOAD) {
        report_not_a_named_import(c, written, found);
        return nullptr;
    }
    Ast_Load *module = (Ast_Load *)found;
    written->qualifier_decl = module;  // for an editor (Ast_Type.qualifier_decl)
    Ast *decl = check_module_name(c, module, written->name, true);
    if (!decl) {
        report_not_public(c, module, written->name, written->pos);
        return nullptr;
    }
    return resolve_declared_type(c, written, decl, behind_pointer);
}

// The type a written name means, as resolve_written says of one; an
// instance's name too, for what it says of a name that is no generic
// struct's (check_generic.cpp's check_written_instance).
static Type *resolve_type_name(Checker *c, Ast_Type *written, bool behind_pointer) {
    // A module's type, J.Value (spec 2.14), is its module's public one; a
    // built-in type is no module's.
    if (written->qualifier.count) return resolve_qualified_name(c, written, behind_pointer);
    Type *t = type_from_name(written->name);
    if (t == &type_type) {
        // Type is the type of types while compiling (spec 5.20): no
        // value of it exists at run time, so nothing is written of it.
        diag_error(c->diag, written->pos,
                   "'Type' only names types while compiling; a *Type_Info describes one at run time");
        return nullptr;
    }
    if (t) return t;
    Ast *decl = find_name(c, written->name, written->pos);
    if (decl) return resolve_declared_type(c, written, decl, behind_pointer);
    // Two imports' type of the name, said already: it means neither.
    if (check_said_ambiguous(c, written->pos)) return nullptr;
    // In a decider, a struct a top-level #if's branch declares is no
    // unknown type, but one no condition may use.
    if (c->deciding && check_in_a_branch(c, written->name, written->pos)) return nullptr;
    if (!c->lost_a_file) diag_error(c->diag, written->pos, "unknown type '" STR_FMT "'", STR_ARG(written->name));
    return nullptr;
}

// The type declaration `decl`, found for written type name `written`,
// means, as resolve_type_name says of what it finds: a struct laid out, or
// not behind a pointer; an enum; an alias's type. Null after saying why it
// means none: a generic struct's name alone, a named import's ("'J' is a
// module, not a type; name one of its declarations, as in J.name"), a
// library's (report_library_named), anything else that is no type; or with
// nothing more said, for one whose own mistake was said.
static Type *resolve_declared_type(Checker *c, Ast_Type *written, Ast *decl, bool behind_pointer) {
    written->decl = decl;  // for an editor, whatever it means (Ast_Type.decl)
    if (decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_generic) {
        report_generic_struct(c, (Ast_Struct *)decl, written->pos, written->qualifier);
    } else if (decl->kind == AST_LOAD) {
        report_module_as_value(c, (Ast_Load *)decl, written->pos, {}, true);
    } else if (decl->kind == AST_LIBRARY) {
        report_library_named(c, (Ast_Library *)decl, written->pos, written->qualifier);
    } else if (decl->kind == AST_STRUCT) {
        Ast_Struct *s = (Ast_Struct *)decl;
        if (behind_pointer && s->resolve != RESOLVE_DONE) return s->declared;
        return resolve_struct(c, s);
    } else if (decl->kind == AST_ENUM) {
        return ((Ast_Enum *)decl)->declared;
    } else if (decl->kind == AST_ALIAS) {
        // An instance's type parameter (spec 7.11), or a type alias (spec
        // 3.22): the type it's bound to, a struct's laid out where the
        // struct's name would be. One that lost its type (made again,
        // made_again) is null, said.
        Type *bound = ((Ast_Alias *)decl)->aliased;
        if (bound && !behind_pointer && bound->kind == TYPE_STRUCT && bound->decl &&
            bound->decl->resolve != RESOLVE_DONE) {
            return resolve_struct(c, bound->decl);
        }
        return bound;
    } else if (decl->kind == AST_CONST && !decl->type && ((Ast_Const *)decl)->value &&
               written_as_top_level_type(c, ((Ast_Const *)decl)->value) &&
               may_call_instance(c, ((Ast_Const *)decl)->value) &&
               (((Ast_Const *)decl)->resolve != RESOLVE_NOT_YET || may_be_alias(c, (Ast_Const *)decl))) {
        // A constant whose value is written as a type may be, but which has
        // no type, had its own mistake said (`V :: []Nope;`, `P ::
        // Pair(int, Nope);`, or an unknown callee's, `K :: nope(1);`), or
        // is in the circle being said (`S :: *S;`, resolve_global), or
        // couldn't be worked out, nested too deeply, said: its uses say
        // nothing more. One find_name left as it is, which is no alias
        // (may_be_alias, `K :: g;` with g a variable), is no type, as is a
        // call of anything but a generic struct, `K :: f(1);` with f a
        // procedure (may_call_instance), whether worked out yet or not: the
        // branch below says so, and records the note, which check()
        // withdraws at its end when the constant has no type and its own
        // declaration said a mistake (withdraw_repeated_not_a_type). So
        // says a parameter's with no type, $T: Typo's or a refused one's,
        // in its generic's shadow, a constant with no value
        // (check_generic.cpp's check_shadow), whose messages are all
        // withdrawn.
    } else if (decl->kind == AST_VAR && decl->type == &type_type && !c->modify) {
        // The same variable outside the block's own code: in a #run's
        // operand in the block (check_run.cpp's check_run sets Checker.modify
        // aside), which runs before the block does, while the variable is
        // one of the block's locals, which doesn't exist yet. Said as the
        // #run says a local in it (check_run.cpp's uses_no_locals).
        diag_error(c->diag, written->pos,
                   "#run can't use '" STR_FMT "': it's a local, which doesn't exist while compiling",
                   STR_ARG(written->name));
    } else if (decl->kind == AST_VAR && decl->type == &type_type) {
        // A #modify block's variable of type Type (spec 7.12) holds a type
        // only when the block runs: no type is written of it while
        // compiling, but its description can be read then.
        diag_error(c->diag, written->pos,
                   "'" STR_FMT "' is a variable of type 'Type', not a type; type_info(" STR_FMT
                   ") describes it, as in type_info(" STR_FMT ").size",
                   STR_ARG(written->name), STR_ARG(written->name), STR_ARG(written->name));
    } else if (decl->kind == AST_VAR && (((Ast_Var *)decl)->is_guess || ((Ast_Var *)decl)->is_mistyped) &&
               !decl->type) {
        // A name only guessed, of no type, which may have been a type's
        // (`struct P { int a; };` in a body): its statement's error was
        // said. Or a #modify block's variable of a mistyped parameter: the
        // parameter's was.
    } else if (decl->kind != AST_PROC || !((Ast_Proc *)decl)->is_broken) {
        // A module's as written, "'J.count' is not a type".
        diag_error(c->diag, written->pos, "'" STR_FMT "' is not a type",
                   STR_ARG(name_as_written(c, written->qualifier, written->name)));
        // A constant's is recorded: whether its own declaration fails is
        // known only once it's worked out, maybe later, and then this
        // repeats that mistake (withdraw_repeated_not_a_type).
        if (decl->kind == AST_CONST) {
            array_add(&c->file->constants_not_types, {(Ast_Const *)decl, c->diag->messages.count - 1});
        }
    }
    return nullptr;
}

Type *resolve_type_or_void(Checker *c, Ast_Type *written) {
    return resolve_written(c, written, false);
}

// void names no value at all, so a variable, a parameter, a result or a
// cast can't have it as its type (a procedure that returns nothing has no
// -> instead): only a pointer can point at it.
Type *resolve_type(Checker *c, Ast_Type *written) {
    return resolve_element(c, written, false);
}

// A type value only says which type it is, so a struct named right there is
// resolved as behind a pointer, needing no layout (spec 5.20).
Type *resolve_type_value(Checker *c, Ast_Type *written) {
    return resolve_element(c, written, true);
}

// Scopes. Each block being checked has a table of the names declared in it
// so far, innermost last, so a name is looked up from the inside out: a
// declaration in an inner block hides one of the same name outside it
// until that block ends. The top level's names, procedures, globals,
// constants, structs and enums, come after every block, those that the
// use's file sees (check_top_level_name, spec 2.14).
//
// Each scope has an owner, the node whose scope it is (Checker.scope_owners):
// an enum (its members), a block, an if or a switch (the names its broken
// header would have declared, push_header_scope), a while, a for (its
// iterator), a defer, a case, or a procedure (its parameters, in its body
// and in its default values).
// In editor mode (Ast_File.editor) each scope opened, and each
// declaration made in one, is kept for an editor (Ast_File.kept_scopes,
// kept_declarations), so it knows which names each scope holds; but not
// while an instance of a generic is checked, whose code is its generic's,
// which its shadow stands for (check_generic.cpp's check_generic_shadows);
// nor while the shadow checks the branches of an #if it couldn't decide
// (check_undecided_branches), which make no scope of their own in any
// instance.

// Whether the scopes opened now, and what's declared in them, are kept for
// an editor (above).
static bool keeps_scopes(Checker *c) {
    return c->file->editor && (!c->instance || c->instance->shadow) && !c->undecided;
}

// Whether the code being checked is a generic's shadow's
// (check_generic.cpp's check_generic_shadows): its body, or its default
// values.
static bool in_shadow(Checker *c) {
    Ast_Proc *proc = c->default_of ? c->default_of : c->proc;
    return c->shadowing && proc && proc->instance && proc->instance->shadow;
}

static void push_scope(Checker *c, Ast *owner) {
    if (keeps_scopes(c)) {
        Ast *outer = c->scope_owners.count ? c->scope_owners[c->scope_owners.count - 1] : nullptr;
        array_add(&c->file->kept_scopes, Kept_Scope{owner, outer});
    }
    array_add(&c->scopes, Table<Ast *>{});
    array_add(&c->scope_owners, owner);
}

// The locals lost in the scope closed end with it (Checker.lost_names), as
// its own do; lost_a_local stays.
static void pop_scope(Checker *c) {
    s64 innermost = c->scopes.count - 1;
    Array<Lost_Name> &lost = c->lost_names;
    while (lost.count && lost[lost.count - 1].scope >= innermost) lost.count--;
    table_free(&c->scopes[innermost]);
    c->scopes.count--;
    c->scope_owners.count--;
}

// From here on, a local named `name` (any name when it's empty) that a
// failed #if's branch or a broken statement may have declared in the
// innermost scope is declared nowhere (Checker.lost_a_local, lost_names).
static void lose_a_local(Checker *c, String name) {
    c->lost_a_local = true;
    array_add(&c->lost_names, Lost_Name{name, c->scopes.count - 1});
}

// The locals the statements of a failed #if's branch `branch` declare in
// the scope the #if is in (lose_a_local): its variables, constants and
// several variables, a nested #if's branches' (an arm's or its else
// part's), and a broken statement's guesses, or any name after one that
// might have declared any. A nested block's are its own. A chain's arms
// are followed along a loop (ast_next_arm), as decide_if does, so a long
// chain costs no depth; only a nested #if recurses.
static void lose_branch_locals(Checker *c, Ast *branch) {
    if (!branch) return;
    if (branch->kind == AST_IF_DIRECTIVE) {
        for (Ast *arm = branch; arm; arm = ast_next_arm(arm)) {
            Ast_If_Directive *directive = (Ast_If_Directive *)arm;
            lose_branch_locals(c, directive->then_block);
            if (!ast_next_arm(arm)) lose_branch_locals(c, directive->else_part);  // the last else block
        }
        return;
    }
    Array<Ast *> &statements = ((Ast_Block *)branch)->statements;
    for (s64 i = 0; i < statements.count; i++) {
        Ast *statement = statements[i];
        switch (statement->kind) {
        case AST_VAR: lose_a_local(c, ((Ast_Var *)statement)->name); break;
        case AST_CONST: lose_a_local(c, ((Ast_Const *)statement)->name); break;
        case AST_MULTI_VAR: {
            Array<Ast_Var *> &vars = ((Ast_Multi_Var *)statement)->vars;
            for (s64 v = 0; v < vars.count; v++) lose_a_local(c, vars[v]->name);
            break;
        }
        case AST_IF_DIRECTIVE: lose_branch_locals(c, statement); break;
        case AST_ERROR: {
            Ast_Error *error = (Ast_Error *)statement;
            for (s64 g = 0; g < error->declares.count; g++) lose_a_local(c, error->declares[g]->name);
            if (error->might_declare) lose_a_local(c, {});
            break;
        }
        default: break;
        }
    }
}

// What leave_scopes sets aside, and return_to_scopes returns to.
struct Outer_Scopes {
    Array<Table<Ast *>> scopes;       // Checker.scopes
    Array<Ast *> scope_owners;        // Checker.scope_owners
    Array<Ast_Param *> using_params;  // Checker.using_params
    bool lost_a_local;                // Checker.lost_a_local
    Array<Lost_Name> lost_names;      // Checker.lost_names
    Ast_Proc *default_of;             // Checker.default_of
    s32 filled_depth;                 // Checker.filled_depth
    bool needs_context;               // Checker.needs_context
    bool in_code;                     // Checker.in_code
    bool contextless;                 // Checker.contextless
    Ast_Instance *instance;           // Checker.instance
    Ast_Modify *modify;               // Checker.modify
};

// A declaration worked out where it's first needed (a global, a constant, a
// struct's layout, a late field's type, a signature) means the same
// wherever that is: its names are the top level's, whatever body needed it.
// A body checked on demand has its own scopes too (check_body). So the
// scopes open where it's needed are set aside, returned here, and the
// checker goes on with none; and so are the using parameters whose fields
// the body names (spec 3.21), which are the body's as its parameters are,
// never the declaration's. So are lost_a_local and lost_names, which are
// about those scopes: a failed #if in the body that needed it may hide a
// local's name, never a top-level one, so the declaration's unknown names
// are reported.
// So are the scopes' owners (Checker.scope_owners), beside the scopes: the
// outermost scope the declaration opens has none around it
// (Kept_Scope.outer).
// So are default_of, filled_depth and needs_context, which are about the
// default value being checked (check_defaults): a declaration worked out
// inside one is no default's, so a body's parameters aren't refused in it,
// and the defaults its own calls fill in are lowered with it, not with that
// default's calls, so they don't count in its depth, nor does what they need
// count as the default's need of a context. And so are in_code and
// contextless, which are about the code being checked (spec 7.10): a global,
// a constant, a type or a signature worked out inside a body is none of the
// body's code. The first three run none, so they have no context; a
// signature's default values run in each caller that leaves them out, with
// the caller's (check_call_context says when a #c_call body can't). And so
// is the instance of a generic procedure being checked (spec 7.11), whose
// bindings are its signature's, defaults' and body's only: a global, a
// constant or a type worked out from inside one is the program's, and
// doesn't see its T. resolve_signature and check_body enter the instance
// they check, if any, once the scopes are set aside. And so is the #modify
// block being checked (spec 7.12), whose rules are its own body's only: a
// declaration worked out inside it, or a body it reaches, takes a written
// type for no value.
static Outer_Scopes leave_scopes(Checker *c) {
    Outer_Scopes outer = {c->scopes,       c->scope_owners,  c->using_params, c->lost_a_local,
                          c->lost_names,   c->default_of,    c->filled_depth, c->needs_context,
                          c->in_code,      c->contextless,   c->instance,     c->modify};
    c->modify = nullptr;
    c->scopes = {};
    c->scope_owners = {};
    c->using_params = {};
    c->lost_a_local = false;
    c->lost_names = {};
    c->default_of = nullptr;
    c->filled_depth = 0;
    c->needs_context = false;
    c->in_code = false;
    c->contextless = false;
    enter_instance(c, nullptr);
    return outer;
}

// Back to the scopes leave_scopes set aside, every scope opened since
// closed, and to their owners, using parameters, lost_a_local, lost_names,
// default_of, filled_depth, needs_context, in_code, contextless, instance
// and modify.
static void return_to_scopes(Checker *c, Outer_Scopes outer) {
    RIG_ASSERT(c->scopes.count == 0 && c->scope_owners.count == 0);
    array_free(&c->scopes);
    array_free(&c->scope_owners);
    array_free(&c->using_params);
    array_free(&c->lost_names);
    c->scopes = outer.scopes;
    c->scope_owners = outer.scope_owners;
    c->using_params = outer.using_params;
    c->lost_a_local = outer.lost_a_local;
    c->lost_names = outer.lost_names;
    c->default_of = outer.default_of;
    c->filled_depth = outer.filled_depth;
    c->needs_context = outer.needs_context;
    c->in_code = outer.in_code;
    c->contextless = outer.contextless;
    c->modify = outer.modify;
    enter_instance(c, outer.instance);
}

static void resolve_global(Checker *c, Ast *decl);

// What a lookup that found `decl` gives: a constant that is an alias (spec
// 3.22) gives its Ast_Alias, the type it names, in its place, as an
// instance's type parameter is found; any other declaration itself.
static Ast *alias_in_place(Ast *decl) {
    if (decl && decl->kind == AST_CONST && ((Ast_Const *)decl)->alias) return ((Ast_Const *)decl)->alias;
    return decl;
}

// The top level, scope by scope (spec 2.14, 4.6, 4.7). Each scope's own
// names, its files' #scope_file names and what its #imports make visible
// are put in Checker.check_scopes, file_names and file_imports by
// declare_top_level; a use looks in them from its own file
// (check_top_level_name).

void check_refuse_compiler(Checker *c, Position at) {
    diag_error(c->diag, at, "#compiler is only for the modules that ship with rig");
    s32 scope = check_scope_of(c, at.file);
    if (scope > 0 && string_eq(c->file->scopes[scope].name, str("Compiler"))) c->refused_compiler = true;
}

s32 check_scope_of(Checker *c, s32 file) {
    return ast_scope_of(c->file, file);
}

bool lost_declarations(Checker *c, s32 scope) {
    return c->lost_a_file && (!c->file->scopes.count || c->file->scopes[scope].lost_a_file);
}

// Whether a declaration of scope `scope` with visibility `v` is one the
// scopes that import it see (spec 2.14): one under #scope_export, or under
// #scope_module in the program's scope, where it means #scope_export.
static bool public_in(Visibility v, s32 scope) {
    return v == VISIBILITY_EXPORT || (v == VISIBILITY_MODULE && scope == 0);
}

// Where top-level declaration `decl` declares its name, as a message that
// names it says: a named import's at its name, J in J :: #import "json";,
// any other at its node.
static Position declared_at(Ast *decl) {
    return decl->kind == AST_LOAD ? ((Ast_Load *)decl)->alias_pos : decl->pos;
}

// Scope `scope`'s public declaration of `name`, what a file that imports
// the scope sees; null when it has none, or only a #scope_module one. In
// the program's own files #scope_module means #scope_export (spec 2.14):
// nothing but the program's files sees the program's names, unless a module
// whose module.rig is the main file is imported, which imports the
// program's scope. A named import's name is never public: imports aren't
// passed on, by name or not. A scope a decider doesn't know
// (Checker.check_scopes) has none.
static Ast *public_name(Checker *c, s32 scope, String name) {
    if (scope < 0 || scope >= c->check_scopes.count) return nullptr;
    Ast **found = table_get(&c->check_scopes[scope].names, name);
    if (!found || (*found)->kind == AST_LOAD) return nullptr;
    return public_in(ast_visibility(*found), scope) ? *found : nullptr;
}

// A Position's bytes as a Table key (Checker.ambiguous), in `bytes`, which
// the caller keeps while it's used.
static String position_key(Position at, s32 bytes[3]) {
    bytes[0] = at.file;
    bytes[1] = at.line;
    bytes[2] = at.col;
    return {(u8 *)bytes, 3 * (s64)sizeof(s32)};
}

bool check_said_ambiguous(Checker *c, Position at) {
    s32 bytes[3];
    return table_get(&c->ambiguous, position_key(at, bytes)) != nullptr;
}

// The name an #import gives scope `scope`: its module's. The program's
// scope is imported only when the main file is a module's module.rig (spec
// 2.14), by that module's name, which the loader records
// (Ast_Scope.imported_as) whether an #import or a #load of the file
// imports it; "program" is no module's.
static String imported_name(Checker *c, s32 scope) {
    if (scope != 0) return c->file->scopes[scope].name;
    Ast_Scope *program = &c->file->scopes[0];
    return program->imported_as.count ? program->imported_as : program->name;
}

// Says, once per use, that `name` at `at` is both `first`'s and
// `second`'s, two imports' public declarations, first the earlier in load
// order: "'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C);
// import one by name, as in R :: #import "raylib";", the letter the first
// module's name's, uppercased, each module named as its #import names it
// (imported_name).
static void say_ambiguous(Checker *c, String name, Position at, Ast *first, Ast *second) {
    s32 bytes[3];
    String key = position_key(at, bytes);
    if (table_get(&c->ambiguous, key)) return;
    table_put(&c->ambiguous, string_copy(c->arena, key), true);
    String one = imported_name(c, check_scope_of(c, first->pos.file));
    String other = imported_name(c, check_scope_of(c, second->pos.file));
    Position a = first->pos, b = second->pos;
    char letter = one.count ? (char)one.data[0] : 'M';
    if (letter >= 'a' && letter <= 'z') letter = (char)(letter - 'a' + 'A');
    diag_error(c->diag, at,
               "'" STR_FMT "' is both " STR_FMT "'s (at " STR_FMT ":%d:%d) and " STR_FMT "'s (at " STR_FMT
               ":%d:%d); import one by name, as in %c :: #import \"" STR_FMT "\";",
               STR_ARG(name), STR_ARG(one), STR_ARG(c->diag->files[a.file].path), a.line, a.col, STR_ARG(other),
               STR_ARG(c->diag->files[b.file].path), b.line, b.col, letter, STR_ARG(one));
}

// Whether top-level declaration `decl` is a broken one whose name is only
// a guess (Ast_Proc.is_guess): it gives way to an import's, whichever scope
// holds either (check_top_level_name).
static bool is_guessed_entry(Ast *decl) {
    return decl->kind == AST_PROC && ((Ast_Proc *)decl)->is_guess;
}

// What the public names of some imported scopes have of a name: the first
// two different declarations in load order, and a guess, kept for when
// there's no other.
struct Imported_Name {
    Ast *first;
    Ast *second;
    Ast *guess;
};

// Adds to *found what the scopes of `imports` have of `name`, a module
// imported twice giving one declaration.
static void look_in_imports(Checker *c, Array<s32> *imports, String name, Imported_Name *found) {
    for (s64 i = 0; i < imports->count; i++) {
        Ast *decl = public_name(c, (*imports)[i], name);
        if (!decl || decl == found->first || decl == found->second) continue;
        if (is_guessed_entry(decl)) {
            if (!found->guess) found->guess = decl;
            continue;
        }
        if (!found->first || ast_before(c->file, decl->pos, found->first->pos)) {
            found->second = found->first;
            found->first = decl;
        } else if (!found->second || ast_before(c->file, decl->pos, found->second->pos)) {
            found->second = decl;
        }
    }
}

// Whether position `at` is in the text from `start` to just before `end`.
static bool within(Checker *c, Position at, Position start, Position end) {
    return at.file == start.file && !ast_before(c->file, at, start) && ast_before(c->file, at, end);
}

static bool same_position(Position a, Position b) {
    return a.file == b.file && a.line == b.line && a.col == b.col;
}

// Notes that a decider found `decl` for `name` at `at`, null for the
// built-in type of that name, for check_decided_names to look up again.
static void note_decided_name(Checker *c, String name, Position at, Ast *decl) {
    array_add(&c->file->decided_names, {name, at, decl, -1, false});
}

// What `name` at `at` means, the imports having it (`found`, its first set):
// that one; of two, neither, which is said, or the first when quiet.
static Ast *the_import_that_has(Checker *c, String name, Position at, bool quiet, Imported_Name *found) {
    if (found->second && !quiet) {
        // Said again at the end, in load order (check_decided_names).
        if (c->deciding && !check_said_ambiguous(c, at)) {
            array_add(&c->file->decided_names, {name, at, nullptr, c->diag->messages.count, false});
        }
        say_ambiguous(c, name, at, found->first, found->second);
        return nullptr;
    }
    // A branch may yet hide it or bring another (check_decided_names).
    // Nothing found elsewhere can change so: a second declaration of a name
    // in its own set is an error of its own (declare_top_level), as one of
    // Preload's names is.
    if (c->deciding) note_decided_name(c, name, at, found->first);
    return found->first;
}

static Ast *name_since_the_base(Checker *c, String name, Position at, bool quiet);

Ast *check_top_level_name(Checker *c, String name, Position at, bool quiet) {
    // The predeclared names, which no scope can take.
    Ast **found = table_get(&c->predeclared, name);
    if (found) return *found;
    // The file's own names, then its scope's. A guess is kept for when no
    // import has the name.
    Imported_Name imported = {};
    s32 scope = check_scope_of(c, at.file);
    bool known_file = at.file >= 0 && at.file < c->file_names.count;
    if (known_file) {
        found = table_get(&c->file_names[at.file], name);
        if (found && !is_guessed_entry(*found)) return *found;
        if (found) imported.guess = *found;
    }
    if (scope < c->check_scopes.count) {
        found = table_get(&c->check_scopes[scope].names, name);
        if (found && !is_guessed_entry(*found)) return *found;
        if (found && !imported.guess) imported.guess = *found;
    }
    // The imports' public names, the file's and its scope's together.
    if (at.file >= 0 && at.file < c->file_imports.count) look_in_imports(c, &c->file_imports[at.file], name, &imported);
    if (scope < c->check_scopes.count) look_in_imports(c, &c->check_scopes[scope].imports, name, &imported);
    if (imported.first) return the_import_that_has(c, name, at, quiet, &imported);
    if (imported.guess) return imported.guess;
    // Preload's, which every scope sees.
    s32 preload = c->file->preload_scope;
    Ast *preloads = preload != scope ? public_name(c, preload, name) : nullptr;
    // Then, for a condition in a file a branch read, what its imports show.
    if (preloads || !c->deciding || at.file < c->file->base_files) return preloads;
    return name_since_the_base(c, name, at, quiet);
}

// The top-level declaration `e`, written as a name (check_expr.cpp's
// written_as_name), names where it's written, nothing worked out: a name's
// as check_top_level_name finds it; a module's name's, J.x, as written or
// made a name already (Ast_Name.module), J's module's public one, J found
// at the top level too. *field is set, and null given, when e is a member
// whose operand names no named import: a field, a value whatever it holds.
static Ast *named_at_top_level(Checker *c, Ast *e, bool *field) {
    *field = false;
    if (e->kind == AST_NAME && !((Ast_Name *)e)->module) return check_top_level_name(c, ((Ast_Name *)e)->name, e->pos);
    if (e->kind == AST_NAME) return public_name(c, ((Ast_Name *)e)->module->imports, ((Ast_Name *)e)->name);
    Ast_Member *m = (Ast_Member *)e;
    Ast *qualifier = m->operand;
    Ast *found = check_top_level_name(c, ((Ast_Name *)qualifier)->name, qualifier->pos);
    if (!found || found->kind != AST_LOAD) {
        *field = true;
        return nullptr;
    }
    return public_name(c, ((Ast_Load *)found)->imports, m->name);
}

// Whether top-level constant value `value` is written as a type may be
// (check_expr.cpp's written_as_type), and isn't a field, g.a, a member
// whose operand names no named import at the top level
// (named_at_top_level): a value, whatever it holds. Nothing worked out.
static bool written_as_top_level_type(Checker *c, Ast *value) {
    if (!written_as_type(value)) return false;
    while (value->kind == AST_UNARY) value = ((Ast_Unary *)value)->operand;
    if (value->kind == AST_CALL) value = ((Ast_Call *)value)->callee;
    if (value->kind != AST_MEMBER) return true;
    bool field;
    named_at_top_level(c, value, &field);
    return !field;
}

// Whether `decl` is a declaration the parser gave up on (parser.h), which
// may have been of any kind, a type's too.
static bool is_broken_entry(Ast *decl) {
    return decl->kind == AST_PROC && ((Ast_Proc *)decl)->is_broken;
}

// Whether `value`, a constant's, may be an instance (spec 3.23) if it's a
// call of a name, past any '*': it is when the callee, looked up at the
// top level, is a generic struct's name, or none's (an unknown identifier,
// said when the constant is worked out). The top level is where a
// top-level constant's callee is found as resolve_global checks it, the
// one its file sees; a local constant's is found in its scope when the
// constant is checked, whose own check has said any mistake of its call. A
// call of anything else is a value, never an alias; any other value is no
// call, so this says nothing of it. A broken declaration's name may have
// been a generic struct's.
static bool may_call_instance(Checker *c, Ast *value) {
    while (value->kind == AST_UNARY) value = ((Ast_Unary *)value)->operand;
    if (value->kind != AST_CALL) return true;
    Ast *callee = ((Ast_Call *)value)->callee;
    if (callee->kind != AST_NAME && callee->kind != AST_MEMBER) return true;
    if (callee->kind == AST_MEMBER && !written_as_name(callee)) return false;  // a field's procedure
    bool field;
    Ast *found = named_at_top_level(c, callee, &field);
    if (field) return false;
    return !found || is_broken_entry(found) || (found->kind == AST_STRUCT && ((Ast_Struct *)found)->is_generic);
}

// Whether the top-level constant `constant` may be an alias (spec 3.22),
// told by lookup alone, nothing worked out: its value, past any '*', is a
// type written as a value, a call of a generic struct or of none, its
// instance (spec 3.23, may_call_instance), or a name that is a struct's,
// an enum's, a built-in type's, none's (an unknown identifier, said when
// the constant is worked out), a broken declaration's (is_broken_entry),
// which may have been a type's, or a constant's that is an alias, is under
// way (a circle, which working it out says), had its own mistake said, or
// may be an alias in turn; a module's name, J.x (spec 2.14), is looked up
// so among J's module's public names. A name of a variable, a procedure or
// a constant that is no alias makes it none, and so does a member that is
// no module's name, a field, g.a. Its value is looked up at the top level
// only, as resolve_global checks it, no scopes open, from its own file. A
// chain longer than the top level has names goes round a circle, which
// working it out says.
static bool may_be_alias(Checker *c, Ast_Const *constant) {
    for (s64 steps = 0; steps <= c->top_level_names; steps++) {
        // A call of anything but a generic struct is a value, worked out
        // or not, so whether it's no alias never hangs on the order.
        if (!may_call_instance(c, constant->value)) return false;
        if (constant->resolve == RESOLVE_DONE) return constant->alias || !constant->type;
        if (!written_as_top_level_type(c, constant->value)) return false;
        if (constant->resolve != RESOLVE_NOT_YET) return true;
        Ast *value = constant->value;
        while (value->kind == AST_UNARY) value = ((Ast_Unary *)value)->operand;
        if (value->kind == AST_TYPE_VALUE || value->kind == AST_CALL) return true;
        bool field;
        Ast *found = named_at_top_level(c, value, &field);
        if (!found || found->kind == AST_STRUCT || found->kind == AST_ENUM || is_broken_entry(found)) return true;
        if (found->kind != AST_CONST) return false;
        constant = (Ast_Const *)found;
    }
    return true;
}

// In a generic's shadow (check_generic.cpp's check_generic_shadows), whether
// `name`, which the shadow found in its scope `found_in` (an index of
// Checker.scopes), or past its scopes (-1), may still mean, in each
// instance, something nearer, which the shadow can't see: after an #if it
// took neither branch of, a local of that name a branch declares in a scope
// inside found_in that still holds the use (Checker.lost_names), or any
// after a statement that might have declared any; and for a value's name
// (`value`) past the scopes, a field of a using parameter whose type
// depends on T, which has none in the shadow, so its copy's is unknown
// (check_signature_params). That field hides the top level's of its name,
// and a field the other using parameters reach no nearer. Such a name is
// then left unknown there, said to no one: the shadow links nothing at it,
// and its instances link it, dependent (names.h).
static bool shadow_unsure(Checker *c, String name, bool value, s64 found_in) {
    if (!in_shadow(c)) return false;
    Ast_Proc *proc = c->default_of ? c->default_of : c->proc;
    for (s64 i = c->lost_names.count - 1; i >= 0 && c->lost_names[i].scope > found_in; i--) {
        String lost = c->lost_names[i].name;
        if (!lost.count || string_eq(lost, name)) return true;
    }
    if (!value || found_in >= 0) return false;
    // The shadow's parameters are the generic's but its baked ones, in order.
    Array<Ast_Param *> &declared = proc->instance->generic->params;
    s64 own = 0;
    for (s64 i = 0; i < declared.count && own < proc->params.count; i++) {
        if (declared[i]->is_baked) continue;
        Ast_Param *copy = proc->params[own++];
        if (declared[i]->is_using && !(copy->is_using && copy->type)) return true;
    }
    return false;
}

// The declaration `name` means where the checker is, for a use at `at`, the
// innermost block's first, else the binding of the instance being checked
// (spec 7.11), else the top level's that at's file sees
// (check_top_level_name); null when there's none. Only looked up, but a
// top-level constant that may be an alias (may_be_alias) is worked out
// first (resolve_global), as check_lookup does: whether it's an alias,
// which is found in its place (alias_in_place), is known only then, so an
// alias can be used before its declaration, in a struct's field or a
// global's type too. Any other constant is never an alias, so its value
// isn't worked out here: `S :: struct { a: C; } C :: size_of(S);` and `S ::
// struct { a: C; } C :: D; D :: size_of(S);` are "'C' is not a type", no
// circle. When C's own declaration fails, leaving it no type, `C ::
// size_of(S) + "a";`, only its mistake is said: the note is withdrawn at
// the end (withdraw_repeated_not_a_type). In a generic's shadow, null too
// where it can't be sure (shadow_unsure).
static Ast *find_name(Checker *c, String name, Position at) {
    for (s64 i = c->scopes.count - 1; i >= 0; i--) {
        Ast **found = table_get(&c->scopes[i], name);
        if (found) return shadow_unsure(c, name, false, i) ? nullptr : alias_in_place(*found);
    }
    if (c->instance) {
        Ast *binding = instance_binding(c->instance, name);
        if (binding) return binding;
    }
    if (shadow_unsure(c, name, false, -1)) return nullptr;
    Ast *found = check_top_level_name(c, name, at);
    if (!found) return nullptr;
    if (found->kind == AST_CONST && may_be_alias(c, (Ast_Const *)found)) resolve_global(c, found);
    return alias_in_place(found);
}

// Between the scopes and the top level, the fields the procedure's using
// parameters reach (spec 3.21, 4.7): locals, a loop's it, a case's it and
// the parameters themselves hide them, and they hide the globals,
// constants, procedures, enums and structs of their names, the name being
// a value there (Mode.A, Shape.empty, a callee). A written type and a
// literal's are found by find_name, which never looks there: a field is no
// type. A name the walk finds twice at one depth (across the parameters or
// in one) is still theirs, and check_using_name says it's ambiguous; so is
// one whose walk meets a circle, or a layout found wrong, said already
// (check_layout, check_member_under_way): the walk sets no root, which
// stays the first parameter, and check_using_name leaves the name
// undeclared. The walk runs once: its result goes to the caller in
// *through, for check_using_name to read, or, for a caller that passes
// none, is freed here. After those fields, before the top level, are the
// bindings of the instance being checked (spec 7.11), as for find_name. A
// constant that is an alias (spec 3.22), local or top-level, is found as
// its Ast_Alias, as find_name finds it (alias_in_place). A built-in type's
// name that a decider finds nowhere means the type, unless a branch gives it
// a declaration: that's noted (check_decided_names).
Ast *check_lookup(Checker *c, String name, Position at, Using_Name *through) {
    Using_Name own;
    Using_Name *walk = through ? through : &own;
    *walk = {};
    for (s64 i = c->scopes.count - 1; i >= 0; i--) {
        Ast **found = table_get(&c->scopes[i], name);
        if (found) return shadow_unsure(c, name, true, i) ? nullptr : alias_in_place(*found);
    }
    if (c->using_params.count) {
        walk->found = check_find_using(c, name, &walk->path, &walk->root, &walk->other, &walk->other_root);
        // A field a shadow can't be sure of is left unknown (shadow_unsure).
        if (walk->found && shadow_unsure(c, name, true, -1)) walk->found = 0;
        // Only a caller that passes through reads the paths, and only when
        // the name is there.
        if (!through || !walk->found) {
            array_free(&walk->path);
            array_free(&walk->other);
        }
        if (walk->found) return c->using_params[walk->root];
    }
    if (c->instance) {
        Ast *binding = instance_binding(c->instance, name);
        if (binding) return binding;
    }
    if (shadow_unsure(c, name, true, -1)) return nullptr;
    Ast *found = check_top_level_name(c, name, at);
    if (!found) {
        bool the_type = c->deciding && type_from_name(name) && !check_said_ambiguous(c, at);
        if (the_type) note_decided_name(c, name, at, nullptr);
        return nullptr;
    }
    if (found->kind == AST_VAR || found->kind == AST_CONST) resolve_global(c, found);
    return alias_in_place(found);
}

// Named imports (spec 2.14). `J :: #import "json";` declares J, its
// Ast_Load, in its scope's names, or its file's after #scope_file
// (declare_top_level), and imports nothing plainly: json's public names are
// reached as J.x alone, a module's name, which check_expr.cpp makes an
// Ast_Name of (Ast_Name.module), or a written type's qualifier, J.Value
// (Ast_Type.qualifier). J itself is no value and no type.

Ast *check_module_name(Checker *c, Ast_Load *module, String name, bool as_type) {
    Ast *found = public_name(c, module->imports, name);
    if (!found) return nullptr;
    if (as_type && found->kind == AST_CONST && may_be_alias(c, (Ast_Const *)found)) resolve_global(c, found);
    if (!as_type && (found->kind == AST_VAR || found->kind == AST_CONST)) resolve_global(c, found);
    return alias_in_place(found);
}

Ast *check_written_top_level(Checker *c, Ast_Type *written) {
    if (!written->qualifier.count) return check_top_level_name(c, written->name, written->pos);
    Ast *found = check_top_level_name(c, written->qualifier, written->qualifier_pos);
    if (!found || found->kind != AST_LOAD) return nullptr;
    return public_name(c, ((Ast_Load *)found)->imports, written->name);
}

// The named import `name`, written at `at`, names, looked up as find_name
// looks up a type's name: null when it names none, or something else.
static Ast_Load *find_named_import(Checker *c, String name, Position at) {
    Ast *found = find_name(c, name, at);
    return found && found->kind == AST_LOAD ? (Ast_Load *)found : nullptr;
}

// The declaration written type `written`, a qualified one, J.Value or
// J.Map(K, V) (Ast_Type.qualifier), names: its module's public one, worked
// out as find_name works out what it finds (check_module_name); null when
// its qualifier names no named import, or its module has no public
// declaration of the name. Nothing said.
static Ast *find_qualified(Checker *c, Ast_Type *written) {
    Ast_Load *module = find_named_import(c, written->qualifier, written->qualifier_pos);
    if (!module) return nullptr;
    written->qualifier_decl = module;  // for an editor (Ast_Type.qualifier_decl)
    return check_module_name(c, module, written->name, true);
}

void report_not_public(Checker *c, Ast_Load *module, String name, Position at) {
    s32 scope = module->imports;
    if (scope < 0 || scope >= c->check_scopes.count) return;  // the import failed, said (lost_a_file)
    // What hides it: a #scope_module declaration (or a named import, never
    // passed on) among the scope's own names, or else the first #scope_file
    // one of its files, in load order.
    Ast **found = table_get(&c->check_scopes[scope].names, name);
    Ast *hidden = found ? *found : nullptr;
    const char *what = hidden && hidden->kind == AST_LOAD ? "a named import" : "#scope_module";
    if (!hidden) {
        for (s32 f = 0; c->check_scopes[scope].file_only && f < (s32)c->file_names.count; f++) {
            if (check_scope_of(c, f) != scope) continue;
            found = table_get(&c->file_names[f], name);
            if (found && (!hidden || ast_before(c->file, (*found)->pos, hidden->pos))) hidden = *found;
        }
        what = "#scope_file";
    }
    if (!hidden && c->deciding && check_in_a_branch(c, name, at, scope)) return;
    if (!hidden && lost_declarations(c, scope)) return;  // what it lacks may declare it
    if (!hidden) {
        diag_error(c->diag, at, "'" STR_FMT "' isn't one of " STR_FMT "'s public names", STR_ARG(name),
                   STR_ARG(module->path));
        return;
    }
    Position p = declared_at(hidden);
    diag_error(c->diag, at, "'" STR_FMT "' isn't one of " STR_FMT "'s public names; it's %s, at " STR_FMT ":%d:%d",
               STR_ARG(name), STR_ARG(module->path), what, STR_ARG(c->diag->files[p.file].path), p.line, p.col);
}

void report_module_as_value(Checker *c, Ast_Load *module, Position at, String member, bool as_type) {
    diag_error(c->diag, at, "'" STR_FMT "' is a module, not a %s; name one of its declarations, as in " STR_FMT
               "." STR_FMT,
               STR_ARG(module->alias), as_type ? "type" : "value", STR_ARG(module->alias),
               STR_ARG(member.count ? member : str("name")));
}

void report_library_named(Checker *c, Ast_Library *library, Position at, String qualifier) {
    if (qualifier.count) {
        diag_error(c->diag, at,
                   "'" STR_FMT "' is a library; #foreign names a module's library only through a plain #import, as "
                   "in InitWindow :: () #foreign " STR_FMT ";",
                   STR_ARG(name_as_written(c, qualifier, library->name)), STR_ARG(library->name));
        return;
    }
    diag_error(c->diag, at,
               "'" STR_FMT "' is a library; it's named only after #foreign, as in InitWindow :: () #foreign "
               STR_FMT ";",
               STR_ARG(library->name), STR_ARG(library->name));
}

String name_as_written(Checker *c, String qualifier, String name) {
    if (!qualifier.count) return name;
    return string_printf(c->arena, STR_FMT "." STR_FMT, STR_ARG(qualifier), STR_ARG(name));
}

// Whether `value`, a declaration's, is a statement's that failed to parse
// (Ast_Error).
static bool is_broken_value(Ast *value) {
    return value && value->kind == AST_ERROR;
}

// Whether `decl` is a name only guessed: one a statement that failed to
// parse declares (spec 9.2), a variable, a constant or several variables
// whose value is the error (Ast_Error), or a name among those the error
// lists (Ast_Error.declares); or the `it` each case of a switch with no
// type to go by declares (check_switch), or the p of `P *p = null;`, C's way
// (check_statement).
static bool is_guess(Ast *decl) {
    if (decl->kind == AST_VAR) return ((Ast_Var *)decl)->is_guess;
    return decl->kind == AST_CONST && is_broken_value(((Ast_Const *)decl)->value);
}

// Whether `name` is declared where the checker is, for a use at `at`: in a
// block open around it, as a binding of the instance being checked, or at
// the top level, as find_name finds it, but nothing worked out or said.
static bool visible(Checker *c, String name, Position at) {
    for (s64 i = c->scopes.count - 1; i >= 0; i--) {
        if (table_get(&c->scopes[i], name)) return true;
    }
    if (c->instance && instance_binding(c->instance, name)) return true;
    return check_top_level_name(c, name, at, true) != nullptr;
}

// Declares `name` in the innermost block, from here to its end. The same
// block may not declare a name twice; an inner block may declare one an
// outer block (or the program) already did, hiding it. A name only guessed
// (is_guess), a broken statement's, a pointer's declared as in C or a
// switch's `it`, is never said to be declared twice: one the block declared
// already is left to that declaration, and one declared after it takes its
// place, so the statement says one message, its own error, and nothing is
// wrong once it's fixed.
// In editor mode a declaration the block takes is kept, with its scope's
// owner (Ast_File.kept_declarations, push_scope), and a guess one takes the
// place of is no longer kept: the block no longer holds it.
static void declare(Checker *c, String name, Ast *decl) {
    Table<Ast *> *scope = &c->scopes[c->scopes.count - 1];
    Ast **earlier = table_get(scope, name);
    if (earlier && is_guess(decl)) return;
    if (earlier && !is_guess(*earlier)) {
        Position at = (*earlier)->pos;
        diag_error(c->diag, decl->pos, "'" STR_FMT "' is already declared at " STR_FMT ":%d:%d", STR_ARG(name),
                   STR_ARG(c->diag->files[at.file].path), at.line, at.col);
        return;
    }
    if (keeps_scopes(c)) {
        Array<Kept_Declaration> &kept = c->file->kept_declarations;
        s64 guess = kept.count - 1;
        while (earlier && guess >= 0 && kept[guess].decl != *earlier) guess--;
        if (earlier && guess >= 0) {
            for (s64 i = guess; i + 1 < kept.count; i++) kept[i] = kept[i + 1];
            kept.count--;
        }
        array_add(&kept, Kept_Declaration{decl, c->scope_owners[c->scope_owners.count - 1]});
    }
    table_put(scope, name, decl);
}

// x : T = e;  x := e;  x : T;  x : T = ---;  a local or a global: works out
// the variable's type, its written one or its value's, and checks the
// value. Returns whether there was a value and it had no error: checked,
// and converting to the type.
static bool check_var_value(Checker *c, Ast_Var *var) {
    Type *t = var->type_expr ? resolve_type(c, var->type_expr) : nullptr;
    bool fine = false;
    if (var->value) {
        Type *value = check_value(c, var->value);
        if (var->type_expr) {
            bool converts = check_convert(c, var->value, t);
            if (!converts) report_no_conversion(c, var->value, t);
            fine = value && t && converts;
        } else if (value) {
            check_default_type(c, var->value);
            t = var->value->type;
            fine = true;
            // x := null; has no pointer type for null to take.
            if (t == &type_null) {
                report_null_without_a_type(c, var->value);
                t = nullptr;
                fine = false;
            }
        }
    }
    var->type = t;
    return fine;
}

// Whether local var's whole written type is Type in a #modify block (spec
// 7.12), where a variable may hold a type: a Type value is the block's
// alone. Type itself, not hidden: a built-in type's name always means it,
// and a module's J.Type (spec 2.14) is never it.
static bool is_type_local(Checker *c, Ast_Var *var) {
    Ast_Type *written = var->type_expr;
    return c->modify && written && written->kind == AST_TYPE_NAME && !written->qualifier.count &&
           type_from_name(written->name) == &type_type;
}

// A local variable. It's declared after its value is checked, so
// `x := x + 1;` in an inner block reads the outer x. In a #modify block
// (spec 7.12) its whole type may be Type, `x: Type = s64;`, which no zero
// stands for: without a value, or with ---, it's "a variable of type 'Type'
// needs a value, as in t := int;", at its name, and it's of type Type all
// the same, so its uses say nothing more.
static void check_var(Checker *c, Ast_Var *var) {
    if (is_type_local(c, var)) {
        var->type = &type_type;
        if (!var->value) {
            diag_error(c->diag, var->pos, "a variable of type 'Type' needs a value, as in " STR_FMT " := int;",
                       STR_ARG(var->name));
        } else if (check_value(c, var->value) && !check_convert(c, var->value, &type_type)) {
            report_no_conversion(c, var->value, &type_type);
        }
    } else {
        check_var_value(c, var);
    }
    declare(c, var->name, var);
}

// Whether `value`, an address the linker writes (a string literal's, a
// procedure's or a type's description's), is moved on the way into a slot
// of type t, through a using field at a nonzero offset (spec 3.21): where
// it converts to t, or in a cast written around it (cast(*Entity) W, for
// W :: cast(*Player) S.data). The linker adds nothing to it, so a global
// or a constant can't hold it moved, for now. Constant data the address is
// found through needs no look: its constant's own value was checked so.
static bool address_moves(Ast *value, Type *t) {
    if (type_base_offset(value->type, t)) return true;
    for (Ast *e = value; e->kind == AST_CAST; e = ((Ast_Cast *)e)->value) {
        if (type_base_offset(((Ast_Cast *)e)->value->type, e->type)) return true;
    }
    return false;
}

// A global variable: as a local, but its value must be known while
// compiling, because it's written into the program's file, where the
// variable lives (lower.cpp); there's no code that could run before main
// to work it out. Without a value, or with ---, it starts at zero: a
// global is never on the stack, so it never holds what was there before.
//
// A struct's value is a literal whose values are all known while compiling
// (nested literals' too): the bytes lowering writes into the file. Not a
// constant itself (Ast.constant is one number), so it's looked into here;
// the first value that isn't known is the one reported.
//
// A string literal is known while compiling too, though its address isn't a
// number the file can hold as it is: the linker fills it in (a relocation,
// lower.cpp's constant_bytes). So a global (or a field or an element of one)
// may be a literal as a string, a *u8, its .data, or through casts that
// keep the address, as cast([]u8) "abc" or cast(*void) cast(*u8) "x" do
// (literal_address); not as an integer (cast(int) cast(*u8) "hi"), which
// would need the linker to write a number, nor a string that holds no
// literal's bytes (a variable's). A procedure's address is the same (procedure_address): a
// global, a field or an element may hold a procedure, or a constant naming
// one, as it is or cast to *void. So is a type's description's
// (type_info_address, spec 5.19): type_info(T), as it is or cast to another
// pointer (not to an integer), or a field or an element of constant data
// holding one.
//
// Constant data is known while compiling too (constant_data, spec 4.3): a
// constant holding a string, a struct or an array (`origin := ORIGIN;`), a
// field or an element of one, or casts of them. Its bytes are written into
// the global's, a copy the global may change; a view of a constant array
// gets an array of its own, as a view's array literal does. A #run's baked
// value is constant data too (run.cpp), a baked view's included; a baked
// string's bytes are the global's own copy as well (lower.cpp's
// string_copy_global), where a written literal's stay read-only.
//
// A value converted to an Any (Ast.to_any, spec 3.16) isn't known, for
// now, though it may be a constant: the Any holds the value's address, a
// place's or a copy's, which only the code doing the conversion gives it
// for now, and a global's value runs none. "a global's value must be known
// while compiling, for now", at the value, in a literal too (any : Any =
// 7;, Holder.{a = 5}).
//
// The linker writes such an address as it is, with nothing added
// (lower.cpp's constant_bytes), so it may not be moved on the way through
// a using field (address_moves): for W :: cast(*Player) S.data,
// `g : *Entity = W;` is "a global's value must be known while compiling,
// for now", where a body's `l : *Entity = W;` moves it to W's entity
// field.
//
// A value that needs a #run or a size with no value says nothing more: the
// mistake that left it none was said (has_failed_run).
// t is the type of the slot the value goes into, the global's or a
// literal's field's or element's; null when it isn't known, after an
// error in the literal.
static bool check_global_value(Checker *c, Ast *value, Type *t) {
    if (value->to_any != ANY_NONE) {
        if (!has_failed_run(value)) {
            ast_error(c->diag, value, "a global's value must be known while compiling, for now");
        }
        return false;
    }
    if (value->is_constant) return true;
    if (!value->type) return false;  // a value inside a literal whose own error was reported
    if (value->kind == AST_LITERAL && type_is_aggregate(value->type)) {
        Ast_Literal *literal = (Ast_Literal *)value;
        for (s64 i = 0; i < literal->values.count; i++) {
            Type *part = nullptr;
            if (value->type->kind == TYPE_ARRAY) {
                part = value->type->element;
            } else if (value->type->kind == TYPE_STRUCT && i < literal->fields.count && literal->fields[i] >= 0) {
                part = value->type->fields[literal->fields[i]].type;
            }
            if (!check_global_value(c, literal->values[i], part)) return false;
        }
        return true;
    }
    Ast *data;
    bool address = literal_address(value) || procedure_address(value) || type_info_address(value);
    if (address && !address_moves(value, t)) return true;
    if (!address && constant_data(value, &data)) return true;
    if (has_failed_run(value)) return false;
    ast_error(c->diag, value, "a global's value must be known while compiling, for now");
    return false;
}

static void check_global_var(Checker *c, Ast_Var *var) {
    if (check_var_value(c, var)) check_global_value(c, var->value, var->type);
}

// Whether e is known while compiling, as a literal's value of constant
// data must be (constant_data). A value converted to an Any isn't, though
// it may be a constant: the Any holds an address, the value's own or its
// copy's.
static bool is_known(Ast *e) {
    Ast *data;
    if (e->to_any != ANY_NONE) return false;
    return e->is_constant || procedure_address(e) || literal_address(e) || type_info_address(e) ||
           constant_data(e, &data);
}

// Whether e is a field or an element of constant data whose literal gave
// the part it's taken of a value of the wrong type, as Line.{a = 5}.a.x's
// gave its a: reported where the value didn't convert, and so no data
// (constant_data).
static bool part_of_mistyped(Ast *e) {
    Ast *operand = nullptr;
    if (e->kind == AST_MEMBER && ((Ast_Member *)e)->index >= 0) operand = ((Ast_Member *)e)->operand;
    if (e->kind == AST_INDEX && ((Ast_Index *)e)->index->is_constant) operand = ((Ast_Index *)e)->operand;
    Type *t = operand ? operand->type : nullptr;
    if (!t || (t->kind != TYPE_STRUCT && t->kind != TYPE_ARRAY)) return false;
    Ast *whole;
    if (!constant_data(operand, &whole) || !whole) return false;
    return whole->kind != AST_LITERAL || whole->type != t;
}

// Whether e is a value converted to an Any (Ast.to_any), or a cast of one
// to Any (cast(Any) 5): an Any, holding an address only the code doing the
// conversion gives it (spec 3.16), which no constant can hold.
static bool holds_converted_any(Ast *e) {
    return e->to_any != ANY_NONE || (e->kind == AST_CAST && ((Ast_Cast *)e)->value->to_any != ANY_NONE);
}

// The first value inside e, which isn't known while compiling, that isn't
// either: through a cast, a field's struct, an element's array or string,
// and a literal's values, to the first that isn't (spec 4.2), so in
// cast(Holder) Holder.{n = count} or int.[1, count][0] it's count. e
// itself when none of them is: what it's made of is known, but not it,
// and when it's converted to an Any (holds_converted_any): the 5 in
// cast(Holder) Holder.{a = 5}, cast(Any) 5 as a whole. Null for a value
// with no type, whose own error was reported, and for a field or an
// element of a part a literal gave the wrong type, reported too
// (part_of_mistyped).
static Ast *unknown_part(Ast *e) {
    for (;;) {
        if (!e->type || part_of_mistyped(e)) return nullptr;
        if (holds_converted_any(e)) return e;
        Ast *inner = nullptr;
        if (e->kind == AST_CAST) inner = ((Ast_Cast *)e)->value;
        if (e->kind == AST_MEMBER) inner = ((Ast_Member *)e)->operand;
        if (e->kind == AST_INDEX) inner = ((Ast_Index *)e)->operand;
        if (e->kind == AST_LITERAL) {
            Ast_Literal *literal = (Ast_Literal *)e;
            for (s64 i = 0; i < literal->values.count && !inner; i++) {
                if (!is_known(literal->values[i])) inner = literal->values[i];
            }
        }
        if (!inner || is_known(inner)) return e;
        e = inner;
    }
}

// "the value of constant 'N' isn't known while compiling", at `value`, the
// constant's own value or a value inside it, or at the first value inside
// that isn't (unknown_part). A value converted to an Any is "a constant's
// pointer can only be null or a string literal's address" instead, as it
// is where check_constant_value meets it. Nothing when it needs a #run or a
// size with no value, whose mistake was said (has_failed_run).
static void report_unknown_constant(Checker *c, Ast_Const *constant, Ast *value) {
    if (has_failed_run(value)) return;
    Ast *part = unknown_part(value);
    if (!part) return;
    if (holds_converted_any(part)) {
        ast_error(c->diag, part, "a constant's pointer can only be null or a string literal's address");
        return;
    }
    ast_error(c->diag, part, "the value of constant '" STR_FMT "' isn't known while compiling",
              STR_ARG(constant->name));
}

// `value`, for a slot of type t in constant `constant` (its own value, or a
// field or element inside it), checked against spec 4.2; false after
// reporting the first value that isn't constant data. t is the slot's
// type, which may differ from the value's: a string literal in a *u8 field
// stays a string, an array literal in a view field is an array.
// - A written value never puts a view in a constant, though its array
//   would be constant data: it would see memory of its own, a copy for
//   each use or one that isn't read-only. "a constant can't hold a view;
//   only a string or an array can be one". A #run's baked view is the one
//   a constant may hold, its elements read-only (lower.cpp): the #run's
//   value, or constant data reaching it (V2 :: V, IT :: T.items, a cast to
//   its own type), a value typed as the view whose data is the baked array
//   literal of its elements (Ast_Literal.is_baked). A #run's array, baked
//   too, is no view: a view of it is written, as a view of a written
//   array is.
// - A resizable array is never a value a constant may hold: no literal
//   makes one, and a constant holds one only as a struct literal's left-out
//   field, zeroed, which is never checked here. A value in its slot, a
//   constant's field included (E :: H.items), is "a constant can't hold a
//   resizable array; no literal makes one" (spec 3.17).
// - A string, a struct or an array is a literal whose values are checked in
//   turn, a string literal, or anything else constant_data finds a value
//   for: a constant holding it, a field or an element of one, a cast. The
//   node holding that value is checked too, unless it's zero (left out) or
//   the value is a constant's name, checked already: a cast of a literal,
//   cast(Holder) Holder.{v = int.[1]}, isn't.
// - A pointer is null or a string literal's address: any cast (from a
//   number, a procedure's address or a pointer variable), a procedure's
//   address or a type's description's (type_info(T), spec 5.19) is "a
//   constant's pointer can only be null or a string literal's address";
//   so is a string literal's address moved through a using field
//   (address_moves: H :: Holder.{W}, for W :: cast(*Player) S.data and a
//   *Entity field); anything else isn't known.
// - A procedure value is a procedure (procedure_address) or null.
// - A number or a bool is is_constant.
// - A value converted to an Any, or cast to one (holds_converted_any, spec
//   3.16), is first of all "a constant's pointer can only be null or a
//   string literal's address": the Any holds its address, though the
//   value may be a constant, or a #run's.
// A value with no type had its own error, reported: nothing more is said.
// Nor about a value that didn't convert to its slot's type, or a literal
// whose values didn't all meet a field or an element (too many, a field
// named twice or not at all, an array's count missed).
// A #run's value is fine once it has one, but in a view's slot, where it
// must be a view: a baked one was judged when it was baked (run.cpp), and
// one that is its constant operand is that constant. Without one, its
// failure was said. A baked array literal gives all its elements, but of
// no size: none (run.cpp's bake_elements).
static bool check_constant_value(Checker *c, Ast_Const *constant, Ast *value, Type *t) {
    if (holds_converted_any(value)) {
        if (!has_failed_run(value)) {
            ast_error(c->diag, value, "a constant's pointer can only be null or a string literal's address");
        }
        return false;
    }
    if (value->kind == AST_RUN && (t->kind != TYPE_VIEW || !((Ast_Run *)value)->value)) {
        return ((Ast_Run *)value)->value != nullptr;
    }
    if (!value->type) return false;
    if (t->kind == TYPE_VIEW) {
        Ast *data;
        if (value->type->kind == TYPE_VIEW && constant_data(value, &data) && data && data->kind == AST_LITERAL &&
            ((Ast_Literal *)data)->is_baked) {
            return true;
        }
        ast_error(c->diag, value, "a constant can't hold a view; only a string or an array can be one");
        return false;
    }
    if (t->kind == TYPE_RESIZABLE) {
        if (!type_converts(value->type, t)) return false;  // reported
        ast_error(c->diag, value, "a constant can't hold a resizable array; no literal makes one");
        return false;
    }
    if (t == &type_string || t->kind == TYPE_STRUCT || t->kind == TYPE_ARRAY) {
        if (value->type != t) return false;  // it doesn't convert to the slot's type: reported
        if (value->kind == AST_LITERAL) {
            Ast_Literal *literal = (Ast_Literal *)value;
            if (t->kind == TYPE_ARRAY ? literal->values.count != t->count && !literal->is_baked
                                      : literal->fields.count != literal->values.count) {
                return false;
            }
            for (s64 i = 0; i < literal->values.count; i++) {
                Type *part = nullptr;
                if (t->kind == TYPE_ARRAY) {
                    part = t->element;
                } else {
                    s32 field = literal->fields[i];
                    if (field < 0) return false;
                    part = t->fields[field].type;
                }
                if (!part || !check_constant_value(c, constant, literal->values[i], part)) return false;
            }
            return true;
        }
        if (value->kind == AST_STRING) return true;
        Ast *data;
        if (constant_data(value, &data)) {
            return !data || value->kind == AST_NAME || check_constant_value(c, constant, data, t);
        }
        report_unknown_constant(c, constant, value);
        return false;
    }
    // It doesn't convert to the slot's type: reported. A string literal
    // reaches a pointer as its bytes' address, though its type stays string.
    // A pointer that might convert (Ast.might_convert) wasn't reported.
    if (!type_converts(value->type, t) && !(type_is_pointer(t) && literal_address(value)) && !value->might_convert) {
        return false;
    }
    if (type_is_pointer(t) || t == &type_null) {
        if (value->is_constant) return true;
        bool literal = literal_address(value);
        if (literal && !address_moves(value, t)) return true;
        if (literal || value->kind == AST_CAST || procedure_address(value) || type_info_address(value)) {
            ast_error(c->diag, value, "a constant's pointer can only be null or a string literal's address");
        } else {
            report_unknown_constant(c, constant, value);
        }
        return false;
    }
    if (t->kind == TYPE_PROC) {
        if (value->is_constant || procedure_address(value)) return true;
        report_unknown_constant(c, constant, value);
        return false;
    }
    if (value->is_constant) return true;
    report_unknown_constant(c, constant, value);
    return false;
}

// N :: e; the value must be known while compiling (spec 4.2), and the
// constant keeps it, with its type: untyped when e is, so N meets types as
// a literal does. A struct literal's type must be written: .{1, 2} meets
// none here, nor does .FREE meet an enum.
//
// A number, a bool or null folds into the constant's own is_constant and
// constant. A constant may also name a procedure (OP :: add;,
// procedure_address), of its procedure type: it keeps the procedure, and a
// use of it is that procedure, as the procedure's own name is, a call of it
// included. So its type must be the procedure's own: casts may end there,
// as cast((int, int) -> int) cast(*void) add does, but not reach it from
// another type, or OP(1, 2) would call add as add, while OP's value would
// say it takes one int: "'add' is a '(int, int) -> int', so a constant
// can't name it as a '(int) -> int'".
//
// Anything else is data, checked by check_constant_value: a string, a
// struct or an array of constant data, or a pointer to a string literal's
// bytes (GREETING :: cast(*u8) "hi";). The constant is marked is_data, and
// keeps the node holding its value (constant_data, or the pointer's
// literal), never is_constant: Ast.constant holds one scalar.
//
// A value that names a type (expr_names_type: a type's name, an alias's
// included, *X, a generic struct's instance, `Pair(int, int)`, or a type
// written where a value goes, `[]int`, `#type T`, a procedure type's
// alias's signature) makes the constant an alias (spec 3.22): the same
// type under a second name, checked as a type value (check_type_value, so
// a struct named there needs no layout), kept in an Ast_Alias at the
// constant's name (Ast_Const.alias), which every lookup finds in the
// constant's place (find_name, check_lookup), so it is a type wherever a
// generic procedure instance's type parameter is (spec 7.11, an
// Ast_Alias too). The constant's type is Type, and it has no value at run
// time: nothing lowers it. A built-in type's name always means the
// built-in type (resolve_written looks there first), so an alias named as
// one could never be named: "'u8' is a built-in type", at its name, and it
// is none. A name declared nowhere names no type: it's checked as a value,
// "unknown identifier 'Missing'".
static void check_const_value(Checker *c, Ast_Const *constant) {
    Ast *value = constant->value;
    if (expr_names_type(c, value)) {
        Type *aliased = check_type_value(c, value);
        if (aliased && type_from_name(constant->name)) {
            diag_error(c->diag, constant->pos, "'" STR_FMT "' is a built-in type", STR_ARG(constant->name));
            aliased = nullptr;
        }
        if (aliased) {
            Ast_Alias *alias = ast_new<Ast_Alias>(c->arena, AST_ALIAS, constant->pos);
            alias->name = constant->name;
            alias->aliased = aliased;
            constant->alias = alias;
        }
        constant->type = aliased ? &type_type : nullptr;
        return;
    }
    Type *t = check_value(c, value);
    if (t && type_waits_for_one(t)) {
        check_default_type(c, value);
        t = nullptr;
    }
    bool procedure = t && t->kind == TYPE_PROC;
    Ast_Proc *named = procedure ? procedure_address(value) : nullptr;
    if (named && named->type != t) {
        String its_name, as_name;
        check_type_names(c, named->type, t, &its_name, &as_name);
        ast_error(c->diag, value,
                  "'" STR_FMT "' is a '" STR_FMT "', so a constant can't name it as a '" STR_FMT "'",
                  STR_ARG(named->name), STR_ARG(its_name), STR_ARG(as_name));
        constant->type = nullptr;
        return;
    }
    constant->proc = named;
    if (procedure) {
        if (!value->is_constant && !named) {
            report_unknown_constant(c, constant, value);
            t = nullptr;
        }
    } else if (t && !check_constant_value(c, constant, value, t)) {
        t = nullptr;
    } else if (t && !value->is_constant) {
        constant->is_data = true;
        if (type_is_pointer(t)) {
            constant->data = literal_address(value);
        } else {
            constant_data(value, &constant->data);
        }
    }
    if (t && value->is_constant) {
        constant->is_constant = true;
        constant->constant = value->constant;
    }
    constant->type = t;
}

// A local constant, declared from here to the end of its block. Its value
// is worked out while compiling, never with the caller's context, so a
// #c_call body's having none (Checker.contextless) is nothing to it: one
// that needs a context isn't known while compiling, as in any body. It is
// worked out (RESOLVE_DONE) before any use finds it, as a top-level one is
// once resolve_global is done with it, so resolve_written takes one with no
// type as having had its mistake said.
static void check_const(Checker *c, Ast_Const *constant) {
    bool outer_contextless = c->contextless;
    c->contextless = false;
    check_const_value(c, constant);
    c->contextless = outer_contextless;
    constant->resolve = RESOLVE_DONE;
    declare(c, constant->name, constant);
}

// How far a global variable's, a top-level constant's, a struct's, a late
// field's type's (make_late_field), a signature's or a body's checking has
// got. A body is on c->resolving as its block, so it's told apart from its
// procedure's signature (check_body).
static Ast_Resolve *resolve_state(Ast *decl) {
    switch (decl->kind) {
    case AST_VAR: return &((Ast_Var *)decl)->resolve;
    case AST_CONST: return &((Ast_Const *)decl)->resolve;
    case AST_STRUCT: return &((Ast_Struct *)decl)->resolve;
    case AST_ENUM: return &((Ast_Enum *)decl)->resolve;
    case AST_FIELD: return &((Ast_Field *)decl)->resolve;
    case AST_PROC: return &((Ast_Proc *)decl)->resolve;
    case AST_BLOCK: return &((Ast_Block *)decl)->proc->body_resolve;
    default: RIG_ASSERT(!"not resolved where first needed"); return nullptr;
    }
}

// decl, found under way, closes a circle: it and every declaration needed
// since (the end of c->resolving) are in it, and are marked RESOLVE_CYCLE.
static void mark_circle(Checker *c, Ast *decl) {
    s64 i = c->resolving.count - 1;
    while (c->resolving[i] != decl) i--;
    for (; i < c->resolving.count; i++) *resolve_state(c->resolving[i]) = RESOLVE_CYCLE;
}

// The #modify block's check or run under way (Checker.modify_check) that
// began after decl, found under way, went on c->resolving: the outermost
// one, the first a use asked for; null when none did.
static Modify_Check *modify_in_circle(Checker *c, Ast *decl) {
    s64 i = c->resolving.count - 1;
    while (c->resolving[i] != decl) i--;
    Modify_Check *asked = nullptr;
    for (Modify_Check *m = c->modify_check; m && m->resolving > i; m = m->outer) asked = m;
    return asked;
}

// The first circle through decl, found under way, said: "'A' is defined in
// terms of itself", at `at`, `name` decl's. But a circle through a #modify
// block's check or run that began after decl (modify_in_circle) runs
// through the use of the generic that asked for it (spec 7.12): the
// block's code, or a type given to it, reaches its own generic's use, and
// decl is only on the way. That is said as such, "'Box' can't be used in
// its own #modify, which decides its instances", at the use, with its
// chain, as it is when the block's check or run comes first and the use
// finds it under way (check_generic.cpp's check_modify and
// modify_bindings): so which of them is checked first doesn't change what
// is said. It's said once (Modify_Check.said): a block that reads both
// `A :: B;` and `B :: size_of(Box(int));` finds each under way, and both
// circles run through the one use.
static void say_circle(Checker *c, Ast *decl, String name, Position at) {
    Modify_Check *asked = modify_in_circle(c, decl);
    if (!asked) {
        diag_error(c->diag, at, "'" STR_FMT "' is defined in terms of itself", STR_ARG(name));
        return;
    }
    if (asked->said) return;
    asked->said = true;
    String context = c->diag->context;
    c->diag->context = asked->context;
    report_used_in_own_modify(c, asked->name, asked->at);
    c->diag->context = context;
}

// A limit of the compiler (spec 6.1, MAX_DEPTH). A declaration worked out
// where it's first needed is worked out inside the one that needs it, on
// the stack: the checker recurses from a global's value into the constant
// it names, from a struct's layout into the struct it holds by value, and
// on, so a chain of a few thousand, each needing the next one declared
// after it, overflowed the stack. Each declaration in such a chain is a
// level below the one that needs it, and their own levels count too, as
// types and expressions inside each other do: a declaration starts a level
// below the deepest level of the type or value that needs it, wherever in
// it the name is, and its own levels go on from there. A global's or a
// constant's levels are its type's and value's together (Ast_Var.levels,
// Ast_Const.levels, from the parser); a struct's fields and a signature's
// types are worked out one at a time, so each counts on its own
// (Ast_Type.levels; layout_levels, check_signature), the deepest of them
// being the declaration's; and a body a #run reaches counts its blocks and
// the expressions in them together (Ast_Proc.body_levels, from the parser;
// check_reached_body). One worked out in its own turn, check()'s pass in
// source order, starts at 0. c->levels is where the next one starts.
//
// So in `A0 :: A1; A1 :: A2; ...`, a name being no level, A0 is at 0 and
// A1000 at 1000; A0 :: A1 + 1 is a level, so in a chain of those A1 is at
// 2. Declared the other way round, each is done in its turn before the
// next needs it, and the chain is any length.
//
// The declaration that would reach past MAX_DEPTH is "'A1001' is nested
// too deeply in the declarations that need it (more than 1000 levels)", at
// its name, once however many need it (c->too_deep), and isn't worked out
// there: what needed it gets no type, so says nothing more, and it's left
// to be worked out later, from 0, in its own turn, where its own mistakes
// are found. So a chain more than twice the limit long says so again,
// further on, and a circle longer than the limit is too deep before it
// closes, which is what's said about it.
//
// Opens declaration decl, its own levels `levels`, at c->levels: false
// after the message when it doesn't fit. Otherwise the levels below it
// are the next one's, until the caller sets c->levels back to *outer.
static bool open_declaration(Checker *c, Ast *decl, String name, s32 levels, s32 *outer) {
    *outer = c->levels;
    if (c->levels + levels > MAX_DEPTH) {
        bool said = false;
        for (s64 i = 0; i < c->too_deep.count; i++) said = said || c->too_deep[i] == decl;
        if (!said) {
            array_add(&c->too_deep, decl);
            diag_error(c->diag, decl->pos,
                       "'" STR_FMT "' is nested too deeply in the declarations that need it (more than %d levels)",
                       STR_ARG(name), MAX_DEPTH);
        }
        return false;
    }
    c->levels += levels + 1;
    return true;
}

// A global variable or a top-level constant, checked the first time it's
// needed: by the loop in check() that goes through them all in source
// order, or earlier, by a use in the value of one before it, or in a body a
// #run reaches (check_lookup calls this). So declarations at the top level
// can come in any order: in `A :: B + 1; B :: 2;`, checking A finds B,
// checks B there and then, and A is the constant 3.
//
// A value that needs itself, directly (`C :: C;`) or through others
// (`A :: B; B :: A;`), would make that endless. The resolve state breaks
// the circle: a use that finds the declaration still under way reports
// "'A' is defined in terms of itself", at its name, once (or a use of a
// generic in its own #modify, when the circle runs through one:
// say_circle). Every declaration in the circle, from A to the one whose
// value used it (the end of c->resolving), is then marked RESOLVE_CYCLE,
// and gives no type once done, so nothing more is said about any of them:
// not that a value isn't known while compiling (a global with a written
// type, `a : int = b; b : int = a;`, would otherwise keep it, and the value
// using it would be a typed value that isn't a constant), and not by the
// globals that use one, in the circle or out of it.
//
// A declaration can be in more than one circle. In `a : int = c + b;
// b : int = a; c : int = a;`, a -> c -> a closes first, while a's value is
// still under way; its value then goes on to b, whose value finds a again:
// a second circle, a -> b -> a. A circle through a declaration already
// found in one (marked RESOLVE_CYCLE) isn't reported, being the same
// tangle, but its declarations are marked all the same, from that one to
// the end of c->resolving, or b would keep its type and a global that used
// it (`d : int = b;`) would be told b's value isn't known. RESOLVE_CYCLE
// only ever means under way (a done declaration is RESOLVE_DONE, whatever
// it was), so finding one is finding a circle. A declaration that only
// leads into a circle (`first := a;` checked first) isn't in it, and keeps
// its own messages, though the circle's uses say nothing.
//
// Every global is resolved with no scopes open. Bodies checked in their
// own turn come after every global, but a body a #run reaches is checked
// where the #run is, in the declaration pass too, and its names would be
// in scope while a global or a constant it needs is worked out. So the
// scopes are set aside (leave_scopes), and a local's name can never leak
// into a global's value, nor a failed #if in that body keep an unknown name
// in it unsaid.
//
// Whether its check reported an error is kept (Ast_Var.had_errors,
// Ast_Const.had_errors): a #run that reaches it doesn't run.
static void resolve_global(Checker *c, Ast *decl) {
    Ast_Resolve *state = resolve_state(decl);
    if (*state == RESOLVE_DONE) return;
    if (*state == RESOLVE_UNDER_WAY || *state == RESOLVE_CYCLE) {
        // The first circle through decl is reported; one more through it
        // (already RESOLVE_CYCLE) is the same tangle, said once.
        if (*state == RESOLVE_UNDER_WAY) {
            String name = decl->kind == AST_VAR ? ((Ast_Var *)decl)->name : ((Ast_Const *)decl)->name;
            say_circle(c, decl, name, decl->pos);
        }
        mark_circle(c, decl);
        return;
    }
    bool is_var = decl->kind == AST_VAR;
    String name = is_var ? ((Ast_Var *)decl)->name : ((Ast_Const *)decl)->name;
    s32 outer;
    if (!open_declaration(c, decl, name, is_var ? ((Ast_Var *)decl)->levels : ((Ast_Const *)decl)->levels, &outer)) {
        return;
    }
    Outer_Scopes scopes = leave_scopes(c);
    *state = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, decl);
    s64 errors = c->diag->error_count;
    if (is_var) {
        check_global_var(c, (Ast_Var *)decl);
    } else {
        check_const_value(c, (Ast_Const *)decl);
    }
    bool had_errors = c->diag->error_count != errors;
    if (is_var) {
        ((Ast_Var *)decl)->had_errors = had_errors;
    } else {
        ((Ast_Const *)decl)->had_errors = had_errors;
    }
    c->resolving.count--;
    c->levels = outer;
    return_to_scopes(c, scopes);
    // In a circle, what was worked out came from a value that isn't one.
    if (*state == RESOLVE_CYCLE) {
        decl->type = nullptr;
        decl->is_constant = false;
        if (!is_var) {
            ((Ast_Const *)decl)->is_data = false;
            ((Ast_Const *)decl)->data = nullptr;
            ((Ast_Const *)decl)->alias = nullptr;
        }
    }
    *state = RESOLVE_DONE;
}

// Enums (spec 3.18). Each has its Type from the start (declare_top_level
// makes it with the top level's names), so a pointer can name it whatever
// the order. Its integer type, whose size, alignment and sign it has, is
// worked out where a struct's layout would be, where first needed
// (check_enum_type), and its members' values where first needed, as a
// global's value is (resolve_global): by its own turn in check()'s pass, or
// earlier, by Mode.FREE or a .FREE meeting it in a value checked before
// then, or by the walk of a #run that describes the enum
// (check_enum_values), its description holding them. A value that needs its
// own enum, through another enum's or a #run's, finds it under way: "'E' is
// defined in terms of itself", at the enum's name, once, and every member
// of every enum in the circle is then unknown, so nothing more is said
// about it or its uses. Its own body may name a member already worked out
// as E.X, which needs nothing more of it (find_enum_member).
//
// A member is found by its name in a table of the enum's own
// (Ast_Enum.member_index), so a switch naming every member of a large
// enum checks in time that grows with the members, not their square. The
// first lookup makes it, from every member, each name with its first
// member's index (a second of the name is check_enum_members' mistake),
// so it finds what looking through the members in order would, whether
// or not their values are worked out: in the enum's own body, whether
// the member found is visible yet is find_enum_member's to say, by its
// resolve. Its slots are the heap's, so the checker that made it frees it
// (Checker.indexed, free_checker_fields), and a later checker of the same
// tree, check() after a decider (they share the tree's enums,
// Operating_System among them), makes it again.

s32 enum_member_index(Checker *c, Ast_Enum *e, String name) {
    if (e->member_index.count == 0 && e->members.count > 0) {
        for (s64 i = 0; i < e->members.count; i++) {
            String key = e->members[i]->name;
            if (!table_get(&e->member_index, key)) table_put(&e->member_index, key, (s32)i);
        }
        array_add(&c->indexed, e);
    }
    s32 *index = table_get(&e->member_index, name);
    return index ? *index : -1;
}

// "N doesn't fit in 'u8'", at `at`, for N the number one above `below`,
// the value an enum's next member would have, past integer type t's range:
// for an enum, below is t's largest value; for an enum_flags, the next
// power of two less one, which may be well past t's largest (a signed
// type's, with a negative member before). Past every 64-bit number when
// below is the largest of them.
static void report_past_the_range(Checker *c, Position at, u64 below, Type *t) {
    String number = below == UINT64_MAX ? str("18446744073709551616")
                                        : string_printf(c->arena, "%llu", (unsigned long long)(below + 1));
    diag_error(c->diag, at, STR_FMT " doesn't fit in '" STR_FMT "'", STR_ARG(number), STR_ARG(type_name(c->arena, t)));
}

// An integer literal of `value`, at `at`, already checked: a constant of
// type t, value in its form. The value of a constant with none written: an
// enum's member without one (check_enum_members), the predeclared
// Operating_System's members (operating_system_member) and OS
// (declare_predeclared), so whatever reaches a constant's value finds one.
static Ast_Int *integer_literal(Arena *a, u64 value, Type *t, Position at) {
    Ast_Int *number = ast_new<Ast_Int>(a, AST_INT, at);
    number->value = value;
    number->type = t;
    number->is_constant = true;
    number->constant = value;
    return number;
}

// An enum's integer type, into its Type: its size, alignment and sign are
// that type's.
static void set_enum_integer(Type *t, Type *integer) {
    t->size = integer->size;
    t->align = integer->align;
    t->is_signed = integer->is_signed;
    t->underlying = integer;
}

// The type written after enum e's keyword, resolved once, where e's integer
// type is first needed: by a type that holds an e by value, as a struct's
// layout is (resolve_written, check_array_type), a size asked for
// (check_size_known), its members (check_enum_members), or its own turn in
// check()'s pass. An alias is the type it names (spec 3.22), so an enum over
// one is over int, as declare_top_level made it, only until then. Whatever
// reads an enum's Type.size, align, is_signed or underlying must have come
// through here, or it would read int's, and another the alias's type's.
//
// Anything but an integer type is "an enum's type must be an integer type,
// not 'float32'", at it, and the enum stays over int, its size unknown from
// here on (Type.size_unknown). Until then, and while it's resolved, its size
// is int's, so nothing is silent for want of it before the mistake is said;
// no alias of an integer type needs a size, so only a mistake reads that one.
// It's resolved as a pointer's target is (behind_pointer): a struct named
// there isn't laid out, it's only named. The mistake is said before returning
// to the scopes: it's the enum's own, so the chain of an instance that reads
// the size (enter_instance) doesn't follow it.
static void check_enum_type(Checker *c, Ast_Enum *e) {
    if (!e->type_expr || e->type_checked) return;
    e->type_checked = true;
    Outer_Scopes scopes = leave_scopes(c);  // its name is the top level's
    Type *written = resolve_written(c, e->type_expr, true);
    if (!written || written->kind != TYPE_INTEGER) {
        e->declared->size_unknown = true;
    } else {
        set_enum_integer(e->declared, written);
    }
    if (written && written->kind != TYPE_INTEGER) {
        diag_error(c->diag, e->type_expr->pos, "an enum's type must be an integer type, not '" STR_FMT "'",
                   STR_ARG(type_name(c->arena, written)));
    }
    return_to_scopes(c, scopes);
}

bool check_size_known(Checker *c, Type *t) {
    while (t->kind == TYPE_ARRAY) t = t->element;
    if (t->kind == TYPE_ENUM) check_enum_type(c, t->enum_decl);
    return !t->size_unknown;
}

// The members of enum e, in order, each a constant of its integer type
// (Type.underlying) once known, in a scope of the enum's own that each joins
// after its value is checked (declare: "'A' is already declared at
// PATH:L:C" for a second of a name), so a later value may name an earlier
// member as a plain constant (LAST :: C + 3, ALL :: A | B), and an outer
// name of the same is hidden from there on. Outside the body no scope
// holds them: Mode.FREE and .FREE reach them.
// - A value written is a constant expression that converts to the integer
//   type, as a typed constant's does ("300 doesn't fit in 's8'", at it; "a
//   value of type 'string' doesn't convert to 'u8' implicitly"); one not
//   known while compiling is "the value of constant 'X' isn't known while
//   compiling", at it.
// - An enum's member without one is the one before's plus one, the first 0;
//   an enum_flags', the lowest power of two above every value before it,
//   each read as unsigned at the type's width, the first 1. A value past
//   the type's range is "256 doesn't fit in 'u8'", at the member's name. It's
//   given an Ast_Int of its number as its value, as declare_predeclared
//   gives OS one, so whatever reaches a constant's value finds one.
// A member whose value had a mistake is unknown (no type), and so is a
// member without a value after it whose number depends on it; neither says
// more. The type written after the keyword is checked first
// (check_enum_type).
static void check_enum_members(Checker *c, Ast_Enum *e) {
    check_enum_type(c, e);
    Type *integer = e->declared->underlying;
    s32 width = (s32)integer->size * 8;
    u64 mask = width == 64 ? UINT64_MAX : ((u64)1 << width) - 1;
    u64 largest = integer->is_signed ? mask >> 1 : mask;  // the type's largest value
    bool next_known = true;  // the next member without a value can be worked out
    u64 previous = 0;        // the last member's value (an enum's)
    u64 highest = 0;         // the highest value so far, as unsigned at the width (an enum_flags')
    push_scope(c, e);
    for (s64 i = 0; i < e->members.count; i++) {
        Ast_Const *member = e->members[i];
        s64 errors = c->diag->error_count;
        bool known = false;
        u64 value = 0;
        if (member->value) {
            Type *t = check_value(c, member->value);
            if (t && type_waits_for_one(t)) {
                check_default_type(c, member->value);  // .FREE or .{...} meet no type here
            } else if (t && !check_convert(c, member->value, integer)) {
                report_no_conversion(c, member->value, integer);
            } else if (t && !member->value->is_constant) {
                report_unknown_constant(c, member, member->value);
            }
            known = member->value->type && member->value->is_constant && c->diag->error_count == errors;
            value = member->value->constant;
        } else if (next_known) {
            known = true;
            if (e->is_flags) {
                // The lowest power of two above `highest`: the bit above
                // its top one.
                s32 bit = 0;
                while (bit < 64 && (highest >> bit) != 0) bit++;
                value = bit < 64 ? (u64)1 << bit : 0;
                if (bit == 64 || value > largest) {
                    report_past_the_range(c, member->pos, bit == 64 ? UINT64_MAX : value - 1, integer);
                    known = false;
                }
            } else if (i == 0) {
                value = 0;
            } else if ((previous & mask) == largest) {
                report_past_the_range(c, member->pos, largest, integer);
                known = false;
            } else {
                value = previous + 1;  // within the type's range, so already its constant's form
            }
            if (known) member->value = integer_literal(c->arena, value, integer, member->pos);
        }
        member->resolve = RESOLVE_DONE;
        member->type = known ? integer : nullptr;
        member->is_constant = known;
        member->constant = known ? value : 0;
        next_known = known && (next_known || !e->is_flags);
        if (known) {
            previous = value;
            if ((value & mask) > highest) highest = value & mask;
        }
        declare(c, member->name, member);
    }
    pop_scope(c);
}

// The members' values of enum e, worked out the first time they're needed
// (above), with no scopes open but the enum's own (leave_scopes), as a
// global's value is. True once they are, each member known or not; false
// when e is under way, a circle, said here (as resolve_global says one),
// or nested too deeply to work out here (open_declaration, said).
static bool resolve_enum(Checker *c, Ast_Enum *e) {
    if (e->resolve == RESOLVE_DONE) return true;
    if (e->resolve == RESOLVE_UNDER_WAY || e->resolve == RESOLVE_CYCLE) {
        if (e->resolve == RESOLVE_UNDER_WAY) say_circle(c, e, e->name, e->pos);
        mark_circle(c, e);
        return false;
    }
    s32 levels = 0, outer;
    for (s64 i = 0; i < e->members.count; i++) {
        if (e->members[i]->levels > levels) levels = e->members[i]->levels;
    }
    if (!open_declaration(c, e, e->name, levels, &outer)) return false;
    Outer_Scopes scopes = leave_scopes(c);
    e->resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)e);
    check_enum_members(c, e);
    c->resolving.count--;
    c->levels = outer;
    return_to_scopes(c, scopes);
    // In a circle, what was worked out came from values that aren't any.
    if (e->resolve == RESOLVE_CYCLE) {
        for (s64 i = 0; i < e->members.count; i++) {
            e->members[i]->type = nullptr;
            e->members[i]->is_constant = false;
        }
    }
    e->resolve = RESOLVE_DONE;
    return true;
}

bool check_enum_values(Checker *c, Type *t) {
    return resolve_enum(c, t->enum_decl);
}

// Structs. Each has its Type from the start (check() makes it with the
// top level's names), so a pointer can name it whatever the order; its
// layout, C's (types.h), is worked out where first needed, by its own turn
// in source order or earlier, by a struct that holds it by value. Holding
// it needs its size, which needs its fields' sizes, and so on: a struct
// that holds itself, directly or through others, would never end, and is
// found as a global's circle is (resolve_global), by finding a struct under
// way.
//
// A pointer is 8 bytes whatever it points at, and a view 16 and a
// resizable array 40 whatever their elements are, so a field whose type
// holds a pointer, a view or a resizable array anywhere (*Node, []Tree,
// [2]*Tree, [][2]Tree, *[2]Node, [..]Tree) is a late field: laid out from
// what's written, without looking at what lies behind the pointer or in
// the view (late_layout), and its type made only once every struct is laid
// out (resolve_late_fields). So Node can hold a *Node, A a *B while B holds
// an A, and Tree a view of arrays of itself, as C's struct Node can hold a
// struct Node (*kids)[2]. Only what a struct holds by value, its other
// fields' types and its arrays' counts, is worked out while it's laid out.
//
// Structs, globals, constants and signatures are worked out in one pass,
// in source order (check()), each earlier where it's first needed: an
// array's count may name a global (or a constant naming one), which is
// then checked in the middle of a layout, and a global may come before the
// structs it uses. A field access in a global's value through a pointer
// lays its struct out then, if nothing had yet (check_layout); a struct
// literal or a field access there needs a late field's type before
// resolve_late_fields gets to it, and it's made then (make_late_field,
// check_late_field). A late field's type, a global's or a signature's can
// take a struct's Type before its layout is known (*Bad), and that layout
// may still fail (a circle, too big, a tag too small), leaving the struct
// no type; so such a type is made again at the end (made_again). A body a
// #run reaches is worked out in the pass too (check_reached_body), and its
// locals' types can take a struct behind a pointer the same way; those
// aren't made again, and what the body says of them stays said, as a
// global's value's does.

// The offset `offset` rounded up to a multiple of `align` (a power of 2).
static s64 align_up(s64 offset, s32 align) {
    return (offset + align - 1) & ~(s64)(align - 1);
}

// Whether a written type holds a pointer or a view: is one, or a resizable
// array (a view and more, spec 3.17), or a procedure type (its value, the
// address of code, is a pointer), or is an array of what holds one. Such a
// field is a late field.
static bool holds_pointer_or_view(Ast_Type *written) {
    Ast_Kind kind = written->kind;
    if (kind == AST_TYPE_POINTER || kind == AST_TYPE_VIEW || kind == AST_TYPE_RESIZABLE || kind == AST_TYPE_PROC) {
        return true;
    }
    if (written->kind == AST_TYPE_ARRAY) return holds_pointer_or_view(written->element);
    return false;
}

// The size and alignment of a type that holds a pointer or a view
// (holds_pointer_or_view), from what's written, before the type is made: a
// pointer or a procedure value is 8 bytes, a view 16, a resizable array
// RESIZABLE_SIZE (all aligned to 8), and an array N times its element's, at
// its element's alignment. Nothing behind a pointer, in a view or in a
// resizable array is looked at, so no struct is laid out here. An array's
// count is checked (array_count), and kept for the type; one that's wrong,
// said, takes no room: false, the size not known. One that makes the array
// too big takes none either, but true, as nothing is said yet: the type,
// made later, says it's too big, or, when what the array holds has a
// mistake, only that, which an #if on a size not known would hide.
static bool late_layout(Checker *c, Ast_Type *written, s64 *size, s32 *align) {
    if (written->kind != AST_TYPE_ARRAY) {
        RIG_ASSERT(written->kind == AST_TYPE_POINTER || written->kind == AST_TYPE_VIEW ||
                   written->kind == AST_TYPE_RESIZABLE || written->kind == AST_TYPE_PROC);
        *size = written->kind == AST_TYPE_VIEW        ? 16
                : written->kind == AST_TYPE_RESIZABLE ? RESIZABLE_SIZE
                                                      : 8;
        *align = 8;
        return true;
    }
    u64 count = 0;
    bool counted = array_count(c, written, &count);
    if (!late_layout(c, written->element, size, align)) counted = false;
    // Dividing, as check_array_type does, so the check can't overflow.
    if (!counted || (*size && count > (u64)(TYPE_MAX_SIZE / *size))) {
        *size = 0;
        return counted;
    }
    *size *= (s64)count;
    return true;
}

// The levels of field's type that its struct's layout reaches (MAX_DEPTH):
// all of a field held by value's; of a late field's, only the arrays it
// starts with, whose counts the layout needs (late_layout), so all of them
// when it starts with one, and none when it starts with a pointer, a view
// or a resizable array, which the layout doesn't look behind. An anonymous
// member's braces are a level (spec 3.19) above its deepest field's:
// worked out the first time it's asked, and kept (Ast_Field.levels), so
// asking for its outer members' doesn't walk it again.
static s32 layout_levels(Ast_Field *field) {
    if (field->anonymous) {
        if (!field->levels) {
            s32 deepest = 0;
            for (s64 i = 0; i < field->anonymous->fields.count; i++) {
                s32 levels = layout_levels(field->anonymous->fields[i]);
                if (levels > deepest) deepest = levels;
            }
            field->levels = deepest + 1;
        }
        return field->levels;
    }
    Ast_Type *written = field->type_expr;
    if (holds_pointer_or_view(written) && written->kind != AST_TYPE_ARRAY) return 0;
    return written->levels;
}

// The type of anonymous member `s` of struct type `outer` (spec 3.19): a
// struct or a union of its own, with no name, made once, by its outer's
// layout (lay_out), in its outer's arena (Type.arena), so the decider's
// and the checker's are one, as a declared struct's are. It's under way
// until its own fields are laid out.
static Type *make_anonymous_type(Type *outer, Ast_Struct *s) {
    Type *t = arena_new<Type>(outer->arena);
    t->kind = TYPE_STRUCT;
    t->align = 1;
    t->decl = s;
    t->arena = outer->arena;
    t->is_union = s->is_union;
    s->declared = t;
    s->resolve = RESOLVE_UNDER_WAY;
    return t;
}

// Whether `type` is one a using field takes (spec 3.21): a struct or a
// union, or one pointer to one, whose fields its struct then reaches as its
// own. A tagged union, or a pointer to one, is "'using' can't reach into a
// tagged union, 'Shape': its members are read in a switch", since its
// fields would be reached outside the switch that knows which member it
// holds; anything else, a number, an enum, an array, a pointer to a
// pointer, a view or a procedure type, "'using' needs a struct or a pointer
// to one, not 'int'", each at `pos`: the type as `written`, or a '..'
// parameter's '..', which made its view. A type that is unknown (null: an
// error, said, or a declaration given up on or missing) may be one when a
// name or an instance, or one pointer to either, is written. Its fields may
// then have any name: true, nothing said, and a name found nowhere else says
// nothing more where the field is reached (find_through_using). Written as
// anything else, [2]Gone, or as a built-in type, void, it can't be one,
// whatever Gone is: false, nothing said. Refused, the field is an ordinary
// one.
static bool using_takes(Checker *c, Ast_Type *written, Position pos, Type *type) {
    if (!type) {
        if (written->kind == AST_TYPE_POINTER) written = written->pointee;
        if (written->kind == AST_TYPE_NAME) return written->qualifier.count || !type_from_name(written->name);
        return written->kind == AST_TYPE_INSTANCE;
    }
    Type *s = type_is_pointer(type) ? type->pointee : type;
    if (s->kind == TYPE_STRUCT && s->is_tagged) {
        diag_error(c->diag, pos,
                   "'using' can't reach into a tagged union, '" STR_FMT "': its members are read in a switch",
                   STR_ARG(type_name(c->arena, s)));
        return false;
    }
    if (s->kind == TYPE_STRUCT) return true;
    diag_error(c->diag, pos, "'using' needs a struct or a pointer to one, not '" STR_FMT "'",
               STR_ARG(type_name(c->arena, type)));
    return false;
}

// The struct or union of size 0 that a field of type `type` holds by value
// (Type.empty_inside), itself or at any depth inside it, under any arrays,
// whatever their counts ([0]Empty too): null when it holds none, and for a
// type that was an error (null). A late field, behind a pointer or a view,
// has no type yet (null here), and holds none. A [0]T of any other T holds
// none: it takes no room, aligned as a T, as C's zero-length array does on
// both systems. Kept in each struct's Type as it's laid out, from its
// fields' (laid out before it), so a deep nest is never walked again. One
// whose size isn't known isn't of size 0 (type_is_empty).
static Type *empty_held_by(Type *type) {
    while (type && type->kind == TYPE_ARRAY) type = type->element;
    if (!type || type->kind != TYPE_STRUCT) return nullptr;
    return type_is_empty(type) ? type : type->empty_inside;
}

// Struct s's fields, offsets, size and alignment, into its Type: each field
// at the next offset that is a multiple of its alignment, the struct's
// alignment its largest field's (1 when it has none), its size rounded up to
// that, so in an array (or another struct) every copy stays aligned. A
// union's members (spec 3.19) are all at offset 0, its alignment its
// largest member's, its size its largest member's rounded up to that: C's
// layout, so a union of a [5]u8 and a u32 is 8 bytes. A tagged union's
// members (spec 3.20) are laid out as a union's, a void one taking no
// room, then moved past its tag by resolve_struct (lay_out_tag). A late
// field (holds_pointer_or_view) is laid out from what's written, its type
// made later; any other's type is worked out here. A field whose type was
// an error is kept, so its uses say nothing more, but takes no room. How
// much it should take isn't known, so nor is s's size (Type.size_unknown),
// nor that of anything holding an s by value; so with a field declared
// twice, which isn't kept (below), and a late one's wrong count. The first
// struct or union of size 0 a field holds, at any depth, is kept as s's
// Type.empty_inside (empty_held_by), which C can't take (spec 7.6).
//
// An anonymous member is a field with no name, of a type of its own made
// here (make_anonymous_type), whose fields are laid out first, as s's are;
// then it's placed as any field is. Its fields are reached as its outer
// struct's (check_find_member for a use, type_find_member for a literal),
// as C reaches them, so a name is declared once in all the braces of one
// top-level declaration, nested to any depth: `reachable` holds the named
// fields so far, in source order, from the top-level declaration's first.
// A field whose name is in it, in its own braces or in others', is "'x' is
// already declared at PATH:L:C", and isn't kept (Ast_Field.index -1),
// though a late one's type is still made, for its own mistakes; so the one
// field a name finds is the first declared. Anonymous members' empty names
// clash with nothing.
//
// A using field (spec 3.21) is laid out as any field is, one field holding
// its whole struct, or a pointer to one: nothing is flattened. Its
// Type_Field.is_using is set when its type is one using takes
// (using_takes), a late one's checked once made (make_late_field). The
// names it reaches are never checked here against the struct's own: they
// are found, or found ambiguous, where they're used (check_find_member).
//
// A field's type starts where the struct does, at `base`, so what it needs
// starts a level below its own levels (layout_levels; open_declaration),
// not below the deepest field's. An anonymous member's fields start a
// level below its braces.
static void lay_out(Checker *c, Ast_Struct *s, s32 base, Array<Ast_Field *> *reachable) {
    Type *t = s->declared;
    s64 end = 0;  // where the fields so far end; a union's largest member's size
    s32 align = 1;
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        field->index = -1;
        Type *type = nullptr;  // a late field's comes later
        s64 size;
        s32 field_align;
        if (field->anonymous) {
            type = make_anonymous_type(t, field->anonymous);
            lay_out(c, field->anonymous, base + 1, reachable);
            field->anonymous->resolve = RESOLVE_DONE;
            size = type->size;
            field_align = type_align(type);
        } else {
            field->is_late = holds_pointer_or_view(field->type_expr);
            Ast_Field *earlier = nullptr;
            for (s64 j = 0; j < reachable->count && !earlier; j++) {
                if (string_eq((*reachable)[j]->name, field->name)) earlier = (*reachable)[j];
            }
            if (earlier) {
                Position at = earlier->pos;
                diag_error(c->diag, field->pos, "'" STR_FMT "' is already declared at " STR_FMT ":%d:%d",
                           STR_ARG(field->name), STR_ARG(c->diag->files[at.file].path), at.line, at.col);
                t->size_unknown = true;
                continue;
            }
            array_add(reachable, field);
            c->levels = base + layout_levels(field) + 1;
            if (field->is_late) {
                if (!late_layout(c, field->type_expr, &size, &field_align)) t->size_unknown = true;
            } else {
                // A tagged union's member may be void, holding nothing:
                // size 0, alignment 1 (spec 3.20).
                type = s->is_tagged ? resolve_type_or_void(c, field->type_expr) : resolve_type(c, field->type_expr);
                size = type ? type->size : 0;
                field_align = type ? type_align(type) : 1;
            }
        }
        if (!field->is_late && (!type || !check_size_known(c, type))) t->size_unknown = true;
        // A tagged union's members are placed after its tag once all are
        // known (lay_out_tag), at 0 until then. A using field's type is
        // checked once it's made: a value one's here, a late one's by
        // make_late_field, which may still clear is_using.
        s64 offset = s->is_union || s->is_tagged ? 0 : align_up(end, field_align);
        bool is_using = field->is_using;
        if (is_using && !field->is_late) is_using = using_takes(c, field->type_expr, field->type_expr->pos, type);
        field->index = (s32)t->fields.count;
        array_add(&t->fields, Type_Field{field->name, type, offset, is_using});
        field->type = type;
        if (!t->empty_inside) t->empty_inside = empty_held_by(type);
        if (offset + size > end) end = offset + size;
        if (field_align > align) align = field_align;
    }
    t->align = align;
    t->size = align_up(end, align);
}

// Tagged union s's tag (spec 3.20), after lay_out laid its members out as a
// union's, all at 0: its tag's type, then the members moved past it. With
// no type written, the tag is the smallest unsigned type that holds every
// member's number, 0 to n - 1: u8 up to 256 members, u16 up to 65536,
// else u32. A written type is resolved as an enum's is (check_enum_type,
// behind a pointer: a struct named there isn't laid out), and may be any
// integer type, signed too, since a C library's tag is often an int;
// anything else is "a tagged union's tag must be an integer type, not
// 'float32'", at it, and the tag is then the default, the union's size not
// known (Type.size_unknown). It must hold n - 1: otherwise "a 'u8' tag
// can't count the 257 members of 'Big'", at it, and false: the union has no
// type, as one too big has none (resolve_struct).
//
// The tag is at 0; the members all at the tag's size rounded up to the
// largest member's alignment (1 when every member is void); the union's
// alignment the larger of the tag's and that; its size the members' offset
// plus the largest member's size, rounded up to the alignment. That's C's
// `struct { T tag; union { ... }; }`, so a C library reads it as its own.
static bool lay_out_tag(Checker *c, Ast_Struct *s) {
    Type *t = s->declared;
    s64 count = t->fields.count;
    Type *tag = type_from_name(str(count <= 256 ? "u8" : count <= 65536 ? "u16" : "u32"));
    if (s->tag_expr) {
        Type *written = resolve_written(c, s->tag_expr, true);
        t->size_unknown |= !written || written->kind != TYPE_INTEGER;
        if (written && written->kind != TYPE_INTEGER) {
            diag_error(c->diag, s->tag_expr->pos, "a tagged union's tag must be an integer type, not '" STR_FMT "'",
                       STR_ARG(type_name(c->arena, written)));
        } else if (written) {
            s32 width = (s32)written->size * 8;
            u64 largest = width == 64 ? UINT64_MAX : ((u64)1 << width) - 1;
            if (written->is_signed) largest >>= 1;
            if ((u64)(count - 1) > largest) {
                diag_error(c->diag, s->tag_expr->pos,
                           "a '" STR_FMT "' tag can't count the %lld members of '" STR_FMT "'",
                           STR_ARG(type_name(c->arena, written)), (long long)count, STR_ARG(s->name));
                return false;
            }
            tag = written;
        }
    }
    t->tag_type = tag;
    // lay_out made t the union of the members: its alignment is theirs, and
    // its size their largest rounded up to that, which, the members' offset
    // being a multiple of it too, rounds up to the same size as the largest
    // unrounded would.
    s32 members_align = t->align;
    s64 offset = align_up(tag->size, members_align);
    for (s64 i = 0; i < count; i++) t->fields[i].offset = offset;
    t->align = members_align > type_align(tag) ? members_align : type_align(tag);
    t->size = align_up(offset + t->size, t->align);
    return true;
}

// Struct s, laid out, done: its anonymous members, nested to any depth,
// have no type when s has none (a circle, too big, a tag too small), as
// nothing reaches them but through s.
static void finish_anonymous_members(Ast_Struct *s) {
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Struct *inner = s->fields[i]->anonymous;
        if (!inner) continue;
        if (!s->declared) inner->declared = nullptr;
        finish_anonymous_members(inner);
    }
}

// Whether the circle that `decl` closes (decl and every declaration needed
// since, to the end of c->resolving) runs through anything but a struct's
// layout (a global, a constant, a late field's type, a signature, an enum's
// values, or a body a #run reaches): a struct's size then depends on itself
// through a value (S :: struct { a: [g.count]int; } g : [2]S;), not by
// holding a copy of itself.
static bool circle_through_a_value(Checker *c, Ast *decl) {
    s64 i = c->resolving.count - 1;
    while (c->resolving[i] != decl) i--;
    for (; i < c->resolving.count; i++) {
        if (c->resolving[i]->kind != AST_STRUCT) return true;
    }
    return false;
}

// A struct's layout, worked out the first time it's needed; its type, or
// null when it contains itself: "'Node' contains itself; it can hold a
// pointer to itself, *Node", once per circle, at the struct whose layout was
// under way when the circle closed. When the circle runs through anything
// but a struct's layout (a global, a constant, a late field's type, a
// signature, an enum's values, or a body a #run reaches:
// circle_through_a_value), the struct doesn't hold itself, its size depends
// on itself: "'S' is defined in terms of itself", as for a global. Every
// struct in the circle then has no type (Ast_Struct.declared is null), so
// nothing more is said about it or its uses checked after; a struct that
// only holds one in a circle isn't in it, and keeps its type, the field that
// holds it having none. A global or a signature before it in source order
// may have taken it behind a pointer already (*Node), and what its value
// says, true of the pointer whatever the struct, stays said (`h : int = g;`
// with g a *Node); its type is then made again (made_again), so later uses
// say nothing. So may a local of a body a #run reaches before it, whose
// messages stay said too, but whose type isn't made again. A struct larger
// than any type may be (TYPE_MAX_SIZE), its fields each fine, is "'Huge' is
// too big", at its name, and has no type either; so has a tagged union
// whose written tag type can't count its members (lay_out_tag), and a
// struct instance's copy nested too deeply to be laid out where it's
// needed (open_declaration, said). A struct instance's copy whose generic
// said a mistake of its own (spec 3.23), the copy made while the
// generic's fields were still being checked, is never laid out: it has no
// type, says nothing, and nor do its uses.
static Type *resolve_struct(Checker *c, Ast_Struct *s) {
    if (s->resolve == RESOLVE_NOT_YET && s->instance && s->instance->structure == s &&
        !instance_may_be_laid_out(c, s->instance)) {
        s->resolve = RESOLVE_DONE;
        s->declared = nullptr;
    }
    // Done: laid out before, or just now, needed by a later field's type
    // as instance_may_be_laid_out checked it.
    if (s->resolve == RESOLVE_DONE) return s->declared;
    if (s->resolve == RESOLVE_UNDER_WAY || s->resolve == RESOLVE_CYCLE) {
        if (s->resolve == RESOLVE_UNDER_WAY && (circle_through_a_value(c, s) || modify_in_circle(c, s))) {
            say_circle(c, s, s->name, s->pos);
        } else if (s->resolve == RESOLVE_UNDER_WAY) {
            diag_error(c->diag, s->pos,
                       "'" STR_FMT "' contains itself; it can hold a pointer to itself, *" STR_FMT, STR_ARG(s->name),
                       STR_ARG(s->name));
        }
        mark_circle(c, s);
        return nullptr;
    }
    s32 levels = 0, outer;
    for (s64 i = 0; i < s->fields.count; i++) {
        if (layout_levels(s->fields[i]) > levels) levels = layout_levels(s->fields[i]);
    }
    if (!open_declaration(c, s, s->name, levels, &outer)) {
        // A struct instance's copy (spec 3.23) has no turn of its own to be
        // laid out in from 0: check()'s loop would lay it out again, and
        // its fields, holding a deeper instance, inner: Wrap(Wrap(T)), would
        // nest as deep again, saying so again, without end. Too deep, said,
        // it has no type, as a struct in a circle has none, and its uses
        // say nothing more.
        if (s->instance && s->instance->structure == s) {
            s->resolve = RESOLVE_DONE;
            s->declared = nullptr;
        }
        return nullptr;
    }
    // Its counts' names are the top level's, and an instance's bindings
    // (spec 3.23), its own only, as a procedure instance's signature sees
    // its own (resolve_signature); its mistakes are followed by its chain.
    Outer_Scopes scopes = leave_scopes(c);
    enter_instance(c, s->instance);
    s->resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)s);
    Array<Ast_Field *> reachable = {};
    lay_out(c, s, outer, &reachable);
    array_free(&reachable);
    bool counted = !s->is_tagged || lay_out_tag(c, s);
    c->resolving.count--;
    c->levels = outer;
    return_to_scopes(c, scopes);
    if (s->resolve == RESOLVE_CYCLE || !counted) {
        s->declared = nullptr;
    } else if (s->declared->size > TYPE_MAX_SIZE) {
        diag_error(c->diag, s->pos, "'" STR_FMT "' is too big", STR_ARG(s->name));
        s->declared = nullptr;
    }
    s->resolve = RESOLVE_DONE;
    finish_anonymous_members(s);
    return s->declared;
}

// The type of struct s's i-th field, a late one, made the first time it's
// needed: by a literal or a field access checked during the layouts
// (check_late_field), or else by resolve_late_fields once they're done. It
// may need a struct's layout (an array of structs behind a pointer, *[2]U),
// and that layout a global whose value needs this field's type again: a
// circle, found as a global's is, "'k' is defined in terms of itself", at
// the field, and every declaration in it is left without a type.
static void make_late_field(Checker *c, Ast_Struct *s, s64 i) {
    Ast_Field *field = s->fields[i];
    if (field->resolve == RESOLVE_DONE) return;
    if (field->resolve == RESOLVE_UNDER_WAY || field->resolve == RESOLVE_CYCLE) {
        if (field->resolve == RESOLVE_UNDER_WAY) say_circle(c, field, field->name, field->pos);
        mark_circle(c, field);
        return;
    }
    s32 outer;
    if (!open_declaration(c, field, field->name, field->type_expr->levels, &outer)) return;
    Outer_Scopes scopes = leave_scopes(c);  // its counts' names are the top level's
    enter_instance(c, s->instance);         // and its struct instance's bindings, as resolve_struct's
    field->resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)field);
    Type *type = resolve_type(c, field->type_expr);
    c->resolving.count--;
    c->levels = outer;
    return_to_scopes(c, scopes);
    if (field->resolve == RESOLVE_CYCLE) type = nullptr;
    field->resolve = RESOLVE_DONE;
    field->type = type;
    // A using field's type is checked now it's made (lay_out took it as
    // it was written); refused, the field is an ordinary one.
    bool is_using = field->is_using && using_takes(c, field->type_expr, field->type_expr->pos, type);
    // A field whose name was declared before it isn't in the type (lay_out).
    Type *t = s->declared;
    if (t && field->index >= 0) {
        t->fields[field->index].type = type;
        t->fields[field->index].is_using = is_using;
    }
}

bool check_layout(Checker *c, Type *t) {
    Ast_Struct *s = t->decl;
    if (!s) return true;
    if (s->resolve == RESOLVE_NOT_YET) resolve_struct(c, s);
    return s->resolve != RESOLVE_NOT_YET && s->declared == t;
}

// check_layout takes a struct under way as it is, its fields so far: a
// count may need a field laid out before it (`b: [g.*.a.count]int;`). A
// #run's code can't: it would be lowered with the struct's size not known
// yet, and only some of its fields. Its circle runs through the #run's code,
// a value, so it's said as one through a value is (resolve_struct), though
// the bodies the walk checked are done, off c->resolving, by the time it
// meets the struct.
//
// An anonymous member's type (spec 3.19) is never met under way: it's in
// its outer's fields, so reached at all, only once its own fields are laid
// out (lay_out), and a field of one still under way isn't found, a circle
// at its top-level declaration (check_member_under_way).
bool check_finished_layout(Checker *c, Type *t) {
    Ast_Struct *s = t->decl;
    RIG_ASSERT(!s || s->name.count || s->resolve == RESOLVE_DONE);
    if (s && (s->resolve == RESOLVE_UNDER_WAY || s->resolve == RESOLVE_CYCLE)) {
        if (s->resolve == RESOLVE_UNDER_WAY) say_circle(c, s, s->name, s->pos);
        mark_circle(c, s);
        return false;
    }
    return check_layout(c, t);
}

// Whether an anonymous member of struct s still being laid out, or one
// under way inside it, at any depth, holds a field named `name` already, in
// its type so far. Each level has one under way at most: lay_out works
// them out in turn.
static bool held_under_way(Ast_Struct *s, String name) {
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Struct *inner = s->fields[i]->anonymous;
        if (!inner || inner->resolve != RESOLVE_UNDER_WAY) continue;
        Array<s32> path = {};
        type_find_member(inner->declared, name, &path);
        bool held = path.count > 0;
        array_free(&path);
        return held || held_under_way(inner, name);
    }
    return false;
}

// An anonymous member is in its outer's fields only once its own are laid
// out (lay_out), since only then are its size and alignment known, and with
// them where it goes: so a field of one still under way, reached in one of
// its own counts (`b: [g.key.count]int`, or a #run's code), can't be found
// yet, though a named field before it could. The member's place depends on
// the count, a circle through a value, said as check_finished_layout says
// one.
bool check_member_under_way(Checker *c, Type *t, String name) {
    Ast_Struct *s = t->decl;
    if (!s || (s->resolve != RESOLVE_UNDER_WAY && s->resolve != RESOLVE_CYCLE)) return false;
    if (!held_under_way(s, name)) return false;
    if (s->resolve == RESOLVE_UNDER_WAY) say_circle(c, s, s->name, s->pos);
    mark_circle(c, s);
    return true;
}

bool check_late_field(Checker *c, Type *t, s32 index) {
    Ast_Struct *s = t->decl;
    if (!s || s->declared != t) return true;
    for (s64 i = 0; i < s->fields.count; i++) {
        if (!s->fields[i]->is_late || s->fields[i]->index != index) continue;
        if (s->resolve != RESOLVE_DONE) return false;
        make_late_field(c, s, i);
    }
    return true;
}

static Type *made_again(Type *t);

// Procedure type t, made again (made_again): the same signature of its
// parts made again, so null if any of them has no type now. A procedure
// type is never inferred, only written, so its parts nest only as deep as
// the program wrote them (MAX_DEPTH), and recursing through them is safe.
static Type *proc_made_again(Type *t) {
    Array<Type *> parts = {};
    bool fine = true;
    for (s64 i = 0; i < t->param_count + t->result_count; i++) {
        Type *part = made_again(i < t->param_count ? t->params[i] : t->results[i - t->param_count]);
        fine = fine && part;
        array_add(&parts, part);
    }
    Type *again = fine ? type_proc_of(parts.data, t->param_count, parts.data + t->param_count, t->result_count,
                                      t->is_c_call, t->is_variadic)
                       : nullptr;
    array_free(&parts);
    return again;
}

// Type t, made before every struct was laid out, made again now that they
// are: the same pointers, views, resizable arrays, arrays (the same
// counts: nothing is checked or said twice) and procedure types of what the
// structs in it have become, so null if one of those has no type now. A
// struct taken behind a pointer, in a view or in a resizable array before
// its layout (resolve_written's behind_pointer) may since have been found
// in a circle, or too big. Nothing else changes. In a loop: a type the
// checker infers has no limit to its levels (6.1).
static Type *made_again(Type *t) {
    Array<Type *> levels = {};  // t's pointers, views, resizable arrays and arrays, outermost first
    Type *inner = t;
    while (inner && (inner->kind == TYPE_POINTER || inner->kind == TYPE_VIEW || inner->kind == TYPE_RESIZABLE ||
                     inner->kind == TYPE_ARRAY)) {
        array_add(&levels, inner);
        inner = inner->kind == TYPE_POINTER ? inner->pointee : inner->element;
    }
    if (inner && inner->kind == TYPE_STRUCT && inner->decl) inner = inner->decl->declared;
    if (inner && inner->kind == TYPE_PROC) inner = proc_made_again(inner);
    for (s64 i = levels.count - 1; i >= 0 && inner; i--) {
        Type *level = levels[i];
        if (level->kind == TYPE_POINTER) {
            inner = type_pointer_to(inner);
        } else if (level->kind == TYPE_VIEW) {
            inner = type_view_of(inner);
        } else if (level->kind == TYPE_RESIZABLE) {
            inner = type_resizable_of(inner);
        } else {
            inner = type_array_of(inner, level->count);
        }
    }
    array_free(&levels);
    return inner;
}

// Procedure proc's signature made again (made_again): its parameters'
// types, its results' and its procedure type.
static void made_again_signature(Ast_Proc *proc) {
    for (s64 j = 0; j < proc->params.count; j++) proc->params[j]->type = made_again(proc->params[j]->type);
    for (s64 j = 0; j < proc->results.count; j++) proc->results[j]->type = made_again(proc->results[j]->type);
    proc->type = made_again(proc->type);
}

// The types of struct s's late fields, once every struct is laid out: made
// now (make_late_field), or, for one a literal or a field access needed
// during the layouts, made again (made_again), in case a struct it named
// behind a pointer, in a view or in a resizable array has no type now; its
// size can't have changed, so the layout stays. A struct in a circle has
// no type, but its late fields' types are still made, for their own
// mistakes. An anonymous member's late fields are its own struct's (spec
// 3.19), made in turn, as its fields come.
static void resolve_late_fields(Checker *c, Ast_Struct *s) {
    // A struct instance's copy whose generic said a mistake of its own
    // (spec 3.23) was never laid out (resolve_struct): it has no type, and
    // its late fields, the generic's, say nothing again.
    if (s->instance && s->instance->generic_struct->had_errors) {
        s->declared = nullptr;
        return;
    }
    Type *t = s->declared;
    for (s64 i = 0; i < s->fields.count; i++) {
        Ast_Field *field = s->fields[i];
        if (field->anonymous) resolve_late_fields(c, field->anonymous);
        if (!field->is_late) continue;
        if (field->resolve != RESOLVE_DONE) {
            make_late_field(c, s, i);
            continue;
        }
        field->type = made_again(field->type);
        if (t && field->index >= 0) t->fields[field->index].type = field->type;
    }
}

// Instance inst's type bindings made again (made_again), a procedure's or
// a struct's: a binding that has no type now (null) leaves every use of
// its name silent, as a parameter's does; an instance made from inside it
// names it in its chain as it was made (check_generic.cpp's
// instance_line). A constant binding's type, a number's, a bool's, an
// enum's or string, is never made again.
static void made_again_bindings(Ast_Instance *inst) {
    for (s64 k = 0; k < inst->bindings.count; k++) {
        if (inst->bindings[k]->kind != AST_ALIAS) continue;
        Ast_Alias *binding = (Ast_Alias *)inst->bindings[k];
        binding->aliased = made_again(binding->aliased);
    }
}

// Struct instance inst (spec 3.23) laid out, if it isn't yet, and its late
// fields made (resolve_late_fields), in check()'s passes: one only ever
// taken behind a pointer, or where a value goes, has had neither.
static void lay_out_instance(Checker *c, Ast_Instance *inst) {
    resolve_struct(c, inst->structure);
    resolve_late_fields(c, inst->structure);
}

// The type of an assignment's target, a place in memory (a variable, p.*,
// a field or an element), or null after reporting what else it is
// (check_addressable).
static Type *check_target(Checker *c, Ast *target) {
    return check_addressable(c, target, true) ? target->type : nullptr;
}

// "1 value", "2 values".
static String count_of_values(Checker *c, s64 n) {
    return string_printf(c->arena, "%lld value%s", (long long)n, n == 1 ? "" : "s");
}

// The value that `count` names or targets receive (spec 6.7): a call with
// exactly that many results, of a procedure or through a procedure value,
// which is returned; or null after reporting what it is instead:
// - not a call: "only a call can give several values, as in q, r :=
//   divmod(7, 2);";
// - a call of one that returns nothing: "'greet' returns nothing, so it has
//   no value", as anywhere a value is needed;
// - a call with another number of results: "'divmod' returns 2 values, but
//   3 names receive them".
// Each is said at the value. A value whose type is unknown says nothing
// more.
static Ast_Call *check_several_values(Checker *c, Ast *value, s64 count) {
    Type *t = check_value(c, value);
    if (!t) return nullptr;
    if (value->kind != AST_CALL) {
        ast_error(c->diag, value, "only a call can give several values, as in q, r := divmod(7, 2);");
        return nullptr;
    }
    Ast_Call *call = (Ast_Call *)value;  // a known type means its callee is known
    s64 results = call_result_count(call);
    if (results != count) {
        ast_error(c->diag, value, "'" STR_FMT "' returns " STR_FMT ", but %lld names receive them",
                  STR_ARG(callee_name(c, call)), STR_ARG(count_of_values(c, results)), (long long)count);
        return nullptr;
    }
    return call;
}

// q, r := divmod(7, 2); declares a variable per result, each of the type of
// the result it receives, in order. After an error each is still
// declared, with an unknown type, so its uses aren't reported too.
static void check_multi_var(Checker *c, Ast_Multi_Var *multi) {
    Ast_Call *call = check_several_values(c, multi->value, multi->vars.count);
    for (s64 i = 0; i < multi->vars.count; i++) {
        Ast_Var *var = multi->vars[i];
        var->type = call ? call_result_type(call, i) : nullptr;
        declare(c, var->name, var);
    }
}

// a, b = f(); the targets must be places in memory (check_target), f must
// return as many results, and each result converts to its target's type as
// a value assigned to it would ("a value of type 'int' doesn't convert to
// 'u8' implicitly", at the target), a *Player result into a *Entity target
// too (spec 3.21), or said to convert two ways (check_base_conversion), at
// the target as well. One that might convert if a using field's type were
// known (might_hold_base) says nothing, and its target's type is cleared:
// the walk of what a #run reaches stops there (check_run.cpp), so none
// lowers a result not converted. It stops at a target marked
// (Ast.might_convert) too, whose result would be moved by a guess.
static void check_multi_assign(Checker *c, Ast_Assign *assign) {
    Array<Type *> targets = {};
    for (s64 i = 0; i < assign->targets.count; i++) array_add(&targets, check_target(c, assign->targets[i]));
    Ast_Call *call = check_several_values(c, assign->value, assign->targets.count);
    for (s64 i = 0; call && i < targets.count; i++) {
        Type *from = call_result_type(call, i), *to = targets[i];
        if (!check_base_conversion(c, from, to, assign->targets[i])) continue;
        if (!type_converts(from, to)) {
            if (might_hold_base(from, to)) {
                assign->targets[i]->type = nullptr;
                continue;
            }
            String from_name, to_name;
            check_type_names(c, from, to, &from_name, &to_name);
            ast_error(c->diag, assign->targets[i],
                      "a value of type '" STR_FMT "' doesn't convert to '" STR_FMT "' implicitly", STR_ARG(from_name),
                      STR_ARG(to_name));
        }
    }
    array_free(&targets);
}

// x = e; converts e to x's type. x op= e; is x = x op e, so x and e must be
// what op takes (numbers for += -= *= /=, integers for the others), and e
// converts to x's type, as an untyped constant, a narrower integer or a
// float32 into a float64 does (a shift's amount: any integer). For an
// integer x, x /= 0 and x %= 0 are "division by zero", as x / 0 is, at the
// operator. A pointer x takes += and -= by an integer, which move it, and
// none of the others (check_pointer_move). A flags value takes |= &= ^= of
// its own type (spec 3.18), e converting to it as it would for x = e (.A
// and ~.B take it, 0 is the empty set); no other compound assignment takes
// an enum, which the operator says of x ("'+=' needs numbers, not 'Mode'"),
// a .NAME e having taken x's type first.
//
// x op= e whose typed x or e is a struct, a union or an enum calls the op=
// a program declares, given *x and e, or else is x = x op e with op's
// declared operator, x read once (spec 7.13, check_expr.cpp's
// choose_assign_operator); but a flags value's |=, &= and ^= of a value
// the built-in takes stay built in. With neither matching, the built-in
// operator says what it says. One decided there with neither call is
// unserved (Ast_Assign.unserved): a mistake was said in the use itself (at
// the op= or its operand e), at the declaration that would have served it,
// or at what lost the one that might have (Checker.lost_a_file), so it has
// no code, and a #run that reaches it doesn't run (spec 7.8).
static void check_assign(Checker *c, Ast_Assign *assign) {
    if (assign->targets.count > 1) {
        check_multi_assign(c, assign);
        return;
    }
    Ast *target = assign->targets[0];
    Type *to = check_target(c, target);
    Type *value = check_value(c, assign->value);
    if (!to || !value) return;
    if (assign->op == TOKEN_EQUAL) {
        if (!check_convert(c, assign->value, to)) report_no_conversion(c, assign->value, to);
        return;
    }
    if (choose_assign_operator(c, assign, to)) {
        assign->unserved = !assign->call && !assign->derived;
        return;
    }
    if (value == &type_untyped_literal) {
        check_default_type(c, assign->value);  // no built-in operator takes a struct
        return;
    }
    Token_Kind op = compound_operator(assign->op);
    bool bitwise = op == TOKEN_PIPE || op == TOKEN_AMP || op == TOKEN_CARET;
    if (bitwise && to->kind == TYPE_ENUM && to->is_flags) {
        if (!check_convert(c, assign->value, to)) report_no_conversion(c, assign->value, to);
        return;
    }
    if (value == &type_untyped_member) {
        // "'.A' needs an enum type, not 'int'" when x isn't an enum.
        check_convert(c, assign->value, to);
        value = assign->value->type;
        if (!value) return;
    }
    if (type_is_pointer(to) && (op == TOKEN_PLUS || op == TOKEN_MINUS)) {
        if (op == TOKEN_PLUS && type_is_pointer(value)) {
            diag_error(c->diag, assign->pos, "can't add two pointers");
        } else {
            check_pointer_move(c, to, assign->value, assign->pos, token_kind_name(assign->op));
        }
        return;
    }
    bool numbers = takes_floats(op);
    if (numbers ? !check_both_numbers(c, to, value, assign->pos, token_kind_name(assign->op))
                : !check_both_integers(c, to, value, assign->pos, token_kind_name(assign->op))) {
        return;
    }
    if (op == TOKEN_SHIFT_LEFT || op == TOKEN_SHIFT_RIGHT) {
        check_default_type(c, assign->value);
    } else if (!check_convert(c, assign->value, to)) {
        report_no_conversion(c, assign->value, to);
    } else if (to->kind == TYPE_INTEGER && is_division(op) && assign->value->is_constant &&
               assign->value->constant == 0) {
        diag_error(c->diag, assign->pos, "division by zero");
    }
}

// The values of a return refused, each checked for its own mistakes alone.
// A written type is a value in a #modify block (check_value's rule), so
// `return int, "a", 1;` there, or a deferred `return int;`, says only the
// return's mistake.
static void check_refused_return_values(Checker *c, Ast_Return *ret) {
    for (s64 i = 0; i < ret->values.count; i++) {
        Ast *value = ret->values[i];
        if (c->modify && expr_names_type(c, value)) {
            check_type_value(c, value);
        } else {
            check_expression(c, value);
        }
    }
}

static const char *const MODIFY_RETURNS =
    "a #modify block returns a bool, and may add a message, as in return T != string, \"sum needs numbers\";";

// return; return e; return a, b; against what the procedure returns: one
// value per result, each converting to its result's type. Another number
// of values is reported at the 'return', after the values' own mistakes
// are:
// - "'f' returns 's32', but this return gives no value" (one result);
// - "'g' returns nothing, but this return gives a value" ("... 2 values");
// - "'divmod' returns 2 values, but this return gives 1" ("gives none").
// A return of a call with as many results (return divmod(a, b);) is one
// value, the call's first result, so it doesn't count as several.
// In deferred code (spec 6.12) a return is refused, at the 'return': that
// code runs as its block is left, and leaves itself only by its end. Each
// of its values is still checked, so its own errors are said, but nothing
// compares it with the procedure's results.
//
// A #modify block (spec 7.12) returns a bool, and may add a message: `return
// b;` gives an empty one, a string "" made here at the return, so the
// return holds both values from here on. Any other count of values is "a
// #modify block returns a bool, and may add a message, as in return T !=
// string, \"sum needs numbers\";", at the 'return'. So is one value that
// is a call with several results, `return verdict(T);`, or a #run of one,
// `return #run verdict(true);`: it is one value, as above, so its message
// would be dropped, where a procedure with two results says it was given 1.
// That value is checked first, to know.
static void check_return(Checker *c, Ast_Return *ret) {
    if (c->deferring) {
        diag_error(c->diag, ret->pos, "can't return from a deferred statement");
        check_refused_return_values(c, ret);
        return;
    }
    Ast_Proc *proc = c->proc;
    s64 checked = 0;  // values checked here already, from the first
    if (proc->modify_of && ret->values.count == 1) {
        Ast *value = ret->values[0];
        Type *t = check_value(c, value);
        Ast *called = value;  // the expression whose result it is: a #run's, its operand's
        while (called->kind == AST_RUN && ((Ast_Run *)called)->operand) called = ((Ast_Run *)called)->operand;
        if (t && called->kind == AST_CALL && call_result_count((Ast_Call *)called) > 1) {
            diag_error(c->diag, ret->pos, "%s", MODIFY_RETURNS);
            return;
        }
        Type *result = proc->results[0]->type;
        if (t && !check_convert(c, value, result)) report_no_conversion(c, value, result);
        checked = 1;
        Ast_String *none = ast_new<Ast_String>(c->arena, AST_STRING, ret->pos);
        none->value = str("");
        array_add(&ret->values, (Ast *)none);
    }
    if (proc->modify_of && ret->values.count != 2) {
        check_refused_return_values(c, ret);
        diag_error(c->diag, ret->pos, "%s", MODIFY_RETURNS);
        return;
    }
    s64 want = proc->results.count, given = ret->values.count;
    if (want == given) {
        for (s64 i = checked; i < given; i++) {
            Ast *value = ret->values[i];
            Type *result = proc->results[i]->type;
            if (check_value(c, value) && !check_convert(c, value, result)) report_no_conversion(c, value, result);
        }
        return;
    }
    for (s64 i = 0; i < given; i++) check_expression(c, ret->values[i]);
    if (want == 0) {
        String values = given == 1 ? str("a value") : count_of_values(c, given);
        diag_error(c->diag, ret->pos, "'" STR_FMT "' returns nothing, but this return gives " STR_FMT,
                   STR_ARG(proc->name), STR_ARG(values));
    } else if (want == 1 && given == 0) {
        // An unknown result type was reported with the signature.
        Type *result = proc->results[0]->type;
        if (result) {
            diag_error(c->diag, ret->pos, "'" STR_FMT "' returns '" STR_FMT "', but this return gives no value",
                       STR_ARG(proc->name), STR_ARG(type_name(c->arena, result)));
        }
    } else {
        String values = given == 0 ? str("none") : string_printf(c->arena, "%lld", (long long)given);
        diag_error(c->diag, ret->pos, "'" STR_FMT "' returns " STR_FMT ", but this return gives " STR_FMT,
                   STR_ARG(proc->name), STR_ARG(count_of_values(c, want)), STR_ARG(values));
    }
}

static void check_block(Checker *c, Ast_Block *block);

// A block that is a statement, or a body of if, else or while: its own
// scope, so what it declares ends with it.
static void check_scoped_block(Checker *c, Ast_Block *block) {
    push_scope(c, block);
    check_block(c, block);
    pop_scope(c);
}

// The condition of an if or a while (`keyword` says which): a bool, since an
// integer isn't a condition (spec 6.1).
static void check_condition(Checker *c, Ast *condition, const char *keyword) {
    Type *t = check_operand(c, condition);
    if (t && t != &type_bool) {
        ast_error(c->diag, condition, "the condition of '%s' must be a bool, not '" STR_FMT "'", keyword,
                  STR_ARG(type_name(c->arena, t)));
    }
}

// Declares in the innermost scope, a loop's or a push_context's block's, or
// an if's or a switch's own (push_header_scope), the names `header`, what a
// statement's header has for its expression, would have declared, when it
// failed to parse (an Ast_Error, spec 9.2): `if x := f(); x > 0 {` x, each a
// guess, with no type, so its uses say nothing more, whatever x is around
// the statement. Nothing for any other header.
static void declare_header_names(Checker *c, Ast *header) {
    if (!is_broken_value(header)) return;
    Array<Ast_Var *> &names = ((Ast_Error *)header)->declares;
    for (s64 i = 0; i < names.count; i++) declare(c, names[i]->name, names[i]);
}

// Opens a scope for the names `header` would have declared, and declares
// them in it (declare_header_names), for an if or a switch, `owner`, whose
// names more than one block sees. Whether it did: with no names it opens
// none.
static bool push_header_scope(Checker *c, Ast *owner, Ast *header) {
    if (!is_broken_value(header) || ((Ast_Error *)header)->declares.count == 0) return false;
    push_scope(c, owner);
    declare_header_names(c, header);
    return true;
}

// An if and the else ifs after it, in a loop along the chain rather than by
// recursion (parse_if says why); each block is a scope of its own. An arm
// whose header failed declares its names in one more scope, the arm's
// (push_header_scope), open to the end of the chain: the else parts after
// it see them too, as C++'s and Go's do.
static void check_if(Checker *c, Ast_If *branch) {
    s64 outer = c->scopes.count;
    for (;;) {
        check_condition(c, branch->condition, "if");
        push_header_scope(c, branch, branch->condition);
        check_scoped_block(c, branch->then_block);
        Ast *rest = branch->else_part;
        if (!rest) break;
        if (rest->kind != AST_IF) {
            check_scoped_block(c, (Ast_Block *)rest);
            break;
        }
        branch = (Ast_If *)rest;
    }
    while (c->scopes.count > outer) pop_scope(c);
}

// An #if's condition (spec 4.9): a bool known while compiling. False after
// saying what's wrong: at condition->start, not a bool ("the condition of
// '#if' must be a bool, not 'int'"), or not known while compiling ("...
// must be known while compiling", unless it needs a #run or a size with no
// value, whose mistake was said: has_failed_run); or the condition's own
// error, which check_operand reports where it is (an unknown identifier at
// its name). In a #c_call body it needs no context, as a local constant's
// value doesn't (check_const).
static bool check_if_condition(Checker *c, Ast *condition) {
    bool outer_contextless = c->contextless;
    c->contextless = false;
    Type *t = check_operand(c, condition);
    c->contextless = outer_contextless;
    if (!t) return false;
    if (t != &type_bool) {
        ast_error(c->diag, condition, "the condition of '#if' must be a bool, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, t)));
        return false;
    }
    if (!condition->is_constant) {
        if (!has_failed_run(condition)) {
            ast_error(c->diag, condition, "the condition of '#if' must be known while compiling");
        }
        return false;
    }
    return true;
}

// Withdraws the errors of a condition, `failed`, that are said of a name
// that means something else now (Decided_Name.changed): one said at the
// name, one said of a value it's written in (its range, Diagnostic.end),
// and one said at the condition's own operator, the `==` of N == true, when
// the name is anywhere in the condition. The others stay: another
// mistake's, and those that nothing so plain ties to the name, said at an
// operator further in, or of a constant whose value names it.
static void withdraw_failed_condition(Checker *c, Failed_Condition *failed) {
    Ast *condition = failed->condition;
    Array<Decided_Name> &names = c->file->decided_names;
    // Mostly none has changed, and then there's nothing to look for.
    while (failed->noted < failed->noted_end && !names[failed->noted].changed) failed->noted++;
    for (s64 m = failed->said; m < failed->said_end; m++) {
        Diagnostic *said = &c->diag->messages[m];
        Position at = said->pos, start = at, end = said->end.line ? said->end : at;
        if (same_position(at, condition->pos)) {
            start = condition->start;
            end = condition->span_end;
        }
        for (s64 i = failed->noted; i < failed->noted_end; i++) {
            Decided_Name *name = &names[i];
            if (!name->changed || !(same_position(name->at, at) || within(c, name->at, start, end))) continue;
            array_add(&c->withdrawn_messages, m);
            break;
        }
    }
}

// Decides the chain `first` begins: each arm's condition in order until one
// is true, whose then_block is taken; none true, the last else (or none).
// Conditions after the true one aren't checked: they belong to what isn't
// taken. A condition that fails sets first->failed and takes none. Sets
// first->decided, first->taken and first->checked. Along the chain in a
// loop, as check_if (parse_if says why). In a generic's shadow, where a
// condition on T fails (T has no type there), the conditions after the one
// that failed are checked all the same, deciding nothing, so an editor
// links their names as it does the first's (names.h).
static void decide_if(Checker *c, Ast_If_Directive *first) {
    first->decided = true;
    first->checked = 0;
    Ast *part = first;
    while (part && part->kind == AST_IF_DIRECTIVE) {
        Ast_If_Directive *arm = (Ast_If_Directive *)part;
        first->checked++;
        s64 noted = c->file->decided_names.count, said = c->diag->messages.count;
        bool worked_out = check_if_condition(c, arm->condition);
        if (c->deciding && c->diag->messages.count > said) {
            array_add(&c->file->failed_conditions, {arm->condition, noted, c->file->decided_names.count, said,
                                                    c->diag->messages.count});
        }
        if (!worked_out) {
            first->failed = true;
            for (Ast *rest = ast_next_arm(arm); rest && in_shadow(c); rest = ast_next_arm(rest)) {
                first->checked++;
                check_if_condition(c, ((Ast_If_Directive *)rest)->condition);
            }
            return;
        }
        if (arm->condition->constant) {
            first->taken = arm->then_block;
            return;
        }
        part = arm->else_part;
    }
    first->taken = (Ast_Block *)part;
}

// In a generic's shadow, the branches of the #if chain `first` begins,
// which the shadow couldn't decide (an #if on T): each checked as an
// instance taking it would check it, but in a scope of its own, so what one
// declares is seen neither by the others nor after the #if, where the
// shadow has lost it (lose_branch_locals). That scope, and every one opened
// inside it, isn't kept (keeps_scopes): in an instance the branch is no
// scope, and in the shadow the code is no instance's. A name the branch
// reads that an earlier undecided branch may have declared stays unknown
// (shadow_unsure). What's said is withdrawn with the rest of the shadow's.
static void check_undecided_branches(Checker *c, Ast_If_Directive *first) {
    c->undecided++;
    for (Ast *arm = first; arm; arm = ast_next_arm(arm)) {
        Ast_If_Directive *directive = (Ast_If_Directive *)arm;
        Ast *last = ast_next_arm(arm) ? nullptr : directive->else_part;
        check_scoped_block(c, directive->then_block);
        if (last) check_scoped_block(c, (Ast_Block *)last);
    }
    c->undecided--;
}

// A body's #if: decide_if, then the taken branch's statements checked in the
// current scope (check_block, no push_scope): #if makes no scope, so what
// the branch declares is the enclosing block's. The branches not taken are
// never checked. A condition that failed checks no branch, so the locals a
// branch declares are declared nowhere: the rest of the body says nothing
// about them (Checker.lost_a_local), the condition's message being the only
// one; which they are is kept (lose_branch_locals). Such an #if is
// `failed`, and a #run that reaches it doesn't run (check_run.cpp's walk):
// with no branch, the body isn't the code that was written (issue #350).
//
// In a generic's shadow a condition on T fails, and every branch is
// checked (check_undecided_branches) before its locals are lost, so an
// editor links what in them doesn't depend on T (names.h).
static void check_if_directive(Checker *c, Ast_If_Directive *first) {
    decide_if(c, first);
    if (first->failed) {
        if (in_shadow(c)) check_undecided_branches(c, first);
        c->lost_a_local = true;
        lose_branch_locals(c, first);
    }
    if (first->taken) check_block(c, first->taken);
}

// A loop's body, with the loop the innermost one, for break and continue.
static void check_loop_body(Checker *c, Ast *loop, Ast_Block *body) {
    array_add(&c->loops, loop);
    check_block(c, body);
    c->loops.count--;
}

static void check_while(Checker *c, Ast_While *loop) {
    check_condition(c, loop->condition, "while");
    push_scope(c, loop);
    declare_header_names(c, loop->condition);
    check_loop_body(c, loop, loop->body);
    pop_scope(c);
}

// for a..b: the ends are integers that meet at a type as an arithmetic
// operator's operands do; untyped ends (for 0..9) make an int. That's the
// iterator's type. A range's numbers are made on the spot, so there's
// nothing for `for *` to point at: "'for *' needs an array, a view or a
// string, not a range", at the first end.
static Type *check_range(Checker *c, Ast_For *loop) {
    if (loop->by_pointer) {
        ast_error(c->diag, loop->first, "'for *' needs an array, a view or a string, not a range");
    }
    Type *first = check_operand(c, loop->first);
    Type *last = check_operand(c, loop->last);
    Type *t = nullptr;
    if (first && last && check_both_integers(c, first, last, loop->dots, "'..'")) {
        t = check_unify_numbers(c, loop->first, loop->last, loop->dots, "'..'");
        if (t && type_is_untyped(t)) {
            check_default_type(c, loop->first);
            check_default_type(c, loop->last);
            t = &type_int;
        }
    }
    return t;
}

// for a: a is an array, a view, a string or a resizable array (as its view,
// spec 3.17), worked out once, before the first iteration (lowering), and
// the iterator is each element in turn, a copy (a string's, each byte, a
// u8); for * a, a pointer to each, through which the body can change it. So
// `for * a` needs a's elements to have an address, as *a[i] does: an
// array's when the array has one (not a parameter's, nor a call's or a
// literal's: "can't take the address of 'a': it's a parameter"), a view's
// and a resizable array's always, and a string's unless it's part of a
// constant (constant_root), whose bytes are no place: "can't take the
// address of 'NAME': it's a constant". Anything else is "'for' needs a
// range, an array, a view or a string, not 'int'", at it.
static Type *check_sequence(Checker *c, Ast_For *loop) {
    Ast *sequence = loop->sequence;
    Type *t = check_operand(c, sequence);
    if (!t) return nullptr;
    if (t->kind != TYPE_ARRAY && !type_has_view_fields(t)) {
        check_default_type(c, sequence);  // `for 10` names the type 10 has: int
        ast_error(c->diag, sequence, "'for' needs a range, an array, a view or a string, not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, sequence->type)));
        return nullptr;
    }
    if (!loop->by_pointer) return t->element;
    bool constant_string = t == &type_string && constant_root(sequence);
    if ((t->kind == TYPE_ARRAY || constant_string) && !is_place(c, sequence, false)) return nullptr;
    // The iterator points into an array place's own memory.
    if (t->kind == TYPE_ARRAY) mark_address_taken(sequence);
    return type_pointer_to(t->element);
}

// A for loop, over a range or a sequence. it_index is an int, counting the
// iterations from 0. The iterator and it_index are declared in the body's
// own block, as parameters are in a procedure's, so the body can't declare
// them again, and they end with the loop. A named iterator is declared
// instead of it, so inside `for i: ...` an outer loop's it is still it.
// Both are read-only (name_is_place): for * changes an element through
// the iterator, never the iterator itself.
static void check_for(Checker *c, Ast_For *loop) {
    Type *t = loop->sequence ? check_sequence(c, loop) : check_range(c, loop);
    // Unknown after an error: the iterator's uses then say nothing more.
    loop->iterator->type = t;
    loop->index->type = &type_int;
    push_scope(c, loop);
    // Every loop has an it_index, so an iterator can't take that name; said
    // at the name, which is the user's mistake (declaring both would point
    // the "already declared" message at the 'for' instead). The body's
    // it_index is then the loop's index.
    if (string_eq(loop->iterator->name, loop->index->name)) {
        diag_error(c->diag, loop->iterator->pos, "a loop's iterator can't be called 'it_index'");
    } else {
        declare(c, loop->iterator->name, loop->iterator);
    }
    declare(c, loop->index->name, loop->index);
    // A header that failed to parse (an Ast_Error for what the loop goes
    // over, spec 9.2) declares the names it would have, `for i 0..9 {` i;
    // one whose iterator's name is missing (`for : 0..9 {`,
    // Ast_Error.might_declare) might have named any, so no name in the body
    // is unknown.
    bool outer_lost = c->lost_a_local;
    declare_header_names(c, loop->sequence);
    if (is_broken_value(loop->sequence) && ((Ast_Error *)loop->sequence)->might_declare) lose_a_local(c, {});
    check_loop_body(c, loop, loop->body);
    c->lost_a_local = outer_lost;
    pop_scope(c);
}

// break and continue act on the innermost loop around them. In deferred
// code (spec 6.12) that loop must be inside the deferred statement: one
// outside it would have the jump leave the deferred code, which leaves
// itself only by its end. "'break' can't leave a deferred statement", at
// the keyword, and the jump has no loop.
static void check_jump(Checker *c, Ast_Jump *jump) {
    const char *keyword = jump->kind == AST_BREAK ? "break" : "continue";
    if (c->loops.count == 0) {
        diag_error(c->diag, jump->pos, "'%s' is only allowed inside a loop", keyword);
        return;
    }
    if (c->deferring && c->loops.count <= c->defer_loops) {
        diag_error(c->diag, jump->pos, "'%s' can't leave a deferred statement", keyword);
        return;
    }
    jump->loop = c->loops[c->loops.count - 1];
}

static void check_statement(Checker *c, Ast *statement);

// defer S (spec 6.12): S is checked where the defer is, so it names what's
// in scope there, in a scope of its own, as a block statement is: what it
// declares (a deferred block's, or the taken branch of a deferred #if)
// ends with it. While it's checked, it's the innermost deferred statement,
// with the loops around it counted, for the refusals of return, break and
// continue (check_return, check_jump); a defer inside it is innermost in
// its turn, and the outer one is back after.
static void check_defer(Checker *c, Ast_Defer *d) {
    Ast_Defer *outer = c->deferring;
    s64 outer_loops = c->defer_loops;
    c->deferring = d;
    c->defer_loops = c->loops.count;
    push_scope(c, d);
    check_statement(c, d->statement);
    pop_scope(c);
    c->deferring = outer;
    c->defer_loops = outer_loops;
}

// push_context e { ... } (spec 6.13): the block runs with e as its context.
// e is checked where the push is, outside the block, so a #c_call body's
// push_context context { } has no context to push. It's a Context: a value
// that converts to one as a typed variable's value does (a .{...} takes the
// type), and anything else is "push_context needs a 'Context', not
// 'Allocator'", at it, a *Context too (p.* is the Context). A place's own
// address is pushed (is_place), anything else a copy. Without Preload there
// is no Context: "push_context needs Preload's 'Context', which the program
// doesn't have", at the keyword. Either way the block is checked, as a
// block statement, and inside it a #c_call body has the pushed context.
static void check_push_context(Checker *c, Ast_Push_Context *push) {
    Ast *e = push->context;
    Type *t = check_value(c, e);
    Type *context = c->file->context_type;
    if (!context) {
        diag_error(c->diag, push->pos, "push_context needs Preload's 'Context', which the program doesn't have");
    } else if (t && !check_convert(c, e, context)) {
        ast_error(c->diag, e, "push_context needs a 'Context', not '" STR_FMT "'",
                  STR_ARG(type_name(c->arena, e->type)));
    } else if (e->type) {
        push->is_place = expr_is_place(e);
        if (push->is_place) mark_address_taken(e);  // the place's own address is the context
    }
    bool outer_contextless = c->contextless;
    c->contextless = false;
    push_scope(c, push->block);
    declare_header_names(c, e);
    check_block(c, push->block);
    pop_scope(c);
    c->contextless = outer_contextless;
}

// Whether a switch can be on a value of type t (spec 6.14): an integer, an
// enum (flags included), a bool, a string or a pointer, *void included, or
// a tagged union (spec 3.20), on its tag (check_tagged_switch).
static bool is_switchable(Type *t) {
    return t->kind == TYPE_INTEGER || t->kind == TYPE_ENUM || t == &type_bool || t == &type_string ||
           type_is_pointer(t) || (t->kind == TYPE_STRUCT && t->is_tagged);
}

// Switch s's `case;`, k: its default, or "this switch already has a
// 'case;' at PATH:L:C", at k's 'case', after the first.
static void check_default_case(Checker *c, Ast_Switch *s, Ast_Case *k) {
    if (s->default_case) {
        Position at = s->default_case->pos;
        diag_error(c->diag, k->pos, "this switch already has a 'case;' at " STR_FMT ":%d:%d",
                   STR_ARG(c->diag->files[at.file].path), at.line, at.col);
    } else {
        s->default_case = k;
    }
}

// A list of names for a message, written into one buffer, not printed again
// for each name, so a list of many takes time that grows with it: each
// 'TYPE.NAME', between commas, the last two joined by " and ".
static String member_list(Checker *c, String type, Array<String> names) {
    Array<u8> list = {};
    for (s64 i = 0; i < names.count; i++) {
        String before = str(i == 0 ? "" : i == names.count - 1 ? " and " : ", ");
        String parts[] = {before, str("'"), type, str("."), names[i], str("'")};
        for (String part : parts) {
            for (s64 j = 0; j < part.count; j++) array_add(&list, part.data[j]);
        }
    }
    String text = string_copy(c->arena, {list.data, list.count});
    array_free(&list);
    return text;
}

// A switch on a tagged union, s->value of type t (spec 3.20), from
// check_switch: on its tag, each case naming a member, inside which `it`
// is that member.
//
// - A case's value is a member's name, .circle or Shape.circle
//   (tagged_member_named): anything else is "a tagged union's case names
//   one of its members, as in case .circle;", at its start, and a name t
//   has no member of "'Shape' has no member 'z'"; one that failed to
//   parse (an Ast_Error) is a mistake said already, so nothing more is
//   said of it. Ast_Case.member is the member's index (-1 for `case;` and
//   after a mistake); the value's type is t, with no constant: it's never
//   worked out at run time.
// - A member named twice is "'Shape.circle' already has a case at
//   PATH:L:C", at the later value, naming the first's start; a second
//   `case;` is check_switch's message.
// - Every member needs a case, unless there's a `case;`: the missing ones,
//   in member order, in one message at the 'if', "this switch doesn't
//   handle 'Shape.empty'; add its case or a 'case;'" ("... 'Shape.rect' and
//   'Shape.empty'; add their cases ..."). With every member and a `case;`
//   too, the `case;` runs only for a tag no member has, one C wrote. Missing
//   members are only looked for once every case's value checked with no
//   error (a case with one would make a second message about the member it
//   meant). covers_every_value is set when none is missing; checks_no_case
//   when there's no `case;`, since a tag no member has then finds no case,
//   a runtime error (spec 8.1). A switch with a mistake in a case's value,
//   or that doesn't handle every member, is `failed`: its message is the
//   only one (spec 6.11). #complete adds nothing. A union with no layout
//   (said) has its every case as after a mistake in its value.
// - #through can't end a case, "#through can't end a tagged union's case:
//   the next case's 'it' is another member", at it: each case sees only
//   its own member.
// - A case naming a member that isn't void declares `it` in the case's own
//   scope, which its statements share (Ast_Case.it, at the 'case'), as
//   check_for declares a loop's iterator in the loop's: of the member's
//   type, hiding any outer it (a loop's, an outer switch's), and hidden in
//   turn by a loop's or a switch's inside the case, while `it := 5;` among
//   the case's statements is "'it' is already declared at PATH:L:C". It's
//   the member in the union itself, no copy (lowering takes the switched
//   value's address once), so it's a place exactly when the switched value
//   is one (expr_is_place); when that's a parameter, a call, a constant or
//   a loop's iterator, it's read-only, as an iterator is (is_iterator):
//   "can't assign to 'it': it's a member of a switched value that isn't a
//   place". A void member's case and `case;` declare no it: there, it means
//   what it means around the switch. A case with a mistake in its value
//   declares one too, as check_for declares an iterator over a sequence
//   with an error, not in Ast_Case.it: of the member's type for a member
//   named twice (none for a void one), else of no type, so its uses add no
//   second message, nor reach an outer it.
static void check_tagged_switch(Checker *c, Ast_Switch *s, Type *t) {
    bool place = expr_is_place(s->value);
    // A case's it is then the member in the place itself, which *it may
    // pass on: that marks it, not the place, so the place is marked here.
    if (place) mark_address_taken(s->value);
    // A union reached only through a pointer may not be laid out yet, its
    // fields not filled in. With no layout (said), every case is as after
    // a mistake in its value.
    bool laid_out = check_layout(c, t);
    Array<Ast *> named = {};  // each member's first case's value, or null
    for (s64 i = 0; laid_out && i < t->fields.count; i++) array_add(&named, (Ast *)nullptr);
    bool cases_fine = laid_out;
    String type = type_name(c->arena, t);
    for (s64 i = 0; i < s->cases.count; i++) {
        Ast_Case *k = s->cases[i];
        k->member = -1;
        if (k->through.line) {
            diag_error(c->diag, k->through,
                       "#through can't end a tagged union's case: the next case's 'it' is another member");
        }
        if (!k->value) {
            check_default_case(c, s, k);
            check_scoped_block(c, k->block);
            continue;
        }
        // A value that failed to parse (Ast_Error, its error said) names no
        // member, and says so nowhere: it's as after a mistake in it.
        s32 member = laid_out && k->value->kind != AST_ERROR ? tagged_member_named(c, t, k->value) : -1;
        if (member == -2) {
            ast_error(c->diag, k->value, "a tagged union's case names one of its members, as in case .circle;");
        }
        Type *held = nullptr;  // the type of it; null after an error, so its uses say nothing
        if (member >= 0 && named[member]) {
            Position at = named[member]->start;
            ast_error(c->diag, k->value, "'" STR_FMT "." STR_FMT "' already has a case at " STR_FMT ":%d:%d",
                      STR_ARG(type), STR_ARG(t->fields[member].name), STR_ARG(c->diag->files[at.file].path), at.line,
                      at.col);
            held = t->fields[member].type;  // the member's, known: it means it
            member = -1;
        }
        if (member < 0) {
            cases_fine = false;
        } else {
            named[member] = k->value;
            k->member = member;
            check_late_field(c, t, member);
            held = t->fields[member].type;  // null after its own error
        }
        push_scope(c, k);
        if (held != &type_void) {
            Ast_Var *it = ast_new<Ast_Var>(c->arena, AST_VAR, k->pos);
            it->name = str("it");
            it->type = held;
            it->is_case_member = true;
            it->is_iterator = !place;
            if (member >= 0) k->it = it;
            declare(c, it->name, it);
        }
        check_block(c, k->block);
        pop_scope(c);
    }
    s->checks_no_case = !s->default_case;
    if (cases_fine) {
        Array<String> missing = {};
        for (s64 i = 0; i < t->fields.count; i++) {
            if (!named[i]) array_add(&missing, t->fields[i].name);
        }
        if (missing.count && !s->default_case) {
            diag_error(c->diag, s->pos, "this switch doesn't handle " STR_FMT "; add %s or a 'case;'",
                       STR_ARG(member_list(c, type, missing)), missing.count == 1 ? "its case" : "their cases");
        }
        s->covers_every_value = !missing.count;
        s->failed = missing.count && !s->default_case;
        array_free(&missing);
    } else {
        s->failed = true;
    }
    array_free(&named);
}

// The bytes of a string case's value, constant data (constant_data): a
// string literal's, or a #run's baked string's, or none when the value is
// a string field a constant's literal leaves out, the empty string.
static String case_bytes(Ast *value) {
    Ast *holder;
    constant_data(value, &holder);
    return holder && holder->kind == AST_STRING ? ((Ast_String *)holder)->value : String{};
}

// The key of a case's value of type t, a checked constant, in a switch's
// table of the values it has seen (check_switch): two values are the same
// when their keys are. A string's is its bytes, so `case NAME;` and `case
// "rig";` are the same; a scalar's the 8 bytes of its 64 bits
// (Ast.constant), so `case 1;` and `case ONE;` are, and two members
// sharing a value. Either way the bytes are the tree's, which outlasts
// the table.
static String case_key(Type *t, Ast *value) {
    if (t == &type_string) return case_bytes(value);
    return {(const u8 *)&value->constant, (s64)sizeof value->constant};
}

// if x == { case 1; ... } and if #complete x == { ... } (spec 6.14).
//
// x is checked once, as an operand (so .FREE and .{...} alone are
// reported), an untyped integer constant given its default type:
// `if 3 == {` is on an int. It must be is_switchable: "a switch needs an
// integer, an enum, a bool, a string, a pointer or a tagged union, not
// 'float64'", at it. A tagged union's switch is check_tagged_switch's.
// An untyped float isn't given its type first, so one too large for a
// float32 gets only that message, naming 'float32', as an if's condition
// does (check_condition). When x isn't switchable, the cases' values are
// checked against nothing but their own types (check_unmatched_case, so a
// .FREE among them says nothing more, nor Shape.circle), and the switch is
// `failed`, as one whose x had an error. Whenever the switch has no type
// to go by (x's error, or x not switchable, said; a #run's with no value,
// has_failed_run; or x failed to parse, spec 9.2), it might have been
// meant on a tagged union, whose cases each have an `it` (spec 3.20,
// 6.14), so each case declares a guessed `it`, of no type, whose uses say
// nothing more. Not in a generic's shadow (in_shadow), where a value of
// type T has no type but no error either, and an `it` around the switch, a
// for's, is the one its cases mean, as in every instance.
//
// Each case's value converts to x's type as an assignment's value does
// (check_convert: .FREE takes the enum, an untyped constant the integer
// type, null the pointer type), and must be known while compiling: an
// integer's, an enum's or a bool's is_constant; a string's constant data,
// whose bytes are compared; a pointer's null, the one pointer that's
// is_constant: a string literal's address has no number until the program
// is linked, so "a pointer's case can only be null, as in case null;", for
// any other value of a pointer switch; a member's name, .circle or
// Shape.circle, in a switch on a pointer to a tagged union is "'.circle'
// needs an enum type, not '*Shape'; write if p.* == {"
// (report_member_on_pointer). Any other value is "a case's value must be
// known while compiling". Neither the pointer's message nor that one is
// said of a value that needs a #run or a size with no value
// (has_failed_run), which might have been known; report_member_on_pointer's
// is, as its value's type is known. Never evaluated at run time. A case
// with no constant (a constant's or an enum member's whose declaration had
// an error, said there, or one of those messages) leaves lowering nothing
// to compare with, so a #run that reaches the switch doesn't run
// (check_run.cpp's walk, issue #350).
//
// Once a value checked with no error, it's looked up in a table of the
// values that did before it (case_key), each the first case to have it, so
// a switch of many cases checks in time that grows with their count, not
// its square: the same value twice is "this value already has a case at
// PATH:L:C", at the later, naming the first's start, as a name declared
// twice is written (declare). A second `case;` is "this switch already has
// a 'case;' at PATH:L:C", at its 'case'. `case;` may be anywhere.
//
// #complete takes an enum, but not an enum_flags, whose values are mostly
// combinations of its members, and 0, which none of its implicit members
// has: on anything else that a switch takes but a tagged union
// (check_tagged_switch), it's "#complete needs an enum, not 'int'" ("not
// the enum_flags 'Look'"), at it, and the cases are checked as without it,
// the switch `failed`, so its message is the only one (spec 6.11): a
// procedure whose cases all return gets no second message that it reaches
// its end. On an enum, once its members' values are known and every case's
// value checked with no error (a case with one would make a second message
// about the member it meant), each member's value, in declaration order,
// must be some case's: each value missing is named by the first member
// that has it, all in one message at the '#complete', "this switch is
// #complete, but 'Mode.FREE' and 'Mode.FREE_ALL' have no case". The
// members are looked up in the cases' table, each missing one put in it,
// so a later member sharing its value isn't named again. covers_every_value
// is set when none is missing; checks_no_case when there's no `case;`,
// since a value no member has (cast(Mode) 7) then finds no case, a runtime
// error (spec 8.1). A #complete switch that doesn't cover every value said
// why (a member missing, a case's error, an enum's), so it's `failed` too:
// its message is the only one (spec 6.11).
//
// Each case's statements are a block and a scope of their own
// (check_scoped_block), so two cases may declare one name. The names a
// value that failed to parse would have declared are in a scope around
// every case (push_header_scope), so the cases' values see them too. The
// switch is no loop: a break or continue in a case acts on the loop around it
// (check_jump).
static void check_switch(Checker *c, Ast_Switch *s) {
    Type *t = check_operand(c, s->value);
    if (t == &type_untyped_int) {
        check_default_type(c, s->value);
        t = s->value->type;
    }
    if (t == &type_null) {
        report_null_without_a_type(c, s->value);
        t = nullptr;
    } else if (t && !is_switchable(t)) {
        ast_error(c->diag, s->value,
                  "a switch needs an integer, an enum, a bool, a string, a pointer or a tagged union, not '" STR_FMT
                  "'",
                  STR_ARG(type_name(c->arena, t)));
        t = nullptr;
    }
    if (t && t->kind == TYPE_STRUCT) {
        check_tagged_switch(c, s, t);
        return;
    }
    s->failed = !t;
    bool complete = s->is_complete && t;
    if (complete && t->kind != TYPE_ENUM) {
        diag_error(c->diag, s->complete, "#complete needs an enum, not '" STR_FMT "'", STR_ARG(type_name(c->arena, t)));
        complete = false;
        s->failed = true;
    } else if (complete && t->is_flags) {
        diag_error(c->diag, s->complete, "#complete needs an enum, not the enum_flags '" STR_FMT "'",
                   STR_ARG(type_name(c->arena, t)));
        complete = false;
        s->failed = true;
    }

    Table<Ast *> seen = {};  // each value checked with no error, by case_key: its first case's
    bool cases_fine = true;  // every case's value checked with no error
    bool named = push_header_scope(c, s, s->value);
    for (s64 i = 0; i < s->cases.count; i++) {
        Ast_Case *k = s->cases[i];
        Ast *value = k->value;
        if (!value) {
            check_default_case(c, s, k);
        } else if (!t) {
            check_unmatched_case(c, value);
        } else {
            s64 errors = c->diag->error_count;
            // A switch on a pointer is on the pointer: a member's name on a
            // pointer to a tagged union means what it points at, `if p.* ==
            // {`, said before the name is checked as a value.
            bool checked = !report_member_on_pointer(c, value, t, nullptr, s) && check_value(c, value);
            if (checked && !check_convert(c, value, t)) report_no_conversion(c, value, t);
            bool fine = value->type && c->diag->error_count == errors;
            if (fine && type_is_pointer(t) && !value->is_constant) {
                if (!has_failed_run(value)) {
                    ast_error(c->diag, value, "a pointer's case can only be null, as in case null;");
                }
                fine = false;
            }
            Ast *holder;
            bool known = t == &type_string ? constant_data(value, &holder) : value->is_constant;
            if (fine && !known) {
                if (!has_failed_run(value)) {
                    ast_error(c->diag, value, "a case's value must be known while compiling");
                }
                fine = false;
            }
            if (fine) {
                String key = case_key(t, value);
                if (Ast **first = table_get(&seen, key)) {
                    Position at = (*first)->start;
                    ast_error(c->diag, value, "this value already has a case at " STR_FMT ":%d:%d",
                              STR_ARG(c->diag->files[at.file].path), at.line, at.col);
                    fine = false;
                } else {
                    table_put(&seen, key, value);
                }
            }
            cases_fine &= fine;
        }
        push_scope(c, k);
        // A switch with no type to go by, after its value's error (said, or
        // a #run's with no value: has_failed_run), or a value that failed to
        // parse (spec 9.2), might have been a tagged union's, whose cases
        // each have an `it`: declared here as a guess, with no type, its
        // uses say nothing more, and a case's own `it` wins over it
        // silently. A shadow's value of type T has no type and no error:
        // its cases mean the `it` around them, if any.
        if ((!t && !in_shadow(c)) || is_broken_value(s->value)) {
            Ast_Var *it = ast_new<Ast_Var>(c->arena, AST_VAR, k->pos);
            it->name = str("it");
            it->is_guess = true;
            declare(c, it->name, it);
        }
        check_block(c, k->block);
        pop_scope(c);
    }
    if (named) pop_scope(c);

    if (complete) {
        s->checks_no_case = !s->default_case;
        Ast_Enum *e = t->enum_decl;
        bool known = check_enum_values(c, t) && cases_fine;
        for (s64 i = 0; known && i < e->members.count; i++) {
            known = e->members[i]->type && e->members[i]->is_constant;
        }
        if (known) {
            // Each member whose value no case has, and no member before
            // it has: named once, by its first member, which goes in the
            // table so the members after it that share its value find it.
            Array<String> missing = {};
            for (s64 i = 0; i < e->members.count; i++) {
                Ast_Const *member = e->members[i];
                // The second of a name declared twice, said, which no case
                // can name.
                if (enum_member_index(c, e, member->name) != i) continue;
                String key = case_key(t, member);
                if (table_get(&seen, key)) continue;
                table_put(&seen, key, member);
                array_add(&missing, member->name);
            }
            if (missing.count) {
                diag_error(c->diag, s->complete, "this switch is #complete, but " STR_FMT " %s no case",
                           STR_ARG(member_list(c, e->name, missing)), missing.count == 1 ? "has" : "have");
            }
            s->covers_every_value = missing.count == 0;
            array_free(&missing);
        }
        s->failed |= !s->covers_every_value;
    }
    table_free(&seen);
}

Ast *pointer_declared_as_in_c(Ast *statement) {
    if (statement->kind == AST_ASSIGN) {
        Ast_Assign *assign = (Ast_Assign *)statement;
        if (assign->op != TOKEN_EQUAL || assign->targets.count != 1) return nullptr;
        statement = assign->targets[0];
    }
    if (statement->kind != AST_BINARY || ((Ast_Binary *)statement)->op != TOKEN_STAR) return nullptr;
    Ast *name = ((Ast_Binary *)statement)->right;
    while (name->kind == AST_UNARY && ((Ast_Unary *)name)->op == TOKEN_STAR) name = ((Ast_Unary *)name)->operand;
    return name->kind == AST_NAME ? name : nullptr;
}

// Declares `guess`, a name a statement not written as a declaration would
// have declared, but not over one visible there already, nor a built-in
// type's, which `int count = 5;` holds too and which is never the one meant.
static void declare_guess(Checker *c, Ast_Var *guess) {
    if (!type_from_name(guess->name) && !visible(c, guess->name, guess->pos)) declare(c, guess->name, guess);
}

static void check_statement(Checker *c, Ast *statement) {
    // `Player *p = null;`: "'Player' is a type, not a value" at the type, and
    // p is declared as a broken statement's name is (AST_ERROR, below). When
    // Player's own declaration failed, whatever it was, the product is checked
    // as any is, which says that p is unknown, and p is declared after it.
    if (Ast *name = pointer_declared_as_in_c(statement)) {
        Ast *product = statement->kind == AST_ASSIGN ? ((Ast_Assign *)statement)->targets[0] : statement;
        Ast *type = ((Ast_Binary *)product)->left;
        bool is_type = expr_names_type(c, type);
        Ast *decl = is_type ? nullptr : check_named_decl(c, type);
        if (is_type || (decl && is_broken_entry(decl))) {
            check_expression(c, is_type ? type : product);  // not check_value, which takes a type in a #modify block
            if (statement->kind == AST_ASSIGN) check_value(c, ((Ast_Assign *)statement)->value);
            Ast_Var *guess = ast_new<Ast_Var>(c->arena, AST_VAR, name->pos);
            guess->span_end = statement->span_end;  // visible from there, as any statement's (names.h)
            guess->name = ((Ast_Name *)name)->name;
            guess->is_guess = true;
            declare_guess(c, guess);
            return;
        }
    }
    switch (statement->kind) {
    case AST_VAR: check_var(c, (Ast_Var *)statement); break;
    case AST_CONST: check_const(c, (Ast_Const *)statement); break;
    case AST_MULTI_VAR: check_multi_var(c, (Ast_Multi_Var *)statement); break;
    case AST_ASSIGN: check_assign(c, (Ast_Assign *)statement); break;
    case AST_RETURN: check_return(c, (Ast_Return *)statement); break;
    case AST_BLOCK: check_scoped_block(c, (Ast_Block *)statement); break;
    case AST_IF: check_if(c, (Ast_If *)statement); break;
    case AST_IF_DIRECTIVE: check_if_directive(c, (Ast_If_Directive *)statement); break;
    case AST_WHILE: check_while(c, (Ast_While *)statement); break;
    case AST_FOR: check_for(c, (Ast_For *)statement); break;
    case AST_BREAK:
    case AST_CONTINUE: check_jump(c, (Ast_Jump *)statement); break;
    case AST_DEFER: check_defer(c, (Ast_Defer *)statement); break;
    case AST_PUSH_CONTEXT: check_push_context(c, (Ast_Push_Context *)statement); break;
    case AST_SWITCH: check_switch(c, (Ast_Switch *)statement); break;
    case AST_RUN:
        // A #run gives a value while compiling (spec 7.8), to be put where a
        // value goes; code run for its effect is a top-level #run. Not
        // checked further: it would run, for nothing.
        diag_error(c->diag, statement->pos, "#run in a body must be a value, as in x := #run f();");
        break;
    case AST_ERROR: {
        // A statement that failed to parse, its error said (spec 9.2): the
        // names it would have declared are, with no type, so their uses say
        // nothing more; each is a guess, which gives way to a declaration of
        // its name in this block, before or after it (declare), and to one
        // visible here already, in a block around or at the top level: the
        // statement wasn't written as a declaration, and `square 3;`, a
        // call's parentheses forgotten, means the procedure square, whose
        // later calls are checked still. After a broken #if, a header whose
        // keyword, an #if maybe, was forgotten or a declaration with no name
        // (Ast_Error.might_declare), any name may have been declared, as
        // after an #if whose condition failed (check_if_directive).
        Ast_Error *error = (Ast_Error *)statement;
        for (s64 i = 0; i < error->declares.count; i++) declare_guess(c, error->declares[i]);
        if (error->might_declare) lose_a_local(c, {});
        break;
    }
    default:
        // An expression, whose value is ignored (spec 6.7): only a call does
        // anything, so anything else is reported, unless it was already.
        if (check_expression(c, statement) && statement->kind != AST_CALL) {
            ast_error(c->diag, statement, "only a call can be a statement, for now");
        }
        break;
    }
}

// The block's statements, in the innermost scope, which the caller pushed.
static void check_block(Checker *c, Ast_Block *block) {
    for (s64 i = 0; i < block->statements.count; i++) check_statement(c, block->statements[i]);
}

// Whether statement s, or a statement inside it, is a break of `loop`. A
// break inside a nested loop is that loop's, so it doesn't count (the
// Ast_Jump says which loop it's for).
static bool breaks_out_of(Ast *s, Ast *loop) {
    switch (s->kind) {
    case AST_BREAK: return ((Ast_Jump *)s)->loop == loop;
    case AST_BLOCK: {
        Ast_Block *block = (Ast_Block *)s;
        for (s64 i = 0; i < block->statements.count; i++) {
            if (breaks_out_of(block->statements[i], loop)) return true;
        }
        return false;
    }
    // A push is its block (spec 6.13): a break in it leaves the loop around.
    case AST_PUSH_CONTEXT: return breaks_out_of(((Ast_Push_Context *)s)->block, loop);
    case AST_IF: {
        // Arm by arm along an else-if chain, in a loop (parse_if says why),
        // then the last else's block, if there is one.
        Ast *part = s;
        while (part && part->kind == AST_IF) {
            Ast_If *branch = (Ast_If *)part;
            if (breaks_out_of(branch->then_block, loop)) return true;
            part = branch->else_part;
        }
        return part && breaks_out_of(part, loop);
    }
    case AST_IF_DIRECTIVE: {
        // Only the taken branch is code: a break in another isn't there.
        Ast_Block *taken = ((Ast_If_Directive *)s)->taken;
        return taken && breaks_out_of(taken, loop);
    }
    case AST_WHILE: return breaks_out_of(((Ast_While *)s)->body, loop);
    case AST_FOR: return breaks_out_of(((Ast_For *)s)->body, loop);
    // A switch is no loop (spec 6.14): a break in any of its cases leaves
    // the loop around it.
    case AST_SWITCH: {
        Ast_Switch *sw = (Ast_Switch *)s;
        for (s64 i = 0; i < sw->cases.count; i++) {
            if (breaks_out_of(sw->cases[i]->block, loop)) return true;
        }
        return false;
    }
    // No other statement holds a break of `loop`, a defer included: a break
    // in deferred code is of a loop inside it, or refused (check_jump).
    default: return false;
    }
}

static bool reaches_end(Ast_Block *block);

// Whether control can go on past statement s, to what follows it. Not past
// a return; nor past a block, an if with an else, an #if, a push_context, a
// switch or a loop that can't reach its own end:
// - an if with an else, when neither branch reaches its end (else if: the
//   if that's the else part can't be got past either). Without an else,
//   the condition may be false, so it always may.
// - a while whose condition is the constant true, which only ends by a
//   break of its own (or never). Any other while, and every for, may run
//   zero times.
// - an #if (spec 4.9), when its taken branch can't: the #if is only that
//   branch's code. One that took none goes past, as an empty block does.
// - a switch (spec 6.14), when a value may find no case (it has no `case;`
//   and doesn't cover every value: only `case;`, #complete and a tagged
//   union's switch with a case for every member count, so a bool's switch
//   with both values and no `case;` goes past too), or when a case that
//   doesn't end with #through reaches its end. One ending with #through
//   goes on into the next case, which is judged in its turn.
// A break or continue leaves the block too, but goes on elsewhere in its
// loop; the rule is only asked about statements outside any loop body (a
// procedure's body, and the blocks, ifs, #ifs, pushes and switches' cases
// that end it) or about whole loops, so it never sees one.
// An if or a while whose condition was an error (its type unknown, or not
// bool), which check_condition reported, is taken not to go past, whatever
// its branches do; so is an #if any of whose chain's conditions failed
// (Ast_If_Directive.failed), which check_if_condition reported, a condition
// not known while compiling included; and so is a switch whose switched
// expression had an error, whose #complete was refused, that is #complete
// and doesn't cover every value, or that is a tagged union's with a case's
// error or a member it doesn't handle (Ast_Switch.failed), which
// check_switch (check_tagged_switch) reported. That's a policy,
// so the condition's message is the only one: for `while 1` (likely meant
// as `while true`) a missing-return message would be wrong, and for an if
// a real missing return shows up once the condition is fixed.
static bool goes_past(Ast *s) {
    switch (s->kind) {
    case AST_RETURN: return false;
    case AST_BLOCK: return reaches_end((Ast_Block *)s);
    // A push_context is its block (spec 6.13): it goes past when the block
    // reaches its end.
    case AST_PUSH_CONTEXT: return reaches_end(((Ast_Push_Context *)s)->block);
    case AST_IF: {
        // Arm by arm along an else-if chain, in a loop (parse_if says why):
        // control goes past the chain when an arm's condition may be false
        // with no else after it, or an arm's block reaches its end, or the
        // last else's block does.
        Ast *part = s;
        while (part->kind == AST_IF) {
            Ast_If *branch = (Ast_If *)part;
            if (branch->condition->type != &type_bool) return false;
            if (!branch->else_part || reaches_end(branch->then_block)) return true;
            part = branch->else_part;
        }
        return reaches_end((Ast_Block *)part);
    }
    case AST_IF_DIRECTIVE: {
        Ast_If_Directive *first = (Ast_If_Directive *)s;
        if (first->failed) return false;
        return !first->taken || reaches_end(first->taken);
    }
    case AST_SWITCH: {
        Ast_Switch *sw = (Ast_Switch *)s;
        if (sw->failed) return false;
        if (!sw->default_case && !sw->covers_every_value) return true;
        for (s64 i = 0; i < sw->cases.count; i++) {
            Ast_Case *k = sw->cases[i];
            if (!k->through.line && reaches_end(k->block)) return true;
        }
        return false;
    }
    case AST_WHILE: {
        Ast_While *loop = (Ast_While *)s;
        Ast *condition = loop->condition;
        if (condition->type != &type_bool) return false;
        bool forever = condition->is_constant && condition->constant == 1;
        return !forever || breaks_out_of(loop->body, loop);
    }
    // A defer too: it only registers its statement, which runs when the
    // block is left and can't leave itself but by its end (check_return,
    // check_jump), so control always goes past it (spec 6.11).
    default: return true;
    }
}

// Whether control can run off the end of the block, past its last
// statement to its '}' (goes_past). Only the last statement is looked at: a
// statement after a return or a `while true` is never run, but isn't an
// error either.
static bool reaches_end(Ast_Block *block) {
    if (block->statements.count == 0) return true;
    return goes_past(block->statements[block->statements.count - 1]);
}

// Into c->using_params, in order, the using parameters of proc (spec 3.21),
// whose fields its body, or its default values, name directly: each whose
// type is known and one using takes (check_signature cleared is_using
// otherwise, and said why, unless the type is unknown but written as one
// using never takes, [2]Gone, its own mistake said). One whose type is
// unknown may have a field of any name, so none is said to be unknown there
// (Checker.lost_a_local). Freed by return_to_scopes, or by check_defaults,
// which has no scopes of its own to return to.
static void add_using_params(Checker *c, Ast_Proc *proc) {
    for (s64 i = 0; i < proc->params.count; i++) {
        Ast_Param *param = proc->params[i];
        if (!param->is_using) continue;
        if (param->type) {
            array_add(&c->using_params, param);
        } else {
            c->lost_a_local = true;
        }
    }
}

// A procedure's body. Its parameters are in the body's own scope, so a
// local can't have a parameter's name. Its using parameters' fields
// (add_using_params) are named after them, before the top level's names
// (check_lookup).
//
// Checked in check()'s pass over the bodies, or earlier, where a #run
// reaches it (check_reached_body): inside another body, or inside a
// global's value in the pass before. So it's checked with a state of its
// own: the procedure, the scopes, the loops, the deferred statement
// (Checker.deferring) and lost_a_local of whatever was being checked are
// set aside, and back when it's done, as the levels are. While it's under
// way, its block is on c->resolving, so a #run that needs it then finds a
// circle.
// Whether its check reported an error is kept (Ast_Proc.had_errors): a
// #run that reaches it doesn't run.
//
// A body with a syntax error (Ast_Proc.syntax_error) is checked as any,
// its broken statements given up (an Ast_Error, or a declaration whose
// value is one), and its broken headers' expressions and switch cases'
// values, so its other errors are said. A broken statement might have
// returned, and so might the statements after a '}' the body is missing,
// read as the top level's, so the body isn't said to reach its end
// without a return. And it has errors, the parser's, whether its check
// says more or not: no #run runs it.
static void check_body(Checker *c, Ast_Proc *proc) {
    // An instance's body is its generic's (spec 7.11), whose names are
    // walked first, once (check_generic_names), so their mistakes are the
    // generic's, said with no instance chain. After one, the body isn't
    // checked: its errors would only say the walk's again. It has errors,
    // so a #run that reaches it doesn't run. A generic's shadow
    // (check_generic.cpp's check_generic_shadows), checked after every
    // instance's body, is checked whatever its generic's errors: it's
    // checked for an editor's links alone, and says nothing.
    if (proc->instance && !proc->instance->shadow) {
        Ast_Proc *generic = proc->instance->generic;
        if (generic->body_resolve == RESOLVE_NOT_YET) check_generic_names(c, generic);
        if (generic->had_errors) {
            proc->had_errors = true;
            proc->body_resolve = RESOLVE_DONE;
            return;
        }
    }
    Ast_Proc *outer_proc = c->proc;
    Outer_Scopes outer_scopes = leave_scopes(c);  // and lost_a_local
    Array<Ast *> outer_loops = c->loops;
    c->loops = {};
    // A body a #run in deferred code reaches isn't deferred code: its
    // returns and jumps are its own.
    Ast_Defer *outer_deferring = c->deferring;
    s64 outer_defer_loops = c->defer_loops;
    c->deferring = nullptr;
    c->defer_loops = 0;
    s32 outer_levels = c->levels;
    proc->body_resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)proc->body);
    s64 errors = c->diag->error_count;

    c->proc = proc;
    // A body is code that runs, so context is in it (spec 7.10); but C
    // calls a #c_call procedure with no context, so outside its pushes its
    // body has none (spec 7.6). main starts with Preload's
    // default_context, whatever it's marked, and so does the program's own
    // main in rig test's program (Ast_Proc.is_displaced_main).
    bool is_main = proc->is_program_main || proc->is_displaced_main;
    c->in_code = true;
    c->contextless = proc->is_c_call && !is_main;
    // An instance's body sees its bindings (spec 7.11), declared in its
    // scope as the parameters are, so a local can't take T's name there
    // either, though an inner block's may hide it.
    enter_instance(c, proc->instance);
    push_scope(c, proc);
    for (s64 i = 0; i < proc->params.count; i++) declare(c, proc->params[i]->name, proc->params[i]);
    if (proc->instance) {
        Array<Ast *> &bindings = proc->instance->bindings;
        for (s64 i = 0; i < bindings.count; i++) declare(c, binding_name(bindings[i]), bindings[i]);
    }
    // A #modify block's (spec 7.12): its variables, the generic's type and
    // constant parameters, declared in its scope as an instance's bindings
    // are, and its own rules hold in it (Checker.modify), but in what
    // leave_scopes sets it aside for.
    c->modify = proc->modify_of;
    if (proc->modify_of) {
        Array<Ast_Var *> &vars = proc->modify_of->vars;
        for (s64 i = 0; i < vars.count; i++) declare(c, vars[i]->name, vars[i]);
    }
    add_using_params(c, proc);
    check_block(c, proc->body);
    pop_scope(c);
    // main's results are reported by check() already: main returns nothing.
    if (proc->results.count && !is_main && !proc->syntax_error && reaches_end(proc->body)) {
        // "a value" for one result, "its values" for several: every path
        // returns all of them. A #modify block returns a bool, its message
        // being optional (check_return).
        const char *what = proc->modify_of ? "a bool" : proc->results.count > 1 ? "its values" : "a value";
        diag_error(c->diag, proc->body->end, "'" STR_FMT "' must return %s on every path, and this one reaches its end",
                   STR_ARG(proc->name), what);
    }

    c->resolving.count--;
    proc->had_errors |= c->diag->error_count != errors || proc->syntax_error;
    proc->body_resolve = RESOLVE_DONE;
    array_free(&c->loops);
    c->loops = outer_loops;
    c->deferring = outer_deferring;
    c->defer_loops = outer_defer_loops;
    return_to_scopes(c, outer_scopes);
    c->levels = outer_levels;
    c->proc = outer_proc;
}

// A body a #run reaches is a declaration worked out where it's first
// needed, as a global is (resolve_global): a level below what needs it
// (open_declaration), since a chain of bodies each running the next (f1's
// running f2, f2's f3, ...) recurses on the stack, a body inside the one
// before, each through its own blocks and expressions to the #run that
// reaches the next. So its own levels count too, as a global's do: its
// blocks and the expressions in them together (Ast_Proc.body_levels, from
// the parser), and what it needs, a global or another body, starts a level
// below its deepest. A body that is too deep there is said once, left to
// its own turn, and its #run says nothing more.
//
// A body checked in its own turn (check()'s pass over the bodies) isn't
// opened so, nor is a top-level #run's expression (check_top_level_run):
// c->levels stays 0 inside them, and a body their #runs need starts at 0,
// however deep in them the #run is. So at most one of them, a body's
// blocks and expressions up to twice MAX_DEPTH deep (parser.cpp's
// reach_in_body), is on the stack under a chain that is counted, which the
// stack holds.
//
// A body found under way is a circle (spec 4.8 and 7.8): the #run needs
// the code of a body that isn't all checked yet, its own or one that needs
// the #run's value. "'f' is defined in terms of itself", at the #run, and
// everything needed since the body (the end of c->resolving) is in the
// circle, marked as resolve_global marks it, so the globals in it lose
// their types and the bodies in it have errors.
//
// But a body that was under way before a #modify block's check began, one
// the block's code reaches again, led to the use of the generic that asked
// for that check (spec 7.12): the circle runs through the use, and the
// block's code reaches its own generic's. That is said as such, "'sum'
// can't be used in its own #modify, which decides its instances", at the
// use, as it is when the block is checked before the body (say_circle).
// The circle is marked all the same.
bool check_reached_body(Checker *c, Ast_Proc *proc, Position at) {
    if (proc->is_broken) return false;
    if (!proc->body) return !proc->had_errors;  // a foreign procedure, C's code, or a #compiler one
    if (proc->body_resolve == RESOLVE_UNDER_WAY || proc->body_resolve == RESOLVE_CYCLE) {
        if (proc->body_resolve == RESOLVE_UNDER_WAY) say_circle(c, proc->body, proc->name, at);
        mark_circle(c, proc->body);
        return false;
    }
    if (proc->body_resolve == RESOLVE_NOT_YET) {
        s32 outer;
        if (!open_declaration(c, proc, proc->name, proc->body_levels, &outer)) return false;
        check_body(c, proc);
        c->levels = outer;
    }
    return !proc->had_errors;
}

s64 variadic_index(Ast_Proc *proc) {
    for (s64 i = 0; i < proc->params.count; i++) {
        if (proc->params[i]->is_variadic) return i;
    }
    return -1;
}

bool has_params_after_dots(Ast_Proc *proc) {
    s64 dots = variadic_index(proc);
    return dots >= 0 && dots < proc->params.count - 1;
}

// The procedure type of proc's checked signature (check_signature says
// which), variadic when its last parameter is a '..T'; null when it has
// none. A procedure that takes C's '..' has none, and nor does one with
// parameters after its '..T' (issue #197, spec 3.15): a procedure type
// keeps no defaults, so a call through a value could never fill them.
static Type *proc_type_of_signature(Ast_Proc *proc) {
    if (proc->is_c_variadic || has_params_after_dots(proc)) return nullptr;
    Array<Type *> parts = {};
    bool fine = true;
    for (s64 i = 0; i < proc->params.count; i++) {
        fine = fine && proc->params[i]->type;
        array_add(&parts, proc->params[i]->type);
    }
    for (s64 i = 0; i < proc->results.count; i++) {
        fine = fine && proc->results[i]->type;
        array_add(&parts, proc->results[i]->type);
    }
    s64 n = proc->params.count;
    bool variadic = n > 0 && proc->params[n - 1]->is_variadic;
    Type *t = fine ? type_proc_of(parts.data, n, parts.data + n, proc->results.count,
                                  proc->is_c_call || proc->is_foreign, variadic)
                   : nullptr;
    array_free(&parts);
    return t;
}

// A string's bytes, a C name or a system library's name, as Rig writes them
// in a string, for a message: \t \n \r \0 \\ and \" escaped, any other
// control byte as \xHH (Rig has no such escape, but C does), so none of
// them reaches the terminal or breaks the message's line.
static String shown_string(Arena *a, String name) {
    Array<u8> text = {};
    for (s64 i = 0; i < name.count; i++) {
        u8 b = name.data[i];
        const char *escape = b == '\t' ? "\\t" : b == '\n' ? "\\n" : b == '\r' ? "\\r" : b == 0 ? "\\0"
                           : b == '\\' ? "\\\\" : b == '"' ? "\\\"" : nullptr;
        char hex[8];
        if (!escape && (b < 0x20 || b == 0x7f)) {
            snprintf(hex, sizeof hex, "\\x%02x", b);
            escape = hex;
        }
        if (!escape) {
            array_add(&text, b);
            continue;
        }
        for (const char *e = escape; *e; e++) array_add(&text, (u8)*e);
    }
    String shown = string_copy(a, {text.data, text.count});
    array_free(&text);
    return shown;
}

// The library a foreign procedure's #foreign names (spec 7.6), into
// Ast_Proc.library. libc is never looked up: it's always the C runtime,
// which every program links, and the procedure has no library, whatever
// the program calls libc. Any other name is looked up from the procedure's
// file as a value's name is (find_name; a signature is checked at the top
// level, its file's scopes in sight), so #scope_file, #scope_module, an
// import's public names and a taken #if branch's all apply, and must be a
// library: anything else, or nothing, is "'kernel' isn't a library;
// declare one with #library, #system_library or, on macOS,
// #system_framework", at the name. Nothing more
// is said of a name already said: one two imports both make public
// (check_said_ambiguous), a declaration the parser gave up on (a broken
// entry, `x :: #library;`, which keeps its name), or none at all once a
// file couldn't be read, which may have declared it, a top-level #if's
// condition failed, whose undecided branches may, or a block comment is
// never closed, which may hold it (Checker.lost_a_file).
// A decider finds no library a top-level #if's branch declares, as
// `#if OS == .WINDOWS { gl :: ... } else { gl :: ... }` does: a condition
// that reaches the signature uses that name, which is "'gl' is declared in
// a top-level #if, so it can't decide another top-level #if"
// (check_in_a_branch), as any such name is, never "isn't a library". The
// procedure then has no library, but the program has that error, and a #run
// that calls it doesn't run (check_run.cpp's walk_proc): it isn't libc's.
static void find_foreign_library(Checker *c, Ast_Proc *proc) {
    if (string_eq(proc->foreign_library, str("libc"))) return;
    Ast *found = find_name(c, proc->foreign_library, proc->library_pos);
    if (found && found->kind == AST_LIBRARY) {
        proc->library = (Ast_Library *)found;
        return;
    }
    if (found && found->kind == AST_PROC && ((Ast_Proc *)found)->is_broken) return;
    if (!found && (check_said_ambiguous(c, proc->library_pos) || c->lost_a_file)) return;
    if (!found && c->deciding && check_in_a_branch(c, proc->foreign_library, proc->library_pos)) return;
    diag_error(c->diag, proc->library_pos,
               "'" STR_FMT "' isn't a library; declare one with #library, #system_library or, on macOS, "
               "#system_framework",
               STR_ARG(proc->foreign_library));
}

// A library's declaration (spec 7.6), checked before check()'s pass, so
// before any #run, no file looked for, which only rig build does: its name
// isn't libc, the C runtime's, which #foreign never looks up ("'libc' is
// the C library's name; a library needs another", at the name); its string
// isn't empty ("a library's path can't be empty", "a system library's name
// can't be empty"), holds no zero byte, where the system's paths and names
// end ("a library's path can't contain a zero byte", "a system library's
// name can't contain a zero byte"), and a system library's has no '/' or
// '\', being a name the system's directories are searched for, not a path
// ("'GL/x' can't be a system library's name: it has a slash", the name
// shown as Rig writes it, shown_string), each at the string, a name with a
// zero byte saying only that. Any other path is taken, an absolute one too.
// A framework (#system_framework) is macOS's alone: building for another
// system, it's "#system_framework declares a framework of macOS; put it in
// an #if OS == .MACOS", at its name, and nothing else is said of it.
// Building for macOS, its name is checked as a system library's is ("a
// framework's name can't be empty").
// Its written_base is what messages about its files show: PATH joined to the
// declaring file's path, as a #load's is (load_path), relative when that
// file's is, and on Windows in its directory's separator, so lib/greet from
// main.rig, src/lib/greet from src/main.rig, src\lib\greet from
// src\main.rig, and a module's lib/foo ...\modules\foo\lib\foo, with a
// backslash throughout; a system library's NAME as it is. Whether it said a
// mistake, or the parser did (its missing ';', Ast_Library.syntax_error),
// is kept (Ast_Library.had_errors), so a #run that calls one of the
// library's procedures doesn't run (spec 7.8).
static void check_library(Checker *c, Ast_Library *library) {
    s64 errors = c->diag->error_count;
    if (library->is_framework && (c->file->system ? c->file->system : host_system()) != SYSTEM_MACOS) {
        diag_error(c->diag, library->pos,
                   "#system_framework declares a framework of macOS; put it in an #if OS == .MACOS");
        library->written_base = library->path;
        library->had_errors = true;
        return;
    }
    const char *what = library->is_framework ? "a framework's name"
                       : library->is_system  ? "a system library's name"
                                             : "a library's path";
    if (string_eq(library->name, str("libc"))) {
        diag_error(c->diag, library->pos, "'libc' is the C library's name; a library needs another");
    }
    if (!library->path.count) {
        diag_error(c->diag, library->path_pos, "%s can't be empty", what);
    }
    bool slash = false, zero = false;
    for (s64 i = 0; i < library->path.count; i++) {
        slash = slash || library->path.data[i] == '/' || library->path.data[i] == '\\';
        zero = zero || library->path.data[i] == 0;
    }
    if (zero) {
        diag_error(c->diag, library->path_pos, "%s can't contain a zero byte", what);
    } else if (library->is_system && slash) {
        diag_error(c->diag, library->path_pos, "'" STR_FMT "' can't be %s: it has a slash",
                   STR_ARG(shown_string(c->arena, library->path)), what);
    }
    library->written_base = library->is_system ? library->path
                                               : load_path(c->arena, c->diag->files[library->pos.file].path,
                                                           library->path, HOST_IS_WINDOWS);
    library->had_errors = c->diag->error_count != errors || library->syntax_error;
}

// A foreign procedure's C name, `#foreign libc "free"` (spec 7.6), at the
// string: at least one byte ("a foreign procedure's C name can't be
// empty"), and no zero byte, where an object file's symbol names end
// ("'fr\0ee' can't be a C function's name: it has a zero byte"), or white
// space, which no C function's name has ("'fr ee' can't be a C function's
// name: it has white space"). Any other byte is the linker's business: a C
// name isn't a Rig name, and needn't be one, nor ASCII. Nor is it declared
// in Rig: two foreign procedures may name one C function, and a procedure
// of the program may be called as a C function is (free :: (a: Allocator,
// p: *void) { ... c_free(p); ... }).
//
// Nor may it be the name of a function the compiler defines itself:
// - main, the program's entry point, which is Rig's main (lower.cpp): a
//   foreign main would leave the program without one, as LLVM renames the
//   definition that comes second (main.1), and it wouldn't link. "'main'
//   can't be a C function's name: it's where the program starts";
// - the runtime's procedures, all named __rig_ (llvm_backend.cpp's
//   __rig_panic, lower.cpp's __rig_bounds_failed, __rig_string_equal and
//   __rig_no_case):
//   "'__rig_panic' can't be a C function's name: names starting with __rig_
//   are the compiler's own". A program's own procedure called free is
//   renamed and keeps working, being internal; a foreign one can't be.
// These are checked for a foreign procedure without a string too, whose own
// name is its C name, at that name. The program's foreign main is reported
// as needing a body already, so only __rig_ is checked there; a module's
// main is an ordinary procedure (spec 7.4), whose own name as a C name is
// refused as a string's is.
static void check_c_name(Checker *c, Ast_Proc *proc) {
    String name = proc->has_c_name ? proc->c_name : proc->name;
    Position at = proc->has_c_name ? proc->c_name_pos : proc->pos;
    if (proc->has_c_name && name.count == 0) {
        diag_error(c->diag, at, "a foreign procedure's C name can't be empty");
        return;
    }
    bool zero = false, space = false;
    for (s64 i = 0; i < name.count; i++) {
        u8 b = name.data[i];
        zero = zero || b == 0;
        space = space || b == ' ' || (b >= '\t' && b <= '\r');  // \t \n \v \f \r, C's isspace
    }
    if (zero || space) {
        diag_error(c->diag, at, "'" STR_FMT "' can't be a C function's name: it has %s",
                   STR_ARG(shown_string(c->arena, name)), zero ? "a zero byte" : "white space");
    } else if ((proc->has_c_name || check_scope_of(c, proc->pos.file) != 0) && string_eq(name, str("main"))) {
        diag_error(c->diag, at, "'main' can't be a C function's name: it's where the program starts");
    } else if (name.count >= 6 && string_eq(string_slice(name, 0, 6), str("__rig_"))) {
        diag_error(c->diag, at,
                   "'" STR_FMT "' can't be a C function's name: names starting with __rig_ are the compiler's own",
                   STR_ARG(name));
    }
}

// A default value that is #caller_location (spec 7.2): the place of each
// call that leaves its parameter out, which lowering fills in at that call
// from the call alone, so it reads no context and has nothing to check but
// its type, Preload's Source_Code_Location. Without Preload there's none:
// "'#caller_location' needs Preload's 'Source_Code_Location', which the
// program doesn't have", at the '#', and it has no type, so nothing more is
// said of it.
//
// It then converts to the parameter's type as any default does (another
// type is "a value of type 'Source_Code_Location' doesn't convert to 'int'
// implicitly"), except to Any, which would take a copy of it: the place is
// made at the call as a Source_Code_Location, not put in an Any, so that's
// "'#caller_location' needs a parameter of type 'Source_Code_Location', not
// 'Any'", at the '#', and it has no type either.
static void check_caller_location_default(Checker *c, Ast *value, Type *param_type) {
    value->type = c->file->source_code_location_type;
    if (!value->type) {
        diag_error(c->diag, value->pos,
                   "'#caller_location' needs Preload's 'Source_Code_Location', which the program doesn't have");
    } else if (param_type && param_type == c->any_type) {
        diag_error(c->diag, value->pos,
                   "'#caller_location' needs a parameter of type 'Source_Code_Location', not 'Any'");
        value->type = nullptr;
    }
}

// Where a procedure's default values (issue #155, spec 7.2) may go, said
// with its signature (check_defaults) and, once, with a generic's
// (check_generic_signature). A parameter marked in `settled` (null for
// none) has its default and its place said already: its default counts as
// none, and nothing is said of it. The index of the first parameter whose
// default is to be checked.
//
// A call gives the parameters in order, and leaves out the last ones: so
// once a parameter has a default, every one after it has one, or it's
// "'separator' needs a default value, since a parameter before it has
// one", at each one's name that doesn't.
//
// With a '..T' parameter (issue #197, spec 7.2), the arguments after the
// fixed ones all go to it, so a call never gives a parameter after it: each
// takes only its default, and needs one, "'loc' needs a default value,
// since it comes after the '..' parameter", at each one's name that
// doesn't. A default before it would make a call ambiguous, since the
// '..T' parameter takes any number of arguments: "'first' can't have a
// default value, since a '..' parameter comes after it", at each one's
// '='. Nor has the '..T' parameter one: given no arguments, it is empty
// already ("a '..' parameter can't have a default value: given no
// arguments, it is empty", at its '='). Those refused go unchecked; the
// defaults after it are checked as any default is.
s64 check_default_places(Checker *c, Ast_Proc *proc, const bool *settled) {
    Array<Ast_Param *> &params = proc->params;
    s64 first = 0;
    while (first < params.count && (!params[first]->default_value || (settled && settled[first]))) first++;
    s64 dots = variadic_index(proc);
    if (dots >= 0) {
        // Only the defaults after the '..T' parameter are checked: the
        // others are refused.
        for (s64 i = 0; i <= dots; i++) {
            if (!params[i]->default_value || (settled && settled[i])) continue;
            if (i < dots) {
                diag_error(c->diag, params[i]->equals,
                           "'" STR_FMT "' can't have a default value, since a '..' parameter comes after it",
                           STR_ARG(params[i]->name));
            } else {
                diag_error(c->diag, params[i]->equals,
                           "a '..' parameter can't have a default value: given no arguments, it is empty");
            }
        }
        for (s64 i = dots + 1; i < params.count; i++) {
            if (params[i]->default_value || (settled && settled[i])) continue;
            diag_error(c->diag, params[i]->pos,
                       "'" STR_FMT "' needs a default value, since it comes after the '..' parameter",
                       STR_ARG(params[i]->name));
        }
        return dots + 1;
    }
    for (s64 i = first + 1; i < params.count; i++) {
        if (params[i]->default_value || (settled && settled[i])) continue;
        diag_error(c->diag, params[i]->pos,
                   "'" STR_FMT "' needs a default value, since a parameter before it has one",
                   STR_ARG(params[i]->name));
    }
    return first;
}

// A procedure's default values (issue #155, spec 7.2), checked with its
// signature, once every parameter's type is known, `base` being the
// signature's level (check_signature's). Where they may go is
// check_default_places', which a generic's signature checks too, once, at
// the generic (check_generic_signature). A procedure that takes C's '..'
// and a #compiler one take none for now: "a procedure that takes C's '..'
// can't have default values, for now" ("a #compiler procedure ..."), once,
// at the first default's '='. Their defaults then go unchecked, and no gap
// is said: the procedure can have none anyway.
//
// A default is worked out at each call that leaves it out, in the caller,
// but means the same at every one: its names are the top level's, as the
// signature's types' are (resolve_signature sets the scopes aside). Except
// the procedure's own parameters, which hide the top level's names there as
// they do in the body (spec 4.7), so they're put in a scope of their own
// (table_put: the body says a name declared twice, declare), and
// c->default_of makes check_named, and check_addressable for its address,
// refuse each: "a default value can't use the parameter 'times'", at the
// name. A global times can't stand in for the parameter, which is what the
// default would seem to mean. So are the fields of its using parameters
// (spec 3.21), which hide the top level's names as in the body too
// (add_using_params): "a default value can't use 'id', a field of the
// parameter 'e'" (check_using_name).
//
// Each converts to its parameter's type as a typed variable's value does
// (check_var_value): an untyped constant takes the type ("300 doesn't fit
// in 'u8'"), .{...} takes a struct, null a pointer, and anything else is
// "a value of type 'string' doesn't convert to 'int' implicitly", at the
// default. A parameter whose type is an error has its default's own
// mistakes said, and nothing more, as a variable whose type is one does:
// a .{...}'s values, which need the type, go unchecked. The default's
// levels start from the signature's, as a type's do (check_signature).
//
// The signature is under way all the while, so a default that needs it, by
// a call of its own procedure (f :: (n: int = f(1))) or through another's
// default that does, is the circle a global's value makes: "'f' is defined
// in terms of itself", at the procedure, once (resolve_signature). Errors
// in a default are the signature's (Ast_Proc.had_errors), so a #run that
// reaches the procedure doesn't run.
//
// proc->defaults_depth is how deep lowering goes in a call that leaves every
// default out: it lowers each default there, and a direct call in one that
// leaves defaults out lowers those in turn (check_call raises
// c->filled_depth to its callee's defaults_depth). So a default's depth is
// its own levels and the deepest of those, and the procedure's is its
// deepest default's. Nothing else bounds it: a chain of procedures declared
// in the order their defaults need them is checked one signature at a time,
// at level 0 (spec 9.4). A default past MAX_DEPTH is "this default value is
// nested too deeply with the default values its calls fill in (more than
// 1000 levels)", at it, and the procedure then counts no depth, so a longer
// chain says so once per 1000 levels, as a chain of declarations does.
//
// A default may read context (spec 7.10): it's worked out in the caller, with
// the caller's context. Whether it needs one is kept on its parameter
// (Ast_Param.default_needs_context): it reads context, calls a procedure that
// takes one, or leaves out a default that needs one (check_context and
// check_call_context raise c->needs_context while it's checked). A #c_call
// body, which has no context outside its pushes, can't leave it out
// (check_call_context).
//
// A default that is #caller_location itself, the one place it may be (spec
// 7.2), is typed here (check_caller_location_default) rather than as a
// value, which it isn't anywhere else (check_expression refuses it), and
// then converted to its parameter's type as any default is: `loc: int =
// #caller_location` is "a value of type 'Source_Code_Location' doesn't
// convert to 'int' implicitly". An Any parameter doesn't take it.
static void check_defaults(Checker *c, Ast_Proc *proc, s32 base) {
    // An operator's parameters take no default (check_operator_rules, after
    // this, says so): its defaults go unchecked, and no place is said, so
    // the mistake has the one message (spec 9.2).
    if (proc->op != TOKEN_EOF) return;
    Array<Ast_Param *> &params = proc->params;
    const char *refused = proc->is_c_variadic ? "a procedure that takes C's '..'"
                          : proc->is_compiler ? "a #compiler procedure"
                                              : nullptr;
    if (refused) {
        s64 at = 0;
        while (at < params.count && !params[at]->default_value) at++;
        if (at < params.count) {
            diag_error(c->diag, params[at]->equals, "%s can't have default values, for now", refused);
        }
        return;
    }
    // An instance's places were its generic's, checked there once: with a
    // mistake in them it makes no instance, so here they say nothing.
    s64 first = check_default_places(c, proc, nullptr);
    if (first == params.count) return;
    push_scope(c, proc);
    Table<Ast *> *scope = &c->scopes[c->scopes.count - 1];
    for (s64 i = 0; i < params.count; i++) table_put(scope, params[i]->name, (Ast *)params[i]);
    // In editor mode the parameters the scope holds (a name given twice,
    // its last) are kept as declare() keeps a declaration: a procedure with
    // no body has no other scope that holds them. They're put in above, not
    // declared, which would say a name given twice: no message here.
    if (keeps_scopes(c)) {
        for (s64 i = 0; i < params.count; i++) {
            if (*table_get(scope, params[i]->name) == params[i]) {
                array_add(&c->file->kept_declarations, Kept_Declaration{params[i], proc});
            }
        }
    }
    add_using_params(c, proc);
    c->default_of = proc;
    s32 depth = 0;
    bool too_deep = false;
    for (s64 i = first; i < params.count; i++) {
        Ast_Param *param = params[i];
        Ast *value = param->default_value;
        if (!value) continue;
        c->levels = base + param->default_levels + 1;
        c->filled_depth = 0;
        c->needs_context = false;
        if (value->kind == AST_CALLER_LOCATION) {
            check_caller_location_default(c, value, param->type);
        } else {
            check_value(c, value);
        }
        if (!check_convert(c, value, param->type)) report_no_conversion(c, value, param->type);
        param->default_needs_context = c->needs_context;
        s32 own = param->default_levels + c->filled_depth;
        if (own > MAX_DEPTH) {
            ast_error(c->diag, value,
                      "this default value is nested too deeply with the default values its calls fill in (more "
                      "than %d levels)",
                      MAX_DEPTH);
            too_deep = true;
        } else if (own > depth) {
            depth = own;
        }
    }
    c->default_of = nullptr;
    c->filled_depth = 0;
    c->needs_context = false;
    array_free(&c->using_params);
    pop_scope(c);
    proc->defaults_depth = too_deep ? 0 : depth;
}

void refuse_c_dots(Checker *c, Ast_Proc *proc) {
    diag_error(c->diag, proc->c_dots_pos,
               "only a foreign procedure can take C's '..'; a Rig procedure takes more arguments as '..T', as in "
               "(values: ..int)");
}

// A procedure's signature: its parameters' types and its results' types,
// each stored on its node (Ast_Param.type, Ast_Type.type), and its library
// and C name.
// A foreign procedure, which C implements, and a #c_call one, which C may
// call, take and return only what C does (check_c_part), and one result at
// most.
//
// Only a foreign procedure may end its parameters with C's bare '..': a
// Rig procedure would have no way to reach the arguments it doesn't name
// (Rig has no va_list), and takes them as a '..T' parameter instead.
//
// A '..T' parameter (issue #150, spec 7.2) is a []T, T resolved as a
// view's element (resolve_variadic). C passes no view, so a foreign
// procedure and a #c_call one can't take it, and a #compiler one can't for
// now: each is said once, at the '..', and the procedure has no type then.
//
// A #compiler procedure, which the compiler does itself (spec 7.9), is no
// C function: it takes and returns Rig's own structs and strings, which the
// compiler reads and writes where the interpreter keeps them, so the C
// rules aren't its. Only a module that ships with rig may declare one, a
// file inside one of the modules' places (Source_File.in_module): anywhere
// else it's "#compiler is only for the modules that ship with rig", at the
// directive.
//
// Each type starts where the signature does, at `base`: a global it needs
// (an array's count) starts a level below its own levels (Ast_Type.levels,
// open_declaration).
//
// A using parameter's type is one a using field takes (spec 3.21,
// using_takes): a struct or a union, or one pointer to one, never a tagged
// union's. Refused, at the type (a '..T' one's at its '..', which makes it
// a view), it's an ordinary parameter (Ast_Param.is_using cleared), so its
// body says nothing more of it and can't name its fields. Any procedure may
// have one, a foreign one too: it changes only what the body's names mean.
//
// Then the parameters' default values (check_defaults), once every type is
// known, each converting to its parameter's: still under way, so one that
// needs this signature is a circle.
//
// The procedure's type (Ast.type) is its signature's procedure type: #c_call
// when it's marked so, or foreign (C's own), and variadic with a '..T'. One
// that takes C's bare '..' has none: no procedure type takes it, so it can
// only be called (check_named). Nor has one with parameters after its '..T'
// (issue #197): a procedure type keeps no defaults, which are all a call
// gives them (proc_type_of_signature).
// The parameters' part of check_signature: each one's type, and what a C
// procedure's, a using one's and a '..T' one's need of it.
static void check_signature_params(Checker *c, Ast_Proc *proc, s32 base) {
    bool c_side = proc->is_foreign || proc->is_c_call;
    const char *who = proc->is_foreign ? "a foreign procedure" : "a #c_call procedure";
    for (s64 i = 0; i < proc->params.count; i++) {
        Ast_Param *param = proc->params[i];
        c->levels = base + param->type_expr->levels + 1;
        if (!param->is_variadic) {
            param->type = resolve_type(c, param->type_expr);
            if (c_side) check_c_part(c, param->type, param->type_expr->pos, who, false);
            if (param->is_using) {
                param->is_using = using_takes(c, param->type_expr, param->type_expr->pos, param->type);
            }
            continue;
        }
        param->type = resolve_variadic(c, param->type_expr);
        // T is what's written, but the parameter is a view of T: never one
        // using takes, T unknown or not.
        if (param->is_using) {
            param->is_using = param->type && using_takes(c, param->type_expr, param->dots, param->type);
        }
        if (!param->type) continue;  // T's own mistake, reported
        if (proc->is_foreign) {
            report_variadic_refused(c, param->type, param->dots, who,
                                    ": C's other arguments are written '..' alone, as in (format: *u8, ..)");
        } else if (proc->is_c_call) {
            report_variadic_refused(c, param->type, param->dots, who, "");
        } else if (proc->is_compiler) {
            report_variadic_refused(c, param->type, param->dots, "a #compiler procedure", ", for now");
        }
    }
}

// Whether t is a *Test_State of a module named Testing, the one a test's own
// scope sees (spec 7.14): a pointer to a struct so named, declared in a file
// of a scope so named.
static bool is_testing_state_pointer(Checker *c, Type *t) {
    if (!t || t->kind != TYPE_POINTER || !t->pointee || t->pointee->kind != TYPE_STRUCT) return false;
    Ast_Struct *decl = t->pointee->decl;
    if (!decl || !string_eq(t->pointee->name, str("Test_State"))) return false;
    s32 scope = ast_scope_of(c->file, decl->pos.file);
    return scope > 0 && scope < c->file->scopes.count && string_eq(c->file->scopes[scope].name, str("Testing"));
}

// Whether `proc` is the program scope's main (spec 7.4): where the program
// starts (Ast_Proc.is_program_main), or, in rig test's program, the
// program's own main, which the made main (Ast_File.made_main) takes the
// place of, and which, as in rig build, can't be a test.
static bool is_programs_main(Checker *c, Ast_Proc *proc) {
    if (proc->is_program_main) return true;
    return c->file->made_main && proc != c->file->made_main && string_eq(proc->name, str("main")) &&
           check_scope_of(c, proc->pos.file) == 0;
}

// What a #test procedure may be (spec 7.14): Rig's own, not C's, not generic,
// not the program's main, taking one *Test_State, Testing's, and returning
// nothing. Each refusal is said once, at the #test unless it says otherwise;
// the signature's, at the name, leaves the parameter's type unsaid.
static void check_test_signature(Checker *c, Ast_Proc *proc) {
    if (proc->is_generic) {
        diag_error(c->diag, proc->test_pos, "a test can't be generic");
        return;
    }
    if (proc->is_c_call) diag_error(c->diag, proc->test_pos, "a test is Rig's own: it takes no '#c_call'");
    if (is_programs_main(c, proc)) {
        diag_error(c->diag, proc->test_pos, "'main' can't be a test: it's where the program starts");
        return;
    }
    if (proc->params.count != 1 || proc->results.count != 0 || proc->params[0]->is_variadic) {
        diag_error(c->diag, proc->pos, "a test takes one parameter, a *Test_State, and returns nothing");
        return;
    }
    Ast_Param *param = proc->params[0];
    if (param->type && !is_testing_state_pointer(c, param->type)) {
        diag_error(c->diag, param->type_expr->pos, "a test's parameter is a *Test_State, Testing's, not a '" STR_FMT "'",
                   STR_ARG(type_name(c->arena, param->type)));
    }
}

// A signature's check (resolve_signature): its parameters' types
// (check_signature_params), unless an operator's were checked ahead of the
// rest (check_operator_params), then its results' and the rest.
static void check_signature(Checker *c, Ast_Proc *proc, s32 base) {
    bool c_side = proc->is_foreign || proc->is_c_call;
    const char *who = proc->is_foreign ? "a foreign procedure" : "a #c_call procedure";
    if (!proc->params_checked) check_signature_params(c, proc, base);
    proc->params_checked = true;
    bool refused = false;  // a '..T' parameter it can't take
    for (s64 i = 0; i < proc->params.count; i++) {
        if (proc->params[i]->is_variadic) refused = c_side || proc->is_compiler;
    }
    for (s64 i = 0; i < proc->results.count; i++) {
        c->levels = base + proc->results[i]->levels + 1;
        Type *t = resolve_type(c, proc->results[i]);
        proc->results[i]->type = t;
        if (c_side) check_c_part(c, t, proc->results[i]->pos, who, true);
    }
    // C returns one value; several are Rig's own (spec 6.7), made in a way
    // only Rig's procedures agree on.
    if (c_side && proc->results.count > 1) {
        diag_error(c->diag, proc->results[1]->pos, "%s can return at most one value", who);
    }
    if (proc->is_c_variadic && !proc->is_foreign) refuse_c_dots(c, proc);
    if (proc->is_foreign) find_foreign_library(c, proc);
    if (proc->is_foreign) check_c_name(c, proc);
    if (proc->is_compiler && !c->diag->files[proc->compiler_pos.file].in_module) {
        check_refuse_compiler(c, proc->compiler_pos);
    }
    check_defaults(c, proc, base);
    proc->type = refused ? nullptr : proc_type_of_signature(proc);
}

// The name a message about procedure proc's signature says while it's
// under way, a circle's or a too-deep one's: its own, but an operator's
// declaration's by its parameters' types (operator_name) before its check
// has named it, as written while any of them is unknown, so never by its
// token alone, operator*.
static String signature_name(Checker *c, Ast_Proc *proc);
static bool operands_known(Ast_Proc *proc);

// A procedure's signature, checked the first time it's needed: in its turn in
// source order (check()), or earlier, by a call in a global's value, which is
// checked against it (check_proc_signature), or in a default value
// (check_defaults). Its levels are its deepest type's or default's
// (open_declaration). A signature that needs itself, its array's count naming
// a global whose value calls it (`f :: (a: [g]int) ...; g := f(1);`), or a
// default calling it (`f :: (n: int = f(1))`, or through another's default:
// `p :: (n: int = h())` with `h :: (m: int = p(1))`), is a circle, found as a
// global's is (resolve_global): "'f' is defined in terms of itself", once. In
// a type's circle every declaration in it has no type, so nothing more is
// said; in a default's, the calls along the circle have none, but each
// procedure keeps its type, which doesn't depend on its defaults, so its
// other uses are checked. Unreported, the first example's global g had no
// type and said nothing, [g] neither, and rig build crashed.
//
// Whether the signature is known now: false in a circle, under way or
// found in one, and when it's nested too deeply to check here (said), so a
// call needing it has no type and says nothing more. Whether its check
// reported an error is kept (Ast_Proc.had_errors), as a global's is
// (resolve_global), and so are the scopes it may be needed in, by a body
// checked on demand: set aside. An instance of a generic procedure (spec
// 7.11) is checked with its bindings in sight, its T the type it's bound
// to, and whether that reported an error is the instance's
// (Ast_Instance.had_errors), as its body's later errors aren't; a generic
// itself has a check of its own (check_generic.cpp's
// check_generic_signature), which writes nothing into its nodes but a $N's
// type (Ast_Param.is_baked).
static bool resolve_signature(Checker *c, Ast_Proc *proc) {
    if (proc->is_broken || proc->resolve == RESOLVE_DONE) return true;
    if (proc->resolve == RESOLVE_UNDER_WAY || proc->resolve == RESOLVE_CYCLE) {
        if (proc->resolve == RESOLVE_UNDER_WAY) say_circle(c, proc, signature_name(c, proc), proc->pos);
        mark_circle(c, proc);
        return false;
    }
    s32 levels = 0, outer;
    for (s64 i = 0; i < proc->params.count; i++) {
        Ast_Param *param = proc->params[i];
        if (param->type_expr->levels > levels) levels = param->type_expr->levels;
        if (param->default_value && param->default_levels > levels) levels = param->default_levels;
    }
    for (s64 i = 0; i < proc->results.count; i++) {
        if (proc->results[i]->levels > levels) levels = proc->results[i]->levels;
    }
    if (!open_declaration(c, proc, signature_name(c, proc), levels, &outer)) {
        // An instance's signature is checked only where its call needs it
        // (make_instance): one too deep there has errors, said once, as any
        // signature's are, so its calls have no type and it's never checked
        // again. Checked later, a generic whose default values instantiate
        // it with a deeper type would go on from there, and say so again.
        if (proc->instance) proc->instance->had_errors = true;
        return false;
    }
    Outer_Scopes scopes = leave_scopes(c);  // its types' names are the top level's
    enter_instance(c, proc->instance);      // and an instance's bindings
    proc->resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)proc);
    // The generic structs a generic's signature names are checked first:
    // their mistakes are theirs, never the generic's.
    if (proc->is_generic) check_signature_structs(c, proc);
    s64 errors = c->diag->error_count;
    if (proc->is_generic) {
        check_generic_signature(c, proc);
    } else {
        check_signature(c, proc, outer);
    }
    if (proc->is_test && !proc->instance) check_test_signature(c, proc);
    proc->had_errors |= c->diag->error_count != errors;
    // An operator's declaration (spec 7.13) has rules of its own, which
    // read what the signature's check said (had_errors), and then its name
    // and symbol: a declaration's, never an instance's, whose generic
    // followed the rules already. Refused for its own mistakes only: a
    // struct its signature lays out says its own, which leave it chosen, as
    // a procedure's leave its calls; one check_operator_duplicates found
    // while this was under way stays refused.
    if (proc->op != TOKEN_EOF && !proc->instance) {
        proc->refused |= !check_operator_declaration(c, proc);
        proc->had_errors |= c->diag->error_count != errors;
    }
    if (proc->instance) proc->instance->had_errors = c->diag->error_count != errors;
    c->resolving.count--;
    bool in_circle = proc->resolve == RESOLVE_CYCLE;
    proc->resolve = RESOLVE_DONE;
    c->levels = outer;
    return_to_scopes(c, scopes);
    return !in_circle;
}

bool check_proc_signature(Checker *c, Ast_Proc *proc) {
    return resolve_signature(c, proc);
}

bool check_operator_params(Checker *c, Ast_Proc *proc) {
    if (proc->params_checked) return true;
    if (proc->is_generic || proc->is_broken || proc->resolve != RESOLVE_NOT_YET) return check_proc_signature(c, proc);
    s32 levels = 0, outer;
    for (s64 i = 0; i < proc->params.count; i++) {
        if (proc->params[i]->type_expr->levels > levels) levels = proc->params[i]->type_expr->levels;
    }
    if (!open_declaration(c, proc, signature_name(c, proc), levels, &outer)) return false;
    // Under way as the signature is, so a circle through its parameters'
    // types is the signature's (resolve_signature), then not yet checked
    // again, for the rest.
    Outer_Scopes scopes = leave_scopes(c);  // its types' names are the top level's
    proc->resolve = RESOLVE_UNDER_WAY;
    array_add(&c->resolving, (Ast *)proc);
    s64 errors = c->diag->error_count;
    check_signature_params(c, proc, outer);
    proc->had_errors |= c->diag->error_count != errors;
    c->resolving.count--;
    bool in_circle = proc->resolve == RESOLVE_CYCLE;
    proc->resolve = RESOLVE_NOT_YET;
    proc->params_checked = true;
    if (operands_known(proc)) proc->name = operator_name(c, proc);
    c->levels = outer;
    return_to_scopes(c, scopes);
    return !in_circle;
}

// Operators (spec 7.13): a declaration's own rules, its name and its
// symbol, and the operators declared twice. checker.h has the rules.

bool type_takes_operators(Type *t) {
    return t && (t->kind == TYPE_STRUCT || t->kind == TYPE_ENUM);
}

// Whether `other`, beside a value of enum type e under a built-in operator
// that takes two (builtin_operator_takes), is one it takes: a value of e's
// own type; a member without its enum, .NAME, where `member` says one may
// be; or, beside a flags value, the constant 0 (`zero`), an untyped integer.
static bool builtin_takes_beside(Type *e, Type *other, bool member, bool zero) {
    if (other == e) return true;
    if (member && other == &type_untyped_member) return true;
    return e->is_flags && zero && other == &type_untyped_int;
}

// Whether t is an enum_flags type (spec 3.18).
static bool is_flags_type(Type *t) {
    return t && t->kind == TYPE_ENUM && t->is_flags;
}

// Whether t is a pointer type: type_is_pointer, null none.
static bool known_pointer(Type *t) {
    return t && type_is_pointer(t);
}

bool builtin_operator_takes(Token_Kind op, Type *left, Type *right, bool zero) {
    switch (op) {
    case TOKEN_EQUAL_EQUAL:
    case TOKEN_BANG_EQUAL:
    case TOKEN_LESS:
    case TOKEN_LESS_EQUAL:
    case TOKEN_GREATER:
    case TOKEN_GREATER_EQUAL: {
        // An enum's six comparisons, a flags type's too, its value on
        // either side; a .NAME beside it under == and != only.
        bool member = op == TOKEN_EQUAL_EQUAL || op == TOKEN_BANG_EQUAL;
        if (left && left->kind == TYPE_ENUM) return builtin_takes_beside(left, right, member, zero);
        if (right && right->kind == TYPE_ENUM) return builtin_takes_beside(right, left, member, zero);
        return false;
    }
    case TOKEN_PIPE:
    case TOKEN_AMP:
    case TOKEN_CARET:
        if (is_flags_type(left)) return builtin_takes_beside(left, right, true, zero);
        if (is_flags_type(right)) return builtin_takes_beside(right, left, true, zero);
        return false;
    case TOKEN_TILDE: return is_flags_type(left) && !right;
    case TOKEN_PIPE_EQUAL:
    case TOKEN_AMP_EQUAL:
    case TOKEN_CARET_EQUAL: return is_flags_type(left) && builtin_takes_beside(left, right, true, zero);
    default: return false;
    }
}

// Whether op is a compound assignment, += ... >>=, which the lexer's kinds
// list in a row (lexer.h). check_expr.cpp's operators read it too.
static bool is_compound_assignment(Token_Kind op) {
    return op >= TOKEN_PLUS_EQUAL && op <= TOKEN_SHIFT_RIGHT_EQUAL;
}

// Whether op is one of the six comparisons (spec 5.6): an operator's
// declaration returns a bool for one, and check_expr.cpp's operators read
// it too.
static bool is_comparison(Token_Kind op) {
    switch (op) {
    case TOKEN_EQUAL_EQUAL:
    case TOKEN_BANG_EQUAL:
    case TOKEN_LESS:
    case TOKEN_LESS_EQUAL:
    case TOKEN_GREATER:
    case TOKEN_GREATER_EQUAL: return true;
    default: return false;
    }
}

// Operator op as it's written, +, <<=: its kind's name without the quotes
// token_kind_name puts around it.
static String operator_text(Token_Kind op) {
    String quoted = str(token_kind_name(op));
    return string_slice(quoted, 1, quoted.count - 2);
}

// What a declaration's rules know of an operand's type (spec 7.13): its
// Type, or, a generic's whose written type names a type or constant
// parameter, Vec($N) or $T, that written pattern, which has no type until
// an instance binds it. Neither, after a mistake in the signature (said).
struct Operator_Operand {
    Type *type;
    Ast_Type *pattern;  // a generic's, when type is null; null for a non-generic's
};

// Operand i of operator proc, whose signature's check said no mistake: its
// parameter's type; for a compound operator's first, `pointee`, what that
// parameter points at, or neither when it's no pointer.
static Operator_Operand operator_operand(Checker *c, Ast_Proc *proc, s64 i, bool pointee) {
    Ast_Param *param = proc->params[i];
    if (!proc->is_generic) {
        Type *t = param->type;
        if (pointee) t = known_pointer(t) ? t->pointee : nullptr;
        return {t, nullptr};
    }
    Ast_Type *written = param->type_expr;
    if (pointee && written->kind == AST_TYPE_POINTER) {
        written = written->pointee;
    } else if (pointee) {
        // A name of a pointer type, with no pattern to point at.
        Type *t = generic_written_type(c, proc, written);
        return {known_pointer(t) ? t->pointee : nullptr, nullptr};
    }
    Type *t = generic_written_type(c, proc, written);
    return {t, t ? nullptr : written};
}

// Whether operand `o` of operator proc takes operators (type_takes_operators,
// or a generic's pattern_takes_operators).
static bool operand_takes_operators(Checker *c, Ast_Proc *proc, Operator_Operand o) {
    if (o.type) return type_takes_operators(o.type);
    return o.pattern && pattern_takes_operators(c, proc, o.pattern);
}

// Written type `written` as written_type_text writes it, without its '$'s:
// `Vec(N)` for Vec($N), so two of a generic's parameters that a $ declares
// in one and names in the other compare as one type.
static String without_dollars(Checker *c, Ast_Type *written) {
    String text = written_type_text(c, written);
    Array<u8> kept = {};
    for (s64 i = 0; i < text.count; i++) {
        if (text.data[i] != '$') array_add(&kept, text.data[i]);
    }
    String result = string_copy(c->arena, {kept.data, kept.count});
    array_free(&kept);
    return result;
}

// Whether parameter i of operator a and parameter j of operator b are of
// one type: the same Type for two that aren't generic, the same written
// type but for its '$'s for two generics' (without_dollars), never for a
// generic's and another's. Both signatures' checks said no mistake.
static bool same_operand_type(Checker *c, Ast_Proc *a, s64 i, Ast_Proc *b, s64 j) {
    if (a->is_generic != b->is_generic) return false;
    if (!a->is_generic) return a->params[i]->type == b->params[j]->type;
    return string_eq(without_dollars(c, a->params[i]->type_expr), without_dollars(c, b->params[j]->type_expr));
}

static Type *alias_value_by_name(Checker *c, Ast *value, s64 steps);

// The type top-level name `name` is, told by the name alone, nothing worked
// out and nothing laid out: a built-in type's, a struct's, a union's or an
// enum's own Type (Ast_Struct.declared, Ast_Enum.declared, made with the top
// level's names, which a struct's layout only fills in), or an alias's (spec
// 3.22): one worked out already, the type it names (Ast_Alias.aliased), and
// one not yet, `G :: Grid;` or `PV :: *Vec2;`, the type its value names, by
// name in turn (alias_value_by_name). Null for a generic struct, a constant
// under way or that is no alias, and a name the top level doesn't have. A
// chain of `steps` aliases longer than the top level has names goes round a
// circle, which working it out says: null. The name is looked up as written
// at `at` (check_top_level_name), and an alias's value in its own file.
static Type *type_by_name(Checker *c, String name, Position at, s64 steps) {
    Type *t = type_from_name(name);
    if (t) return t == &type_type ? nullptr : t;
    Ast *found = check_top_level_name(c, name, at);
    if (!found || steps > c->top_level_names) return nullptr;
    if (found->kind == AST_STRUCT && !((Ast_Struct *)found)->is_generic) return ((Ast_Struct *)found)->declared;
    if (found->kind == AST_ENUM) return ((Ast_Enum *)found)->declared;
    if (found->kind != AST_CONST) return nullptr;
    Ast_Const *constant = (Ast_Const *)found;
    if (constant->resolve == RESOLVE_DONE) return constant->alias ? constant->alias->aliased : nullptr;
    if (constant->resolve != RESOLVE_NOT_YET) return nullptr;
    return alias_value_by_name(c, constant->value, steps + 1);
}

// The type top-level constant value `value`, not yet worked out, names as
// an alias (spec 3.22), told by name alone (type_by_name): a type's name,
// *X, or a type written where a value goes that is a name behind any '*'s,
// `#type *Vec2`. Null for any other value: one in parentheses, (Grid),
// which is no type, a generic struct's instance, which only working it out
// makes, any other written type, `[]Vec2`, and a module's type, J.Vec2,
// which only working it out finds.
static Type *alias_value_by_name(Checker *c, Ast *value, s64 steps) {
    if (ast_in_parentheses(value)) return nullptr;
    if (value->kind == AST_NAME && ((Ast_Name *)value)->module) return nullptr;
    if (value->kind == AST_NAME) return type_by_name(c, ((Ast_Name *)value)->name, value->pos, steps);
    if (value->kind == AST_UNARY && ((Ast_Unary *)value)->op == TOKEN_STAR) {
        Type *pointee = alias_value_by_name(c, ((Ast_Unary *)value)->operand, steps);
        return pointee ? type_pointer_to(pointee) : nullptr;
    }
    if (value->kind != AST_TYPE_VALUE) return nullptr;
    Ast_Type *written = ((Ast_Type_Value *)value)->type_expr;
    s64 pointers = 0;
    while (written->kind == AST_TYPE_POINTER) {
        written = written->pointee;
        pointers++;
    }
    if (written->kind != AST_TYPE_NAME || written->declares || written->qualifier.count) return nullptr;
    Type *t = type_by_name(c, written->name, written->pos, steps);
    for (s64 i = 0; t && i < pointers; i++) t = type_pointer_to(t);
    return t;
}

// The type of a parameter of operator proc written `written` that its name
// alone tells, nothing worked out and nothing laid out (spec 7.13): a
// type's name's (type_by_name), an alias's followed to the type it names,
// or a pointer to one. Null for any other written type, a generic's pattern
// or name of one of its parameters (names_no_parameter), or a name the top
// level doesn't have as a type: what those are is known only once they're
// worked out, as is a module's type, J.Vec2 (spec 2.14), which only working
// it out finds. A use passes over a declaration this shows can't serve it
// unchecked (check_expr.cpp's might_serve), and check_operator_duplicates
// checks the signatures only of the pairs it doesn't show apart
// (may_be_declared_twice), so neither lays out a type a parameter of an
// operator it never calls names. check_expr.cpp reads it too.
static Type *operand_type_by_name(Checker *c, Ast_Proc *proc, Ast_Type *written) {
    if (written->kind == AST_TYPE_POINTER) {
        Type *pointee = operand_type_by_name(c, proc, written->pointee);
        return pointee ? type_pointer_to(pointee) : nullptr;
    }
    if (written->kind != AST_TYPE_NAME || written->declares || written->qualifier.count) return nullptr;
    if (proc->is_generic && !names_no_parameter(c, proc, written)) return nullptr;
    return type_by_name(c, written->name, written->pos, 0);
}

// The kind of type written type `written` is, its shape tells: a
// pointer's, an array's, a view's, a resizable array's, a procedure
// type's, or a struct's for an instance, Vec(2) or Vec($N). False for a
// name, which tells nothing of its type's kind until it's worked out.
// check_expr.cpp reads it too.
static bool written_kind(Ast_Type *written, Type_Kind *kind) {
    switch (written->kind) {
    case AST_TYPE_POINTER: *kind = TYPE_POINTER; return true;
    case AST_TYPE_ARRAY: *kind = TYPE_ARRAY; return true;
    case AST_TYPE_VIEW: *kind = TYPE_VIEW; return true;
    case AST_TYPE_RESIZABLE: *kind = TYPE_RESIZABLE; return true;
    case AST_TYPE_PROC: *kind = TYPE_PROC; return true;
    case AST_TYPE_INSTANCE: *kind = TYPE_STRUCT; return true;
    default: return false;
    }
}

// Whether parameter i of operator a and parameter j of operator b, neither
// generic, may be of one type, told without working either out: their
// types by name (operand_type_by_name) the same, or, with either unknown,
// their kinds, by type or by shape (written_kind), the same or not known.
static bool may_be_same_operand(Checker *c, Ast_Proc *a, s64 i, Ast_Proc *b, s64 j) {
    Ast_Type *a_written = a->params[i]->type_expr, *b_written = b->params[j]->type_expr;
    Type *a_type = operand_type_by_name(c, a, a_written), *b_type = operand_type_by_name(c, b, b_written);
    if (a_type && b_type) return a_type == b_type;
    Type_Kind a_kind = TYPE_VOID, b_kind = TYPE_VOID;
    bool a_known = a_type ? (a_kind = a_type->kind, true) : written_kind(a_written, &a_kind);
    bool b_known = b_type ? (b_kind = b_type->kind, true) : written_kind(b_written, &b_kind);
    return !a_known || !b_known || a_kind == b_kind;
}

// Whether operators a and b, of one token, may be declared twice, or one
// served swapped by the other, told without checking their signatures: as
// many parameters, both generic or neither; two generics' alike as written
// (generic_operands_alike), in order or swapped; two others' each maybe of
// one type (may_be_same_operand), in order or swapped. Only such a pair is
// compared (check_operator_duplicates).
static bool may_be_declared_twice(Checker *c, Ast_Proc *a, Ast_Proc *b) {
    s64 count = a->params.count;
    if (count != b->params.count || a->is_generic != b->is_generic) return false;
    if (a->is_generic) {
        return generic_operands_alike(c, a, b, false) || (count == 2 && generic_operands_alike(c, a, b, true));
    }
    bool same = true;
    for (s64 k = 0; k < count && same; k++) same = may_be_same_operand(c, a, k, b, k);
    return same || (count == 2 && may_be_same_operand(c, a, 0, b, 1) && may_be_same_operand(c, a, 1, b, 0));
}

// Whether every parameter of operator proc has its type, a generic's
// always: one that names a broken entry, a struct with a syntax error, or
// what a failed #load would have declared, has none, with nothing said of
// it here, its mistake said where it is.
static bool operands_known(Ast_Proc *proc) {
    for (s64 i = 0; i < proc->params.count; i++) {
        if (!proc->is_generic && !proc->params[i]->type) return false;
    }
    return true;
}

// Whether every parameter's type of operator proc is known: operands_known,
// and for a generic each written type's (generic_written_known), which
// names no broken entry nor what a failed #load would have declared.
static bool operand_types_known(Checker *c, Ast_Proc *proc) {
    if (!operands_known(proc)) return false;
    if (proc->is_generic) {
        for (s64 i = 0; i < proc->params.count; i++) {
            if (!generic_written_known(c, proc, proc->params[i]->type_expr)) return false;
        }
    }
    return true;
}

// Whether every type the rules of operator proc read is known: its
// parameters' (operand_types_known) and a comparison's result.
static bool operator_types_known(Checker *c, Ast_Proc *proc) {
    if (!operand_types_known(c, proc)) return false;
    if (!is_comparison(proc->op)) return true;
    Ast_Type *result = proc->results[0];
    return proc->is_generic ? generic_written_known(c, proc, result) : result->type != nullptr;
}

// The rules of operator proc's declaration (spec 7.13) but those of
// check_operator_duplicates, each mistake said: false after one, or after
// a generic's signature's mistake. The rules that read types follow only
// when the types they read are known (operator_types_known): with one
// unknown, they'd say more of a mistake said already, where one mistake
// gives one message (spec 9.2). A generic's are read again from its
// written types (generic_written_type), which would say its signature's
// mistakes again, so they follow its signature's check only when it said
// none (Ast_Proc.had_errors); that check lays nothing out. A declaration
// that isn't generic is refused for no mistake but its own: its signature
// lays out the structs it takes, whose own mistakes, a field's unknown
// type, are theirs, and an unknown type of its own leaves it no type to
// read, and to match.
static bool check_operator_rules(Checker *c, Ast_Proc *proc) {
    Token_Kind op = proc->op;
    String text = operator_text(op);
    bool compound = is_compound_assignment(op);
    s64 count = proc->params.count;
    // How many parameters: an operator's operands, the target's address
    // and the value for a compound one.
    if (compound && count != 2) {
        diag_error(c->diag, proc->pos,
                   "operator " STR_FMT " takes 2 parameters, what it changes and the value, not %lld", STR_ARG(text),
                   (long long)count);
        return false;
    }
    if (op == TOKEN_TILDE && count != 1) {
        diag_error(c->diag, proc->pos, "operator ~ takes 1 parameter, its operand, not %lld", (long long)count);
        return false;
    }
    if (op == TOKEN_MINUS && count != 1 && count != 2) {
        diag_error(c->diag, proc->pos, "operator - takes 1 parameter or 2, not %lld", (long long)count);
        return false;
    }
    if (!compound && op != TOKEN_TILDE && op != TOKEN_MINUS && count != 2) {
        diag_error(c->diag, proc->pos, "operator " STR_FMT " takes 2 parameters, its operands, not %lld",
                   STR_ARG(text), (long long)count);
        return false;
    }
    // The parameters are its operands, each given by the use: none has a
    // default, gathers the rest or is baked.
    bool refused = false;
    for (s64 i = 0; i < count; i++) {
        Ast_Param *param = proc->params[i];
        if (param->is_baked) {
            diag_error(c->diag, param->dollar,
                       "an operator's parameters are its operands, so none has '$' before its name; write it in the "
                       "type, as in operator * :: (v: Vec($N), s: float)");
            refused = true;
        } else if (param->is_variadic) {
            diag_error(c->diag, param->dots, "an operator's parameters are its operands, so none is '..'");
            refused = true;
        } else if (param->default_value) {
            ast_error(c->diag, param->default_value, "an operator's parameters take no default value");
            refused = true;
        }
    }
    if (refused) return false;
    // #symmetric swaps two operands: never a unary operator's one, nor what
    // a compound one changes; and only where the order doesn't matter
    // (spec 7.13).
    if (proc->is_symmetric && (count != 2 || compound)) {
        diag_error(c->diag, proc->symmetric_pos, "#symmetric is for an operator of two operands");
        return false;
    }
    bool swaps = op == TOKEN_PLUS || op == TOKEN_STAR || op == TOKEN_AMP || op == TOKEN_PIPE || op == TOKEN_CARET ||
                 op == TOKEN_EQUAL_EQUAL || op == TOKEN_BANG_EQUAL;
    if (proc->is_symmetric && !swaps) {
        diag_error(c->diag, proc->symmetric_pos,
                   "#symmetric is for an operator whose operands may swap, + * & | ^ == or !=, not '" STR_FMT "'",
                   STR_ARG(text));
        return false;
    }
    // Its results: none for a compound one, which changes its target in
    // place; one for any other, a bool for a comparison, which a condition
    // and a != worked out from == need.
    if (compound && proc->results.count) {
        diag_error(c->diag, proc->results[0]->pos,
                   "operator " STR_FMT " returns nothing: it changes what its first parameter points at",
                   STR_ARG(text));
        return false;
    }
    if (!compound && proc->results.count != 1) {
        if (proc->results.count) {
            diag_error(c->diag, proc->pos, "operator " STR_FMT " returns one value, not %lld", STR_ARG(text),
                       (long long)proc->results.count);
        } else {
            diag_error(c->diag, proc->pos, "operator " STR_FMT " returns one value, not none", STR_ARG(text));
        }
        return false;
    }
    if (proc->is_generic && proc->had_errors) return false;  // the signature's mistake, said
    if (!operator_types_known(c, proc)) return true;  // a mistake said elsewhere
    if (compound) {
        Ast_Type *first = proc->params[0]->type_expr;
        bool pointer = proc->is_generic ? first->kind == AST_TYPE_POINTER ||
                                              known_pointer(generic_written_type(c, proc, first))
                                        : known_pointer(proc->params[0]->type);
        if (!pointer) {
            diag_error(c->diag, first->pos,
                       "operator " STR_FMT " takes a pointer to what it changes first, as in operator " STR_FMT
                       " :: (a: *Vec2, b: Vec2)",
                       STR_ARG(text), STR_ARG(text));
            return false;
        }
    }
    if (is_comparison(op)) {
        Ast_Type *written = proc->results[0];
        Type *t = proc->is_generic ? generic_written_type(c, proc, written) : written->type;
        if (t != &type_bool) {
            diag_error(c->diag, written->pos, "operator " STR_FMT " returns a bool, not '" STR_FMT "'", STR_ARG(text),
                       STR_ARG(t ? type_name(c->arena, t) : written_type_text(c, written)));
            return false;
        }
    }
    // One operand at least is of a type of the program's own, so no
    // operator changes what the language's own types do.
    Operator_Operand left = operator_operand(c, proc, 0, compound);
    Operator_Operand right = count == 2 ? operator_operand(c, proc, 1, false) : Operator_Operand{};
    if (!operand_takes_operators(c, proc, left) && !operand_takes_operators(c, proc, right)) {
        diag_error(c->diag, proc->pos,
                   "operator " STR_FMT " needs a parameter whose type is a struct, a union or an enum, as in "
                   "operator + :: (a: Vec2, b: Vec2) -> Vec2",
                   STR_ARG(text));
        return false;
    }
    // Nor one the language has built in (spec 3.18): an enum's comparisons
    // and a flags type's | & ^ ~, which fold while compiling. A generic's
    // instance for those types is never asked for: the built-in takes the
    // use first.
    if (!proc->is_generic && builtin_operator_takes(op, left.type, right.type, false)) {
        diag_error(c->diag, proc->pos, "'" STR_FMT "' has '" STR_FMT "' built in, which an operator can't replace",
                   STR_ARG(type_name(c->arena, left.type)), STR_ARG(text));
        return false;
    }
    // Swapped, the operands of one type would call it with the same types
    // in the same order: nothing more to serve.
    if (proc->is_symmetric && same_operand_type(c, proc, 0, proc, 1)) {
        String both = proc->is_generic ? written_type_text(c, proc->params[0]->type_expr)
                                       : type_name(c->arena, proc->params[0]->type);
        diag_error(c->diag, proc->symmetric_pos,
                   "#symmetric swaps operands of two types, and both of these are '" STR_FMT "'", STR_ARG(both));
        return false;
    }
    return true;
}

// Operator proc's name (operator_name), its parameters' types named as
// written (written_type_text) when `as_written`, else as `name_of` names
// them: type_name, as messages do; type_name_qualified, as a message that
// tells two alike apart does; or type_name_debug, as a debugger does
// (operator_debug_name).
static String operator_name_of(Checker *c, Ast_Proc *proc, bool as_written, String (*name_of)(Arena *, Type *)) {
    Array<u8> name = {};
    add_text(&name, str("operator"));
    add_text(&name, operator_text(proc->op));
    array_add(&name, (u8)'(');
    for (s64 i = 0; i < proc->params.count; i++) {
        if (i > 0) add_text(&name, str(", "));
        Ast_Param *param = proc->params[i];
        Type *t = param->type;
        add_text(&name, as_written ? written_type_text(c, param->type_expr) : name_of(c->arena, t));
    }
    array_add(&name, (u8)')');
    String result = string_copy(c->arena, {name.data, name.count});
    array_free(&name);
    return result;
}

String operator_name(Checker *c, Ast_Proc *proc) {
    return operator_name_of(c, proc, proc->is_generic, type_name);
}

String operator_debug_name(Checker *c, Ast_Proc *proc) {
    return operator_name_of(c, proc, false, type_name_debug);
}

// A generic's name is as written, a module's type's qualifier in it, and so
// is one whose operands' types aren't known: only any other is named again,
// its types qualified.
void check_operator_names(Checker *c, Ast_Proc **procs, s64 count, String *names) {
    for (s64 i = 0; i < count; i++) {
        names[i] = procs[i]->name;
        if (procs[i]->is_generic || !operands_known(procs[i])) continue;
        for (s64 k = 0; k < count; k++) {
            if (k == i || !string_eq(procs[i]->name, procs[k]->name)) continue;
            names[i] = operator_name_of(c, procs[i], false, type_name_qualified);
            break;
        }
    }
}

static String signature_name(Checker *c, Ast_Proc *proc) {
    if (proc->op == TOKEN_EOF || proc->instance) return proc->name;
    return operator_name_of(c, proc, proc->is_generic || !operands_known(proc), type_name);
}

// The bytes of `name` from `start` up to `end` as a symbol has them (spec
// 10.7), onto *text: its spaces dropped, and every byte that isn't a
// letter, a digit or '_' made '$', which no name Rig writes has. An
// operator's symbol (operator_symbol) and a generic instance's
// (check_generic.cpp's instance_symbol) are made so.
static void add_symbol_bytes(Array<u8> *text, String name, s64 start, s64 end) {
    for (s64 i = start; i < end; i++) {
        u8 b = name.data[i];
        if (b == ' ') continue;
        bool kept = (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9') || b == '_';
        array_add(text, kept ? b : (u8)'$');
    }
}

// Only the symbols of one scope need telling apart, since lowering puts a
// module's name before the symbol of each of its declarations (spec 10.7):
// two modules' operator+(Color, Color), on their own Colors, are
// json.operator$add$Color$Color and paint.operator$add$Color$Color. So each
// is kept in Checker.operator_symbols after its scope's number and a space,
// and is the rest of that key. (The program's and Preload's, which have no
// name before them, lowering tells apart itself, should they meet:
// lower.cpp's symbol_of.) An instance is its generic's scope's (its node is
// in its generic's file).
String operator_symbol(Checker *c, Ast_Proc *proc) {
    String scope = string_printf(c->arena, "%d ", check_scope_of(c, proc->pos.file));
    Array<u8> text = {};
    add_text(&text, scope);
    add_text(&text, str("operator$"));
    add_text(&text, str(operator_word(proc->op)));
    array_add(&text, (u8)'$');
    // The operator's text has no '(': the first one opens the parameters,
    // which the name's last byte closes.
    String name = proc->name;
    s64 open = 0;
    while (open < name.count && name.data[open] != '(') open++;
    add_symbol_bytes(&text, name, open + 1, name.count - 1);
    String base = string_copy(c->arena, {text.data, text.count});
    array_free(&text);
    String key = base;
    for (s64 number = 2; table_get(&c->operator_symbols, key); number++) {
        key = string_printf(c->arena, STR_FMT "$%lld", STR_ARG(base), (long long)number);
    }
    table_put(&c->operator_symbols, key, true);
    return string_slice(key, scope.count, key.count - scope.count);
}

bool check_operator_declaration(Checker *c, Ast_Proc *proc) {
    RIG_ASSERT(operator_can_be_declared(proc->op) && !proc->instance);
    bool followed = check_operator_rules(c, proc);
    // Named by its parameters' types once they're known, its mistakes said
    // or not: every message about its body names it so, and the debugger
    // and the interpreter's frames do too, its types as a debugger names
    // them (operator_debug_name), but for a generic's, which is never
    // compiled: only its instances are, each named so when made.
    if (operands_known(proc)) {
        proc->name = operator_name(c, proc);
        proc->symbol = operator_symbol(c, proc);
        if (!proc->is_generic) proc->debug_name = operator_debug_name(c, proc);
    }
    return followed;
}

// How later, an operator declared after earlier, is declared twice beside
// it (check_operator_duplicates): not; with its operands of the same types
// (same_operand_type), two generics' as written, '$'s and their
// parameters' names aside (generic_operands_alike); or swapped, earlier
// #symmetric serving it, or later serving earlier. Told by their
// parameters' types alone: a pair told apart unchecked
// (may_be_declared_twice), or with an operand's type unknown
// (operand_types_known), which has none to compare, is not.
enum Declared_Twice { TWICE_NOT, TWICE_SAME, TWICE_SERVED, TWICE_SERVES };

static Declared_Twice declared_twice(Checker *c, Ast_Proc *earlier, Ast_Proc *later) {
    if (!may_be_declared_twice(c, earlier, later) || !operand_types_known(c, later) ||
        !operand_types_known(c, earlier)) {
        return TWICE_NOT;
    }
    bool same = true, swapped = later->params.count == 2;
    if (later->is_generic) {
        same = generic_operands_alike(c, earlier, later, false);
        swapped = swapped && generic_operands_alike(c, earlier, later, true);
    } else {
        for (s64 k = 0; k < later->params.count && same; k++) same = same_operand_type(c, earlier, k, later, k);
        swapped = swapped && same_operand_type(c, earlier, 0, later, 1) && same_operand_type(c, earlier, 1, later, 0);
    }
    if (same) return TWICE_SAME;
    if (swapped && earlier->is_symmetric) return TWICE_SERVED;
    if (swapped && later->is_symmetric) return TWICE_SERVES;
    return TWICE_NOT;
}

static bool is_name_byte(u8 b);

// Whether generic operator proc declares a parameter `name`, $T in its types
// or its own, read from the types as written: generic_parameters would look
// up the structs they name.
static bool declares_parameter(Checker *c, Ast_Proc *proc, String name) {
    for (s64 i = 0; i < proc->params.count; i++) {
        if (proc->params[i]->is_baked && string_eq(proc->params[i]->name, name)) return true;
        String text = written_type_text(c, proc->params[i]->type_expr);
        for (s64 at = 0; at < text.count; at++) {
            if (text.data[at] != '$') continue;
            s64 end = at + 1;
            while (end < text.count && is_name_byte(text.data[end])) end++;
            if (string_eq(string_slice(text, at + 1, end - at - 1), name)) return true;
        }
    }
    return false;
}

// Operator proc's operands as a number, *key, the same for two declared
// twice, whatever their order: the sum of each operand's hash. Its type is
// hashed by its address: the one its parameter has, `checked`, or what its
// name alone tells before that (operand_type_by_name). A generic's operand
// has only its text: the name before the first '(', Vec for Vec($N), is
// hashed, a generic struct's, which two alike both write, where the names of
// their parameters, $N and $M, may differ (generic_operands_alike); or
// nothing, for one with no '(', or whose name there is a parameter proc
// declares (declares_parameter): the T of []T(int) beside Box($T), where one
// alike may write U. False when an operand's type isn't told.
static bool operands_key(Checker *c, Ast_Proc *proc, bool checked, u64 *key) {
    *key = 0;
    for (s64 i = 0; i < proc->params.count; i++) {
        Ast_Param *param = proc->params[i];
        if (proc->is_generic) {
            String text = written_type_text(c, param->type_expr);
            s64 open = 0;
            while (open < text.count && text.data[open] != '(') open++;
            s64 start = open;
            while (open < text.count && start > 0 && is_name_byte(text.data[start - 1])) start--;
            String name = string_slice(text, start, open - start);
            if (!declares_parameter(c, proc, name)) *key += hash_string(name);
            continue;
        }
        Type *t = checked ? param->type : operand_type_by_name(c, proc, param->type_expr);
        if (!t) return false;
        *key += hash_add(0, (u64)t);
    }
    return true;
}

// A declaration of an operator in the list of those that share its key
// (operands_key), in order: the only ones it may be declared twice beside.
// Each is known by its index in Checker.operators.
struct Same_Operands {
    u64 key;
    s64 first;  // the list's first
    s64 last;   // the list's last so far, in its first's
    s64 next;   // the next in the list, or the declarations' count
};

// Lists the declarations `declared` of an operator by their operands
// (Same_Operands), `checked` as operands_key takes it, into *lists, and those
// whose operands' types aren't told into *untold, each in a list of its own.
// Before they're `checked`, the first of as many operands, generic or not
// alike, goes with the untold too, its names not looked up, and so does one
// of more than two, a mistake. A lookup may say a mistake itself, a name two
// imports have: compared with the first, each of the others has all its names
// looked up, but the first only those that some pair needs.
static void list_same_operands(Checker *c, Array<Ast_Proc *> declared, bool checked, Array<Same_Operands> *lists,
                               Array<s64> *untold) {
    Table<s64> first_of = {};  // by a key, where it is in *lists, which is never moved
    bool met[2][3] = {};       // whether one of as many operands came before, by whether it's generic
    lists->count = untold->count = 0;
    array_reserve(lists, declared.count);
    for (s64 i = 0; i < declared.count; i++) {
        array_add(lists, Same_Operands{0, i, i, declared.count});
        Same_Operands *own = &(*lists)[i];
        Ast_Proc *proc = declared[i];
        s64 operands = proc->params.count;
        bool alone = !checked && (operands > 2 || !met[proc->is_generic][operands]);
        if (operands <= 2) met[proc->is_generic][operands] = true;
        if (alone || !operands_key(c, proc, checked, &own->key)) {
            array_add(untold, i);
            continue;
        }
        String key = {(const u8 *)&own->key, (s64)sizeof own->key};
        s64 *first = table_get(&first_of, key);
        if (!first) {
            table_put(&first_of, key, i);
            continue;
        }
        own->first = *first;
        Same_Operands *head = &(*lists)[*first];
        (*lists)[head->last].next = i;
        head->last = i;
    }
    table_free(&first_of);
}

void check_operator_duplicates(Checker *c, Token_Kind op) {
    if (c->operators_compared[op]) return;
    c->operators_compared[op] = true;
    Array<Ast_Proc *> &declared = c->operators[op];
    if (declared.count < 2) return;
    // The parameters' types of the declarations that may be declared twice
    // beside another (may_be_declared_twice), checked first, in order
    // (check_operator_params): a pair that can't be is never compared, so no
    // type is laid out for it. Then the whole signatures of the pairs that
    // are (declared_twice), so one its own rules refuse is compared with
    // none: only those lay out their results' types.
    //
    // A library may declare an operator for each of thousands of types, so
    // not every pair is looked at, only those whose operands are the same
    // (list_same_operands): by name before the parameters' types are
    // checked, where one whose name doesn't tell may be any other's, and by
    // those types after. The first part is only for a use met before check()'s
    // pass over the declarations ends: after it, all are checked.
    Array<Same_Operands> lists = {};
    Array<s64> untold = {};
    Array<bool> needed = {};
    bool all_checked = true;
    for (s64 i = 0; i < declared.count; i++) {
        array_add(&needed, false);
        all_checked = all_checked && declared[i]->resolve == RESOLVE_DONE;
    }
    if (!all_checked) list_same_operands(c, declared, false, &lists, &untold);
    for (s64 i = 0; i < lists.count; i++) {
        for (s64 j = lists[i].first; j < i; j = lists[j].next) {
            if (!may_be_declared_twice(c, declared[j], declared[i])) continue;
            needed[i] = needed[j] = true;
        }
    }
    for (s64 u = 0; u < untold.count; u++) {
        s64 i = untold[u];
        for (s64 j = 0; j < declared.count; j++) {
            if (j == i || !may_be_declared_twice(c, declared[j < i ? j : i], declared[j < i ? i : j])) continue;
            needed[i] = needed[j] = true;
        }
    }
    for (s64 i = 0; i < declared.count; i++) {
        if (needed[i]) check_operator_params(c, declared[i]);
        needed[i] = false;
    }
    list_same_operands(c, declared, true, &lists, &untold);
    array_free(&untold);
    for (s64 i = 0; i < declared.count; i++) {
        for (s64 j = lists[i].first; j < i; j = lists[j].next) {
            if (declared_twice(c, declared[j], declared[i]) == TWICE_NOT) continue;
            needed[i] = needed[j] = true;
        }
    }
    for (s64 i = 0; i < declared.count; i++) {
        if (needed[i]) check_proc_signature(c, declared[i]);
    }
    array_free(&needed);
    // The declarations' mistakes, in no instance: said with no chain,
    // whichever use compared them first, a generic's instance's included.
    // A generic's written types name the top level's, as its own check
    // resolved them, wherever that use is (leave_scopes).
    String outer_context = c->diag->context;
    Outer_Scopes scopes = leave_scopes(c);
    c->diag->context = {};
    for (s64 i = 0; i < declared.count; i++) {
        // One refused already, by its own rules or found declared twice, is
        // compared with none.
        Ast_Proc *later = declared[i];
        for (s64 j = lists[i].first; j < i; j = lists[j].next) {
            Ast_Proc *earlier = declared[j];
            if (later->refused || earlier->refused) continue;
            Declared_Twice twice = declared_twice(c, earlier, later);
            if (twice == TWICE_NOT) continue;
            // Said at the later, which is refused, the earlier serving on;
            // but a module's operator, one of a file outside the program's
            // scope, serves on against the program's (spec 7.13): said at
            // the program's, the earlier, which is refused, and the
            // module's is compared on with the rest, so the module's code
            // means what it says.
            bool module_serves = check_scope_of(c, later->pos.file) != 0 && check_scope_of(c, earlier->pos.file) == 0;
            Ast_Proc *here = later, *there = earlier;
            if (module_serves) {
                here = earlier;
                there = later;
                if (twice == TWICE_SERVED) {
                    twice = TWICE_SERVES;
                } else if (twice == TWICE_SERVES) {
                    twice = TWICE_SERVED;
                }
            }
            Position at = there->pos;
            String path = c->diag->files[at.file].path;
            // Swapped, the two may read alike, of two scopes' Color: then
            // each is named with its types qualified (check_operator_names).
            Ast_Proc *pair[2] = {here, there};
            String names[2];
            check_operator_names(c, pair, 2, names);
            if (twice == TWICE_SAME) {
                diag_error(c->diag, here->pos, "'" STR_FMT "' is already declared at " STR_FMT ":%d:%d",
                           STR_ARG(here->name), STR_ARG(path), at.line, at.col);
            } else if (twice == TWICE_SERVED) {
                diag_error(c->diag, here->pos,
                           "'" STR_FMT "' is already served by '" STR_FMT "', #symmetric, at " STR_FMT ":%d:%d",
                           STR_ARG(names[0]), STR_ARG(names[1]), STR_ARG(path), at.line, at.col);
            } else {
                diag_error(c->diag, here->pos,
                           "'" STR_FMT "' is #symmetric, so it serves '" STR_FMT "', already declared at " STR_FMT
                           ":%d:%d",
                           STR_ARG(names[0]), STR_ARG(names[1]), STR_ARG(path), at.line, at.col);
            }
            here->had_errors = here->refused = true;
            if (module_serves) continue;
            break;
        }
    }
    array_free(&lists);
    return_to_scopes(c, scopes);
    c->diag->context = outer_context;
}

// The predeclared constant (spec 2.5): OS, the system the program is built
// for, a constant of the predeclared enum Operating_System (below), visible
// everywhere as the program's own constants are, so OS == .WINDOWS is a
// constant bool that folds. The VS Code grammar lists the names of this
// table (tests/unit/test_grammar.cpp).
struct Predeclared_Constant {
    const char *name;
    const char *meaning;  // what the refusal of a top-level declaration says it is
};

static const Predeclared_Constant PREDECLARED_CONSTANTS[] = {
    {"OS", "the system the program is built for"},
};
static_assert(sizeof PREDECLARED_CONSTANTS / sizeof PREDECLARED_CONSTANTS[0] == 1,
              "declare_predeclared declares OS alone, the table's one entry");

// The predeclared enum (spec 2.5, 3.18), OS's type: the systems a program can
// be built for, each member numbered as System is. The VS Code grammar
// names it too (tests/unit/test_grammar.cpp).
static const char *const OPERATING_SYSTEM = "Operating_System";
static const char *const OPERATING_SYSTEM_MEANING = "the systems a program can be built for";

// Operating_System's members, in their order, each with its number
// (operating_system makes them); rig lsp's completion lists them after
// `Operating_System.` (lsp_completion.h).
struct Operating_System_Member {
    const char *name;
    System value;
};

static const Operating_System_Member OPERATING_SYSTEM_MEMBERS[] = {
    {"WINDOWS", SYSTEM_WINDOWS},
    {"LINUX", SYSTEM_LINUX},
    {"MACOS", SYSTEM_MACOS},
};

// The resizable arrays' procedures (spec 3.17), built into the language
// before Rig had generic procedures (spec 7.11) to write them in, when no
// Rig procedure's parameter took both a *[..]int and a *[..]Vec2. They stay
// built in now that generics could write their signatures (issue #230): a
// caller's #no_abc turns off their bounds checks (spec 7.7), and a failing
// check names the caller's line, neither of which a procedure of Preload's
// would do, its checks and their places being its own body's. Each call is
// typed by its array's element type (check_expr.cpp's check_builtin_call),
// and calls the helper of Preload's named here, which does the work, in Rig.
// The names and the order of array_insert's arguments are Basic v0's, whose
// untyped Array they replace. Each entry's flags are in Builtin_Procedure's
// order: takes_int, takes_item, returns_item, indexes, places, may_fail.
const Builtin_Procedure BUILTIN_PROCEDURES[BUILTIN_ARRAY_COUNT] = {
    {"array_add", BUILTIN_ARRAY_ADD, "__array_add", false, true, false, false, true, true},
    {"array_insert", BUILTIN_ARRAY_INSERT, "__array_insert", true, true, false, true, true, true},
    {"array_pop", BUILTIN_ARRAY_POP, "__array_pop", false, false, true, true, false, false},
    {"array_remove_ordered", BUILTIN_ARRAY_REMOVE_ORDERED, "__array_remove_ordered", true, false, false, true, false,
     false},
    {"array_remove_unordered", BUILTIN_ARRAY_REMOVE_UNORDERED, "__array_remove_unordered", true, false, false, true,
     false, false},
    {"array_reserve", BUILTIN_ARRAY_RESERVE, "__array_reserve", true, false, false, false, true, true},
    {"array_resize", BUILTIN_ARRAY_RESIZE, "__array_resize", true, false, false, false, true, true},
    {"array_reset", BUILTIN_ARRAY_RESET, "__array_reset", false, false, false, false, false, false},
    {"array_free", BUILTIN_ARRAY_FREE, "__array_free", false, false, false, false, true, false},
};

// What a predeclared name is, as the refusal of a top-level declaration of
// it says: a predeclared constant's meaning, Operating_System's, or a
// built-in procedure's; null for any other name.
static const char *predeclared_meaning(String name) {
    for (const Predeclared_Constant &constant : PREDECLARED_CONSTANTS) {
        if (string_eq(name, str(constant.name))) return constant.meaning;
    }
    if (string_eq(name, str(OPERATING_SYSTEM))) return OPERATING_SYSTEM_MEANING;
    for (const Builtin_Procedure &builtin : BUILTIN_PROCEDURES) {
        if (string_eq(name, str(builtin.name))) return "built into the language, for resizable arrays";
    }
    return nullptr;
}

// A member of the predeclared Operating_System: an Ast_Const as a member a
// program writes is once its enum is resolved (check_enum_members), of
// int, done, its value an integer literal of its number, written nowhere.
static Ast_Const *operating_system_member(Arena *a, const char *name, System value) {
    Ast_Const *member = ast_new<Ast_Const>(a, AST_CONST, {0, 0, 0});
    member->name = str(name);
    member->value = integer_literal(a, value, &type_int, {0, 0, 0});
    member->type = &type_int;
    member->is_constant = true;
    member->constant = value;
    member->resolve = RESOLVE_DONE;
    return member;
}

// What tells top-level type declaration `decl`, a struct's, a union's, a
// generic struct's or an enum's, from the others of its scope that have its
// name, in its qualified name (spec 9.1): only #scope_file ones of other
// files can have it, as two files' #scope_file names never meet, so each
// after the first of them in load order has $2, $3, ... after its name, as
// the debugger names such a type (spec 10.7): m.Node, then m.Node$2. Empty
// for any other declaration.
static String alike_suffix(Checker *c, Ast *decl) {
    if (decl->kind != AST_STRUCT && decl->kind != AST_ENUM) return {};
    if (ast_visibility(decl) != VISIBILITY_FILE) return {};
    String name = decl->kind == AST_STRUCT ? ((Ast_Struct *)decl)->name : ((Ast_Enum *)decl)->name;
    s32 scope = check_scope_of(c, decl->pos.file);
    s64 earlier = 0;
    for (s64 i = 0; i < c->file->globals.count; i++) {
        Ast *other = c->file->globals[i];
        if (other->kind != AST_STRUCT && other->kind != AST_ENUM) continue;
        if (other->pos.file == decl->pos.file || ast_visibility(other) != VISIBILITY_FILE) continue;
        if (check_scope_of(c, other->pos.file) != scope) continue;
        String other_name = other->kind == AST_STRUCT ? ((Ast_Struct *)other)->name : ((Ast_Enum *)other)->name;
        if (string_eq(other_name, name) && ast_before(c->file, other->pos, decl->pos)) earlier++;
    }
    return earlier ? string_printf(c->arena, "$%lld", (long long)(earlier + 1)) : String{};
}

// Type t's scope (Type.scope_name), a struct's or an enum's, `decl`: its
// scope's name, "program" in a tree no loader made, and its qualified name,
// SCOPE.Name (alike_suffix's after it), which a message naming two types
// that read alike writes (spec 9.1, types.h's type_name_qualified). And how
// a debugger names it (spec 10.7): Name, alike_suffix's after it too
// (Node$2), in its module's namespace, or in none for the program's and
// Preload's (Type.debug_name, debug_scope). An instance's names are made
// again from its generic's (check_generic.cpp's name_struct_instance).
static void name_scope(Checker *c, Type *t, Ast *decl) {
    s32 scope = c->file->scopes.count ? check_scope_of(c, decl->pos.file) : 0;
    String suffix = alike_suffix(c, decl);
    t->scope_name = c->file->scopes.count ? c->file->scopes[scope].name : str("program");
    t->qualified_name = string_printf(c->arena, STR_FMT "." STR_FMT STR_FMT, STR_ARG(t->scope_name), STR_ARG(t->name),
                                      STR_ARG(suffix));
    t->debug_name = t->name;
    if (suffix.count) t->debug_name = string_printf(c->arena, STR_FMT STR_FMT, STR_ARG(t->name), STR_ARG(suffix));
    if (scope != 0 && scope != c->file->preload_scope) t->debug_scope = c->file->scopes[scope].name;
}

// Makes enum e's Type, e->declared, over integer type `integer`, whose
// size, alignment and sign it has, in c's arena, as a struct's is: the
// program's enums' (declare_top_level), named in their scopes
// (name_scope), and Operating_System's, the language's own, in none.
static void declare_enum_type(Checker *c, Ast_Enum *e, Type *integer) {
    Type *t = arena_new<Type>(c->arena);
    t->kind = TYPE_ENUM;
    t->name = e->name;
    set_enum_integer(t, integer);
    t->is_flags = e->is_flags;
    t->enum_decl = e;
    t->arena = c->arena;
    e->declared = t;
}

// The tree's predeclared enum (spec 2.5),
// `Operating_System :: enum { WINDOWS :: 1; LINUX :: 2; }`: made the first
// time, resolved, its Type made as declare_top_level makes an enum's, and
// kept on the tree, so every checker of the tree, a decider's and
// check()'s, has the one type, and a constant a decider resolved as OS
// compares with check()'s OS. It's in the arena the tree's nodes are in,
// which the decider and the checker share.
static Ast_Enum *operating_system(Checker *c, Ast_File *file) {
    if (file->operating_system) return file->operating_system;
    Ast_Enum *e = ast_new<Ast_Enum>(c->arena, AST_ENUM, {0, 0, 0});
    e->name = str(OPERATING_SYSTEM);
    for (const Operating_System_Member &member : OPERATING_SYSTEM_MEMBERS) {
        array_add(&e->members, operating_system_member(c->arena, member.name, member.value));
    }
    e->resolve = RESOLVE_DONE;
    declare_enum_type(c, e, &type_int);
    file->operating_system = e;
    return e;
}

// Puts the predeclared names in c->predeclared, which every scope sees
// before its own (check_top_level_name), and none can take: the enum
// Operating_System, and OS, an Ast_Const as a checked
// `OS :: Operating_System.LINUX;` would be: of the enum, folded, done. Its
// value, though, isn't that one's member access but an integer literal of
// the same number, typed as the enum (so #run's walk, which reaches a
// constant's value, finds one). OS's value is the program's system, the
// host's when the tree names none. Each built-in procedure is an
// Ast_Builtin, which only a call's callee may name (check_expr.cpp's
// check_callee). All are written nowhere: their position is 0:0.
static void declare_predeclared(Checker *c, Ast_File *file) {
    Ast_Enum *system = operating_system(c, file);
    table_put(&c->predeclared, system->name, (Ast *)system);
    System value = file->system ? file->system : host_system();
    Ast_Const *os = ast_new<Ast_Const>(c->arena, AST_CONST, {0, 0, 0});
    os->name = str(PREDECLARED_CONSTANTS[0].name);  // the table's one entry (its static_assert)
    os->value = integer_literal(c->arena, value, system->declared, {0, 0, 0});
    os->type = system->declared;
    os->is_constant = true;
    os->constant = value;
    os->resolve = RESOLVE_DONE;
    table_put(&c->predeclared, os->name, (Ast *)os);
    for (const Builtin_Procedure &entry : BUILTIN_PROCEDURES) {
        // check_builtin_call and lowering index the table by Array_Builtin.
        RIG_ASSERT(&BUILTIN_PROCEDURES[entry.builtin] == &entry);
        Ast_Builtin *builtin = ast_new<Ast_Builtin>(c->arena, AST_BUILTIN, {0, 0, 0});
        builtin->name = str(entry.name);
        builtin->builtin = entry.builtin;
        table_put(&c->predeclared, builtin->name, (Ast *)builtin);
    }
}

// The name a top-level declaration declares.
static String declared_name(Ast *decl) {
    switch (decl->kind) {
    case AST_PROC: return ((Ast_Proc *)decl)->name;
    case AST_VAR: return ((Ast_Var *)decl)->name;
    case AST_CONST: return ((Ast_Const *)decl)->name;
    case AST_STRUCT: return ((Ast_Struct *)decl)->name;
    case AST_ENUM: return ((Ast_Enum *)decl)->name;
    case AST_LOAD: return ((Ast_Load *)decl)->alias;  // a named import's (spec 2.14)
    case AST_LIBRARY: return ((Ast_Library *)decl)->name;
    default: RIG_ASSERT(!"not a top-level declaration"); return {};
    }
}

// Puts top-level declaration `decl`, named `name`, of scope `scope`, where
// its visibility `v` puts it (spec 2.14): a #scope_file one among its file's
// names (Checker.file_names), counted in its scope's file_only, any other
// among its scope's; and counts it in top_level_names. declare_top_level
// puts a whole declaration and a broken one's name so.
static void put_top_level(Checker *c, Ast *decl, String name, s32 scope, Visibility v) {
    s32 file = decl->pos.file;
    table_put(v == VISIBILITY_FILE ? &c->file_names[file] : &c->check_scopes[scope].names, name, decl);
    if (v == VISIBILITY_FILE) c->check_scopes[scope].file_only++;
    c->top_level_names++;
}

// What declare_top_level declares: `declarations`, in load order, and each
// named import (spec 2.14), J :: #import "json";, its Ast_Load in its place
// among them by load order, so a name declared twice is said at the later
// whichever kind each is. The tree's loads are in load order too
// (Ast_File).
static Array<Ast *> with_named_imports(Checker *c, Array<Ast *> declarations) {
    Array<Ast *> all = {};
    s64 next = 0;
    for (s64 i = 0; i < c->file->loads.count; i++) {
        Ast_Load *load = c->file->loads[i];
        if (!load->alias.count) continue;
        while (next < declarations.count && ast_before(c->file, declarations[next]->pos, load->alias_pos)) {
            array_add(&all, declarations[next++]);
        }
        array_add(&all, (Ast *)load);
    }
    while (next < declarations.count) array_add(&all, declarations[next++]);
    return all;
}

// A struct's Type, named as s is, kept in s->declared, its layout worked
// out later (resolve_struct): a declared struct's, made with the top
// level's names (declare_top_level), or a generic struct's instance's
// (spec 3.23, check_generic.cpp's make_struct_instance).
static Type *new_struct_type(Checker *c, Ast_Struct *s) {
    Type *t = arena_new<Type>(c->arena);
    t->kind = TYPE_STRUCT;
    t->name = s->name;
    name_scope(c, t, s);
    t->align = 1;
    t->decl = s;
    t->arena = c->arena;  // so its pointer types are freed with it (type_pointer_to)
    t->is_union = s->is_union;
    t->is_tagged = s->is_tagged;  // its tag's type comes with its layout (lay_out_tag)
    s->declared = t;
    return t;
}

// Adds scope `scope` to `imports`, unless it's there.
static void add_import(Array<s32> *imports, s32 scope) {
    for (s64 i = 0; i < imports->count; i++) {
        if ((*imports)[i] == scope) return;
    }
    array_add(imports, scope);
}

// Each file's file-only #imports and each scope's #imports (spec 2.14), from
// the tree's loads: an #import, or a #load that is one, of a module whose
// scope the loader gave it (Ast_Load.imports); an #import after #scope_file
// is its file's alone (Checker.file_imports), any other its scope's
// (Check_Scope.imports). Each scope is listed once, and a scope's import of
// itself, a module's #import of its own name, adds nothing. A named import,
// J :: #import "json";, imports nothing plainly: json's names are J.x
// alone. A decider knows the loads read when it was made here, and those of
// the files the branches read apart (Checker.joined_scopes).
static void declare_imports(Checker *c) {
    Ast_File *file = c->file;
    for (s64 i = 0; i < file->loads.count; i++) {
        Ast_Load *load = file->loads[i];
        if (load->imports < 0 || load->alias.count) continue;
        s32 holder = load->pos.file;
        s32 scope = check_scope_of(c, holder);
        if (load->imports == scope || load->imports >= c->check_scopes.count) continue;
        // declare_top_level made a list for every file read.
        RIG_ASSERT(holder < c->file_imports.count);
        bool file_only = load->visibility == VISIBILITY_FILE;
        add_import(file_only ? &c->file_imports[holder] : &c->check_scopes[scope].imports, load->imports);
    }
}

// The declaration that already has `name` where one of file `file`, in
// scope `scope`, of visibility `v`, would go (spec 2.14): a scope's own
// names and its files' #scope_file names share one set per file, so a
// #scope_file name meets the scope's names and its own file's, and any
// other meets the scope's and every one of its files' #scope_file names,
// the first of them in load order. Null when none has it.
static Ast *declared_in_scope(Checker *c, s32 scope, s32 file, String name, Visibility v) {
    Ast **found = table_get(&c->check_scopes[scope].names, name);
    if (found) return *found;
    if (v == VISIBILITY_FILE) {
        found = table_get(&c->file_names[file], name);
        return found ? *found : nullptr;
    }
    Ast *first = nullptr;
    for (s32 f = 0; c->check_scopes[scope].file_only && f < (s32)c->file_names.count; f++) {
        if (check_scope_of(c, f) != scope) continue;
        found = table_get(&c->file_names[f], name);
        if (found && (!first || ast_before(c->file, (*found)->pos, first->pos))) first = *found;
    }
    return first;
}

// The visibility a declaration of `name` in `scope`, of visibility `v`,
// meets the others with (declared_in_scope): its own, but the program
// scope's main is one name whatever its visibility (spec 7.4), so a
// #scope_file main meets every other file's main too: the program has one
// entry point.
static Visibility meets_as(s32 scope, String name, Visibility v) {
    return scope == 0 && string_eq(name, str("main")) ? VISIBILITY_EXPORT : v;
}

// The top level's names, scope by scope (spec 2.14, 4.6), so procedures,
// globals, constants, structs and enums can be used before they're
// declared. A declaration goes into its file's #scope_file names
// (Checker.file_names) or its scope's own names (Check_Scope.names), which
// share one set per file: a global can't have a procedure's name, nor a
// #scope_file name another file's public one, of one scope; names of
// different scopes never clash, and two files' #scope_file names never
// meet. The predeclared names, Operating_System, OS and the built-in
// procedures, come first (declare_predeclared): a top-level declaration of
// one of their names, in any scope, is refused, at its name, and isn't
// declared, so every use means the predeclared one. (A local may hide one,
// as it may any of the top level's names.) So is any other scope's
// declaration of one of Preload's public names, which every scope sees:
// Preload comes first in load order, so its names are declared by then.
// Then the whole declarations of `declarations`, in order, load order: a
// name declared twice in one set keeps the earlier declaration and is
// reported at the later one. The program scope's main, whatever its
// visibility, is where the program starts (Ast_Proc.is_program_main): one
// name, which a #scope_file main in another file of the program meets too
// (meets_as), so there is one. The scopes' #imports are listed first
// (declare_imports). Each struct gets its Type here, if it has none yet
// (a decider made it, and what it worked out uses it), still without its
// layout, so a pointer can name it from anywhere; one a decider found in a
// circle, or too big, is done, and keeps having none; a generic one never
// has one, being no type (spec 3.23). Each enum gets its Type here too,
// once, over int until check_enum_type finds its integer type, when that
// isn't a built-in type's name. A decider names the Types it makes before
// load order is final (a file a taken branch loads may come before files it
// read already), so with report each of them, and each struct instance it
// made, is named again: its $2 is worked out in the final order
// (name_scope). An operator (spec 7.13) declares no name: it joins
// c->operators, by its token, in order; a broken one's token is noted in
// c->operators_broken. Then the broken entries' names.
// With report, check()'s, the mistakes are said (a built-in type's name, a
// predeclared name, a name already declared); without, a decider's, the same
// one keeps a name, silently: check() says them once, later. Returns whether a
// broken entry lost its name, or may hold other declarations
// (Ast_Proc.might_declare): check()'s main rule.
static bool declare_top_level(Checker *c, Array<Ast *> declarations, bool report) {
    declare_predeclared(c, c->file);
    // A scope for each of the tree's, and the program's alone in a tree no
    // loader made; a table and a list for each file read.
    s64 scopes = c->file->scopes.count ? c->file->scopes.count : 1;
    while (c->check_scopes.count < scopes) array_add(&c->check_scopes, Check_Scope{});
    while (c->file_names.count < c->diag->files.count) array_add(&c->file_names, Table<Ast *>{});
    while (c->file_imports.count < c->diag->files.count) array_add(&c->file_imports, Array<s32>{});
    declare_imports(c);
    s32 preload = c->file->preload_scope;
    Array<Ast *> named = with_named_imports(c, declarations);
    for (s64 i = 0; i < named.count; i++) {
        Ast *decl = named[i];
        // rig test's made main (Ast_File.made_main) declares no name: it's
        // where the program starts, in place of the program's own main.
        if (decl == c->file->made_main) {
            c->file->made_main->is_program_main = true;
            continue;
        }
        // A broken operator's token is noted, for the uses it might have
        // served to say nothing more (spec 9.2).
        if (decl->kind == AST_PROC && ((Ast_Proc *)decl)->is_broken) {
            Token_Kind op = ((Ast_Proc *)decl)->op;
            if (op != TOKEN_EOF && op != TOKEN_OPERATOR) c->operators_broken[op] = true;
            continue;
        }
        // An operator declares no name (spec 7.13): it's listed by its
        // token, for the uses of its operator to choose from.
        if (decl->kind == AST_PROC && ((Ast_Proc *)decl)->op != TOKEN_EOF) {
            array_add(&c->operators[((Ast_Proc *)decl)->op], (Ast_Proc *)decl);
            continue;
        }
        if (decl->kind == AST_STRUCT) {
            Ast_Struct *s = (Ast_Struct *)decl;
            if (!s->declared && s->resolve == RESOLVE_NOT_YET && !s->is_generic) {
                new_struct_type(c, s);
            } else if (s->declared && report) {
                name_scope(c, s->declared, s);
            }
        }
        if (decl->kind == AST_ENUM) {
            // An enum's Type (spec 3.18), made once, as a struct's, over the
            // built-in integer type its name after the keyword is, which
            // type_from_name gives without resolving anything. Any other
            // name gives int here: check_enum_type finds the integer type
            // it's an alias of, where it's first needed, or says what's
            // wrong with it.
            Ast_Enum *e = (Ast_Enum *)decl;
            if (!e->declared) {
                Type *integer = e->type_expr ? type_from_name(e->type_expr->name) : &type_int;
                if (!integer || integer->kind != TYPE_INTEGER) integer = &type_int;
                declare_enum_type(c, e, integer);
                name_scope(c, e->declared, e);
            } else if (report) {
                name_scope(c, e->declared, e);
            }
        }
        // A built-in type's name always means the built-in type
        // (resolve_type_or_void looks there first), so a struct or an enum
        // of that name could never be named: "'u8' is a built-in type", and
        // it isn't declared. Its fields or members are still checked, for
        // their own mistakes.
        String name = declared_name(decl);
        if ((decl->kind == AST_STRUCT || decl->kind == AST_ENUM) && type_from_name(name)) {
            if (report) diag_error(c->diag, decl->pos, "'" STR_FMT "' is a built-in type", STR_ARG(name));
            continue;
        }
        const char *meaning = predeclared_meaning(name);
        if (meaning) {
            if (report) {
                diag_error(c->diag, declared_at(decl), "'" STR_FMT "' is predeclared: it's %s", STR_ARG(name), meaning);
            }
            continue;
        }
        // Said at the later one, naming the earlier, which keeps the name:
        // Preload's public one, in any other scope, or one of its own set.
        // Both passes take it so, check()'s and a decider's, which agree on
        // what a name means.
        s32 file = decl->pos.file;
        s32 scope = check_scope_of(c, file);
        Visibility v = ast_visibility(decl);
        Ast *earlier = preload >= 0 && scope != preload ? public_name(c, preload, name) : nullptr;
        if (!earlier) earlier = declared_in_scope(c, scope, file, name, meets_as(scope, name, v));
        if (earlier) {
            if (report) {
                Position at = declared_at(earlier);
                diag_error(c->diag, declared_at(decl), "'" STR_FMT "' is already declared at " STR_FMT ":%d:%d",
                           STR_ARG(name), STR_ARG(c->diag->files[at.file].path), at.line, at.col);
            }
            continue;
        }
        put_top_level(c, decl, name, scope, v);
        // Not with rig test's made main, which takes its place (a decider
        // may have set it before the main was made).
        if (decl->kind == AST_PROC && scope == 0 && string_eq(name, str("main"))) {
            ((Ast_Proc *)decl)->is_program_main = !c->file->made_main;
            ((Ast_Proc *)decl)->is_displaced_main = c->file->made_main != nullptr;
        }
        // Preload's Type_Info and Any (spec 3.16), which type_info(T) and
        // the conversion to Any need: a struct of that name in Preload's
        // scope. No other scope can declare either, Preload having them;
        // without Preload (a test's single file, or Load_Options.no_preload)
        // they stay null. Type_Info is kept on the tree too, for lowering: a
        // struct instance's description holds a *Type_Info for each type it
        // was given (spec 3.23).
        bool in_preload = preload >= 0 && scope == preload;
        if (decl->kind == AST_STRUCT && in_preload) {
            if (string_eq(name, str("Type_Info"))) {
                c->type_info_type = ((Ast_Struct *)decl)->declared;
                c->file->type_info_type = c->type_info_type;
            }
            if (string_eq(name, str("Any"))) c->any_type = ((Ast_Struct *)decl)->declared;
        }
        // And the context's three (spec 7.10), found the same way and kept
        // on the tree, which lowering and the walk of a #run read too: the
        // struct Context, the global default_context and the procedure
        // __runtime_init. Without Preload they stay null, and the program
        // has no context.
        if (in_preload) {
            if (decl->kind == AST_STRUCT && string_eq(name, str("Context"))) {
                c->file->context_type = ((Ast_Struct *)decl)->declared;
            }
            if (decl->kind == AST_VAR && string_eq(name, str("default_context"))) {
                c->file->default_context = (Ast_Var *)decl;
            }
            if (decl->kind == AST_PROC && string_eq(name, str("__runtime_init"))) {
                c->file->runtime_init = (Ast_Proc *)decl;
            }
            // And the procedure main's prologue calls next, with C's argc
            // and argv (spec 7.4, 10.5): with it, main is given them, two
            // hidden parameters (lower.cpp); without Preload, main takes
            // none.
            if (decl->kind == AST_PROC && string_eq(name, str("__save_command_line"))) {
                c->file->save_command_line = (Ast_Proc *)decl;
            }
            // And the one #compiler procedure the program's own code may
            // call (spec 8.1, 10.5), which lowering makes a panic, the
            // runtime error Basic's assert ends with: only a #compiler one,
            // since any other would be an ordinary procedure, called as
            // one.
            if (decl->kind == AST_PROC && ((Ast_Proc *)decl)->is_compiler &&
                string_eq(name, str("__runtime_error"))) {
                c->file->runtime_error = (Ast_Proc *)decl;
            }
            // And the resizable arrays' layout (spec 3.17), whose last field
            // is the allocator a [..]T holds: without it, no [..]T.
            if (decl->kind == AST_STRUCT && string_eq(name, str("Resizable_Array"))) {
                c->file->resizable_array_type = ((Ast_Struct *)decl)->declared;
            }
            // And what a default #caller_location is (spec 7.2), a call's
            // place, which lowering fills in, as it does the one a built-in
            // procedure passes its helper: without it, no such default.
            if (decl->kind == AST_STRUCT && string_eq(name, str("Source_Code_Location"))) {
                c->file->source_code_location_type = ((Ast_Struct *)decl)->declared;
            }
            // And the helpers the built-in procedures call, which lowering
            // and the walk of a #run read.
            if (decl->kind == AST_PROC) {
                for (const Builtin_Procedure &builtin : BUILTIN_PROCEDURES) {
                    if (string_eq(name, str(builtin.helper))) c->file->array_procs[builtin.builtin] = (Ast_Proc *)decl;
                }
            }
        }
    }
    array_free(&named);
    // The struct instances a decider made, in the order it made them, so
    // each one's arguments are named again before it: named again too. One
    // whose layout the decider found wrong has no type (resolve_struct).
    for (s64 i = 0; report && i < c->file->struct_instances.count; i++) {
        Ast_Instance *inst = c->file->struct_instances[i];
        if (!inst->structure->declared) continue;
        name_scope(c, inst->structure->declared, inst->structure);
        name_struct_instance(c, inst);
    }
    // Then the broken ones (parser.h), the names of declarations the parser
    // gave up on. Each is declared, with an unknown type, so its uses are
    // nothing to report; the syntax error already was. Nothing is said
    // about them either: a name that's also declared whole may only look
    // twice declared because of the syntax error, and calls are better
    // checked against the whole declaration, wherever it is. One with no
    // name, or with one that may be a stray word before a block
    // (Ast_Proc.might_declare), could have declared anything, in the
    // program's scope main included. One with a predeclared name, or
    // Preload's in another scope, isn't declared either, silently: the name
    // is the predeclared enum's, constant's or built-in's, or Preload's. A
    // broken operator's (spec 7.13), whose first token is 'operator', loses
    // no name: an operator declares none. Each goes where its visibility
    // puts it, as a whole declaration would; one that may be a type's
    // (`Table t = 5;`), a guess, hides no import's from there
    // (check_top_level_name), and a guess of a built-in type's name (`int
    // count = 5;`) is never the one meant, so it isn't declared.
    bool lost_a_name = false;
    for (s64 i = 0; i < declarations.count; i++) {
        if (declarations[i]->kind != AST_PROC) continue;
        Ast_Proc *proc = (Ast_Proc *)declarations[i];
        if (!proc->is_broken || proc->op != TOKEN_EOF) continue;
        s32 file = proc->pos.file;
        s32 scope = check_scope_of(c, file);
        if (scope == 0 && (!proc->name.count || proc->might_declare)) lost_a_name = true;
        if (!proc->name.count) continue;
        if (table_get(&c->predeclared, proc->name) || (proc->is_guess && type_from_name(proc->name))) continue;
        if (preload >= 0 && scope != preload && public_name(c, preload, proc->name)) continue;
        if (declared_in_scope(c, scope, file, proc->name, meets_as(scope, proc->name, proc->visibility))) continue;
        put_top_level(c, proc, proc->name, scope, proc->visibility);
    }
    return lost_a_name;
}

// The deciding mode (spec 4.9, checker.h's rules): a checker that decides
// the top-level #ifs before anything else is checked, so it knows only what
// can be known then: the base's declarations, outside every #if, in the
// files read before the first decision, and, for the conditions in the files
// the branches read, what those files' #imports show of the base
// (name_since_the_base). It has no compile-time world (its #runs are
// refused, check_run) and no body of its own to check; what it works out of
// the base on the way stays on the nodes for check().

Checker *check_decider_new(Ast_File *file, Arena *a, Diagnostics *d) {
    Checker *c = (Checker *)heap_realloc(nullptr, sizeof(Checker));
    *c = {};
    c->arena = a;
    c->diag = d;
    c->file = file;
    c->deciding = true;
    c->branch_names.procs = file->procs.count;
    c->branch_names.globals = file->globals.count;
    c->branch_names.loads = file->loads.count;
    file->base_files = d->files.count;
    Array<Ast *> declarations = ast_declarations(file);
    declare_top_level(c, declarations, false);
    array_free(&declarations);
    return c;
}

void check_decide(Checker *c, Ast_If_Directive *first) {
    // A file that failed to load, or a condition that failed, since the last
    // decision may declare the name a condition misses, so it isn't unknown
    // (Checker.lost_a_file).
    c->lost_a_file = c->file->lost_a_file;
    decide_if(c, first);
}

// What a Checker holds of its own, freed alike by check() and
// check_decider_free: a field that needs freeing is freed here, for both.
// The compile-time world (Checker.world) isn't freed here: check() frees
// the one it made itself (compile_time_free), never its caller's, and a
// decider has none.
static void free_checker_fields(Checker *c) {
    table_free(&c->predeclared);
    Array<Check_Scope> *all[] = {&c->check_scopes, &c->joined_scopes, &c->joined_files};
    for (Array<Check_Scope> *scopes : all) {
        for (s64 i = 0; i < scopes->count; i++) {
            table_free(&(*scopes)[i].names);
            array_free(&(*scopes)[i].imports);
        }
        array_free(scopes);
    }
    for (s64 i = 0; i < c->file_names.count; i++) table_free(&c->file_names[i]);
    array_free(&c->file_names);
    for (s64 i = 0; i < c->file_imports.count; i++) array_free(&c->file_imports[i]);
    array_free(&c->file_imports);
    table_free(&c->ambiguous);
    array_free(&c->withdrawn_messages);
    array_free(&c->unsized_c_parts);
    array_free(&c->scopes);
    array_free(&c->scope_owners);
    array_free(&c->lost_names);
    array_free(&c->loops);
    array_free(&c->resolving);
    array_free(&c->too_deep);
    for (s64 i = 0; i < c->indexed.count; i++) table_free(&c->indexed[i]->member_index);
    array_free(&c->indexed);
    for (s32 op = 0; op < TOKEN_KIND_COUNT; op++) array_free(&c->operators[op]);
    table_free(&c->operator_symbols);
    for (s32 place = 0; place < BRANCH_NAME_PLACE_COUNT; place++) table_free(&c->branch_names.places[place]);
    array_free(&c->branch_names.declarations);
}

void check_decider_free(Checker *c) {
    free_checker_fields(c);
    free(c);
}

// The top level check() checked with, handed to a Checker of its own on the
// heap, kept for an editor in editor mode (Ast_File.kept) instead of freed:
// the predeclared names and the top-level tables, which c then no longer
// holds. Their keys are the names in the tree, which outlives them. It
// knows the tree and its arena, but no Diagnostics: it's looked in quietly
// (check_top_level_name).
static void keep_top_level(Checker *c) {
    RIG_ASSERT(!c->file->kept);
    Checker *kept = (Checker *)heap_realloc(nullptr, sizeof(Checker));
    *kept = {};
    kept->arena = c->arena;
    kept->file = c->file;
    kept->predeclared = c->predeclared;
    kept->check_scopes = c->check_scopes;
    kept->file_names = c->file_names;
    kept->file_imports = c->file_imports;
    kept->top_level_names = c->top_level_names;
    c->predeclared = {};
    c->check_scopes = {};
    c->file_names = {};
    c->file_imports = {};
    c->file->kept = kept;
}

void check_kept_free(Ast_File *file) {
    if (file->kept) {
        free_checker_fields(file->kept);
        free(file->kept);
        file->kept = nullptr;
    }
    array_free(&file->kept_scopes);
    array_free(&file->kept_declarations);
}

// What check_visible_names lists in one tier of the top level (it says
// which): each name the tier's tables declare is listed in `here`, so the
// tiers after it, farther, don't list it (`nearer`).
struct Visible_Names {
    Checker *kept;
    s32 file;            // the names listed are those it sees
    Table<bool> nearer;  // the names the tiers before this one declare
    Table<bool> here;    // the names this tier declares
    Array<Ast *> *out;
};

// One table's declarations, `found`, into v's list: those of a name no
// nearer tier declares, and, from a scope imported (`imported`, scope
// `scope`), only the public ones (public_name). A guess (is_guessed_entry)
// is one only when a lookup in file `v->file` finds it.
static void add_visible(Visible_Names *v, Table<Ast *> *found, s32 scope, bool imported) {
    for (s64 i = 0; i < found->capacity; i++) {
        Table_Slot<Ast *> *slot = &found->slots[i];
        if (!slot->used || table_get(&v->nearer, slot->key)) continue;
        if (imported && !public_name(v->kept, scope, slot->key)) continue;
        if (is_guessed_entry(slot->value) &&
            check_top_level_name(v->kept, slot->key, {v->file, 1, 1}, true) != slot->value) {
            continue;
        }
        array_add(v->out, slot->value);
        table_put(&v->here, slot->key, true);
    }
}

// The end of a tier: its names hide the farther tiers'.
static void end_tier(Visible_Names *v) {
    for (s64 i = 0; i < v->here.capacity; i++) {
        if (v->here.slots[i].used) table_put(&v->nearer, v->here.slots[i].key, true);
    }
    table_free(&v->here);
}

void check_visible_names(Checker *kept, s32 file, Array<Ast *> *out) {
    // Tier by tier, as check_top_level_name looks: the file's #scope_file
    // names, its scope's own, its and its scope's imports' (together), and
    // Preload's.
    Visible_Names v = {kept, file, {}, {}, out};
    s32 scope = check_scope_of(kept, file);
    if (file >= 0 && file < kept->file_names.count) add_visible(&v, &kept->file_names[file], scope, false);
    end_tier(&v);
    if (scope < kept->check_scopes.count) add_visible(&v, &kept->check_scopes[scope].names, scope, false);
    end_tier(&v);
    // The scopes imported, each once: a module the file and its scope both
    // import, or imported twice, gives its names once.
    Array<s32> imported = {};
    for (s32 pass = 0; pass < 2; pass++) {
        Array<s32> *imports = nullptr;
        if (pass == 0 && file >= 0 && file < kept->file_imports.count) imports = &kept->file_imports[file];
        if (pass == 1 && scope < kept->check_scopes.count) imports = &kept->check_scopes[scope].imports;
        for (s64 i = 0; imports && i < imports->count; i++) {
            s32 other = (*imports)[i];
            bool seen = other == scope;
            for (s64 j = 0; j < imported.count && !seen; j++) seen = imported[j] == other;
            if (!seen) array_add(&imported, other);
        }
    }
    for (s64 i = 0; i < imported.count; i++) {
        s32 other = imported[i];
        if (other >= 0 && other < kept->check_scopes.count) {
            add_visible(&v, &kept->check_scopes[other].names, other, true);
        }
    }
    end_tier(&v);
    // Preload's, which every scope sees, unless it's the file's own scope
    // or imported (above), its names listed already.
    s32 preload = kept->file->preload_scope;
    bool listed = preload == scope;
    for (s64 i = 0; i < imported.count && !listed; i++) listed = imported[i] == preload;
    if (preload >= 0 && preload < kept->check_scopes.count && !listed) {
        add_visible(&v, &kept->check_scopes[preload].names, preload, true);
    }
    end_tier(&v);
    table_free(&v.nearer);
    array_free(&imported);
}

// Whether top-level declaration `decl` is one a use at `at` would see
// (spec 2.14), had it been declared outside every #if: one of at's own
// file, one of at's scope that isn't another file's #scope_file one, or a
// public one of a scope at's file or scope imports, or of Preload. The
// imports are read from the tree's loads, so a file read since the decider
// was made counts as check() will count it.
static bool seen_from(Checker *c, Ast *decl, Position at) {
    s32 file = decl->pos.file;
    if (file == at.file) return true;
    s32 scope = check_scope_of(c, file), at_scope = check_scope_of(c, at.file);
    Visibility v = ast_visibility(decl);
    if (scope == at_scope) return v != VISIBILITY_FILE;
    if (decl->kind == AST_LOAD || !public_in(v, scope)) return false;  // a named import isn't passed on
    if (scope == c->file->preload_scope) return true;
    for (s64 i = 0; i < c->file->loads.count; i++) {
        Ast_Load *load = c->file->loads[i];
        if (load->imports != scope || load->alias.count) continue;  // a named import shows nothing plainly
        s32 holder = load->pos.file;
        bool sees = load->visibility == VISIBILITY_FILE ? holder == at.file : check_scope_of(c, holder) == at_scope;
        if (sees) return true;
    }
    return false;
}

// Adds `decl`, which declares `name` in `place`, to the index, after the
// ones of that name and place already there.
static void index_branch_name(Branch_Names *n, Branch_Name_Place place, String name, Ast *decl) {
    s32 added = (s32)n->declarations.count;
    array_add(&n->declarations, {decl, -1});
    Branch_Declarations *same = table_get(&n->places[place], name);
    if (same) {
        n->declarations[same->last].next = added;
        same->last = added;
    } else {
        table_put(&n->places[place], name, {added, added});
    }
}

// Adds what `block`, a top-level #if's branch, declares right inside it;
// the #ifs nested in it are added to *nested, to look into in turn.
static void index_branch(Branch_Names *n, Ast_Block *block, Array<Ast_If_Directive *> *nested) {
    for (s64 i = 0; i < block->statements.count; i++) {
        Ast *s = block->statements[i];
        switch (s->kind) {
        case AST_LOAD:
            // A named import declares its name (spec 2.14); a #load or a
            // plain #import declares nothing.
            if (!((Ast_Load *)s)->alias.count) break;
            [[fallthrough]];
        case AST_PROC:
        case AST_VAR:
        case AST_CONST:
        case AST_STRUCT:
        case AST_ENUM:
        case AST_LIBRARY: index_branch_name(n, BRANCH_NAME_WRITTEN, declared_name(s), s); break;
        case AST_IF_DIRECTIVE: array_add(nested, (Ast_If_Directive *)s); break;
        default: break;  // a #run declares nothing
        }
    }
}

// Adds `decl`, which declares `name` and joined the top level since the
// base, to the index in `place`, and to the names that joined its scope, or
// its file when it's #scope_file (Checker.joined_scopes, joined_files): the
// first of a name, a guess giving way to any other (Ast_Proc.is_guess).
static void index_joined_name(Checker *c, Branch_Name_Place place, String name, Ast *decl) {
    index_branch_name(&c->branch_names, place, name, decl);
    s32 file = decl->pos.file;
    bool file_only = ast_visibility(decl) == VISIBILITY_FILE;
    Check_Scope *joined = file_only ? &c->joined_files[file] : &c->joined_scopes[check_scope_of(c, file)];
    Ast **found = table_get(&joined->names, name);
    if (!found || is_guessed_entry(*found)) table_put(&joined->names, name, decl);
}

// Adds to the index what the tree gained since the last look: the
// declarations that joined the top level, named imports among them, and the
// #imports that did in files the branches read (Checker.joined_scopes), then
// every branch of every top-level #if read, the nested #ifs' through a
// worklist rather than by recursion, and an else #if chain along a loop: a
// chain of generated arms may be long (parse_if says why).
static void index_branches(Checker *c) {
    Ast_File *file = c->file;
    Branch_Names *n = &c->branch_names;
    // The program's scope alone in a tree no loader made, as in declare_top_level.
    s64 scopes = file->scopes.count ? file->scopes.count : 1;
    while (c->joined_scopes.count < scopes) array_add(&c->joined_scopes, Check_Scope{});
    while (c->joined_files.count < c->diag->files.count) array_add(&c->joined_files, Check_Scope{});
    for (; n->procs < file->procs.count; n->procs++) {
        Ast_Proc *proc = file->procs[n->procs];
        index_joined_name(c, BRANCH_NAME_PROC, proc->name, proc);
    }
    for (; n->globals < file->globals.count; n->globals++) {
        Ast *global = file->globals[n->globals];
        index_joined_name(c, BRANCH_NAME_GLOBAL, declared_name(global), global);
    }
    for (; n->loads < file->loads.count; n->loads++) {
        Ast_Load *load = file->loads[n->loads];
        if (load->alias.count) {
            index_joined_name(c, BRANCH_NAME_LOAD, load->alias, load);
        } else if (load->imports >= 0 && !load->in_branch) {
            s32 holder = load->pos.file;
            s32 scope = check_scope_of(c, holder);
            if (load->imports == scope) continue;  // of itself, as in declare_imports
            bool file_only = load->visibility == VISIBILITY_FILE;
            add_import(file_only ? &c->joined_files[holder].imports : &c->joined_scopes[scope].imports, load->imports);
        }
    }
    Array<Ast_If_Directive *> work = {};
    for (; n->ifs < file->ifs.count; n->ifs++) {
        array_add(&work, file->ifs[n->ifs]);
        while (work.count) {
            Ast *part = array_pop(&work);
            while (part && part->kind == AST_IF_DIRECTIVE) {
                Ast_If_Directive *arm = (Ast_If_Directive *)part;
                index_branch(n, arm->then_block, &work);
                part = arm->else_part;
            }
            if (part && part->kind == AST_BLOCK) index_branch(n, (Ast_Block *)part, &work);
        }
    }
    array_free(&work);
}

// The declaration `name` means at `at`, in a file a branch's #load or
// #import read, when what a decider knew from the start has none for it
// (check_top_level_name): one of the base's all the same, outside every #if
// (spec 4.9), which an #import written outside every #if shows at's file, in
// that file or in another of its scope a branch read; or a named import, C,
// there, of a module of the base's, to reach one by, C.DEBUG, or of one that
// isn't there (imports is -1), which is said already, so nothing more is.
// Null for a name that joined the top level through a branch, which
// check_in_a_branch then says: one of at's own scope, which hides an import's
// as ever, or one that a module it imports has; null for two imports' name,
// said here (the_import_that_has); and null for none's. What the branches
// taken from here on change of a name found so is told at the end
// (check_decided_names), as of any an import had.
static Ast *name_since_the_base(Checker *c, String name, Position at, bool quiet) {
    // A built-in type's name, which a constant may have too, means the type
    // here, and is refused at the end if it doesn't in a body
    // (check_decided_names).
    if (type_from_name(name)) return nullptr;
    index_branches(c);
    s32 scope = check_scope_of(c, at.file);
    Check_Scope *in_file = &c->joined_files[at.file], *in_scope = &c->joined_scopes[scope];
    Ast **own = table_get(&in_file->names, name);
    if (!own || is_guessed_entry(*own)) own = table_get(&in_scope->names, name);
    if (own && !is_guessed_entry(*own)) {
        if ((*own)->kind != AST_LOAD) return nullptr;
        Ast_Load *module = (Ast_Load *)*own;
        return !module->in_branch && module->imports < c->check_scopes.count ? module : nullptr;
    }
    // The base's imports of the scope show nothing of the base's by the name,
    // but a branch may have given one of them the name since.
    Array<s32> *of_the_base = scope < c->check_scopes.count ? &c->check_scopes[scope].imports : nullptr;
    Array<s32> *imports[] = {&in_file->imports, &in_scope->imports, of_the_base};
    Imported_Name imported = {};
    for (Array<s32> *scopes : imports) {
        for (s64 i = 0; scopes && i < scopes->count; i++) {
            s32 other = (*scopes)[i];
            Ast **joined = table_get(&c->joined_scopes[other].names, name);
            if (!joined || (*joined)->kind == AST_LOAD || is_guessed_entry(*joined)) continue;
            if (public_in(ast_visibility(*joined), other)) return nullptr;
        }
        if (scopes) look_in_imports(c, scopes, name, &imported);
    }
    return imported.first ? the_import_that_has(c, name, at, quiet, &imported) : imported.guess;
}

// The #load or #import in a top-level #if's branch that brought file `file`
// into the program: the load that read it, when that load is in one of the
// files read before the decider was made (Ast_File.base_files), else the
// one that brought in the file holding that load, and so on; null when
// `file` is one of those files itself, its declarations written in a
// branch. A file two loads read, a.rig and b.rig both loading c.rig, is
// followed through either: each was read by a branch, so the answer says
// so either way. A #load of a module's module.rig is an #import
// (Ast_Load.imports). At most as many steps as there are loads, so a file
// that loads one that loads it back can't hold the walk.
static Ast_Load *reached_through(Checker *c, s32 file) {
    Array<Ast_Load *> &loads = c->file->loads;
    for (s64 steps = 0; file >= c->file->base_files && steps <= loads.count; steps++) {
        Ast_Load *by = nullptr;
        for (s64 i = 0; i < loads.count && !by; i++) {
            if (loads[i]->file == file && loads[i]->pos.file != file) by = loads[i];
        }
        if (!by) return nullptr;
        if (by->pos.file < c->file->base_files) return by;
        file = by->pos.file;
    }
    return nullptr;
}

// Whether top-level declaration `decl` is written in a branch: inside one
// of the top-level #if chains, each of which holds those nested in it.
static bool written_in_a_branch(Checker *c, Ast *decl) {
    Array<Ast_If_Directive *> &ifs = c->file->ifs;
    for (s64 i = 0; i < ifs.count; i++) {
        if (within(c, decl->pos, ifs[i]->start, ifs[i]->span_end)) return true;
    }
    return false;
}

// Says that `name`, written at `at` where a top-level #if's condition reads
// it, can't decide one: a branch declares it (spec 4.9). `joined` is its
// declaration when that joined the top level, null when it's only written
// in a branch. One that joined from a file a branch's #load or #import read
// (reached_through) isn't written in the #if, so the message says how it
// came, "'LEVEL' is imported by an #import in a top-level #if" or "is
// loaded by a #load in a top-level #if"; the rule is the same. So is one
// that's declared outside every #if when a branch's #import, or one in a
// file a branch read, is what shows it (`shown`), as a built-in type's may be.
static void say_in_a_branch(Checker *c, String name, Position at, Ast *joined, bool shown) {
    Ast_Load *through = joined ? reached_through(c, joined->pos.file) : nullptr;
    bool imported = through ? through->imports >= 0 : shown;
    const char *how = imported ? "imported by an #import" : through ? "loaded by a #load" : "declared";
    diag_error(c->diag, at, "'" STR_FMT "' is %s in a top-level #if, so it can't decide another top-level #if",
               STR_ARG(name), how);
}

// The name's declarations are looked up in the index, brought up to date
// first (index_branches): those that joined the top level since the base,
// the procedures, then the globals, then the named imports, and after them
// those written in a branch. Only those the use at `at` would see count
// (seen_from), so one it doesn't see is passed over for the next: a name
// only another scope, or another file's #scope_file, declares is no name of
// at's, and is unknown there. Of a module's name, C.x, those that are among
// the public names of its scope, `module`, count.
bool check_in_a_branch(Checker *c, String name, Position at, s32 module) {
    index_branches(c);
    Branch_Names *n = &c->branch_names;
    bool found = false;
    Ast *joined = nullptr;  // the declaration found among those that joined the top level
    for (s32 place = 0; place < BRANCH_NAME_PLACE_COUNT && !found; place++) {
        Branch_Declarations *same = table_get(&n->places[place], name);
        for (s32 i = same ? same->first : -1; i >= 0 && !found; i = n->declarations[i].next) {
            Ast *decl = n->declarations[i].decl;
            found = module < 0 ? seen_from(c, decl, at)
                               : check_scope_of(c, decl->pos.file) == module && decl->kind != AST_LOAD &&
                                     public_in(ast_visibility(decl), module);
            if (found && place != BRANCH_NAME_WRITTEN) joined = decl;
        }
    }
    if (found) say_in_a_branch(c, name, at, joined, false);
    return found;
}

// First in check(), once the whole program's names are declared: looks up
// again, from the same places, the names a decider found among the imports'
// or, in an expression, took for a built-in type's (Ast_File.decided_names).
// A decider knows only what's outside every top-level #if, so a branch taken
// may have declared a name an import had, which hides the import's, or
// imported a second module that has it; or given the program a declaration
// called u8, which u8 in an expression means then (spec 5.20, issue #449).
// The #if, and the types and constants its condition reached, were then
// worked out with one meaning, and the rest of the program would be with
// another (issue #436). That is what check_in_a_branch says of a name found
// nowhere outside the #ifs (say_in_a_branch), or, of two imports', what any
// use of it is told (say_ambiguous), at the first use of the import's
// declaration, or of the type, a condition reached, once however many
// reached it.
//
// The branches taken were picked on a meaning the name doesn't have, so
// this isn't the program that was written, and nothing found wrong in it
// from here on is said (Checker.kept_messages), nor any of its code run. Nor
// is what a condition said of the name's old value, "the condition of '#if'
// must be a bool, not 'int'" of an import's int (issue #445;
// withdraw_failed_condition says which errors those are). A name whose new
// declaration is in the import's own scope, or that now has none, was
// declared twice there, and a broken one had a syntax error: said already,
// both. An alias can't be called u8, which check_const_value says.
static void check_decided_names(Checker *c) {
    Array<Decided_Name> *names = &c->file->decided_names;
    // What something was said of: the declarations, by their addresses, and
    // the built-in types' names, as float and float32 are one type.
    Table<bool> said = {};
    for (s64 i = 0; i < names->count; i++) {
        Decided_Name *read = &(*names)[i];
        String meant = read->decl ? pointer_key((const void *const *)&read->decl) : read->name;
        s64 before = c->diag->messages.count;
        Ast *now = check_top_level_name(c, read->name, read->at);
        if (read->ambiguous >= 0) {
            // Said by a decider, in the order the files were read: it says
            // what was said now, in load order (issue #444).
            if (before < c->diag->messages.count) {
                c->diag->messages[read->ambiguous].message = c->diag->messages[before].message;
                array_add(&c->withdrawn_messages, before);
            }
            continue;
        }
        if (now ? now == read->decl : !check_said_ambiguous(c, read->at)) continue;
        if (now) {
            if (read->decl && check_scope_of(c, now->pos.file) == check_scope_of(c, read->decl->pos.file)) continue;
            if (!read->decl && now->kind == AST_CONST && may_be_alias(c, (Ast_Const *)now)) continue;
        }
        read->changed = true;
        if (now && is_broken_entry(now)) continue;
        if (table_get(&said, meant)) {
            // Two imports' name is told at each use looked up: once here.
            if (before < c->diag->messages.count) array_add(&c->withdrawn_messages, before);
            continue;
        }
        if (now) say_in_a_branch(c, read->name, read->at, now, !read->decl && !written_in_a_branch(c, now));
        table_put(&said, meant, true);
        c->kept_messages = c->diag->messages.count;
        c->file->no_compile_time_code = true;
    }
    Array<Failed_Condition> *failed = &c->file->failed_conditions;
    for (s64 i = 0; i < failed->count; i++) withdraw_failed_condition(c, &(*failed)[i]);
    table_free(&said);
    array_free(failed);
    array_free(names);
}

// Whether `at` is inside constant k's declaration: k's file, from k->pos,
// its name, to k->end, its ';', both included.
static bool inside_declaration(Position at, Ast_Const *k) {
    if (at.file != k->pos.file) return false;
    bool from_name = at.line != k->pos.line ? at.line > k->pos.line : at.col >= k->pos.col;
    bool to_end = at.line != k->end.line ? at.line < k->end.line : at.col <= k->end.col;
    return from_name && to_end;
}

// Whether constant k, which has no type, has a mistake of its own said in
// its declaration, in no instance or in `instance`, the chain one of its
// notes was said in: an error inside it that is no recorded note, or a note
// of a constant that has a type, `X :: cast(Y) 1;` with `Y :: 5;`. That one
// is withdrawn only for another that says the same mistake, so k's answer
// doesn't wait on it, nor is it k's own note, k having none. A note of a
// constant with no type, k's or another's, isn't k's mistake. note_of[m] is
// the constant message m is a note of, null for any other message.
static bool holds_own_mistake(Diagnostics *d, Array<Ast_Const *> note_of, Ast_Const *k, String instance) {
    for (s64 m = 0; m < d->messages.count; m++) {
        Diagnostic *said = &d->messages[m];
        bool same_instance = !said->context.count || string_eq(said->context, instance);
        bool a_mistake = !note_of[m] || note_of[m]->type;
        if (same_instance && a_mistake && inside_declaration(said->pos, k)) return true;
    }
    return false;
}

// Follows constant `k`, written as a type though it's none, through the
// constants its value names in turn, and returns the last: NT, of `U :: T;
// T :: NT;` with `NT :: 5;`. *alias is the last whose value is a name, T,
// the alias whose declaration is the mistake, or null when k's own is none:
// each use of NT itself as a type is a mistake of its own, as each use of a
// name declared nowhere is. So is a constant parameter's, `$N: int`, which
// ends the walk: its binding's value is the argument, maybe a name of the
// caller's, but no declaration made it an alias, so it has no `end`. (A
// circle ends it too, as in may_be_alias.)
static Ast_Const *follow_alias(Checker *c, Ast_Const *k, Ast_Const **alias) {
    *alias = nullptr;
    for (s64 steps = 0; steps <= c->top_level_names && k->end.line && k->value && written_as_name(k->value); steps++) {
        *alias = k;
        Ast *named = k->value->kind == AST_NAME ? ((Ast_Name *)k->value)->decl : nullptr;
        if (!named || named->kind != AST_CONST) break;
        k = (Ast_Const *)named;
    }
    return k;
}

// At the end of check(): withdraws each "'X' is not a type" recorded of a
// constant (Ast_File.constants_not_types, resolve_type_name) whose constant
// has no type and whose declaration holds a mistake of its own
// (holds_own_mistake), said there, which the note only repeats
// (`X :: 1 + "a";`, `X :: (int);`, `X :: cast(Y) 1;` with `Y :: 5;`). It's
// decided here, from the final state alone, so a use before X's declaration
// and one after it get the same, and nothing the checker did between the
// note and here changes (had_errors, a generic struct's refusals). A note
// of a constant with no type is no constant's own mistake, said of itself,
// `X :: cast(X) 1;`, or of another, `X :: cast(Y) 1;` with `Y :: 1 + "a";`;
// nor is a mistake in another declaration its value names, `X :: K + 1;`
// with `K :: 1 + "a";`; and a constant that fails only through its use, a
// circle through a struct's field, `S :: struct { a: C; } g: S; C :: g.a;`,
// has none: their notes stay. A circle of constants is said once, at its
// first (spec 4.8), so only that one's notes go. Each instance of a generic
// procedure clones its local constants at the same places, so a message
// said in an instance (Diagnostic.context) is X's own only when said in the
// note's: another instance's X is another constant. One said in none, a
// top-level constant's (resolve_global enters no instance) or the generic's
// own (check_generic_names), may be. Whether X has a mistake of its own is
// worked out once for each instance its notes are said in
// (holds_own_mistake), not for each note, and the notes are withdrawn
// together, in one pass (diag_withdraw); nothing sorts the messages before:
// the driver prints them once check() is done, and a #run's exit() before
// that prints them only after calling this (withdraw_at_exit). An alias of
// X, `Y :: X;`, repeats X's mistake as X does. The notes left of aliases
// that fail by one declaration, `T :: NT;` with `NT :: 5;` (follow_alias),
// are one mistake: only the first keeps its message, in the order they're
// printed in, whatever order the checker met them in, and of two at one
// place, in two instances, the one said first. Every message from
// Checker.kept_messages on, whatever it says, is withdrawn before them, so
// no note goes because of one, when a name that decided a top-level #if
// means something else now: the program they're about isn't the one written
// (check_decided_names). So are Checker.withdrawn_messages, the conditions'
// errors about such a name among them. Frees the list. Returns how many of
// the messages it withdrew were said before check() began, index
// < said_before: a decider's, which check()'s return leaves out.
static s64 withdraw_repeated_not_a_type(Checker *c, s64 said_before) {
    Ast_File *file = c->file;
    Diagnostics *d = c->diag;
    Array<Constant_Not_A_Type> *notes = &file->constants_not_types;
    Array<Ast_Const *> note_of = {};
    Array<bool> withdraw = {};
    if (c->kept_messages) {
        d->error_count -= d->messages.count - c->kept_messages;
        d->messages.count = c->kept_messages;
        while (notes->count && (*notes)[notes->count - 1].message >= c->kept_messages) notes->count--;
    }
    array_reserve(&note_of, d->messages.count);
    array_reserve(&withdraw, d->messages.count);
    for (s64 m = 0; m < d->messages.count; m++) {
        array_add(&note_of, nullptr);
        array_add(&withdraw, false);
    }
    // What a condition said of a name that means something else now, and an
    // ambiguity's second message. Before the notes, so an alias keeps the
    // first of those left. Those from kept_messages on are gone already.
    for (s64 i = 0; i < c->withdrawn_messages.count; i++) {
        s64 m = c->withdrawn_messages[i];
        if (m < d->messages.count) withdraw[m] = true;
    }
    for (s64 i = 0; i < notes->count; i++) note_of[(*notes)[i].message] = (*notes)[i].constant;
    // Each constant's answer, by its address and the chain of the instance
    // its notes are said in, so many uses of one constant look through the
    // messages once. A key's bytes are put together in `key`, and copied
    // into `keys` when it's new.
    Table<bool> own_mistake = {};
    Arena keys = arena_make();
    Array<u8> key = {};
    Table<s64> first = {};  // the note each alias at fault keeps, by the alias's address
    for (s64 i = 0; i < notes->count; i++) {
        s64 message = (*notes)[i].message;
        String instance = d->messages[message].context;
        // The mistake may be the constant's own or, an alias's, that of the
        // constant it ends at. An alias has one of its own in a circle,
        // `T :: NT;` with `NT :: T == 5;`, said at T.
        Ast_Const *alias;
        Ast_Const *repeated[] = {(*notes)[i].constant, follow_alias(c, (*notes)[i].constant, &alias)};
        for (Ast_Const *constant : repeated) {
            // A value, whatever its mistakes, has none its notes repeat, and
            // nor has a constant still under way, which only a #run's exit()
            // leaves so (withdraw_at_exit): its type isn't known yet.
            if (constant->type || constant->resolve == RESOLVE_UNDER_WAY) continue;
            key.count = 0;
            String address = pointer_key((const void *const *)&constant);
            for (s64 b = 0; b < address.count; b++) array_add(&key, address.data[b]);
            for (s64 b = 0; b < instance.count; b++) array_add(&key, instance.data[b]);
            bool *known = table_get(&own_mistake, {key.data, key.count});
            bool own = known ? *known : holds_own_mistake(d, note_of, constant, instance);
            if (!known) table_put(&own_mistake, string_copy(&keys, {key.data, key.count}), own);
            if (own) withdraw[message] = true;
        }
        if (!alias || withdraw[message]) continue;
        String address = pointer_key((const void *const *)&alias);
        s64 *kept = table_get(&first, address);
        if (!kept) {
            table_put(&first, string_copy(&keys, address), message);
            continue;
        }
        bool sooner = diag_comes_before(d, d->messages[message].pos, d->messages[*kept].pos);
        withdraw[sooner ? *kept : message] = true;
        if (sooner) *kept = message;
    }
    s64 withdrawn_before = 0;
    for (s64 m = 0; m < said_before; m++) {
        if (withdraw[m]) withdrawn_before++;
    }
    diag_withdraw(d, withdraw.data);
    array_free(&key);
    arena_free(&keys);
    table_free(&own_mistake);
    table_free(&first);
    array_free(&withdraw);
    array_free(&note_of);
    array_free(notes);
    return withdrawn_before;
}

// Diagnostics.at_exit while check() runs. A #run's code that calls C's
// exit() ends the process inside check(), and the messages found by then
// are printed as it ends (diag_print_at_exit): the notes that repeat
// another message are withdrawn first, as check()'s end would, but the
// answer comes from the state reached by then, not a finished check's.
// A constant not worked out yet has said no mistake of its own, and one
// still under way, the #run perhaps in its value, may yet get a type, as
// `X :: (300 + cast(u8) 0) + #run stop();` would: the notes of both stay
// (of an alias's, only the first, as at check()'s end, but an alias not
// worked out yet isn't followed to the one it names). So may a note of a
// constant worked out whose only mistake is a note of one not worked out
// yet, `X :: cast(Y) 1;` with `Y :: 5;` after the #run: Y has no type yet,
// so that note isn't X's own mistake, though a finished check, Y typed,
// would take it as one and withdraw X's notes.
// A note may stay here that a finished check would withdraw, then, but
// keeping an under-way constant's notes lets none go that it would keep.
static void withdraw_at_exit(void *checker) {
    withdraw_repeated_not_a_type((Checker *)checker, 0);
}

// Which instances only tests reach (Ast_Instance.test_only, spec 7.14): those
// with users, all of them #tests or procedures of instances found so, a
// fixpoint, since an instance a test_only one calls is only reached by tests
// too, but one `main` also calls, or a global's value, or no call at all
// (no users), is kept. Starts from every instance with users and drops the
// ones with another kind of user until none is dropped.
static void mark_test_only(Ast_File *file) {
    Array<Ast_Instance *> &instances = file->instances;
    for (s64 i = 0; i < instances.count; i++) instances[i]->test_only = instances[i]->users.count > 0;
    bool changed = true;
    while (changed) {
        changed = false;
        for (s64 i = 0; i < instances.count; i++) {
            Ast_Instance *inst = instances[i];
            if (!inst->test_only) continue;
            for (s64 u = 0; u < inst->users.count && inst->test_only; u++) {
                Ast_Proc *user = inst->users[u];
                bool from_tests = user && (user->is_test || (user->instance && user->instance->test_only));
                if (!from_tests) {
                    inst->test_only = false;
                    changed = true;
                }
            }
        }
    }
}

bool check(Ast_File *file, Arena *a, Diagnostics *d, Compile_Time *world) {
    s64 errors_before = d->error_count;
    s64 said_before = d->messages.count;  // the messages said before, a decider's among them
    Checker c = {};
    c.arena = a;
    c.diag = d;
    c.world = world ? world : compile_time_new(d);
    c.file = file;
    c.lost_a_file = file->lost_a_file;
    d->at_exit = withdraw_at_exit;
    d->at_exit_data = &c;

    // First every name (declare_top_level), saying what's wrong with them.
    Array<Ast *> declarations = ast_declarations(file);
    bool lost_a_name = declare_top_level(&c, declarations, true);
    // Then whether the names that decided the top-level #ifs still mean what
    // they did, before anything is worked out with them.
    check_decided_names(&c);
    // Then the libraries (check_library), before anything can run: a #run
    // the pass below reaches may call a foreign procedure of one declared
    // after it, and needs its string checked and its written_base made.
    for (s64 i = 0; i < declarations.count; i++) {
        if (declarations[i]->kind == AST_LIBRARY) check_library(&c, (Ast_Library *)declarations[i]);
    }
    // Then every declaration in its turn, in source order: the structs'
    // layouts, the enums' values, the signatures, the globals and the
    // constants, each one that isn't done yet (one needed earlier was worked
    // out there: resolve_struct, resolve_enum, resolve_signature,
    // resolve_global), a generic struct its own check (spec 3.23,
    // check_generic_struct) and then the names in its fields that waited
    // for an alias (finish_generic_fields). One pass, so a chain of
    // declarations each needing the one before it never nests
    // (open_declaration), whatever kind each is. Then the types of the
    // structs' fields that wait for every layout (resolve_late_fields), the
    // generic structs' instances made so far laid out first, and those
    // their late fields make in turn; and the types made before every
    // layout was done, made again (made_again). All are done before the
    // bodies, which only find them finished: a body may need a struct's
    // size and fields, a call its procedure's parameters and results. All
    // but the bodies a #run in the pass reaches, which are checked there
    // (check_reached_body), and work out what they need there too.
    for (s64 i = 0; i < declarations.count; i++) {
        Ast *decl = declarations[i];
        if (decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_generic) {
            check_generic_struct(&c, (Ast_Struct *)decl);
            finish_generic_fields(&c, (Ast_Struct *)decl);
        } else if (decl->kind == AST_STRUCT) {
            resolve_struct(&c, (Ast_Struct *)decl);
        } else if (decl->kind == AST_ENUM) {
            resolve_enum(&c, (Ast_Enum *)decl);
        } else if (decl->kind == AST_PROC) {
            resolve_signature(&c, (Ast_Proc *)decl);
        } else if (decl->kind != AST_LIBRARY) {  // a library is checked already, above
            resolve_global(&c, decl);
        }
    }
    // Every operator's signature is checked by here, so the operators
    // declared twice are found (spec 7.13), each said at the later, which
    // no use then chooses. A token a use in this pass compared already
    // (use_operator) is passed over (Checker.operators_compared); this
    // compares every other token's.
    for (s32 op = 0; op < TOKEN_KIND_COUNT; op++) check_operator_duplicates(&c, (Token_Kind)op);
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *decl = file->globals[i];
        if (decl->kind == AST_STRUCT && !((Ast_Struct *)decl)->is_generic) resolve_late_fields(&c, (Ast_Struct *)decl);
    }
    // A struct instance's late fields may make more instances, behind a
    // pointer, which join the end of the list, and are laid out in turn.
    for (s64 i = 0; i < file->struct_instances.count; i++) lay_out_instance(&c, file->struct_instances[i]);
    for (s64 i = 0; i < declarations.count; i++) {
        Ast *decl = declarations[i];
        Ast_Alias *alias = decl->kind == AST_CONST ? ((Ast_Const *)decl)->alias : nullptr;
        if (alias) {
            // An alias's type is Type, but the type it names is made again:
            // null when a struct in it has no type now, its uses then
            // saying nothing more (resolve_written), and the constant of no
            // type, as one whose check failed (check_const_value).
            alias->aliased = made_again(alias->aliased);
            if (!alias->aliased) decl->type = nullptr;
        } else if (decl->kind == AST_VAR || decl->kind == AST_CONST) {
            decl->type = made_again(decl->type);
        }
        if (decl->kind != AST_PROC) continue;
        Ast_Proc *proc = (Ast_Proc *)decl;
        if (proc->is_broken || proc->is_generic) continue;
        made_again_signature(proc);
    }
    array_free(&declarations);
    // And so are the instances of generic procedures made so far (spec
    // 7.11), their type bindings with their signatures (made_again_bindings):
    // a global's value or a type's count may have called one.
    for (s64 i = 0; i < file->instances.count; i++) {
        Ast_Instance *inst = file->instances[i];
        made_again_bindings(inst);
        made_again_signature(inst->proc);
    }
    // So are the struct instances' bindings (spec 3.23), and the late
    // fields of every struct: an instance laid out after a late field took
    // it behind a pointer may have been found in a circle since.
    for (s64 i = 0; i < file->struct_instances.count; i++) made_again_bindings(file->struct_instances[i]);
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *decl = file->globals[i];
        if (decl->kind == AST_STRUCT && !((Ast_Struct *)decl)->is_generic) resolve_late_fields(&c, (Ast_Struct *)decl);
    }
    for (s64 i = 0; i < file->struct_instances.count; i++) {
        resolve_late_fields(&c, file->struct_instances[i]->structure);
    }
    s64 laid_out = file->struct_instances.count;  // the struct instances laid out, all of them so far

    // Then the bodies, each that isn't done yet: a #run that reached one
    // checked it there (check_reached_body), so it isn't checked twice. A
    // broken entry has none: the parser gave up on it. A generic procedure's
    // body is checked only as its instances' (spec 7.11): in its turn its
    // names are walked (check_generic_names), unless an instance's body
    // checked earlier had them walked first. A generic procedure's #modify
    // block (spec 7.12) is checked in its turn here, and then a generic
    // struct's, in a loop of their own over the top level after every
    // procedure, each unless a use checked it first (check_generic_modify).
    for (s64 i = 0; i < file->procs.count; i++) {
        Ast_Proc *proc = file->procs[i];
        if (proc->is_broken) continue;
        if (proc->is_generic) {
            check_generic_modify(&c, proc);
            if (proc->body_resolve == RESOLVE_NOT_YET) check_generic_names(&c, proc);
        } else if (proc->body && proc->body_resolve == RESOLVE_NOT_YET) {
            check_body(&c, proc);
        }
    }
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *decl = file->globals[i];
        if (decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->is_generic) check_generic_modify(&c, decl);
    }
    // Then the top-level #runs, in source order: checked, and what each
    // reaches walked, but never run here (check_top_level_run): they run
    // for their effect once the whole program checks (spec 7.8).
    for (s64 i = 0; i < file->runs.count; i++) check_top_level_run(&c, file->runs[i]);
    // Then the struct instances the bodies and the #runs made, laid out
    // (spec 3.23), and the procedure instances' bodies, each in the order
    // the instances were made, each that isn't done yet, until neither list
    // grows: a body checked here may make more instances of either, which
    // join the end of its list, and are done in their turn. One whose
    // signature its call found nested too deeply (said there) never had
    // it checked, and has errors (resolve_signature): its body isn't
    // checked either.
    s64 bodies = 0;
    while (laid_out < file->struct_instances.count || bodies < file->instances.count) {
        for (; laid_out < file->struct_instances.count; laid_out++) {
            lay_out_instance(&c, file->struct_instances[laid_out]);
        }
        for (; bodies < file->instances.count; bodies++) {
            Ast_Proc *proc = file->instances[bodies]->proc;
            if (proc->resolve != RESOLVE_DONE) continue;
            if (proc->body && proc->body_resolve == RESOLVE_NOT_YET) check_body(&c, proc);
        }
    }
    // In editor mode, after every instance's body, each generic's own code,
    // resolved as far as it can be without its parameters, for an editor's
    // links: it makes nothing, runs nothing, and what it says is withdrawn,
    // the C parts it named too, before they're sized below.
    if (file->editor) check_generic_shadows(&c);
    mark_test_only(file);
    // The C parts named before their layouts were known, every struct now
    // laid out: one of size 0, or holding one, is refused, as it would have
    // been then.
    check_c_sizes(&c, true);

    // A broken main, a broken declaration whose name was lost or that may
    // hold others (Ast_Proc.might_declare), a file a #load failed to load, a
    // top-level #if whose condition failed, or a block comment never closed
    // (Ast_File.lost_a_file) has nothing to say about main: what it declares
    // is unknown. A global called main is no procedure, so it's as if there
    // were none. A build program (spec 7.9) needs none: it builds others,
    // and is never an executable itself. main is the program scope's,
    // whatever its visibility (spec 7.4): a module's main is an ordinary
    // procedure.
    // A program that imports a module named Compiler that isn't rig's, one
    // of its project's, whose own #compiler procedures were refused
    // (Checker.refused_compiler), meant to be a build program, and is told
    // that alone: it isn't one, since only rig's Compiler makes one
    // (ast_is_build_program), but saying main is missing would only repeat
    // that. A #compiler refused in another module, or in the program, says
    // nothing of what the program meant, so main is still needed there.
    // rig test's program starts at the main it made (Ast_File.made_main),
    // right by construction, so none is needed: the program's own main, if
    // any, is no longer where the program starts there, though it keeps
    // main's rules on context (Ast_Proc.is_displaced_main) and is told what
    // rig build would tell it, so rig test accepts what rig build does. So
    // too when rig test couldn't make it, or made none, the program having
    // no tests (Ast_File.test_program): what's wrong is said otherwise,
    // never that main is needed.
    bool meant_to_build = c.refused_compiler;
    Ast *main_decl = declared_in_scope(&c, 0, 0, str("main"), VISIBILITY_EXPORT);
    if (!main_decl || main_decl->kind != AST_PROC) {
        if (!file->made_main && !file->test_program && !lost_a_name && !c.lost_a_file &&
            !ast_is_build_program(file) && !meant_to_build) {
            diag_error(d, {0, 1, 1}, "a procedure called 'main' is needed");
        }
    } else if (!((Ast_Proc *)main_decl)->is_broken) {
        Ast_Proc *m = (Ast_Proc *)main_decl;
        if (m->params.count > 0 || m->results.count) {
            diag_error(d, m->pos, "'main' must take no arguments and return nothing");
        }
        if (!m->body) diag_error(d, m->pos, "'main' must have a body: it's where the program starts");
    }

    // Last, the notes that repeat a constant's own mistake, or an alias's
    // first note, are withdrawn, the ones a decider said too: its notes
    // wait for this. So is all that was said after a name that decided a
    // top-level #if was found to mean something else (check_decided_names),
    // and what the conditions said of such a name. A message the decider
    // said was counted in errors_before, so it's added back: check() says
    // whether it said an error of its own.
    s64 withdrawn_before = withdraw_repeated_not_a_type(&c, said_before);
    d->at_exit = nullptr;
    d->at_exit_data = nullptr;
    if (file->editor) keep_top_level(&c);
    free_checker_fields(&c);
    if (!world) compile_time_free(c.world);
    return d->error_count + withdrawn_before == errors_before;
}
