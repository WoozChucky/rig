// parser.cpp: the recursive-descent parser (see parser.h for the grammar).
//
// Each parse_ function reads one rule and returns its node, or null after
// reporting an error. In a body, a null travels up to the statement it's
// in, which alone is given up: parse_statements skips it to its end and
// goes on with the next one (recover_statement), the body kept; a header's
// expression that fails, its block's '{' on its line or beginning the next,
// or, that '{' missing, its block's lines after it (block_without_brace), is
// caught at the header instead, the block read (skip_to_header_brace); a
// switch case's value that fails is caught at its case, the case and the
// switch kept (parse_switch, recover_case_value); a block whose '}' was
// forgotten before an else, a 'case' or a line left of it ends there
// (parse_statements); and a block never closed ends where the top level
// resumes, the body with it, kept too (parse_block_rest). Anywhere else, a
// null travels up to parse_declaration, which gives up on that declaration;
// parse_top_level_declaration keeps a broken entry (its name alone) and skips
// to the next one. A top-level #if whose condition fails, its branch's '{'
// found (header_brace), is given up whole, its branches with it
// (parse_if_directive); so is one whose branch's '{' is missing, or with a
// '}' too many in a branch, up to the '}' its indentation says closes it, its
// else parts with it. When only stray tokens came before a declaration on the
// same line (`*greet :: () {}`), it resumes at that declaration instead,
// without an entry, unless they were only names, which each keep one (`Box x
// :: struct {`, only_names_before). A declaration written as in C, C++, Go or
// Rust keeps each of its words so (after_words), and declarations pasted in
// column 1 into a body or a type that is closed after all are read on their
// own (pasted_in_body, closed_type_end).

#include "parser.h"

// The declarations in column 1 pasted into one body or type (Parser.pasted):
// the first token of the first, and the token after the last.
struct Pasted {
    s64 from;
    s64 end;
};

struct Parser {
    Array<Token> tokens;
    s64 next;  // index of the next token to read
    Arena *arena;
    Diagnostics *diag;
    // How deeply the code being read nests (see MAX_DEPTH):
    s32 levels;                 // the expression levels open around the next token
    s32 height;                 // the levels of the expression the last parse_ function returned
    Position expression_start;  // where the outermost expression being read starts
    s32 blocks;                 // the blocks open around the next token, top-level #if branches included
    s32 branches;               // the top-level #if branches open around the next token (also in blocks)
    s32 type_levels;            // the type levels (*, [], [N], a procedure type's '(' and an
                                // instance's) open around the next token
    s32 deepest;                // the most levels reached since take_deepest last restarted it
    s32 body_deepest;           // the most levels reached in the body being read, the body's own
                                // blocks open around each counted too, not the top-level #if
                                // branches around the body (body_blocks, reach_in_body)
    s32 anonymous;              // the anonymous members' braces open around the next token
                                // (parse_members, spec 3.19)
    // After a body or a struct's braces found never closed, or a constant or
    // a global in column 1 among a struct's indented fields (pasted_field):
    // the token where the top level resumes (parse_block_rest,
    // parse_members), or -1.
    s64 resume;
    // The token the top level last resumed at after one (p->resume), or
    // after the skipping past a declaration's error, when it may still be
    // in that declaration (read_top_level_declaration), or began one of the
    // declarations pasted into a body or a type at (p->pasted,
    // parse_top_level_declaration), or -1: an #if there isn't checked for a
    // '}' too many (parse_if_directive).
    s64 resumed_at;
    s64 declaration;  // the token the top-level declaration being read began at
    // Whether a #load named no file the parser could keep, so the program
    // lacks it (Ast_File.lost_a_file): one with no string (parse_load), one
    // where only the top level can have it (error_misplaced_load), or one
    // the recovery passed over (skip_to_next_declaration,
    // resume_after_stray_tokens, statement_end, skip_to_header_brace); or
    // whether a top-level #if was given up for a syntax error, whose
    // branches might have declared any name (parse_top_level_declaration),
    // or kept with a branch ended at an else, its '}' forgotten, whose
    // declarations might be another branch's (parse_top_level_block).
    bool lost_a_file;
    // Whether what it lacks is the file's own scope's (Ast_Scope.
    // lost_a_file): a #load's file or an #if's branches, but not an
    // #import's, whose names are its module's.
    bool lost_own_file;
    // While a statement in a body's run of column-1 declarations is read
    // (parse_block_rest): that run's loads not reported yet, to which the
    // misplaced loads in the statement's blocks are added rather than
    // reported (report_misplaced_loads); otherwise null.
    Array<Token *> *held_loads;
    // While a procedure declaration's parameter's type is read (parse_param),
    // at any depth in it but an array's count: where '$T' may declare a type
    // parameter (spec 7.11, parse_type_level).
    bool in_param_type;
    // A '$T' was read in the parameters of the procedure being read, or a
    // '$' before a parameter's name: it's generic (Ast_Proc.is_generic,
    // parse_procedure).
    bool read_a_dollar;
    // The visibility of the file's next top-level declaration (spec 2.14):
    // the last #scope_module, #scope_file or #scope_export at its top level,
    // VISIBILITY_EXPORT before any. A Parser reads one file, so each file
    // starts public (parse_top_level_declaration).
    Visibility visibility;
    // How many statements of bodies and switches' case values failed and
    // were recovered so far (recover_statement, recover_case_value),
    // blocks and switches found never closed (end_never_closed), and
    // declarations found pasted into a body (pasted_in_body): a body read
    // while it went up has a syntax error (parse_body,
    // Ast_Proc.syntax_error).
    s64 recovered;
    // The first token of the statement of a body being read, or of a
    // switch's case value, the innermost (parse_statements, parse_switch);
    // -1 outside any.
    s64 statement;
    // The expression read before the error in the statement or case value
    // being read, the innermost (keep_partial), and that statement (its
    // first token, p->statement then): what an Ast_Error keeps for an
    // editor (Ast_Error.partial). Null, and -1, until one fails so.
    Ast *partial;
    s64 partial_of;
    // The type the last variable read was declared with, read whole
    // (parse_variable), the statement it's in (p->statement then) and the
    // token after it: a declaration that fails after it, `x: Vec2 = ;`,
    // keeps it (recover_statement). Null, and -1, before any.
    Ast_Type *broken_type;
    s64 broken_type_of;
    s64 broken_type_end;
    // After a statement's header (an if's, an else's, a while's, a for's, a
    // push_context's or a body's #if's) failed with no '{' for its block
    // after it, and no block found without one (skip_to_header_brace,
    // block_without_brace): that statement (its first token, p->statement
    // then) and the token the header failed at, which the '{' is missing
    // before (statement_end). -1, -1 before any.
    s64 brace_missing_of;
    s64 brace_missing_at;
    // The first token of the block of a header whose '{' is missing, on the
    // line after it (block_without_brace), until parse_block reads the block
    // there with no '{'. -1 with none.
    s64 block_at;
    // Whether that block has its '}' (block_has_its_lines).
    bool block_closed;
    // The '{' of a header whose keyword was forgotten (`OS == .WINDOWS {`),
    // which its statement failed at (parse_statement): it's given up with
    // its blocks, as a broken #if is (statement_end, recover_statement). Or
    // the '{' of an else given up, while statement_end looks for that else's
    // end (recover_statement). -1 before any.
    s64 keyword_missing_at;
    // Whether that keyword may have been an #if, whose branches might have
    // declared any name: not before a for's range (`0..n {`), a switch's '=='
    // or a push_context's `context {`.
    bool directive_missing;
    // How many '}'s close the innermost then block of an if or an #if open
    // around the next token and the blocks around it (parse_then_block), 0
    // with none, and how many switches' cases have their statements open
    // there (parse_switch): an else in the first with too few '}'s after it
    // (else_lacks_close), or a 'case' in a block inside one of the second,
    // is that block's '}' forgotten (parse_statements). A body is never read
    // inside another's block, so they're all the body's being read.
    s32 then_level;
    s32 open_cases;
    // The defers open around the next token (parse_defer), and the blocks
    // with neither brace (parse_block), each a level of p->blocks with no
    // '}' of its own, so then_level doesn't count them.
    s32 defers;
    // Whether the body being read has a '}' missing: its '{' is closed
    // nowhere in the file (parse_body). The level of its own block then,
    // p->blocks inside it, which is what a block inside it is deeper than.
    // A statement in a block inside it left of the block's first, and at
    // or left of the column its '{' line begins at, is that block's '}'
    // forgotten (parse_statements), once: the token it was found at then,
    // and the level of that block (a switch's cases' level is its
    // braces'). An else in a switch's case that an if around the switch
    // takes sets both too, in any body, and as often as there is one: the
    // switch's '}' was forgotten before it (else_lacks_close).
    bool short_body;
    s32 body_level;
    s64 cut_at;
    s32 cut_level;
    // Whether the top-level #if being read was given up whole
    // (parse_if_directive): for an error in its condition, its branch's '{'
    // found; for a branch's or an else's '{' missing, the '}' meant to close
    // that branch found (if_end); or for a '}' too many in a branch (if_end,
    // or -1 when an else part after the later '}' has no '}').
    // parse_top_level_declaration then doesn't go back to a name its
    // condition read, as at a stray directive.
    bool if_given_up;
    // The token after a top-level #if given up whole whose branch's '{' is
    // missing, or that has a '}' too many (parse_if_directive): where
    // parse_top_level_declaration resumes; -1 otherwise.
    s64 if_end;
    // The column the line of the #if whose branch is being read begins at,
    // the innermost (parse_top_level_block); 0 outside any branch. An #if in
    // a branch is checked for a '}' too many only right of it
    // (parse_if_directive), and the lines up to that branch's '}' are its
    // only right of it, or at it after an #if in that column
    // (closes_branches_after).
    s32 branch_column;
    // The then branches of top-level #ifs open around the next token
    // (parse_then_branch): an else where a declaration starts in one, with
    // too few '}'s after it, is that branch's '}' forgotten
    // (else_after_missing_close).
    s32 open_then_branches;
    // How many branches ended at an else, their '}' forgotten, since the
    // top-level declaration being read began (p->declaration): their '{'s
    // have no '}' to come, so they don't count as open (count_open_so_far).
    s64 unclosed;
    // For each token, how many of the braces open before it the '}'s from it
    // to the end of the file close; null until asked for (closes_to_come).
    s32 *closes;
    // For each token, how many of them the '}'s before the next declaration
    // only the top level has close; null until asked for
    // (closes_before_declaration).
    s32 *closes_before;
    // The declarations in column 1 pasted into the bodies and types that are
    // closed after all (pasted_in_body, closed_type_end), not all read yet,
    // in source order: they're read after the declaration they're in
    // (parse_top_level_declaration). And whether they're being read.
    Array<Pasted> pasted;
    bool reading_pasted;
    // How far the last search for the end of such declarations got: every one
    // before this token was found to end (after_pasted).
    s64 scanned;
};

// A limit of the compiler (spec 6.1): an expression nests at most MAX_DEPTH
// levels deep, and blocks and types too. The parser, the checker and
// lowering all walk the tree recursively, a call or a few per level, on a
// stack of a fixed size (RIG_STACK_SIZE, os.h, 8 MB): without a limit, a
// file with about ten thousand nested parentheses, or a generated sum of a
// few tens of thousands of terms, crashes rig with a stack overflow and no
// message (measured with the limit raised, issue #77's review). The
// parser enforces it, so no later stage ever sees a deeper tree. 1000 levels
// fit even on the 1 MB of Windows' main thread, inside 1000 nested blocks
// (the tests build each kind of level 1000 deep, and did there before
// issue #77), so the 8 MB leave most of it to spare.
//
// An expression's levels are its tree's height: each parenthesis, prefix
// operator, cast, call, dereference (.*), field (.x), element (a[i]),
// literal and binary operator is one level above what it holds, and a
// name, a number, a string, null, size_of(T) or type_info(T) is none. So
// ((x)) is 2, - - x is 2, f(g(x)) is 2, and x + x + x is 2 too: the Pratt
// loop builds it as (x + x) + x, a left-leaning tree whose height grows
// with each operator, though the parser itself doesn't recurse to build it
// (the checker does, to check it).
//
// A type's levels are each '*', '[]', '[N]', procedure type's '(' and
// instance's '(' in it (parse_type): ***int is 3, [][4]*u8 is 3, (*int) ->
// int 2, Map(int, *u8) 2, a name none.
//
// Types and expressions nest inside each other: an array's count is an
// expression inside its '[N]' level, and size_of(T), type_info(T) and
// cast(T) read their type a level down, as a cast reads its value. The
// stages recurse through both alike, so both count against the one limit:
// from the outermost expression or type to the innermost, expression levels
// and type levels together are at most MAX_DEPTH. So
// [size_of([size_of(u8)]u8)]u8 is 4 levels, and in ***...[N]u8 with 999
// '*', N can only be a name or a number. Counted apart, a thousand of each
// alternating overflowed the stack, every stage paying for both at each
// step. p->levels and p->type_levels are the two kinds open around the next
// token, and open_levels(p) their sum. (MAX_DEPTH itself is in ast.h: the
// checker counts against it too.)
//
// A declaration's levels are the most its type or value reaches
// (p->deepest, take_deepest), kept for the checker: a declaration it needs
// is worked out inside it, a level below all of them (checker.cpp's
// open_declaration). A struct's fields and a procedure's parameters and
// results are worked out one at a time, so each type keeps its own
// (parse_whole_type). A body is worked out inside a #run that reaches it
// (checker.cpp's check_reached_body), so its levels are kept too
// (Ast_Proc.body_levels): the most its blocks and the expressions and types
// in them reach together (p->body_deepest), as the stages recurse through
// both.

static Token *peek(Parser *p, s64 ahead = 0) {
    s64 i = p->next + ahead;
    if (i >= p->tokens.count) i = p->tokens.count - 1;  // the EOF token
    return &p->tokens[i];
}

static Token *advance(Parser *p) {
    Token *t = peek(p);
    if (t->kind != TOKEN_EOF) p->next++;
    return t;
}

// "expected X, found Y" at the found token. A TOKEN_ERROR was reported by the
// lexer already: saying more about it would only repeat the same mistake.
static void error_expected(Parser *p, const char *expected) {
    Token *found = peek(p);
    if (found->kind == TOKEN_ERROR) return;
    if (found->kind == TOKEN_IDENT) {
        diag_error(p->diag, found->pos, "expected %s, found identifier '" STR_FMT "'", expected,
                   STR_ARG(found->text));
    } else {
        diag_error(p->diag, found->pos, "expected %s, found %s", expected, token_kind_name(found->kind));
    }
}

// Whether token t is the directive #name.
static bool is_directive(Token *t, const char *name) {
    return t->kind == TOKEN_DIRECTIVE && string_eq(t->text, str(name));
}

// Whether token t is #load or #import (spec 2.14), a top-level declaration
// that names another file of the program (parse_load). An #import follows
// every rule a #load does where it's misplaced, or passed over by the
// recovery, so what the comments below say of a #load they say of an
// #import too.
static bool is_load_or_import(Token *t) {
    return is_directive(t, "load") || is_directive(t, "import");
}

// Records that the program lacks the file that `t` names, if it's a #load
// or an #import: one the parser doesn't keep.
static void note_lost_load(Parser *p, Token *t) {
    if (!is_load_or_import(t)) return;
    p->lost_a_file = true;
    if (is_directive(t, "load")) p->lost_own_file = true;
}

// Whether token t is #library, #system_library or #system_framework (spec
// 7.6), which declare a C library after a name at the top level
// (parse_library).
static bool is_library_directive(Token *t) {
    return is_directive(t, "library") || is_directive(t, "system_library") || is_directive(t, "system_framework");
}

// The declaration a message about `directive`, one of the three
// (is_library_directive), gives as its example.
static const char *library_example(Token *directive) {
    if (is_directive(directive, "system_library")) return "opengl :: #system_library \"opengl32\";";
    if (is_directive(directive, "system_framework")) return "cocoa :: #system_framework \"Cocoa\";";
    return "raylib :: #library \"lib/raylib\";";
}

// A library's directive (`directive`) where a value goes, in a body or a
// global's value, at its '#': "#library can only be at the top level, as in
// raylib :: #library "lib/raylib";". A library is a
// declaration of its own, which only a file's top level makes, a top-level
// #if's branch included: a procedure calls into it, and the program links
// it, whatever runs.
static void error_misplaced_library(Parser *p, Token *directive) {
    diag_error(p->diag, directive->pos, "#" STR_FMT " can only be at the top level, as in %s",
               STR_ARG(directive->text), library_example(directive));
}

// Whether token t is #scope_module, #scope_file or #scope_export (spec
// 2.14): at a file's top level, it sets the visibility of the declarations
// after it in the file (parse_top_level_declaration). It declares nothing
// and takes no ';'. Where it's misplaced, or passed over by the recovery,
// it follows a #load's rules (below), but that it names no file, so the
// program lacks none; and one in column 1 is a top-level declaration's
// start, as a procedure's is there (starts_declaration): it can't be a
// statement or a field, so it ends a body or a struct never closed.
static bool is_scope_directive(Token *t) {
    return is_directive(t, "scope_module") || is_directive(t, "scope_file") || is_directive(t, "scope_export");
}

// Whether token t is a directive that begins a top-level declaration of its
// own (parse_declaration): #load, #import, #run or #if (spec 2.13, 2.14,
// 7.8, 4.9), or a #scope_ directive, which isn't a declaration but begins
// what follows it. After a signature, or a variable's procedure type, one
// means the declaration being read stopped short there: it begins the next
// one.
static bool is_top_level_directive(Token *t) {
    return is_load_or_import(t) || is_directive(t, "run") || is_directive(t, "if") || is_scope_directive(t);
}

// A #load (or an #import, or a #scope_ directive, `directive`) anywhere but
// where a top-level declaration starts, at its '#': "#load can only be at
// the top level", naming the directive written. The file a #load or an
// #import names isn't loaded, so the program lacks it; a #scope_ directive
// names none.
static void error_misplaced_load(Parser *p, Token *directive) {
    diag_error(p->diag, directive->pos, "#" STR_FMT " can only be at the top level", STR_ARG(directive->text));
    note_lost_load(p, directive);
}

static bool load_resumes_here(Parser *p);

// "expected X" at the next token, as error_expected says; but a #load there
// is "#load can only be at the top level" instead, as anywhere but a
// top-level declaration: where an expression, a type, a parameter, a block,
// a ';', a ')' or an operator should be. Unless the recovery resumes at it
// (load_resumes_here), which reads it as the top-level load it is: what
// was expected before it is then what's missing. A #scope_ directive is
// said the same way.
static void error_expected_or_load(Parser *p, const char *expected) {
    Token *t = peek(p);
    if ((is_load_or_import(t) || is_scope_directive(t)) && !load_resumes_here(p)) {
        error_misplaced_load(p, t);
    } else {
        error_expected(p, expected);
    }
}

// Reads a token of this kind, or reports an error and returns null.
static Token *expect(Parser *p, Token_Kind kind) {
    if (peek(p)->kind == kind) return advance(p);
    error_expected_or_load(p, token_kind_name(kind));
    return nullptr;
}

// After an error right after expression e, the operand of a '.' with no
// name after it or the left operand of a binary operator with none: e is
// what the statement read before it, which its Ast_Error keeps for an
// editor's completion (Ast_Error.partial). The first one kept is the
// innermost, as the error travels up from there: in `x := a + b.;` it's b.
static void keep_partial(Parser *p, Ast *e) {
    if (p->partial) return;
    p->partial = e;
    p->partial_of = p->statement;
}

// Where nodes end (Ast.span_end, parser.h's "Positions"): just past the
// last token read for them, set as each is made whole. A node is ended
// through ended(): parse_primary's, parse_unary's, parse_type's,
// parse_type_value's and parse_param's as they return it, each statement by
// parse_statements after its ';' (a deferred one by parse_defer), and each
// top-level declaration by parse_top_level_declaration. ended() leaves
// alone a node ended already, so an operand keeps its own end; the nodes
// made in a loop (postfix and binary operators, a literal, a block, a case,
// a field, a member) and those made of tokens read already are ended where
// they're made.

// Whether token t is a block comment never closed, a TOKEN_ERROR from its
// "/*" to the end of the file.
static bool comment_never_closed(Token *t) {
    return t->kind == TOKEN_ERROR && t->text.count >= 2 && t->text.data[0] == '/' && t->text.data[1] == '*';
}

// Just past token t: its column and its text's bytes, and the '#' a
// directive's text leaves out (lexer.h). No token spans lines, a string
// ending at its line (spec 2.10), but a block comment never closed: it ends
// where the file does, at the token after it, TOKEN_EOF (issue #425).
static Position token_end(Token *t) {
    if (comment_never_closed(t)) return t[1].pos;
    s32 width = (s32)t->text.count + (t->kind == TOKEN_DIRECTIVE ? 1 : 0);
    return {t->pos.file, t->pos.line, t->pos.col + width};
}

// Ends node just past the last token read.
static void finish(Parser *p, Ast *node) {
    node->span_end = token_end(&p->tokens[p->next - 1]);
}

// node, ended just past the last token read (finish) unless it's ended
// already; null stays null.
template<typename T>
static T *ended(Parser *p, T *node) {
    if (node && node->span_end.line == 0) finish(p, node);
    return node;
}

static Ast *parse_expression(Parser *p, int min_precedence);
static Ast *parse_unary(Parser *p);
static Ast_Type *parse_type(Parser *p);
static Ast *parse_literal(Parser *p, Ast_Type *type_expr, s32 type_height, Token *dot, Position start);
static bool parameters_follow(Parser *p, s64 open);
static bool starts_global(Parser *p);
static bool c_style_literal_follows(Parser *p);

// "this expression is nested too deeply (more than 1000 levels)", at the
// start of the outermost expression being read. Every parse_ function then
// returns null, so the rest of the expression reports nothing more, and
// the statement is given up as after any syntax error in a body, the
// declaration anywhere else.
static void report_too_deep(Parser *p) {
    diag_error(p->diag, p->expression_start, "this expression is nested too deeply (more than %d levels)",
               MAX_DEPTH);
}

// The levels open around the next token, expression and type levels
// together (MAX_DEPTH).
static s32 open_levels(Parser *p) {
    return p->levels + p->type_levels;
}

// A body's text reaches `levels` levels, its blocks and the expression or
// type there together: kept in p->body_deepest if it's the most so far,
// counted as MAX_DEPTH at most. Blocks and expressions each have a limit of
// their own, so the two together may reach twice it, which the stack still
// holds (the limit's comment above): where a #run needs such a body, it's
// worked out only at level 0, and nothing is worked out inside it. A body
// checked in its own turn isn't counted (checker.cpp's check_reached_body),
// so a body one of its #runs needs is at level 0 however deep in it the
// #run is: at most one body that isn't counted, its blocks and expressions
// up to twice the limit deep, is on the stack under the ones that are.
static void reach_in_body(Parser *p, s32 levels) {
    if (levels > MAX_DEPTH) levels = MAX_DEPTH;
    if (levels > p->body_deepest) p->body_deepest = levels;
}

// The blocks open around the next token that a body's levels count: its
// own, not the top-level #if branches around the body, which p->blocks
// counts too (for the limit, parse_top_level_block). A #run that reaches
// the body works it out from its own block, the branches not on the stack:
// a taken branch's declarations join its file's scope's top level.
static s32 body_blocks(Parser *p) {
    return p->blocks - p->branches;
}

// The text read reaches `levels` levels: kept in p->deepest if it's the most
// so far, and in p->body_deepest with the body's blocks open around it
// (body_blocks). A name read a level down by size_of, type_info or a cast
// (parse_type_below) is at that level, which the limit doesn't check, so
// it's counted as MAX_DEPTH at most: a struct it names is then too deep to
// work out there, and that's the checker's to say.
static void reach(Parser *p, s32 levels) {
    if (levels > p->deepest) p->deepest = levels;
    reach_in_body(p, body_blocks(p) + levels);
}

// The most levels reached since the last call (0 at the start): a
// declaration's levels, when called before and after reading it.
static s32 take_deepest(Parser *p) {
    s32 deepest = p->deepest;
    p->deepest = 0;
    return deepest;
}

// Opens one level of the expression being read, before reading what's
// inside it (a parenthesis's value, an operator's operand, a call's
// arguments): false, after reporting, when that's one level more than
// MAX_DEPTH allows. Checking on the way down stops the parser before its
// own recursion gets too deep; the caller closes the level (p->levels--)
// once what's inside is read, whether or not it could be. A level open
// means the tree will be at least that deep, so this never rejects an
// expression that fits.
static bool open_level(Parser *p) {
    if (open_levels(p) >= MAX_DEPTH) {
        report_too_deep(p);
        return false;
    }
    p->levels++;
    reach(p, open_levels(p));
    return true;
}

// The expression just built is `height` levels high (p->height, for its
// parent): false, after reporting, when the levels open around it and its
// own are more than MAX_DEPTH, its deepest part that far from the
// outermost expression or type. Checking on the way up catches what
// doesn't nest on the way down: a chain of binary operators, built in a
// loop. In an expression on its own, that sum is never more than the whole
// expression's height; in an array's count, the type's levels around it
// count too.
static bool set_height(Parser *p, s32 height) {
    if (open_levels(p) + height > MAX_DEPTH) {
        report_too_deep(p);
        return false;
    }
    p->height = height;
    reach(p, open_levels(p) + height);
    return true;
}

// Reads the type of a size_of, a type_info, a cast or a type value
// (parse_type_value) a level down (MAX_DEPTH): every stage goes from the
// expression into its type, so that's one more level on the way to
// whatever the type holds. The level opens unchecked: a type that's a name
// opens nothing and reaches no deeper, so size_of(int) and cast(int) x are
// fine at any depth an expression may have; parse_type checks the levels
// before each '*' or '[' it opens.
static Ast_Type *parse_type_below(Parser *p) {
    p->levels++;
    reach(p, open_levels(p) < MAX_DEPTH ? open_levels(p) : MAX_DEPTH);
    Ast_Type *type = parse_type(p);
    p->levels--;
    return type;
}

// size_of '(' type ')': the built-in that gives a type's size. The caller
// saw the name size_of and a '(' after it. Its type is a level down
// (parse_type_below), though size_of(T) is a leaf of the expression around
// it, a level of none, as a name is.
static Ast *parse_size_of(Parser *p) {
    Token *name = advance(p);
    advance(p);  // the '('
    Ast_Size_Of *size_of = ast_new<Ast_Size_Of>(p->arena, AST_SIZE_OF, name->pos);
    size_of->type_expr = parse_type_below(p);
    if (!size_of->type_expr || !expect(p, TOKEN_RPAREN)) return nullptr;
    return size_of;
}

// type_info '(' type ')': the built-in that gives the address of a type's
// description (spec 5.19), read as size_of is (parse_size_of): the caller
// saw the name type_info and a '(' after it, and its type is a level down.
static Ast *parse_type_info(Parser *p) {
    Token *name = advance(p);
    advance(p);  // the '('
    Ast_Type_Info *info = ast_new<Ast_Type_Info>(p->arena, AST_TYPE_INFO, name->pos);
    info->type_expr = parse_type_below(p);
    if (!info->type_expr || !expect(p, TOKEN_RPAREN)) return nullptr;
    return info;
}

// A type written where a value goes (spec 5.20), its Ast_Type_Value at
// `at`, its '[', its '#type' or a procedure type's alias's '('
// (parse_constant, spec 3.22): the type that follows, read a level down as
// size_of's is (parse_type_below), so it's a leaf of the expression around
// it, or the whole of an alias's value. The caller is past the '#type', or
// still at the '[' or the '(', which begins the type. A literal never
// follows one: in []int.{1} the '.' after a type value, which is no name
// (only an Ast_Name, or a call of one, an instance's, is a literal's
// type), is parse_postfix's "expected a field's name".
static Ast *parse_type_value(Parser *p, Token *at) {
    Ast_Type_Value *value = ast_new<Ast_Type_Value>(p->arena, AST_TYPE_VALUE, at->pos);
    value->type_expr = parse_type_below(p);
    return value->type_expr ? ended(p, value) : nullptr;
}

// primary = IDENT | INT | FLOAT | STRING | 'true' | 'false' | 'null' | 'context'
//         | '#caller_location' | 'size_of' '(' type ')' | 'type_info' '(' type ')'
//         | '(' expression ')' | '.' '{' fields '}' | '.' '[' values ']'
//         | '.' IDENT | '[' [expression | '..'] ']' type | '#type' type
//
// A '[' or a #type starting an expression is a type written where a value
// goes (parse_type_value, spec 5.20): []int == [..]int, #type (int) -> int.
// Which types may be values, and where, is the checker's to say; a type
// that is a name, or *X, parses as the name and the address it would be.
// A '[' that can't start a type, with a ',' in its brackets or no type
// after its ']' (c_style_literal_follows), is an array literal written as
// C writes one, [1, 2, 3] or [], and is refused at the '[': "an array
// literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]".
//
// A '.' starting an expression is a literal without its type, .{1, 2} or
// .[1, 2], which takes the type it meets (parse_literal); or, before a
// name, a member without its enum, .FREE, which takes the enum it meets
// (spec 3.18).
//
// size_of and type_info aren't keywords: each is the name followed by '(',
// whose argument is a type, not a value, so it can't be parsed as a call (a
// type such as *int isn't an expression). Without a '(' it's a name like
// any other.
//
// A #load where an expression starts (`x := #load "a.rig";`) is "#load can
// only be at the top level" rather than "expected an expression", unless
// the recovery resumes at it (error_expected_or_load). A #library, a
// #system_library or a #system_framework there (`x :: #library "lib/x";` in a body) is always
// "#library can only be at the top level", with no such exception, its
// message giving a declaration as the example (error_misplaced_library).
//
// read_primary reads it; parse_primary ends its node (ended).
static Ast *read_primary(Parser *p) {
    Token *t = peek(p);
    p->height = 0;  // a name or a literal; parentheses say otherwise below
    switch (t->kind) {
    case TOKEN_IDENT: {
        if (string_eq(t->text, str("size_of")) && peek(p, 1)->kind == TOKEN_LPAREN) return parse_size_of(p);
        if (string_eq(t->text, str("type_info")) && peek(p, 1)->kind == TOKEN_LPAREN) return parse_type_info(p);
        advance(p);
        Ast_Name *name = ast_new<Ast_Name>(p->arena, AST_NAME, t->pos);
        name->name = t->text;
        return name;
    }
    case TOKEN_INT: {
        advance(p);
        Ast_Int *number = ast_new<Ast_Int>(p->arena, AST_INT, t->pos);
        number->value = t->int_value;
        return number;
    }
    case TOKEN_FLOAT: {
        advance(p);
        Ast_Float *number = ast_new<Ast_Float>(p->arena, AST_FLOAT, t->pos);
        number->value = t->float_value;
        number->float32_value = t->float32_value;
        return number;
    }
    case TOKEN_STRING: {
        advance(p);
        Ast_String *string = ast_new<Ast_String>(p->arena, AST_STRING, t->pos);
        string->value = t->string_value;
        return string;
    }
    case TOKEN_TRUE:
    case TOKEN_FALSE: {
        advance(p);
        Ast_Bool *value = ast_new<Ast_Bool>(p->arena, AST_BOOL, t->pos);
        value->value = t->kind == TOKEN_TRUE;
        return value;
    }
    case TOKEN_NULL:
        advance(p);
        return ast_new<Ast>(p->arena, AST_NULL, t->pos);
    case TOKEN_CONTEXT:
        // The current context (spec 7.10): a keyword, so no declaration takes
        // the name. Where it may be is the checker's to say.
        advance(p);
        return ast_new<Ast>(p->arena, AST_CONTEXT, t->pos);
    case TOKEN_DIRECTIVE:
        // #caller_location (spec 7.2): the place of a call that leaves out
        // the parameter whose default it is. It's only that, which the
        // checker says, so it parses wherever an expression starts.
        if (is_directive(t, "caller_location")) {
            advance(p);
            return ast_new<Ast>(p->arena, AST_CALLER_LOCATION, t->pos);
        }
        if (is_directive(t, "type")) {
            advance(p);
            return parse_type_value(p, t);
        }
        if (is_library_directive(t)) {
            error_misplaced_library(p, t);
            return nullptr;
        }
        error_expected_or_load(p, "an expression");
        return nullptr;
    case TOKEN_LBRACKET:
        // No expression starts with a '[', so one here is a type's: [N]T,
        // []T or [..]T, read from the '[' itself; unless it can't be one,
        // [1, 2, 3] or [] (c_style_literal_follows): that's an array
        // literal written as C writes one, which Rig starts with a '.'.
        if (c_style_literal_follows(p)) {
            diag_error(p->diag, t->pos, "an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]");
            return nullptr;
        }
        return parse_type_value(p, t);
    case TOKEN_DOT:
        if (peek(p, 1)->kind == TOKEN_LBRACE || peek(p, 1)->kind == TOKEN_LBRACKET) {
            Token *dot = advance(p);
            return parse_literal(p, nullptr, 0, dot, dot->pos);
        }
        if (peek(p, 1)->kind == TOKEN_IDENT) {
            Token *dot = advance(p);
            Token *name = advance(p);
            Ast_Dot_Name *member = ast_new<Ast_Dot_Name>(p->arena, AST_DOT_NAME, dot->pos);
            member->name = name->text;
            member->name_pos = name->pos;
            return member;
        }
        error_expected(p, "an expression");
        return nullptr;
    case TOKEN_LPAREN: {
        // Parentheses only group, so they add no node (though they are a
        // level, MAX_DEPTH); the value inside starts at the '(' though, for
        // messages about the whole value, and so ends at the ')', its range
        // balanced.
        advance(p);
        if (!open_level(p)) return nullptr;
        Ast *inner = parse_expression(p, 1);
        p->levels--;
        if (!inner || !set_height(p, p->height + 1) || !expect(p, TOKEN_RPAREN)) return nullptr;
        inner->start = t->pos;
        finish(p, inner);
        return inner;
    }
    default:
        error_expected_or_load(p, "an expression");
        return nullptr;
    }
}

static Ast *parse_primary(Parser *p) {
    return ended(p, read_primary(p));
}

// fields = [field {',' field} [',']]
// field  = [IDENT '='] expression
// values = [expression {',' expression} [',']]
//
// The inside of a literal, after its '.': a struct's, T.{1, 2} or
// .{x = 1}, or an array's, T.[1, 2] or .[1, 2] (T its element type), as the
// '{' or '[' after the '.' says. A struct's values are either all named or
// all in order: "a struct literal's fields are all named or all in order,
// not both", at the first that breaks the pattern. A name is a field's only
// when '=' follows it (x == 1 is a value in order). An array's are in
// order, with no names. The literal is at its '.' and starts at `start`
// (its type's name, or the '.'); it's a level above its values, as a call
// is above its arguments, and above its type's, `type_height` (an
// instance's arguments, 0 for a name or no type), which the checker walks
// as it does the values. Which fields there are, how many elements, and
// what each value converts to, is the checker's business.
static Ast *parse_literal(Parser *p, Ast_Type *type_expr, s32 type_height, Token *dot, Position start) {
    Token *open = advance(p);  // the '{' or '['
    Ast_Literal *literal = ast_new<Ast_Literal>(p->arena, AST_LITERAL, dot->pos);
    literal->start = start;
    literal->type_expr = type_expr;
    literal->is_array = open->kind == TOKEN_LBRACKET;
    Token_Kind close = literal->is_array ? TOKEN_RBRACKET : TOKEN_RBRACE;
    s32 height = type_height;  // the highest of the type's and the values'
    while (peek(p)->kind != close) {
        Token *first = peek(p);
        bool named = !literal->is_array && first->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_EQUAL;
        bool named_before = literal->names.count > 0;
        if (literal->values.count > 0 && named != named_before) {
            diag_error(p->diag, first->pos, "a struct literal's fields are all named or all in order, not both");
            return nullptr;
        }
        if (named) {
            array_add(&literal->names, first->text);
            array_add(&literal->name_positions, first->pos);
            advance(p);  // the name
            advance(p);  // the '='
        }
        if (!open_level(p)) return nullptr;
        Ast *value = parse_expression(p, 1);
        p->levels--;
        if (!value) return nullptr;
        if (p->height > height) height = p->height;
        array_add(&literal->values, value);
        if (peek(p)->kind != TOKEN_COMMA) break;
        advance(p);
    }
    if (!expect(p, close) || !set_height(p, height + 1)) return nullptr;
    finish(p, literal);
    return literal;
}

// Whether expression e is a member of a name, written as a module's type
// is, J.Value (spec 2.14): neither the name nor the member in parentheses,
// as no type is. A member in parentheses starts at the '(' before its
// operand.
static bool module_member(Ast *e) {
    if (e->kind != AST_MEMBER) return false;
    Ast *operand = ((Ast_Member *)e)->operand;
    bool same_start = e->start.line == operand->start.line && e->start.col == operand->start.col;
    return operand->kind == AST_NAME && !ast_in_parentheses(operand) && same_start;
}

// The written type of `kind` (AST_TYPE_NAME or AST_TYPE_INSTANCE) that
// a module's member names (module_member): J.Value as parse_type reads it,
// at the member's name, starting at its qualifier and ending where the
// member does (an instance's caller ends it at its call's ')').
static Ast_Type *member_type(Parser *p, Ast_Member *member, Ast_Kind kind) {
    Ast_Name *qualifier = (Ast_Name *)member->operand;
    Ast_Type *type = ast_new<Ast_Type>(p->arena, kind, member->pos);
    type->start = qualifier->start;
    type->span_end = member->span_end;
    type->name = member->name;
    type->qualifier = qualifier->name;
    type->qualifier_pos = qualifier->pos;
    return type;
}

// postfix = primary { '(' [expression {',' expression}] ')' | '[' expression ']'
//                   | '.' '*' | '.' IDENT | '.' '{' fields '}' | '.' '[' values ']' }
//
// The postfix operators apply left to right, each to everything before it:
// f(x).* dereferences the call's result, p.*.* dereferences twice, a.b.c is
// (a.b).c, p.*.x is the field x of what p points at, and a[i].x[j] is
// ((a[i]).x)[j]. A '.' after a name and followed by '{' or '[' makes the
// name a type, of the literal that follows: a struct's (Vec2.{1, 2}), or an
// array's whose elements are of that type (int.[1, 2]); so does one after a
// call of a name, which is then a generic struct's instance (spec 3.23),
// Pair(string, int).{"ann", 36}; and so does a module's type, a member of
// a name, J.Value.{2}, or a call of one, J.Box(int).{3} (spec 2.14), a
// qualified type as parse_type reads one (module_member); after anything
// else, a name in parentheses included, (Pair)(u8, u8), (J.Value) and
// a.b.Pair(u8, u8) too, it's "expected a field's name". The lexer reads a
// '*' after a '.' alone (lexer.h), so p.*=5 is p.* = 5.
static Ast *parse_postfix(Parser *p) {
    Ast *e = parse_primary(p);
    Ast_Call *call = nullptr;  // the last call read, and where its ')' is
    Position call_end = {};
    s32 call_args_height = 0;  // ... and the most its arguments reach
    for (;;) {
        if (!e) return nullptr;
        if (peek(p)->kind == TOKEN_DOT) {
            Token *dot = advance(p);
            Token *after = peek(p);
            if (after->kind == TOKEN_STAR) {
                advance(p);
                Ast_Deref *deref = ast_new<Ast_Deref>(p->arena, AST_DEREF, dot->pos);
                deref->start = e->start;
                finish(p, deref);
                deref->operand = e;
                if (!set_height(p, p->height + 1)) return nullptr;
                e = deref;
            } else if (after->kind == TOKEN_IDENT) {
                advance(p);
                Ast_Member *member = ast_new<Ast_Member>(p->arena, AST_MEMBER, after->pos);
                member->start = e->start;
                finish(p, member);
                member->operand = e;
                member->name = after->text;
                member->index = -1;
                if (!set_height(p, p->height + 1)) return nullptr;
                e = member;
            } else if ((after->kind == TOKEN_LBRACE || after->kind == TOKEN_LBRACKET) && e->kind == AST_NAME &&
                       !ast_in_parentheses(e)) {
                // The name was a type's: T.{...}, or T.[...] with T the
                // elements' type. A type is never in parentheses, so
                // (Vec2).{1} is no literal.
                Ast_Type *type = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, e->pos);
                type->span_end = e->span_end;
                type->name = ((Ast_Name *)e)->name;
                e = parse_literal(p, type, 0, dot, e->start);
            } else if ((after->kind == TOKEN_LBRACE || after->kind == TOKEN_LBRACKET) && module_member(e)) {
                // A module's type, J.Value.{...} (spec 2.14), as a name's.
                e = parse_literal(p, member_type(p, (Ast_Member *)e, AST_TYPE_NAME), 0, dot, e->start);
            } else if ((after->kind == TOKEN_LBRACE || after->kind == TOKEN_LBRACKET) && e == call &&
                       module_member(call->callee)) {
                // A module's instance, J.Box(int).{...}, as below, but the
                // member a level the instance hasn't: its height is its
                // arguments' and its own '(' (a name's call's is the same).
                Ast_Type *type = member_type(p, (Ast_Member *)call->callee, AST_TYPE_INSTANCE);
                type->span_end = call->span_end;
                type->args = call->args;
                type->end = call_end;
                e = parse_literal(p, type, call_args_height + 1, dot, e->start);
            } else if ((after->kind == TOKEN_LBRACE || after->kind == TOKEN_LBRACKET) && e == call &&
                       call->callee->kind == AST_NAME && !ast_in_parentheses(call->callee)) {
                // The call was an instance of a generic struct, the
                // literal's type (spec 3.23): Pair(string, int).{...}, at
                // the name, its arguments the call's expressions as they
                // are, which the checker reads as types or constants
                // (check_generic.cpp's bind_struct_argument). Neither the
                // name nor the instance is in parentheses, as no type is:
                // the call is this loop's own, which nothing has put in
                // parentheses, so (Pair(u8, u8)).{} is no literal, its call
                // made by parse_primary's parentheses and so not `call`.
                // The literal keeps the call's height (p->height still).
                Ast_Type *type = ast_new<Ast_Type>(p->arena, AST_TYPE_INSTANCE, call->callee->pos);
                type->span_end = call->span_end;  // its start is the call's, the name's
                type->name = ((Ast_Name *)call->callee)->name;
                type->args = call->args;
                type->end = call_end;
                e = parse_literal(p, type, p->height, dot, e->start);
            } else {
                error_expected_or_load(p, "a field's name");
                keep_partial(p, e);
                return nullptr;
            }
            continue;
        }
        if (peek(p)->kind == TOKEN_LBRACKET) {
            // a[i]: at the '[', a level above the operand and the index,
            // as a call is above its callee and arguments.
            Ast_Index *index = ast_new<Ast_Index>(p->arena, AST_INDEX, peek(p)->pos);
            advance(p);
            index->start = e->start;
            index->operand = e;
            s32 height = p->height;  // the operand's
            if (!open_level(p)) return nullptr;
            index->index = parse_expression(p, 1);
            p->levels--;
            if (!index->index) return nullptr;
            if (p->height > height) height = p->height;
            if (!set_height(p, height + 1) || !expect(p, TOKEN_RBRACKET)) return nullptr;
            finish(p, index);
            e = index;
            continue;
        }
        if (peek(p)->kind != TOKEN_LPAREN) return e;
        call = ast_new<Ast_Call>(p->arena, AST_CALL, peek(p)->pos);
        advance(p);
        call->start = e->start;
        call->callee = e;
        s32 height = p->height;  // the callee's; the call is a level above it and its arguments
        call_args_height = 0;
        if (peek(p)->kind != TOKEN_RPAREN) {
            for (;;) {
                if (!open_level(p)) return nullptr;
                Ast *arg = parse_expression(p, 1);
                p->levels--;
                if (!arg) return nullptr;
                if (p->height > height) height = p->height;
                if (p->height > call_args_height) call_args_height = p->height;
                array_add(&call->args, arg);
                if (peek(p)->kind != TOKEN_COMMA) break;
                advance(p);
            }
        }
        if (!set_height(p, height + 1)) return nullptr;
        Token *close = expect(p, TOKEN_RPAREN);
        if (!close) return nullptr;
        call_end = close->pos;
        finish(p, call);
        e = call;
    }
}

// cast = 'cast' [',' IDENT] '(' type ')' unary
//
// The caller saw 'cast'. The modifier after the comma says which cast:
// none, the checked one; trunc, C's conversion (spec 6.4). Only trunc
// exists, so any other name is reported, at the name. The type is in
// parentheses because the value follows with nothing between: cast u8 x
// would leave no way to tell where a type such as *u8 ends.
static Ast *parse_cast(Parser *p) {
    Token *keyword = advance(p);
    Ast_Cast *cast = ast_new<Ast_Cast>(p->arena, AST_CAST, keyword->pos);
    if (peek(p)->kind == TOKEN_COMMA) {
        advance(p);
        Token *modifier = expect(p, TOKEN_IDENT);
        if (!modifier) return nullptr;
        if (!string_eq(modifier->text, str("trunc"))) {
            diag_error(p->diag, modifier->pos, "unknown cast modifier '" STR_FMT "'; the one there is is 'trunc'",
                       STR_ARG(modifier->text));
            return nullptr;
        }
        cast->is_trunc = true;
    }
    if (!expect(p, TOKEN_LPAREN)) return nullptr;
    cast->type_expr = parse_type_below(p);  // a level down, as the value is
    if (!cast->type_expr || !expect(p, TOKEN_RPAREN)) return nullptr;
    if (!open_level(p)) return nullptr;
    cast->value = parse_unary(p);
    p->levels--;
    return cast->value && set_height(p, p->height + 1) ? cast : nullptr;
}

// unary = ('-' | '~' | '!' | '*' | '..' | '#run') unary | cast | postfix
//
// A prefix operator applies to everything after it that binds tighter than
// any binary operator: -f(x) + 1 is (-(f(x))) + 1, !a && b is (!a) && b,
// and cast(s32) n % 10 is (cast(s32) n) % 10. A '*' here, where an operand
// is expected, is an address (*x + 1 is (*x) + 1); between two operands, the
// Pratt loop reads it as a multiplication (a * *b).
//
// A '..' here is a spread (spec 5.10): sum(0, ..values) passes values'
// elements as the '..' arguments of sum's '..T' parameter. Its node is an
// Ast_Spread, at the '..'. The parser takes it wherever an operand starts,
// so ..a + b is (..a) + b and x := ..xs; parses: where one may be, a
// call's last argument, is the checker's to say. Between two operands a
// '..' is no binary operator, so a range's '..' still ends the expression
// before it (0..9).
//
// #run is one too (spec 7.8), a level as the others are: #run f() + 1 runs
// f() while compiling and adds 1 to its value, and #run (f() + 1) runs the
// sum. Its node is an Ast_Run, at the '#run'. A block isn't an expression,
// so #run { ... } is only the top level's (parse_run): here the '{' is
// "expected an expression".
//
// read_unary reads it; parse_unary ends its node (ended), a cast's too.
static Ast *read_unary(Parser *p) {
    Token *op = peek(p);
    if (op->kind == TOKEN_CAST) return parse_cast(p);
    bool run = is_directive(op, "run");
    bool prefix = op->kind == TOKEN_MINUS || op->kind == TOKEN_TILDE || op->kind == TOKEN_BANG ||
                  op->kind == TOKEN_STAR || op->kind == TOKEN_DOT_DOT || run;
    if (!prefix) return parse_postfix(p);
    advance(p);
    if (!open_level(p)) return nullptr;
    Ast *operand = parse_unary(p);
    p->levels--;
    if (!operand || !set_height(p, p->height + 1)) return nullptr;
    if (run) {
        Ast_Run *node = ast_new<Ast_Run>(p->arena, AST_RUN, op->pos);
        node->operand = operand;
        return node;
    }
    if (op->kind == TOKEN_DOT_DOT) {
        Ast_Spread *spread = ast_new<Ast_Spread>(p->arena, AST_SPREAD, op->pos);
        spread->operand = operand;
        return spread;
    }
    Ast_Unary *unary = ast_new<Ast_Unary>(p->arena, AST_UNARY, op->pos);
    unary->op = op->kind;
    unary->operand = operand;
    return unary;
}

static Ast *parse_unary(Parser *p) {
    return ended(p, read_unary(p));
}

// How tightly a binary operator holds its operands, Go's levels (spec 6.1):
// the higher, the tighter. 0 for a token that isn't a binary operator, so
// an expression ends there (at a ';', a ')', a body's '{', a range's '..').
//
// The comparisons bind looser than arithmetic, so a + 1 < b compares the
// sum; & is a multiplication, as in Go, so x & 1 == 0 is (x & 1) == 0, not
// C's x & (1 == 0); and && binds tighter than ||, so a || b && c is
// a || (b && c), as in C.
static int binary_precedence(Token_Kind kind) {
    switch (kind) {
    case TOKEN_PIPE_PIPE: return 1;
    case TOKEN_AMP_AMP: return 2;
    case TOKEN_EQUAL_EQUAL:
    case TOKEN_BANG_EQUAL:
    case TOKEN_LESS:
    case TOKEN_LESS_EQUAL:
    case TOKEN_GREATER:
    case TOKEN_GREATER_EQUAL: return 3;
    case TOKEN_PLUS:
    case TOKEN_MINUS:
    case TOKEN_PIPE:
    case TOKEN_CARET: return 4;
    case TOKEN_STAR:
    case TOKEN_SLASH:
    case TOKEN_PERCENT:
    case TOKEN_SHIFT_LEFT:
    case TOKEN_SHIFT_RIGHT:
    case TOKEN_AMP: return 5;
    default: return 0;
    }
}

// expression = unary { BINARY_OPERATOR unary }, grouped by precedence.
//
// A Pratt parser (precedence climbing): one loop handles every level of
// binary operator, instead of one grammar rule per level. It reads an
// operand, then takes the binary operators that follow as long as they bind
// at least as tightly as min_precedence; each operator's right operand is
// parsed by a recursive call that only takes operators binding tighter than
// it does.
//
// a + b * c, called with min_precedence 1:
// - it reads a, and sees + (4, at least 1): it takes the +, and parses the
//   right operand with min_precedence 5;
//   - that call reads b, and sees * (5, at least 5): it takes the *, and
//     parses c with min_precedence 6; then the expression ends, so this
//     call returns b * c;
// - so the + gets b * c as its right operand: a + (b * c).
// a - b - c: the first - parses its right operand with min_precedence 5,
// which reads b and stops at the second - (4, less than 5); the loop then
// takes that - itself, with a - b as its left operand: (a - b) - c. That's
// left associativity: an operator never takes another of its own level as
// its right operand.
//
// Each binary node is a level above both its operands (MAX_DEPTH): the
// right operand is read a level down, and the node's height is one more
// than the higher of the two.
//
// An '==' right before a '{' is no operator: it ends the expression, at
// every level, since each inner call stops at it and returns to the loop
// of the one around, which then stops at it too. It's what starts a
// switch, `if x == {` (spec 6.14), which parse_if reads; a '{' starts no
// expression, so no comparison ever had one there. Where a statement
// starts, the if was forgotten (parse_statement); anywhere else, what was
// expected after the expression is found to be '==': `x := a == {` is
// "expected ';', found '=='".
static Ast *parse_expression(Parser *p, int min_precedence) {
    if (p->levels == 0) p->expression_start = peek(p)->pos;  // the outermost expression
    Ast *left = parse_unary(p);
    while (left) {
        s32 left_height = p->height;
        Token *op = peek(p);
        int precedence = binary_precedence(op->kind);
        if (precedence == 0 || precedence < min_precedence) break;
        if (op->kind == TOKEN_EQUAL_EQUAL && peek(p, 1)->kind == TOKEN_LBRACE) break;
        advance(p);
        if (!open_level(p)) return nullptr;
        s64 operand = p->next;
        Ast *right = parse_expression(p, precedence + 1);
        p->levels--;
        if (!right) {
            // Only when the right operand is missing, the error at its first
            // token: one that failed itself, `a + f(1 2)`, isn't about a.
            if (p->next == operand) keep_partial(p, left);
            return nullptr;
        }
        if (!set_height(p, (left_height > p->height ? left_height : p->height) + 1)) return nullptr;
        Ast_Binary *binary = ast_new<Ast_Binary>(p->arena, AST_BINARY, op->pos);
        binary->start = left->start;
        binary->op = op->kind;
        binary->left = left;
        binary->right = right;
        finish(p, binary);  // past the right operand's last token
        binary->end = binary->span_end;
        left = binary;
    }
    return left;
}

// Whether `after`, the token after the keyword 'operator', is what follows
// a name a declaration declares, ':', ':=', '::' or '=': a declaration of
// the name operator, which the keyword can't be (spec 2.6,
// operator_keyword_misused).
static bool after_a_name(Token_Kind after) {
    return after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_COLON_COLON || after == TOKEN_EQUAL;
}

// Whether token `i` is the keyword 'operator' starting an operator's
// declaration (spec 7.13), `operator + :: (`: followed by anything but what
// follows a name (after_a_name), or a '{', which no operator is (`#if A
// operator {`). The recovery takes one wherever it takes a procedure's
// declaration, IDENT '::' '(' ..., as the place a declaration starts.
static bool operator_at(Parser *p, s64 i) {
    if (i >= p->tokens.count || p->tokens[i].kind != TOKEN_OPERATOR) return false;
    Token_Kind after = p->tokens[i + 1].kind;  // a token follows: the last is TOKEN_EOF
    return !after_a_name(after) && after != TOKEN_LBRACE;
}

// "'operator' is a keyword; it starts an operator's declaration, as in
// operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }", at `keyword`: the
// keyword followed by what follows a name a declaration declares
// (after_a_name), a declaration of the name operator, at the top level,
// as a statement and as a parameter (spec 2.6).
static void operator_keyword_misused(Parser *p, Token *keyword) {
    diag_error(p->diag, keyword->pos,
               "'operator' is a keyword; it starts an operator's declaration, as in operator + :: (a: Vec2, b: "
               "Vec2) -> Vec2 { ... }");
}

// Whether a procedure's parameter list starts `ahead` tokens on: '(' ')',
// '(' IDENT ':', '(' IDENT ':=', '(' '..', '(' 'using' or '(' '$', or a
// parameter named operator, '(' 'operator' ':' or ':=', which parse_param
// says is a keyword (operator_keyword_misused). Any
// other '(' after '::' begins a constant's value in parentheses (N :: (1 +
// 2);). A spread starts with '..' too, but a constant's value can't be one
// (only a call's argument can), so (..) is a signature, if a wrong one:
// parse_procedure says what's wrong with it, rather than refusing a
// spread. No expression has a ':=' either, so (n := 0) is a signature too,
// whose parameter parse_param says is missing its type; nor does one start
// with 'using', which only a field or a parameter takes (spec 3.21), so
// (using e: *Entity) is a signature; nor with '$', which starts no
// expression (spec 7.11), so ($T: Type) is a signature too.
static bool procedure_follows(Parser *p, s64 ahead) {
    Token_Kind next = peek(p, ahead + 1)->kind;
    Token_Kind after = peek(p, ahead + 2)->kind;
    return peek(p, ahead)->kind == TOKEN_LPAREN &&
           (next == TOKEN_RPAREN || next == TOKEN_DOT_DOT || next == TOKEN_USING || next == TOKEN_DOLLAR ||
            ((next == TOKEN_IDENT || next == TOKEN_OPERATOR) && (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL)));
}

// Whether the '(' `ahead` tokens on, after IDENT '::', begins a procedure
// type's alias (spec 3.22), `Cb :: (code: int, name: string) -> bool;`,
// rather than a procedure or a constant's value in parentheses: the '('
// begins a signature (procedure_follows, or its ')' is followed by '->', as
// `(int) -> int`'s is), and after that ')', outside parentheses and
// brackets, a ';' comes before any '{', any directive but #c_call, the
// next declaration (an identifier starting a line, then '::') or the end,
// as variable_follows reads a variable's procedure type. So a procedure
// whose body is missing keeps being one, said where its '{' should be:
// `f :: () #caller_location;`, `f :: ()\n#run g();` and `f :: () -> int\n
// N :: 5;`, whose ';' only the next declaration reaches, are "expected
// '{'". A '(' never closed is no alias either.
static bool proc_type_alias_follows(Parser *p, s64 ahead) {
    s64 open = p->next + ahead;
    if (p->tokens[open].kind != TOKEN_LPAREN) return false;
    // The ')' that closes it.
    s64 close = -1;
    s64 depth = 0;
    for (s64 i = open; p->tokens[i].kind != TOKEN_EOF; i++) {
        Token *t = &p->tokens[i];
        bool starts_line = p->tokens[i - 1].pos.line != t->pos.line;  // open >= 2: a name and '::' came before
        if (i > open && starts_line && t->kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) {
            return false;
        }
        if (t->kind == TOKEN_LPAREN) depth++;
        if (t->kind == TOKEN_RPAREN && --depth == 0) {
            close = i;
            break;
        }
    }
    // A token follows the ')': the last one is TOKEN_EOF.
    if (close < 0 || (!procedure_follows(p, ahead) && p->tokens[close + 1].kind != TOKEN_ARROW)) return false;
    depth = 0;
    for (s64 i = close + 1; p->tokens[i].kind != TOKEN_EOF; i++) {
        Token *t = &p->tokens[i];
        bool starts_line = p->tokens[i - 1].pos.line != t->pos.line;
        if (starts_line && t->kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) return false;
        switch (t->kind) {
        case TOKEN_LPAREN:
        case TOKEN_LBRACKET: depth++; break;
        case TOKEN_RPAREN:
        case TOKEN_RBRACKET: depth--; break;
        case TOKEN_LBRACE:
            if (depth <= 0) return false;
            break;
        case TOKEN_DIRECTIVE:
            if (depth <= 0 && !is_directive(t, "c_call")) return false;
            break;
        case TOKEN_SEMICOLON:
            if (depth <= 0) return true;
            break;
        default: break;
        }
    }
    return false;
}

// Whether the token `ahead` of the next one starts a type's declaration
// after its '::': 'struct', 'union', 'enum' or 'enum_flags' (spec 3.18,
// 3.19).
static bool type_declaration_follows(Parser *p, s64 ahead) {
    Token_Kind kind = peek(p, ahead)->kind;
    return kind == TOKEN_STRUCT || kind == TOKEN_UNION || kind == TOKEN_ENUM || kind == TOKEN_ENUM_FLAGS;
}

// Whether the next tokens are a procedure's, a type's (a struct's, a
// union's or an enum's) or a library's declaration with the name in column
// 1, IDENT '::' '(' ..., IDENT '::' 'struct' (or 'union', 'enum',
// 'enum_flags') or IDENT '::' and a library's directive
// (is_library_directive), the way a top-level one starts, or a #run { in column 1: inside a body (or a
// struct's, a union's or an enum's braces), a body that was never closed.
// A constant (`N :: 5;`) isn't, in column 1 or not: it's a local constant,
// a statement of the body, and indentation means nothing to the language.
// Nor is a procedure type's alias (`Cb :: (a: int) -> int;`,
// proc_type_alias_follows), which is a constant too.
// Procedures, structs, unions, enums and libraries are declared only at the
// top level, so none can be a statement; nor can #run { ... }, which only
// the top level has (a #run in a body takes an expression, and a block
// isn't one). An #if in column 1 isn't one either: in a body it's a
// statement, unindented, as a constant may be (spec 4.9); unless a branch
// of it declares a procedure, a type or a library, or holds a #run { }
// (branch_declares_top_level), which only a top-level #if's branch can.
// An operator's declaration in column 1, `operator + :: (` (spec 7.13,
// operator_at), is one too, a procedure only the top level declares; and so
// is a #scope_ directive in column 1 (spec 2.14), which only a file's top
// level has.
static bool branch_declares_top_level(Parser *p);

static bool starts_declaration(Parser *p) {
    Token *t = peek(p);
    if (is_scope_directive(t)) return t->pos.col == 1;
    if (is_directive(t, "run")) return t->pos.col == 1 && peek(p, 1)->kind == TOKEN_LBRACE;
    if (is_directive(t, "if")) return t->pos.col == 1 && branch_declares_top_level(p);
    if (operator_at(p, p->next)) return t->pos.col == 1;
    return t->kind == TOKEN_IDENT && t->pos.col == 1 && peek(p, 1)->kind == TOKEN_COLON_COLON &&
           ((procedure_follows(p, 2) && !proc_type_alias_follows(p, 2)) || type_declaration_follows(p, 2) ||
            is_library_directive(peek(p, 2)));
}

// Whether a branch of the #if chain at the next token declares a procedure,
// a type (a struct, a union or an enum) or a library, or holds a #run { },
// right inside its braces, IDENT '::' '(' ..., IDENT '::' 'struct' (or
// 'union', 'enum', 'enum_flags'), IDENT '::' and a library's directive
// (is_library_directive), an operator's `operator + :: (` (operator_at) or
// #run '{', indented or not: no body can hold any of them (a #run in a
// body takes an expression), so it can only be a top-level #if, its
// branches holding declarations, as the writer's indentation says (an #if
// written after a body whose '}' was forgotten).
// A branch of an #if right inside a branch counts too (`#if OS == .. {
// #if DEBUG { f :: () {} } }`), at any depth: its braces are a branch's
// as well. A block in a branch isn't one, nor is anything in it, nor a
// procedure type's alias, a constant (proc_type_alias_follows).
// The chain ends at a '}' that closes a branch with no else after it, or
// at the end of the file. A brace in a condition (`#if X == .{1} {`) can
// end the look early, and the #if is then a statement, as without such a
// declaration.
static bool branch_declares_top_level(Parser *p) {
    s64 depth = 0;             // the braces open since the '#if'
    s64 branches = 0;          // how many of those are branches' (always the outermost ones)
    bool opens_branch = true;  // the next '{' opens a branch: after an #if or an else at a branch's level
    for (s64 ahead = 1; peek(p, ahead)->kind != TOKEN_EOF; ahead++) {
        Token *t = peek(p, ahead);
        bool at_branch_level = depth > 0 && depth == branches;
        if (t->kind == TOKEN_LBRACE) {
            depth++;
            if (opens_branch && depth == branches + 1) branches = depth;
            opens_branch = false;
        } else if (t->kind == TOKEN_RBRACE) {
            bool closes_branch = depth == branches;
            bool else_follows = peek(p, ahead + 1)->kind == TOKEN_ELSE;
            if (--depth <= 0 && !else_follows) return false;
            if (closes_branch) {
                branches = depth;
                opens_branch = else_follows;
            }
        } else if (at_branch_level && is_directive(t, "if")) {
            opens_branch = true;
        } else if (at_branch_level && t->kind == TOKEN_IDENT && peek(p, ahead + 1)->kind == TOKEN_COLON_COLON &&
                   ((procedure_follows(p, ahead + 2) && !proc_type_alias_follows(p, ahead + 2)) ||
                    type_declaration_follows(p, ahead + 2) || is_library_directive(peek(p, ahead + 2)))) {
            return true;
        } else if (at_branch_level && is_directive(t, "run") && peek(p, ahead + 1)->kind == TOKEN_LBRACE) {
            return true;
        } else if (at_branch_level && operator_at(p, p->next + ahead)) {
            return true;
        }
    }
    return false;
}

// The value of the constant `name` after its '::': expression ';'. The
// caller read IDENT '::' and made sure no procedure follows. A procedure
// type's alias (proc_type_alias_follows, spec 3.22) is a constant whose
// value is that procedure type, written where a value goes as `#type` would
// write it: an Ast_Type_Value at its '(', read by parse_proc_type, its
// names dropped, its '=' and '$' refused there.
static Ast *parse_constant(Parser *p, Token *name) {
    Ast_Const *constant = ast_new<Ast_Const>(p->arena, AST_CONST, name->pos);
    constant->name = name->text;
    take_deepest(p);
    constant->value = proc_type_alias_follows(p, 0) ? parse_type_value(p, peek(p)) : parse_expression(p, 1);
    constant->levels = take_deepest(p);
    constant->end = peek(p)->pos;
    if (!constant->value || !expect(p, TOKEN_SEMICOLON)) return nullptr;
    return constant;
}

// "'---' needs a type, as in x : int = ---;" at the '---' the parser is at:
// ':=' takes the variables' type from the value, and --- has none.
static void report_untyped_triple_dash(Parser *p) {
    diag_error(p->diag, peek(p)->pos, "'---' needs a type, as in x : int = ---;");
}

// The variable `name`, after its ':' or ':=' (`colons`), the same at the
// top level and in a body:
//   IDENT ':' type ['=' (expression | '---')] ';'  |  IDENT ':=' expression ';'
static Ast_Var *parse_variable(Parser *p, Token *name, Token *colons) {
    Ast_Var *var = ast_new<Ast_Var>(p->arena, AST_VAR, name->pos);
    var->name = name->text;
    take_deepest(p);
    if (colons->kind == TOKEN_COLON) {
        var->type_expr = parse_type(p);
        if (!var->type_expr) return nullptr;
        // Kept for the statement, should what follows fail (recover_statement).
        p->broken_type = var->type_expr;
        p->broken_type_of = p->statement;
        p->broken_type_end = p->next;
        if (peek(p)->kind == TOKEN_EQUAL) {
            advance(p);
            if (peek(p)->kind == TOKEN_TRIPLE_DASH) {
                advance(p);
                var->is_uninitialized = true;
            } else {
                var->value = parse_expression(p, 1);
                if (!var->value) return nullptr;
            }
        }
    } else {
        if (peek(p)->kind == TOKEN_TRIPLE_DASH) {
            report_untyped_triple_dash(p);
            return nullptr;
        }
        var->value = parse_expression(p, 1);
        if (!var->value) return nullptr;
    }
    var->levels = take_deepest(p);
    if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
    return var;
}

// declaration = IDENT ':' type ['=' (expression | '---')] ';'
//             | IDENT ':=' expression ';'
//             | IDENT '::' expression ';'
// inside a body: a local variable or constant. The caller saw IDENT and
// one of ':', ':=', '::'.
static Ast *parse_local_declaration(Parser *p) {
    Token *name = advance(p);
    Token *colons = advance(p);
    if (colons->kind != TOKEN_COLON_COLON) return parse_variable(p, name, colons);
    // `helper :: () {`: parentheses that are a signature's, not a
    // constant's value in parentheses (N :: (2 + 3) * 4;), nor a procedure
    // type's alias (Cb :: (a: int) -> int;), which is a constant.
    if (peek(p)->kind == TOKEN_LPAREN && !proc_type_alias_follows(p, 0) && parameters_follow(p, p->next)) {
        diag_error(p->diag, name->pos, "procedures can only be declared at the top level, for now");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_STRUCT) {
        diag_error(p->diag, name->pos, "structs can only be declared at the top level, for now");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_UNION) {
        diag_error(p->diag, name->pos, "unions can only be declared at the top level, for now");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_ENUM || peek(p)->kind == TOKEN_ENUM_FLAGS) {
        diag_error(p->diag, name->pos, "enums can only be declared at the top level, for now");
        return nullptr;
    }
    return parse_constant(p, name);
}

// Whether the statement starting at the next token declares several
// variables at once: IDENT {',' IDENT} ':=' with at least two names. Only
// tokens are looked at, nothing is read: `a, b = f();` (an assignment) and
// `a, f() := g();` (not names) aren't.
static bool multi_var_follows(Parser *p) {
    s64 i = 0;
    while (peek(p, i)->kind == TOKEN_IDENT && peek(p, i + 1)->kind == TOKEN_COMMA) i += 2;
    return i > 0 && peek(p, i)->kind == TOKEN_IDENT && peek(p, i + 1)->kind == TOKEN_COLON_EQUAL;
}

// multi_var = IDENT {',' IDENT} ':=' expression ';', two names or more
// (multi_var_follows said so): the variables receive the results of the
// call that is the value, in order (spec 6.7). Each name gets its own
// Ast_Var, with no value of its own; the checker gives each its type.
// After the value given to several names or targets: a ',' would begin a
// second value, as in Go's swap `a, b = b, a;` or `c, d := 1, 2;`. Several
// values come only from a call (spec 6.7), so that's the checker's message
// for `a, b = b;`, at the first value, rather than "expected ';'" at the
// comma. False after reporting it.
static bool one_value_given(Parser *p, Ast *value) {
    if (peek(p)->kind != TOKEN_COMMA) return true;
    ast_error(p->diag, value, "only a call can give several values, as in q, r := divmod(7, 2);");
    return false;
}

static Ast *parse_multi_var(Parser *p) {
    Ast_Multi_Var *multi = ast_new<Ast_Multi_Var>(p->arena, AST_MULTI_VAR, peek(p)->pos);
    for (;;) {
        Token *name = advance(p);
        Ast_Var *var = ast_new<Ast_Var>(p->arena, AST_VAR, name->pos);
        var->span_end = token_end(name);  // its name: the statement is the Ast_Multi_Var's
        var->name = name->text;
        array_add(&multi->vars, var);
        if (advance(p)->kind == TOKEN_COLON_EQUAL) break;  // else the ',' before the next name
    }
    if (peek(p)->kind == TOKEN_TRIPLE_DASH) {
        report_untyped_triple_dash(p);
        return nullptr;
    }
    multi->value = parse_expression(p, 1);
    if (!multi->value || !one_value_given(p, multi->value) || !expect(p, TOKEN_SEMICOLON)) return nullptr;
    return multi;
}

// 'return' [expression {',' expression}] ';'
// One value per result of the procedure: the checker counts them.
static Ast *parse_return(Parser *p) {
    Token *keyword = advance(p);
    Ast_Return *ret = ast_new<Ast_Return>(p->arena, AST_RETURN, keyword->pos);
    if (peek(p)->kind != TOKEN_SEMICOLON) {
        for (;;) {
            Ast *value = parse_expression(p, 1);
            if (!value) return nullptr;
            array_add(&ret->values, value);
            if (peek(p)->kind != TOKEN_COMMA) break;
            advance(p);
        }
    }
    if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
    return ret;
}

// The operators an assignment is written with: '=' and the compound ones.
static bool is_assignment_operator(Token_Kind kind) {
    switch (kind) {
    case TOKEN_EQUAL:
    case TOKEN_PLUS_EQUAL:
    case TOKEN_MINUS_EQUAL:
    case TOKEN_STAR_EQUAL:
    case TOKEN_SLASH_EQUAL:
    case TOKEN_PERCENT_EQUAL:
    case TOKEN_AMP_EQUAL:
    case TOKEN_PIPE_EQUAL:
    case TOKEN_CARET_EQUAL:
    case TOKEN_SHIFT_LEFT_EQUAL:
    case TOKEN_SHIFT_RIGHT_EQUAL: return true;
    default: return false;
    }
}

static Ast_Block *parse_block(Parser *p);
static void parse_statements(Parser *p, Ast_Block *block, bool in_case, s32 indent, s32 close, s32 column = 0,
                             s32 left = 0);
static s64 statement_end(Parser *p, s64 start, s64 failed, bool in_case, s32 close, bool brace_missing);
static Ast *recover_case_value(Parser *p, s64 start);
static void end_never_closed(Parser *p);
static bool pasted_in_body(Parser *p);
static s64 closed_type_end(Parser *p, s64 start, s64 *pasted_end);
static s64 after_words(Parser *p, s64 start);
static bool starts_foreign_declaration(Parser *p);
static bool begins_line(Parser *p, s64 i);
static s32 line_column(Parser *p, s64 i);
static bool ends_in_comment(Parser *p, s64 i);
static bool group_closes_later_on_line(Parser *p, s64 i);

// After a '{' that begins a block or a switch's cases: the column its line
// begins at, when the '{' ends its line, or 0, as a block on one line has
// none (parse_statements).
static s32 brace_indent(Parser *p) {
    if (!begins_line(p, p->next)) return 0;
    s64 line = p->next - 1;
    while (line > 0 && !begins_line(p, line)) line--;
    return p->tokens[line].pos.col;
}

// After that '{': the column its '}' goes in, when it's known
// (statement_end): the one the line its statement, or its procedure, begins
// on does, wherever the header's last line does (`if a ||` then `b {`, or
// parameters on lines of their own), or the '{''s own when it begins a
// line. 0 when the '{' doesn't end its line (`indent`, brace_indent's, is 0
// then), and after a 'case' on that line (`case 1; if m {`), whose '}' may
// be under the 'case' or right of it.
static s32 close_column(Parser *p, s32 indent) {
    if (indent == 0 || begins_line(p, p->next - 1)) return indent;
    s64 line = p->statement >= 0 ? p->statement : p->declaration;
    while (line > 0 && !begins_line(p, line)) line--;
    return p->tokens[line].kind == TOKEN_CASE ? 0 : p->tokens[line].pos.col;
}

// Whether token i starts an if, a while, a for or an #if right after a ')'
// whose '(', on the line, holds a ';': C's header is whole there, and its
// block is that one statement, with no braces, `for (int i = 0; i < 9; i++)
// if m {`, so the '{' after it is the statement's.
static bool nested_after_c_header(Parser *p, s64 i) {
    Token *t = &p->tokens[i];
    if (t->kind != TOKEN_IF && t->kind != TOKEN_WHILE && t->kind != TOKEN_FOR && !is_directive(t, "if")) return false;
    s64 open = 0;  // the ')'s, going back
    while (!begins_line(p, i)) {
        i--;
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_RPAREN) open++;
        if (kind == TOKEN_LPAREN) open--;
        if (open <= 0) return false;
        if (kind == TOKEN_SEMICOLON) return true;
    }
    return false;
}

// The '{' of the block a statement's header begins, an if's, an else's, a
// while's, a for's, a push_context's or an #if's (a top-level one's branch
// too), after the header failed at the next token, its error said: the
// first '{' from there on the same line, outside the parentheses, brackets
// and literals' braces opened from there (a '{' right after a '.' begins a
// literal), and outside those opened before it that a ')' or a ']' later on
// the line closes (group_closes_later_on_line: `if f(() { return; }, ) {`
// has the last), before any ';' outside them (but `inits` of them, below);
// or the '{' that begins the next line, when neither a ';' nor a brace left
// open ends the search before it: a '(' or a '[' left open is the header's
// own mistake (`#if x := f(1` then `{`, issue #414), and only a literal's
// '{', after its '.', begins a line in one. `body` asks for a header of a
// body's that isn't an #if's, for which two rules below differ.
// Without one, BRACE_MISSING when the line ends first, or the token the
// header failed at begins a line: the lines after the header are what its
// block, its '{' forgotten, holds (`if n > 2` then `return 1;` then `}`),
// or the statements after it; or when a '}' none of them opens is on the
// line and the statement begins it, the block on one line (`if n > 2
// return 1; }`, `if n == }`). NO_BRACE when a ';' that isn't passed over is
// on the line, or a body's line ends with one, or a '}' none of them opens
// is on the line of a statement that doesn't begin it: the statement ends
// on its line, a '}' there closing the block it's in (`push_context c;`,
// `f :: () { push_context c; }`). The top level has no statement
// (p->statement is -1), so a '}' there is never one's block's.
//
// Up to `inits` ';'s may be passed over: no condition is followed by one,
// so a ';' outside them, when what follows starts no statement
// (starts_a_statement), no operator's declaration (operator_at) and, with
// `body`, no next case of a switch, nor, at the top level, a declaration of
// its own (is_top_level_directive) or one after stray tokens
// (declaration_after_stray_tokens), ends a statement written before the
// condition, as C, C++ and Go take one (`if x := f(); x > 0 {`), or is
// stray (`#if OS == .WINDOWS; {`), and the '{' after it is still the
// block's. An #if passes one (parse_if_directive), any other header two
// (skip_to_header_brace), as C's for has: `for i := 0; i < 9; i += 1 {`. A
// ';' after those, or one followed by a declaration, a keyword's statement
// or a case (`if n > 0 x := 1; if n > 1 {`, `#if A x; while y {`, `if n
// g(); case 2; {`, `#if F :: 1; operator + :: (a: V, b: V) -> V {`, `#if F
// :: 1; #run {`, `#if F :: 1; .f :: () {`), ends the search. So does, with
// `body`, the '{' of a statement after a header whole in its parentheses
// (nested_after_c_header), when no ';' comes before it (`if m g(); else {`).
// With no '{' found, a ';' passed over still says a statement came before
// the condition, so `if x := f(); x > 0` then `g(x);` lacks its '{' as `if
// x > 0` does (issue #381). Only at the top level is it so when the line
// ends after that ';' (missing_brace_close).
static const s64 BRACE_MISSING = -1;
static const s64 NO_BRACE = -2;

static bool starts_a_statement(Parser *p, s64 i);
static s64 declaration_after_stray_tokens(Parser *p, s64 start);

static s64 header_brace(Parser *p, s64 inits = 0, bool body = false) {
    s64 failed = p->next;
    if (p->tokens[failed].kind == TOKEN_LBRACE) return failed;
    if (begins_line(p, failed)) return BRACE_MISSING;
    s64 open = 0;         // the groups and braces open, opened from `failed` on
    s64 braces = 0;       // those of them that are braces
    bool ended = false;   // a ';' came that isn't passed over: a statement of the block, or the header's own end
    bool nested = false;  // in a statement after C's header, whose '{' the next one on the line is
    s64 i = failed;
    for (; i == failed || !begins_line(p, i); i++) {
        if (body && open == 0 && nested_after_c_header(p, i)) nested = true;
        switch (p->tokens[i].kind) {
        case TOKEN_EOF: return ended ? NO_BRACE : BRACE_MISSING;
        case TOKEN_SEMICOLON:
            if (open != 0) break;
            nested = false;
            // The token after a ';' exists: the last is TOKEN_EOF.
            if (inits > 0 && !ended && !starts_a_statement(p, i + 1) &&
                !(body && p->tokens[i + 1].kind == TOKEN_CASE) && !operator_at(p, i + 1) &&
                (p->statement >= 0 ||
                 (!is_top_level_directive(&p->tokens[i + 1]) && declaration_after_stray_tokens(p, i + 1) < 0))) {
                inits--;
            } else {
                ended = true;
            }
            break;
        case TOKEN_LBRACE:
            if (!ended && open == 0 && p->tokens[i - 1].kind != TOKEN_DOT && !group_closes_later_on_line(p, i)) {
                if (!nested) return i;
                ended = true;
            }
            open++;
            braces++;
            break;
        case TOKEN_RBRACE:
            if (open == 0) return p->statement >= 0 && begins_line(p, p->statement) ? BRACE_MISSING : NO_BRACE;
            open--;
            if (braces > 0) braces--;
            break;
        case TOKEN_LPAREN:
        case TOKEN_LBRACKET: open++; break;
        case TOKEN_RPAREN:
        case TOKEN_RBRACKET:
            if (open > 0) open--;
            break;
        default: break;
        }
    }
    // Token i begins the next line.
    if (!ended && braces == 0 && p->tokens[i].kind == TOKEN_LBRACE && p->tokens[i - 1].kind != TOKEN_DOT) return i;
    if (p->statement >= 0 && open == 0 && p->tokens[i - 1].kind == TOKEN_SEMICOLON) ended = true;
    return ended ? NO_BRACE : BRACE_MISSING;
}

// After a statement's header failed at the next token, its error said:
// when its '{' is missing (`brace`, header_brace's answer, is
// BRACE_MISSING), statement_end is told so (p->brace_missing_of), for when
// the statement is given up (recover_statement). A body's #if is given up
// whole, as its branches might have declared anything, but the '}' meant
// for it is its own all the same.
static void note_missing_brace(Parser *p, s64 brace) {
    if (brace != BRACE_MISSING) return;
    p->brace_missing_of = p->statement;
    p->brace_missing_at = p->next;
}

static bool line_is_a_statement(Parser *p, s64 i);
static bool ends_on_its_line(Parser *p, s64 i);

// Whether the lines from token i on, right of the statement being read, are
// a block that lacks only its '{', or its '}' too, up to that '}' or to the
// first line at or left of the statement (p->block_closed says which). Not
// when an else comes in them, or right after, with no '}' before it, or
// ends a block with no '}': that is C's if with no braces, one mistake
// however long its chain, which is given up whole (recover_statement).
static bool block_has_its_lines(Parser *p, s64 i) {
    s32 left = p->tokens[p->statement].pos.col;
    s64 depth = 0;
    p->block_closed = true;
    for (; p->tokens[i].kind != TOKEN_EOF; i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_ELSE && p->tokens[i - 1].kind != TOKEN_RBRACE) return false;
        if (begins_line(p, i) && p->tokens[i].pos.col <= left) {
            p->block_closed = kind == TOKEN_RBRACE && p->tokens[i].pos.col == left;
            return kind != TOKEN_ELSE;
        }
        if (kind == TOKEN_LBRACE) depth++;
        if (kind == TOKEN_RBRACE && --depth < 0) return true;
    }
    p->block_closed = false;
    return true;
}

// The first token of the block of a header whose '{' is missing
// (BRACE_MISSING): the token the header, its expression begun at token
// `from`, failed at when that begins a line, or else the first of the next
// line, when that line is right of the statement, which begins its own, and
// is a statement (`if n > 2` then `return 1;`). -1 when it isn't known to be
// one, or not a block's: after a '(', a '[' or a literal's '{' the header
// left open or a value's '==', where the line may go on with the header, as
// one with a '{' before its ';' does (`while g(n) and` then `g(2) { n += 1;
// }`); in a switch, whose value follows a #complete, or whose 'case' begins
// the line; after a '}' on the header's line that nothing in it opens, the
// block's own (`if n > 2 return 1; }`), unless a '{' follows it there (`if n
// } == 2 {`); and in C's if with no braces (block_has_its_lines).
static s64 block_without_brace(Parser *p, s64 from) {
    if (p->statement < 0 || !begins_line(p, p->statement)) return -1;
    if (is_directive(&p->tokens[from - 1], "complete")) return -1;  // the header's keyword at least is before it
    s64 groups = 0;  // the header's still open
    s64 braces = 0;  // and its braces
    s64 i = from;
    for (; p->tokens[i].kind != TOKEN_EOF && (i < p->next || !begins_line(p, i)); i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) groups++;
        if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && groups > 0) groups--;
        if (kind == TOKEN_LBRACE) braces++;
        if (kind == TOKEN_RBRACE) braces--;
    }
    Token_Kind first = p->tokens[i].kind;
    if (first == TOKEN_EOF || first == TOKEN_CASE || first == TOKEN_SEMICOLON) return -1;
    bool block = groups == 0 && braces == 0 && p->tokens[i].pos.col > p->tokens[p->statement].pos.col &&
                 p->tokens[i - 1].kind != TOKEN_EQUAL_EQUAL &&
                 (starts_a_statement(p, i) || (line_is_a_statement(p, i) && ends_on_its_line(p, i)));
    return block && block_has_its_lines(p, i) ? i : -1;
}

// After a statement's header failed at the next token, its error said:
// whether the '{' of its block follows on its line, past up to two ';'s (a
// statement written before the condition, a for's two), or begins the next
// (header_brace). Then the parser goes on there, the tokens before it
// passed over (a #load among them lost, as statement_end loses one), and
// the block is read as any, so its statements are checked; only the header
// is given up, and the body has a syntax error (p->recovered). With its '{'
// missing, the block is read all the same when the next line begins it
// (block_without_brace, p->block_at). Otherwise the statement is given up
// (recover_statement); when its '{' is missing, statement_end is told so
// (note_missing_brace), and takes the lines after the header that are right
// of it, and a '}' starting a line at its column, as the block they were
// meant to be. A header whose expression begins at token `from` and failed
// on a later line than that, its first line ending with a '{', has that '{'
// for its block's, though it was read as a literal's (`if m == . {`, the
// member's name lost): the next lines are the block's statements.
static bool skip_to_header_brace(Parser *p, s64 from) {
    s64 brace = header_brace(p, 2, true);
    s64 failed = p->next;
    if (from < failed && p->tokens[from].pos.line != p->tokens[failed].pos.line) {
        s64 last = from;  // the last token on the header's first line
        while (!begins_line(p, last + 1)) last++;
        if (p->tokens[last].kind == TOKEN_LBRACE) brace = last;
    }
    if (brace == BRACE_MISSING) {
        s64 block = block_without_brace(p, from);
        if (block >= 0) p->block_at = brace = block;
    }
    if (brace < 0) {
        note_missing_brace(p, brace);
        return false;
    }
    for (s64 k = p->next; k < brace; k++) note_lost_load(p, &p->tokens[k]);
    p->next = brace;
    p->recovered++;
    return true;
}

static void add_declared(Parser *p, Ast_Error *error, Token *name);
static void declare_names(Parser *p, Ast_Error *error, s64 start, s64 end, s64 missing);

// The names a failed header, from token `from` to before the next one, would
// have declared in a statement before its condition, into error->declares
// (issue #353): those any broken statement would (declare_names: `if x :=
// f(); x > 0 {` x), its leading '('s passed over (`if (x := f(); x > 0) {`);
// and those C declares, before the first ';', a name before an '=' and
// after a type's name, a '*' or a ',' (`for (int i = 0, n = 9; ...` i and
// n), outside the groups opened after those '('s: in one it's a call's
// argument (`if f(1, n = 3) {`); and, when the ';' ends a declaration, its
// type first, one before a ',' or that ';' too, but none in a value (`for
// (int i, n = a * b; ...` i and n). A name alone before an '=' may be a typo
// for '==' (`if n = 1 {`), and so may one after a longer expression that no
// ';' ends (`if a.b * n = 4 {`, `if *n = 4 {`). All keep what they mean.
static void declare_header_names(Parser *p, Ast_Error *error, s64 from) {
    // The next token is the block's '{', or its first when that is missing
    // (p->block_at): what is from there on is the block's.
    while (from < p->next && p->tokens[from].kind == TOKEN_LPAREN) from++;
    declare_names(p, error, from, p->next, -1);
    s64 end = from;  // the first ';' or '{', or the block
    while (end < p->next && p->tokens[end].kind != TOKEN_SEMICOLON && p->tokens[end].kind != TOKEN_LBRACE) end++;
    Token_Kind second = p->tokens[from + 1].kind;
    bool ended = p->tokens[end].kind == TOKEN_SEMICOLON;
    bool declaration =
        ended && p->tokens[from].kind == TOKEN_IDENT && (second == TOKEN_IDENT || second == TOKEN_STAR);
    // In a name's value, or in an expression, which no type begins, up to the next ','.
    bool value = p->tokens[from].kind != TOKEN_IDENT;
    s64 groups = 0;  // those open
    for (s64 i = from; i < end; i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) groups++;
        if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && groups > 0) groups--;
        if (groups > 0) continue;
        Token_Kind before = p->tokens[i - 1].kind;  // the header's keyword at least
        bool typed = before == TOKEN_IDENT || before == TOKEN_STAR || before == TOKEN_COMMA;
        Token_Kind after = p->tokens[i + 1].kind;
        bool assigned = after == TOKEN_EQUAL && (ended || !value);
        bool bare = declaration && !value && (after == TOKEN_COMMA || after == TOKEN_SEMICOLON);
        if (kind == TOKEN_IDENT && typed && (assigned || bare)) add_declared(p, error, &p->tokens[i]);
        if (kind == TOKEN_COMMA) {
            value = false;
        } else if (kind != TOKEN_IDENT && kind != TOKEN_STAR) {
            value = true;
        }
    }
}

// What stands for a header's expression that failed, from token `from` to
// before the next token, once skip_to_header_brace found its block: an
// Ast_Error with no type, so the condition, what a for goes over or the
// context says nothing more, declaring the names the header would have
// (declare_header_names), and keeping the expression read before the error
// for an editor (Ast_Error.partial) when it's this statement's.
static Ast_Error *header_error(Parser *p, s64 from) {
    Ast_Error *error = ast_new<Ast_Error>(p->arena, AST_ERROR, p->tokens[from].pos);
    error->end = p->next > from ? p->tokens[p->next - 1].pos : error->pos;  // `while {` skips none
    // Its range: the tokens skipped, none for `while {`, at the '{'.
    if (p->next > from) {
        finish(p, error);
    } else {
        error->span_end = error->pos;
    }
    declare_header_names(p, error, from);
    if (p->partial && p->partial_of == p->statement) error->partial = p->partial;
    p->partial = nullptr;  // taken: a later error of the statement keeps its own
    return error;
}

static s64 names_declared_from(Parser *p, s64 i);

// The error of a header whose expression, from token `from`, was read
// whole with no '{' after it: "expected '{'", or a #load misplaced
// (error_expected_or_load). But an if's or a while's, `keyword`, whose
// expression is the first name of a ':=' declaration (`if x := f(); x > 0
// {`, `while a, b := f(); a > b {`), as C++ and Go take one, says what to
// write instead: "'if' takes only a condition; declare 'x' before it", at the
// ':=' or the ','. Not when the expression begins a line: the keyword is
// alone on the line above, its condition missing, the declaration the next
// statement (`if` then `x := f();`). A push_context, whose expression is no
// condition, has a null `keyword`.
static void error_header(Parser *p, s64 from, const char *keyword) {
    if (keyword && !begins_line(p, from) && names_declared_from(p, from) >= 0) {
        diag_error(p->diag, peek(p)->pos, "'%s' takes only a condition; declare '" STR_FMT "' before it", keyword,
                   STR_ARG(p->tokens[from].text));
    } else {
        error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
    }
}

// Before the block after a while's or a push_context's header: when the
// '{' isn't next, that's an error (error_header, which takes `keyword`),
// and the header is given up as after its own error (skip_to_header_brace),
// *skipped then set: the header's expression read whole before the tokens
// passed over (`while n 2 {` read n) is unfinished, and the caller gives it
// up too. Whether the block, its '{' or its first line, is next now.
static bool reach_header_brace(Parser *p, s64 from, bool *skipped, const char *keyword) {
    if (peek(p)->kind == TOKEN_LBRACE || p->next == p->block_at) return true;
    error_header(p, from, keyword);
    *skipped = skip_to_header_brace(p, from);
    return *skipped;
}

// The then block of an if or of a body's #if (parse_block): while it's read,
// it's the innermost one an else may end (p->then_level, parse_statements).
static Ast_Block *parse_then_block(Parser *p) {
    s32 outer = p->then_level;
    p->then_level = p->blocks - p->defers + 1;
    Ast_Block *block = parse_block(p);
    p->then_level = outer;
    return block;
}

static bool too_few_closes_in_body(Parser *p, s32 open);
static s32 closes_before_declaration(Parser *p);
static bool reported_at(Parser *p, Position pos);

// Whether an arm of an if or an #if follows the else at the next token: a
// '{', an 'if' or an '#if' does, or the else's line ends with a '{', an arm
// whose 'if' was forgotten (`else n % 3 == 0 {`).
static bool arm_follows_else(Parser *p) {
    Token_Kind after = peek(p, 1)->kind;
    if (after == TOKEN_LBRACE || after == TOKEN_IF || is_directive(peek(p, 1), "if")) return true;
    s64 last = p->next;  // the last token on the else's line
    while (p->tokens[last + 1].kind != TOKEN_EOF && !begins_line(p, last + 1)) last++;
    return p->tokens[last].kind == TOKEN_LBRACE;
}

// Whether the else at the next token shows that a '}' was forgotten before
// it: it's in the then block of an if or of a body's #if, or in a block or a
// case inside one, an arm follows it, and the '}'s after it are too few to
// close the innermost `open` blocks around it. With them all there, none was
// forgotten before the else, which is itself the mistake.
static bool else_lacks_close(Parser *p, s32 open) {
    return p->then_level > 0 && arm_follows_else(p) && too_few_closes_in_body(p, open);
}

// Whether the else at the next token, right after a block of the chain of an
// if or of a body's #if, is no part of that chain but the else of an if
// around it, whose '}' was forgotten before it (else_lacks_close). The chain
// begins at token `first`, and `arm` is the 'if' or '#if' of its last arm.
// What follows the else tells first: an if takes no `else #if`, and an #if
// no `else if`. Otherwise the column does: the else's line begins left of
// the chain's. An else on the arm's own line is the arm's, wherever that
// line begins, so a chain written on one line doesn't walk back along it at
// every arm. The '}'s are asked about last, so a program with nothing wrong
// seldom has them counted.
static bool else_of_an_outer_if(Parser *p, s64 first, Token *arm) {
    bool directive = is_directive(&p->tokens[first], "if");
    bool outer = directive ? peek(p, 1)->kind == TOKEN_IF : is_directive(peek(p, 1), "if");
    if (!outer) outer = peek(p)->pos.line != arm->pos.line && line_column(p, p->next) < line_column(p, first);
    return outer && else_lacks_close(p, p->then_level);
}

// switch = 'if' ['#complete'] expression '==' '{' {case} '}'
// case   = 'case' [expression] ';' statement* ['#through' ';']
//
// A switch (spec 6.14), from its '==' on: parse_if has read the 'if', the
// '#complete' if any (`complete`, or null) and the switched expression
// (`value`), which the '==' before the '{' ended (parse_expression).
//
// Each case's statements run up to the next 'case' or the '}'; they're read
// as a block's are (parse_statements, with the same recovery), into a block
// of their own at the 'case'. Its end is the switch's '}', where the jump
// out of the case is (spec 10.7). A `#through;` is taken only as a case's
// last statement: anything but a 'case' or the '}' after it is "#through
// must be its case's last statement", and the '}' "#through can't end the
// last case: there's no case after it", both at the '#through'. Anywhere
// else, a block inside a case included, parse_statement refuses it, and a
// 'case' too. Before the first case only a 'case' or the '}' may come:
// anything else is "expected 'case'", or a #load misplaced
// (error_expected_or_load).
//
// A case whose value or ';' fails is skipped to its end, its value an
// Ast_Error (recover_case_value), and kept, its statements read after it,
// and the cases after it: the checker gives that value no type, so the
// switch says nothing of the values no case covers, nor of a tagged
// union's members, since the broken case might have been any of them
// (spec 9.2). Any other mistake above gives the switch up, a statement
// that failed (parse_statements). The end of the file, or a declaration
// only the top level has at the start of a line (starts_declaration),
// where a 'case' or the '}' should be, before the first case or after a
// #through, means the braces were never closed: "expected '}'", the switch
// ends there, kept with the cases read, and the top level resumes there,
// as after a block never closed (parse_block_rest). So does a case's
// statements found never closed, that case the last.
//
// The '==' forgotten, a 'case' right after the '{' (`if n {` then `case
// 1;`), is "expected '=='" at the '{', and the switch read all the same
// (parse_if): the value is whole, and its cases are checked against it.
//
// In a switch in another's case, a 'case' left of the switch's first, which
// begins a line, is the other's when the '}'s after it are too few to close
// the blocks open there (too_few_closes_in_body): this switch's '}' was
// forgotten before it. "expected '}'" there, and the switch ends there, so
// it doesn't take the other's cases.
//
// The braces are one block level (MAX_DEPTH), counted at the '{' as
// parse_block counts; each case's block is inside that level, as an if's
// block is.
static Ast_Switch *parse_switch(Parser *p, Token *keyword, Token *complete, Ast *value) {
    Token *equals = peek(p)->kind == TOKEN_EQUAL_EQUAL ? advance(p) : peek(p);  // the '==', or the '{' for it
    Token *open = advance(p);                                                  // the '{'
    if (p->blocks == MAX_DEPTH) {
        diag_error(p->diag, open->pos, "blocks are nested too deeply (more than %d levels)", MAX_DEPTH);
        return nullptr;
    }
    Ast_Switch *s = ast_new<Ast_Switch>(p->arena, AST_SWITCH, keyword->pos);
    s->value = value;
    s->equals = equals->pos;
    if (complete) {
        s->is_complete = true;
        s->complete = complete->pos;
    }
    p->blocks++;
    reach_in_body(p, body_blocks(p));
    s32 indent = brace_indent(p);
    s32 close = close_column(p, indent);
    bool fine = true;
    bool cut = false;      // its '}' found forgotten, below or in a case (parse_statements' p->cut_at)
    s32 cases_column = 0;  // the first case's column, or 0 when it doesn't begin its line
    while (fine && !cut && peek(p)->kind != TOKEN_RBRACE && p->resume < 0) {
        if (peek(p)->kind != TOKEN_CASE) {
            // The end of the file, or a procedure's declaration at the
            // start of a line, means the braces were never closed, as in
            // a block (parse_block_rest): the switch ends there, with the
            // cases read, and the top level resumes there.
            if (peek(p)->kind == TOKEN_EOF || starts_declaration(p)) {
                end_never_closed(p);
            } else {
                error_expected_or_load(p, "'case'");
                fine = false;
            }
            break;
        }
        if (p->open_cases > 0 && peek(p)->pos.col < cases_column &&
            too_few_closes_in_body(p, p->blocks - p->defers)) {
            if (!reported_at(p, peek(p)->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
            p->recovered++;
            cut = true;
            break;
        }
        if (s->cases.count == 0 && begins_line(p, p->next)) cases_column = peek(p)->pos.col;
        Token *word = advance(p);  // the 'case'
        Ast_Case *k = ast_new<Ast_Case>(p->arena, AST_CASE, word->pos);
        // A value or a ';' that fails is skipped, the value an error, and
        // the case kept. The value is read as a statement of its own, for
        // what its error keeps (recover_case_value).
        s64 start = p->next;
        s64 outer_statement = p->statement;
        p->statement = start;
        p->partial = nullptr;
        bool read = true;
        if (peek(p)->kind != TOKEN_SEMICOLON) {
            k->value = parse_expression(p, 1);
            read = k->value != nullptr;
        }
        if (!read || !expect(p, TOKEN_SEMICOLON)) k->value = recover_case_value(p, start);
        p->statement = outer_statement;
        p->partial = nullptr;
        k->block = ast_new<Ast_Block>(p->arena, AST_BLOCK, word->pos);
        // Statements found never closed end the switch too (the loop's
        // p->resume), this case its last.
        // A first statement on the case's line stands right of its 'case',
        // whose column is then what a line left of ends the switch at, its
        // '}' forgotten, in a body a '}' is missing from (parse_statements'
        // `column`).
        p->open_cases++;
        parse_statements(p, k->block, true, indent, close, begins_line(p, p->next) ? 0 : word->pos.col);
        p->open_cases--;
        cut = p->cut_at == p->next && p->cut_level == p->blocks;
        if (p->resume < 0 && is_directive(peek(p), "through")) {
            Token *through = advance(p);
            k->through = through->pos;
            fine = expect(p, TOKEN_SEMICOLON) != nullptr;
            if (fine && (peek(p)->kind == TOKEN_EOF || starts_declaration(p))) {
                // The braces were never closed, as before a case above.
                end_never_closed(p);
            } else if (fine && peek(p)->kind == TOKEN_RBRACE) {
                diag_error(p->diag, through->pos, "#through can't end the last case: there's no case after it");
                fine = false;
            } else if (fine && peek(p)->kind != TOKEN_CASE) {
                diag_error(p->diag, through->pos, "#through must be its case's last statement");
                fine = false;
            }
        }
        // The case, and its statements' block, end with its last statement,
        // or its #through's ';'.
        finish(p, k);
        k->block->span_end = k->span_end;
        array_add(&s->cases, k);
    }
    p->blocks--;
    if (!fine) return nullptr;
    // Never closed, the switch ends at the token the top level resumes at,
    // with no '}' read, as a block does (parse_block_rest), or at the
    // statement or the case its '}' was found forgotten before.
    s->end = p->resume >= 0 || cut ? peek(p)->pos : advance(p)->pos;
    finish(p, s);
    for (s64 i = 0; i < s->cases.count; i++) s->cases[i]->block->end = s->end;
    return s;
}

// The chain of an if's arms, or an #if's, that starts with `first`
// (parse_if, parse_if_directive), each arm ended where the chain ends, at
// the last token read: an arm's range holds its else part, so the arms
// after it, which the statement's end (ended) never reaches. Along a loop,
// as the chain is read.
template<typename T>
static T *finish_arms(Parser *p, T *first) {
    for (Ast *arm = first; arm && arm->kind == first->kind; arm = ((T *)arm)->else_part) finish(p, arm);
    return first;
}

// if = 'if' expression block ['else' (block | if)]
//    | switch
//
// The condition is any expression. Parentheses around it are allowed, as a
// parenthesised expression, but not needed: the body's '{' ends the
// expression, since no expression goes on with a '{'. The bodies are always
// blocks, so no else can dangle: `else if` is an if as the whole else part,
// and a chain of them nests to the right.
//
// When the expression is followed by '==' and '{', which ended it
// (parse_expression), it's a switch on the whole expression (parse_switch):
// `if a && b == {` switches on a && b. A '#complete' after the 'if' is only
// a switch's: one whose expression is followed by anything else is
// "#complete is for a switch, as in if #complete x == { ... }", at it. A
// switch takes no else, its default being `case;`: an else after its '}'
// is "a switch takes no else; its 'case;' runs when no case does", at the
// else, unless a '}' was forgotten before it (else_lacks_close): it's then
// the else of an if around the switch, which ends that if's block. So does
// an else after an if's block that isn't this chain's (else_of_an_outer_if).
// The switch's message isn't said either at an else its own '}' was
// forgotten before, where "expected '}'" was (parse_statements): the switch
// is kept, and the else is the next statement, given up. `else if x == {` is
// fine: the switch is then the one statement of a block at its 'if', ending
// at its '}', which is the arm before's else part, so whatever follows an
// else-if chain sees a block there, as after `else { ... }`.
//
// A condition that fails, or one read whole with neither a '{' nor '== {'
// after it (`if n 2 {`, "expected '{'"; `if x := f(); x > 0 {`, "'if' takes
// only a condition; declare 'x' before it"), is given up alone when its
// block's '{' follows, the block read (skip_to_header_brace, header_error):
// a switch's when a '==' is right before that '{'. An else followed by
// neither an 'if' nor a '{' is "expected '{'" too, and an arm whose 'if'
// was forgotten (`else n % 3 == 0 {`), which an else may follow. A '{'
// followed by a 'case' is a switch whose '==' was forgotten: "expected
// '=='", at the '{', unless the header said its error already, and the
// switch read (parse_switch). Without its block's '{', the block is read
// when its lines say where it is (block_without_brace), and the elses after
// it as any. Otherwise the if is given up (recover_statement,
// statement_end).
//
// A chain has no limit to its length, unlike the nesting MAX_DEPTH limits:
// a generated one (a state machine's states, a table written as code) can
// have thousands of arms, and its tree is then thousands of levels deep.
// So it's read here in a loop, arm by arm, rather than by parse_if calling
// itself for each `else if`, and every stage after the parser follows the
// chain in a loop too (the checker's check_if, breaks_out_of and goes_past,
// lowering's lower_if, ast_dump): none of them uses more stack for a
// longer chain.
static Ast *parse_if(Parser *p) {
    s64 first_at = p->next;  // the chain's 'if'
    Ast_If *first = nullptr;
    Ast_If *last = nullptr;  // the arm read last, whose else part comes next
    bool lost = false;       // this arm's 'if' is missing after an else (below)
    for (;;) {
        Token *keyword = lost ? peek(p) : advance(p);  // the 'if', or what came instead
        Token *complete = !lost && is_directive(peek(p), "complete") ? advance(p) : nullptr;
        s64 from = p->next;
        Ast *condition = nullptr;
        if (lost) {
            error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
        } else {
            condition = parse_expression(p, 1);
        }
        // A condition read whole, but neither a '{' nor a switch's '== {'
        // after it (`if n 2 {`): an error (error_header), and the condition
        // is unfinished, given up too.
        bool broken = !condition;
        if (condition && peek(p)->kind != TOKEN_LBRACE &&
            !(peek(p)->kind == TOKEN_EQUAL_EQUAL && peek(p, 1)->kind == TOKEN_LBRACE)) {
            error_header(p, from, "if");
            broken = true;
        }
        if (broken) {
            // Given up, the block after it read (skip_to_header_brace); a
            // switch's, its value, when a '==' is right before the '{'.
            if (!skip_to_header_brace(p, from)) return nullptr;
            condition = header_error(p, from);
            if (p->tokens[p->next - 1].kind == TOKEN_EQUAL_EQUAL) {
                // The '==' is the switch's, given back: the error ends
                // before it, empty at its place when it skipped no more.
                p->next--;
                condition->span_end = p->next > from ? token_end(&p->tokens[p->next - 1]) : condition->pos;
            }
        }
        // A 'case' right after the '{': a switch, its '==' forgotten, said
        // unless the header's error was.
        bool lost_equals = peek(p)->kind == TOKEN_LBRACE && peek(p, 1)->kind == TOKEN_CASE;
        if (lost_equals && !broken) {
            error_expected(p, token_kind_name(TOKEN_EQUAL_EQUAL));
            p->recovered++;
        }
        if (lost_equals || (peek(p)->kind == TOKEN_EQUAL_EQUAL && peek(p, 1)->kind == TOKEN_LBRACE)) {
            Ast_Switch *s = parse_switch(p, keyword, complete, condition);
            if (!s) return nullptr;
            if (peek(p)->kind == TOKEN_ELSE && !else_lacks_close(p, p->then_level) && !reported_at(p, peek(p)->pos)) {
                diag_error(p->diag, peek(p)->pos, "a switch takes no else; its 'case;' runs when no case does");
                return nullptr;
            }
            if (!last) return s;
            Ast_Block *block = ast_new<Ast_Block>(p->arena, AST_BLOCK, keyword->pos);
            array_add(&block->statements, (Ast *)s);
            block->end = s->end;
            block->span_end = s->span_end;
            last->else_part = block;
            return finish_arms(p, first);
        }
        if (complete) {
            diag_error(p->diag, complete->pos, "#complete is for a switch, as in if #complete x == { ... }");
            return nullptr;
        }
        Ast_If *branch = ast_new<Ast_If>(p->arena, AST_IF, keyword->pos);
        if (last) last->else_part = branch;
        else first = branch;
        last = branch;
        branch->condition = condition;
        branch->then_block = parse_then_block(p);
        if (!branch->then_block) return nullptr;
        if (peek(p)->kind != TOKEN_ELSE || else_of_an_outer_if(p, first_at, keyword)) return finish_arms(p, first);
        advance(p);
        if (peek(p)->kind == TOKEN_LBRACE) break;  // else { ... }, the chain's end
        // Neither an 'if' nor a '{' after the else is "expected '{'", and
        // when its block follows (skip_to_header_brace), an arm whose 'if'
        // was forgotten (`else it % 3 == 0 {`), its condition given up, which
        // an else may follow.
        lost = peek(p)->kind != TOKEN_IF;
    }
    last->else_part = parse_block(p);
    return last->else_part ? finish_arms(p, first) : nullptr;
}

// Whether the top-level #if being read, its condition failed, is a stray
// directive in front of a declaration that takes a block (issue #322): the
// declaration the recovery would go back to on the #if's line
// (declaration_after_stray_tokens, from p->declaration) is an operator's,
// or IDENT '::' followed by what parse_declaration reads as a procedure, a
// struct, a union or an enum. The '{' found (header_brace), on the line or
// beginning the next, is then that declaration's own, not a branch's:
// `#if h :: () -> int { return 3; }` reads h.
static bool if_hides_block_declaration(Parser *p) {
    s64 at = declaration_after_stray_tokens(p, p->declaration);
    if (at < 0) return false;
    if (operator_at(p, at)) return true;
    if (p->tokens[at + 1].kind != TOKEN_COLON_COLON) return false;  // a token follows a name: the last is TOKEN_EOF
    // procedure_follows and proc_type_alias_follows look ahead of p->next.
    s64 next = p->next;
    p->next = at + 2;
    Token_Kind kind = peek(p)->kind;
    bool block = (procedure_follows(p, 0) && !proc_type_alias_follows(p, 0)) || kind == TOKEN_STRUCT ||
                 kind == TOKEN_UNION || kind == TOKEN_ENUM || kind == TOKEN_ENUM_FLAGS;
    p->next = next;
    return block;
}

static Ast_Block *parse_top_level_block(Parser *p, s32 column);

// The column the line holding token i begins at.
static s32 line_column(Parser *p, s64 i) {
    while (i > 0 && !begins_line(p, i)) i--;
    return p->tokens[i].pos.col;
}

// The token after the '}' that closes the '{' at token `open`, or the end
// of the file (its TOKEN_EOF) when none does.
static s64 after_block(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open;; i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_EOF) return i;
        if (kind == TOKEN_LBRACE) depth++;
        if (kind == TOKEN_RBRACE && --depth == 0) return i + 1;
    }
}

// The '}' that closes a top-level #if's branch whose '{' is missing, or
// (extra) the '}' a branch closed too early leaves: from token `from`, the
// first '}' that no '{' from there opens, by indentation. Lines beginning
// right of column `col` (the one the #if's line begins at) are the
// branch's; a line at col is too when not `extra` and the branch's first
// line is (unindented, as C's #ifdef is written). A line left of col, one
// at col otherwise, or the end of the file first: -1, no such '}'. With
// `extra`, only a '}' beginning a line at col is the one: a '}' beginning
// a line elsewhere ends the search (-1), and one mid-line is passed over.
// Braces are counted alone, with no rule for groups or literals: the
// branch's tokens are skipped, not read.
static s64 branch_close(Parser *p, s64 from, s32 col, bool extra) {
    s64 depth = 0;
    bool first_line = true;
    bool unindented = false;
    for (s64 i = from;; i++) {
        Token *t = &p->tokens[i];
        if (t->kind == TOKEN_EOF) return -1;
        if (depth == 0 && begins_line(p, i)) {
            if (t->kind == TOKEN_RBRACE) {
                // Left of col, it's the '}' of the branch around the #if's.
                if (t->pos.col < col || (extra && t->pos.col != col)) return -1;
                return i;
            }
            if (t->pos.col < col) return -1;
            if (t->pos.col == col) {
                if (first_line && !extra) unindented = true;
                if (!unindented) return -1;
            }
            first_line = false;
        } else if (depth == 0 && t->kind == TOKEN_RBRACE && !extra) {
            return i;
        }
        if (t->kind == TOKEN_LBRACE) depth++;
        if (t->kind == TOKEN_RBRACE && depth > 0) depth--;
    }
}

// After a top-level #if's header (or an else) failed at the next token
// with no branch's '{' after it, header_brace having said `brace`
// (BRACE_MISSING or NO_BRACE): the '}' meant to close that branch
// (branch_close), or -1. When header_brace said NO_BRACE, a '}' that none
// of the line's tokens opens ended the header's line, and only that one
// counts, as the body's rule takes `if n > 2 return 1; }` (spec 9.2): after
// a ';' or a '}' after the token the header failed at, ending the line or
// followed by an else (`#if A X :: 1; } else { X :: 2; }`). Any other
// keeps the recovery as it was: #326's stray `#if N :: 5;`, `#if OS == .}`.
static s64 missing_brace_close(Parser *p, s64 brace, s32 col) {
    s64 close = branch_close(p, p->next, col, false);
    if (brace != NO_BRACE || close < 0) return close;
    // close isn't TOKEN_EOF, so the token after it exists.
    Token_Kind before = p->tokens[close - 1].kind;
    Token_Kind after = p->tokens[close + 1].kind;
    bool on_the_line = p->tokens[close].pos.line == p->tokens[p->next].pos.line;
    bool after_a_statement = close > p->next + 1 && (before == TOKEN_SEMICOLON || before == TOKEN_RBRACE);
    bool ends = begins_line(p, close + 1) || after == TOKEN_ELSE || after == TOKEN_EOF;
    return on_the_line && after_a_statement && ends ? close : -1;
}

// The '{' of an `else #if` whose condition goes on past its line, none on
// that line (if_chain_end), from token k, the next line's first, `groups`
// parentheses and brackets left open on that line: the first '{' after it
// outside them and outside literals' braces, when it ends its line, as
// skip_to_header_brace takes a header's '{' ending its first line. Before
// it, a ';' or a '}' outside them, which no condition holds, or a line
// starting a declaration means the lines are the branch's, its '{'
// missing: -1, as for a '{' that doesn't end its line.
static s64 condition_brace_after_line(Parser *p, s64 k, s64 groups) {
    for (;; k++) {
        Token *t = &p->tokens[k];
        if (t->kind == TOKEN_EOF) return -1;
        if (groups == 0 && begins_line(p, k) &&
            (starts_a_statement(p, k) || operator_at(p, k) || is_top_level_directive(t))) {
            return -1;
        }
        switch (t->kind) {
        case TOKEN_SEMICOLON:
            if (groups == 0) return -1;
            break;
        case TOKEN_LBRACE:
            if (groups == 0 && p->tokens[k - 1].kind != TOKEN_DOT) {
                return begins_line(p, k + 1) || p->tokens[k + 1].kind == TOKEN_EOF ? k : -1;
            }
            groups++;
            break;
        case TOKEN_RBRACE:
            if (groups == 0) return -1;
            groups--;
            break;
        case TOKEN_LPAREN:
        case TOKEN_LBRACKET: groups++; break;
        case TOKEN_RPAREN:
        case TOKEN_RBRACKET:
            if (groups > 0) groups--;
            break;
        default: break;
        }
    }
}

// The token after a given-up top-level #if's chain, from token i right
// after a branch's '}': past its else parts, each block matched by its
// braces (one never closed runs to the end of the file), an else's '{'
// missing found as branch_close finds the '}' (col being the column the
// #if's line begins at), and a '{' right after the '}' on its line taken
// as an else's whose else was forgotten. An `else #if`'s '{' is the first
// on its line outside parentheses and brackets, and not after a '.', which
// would make it a literal's, or with none there, one ending a later line
// its condition goes on to (condition_brace_after_line). -1 when a branch
// whose '{' is missing has no '}'.
static s64 if_chain_end(Parser *p, s64 i, s32 col) {
    for (;;) {
        if (p->tokens[i].kind == TOKEN_LBRACE && !begins_line(p, i)) {
            i = after_block(p, i);
            continue;
        }
        if (p->tokens[i].kind != TOKEN_ELSE) return i;
        i++;
        s64 brace = -1;
        if (is_directive(&p->tokens[i], "if")) {
            s64 groups = 0;
            s64 k = i + 1;
            for (; p->tokens[k].kind != TOKEN_EOF && !begins_line(p, k); k++) {
                Token_Kind kind = p->tokens[k].kind;
                if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) groups++;
                if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && groups > 0) groups--;
                if (kind == TOKEN_LBRACE && groups == 0 && p->tokens[k - 1].kind != TOKEN_DOT) {
                    brace = k;
                    break;
                }
            }
            if (brace < 0) brace = condition_brace_after_line(p, k, groups);
            if (brace < 0) {
                // Its branch starts on the next line (k).
                s64 close = branch_close(p, k, col, false);
                if (close < 0) return -1;
                i = close + 1;
                continue;
            }
        } else if (p->tokens[i].kind == TOKEN_LBRACE) {
            brace = i;
        } else {
            s64 close = branch_close(p, i, col, false);
            if (close < 0) return -1;
            i = close + 1;
            continue;
        }
        i = after_block(p, brace);
    }
}

// Whether the '}'s from token i to the end of the file close every branch
// around the #if being read (p->branches of them, none at a file's top
// level), each '{' among them taking one of them, with the lines up to the
// '}' closing the innermost still that branch's: beginning right of the
// column its #if's line begins at (p->branch_column), or at it when the
// #if's line, at col, does, the branch unindented as C's #ifdef is written.
// When they don't, the '}' found as the #if's own, closing a branch whose
// '{' is missing or following a '}' too many, was the '}' of the branch
// around it, indented with that branch's lines as some styles write a
// block's braces, and a '}' further on, after lines of the top level, a
// stray one.
static bool closes_branches_after(Parser *p, s64 i, s32 col) {
    s32 least = col > p->branch_column ? p->branch_column + 1 : col;
    s64 depth = 0;
    for (; depth > -p->branches; i++) {
        Token *t = &p->tokens[i];
        if (t->kind == TOKEN_EOF) return false;
        if (depth == 0 && begins_line(p, i) && t->kind != TOKEN_RBRACE && t->pos.col < least) return false;
        if (t->kind == TOKEN_LBRACE) depth++;
        // Past the innermost branch's '}', the lines are the branches' around it.
        if (t->kind == TOKEN_RBRACE && --depth < 0) least = 0;
    }
    return true;
}

// The token after a top-level #if given up for its branch's '{' missing
// (p->if_end), `brace` and col as missing_brace_close takes them: past the
// '}' meant to close that branch and the else parts after it
// (if_chain_end). -1 when that '}', or an else part's, isn't found, or
// when it was a branch's around the #if (closes_branches_after).
static s64 missing_brace_end(Parser *p, s64 brace, s32 col) {
    s64 close = missing_brace_close(p, brace, col);
    if (close < 0) return -1;
    s64 end = if_chain_end(p, close + 1, col);
    return end >= 0 && closes_branches_after(p, end, col) ? end : -1;
}

// Whether the top-level #if chain just read, which began at token if_at at a
// file's top level, or in a branch right of the column the branch's #if's
// line begins at (parse_if_directive), was closed early by a '}' too many:
// lines right of the column its line begins at follow it, up to a '}'
// beginning a line at that column (branch_close's extra). (An #if that ended
// a body, a struct or an enum whose '}' is missing, or that the skipping
// after a declaration's error resumed at while it may still be in that
// declaration, isn't checked, as the '}' its lines lead to may be theirs:
// parse_if_directive says which ones, and why.) A '}' on the
// line after a one-line #if isn't (`#if A { b: int; }` then a '}'), even
// with more after the #if on its line (`#if A { b: int; } c: int;`): lines
// must come between, or the chain's last '}' must begin a line right of the
// column, as the branch's lines do. Nor is one in a branch with no '}' after
// the later '}' to close that branch, after lines still that branch's
// (closes_branches_after): the later '}' is that branch's, its braces
// indented with its lines (`#if A {` then `    #if B {`, `        X :: 1;`,
// `        }`, `    }`). Then the chain's last '}', the one too many, is
// "'}' closes the #if's branch, but more of it follows, up to the '}' at
// PATH:L:C", naming the later '}' as "'x' is already declared at PATH:L:C"
// names a place, unless the #if said a message already (more than `said` in
// all), which is the one; the later '}' says nothing. The #if is given up
// whole, up to the later '}' and its else parts (p->if_end), as one whose
// '{' is missing is; when an else part's '}' isn't found, from the chain on
// as any declaration is (if_end -1).
static bool closed_too_early(Parser *p, s64 if_at, s64 said) {
    s32 col = line_column(p, if_at);
    s64 stray = branch_close(p, p->next, col, true);
    if (stray < 0) return false;
    s64 last = p->next - 1;  // the chain's last '}'
    bool lines_between = false;
    for (s64 k = p->next; k < stray; k++) {
        if (begins_line(p, k)) lines_between = true;
    }
    if (!lines_between && !(begins_line(p, last) && p->tokens[last].pos.col > col)) return false;
    s64 end = if_chain_end(p, stray + 1, col);
    if (!closes_branches_after(p, end >= 0 ? end : stray + 1, col)) return false;
    if (p->diag->messages.count == said) {
        Position at = p->tokens[stray].pos;
        diag_error(p->diag, p->tokens[last].pos,
                   "'}' closes the #if's branch, but more of it follows, up to the '}' at " STR_FMT ":%d:%d",
                   STR_ARG(p->diag->files[at.file].path), at.line, at.col);
    }
    p->if_end = end;
    p->if_given_up = true;
    return true;
}

// The branch of a top-level #if or of an else #if (parse_top_level_block),
// counted among those an else may end (p->open_then_branches,
// else_after_missing_close).
static Ast_Block *parse_then_branch(Parser *p, s32 column) {
    p->open_then_branches++;
    Ast_Block *block = parse_top_level_block(p, column);
    p->open_then_branches--;
    return block;
}

// How many of the braces open before the next token the '}'s from it to the
// end of the file close. The count is made once for every token, from the
// end of the file back (p->closes), so a file of many tokens that ask isn't
// read to its end at each.
static s32 closes_to_come(Parser *p) {
    s64 last = p->tokens.count - 1;  // its TOKEN_EOF
    if (!p->closes) {
        p->closes = arena_new_array<s32>(p->arena, p->tokens.count);
        for (s64 i = last - 1; i >= 0; i--) {
            s32 closes = p->closes[i + 1];
            if (p->tokens[i].kind == TOKEN_RBRACE) closes++;
            if (p->tokens[i].kind == TOKEN_LBRACE && closes > 0) closes--;
            p->closes[i] = closes;
        }
    }
    return p->closes[p->next];
}

// Whether a '}' was forgotten before the next token, an else, or is in it, a
// string never closed (give_back_closes): the '}'s from there to the end of
// the file close fewer than `open` of the braces open before it
// (closes_to_come). A block comment never closed may hold the missing ones,
// so none is said to be missing then (ends_in_comment).
static bool too_few_closes(Parser *p, s32 open) {
    return closes_to_come(p) < open && !ends_in_comment(p, p->tokens.count - 1);
}

// The same for the innermost `open` blocks around the next token in a body,
// the top-level #ifs' branches around it counted among them (p->branches).
// A '}' too many further on in the file would hide the one missing, so
// those before the next declaration only the top level has are counted on
// their own too (closes_before_declaration): they close the body's blocks,
// not the branches around it.
static bool too_few_closes_in_body(Parser *p, s32 open) {
    if (ends_in_comment(p, p->tokens.count - 1)) return false;
    return closes_to_come(p) < open || closes_before_declaration(p) < open - p->branches;
}

// Whether an else at the next token, in a top-level #if's then branch or in
// anything in one, comes after a '}' forgotten: the '}'s after it are too
// few to close every branch around it (too_few_closes, p->branches). With
// them all there, or a block comment never closed, none is said to be
// forgotten: right after the branch of an #if inside, the else is that
// #if's, and where a declaration starts it's itself the mistake, "expected
// identifier, found 'else'".
static bool else_after_missing_close(Parser *p) {
    return p->open_then_branches > 0 && peek(p)->kind == TOKEN_ELSE && too_few_closes(p, p->branches);
}

// if_directive ='#if' expression block ['else' (block | if_directive)]
//
// Conditional compilation (spec 4.9): only the branch whose condition is
// true is compiled, but the parser reads every branch alike, and which one
// is taken is decided later, by the checker in a body and by the loader at
// the top level. In a body (top_level false) the #if is a statement and
// each branch a block of statements (parse_block); at the top level it's a
// declaration of its own, in Ast_File.ifs, and each branch a block of
// top-level declarations (parse_top_level_block). Every arm of a chain is
// an Ast_If_Directive, is_top_level set at the top level.
//
// The condition is read as an if's is, and the branch's '{' ends it. An
// `else #if` is the chain's next arm, in the arm before's else part, read
// in a loop as parse_if reads `else if`, for the same reason: a generated
// chain may have thousands of arms. `else if` would make an if statement,
// compiled whatever the conditions, the else part, which is never what's
// meant: it's "an #if's else is a block or another #if, as in else #if OS
// == .LINUX { ... }", at the `if`. Anything else after the else is
// "expected '{'" (below).
//
// A condition that fails, or one read whole with more after it before the
// '{' (`#if x :: 1 {`, "expected '{'"), gives the whole #if up, its
// branches unread, since they might have declared anything (issue #277):
// a declaration or a statement in the condition, `#if F :: 1; true { X ::
// 1; }`, is one mistake, said once, and a mistake inside a branch is said
// once the condition is fixed. Its branch's '{' is looked for on its line
// as an if's is, or where the next line begins (header_brace), past one ';'
// that ends a statement written before the condition, as C++ and Go take one
// (`#if x := f(); x > 0 {`).
// - In a body, with that '{' the parser is left at it, so the statement
//   given up ends with the branches and their else parts (recover_statement,
//   statement_end); without it, statement_end is told whether the '{' is
//   missing (note_missing_brace).
// - At the top level, with that '{' the #if was given up
//   (p->if_given_up), and parse_top_level_declaration doesn't go back to a
//   name its condition read. When the condition read a declaration's name
//   on its line (declaration_after_stray_tokens), and there's no '{' or the
//   name declares a procedure, an operator, a struct, a union or an enum,
//   whose '{' is its own (if_hides_block_declaration), the #if was a stray
//   directive in front of that declaration (issue #322), which is read from
//   its name: `#if h :: () -> int { return 3; }` and `#if N :: 5;` read h
//   and N. Not when it was given up for its branch's '{' missing, that
//   branch's '}' found (below, p->if_end): `#if N :: 5` then indented lines
//   and a '}' doesn't read N. Otherwise it's given up as a broken entry all
//   the same (parse_top_level_declaration): `#if f();`.
//
// At the top level, a branch's '{' missing, after the condition or an else,
// is one mistake too (issue #362): "expected '{'", and the #if is given up
// whole, up to the '}' meant to close that branch and the else parts after
// it (p->if_end), so the other system's declarations never become the
// program's. That '}' is found by indentation (branch_close): the branch
// is the lines right of the column the chain's first #if's line begins
// at (an else's too), or every line when its first one isn't right of it,
// as C's #ifdef is written, up to the first '}' none of them opens; a '}'
// ending the header's own line after a statement closes it too
// (missing_brace_close). The else parts after it are passed by their
// braces (if_chain_end). That branch and those else parts are left unread;
// the arms before an else whose '{' is missing were read already, their
// errors said. With no such '}' before a line left of that column, a line
// at it in the indented style, or the end of the file, or with no '}'
// after the chain to close the branches around the #if
// (closes_branches_after), the #if is given up as any declaration is.
//
// A '}' too many in a branch closes the #if early. It's looked for after an
// #if at a file's top level, or in a branch right of the column the branch's
// #if's line begins at; not after one in column 1 that ended a body, a
// struct's fields or an enum's members whose '}' is missing, nor one the
// skipping after a declaration's error resumed at where the declaration
// failed, inside braces it left open, or after the declaration ran over
// lines, nor one pasted into a body or a type closed further on
// (p->resumed_at), as the '}' its lines lead to may be theirs. When
// lines right of the #if's column follow the chain up to a '}' beginning a
// line at that column, and the '}'s after that one, after lines still those
// branches', close the branches around the #if, it's said at the '}' too
// many, and the #if is given up whole as one whose '{' is missing is
// (closed_too_early): its branches were read, their errors said, and the
// lines up to that later '}' and the else parts after it are left unread.
// When an else part's '}' after it isn't found, the #if is given up as any
// declaration is. Otherwise the lines after the chain are read as top-level
// declarations, as before.
//
// In a body none of this is needed: statement_end already takes the lines
// right of a statement whose '{' is missing as its block.
static Ast *parse_if_directive(Parser *p, bool top_level) {
    s64 first_at = p->next;              // the chain's '#if'
    s64 said = p->diag->messages.count;  // the messages said before the chain
    // The column the #if's line begins at, and whether a '}' too many is
    // looked for after the chain: at a file's top level, or in a branch
    // right of the column the branch's #if's line begins at. One in that
    // column may be unindented, as C's #ifdef is written, and then the '}'
    // the indented lines after it lead to is the branch's around it. Nor
    // is one in column 1 that ended a body, a struct's fields or an enum's
    // members whose '}' is missing, one the skipping after a declaration's
    // error resumed at while it may still be in that declaration, or one
    // pasted into a body or a type closed further on (p->resumed_at): the
    // '}' its lines lead to may be theirs.
    s32 column = top_level ? line_column(p, first_at) : 0;
    bool check_closed = top_level && column > p->branch_column && first_at != p->resumed_at;
    Ast_If_Directive *first = nullptr;
    Ast_If_Directive *last = nullptr;  // the arm read last, whose else part comes next
    for (;;) {
        Token *directive = advance(p);  // the '#if'
        Ast_If_Directive *arm = ast_new<Ast_If_Directive>(p->arena, AST_IF_DIRECTIVE, directive->pos);
        arm->is_top_level = top_level;
        if (last) last->else_part = arm;
        else first = arm;
        last = arm;
        arm->condition = parse_expression(p, 1);
        bool broken = !arm->condition;
        if (!broken && peek(p)->kind != TOKEN_LBRACE) {
            error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
            broken = true;
        }
        if (broken) {
            s64 brace = header_brace(p, 1);
            if (top_level) {
                p->if_given_up = brace >= 0 && !if_hides_block_declaration(p);
                if (brace < 0 && !if_hides_block_declaration(p)) {
                    // Its branch's '{' missing: given up up to the '}'
                    // meant to close the branch and its else parts, when
                    // that '}' is found.
                    p->if_end = missing_brace_end(p, brace, column);
                    p->if_given_up = p->if_end >= 0;
                }
            } else if (brace >= 0) {
                p->next = brace;  // given up to the end of its branches (statement_end)
            } else {
                note_missing_brace(p, brace);
            }
            return nullptr;
        }
        arm->then_block = top_level ? parse_then_branch(p, column) : parse_then_block(p);
        if (!arm->then_block) return nullptr;
        // An else whose line begins left of the chain's, after a '}' forgotten,
        // is the #if's around it: its branch's '}' is the one missing. One on
        // this arm's '#if' line isn't asked about: the arm is known to be the
        // chain's, wherever its line begins, and the else beside it goes with
        // it. A chain on one line would otherwise have that line walked back
        // at every arm. In a body what follows the else tells too
        // (else_of_an_outer_if).
        Token *next = peek(p);
        bool outer = next->kind == TOKEN_ELSE;
        if (outer && top_level) {
            outer = next->pos.line != directive->pos.line && line_column(p, p->next) < column &&
                    else_after_missing_close(p);
        } else if (outer) {
            outer = else_of_an_outer_if(p, first_at, directive);
        }
        if (next->kind != TOKEN_ELSE || outer) {
            if (check_closed && closed_too_early(p, first_at, said)) return nullptr;
            return finish_arms(p, first);
        }
        advance(p);
        if (peek(p)->kind == TOKEN_IF) {
            diag_error(p->diag, peek(p)->pos,
                       "an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }");
            return nullptr;
        }
        if (!is_directive(peek(p), "if")) break;  // else { ... }, the chain's end
    }
    if (!top_level && peek(p)->kind != TOKEN_LBRACE) {
        error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
        note_missing_brace(p, header_brace(p));
        return nullptr;
    }
    if (top_level && peek(p)->kind != TOKEN_LBRACE) {
        // The else's '{' missing: given up as an #if's is.
        error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
        s64 brace = header_brace(p);
        if (brace < 0) p->if_end = missing_brace_end(p, brace, column);
        p->if_given_up = p->if_end >= 0;
        return nullptr;
    }
    last->else_part = top_level ? parse_top_level_block(p, column) : parse_block(p);
    if (!last->else_part) return nullptr;
    if (check_closed && closed_too_early(p, first_at, said)) return nullptr;
    return finish_arms(p, first);
}

// while = 'while' expression block
//
// A condition that fails, or one read whole with more after it before the
// '{' (`while n 3 {`, "expected '{'"; `while x := f(); x > 0 {`, "'while'
// takes only a condition; declare 'x' before it"), is given up alone when
// the '{' follows, or the body's lines with no '{', the body read
// (skip_to_header_brace, header_error).
static Ast *parse_while(Parser *p) {
    Token *keyword = advance(p);
    Ast_While *loop = ast_new<Ast_While>(p->arena, AST_WHILE, keyword->pos);
    s64 from = p->next;
    loop->condition = parse_expression(p, 1);
    if (!loop->condition) {
        if (!skip_to_header_brace(p, from)) return nullptr;
        loop->condition = header_error(p, from);
    }
    bool skipped = false;
    if (!reach_header_brace(p, from, &skipped, "while")) return nullptr;
    if (skipped) loop->condition = header_error(p, from);
    loop->body = parse_block(p);
    return loop->body ? loop : nullptr;
}

// One of the read-only variables a for loop declares: it (or the iterator's
// own name) and it_index, at token `at` and its range: the name, or the
// 'for' of an implicit one, which has no text of its own. The checker gives
// it its type.
static Ast_Var *loop_variable(Parser *p, String name, Token *at) {
    Ast_Var *var = ast_new<Ast_Var>(p->arena, AST_VAR, at->pos);
    var->span_end = token_end(at);
    var->name = name;
    var->is_iterator = true;
    return var;
}

// A for whose header failed after its iterator's name, if any, at token
// `from`, its error said: the loop, kept when its body is found, with its
// '{' or without (skip_to_header_brace), over an Ast_Error for the rest of
// its header (its sequence), so the iterator and it_index have no type, and
// their uses say nothing more. The names the header would have declared are
// the error's too (Ast_Error.declares), the loop's to declare in its body
// (checker.cpp's check_for): those any header's would be (header_error); a
// name said to be `misnamed`, meant as the iterator's (`for i 0..9 {`), or
// followed by another name or a ',', which no expression starts with, and
// the names of the list it begins, `for v, i: a {` v and i; and the one
// C's `for (i = 0; ...` begins with. Null when no block is found.
static Ast *recover_for_header(Parser *p, Ast_For *loop, s64 from, bool misnamed = false) {
    if (!skip_to_header_brace(p, from)) return nullptr;
    Ast_Error *error = header_error(p, from);
    s64 end = p->next;  // the block's '{', or its first token when that is missing
    Token_Kind second = from + 1 < end ? p->tokens[from + 1].kind : TOKEN_EOF;
    if (p->tokens[from].kind == TOKEN_IDENT && (misnamed || second == TOKEN_IDENT || second == TOKEN_COMMA)) {
        add_declared(p, error, &p->tokens[from]);
        for (s64 k = from + 2; k < end && p->tokens[k - 1].kind == TOKEN_COMMA && p->tokens[k].kind == TOKEN_IDENT;
             k += 2) {
            add_declared(p, error, &p->tokens[k]);
        }
    }
    // Only after a '(': in `for i: int = 0; ...` the name is a type's.
    s64 first = from;
    while (p->tokens[first].kind == TOKEN_LPAREN) first++;
    if (first > from && p->tokens[first].kind == TOKEN_IDENT && p->tokens[first + 1].kind == TOKEN_EQUAL) {
        add_declared(p, error, &p->tokens[first]);
    }
    // `for : 0..n {`, the iterator's name missing, might have named any.
    error->might_declare = p->tokens[from].kind == TOKEN_COLON;
    loop->first = nullptr;
    loop->last = nullptr;
    loop->sequence = error;
    loop->body = parse_block(p);
    return loop->body ? loop : nullptr;
}

// Whether a for's header, at the next token, is C's, `for (int i = 0; i <
// 10; i++) {` or `for ; n > 0; {`: a ';' is on the line there, first or in
// the '(' the header begins with, before any '{'. No expression has a ';',
// so a valid header is never C's; those after a '{' are the body's, the
// header's ')' forgotten (`for (n { g(); }`). A token the lexer refused
// where the header's expression would stop, first after the '('s or after a
// name there (`for (@ i = 0; ...`), is the header's error, said; a later one
// is a mistake besides C's form (`for (char c = 'a'; ...`).
static bool is_c_for(Parser *p) {
    s64 open = 0;  // the '('s
    s64 first = p->next;
    while (p->tokens[first].kind == TOKEN_LPAREN) first++;
    s64 stop = p->tokens[first].kind == TOKEN_IDENT ? first + 1 : first;  // where an expression may stop
    for (s64 i = p->next; !begins_line(p, i); i++) {
        switch (p->tokens[i].kind) {
        case TOKEN_SEMICOLON: return true;
        case TOKEN_LBRACE:
        case TOKEN_EOF: return false;
        case TOKEN_ERROR:
            if (i <= stop) return false;
            break;
        case TOKEN_LPAREN: open++; break;
        case TOKEN_RPAREN: open--; break;
        default: break;
        }
        if (open <= 0) return false;
    }
    return false;
}

// Passes over the rest of C's header for a for (is_c_for) with no '{', and
// its own '(', if any, not closed on its line, so its ';'s don't end the
// statement (statement_end): up to the next line, the first of the for's
// block (`for (int i = 0; i < 9; i++` then `g(i);`), or, before that, to a
// '}', the one that closes the block the for is in (`if n > 1 { for (n
// g(1); }`), or a ';' that a declaration, a keyword's statement or a
// switch's next case follows.
static void skip_c_for_header(Parser *p) {
    while (!begins_line(p, p->next)) {
        Token_Kind kind = peek(p)->kind;
        if (kind == TOKEN_RBRACE || kind == TOKEN_EOF) return;
        // The token after a ';' exists: the last is TOKEN_EOF.
        if (kind == TOKEN_SEMICOLON && (starts_a_statement(p, p->next + 1) || peek(p, 1)->kind == TOKEN_CASE)) return;
        advance(p);
    }
}

// for = 'for' ['*'] [IDENT ':'] expression ['..' expression] block
//
// C's header, with ';'s (is_c_for), is "'for' goes over a range or a
// sequence, as in for i: 0..9", at its first token after the iterator's
// name, if any. With its ')' not on its line, its body's '{' is in the '('
// still open (`for (int i = 0; i < 10; i++ {`), found by asking past the
// '('s (header_brace); with no '{' either, the header ends where
// skip_c_for_header says.
//
// The first expression is a whole one, which stops at the '..' since that
// isn't a binary operator: `for a + 1..n` starts at a + 1. After it:
// - '..': a range, whose last end follows;
// - the body's '{': what the loop goes over, its sequence (an array, a
//   view or a string; the checker says whether it is one);
// - with no iterator named, a name and then anything else but a #load or
//   an '==' before a '{' (`for i 0..9`, `for x in 0..9`): the name was
//   meant as the iterator's, and its ':' is missing: "expected ':' after
//   the iterator's name, as in for i: 0..9", at what came instead;
// - otherwise, "expected '..' or the loop's '{'", or a #load misplaced
//   (error_expected_or_load).
// A '*' right after 'for' makes the iterator a pointer to each element
// (`for * a`); a range takes none, which the checker says. A header that
// fails, its block's '{' after it, or its lines with no '{', is given up
// alone, the body read (recover_for_header); a range's last end read whole
// with more after it before the '{' is "expected '{'", and given up so too.
static Ast *parse_for(Parser *p) {
    Token *keyword = advance(p);
    Ast_For *loop = ast_new<Ast_For>(p->arena, AST_FOR, keyword->pos);
    if (peek(p)->kind == TOKEN_STAR) {
        advance(p);
        loop->by_pointer = true;
    }
    bool named_iterator = peek(p)->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_COLON;
    if (named_iterator) {
        Token *name = advance(p);
        advance(p);
        loop->iterator = loop_variable(p, name->text, name);
    } else {
        loop->iterator = loop_variable(p, str("it"), keyword);
    }
    loop->index = loop_variable(p, str("it_index"), keyword);
    s64 from = p->next;
    if (is_c_for(p)) {
        diag_error(p->diag, peek(p)->pos, "'for' goes over a range or a sequence, as in for i: 0..9");
        if (!group_closes_later_on_line(p, from)) {
            while (peek(p)->kind == TOKEN_LPAREN) advance(p);
            if (header_brace(p, 2, true) < 0) skip_c_for_header(p);
        }
        return recover_for_header(p, loop, from);
    }
    loop->first = parse_expression(p, 1);
    if (!loop->first) return recover_for_header(p, loop, from);
    Token *after = peek(p);
    if (after->kind == TOKEN_LBRACE) {
        loop->sequence = loop->first;
        loop->first = nullptr;
        loop->body = parse_block(p);
        return loop->body ? loop : nullptr;
    }
    if (after->kind != TOKEN_DOT_DOT) {
        if (after->kind == TOKEN_ERROR) return recover_for_header(p, loop, from);  // the lexer said what's wrong
        bool switch_braces = after->kind == TOKEN_EQUAL_EQUAL && peek(p, 1)->kind == TOKEN_LBRACE;
        bool misnamed = !named_iterator && loop->first->kind == AST_NAME && !is_load_or_import(after) && !switch_braces;
        if (misnamed) {
            diag_error(p->diag, after->pos, "expected ':' after the iterator's name, as in for i: 0..9");
        } else {
            error_expected_or_load(p, "'..' or the loop's '{'");
        }
        return recover_for_header(p, loop, from, misnamed);
    }
    loop->dots = advance(p)->pos;
    loop->last = parse_expression(p, 1);
    if (!loop->last) return recover_for_header(p, loop, from);
    if (peek(p)->kind != TOKEN_LBRACE) {
        error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
        return recover_for_header(p, loop, from);  // the range read is unfinished too
    }
    loop->body = parse_block(p);
    return loop->body ? loop : nullptr;
}

// 'break' ';' and 'continue' ';'. The loop each one leaves or goes on with
// is the checker's to find.
static Ast *parse_jump(Parser *p) {
    Token *keyword = advance(p);
    Ast_Kind kind = keyword->kind == TOKEN_BREAK ? AST_BREAK : AST_CONTINUE;
    Ast_Jump *jump = ast_new<Ast_Jump>(p->arena, kind, keyword->pos);
    if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
    return jump;
}

static Ast *parse_statement(Parser *p);

// defer = 'defer' statement
//
// The statement runs when the block the defer is in is left (spec 6.12):
// `defer free(p);`, or a block of them, `defer { ... }`, a block being a
// statement. It's a block of its own, for every stage: the checker checks
// it in a scope of its own, and lowering lowers a copy of it as a block at
// each way out. So it's a level of the blocks' limit (MAX_DEPTH), as a
// block is, counted at the 'defer': the one too many is "blocks are nested
// too deeply", there, and `defer { ... }` is two levels.
//
// The statement can be any but a declaration: what it declared would end
// with its block, as soon as it ran, so nothing could use it. That's "a
// deferred statement can't declare anything: its block ends when it runs",
// at the declaration's first name, after it's read; the defer is then
// given up, as a statement after any syntax error, but the names it
// declared are declared (recover_statement). A declaration inside a deferred
// block, if or #if is that block's, and fine. return, break and continue
// parse, and the checker refuses them where they'd leave the deferred
// statement. A procedure or a struct is refused before, as anywhere in a
// body (parse_local_declaration).
static Ast *parse_defer(Parser *p) {
    Token *keyword = advance(p);
    if (p->blocks == MAX_DEPTH) {
        diag_error(p->diag, keyword->pos, "blocks are nested too deeply (more than %d levels)", MAX_DEPTH);
        return nullptr;
    }
    p->blocks++;
    p->defers++;
    reach_in_body(p, body_blocks(p));
    Ast *statement = ended(p, parse_statement(p));  // with its ';', as parse_statements ends one
    p->defers--;
    p->blocks--;
    if (!statement) return nullptr;
    if (statement->kind == AST_VAR || statement->kind == AST_CONST || statement->kind == AST_MULTI_VAR) {
        diag_error(p->diag, statement->pos, "a deferred statement can't declare anything: its block ends when it runs");
        return nullptr;
    }
    Ast_Defer *d = ast_new<Ast_Defer>(p->arena, AST_DEFER, keyword->pos);
    d->statement = statement;
    return d;
}

// push_context = 'push_context' expression block
//
// The block runs with the expression as its context (spec 6.13), and
// leaving it, by any way out, goes back to the one before. The expression is
// a whole one, which the block's '{' ends, as a while's condition is; that
// it's a Context is the checker's to say. Only a body has a block to run, so
// it's a statement of a body: at the top level parse_declaration refuses it,
// as it refuses defer. An expression that fails, or one read whole with more
// after it before the '{', is given up alone when the '{' follows, or the
// block's lines with no '{', the block read, as a while's condition is
// (skip_to_header_brace).
static Ast *parse_push_context(Parser *p) {
    Token *keyword = advance(p);
    Ast_Push_Context *push = ast_new<Ast_Push_Context>(p->arena, AST_PUSH_CONTEXT, keyword->pos);
    s64 from = p->next;
    push->context = parse_expression(p, 1);
    if (!push->context) {
        if (!skip_to_header_brace(p, from)) return nullptr;
        push->context = header_error(p, from);
    }
    bool skipped = false;
    if (!reach_header_brace(p, from, &skipped, nullptr)) return nullptr;
    if (skipped) push->context = header_error(p, from);
    push->block = parse_block(p);
    return push->block ? push : nullptr;
}

// statement = declaration | multi_var | assignment | return | block
//           | if | if_directive | while | for | 'break' ';' | 'continue' ';' | defer | push_context
//           | expression ';'
//
// A keyword starts most of them, and #if an if_directive
// (parse_if_directive), whose branches are blocks of statements here. A
// declaration starts with IDENT and then ':', ':=' or '::', which no
// expression can, and a multi_var with names separated by commas and then
// ':='. Anything else is an expression, and then an assignment if '=' or a
// compound operator follows it, or if a ',' does (several targets, which
// take only '='):
// assignment = expression ('=' | '+=' | ...) expression ';'
//            | expression ',' expression {',' expression} '=' expression ';'
//
// A 'case' or a '#through' only goes right inside a switch's braces, where
// parse_switch reads it and the statements of a case stop before it
// (parse_statements). Where a statement starts anywhere else, a block or
// an #if inside a case included, it's refused (spec 6.14), at it. So is a
// 'using' that starts one, `using e;`: Rig's using is on a field or a
// parameter (spec 3.21), never a statement of its own. So is 'operator':
// an operator is declared at the top level only (spec 7.13), "an operator
// is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) ->
// Vec2 { ... }"; or, followed by what follows a declared name, `operator
// := 1;`, a name that is a keyword (operator_keyword_misused).
//
// An expression with a '{', or a switch's '== {', where its ';' goes is a
// header with its keyword forgotten (`OS == .WINDOWS {`, its #if): "an
// expression takes a block only after a keyword, as in if x > 0 { ... }",
// at the '{' or the '==', and it's given up with its block and that one's
// elses (p->keyword_missing_at). After a call, the one expression a ';'
// makes a statement (spec 6.3), a '{' is "expected ';'" instead, as that
// may be what is missing; and one that begins the line after it is a block
// of the body's own, the call's ';' forgotten (`f()` then `{`), unless an
// else follows that block. An expression with a '..' there is a for's range,
// which nothing else has: "expected ';', found '..'", and it's given up with
// its block too, when the '{' is on its line or begins the next.
static Ast *parse_statement(Parser *p) {
    Token *t = peek(p);
    if (t->kind == TOKEN_CASE) {
        diag_error(p->diag, t->pos,
                   "'case' can only be right inside a switch's braces, as in if x == { case 1; a(); }");
        return nullptr;
    }
    if (is_directive(t, "through")) {
        diag_error(p->diag, t->pos, "#through can only end a switch's case, as in case 1; a(); #through;");
        return nullptr;
    }
    if (t->kind == TOKEN_USING) {
        diag_error(p->diag, t->pos, "'using' is for a field or a parameter, as in using entity: Entity;");
        return nullptr;
    }
    if (t->kind == TOKEN_OPERATOR) {
        if (after_a_name(peek(p, 1)->kind)) {
            operator_keyword_misused(p, t);
        } else {
            diag_error(p->diag, t->pos,
                       "an operator is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { "
                       "... }");
        }
        return nullptr;
    }
    switch (t->kind) {
    case TOKEN_LBRACE: return parse_block(p);
    case TOKEN_RETURN: return parse_return(p);
    case TOKEN_IF: return parse_if(p);
    case TOKEN_WHILE: return parse_while(p);
    case TOKEN_FOR: return parse_for(p);
    case TOKEN_BREAK:
    case TOKEN_CONTINUE: return parse_jump(p);
    case TOKEN_DEFER: return parse_defer(p);
    case TOKEN_PUSH_CONTEXT: return parse_push_context(p);
    default: break;
    }
    if (is_directive(t, "if")) return parse_if_directive(p, false);
    if (t->kind == TOKEN_IDENT) {
        Token_Kind after = peek(p, 1)->kind;
        if (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_COLON_COLON) {
            return parse_local_declaration(p);
        }
        if (multi_var_follows(p)) return parse_multi_var(p);
    }

    Ast *e = parse_expression(p, 1);
    if (!e) return nullptr;
    if (peek(p)->kind == TOKEN_COMMA) {
        // a, b = f();  The targets, then '=': a compound operator has one
        // target (a, b += f() would mean nothing clear).
        Array<Ast *> targets = {};
        array_add(&targets, e);
        while (peek(p)->kind == TOKEN_COMMA) {
            advance(p);
            Ast *target = parse_expression(p, 1);
            if (!target) return nullptr;
            array_add(&targets, target);
        }
        Token *op = expect(p, TOKEN_EQUAL);
        if (!op) return nullptr;
        Ast_Assign *assign = ast_new<Ast_Assign>(p->arena, AST_ASSIGN, op->pos);
        assign->start = e->start;  // its first target's: its range is the statement's
        assign->op = TOKEN_EQUAL;
        assign->targets = targets;
        assign->value = parse_expression(p, 1);
        if (!assign->value || !one_value_given(p, assign->value) || !expect(p, TOKEN_SEMICOLON)) return nullptr;
        return assign;
    }
    Token *op = peek(p);
    if (is_assignment_operator(op->kind)) {
        advance(p);
        Ast_Assign *assign = ast_new<Ast_Assign>(p->arena, AST_ASSIGN, op->pos);
        assign->start = e->start;  // its target's, as above
        assign->op = op->kind;
        array_add(&assign->targets, e);
        assign->value = parse_expression(p, 1);
        if (!assign->value || !expect(p, TOKEN_SEMICOLON)) return nullptr;
        return assign;
    }
    // An '==' ends an expression only before a '{' (parse_expression).
    Token *end = peek(p);
    bool is_switch = end->kind == TOKEN_EQUAL_EQUAL;
    bool is_header = is_switch || (end->kind == TOKEN_LBRACE && e->kind != AST_CALL);
    if (is_header) {
        diag_error(p->diag, end->pos, "an expression takes a block only after a keyword, as in if x > 0 { ... }");
    }
    if (is_header || !expect(p, TOKEN_SEMICOLON)) {
        bool is_range = end->kind == TOKEN_DOT_DOT;
        p->directive_missing = !is_range && !is_switch && e->kind != AST_CONTEXT;
        if (is_range) {
            s64 brace = header_brace(p, 0, true);
            if (brace >= 0) p->next = p->keyword_missing_at = brace;
            return nullptr;
        }
        if (is_switch) advance(p);
        if (peek(p)->kind == TOKEN_LBRACE && (is_header || !begins_line(p, p->next) ||
                                              p->tokens[after_block(p, p->next)].kind == TOKEN_ELSE)) {
            p->keyword_missing_at = p->next;
        }
        return nullptr;
    }
    return e;
}

// Whether the next tokens declare something in column 1 that the top level
// could also declare: a global (IDENT ':' or ':='), a constant (IDENT
// '::'), a load (#load), a run (#run) or an #if. Inside a body that's a
// local, unindented, a misplaced load, or a #run or an #if as a statement.
// (An operator's declaration in column 1 is none of these: starts_declaration,
// which parse_statements asks first, takes it as the end of the body.)
static bool declares_in_column_1(Parser *p) {
    Token *t = peek(p);
    Token_Kind after = peek(p, 1)->kind;
    return starts_global(p) || (t->kind == TOKEN_IDENT && t->pos.col == 1 && after == TOKEN_COLON_COLON) ||
           (is_top_level_directive(t) && t->pos.col == 1);
}

// A #load where a statement or a struct's field starts: "#load can only be
// at the top level", at its '#', whose token is returned for the caller to
// report (parse_block_rest and parse_members say when). Other mistakes in a
// body give their statement up (recover_statement), and among a struct's
// fields the declaration, but a load declares nothing the body or the
// struct could use, so neither loses anything by leaving it out: the
// parser skips it up to its ';' and goes on with the body or the fields,
// which are then checked.
// Without a ';', the skipping stops at the end of the load's line, or
// before a brace on it, or at the end of the file: the statement on the
// next line is kept (a variable it declares still known), the block around
// it still closes at its '}', and a body never closed is still found
// (parse_block_rest).
static Token *skip_misplaced_load(Parser *p) {
    Token *directive = advance(p);
    // A token came before the next one, the '#load' at least.
    for (Token *t = peek(p); t->kind != TOKEN_EOF && t->kind != TOKEN_LBRACE && t->kind != TOKEN_RBRACE; t = peek(p)) {
        if (p->tokens[p->next - 1].pos.line != t->pos.line) break;
        if (advance(p)->kind == TOKEN_SEMICOLON) break;
    }
    return directive;
}

// Reports the misplaced loads whose directives are in `loads`, and empties
// the list. Inside a statement of a body's run of column-1 declarations,
// they're added to the run's loads instead (p->held_loads): the statement
// may be read again at the top level, an #if's branch holding the loads,
// where they aren't misplaced (parse_block_rest).
static void report_misplaced_loads(Parser *p, Array<Token *> *loads) {
    for (s64 i = 0; i < loads->count; i++) {
        if (p->held_loads) {
            array_add(p->held_loads, (*loads)[i]);
        } else {
            error_misplaced_load(p, (*loads)[i]);
        }
    }
    array_free(loads);
}

// The statements of the block that `open` began, and its '}'.
//
// The end of the file, or a procedure's declaration at the start of a line
// (`name :: (` in column 1, `#run {`, an #if whose branch declares a
// procedure or a struct, or holds a #run { }, or a #scope_ directive in
// column 1: starts_declaration), before the '}' means the block was never
// closed: an if's '}' forgotten, say. Everything up to there has been read as
// the block's statements, globals in column 1 included, which belong after
// the body; read as its locals, they'd be unknown to the rest of the
// program, and every use of them there reported. So the block is taken to
// end before the run of statements in column 1 that declare something
// (declares_in_column_1) right before the end, at this block's own level:
// "expected '}'" is reported at the first of them, and the top level
// resumes there (p->resume), reading them again as globals and constants,
// so they're dropped from the block. Without such a run, it's reported at
// the end itself, where the top level resumes. A local that wasn't
// indented, followed by any other statement, starts no run, so only the
// declarations next to the end are taken. But when the body is closed after
// all, they were pasted into it: the same is said, and the block goes on
// after them (pasted_in_body).
//
// The block ends there, with no '}' read, and is kept with the statements
// before it, as is every block it's in, each ending there too, up to the
// body: its procedure is kept, so its other statements are checked, and
// its calls against its signature (parse_top_level_declaration). It counts
// as having a syntax error (end_never_closed), so it never runs while
// compiling, and it isn't said to be missing a return, which the
// statements after the end might have been.
//
// A #load in the run, in column 1, is read again at the top level too, as
// the load it was meant to be: the file it names is loaded. So it's only
// reported as misplaced (report_misplaced_loads) once known to stay in the
// block: when a statement or a load not in column 1 ends the run, or the
// block closes, or a block in a statement of the run is found never closed,
// the statement staying in the block. Diagnostics are sorted by position
// before they're shown, so reporting it later changes nothing.
// One not in column 1 never starts a run, and is reported at once; unless
// it's in a block of a statement in the run (an #if's branch), which is
// read again at the top level with the run: it's held with the run's loads
// then (p->held_loads), reported with them or read again as the top level's.
//
// A #run in column 1 (`#run g();`) is one of those declarations too: at
// the end of such a run, it's read again at the top level as the
// top-level #run it was meant to be. When the block goes on, or closes, it
// stays a statement of the block, as an unindented local does: the parser
// has nothing to report about it. So does an #if in column 1, read in the
// block as the statement it can be there (spec 4.9), and again at the top
// level, where its branches hold declarations, at the end of such a run;
// one whose branch declares a procedure or a struct, or holds a #run { },
// is the end itself (starts_declaration).
//
// A block whose '{' is missing (parse_block) has `left`, its statement's
// column, 0 for any other, which stands for its '{' line's too, wherever the
// header's last line begins: its '}' begins a line there or right of it, and
// one left of it closes the block around.
static Ast_Block *parse_block_rest(Parser *p, Token *open, s32 left = 0) {
    Ast_Block *block = ast_new<Ast_Block>(p->arena, AST_BLOCK, open->pos);
    s32 indent = left > 0 ? left : brace_indent(p);
    parse_statements(p, block, false, indent, close_column(p, indent), 0, left);
    // A block never closed ends at the token the top level resumes at,
    // which is the top level's, and one whose '}' is missing before an else
    // at the else: no '}' is read, and its range ends with its last
    // statement.
    block->end = peek(p)->pos;
    bool outer = peek(p)->pos.col < left;
    if (p->resume < 0 && peek(p)->kind == TOKEN_RBRACE && !outer) advance(p);
    finish(p, block);
    return block;
}

// Whether token i is the first on its line.
static bool begins_line(Parser *p, s64 i) {
    return i == 0 || p->tokens[i - 1].pos.line != p->tokens[i].pos.line;
}

// The ':=' after the names that start at token i, IDENT {',' IDENT} ':=',
// or -1 when they end in anything else: a declaration of the variables
// named, several (multi_var_follows) or, with no comma, one.
static s64 names_declared_from(Parser *p, s64 i) {
    // tokens[j + 1] exists wherever tokens[j] is a name: the last token is
    // TOKEN_EOF.
    s64 j = i;
    while (p->tokens[j].kind == TOKEN_IDENT && p->tokens[j + 1].kind == TOKEN_COMMA) j += 2;
    return p->tokens[j].kind == TOKEN_IDENT && p->tokens[j + 1].kind == TOKEN_COLON_EQUAL ? j + 1 : -1;
}

// Whether the tokens from i start a declaration, IDENT ':', ':=' or '::',
// or names before a ':=' (`a, b :=`), or a keyword's statement, return, if,
// while, for, break, continue, defer, push_context or #if. No expression
// goes on with any of them, so a line that starts with one starts a
// statement (statement_end).
static bool starts_a_statement(Parser *p, s64 i) {
    Token *t = &p->tokens[i];
    switch (t->kind) {
    case TOKEN_RETURN:
    case TOKEN_IF:
    case TOKEN_WHILE:
    case TOKEN_FOR:
    case TOKEN_BREAK:
    case TOKEN_CONTINUE:
    case TOKEN_DEFER:
    case TOKEN_PUSH_CONTEXT: return true;
    case TOKEN_IDENT: {
        Token_Kind after = p->tokens[i + 1].kind;  // a token follows a name: the last is TOKEN_EOF
        return after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_COLON_COLON ||
               names_declared_from(p, i) >= 0;
    }
    default: return is_directive(t, "if");
    }
}

// Whether a declaration only the top level has starts at token i, in
// column 1 (starts_declaration, which asks it of the next token).
static bool declaration_at(Parser *p, s64 i) {
    s64 next = p->next;
    p->next = i;
    bool found = starts_declaration(p);
    p->next = next;
    return found;
}

// The first token of the statement that begins at token `start`, past the
// 'defer's before it: what a deferred statement is, an if or an #if maybe.
static s64 after_defers(Parser *p, s64 start) {
    while (p->tokens[start].kind == TOKEN_DEFER) start++;
    return start;
}

// The braces a statement opened and hasn't closed, and its parentheses and
// brackets together (its groups), counted from its first token on
// (statement_end, declare_names): a '}', ')' or ']' with none of its kind
// open is passed over. Which of the braces are a literal's, `.{`, is kept
// for the 64 outermost, which no statement written by hand goes past.
struct Open_Count {
    s64 braces;
    s64 groups;
    u64 literals;  // bit k: the brace open at depth k + 1 is a literal's, its '.{' not ending its line
    u64 dotted;    // bit k: the brace open at depth k + 1 follows a '.', wherever the line ends
};

// Counts token i into `open`.
static void count_open_token(Parser *p, Open_Count *open, s64 i) {
    switch (p->tokens[i].kind) {
    case TOKEN_LBRACE:
        // A '.{' ending its line might be a block's '{' after a '.' gone
        // wrong (`if mode == . {`): it's no literal's for a ';'
        // (only_literals_open), but dotted still.
        if (open->braces < 64 && i > 0 && p->tokens[i - 1].kind == TOKEN_DOT) {
            open->dotted |= (u64)1 << open->braces;
            if (!begins_line(p, i + 1)) open->literals |= (u64)1 << open->braces;
        }
        open->braces++;
        break;
    case TOKEN_RBRACE:
        if (open->braces > 0) open->braces--;
        if (open->braces < 64) {
            open->literals &= ~((u64)1 << open->braces);
            open->dotted &= ~((u64)1 << open->braces);
        }
        break;
    case TOKEN_LPAREN:
    case TOKEN_LBRACKET: open->groups++; break;
    case TOKEN_RPAREN:
    case TOKEN_RBRACKET:
        if (open->groups > 0) open->groups--;
        break;
    default: break;
    }
}

// Whether every brace open in `open` is a literal's: no block is open, so a
// ';' ends the statement, as no literal holds one.
static bool only_literals_open(Open_Count *open) {
    if (open->braces > 64) return false;
    u64 all = open->braces == 64 ? ~(u64)0 : ((u64)1 << open->braces) - 1;
    return (open->literals & all) == all;
}

// Whether the brace open innermost in `open` follows a '.', a literal's
// (statement_end), counted for the 64 outermost.
static bool literal_innermost(Open_Count *open) {
    return open->braces > 0 && open->braces <= 64 && (open->dotted >> (open->braces - 1) & 1);
}

// Whether a group opened before token i is closed from i to the end of its
// line: counting the '(' and '[' from i on up and the ')' and ']' down,
// the count goes below zero. A ')' whose '(' opens after i, `} else {
// print("b"); }`, closes none.
static bool closes_a_group_from(Parser *p, s64 i) {
    s64 open = 0;
    for (s64 k = i; k == i || (p->tokens[k].kind != TOKEN_EOF && !begins_line(p, k)); k++) {
        Token_Kind kind = p->tokens[k].kind;
        if (kind == TOKEN_EOF) break;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) open++;
        if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && --open < 0) return true;
    }
    return false;
}

// Whether the line of token i, which begins it, is a statement of its own,
// though a group opened before it is open: it closes none of those groups
// (closes_a_group_from), and a ';' outside the groups it opens itself is on
// it, which no argument holds. So `x := f(` then `print(a);` at the same
// indent is two statements, the call's ')' forgotten, but `x := g(` then
// `1, 2,` then `3 4);` is one (statement_end).
static bool line_is_a_statement(Parser *p, s64 i) {
    s64 open = 0;
    bool ended = false;
    for (s64 k = i; k == i || (p->tokens[k].kind != TOKEN_EOF && !begins_line(p, k)); k++) {
        Token_Kind kind = p->tokens[k].kind;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) open++;
        if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && --open < 0) return false;
        if (kind == TOKEN_SEMICOLON && open == 0) ended = true;
    }
    return ended;
}

// Whether a group open at token i may still be closed later on its line, a
// ')' or a ']' after i closing a group opened before it
// (closes_a_group_from): `show(Vec2.1, 2}, 3);` (statement_end).
static bool group_closes_later_on_line(Parser *p, s64 i) {
    return p->tokens[i + 1].kind != TOKEN_EOF && !begins_line(p, i + 1) && closes_a_group_from(p, i + 1);
}

// The first token of the line of token `failed`, when that line starts a
// declaration (starts_a_statement) after the statement's first token,
// `start`, and the statement read the declaration's name and failed right
// after it, at its ':', ':=' or '::' (or at a ',' of its names, `a, b :=`).
// The statement ran into that line, its ';' forgotten (`x := foo.` then `y
// := 2;` read foo.y and failed at the ':='), so it ends before it, whatever
// its column (statement_end, unless a group or a block's brace it opened
// is open there): a tab and four spaces are each one column, so the line
// may be written left of the statement and counted right of it. -1
// otherwise: a statement that failed at the line's first token didn't run
// into it, and the line may be inside braces it opened (`if x == {` then
// `a := 1;`, where a 'case' should be).
static s64 statement_on_failed_line(Parser *p, s64 start, s64 failed) {
    s64 line = failed;
    while (line > start && !begins_line(p, line)) line--;
    if (line <= start || line == failed || p->tokens[line].kind != TOKEN_IDENT || !starts_a_statement(p, line)) {
        return -1;
    }
    s64 colons = names_declared_from(p, line);
    return failed <= (colons >= 0 ? colons : line + 1) ? line : -1;
}

// Whether the ';' at token i, with only literals' braces open (`open`,
// only_literals_open), ends the statement that begins at token `first`:
// what follows it is no more of the literal, the end of the file, a line at
// or left of the statement's first token or one that starts a declaration
// or a keyword's statement (`x := V.{1, 2;` then `g();`), and not a line
// written further right (`v := Vec2.{1;` then `2};` indented under it).
static bool ends_in_literal(Parser *p, s64 i, Token *first, Open_Count *open) {
    if (!only_literals_open(open)) return false;
    s64 next = i + 1;
    if (p->tokens[next].kind == TOKEN_EOF || starts_a_statement(p, next)) return true;
    return begins_line(p, next) && p->tokens[next].pos.col <= first->pos.col;
}

// Whether a ';' follows token i on its line, with no '{' before it but a
// literal's, right after a '.' (`v = .{1};`), and no '}' but theirs.
static bool ends_on_its_line(Parser *p, s64 i) {
    s64 literals = 0;  // the literals' braces open, each '{' right after a '.'
    for (s64 j = i; j == i || !begins_line(p, j); j++) {
        switch (p->tokens[j].kind) {
        case TOKEN_SEMICOLON: return true;
        case TOKEN_LBRACE:
            if (p->tokens[j - 1].kind != TOKEN_DOT) return false;
            literals++;
            break;
        case TOKEN_RBRACE:
            if (literals == 0) return false;
            literals--;
            break;
        case TOKEN_EOF: return false;
        default: break;
        }
    }
    return false;
}

// Whether token i, after a given-up #if's branch's '}' on its line
// (statement_end), begins an assignment or a call, the next statement
// (`#if A :: 1 { } y = 2;`): a name or `context` whose ';' follows on its
// line (ends_on_its_line). A '{' before the ';' would be the #if's
// branch's, the name its condition's (`#if A f :: () {} g {`); and before a
// line's end, or a '}' that closes the block the #if is in, no statement
// was written whole.
static bool assignment_or_call_at(Parser *p, s64 i) {
    Token_Kind kind = p->tokens[i].kind;
    return (kind == TOKEN_IDENT || kind == TOKEN_CONTEXT) && ends_on_its_line(p, i);
}

// The '{' an else's header goes on to, over lines, from token i, which
// begins one after its first (`} else if a ||` then `b {`): the next, with
// no ';' and nothing that starts a statement before it. -1 for none, that
// '{' forgotten (statement_end). It may be a literal's: then the line after
// that one asks again.
static s64 wrapped_header_brace(Parser *p, s64 i) {
    for (;; i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_LBRACE) return i;
        if (kind == TOKEN_SEMICOLON || kind == TOKEN_EOF || starts_a_statement(p, i)) return -1;
    }
}

// Whether token i, after the '}' of a block whose keyword was forgotten on
// its line (statement_end), is the `while` that ends C's `do { g(); } while
// m;`, which Rig doesn't have: a ';' follows it, and no block of its own.
static bool ends_c_do(Parser *p, s64 i) {
    return p->tokens[i].kind == TOKEN_WHILE && ends_on_its_line(p, i);
}

// Where a body goes on after its statement that began at token `start`
// failed at token `failed`, its error said: the token after the
// statement's last (spec 9.2). Counting, from `start` on, the braces the
// statement opened and its parentheses and brackets together (its groups,
// Open_Count), that's the first of these.
//
// Anywhere, whatever it opened: the end of the file, or a declaration only
// the top level has, in column 1 (declaration_at), where a block never
// closed ends (parse_statements). A block the statement opened and never
// closed ends there too, so the top level resumes at that declaration, as
// it would without the statement's error: `x := V.{1,` with its '}'
// forgotten doesn't swallow the procedures after it.
//
// At `failed` itself, when the token before it is a ';' outside its braces
// and groups: the statement was read whole, its ';' too, before its error
// was said (`defer x := 1;`), so it ends at its own ';', and `g();` on the
// same line is the next statement. But not in an #if, whose `failed` is
// its branch's '{' (parse_if_directive), after a ';' that ended a
// statement before its condition (`#if A; {`).
//
// Before `failed`, a line the statement ran into: the one `failed` is on,
// when it begins with a declaration the statement failed right after the
// name of, whatever its column (statement_on_failed_line), with no group
// open, nor a brace but literals', '.{' not ending its line (in `x := g(1,`
// then `y: 2);` the line is an argument gone wrong, and in `#if OS == . {`
// then `x := 1;` the block's statement); or one whose first token is at or
// left of the statement's first, outside the braces it opened, that starts
// a declaration or a keyword's statement, or, while a group is open, one
// that is a statement of its own (line_is_a_statement): `x := f(` then
// `print(a);` at the same indent ends before print, its ';' after a call's
// arguments, but `x := f(1,` then `b c);`, and `x := g(` then `1, 2,` then
// `3 4);`, are one statement. No expression goes on with such a line, so
// the statement ended before it, its ';' or ')' forgotten, and it's read
// again, as the statement it is. Any other line may go on with the
// statement (`x := a.` then `b c;` at the same indent is one statement,
// read as a.b and failed at c), so it isn't gone back to.
//
// From `failed` on:
// - a line at or left of the statement's first token that starts a
//   declaration or a keyword's statement (starts_a_statement), though
//   inside a literal's braces the statement opened, the innermost brace
//   open after a '.' (literal_innermost): `v := Vec2.{1, 2 3` then `y :=
//   3;` keeps y. But not inside a block's, as a procedure's or a struct's
//   declared in a body, refused, may have its lines unindented, nor in an
//   #if, whose branches may hold their statements unindented, its '{'
//   after a '.' gone wrong (`#if OS == . {`);
// - the token after a ';' outside the braces it opened, or inside only
//   literals' braces, '.{' not ending its line, as no literal holds a ';',
//   when what follows isn't more of the literal (ends_in_literal: `x :=
//   V.{1, 2;` then `g();` keeps g, `v := Vec2.{1;` then `2};` further
//   right is one statement); and outside its groups unless one of them may
//   still be closed on the ';''s line (group_closes_later_on_line): `x :=
//   (1; y := 1); g();` ends before g, `x := (1 + ; y := f(2);` before y;
// - the '}' that closes the block, one it didn't open, whatever groups are
//   open: in `f :: () { print("a" }` it still closes the body, and in `if
//   x { print("a" } else { print("b"); }` the if's block, the ')' after it
//   closing a '(' opened after it. But not one in the middle of a line
//   with a group open that a ')' or a ']' later on the line closes:
//   `show(Vec2.1, 2}, 3);`, its '{' forgotten, ends at its ';'; nor one a
//   ';' follows, which no block's '}' is (`x := V.1, 2};`, `x := .{[1},
//   2};`), unless a group is open and the statement opened no '{': in `if x
//   { print("a" };` it closes the block, the ';' a statement of its own.
//   A '}' that begins a line left of the statement's first token closes
//   the block too, though a '{' the statement opened is open, since that
//   one's '}' would be at or right of it: `x := V.{1, 2` with its '}'
//   forgotten doesn't take the body's. But not one right of `close`, the
//   column the block's own goes in (close_column; 0 when that isn't known,
//   and for a case's value, recover_case_value), nor one at or right of
//   where the statement's line begins: it's the statement's own, whose first
//   token isn't where its line was meant to begin (`if x {` with its 'if'
//   deleted, the space after it left), or doesn't begin it (`case 1; #if A B
//   {`);
// - in a switch's case (`in_case`), a 'case' or a '#through' outside the
//   braces it opened, which begin the next case or end this one;
// - the first token of a line at or left of the statement's first,
//   outside the braces it opened, its ';' or ')' forgotten at the end of
//   the line before. Groups don't count, as the top level's recovery counts
//   none of a call's or a value's (skip_to_next_declaration, count_open):
//   `print("a", b` then `c: int = 1;` keeps c. But not a ')', a ']' or an
//   else, which go on with what came before (a call's ')' on a line of its
//   own, `}` then `else {`).
//
// An #if given up at its branch's '{' (`failed`, parse_if_directive), a
// header whose keyword was forgotten at its block's (parse_statement), or
// an else given up at its own (recover_statement), ends with its branches
// instead, whatever their columns, as C's #ifdef is written, in column 1
// with its branches' statements: at the token after the '}' that closes
// that '{', unless an else follows it, whose block's '{' (or its #if's
// branch's: the first not right after a '.') is matched the same way, and
// so on. Before that, a '}' that begins a line and closes the block it's
// in, as above, ends it, its branch's '}' forgotten; so does a 'case' or a
// '#through' in a switch's case, as above; and in an else's header, a '}',
// or a line that neither begins with a '{' (or an #if) nor goes on with a
// condition up to one (wrapped_header_brace: `} else if a ||` then `b {`).
// So `#if F :: 1; true {` in column 1 doesn't take the indented statements
// after its branch. But when its last branch's '}' is followed on its line
// by a token that is no else, no '}' and starts no statement, neither a
// declaration nor a keyword's (starts_a_statement) nor an assignment or a
// call (assignment_or_call_at: `#if A :: 1 { } y = 2;` reads y's), the '{'
// was none of its branches' (`#if () {} true { }`, `#if OS == { a } := 1;`,
// `#if OS == .A f :: () {} {`): the statement goes on from that token as
// any other does, by the rules above. So it does, after a forgotten
// keyword's, from the `while m;` of C's `do { ... } while m;` (ends_c_do).
//
// When the statement's header failed with no '{' after it on its line
// (`missing`, note_missing_brace), that '{' is taken as open at `failed`:
// a '}' on its line closes it (`if n == }`), and the lines right of the
// statement's first token are its block's, and a '}' that begins a line at
// that token's column closes it, the statement going on after it (with an
// else); a 'case' there too, in a switch's (`if m ==` then `case .A;` lines
// then `}`). Any other line at or left of it ends the statement, its
// block's '}' forgotten too (`#if A` then `print(n);` then `print(m);` at
// the #if's column), and so does the #if's else that begins one, for
// recover_statement to pass with its '{' on its line or the next. So `#if
// A` then `return 1;` then `}` ends after that '}', which doesn't close the
// body, and the statements after it are the body's. It's an #if's, a
// switch's, or that of a header block_without_brace knows no block of: any
// other's block is read.
//
// Declarations in column 1 pasted into a block of it that was read before it
// failed (p->pasted) are no part of it: they're passed over.
//
// None of them ends it at `start`, so at least one token is skipped and
// the body always moves on. The file a #load or an #import skipped names
// isn't loaded, so the program lacks it (p->lost_a_file), as after the top
// level's skipping.
static s64 statement_end(Parser *p, s64 start, s64 failed, bool in_case, s32 close, bool missing) {
    Token *first = &p->tokens[start];
    RIG_ASSERT(first->kind != TOKEN_EOF && failed >= start);
    Token *keyword = &p->tokens[after_defers(p, start)];
    bool unindented = is_directive(keyword, "if");  // its branches' statements may be unindented
    // An #if given up at its branch's '{' (parse_if_directive), a header
    // with its keyword forgotten at its block's (parse_statement), or an else
    // given up at its own (recover_statement).
    bool branches = (unindented && !missing && p->tokens[failed].kind == TOKEN_LBRACE) ||
                    p->keyword_missing_at == failed;
    s64 ran_into = missing ? -1 : statement_on_failed_line(p, start, failed);
    Open_Count open = {};   // what it opened before token i
    bool opened = false;    // a '{' came before token i
    s64 outer = 0;          // the braces it opened before `failed`
    bool else_arm = false;  // an else came after a branch, and its block's '{' not yet
    s64 else_brace = -1;    // that '{', when that header goes on over lines (wrapped_header_brace)
    // What was pasted into a block of it, if anything, was set aside last: a
    // body is closed only with nothing more pasted into it (closed_from).
    Pasted pasted = p->pasted.count ? p->pasted[p->pasted.count - 1] : Pasted{-1, -1};
    s64 i = start;
    for (;; i++) {
        if (i == pasted.from) i = pasted.end;
        Token *t = &p->tokens[i];
        if (missing && i == failed) open = {1, 0, 0, 0};  // the '{' it lacks
        if (i == failed) outer = open.braces;
        if (i > start) {
            bool left = begins_line(p, i) && t->pos.col <= first->pos.col;
            bool line = open.braces <= 0 && left;
            // The '}' of the block around it, whatever it opened.
            bool outer_close = t->kind == TOKEN_RBRACE && left && t->pos.col < first->pos.col &&
                               (close == 0 || (t->pos.col <= close && t->pos.col < line_column(p, start)));
            bool closer = t->kind == TOKEN_RPAREN || t->kind == TOKEN_RBRACKET;
            bool outside = open.groups <= 0 && (open.braces <= 0 || only_literals_open(&open));
            if (t->kind == TOKEN_EOF || declaration_at(p, i) || (i == ran_into && outside)) break;
            if (i == failed && p->tokens[i - 1].kind == TOKEN_SEMICOLON && open.braces <= 0 && open.groups <= 0 &&
                !unindented) {
                break;
            }
            if (i < failed) {
                if (line && (starts_a_statement(p, i) || (open.groups > 0 && line_is_a_statement(p, i)))) break;
            } else if (in_case && open.braces <= 0 && (t->kind == TOKEN_CASE || is_directive(t, "through"))) {
                break;
            } else if (branches && i > failed) {
                if (open.braces > outer) {
                    if (outer_close) break;
                } else if (t->kind == TOKEN_ELSE) {
                    else_arm = true;
                } else if (!else_arm && !begins_line(p, i) && t->kind != TOKEN_RBRACE &&
                           ((p->keyword_missing_at == failed && ends_c_do(p, i)) ||
                            (!starts_a_statement(p, i) && !assignment_or_call_at(p, i)))) {
                    branches = false;  // the '{' was no branch's, or a C do's: on as any statement goes
                } else if (!else_arm || t->kind == TOKEN_RBRACE) {
                    break;
                } else if (t->kind == TOKEN_LBRACE && p->tokens[i - 1].kind != TOKEN_DOT) {
                    else_arm = false;  // the else's block, or its #if's branch
                } else if (begins_line(p, i) && i > else_brace && !is_directive(t, "if")) {
                    // Right after the else, a line is no condition's.
                    if (p->tokens[i - 1].kind == TOKEN_ELSE) break;
                    else_brace = wrapped_header_brace(p, i);
                    if (else_brace < 0) break;
                }
            } else if (left && literal_innermost(&open) && !unindented && starts_a_statement(p, i)) {
                break;
            } else if (missing && left && open.braces == 1) {
                // The block it lacks the '{' of: its '}', or a switch's case.
                bool column = t->pos.col == first->pos.col;
                bool case_of_it = t->kind == TOKEN_CASE && keyword->kind == TOKEN_IF;
                if (!column || (t->kind != TOKEN_RBRACE && !case_of_it)) break;
            } else if (missing && unindented && line && t->kind == TOKEN_ELSE) {
                break;  // passed by itself, as any else after it (recover_statement)
            } else if (t->kind == TOKEN_RBRACE) {
                bool in_a_group = !begins_line(p, i) && open.groups > 0 && group_closes_later_on_line(p, i);
                // A ';' after it, which no block's '}' takes: a literal's,
                // its '{' forgotten, or one too many after the statement's
                // own '{'; but not after a call it opened no '{' in, whose
                // ')' is forgotten too.
                bool literal = (opened || open.groups <= 0) && p->tokens[i + 1].kind == TOKEN_SEMICOLON;
                if (open.braces <= 0 && !in_a_group && !literal) break;
                if (outer_close) break;
            } else if (line && !closer && t->kind != TOKEN_ELSE && !branches) {
                break;
            }
        }
        count_open_token(p, &open, i);
        note_lost_load(p, t);
        if (t->kind == TOKEN_LBRACE) opened = true;
        if (t->kind == TOKEN_SEMICOLON && i >= failed && !branches &&
            (open.braces <= 0 || ends_in_literal(p, i, first, &open)) &&
            (open.groups <= 0 || !group_closes_later_on_line(p, i))) {
            i++;
            break;
        }
    }
    return i;
}

// A name a broken statement declares, at token `name`: a variable with no
// type but the one written, if any, only guessed (Ast_Var.is_guess), so it
// gives way to a declaration of the name in its block, silently.
static Ast_Var *guessed_var(Parser *p, Token *name) {
    Ast_Var *var = ast_new<Ast_Var>(p->arena, AST_VAR, name->pos);
    var->span_end = token_end(name);
    var->name = name->text;
    var->is_guess = true;
    return var;
}

// Adds the name at token `name` to what a broken statement declares
// (Ast_Error.declares), as a variable with no type, unless it's there.
static void add_declared(Parser *p, Ast_Error *error, Token *name) {
    for (s64 i = 0; i < error->declares.count; i++) {
        if (string_eq(error->declares[i]->name, name->text)) return;
    }
    array_add(&error->declares, guessed_var(p, name));
}

// The names a broken statement from token `start` to before `end` would have
// declared, when it isn't a declaration itself (recover_statement), into
// error->declares: every name among its tokens followed by ':', ':=' or
// '::' outside the braces and groups it opened, and the names before a ':='
// in a list (`a, b :=`). So `defer x := 1;` (refused, spec 6.12) declares
// x, `defer a, b := f();` a and b, and `x y := 2;` y: whatever the mistake
// was, their uses then say nothing more. But no name in a for's header,
// from the 'for' to the '{' of its loop's body: its iterator is the loop's
// (`for i: 0..n g(i);`, its braces forgotten), and so is a name written
// wrongly where it goes (`for v, i: a;`). Nor a field's name (`a.b := 1;`),
// which declares nothing; nor a name in the block of a header whose '{' is
// missing before token `missing` (-1 for none), which statement_end takes as
// open there: what the block declares is its own.
static void declare_names(Parser *p, Ast_Error *error, s64 start, s64 end, s64 missing) {
    Open_Count open = {};
    bool header = false;  // in a for's header
    for (s64 i = start; i < end; i++) {
        Token *t = &p->tokens[i];
        if (i == missing) open = {1, 0, 0, 0};  // as statement_end counts it
        if (open.braces <= 0 && open.groups <= 0) {
            if (t->kind == TOKEN_FOR) header = true;
            if (t->kind == TOKEN_LBRACE) header = false;
        }
        count_open_token(p, &open, i);
        if (t->kind != TOKEN_IDENT || open.braces > 0 || open.groups > 0 || header || i + 1 >= end) continue;
        if (i > start && p->tokens[i - 1].kind == TOKEN_DOT) continue;
        Token_Kind after = p->tokens[i + 1].kind;
        s64 colons = names_declared_from(p, i);
        if (colons >= 0 && colons < end) {
            for (s64 k = i; k < colons; k += 2) add_declared(p, error, &p->tokens[k]);
            i = colons;
        } else if (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_COLON_COLON) {
            add_declared(p, error, t);
        }
    }
}

// Whether the tokens from i on, right after a name (or a list of names)
// that begins a statement, are what a declaration's value or type would be
// with no ':=' or ':' before them, the statement having failed at token
// `failed` among them: a name, a literal or a cast, failed at, or an array
// type. No expression goes on so (`x 0`, `x [..]` indexes nothing, `x
// [4]int`), so the name was meant declared (recover_statement).
static bool lacks_colons(Parser *p, s64 i, s64 failed) {
    switch (p->tokens[i].kind) {
    case TOKEN_IDENT:
    case TOKEN_INT:
    case TOKEN_FLOAT:
    case TOKEN_STRING:
    case TOKEN_TRUE:
    case TOKEN_FALSE:
    case TOKEN_NULL:
    case TOKEN_CAST: return failed == i;
    case TOKEN_LBRACKET: {
        // An array type, `[..]T`, `[]T` or `[4]T`: its ']' on the line,
        // then the element's type, and the statement failed by then.
        s64 depth = 0;
        for (s64 k = i; k == i || !begins_line(p, k); k++) {
            Token_Kind kind = p->tokens[k].kind;
            if (kind == TOKEN_EOF) return false;
            if (kind == TOKEN_LBRACKET) depth++;
            if (kind == TOKEN_RBRACKET && --depth == 0) {
                Token_Kind next = p->tokens[k + 1].kind;
                bool type = next == TOKEN_IDENT || next == TOKEN_LBRACKET || next == TOKEN_STAR;
                return type && failed <= k + 1;
            }
        }
        return false;
    }
    default: return false;
    }
}

// After the statement of a body that began at token `start` failed, its
// error said: skips it to its end (statement_end) and returns what stands
// for it in its block, so the body goes on with the next statement, and is
// kept (spec 9.2). An if's elses go with it, and an #if's, a deferred one's
// too, and so do those after an else that is itself the statement, one too
// many. Its first tokens say what it was meant to be:
// - IDENT ':' or IDENT ':=': that variable, an Ast_Var whose value is the
//   error, with its type when parse_variable read it whole before the error
//   (`x: Vec2 = ;`), so its uses are still checked against it;
// - IDENT '::': that constant, an Ast_Const whose value is the error; a
//   procedure, a struct, a union or an enum declared in a body
//   (parse_local_declaration) too, its braces skipped with it;
// - IDENT {',' IDENT} ':=': those variables, an Ast_Multi_Var whose value
//   is the error;
// - anything else: the error itself, an Ast_Error with the names the
//   statement would have declared (declare_names); the names it starts
//   with when a value or a type follows them, a declaration whose ':=' or
//   ':' was forgotten (lacks_colons: `i 0;`, `ok true;`); each word of one
//   written C's way, as the top level keeps them (after_words: `count int =
//   5;`, `const int n = 5;`); the names of a list one is missing from before
//   a ':=' or a ':'; and might_declare when a name is missing so (`a, , c :=
//   f();`, `:= 5;`), or it starts with #if, whose branches might have declared
//   anything, or is a header whose keyword, an #if maybe
//   (p->directive_missing), was forgotten.
// A name declared so has no type but the one written, and a value with no
// type is accepted silently by every use, as after any error, so nothing
// the broken statement caused is reported. The expression read before the
// error (Ast_Error.partial) is kept when it's this statement's, but not
// when the statement ends before the token it failed at (statement_end's
// going back to a line it ran into): it may hold tokens of that line,
// which are read again (`x := f(` then `g(a.);` keeps a for g's statement,
// not x's). Nor is the type when it read tokens of that line itself (`y:
// [4]` then `z := 2;` read [4]z), or when what follows it is neither its
// '=' nor another line (`t: Table string, int);`, which read Table alone);
// one read whole before it is kept (`x: Vec2 = foo.` then `y := 2;`).
static Ast *recover_statement(Parser *p, s64 start, bool in_case, s32 close) {
    s64 failed = p->next;
    // Its header's '{' missing before `failed` (note_missing_brace): read
    // here, and this statement's only.
    s64 missing = p->brace_missing_of == start && p->brace_missing_at == failed ? failed : -1;
    p->brace_missing_of = -1;
    // The elses after an if or an #if given up go with it, up to one that is
    // an if's around it (else_of_an_outer_if), and an else that is no if's
    // goes with its arm and the elses after it: each up to the end of its
    // block, whose '{' header_brace finds, as that of a header whose keyword
    // was forgotten. With no such '{', it ends as any statement does.
    bool stray = p->tokens[start].kind == TOKEN_ELSE;
    s64 end = stray ? start : statement_end(p, start, failed, in_case, close, missing >= 0);
    p->next = end;
    s64 keyword = after_defers(p, start);  // a deferred if's is its own
    bool is_if = p->tokens[keyword].kind == TOKEN_IF || is_directive(&p->tokens[keyword], "if");
    while (peek(p)->kind == TOKEN_ELSE &&
           (stray || (is_if && !else_of_an_outer_if(p, keyword, &p->tokens[keyword])))) {
        p->next = end + 1;
        s64 brace = header_brace(p);
        if (brace >= 0) p->keyword_missing_at = brace;
        end = statement_end(p, end, brace >= 0 ? brace : end, in_case, close, false);
        p->next = end;
    }
    p->recovered++;
    bool whole = end >= failed;  // not ended at a line it ran into
    Token *first = &p->tokens[start];
    Ast_Error *error = ast_new<Ast_Error>(p->arena, AST_ERROR, first->pos);
    error->end = p->tokens[end - 1].pos;
    finish(p, error);  // past the last token skipped
    if (whole && p->partial && p->partial_of == start) error->partial = p->partial;
    // The type, read whole before the error, is kept when a '=' follows it,
    // or a line, its ';' forgotten; another token right after it means the
    // type itself went wrong (`t: Table string, int);`).
    Ast_Type *type = nullptr;
    if (p->broken_type_of == start && p->broken_type_end <= end) {
        s64 after_type = p->broken_type_end;
        if (p->tokens[after_type].kind == TOKEN_EQUAL || begins_line(p, after_type)) type = p->broken_type;
    }
    Token_Kind after = end > start + 1 ? p->tokens[start + 1].kind : TOKEN_EOF;
    if (first->kind == TOKEN_IDENT && (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL)) {
        Ast_Var *var = guessed_var(p, first);
        var->span_end = error->span_end;  // the statement it stands for, not its name alone
        var->type_expr = type;
        var->value = error;
        return var;
    }
    if (first->kind == TOKEN_IDENT && after == TOKEN_COLON_COLON) {
        Ast_Const *constant = ast_new<Ast_Const>(p->arena, AST_CONST, first->pos);
        constant->name = first->text;
        constant->value = error;
        constant->end = error->end;
        return constant;
    }
    // Two names or more: one before a ':=' is a variable, above.
    s64 colons = names_declared_from(p, start);
    if (colons > start + 1 && colons < end) {
        Ast_Multi_Var *multi = ast_new<Ast_Multi_Var>(p->arena, AST_MULTI_VAR, first->pos);
        for (s64 i = start; i < colons; i += 2) array_add(&multi->vars, guessed_var(p, &p->tokens[i]));
        multi->value = error;
        return multi;
    }
    // A list of names, one of them missing (`a, , c := f();`, `a, := f();`),
    // then a ':=' or a ':': those there, and any name, the missing one
    // (might_declare, as an #if's branches might declare anything).
    s64 slot = start;
    bool lacking = false;
    for (;;) {
        Token_Kind kind = p->tokens[slot].kind;
        if (kind == TOKEN_IDENT) kind = p->tokens[++slot].kind;
        else lacking = true;
        if (kind != TOKEN_COMMA) break;
        slot++;
    }
    Token_Kind colons_kind = p->tokens[slot].kind;
    if (lacking && slot > start && slot < end && (colons_kind == TOKEN_COLON_EQUAL || colons_kind == TOKEN_COLON)) {
        for (s64 i = start; i < slot; i++) {
            if (p->tokens[i].kind == TOKEN_IDENT) add_declared(p, error, &p->tokens[i]);
        }
        error->might_declare = true;
    }
    // Words, as a declaration written C's way begins (after_words); or names,
    // one or a list, and then a value or a type where the statement failed: a
    // declaration with its ':=' or ':' forgotten (`i 0;`, `ok true;`, `a, b
    // f();`, `names [..]string;`). The words are added as they come, not by
    // add_declared, which would read a long list again for each.
    s64 words = after_words(p, start);
    for (s64 i = start; i < words && failed <= words; i++) {
        if (p->tokens[i].kind == TOKEN_IDENT) array_add(&error->declares, guessed_var(p, &p->tokens[i]));
    }
    s64 names = start;
    while (p->tokens[names].kind == TOKEN_IDENT && p->tokens[names + 1].kind == TOKEN_COMMA) names += 2;
    if (p->tokens[names].kind == TOKEN_IDENT && failed > names && lacks_colons(p, names + 1, failed)) {
        for (s64 i = start; i <= names; i += 2) add_declared(p, error, &p->tokens[i]);
    }
    declare_names(p, error, start, end, missing);
    // A declaration whose name is missing (`:= 0;`, `, b := f();`) might
    // have declared any, as an #if's branches might.
    error->might_declare |= is_directive(first, "if") || (p->keyword_missing_at == failed && p->directive_missing) ||
                            first->kind == TOKEN_COLON || first->kind == TOKEN_COLON_EQUAL ||
                            first->kind == TOKEN_COLON_COLON || first->kind == TOKEN_COMMA;
    return error;
}

// After a switch's case failed in its value, which began at token `start`,
// right after the 'case', or in the ';' after it, its error said: skips it
// to its end (statement_end, in a case) and returns what stands for the
// value, an Ast_Error, so the case keeps its statements, read after it
// (parse_switch), and the switch with it (spec 9.2). It counts from the
// value's first token, so a line left of that ends it when its ';' is
// forgotten: the case's first statement, written under it (`case .A` then
// `g();`, or `case )` then `g();`). But nothing is skipped when that token
// is one the case ends at: the switch's '}' (`case }`), the next 'case' or
// a '#through', which statement_end, counting from it, would skip; the end
// of the file, which it can't start at; or a declaration only the top
// level has, in column 1 (`case` alone on its line, then `main :: () {`),
// where a body never closed ends. Nor when that token begins a line and
// starts a declaration or a keyword's statement (starts_a_statement), the
// value forgotten: `case` alone on its line, then `y := 2;`, which
// statement_end would skip whole, since it never goes back to the line of
// its first token, and y's uses would be reported unknown. A global in
// column 1 there (`counter := 1;`) is then read by the case's statements,
// and given back to the top level when a body never closed ends after it
// (parse_block_rest). The case's statements read that token, and the error
// spans the 'case' alone. The expression read before the error is kept, as
// a statement's error keeps it (recover_statement).
static Ast *recover_case_value(Parser *p, s64 start) {
    RIG_ASSERT(p->resume < 0);  // no expression holds a block
    s64 failed = p->next;
    Token *first = &p->tokens[start];
    bool ends_case = first->kind == TOKEN_RBRACE || first->kind == TOKEN_CASE || is_directive(first, "through") ||
                     first->kind == TOKEN_EOF || declaration_at(p, start) ||
                     (begins_line(p, start) && starts_a_statement(p, start));
    s64 from = ends_case ? start - 1 : start;
    s64 end = ends_case ? start : statement_end(p, start, failed, true, 0, false);
    p->next = end;
    p->recovered++;
    Ast_Error *error = ast_new<Ast_Error>(p->arena, AST_ERROR, p->tokens[from].pos);
    error->end = p->tokens[end - 1].pos;
    finish(p, error);  // past the last token skipped, or the 'case' alone
    if (end >= failed && p->partial && p->partial_of == start) error->partial = p->partial;
    return error;
}

// Whether an error was reported at `pos` already.
static bool reported_at(Parser *p, Position pos) {
    for (s64 i = 0; i < p->diag->messages.count; i++) {
        Position at = p->diag->messages[i].pos;
        if (at.file == pos.file && at.line == pos.line && at.col == pos.col) return true;
    }
    return false;
}

// Withdraws every message said from index `first` of d's messages on.
static void withdraw_since(Diagnostics *d, s64 first) {
    if (d->messages.count == first) return;
    Array<bool> withdraw = {};
    for (s64 i = 0; i < d->messages.count; i++) array_add(&withdraw, i >= first);
    diag_withdraw(d, withdraw.data);
    array_free(&withdraw);
}

// Whether token i is the end of the file right after a block comment never
// closed, which the lexer refused from its "/*" and said so: it runs to the
// end of the file, and any '}' after it with it, so none is said to be
// missing because of it (at_end_in_comment, too_few_closes); nor are the
// declarations it may hold, which the program lacks (parse_into). Any other
// token the lexer refused holds no '}' that counts: a string never closed
// ends at its line, and the '}'s it ran over are given back
// (give_back_closes), so one missing after it is a mistake of its own, and
// said.
static bool ends_in_comment(Parser *p, s64 i) {
    return p->tokens[i].kind == TOKEN_EOF && i > 0 && comment_never_closed(&p->tokens[i - 1]);
}

// Whether the next token is such an end of the file, where no "expected
// '}'" is said (end_never_closed, parse_top_level_block).
static bool at_end_in_comment(Parser *p) {
    return ends_in_comment(p, p->next);
}

// Ends the braces of a block or a switch never closed at the next token,
// the end of the file or a declaration only the top level has
// (parse_block_rest): "expected '}'" there, where the top level resumes
// (p->resume), and the body it's in counts as having a syntax error
// (p->recovered), so it never runs while compiling and isn't said to be
// missing a return: its statements after the end are the top level's. One
// message a place: nothing is said when a statement that failed right
// there (`x := [1` at the end of the file) said its error already, nor at
// the end of the file right after a block comment never closed
// (at_end_in_comment).
static void end_never_closed(Parser *p) {
    Token *t = peek(p);
    if (!reported_at(p, t->pos) && !at_end_in_comment(p)) error_expected(p, token_kind_name(TOKEN_RBRACE));
    p->resume = p->next;
    p->recovered++;
}

// The statements of a block, or of a switch's case (`in_case`), into
// `block`, as parse_block_rest says, up to the '}', which is left for the
// caller to read. A case's statements stop before a 'case' or a '#through'
// too (parse_switch). A statement that fails is given up alone, its error
// said, and the next one read (recover_statement). When the block is found
// never closed (p->resume set), in a statement of it or before the next
// one, it ends there too, with no '}' to read: every block it's in ends
// there, each of them kept, up to the body, whose procedure is kept, and
// the top level resumes there. It ends with no '}' read too, its '}'
// forgotten, before an else in a then block, or in a block or a case inside
// one, that shows it was (else_lacks_close), a 'case' in a block inside a
// switch's case, or, in a body whose '}' is missing, a line left of
// `column`, the column of the block's first statement that begins a line
// (0 until then, or a case's 'case' column when its first statement is on
// its line), and at or left of `indent`, the column its '{' line begins at
// (0 for none), each said below. `close` is the column its '}' goes in
// (close_column; 0 when not known), for a statement that fails. A block
// whose '{' is missing (`left` above 0, parse_block_rest) ends, silently, at
// a line at or left of `left` too, its '}' forgotten with its '{'.
static void parse_statements(Parser *p, Ast_Block *block, bool in_case, s32 indent, s32 close, s32 column, s32 left) {
    s64 run = -1;                    // where the run of column-1 declarations up to here starts, or -1
    s64 run_statements = 0;          // the block's statements before the run
    s64 run_said = 0;                // the messages said before the run
    bool run_lost_a_file = false;    // p->lost_a_file before the run
    bool run_lost_own_file = false;  // and p->lost_own_file
    Array<Token *> loads = {};       // the run's loads, not reported yet
    while (peek(p)->kind != TOKEN_RBRACE) {
        if (in_case && (peek(p)->kind == TOKEN_CASE || is_directive(peek(p), "through"))) break;
        if (left > 0 && begins_line(p, p->next) && peek(p)->pos.col <= left) break;
        if (peek(p)->kind == TOKEN_EOF || starts_declaration(p)) {
            // The run's statements and loads are the top level's, read
            // again there, so the block ends before them. What reading them
            // as statements said is taken back, and a file it found lost
            // (a misplaced #load, or one passed over): the top level says
            // what's wrong in them as it reads them, which may differ.
            array_free(&loads);
            if (run >= 0) {
                p->next = run;
                block->statements.count = run_statements;
                withdraw_since(p->diag, run_said);
                p->lost_a_file = run_lost_a_file;
                p->lost_own_file = run_lost_own_file;
            }
            if (pasted_in_body(p)) {
                run = -1;
                continue;
            }
            end_never_closed(p);
            return;
        }
        // An else where a statement starts, after the '}' of this block
        // forgotten (else_lacks_close: `if n > 0 {` then `else {`).
        // "expected '}'" there, once whatever blocks it ends, and the block
        // ends there, as does each block it's in up to the if's that takes
        // the else; a switch in between ends there too, at its case's
        // statements (p->cut_at), but only when the if's block lacks a '}'
        // too: a switch lacking just its own takes no else. So does a
        // 'case' in a block inside a switch's case (`if printing {` then
        // `case .died;`), up to that case's statements, which end at it.
        // Any other else is a statement that fails, as anywhere, silently
        // when its error was said there already.
        Token_Kind kind = peek(p)->kind;
        bool if_else = kind == TOKEN_ELSE && else_lacks_close(p, in_case ? p->then_level : p->blocks - p->defers);
        if (if_else || (!in_case && kind == TOKEN_CASE && p->open_cases > 0)) {
            if (in_case) {
                p->cut_at = p->next;
                p->cut_level = p->blocks;
            }
            if (!reported_at(p, peek(p)->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
            p->recovered++;
            break;
        }
        // In a body a '}' is missing from (p->short_body), a statement
        // beginning a line left of the block's first statement that begins
        // one (`column`), and at or left of the column the line of this
        // block's '{' begins at (`indent`, 0 for none), in a block inside
        // the body: the block's own '}' was forgotten before it. Read on,
        // the block would take the '}' of the block it's in, and the
        // statements after it there would be in its scope, a name they
        // declare again said to be declared already. "expected '}'" there,
        // and the block ends there, its statements read by the block it's
        // in; with that one '}' found, the rest of the body is read as
        // written. Its first statement sets the column (a case's 'case',
        // the statement on its line), whatever the block's style: an #if's
        // branch's statements may be unindented, a case's written under
        // the 'case' at its column, a condition's lines go on further right
        // (`if a ||` then `b {`), and a tab is one column, the '{' line
        // indented with spaces. Not in column 1,
        // whose statements may be declarations the top level has (the run
        // above), or locals not indented.
        s32 col = peek(p)->pos.col;
        bool starts_line = begins_line(p, p->next);
        if (p->short_body && p->blocks > p->body_level && col > 1 && col < column && col <= indent && starts_line) {
            p->short_body = false;
            p->cut_at = p->next;
            p->cut_level = p->blocks;
            if (!reported_at(p, peek(p)->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
            p->recovered++;
            break;
        }
        if (starts_line && column == 0) column = col;
        if (!declares_in_column_1(p)) {
            report_misplaced_loads(p, &loads);
            run = -1;
        } else if (run < 0) {
            run = p->next;
            run_statements = block->statements.count;
            run_said = p->diag->messages.count;
            run_lost_a_file = p->lost_a_file;
            run_lost_own_file = p->lost_own_file;
        }
        if (is_load_or_import(peek(p))) {
            array_add(&loads, skip_misplaced_load(p));
            if (run < 0) report_misplaced_loads(p, &loads);
            continue;
        }
        // A #scope_ directive, indented (one in column 1 ends the body,
        // above), declares nothing either, and takes no ';': it alone is
        // skipped, reported as a misplaced load is, or held with the run's
        // when it's in a statement of the run (an #if's branch), which may
        // be read again at the top level.
        if (is_scope_directive(peek(p))) {
            array_add(&loads, advance(p));
            if (run < 0) report_misplaced_loads(p, &loads);
            continue;
        }
        // A statement in the run (an #if) holds its misplaced loads with the
        // run's, read again with it at the top level or reported with them.
        Array<Token *> *held_loads = p->held_loads;
        if (run >= 0) p->held_loads = &loads;
        // The statement's first token, for what its error keeps
        // (recover_statement): statements nest, so it's set aside for this
        // one's, and back after it, with no partial expression kept.
        s64 start = p->next;
        s64 outer_statement = p->statement;
        p->statement = start;
        p->partial = nullptr;
        bool said = kind == TOKEN_ELSE && reported_at(p, peek(p)->pos);
        Ast *statement = said ? nullptr : parse_statement(p);
        p->held_loads = held_loads;
        // A block never closed in it ends it with its blocks, kept, so a
        // statement is null only after its own error.
        if (!statement) {
            RIG_ASSERT(p->resume < 0);
            statement = recover_statement(p, start, in_case, close);
        }
        // With its ';', or what was skipped of it; an expression statement
        // is its expression, which has its range already.
        ended(p, statement);
        p->statement = outer_statement;
        p->partial = nullptr;
        array_add(&block->statements, statement);
        // A block of the statement was never closed: this one ends there
        // too, the statement its last. The statement stays in it, so the
        // loads the run held for it stay misplaced, reported below.
        if (p->resume >= 0) break;
    }
    report_misplaced_loads(p, &loads);
}

// block = '{' statement* '}'
//
// Blocks nest at most MAX_DEPTH deep, a procedure's body the first, unless
// it's in top-level #if branches, which count first (parse_top_level_block):
// "blocks are nested too deeply (more than 1000 levels)" at the '{' of the
// one too many. The parser, the checker and lowering recurse into each. A
// defer's statement is a block of its own, counted the same at the 'defer'
// (parse_defer). One whose header was given up with its '{' missing begins
// at its first statement (skip_to_header_brace, p->block_at); its '}'
// missing too, it's counted as a defer's level is, with no '}' to come.
static Ast_Block *parse_block(Parser *p) {
    bool missing = p->next == p->block_at;
    p->block_at = -1;
    Token *open = missing ? peek(p) : expect(p, TOKEN_LBRACE);
    if (!open) return nullptr;
    if (p->blocks == MAX_DEPTH) {
        diag_error(p->diag, open->pos, "blocks are nested too deeply (more than %d levels)", MAX_DEPTH);
        return nullptr;
    }
    p->blocks++;
    reach_in_body(p, body_blocks(p));
    bool unclosed = missing && !p->block_closed;
    if (unclosed) {
        p->defers++;
        if (p->then_level > p->blocks - p->defers) p->then_level = p->blocks - p->defers;
    }
    Ast_Block *block = parse_block_rest(p, open, missing ? p->tokens[p->statement].pos.col : 0);
    if (unclosed) p->defers--;
    p->blocks--;
    return block;
}

// Whether the '{' at token `open` is closed nowhere in the file
// (parse_body). Looked for from there on, which costs a body that is closed
// no more than reading it; a search that gets to the end of the file has the
// '}'s counted for every token (closes_to_come), so that no other goes there.
static bool never_closed(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open; !p->closes && p->tokens[i].kind != TOKEN_EOF; i++) {
        if (p->tokens[i].kind == TOKEN_LBRACE) depth++;
        else if (p->tokens[i].kind == TOKEN_RBRACE && --depth == 0) return false;
    }
    s64 next = p->next;
    p->next = open + 1;
    bool closed = closes_to_come(p) > 0;
    p->next = next;
    return !closed;
}

// The body of `proc` (parse_block): a procedure's, a #modify block's
// (parse_modify) or a top-level #run { }'s (parse_run). It knows its
// procedure (Ast_Block.proc), and the procedure the levels it reaches
// (Ast_Proc.body_levels) and whether a statement of it or a switch's case
// value in it failed, which was given up and the body kept, a block of it
// was never closed, which ends it where the top level resumes, or a
// declaration in column 1 was pasted into it, after which it goes on
// (Ast_Proc.syntax_error): such a procedure never runs while compiling.
// Its blocks are read knowing whether nothing in the file closes its '{'
// (p->short_body, parse_statements). Null when the body isn't there, its
// error said.
static Ast_Block *parse_body(Parser *p, Ast_Proc *proc) {
    p->body_deepest = 0;
    s64 recovered = p->recovered;
    p->short_body = peek(p)->kind == TOKEN_LBRACE && never_closed(p, p->next);
    p->body_level = p->blocks + 1;
    Ast_Block *body = parse_block(p);
    p->short_body = false;
    if (!body) return nullptr;
    body->proc = proc;
    proc->body_levels = p->body_deepest;
    proc->syntax_error = p->recovered != recovered;
    return body;
}

// type = '*' type | '[' expression ']' type | '[' ']' type | '[' '..' ']' type
//        | proc_type | name | name '(' [argument {',' argument}] ')'
// name = [IDENT '.'] IDENT
//
// [N]T is an array of N T's, N any expression (the checker needs it to be
// a constant); []T a view of T's; [..]T a resizable array of T's (spec
// 3.17), a view's count and data, then how many elements its memory holds
// and the allocator it came from: the allocator is Preload's, so the
// checker needs Preload for it. The height kept for the expression around a
// type, if any, stays as it was: a count's isn't part of it.
//
// A name after another and a '.' is a module's type, J.Value, J being a
// named import's name (spec 2.14), an instance of a module's generic struct
// too, J.Map(string, int): the type's `qualifier`, which the checker
// resolves. A name followed by a '.' and anything else is the name alone,
// the '.' left for what reads it: a literal's, `[]Vec2.{}` ("expected a
// field's name" there, as a type value takes no literal).
//
// A type's '*', '[]', '[N]', '[..]', a procedure type's '(' and an
// instance's (Map(K, V), spec 3.23) are a level each of the compiler's
// limit (MAX_DEPTH), counted with the levels of the types and expressions
// the type is inside: the one level too many is "types are nested too
// deeply (more than 1000 levels)", at its '*', its '[', or an instance's
// name, or its qualifier for a module's (J.Map(K, V)), where each starts.
// That needs >= below, not ==: parse_type_below opens size_of's,
// type_info's and a cast's level unchecked, so the levels may already be
// one over when a type is read there; a name alone is fine, a '*' or an
// instance isn't. A count is read inside its '[N]' level, so [1][1]...int
// is a level per [1], however many, and a type inside a count
// ([size_of(**int)]u8) adds its levels to the type around it. The checker
// resolves a written type, and lays it out, by recursing into what it's
// made of, and the stages after it walk written types the same way, so ten
// thousand '*' would overflow the stack; counting here means none of them
// ever sees a deeper one. The limit is on the types a program writes. One
// the checker infers has none (each `p2 := *p1;` is a pointer a level
// deeper than the last), and nothing recurses through it: the checker
// builds it a level at a time, and the one stage that walks all of its
// levels, naming it in a message, does so in a loop (type_name).
static Ast_Type *parse_type_level(Parser *p);

// Whether the token `ahead` of the next one and the two after it are a
// qualified name, IDENT '.' IDENT, a module's type where a type is
// written (spec 2.14).
static bool qualified_name_follows(Parser *p, s64 ahead) {
    return peek(p, ahead)->kind == TOKEN_IDENT && peek(p, ahead + 1)->kind == TOKEN_DOT &&
           peek(p, ahead + 2)->kind == TOKEN_IDENT;
}

static Ast_Type *parse_type(Parser *p) {
    Token *t = peek(p);
    bool instance = t->kind == TOKEN_IDENT &&
                    (peek(p, 1)->kind == TOKEN_LPAREN ||
                     (qualified_name_follows(p, 0) && peek(p, 3)->kind == TOKEN_LPAREN));
    if (t->kind != TOKEN_STAR && t->kind != TOKEN_LBRACKET && t->kind != TOKEN_LPAREN && !instance) {
        return ended(p, parse_type_level(p));
    }
    if (open_levels(p) >= MAX_DEPTH) {
        diag_error(p->diag, t->pos, "types are nested too deeply (more than %d levels)", MAX_DEPTH);
        return nullptr;
    }
    p->type_levels++;
    reach(p, open_levels(p));
    Ast_Type *type = ended(p, parse_type_level(p));
    p->type_levels--;
    return type;
}

// The index of the ')' that closes the '(' at token `open`, or -1 when a
// ';' or the end of the file comes first: tokens only.
static s64 closing_paren(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open; p->tokens[i].kind != TOKEN_EOF && p->tokens[i].kind != TOKEN_SEMICOLON; i++) {
        if (p->tokens[i].kind == TOKEN_LPAREN) depth++;
        if (p->tokens[i].kind == TOKEN_RPAREN && --depth == 0) return i;
    }
    return -1;
}

// Whether the '(' the parser is at and its ')' are a procedure type's
// parameters: the ')' is followed by '->'. After a '->', that's what tells
// a procedure type as the one result, `-> (int) -> int`, from the results
// in parentheses, `-> (int, int)` (parse_results). A '(' never closed before
// a ';' or the end isn't one.
static bool proc_type_follows(Parser *p) {
    s64 close = closing_paren(p, p->next);
    // A token follows the ')': the last one is TOKEN_EOF.
    return close >= 0 && p->tokens[close + 1].kind == TOKEN_ARROW;
}

// Whether a type can start with a token of `kind`: a name, '*', '[', '('
// or '$', parse_type_level's alternatives.
static bool starts_a_type(Token_Kind kind) {
    return kind == TOKEN_IDENT || kind == TOKEN_STAR || kind == TOKEN_LBRACKET || kind == TOKEN_LPAREN ||
           kind == TOKEN_DOLLAR;
}

// Whether the '[' the parser is at, where an expression starts, is an array
// literal written as C writes one, [1, 2, 3] or [], rather than a type's
// start (spec 5.20): its brackets hold a ',' of their own (not one nested in
// '( )', '[ ]' or '{ }', as [f(1, 2)]int's), or its ']' has no type after
// it. [..] is always a type's, and so is a '[' whose look-ahead meets a ';',
// the end, a ')' or '}' it didn't open, or a token the lexer refused before
// its ']', or whose ']' has a token the lexer refused after it: the type's
// own messages, or the lexer's, say what's wrong there. Scans tokens only,
// as proc_type_follows does.
static bool c_style_literal_follows(Parser *p) {
    if (peek(p, 1)->kind == TOKEN_DOT_DOT) return false;
    s64 depth = 0;
    for (s64 i = p->next + 1; p->tokens[i].kind != TOKEN_EOF && p->tokens[i].kind != TOKEN_SEMICOLON; i++) {
        Token_Kind kind = p->tokens[i].kind;
        // A TOKEN_ERROR, here or after the ']', was the lexer's to report,
        // and the type's parse says nothing more about it.
        if (kind == TOKEN_ERROR) return false;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET || kind == TOKEN_LBRACE) {
            depth++;
        } else if (depth > 0) {
            if (kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET || kind == TOKEN_RBRACE) depth--;
        } else if (kind == TOKEN_COMMA) {
            return true;
        } else if (kind == TOKEN_RBRACKET) {
            // A token follows: the last one is TOKEN_EOF.
            Token_Kind after = p->tokens[i + 1].kind;
            return after != TOKEN_ERROR && !starts_a_type(after);
        } else if (kind == TOKEN_RPAREN || kind == TOKEN_RBRACE) {
            return false;
        }
    }
    return false;
}

static Ast_Type *parse_whole_type(Parser *p);

// The results after a '->' (the parser past it), into `results`:
//   results = type | '(' type {',' type} ')'
// A procedure type is one type (proc_type_follows), so only other
// parentheses hold a list; *listed says whether they did. A declaration's
// results are each a whole type (`whole`: parse_whole_type), a procedure
// type's are part of it. False after reporting an error.
static bool parse_results(Parser *p, Array<Ast_Type *> *results, bool whole, bool *listed) {
    *listed = peek(p)->kind == TOKEN_LPAREN && !proc_type_follows(p);
    if (*listed) advance(p);
    for (;;) {
        Ast_Type *result = whole ? parse_whole_type(p) : parse_type(p);
        if (!result) return false;
        array_add(results, result);
        if (!*listed || peek(p)->kind != TOKEN_COMMA) break;
        advance(p);
    }
    return !*listed || expect(p, TOKEN_RPAREN);
}

// proc_type = '(' [proc_param {',' proc_param}] ')' ['->' results] ['#c_call']
// proc_param = [IDENT ':'] ['..'] type
//
// A procedure's type, written as its signature: (int, int) -> int, (a: *void,
// b: *void) -> s32 #c_call, (). The parameters' names are only a reader's
// help: dropped, as they aren't part of the type; one named operator is a
// keyword where a name goes (operator_keyword_misused). Its last parameter
// may be a '..T' one, as a signature's (spec 3.15): (int, ..int) -> int is
// the type of (first: int, rest: ..int) -> int, T the last of params and the
// type marked (Ast_Type.is_variadic); before another parameter it's "'..'
// must be the last parameter", at the '..'. C's bare '..' (one followed by
// ')' or ',') has no place in one, since a procedure that takes it can't be a
// value (spec 7.6). Nor has a default value, `= value` after a parameter's
// type: a call through a value gives every argument (spec 7.2), so it's "a
// procedure type can't have default values", at the '='. A '#c_call' after it
// is this type's, unless the result is a procedure type written without
// parentheses, which took it first: the innermost type with room for it.
static Ast_Type *parse_proc_type(Parser *p) {
    Token *open = advance(p);
    Ast_Type *type = ast_new<Ast_Type>(p->arena, AST_TYPE_PROC, open->pos);
    if (peek(p)->kind != TOKEN_RPAREN) {
        for (;;) {
            if (peek(p)->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_COLON) p->next += 2;  // a name
            if (peek(p)->kind == TOKEN_OPERATOR && peek(p, 1)->kind == TOKEN_COLON) {
                operator_keyword_misused(p, peek(p));
                return nullptr;
            }
            if (peek(p)->kind == TOKEN_DOT_DOT) {
                Token_Kind after = peek(p, 1)->kind;
                if (after == TOKEN_RPAREN || after == TOKEN_COMMA) {
                    diag_error(p->diag, peek(p)->pos,
                               "a procedure type can't take '..': a procedure that takes C's '..' can't be a value");
                    return nullptr;
                }
                type->is_variadic = true;
                type->dots = advance(p)->pos;
            }
            Ast_Type *param = parse_type(p);
            if (!param) return nullptr;
            if (peek(p)->kind == TOKEN_EQUAL) {
                diag_error(p->diag, peek(p)->pos, "a procedure type can't have default values");
                return nullptr;
            }
            array_add(&type->params, param);
            if (peek(p)->kind != TOKEN_COMMA) break;
            if (type->is_variadic) {
                diag_error(p->diag, type->dots, "'..' must be the last parameter");
                return nullptr;
            }
            advance(p);
        }
    }
    if (!expect(p, TOKEN_RPAREN)) return nullptr;
    if (peek(p)->kind == TOKEN_ARROW) {
        advance(p);
        bool listed;
        if (!parse_results(p, &type->results, false, &listed)) return nullptr;
    }
    if (is_directive(peek(p), "c_call")) {
        advance(p);
        type->is_c_call = true;
        if (is_directive(peek(p), "c_call")) {
            diag_error(p->diag, peek(p)->pos, "'#c_call' is written twice");
            return nullptr;
        }
    }
    return type;
}

// An expression inside a type, an array's count or an instance's argument
// (parse_instance_argument), the parser at its first token: no part of a
// parameter's type, so a type in it declares nothing (Parser.in_param_type
// off while it's read), and the height kept for the expression around the
// type stays as it was.
static Ast *parse_expression_in_type(Parser *p) {
    s32 height = p->height;
    bool in_param_type = p->in_param_type;
    p->in_param_type = false;
    Ast *e = parse_expression(p, 1);
    p->in_param_type = in_param_type;
    p->height = height;
    return e;
}

// argument = type | expression
//
// An instance's argument (spec 3.23), the parser at its first token. It is
// a written type when it starts as only a type can, with '*', '[' or '$'
// (which parse_type_level refuses outside a procedure's parameter), or is a
// name, with or without arguments of its own in parentheses, directly
// followed by ',' or ')': Map(string, Map(int, *u8)). Any other is an
// expression, read as an array's count is (parse_expression_in_type), a
// type in it declaring nothing: 4, N + 1, .B, Mode.B, "hi", #type (int) ->
// int, #run f(), and size_of(T) and type_info(T), the built-ins
// parse_primary knows by their name and '(', which would otherwise look
// like instances. A bare name is a written type whatever it names, a
// type's or a constant's: the checker reads one where the struct takes a
// constant as the constant it names. A '(' starts no type here, as a
// constant's value in parentheses may.
//
// A module's instance, J.Map(int, string) (spec 2.14), is a written type
// as an instance is: no expression written so is a constant. But J.Key,
// with no '(', stays an expression, as Mode.B is: whether it names a
// module's type or an enum's member is the checker's to say.
static Ast *parse_instance_argument(Parser *p) {
    Token_Kind kind = peek(p)->kind;
    bool type = kind == TOKEN_STAR || kind == TOKEN_LBRACKET || kind == TOKEN_DOLLAR;
    String text = peek(p)->text;
    bool builtin = string_eq(text, str("size_of")) || string_eq(text, str("type_info"));
    if (kind == TOKEN_IDENT && !(builtin && peek(p, 1)->kind == TOKEN_LPAREN)) {
        s64 after = p->next + 1;
        if (qualified_name_follows(p, 0) && peek(p, 3)->kind == TOKEN_LPAREN) after = p->next + 3;
        if (p->tokens[after].kind == TOKEN_LPAREN) {
            s64 close = closing_paren(p, after);
            after = close < 0 ? after : close + 1;  // a token follows the ')': the last one is TOKEN_EOF
        }
        type = p->tokens[after].kind == TOKEN_COMMA || p->tokens[after].kind == TOKEN_RPAREN;
    }
    return type ? (Ast *)parse_type(p) : parse_expression_in_type(p);
}

// An instance of a generic struct (spec 3.23), Map(string, int), the
// parser past its name (a module's one's too, J.Map, whose qualifier the
// caller sets), at the '(': an AST_TYPE_INSTANCE at the name, its
// arguments in order (parse_instance_argument), kept with its ')'. Whether
// the name is a generic struct's, and how many arguments it takes, is the
// checker's to say.
static Ast_Type *parse_instance(Parser *p, Token *name) {
    advance(p);  // the '('
    Ast_Type *instance = ast_new<Ast_Type>(p->arena, AST_TYPE_INSTANCE, name->pos);
    instance->name = name->text;
    if (peek(p)->kind != TOKEN_RPAREN) {
        for (;;) {
            Ast *argument = parse_instance_argument(p);
            if (!argument) return nullptr;
            array_add(&instance->args, argument);
            if (peek(p)->kind != TOKEN_COMMA) break;
            advance(p);
        }
    }
    Token *close = expect(p, TOKEN_RPAREN);
    if (!close) return nullptr;
    instance->end = close->pos;
    return instance;
}

// The type rule's alternatives: '*' type, '[' [expression | '..'] ']'
// type, a procedure type, an instance (a level each, which parse_type
// counted), a name, or '$' and a name. The type after a '*' or ']' goes
// back through parse_type, so its levels are counted too; a count is read
// inside the level its '[N]' opened, and no other, so its expression
// levels are counted from there.
//
// '$T' declares a type parameter T (spec 7.11), a name the type stands for
// in a generic procedure, which each call infers from its arguments: a type
// name marked so (Ast_Type.declares), at its '$'. Only a procedure
// declaration's parameter's type may declare one, at any depth in it
// (`items: []$T`, `f: ($T) -> T`; Parser.in_param_type), never an array's
// count inside it: anywhere else, a result's type, a field's, a variable's,
// a cast's, size_of's, a type written where a value goes or a procedure
// type outside a parameter, it's "'$' declares a type parameter only in a
// procedure's parameter, as in max :: (a: $T, b: T) -> T", at the '$'.
static Ast_Type *parse_type_level(Parser *p) {
    Token *t = peek(p);
    if (t->kind == TOKEN_STAR) {
        advance(p);
        Ast_Type *pointer = ast_new<Ast_Type>(p->arena, AST_TYPE_POINTER, t->pos);
        pointer->pointee = parse_type(p);
        return pointer->pointee ? pointer : nullptr;
    }
    if (t->kind == TOKEN_LBRACKET) {
        advance(p);
        // '[..]' is a resizable array's, '[]' a view's, anything else an
        // array's count.
        Ast_Kind kind = AST_TYPE_ARRAY;
        if (peek(p)->kind == TOKEN_DOT_DOT) {
            advance(p);
            kind = AST_TYPE_RESIZABLE;
        } else if (peek(p)->kind == TOKEN_RBRACKET) {
            kind = AST_TYPE_VIEW;
        }
        Ast_Type *type = ast_new<Ast_Type>(p->arena, kind, t->pos);
        if (kind == AST_TYPE_ARRAY) {
            // The count is an expression, no part of the parameter's type:
            // a type in it declares nothing.
            type->count = parse_expression_in_type(p);
            if (!type->count) return nullptr;
        }
        if (!expect(p, TOKEN_RBRACKET)) return nullptr;
        type->element = parse_type(p);
        return type->element ? type : nullptr;
    }
    if (t->kind == TOKEN_LPAREN) return parse_proc_type(p);
    if (t->kind == TOKEN_DOLLAR) {
        if (!p->in_param_type) {
            diag_error(p->diag, t->pos,
                       "'$' declares a type parameter only in a procedure's parameter, as in max :: (a: $T, b: T) -> "
                       "T");
            return nullptr;
        }
        advance(p);
        Token *name = expect(p, TOKEN_IDENT);
        if (!name) return nullptr;
        Ast_Type *named = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, t->pos);
        named->name = name->text;
        named->declares = true;
        p->read_a_dollar = true;
        return named;
    }
    if (t->kind == TOKEN_IDENT) {
        // J.Value: the node at the name, as a member is at its own, starting
        // at the qualifier.
        Token *qualifier = nullptr;
        Token *name = t;
        if (qualified_name_follows(p, 0)) {
            qualifier = advance(p);
            advance(p);  // the '.'
            name = peek(p);
        }
        advance(p);
        Ast_Type *type = nullptr;
        if (peek(p)->kind == TOKEN_LPAREN) {
            type = parse_instance(p, name);
            if (!type) return nullptr;
        } else {
            type = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, name->pos);
            type->name = name->text;
        }
        if (qualifier) {
            type->qualifier = qualifier->text;
            type->qualifier_pos = qualifier->pos;
            type->start = qualifier->pos;
        }
        return type;
    }
    error_expected_or_load(p, "a type");
    return nullptr;
}

// A type written on its own, a parameter's, a result's or a field's, with
// its levels (Ast_Type.levels): the checker works each out alone, and
// counts them (checker.cpp's open_declaration).
static Ast_Type *parse_whole_type(Parser *p) {
    take_deepest(p);
    Ast_Type *type = parse_type(p);
    s32 levels = take_deepest(p);
    if (type) type->levels = levels;
    return type;
}

// param = ['using'] ['$'] IDENT ':' ['..'] type ['=' expression]
//
// 'using' before the name marks it (Ast_Param.is_using): the body names
// the fields of the struct it is, or points at, directly (spec 3.21),
// which the checker says it may be.
//
// '$' before the name bakes it (Ast_Param.is_baked, at its '$'; spec
// 7.11): each call gives a type, `$T: Type`, or a constant, `$N: int`,
// which its instance is made for, and the procedure is generic
// (Parser.read_a_dollar). What it may be is the checker's to say.
//
// A '..' before the type makes the parameter a '..T' one (spec 7.2), which
// takes the call's other arguments: its type as written is T, and the
// checker gives it the type []T. Whether it's the only one is
// parse_procedure's to say.
//
// An expression after the type and a '=' is the parameter's default value
// (spec 7.2), which a call that leaves the parameter out passes: kept with
// its '=' and its levels, counted as a constant's are (parse_constant), since
// the checker works it out with the signature, at the top level. Where a
// default may be (on every parameter after one with a default, and after a
// '..' parameter; on none before it, nor on it; not on a procedure that
// takes C's '..' nor on a #compiler one) is the checker's to say, so a
// misplaced one gives nothing up. A parameter written `n := 0`, its type
// left to its value, is "a parameter needs its type, as in n: int = 0", at
// the ':=', for now.
//
// Its type, and only its, may declare type parameters, `a: $T` (spec 7.11,
// parse_type_level): Parser.in_param_type is set while it's read.
//
// A parameter named operator, `(operator: int)`, is a keyword where a name
// goes: "'operator' is a keyword; ...", at it (operator_keyword_misused).
static Ast_Param *parse_param(Parser *p) {
    Token *first = peek(p);  // where its range starts: the 'using' or the '$' too
    bool is_using = first->kind == TOKEN_USING;
    if (is_using) advance(p);
    Token *dollar = peek(p)->kind == TOKEN_DOLLAR ? advance(p) : nullptr;
    if (peek(p)->kind == TOKEN_OPERATOR && after_a_name(peek(p, 1)->kind)) {
        operator_keyword_misused(p, peek(p));
        return nullptr;
    }
    Token *name = expect(p, TOKEN_IDENT);
    if (!name) return nullptr;
    if (peek(p)->kind == TOKEN_COLON_EQUAL) {
        diag_error(p->diag, peek(p)->pos, "a parameter needs its type, as in n: int = 0");
        return nullptr;
    }
    if (!expect(p, TOKEN_COLON)) return nullptr;
    Ast_Param *param = ast_new<Ast_Param>(p->arena, AST_PARAM, name->pos);
    param->start = first->pos;
    param->name = name->text;
    param->is_using = is_using;
    if (dollar) {
        param->is_baked = true;
        param->dollar = dollar->pos;
        p->read_a_dollar = true;
    }
    if (peek(p)->kind == TOKEN_DOT_DOT) {
        param->is_variadic = true;
        param->dots = advance(p)->pos;
    }
    p->in_param_type = true;
    param->type_expr = parse_whole_type(p);
    p->in_param_type = false;
    if (!param->type_expr) return nullptr;
    if (peek(p)->kind == TOKEN_EQUAL) {
        param->equals = advance(p)->pos;
        take_deepest(p);
        param->default_value = parse_expression(p, 1);
        param->default_levels = take_deepest(p);
        if (!param->default_value) return nullptr;
    }
    return ended(p, param);
}

// C's bare '..' that ends a variadic C function's parameter list, the
// parser at it: the list's last element, after at least one parameter (C's
// rule before C23: va_start finds the other arguments after the last named
// one). The checker says whether the procedure may have it: only a foreign
// one can. False after reporting it misplaced, at the '..'.
static bool parse_variadic_dots(Parser *p, Ast_Proc *proc) {
    Token *dots = advance(p);
    if (proc->params.count == 0) {
        diag_error(p->diag, dots->pos, "'..' needs a parameter before it, as in (format: *u8, ..)");
        return false;
    }
    if (peek(p)->kind == TOKEN_COMMA) {
        diag_error(p->diag, dots->pos, "'..' must be the last parameter");
        return false;
    }
    proc->is_c_variadic = true;
    proc->c_dots_pos = dots->pos;
    return true;
}

// modify = '#modify' block
//
// A generic's #modify block (spec 7.12), the parser at the '#modify': code
// run while compiling, before each new set of bindings its uses give makes
// an instance. Its block is read as a procedure's body, of a procedure of
// its own named #modify, at the directive, with no parameters, as a top-level
// #run { } is (parse_run), whose results are a bool and a string: written
// types made here, at the directive, for the checker to resolve as any
// result's. Whether the declaration may have one is the caller's to say,
// and what may follow it parse_generic_modify's. Null after the block's own
// error.
static Ast_Modify *parse_modify(Parser *p) {
    Token *directive = advance(p);
    Ast_Modify *modify = arena_new<Ast_Modify>(p->arena);
    modify->pos = directive->pos;
    Ast_Proc *proc = ast_new<Ast_Proc>(p->arena, AST_PROC, directive->pos);
    proc->name = str("#modify");
    const char *results[] = {"bool", "string"};
    for (const char *result : results) {
        Ast_Type *type = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, directive->pos);
        type->span_end = token_end(directive);  // written nowhere: the directive stands for it
        type->name = str(result);
        array_add(&proc->results, type);
    }
    proc->body = parse_body(p, proc);
    if (!proc->body) return nullptr;
    finish(p, proc);  // the directive and its block
    proc->modify_of = modify;
    modify->proc = proc;
    return modify;
}

// "#modify is for a generic procedure or struct, as in sum :: (values:
// []$T) -> T #modify { ... } { ... }", at a #modify that isn't a generic's.
static void error_modify_not_generic(Parser *p, Token *directive) {
    diag_error(p->diag, directive->pos,
               "#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { "
               "... }");
}

// A generic's #modify block, after its signature or its parameters, at the
// '#modify' (parse_modify), into *modify: false, the declaration given up,
// after the block's error, or a second #modify after it, "'#modify' is
// written twice", at the second. Or when the block was never closed
// (p->resume set): what the declaration goes on with, the procedure's body
// or the struct's fields, is never read, so it's given up too, a broken
// entry where the top level resumes (parse_top_level_declaration).
static bool parse_generic_modify(Parser *p, Ast_Modify **modify) {
    *modify = parse_modify(p);
    if (!*modify || p->resume >= 0) return false;
    if (is_directive(peek(p), "modify")) {
        diag_error(p->diag, peek(p)->pos, "'#modify' is written twice");
        return false;
    }
    return true;
}

// procedure = '(' [params] ')' ['->' (type {',' type} | '(' type {',' type} ')')]
//               ({'#c_call' | '#no_abc' | '#symmetric' | '#test'} [modify] block | '#foreign' IDENT [STRING] ';'
//                | '#compiler' ';')
// params    = param {',' param} [',' '..']
//
// Several results are written as a list after the arrow, with or without
// parentheses (spec 6.7): divmod :: (a: int, b: int) -> int, int { ... }, or
// -> (int, int), as a procedure type writes them. The list ends at the
// body's '{' or the directive, which no type goes on with. #no_abc (Jai's
// name: no array bounds checks) turns off the bounds checks of the body that
// must follow it (spec 6.5); #c_call makes the procedure one C can call
// (spec 7.6). Each is written once, in either order ("'#c_call' is written
// twice"). A foreign procedure is C's already, and takes neither: #c_call
// before #foreign is "a foreign procedure is C's already: it takes no
// '#c_call'", #no_abc "expected '{'". A #load there is "#load can only be at
// the top level", and a #scope_ directive "#scope_file can only be at the
// top level", unless the recovery resumes at it: the '{' is then what's
// missing (error_expected_or_load). A #run, an #if, a #caller_location, a
// #type, a #complete, a #through, a #tagged or a library's directive
// there is "expected '{'" (on the next line, a #run, an #if or a #scope_
// directive is the top-level declaration the recovery resumes at). A string
// after #foreign's library is the C function's name, when it isn't the
// procedure's own (c_free :: (p: *void) #foreign libc "free";): the procedure
// keeps its name in Rig. #compiler, Jai's directive, declares a procedure the
// compiler does itself, while compiling (spec 7.9), with no body:
// `create_workspace :: (name: string) -> Workspace #compiler;`. It's no C
// function, so it takes no #c_call either ("a #compiler procedure is the
// compiler's: it takes no '#c_call'"), #no_abc before it is "expected '{'",
// as before #foreign, and the ';' must follow it. A generic procedure may
// have a #modify block after its #no_abc (spec 7.12, parse_generic_modify;
// a generic is never #c_call, which the checker says), and then its body
// must follow: any directive there is "expected '{'", but a second #modify,
// "'#modify' is written twice", and a #load, "#load can only be at the top
// level", or an #import, "#import can only be at the top level", as after a
// signature. On a procedure that isn't generic, one that read no '$', it's
// "#modify is for a generic procedure or struct, ...", at it. Any other
// directive but these is "unknown directive '#foo'".
//
// Each element of the parameter list is a parameter or, last, C's bare '..'
// of a variadic C function (printf :: (format: *u8, ..) -> s32 #foreign
// libc;). The loop looks at an element's first token to tell them apart: an
// identifier, or a using parameter's 'using' (spec 3.21), begins a
// parameter, whatever its type turns out to be (a procedure's type, when
// #foreign parameters get them, is still IDENT ':' and a type), and '..' is
// the end. A '..T' parameter (`rest: ..int`, spec 7.2) takes every argument
// after the fixed ones, the parameters before it, so a procedure has one at
// most: a second is "a procedure takes at most one '..' parameter", at its
// '..', and the declaration is given up. Parameters may follow it (issue
// #197): each takes only its default value, which the checker makes sure
// it has (`log :: (format: string, args: ..Any, loc: Source_Code_Location =
// #caller_location)`). A parameter may have a default value
// (`times: int = 2`, spec 7.2), read with it (parse_param) before the body,
// so its levels aren't the body's; which parameters may have one is the
// checker's to say. A parameter's type that declares a type parameter, `a:
// $T` (spec 7.11), or a '$' before a parameter's name, `$N: int`, makes the
// procedure generic (Ast_Proc.is_generic); what a generic may be (not
// #foreign, #c_call nor #compiler) is the checker's to say too, so the
// #foreign's place is kept (Ast_Proc.foreign_pos), as #c_call's and
// #compiler's are.
//
// An operator's declaration (spec 7.13, parse_operator) is read here too,
// its signature, directives and body a procedure's, with two differences.
// Its directives may hold #symmetric, once, before any #modify block
// (written twice, "'#symmetric' is written twice"); on any other procedure
// that is "#symmetric is for an operator, as in operator * :: (v: Vec2, s:
// float) -> Vec2 #symmetric { ... }", at it. And it is Rig's own, a
// procedure a use of the operator calls: #foreign, #compiler or #c_call
// after its signature is "an operator takes no '#foreign'" (or
// '#compiler', '#c_call', '#test'), at the directive.
//
// #test (spec 7.14) marks a procedure a test, `t :: (s: *Test_State) #test {
// ... }`, written once, among #c_call and #no_abc in any order ("'#test' is
// written twice"). A test has a body, so #foreign or #compiler after it is "a
// test has a body: it takes no '#foreign'" (or '#compiler'), at the #test
// (Ast_Proc.test_pos). What a test's signature may be is the checker's to say.
//
// proc is the procedure being declared, its name and place set, at its
// signature's '('.
static Ast_Proc *parse_procedure_rest(Parser *p, Ast_Proc *proc) {
    if (!expect(p, TOKEN_LPAREN)) return nullptr;
    bool gathers = false;  // a '..T' parameter was read
    p->read_a_dollar = false;
    if (peek(p)->kind != TOKEN_RPAREN) {
        for (;;) {
            if (peek(p)->kind == TOKEN_DOT_DOT) {
                if (!parse_variadic_dots(p, proc)) return nullptr;
                break;
            }
            Ast_Param *param = parse_param(p);
            if (!param) return nullptr;
            if (param->is_variadic) {
                if (gathers) {
                    diag_error(p->diag, param->dots, "a procedure takes at most one '..' parameter");
                    return nullptr;
                }
                gathers = true;
            }
            array_add(&proc->params, param);
            if (peek(p)->kind != TOKEN_COMMA) break;
            advance(p);
        }
    }
    if (!expect(p, TOKEN_RPAREN)) return nullptr;
    proc->is_generic = p->read_a_dollar;
    if (peek(p)->kind == TOKEN_ARROW) {
        advance(p);
        bool listed;
        if (!parse_results(p, &proc->results, true, &listed)) return nullptr;
        while (!listed && peek(p)->kind == TOKEN_COMMA) {
            advance(p);
            Ast_Type *result = parse_whole_type(p);
            if (!result) return nullptr;
            array_add(&proc->results, result);
        }
    }

    for (Token *t = peek(p); t->kind == TOKEN_DIRECTIVE; t = peek(p)) {
        bool c_call = is_directive(t, "c_call");
        if (proc->op != TOKEN_EOF &&
            (c_call || is_directive(t, "foreign") || is_directive(t, "compiler") || is_directive(t, "test"))) {
            diag_error(p->diag, t->pos, "an operator takes no '#" STR_FMT "'", STR_ARG(t->text));
            return nullptr;
        }
        if (is_directive(t, "symmetric")) {
            if (proc->op == TOKEN_EOF) {
                diag_error(p->diag, t->pos,
                           "#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 "
                           "#symmetric { ... }");
                return nullptr;
            }
            if (proc->is_symmetric) {
                diag_error(p->diag, t->pos, "'#symmetric' is written twice");
                return nullptr;
            }
            proc->is_symmetric = true;
            proc->symmetric_pos = t->pos;
            advance(p);
            continue;
        }
        if (c_call || is_directive(t, "no_abc") || is_directive(t, "test")) {
            bool test = is_directive(t, "test");
            bool *marked = c_call ? &proc->is_c_call : test ? &proc->is_test : &proc->no_bounds_checks;
            if (*marked) {
                diag_error(p->diag, t->pos, "'#" STR_FMT "' is written twice", STR_ARG(t->text));
                return nullptr;
            }
            *marked = true;
            if (c_call) proc->c_call_pos = t->pos;
            if (test) proc->test_pos = t->pos;
            advance(p);
            continue;
        }
        if (is_directive(t, "modify")) {
            if (!proc->is_generic) {
                error_modify_not_generic(p, t);
                return nullptr;
            }
            if (!parse_generic_modify(p, &proc->modify)) return nullptr;
            break;  // the body follows
        }
        // Where the '{' should be: parse_block reports it. A #run, an #if or
        // a #scope_ directive starting the next line is where the recovery
        // resumes, as a #load is. A #caller_location is a value, as a #run
        // is, a #type starts one, a #complete or a #through is part of a
        // switch, a #tagged part of a union's declaration, and a #library, a
        // #system_library or a #system_framework part of a library's, so none
        // is an unknown directive here either (spec 2.7).
        if (is_top_level_directive(t) || is_directive(t, "caller_location") || is_directive(t, "type") ||
            is_directive(t, "complete") || is_directive(t, "through") || is_directive(t, "tagged") ||
            is_library_directive(t)) {
            break;
        }
        bool compiler = is_directive(t, "compiler");
        if (!compiler && !string_eq(t->text, str("foreign"))) {
            diag_error(p->diag, t->pos, "unknown directive '#" STR_FMT "'", STR_ARG(t->text));
            return nullptr;
        }
        if (proc->is_test) {
            diag_error(p->diag, proc->test_pos, "a test has a body: it takes no '#" STR_FMT "'", STR_ARG(t->text));
            return nullptr;
        }
        if (proc->no_bounds_checks) {
            error_expected(p, token_kind_name(TOKEN_LBRACE));
            return nullptr;
        }
        if (proc->is_c_call) {
            diag_error(p->diag, proc->c_call_pos,
                       compiler ? "a #compiler procedure is the compiler's: it takes no '#c_call'"
                                : "a foreign procedure is C's already: it takes no '#c_call'");
            return nullptr;
        }
        Position directive = advance(p)->pos;
        if (compiler) {
            // The compiler does it (spec 7.9): a declaration alone, which
            // the checker allows only in a module that ships with rig.
            if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
            proc->is_compiler = true;
            proc->compiler_pos = directive;
            return proc;
        }
        Token *library = expect(p, TOKEN_IDENT);
        if (!library) return nullptr;
        // The C function's name, when it isn't the procedure's: any string
        // here; the checker says which can be one (an empty one can't).
        if (peek(p)->kind == TOKEN_STRING) {
            Token *c_name = advance(p);
            proc->has_c_name = true;
            proc->c_name = c_name->string_value;
            proc->c_name_pos = c_name->pos;
        }
        if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
        proc->is_foreign = true;
        proc->foreign_pos = directive;
        proc->foreign_library = library->text;
        proc->library_pos = library->pos;
        return proc;
    }
    proc->body = parse_body(p, proc);
    return proc->body ? proc : nullptr;
}

// The procedure `name` declares, the parser after its '::'
// (parse_procedure_rest).
static Ast_Proc *parse_procedure(Parser *p, Token *name) {
    Ast_Proc *proc = ast_new<Ast_Proc>(p->arena, AST_PROC, name->pos);
    proc->name = name->text;
    return parse_procedure_rest(p, proc);
}

static void resume_after_stray_tokens(Parser *p, s64 from, s64 resume);

// What braced_next found before the next field of a struct or member of an
// enum.
enum Braced_Next : u8 {
    BRACED_ITEM,     // a field or a member, or a mistake where one should be: the caller's to read
    BRACED_SKIPPED,  // a #load or an #import, skipped (reported, or kept in the caller's loads)
    BRACED_ENDED,    // the declaration is given up, its error said: the braces were never closed
                     // ("expected '}'", p->resume set), or an #if is among them
};

// How many of the braces open before the next token the '}'s from it on
// close before a declaration only the top level has (declaration_at). One
// inside braces opened after the next token, an #if's branch or an
// anonymous member's, isn't looked at. Nor is an #if one, even with a
// procedure in a branch: it may be among a type's fields too. The count is
// made once for every token, as closes_to_come's is, so a file of many
// types whose '}' is missing isn't read up to that declaration at each.
static s32 closes_before_declaration(Parser *p) {
    if (!p->closes_before) {
        s64 last = p->tokens.count - 1;  // its TOKEN_EOF
        p->closes_before = arena_new_array<s32>(p->arena, p->tokens.count);
        Array<s32> after = {};  // the count after each '}' whose '{' isn't reached yet
        for (s64 i = last - 1; i >= 0; i--) {
            Token *t = &p->tokens[i];
            s32 closes = p->closes_before[i + 1];
            if (t->kind == TOKEN_RBRACE) {
                array_add(&after, closes);
                closes++;
            } else if (t->kind == TOKEN_LBRACE) {
                closes = after.count ? array_pop(&after) : 0;
            } else if (!is_directive(t, "if") && declaration_at(p, i)) {
                closes = 0;
            }
            p->closes_before[i] = closes;
        }
        array_free(&after);
    }
    return p->closes_before[p->next];
}

// The '}' that closes the struct, union or enum given up at the next token,
// an #if where one of its fields or members goes (braced_next), past those
// of the anonymous members open there. -1 when it's missing: the '}'s from
// there to the end of the file are too few to close it and the top-level
// #ifs' branches around it (closes_to_come), or a declaration only the top
// level has comes before it, outside any braces opened after the #if
// (closes_before_declaration), so that a '}' too many further on isn't
// taken for it.
static s64 type_close(Parser *p) {
    s32 open = p->anonymous + 1;  // the braces open where a field goes
    if (closes_to_come(p) < p->branches + open || closes_before_declaration(p) < open) return -1;
    for (s64 i = p->next;; i++) {
        Token_Kind kind = p->tokens[i].kind;
        RIG_ASSERT(kind != TOKEN_EOF);  // the counts say the '}' comes
        if (kind == TOKEN_LBRACE) open++;
        if (kind == TOKEN_RBRACE && --open == 0) return i;
    }
}

// Before a struct's field or an enum's member, with the column-1 loads up
// to here starting at *first_load (-1 for none) and kept, not reported yet,
// in *loads: the braces' end without their '}', or a load or an #if among
// them, as parse_members says. `among` is what an #if's message calls what
// they hold, "a struct's fields".
static Braced_Next braced_next(Parser *p, const char *among, s64 *first_load, Array<Token *> *loads) {
    // A #run in column 1 is the top level's, and so is an #if there when the
    // braces' '}' is missing.
    Token *t = peek(p);
    bool is_if = is_directive(t, "if");
    s64 close = is_if ? type_close(p) : -1;
    bool top_level_directive = (is_directive(t, "run") || is_if) && t->pos.col == 1;
    if (t->kind == TOKEN_EOF || (close < 0 && (top_level_directive || starts_declaration(p)))) {
        // Those loads are the top level's, read again there.
        array_free(loads);
        if (*first_load >= 0) p->next = *first_load;
        error_expected(p, token_kind_name(TOKEN_RBRACE));
        p->resume = p->next;
        return BRACED_ENDED;
    }
    if (is_load_or_import(t)) {
        bool in_column_1 = t->pos.col == 1;
        if (in_column_1 && *first_load < 0) *first_load = p->next;
        array_add(loads, skip_misplaced_load(p));
        if (!in_column_1) {
            report_misplaced_loads(p, loads);
            *first_load = -1;
        }
        return BRACED_SKIPPED;
    }
    report_misplaced_loads(p, loads);
    *first_load = -1;
    if (is_if) {
        diag_error(p->diag, t->pos, "#if can't be among %s, for now", among);
        // The skipping after the error starts at the '}', past whatever is in
        // column 1 before it.
        if (close >= 0) resume_after_stray_tokens(p, p->next, close);
        return BRACED_ENDED;
    }
    return BRACED_ITEM;
}

// After a field of `s` that began at token `start` failed, its error said: a
// constant or a global in column 1, when the fields before it aren't there,
// is the top level's, pasted there or after the '}' forgotten, and the top
// level resumes at it (p->resume). But not when the '}' comes and nothing
// tells that it's the type's (closed_type_end). Always false, for the caller
// to return.
static bool pasted_field(Parser *p, Ast_Struct *s, s64 start) {
    if (p->tokens[start].pos.col > 1 || !s->fields.count || s->fields[0]->start.col == 1) return false;
    s64 failed = p->next;
    p->next = start;
    s64 pasted_end;
    if (closes_to_come(p) < p->branches + p->anonymous + 1 || closed_type_end(p, p->declaration, &pasted_end) >= 0) {
        p->resume = start;
    }
    p->next = failed;
    return false;
}

// members = '{' {member} '}'
// member  = ['using'] IDENT ':' type ';' | ('struct' | 'union') members ';'
//
// The braces of struct s, after its keyword: a struct's fields or a union's
// members (parse_struct), or an anonymous member's (spec 3.19), read alike,
// by the same rules, s's own keyword saying which messages. Every field
// ends with its ';', the last too. A column-1 declaration of a procedure or
// a type, or a #run { (starts_declaration), before the '}' means the braces
// were never closed: "expected '}'" there, where the top level resumes
// (p->resume). So does any #run in column 1: a struct holds no code, so it
// can only be the top level's. A #run anywhere else among the fields is
// "expected a field's name" ("a member's name" in a union). An #if in
// column 1 ends the fields too, read as the top level's, when their '}' is
// missing (type_close). Any other is among them, and fields compiled
// conditionally aren't in the language yet (spec 4.9): "#if can't be among a
// struct's fields, for now" ("... among a union's members ..."), at the
// '#if', and the declaration is given up, up to its '}' when it has one, so
// nothing in column 1 before that is the top level's. A #load among the
// fields is reported and skipped, as in a body (skip_misplaced_load), and
// the fields after it are kept. A #scope_ directive (spec 2.14) in column 1
// ends the fields too (starts_declaration), read as the top level's;
// anywhere else among them it's "#scope_file can only be at the top
// level", at it, and the declaration is given up, though not up to its '}'
// as at an #if: the top level resumes at an #if or a procedure's
// declaration in column 1 before it (skip_to_next_declaration).
//
// The #loads in column 1 right before such an end are read again at the
// top level, as after a body never closed (parse_block_rest): "expected
// '}'" is reported at the first of them, and the top level resumes there,
// so the files they name are still loaded. So one in column 1 is only
// reported as misplaced once known to stay among the fields: when a field,
// a load not in column 1 or an #if that's among them follows it, or the '}'
// closes. Fields in column 1 aren't read again as globals, as a body's
// would be: a field is written as a global is, so nothing tells a forgotten
// '}' before a global from a field that wasn't indented. But a constant, or
// a global with a value, is no field, and in column 1 after indented fields
// it's the top level's, which resumes at it (pasted_field).
//
// 'union' or 'struct' where a field's name goes starts an anonymous
// member: an Ast_Field with no name, at the keyword, whose `anonymous` is
// the struct its braces hold, ended by its ';' as any field is. A named
// field of an anonymous type (x: union { ... };) isn't in the language: its
// type is "expected a type", as `x: struct` is. Anonymous members' braces
// inside each other are levels (MAX_DEPTH), as blocks are: past the limit,
// "anonymous members are nested too deeply (more than 1000 levels)", at the
// keyword of the one too deep.
//
// 'using' before a named field's name marks it (Ast_Field.is_using): the
// fields of the struct it holds, or points at, are reached as its own
// struct's (spec 3.21), which the checker says it may hold. Only a named
// field takes it: `using union {` is "expected a field's name, found
// 'union'", at the keyword, as any other thing where the name goes.
//
// A tagged union's members (spec 3.20) are read as a union's, by its
// messages, but named ones only: 'union' or 'struct' among them is "a
// tagged union's member needs a name, as in circle: Circle;", at the
// keyword. Nor is a tagged union an anonymous member anywhere: `union
// #tagged {` among a struct's or a union's fields is "a tagged union can't
// be an anonymous member; declare it, as in Shape :: union #tagged { ...
// }", at the directive (among a tagged union's members, the message above,
// at the `union`; `struct #tagged {` is parse_struct's "#tagged is for a
// union"). Either gives the declaration up. Nor is a tagged union's member
// 'using': "a tagged union's member can't be 'using': its members are read
// in a switch", at the 'using', since one would reach a member's fields
// outside the switch that knows which member the union holds.
//
// An enum's members are in braces too (parse_enum), which end the same way:
// braced_next is what both do before each field or member. False after an
// error, reported: the declaration is given up.
static bool parse_members(Parser *p, Ast_Struct *s) {
    if (!expect(p, TOKEN_LBRACE)) return false;
    s64 first_load = -1;        // where the column-1 loads up to here start, or -1
    Array<Token *> loads = {};  // those loads, not reported yet
    bool members = s->is_union || s->is_tagged;  // a union's words, "member", not "field"
    while (peek(p)->kind != TOKEN_RBRACE) {
        Braced_Next next = braced_next(p, members ? "a union's members" : "a struct's fields", &first_load, &loads);
        if (next == BRACED_ENDED) return false;
        if (next == BRACED_SKIPPED) continue;
        Token *field_name = peek(p);
        if (is_scope_directive(field_name)) {
            error_misplaced_load(p, field_name);
            return false;
        }
        if (field_name->kind == TOKEN_UNION || field_name->kind == TOKEN_STRUCT) {
            if (s->is_tagged) {
                diag_error(p->diag, field_name->pos, "a tagged union's member needs a name, as in circle: Circle;");
                return false;
            }
            if (p->anonymous == MAX_DEPTH) {
                diag_error(p->diag, field_name->pos, "anonymous members are nested too deeply (more than %d levels)",
                           MAX_DEPTH);
                return false;
            }
            advance(p);
            if (is_directive(peek(p), "tagged")) {
                diag_error(p->diag, peek(p)->pos,
                           field_name->kind == TOKEN_UNION
                               ? "a tagged union can't be an anonymous member; declare it, as in Shape :: union "
                                 "#tagged { ... }"
                               : "#tagged is for a union, as in Shape :: union #tagged { ... }");
                return false;
            }
            Ast_Struct *inner = ast_new<Ast_Struct>(p->arena, AST_STRUCT, field_name->pos);
            inner->is_union = field_name->kind == TOKEN_UNION;
            Ast_Field *field = ast_new<Ast_Field>(p->arena, AST_FIELD, field_name->pos);
            field->anonymous = inner;
            p->anonymous++;
            bool fine = parse_members(p, inner);
            p->anonymous--;
            if (fine) finish(p, inner);  // its keyword to its '}'
            if (!fine || !expect(p, TOKEN_SEMICOLON)) return false;
            finish(p, field);  // and its ';'
            array_add(&s->fields, field);
            continue;
        }
        Token *first = field_name;  // where its range starts: the 'using' too
        bool is_using = field_name->kind == TOKEN_USING;
        if (is_using) {
            if (s->is_tagged) {
                diag_error(p->diag, field_name->pos,
                           "a tagged union's member can't be 'using': its members are read in a switch");
                return false;
            }
            advance(p);
            field_name = peek(p);
        }
        if (field_name->kind != TOKEN_IDENT) {
            error_expected(p, members ? "a member's name" : "a field's name");
            return false;
        }
        s64 start = p->next;
        advance(p);
        if (!expect(p, TOKEN_COLON)) {
            Token_Kind after = peek(p)->kind;
            return (after == TOKEN_COLON_COLON || after == TOKEN_COLON_EQUAL) && pasted_field(p, s, start);
        }
        Ast_Field *field = ast_new<Ast_Field>(p->arena, AST_FIELD, field_name->pos);
        field->start = first->pos;
        field->name = field_name->text;
        field->is_using = is_using;
        field->type_expr = parse_whole_type(p);
        if (!field->type_expr) return false;
        if (!expect(p, TOKEN_SEMICOLON)) return peek(p)->kind == TOKEN_EQUAL && pasted_field(p, s, start);
        finish(p, field);
        array_add(&s->fields, field);
    }
    report_misplaced_loads(p, &loads);
    advance(p);  // the '}'
    return true;
}

// struct_params = '(' struct_param {',' struct_param} ')'
// struct_param  = IDENT ':' type
//
// A generic struct's parameters (spec 3.23), the parser at the '(' after
// 'struct': each a name and its type, `K: Type` a type parameter, any other
// a constant one, which the checker says it may be. Every instance gives
// them all, so none is written as a procedure's may be: "a struct's
// parameters take no '$': each instance gives them all, as in Map :: struct
// (K: Type, V: Type)", at the '$'; "a struct's parameter can't be
// 'using'", at the 'using'; "a struct's parameter can't be '..'", at the
// '..'; "a struct's parameter can't have a default value, for now", at the
// '=', as a procedure's '$' parameter can't, for now. A struct with none is
// written without them: "a struct with no parameters has no '()', as in
// Vec2 :: struct { x: float; }", at the '('. Each gives the declaration up:
// false.
static bool parse_struct_params(Parser *p, Ast_Struct *s) {
    Token *open = advance(p);
    if (peek(p)->kind == TOKEN_RPAREN) {
        diag_error(p->diag, open->pos, "a struct with no parameters has no '()', as in Vec2 :: struct { x: float; }");
        return false;
    }
    for (;;) {
        Token *t = peek(p);
        if (t->kind == TOKEN_DOLLAR) {
            diag_error(p->diag, t->pos,
                       "a struct's parameters take no '$': each instance gives them all, as in Map :: struct (K: "
                       "Type, V: Type)");
            return false;
        }
        if (t->kind == TOKEN_USING) {
            diag_error(p->diag, t->pos, "a struct's parameter can't be 'using'");
            return false;
        }
        Token *name = expect(p, TOKEN_IDENT);
        if (!name || !expect(p, TOKEN_COLON)) return false;
        if (peek(p)->kind == TOKEN_DOT_DOT) {
            diag_error(p->diag, peek(p)->pos, "a struct's parameter can't be '..'");
            return false;
        }
        Ast_Param *param = ast_new<Ast_Param>(p->arena, AST_PARAM, name->pos);
        param->name = name->text;
        param->type_expr = parse_whole_type(p);
        if (!param->type_expr) return false;
        if (peek(p)->kind == TOKEN_EQUAL) {
            diag_error(p->diag, peek(p)->pos, "a struct's parameter can't have a default value, for now");
            return false;
        }
        finish(p, param);
        array_add(&s->params, param);
        if (peek(p)->kind != TOKEN_COMMA) break;
        advance(p);
    }
    s->is_generic = true;
    return expect(p, TOKEN_RPAREN) != nullptr;
}

// struct = ('struct' [struct_params [modify]] | 'union' ['#tagged' [IDENT]]) members
//
// A struct's declaration, or a union's (spec 3.19), after IDENT '::' (the
// caller read them, and saw 'struct' or 'union'): its fields as
// parse_members reads them, the members of the grammar (parser.h).
//
// A struct with parameters is generic (spec 3.23, parse_struct_params). A
// union takes none, for now, nor does a tagged one: "a union can't take
// parameters, for now", at the '(', the declaration given up. A generic
// struct may have a #modify block after its parameters (spec 7.12,
// parse_generic_modify); any other struct or union is "#modify is for a
// generic procedure or struct, ...", at the '#modify', given up too.
//
// `union #tagged` declares a tagged union (spec 3.20): a name after the
// directive is its tag's type, only a name, as an enum's integer type is
// (parse_enum), which type it may be being the checker's to say; anything
// else there but the '{' (union #tagged *u8 {) is "expected '{'". Its
// members are named ones only (parse_members), at least one: with none
// there would be no zero value, its first member's, so empty braces are "a
// tagged union needs at least one member", at its name. After 'struct',
// "#tagged is for a union, as in Shape :: union #tagged { ... }", at the
// directive. Either mistake gives the declaration up.
static Ast *parse_struct(Parser *p, Token *name) {
    Token *keyword = advance(p);  // 'struct' or 'union'
    Ast_Struct *s = ast_new<Ast_Struct>(p->arena, AST_STRUCT, name->pos);
    s->name = name->text;
    s->is_union = keyword->kind == TOKEN_UNION;
    if (is_directive(peek(p), "tagged")) {
        Token *tagged = advance(p);
        if (!s->is_union) {
            diag_error(p->diag, tagged->pos, "#tagged is for a union, as in Shape :: union #tagged { ... }");
            return nullptr;
        }
        s->is_union = false;
        s->is_tagged = true;
        if (peek(p)->kind == TOKEN_IDENT) {
            Token *type = advance(p);
            s->tag_expr = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, type->pos);
            s->tag_expr->span_end = token_end(type);
            s->tag_expr->name = type->text;
        }
    }
    if (peek(p)->kind == TOKEN_LPAREN) {
        if (s->is_union || s->is_tagged) {
            diag_error(p->diag, peek(p)->pos, "a union can't take parameters, for now");
            return nullptr;
        }
        if (!parse_struct_params(p, s)) return nullptr;
    }
    if (is_directive(peek(p), "modify")) {
        if (!s->is_generic) {
            error_modify_not_generic(p, peek(p));
            return nullptr;
        }
        if (!parse_generic_modify(p, &s->modify)) return nullptr;
    }
    if (!parse_members(p, s)) return nullptr;
    if (s->is_tagged && !s->fields.count) {
        diag_error(p->diag, s->pos, "a tagged union needs at least one member");
        return nullptr;
    }
    return s;
}

// enum = ('enum' | 'enum_flags') [IDENT] '{' {IDENT ['::' expression] ';'} '}'
//
// An enum's members, after IDENT '::' (the caller read them, and saw 'enum'
// or 'enum_flags'), spec 3.18. A name after the keyword is the integer
// type's: only a name, a built-in integer type's or an alias's, though
// which names are is the checker's to say; anything else there but the '{'
// (enum *u8 {) is "expected '{'". Each member is a name, alone or with '::'
// and its value, and ends with its ';', the last too: an Ast_Const at its
// name, its value null when none is written. The braces end as a struct's
// do (parse_members, braced_next): a column-1 declaration or #run before the
// '}' means they were never closed, and so does a #scope_ directive in
// column 1 (spec 2.14, starts_declaration); a #load among the members is
// reported and skipped. An #if in column 1 ends them when the '}' is
// missing, as a struct's fields (type_close); any other is "#if can't be
// among an enum's members, for now", at the '#if', a #scope_ directive
// anywhere else "#scope_file can only be at the top level", at it, and
// anything else where a member's name goes "expected a member's name"; the
// enum is given up in each case.
static Ast *parse_enum(Parser *p, Token *name) {
    Token *keyword = advance(p);  // 'enum' or 'enum_flags'
    Ast_Enum *e = ast_new<Ast_Enum>(p->arena, AST_ENUM, name->pos);
    e->name = name->text;
    e->is_flags = keyword->kind == TOKEN_ENUM_FLAGS;
    if (peek(p)->kind == TOKEN_IDENT) {
        Token *type = advance(p);
        e->type_expr = ast_new<Ast_Type>(p->arena, AST_TYPE_NAME, type->pos);
        e->type_expr->span_end = token_end(type);
        e->type_expr->name = type->text;
    }
    if (!expect(p, TOKEN_LBRACE)) return nullptr;
    s64 first_load = -1;        // as parse_members'
    Array<Token *> loads = {};
    while (peek(p)->kind != TOKEN_RBRACE) {
        Braced_Next next = braced_next(p, "an enum's members", &first_load, &loads);
        if (next == BRACED_ENDED) return nullptr;
        if (next == BRACED_SKIPPED) continue;
        Token *member_name = peek(p);
        if (is_scope_directive(member_name)) {
            error_misplaced_load(p, member_name);
            return nullptr;
        }
        if (member_name->kind != TOKEN_IDENT) {
            error_expected(p, "a member's name");
            return nullptr;
        }
        advance(p);
        // A member's value is read as parse_constant reads a constant's,
        // but here: a member without one is made here all the same, and
        // with parse_constant there would be two ways to make a member and
        // two places that expect its ';', no shorter and less plain.
        Ast_Const *member = ast_new<Ast_Const>(p->arena, AST_CONST, member_name->pos);
        member->name = member_name->text;
        if (peek(p)->kind == TOKEN_COLON_COLON) {
            advance(p);
            take_deepest(p);
            member->value = parse_expression(p, 1);
            member->levels = take_deepest(p);
            if (!member->value) return nullptr;
        }
        if (!expect(p, TOKEN_SEMICOLON)) return nullptr;
        finish(p, member);
        array_add(&e->members, member);
    }
    report_misplaced_loads(p, &loads);
    advance(p);  // the '}'
    return e;
}

// load = '#load' STRING ';' | [IDENT '::'] '#import' STRING ';'
//
// Another file of the program, which the loader reads (parser.h): by its
// path, or, after #import, the module of that name (spec 2.14), which the
// loader finds (Ast_Load.is_import): the project's or one that ships with
// rig. The caller saw the '#load' or the '#import'. The string is decoded
// as any string literal is, by the lexer: "dir\\x.rig" names dir\x.rig.
// Whether it's a path or a module's name is the loader's to say.
//
// What follows says #load; an #import is read the same way, its message
// for a missing string giving a module's name as the example.
//
// A load missing only its ';' is reported, but kept: it's whole without
// it, and losing it would make every use of what the file declares unknown
// too. One with no string names no file to keep, so the parser records
// that the program lacks one (Ast_File.lost_a_file), and those uses aren't
// reported either. Whatever came instead is skipped up to the next
// declaration, as after any error, or to one later on the same line
// (`#load "a.rig" main :: () {}`), as parse_top_level_declaration does
// after stray tokens.
//
// A named import, `J :: #import "json";` (spec 2.14), is an #import whose
// `alias`, the name before its '::', the caller read (parse_declaration):
// J, through which the module's names are reached, J.x. From its '#import'
// on, it is read as any #import is, and at it. Only an #import has a name:
// `J :: #load "x.rig";` is a constant whose value is a misplaced #load.
static void skip_to_next_declaration(Parser *p, s64 start);
static s64 declaration_after_stray_tokens(Parser *p, s64 start);

static Ast *parse_load(Parser *p, Token *alias) {
    s64 start = p->next;
    Token *directive = advance(p);
    bool is_import = is_directive(directive, "import");
    Token *path = peek(p);
    if (path->kind != TOKEN_STRING) {
        note_lost_load(p, directive);
        // A TOKEN_ERROR (a string never closed, say) was reported by the
        // lexer already, as error_expected says.
        if (path->kind != TOKEN_ERROR) {
            diag_error(p->diag, path->pos,
                       is_import ? "expected a string after #import, as in #import \"Basic\";"
                                 : "expected a string after #load, as in #load \"other.rig\";");
        }
        return nullptr;
    }
    advance(p);
    Ast_Load *load = ast_new<Ast_Load>(p->arena, AST_LOAD, directive->pos);
    load->path = path->string_value;
    load->path_pos = path->pos;
    load->is_import = is_import;
    load->file = -1;     // none until the loader follows it
    load->imports = -1;  // nor any scope it imports
    if (alias) {
        load->alias = alias->text;
        load->alias_pos = alias->pos;
        load->start = alias->pos;  // its range holds its name, as a library's does
    }
    // It ends at its ';', or, missing it, at its string: what the recovery
    // passes over after it isn't its own.
    finish(p, load);
    if (expect(p, TOKEN_SEMICOLON)) {
        finish(p, load);
    } else {
        s64 resume = declaration_after_stray_tokens(p, start);
        if (resume >= 0) {
            resume_after_stray_tokens(p, p->next, resume);
        } else {
            skip_to_next_declaration(p, start);
        }
    }
    return load;
}

// library = IDENT '::' '#library' [',' IDENT] STRING ';'
//         | IDENT '::' '#system_library' STRING ';'
//         | IDENT '::' '#system_framework' STRING ';'
//
// A C library the program calls into (spec 7.6): an Ast_Library at `name`,
// which the caller read with its '::' (parse_declaration), so only a
// file's top level declares one, a top-level #if's branch included. The
// caller saw the '#library', the '#system_library' or the
// '#system_framework'. The string is decoded as any string literal is, by
// the lexer; what it may hold, and that only macOS has frameworks, is the
// checker's to say, and where the files are the driver's.
//
// The modifier after a comma, as after cast's, says how #library links:
// dynamic, only through its dynamic file. It's the only one, so any other
// name is "unknown #library modifier 'static'; the one there is is
// 'dynamic'", at it. A system library is always linked dynamically, so
// #system_library takes none: "#system_library takes no modifier: a system
// library is always linked dynamically", at what follows the comma, and
// #system_framework neither, "a framework is always linked dynamically". No
// string after the directive is "expected a string after #library, as in
// raylib :: #library "lib/raylib";" (#system_library's example is
// `opengl :: #system_library "opengl32";`, #system_framework's `cocoa ::
// #system_framework "Cocoa";`). After any of these the
// declaration is given up, and its broken entry keeps the name, as any
// declaration's does after `NAME ::` (broken_entry), so the name is still
// declared.
//
// A library missing only its ';' is reported, but kept, as a load is
// (parse_load): it's whole without it, so its name is declared, and the
// recovery goes on as there. It's marked (Ast_Library.syntax_error): a #run
// never calls into it, as it never runs a procedure with a syntax error.
static Ast *parse_library(Parser *p, Token *name) {
    s64 start = p->next;
    Token *directive = advance(p);
    bool is_framework = is_directive(directive, "system_framework");
    bool is_system = is_framework || is_directive(directive, "system_library");
    bool is_dynamic = false;
    if (peek(p)->kind == TOKEN_COMMA) {
        advance(p);
        Token *modifier = peek(p);
        if (is_system) {
            // A TOKEN_ERROR was reported by the lexer already.
            if (modifier->kind != TOKEN_ERROR) {
                diag_error(p->diag, modifier->pos,
                           is_framework
                               ? "#system_framework takes no modifier: a framework is always linked dynamically"
                               : "#system_library takes no modifier: a system library is always linked dynamically");
            }
            return nullptr;
        }
        if (!expect(p, TOKEN_IDENT)) return nullptr;
        if (!string_eq(modifier->text, str("dynamic"))) {
            diag_error(p->diag, modifier->pos, "unknown #library modifier '" STR_FMT "'; the one there is is 'dynamic'",
                       STR_ARG(modifier->text));
            return nullptr;
        }
        is_dynamic = true;
    }
    Token *path = peek(p);
    if (path->kind != TOKEN_STRING) {
        if (path->kind != TOKEN_ERROR) {
            diag_error(p->diag, path->pos, "expected a string after #" STR_FMT ", as in %s", STR_ARG(directive->text),
                       library_example(directive));
        }
        return nullptr;
    }
    advance(p);
    Ast_Library *library = ast_new<Ast_Library>(p->arena, AST_LIBRARY, name->pos);
    library->name = name->text;
    library->path = path->string_value;
    library->path_pos = path->pos;
    library->is_system = is_system;
    library->is_framework = is_framework;
    library->is_dynamic = is_dynamic;
    finish(p, library);  // as a load's (parse_load)
    if (expect(p, TOKEN_SEMICOLON)) {
        finish(p, library);
    } else {
        library->syntax_error = true;
        s64 resume = declaration_after_stray_tokens(p, start);
        if (resume >= 0) {
            resume_after_stray_tokens(p, p->next, resume);
        } else {
            skip_to_next_declaration(p, start);
        }
    }
    return library;
}

// run = '#run' block | '#run' expression ';'
//
// Code the top level runs while compiling, for its effect (spec 7.8): a
// declaration of its own, which declares no name. The caller saw the
// '#run'. #run e; takes any expression, the whole of it up to the ';', its
// value thrown away: here #run isn't the prefix operator, so #run f() + 1;
// runs f() + 1. #run { ... } runs a block, which only the top level can:
// it runs as a procedure with no parameters or results, named #run, at the
// '#run', so `return;` in it ends it. Either way the node is an Ast_Run,
// is_top_level set. After an error it's null, as any declaration's is, and
// parse_top_level_declaration's recovery follows.
static Ast *parse_run(Parser *p) {
    Token *directive = advance(p);
    Ast_Run *run = ast_new<Ast_Run>(p->arena, AST_RUN, directive->pos);
    run->is_top_level = true;
    if (peek(p)->kind == TOKEN_LBRACE) {
        Ast_Proc *proc = ast_new<Ast_Proc>(p->arena, AST_PROC, directive->pos);
        proc->name = str("#run");
        proc->body = parse_body(p, proc);
        if (!proc->body) return nullptr;
        finish(p, proc);  // the run's range
        run->proc = proc;
        return run;
    }
    run->operand = parse_expression(p, 1);
    if (!run->operand || !expect(p, TOKEN_SEMICOLON)) return nullptr;
    return run;
}

// operator_decl = 'operator' overload_op '::' procedure
// overload_op   = '+' | '-' | '*' | '/' | '%' | '&' | '|' | '^' | '<<' | '>>'
//               | '==' | '!=' | '<' | '<=' | '>' | '>=' | '~'
//               | '+=' | '-=' | '*=' | '/=' | '%=' | '&=' | '|=' | '^=' | '<<=' | '>>='
//
// An operator's declaration (spec 7.13), the parser at its keyword: an
// Ast_Proc at the keyword, its op the operator's token, named `operator`
// and the token's text, `operator+`, its signature, directives and body
// read as a procedure's are (parse_procedure_rest). 'operator' followed by
// ':', ':=', '::' or '=' (after_a_name) declares a name, which can't be
// the keyword (operator_keyword_misused). Which operators may follow it is
// operator_can_be_declared's; another operator, a punctuation or a keyword
// there, `operator && ::`, is "'&&' can't be overloaded; the operators
// that can are + - * / % & | ^ << >> == != < <= > >= ~ and += -= *= /= %=
// &= |= ^= <<= >>=", any other token "expected an operator, found
// identifier 'foo'", at it. Then '::' must follow ("expected '::', found
// '('"), and then the signature's '(': anything else there is "an
// operator is a procedure, as in operator + :: (a: Vec2, b: Vec2) -> Vec2
// { ... }", at it. After an error the declaration is given up, as any is.
static Ast *parse_operator(Parser *p) {
    Token *keyword = advance(p);
    if (after_a_name(peek(p)->kind)) {
        operator_keyword_misused(p, keyword);
        return nullptr;
    }
    Token *op = peek(p);
    if (!operator_can_be_declared(op->kind)) {
        // The keywords and the punctuation are every kind from TOKEN_IF on
        // (lexer.h).
        if (op->kind >= TOKEN_IF) {
            diag_error(p->diag, op->pos,
                       "%s can't be overloaded; the operators that can are + - * / %% & | ^ << >> == != < <= > >= ~ "
                       "and += -= *= /= %%= &= |= ^= <<= >>=",
                       token_kind_name(op->kind));
        } else {
            error_expected_or_load(p, "an operator");
        }
        return nullptr;
    }
    advance(p);
    if (!expect(p, TOKEN_COLON_COLON)) return nullptr;
    Token *open = peek(p);
    if (open->kind != TOKEN_LPAREN) {
        if (open->kind != TOKEN_ERROR) {
            diag_error(p->diag, open->pos,
                       "an operator is a procedure, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }");
        }
        return nullptr;
    }
    Ast_Proc *proc = ast_new<Ast_Proc>(p->arena, AST_PROC, keyword->pos);
    proc->name = string_printf(p->arena, "operator" STR_FMT, STR_ARG(op->text));
    proc->op = op->kind;
    return parse_procedure_rest(p, proc);
}

// top_level = IDENT '::' procedure
//           | operator_decl                                    an operator (spec 7.13)
//           | IDENT '::' struct
//           | IDENT '::' enum                                 enum or enum_flags
//           | IDENT '::' expression ';'                       a constant
//           | IDENT '::' proc_type ';'                        a procedure type's alias
//           | IDENT ':' type ['=' (expression | '---')] ';'   a global variable
//           | IDENT ':=' expression ';'                       a global variable
//           | load                                            #load or #import, a named one too
//           | library                                         a #library, #system_library or #system_framework (spec 7.6)
//           | run
//           | if_directive                                    its branches holding top_level*
//
// (A #scope_ directive, which declares nothing, is
// parse_top_level_declaration's.)
//
// After '::', a procedure's parameters start with '(' ')', '(' IDENT ':',
// '(' IDENT ':=' or '(' '..'. Any other '(' begins a constant's value in
// parentheses: N :: (1 + 2); is a constant. A signature that reaches its
// ';' before any '{' or directive but #c_call is a procedure type's alias
// (proc_type_alias_follows, spec 3.22), `Cb :: (n: int) -> int;`: a
// constant whose value is that type, as it is in a body. A global variable
// is written as a local one; whether its value is known while compiling is
// the checker's to say.
//
// ':' or ':=' followed by a signature (`greet : () {`, `greet := () {`) is
// a procedure's declaration with its '::' mistyped, so it's reported as
// milestone 1 did, "expected '::', found ':'", rather than as a type or a
// value that can't begin with '('. After ':', a procedure type is a
// variable's (`op : (int) -> int = add;`) when its '=' or ';' comes before
// any body or directive (variable_follows); otherwise it's a signature.
// Anything else after the name is "expected '::'": procedures are what's
// most often declared.
//
// A defer is a statement, and only a body has a block to leave: at the top
// level, a top-level #if's branch included, it's "defer can only be in a
// body", at the keyword, rather than "expected identifier". The recovery
// then gives it a broken entry with no name, as any failed declaration,
// unless a declaration comes later on the same line (`defer f :: () {}`):
// defer is then a stray token, and f is read. A push_context is a
// statement too, whose block runs with another context: at the top level
// it's "push_context can only be in a body", at the keyword, with the same
// recovery. A 'using' that starts a declaration, `using Foo;`, is "'using'
// is for a field or a parameter, as in using entity: Entity;" (spec 3.21:
// Rig brings no module's or enum's names into scope with it), at the
// keyword, with the same recovery too. A library is declared by its name,
// so a #library, #system_library or #system_framework that starts a
// declaration is "#library needs a name, as in raylib :: #library "lib/raylib";", at it,
// with the same recovery as well.
static bool variable_follows(Parser *p, s64 open);

static Ast *parse_declaration(Parser *p) {
    if (is_directive(peek(p), "run")) return parse_run(p);
    if (is_directive(peek(p), "if")) return parse_if_directive(p, true);
    if (is_load_or_import(peek(p))) return parse_load(p, nullptr);
    if (peek(p)->kind == TOKEN_DEFER) {
        diag_error(p->diag, peek(p)->pos, "defer can only be in a body");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_PUSH_CONTEXT) {
        diag_error(p->diag, peek(p)->pos, "push_context can only be in a body");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_USING) {
        diag_error(p->diag, peek(p)->pos, "'using' is for a field or a parameter, as in using entity: Entity;");
        return nullptr;
    }
    if (peek(p)->kind == TOKEN_OPERATOR) return parse_operator(p);
    if (is_library_directive(peek(p))) {
        Token *directive = peek(p);
        diag_error(p->diag, directive->pos, "#" STR_FMT " needs a name, as in %s", STR_ARG(directive->text),
                   library_example(directive));
        return nullptr;
    }
    // An else at which a branch inside this one ended has said its message
    // (parse_top_level_block).
    if (peek(p)->kind == TOKEN_ELSE && reported_at(p, peek(p)->pos)) return nullptr;
    Token *name = expect(p, TOKEN_IDENT);
    if (!name) return nullptr;
    Token_Kind after = peek(p)->kind;
    bool signature_follows =
        peek(p, 1)->kind == TOKEN_LPAREN &&
        (after == TOKEN_COLON ? !variable_follows(p, p->next + 1)
                              : after == TOKEN_COLON_EQUAL && parameters_follow(p, p->next + 1));
    if (signature_follows) {
        error_expected(p, token_kind_name(TOKEN_COLON_COLON));
        return nullptr;
    }
    if (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL) {
        Ast_Var *var = parse_variable(p, name, advance(p));
        if (var) var->is_global = true;
        return var;
    }
    if (!expect(p, TOKEN_COLON_COLON)) return nullptr;
    if (is_directive(peek(p), "import")) return parse_load(p, name);
    if (is_library_directive(peek(p))) return parse_library(p, name);
    if (procedure_follows(p, 0) && !proc_type_alias_follows(p, 0)) return parse_procedure(p, name);
    if (peek(p)->kind == TOKEN_STRUCT || peek(p)->kind == TOKEN_UNION) return parse_struct(p, name);
    if (peek(p)->kind == TOKEN_ENUM || peek(p)->kind == TOKEN_ENUM_FLAGS) return parse_enum(p, name);
    return parse_constant(p, name);
}

// Whether the next tokens look like a global variable's declaration to the
// recovery: an identifier in column 1, then ':' or ':='. Column 1 only,
// since a local variable is declared the same way, and is indented.
static bool starts_global(Parser *p) {
    Token *t = peek(p);
    Token_Kind after = peek(p, 1)->kind;
    return t->kind == TOKEN_IDENT && t->pos.col == 1 && (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL);
}

// Counts token `i` into the braces (`depth`) and the parameter list's
// parentheses (`parens`) still open. '{' opens a brace and '}' closes one.
// Only a parameter list's parentheses are counted, since only a parameter
// list holds a name followed by ':' (`n: s32`), which a line can start
// with: a call's or a value's parentheses never do, so a global after one
// whose ')' is missing is still the next declaration. A list starts at a
// '(' followed by ')', IDENT ':' or IDENT ':=', as parse_declaration tells
// a procedure from a constant (`greet (s: *u8,` too, a C habit), or by
// IDENT IDENT, a first parameter missing its ':' (`f :: (a int,`): two
// names in a row never begin an expression, nor does a name and ':='. A
// '(' followed by '..' starts one right after '::', as parse_declaration
// has it too, or after ':', where a type is (or a for's sequence, `for v:
// (`, which a spread can't be either): a spread is only ever a call's
// argument. Elsewhere only C's bare '..' does, one followed by ')' or ',';
// any other is a spread (`f(..xs`). Inside a list every '(' and ')' counts.
// A '{' or '}' ends a list, closed or not: a body has begun or ended, or a
// default value's literal (`p: Vec2 = .{1, 2}`, spec 7.2) has braces, and
// the count is then approximate, which only the recovery after an error
// reads.
static void count_open(Parser *p, s64 i, s64 *depth, s64 *parens) {
    Token_Kind kind = p->tokens[i].kind;
    if (kind == TOKEN_LBRACE || kind == TOKEN_RBRACE) {
        *depth += kind == TOKEN_LBRACE ? 1 : -1;
        *parens = 0;
    } else if (kind == TOKEN_LPAREN) {
        // A token follows a '(': the last one is TOKEN_EOF, and none follows
        // it, so tokens[i + 2] is read only after an IDENT or a '..'.
        Token_Kind before = i > 0 ? p->tokens[i - 1].kind : TOKEN_EOF;
        Token_Kind next = p->tokens[i + 1].kind;
        Token_Kind after = next == TOKEN_IDENT || next == TOKEN_DOT_DOT ? p->tokens[i + 2].kind : TOKEN_EOF;
        bool no_spread = before == TOKEN_COLON_COLON || before == TOKEN_COLON;
        bool list = next == TOKEN_RPAREN ||
                    (next == TOKEN_DOT_DOT && (no_spread || after == TOKEN_RPAREN || after == TOKEN_COMMA)) ||
                    (next == TOKEN_IDENT &&
                     (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_IDENT));
        if (*parens > 0 || list) *parens += 1;
    } else if (kind == TOKEN_RPAREN && *parens > 0) {
        *parens -= 1;
    }
}

// Counts the tokens read since `start`, the one the top-level declaration
// being read began at, as count_open does. The '{'s of the branches that
// ended at an else since then (p->unclosed) aren't open: the '}' each lacks
// was said to be missing, and waiting for it would take the '}' of a branch
// around the declaration, or the rest of the file.
static void count_open_so_far(Parser *p, s64 start, s64 *depth, s64 *parens) {
    for (s64 i = start; i < p->next; i++) count_open(p, i, depth, parens);
    *depth -= p->unclosed;
}

// Whether the next token is a #load that starts a line: a declaration the
// recovery resumes at, outside any braces, so the file it names is still
// loaded and what it declares still known. It's asked only after a
// top-level declaration's first token, by the recovery or by
// load_resumes_here while the declaration is read, so a token came before
// it.
static bool starts_load(Parser *p) {
    RIG_ASSERT(p->next > 0);
    Token *t = peek(p);
    return is_load_or_import(t) && p->tokens[p->next - 1].pos.line != t->pos.line;
}

// Whether the next token is a #run that starts a line, as starts_load asks
// of a #load: the top-level run the recovery resumes at, outside any
// braces, so it's still run. Asked by the recovery only, after a top-level
// declaration's first token, so a token came before it. (Nothing asks it
// while a declaration is read, as load_resumes_here asks of a #load: a
// #run is a value, so where a value is expected it's read as one.)
static bool starts_run(Parser *p) {
    RIG_ASSERT(p->next > 0);
    Token *t = peek(p);
    return is_directive(t, "run") && p->tokens[p->next - 1].pos.line != t->pos.line;
}

// Whether the next token is an #if that starts a line, as starts_run asks
// of a #run: the top-level #if the recovery resumes at, outside any braces,
// so its branches are still read. Asked by the recovery only, after a
// top-level declaration's first token, so a token came before it.
static bool starts_if(Parser *p) {
    RIG_ASSERT(p->next > 0);
    Token *t = peek(p);
    return is_directive(t, "if") && p->tokens[p->next - 1].pos.line != t->pos.line;
}

// Whether the next token is a #scope_ directive that starts a line (spec
// 2.14), as starts_load asks of a #load: where the recovery resumes,
// outside any braces, so the visibility it sets still holds for what
// follows it. Asked after a top-level declaration's first token, so a
// token came before it. (One in column 1 is where it resumes inside braces
// too: starts_declaration.)
static bool starts_scope(Parser *p) {
    RIG_ASSERT(p->next > 0);
    Token *t = peek(p);
    return is_scope_directive(t) && p->tokens[p->next - 1].pos.line != t->pos.line;
}

// Whether the next token is an #if in column 1, which the recovery resumes
// at inside braces too, as at a procedure's declaration in column 1 (but at
// neither in the branches of a top-level #if given up, unless a '}' is
// missing): a branch written unindented, after a body never closed, is
// still read.
static bool if_in_column_1(Parser *p) {
    Token *t = peek(p);
    return is_directive(t, "if") && t->pos.col == 1;
}

// Whether the next token is the '}' that closes the top-level #if branch
// the recovery is in: one outside every brace opened since the failed
// declaration began (`depth`, as skip_to_next_declaration counts them).
// The skipping stops there, without taking it, so the branch closes at its
// own '}' and what follows is read as the declarations after the #if. So it
// does at an else beginning a line outside those braces, before which the
// branch's '}' was forgotten (else_after_missing_close): `A :: 1` then
// `else {`. One in the middle of a line was typed in the declaration, and
// when that declaration is an #if, given up whole, one not left of the
// column its line begins at is its own, passed over with its block, as
// parse_if_directive tells the else of an #if that's kept.
static bool closes_branch(Parser *p, s64 depth) {
    if (p->branches == 0 || depth > 0) return false;
    Token *t = peek(p);
    if (t->kind == TOKEN_RBRACE) return true;
    if (!begins_line(p, p->next) || !else_after_missing_close(p)) return false;
    return !is_directive(&p->tokens[p->declaration], "if") || t->pos.col < line_column(p, p->declaration);
}

// Whether the recovery, once the top-level declaration being read fails
// here, resumes at the next token: a #load starting a line (starts_load)
// outside every brace opened since the declaration began, as
// skip_to_next_declaration counts them. The load is then read again as the
// top-level one it is, and the file it names loaded, so it isn't misplaced
// after all: where a body, a type or a value should be (`N ::` on the line
// before it), the error is the usual one for what's missing. So it does for
// a #scope_ directive starting a line (starts_scope).
static bool load_resumes_here(Parser *p) {
    if (!starts_load(p) && !starts_scope(p)) return false;
    s64 depth = 0;
    s64 parens = 0;
    count_open_so_far(p, p->declaration, &depth, &parens);
    return depth <= 0;
}

// After an error in a declaration that began at token `start`: skips to the
// next token that starts a line and begins a declaration (IDENT '::', an
// operator's `operator + ::` as IDENT '::' is, and so 'operator' followed by
// what follows a name, `operator := 1;`, the name it can't be, a global
// variable's IDENT ':' or ':=' in column 1, or a #load, a #run, an #if or a
// #scope_ directive outside every brace, starts_load, starts_run, starts_if
// and starts_scope), or to the end. A declaration the failed one stopped
// right at (an unclosed block, a missing ';') is kept; otherwise at least
// one token is skipped, so the parser always moves on.
//
// Inside a top-level #if's branch (spec 4.9) it skips as at the top level,
// but stops at the '}' that closes the branch, or at an else beginning a
// line before which that '}' was forgotten (closes_branch), right where the
// failed declaration stopped too, without taking it: the branch closes
// there, so a mistake inside it doesn't swallow the declarations after the
// #if. An #if in column 1 is where it resumes inside braces too, as at a
// procedure's declaration there (if_in_column_1).
//
// But when it's a top-level #if that failed (issue #356), a declaration in
// column 1 inside its braces is a branch's, which may be written unindented,
// and is passed over: the '}'s from there on close those braces and the
// branches around the #if (closes_to_come). Only when they're too few was a
// '}' forgotten before it, and it's where the skipping resumes. One the #if
// stopped right at is kept without counting, as any declaration is: a header
// hardly ever stops there, but an #if nested past MAX_DEPTH does, after its
// branch's '{'.
//
// Inside a body, `N :: 5;` starting a line is a local constant, not the next
// declaration, so the skipping counts braces from `start` on: an IDENT '::'
// inside braces still open is passed over, unless it's a procedure's in
// column 1, or a #run { there (starts_declaration), which parse_block takes
// for a top-level declaration after a body never closed. A #run without
// its block inside braces is passed over too, as a statement of the body
// given up (`#run g();` is one). A constant in column 1 is passed
// over there, as an indented one is. A global variable is taken only outside
// every brace and parameter list still open, even right where the failed
// declaration stopped: an unindented local (`y : int;` in column 1 of a
// body) and a parameter list over two lines (`n: s32` starting the second)
// look like one too. A call's or a value's parentheses left open don't count
// (see count_open): `counter : int = f(1` or `puts("a"` in a body, then a
// global, keeps the global. A declaration written as in C, in column 1, is
// taken where a global is (starts_foreign_declaration).
//
// A #load passed over (inside a body given up, or later on a line) isn't
// reported: the error before it is the one mistake. But the file it names
// isn't loaded, so the program lacks it (p->lost_a_file), as after a #load
// reported misplaced.
static void skip_to_next_declaration(Parser *p, s64 start) {
    s64 depth = 0;   // braces opened and not yet closed since `start`
    s64 parens = 0;  // the same for a parameter list's parentheses
    count_open_so_far(p, start, &depth, &parens);
    // Where the failed declaration stopped, the declaration there is kept: a
    // procedure's or an operator's in column 1, a #run { or an #if there
    // (inside braces too: a body never closed); outside every brace, any
    // IDENT '::' in column 1, a constant's too, 'operator' in column 1 as
    // the name it can't be (`operator := 1;`, operator_keyword_misused), and
    // a #load, a #run, an #if or a #scope_ directive starting a line; and a
    // global's outside every brace and parameter list. So is the '}' of the
    // branch the declaration was in, or the else before which it was
    // forgotten (closes_branch).
    Token *stop = peek(p);
    bool in_column_1 = (stop->kind == TOKEN_IDENT && stop->pos.col == 1 && peek(p, 1)->kind == TOKEN_COLON_COLON) ||
                       (stop->kind == TOKEN_OPERATOR && stop->pos.col == 1);
    bool outside = depth <= 0;
    if (p->next > start &&
        (if_in_column_1(p) || starts_declaration(p) || closes_branch(p, depth) ||
         (outside && (in_column_1 || starts_load(p) || starts_run(p) || starts_if(p) || starts_scope(p))) ||
         (outside && parens <= 0 && (starts_global(p) || starts_foreign_declaration(p))))) {
        return;
    }
    bool in_if = is_directive(&p->tokens[start], "if");
    // At least one token is skipped, whatever it is (a declaration never
    // starts at its branch's '}', or at an else before which that '}' was
    // forgotten, which parse_top_level_block stops at).
    for (bool first = true; peek(p)->kind != TOKEN_EOF; first = false) {
        Token *t = peek(p);
        bool starts_line = p->next == 0 || p->tokens[p->next - 1].pos.line != t->pos.line;
        if (!first && starts_line &&
            ((depth <= 0 && t->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_COLON_COLON) ||
             (depth <= 0 && t->kind == TOKEN_OPERATOR) ||
             ((if_in_column_1(p) || starts_declaration(p)) &&
              (!in_if || closes_to_come(p) < p->branches + depth)))) {
            return;
        }
        if (!first && starts_line && depth <= 0 && parens <= 0 &&
            (starts_global(p) || starts_foreign_declaration(p))) {
            return;
        }
        if (!first && depth <= 0 && (starts_load(p) || starts_run(p) || starts_if(p) || starts_scope(p))) return;
        if (!first && closes_branch(p, depth)) return;
        note_lost_load(p, t);
        count_open(p, p->next, &depth, &parens);
        advance(p);
    }
}

// After a declaration that began at token `start` failed: the declaration
// later on the same line that stray tokens in front of it hid, as in
// `*greet :: () {}` or `@greet :: ...` (a character the lexer refused), or
// -1. That is the first IDENT '::' on the line, if it comes after `start`
// and before any '(' or '{': once a signature or a body has begun, a '::'
// is inside it (`greet : () { x :: 5; }`), not a fresh start. Resuming
// there parses greet whole, so its body is checked and its uses are known;
// skip_to_next_declaration would pass over it, since it doesn't start the
// line. Inside a top-level #if's branch, a '}' ends the search too: it may
// close the branch (`#if A { * } N :: 1;`), and N is then the top level's,
// read once skip_to_next_declaration stops at that '}'. An operator's
// declaration, `* operator + :: (a: Vec2, b: Vec2) ...` (operator_at), is
// found as IDENT '::' is, at its keyword. So is a global's, IDENT ':' or
// IDENT ':=' (`*greet: W :: 5;`, `x: W :: 5; y: V :: 6;`): outside every
// parenthesis and brace only a for's named iterator, `for i: xs`, puts a
// ':' after a name too, and a for is a statement, which no declaration
// follows on its line, so a 'for' ends the search as a '(' does. The
// global is read by itself, so its own failure passes over what it read,
// and it keeps its name; the search would otherwise find its type's name,
// W or V. A name after a '.' that follows a name, or that the failed
// attempt read, is a member's (`#run a.b :: 1;`, `* a.b :: 1;`, `#if OS ==
// .WINDOWS ::`), never a declaration's, so the search passes over it. A
// '.' the attempt never read, after no name, is a stray token in front of
// a declaration, as a '*' is (`.f :: () {}`, `* .f :: () {}`); so is one
// right after the token the attempt began at, even one a #run or an #if
// read as an enum literal (`#run .f :: () {}`), or one after the name it
// began with: `Vec2.add :: (a: int) ...` is add's declaration written as a
// method, as other languages do, and the recovery goes back to add.
//
// The failed attempt may have read such a name itself (p->next is where it
// stopped). A global reads one as its type or value, `l: W ::` half typed
// or `x := W :: 5;`, and fails at the '::' after it: the name is the
// global's, not a declaration, so the search passes over it and goes on
// along the line (`y: W :: 5; f :: () {}` still finds f, as `x := 1 f ::
// () {}` does at the very token x stopped at). Resuming at W would declare
// a constant W: a second message, and 'already declared' beside W's own
// declaration. A #run's or an #if's expression reads one too, as in `#run
// main :: () {}`, and that is a stray directive in front of a declaration,
// as a stray '*' is: the name is returned, and the recovery goes back to
// it. An #if's only when no branch's '{' follows it, or the declaration
// takes a block, its '{' its own (parse_if_directive): `#if F :: 1; true {
// X :: 1; }` is an #if given up, its condition what's wrong, and the
// recovery isn't asked; nor is it for one given up up to its branch's '}'
// (`#if N :: 5` then indented lines and a '}').
static s64 declaration_after_stray_tokens(Parser *p, s64 start) {
    s32 line = p->tokens[start].pos.line;
    // A declaration that begins with a name, as a global does; a #run or an
    // #if begins with its directive.
    bool named = p->tokens[start].kind == TOKEN_IDENT;
    // The token after i always exists: the loop stops at TOKEN_EOF, the last.
    for (s64 i = start; p->tokens[i].kind != TOKEN_EOF && p->tokens[i].pos.line == line; i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACE || kind == TOKEN_FOR) return -1;
        if (kind == TOKEN_RBRACE && p->branches > 0) return -1;
        // A member's name, as in `#run a.b ::`, is never a declaration's; a
        // '.' the failed attempt never read, after no name, is stray, as is
        // one right after start (`Vec2.add ::`, `#run .f ::`).
        if (i > start + 2 && p->tokens[i - 1].kind == TOKEN_DOT &&
            (i - 1 < p->next || p->tokens[i - 2].kind == TOKEN_IDENT)) {
            continue;
        }
        if ((kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) || operator_at(p, i)) {
            if (i == start) return -1;
            if (i >= p->next || !named) return i;
        }
        // The global at start is the one that failed.
        Token_Kind after = p->tokens[i + 1].kind;
        if (i > start && kind == TOKEN_IDENT && (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL) &&
            (i >= p->next || !named)) {
            return i;
        }
    }
    return -1;
}

// Moves on to token `resume`, passing over the tokens from index `from` on:
// the declaration declaration_after_stray_tokens found, the '}' of a type
// given up at an #if among its fields (braced_next), or the token after the
// '}' of a type that a declaration in column 1 was written in
// (read_top_level_declaration). A #load among them isn't reported, as one
// skip_to_next_declaration passes over isn't, but the file it names isn't
// loaded either, so the program lacks it (p->lost_a_file), whether token
// `resume` shares the line or not.
static void resume_after_stray_tokens(Parser *p, s64 from, s64 resume) {
    for (s64 i = from; i < resume; i++) note_lost_load(p, &p->tokens[i]);
    p->next = resume;
}

// The first token from index `from` on, still on the line of token `start`,
// whose kind is one of `kinds` (`count` of them); TOKEN_EOF when the line
// ends without one.
static Token_Kind first_on_line(Parser *p, s64 start, s64 from, const Token_Kind *kinds, s64 count) {
    s32 line = p->tokens[start].pos.line;
    for (s64 i = from; p->tokens[i].kind != TOKEN_EOF && p->tokens[i].pos.line == line; i++) {
        for (s64 k = 0; k < count; k++) {
            if (p->tokens[i].kind == kinds[k]) return kinds[k];
        }
    }
    return TOKEN_EOF;
}

// Whether the '(' at token `open` and its ')' are a signature's parameter
// list, not a call's arguments: the ')' that closes it, on whatever line, is
// followed by what only follows parameters, a body's '{', a return type's
// '->' or a directive (`#foreign`) other than #load, #run, #if and the
// #scope_ ones, which begin the next declaration (is_top_level_directive). A
// call is followed by its ';' (`foo("x");`, `foo(#run);`, a directive inside
// its parentheses), or by the next line's code if the ';' is missing, a
// #load, a #run, an #if or a #scope_ directive too. A '(' never closed
// before the next declaration (an identifier starting a line, then '::') or
// the end shows no signature.
static bool parameters_follow(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open; p->tokens[i].kind != TOKEN_EOF; i++) {
        Token *t = &p->tokens[i];
        bool starts_line = p->tokens[i - 1].pos.line != t->pos.line;  // open >= 1: a name came before
        if (i > open && starts_line && t->kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) {
            return false;
        }
        if (t->kind == TOKEN_LPAREN) depth++;
        if (t->kind == TOKEN_RPAREN && --depth == 0) {
            Token *next = &p->tokens[i + 1];  // a token follows: the last is TOKEN_EOF
            return next->kind == TOKEN_LBRACE || next->kind == TOKEN_ARROW ||
                   (next->kind == TOKEN_DIRECTIVE && !is_top_level_directive(next));
        }
    }
    return false;
}

// Whether the type that starts at token `open`, a '(' after a top-level
// name and ':', is a variable's procedure type (`op : (int) -> int = add;`),
// not a procedure's signature with its '::' mistyped (`greet : () {`):
// outside every parenthesis and bracket, its '=' or ';' comes before a
// body's '{' or a directive other than #c_call (`#foreign`, `#no_abc`), or
// a #load, a #run, an #if or a #scope_ directive comes first: that begins
// the next declaration, as parameters_follow takes it, and the variable is
// missing its ';' or its value. Reaching none of them before the next
// declaration (an identifier starting a line, followed by '::') or the
// end, it's taken for a signature, as milestone 1 took any '(' there:
// procedures are declared more often.
static bool variable_follows(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open; p->tokens[i].kind != TOKEN_EOF; i++) {
        Token *t = &p->tokens[i];
        bool starts_line = p->tokens[i - 1].pos.line != t->pos.line;  // open >= 2: a name and ':' came before
        if (i > open && starts_line && t->kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) {
            return false;
        }
        switch (t->kind) {
        case TOKEN_LPAREN:
        case TOKEN_LBRACKET: depth++; break;
        case TOKEN_RPAREN:
        case TOKEN_RBRACKET: depth--; break;
        case TOKEN_LBRACE:
            if (depth <= 0) return false;
            break;
        case TOKEN_DIRECTIVE:
            if (depth <= 0 && is_top_level_directive(t)) return true;
            if (depth <= 0 && !is_directive(t, "c_call")) return false;
            break;
        case TOKEN_EQUAL:
        case TOKEN_SEMICOLON:
            if (depth <= 0) return true;
            break;
        default: break;
        }
    }
    return false;
}

// Where the words end that begin a declaration at token `start` as C, C++, Go
// and Rust write one (issue #427), its name among them: two or more in a row
// on a line, names or a type's keywords, with '*'s between them and more names
// after a ',' (`struct Box {`, `const int *p =`, `type Box struct {`, `int a,
// b;`, `fn f(`). -1 with none: two words in a row begin no expression, so only
// a product, `a * b`, looks so too, and no statement or declaration is one.
static s64 after_words(Parser *p, s64 start) {
    s64 words = 0;
    s64 i = start;
    for (; i == start || !begins_line(p, i); i++) {
        Token_Kind kind = p->tokens[i].kind;
        bool keyword = kind == TOKEN_STRUCT || kind == TOKEN_UNION || kind == TOKEN_ENUM || kind == TOKEN_ENUM_FLAGS;
        if (kind == TOKEN_IDENT || keyword) words++;
        else if (i == start || (kind == TOKEN_COMMA ? words < 2 : kind != TOKEN_STAR)) break;
    }
    return words > 1 ? i : -1;
}

// Whether the '(' at token `open`, after a name, and its ')' on the same line
// are followed by a '::', a '{' or a '->': a declaration with its parameters
// before the '::' (`Box (T: Type) :: struct {`), or with none (`f (a: int)
// {`).
static bool parameters_on_line(Parser *p, s64 open) {
    s64 depth = 0;
    for (s64 i = open; i == open || !begins_line(p, i); i++) {
        if (p->tokens[i].kind == TOKEN_EOF) return false;
        if (p->tokens[i].kind == TOKEN_LPAREN) depth++;
        if (p->tokens[i].kind != TOKEN_RPAREN || --depth > 0) continue;
        Token_Kind after = p->tokens[i + 1].kind;
        return after == TOKEN_COLON_COLON || after == TOKEN_LBRACE || after == TOKEN_ARROW;
    }
    return false;
}

// Whether the next token, in column 1, begins a declaration that isn't
// written as Rig's (after_words, parameters_on_line), whose words are followed
// by what only a declaration's are. The recovery resumes at one as at a global
// (starts_global), so each says its own error and keeps its name.
static bool starts_foreign_declaration(Parser *p) {
    if (peek(p)->pos.col != 1) return false;
    if (peek(p)->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_LPAREN) return parameters_on_line(p, p->next + 1);
    s64 end = after_words(p, p->next);
    if (end < 0) return false;
    Token_Kind after = p->tokens[end].kind;
    return after_a_name(after) || after == TOKEN_SEMICOLON || after == TOKEN_LBRACE || after == TOKEN_LPAREN ||
           after == TOKEN_LBRACKET;
}

// Whether the declaration that failed at token `start`, an identifier,
// looks like a declaration of that name, mistyped. That is the name
// followed by:
// - '::' (the mistake came later), or ':' for it (`greet : () {`);
// - ':=' or '=' for it (`greet := () {`, the way a variable is declared).
//   At the top level ':' and ':=' also declare a global variable, so a
//   global that fails (`counter : int = 1 2;`) keeps its name this way
//   too, on purpose: its uses aren't then reported as unknown;
// - another name: a global declared C's way, its type after its name
//   (`counter int = 0;`). Two names in a row never begin an expression, so
//   a stray call outside any body can't look like this;
// - '{', the '::' and what follows it forgotten (`Box {`);
// - a character the lexer refused (perhaps a mistyped '::' too);
// - '(' with no '::' (`greet () {`, a C habit), when the parentheses are
//   a signature's, as parameters_follow says, not a call's, or a '::', a '{'
//   or a '->' follows them (`Box (T: Type) :: struct {`, parameters_on_line);
// - other tokens and then '::' on the same line (`greet * :: () {`), or
//   what only follows one there, a type's keyword or a '->' (`Box struct
//   {`, `greet -> int {`), before any '(' or '{', which would begin a
//   signature or a body, or an 'operator', whose declaration the '::' after
//   it is.
// With no '::' before a '{', a type's keyword or a '->', the name may be a
// stray word before a block of declarations instead (`module {`):
// `might_declare` says so.
static bool looks_declared(Parser *p, s64 start, bool *might_declare) {
    // start isn't TOKEN_EOF (parse_into and parse_top_level_block stop
    // there), so a token follows it.
    Token_Kind after = p->tokens[start + 1].kind;
    switch (after) {
    case TOKEN_COLON_COLON:
    case TOKEN_COLON:
    case TOKEN_COLON_EQUAL:
    case TOKEN_EQUAL:
    case TOKEN_IDENT:
    case TOKEN_ERROR: return true;
    case TOKEN_LBRACE: return *might_declare = true;
    case TOKEN_LPAREN: return parameters_follow(p, start + 1) || parameters_on_line(p, start + 1);
    default: {
        static const Token_Kind ENDS[] = {TOKEN_COLON_COLON, TOKEN_STRUCT, TOKEN_UNION,
                                          TOKEN_ENUM,        TOKEN_ENUM_FLAGS, TOKEN_ARROW,
                                          TOKEN_LPAREN,      TOKEN_LBRACE,     TOKEN_OPERATOR};
        Token_Kind found = first_on_line(p, start, start + 1, ENDS, 9);
        if (found == TOKEN_COLON_COLON) return true;
        return *might_declare = found != TOKEN_EOF && found != TOKEN_LPAREN && found != TOKEN_LBRACE &&
                                found != TOKEN_OPERATOR;
    }
    }
}

// The entry kept for a declaration the parser gave up on, which began at
// token `start`. It keeps a name only where the tokens look like a
// declaration of it: an identifier, as looks_declared says, or a directive
// followed by '::' (`#greet ::`, a stray '#' the lexer read as part of the
// name). Taking a name means less is reported (calls to greet), so it is
// taken only there: anything else after an identifier (a stray `foo("x");`
// outside any body) would hide every unknown use of foo in the program,
// in any of its files.
// Otherwise, and when the declaration starts with anything else (a stray
// '}'), the entry has no name. One that starts with 'operator' was an
// operator's declaration (spec 7.13), or a declaration of the name
// operator, which no name can be: either way it declares no name, so
// its op is set, and the checker knows no name was lost. It is the token
// after 'operator' when that is one that can be declared, so the uses of
// that operator the declaration might have served say nothing more
// (checker.cpp's declare_top_level); TOKEN_OPERATOR otherwise.
// A name followed by another may be a type's (`Table t = 5;`, C's way), so
// it's only a guess (Ast_Proc.is_guess); so is one kept only for what follows
// its parameters (`Box (T: Type) :: struct {`, parameters_on_line).
static Ast_Proc *broken_entry(Parser *p, s64 start) {
    Token *first = &p->tokens[start];
    Ast_Proc *broken = ast_new<Ast_Proc>(p->arena, AST_PROC, first->pos);
    broken->is_broken = true;
    if (first->kind == TOKEN_OPERATOR) {
        Token_Kind op = p->tokens[start + 1].kind;
        broken->op = operator_can_be_declared(op) ? op : TOKEN_OPERATOR;
    }
    bool named = first->kind == TOKEN_IDENT
                     ? looks_declared(p, start, &broken->might_declare)
                     : first->kind == TOKEN_DIRECTIVE && p->tokens[start + 1].kind == TOKEN_COLON_COLON;
    if (named) broken->name = first->text;
    Token_Kind after = p->tokens[start + 1].kind;
    broken->is_guess = named && (after == TOKEN_IDENT || (after == TOKEN_LPAREN && !parameters_follow(p, start + 1)));
    return broken;
}

// Whether the tokens from `start` to the name declared at token `resume` are
// only names, one or more, or a list (issue #424): `Box x :: struct {` and
// `f x :: ()`, where the first is the one meant as often as the second, or
// `a, b := 5;`, which only a body declares so. But not a single one in front
// of a main, which is what was meant (`export main :: () {`).
static bool only_names_before(Parser *p, s64 start, s64 resume) {
    if (p->tokens[resume].kind != TOKEN_IDENT) return false;
    if (resume == start + 1 && string_eq(p->tokens[resume].text, str("main"))) return false;
    s64 i = start;
    while (i < resume && p->tokens[i].kind == TOKEN_IDENT) i += p->tokens[i + 1].kind == TOKEN_COMMA ? 2 : 1;
    return i == resume;
}

// The token after the declaration beginning at token `start`, one after_pasted
// passes over: its ';' or, one only the top level has or an #if (`braced`), its
// last '}'. -1 when another line in column 1 but one that starts with a '{' or
// a '}' comes first, whatever is open there: so a file of declarations never
// closed is read in time linear in its size. -1 too when the parser may read on
// past a '}' in it: one with a '(' or a '[' open that began after its '{',
// whose own '{' is missing (`g(.1, 2});`, statement_end), or the last one, on a
// later line than `start` and not in column 1, which may be a literal's so (`v
// := V.1, 2};`) or a block's whose '{' is missing (block_without_brace). `open`
// is an empty list to use.
static s64 after_declaration(Parser *p, s64 start, bool braced, Array<s64> *open) {
    if (is_scope_directive(&p->tokens[start])) return start + 1;
    // An #if goes on after a '}' when an else follows it, and a generic after
    // its #modify block's.
    bool is_if = is_directive(&p->tokens[start], "if");
    bool modify = false;
    for (s64 i = start;; i++) {
        Token *t = &p->tokens[i];
        bool close = t->kind == TOKEN_RBRACE;
        if (t->kind == TOKEN_EOF || (i > start && t->pos.col == 1 && t->kind != TOKEN_LBRACE && !close)) return -1;
        // The '{', '(' or '[' open last.
        s64 last = open->count ? (*open)[open->count - 1] : -1;
        bool in_braces = last >= 0 && p->tokens[last].kind == TOKEN_LBRACE;
        if (t->kind == TOKEN_LBRACE || t->kind == TOKEN_LPAREN || t->kind == TOKEN_LBRACKET) array_add(open, i);
        if ((t->kind == TOKEN_RPAREN || t->kind == TOKEN_RBRACKET) && last >= 0 && !in_braces) array_pop(open);
        if (close && !in_braces) return -1;
        if (close) array_pop(open);
        if (open->count) continue;
        modify |= is_directive(t, "modify");
        if (t->kind == TOKEN_SEMICOLON) return i + 1;
        if (!close || !braced) continue;
        if (!modify && !(is_if && p->tokens[i + 1].kind == TOKEN_ELSE)) {
            return t->pos.col > 1 && t->pos.line != p->tokens[start].pos.line ? -1 : i + 1;
        }
        modify = false;
    }
}

// The token after the declarations in column 1 that begin at token `from`,
// one right after another, as they were pasted: those only the top level has
// (declaration_at), and the globals, constants, loads, runs and #ifs among
// them (declares_in_column_1). `from` when none begins there. -1 when it isn't
// known where one of them ends (after_declaration), which is where the search
// got to (p->scanned); the token returned otherwise.
static s64 after_pasted(Parser *p, s64 from) {
    Array<s64> open = {};
    s64 i = from;
    while (i >= 0) {
        bool braced = declaration_at(p, i) || is_directive(&p->tokens[i], "if");  // it may end with its '}'
        s64 next = p->next;
        p->next = i;
        bool declares = p->tokens[i].pos.col == 1 && (braced || declares_in_column_1(p));
        p->next = next;
        p->scanned = i;
        if (!declares) break;
        i = after_declaration(p, i, braced, &open);
    }
    array_free(&open);
    return i;
}

// The '}' that closes the declaration beginning at token `start`, `open`
// braces of which are open before token `from`, when it surely is that one's:
// no line in column 1 comes before it but one that starts with a brace, and it
// is in the column `start`'s line begins at. -1 otherwise.
static s64 closed_from(Parser *p, s64 start, s64 from, s64 open) {
    for (s64 i = from;; i++) {
        Token *t = &p->tokens[i];
        bool brace = t->kind == TOKEN_LBRACE || t->kind == TOKEN_RBRACE;
        if (t->kind == TOKEN_EOF || (t->pos.col == 1 && !brace)) return -1;
        if (t->kind == TOKEN_LBRACE) open++;
        if (t->kind == TOKEN_RBRACE && --open == 0) return t->pos.col == line_column(p, start) ? i : -1;
    }
}

// Whether the next token begins declarations in column 1 pasted into a body
// that is closed after all (issue #428): the '}'s to come close every block
// open, and the body's is the one closed_from finds after them. "expected
// '}'" is said at the first, as when the '}' is missing, and they're passed
// over, for the top level to read after the declaration the body is in
// (p->pasted); the body goes on after them. But not in one of those itself, nor
// before where the last search got to (p->scanned): they were set aside
// already, and the recovery went back to them, or they weren't, and a body
// among them ran on past its '}'. The body ends there then, and a run of many
// such bodies is searched once.
static bool pasted_in_body(Parser *p) {
    s32 open = p->blocks - p->defers;
    if (p->reading_pasted || p->next < p->scanned || closes_to_come(p) < open) return false;
    s64 after = after_pasted(p, p->next);
    if (after <= p->next || closed_from(p, p->declaration, after, open - p->branches) < 0) return false;
    if (!reported_at(p, peek(p)->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
    p->recovered++;
    array_add(&p->pasted, {p->next, after});
    p->next = after;
    return true;
}

// After a struct, a union or an enum, whose declaration begins at token
// `start`, was ended before the next token, a declaration in column 1, as
// one never closed is: the '}' that closes it after all (`Box :: struct {`,
// a procedure pasted in column 1, then `n: int;` and `}`, issue #403), so
// what is between them is known to be its. -1 when it lacks its '}': the '}'s
// to come are too few for it, the anonymous members open in it and the #ifs'
// branches around it (closes_to_come), or closed_from finds none after what
// was pasted there (after_pasted), which ends at *pasted_end, with what
// follows on its last line, a global too. When it isn't known where that
// ends, only the first is taken as pasted, and read to its end wherever that
// is, as the rest of the type isn't read. -1 too when a declaration that isn't
// a field or a member is between them, indented or on that line: IDENT '::',
// but for an enum's member with its value, an operator's, or an #if, which may
// hold some. Passed over, its errors would be hidden and its uses unknown.
static s64 closed_type_end(Parser *p, s64 start, s64 *pasted_end) {
    s64 open = 0;  // its own brace and its anonymous members'
    for (s64 i = start; i < p->next; i++) {
        if (p->tokens[i].kind == TOKEN_LBRACE) open++;
        if (p->tokens[i].kind == TOKEN_RBRACE) open--;
    }
    if (closes_to_come(p) < p->branches + open) return -1;
    s64 after = after_pasted(p, p->next);
    if (after < 0) after = p->next + 1;  // the first alone
    s64 end = after > p->next ? closed_from(p, start, after, open) : -1;
    Token_Kind type = p->tokens[start + 2].kind;  // after IDENT '::'; the type's '{' at least is before the next token
    bool values = type == TOKEN_ENUM || type == TOKEN_ENUM_FLAGS;
    s64 depth = 0;
    *pasted_end = after;
    while (*pasted_end < end && !begins_line(p, *pasted_end)) ++*pasted_end;
    for (s64 i = after; i < end; i++) {
        Token *t = &p->tokens[i];
        if (depth <= 0 && (is_directive(t, "if") || operator_at(p, i))) return -1;
        if (depth <= 0 && t->kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) {
            s64 value = i + 2 - p->next;
            if (!values || procedure_follows(p, value) || type_declaration_follows(p, value)) return -1;
        }
        if (t->kind == TOKEN_LBRACE) depth++;
        if (t->kind == TOKEN_RBRACE) depth--;
    }
    return end;
}

static void read_top_level_declaration(Parser *p, Array<Ast *> *into);

// The next declaration (read_top_level_declaration), then those pasted in
// column 1 into its body or its type, or into those of an #if's branches
// (p->pasted), the parser going on after its '}'; or, when it's indented in an
// #if's branch, after the #if: in column 1, they're none of the branch's,
// which may not be taken.
static void parse_top_level_declaration(Parser *p, Array<Ast *> *into) {
    s64 start = p->next;
    s64 held = p->pasted.count;  // those of declarations before this one in its branch
    read_top_level_declaration(p, into);
    // When the recovery went back to before some, and the body then ended at
    // them, the top level goes on there.
    while (p->pasted.count > held && p->pasted[p->pasted.count - 1].from >= p->next) array_pop(&p->pasted);
    if (p->pasted.count == held || (p->branches > 0 && line_column(p, start) > 1)) return;
    s64 next = p->next;
    p->reading_pasted = true;
    for (s64 i = held; i < p->pasted.count; i++) {
        p->next = p->pasted[i].from;
        while (p->next < p->pasted[i].end) {
            // The '}' that closes the body or the type after an #if isn't one
            // the #if's branch lacks (parse_if_directive).
            p->resumed_at = p->next;
            read_top_level_declaration(p, into);
        }
        // One broken itself may run on past that '}'.
        if (p->next > next) next = p->next;
    }
    p->next = next;
    p->pasted.count = held;
    p->reading_pasted = false;
}

static void take_visibility(Parser *p, Ast *decl);

// Appends a broken entry for each name among the tokens from `from` to before
// `to` to `into`, any of which may be the one a declaration given up on was
// meant to declare: a guess (Ast_Proc.is_guess), with its own range. (Not
// broken_entry's: looks_declared, not needed here, would read a long list to
// its end for each name in it.)
static void keep_names(Parser *p, s64 from, s64 to, Array<Ast *> *into) {
    for (s64 i = from; i < to; i++) {
        Token *name = &p->tokens[i];
        if (name->kind != TOKEN_IDENT) continue;
        Ast_Proc *broken = ast_new<Ast_Proc>(p->arena, AST_PROC, name->pos);
        broken->is_broken = true;
        broken->is_guess = true;
        broken->name = name->text;
        broken->span_end = token_end(name);
        take_visibility(p, broken);
        array_add(into, (Ast *)broken);
    }
}

// One top-level declaration, at the top level of a file (parse_into) or of
// a top-level #if's branch (parse_top_level_block), and the recovery when
// it fails, the same in both: what it yields is appended to `into`, in
// source order. That is the declaration; or, after an error, its broken
// entry, the parser having skipped to the next declaration; or nothing,
// when only stray tokens came before a declaration later on the line, read
// next; or, when those tokens began a global that failed, the global's
// broken entry, or, when they were only names (only_names_before), one for
// each, the declaration later on the line read next. A broken entry of one
// written as in C (after_words) is followed by one for each of its other
// words, and a typedef's by one for the name before its ';' (keep_names).
//
// What it yields takes the visibility the file's last #scope_ directive set
// (take_visibility). A #scope_ directive itself (spec 2.14) yields nothing:
// it sets the visibility of what comes after it in the file, and takes no
// ';'. In a top-level #if's branch it's refused for now, "#scope_file can't
// be in an #if's branch, for now", at it, and sets nothing: the branches'
// declarations take the visibility in force before the #if, since a branch
// that set its own would need the loader's decision to know where it holds.
static void read_top_level_declaration(Parser *p, Array<Ast *> *into) {
    p->unclosed = 0;
    Token *t = peek(p);
    if (is_scope_directive(t)) {
        advance(p);
        if (p->branches > 0) {
            diag_error(p->diag, t->pos, "#" STR_FMT " can't be in an #if's branch, for now", STR_ARG(t->text));
        } else if (is_directive(t, "scope_module")) {
            p->visibility = VISIBILITY_MODULE;
        } else if (is_directive(t, "scope_file")) {
            p->visibility = VISIBILITY_FILE;
        } else {
            p->visibility = VISIBILITY_EXPORT;
        }
        return;
    }
    s64 start = p->next;
    p->declaration = start;
    Ast *decl = parse_declaration(p);
    // An #if given up whole (parse_if_directive): for its condition, its
    // branch's '{' found; for a branch's or an else's '{' missing; or for a
    // '}' too many in a branch. if_end is where it ends, the '}' meant to
    // close the branch found and the else parts after it passed, or -1.
    bool if_given_up = p->if_given_up;
    p->if_given_up = false;
    s64 if_end = p->if_end;
    p->if_end = -1;
    if (decl && p->resume >= 0) {
        // A body never closed ended where the top level goes on
        // (parse_block_rest), inside its braces, so after start, and
        // nothing was read after it; its procedure is kept, its statements
        // up to there its body.
        RIG_ASSERT(p->resume > start && p->next == p->resume);
        p->resumed_at = p->resume;
        p->resume = -1;
    } else if (!decl && p->resume >= 0) {
        // A struct never closed said where the top level goes on
        // (parse_members), inside its braces, so after start; the
        // declaration it was in is broken, as is one whose #modify block
        // was never closed (parse_generic_modify). Closed further on, what
        // was pasted there is read after it, and the rest of it is passed
        // over (closed_type_end).
        RIG_ASSERT(p->resume > start);
        decl = broken_entry(p, start);
        p->next = p->resume;
        s64 pasted_end;
        s64 end = closed_type_end(p, start, &pasted_end);
        if (end >= 0) {
            array_add(&p->pasted, {p->resume, pasted_end});
            resume_after_stray_tokens(p, pasted_end, end + 1);
        }
        p->resumed_at = p->resume;
        p->resume = -1;
    } else if (!decl) {
        s64 resume = if_given_up ? -1 : declaration_after_stray_tokens(p, start);
        if (resume >= 0) {
            // The tokens before it were stray, not a declaration, so they
            // leave no entry; unless they were only names (below), or began a
            // global's declaration, which failed before the next one on the
            // line (`counter : int = 1 2; f :: () {}`, `counter int = 0; y:
            // int = 3;`, `counter = 0; f :: ...`): that keeps its name, as any
            // failed global does (looks_declared). A name followed by stray
            // tokens and then the '::' resumed at (`foo + f :: () {}`) keeps
            // none: that '::' is f's. A failed global stopped before resume,
            // as the search passes over a name it read; a #run's or an #if's
            // expression may have read the name resumed at (`#run main :: ()
            // {}`), and the recovery goes back to it: an #if's only when no
            // branch's '{' follows it (`#if N :: 5;`), or when the declaration
            // takes a block, its '{' its own (`#if h :: () -> int { return 3;
            // }`, parse_if_directive), and it wasn't given up up to its
            // branch's '}' (`#if N :: 5` then indented lines and a '}',
            // p->if_end).
            // Either way resume > start, so the caller moves on.
            RIG_ASSERT(p->next <= resume || p->tokens[start].kind != TOKEN_IDENT);
            Token_Kind after = p->tokens[start + 1].kind;
            // Only names before the one declared (only_names_before): each
            // keeps an entry, as any of them may be the one meant. Any
            // other name right in front of the declaration resumed at, or
            // with only characters the lexer refused between them, is stray
            // (`export main :: ...`, `foo @bar :: ...`, a C or Go habit),
            // not a C-style global: it keeps no entry, so its uses are
            // still unknown.
            s64 next_name = start + 1;
            while (p->tokens[next_name].kind == TOKEN_ERROR) next_name++;
            resume_after_stray_tokens(p, start, resume);
            if (only_names_before(p, start, resume)) {
                keep_names(p, start, resume, into);
            } else if (p->tokens[start].kind == TOKEN_IDENT &&
                       (after == TOKEN_COLON || after == TOKEN_COLON_EQUAL || after == TOKEN_EQUAL ||
                        ((after == TOKEN_IDENT || after == TOKEN_ERROR) && resume != next_name))) {
                // With what was skipped of it, up to the declaration
                // resumed at.
                Ast *broken = ended(p, broken_entry(p, start));
                take_visibility(p, broken);
                array_add(into, broken);
                keep_names(p, start + 1, after_words(p, start), into);
            }
            return;
        }
        // Whatever the declaration was meant to be, a procedure, a
        // struct, a global, a constant, a load, a run or an #if, its entry
        // is a broken Ast_Proc: only its name matters. A failed load's,
        // run's or #if's usually has none (broken_entry), as none of them
        // declares a name: only `#load ::`, read as a stray '#' before a
        // name, keeps the name load (and `#run ::` the name run).
        decl = broken_entry(p, start);
        // An #if given up, for an error in its condition, an else with no
        // '{' or a branch never closed, might have declared any name in
        // its branches, as a #load not followed might have, so no name is
        // said to be unknown (spec 9.2, Ast_File.lost_a_file). One that
        // was a stray directive resumed at a declaration above instead.
        // One given up for its branch's '{' missing or a '}' too many is
        // skipped to the end of its chain (p->if_end, parse_if_directive),
        // where the '}' its indentation says closes it and its else parts
        // end; the #if's lost_a_file covers any #load in it.
        if (is_directive(&p->tokens[start], "if")) p->lost_a_file = p->lost_own_file = true;
        if (if_end >= 0) {
            p->next = if_end;
        } else {
            s64 failed_at = p->next;
            skip_to_next_declaration(p, start);
            // An #if resumed at where the declaration failed (`f :: () ->
            // int` then the #if), inside braces it left open (`f :: (a:
            // int {`), or after the declaration ran over lines (`S ::
            // struct` then indented fields, its '{' missing; `E :: enum`
            // then `A;`, read as its type) isn't checked for a '}' too many
            // (p->resumed_at): the '}' after its lines may be the
            // declaration's. One after a declaration that failed on its
            // only line (`X :: 1 +;`) is checked as any other.
            s64 depth = 0;
            s64 parens = 0;
            count_open_so_far(p, start, &depth, &parens);
            bool lines = false;
            for (s64 i = start + 1; i < p->next; i++) {
                if (begins_line(p, i)) lines = true;
            }
            if (p->next == failed_at || depth > 0 || lines) p->resumed_at = p->next;
        }
    }
    // With its ';' or its '}'; a broken entry with what was skipped of it.
    ended(p, decl);
    take_visibility(p, decl);
    array_add(into, decl);
    if (decl->kind != AST_PROC || !((Ast_Proc *)decl)->is_broken) return;
    // Written as in C (after_words), any of its words may be the name meant,
    // as when only names come before a '::' (above); and a typedef's is the
    // last before its ';' (`typedef struct { ... } Box;`).
    s64 words = after_words(p, start);
    keep_names(p, start + 1, words, into);
    s64 last = p->next - 2;
    if (words >= 0 && last > words && string_eq(p->tokens[start].text, str("typedef")) &&
        p->tokens[last + 1].kind == TOKEN_SEMICOLON) {
        keep_names(p, last, last + 1, into);
    }
}

// Gives top-level declaration `decl` the visibility in force (spec 2.14,
// Parser.visibility), when it's one that has one: a procedure, a broken
// entry included, whose name the checker still declares, but an operator's,
// which is in no scope (its op set, a broken operator's too); a global, a
// constant, a struct, a union, an enum or a library; an #import, a named one
// too, and a #load, which may turn out to be one: the loader decides that (a
// #load of a module's module.rig), and the checker reads it only then. A
// #run and an #if take none: what an #if's branches declare took it as they
// were read. A #load or an #import written in such a branch is marked so too
// (Ast_Load.in_branch).
static void take_visibility(Parser *p, Ast *decl) {
    switch (decl->kind) {
    case AST_PROC: {
        Ast_Proc *proc = (Ast_Proc *)decl;
        if (proc->op == TOKEN_EOF) proc->visibility = p->visibility;
        break;
    }
    case AST_VAR: ((Ast_Var *)decl)->visibility = p->visibility; break;
    case AST_CONST: ((Ast_Const *)decl)->visibility = p->visibility; break;
    case AST_STRUCT: ((Ast_Struct *)decl)->visibility = p->visibility; break;
    case AST_ENUM: ((Ast_Enum *)decl)->visibility = p->visibility; break;
    case AST_LOAD:
        ((Ast_Load *)decl)->visibility = p->visibility;
        ((Ast_Load *)decl)->in_branch = p->branches > 0;
        break;
    case AST_LIBRARY: ((Ast_Library *)decl)->visibility = p->visibility; break;
    default: break;
    }
}

// The block of a top-level #if's branch: '{' top_level* '}' (spec 4.9).
// Its statements are the top-level declarations it holds, in source order,
// each read as a file's are (parse_top_level_declaration), its recovery
// included: a broken one stays in the branch, and the skipping after it
// stops at the '}' that closes the branch, or at an else before which it
// was forgotten (skip_to_next_declaration), so the branch still closes
// there. p->declaration is the #if's again once the branch is read, so the
// #if's own recovery, if what follows the branch fails, counts the braces
// from the '#if', and p->unclosed the branches ended at an else since it,
// this one and those inside it included. p->branch_column is `column`, the
// one the #if's line begins at, while the branch is read.
//
// A branch may be written unindented, as C's #ifdef has it: no column-1
// rule ends it, only its '}', or an else before which that '}' was
// forgotten (below). The end of the file before the '}' is "expected '}'"
// there, and the whole #if is given up as a broken entry with no name (its
// caller's recovery); unless an error was reported at that very place
// already, a body never closed inside the branch, which is then the one
// message for the one mistake, or the end of the file comes right after a
// block comment never closed, which the lexer said ran over the '}'
// (at_end_in_comment).
//
// An else where a declaration starts, in the branch of an #if or an else
// #if or in any branch inside it, with too few '}'s after it to close them
// all (else_after_missing_close), is that branch's '}' forgotten:
// "expected '}'" at the else, once (a declaration that failed right there,
// `A :: 1` with no ';', has said the one message), and every branch up to
// that one ends there, whose #if takes the else and is kept. When too few
// are missing for that, `else {` in an else branch with only that branch's
// '}' forgotten, the else is no #if's: the branches whose '}' is missing end
// there, and it's passed over with its block in the one around them, its
// message said (parse_declaration). The declarations before the else may
// have been another branch's, so no name is said to be unknown
// (p->lost_a_file).
//
// A branch is a block for MAX_DEPTH, counted in p->blocks with a body's:
// the stages that walk the branches recurse into each, and into the bodies
// in them. It isn't one of a body's levels, though (body_blocks).
static Ast_Block *parse_top_level_block(Parser *p, s32 column) {
    Token *open = expect(p, TOKEN_LBRACE);
    if (!open) return nullptr;
    if (p->blocks == MAX_DEPTH) {
        diag_error(p->diag, open->pos, "blocks are nested too deeply (more than %d levels)", MAX_DEPTH);
        return nullptr;
    }
    p->blocks++;
    p->branches++;
    s32 branch_column = p->branch_column;
    p->branch_column = column;
    s64 declaration = p->declaration;
    s64 unclosed = p->unclosed;
    Ast_Block *block = ast_new<Ast_Block>(p->arena, AST_BLOCK, open->pos);
    while (peek(p)->kind != TOKEN_RBRACE) {
        Token *t = peek(p);
        if (t->kind == TOKEN_EOF) {
            if (!reported_at(p, t->pos) && !at_end_in_comment(p)) {
                error_expected(p, token_kind_name(TOKEN_RBRACE));
            }
            block = nullptr;
            break;
        }
        if (else_after_missing_close(p)) {
            if (!reported_at(p, t->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
            p->lost_a_file = p->lost_own_file = true;
            unclosed++;
            break;
        }
        parse_top_level_declaration(p, &block->statements);
        unclosed += p->unclosed;
    }
    p->declaration = declaration;
    p->unclosed = unclosed;
    if (block) {
        // One whose '}' is missing before an else ends at the else, the
        // #if's: no '}' is read, and its range ends with its last
        // declaration, as a body's block's does (parse_block_rest).
        block->end = peek(p)->pos;
        if (peek(p)->kind == TOKEN_RBRACE) advance(p);
        finish(p, block);
    }
    p->branch_column = branch_column;
    p->branches--;
    p->blocks--;
    return block;
}

// Withdraws each message the parser said from index `first` of d's messages
// on that it said before there, the same text at the same place. The
// parser reads a statement twice where a broken one is read again from a
// line it ran into, which statement_end goes back to. The mistake is one,
// so its message is said once, the first time. (The column-1 declarations
// a body never closed ends before, read as its statements and then at the
// top level, take back what they said as statements: parse_statements.)
static void withdraw_repeated(Diagnostics *d, s64 first) {
    if (d->messages.count - first < 2) return;
    // The messages said so far, each its place and its text: two different
    // messages at one place are two mistakes, and both are said. A key's
    // bytes are put together in `key`, a Position's then the text, and
    // copied into `keys` when it's new.
    Table<bool> said = {};
    Arena keys = arena_make();
    Array<u8> key = {};
    Array<bool> withdraw = {};
    bool any = false;
    for (s64 i = 0; i < d->messages.count; i++) {
        bool repeated = false;
        if (i >= first) {
            Diagnostic *message = &d->messages[i];
            key.count = 0;
            const u8 *pos = (const u8 *)&message->pos;
            for (s64 b = 0; b < (s64)sizeof message->pos; b++) array_add(&key, pos[b]);
            for (s64 b = 0; b < message->message.count; b++) array_add(&key, message->message.data[b]);
            repeated = table_get(&said, {key.data, key.count}) != nullptr;
            if (!repeated) table_put(&said, string_copy(&keys, {key.data, key.count}), true);
        }
        array_add(&withdraw, repeated);
        any |= repeated;
    }
    if (any) diag_withdraw(d, withdraw.data);
    array_free(&withdraw);
    array_free(&key);
    table_free(&said);
    arena_free(&keys);
}

// Whether token t is a string never closed, a TOKEN_ERROR from its quote to
// the end of its line. A string the lexer refused for an escape is one from
// its quote too, but its closing quote ends it.
static bool string_never_closed(Token *t) {
    if (t->kind != TOKEN_ERROR || t->text.data[0] != '"') return false;
    for (s64 i = 1; i < t->text.count; i++) {
        if (t->text.data[i] == '\\') i++;  // the character escaped too, a quote maybe
        else if (t->text.data[i] == '"') return false;
    }
    return true;
}

// Gives back the '}'s that a string never closed ran over: `if n > 0 {
// print("a); }` is one mistake, the quote's, which the lexer said, though
// the string holds the block's '}' too. Each '}' in it that no '{' in it
// opens becomes a token of its own, right after the string's, as long as
// the '}'s after it in the file are too few to close the braces open there
// (too_few_closes). With them all there, the '}' was the string's text
// (`print("a});` in a block closed below). A body whose '}' is missing ends
// at the next declaration only the top level has, as the parser ends it
// (starts_declaration): from there, only the branches of the top-level #ifs
// around it are open. Called before the first declaration is read, when
// there is an error at all; one pass over the file, whose tokens are copied
// only when a '}' is given back.
static void give_back_closes(Parser *p) {
    s64 last = p->tokens.count - 1;  // its TOKEN_EOF
    s32 open = 0;                    // the braces open before the next token
    s32 branches = 0;                // the outermost of them that are top-level #ifs' branches'
    bool opens_branch = false;       // the next '{' that is no literal's opens one: an #if or its else came
    Array<Token> tokens = {};
    s64 copied = 0;
    for (; p->next < last; p->next++) {
        Token *t = peek(p);
        if (open > branches && declaration_at(p, p->next)) open = branches;
        if (open == branches) {
            if (t->kind == TOKEN_ELSE || is_directive(t, "if")) opens_branch = true;
            if (t->kind == TOKEN_LBRACE && opens_branch && p->tokens[p->next - 1].kind != TOKEN_DOT) {
                branches++;
                opens_branch = false;
            }
        }
        if (t->kind == TOKEN_LBRACE) open++;
        if (t->kind == TOKEN_RBRACE && open > 0) open--;
        if (branches > open) branches = open;
        if (!string_never_closed(t)) continue;
        s64 inside = 0;  // the '{'s in the string open before character k
        for (s64 k = 1; k < t->text.count; k++) {
            u8 c = t->text.data[k];
            if (c == '{') inside++;
            if (c != '}' || --inside >= 0) continue;
            inside = 0;
            if (!too_few_closes(p, open)) break;
            for (; copied <= p->next; copied++) array_add(&tokens, p->tokens[copied]);
            Token close = {};
            close.kind = TOKEN_RBRACE;
            close.pos = {t->pos.file, t->pos.line, t->pos.col + (s32)k};
            close.text = string_slice(t->text, k, 1);
            array_add(&tokens, close);
            open--;
            if (branches > open) branches = open;
        }
    }
    p->next = 0;
    if (tokens.count == 0) return;
    for (; copied <= last; copied++) array_add(&tokens, p->tokens[copied]);
    Token *data = arena_new_array<Token>(p->arena, tokens.count);
    for (s64 i = 0; i < tokens.count; i++) data[i] = tokens[i];
    p->tokens = {data, tokens.count, tokens.count};
    p->closes = nullptr;
    array_free(&tokens);
}

void parse_into(Ast_File *file, Array<Token> tokens, Arena *a, Diagnostics *d) {
    RIG_ASSERT(tokens.count > 0 && tokens[tokens.count - 1].kind == TOKEN_EOF);
    Parser p = {tokens, 0, a, d, 0, 0, {}, 0, 0, 0, 0, 0, 0, -1, -1, 0, false, false, nullptr, false, false,
                VISIBILITY_EXPORT, 0, -1, nullptr, -1, nullptr, -1, -1, -1, -1, -1, false, -1, false, 0, 0, 0, false, 0,
                -1, 0, false, -1, 0, 0, 0, nullptr, nullptr, {}, false, 0};
    s64 first = d->messages.count;
    Array<Ast *> declarations = {};
    if (first > 0) give_back_closes(&p);  // the lexer's errors are in d by now
    while (peek(&p)->kind != TOKEN_EOF) parse_top_level_declaration(&p, &declarations);
    withdraw_repeated(d, first);
    for (s64 i = 0; i < declarations.count; i++) ast_add_declaration(file, declarations[i]);
    array_free(&declarations);
    array_free(&p.pasted);
    // A #load with no string, where only the top level can have one, or
    // passed over by the recovery names no file the loader could follow, so
    // the program lacks the one it was meant to, as after a #load the loader
    // can't follow (Ast_File.lost_a_file). A block comment never closed holds
    // the rest of its file, so the program lacks what that declares too.
    s64 last = p.tokens.count - 1;  // its TOKEN_EOF
    if (p.lost_a_file) file->lost_a_file = true;
    if (p.lost_own_file || ends_in_comment(&p, last)) ast_lose_file(file, p.tokens[last].pos.file);
}

Ast_File *parse(Array<Token> tokens, Arena *a, Diagnostics *d) {
    Ast_File *file = arena_new<Ast_File>(a);
    file->preload_scope = -1;  // no loader, no scopes, no Preload (Ast_File)
    parse_into(file, tokens, a, d);
    return file;
}
