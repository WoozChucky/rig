// parser.h: tokens to a syntax tree.
//
// A recursive-descent parser: one function per grammar rule, each reading
// the tokens its rule covers, except expressions, which a Pratt parser reads
// (parser.cpp's parse_expression explains it). The grammar:
//
//   file        = top_level* EOF
//   top_level   = IDENT '::' procedure
//               | 'operator' overload_op '::' procedure            an operator (spec 7.13)
//               | IDENT '::' ('struct' | 'union') members           a struct or a union and its fields
//               | IDENT '::' 'struct' struct_params [modify] members
//                                                                   a generic struct (spec 3.23)
//               | IDENT '::' 'union' '#tagged' [IDENT] '{' {IDENT ':' type ';'} '}'
//                                                                   a tagged union: its tag's type, its members
//               | IDENT '::' ('enum' | 'enum_flags') [IDENT] '{' {IDENT ['::' expression] ';'} '}'
//                                                                   an enum: its integer type, its members
//               | IDENT ':' type ['=' (expression | '---')] ';'     a global variable
//               | IDENT ':=' expression ';'                         a global variable
//               | IDENT '::' expression ';'                         a constant
//               | IDENT '::' proc_type ';'                          a procedure type's alias (spec 3.22)
//               | '#load' STRING ';'                                another file of the program
//               | [IDENT '::'] '#import' STRING ';'                 a module: the project's or one that ships with rig;
//                                                                   IDENT names it, a named import
//               | IDENT '::' ('#library' [',' IDENT] | '#system_library' | '#system_framework') STRING ';'
//                                                                   a C library (spec 7.6)
//               | run                                               code run while compiling
//               | if_directive                                      conditional: its blocks hold top_level*
//               | '#scope_module' | '#scope_file' | '#scope_export'
//                                                                   who sees what follows in the file
//   struct_params = '(' IDENT ':' type {',' IDENT ':' type} ')'
//                                                                  K: Type, a type parameter; any other,
//                                                                  a constant one
//   members     = '{' {member} '}'
//   member      = ['using'] IDENT ':' type ';'                     'using': its struct's fields reached as
//                                                                  this one's (spec 3.21)
//               | ('struct' | 'union') members ';'                 an anonymous member
//   run         = '#run' block | '#run' expression ';'
//   if_directive = '#if' expression block ['else' (block | if_directive)]
//   overload_op = '+' | '-' | '*' | '/' | '%' | '&' | '|' | '^' | '<<' | '>>' | '==' | '!=' | '<' | '<='
//               | '>' | '>=' | '~' | '+=' | '-=' | '*=' | '/=' | '%=' | '&=' | '|=' | '^=' | '<<=' | '>>='
//   procedure   = '(' [params] ')' ['->' (type {',' type} | '(' type {',' type} ')')]
//                   ({'#c_call' | '#no_abc' | '#symmetric'} [modify] block
//                    | '#foreign' IDENT [STRING] ';' | '#compiler' ';')
//                                                                  (the STRING: the C function's name;
//                                                                  modify: a generic one's only;
//                                                                  #symmetric: an operator's only, which
//                                                                  takes no #c_call, #foreign or
//                                                                  #compiler)
//   modify      = '#modify' block                                  run while compiling before each new
//                                                                  set of a generic's bindings makes an
//                                                                  instance (spec 7.12)
//   params      = param {',' param} [',' '..']                    '..': a variadic C function's
//   param       = ['using'] ['$'] IDENT ':' ['..'] type ['=' expression]
//                                                                  'using': its struct's fields named
//                                                                  directly in the body (spec 3.21);
//                                                                  '$': a type or a constant each call
//                                                                  gives, $T: Type, $N: int (spec 7.11);
//                                                                  '..': a '..T' parameter, one at most;
//                                                                  the expression: a default value
//   type        = '*' type | '[' expression ']' type | '[' ']' type | '[' '..' ']' type
//               | proc_type | name                                 (*void: a pointer to anything)
//               | name '(' [argument {',' argument}] ')'           an instance of a generic struct
//               | '$' IDENT                                        a type parameter's declaration, only
//                                                                  in a param's type (spec 7.11)
//   name        = [IDENT '.'] IDENT                                J.Value: a named import's type
//   argument    = type | expression                                a type when it starts with '*', '[' or
//                                                                  '$', or is a name, with or without
//                                                                  its '(...)', before ',' or ')', but
//                                                                  size_of(...) and type_info(...), and
//                                                                  J.Key without its '(...)'
//   proc_type   = '(' [proc_param {',' proc_param}] ')'
//                   ['->' (type | '(' type {',' type} ')')] ['#c_call']
//   proc_param  = [IDENT ':'] ['..'] type                         '..': a '..T' parameter, the last
//   block       = '{' statement* '}'
//   statement   = declaration | multi_var | assignment | return | block
//               | if | if_directive | while | for | 'break' ';' | 'continue' ';' | defer | push_context
//               | expression ';'
//   declaration = IDENT ':' type ['=' (expression | '---')] ';'
//               | IDENT ':=' expression ';'
//               | IDENT '::' expression ';'
//               | IDENT '::' proc_type ';'
//   multi_var   = IDENT ',' IDENT {',' IDENT} ':=' expression ';'
//   assignment  = expression ('=' | '+=' | '-=' | '*=' | '/=' | '%=' | '&=' | '|=' | '^=' | '<<=' | '>>=')
//                 expression ';'
//               | expression ',' expression {',' expression} '=' expression ';'
//   return      = 'return' [expression {',' expression}] ';'
//   if          = 'if' expression block ['else' (block | if)]
//               | switch                                           (a switch takes no else)
//   switch      = 'if' ['#complete'] expression '==' '{' case* '}' (an '==' before a '{' ends any
//                                                                  expression: never a comparison)
//   case        = 'case' [expression] ';' statement* ['#through' ';']
//                                                                  (the statements up to the next 'case'
//                                                                  or the '}'; no #through in the last;
//                                                                  one whose value or ';' fails keeps
//                                                                  its statements)
//   while       = 'while' expression block
//   for         = 'for' ['*'] [IDENT ':'] expression ['..' expression] block
//   defer       = 'defer' statement                                (any statement but a declaration)
//   push_context = 'push_context' expression block                 (the block runs with another context)
//   expression  = unary { BINARY_OPERATOR unary }, binary operators left-associative, tightest last:
//                   1: ||   2: &&   3: == != < <= > >=   4: + - | ^   5: * / % << >> &
//   unary       = ('-' | '~' | '!' | '*' | '..' | '#run') unary | cast | postfix
//                                                                  ('..': a spread)
//   cast        = 'cast' [',' IDENT] '(' type ')' unary       (the IDENT: trunc)
//   postfix     = primary { '(' [expression {',' expression}] ')' | '[' expression ']'
//                           | '.' '*' | '.' IDENT
//                           | '.' '{' fields '}' | '.' '[' values ']' }   (after a name, or a call of
//                                                                      one: the literal's type)
//   primary     = IDENT | INT | FLOAT | STRING | 'true' | 'false' | 'null' | 'context'
//               | '#caller_location' | 'size_of' '(' type ')' | 'type_info' '(' type ')'
//               | '(' expression ')' | '.' '{' fields '}' | '.' '[' values ']'
//               | '.' IDENT                                       (a member without its enum)
//               | '[' [expression | '..'] ']' type | '#type' type  (a type where a value goes, spec 5.20)
//   fields      = [field {',' field} [',']]
//   field       = [IDENT '='] expression
//   values      = [expression {',' expression} [',']]
//
// The precedence levels are Go's (spec 6.1). A cast is a prefix operator,
// like -: cast(u8) a / b is (cast(u8) a) / b. Its only modifier is trunc
// (cast,trunc(u8) x); any other is "unknown cast modifier 'foo'; the one
// there is is 'trunc'", at the name.
//
// Structs are Jai's (spec 6.5): `Vec2 :: struct { x: float; y: float; }`,
// at the top level only; inside a body, `Vec2 :: struct` is "structs can
// only be declared at the top level, for now", at the name. e.x is a field,
// a postfix operator as a call is (a.b.c is (a.b).c, -a.b is -(a.b), p.*.x
// the field of what p points at). A literal is T.{a, b} (the values in
// order) or T.{x = a} (by name), where T is a name, never one in
// parentheses: a '.' then '{' after a name makes the name a type, and so it
// does after a name's member, J.Value.{a, b}, a named import's type (spec
// 2.14); after anything else, (Vec2) included, it's "expected a field's
// name". .{a, b} has no type written, and takes the one it meets. Named and
// in order don't mix: "a struct literal's fields are all named or all in
// order, not both", at the first that breaks the pattern.
//
// A struct may take parameters (spec 3.23), `Map :: struct (K: Type, V:
// Type) { ... }`: types, and constants of the types the checker allows,
// which every instance gives, so none is written with '$', 'using', '..'
// or a default value, and empty parentheses are none. An instance is
// written where a type goes as the struct's name and its arguments,
// `Map(string, int)`, `Ring(int, N + 1)`, each a type or an expression, by
// how it is written (parser.cpp's parse_instance_argument). Where a value
// goes it stays a call, which the checker tells apart (spec 5.20), but
// before a literal's '.', `Pair(string, int).{"ann", 36}`, it's the
// literal's type, its arguments the call's expressions (parser.cpp's
// parse_postfix). A union takes no parameters, for now.
//
// Unions (spec 3.19) are declared as structs are, `Value :: union { i: s64;
// f: float64; }`, at the top level only ("unions can only be declared at the
// top level, for now"). Among a struct's or a union's fields, `union {` or
// `struct {` starts an anonymous member, its fields in its braces, ended by
// a ';' after its '}'; its braces inside another's are levels, at most
// MAX_DEPTH of them. Which member a literal gives, and how a field reached
// through anonymous members is found, are the checker's.
//
// Tagged unions (spec 3.20) are unions declared with #tagged after the
// keyword, and their tag's type's name, if any, after it: `Shape :: union
// #tagged { circle: Circle; empty: void; }`, `Big :: union #tagged u32 {
// ... }`, at the top level only. Their members are named, at least one;
// no anonymous member is among them, and none is a tagged union.
//
// Enums are Jai's (spec 3.18): `Mode :: enum { ALLOCATE; RESIZE; }`, or
// `Look :: enum_flags u8 { VISIBLE; SOLID; }` with its integer type named,
// at the top level only; inside a body, `Mode :: enum` is "enums can only
// be declared at the top level, for now", at the name. Each member is a
// name, alone or with '::' and its value. Mode.FREE is a member access, as
// a field's is; .FREE, a '.' then a name where an expression starts, is a
// member without its enum, which takes the one it meets.
//
// Arrays and views are Jai's (spec 6.5): [N]T is an array of N T's, N an
// expression (the checker needs a constant), []T a view of T's, and [..]T
// a resizable array of T's (spec 3.17), which the checker needs Preload
// for. a[i] is an element, a postfix operator as a call is (*a[0] is
// *(a[0]), a[i].x[j] is ((a[i]).x)[j]), at its '['. An array
// literal is T.[a, b] (T the elements' type, a name, as a struct literal's
// is) or .[a, b], which takes its type where it's used; its values are in
// order, never named; one written as C writes it, [1, 2, 3], is refused
// (spec 5.17). `for a { ... }` goes over a's elements: the expression
// after 'for' (and the iterator's name) with the body's '{' right after
// it, no '..', is the loop's sequence, and `for * a` makes the
// iterator a pointer to each element; whether a is an array, a view or a
// string, and whether a range takes the '*', is the checker's to say.
// #no_abc after a procedure's results turns its bounds checks off; a body
// must follow it.
//
// Pointers are Jai's (spec 6.5): the prefix *x is x's address, binding as
// - does (*a + 1 is (*a) + 1), and the postfix p.* is what p points at,
// binding as a call does, tighter than any prefix (*p.* is *(p.*)). The
// lexer reads a '*' right after a '.' alone, so p.*=5 is p.* = 5 and
// p.*==q compares (lexer.h). size_of isn't a keyword: the name size_of
// followed by '(' is the built-in, whose argument is a type; anywhere
// else it's a name. Nor is type_info (spec 5.19), the address of a type's
// description, predeclared as size_of is: type_info(*Vec2) takes a type,
// and `type_info := 1;` declares a variable.
//
// A statement is a declaration when it starts with IDENT and then ':',
// ':=' or '::', and a multi_var when it starts with names separated by
// commas and then ':='; otherwise, unless a keyword starts it, it's an
// expression, and an assignment if '=' or a compound operator follows, or a
// ',' (several targets, which take only '=': `a, b += f();` is "expected
// '=', found '+='"). `x := ---;` and `a, b := ---;` are "'---' needs a
// type, as in x : int = ---;" (there's no value to take the type from),
// and inside a body `helper :: () {` is "procedures can only be declared at
// the top level, for now". Several names or targets take one value, a
// call's results (spec 6.7): a second value, `a, b = b, a;`, is "only a
// call can give several values, as in q, r := divmod(7, 2);", at the
// first, as the checker says of `a, b = b;`.
//
// Expressions and blocks nest at most 1000 levels deep (spec 6.1, a limit of
// the compiler; parser.cpp's MAX_DEPTH): each parenthesis, prefix operator,
// cast, call, dereference, field, element, literal and binary operator is a
// level above what it holds, so a chain of 1001 '+' is too deep too, and a
// procedure's body is the first block, unless it's in top-level #if
// branches, which count first (below), and each defer is a block level too
// (below). Deeper is "this expression is nested too deeply (more than 1000
// levels)", at the start of the outermost expression, or "blocks are nested
// too deeply (more than 1000 levels)", at the '{' or 'defer' one too many;
// the statement is then given up, as after any other error in a body
// (below), the names it declares still declared (`x := ((...));` declares
// x), so no later use of them is one more message; outside a body, the
// declaration is. Types nest at most 1000 levels too, each '*', '[]', '[N]'
// and procedure type's '(' one, and the levels of types and expressions
// inside each other count together: an array's count is read inside its
// '[N]' level, size_of's, type_info's and a cast's type a level down. The
// level one too many, when it's a '*' or '[', is "types are nested too
// deeply (more than 1000 levels)", there.
//
// Several results (spec 6.7) are a list of types after '->', with or
// without parentheses: `divmod :: (a: int, b: int) -> int, int { ... }` or
// `-> (int, int)`; a return gives a list of values, `return q, r;`. Which
// counts must agree is the checker's business. #c_call and #no_abc go
// before the body, in either order, each at most once ("'#c_call' is
// written twice"); a foreign procedure is C's already, so `#c_call
// #foreign` is "a foreign procedure is C's already: it takes no
// '#c_call'".
//
// A generic procedure's #modify block (spec 7.12) goes after those, right
// before its body; a generic struct's after its parameters, right before
// its fields. It's read as a body is, a procedure of its own named #modify
// (Ast_Modify). Anywhere else after a signature or a struct's keyword it's
// "#modify is for a generic procedure or struct, as in sum :: (values:
// []$T) -> T #modify { ... } { ... }"; written twice, "'#modify' is written
// twice"; and any other directive after it is "expected '{'", but a #load,
// "#load can only be at the top level", and an #import, "#import can only
// be at the top level", as after a signature. Elsewhere it is no directive
// the grammar has: "expected an expression, found directive", and so on,
// as for #type.
//
// An operator (spec 7.13) is declared at the top level as a procedure is,
// the keyword 'operator' and the operator in place of the name: `operator
// + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, an Ast_Proc at the keyword,
// named `operator+`, its op the operator's token. Only overload_op's
// operators can be ("'&&' can't be overloaded; the operators that can are
// ..."), and only with a signature after the '::' ("an operator is a
// procedure, as in ..."). #symmetric, an operator's only ("#symmetric is
// for an operator, as in ..." on any other procedure), goes among the
// directives before the body, once; #foreign, #compiler and #c_call are
// no operator's ("an operator takes no '#foreign'"). In a body, 'operator'
// starting a statement is "an operator is declared at the top level, as in
// ...". 'operator' is a keyword: followed by ':', ':=', '::' or '=', as a
// program that named something operator reads, it is "'operator' is a
// keyword; it starts an operator's declaration, as in ...", at the top
// level and in a body; anywhere else, "expected an expression, found
// 'operator'", and so on. The recovery takes an operator's declaration
// wherever it takes a procedure's (parser.cpp's operator_at).
//
// A procedure the compiler does itself, while compiling (spec 7.9), is
// declared with #compiler after its signature, Jai's directive, and a ';'
// in place of a body: `create_workspace :: (name: string) -> Workspace
// #compiler;` (Ast_Proc.is_compiler). It's no C function either: `#c_call
// #compiler` is "a #compiler procedure is the compiler's: it takes no
// '#c_call'", and `#no_abc #compiler` "expected '{'", as before #foreign.
// Which files may declare one is the checker's business.
//
// A procedure's type (spec 3) is written as its signature: `(int, int) ->
// int`, `(a: *void, b: *void) -> s32 #c_call`, `()`. The parameters' names
// are optional, and not part of the type. A type ends at a ',', so several
// results are in parentheses, `(int) -> (int, int)`; and after '->',
// parentheses followed by another '->' are a procedure type, the one
// result (`() -> (int) -> int`), while any others hold the results
// (`() -> (int)` returns an int, `() -> ((int))` an (int)). A #c_call goes
// with the innermost procedure type that has room for it, the result's
// when that's one written without parentheses. Its last parameter may be
// a '..T' one, as a signature's may (below): `(int, ..int) -> int`. C's
// bare '..' has no place in one: "a procedure type can't take '..': a
// procedure that takes C's '..' can't be a value". Nor has a default value
// (below): `(a: int = 1) -> int` is "a procedure type can't have default
// values", at the '=', since a call through a value gives every argument.
// Its '(' is a type level, as a '*' is.
//
// A variadic Rig procedure (spec 7.2) takes the arguments after its fixed
// ones in a '..T' parameter: `sum :: (first: int, rest: ..int) -> int`
// (Ast_Param.is_variadic; its type as written is T). Which procedures may
// have one is the checker's business. A procedure has one at most: a second
// is "a procedure takes at most one '..' parameter", at its '..', and the
// declaration is given up. Parameters may follow it (issue #197), each
// taking only its default value. A procedure type keeps no defaults, so its
// '..T' is its last: before another parameter it's "'..' must be the last
// parameter", at its '..', and the declaration is given up. A C function's
// other arguments are written as C's bare '..' instead, the list's last
// element (`printf :: (format: *u8, ..) -> s32 #foreign libc;`).
//
// A parameter's default value (spec 7.2), Jai's, is an expression after its
// type and a '=': `repeat :: (s: string, times: int = 2) { ... }`, which a
// call that leaves the parameter out passes (Ast_Param.default_value). Its
// levels are counted as a constant's value's, not the body's. Where a
// default may be is the checker's business: every parameter after one with
// a default needs one too, as every one after a '..' parameter does, none
// before it nor on it may have one, and a procedure with C's '..' or
// #compiler takes none, for now; the checker refuses those and keeps the
// procedure. A parameter needs its type still: `(n := 0)` is "a
// parameter needs its type, as in n: int = 0", at the ':=', and the
// declaration is given up.
//
// #caller_location (spec 7.2), Jai's, is a primary expression, a plain Ast
// of AST_CALLER_LOCATION at its '#': as a parameter's default value,
// `loc: Source_Code_Location = #caller_location`, it is the place of each
// call that leaves the parameter out. That is the only place it may be,
// which the checker says, so the parser takes it wherever an expression
// starts (`x := #caller_location;` parses).
//
// A type may be written where a value goes (spec 5.20), for the places that
// take one, such as `T == int`: a '[', which starts no expression, begins
// one, `[]int == [..]int`, unless it can't, with a ',' of its own in its
// brackets or no type after its ']' (c_style_literal_follows): that's an
// array literal written as C writes one, [1, 2, 3] or [], refused at the
// '['. And #type, Jai's directive, begins any type, `#type (int) -> int`,
// whose (int) would otherwise read as parentheses.
// Either is an Ast_Type_Value, at its '[' or #type, its type read a level
// down, as size_of's is. A name and *X parse as a name and an address, as
// ever: whether they name a type is the checker's to say. No literal
// follows a type value, `[]int.{1}` being "expected a field's name".
//
// A generic procedure (spec 7.11), Jai's, declares a type parameter with
// '$' before a name in a parameter's type, its first use: `max :: (a: $T,
// b: T) -> T`, `first :: (items: []$T) -> T`, at any depth in the type, a
// procedure type's parameters included, `f: ($T) -> T`, but not in an
// array's count. The name is an Ast_Type of AST_TYPE_NAME marked
// `declares`, at the '$', and the procedure is generic (Ast_Proc.is_generic).
// A '$' in any other type, a result's, a field's, a variable's, a cast's,
// size_of's, a type value's or a procedure type outside a parameter, is
// "'$' declares a type parameter only in a procedure's parameter, as in max
// :: (a: $T, b: T) -> T", at the '$', and the declaration is given up. A
// '$' where an expression starts is no expression: "expected an expression,
// found '$'". A '$' before a parameter's name bakes the parameter into each
// instance (Ast_Param.is_baked, at its '$'): `get :: (w: *World, $T:
// Type)` takes a type, `fill :: ($N: int, items: *[N]$T)` a constant, and
// makes the procedure generic too. Which types such a parameter may have is
// the checker's to say.
//
// A spread, ..e (spec 5.10), passes a view's or an array's elements as a
// call's '..' arguments: `sum(0, ..values)`. It's a prefix operator, as -
// is, so ..a + b is (..a) + b; the parser takes it wherever an operand
// starts (`x := ..xs;` parses), and the checker says where it may be: a
// call's last argument, for a '..T' parameter. Between two operands, '..'
// is no operator: a range's '..' ends the expression before it.
//
// At the top level, after '::', a procedure's parameter list starts with
// '(' ')', '(' IDENT ':', '(' IDENT ':=', '(' '..', '(' 'using' or '(' '$'
// (a baked parameter, spec 7.11); any other '(' begins a constant's value,
// so `N :: (1 + 2);` is a constant. In a body as at the top level, a
// signature that reaches its ';' before any '{' or directive but #c_call
// (`Cb :: (n: int) -> int;`, parser.cpp's proc_type_alias_follows) is a
// procedure type's alias, a constant whose value is that procedure type,
// which the checker makes an alias (spec 3.22); a signature followed by
// any other directive and then its ';' (`f :: () #caller_location;`) is a
// procedure whose '{' is missing. A name followed by ':' or ':=' and then
// a signature with a body or a directive other than #load, #run, #if and
// the #scope_ ones after it (`greet : () {`) is a procedure with its '::'
// mistyped: "expected '::', found ':'"; a name, ':' and a procedure type
// followed by '=' or ';', or by a #load, a #run, an #if or a #scope_
// directive (which begins the next declaration, so the variable is then
// missing its ';'), is a variable of that type: `op : (int) -> int =
// add;`. Anything else after a top-level name is "expected '::', found
// ...".
//
// The bodies of if, else, while and for are always blocks in braces (spec
// 6.1), and a condition needs no parentheses: the body's '{' ends it, or
// an '==' right before a '{', which makes the if a switch (parse_switch,
// spec 6.14). Names declared with ':=' before the condition, as C++ and Go
// take them (`if x := f(); x > 0 {`, a while's too), are "'if' takes only a
// condition; declare 'x' before it", at the ':=', or at the ',' after the
// first of several names; one with a type (`if x: int = 1; ...`) or in
// parentheses is still "expected '{'" or "expected ')'". A for whose first
// expression the body's '{' follows, not '..', goes over that expression's
// elements; with no iterator named, a name and then anything else but a #load
// or an '==' before a '{' (`for i 0..9`, `for x in 0..9`) is "expected ':'
// after the iterator's name, as in for i: 0..9", at what came instead of the
// ':'; C's own header, a ';' first or in the '(' it begins with (`for (int i
// = 0; i < 10; i++) {`), is "'for' goes over a range or a sequence, as in for
// i: 0..9", at its start; anything else is "expected '..' or the loop's '{'",
// or a #load misplaced (below).
//
// `defer S` (spec 6.12) runs S when the block the defer is written in is
// left, by any way out; `defer { ... }` runs a block, a block being a
// statement (Ast_Defer). S is any statement but a declaration: its block
// ends when it runs, so what it declared would end with it, unused. `defer
// x := 1;` is "a deferred statement can't declare anything: its block ends
// when it runs", at the declaration's first name, and the statement is
// given up, as after any error in a body (below), the names it declares
// still declared, so their uses say nothing more; a declaration inside a
// deferred block, if or #if is that block's, and fine. return, break and
// continue parse after a defer: the checker refuses those that would leave
// the deferred statement. S is a block of its own, for the nesting limit
// above too: each defer is a level, at its keyword, so `defer { ... }` is
// two. Only a body has blocks to leave: at the top level, a top-level #if's
// branch included, a defer is "defer can only be in a body", at the
// keyword.
//
// The context (spec 7.10) has two keywords, Jai's. `context` is the current
// context, a primary expression as null is (a plain Ast of AST_CONTEXT):
// `context.allocator = a;`, `p := *context;`. `push_context e { ... }`
// (spec 6.13) runs its block with e as its context (Ast_Push_Context); e is
// a whole expression, which the block's '{' ends, as a while's condition
// is. What e may be, and where context may be, are the checker's to say.
// Being keywords, neither names a declaration, a field or a parameter:
// `context :: 1;` is "expected identifier, found 'context'", `s.context`
// "expected a field's name, found 'context'", as for any keyword. A
// push_context is a statement, and only a body runs one: at the top level,
// a top-level #if's branch included, it's "push_context can only be in a
// body", at the keyword, as for a defer.
//
// Only after a keyword does an expression take a block. One with a '{'
// where its ';' goes, in a body, is "an expression takes a block only after
// a keyword, as in if x > 0 { ... }", at the '{', or at the '==' of a
// switch's `x == {`; but a '{' after a call, whose ';' may be what is
// missing, is "expected ';', found '{'". What is given up then is said
// below.
//
// A program can be several files (spec 2.13): `#load "world/map.rig";` at
// the top level names another, whose declarations join those of the loading
// file's scope (spec 2.13, 2.14). The parser only records the load
// (Ast_Load), its path the string's bytes, escapes decoded; the loader
// (load.h) reads the file and parses it into the same tree (parse_into).
// Anything but a string after #load is "expected a string after #load, as in
// #load "other.rig";", at what came instead, and the tree records that the
// program lacks the file it was meant to name (Ast_File.lost_a_file), as the
// loader does for a #load it can't follow. A load missing only its ';' is
// reported as any declaration is, but kept, so the file it names is still
// loaded. Where a statement, a struct's field, a parameter, an expression, a
// type or a block starts, among the directives after a signature, or
// wherever a token is expected (a ';', a ')', a field's name after '.', a
// loop's '..' or '{': `x := 1 #load "a.rig";`, `#load "a.rig" #load
// "b.rig";`), a #load is "#load can only be at the top level", at its '#';
// unless it starts a line outside any braces after a top-level declaration
// that stopped short there (`N ::`, then the #load on the next line): the
// recovery below resumes at it, so it's read as the top-level load it is,
// and the error is the usual one for what's missing before it ("expected an
// expression"). Where a statement or a struct's field starts, the parser
// skips it up to its ';' (or, with no ';' first, to the end of its line, a
// brace on it, or the end of the file) and goes on with the body or the
// fields, which lose nothing by it; anywhere else, the declaration is given
// up, as after any error below, or in a body the statement. Either way the
// file it names isn't loaded, so the tree records that the program lacks
// it, as for a #load with no string. So it does for a #load the recovery
// passes over, unreported, with a declaration given up after another error,
// or with a body's statement skipped after its error.
//
// `#import "Basic";` (spec 2.14) names a module, which the loader finds
// and reads (load.h): the project's or one that ships with rig. The parser
// records it as it records a #load, an Ast_Load with is_import set, its
// path the module's name, and every rule for a #load holds for it too,
// those above and the recovery's below, its messages naming #import:
// "expected a string after #import, as in #import "Basic";" and "#import
// can only be at the top level".
//
// A named import, `J :: #import "json";` (spec 2.14), is an #import whose
// alias is J (Ast_Load.alias), at its '#import' as any, the module's names
// reached as J.x: in an expression an Ast_Member the checker resolves, and
// where a type is written a qualified type, J.Value or J.Map(string, int)
// (Ast_Type.qualifier), a literal's J.Value.{...} too. In a body it's a
// local constant whose value is a misplaced #import: "#import can only be
// at the top level". An instance's argument written J.Key, no '(' after it,
// stays an expression, as Mode.B there does: which of the two it is the
// checker says.
//
// #scope_module, #scope_file and #scope_export (spec 2.14), each alone,
// with no ';', set the visibility of every declaration after them at the
// file's top level (Visibility): procedures, globals, constants, structs,
// unions, enums, libraries and #imports, named ones too, those in a later
// top-level #if's branches included, which take the visibility in force
// before the #if. Operators, #loads and #runs take none. Each file starts at
// #scope_export. Anywhere but a file's top level, one is "#scope_file can
// only be at the top level", at its '#', and a top-level #if's branch is no
// file's top level: there it's "#scope_file can't be in an #if's branch,
// for now". Otherwise it's misplaced as a #load is, and recovered from as a
// #load is (below), but that it names no file the program would lack: in a
// body or a switch's case it's skipped, the body kept; among a struct's
// fields or an enum's members the declaration is given up, but not up to
// its '}' as at an #if there; a directive that starts a line after a
// top-level declaration that stopped short is where the recovery resumes,
// as at a #load, so there the error is what's missing. One in column 1 is
// where a body never closed, a struct's fields or an enum's members end, as
// a procedure's declaration in column 1 is: only a file's top level can
// hold it.
//
// A C library is declared by its name (spec 7.6): `raylib :: #library
// "lib/raylib";`, `fast :: #library,dynamic "lib/fast";`, `opengl ::
// #system_library "opengl32";` or, on macOS, `cocoa :: #system_framework
// "Cocoa";`, an Ast_Library in Ast_File.globals, which
// only a file's top level declares, a top-level #if's branch included.
// Where a value goes, a local constant's in a body or a global's included,
// each directive is "#library can only be at the top level, as in raylib
// :: #library "lib/raylib";" (with its own example), and starting
// a declaration with no name before it, "#library needs a name, as in
// ...", each at its '#'. A string must follow: "expected a string after
// #library, as in ...". The one modifier, after a comma, is #library's
// dynamic: any other word is "unknown #library modifier 'static'; the one
// there is is 'dynamic'", and #system_library takes none, "#system_library
// takes no modifier: a system library is always linked dynamically", nor
// does #system_framework ("a framework is always linked dynamically"), each
// at what follows the comma. After any of these the declaration is given
// up, its broken entry keeping the name; one missing only its ';' is kept,
// as a #load is, but marked, so a #run never calls into it. After a
// signature, each directive is where the body should be ("expected
// '{'"); and a library's declaration in column 1 ends a body never closed,
// as a struct's does, since only the top level holds one.
//
// Code runs while compiling with #run (spec 7.8). #run e is a prefix
// operator, binding as - and ! do (spec 5.2): #run f() + 1 is
// (#run f()) + 1, and it may be written wherever a value may, an array's
// count included (`[#run f()]int`), each #run a level (MAX_DEPTH) as the
// other prefix operators are. At the top level, #run e; runs any
// expression, the whole of it up to its ';' (#run f() + 1; runs the sum),
// for its effect, and #run { ... } runs a block: each is a declaration of
// its own, which declares no name (Ast_Run, in Ast_File.runs), and the
// block runs as a procedure named #run, so `return;` ends it. Only the top
// level has the block form: in a body, `x := #run { };` is "expected an
// expression, found '{'". A #run in a body as a statement, `#run f();`, is
// parsed as an expression statement (the checker says it must be a
// value). Unlike a #load, a #run is never misplaced: it's a value
// wherever a value goes, and anywhere else, where a ';', a ')', a type or
// a field's name is expected, the error is the usual one for what was
// expected ("expected ';', found directive", "expected a type, found
// directive"). The recovery treats it as it treats a #load (below):
// it resumes at a #run that starts a line outside any braces; a #run in
// column 1 is among the column-1 declarations a body never closed is taken
// to end before; a #run { in column 1 ends a body as a procedure's
// declaration does; and a #run in column 1 ends a struct's fields, which
// can't hold it.
//
// Code is compiled for one system and not another with #if (spec 4.9):
// `#if OS == .WINDOWS { ... } else { ... }`, at the top level and as a
// statement in a body, Jai's directive. The condition is any expression,
// as an if's is, and the branch's '{' ends it; the branches are always
// blocks, and `else #if` begins the chain's next arm, as `else if` does an
// if's. `else if` after an #if would make an if statement the else part,
// compiled whatever the condition: it's "an #if's else is a block or
// another #if, as in else #if OS == .LINUX { ... }", at the `if`. In a
// body each branch is a block of statements; at the top level, of
// top-level declarations, nested #ifs included, and the #if is a
// declaration of its own (Ast_File.ifs), its branches in none of the
// file's lists: which is taken is the loader's to decide, a body's the
// checker's. The parser reads every branch alike, so a syntax error in a
// branch not taken is reported too, unless the #if is given up for an
// error in its condition, its branch's '{' on its line or beginning the next,
// whose branches aren't read, or for a branch's '{' missing, or (at the top
// level) a '}' too many in a branch, which leave unread only what comes after
// when the '}' meant to close that branch is found: the branch whose '{' is
// missing, or the branch's lines after the '}' too many up to the '}' its
// indentation says closes it, and the else parts after them; the branches
// read before stay read, their errors reported.
// At the top level it's a broken entry with no name, and the program
// counts as lacking a file (Ast_File.lost_a_file), as its branches might
// have declared any name; in a body, a statement that ends with its
// branches. A struct's fields can't be
// conditional, for now: an #if among them is "#if can't be among a
// struct's fields, for now", at the '#if', and the struct is given up. #if
// is no expression (`x := #if A {};` is "expected an expression"). A
// top-level branch is a block for the nesting limit above, as a body's
// blocks are. Its declarations may be written unindented, as C's #ifdef
// has them: no column-1 rule ends a branch, only its '}', or an else before
// which that '}' was forgotten ("expected '}'" there, the #if kept, though
// the program counts as lacking a file, as the declarations before the else
// may be another branch's). Inside a branch, the recovery below skips as at
// the top level, but stops at the '}' that closes the branch, or at such an
// else beginning a line, so a mistake inside it doesn't swallow what
// follows the #if; and the end of the file before that '}' is "expected
// '}'" there (unless a body never closed in the branch said so already, or
// the file ends in a block comment never closed, which the lexer said ran
// over the '}'), the whole #if given up as a broken entry
// with no name. Otherwise the recovery treats an #if as it treats a #run: it
// resumes at one that starts a line outside any braces, and after a
// signature it's where the body's '{' should be; one in column 1 is among
// the column-1 declarations a body never closed is taken to end before (it
// doesn't end a body by itself: unindented, it's a statement there; unless a
// branch of it, or of an #if right inside one of its branches, declares a
// procedure, a struct or a library, or holds a #run { }, which only a
// top-level #if's branch can, and it then ends the body as a procedure's
// declaration does), the skipping resumes at it inside braces too, as at a
// procedure's declaration in column 1 (but at neither in the branches of a
// top-level #if given up, unless a '}' is missing), and it ends the fields
// of a struct whose '}' is missing.
//
// Positions. Every node has three (Ast): pos, where messages about it
// point, its name, its operator or its keyword (a call's '(', a member's
// name); start, its first token, which is left of pos for an operator, a
// call, a member, an element, a literal of a written type, a module's type
// (J.Value), an assignment (its first target's), a named import (its
// name's, J :: #import "json";) and a using or $ parameter and a using
// field (at the 'using' or the '$'), and moves to the outermost '(' of a
// value in parentheses; and span_end, just past its last token. Its range,
// start to span_end, is what an editor shows of it. A declaration's and a statement's range holds its ';' (a
// variable's, a constant's, a field's, an enum member's, an assignment's,
// a return's, a break's, a defer's, a load's), and a block's, a body's, a
// struct's, an enum's and a switch's their '}'; an expression's never
// holds a ';', so an expression statement, f(x);, is its expression's node
// and range. A value in parentheses has no node of its own, and its range
// is the parentheses', as its start is. An if's arm holds its else part,
// the arms after it with it. A variable the parser makes from one token
// spans that token: each name of a multiple declaration (a, b := f();), a
// for's named iterator, a broken statement's guessed names; the implicit
// it and it_index span the 'for', having no text of their own. A statement
// the parser gave up on (Ast_Error), and the declaration standing for it,
// span the tokens skipped, to the end of the file when the last is a block
// comment never closed; a block never closed, or whose '}' was forgotten,
// ends with its last statement, and a load or a library whose ';' is missing
// ends at its string.
//
// Errors read "expected ';', found '}'". After one outside a body (a body's
// is below), the parser keeps what it can of the declaration, its name, as a
// broken entry (Ast_Proc.is_broken; the name only where the tokens still look
// like a declaration of it, as in `greet () {`, `greet := () {`, `counter :
// int = 1 2;`, C's `counter int = 0;` or `struct Box {`, or `Box x ::
// struct {`), skips to the next declaration (an identifier at the start of a
// line, followed by '::', outside the braces of the body it gave up in, or a
// procedure's, `name :: (`, in column 1; a global variable's name in column
// 1, followed by ':' or ':=', or a declaration written as in C there, outside
// any braces or parameter list; or a #load, a #run, an #if or a #scope_
// directive starting a line outside any braces) and goes on.
// Stray tokens in front of a declaration's name (`*greet :: () {}`) are
// reported and skipped, and the declaration after them is parsed whole; so
// is a declaration later on the line of a global that failed (`counter :
// int = 1 2; f :: () {}`), the global keeping its name.
//
// A body never closed ends at the end of the file or at a procedure's, a
// struct's or a library's declaration in column 1 (`name :: (`, `Name ::
// struct` or `name :: #library`), a #run { in column 1, a #scope_
// directive in column 1, or an #if in column 1 whose branch (or a nested
// #if's, right inside one) declares a procedure, a struct or a library, or
// holds a #run { }: a body can't hold any of them, and each
// can only start a top-level declaration. A constant in column 1 (`N ::
// 5;`) is a local constant, as an indented one is, a procedure type's alias
// (`Cb :: (n: int) -> int;`) too. A struct's braces never closed end there
// too, and at any #run or #if in column 1 (an #if whose struct has its '}'
// after it is among the fields instead); with its '}' after the declarations
// pasted there all the same, and no other between them, the rest of the
// struct is passed over after them. A constant, or a global with a value, in
// column 1 after its indented fields ends it so too. A body with its '}' after
// them, and no other line in column 1 before it, goes on after them, and
// they're read at the top level after it. A body never closed is taken to end
// before the column-1 declarations (IDENT ':', ':=' or '::', a #load, a #run
// or an #if) right before that point, at its own level: "expected '}'" is
// reported at the first of them, and the top level resumes there, so they're
// read as the globals, constants, loads, runs and #ifs they were meant to be
// (an if's '}' forgotten, then globals). A #load among them, or in the branch
// of an #if among them, isn't misplaced after all, so it isn't reported. A
// struct is taken to end before the #loads in column 1 right before that
// point, the same way, but not before fields in column 1: a field is written
// as a global is, so they stay its fields. Without them, "expected '}'" is
// reported where the end was found; but not at the end of the file right
// after a block comment never closed, which the lexer reported: it runs to
// the end of the file, the '}' with it (a string never closed ends at its
// line, and the '}'s it ran over are given back when the file lacks them,
// below). It may hold declarations too, so the program counts as lacking a
// file (Ast_File.lost_a_file), wherever the comment is. The body ends there,
// and so does every block and switch of it still open, each kept with what
// was read before that point, the column-1 declarations dropped: the
// procedure is kept, a top-level #run { } too, so its other statements are
// checked, and its calls against its signature. It's marked as having a
// syntax error (Ast_Proc.syntax_error), as after a statement's error (below):
// the statements after the end might have returned, and the body is never run
// while compiling. A #modify block never closed gives its declaration up, the
// body or the fields after it never read; and a struct never closed is given
// up, a broken entry, as an enum is.
//
// Inside a body, an error gives up the statement, not the procedure (spec
// 9.2): the statement is an Ast_Error in its block, and the parser goes on
// at its end, the token after a ';' outside the braces, parentheses and
// brackets it opened (its own ';' when the error was said after it, as a
// deferred declaration's is; one with only literals' braces open, a '.{'
// not ending its line, does too, unless the next line is further right and
// starts no statement), its block's '}' (one beginning a line left of the
// statement's first token is, though a '{' it opened is open, unless it's
// right of the column that '}' goes in, where the line the block's own
// statement or procedure begins on does, or its '{' when that begins a
// line (not known when the '{' doesn't end its line or a 'case' begins
// that one), or at or right of where the statement's line begins; one a
// ')' or ']' later on its line closes a group opened before it around, and
// one a ';' follows, aren't, but in a call the statement opened no '{'
// in), a case or #through in a case, or the next line whose first token is
// at or left of the statement's first, outside the braces it opened (but a
// line starting with ')', ']' or else, or a '{' whose header's keyword was
// forgotten, below), whichever comes first, at least one token on; a line
// at or left of it that starts a declaration or a keyword's statement ends
// it inside a literal's '{' it opened too (but not in an #if). Or back at
// a line it ran into before its error, one at or left of it that starts a
// declaration or a keyword's statement, or, a group open, holds a ';' and
// closes none, or one that starts with a name and its ':=', ':' or '::',
// at any column, when the statement failed by them with no group open, nor
// a brace but a literal's. Whatever it opened, it ends at the end of the
// file or where a body never closed ends (above): a block it opened and
// never closed ends there, and the top level resumes there, as it would
// without the error; "expected '}'" isn't said there when the statement's
// error was (`x := [1` at the end of the file).
//
// The names it would have declared are declared still: `x := 1 +;`, `x:
// Vec2 = ;`, `N :: ;` and `a, b := ;` are the Ast_Var, Ast_Const or
// Ast_Multi_Var they began, valued by the Ast_Error (a variable keeping the
// type written when a '=' or the next line follows it), and any other
// statement lists the names a ':', ':=' or '::' followed outside its
// braces, parentheses and brackets, but not a field's (`a.b := 1;`) nor one
// in a for's header, and the names before a value, a cast or an array's
// type a ':=' or ':' was forgotten before (`i 0;`), each word of one written
// as in C (`count int = 5;`, `const int n = 5;`), or the names of a list one
// is missing from (Ast_Error.declares); one starting with #if, a header
// whose keyword, an #if maybe, is missing (`OS == .WINDOWS {`, but not a
// for's, `0..n {`, a switch's or a push_context's), or one whose
// declaration's name is (`:= 5;`, `a, , c := f();`), might have declared any
// (Ast_Error.might_declare). Each name is a guess, which gives way to a
// declaration of it in its block, before or after it, silently; one in
// Ast_Error.declares, of a statement not written as a declaration, to one
// visible there already too (`square 3;` hides no procedure square). A
// switch's case whose value or ';' fails is skipped
// the same way, from its value (but not at all when the value's first token
// is one the case ends at, the switch's '}', a case, a #through, the end of
// the file or a declaration only the top level has in column 1, or begins a
// line and starts a declaration or a keyword's statement, the value
// forgotten), a '}' that begins a line left of it always the switch's, and
// kept, the Ast_Error its value and its statements read after it, so the
// switch is kept too.
//
// A header's expression that fails (an if's, an else's, a while's, a for's
// after its iterator, a switch's, a push_context's), or is read whole with
// more after it before the '{', is an Ast_Error alone when its block's '{'
// follows on its line, past the ';' of a statement written before the
// condition too, as C, C++ and Go take one (`if x := f(); x > 0 {`; a for's
// two: `for i := 0; i < 9; i += 1 {`), or begins the next line, and the
// block is read as any. The error declares the names the header would have
// (x, and i; `for i 0..9 {` i), and a for's might declare any (`for : 0..9
// {`). Unlike a broken statement's, its names hide any declaration of them
// around the statement. A statement that is an expression with a '{'
// where its ';' goes, on its line or beginning the next, or a switch's
// '== {', or a for's range before the '{' (`0..n {`), is a header whose
// keyword was forgotten (`OS == .WINDOWS {`): it's given up with its block
// and the elses after it, as an #if with a broken condition is; but a '{'
// that begins the line after a call is a block of the body's own, unless
// an else follows it. An else with
// neither an 'if' nor a '{' after it is an arm whose 'if' was forgotten,
// and an if whose '{' a 'case' follows a switch whose '==' was ("expected
// '=='"). A header whose '{' is missing takes the lines right of it and a
// '}' at its column as its block, read as any when the next line is a
// statement and the header a statement's of its own line, but not a body's
// #if's or a switch's, nor one with a '(' or a literal's '{' left open, nor
// an if's with no braces that an else follows, C's. Otherwise the header is
// given up with those lines, a switch's cases and an if's elses too; on the
// header's own line, a '}' is its block's when the statement begins the
// line. An else where a statement starts in an if's or an #if's block,
// followed by a '{', an 'if' or an '#if' or ending its line with a '{', ends
// the blocks up to that of the if it can be the else of, "expected '}'",
// their '}' forgotten, when the '}'s after it are too few to close them (for
// one that is a case's own statement, to close the if's block around the
// switch and those around that: a switch takes no else); with as few, so does
// one right after an if, an #if or a switch inside that it can't belong to,
// or whose line begins left of that if's. Any other else there is the mistake
// itself, "expected an expression", given up with its block. A 'case' in a
// block inside a switch's case ends the blocks up to the case's statements;
// and one left of the first case of a switch in another's case, which begins
// a line, with too few '}'s after it too, ends that switch, the case being
// the other's. And in a body whose '{' nothing in the file closes, a line
// left of the block's first statement (a case's 'case', its first on its
// line) and at or left of the column its block's (or switch's) '{' line
// begins at, that '{' ending its line, but not in column 1, ends that block
// or switch, once. The procedure is kept, marked (Ast_Proc.syntax_error), so
// the checker says nothing of its missing return and never runs it; a message
// said again, the same text at the same place, as by a statement read again,
// is dropped. A misplaced #load or #import the skipping passes over isn't
// reported, but its file is lost, as above. A string never closed ends at its
// line, its error the lexer's; the '}'s it ran over still close their blocks,
// when the file has too few without them.
//
// So one mistake gives one error, and the checker can still check the rest
// of the program (every file of it): the broken declaration's name is
// known to be declared, so its uses aren't reported as unknown, and a
// procedure whose body has a syntax error, or was never closed, is kept,
// so the rest of its body is checked, and its calls.

#pragma once

#include "ast.h"
#include "lexer.h"

// The declarations of one file's tokens (which end with TOKEN_EOF), parsed
// into `file`, appended to its lists: the loader parses each file of a
// program into one tree this way, a file's declarations after those of the
// files loaded before it. Nodes are allocated in the arena; errors go to d. A
// declaration whose syntax error is outside a body is appended to `file` as a
// broken entry, in its place in source order; one with a statement of its
// body that failed to parse, or whose body was never closed, is appended
// whole, marked (Ast_Proc.syntax_error). A top-level #if is appended to
// file->ifs, and the declarations in its branches, broken entries included,
// stay in the branches' blocks: they join the file's lists only once the
// loader takes a branch (ast_add_declaration).
void parse_into(Ast_File *file, Array<Token> tokens, Arena *a, Diagnostics *d);

// parse_into on a new Ast_File: a file on its own.
Ast_File *parse(Array<Token> tokens, Arena *a, Diagnostics *d);
