// types.h: Rig's types, as the checker sees them.
//
// The integer types, the float types, bool, pointers, structs, enums,
// arrays, views, resizable arrays, procedure types, string and void, and
// the types of untyped integer and float constants, of null, of a literal
// without its type written (.{1, 2}, .[1, 2]) and of a member without its
// enum (.FREE). Each type exists once, so two types are the same exactly
// when their pointers are equal (type_pointer_to keeps one *T per T,
// type_array_of, type_view_of and type_resizable_of one [N]T, one []T and
// one [..]T, and type_proc_of one procedure type per signature; a struct's
// type is its declaration's, Ast_Struct.declared, and an enum's its
// declaration's, Ast_Enum.declared).
//
// Every type has a size and an alignment, C's (spec 5): s8 u8 bool 1, s16
// u16 2, s32 u32 float32 4, s64 u64 int float64, pointers and procedure
// types 8 (a procedure value is the address of its code), and an enum its
// integer type's. A value of the type sits in memory at an address that is
// a multiple of its alignment, and takes its size in bytes. A struct's are
// worked out from its fields as C does (checker.cpp's lay_out): each field
// at the next offset that is a multiple of its alignment, the struct's
// alignment its largest field's (1 when it has none), its size rounded up
// to a multiple of that, so an array of them keeps every one aligned. An
// array, [N]T, is N T's one after another: N times T's size, aligned as a
// T. A view, []T, is a struct of its own, { count: int; data: *T; } (spec
// 6.5: Jai's order, count first): 16 bytes, aligned to 8. A string is a
// view of bytes, laid out as []u8. A resizable array, [..]T, starts as a
// view, then has allocated, an int, and its allocator, Preload's Allocator
// (spec 3.17): 40 bytes, aligned to 8.

#pragma once

#include "base.h"

enum Type_Kind : u8 {
    TYPE_VOID,     // what a procedure without -> returns, and what a *void points at
    TYPE_INTEGER,  // s8 ... u64, int
    TYPE_BOOL,     // bool: true or false
    TYPE_POINTER,  // *T
    TYPE_STRING,   // string: a view of bytes, { count: int; data: *u8; } (spec 6.5)
    TYPE_FLOAT,    // float32, float64: IEEE 754's single and double precision
    TYPE_NULL,     // the type of null, and of nothing else (type_null)
    TYPE_STRUCT,   // a struct a program declares: its fields, in order
    TYPE_UNTYPED_LITERAL,  // a literal with no type written, .{...} or .[...], until it meets one
                           // (type_untyped_literal)
    TYPE_ARRAY,    // [N]T: N T's one after another, N known while compiling
    TYPE_VIEW,     // []T: a count and a pointer to that many T's that lie somewhere else
    TYPE_RESIZABLE,  // [..]T: a view's count and data, then allocated and allocator (spec 3.17)
    TYPE_PROC,     // (params) -> results: a procedure's type; a value of it is the address of a
                   // procedure's code, or null (spec 3's "Procedure types")
    TYPE_ENUM,     // an enum or enum_flags a program declares: its integer type and members
                   // (spec 3.18)
    TYPE_UNTYPED_MEMBER,  // a member without its enum, .FREE, until it meets one
                          // (type_untyped_member)
    TYPE_TYPE,     // Type: a type as a value, only while compiling (spec 5.20; type_type)
};

struct Ast_Struct;  // ast.h: a struct's declaration
struct Ast_Enum;    // ast.h: an enum's declaration

// A field of a struct type: its name, its type and where it is.
struct Type_Field {
    String name;
    Type *type;     // null when the field's type was an error (reported)
    s64 offset;     // in bytes, from the start of the struct
    bool is_using;  // a using field (spec 3.21) whose type is a struct or a pointer to one, or is
                    // unknown (type null), so it may be; false once refused. A late field's is true
                    // until its type is made (type null too), then checked (checker.cpp's
                    // make_late_field)
};

struct Type {
    Type_Kind kind;
    s64 size;        // in bytes
    s32 align;       // in bytes, a power of 2: where in memory a value of the type may start
    bool is_signed;  // TYPE_INTEGER, and TYPE_ENUM (its integer type's)
    Type *pointee;   // TYPE_POINTER
    String name;     // a built-in type's name, or a struct's or an enum's (its declaration's);
                     // empty for an anonymous member's struct (spec 3.19)
    Type *pointer;   // the type *this, once asked for
    Type *alias_of;  // a second name for another type (float for float32): the type it names
    Array<Type_Field> fields;  // TYPE_STRUCT: in order, which is their order in memory (a
                               // union's all at 0); an anonymous member is a field with no name,
                               // of its anonymous struct's type
    Ast_Struct *decl;          // TYPE_STRUCT: its declaration (an anonymous member's struct)
    Arena *arena;    // where this type lives, and the types made from it (pointers, arrays,
                     // ...): a struct's or an enum's is the compilation's arena (and so
                     // theirs), freed with it; a built-in type's, null: it and the types made
                     // from it last the whole run
    Type *element;   // TYPE_ARRAY, TYPE_VIEW, TYPE_RESIZABLE: T in [N]T, []T and [..]T; TYPE_STRING: u8
    s64 count;       // TYPE_ARRAY: N
    Type *view;      // the type []this, once asked for
    Type *resizable;  // the type [..]this, once asked for
    Type *arrays;    // the array types of this element asked for so far ([N]this), each N made
                     // once: a hash tree (base.h) by N, linked through next_array
    Type *next_array[2];
    Type **params;       // TYPE_PROC: the parameters' types, param_count of them, in order
    s64 param_count;
    Type **results;      // TYPE_PROC: the results' types, result_count of them, in order
    s64 result_count;
    bool is_c_call;      // TYPE_PROC: #c_call, called as C calls (spec 7.6): a type of its own
    bool is_variadic;    // TYPE_PROC: its last parameter is a ..T, params[param_count - 1] its []T
                         // (spec 3.15): a type of its own, written "(int, ..int) -> int"
    Type *procs;         // the procedure types this type anchors (type_proc_of), each signature made
                         // once: a hash tree (base.h) by signature, linked through next_proc
    Type *next_proc[2];
    Type *underlying;     // TYPE_ENUM: its integer type, whose size, alignment and sign it has; written
                          // as an alias, int until the checker looks it up (check.h's
                          // check_size_known)
    bool is_flags;        // TYPE_ENUM: enum_flags
    Ast_Enum *enum_decl;  // TYPE_ENUM: its declaration, its members' names and values
    bool is_union;        // TYPE_STRUCT: a union, every field at offset 0 (spec 3.19)
    bool is_tagged;       // TYPE_STRUCT: a tagged union (spec 3.20); fields are its members, all at
                          // fields[0].offset, a void member's of type void
    Type *tag_type;       // is_tagged: the tag's integer type, at offset 0
    String scope_name;      // TYPE_STRUCT, TYPE_ENUM: the scope that declares it (spec 2.14, Ast_Scope.name:
                            // "program" or the module's), an instance's its generic's; empty for the
                            // language's own types (Operating_System's too) and an anonymous member's struct
    String qualified_name;  // ... and its name with its scope's before it, written as type_name_qualified
                            // writes it: paint.Color, Basic.Table(string, program.Item), an instance's
                            // arguments so too; empty when scope_name is
    // How a debugger names it (spec 10.7): a declared struct's, union's or
    // enum's debug_name is its name, with the $2, $3, ... that tells a
    // #scope_file one from another file's of its scope (Node$2); an
    // instance's, its generic's so, then its arguments as type_name_debug
    // writes them, Box(json::Color). debug_scope is the namespace it is in,
    // its module's name (an instance's, its generic's), empty for the
    // program's and Preload's, which are in none. Both are empty for the
    // language's own types and an anonymous member's struct.
    String debug_name;
    String debug_scope;
    Type *empty_inside;   // TYPE_STRUCT: the first struct or union of size 0 it holds by value, at
                          // any depth (a field, a member, an array's elements, whatever their
                          // count), which C has no struct like (spec 7.6); null when none. Set by
                          // its layout (checker.cpp's lay_out)
    bool size_unknown;    // TYPE_STRUCT, TYPE_ENUM: a mistake hides part of what decides its size,
                          // as a field with no type does (spec 9.2), so size, align and the
                          // fields' offsets are a guess, and an array's of it too. Set only where
                          // the mistake is said, or where compile-time code a field's type needs
                          // never ran (a #run in a count or in an instance's argument, a generic
                          // struct's #modify block), which says nothing of a valid program. What
                          // needs a size for a message or a constant asks first (check.h's
                          // check_size_known), but for "is too big" (check_array_type,
                          // resolve_struct)
};

// The largest size a type may have, 2^40 bytes (a terabyte): an array over
// it is "'[N]T' is too big", a struct "'S' is too big". Far beyond any
// memory a program gets, it keeps sizes, and an index within bounds times
// an element's size, well inside 64 bits, so no size ever wraps
// (checker.cpp's check_array_type and resolve_struct).
const s64 TYPE_MAX_SIZE = (s64)1 << 40;

// Where a view's fields are, as its struct would have them: the count, an
// int, then the pointer to the elements. A string's too.
const s64 VIEW_COUNT_OFFSET = 0;
const s64 VIEW_DATA_OFFSET = 8;

// A resizable array's layout (spec 3.17, Jai's Resizable_Array): a view's
// count and data where a view has them, then allocated, an int, how many
// elements data's memory holds (the array owns that memory when it's above
// 0), then the allocator it came from, Preload's Allocator: 40 bytes,
// aligned to 8. Preload declares it, untyped, as Resizable_Array
// (modules/Preload/module.rig), and the checker needs that struct for the
// type; tests/unit/test_checker.cpp's
// preloads_type_info_is_laid_out_as_rig_writes_it holds the two together.
const s64 RESIZABLE_ALLOCATED_OFFSET = 16, RESIZABLE_ALLOCATOR_OFFSET = 24, RESIZABLE_SIZE = 40;

// Preload's type information (spec 3.16), mirrored here as a view's layout
// is: the structs a description is made of, where their fields are, and the
// tags. Preload declares them in Rig (modules/Preload/module.rig) and the
// compiler lays them out as it lays out any struct; lowering writes each
// description from these. tests/unit/test_checker.cpp's
// preloads_type_info_is_laid_out_as_rig_writes_it holds the two together:
// a change to one is a change to the other.
//
// Every description starts with a Type_Info (its tag, size and alignment),
// which each kind's struct holds as its first field, `using info:
// Type_Info;` (spec 3.21), so a *Type_Info is cast to the struct its tag
// names, and a kind's struct reads t.size as t.info.size. Floats, bool,
// string and void have the plain Type_Info.
//
// The tags are the members of Preload's enum Type_Info_Tag, numbered as
// Jai's tags are: ENUM is Jai's 11, the numbers between being kinds of
// Jai's that Rig doesn't have. TAGGED_UNION (spec 3.20) is a kind Jai
// doesn't have: 32, past every number Jai uses.
enum Type_Info_Tag : s64 {
    TYPE_INFO_INTEGER = 0, TYPE_INFO_FLOAT = 1, TYPE_INFO_BOOL = 2, TYPE_INFO_STRING = 3,
    TYPE_INFO_POINTER = 4, TYPE_INFO_PROCEDURE = 5, TYPE_INFO_VOID = 6, TYPE_INFO_STRUCT = 7,
    TYPE_INFO_ARRAY = 8, TYPE_INFO_ENUM = 11, TYPE_INFO_TAGGED_UNION = 32,
};
// Type_Info_Array's array_kind, the members of Preload's enum Array_Kind:
// an array, [N]T, a view, []T, or a resizable array, [..]T (spec 3.17), in
// Jai's order.
const s64 ARRAY_FIXED = 0, ARRAY_VIEW = 1, ARRAY_RESIZABLE = 2;
// Type_Info: tag, a Type_Info_Tag (an enum over int), then size and
// alignment, ints.
const s64 TYPE_INFO_TAG_OFFSET = 0, TYPE_INFO_SIZE_OFFSET = 8, TYPE_INFO_ALIGNMENT_OFFSET = 16;
const s64 TYPE_INFO_SIZE = 24;            // a plain Type_Info: a float, bool, string, void
// Type_Info_Integer: info, then signed, a bool.
const s64 TYPE_INFO_SIGNED_OFFSET = 24, TYPE_INFO_INTEGER_SIZE = 32;
// Type_Info_Pointer: info, then pointer_to, a *Type_Info.
const s64 TYPE_INFO_POINTER_TO_OFFSET = 24, TYPE_INFO_POINTER_SIZE = 32;
// Type_Info_Procedure: info, the views parameter_types and result_types (of
// *Type_Info), then the bools is_c_call and is_variadic.
const s64 TYPE_INFO_PARAMETERS_OFFSET = 24, TYPE_INFO_RESULTS_OFFSET = 40, TYPE_INFO_IS_C_CALL_OFFSET = 56,
          TYPE_INFO_IS_VARIADIC_OFFSET = 57, TYPE_INFO_PROCEDURE_SIZE = 64;
// Type_Info_Struct: info, name, a string, members, a view of
// Type_Info_Struct_Member, is_union, a bool (spec 3.19), padded to 8, then
// parameters, a view of Any: a struct instance's arguments (spec 3.23),
// empty for any other struct.
const s64 TYPE_INFO_NAME_OFFSET = 24, TYPE_INFO_MEMBERS_OFFSET = 40, TYPE_INFO_STRUCT_IS_UNION_OFFSET = 56,
          TYPE_INFO_STRUCT_PARAMETERS_OFFSET = 64, TYPE_INFO_STRUCT_SIZE = 80;
// Type_Info_Struct_Member: name, a string; type, a *Type_Info; offset, an int.
const s64 TYPE_INFO_MEMBER_NAME_OFFSET = 0, TYPE_INFO_MEMBER_TYPE_OFFSET = 16, TYPE_INFO_MEMBER_OFFSET_OFFSET = 24,
          TYPE_INFO_MEMBER_SIZE = 32;
// Type_Info_Array: info, element_type, a *Type_Info, then array_kind, an
// Array_Kind (an enum over int), and count, an int (N, or -1 for a view or
// a resizable array).
const s64 TYPE_INFO_ELEMENT_OFFSET = 24, TYPE_INFO_ARRAY_KIND_OFFSET = 32, TYPE_INFO_COUNT_OFFSET = 40,
          TYPE_INFO_ARRAY_SIZE = 48;
// Type_Info_Enum (spec 3.16, 3.18): info, name, a string, underlying, the
// *Type_Info of its integer type, is_flags, a bool, then its members, the
// views names, of string, and values, of s64, each a member's value as 64
// bits (sign-extended from a signed integer type, zero-extended from an
// unsigned one, as Ast.constant holds it).
const s64 TYPE_INFO_ENUM_NAME_OFFSET = 24, TYPE_INFO_ENUM_UNDERLYING_OFFSET = 40,
          TYPE_INFO_ENUM_IS_FLAGS_OFFSET = 48, TYPE_INFO_ENUM_NAMES_OFFSET = 56,
          TYPE_INFO_ENUM_VALUES_OFFSET = 72, TYPE_INFO_ENUM_SIZE = 88;
// Type_Info_Tagged_Union (spec 3.16, 3.20): info, name, a string,
// tag_type, the *Type_Info of its tag's integer type, tag_offset, an int
// (the tag's offset, 0 in every Rig tagged union), then members, a view of
// Type_Info_Struct_Member, each a member's name, type (void's for a void
// member) and offset, the members' one offset after the tag.
const s64 TYPE_INFO_TAGGED_NAME_OFFSET = 24, TYPE_INFO_TAGGED_TAG_TYPE_OFFSET = 40,
          TYPE_INFO_TAGGED_TAG_OFFSET_OFFSET = 48, TYPE_INFO_TAGGED_MEMBERS_OFFSET = 56,
          TYPE_INFO_TAGGED_UNION_SIZE = 72;
// Any: type, the value's *Type_Info, then value_pointer, its address.
const s64 ANY_TYPE_OFFSET = 0, ANY_VALUE_OFFSET = 8, ANY_SIZE = 16;
// Every description, member and Any is aligned to 8.
const s32 TYPE_INFO_ALIGN = 8;

// The type a built-in name means (s8 s16 s32 s64 u8 u16 u32 u64 int bool
// float32 float64 float void string), or null. int is s64's size and sign, but its
// own type, so messages say int where the program did (spec 6.4: int is
// s64). float is float32 itself, the same type under a second name, so
// messages call it float32. void is a type only behind a pointer (*void):
// the checker sees to that.
Type *type_from_name(String name);

// *t, the same Type every time: made the first time it's asked for, in t's
// arena (Type.arena), so it lasts as long as t does.
Type *type_pointer_to(Type *t);

// [count]element, the same Type every time, made as type_pointer_to makes
// *T. Its size is count times element's, which the caller has made sure is
// at most TYPE_MAX_SIZE.
Type *type_array_of(Type *element, s64 count);

// []element, the same Type every time, made as type_pointer_to makes *T.
Type *type_view_of(Type *element);

// [..]element, the same Type every time, made as type_view_of makes []T:
// RESIZABLE_SIZE bytes, aligned to 8. It holds no pointer but to its
// element, which may outlive a compilation (a built-in type's [..]T lasts
// the whole run), so the allocator field's type, Preload's, is the
// checker's to find (Ast_File.resizable_array_type), not the Type's.
Type *type_resizable_of(Type *element);

// The type of a [..]T's allocator member, Preload's Allocator: that of the
// last field of `layout`, Preload's Resizable_Array once laid out (spec
// 3.17), or null when it has no fields.
Type *type_resizable_allocator(Type *layout);

// The procedure type of these parameters and results, #c_call or not, its
// last parameter a ..T or not (then param_count >= 1 and that parameter a
// view, the []T): the same Type every time for the same ones (each array's
// types are copied, so the caller keeps its own). Its size and alignment are
// a pointer's: a value of it is the address of a procedure's code. Its name
// is its signature as a program writes it (type_name).
Type *type_proc_of(Type **params, s64 param_count, Type **results, s64 result_count, bool is_c_call,
                   bool is_variadic);

// Whether procedure types a and b have the same parameters and results, and
// both or neither a ..T: whether they differ in #c_call alone, if at all.
bool type_proc_same_but_c_call(Type *a, Type *b);

// How a message names t: "s32", "*u8", "string", "[3]int", "[]*u8",
// "[..]int", and a procedure type as its signature is written:
// "(int, int) -> int", "(int) -> (int, int)",
// "(*void, *void) -> s32 #c_call", "(int, ..int)", "()"; an anonymous
// member's struct, which has no name, "union" or "struct" (spec 3.19).
String type_name(Arena *a, Type *t);

// type_name with every declared type in it written SCOPE.Name, its scope's
// name before its own (Type.qualified_name: "paint.Color",
// "program.Color"), at every depth: "*paint.Color", "[]program.Item",
// "(paint.Color) -> int", "Basic.Table(string, program.Item)". A built-in
// type, or any type with no scope, as type_name writes it. For a message
// that names two different types that read alike (spec 9.1, check_expr.cpp's
// check_type_names).
String type_name_qualified(Arena *a, Type *t);

// type_name as a debugger names t (spec 10.7), for an instance's debug name
// and a view's, a string's or a resizable array's (llvm_backend.cpp's
// composite_name):
// every declared type in it by its debug_name, a module's after its
// namespace and "::", as cdb writes it, at every depth: "json::Color",
// "*json::Color", "Node$2", "Basic::Table(string, json::Value)". The
// program's and Preload's types, in no namespace, have their debug_name
// alone; a built-in type, or any type with no scope, as type_name writes
// it.
String type_name_debug(Arena *a, Type *t);

// t's alignment, in bytes: where in memory a value of type t may start.
s32 type_align(Type *t);

// Whether t is of size 0 (an empty struct, or an array of none or of empty
// elements) and is known to be: false when its size, or its elements',
// isn't known (Type.size_unknown). A struct must be laid out by then.
bool type_is_empty(Type *t);

// Whether t is a pointer type, *T (null's type isn't one: it converts to
// every pointer type, but has no type to point at).
bool type_is_pointer(Type *t);

// Whether a value of type t is an aggregate: bytes in memory, copied whole,
// never a value in a register (spec 6.5's "How it's compiled"). Structs,
// arrays, views, resizable arrays and strings are.
bool type_is_aggregate(Type *t);

// Whether t is laid out as a view, { count: int; data: *T; }, its elements
// lying elsewhere: a view, []T, or a string, a view of bytes (its element
// type u8). What reads a view's count and data, indexes it or goes over it
// with for does the same with a string.
bool type_is_view_or_string(Type *t);

// Whether t starts as a view does, its count and data at VIEW_COUNT_OFFSET
// and VIEW_DATA_OFFSET, its elements elsewhere: a view, a string or a
// resizable array (spec 3.17), whose allocated and allocator come after
// them. What reads a view's count and data reads a resizable array's.
bool type_has_view_fields(Type *t);

// The type a value of type t is passed as through a variadic C function's
// '...', after C's default argument promotions (C17 6.5.2.2): C gives such
// an argument no parameter type, so the caller widens what's narrower than
// C's int and float. s8, s16, u8, u16 and bool become an s32, C's int, every
// value kept (a signed one sign-extended, the others zero-extended), and a
// float32 a float64, C's double. s32, u32, s64, u64, int, float64 and
// pointers stay as they are. An enum is promoted as its integer type is
// (spec 7.6): an enum s8's value becomes an s32, one over s32 or wider
// stays as it is. For the numbers, enums, bools and pointers the checker
// lets a variadic call pass (checker.h).
Type *type_c_promoted(Type *t);

// A walk through a struct's fields to the structs they hold, breadth first,
// depth by depth: what type_find_member, type_find_base and the checker's
// walk through using fields (check_expr.cpp's find_through_using) keep
// while each searches a struct its own way. A step is a struct the walk
// searches, or will, and how it was reached, so each place found reads
// back as a path of field indices from the struct the walk started at.
struct Field_Step {
    Type *type;  // the struct; in find_through_using's walk, null for one reached through a
                 // using field until that walk takes it at its depth, and for one it doesn't
                 // search
    s64 outer;   // the step it was reached from (holding it or pointing at it), an index into
                 // list; -1 for a root
    s32 field;   // its field there
    s32 depth;   // the depth it's searched at; an anonymous member at its outer's
    s32 root;    // which root it was reached from
};

struct Field_Walk {
    Array<Field_Step> list;  // every step, searched or to search: each path's way back up
    Array<s64> level;        // the steps searched at this depth, indices into list
    Array<s64> next;         // those to search at the next
    s32 found;               // places found so far; the first two kept in found_in/found_field
    s64 found_in[2];         // the step each is in
    s32 found_field[2];      // and its field there
};

// Starts walk w at struct t, root number `root`: a step at depth 0, into
// its list and the depth searched first.
void field_walk_add_root(Field_Walk *w, Type *t, s32 root);

// Whether struct `type`, reached through a using field, is searched at
// `depth`: not when it was searched at an earlier depth, where it held
// nothing found and queued what it reaches, nor when two paths reach it at
// this one already, enough to say a thing is found two ways. That keeps
// the walk small: a struct holding two of another, each holding two of a
// third, would otherwise be searched twice as often at each depth. In
// find_through_using's walk through using fields, which follows pointer
// using fields too, it also ends cycles (a struct that points at itself,
// or at one that points back); a struct can't hold itself by value, so
// type_find_base meets none.
bool field_walk_needed(Field_Walk *w, Type *type, s32 depth);

// Counts a place found, field `field` of step `at`, keeping the first two
// in walk order: a message naming two places names those.
void field_walk_found(Field_Walk *w, s64 at, s32 field);

// Moves the walk to the next depth: the steps queued for it become the
// ones searched, and the queue is emptied (the two buffers swapped).
void field_walk_next_depth(Field_Walk *w);

// The path of the k-th place found: its field indices from its root down,
// into *path. Returns the root.
s32 field_walk_path(Field_Walk *w, s32 k, Array<s32> *path);

// How many places the walk found, 0, 1 or 2 (two or more), with the first's
// path and root in *path and *path_root when there's one, the second's in
// *other and *other_root when there are two; those not filled are left as
// they are.
s32 field_walk_paths(Field_Walk *w, Array<s32> *path, s32 *path_root, Array<s32> *other, s32 *other_root);

// Frees the walk's three lists.
void field_walk_free(Field_Walk *w);

// Where member `name` of struct or union t is (spec 3.19): t's own named
// fields first, then its anonymous members' fields, depth by depth. *path
// gets the field indices from t down; it's left empty when no field has the
// name. t is laid out (check_layout). It doesn't follow using fields (spec
// 3.21): the checker's check_find_member does, which may need to lay out
// the structs they reach, and to say a name is ambiguous; this finds the
// struct's own fields, as a literal names them and as a declaration's
// clash is checked.
void type_find_member(Type *t, String name, Array<s32> *path);

// The value using fields (spec 3.21) through which struct t holds a
// `base`, anonymous members on the way included, never a pointer field:
// depth by depth, t's own using fields first. Returns how many the
// shallowest depth with one has, 0, 1 or 2 (two or more: ambiguous); *path
// gets the first's field indices from t down (its last a using field of
// type base), *other the second's (both left empty when there's none). 0
// when t isn't a struct. t is laid out, or declares no using field (then
// 0, whatever state its layout is in). A *t converts implicitly to a
// *base when there's exactly one, moved to it (the checker's
// type_converts, lowering's convert_base_pointer).
s32 type_find_base(Type *t, Type *base, Array<s32> *path, Array<s32> *other);

// Where the field `path` ends at is, in bytes from the start of struct t:
// its fields' offsets summed, each a value field (type_find_base's path),
// so each holds the next.
s64 type_path_offset(Type *t, Array<s32> path);

// How far a pointer of type `from` moves converting to pointer type `to`
// (spec 3.21): the offset of the one using field type_find_base finds in
// from's struct, 0 for any other pair of types, either unknown (null)
// included.
s64 type_base_offset(Type *from, Type *to);

// void: what a procedure without -> returns (the type of a call of one,
// which has no value), and what a *void points at. A *void is a pointer to
// anything: it converts implicitly to and from every pointer type, as C's
// void * does, and can't be dereferenced or moved by arithmetic (there's no
// size to move by). Its size is 0, so nothing can be made of one.
extern Type type_void;
extern Type type_int;

// string: a view of bytes, not ended by a zero (spec 3.8), the type of a
// string literal. A literal's bytes do end with one, so a literal, or
// constant data holding one (a string constant, or a string field or
// element of one: check_expr.cpp's is_literal_string), also converts to
// *u8, which C reads up to the zero.
extern Type type_string;

// The type of null, the pointer to nothing: it converts to every pointer
// type and to nothing else, taking the type it meets as an untyped constant
// does (p : *int = null;). Alone (x := null;) it has no type to take, which
// the checker reports. Messages call it 'null'.
extern Type type_null;

// bool, one byte: a comparison's result, what && || ! take and give, and
// what if and while test. It isn't an integer: no arithmetic, no order, and
// no implicit conversion either way (spec 6.1: an integer isn't a
// condition). In memory and in C's calling convention it's C's _Bool, 0 or
// 1.
extern Type type_bool;

// The type of an untyped integer constant (spec 6.4): a literal, or
// arithmetic on literals and on constants that are themselves untyped. It
// looks like int (kind TYPE_INTEGER, 8 bytes, signed, and messages call it
// 'int'), since its values are int's, but it's a type of its own: the
// checker gives such a constant the type it meets (x : u8 = 200;), and int
// only when it meets none (x := 5;).
extern Type type_untyped_int;

// float32 and float64: C's float and double. A float32 widens to a float64
// implicitly (every float32 is a float64 too); nothing else converts
// between them, or between them and integers, without a cast (spec 6.4).
extern Type type_float32;
extern Type type_float64;

// The type of an untyped float constant: a float literal, or arithmetic on
// untyped constants with a float among them. Its value is a double, and
// folding is in double precision; it takes the float type it meets
// (x : float64 = 0.1;), and float32 when it meets none (x := 0.1;, Jai's
// default), so messages call it 'float32'.
extern Type type_untyped_float;

// The type of a literal written without its type, `.{1, 2}` or `.[1, 2]`,
// until it meets one: as an untyped constant takes the type it meets, the
// literal takes the struct type of what it's given to (a declaration's
// type, an assignment's target, an argument, a return, a field or element
// of an outer literal), or for .[...] an array type, or a view's elements
// (it's then a [N]T of its N values, which converts to the view), and its
// values are checked only then (check_convert). Meeting none, it's an error
// (check_default_type).
extern Type type_untyped_literal;

// The type of a member written without its enum, `.FREE`, until it meets
// one (spec 3.18): as a literal without its type takes the struct it meets,
// the member takes the enum of what it's given to, or of the other side of
// == or != from an enum value, or of the other operand of | & ^ from a
// flags value, and is that enum's member then (check_convert). `.A | .B`,
// `.A | 0` (or any untyped constant, `.A | 1.5` too, which the flags type
// then refuses) and `~.A` have this type too, waiting for one together.
// Meeting none, it's an error (check_default_type), so messages never name
// it.
extern Type type_untyped_member;

// Type (spec 5.20), the type of types: of a type written where a value
// goes, while compiling only. Its name is a built-in type's, in
// NAMED_TYPES, so no struct, union or enum takes it (a variable, a
// constant, a parameter or a procedure may, hiding it where a value goes)
// and the editor colours it, but it's never a type written but a baked
// $T: Type parameter's (check_generic.cpp's takes_a_type): a variable, a
// field, a cast or size_of of it is "'Type' only names types while
// compiling; a *Type_Info describes one at run time" (checker.cpp's
// resolve_written). Only the places that take a type value give one this
// type, keeping the type it denotes beside it (check_expr.cpp's
// check_type_value), for now == and != between two types, and a $T: Type
// parameter's argument. Nothing of it exists at run time, so it's never
// laid out; its size and alignment are a pointer's, which is what the
// checker holds of one.
extern Type type_type;

// Whether t is the type of an untyped constant, integer or float.
bool type_is_untyped(Type *t);

// Whether a value of type t takes its type from where it goes: .{...},
// .[...] (type_untyped_literal) or .NAME (type_untyped_member).
bool type_waits_for_one(Type *t);

// An integer type, or an enum's integer type (Type.underlying): what
// lowering, casts and C see of a value of type t; null for any other type.
Type *type_integer_of(Type *t);

// Whether t is a number: an integer or a float, what + - * / take.
bool type_is_number(Type *t);
