// check.h: what the checker's four files share. checker.cpp checks
// declarations and statements and keeps the scopes; check_expr.cpp checks
// expressions: their types, the constants it folds, and the implicit
// conversions; check_run.cpp checks #run and walks what it reaches;
// check_generic.cpp makes generic procedures' instances, and generic
// structs' (checker.h has the rules).

#pragma once

#include "checker.h"
#include "run.h"

// A #modify block's check or run under way (spec 7.12, check_generic.cpp's
// check_modify and modify_bindings), on the stack while it lasts: whose it
// is, the use that asked for it, with that use's chain, and how many
// declarations were under way then. A declaration under way that the
// block's code, or a type given to it, reaches again, one of those, is one
// that use is in: the circle runs through the use (checker.cpp's
// say_circle), which is said once, however many of them it reaches.
struct Modify_Check {
    String name;          // its generic's
    Position at;          // the use that asked for the check or the run
    String context;       // the use's chain (Diagnostics.context)
    s64 resolving;        // c->resolving.count when it started
    Modify_Check *outer;  // the check or run under way around it, if any
    bool said;            // say_circle has said the use: a circle through it
};

// A scope of the program (spec 2.14, Ast_Scope), the program's or a
// module's, as the checker knows it: the top-level names its files declare
// for the whole scope, and the scopes its #imports make visible to all of
// them. Its files' #scope_file names are each file's own
// (Checker.file_names).
struct Check_Scope {
    Table<Ast *> names;    // its own names, public and #scope_module, visible in all its files: each
                           // procedure, global variable, top-level constant, struct and enum (Ast_Proc,
                           // Ast_Var, Ast_Const, Ast_Struct, Ast_Enum) its files declare, by name, and
                           // each named import's name (its Ast_Load), never public (public_name)
    Array<s32> imports;    // the scopes its plain, scope-wide #imports import, each once, in the order
                           // met; never itself, and never a named import's (J :: #import "json";),
                           // whose J is one of `names` (spec 2.14)
    s64 file_only;         // how many #scope_file names its files hold (Checker.file_names): with none,
                           // a name of the scope's meets none of them, and no file is looked in
};

// A struct, a union or a tagged union taken or returned by a foreign or
// #c_call procedure, or a #c_call procedure type, whose size check_c_part
// couldn't know when it met it: named in a #c_call type before its layout
// was worked out (`g: (e: E) #c_call;` before E's turn). It's sized once it
// is (check_c_sizes).
struct Unsized_C_Part {
    Type *type;
    Position at;      // its written type
    const char *who;  // "a foreign procedure", "a #c_call procedure"
    bool result;      // returned, not taken
};

// A local a body's failed #if's branch declares, or a broken statement may
// have, which is declared nowhere (Checker.lost_a_local, lost_names): in
// each instance of a generic, it may hide a name its shadow found further
// out (checker.cpp's shadow_unsure).
struct Lost_Name {
    String name;  // its name; empty for any name, after a statement that might have declared any
                  // (Ast_Error.might_declare)
    s64 scope;    // the scope (an index of Checker.scopes) it would be declared in
};

// Where a declaration a top-level #if gives is, in the order
// check_in_a_branch looks: among the procedures, the globals or the loads
// that joined the top level since the decider's base, or written in a branch.
enum Branch_Name_Place {
    BRANCH_NAME_PROC,
    BRANCH_NAME_GLOBAL,
    BRANCH_NAME_LOAD,
    BRANCH_NAME_WRITTEN,
    BRANCH_NAME_PLACE_COUNT,
};

// A declaration of a name, and the index in Branch_Names.declarations of
// the next one of the same name and place, -1 after the last.
struct Branch_Declaration {
    Ast *decl;
    s32 next;
};

// The first and the last declaration of a name in one place.
struct Branch_Declarations {
    s32 first;
    s32 last;
};

// A decider's index of the names the top-level #ifs declare, so a name a
// condition misses isn't looked for in every branch of every #if each time.
// It's empty until the first such name, and brought up to date before each
// look (index_branches), as a taken branch may have added declarations or
// loaded files with more #ifs since: the tree's lists only grow until the
// last #if is decided, and are sorted only then (load.cpp's
// ast_sort_declarations). The keys are the names in the tree, which outlives
// the index.
struct Branch_Names {
    Table<Branch_Declarations> places[BRANCH_NAME_PLACE_COUNT];
    Array<Branch_Declaration> declarations;
    s64 procs;    // how many of file->procs, file->globals, file->loads and
    s64 globals;  // file->ifs were looked through: the first three start at
    s64 loads;    // the base's counts, as its declarations are in no branch
    s64 ifs;
};

// A use whose name two imports have (Checker.ambiguous), looked up again in
// an instance of the generic it's in: said once, by the generic's own check
// or, a built-in type's name, which that check never looks up, in the first
// instance that did, it's this one's mistake too.
struct Ambiguous_Again {
    Position at;
    String instance;  // the instance's chain, as Diagnostic.context
};

struct Checker {
    Arena *arena;
    Diagnostics *diag;
    Compile_Time *world;         // where expression #runs and #modify blocks run (run.h): check()'s
                                 // caller's, or one of check()'s own
    // The top level, scope by scope (spec 2.14, 4.6; checker.cpp's
    // declare_top_level fills them, check_top_level_name looks in them).
    Table<Ast *> predeclared;           // the predeclared names, which no scope can take (checker.cpp's
                                        // declare_predeclared): the enum Operating_System, an Ast_Enum,
                                        // the constant OS (spec 2.5), an Ast_Const, and the resizable
                                        // arrays' procedures (spec 3.17), each an Ast_Builtin
    Array<Check_Scope> check_scopes;    // by Ast_File.scopes index; one, the program's, for a tree no
                                        // loader made. A decider's may have fewer than the tree, a branch
                                        // having imported a module after it was made: one it lacks
                                        // declares nothing a condition may use, but its imports do
                                        // (joined_scopes)
    Array<Table<Ast *>> file_names;     // by file (Position.file): its #scope_file names; a file past
                                        // its end has none here, but one a decider's branch read may
                                        // have some, and file-only imports, in joined_files
    Array<Array<s32>> file_imports;     // by file: the scopes its file-only #imports (after #scope_file)
                                        // import, each once, never its own; a file past its end has none
    s64 top_level_names;                // how many names those tables hold together: how long a chain of
                                        // aliases may be before it goes round a circle (may_be_alias,
                                        // type_by_name, follow_alias)
    Table<bool> ambiguous;              // the uses an ambiguity was said at (check_top_level_name), by
                                        // their positions' bytes: each said once, and the use then means
                                        // nothing, with nothing more said (check_said_ambiguous)
    Array<Ambiguous_Again> ambiguous_again;  // those uses met again in a generic's instance, in the
                                             // order met (say_ambiguous), for holds_own_mistake
    Array<Table<Ast *>> scopes;  // the blocks being checked, innermost last: the names
                                 // declared in each so far (Ast_Var, Ast_Const, Ast_Param); only the
                                 // innermost body's, a body checked on demand and a declaration
                                 // worked out where it's needed setting the outer ones aside
                                 // (checker.cpp's check_body, leave_scopes)
    Array<Ast *> scope_owners;   // beside scopes, each scope's owner: the node whose scope it is
                                 // (Kept_Scope), for an editor's scopes (checker.cpp's push_scope); set
                                 // aside with them
    Ast_Proc *proc;              // the procedure whose body is being checked
    // The using parameters (spec 3.21) of the procedure whose body or
    // default values are being checked, in order, each of a type using
    // takes; set aside with the scopes (checker.cpp's leave_scopes).
    Array<Ast_Param *> using_params;
    Array<Ast *> loops;          // the loops around the statement being checked, innermost
                                 // last (Ast_While, Ast_For): what break and continue act on
    Ast_Defer *deferring;        // the innermost defer whose statement is being checked (spec 6.12);
                                 // null outside deferred code. A body checked on demand sets it
                                 // aside (check_body)
    s64 defer_loops;             // c->loops.count at `deferring`: a break or continue whose loop is
                                 // among the first defer_loops would leave the deferred statement
    Array<Ast *> resolving;      // the globals, constants, structs' layouts, enums' values, late
                                 // fields' types, signatures and bodies under way, each needed by the
                                 // one before it (resolve_global, resolve_struct, resolve_enum,
                                 // make_late_field, resolve_signature, check_body: a body by its
                                 // Ast_Block): a circle is the end of this list
    s32 levels;                  // where a declaration worked out now starts (MAX_DEPTH): a level
                                 // below the levels of the type or value that needs it, 0 in a
                                 // declaration's own turn (checker.cpp's open_declaration)
    Array<Ast *> too_deep;       // the declarations found nested too deeply so far, each said once
    Array<Ast_Enum *> indexed;   // the enums whose member_index this checker made, freed with it
    bool lost_a_file;            // a #load failed, a top-level #if's condition did, or a block
                                 // comment is never closed (Ast_File.lost_a_file): a name declared
                                 // nowhere may be the missing file's, so it isn't reported as
                                 // unknown, nor main as missing
    bool refused_compiler;       // a #compiler procedure of a module named Compiler that isn't rig's,
                                 // a project's, was refused (spec 7.9, check_refuse_compiler): the
                                 // program meant to be a build program, so main isn't reported as
                                 // missing; one refused in any other scope doesn't count
    bool lost_a_local;           // a body's #if whose condition failed, in the body being checked:
                                 // neither branch's locals are declared, so from there on a name
                                 // declared nowhere may be one of them, and isn't reported as
                                 // unknown (checker.cpp's check_if_directive); or a statement that
                                 // failed to parse and might have declared any name, an #if's, one
                                 // whose keyword, an #if maybe, is missing, or a declaration with no
                                 // name (Ast_Error.might_declare), the same; or a using parameter, or
                                 // a using field its struct holds, whose type is unknown, which may
                                 // have a field of any name (add_using_params, check_find_using); set
                                 // aside with the scopes (leave_scopes)
    Array<Lost_Name> lost_names;  // the locals lost so, each kept until its scope closes, innermost
                                  // last (checker.cpp's lose_a_local, pop_scope): a name found in a
                                  // scope outside one's may be hidden by it (shadow_unsure); set aside
                                  // with the scopes too
    Ast_Proc *default_of;       // the procedure whose default values are being checked (spec 7.2): its
                                 // parameters are refused there; null elsewhere. Set aside with the
                                 // scopes (checker.cpp's check_defaults, leave_scopes)
    s32 filled_depth;            // the deepest defaults_depth of the procedures whose default values the
                                 // calls in the default being checked fill in (check_call); set aside
                                 // too
    bool needs_context;          // the default value being checked needs a context, so far: it uses
                                 // context, calls a procedure that takes one, or leaves out a default
                                 // that needs one (check_call, check_expr.cpp's check_context; read by
                                 // check_defaults); set aside too
    bool in_code;                // code that runs is being checked, a body or a #run's operand, where
                                 // context is (spec 7.10); set aside with the scopes, so a declaration
                                 // worked out inside a body isn't code
    bool contextless;            // a #c_call procedure's body is being checked (not main's), outside its
                                 // push_contexts and what's worked out while compiling (checker.cpp's
                                 // check_const): C called it with no context (spec 7.6, 7.10); set
                                 // aside with the scopes too
    Ast_File *file;              // the program being checked
    bool deciding;               // a decider (check_decider_new): it checks the top-level #ifs'
                                 // conditions only, knowing the base's names and the named imports of
                                 // its modules in the files the branches read (name_since_the_base),
                                 // and refuses any #run they reach (check_run) and any other name a
                                 // top-level #if's branch declares (check_in_a_branch)
    Branch_Names branch_names;   // a decider's: the names the branches declare (check_in_a_branch)
    // A decider's too, brought up to date with branch_names: what joined the
    // top level since the base, through the branches taken, by scope and, the
    // #scope_file names and imports, by file. Apart from check_scopes, as only
    // the conditions in the files the branches read see any of it
    // (checker.cpp's name_since_the_base). An #import written in a branch
    // isn't among the imports. A file's Check_Scope holds its #scope_file
    // names and imports alone, and file_only is counted in neither list.
    Array<Check_Scope> joined_scopes;  // by Ast_File.scopes index
    Array<Check_Scope> joined_files;   // by file (Position.file)
    Array<s64> withdrawn_messages;  // the messages, by index, check()'s end withdraws: what a condition said
                                    // of a name that means something else now, or the second message of an
                                    // ambiguity looked up again (check_decided_names)
    s64 kept_messages;           // how many messages, from the first, check()'s end keeps, when a name a
                                 // decider read means something else now (check_decided_names); 0: all
    Type *type_info_type;        // Preload's Type_Info (spec 3.16): what type_info(T) points at; null
                                 // without Preload (checker.cpp's declare_top_level finds both)
    Type *any_type;              // Preload's Any (spec 3.16): what every value converts to; null
                                 // without Preload
    Ast_Instance *instance;      // the instance of a generic procedure whose signature, defaults or body
                                 // is being checked (spec 7.11), or of a generic struct whose fields are
                                 // being laid out (spec 3.23): its bindings are found after the scopes
                                 // and the using parameters, before the top level (instance_binding);
                                 // null elsewhere. Set aside with the scopes (checker.cpp's leave_scopes),
                                 // so a declaration worked out inside an instance doesn't see its T.
                                 // Changed only by enter_instance, which gives the errors recorded
                                 // meanwhile its chain (Diagnostics.context), but a generic's body
                                 // walk's, which have none (check_generic_names)
    Ast_Modify *modify;          // the #modify whose block is being checked (spec 7.12): where a written
                                 // type is a value of type Type, and the block's own rules hold; null
                                 // elsewhere. Set by check_body for the block's own body only, and set
                                 // aside with the scopes (checker.cpp's leave_scopes), so a procedure the
                                 // block calls, or a declaration worked out inside it, is checked with it
                                 // null; and by check_run, so a #run's operand in the block is too
    Modify_Check *modify_check;  // the innermost #modify block's check or run under way
                                 // (check_generic.cpp's check_modify and modify_bindings), each around
                                 // it its `outer`; null for none
    Array<Ast_Proc *> operators[TOKEN_KIND_COUNT];  // the operators declared (spec 7.13), by token, in
                                                    // declaration order (checker.cpp's declare_top_level),
                                                    // which no scope has; never an instance
    Table<bool> operator_symbols;               // the symbols given to them and their instances so far, each
                                                // after its scope's number (checker.cpp's operator_symbol)
    bool operators_compared[TOKEN_KIND_COUNT];  // the tokens whose operators were compared for the ones
                                                // declared twice (checker.cpp's check_operator_duplicates)
    bool operators_broken[TOKEN_KIND_COUNT];    // the tokens an operator's declaration the parser gave up
                                                // on was for (Ast_Proc.op, checker.cpp's declare_top_level):
                                                // a use of one that nothing matches says nothing more
    Array<Unsized_C_Part> unsized_c_parts;  // the C parts not sized yet (check_c_part, check_c_sizes)
    bool shadowing;              // in editor mode, the generics' shadows are being checked
                                 // (check_generic.cpp's check_generic_shadows): no instance or struct
                                 // instance is made, no #modify block or #run runs (check_instance,
                                 // check_struct_instance, check_run.cpp's check_run), and what's said is
                                 // withdrawn after
    s32 undecided;               // in a generic's shadow, how many branches of #ifs it couldn't decide
                                 // (an #if on T) are being checked, one inside another: their scopes
                                 // and what's declared in them aren't kept (checker.cpp's
                                 // check_undecided_branches)
};

// A type or constant parameter of a generic procedure (spec 7.11), $T or
// $N: int, while a call of it is matched against its arguments
// (check_generic.cpp's check_instance); or of a generic struct (spec 3.23),
// K: Type or N: int, while a written instance's arguments are bound to it
// (check_struct_instance).
struct Generic_Binding {
    String name;
    Position declared;  // its '$'; a struct's parameter's name
    bool is_type;       // a type parameter, $T; a constant one, $N: int, isn't
    Type *type;         // is_type: what it's bound to, null until then; otherwise the constant's type,
                        // $N: int's, or that of the struct parameter an instance's argument declares
                        // it at, Ring($T, $N)'s N (null when the struct's own check refused it)
    Ast *value;         // a constant one's value, null until bound: its argument, converted, or the
                        // constant an instance's argument binds it to (match_type)
    Ast_Param *param;   // the parameter its name or its type is from: its own, $T: Type or T: Type; that
                        // of the struct, Ring($T, $N)'s N; null for a $T in any other type
};

// One run of a #modify block (spec 7.12), for one set of bindings given:
// the block's cache (Ast_Modify.runs).
struct Modify_Run {
    Array<Ast *> given;             // the bindings given, as make_bindings made them, compared by
                                    // same_bindings
    bool running;                   // it's running: a use that finds it so is the block's own
    bool ran;                       // it ran to its return; false while it runs, and after a failure,
                                    // said once
    bool accepted;                  // its bool
    String message;                 // its string, in the checker's arena; empty for none
    Array<Generic_Binding> result;  // the bindings it left, when accepted
};

// checker.cpp

// Where check_lookup found a name among the fields the using parameters
// reach (spec 3.21): check_find_using's result, kept so the walk runs once
// per use.
struct Using_Name {
    s32 found;         // 0: not there; 1: one place; 2: ambiguous; -1: a circle or a layout
                       // found wrong, said
    s32 root;          // the first path's parameter, an index into Checker.using_params
    s32 other_root;    // the second's
    Array<s32> path;   // the first path's field indices from its parameter's struct down
    Array<s32> other;  // the second's
};

// The declaration `name` means where the checker is, for a use at `at`
// (spec 4.7, 2.14): the innermost block's that declares it, else a field of
// a using parameter's struct (Checker.using_params, spec 3.21): the
// parameter is returned, and the walk that found the field left in *through
// (found not 0), for the caller to work out the field from
// (check_expr.cpp's check_using_name, which frees its paths); else the
// binding of the instance being checked; else the top level's that at's
// file sees (check_top_level_name: a procedure, a global, a constant, a
// struct, an enum or a named import's Ast_Load); null when there's none, or
// when two imports have it (said there, once per use), or, in a generic's
// shadow, when something nearer the shadow can't see may have it
// (checker.cpp's shadow_unsure). For all but a using parameter's field, a
// block's, the top level's or none, *through's found is 0 and it holds
// nothing to free. A global or constant found at the top
// level is checked first if it hasn't been yet (resolve_global), so its
// type and value are known, whatever the order of the declarations. through
// may be null, for a caller that only asks whether the name is a type's, an
// enum's or a procedure's.
Ast *check_lookup(Checker *c, String name, Position at, Using_Name *through);

// The top-level declaration `name` means for a use at `at`, no block, using
// parameter or instance around it (spec 4.7, 2.14), in this order: a
// predeclared name; the #scope_file names of at's file, then its scope's
// own names, public and #scope_module; the public names of the scopes the
// file's file-only #imports and its scope's #imports import, together;
// then Preload's public names. A broken declaration's name that is only a
// guess (Ast_Proc.is_guess) is the answer only when none of those imports
// has another declaration of it. Null when none has it, and when two of
// those imports have different declarations of it: that's said at `at`,
// once ("'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C);
// import one by name, as in R :: #import "raylib";", the first two in
// load order), and the use means neither, with nothing more said
// (check_said_ambiguous). Only looked up: nothing is worked out. Quiet,
// nothing is said, and the first of the two is returned: whether the name
// is declared at all (checker.cpp's visible). The top level an editor's
// check kept (Ast_File.kept) is looked in quietly: it has no Diagnostics to
// say anything in. What a decider finds among the imports' names is noted
// (Ast_File.decided_names), for check() to look up again. For a use in a
// file a top-level #if's branch read, a decider looks last in what such
// files' #imports show (checker.cpp's name_since_the_base).
Ast *check_top_level_name(Checker *c, String name, Position at, bool quiet = false);

// Into *out, every top-level declaration a use in file `file` sees, each
// once, as check_top_level_name looks (spec 2.14), from `kept`, the top
// level an editor's check kept (Ast_File.kept): the file's #scope_file
// names; its scope's own names, public and #scope_module, a named import's
// name among them; the public names of the scopes the file's and its
// scope's #imports import; and Preload's public names. A name a nearer of
// those declares hides the farther ones' (a scope's own f, an import's f),
// as it does for a lookup, but two imports' of one name are both there, a
// lookup of it ambiguous, and a guess is there only when a lookup finds it.
// The predeclared names are left out: they have no place in the program. In
// no order.
void check_visible_names(Checker *kept, s32 file, Array<Ast *> *out);

// Frees what an editor's check kept in `file` (Ast_File.kept,
// kept_scopes, kept_declarations); nothing outside editor mode, and
// nothing a second time.
void check_kept_free(Ast_File *file);

// The scope of file `file` (Ast_File.file_scope, ast_scope_of): 0, the
// program's, for a file past its end and in a tree no loader made.
s32 check_scope_of(Checker *c, s32 file);

// Whether scope `scope` lacks declarations of its own (Ast_Scope.
// lost_a_file): a file its #load failed to load, the branches of an #if
// that failed, or what a block comment never closed holds. In a tree no
// loader made, whether the program does.
bool lost_declarations(Checker *c, s32 scope);

// Says "#compiler is only for the modules that ship with rig", at `at`, a
// #compiler written outside rig's own modules (spec 7.9), and notes in
// Checker.refused_compiler when its file is of a scope named Compiler, a
// project's module of rig's Compiler's name.
void check_refuse_compiler(Checker *c, Position at);

// Named imports (spec 2.14): J :: #import "json"; declares J, an Ast_Load
// that check_lookup and check_top_level_name find as they find any name,
// which is no value and no type; json's public names are reached through
// it alone, J.x.

// The declaration `name` means as J.x, `module` the named import J: its
// module's public one (no #scope_module or #scope_file one, nor a named
// import's name, never passed on), a global or a constant worked out first
// as check_lookup works out what it finds, or, `as_type`, only a constant
// that may be an alias, as a written type's name is (checker.cpp's
// find_name); an alias found in its constant's place. Null when it has
// none, or the import failed (Ast_Load.imports -1). Nothing said.
Ast *check_module_name(Checker *c, Ast_Load *module, String name, bool as_type);

// The top-level declaration written type `written`'s name, an
// AST_TYPE_NAME's or an AST_TYPE_INSTANCE's, means, as check_top_level_name
// finds it, nothing worked out: for a qualified one, J.Value
// (Ast_Type.qualifier), J's module's public one, J looked up so too; null
// when J names no named import. For the places that read a signature's
// written types by name at the top level, whose blocks are set aside.
Ast *check_written_top_level(Checker *c, Ast_Type *written);

// "'x' isn't one of json's public names", at `at`, a use of J.x whose
// module, `module`'s, has no public x (check_module_name), followed by what
// hides one it has: "; it's #scope_module, at PATH:L:C", "; it's
// #scope_file, at PATH:L:C" (its first in load order) or "; it's a named
// import, at PATH:L:C". Nothing for a failed import, said already, nor for
// a name nothing hides in a module that lacks declarations of its own,
// which may be one of those (lost_declarations). In a decider, a public
// name that one of the module's own #ifs declares is told as
// check_in_a_branch tells it instead.
void report_not_public(Checker *c, Ast_Load *module, String name, Position at);

// "'J' is a module, not a value; name one of its declarations, as in
// J.name", at `at`, named import `module`'s name where a value goes, or
// "not a type" where a type goes (`as_type`); the example names `member`,
// the member that followed J, when one did, (J).x, else "name".
void report_module_as_value(Checker *c, Ast_Load *module, Position at, String member, bool as_type);

// "'raylib' is a library; it's named only after #foreign, as in InitWindow
// :: () #foreign raylib;", at `at`, library `library`'s name where a value
// or a type goes (spec 7.6): a library is neither, and only #foreign names
// it. Reached through named import `qualifier`, R.raylib, it's named so,
// and #foreign, which takes a plain name, can't name it that way: "'R.raylib'
// is a library; #foreign names a module's library only through a plain
// #import, as in InitWindow :: () #foreign raylib;".
void report_library_named(Checker *c, Ast_Library *library, Position at, String qualifier);

// Declaration name `name` as a use wrote it, for a message: J.count when the
// use reached it through named import `qualifier`, J (spec 2.14), so a
// module's declaration is named as the program can write it, never read as
// one of the program's own; the name alone when `qualifier` is empty. For
// a written type's name (Ast_Type_Name); a callee, which may be an alias
// of another declaration, is named by ast_written_as instead.
String name_as_written(Checker *c, String qualifier, String name);

// Whether a use at `at` found its name in two imports, said there
// (check_top_level_name): it means nothing, and the callers that would say
// it's unknown say nothing more.
bool check_said_ambiguous(Checker *c, Position at);

// The type a written type means, or null after reporting an unknown name,
// or void anywhere but behind a pointer ("'void' is only a pointer's
// target, as in *void").
Type *resolve_type(Checker *c, Ast_Type *written);

// resolve_type, but void itself is a type too: for size_of, which says
// what's wrong with it, and type_info, which describes it (what a *void
// points at).
Type *resolve_type_or_void(Checker *c, Ast_Type *written);

// resolve_type for a type written where a value goes (spec 5.20), which
// needs only its Type *, not its layout: a struct named right there is
// taken as a pointer's target is, so `Node == Node` may be in Node's own
// array count. An array's elements are laid out still, its Type holding
// its size. void is refused as resolve_type refuses it.
Type *resolve_type_value(Checker *c, Ast_Type *written);

// "only a foreign procedure can take C's '..'; a Rig procedure takes more
// arguments as '..T', as in (values: ..int)", at the '..' of Rig procedure
// proc, a generic one's too (check_generic_signature).
void refuse_c_dots(Checker *c, Ast_Proc *proc);

// Says where procedure proc's default values can't go (spec 7.2; why, at
// its definition): one before a '..' parameter or on it, and a parameter with
// none after one that has one or after the '..' parameter. A parameter
// marked in `settled` (null for none) has its default and its place said
// already, a generic's '$' ones and those with a default whose type declares
// a '$T' (check_generic_signature): its default counts as none, and nothing
// is said of it. The index of the first parameter whose default is to be
// checked.
s64 check_default_places(Checker *c, Ast_Proc *proc, const bool *settled);

// Makes sure the type of field `index` of struct t is known: a late field's
// (one holding a pointer or a view, checker.cpp's lay_out) is made here if
// it isn't yet, as a literal or a field access in a global's value or an
// array's count, checked in the pass before every layout is done, needs it
// before resolve_late_fields gets to it. Anything else's already is. False
// when it can't be made yet, t's layout still under way in a body one of
// its counts runs: its type is null then, but no error.
bool check_late_field(Checker *c, Type *t, s32 index);

// The parts c->unsized_c_parts holds whose layouts are known now, and with
// `finish`, every one, each laid out first (check_layout): those of size 0,
// or holding a struct or union of size 0 (Type.empty_inside), refused, as
// check_c_part refuses one it can size (C has no way to pass one), and all
// of them dropped from the list. False when one was refused. check()
// finishes them, once every struct is laid out; a #run and a #modify
// block, which may call C while the program is checked, ask first for
// those they may meet, so that no such one reaches lowering (c_abi.h). One
// whose size a mistake hides isn't refused, and is kept from it as c_abi.h
// says.
bool check_c_sizes(Checker *c, bool finish);

// Makes sure struct t's layout is worked out before its fields are looked
// at: a global's value may reach a struct through a pointer before its turn
// in source order (checker.cpp's lay_out). False when t has no fields to
// look at, its layout found wrong (a circle, too big, a tagged union's tag
// too small: reported) or not worked out yet (nested too deeply:
// reported).
bool check_layout(Checker *c, Type *t);

// Whether t's size, an array's elements' too, is known (Type.size_unknown).
// A struct must be laid out by then (check_layout): one that isn't counts
// as known. When it isn't known, the mistake that hides it is said, so what
// needs the size says nothing. An enum's, in the type after its keyword, is
// looked for here, and said, if it wasn't yet, as an enum has its Type
// before that's looked at (declare_top_level): one over an alias has int's
// size, alignment and sign until then, or until a type that holds it by
// value is resolved, so while checking, ask here before reading them of one
// that may only have been named behind a pointer. Only where compile-time
// code a field's type needs never ran, as in a check that runs none, is
// there no mistake, and nothing said: a #run in a count or in an instance's
// argument, or a generic struct's #modify block.
bool check_size_known(Checker *c, Type *t);

// check_layout, for the code a #run reaches (check_run.cpp's walk), which
// needs every struct whole: one whose layout is still under way, a #run in
// one of its counts reaching code that holds it, is a circle, "'S' is
// defined in terms of itself", at the struct, once (one in a circle already
// says nothing more), and it and everything needed since are marked, as
// resolve_struct marks them: false.
bool check_finished_layout(Checker *c, Type *t);

// Whether member `name`, not found in struct t, is a field of an anonymous
// member of t still being laid out (spec 3.19), reached in one of that
// member's counts: a circle, "'S' is defined in terms of itself", at t's
// declaration, said and marked as check_finished_layout says and marks
// one: true. False when it isn't, and t has no such member.
bool check_member_under_way(Checker *c, Type *t, String name);

// Makes sure procedure proc's signature is checked, its parameters' and
// results' types known, before a call is checked against it: a call in a
// global's value may come before its turn in source order (checker.cpp's
// resolve_signature). True when it's known; false when it's in a circle
// with the call (reported) or nested too deeply to check there (reported),
// the call then having no type. A broken entry's is never checked: true.
bool check_proc_signature(Checker *c, Ast_Proc *proc);

// Makes sure operator proc's parameters' types are known (spec 7.13), for
// a use choosing among the declarations and for check_operator_duplicates:
// an operator's that isn't generic checked ahead of the rest of its
// signature, its results' types left for check_proc_signature, so a use
// lays out a result's type only for a declaration that may be chosen
// (Ast_Proc.params_checked); a generic's whole signature, which lays
// nothing out. True and false as check_proc_signature's: a circle through
// its parameters' types is its signature's, said once, naming it by its
// types as written.
bool check_operator_params(Checker *c, Ast_Proc *proc);

// The index of proc's '..T' parameter (spec 7.2), its one at most (the
// parser makes sure), or -1 when it has none.
s64 variadic_index(Ast_Proc *proc);

// Whether proc has parameters after its '..T' one (issue #197), which take
// only their default values.
bool has_params_after_dots(Ast_Proc *proc);

// The body of procedure proc, needed by the #run at `at`: checked now if it
// isn't yet (checker.cpp's check_body). A body found under way is a circle:
// "'f' is defined in terms of itself" at `at`, or a use of a generic in its
// own #modify (say_circle), once (a body already in one, RESOLVE_CYCLE,
// says nothing more), and mark_circle from the body's entry.
// True when the body is done and neither it nor the signature had errors; a
// foreign or #compiler procedure has no body (its signature's errors
// count); a broken one is false, and so is one nested too deeply to check
// here (said).
bool check_reached_body(Checker *c, Ast_Proc *proc, Position at);

// In deciding mode, for a name found nowhere: whether it's declared in a
// top-level #if read so far, in any branch of one, taken or not, decided or
// not, at any depth, or among the declarations that joined the top level
// through a taken branch since the base: the files a taken branch has
// loaded so far (spec 4.9), a declaration a use at `at` would see (spec
// 2.14). If so, "'NAME' is declared in a top-level #if, so it can't decide
// another top-level #if" at `at`, missing file or not (the name is known to
// be declared), and true. A name in a file not read yet is neither, and
// stays unknown. The names are looked up in the decider's index
// (Branch_Names). The callers, which report a name declared nowhere, ask
// this first (but for a built-in type's name written alone, which means the
// built-in type). With a module's scope, `module`, it's the name in C.x, a
// module's name (spec 2.14), and only that module's public names count.
bool check_in_a_branch(Checker *c, String name, Position at, s32 module = -1);

// The members' values of enum type t (spec 3.18), worked out now if they
// aren't yet (checker.cpp's resolve_enum): true once they are, each member
// then known (Ast_Const.is_constant, of the enum's integer type) or not
// (no type: its mistake said); false when they can't be, the enum in a
// circle or nested too deeply, said already. Mode.FREE, a .FREE meeting
// the enum and a #run's walk call it.
bool check_enum_values(Checker *c, Type *t);

// The index of member `name` of enum `e` (its first of that name), or -1,
// found in the enum's table (Ast_Enum.member_index).
s32 enum_member_index(Checker *c, Ast_Enum *e, String name);

// [count]element (type_array_of), or null after "'[N]T' is too big", at
// `at` and spanning to `end` (a literal's whole range; {} for the token at
// `at`, diag_error_range): larger than any type may be (TYPE_MAX_SIZE), its
// count read as unsigned. For a written [N]T and for a literal's array.
Type *check_array_type(Checker *c, Type *element, u64 count, Position at, Position end);

// Operators (spec 7.13), checker.cpp's: what a declaration may be, and its
// name and symbol.

// Whether type t is one an operator may be declared for: a struct, a union,
// a tagged union or an enum, enum_flags included, an instance of a generic
// struct too. Null is none.
bool type_takes_operators(Type *t);

// Whether the built-in operator `op` takes operands of types left and
// right (right null for ~ and the unary -; for a compound assignment, left
// is the target's type, not a pointer), which an operator can't replace
// (spec 3.18): an enum's two values, of one type, under a comparison, or
// one and a member without its enum (.NAME) under == and !=; a flags
// value under a comparison, | & or ^ with one of its own type, the constant
// 0 or a .NAME (not under a comparison but == and !=); ~ of a flags value;
// and |= &= ^= of a flags target with a value of its type, 0 or a .NAME.
// `zero`: the operand that isn't the flags value is the constant 0, which
// its type alone can't tell from 1 (type_untyped_int either way); false for
// a declaration's parameter types, which are never constants.
bool builtin_operator_takes(Token_Kind op, Type *left, Type *right, bool zero);

// An operator's declaration's own rules (spec 7.13, checker.h), in
// resolve_signature once its signature's check is done, for a declaration,
// never an instance: each mistake said, at its 'operator' keyword unless
// it has a place of its own. Whether it followed them: false after its own
// mistake, a rule's or, a generic's, its signature's, which makes
// resolve_signature refuse it (Ast_Proc.refused), so no use chooses it.
// Then, once its parameters' types are known, its name, operator+(Vec2,
// Vec2) (operator_name), its symbol (operator_symbol) and its debug name
// (operator_debug_name).
bool check_operator_declaration(Checker *c, Ast_Proc *proc);

// Operator op declared twice (spec 7.13), "'operator+(Vec2, Vec2)' is
// already declared at PATH:L:C", or one a #symmetric one already serves,
// said at the later, which is refused (Ast_Proc.refused, and had_errors):
// no use chooses it. It is said with no instance chain, whichever use
// compares first. Two declarations are compared only when their
// parameters' types as written may be one (checker.cpp's
// may_be_declared_twice), their parameters' types checked first
// (check_operator_params), and their whole signatures once those are found
// one; so a pair that can't be lays out no type, a pair of other types none
// of its results', and one refused already is compared with none. Once per
// token (Checker.operators_compared): at its first use
// (use_operator), which may come before every signature's turn, in a
// top-level constant's or a global's value or a #run, and otherwise in
// check()'s pass over the declarations, after the signatures.
void check_operator_duplicates(Checker *c, Token_Kind op);

// Operator proc's name (spec 7.13, 10.7): 'operator', its token and its
// parameters' types in parentheses, `operator+(Vec2, Vec2)`, each named as
// a message names it (type_name), a generic's as written
// (written_type_text), `operator+(Vec($N), Vec(N))`. No space after
// 'operator', which is gdb's own form for such a name.
String operator_name(Checker *c, Ast_Proc *proc);

// Operator proc's name as the debugger and the interpreter's frames have it
// (Ast_Proc.debug_name, spec 10.7, 10.8): operator_name's, its parameters'
// types as type_name_debug writes them, a module's after its module's name
// and "::", and a repeated #scope_file one's with its $2:
// `operator+(Box$2(int), json::Color)`. Two that read alike in messages,
// one over each of two files' Box, so differ there. Not for a generic,
// which is never compiled.
String operator_debug_name(Checker *c, Ast_Proc *proc);

// The names of operators `procs`, `count` of them, all different, for one
// message, in *names: each one's own (Ast_Proc.name), but one that reads as
// another does, as two scopes' Color make 'operator+(Vec2, Color)' twice,
// with its parameters' types written as type_name_qualified writes them
// (spec 9.1), 'operator+(program.Vec2, m.Color)'.
void check_operator_names(Checker *c, Ast_Proc **procs, s64 count, String *names);

// Operator proc's symbol, made once, from its name (spec 7.13, 10.7):
// operator$, the word for its token (operator_word), $, and what its name
// holds between its outer parentheses, the spaces dropped and every other
// byte but a letter, a digit and '_' made '$': operator$add$Vec2$Vec2. No
// name Rig writes has a '$', and 'operator' is a keyword, so no other
// procedure's symbol, nor a generic instance's (max$T$int), is one. Two
// whose names differ only in such bytes, operator+(*[]int, Vec2) and
// operator+([]*int, Vec2), are told apart as instance symbols are: the later
// gets $2, or the next number that no other operator of its scope, nor an
// instance of one, was given (Checker.operator_symbols). Another scope's
// needn't be told apart here: lowering puts a module's name before each of
// its symbols (json.operator$add$Color$Color), and numbers any that still
// meet (lower.cpp's symbol_of).
String operator_symbol(Checker *c, Ast_Proc *proc);

// check_expr.cpp

// Checks an expression, filling in its type (also returned; null after an
// error) and, when the value is known while compiling, is_constant and
// constant. A call of a procedure that returns nothing has type void: fine
// as a statement, which ignores the value.
Type *check_expression(Checker *c, Ast *e);

// check_expression for an expression whose value is used: a call returning
// nothing is reported ("'greet' returns nothing, so it has no value"), and
// gives null. A literal without its type written, .{...} or .[...], has type
// type_untyped_literal, its values not yet checked, and a member without its
// enum, .FREE, type_untyped_member: where it meets a type, check_convert
// completes it, and where it meets none, check_default_type reports it. In
// a #modify block (Checker.modify, spec 7.12), a written type there is a
// value of type Type: check_type_value checks it, and its type is
// type_type.
Type *check_value(Checker *c, Ast *e);

// What a call calls, as its messages name it: the procedure's name, the
// name of the variable or parameter holding the procedure value, or else
// the value's type ("'(int, int) -> int' takes 2 arguments, but 3 were
// given"). A name reached through a named import is qualified as the call
// wrote it, 'J.parse' (spec 2.14, ast_written_as), with the procedure's
// own name when J.parse is it: J.p, for a module's constant p :: parse, is
// 'J.parse', and for p :: K.parse, another module's, 'J.p'. For a call
// whose callee checked.
String callee_name(Checker *c, Ast_Call *call);

// The declaration that e names, when e is a name or a module's name J.x
// (spec 2.14: an Ast_Member whose operand, a name not in parentheses,
// names a named import, which this makes the Ast_Name it is, in place,
// Ast_Name.module): what its lookup finds, J's module's public one for
// J.x; null for any other e, and for a name nothing declares. Nothing is
// said. What the places that ask whether e names a type, an enum or a
// tagged union call.
Ast *check_named_decl(Checker *c, Ast *e);

// check_value where no type is met: a dereference's, an index's, a field's
// or a spread's operand, an index, a callee, a condition, a loop's range, a
// switch's value or an array type's count, so .{...} and .FREE are
// reported (check_default_type) and give null.
Type *check_operand(Checker *c, Ast *e);

// Whether e's value converts implicitly to `to`, where a declaration, an
// assignment, an argument, a return, an operator or a literal's field puts
// it (spec 3.13). An untyped constant takes the type `to` if it can: an
// untyped integer an integer or float type, an untyped float a float type;
// its value is converted to the type's (Ast.constant). A constant that
// doesn't fit is reported here, then counted as converting, so the caller
// doesn't report it again. .{...} takes the struct type `to`, its values
// checked against its fields here ("a '.{' literal needs a struct type, not
// 'int'" for any other, also counted as converting); .[...] an array type,
// or a view type, becoming then an array of its own count; .FREE the enum
// type `to`, as its member ("'.FREE' needs an enum type, not 'int'" for any
// other, counted as converting too), and the untyped 0 a flags type. Any
// value converts to Preload's Any (spec 3.16), keeping its own type:
// Ast.to_any says whether the Any holds the value's own address or a
// copy's, and a literal without its type is reported, as check_default_type
// reports it. A pointer whose struct holds to's two ways through using
// fields (spec 3.21) is reported here (check_base_conversion), its type
// cleared, and counted as converting too. One that might convert if a using
// field's type were known (might_hold_base) counts as converting as well,
// with nothing reported, that type's own error said, and keeps its type:
// it's marked (Ast.might_convert), so no #run runs it. True also when either
// type is unknown (null): the error was reported already.
bool check_convert(Checker *c, Ast *e, Type *to);

// "a value of type 'A' doesn't convert to 'B' implicitly", at the value.
void report_no_conversion(Checker *c, Ast *value, Type *to);

// Two types' names for one message (spec 9.1), in *a_name and *b_name:
// each as type_name writes it, unless they are different types that read
// alike, or name, at any depth, two different declared types that do,
// then both as type_name_qualified writes them, each declared type in them
// SCOPE.Name, so 'paint.Color' doesn't convert to 'program.Color', and
// '[2]paint.Color' to '[]program.Color'.
// A message naming one type never qualifies it. What every message that
// names two types calls.
void check_type_names(Checker *c, Type *a, Type *b, String *a_name, String *b_name);

// Whether a value of type `from`, not an untyped constant, converts
// implicitly to `to`: the same type, an integer that widens, a float32 to a
// float64 (spec 6.4), a *void to or from any pointer, a pointer to a struct
// to one to the struct it holds through using fields (spec 3.21,
// type_find_base: from's struct laid out by check_base_conversion when it
// declares a using field, and needing no layout otherwise), or [N]T or
// [..]T to []T (spec 6.5, 3.17). True when either is unknown (null): the
// error was reported already.
bool type_converts(Type *from, Type *to);

// Gets a conversion of pointer `from` to pointer `to` through using fields
// (spec 3.21) ready for type_converts, which is pure: from's struct laid
// out (check_layout), which a body a #run reaches during the layouts may
// find still to do, when to's is a struct and from's declares a using
// field; never otherwise. False after saying, of all of `value` (the value
// converting, or the target it's assigned to, ast_error), that from's
// struct holds to's struct two ways at the shallowest depth that has one
// ("'*Twice' converts to '*Entity' two ways, through 'a' and through 'b';
// take the address of the one meant", each path written from the struct);
// true otherwise, whether it converts or not, and for any other pair of
// types. When it converts, but a mistake hides the size of from's struct
// (Type.size_unknown), where the field is in it is a guess: `value` is
// marked (Ast.might_convert), so no #run runs it.
bool check_base_conversion(Checker *c, Type *from, Type *to, Ast *value);

// Whether pointer `from`, which doesn't convert to pointer `to`, might if a
// type were known: from's struct holds, through value using fields as
// type_find_base follows them, a using field of unknown type, which may be
// to's struct or hold it. The caller then says nothing of the conversion.
bool might_hold_base(Type *from, Type *to);

// An untyped constant that meets no type becomes an int (x := 5;), or a
// float32 (x := 0.5;), which it must fit. A literal that meets none,
// .{...} or .[...], is "this literal's type isn't known; write it before the
// '.', as in Vec2.{1, 2}" (int.[1, 2]), and a member without its enum
// "this member's enum isn't known; write it with its enum, as in
// Mode.FREE", at its '.'; either's type becomes unknown (null).
void check_default_type(Checker *c, Ast *e);

// "null needs a pointer type, as in p : *int = null;", at e, a null that
// meets no pointer type (x := null;): it has no type to take.
void report_null_without_a_type(Checker *c, Ast *e);

// Whether e is a place in memory, which has an address (*e) and can be
// assigned to (e = v): a local or global variable, p.*, context, or a field
// of a place (v.x, b.pos.x) or of a struct a pointer points at (p.x, whatever
// p is). Checks e, filling in its type, and returns true when it's such a
// place and its type is known; otherwise false, after saying why not, unless
// e's own error was reported already. for_writing says which message: "can't
// assign to 'a': it's a parameter" or "can't take the address of 'a': it's a
// parameter" (v.x for a parameter v too); "only a variable, a field or an
// element can be assigned to" or "... has an address". An element is a place
// when its array is, or always when it's a view's or a pointer's (its
// elements lie elsewhere); an array's .count and .data never are ("can't
// assign to an array's 'count'").
bool check_addressable(Checker *c, Ast *e, bool for_writing);

// check_addressable for an e already checked, its type known: whether
// expr_is_place (checker.h), and if not, why not.
bool is_place(Checker *c, Ast *e, bool for_writing);

// What a read-only variable var (is_iterator set) is, as the messages
// about it say: "the loop's index" for it_index, "the loop's iterator" for
// it or a named iterator, "a member of a switched value that isn't a
// place" for a tagged union's switch's it (spec 3.20).
const char *loop_variable_kind(Ast_Var *var);

// The member that e, `.NAME` or `T.NAME` with T naming tagged union t (spec
// 3.20), names: its index; -1 after "'Shape' has no member 'z'", at the
// name, or when t has no layout (said; check_layout, which lays out one
// reached only through a pointer); -2 when e names no member that way
// (nothing said). Found, e gets type t and no constant (a T.NAME its
// of_tagged), as a case's value and a tag test's name side need:
// check_run.cpp's walk_expression fails on any expression it reaches with
// no type.
s32 tagged_member_named(Checker *c, Type *t, Ast *e);

// Checks the value of a case in a switch with no type to go by (check_switch)
// for its own mistakes alone, as check_value does, but a tagged union's
// member, Shape.circle: whatever it holds it's right for a switch on a
// Shape, so only a name Shape has no member of is said.
void check_unmatched_case(Checker *c, Ast *value);

// Where member `name` of struct t, laid out, is (spec 3.21): t's own
// fields in order, an anonymous member's searched in its place, then the
// fields of the structs its using fields hold or point at, depth by depth.
// Returns how many paths the first depth that has one holds, 0, 1 or 2 (two
// or more: ambiguous); *path gets the first's field indices from t down,
// *other the second's (left empty otherwise); -1 when a struct it needs has
// no layout (a circle, or another mistake, said), or when a depth without
// the name searches a struct still under way that holds it in an anonymous
// member not in its fields yet: a circle, said (check_member_under_way);
// -2 when it's found nowhere, but a using field on the way whose type is
// unknown may have it: e.x then says nothing, but a literal's name is an
// error all the same, as a literal can't name a field reached through using.
// Makes the type of each pointer using field queued for a depth once the
// walk reaches that depth; there it lays out the structs whose own fields
// may hold the name, and the others whose using fields may reach it only
// once the depth has no match, to go on past them.
s32 check_find_member(Checker *c, Type *t, String name, Array<s32> *path, Array<s32> *other);

// Where `name` is among the fields the using parameters reach
// (Checker.using_params, spec 3.21): check_find_member's walk, started at
// every using parameter's struct (a pointer parameter's pointee) together,
// at depth 0, in parameter order, each laid out as the walk needs it.
// Returns what check_find_member does, but 0 for its -2: the name may be a
// top-level one's, and when it's none's either it isn't said to be unknown
// (Checker.lost_a_local, set here); *path gets the first path's field
// indices from its parameter's struct down, and *root that parameter's
// index in using_params, *other and *other_root the second's.
s32 check_find_using(Checker *c, String name, Array<s32> *path, s32 *root, Array<s32> *other, s32 *other_root);

// How a message writes the code from `from` up to `to`, as the program
// wrote it, inner white space and all (`shapes[ 0 ]` stays so): without
// the white space at its end, nor a `drop` there (a '.', or 0 for none)
// and the white space before that. "s" when that is nothing, spans lines
// or `to` is in another file.
String source_text(Checker *c, Position from, Position to, u8 drop);

// How a hint writes pointer e, whose source ends at `end`, before a .*:
// its source text (source_text), in parentheses unless e is a name, a
// member, an index, a call or a dereference, or in them already, so the
// .* applies to all of it: `(p + 1).*`, `(*s).*`, `h.p.*`.
String pointer_text(Checker *c, Ast *e, Position end);

// A member's name e, .circle or Shape.circle, meeting a pointer to a
// tagged union (spec 3.20), `to`, in tag test `test` or in switch s's case
// (the other null): the test is on what it points at, so the hint writes
// the pointer (pointer_text) with .* after it. A .NAME is "'.circle' needs
// an enum type, not '*Shape'; write p.* == .circle", Shape.NAME
// "'Shape.circle' names a member of 'Shape', not '*Shape'; write p.* ==
// Shape.circle", a case's hint "if p.* == {", at the '.' or at the
// member's name. True after saying it; false, nothing said, when `to` is
// no such pointer, or e no name of a member of what it points at.
bool report_member_on_pointer(Checker *c, Ast *e, Type *to, Ast_Binary *test, Ast_Switch *s);

// p += n or p -= n (`op_name`, at `at`), p's type the pointer type
// `pointer`, or the offset of p + n, n + p or p - n: n must be an integer
// ("'+=' moves a pointer by an integer, not 'float32'"), and an untyped one
// becomes an int; a *void moves by nothing ("can't do arithmetic on a
// '*void'; ..."). False after reporting.
bool check_pointer_move(Checker *c, Type *pointer, Ast *offset, Position at, const char *op_name);

// True when both operand types, of an operator or a range's '..' (`op_name`
// names it in the message: "'+'", "'..'"), are integers; otherwise false,
// after "'OP' needs integers, not 'T'" about the first that isn't, at `at`.
bool check_both_integers(Checker *c, Type *left, Type *right, Position at, const char *op_name);

// check_both_integers for the operators that take floats too (+ - * / and
// the comparisons): "'OP' needs numbers, not 'T'".
bool check_both_numbers(Checker *c, Type *left, Type *right, Position at, const char *op_name);

// The type two checked number operands meet at, for an arithmetic operator,
// a comparison or a range's '..' (`op_name` names it in the message: "'+'",
// "'..'"): an untyped one takes the other's type, a typed one widens to the
// other's (checker.h). Null after "mismatched types 'A' and 'B' for 'OP';
// cast one of them", at `at`. Both untyped: the untyped type, a float if
// either is one.
Type *check_unify_numbers(Checker *c, Ast *left, Ast *right, Position at, const char *op_name);

// The name p of a statement that reads `X *p = e;` or `X *p;`, or with more
// '*'s, or null: a product, which no statement is, so when X is a type, p was
// declared as in C (issue #427).
Ast *pointer_declared_as_in_c(Ast *statement);

// Whether e denotes a type (spec 5.20): an Ast_Type_Value, a name whose
// lookup finds a struct, an enum, an instance's type parameter (an
// Ast_Alias, spec 7.11) or a type alias's (spec 3.22, `V :: Vec2;`), or
// none while type_from_name knows it (a local `int := 5;` hides the type
// int) and no two imports have it (check_said_ambiguous), a call whose
// callee, a name not in parentheses, finds a generic struct, its instance
// (spec 3.23, `Map(string, int)`), or *X of such an X; never one in
// parentheses, which is a value, as (Vec2).{1} is no literal. A module's
// name, J.Value or J.Box(int) (spec 2.14), is one when J's module's public
// declaration is (check_named_decl, which makes it the name it is). Looks
// only: nothing is checked, and nothing said but the ambiguity of a name
// two imports have, once, by the lookup (a global it finds is worked out,
// as any lookup of it does: check_lookup).
bool expr_names_type(Checker *c, Ast *e);

// Whether e is written as a type may be where a value goes, whatever its
// name stands for: an Ast_Type_Value, a name or a module's, J.Value
// (written_as_name), a call of one (an instance's shape, spec 3.23), or *X
// of such an X, never in parentheses: expr_names_type's shape, looking
// nothing up. A constant whose value isn't is never an alias (spec 3.22,
// checker.cpp's find_name).
bool written_as_type(Ast *e);

// Whether e is written as a name, not in parentheses: x, or a module's name
// J.x as written, an Ast_Member whose operand is a name in no parentheses
// either, or the Ast_Name made from one (check_named_decl). Nothing is
// looked up: whether J names a named import, or v.x is a field, is the
// lookup's to say.
bool written_as_name(Ast *e);

// The type e, which expr_names_type holds for, denotes, resolved as a
// written type is, with its messages ("unknown type 'Foo'", "'Type' only
// names types while compiling; ..."), but needing no layout
// (resolve_type_value); e->type then Type (type_type), and the type kept
// for type_value. Null after a mistake, said. For a place that takes a
// type value: for now == and != between types, a $T: Type parameter's
// argument (check_generic_call), a generic struct's type argument
// (check_generic.cpp's bind_struct_argument) and an alias's value
// (checker.cpp's check_const_value); and in a #modify block (spec 7.12),
// any place a value goes (check_value).
Type *check_type_value(Checker *c, Ast *e);

// The type a checked type value denotes (Ast.constant's bits; Ast.is_constant
// stays false, so nothing folds or lowers it).
Type *type_value(Ast *e);

// Whether op is / or %: the operators whose integer divisor mustn't be 0.
bool is_division(Token_Kind op);

// Whether op is + - * /: the arithmetic operators that take floats as well
// as integers (spec 6.4). The others, % & | ^ << >>, take integers only.
bool takes_floats(Token_Kind op);

// The operator `op` declared for `operands` (spec 7.13, checker.h), `count`
// of them, 1 or 2, checked as values, as written, left first, made into its
// call at `at`, the operator: the declarations of op with `count`
// parameters that match, any other passed over before its parameters' types
// are checked when their written types show it can't, so no type is laid
// out for it, and only those matching at the best rank checked further,
// their results' types laid out (a typed operand its parameter's own type,
// an untyped constant or a value waiting for a type one it converts to, a
// #symmetric one's in either order; a generic one's patterns,
// check_generic.cpp's match_operator_patterns), exact matches before those
// that convert, and at each, declarations that aren't generic before
// generic ones. A generic one chosen calls the instance its operands make
// (check_instance), its #modify's refusal said at `at`. Chosen, each
// operand converts to its parameter's type, as an argument does, and is the
// call's argument, in parameter order (Ast_Call.reversed when swapped); the
// call needs a context as any does (check_call_context), and has the
// operator's result type. `written` is the operator as written, which an
// ambiguity names: "'*' of 'Vec2' and 'int' matches 2 operators equally:
// 'operator*(Vec2, s32)' at PATH:L:C and 'operator*(Vec2, float32)' at
// PATH:L:C", at `at`. For an op=, the first operand is the *x made for it
// (choose_assign_operator), which an ambiguity names by x's type, "'+=' of
// 'Vec2' and 'int'". Null with *said false when none matches, nothing said;
// null with *said true after an ambiguity, an operand that doesn't convert,
// or a generic one that makes no instance (said, or its generic's mistake,
// said); and, nothing more said, when none matches but one that can't be
// chosen would have served: refused (Ast_Proc.refused), its operands' types
// unknown, or in a circle, its mistake said.
Ast_Call *use_operator(Checker *c, Token_Kind op, Token_Kind written, Ast **operands, s64 count, Position at,
                       bool *said);

// The operator x op= e calls (spec 7.13, checker.h), its target x a place
// of type `to`, checked, and its value e checked as a value, a literal or a
// .NAME keeping the type it waits for: none when the built-in operator
// takes them (builtin_operator_takes: a flags value's |= &= ^= of its own
// type, a .NAME or 0). First a declared op=, given *x, made here, and e
// (Ast_Assign.call); else op, as x = x op e, given x and e
// (Ast_Assign.derived), whose result must be of x's type exactly. True when
// the assignment is decided here, both calls null after an ambiguity, an
// operand that doesn't convert, a generic one that makes no instance, or
// an op whose result is of another type or unknown, said (a call that
// needs a context it lacks is kept, said); and, nothing more said, when
// none matches but one that can't be chosen would have served
// (use_operator: refused, its operands' types unknown, or in a circle), or
// a declaration of op= or op the parser gave up on, or one the program
// lacks, might have (broken_operator_might_serve, spec 9.2); false,
// nothing said, when no declaration matches and none would have, or the
// assignment doesn't look for one: checker.cpp's check_assign then says
// what the built-in says. When true with both calls null, check_assign
// marks the assignment unserved (Ast_Assign.unserved): it has no code, and
// a #run that reaches it doesn't run. checker.cpp, included before
// check_expr.cpp, calls it.
bool choose_assign_operator(Checker *c, Ast_Assign *assign, Type *to);

// check_run.cpp

// An expression #run (spec 7.8): its type, and its value once it ran.
Type *check_run(Checker *c, Ast_Run *run);

// A top-level #run, in check()'s last pass: its block checked as a
// procedure's body (check_reached_body), or its expression (any, its value
// thrown away, a void call too; an untyped one gets its default type), then
// what it reaches walked, as for an expression #run. Never run here.
void check_top_level_run(Checker *c, Ast_Run *run);

// Whether e is, or holds through its operands, a #run that was checked and
// has no value: its failure (or its reached errors) was said already, or,
// in a generic's shadow (Checker.shadowing) or in a check that runs no
// compile-time code (Ast_File.no_compile_time_code), it never ran; so a
// value needing it says nothing more. Or a size_of whose type's size a
// mistake hides (check_size_known).
bool has_failed_run(Ast *e);

// What a #modify block reaches (spec 7.12), walked as a block #run's is
// (reach_run): true when nothing in it has an error, so it can run. Its
// own body is checked already (check_modify). A call of main in it is "main
// is where the program starts; #modify can't call it", at the '#modify'.
bool reach_modify(Checker *c, Ast_Modify *modify);

// The descriptions of `types`, the type bindings a #modify block that
// describes types (Ast_Modify.describes) is given, walked as type_info(T)'s
// are (spec 7.12): each type laid out, and what its description reaches
// checked, so the block's run can describe them. True when nothing there
// has an error; false after one, said by the walk, at `at` for its own
// messages. A struct still being laid out is a circle through its layout,
// which led to the use that runs the block: said at that use, as a use of
// the generic in its own #modify (checker.cpp's say_circle).
bool reach_descriptions(Checker *c, Position at, Array<Type *> types);

// check_generic.cpp

// A generic procedure's own signature (spec 7.11), in place of
// check_signature (checker.cpp's resolve_signature): its parameters' and
// results' types with its type parameters taken as types still to be
// known, their other type names resolved and a void anywhere but behind a
// pointer refused, so a mistake there is said once, not once per instance,
// and nothing written into its nodes, which each instance copies
// unchecked (an array's count is each instance's to check, its mistakes
// said per instance); the refusals of a default value on a parameter that
// declares a type parameter, of C's '..', of #foreign, #c_call and
// #compiler; and the mistakes in the names its parameters declare: a $T
// twice, a type or constant parameter used before its $, a name two of
// them declare, a $T or a baked parameter of a built-in type's name. A
// baked parameter's own (spec 7.11, Ast_Param.is_baked): $T: Type, or a
// constant of a number, bool, enum or string type, whose type this keeps
// in the parameter's Ast.type, never '..', with no default value, after
// no '..' parameter and no parameter with a default value, never using.
// Where its default values may go (checker.cpp's check_default_places),
// which doesn't depend on T, its '$' parameters and the defaults refused
// above passed over. Its type stays null: a generic is no value. Its
// default values themselves are each instance's, checked and converted
// with its signature.
void check_generic_signature(Checker *c, Ast_Proc *generic);

// The own checks (check_generic_struct) of the generic structs the
// instances in generic procedure generic's parameters' and results' types
// name, outside an array's count, at any depth: run before its signature's
// check counts its mistakes (checker.cpp's resolve_signature), as a
// struct's mistakes are its own, never the generic's, whichever is checked
// first.
void check_signature_structs(Checker *c, Ast_Proc *generic);

// Whether param is a $T: Type (spec 7.11), which takes a type: known by
// its type's written name, Type, before any type is resolved.
bool takes_a_type(Ast_Param *param);

// Written type `written` as Rig writes it, `Vec($N)`, `*[]T`, `(int) ->
// int`, in the arena, for a message or a name (checker.cpp's
// operator_name).
String written_type_text(Checker *c, Ast_Type *written);

// Whether written type `written` of generic procedure generic's signature
// is a name, or a pointer to one, at any depth, that names none of its
// type or constant parameters: one its own check resolved, and one whose
// type its name alone may tell (checker.cpp's operand_type_by_name).
bool names_no_parameter(Checker *c, Ast_Proc *generic, Ast_Type *written);

// The type written type `written` of generic procedure generic's signature
// is, when it names none of the generic's type or constant parameters
// (names_no_parameter): resolved as the generic's own check resolved it,
// which said its mistakes (check_generic_signature). Null for any other
// written type, which only an instance's check resolves, writing into its
// own nodes (an array's count, an instance's arguments). For an operator's
// rules (checker.cpp's check_operator_rules), once the signature's check
// said no mistake, and for its uses' matching (match_operator_patterns,
// below), a pattern's part that names no parameter.
Type *generic_written_type(Checker *c, Ast_Proc *generic, Ast_Type *written);

// Whether written type `written` of generic procedure generic's signature
// has a type its own check could know: false only for one that names,
// with nothing said, a broken entry or what a failed #load would have
// declared: a name generic_written_type resolves to none, or an instance,
// Vec($N), of no generic struct.
bool generic_written_known(Checker *c, Ast_Proc *generic, Ast_Type *written);

// Whether written type `pattern` of generic operator generic's parameter
// takes operators (spec 7.13): an instance of a generic struct, Vec($N),
// or a type that names no parameter (generic_written_type) and takes them
// (type_takes_operators). A type parameter alone, $T, never does.
bool pattern_takes_operators(Checker *c, Ast_Proc *generic, Ast_Type *pattern);

// Whether generic operators a and b, of as many parameters, take operands
// of one type each, read as written (spec 7.13), nothing resolved: their
// parameters' written types alike, '$'s aside, but for the names of the
// type and constant parameters each declares, which may differ as long as
// each of a's stands where one of b's does, one for one, everywhere. So
// (a: Vec($N), b: Vec(N)) and (a: Vec($M), b: Vec(M)) are alike, and
// (a: $T, b: T) and (a: $T, b: $U) aren't. `swapped`: b's two parameters
// in the other order, as a #symmetric one serves them. For checker.cpp's
// check_operator_duplicates.
bool generic_operands_alike(Checker *c, Ast_Proc *a, Ast_Proc *b, bool swapped);

// Whether `operands`, checked as values, `count` of them in generic
// operator generic's parameters' order, fit its parameters' patterns (spec
// 7.13), asked quietly and making nothing, for check_expr.cpp's
// use_operator (check_expr.cpp is included before check_generic.cpp): the
// bindings match_type and infer_bindings' defaults give, an untyped
// constant at a $T no typed operand fixes its default type; then each
// typed operand exactly its parameter's type with them put in, compared,
// never made, which match_type doesn't look at, so Vec(2) and Vec(3) fit
// no (Vec($N), Vec(N)); an untyped constant, null or a waiting value one
// it converts to, as a declaration's parameter type matches it
// (operand_matches), a .{...}, a .NAME or null at a $T never. *exact as
// use_operator has it: every untyped constant at its default type, none
// waiting.
bool match_operator_patterns(Checker *c, Ast_Proc *generic, Ast **operands, s64 count, bool *exact);

// The walk over a generic procedure's body (spec 7.11), which, outside
// editor mode, is type-checked only as each instance's (in editor mode
// once more as its shadow, check_generic_shadows): the names it uses that
// are declared nowhere, said once, at the generic, as the checker says them
// ("unknown identifier 'x'", "unknown type 'Foo'"), nothing else, and
// nothing written into its nodes. What depends on T isn't looked at: a
// member's name, a .NAME, a literal's field names. Every branch of an #if,
// along an else-#if chain too, is walked. With a using parameter no unknown
// identifier is said, a field of T's maybe; nor after a #load or a
// top-level #if's condition failed, or when a block comment is never closed
// (Checker.lost_a_file). Run once, in check()'s pass over the bodies in the
// generic's turn, or earlier for the first of its instances' bodies checked
// (Ast_Proc.body_resolve says it's done): a mistake sets the generic's
// had_errors, so it makes no instance after, and the bodies of those made
// before aren't checked.
void check_generic_names(Checker *c, Ast_Proc *generic);

// In editor mode (Ast_File.editor), in check() after every instance's
// body, before the C parts are sized and main is checked: each generic's
// own code resolved once, as far as it can be without its parameters, for
// an editor (names.h's index), saying nothing. Each
// generic procedure in file->procs that isn't broken gets a shadow
// (Ast_Instance.shadow, in Ast_File.shadows, in that order): a copy, as an
// instance is, without its baked parameters, each type parameter bound to
// an Ast_Alias of no type, a type no message is said of, as after an
// error, and each constant one to an Ast_Const of its type and no value;
// then its signature and its body are checked (Checker.shadowing), every
// branch of an #if it can't decide, one on T, among them, each in a scope
// of its own that isn't kept (checker.cpp's check_undecided_branches). And the
// names in each generic struct's own fields' types are linked by name: a
// parameter's to its Ast_Param, any other to what the top level gives it
// (Ast_Type.decl, qualifier_decl; Ast_Name.decl of a count's name). What
// the shadows say is withdrawn, and the "'X' is not a type" notes they
// recorded are dropped, and so are the C parts they named
// (Checker.unsized_c_parts), so check_c_sizes says nothing of them: the
// program's messages stay the same.
void check_generic_shadows(Checker *c);

// The lines an error inside instance inst is followed by (spec 7.11,
// Diagnostic.context): "    in 'max' with T = Vec2, called at
// main.rig:12:5\n" for it, or, for a generic struct's (spec 3.23), "    in
// 'Ring' with T = int, N = 4, used at main.rig:5:8\n", then for the
// instance whose signature, defaults, body or fields made it, and so on out
// to the one made outside any instance. Of more than 21, the innermost and
// outermost ten, "    ... N more instances\n" between them.
String instance_context(Checker *c, Ast_Instance *inst);

// The instance of generic a call with arguments `args`, checked already,
// makes (spec 7.11): its baked parameters' types and constants taken from
// their arguments, its type parameters inferred from the others (their
// messages at an argument, or at `callee` when no argument names one, each
// naming the generic as `callee` writes it, 'J.max' through named import J,
// spec 2.14, ast_written_as, as does a refusal of its #modify block), then
// the generic's #modify block, if it has one (spec 7.12, modify_bindings),
// which may refuse the bindings (said at `called_at`), fail (said once, at
// the #modify), or change them; then the program's one instance for the
// bindings it leaves, found in generic's cache or made (ast_clone) where
// the call starting at `called_at` needs it, its signature checked then.
// Its procedure, or null after saying why, or when the generic's body has
// a syntax error (Ast_Proc.syntax_error, said by the parser), or when the
// block has a mistake (said once, as the generic's), or when the
// instance's signature had errors (Ast_Instance.had_errors, said once,
// where it was made). Takes no Ast_Call, so any construct that calls a
// generic may.
Ast_Proc *check_instance(Checker *c, Ast_Proc *generic, Array<Ast *> args, Ast *callee, Position called_at);

// The binding of instance inst called `name`, an Ast_Alias for a type
// parameter, an Ast_Const for a constant one; null when it has none. A
// struct instance's too.
Ast *instance_binding(Ast_Instance *inst, String name);

// The name binding b of an instance binds, T or N: its Ast_Alias's or its
// Ast_Const's.
String binding_name(Ast *b);

// How messages and names write an instance's bindings: "T = int", ", "
// between several, in the order the generic declares them; a constant's
// value as the program would write it, "N = 3", "M = Mode.B", "S = \"hi\"".
String bindings_text(Arena *a, Array<Ast *> bindings);

// Makes inst the instance being checked (Checker.instance), and its chain
// (instance_context, made once, Ast_Instance.context) what every error is
// followed by from now on (Diagnostics.context); null leaves every
// instance, and errors have no chain, as checker.cpp's leave_scopes does.
// A struct instance is entered where its fields are laid out
// (checker.cpp's resolve_struct, make_late_field).
void enter_instance(Checker *c, Ast_Instance *inst);

// A generic struct's own check (spec 3.23), once, in check()'s pass over
// the declarations in its turn or earlier by its first use, at the top
// level, its mistakes with no chain. First its parameters' names, each
// declared once ("'T' is already declared at PATH:L:C"), none a built-in
// type's ("'int' is a built-in type"); then their types: each parameter
// `NAME: Type` is a type parameter, and any other's type is resolved, and
// must be a number's, a bool's, an enum's or string, kept in the
// parameter's Ast.type for each instance's argument to convert to: "a
// struct's parameter is a type, 'T: Type', or a constant of a number,
// bool, enum or string type, not '[]int'", at the type. Then its fields'
// names, each declared once, none a parameter's, and their types, the
// parameters taken as types and constants still to be known ("unknown type
// 'Nope'", "'N' is not a type"). One that said a mistake makes no instance
// (Ast_Struct.had_errors): its uses have no type and say nothing more. An
// alias its fields' types name, worked out there, says its own mistakes,
// and an instance its value lays out its own: none is the generic's. A
// name of an alias being worked out already, whose value needs the
// generic, waits until the alias is worked out (finish_generic_fields).
void check_generic_struct(Checker *c, Ast_Struct *generic);

// In generic struct generic's turn in check()'s pass, after its own check
// (check_generic_struct): the names in its fields' types that waited for
// an alias being worked out, Ptr in `kids: [..]Ptr(T);` with `Ptr ::
// *Node(int);` before it, checked now if no instance's layout checked them
// first (instance_may_be_laid_out), as its own, at the top level and with
// no chain: "'Ptr' isn't generic, so it takes no arguments", said once, as
// in the other order, and the generic makes no instance.
void finish_generic_fields(Checker *c, Ast_Struct *generic);

// The instance of generic struct `generic` that arguments `args` give (spec
// 3.23), written at `at` (its name, where its messages point), used at
// `used_at` (where its chain says it was used): their count first ("'Map'
// takes 2 arguments, but 1 was given", at `at`), then each argument bound
// to its parameter in order, a type to a type parameter, a constant known
// while compiling, converted to its type, to a constant one, with their
// messages at the argument; then the generic's #modify block, if it has
// one (spec 7.12, check_generic.cpp's modify_bindings), which may refuse
// the bindings (said at `at`), fail (said once, at the #modify), or change
// them; then the program's one instance for the bindings it leaves, found
// in generic's cache or made (ast_clone), not laid out, so Box(u8) may
// give Box(int)'s: its Type, or null after saying why, or when the block
// has a mistake (said once, as the generic's). Takes the arguments alone,
// no written type, so any construct that names an instance may. Its
// messages name the generic as the use wrote it (name_as_written): J.Map
// when `qualifier`, the named import the use reached it through, is J,
// "'J.Map' takes 2 arguments, ..."; empty for one not reached so.
Type *check_struct_instance(Checker *c, Ast_Struct *generic, String qualifier, Array<Ast *> args, Position at,
                           Position used_at);

// Struct instance inst's names, once its Type has its scope's
// (checker.cpp's name_scope): its scope is its generic's, and its
// qualified name writes its arguments qualified too (spec 9.1):
// Basic.Table(string, program.Item). A #scope_file generic named as
// another file's has its $2 after its name (checker.cpp's alike_suffix),
// m.Box$2(int). Its debug name, in its generic's namespace, writes them as
// a debugger names them (spec 10.7): Box(json::Color) and Box(Color), two
// instances a debugger tells apart, as it must, since cdb finds the layout
// behind a pointer by the struct's name. Made when the instance is, and
// again by check() for one a decider made before load order was final
// (checker.cpp's declare_top_level).
void name_struct_instance(Checker *c, Ast_Instance *inst);

// Whether struct instance inst may be laid out (spec 3.23): its generic's
// own check said no mistake. One made while that check's fields were still
// being checked, by a field's type that reached it through an alias, has
// the rest of them checked first, the rest of that field's type too, with
// no chain, so the generic's mistakes are said once, there, and its
// instance says none of them again, nor any of its own. So are the names
// that waited for an alias worked out since (finish_generic_fields).
bool instance_may_be_laid_out(Checker *c, Ast_Instance *inst);

// The instance an AST_TYPE_INSTANCE written type names (check_struct_instance),
// worked out once and kept on it (Ast_Type.instance_type), as an array's
// count is: null after saying why, its name being no generic struct's too
// ("'Vec2' isn't generic, so it takes no arguments", "unknown type 'Nope'",
// "'main' is not a type", at the name).
Type *check_written_instance(Checker *c, Ast_Type *written);

// "'Map' is generic; write its arguments, as in Map(K, V)", at `at`, its
// parameters' names in the example: generic struct `generic`'s name where
// a type goes, alone (spec 3.23). `qualifier` is the named import the use
// reached it through, J in J.Map (spec 2.14), which names it as written,
// "'J.Map' is generic; write its arguments, as in J.Map(K, V)", as the
// program can write it (name_as_written); empty otherwise.
void report_generic_struct(Checker *c, Ast_Struct *generic, Position at, String qualifier);

// A generic's #modify block's own check (spec 7.12), once, as the
// generic's own code, at the top level and with no chain, whether an
// instance is ever asked for or not: its variables made, one per name in
// `declared`, in order, at what declares it first, of type Type for a type
// parameter and of the constant's type for a constant one (none when the
// generic's own check refused it); its body checked (checker.cpp's
// check_reached_body), the variables declared in its scope; then what it
// reaches walked (check_run.cpp's reach_modify). Only the
// declared names, places, kinds and constant types are read, so a list
// already bound serves. True when none of it said a mistake; false after
// one (Ast_Modify.had_errors), for the caller to make the generic's, and
// while the check is under way: a use from inside the block, or from code
// it reaches, asked for its own generic, "'sum' can't be used in its own
// #modify, which decides its instances", at `at`, the use, `name` the
// generic's (report_used_in_own_modify); the check under way then has that
// error. While a top-level #if's condition is decided (Checker.deciding),
// the use is refused, "a top-level #if's condition can't run code while
// compiling, for now", at `at`, and the block isn't checked (a later use or
// the pass over the bodies checks it, every name known): false then.
bool check_modify(Checker *c, Ast_Modify *modify, String name, Position at, Array<Generic_Binding> declared);

// "'sum' can't be used in its own #modify, which decides its instances", at
// `at`, a use of generic `name` from its block or from code the block
// reaches, found while the block's check is under way: by check_modify, or
// by checker.cpp's check_reached_body, for a body the use is in that was
// under way before the check began.
void report_used_in_own_modify(Checker *c, String name, Position at);

// In check()'s pass over the bodies, generic procedure or struct `generic`'s
// #modify block, if it has one that no use has checked yet (check_modify),
// with its declared parameters; a mistake there is the generic's
// (had_errors), which then makes no instance.
void check_generic_modify(Checker *c, Ast *generic);
