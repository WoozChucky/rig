// names.h: what every name written in a program means, for an editor
// (issue #309, the language server's design, section 2).
//
// Once a program is checked, its nodes say what each name means: a name's
// declaration (Ast_Name.decl), a member's field (Ast_Member.index, of_enum,
// of_tagged, and operand_alias, the alias its operand names the enum or
// union by), an enum member written alone (Ast_Dot_Name), a literal's
// field names (Ast_Literal.fields), a tagged union's case (Ast_Case.member),
// a written type's declaration and module (Ast_Type.decl, qualifier_decl),
// a generic's call's baked arguments (Ast_Call.baked).
// The names index is a walk over the checked tree that reads them, into
// four lists an editor answers from: where a name is declared, every place
// it's written, what a #load's or an #import's string names, and which
// names each scope holds (the scopes the checker kept, Ast_File.kept_scopes).
// Nothing in it is the checker's: it reads the tree, and changes nothing in
// it.
//
// Declarations. One for each name a program declares: procedures (an
// operator's has no name written, and is in no scope; a top-level #run's
// block and a #modify block, procedures the parser names "#run" and
// "#modify", declare none), parameters ($T and $N too, a $T's at the T
// after its '$'), variables, global or local (a for's iterator, it and
// it_index, a multiple declaration's names, a broken statement's guesses),
// constants (a type alias, V :: Vec2;, among them), structs and unions (a
// tagged one too), their fields, enums and their members, C libraries,
// named imports (J :: #import "json";, at J), and declarations the parser
// gave up on (Ast_Proc.is_broken), each what the text after its name
// says: after `NAME ::`, struct, union or enum is one, and `(` is a
// procedure, as `NAME (` is; `NAME :` is a global; any other, a constant.
// Each is at its name, as written. A generic's clones (an instance's tree,
// check_generic.cpp's make_instance, and its shadow's, the copy of its
// body checked once for an editor, check_generic_shadows) have the same
// positions as the generic, so a declaration is known by its name's place
// and the name itself: a clone's local, an instance's or a shadow's
// binding of T (an Ast_Alias at the $T's '$', which the name follows), a
// type alias's Ast_Alias (at its constant's name) and a struct instance's
// field all stand for the declaration written there, the generic's own
// node or the constant's. The generics' own trees, never checked, are
// walked first, so that's theirs, but for a declaration the checker makes
// only in a body it checks (a tagged union's case's it, the guessed it of
// a switch with no type to go by, the p of `P *p = null;`, C's way), which
// a generic's own body has none of: that's the clone's that first reaches
// it, its shadow's, or an instance's where the shadow made none. A
// top-level #if's branches not taken, never checked either, declare theirs
// too, as an #if's in a body do.
// A declaration the checker made with no name of its own written at its
// place, the implicit it and it_index of a for (at its 'for') and a
// tagged union's case's it (at its 'case'), is one too, so what names it
// links somewhere, but it declares nothing written there. rig test's made
// main (Ast_File.made_main) declares nothing at all, as for the checker, so
// a main written at the main file's 1:1, where it's made, is its own.
//
// References. One for each place a name is written that means a
// declaration of the index: a name, a member's field, an enum's member, a
// literal's field name, a tagged case's member, a written type's name and
// its module's (J in J.Value), a #foreign's library. A reference is kept
// only where its name is written: the file's text at its place is the
// name, a whole identifier. So the nodes the checker makes at a name for
// something not written there drop out: the members on the way to a field
// reached through a using field or an anonymous member (p.id is
// p.entity.<anonymous>.id), a using parameter's own name in the chain of
// one of its fields, a struct instance's name. And a name links only to a
// declaration of its own name: one whose decl is something it stands for
// links nothing (T in T.A, whose decl is the enum T is bound to, is linked
// to T through the member's operand_alias; a using parameter's field whose
// chain was never made, its mistake said, has the parameter). A built-in
// has no place, and no reference (array_add, int). The first reference at
// a place wins:
// the generics' own trees, the program's checked code and then the
// generics' shadows are walked before the instances, whose references are
// marked dependent. A name in a generic's body that doesn't depend on its
// parameters (scale.x for scale: Vec2, T itself, a local) is linked by its
// shadow, as anywhere else; one that does (a.x for a: $T), or may (a
// using parameter's field, its type T's; a local an #if on T declares:
// checker.cpp's shadow_unsure), which the shadow can't link, means what it
// means in the first instance, which another may not share. An #if on T
// decides nothing in the shadow: its conditions are all checked there, and
// each of its branches, in a scope of its own that isn't kept, so what in
// them doesn't depend on T links as anywhere else too. (In an instance the
// branch taken shares the scope around the #if, which only broken code
// tells apart: a redeclaration there, which the instance says.) A member
// of a value whose type the shadow can't make, an instance of a generic
// struct (Box(T), or Box(int) when the program wrote it nowhere else),
// links by what's written: the struct the value's written type names (a
// parameter's, a variable's, a field's, a cast's, a literal's, a called
// procedure's one result's, an element's, through one pointer at most, as
// a member's), and its own field of the name, an anonymous member's
// included. That's the generic struct's own field whatever its arguments,
// so it's not marked dependent; a name none of its own fields has (one a
// using field may reach) is left to the instances. A literal's field name
// there links by what's written too, by its written type, or for .{...}
// alone, its variable's or its assignment's target's; and its values,
// checked in the shadow though their literal's type isn't made, link as
// anywhere else. A generic
// struct's own fields' types are linked by name (check_generic_shadows):
// its parameter's, or the top level's, and so, by what's written, are the
// members E.X of an enum and a struct literal's field names in them (a
// #run's count). A reference to a declaration with no name of its own
// written (it) is marked implicit. The declarations' own names are no
// references.
//
// Strings. Each #load's or #import's string, its quotes included, and the
// file it names: a #load's file, an #import's module's module.rig.
//
// Unchecked. The range of each #if branch no check reached, to just past
// its '}': one not taken, a top-level #if's or a body's, all it holds with
// it; and a generic's that none of its clones took, its shadow or its
// instances (a branch the shadow checked, an #if on T's, is in no
// instance, so it's one: what in it depends on T links nowhere, the
// shadow's links in it notwithstanding). A branch of a condition that
// failed (its mistake said) is one too. It runs from the branch's '{', or
// for an arm whose condition was never checked either, from its condition,
// which links nothing: an arm after the true one or after one that failed
// (`else #if OTHER == 2 {`, from OTHER), or any arm of an #if never
// reached (Ast_If_Directive.checked; a generic's own #if's, any clone's).
// What a name written there means isn't known, so an editor doesn't rename
// what it may name (the language server's design, section 5).
//
// Scopes. The checker's, as it kept them in editor mode (Ast_File's
// kept_scopes and kept_declarations): each scope its range, the scope
// around it, and the declarations it holds, each with the place it's
// visible from. A scope's range is its owner's (Kept_Scope): a
// procedure's body's for its parameters (its own, for one with no body), a
// for's or a while's body's for its own, a defer's statement's, a case's,
// and its block's (a tagged union's `case;` scopes its block), from its
// 'case' on to the next case's 'case', the last case's to the switch's
// '}' (text typed after a case's last statement is in the case), and an
// enum's, an if's or a switch's (one whose broken header would have
// declared names, which its else parts or its cases see) or any other
// block's own; owners of one range are one scope (a procedure's default
// values' and its body's, a shadow's too, a defer's and its block's, and a
// case's and its block's). A body's outermost scope is in the top level,
// and so is an enum's, whose members' values see nothing else. Nothing of
// an instance is kept: its generic's shadow stands for its code. A
// parameter, a shadow's binding, a #modify block's variable, a for's
// iterator and it_index (and the names its broken header would have
// declared), and a case's it are visible from their scope's start; a
// statement's declarations (a variable, a constant, an enum's member, a
// multiple declaration's names, a broken statement's guesses) from the
// statement's end, as the checker declares them once their values are
// checked: in x := x + 1;, the x read is an outer one; and those of any
// other broken header than a for's from the header's end. A declaration is
// in each scope that holds it, once: a generic's $T in its #modify block's
// and in its shadow's body's. One in no scope is the top level's, a field,
// a generic struct's parameter, a parameter of a procedure with neither a
// body nor a default value, or one no scope of the checker held: in an
// #if's branch not taken (or, in a generic, one its shadow couldn't
// decide), in a broken generic's code (it has no shadow), or a broken
// statement's guess of a built-in type's name (`int count = 5;`), of one
// visible there already, or that a later declaration took the place of. No
// scope inside a branch the shadow couldn't decide is kept either, not even a
// for's. (A procedure type's parameters keep no names: Ast_Type.params.)
//
// The dump (names_dump), for a test to compare: the declarations,
// references, strings and unchecked branches written in one file, sorted
// by place (by start), one a line:
//   L:C-L:C NAME declares KIND           a declaration whose name is written
//       // TEXT                          each line of its comment (names_comment)
//   L:C-L:C NAME -> PATH:L:C KIND        a reference: its declaration's file and
//                                        name's place, then ` dependent` when so
//                                        flagged, then ` implicit` when so flagged
//   L:C-L:C "STRING" -> PATH             a #load's or #import's string
//   L:C-L:C unchecked                    an #if branch never checked, the range
//                                        across its lines, from its '{' or its
//                                        condition
// Each L:C-L:C runs from the first byte to just past the last. KIND is
// names_kind's. A PATH under the current directory is shown relative to it,
// with '/'; any other as the loader named it.
//
// The scopes' dump (names_scopes_dump): the scopes of one file, sorted by
// their start (an outer one first when two start together), one a line:
//   L:C-L:C in L:C-L:C: NAME from L:C, NAME from L:C, ...
// the scope's range, the range of the scope around it (or `the top level`),
// then each declaration it holds, in the order declared, and the place it's
// visible from; `(none)` for a scope that holds none.
//
// Only an editor's paths build it (rig lsp-check, lsp_check.h;
// bin/unit-tests --names; the unit tests); rig build, rig test and rig
// check never do.

#pragma once

#include "ast.h"

// What a declaration declares: the language server's kinds. A tagged union
// is a union, a type alias a constant, $T and $N parameters, a named
// import a module.
enum Name_Kind : u8 {
    NAME_PROCEDURE, NAME_STRUCT, NAME_UNION, NAME_ENUM, NAME_ENUM_MEMBER, NAME_FIELD,
    NAME_CONSTANT, NAME_GLOBAL, NAME_LOCAL, NAME_PARAMETER, NAME_MODULE, NAME_LIBRARY
};

// A reference's flags: what it means depends on a generic's parameters,
// linked through its first instance (dependent); or its declaration has no
// name written at its place, an implicit it or it_index (implicit).
enum Name_Flags : u8 { NAME_DEPENDENT = 1, NAME_IMPLICIT = 2 };

// A declaration of the index.
struct Name_Declaration {
    Ast *decl;      // the declaration's own node (a generic's, not a clone's, but for a tagged case's
                    // it in a generic, the guessed it of a switch with no type to go by, or the p of
                    // `P *p = null;`, C's way: the clone's that first reaches it, its shadow's or an
                    // instance's): its range is the node's, start to span_end
    Position name;  // its name, as written (a $T's after the '$', a named import's at its alias)
    s32 length;     // the name's bytes
    Name_Kind kind;
    s32 scope;      // its Name_Scope, the first of those that hold it; -1 for one in none: the top
                    // level's, a field, and the rest the header's Scopes lists
};

// A declaration a scope holds, and the place it's visible from (the
// header's Scopes).
struct Name_Visible {
    s32 declaration;  // its index in Names.declarations
    Position from;
};

// A scope (the header's Scopes).
struct Name_Scope {
    Position start, end;          // its range, from its first byte to just past its last
    s32 parent;                   // the scope around it; -1 for none: a body's outermost scope, an enum's
    Array<Name_Visible> names;    // the declarations it holds, in the order declared
};

// A place a name is written, and what it means.
struct Name_Reference {
    Position at;
    s32 length;       // the name's bytes
    s32 declaration;  // its index in Names.declarations
    u8 flags;         // Name_Flags
};

// A #load's or an #import's string, quotes included, and the file it names (Position.file).
struct Name_String {
    Position at;
    s32 length;
    s32 file;
};

// A range of a file: from `start`, its first byte, to just past its last.
struct Name_Range {
    Position start, end;
};

// The index of a checked program's names (names_build).
struct Names {
    Diagnostics *d;                       // the program's files: their paths, their texts and the
                                          // tables of their lines, made here if they aren't yet
                                          // (diag_line_starts)
    Arena arena;                          // the tables' keys
    Array<Name_Declaration> declarations;
    Array<Name_Reference> references;     // the declarations' own names are not among them
    Array<Name_String> strings;
    Array<Name_Range> unchecked;          // the #if branches never checked (the header's Unchecked)
    Array<Name_Scope> scopes;
    Table<s32> by_name;                 // a declaration's index, by its name's place and the name
    Table<s32> by_reference;              // a reference's index, by its place
};

// Builds the index of `file`, a program checked (check()), whose files are
// d's, into n, which starts zeroed ({}). It walks, in order: the generic
// procedures and structs, as written; the program's checked code, its
// procedures, #modify blocks, globals, top-level #runs, loads and
// top-level #ifs (their conditions, and their branches not taken); then
// the generic procedures' shadows (Ast_File.shadows); then, marking what it
// finds dependent, the instances of generic procedures and structs. Then
// it makes the scopes the checker kept (Ast_File.kept_scopes,
// kept_declarations), and finds the #if branches never checked. A program
// with errors is indexed as far as it was checked.
void names_build(Names *n, Ast_File *file, Diagnostics *d);

// The declaration whose name, or a reference to it, starts at `at`; -1 for
// none.
s32 names_declaration_at(Names *n, Position at);

// The comment of the declaration that starts at `start` in `text`: the run
// of lines right above its line, with no blank line between, whose first
// characters other than spaces and tabs are //, each without them and one
// space after them, joined by '\n'. Empty when there's none, and when the
// declaration doesn't start its line (a field after another on one line, a
// parameter). In arena a. It is names_comment_text of the range
// names_comment_range finds, with the line's start found by walking the
// text from its first byte, so the dump's comments read as rig lsp-check's.
String names_comment(Arena *a, String text, Position start);

// Where the comment of the declaration that starts at `start`, in file
// start.file of n's program, is (names_comment's lines): from the first
// line's // to the end of the last line, before its '\r' or '\n', in
// *from and *to, byte offsets into the file's text. False when it has
// none. The line's start is looked up in the file's table
// (diag_line_starts), made once per file, so finding every declaration's
// comment costs no more than a walk of the file (rig lsp-check's index
// holds the ranges alone: lsp_check.h).
bool names_comment_range(Names *n, Position start, s64 *from, s64 *to);

// The comment held in text's bytes from `from` to `to`
// (names_comment_range's range): each line without the spaces and tabs
// before its //, the // and one space after it, and a '\r' at its end,
// joined by '\n' (empty lines before the first that isn't are left out), in
// arena a. A language server's hover turns an index's comment into text
// with it.
String names_comment_text(Arena *a, String text, s64 from, s64 to);

// The kind's word in the dump: "procedure", "struct", "union", "enum",
// "enum member", "field", "constant", "global", "local", "parameter",
// "module", "library".
const char *names_kind(Name_Kind kind);

// The dump of what's written in file `file` (the header's), in arena a.
String names_dump(Arena *a, Names *n, s32 file);

// The dump of file `file`'s scopes (the header's), in arena a.
String names_scopes_dump(Arena *a, Names *n, s32 file);

// Checks the index's invariants on `file`, the tree it was built from:
// every node of the program (its procedures, globals, top-level #runs,
// loads and top-level #ifs, and all they hold, as ast_each_child reaches
// them, with the generics' #modify blocks and their calls' baked
// arguments) has a range on a line of its file, its end on one too (at
// most just past its line's last byte), ending at or after its start, but
// an enum member's implicit value and a #modify block's return's empty
// message, which the checker makes with no text (ast.h's span_end);
// every reference's text is its declaration's name;
// and every reference's declaration is one of the index's. False at the
// first that fails, with *why "PATH:L:C: WHAT", in n's arena.
bool names_check(Names *n, Ast_File *file, String *why);

// Frees the index; n is empty again.
void names_free(Names *n);
