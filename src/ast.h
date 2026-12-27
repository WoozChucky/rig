// ast.h: the syntax tree, what the parser makes of the tokens.
//
// Procedures (with a body, or #foreign), their parameters (the last may be
// '..T', taking any number of arguments) and types, which may declare a
// generic procedure's type parameters ($T), and global variables
// and constants; in a body, blocks of statements: local variables and
// constants (several variables at once, from a call's results),
// assignments, returns, if, while, for, break, continue, defer and
// expressions; expressions made of calls, names, strings, integers,
// floats, bools, null, operators, casts, addresses and dereferences,
// size_of, type_info, fields (e.x), struct literals (Vec2.{1, 2}),
// elements (a[i]) and array literals (int.[1, 2]), spreads (..xs, a view
// passed as a '..T' parameter's arguments), members without their enum
// (.FREE), code run while compiling (#run e), and types written where a
// value goes ([]int == [..]int, #type (int) -> int).
// And structs, unions and enums, declared at the top level, a struct with
// parameters too, whose instances a type names (Map(string, int)), the files a
// program loads (#load "PATH";), named there too, and the code it runs while
// compiling for its effect (#run e; and #run { ... }), there too, and the C
// libraries it calls into (raylib :: #library "lib/raylib";). And code
// compiled for one system and not another (#if c { ... } else { ... }), at
// the top level and in a body. And, in a body, a statement that failed to
// parse, a declaration's value that did (x := 1 +;), or a switch case's
// value that did (case 1 2;), its error said: the parser skips that
// statement, or that value, alone and goes on with the body (Ast_Error).
// Each node kind is a struct that starts with Ast, so a pointer to any node
// is also an Ast *, and `kind` says which it is.
//
// Nodes live in the compiler's arena and start zeroed (ast_new). Their
// Arrays are on the heap and live as long as the compilation.

#pragma once

#include "lexer.h"

struct Type;  // types.h: what the checker finds each node's type to be

// A limit of the compiler (spec 6.1): what the parser reads nests at most
// this many levels deep, expressions and types together (parser.cpp says
// what a level is), and so do the declarations the checker works out one
// inside another, with their own levels (checker.cpp's open_declaration).
// Each stage recurses a level at a time on a stack of a fixed size
// (RIG_STACK_SIZE, os.h): deeper would overflow it, with no message.
const s32 MAX_DEPTH = 1000;

enum Ast_Kind : u8 {
    AST_PROC,          // Ast_Proc: name :: (params) -> type { body }, or #foreign
    AST_PARAM,         // Ast_Param: name: type
    AST_TYPE_NAME,     // Ast_Type: a type by its name: u8, s32
    AST_TYPE_POINTER,  // Ast_Type: *pointee
    AST_TYPE_ARRAY,    // Ast_Type: [count]element
    AST_TYPE_VIEW,     // Ast_Type: []element
    AST_TYPE_RESIZABLE,  // Ast_Type: [..]element
    AST_TYPE_PROC,     // Ast_Type: (params) -> results #c_call, a procedure's type
    AST_BLOCK,         // Ast_Block: { statement; ... }
    AST_CALL,          // Ast_Call: callee(args)
    AST_NAME,          // Ast_Name: an identifier used as a value
    AST_STRING,        // Ast_String: "..."
    AST_INT,           // Ast_Int: 42
    AST_VAR,           // Ast_Var: x : T = e;  x := e;  x : T;  x : T = ---;
    AST_CONST,         // Ast_Const: N :: e;
    AST_ASSIGN,        // Ast_Assign: x = e;  x += e; ...
    AST_RETURN,        // Ast_Return: return;  return e;  return a, b;
    AST_UNARY,         // Ast_Unary: -e  ~e  !e  *e
    AST_BINARY,        // Ast_Binary: a + b, a << b, a < b, a && b, ...
    AST_BOOL,          // Ast_Bool: true, false
    AST_IF,            // Ast_If: if c { ... } else ...
    AST_WHILE,         // Ast_While: while c { ... }
    AST_FOR,           // Ast_For: for a..b { ... }  for i: a..b { ... }
    AST_BREAK,         // Ast_Jump: break;
    AST_CONTINUE,      // Ast_Jump: continue;
    AST_CAST,          // Ast_Cast: cast(T) e  cast,trunc(T) e
    AST_MULTI_VAR,     // Ast_Multi_Var: a, b := f();
    AST_FLOAT,         // Ast_Float: 1.5, 2.5e-3
    AST_NULL,          // a plain Ast: null
    AST_DEREF,         // Ast_Deref: e.*
    AST_SIZE_OF,       // Ast_Size_Of: size_of(T)
    AST_STRUCT,        // Ast_Struct: Vec2 :: struct { x: float; y: float; }
    AST_FIELD,         // Ast_Field: x: float;  in a struct
    AST_MEMBER,        // Ast_Member: e.x
    AST_LITERAL,       // Ast_Literal: Vec2.{1, 2}  Vec2.{y = 2}  .{1, 2}  int.[1, 2]  .[1, 2]
    AST_INDEX,         // Ast_Index: a[i]
    AST_LOAD,          // Ast_Load: #load "PATH"; or #import "NAME";
    AST_RUN,           // Ast_Run: #run e (an expression), or a top-level #run e; or #run { ... }
    AST_IF_DIRECTIVE,  // Ast_If_Directive: #if c { ... } else ...
    AST_DEFER,         // Ast_Defer: defer statement;  defer { ... }
    AST_SPREAD,        // Ast_Spread: ..e, a view spread into a '..T' parameter
    AST_TYPE_INFO,     // Ast_Type_Info: type_info(T)
    AST_CONTEXT,       // a plain Ast: context
    AST_CALLER_LOCATION,  // a plain Ast: #caller_location, only a parameter's default value (spec 7.2)
    AST_PUSH_CONTEXT,  // Ast_Push_Context: push_context e { ... }
    AST_BUILTIN,       // Ast_Builtin: a predeclared procedure of the resizable arrays (spec 3.17)
    AST_ENUM,          // Ast_Enum: Mode :: enum { A; B :: 5; }  Look :: enum_flags u8 { ... }
    AST_DOT_NAME,      // Ast_Dot_Name: .FREE, a member without its enum (spec 3.18)
    AST_SWITCH,        // Ast_Switch: if x == { case 1; ... }  if #complete m == { ... } (spec 6.14)
    AST_CASE,          // Ast_Case: case 1; statements  case; statements
    AST_TYPE_VALUE,    // Ast_Type_Value: a type written where a value goes, [N]T []T [..]T #type T (spec 5.20)
    AST_ALIAS,         // Ast_Alias: a name for a type: an instance's type parameter (spec 7.11), or a
                       // type alias, V :: Vec2; (spec 3.22, Ast_Const.alias)
    AST_TYPE_INSTANCE,  // Ast_Type: Map(string, int), an instance of a generic struct (spec 3.23)
    AST_LIBRARY,       // Ast_Library: raylib :: #library "lib/raylib";  opengl :: #system_library "opengl32";
    AST_ERROR,         // Ast_Error: a statement of a body that failed to parse, a broken declaration's value,
                       // or a broken switch case's value
};

// How a value becomes an Any where the checker converts it (spec 3.16).
enum Ast_Any : u8 {
    ANY_NONE,   // it doesn't: its own type is where it goes (an Any included)
    ANY_PLACE,  // a place (expr_is_place): the Any holds its own address
    ANY_COPY,   // anything else: the Any holds the address of a copy in a temporary
};

struct Ast {
    Ast_Kind kind;
    Position pos;      // where messages about the node point: its first token, but an
                       // operator's node is at the operator, and a call's at its '('
    Position start;    // where the node's source starts: its leftmost token, the
                       // outermost '(' around it included; a message about a whole
                       // value points here (ast_new sets it to pos, the parser
                       // moves it left for operators, calls, parentheses, a
                       // module's type, J.Value, an assignment, to its first
                       // target, a named import, to its name, and a using or $
                       // parameter and a using field, to the 'using' or the '$')
    Position span_end; // just past its last token, set by the parser (parser.h's "Positions"): the node's
                       // range is start to span_end. A statement's or a declaration's includes its ';', a
                       // block's and a body's their '}', an expression's none (an expression statement,
                       // f(x);, is its expression's node), and one in parentheses, whose start is at the
                       // outermost '(', the matching ')'. Of the nodes the checker makes, these have
                       // a range (check_expr.cpp): name_module_member's name the member's, J.x;
                       // member_link's members (member_chain's) the member's range as written,
                       // parentheses included, or for a using parameter's field chain the written name's;
                       // place_named_values' group literal from its first name to its last value's
                       // end; check_generic.cpp's instance_as_call's call the written type's range, and
                       // its callee, and the callee's qualifier, the name's as written. Copies ast_clone makes (an instance's tree) keep their original's range
                       // (node_like). Any other node it makes has {} (an instance's binding, an
                       // enum member's implicit value, an operator's call, a case's it, a #modify
                       // return's empty message, ...). Not the derived nodes' `end` fields, which each
                       // mean something else
    Type *type;        // filled in by the checker; null until then, or after an error
    Ast_Any to_any;    // set by check_convert; the value keeps its own type
    bool might_convert;  // set by check_convert: a pointer that converts only if a using field's
                         // unknown type is, or holds, the right one (might_hold_base); and by
                         // check_base_conversion: one that converts, but by a guess, as a mistake
                         // hides where the field is. It keeps its type, and a #run that reaches it
                         // doesn't run (check_run.cpp's walk)
    bool is_constant;  // the checker knows the value while compiling, one scalar (spec 5.9); never
                       // set for data (a string, a struct, an array: Ast_Const.is_data)
    u64 constant;      // that value's bits: an integer's sign-extended to 64 bits when its
                       // type is signed or untyped, zero-extended when unsigned; a bool's
                       // 1 or 0; a float's, the bits of the double holding its value
                       // (f64_bits), which for a float32 is a float32's value. A type
                       // value (of type Type, spec 5.20), never a constant, keeps the
                       // Type * it denotes here (check_expr.cpp's type_value)
};

// Who a top-level declaration is visible to (spec 2.14), set by the
// #scope_* directive before it in its file (parser.cpp's
// parse_top_level_declaration): every file starts at VISIBILITY_EXPORT.
// - VISIBILITY_EXPORT, #scope_export: its scope's files, and any file that
//   imports the scope;
// - VISIBILITY_MODULE, #scope_module: its scope's files alone;
// - VISIBILITY_FILE, #scope_file: its own file alone.
// The procedures (an operator's aside, which is in no scope), globals,
// constants, structs, unions, enums and libraries have one, and so has an
// #import, which after #scope_file imports for its own file alone; a #load
// and a #run take none. Which names a lookup finds by it is the checker's
// to say.
enum Visibility : u8 { VISIBILITY_EXPORT, VISIBILITY_MODULE, VISIBILITY_FILE };

struct Ast_Load;

// A type as written. Its node is at its first token: the name (an
// instance's too), the '*', an array's, a view's or a resizable array's
// '[', or a procedure type's '('. A module's type, J.Value or J.Map(K, V),
// is at its name, as a member is, and starts at its qualifier.
//
// Its last three fields are what the checker found it to mean, kept for an
// editor (names.h's index; issue #309): read by names.cpp, and in editor
// mode by the checker itself (check_expr.cpp's keep_type_value_decl), never
// by lowering, the interpreter or a #run. A result's type is in its
// Ast.type already, which lowering reads (checker.cpp's resolve_signature),
// so `resolved` is a field of its own.
struct Ast_Type : Ast {
    String name;        // AST_TYPE_NAME; AST_TYPE_INSTANCE: the generic struct's
    String qualifier;   // AST_TYPE_NAME and AST_TYPE_INSTANCE: J in J.Value or J.Map(K, V), the name of
                        // the named import whose type it is (spec 2.14); empty for a type not qualified
    Position qualifier_pos;  // where that qualifier is written
    Ast_Type *pointee;  // AST_TYPE_POINTER
    Ast *count;         // AST_TYPE_ARRAY: N in [N]T, an expression the checker needs to be a constant
    Ast_Type *element;  // AST_TYPE_ARRAY, AST_TYPE_VIEW and AST_TYPE_RESIZABLE: T in [N]T, []T and [..]T
    bool count_checked; // AST_TYPE_ARRAY: N has been checked, once (a struct's layout may need
                        // it before the field's type is made: checker.cpp's array_count)
    bool count_fine;    // ... and is a count, count_value
    u64 count_value;
    s32 levels;         // a parameter's, a result's or a field's whole type: the deepest levels
                        // in it (MAX_DEPTH), where a declaration it needs starts a level below
    Array<Ast_Type *> params;   // AST_TYPE_PROC: the parameters' types, in order (their names, if
                                // written, aren't part of the type, and aren't kept)
    Array<Ast_Type *> results;  // AST_TYPE_PROC: the results' types: none, one or several
    bool is_c_call;             // AST_TYPE_PROC: marked #c_call, C's calling convention (spec 7.6)
    bool is_variadic;           // AST_TYPE_PROC: its last parameter is written ..T, params' last T (spec 3.15)
    Position dots;              // AST_TYPE_PROC: where that '..' is written
    bool declares;              // AST_TYPE_NAME written $T in a parameter's type: declares type parameter T
                                // (spec 7.11), at the '$'
    Array<Ast *> args;          // AST_TYPE_INSTANCE: its arguments, each a written type (an Ast_Type) or an
                                // expression, as the parser read them (spec 3.23)
    Position end;               // AST_TYPE_INSTANCE: its ')', where a message's copy of its last argument
                                // ends
    Type *instance_type;        // AST_TYPE_INSTANCE: the instance, once worked out (check_generic.cpp's
                                // check_written_instance); null when it has none, its mistake said
    bool instance_checked;      // ... its arguments checked, once, as count_checked
    Ast *decl;                  // AST_TYPE_NAME: the declaration its name found, set by the checker wherever
                                // it resolves the name (checker.cpp's resolve_declared_type), whether it
                                // is a type or not, or checks it as a value's name (check_generic.cpp's
                                // bind_struct_argument, a constant parameter's argument; check_expr.cpp's
                                // check_type_info, a #modify block's Type variable): an Ast_Struct or
                                // Ast_Enum, an Ast_Alias (a type alias's, which find_name gives in its
                                // constant's place, at the constant's name, or an instance's binding), or
                                // whatever else the name names; and
                                // AST_TYPE_INSTANCE: the generic Ast_Struct (check_generic.cpp's
                                // written_generic), or for one that names none, a constant parameter's
                                // argument read as the call it is, size(3), its callee's declaration
                                // (bind_struct_argument). Null for a built-in type's name, for a using
                                // parameter's field's (Ast_Name.through), and until resolved.
                                // In a generic struct's own field's type, which only its instances
                                // resolve, set in editor mode by name, last (check_generic.cpp's
                                // check_generic_shadows): its parameter's Ast_Param, or what the top level
                                // gives the name
    Ast_Load *qualifier_decl;   // AST_TYPE_NAME and AST_TYPE_INSTANCE: the named import its qualifier, J in
                                // J.Value, names, set where the checker looks the qualifier up
                                // (resolve_qualified_name, find_qualified, and check_generic_shadows for a
                                // generic struct's own field's type); null when it names none
    Type *resolved;             // the type it resolved to, the last time the checker resolved it with no
                                // mistake (checker.cpp's resolve_written), for an editor; null until then
};

struct Ast_Param : Ast {
    String name;
    Ast_Type *type_expr;
    bool is_variadic;  // name: ..T, a procedure's one at most (spec 7.2): type_expr is T, and its type []T
    Position dots;     // where that '..' is written
    Ast *default_value;  // = e: what a call that leaves the parameter out passes, worked out at that
                         // call (spec 7.2); null without one. Checked with the signature, converted
                         // to the parameter's type (checker.cpp's check_defaults)
    Position equals;     // where that '=' is written
    s32 default_levels;  // the deepest levels of default_value (MAX_DEPTH), as Ast_Const.levels
    bool default_needs_context;  // its default value uses context, calls a procedure that takes it, or
                                 // leaves out a default that needs it (checker.cpp's check_defaults): a
                                 // #c_call body outside a push_context can't leave it out (spec 7.6)
    bool is_using;  // using e: *Entity (spec 3.21): the body names e's fields directly; cleared by the
                    // checker when its type is one using doesn't take (check_signature)
    bool is_baked;  // $T: Type or $N: int (spec 7.11): a type or a constant each call gives, baked into
                    // the instance, which has no parameter for it (check_generic.cpp's make_instance).
                    // A $N's Ast.type is its constant's type, the one thing the generic's own check
                    // writes into it (check_generic_signature), which no instance copies (ast_clone)
    Position dollar;  // where that '$' is written
    bool is_mistyped;  // a baked one, or a generic struct's, whose own type is a mistake, $T: Typo, or one a
                       // lost file may declare (Checker.lost_a_file), as its generic's own check found: it
                       // may have been meant as a type's or a constant's, so its uses say nothing more
};

struct Ast_Proc;

struct Ast_Block : Ast {
    Array<Ast *> statements;
    Position end;    // its '}': where a procedure that runs off its end is reported; for a block never
                     // closed, the token the top level resumes at, and for one whose '}' was
                     // forgotten before an else, a 'case' or a line left of it, that token, no
                     // '}' read (parser.cpp's parse_block_rest, parse_statements, end_never_closed;
                     // parse_top_level_block for a top-level #if's branch, which only an else ends so)
    Ast_Proc *proc; // a procedure's body (a top-level #run { }'s too): its procedure, set by the parser;
                     // null for any other block
};

// How far the checker has got with a global variable, a top-level
// constant, a struct's layout, a late field's type or a procedure's
// signature. Those are worked out where they're first needed, so they can
// be used in any order (checker.cpp's resolve_global): a use that finds one
// under way means it needs itself.
enum Ast_Resolve : u8 {
    RESOLVE_NOT_YET,
    RESOLVE_UNDER_WAY,
    RESOLVE_CYCLE,      // under way, and found to be in a circle (reported once)
    RESOLVE_DONE,
};

struct Ast_Instance;
struct Ast_Modify;
struct Modify_Run;
struct Ast_Var;
struct Ast_Library;

// A procedure: a declaration, or the procedure a top-level #run { ... } runs
// as (Ast_Run.proc), or the one a generic's #modify { ... } is
// (Ast_Modify.proc). When the parser gave up on a declaration (a syntax
// error), it is still kept, as a broken entry: is_broken is set and only
// name, op, visibility, is_guess, might_declare and pos mean anything, so the
// checker knows the name is declared. Its name is the one the declaration
// started with, where the tokens look like a declaration of it (`greet :`,
// `greet () {`, `greet :=`, `#greet ::`: parser.cpp's broken_entry), or one
// of several names written there, each with an entry (`Box x :: struct {`:
// only_names_before; `struct Box {`: after_words; `typedef struct { } Box;`),
// and empty otherwise. A syntax error in a body gives up only its statement
// (an Ast_Error, or a declaration whose value is one), or a switch case's
// value, and the procedure is kept whole, marked syntax_error: its signature
// and the rest of its body are checked, but it never runs while compiling. A
// body never closed keeps its procedure, marked the same way, its body ending
// where the top level resumes; and so does one a declaration in column 1 was
// pasted into, its body going on after it.
//
// Ast.type is the procedure's type, a TYPE_PROC, once its signature is
// checked, variadic for one whose last parameter is a '..T' (spec 3.15):
// null for one that takes C's '..', which no procedure type can say, for
// one refused a '..T' (a foreign, #c_call or #compiler procedure), for one
// with parameters after its '..T' (a procedure type keeps no defaults,
// issue #197), and when a parameter's or a result's type was an error.
//
// A generic procedure (spec 7.11), one whose parameters' types declare a
// type parameter ($T) or that bakes a parameter ($T: Type, $N: int), is
// never type-checked as it's written, nor compiled: its own check covers its
// signature and the names in its body (check_generic.cpp), and each set of
// types and constants its calls give makes an instance of it (Ast_Instance),
// a copy of its tree (ast_clone) with those bound. Its type is null: it's no
// value.
//
// An operator's declaration (spec 7.13), `operator + :: (a: Vec2, b: Vec2)
// -> Vec2 { ... }`, is a procedure as any other, at its 'operator' keyword,
// its op the operator's token. The parser names it `operator+`; its check,
// once its signature is known, by its parameters' types, `operator+(Vec2,
// Vec2)` (checker.cpp's operator_name), its name in every message, and so,
// its types as a debugger names them, in the debugger and in the
// interpreter's frames (debug_name), and gives it a symbol of its own. It
// declares no name: no scope has it, and only the uses of its operator find
// it (Checker.operators).
struct Ast_Proc : Ast {
    String name;
    Visibility visibility;      // the #scope_* before it in its file (spec 2.14); an operator's stays
                                // VISIBILITY_EXPORT, unread: an operator is in no scope
    Array<Ast_Param *> params;  // the named parameters (with C's '..', its fixed parameters)
    bool is_c_variadic;         // its list ends with C's bare '..': it takes more arguments after
                                // params, as a C function declared with '...' does (spec 7.6); a
                                // '..T' parameter is Ast_Param.is_variadic
    Position c_dots_pos;        // where that '..' is written
    Array<Ast_Type *> results;  // what it returns: none, one or several (-> int, int)
    Ast_Block *body;            // null for a foreign procedure and a #compiler one
    bool is_foreign;
    Position foreign_pos;       // where #foreign is written
    bool no_bounds_checks;      // #no_abc: its indexing isn't checked against counts (spec 6.5)
    bool is_test;               // #test: a test `rig test` runs (spec 7.14)
    Position test_pos;          // where that #test is written
    bool is_c_call;             // #c_call: called the way C calls, so C can call it (spec 7.6); a
                                // foreign procedure is C's, and isn't marked
    Position c_call_pos;        // where that #c_call is written
    bool is_compiler;           // #compiler: no body; the compiler does it, while compiling (spec 7.9),
                                // but Preload's __runtime_error, each call of which is a panic
    Position compiler_pos;      // where that #compiler is written
    bool is_broken;             // the parser gave up on it
    bool is_guess;              // broken, its name one of those written there (`Box x :: struct`,
                                // `struct Box {`), so it gives way to an import's (checker.cpp's
                                // check_top_level_name)
    bool might_declare;         // broken, its name maybe a stray word before a block of declarations
                                // (`module {`), so one of any name, main too, may be lost with it
    bool syntax_error;          // a statement of its body failed to parse, its error said: an Ast_Error,
                                // or a declaration or a switch's case whose value is one (parser.cpp's
                                // parse_body, recover_statement and recover_case_value); or a block of
                                // it was never closed, ending it where the top level resumes
                                // (end_never_closed), or a declaration in column 1 was pasted into it
                                // (pasted_in_body), which may leave no Ast_Error in it: it isn't said
                                // to be missing a return, and it has errors (had_errors), so it never
                                // runs while compiling, and a generic one makes no instance
                                // (check_generic.cpp's check_instance)
    String foreign_library;     // #foreign's library name
    Position library_pos;       // where that name is written
    Ast_Library *library;       // the checker's: the library that name names (spec 7.6), as #foreign finds
                                // it; null for libc, the C runtime, which is never looked up, and for a
                                // name that found no library (an error said), which a #run never calls
                                // (check_run.cpp's walk_proc). Never cloned: a generic can't be #foreign
    bool has_c_name;            // #foreign libc "free": a string after the library names the C
                                // function (spec 7.6); without one, its name is the procedure's
    String c_name;              // that string's bytes, escapes decoded; empty without one
    Position c_name_pos;        // where that string is written
    Ast_Resolve resolve;        // its signature's: checked in source order, or earlier by a call
                                // in a global's value (checker.cpp's resolve_signature)
    Ast_Resolve body_resolve;   // its body's: checked in check()'s pass over the bodies, or earlier,
                                // by a #run that reaches it (checker.cpp's check_body); `resolve` is
                                // the signature's. A generic's: its body's names walked
                                // (check_generic_names), in that pass or by the first instance's
                                // body checked
    bool had_errors;            // its signature's check or its body's reported an error: a #run reaching
                                // it doesn't run. A generic's own signature check or its body's name
                                // walk did: it makes no instance
    s32 body_levels;            // the deepest levels of its body, its blocks and the expressions and
                                // types in them together (MAX_DEPTH, counted as that at most): checked
                                // where a #run reaches it, what it needs starts a level below
                                // (checker.cpp's check_reached_body)
    s32 defaults_depth;         // how deep lowering goes in a call that leaves every parameter with a
                                // default value out: its deepest default's levels and those of the
                                // defaults its calls fill in (checker.cpp's check_defaults, MAX_DEPTH);
                                // 0 without defaults, when a default is past MAX_DEPTH (said there, so
                                // a chain is said once per 1000 levels), and for a procedure refused
                                // defaults ('..T', C's '..', #compiler), whose defaults go unchecked
    bool is_program_main;             // the program scope's main, whatever its visibility (spec 7.4, 2.14):
                                      // where the program starts, set by the checker (checker.cpp's
                                      // declare_top_level) on the one that has the name; a module's main is
                                      // an ordinary procedure
    bool is_displaced_main;           // in rig test's program (Ast_File.made_main), the program scope's own
                                      // main, which the made main takes the place of: never where the program
                                      // starts, nor C's main, but main's rules on context still hold for it, as
                                      // in rig build's program (spec 7.6, 7.14): it starts with the default
                                      // context whatever it's marked, takes none from its callers, and can't be a
                                      // value or be called by a #run. Set by the checker with is_program_main
    bool is_generic;                  // a parameter declares a type parameter, $T, or is baked, $T: Type or
                                      // $N: int (spec 7.11): set by the parser; cleared on an instance's
                                      // copy, whose T and N are bound
    Array<Ast_Instance *> instances;  // a generic's instances, the program's one cache of them, in the
                                      // order made
    Ast_Instance *by_bindings;        // the same, two hash trees (base.h): by what each binds
    Ast_Instance *by_symbol;          // (check_generic.cpp's bindings_link), and by its symbol (symbol_link)
    Ast_Instance *instance;           // an instance's record; null for any other procedure
    Ast_Modify *modify;               // a generic's #modify block (spec 7.12), null without one; never
                                      // cloned, so an instance has none
    Ast_Modify *modify_of;            // the procedure a #modify block is: that block's own; null for any
                                      // other procedure
    Token_Kind op;                    // an operator's token (spec 7.13), one of those that can be declared
                                      // (operator_can_be_declared); on a broken operator's entry (parser.cpp's
                                      // broken_entry, its first token 'operator'), the token after it when one
                                      // that can be declared, else TOKEN_OPERATOR; TOKEN_EOF for any other
                                      // procedure. pos is the 'operator' keyword
    bool is_symmetric;                // #symmetric: the operator also serves its operands swapped (spec 7.13)
    Position symmetric_pos;           // where that #symmetric is written
    String symbol;                    // an operator's symbol, operator$add$Vec2$Vec2, set with its name by its
                                      // check (checker.cpp's check_operator_declaration); empty for any other
    String debug_name;                // an operator's name in the debugger and the interpreter's frames, set
                                      // with its symbol: its name with its parameters' types as
                                      // type_name_debug writes them, operator+(Box$2(int), json::Color), so
                                      // two that read alike in messages differ there; empty for any other
    bool refused;                     // an operator's declaration said a mistake of its own (spec 7.13): one
                                      // of its rules', a generic's signature's, or check_operator_duplicates':
                                      // no use chooses it, and a use it would have served says nothing more.
                                      // had_errors counts its body's mistakes too, and those of a struct its
                                      // signature lays out, which leave its uses as they are, as a
                                      // procedure's leave its calls
    bool params_checked;              // its parameters' types are checked: by its signature's check
                                      // (checker.cpp's check_signature), or, an operator's that isn't
                                      // generic, ahead of the rest where a use or check_operator_duplicates
                                      // reads them (check_operator_params), so its results' types wait
                                      // until it may be chosen or is compared
};

// A #modify { ... } block (spec 7.12): code a generic procedure or struct
// carries, written after its signature's directives or its parameters, run
// while compiling before each new set of bindings given makes an instance.
// Not an Ast: no list holds it, only its generic (Ast_Proc.modify,
// Ast_Struct.modify). Its block is a procedure of its own, named #modify,
// at the directive, with no parameters, whose results are bool and string:
// written types the parser makes at the directive. The block's variables
// are the generic's type and constant parameters, made by its check
// (check_generic.cpp's check_modify), which is once: as the generic's own
// code, with no chain, called or not.
struct Ast_Modify {
    Position pos;              // its '#modify'
    Ast_Proc *proc;            // the block as a procedure named "#modify", at the directive: no parameters,
                               // results bool and string (the parser's); its modify_of is this
    Array<Ast_Var *> vars;     // one per name of a type or constant parameter, in the generic's order, at
                               // what declares it first, of type Type or the constant's (check_modify)
    Ast_Resolve resolve;       // its check: once
    bool had_errors;           // its check said a mistake: the generic makes no instance
    bool describes;            // it takes type_info of a Type value: Type values are descriptions'
                               // addresses when it runs (spec 7.12)
    Array<Modify_Run *> runs;  // its cache, one per set of bindings given, in the order run
};

// The size of a #modify variable's slot in the block of bindings the block
// runs with (spec 7.12): one value of any type a parameter may have, a
// string's 16 bytes at most.
const s64 MODIFY_SLOT_SIZE = 16;

// A name for a type: an instance's type parameter, T bound to int in
// max(T = int) (spec 7.11), found between the scopes and the top level
// while the instance is checked (check_generic.cpp's instance_binding),
// pos the $T it binds; or a type alias, `V :: Vec2;` (spec 3.22), the
// constant's own (Ast_Const.alias), found wherever the constant is, pos its
// name. Made by the checker, written nowhere.
struct Ast_Alias : Ast {
    String name;
    Type *aliased;  // null when it has no type once every struct is laid out (checker.cpp's
                    // made_again): a struct in it was found in a circle, or too big; and
                    // for a generic's shadow's binding of a type parameter (check_generic.cpp's
                    // check_shadow), which resolves to no type, nothing said of it
};

struct Ast_Struct;
struct Generic_Fields;

// One instance of a generic procedure (spec 7.11): the generic's tree
// copied (ast_clone), its type parameters bound, checked and compiled as
// any procedure. The checker makes one per distinct set of bindings, the
// first time a call needs it (check_generic.cpp's make_instance), and
// keeps it in its generic's `instances` and the program's
// (Ast_File.instances). Or one instance of a generic struct (spec 3.23),
// Map(string, int): the struct's tree copied, its parameters bound, laid
// out as any struct, made the first time a written type needs it
// (check_generic.cpp's make_struct_instance) and kept in its generic's
// `instances` and the program's (Ast_File.struct_instances). generic and
// proc are null for a struct's, generic_struct and structure for a
// procedure's.
struct Ast_Instance {
    Ast_Proc *generic;
    Ast_Proc *proc;            // the copy that is checked and compiled
    Ast_Struct *generic_struct;  // a generic struct's instance: the generic
    Ast_Struct *structure;     // its copy, laid out as any struct, named Map(string, int); its Type is
                               // the copy's `declared`
    Array<Ast *> bindings;     // an Ast_Alias per type parameter, an Ast_Const per constant one ($N: int,
                               // its value folded, a string's its data), in the order the generic
                               // declares them
    Ast_Instance *next_by_bindings[2];  // its links in its generic's hash trees, by_bindings and, a
    Ast_Instance *next_by_symbol[2];    // procedure's, by_symbol
    String name;               // max(T = int): its name in messages; a struct's, Map(string, int), its
                               // type's
    String debug_name;         // a procedure's name in the debugger and the interpreter's frames: name,
                               // its types as type_name_debug writes them, show(T = n1::Hidden), so two
                               // instances whose types read alike differ there, as a struct instance's
                               // Type.debug_name does; a struct's has none
    String symbol;             // max$T$int: its procedure's symbol, unique in the program; a struct's
                               // has none
    String shown;              // "K = string, V = int": the bindings as its chain line writes them, as
                               // made (check_generic.cpp's instance_line)
    Position called_at;        // the start of the call that made it; a struct's: the written instance's
                               // name, where it was used
    Ast_Instance *made_in;     // the instance whose signature, defaults, body or fields hold the call or
                               // written type that made it; null
    s32 depth;                 // 1 when made outside any instance, made_in's + 1 otherwise
    bool had_errors;           // a procedure's: its signature's check reported an error (checker.cpp's
                               // resolve_signature): every call with its bindings gets no type and
                               // says nothing more (check_generic.cpp's check_instance)
    String context;            // the chain an error inside it is followed by (check_generic.cpp's
                               // instance_context), made the first time it's entered (enter_instance);
                               // empty until then
    // A procedure's, for `rig build` to leave out what only tests reach (spec
    // 7.14): users holds each procedure whose body made or reused it through
    // a call (check_instance), a #test, another instance's procedure or any
    // other, once for calls in a row, and a null where the call was in no
    // body (a global's value, a default); test_only is worked out once the
    // program is checked (checker.cpp's mark_test_only): it has users, and
    // every one is a #test or the procedure of a test_only instance.
    Array<Ast_Proc *> users;
    bool test_only;
    // A generic procedure's shadow, in editor mode (Ast_File.shadows): its
    // copy is checked once, never compiled, its bindings an Ast_Alias of no
    // type for each type parameter and an Ast_Const of no value for each
    // constant one. It's in no generic's `instances`, and in no program's
    // list but Ast_File.shadows.
    bool shadow;
};

// A variable: `x : T = e;`, `x := e;` (its type is e's), `x : T;` (zeroed)
// or `x : T = ---;` (left as it is, on purpose). Ast.type is the variable's
// type, and pos is its name's.
struct Ast_Var : Ast {
    String name;
    Visibility visibility;  // a global's: the #scope_* before it in its file (spec 2.14)
    Ast_Type *type_expr;    // null for :=
    Ast *value;             // null: zeroed, or left uninitialised (---)
    bool is_uninitialized;  // = ---
    bool is_global;         // declared at the top level: lives for the whole run, not on the stack
    bool is_iterator;       // a for loop's it, it_index or named iterator: read-only
    bool is_case_member;    // a tagged union's switch's it (spec 3.20): the member in the union itself,
                            // read-only (is_iterator) when the switched expression is no place
    bool is_guess;          // a name only guessed: one a statement that failed to parse declares
                            // (parser.cpp's recover_statement), the it each case of a switch with
                            // no type to go by declares (checker.cpp's check_switch), or the p of
                            // `P *p = null;`, C's way (check_statement there): a declaration of
                            // the name in its block, before or after it, wins silently (declare)
    bool is_mistyped;       // a #modify block's, of a mistyped parameter (Ast_Param.is_mistyped)
    Ast_Resolve resolve;    // a global's: how far the checker has got with it
    s32 levels;             // the deepest levels of its type and value (MAX_DEPTH): a global
                            // or a constant they need starts a level below
    bool had_errors;        // a global's check (checker.cpp's resolve_global) reported an error: a
                            // #run reaching it doesn't run
    bool address_taken;     // its address becomes a value of the program somewhere (*v, a view of it,
                            // an Any of it, ...: check_expr.cpp's mark_address_taken), so something
                            // other than its name may reach it. Only when a local's is false does
                            // lowering give a call's result or a literal the variable's own memory
                            // (lower.cpp's AST_VAR and lower_multi_var, issue #274), since a result
                            // is written only where nothing the callee reads can reach, pass it to
                            // a built-in that takes an item (array_add, array_insert) where it is
                            // (item_in_place), or let it live in the result's memory when the
                            // procedure returns it (find_returned_locals), where a pointer kept
                            // past its block would see a later return write; a global's is set too
                            // but never read. An instance's copy (ast_clone) starts false and is
                            // marked as the instance's own body is checked
};

// A constant: `N :: e;`. Its type is e's (untyped when e is). The checker
// folds a number or a bool (or null) into the constant's own is_constant
// and constant; a procedure is in proc, and data in data (spec 4.2). An
// enum's member (spec 3.18) is one too, of the enum's integer type whatever
// its value's type, its value null until the checker gives an implicit
// member an Ast_Int (Ast_Enum).
struct Ast_Const : Ast {
    String name;
    Visibility visibility;  // a top-level one's: the #scope_* before it in its file (spec 2.14)
    Ast *value;
    Ast_Proc *proc;       // a constant that names a procedure (OP :: add;), as the procedure's own
                          // type (checker.cpp's check_const_value): that procedure. It's
                          // no number, so is_constant isn't set: a use of it is the procedure's
                          // address, as its name's is (check_expr.cpp's procedure_address)
    bool is_data;         // a constant holding data (a string, a struct, an array, a pointer to a
                          // string literal's bytes, or a view a #run gave): never is_constant, its
                          // value is `data`
    Ast *data;            // is_data: the node holding its value (constant_data): a string literal, or
                          // a struct or array literal (a baked view's, its elements' array); a
                          // pointer's string literal; null when that's a field or element a literal
                          // leaves out, so the value is zero
    Ast_Resolve resolve;  // a top-level one's: how far the checker has got with it; a local one's is
                          // RESOLVE_DONE once check_const has worked it out, so resolve_written
                          // takes one with no type as having had its mistake said
    s32 levels;           // the deepest levels of its value (MAX_DEPTH), as Ast_Var's
    bool had_errors;      // a top-level one's check (resolve_global) reported an error, as Ast_Var's
    Ast_Alias *alias;     // its value names a type (spec 3.22): the alias the checker made of it, at its
                          // name, which every lookup finds in its place; null for any other constant
    Position end;         // its ';': the messages from its name to here are its declaration's own, but
                          // in a generic procedure's instance only those said in no instance or in its
                          // own, since every instance's clone has the same places (checker.cpp's
                          // withdraw_repeated_not_a_type). {} for the constants parse_constant doesn't
                          // make: an enum's member, which no type name finds, and a constant
                          // parameter's binding or OS, whose type is set, so no note of theirs is
                          // withdrawn, and which are no aliases, whatever a binding's value names
                          // (follow_alias). For one a broken statement stands for (parser.cpp's
                          // recover_statement), the statement's last token (Ast_Error.end), which
                          // may be a '}'
};

// A field of a struct or a member of a union: `x: float;`, at its name. Its
// type is in Ast.type once the checker has worked it out. Or an anonymous
// member (spec 3.19), `union { ... };` or `struct { ... };`, at its
// keyword: no name, no type written, its fields in `anonymous`; its type is
// that struct's, made when its outer one is laid out.
struct Ast_Field : Ast {
    String name;
    Ast_Type *type_expr;
    bool is_late;           // its type holds a pointer or a view: laid out from what's written,
                            // the type made later (checker.cpp's lay_out, make_late_field)
    Ast_Resolve resolve;    // a late field's type: how far the checker has got with it
    Ast_Struct *anonymous;  // an anonymous member, union { ... }; or struct { ... };: its fields; its name is
                            // empty and type_expr null (spec 3.19); null for a named field
    s32 levels;             // an anonymous member's: one more than its deepest field's (layout_levels)
    s32 index;              // where it is in its struct's Type.fields, set by the layout; -1 when it
                            // isn't there, its name being reachable earlier (checker.cpp's lay_out)
    bool is_using;          // using entity: Entity; (spec 3.21): its struct's fields are reached as this one's
};

// A struct's declaration, `Vec2 :: struct { x: float; y: float; }`, or a
// union's, `Value :: union { i: s64; f: float64; }` (spec 3.19), or a
// tagged union's, `Shape :: union #tagged { circle: Circle; empty: void; }`
// (spec 3.20), at the top level only (for now), at its name. A struct's
// name is a type, usable anywhere, before its declaration too. An anonymous
// member's fields are an Ast_Struct too, with no name, at its keyword
// (Ast_Field.anonymous).
//
// A struct with parameters, `Map :: struct (K: Type, V: Type) { ... }`, is
// generic (spec 3.23): it is no type, and has none (`declared` stays
// null). Each distinct set of arguments a written type gives it,
// Map(string, int), makes an instance (Ast_Instance), a copy of its tree
// (ast_clone) with its parameters bound, which is a struct as any other,
// named as the instance. Its own check (check_generic.cpp's
// check_generic_struct) uses `resolve`.
struct Ast_Struct : Ast {
    String name;                // empty for an anonymous member's
    Visibility visibility;      // the #scope_* before it in its file (spec 2.14); an anonymous member's
                                // stays VISIBILITY_EXPORT, unread
    Array<Ast_Field *> fields;  // in order, which is their order in memory (a union's all at 0, a
                                // tagged union's all at one offset after its tag)
    Ast_Resolve resolve;        // its layout is worked out where first needed (checker.cpp's
                                // resolve_struct); a struct that holds itself is a cycle. An
                                // anonymous member's is under way while its own fields are laid
                                // out, inside its outer struct's layout, and done after
    Type *declared;             // its type: made when the checker collects the top level's names,
                                // so a pointer can name it before its layout is known; null once
                                // it's found to contain itself, or too big. An anonymous member's is
                                // made by its outer struct's layout, and is null when that one's is.
                                // A generic struct has none; an instance's copy has its own, made
                                // with the copy (check_generic.cpp's make_struct_instance, by
                                // checker.cpp's new_struct_type), null when its generic said a
                                // mistake of its own or when it's nested too deeply to lay out
    bool is_union;              // union { ... }: every member at offset 0 (spec 3.19)
    bool is_tagged;             // union #tagged { ... } (spec 3.20): a tag, then its members over each
                                // other; is_union is false
    Ast_Type *tag_expr;         // the tag's type written after #tagged, or null: the smallest that
                                // counts the members
    Array<Ast_Param *> params;  // (K: Type, V: Type): a generic struct's parameters, each a type one or a
                                // constant one, whose type its own check keeps in the parameter's
                                // Ast.type; empty otherwise
    bool is_generic;            // params were written: it is no type, only its instances are; cleared on
                                // an instance's copy
    Array<Ast_Instance *> instances;  // a generic struct's instances, the program's one cache of them, in
                                      // the order made
    Ast_Instance *by_bindings;  // the same, a hash tree (base.h) by what each binds (check_generic.cpp's
                                // bindings_link)
    Ast_Instance *instance;     // an instance's copy, and each anonymous member's struct in it: its
                                // record, whose bindings its fields see; null otherwise. Only the copy
                                // itself is its record's `structure`
    bool had_errors;            // a generic struct's own check said a mistake: it makes no instance from
                                // then on, and one made before it, through an alias a field's type
                                // names, is never laid out (check_generic.cpp's instance_may_be_laid_out)
    Generic_Fields *field_check;  // a generic struct's: what's left of its own check of its fields while
                                  // it's under way, or of the names in them that wait for an alias
                                  // (check_generic.cpp's check_generic_fields); null otherwise
    Ast_Modify *modify;         // a generic struct's #modify block (spec 7.12), null without one; never
                                // cloned, so an instance has none
};

// An enum's declaration (spec 3.18), `Mode :: enum { ALLOCATE; RESIZE; }`
// or `Look :: enum_flags u8 { VISIBLE; SOLID; ALL :: VISIBLE | SOLID; }`,
// at the top level only (for now), at its name. Its name is a type, usable
// anywhere, before its declaration too, as a struct's is. Each member is a
// constant, at its name, of the enum's integer type inside the body (where
// a later member's value may name it: ALL above) and of the enum outside
// it, where it's written Mode.FREE, or .FREE where the type is known.
struct Ast_Enum : Ast {
    String name;
    Visibility visibility;       // the #scope_* before it in its file (spec 2.14)
    Ast_Type *type_expr;         // the integer type's name after the keyword, or an alias's; null: int
    bool is_flags;               // enum_flags
    Array<Ast_Const *> members;  // in order, at their names; an implicit one's value is null until
                                 // the checker gives it an Ast_Int of its number
    Ast_Resolve resolve;         // its members' values (checker.cpp's resolve_enum)
    bool type_checked;           // type_expr is being checked, or was: declared is over it, or its
                                 // mistake is said (checker.cpp's check_enum_type)
    Type *declared;              // its TYPE_ENUM, made with the top level's names
    Table<s32> member_index;     // each member's index, by its name: made at the first lookup
                                 // (checker.cpp's enum_member_index), freed with the checker
                                 // that made it
};

// .FREE: a member written without its enum (spec 3.18), which takes the
// enum it meets, as .{...} takes the struct it meets (check_expr.cpp's
// check_convert); its type is type_untyped_member until then. Once it met
// one, it's that member, a constant of the enum. pos is the '.'. Meeting a
// tagged union (spec 3.20), .empty names a member that holds nothing: the
// value holding it.
struct Ast_Literal;

struct Ast_Dot_Name : Ast {
    String name;
    Position name_pos;  // where the name after the '.' is written
    Ast_Literal *made;  // .empty meeting a tagged union: as Ast_Member.made
};

// An assignment: `x = e;`, or a compound one, `x += e;`, which means x = x
// + e, x's place worked out once, unless a declared op= serves it (spec
// 7.13, call below; a declared op makes it derived, still x = x op e), or
// one with several targets, `a, b = f();`, which receive the call's
// results in order (op is then TOKEN_EQUAL). pos is the operator's; start
// is the first target's, so its range is the statement's.
struct Ast_Call;

struct Ast_Assign : Ast {
    Token_Kind op;          // TOKEN_EQUAL, or a compound: TOKEN_PLUS_EQUAL ...
    Array<Ast *> targets;   // one, or several for a, b = f();
    Ast *value;
    Ast_Call *call;         // x op= e calling a declared op= (spec 7.13), made by the checker
                            // (check_expr.cpp's choose_assign_operator): args *x, an Ast_Unary
                            // made at x, and e; the statement is this call. Null for any other
                            // assignment
    Ast_Call *derived;      // x op= e worked out as x = x op e (spec 7.13), no op= matching: op's
                            // call, made by the checker, its left operand x itself (args[0], or
                            // args[1] when reversed), read once at the place worked out for the
                            // store; its result, of x's type, is stored there. Null otherwise
    bool unserved;          // x op= e that the checker decided with neither call, a mistake said
                            // in the use itself, at the op= or its operand e (an ambiguity, an
                            // operand that doesn't convert, a generic operator that makes no
                            // instance, an operator whose result isn't of x's type), or at the
                            // declaration that would have served it (given up on, refused, its
                            // types unknown, in a circle), or at what lost the one that might
                            // have, a #load that failed, say (Ast_File.lost_a_file)
                            // (check_expr.cpp's choose_assign_operator). It has no code, so a
                            // #run that reaches it doesn't run (spec 7.8)
};

// return;  return e;  return a, b;  one value per result of the procedure.
struct Ast_Return : Ast {
    Array<Ast *> values;
};

// A prefix operator applied to an operand: -e, ~e, !e, and *e, e's address
// (Jai's way of writing C's &e).
struct Ast_Unary : Ast {
    Token_Kind op;   // TOKEN_MINUS, TOKEN_TILDE, TOKEN_BANG, TOKEN_STAR
    Ast *operand;
    Ast_Call *call;  // its operator's call (spec 7.13), made by the checker (check_expr.cpp's
                     // use_operator), its one argument the operand; null for a built-in operator
};

// ..e: e's elements passed as a call's '..' arguments (spec 5.10), only as
// the last argument of a call whose callee takes a '..T' parameter: the
// checker refuses it anywhere else. A prefix operator; pos is the '..'.
struct Ast_Spread : Ast {
    Ast *operand;
};

// e.*: what the pointer e points at (C's *e). A postfix operator, as a call
// is, so it binds tighter than any prefix one: *p.* is *(p.*). pos is the
// '.', where a null pointer's runtime error points.
struct Ast_Deref : Ast {
    Ast *operand;
};

// size_of(T): T's size in bytes, an untyped integer constant, but one with
// no value when a mistake hides T's size (Type.size_unknown): is_constant
// is then false. pos is the name size_of.
struct Ast_Size_Of : Ast {
    Ast_Type *type_expr;
};

// type_info(T): the address of T's description (spec 5.19), a *Type_Info,
// no constant. pos is the name type_info. In a #modify block (spec 7.12), T
// may name a variable of type Type, whose description is known only when
// the block runs: `of` is then that name as a value, checked.
struct Ast_Type_Info : Ast {
    Ast_Type *type_expr;
    Type *described;  // T, once checked (void too); null when `of` is set
    Ast *of;          // type_info(t) in a #modify, t a Type value: the name t, read when the block runs;
                      // null otherwise
};

// A type written where a value goes (spec 5.20): [N]T, []T or [..]T, read
// as a type because a '[' starts no expression, or #type T, any type, a
// procedure type's above all (its (int) would read as parentheses). pos is
// its '[' or its '#type'. A name and *X stay an Ast_Name and an Ast_Unary:
// whether they name a type is the checker's to say, by the name's lookup.
// Only the places that take a type value check one (check_expr.cpp's
// check_type_value); anywhere else it's "'[]int' is a type, not a value".
struct Ast_Type_Value : Ast {
    Ast_Type *type_expr;
};

// e.x: the field x of the struct e, or of the struct e points at (one
// pointer: p.x is p.*.x); or, when e is an enum's name, its member x (spec
// 3.18). A postfix operator, as .* is. pos is the field's name, where a
// null pointer's runtime error points; start is e's. A field reached
// through anonymous members (spec 3.19) or using fields (spec 3.21) is made
// by the checker into the chain of members it means, each at the name
// written: e.key is e.<anonymous>.key, a member with an empty name for each
// anonymous member, and p.position is p.entity.position, a member named as
// each using field. A member on the way may be a pointer, s.transform.x,
// followed and null-checked at the name written as any is. When e names a
// tagged union (spec 3.20), e.x names its member x: Shape.empty, a value
// holding a member that holds nothing, or the name a tag test or a case
// compares with.
struct Ast_Member : Ast {
    Ast *operand;            // e
    String name;             // x
    s32 index;               // the field's index in its struct's type, set by the checker; -1 for an
                             // array's, a view's or a string's .count and .data, which lowering knows
                             // by name; for an enum's member, the member's index in Ast_Enum.members;
                             // for a tagged union's, the member's index in its fields
    Ast_Enum *of_enum;       // e.x names member x of the enum e (Mode.FREE): a constant; null otherwise
    Ast_Struct *of_tagged;   // e.x names member x of tagged union e (Shape.empty): no place, no field
    Ast_Literal *made;       // a void member written as a value (Shape.empty): the literal it means;
                             // null otherwise
    Ast_Alias *operand_alias;  // of_enum or of_tagged reached through an alias (check_expr.cpp's through_alias):
                               // the alias e's name found, T in T.A for reset(T = Mode), or M in M.A for
                               // M :: Mode;, where e's decl is the enum or union itself. Kept for an editor
                               // (names.h), which links e to what's written, the alias; null otherwise
};

// A literal of a struct (Jai's): `T.{a, b}` gives T's fields in order,
// `T.{x = a}` by name; the fields not given are zeroed. `.{a, b}` has no T
// written: its type comes from where it's used (a declaration's type, an
// assignment's target, an argument, a return, a field of an outer literal).
// Or of an array: `T.[a, b]` is a [2]T, T being the element type; `.[a, b]`
// takes its element type and count from where it's used, as .{a, b} takes
// its struct. pos is the '.'; start is T's name when there is one.
struct Ast_String;

struct Ast_Literal : Ast {
    Ast_Type *type_expr;            // the T before the '.' (an array's element type), or null: the type
                                    // comes from where it's used
    Array<String> names;            // the field each value is for (x = a), or empty: in order (always
                                    // for an array); for a value the checker grouped into a literal of an
                                    // anonymous member's type (`fields`), that member's name, empty
    Array<Position> name_positions; // where each of those names is written
    Array<Ast *> values;
    bool is_array;                  // T.[a, b] or .[a, b]: an array's elements, in order
    s8 is_data;                     // filled in by the checker once asked (constant_data): 1 when it's
                                    // constant data, -1 when it isn't, 0 not asked yet
    bool is_baked;                  // made from a #run's result (run.cpp), a struct's, an array's or a
                                    // view's elements: a view-typed value whose data is one is a baked
                                    // view, which a constant may hold, where a written view can't be
                                    // held; and of elements of no size it gives none, whatever the
                                    // count
    Ast_String *text;               // a baked []u8's elements (run.cpp): the same bytes as a string
                                    // literal, is_baked, what the view cast to a string holds
                                    // (constant_data); null for any other literal
    Array<s32> fields;              // a struct's or a union's literal: the field of its type each value goes to,
                                    // set by the checker (in order too; -1 for a value that meets no field), and
                                    // by run.cpp for a baked struct (in order); a name reaching through
                                    // anonymous members was grouped into a literal of the anonymous type, at
                                    // the member's index
    Array<s32> written;             // set by the checker for a literal that holds such a group, and for each
                                    // group: for each value, where it was written among the values of the
                                    // literal the program wrote, -1 for a group, so lowering evaluates them in
                                    // that order (spec 5.17); empty for any other literal
    String bytes;                   // a baked union (run.cpp): its whole size's bytes, the literal's only content
    s32 tag;                        // a tagged union's literal: the index of the member it holds (checker,
                                    // run.cpp)
};

// a[i]: element i of the array, view or string a, or what the pointer a
// points at i elements on (C's a[i], unchecked). A postfix operator, as a
// call is. pos is the '[', where a bounds check's runtime error points;
// start is a's.
struct Ast_Index : Ast {
    Ast *operand;  // a
    Ast *index;    // i
};

// An operator between two operands; pos is the operator's.
struct Ast_Binary : Ast {
    Token_Kind op;       // TOKEN_PLUS, TOKEN_SHIFT_LEFT, TOKEN_LESS, TOKEN_AMP_AMP, ...
    Ast *left, *right;
    Type *operand_type;  // filled in by the checker: the type the operands are taken at. An
                         // arithmetic operator's is its result's (a shift's, its left
                         // operand's); a comparison's, the type both are compared as (the
                         // result is a bool); && and ||'s, bool; pointer arithmetic's, the
                         // pointer's type (p + n, n + p, p - n: the result's too; p - q: both
                         // operands', the result an int); a tag test's (s == .empty, spec
                         // 3.20), the tagged union
    s32 tag_member;      // a tag test (operand_type is a tagged union): the member's index
    Position end;        // just past its last token, the right operand's, as the parser read it
                         // ({} for one made after parsing): where a message's copy of that
                         // operand ends
    Ast_Call *call;      // its operator's call (spec 7.13), made by the checker (check_expr.cpp's
                         // use_operator): args the operands in parameter order; null for a
                         // built-in operator. operand_type is then null
    bool negated;        // != worked out as !(a == b), no != matching (spec 7.13): call is =='s,
                         // its bool flipped
};

// The procedures built into the language for resizable arrays (spec 3.17),
// each predeclared as an Ast_Builtin; BUILTIN_ARRAY_COUNT counts them.
// Each calls a helper of Preload's (Ast_File.array_procs), in this order.
enum Array_Builtin : u8 {
    BUILTIN_ARRAY_ADD, BUILTIN_ARRAY_INSERT, BUILTIN_ARRAY_POP, BUILTIN_ARRAY_REMOVE_ORDERED,
    BUILTIN_ARRAY_REMOVE_UNORDERED, BUILTIN_ARRAY_RESERVE, BUILTIN_ARRAY_RESIZE, BUILTIN_ARRAY_RESET,
    BUILTIN_ARRAY_FREE, BUILTIN_ARRAY_COUNT,
};

// A procedure built into the language: predeclared, never declared, written
// nowhere (0:0). The checker types each call of one from its first
// argument's element type (checker.h's "Resizable arrays"), since no Rig
// signature could take every [..]T before generic procedures (spec 7.11).
struct Ast_Builtin : Ast {
    String name;
    Array_Builtin builtin;
};

struct Ast_Call : Ast {
    Ast *callee;
    Array<Ast *> args;
    Ast_Proc *proc;     // the procedure called, found by the checker: a procedure's name, or a
                        // constant naming one (OP :: add;), is a call of the procedure itself;
                        // for a generic procedure (spec 7.11), the instance the call makes
                        // (check_expr.cpp's check_generic_call), never the generic;
                        // a call passes the default values of the parameters it leaves out:
                        // those its arguments don't reach, or, with a '..T' parameter, every
                        // parameter after that one, at every call (spec 5.10)
    Ast_Builtin *builtin;  // the built-in called, or null; then `proc` is null and `callee_type` is the
                           // signature the checker made for this call's element type (spec 3.17)
    Type *callee_type;  // a call through a procedure value (a variable, a field, an element, a
                        // call's result): the value's procedure type, found by the checker;
                        // or a built-in's signature for this call (`builtin`); null when
                        // `proc` is the procedure called
    Type *gathered;     // the [N]T a call's one-by-one '..' arguments go into (N from 0), set by
                        // the checker, laid out; lowering builds it in a temporary of the
                        // caller's (none for N = 0: the view is zeroed); null when the
                        // callee takes no ..T or the call spreads (spec 5.10, 10.4)
    bool reversed;      // a #symmetric operator's use with its operands swapped (spec 7.13), 2 * v
                        // calling operator*(Vec2, float32): args[1], the left operand, is worked out
                        // first, then args[0], then they're passed in order
    Array<Ast *> baked; // in editor mode (Ast_File.editor) only: the arguments of a generic's baked
                        // parameters, $T: Type and $N: int, which check_generic_call drops from args once
                        // the instance is known, kept in order for the names index (names.h), which
                        // links the names written in them, and for rig lsp-check's types and calls
                        // (lsp_check.cpp's code_walk and write_call, which gives each its parameter).
                        // Empty otherwise; nothing else reads it
};

struct Ast_Load;

// A name, or a module's name reached through a named import, J.x (spec
// 2.14). The parser can't tell J.x from a field, v.x, and reads it as an
// Ast_Member; the checker, which knows J names a named import, makes that
// member this name, in place (check_expr.cpp's name_module_member), so
// every later stage reads it as any name: module the import, pos at x,
// start where the member started. An Ast_Member has room for it.
struct Ast_Name : Ast {
    String name;
    Ast *decl;  // what it means, found by the checker: an Ast_Var, Ast_Const, Ast_Param or Ast_Proc,
                // or an Ast_Struct, an Ast_Enum, an instance's Ast_Alias (spec 7.11) or a type
                // alias's (spec 3.22), whose name is a type, not a value (reported); in editor
                // mode (Ast_File.editor) also a type's name written as a type value, V :: Vec2;
                // or make(Vec2), which keeps the declaration its type resolved to, nothing
                // reported (check_expr.cpp's keep_type_value_decl); or an Ast_Builtin, which
                // only a call's callee may name (spec 3.17); or a named import's Ast_Load, J
                // alone, which is no value (reported). In editor mode, a name in a generic
                // struct's own field's type, N in [N]T, which only its instances check, is set
                // by name, last (check_generic.cpp's check_generic_shadows): its parameter's
                // Ast_Param, or what the top level gives it
    Ast *through;  // a using parameter's field (spec 3.21): the chain it means, e.position, whose innermost
                   // operand is an Ast_Name naming the parameter; decl is the parameter. Null otherwise
    Ast_Load *module;     // J.x: the named import J it's reached through, whose module's public names
                          // alone it's looked up in; null for a name written alone
    Position module_pos;  // J.x: where J is written
    bool bound;           // decl was set where the name was made, and is what it means wherever it is, never
                          // looked up (check_expr.cpp's lookup_name): the names of rig test's made main
                          // (test_build.h's test_add_main), which reach declarations no scope of the main
                          // file sees. A flag beside decl, not a pointer of its own, so an Ast_Member still
                          // has room for an Ast_Name
};

struct Ast_String : Ast {
    String value;   // the bytes it means, escapes decoded
    bool is_baked;  // made from a #run's result (run.cpp): a global holding it gets bytes of its own,
                    // writable (spec 4.3, 7.8), where a written literal's stay read-only
};

struct Ast_Int : Ast {
    u64 value;
};

// A float literal, its value read by the lexer twice, from its decimal text:
// as the nearest double, the untyped constant's value, and as the nearest
// float32, which it is when it becomes a float32 (check_expr.cpp's
// float_bits). Rounding the double to a float32 instead would round twice,
// and a literal near a halfway point between two float32s could land on
// the wrong one.
struct Ast_Float : Ast {
    f64 value;
    f32 float32_value;
};

struct Ast_Bool : Ast {
    bool value;
};

// if condition { ... } else ...; pos is the 'if'.
struct Ast_If : Ast {
    Ast *condition;
    Ast_Block *then_block;
    Ast *else_part;  // an Ast_Block, an Ast_If (else if), or null (no else)
};

// A switch's case (spec 6.14): `case VALUE;` or `case;`, the default,
// then the statements up to the next case or the switch's '}', and an
// optional `#through;` last, which goes on into the next case's statements
// without comparing its value. The statements are a block of their own,
// and a scope (checker.cpp's check_switch); the #through isn't one of them.
// In a tagged union's switch (spec 3.20), VALUE names a member, and `it` is
// that member inside the case. pos is the 'case'.
struct Ast_Case : Ast {
    Ast *value;         // null for `case;`, the default; an Ast_Error when it failed to parse
    Ast_Block *block;   // its statements; pos the 'case', end the switch's end (Ast_Switch.end), which
                        // may be no '}', where the jump out of the case is (spec 10.7)
    Position through;   // the '#through' that ends it; line 0 when none
    s32 member;         // in a tagged union's switch (spec 3.20): the index of the member it names;
                        // -1 for case;
    Ast_Var *it;        // ...: that member, declared in the case's scope; null for case; and a void
                        // member
};

// if x == { case 1; ... } or if #complete x == { ... }: a switch (spec
// 6.14). x is worked out once, and the case whose value equals it runs, or
// the default, `case;`, or none. pos is the 'if'. A switch is a statement
// of its own; `else if x == {` makes it the one statement of the else's
// block (parser.cpp's parse_if).
struct Ast_Switch : Ast {
    Ast *value;               // the switched expression, worked out once
    Position equals;          // its '==': a string comparison's null check is there
    bool is_complete;         // #complete
    Position complete;        // the '#complete', when is_complete
    Array<Ast_Case *> cases;  // in source order, `case;` among them
    Position end;             // the '}'; for a switch never closed, the token the top level resumes
                              // at, and for one whose '}' was forgotten before an else, a case of
                              // a switch around it or a line left of it, that token, no '}' read
                              // (parser.cpp's parse_switch, end_never_closed)
    // The checker's (checker.cpp's check_switch):
    Ast_Case *default_case;   // the `case;`, or null
    bool checks_no_case;      // a value no case has stops the program (#complete without case;, or
                              // a tagged union's switch without one)
    bool covers_every_value;  // #complete, checked cleanly, every member's value has a case; or a
                              // tagged union's switch, checked cleanly, every member has a case
    bool failed;              // the switched expression had an error, #complete was refused (not an
                              // enum, or an enum_flags), or a #complete switch doesn't cover every
                              // value (said), or a tagged union's switch had a mistake in a case's
                              // value or doesn't handle every member (said): taken not to go past
                              // (spec 6.11)
};

// while condition { ... }; pos is the 'while'.
struct Ast_While : Ast {
    Ast *condition;
    Ast_Block *body;
};

// for first..last { ... } or for name: first..last { ... }, a range; or
// for a { ... }, for name: a { ... }, over the elements of an array, a
// view, a string or a resizable array a (its sequence); pos is the 'for'.
// The loop declares two read-only variables (spec 6.1), visible in its
// body: the iterator, which takes each value from first to last, both
// included, or each element of a in order (a copy), and it_index, an int
// counting the iterations from 0. `for * a` makes the iterator a pointer to
// each element instead, through which the body can change it.
struct Ast_For : Ast {
    Ast_Var *iterator;  // `it`, at the 'for', or the name in `for i: 0..9`, at the name; is_iterator set
    Ast_Var *index;     // `it_index`, at the 'for'; is_iterator set
    Ast *first, *last;  // a range's ends, both included; null over a sequence
    Ast *sequence;      // what `for a` goes over; null for a range; an Ast_Error for a header that
                        // failed after the iterator's name, its body read (first, last null)
    bool by_pointer;    // `for * a`: the iterator points at each element
    Position dots;      // the '..', where a message about the ends' types points
    Ast_Block *body;
};

// break; or continue; (AST_BREAK, AST_CONTINUE); pos is the keyword.
struct Ast_Jump : Ast {
    Ast *loop;  // the innermost loop around it (an Ast_While or Ast_For), found by the
                // checker; null outside any loop
};

// cast(T) e or cast,trunc(T) e; pos is the 'cast'. A prefix operator: it
// takes the operand after it as - does, so cast(u8) a / b is
// (cast(u8) a) / b. Plain cast is checked: the value must be the same number
// in T, or the program stops with a runtime error. cast,trunc is C's
// conversion, unchecked: narrowing keeps the low bits, widening extends by
// the source's sign (spec 6.4).
struct Ast_Cast : Ast {
    Ast_Type *type_expr;  // T
    Ast *value;           // e
    bool is_trunc;        // cast,trunc
};

// Several variables declared at once from a call's several results:
// `q, r := divmod(7, 2);`. Each name is an Ast_Var with no value of its own,
// at its name; the node is at the first name. The checker gives each
// variable the type of the result it receives, in order.
struct Ast_Multi_Var : Ast {
    Array<Ast_Var *> vars;
    Ast *value;  // the call, or an Ast_Error when the statement failed to parse (parser.cpp's
                 // recover_statement)
};

// `#load "PATH";` or `#import "NAME";`, a top-level declaration: the file at
// PATH, or the module NAME's module.rig, is part of the program too: a
// #load's file's top-level declarations in the scope of the file holding it,
// an #import's module's in the module's own, whose public names the holder's
// scope then sees (spec 2.14). Or a named import, `J :: #import "NAME";`
// (spec 2.14), whose module is reached as J.x. The parser only records it;
// the loader finds and reads the file (load.h). pos is the '#load' or the
// '#import', a named import's too.
struct Ast_Load : Ast {
    String path;        // the string literal's bytes, escapes decoded: the path before it's resolved
                        // against the loading file's directory, or the module's name
    Position path_pos;  // the string literal, where messages about the file point
    bool is_import;     // #import "NAME": path holds NAME, a module (spec 2.14), which the loader
                        // finds; #load "PATH" otherwise
    String alias;       // J in J :: #import "json";, a named import's name; empty for a plain #import and
                        // a #load
    Position alias_pos;  // where that name is written
    Visibility visibility;  // the #scope_* before it in its file (spec 2.14): an #import's, a named
                            // import's name's too, and a #load's, read only when it is an #import
                            // (imports >= 0)
    bool in_branch;     // the parser's: written in a top-level #if's branch, so it shows a top-level #if's
                        // condition nothing (spec 4.9)
    s32 file;           // the loader's: the file it names (Position.file), read now or known already by its
                        // identity; -1 when it failed or wasn't followed (a branch not taken)
    s32 imports;        // the scope an #import, or a #load of a module's module.rig, imports;
                        // -1 for a plain #load or a failed one
};

// A C library the program calls into (spec 7.6), a top-level declaration of
// its own, in Ast_File.globals; pos is its name:
// - `raylib :: #library "lib/raylib";`, the library at PATH, relative to the
//   declaring file and written with no extension: lib/raylib.lib or
//   lib/raylib.dll on Windows, lib/libraylib.a or lib/libraylib.so on Linux;
// - `fast :: #library,dynamic "lib/fast";`, the same, linked only through
//   its dynamic file;
// - `opengl :: #system_library "opengl32";`, a library of the system, found
//   by its NAME where the system keeps its libraries, always dynamic;
// - `cocoa :: #system_framework "Cocoa";`, a framework of macOS, found by
//   its NAME in the SDK, a system library in all else. Building for another
//   system, it's an error.
// Only a file's top level, a top-level #if's branch included, declares one
// (parser.cpp's parse_library). Its name is declared, scoped and made public
// as any top-level name, and is named only after #foreign (`InitWindow :: ()
// #foreign raylib;`): it's no value and no type, isn't lowered and isn't in
// the debug information.
struct Ast_Library : Ast {
    String name;
    String path;             // the string's bytes, escapes decoded: PATH, or a system library's or framework's NAME
    Position path_pos;       // the string, where messages about its files point
    bool is_system;          // #system_library, or #system_framework
    bool is_framework;       // #system_framework
    bool is_dynamic;         // #library,dynamic
    bool syntax_error;       // its ';' was missing, said by the parser (parser.cpp's parse_library): it's
                             // kept, its name declared and its string checked, but a #run never calls
                             // into it (spec 7.8, 9.2), as for a procedure with a syntax error
                             // (Ast_Proc.syntax_error)
    bool had_errors;         // the checker's: its check (checker.cpp's check_library) said a mistake,
                             // its name's or its string's, or the parser did (syntax_error), so a #run
                             // that calls one of its procedures doesn't run (spec 7.8)
    Visibility visibility;   // the #scope_* before it in its file (spec 2.14)
    String written_base;     // the checker's: PATH joined to the declaring file's path (base.h's
                             // load_path), as messages show it; the NAME itself for a system library
};

// #run: code run while compiling (spec 7.8). pos is the '#run'.
// - As an expression, #run e is a prefix operator, binding as - and ! do
//   (5.2): #run f() + 1 is (#run f()) + 1.
// - At the top level, #run e; (any expression, its value thrown away) or
//   #run { ... } is a declaration of its own, run for its effect once the
//   program has checked. It declares no name.
struct Ast_Run : Ast {
    Ast *operand;       // e; null for #run { ... }
    Ast_Proc *proc;     // #run { ... }: the procedure it runs as: named "#run", at the '#run', with no
                        // parameters or results, its body the block; null otherwise
    bool is_top_level;  // in Ast_File.runs: run for its effect
    bool checked;       // the checker has been through it (check_run, check_top_level_run): once
    Ast *value;         // an expression #run's result once it ran: the node holding it, as constant
                        // data's literal tree (run.cpp's bake_value; a view's, the array literal of
                        // its elements, typed [count]T), or the operand itself when that is a
                        // constant and nothing ran; null when it has none: it hasn't run, its
                        // operand or what it reaches had errors, or it failed (said already)
};

// #if condition { ... } else ...: conditional compilation (spec 4.9), an
// arm of a chain; pos is the '#if'. At the top level (is_top_level) each
// branch's statements are top-level declarations in source order (procs,
// broken entries included, globals, constants, structs, libraries, loads,
// runs and nested #ifs); in a body, statements. The decision is on the
// chain's first arm, made by the loader at the top level and by the checker
// in a body.
struct Ast_If_Directive : Ast {
    Ast *condition;
    Ast_Block *then_block;
    Ast *else_part;     // an Ast_Block, the next arm (else #if), or null
    bool is_top_level;
    bool decided;       // first arm: the chain was decided
    bool failed;        // first arm: a condition had an error (said); no branch taken
    Ast_Block *taken;   // first arm: the branch taken, an arm's then_block or the last else; null for none
    s32 checked;        // first arm: how many of the chain's conditions were checked, from the first
                        // (the checker's decide_if): up to the true one or the one that failed, or
                        // all of them; the arms after those were never reached
};

// defer S, or defer { ... }: S runs when the block the defer is written in
// is left, by any way out (spec 6.12). pos is the 'defer'.
struct Ast_Defer : Ast {
    Ast *statement;  // any statement but a declaration; an Ast_Block for defer { ... }
};

// A statement of a body that failed to parse, its error said (spec 9.2):
// the parser skipped it, from its first token, where pos is, to its end
// (parser.cpp's statement_end), and went on with the body. Or the value of
// a declaration whose statement failed, `x := 1 +;`, `v: Vec2 = ;`,
// `N :: ;` or `a, b := ;`: an Ast_Var, an Ast_Const or an Ast_Multi_Var
// then stands for the statement, so its names are still declared, and the
// error is its value. Or the value of a switch's case that failed, `case 1
// 2;` (Ast_Case.value), the case kept with its statements: pos is the
// value's first token, or the 'case' when nothing was skipped (`case }`,
// the '}' the switch's), and it then spans the 'case' alone. Or a header's
// expression that failed, its block read (parser.cpp's
// skip_to_header_brace, header_error): an if's condition (or an arm's
// whose 'if' was forgotten after an else), a while's, a switch's value, a
// push_context's context, or the rest of a for's header after its
// iterator's name, as its sequence (Ast_For.sequence), declaring the names
// the header would have (`if x := f(); x > 0 {` x, `for i 0..9 {` i).
// Nothing else holds one: no expression has one as an operand.
//
// The checker gives it no type and says nothing of it, and a value with no
// type is accepted silently wherever it's used, as after any error: so
// what the broken statement declared, used later, says nothing more. A
// procedure whose body holds one is marked (Ast_Proc.syntax_error), and
// never runs while compiling: neither lowering nor the interpreter ever
// sees one.
struct Ast_Error : Ast {
    Position end;                // the last token skipped
    Ast *partial;                // the expression read before the error, for an editor's completion:
                                 // the operand of a '.' with no name after it (foo in `x := foo.`), or
                                 // the left operand of a binary operator with none after it, the
                                 // innermost when several; null for none. Never checked nor walked:
                                 // the statement's one error is said already
    Array<Ast_Var *> declares;   // a statement that isn't a declaration's shape: the names among its
                                 // tokens that it would have declared (`defer x := 1;` x, `i 0;` i),
                                 // or each of one written as in C (`count int = 5;` count and int),
                                 // each an Ast_Var with no type, a guess, declared where the
                                 // statement is; a header's, in its block, and in an if's else parts
                                 // after it
    bool might_declare;          // it starts with #if, or its keyword, an #if maybe (but not a for's,
                                 // a switch's or a push_context's), is missing (`OS == .WINDOWS {`),
                                 // whose branches might have declared any name; or a declaration's
                                 // name is missing (`:= 5;`, `a, , c := f();`, `for : 0..9 {`): none
                                 // after it, or in the loop's body, is said to be unknown (Checker.lost_a_local)
};

// push_context e { ... }: the block runs with e as its context (spec 6.13).
// pos is the 'push_context'.
struct Ast_Push_Context : Ast {
    Ast *context;      // a Context: a place's own address is pushed, anything else a copy
    Ast_Block *block;
    bool is_place;     // context is a place, expr_is_place (checker.h): set by checker.cpp's
                       // check_push_context
};

// The systems a program can be built for (spec 2.5, 4.9), numbered as the
// predeclared enum Operating_System's members, WINDOWS, LINUX and MACOS,
// are; 0 names none.
enum System : u8 { SYSTEM_NONE = 0, SYSTEM_WINDOWS = 1, SYSTEM_LINUX = 2, SYSTEM_MACOS = 3 };

// The system rig runs on (_WIN32 and __APPLE__ decide, as base.h's HOST_IS_*).
System host_system();

// A scope of the program (spec 2.14): the program's, or a module's. The
// loader makes them (load.h), one for the program and one for each module
// as its module.rig is first reached, and says which each file is in
// (Ast_File.file_scope).
struct Ast_Scope {
    String name;         // "program", or the module's name
    String imported_as;  // the program's, when a load imports it as a module's (spec 2.14): that module's name
    s32 module_file;     // its module.rig's file index; -1 for the program
    bool library;        // its module.rig is a locked library's, its tree in the cache or its copy in the
                         // project's modules/ (load.cpp's module_find), so its files' #imports are that
                         // library's; false for the program's side's
    bool lost_a_file;    // it lacks declarations of its own, for any of the reasons of Ast_File.lost_a_file
                         // but an #import that failed, whose names are another scope's (ast_lose_file)
};

// A "'X' is not a type" said of constant X where a type is written: X, and
// the message's index in the Diagnostics, so check() can withdraw it once X
// turns out to have failed by a mistake of its own, or to be an alias whose
// mistake an earlier use says (checker.cpp's withdraw_repeated_not_a_type).
struct Constant_Not_A_Type {
    Ast_Const *constant;
    s64 message;
};

// A name an import gave a top-level #if's condition, or what one reached,
// or a built-in type's name read there as a value: the name, where it's
// written, and the declaration it meant when the #if was decided, null for
// the built-in type, and for a name two imports have, which means neither
// (Ast_File.decided_names).
struct Decided_Name {
    String name;
    Position at;
    Ast *decl;
    s64 ambiguous;  // for a name two imports have, which message, an index of Diagnostics.messages, says so,
                    // in the order the files were read; -1 for any other
    bool changed;   // it means something else now (check_decided_names)
};

// A top-level #if's condition that said an error, worked out all the same
// or not (Ast_File.failed_conditions): the names noted on the way, from the
// `noted`th of Ast_File.decided_names to just before the noted_end'th, and
// its errors, from the `said`th of Diagnostics.messages to just before the
// said_end'th.
struct Failed_Condition {
    Ast *condition;
    s64 noted, noted_end;
    s64 said, said_end;
};

// A scope the checker opened in editor mode (Ast_File.kept_scopes): the
// node whose scope it is, its owner, and the owner of the scope open around
// it. An owner is an enum (its members), a block, an if or a switch (the
// names its broken header would have declared, its else parts' or its
// cases' too), a while, a for (its iterator), a defer, a case, or a
// procedure (its parameters: its body's scope, and its default values').
// outer is null for a scope with none open around it: a body's outermost,
// or an enum's, whose members' values see the top level alone
// (checker.cpp's push_scope, leave_scopes).
struct Kept_Scope {
    Ast *owner;
    Ast *outer;
};

// A declaration the checker made in a scope in editor mode
// (Ast_File.kept_declarations, checker.cpp's declare): the declaration's
// node, and the owner of the scope it's declared in (Kept_Scope).
struct Kept_Declaration {
    Ast *decl;
    Ast *owner;
};

struct Checker;

// A parsed file, or the files of a program parsed into one (parse_into):
// their declarations, in source order, broken ones included; a file's
// declarations come after those of the files loaded before it (load
// order: order, below). Procedures (and broken entries, which are
// Ast_Procs) are in procs; the globals, top-level variables (Ast_Var,
// is_global set), constants (Ast_Const), structs (Ast_Struct), enums
// (Ast_Enum) and libraries (Ast_Library), in globals; the loads and imports
// (Ast_Load), in loads; the top-level runs (Ast_Run, is_top_level set), in
// runs; the top-level #ifs (Ast_If_Directive, is_top_level set, the first
// arm of each chain), in ifs. Each list is in source order on its own;
// ast_declarations merges procs and globals back by position. What a
// top-level #if's branches declare is in none of the lists until the
// loader takes the branch (ast_add_declaration).
//
// order is each file's place in load order (spec 2.13), by Position.file,
// as Source_File.order is. Empty, as parse() and parse_into leave it, each
// file is at its index: the order the files were read in. The loader sets
// it for every program it loads (walk_in_load_order), and puts every list
// in it (ast_sort_declarations): it differs from the reading order in
// Preload's place, and that of the files it reaches: Preload, file 1, read
// right after the main file, is placed first in load order with every file
// it reaches, before the main file and the files after it (spec 2.13); and
// when a #load in a taken #if branch (spec 4.9) read a file after one that
// comes later. before() follows it, in ast_declarations and ast_dump too.
//
// lost_a_file is set when a #load or an #import failed (load.h's errors),
// had no string to name a file by, wasn't at the top level, or was passed
// over by the recovery after another error (parser.h): the program lacks
// that file, so what it declares is unknown, as it is for a broken entry
// whose name was lost, and the checker doesn't report a name as unknown,
// or main as missing, because of it (checker.h). The parser sets it too
// when a block comment is never closed, which holds the rest of its file,
// the loader when a top-level #if's condition had an error (load.h, spec
// 4.9), and the parser when it gave a top-level #if up for a syntax error
// (parse_top_level_declaration), or kept one with a branch ended at an
// else, its '}' forgotten (parse_top_level_block): the program lacks what
// its branches might have declared.
//
// reaches_compiler and compiler_pos are the loader's (load.h): whether the
// program reached the Compiler module, which with no main makes it a build
// program (ast_is_build_program, spec 7.9).
//
// scopes, file_scope and preload_scope are the loader's (load.h): the
// program's scope, and each module's, in the order first reached, and which
// one each file is in, by Position.file. A tree no loader made (parse(), a
// unit test's parse_into alone) has no scopes: every file is then the
// program's, scope 0, and preload_scope is -1 (parse() sets it so; a tree
// made zeroed, as a test's can be, has no scopes all the same, which the
// stages read first). Preload's scope is scopes[1], since it's reached right
// after the main file, or the program's when the main file is its module.rig.
//
// load_failure is the loader's too (load.h): why the program couldn't be
// loaded at all, Preload not found or not read, or the project's rig.lock not
// read or not one rig reads, for the caller to say after its own prefix,
// "rig: error: " for rig and "unit-tests: error: " for the interpret mode;
// empty when it was loaded. It is in the arena.
//
// system is the system the program is built for, what the predeclared OS
// is (spec 2.5): SYSTEM_NONE, as parse() leaves it, means the host's
// (host_system), the only one rig builds for today. A test may set another,
// to check a program for either system on any host.
struct Ast_File {
    Array<Ast_Proc *> procs;
    Array<Ast *> globals;
    Array<Ast_Load *> loads;
    Array<Ast_Run *> runs;  // the top-level #runs, in source order, file by file in load order
    Array<Ast_If_Directive *> ifs;  // the #ifs written at a file's top level (not nested in a branch),
                                    // in source order, file by file in load order
    bool lost_a_file;
    bool testing;           // the program is `rig test`'s (spec 7.14): lowering keeps the #test procedures, and
                            // the instances only they reach, that `rig build` leaves out; false by default.
                            // Set by test_build.h's test_add_main, with made_main
    Ast_Proc *made_main;    // rig test's main (test_add_main), in procs but declared in no scope: the
                            // program's main (Ast_Proc.is_program_main) in place of the program's own,
                            // which is then an ordinary procedure; null otherwise
    bool test_program;      // the program is rig test's, which makes a main of its own (spec 7.4, 7.14),
                            // whether test_add_main could make it or not: the checker never asks it for a
                            // main. Set by the driver before checking; lowering doesn't read it
    bool reaches_compiler;  // the loader added the Compiler module's module.rig (by #import or #load, or as the
                            // main file or a workspace's further file)
    Position compiler_pos;  // the #import or #load that first named it; its own 1:1 when it is the main file or a
                            // further file (load.h)
    System system;          // what OS is (spec 2.5): SYSTEM_NONE means the host's (host_system)
    Array<s32> order;       // order[f]: file f's place in load order, as Source_File.order; empty: each file's index
    String load_failure;    // why the program couldn't be loaded at all (above): Preload not found or not read,
                            // or the project's rig.lock not read or not right; empty when it was
    Array<Ast_Scope> scopes;  // [0] the program's, then each module as first reached
                              // (Preload's first of them, [1]); empty for a tree no loader made
    Array<s32> file_scope;    // file_scope[f]: file f's scope; a file past its end is the program's
    s32 preload_scope;        // -1 without Preload
    // Preload's, found by the checker (checker.cpp's declare_top_level), spec
    // 7.10, 3.17, 7.2 and 3.16; all null without Preload, whose programs have
    // no context, no resizable arrays, no caller locations and no Type_Info:
    Type *context_type;        // Preload's Context struct: what context is, and push_context takes
    Ast_Var *default_context;  // Preload's global default_context: main's and a #run's, and the one a
                               // #c_call procedure pushes for itself
    Ast_Proc *runtime_init;    // Preload's __runtime_init, which sets it up: main and each #run call it first
    Ast_Proc *save_command_line;  // Preload's __save_command_line (spec 7.4, 10.5): main calls it next,
                                  // with C's argc and argv, its two hidden parameters
    Ast_Proc *runtime_error;   // Preload's __runtime_error (spec 8.1, 10.5), a #compiler procedure: each
                               // call of it is lowered as the panic a failing check ends in
    Type *resizable_array_type;  // Preload's Resizable_Array (spec 3.17): a [..]T's layout, untyped, and
                                 // its allocator field's type; null without Preload
    Ast_Proc *array_procs[BUILTIN_ARRAY_COUNT];  // Preload's __array_add ..., what each built-in calls,
                                                 // by its Array_Builtin; null without Preload
    Type *source_code_location_type;  // Preload's Source_Code_Location (spec 7.2): a call's place, what
                                      // a default #caller_location is and what a built-in procedure
                                      // passes its helper (lower_builtin_call); null without Preload
    Type *type_info_type;  // Preload's Type_Info (spec 3.16), for the *Type_Info a parameter's Any holds;
                           // null without Preload
    // The predeclared enum Operating_System (spec 2.5), OS's type: made once
    // per tree, at 0:0 in the tree's arena, by the first checker to declare
    // the predeclared names (checker.cpp's declare_predeclared), a decider's
    // or check()'s, so the constants a decider resolved with it and the
    // checker's are of one type. Null until then.
    Ast_Enum *operating_system;
    // Every instance of a generic procedure (spec 7.11), in the order the
    // checker made them: check()'s last bodies, and lowering's procedures
    // after the program's own.
    Array<Ast_Instance *> instances;
    // Every instance of a generic struct (spec 3.23), in the order the
    // checker made them: check()'s last pass lays out each it hasn't yet.
    // No later stage goes through them: lowering and the backend find each
    // through the types that use it.
    Array<Ast_Instance *> struct_instances;
    // Each "'X' is not a type" said of a constant X where a type is
    // written, in the order said (Constant_Not_A_Type): kept on the tree,
    // not the Checker, so a decider's notes (a struct a top-level #if's
    // condition lays out) wait for check() too, which withdraws the ones
    // that repeat X's own mistake, or what an earlier use of an alias says,
    // and frees the list, at its end or as a #run's exit() ends the process
    // (checker.cpp's withdraw_at_exit).
    Array<Constant_Not_A_Type> constants_not_types;
    // Each name a decider found among the imports', and each built-in type's
    // it found no declaration of, in an expression (spec 4.9), in the order
    // it looked, one use more than once maybe: a branch taken then or later
    // may change what it means, which check() looks at first
    // (checker.cpp's check_decided_names), freeing the list, and that of
    // the conditions that said an error, which may be of such a name.
    Array<Decided_Name> decided_names;
    Array<Failed_Condition> failed_conditions;
    s64 base_files;  // how many files were read when the decider was made, those outside every #if; a
                     // file numbered from here on was read by a branch's #load or #import, or by a file
                     // one of those read. 0 in a program with no top-level #if
    // Editor mode (issue #309): the program is checked for an editor, which
    // reads what every written name means once it's checked (names.h's
    // index), so the checker keeps a little more for it, after everything
    // it does for any program: a type's name written where a value goes
    // keeps the declaration it found (check_expr.cpp's check_type_value),
    // a generic's call the arguments of its baked parameters
    // (Ast_Call.baked), and each generic procedure's own body is checked
    // once more, after every instance's body, as its shadow (shadows,
    // below); and what its scopes held, and its top level, are kept once
    // it's done (kept_scopes, kept_declarations, kept, below). What the
    // program means, and every message about it, stay the same. Only an
    // editor's paths set it (rig lsp-check, bin/unit-tests --names, and the
    // unit tests of the index); rig build, rig test and rig check never do.
    // Set as the tree is made (Load_Options.editor), so the loader's
    // decider, which checks the top-level #ifs' conditions and what they
    // reach before check() does, keeps what check() would. False by
    // default.
    bool editor;
    // Set by rig lsp-check for a workspace the editor doesn't trust (issue
    // #310), after loading, before check(): no expression #run and no
    // #modify block runs. Each is still checked, with what it reaches, so
    // its own mistakes are said, but is then as one that failed, said
    // already: the #run has no value and the block gives no instance, so
    // what needs them says nothing more (check_run.cpp's has_failed_run for
    // a #run's, check_generic.cpp's modify_bindings, which gives no
    // instance, for a block's).
    // So the walk of what a #run reaches stops at another expression #run
    // it reaches, as at one that failed: what lies past it isn't said.
    // Top-level #runs never run in a check anyway, and nothing else runs
    // code while compiling, so no #library is opened either. rig build, rig
    // test and rig check never set it, but check() itself does in a program
    // whose #ifs were decided on a name that means something else now
    // (checker.cpp's check_decided_names). False by default.
    bool no_compile_time_code;
    // In editor mode, the shadow of each generic procedure that isn't
    // broken, in the order of procs (check_generic.cpp's
    // check_generic_shadows): its body checked once more, its parameters
    // bound to nothing, so the names in it that don't depend on them link
    // as anywhere else, for an editor (names.h's index). No later stage
    // goes through them; empty outside editor mode.
    Array<Ast_Instance *> shadows;
    // In editor mode, what the checker's scopes held, for an editor's
    // scopes (names.h's Name_Scope): each scope it opened, in the order
    // opened, and each declaration it made in one, in the order made, but
    // none while an instance of a generic is checked, whose code its shadow
    // stands for, and no guess a later declaration took the place of
    // (checker.cpp's push_scope, declare), the loader's decider's first.
    // Empty outside editor mode, and once check_kept_free has freed them.
    Array<Kept_Scope> kept_scopes;
    Array<Kept_Declaration> kept_declarations;
    // In editor mode, the checker's top level, kept once check() ends
    // instead of freed: a Checker holding only its predeclared names and
    // its top-level tables (check_scopes, file_names, file_imports), so an
    // editor looks a name up (check_top_level_name, quietly) and lists what
    // a file sees (check_visible_names) as the checker did. Null outside
    // editor mode; check_kept_free frees it.
    Checker *kept;
};

// Whether node e was written in parentheses, (e): they leave no node, but
// move its start to the outermost '(' (parser.cpp's parse_primary). A type
// in parentheses is no type, so (Vec2).{1} is no literal (the parser's
// parse_postfix), and an enum's name in them is no enum's, so (Mode).FREE
// is no member (check_expr.cpp's check_member). It answers for the forms a
// type takes where a value goes (spec 5.20): a name, a type value, *X, and
// a call, a generic struct's instance's form, which is at its '(' and so
// is in them when it doesn't start where its callee does, (Pair(int, int)).
bool ast_in_parentheses(Ast *e);

// Records an error about the whole of `node`, a value, a type or a
// statement, with a printf-style message: at its start, as rig prints it,
// and spanning its range, to its span_end (diag.h's diag_error_range). A
// node the checker made with no text (span_end {}) leaves the end to
// diag_fill_ends.
void ast_error(Diagnostics *d, Ast *node, const char *fmt, ...);

// How a message names declaration decl of program `file`, whose own name
// is `declared`, that `callee` reaches: declared alone for a name written
// alone and any other callee, and with the qualifier written when callee
// is a module's name, J.x, reached through named import J (spec 2.14,
// Ast_Name.module). The name is then decl's own, J.declared, when J.declared
// is decl, a public declaration of J's module, m: J.p, for m's constant
// p :: parse, is "J.parse", as a plain p is "parse". Otherwise, decl being
// another module's, p :: K.parse, or one m keeps to itself, or null, it is
// x, as written, "J.p": J.declared would name another declaration, or none.
// Made in arena a when qualified. The checker's messages and lowering's
// (which has no Checker) both name a callee by it. A written type, J.Map
// where a type goes, is named by the checker's name_as_written instead,
// from the qualifier and name its Ast_Type_Name keeps.
String ast_written_as(Ast_File *file, Arena *a, Ast *callee, Ast *decl, String declared);

// Whether the program is a build program (spec 7.9): it reaches the Compiler
// module and has no procedure called main in a file of the program's own
// scope, a broken one included (a broken main is the main of an ordinary
// program the parser gave up on). A global called main is no procedure, and
// doesn't count, nor does a module's main (spec 2.14), which is an
// ordinary procedure.
bool ast_is_build_program(Ast_File *file);

// The scope file f is in (Ast_File.file_scope): 0, the program's, for a file
// past its end and in a tree no loader made, which has no scopes.
s32 ast_scope_of(Ast_File *file, s32 f);

// Records that the program lacks what a #load in file f, a branch of an #if
// there, or its text after a block comment never closed, would have
// declared: Ast_File.lost_a_file, and its scope's (Ast_Scope.lost_a_file),
// which a tree no loader made doesn't have.
void ast_lose_file(Ast_File *file, s32 f);

// Who top-level declaration `node` is visible to (spec 2.14, Visibility):
// its #scope_*'s, a named import's for its name; VISIBILITY_EXPORT for a
// node of any other kind.
Visibility ast_visibility(Ast *node);

// The top-level names that scope `scope` of `file` makes public (visibility EXPORT, its files' alone),
// sorted, in the arena: what a README lists.
//
// They are the names of its procedures, globals, constants (type aliases among them), structs, unions,
// enums and libraries (spec 7.6) declared under #scope_export, or before any #scope_* (spec 2.14), in
// the files of that scope, the taken branches of its top-level #ifs included, each once, in byte
// order. An operator is in no scope, so it has none, nor has a broken entry, which the parser gave up
// on; nor is a named import's name among them, which is never public. The list's elements are in the
// arena too, so the caller neither frees it nor adds to it.
Array<String> ast_public_names(Ast_File *file, s32 scope, Arena *a);

// Whether position a comes before position b in the program: file by file
// in load order (Ast_File.order), then line and column.
bool ast_before(Ast_File *file, Position a, Position b);

// Adds top-level declaration `decl` to file's list for its kind: procs (Ast_Proc), loads, runs, ifs,
// else globals. parse_into does, and the loader for a taken branch's declarations.
void ast_add_declaration(Ast_File *file, Ast *decl);

// The program's declarations (every file's: parse_into), procedures (broken
// entries included) and globals together, in source order, file by file in
// load order: what the checker goes through. Loads aren't among them: the
// checker has nothing to do with them, the loader having read the files
// they name. Nor are the top-level runs, which declare no name, nor the
// top-level #ifs, whose taken branches' declarations join the lists once
// the loader decides them (ast_add_declaration). The caller frees the
// Array.
Array<Ast *> ast_declarations(Ast_File *file);

// Sorts procs, globals, loads, runs and ifs, each on its own and stably, by position: file by file in
// load order (Ast_File.order), then line and column. The loader calls it once the #ifs are decided.
void ast_sort_declarations(Ast_File *file);

// A new, zeroed node of struct T and kind `kind`, in the arena.
template<typename T>
T *ast_new(Arena *a, Ast_Kind kind, Position pos) {
    T *node = arena_new<T>(a);
    node->kind = kind;
    node->pos = pos;
    node->start = pos;
    return node;
}

// A deep copy of `node`, any node a procedure holds (the procedure itself,
// its parameters, its results' types, its body, and every statement,
// expression and type in them) or a struct does (its parameters, its
// fields, an anonymous member's struct, and every type in them), as the
// parser made it, in arena a: what a generic procedure's instance is made
// from (spec 7.11), and a generic struct's (spec 3.23), since the checker
// writes types and declarations into the tree it checks. Strings and
// positions are shared, being never written; every child node and every
// Array is new, the checker appending to some. Every field the checker
// fills is left zero (types, constants, declarations found, resolve states,
// an #if's decision, ...), so the copy starts unchecked, as the generic's
// own nodes, never checked, are. A body's block points at its copied
// procedure. A node only the top level has (an enum, a #load) is never
// in a procedure or a struct, so it's never copied; a struct is, but only
// as the node copied itself, with its anonymous members' structs. A
// generic's #modify block (spec 7.12) isn't copied either: it decides which
// instance a use makes, so it's the generic's alone, and an instance has
// none.
Ast *ast_clone(Arena *a, Ast *node);

// Calls visit(child, data) on each direct child of `node`, of any kind,
// skipping the null ones; it never recurses, so a walk over a tree
// recurses through visit. A child is a node `node` holds that the parser
// wrote: every field ast_clone copies that holds a node (written types,
// values, statements, parameters, results, fields, an anonymous member's
// struct, a for's iterator and it_index, cases, a literal's values, an
// Ast_Error's partial and declares), and the written children of the
// top-level nodes ast_clone never copies: an Ast_Enum's type_expr and
// members, and an Ast_Run's operand or, for a top-level #run { }, its
// proc. What only the checker fills is never visited (an operator's call,
// a case's it, a #run's value, ...), nor is a generic's #modify block,
// which no clone has: a walk reaches it through Ast_Proc.modify and
// Ast_Struct.modify. After checking, a child may be one the checker put in
// the parser's place (a literal's group of named values,
// place_named_values; a J.x member made a name, name_module_member; the
// members on the way to a field reached through anonymous members or using
// fields, member_chain), or one it put where the parser left none (an
// enum member written without a value gets one, a #modify block's
// one-value return its empty message, each with range {}); and a generic's
// call loses its baked arguments (check_expr.cpp's check_generic_call
// keeps only the others in args), so a walk after checking never reaches
// them as children: in editor mode it finds them in Ast_Call.baked.
//
// An if's or an #if's next arm (else if, else #if) is no child of it,
// though its else part: a chain of generated arms may be long (parse_if),
// so a walk recursing through visit would go one call deeper an arm. A
// walk follows the arms along a loop instead (ast_next_arm), as ast_clone
// does, and visits each arm's children; the last arm's else block is a
// child of it.
void ast_each_child(Ast *node, void (*visit)(Ast *child, void *data), void *data);

// The arm after `node` in an if's chain or an #if's (its else part, when
// that is an arm of its kind); null for the last arm and any other node.
Ast *ast_next_arm(Ast *node);

// The binary operator a compound assignment applies: TOKEN_PLUS for
// TOKEN_PLUS_EQUAL (x += e is x = x + e), and so on.
Token_Kind compound_operator(Token_Kind op);

// Whether a program may declare operator `op` (spec 7.13): the binary + - *
// / % & | ^ << >> == != < <= > >=, the unary - and ~, and the ten compound
// assignments, += ... >>=. Not && || !, nor indexing, a cast, '.' or an
// assignment's '='.
bool operator_can_be_declared(Token_Kind op);

// The word an operator's symbol names op by (spec 7.13, 10.7): "add" for
// +, "sub" for -, binary or unary, ... "compl" for ~, and a compound one's
// binary operator's word with "_assign" after it, "add_assign" for +=. op
// is one operator_can_be_declared takes.
const char *operator_word(Token_Kind op);

// The tree as S-expressions, one declaration per line, for tests and
// debugging:
//   (proc puts (params (s (ptr u8))) (returns s32) (foreign libc))
//   (proc main (params) (block (call puts (string "Hello, World!"))))
// A call's callee prints bare when it's a name; a name anywhere else prints
// as (name x). A broken entry prints as (broken greet), or (broken) without
// a name. In a body:
//   (var x int (int 5))   x : int = 5;      (var y _ (name x))  y := x;
//   (var w int ---)       w : int = ---;    (var z u8)          z : u8;
//   (const N (int 10))    N :: 10;          (assign += (name x) (int 2))
//   (return)  (return (name x))  (unary - (name a))  (binary * (name b) (name c))
//   (unary * (name x))  *x;    (deref (name p))  p.*;   (null)   (size_of (ptr int))  size_of(*int)
//   (type_info (ptr Vec2))  type_info(*Vec2)
//   (bool true)   (float 1.5)   (break)   (continue)   (while (name c) (block ...))
//   (if (name c) (block ...) (if (name d) (block ...) (block ...)))
//                 if c { ... } else if d { ... } else { ... }
//   (for it (int 0) (int 9) (block ...))      for 0..9 { ... }
//   (for i (int 0) (int 9) (block ...))       for i: 0..9 { ... }
//   (cast u8 (name x))  cast(u8) x;   (cast,trunc u8 (name x))  cast,trunc(u8) x;
//   (proc divmod (params ...) (returns int int) (block ...))   -> int, int
//   (return (name q) (name r))                                  return q, r;
//   (multi-var (q r) (call divmod (int 7) (int 2)))            q, r := divmod(7, 2);
//   (assign = ((name a) (name b)) (call swap (name a) (name b)))   a, b = swap(a, b);
//   (member (name p) x)   p.x;    (literal Vec2 (int 1) (int 2))   Vec2.{1, 2}
//   (literal _ (x (int 1)) (y (int 2)))   .{x = 1, y = 2}
//   (array (int 3) int)  [3]int    (view int)  []int    (index (name a) (int 1))  a[1]
//   (resizable int)  [..]int
//   (literal-array int (int 1) (int 2))   int.[1, 2]    (literal-array _ (int 1))   .[1]
//   (for it (name a) (block ...))      for a { ... }      (for x (name a) ...)  for x: a { ... }
//   (for * it (name a) (block ...))    for * a { ... }
//   (proc f (params) (no_abc) (block ...))   f :: () #no_abc { ... }
//   (proc printf (params (format (ptr u8)) ..) (returns s32) (foreign libc))
//                                            printf :: (format: *u8, ..) -> s32 #foreign libc;
//   (proc c_free (params (p (ptr void))) (foreign libc "free"))
//                                            c_free :: (p: *void) #foreign libc "free";
//   (proc cmp (params (a (ptr void))) (returns s32) (c_call) (block ...))
//                                            cmp :: (a: *void) -> s32 #c_call { ... }
//   (proc make (params (name string)) (returns Workspace) (compiler))
//                                            make :: (name: string) -> Workspace #compiler;
//   (proc sum (params (first int) (rest (.. int))) (returns int) (block ...))
//                                            sum :: (first: int, rest: ..int) -> int { ... }
//   (proc-type (params int int) (returns int))   (int, int) -> int
//   (proc-type (params int (.. int)) (returns int))   (int, ..int) -> int
//   (proc-type (params (ptr void)) (returns s32) (c_call))   (p: *void) -> s32 #c_call
//   (proc-type (params))   ()
//   (proc widen (params (v $T)) (returns T) (modify (block ...)) (block ...))
//                                            widen :: (v: $T) -> T #modify { ... } { ... }
//   (proc operator* (params (v Vec2) (s float)) (returns Vec2) (symmetric) (block ...))
//                                            operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }
// An array's count prints as written: (array (name N) int) for [N]int.
// A struct prints as (struct Vec2 (x float32) (y float32)), each field's
// type as written ((x float) for x: float), a generic one with its
// parameters first, (struct Map (params (K Type) (V Type)) (keys (resizable
// K))), and its #modify block after them, (struct Box (params (T Type))
// (modify (block ...)) (v T)). An instance of one prints as (instance Map
// string (ptr u8)), each argument as a type prints or as an expression
// does: (instance Ring int (binary + (int 4) (int 1))). An enum prints as
// (enum Small u8 (A) (B (int 5))), its integer type as written or _ for
// none, each member with its value when it has one (a written one, or the
// number the checker gave it); an enum_flags as (enum_flags Look _
// (VISIBLE) ...). A member without its enum, .FREE, prints as (dot FREE).
// #run e prints as (run (call f)) for #run f(), in an expression, a
// statement or at the top level alike; a top-level #run { ... } as
// (run (block ...)).
// #if prints as if does, a chain nesting to the right, in a body and at
// the top level alike, a top-level branch's block holding its declarations:
//   (#if (name c) (block ...) (#if (name d) (block ...) (block ...)))
//                 #if c { ... } else #if d { ... } else { ... }
// defer prints as (defer (call free (name p))) for defer free(p);, and as
// (defer (block ...)) for defer { ... }.
// A spread prints as (spread E): (call sum (int 0) (spread (name values)))
// for sum(0, ..values).
// A type name that declares a type parameter prints with its '$':
// (proc max (params (a $T) (b T)) (returns T) ...), (items (view $T)).
// A type where a value goes prints as (type T), T as a type prints:
// (type (view int)) for []int, (type (proc-type (params int) (returns
// int))) for #type (int) -> int.
// Globals print as locals do, (var counter int) and (const LIMIT (int 100)),
// a load as (load "world/map.rig"), an import as (import "Basic") or
// (import J "json"), a library as (library raylib "lib/raylib"), (library
// fast "lib/fast" dynamic), (system_library opengl "opengl32") or
// (system_framework cocoa "Cocoa"), and a
// top-level run and #if as above, each on a line of its own among the
// procedures, in source order. On a loaded tree the declarations of the
// branches the loader took are in the lists too (ast_add_declaration), so
// they print twice: in their #if's block and each on a line of its own.
String ast_dump(Arena *a, Ast_File *file);
String ast_dump_node(Arena *a, Ast *node);
