# The Rig Programming Language Specification

Status: This document describes Rig as implemented by the compiler in this repository. When the compiler changes what Rig accepts or does, this document changes in the same pull request. It is published, with search, at [woozchucky.github.io/rig](https://woozchucky.github.io/rig/).

## Contents

1. [Introduction](#1-introduction)
2. [Source and lexical structure](#2-source-and-lexical-structure)
3. [Types](#3-types)
4. [Declarations and scope](#4-declarations-and-scope)
5. [Expressions](#5-expressions)
6. [Statements](#6-statements)
7. [Procedures](#7-procedures)
8. [Runtime checks](#8-runtime-checks)
9. [Compile-time errors](#9-compile-time-errors)
10. [Implementation](#10-implementation)
- [Appendix A: Grammar](#appendix-a-grammar)
- [Appendix B: Index of keywords and operators](#appendix-b-index-of-keywords-and-operators)

## 1. Introduction

### 1.1 What Rig is

Rig is a compiled, statically typed systems programming language. A Rig program is compiled ahead of time to a native executable for 64-bit Windows or 64-bit Linux on x86-64, or macOS on Apple Silicon. There is no garbage collector, no virtual machine and no interpreter at run time: a program is machine code linked with the platform's C runtime, and it manages its own memory, today through the C library's functions.

The language is small and explicit. It has integers of every common width, IEEE 754 floats, booleans, pointers, fixed-size arrays, views (a pointer and a count), resizable arrays, strings, structs laid out as C lays them out, procedures that return several values, and direct calls to C functions.

### 1.2 Goals

- **Native programs.** Executables for Windows x64, Linux x86-64 and macOS on Apple Silicon, linked by the linker that ships with Rig, and on Windows and Linux its runtime, against the system's C runtime, with nothing else to install but Apple's Command Line Tools on macOS (section 10.6).
- **No undefined behaviour in what the language defines.** Integer arithmetic wraps, a shift amount wraps to the width of its type, a float converted to an integer saturates, and variables start zeroed. What the hardware or LLVM would leave undefined is either defined or checked: an integer division by zero, a cast that would change a number, a null pointer dereference and an index out of bounds stop the program with a message (section 8). Memory errors that no check catches (a dangling pointer, a write to read-only memory) are the program's responsibility, as in C.
- **Direct use of C.** A C function is declared once and called like any procedure, with the platform's C calling convention (section 7.6).
- **Precise diagnostics.** Every compile-time error names the file, line and column of its cause and shows the line (section 9).
- **Debuggable output.** Every build carries debug information that standard debuggers read: a PDB on Windows, DWARF on Linux and macOS (section 10.7).

### 1.3 An example

```rig
putchar :: (c: s32) -> s32 #foreign libc;

Point :: struct { x: int; y: int; }

print :: (s: string) {
    for s { putchar(it); }
}

print_int :: (n: int) {
    if n >= 10 { print_int(n / 10); }
    putchar(cast(s32) (n % 10) + 48);
}

// The smallest and the largest x among the points.
x_range :: (points: []Point) -> int, int {
    low := points[0].x;
    high := low;
    for points {
        if it.x < low { low = it.x; }
        if it.x > high { high = it.x; }
    }
    return low, high;
}

main :: () {
    points := Point.[.{3, 1}, .{9, 4}, .{1, 7}];
    low, high := x_range(points);
    print("x goes from ");
    print_int(low);
    print(" to ");
    print_int(high);
    print("\n");
}
```

The program prints:

```text
x goes from 1 to 9
```

`putchar` is the C library's function, declared with `#foreign libc`. `Point` is a struct type, `points` an array of three of them, which converts to the view `[]Point` that `x_range` takes. `for` goes over the view's elements, each one `it`; `x_range` returns two results, which `low, high :=` receives.

### 1.4 Notation

Syntax is given in Extended Backus-Naur Form, explained in Appendix A, which holds the whole grammar. Fragments of it appear in the sections that define each construct.

Rig source is shown in blocks marked `rig`. The output of a program, and the messages of the compiler, are shown in blocks marked `text`, exactly as they are printed.

**Examples.** Every `rig` block but a `file=` one (below) is an example that the test suite checks (`bin/run-tests`), saved as `example.rig`, the name its messages give. The word after `rig` on the block's opening line says what it is. Plain `rig` is a whole program: it is built and run, exits with status 0 (with `rig exit=N`, status N), writes nothing to standard error, and prints exactly its output, or nothing when it has none. `rig runtime-error` is a program stopped by a runtime error: status 101, with its output on standard error. `rig error` is a program the compiler rejects: `rig build` exits with status 1 and writes no file, and its output is the compiler's messages. `rig fragment` is top-level declarations alone, which `rig check` accepts once an empty `main` is added. `rig file=NAME.rig` is no example of its own but another file of the next example's program: it is saved as `NAME.rig` beside that example's `example.rig`, where `#load "NAME.rig";` in the example or in another of its files loads it (section 2.13). The example's directory is its project: `rig file=modules/M/F.rig` is a file of the project's module `M`, written as `modules/M/F.rig` beside `example.rig`, so the example can `#import "M";` (section 2.14), and `rig file=rig.lock` is the project's lock (section 10.1). An example's output is the first `text` block after it, before the next heading or `rig` block. For a program that is built and run, it is what the program prints when it runs: what a top-level `#run` prints while `rig build` compiles it (section 7.8) is not part of it. For a `rig error` example, it is all that `rig build` writes to standard error, what a top-level `#run` writes there included; there the example's directory is written `PROJECT`, followed by `/` on Windows too, since rig names a file of its project's modules by its absolute path (section 2.14).

A compile-time error is named by its message, in code type: an assignment to a constant is `can't assign to 'N': it's a constant`. Such a program is rejected: `rig build` writes nothing and exits with status 1 (section 9). A runtime error is a check that fails while the program runs, stopping it with a message and exit status 101 (section 8).

Some terms used throughout:

- A **constant** is a value known while compiling: a literal, a named constant, an expression made only of constants, or a `#run`'s value, worked out by running code while compiling (sections 5.9, 7.8). It may be **constant data**: a string, or a struct or an array whose fields and elements are known while compiling (sections 4.2, 5.9).
- An **untyped constant** is a numeric constant that has not yet met a type (section 3.12).
- A **place** is an expression that denotes memory: it can be assigned to and has an address (section 5.1).
- A **sequence** is an array, a view, a resizable array or a string: what can be indexed with bounds checks and gone over with `for` (sections 5.11, 6.8, 3.17).

## 2. Source and lexical structure

### 2.1 Source files

A program is one source file or several: its main file, the one the compiler is given (section 10.1), the files it loads with `#load` (section 2.13), and the modules it imports with `#import` (section 2.14), with Preload, the module every program imports without one. Every source file's name must end in `.rig`, in any combination of upper and lower case; the compiler refuses any other name.

Each file is a sequence of bytes, lexed on its own: no token or comment runs from one file into the next. Outside string literals and comments it must be ASCII: a byte from 0x80 up anywhere else is an error. Inside string literals and comments any bytes may appear, UTF-8 included. A UTF-8 byte-order mark (the bytes EF BB BF) at the very start of a file is ignored.

### 2.2 Lines and columns

A line ends at a line feed (LF) or at a carriage return followed by a line feed (CRLF), which is one line break, not two. A carriage return on its own is white space, not a line break.

Lines and columns are numbered from 1. A column counts bytes: a tab is one column, and so is each byte of a UTF-8 character. On the first line, columns are counted after the byte-order mark, if there is one. Diagnostics and runtime errors give positions in these terms.

### 2.3 White space and comments

Spaces, tabs, carriage returns and line feeds separate tokens and are otherwise ignored. Indentation and line breaks have no meaning to the language.

A line comment starts with `//` and runs to the end of the line. A block comment starts with `/*` and ends with the matching `*/`; block comments nest, so `/* a /* b */ c */` is one comment. A block comment that is never closed is the error `unterminated block comment`, at its `/*`. Comments separate tokens as white space does.

### 2.4 Tokens

The text of a program is divided into tokens: identifiers, keywords, directives, literals, and operators and punctuation. At each point the longest sequence of characters that forms a token is taken: `<<=` is one token, not `<<` and `=`.

There is one exception: a `*` right after a `.` token is always a token of its own. So `p.*=5` is `p`, `.`, `*`, `=`, `5`, an assignment through `p`, and `p.*==q` is `p.* == q`, a comparison.

A character that begins no token is an error: `unexpected character '@'` for a printable ASCII character, or `unexpected byte 0x01` for a control byte. `$` begins one, a token of its own, which declares a generic procedure's type parameter, `$T`, or, before a parameter's name, a type or constant parameter, `$T: Type` or `$N: int` (section 7.11).

### 2.5 Identifiers

An identifier is an ASCII letter or `_`, followed by any number of ASCII letters, digits and `_`. Identifiers are case-sensitive. A keyword (section 2.6) is not an identifier.

```ebnf
identifier = letter { letter | digit } .
letter     = "A" … "Z" | "a" … "z" | "_" .
digit      = "0" … "9" .
```

A name that contains a byte from 0x80 up, such as `função`, is one bad token, reported once at that byte: `non-ASCII characters can only be in strings and comments, for now`.

Some identifiers are predeclared rather than reserved: the names of the built-in types (section 3), `Type`, the type of types, among them (section 5.20), `size_of` (section 5.16), `type_info` (section 5.19), the loop variables `it` and `it_index` (section 6.8), the enum `Operating_System`, the systems a program can be built for, and the constant `OS`, the one it is built for (section 4.9), and the nine procedures built into the language for resizable arrays, `array_add`, `array_insert`, `array_pop`, `array_remove_ordered`, `array_remove_unordered`, `array_reserve`, `array_resize`, `array_reset` and `array_free` (section 3.17). How each can be used is described with it.

The enum, the constant and the nine procedures are visible everywhere, in every scope (section 2.14), and no top-level declaration, of any scope, can take one of their names: it is `'OS' is predeclared: it's the system the program is built for`, `'Operating_System' is predeclared: it's the systems a program can be built for` or `'array_add' is predeclared: it's built into the language, for resizable arrays`, at the declaration's name, and the name keeps meaning the enum, the constant or the procedure. The enum's members, `WINDOWS`, `LINUX` and `MACOS`, are in no scope, as any enum's (section 3.18): a top-level `WINDOWS` is an ordinary name. A local may hide the enum, the constant or a procedure, as it may any top-level name (section 4.7).

### 2.6 Keywords

These words are keywords and cannot be used as identifiers:

```text
break         case          cast          context       continue      defer
else          enum          enum_flags    false         for           if
null          operator      push_context  return        struct        true
union         using         while
```

`using` before a field's name takes in the fields of the struct the field holds, or points at: they are reached as the outer struct's own; before a parameter's name, it lets the procedure's body name the fields of the parameter's struct directly (section 3.21). Anywhere else it is a syntax error. `union` declares union types and starts anonymous members (section 3.19), and with `#tagged` declares tagged union types (section 3.20). `enum` and `enum_flags` declare enum types (section 3.18). `defer` is a keyword in use: it runs a statement when its block is left (section 6.12). So are `context`, which names the current context (section 7.10), `push_context`, which runs a block with another context (section 6.13), and `case`, which starts each case of a switch (section 6.14). `operator` starts an operator's declaration, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, at the top level (section 7.13), and is a syntax error anywhere else: starting a statement in a body it is `an operator is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, where a value goes `expected an expression, found 'operator'`, and so on. A declaration of the name `operator`, `operator := 1;`, `operator :: 5;`, `operator : int;` or `operator = 2;`, `operator` followed by `:`, `:=`, `::` or `=`, is `'operator' is a keyword; it starts an operator's declaration, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, at it, at the top level and in a body, and so is a parameter named `operator`, `f :: (operator: int)`: the name must be another.

### 2.7 Directives

A directive is `#` followed immediately by a name, made of letters, digits and `_` as an identifier is, keywords included (`#if` is a directive). Rig has twenty-two:

- `#foreign`, which declares a procedure implemented in C, followed by the library's name and, when the C function's name is not the procedure's own, by that name in a string: `#foreign libc` or `#foreign libc "free"` (section 7.6);
- `#no_abc`, which turns off bounds checks in one procedure (section 7.7);
- `#c_call`, which makes a procedure one that C can call, and marks a procedure type as such a procedure's (sections 3.15, 7.6);
- `#compiler`, which declares a procedure the compiler does itself, while compiling (with one exception, section 7.9), in a module that ships with rig;
- `#load`, which makes another file part of the program (section 2.13);
- `#import`, which makes a module, one that ships with rig or one of the program's project, part of the program (section 2.14);
- `#library`, after a name at the top level, which declares a C library of the program's or a module's own by its path, `raylib :: #library "lib/raylib";`, and, written `#library,dynamic`, one linked only through its dynamic file (section 7.6);
- `#system_library`, after a name at the top level, which declares a library of the system by its name, `opengl :: #system_library "opengl32";`, always linked dynamically (section 7.6);
- `#system_framework`, after a name at the top level, which declares a framework of macOS by its name, `cocoa :: #system_framework "Cocoa";`, always linked dynamically (section 7.6);
- `#scope_module`, `#scope_file` and `#scope_export`, each alone at a file's top level, which say who sees the declarations after them in the file: the module's files, the file alone, or every file that imports the module too (section 2.14);
- `#run`, which runs code while compiling (section 7.8);
- `#if`, which compiles code for one system and not the other, or on any other condition known while compiling (section 4.9);
- `#caller_location`, a parameter's default value that is the place of each call leaving the parameter out (section 7.2);
- `#type`, before a type written where a value goes, a procedure type's above all (section 5.20);
- `#complete`, which makes a switch on an enum name every member's value in its cases (section 6.14);
- `#through`, the last statement of a switch's case, which goes on into the next case (section 6.14);
- `#tagged`, after `union` in a declaration, which makes the union a tagged union, followed by its tag's type's name if one is written (section 3.20);
- `#modify`, followed by a block, after a generic procedure's signature or a generic struct's parameters: code run while compiling before each new set of the generic's bindings makes an instance (section 7.12);
- `#symmetric`, after an operator's signature, which makes the operator serve its two operands in either order (section 7.13);
- `#test`, after a procedure's signature, which makes the procedure a test, one that only `rig test` runs (section 7.14).

The first four appear after a procedure's signature, and `#c_call` after a procedure type too; `#test` appears after a procedure's signature only; an operator, which is Rig's own, takes no `#foreign`, `#compiler`, `#c_call` or `#test` (`an operator takes no '#foreign'`, at the directive, section 7.13). `#test` goes among `#c_call` and `#no_abc` in any order, once (`'#test' is written twice`, at the second), and a test has a body, so `#foreign` or `#compiler` after it is `a test has a body: it takes no '#foreign'` (`'#compiler'`), at the `#test`; where a value goes, or after anything but a signature, it is the error for what was expected there, as for `#modify` (`expected an expression, found directive`; `expected ';', found directive` after `x :: 5`). `#load` and `#import` are top-level declarations of their own, and anywhere else each is `#load can only be at the top level` (`#import can only be at the top level`), right after a signature on the same line too (on the next line it is the next declaration, section 2.13). `#library`, `#system_library` and `#system_framework` come only after a name and its `::` that begin a top-level declaration, a top-level `#if`'s branch included (section 4.9): where a value goes, a local constant's in a body or a global's included, each is `#library can only be at the top level, as in raylib :: #library "lib/raylib";` (`#system_library can only be at the top level, as in opengl :: #system_library "opengl32";`, `#system_framework can only be at the top level, as in cocoa :: #system_framework "Cocoa";`), and starting a top-level declaration with no name before it, `#library needs a name, as in raylib :: #library "lib/raylib";`, each at its `#`. A string must follow, `expected a string after #library, as in raylib :: #library "lib/raylib";` (after `#system_library` or `#system_framework`, its own example) otherwise. The one modifier is `#library`'s `dynamic`, after a comma: any other name there is `unknown #library modifier 'static'; the one there is is 'dynamic'`, and `#system_library` takes none, `#system_library takes no modifier: a system library is always linked dynamically`, as `#system_framework` takes none, `#system_framework takes no modifier: a framework is always linked dynamically`, each at the word after the comma; after `#library`'s comma, anything but a name, a keyword say, is `expected identifier, found 'if'`. After any of these the declaration is given up, its name kept when it has one, or in a body the statement (section 9.2). After a signature, where the body should be, each is `expected '{', found directive`, as a `#run` there is; and a library's declaration in column 1 ends a body, a struct's fields or an enum's members whose `}` is missing, as a struct's declaration there does (section 9.2). `#scope_module`, `#scope_file` and `#scope_export` are a file's top level's alone, each written by itself, with no `;` (section 2.14): anywhere else each is `#scope_file can only be at the top level` (`#scope_module can only be at the top level`, `#scope_export ...`), at its `#`, and in a top-level `#if`'s branch, which is no file's top level, `#scope_file can't be in an #if's branch, for now`, and it sets nothing. In a body it is passed over, and the body kept; among a struct's fields or an enum's members the declaration is given up. As for a `#load`, one on the same line after a signature is misplaced, and one that starts a line after a top-level declaration left unfinished begins what follows, the unfinished one reported for what it lacks (`expected '{', found directive` after a signature); and one in column 1 ends a body, a struct's fields or an enum's members whose `}` is missing, as a procedure's declaration there does (section 9.2). `#run` is an expression, `#run e`, anywhere a value goes, or a top-level declaration of its own, `#run e;` or `#run { ... }` (section 7.8). In a body it is an expression only: a statement `#run f();` there is `#run in a body must be a value, as in x := #run f();`. Where neither a value nor a declaration goes, it is the error for what was expected there: after a signature, where the body should be, `expected '{', found directive` (one starting the next line is the next declaration, section 9.2). `#if` is a top-level declaration of its own or a statement in a body (section 4.9), and never a value: where one is expected it is `expected an expression, found directive`, and after a signature it is where the body should be, as a `#run` there is, `expected '{', found directive`, one starting the next line being the next declaration. `#caller_location` is an expression, but the only place it may be is a parameter's whole default value, `loc: Source_Code_Location = #caller_location` (section 7.2): anywhere else a value goes, a body, a global's or a constant's value, an argument or part of a larger default, it is `'#caller_location' can only be a parameter's default value, as in loc: Source_Code_Location = #caller_location`, at its `#`. Where no value goes, it is the error for what was expected there: after a signature, where the body should be, `expected '{', found directive`, on the signature's line, as a `#run` there is, or starting the next, where a `#run` would be the next declaration; and at the top level, where a declaration's name should be, `expected identifier, found directive`. `#type` is an expression, `#type T`, anywhere a value goes, the type `T` written where a value goes (section 5.20); after a signature, where the body should be, it is `expected '{', found directive`, as a `#run` there is. `#complete` goes right after a switch's `if`, `if #complete m == {`: after an `if` whose condition isn't followed by `== {` it is `#complete is for a switch, as in if #complete x == { ... }`, at it, and anywhere else a value goes it is `expected an expression, found directive`. `#through;` is only a switch's case's last statement, a case followed by another: anywhere else a statement starts, a block inside a case included, it is `#through can only end a switch's case, as in case 1; a(); #through;`, at it (section 6.14 gives the messages for one inside a case). After a signature, where the body should be, either is `expected '{', found directive`, as a `#run` there is. `#tagged` goes only right after a top-level declaration's `union`, `Shape :: union #tagged {`: after `struct` it is `#tagged is for a union, as in Shape :: union #tagged { ... }`, after an anonymous member's `union` in a struct or a union it is `a tagged union can't be an anonymous member; declare it, as in Shape :: union #tagged { ... }`, each at it (in a tagged union, the `union` itself is `a tagged union's member needs a name, as in circle: Circle;`, at it; section 3.20), anywhere a value goes `expected an expression, found directive`, and after a signature, where the body should be, `expected '{', found directive`, as a `#run` there is. `#modify` goes after a generic procedure's signature, its `#no_abc` included (a generic is never `#c_call`, section 7.11), right before its body, or after a generic struct's parameters, right before its fields (section 7.12): on a procedure that isn't generic, after a struct with no parameters, or after `union` (`union #tagged` too), it is `#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { ... }`, at it, a second one is `'#modify' is written twice`, and any other directive after its block is `expected '{', found directive` (a `#load` there is `#load can only be at the top level`, an `#import` `#import can only be at the top level`, as after a signature); anywhere else it is the error for what was expected there, `expected an expression, found directive` where a value goes. `#symmetric` goes after an operator's signature, in either order with its `#no_abc` and before a generic one's `#modify` block, right before its body (section 7.13), once: a second is `'#symmetric' is written twice`; after the signature of a procedure that isn't an operator it is `#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }`, at it; after a `#modify` block, where the body's `{` goes, `expected '{', found directive`; and anywhere else the error for what was expected there, as for `#modify`. Any other directive after a signature is `unknown directive '#foo'`. A `#` not followed directly by a letter or `_` is `a directive needs a name right after '#', as in #foreign`.

### 2.8 Integer literals

```ebnf
int_lit     = decimal_lit | hex_lit | binary_lit .
decimal_lit = digit { digit | "_" } .
hex_lit     = "0x" { hex_digit | "_" } .          (at least one hex_digit)
binary_lit  = "0b" { "0" | "1" | "_" } .          (at least one binary digit)
hex_digit   = digit | "a" … "f" | "A" … "F" .
```

An integer literal is decimal, hexadecimal after `0x`, or binary after `0b`. The prefixes are lowercase (`0X10` is an error); hexadecimal digits are either case. A leading zero has no special meaning: `010` is ten. An underscore after the first digit is ignored and only helps reading: `1_000_000`, `0xFF_FF`, `0b1010_1010`; the `0` of a prefix counts as the first digit, so `0x_ff` is 255.

A literal's value must fit in 64 bits, at most 18446744073709551615; a larger one is `integer literal too large for 64 bits`. A prefix with no digits is `number literal '0x' has no digits` (or `'0b'`). A literal runs on through every letter and digit that follows it, so `123abc`, `0b12` and `0xfg` are each one bad literal, reported at the first character that does not belong: `invalid character 'a' in number literal`.

What type an integer literal has is described in section 3.12. There is no negative literal: `-5` is the operator `-` applied to the literal `5`.

### 2.9 Float literals

```ebnf
float_lit = decimal_lit "." digit { digit | "_" } [ exponent ]
          | decimal_lit exponent .
exponent  = ( "e" | "E" ) [ "+" | "-" ] digit { digit | "_" } .
```

A float literal is a decimal integer part followed by a fraction, an exponent, or both: `1.5`, `1e9`, `2.5e-3`, `6.022E23`. The `.` must be followed by a digit, and the exponent's `e` (after its sign, if any) by a digit. So `0..9` is `0`, `..`, `9`; `1.e5` is `1`, `.`, `e5`; and `1._5` is `1`, `.`, `_5`. An exponent without digits (`1e`, `1e+`) is `float literal has no digits in its exponent`; `1e_5` is `invalid character '_' in number literal`. There are no hexadecimal float literals.

A float literal's value is the nearest double-precision value to the decimal number written. A literal too large for a double, such as `1e999`, is `float literal too large for 64 bits`; one too small for a double becomes zero, or the nearest value a double has. Where the literal becomes a `float32` (section 3.12), it is rounded to `float32` once, from the decimal text, not by way of the double.

### 2.10 String literals

```ebnf
string_lit = `"` { string_char | escape } `"` .
escape     = `\n` | `\t` | `\r` | `\0` | `\\` | `\"` .
```

A string literal is a sequence of bytes between double quotes, on one line. Every byte but `"`, `\` and a line break stands for itself, UTF-8 included. A backslash begins an escape, which stands for one byte:

| Escape | Byte |
|---|---|
| `\n` | line feed, 0x0A |
| `\t` | tab, 0x09 |
| `\r` | carriage return, 0x0D |
| `\0` | zero, 0x00 |
| `\\` | backslash, 0x5C |
| `\"` | double quote, 0x22 |

Any other escape is an error, `unknown escape sequence '\q'`, at its backslash (for a byte that is not printable ASCII, `unknown escape sequence: '\' then byte 0x1b`). A string that reaches the end of its line or of the file without its closing quote is `unterminated string literal`, at its opening quote.

A string literal's type and representation are described in section 3.8.

### 2.11 Other literals

`true` and `false` are the two values of type `bool`. `null` is the null pointer (section 3.5). Rig has no character literals: a byte is written as its number (`65` for `A`), or taken from a string (`"A"[0]`).

### 2.12 Operators and punctuation

```text
+    -    *    /    %    &    |    ^    ~    !    <<   >>
==   !=   <    <=   >    >=   &&   ||
=    +=   -=   *=   /=   %=   &=   |=   ^=   <<=  >>=
:    ::   :=   ->   ..   ---  .
(    )    [    ]    {    }    ,    ;    $
```

Appendix B lists each one with the section that defines it.

### 2.13 Program structure

A source file is a sequence of top-level declarations: procedures, operators (section 7.13), structs, unions, enums, constants and global variables (section 4), `#load`s, `#import`s of modules (section 2.14), libraries, the C libraries the program calls into (`#library`, `#system_library` and `#system_framework`, section 7.6), `#run`s, code run while compiling (section 7.8), and `#if`s, whose taken branch's declarations are the file's too (section 4.9). They may come in any order. Among them may be the scope directives, `#scope_module`, `#scope_file` and `#scope_export`, which declare nothing but say who sees the declarations after them in the file (section 2.14). Statements appear only inside procedure bodies and a top-level `#run`'s block.

```ebnf
LoadDecl       = "#load" string_lit ";" .
ImportDecl     = [ identifier "::" ] "#import" string_lit ";" .
RunDecl        = "#run" ( Block | Expression ";" ) .
ScopeDirective = "#scope_module" | "#scope_file" | "#scope_export" .
```

A program is the file given to `rig build` or `rig check` (section 10.1), its **main file**, Preload, the module every program imports (section 2.14), and every file they load or import. `#load "PATH";` makes the file at `PATH` part of the program: its top-level declarations join the top level of the loading file's scope, the program's or a module's, as if they were written in the file that loads it, but for its `#scope_file` ones, which are its own (sections 2.14, 4.6). So each file of a scope may use what the others declare, in both directions and in any order, as declarations in one file do. A loaded file's own `#load`s are followed in turn, so the program is every file reached from the main file and from Preload. A `#load` of the `module.rig` that `#import` would find for its directory's name, or of the project's own module's (never named `Preload`, section 10.1), is an `#import` of the module (section 2.14), and a loaded file belongs to the scope of the file whose `#load` first reads it.

```rig file=shapes.rig
#load "print.rig";

Square :: struct { side: int; }

area :: (s: Square) -> int { return s.side * s.side; }

// print_int is declared in print.rig, and newline in the file that loads
// this one.
show :: (s: Square) {
    print_int(area(s));
    newline();
}
```

```rig file=print.rig
putchar :: (c: s32) -> s32 #foreign libc;

print_int :: (n: int) {
    if n >= 10 { print_int(n / 10); }
    putchar(cast(s32) (n % 10) + 48);
}
```

```rig
#load "shapes.rig";

newline :: () { putchar(10); }

main :: () {
    show(Square.{7});
}
```

The program prints:

```text
49
```

The main file, `example.rig`, uses `Square` and `show` from `shapes.rig`, and `putchar` from `print.rig`, which `shapes.rig` loads; `shapes.rig` uses `print_int` from `print.rig` and `newline` from the main file. The load order (below) is Preload's `module.rig` (section 2.14), `example.rig`, `shapes.rig`, `print.rig`.

- `PATH` is a string literal (section 2.10), its escapes decoded. Unless it is absolute (on Linux, starting with `/`; on Windows, starting with a drive, `C:`, or a separator), it is relative to the directory of the file holding the `#load`: `src/main.rig`'s `#load "world/map.rig";` loads `src/world/map.rig`. `/` separates directories on both systems, and so does `\` on Windows; on Linux `\` is a character of a name like any other. On Windows that holds from a file named with the `\\?\` prefix too, a path Windows opens as written, without resolving its `/`, `.` and `..`: the compiler resolves the paths of the files it loads itself (section 9.1).
- The file must be named as a source file is, ending in `.rig` (section 2.1): otherwise `'PATH' isn't a .rig file`, and it isn't read. A file that can't be read is `cannot read 'PATH': MESSAGE`, with the system's reason, at its first `#load` in load order alone (with top-level `#if`s, or for a file that both Preload's files and the program's other files load, its first in the order files are read, which can differ from load order, sections 2.14 and 4.9: Preload is read after the main file, below), its later `#load`s adding nothing. One that is there but can't be read (a directory, say, or a file rig isn't allowed to read) is known by its identity, as a file loaded is (below), however its path is written. One that isn't there has no identity but its path: its later `#load`s are those whose paths name the same place once made absolute, written differently by `.`, `..`, doubled separators or being relative or absolute, on Windows by `/` for `\` or by case, and on macOS by case where the path's volume ignores it. (A Mac's volume ignores a name's case by default and may not: rig asks the volume, or for a path not there yet the volume of its nearest directory that is; wherever this specification says a name's case doesn't count on Windows, it doesn't count on such a volume either, a letter of any script taken in upper case.) One reached through a link, under another name, is reported again. An empty path is `a #load path can't be empty`, and a path holding a zero byte (`\0`) is `a #load path can't contain a zero byte`, since the system's paths end at one. Each of these is reported at the `#load`'s string, and `PATH` in it names the file as diagnostics do (section 9.1). A `#load` followed by anything but a string is `expected a string after #load, as in #load "other.rig";`.
- Each file is loaded once, however its path is written: `b.rig`, `./b.rig` and `sub/../b.rig` are the same file, and so are a link to it and, on Windows, `B.RIG`. A `#load` of a file already loaded, the main file included, loads nothing more, so files may load each other, in a cycle or not, without error.
- The program's files are in **load order**: Preload's `module.rig` first, with the files it reaches (section 2.14), then the main file, with the other files it reaches, each file in the order its first `#load` is met. When `main.rig` loads `b.rig` and then `c.rig`, and `b.rig` loads `d.rig`, the order is Preload's `module.rig`, `main.rig`, `b.rig`, `c.rig`, `d.rig`. The files are read in that same order, but for Preload's, which are read as if the main file began with `#import "Preload";`: its `module.rig` right after the main file. An `#import` takes its place in the same order as a `#load` of the module's file would (section 2.14): the `#load`s and `#import`s of every file are met in one sequence, in source order, so `#import "Basic";` and then `#load "b.rig";` in the main file read Basic's `module.rig` before `b.rig`. Diagnostics are sorted file by file in it (section 9.1). With top-level `#if`s, the load order is the one the program would have with only its taken branches written: a taken branch's `#load` takes its place where the `#if` is, though the files outside every `#if` are read first (section 4.9). A file that only a branch not taken loads isn't part of the program: it isn't read, and its not being there is no error.
- `#load` is a top-level declaration: anywhere else, in a body, a struct or an expression, it is `#load can only be at the top level`, at its `#`, and it loads no file. A `#load` that starts a line right after a top-level declaration left unfinished is the next top-level declaration instead: the unfinished one is given up there (section 9.2), reported for what it lacks, and the file is loaded. Such a declaration is, for example, a signature with no body (`expected '{'`), a value with no `;` (`expected ';'`), `N ::` with no value (`expected an expression`) or a `#load` with no `;`. A body or a struct whose `}` is missing is found unclosed at the end of the file or at the next procedure's or struct's declaration in column 1, and there only the `#load`s in column 1 right before that point count, with nothing between them but, in a body, other declarations in column 1 (globals and constants, read again at the top level too): the block is reported (`expected '}'`) at the first of them. Any other `#load` in it is misplaced: an indented one, one followed by a statement or a field, and one after a statement or a field left unfinished.

A `#load` fails when it has one of the errors above, has no string, or isn't at the top level, and it then leaves the program without the file it names. One in a declaration given up after an earlier error, or in a statement of a body skipped after its error (section 9.2), is passed over with it, unreported, but has failed all the same. The names that file might have declared are then not reported as unknown: while a `#load` has failed, no name anywhere in the program is `unknown identifier` or `unknown type`, nor is `main` reported as missing, so one mistake gives one message (section 9.2).

The program must declare a procedure called `main`, where it starts (section 7.4), in exactly one of its own files, those of the program's scope (section 2.14), unless it is a build program (section 7.9), which builds other programs and has no `main`. A module's `main` is an ordinary procedure.

### 2.14 Modules and #import

```ebnf
ImportDecl     = [ identifier "::" ] "#import" string_lit ";" .
ScopeDirective = "#scope_module" | "#scope_file" | "#scope_export" .
```

A **module** is a library: a directory of source files, named after the module, whose `module.rig` is the file a program imports, and which loads the module's other files. Six ship with rig (below), and a program's project (section 10.1) can have modules of its own. `#import "NAME";` makes module NAME part of the program, as a `#load` of its `module.rig` would (section 2.13), the files it loads too, and makes its public names visible to the scope that imports it. Each module is a scope of its own, and so is the program (Scopes, below).

```rig
#import "Basic";

main :: () {
    print_line("Hello from Basic");
}
```

The program prints:

```text
Hello from Basic
```

`print_line` is Basic's: it writes a string and a line break to standard output.

- **The declaration.** `#import` is a top-level declaration, as `#load` is: anywhere else it is `#import can only be at the top level`, at its `#`, and it imports nothing. Every rule of section 2.13 about where a `#load` may be, and about a `#load` that starts a line after a declaration left unfinished, holds for an `#import` too, its message naming `#import`. An `#import` followed by anything but a string is `expected a string after #import, as in #import "Basic";`.
- **A named import.** `J :: #import "json";` is an `#import` with a name, `J`. It is read as any `#import` is, from its `#import` on, where its messages are. The name is the module's, to reach its declarations by: `J.parse(text)` where a value goes, and where a type is written `J.Value`, or `J.Box(int)` for an instance of the module's generic struct (section 3.23), a literal's type too, `J.Value.{2}`. A named import makes nothing visible plainly: `json`'s names are reached through `J` alone (Named imports, below). `J : #import "json";`, with one `:`, is a variable whose type is a misplaced `#import`, `#import can only be at the top level`, and in a body `J :: #import "json";` is a constant whose value is one. In an instance's arguments, `J.Key` with no `(` after it is read as an expression, as `Mode.B` is there (section 3.23), for the checker to say which of the two it is.
- **Visibility.** `#scope_module`, `#scope_file` and `#scope_export` at a file's top level, each by itself with no `;`, set the visibility of every declaration after them in that file, up to the next of them: `#scope_export`, every file of the scope and every file that imports it; `#scope_module`, the scope's own files; `#scope_file`, the file alone. Every file starts at `#scope_export`, whatever the file that loads it said. It is the visibility of the procedures, global variables, constants, structs, unions, enums, libraries (section 7.6) and `#import`s (named ones too) after it, those in a later top-level `#if`'s branches included, which take the visibility in force before the `#if`. An operator is in no scope (section 7.13), and a `#run` and a `#load` declare nothing, so none of them takes one; but a `#load` that is an `#import` of a module (The module's files, below) takes it as that `#import` would, so after `#scope_file` it imports for its file alone. Where a directive may be written is section 2.7's: in a top-level `#if`'s branch it is `#scope_file can't be in an #if's branch, for now`, since which branch is taken, and so where the visibility would hold, is decided after the file is read (section 4.9). What each lets a file see is the scopes' rule (Scopes, below). In the program's own files `#scope_module` means what `#scope_export` does, even to an `#import` of a module whose `module.rig` is the main file, which imports the program's scope (below).
- **Finding a module.** rig looks for module NAME in these places, in this order, and the first that has it is the one, for an `#import` in a file of the program's side: the program's own files, its project's own module's, those of the project's modules that aren't its libraries', and rig's own modules', so a module of rig's that a library imports looks here for its own `#import`s too (a library's own `#import`s look in fewer places, below):
  1. the project's own module: `PROJECT/module.rig`, beside the project's `rig.lock`, when the lock's `module` line names NAME (section 10.1);
  2. the project's modules: `PROJECT/modules`, but a copy `rig vendor` made of a library the program may not import (Who may import a library, below);
  3. the project's libraries: when the lock has a dependency line named NAME (section 10.9), the `module.rig` at the top of that library's tree in the cache, `CACHE/sha256-HEX/module.rig`;
  4. beside rig's own executable, `<rig's directory>/modules`, where a release archive and an installation keep the modules, beside `rig` (section 10.6);
  5. above it, `<rig's directory>/../modules`, the repository's, where a compiler built from it is `bin/rig`, beside the root's `modules`.

  In the second and the last two, module NAME is a directory named NAME holding a file `module.rig`. The project, `PROJECT` here, is the directory of the nearest `rig.lock` above the main file, or the main file's own directory when there is none (section 10.1), so a program's own modules are found from where it is, and rig's from where rig is, whatever the directory rig runs in. A project's module named as one of rig's, its own `Basic` say, takes the place of rig's for the program's side, and a direct dependency its lock names so takes it for the whole project, its libraries too, while a library that only the project's libraries need (a line with `via`) takes it for the libraries whose own locks name it alone (below). Preload is always rig's own, looked for in the last two places alone, whoever imports it (below).

  A library the lock names is found by its checksum's directory in the cache, which is trusted by its name: nothing is hashed and nothing is fetched, so a build stays offline (section 10.9). One whose tree isn't in the cache is `'json' (v0.1.0) isn't in the cache; run rig fetch`, at the string, with the library's name and its tag; one whose tree has no `module.rig` at its top is `'json' (v0.1.0) has no module.rig in the cache, at CACHE/sha256-HEX`; one whose tree's name is a link, put there by hand, is `'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX; delete it and run rig fetch`, as the link is never followed, and one whose tree's name is anything else that isn't a directory, a file, is `'json' (v0.1.0) isn't a directory in the cache, at CACHE/sha256-HEX; delete it and run rig fetch`, as `rig fetch` says it isn't one; and when there's no cache directory at all, `'json' (v0.1.0) is in rig.lock, but there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` (on Linux `RIG_CACHE, XDG_CACHE_HOME and HOME aren't set`). Each ends the search: the places after it aren't looked in. The project's `modules` come first, so a library the project keeps a copy of in `modules`, as `rig vendor` makes them (section 10.9), builds without the cache. A copy `rig vendor` made, with its `.rig-vendor`, is built only when its marker has the lock line's checksum: one of another tree, as `rig get` leaves it when it moves the line to another tag, is refused at the string, naming both tags, `modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0`, or both trees when the tags are one, `modules/greet is rig vendor's copy of greet v0.1.0 at sha256-…; run rig vendor to copy v0.1.0 at sha256-…`, and one whose marker isn't one of the line's is `modules/greet's .rig-vendor isn't rig vendor's marker of greet; move modules/greet away, then run rig vendor`; each ends the search too. A `modules/NAME` without the marker is built as it is. A program that imports no library the lock names builds whatever the cache holds, or with no cache at all.

  **A library's own `#import`s** look only at the lock and at rig's places, so a library means in every project what its own `rig.lock` says (section 10.9). A library's files are those of its tree in the cache, or of its copy in `PROJECT/modules/NAME`, NAME being a name the lock has a line of: a name in the lock is that library throughout the project, wherever its files are. Its `#import` of a name the lock has a line of that it may import finds that library's copy in `PROJECT/modules/NAME` first, then its tree in the cache, with the messages above. A direct dependency's copy is any module there, as it's the program's NAME too, while a `via` line's is one only when `rig vendor` made it, its `.rig-vendor` there (section 10.9): any other `modules/NAME` is the program's own module, which the program sees in place of a line it may not import. Its `#import` of any other name, or of a line it may not import (below), finds the module in rig's two places alone. It never finds the project's own module, nor the rest of the project's `modules`: a project's own `modules/Basic` takes the place of rig's `Basic` for the program's side alone, while its libraries' `#import "Basic";` still finds rig's. The two are then two modules of one name, each seen by its own importers alone, their declarations kept apart as any two modules' are (section 9.1). A module a library's file can't find is `there's no module 'util' (looked in PROJECT/rig.lock, DIR1 and DIR2)`, at the string in the library's file, `CACHE/sha256-HEX/module.rig` say.

  **Who may import a library.** A lock line with `via` (section 10.9) is a library that the project's libraries need, not one the project chose: only a library whose own `rig.lock` has a line of its name that the library's own build lets it import, a line without `via` there, and the library itself, its own project's own module, whose lock never has a line of its own name, may import it, so a library means in every project what its own lock says. A `via` line of its own lock it may not import, as in its own project. These are the libraries the direct dependencies named in the line's `via` reach, as `rig get` puts every line of each library's own lock in the project's (section 10.9): the libraries that reach a dependency are exactly those whose own locks name it, and the `via` itself grants nothing. With `json` a direct line whose lock has `utf8`, and `bytes` via `utf8`, and `utf8`'s lock `bytes`, so that `bytes` and `utf8` are both `via json` in the project's, json may import utf8, and utf8 may import bytes, but json may not import bytes. The library's own lock is read as its `module.rig` is, from its tree in the cache or its copy in `PROJECT/modules/NAME`, offline; one with no `rig.lock` may import no `via` line, and one whose `rig.lock` can't be read, or isn't right, may import none either, the lock's message, `cannot read 'PATH': MESSAGE` or `PATH:LINE: MESSAGE` (section 10.1), taking the place of the refusal below. To any other importer the line is invisible: its `#import` looks as it would if the lock hadn't the line, the program's side in the project's own module, its `modules` and rig's places, and a library in the lines it may import and rig's places. So a library whose own lock names a library it calls `Basic` gets that one, while the program and every other library, a library that same direct dependency reaches among them, whose own lock names no `Basic`, keep rig's `Basic`, two modules of one name side by side; and a program's own `modules/utf8` is the program's, while `json`'s `utf8` is `json`'s. A copy of the line that `rig vendor` made, `PROJECT/modules/NAME` holding its `.rig-vendor` (section 10.9), is the line's library, never the program's own, so it's passed over. Only when that finds nothing is the `#import` refused, at its string, whether the line's tree is in the cache, its copy in `modules`, or neither: from the program's side, `'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly`, URL and TAG the line's, as the lock has them, with `--gitea` before the URL when the line has the marker, so the command makes the library a direct dependency of the project's, which anyone may import (section 10.9); from a library, `'utf8' is json's dependency, not sneaky's`, in the library's file. A line needed by several names them all, in its `via`'s order: `json's and chess's`, `a's, b's and c's`. A `via` name that names a line that's gone, after a hand edit or a merge, is no error, and the lock still reads, until `rig get` or `rig remove` writes the `via` lines again.
- **Names.** A module's name is ASCII letters, digits and `_`, a letter first: `Basic`, `Compiler`. Anything else is `'../modules/Basic' isn't a module's name`, at the string, and nothing is looked for, so an `#import` never reaches a file by its path, as a `#load` does. Nor is `program` a module's name: it's what messages call the program's own scope (section 9.1), so a module of that name would write its types as the program's. `#import "program";` is `'program' isn't a module's name: it names the program's own scope`, and so is a lock's `module program` (section 10.1). Nor may a project's own module be named `Preload`, which is always rig's: a lock's `module Preload` is `'Preload' isn't a name for the project's own module: Preload is always rig's` (section 10.1). A project's own `Basic` or `Compiler`, named so by its lock or in `PROJECT/modules`, takes the place of rig's, for whom the places above say. The name is matched as written, case counting, on Windows too, whose file system would open `modules\basic` for `modules\Basic`: `#import "basic";` doesn't find `Basic`. A module in none of the places is `there's no module 'Nope' (looked in PROJECT/modules, DIR1 and DIR2)`, at the string, naming every place looked in, in order, each absolute, with the system's separators, and each once: a place that is an earlier one (a project at the repository's root has rig's own `modules` for its modules) is left out. When the lock names the module but `PROJECT/module.rig` isn't there, that file comes first in the list; when the lock has dependency lines, the lock itself, `PROJECT/rig.lock`, comes right after `PROJECT/modules`: `there's no module 'nope' (looked in PROJECT/modules, PROJECT/rig.lock, DIR1 and DIR2)`.
- **The module's files.** The `module.rig` found, a project's module's, a library's in the cache and rig's alike, is named by its absolute path, in diagnostics (section 9.1), in runtime errors and in the debug information, so an editor and a debugger find it wherever the program is; the files it loads are named from it, absolute too: a library's are under its tree in the cache, `CACHE/sha256-HEX/words.rig`. A library's tree is in a directory named by its checksum, no module's name, so a `#load` of its `module.rig` by its path is never an `#import` of the library: it's a plain `#load` when the file may import the library, and refused (below) when it may not. From there the `#import` is a `#load` of that path. The file is known by the same identity as a loaded one (section 2.13), so a module imported twice, or imported by one file and loaded by the path of its `module.rig` by another, is read once, under the name of whichever reached it first. A `#load` whose file is, by that identity, the `module.rig` that an `#import` in the same file would find for the name of the directory holding it, or the project's own module's, is an `#import` of the module: `#load "modules/json/module.rig";` imports `json`. It takes its place in load order where its `#import` is met. A `#load` of the `module.rig` of a library that the file may not import (Who may import a library, above), by that identity its copy in `PROJECT/modules/NAME` that `rig vendor` made or its tree's in the cache, whatever path names it, is refused as that `#import` would be, with its message, at the `#load`'s string, and the `#load` fails: `#load "modules/utf8/module.rig";` in the program's file, with `utf8` a line `via json` and `modules/utf8` its copy, is `'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly`. A `modules/utf8` without the marker is the program's own module, and the `#load` imports it. A `#load` of the `module.rig` of a copy `rig vendor` made of another tree than its line's, by that identity, is refused as its `#import` is, `modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0` (above), so the old files aren't built. A module's file that can't be read is `cannot read 'PATH': MESSAGE`, as for a `#load`.
- **Which scope a file belongs to.** Each file of a program belongs to one scope: the program's, or a module's (Preload's among them). The main file, and a workspace's other files (section 7.9), are the program's, even one that is a module's `module.rig`: an `#import` of that module then imports the program's scope. Any other module's `module.rig` is its module's, whichever `#import`, or `#load` that is an `#import` (above), reaches it first. Any other file belongs to the scope of the file whose `#load` first reads it, in the order files are read (section 2.13): a file a module's files load is the module's, and one the program's files load is the program's. A file can't be in two: a `#load` of a file read already for another scope is `'PATH' is loaded by both json and the program; a file belongs to one module`, at the `#load`'s string, PATH the file's absolute path, the scope that has it named first, and the program as `the program`; that `#load` fails (section 2.13). A `#load` that names a module's `module.rig` under another directory's name (on Windows, and on a macOS volume that ignores case, in another case, `modules/JSON/module.rig` for `modules/json`, or through a link) isn't an `#import`, so the file is the scope's of the file that loads it; an `#import` of the module after it is then that error, `'PATH' is loaded by both the program and json`, at the `#import`'s string, as the `#load` is when it comes after the `#import`, and the later one fails. A file's own `#load`s and `#import`s are followed when it is parsed, in the order files are read, so the main file's `#load` reads its file before the `module.rig` of a module the main file imports is parsed, and so before the files that module loads, whatever their order in the main file. What the files of each scope see is below (Scopes).

A program's project can hold modules of its own, as `modules/greet` here, beside the program, which imports it as it would one of rig's:

```rig file=modules/greet/module.rig
#import "Basic";

greet :: (name: string) {
    print_string("Hello, ");
    print_line(name);
}
```

```rig
#import "greet";

main :: () {
    greet("project");
}
```

The program prints:

```text
Hello, project
```

A library that only the project's libraries need is theirs (Who may import a library, above). With this lock, where `utf8` is a library `json` needs, the program can't import it, whatever the cache holds, and with no `utf8` of its own, in its `modules` or rig's, the `#import` is refused:

```rig file=rig.lock
rig.lock 1
json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f
utf8  https://github.com/someone/rig-utf8     v1.2.0  sha256-0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e  via json
```

```rig error
#import "utf8";

main :: () {}
```

```text
example.rig:1:9: error: 'utf8' is json's dependency, not this program's; rig get https://github.com/someone/rig-utf8@v1.2.0 to use it directly
    #import "utf8";
            ^
```

- **An `#import` that fails**, with one of the errors above, leaves the program without the module, as a `#load` that fails leaves it without its file: while one has failed, no name anywhere in the program is reported as unknown, nor `main` as missing (section 2.13).
- **Scopes.** Each module is a scope, its `module.rig` and the files it loads, and so is the program, its main file and the files it loads (above); a module the scope imports is a scope of its own, whose files aren't the importer's. Each scope has a top level of its own, the procedures, global variables, constants, structs, unions, enums and libraries its files declare (section 4.6). A module sees its own names, the public names of the modules it imports, and Preload's, which every scope sees; it never sees the program's names. The program sees its own, its imports' public names and Preload's.
  - **Imports.** An `#import` makes its module's public names, those it declares under `#scope_export`, visible to every file of the importing scope, or, after `#scope_file`, to its own file alone; a named import makes none visible plainly, reaching them through its name (Named imports, below). Imports aren't passed on: a program that imports `greeter`, which imports `words`, sees none of `words`' names unless it imports `words` too. A module imported twice, plainly or by name, is imported once, and a module's `#import` of its own name adds nothing.
  - **Lookup.** A name that no block, `using` parameter or instance's parameter declares (section 4.7) is looked for, in this order: among the predeclared names (section 2.5), which no scope can take; among its file's `#scope_file` names, then its scope's own names, public and `#scope_module`, from every one of the scope's files; among the public names of every scope its file's and its scope's imports import, all together; and then among Preload's public names. So a scope's own name takes precedence over an imported one: a program may declare its own `min` beside `#import "Basic";`, and the program's code calls the program's `min`, while Basic's own code, which never sees the program's names, still calls Basic's.
  - **Two imports.** A name found in the imports of two different modules, used where nothing before them in the order has it, is `'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C); import one by name, as in R :: #import "raylib";`, at the use, naming the first two in load order, the letter the first one's name's first letter, in upper case. It is said once at each use, which then means neither, nothing more being said of it. A clash that no use reaches is no error, and a declaration of the name in the scope or the file itself settles it.
  - **Named imports.** `J :: #import "json";` declares `J` in the importing scope, or after `#scope_file` in its file alone, a name as any other there: `J :: 1;` beside it is `'J' is already declared at PATH:L:C`, at the later, and a local of the name hides it (section 4.7). It imports nothing plainly, and its name is never public: imports aren't passed on, by name or not. `J.x` is `json`'s public declaration `x` and nothing else: where a value, a callee or a place goes (`J.parse(text)`, `f := J.parse;`, `J.count += 1;`), as an enum's or a tagged union's name before its member (`J.Mode.A`, sections 3.18, 3.20), and wherever a type is written (`v: J.Value;`, `*J.Value`, `J.Box(int)`, `J.Value.{2}`, `size_of(J.Value)`), a type where a value goes too (`V :: J.Value;`, `T == J.Value`, section 5.20). It is the one declaration that `x` is in `json`'s own files, so a plain and a named import of one module reach the same names. A name `json` declares nowhere is `'x' isn't one of json's public names`, at `x` (nothing while a part of `json` itself is missing, a file its `#load` failed to load, say, which might declare it, section 9.2); one it keeps to itself is the same, followed by what hides it: `; it's #scope_module, at PATH:L:C`, `; it's #scope_file, at PATH:L:C` (the first in load order), or `; it's a named import, at PATH:L:C`. `J` alone is no value: `'J' is a module, not a value; name one of its declarations, as in J.name`, and where a type goes `'J' is a module, not a type; ...`; in parentheses, `(J).x`, the example names the member, `as in J.x`. A module's declaration used as what it isn't, or given arguments it doesn't take, is named as written, so it never reads as the program's own of its name: `x := J.Value;` is `'J.Value' is a type, not a value`, `q: J.Value(int);` `'J.Value' isn't generic, so it takes no arguments`, `t: J.count;` `'J.count' is not a type`, `J.Mode(1)` `'J.Mode' isn't a procedure, so it can't be called`, `J.count = 2;` `can't assign to 'J.count': it's a constant`, `b: J.Box;` `'J.Box' is generic; write its arguments, as in J.Box(T)`, and `J.Box(int, int)` `'J.Box' takes 1 argument, but 2 were given`, as are its arguments' messages, `argument 1 of 'J.Box' must be a type, for 'T: Type'`. So is a module's procedure in the messages about a call of it or a use of it as a value (sections 3.15, 5.10, 7.2, 7.6, 7.9, 7.10, 7.11, 7.12), but for a hint naming the declaration to change (`; mark 'cb' #c_call for C to call it`), an instance's chain lines, the message that its instances nest too deep, which goes before them (`'grow' is instantiated more than 1000 levels deep, ...`, section 7.11), and a `#compiler` call refused for a default value (section 7.9), which name it as declared: `J.parse(1, 2)` is `'J.parse' takes 1 argument, but 2 were given`, `J.max(null, null)` `can't work out 'T' for 'J.max': argument 1 has no type of its own`, and `f := J.max;` `'J.max' is generic; call it, or wrap one instance in a procedure`. The qualifier is the one written and the name the procedure's own, so `J.p(1, 2)`, with `json`'s constant `p :: parse;`, is `'J.parse' takes ...`, as a plain `p(1, 2)` is `'parse' takes ...` (section 3.15). When `J.parse` would name another declaration or none, as with a constant naming another module's procedure, `p :: K.parse;`, or one `json` keeps to itself, the name is the one written: `'J.p' takes ...`. The program's own declarations, and those a plain import reaches, are named alone, as declared. A qualified type whose qualifier names no named import, `n.Value` with `n` a constant, is `'n' isn't a named import, so 'n.Value' names no type`, at `n`, and one whose qualifier is declared nowhere is `unknown identifier 'n'`; where a value goes, `v.x` with `v` a variable is a field, as ever (section 5.12).
  - **Declaring.** A scope's own names, and its files' `#scope_file` names, share one set per file: a `#scope_file` name in one file and a public or `#scope_module` name in another file of the same scope are `'x' is already declared at PATH:L:C`, at the later in load order (section 2.13), naming the earlier, while two files' `#scope_file` names never meet, but for the program's `main`, which is one name however it is declared (section 7.4). Names of different scopes never clash. Preload's public names are taken in every scope, as the predeclared ones are (section 2.5): any other scope's declaration of one is `'Allocator' is already declared at .../Preload/module.rig:L:C`, at its own declaration, and every use of the name finds Preload's.
  - **main** is the program scope's, whatever its visibility (section 7.4). A module's `main` is an ordinary procedure: it is no program's start, and a program without one of its own is `a procedure called 'main' is needed`.
  - **Generics and operators.** A generic procedure or struct is checked, instantiated, and its `#modify` run, in the scope that declares it (sections 7.11, 7.12, 3.23): an instance's signature and body find the generic's scope's names and its file's, `#scope_module` and `#scope_file` ones too, whichever scope the use that made it is in, while the types it was given are the ones that use named. A type is one type everywhere, whichever scope names it. Operators are in no scope: every operator is the whole program's, as section 7.13 says.
  - **Conditional compilation.** A top-level `#if`'s condition is worked out in the scope of the file that holds it (section 4.9), so a module's `#if LEVEL > 1` reads the module's own `LEVEL`.

Here `greeter`, a module of the example's project, keeps its helpers to itself: `hello` is its files' alone, `own_word` its `parts.rig`'s, and its `#import "words";` is its own. The program declares a `min` of its own beside Basic's, and calls it:

```rig file=modules/greeter/module.rig
#import "Basic";
#import "words";
#load "parts.rig";

greet :: (name: string) {
    print_string(hello());
    print_line(name);
}

#scope_module
hello :: () -> string { return first_word(); }
```

```rig file=modules/greeter/parts.rig
#scope_module
first_word :: () -> string { return own_word(); }

#scope_file
// salutation is words', which greeter imports for all its files.
own_word :: () -> string { return salutation(); }
```

```rig file=modules/words/module.rig
salutation :: () -> string { return "Hello, "; }
```

```rig
#import "Basic";
#import "greeter";

// The program's own: Basic's generic min is no clash, and the program's
// calls find this one.
min :: (a: int, b: int) -> int {
    if a < b { return a; }
    return b;
}

main :: () {
    greet("scopes");
    print_int(min(4, 3));
    print_line("");
}
```

The program prints:

```text
Hello, scopes
3
```

`hello`, `first_word`, `own_word` and `salutation` are none of the program's names: calling any of them in `main` is `unknown identifier`. Two modules that both make a name public leave a use of it to the program to settle:

```rig file=modules/raylib/module.rig
Color :: struct { r: u8; g: u8; b: u8; a: u8; }
```

```rig file=modules/paint/module.rig
Color :: struct { name: string; }
```

```rig error
#import "raylib";
#import "paint";

main :: () {
    c: Color;
}
```

```text
example.rig:5:8: error: 'Color' is both raylib's (at PROJECT/modules/raylib/module.rig:1:1) and paint's (at PROJECT/modules/paint/module.rig:1:1); import one by name, as in R :: #import "raylib";
        c: Color;
           ^
```

A module's file is named by its absolute path (above): `PROJECT` here is the example's directory.

A named import reaches its module through its name, in values, calls, types and literals, and beside a plain `#import` of the same module it is that module still: `Mode.A` and `J.Mode.A` are one member.

```rig file=modules/json/module.rig
Value :: struct { number: int; }
Mode :: enum { A; B; }
Vec2 :: struct { x: int; y: int; }
Box :: struct (T: Type) { held: T; }

parse :: (text: string) -> Value { return .{cast(int) text.count}; }

#scope_module
skip_spaces :: (text: string) -> string { return text; }
```

```rig
#import "Basic";
#import "json";
J :: #import "json";

main :: () {
    v: J.Value = J.parse("12345");
    p := J.Vec2.{1, 2};
    b: J.Box(int);
    b.held = v.number + p.x + p.y;
    print_int(b.held);
    print_line("");
    if J.Mode.A == Mode.A { print_line("one module"); }
}
```

The program prints:

```text
8
one module
```

What the module keeps to itself is no name of `J`'s:

```rig file=modules/json/module.rig
parse :: (text: string) -> int { return skip_spaces(text).count; }

#scope_module
skip_spaces :: (text: string) -> string { return text; }
```

```rig error
J :: #import "json";

main :: () {
    text := J.skip_spaces(" x");
}
```

```text
example.rig:4:15: error: 'skip_spaces' isn't one of json's public names; it's #scope_module, at PROJECT/modules/json/module.rig:4:1
        text := J.skip_spaces(" x");
                  ^
```

- **The modules that ship with rig** are nine. `Preload` is what the language itself refers to, and every program imports it (below). `Basic` is Rig's first library, written in Rig over a thin layer of C. `Compiler` is what a build program uses to build other programs (section 7.9). `raylib` is raylib 6.2, a C library for games and graphics, with its bindings (section 10.11). `Testing` is the library of tests: the checks a test makes and the runner that runs a program's tests and reports them (section 7.14). `Network` is sockets for programs that run, the same on Windows, Linux and macOS: addresses, name lookup, TCP, UDP and waiting on many sockets, with TLS and HTTP left to modules of their own; it is for a program at run time, not for a `#run` or a build program. `Encoding` is base64, URL-safe base64 and hex, bytes to text and back, written in Rig over Basic. `Dynamic` loads a C library while the program runs, a plugin's say, and finds its functions by name, where `#library` and `#system_library` (section 7.6) link one when it is built. `Threads` is the system's threads, the same on Windows, Linux and macOS, with mutexes, condition variables and thread-local storage; a thread's body is a `#c_call` procedure that pushes a context of its own (section 7.10), and a `#run` can't start one. The `README.md` in each one's directory lists its public names, those a program that imports it sees, and says which of its names, if any, it keeps to itself: Basic's helpers of its own procedures are `#scope_module`, and so are raylib's system libraries, the runner's helpers of Testing, Network's, Dynamic's and Threads' calls of the system and Encoding's alphabets, and Preload and Compiler keep none. raylib's README lists no names one by one: they are `raylib.h`'s, as its bindings write them, and the library's, `raylib`.
- **Preload.** Every program imports `Preload` without an `#import`: an ordinary program, a build program and each of its workspaces (section 7.9), a program `rig check` checks, with `--stdin` and `--stdin-for` too (section 10.1), and one the test mode runs interpreted (section 10.8); the compile-time world where `#run` runs has it too (section 7.8). For now it holds the allocator's shape, `Allocator`, its procedure's type, `Allocator_Proc` (a type alias, section 3.22), its modes, the enum `Allocator_Mode`, and the heap allocator, `HEAP_ALLOCATOR`, type information and `Any` (section 3.16), the context: `Context`, the default context, and the temporary storage with its allocator (section 7.10), the resizable arrays' layout, `Resizable_Array`, with the procedures that do the work of their built-in procedures (section 3.17), `Source_Code_Location`, a place in the program's source, what a default `#caller_location` is (section 7.2), the program's command-line arguments, saved before `main`'s first line (section 7.4), and the runtime error a program's own code may end with (section 8.1). In load order it comes first (section 2.13), before the main file, and so before a workspace's other files (section 7.9) and the files the main file's own `#load`s and `#import`s reach: its declarations come before every other scope's, so a program or a module that declares one of its public names is told so at its own declaration, `'Allocator' is already declared at .../Preload/module.rig:L:C`, and every use of the name, in any scope, finds Preload's (Scopes, above). Its `module.rig` is read right after the main file. An `#import "Preload";`, or a `#load` of its `module.rig` by its path, reads nothing more, as for any module. Its files are a module's, named by their absolute paths, and its public names are visible in every scope (above); every name it declares for its own use starts with two underscores (`__malloc`; `__runtime_init`, which sets the default context up, section 7.10; `__save_command_line` and `__command_line_arguments`, which save and hold the command-line arguments, section 7.4; `__runtime_error`, the runtime error Basic's `assert` ends with, section 8.1; and `__array_add` and the other helpers the resizable arrays' built-in procedures call, section 3.17), and its plain names (`Allocator`, `Allocator_Proc`, `Allocator_Mode`, `heap_allocator_proc` and `HEAP_ALLOCATOR`; `Any`, the `Type_Info` structs, `Type_Info_Enum` among them, and the enums `Type_Info_Tag` (the tags, its members) and `Array_Kind`; `Context`, `default_context`, `Temporary_Storage`, `Temporary_Storage_Page`, `TEMPORARY_STORAGE_SIZE`, `temporary_allocator_proc` and `TEMPORARY_ALLOCATOR`; `Resizable_Array`; `Source_Code_Location`) are the ones for programs to use, a convention the compiler doesn't enforce. It is looked for beside rig and above it alone, never in the program's project (above), so a project's `modules/Preload`, or a lock naming `module Preload`, doesn't take its place; and before anything is checked: one in neither place is `rig: error: there's no module 'Preload' (looked in DIR1 and DIR2)`, and a `module.rig` that is there but can't be read is `rig: error: cannot read 'PATH': MESSAGE`, PATH its absolute path, each said alone, with status 1 (section 10.1), since no `#import` names it for the message to be at and nothing of the program means anything without it.

So a program that imports nothing has Preload's allocator:

```rig
// No #import: Allocator, its modes and the heap allocator are Preload's,
// in every program.
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    a := HEAP_ALLOCATOR;
    p := a.proc(.ALLOCATE, 64, 0, null, a.data);
    if p != null { puts("64 bytes from the heap"); }
    a.proc(.FREE, 0, 0, p, a.data);
}
```

The program prints:

```text
64 bytes from the heap
```

- **A file of rig's own modules.** A file whose absolute path is inside one of the two places beside rig and above it, at any depth, is one of rig's own modules' files, whether an `#import` reached it or a `#load` did, the main file included; on Windows, and on a macOS volume that ignores case, the case of the path doesn't count there, as it doesn't in a file's name. Only such a file may declare a `#compiler` procedure (section 7.9): a project's modules, outside those places, may not, nor may the libraries in the cache (section 10.9).

## 3. Types

### 3.1 Overview

Every value and every expression in Rig has a type, known while compiling. The types are:

- the integer types `s8`, `s16`, `s32`, `s64`, `u8`, `u16`, `u32`, `u64` and `int` (section 3.2);
- the float types `float32` and `float64`, and `float`, another name for `float32` (section 3.3);
- `bool` (section 3.4);
- pointer types `*T`, including `*void` (section 3.5);
- array types `[N]T` (section 3.6);
- view types `[]T` (section 3.7);
- resizable array types `[..]T` (section 3.17);
- `string` (section 3.8);
- struct types, declared by the program (section 3.9), the instances of its generic structs among them, `Map(string, int)` (section 3.23), and Preload's, which every program has (section 2.14), among them `Any`, a value of any type with its type's description (section 3.16);
- union types, declared by the program, whose members all lie at offset 0, and the types of anonymous members, `union { ... }` and `struct { ... }` inside a struct or a union (section 3.19);
- tagged union types, declared by the program with `union #tagged`, a tag saying which member they hold, then the members (section 3.20);
- enum types, declared by the program with `enum` or `enum_flags`, each over an integer type (section 3.18), Preload's and Basic's among them, and the predeclared `Operating_System`, the systems a program can be built for (sections 2.5, 4.9);
- procedure types `(int, int) -> int`, the types of procedure values (section 3.15).

`void` is not a type of values: it appears only as what a `*void` points at (section 3.10). Untyped constants have types of their own until they meet one (section 3.12), and so do literals written without their type and members written without their enum.

`Type` is the type of types, of a type written where a value goes, which only a comparison of types, a `$T: Type` parameter (sections 5.20, 7.11), a type alias's value (section 3.22) and an instance's argument where its struct takes a type (section 3.23) take, while compiling: no value of it exists when the program runs, so no type is written `Type` but such a parameter's, a procedure's `$T: Type` or a struct's `K: Type`. A variable's, any other parameter's, a field's, a result's, a cast's, `size_of`'s or `type_info`'s type, or a type written where a value goes, that is, or holds, `Type` is `'Type' only names types while compiling; a *Type_Info describes one at run time`, at the `Type`: a type's description, read at run time, is `type_info`'s (sections 3.16, 5.19). A `#modify` block, code run while compiling, is the one place values of type `Type` exist (section 7.12): its variables, a generic's type parameters, are of type `Type`, and so may a local be, `t := int;` or `x: Type = s64;`, a variable's whole type, with a value (`t: Type;` is `a variable of type 'Type' needs a value, as in t := int;`, at its name). `[]Type`, `*Type` and the like keep the message above there too.

```ebnf
Type         = "*" Type | "[" Expression "]" Type | "[" "]" Type | "[" ".." "]" Type | ProcType | TypeName
             | TypeName "(" [ TypeArgument { "," TypeArgument } ] ")" .
TypeName     = [ identifier "." ] identifier .
TypeArgument = Type | Expression .
```

A parameter's type may also declare a generic procedure's type parameter, `$T`, which is then a type name in the procedure (section 7.11). A name followed by `(` is an instance of a generic struct, `Map(string, int)` (section 3.23): each of its arguments is a `Type` when it starts with `*`, `[` or `$`, or is a name, with or without arguments of its own, followed by `,` or `)`, and an `Expression` otherwise (`4`, `N + 1`, `.B`). A name reached through a named import, `J.Key`, with no `(` after it, is an `Expression` there, as `Mode.B` is, for the checker to say which of the two it is; with its own arguments, `J.Box(int)`, it is a `Type`. `size_of(...)` and `type_info(...)` are expressions there, as everywhere (sections 5.16, 5.19).

A type name is a built-in type's name, a struct's, a union's, an enum's or a type alias's (section 3.22), or one of a module's, written through a named import's name, `J.Value` (section 2.14). A name declared as something else, written where a type goes, is `'foo' is not a type` (but nothing more for a constant whose own declaration has a mistake that leaves it with no type, section 3.22); a name declared nowhere is `unknown type 'foo'`, unless a `#load` has failed (section 2.13), a top-level `#if`'s condition has an error (section 4.9) or a block comment is never closed (section 9.2). The built-in type names always mean the built-in types: a struct, a union, an enum or a type alias cannot be called `u8` (`'u8' is a built-in type`). Other declarations may use those names, hiding nothing of the types: a variable may be called `int`, and `int` is still the type wherever a type is written (where a value goes, the variable hides the type, section 5.20).

**Type identity.** Two types are the same type when they are the same built-in type, the same struct declaration, the same union declaration or anonymous member (section 3.19), the same enum declaration (two structs, unions or enums declared alike are two types), instances of the same generic struct with the same arguments (section 3.23), or are made the same way from the same types: `*T` and `*U` when `T` and `U` are the same, `[N]T` and `[M]U` when `N` equals `M` and `T` and `U` are the same, `[]T` and `[]U` when `T` and `U` are the same, `[..]T` and `[..]U` when `T` and `U` are the same, and two procedure types when their parameter types, their result types and their `#c_call` marks are, and both take a `..T` last or neither does (section 3.15). `float` is the same type as `float32`. `int` and `s64` are different types with the same size and representation; each converts implicitly to the other (section 3.13).

### 3.2 Integer types

| Type | Size (bytes) | Range |
|---|---|---|
| `s8` | 1 | -128 to 127 |
| `s16` | 2 | -32768 to 32767 |
| `s32` | 4 | -2147483648 to 2147483647 |
| `s64` | 8 | -9223372036854775808 to 9223372036854775807 |
| `int` | 8 | the same as `s64` |
| `u8` | 1 | 0 to 255 |
| `u16` | 2 | 0 to 65535 |
| `u32` | 4 | 0 to 4294967295 |
| `u64` | 8 | 0 to 18446744073709551615 |

Signed integers are two's complement. Each integer type's alignment is its size. Arithmetic is done at the width of the operands' type and wraps (section 5.3); there is no promotion to a wider type.

### 3.3 Float types

`float32` and `float64` are IEEE 754's binary32 and binary64, C's `float` and `double`: 4 and 8 bytes, aligned to their size. `float` is `float32` itself under a second name, and messages call it `float32`. Arithmetic and comparisons follow IEEE 754 exactly, with round-to-nearest-even; infinities and NaN are ordinary values (section 5.3).

### 3.4 bool

`bool` has two values, `true` and `false`. It is 1 byte, aligned to 1, stored as 1 or 0, C's `_Bool`. Reading a `bool` from memory treats any byte but 0 as `true`, so a byte written by C or reached through a cast always reads as a defined `bool`.

`bool` is not an integer and not a number: no arithmetic takes it, it has no order, and it converts to and from nothing implicitly. A condition must be a `bool` (section 6.5).

### 3.5 Pointer types

`*T` is the type of a pointer to a value of type `T`: 8 bytes, aligned to 8, holding an address. Any pointer may be null. A pointer is made by taking an address, `*x` (section 5.13), by arithmetic on a pointer (section 5.14), by a cast (section 3.14), or by a C function.

`null` is the pointer to nothing. It is a constant with a type of its own, which converts to every pointer type, to every procedure type (the procedure value that names no procedure, section 3.15) and to nothing else: `p : *int = null;`. On its own, with no pointer type to take, it is an error: `x := null;` is `null needs a pointer type, as in p : *int = null;`.

`*void` is a pointer to anything, C's `void *`. It converts implicitly to and from every pointer type. It cannot be dereferenced (`can't dereference a '*void'; cast it to a pointer to something first`), indexed, or moved by arithmetic, since what it points at has no size. Any other pointer converts to another pointer type only through a cast, but a `*S` converts to a `*B` when the struct `S` holds a `B` through `using` fields (section 3.21).

### 3.6 Array types

`[N]T` is an array of `N` values of type `T`, one after another in memory. `N` must be an integer constant (section 5.9) from 0 up: otherwise `an array's count must be an integer, not 'float32'`, `an array's count must be known while compiling` or `an array's count can't be negative (-1)`, at `N`. `T` may be any type but `void`.

An array's size is `N` times the size of `T`, its alignment that of `T`. `[0]T` has size 0. An array is a value: assigning it, passing it or returning it copies all its elements.

An array has two members (section 5.12): `.count`, its `N`, an untyped integer constant, and `.data`, a `*T` to its first element.

### 3.7 View types

`[]T` is a view: a count of values of type `T` and a pointer to the first of them, which lie elsewhere in memory. A view is laid out as the struct `{ count: int; data: *T; }`, in that order: 16 bytes, aligned to 8. Its two fields are its members `.count` and `.data` (section 5.12), and may be assigned to. A zeroed view has count 0 and data null, and is empty.

An array converts implicitly to a view of its elements (section 3.13), and so does a resizable array, which starts as a view does (section 3.17). Copying a view copies the count and the pointer, not the elements.

### 3.8 string

`string` is a view of bytes: laid out as `[]u8`, `{ count: int; data: *u8; }`, 16 bytes aligned to 8, with the members `.count` and `.data`. A string is not ended by a zero byte, and its bytes may be any bytes. `string` and `[]u8` are different types that a cast turns into each other (section 3.14).

A string literal is a `string` whose count is the number of bytes it stands for and whose data points at those bytes, which the program holds as read-only constant data, followed by a zero byte that the count does not include. Because of that zero, a string literal also converts implicitly to `*u8`, the type C uses for a string, so it can be passed to C. So does a string constant, `NAME :: "rig";` (section 4.2), which holds a literal, and so does a string field or element of constant data that holds a literal, such as `C.name` for a struct constant `C` (section 5.9), and so does a `#run`'s string, whose bytes are baked into a literal (section 7.8): each converts as its literal does, to the literal's bytes. One that a literal leaves out holds no literal: it is the empty string, whose data is null, and does not convert. A cast does not: `cast(string) "hi"` is a string like any other. Any other `string` does not: `a value of type 'string' doesn't convert to '*u8' implicitly; its .data may not end with a zero`. A string constant, like any string, becomes a `[]u8` by a cast (section 3.14), a view of the same bytes.

A literal's bytes are read-only memory, and so are a string constant's, which are its literal's. Writing them (`s := "abc"; s[0] = 65;`, or through `cast([]u8) NAME`) is a memory error that no check catches. Assigning to a string constant's byte directly, `NAME[0] = 65;`, is refused: `can't assign to 'NAME': it's a constant` (section 5.1).

### 3.9 Struct types

A struct type is declared at the top level with its fields, each a name and a type (section 4.5):

```rig fragment
Vec2 :: struct { x: float; y: float; }
```

A struct's layout is C's: its fields lie in memory in the order declared, each at the next offset that is a multiple of its own alignment. The struct's alignment is the largest of its fields' alignments (1 when it has no fields), and its size is the end of its last field rounded up to a multiple of its alignment, so that every element of an array of the struct stays aligned. A struct with no fields has size 0.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

S :: struct { a: u8; b: s32; c: u8; }   // a at 0, b at 4, c at 8

main :: () {
    if size_of(S) == 12 { puts("S is 12 bytes"); }
}
```

```text
S is 12 bytes
```

A field's type may be any type but `void`, but a struct cannot hold itself by value, directly or through other structs or arrays: that is `'Node' contains itself; it can hold a pointer to itself, *Node`. Anything behind a pointer, in a view or in a resizable array lies elsewhere, so `*Node`, `[]Node`, `[..]Node` (section 3.17), `[2]*Node` and `*[2]Node` are all allowed as fields of `Node`. A struct whose size would depend on itself through a constant or a global, as in an array count, is `'S' is defined in terms of itself`, and so is one whose array count runs code describing it, behind a pointer too, which needs its layout first (section 7.8).

A struct value is copied whole by assignment, as an argument and as a result, to and from C too, where it is passed by value as the C struct of its layout (section 7.6). Structs are compared by no built-in operator; a program may declare `==` for one, and any other operator (section 7.13).

A struct may have anonymous members among its fields, `union { ... };` and `struct { ... };`, each a field with no name whose own fields the struct reaches as its own (section 3.19). It may also take in another struct's fields with a `using` field, `using entity: Entity;`, a field as any other whose struct's fields it reaches as its own too, `p.position` for `p.entity.position` (section 3.21).

### 3.10 void

`void` names no value. It appears only as the target of a pointer, `*void` (section 3.5); anywhere else it is `'void' is only a pointer's target, as in *void`. A procedure that returns nothing has no `->` in its signature rather than a `void` result.

### 3.11 Size and alignment

| Type | Size | Alignment |
|---|---|---|
| `s8`, `u8`, `bool` | 1 | 1 |
| `s16`, `u16` | 2 | 2 |
| `s32`, `u32`, `float32` | 4 | 4 |
| `s64`, `u64`, `int`, `float64` | 8 | 8 |
| `*T` | 8 | 8 |
| `[N]T` | N × size of T | alignment of T |
| `[]T`, `string` | 16 | 8 |
| `[..]T` | 40 | 8 |
| struct | section 3.9 | section 3.9 |
| union | section 3.19 | section 3.19 |
| tagged union | section 3.20 | section 3.20 |
| enum | its integer type's | its integer type's |
| procedure type | 8 | 8 |

`size_of(T)` gives a type's size in bytes (section 5.16).

No type may be larger than 2^40 bytes. A larger array type is `'[1099511627777]u8' is too big`, at its `[`; a larger struct, union or tagged union is `'Huge' is too big`, at its name. A program's variables have less room than that: section 9.4 says how much.

### 3.12 Untyped constants

Numeric literals and arithmetic on them have no fixed type until they meet one.

- An **integer literal** whose value is at most 9223372036854775807 (the largest `int`) is an untyped integer constant. A larger literal has type `u64`. The one exception is `-9223372036854775808`: `-` applied directly to the literal `9223372036854775808` (parentheses around the literal allowed) is the untyped constant for `int`'s most negative value; `-` applied directly to any larger literal is `constant overflows 'int'`.
- A **float literal** is an untyped float constant, whose value is a double.
- **Arithmetic on untyped constants** is exact and stays untyped. Untyped integer arithmetic must stay within `int`'s range, or it is `constant overflows 'int'`. When an untyped float takes part, the result is an untyped float, computed in double precision with any untyped integer converted to a double (`1 + 0.5` is the untyped float 1.5). An operation on finite untyped floats whose result is infinite is `constant overflows 'float64'`, except a division by zero, which gives an infinity or NaN.
- A **constant declared from an untyped constant** (`N :: 5;`) is untyped too, and meets types as a literal does.

Where an untyped constant meets a type, in a declaration with a type, an assignment, an argument, a return, a field or element of a literal, or an operand of an operator whose other operand is typed, it takes that type (`Any` aside, below):

- An untyped integer takes any integer type whose range holds its value, or any float type (it is converted to the nearest value of that type). A value outside the range is `300 doesn't fit in 'u8'`. The untyped `0` also takes any `enum_flags` type, as its empty set; no other number takes an enum type (section 3.18).
- An untyped float takes any float type. Taking `float32`, its value must be within `float32`'s range (`1e+300 doesn't fit in 'float32'`, the value written as C's `%g` writes it) and is rounded to it. An untyped float never becomes an integer implicitly: `x : int = 1.5;` is `a value of type 'float32' doesn't convert to 'int' implicitly`.

Where it meets no type, as in `x := 5;`, an untyped integer becomes an `int` and an untyped float a `float32`. For that reason messages name an untyped integer `int` and an untyped float `float32`. It takes its default type too where it meets `Any`, which holds a value of any type, a cast to `Any` included: `a : Any = 1.5;` and `cast(Any) 1.5` hold a `float32` (section 3.16). One place differs: passed to a variadic foreign procedure after its parameters, where C receives a `double`, an untyped float becomes a `float64` (section 7.6).

Three other kinds of value take their type from where they are used:

- `null` takes the pointer type or procedure type it meets (sections 3.5, 3.15);
- a compound literal written without its type, `.{...}` or `.[...]`, takes the struct, array or view type it meets, or the type of a cast around it, but not `Any` (section 5.17);
- a member written without its enum, `.FREE`, takes the enum type it meets, as `.{...}` takes a struct type, and is that enum's member; it also takes the type of the other side of `==` or `!=` from an enum value, and of the other operand of `| & ^` from a flags value (section 3.18).

None has a default type: with nothing to take a type from, each is an error, and a literal without its type, or a member without its enum, that meets `Any` has nothing to take one from either (sections 5.17, 3.18). The exceptions are two places where `null` is a `*void`: passed to a variadic foreign procedure after its parameters, as C's `NULL` (section 7.6), and meeting `Any` (section 3.16).

### 3.13 Implicit conversions

A value converts implicitly to another type only in these cases:

- An untyped constant to a type it can take (section 3.12).
- An integer type to another integer type that holds every one of its values: the same signedness and at least as wide, or unsigned to a wider signed type. So `u8` converts to `u16`, `s16`, `u64` and `int`, but not to `s8`; `int` and `s64` convert to each other.
- `float32` to `float64`.
- `null` to any pointer type and any procedure type.
- `*void` to any pointer type, and any pointer type to `*void`.
- A `*S` to the `*B` that the struct `S` holds through value `using` fields, at any depth: a `*Player` to a `*Entity`, moved to its `entity` field (section 3.21).
- A procedure value to its own procedure type only: the same parameter types, result types, `#c_call` mark and `..T` last parameter or none (section 3.15).
- `[N]T` to `[]T`, a view of the array's `N` elements (section 5.17 says which memory the view points at).
- `[..]T` to `[]T`, a view of the resizable array's elements, its `count` of them at its `data`, read where it converts (section 3.17).
- A string literal, or a string that is constant data holding one (a string constant, a string field or element of constant data, or a `#run`'s string), to `*u8` (section 3.8).
- `.{...}` to a struct type, and `.[...]` to an array or view type (section 5.17).
- A member written without its enum, `.FREE`, to its enum type, and the untyped `0` to an `enum_flags` type (section 3.18).
- Any value to `Any`, Preload's struct of the value's address and its type's description; a value of type `Any` converts as itself (section 3.16).

Nothing else converts implicitly: not an integer to a narrower integer, not between integers and floats, not `float64` to `float32`, not between `bool` and any number, not between an enum and an integer or another enum, not between pointers to different types other than through `*void` and `using` fields, and not between procedure types, nor between a procedure value and a pointer. Such a value is `a value of type 'int' doesn't convert to 'float32' implicitly`. A value always converts to its own type.

Implicit conversions happen wherever a value goes into something of a known type: a variable's declaration with a type, an assignment, an argument, a return, a field or element of a compound literal, and a binary operator's operands (section 5.3).

### 3.14 Casts

```ebnf
Cast = "cast" [ "," "trunc" ] "(" Type ")" Unary .
```

`cast(T) e` converts the value of `e` to type `T`. `cast,trunc(T) e` is C's integer conversion. A cast is a prefix operator, binding as `-` does (section 5.2): `cast(u8) a / b` is `(cast(u8) a) / b`. The only modifier is `trunc`; any other name there is `unknown cast modifier 'foo'; the one there is is 'trunc'`.

`cast(T) e` does the following, by the types of `e` and `T`:

| From | To | Result |
|---|---|---|
| any type | a type it converts to implicitly (its own included) | the implicit conversion (section 3.13), except for an untyped float (below); `cast(Any) e` converts a value of any type, a pointer and a procedure value included (section 3.16), and `cast(*Entity) p` of a `*Player` is moved to its `entity` field, as where it converts implicitly (section 3.21) |
| integer | integer | the same number. If `e` is a constant, a value outside `T`'s range is the compile-time error `300 doesn't fit in 'u8'`, at the cast; otherwise the value is checked at run time (section 8.3). |
| enum or integer | integer or enum, not two enum types | the integer cast between their integer types, checked the same way (`300 doesn't fit in 'Small'`); a value no member has is allowed (section 3.18) |
| `bool` | integer | 1 for `true`, 0 for `false` |
| integer or float | float | the nearest value of `T`, ties to even (`float32` to `float64` is exact) |
| float | integer | the value truncated toward zero, saturated to `T`'s range: a value above `T`'s largest gives its largest, a value below its smallest gives its smallest, NaN gives 0. No runtime check. |
| pointer | pointer | otherwise the same address: `cast(*Player) pe` of a `*Entity` included, and `cast(*Entity) cast(*void) p` |
| pointer | `int`, `s64`, `u64` | the address as a number |
| `int`, `s64`, `u64` | pointer | the number as an address |
| `string` | `[]u8` | the same view (same count, same data) |
| `[]u8` | `string` | the same view |
| procedure value | `*void` | the procedure's address (section 3.15) |
| `*void` | procedure type | the address as a procedure value of that type |

Any other cast is an error:

- a number to `bool`: `can't cast 'int' to 'bool': compare instead, as in x != 0`;
- a procedure value to anything but its own type, `*void` and `Any`, or anything but `*void` and `null` to a procedure type: `can't cast '(int) -> int' to '(s32) -> s32'; a procedure value casts only to and from *void`;
- a pointer to any type but a pointer, a 64-bit integer or `Any`, or a number or `bool` to a pointer: `can't cast '*int' to 'u32'; a pointer casts to another pointer or to a 64-bit integer`;
- one enum type to another: `can't cast 'Small' to 'Mode'` (`cast(Mode) cast(int) s` says what is meant);
- anything else: `can't cast 'string' to 'int'`.

`cast,trunc(T) e` takes an integer and gives an integer, and nothing else (`cast,trunc only takes integers`); an enum counts as its integer type here, as in a checked cast, and between two enum types it is `can't cast 'Small' to 'Mode'`, as a checked cast is. It never fails: narrowing keeps the low bits, widening extends by the sign of `e`'s type (sign extension from a signed type, zero extension from an unsigned one), and between types of the same width the bits are kept and read by `T`'s sign. So `cast,trunc(u8) 300` is 44 and `cast,trunc(s8) 200` is -56.

A cast of a constant is a constant of type `T`, folded by the same rules: `cast(s32) 1e30` is 2147483647. In a cast, an untyped integer operand is an `int` first, and an untyped float operand a `float64`. So a cast of an untyped float to `float32` rounds from the double, and a value beyond `float32`'s range becomes an infinity: `cast(float32) 1e300` is infinity, where the implicit conversion in `x : float32 = 1e300;` is an error. `cast(Any) e` is the exception to both: it is the conversion to `Any` (section 3.16), which makes no constant and gives an untyped constant its default type, so `cast(Any) 1.5` holds a `float32`, as `a : Any = 1.5;` does.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    big : int = 300;
    if cast,trunc(u8) big == 44 { puts("trunc keeps the low bits"); }
    f := -2.75;
    if cast(int) f == -2 { puts("toward zero"); }
    huge : float64 = 1e30;
    if cast(s32) huge == 2147483647 { puts("saturated"); }
    yes := true;
    if cast(u8) yes == 1 { puts("true is 1"); }
}
```

```text
trunc keeps the low bits
toward zero
saturated
true is 1
```

A checked cast that loses information stops the program:

```rig runtime-error
main :: () {
    n : int = 300;
    b := cast(u8) n;
}
```

```text
example.rig:3:10: runtime error: the value doesn't fit in 'u8'
```

### 3.15 Procedure types

```ebnf
ProcType    = "(" [ ProcParam { "," ProcParam } ] ")" [ "->" ProcResults ] [ "#c_call" ] .
ProcParam   = [ identifier ":" ] [ ".." ] Type .
ProcResults = Type | "(" Type { "," Type } ")" .
```

A procedure type is the type of a **procedure value**, which names a procedure that can be called through it (section 5.10). It is written as a procedure's signature (section 7.1) with no body: `(int, int) -> int` takes two `int`s and returns an `int`. The parameters' names are optional and are not part of the type, so `(a: int, b: int) -> int` and `(int, int) -> int` are the same type. A procedure type with no results has no arrow: `(int)` takes an `int` and returns nothing, and `()` takes nothing and returns nothing. Several results are written in parentheses, `(int) -> (int, int)`, since a type ends at a `,`: so a procedure type can be written anywhere a type goes, a parameter list included, `process :: (f: (int) -> int, x: int) -> int`. After a `->`, parentheses followed by another `->` are a procedure type, the one result (`() -> (int) -> int` returns a `(int) -> int`), and any other parentheses hold the results (`() -> (int)` returns an `int`). A `#c_call` at the end marks the procedure type it ends, the innermost one: in `() -> (int) -> int #c_call` it is the result's. A procedure type's last parameter may be written `..T`, the type of a variadic procedure whose last parameter is `name: ..T` (section 7.2): `(first: int, rest: ..int) -> int` has the type `(int, ..int) -> int`. Its `..T` is the last parameter (`'..' must be the last parameter`, at the `..`): a signature's parameters after its `..T` one take only their default values (section 7.2), which a procedure type doesn't keep. C's bare `..` has no place in a procedure type, since a procedure that takes it can't be a value (below): `a procedure type can't take '..': a procedure that takes C's '..' can't be a value`. A procedure type carries no default values (section 7.2), so a call through a value gives every argument (section 5.10), and a parameter in it has no `=`: `(a: int = 1) -> int` is `a procedure type can't have default values`, at the `=`.

A procedure type goes wherever a type goes: a variable's, a constant's, a parameter's, a result's, a struct field's, an array's or a view's elements (`[4](int) -> int`), a pointer's target, a cast's, `size_of`'s and `type_info`'s. Its `(` is a level of the type, as a `*` is (section 9.4).

**Identity.** Two procedure types are the same type when their parameter types are the same, in order, their result types are the same, in order, both are marked `#c_call` or neither is, and both take a `..T` last or neither does. So `(int, ..int) -> int` is not `(int, []int) -> int`, though its last parameter is a `[]int` in the procedure's body, and neither converts to the other. Messages write a procedure type in that form, with no names: `(int, int) -> int`, `(int) -> (int, int)`, `(*void, *void) -> s32 #c_call`, `(int, ..int) -> int`, `()`.

**Values.** A procedure value is the address of a procedure's code: 8 bytes, aligned to 8, as a pointer is (section 3.11). A procedure's name used other than in a call is its value, whose type is its signature's: with `add :: (a: int, b: int) -> int { ... }`, `f := add;` gives `f` the type `(int, int) -> int`. A procedure with default values (section 7.2) is a value of its signature's type too, which keeps none of them: with `repeat :: (s: *u8, times: int = 2) { ... }`, `f := repeat;` gives `f` the type `(*u8, int)`, and `f("ho")` is `'f' takes 2 arguments, but 1 was given`. A constant may name a procedure, `OP :: add;`, and then stands for it wherever it is used, calls included (section 4.2), and a constant's data may hold procedure values as fields or elements, as `OPS` does below. A global variable may hold one (section 4.3). A variadic Rig procedure is a value too, of a type that says its `..T`, and a call through it gathers and spreads its `..` arguments as a direct call does (section 5.10). One with parameters after its `..T` one is not, since a call through a value could never fill them: `'log' can't be a value: its parameters after '..' take only their default values, which a procedure type doesn't keep`. A foreign procedure's value has a `#c_call` type (section 7.6), and a variadic foreign procedure, declared with C's bare `..`, cannot be a value, since no procedure type can say C's `..`: `'printf' can't be a value: it takes C's '..', which no procedure type can say`. Nor can `main` (section 7.4), which C calls as a function taking `argc` and `argv` and returning an `int`, none of which its type says: `'main' can't be a value: it's where the program starts`. Nor has a generic procedure a procedure type, being none of its instances until a call says which (section 7.11): `'max' is generic; call it, or wrap one instance in a procedure`.

A procedure value may be **null**, naming no procedure: `null` converts to every procedure type, and a procedure-typed variable or field that is zeroed is null (section 4.3). Calling a null procedure value is a runtime error (section 8.4).

**Comparisons.** `==` and `!=` compare two procedure values of the same type, or one with `null`, as addresses: a procedure's value is equal to itself and to no other procedure's (section 5.6). Values of two different types are not compared (`mismatched types '(int, int) -> int' and '(int) -> int' for '=='`). A procedure value has no order (`'<' needs numbers, not '(int, int) -> int'`) and takes no arithmetic (`'+' needs numbers, not '(int, int) -> int'`).

**Conversions.** A procedure value converts implicitly only to its own type (section 3.13). A value of another signature is `a value of type '(int, int) -> int' doesn't convert to '(int) -> int' implicitly`, and as an argument `argument 1 of 'apply' has type '(int) -> int', which can't be converted to '(int, int) -> int'`: a procedure is only ever called as its own signature says. The one explicit conversion is to and from `*void`, the address as C stores a callback: `cast(*void) f` and `cast((int) -> int) p` (section 3.14). Without the cast, the message says to write it: `a value of type '(int, int) -> int' doesn't convert to '*void' implicitly; cast it with cast(*void)`, and the other way `...; cast it with cast((int, int) -> int)`. Every other cast with a procedure type is an error, between two procedure types included: `can't cast '(int) -> int' to '(s32) -> s32'; a procedure value casts only to and from *void`. Through `*void`, the program must cast back to the procedure's own type before calling it.

**`#c_call`.** A procedure declared with `#c_call` is one that C can call (section 7.6), and its type is marked `#c_call` too: `compare :: (a: *void, b: *void) -> s32 #c_call { ... }` has the type `(*void, *void) -> s32 #c_call`. That type is not the type without the mark, and neither converts to the other: `a value of type '(*u8) -> s32 #c_call' doesn't convert to '(*u8) -> s32' implicitly; #c_call is part of the type, as in '(*u8) -> s32 #c_call'`, and, the other way, a Rig procedure passed where C expects a callback is `argument 4 of 'qsort' has type '(*void, *void) -> s32', which can't be converted to '(*void, *void) -> s32 #c_call'; mark 'compare' #c_call for C to call it`. A `#c_call` type's parameters and result are what C takes, as a foreign procedure's are (section 7.6), so it takes no `..T`, whose view C can't pass: `a #c_call procedure can't take '..int'`, at the `..`. A struct, a union or a tagged union among them is the C struct or union of its layout, which a call through a value of the type passes by value as C does, and it may be named before its layout is known, as in `Node :: struct { visit: (n: Node) -> int #c_call; }`. The mark also says whether the procedure takes the context (section 7.10): a type without it is one of a Rig procedure that is given its caller's context, which a call through a value of it passes as a direct call does, and a `#c_call` type's procedure is given none, as C passes none.

A procedure value holds no data besides the address: Rig has no closures. Procedures are declared only at the top level and capture nothing; a procedure that needs some state takes it as a parameter, as C passes a `void *user_data` beside a callback.

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

add :: (a: int, b: int) -> int { return a + b; }
mul :: (a: int, b: int) -> int { return a * b; }

Op :: struct { symbol: *u8; run: (int, int) -> int; }

OPS :: Op.[.{"+", add}, .{"*", mul}];

apply :: (f: (int, int) -> int, a: int, b: int) -> int { return f(a, b); }

main :: () {
    for OPS { printf("6 %s 7 = %lld\n", it.symbol, it.run(6, 7)); }
    f : (int, int) -> int;
    if f == null { f = mul; }
    printf("%lld %d\n", apply(f, 3, 4), f == mul);
    p := cast(*void) f;
    g := cast((int, int) -> int) p;
    printf("%lld\n", g(5, 5));
}
```

```text
6 + 7 = 13
6 * 7 = 42
12 1
25
```

### 3.16 Type information and Any

A program can find out, while it runs, what type a value has. `type_info(T)` (section 5.19) gives a `*Type_Info`, the address of a **description** of type `T`, laid out as structs the program reads as it reads any data, and an `Any` pairs a value's address with its type's description. Every value converts to `Any` implicitly (below), so a procedure that takes an `Any` takes a value of any type and finds out what it is. This is Jai's type information, trimmed to Rig's types. The structs, their tags and `Any` are Preload's (section 2.14), so every program has them:

```text
Type_Info_Tag :: enum { INTEGER; FLOAT; BOOL; STRING; POINTER; PROCEDURE; VOID; STRUCT; ARRAY; ENUM :: 11;
                        TAGGED_UNION :: 32; }

Type_Info :: struct { tag: Type_Info_Tag; size: int; alignment: int; }

Type_Info_Integer   :: struct { using info: Type_Info; signed: bool; }
Type_Info_Pointer   :: struct { using info: Type_Info; pointer_to: *Type_Info; }
Type_Info_Procedure :: struct { using info: Type_Info; parameter_types: []*Type_Info;
                                result_types: []*Type_Info; is_c_call: bool; is_variadic: bool; }
Type_Info_Struct    :: struct { using info: Type_Info; name: string; members: []Type_Info_Struct_Member;
                                is_union: bool; parameters: []Any; }
Type_Info_Struct_Member :: struct { name: string; type: *Type_Info; offset: int; }
Type_Info_Array     :: struct { using info: Type_Info; element_type: *Type_Info; array_kind: Array_Kind;
                                count: int; }
Array_Kind :: enum { FIXED; VIEW; RESIZABLE; }
Type_Info_Enum      :: struct { using info: Type_Info; name: string; underlying: *Type_Info; is_flags: bool;
                                names: []string; values: []s64; }
Type_Info_Tagged_Union :: struct { using info: Type_Info; name: string; tag_type: *Type_Info; tag_offset: int;
                                   members: []Type_Info_Struct_Member; }

Any :: struct { type: *Type_Info; value_pointer: *void; }
```

**The descriptions.** Every description starts with a `Type_Info`: its `tag` is the type's kind, a member of the enum `Type_Info_Tag` (section 3.18), numbered as Jai's tags are (`ENUM` is Jai's 11, the numbers between being kinds of Jai's that Rig doesn't have; `TAGGED_UNION`, a kind Jai doesn't have, is 32, past every number Jai uses), and its `size` and `alignment` are the type's, in bytes (section 3.11), `void`'s being 0 and 1. A kind with more to say has a struct of its own, whose first field, `using info: Type_Info;`, is that `Type_Info` (section 3.21), so the kind's tag, size and alignment are read as its own, `t.size`, and through `info` still, `t.info.size`. A `*Type_Info` whose tag says the kind is cast to the kind's struct, `cast(*Type_Info_Struct) t` when `t.tag == .STRUCT`, and a pointer to a kind's struct converts to a `*Type_Info` implicitly, the same address, `info` being at offset 0 (section 3.21).

- **Integers**, `s8` to `u64` and `int` (`.INTEGER`): a `Type_Info_Integer`, whose `signed` says whether the type is signed.
- **Floats, `bool`, `string` and `void`** (`.FLOAT`, `.BOOL`, `.STRING`, `.VOID`): a plain `Type_Info`. A float's `size` says which float it is. A `string` has a tag of its own, and is not described as a view of `u8` (section 3.8). `void`'s description describes what a `*void` points at (section 3.10).
- **Pointers** (`.POINTER`): a `Type_Info_Pointer`, whose `pointer_to` is the description of what it points at, `void`'s for a `*void`.
- **Arrays, views and resizable arrays** (`.ARRAY`) share a `Type_Info_Array`: `element_type` is the elements' description, `array_kind`, a member of the enum `Array_Kind`, is `.FIXED` for an array `[N]T`, `.VIEW` for a view `[]T` and `.RESIZABLE` for a resizable array `[..]T` (section 3.17), in Jai's order, and `count` is the array's `N`, or -1 for a view or a resizable array, whose count is its value's. A resizable array's `size` is 40 (section 3.11).
- **Structs and unions** (`.STRUCT`): a `Type_Info_Struct`, whose `name` is the struct's or the union's declared name, a generic struct's instance's its name, `Map(string, int)` (section 3.23), whose `members` are its fields in order, none for a struct with none, whose `is_union` says whether it is a union (section 3.19), whose members are all at offset 0, and whose `parameters` are a generic struct's instance's arguments, in the order the generic declares its parameters, an `Any` each: a type as its description, an `Any` of type `*Type_Info` whose `value_pointer` points at the type's `*Type_Info`, and a constant as its value, an `Any` of the constant's type, `int` for `N: int`, `string` for `S: string`. Any other struct's `parameters` are empty. An instance made through its generic's `#modify` block (section 7.12) is described by the arguments the block left, its name and its `parameters` alike: a `Box(u8)` whose block makes `u8` an `int` is `Box(int)`, whose argument describes `int`. Each member is a `Type_Info_Struct_Member`: the field's `name`, its type's description, `type`, and its `offset`, in bytes from the struct's start (section 3.9). An anonymous member (section 3.19) is a member whose `name` is empty, and whose `type` describes its anonymous union or struct: a `Type_Info_Struct` whose `name` is empty too, with its own `is_union` and `members`. Each anonymous member's type is a type of its own, with a description of its own.
- **Procedure types** (`.PROCEDURE`, section 3.15): a `Type_Info_Procedure`, whose `parameter_types` and `result_types` are the descriptions of its parameters' types and of its results', in order. `is_c_call` says whether it is marked `#c_call`, and `is_variadic` whether its last parameter is a `..T`, which `parameter_types` describes as a `[]T`, its type in the procedure's body (section 7.2).
- **Enums**, `enum` and `enum_flags` types (`.ENUM`, section 3.18): a `Type_Info_Enum`, whose `name` is the enum's declared name, `underlying` the description of its integer type, whose size, alignment and sign it has, and `is_flags` whether it is an `enum_flags`. Its members are `names` and `values`, in order, none for an enum with none: `names[i]` is a member's name and `values[i]` its value, as 64 bits, sign-extended from a signed integer type and zero-extended from an unsigned one, so a `u64` member above `s64`'s largest value reads as a negative `s64`.
- **Tagged unions** (`.TAGGED_UNION`, section 3.20): a `Type_Info_Tagged_Union`, whose `name` is the tagged union's declared name, `tag_type` the description of its tag's integer type, whose size and sign the tag has, and `tag_offset` the tag's offset, 0 in every Rig tagged union (it is there for a C layout that puts the tag elsewhere). Its `members` are described as a struct's, in order: each one's `name`, its type's description, `void`'s for a member that holds nothing, and its `offset`, the members' one offset past the tag. A value holds `members[tag]`, its tag read at `tag_offset`, when the tag is one of theirs.

Laid out as section 3.9 says, `Type_Info` is 24 bytes, `Type_Info_Integer` and `Type_Info_Pointer` 32, `Type_Info_Procedure` 64, `Type_Info_Struct` 80, `Type_Info_Struct_Member` 32, `Type_Info_Array` 48, `Type_Info_Enum` 88, `Type_Info_Tagged_Union` 72 and `Any` 16, each aligned to 8. `Type_Info_Tag` and `Array_Kind` are enums over `int`, so a `tag` and an `array_kind` are 8 bytes.

**One description per type.** Types that are the same type by section 3.1's identity have one description, at one address, so `a.type == type_info(int)` tells types apart by their descriptions' addresses. `int` and `s64` are two types, with two descriptions, the same in all but their addresses; `float` is `float32`, with one. A description points at the descriptions of the types it is made of, so a struct that holds a pointer to itself (`Node :: struct { next: *Node; }`) is described by pointing back at its own description: the descriptions are cyclic, not infinite.

**Where they live.** The compiler writes each description into the program's read-only data (section 10.3), once, and only for the types the program uses: those `type_info` names, those of the values it converts to `Any`, and every type their descriptions reach (fields, elements, pointees, a procedure type's parameters and results, an enum's integer type, a tagged union's tag type, and an instance's arguments: each type argument, with `*Type_Info`, the type of the `Any` that holds it, and each constant argument's type). Names are string literals there, and the arrays that the views of members, parameter types, result types, an enum's names and values and an instance's parameters see are read-only too, and so are the values its parameters point at. Writing any of it is a memory error that no check catches (section 8.6). Code run while compiling has descriptions of its own, laid out the same (section 7.8).

**Any.** `Any` is an ordinary struct, so it has a description of its own, a struct named `Any`: its `type` is a value's type's description, and its `value_pointer` the value's address. A value converts to `Any` implicitly wherever a value goes into something of a known type (section 3.13): a variable's declaration with a type, an assignment, an argument, a `..Any` one included (section 5.10), a return, a field or element of a compound literal, and a cast, `cast(Any) e`, which is this conversion for a value of any type, a pointer and a procedure value included (section 3.14).

- **A place** (section 5.1) gives its own address, so the `Any` sees later changes to it, and writing through `value_pointer` changes it. That includes an element of a view and a field reached through a pointer. The place is worked out once, where the conversion is, its checks included (a null pointer, an index out of bounds, section 8).
- **Any other value** (a constant, a parameter, a loop's iterator, a call's result, an operator's, a literal, a procedure's name) is copied into a temporary of the procedure that converts it, and the `Any` points at the copy. The copy is the conversion's own and lasts until the procedure returns, as the temporary a view of a value sees does (section 5.17), so an `Any` kept in a variable may be read after its statement: `a : Any = 7; print("{}", a);`. A conversion that runs again, on a loop's next turn say, may fill the same copy again, so an `Any` kept from an earlier run may see a later run's value. An `Any` of it used after the procedure returns, returned or kept in a global, is a memory error that no check catches (section 8.6), as such a view is.
- **A value of type `Any`** converts as itself, not wrapped in another `Any`: passed on, it holds the value it held.
- **A value with no type of its own** takes one first: an untyped constant takes its default type (section 3.12), `int` for an integer and `float32` for a float, and `null` is a `*void`, as for C's `..` (section 7.6). A compound literal without its type has none to take: `this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}` (`int.[1, 2]` for `.[...]`, section 5.17).
- **What isn't a value** doesn't convert, and keeps its message: `main` (`'main' can't be a value: it's where the program starts`, section 7.4), a variadic foreign procedure (section 3.15), a procedure with parameters after its `..T` one (section 3.15), a `#compiler` procedure (section 7.9), a struct's name (`'Vec2' is a type, not a value`, section 4.5) and a call that returns nothing (`'greet' returns nothing, so it has no value`, section 5.10).

A value converts only to `Any` itself: an `[N]int` doesn't become a `[]Any` (`a value of type '[2]int' doesn't convert to '[]Any' implicitly`), nor a `*int` a `*Any`. Nothing converts from `Any` implicitly (`a value of type 'Any' doesn't convert to 'int' implicitly`): the program reads the value by casting `value_pointer` once `type` says what it is. A constant can't hold a converted `Any`, which holds addresses: `HELD :: Holder.{a = 5};` is `a constant's pointer can only be null or a string literal's address`, at the value converted to `Any` (the `5`, section 4.2). Nor, for now, can a global's value: `any : Any = 7;` is `a global's value must be known while compiling, for now` (section 4.3). And for now the results of a call given to several targets don't convert to `Any`: `a, b = f();` with an `Any` target is `a value of type 'int' doesn't convert to 'Any' implicitly`, at the target (section 6.4).

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

describe :: (a: Any) {
    if a.type == type_info(int) {
        print_string("an int: ");
        print_int((cast(*int) a.value_pointer).*);
    } else if a.type.tag == .STRUCT {
        s := cast(*Type_Info_Struct) a.type;
        print_string(s.name);
        print_string(" with ");
        print_int(s.members.count);
        print_string(" fields");
    }
    print_byte(10);
}

main :: () {
    n := 42;
    describe(n);                 // an int: 42 (n's own address)
    describe(Vec2.{1, 2});       // Vec2 with 2 fields (a temporary)
}
```

The program prints:

```text
an int: 42
Vec2 with 2 fields
```

An `Any` of a place sees the place, and changes it:

```rig
#import "Basic";

as_int :: (a: Any) -> int { return (cast(*int) a.value_pointer).*; }

main :: () {
    n := 1;
    a : Any = n;             // n's own address
    n = 2;
    print_int(as_int(a));    // 2: a sees n change
    (cast(*int) a.value_pointer).* = 3;
    print_string(" ");
    print_int(n);            // 3
    print_byte(10);
}
```

```text
2 3
```

Basic's `print` is `(format: string, args: ..Any)`: the arguments after the format are gathered as `..Any` (section 5.10), and each `{}` in the format takes the next of them, written through its description, so a value of any type can be printed (Basic's README says how):

```rig
#import "Basic";

Vec2 :: struct { x: int; y: int; }

main :: () {
    name := "Ada";
    print("{} is {}, at {}\n", name, 36, Vec2.{1, 2});
}
```

```text
Ada is 36, at {x = 1, y = 2}
```

A generic struct's instance (section 3.23) is described as any struct, named as the instance, and its `parameters` hold its arguments: a type's an `Any` of its `*Type_Info`, a constant's an `Any` of its value:

```rig
#import "Basic";

Ring :: struct (T: Type, N: int) { items: [N]T; }

main :: () {
    info := cast(*Type_Info_Struct) type_info(Ring(u8, 4));
    t := (cast(**Type_Info) info.parameters[0].value_pointer).*;
    print("{}: {} parameters, T's tag {}, size {}, N = {}\n", info.name, info.parameters.count, t.tag, t.size,
        info.parameters[1]);
    print("{}\n", (cast(*Type_Info_Struct) type_info(Type_Info)).parameters.count);
}
```

```text
Ring(u8, 4): 2 parameters, T's tag INTEGER, size 1, N = 4
0
```

### 3.17 Resizable array types

`[..]T` is a **resizable array**: a view's count and data, followed by how many elements its memory holds and the allocator that memory came from, so it grows as elements are added and shrinks as they are removed. It is Jai's resizable array. `T` is any type a view's elements may be, which is any type but `void`: `[..]void` is `'void' is only a pointer's target, as in *void`, at the `void`. Two resizable array types are the same type when their `T`s are (section 3.1).

**Layout.** A resizable array is laid out as Preload's struct `Resizable_Array` (section 2.14), its `data` a `*T`:

```text
Resizable_Array :: struct {
    count: int;           // at 0: how many elements it holds
    data: *void;          // at 8: the first of them
    allocated: int;       // at 16: how many elements data's memory holds
    allocator: Allocator; // at 24: where that memory came from, and goes back to
}
```

It is 40 bytes, aligned to 8 (section 3.11). Its first 16 bytes are a view's (section 3.7), so whatever reads a view's count and data reads a resizable array's. The array **owns** `data`'s memory when `allocated` is above 0 and its elements take bytes. It owns none at 0, and none when `T`'s size is 0, since such elements take no memory at all (below). `Resizable_Array` is the untyped form, `data` a `*void`, which every `[..]T` has whatever its `T`; the compiler takes the `allocator` member's type from its last field. A zeroed resizable array, as a variable declared without a value is (section 4.3), has count 0, data `null`, allocated 0 and an allocator whose procedure is `null`: it is empty, owns no memory and has no allocator yet.

**A value and its view.** A resizable array is a value, an aggregate as a struct is: assigning it, passing it or returning it copies its 40 bytes, not its elements, so two copies share the elements. Growing or freeing one of them leaves the other pointing at memory that may have moved or been given back, a memory error that no check catches (section 8.6), so code that grows an array is given a pointer to it, `*[..]T`, as the built-in procedures are (below). A resizable array parameter is read-only as a view parameter is (section 7.2): its members can't be assigned nor its address taken, but its elements can be assigned, lying elsewhere.

A `[..]T` converts implicitly to the `[]T` of the same `T` (section 3.13): the view of its `count` elements at its `data`, read where the conversion is, so the view doesn't see a later change of the array's count, as `v[f()]` doesn't see `f`'s (section 5.18). It converts so wherever a value goes into a `[]T`: a variable, an assignment, an argument, a return. A cast, `cast([]T) a`, is that conversion, and a spread, `..a`, passes that view as a `..T` parameter's arguments (section 5.10). The view is valid while the array's memory is: once the array grows or is freed, the memory may have moved or been given back, and using the view is a memory error (section 8.6). Nothing converts to a `[..]T` but a `[..]T`: `a value of type '[]int' doesn't convert to '[..]int' implicitly`, `can't cast '[]int' to '[..]int'`, and a literal makes none, `.[1, 2]` meeting one being `a '.[' literal needs an array or a view type, not '[..]int'`. A `*[..]T` is no `*[]T`, and resizable arrays aren't compared (`'==' needs numbers, bools, pointers, procedure values, strings or enums, not '[..]int'`, section 5.6).

**Members** (section 5.12). `.count`, an `int`, and `.data`, a `*T`, are a view's; `.allocated` is an `int`, and `.allocator` Preload's `Allocator`. Each is a place when the array is one (section 5.1), so each can be assigned: a program chooses an array's allocator by setting `.allocator` before it first grows, and gives it elements it holds elsewhere by setting `.data` and `.count` (below). Any other member is `'[..]int' has no field 'size'`. They aren't reached through a pointer, as a view's aren't: on a `*[..]int`, `.count` is `'.count' isn't reached through a pointer, '*[..]int'; write .*.count`, so code given `p`, a `*[..]T`, writes `p.*.count`.

**Indexing and `for`** are a view's. `a[i]` is element `i`, a `T`, checked at the `[` against the count, unless bounds checks are off (sections 8.5, 7.7), and its data not to be null, checks on or off (section 8.4). An element is a place, of a parameter too, since it lies in the memory `data` points at (section 5.11). `for a`, `for * a`, a named iterator and `it_index` go over the elements as over a view's (section 6.8): the count and the data are taken once, before the first iteration, and the data is checked not to be null when the count is above 0. The body may grow the array, and the loop goes on over the elements it had when it started: with room reserved for what the body adds (`array_reserve`, below) they stay where they are, and past that room the loop reads memory that may have moved or been given back, a memory error (section 8.6). A `for` over a `*[..]T` is `'for' needs a range, an array, a view or a string, not '*[..]int'`: in the messages of `for` and of `[]`, a resizable array is one of the arrays.

**Other uses.**

- A struct may hold one, of its own type's elements too, since they lie elsewhere (section 3.9): `Node :: struct { name: string; kids: [..]Node; }`.
- A global variable may be one, zeroed (`numbers : [..]int;`), or hold one zeroed in its value, as a field its value leaves out. It grows as a local does, from the context of the code that first grows it.
- A constant can't hold one, since no literal makes one, but for one zeroed, a field a struct literal leaves out, as a view field may be (section 4.2): with `Holder :: struct { items: [..]int; n: int; }`, `H :: Holder.{n = 2};` is a constant, and `h := H;` gives `h` an empty array that can grow. Any other, that field itself included (`E :: H.items;`), is `a constant can't hold a resizable array; no literal makes one`, at the value.
- A resizable array converts to `Any` as any value does (section 3.16). `type_info([..]T)` describes it as a `Type_Info_Array` whose `array_kind` is `Array_Kind.RESIZABLE` and whose `count` is -1. Basic's `print` writes it as it writes a view, `[1, 2, 3]`.
- A `#run`'s code uses resizable arrays as any code does, their memory being the compile-time world's (section 7.8), and may give a view of one's elements, which is baked as any view is. A `#run`'s result can't hold one, for now, wherever it is in it but in a union's bytes, which are baked as they are (section 7.8): `#run's result holds a resizable array, which can't be baked, for now`, at the `#run`.
- C takes none (section 7.6): a foreign or `#c_call` procedure can't take one (`a foreign procedure can't take a '[..]int'; pass its .data`) or return one, and neither can C's `...`.

**The built-in procedures.** Nine procedures, predeclared (section 2.5), grow and shrink a resizable array. Each takes a pointer to the array first:

| Procedure | What it does |
|---|---|
| `array_add(array: *[..]T, item: T)` | adds a copy of `item` as the last element |
| `array_insert(array: *[..]T, index: int, item: T)` | adds a copy of `item` as element `index`, from 0 to the count, the elements from `index` on moving up one |
| `array_pop(array: *[..]T) -> T` | removes the last element and returns it |
| `array_remove_ordered(array: *[..]T, index: int)` | removes element `index`, the later elements moving down one, so they keep their order |
| `array_remove_unordered(array: *[..]T, index: int)` | removes element `index` by moving the last element into its place, which moves one element rather than all the later ones |
| `array_reserve(array: *[..]T, count: int)` | makes `allocated` at least `count`, growing to exactly `count` when it is more, so that many elements are added without growing again; a `count` within `allocated`, or below 0, does nothing, once the checks below have passed |
| `array_resize(array: *[..]T, count: int)` | makes `count` the array's count, growing to exactly `count` when it is past `allocated`; the elements it adds are zeroed, and shrinking keeps the memory |
| `array_reset(array: *[..]T)` | empties the array, its count 0, keeping its memory for the elements added next |
| `array_free(array: *[..]T)` | gives the memory the array owns back to its allocator: the array is empty, its data `null` and `allocated` 0, and keeps its allocator, so it can grow again from it |

A call of one is checked as a call is (section 5.10), against the signature that the `T` of its first argument's array makes. Its arguments' count is the procedure's (`'array_add' takes 2 arguments, but 1 was given`); then its first argument must be a pointer to a resizable array: `argument 1 of 'array_add' must be a pointer to a resizable array (*[..]T), not '[..]int'`, at the argument. Each other argument converts to its parameter's type, an item to `T` as an argument does (`argument 2 of 'array_add' has type 'string', which can't be converted to 'int'`; `300 doesn't fit in 'u8'` for a `[..]u8`), an index or a count to `int`. None can be spread (`only the arguments of a '..' parameter can be spread, as in f(..values)`). Each is called as a Rig procedure that takes the context (section 7.10), so a `#c_call` procedure calls one only in a `push_context` (`'array_add' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`), and only `array_pop` returns a value: `x := array_add(*a, 1);` is `'array_add' returns nothing, so it has no value`. A built-in procedure is no value: `f := array_add;` is `'array_add' can't be a value: it's built into the language`, and `array_add = f;` is `can't assign to 'array_add': it's a procedure`.

When a call runs, its arguments are worked out left to right, as a call's are (section 5.18), and an item is copied into a temporary of the caller's (or, for a local variable of the element's type whose address the program never takes, which is never one of the array's elements, passed where it is: section 10.5), so an item that is one of the array's own elements (`array_add(*a, a[0])`) is read before the array grows or its elements move. Then, before the work is done, each of these is checked, and a failing check stops the program at the built-in procedure's name (section 8.1):

- the pointer must not be null: `null pointer dereference` (section 8.4);
- unless bounds checks are off (section 7.7), the index must be an element's, as an index into a view must (section 8.5): `array_insert`'s may be from 0 to the count, so it is checked against the count plus one (`index 4 is out of bounds (count 4)` for an insert at 4 into 3 elements), `array_remove_ordered`'s and `array_remove_unordered`'s against the count, and for `array_pop` the last element's index, the count less one, against the count (`index -1 is out of bounds (count 0)` for an empty array);
- for every procedure but `array_reset` and `array_free`, which use no element and only empty the array, what the array says of itself, which a program may have set by hand, bounds checks on or off:
  - its count must not be below 0, since the procedures place and find elements from it: `'array_add' was given an array with a negative count`, naming the procedure. `array_reserve`, which places no element, isn't checked, and where an index is checked a count below 0 fails that check first, as a view's does (section 8.5), so this message is `array_add`'s and `array_resize`'s, and the others' with bounds checks off;
  - its `data` must not be `null` while its count or its `allocated` is above 0, as a view's data is checked (section 8.4): `null pointer dereference`. Such a count says there are elements at `data`, and such an `allocated` that its memory has room, where no memory is, so the procedure stops as indexing such a view would, before it does anything, even where it would read and write nothing (an `array_reserve` within `allocated`, an `array_resize` that shrinks). A zeroed or freed array passes, and so does one whose `data` and `count` were set by hand over elements held elsewhere (below), and one whose elements take 0 bytes, which points at an address that isn't `null` once it grows (below);
  - for `array_pop`, `array_remove_ordered` and `array_remove_unordered`, when the array owns memory, its count must not be past `allocated`, since they read the last element, which would lie past the memory, and a remove moves elements there: `'array_pop' was given an array with more elements than its memory holds`, naming the procedure. The others need no such check: whichever would write past `allocated` grows first, to room for its count;
- `array_resize`'s count must not be below 0, bounds checks on or off: `'array_resize' was given a negative count`.

After the work, an `array_add`, `array_insert`, `array_reserve` or `array_resize` that had to grow the array and was given no memory by the allocator stops the program: `the array's allocator has no memory to give`. With bounds checks off, an index outside the array, or a pop of an empty one, is a memory error that no check catches (section 8.6). So is an array whose `allocated` was set by hand above 0 over memory its allocator didn't give, or above what that memory holds, and one whose `data` and `count` were set by hand over fewer elements than the count says: the checks can't see the memory itself.

**The allocator.** A zeroed array has no allocator. The first time it must grow it takes `context.allocator`, the allocator of the context of the code that grows it (section 7.10), and keeps it, even when that gives no memory: it grows from that allocator, and gives its memory back to it, wherever it is used later and whatever the context is by then. A program chooses another by setting `.allocator` before the array first grows. Memory goes back to the allocator the array holds, so changing `.allocator` while the array holds memory is the program's mistake, a memory error (section 8.6).

**The place.** While a built-in procedure calls the allocator, to grow the array or to give its memory back, `context.allocation_location` is the place of the built-in's name in its call, made as a default `#caller_location` is (section 7.2), and the place before it is put back after, as Basic's `alloc` and `free` do (section 7.10). So an allocator that records where it is asked from names the program's line, `array_add(*numbers, 3)`'s, not Preload's: each call its own, and a loop's call the same each time it grows the array. A built-in takes no place to pass on, for now, so a procedure of the program's own that calls `array_add` for its callers gives its own line, not theirs.

**Growth.** Adding or inserting into a full array, its count at least `allocated`, makes room for the larger of 8 and twice `allocated` elements: doubling means that `n` elements added one at a time are moved about `n` times in all. Past half of `int`'s largest value, the room is `int`'s largest. `array_reserve` and `array_resize` grow to exactly the count they are given. An array that owns no memory is given it with the allocator's `.ALLOCATE`, and one that owns some has it resized with `.RESIZE`, from its `allocated` elements' bytes; room whose bytes are past `int`'s largest asks for `int`'s largest number of bytes, which no allocator gives. `array_free` gives the memory back with `.FREE` and its size, `allocated` elements' bytes, so an allocator that records sizes gets them.

**Owning no memory.** An array whose `data` and `count` a program set by hand, its `allocated` 0, owns no memory: indexing and `for` read its elements where they are, its first growth copies them into memory of its own, from its allocator, leaving them where they were, and grows it to at least its count, and `array_free` gives nothing back for it. Elements of 0 bytes (`[..]Empty`, for a struct with no fields) take no memory at all: growing asks the allocator for nothing, and `data` becomes an address of Preload's that isn't null, so indexing and `for` find the elements, and `array_free` gives nothing back for them.

**Why they are built in.** They were built in before Rig had generic procedures (section 7.11), when no procedure written in Rig could take every resizable array: a parameter had one type, so none took both a `*[..]int` and a `*[..]Vec2`. The other ways didn't work either: a `..T` parameter gathers values of the one `T` its procedure names, and an `Any` says a value's type only at run time, so `array_add(*numbers, "x")` would compile, and 3 added to a `[..]u8` would be an `int`, an untyped constant meeting `Any` taking its default type (section 3.12). Generics can write their signatures now, `array_add :: (array: *[..]$T, item: T)`, and they stay built in all the same (issue #230), since as Preload's generic procedures they would lose two things this section promises. A caller's `#no_abc` turns off their bounds checks (section 7.7), where a procedure's checks are its own body's, the same for every caller. And a check that fails stops the program at the built-in's name in its call, the caller's line, where a procedure's would stop it at its own line in Preload. So the compiler checks each call against its array's `T`, and calls Preload's procedure that does the work, written in Rig: `array_add` calls `__array_add`, and so on for the nine, each given the array as a `*Resizable_Array` and its element's size (section 10.5).

```rig
#import "Basic";

main :: () {
    numbers : [..]int;                 // zeroed: no memory, no allocator yet
    for 1..5 { array_add(*numbers, it * it); }
    array_insert(*numbers, 0, 0);
    last := array_pop(*numbers);
    print("{} {} {}\n", numbers, numbers.count, last);
    total := 0;
    for numbers { total += it; }
    print("{}\n", total);
    array_free(*numbers);
}
```

The program prints:

```text
[0, 1, 4, 9, 16] 5 25
30
```

`numbers` takes `main`'s `context.allocator`, the heap, when its first `array_add` grows it to 8 elements; `print` writes it as a view, and `for` goes over it as over one. `array_free` gives the memory back.

A pop of an empty array is out of bounds:

```rig runtime-error
main :: () {
    a : [..]int;
    x := array_pop(*a);
}
```

```text
example.rig:3:10: runtime error: index -1 is out of bounds (count 0)
```

### 3.18 Enum types

An enum is a type of its own over an integer type, whose values are named by its members, as in Jai. `enum_flags` declares one whose members are flags, sets of bits combined with `| & ^ ~`.

```ebnf
EnumDecl = identifier "::" ( "enum" | "enum_flags" ) [ identifier ] "{" { identifier [ "::" Expression ] ";" } "}" .
```

```rig
#import "Basic";

Mode :: enum { ALLOCATE; RESIZE; FREE; FREE_ALL; }
Small :: enum u8 { A; B :: 5; C; LAST :: C + 3; }
Look :: enum_flags u8 { VISIBLE; SOLID; GLOWING :: 16; FADING; ALL :: VISIBLE | SOLID | GLOWING | FADING; }

main :: () {
    print("{} {} {}\n", cast(int) Mode.FREE_ALL, cast(int) Small.LAST, cast(int) Look.ALL);
    print("{} {}\n", size_of(Mode), size_of(Small));
}
```

The program prints:

```text
3 9 51
8 1
```

**Declaration.** An enum is declared at the top level only, for now, as a struct is (section 4.1), and is usable anywhere, before its declaration too; inside a body, `E :: enum` is `enums can only be declared at the top level, for now`, at the name. The name after `enum` or `enum_flags` is its integer type, one of the integer types of section 3.2 or an alias of one (section 3.22), which is the same as writing the type itself: with `Byte :: u8;`, `enum Byte` is `enum u8`. It is a name alone, so a named import's type goes there through an alias, `Byte :: M.Byte;`. Without a name it is `int`. A C binding writes `enum s32`. Any other type there is `an enum's type must be an integer type, not 'float32'`, at it, and the enum is then over `int`. An enum's size and alignment are its integer type's (section 3.11). An enum may have no members. Each declaration is a type of its own: two enums declared alike are two types (section 3.1). An `#if` among the members is `#if can't be among an enum's members, for now`; anything but a name where a member starts is `expected a member's name, found integer literal`.

**Values.** Each member is a constant. `NAME :: e` sets its value: `e` is a constant expression, known while compiling, that converts to the integer type, as a typed constant's value does (`300 doesn't fit in 's8'`, at it; `the value of constant 'X' isn't known while compiling`). A member without one takes the next value:

- in an `enum`, the value of the member before it plus one, the first member's 0: `Mode`'s members are 0, 1, 2 and 3, `Small`'s 0, 5, 6 and 9;
- in an `enum_flags`, the lowest power of two above the value of every member before it, each read as unsigned at the integer type's width, the first member's 1: `Look`'s members are 1, 2, 16, 32 and 51.

A value past the integer type's range is an error at the member's name: in `Full :: enum u8 { A :: 255; B; }`, `B` is `256 doesn't fit in 'u8'`. Two members may have the same value, but not the same name (`'A' is already declared at PATH:L:C`).

**Inside the body**, each member is, from after its own declaration on, a plain constant of the integer type, named alone: `LAST :: C + 3` and `ALL :: VISIBLE | SOLID | ...` above. An earlier member hides an outer name of the same in the values that follow it. It may be named with its enum too, a constant of the enum (below): in `F :: enum { Q :: 3; P :: cast(int) F.Q + 1; }`, `P` is 4. A member not worked out yet, its own value's included, needs the whole enum, a cycle (section 4.8), and so does a member reached through another declaration: two enums that name each other's members are each worked out whole, so `E :: enum { A :: cast(int) F.B; }` with `F :: enum { B :: 3; C :: cast(int) E.A; }` is `'E' is defined in terms of itself`, though `B` needs nothing of `E`. Outside the body the members are in no scope: `FREE` alone is never `Mode`'s member, but whatever `FREE` names where it is written.

**Naming a member.** `Mode.FREE`, an enum's name, a `.` and a member's name, is the member, a constant of the enum type (section 5.12). `.FREE`, a `.` and a member's name with no enum before it, is a member written without its enum, which takes the enum type it meets, as `.{...}` takes the struct type it meets (section 3.12): in a declaration with a type, an assignment, an argument (a default value's too), a return, a field or element of a compound literal, and a cast around it. It also takes the type of the other side of `==` or `!=` from an enum value, and the type of the other operand of `| & ^` from a flags value. `.A | .B`, `.A | 0` and `~.A` wait for their type together, as `1 | 2` stays untyped, so `f = .A | .B;` takes `f`'s type. `.A | 1` and `.A | 1.5` wait too, and the flags type they meet refuses the `1` or the `1.5` as `f | 1` does: `mismatched types 'Look' and 'int' for '|'; cast one of them`.

```rig
#import "Basic";

Mode :: enum { ALLOCATE; RESIZE; FREE; FREE_ALL; }
Look :: enum_flags { VISIBLE; SOLID; GLOWING; }
Request :: struct { mode: Mode; look: Look; }

next :: (m: Mode) -> Mode {
    if m == .FREE_ALL { return .ALLOCATE; }
    return cast(Mode) (cast(int) m + 1);
}

main :: () {
    m : Mode = .RESIZE;
    m = next(.FREE);
    r := Request.{.FREE, .VISIBLE | .GLOWING};
    f : Look = .SOLID;
    f |= .GLOWING;
    f &= ~.SOLID;
    seen := (f & .GLOWING) != 0;
    same := r.look == .VISIBLE | .GLOWING;
    print("{} {} {} {}\n", cast(int) m, cast(int) f, seen, same);
}
```

The program prints:

```text
3 4 true true
```

`m` is `FREE_ALL`, 3; `f` is `GLOWING` alone, 4, once `SOLID` is set and cleared; and `r.look`, `VISIBLE | GLOWING`, is 5.

A member meeting a type that isn't an enum is `'.FREE' needs an enum type, not 'int'`, at the `.`; an enum without the member is `'Mode' has no member 'FRE'`, at the member's name, whether written `Mode.FRE` or `.FRE`. Where nothing gives it a type, as in `x := .FREE;`, `.A | .B` alone, `.FREE == .RESIZE`, `.FREE == 0` (an untyped constant has no type to give), an operand of any other operator, `Any` and C's `...`:

```rig error
main :: () {
    x := .FREE;
}
```

```text
example.rig:2:10: error: this member's enum isn't known; write it with its enum, as in Mode.FREE
        x := .FREE;
             ^
```

**Conversions.** Nothing converts to or from an enum implicitly (`a value of type 'Mode' doesn't convert to 'int' implicitly`), except the untyped constant `0` to an `enum_flags` type, its empty set: a condition must be a `bool` (section 6.5), so `(f & .GLOWING) != 0` needs it. `cast(T) e` casts between an enum and any integer type, either way, as the integer cast between their integer types does (section 3.14): a constant must fit (`cast(Small) 300` is `300 doesn't fit in 'Small'`), any other value is checked at run time (section 8.3), and `cast,trunc` takes an enum as it takes its integer type. A value no member has is allowed, as in C: `cast(Mode) 7` is a `Mode`. Between two enum types there is no cast (`can't cast 'Small' to 'Mode'`): `cast(Mode) cast(int) s` says what is meant. A value that doesn't fit stops the program at the cast, the message naming the enum:

```rig runtime-error
Small :: enum u8 { A; B; }

main :: () {
    n := 300;
    s := cast(Small) n;
}
```

```text
example.rig:5:10: runtime error: the value doesn't fit in 'Small'
```

**Operators.** `== != < <= > >=` compare two values of the same enum type, as numbers of its integer type, by its sign (section 5.6); a flags value also compares with `0`. `| & ^` take two values of the same `enum_flags` type, or one and `0`, and give that type, and `~` takes one (sections 5.5, 5.8), each wrapping as its integer type does: in the first example's `Look`, an `enum_flags u8` whose `ALL` is 51, `~Look.ALL` is 204. So do `|=`, `&=` and `^=` (section 6.4). No other operator is built in for an enum: `'+' needs numbers, not 'Mode'`, `'|' needs integers, not 'Mode'` for an enum that isn't flags, `mismatched types 'Mode' and 'int' for '=='; cast one of them`. A program may declare one, `operator + :: (m: Mode, n: int) -> Mode` (section 7.13), but can't replace a built-in one: these operands still take the operators above, constants as ever, whatever is declared. Nor does a condition (`the condition of 'if' must be a bool, not 'Mode'`), nor an array's count: `[Mode.FREE]int` is `an array's count must be an integer, not 'Mode'`, and `[cast(int) Mode.FREE_ALL + 1]int` is how.

**Constants.** A member, a cast of a constant to an enum and the flags operators on constants are constants of the enum type (section 5.9): they fold, and work in `#if` (`#if DEFAULT == .FREE`), in constants (`DEFAULT :: Mode.FREE;`), as a global's value and in a `#run`'s code. A member is no place: `can't assign to 'Mode.FREE': it's an enum's member`, and `can't take the address of 'Mode.FREE': it's an enum's member`.

**Type information.** An enum is described by a `Type_Info_Enum`, whose tag is `.ENUM` (section 3.16): its name, its integer type's description, whether it is an `enum_flags`, and its members' names and values, in order. An enum converts to `Any` as any value does, so Basic's `print` writes it by its description: a value a member has as that member's name, the first one's when two share it; a flags value no member has as the members it is made of, joined by ` | `, with any bits no member names last, as a number without a sign (alone, when no member's bits are in it); and a value of an `enum` that no member has as its number (Basic's README says how):

```rig
#import "Basic";

Mode :: enum { ALLOCATE; RESIZE; FREE; FREE_ALL; }
Look :: enum_flags u8 { VISIBLE; SOLID; GLOWING; }

main :: () {
    print("{} {} {} {}\n", Mode.FREE, cast(Mode) 7, Look.VISIBLE | .GLOWING, cast(Look) 9);
    t := cast(*Type_Info_Enum) type_info(Look);
    print("{} {} {} {}\n", t.name, t.is_flags, t.names, t.values);
}
```

The program prints:

```text
FREE 7 VISIBLE | GLOWING VISIBLE | 8
Look true ["VISIBLE", "SOLID", "GLOWING"] [1, 2, 4]
```

**How it's compiled.** Below the checker an enum is its integer type: stored as it is (section 10.3), passed to and from C as it is (section 7.6), baked from a `#run` as it is, a constant of the enum (section 7.8), and described to a debugger as an enumeration of its members (section 10.7).

### 3.19 Union types

A union is a type whose members all lie at the same place, at offset 0: it holds one of them at a time, as C's untagged unions do, and which one is the program's to know. A tagged union, `union #tagged`, knows it itself (section 3.20).

```ebnf
StructDecl = identifier "::" ( "struct" | "union" ) "{" { FieldDecl } "}" .
FieldDecl  = [ "using" ] identifier ":" Type ";"
           | ( "struct" | "union" ) "{" { FieldDecl } "}" ";" .
```

```rig
#import "Basic";

Value :: union { i: s64; f: float64; p: *void; }

main :: () {
    v: Value;
    v.f = 1.5;
    // The same 8 bytes, read as an s64: 1.5's bits.
    print("{} {}\n", size_of(Value), v.i);
}
```

```text
8 4609434218613702656
```

**Declaration.** A union is declared as a struct is (section 4.5), at the top level only, for now, and is usable anywhere, before its declaration too; inside a body, `U :: union` is `unions can only be declared at the top level, for now`, at the name. Its members are each a name and a type, or an anonymous member (below), each followed by `;`, the last one too; it may have none. Each declaration is a type of its own: two unions declared alike are two types (section 3.1). Two members of one name are `'x' is already declared at PATH:L:C`. An `#if` among the members is `#if can't be among a union's members, for now`, and anything but a name, `union` or `struct` where a member starts is `expected a member's name, found integer literal`. A union's name is a type, not a value: `'Value' is a type, not a value`.

**Layout.** A union's layout is C's: every member is at offset 0, the union's alignment is the largest of its members' alignments (1 when it has none), and its size is the largest member's size rounded up to a multiple of that alignment. `Value` is 8 bytes, aligned to 8; `union { a: [5]u8; b: u32; }` is 8 bytes, aligned to 4, so that every element of an array of it stays aligned. A union with no members, or only members of size 0, has size 0, as a struct with no fields has. A member's type may be any type but `void` (`'void' is only a pointer's target, as in *void`), and a union cannot hold itself by value, directly or through structs, arrays or other unions: `'U' contains itself; it can hold a pointer to itself, *U`. Behind a pointer, in a view or in a resizable array it may, as a struct may (section 3.9). A union larger than 2^40 bytes is `'U' is too big` (section 3.11).

**Members.** `v.f` is the member `f` of the union `v`, as a struct's field is (section 5.12): a place when `v` is one, and through a pointer `p.f` is `p.*.f`. Any member may be read or written at any time. Writing a member sets its bytes; reading one other than the last written gives its bytes as its own type sees them, as in C: once `v.f = 1.5;`, `v.i` is 4609434218613702656, the bits of 1.5. Nothing checks which member was written last, compiled or interpreted. A member the union does not have is `'Value' has no member 'z'`, at its name. A union value is copied whole, all its bytes, by assignment, as an argument and as a result.

**Anonymous members.** Among a struct's fields or a union's members, `union { ... };` or `struct { ... };` is an anonymous member: a field with no name, of a union or a struct type of its own, which has no name either, placed as a field of that type is. Its fields are reached as the outer struct's or union's own, as in C:

```rig
#import "Basic";

Key_Event :: struct { code: s32; }
Mouse_Event :: struct { x: s16; y: s16; }

Event :: struct {
    kind: s32;
    union { key: Key_Event; mouse: Mouse_Event; };
}

Word :: union { struct { lo: u16; hi: u16; }; all: u32; }

code_of :: (e: *Event) -> s32 {
    if e.kind == 1 { return e.key.code; }
    return cast(s32) e.mouse.x;
}

high_half :: (w: Word) -> u16 { return w.hi; }

main :: () {
    e := Event.{kind = 1, key = .{65}};
    w: Word;
    w.all = 0x0002_0001;
    print("{} {} {} {} {}\n", size_of(Event), code_of(*e), e.mouse.x, w.lo, high_half(w));
}
```

```text
8 65 65 1 2
```

`Event` is 8 bytes: `kind` at 0, then its anonymous union at 4, which holds `key` and `mouse`, both at 4 in `Event`. In `Word`, `lo` is at 0 and `hi` at 2, and `all`, at 0, covers both. Anonymous members nest to any depth, up to the limit of section 9.4, inside structs and unions alike. `e.key` looks for `key` among `e`'s own fields first, then among its anonymous members' fields, then theirs, depth by depth. The field it finds is a place when `e` is one, and through a pointer, `p.key`, the pointer is followed once, and checked not to be null at `key` (section 8.4). A field written with a name and an anonymous type, `x: union { ... };`, is not in the language: `expected a type, found 'union'`. Messages write an anonymous member's type as `union` or `struct`. An anonymous member is placed in its outer type only once all its fields are laid out, so a field of it is not reached from an array count of the member's own (written in it, or in an anonymous member inside it), by the count or by a `#run`'s code there: where the field lies depends on that count. With `g` a `*S`, `S :: struct { union { key: [2]int; b: [g.key.count]int; }; }` is `'S' is defined in terms of itself` (section 4.8), though a named field of `S` before `b` would be reached so.

As C does, a name reachable twice from one declaration, in one pair of braces or across an anonymous member's, at any depth, is refused at the later one in the source, so every name finds one field:

```rig error
S :: struct { x: int; union { x: float; y: int; }; }

main :: () {}
```

```text
example.rig:1:31: error: 'x' is already declared at example.rig:1:15
    S :: struct { x: int; union { x: float; y: int; }; }
                                  ^
```

A name reached twice through `using` fields is another matter: it is never checked where declared, only where used, where two at one depth are ambiguous (section 3.21). An anonymous member's fields are its outer struct's own, so they hide a name reached through `using`, as the struct's other fields do.

**Literals.** A union's literal gives one member, by name, and the rest of the union's bytes are zero: `Value.{f = 1.5}`. `Value.{}` gives none: every byte is zero. A literal without its type, `.{f = 1.5}`, takes a union type where it meets one, as it takes a struct type (section 5.17):

```rig
#import "Basic";

Wide :: union { b: u8; all: u64; }

all_of :: (w: Wide) -> u64 { return w.all; }

main :: () {
    w := Wide.{all = 0xFFFF};
    w = Wide.{b = 1};       // b is 1, and the 7 bytes after it are zero
    none := Wide.{};
    print("{} {} {}\n", w.all, none.all, all_of(.{b = 2}));
}
```

```text
1 0 2
```

Values in order are refused, since none of them says which member it is for, and so is a second member, `Value.{i = 1, f = 2}` (`a union's literal gives one member; 'i' is given already`, at `f`), and the same member twice, `Value.{i = 1, i = 2}` (`member 'i' is given twice`, at the second `i`):

```rig error
Value :: union { i: s64; f: float64; }

main :: () {
    v := Value.{1.5};
}
```

```text
example.rig:4:10: error: a union's literal names its one member, as in Value.{f = 1.5}
        v := Value.{1.5};
             ^
```

A name in a struct's or a union's literal may reach through anonymous members, as C's designated initializers do: `Event.{kind = 1, key = .{65}}` gives `kind` and the anonymous union's `key`. An anonymous union given two names this way is given two members, `Event.{key = k, mouse = m}` being `a union's literal gives one member; 'key' is given already`. In order, an anonymous member is one field, whose value is one of its type, which only a literal without its type can be: `Event.{1, .{key = .{65}}}`.

**Constants.** A union's literal whose value is constant data (section 5.9) is constant data, a constant's value or a global's, as a struct's is. A member of a union that is constant data folds only when it is the member the literal gives, or when the literal gives none: for `V :: Value.{i = 3};`, `V.i` is the constant 3, and `Value.{}.f` is 0, but `V.f`, the same bytes as a `float64`, is read from `V`'s data at run time, and is no constant. A `#run`'s union is baked as its bytes, whichever member wrote them (section 7.8), so every member of it is read at run time.

**Description and printing.** A union is described as a struct is, by a `Type_Info_Struct` whose `is_union` is true, its members all at offset 0, and an anonymous member is a member with an empty name, whose type's description has an empty name too (section 3.16). Basic's `print` writes a union by its size alone, `union(8 bytes)`, never its members, since which of them holds the value is the program's to know, and writes an anonymous member as its value alone, without a name:

```rig
#import "Basic";

Value :: union { i: s64; f: float64; }
Number :: struct { kind: int; union { i: s64; f: float64; }; }
Pair :: struct { n: int; struct { a: int; b: int; }; }

main :: () {
    s := cast(*Type_Info_Struct) type_info(Number);
    inner := cast(*Type_Info_Struct) s.members[1].type;
    print("{} {} {}\n", s.is_union, s.members[1].name.count, inner.is_union);
    print("{} {} {}\n", Value.{i = 1}, Number.{kind = 2, f = 1.5}, Pair.{n = 1, a = 2, b = 3});
}
```

```text
false 0 true
union(8 bytes) {kind = 2, union(8 bytes)} {n = 1, {a = 2, b = 3}}
```

**Comparison.** Unions are compared by no built-in operator, as structs aren't: `'==' needs numbers, bools, pointers, procedure values, strings or enums, not 'Value'`, `'<' needs numbers, not 'Value'`. A program may declare `==` for one, and any other operator (section 7.13).

**C.** A union is passed to and returned from C by value as the C union of the same layout, as a struct is (section 7.6): a C function that takes or returns a `union value` is declared with a `Value`. A pointer to one is a pointer to that C union, so a C function that takes a `union value *` is declared with a `*Value`.

### 3.20 Tagged union types

A tagged union is a union that knows which member it holds: a tag, a number saying which, comes first, then the members, over each other as a union's are. Its members are read only in a switch that names every one of them, where `it` is the member the case names, so a member is never read but when the union holds it.

```ebnf
TaggedDecl = identifier "::" "union" "#tagged" [ identifier ] "{" { identifier ":" Type ";" } "}" .
```

```rig
#import "Basic";

Circle :: struct { r: float; }
Rect :: struct { w: float; h: float; }
Shape :: union #tagged { circle: Circle; rect: Rect; empty: void; }

area :: (s: Shape) -> float {
    if s == {
        case .circle; return it.r * it.r * 3.14159;
        case .rect;   return it.w * it.h;
        case .empty;  return 0;
    }
}

main :: () {
    print("{} {} {}\n", area(.{circle = .{2}}), area(.{rect = .{2, 3}}), area(.empty));
}
```

```text
12.56636 6.0 0.0
```

**Declaration.** `#tagged` after `union` declares a tagged union, at the top level only, as a union is (section 3.19): inside a body, `S :: union #tagged` is `unions can only be declared at the top level, for now`. It is usable anywhere, before its declaration too, and each declaration is a type of its own. Its members are each a name and a type, followed by `;`, the last one too, at least one of them: empty braces are `a tagged union needs at least one member`, at its name. A member's type may be `void`: such a member holds nothing, and is only a name for one of the union's states, `empty` above. No anonymous member is among a tagged union's members (`a tagged union's member needs a name, as in circle: Circle;`, at its `union` or `struct`), and a tagged union is never an anonymous member (`union #tagged {` among a struct's or a union's fields is `a tagged union can't be an anonymous member; declare it, as in Shape :: union #tagged { ... }`, at the `#tagged`; among a tagged union's members it is the message above, at the `union`). After `struct`, `#tagged` is `#tagged is for a union, as in Shape :: union #tagged { ... }`. Two members of one name are `'x' is already declared at PATH:L:C`; an `#if` among them and anything but a name where a member starts are a union's mistakes (section 3.19). The name is a type, not a value: `'Shape' is a type, not a value`.

**The tag.** The members are numbered 0, 1, 2 and so on, in the order declared, and the tag holds the number of the member the union holds. Its type is the smallest unsigned integer type that holds every member's number, `u8` up to 256 members, `u16` up to 65536 and `u32` past that, unless one is written after `#tagged`, as an enum's integer type is (section 3.18): `Big :: union #tagged u32 { ... }`. The written one may be any integer type, signed too, since a C library's tag is often an `int`; it is a name only, and anything else after `#tagged` but the `{` is `expected '{', found '*'`. A type that isn't an integer type is `a tagged union's tag must be an integer type, not 'float32'`, at it, and the tag is then the smallest that counts the members. One too small to hold the last member's number is `a 'u8' tag can't count the 257 members of 'Big'`, at it, and the union has no type (an `s8` holds 127, so it counts 128 members).

**Layout.** A tagged union is laid out as C lays out a struct of its tag and an anonymous union of its members: the tag at offset 0; every member at the tag's size rounded up to the largest alignment among the members (1 when every member is `void`); the whole aligned to the larger of the tag's alignment and that; and its size the members' offset plus the largest member's size, rounded up to that alignment. A `void` member has size 0 and alignment 1. So `Shape` is the C struct

```c
struct Shape {
    uint8_t tag;   /* 0: circle, 1: rect, 2: empty */
    union {
        struct Circle circle;
        struct Rect rect;
    };
};
```

12 bytes, aligned to 4, its members at 4; `union #tagged { d: float64; b: u8; }` is 16 bytes, its members at 8; and `union #tagged { on: void; off: void; }` is 1 byte, the tag alone. A tagged union cannot hold itself by value, directly or through structs, arrays, unions or other tagged unions: `'T' contains itself; it can hold a pointer to itself, *T`. Behind a pointer, in a view or in a resizable array it may, as a struct may (section 3.9). One larger than 2^40 bytes is `'T' is too big` (section 3.11).

**Making one.** A tagged union's literal gives exactly one member, by name, and the union then holds that member: `Shape.{circle = Circle.{2}}`, or `.{rect = .{2, 3}}` where the type is known, as any literal without its type takes the one it meets (section 5.17). Values in order, and `Shape.{}`, say no member: `a tagged union's literal names its one member, as in Shape.{circle = c}`, at the literal. A second member is `a tagged union's literal gives one member; 'circle' is given already`, the same member twice `member 'circle' is given twice`, and a member it doesn't have `'Shape' has no member 'z'`, each at the name. A `void` member holds nothing to give: `Shape.{empty = x}` is `'Shape.empty' holds nothing; write Shape.empty`. It is written as a value of its own, `Shape.empty`, or `.empty` where the type is known (`Shape.{empty}` already means a literal whose value, in order, is the variable `empty`):

```rig
#import "Basic";

Circle :: struct { r: float; }
Shape :: union #tagged { circle: Circle; empty: void; }
Holder :: struct { s: Shape; count: int; }

nothing :: () -> Shape { return .empty; }

E :: Shape.empty;
shapes := Shape.[.{circle = .{1}}, .empty];
holder := Holder.{s = .empty, count = 1};

main :: () {
    print("{} {} {} {}\n", nothing() == .empty, E == .empty, shapes[0] == .empty, holder.s == .empty);
}
```

```text
true true false true
```

A member that isn't `void` written so, `Shape.circle` or `.circle` as a value, is `'Shape.circle' holds a 'Circle'; make one with Shape.{circle = ...}`, at its name; `.empty` with no type to meet is `this member's enum isn't known; write it with its enum, as in Mode.FREE`, as an enum's member is (section 3.18). A value made so is no place, as a literal isn't (section 5.1).

**Zero value.** A tagged union that is zeroed, as a variable declared without a value is (section 4.3), has tag 0 and its bytes zero: it holds its first member, zeroed. `s: Shape;` holds a `Circle` whose `r` is 0.

**Reading one.** A tagged union's members are not reached by `.`, to read or to write, through a pointer neither: `s.circle` is `a tagged union's member is read in a switch: if s == { case .circle; ... it ... }`, at `circle`, the message writing `s` as the program did, white space inside it and all but none around the `.`, with `.*` after it when it is a pointer (`if p.* == {`, since `if p == {` would switch on the pointer). A `void` member, whose case declares no `it`, holds nothing to read: `s.empty` is `'Shape.empty' holds nothing; test it with s == .empty` (`p.* == .empty` through a pointer), at `empty`. A name the union has no member of, `s.z`, is `'Shape' has no member 'z'`, at it. A member is read in a switch on the union (section 6.14), which switches on its tag:

- Each case's value names a member, `.circle` or `Shape.circle`; anything else is `a tagged union's case names one of its members, as in case .circle;`, at its start, and a member the union doesn't have `'Shape' has no member 'z'`. A member named twice is `'Shape.circle' already has a case at PATH:L:C`, at the later; a second `case;` is the switch's own mistake.
- Every member needs a case, or the switch a `case;`: the members missing are named in member order, in one message at the `if`, `this switch doesn't handle 'Shape.empty'; add its case or a 'case;'`, `... 'Shape.rect' and 'Shape.empty'; add their cases or a 'case;'`. It is judged once every case's value has checked with no error. A switch with a case for every member and a `case;` too is fine: its `case;` runs only for a tag no member has, which C may have written. `#complete` adds nothing: the switch is complete already. A switch without `case;` that meets a tag no member has stops the program at its `if`, `runtime error: no case for value 7 of 'Shape'`, the tag written as its type's sign reads it, with bounds checks on or off, as a `#complete` switch on an enum does (sections 6.14, 8.1).
- `#through` can't end a case, `#through can't end a tagged union's case: the next case's 'it' is another member`, at it: each case sees only its own member.
- Inside a case naming a member that isn't `void`, `it` is that member, of its type, declared in the case's own scope before its statements: so it hides an outer `it`, a loop's or an outer switch's, and a loop's or a switch's inside the case hides it in turn. It is the member in the union itself, not a copy, and a place exactly when the switched value is one (section 5.1): then `it.r = 3;`, `it = Circle.{5};` and `*it` write into the union. When the switched value is no place, a parameter, a call, a constant or a loop's iterator, `it` is read-only: `can't assign to 'it': it's a member of a switched value that isn't a place` (`can't take the address of 'it': ...`), at it. A `void` member's case and `case;` declare no `it`: there, `it` means whatever it means around the switch.

```rig
#import "Basic";

Circle :: struct { r: float; }
Shape :: union #tagged { circle: Circle; empty: void; }

grow :: (shapes: []Shape) -> int {
    grown := 0;
    for * shapes {
        if it.* == {
            case .circle; it.r *= 2; grown += 1;
            case .empty;
        }
    }
    return grown;
}

main :: () {
    shapes := Shape.[.{circle = .{1}}, .empty, .{circle = .{3}}];
    print("{}\n", grow(shapes));
    if shapes[2] == { case .circle; print("{}\n", it.r); case; }
}
```

```text
2
6.0
```

Here `for *` makes the loop's `it` a pointer to each element, `it.*` is a place, and in the case `it` is the element's `Circle`, written in the array. A case's statements may assign the whole union a new value, holding another member: `it` is still the bytes of the member the case named, as reading the wrong member of a C union is, and is the program's own business.

A tag no member has stops a switch without `case;`:

```rig runtime-error
#import "Basic";

Circle :: struct { r: float; }
Shape :: union #tagged { circle: Circle; empty: void; }

memset :: (dest: *Shape, c: s32, count: u64) -> *Shape #foreign libc;

main :: () {
    s: Shape;
    memset(*s, 7, 1);   // the tag, as C may write it
    if s == {
        case .circle; print("circle\n");
        case .empty;  print("empty\n");
    }
}
```

```text
example.rig:11:5: runtime error: no case for value 7 of 'Shape'
```

**Testing the tag.** `s == .empty` and `s != .circle`, with the union on either side and a member's name on the other, `.NAME` or `Shape.NAME`, any member, `void` or not, are `bool`s: whether the union holds that member. Beside a `.NAME`, `Shape.empty` is the union, a value: `.circle == Shape.empty` is false. With `Shape.NAME` on both sides, the one naming a `void` member is the union, the left one when both do: `Shape.circle == Shape.empty` is false, and `Shape.empty == Shape.empty` true; with neither `void`, both are values, and `Shape.circle` is refused as one (above). A name the union doesn't have is `'Shape' has no member 'z'`. A `.NAME` beside a pointer to the union, `p == .circle`, is `'.circle' needs an enum type, not '*Shape'; write p.* == .circle`, at the `.`, and a `Shape.NAME` there `'Shape.circle' names a member of 'Shape', not '*Shape'; write p.* == Shape.circle`, at its name: the test is on what it points at. So is a member's name as a case in a switch on the pointer, `if p == {`, whose message ends `write if p.* == {`. The hint writes the pointer as the program did, on its side of the operator, in parentheses unless it is a name, a member, an index, a call or a dereference, or in them already: `*s == .circle` gets `write (*s).* == .circle`. The test folds when the union is constant data (section 5.9), so `#if E == .empty` decides by it (section 4.9). At run time it reads the tag alone.

```rig
#import "Basic";

Circle :: struct { r: float; }
Shape :: union #tagged { circle: Circle; empty: void; }

main :: () {
    s := Shape.{circle = .{1}};
    print("{} {} {}\n", s == .circle, s != .empty, Shape.empty == s);
}
```

```text
true true false
```

**Comparison.** Two tagged unions aren't compared by a built-in operator, nor is one with anything but a member's name: `s == t`, `s == null` and `s != 1` are `'==' compares a tagged union only with a member's name, as in s == .empty` (`'!='`), at the operator; `s < t` is `'<' needs numbers, not 'Shape'`. A program may declare `==` for two, `operator == :: (a: Shape, b: Shape) -> bool`, and any other operator (section 7.13); a tag test, `s == .circle`, stays built in whatever is declared.

**Constants.** A tagged union's literal whose value is constant data (section 5.9), and `Shape.empty`, are constant data, a constant's value or a global's, as a struct's literal is. No member of one is folded, members being read only in a switch: `if K == {` on a constant `K` reads its read-only data, `it` read-only. A `#run`'s tagged union is baked as its tag and the value of the member it holds (section 7.8).

**Description and printing.** A tagged union is described by a `Type_Info_Tagged_Union`, tag `.TAGGED_UNION` (section 3.16): its name, its tag's integer type, the tag's offset, 0, and its members as a struct's, each at the members' offset, a `void` member's type `void`. Basic's `print` writes a tagged union as the member its tag says it holds: a `.` and the member's name, then the member's value in parentheses, written as inside a struct (so a string is quoted), or nothing more for a `void` member. Only that member is read. A tag no member has, as C may write, is written `(tag 7)`, the number read by the tag type's sign:

```rig
#import "Basic";

Circle :: struct { r: float; }
Shape :: union #tagged { circle: Circle; empty: void; }
Label :: union #tagged { text: string; count: int; }
Holder :: struct { s: Shape; n: int; }

main :: () {
    t := cast(*Type_Info_Tagged_Union) type_info(Shape);
    print("{} {} {} {} {}\n", t.info.tag, t.name, t.tag_type.size, t.members[1].name, t.members[1].offset);
    print("{} {} {}\n", Shape.{circle = .{2}}, Shape.empty, Label.{text = "hi"});
    print("{} {}\n", Shape.[.empty, .{circle = .{1}}], Holder.{s = .empty, n = 1});
}
```

```text
TAGGED_UNION Shape 1 empty 4
.circle({r = 2.0}) .empty .text("hi")
[.empty, .circle({r = 1.0})] {s = .empty, n = 1}
```

**C.** A tagged union is passed to and returned from C by value as the C struct its layout is (above), of its tag and an anonymous union of its members, as any struct is (section 7.6): a C function that takes or returns a `struct Shape` is declared with a `Shape`. A pointer to one is a pointer to that C struct, so a C function that takes a `struct Shape *` is declared with a `*Shape`.

```rig error
Circle :: struct { r: float; }
Rect :: struct { w: float; h: float; }
Shape :: union #tagged { circle: Circle; rect: Rect; empty: void; }

area :: (s: Shape) -> float {
    if s == {
        case .circle; return it.r * it.r * 3.14159;
        case .rect;   return it.w * it.h;
    }
}

main :: () {}
```

```text
example.rig:6:5: error: this switch doesn't handle 'Shape.empty'; add its case or a 'case;'
        if s == {
        ^
```

### 3.21 using

`using` before a field's name takes in the fields of the struct the field holds, or points at: they are reached as the outer struct's own, as an anonymous member's are (section 3.19), and the field is still there, a field as any other. Before a parameter's name, it lets the procedure's body name the fields of the struct the parameter is, or points at, directly (**On a parameter**, below).

```ebnf
FieldDecl = [ "using" ] identifier ":" Type ";"
          | ( "struct" | "union" ) "{" { FieldDecl } "}" ";" .
```

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }
Entity :: struct { id: int; position: Vec2; }
Player :: struct { name: string; using entity: Entity; health: int; }

main :: () {
    p: Player;
    p.position.x = 1.5;     // p.entity.position.x
    p.id = 7;               // p.entity.id
    print("{} {} {}\n", p.entity.position.x, p.entity.id, size_of(Player));
}
```

```text
1.5 7 40
```

**Declaration.** A `using` field is one of a struct's fields, a union's members or an anonymous member's fields, and is laid out as any field is: nothing is flattened. `Player` has three fields, `name`, `entity` and `health`, and `entity`, at 16, holds a whole `Entity`. Its type is a struct or a union, or a pointer to one, `using transform: *Transform;`. Any other type, a number, an enum, an array, a pointer to a pointer, a view or a procedure type, is `'using' needs a struct or a pointer to one, not 'int'`, and a tagged union, or a pointer to one, is `'using' can't reach into a tagged union, 'Shape': its members are read in a switch`, each at the type, since a tagged union's members are read only in a switch's case (section 3.20); the field is then an ordinary one. For the same reason a tagged union's member is never `using`: `a tagged union's member can't be 'using': its members are read in a switch`, at the `using`. Only a named field takes it: `using union { ... };` is `expected a field's name, found 'union'`. A struct can't take itself in by value, directly or through others, `Self :: struct { using s: Self; }` being `'Self' contains itself; it can hold a pointer to itself, *Self` (section 3.9); behind a pointer it may. A `using` that starts a statement in a body, `using e;`, or a declaration at the top level, is `'using' is for a field or a parameter, as in using entity: Entity;`: Rig brings no struct's, enum's or module's names into a scope with it.

**Lookup.** `e.x` looks for `x` depth by depth. Depth 0 is the struct's own fields, its anonymous members' at any depth included (section 3.19). Depth 1 is the fields of the structs its `using` fields hold or point at, an anonymous member's `using` fields included; depth 2 the fields of those their `using` fields reach; and so on. The first depth where `x` is found decides, and `e.x` is the field found there, through every field on the way: `p.position` is `p.entity.position`, and with `Mid :: struct { using base: Base; m: int; }` and `Deep :: struct { using mid: Mid; }`, `d.tag` is `d.mid.base.tag`. So a struct's own field, or its anonymous members', hides one of its name reached through `using`, and a field one `using` field away hides one two away. The field is a place when `e` is one, and through a pointer to the struct, `q.position` for a `*Player` `q`, the pointer is followed once, as for a field of its own (section 5.12). `p.entity` is a field as any other, read, written and addressed.

**Ambiguity.** Two fields of the name at the first depth that has one are `'x' is ambiguous: 'a.x' or 'b.x'`, at the name, the first two found in the fields' order, each written as its path from the struct, anonymous members left out. Unlike a name reachable twice through anonymous members' braces, refused where declared (section 3.19), it is said only where the name is used: a struct may hold two `using` fields whose structs share a name, as long as nothing reaches it through them. The path written says which, `t.a.x`.

```rig error
A :: struct { x: int; }
B :: struct { x: float; }
Two :: struct { using a: A; using b: B; }

main :: () {
    t: Two;
    t.a.x = 1;
    t.x = 2;
}
```

```text
example.rig:8:7: error: 'x' is ambiguous: 'a.x' or 'b.x'
        t.x = 2;
          ^
```

**Pointers.** Through a `using` field that is a pointer, its struct's fields are reached as fields of what it points at: with `Sprite :: struct { using transform: *Transform; frame: int; }`, `s.x` is `s.transform.x`. So it is a place even when `s` isn't, a value parameter included (section 7.2); two sprites pointing at one `Transform` share its fields; and the pointer is checked not to be null at the name written, `x`, where a null one stops the program with `runtime error: null pointer dereference` (section 8.4). Each pointer on the way is followed, and checked, in turn.

```rig
#import "Basic";

Transform :: struct { x: float; y: float; }
Sprite :: struct { using transform: *Transform; frame: int; }

nudge :: (s: Sprite) { s.x += 1; }

main :: () {
    t := Transform.{1, 2};
    a := Sprite.{*t, 0};
    b := Sprite.{*t, 1};
    a.x = 3;
    nudge(b);
    print("{} {} {}\n", t.x, a.x, b.y);
}
```

```text
4.0 4.0 2.0
```

**Cycles.** A struct may point at itself through a `using` field, `Node :: struct { value: int; using parent: *Node; }`, and two structs at each other. The search enters no struct it searched at an earlier depth, where the name wasn't, nor one struct more than twice at one depth, two being enough to say a name is ambiguous; so it ends, and `n.nope` is `'Node' has no field 'nope'`.

**Literals.** A literal names its struct's own fields, its anonymous members' included (section 5.17), never one reached through a `using` field: the `using` field is given its struct's value as any field is, by name, `Player.{entity = .{id = 1}, health = 3}`, or in order, `Player.{"ann", .{1, .{1, 2}}, 3}`. A name reached through it says which field to name:

```rig error
Vec2 :: struct { x: float; y: float; }
Entity :: struct { id: int; position: Vec2; }
Player :: struct { name: string; using entity: Entity; health: int; }

main :: () {
    p := Player.{position = .{1, 2}};
}
```

```text
example.rig:6:18: error: a literal can't name 'position', reached through 'entity'; name 'entity', as in Player.{entity = ...}
        p := Player.{position = .{1, 2}};
                     ^
```

**Conversion.** A pointer to a struct converts implicitly to a pointer to a struct it holds through value `using` fields (section 3.13): a `*Player` is a `*Entity`, the address of its `entity` field, 16 bytes on from the `Player`'s. It goes through any number of them, anonymous members on the way included: with `Deep` above, a `*Deep` is a `*Mid` and a `*Base`. It applies wherever a value goes into something of a known type, as every implicit conversion does: a declaration, an assignment, an argument, a return, a field or element of a literal, a default value, and the operands of a comparison, `pe == *p` comparing two `*Entity`s. A null pointer stays null, so a null `*Player` passed as a `*Entity` is caught where it is used (section 8.4), not taken for the address 16. The shallowest depth that has a `using` field of the type decides, the struct's own `using` fields being the first: with `Near :: struct { using e: Entity; using m: M; }` and `M :: struct { using e2: Entity; }`, a `*Near` converts through `e`. Two at that depth are `'*Twice' converts to '*Entity' two ways, through 'a' and through 'b'; take the address of the one meant`, at the value (at the target in `a, b = f();`, where a result's other conversion errors are, section 6.4), each written as its path from the struct; `*t.a` says which. `cast(*Entity) p` is the same conversion (section 3.14), refused the same way. A string literal's, a procedure's or a type's description's address that the conversion would move, through a field not at offset 0, is no constant's or global's value, for now, since the linker writes such an address as it is (sections 4.2, 4.3).

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }
Entity :: struct { id: int; position: Vec2; }
Player :: struct { name: string; using entity: Entity; health: int; }

describe :: (e: *Entity) -> int { return e.id; }

main :: () {
    p: Player;
    p.id = 7;
    pe : *Entity = *p;
    pe.position.x = 2.5;
    none : *Player = null;
    ne : *Entity = none;
    print("{} {} {} {}\n", describe(*p), cast(int) pe - cast(int) *p, p.position.x, ne == null);
}
```

```text
7 16 2.5 true
```

```rig error
Entity :: struct { id: int; }
Twice :: struct { using a: Entity; using b: Entity; }

main :: () {
    t: Twice;
    e : *Entity = *t;
}
```

```text
example.rig:6:19: error: '*Twice' converts to '*Entity' two ways, through 'a' and through 'b'; take the address of the one meant
        e : *Entity = *t;
                      ^
```

Only a pointer converts, and only through value fields: a `using` field that is a pointer holds no struct, so a `*Sprite` isn't a `*Transform` (`a value of type '*Sprite' doesn't convert to '*Transform' implicitly`). A `Player` doesn't convert to an `Entity` (`p.entity` is one), nor a `*Entity` back to a `*Player`, nor a `**Player` to a `**Entity`, a `[]Player` to a `[]Entity`, or any other type made of them. A cast between pointers that don't convert this way keeps the address (section 3.14): `cast(*Player) pe` is the `*Player` at `pe`'s address, which is the `Player` holding it only when its `using` field is its first, at 0; and `cast(*Entity) cast(*void) p` reads the `Player`'s first bytes as an `Entity`.

**Constants, type information and printing.** A field of constant data reached through a `using` field folds as any field of it does (section 5.9): for `K :: Player.{entity = .{id = 5}};`, `K.id` is the constant 5. A `using` field is described as any field is (section 3.16), a member named `entity` of type `Entity`, and Basic's `print` writes it as one: `{name = "ann", entity = {id = 7, position = {x = 1.5, y = 0.0}}, health = 3}`. Preload's descriptions take in their `Type_Info` so, `using info: Type_Info;`, each kind's first field: a `Type_Info_Struct`'s `t.size` is its `t.info.size`, and a `*Type_Info_Struct` is a `*Type_Info`, the same address. A debugger shows a `using` field as the ordinary field it is, reached by its whole path, `p.entity.position` (section 10.7).

**On a parameter.** `using` before a parameter's name in a procedure's declaration lets its body name the fields of the struct the parameter is, or points at, directly: in `move :: (using e: *Entity, dx: float)`, `position` is `e.position` and `id` is `e.id`. The grammar is section 7.1's `Param = [ "using" ] identifier ":" [ ".." ] Type [ "=" Expression ]`. The parameter's type is one a `using` field takes, or it is refused with the same messages, at the type, and is then an ordinary parameter. Any procedure may have one, a foreign one too, since it changes only what the body's names mean; a procedure type has none (`expected a type, found 'using'`). The parameter is still there, `e` itself, passed as any other (section 7.2): a `*Player` goes into `using e: *Entity` as into any `*Entity`, moved to its `entity` field (above). No new variable is made: each name is the parameter's field, reached when the statement naming it runs.

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }
Entity :: struct { id: int; position: Vec2; }
Player :: struct { name: string; using entity: Entity; health: int; }

move :: (using e: *Entity, dx: float) {
    position.x += dx;   // e.position.x
    id += 1;            // e.id
}

hurt :: (using p: *Player, damage: int) {
    health -= damage;   // p.health
    position.y = 0;     // p.entity.position.y
}

main :: () {
    p := Player.{health = 10};
    move(*p, 1.5);
    hurt(*p, 3);
    print("{} {} {}\n", p.position.x, p.id, p.health);
}
```

```text
1.5 1 7
```

**Lookup in the body.** A name is looked for in the blocks around it, then among the fields of the procedure's `using` parameters, then at the top level (section 4.7). So a local, a loop's `it` or `it_index`, a switch case's `it` and the parameters themselves hide such a field, and a field hides a global, a constant, a procedure, an enum or a struct of its name where the name is a value (`Mode.A`, `Shape.empty`, a callee); a written type and a literal's type (`Vec2.{1, 2}`) are never a field's. The fields are found as `e.x` finds them, depth by depth, from the structs of all the `using` parameters together at depth 0, in parameter order: a field of `p.entity` is found one `using` field away, and with `(using a: *A, using b: *B)` both holding `x`, `x` is `'x' is ambiguous: 'a.x' or 'b.x'`, at the name, each path written from its parameter's name. A field that holds a procedure value is called through it: `on(n)` for a field `on: (int) -> int`.

**Read-only.** A field named so is a part of its parameter. Through a pointer, the parameter's or a pointer `using` field's on the way, it is a place, and writing it writes where the pointer points; a null pointer stops the program at the name written, `runtime error: null pointer dereference` (section 8.4). A value parameter's own fields are read-only, as the parameter is (section 7.2): `can't assign to 'id': it's a field of the parameter 'e'`, and `can't take the address of 'id': it's a field of the parameter 'e'`, at the name. In the procedure's default values its `using` parameters' fields are in scope, as its parameters are, and refused as they are, since none exists where a default is worked out (`a default value can't use 'id', a field of the parameter 'e'`); nor can an expression `#run` in the body use one (`#run can't use 'id': it's a field of the parameter 'e', which doesn't exist while compiling`, section 7.8).

```rig error
Entity :: struct { id: int; }

reset :: (using e: Entity) {
    id = 0;
}

main :: () { }
```

```text
example.rig:4:5: error: can't assign to 'id': it's a field of the parameter 'e'
        id = 0;
        ^
```

### 3.22 Type aliases

`Name :: Type;` declares a **type alias**: a second name for a type, which is the same type under it, not a new one. It is a constant's declaration (section 4.2) whose value names a type, in any of the forms a type takes where a value goes (section 5.20): a type's name (a built-in type's, a struct's, a union's, an enum's or another alias's), a pointer to one, `*X`, a generic struct's instance, `Int_Pair :: Pair(int, int);` (section 3.23), or `[N]T`, `[]T`, `[..]T` or `#type T`. An alias names one type, never a generic one: outside an instance, `Pairs :: Pair(T, T);` is `unknown identifier 'T'`, and an alias of a generic struct's name alone, `M :: Map;`, is `'Map' is generic; write its arguments, as in Map(K, V)`. A procedure type's alias is written as a signature with no body, `Cb :: (code: int, name: string) -> bool;` (section 7.1), or with `#type`, `Cb :: #type (int, string) -> bool;`; its parameters' names are a reader's help, as in any procedure type (section 3.15).

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

V :: Vec2;
P :: *V;
Cb :: (n: int) -> int;
My_Int :: int;

twice :: (n: int) -> int { return n * 2; }

main :: () {
    v: V = .{1, 2};
    p: P = *v;
    f: Cb = twice;
    Pair :: [2]My_Int;
    pair: Pair = .[3, 4];
    print("{} {} {} {}\n", p.x, f(21), pair, V == Vec2);
    print("{}\n", (cast(*Type_Info_Struct) type_info(V)).name);
}
```

```text
1.0 42 [3, 4] true
Vec2
```

An alias is the type it names wherever a type is written and wherever a type value goes: a variable's, a parameter's, a field's or a result's type, `*V`, `[]V`, a cast, `size_of(V)`, `type_info(V)`, a literal's type (`V.{1, 2}`), `M.FREE` through an enum's alias, a `$T: Type` argument (section 7.11), another alias's value, and `==`, so `V == Vec2` and `My_Int == int` are true and `My_Int == s64` false. Messages name the type as ever, never the alias: through `V :: Vec2;`, `V.{z = 1}` is `'Vec2' has no field 'z'`; and its type information is the type's, `type_info(V)` naming `Vec2` (section 3.16).

An alias is declared at the top level or in a body, and is in scope as any constant is (section 4.7). At the top level, declarations come in any order (section 4.8), so an alias may be used before its declaration, in a struct's field and a global's type too. In a body it's declared from its declaration on, hiding a name outside it, a top-level alias's too. In a generic procedure's body an alias may name the instance's type and constant parameters, `Two :: [2]T;`, each instance having its own (section 7.11).

An alias is a type, not a value: `x := V;` is `'V' is a type, not a value`, and `V(1)` is `'V' isn't a procedure, so it can't be called`. A built-in type's name always means the built-in type (section 3.1), so an alias named as one could never be named: `u8 :: s32;` is `'u8' is a built-in type`, at the name, at the top level and in a body. `Type` names types only while compiling (section 5.20), so `T :: Type;` is `'Type' only names types while compiling; a *Type_Info describes one at run time`. A name that names nothing is read as a value, as in any type value: `Nope :: Missing;` is `unknown identifier 'Missing'`. Aliases that name each other (`A :: B; B :: A;`), or a pointer to the alias itself (`S :: *S;`), are a circle: `'A' is defined in terms of itself`, at the first, once (section 4.8). An alias whose value has a mistake (`V :: []Nope;`), or that is in a circle, names no type, and its uses say nothing more: its mistake is said once. A constant whose value can't name a type, `C :: size_of(S);`, written where a type goes, is `'C' is not a type`. A constant whose own declaration has a mistake that leaves it with no type, `X :: 1 + "a";` or `X :: (int);`, says nothing more where it's used as a type, before its declaration or after: its mistake is said once. One that still has a type, `X :: 300 + cast(u8) 0;`, is a value, so `x: X;` is still `'X' is not a type`. A mistake in another declaration its value names is not its own: through `X :: K + 1;`, with `K :: 1 + "a";`, `x: X;` is still `'X' is not a type`. A `'Y' is not a type` its value says of a constant that has a type is its own mistake: through `X :: cast(Y) 1;`, with `Y :: 5;`, `x: X;` says nothing more. One said of a constant with no type, itself or another, is not: through `X :: cast(Y) 1;`, with `Y :: 1 + "a";`, `x: X;` is still `'X' is not a type`.

An alias has no code and no storage, and adds nothing to the debug information: a debugger shows a value of its type by the type's own name, and doesn't show the alias as a constant (section 10.7).

```rig error
Vec2 :: struct { x: float; }

V :: Vec2;

main :: () {
    x := V;
}
```

```text
example.rig:6:10: error: 'V' is a type, not a value
        x := V;
             ^
```

### 3.23 Generic structs

A struct may take **parameters**, in parentheses after `struct`: `Map :: struct (K: Type, V: Type) { ... }` declares a **generic struct**. It is no type itself: each set of arguments a type gives it, `Map(string, int)`, names one of its **instances**, a struct laid out from its fields with its parameters bound to those arguments. This is Jai's generic struct. A parameter `NAME: Type` is a type parameter, which each instance gives a type; any other is a constant parameter, `N: int`, which each instance gives a constant of its type: a number's, a `bool`'s, an enum's or a `string`'s, as for a generic procedure's `$N` (section 7.11). Any other type is `a struct's parameter is a type, 'T: Type', or a constant of a number, bool, enum or string type, not '[]int'`, at it. A module's generic struct is written through a named import (section 2.14), `J.Map(string, int)`, wherever an instance is, its arguments as any instance's, and `J.Key` among them a module's type too.

```ebnf
StructDecl  = identifier "::" ( "struct" [ "(" StructParam { "," StructParam } ")" [ "#modify" Block ] ] | "union" )
              "{" { FieldDecl } "}" .
StructParam = identifier ":" Type .
```

Every instance gives every parameter, so a parameter is a name and a type, nothing more: a `$` before its name is `a struct's parameters take no '$': each instance gives them all, as in Map :: struct (K: Type, V: Type)`, at the `$`; `using` is `a struct's parameter can't be 'using'`; a `..` before its type `a struct's parameter can't be '..'`; and a default value, for now, `a struct's parameter can't have a default value, for now`, at its `=`. A struct with no parameters has no parentheses: `struct () { }` is `a struct with no parameters has no '()', as in Vec2 :: struct { x: float; }`, at the `(`. Only a struct takes parameters, for now: `union (` and `union #tagged (` are `a union can't take parameters, for now`, at the `(`.

```rig
#import "Basic";

Pair :: struct (A: Type, B: Type) { first: A; second: B; }
Ring :: struct (T: Type, N: int) { items: [N]T; count: int; }
List :: struct (T: Type) { value: T; next: *List(T); }

push :: (r: *Ring(int, 4), v: int) {
    r.items[r.count] = v;
    r.count += 1;
}

main :: () {
    p: Pair(string, int);
    p.first = "ann";
    p.second = 36;
    r: Ring(int, 4);
    push(*r, 7);
    push(*r, 8);
    tail: List(int) = .{2, null};
    head: List(int) = .{1, *tail};
    print("{} {} {}\n", p, r.items, head.next.value);
    print("{} {}\n", size_of(Ring(int, 4)), (cast(*Type_Info_Struct) type_info(Pair(string, int))).name);
}
```

```text
{first = "ann", second = 36} [7, 8, 0, 0] 2
40 Pair(string, int)
```

**Instances.** An instance is written wherever a type is (section 3.1): a variable's, a parameter's, a field's or a result's type, behind a pointer, in an array, a view or a resizable array, in a cast, `size_of` and `type_info`; and where a value goes, as a call of its generic, and as a literal's type (below). It gives one argument per parameter, in order: `'Map' takes 2 arguments, but 1 was given`, at the name (`Map()`, `'Map' takes 2 arguments, but 0 were given`). An argument starting with `*`, `[` or `$` (a generic procedure's parameter's, section 7.11), or a name, with or without arguments of its own, before a `,` or the `)`, is written as a type; any other is an expression, `4`, `N + 1`, `.B`, `"hi"`, `#type (int) -> int`, and so are `size_of(...)` and `type_info(...)`, as everywhere: `pad: Pad(size_of(T));`. So a procedure type is written with `#type` there, as where any value goes (section 5.20): `Box(#type (int) -> int)`, while `Box((int) -> int)` reads `(int)` as an expression in parentheses, and is `expected ')', found '->'`.

- A type parameter takes a type: one written as a type, or an expression that names one (section 5.20). Anything else is `argument 1 of 'Map' must be a type, for 'K: Type'`, at it.
- A constant parameter takes a constant: an expression, or a name, which is read as the value it names, `Ring(int, SIZE)`. It converts to the parameter's type as a call's argument does (section 5.10: `argument 2 of 'Ring' has type 'string', which can't be converted to 'int'`, `300 doesn't fit in 'u8'`), `.B` meeting an enum's, and must be known while compiling (section 5.9): `argument 2 of 'Ring' must be known while compiling, for 'N: int'`. A type there is `'int' is a type, not a value` (`'*int' is a type, not a value`, `'Ring(int, 2)' is a type, not a value`). A name with arguments of its own that names no generic struct is a call there, as where any value goes: `twice(2)`, calling a procedure, is never known while compiling (`argument 2 of 'Ring' must be known while compiling, for 'N: int'`), and one that names no procedure is what it is for any call, `unknown identifier 'Nope'` or `'Mode' isn't a procedure, so it can't be called`. The arguments are checked where the instance is written, as an array's count is.

The generic's name alone names no type: `x: Map;` and `*Map` are `'Map' is generic; write its arguments, as in Map(K, V)`, at the name, its parameters' names in the example. A struct without parameters takes no arguments: `Vec2(int)` is `'Vec2' isn't generic, so it takes no arguments`, and a name that names no type is what it is for any type, `unknown type 'Nope'` or `'main' is not a type`.

**One type per set of arguments.** Instances given the same arguments are one type, program-wide, however each is written: types are the same when they are the same type (section 3.1), constants when they have the same type and value, strings when they have the same bytes, floats when they have the same bits, as for a generic procedure's (section 7.11): with `F :: struct (V: float64)`, `F(-0.0)` and `F(0.0)` are two types, though `-0.0 == 0.0`. `Ring(int, 4)`, `Ring(int, 2 + 2)` and `Ring(int, cast(u8) 4)` are one type; `Ring(s64, 4)` and `Ring(int, 5)` are two others. `Ring(int, 4)` is that one type wherever it's written: where a value goes (below), as an alias's value, `R4 :: Ring(int, 4);`, inside a generic procedure's instance with `T = int`, `Ring(T, 4)`, in another file of the program, or in a `#run`: `R4 == Ring(int, 2 + 2)` is true everywhere. An instance is named by its generic and its arguments as the program would write them, a type as messages name it, a constant by its value: `Map(string, int)`, `Map(int, Map(string, *u8))`, `Ring(int, 4)`, `Ring(float32, 1)` (`float` is `float32`), `Labeled("hi")`, `Tag(Mode.B)`, `Flag(true)`. Messages name it so, and so does its type information (section 3.16); Basic's `print` writes its value as any struct's.

**#modify.** A generic struct may carry a `#modify` block after its parameters, right before its fields (section 7.12): code run while compiling, once for each set of arguments its uses give, before an instance is made, that may refuse them or change them. The instance a written type names is then the one for the arguments the block left, found or made as any other, and named by them wherever it is written: with `Box :: struct (T: Type) #modify { if T == u8 { T = int; } return true; } { v: T; }`, `Box(u8)` and `Box(int)` are one type, `Box(int)`, as a variable's type, an alias's value, a literal's type, an operand of `==` (`Box(u8) == Box(int)` is true), in messages and in its type information (section 3.16), and a generic procedure's `Box($T)` binds `T = int` from it. The struct's own fields, `next: *List(T);`, and that `Box($T)` in the instance's signature give the block the instance's arguments again, so they name the same instance only when the block leaves its own result as it is, as this one leaves `int`: a block that changes it names a different instance there, a `*List(u32)` field in a `List(u16)` (section 7.12). A block that returns `false` refuses the instance at the written type's name, `'Box' refused T = string: no strings in a box`, at each use that gives those arguments, followed by the use's chain; a block that fails as it runs is said once, followed by the line of the instance the arguments would have made, `    in 'Box' with T = string, used at PATH:L:C`. Either way the use has no type, and says nothing more.

**Where values go.** An instance is written where a value goes as a call of its generic, `Pair(string, int)` (section 5.20): it is a type there, as `Vec2` is, so it may be an operand of `==` and `!=` with another type, a `$T: Type` argument, `zero(Pair(u8, bool))`, and an alias's value, `Int_Pair :: Pair(int, int);` (section 3.22). It is a literal's type too, of a struct literal or an array literal's elements (section 5.17): `Pair(string, int).{"ann", 36}`, `Pair(u8, u8).[.{1, 2}]`, and a constant may hold one, `ORIGIN :: Pair(int, int).{0, 0};`. Anywhere else it is no value: `x := Pair(string, int);` is `'Pair(string, int)' is a type, not a value`, at its name, unless its count or one of its arguments has a mistake, which is said instead, as where a type goes; a mistake inside the instance, such as `Ring(int, -2)`'s negative count in `items: [N]T;`, is said as well, as the instance's (below).

```rig
#import "Basic";

Pair :: struct (A: Type, B: Type) { first: A; second: B; }
Ring :: struct (T: Type, N: int) { items: [N]T; }

Int_Pair :: Pair(int, int);
ORIGIN :: Int_Pair.{0, 0};

zero :: ($T: Type) -> T { return T.{}; }

main :: () {
    p := Pair(string, int).{"ann", 36};
    pairs := Pair(u8, u8).[.{1, 2}, .{3, 4}];
    print("{} {} {}\n", p, pairs[1], ORIGIN);
    print("{} {}\n", Int_Pair == Pair(int, int), Ring(int, 4) == Ring(int, 2 + 2));
    print("{}\n", zero(Pair(u8, bool)));
}
```

```text
{first = "ann", second = 36} {first = 3, second = 4} {first = 0, second = 0}
true true
{first = 0, second = false}
```

**Inside the struct.** In its fields' types and array counts, a type parameter is the type the instance gives and a constant parameter the constant, `items: [N]T;`, hiding a top-level declaration of its name; an instance's fields see its own parameters only, never those of a generic procedure's instance whose code names the instance (section 7.11). Each instance is laid out as any struct (section 3.9). A field may point at its own instance, view it or hold a resizable array of it, `next: *List(T);`, `kids: [..]Tree(T);`, or hold another instance that points back at it, but holds itself by value no more than any struct does. An instance may be a `using` field's type, `using base: Base(T);`, and a `using` parameter's, `(using b: *Base(u16))`, whose fields it reaches as its own (section 3.21), and a pointer to an instance converts to one to the instance it holds through a `using` field, `*Derived(u16)` to `*Base(u16)`. Its parameters are read only inside it, for now: `m.K` is the usual `'Map(string, int)' has no field 'K'`.

**Procedures over instances.** A procedure takes an instance as it takes any struct, `push :: (r: *Ring(int, 4), v: int)`. A generic procedure takes any instance of a generic struct and binds its own parameters from that instance's arguments, a type's or a constant's (section 7.11): `map_add :: (m: *Map($K, $V), key: K, value: V)` is called with a `*Map(string, int)` and makes `map_add(K = string, V = int)`; `ring_sum :: (r: Ring($T, $N)) -> T`, given a `Ring(u8, 3)`, has `T = u8` and the constant `N = 3`; `dot :: (a: Vec($N), b: Vec(N))` takes two of one size; and a `using` parameter of one, `(using m: *Map($K, $V))`, reaches its fields. This is how a procedure reaches a struct's parameters from outside it.

**Type information, `#run` and the debugger.** An instance's description (section 3.16) is a `Type_Info_Struct` named as the instance, `Map(string, int)`, whose `parameters` hold its arguments, an `Any` each, in the order its generic declares them: a type's is a `*Type_Info`, the type's description, read through a cast, `(cast(**Type_Info) info.parameters[0].value_pointer).*`, and a constant's is its value, `4` for `Ring(int, 4)`'s `N`, `"hi"` for `Labeled("hi")`'s `S`. Any other struct's `parameters` are empty, a plain struct's and an anonymous member's in an instance alike. Basic's `print` writes an instance's value as any struct's, `{items = [1, 2, 3]}`, without its name, which a program reads from its description. Code run while compiling (section 7.8) uses instances as the program does, the same types with descriptions laid out the same, and a `#run`'s value of an instance's type is baked as any struct's is, `R :: #run make_ring();` for a `make_ring` that returns a `Ring(int, 3)`. An instance's field may hold a `#run`, an array's count, which is that instance's and sees its parameters: `Buf :: struct (N: int) { data: [#run round_up(N)]u8; }` makes `Buf(5)` 8 bytes for a `round_up` to a multiple of 8. A debugger sees each instance as a struct type of its own, named as the instance, at its generic's line, though gdb shows a few names as C++ would read them, `Box(*u8)` as `Box* u8` (section 10.7).

**The generic's own mistakes.** What its declaration says that doesn't depend on its arguments is checked once, at the generic, whether any use makes an instance or none does, with no chain (below). A parameter named as an earlier one is `'T' is already declared at PATH:L:C`, at the later one, and so is a field named as a parameter, or as an earlier field, in its braces or in an anonymous member's, as for any struct (section 3.19); a parameter named as a built-in type is `'int' is a built-in type`, as for a struct (section 3.1). Its fields' types are resolved with its parameters taken as types and constants still to be known: a name declared nowhere is `unknown type 'Nope'`, a constant parameter's name `'N' is not a type` (one whose own type is a mistake, `T: Typ`, says nothing more: its mistake is said once), and `void` anywhere but behind a pointer `'void' is only a pointer's target, as in *void` (section 3.10). An instance in a field's type is checked there as one in a generic procedure's signature is (section 7.11): its name must be a generic struct's, `a: *Nope(T);` being `unknown type 'Nope'` and `a: *Vec2(T);` `'Vec2' isn't generic, so it takes no arguments`, it gives one argument per parameter, `'Map' takes 2 arguments, but 1 was given`, and where the struct takes a constant, an argument that is a written type other than a name or a call is no value, `a: *Ring(T, *int);` being `'*int' is a type, not a value`; a generic struct it names whose own check said a mistake can't be instantiated with it, and that counts as one of this generic's. An array's count and an instance's other arguments in a field's type depend on the arguments, so they are each instance's to check: `a: Box(Nope);` is `unknown type 'Nope'` once per instance, with its chain. A generic struct with any of these mistakes, or with a parameter's type refused (above), makes no instance: its uses have no type and say nothing more. An alias a field's type names is worked out as the generic is checked, and what it says is its own mistake, or that of an instance its value lays out, never the generic's. One already being worked out then, because its value needs the generic, as `Ptr :: *Node(int);` declared before `Node :: struct (T: Type) { v: T; kids: [..]Ptr; }`, is no circle (section 4.8): its name in the field's type is checked once the alias is worked out, before any instance of the generic is laid out, and what that says is still the generic's own, said once, at the generic and with no chain, as in the other order: with `kids: [..]Ptr(T);`, `'Ptr' isn't generic, so it takes no arguments`, and the generic makes no instance.

**Errors inside an instance.** A mistake that depends on an instance's arguments, in an array's count (`items: [N]T;` with `N = -1`), in an instance's argument in a field's type, or in its layout, is that instance's. It is said once, however many uses share the instance, and followed, after its caret, by the instance's chain, as an error inside a generic procedure's instance is (section 7.11): a line naming the instance, its bindings and where the type that made it was written, `    in 'Ring' with T = int, N = -1, used at main.rig:5:8`, then a line for the instance, a struct's or a procedure's, whose fields, signature, default values or body wrote that type, and so on out to the one written outside any instance. An instance that holds itself by value is the usual `'Bad(u8)' contains itself; it can hold a pointer to itself, *Bad(u8)`, named as the instance, at the generic's name, with its chain. Instances made inside one another, struct instances too, nest at most 1000 levels deep (section 9.4): a generic whose instances' fields each name a deeper one behind a pointer, `next: *Grow(*T);`, would make them without end, and the one to be made inside the instance 1000 levels deep is refused where it's used, `'Grow' is instantiated more than 1000 levels deep, each instance's fields making the next`, with the chain, and has no type. Held by value, `inner: Wrap(Wrap(T));`, the instances are laid out inside one another, and meet the limit on declarations worked out inside one another first, said once, naming the innermost instance, with the chain.

```rig error
Ring :: struct (T: Type, N: int) { items: [N]T; }
make :: (v: $T) -> Ring(T, -1) { r: Ring(T, -1); return r; }

main :: () {
    c := make(1);
}
```

```text
example.rig:1:44: error: an array's count can't be negative (-1)
    Ring :: struct (T: Type, N: int) { items: [N]T; }
                                               ^
    in 'Ring' with T = int, N = -1, used at example.rig:2:20
    in 'make' with T = int, called at example.rig:5:10
```

## 4. Declarations and scope

### 4.1 Declarations

A declaration of a name binds it to a constant, a variable, a procedure, a struct, a union, an enum or a C library (section 7.6), and uses `:`. The top level also holds `#load`s, declarations that name no value but another file of the program (section 2.13), `#run`s, which name nothing and run code while compiling (section 7.8), `#if`s, which name nothing either, and whose taken branch's declarations are the top level's (section 4.9), and operators, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, procedures that declare no name either, which only a use of their operator calls (section 7.13). The forms of a declaration of a name are:

| Form | Declares |
|---|---|
| `name :: (params) -> results { ... }` | a procedure (section 7) |
| `name :: (params) -> results #c_call { ... }` | a procedure that C can call (section 7.6) |
| `name :: (params) -> results #foreign libc;` | a foreign procedure (section 7.6) |
| `name :: (params) -> results #foreign libc "c_name";` | a foreign procedure of another C function, `c_name` (section 7.6) |
| `name :: #library "PATH";`, `name :: #library,dynamic "PATH";` | a C library of the program's or a module's own, named after `#foreign` (section 7.6); top level only |
| `name :: #system_library "NAME";` | a C library of the system (section 7.6); top level only |
| `name :: #system_framework "NAME";` | a framework of macOS (section 7.6); top level only |
| `name :: struct { fields }` | a struct type (section 4.5) |
| `name :: union { members }` | a union type (sections 4.5, 3.19) |
| `name :: enum Type { members }`, `name :: enum_flags Type { members }` | an enum type, `Type` optional (section 3.18) |
| `name :: expression;` | a constant (section 4.2) |
| `name :: Type;`, `name :: (params) -> results;` | a type alias (section 3.22) |
| `name : Type = expression;` | a variable with a type and a value |
| `name : Type;` | a variable, zeroed |
| `name : Type = ---;` | a variable, not initialised |
| `name := expression;` | a variable whose type is its value's |
| `a, b := call;` | several local variables, from a call's results (section 6.2); not at the top level |

Procedures, operators, structs, unions and enums are declared only at the top level: inside a body, `helper :: () { ... }` is `procedures can only be declared at the top level, for now`, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }` is `an operator is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }` (section 7.13), `Vec2 :: struct { ... }` is `structs can only be declared at the top level, for now`, `Value :: union { ... }` is `unions can only be declared at the top level, for now`, and `Mode :: enum { ... }` is `enums can only be declared at the top level, for now`. So are libraries: `raylib :: #library "lib/raylib";` in a body is `#library can only be at the top level, as in raylib :: #library "lib/raylib";` (`#system_library can only be at the top level, as in opengl :: #system_library "opengl32";` for a system library, and `#system_framework`'s for a framework, section 2.7). Constants and variables are declared at the top level (as global constants and global variables) or inside a body (as local ones).

After `::`, a `(` followed by `)`, by `..`, by `using` (a `using` parameter's, section 3.21), by `$` (a type or constant parameter's, section 7.11), or by an identifier and `:` or `:=` begins a procedure's parameter list (a parameter written `n := 0` is an error there, section 7.2); any other `(` begins a constant's value, so `N :: (1 + 2);` is a constant. A signature, or a `(` whose `)` is followed by `->`, as `(int) -> int`'s is, that reaches its `;`, outside parentheses and brackets, before any `{`, any directive but `#c_call`, the next declaration (an identifier that starts a line, followed by `::`) or the end of the file, `Cb :: (n: int) -> int;`, is a procedure type's alias instead (sections 3.22, 7.1, A.2), at the top level and in a body. After a single `:`, a `(` begins a procedure type (section 3.15), the variable's: `op : (int) -> int = negate;`.

### 4.2 Constants

```ebnf
ConstDecl = identifier "::" Expression ";" .
```

`N :: e;` declares the constant `N` with the value of `e`, which must be known while compiling (section 5.9). A constant holds one of these:

- a number, an enum's value (section 3.18) or a `bool`;
- a pointer: `null`, or a string literal's address (`GREETING :: cast(*u8) "hi";`, or `NAME.data` for a string constant `NAME`);
- a procedure (below);
- data: a string (`NAME :: "rig";`), or a struct or an array (`ORIGIN :: Vec2.{3, 4};`, `PRIMES :: int.[2, 3, 5, 7, 11];`) whose fields and elements hold these in turn, nested to any depth: numbers, enums' values, `bool`s, pointers as above, procedure values, strings, structs and arrays. It is written as a literal of such values, as another constant holding data, or as a part of one (`COPY :: PRIMES;`, `LINE :: Line.{a = ORIGIN};`, `START :: LINE.a;`): constant data (section 5.9). A field a struct literal leaves out is zero, as in any literal (section 5.17).

A constant's value may also be a `#run`, worked out by running code while compiling (section 7.8): `LIMIT :: #run triangle(4);`, `PRIMES :: #run primes();`. It holds what the `#run` gives, baked into the program as if it had been written: any of the above but a pointer other than `null`, and views too, as its own value or inside its data, which a written constant can't hold (below). A view's elements are then read-only data of the constant's, as its strings' bytes are.

A value that isn't known while compiling is `the value of constant 'N' isn't known while compiling`, at the value, or at the first value inside its literals that isn't: in `LIVE :: Holder.{n = count};`, for a variable `count`, at `count`. A pointer, the constant's own or one inside its data, is `null` or a string literal's address; a cast that makes any other pointer, from a number, a procedure or a pointer variable (`cast(*int) 4096`, `cast(*void) add`), is `a constant's pointer can only be null or a string literal's address`. So is a string literal's address moved through a `using` field (section 3.21), where it converts to the pointer it goes into or in a cast around it: with `S :: "abcdefgh12345678";` and `W :: cast(*Player) S.data;`, `H :: Holder.{W};`, for a `*Entity` field, and `X :: cast(*Entity) W;`, at the value, since the linker writes the address as it is. So is a type's description's address, `type_info(T)` (section 5.19), as it is or cast, and a value converted to `Any` (section 3.16), which holds addresses: `INFO :: type_info(int);` is refused so, at the value, and so is `HELD :: Holder.{a = 5};`, for an `Any` field `a`, at the value converted to `Any` (the `5`). A written constant makes no view, as its own value or inside its data, since a view would see memory of its own: `VIEW :: cast([]u8) "hi";` is `a constant can't hold a view; only a string or an array can be one`, at the value, and so is an array given to a view field, a `#run`'s array included. A `#run`'s view is copied (above), so a constant may hold one wherever it comes from: the `#run` itself, another constant holding it (`V2 :: V;`), or a part of one, in a literal too (`H :: Holder.{v = V};`). A view field that a struct literal leaves out is allowed: it is the empty view. So is a resizable array field left out, the empty array, though no constant can hold a resizable array otherwise, since no literal makes one: `E :: H.items;`, for such a field `items` of a constant `H`, is `a constant can't hold a resizable array; no literal makes one`, at the value (section 3.17). Where a view is needed, an array constant converts to one, and a string constant is one already (section 3.13).

A constant that names a procedure, `OP :: add;` (or `OP :: OTHER;`, where `OTHER` names one), stands for that procedure: its type is the procedure's type (section 3.15), and `OP(1, 2)` calls `add` as `add(1, 2)` does. Casts may be written around the name when they end at the procedure's own type, as `cast((int, int) -> int) cast(*void) add` does; a constant that would name a procedure as another type is refused, since a call of it calls the procedure: `'add' is a '(int, int) -> int', so a constant can't name it as a '(int) -> int'`. A constant cannot name `main`, which is no value (section 7.4), nor a variadic foreign procedure or a procedure with parameters after its `..T` one, which are none either (section 3.15).

A constant whose value names a type, a type's name, `*X` or any type written where a value goes (section 5.20), is a type alias (section 3.22): the type under a second name, no value. Its value is a type, so none of the above is asked of it, and it holds nothing at run time.

A constant has the type of its value: untyped when the value is an untyped constant, so `LIMIT :: 100;` meets types as the literal `100` does, and typed otherwise (`MASK :: cast(u8) 0xF0;` is a `u8`, `NAME :: "rig";` a `string`). A `#run`'s value is always typed, a number included: `LIMIT :: #run triangle(4);` is an `int` when `triangle` returns one, and `C :: #run 7;` an `int` too (section 7.8).

A use of a constant that is a number, a `bool`, a pointer or a procedure reads no storage: each use is its value, a string literal's address pointing at the literal's bytes (section 3.8). Nor does a use of constant data that folds (section 5.9): its fields, its elements at constant indexes, its `.count` (`N :: PRIMES[2];`, `[PRIMES.count]int`); nor a use of a string constant, or of a string part of constant data, where it converts to a `*u8` (`puts(NAME)`, section 3.8): each such use is its literal's address, and needs only the literal's bytes. Constant data used at run time otherwise, indexed by a variable, gone over by `for`, seen as a view, passed or copied whole, lives once in the program's read-only data (section 10.3), however many uses read it, and each use reads it there. A number, a `bool`, `null` or a procedure occupies no storage of its own. But a debugger shows every constant (section 10.7), so a constant holding data is in the program's read-only data once all the same where no code reads it, used only as above or not at all, and so is a pointer constant holding a string literal's address, as 8 bytes holding that address, and a body's constant naming a procedure that hides a name a debugger shows, as 8 bytes holding the procedure's address: they are there for the debugger, and the uses stay as they are. In such data, which no code reads, a foreign procedure's address is null when the program doesn't otherwise use that procedure (call it or take its address), so the program needs no C function it didn't already (section 7.6). A constant declared in a nested block that can't run, one after code that can't go on in the block around it (as after a `return`, `break` or `continue`, or after a block or an `if` that always ends in one: sections 6.9, 6.10), is one exception: no debugger can stop in its block, so it isn't recorded, and its data isn't there. A constant that hides a name (section 4.7), declared after such code in its own block, is the other: it would hide the name only where there is no code, so it isn't recorded either. The constants after it that hide nothing are, as any of the block's.

No part of a constant can be assigned to or have its address taken: a constant is not a place (section 5.1), nor is any field or element of one, a string constant's bytes included. `PRIMES[0] = 1;` is `can't assign to 'PRIMES': it's a constant`, as `N = 1;` is `can't assign to 'N': it's a constant`, and `*ORIGIN.x` is `can't take the address of 'ORIGIN': it's a constant`.

A local constant, declared in a body, holds what a top-level one does, by the same rules. Its data is in the program's read-only data whether code reads it or not, once for the whole program however often its block runs. The two exceptions above are a body's: a constant in a block that can't run, and a hiding one after code that can't go on, have no data there.

```rig
puts :: (s: *u8) -> s32 #foreign libc;
printf :: (format: *u8, ..) -> s32 #foreign libc;

Vec2 :: struct { x: int; y: int; }

KIB :: 1024;
MIB :: KIB * KIB;
NAME :: "rig";
ORIGIN :: Vec2.{3, 4};
PRIMES :: int.[2, 3, 5, 7, 11];
N :: PRIMES[2];

main :: () {
    small : u16 = KIB;
    big : u64 = MIB;
    HALF :: MIB / 2;
    if big / HALF == 2 && small == 1024 { puts("constants"); }
    grid : [N]int;
    total := 0;
    for PRIMES { total += it; }
    printf("%s %lld %lld %lld\n", NAME, grid.count, total, ORIGIN.x + ORIGIN.y);
}
```

```text
constants
rig 5 28 7
```

### 4.3 Variables

```ebnf
VarDecl = identifier ":" Type [ "=" ( Expression | "---" ) ] ";"
        | identifier ":=" Expression ";" .
```

A variable is a place in memory holding a value of its type, which can change.

- `x : T = e;` declares `x` of type `T`; the value of `e` converts implicitly to `T` (section 3.13).
- `x := e;` declares `x` with the type of `e`. An untyped constant gives its default type (`x := 5;` is an `int`, `x := 1.5;` a `float32`); `null` and a literal without its type cannot give one.
- `x : T;` declares `x` of type `T` and sets it to the zero value of `T`.
- `x : T = ---;` declares `x` of type `T` and leaves it uninitialised: a local holds whatever its memory held, an unspecified value, until it is assigned. `---` needs a type: `x := ---;` is `'---' needs a type, as in x : int = ---;`.

The **zero value** of a type is all bytes zero: 0 for numbers, `false`, `null` for a pointer and for a procedure value, every element of an array zero, a view or string with count 0 and data null, a resizable array with count 0, data null, allocated 0 and an allocator whose procedure is null (section 3.17), and every field of a struct zero.

A local variable is declared after its value is worked out, so `x := x + 1;` in an inner block reads the outer `x` (section 4.7).

**Global variables** are declared at the top level in the same forms, one name at a time. A global lives in the program's file, not on the stack, so its initial value must be known while compiling: `a global's value must be known while compiling, for now`. That allows:

- a constant (section 5.9);
- a struct or array literal whose values are all known while compiling, nested literals included;
- constant data (sections 4.2, 5.9): a constant holding data, a field or an element of one, or any of these as a field or element of a literal (`origin := ORIGIN;`, `line := Line.{a = ORIGIN};`, `op : (int, int) -> int = OPS[0].run;`). The global gets a copy of the value, its own to change; a string's bytes stay its literal's, read-only, unless a `#run` gave them (below);
- for a view, an array literal, or an array that is constant data (`primes : []int = PRIMES;`): the compiler makes a global array of its own for it, a copy, and the view points at it;
- a string literal or a string constant, as a `string`, a `*u8` or a `[]u8`, or through casts that keep its address (`cast(*void) cast(*u8) "x"`), or as a field or element of one: the linker writes the literal's address into the global. A literal's address cast to an integer is not allowed;
- a procedure's name, or a constant that names one, as a procedure value or cast to `*void`, or as a field or element of a literal: the linker writes the procedure's address (section 3.15);
- a type's description's address, `type_info(T)` (section 5.19), as it is, through casts to other pointer types (`cast(*Type_Info_Struct) type_info(Node)`), or as a field or element of a literal, a cast of such a literal or a field of one included: the linker writes the description's address, as for a string literal. A description's address cast to an integer is not allowed;
- a `#run` (section 7.8), or a constant holding one's value, or either as a field or element of a literal (`numbers : []int = #run make();`, `copy := NAME;` for `NAME :: #run name();`). The global gets its own copy of the value, writable, and unlike a literal's, its strings' bytes are copied too, as its views' elements are: into data of the global's own, which the program may change (`copy[0] = 82;`).

A value converted to `Any` (section 3.16) is not allowed, for now, alone or in a literal, whatever the value: `any : Any = 7;` and `held := Holder.{a = 5};`, for an `Any` field `a`, are `a global's value must be known while compiling, for now`, at the value converted, or at the global's whole value when that is a cast to `Any` (`any := cast(Any) 7;`), or a cast or a field of a literal holding one (`held := cast(Holder) Holder.{a = 5};`).

Nor, for now, is a string literal's, a procedure's or a type's description's address moved through a `using` field (section 3.21), where it converts to the pointer it goes into or in a cast around it, alone or in a literal: with `W` above (section 4.2), `g : *Entity = W;` and `t : *Type_Info = cast(*Wrap) type_info(int);`, for a `Wrap` holding its `Type_Info` 8 bytes in, are `a global's value must be known while compiling, for now`, at the value, since the linker writes the address as it is. One converted through a field at offset 0 is the address itself, and allowed.

A global with no value, or with `---`, starts at zero.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

Pair :: struct { a: int; b: int; }

counter : int;
start := 5;
origin := Pair.{1, 2};
primes : []int = .[2, 3, 5, 7];
greeting := "hello";
c_greeting : *u8 = "hello from C's side";

main :: () {
    counter += start;
    if counter == 5 && origin.b == 2 && primes[3] == 7 && greeting.count == 5 { puts("globals"); }
    puts(c_greeting);
}
```

```text
globals
hello from C's side
```

### 4.4 Procedures

A procedure is declared at the top level with its signature and either a body or `#foreign`. Section 7 describes procedures, their parameters and results, and calls.

```rig fragment
square :: (x: int) -> int { return x * x; }
```

A procedure's name is called (section 5.10), and used anywhere else it is a procedure value, the procedure's address, whose type is the procedure's signature (section 3.15): it can be stored, passed, returned, compared and called through.

### 4.5 Structs

```ebnf
StructDecl  = identifier "::" ( "struct" [ "(" StructParam { "," StructParam } ")" [ "#modify" Block ] ] | "union" )
              "{" { FieldDecl } "}" .
StructParam = identifier ":" Type .
FieldDecl   = [ "using" ] identifier ":" Type ";"
            | ( "struct" | "union" ) "{" { FieldDecl } "}" ";" .
TaggedDecl  = identifier "::" "union" "#tagged" [ identifier ] "{" { identifier ":" Type ";" } "}" .
```

A struct declaration declares a type with named fields, each followed by `;`, the last one too, or, with parameters, a generic struct, whose instances are types (section 3.23); a union declaration, with `union`, one whose members are all at offset 0 (section 3.19); and with `union #tagged`, a `TaggedDecl`, a tagged union, whose tag says which member it holds (section 3.20). All are declared at the top level only. Among a struct's or a union's fields, `union { ... };` and `struct { ... };` are anonymous members, whose fields are reached as the outer one's own (section 3.19), and `using` before a field's name makes the fields of the struct it holds, or points at, reached as the outer one's own too (section 3.21). Two fields of one name, in one pair of braces or across an anonymous member's, are `'x' is already declared at PATH:L:C`. Section 3.9 gives the layout; section 5.17 the literals that make struct values; section 5.12 access to fields.

A struct's name, or a union's, is a type, not a value: used as a value it is `'Vec2' is a type, not a value`, but where a type may be written as a value, as an operand of `==` with another type, `Vec2 == Vec2` (section 5.20). A generic struct's name alone is no type, nor a value: wherever it is used, `'Map' is generic; write its arguments, as in Map(K, V)` (section 3.23).

### 4.6 The top level

Procedures, structs, unions, tagged unions, enums, global variables, global constants and libraries (section 7.6) make up the top level, with the `#load`s, the `#import`s, the `#run`s, the `#if`s and the operators, which declare no name (sections 2.13, 2.14, 7.8, 4.9, 7.13): an operator is in no scope, and no name means it. A top-level `#if`'s taken branch's declarations are the top level's, as if written in place of the `#if`, and a branch not taken's are nothing of the program's (section 4.9).

The top level is per scope (section 2.14): the program has one, and each module has one, holding the declarations of every file of the scope (section 2.13), as if they were written in one file, but for each file's `#scope_file` ones, which are that file's alone. A scope's declarations share one set of names with each of its files' `#scope_file` names: a global cannot take a procedure's name, nor a struct a constant's, whether they are in one file or in two (`'x' is already declared at PATH:L:C`, naming where the first one is), and a `#scope_file` name in one file takes the name from the scope's other files too. The declarations are taken file by file in load order, and of two, the first keeps the name and the later is reported, naming the first. Two files' `#scope_file` names never meet, and names of different scopes never clash: a program that imports Basic may declare its own `min`, `Table`, `sort` or `hash`, and its code means its own, Basic's code Basic's. The predeclared names (section 2.5) and Preload's public names are taken in every scope (section 2.14): a declaration of one, in the program or in any other module, is refused at its own name, `'Allocator' is already declared at .../Preload/module.rig:L:C`, and every use of the name means the predeclared or Preload's one.

Every top-level declaration is visible in every file that sees it (section 2.14), before its declaration as well as after it: a procedure may call one declared after it or in another file of its scope, a struct may hold one declared after it, and a constant may be defined from one declared after it. An enum's members are not top-level names: they are reached through their enum (section 3.18).

### 4.7 Scope

A **block** is a sequence of statements in braces (section 6.1). A procedure's body is a block, and so is each body of an `if`, `else`, `while` and `for`, and a `push_context`'s (section 6.13). A `defer`'s statement is a scope of its own too, even when it isn't written in braces (section 6.12). So are a switch's case's statements, up to the next case or the switch's `}` (section 6.14). An `#if`'s branch is written as a block but makes no scope: in a body, the taken branch's statements are the enclosing block's (section 4.9), which is the deferred statement's when the `#if` is one (`defer #if c { x := 1; }`).

- A name declared in a block, a local variable or a local constant (a type alias too, section 3.22), is visible from the end of its declaration to the end of the block, including in blocks nested inside it.
- A procedure's parameters are declared in its body's block. They are in scope in its default values too, hiding the top level's names of theirs there as in the body, but can't be used (section 7.2).
- An instance of a generic procedure's type and constant parameters, `T` bound to `int` in `max(T = int)`, and `N` to `3` and `T` to `int` in `ring(N = 3, T = int)`, are declared in its body's block too, as its parameters are, and are names in its signature and default values, after the blocks and the `using` parameters' fields and before the top level (section 7.11).
- A `for` loop declares its iterator (`it` or the name given) and `it_index` in its body's block (section 6.8).
- The fields of a procedure's `using` parameters' structs are names in its body and its default values, after its blocks and before the top level, and can't be used in its default values either (section 3.21).
- A name declared at the top level is visible in every file that sees it (section 2.14): every file of its scope, unless it is `#scope_file`, and, when it is public, every file that imports the scope; unless hidden.

A name is looked up from the innermost block outwards, then among the fields of the procedure's `using` parameters (section 3.21), then among an instance's type and constant parameters (section 7.11), and then at the top level, from the file the name is written in (section 2.14): the predeclared names, the file's `#scope_file` names, its scope's own names, its imports' public names, then Preload's. A block may declare a name that an enclosing block, or the top level, already declares; the new declaration **hides** the outer one until the end of the block. The same block may not declare a name twice: `'x' is already declared at PATH:L:C`. Since parameters are in the body's block, a local cannot take a parameter's name. A name that is declared nowhere is `unknown identifier 'foo'`, unless a `#load` has failed (section 2.13), a top-level `#if`'s condition has an error, a block comment is never closed (section 9.2), or, for a name used after it in the same body, a body `#if`'s condition has an error (section 4.9), or, for one in a procedure's body, the procedure has a `using` parameter whose type, or that of a `using` field reached through it, is unknown (section 9.2).

```rig
puts :: (s: *u8) -> s32 #foreign libc;

x := 1;

main :: () {
    if x == 1 { puts("the global"); }
    x := 2;
    {
        x := x + 10;
        if x == 12 { puts("the inner block's"); }
    }
    if x == 2 { puts("main's"); }
}
```

```text
the global
the inner block's
main's
```

### 4.8 Order and cycles

Top-level declarations can be in any order. Each global variable, global constant, struct's or union's layout (its anonymous members' with it, section 3.19) and enum's members' values is worked out where it is first needed, so in `A :: B + 1; B :: 2;` the constant `A` is 3.

A declaration whose value needs itself, directly or through others, is an error, reported once per cycle at the declaration being worked out when the cycle closed:

```rig error
A :: B + 1;
B :: A * 2;

main :: () {}
```

```text
example.rig:1:1: error: 'A' is defined in terms of itself
    A :: B + 1;
    ^
```

The same holds for a global variable's value, an enum's member's value that needs its own enum (through another enum or a `#run`), reported at the enum, which is worked out whole, so `E :: enum { A :: cast(int) F.B; }` with `F :: enum { B :: 3; C :: cast(int) E.A; }` is a cycle though `B` needs nothing of `E` (in its own body, a member worked out already is no cycle, section 3.18), a struct's or a union's size (neither can hold itself, sections 3.9, 3.19) and a procedure's signature whose array count needs a global whose value calls it, and for a constant or a global whose `#run` reaches code that needs its value (section 7.8): `M :: #run k();`, where `k` returns `M`, is `'M' is defined in terms of itself`. So is a struct one of whose array counts runs code describing it, by `type_info` or by converting a value to `Any`, even behind a pointer, since the description needs the struct's layout (section 7.8).

A procedure's default values are worked out with its signature (section 7.2), so a default that needs that signature, directly or through another procedure's default, is a cycle too, reported at the procedure: `f :: (n: int = f(1)) -> int { ... }` is `'f' is defined in terms of itself`, and a `g` whose default calls an `h` whose default calls `g` is one cycle, said once.

A procedure's body is checked where a `#run` first reaches it, before the `#run` runs (section 7.8), so a body is worked out where it is needed too. A body needed while it is being checked, as `f`'s is by `x := #run f();` in its own body, or by a `#run` there that calls a procedure calling `f`, is a cycle of its own, reported at the `#run` that needed it: `'f' is defined in terms of itself`.

The chains of declarations worked out inside one another, bodies included, are limited to 1000 levels (section 9.4).

### 4.9 Conditional compilation: #if

```ebnf
IfDirective = "#if" Expression Block [ "else" ( Block | IfDirective ) ] .
```

`#if` compiles code for one system and not the other, or on any other condition known while compiling. `#if c { ... } else { ... }` is decided while compiling: the condition `c` is worked out, and the branch it picks, the **taken** branch, is part of the program, as if it had been written in place of the `#if`, while the other is not. It may be written at the top level, where its blocks hold top-level declarations (section 4.6), and as a statement in a body, where they hold statements (section 6).

**The system.** An enum and a constant are predeclared (section 2.5), visible everywhere: `Operating_System :: enum { WINDOWS :: 1; LINUX :: 2; MACOS :: 3; }`, the systems a program can be built for (section 3.18), and `OS`, a constant of it, the system the program is built for. rig builds a program for the system it runs on, so `OS` is `.WINDOWS` on Windows, `.LINUX` on Linux and `.MACOS` on macOS, in the program and in the code its `#run`s run while compiling (section 7.8), which sees the same `OS`. `OS == .WINDOWS` is a constant `bool` (section 5.9), the member taking `OS`'s enum from the other side of the `==` (section 3.18). `OS` is no integer: `cast(int) OS` is its number, 1, 2 or 3. Every check of the program, the one that decides the top-level `#if`s too (below), has the one `Operating_System`, so a constant declared as `OS` and used in a top-level condition is still of `OS`'s type in the code checked after. A top-level declaration can't take either name, and a local may hide them, as section 2.5 says.

**The condition** is a `bool` known while compiling (section 5.9): otherwise it is `the condition of '#if' must be a bool, not 'int'`, or `the condition of '#if' must be known while compiling`, at the condition. As an `if`'s, it needs no parentheses: the `{` of the branch ends it (section 6.5). The branches are always blocks in braces, and after `else` comes a block or another `#if`, the next arm of a chain: `#if A { ... } else #if B { ... } else { ... }`. The conditions are worked out in order until one is `true`, whose branch is taken; when none is, the last `else`'s block is, if there is one. Everything after the taken branch is not taken, the later conditions included, which aren't checked. `else if` after an `#if` is `an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }`, at the `if`: in a body it would be an ordinary `if` in the `else`, compiled whatever the condition.

A condition with an error takes neither branch, and neither is checked, so the condition's message is the only one about the `#if`.

**A branch not taken** is parsed and nothing more. Its syntax errors are reported (section 9.2), unless its `#if` was given up for a syntax error in its condition, whose branches aren't parsed: a mistake inside one is reported once the condition is fixed. An `#if` given up for a branch's `{` missing or a `}` too many in a branch, the `}` meant to close that branch found (section 9.2), leaves unparsed only what comes after that mistake, the branch whose `{` is missing or the branch's lines after the `}` too many, and the `else`s after them: a mistake there is reported once the brace is fixed, while the branches before are parsed and their syntax errors reported. But its names aren't declared, its types aren't resolved, its expressions aren't checked, its `#run`s don't run, its `#load`s and `#import`s aren't read (a file one of them names that isn't there is no error), and nothing of it is compiled into the program. So each branch may hold what would be an error on the other system: a C function only that system has, or a constant that can be worked out only there.

**At the top level** a branch holds what the top level holds: procedures, operators (section 7.13), structs, unions, enums, constants, global variables, libraries (section 7.6), `#load`s, `#import`s, `#run`s and other `#if`s, nested as deeply as blocks may be (section 9.4). The `#if` declares no name itself. The taken branch's declarations join the top level of the scope of the file holding the `#if` (section 4.6), as if written in place of the `#if`: visible wherever that file's declarations of their visibility are, before the `#if` and after it (section 2.14). The condition is worked out in that scope too, from that file: a module's `#if LEVEL > 1` reads the module's `LEVEL`, not the program's. `main` may be declared in a branch. Two branches of one `#if` may declare the same name, since only one is taken; a name declared both in the taken branch and outside it, in one scope's set (section 4.6), is `'x' is already declared at PATH:L:C`, at the later of the two. A branch's declarations may be written unindented, as C's `#ifdef` has them: only the branch's `}` ends it, or an `else` before which that `}` was forgotten (section 9.2).

- **When.** The top-level `#if`s are decided once the files outside every `#if` are read, before anything else is checked: file by file in load order (section 2.13), each file's in source order, and an `#if` nested in a taken branch where it is met. A taken branch's `#load`s and `#import`s are read then, and the top-level `#if`s of the files they reach are decided in their turn.
- **What a condition may use.** A top-level condition is worked out before the program is checked, from what is known by then: literals, the predeclared `OS` and `Operating_System`, and the constants declared outside every top-level `#if` that the condition's file sees (section 2.14), with what they need in turn (other constants, and the structs and enums whose sizes they take). A name the condition's file would see (section 2.14) declared in a branch of a top-level `#if` read by then, taken or not, at any depth, or in a file that only a taken branch loads and that has been read by then, reached from another top-level condition, directly or through constants and types, is `'LEVEL' is declared in a top-level #if, so it can't decide another top-level #if`, at the name: what the branches declare isn't known until the `#if`s are decided. When the name is declared in a file a taken branch's `#import` or `#load` brought in, or in one that file loads or imports in turn, outside every `#if` there or in a branch there already taken (while one of that file's `#if`s isn't decided yet, a name in its branches is said as above), the message names the branch's directive instead: `'LEVEL' is imported by an #import in a top-level #if, so it can't decide another top-level #if` when the directive is an `#import` (or a `#load` of a module's `module.rig`), and `'LEVEL' is loaded by a #load in a top-level #if, so it can't decide another top-level #if` when it is a plain `#load`, whatever the files it reads import in turn. One the file wouldn't see, another file's `#scope_file` name or a module's `#scope_module` one, say, is no name of the file's, and is `unknown identifier`. A name the file does see outside every `#if`, through an `#import`, must mean the same once every `#if` is decided. A taken branch, this `#if`'s or another's, that declares it, or loads a file that does, would hide the import's (section 2.14): that too is `'Byte' is declared in a top-level #if, so it can't decide another top-level #if` (or `is loaded by a #load in a top-level #if`), at the first use of the name the conditions reached. One that imports a second module that has it is `'Byte' is both m's (at PATH:L:C) and n's (at PATH:L:C); import one by name, as in M :: #import "m";` there (section 2.14). The branches were then picked on a meaning the name doesn't have, so none of the program's code runs while compiling, and the only other errors said are those found by then: syntax errors, files that can't be read, conditions' errors and mistakes in the top level's names, such as one declared twice. A branch may declare a name that only an import has when no condition reached it, and a branch not taken changes nothing. What has been read by then follows the order files are read in (under **Load order**, below), so a name that only a file not read yet declares is `unknown identifier`, or nothing while a `#load` or a condition has failed or a block comment is never closed (section 9.2). Running code would need the whole program checked, so a `#run` reached from a top-level condition, one in a constant's value included, is `a top-level #if's condition can't run code while compiling, for now`, at the `#run`, and so is a use of a generic that carries a `#modify` block, at the use (section 7.12), and a use of an operator whose typed operand is of a type that takes declared ones, at the operator, when that operator has a declaration of as many operands as the use, or for `!=` when `==` has one (section 7.13): the use would call it. An operator declared in a top-level `#if`'s branch isn't known there either, so a use it alone would serve says what the built-in operator says. A condition in a body has neither limit (below).
- **A condition with an error** leaves the program without whatever its branches might have declared, as a `#load` that fails leaves it without its file (section 2.13): no name anywhere in the program is then `unknown identifier` or `unknown type`, nor is `main` reported missing.
- **Load order** is the one the program would have with only its taken branches written: a taken branch's `#load` and `#import` take their places where the `#if` is (section 2.13). Diagnostics are sorted in it (section 9.1), and the top-level `#run`s run in it (section 7.8). The files are read in another order: the files outside every `#if` first, then, as each `#if` is decided in turn, a taken branch's `#load`s and `#import`s, every file they reach read at once, outside its own `#if`s. That order still decides two things about a file loaded more than once: it is named by the first of its `#load`s read, when they spell its path differently (section 9.1), and when it can't be read, it is reported there. A file loaded both in a taken branch and outside every `#if`, say, is named, and reported, at the first of its `#load`s outside; and when `main.rig` loads `a.rig` in one taken branch and `./d.rig` in a later one, and `a.rig` loads `d.rig`, the file is `d.rig`, and reported at `a.rig`'s `#load`, though `main.rig`'s comes first in load order.
- **Build programs** are known once the top-level `#if`s are decided (section 7.9): a `main` or an `#import "Compiler";` in a branch not taken doesn't count.

A C function that exists on one system only is declared in that system's branch, with a procedure that both branches declare, which the rest of the program calls on either:

```rig fragment
#if OS == .WINDOWS {
    Sleep :: (milliseconds: u32) #foreign libc;           // kernel32's (section 10.6)
    sleep_ms :: (ms: int) { Sleep(cast(u32) ms); }
} else {
    c_usleep :: (microseconds: u32) -> s32 #foreign libc "usleep";
    sleep_ms :: (ms: int) { c_usleep(cast(u32) (ms * 1000)); }
}
```

A top-level condition can't use what another top-level `#if` declares, whichever of its branches is taken:

```rig error
#if OS == .WINDOWS { LEVEL :: 2; } else { LEVEL :: 3; }

#if LEVEL > 1 {
    verbose :: () {}
}

main :: () {}
```

```text
example.rig:3:5: error: 'LEVEL' is declared in a top-level #if, so it can't decide another top-level #if
    #if LEVEL > 1 {
        ^
```

**In a body** `#if` is a statement (section 6), and it makes no scope (section 4.7): the taken branch's statements are the enclosing block's (a `defer`'s statement is a block of its own, section 6.12), so a local declared there is visible after the `#if`, to the end of the block, and the block can't declare it again. Its condition is checked where it is, when the body is checked (section 7.8), with what is known there: a local constant may decide it, and so may a `#run`. When it has an error, the locals a branch would have declared are declared nowhere, so no identifier the body uses after the `#if` is `unknown identifier` (a branch in a body declares no type, so `unknown type` still is). An `#if` statement reaches its end when its taken branch does, or when it took no branch (section 6.11). A `break` or a `continue` in the taken branch acts on the loop around the `#if` (section 6.9), and with none it is `'break' is only allowed inside a loop`.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

// The last statement: it returns on every path, since its taken branch does.
system_number :: () -> int {
    #if OS == .WINDOWS { return 1; } else #if OS == .LINUX { return 2; } else #if OS == .MACOS { return 3; } else { return 0; }
}

main :: () {
    #if OS == .WINDOWS {
        name := "windows";
    } else {
        name := "unix";
    }
    // name is the taken branch's local: #if makes no scope.
    if (name[0] == 119) == (OS == .WINDOWS) { puts("the name agrees with OS"); }
    if system_number() == cast(int) OS { puts("so does the number"); }
    VERBOSE :: false;
    #if VERBOSE { puts("never compiled"); } else { puts("a local constant decides"); }
    #if false { x : int = "never checked"; nope(); }
}
```

```text
the name agrees with OS
so does the number
a local constant decides
```

Each system takes its own branches, and the program prints the same on each: `119` is `w`, the first byte of `"windows"`. The last `#if`'s branch, never taken, would have two errors, but it is only parsed.

**Neither in a struct nor an expression,** for now. An `#if` among a struct's fields is `#if can't be among a struct's fields, for now` (among a union's members, `#if can't be among a union's members, for now`), at the `#if`, and the struct is given up, up to its `}`. One in column 1 when that `}` is missing is the next top-level declaration instead, and ends the fields (section 9.2). `#if` is no value: `x := #if A { };` is `expected an expression, found directive`. An `#if` that starts a line outside any braces is the next top-level declaration, as a `#load` and a `#run` are, so the declaration left unfinished before it is given up there (section 9.2).

**`rig check` and the editor** check the taken branches only, for the system rig runs on, as `rig build` builds the program: on Windows a branch for Linux shows its syntax errors and nothing else (section 10.1). A file the program loads only in a branch not taken isn't part of it on that system: `rig check main.rig --stdin-for linux.rig` says `rig: error: 'main.rig' loads 'linux.rig' only in an #if branch not taken`, and an editor shows nothing for that file (section 10.1).

**Debug information** (section 10.7): an `#if` makes no lexical block, since it makes no scope. It adds no code of its own: the taken branch's statements are at their own lines, so a line holding only an `#if` and its `{` has none.

## 5. Expressions

### 5.1 Operands and places

The simplest expressions are operands: a literal (sections 2.8 to 2.11), the name of a variable, a parameter, a constant or a procedure (whose value is a procedure value, section 3.15), a compound literal (section 5.17), an enum's member, `Mode.FREE`, or `.FREE` without its enum, which takes the enum it meets (section 3.18), a tagged union's `void` member as a value, `Shape.empty`, or `.empty` where the type is known (section 3.20), `size_of(T)` (section 5.16), `type_info(T)` (section 5.19), `context`, the current context (section 7.10), and an expression in parentheses, which only groups. A type is an operand too, where section 5.20 says one may be: `T == int`.

Some expressions denote memory. These are **places**: they can be assigned to (section 6.4) and their address can be taken (section 5.13). The places are:

- a variable, local or global, by its name;
- `context`, the context the code runs with (section 7.10);
- `p.*`, what a pointer points at;
- a field of a struct that is a place, and a field reached through a pointer (`p.x`);
- an element of an array that is a place, and an element of a view, a resizable array, a pointer or a string (`v[i]`, `p[i]`, `s[i]`), unless the string is part of a constant;
- a view's or a string's `.count` and `.data`, when the view or string is a place, and a resizable array's `.count`, `.data`, `.allocated` and `.allocator`, when the array is one (section 3.17).

These are not places, and the messages say which they are: a constant, and every part of one, its fields and elements and a string constant's bytes (`it's a constant`, naming the constant), an enum's member (`it's an enum's member`, naming it as `Mode.FREE`), a parameter (`it's a parameter`), a loop's iterator or index (`it's the loop's iterator`, `it's the loop's index`), a tagged union's case's `it` when the switched value isn't a place (`it's a member of a switched value that isn't a place`, section 3.20), a procedure (`it's a procedure`), and any other value, such as a call's result or an arithmetic result (`only a variable, a field or an element can be assigned to`, `only a variable, a field or an element has an address`). An array's `.count` and `.data` are never places.

### 5.2 Operators and precedence

```ebnf
Expression = Unary { BinaryOp Unary } .
Unary      = ( "-" | "~" | "!" | "*" | ".." | "#run" ) Unary | Cast | Postfix .
Postfix    = Primary { "(" [ Expression { "," Expression } ] ")"
                     | "[" Expression "]" | "." "*" | "." identifier } .
```

A `.` then a name where an operand starts, `.FREE`, is a member without its enum (section 3.18): a primary, as a literal is (appendix A.4).

Postfix operators bind tightest, then prefix operators, then the binary operators by level, 5 binding tightest:

| Level | Operators | Kind |
|---|---|---|
| postfix | `f(...)` `a[i]` `e.x` `p.*` | call, index, member, dereference |
| prefix | `-` `~` `!` `*` `..` `#run` `cast(T)` `cast,trunc(T)` | negation, complement, not, address, spread, run while compiling, cast |
| 5 | `*` `/` `%` `<<` `>>` `&` | multiplicative |
| 4 | `+` `-` `\|` `^` | additive |
| 3 | `==` `!=` `<` `<=` `>` `>=` | comparison |
| 2 | `&&` | logical and |
| 1 | `\|\|` | logical or |

These are Go's levels. Binary operators of the same level associate to the left: `a - b - c` is `(a - b) - c`. Postfix operators apply left to right: `a.b.c` is `(a.b).c`, `a[i].x[j]` is `((a[i]).x)[j]`, and `f(x).*` dereferences the call's result. A prefix operator applies to its whole postfix operand: `-a.b` is `-(a.b)`, `*a[0]` is `*(a[0])`, and `*p.*` is `*(p.*)`. So `#run f().x` runs the call and takes its field, while `#run f() + 1` runs `f()` alone, and adds 1 to its value (section 7.8). Likewise `f(..a + b)` spreads `a` alone, which is then no argument of its own and is refused (section 5.10).

So the comparisons bind looser than arithmetic (`a + 1 < b` compares the sum), `&` is multiplicative (`x & 1 == 0` is `(x & 1) == 0`, unlike C), and `&&` binds tighter than `||` (`a || b && c` is `a || (b && c)`). A `*` where an operand is expected is the address operator; between two operands, a multiplication (`a * *b`). An operator a program declares (section 7.13) has its built-in operator's level and associates the same way: `a + b * c` is `a + (b * c)` whatever the operands' types.

### 5.3 Arithmetic operators

`+`, `-`, `*` and `/` take two numbers; `%` takes two integers. The two operands meet at one type, which is also the result's:

- both untyped: the result is untyped (an untyped float if either is a float), computed exactly (section 3.12);
- one untyped: it takes the other's type (section 3.12), if it can;
- both typed: the same type, or the one the other converts to implicitly (section 3.13). An `int` with an `s64` gives the left operand's type.

Anything else is `mismatched types 'u32' and 's32' for '+'; cast one of them`. An operand that is not a number is `'+' needs numbers, not 'bool'` (`'%' needs integers, not 'float32'` for `%`). With a struct, a union or an enum operand, the operator a program declares for the operands' types is called instead, when one is (section 7.13).

There is no integer promotion: `u8 + u8` is a `u8`. **Integer arithmetic wraps**, two's complement, at the width of the type: the result is the true result reduced modulo 2^width into the type's range. Overflow is never an error at run time; only untyped constant arithmetic, which is exact, can overflow (`constant overflows 'int'`). A typed constant expression folds with the same wrapping as at run time.

**Float arithmetic** is IEEE 754's, rounded to nearest-even at the operands' type, with no reassociation or fast-math assumptions: a `float32` operation is rounded to `float32`. Dividing a float by zero gives an infinity, or NaN for zero divided by zero; it is never an error, not even with a constant divisor.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    a : u8 = 200;
    b : u8 = 100;
    if a + b == 44 { puts("u8 wraps at 256"); }
    big : int = 9223372036854775807;
    if big + 1 == -9223372036854775807 - 1 { puts("int wraps too"); }
    zero := 0.0;
    if 1.0 / zero > 1e38 { puts("infinity"); }
}
```

```text
u8 wraps at 256
int wraps too
infinity
```

### 5.4 Division and remainder

On integers, `/` truncates toward zero and `%` gives the remainder with the sign of the dividend, as in C: `7 / -2` is -3 and `-7 % 2` is -1. For any `a` and nonzero `b`, `(a / b) * b + a % b == a`. The most negative value of a signed type divided by -1 wraps to itself, and its remainder is 0.

A divisor that is the constant 0 is the compile-time error `division by zero`, at the operator. Any other integer divisor not known while compiling is checked when the program runs: a divisor of 0 stops the program with `runtime error: division by zero`, at the operator (section 8.2). The same holds for `/=` and `%=`.

### 5.5 Bitwise operators and shifts

`&`, `|` and `^` (and, or, exclusive or) take two integers that meet at a type as arithmetic operands do (section 5.3), and give that type. The prefix `~` gives the bitwise complement of an integer: `'~' needs an integer, not 'bool'` otherwise. All four also take the values of an `enum_flags` type and give that type (section 3.18): `| & ^` two of the same type, or one and `0`, and `~` one; `f | 1` is `mismatched types 'Look' and 'int' for '|'; cast one of them`, and an enum that isn't flags takes none of them (`'|' needs integers, not 'Mode'`). With a struct, a union or an enum operand, any of these the program declares for the operands' types is called instead, when one is, but a flags type's own (section 7.13).

`<<` and `>>` shift their left operand by the number of bits their right operand gives. The result has the left operand's type; the amount may be of any integer type and need not match. When the left operand is an untyped constant and the amount is not a constant, the left operand becomes an `int`. The amount is taken modulo the left operand's width in bits, 64 for an untyped constant (only its low bits are used: for a 32-bit type, `x << 33` shifts by 1, and `1 << 64` is 1), so every shift is defined, as on x86. `>>` is an arithmetic shift for a signed type, bringing in copies of the sign bit, and a logical shift for an unsigned type, bringing in zeros. `<<` on an untyped constant must not push bits past `int`'s range (`constant overflows 'int'`). With a struct, a union or an enum operand, a `<<` or `>>` the program declares for the operands' types is called instead, when one is (section 7.13).

### 5.6 Comparison operators

`==`, `!=`, `<`, `<=`, `>` and `>=` give a `bool`.

- **Numbers** meet at a type as arithmetic operands do (section 5.3) and are compared as numbers of that type: signed or unsigned integers by the type's sign, floats as IEEE 754 compares them. NaN is unordered: every comparison with it is false except `!=`, which is true, so `nan != nan`. `-0.0 == 0.0`.
- **Bools** are compared with `==` and `!=` only. A bool has no order (`'<' needs numbers, not 'bool'`) and is equal to nothing but a bool (`mismatched types 'bool' and 'int' for '=='`).
- **Pointers** meet at a pointer type, as an implicit conversion allows (`null` and `*void` meet any pointer type), and compare as unsigned addresses. Two pointers that do not meet are `mismatched types '*int' and '*u8' for '=='; cast one of them`; a pointer and something else, `mismatched types '*int' and 'int' for '<'`.
- **Procedure values** are compared with `==` and `!=` only, two of the same procedure type or one with `null`, as addresses (section 3.15). Two of different types are `mismatched types '(int, int) -> int' and '(int) -> int' for '=='`; a procedure value has no order (`'<' needs numbers, not '(int, int) -> int'`).
- **Strings** are compared with `==` and `!=` only: two strings are equal when their counts are equal and so is each byte. A string meets no other type (`mismatched types 'string' and '*u8' for '=='`) and has no order (`'<' needs numbers, not 'string'`).
- **Enums** are compared with all six, two values of the same enum type, as numbers of its integer type by its sign; a flags value also with `0` (section 3.18). An enum meets no other type: `mismatched types 'Mode' and 'int' for '=='; cast one of them`. Two enum types don't meet either, and no cast makes one the other: `mismatched types 'Mode' and 'Look' for '=='`. A member without its enum on one side of `==` or `!=` takes the enum of the other side (`m == .FREE`); on both, it has none to take.
- **Tagged unions** are tested with `==` and `!=` against a member's name only, `s == .empty`, `s != Shape.circle`, either order: whether the union holds that member (section 3.20). With anything else, another tagged union too, it is `'==' compares a tagged union only with a member's name, as in s == .empty`; a tagged union has no order (`'<' needs numbers, not 'Shape'`).
- **Types** are compared with `==` and `!=` only, when either operand names a type (section 5.20): the other must name one too, and the result is a constant `bool`, true for `==` when the two are the same type (section 3.1). A type and a value are `'==' compares a type only with a type, as in T == int`, at the operator; a type has no order (`<` says of each type operand `'int' is a type, not a value`, as anywhere a value goes).

Nothing else is compared by a built-in operator: `'==' needs numbers, bools, pointers, procedure values, strings or enums, not 'Vec2'`. With a struct, a union or an enum operand, a comparison the program declares for the operands' types is called instead, when one is, but an enum's own six, and `!=` is worked out from a declared `==` when no declared `!=` matches (section 7.13).

### 5.7 Logical operators

`&&`, `||` and the prefix `!` take bools and give a bool: `'&&' needs bools, not 'int'`, `'!' needs a bool, not 'int'`. `a && b` is true when both are; `a || b` when either is. They **short-circuit**: the right operand is evaluated only when the left one does not decide the result, so `p != null && p.* > 0` never dereferences a null `p`.

### 5.8 Unary operators

| Operator | Operand | Result |
|---|---|---|
| `-x` | a number | the negation. For integers it wraps: `-x` of the most negative value is itself, and `-x` of an unsigned `x` is `0 - x` modulo 2^width. For floats it flips the sign (`-0.0` from `0.0`). |
| `~x` | an integer, or a flags value (section 3.18) | the bitwise complement, wrapping as the integer type does |
| `!x` | a bool | the logical negation |
| `*x` | a place | the address of `x` (section 5.13) |
| `..x` | a view, an array or a resizable array | `x`'s elements as a call's `..` arguments, only as the last argument of a call whose procedure takes a `..T` parameter (section 5.10) |
| `#run x` | a value | `x`'s value, worked out while compiling (section 7.8) |

`-` on anything else is `'-' needs a number, not 'bool'`. On a struct, a union or an enum operand, the `-` or `~` a program declares for its type is called instead, when one is, but a flags value's `~` (section 7.13).

### 5.9 Constant expressions

A constant expression is one whose value is known while compiling. The compiler works it out (folds it), with the same result the program would compute. These are constant:

- integer and float literals, `true` and `false`, `null`;
- the name of a constant holding a number, a `bool`, `null` or an enum's value, the predeclared `OS` included (section 4.9);
- an enum's member, `Mode.FREE`, and `.FREE` once it takes its enum (section 3.18);
- `size_of(T)` and an array's `.count`;
- `-`, `~` or `!`, or an arithmetic, bitwise, shift, comparison or logical operator, applied to constant operands (an address, `*x`, is never a constant), but an operator a program declares (section 7.13): its use calls a procedure, so it is never a constant, even of constants, and `#run (A + B)` is how to get one;
- a tag test, `s == .empty` or `s != Shape.circle`, whose tagged union is constant data (section 3.20);
- a comparison of two types, `int == s64` or `[]int != [..]int` (section 5.20);
- a cast of a constant to a number type, an enum type or `bool`, and a cast of `null` to a pointer type;
- `#run e` whose value is a number, a `bool` or `null` (section 7.8): a call is never a constant, but a `#run` of one is, since its value is worked out while compiling. One whose value is a procedure value stands for that procedure, as a constant naming it does (section 4.2);
- a part of constant data (below) that is a number, a `bool` or `null`: a field (`ORIGIN.y`), an element at a constant index (`PRIMES[2]`), a string's byte at a constant index (`NAME[1]`, a `u8`), or a string's `.count` (`NAME.count`, an `int`). A literal's parts fold too: `Vec2.{5, 6}.y` is 6, `"abc"[0]` is 97 and `"abc".count` is 3. A field or element that a literal leaves out is 0, `false` or `null`, and a string it leaves out is the empty string: its `.count` is 0 and its `.data` is `null`.

**Constant data** is a value known while compiling that is a string, a struct or an array, or a string's bytes seen as a `[]u8`:

- a string literal;
- a struct, array or tagged union's literal whose every value is a constant, a procedure (its name, or a constant naming one, section 3.15), a string literal's address (section 3.8) or constant data, nested to any depth, and none of them converted to `Any`, which a constant can't hold (section 3.16);
- a tagged union's `void` member as a value, `Shape.empty`, or `.empty` where the type is known (section 3.20);
- the name of a constant holding data (section 4.2);
- a field of constant data, of a struct and not reached through a pointer, and an element of an array that is constant data, at a constant index; a union's member only when it is the member its literal gives, or the literal gives none, since any other is another member's bytes, read where it's used (section 3.19), and never a `#run`'s baked union's member, which is read from its bytes (section 7.8);
- a cast of constant data to its own type, or between `string` and `[]u8`;
- `#run e` whose value is a string, a struct, an array or a view (section 7.8), baked as if it had been written as a literal: its strings hold literals, as written ones do. A view's count and elements do not fold: they are read at run time, as any view's are.

A part of constant data that is a string, a struct or an array is constant data too (`LINE.a`, `LINES[1]`). One that is a string literal's address or a procedure value is known while compiling, as a constant's value or a global's (sections 4.2, 4.3), but does not fold. A variable, a call and anything made from them are not constants, unless a `#run` holds them: `Vec2.{i, 2}` is no constant data, and `PRIMES[i]`, for a variable `i`, is read at run time. Where a constant is required (a constant's value, an array's count, an `#if`'s condition) anything else is an error (sections 4.2, 3.6, 4.9), with two exceptions, both a constant's value: it may name a procedure, as it is or through casts that end at its own type, since its address is known when the program is linked, and it may be constant data, or a string literal's address (section 4.2). A global variable's initial value accepts more than constants (section 4.3).

Untyped constant expressions are exact (section 3.12). Typed constant expressions wrap as at run time; a division by the constant 0 is an error while compiling.

### 5.10 Calls

```ebnf
Call = Postfix "(" [ Expression { "," Expression } ] ")" .
```

`f(a, b)` calls the procedure named `f` with the arguments `a` and `b`. The callee is either:

- the name of a procedure, or of a constant that names one (section 4.2): a **direct call** of that procedure;
- any other expression whose value is a procedure value (section 3.15): a variable or a parameter (which hides a procedure of its name), a field (`s.op(x)`), an element (`table[i](x)`), a call's result (`choose(true)(8, 9)`). This is a **call through the value**: it calls the procedure the value names, and is checked as a call of a procedure of the value's type would be, against its parameters and results. Calling a null procedure value is a runtime error (section 8.4).

A call of a name declared as something that is not a procedure value, a struct included, is `'x' isn't a procedure, so it can't be called`; a call of any other expression that is not a procedure value is `a value of type 'int' isn't a procedure, so it can't be called`, at the callee.

There must be one argument per parameter (`'puts' takes 1 argument, but 2 were given`), and each argument's value converts implicitly to its parameter's type (`argument 1 of 'f' has type 'int', which can't be converted to 'u8'`). But a direct call may leave out the last parameters that have default values (section 7.2), each of which then passes its default: it gives at least the parameters up to the last one without a default, and at most all of them. Too few or too many is `'repeat' takes 1 to 3 arguments, but 4 were given`, or, when the two counts differ by one, `'pair' takes 1 or 2 arguments, but 3 were given` (`'maybe' takes 0 or 1 arguments, but 2 were given`); a procedure with no default values keeps the exact count's message. A procedure type carries no default values (section 3.15), so a call through a value gives every argument: with `f := repeat;`, `f("ho")` is `'f' takes 3 arguments, but 1 was given`. A call through a value is named in these messages by the name of the variable or parameter called, and otherwise by its type: `'(int, int) -> int' takes 2 arguments, but 3 were given`. A callee reached through a named import is named with the qualifier the call writes, as section 2.14 says, in these messages and in every other message about the call but those it lists (a hint naming the declaration, an instance's chain and its depth, and section 7.9's for a default value): `J.parse(1, 2)` is `'J.parse' takes 1 argument, but 2 were given`. A variadic foreign procedure, declared with C's bare `..`, takes at least one argument per parameter (`'printf' takes at least 1 argument, but 0 were given`) and any number more, each passed as section 7.6 says. The arguments are evaluated left to right, then the default values of the parameters left out, in parameter order, then the procedure runs; in a call through a value, the callee is evaluated first, before the arguments, and checked not to be null after them, just before the call (section 5.18). Besides its arguments, every call of a procedure with a body that isn't `#c_call`, direct or through a value of a type that isn't `#c_call`, passes the caller's current context, which the callee's `context` then names (section 7.10); a call of `main`, of a `#c_call` procedure, of a foreign one or of a `#compiler` one passes none. Section 7 describes parameters and results.

```rig error
repeat :: (s: *u8, times: int = 2, separator: *u8 = " ") { }

main :: () {
    repeat("ho", 3, "-", "!");
}
```

```text
example.rig:4:5: error: 'repeat' takes 1 to 3 arguments, but 4 were given
        repeat("ho", 3, "-", "!");
        ^
```

**`..` arguments.** A procedure with a parameter `name: ..T` (section 7.2) takes at least one argument per parameter before it, its **fixed** parameters (`'sum' takes at least 1 argument, but 0 were given`, at the callee), and then its `..` arguments, any number of them, none included, in one of two ways:

- **One by one.** Each argument after the fixed ones converts implicitly to `T`, as an argument to a `T` parameter does, an untyped constant or a literal without its type taking `T`: `argument 3 of 'sum' has type 'string', which can't be converted to 'int'`, at the argument, counted over all the arguments. They are put, in order, into a temporary array `[N]T` of the caller's, `N` their number, and the parameter is a view of it, its count `N`. With none, the view is zeroed: its count is 0 and its data `null`. The temporary lives until the end of the statement holding the call: a callee that keeps the view past its return holds a view of memory that is no longer valid (section 8.6). An `[N]T` larger than any type may be is an error at the first `..` argument, as for any array (`'[3]Big' is too big`, section 3.11).
- **Spread.** `..e`, as the call's last argument, passes `e`'s elements as the `..` arguments: `e` is a `[]T`, a `[N]T` or a `[..]T` of exactly the parameter's `T`, whose elements are not converted (`'..' spreads a '[]int' into 'rest', which needs a '[]Any'`, at the `..`). A view is passed as it is, and an array is seen as a view, as where any array converts to one (section 5.17): its own elements when it is a place, a constant's read-only data, a temporary copy otherwise. A resizable array passes the view of its elements it converts to, its count and data read at the spread (section 3.17). The spread itself copies no element, so a callee given a place's elements sees and can change the caller's own. The spread is all the `..` arguments, so the fixed ones come before it and nothing else does: `sum(1, 2, ..ints)` is `'sum' takes its '..' arguments one by one or as one spread view, not both`, at the `..`. Forwarding a procedure's own `..` arguments to another is spreading them: `total :: (values: ..int) -> int { return sum(0, ..values); }` (section 7.2).

The parameters after the `..T` one, if any, take no argument: every argument after the fixed ones is a `..` argument, so each of those parameters is left out, at every call, a spread's included, and passed its default value after the `..` arguments, as a direct call passes the default of any parameter it leaves out (section 7.2). A spread is all the `..` arguments there too, so nothing comes after it: with `log :: (format: string, args: ..Any, loc: Source_Code_Location = #caller_location)`, `log("{}", ..args, here)` is `'log' takes no argument after a spread: 'loc', after its '..' parameter, takes only its default value`, at `here`, and the arguments after the spread, checked as any expression is, are given to no parameter. Such a procedure is never called through a value, since it can't be one (section 3.15).

A spread anywhere else, as one of the fixed arguments, as a `..` argument followed by others in a call of a procedure with nothing after its `..T` parameter, in a call of a procedure with no `..T` parameter (C's `..` included), as part of an argument, or outside a call, is `only the arguments of a '..' parameter can be spread, as in f(..values)`, at the `..`. A call through a value whose type takes a `..T` (section 3.15) gathers and spreads as a direct call does; its type keeps no parameter names, so the parameter is named by its type, written `..T`: `'..' spreads a '[2]u8' into '..int', which needs a '[]int'`.

```rig error
sum :: (first: int, rest: ..int) -> int { return first; }

main :: () {
    values := u8.[1, 2];
    n := sum(0, ..values);
}
```

```text
example.rig:5:17: error: '..' spreads a '[2]u8' into 'rest', which needs a '[]int'
        n := sum(0, ..values);
                    ^
```

A call is an expression whose value is the procedure's first result. A call of a procedure with no results has no value: it may only be a statement (section 6.3), and used as a value it is `'greet' returns nothing, so it has no value`. All the results of a call are received by several names or targets (sections 6.2, 6.4).

The resizable arrays' built-in procedures, `array_add` and the others (section 3.17), are called by name as procedures are, each call checked as a call of a procedure that takes no `..` arguments and whose signature its first argument's array makes; each call passes the caller's context.

### 5.11 Indexing

`a[i]` is an element of `a`, which is an array, a view, a resizable array, a string, or a pointer:

| `a` | `a[i]` |
|---|---|
| `[N]T` | element `i` of the array, a `T` |
| `[]T` | element `i` of the view, a `T` |
| `[..]T` | element `i` of the resizable array, a `T`, indexed as a view is (section 3.17) |
| `string` | byte `i` of the string, a `u8` |
| `*T` | the `T` that lies `i` `T`s past the address, as C's `p[i]`; `i` may be negative |

The index may be of any integer type and is read by its type's sign; an untyped index is an `int`. Anything else is `an index must be an integer, not 'bool'`, at the index. Indexing anything but these is `'[]' needs an array, a view, a string or a pointer, not 'int'`, a resizable array being one of the arrays there, and a `*void` cannot be indexed (`can't index a '*void'; cast it to a pointer to something first`).

**Bounds.** An index into an array, a view, a resizable array or a string must be at least 0 and less than its count. A constant index into an array is checked while compiling: `index 3 is out of bounds for '[3]int'`, an array constant's included (`PRIMES[9]`). So is a constant index into a string that is constant data (section 5.9), against its bytes: for `NAME :: "rig";`, `NAME[5]` is `index 5 is out of bounds for a string of 3 bytes` (`a string of 1 byte` for one). An element of constant data at a constant index is constant data in turn, or a constant, which folds (section 5.9): `PRIMES[2]` is 5, `NAME[1]` is 105. Every other index into an array, a view, a resizable array or a string is checked when the program runs, and one outside the bounds stops it (section 8.5), unless bounds checks are turned off (section 7.7). An index into a pointer has no bounds to check; the pointer is checked not to be null (section 8.4).

An element of an array is a place when the array is one, so an array constant's is not. An element of a view, a resizable array, a string or a pointer is a place: it lies in the memory the view, resizable array, string or pointer leads to. The one exception is an element of a string that is part of a constant, a byte of a string constant or of a string field of a struct constant: those bytes are the constant's, and no place (section 5.1). `NAME[0] = 65;` is `can't assign to 'NAME': it's a constant`.

### 5.12 Member access

`e.x` names a member of `e`.

**Fields.** When `e` is a struct, or a pointer to one, `e.x` is its field `x`. Through a pointer, `p.x` means `p.*.x`, and the pointer is checked not to be null (section 8.4). Only one pointer is followed: a `**Node` needs `.*` first, `pp.*.x`. A field that does not exist is `'Vec2' has no field 'z'`; a member of anything else is `'.x' needs a struct or a pointer to one, not 'int'`. A field is a place when its struct is one, and always when reached through a pointer. A field of constant data is a constant when it is a number, a `bool` or `null`, and folds (section 5.9): for `ORIGIN :: Vec2.{3, 4};`, `ORIGIN.y` is 4. A field of a constant is not a place (section 5.1).

**A module's names.** When `e` is a named import's name, `J`, not in parentheses, `J.x` is no member but its module's public declaration `x` (section 2.14), a name as any other: a value, a callee, a place, or a type's or an enum's name, so `J.Mode.FREE` is the member `FREE` of the module's enum `Mode`. In parentheses, `(J).x`, `J` is a value, which a module isn't.

**Members of unions, and fields of anonymous members.** A union's members are reached as a struct's fields are, by the same rules; one the union does not have is `'Value' has no member 'z'` (section 3.19). The fields of a struct's or a union's anonymous members are its own (section 3.19): `e.key` is looked for among `e`'s own fields, then among its anonymous members' fields, depth by depth, and is the field it finds, through every anonymous member on the way. Through a pointer, `p.key`, the pointer is followed once, and checked not to be null at `key`.

**Fields reached through `using`.** When `e`'s struct has no field `x` of its own, nor its anonymous members, `x` is looked for in the structs its `using` fields hold or point at, depth by depth, and is the field found there, through every field on the way (section 3.21): `p.position` is `p.entity.position`, and through `using transform: *Transform`, `s.x` is `s.transform.x`, the pointer followed and checked not to be null at `x`. Two at the first depth that has one are `'x' is ambiguous: 'a.x' or 'b.x'`, at the name.

**Counts and data.** Arrays, views, resizable arrays and strings have the members `.count` and `.data`:

| `e` | `e.count` | `e.data` |
|---|---|---|
| `[N]T` | `N`, an untyped integer constant; `e` is not evaluated | the address of the first element, a `*T`; `e` must have an address, as for `*e[0]`, which an array constant has not (`can't take the address of 'PRIMES': it's a constant`) |
| `[]T` | the view's count, an `int` | the view's pointer, a `*T` |
| `[..]T` | the array's count, an `int` | the array's pointer, a `*T` |
| `string` | the number of bytes, an `int`; an `int` constant when the string is constant data (section 5.9) | the pointer to them, a `*u8`; a string constant's is its literal's bytes' address, read-only (section 3.8) |

A resizable array has two members more, `.allocated`, an `int`, and `.allocator`, an `Allocator` (section 3.17). A view's and a string's `.count` and `.data`, and a resizable array's four members, are places when the view, the string or the resizable array is one, and can be assigned to. An array's cannot (`can't assign to an array's 'count'`). They are not reached through a pointer: on a pointer to an array, a view, a resizable array or a string, `.count` is `'.count' isn't reached through a pointer, '*string'; write .*.count` (`.allocated` is `'.allocated' isn't reached through a pointer, '*[..]int'; write .*.allocated`). Any other member is `'[3]int' has no field 'size'`.

**Enum members.** When `e` is an enum's name, not in parentheses, `e.x` is the enum's member `x`, a constant of the enum type (section 3.18): `Mode.FREE`. A local of the enum's name hides it, as it hides any top-level name. A member the enum does not have is `'Mode' has no member 'FRE'`, at the member's name. A member is not a place (`can't assign to 'Mode.FREE': it's an enum's member`). `(Mode).FREE` is no member: the name in parentheses is a value, and an enum's name is a type (`'Mode' is a type, not a value`).

**Tagged unions.** A tagged union's members are never reached by `.`: `s.circle`, read or written, through a pointer too, is `a tagged union's member is read in a switch: if s == { case .circle; ... it ... }`, the member being read in a switch's case as `it` (section 3.20), and `s.empty`, a `void` member's, `'Shape.empty' holds nothing; test it with s == .empty`; `s.z`, naming no member, is `'Shape' has no member 'z'`. When `e` is a tagged union's name, not in parentheses, `e.x` is the value holding its member `x`, which must be `void`, `Shape.empty`, no place, as an enum's member is the enum's; a member that isn't `void` is `'Shape.circle' holds a 'Circle'; make one with Shape.{circle = ...}`, and one it doesn't have `'Shape' has no member 'z'`.

### 5.13 Address and dereference

The prefix `*x` takes the address of the place `x` (section 5.1): for an `x` of type `T` it gives a `*T`. A value that is not a place has no address, and the message says what it is instead, such as `can't take the address of 'a': it's a parameter`.

The postfix `p.*` is the value that the pointer `p` points at, a place of the pointed-to type, which can be read, assigned and have its address taken. `p.*` on anything but a pointer is `'.*' needs a pointer, not 'int'`, and on a `*void` it is `can't dereference a '*void'; cast it to a pointer to something first`. Before anything is read or written through `p`, `p` is checked not to be null (section 8.4).

```rig
puts :: (s: *u8) -> s32 #foreign libc;

increment :: (p: *int) { p.* += 1; }

main :: () {
    n := 41;
    increment(*n);
    if n == 42 { puts("through a pointer"); }
}
```

```text
through a pointer
```

### 5.14 Pointer arithmetic

- `p + n`, `n + p` and `p - n`, for a pointer `p` of type `*T` and an integer `n` of any integer type, give a `*T` moved by `n` values of type `T`: the address changes by `n` times the size of `T`, as in C. The address arithmetic wraps; nothing is checked.
- `p - q`, for two pointers of the same type `*T`, gives an `int`: the number of `T`s between them, the difference of the addresses divided by the size of `T`, truncated toward zero.
- `p += n` and `p -= n` move `p` itself.

Arithmetic on a `*void` is `can't do arithmetic on a '*void'; cast it to a pointer to something first`, and `p - q` on pointers to a type of size 0 is `can't subtract pointers to 'Empty': it has no size`. The other mistakes are `can't add two pointers`, `can't subtract a pointer from an integer`, and `'+' moves a pointer by an integer, not 'float32'`. No other arithmetic operator takes a pointer.

### 5.15 Casts

A cast is a prefix operator: `cast(T) e`, `cast,trunc(T) e`. Section 3.14 gives the rules.

### 5.16 size_of

`size_of(T)` is the size of type `T` in bytes (section 3.11), an untyped integer constant. Its argument is a type, not a value. `size_of` is not a keyword: the name `size_of` followed by `(` is this operator, and anywhere else it is an ordinary name. `size_of(void)` is `'void' has no size`.

### 5.17 Compound literals

```ebnf
StructLiteral = [ TypeName [ Arguments ] ] "." "{" [ Field { "," Field } [ "," ] ] "}" .
Field         = [ identifier "=" ] Expression .
ArrayLiteral  = [ TypeName [ Arguments ] ] "." "[" [ Expression { "," Expression } [ "," ] ] "]" .
```

**Struct literals.** `Vec2.{1, 2}` makes a `Vec2` from values for its fields in order; `Vec2.{y = 2}` gives fields by name. A literal's values are either all named or all in order (`a struct literal's fields are all named or all in order, not both`). Fields not given are zero. Each value converts implicitly to its field's type. A literal must not give more values than the struct has fields (`'Vec2' has 2 fields, but this literal gives 3`), nor a field twice (`field 'x' is given twice`), nor a field the struct lacks (`'Vec2' has no field 'z'`). The type before the `.` must be a struct or a union (`a '.{' literal needs a struct type, not 'int'`). A name may reach through anonymous members, `Event.{kind = 1, key = k}`, as C's designated initializers do; in order, an anonymous member is one field, given a value of its type, `Event.{1, .{key = k}}` (section 3.19). A literal names its struct's own fields only, never one reached through a `using` field, which is given its struct's value as any field is, `Player.{entity = .{id = 1}}`: `Player.{position = p}` is `a literal can't name 'position', reached through 'entity'; name 'entity', as in Player.{entity = ...}` (section 3.21).

**Union literals.** A union's literal gives one member, by name, `Value.{f = 1.5}`, and the rest of its bytes are zero; `Value.{}` is all zero. Values in order are `a union's literal names its one member, as in Value.{f = 1.5}`, a second member is `a union's literal gives one member; 'i' is given already`, and a member given twice is `member 'i' is given twice` (section 3.19).

**Tagged union literals.** A tagged union's literal gives exactly one member, by name, `Shape.{circle = c}`, and the union holds it: values in order and `Shape.{}` are `a tagged union's literal names its one member, as in Shape.{circle = c}`, a second member `a tagged union's literal gives one member; 'circle' is given already`, and a `void` member `'Shape.empty' holds nothing; write Shape.empty`, since that member's value is `Shape.empty`, or `.empty` where the type is known (section 3.20).

**Array literals.** `int.[1, 2, 3]` makes a `[3]int`: the name before the `.` is the elements' type, and each value converts implicitly to it. An array literal's values are always in order. The `.` is part of an array literal: one written as C writes it, `x := [1, 2, 3];` or `x := [];`, is `an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]`, at the `[` (section 5.20 says which `[` begin a type).

The type before the `.` is a name written directly before it, never a name in parentheses: `(Vec2).{1}` is not a literal. It may be a generic struct's instance, its name and its arguments (section 3.23): `Pair(string, int).{"ann", 36}` is a `Pair(string, int)`, and `Pair(u8, u8).[.{1, 2}, .{3, 4}]` a `[2]Pair(u8, u8)`. Its arguments are read as an instance's are where a value goes (section 5.20); the parser can't tell them from a call's, so a name with arguments before a literal's `.` is always an instance's, and one that names no generic struct is said to be no type, as anywhere a type is written: `f().{1}` is `'f' is not a type`. Neither its name nor the whole instance is in parentheses: `(Pair)(u8, u8).{}` is `expected a field's name, found '{'`. The one `.` it may have is a named import's (section 2.14), before a module's type, `J.Vec2.{1, 2}` or `J.Pair(u8, u8).{}`, as one is written anywhere else: `a.Vec2.{1, 2}` and `a.Pair(u8, u8).{}`, `a` no named import, are `'a' isn't a named import, so 'a.Vec2' names no type` (`'a.Pair'`), at `a`. A comma may follow the last value.

**Literals without a type.** `.{1, 2}` and `.[1, 2]` take their type from where they are used: a variable's declared type, an assignment's target, a parameter, a result, a field or element of an enclosing literal, or a cast (`cast([]int) .[1, 2]`). `.{...}` must meet a struct or a union type. `.[...]` must meet an array type, whose count it must give exactly (`'[3]int' has 3 elements, but this literal gives 2`), or a view type `[]T`, for which it makes a `[N]T` of its `N` values, and the view is of that array. Meeting anything else is `a '.[' literal needs an array or a view type, not 'int'`. With nothing to take a type from, as in `x := .{1, 2};` or an operator's operand, a literal is `this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}` (`int.[1, 2]` for an array literal). So is a literal without its type that meets `Any`, a cast to `Any` included (`d : Any = .{null, null};`, `cast(Any) .{1, 2}`): `Any` is a struct, but it holds a value of any type, so it gives the literal no type to take (section 3.16).

A literal's values are all evaluated, in the order written, before the literal is stored anywhere, so `v = Vec2.{v.y, v.x};` swaps `v`'s fields.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

Vec2 :: struct { x: float; y: float; }
Line :: struct { from: Vec2; to: Vec2; }

sum :: (values: []int) -> int {
    total := 0;
    for values { total += it; }
    return total;
}

main :: () {
    a := Vec2.{1, 2};
    b : Vec2 = .{y = 5};
    line := Line.{a, .{3, 4}};
    if b.x == 0 && line.to.y == 4 { puts("struct literals"); }
    a = Vec2.{a.y, a.x};
    if a.x == 2 { puts("swapped"); }
    if sum(.[1, 2, 3]) == 6 && sum(int.[10, 20]) == 30 { puts("array literals"); }
}
```

```text
struct literals
swapped
array literals
```

**Arrays seen as views.** Where an array converts to a view, the view points at the array itself when the array is a place, so a procedure given the view sees and changes the caller's elements. When the array is a constant or part of one (`sum(PRIMES)`, or `sum(BOARD.cells)` for an array field of a struct constant `BOARD`), the view points at the constant's read-only data (section 4.2), with no copy: writing through it is a memory error that no check catches (section 8.6). Otherwise (a literal, a call's result) the array is copied into a temporary of the procedure that converts it, and the view points at that. A view of a local array or of a temporary is valid only as long as the memory it points at: it must not be used after the procedure that made it returns. Using it is a memory error that no check catches. A view of a constant's data is valid for the whole run.

### 5.18 Order of evaluation

- The operands of a binary operator are evaluated left to right; `&&` and `||` evaluate their right operand only when needed (section 5.7). An operator a program declares (section 7.13) evaluates them so too, each once, then calls its procedure: a `#symmetric` one called with them swapped, `2 * v` as `operator*(Vec2, float32)`, still works out `2` first, and a `!=` worked out from `==` calls `==` after both.
- A call's arguments are evaluated left to right, before the call. A call through a procedure value evaluates the callee first (`table[next()]` before any argument), then the arguments, then checks that the value is not null (section 8.4), so the arguments' effects happen even when the call fails. The default values of the parameters a direct call leaves out, those after a `..T` parameter included (section 5.10), are evaluated after its arguments, in parameter order, all before the call, every time the call runs (section 7.2). The context a call passes (section 7.10) is the one current at the call: an argument may change its fields, but never which context is current, so it is the same before the arguments and after them. A call's `..` arguments are evaluated in order with the others, each put into the call's temporary array as it is worked out, all before the call; a spread's operand is evaluated where it is written, last (section 5.10).
- A compound literal's values are evaluated in the order written.
- Indexing evaluates what is indexed (an array's address, a view's, a string's or a resizable array's count and data, a pointer's value) before the index, so `v[f()]` indexes `v` as it was before `f` ran.
- For `==` and `!=` on strings, the left operand's count and data are read before the right operand is evaluated.
- An assignment works out its target's place (the target's own operands left to right, and their checks) before it evaluates the value, then stores. A compound assignment works out its target's place once. One that calls a declared operator (section 7.13) works out the place, then the value, then calls it: a declared `op=` is given the place's address, and `x = x op e` reads `x` at the place before the value is worked out, then stores the result there.
- An assignment to several targets makes the call first, then stores each result into its target in order, each target's place being worked out just before its store.
- A `for` over a range evaluates its first end, then its last, once each, before the first iteration; a `for` over a sequence evaluates the sequence once (sections 6.7, 6.8).
- A value converted to `Any` is worked out where it is written, in the order above, and the `Any` is made then: a place's address is taken, its checks made, once, and any other value is copied into its temporary, which lasts until the procedure returns (section 3.16).

```rig
putchar :: (c: s32) -> s32 #foreign libc;

note :: (n: int) -> int {
    putchar(cast(s32) n + 48);
    return n;
}

main :: () {
    values : [3]int;
    values[note(0)] = note(1) + note(2);
    putchar(10);
}
```

```text
012
```

### 5.19 type_info

`type_info(T)` is the address of type `T`'s description (section 3.16), a `*Type_Info`. Its argument is a type, not a value: `type_info(n)`, for a variable `n`, is `'n' is not a type`. `void` is one too: `type_info(void)` describes what a `*void` points at. `type_info` is not a keyword: the name `type_info` followed by `(` is this operator, and anywhere else it is an ordinary name. It is no constant: an address, as a string literal's is, so a constant can't hold one, as it is or cast (`a constant's pointer can only be null or a string literal's address`, section 4.2), but a global's value may be one, the linker writing its address (section 4.3).

In a `#modify` block (section 7.12), `type_info(T)` of a variable `T` of type `Type` is the description of the type `T` holds when the block runs, read then: `type_info(T).size`. The types the block is given are then described before it runs, and each type written in it is held as its description, described when the block is checked.

### 5.20 Types where a value goes

A type may be written where a value goes, in the places that take one: for now, a comparison of types, `T == int`, which `#if` may decide on (section 4.9), a `$T: Type` parameter's argument, `get(w, Position)` (section 7.11), and a constant's value, which makes the constant a type alias, `Ints :: []int;` (section 3.22). A type is written there in one of five forms:

- a type's name, `int`, `Vec2`, written as a name is;
- `*X`, a pointer type, written as an address is, `X` naming a type;
- a generic struct's instance, `Map(string, int)` (section 3.23), written as a call of the generic is, its arguments expressions: one that names a type, in any of these forms, is a type, any other a value, which a constant parameter takes, so `Ring(T, N + 1)` and `Ring(int, SIZE)` are instances there too, and a name that names nothing is read as a value, as for any type value, so `Pair(string, Nope) == int` is `unknown identifier 'Nope'`;
- `[N]T`, `[]T` and `[..]T`: no expression starts with `[`, so one there begins a type. Where it can't be one, because its brackets hold a `,` of their own (not one inside parentheses, brackets or braces, as `[f(1, 2)]int`'s is) or the token after its `]` can't start a type, being none of a name, `*`, `[`, `(` and `$` (`[1, 2, 3]`, `[]`, `[1]`), it's taken for an array literal written as C writes one: `an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]`, at the `[` (section 5.17). `[..]` is always a type's;
- `#type T`, Jai's directive, which a procedure type needs: its `(int)` would read as parentheses, so `#type (int) -> int`.

```ebnf
TypeValue = "[" [ Expression | ".." ] "]" Type | "#type" Type .
```

Whether a name, or `*X`, names a type is the name's lookup's to say (section 4.7): it does when the name is a struct's, a union's or an enum's, a type alias's (section 3.22), a built-in type's that no declaration in scope hides, or an instance's type parameter (section 7.11). So is whether a call is an instance: it is when its callee, a name not in parentheses, is a generic struct's, looked up as a callee is, so a local of that name hides it; `(Map)(string, int)` is a call of the struct, `'Map' isn't a procedure, so it can't be called`. In parentheses an instance is a value, as any type in them is, and refused as one: `(Map(string, int))` is `'Map(string, int)' is a type, not a value`. After `int := 5;`, `int == 5` compares the local variable with 5, and `*p == *q`, for pointers `p` and `q`, compares two addresses. A type in parentheses is no type, as a literal's never is (section 5.17): `(int) == int` is `'int' is a type, not a value`. No literal follows a type written so: `[]int.{1}` is `expected a field's name, found '{'`. A name, or `*X`, that names nothing is read as a value, so it's `unknown identifier 'Nope'`; a type in the other forms, `[]Nope` or `#type Nope`, is resolved as one written where a type goes, with its messages (`unknown type 'Nope'`, section 3.1). It may be any type but `void`, which no value has, and `Type`, written nowhere but as a `$T: Type` parameter's type (section 3.1): `void == int` is `'void' is only a pointer's target, as in *void`, at the `void`, and `Type == int` or `#type []Type` is `'Type' only names types while compiling; a *Type_Info describes one at run time`, at the `Type`, as for a variable's type. Only which type it is matters, not its layout, so a struct it names is taken as one behind a pointer is (section 3.9), an array's elements still laid out: `Node == Node` may be in one of `Node`'s own array counts, `[2]Node == [2]Node` may not. Its type is `Type`, the type of types, which exists only while compiling (section 3.1).

`==` and `!=` with either operand naming a type compare types (section 5.6). The other operand must name one too, and the result is a constant `bool` (section 5.9), true for `==` when the two are the same type (section 3.1): `int == s64` is false, `float == float32` true, `*Vec2 == *Vec2` true. Being a constant, it may be an `#if`'s condition and a constant's value; nothing of it is left for the program to work out when it runs.

Inside a `#modify` block (section 7.12), a type written where a value goes is a value of type `Type` wherever a value goes, not only where one is taken: `T = s64;`, `t := int;`. There, `==` and `!=` also compare a variable of type `Type` with a type or with another such variable, `T == u8`, `T != x`: the result is a `bool` worked out when the block runs, no constant, so `#if T == int` is `the condition of '#if' must be known while compiling` and an `if` is what decides on it. Two written types still compare while compiling, `U16 == u16` in a block being the constant true.

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

SAME :: int == s64;

main :: () {
    print("{} {} {}\n", int == int, SAME, float == float32);
    print("{} {}\n", []Vec2 != [..]Vec2, #type (int) -> int == #type (int) -> int);
    #if *u8 == *u8 {
        print("decided while compiling\n");
    }
    int := 5;
    print("{}\n", int == 5);
}
```

```text
true false true
true true
decided while compiling
true
```

Anywhere else a type is no value. A name used as one is `'Vec2' is a type, not a value`, at the name, `*Vec2` too; an instance is `'Map(string, int)' is a type, not a value`, at its name, unless it has mistakes of its own, its count's or its arguments', which are said instead, as where a type goes (section 3.23); any other form is `'[]int' is a type, not a value`, at its start, naming its type as messages name types (`#type (int) -> int` is `'(int) -> int' is a type, not a value`). A generic struct's name alone is no type, here as where a type goes: `x := Map;`, and `Map` as a `$T: Type` argument or compared, is `'Map' is generic; write its arguments, as in Map(K, V)`. A struct without parameters called keeps its message, `Vec2(1)` being `'Vec2' isn't a procedure, so it can't be called`. A type compared with a value is `'==' compares a type only with a type, as in T == int` (`'!='` for `!=`), at the operator, and a type has no order: `int < s64` is said of each operand, `'int' is a type, not a value` and `'s64' is a type, not a value`.

```rig error
main :: () {
    x := []int;
    y := int == 3;
}
```

```text
example.rig:2:10: error: '[]int' is a type, not a value
        x := []int;
             ^
example.rig:3:14: error: '==' compares a type only with a type, as in T == int
        y := int == 3;
                 ^
```

## 6. Statements

```ebnf
Statement = VarDecl | ConstDecl | MultiVarDecl | Assignment | MultiAssignment
          | ReturnStmt | Block | IfStmt | IfDirective | WhileStmt | ForStmt
          | "break" ";" | "continue" ";" | DeferStmt | PushContextStmt | Expression ";" .
```

Statements appear only in procedure bodies, and run in order. Every statement that does not end with a block or with a switch's `}` ends with `;`. An `IfDirective`, `#if`, is decided while compiling, and its taken branch's statements are the enclosing block's (section 4.9).

### 6.1 Blocks

```ebnf
Block = "{" { Statement } "}" .
```

A block is a sequence of statements in braces, and a scope (section 4.7). An `#if`'s branch is written as a block but makes no scope: its statements are the enclosing block's (section 4.9). A block may stand on its own as a statement, giving its declarations a scope of their own. A switch's case's statements are a block and a scope too, though not written in braces (section 6.14). When a block is left, by any way out, its deferred statements run (section 6.12).

### 6.2 Declaration statements

A local variable or constant is declared with the forms of sections 4.2 and 4.3. Several variables can also be declared from a call that returns several results:

```ebnf
MultiVarDecl = identifier "," identifier { "," identifier } ":=" Expression ";" .
```

`q, r := divmod(7, 2);` declares one variable per result, in order, each with its result's type. The value must be a call (`only a call can give several values, as in q, r := divmod(7, 2);`) of a procedure with exactly as many results as there are names (`'divmod' returns 2 values, but 3 names receive them`).

### 6.3 Expression statements

An expression followed by `;` is a statement only when it is a call: `only a call can be a statement, for now` otherwise. The call's results, if any, are discarded. One followed by a `{` has lost its keyword, an `if`'s, a `while`'s or an `#if`'s, say: `n > 1 { f(); }` is `an expression takes a block only after a keyword, as in if x > 0 { ... }`, at the `{`, or at the `==` of a switch's `x == {`; but a `{` after a call, whose `;` may be what is missing, is `expected ';', found '{'`. A `#run` as a statement is `#run in a body must be a value, as in x := #run f();`: code run while compiling for its effect is a top-level `#run` (section 7.8).

### 6.4 Assignments

```ebnf
Assignment      = Expression AssignOp Expression ";" .
AssignOp        = "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
MultiAssignment = Expression "," Expression { "," Expression } "=" Expression ";" .
```

`x = e;` stores the value of `e`, converted implicitly to the type of `x`, into `x`. The target must be a place (section 5.1); anything else is reported as what it is: `can't assign to 'N': it's a constant`, `can't assign to 'a': it's a parameter`, `can't assign to 'it': it's the loop's iterator`, `can't assign to 'it_index': it's the loop's index`, `can't assign to 'f': it's a procedure`, `can't assign to 'Mode.FREE': it's an enum's member`, or `only a variable, a field or an element can be assigned to`. A field or element of a struct or array parameter belongs to the parameter: `can't assign to 'a': it's a parameter`. Likewise a field or element of a constant, a string constant's byte included, belongs to the constant: `PRIMES[0] = 1;` and `ORIGIN.x = 1;` are `can't assign to 'PRIMES': it's a constant` and `can't assign to 'ORIGIN': it's a constant`.

`x op= e;` is `x = x op e;` with the place `x` worked out once, for each binary operator `op` of `+ - * / % & | ^ << >>`. The value `e` converts implicitly to the type of `x` (for a shift it may be any integer), and the operation is done at that type, so for `x : u8`, `x += 300;` is `300 doesn't fit in 'u8'`. A pointer takes `+=` and `-=` by an integer (section 5.14). A flags value takes `|=`, `&=` and `^=`, `e` converting to its type (`f &= ~.SOLID;`), and an enum no other (section 3.18). When `x` or `e` is typed and of a struct, a union, a tagged union or an enum type, but for what a flags value's `|=`, `&=` and `^=` take, `x op= e;` calls the `op=` a program declares for them, given `x`'s address, or, with none matching, is `x = x op e;` with the `op` it declares, `x` worked out once, its result of `x`'s type; with neither, it is what it is above (section 7.13).

`a, b = f();` assigns the results of a call to several targets, each result converting to its target's type, but not, for now, to `Any` (`a value of type 'int' doesn't convert to 'Any' implicitly`, at the target, section 3.16). It takes `=` only (`a, b += f();` is `expected '=', found '+='`), and the value must be a call with as many results as there are targets. The call runs before any target is worked out (section 5.18), so `a, b = swap(a, b);` passes the old values.

### 6.5 if

```ebnf
IfStmt = "if" Expression Block [ "else" ( Block | IfStmt ) ]
       | "if" [ "#complete" ] Expression "==" "{" { Case } "}" .
```

`if c { ... }` runs its block when the condition `c` is true; `else` gives a block to run otherwise, or another `if`. The condition must be a `bool`: an integer is not one (`the condition of 'if' must be a bool, not 'int'`). A declaration can't come before it, as C++ and Go let one: `if x := f(); x > 0 {` is `'if' takes only a condition; declare 'x' before it`. It needs no parentheses, though it may have them: the `{` of the body ends it, or an `==` right before a `{`, which makes the `if` a switch on the whole expression before it, `if x == { case 1; ... }` (section 6.14). The bodies are always blocks in braces, so an `else` always belongs to the nearest `if`, and a chain of `else if` may be as long as needed, its last `if` a switch too.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

sign :: (n: int) -> int {
    if n < 0 { return -1; } else if n == 0 { return 0; } else { return 1; }
}

main :: () {
    if sign(-5) == -1 && sign(0) == 0 && sign(9) == 1 { puts("signs"); }
}
```

```text
signs
```

### 6.6 while

```ebnf
WhileStmt = "while" Expression Block .
```

`while c { ... }` tests the condition, a `bool` (`the condition of 'while' must be a bool, not 'int'`), before each iteration, and runs the block as long as it is true. As for an `if`, a declaration can't come before it: `while x := f(); x > 0 {` is `'while' takes only a condition; declare 'x' before it`.

### 6.7 for over a range

```ebnf
ForStmt = "for" [ "*" ] [ identifier ":" ] Expression [ ".." Expression ] Block .
```

`for a..b { ... }` runs its body once for every value from `a` to `b`, both included, in increasing order: `for 0..9` runs ten times. If `a` is greater than `b` it runs none. The ends are evaluated once each, `a` first, before the first iteration. The loop stops after `b` without computing `b + 1`, so a range that ends at its type's largest value ends.

The ends are integers that meet at a type as arithmetic operands do (section 5.3): otherwise `'..' needs integers, not 'bool'`, or `mismatched types 'u8' and 's8' for '..'; cast one of them`. The iterator has that type, an `int` when both ends are untyped.

In the body the iterator is called `it`, and `it_index` is an `int` counting the iterations from 0. A name followed by `:` right after `for` names the iterator instead of `it`: in `for i: 1..10`, `i` is declared and `it` is not, so inside such a loop `it` is an enclosing loop's, if there is one. The iterator cannot be called `it_index` (`a loop's iterator can't be called 'it_index'`). The iterator and `it_index` are declared in the body's block, and are read-only. C's `for (int i = 0; i < 10; i++) {` is `'for' goes over a range or a sequence, as in for i: 0..9`.

```rig
putchar :: (c: s32) -> s32 #foreign libc;

main :: () {
    for row: 1..3 {
        for 1..row { putchar(42); }
        putchar(10);
    }
}
```

```text
*
**
***
```

A range takes no `*`: `'for *' needs an array, a view or a string, not a range`.

### 6.8 for over a sequence

`for s { ... }` runs its body once for each element of `s`, an array, a view, a resizable array or a string, in order. In the body, `it` is the element, a copy made when its iteration begins, and `it_index` its index, an `int`. A name followed by `:` names the iterator instead of `it`, as for a range.

`for * s { ... }` makes the iterator a pointer to each element (a `*T`, or a `*u8` for a string), so the body can change the elements. That needs the elements to have an address, as `*s[0]` does: an array must be a place (otherwise, for example, `can't take the address of 'a': it's a parameter`, or `can't take the address of 'PRIMES': it's a constant`), while a view's and a resizable array's elements always have one, and so do a string's, unless the string is part of a constant (section 5.11): `for * NAME`, for `NAME :: "rig";`, is `can't take the address of 'NAME': it's a constant`.

The sequence is evaluated once, before the first iteration, and its count and data are taken then: the body may change a view, and the loop does not see it. A view or string whose count is 0 or less runs no iteration. Before the first iteration, a view or string whose count says there are elements but whose data is null stops the program (section 8.4).

A resizable array is gone over as a view is (section 3.17). The body may grow it, and the loop goes on over the elements it had when it started: with room reserved for what the body adds, they stay where they are, and past that room the array's old memory may be moved or given back while the loop still reads it, a memory error that no check catches (section 8.6).

A `for` over anything else is `'for' needs a range, an array, a view or a string, not 'int'`, a resizable array being one of the arrays there.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    numbers := int.[3, 1, 4];
    for * numbers { it.* *= 10; }
    total := 0;
    for n: numbers { total += n + it_index; }
    if total == 83 { puts("80, plus 0 + 1 + 2"); }

    vowels := 0;
    for "sequence" {
        if it == 101 || it == 117 { vowels += 1; }
    }
    if vowels == 4 { puts("four vowels"); }
}
```

```text
80, plus 0 + 1 + 2
four vowels
```

### 6.9 break and continue

`break;` leaves the innermost loop around it, a `while` or a `for`, and execution goes on after the loop. A switch is no loop: a `break` or `continue` in one of its cases acts on the loop around the switch (section 6.14). `continue;` ends the current iteration of the innermost loop: a `while` tests its condition again, and a `for` goes on to its next value or element. Outside a loop, each is an error: `'break' is only allowed inside a loop`. Each leaves the blocks between it and the loop, the loop's body among them, and runs their deferred statements before it goes on (section 6.12).

### 6.10 return

```ebnf
ReturnStmt = "return" [ Expression { "," Expression } ] ";" .
```

`return` ends the procedure. It gives one value per result of the procedure, in order, each converting implicitly to its result's type. Another number of values is an error:

- `'f' returns 's32', but this return gives no value`;
- `'g' returns nothing, but this return gives a value`;
- `'divmod' returns 2 values, but this return gives 1`.

A call in a `return` is one value, its first result, even when it returns as many results as the procedure: `return divmod(a, b);` in a procedure with two results gives one value.

A `return` works out its values in order and puts each aggregate one in the caller's memory for it (section 10.4: a local living there is there already); then it runs the deferred statements of every block of the procedure around it (section 6.12), and then the procedure returns. So the values are the ones worked out before the deferred statements ran.

### 6.11 Reaching the end of a procedure

A procedure with no results returns when it reaches the `}` of its body. A procedure with results must return them on every path, so it must not reach that `}`: `'f' must return a value on every path, and this one reaches its end` (`... must return its values on every path ...` with several results), at the `}`.

A block reaches its end unless its last statement is one of:

- a `return`;
- a block that does not reach its own end, or a `push_context` whose block does not (section 6.13);
- an `if` with an `else`, neither of whose blocks reaches its end;
- an `#if` whose taken branch does not reach its end (section 4.9): one that took no branch reaches it;
- a switch past which no value goes on without a case, since it has a `case;`, or is `#complete` with a case for every member's value, or is on a tagged union with a case for every member (a value no member has stops the program, sections 6.14, 3.20), and none of whose cases reaches its end, but one ending with `#through`, which goes on into the next case, judged in its turn (section 6.14). Only `case;`, `#complete` and a tagged union's members count: a `bool`'s switch with a case for each value and no `case;` reaches its end;
- a `while` whose condition is the constant `true` and that has no `break` of its own.

An `if`, an `#if` or a `while` whose condition has an error is taken not to reach its end, so the condition's message is the only one; so is a switch whose switched expression has an error, whose `#complete` is refused, or that is `#complete` and doesn't cover every value, or a tagged union's switch with a mistake in a case's value or a member it doesn't handle, its message said. A `defer` changes nothing here: deferred code can't return (section 6.12), so a block that ends with a `defer` reaches its end, and one that ends with a `return` after a `defer` doesn't.

```rig
first_even :: (values: []int) -> int {
    for values {
        if it % 2 == 0 { return it; }
    }
    return -1;
}

main :: () {}
```

### 6.12 defer

```ebnf
DeferStmt = "defer" Statement .
```

`defer S` runs the statement `S` when the block the `defer` is written in is left, however it is left: what a procedure takes, it gives back where it took it, once, rather than on every path. `S` is any statement but a declaration, which would end as soon as it ran: `defer x := f();` is `a deferred statement can't declare anything: its block ends when it runs`, at the declaration's first name. It may be a block, so a `defer` has two forms, `defer Statement` and `defer Block`: `defer free(p);`, `defer count -= 1;`, `defer if open { close(); }` and `defer { a(); b(); }`. An expression that isn't a call is refused as any such statement is (section 6.3): `defer count + 1;` is `only a call can be a statement, for now`, and `defer #run f();` is `#run in a body must be a value, as in x := #run f();`. `S` is a block of its own, a scope (section 4.7), even when it isn't written in braces: what a block, an `if` or an `#if` branch inside it declares ends with it, and a `defer` inside it belongs to it.

**When it runs.** A `defer` is registered when execution reaches it, and its statement runs when the block it is written in is left, by any way out: falling off the block's end, a `return`, or a `break` or `continue` leaving it. A `defer` not reached isn't registered: after `if bad { return; } defer f();`, the early `return` doesn't run `f`. A block's deferred statements run in reverse order of registration, the last reached first. Leaving several blocks at once runs the innermost block's first, then each enclosing one's, up to the block the jump lands in: a `return` runs those of every block of the procedure around it, and a `break` or a `continue` those of the blocks inside its loop, the loop's body included (sections 6.9, 6.10).

- A loop's body is a block, left at the end of every iteration: a `defer` in it runs once per iteration, before the next test or step, and a `continue` or `break` runs it too.
- An `#if` in a body makes no scope (section 4.9): a `defer` in its taken branch belongs to the enclosing block.
- A switch's case is a block (section 6.14): a `defer` in it runs when the case is left, by its end, a `#through` into the next case, a `break`, a `continue` or a `return`.

**What it sees.** The deferred statement is worked out when it runs, not when the `defer` is reached: `defer print_int(n);` prints `n` as it is when the block ends. It names what is in scope at the `defer` (section 4.7), all of which is still there when it runs, since the `defer` is in the block being left, and it runs with the context current where the `defer` is written (section 6.13).

**Return values first.** `return e1, e2;` works out its values in order and puts each aggregate one in the caller's memory for it (section 10.4); then the deferred statements run, then the procedure returns (section 6.10). So a deferred statement that changes a local the `return` named doesn't change what is returned: in `x := 1; defer x = 2; return x;` the result is 1. Returning a view of memory a deferred statement frees is a dangling view, a memory error no check catches (section 8.6).

**What deferred code may not do.** It leaves itself only by its end. A `return` anywhere in it is `can't return from a deferred statement`, and a `break` or `continue` whose loop is outside it is `'break' can't leave a deferred statement` (`'continue' can't leave a deferred statement`), each at its keyword. A loop inside deferred code may `break` and `continue` as any loop, and a `break` or `continue` with no loop around it at all is `'break' is only allowed inside a loop`, as anywhere (section 6.9). A procedure that deferred code calls, or that a `#run` in it reaches, is a body of its own, whose `return`s are its own. A `defer` inside deferred code is allowed, and runs when the deferred statement's block ends: `defer { defer b(); a(); }` runs `a`, then `b`.

**`main`.** Its deferred statements run before it returns to the C runtime, which then flushes the output streams (section 7.4).

**What runs none.** A runtime error stops the program without running any deferred statement (section 8.1). So does C's `exit`, called by the program or by a `#run`'s code, which ends the compiler (sections 7.4, 7.8).

**The top level.** Only a body has blocks to leave: at the top level, a top-level `#if`'s branch included, `defer` is `defer can only be in a body`, at the keyword. In a top-level `#run { ... }`, whose block is a procedure's body (section 7.8), `defer` works as in any body, `return;` included. Code that a `#run` runs runs its deferred statements as the compiled program does, since the interpreter runs the same code (section 10.8).

**Reaching the end** of a procedure (section 6.11) is unchanged: deferred code can't return, so it changes nothing about which paths reach a `}`.

Each `defer` is a level for the limit on how deeply blocks nest, its statement a block of its own (section 9.4). The compiler compiles the deferred statement at each way out of its block, a copy for each, each at the deferred statement's own lines, so a debugger stepping out of a block stops at the deferred lines in the order they run, though a breakpoint on a deferred line that runs at several ways out is refused by cdb, and in gdb stops at one copy unless the line is in a block of the deferred code that declares a variable itself (section 10.7).

```rig
puts :: (s: *u8) -> s32 #foreign libc;
printf :: (format: *u8, ..) -> s32 #foreign libc;

find :: (values: []int, wanted: int) -> int {
    puts("searching");
    defer puts("done searching");      // runs on every return below
    for values {
        defer printf("looked at %lld\n", it);
        if it == wanted { return it_index; }
    }
    return -1;
}

main :: () {
    numbers := int.[4, 8, 15];
    printf("found at %lld\n", find(numbers, 8));
}
```

```text
searching
looked at 4
looked at 8
done searching
found at 1
```

The loop's body is left at the end of the first iteration, which runs its `defer`, and by the `return` in the second, which runs the loop body's `defer` and then the one of the procedure's body. The value returned was worked out before either ran, and `main` prints it last.

```rig error
first :: () -> int {
    defer return 1;
    return 0;
}

main :: () {}
```

```text
example.rig:2:11: error: can't return from a deferred statement
        defer return 1;
              ^
```

### 6.13 push_context

```ebnf
PushContextStmt = "push_context" Expression Block .
```

`push_context e { ... }` runs its block with `e` as the context (section 7.10): inside it, `context` is `e`, and every call of a procedure that takes the context passes `e`. So the code the block calls, at any depth, takes its memory from `e`'s allocator and its temporary storage without being handed them. Once the block is left, the context is the one before it again.

- **The expression** is a `Context`, converted as a typed variable's value is (section 4.3), so `.{...}`, a compound literal without its type (section 5.17), is one. Anything else is `push_context needs a 'Context', not 'Allocator'`, at the expression's start, naming its type, a `*Context` too: a pointer `p` is pushed as `p.*`. It is worked out once, where the `push_context` is, before the block runs and with the context around it: `push_context context { }` pushes the current context itself.
- **A place** (section 5.1), such as a variable, a field or `p.*`, is pushed by its address, as converting it to `Any` takes its address (section 3.16): the block's `context` is that place, so the block's assignments to `context`'s fields change it, and it is the context of everything the block calls. Any other value, such as a call's result or a literal, is copied into a temporary of the procedure, made anew each time the `push_context` runs, and the block's `context` is that copy, which ends with the block: keeping its address (`*context`) past the block is a memory error no check catches (section 8.6).
- **Leaving the block**, by its end, by a `return`, or by a `break` or `continue` that leaves it, goes back to the context before it. The push is lexical: the block's code runs with the pushed context and the code around it with its own, and nothing is undone at run time, so no way out can miss it. A `push_context` may be in any block, another `push_context`'s, a loop's body and deferred code included.
- **Deferred code** runs with the context where its `defer` is written (section 6.12): a `defer` in the block runs with the block's context, whichever way the block is left, and one outside it, run by a `return`, `break` or `continue` inside it, with the context outside.
- **The block** is a block and a scope as any other (sections 6.1, 4.7). A `push_context` reaches its end when its block does (section 6.11), and a `break` or `continue` in the block leaves the loop around it, as from any block (section 6.9).
- **The top level.** Only a body runs code: at the top level, a top-level `#if`'s branch included, `push_context` is `push_context can only be in a body`, at the keyword. In a top-level `#run { ... }`, whose block is a procedure's body (section 7.8), it works as in any body.
- **A `#c_call` procedure** has no context of its own, since C calls it with none, and inside a `push_context` it has the one pushed (sections 7.6, 7.10).

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

// The heap, counting what it gives: data is the count.
counting_proc :: (mode: Allocator_Mode, size: int, old_size: int, old_memory: *void, data: *void) -> *void {
    if mode == .ALLOCATE { (cast(*int) data).* += 1; }
    return heap_allocator_proc(mode, size, old_size, old_memory, null);
}

// Deep in a program: memory from the context, whichever it is.
make_room :: (size: int) -> *void {
    a := context.allocator;
    return a.proc(.ALLOCATE, size, 0, null, a.data);
}

main :: () {
    count := 0;
    counted := context;
    counted.allocator = Allocator.{counting_proc, *count};
    p : *void;
    push_context counted {
        p = make_room(64);
    }
    q := make_room(64);
    printf("%lld\n", count);
    heap_allocator_proc(.FREE, 0, 0, p, null);
    heap_allocator_proc(.FREE, 0, 0, q, null);
}
```

```text
1
```

`counted` is a copy of `main`'s context with another allocator, which counts what it gives. `make_room` is handed no allocator: in the block it is given `counted`, and its memory is counted, and after the block it is given `main`'s context again, whose allocator is the heap.

```rig error
main :: () {
    push_context context.allocator { }
}
```

```text
example.rig:2:18: error: push_context needs a 'Context', not 'Allocator'
        push_context context.allocator { }
                     ^
```

### 6.14 The switch

```ebnf
IfStmt = "if" Expression Block [ "else" ( Block | IfStmt ) ]
       | "if" [ "#complete" ] Expression "==" "{" { Case } "}" .
Case   = "case" [ Expression ] ";" { Statement } [ "#through" ";" ] .
```

`if x == { ... }` is a switch, Jai's: `x` is worked out once, and the case whose value equals it runs. Each `case v;` is followed by its statements, up to the next `case` or the switch's `}`; `case;`, with no value, is the default, which runs when no case has `x`'s value. No case runs on into the next unless it ends with `#through;`. With no case for the value and no `case;`, nothing runs.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

describe :: (n: int) {
    if n == {
        case 0;  puts("none");
        case 1;  puts("one");
        case 2;  puts("a pair"); #through;
        case 3;  puts("a few");
        case;    puts("many");
    }
}

main :: () {
    describe(2);
    describe(3);
    describe(7);
}
```

`describe(2)` prints `a pair` then `a few`; `describe(3)` `a few`; `describe(7)` `many`:

```text
a pair
a few
a few
many
```

**Telling it from an `if`.** An `==` right before a `{` ends the expression it follows, however deep, and is never a comparison, since no expression starts with `{`. So `if a == b {` and `if x == .{1, 2} {` are `if`s, comparing, and `if (x) == {`, `if a && b == {` and `if it > limit == {` are switches on `x`, `a && b` and `it > limit`. Where a statement starts, `x == {` is a switch whose `if` was forgotten (section 6.3). Anywhere else an expression is followed by `== {`, it is the error for what was expected after the expression: `x := a == { };` is `expected ';', found '=='`, `if (x == {` is `expected ')', found '=='`, and `while x == {`, `#if x == {` and `push_context x == {` are `expected '{', found '=='`. There is no switch while compiling: an `#if` picks code, and a switch is always code that runs.

**What it switches on.** `x` is checked once, as an operand: an integer, an enum (section 3.18), flags included, a `bool`, a `string`, a pointer, `*void` included, or a tagged union (below; a pointer to one is a pointer). An untyped constant takes its default type (section 3.12): `if 3 == {` is on an `int`. Anything else, a float, a struct, a union, an array, a view, a resizable array, a procedure value or an `Any`, is `a switch needs an integer, an enum, a bool, a string, a pointer or a tagged union, not 'float64'`, at `x`'s start, naming its type, a struct's even when the program declares an `==` for it (section 7.13): a switch compares by the built-in `==`, its cases known while compiling, and never calls a procedure; `.FREE` alone is `this member's enum isn't known; write it with its enum, as in Mode.FREE`, as anywhere nothing gives it one. A switch on a constant is a statement as any other: each case is checked and compiled, and the one with the constant's value runs.

**On a tagged union.** A switch on a tagged union switches on its tag: each case names a member, `case .circle;` or `case Shape.circle;`, and inside it `it` is that member, in the union itself; every member needs a case, or the switch a `case;`, and no case ends with `#through`. Section 3.20 gives its rules and messages; the rest of this section is the other switches', but for `case;`, the blocks and jumps, `else` and the syntax, which are the same. One with a case for every member reaches its end only through a case that does (section 6.11).

**The cases' values.** Each converts to `x`'s type as an assignment's value does (section 6.4): `.FREE` takes `x`'s enum, an untyped constant its integer type, `null` its pointer type, and a value that doesn't convert is `a value of type 'string' doesn't convert to 'int' implicitly`, `'.FREE' needs an enum type, not 'int'` or `300 doesn't fit in 'u8'`. Each must be known while compiling, and is never worked out at run time:

- an integer's, an enum's or a `bool`'s is a constant (section 5.9): a literal, a named constant, a member, `.FREE`, a flags expression such as `.A | .B`, a cast of one, or a `#run`'s number;
- a string's is constant data: a string literal, a constant holding one, or a `#run`'s string, compared as `==` compares strings (below);
- a pointer's can only be `null`, the one pointer known while compiling as a number: a string literal's address has none until the program is linked, so any other value of a pointer switch, a constant `cast(*u8) "x"` included, is `a pointer's case can only be null, as in case null;`, at it.

Anything else, a variable say, is `a case's value must be known while compiling`, at its start.

**Each value once.** Two cases with the same value are an error at the second, `this value already has a case at PATH:L:C`, naming where the first value starts. Values are compared, not how they're written: `case 1;` and `case ONE;` for `ONE :: 1;` are the same, so are two members sharing a value, and a string constant and a literal with its bytes. There is at most one `case;`: a second is `this switch already has a 'case;' at PATH:L:C`, at its `case`. `case;` may come anywhere among the cases, first, last or between.

**`#through`.** A case's last statement may be `#through;`: once the case's statements have run, its block is left, its deferred statements run (section 6.12), and the next case's statements run, in source order, without comparing its value, a `case;` included when it comes next. It is only a case's last statement, and never the last case's: one followed by another statement in its case is `#through must be its case's last statement`, one ending the last case `#through can't end the last case: there's no case after it`, and one anywhere else, a block or an `#if` inside a case included, `#through can only end a switch's case, as in case 1; a(); #through;`, each at the `#through`. A case may be empty, so `case 1; #through; case 2; f();` runs `f` for 1 and for 2.

**`#complete`.** `if #complete m == { ... }` is a switch on an enum that must name every value the enum's members have: each member's value, in declaration order, must be some case's value, `case;` or not, since `#complete` says "tell me when a member has no case". Members sharing a value are covered by one case of either name. The values missing are named each by its first member, in one message at the `#complete`: `this switch is #complete, but 'Mode.FREE_ALL' has no case`, `... but 'Mode.FREE' and 'Mode.FREE_ALL' have no case`, `... but 'Mode.RESIZE', 'Mode.FREE' and 'Mode.FREE_ALL' have no case`. It is judged once every case's value has checked with no error, so a mistake in one gives no second message about the member it meant. On a tagged union it adds nothing (section 3.20). On anything else but an enum it is `#complete needs an enum, not 'int'`, at it, and the cases are checked as without it. An `enum_flags` is no such enum: its values are mostly combinations of its members, and `0`, which none of its implicit members has, so `#complete` on one is `#complete needs an enum, not the enum_flags 'Look'`, at it, the cases checked as without it too. Either message is the switch's only one: it is taken not to reach its end (below), so a procedure whose cases all return isn't told it reaches its end. After an `if` that isn't a switch it is `#complete is for a switch, as in if #complete x == { ... }`.

**No case at run time.** A `#complete` switch with no `case;` can still meet a value no member has: `cast(Mode) 7`, or memory C wrote. That stops the program with a runtime error at the `if`, `runtime error: no case for value 7 of 'Mode'`, the value written in decimal as the enum's integer type's sign reads it (section 8.1). A switch on a tagged union without `case;` is checked the same way: a tag no member has, one C wrote say, stops it at the `if` with `runtime error: no case for value 7 of 'Shape'`, the tag written as its type's sign reads it (section 3.20). It is checked with bounds checks on or off, as a null pointer is (section 8.4): it isn't a bounds check. A switch with a `case;`, or that is neither `#complete` nor on a tagged union, has no such check: a value with no case runs `case;`, or nothing.

```rig runtime-error
#import "Basic";

Mode :: enum { ALLOCATE; RESIZE; FREE; }

main :: () {
    print("before\n");
    m := cast(Mode) 7;
    if #complete m == {
        case .ALLOCATE; print("allocate\n");
        case .RESIZE;   print("resize\n");
        case .FREE;     print("free\n");
    }
}
```

This program prints `before`, then stops:

```text
example.rig:8:5: runtime error: no case for value 7 of 'Mode'
```

**Blocks and jumps.** Each case's statements are a block and a scope of their own (sections 6.1, 4.7): two cases may declare the same name, and a `defer` in a case runs when the case is left, by its end, a `#through`, a `break`, a `continue` or a `return` (section 6.12). A switch is no loop: `break` and `continue` in a case act on the loop around the switch, leaving the case's block (section 6.9), and with none around are `'break' is only allowed inside a loop`.

**Reaching the end.** A switch reaches its end (section 6.11) when a value may find no case, since it has no `case;` and isn't `#complete` with a case for every member's value, or when a case that doesn't end with `#through` reaches the end of its block; a case ending with `#through` goes on into the next, which is judged in its turn. Only `case;` and `#complete` count as covering every value: a switch on a `bool` with `case true;` and `case false;` and no `case;` reaches its end. A switch whose switched expression has an error, whose `#complete` is refused (not an enum, or an `enum_flags`), or that is `#complete` and doesn't cover every value, is taken not to reach its end, so its message is the only one.

```rig
#import "Basic";

Mode :: enum { ALLOCATE; RESIZE; FREE; FREE_ALL; }

name :: (m: Mode) -> string {
    if #complete m == {
        case .ALLOCATE; return "allocate";
        case .RESIZE;   return "resize";
        case .FREE;     return "free";
        case .FREE_ALL; return "free all";
    }
}

first_word :: (s: string) -> int {
    if s == {
        case "";      return 0;
        case "hello"; return 1;
        case;         return -1;
    }
}

main :: () {
    print("{} {}\n", name(.FREE), name(Mode.RESIZE));
    print("{} {} {}\n", first_word(""), first_word("hello"), first_word("help"));
}
```

Neither procedure reaches its end: `name`'s switch has a case for every member's value, each returning, and `first_word`'s has a `case;`. A `Mode` that no member has stops the program at `name`'s `if`. The program prints:

```text
free resize
0 1 -1
```

**How a string switch compares.** A switch on a string compares it with each case's value in turn, in source order, as `==` does (section 6.5), until one is equal: first the counts, then, only when they are the same, the bytes. Its count and data are read once, before the first comparison. So a string whose count is above 0 and whose data is null passes every case of another count, and stops at the switch's `==` with `null pointer dereference` at the first case of its count (section 8.4).

**`else` and `else if`.** A switch takes no `else`, its default being `case;`: an `else` after its `}` is `a switch takes no else; its 'case;' runs when no case does`, at the `else`. A switch may be the `if` after an `else`, `if n == 1 { ... } else if n == { ... }`, ending the chain.

**Syntax.** Right inside a switch's braces only cases go: anything before the first `case` is `expected 'case', found identifier 'a'`. A `case` anywhere a statement starts outside a switch's braces, a block inside a case included, is `'case' can only be right inside a switch's braces, as in if x == { case 1; a(); }`, at it. A case's value is followed by `;`: `case 1 x += 1;` is `expected ';', found identifier 'x'`. The braces are a level for the limit on how deeply blocks nest, each case's block inside it (section 9.4).

```rig error
Mode :: enum { ALLOCATE; RESIZE; FREE; FREE_ALL; }

release :: (m: Mode) -> int {
    if #complete m == {
        case .ALLOCATE; return 1;
        case .RESIZE;   return 2;
        case .FREE;     return 3;
    }
    return 0;
}

main :: () {}
```

```text
example.rig:4:8: error: this switch is #complete, but 'Mode.FREE_ALL' has no case
        if #complete m == {
           ^
```

## 7. Procedures

### 7.1 Declaration

```ebnf
ProcDecl  = identifier "::" Signature ( { "#c_call" | "#no_abc" | "#test" } [ "#modify" Block ] Block
                                       | "#foreign" identifier [ string_lit ] ";" | "#compiler" ";" ) .
Signature = "(" [ Params ] ")" [ "->" Results ] .
Results   = Type { "," Type } | "(" Type { "," Type } ")" .
Params    = Param { "," Param } [ "," ".." ] .
Param     = [ "using" ] [ "$" ] identifier ":" [ ".." ] Type [ "=" Expression ] .
AliasDecl = identifier "::" ProcType ";" .
```

After `::`, a `Signature` that reaches its `;`, outside parentheses and brackets, before any `{`, any directive but `#c_call`, the next declaration (an identifier that starts a line, followed by `::`) or the end of the file declares no procedure but a procedure type's alias (section 3.22), at the top level and in a body: `Cb :: (code: int, name: string) -> bool;` is the type `(int, string) -> bool` under the name `Cb`, read as a procedure type is (section 3.15), so its parameters' names are dropped, a default value is `a procedure type can't have default values` and a `$` is refused as in any type that isn't a parameter's. So is a `(` that would begin a constant's value but whose `)` is followed by `->`, `Cb :: (int, string) -> bool;` (section A.2). A signature followed by any other directive and then its `;`, `f :: () #caller_location;`, stays a procedure's, whose body is missing: `expected '{', found directive`; so does one whose `;` comes only after the next declaration, `f :: () -> int` with `N :: 5;` on the next line, `expected '{', found identifier 'N'`. A `ConstDecl` whose value names a type (section 4.2) is an alias too.

A parameter's `Type` may declare a type parameter, `"$" identifier`, which makes the procedure generic (section 7.11); no other type may. So does a `$` before a parameter's name, which makes each call give it a type, `$T: Type`, or a constant, `$N: int` (section 7.11). A generic procedure may have a `#modify` block right before its body, after its `#no_abc`, code run while compiling before each new set of bindings its calls give makes an instance (section 7.12).

An operator for the program's own types is declared as a procedure is, the keyword `operator` and its operator in place of the name, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, with rules of its own (section 7.13).

A procedure is declared at the top level with its name, its signature and its body. The signature lists the parameters in parentheses, each a name and a type, which may be followed by `=` and the parameter's default value, passed by a call that leaves the parameter out (section 7.2), and after `->` the types of its results, separated by commas, with or without parentheses around them: `-> int, int` and `-> (int, int)` are the same. A procedure with no `->` returns nothing. A result that is a procedure type (section 3.15) is written as in any other place: `-> (int) -> int` returns a `(int) -> int`, since parentheses followed by `->` are a procedure type's. Before the body, `#c_call` makes the procedure one that C can call (section 7.6) and `#no_abc` turns off its bounds checks (section 7.7): each at most once (`'#c_call' is written twice`), in either order. One parameter may be written `name: ..T`, which takes the rest of a call's arguments as a view, `[]T`, and the parameters after it, if any, have default values (section 7.2). A parameter written `using e: *Entity` lets the body name the fields of the struct it is, or points at, directly (section 3.21). A foreign procedure's list may instead end with C's bare `..`, after at least one parameter: it takes more arguments, as a C function declared with `...` does (section 7.6). In place of the body, a foreign procedure has `#foreign`, its library and, when the C function's name is not the procedure's own, that name in a string (section 7.6), and a procedure the compiler does itself has `#compiler` and a `;`, which only a module that ships with rig may declare (section 7.9).

```rig
divmod :: (a: int, b: int) -> int, int {
    return a / b, a % b;
}

main :: () {
    q, r := divmod(17, 5);
}
```

Procedures may be declared in any order, and may call themselves and each other. A procedure's name is also a value, the procedure's address, which can be stored and called through (sections 3.15, 5.10).

### 7.2 Parameters

Each argument's value is converted to its parameter's type and passed **by value**: the procedure receives its own copy, and nothing it does changes the caller's value. A struct or an array is copied whole; a view or a string is copied as its count and pointer, so its elements are shared with the caller; a resizable array is copied as a struct is, its 40 bytes, and its elements are shared too (section 3.17).

Parameters are **read-only**: a parameter cannot be assigned to (`can't assign to 'a': it's a parameter`), nor can the fields or elements of a struct or array parameter, nor a view or string parameter's `.count` and `.data`, nor a resizable array parameter's four members, and a parameter has no address. To change a value, copy it into a variable first. Memory reached through a parameter is not read-only: the elements of a view or a resizable array and what a pointer points at can be changed, which is how a procedure changes its caller's data. A procedure that grows its caller's resizable array takes a pointer to it, `*[..]T`, as the built-in procedures do (section 3.17). The same goes for the fields a `using` parameter's body names directly (section 3.21): a value parameter's own fields are read-only (`can't assign to 'id': it's a field of the parameter 'e'`), and those reached through a pointer, the parameter's or a `using` field's, are what it points at.

```rig
puts :: (s: *u8) -> s32 #foreign libc;

fill :: (values: []int, n: int) {
    for * values { it.* = n; }
}

main :: () {
    a : [4]int;
    fill(a, 7);
    if a[0] == 7 && a[3] == 7 { puts("filled through the view"); }
}
```

```text
filled through the view
```

**Variadic procedures.** One of a procedure's parameters may be written `name: ..T`, after any number of others, none included: the procedure is **variadic**, and takes, after one argument for each parameter before it, any number more, none included, each converted to `T` (section 5.10). In the body the parameter is a `[]T`, a view of those arguments, read-only as every parameter is, its elements reached through the view; when the call gives no such arguments and no spread, it is zeroed, its count 0 and its data `null`. A call may instead spread a view or an array it already has into the parameter, `sum(0, ..values)` (section 5.10). A view is passed as it is. An array is passed as a view of its own elements when it is a place or a constant, with no copy of them, and of a temporary copy otherwise, as for a call's result or a literal (`..three()`, `..int.[1, 2]`; section 5.17). A spread of no elements gives count 0 too, but its data need not be `null`, as for an empty array place: `e: [0]int; f(..e);`. A procedure takes one `..T` parameter at most: a second is `a procedure takes at most one '..' parameter`, at its `..`. The parameters after it, if any, take only their default values (below). `T` is any type a view's elements may be, which is any type but `void` (section 3.10): `..void` is `'void' is only a pointer's target, as in *void`, at the `void`. When the `..T` parameter is the last, the procedure's type says `..T`: `(first: int, rest: ..int) -> int` is a `(int, ..int) -> int`, a type of its own (section 3.15).

C passes no view, so a foreign procedure can't take a `..T` parameter, nor can a `#c_call` one (section 7.6): `a foreign procedure can't take '..int': C's other arguments are written '..' alone, as in (format: *u8, ..)` and `a #c_call procedure can't take '..int'`, at the `..`. Neither can a `#compiler` procedure, for now (section 7.9). C's bare `..` is a foreign procedure's alone (section 7.6), and a Rig procedure takes more arguments as `..T`.

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

sum :: (first: int, rest: ..int) -> int {
    total := first;
    for rest { total += it; }
    return total;
}

// Forwarding is spreading.
log_sum :: (label: *u8, values: ..int) {
    printf("%s: %lld\n", label, sum(0, ..values));
}

main :: () {
    printf("%lld\n", sum(1));              // rest is empty
    printf("%lld\n", sum(1, 2, 3));
    more := int.[10, 20, 30];
    printf("%lld\n", sum(0, ..more));      // the array spread, not copied
    log_sum("forwarded", 4, 5);
}
```

```text
1
6
60
forwarded: 9
```

Parameters may follow the `..T` one, and a call gives them nothing: every argument after those before the `..T` parameter is one of its `..` arguments, the last one included, so each parameter after it is left out at every call, a spread's included, and passed its default value (below; section 5.10). So each needs one: `'total' needs a default value, since it comes after the '..' parameter`, at its name. A procedure can take its caller's place there (below), after its `..` arguments, as Basic's `sprint` and `print_to_builder` do (section 7.10), and as `trace` does here. A `Source_Code_Location` given one by one is one more `..` argument, an `Any` for `..Any`, never the place. Nor can such a procedure be a value: a procedure type keeps no default values, so a call through a value could never fill the parameters after its `..T` (section 3.15).

```rig
#import "Basic";

trace :: (format: string, args: ..Any, loc: Source_Code_Location = #caller_location) {
    print("{}:{}: ", loc.file, loc.line);
    print(format, ..args);
    print("\n");
}

main :: () {
    trace("starting");
    trace("{} + {} = {}", 1, 2, 3);
}
```

```text
example.rig:10: starting
example.rig:11: 1 + 2 = 3
```

```rig error
sum :: (values: ..int, total: int) -> int { return total; }

main :: () {}
```

```text
example.rig:1:24: error: 'total' needs a default value, since it comes after the '..' parameter
    sum :: (values: ..int, total: int) -> int { return total; }
                           ^
```

**Default values.** A parameter written `name: Type = Expression` has a **default value**, which a direct call that leaves the parameter out passes in its place (section 5.10): with `repeat :: (s: *u8, times: int = 2, separator: *u8 = " ")`, `repeat("ho")` is `repeat("ho", 2, " ")`. Only a parameter written with its type has one: `n := 0` as a parameter is `a parameter needs its type, as in n: int = 0`, at the `:=`, for now. A call's arguments go to the first parameters, in order, so it can leave out only the last ones, and once a parameter has a default value every parameter after it has one too: `'separator' needs a default value, since a parameter before it has one`, at the name of each one that has none. Beside a `..T` parameter, which takes every argument after those before it (above), only the parameters after it have default values, and each of them needs one. Those before it, which every call gives, can't: a call couldn't tell its arguments for them from the `..` ones, so a default there is `'first' can't have a default value, since a '..' parameter comes after it`, at its `=`. Nor can the `..T` parameter itself, which a call that gives it no argument leaves empty already: `a '..' parameter can't have a default value: given no arguments, it is empty`, at the `=`. Named arguments are left for later.

A default value is any expression whose value converts implicitly to its parameter's type, and it is converted as a typed variable's value is (sections 3.13, 4.3): an untyped constant takes the parameter's type (`b: u8 = 300` is `300 doesn't fit in 'u8'`), `.{1, 2}` is a struct of that type and `null` a null pointer, and a value of a type that doesn't convert is `a value of type 'string' doesn't convert to 'int' implicitly`, at the default. It is checked with the procedure's declaration, as part of its signature (section 4.8), not at its calls. Its names are the top level's that the procedure's file sees, Preload's and the predeclared ones included (sections 2.14, 4.9), whichever procedure's call leaves it out, in whichever scope: a caller's locals and its scope's names are not in scope there. It may use `context`, which is the caller's there, the context current at the call: `allocator: Allocator = context.allocator` takes the caller's allocator (section 7.10). The procedure's own parameters don't exist where a default is worked out, but they are in scope there as in the body (section 4.7), hiding the top level's names of theirs, and can't be used: in `(times: int, count: int = times)` it is `a default value can't use the parameter 'times'`, at the name, even when a global `times` exists. A default that needs its own procedure's signature, by calling the procedure or through another procedure's default, is a cycle (section 4.8).

A default value is worked out at each call that leaves it out, every time the call runs, not once when the procedure is declared: in the caller, after the arguments given, in parameter order, all before the procedure runs (section 5.18). So a default with effects has them at each such call, and one that reads a global reads it as it is then; a `#run` in a default still runs once, while compiling (section 7.8). Its code is the caller's: the procedure always receives every argument, as if the call had written them out, so its type and its code are what they would be without default values, and so is its debug information (section 10.7). The default values a call fills in, with those their own calls fill in, nest at most 1000 levels (section 9.4). A runtime error in a default value still names the operation that failed, in the file that declares the default (section 8.1), and its bounds checks are those of the procedure that declares it (section 7.7).

A procedure with a body may have default values, a `#c_call` one included, and so may a foreign procedure: a default is its Rig callers' business, so C sees a full call (section 7.6). Two kinds of procedure can't, for now, each said once, at its first default's `=`: a foreign procedure that takes C's `..`, `a procedure that takes C's '..' can't have default values, for now` (section 7.6), and a `#compiler` procedure, `a #compiler procedure can't have default values, for now` (section 7.9). A procedure type has none (section 3.15), so a call through a procedure value gives every argument, and `main` takes no parameters (section 7.4).

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

repeat :: (s: *u8, times: int = 2, separator: *u8 = " ") {
    for 1..times {
        if it > 1 { printf("%s", separator); }
        printf("%s", s);
    }
    printf("\n");
}

main :: () {
    repeat("ho");               // ho ho
    repeat("ho", 3);            // ho ho ho
    repeat("ho", 3, "-");       // ho-ho-ho
}
```

```text
ho ho
ho ho ho
ho-ho-ho
```

**The caller's place.** A parameter whose default value is `#caller_location`, `loc: Source_Code_Location = #caller_location`, is given the place of each call that leaves it out, as in Jai: where in the program the procedure was called from, for a message, a log or an allocator to name (section 7.10). Its type is Preload's (section 2.14):

```text
Source_Code_Location :: struct { file: string; line: int; column: int; }
```

- **`file`** is the path messages name the call's file by, as a runtime error there would (section 8.1): the main file's as `rig build` was given it, a loaded file's as its `#load` made it, a module's file by its absolute path (sections 2.13, 2.14). **`line` and `column`** are those of the callee's name in the call, counted from 1 (section 2.2), where a reader sees the call start, so two calls on one line have two places. A zeroed one, `file` empty and `line` 0, is no place.
- Each call that leaves the parameter out has its own place, and a call in a loop the same one each time it runs. A call in another procedure's default value, as `here()` in `(loc: Source_Code_Location = here())`, `here` taking a default `#caller_location` itself, has its own place there, in the file that declares that default, whichever call leaves the outer default out, as a default's code is (above). In a `#run`'s code it is the call's place in that code, and a `#run`'s result that holds one is baked as any struct of a string and two `int`s is (section 7.8); compiled, interpreted and while compiling, the place is the same.
- The place is made from the call alone: it needs no context (section 7.10). A call that gives the parameter passes what it gives, as for any default, so a procedure that takes a place itself can pass it on to name its own caller, as `warn` does below. A call through a procedure value gives every argument (above), so it passes a place itself, `.{}` for none. A parameter after a `..T` one is never given (above): a variadic procedure can take its caller's place there, as Basic's `sprint` does (section 7.10), and a `Source_Code_Location` given one by one is one of its `..` arguments, not the place. So such a procedure always names its own caller, and can't be given another place to name: a program's own `..Any` procedure that takes a place, as `log` does (above), and spreads its `..` arguments into `sprint` can't pass its place on with them, so `sprint` sees the place of that call, a line of the program's procedure, not its caller's.
- It is written with its type, as every default is for now: `loc := #caller_location` is `a parameter needs its type, as in n: int = 0`. It converts to its parameter's type as any default does, so a parameter of another type is `a value of type 'Source_Code_Location' doesn't convert to 'int' implicitly`, but for `Any`, which would take a copy of any value (section 3.16): the place is made at the call as a `Source_Code_Location`, not put in an `Any`, so `loc: Any = #caller_location` is `'#caller_location' needs a parameter of type 'Source_Code_Location', not 'Any'`, at the `#`. A procedure that can't have default values (above) can't take one. A foreign or a `#c_call` procedure can: C receives the place as the C struct of its layout, by value, as any struct (section 7.6).
- A parameter's whole default value is the only place `#caller_location` may be (section 2.7).

```rig
#import "Basic";

trace :: (message: string, loc: Source_Code_Location = #caller_location) {
    print("{}:{}:{}: {}\n", loc.file, loc.line, loc.column, message);
}

// A procedure that takes a place too, and passes it on, names its own caller.
warn :: (message: string, loc: Source_Code_Location = #caller_location) {
    trace(message, loc);
}

main :: () {
    trace("starting");
    warn("almost done");
}
```

```text
example.rig:13:5: starting
example.rig:14:5: almost done
```

Anywhere but a default value it is refused:

```rig error
main :: () {
    x := #caller_location;
}
```

```text
example.rig:2:10: error: '#caller_location' can only be a parameter's default value, as in loc: Source_Code_Location = #caller_location
        x := #caller_location;
             ^
```

### 7.3 Results

A procedure returns zero, one or several results, given by `return` (section 6.10). A call used as a value gives the first result (section 5.10); all of them are received by a declaration or an assignment with as many names or targets (sections 6.2, 6.4). Results of any type are returned by value, structs and arrays included.

### 7.4 main and the program's exit

The program must have a procedure called `main` (`a procedure called 'main' is needed`), declared in the program's own scope, whatever its visibility (section 2.14): a module's `main` is an ordinary procedure, no program's start. The program's scope has one `main`: a `#scope_file` one meets every other file's `main` too, as no other `#scope_file` name does, so a second, in another file of the program, is `'main' is already declared at PATH:L:C`, at the later in load order. It must have a body (`'main' must have a body: it's where the program starts`), taking no parameters and returning nothing (`'main' must take no arguments and return nothing`). A build program is the exception: it builds other programs and is no executable itself, and it is a build program because it reaches the Compiler module and declares no procedure called `main` in its own files (section 7.9), so it is never told that one is needed, and `rig test`, which makes a `main` of its own, never tells a program that (section 7.14). The program's `main` can be called, but it is not a procedure value (section 3.15): `me := main;` is `'main' can't be a value: it's where the program starts`, since C calls it as a function taking `argc` and `argv` and returning an `int` (section 10.4), none of which its type says.

The program starts by calling `main`, once the C runtime has started. C passes `main` no context (section 7.10): before its first line `main` calls Preload's `__runtime_init`, which sets `default_context` up, then Preload's `__save_command_line`, which saves the command-line arguments (below), and its body runs with `default_context` as its `context`. A Rig call of `main` passes none either, and `main` runs with `default_context` again, whatever context its caller has; `__runtime_init` sets it up only the first time. When `main` returns, its deferred statements run (section 6.12), then the C runtime flushes its output streams and the program exits with status 0. A program ends with another status by calling the C library's `exit`, which runs no deferred statement:

```rig exit=3
exit :: (status: s32) #foreign libc;

main :: () { exit(3); }
```

A runtime error ends the program with status 101 (section 8.1).

**The command-line arguments.** C's `main` takes `argc` and `argv`, which the program's start-up code always passes, and so does Rig's `main`, as two hidden parameters its Rig signature doesn't say (section 10.4). Before its first line, right after `__runtime_init`, `main` calls Preload's `__save_command_line` with them, which saves them into Preload's global `__command_line_arguments`, a `[]string` (section 10.5), and Basic's `get_command_line_arguments()` gives that view: the program's name as it was started, C's `argv[0]`, first, then each argument, in order. So a program started with no arguments gets one string, and one started with no `argv[0]`, which Linux before 5.18 allowed, gets none, not even a name. On Windows, where the C runtime's `argv` is in the ANSI code page, they are UTF-8, the system's wide arguments converted (section 10.6); on Linux they are `argv`'s bytes as the system gives them, UTF-8 when the system's are, with no encoding assumed. Each string is followed by a zero byte its count doesn't include, so its `data` can go to C as a C string. The strings and the view's elements live for the whole run and are never freed, and a program may change them, as any global's. A Rig call of `main` passes 0 and null for the two, and a null `argv` keeps what was saved, so the arguments stay the program's. While compiling no startup runs, and a `#run` sees none (section 7.8).

```rig
#import "Basic";

main :: () {
    args := get_command_line_arguments();
    for args {
        if it_index == 0 { continue; }        // the program itself
        print_int(it_index);
        print_string(": ");
        print_line(it);
    }
}
```

Built as `greet` and run as `greet "Wörld" two`, it prints `1: Wörld` and `2: two`, on every system. Run with no arguments, as the test suite runs it, it prints nothing.

### 7.5 Global initialisation

Global variables hold their initial values when the program starts: the values are written into the program's file (section 4.3). No Rig code of the program runs before `main` when the program runs; only the initialisers of C it links do, as a function marked `__attribute__((constructor))` is (section 10.6). The first code `main` runs is Preload's set-up of the default context, `__runtime_init`, before its own first line (sections 7.4, 7.10): it sets the pointers a global's value can't hold, since a global's initial value can't be another global's address (section 4.3). Then, still before its first line, Preload's `__save_command_line` saves the command-line arguments into `__command_line_arguments`, whose written value is the empty view (section 7.4). Code of the program may have run while it was compiled (section 7.8), and a global's initial value may come from there, a `#run`'s value written into the file as any other is.

### 7.6 Foreign procedures

```rig
puts :: (s: *u8) -> s32 #foreign libc;

main :: () { puts("hi"); }
```

```text
hi
```

A procedure declared with `#foreign` and a library name in place of a body is implemented outside the program, in C. The library is `libc`, the platform's C runtime, which every program links (section 10.6): on Linux glibc's `libc` and `libm`, on Windows the Universal C Runtime, `ucrtbase.dll`, and `kernel32`; or one the program or a module declares with `#library`, `#system_library` or, on macOS, `#system_framework` (**Libraries**, below). The name doesn't choose where a C function comes from: the linker resolves the function's C name against everything on the link line, as it resolves any name, and a library's file, static or dynamic, and the object files and static libraries given to `rig build` with `--link` (section 10.1) are on the link line alike, so a foreign procedure declared `#foreign libc` is also linked to a function of any of them, when that file defines it. A `#run` can't call such a function, since the compiler's interpreter doesn't see those files (section 10.8). The procedure's name is the C function's name, unless a string after the library names the C function (below), and calls to it follow the platform's C calling convention (section 10.4).

A foreign procedure's parameters and result are numbers, enums, bools, pointers, `#c_call` procedure values (below), structs, unions and tagged unions, which C receives as these types:

| Rig | C |
|---|---|
| `s8`, `u8` | `signed char`, `unsigned char` |
| `s16`, `u16` | `short`, `unsigned short` |
| `s32`, `u32` | `int`, `unsigned int` |
| `s64` or `int`, `u64` | `int64_t`, `uint64_t` (`long long`, `unsigned long long`) |
| `float32`, `float64` | `float`, `double` |
| an enum, `enum s32 { ... }` | its integer type's C type, `int` here, as a C `enum` is passed (section 3.18) |
| `bool` | `_Bool` |
| `*T`, `*void` | a pointer, `void *` |
| a `#c_call` procedure type, `(*void, *void) -> s32 #c_call` | a pointer to a function, `int (*)(void *, void *)` |
| a struct, a union or a tagged union, `Vector2 :: struct { x: float32; y: float32; }` | the C struct or union of its layout (sections 3.9, 3.19, 3.20), by value, `struct Vector2 { float x, y; }` |

It returns at most one value (`a foreign procedure can return at most one value`). A struct, a union or a tagged union is passed to and returned from C by value, a generic struct's instance (section 3.23) too, as the platform's C compiler passes the C struct or union of its layout (section 10.4), so a C function that takes or returns a `struct Vector2` is declared with a `Vector2`. One of size 0, a struct with no fields or only empty structs, or a union with no members (sections 3.9, 3.19), is refused as a parameter or a result, on every platform, since C has no way to pass it: standard C has no empty struct, MSVC's C refuses one, and clang's for Windows makes it 4 bytes, where Rig's is 0. That is `a foreign procedure can't take 'Empty', a struct of size 0, which C has no way to pass`, `a foreign procedure can't return 'Empty', a struct of size 0, which C has no way to return` (`a union of size 0` for a union), at the type. A struct, a union or a tagged union that holds one among other fields, at any depth (a field of a field, a member, an array's elements, whatever their count), is refused too, on every platform: Rig's layout gives the empty one no room, but clang's C for Windows gives it 4 bytes, so the two layouts differ. That is `a foreign procedure can't take 'Holds': it holds 'Empty', a struct of size 0, which C has no way to pass` (`... can't return 'Holds': ..., which C has no way to return`; `it holds an anonymous union of size 0` for an anonymous member, which has no name). An array of no elements, `[0]T` of any other `T`, takes no room either, aligned as a `T`, as C's zero-length array does on both platforms, so a struct holding one among other fields passes; one holding only such arrays is of size 0, and refused. A pointer to either still passes, as any pointer does, but what it points at is laid out as Rig lays it out, which on Windows isn't how clang's C lays out the same struct. Its fields are C's of their layouts, whatever their types: a `string` field is C's `struct { int64_t count; uint8_t *data; }`, as for a pointer to the struct. An array, a view, a resizable array or a string is not passed to or returned from C itself: `a foreign procedure can't take a '[3]int'; pass its .data` (a view's and a resizable array's too), `a foreign procedure can't take a 'string'; pass its .data, which may not end with a zero, or a literal`, and `a foreign procedure can't return a '[2]int'` (and the same for a view, a resizable array or a string). A pointer to a struct is passed as a pointer to a C struct of the same layout (section 3.9), a pointer to a union as a pointer to a C union of the same layout (section 3.19), and a pointer to a tagged union as a pointer to the C struct of its tag and a union of its members (section 3.20). A C function that takes a variable number of arguments is declared with `..` (below).

C's `div` returns a `div_t`, `struct { int quot; int rem; }`, which Rig declares as the struct of the same layout:

```rig
Div :: struct { quot: s32; rem: s32; }

div :: (n: s32, d: s32) -> Div #foreign libc;
printf :: (format: *u8, ..) -> s32 #foreign libc;

main :: () {
    r := div(-17, 5);
    printf("%d %d\n", r.quot, r.rem);
}
```

```text
-3 -2
```

A pointer crosses as C's does, whatever it points at:

```rig
malloc :: (size: u64) -> *void #foreign libc;
free :: (p: *void) #foreign libc;
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    numbers : *int = malloc(10 * size_of(int));
    for 0..9 { (numbers + it).* = it * it; }
    if numbers[9] == 81 { puts("from the heap"); }
    free(numbers);
}
```

```text
from the heap
```

`malloc`'s `*void` converts to `*int` without a cast, and `free` takes the `*int` back as a `*void` (section 3.5).

An enum is passed and returned exactly as its integer type is, an `enum u8`'s value widened as a `u8`'s is (section 10.4). So a C `enum`, an `int` in C, is bound as an `enum s32` whose members have C's values:

```rig
Letter :: enum s32 { A :: 65; B; NEWLINE :: 10; }

putchar :: (c: Letter) -> Letter #foreign libc;

main :: () {
    putchar(.B);
    if putchar(.NEWLINE) == .NEWLINE { putchar(Letter.A); }
    putchar(.NEWLINE);
}
```

```text
B
A
```

**A C name of its own.** A string literal after the library is the C function's name, and the procedure's own name is its name in Rig: `c_free :: (p: *void) #foreign libc "free";` declares C's `free` as `c_free`. So a program can have a procedure of its own with a C function's name, and still call the C function:

```rig
c_free :: (p: *void) #foreign libc "free";
c_malloc :: (size: u64) -> *void #foreign libc "malloc";
puts :: (s: *u8) -> s32 #foreign libc;

Pool :: struct { blocks: int; }

free :: (pool: *Pool, p: *void) {
    c_free(p);
    pool.blocks -= 1;
}

main :: () {
    pool := Pool.{1};
    free(*pool, c_malloc(16));
    if pool.blocks == 0 { puts("freed"); }
}
```

```text
freed
```

The C name is used to link the procedure (on Windows a few of the C runtime's functions are linked under the Universal C Runtime's names for them, its time functions under their 64-bit names and `hypotf` as `_hypotf`, for `libc` procedures alone, section 10.6), and to find its C function at compile time (section 10.8). The Rig name is used for everything in Rig: calls, procedure values and messages (`'c_free' takes 1 argument, but 2 were given`). The C name is not declared in Rig, so it takes no Rig name: here `free` is the program's own. Two foreign procedures may name the same C function, `free :: (p: *void) #foreign libc;` beside `c_free`, and both call it, each as its own declaration says; that the declarations agree with the C function, and with each other, is the program's business, as it is in C. The name is a string literal of at least one byte, with no white space or zero byte; otherwise it is an error at the string: `a foreign procedure's C name can't be empty`, `'fr ee' can't be a C function's name: it has white space`, and `'fr\0ee' can't be a C function's name: it has a zero byte`, where the name is shown with its escapes as Rig writes them (and any other control byte as `\xHH`). Any other byte is the linker's business: a C name need not be a Rig name, nor ASCII. It may not be the name of a function the compiler defines itself, though: `main`, the program's entry point (section 7.4), is `'main' can't be a C function's name: it's where the program starts`, and a name starting with `__rig_`, the prefix of the procedures the compiler adds (section 10.5), is `'__rig_panic' can't be a C function's name: names starting with __rig_ are the compiler's own`. The second applies to a foreign procedure without a string too, whose own name is its C name, at that name: `__rig_panic :: () #foreign libc;`. So does the first, for a module's: a module's `main :: () #foreign libc;` is an ordinary procedure (section 7.4) whose C name is `main`, so it is `'main' can't be a C function's name: it's where the program starts`, at its name. The program's own foreign procedure named `main` is the program's `main`, which needs a body (section 7.4).

**Procedures C can call (`#c_call`).** A procedure declared with `#c_call` before its body is one that C can call, through a function pointer it was given (a callback). Its type is marked `#c_call` (section 3.15), and a foreign procedure's parameter of such a type takes it: so a Rig procedure is passed to C as C's function pointer, as `qsort` takes its comparison:

```rig
qsort :: (base: *void, count: u64, size: u64, compare: (a: *void, b: *void) -> s32 #c_call) #foreign libc;
printf :: (format: *u8, ..) -> s32 #foreign libc;

by_value :: (a: *void, b: *void) -> s32 #c_call {
    x := (cast(*int) a).*;
    y := (cast(*int) b).*;
    if x < y { return -1; }
    if x > y { return 1; }
    return 0;
}

main :: () {
    numbers := int.[42, 7, -3, 19, 0];
    qsort(numbers.data, numbers.count, size_of(int), by_value);
    for numbers { printf("%lld\n", it); }
}
```

```text
-3
0
7
19
42
```

A `#c_call` procedure's parameters and result follow the rules above for a foreign procedure's, so that C can pass and take them. A struct, a union or a tagged union crosses by value as C passes it; one of size 0 or holding one, and what a foreign procedure can't take or return, is refused as it is there: `a #c_call procedure can't take a '[3]int'; pass its .data`, `a #c_call procedure can't take a 'string'; pass its .data, which may not end with a zero, or a literal`, `a #c_call procedure can't return a '[]int'`, `a #c_call procedure can return at most one value`, `a #c_call procedure can't take 'Empty', a struct of size 0, which C has no way to pass`, and the same for a `#c_call` procedure type written anywhere. It takes no `..`, as only a foreign procedure does, and no `..T`, whose view C can't pass: `a #c_call procedure can't take '..int'`, at the `..`, for a `#c_call` procedure type too (section 7.2). A procedure type given to C, as a foreign procedure's parameter or result, or as a `#c_call` procedure's, must be `#c_call` too: `a foreign procedure can't take a '(int) -> int', which isn't #c_call; C can call a '(int) -> int #c_call'`. A variadic procedure type, which can't be `#c_call`, is not given to C at all: `a foreign procedure can't take a '(int, ..int) -> int': C can't pass the view a '..' parameter takes` (`a #c_call procedure can't take ...`, `... can't return ...`), at the type. A procedure without the mark doesn't convert to a `#c_call` type, nor the other way (section 3.15): passing one to `qsort` is `argument 4 of 'qsort' has type '(*void, *void) -> s32', which can't be converted to '(*void, *void) -> s32 #c_call'; mark 'compare' #c_call for C to call it`.

Rig calls a `#c_call` procedure as it calls any other, directly or through a value, and passes its structs as C would, both ways (section 10.4):

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

Vector2 :: struct { x: float32; y: float32; }

scale :: (v: Vector2, k: float32) -> Vector2 #c_call { return .{v.x * k, v.y * k}; }

main :: () {
    f : (Vector2, float32) -> Vector2 #c_call = scale;
    a := scale(.{1, 2}, 3);
    b := f(a, 0.5);
    printf("%g %g, %g %g\n", a.x, a.y, b.x, b.y);
}
```

```text
3 6, 1.5 3
```

A foreign procedure is C's already, so its value has a `#c_call` type (`puts` is a `(*u8) -> s32 #c_call`), and it takes no `#c_call` of its own: `a foreign procedure is C's already: it takes no '#c_call'`.

**No context.** Every other Rig procedure but `main` is given its caller's context, which C doesn't have to give, so a `#c_call` procedure takes none (sections 7.10, 10.4), and has none until it pushes one, as in Jai. Outside every `push_context` of its body (section 6.13), the body can't use `context`, call a procedure that takes the context (one with a body that isn't `#c_call`, directly or through a value of a type that isn't `#c_call`), or leave out a parameter whose default value needs a context: each is an error that says to push one (section 7.10). It pushes Preload's `default_context`, `push_context default_context { ... }`, or the context its caller gave C as user data beside the callback, as a C function that takes a callback often passes a `void *` back to it: `push_context (cast(*Context) data).* { ... }`. Inside the push, its body is as any other: it uses `context`, and calls Rig procedures, which are given the one pushed. Outside, it may call `#c_call` and foreign procedures, which take none, and take a procedure's value without calling it (`f := twice;`): `by_value` above, which calls nothing, needs no context at all. `main` marked `#c_call` is still `main`, which starts with `default_context` (section 7.4).

**Variadic foreign procedures.** A C function declared with `...`, such as `printf`, takes arguments beyond its named parameters. Its foreign procedure says so with `..` as the last element of its parameter list, after at least one parameter, as C requires one before its `...`:

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;
snprintf :: (buffer: *u8, size: u64, format: *u8, ..) -> s32 #foreign libc;

main :: () {
    count : s32 = 3;
    ratio : float32 = 0.75;
    small : u8 = 200;
    printf("%d items, %.2f full, %d, %lld\n", count, ratio, small, 1234567890123);

    name := "Excalibur, the sword";
    printf("[%.*s]\n", cast(s32) 9, name.data);

    buffer : [32]u8;
    written := snprintf(buffer.data, 32, "%s %.1f", "pi is", 3.14159);
    printf("%s (%d bytes)\n", buffer.data, written);
}
```

```text
3 items, 0.75 full, 200, 1234567890123
[Excalibur]
pi is 3.1 (9 bytes)
```

Only a foreign procedure may take C's `..`: on a procedure with a body it is `only a foreign procedure can take C's '..'; a Rig procedure takes more arguments as '..T', as in (values: ..int)`, the one message for the mistake: its calls' extra arguments, which no C function receives, are not reported. A foreign procedure, for its part, can't take a `..T` parameter, which passes a view (section 7.2): `a foreign procedure can't take '..int': C's other arguments are written '..' alone, as in (format: *u8, ..)`, at the `..`. A call passes C's other arguments one by one: a view can't be spread into them (`only the arguments of a '..' parameter can be spread, as in f(..values)`, section 5.10). A call passes at least one argument per named parameter (`'printf' takes at least 1 argument, but 0 were given`), each converted to its parameter's type as in any call (section 5.10). The arguments after them have no parameter, so each keeps its own type, which must be a number, an enum, a `bool` or a pointer (or a string literal, below). C receives each after its *default argument promotions*, which the caller applies:

| Rig | C receives |
|---|---|
| `s8`, `s16` | `int`, sign-extended |
| `u8`, `u16`, `bool` | `int`, zero-extended (a `bool` is 0 or 1) |
| `s32`, `u32` | `int`, `unsigned int` |
| `s64` or `int`, `u64` | `long long`, `unsigned long long` |
| `float32` | `double`, of the same value |
| `float64` | `double` |
| an enum | what its integer type is passed as: an `enum s8`'s -1 is an `int`'s -1, an `enum u8`'s 200 an `int`'s 200 |
| `*T`, `*void` | a pointer |

So `%d` prints an `s8`, `u8`, `s16`, `u16`, `bool` or `s32`, `%u` a `u32`, `%lld` an `int` or `s64`, `%llu` a `u64`, and `%f` either float type. What the format says must match what is passed, as in C: the compiler does not read the format, and a mismatch is undefined behaviour in C.

An argument with no type of its own takes Rig's default type (section 3.12), except an untyped float and `null`:

- an untyped integer is an `int`, a `long long` to C: `printf("%lld", 5)`, not `%d`, which reads a C `int`; pass `cast(s32) 5` for `%d`;
- an untyped float is a `float64`, C's `double`, not rounded to a `float32` first: `printf("%.10f", 0.1)` prints `0.1000000000`;
- `null` is a `*void`, C's `NULL`.

A string literal is passed as its bytes' address, a C string ending with a zero, as where it converts to a `*u8` (section 3.13): `printf("%s", "hi")`. So is a string that is constant data holding one, a string constant or a string field or element of constant data (section 3.8), as its literal's bytes' address: `printf("%s", NAME)`. Rig passes no aggregate through `...`, though C could take a struct there as it takes a fixed one: a struct, a union, a tagged union, an array, a view, a resizable array or any other string is refused, with what to pass instead: `argument 2 of 'printf' has type 'Vec2', which C's '...' can't take; pass a pointer to it`, `argument 2 of 'printf' has type '[32]u8', which C's '...' can't take; pass its .data` (a view's and a resizable array's too), and `argument 2 of 'printf' has type 'string', which C's '...' can't take; pass its .data, which may not end with a zero, or a literal`. A compound literal without its type (section 5.17) is refused the same way, rather than asked for its type: `argument 2 of 'printf' is a struct literal, which C's '...' can't take; pass a pointer to a variable that holds it`, and for `.[...]`, `argument 2 of 'printf' is an array literal, which C's '...' can't take; pass the .data of a variable that holds it`. Since a string's bytes need not end with a zero, `%s` may read past them; `%.*s` takes the count first, as a C `int`: `printf("%.*s", cast(s32) s.count, s.data)`.

A call of a variadic foreign procedure follows the platform's convention for C's variadic functions (section 10.4). On Windows, the Universal C Runtime exports no `printf` or the rest of its family: a program links them from Rig's runtime, `rig_runtime.lib` (section 10.6).

**Default values.** A foreign procedure's parameters may have default values (section 7.2), and so may a `#c_call` procedure's: `strtoll :: (s: *u8, end: **u8 = null, base: s32 = 10) -> s64 #foreign libc;` is called as `strtoll("42")`. A default is the Rig caller's: a Rig call that leaves parameters out passes their defaults, so C sees a full call, and C's own calls of a `#c_call` procedure, through the function pointer it was given, pass every argument, as the procedure's C type says. A variadic foreign procedure, which takes C's `..`, can't have default values, for now: `a procedure that takes C's '..' can't have default values, for now`, at the first default's `=`.

**Libraries.** A C library the program calls into, other than `libc`, is declared at the top level, by a name and its `::` (section 2.7), in one of four forms:

```ebnf
LibraryDecl    = identifier "::" ( "#library" [ "," identifier ] | "#system_library" | "#system_framework" ) string_lit ";" .
```

- `raylib :: #library "lib/raylib";` is a library of the program's or the module's own, at `PATH`, written with no extension and no `lib` prefix. `PATH` is relative to the directory of the declaring file, as a `#load`'s path is (section 2.13), unless it is absolute. Its files are `PATH.lib`, a static library, or `PATH.dll` on Windows, and the same path with `lib` before its last name, `lib/libraylib.a` or `lib/libraylib.so`, on Linux, or `lib/libraylib.a` or `lib/libraylib.dylib` on macOS. On Windows a `PATH.lib` that is a DLL's import library, as Visual Studio and `lld-link` write one beside a DLL, is no static library: the library is then its `PATH.dll` (section 10.6). It is linked statically when it has a static file, else dynamically;
- `fast :: #library,dynamic "lib/fast";` is the same, linked only through its dynamic file, `lib/fast.dll` or `lib/libfast.so`;
- `opengl :: #system_library "opengl32";` is a library of the system, found by its name where the system keeps its libraries, `NAME.dll` on Windows, `libNAME.so` on Linux and `libNAME.tbd` in the SDK on macOS, and always linked dynamically;
- `cocoa :: #system_framework "Cocoa";` is a framework of macOS, the form most of its libraries but the C ones take, found by its name in the SDK, and always linked dynamically. Only macOS has frameworks, so building for another system it is `#system_framework declares a framework of macOS; put it in an #if OS == .MACOS`, at the name, and nothing more is said of it.

A system library's file is, on Windows, `NAME.dll` in Windows' own system directory, the one `GetSystemDirectoryW` gives (`C:\Windows\System32`). On Linux it is in the first of the directories glibc is looked for in (section 10.6), `/usr/lib/x86_64-linux-gnu`, `/usr/lib64`, `/usr/lib`, `/lib/x86_64-linux-gnu` and `/lib64`, that holds `libNAME.so`, or else a `libNAME.so.N`, `N` being one or more digits and nothing more, the highest by number when there are several. That is the name `ldconfig` gives the library, which a system has without the library's development package (which adds `libNAME.so`): `GL`'s is then `libGL.so.1`, never `libGL.so.1.7.0`. A `libNAME.so` that isn't an ELF file, a linker script as glibc's `libm.so` is, is linked as it is, since the linker reads the script, but the system can't load it, so a `#run` (section 10.8) loads the highest `libNAME.so.N` in its directory in its place. A `libNAME.so` that can't be read is no script: a `#run` tries it, and gets the system's reason. On macOS it is the SDK's stub of the library, `SDK/usr/lib/libNAME.tbd`, `SDK` being the SDK `xcrun` names (section 10.6): a Mac keeps the libraries themselves in its shared cache, not as files, and the SDK describes each with a stub the linker reads. One not there is said as `there's no system library 'NAME' (looked for libNAME.tbd in SDK/usr/lib)`. A framework's is a stub of the SDK too, `SDK/System/Library/Frameworks/NAME.framework/NAME.tbd`, and the program is linked by it as clang links it for `-framework NAME`; one not there is `there's no system framework 'NAME' (looked for SDK/System/Library/Frameworks/NAME.framework/NAME.tbd)`.

`rig build` looks for these files once the program has checked (section 10.6). `rig check` needs none, but for the dynamic file of a library a `#run` calls into, which a `#run` loads in any command (**`#run`**, below). The string is checked with the program, before any `#run` runs (section 7.8): a path can't be empty, `a library's path can't be empty` (`a system library's name can't be empty`, `a framework's name can't be empty`), nor hold a zero byte (`\0`), since the system's paths and names end at one, `a library's path can't contain a zero byte` (`a system library's name can't contain a zero byte`, `a framework's name can't contain a zero byte`), and a system library's or framework's name, which is a name and not a path, holds no `/` or `\`, `'GL/x' can't be a system library's name: it has a slash` (`'Core/Video' can't be a framework's name: it has a slash`), where the name is shown with its escapes as Rig writes them (and any other control byte as `\xHH`), each at the string, a string with a zero byte saying only that. Any other path is taken, an absolute one too. Nor can a library be called `libc`, the C runtime's name: `'libc' is the C library's name; a library needs another`, at the name.

A library is declared as any top-level name is (section 4.6): in its file's scope, the program's or its module's, where a second declaration of its name is `'raylib' is already declared at PATH:L:C`, and `#scope_module`, `#scope_file` and `#scope_export` apply (section 2.14). A module's library is public unless a scope directive says otherwise, so a program that imports the module plainly, `#import "raylib";`, may name it after `#foreign` too. `#foreign` takes a plain name, so a library reached only through a named import, `R :: #import "raylib";`, can't be named there, for now: `#foreign raylib` is `'raylib' isn't a library; ...`, and `R.raylib` anywhere is `'R.raylib' is a library; #foreign names a module's library only through a plain #import, as in InitWindow :: () #foreign raylib;`. It may be declared in a top-level `#if`'s branch (section 4.9), where a program declares a system library for each system:

```rig fragment
#if OS == .WINDOWS {
    gl :: #system_library "opengl32";
} else {
    gl :: #system_library "GL";
}

glFlush :: () #foreign gl;
```

`#foreign NAME` looks `NAME` up from the procedure's file as a value's name is looked up there (section 4.7), unless it is `libc`, which is never looked up: it is always the C runtime, even where the program calls something else `libc`. A name that names no library there, nothing or anything else, is `'kernel' isn't a library; declare one with #library, #system_library or, on macOS, #system_framework`, at the name. A library's name is named only after `#foreign`: it is no value and no type, and anywhere else it is `'raylib' is a library; it's named only after #foreign, as in InitWindow :: () #foreign raylib;`. A library is never part of the program's data, nor of its debug information.

A module that wraps a C library declares the library beside the procedures that call into it, and its directory holds the library's files, `modules/raylib/lib/raylib.lib` here:

```rig file=modules/raylib/module.rig
raylib :: #library "lib/raylib";

InitWindow :: (width: s32, height: s32, title: *u8) #foreign raylib;
CloseWindow :: () #foreign raylib;
```

```rig fragment
#import "raylib";

open_and_close :: () {
    InitWindow(800, 450, "hello");
    CloseWindow();
}
```

A module's foreign procedures, and the structs, unions, enums and constants they take, may be written by `rig bindings` from the library's C header (section 10.10), into a file the module `#load`s beside its library's declaration, `thing :: #library "lib/thing";` then `#load "thing.rig";`, or, when they differ between systems, as raylib 6.2's do, into one for each system, which the module loads by the system it is built for (section 10.10). What it writes is ordinary Rig, called as any foreign procedure is.

**Static or dynamic.** `rig build` finds every library the program declares in the files it read, in the branches of its `#if`s taken, whether its procedures are called or not, once the program has checked and before its top-level `#run`s run. One whose files aren't found is an error at its string, which names what was looked for, `there's no library 'lib/raylib' (looked for lib/raylib.lib and lib/raylib.dll)` (`lib/libraylib.a and lib/libraylib.so` on Linux); `there's no dynamic library 'lib/fast' (looked for lib/fast.dll); #library,dynamic links only a dynamic one`; on Windows `there's no library 'lib/raylib': lib/raylib.lib is an import library, and lib/raylib.dll isn't there`; and for a system library `there's no system library 'opengl33' (looked for C:\WINDOWS\system32\opengl33.dll)`, or on Linux `there's no system library 'GLX' (looked for libGLX.so and libGLX.so.N in /usr/lib/x86_64-linux-gnu, /usr/lib64, /usr/lib, /lib/x86_64-linux-gnu and /lib64)`. On Linux a `#library`'s `libBASE.so` must itself be a shared library, an ELF file: one that isn't, a linker script such as a development package may install, is no dynamic file, since linked from a copy of its own the script's relative paths aren't found, and copied next to the program it is the script that the loader is given. Without a static file the library then isn't found, `there's no library 'lib/greet': lib/libgreet.so isn't an ELF shared library, and lib/libgreet.a isn't there`, and as `#library,dynamic` it is `there's no dynamic library 'lib/fast': lib/libfast.so isn't an ELF shared library; #library,dynamic links only a dynamic one`. A `libBASE.so` that can't be read isn't taken for one that isn't ELF, since what it is can't be known: it is the dynamic file, and linking it dynamically then fails with the system's reason, `rig: error: cannot copy 'A' to 'B': MESSAGE` (section 10.1), as a `#run` that loads it does (below). The paths are as messages name the declaring file's (section 9.1): relative for a file named relatively, absolute for a module's, `PATH` joined as a `#load`'s path is there, so on Windows a module's `#library "lib/foo";` is `...\modules\foo\lib\foo`, `\` throughout. A library links statically when it has a static file, and dynamically when it has only a dynamic one; `#library,dynamic` and a system library always link dynamically, and `rig build --dynamic NAME` asks for a library to link dynamically, `--dynamic all` for every one that has a dynamic file (section 10.1), and a workspace's build options do the same with `dynamic` (section 7.9). A dynamic library that isn't the system's is copied next to the program, where the program finds it when it runs (section 10.6). Two more errors at the string are its dynamic file's, said once the libraries are chosen, for each library they hold for: on Windows a DLL whose name isn't ASCII, a system library's too, `lib/ärger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII names only`, since the system reads the names of the DLLs a program needs in its ANSI code page, not as UTF-8, and wouldn't find it; and on Linux a `.so` whose SONAME, the name the program needs it by and its copy's, isn't a file's name, being empty, `.` or `..`, or holding a `/`, which the loader takes for a path from wherever the program runs: `lib/libgreet.so has the SONAME '../escaped.so', which isn't a file's name`.

**Order and system needs.** The libraries are linked in the order they are declared, file by file in load order (section 2.13), after the program's object file and the files given to `rig build` with `--link`, and before the C runtime. A static library's code becomes the program's, so the libraries its C calls into are the program's to link: the module that declares it declares them too, a system library with `#system_library`, for each system in a top-level `#if`'s branch when they differ. A module whose static `lib/helper` calls zlib's `crc32` on Linux and shlwapi's `PathFindExtensionA` on Windows:

```rig fragment
helper :: #library "lib/helper";

#if OS == .WINDOWS {
    shlwapi :: #system_library "shlwapi";
} else {
    zlib :: #system_library "z";
}

helper_answer :: () -> s32 #foreign helper;
```

**`#run`.** Code run while compiling (section 7.8) calls a library's procedures too, in any command, `rig check` included, and so does the test mode that interprets a program (section 10.8). The interpreter can't use a static file, so a library's procedure is looked for only in its library's dynamic file, `PATH.dll` or `DIR/libBASE.so` for `#library`, the system's file for `#system_library` and `#system_framework`, found as `rig build` finds it (and on Linux a system library's, when its file doesn't export it, in glibc, as the program's linker finds it, section 10.8), whether the program links the library statically or dynamically: `--dynamic` makes no difference at compile time. The file is loaded the first time a `#run` needs one of its functions, to call it or take its value, by its absolute path, once for the whole compilation, and stays loaded (section 10.8). A call that can't be made is a runtime error at the call, or where the procedure's value is taken, as `'NAME' isn't in the C library at compile time` is (section 10.8), naming the C function: a library with no dynamic file, also one with no file at all, is `#run can't call 'InitWindow': raylib has no dynamic library here (looked for lib/raylib.dll)`; a file the system can't load is `#run can't call 'InitWindow': raylib's dynamic library lib/raylib.dll can't be loaded: REASON`, with the system's reason (a Linux `#library`'s `libBASE.so` that isn't an ELF file, above, is tried, and gives the loader's), or, for a Linux system library's `libNAME.so` that isn't an ELF file and has no `libNAME.so.N` beside it, `#run can't call 'f': foo's dynamic library /usr/lib/x86_64-linux-gnu/libfoo.so can't be loaded: it isn't an ELF file, and there's no libfoo.so.N beside it`; and a function the file doesn't export is `'InitWindow' isn't in raylib's dynamic library lib/raylib.dll`. The path is as the library's other messages name it (above), a system library's file absolute. So a module that ships its library's dynamic file beside its static one lets a `#run` call it, and a constant's `#run` that calls a library needs that file even for `rig check`.

### 7.7 Turning off bounds checks

`#no_abc` between a procedure's signature and its body turns off the bounds checks of indexing (section 8.5) in that procedure, and those of the resizable arrays' built-in procedures it calls (section 3.17). `rig build --no-bounds-checks` turns them off in the whole program (section 10.1), and a build program's `bounds_checks = false` in a workspace's whole program (section 7.9). Nothing else is turned off: null checks stay, and so do the compile-time check of a constant index into an array, `array_resize`'s check of its count, and the built-in procedures' checks of what an array says of itself, its count below 0 and past `allocated` (section 3.17). With bounds checks off, an index outside its sequence is a memory error that no check catches.

A parameter's default value is written in its procedure's declaration, though each call that leaves it out works it out (section 7.2), so its bounds checks are that procedure's: `#no_abc` on the procedure that declares the default turns them off, wherever it is called from, and a caller's `#no_abc` doesn't.

```rig
sum :: (values: []int) -> int #no_abc {
    total := 0;
    for i: 0..values.count - 1 { total += values[i]; }
    return total;
}

main :: () {}
```

### 7.8 Running code while compiling

```ebnf
RunDecl = "#run" ( Block | Expression ";" ) .
Unary   = ( "-" | "~" | "!" | "*" | "#run" ) Unary | Cast | Postfix .
```

`#run` runs code of the program while the program is being compiled, on the compiler's interpreter (section 10.8), and puts what that code gives into the program as if it had been written there. It has two forms.

**As an expression,** `#run e` is a prefix operator, binding as `-` and `!` do (section 5.2): `#run f() + 1` is `(#run f()) + 1`, which runs `f()` and adds 1 to what it gives, and `#run (f() + 1)` runs both. It may be written wherever a value may: a constant's value, a global's, a local's, an argument, an operand, an array's count (`[#run f()]int`). Its operand is any expression, and a call is its first result, as anywhere (section 5.10): a call that returns nothing is no value, so `x := #run setup();`, for a `setup` with no results, is `'setup' returns nothing, so it has no value`. The `#run`'s value is its operand's, worked out while compiling, and its type is the operand's, an untyped constant taking its default type (section 3.12): `#run 5` is an `int`, and `LIMIT :: #run triangle(4);`, for a `triangle` that returns an `int`, is a typed `int` constant (section 4.2), not an untyped one. An operand that is a constant already runs nothing: the `#run` is that constant. The block form is the top level's alone: `x := #run { ... };` is `expected an expression, found '{'`.

**At the top level,** `#run e;` and `#run { ... }` are declarations of their own, which declare no name (section 4.6). They run for their effect, and what they give is thrown away. `#run e;` runs the whole expression up to its `;`, so `#run f() + 1;` runs the sum, and the expression may be a call that returns nothing. `#run { ... }` runs its block as the body of a procedure named `#run` with no parameters and no results: its statements run in order, and `return;` ends it. A `defer` in it works as in any body, `return;` running the deferred statements as any `return` does (section 6.12). The code any `#run` runs, of either form, runs its deferred statements as the compiled program would.

**In a body,** `#run` is an expression only. A statement `#run f();` is `#run in a body must be a value, as in x := #run f();`, at the `#run`: code run for its effect alone is a top-level `#run`. A `#run` in a body runs before any call of the procedure it is in, so its operand can't use what exists only while that procedure runs: a local variable, a parameter, a loop's iterator or its index, or a field a `using` parameter's body names (section 3.21). Each is `#run can't use 'x': it's a local, which doesn't exist while compiling`, at the name (`it's a parameter`, `it's the loop's iterator`, `it's the loop's index` or `it's a field of the parameter 'e'` for the others). A local constant is known while compiling, and may be used. In a generic procedure (section 7.11) a `#run` is its instance's: each instance runs its own, once, where that instance's body is checked, and sees its type and constant parameters, so `#run type_info(T).tag` is each instance's own type's tag, and `#if #run ...` picks a branch per instance. So is a `#run` in a generic struct's field, an array's count (section 3.23): each instance runs its own, once, where that instance is laid out, and sees its parameters, so `Buf :: struct (N: int) { data: [#run round_up(N)]u8; }` makes each `Buf(N)` as big as its `N` rounded.

```rig
printf :: (format: *u8, ..) -> s32 #foreign libc;

is_prime :: (n: int) -> bool {
    for d: 2..n - 1 {
        if n % d == 0 { return false; }
    }
    return true;
}

// The first six primes, found while compiling.
primes :: () -> [6]int {
    found : [6]int;
    count := 0;
    n := 2;
    while count < found.count {
        if is_prime(n) {
            found[count] = n;
            count += 1;
        }
        n += 1;
    }
    return found;
}

triangle :: (n: int) -> int {
    total := 0;
    for 1..n { total += it; }
    return total;
}

PRIMES :: #run primes();
LIMIT :: #run triangle(4);

main :: () {
    grid : [LIMIT]int;
    for PRIMES { printf("%lld ", it); }
    printf("and %lld cells\n", grid.count);
}
```

```text
2 3 5 7 11 13 and 10 cells
```

`PRIMES` is an array constant whose elements were worked out while compiling, as if `int.[2, 3, 5, 7, 11, 13]` had been written, and `LIMIT` an `int` constant, 10, which sizes `grid`. The program itself calls neither `primes` nor `triangle`.

**C.** A `#run`'s code calls C as the compiled program does (section 10.8): a foreign procedure, directly or through its value, that takes or returns a struct, a union or a tagged union is called with it by value, as the platform's C compiler passes it (section 7.6). So `Q :: #run div(17, 5);`, for C's `div` declared as `div :: (numerator: s32, denominator: s32) -> Div #foreign libc;` with `Div :: struct { quot: s32; rem: s32; }`, is the `Div` `.{3, 2}`. A library's procedure is called through its library's dynamic file, so one whose library has only a static file can't be called (section 7.6), nor can a function that only a file given with `--link` has. C can't call Rig while compiling, though: a Rig procedure handed to C is refused, and C that calls one it got some other way fails the run (section 10.8).

**When it runs.**

- An expression's `#run` runs when the checker first needs its value: a constant's or a global's when that declaration is worked out (section 4.8), one in a body when the body is checked. Each `#run` runs once, however often the code around it would run: one in a loop's body, or in a procedure called many times, runs once while compiling, and the program has its value every time. Every body is checked, so a `#run` in a procedure the program never calls runs too; one in an `#if`'s branch not taken never runs (section 4.9).
- Before it runs, everything it reaches is checked: the procedures its operand calls or takes as values (a foreign one's library's declaration with it, section 7.6), the procedures those reach in turn, every default value of a procedure reached and what it calls, even when every call gives that argument (section 7.2), the constants and globals they name, and the structs of the values they use, whether or not the code would get to them when it runs. When any of that has errors, they are reported where they are, and the `#run` doesn't run. It says nothing more, and neither does what needs its value (an array's count, a constant made from it, an operator on it), so one mistake gives one message.
- A `#run` whose value is needed while it is being worked out is a cycle (section 4.8): `M :: #run k();`, where `k` returns `M`, is `'M' is defined in terms of itself`, at `M`. So is a body a `#run` needs while that body is being checked, as `x := #run f();` in `f`'s own body: `'f' is defined in terms of itself`, at the `#run`.
- A type the code describes, by `type_info` or by converting a value to `Any` (section 3.16), needs every struct its description reaches laid out first, behind pointers, in views and in procedure types too, and as a generic struct's arguments, since the description holds their sizes and offsets. So a `#run` in one of struct `S`'s own array counts that describes `S`, `*S` or any type reaching `S` (`[#run one(type_info(*S))]u8`, or `[#run one(cast(*S) null)]u8` for a `one` that takes an `Any`) is `'S' is defined in terms of itself`, at `S`, as one that reaches `S` by value is.
- `main`, where the program starts (section 7.4), is never run while compiling: a call of `main` anywhere in what a `#run` reaches is `main is where the program starts; #run can't call it`, at the `#run`. A `#run` in `main`'s body is fine.
- The top-level `#run`s run in `rig build` only, once the whole program has checked with no errors, so after every expression's `#run`. They run file by file in load order (section 2.13), and in source order within a file: a loaded file's `#run`s run after every one of the file whose `#load` of it is met first, not at that `#load`. That is the load order with only the taken branches of the top-level `#if`s written, a taken branch's `#run`s running in the `#if`'s place, and a branch not taken's never (section 4.9). `rig check` checks them as `rig build` does, what they reach and `main` included, but never runs them (section 10.1). A top-level `#run` that fails doesn't stop the ones after it, and every diagnostic is printed after the last of them. A build program's top-level `#run`s make the workspaces it builds, and come before them: the workspaces are built once the last `#run` has run, and none is when one of them failed (section 7.9).

**One world.** Every `#run` of a compilation runs in one compile-time world: one interpreter, holding one copy of the program's globals, Preload's among them (section 2.14), which start from their written values (section 4.3) and which every `#run` shares. So one `#run` can set up what a later one reads. The C locale a `#run` sets with `setlocale` lasts the same way (section 10.8). A generic's `#modify` block runs in the same world (section 7.12), sharing its globals: what a block leaves there, later blocks and `#run`s see, and its time is the `#run`s' time in `rig build`'s report (section 10.1). The program's own globals are untouched: the program starts with their written values, whatever the `#run`s did to theirs, and in the `"C"` locale.

**The context.** Every `#run`'s code, an expression's and a top-level one's, starts with the compile-time world's `default_context` as its `context` (section 7.10), not with the context of the procedure the `#run` is written in, which doesn't exist while compiling, as its locals don't: `context` in a `#run`'s operand is the run's own, and so is the context a default value its calls leave out reads (`G :: #run f(context);` and `x := #run make();`, for a `make` whose allocator defaults to `context.allocator`, are fine in any body or at the top level). Each run calls Preload's `__runtime_init` first, which sets the world's `default_context` up the first time only, so every run shares it: its allocator, the heap, and its temporary storage, which nothing resets but the runs' own code. A `#run` in a `#c_call` procedure's body needs no push, since its code has a context of its own (section 7.6).

**The command line.** No startup runs while compiling: a run's procedure calls `__runtime_init` but not `__save_command_line`, so the compile-time world's `__command_line_arguments` is its written value, the empty view, unless a run's own code saves some by hand, and `get_command_line_arguments()` gives no string, not even a name (section 7.4). The compiler's own arguments aren't the program's, and a `rig check` an editor runs doesn't depend on them. A build program's `#run`s see none either; passing arguments to one is left for later.

**Type information.** The compile-time world has descriptions of its own (section 3.16), made in the interpreter's memory, laid out as the program's, the first time a `#run`'s code needs each, and once per type for every `#run` of the compilation: two `#run`s that describe one type get the same address, so one may keep a description in a global for a later one to compare. So code that reads type information, or takes an `Any`, runs in a `#run` as it runs compiled, a struct declared after the `#run` included. A description's address is the compiler's, and can't be baked into the program (below).

**Results.** The value of an expression's `#run` is baked into the program: made into the value it would be if it had been written in the source, which the program has as it has a constant's (section 4.2). It may be:

- a number or a `bool`;
- an enum's value, baked as its integer type's and a constant of the enum, as its members are (section 3.18), whether or not a member has it;
- a procedure value, which is the procedure it names, a foreign one included, or `null`;
- a pointer that is `null`;
- a string, an array or a struct of these, nested to any depth, and a view of any of them;
- a union (section 3.19), an anonymous one too, of any members, baked as its bytes: all of them, as they are when the `#run` ends, whichever member wrote them last. Its members are not baked one by one, since they all lie over the same bytes: so a pointer, a string, a view, a resizable array or a procedure value among its members is not refused, nor followed, nor copied. An address in a union's bytes is the compiler's, which means nothing at run time: reading it through such a member is the program's business, as reading a member other than the last written is.
- a tagged union (section 3.20), baked as its tag and the value of the member the tag names, if that member holds one: the tag says which member's bytes are live, so they are baked as that member's value is, anywhere else, unlike a union's. A string or a view member is copied, and a pointer that isn't `null` is refused (below).

Strings and views are baked deeply: the bytes or elements they point at are copied as they are when the `#run` ends, wherever they lived while compiling (in a global, in memory `malloc` gave, on the interpreter's stack), and the baked string or view points at the copy. That includes a local or a temporary of the `#run`'s code: nothing runs between the end of the `#run` and the baking, so that memory still holds what the code left there, though the procedure it belonged to has returned. A call the code made after that procedure returned may have written over it, as it may over any returned procedure's locals (section 5.17): then what that call wrote is what's copied. A later `#run` that changes the memory leaves the copy as it was. A view or a string with elements to copy whose data, not `null`, isn't memory the compiler may read, as a dangling pointer, or whose count runs past the memory it points into, is a memory error that no check catches (section 8.6): one counting 0, or a view whose elements take no bytes, reads none. Some results can't be baked, each said at the `#run`, which then has no value:

- Any other pointer, the result itself or one inside it (but in a union's bytes, above), points into the compiler's own memory, which the program won't have: `#run's result holds a pointer, which can't be baked, for now`. That includes a `*u8` pointing at a string's bytes, a procedure value that names no procedure of the program (one made from an integer), a type's description's address, `type_info(T)`, and an `Any`, which holds two addresses (section 3.16). A table of C strings can hold `string`s instead, or be a constant written as a literal (section 4.2).
- A resizable array (section 3.17), the result itself or one inside it (but in a union's bytes, above), empty or not, would grow from memory and an allocator of the compile-time world's: `#run's result holds a resizable array, which can't be baked, for now`. A view of its elements is baked as any view is.
- A view or a string whose count is below zero has no elements to copy: `#run failed: its result holds a view with a negative count` (`a string with a negative count` for a string).
- A view or a string whose data is `null` though its count is above zero, as a zeroed one's is once only its count is set, has no elements to copy either: `#run failed: its result holds a view with a count but no data` (`a string with a count but no data` for a string). A view whose elements take no bytes, an empty struct's or a `[0]T`'s, reads none, and is baked whatever its data, as one counting 0 is.
- A tagged union whose tag no member has, as C may write one, says nothing of which member's bytes to bake: `#run failed: its result holds a tagged union whose tag names no member`.
- A view is baked as the array of its elements, `[N]T` for a count of `N`: one whose elements would make that array larger than any type may be (section 3.11) is `'[N]T' is too big`, as `'[1152921504606846976]int' is too big` for a `[]int` counting 2^60.

A baked value is a constant, or constant data, as a written one is (section 5.9). A number, an enum's value or a `bool` folds, and so does a part of a string, a struct or an array that is one (a field, an element at a constant index, a string's byte or count), but not a baked union's member, which is read from its bytes at run time, whichever it is (section 3.19), nor a tagged union's, read only in a switch (section 3.20); an integer sizes arrays, and a body's `#if` may decide on any of these (a top-level `#if` can't run code, section 4.9). A procedure value stands for its procedure, as a constant naming it does. A string, at any depth, converts to `*u8` and passes C's `...` as a string literal does (sections 3.8, 7.6). A view's parts don't fold: its count and its elements are read at run time, as any view's are. A constant may hold a baked view, which a written constant can't (section 4.2).

**Where baked data lives.** A `#run`'s value used in a constant, a local's value or anywhere else in a body is read-only data, as constant data is (section 4.2), the bytes of its strings and the elements of its views included: writing them, through the view or a pointer, is a memory error that no check catches (section 8.6). A `#run`'s value used as a global's, directly or through a constant holding it, is the global's own copy, writable, the bytes of its strings and the elements of its views included, each copied into data of the global's own (section 4.3). So after `numbers : []int = #run make();` and `text := #run name();`, the program may write `numbers[0] = 10;` and `text[0] = 82;`.

**Failures.** A `#run` whose code fails while compiling is an error at the `#run`: a runtime check that fails (section 8.1), or anything else the interpreter stops at (section 10.8), such as the stack running out, a C function it can't find, a library's function it can't call (section 7.6), or a Rig procedure handed to C. The message is `#run failed: runtime error: MESSAGE`, MESSAGE being the interpreter's (`index 10 is out of bounds (count 10)`, `stack overflow`, `'NAME' isn't in the C library at compile time`, `#run can't call 'InitWindow': raylib has no dynamic library here (looked for lib/raylib.dll)`). A failed `assert` of Basic's, and any call of Preload's `__runtime_error` (section 8.1), is one of these failures, `#run failed: runtime error: assertion failed` for an `assert`, followed by `: ` and the message when it isn't empty, its innermost call the procedure that called `__runtime_error` (`in Basic::assert (...)`, a module's procedure being named in its module's namespace, section 10.8), at that call's name. After the source line and the caret come the calls that led there, innermost first, one per line, indented by four spaces: `in NAME (PATH:LINE:COL)`, each the procedure and the position the interpreter gives for it (section 10.8). The last is the `#run` itself, `in #run (PATH:LINE:COL)`: at the `#run`, or for a top-level `#run { ... }`, at the place in its block where it failed or made the call that did, as a procedure's frame is. An operation that fails in a default value that a call leaves out (section 7.2), a runtime check or a `#compiler` procedure's call (section 7.9), is in the caller's frame, since the default's code is the caller's, but that frame is at the operation, in the file that declares the default: for a `use` whose call leaves out a default that divides by zero, the innermost frame is `in use (PATH:LINE:COL)`, the default's file and its `/`. A call the default makes is at the statement holding the call that leaves the default out, as the rest of the default's code is (section 10.7). A run that fails before its first call is made has no calls to show, not even the `#run`: the message, its line and its caret are all. That happens when a global it reaches holds a C function found nowhere, or when its first frame is larger than the stack (section 10.8). Of more than 21 calls, as a recursion that never ends makes, only the 10 innermost and the 10 outermost are shown, with `    ... N more calls` between them. An instance of a generic procedure is a procedure of its own, so its frame names it as the instance, `in at(T = int) (PATH:LINE:COL)` (section 7.11), and a `#run` that fails in an instance's body is followed, after its frames, by the instance's chain, `    in 'limit' with T = Big, called at PATH:LINE:COL`, as any error inside an instance is. A `#run` that fails has no value, and what needs it says nothing more.

```rig error
squares :: (n: int) -> [4]int {
    table : [4]int;
    for 0..n - 1 { table[it] = it * it; }
    return table;
}

make :: () -> [4]int { return squares(5); }

SQUARES :: #run make();

main :: () {}
```

```text
example.rig:9:12: error: #run failed: runtime error: index 4 is out of bounds (count 4)
    SQUARES :: #run make();
               ^
    in squares (example.rig:3:25)
    in make (example.rig:7:24)
    in #run (example.rig:9:12)
```

Bounds checks are always made while compiling: `rig build --no-bounds-checks` (section 10.1) leaves them out of the program only. `#no_abc` is part of a procedure's meaning, and turns them off in it while compiling too (section 7.7).

**Ending the compiler.** C's `exit`, called by a `#run`'s code, or by a library's C it calls (section 10.8), ends the compiler there, with the status it gives, after printing the diagnostics found so far, sorted as always (section 9.1): nothing more is checked, run or built, and no deferred statement of the code it ends runs (section 6.12).

**Output.** What a `#run`'s code prints goes to the compiler's own standard output and error, in order with what the compiler prints, and with what the C libraries the code calls print, on Windows those that write through `ucrtbase.dll` (section 10.8). Types can depend on an expression's `#run` (`[LIMIT]int`), so `rig check` runs those too, and the `#modify` blocks that decide a generic's instances (section 7.12), and what they print is `rig check`'s output (section 10.1). An editor checks on every change, with `rig lsp`, whose `rig lsp-check` checks as `rig check` does (section 10.1), and code that should run only when the program is built, because it prints, writes files or starts programs, belongs in a top-level `#run`, which neither ever runs. A check that runs no compile-time code (`rig lsp-check` for an editor that doesn't trust the workspace, section 10.1) checks each expression `#run`, and the code it reaches, but runs none: an expression `#run` whose operand isn't a constant already is left without a value, as one that failed, with nothing said: what needs its value has no type, and says nothing either.

```rig fragment
exit :: (status: s32) #foreign libc;

gcd :: (a: int, b: int) -> int {
    if b == 0 { return a; }
    return gcd(b, a % b);
}

// rig build stops here, with status 1, if gcd is wrong.
#run {
    if gcd(12, 18) != 6 || gcd(7, 5) != 1 { exit(1); }
}
```

**No step limit.** The interpreter counts no steps (section 10.8): a `#run` that never ends keeps the compiler running until it is stopped, as the program would run. An editor may stop a check that runs too long: `rig lsp` stops one after its `checkTimeout`, 10 seconds unless set, which the VS Code extension takes from `rig.checkTimeout`.

### 7.9 Build programs and the Compiler module

A **build program** builds other programs, in place of a build script. It is an ordinary Rig program that imports the Compiler module (`#import "Compiler";`, section 2.14) and declares no procedure called `main` of its own. `rig build` runs its top-level `#run`s (section 7.8), whose code makes **workspaces**, each one program to build, through the Compiler module's procedures, and then builds each workspace as a program of its own. A build program is never an executable itself. By default it is `build.rig`, which `rig build` with no file builds (section 10.1):

```rig fragment
#import "Compiler";

build :: () {
    w := create_workspace("game");
    o := get_build_options(w);
    o.output_name   = "game";
    o.optimize      = true;
    o.bounds_checks = false;
    set_build_options(w, o);
    add_build_file(w, "src/main.rig");
}

#run build();
```

`rig build`, in the directory of this `build.rig` and of its `src/main.rig`, runs `build`, which makes the workspace `game` and gives it its options and its file. Then rig builds `src/main.rig`, with the files it loads, into the executable `game` (`game.exe` on Windows), optimised and without bounds checks. Since a build program is ordinary Rig, its `#run`s may do more with no feature for it: build several programs, call C to copy files or start other programs, or end the build with `exit(1)`. (As a `rig fragment` (section 1.4), the example is checked with an empty `main` added, which makes it an ordinary program, whose top-level `#run` `rig check` never runs.)

**What a build program is** is known once the program is loaded and its top-level `#if`s are decided (section 4.9), before anything is checked or run, so `rig check`, the rule that `main` is needed (section 7.4) and the command line's checks (section 10.1) all know it. A `main` or an `#import "Compiler";` in a branch not taken doesn't count. A build program reaches the Compiler module's `module.rig`, the file `#import "Compiler";` finds, through an `#import` or through a `#load` of its path, and none of the program's own files, those of its scope (section 2.14), declares a procedure called `main`: a module's `main` doesn't count. A global variable or a constant called `main` is no procedure, and doesn't count; a procedure `main` whose declaration has a syntax error (section 9.2) does. A program that imports the Compiler module and declares `main` is an ordinary program, which may use the module's types but can't make workspaces (below).

**The Compiler module** declares:

```text
Workspace :: struct { id: s64; }

Build_Options :: struct {
    output_name: string;
    optimize: bool;
    bounds_checks: bool;
    dynamic: []string;
}

create_workspace  :: (name: string) -> Workspace #compiler;
get_build_options :: (w: Workspace) -> Build_Options #compiler;
set_build_options :: (w: Workspace, options: Build_Options) #compiler;
add_build_file    :: (w: Workspace, path: string) #compiler;
```

- `Workspace` names a workspace by its `id`: the workspaces are numbered from 1, in the order they are made, so a zeroed `Workspace` names none.
- `Build_Options` says how a workspace's program is built. `output_name` is the executable's name, by default `""`, which means the first file's name without its directory and its `.rig`, as `rig build` names a program after its main file. `optimize` is `false` by default, unoptimised as `rig build` of a file is without `--optimize`, and `true` optimises it with LLVM's O2 pipeline (section 10.2). `bounds_checks` is `true` by default, and `false` leaves out the program's bounds checks, as `--no-bounds-checks` does (section 8.5); the code of its `#run`s keeps them while compiling (section 7.8). `dynamic` names the program's libraries to link dynamically, by the names `rig build --dynamic` takes (section 10.1): `NAME`, `MODULE.NAME`, or `all`, as in `o.dynamic = string.["raylib"];`. It is empty by default, and each library is then linked by the default rule (section 7.6). The names are judged as `--dynamic`'s are, once the workspace's program has checked and before its top-level `#run`s run, the same name twice or `all` beside others included. A mistake fails that workspace with `--dynamic`'s message, the workspace named first and the name as the option holds it: `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program`, `rig: error: workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or 'b.shared'`, `rig: error: workspace 'game': dynamic 'greet': greet has no dynamic library (looked for lib/greet.dll)`. A dynamic library is copied beside the workspace's executable, as a program's is (section 10.1), and two different files that would be copied as one name, or a copy that fails, are said with the workspace named first too, since a build program's workspaces may each copy libraries: `rig: error: workspace 'game': two libraries would be copied beside the program as 'shared.dll': A and B`, `rig: error: workspace 'game': cannot copy 'A' to 'B': MESSAGE`. What a workspace writes may not replace what an earlier one wrote (see **What a workspace writes** below).
- `create_workspace(name)` makes a workspace, with no files and the default options, and gives it. Its name, which may be `""`, names it in messages, and two workspaces can't share one.
- `get_build_options(w)` gives the options workspace `w`'s program will be built with, and `set_build_options(w, options)` sets them.
- `add_build_file(w, path)` adds the `.rig` file at `path` to workspace `w`'s program. The file must be there when it is added.

The strings these procedures are given are copied as they are given, so the program may change or free its own afterwards, and the `output_name` and `dynamic` that `get_build_options` gives are copies of the workspace's, the names and the view alike: what the program writes there changes nothing until it is set.

**`#compiler` procedures.** The Compiler module's procedures have `#compiler` after the signature and a `;` in place of a body (section 7.1): the compiler does each of them itself, while compiling, rather than the program's code (section 10.8).

- Only a file of rig's own modules may declare one (section 2.14): in any other file, a project's modules' included, `#compiler` is `#compiler is only for the modules that ship with rig`, at the directive. When that file is of a module named `Compiler` that isn't rig's, a project's or a library's, the program meant to be a build program, and that is all that's said, not `a procedure called 'main' is needed` too; one refused in any other module, or in the program, leaves `main` needed as ever (section 7.4). `#c_call` before it is `a #compiler procedure is the compiler's: it takes no '#c_call'`, and `#no_abc` before it `expected '{', found directive`, as before `#foreign`.
- A `#compiler` procedure is no C function: it takes and returns Rig's structs and strings, which the rules of section 7.6 for a foreign procedure's types don't limit. It takes no `..T` parameter (section 7.2), for now: `a #compiler procedure can't take '..int', for now`, at the `..`. Nor does it have default values, for now: `a #compiler procedure can't have default values, for now`, at its first default's `=`.
- It has no code in the program, so it has no address, and it can't be a value: `'create_workspace' can't be a value: the compiler does it`, at the name. It can only be called by name.
- It is called while compiling, by the code a `#run` runs. A call of it in the program's own code, which the executable would make, is `'create_workspace' can only be called while compiling`, at the procedure's name in the call, or `'C.create_workspace' can only be called while compiling` through a named import, `C :: #import "Compiler";` (section 2.14). That error is found when `rig build` lowers the program into an executable (section 10.2), so `rig check`, which never lowers a program, doesn't say it; it is said of every such call, one in a procedure that is never called included, and no file is written. A call of one in another procedure's default value (section 7.2) is code of each call that leaves the default out, so it is said at the start of the statement holding each such call, which is where the executable would make it, and names the procedure as declared, `'create_workspace' can only be called while compiling`, even when the default writes `C.create_workspace`: the statement may be in another file, where that `C` names nothing or another module. While compiling, a failure of such a call is at its name in the default, as section 7.8 says.
- Preload's `__runtime_error(text: string, message_start: int)` is the exception, the one `#compiler` procedure the program's own code may call: the compiler doesn't do it while compiling, but makes each call of it the panic a failing runtime check ends in, in the executable as in the compile-time world, so no call of it is refused (sections 8.1, 10.5). Basic's `assert` calls it. Like the others, it has no address and can't be a value, but since the compiler doesn't do it, that error says what it lacks: `'__runtime_error' can't be a value: it has no code of its own, only calls`, at the name.

**What `rig build` does** with a build program, in order:

1. It checks it as any program: one with errors has them reported, exits with status 1, and runs none of its top-level `#run`s (its expression `#run`s ran while it was checked, section 7.8).
2. It refuses `-o`, `--no-bounds-checks`, `--optimize` and `--dynamic`, whose work the build options do, and `--link`, which a workspace can't be given yet (section 10.1): status 2, before any top-level `#run` runs.
3. It runs its top-level `#run`s, which make the workspaces. What they print is `rig build`'s output. One that fails stops the build there: its error is reported once they have all run, no workspace is built, and rig exits with status 1.
4. A build program whose `#run`s made no workspace has nothing to build: `the build program created no workspace`, at its `#import "Compiler"`, or at the `#load` that reached the module, or at the start of the file that is the module's `module.rig` itself. rig exits with status 1.
5. Each workspace with no files is `workspace 'game' has no files`, at the name of the `create_workspace` call that made it. These are reported together, before any workspace is built.
6. Each workspace with files is built, in the order they were made, as a separate compilation: its program has its own globals and its own `#run`s, which run while it compiles and print then, and none of the build program's or another workspace's. It is built as `rig build` builds a program (section 10.1), its files loaded, checked, its top-level `#run`s run, lowered, compiled and linked, with its build options. Its diagnostics are printed when its compilation ends, before the next workspace is built. A workspace that fails doesn't stop the ones after it. One whose executable, PDB, library copy or object file would replace a file an earlier workspace wrote fails before its top-level `#run`s run (see **What a workspace writes** below). One whose executable's path is a directory already fails before its files are loaded, whatever they hold: `rig: error: the program would be written to 'PATH', which is a directory`, PATH joined to the build program's directory (see Paths below).
7. A workspace whose executable's path isn't a directory already, and whose program is itself a build program, isn't built: it is an error of the build program, `workspace 'game' is a build program; a workspace builds an ordinary program`, at the name of the `create_workspace` call that made it, reported after what loading the workspace's files found (a `#load` that failed, which may be why it has no `main`).
8. rig exits with status 1 when anything failed. When every workspace was built, it prints its report, the build program's stages and then each workspace's, unless `--quiet` was given (section 10.1), and exits with status 0.

**A workspace's files.** The first file added is the program's main file. The others are loaded right after it, in the order they were added, before the files it loads, as if the main file `#load`ed each of them first (section 2.13), only Preload coming before them, ahead of the main file (section 2.14); each is known by its identity, so a file added twice is loaded once. A file's own `#load`s are relative to it, as always: `src/main.rig`'s `#load "player.rig";` loads `src/player.rig`. A workspace's project is its build program's (section 10.1), wherever its files are, so its `#import`s find the build program's project's modules: a `rig.lock` nearer its files, `src/rig.lock` say, isn't read. A file that can't be read when its workspace is built (it was there when it was added) is `rig: error: cannot read 'PATH': MESSAGE`, as for a main file, and that workspace fails.

**Paths** a build program gives are relative to its own directory, the directory of its main file as rig was given it, not to the directory rig runs in; for `rig build` with no file the two are the same. An absolute path stays as it is.

- The files `add_build_file` adds are found there, and named from there in messages, as a `#load` in the build program names a file (section 9.1): with `rig build tools/build.rig`, `add_build_file(w, "src/main.rig");` adds `tools/src/main.rig`.
- The executable is written there: named `output_name`, made into an executable's name as `-o`'s is (section 10.1: on Windows a name with no extension gets `.exe`), or, when `output_name` is `""`, named after the first file, as `rig build` names a program, in that directory and not the file's: the workspace of `src/counter.rig` makes `counter` beside the build program. On Windows its PDB is beside it, and on macOS its `.dSYM`. Its directory is made if it isn't there, and an executable whose path is a directory already is refused, as for `-o` (section 10.1), that workspace failing before it is loaded.
- The object file is written to the directory `.build` there, named after the first file, as `rig build` names one.

**What a workspace writes** is its executable, on Windows its PDB and on macOS its `.dSYM` beside it, its library copies (a copy whose target is the library's own file is no copy), and its object file. A workspace that would write one of these where an earlier workspace of the build wrote its executable, its PDB, its `.dSYM` or a library copy fails once its program has checked and its libraries are chosen, before its top-level `#run`s run, and writes nothing. The earlier one stays built. The message names both: `rig: error: workspace 'tools': its program 'out/game.exe' would replace the program of workspace 'game'`, with `program`, `PDB`, `dSYM` or `library copy` on either side, or `object` for the later workspace's, as in `rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'`. Two workspaces with one `output_name`, or with first files of one name and no `output_name`, are such a clash. The same library file copied to one path by two workspaces is no mistake; two different files are `rig: error: workspace 'tools': two libraries would be copied as 'out/shared.dll': A, by workspace 'game', and B`. Paths are compared as files: the same file however its path is written (`./out/game`, `out/x/../game`, through a linked directory, on Windows in another case or with `\`, and on a macOS volume that ignores case in another case). A link at the path's last name is followed or not as the file is written. The linker writes the executable and the PDB, and on Linux rig a library copy, as a new file put in the name's place, which replaces a link there, symbolic or hard, and leaves the file it led to as it was: a workspace whose output is `out/latest`, a link to an earlier workspace's `out/game`, builds. The object file, and on Windows a library copy, is written into the file the path leads to, through a symbolic link and into a file that has other names (a hard link), so there it would replace that file. An earlier workspace's file is both its name, by which its program is run or loads it, and the file that name leads to, which holds its bytes, two files when it was written through a link at its name: a later file over either is a clash. So once a workspace's copy on Windows is written at `out/shared.dll`, a link to `out/real.dll`, a later workspace whose output is `out/shared.dll` is refused, though it would replace only the link. Only the workspaces that built count, and only in this build. On macOS a `.dSYM` is a directory: so a workspace whose executable would be at an earlier one's `.dSYM` is refused as any output that is a directory (above), before it is loaded, `rig: error: the program would be written to 'y.dSYM', which is a directory`. The object files in `.build` are rig's own scratch files, which a later workspace's files may replace: two workspaces whose first files have one name share one, one after the other. A workspace's own files are checked as a program's are (section 10.1): `rig: error: workspace 'game': the library copy 'out/shared.dll' would replace the program`.

**Failures.** The Compiler module's procedures fail as a failing runtime check in a `#run`'s code does (section 7.8): `#run failed: runtime error: MESSAGE`, at the `#run`, followed by the calls that led there, the innermost at the name of the call that failed (the `#compiler` procedure has no frame of its own), as a call of Preload's `__runtime_error` fails one, with its own text's message (section 8.1). Each procedure given a workspace checks it first. The messages:

- `there's no workspace with id 3`: the `Workspace` names none;
- `a program with 'main' can't create workspaces`: `create_workspace` in a program that isn't a build program, which builds others or is built, never both;
- `there's already a workspace 'game'`: `create_workspace` of a name another workspace has;
- `the output 'game.rig' ends in .rig; is it the source file?` and `an output name can't contain a zero byte`, from `set_build_options`: a name ending in `.rig` (in any case) names a source file, as with `-o`, and the system's names end at a zero byte;
- `the output 'bin/' names a directory, not a file`, from `set_build_options`: an `output_name` whose last part is empty, `.` or `..`, or on Windows only dots and spaces, a dot among them, as with `-o`;
- `a dynamic name can't be empty`, from `set_build_options`, as `--dynamic` needs a name;
- `'src/x.txt' isn't a .rig file` and `there's no file 'src/x.rig'`, from `add_build_file`, the first checked before the second, each naming the path as it was given (a path holding a zero byte names no file);
- `'create_workspace' was given a string with a negative count`, naming the procedure, and `'set_build_options' was given a view with a negative count`, for `dynamic`;
- `'create_workspace' was given a string with a count but no data`, naming the procedure, and `'set_build_options' was given a view with a count but no data`, for `dynamic`: its data is null though its count isn't zero, as a zeroed string's or view's is once only its count is set.

```rig error
#import "Compiler";

game :: () {
    w := create_workspace("game");
    add_build_file(w, "src/main.rig");
}

#run game();
```

With no `src/main.rig` beside it:

```text
example.rig:8:1: error: #run failed: runtime error: there's no file 'src/main.rig'
    #run game();
    ^
    in game (example.rig:5:5)
    in #run (example.rig:8:1)
```

The other errors, said of the build program as diagnostics (section 9.1) once its `#run`s have run, are those of steps 4, 5 and 7 above; a workspace's own errors are its program's. The command line's are in section 10.1.

**Ending the build.** C's `exit`, called by the code of a build program's `#run` or of a `#run` in a workspace's program, ends rig there with the status it gives, after printing the diagnostics found so far (section 7.8): nothing after it is built, the workspaces not yet built included.

**`rig check`** of a build program checks it as `rig build` does: it needs no `main`, and its expression `#run`s run, as in any program (section 7.8), and may make workspaces, but it never runs the top-level `#run`s and builds nothing. So it says none of the errors of steps 4, 5 and 7, which come after the top-level `#run`s: a build program that makes no workspace checks with none.

### 7.10 The context

The **context** is what code deep in a call chain needs without every caller handing it down, as in Jai: for now, the allocator code takes its memory from when it is handed none, the temporary storage, and the place an allocation is asked from. Every Rig procedure but `main` and a `#c_call` one is given its caller's context without naming it, and `context` names it there. So a procedure allocates from `context.allocator`, and its callers decide where that memory comes from, the heap, an arena or the temporary storage, without passing it down: they push another context (section 6.13), or change the current one's allocator.

The context is a struct of Preload's (section 2.14), with three fields for now:

```text
Context :: struct {
    allocator: Allocator;                        // HEAP_ALLOCATOR in the default context
    temporary_storage: *Temporary_Storage;       // Preload's one storage in the default context
    allocation_location: Source_Code_Location;   // zeroed, no place, in the default context
}
```

**`context`** is a keyword: the current context, a place (section 5.1) of type `Context`. Its fields are read and assigned as any struct's, it may be copied (`saved := context;`) and assigned whole, `*context` is its address, a `*Context`, and it converts to `Any` by its address (section 3.16). It is the context itself, not a copy: assigning `context.allocator = a;` changes the context that is current, which the code that pushed it and every callee given it share, and the change outlasts the block it is made in, as a push doesn't. `context` exists where code runs:

- in a procedure's body, a top-level `#run { ... }`'s block included (section 7.8), where it is the context the body runs with;
- in a `#run`'s operand, where it is the run's own, not that of the procedure the `#run` is written in (section 7.8);
- in a default value, where it is the caller's, the context current at each call that leaves the default out (section 7.2).

Anywhere else, a global's value, a top-level constant's, an array's count outside a body or a top-level `#if`'s condition, it is `'context' is only in a body, where a procedure runs`, at the `context`. In a body it is never known while compiling, as a variable isn't: a local constant's value or an array's count that uses it is `the value of constant 'C' isn't known while compiling` (`an array's count must be known while compiling`).

**Where a context comes from.**

- **`main`** is given none, since C calls it (section 7.4): before its first line it calls Preload's `__runtime_init`, then `__save_command_line`, which saves the command-line arguments (section 7.4) and needs no context, being `#c_call` (section 7.6), and its body runs with `default_context`, Preload's global `Context`. `__runtime_init` sets `default_context` up the first time it is called, and does nothing after: its allocator is the heap's, `HEAP_ALLOCATOR`, and its temporary storage Preload's one storage, whose first block is `TEMPORARY_STORAGE_SIZE` bytes, 32768, of a global array of Preload's. It sets them while the program runs, since a global's value can't hold another global's address (section 4.3).
- **Every other procedure with a body** but a `#c_call` one is given the context current at its call (section 5.10): the caller's own, or the one a `push_context` around the call pushed. A call through a procedure value of a type that isn't `#c_call` passes it too, since every procedure of such a type takes one (section 3.15). Allocator procedures are ordinary procedures, so they are given it too: the temporary allocator's works on `context.temporary_storage`. Foreign and `#compiler` procedures take none.
- **A `#c_call` procedure** is given none, since C calls it with none (section 7.6), and has none until it pushes one, as in Jai. Outside every `push_context` of its body, three things need one, and each is an error that ends with the push to write:
  - `context` itself: `a #c_call procedure has no context until it pushes one, as in push_context default_context { ... }`, at the `context`;
  - a call of a procedure that takes the context, directly or through a value: `'twice' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`, at the callee, which a call through a value names as section 5.10's counts do, by the variable or parameter called, and otherwise by its type (`'(int) -> int' needs a context; ...`);
  - a direct call of a procedure that takes none, a `#c_call` or a foreign one, that leaves out a parameter whose default value needs a context, because it uses `context`, calls a procedure that takes the context, or leaves out such a default itself: `'sized' leaves out 'n', whose default value needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`, at the callee, naming the first such parameter.

  A call of a `#c_call` or foreign procedure that leaves out no such default needs none, and neither does a procedure's value (`f := twice;`), a local constant's value, worked out while compiling, or a `#run`, whose code has its own context (section 7.8). Deferred code is checked where its `defer` is written: a `defer` inside a push has the one pushed (section 6.13), and one outside every push has none. A `push_context`'s expression is outside its block, so `push_context context { }` is the first error, and `push_context default_context { }` is fine.
- **A `#run`'s code** starts with the compile-time world's own `default_context`, which every run shares (section 7.8).

```rig error
twice :: (n: int) -> int { return n * 2; }

callback :: () #c_call {
    n := twice(1);
}

main :: () {}
```

```text
example.rig:4:10: error: 'twice' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }
        n := twice(1);
             ^
```

Pushed, the default context is the one `twice` is given:

```rig fragment
twice :: (n: int) -> int { return n * 2; }

callback :: () #c_call {
    push_context default_context {
        n := twice(1);
    }
}
```

**Changing the allocator.** Code takes its memory from another allocator for a stretch in either of two ways: by pushing a copy of the context whose allocator is the other one (section 6.13), which ends with the push's block, or by assigning `context.allocator` and putting it back when the block is left:

```text
old := context.allocator;
context.allocator = arena_allocator(*arena);
defer context.allocator = old;
```

Either way every call in the stretch, and in what it calls, that takes its memory from `context.allocator` takes it from there. Memory goes back to the allocator that gave it: giving it back to the current context's allocator when another gave it, because the context changed in between, is the program's mistake, as in Jai, and no check catches it.

**Where an allocation is asked from.** `context.allocation_location` is the place the allocation being asked for was asked from, a `Source_Code_Location` (section 7.2), while one of the procedures below calls an allocator. It is an ordinary field, which a program may also set: outside such a call it holds whatever the context holds, zeroed, no place, unless the program set it. An allocator's procedure, Jai's shape, which every allocator is written to, takes a mode, an `Allocator_Mode` (`.ALLOCATE`, `.RESIZE`, `.FREE` or `.FREE_ALL`, section 3.18), and no place, so the context carries it, and an allocator that records where it is asked from, as a memory debugger does, reads it there:

- Basic's `alloc`, `resize`, `free` and `free_all` take `loc: Source_Code_Location = #caller_location` last (section 7.2). Each saves the field, sets it to its `loc`, calls the allocator, and puts back the one it saved, so the allocator reads the place of the helper's call, and once the helper returns the field is as it was before, also when the allocator itself called Basic.
- Basic's other procedures that allocate or free through the allocator they are given, or the context's, take `loc` too, and pass it on, so the place is the program's own call, not a line of Basic's. Its arena and its pool pass the place they were asked from on to the allocator under them, so a block has the place of the request that needed it. `print_to_builder` and `sprint` take theirs after their `..Any` arguments, so it is always the place of their call (section 7.2). The procedures under them that write into a builder they are given take none; nor do `talloc` and `tprint`, whose memory is the temporary storage's, nor the storage's reset and marks and `arena_reset`, which give memory back at their own lines, nor do the heap's short-lived copies, the file and directory procedures' copies of a path, `list_directory`'s gathered names and sorting scratch, `get_environment`'s UTF-16 buffer for the value on Windows, `run_command`'s and `run_command_with_output`'s builder of the command line on Windows and their lookup of `%COMSPEC%` there (its name's UTF-16 copy, `get_environment`'s buffer and the value), `run_command_with_output`'s gathered output, and `print_to_builder`'s, `sprint`'s and `print_error`'s scratch builders, freed before the call returns, nor a failing `assert`'s line, built on the heap at its own lines (its `loc` is the line's place) and never given back, nor the memory debugger's own records and its report's scratch, on the heap: their allocator reads a line of Basic's. Basic's `README.md` lists them all.
- The resizable arrays' built-in procedures set it to their call's place (section 3.17).
- A direct call of an allocator's procedure, `a.proc(.ALLOCATE, 64, 0, null, a.data)`, leaves it as it is, so the allocator reads whatever the context holds: in a program's own call, zeroed unless the program set it.

`default_context` starts with it zeroed, so a copy of the context made outside such a call, as a program makes to push one, holds no place either, unless the program set it in the copy. Each of the procedures above puts back the value it found, whatever that was.

```rig
#import "Basic";

// An allocator over the heap that says where each allocation is asked from.
traced_proc :: (mode: Allocator_Mode, size: int, old_size: int, old_memory: *void, data: *void) -> *void {
    at := context.allocation_location;
    if mode == .ALLOCATE { print("{} bytes for {}:{}:{}\n", size, at.file, at.line, at.column); }
    return heap_allocator_proc(mode, size, old_size, old_memory, null);
}

main :: () {
    traced := context;
    traced.allocator = Allocator.{traced_proc, null};
    push_context traced {
        p := alloc(16);
        numbers : [..]int;
        array_add(*numbers, 1);
        free(p);
        array_free(*numbers);
        q := context.allocator.proc(.ALLOCATE, 8, 0, null, null);
        free(q);
    }
}
```

```text
16 bytes for example.rig:14:14
64 bytes for example.rig:16:9
8 bytes for :0:0
```

`alloc` and `array_add` name their own calls; the direct call of the allocator's procedure names none.

**Temporary storage.** `context.temporary_storage` is memory handed out one allocation after another and given back all at once, Jai's temporary storage, which suits memory a program is done with by a point it knows: a frame's end, a request's, a command's. Preload holds it (`Temporary_Storage`, with its pages, `Temporary_Storage_Page`), and its allocator, `TEMPORARY_ALLOCATOR`, `Allocator.{temporary_allocator_proc, null}`, which allocates from the storage of the context it is called with, so its `data` is unused and a context pushed with another storage makes it allocate from that one. Preload's `README.md` has the details:

- An allocation comes from the storage's first block, `data`'s `size` bytes, which in Preload's storage lie in the program, then from pages asked of `overflow_allocator`, the heap's in Preload's storage, each the larger of `TEMPORARY_STORAGE_SIZE` bytes and the request with the page's 24-byte header. Each allocation starts a multiple of 8 bytes into its region, the first block or a page's bytes after its header, so it is aligned to 8 when `data` and `overflow_allocator`'s memory are, as Preload's are. When `overflow_allocator` has no page to give, the result is null.
- `.RESIZE` grows or shrinks the last allocation in place when the space it is in holds the new size, and otherwise allocates anew and copies. `.FREE` does nothing. `.FREE_ALL` is a reset: every page goes back to `overflow_allocator`, and the first block is handed out again from its start.
- `occupied` is how far into the storage allocations reach, counted from the first block's start through the pages, and `high_water_mark` the most it has ever been, which a reset keeps, for choosing a size.
- Nothing is given back until the program resets the storage, at a point of its choosing. Basic (section 2.14) has `talloc(size)`, memory from it; `tprint(format, ..args)`, formatted text in it; `reset_temporary_storage()`; and `get_temporary_storage_mark()` and `set_temporary_storage_mark(mark)`, which go back to a mark, giving back the pages made since.
- Memory used after a reset, or after going back to a mark made before it was allocated, is a memory error no check catches (section 8.6), and so is going back to a mark of another storage, or to one made before a reset since.

**Callbacks.** A procedure value called from Rig passes the caller's context, as a direct call does. C passes none to a `#c_call` callback, which has none until it pushes one (above): `default_context`, or its caller's, given to C as the user data that a C function taking a callback often passes back to it. The caller passes `*context` as the data, and the callback pushes it: `push_context (cast(*Context) data).* { ... }`, a place, so the callback runs with the caller's context itself.

```rig
#import "Basic";

greeting :: (name: string) -> string {
    b : String_Builder;
    builder_init(*b);                         // allocator = context.allocator
    append_string(*b, "hello, ");
    append_string(*b, name);
    s := builder_to_string(*b);               // context.allocator too
    builder_free(*b);
    return s;
}

main :: () {
    arena : Arena;
    arena_init(*arena, 4096);                 // its blocks from the heap: main's context
    with_arena := context;
    with_arena.allocator = arena_allocator(*arena);
    push_context with_arena {
        print_line(greeting("Ada"));          // every allocation from the arena
    }
    free_all(arena_allocator(*arena));

    print_line(tprint("{} + {} = {}", 1, 2, 3));   // temporary storage
    reset_temporary_storage();
}
```

```text
hello, Ada
1 + 2 = 3
```

`greeting` allocates its builder's memory and its string without being handed an allocator: Basic's allocator parameters, but a few its README names, default to `context.allocator` (section 7.2), so every allocation it makes comes from the arena `main` pushed, which `free_all` gives back at once. `tprint` formats into the temporary storage, which `reset_temporary_storage` empties.

**Left for later:** fields a program adds to the context (Jai's `#add_context`), a logger and an assertion handler in it, a context each new thread starts with (a body of the Threads module's, section 2.14, pushes its own), and a `push_allocator` that needs no block.

### 7.11 Generic procedures

```ebnf
Param = [ "using" ] [ "$" ] identifier ":" [ ".." ] Type [ "=" Expression ] .
Type  = ... | "$" identifier .   (only in a Param's Type)
```

A **generic procedure**, Jai's, is written once and compiled once for each set of types its calls need. A `$` before a name in a parameter's type declares a **type parameter**, a name the type stands for, at its first use: `max :: (a: $T, b: T) -> T` takes two values of any one type `T` and returns one. The `$T` may be anywhere in a parameter's type, at any depth: `items: []$T`, `p: *$T`, `f: ($T) -> T`. Every other use of the name, in the parameters' types, the results' and the body, is the type. Only a procedure declaration's parameter's type may declare one, never its array count (`[N]$T`'s `N`): in any other type, a result's, a field's, a variable's, a cast's, `size_of`'s, a type written where a value goes (section 5.20) or a procedure type outside a parameter, the `$` is `'$' declares a type parameter only in a procedure's parameter, as in max :: (a: $T, b: T) -> T`, at it, and a `$` where an expression starts is `expected an expression, found '$'`.

**Inference.** Each call works out its type parameters from its arguments, after checking them as any call's (section 5.10) and counting them against the parameters, with the same messages (`'max' takes 2 arguments, but 1 was given`). Each type parameter is bound from the arguments whose parameter's type names it, in parameter order, the first typed one fixing it. A name alone, `$T` or `T`, is the argument's type; the rest of a parameter's type is read through, as far as it holds the name: a pointer's target, `*$T` taking `Vec2` from a `*Vec2`; an array's, a view's or a resizable array's elements, `[]$T` taking `int` from a `[3]int`, a `[]int` or a `[..]int`, all of which convert to a `[]int` (sections 3.7, 3.17); a procedure type's parameters and results, `($T) -> T` taking `int` from a `(int) -> int`; a generic struct's instance's arguments, `*Map($K, $V)` taking `string` and `int` from a `*Map(string, int)` (below). A part that can't match is `argument 1 of 'first' has type 'int', which doesn't fit '[]$T'`, at the argument, the parameter's type written as messages write types, its `$` kept and an array's count as the program wrote it. A `..$T` parameter's arguments each give `T`, a spread among them its elements' type (section 7.2), so a spread of anything else is `'..' spreads a 'int' into 'rest', which needs a '[]$T'`, at the `..`; a spread no `..T` parameter takes is refused before inference, as any call's, and gives nothing. An untyped constant (section 3.12) takes the type another argument fixes: `max(1, x)`, with `x` a `u8`, is `max` for `u8`. When every argument at a type parameter's places is an untyped number, the type they meet at, a float if any is one, gives it its default type, `int` or `float32`: `max(1, 2)` is `max` for `int`, `max(1, 2.5)` for `float32`. An argument with no type of its own, `null`, `.{...}`, `.[...]` or `.FREE`, takes the type another fixes (`pick(v, .{1, 2})`), and when none does it's `can't work out 'T' for 'max': argument 1 has no type of its own`, at the first such argument. Once the type parameters are known, the call is checked as a call of that instance (below): each argument converts to its parameter's type as any argument does (section 3.13), so `max(x_s32, y_int)` is `argument 2 of 'max' has type 'int', which can't be converted to 's32'`, while `max(y_int, x_s32)` is `max` for `int`, the `s32` widening. The count's, the inference's and a baked parameter's messages (below) name the generic with the qualifier the call writes, as section 2.14 says: through a named import `J`, `J.max(null, null)` is `can't work out 'T' for 'J.max': argument 1 has no type of its own`.

**Instances.** Each distinct set of types makes one **instance** of the generic procedure: its signature and body with each type parameter bound, checked and compiled on their own, as any procedure is. Every call with that set calls the same instance, wherever it is, in any file, in a `#run` or in another instance's body: the program has one `max` for `int`, and one for `s64`, a different type, while `float` and `float32` are one type, so one instance (section 3.1). An instance's signature is checked where its first call needs it, its body after every other body and top-level `#run`, or where a `#run` reaches it first (section 7.8). A mistake in an instance's signature, a default value that doesn't convert to its `T`, is said once: every call with its types, the first one too, has no type and says nothing more. Its type parameters are in its parameters' scope (section 4.7): a local may not take `T`'s name in the body's block, as it may not a parameter's. An instance is named by its procedure and its bindings, `max(T = int)`, in the debugger (section 10.7) and in a failed `#run`'s frames (section 10.8), its types there written as the debugger names them (section 10.7): a module's type after its module's name and `::`, and a `#scope_file` type that repeats another file's name with its `$2`, so two modules' `#scope_module` `Hidden`s given to one generic `show` make `show(T = n1::Hidden)` and `show(T = n2::Hidden)`, which messages name alike, `show(T = Hidden)` (section 9.1); its symbol, the name the object file gives it, is that name with its spaces and last `)` left out and every other character that isn't a letter, a digit or `_` made `$`, `max$T$int`, which no name a program writes can be, and, when an earlier instance of the same procedure has that symbol already, `$` and the instance's number among them after it (`f$T$$$$int` for `f(T = *[]int)`, then `f$T$$$$int$2` for `f(T = []*int)`). An instance of a module's generic has its module's name and a `.` before that, as each of a module's declarations has (section 10.7): Basic's `max(T = int)` is `Basic.max$T$int`, and two modules' `pick(T = int)` are `json.pick$T$int` and `paint.pick$T$int`, each in its module's namespace to a debugger, cdb's `Basic::max(T = int)`. A generic operator's instance (section 7.13) is named by its parameters' types instead, as any operator is, `operator+(Vec(2), Vec(2))`, not by its generic's name and its bindings, `operator+(Vec($N), Vec(N))(N = 2)`, which isn't an operator's name as messages and the debugger give one, and its symbol is read from that name; one whose signature has a mistake keeps that bindings' name. Messages about a call name the procedure as it's written, `'max'`. A generic with a `#modify` block (section 7.12) has the instances its block's bindings make: the block runs for the set a call's arguments give, and the call's instance is the one for the set the block leaves, named by it, and by it in the instance's chain line, so `widen(cast(u8) 1)` and `widen(2)` may both call `widen(T = int)`.

**Types and constants as parameters.** A `$` before a parameter's name bakes the parameter into each instance: each call gives it a type or a constant, known while compiling, and it is no parameter of the instance. A `$T: Type` takes a type, `Type` being the type of types (section 5.20), which only such a parameter and the few places section 3.1 lists take: `get :: (w: *World, $T: Type) -> *T` is called `get(w, Position)`, its argument a type written where a value goes (section 5.20), and declares `T` as a `$T` in a parameter's type does, so the types after it and the body name it. Any other argument is `argument 2 of 'get' must be a type, for '$T: Type'`, at it. A `$N: int` takes a constant of a number, `bool`, enum or `string` type: its argument converts to that type as any argument does (`300 doesn't fit in 'u8'`, section 3.13), and must be known while compiling (section 5.9), or it's `argument 1 of 'ring' must be known while compiling, for '$N: int'`, at it; a type there is `'int' is a type, not a value`. In the instance, `N` is a constant of that value, as a local constant is (section 4.2): a type after it in the signature and the body may use it where a constant goes, an array's count included, `ring :: ($N: int, $T: Type) -> [N]T`. Each distinct set of types and constants makes one instance, a constant compared by its type and value, a string's by its bytes and a float's by its bits, so `-0.0` and `0.0` make two instances, though `-0.0 == 0.0`: `ring(3, int)` called twice is one instance, `ring(N = 3, T = int)`, its symbol `ring$N$3$T$int`. A constant is named as the program would write it: an integer in decimal, `true` or `false`, a float as the shortest decimal that reads back as it (with a `.0` when it would read as an integer; a whole one below 10^15 written out, `100.0`, not `1e+02`; a NaN or an infinity as a division that makes one, `0.0 / 0.0`, `1.0 / 0.0` or `-1.0 / 0.0`), an enum's value as its first member of that value, `flag(M = Mode.B)`, or as a cast where none is, `cast(Mode) 7`, a string in quotes, its quotes, backslashes and control characters escaped, `say(S = "hi")`. A type or a constant has no code, so the call passes only the other arguments, each run once, in order, and the messages about them count the arguments as written. A `$` parameter of any other type is `a '$' parameter is a type, '$T: Type', or a constant of a number, bool, enum or string type, not '[]int'`, at its type: a struct or an array of constant data isn't one, for now. A `$` parameter is never `..`, `a '$' parameter can't be '..': a generic procedure's '..' parameter has one type, as in values: ..$T`, at the `..`; it comes before any `..T` parameter, which takes every argument left, `a '$' parameter can't come after a '..' parameter, which takes every argument left`, at the `$`; it has no default value, for now, `a parameter that declares '$N' can't have a default value, for now`, at the `=`, so it comes before any parameter that has one, every parameter after that needing one (section 7.2), `a '$' parameter can't come after one with a default value, since each parameter after that needs one`, at the `$`; and `using` takes none, a type or a constant having no fields to reach (section 3.21): `using $T: Type` is `'using' needs a struct or a pointer to one, not 'Type'`, and `using $N: int` the same of `'int'`, at the type. A constant parameter's name is no type, `'N' is not a type`, and a type parameter's is no value. A parameter whose own type is a mistake, `$T: Typ`, may have been meant as either, so its uses after it as a type, and a type given to it by a call checked after its signature, say nothing more: its mistake is said once.

```rig
#import "Basic";

World :: struct { p: Position; }

Position :: struct { x: int; }

get :: (w: *World, $T: Type) -> *T { return cast(*T) *w.p; }

fill :: ($N: int, $T: Type, value: T) -> [N]T {
    r: [N]T;
    for * r { it.* = value; }
    return r;
}

say :: ($S: string) -> string { return S; }

main :: () {
    world: World;
    get(*world, Position).x = 7;
    print("{}\n", world.p.x);
    print("{}\n", fill(3, int, 5));
    print("{}\n", say("hi"));
}
```

```text
7
[5, 5, 5]
hi
```

```rig error
ring :: ($N: int, $T: Type) -> [N]T { r: [N]T; return r; }

main :: () {
    n := 3;
    a := ring(n, int);
    b := ring(3, 4);
}
```

```text
example.rig:5:15: error: argument 1 of 'ring' must be known while compiling, for '$N: int'
        a := ring(n, int);
                  ^
example.rig:6:18: error: argument 2 of 'ring' must be a type, for '$T: Type'
        b := ring(3, 4);
                     ^
```

**Through generic structs.** A parameter's type may name an instance of a generic struct (section 3.23) with the procedure's own parameters among its arguments, `map_add :: (m: *Map($K, $V), key: K, value: V)`: it takes any instance of that struct, and each argument the type writes is read against that instance's. A type there is matched as above, at any depth, `Map(*$K, int)` taking `u8` from a `Map(*u8, int)`. A `$N` written as all of an argument where the struct takes a constant declares a **constant parameter** of the procedure, of that parameter's type, bound to the instance's value: `(r: Ring($T, $N))` takes `T = u8` and `N = 3` from a `Ring(u8, 3)`, and its signature and body use `N` as a `$N: int`'s (above), an array's count included; a later `N`, `(a: Vec($N), b: Vec(N))`, is that constant. An argument that is an expression, `Ring(T, N + 1)`, or a name bound already, isn't read: whether the argument converts is the call's to say, as for any argument, so `dot(a, c)`, with `a` a `Vec(3)` and `c` a `Vec(4)`, is `argument 2 of 'dot' has type 'Vec(4)', which can't be converted to 'Vec(3)'`. An argument that is no instance of the struct the type names doesn't fit it: `argument 1 of 'map_add' has type '*Vec2', which doesn't fit '*Map($K, $V)'`. A `using` parameter of an instance, `(using m: *Map($K, $V))`, reaches its fields (section 3.21). The procedure's instance is named by its bindings as any is, `map_add(K = string, V = int)`, `ring_sum(T = u8, N = 3)`, `dot(N = 3)`, and one bound to a struct's instance names it as messages do, `ident(T = Pair(int, int))`, its symbol `ident$T$Pair$int$int$`. What an instance in the signature says that doesn't depend on the procedure's parameters is said once, at the generic, whether it's called or not: its name must be a generic struct's, `'Vec2' isn't generic, so it takes no arguments` (or `unknown type 'Nope'`, a type parameter's name being `'T' isn't generic, so it takes no arguments`); it gives one argument per parameter, `'Map' takes 2 arguments, but 1 was given`; and the type names of its arguments where the struct takes a type are resolved, `unknown type 'Nope'`, unless the instance or its struct's own check said a mistake, as a use then says nothing of its arguments either. Where the struct takes a constant, an argument that is a written type other than a name or a call is no value, `(r: Ring(int, *$N))` being `'*$N' is a type, not a value`, and a `$` inside a call there, `Ring($T, twice($M))`, could never be bound: `a '$' where 'Ring' takes a constant is all of its argument, as in Ring($T, $N)`, at the `$`. A generic struct whose own check said a mistake keeps it its own, whichever is declared first, but a generic procedure whose signature names it makes no instance: its calls say nothing more. A name used before the `$` that declares it, in an instance's argument too, `(m: Map(K, $V), k: $K)`, is `'K' is used before '$K' declares it`.

```rig
#import "Basic";

Map :: struct (K: Type, V: Type) { keys: [..]K; values: [..]V; }
Ring :: struct (T: Type, N: int) { items: [N]T; }
Vec :: struct (N: int) { v: [N]float; }

map_add :: (m: *Map($K, $V), key: K, value: V) {
    array_add(*m.keys, key);
    array_add(*m.values, value);
}

map_count :: (using m: *Map($K, $V)) -> int { return keys.count; }

ring_sum :: (r: Ring($T, $N)) -> T {
    t: T;
    for r.items { t += it; }
    return t;
}

dot :: (a: Vec($N), b: Vec(N)) -> float {
    t: float;
    for 0..N-1 { t += a.v[it] * b.v[it]; }
    return t;
}

main :: () {
    m: Map(string, int);
    map_add(*m, "ann", 36);
    map_add(*m, "bob", 41);
    r := Ring(u8, 3).{.[10, 20, 30]};
    print("{} {} {}\n", map_count(*m), m.values[1], ring_sum(r));
    print("{}\n", dot(Vec(3).{.[1, 2, 3]}, Vec(3).{.[4, 5, 6]}));
}
```

```text
2 41 60
32.0
```

```rig error
Map :: struct (K: Type, V: Type) { keys: [..]K; values: [..]V; }
Vec :: struct (N: int) { v: [N]float; }
Vec2 :: struct { x: float; y: float; }

map_add :: (m: *Map($K, $V), key: K, value: V) { }
dot :: (a: Vec($N), b: Vec(N)) -> float { return 0; }
bad :: (m: *Map($K)) { }

main :: () {
    v: Vec2;
    map_add(*v, 1, 2);
    a: Vec(3);
    c: Vec(4);
    d := dot(a, c);
}
```

```text
example.rig:7:13: error: 'Map' takes 2 arguments, but 1 was given
    bad :: (m: *Map($K)) { }
                ^
example.rig:11:13: error: argument 1 of 'map_add' has type '*Vec2', which doesn't fit '*Map($K, $V)'
        map_add(*v, 1, 2);
                ^
example.rig:14:17: error: argument 2 of 'dot' has type 'Vec(4)', which can't be converted to 'Vec(3)'
        d := dot(a, c);
                    ^
```

**The type parameters in an instance.** In an instance, a type parameter is the type it's bound to wherever a type goes: a variable's, a cast's, a literal's, `size_of(T)` and `type_info(T)` (sections 5.16, 5.19), and as a type where a value goes, so `T == int` is a constant `bool` of that instance (section 5.20), which `#if` decides on: the branch it doesn't take is never checked for that instance, so `#if T == string` may pick code that only a `string` takes. Bound to an enum, its name reaches the members, `T.A`; to a struct, `T.{...}` is a literal of it (section 5.17). It is no value, as no type is (section 5.20): `'T' is a type, not a value`, and no procedure, `'T' isn't a procedure, so it can't be called`.

**In the scope that declares it.** A generic procedure is checked, and each of its instances checked and compiled, in the scope of its own file (section 2.14): the names in its signature, its default values and its body are the ones its file sees, a module's `#scope_module` and `#scope_file` names included, whichever scope the call that makes the instance is in. Only the types and constants the call gives come from there: an instance of a module's `measure(v: $T)` that a program's call makes with the program's own `Item`, whose name the module never sees, has `T` bound to that `Item`, while the body's `helper` is still the module's own. A program's own declaration of one of the module's names doesn't change what the module's generic means.

**What any procedure has.** A generic procedure's `..T` parameter, default values, `#caller_location` and `#run`s are any procedure's, each instance's own. A `..$T` parameter (section 7.2) takes any number of arguments of one type: `sum :: (values: ..$T) -> T` makes `T` the type of the first typed one among them, each untyped constant before or after it converting to it, `sum(1, 2, x)` with `x` an `s16` being `sum` for `s16`, and of a spread's elements, `sum(..a)` with `a` a `[3]float` being `sum` for `float32`; when all are untyped numbers they give `T` its default type, as above, `sum(1.5, 2)` being `sum` for `float32`. Every other argument then converts to that `T`: with `n` an `int`, `sum(n, "a")` is `argument 2 of 'sum' has type 'string', which can't be converted to 'int'`, while in `sum(1, "a")` the string is the first typed argument, so `T` is `string` and the `1` doesn't convert to it. A call that gives a `..$T` parameter nothing gives `T` nothing, unless another parameter's type names it: `sum()` is `can't work out 'T' for 'sum': no argument gives it`, at `sum`. A parameter whose type doesn't declare a type parameter may have a default value, which may name the type and constant parameters before it, `by: T = 2`, `n: int = size_of(T)`: it is checked, and converts to its parameter's type, as part of each instance's signature, so `2` is an `int` in `scale`'s instance for `int` and a `float32` in its instance for `float32`, and a default that doesn't convert for one instance is that instance's mistake (above). Where defaults may go (section 7.2) doesn't depend on `T`, so a default before a `..` parameter, or a parameter without one after one that has one, is the generic procedure's own mistake, said once, at it, whether it is called or not. A default `#caller_location` is the place of each call that leaves it out, as for any procedure, after a type or constant parameter too, whose argument has no code. A `#run` in an instance's body is the instance's (section 7.8): it runs once per instance and sees its type and constant parameters, so `#if #run type_info(T).tag == .ENUM` picks a branch per instance while compiling; one that fails names its frames in instances by the instances' names, and is followed by the instance's chain (below).

```rig
#import "Basic";

Mode :: enum { A; B; }

sum :: (values: ..$T) -> T {
    t: T;
    for values { t += it; }
    return t;
}

scale :: (v: $T, by: T = 2) -> T { return v * by; }

where :: (v: $T, loc: Source_Code_Location = #caller_location) -> int { return loc.line; }

kind :: (v: $T) -> string {
    #if #run type_info(T).tag == .ENUM {
        return "enum";
    } else {
        return "other";
    }
}

main :: () {
    print("{} {}\n", sum(1, 2, 3), sum(..float.[1.5, 2.5]));
    print("{} {}\n", scale(3), scale(1.5));
    print("{}\n", where("here"));
    print("{} {}\n", kind(Mode.B), kind(3));
}
```

```text
6 4.0
6 3.0
26
enum other
```

**The generic procedure itself** is no procedure until a call says which instance it is: it has no procedure type, so its name is no value, `'max' is generic; call it, or wrap one instance in a procedure`, at the name, and it is compiled only as its instances. The type names in its signature are resolved once, at the procedure (`unknown type 'Nope'`), a `void` anywhere but behind a pointer refused there too (section 3.10), and a generic procedure whose signature has a mistake makes no instance: its calls say nothing more. The names its parameters declare are checked there once too: a type parameter's `$` goes on its first use only, and a second is `'T' is declared twice; '$' goes on its first use only, as in (a: $T, b: T)`, at it; a use written before the `$T` that declares it, in an earlier parameter's type or earlier in the same one, is `'T' is used before '$T' declares it`, at the use, and so is a constant parameter's in an earlier parameter's array count, `(a: *[N]int, $N: int)`; a type parameter or a parameter whose name another has is `'T' is already declared at PATH:L:C`, at the later one, as for two locals of one block (section 4.7); and a type or constant parameter named as a built-in type is `'int' is a built-in type`, as for a struct (section 3.1). An array's count in its signature is each instance's to check, so a mistake in one (`unknown identifier 'N'`) is said once per instance, and not at all for a generic nobody calls; so is an instance's argument where its struct takes a constant, `Ring(T, N + 1)`'s `N + 1` (above), or `Ring(T, twice(2))`'s call `twice(2)`, but for the written types and the `$` said at the generic (above). A generic procedure takes more arguments as `..T`, never as C's `..`, which only a foreign procedure takes (section 7.6), refused at the `..`. A parameter whose type declares a type parameter, or a constant one through an instance (`Ring(int, $N)`), takes no default value, for now: `a parameter that declares '$T' can't have a default value, for now`, at the `=`. C knows nothing of Rig's types, and a `#compiler` procedure is one the compiler does for the types it's written with, so a generic procedure is never foreign, `#c_call` or `#compiler`: `'f' is generic, so it can't be #foreign` (`#c_call`, `#compiler`), at the directive.

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

larger :: (a: $T, b: T) -> T {
    if a > b { return a; }
    return b;
}

first :: (items: []$T) -> T { return items[0]; }

describe :: (v: $T) -> string {
    #if T == string {
        return "a string";
    } else {
        return "something else";
    }
}

main :: () {
    print("{} {} {}\n", larger(3, 7), larger(2.5, 1.5), larger(cast(u8) 9, 4));
    print("{}\n", first(int.[4, 5, 6]));
    print("{} {}\n", describe("s"), describe(Vec2.{}));
}
```

```text
7 2.5 9
4
a string something else
```

```rig error
max :: (a: $T, b: T) -> T { if a > b { return a; } return b; }

main :: () {
    m := max;
    x := max(null, null);
}
```

```text
example.rig:4:10: error: 'max' is generic; call it, or wrap one instance in a procedure
        m := max;
             ^
example.rig:5:14: error: can't work out 'T' for 'max': argument 1 has no type of its own
        x := max(null, null);
                 ^
```

**The generic procedure's body** is type-checked only as each instance's, since what it means depends on its type parameters: the body of a generic procedure no call instantiates has its names resolved and nothing else, so `rig check` misses a type error in it. A name the body uses that is declared nowhere is `unknown identifier 'x'`, or `unknown type 'Foo'` where a type is written, an instance's name too (`x: Mapp(T, T);`), said once, at the generic, whether a call instantiates it or not. What depends on the type parameters isn't looked at: a member's name after `.`, a `.NAME` (section 3.18) and a literal's field names. Every branch of a body's `#if` is walked, and what any of them declares is known after it, as `#if` makes no scope (section 4.9). With a `using` parameter (section 3.21) any name used as a value may be one of its fields, so none is said to be an unknown identifier; an unknown type still is, as a field is no type. A generic procedure whose body has such a mistake makes no instance after it, and the bodies of those made before aren't checked.

**Errors inside an instance.** An error in an instance's signature, default values or body is followed, after its caret and after a failed `#run`'s frames (section 7.8), by a line naming the instance and where the call that made it starts, `    in 'max' with T = Vec2, called at main.rig:12:5`, then a line for the instance whose signature, default values or body holds that call, and so on out to the instance a call outside any instance made: innermost first. A chain may hold generic structs' instances too (section 3.23), each a line naming where the type that made it was written, `    in 'Ring' with T = int, N = -1, used at main.rig:5:8`: an instance of a struct written in a procedure instance's signature has its line, then the procedure instance's. Of more than 21, the innermost and outermost ten are shown, with `    ... N more instances` between them. An instance is checked once, so its error is said once, with the call that made it first, however many calls share it. A mistake in the call itself, in its arguments' count, in the inference or in an argument's conversion, is the caller's: it has the caller's chain, if the caller is an instance, and no other. A global, a constant or a type first worked out from inside an instance is the program's, and its errors have no chain. A type the instance needs laid out while that type's own layout is under way is the exception: it's found defined in terms of itself inside the instance, so that error keeps the instance's chain, which shows the way round. With `sz :: ($T: Type) -> int { return size_of(T); }`, `Bad :: struct { a: [#run sz(Bad)]u8; }` is "'Bad' is defined in terms of itself", then `    in 'sz' with T = Bad, called at ...`. Instances made inside one another nest at most 1000 levels deep (section 9.4).

```rig error
inner :: (v: $T) -> T { return v + 1; }
outer :: (v: $T) -> T { return inner(v); }

main :: () {
    b := outer(true);
    c := outer(true);
}
```

```text
example.rig:1:34: error: '+' needs numbers, not 'bool'
    inner :: (v: $T) -> T { return v + 1; }
                                     ^
    in 'inner' with T = bool, called at example.rig:2:32
    in 'outer' with T = bool, called at example.rig:5:10
```

**Basic's generics.** Basic (section 2.14) is written with generic procedures where one procedure serves many types, so each has one name; its `README.md` says what each does and at which edges. Its maths, in `math.rig`, are `min :: (a: $T, b: T) -> T`, `max`, of the same signature, and `clamp :: (value: $T, low: T, high: T) -> T`, which have no `#modify`: they take any type whose `<` (`min`), `>` (`max`) or both (`clamp`) their bodies can use, every integer and float type, a pointer (section 5.6), an enum, and a struct or a union that declares them (section 7.13), and a type without them is their body's error, `'<' needs numbers, not 'Vec2'` (`'>'` for `max`), followed by the instance's chain line (above). `abs :: (value: $T) -> T` takes an integer or a float type, its `#modify` (section 7.12) refusing any other at the call, `'abs' refused T = Vec2: abs takes an integer or a float`. C's math functions are each one procedure over `float32` and `float64`, `sqrt :: (x: $T) -> T`, and so are `cbrt`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `exp`, `exp2`, `log`, `log2`, `log10`, `floor`, `ceil`, `round` and `trunc`, and of two values `atan2 :: (y: $T, x: T) -> T`, `pow :: (base: $T, exponent: T) -> T`, `hypot :: (x: $T, y: T) -> T` and `mod :: (a: $T, b: T) -> T`: the instance for `float32` calls C's float function (`sqrtf`), and the one for `float64` C's double one (`sqrt`). Each one's `#modify` gives an integer `T` the instance of `float32`, the type an untyped number takes as a float (section 3.12), so `sqrt(2)` is `sqrt(2.0)`, both calling `sqrt(T = float32)`, and refuses any type but the two floats, `'sqrt' refused T = string: sqrt takes a float32 or a float64`. A typed integer is given that instance too, and no integer converts to a float implicitly (section 3.13), so with `n` an `int`, `sqrt(n)` is `argument 1 of 'sqrt' has type 'int', which can't be converted to 'float32'`, at the argument: a `cast` says which float it is meant to be. Untyped arguments meet these as any generic's do (above): when all are untyped, their default type makes the instance, so `min(1, 2.5)`, `sqrt(2.0)` and `sin(PI)` are `float32`'s, and a `float64` one needs a typed argument, `sqrt(cast(float64) 2)`, as a `u64` one does, `clamp(cast(u64) 7, 10, 20)`; `max(18446744073709551615, 1)` needs none, a literal past `int`'s largest being a `u64` (section 3.12).

```rig
#import "Basic";

Mode :: enum { A; B; C; }

main :: () {
    print("{} {} {}\n", min(3, 7), max(2.5, 1.5), clamp(cast(u8) 9, 0, 5));
    print("{} ", abs(-4));
    print_float(sqrt(cast(float64) 2), 6);
    print(" {}\n", min(Mode.C, Mode.B));
}
```

```text
3 2.5 5
4 1.414214 B
```

```rig error
#import "Basic";

main :: () {
    s := sqrt("x");
    a := abs(true);
    n := 2;
    r := sqrt(n);
}
```

```text
example.rig:4:10: error: 'sqrt' refused T = string: sqrt takes a float32 or a float64
        s := sqrt("x");
             ^
example.rig:5:10: error: 'abs' refused T = bool: abs takes an integer or a float
        a := abs(true);
             ^
example.rig:7:15: error: argument 1 of 'sqrt' has type 'int', which can't be converted to 'float32'
        r := sqrt(n);
                  ^
```

Basic's sorting and searching, in `sort.rig`, take a view of the elements and a comparison of their type, given elements as values. `sort :: (items: []$T, less: (a: T, b: T) -> bool, allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location)` sorts the elements in place, and is stable. It sorts by merging, with scratch memory, a view of half the elements, which it takes from `allocator` and gives back before it returns; when the allocator has none, it sorts by insertion in place instead. `sort_by_insertion :: (items: []$T, less: (a: T, b: T) -> bool)` and `sort_by_merging :: (items: []$T, scratch: []T, less: (a: T, b: T) -> bool)` are its two ways. `binary_search :: (items: []$T, key: $K, compare: (key: K, element: T) -> int) -> int, bool` gives the first index whose element isn't below `key`, and whether that element is equal to it. An array or a resizable array converts to the view (section 3.13), so `sort(names, less_string)` sorts the array `names` itself. Elements of no size, an empty struct's, have nothing to order, and are neither compared nor moved. The ready-made comparisons are each of one type: `less_int`, `less_float64` and `less_string`, `(a: T, b: T) -> bool` for an `int`, a `float64` (a NaN after every number) and a `string`, and `compare_int` and `compare_string`, `(key: T, element: T) -> int`. A procedure value converts only to its own type (section 3.15), and a generic one is no value (above), so a comparison of any other type is the caller's mistake, at the argument, with no instance's chain: with `bytes` a `[3]u8`, `sort(bytes, less_int)` is `argument 2 of 'sort' has type '(int, int) -> bool', which can't be converted to '(u8, u8) -> bool'`, and a view of `u8`s, like one of `s64`s, needs a comparison of its own type. A comparison through pointers, `(a: *int, b: *int) -> bool`, is one of another type too. `binary_search`'s key is of its own type, so a struct is found by a field, `(key: int, element: Person) -> int`. `K` is the key's type, or `compare`'s when the key is untyped (above), so `binary_search(people, 41, age_is)` searches by an `int`; a string literal is a `string`, so `binary_search(numbers, "x", compare_int)` is `argument 3 of 'binary_search' has type '(int, int) -> int', which can't be converted to '(string, int) -> int'`, at `compare_int`.

```rig
#import "Basic";

main :: () {
    names := string.["pear", "fig", "apple"];
    sort(names, less_string);
    index, found := binary_search(names, "fig", compare_string);
    print("{} {} {}\n", names, index, found);
}
```

```text
["apple", "fig", "pear"] 1 true
```

```rig error
#import "Basic";

larger :: (a: $T, b: T) -> bool { return a > b; }

main :: () {
    bytes := u8.[3, 1, 2];
    sort(bytes, less_int);
    numbers := int.[3, 1, 2];
    sort(numbers, larger);
}
```

```text
example.rig:7:17: error: argument 2 of 'sort' has type '(int, int) -> bool', which can't be converted to '(u8, u8) -> bool'
        sort(bytes, less_int);
                    ^
example.rig:9:19: error: 'larger' is generic; call it, or wrap one instance in a procedure
        sort(numbers, larger);
                      ^
```

Its hash tables, in `table.rig`, are one generic struct (section 3.23), `Table :: struct (K: Type, V: Type)`, of the keys' type and the values', its fields `count`, `removed`, `capacity`, `entries: *Table_Entry(K, V)` and `allocator`, each entry a `Table_Entry :: struct (K: Type, V: Type)` of the key's hash, its state, the key and the value. Each operation is one procedure over every instance: `table_init :: (table: *Table($K, $V), allocator: Allocator = context.allocator)`, `table_set :: (table: *Table($K, $V), key: K, value: V, loc: Source_Code_Location = #caller_location) -> *V`, `table_find :: (table: Table($K, $V), key: K) -> *V`, `table_remove :: (table: *Table($K, $V), key: K, loc: Source_Code_Location = #caller_location) -> bool`, `table_entry :: (table: Table($K, $V), index: int) -> bool, K, *V` and `table_free :: (table: *Table($K, $V), loc: Source_Code_Location = #caller_location)`, with the probe they share, `table_probe :: (table: Table($K, $V), key_hash: u64, key: K) -> int, int`, and `table_set`'s growing, `table_make_room :: (table: *Table($K, $V), loc: Source_Code_Location) -> *Table_Entry(K, V)`, which returns the old entries for the set to give back at its end, once its key has been compared and copied, so a string key may view bytes inside one of the table's own values. `K` and `V` come from the table, so a key and a value convert to them as any argument does: `table_set(*ages, "ada", 36)` sets an `int`, while `table_set(*ages, 5, 1)` is `argument 2 of 'table_set' has type 'int', which can't be converted to 'string'`. A value is set by value, so it may be read from the table itself, and found as a `*V`, valid until the table's next set or free. A zeroed table needs no `table_init`: its first set takes `context.allocator` and keeps it, as a zeroed resizable array does (section 3.17), and `table_init` only chooses another. A key is hashed by `hash :: (key: $T) -> u64`, the 64-bit FNV-1a hash of a string's bytes or of any other key's `size_of(T)` bytes as memory holds them, and compared with `==` (section 5.6), so a key is a string, an integer, an enum, a flags one too (section 3.18), or a pointer, the types whose equal values have equal bytes, a string's being those its view gives: a float's `0.0` and `-0.0` are equal with different bytes, and a struct's padding may differ between equal values. `hash_takes :: (info: *Type_Info) -> bool` says which types those are, and `Table`'s `#modify` and `hash`'s both call it (section 7.12), refusing any other: `Table`'s at the type as written, used or not, and `hash`'s at the call.

```rig
#import "Basic";

Mode :: enum { A; B; C; }

main :: () {
    ages: Table(string, int);
    table_set(*ages, "ada", 36);
    table_set(*ages, "alan", 41);
    for 0..ages.capacity - 1 {
        used, name, age := table_entry(ages, it);
        if used { print("{} {}\n", name, age.*); }
    }
    names: Table(Mode, string);
    table_set(*names, .A, "first");
    table_set(*names, .C, "third");
    for 0..names.capacity - 1 {
        used, mode, name := table_entry(names, it);
        if used { print("{} {}\n", mode, name.*); }
    }
    print("{} {}\n", table_find(names, .B) == null, ages.count + names.count);
    table_free(*ages);
    table_free(*names);
}
```

```text
alan 41
ada 36
A first
C third
true 4
```

```rig error
#import "Basic";

main :: () {
    t: Table(float64, int);
    h := hash(1.5);
}
```

```text
example.rig:4:8: error: 'Table' refused K = float64, V = int: a table's key is a string, an integer, an enum or a pointer
        t: Table(float64, int);
           ^
example.rig:5:10: error: 'hash' refused T = float32: hash takes a string, an integer, an enum or a pointer
        h := hash(1.5);
             ^
```

### 7.12 #modify

```ebnf
ProcDecl   = identifier "::" Signature ( { "#c_call" | "#no_abc" } [ "#modify" Block ] Block | ... ) .
StructDecl = identifier "::" ( "struct" [ "(" StructParam { "," StructParam } ")" [ "#modify" Block ] ] | "union" )
             "{" { FieldDecl } "}" .
```

A generic procedure (section 7.11) or a generic struct (section 3.23) may carry a block of code, Jai's `#modify`, written after the procedure's signature and its `#no_abc` (a generic is never `#c_call`, section 7.11), right before its body, or after the struct's parameters, right before its fields:

```rig fragment
sum :: (values: []$T) -> T #modify { return T != string, "sum needs numbers"; } {
    total: T;
    for values { total += it; }
    return total;
}

Box :: struct (T: Type) #modify { if T == u8 { T = int; } return true; } { v: T; }
```

The block is code that runs while compiling, before an instance is made, to check the bindings a use gives, or to change them: `sum` refuses to sum strings, and `Box` gives `u8` the instance of `int`, so `Box(u8)` is `Box(int)`.

**Where it may be written.** On a procedure that isn't generic, after a struct with no parameters, or after `union` or `union #tagged`, it is `#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { ... }`, at the `#modify`. A second one is `'#modify' is written twice`, at it, and any other directive after the block, where the body's `{` goes, `expected '{', found directive` (a `#load` there is `#load can only be at the top level`, an `#import` `#import can only be at the top level`, as after a signature). Anywhere else, `#modify` is the error for what was expected there, as `#type` is (section 2.7): `x := #modify;` is `expected an expression, found directive`. Each gives the declaration up, or in a body the statement (section 9.2).

**The block is the generic's own code.** It is checked once, whether any use asks for an instance or not, as the generic's code and in no instance, in the scope of its generic's file, whose names it sees (section 7.11), so its mistakes are said once, with no instance's chain (section 7.11): the first time a use asks for an instance, or else in the generic's turn among the bodies. A generic whose block has a mistake, or reaches code that has one, makes no instance, and its uses say nothing more. The block is a procedure of its own, named `#modify`, with no parameters: it may call procedures, which are checked as any, but not `main` (`main is where the program starts; #modify can't call it`, at the `#modify`), and what it reaches must have no mistakes, as for a `#run` (section 7.8). It decides its generic's instances, so it can't use its own generic, nor can code it reaches: `loop :: (v: $T) #modify { loop(1); return true; } { }` is `'loop' can't be used in its own #modify, which decides its instances`, at the inner use, the block's mistake. That holds whichever is checked first, the block or the code it reaches: with `helper :: () { f(true); }` declared before `f :: (v: $T) #modify { helper(); return true; } { }`, it is said at `f(true)` too. Code the block reaches includes the declarations it names, so it holds through them, whichever is worked out first: with `BI :: Box(int);`, a `b: BI;` in `Box`'s block is said at `Box(int)`, and reading a global `gx: Box(u8);` there is said at its `Box(u8)`. It is said once, however many such declarations the block reaches: with `A :: B;` and `B :: size_of(Box(int));`, a block that reads both, while `A` is worked out, says it once, at `Box(int)`. A circle of the block's own, one that doesn't run through a use of its generic, is said as anywhere: a block that reads `A`, with `A :: B;` and `B :: A;`, is `'A' is defined in terms of itself` (section 4.8). A use in a top-level `#if`'s condition would run the block before the program is checked, so for now it is `a top-level #if's condition can't run code while compiling, for now`, at the use, and makes no instance, as a `#run` there is (section 4.9). It doesn't check the block, which may name what a top-level `#if` declares: a later use, or the generic's turn among the bodies, does. A `#run` in the block is code of its own, run by itself, so a type written in it is no value there, as anywhere: `t := #run int;` is `'int' is a type, not a value`. It runs while the block is checked, before the block does, so the block's variables don't exist in it yet: `s := #run type_info(T).size;` is `#run can't use 'T': it's a local, which doesn't exist while compiling`, as for any local (section 7.8), and so is `k := #run (T == int);`, since no `T` exists there to compare.

**Its variables** are the generic's type and constant parameters, in its order: `$T` and `$N: int` of a procedure, and those its parameters' instances declare (`Ring($T, $N)`), or a struct's `T: Type` and `N: int`. A type parameter is a variable of type `Type`, a constant one a variable of its constant's type, and the block may assign them (`T = int;`). They are declared in the block's own scope, so a local can't take their names there (`'T' is already declared at PATH:L:C`), though an inner block's may hide them. A procedure's other parameters are not in it: no call's arguments exist when it runs, so `return values.count > 0;` is `unknown identifier 'values'` (or means the top-level `values`, if there is one).

**Types as values.** In the block a type written where a value goes (section 5.20) is a value of type `Type` wherever a value goes: `T = s64;`, `t := int;`, `x: Type = Pair(int, int);`. A local may be of type `Type`, as its whole type, with a value: `t: Type;` and `t: Type = ---;` are `a variable of type 'Type' needs a value, as in t := int;`, at its name, and `[]Type`, `*Type` and the like are `'Type' only names types while compiling; a *Type_Info describes one at run time` (section 3.1). `==` and `!=` compare a `Type` value with another, a variable's or a written type, when the block runs: no constant, so `#if T == int` is `the condition of '#if' must be known while compiling`, and an `if` is what decides on it; two written types still compare while compiling (section 5.20). A variable of type `Type` holds a type only when the block runs, so no type is written of it: `x: T;`, `size_of(T)` and `[]T` are `'T' is a variable of type 'Type', not a type; type_info(T) describes it, as in type_info(T).size`, at the name. Its description is what says what the type is: `type_info(T)` is the description of the type `T` holds, read when the block runs (section 5.19); its argument is where a type goes, so after `int := u8;` a built-in type's name there still means the type, `type_info(int)` describing `int`. It has no address, `*T` being `can't take the address of 'T': it's a 'Type'`, and no `Any` holds it, `print("{}", T)` being `a value of type 'Type' can't be an 'Any'; type_info(T) describes the type`, at the value. No instance of a generic takes one either, since a type exists only while compiling: with `g :: (v: $U) -> int`, `g(T)` and `g(int)` are `a value of type 'Type' can't be an argument of 'g'; type_info(T) describes the type`, at the argument, and with `h :: ($U: Type) -> int`, `h(int)` binds `U` as anywhere, but `h(T)` is `argument 1 of 'h' must be known while compiling, for '$U: Type'`. So is a generic struct's instance written as a value: with `Box :: struct (T: Type)`, `b := Box(T);` is `argument 1 of 'Box' must be known while compiling, for 'T: Type'`, at `T`. Any other use of it is said as for any value of its type: `T = 5;` is `a value of type 'int' doesn't convert to 'Type' implicitly`, `T + 1` `'+' needs numbers, not 'Type'`.

**Its returns.** The block returns a `bool`, whether the instance may be made, and may add a message, a `string`, saying why not: `return T != string, "sum needs numbers";`, or `return true;`, whose message is empty. Any other count of values is `a #modify block returns a bool, and may add a message, as in return T != string, "sum needs numbers";`, at the `return`. So is one value that is a call with several results: with `verdict :: (ok: bool) -> bool, string`, `return verdict(T != string);` is that error too, and so is `return #run verdict(true);`, since a call in a `return`, or a `#run` of one, is one value, its first result (section 6.10), so its message would be lost: a procedure that returns two values refuses such a return too. A block whose end can be reached is `'#modify' must return a bool on every path, and this one reaches its end`, at its `}`.

```rig error
sum :: (values: []$T) -> T #modify {
    t: Type;
    p := *T;
    return values.count > 0;
} {
    total: T;
    for values { total += it; }
    return total;
}

main :: () {
    n := sum(int.[1, 2]);
}
```

```text
example.rig:2:5: error: a variable of type 'Type' needs a value, as in t := int;
        t: Type;
        ^
example.rig:3:11: error: can't take the address of 'T': it's a 'Type'
        p := *T;
              ^
example.rig:4:12: error: unknown identifier 'values'
        return values.count > 0;
               ^
```

**When it runs.** A generic's block runs while its uses are checked, `rig check` included (section 10.1), once for each set of bindings the uses give: the types and constants a call's arguments bind (section 7.11), or the arguments a written type gives a generic struct (section 3.23), before any instance is made of them. A set given again, by any use anywhere, in another file, in a `#run`, in an instance's body or fields, through an alias, `B :: Box(u8);`, or as a literal's type, `Box(u8).{1}`, runs nothing: what the block did with it is kept, the generic's, for the whole program. The block runs where a use first needs an instance, so in the declarations pass for a use in a global's type or a constant's `#run`, or in a body that a `#run` reaches and so checks then (section 7.8). Only a use in a top-level `#if`'s condition can't run it, as above. A check that runs no compile-time code (`rig lsp-check` for an editor that doesn't trust the workspace, section 10.1) checks the block but runs it for no set: it leaves every use that needs an instance of its generic without one, as when the block fails, with nothing said: what needs the instance has no type, and says nothing either.

**What it does.** Its variables start as the set given, and what they hold when it returns `true` is the set the instance is made of: the instance of those bindings, found if a use made it already, made otherwise, and named by them, in a chain line too (section 7.11). So `widen` below gives `u8` and `u16` the instance of `int`, and `widen(cast(u8) 200)` and `widen(5)` both call `widen(T = int)`, one instance. Its result is final: the block isn't run again on its result by itself, and a set it maps to bindings some other set gives makes no new instance. After the block, a call is any call of that instance: its arguments convert to the instance's parameters, so `widen(cast(u8) 200)` passes a `u8` that widens to an `int`, while a `sum` whose block made a `[]u8`'s `T` an `int` is `argument 1 of 'sum' has type '[]u8', which can't be converted to '[]int'`, at the argument, as for any call. A changed constant is the instance's: `ring(0, int)` below returns a `[1]int`.

**Refusals.** When the block returns `false`, no instance is made, and each use that gives that set is refused, at the use, a struct's at the written type's name: `'sum' refused T = string: sum needs numbers`, with the message the block added, or, for an empty one, `'only' refused T = bool`, of `only :: (v: $T) #modify { return T == int; } { }`, the set given written as an instance's bindings are, then the use's chain, when it is in an instance (section 7.11). A use through a named import names the generic as written, `J.sum("a")` being `'J.sum' refused T = string: sum needs numbers` and `b: J.Box(string);` `'J.Box' refused T = string: ...` (section 2.14), while the use's chain, of the instances it is in, names them as declared. It is said at every use that gives the set, and the block still runs once for it. A generic operator (section 7.13) may carry a block too, after its `#no_abc` and `#symmetric`: a use of it is its use, refused at the operator, `'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors`, and the refusal is that use's error, never a reason to choose another declaration. Basic's `Table` and `hash` refuse a key they can't hash this way, as its `abs` and its float functions refuse the types they aren't written for (section 7.11).

**Failures.** A block that fails while it runs, as a `#run` can (section 7.8), is an error at the `#modify`: `#modify failed: runtime error: MESSAGE`, then the calls that led there, innermost first, the outermost the block's own, `in #modify (PATH:LINE:COL)` (section 10.8), then a line naming the instance the set given would have made, `    in 'bad' with T = int, called at PATH:LINE:COL` (a struct's `used at`, section 3.23), and the use's chain. So is a result it can't bake (section 7.8), a variable or the message being a string with a negative count, or with a count but no data: `#modify failed: its result holds a string with a negative count` (`a string with a count but no data`), at the `#modify`, with the same chain line. Either is said once for that set: no instance is made, and no use that gives it says anything more.

**Its world.** The block runs in the compile-time world, as a `#run` does (section 7.8): it may call procedures, print, and read and write the globals every `#run` and every block shares, and what it does, it does once for each set given, so a global the block adds 1 to counts the sets. None of it is the program's: the program has no code of the block's, and its own globals are untouched. A string the block is given is its own copy, kept for the whole compilation: writing through its data changes neither the program's literal nor the use's, and a global the block keeps it in still holds it in later runs. A block may use another generic that has a block of its own: that block is checked, and runs for what this one gives it, while this one is checked, before this one runs. C's `exit`, called by the block's code, ends the compiler as from a `#run` (section 7.8), with the status it gives, `rig check` too: `exit(4)` there ends `rig build` with status 4, and no report (section 10.1).

```rig
#import "Basic";

widen :: (v: $T) -> T #modify {
    if T == u8 || T == u16 { T = int; }
    return true;
} {
    return v;
}

sum :: (values: []$T) -> T #modify { return T != string, "sum needs numbers"; } {
    total: T;
    for values { total += it; }
    return total;
}

ring :: ($N: int, $T: Type) -> [N]T #modify {
    if N < 1 { N = 1; }
    return true;
} {
    r: [N]T;
    return r;
}

say :: ($S: string) -> string #modify {
    if S == "" { S = "none"; }
    return true;
} {
    return S;
}

main :: () {
    print("{}\n", widen(cast(u8) 200) + widen(cast(u8) 100));
    print("{}\n", sum(float.[1.5, 2]));
    print("{}\n", ring(0, int));
    print("{}\n", say(""));
}
```

```text
300
3.5
[0]
none
```

```rig error
sum :: (values: []$T) -> T #modify { return T != string, "sum needs numbers"; } {
    total: T;
    for values { total += it; }
    return total;
}

bad :: (v: $T) #modify {
    a: [2]int;
    i := 5;
    a[i] = 1;
    return true;
} { }

main :: () {
    s := sum(string.["a", "b"]);
    bad(1);
}
```

```text
example.rig:7:16: error: #modify failed: runtime error: index 5 is out of bounds (count 2)
    bad :: (v: $T) #modify {
                   ^
    in #modify (example.rig:10:6)
    in 'bad' with T = int, called at example.rig:16:5
example.rig:15:10: error: 'sum' refused T = string: sum needs numbers
        s := sum(string.["a", "b"]);
             ^
```

**Structs.** A generic struct's block is the same code, its variables the struct's parameters, `T: Type` and `N: int`, and it runs where a written type names an instance (section 3.23), once for each set of arguments given. The instance is the one for the arguments the block leaves, named by them wherever it is written: `Box(u8)` below is `Box(int)`, one type, in a variable's type, a comparison, a generic procedure's parameter, `Box($T)` binding `T = int` from it, a message and its type information (section 3.16). A field's instance inside the struct, `next: *List(T);`, gives the block that instance's own arguments, as any use does, and so does a generic procedure's `Box($T)`, in the signature of the instance its `T` makes. So they name the instance itself only when the block leaves its own result as it is: a `List` whose block makes `u8` a `u16` and `u16` a `u32` makes `List(u8)` the `List(u16)`, whose `next` is a `*List(u32)`, so `first: List(u8) = .{1, *second};`, `second` a `List(u8)`, is `a value of type '*List(u16)' doesn't convert to '*List(u32)' implicitly`. A block should, given the bindings it leaves, leave them as they are. A refusal is said at the written type's name, and a failure's line names the instance the arguments would have made, `used at` the written type, as an instance's chain line does (section 3.23).

```rig
#import "Basic";

Box :: struct (T: Type) #modify {
    if T == u8 { T = int; }
    return T != string, "no strings in a box";
} {
    v: T;
}

Ring :: struct (T: Type, N: int) #modify {
    if N < 1 { N = 1; }
    return true;
} {
    items: [N]T;
}

unbox :: (b: Box($T)) -> T { return b.v; }

main :: () {
    a: Box(u8) = .{200};
    print("{} {}\n", a.v * 2, unbox(a));
    print("{} {}\n", Box(u8) == Box(int), size_of(Ring(int, 0)));
    print("{}\n", (cast(*Type_Info_Struct) type_info(Box(u8))).name);
}
```

```text
400 200
true 8
Box(int)
```

```rig error
Box :: struct (T: Type) #modify { return T != string, "no strings in a box"; } { v: T; }
Pair :: struct (A: Type) { b: Box(A); }

main :: () {
    x: Box(string);
    p: Pair(string);
}
```

```text
example.rig:2:31: error: 'Box' refused T = string: no strings in a box
    Pair :: struct (A: Type) { b: Box(A); }
                                  ^
    in 'Pair' with A = string, used at example.rig:6:8
example.rig:5:8: error: 'Box' refused T = string: no strings in a box
        x: Box(string);
           ^
```

**Types whose layout is under way.** A block holds a type as a handle, which it compares and assigns without looking inside, so it may be given a type still being laid out: with `Wrap :: struct (T: Type) #modify { return T != bool; } { p: *T; }`, `Node :: struct { v: int; w: Wrap(Node); }` is laid out as without the block, 16 bytes, though `Node`'s layout needs `Wrap(Node)`, and so its block's run, before it is done. Only a block that takes `type_info` of a `Type` value, anywhere in it, looks inside types: it has each type it is given described, and so laid out (section 3.16), before it runs, and each type written in it is held as its description too, so described and laid out when the block is checked. Comparing `T` there with a struct whose layout uses the block's generic is a use of the generic in what its block reaches: with `Node :: struct { l: List(int); }` and `List :: struct (T: Type) #modify { x := type_info(T); return T != Node; } { v: int; }`, `List(int)` is `'List' can't be used in its own #modify, which decides its instances`, at the use, said once, whether `Node` or the block is worked out first; without the `type_info` line, the program compiles. Given a `Node` being laid out, a describing block is the same mistake: with `return type_info(T).size > 0;` as `Wrap`'s block, `Node`'s layout needs `Wrap(Node)`, whose block needs `Node` laid out, so `Wrap(Node)` is `'Wrap' can't be used in its own #modify, which decides its instances`, at `Node`'s field. So is a type whose layout uses the very instance the block is deciding: with `Box :: struct (T: Type) #modify { return type_info(T).size >= 0; } { p: *T; }` and `Wrap :: struct (T: Type) { b: *Box(Wrap(T)); v: T; }`, `Box(Wrap(int))` has `Wrap(int)` laid out before its block runs, and that field's `Box(Wrap(int))` is `'Box' can't be used in its own #modify, which decides its instances`, at the field's type, with `Wrap(int)`'s line, `    in 'Wrap' with T = int, used at PATH:L:C`.

**In a `#run`, type information and the debugger.** A use in a `#run`'s code, or in code a `#run` reaches, gives the block its set as any use does, and runs it only when no use gave that set before; the `#run` then calls or holds the instance of the bindings the block left, and its value is baked as any is (section 7.8): `R :: #run make_box();`, for a `make_box :: () -> Box(u8)` returning `.{300}`, is a `Box(int)` holding 300, which no `u8` holds. An instance's description (section 3.16) is its final one: `type_info(Box(u8))` describes `Box(int)`, named `Box(int)`, its parameter an `Any` of `int`'s description, in the program and in a `#run` alike. A block that inspects the type it is given reads the same descriptions: `Fields` below takes only a struct of two fields. The program has no code of the block's, so a debugger never stops in it, and sees only the instances, named by their final bindings, in symbols, frames and debug types (section 10.7): `widen(cast(u8) 3)` and `widen(4)` stop in the one `widen(T = int)`, and a `Box(u8)` shows as a `Box(int)`.

```rig
#import "Basic";

Box :: struct (T: Type) #modify { if T == u8 { T = int; } return true; } { v: T; }

Fields :: struct (T: Type) #modify {
    info := cast(*Type_Info_Struct) type_info(T);
    return info.tag == .STRUCT && info.members.count == 2, "Fields needs a struct of two fields";
} {
    t: T;
}

Vec2 :: struct { x: float; y: float; }

make_box :: () -> Box(u8) { return .{300}; }

R :: #run make_box();

main :: () {
    info := cast(*Type_Info_Struct) type_info(Box(u8));
    print("{} {}\n", info.name, (cast(**Type_Info) info.parameters[0].value_pointer).* == type_info(int));
    print("{} {}\n", size_of(Fields(Vec2)), R);
}
```

```text
Box(int) true
8 {v = 300}
```

### 7.13 Operators

```ebnf
OperatorDecl = "operator" OverloadOp "::" Signature { "#no_abc" | "#symmetric" } [ "#modify" Block ] Block .
OverloadOp   = "+" | "-" | "*" | "/" | "%" | "&" | "|" | "^" | "<<" | ">>" | "==" | "!=" | "<" | "<=" | ">" | ">="
             | "~" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
```

A program may declare operators for its own types: its structs, unions, tagged unions and enums, those of the modules it imports and of Preload (section 2.14) included. An operator is declared at the top level as a procedure is, the keyword `operator` and the operator in place of the procedure's name, and its body is a procedure's, checked, compiled and debugged as one, its names the ones its file sees (section 2.14). An operator is in no scope: whichever module or file declares it, it serves every use in the program, and a `#scope_*` directive doesn't change that:

```rig fragment
Vec2 :: struct { x: float; y: float; }

operator + :: (a: Vec2, b: Vec2) -> Vec2 { return .{a.x + b.x, a.y + b.y}; }
operator - :: (v: Vec2) -> Vec2 { return .{-v.x, -v.y}; }
operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return .{v.x * s, v.y * s}; }
operator += :: (a: *Vec2, b: Vec2) { a.x += b.x; a.y += b.y; }
operator == :: (a: Vec2, b: Vec2) -> bool { return a.x == b.x && a.y == b.y; }

Mode :: enum { A; B; C; }
operator + :: (m: Mode, n: int) -> Mode { return cast(Mode) ((cast(int) m + n) % 3); }
```

**Which operators.** The binary `+ - * / % & | ^ << >> == != < <= > >=`, the unary `-` and `~`, and the ten compound assignments `+= -= *= /= %= &= |= ^= <<= >>=` can be declared. The logical `&& || !`, whose operands are bools, can't, nor indexing, a cast, `.`, `=`, the address `*` or `.*`: after `operator`, any other operator, punctuation or keyword but `:`, `:=`, `::` and `=`, which read as a declaration of the name `operator` and so are `'operator' is a keyword; ...` at the keyword (section 2.6), `operator = :: ...` too, is `'&&' can't be overloaded; the operators that can are + - * / % & | ^ << >> == != < <= > >= ~ and += -= *= /= %= &= |= ^= <<= >>=` (`'['`, `'cast'`, `'.'` for a `.` or a `.*`, ...), at it, and any other token `expected an operator, found identifier 'foo'`. `::` follows the operator (`expected '::', found '('`), and then the signature: anything else after the `::` is `an operator is a procedure, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, at it. An operator is declared at the top level only, a top-level `#if`'s branches included (section 4.9): starting a statement in a body, `operator` is `an operator is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`. `operator` is a keyword (section 2.6). Each mistake gives the declaration up, or in a body the statement (section 9.2), and the recovery takes an operator's declaration wherever it takes a procedure's: in column 1 it ends a body never closed, and later on a line after stray tokens it is still read. A declaration given up on, of an operator that can be declared, says nothing more of the uses it might have served: a use of that operator, one of its operands of a type of the program's own, that no other declaration matches has no type and says nothing, as a call of a broken procedure doesn't (`v * v` beside `operator * :: (a: Vec2, b: Vec2) -> Vec2 #c_call { ... }`); so is a `!=` beside a broken `==`, and an `x op= e` beside a broken `op=` or `op`. An operator with a syntax error in its body is kept, its broken statement given up (section 9.2): its uses find it, and say nothing more either.

**Its directives.** Before its body an operator may have `#no_abc` (section 7.7) and `#symmetric` (below), each once, in either order, then, a generic one, its `#modify` block (section 7.12). It is Rig's own, a procedure the checker calls for a use of its operator, so it takes no `#foreign`, `#compiler`, `#c_call` or `#test`: `an operator takes no '#foreign'` (`'#compiler'`, `'#c_call'`, `'#test'`), at the directive (section 2.7).

**Its parameters are its operands.** A binary operator takes two, `operator + takes 2 parameters, its operands, not 1`; `~` takes one, `operator ~ takes 1 parameter, its operand, not 2`; and `-` one, its negation, or two, its subtraction, `operator - takes 1 parameter or 2, not 3`. A compound assignment takes what it changes, through a pointer, then the value: `operator += takes 2 parameters, what it changes and the value, not 1`, and a first parameter that isn't a pointer is `operator += takes a pointer to what it changes first, as in operator += :: (a: *Vec2, b: Vec2)`, at its type. Each operand is given by the use, so no parameter has a default value (`an operator's parameters take no default value`, at the value), none is a `..T` (`an operator's parameters are its operands, so none is '..'`, at the `..`), and none has a `$` before its name (`an operator's parameters are its operands, so none has '$' before its name; write it in the type, as in operator * :: (v: Vec($N), s: float)`, at the `$`). A parameter's type may declare type parameters, as any procedure's may, which makes the operator generic (section 7.11).

**A type of the program's own.** At least one operand is of a struct, a union, a tagged union or an enum type, an `enum_flags` one or a generic struct's instance included, so the language's own types keep the operators they have: `operator + :: (a: int, b: string) -> int` is `operator + needs a parameter whose type is a struct, a union or an enum, as in operator + :: (a: Vec2, b: Vec2) -> Vec2`, at the keyword. A type declared in Preload or in a module counts as the program's own, `Any` (section 3.16) and `Source_Code_Location` among them: `operator + :: (a: Source_Code_Location, b: int) -> int` and `operator - :: (a: Any) -> int` are allowed. A compound assignment's operands are what its first parameter points at and its second parameter. For a generic operator it is the type as written that counts: `Vec($N)` is a generic struct's instance, but `$T` alone could be any type, so `operator + :: (a: $T, b: $U) -> T` is refused.

**Its results.** A compound assignment returns nothing, changing what its first parameter points at: `operator += returns nothing: it changes what its first parameter points at`, at the first result. Any other operator returns one value, `operator + returns one value, not none` (`not 2`), at the keyword, and a comparison returns a `bool`, as a condition needs: `operator == returns a bool, not 'int'`, at the result.

**No built-in operator replaced.** An enum has its six comparisons built in, and an `enum_flags` type its `|`, `&`, `^`, `~`, `|=`, `&=` and `^=` too (section 3.18), each of which works while compiling. An operator can't replace one: parameters that are an enum's two values under a comparison, `operator < :: (a: Mode, b: Mode)`, a flags type's two under `|`, `&` or `^`, one of it under `~`, or `*Look` and `Look` under `|=`, `&=` or `^=`, are `'Mode' has '<' built in, which an operator can't replace` (`'Look' has '|' built in, ...`), at the keyword. Any other operator may be declared on them, as the example's `+` gives `Mode` one it hasn't: `operator - :: (m: Mode) -> Mode`, `operator | :: (f: Look, n: int) -> Look`, with an `int`, and `operator < :: (m: Mode, f: Look) -> bool`, of two types, are all allowed. A generic operator is refused none of these for the types an instance may have.

**#symmetric.** An operator of two operands of different types, whose order doesn't matter, may be `#symmetric`: `operator * :: (v: Vec2, s: float) -> Vec2 #symmetric` serves its operands in either order, `2 * v` as `v * 2`. Only `+ * & | ^ ==` and `!=` may swap their operands: on any other operator it is `#symmetric is for an operator whose operands may swap, + * & | ^ == or !=, not '-'`. On an operator without two operands, a unary one or a compound assignment, it is `#symmetric is for an operator of two operands`; and on two operands of one type, which would serve the same order swapped, `#symmetric swaps operands of two types, and both of these are 'Vec2'`, a generic's types compared as written but for their `$`, so `Vec($N)` and `Vec(N)` are one. Each is said at the `#symmetric`. After a procedure's signature, `#symmetric` is `#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }`, and a second one `'#symmetric' is written twice` (section 2.7).

**Declared twice.** Two declarations of one operator whose parameters are of the same types, or two generic ones whose types are written alike but for the names of the type and constant parameters they declare, each of one's standing where one of the other's does, are `'operator+(Vec2, Vec2)' is already declared at PATH:L:C`, at the later, naming the earlier's place, the earlier serving on; of one in the program's own files and one in a module's, it is said at the program's, naming the module's, which serves on whichever comes first in load order, so the module's code still means what it says, and so are the `#symmetric` messages below: `(a: Vec($N))` and `(b: Vec($M))` are one, and so are `(a: Vec($N), b: Vec(N))` and `(x: Vec($K), y: Vec(K))`, but `(a: Pair($T, T))` and `(a: Pair($T, $U))` aren't. A `#symmetric` one serves its operands swapped too, so a declaration of those is one as well: `'operator*(float32, Vec2)' is already served by 'operator*(Vec2, float32)', #symmetric, at PATH:L:C`, or, the `#symmetric` one being the later, `'operator*(Vec2, float32)' is #symmetric, so it serves 'operator*(float32, Vec2)', already declared at PATH:L:C`. An operator `-` of one parameter and one of two are different operators. None of these rules is said of a type its signature leaves unknown, a name of a declaration with a syntax error or of one a failed `#load` would have made: the mistake is said once, where it is (section 9.2).

**Its name.** An operator declares no name (section 4.6): it is in no scope, and `operator` is a keyword, so nothing names it, `f := operator+;` and `x := operator+(a, b);` being `expected an expression, found 'operator'`. Once its signature is checked, the operator is named by its parameters' types: `operator`, its operator, and the types in parentheses, as messages name types, with no space after `operator`: `operator+(Vec2, Vec2)`, `operator*(Vec2, float32)` (written `float`, section 3.3), `operator-(Vec2)`, `operator+=(*Vec2, Vec2)`, `operator<(Pair(int, bool), Pair(int, bool))`; a generic one by its types as written, `operator+(Vec($N), Vec(N))`, and each of its instances by its own, `operator+(Vec(2), Vec(2))` (below), which is a declared operator's name when its `#modify` gives the instance that operator's types: with `operator + :: (a: Vec2, b: int)` and `operator + :: (a: Vec2, b: $T)` whose block makes `T` `int`, both are `operator+(Vec2, int)`, and only their symbols tell them apart. Every message about it says that name, `'operator+(Vec2, Vec2)' must return a value on every path, and this one reaches its end`, and so do the debugger (section 10.7) and the interpreter's frames (section 10.8), with its types written as the debugger names them, as an instance's are (section 7.11): a module's type after its module's name and `::`, and a repeated `#scope_file` type with its `$2`, so an operator over each of two files' `#scope_file` `Box`es, `operator+(Box(int), int)` both in messages, are `operator+(Box(int), int)` and `operator+(Box$2(int), int)` there. Its symbol (section 10.7) is `operator$`, a word for its operator, `$`, and its name's types, the spaces dropped and every byte but a letter, a digit and `_` made `$`: `operator$add$Vec2$Vec2`, `operator$sub$Vec2`, `operator$add_assign$$Vec2$Vec2`. The words are `add sub mul div mod and or xor shl shr eq ne lt le gt ge compl`, a compound assignment's being its binary operator's followed by `_assign`. No name has a `$`, and no procedure can be named `operator`, so no other procedure's symbol, nor any generic instance's (section 7.11), is an operator's. Two operators of one scope whose symbols would be one, `operator+(*[]int, Vec2)` and `operator+([]*int, Vec2)`, are told apart by `$2` after the later's, or the next number that no other has. A module's operator has its module's name and a `.` before its symbol, as each of a module's declarations has (section 10.7): two modules' `operator+(Color, Color)`, each on its own `Color`, are `json.operator$add$Color$Color` and `paint.operator$add$Color$Color`, and a debugger names each in its module's namespace, its types after their module's name, cdb's `json::operator+(json::Color, json::Color)`.

```rig error
Vec2 :: struct { x: float; y: float; }
Mode :: enum { A; B; }

operator + :: (a: Vec2) -> Vec2 { return a; }
operator < :: (a: Mode, b: Mode) -> bool { return true; }
operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return v; }
operator * :: (s: float, v: Vec2) -> Vec2 { return v; }
operator - :: (a: Vec2, b: Vec2) -> Vec2 { }

main :: () { }
```

```text
example.rig:4:1: error: operator + takes 2 parameters, its operands, not 1
    operator + :: (a: Vec2) -> Vec2 { return a; }
    ^
example.rig:5:1: error: 'Mode' has '<' built in, which an operator can't replace
    operator < :: (a: Mode, b: Mode) -> bool { return true; }
    ^
example.rig:7:1: error: 'operator*(float32, Vec2)' is already served by 'operator*(Vec2, float32)', #symmetric, at example.rig:6:1
    operator * :: (s: float, v: Vec2) -> Vec2 { return v; }
    ^
example.rig:8:44: error: 'operator-(Vec2, Vec2)' must return a value on every path, and this one reaches its end
    operator - :: (a: Vec2, b: Vec2) -> Vec2 { }
                                               ^
```

**Which uses call one.** A use of a binary operator, or of the unary `-` or `~`, lets the built-in operator have its operands first when it takes them: a comparison of types (section 5.20), a tag test, `s == .circle` (section 3.20), an enum's comparisons, of two of its values or of one and a `.NAME` under `==` and `!=`, and a flags type's `|`, `&` and `^` with a value of its type, the constant `0` or a `.NAME`, its comparisons and its `~` (section 3.18). So these stay what they are, constants of constants, deciding `#if`s, whatever is declared. Otherwise, when one of its operands is typed and of a struct, a union, a tagged union or an enum type, and the operator has a declaration with as many parameters as the use has operands (for `!=`, a declaration of `==` too, which `!=` is worked out from), the use calls the declaration that matches its operands, if one does. An untyped constant, a `.NAME`, a `.{...}` or `null` never makes it look for one: `.{1, 2} + .{3, 4}` is still `this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}`. With none matching, the built-in operator takes the operands and says what it says without one: `'+' needs numbers, not 'Vec2'`. A tag test is the built-in's whatever is declared: `s == .NAME` of a tagged union always tests its tag, so a `.NAME` it has no member of is `'Shape' has no member 'other'`, even beside an `operator == :: (s: Shape, m: Mode)` whose `Mode` has an `other`. `&&`, `||`, `!`, the address `*` and a switch's cases (section 6.14) never call one.

**Choosing one.** A declaration matches when each operand matches its parameter, in order: a typed operand only the parameter's own type, never one it would convert to, so an `s32` doesn't match a `float32`, a `u8` an `int`, nor a `*Player` a `*Entity` (section 3.21); an untyped integer constant an integer or float type, and an untyped float a float type; a `.NAME` an enum it is a member of, or a tagged union's member that holds nothing; a `.{...}` a struct or a union, a `.[...]` an array or a view, and `null` a pointer or a procedure type. The match is exact when each untyped constant is at its default type, `int` or `float32` (section 3.12), and no operand waits for a type; it converts otherwise. An exact match beats one that converts: with `operator * :: (v: Vec2, s: int)` declared beside the example's, `v * 2` calls it and `v * 2.5` calls `operator*(Vec2, float32)`. Two or more left equal are `'*' of 'Vec2' and 'int' matches 2 operators equally: 'operator*(Vec2, s32)' at PATH:L:C and 'operator*(Vec2, float32)' at PATH:L:C`, at the operator, naming each, in declaration order, at its keyword, and the operands' types as messages name them, an untyped integer's `int`, and an operand that waits for a type by what it is, `'.{...}'` for a `.{...}` or a `.[...]`, `'.NAME'` and `'null'` (`'-' of 'Vec2' matches ...` for a unary one); the use then has no type. Chosen, each operand converts to its parameter's type as an argument does, so `v * 300` with only `operator * :: (v: Vec2, s: u8)` is `300 doesn't fit in 'u8'`, and `v + .{3, 4}` makes the literal a `Vec2`. The use is then a call of the operator: its value is the operator's result, a temporary as a call's is, so `(a + b).x`, `-(a + b) * 2`, `f(a + b)` and `print("{}", a + b)` work as with any call. A declaration refused for one of its own mistakes above is never chosen, nor is one whose parameter's type is unknown, its mistake said (`operator * :: (v: Vec2, s: Nope)`); a use one of them would have served, no other declaration matching, has no type and says nothing more, as a call of a procedure with a mistake in its signature doesn't: beside a refused `operator == :: (a: Vec2, b: Vec2) -> int`, `a == b`, `a != b` and `if a == b { }` say nothing. A mistake of a struct the signature lays out, a field's unknown type, is that struct's own, and the operator is chosen as any other, as a procedure whose parameter is of that struct is called. Choosing lays out a parameter's type only for a declaration whose parameters' types, read by their names, an alias's as the type it names, may take the operands, and a result's type only for one that matches, none that may be chosen matching better: any other is passed over unchecked, so a `#run` in a struct's array count, or in a constant the count reads, may use an operator beside one that takes that struct, or returns it.

**#symmetric and !=.** A `#symmetric` operator also serves its operands swapped when the order written doesn't match: `2 * v` calls `operator*(Vec2, float32)` with `v` first. A `!=` with no `!=` declared that matches calls the `==` that matches, and gives the opposite: `a != b` is `!(a == b)`.

**Order and precedence.** A declared operator has its built-in operator's precedence and associativity (section 5.2), and its operands are worked out left to right, each once, then its procedure is called, `#symmetric` or not, a `!=` worked out from `==` too (section 5.18): `next() * v` works out `next()` before `v`, though `v` is passed first.

**Never a constant.** A use calls a procedure, so it is never a constant (section 5.9), even of constants: with `A :: Vec2.{1, 2};`, `X :: A + A;` is `the value of constant 'X' isn't known while compiling` (section 4.2), and a body's `#if A == A { }` is `the condition of '#if' must be known while compiling`. A `#run` works one out while compiling (section 7.8): `X :: #run (A + A);` is a `Vec2` constant, `R :: #run (Mode.A + 2);` a `Mode` one, and `#if #run (A == A) { }` decides. A top-level `#if`'s condition can't run code (section 4.9): there, a use whose typed operand is of a struct, a union, a tagged union or an enum type, the operator having a declaration of its operands' count (for `!=`, `==` having one too), is `a top-level #if's condition can't run code while compiling, for now`, at the operator, and an operator declared in a top-level `#if`'s branch isn't known, so a use only it would serve says what the built-in operator says. No use is a statement either: `a + b;` is `only a call can be a statement, for now` (section 6.3).

**The context.** An operator is a procedure that takes the context (section 7.10), so a `#c_call` body's use outside its pushes is `'operator+(Vec2, Vec2)' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`, at the operator.

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

operator + :: (a: Vec2, b: Vec2) -> Vec2 { return .{a.x + b.x, a.y + b.y}; }
operator - :: (v: Vec2) -> Vec2 { return .{-v.x, -v.y}; }
operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return .{v.x * s, v.y * s}; }
operator == :: (a: Vec2, b: Vec2) -> bool { return a.x == b.x && a.y == b.y; }

Mode :: enum { A; B; C; }
operator + :: (m: Mode, n: int) -> Mode { return cast(Mode) ((cast(int) m + n) % 3); }

main :: () {
    a := Vec2.{1, 2};
    b := a + .{3, 4};
    print("{} {} {}\n", b, 2 * a, -(a * 3));
    print("{} {} {}\n", a == b, a != b, (a + a).y);
    print("{} {}\n", Mode.B + 1, Mode.C + 1);
}
```

```text
{x = 4.0, y = 6.0} {x = 2.0, y = 4.0} {x = -3.0, y = -6.0}
false true 4.0
C A
```

```rig error
Vec2 :: struct { x: float; y: float; }

operator * :: (v: Vec2, s: s32) -> Vec2 { return v; }
operator * :: (v: Vec2, s: float32) -> Vec2 { return v; }

main :: () {
    v := Vec2.{1, 2};
    w := v * 2;
    n: u8 = 2;
    x := v * n;
}
```

```text
example.rig:8:12: error: '*' of 'Vec2' and 'int' matches 2 operators equally: 'operator*(Vec2, s32)' at example.rig:3:1 and 'operator*(Vec2, float32)' at example.rig:4:1
        w := v * 2;
               ^
example.rig:10:12: error: '*' needs numbers, not 'Vec2'
        x := v * n;
               ^
```

**Compound assignment.** `x op= e;` whose `x` or `e` is typed and of a struct, a union, a tagged union or an enum type looks for a declared operator as a binary use does, but for what a flags value's `|=`, `&=` and `^=` take built in, which stays built in (section 3.18). First it calls the `op=` whose parameters match `*x` and `e`, as `operator += :: (a: *Vec2, b: Vec2)` matches `a += b`: the statement is that call, given `x`'s address. With none matching, it is `x = x op e;`, calling the `op` that matches `x` and `e`, chosen as for a use of `op`, a `#symmetric` one's swapped order too (a declared `op=` has none): `x`'s place is worked out once, `x` read there, and the result stored back, so it must be of `x`'s type exactly, not one that converts to it, `'+=' needs an operator that returns a 'Vec2', and 'operator+(Vec2, float32)' returns a 'float32'`, at the `+=`. `x` may be a number: with `operator + :: (f: float, v: Vec2) -> float`, `f += v` is `f = f + v`. With neither matching, the built-in operator says what it says (section 6.4): `'/=' needs numbers, not 'Vec2'`. Two declarations matching equally, in either step, are said as for any use, `x` named by its own type in both: `'+=' of 'Vec2' and 'int' matches 2 operators equally: ...`. Either way `x`'s place is worked out first, then `e`, then the operator is called (section 5.18), so `items[pick()] += d` calls `pick` once, before `d` is worked out.

```rig
#import "Basic";

Vec2 :: struct { x: float; y: float; }

operator + :: (a: Vec2, b: Vec2) -> Vec2 { return .{a.x + b.x, a.y + b.y}; }
operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return .{v.x * s, v.y * s}; }
operator -= :: (a: *Vec2, b: Vec2) { a.x -= b.x; a.y -= b.y; }

main :: () {
    points: [2]Vec2 = .[.{1, 2}, .{3, 4}];
    total: Vec2;
    for points { total += it; }
    total *= 2;
    points[1] -= .{1, 1};
    print("{} {}\n", total, points[1]);
}
```

```text
{x = 8.0, y = 12.0} {x = 2.0, y = 3.0}
```

```rig error
Vec2 :: struct { x: float; y: float; }

operator + :: (a: Vec2, b: float) -> float { return a.x + b; }

main :: () {
    v := Vec2.{1, 2};
    v += 1.5;
    v /= v;
}
```

```text
example.rig:7:7: error: '+=' needs an operator that returns a 'Vec2', and 'operator+(Vec2, float32)' returns a 'float32'
        v += 1.5;
          ^
example.rig:8:7: error: '/=' needs numbers, not 'Vec2'
        v /= v;
          ^
```

**Generic operators.** An operator whose parameters' types declare type or constant parameters is generic (section 7.11), and serves every type its patterns take: `operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N)` adds two `Vec(2)`s, and two `Vec(3)`s. A use binds its parameters from its operands as a call binds them from its arguments, `N` through `Vec($N)` from an instance's constant (section 7.11), and an untyped constant at a `$T` that no typed operand fixes gives it its default type, `int` or `float32`, as when nothing typed fixes it at a call. The declaration then matches when each typed operand is exactly its parameter's type with the bindings put in, so `Vec(2) + Vec(3)` matches no `(a: Vec($N), b: Vec(N))`, and says what the built-in operator says, `'+' needs numbers, not 'Vec(2)'`; and when each untyped constant, `.{...}`, `.[...]`, `.NAME` or `null` converts to its parameter's type, as above, but at a `$T`, where a `.{...}`, a `.[...]`, a `.NAME` or `null` gives it no type and matches nothing. A part of a pattern that is an expression, other than an integer or a constant parameter's name of the type the struct takes there, `Vec(N + 1)`, or an `int` parameter's name where the struct takes a `u8`, is worked out only in the instance, so it isn't compared: the argument's conversion says a mismatch once the operator is chosen, as at a call. An untyped constant that gives a `$T` its default type matches exactly; at a `$T` a typed operand fixes, it converts to that type as above, exactly only when that is its default type. At the best rank, a declaration that isn't generic beats a generic one: with `operator + :: (a: Vec(2), b: Vec(2)) -> Vec(2)` declared too, `a + a` of two `Vec(2)`s calls it, and the generic makes no instance for them. Two generics left equal are ambiguous, each named as written: `'+' of 'Vec(2)' and 'Vec(2)' matches 2 operators equally: 'operator+(Vec($N), $T)' at PATH:L:C and 'operator+($T, Vec($N))' at PATH:L:C`.

The use of the generic chosen calls its instance for the bindings, one per set program-wide, as a generic procedure's calls do: every `Vec(2) + Vec(2)`, in any file, in a `#run` or in an instance's body, calls one `operator+(Vec(2), Vec(2))`. An instance is named by its parameters' types, as its declaration is by its types as written, not by its bindings (section 7.11), and its symbol is read from that name: `operator$add$Vec$2$$Vec$2$`. A mistake in its body is followed by its chain line, which names the generic as written and the use, at the operator: `    in 'operator-(Vec($N), Vec(N))' with N = 2, called at PATH:L:C`. A generic operator may carry a `#modify` block (section 7.12), written after its `#no_abc` and `#symmetric`, which runs once for each set of bindings its uses give, before the instance is made: a refusal is said at the use's operator, `'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors`, and is that use's error, never a reason to choose another declaration.

```rig
#import "Basic";

Vec :: struct (N: int) { v: [N]float; }

operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N) #modify { return N > 0, "no empty vectors"; } {
    r: Vec(N);
    for 0..N-1 { r.v[it] = a.v[it] + b.v[it]; }
    return r;
}
operator * :: (a: Vec($N), s: float) -> Vec(N) #symmetric {
    r: Vec(N);
    for 0..N-1 { r.v[it] = a.v[it] * s; }
    return r;
}

main :: () {
    a: Vec(2) = .{.[1, 2]};
    b: Vec(3) = .{.[1, 2, 3]};
    print("{} {}\n", a + a, 2 * b);
}
```

```text
{v = [2.0, 4.0]} {v = [2.0, 4.0, 6.0]}
```

```rig error
Vec :: struct (N: int) { v: [N]float; }

operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N) #modify { return N > 0, "no empty vectors"; } { return a; }

main :: () {
    z: Vec(0);
    y := z + z;
    a: Vec(2);
    b: Vec(3);
    c := a + b;
}
```

```text
example.rig:7:12: error: 'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors
        y := z + z;
               ^
example.rig:10:12: error: '+' needs numbers, not 'Vec(2)'
        c := a + b;
               ^
```

**In a `#run` and in a debugger.** An operator is a procedure wherever its use runs, so a `#run`'s code (section 7.8) and a `#modify` block's (section 7.12) may use operators, which the interpreter calls as it calls any procedure, a generic one's instance too, each operand worked out once and in order as compiled. A run that fails inside one names its frame by the operator's name, `    in operator/(Money, int) (PATH:L:C)` (section 10.8), so the frame says which of the program's `/`s it was, unless a generic one's instance has a declared operator's name (above), when the two frames read alike. In a debugger each operator is a procedure under its name too, a generic one's instances each under their own, `operator-(Vec(2), Vec(2))`, listed, stopped in and shown in a backtrace by that name: gdb's `break 'operator*(Vec2, int)'` and cdb's `bp @!"operators!operator-(Vec(2), Vec(2))"`, with the quirks each has with some of the names (section 10.7); a name an instance shares with a declared operator (above) is the name of both, gdb's `break 'operator+(Vec2, int)'` setting one on each.

```rig error
Money :: struct { cents: int; }

operator / :: (m: Money, n: int) -> Money { return .{m.cents / n}; }

zero :: () -> int { return 0; }

X :: #run (Money.{100} / zero());

main :: () { }
```

```text
example.rig:7:6: error: #run failed: runtime error: division by zero
    X :: #run (Money.{100} / zero());
         ^
    in operator/(Money, int) (example.rig:3:62)
    in #run (example.rig:7:6)
```

### 7.14 #test

```ebnf
ProcDecl = identifier "::" Signature ( { "#c_call" | "#no_abc" | "#test" } [ "#modify" Block ] Block | ... ) .
```

A procedure with `#test` after its signature, among its `#c_call` and `#no_abc` in any order, is a **test**: code that checks other code, which `rig test` (section 10.1) finds, runs and reports, so that a program keeps its tests beside the code they test and no list of them. A test takes one parameter, a `*Test_State`, the state of the test that is running, through which its checks record their failures, and returns nothing. `Test_State` and the checks, `expect_equal` below, are those of Testing, the module that ships with rig (section 2.14):

```rig
#import "Basic";
#import "Testing";

add :: (a: int, b: int) -> int { return a + b; }

test_add :: (t: *Test_State) #test {
    expect_equal(t, add(2, 2), 4);
    expect(t, add(-1, 1) == 0, "add cancels out");
}

main :: () {
    print("{}\n", add(2, 2));
}
```

The program prints:

```text
4
```

`rig build` checks `test_add` and leaves it out of the executable, so the program's `main` is all there is to run; `rig test` builds a program of its own from the tests (Which tests run, below), and runs it.

- **The signature.** A test is a procedure with a body of Rig's own, taking exactly one parameter, a `*Test_State`, and no result, whose name is the test's. Each refusal is said once, at the `#test` unless it is said otherwise. A generic procedure is `a test can't be generic`. `#c_call` on a test is `a test is Rig's own: it takes no '#c_call'`. `#foreign` and `#compiler` have no body to be a test's, `a test has a body: it takes no '#foreign'` (`'#compiler'`), and an operator takes no `#test` (section 2.7). The program's `main` can't be a test, `'main' can't be a test: it's where the program starts`. Any other parameters or results, none or a variadic one included, are `a test takes one parameter, a *Test_State, and returns nothing`, at the procedure's name; and a parameter of another type is `a test's parameter is a *Test_State, Testing's, not a '*int'`, at the type, which names the type given. A `Test_State` that isn't Testing's, one a program declares of its own, is refused so too, `not a '*Test_State'`. The `Test_State` that a test's own file sees is the one it is checked against, as any type's name is looked up (section 2.14), so a file with a test imports `Testing` itself, as it imports `Basic`; where it sees no `Test_State`, a test is `unknown type 'Test_State'`.
- **Where a test is.** A test may be in any scope: the program's, a module's, `#scope_file` or `#scope_module` (section 2.14). `rig test` reaches it wherever it is.
- **Only `rig test` runs a test.** A test can't be called or used as a value, in code that runs when the program does, in a `#run` (section 7.8) or in a constant: `'test_add' is a test (#test): only rig test runs it`, at the name. So a test never runs twice, and nothing in a program reaches one. What several tests share goes in procedures that aren't tests, and a list of tests kept by hand, which Testing's `run_tests` also takes, holds procedures that aren't tests too.

```rig error
#import "Testing";

test_add :: (t: *Test_State) #test { }

test_none :: () #test { }

main :: () {
    f := test_add;
    test_add(null);
}
```

```text
example.rig:5:1: error: a test takes one parameter, a *Test_State, and returns nothing
    test_none :: () #test { }
    ^
example.rig:8:10: error: 'test_add' is a test (#test): only rig test runs it
        f := test_add;
             ^
example.rig:9:5: error: 'test_add' is a test (#test): only rig test runs it
        test_add(null);
        ^
```

- **What `rig build` does.** `rig build` and `rig check` check a test as they check any procedure, so a test can't rot unseen, and `rig build` leaves it out of what it lowers (section 10.2): the executable holds the code of no `#test` procedure, and none of an instance of a generic procedure (section 7.11) that only tests use, an instance a test makes, or one that another such instance makes. A procedure that isn't generic and that only a test calls is in the program as any procedure is, called or not.
- **Which tests run.** `rig test` runs the tests of the code the project's programmer wrote (section 10.1): those of the program's own scope, its main file and every file it loads, and those of the project's modules that the program imports, directly or not: the project's own module and the modules in the project's `modules` directory that aren't libraries. Never those of a library or of a module that ships with rig. `rig test` of one module (section 10.1) runs that module's tests alone. A module's tests are named with the module's name first, `geo.test_area`, the program's by their names alone, and two tests with one name, `#scope_file` tests of two files, say, are each named by their file's path before the name, `PATH:NAME`, the path relative, with `/` between its names on every system: a program's from the project's directory, `sub/a.rig:test_x`, and a module's from the module's directory, after the module's name, `geo.extra.rig:test_hidden` beside `geo.module.rig:test_hidden`.
- **The test program.** `rig test` makes a `main` of its own, which passes the tests to the runner and takes the place of the program's: that `main` is never called by the test program, and a program with no `main` is no error there (section 7.4). It is still the program's `main` to the rules of sections 3.15, 7.4, 7.6, 7.8 and 7.12, so `rig test` accepts and refuses what `rig build` does: it starts with `default_context` whatever it's marked, `#c_call` included, it can't be a value or be called by a `#run` or a `#modify`, and it must have a body, take no arguments and return nothing. The runner is the `test_main` of the `Testing` module that the program's own files and the project's own modules import, the same one for all of them (section 2.14): a library's own `#import "Testing"` may find another, which is never used, and a project's own `Testing` takes the place of rig's, its runner included. That module declares three names, which `rig test` relies on: `Test_State`; `Test`, a struct of a `name: string` and a `body: (*Test_State)`; and `test_main :: (tests: []Test)`, which reads the filter, runs the tests, prints, and ends the program with the status that tells how they went (section 10.1). One that lacks any is `rig test needs Testing's test_main, Test and Test_State; PATH has no 'test_main'` at the main file's line 1, column 1, PATH being the module's file and the name the first of the three it lacks. Testing's `run_tests :: (tests: []Test) -> Test_Results` and `assert_all_passed` serve a program's own `main` or `#run`, with a list of its own.

**Testing** has the checks a test makes, each giving a `bool` that says whether it passed, so a test can stop at one that failed (`if !expect(t, p != null, "p is set") { return; }`); a failed check doesn't stop its test: every check runs, and each failure is reported at its caller's place (section 7.2). They are `expect`, `expect_equal` and `expect_not_equal`, which compare values of any type through their type information, structs field by field, arrays, views and resizable arrays element by element, tagged unions by member, and say where two values differ (`they differ at .tags[1]`), `expect_near`, `expect_less`, `expect_greater`, `expect_in_range`, `expect_contains` and `expect_not_contains`, `expect_count`, `expect_starts_with`, `expect_ends_with`, `fail`, and `skip`, which marks the test skipped. Beside them, `values_equal` is no check, taking no `*Test_State` and recording nothing: it gives whether two values are equal, deeply, as `expect_equal` compares them. The runner runs each test under a memory debugger, so a test that doesn't free what it allocated through the context fails, with the places of the allocations. Its `README.md` (section 2.14) has the rest.

**What a run says.** The runner writes each test's name, and flushes it, before the test runs, then its result on the same line: `PASS` with the number of checks, `FAIL` with the number that failed, or `SKIP` with the reason given. A failure is a line of its own under it, `PATH:LINE:COL: error: MESSAGE`, at the check's place and unindented, which an editor's problem matcher reads. A test that ends the process leaves its name written, whatever ends it: a runtime error (section 8.1) writes its line after it, and a crash, a stack overflow say, nothing more. Then comes the summary, a line with the counts and, when there are any, one naming the tests that failed; no time is written, so one run's output is another's.

```text
test_add ... PASS (2 checks)
test_min_max ... FAIL (1 of 5 checks failed)
main.rig:53:5: error: expected 8, got 9
test_later ... SKIP (not ready)

1 passed, 1 failed, 1 skipped
failed: test_min_max
```

A filter that leaves tests out adds `, 3 filtered out by "min"` to the counts line. One that no test's name contains runs none and says `no test's name contains 'mni'`.

## 8. Runtime checks

Some operations are checked while the program runs. A check that fails is a **runtime error**: it stops the program.

### 8.1 Runtime errors

A runtime error writes one line to the standard error stream,

```text
PATH:LINE:COL: runtime error: MESSAGE
```

and the program exits with status 101. `PATH` names the source file holding the operation that failed as a diagnostic names it (section 9.1): the main file's path as it was given to `rig build`, or a loaded file's path made from it. `LINE:COL` is the position of the operation in that file: in deferred code, its own position in the deferred statement, wherever the block was left (section 6.12). In a parameter's default value (section 7.2), it is the operation's own position there, in the file that declares the default, though the default's code is the caller's and a debugger stopped there shows the statement holding the call (section 10.7). The same holds interpreted, and a `#run` that fails there has its innermost frame there (section 7.8). A runtime error runs no deferred statement. Before writing the message, the program flushes the C library's output streams, so what it printed before the error comes out before the message, even where standard output and standard error go to the same place. The error is written with one call of the C library's unbuffered `write` (`_write` on Windows), and the program then exits through C's `exit`.

The messages and their positions:

| Check | Message | Position |
|---|---|---|
| integer division by zero (section 8.2) | `division by zero` | the `/` or `%` (or `/=`, `%=`) |
| checked integer cast (section 8.3) | `the value doesn't fit in 'T'` | the `cast` |
| null pointer dereference (section 8.4) | `null pointer dereference` | the `.` of `p.*`, the field's name of `p.x`, the `[` of `p[i]` or `v[i]`, the sequence of a `for` (its name, the name of its field, or the `(` of a call), the `==` or `!=` of a string comparison, the `==` of a string switch (section 6.14), the name of a resizable array's built-in procedure given a null pointer, or an array whose count or `allocated` is above 0 and whose data is null (section 3.17) |
| index out of bounds (section 8.5) | `index I is out of bounds (count C)` | the `[`, or the name of a resizable array's built-in procedure (section 3.17) |
| call of a null procedure value (section 8.4) | `null procedure call` | the `(` of the call |
| a `#complete` switch without `case;` meeting a value no case has (section 6.14), or a tagged union's switch without `case;` a tag no member has (section 3.20), checked with bounds checks on or off | `no case for value V of 'T'`, `V` in decimal as `T`'s integer type's sign reads it, or the tag's type's | the switch's `if` |
| `array_resize` given a negative count (section 3.17) | `'array_resize' was given a negative count` | the name `array_resize` |
| a resizable array's built-in procedure given an array whose count is below 0 (section 3.17) | `'array_add' was given an array with a negative count`, naming the procedure | the procedure's name |
| `array_pop` or a remove given an array that owns memory and whose count is past `allocated` (section 3.17) | `'array_pop' was given an array with more elements than its memory holds`, naming the procedure | the procedure's name |
| a resizable array that must grow, and its allocator gives no memory (section 3.17) | `the array's allocator has no memory to give` | the name of the built-in procedure that grows it |

```rig runtime-error
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    puts("before");
    zero := 0;
    x := 10 / zero;
    puts("after");
}
```

This program prints `before` on standard output, then writes this to standard error and exits with status 101:

```text
example.rig:6:13: runtime error: division by zero
```

**A program's own runtime error.** A program ends with a runtime error of its own text through Preload's `__runtime_error(text: string, message_start: int)` (section 10.5), which ends it as a failing check does: the C library's streams flushed, `text` written whole to standard error in one call (nothing when its count is below 0 or its data null), and status 101. `text` is the whole line, `PATH:LINE:COL: runtime error: MESSAGE` and a line feed, and `message_start` is where `MESSAGE` starts in it, what the interpreter gives as the failure's message (sections 7.8, 10.8). Basic's `assert` is one: when its condition is false, its message is `assertion failed`, followed by `: ` and the message it was given when that isn't empty, at the place of the `assert`'s call, its caller's place (`#caller_location`, section 7.2). No deferred statement runs.

```rig runtime-error
#import "Basic";

main :: () {
    count := 0;
    print_line("counting");
    assert(count > 0, "count is positive");
    print_line("counted");
}
```

This program prints `counting` on standard output, then writes this to standard error and exits with status 101:

```text
example.rig:6:5: runtime error: assertion failed: count is positive
```

### 8.2 Integer division by zero

An integer division or remainder whose divisor is not known while compiling checks the divisor before dividing, and stops with `division by zero` when it is 0 (section 5.4). A constant divisor of 0 is a compile-time error instead. Float division is never checked.

### 8.3 Checked casts

`cast(T) e` from an integer type to another checks, when `e` is not a constant, that the value is one of `T`'s values (section 3.14). The check is needed only where the conversion could change the number:

- narrowing to a smaller type: the value must be within `T`'s range;
- the same width with the other sign: the value must not be negative read in either type (the top bit must be clear);
- widening from a signed to an unsigned type: the value must not be negative.

Widening to a type of the same signedness, or from unsigned to a wider signed type, cannot fail and is not checked. `cast,trunc` and casts involving floats are never checked.

### 8.4 Null pointer dereference and null procedure calls

Every read or write through a pointer checks first that the pointer is not null, and stops with `null pointer dereference` when it is: `p.*`, a field through a pointer (`p.x`), and an index into a pointer (`p[i]`). The check is made where the place is worked out, before anything is read or written, so `*p.*` with `p` null fails too.

A view's or a string's data is a pointer too, checked when it would be read: when indexing (after the bounds check, and also when bounds checks are off), once before the first iteration of a `for` over it when its count is above 0, and in `==` or `!=` on strings when the two counts are equal and above 0 (the only case that reads bytes). A switch on a string checks it the same way, at the switch's `==`, as it compares the string with each case of the same count, above 0 (section 6.14). A zeroed view, with count 0, reads nothing and passes. A resizable array's data is checked as a view's is, when indexing and in a `for`. A built-in procedure given a pointer to one checks the pointer before it does anything, and then, unless it is `array_reset` or `array_free`, which use no element, checks the array's data when its count or its `allocated` is above 0, after the index and the count: a count above 0 says there are elements at `data`, and an `allocated` above 0 that its memory has room, so a `null` data is the null dereference that indexing such a view would be, whether or not the procedure itself would go on to read or write there. Both checks are at its name, with bounds checks on or off (section 3.17).

A procedure value is an address too (section 3.15). Every call through a procedure value checks that the value is not null, and stops with `null procedure call`, at the call's `(`, when it is. The check comes after the callee and the arguments are evaluated, right before the call (section 5.18), so what the arguments did has happened. A direct call, of a procedure by its name, is never checked: it always names a procedure.

```rig runtime-error
puts :: (s: *u8) -> s32 #foreign libc;

say :: (s: *u8) -> int { puts(s); return 1; }

main :: () {
    f : (int) -> int;
    x := f(say("the argument first"));
}
```

This program prints `the argument first`, then stops:

```text
example.rig:7:11: runtime error: null procedure call
```

### 8.5 Bounds checks

Indexing an array, a view, a resizable array or a string checks that the index is within its bounds (section 5.11): at least 0 and less than the count. The index, widened to 64 bits by its own type's sign, is compared as an unsigned number with the count, so a negative index fails, and so does a `u64` index beyond `int`'s range; a view whose count was set below 0 has no index within it. A failing check stops with

```text
index I is out of bounds (count C)
```

where `I` is the index written as its type's sign reads it, and `C` the count written as a signed number.

```rig runtime-error
main :: () {
    a := int.[1, 2, 3];
    i := 3;
    x := a[i];
}
```

```text
example.rig:4:11: runtime error: index 3 is out of bounds (count 3)
```

The resizable arrays' built-in procedures check their index the same way, at their name (section 3.17): `array_insert`'s against the count plus one, since it may insert at the end, `array_remove_ordered`'s and `array_remove_unordered`'s against the count, and for `array_pop` the last element's index, the count less one, against the count, so a pop of an empty array is `index -1 is out of bounds (count 0)`.

Bounds checks are turned off for a procedure by `#no_abc`, and for a whole program by `rig build --no-bounds-checks` or by a build program's `bounds_checks = false` for a workspace's program (section 7.7), the built-in procedures' index checks with them. Indexing a pointer is never bounds-checked.

### 8.6 What is not checked

These are memory errors, which the program must avoid and no check catches:

- using a pointer or a view to memory that is no longer valid: a local or a temporary of a procedure that has returned (section 5.17), the temporary array a call's `..` arguments are gathered into once the statement holding the call has ended (a callee mustn't keep a view of it past that, section 5.10), the temporary copy an `Any` of a value that isn't a place points at once the procedure that converted it has returned (an `Any` returned or kept in a global, section 3.16), or memory given back to the C library;
- using memory the temporary storage gave (section 7.10) after a reset, or after going back to a mark made before it was given; going back to a mark of another storage, or to one made before a reset since; and using the address of a context pushed as a copy, `*context` in a `push_context` of a value that isn't a place, after its block (section 6.13);
- moving a pointer outside the memory it points into and using it, and indexing a pointer outside its memory;
- writing the bytes of a string literal or a constant's data, which are read-only, through a view or a pointer to them (sections 3.8, 5.17): `cast([]u8) NAME`, a view of an array constant, or a string constant's `.data`; and so the data a `#run` baked, its views' elements and its strings' bytes, wherever the program uses it (a constant, a local's value, an argument, an operand), but in a global variable's declared value, which gets a writable copy of its own (sections 4.3, 7.8): a `#run`'s value assigned to a global later is read-only data still;
- writing a type's description, its name's bytes or the arrays its views see, which are read-only data too (section 3.16), through a `*Type_Info` or a view;
- using a misaligned pointer made by a cast;
- calling a procedure value made by a cast from a `*void` that doesn't hold the address of a procedure of that type (section 3.15);
- calling a procedure value read from a variable declared with `---` before it is assigned: it holds no procedure, and need not be null, so the null check (section 8.4) may pass it;
- using a resizable array's memory after the array grew or was freed (section 3.17), which may have moved it or given it back: through a copy of the array made before, a view of its elements, an element's address, or a `for` over it whose body grew it past the room it had; and changing a resizable array's `.allocator` while it holds memory, which then goes back to an allocator that didn't give it;
- an index outside its sequence with bounds checks off, and a resizable array's built-in procedure given an index outside the array, or `array_pop` an empty array, with bounds checks off (section 3.17);
- a resizable array whose members were set by hand to say more than its memory holds, in what the built-in procedures can't check (section 3.17): an `allocated` above 0 over memory its allocator didn't give, or above what that memory holds, and a `data` and `count` over fewer elements than the count says. The built-in procedures do check a negative count, a `null` data with a count or an `allocated` above 0, and, in the procedures that would read past the memory, a count past `allocated` in an array that owns memory.

Reading a variable declared with `---` before assigning it gives an unspecified value, not a memory error, though using that value may be one: as a pointer or a procedure value, it points nowhere in particular.

Basic's memory debugger (Basic's `README.md`) finds, while a program runs, three mistakes with memory that no check catches either, in the memory it is given to watch, each at its place, read from `context.allocation_location` (section 7.10): memory never given back, at the place it was asked for; memory given back twice, until the allocator it wraps hands that address to another allocation made through the debugger, as a pool does at its next allocation, when a second free gives back the new allocation (Basic's `README.md`); and memory given back to it that it never gave, such as another allocator's because the context changed in between (the program's mistake, section 7.10), each at the place it was given back. It refuses with null a resize of memory it never gave or has taken back, and a resize to more than 0 bytes given another size than the allocation's as its old size.

## 9. Compile-time errors

### 9.1 Diagnostics

An error found while compiling is reported as:

```text
PATH:LINE:COL: error: MESSAGE
    the source line
    ^
```

`PATH` names the source file the message is about, and `LINE:COL` the position in it (section 2.2). The main file is named by its path as given on the command line. A loaded file (section 2.13) is named by the directory of the file whose `#load` loaded it, that file's path up to and including its last separator, followed by the path the `#load`'s string gives, its escapes decoded, on Windows with each of its separators written as the one that ends that directory: `src/main.rig`'s `#load "world/map.rig";` names `src/world/map.rig`, on Windows `src\main.rig`'s names `src\world\map.rig`, and `main.rig`'s, which has no directory, names `world/map.rig`. On Windows a file named with a drive and no separator, `C:main.rig`, has that drive, `C:`, as its directory, which ends in no separator, so the `#load`'s path keeps its own: its `#load "a.rig";` names `C:a.rig`, and its `#load "world/map.rig";` names `C:world/map.rig`. On Windows a file named with the `\\?\` prefix has the paths of the files it loads resolved, each `/` made `\`, and each `.` and `..` taken away: `\\?\C:\x\main.rig`'s `#load "../sub/a.rig";` names `\\?\C:\sub\a.rig`. A `#load` with an absolute path names the file by that path. A module's `module.rig`, reached by an `#import` or, for Preload, by none, is named by its absolute path, so the files it loads are too, those it names relatively with `\` throughout on Windows (section 2.14). The source line follows, indented by four spaces, and under it a caret at the column. Each byte before the column becomes a space under it, except a tab, which stays a tab, so the caret lines up however tabs are shown. A few messages have more lines after the caret, each indented by four spaces: a failed `#run`'s frames (section 7.8), and, after them, for an error inside an instance of a generic procedure or struct, the instances it's in and the calls or the written types that made them, one a line (sections 7.11, 3.23).

A message that names two different types that read alike, two scopes' `Color`s say (section 2.14), or two types that name such types at any depth, writes each with its scope's name before it, `paint.Color`, the program's as `program.Color`, at every depth: `'*paint.Color'`, `'Basic.Table(string, program.Item)'`, `'(paint.Color) -> int'`, and `'[2]paint.Color'` against `'[]program.Color'`, which would otherwise read as an array refused a view of its own elements. Two `#scope_file` types of one scope, declared in two of its files, share that name, so each after the first in load order has `$2`, `$3`, ... after its name, as the debugger names them (section 10.7): `'json.Node'` and `'json.Node$2'`. Two different operators whose names read alike, two scopes' `Color`s making both `operator+(Vec2, Color)`, are written so too, each with its parameters' types qualified: `'operator+(program.Vec2, paint.Color)'`. A message that names one type, or two that read differently and name no two such types, never does: `a value of type 'Color' doesn't convert to 'Hue' implicitly`. An instance's bindings in its chain are written plain, `in 'make' with T = Item`.

```rig file=modules/paint/module.rig
Color :: struct { name: string; }

favourite :: () -> Color { return .{"teal"}; }
```

```rig error
P :: #import "paint";

Color :: struct { name: string; }

main :: () {
    c: Color = P.favourite();
}
```

```text
example.rig:6:16: error: a value of type 'paint.Color' doesn't convert to 'program.Color' implicitly
        c: Color = P.favourite();
                   ^
```

The compiler reports every error it finds in the program, in all its files, not only the first, sorted by position: file by file in load order (section 2.13), then by line, then column. Diagnostics go to the standard error stream, and the compiler then exits with status 1 without writing any file.

```rig error
puts :: (s: *u8) -> s32 #foreign libc;

main :: () {
    count : u8 = 300;
    puts(count);
}
```

```text
example.rig:4:18: error: 300 doesn't fit in 'u8'
        count : u8 = 300;
                     ^
example.rig:5:10: error: argument 1 of 'puts' has type 'u8', which can't be converted to '*u8'
        puts(count);
             ^
```

### 9.2 Syntax errors and recovery

A syntax error says what the parser expected and what it found:

```text
example.rig:4:1: error: expected ';', found '}'
    }
    ^
```

An identifier found is named: `counter int = 0;` is `expected '::', found identifier 'int'`. After a syntax error outside a procedure's body, the compiler gives up on the declaration it was in and goes on at the next one, so the errors in the rest of the file, and in the program's other files, are reported too, type errors included. The declaration given up on keeps its name when the text still looks like a declaration of it, and nothing more is reported about it or its uses, so one mistake gives one message. So does each name in front of the one declared, when there are only names there (`Box x :: struct {`, `a, b := 5;`), as any may be the one meant, but not a single name in front of `main`; and so does each word of a declaration written as in C, C++, Go or Rust (`struct Box {`, `const int *p = q;`, `func f(`, `Box (T: Type) :: struct {`). Such a name, or the first of `counter int = 0;`, gives way to an import's, and none is a built-in type's (the `int` of `int counter = 5;`). A library's declaration missing only its `;` (section 7.6) is kept, its name declared and its string checked, but a `#run` never calls its procedures (section 7.8): it has an error, as a procedure with a syntax error in its body does. A missing `main` is not reported when a declaration with a syntax error might have been it. A `#load`, an `#import` or a `#run` that starts a line is the next top-level declaration too, as section 2.13 says of a `#load`: the declaration left unfinished before it is given up there, and the load, the import or the run is kept, unless a value is still expected there (`N ::` on the line before), where the `#run` is that value. A body, a struct or an enum whose `}` is missing ends before the `#import`s and the `#run`s in column 1 as it ends before the `#load`s, a `#run {` in column 1 ends a body as a procedure's declaration does, and any `#run` in column 1 ends a struct's fields or an enum's members, which can't hold one. When the declarations in column 1 that ended a type, one right after another, are followed by its `}` after all, in the column of the line the type begins on and with no other declaration between them, nor a line in column 1 but a brace's, they are read and the rest of the type passed over. When those that ended a body are followed by its `}`, in the column of the line its procedure begins on and with no line in column 1 between them but a brace's, they are read as the top level's, outside an `#if` whose branch is indented, and the body goes on after them, whatever it declares there. But a body, or a type that several ended, ends there all the same when one of them may go on past its `}`, a block's or a literal's whose `{` is missing: when that `}` is on a later line than its first and not in column 1, or one in it comes inside a `(` or a `[` opened after its `{`. A constant, or a global with a value, in column 1 between a type's indented fields is the top level's too (`y: int;` there is a field). A struct's, a union's, an enum's, a library's or an operator's declaration in column 1 ends any of them too, as a procedure's does (section 7.13). A `#load` or an `#import` that failed (sections 2.13, 2.14) is the same for the whole program: the file it names might have declared any name, so while one has failed no name anywhere is reported as unknown (`unknown identifier`, `unknown type`), nor `main` as missing. So is a top-level `#if` whose condition has an error, whose branches might have declared any name (section 4.9), one given up for a syntax error, and one with a branch that ended at an `else`, its `}` forgotten (below); so is a block comment never closed, as it holds the rest of its file. While something is missing so, an operator that no declaration matches isn't reported when the missing part might declare it for one of its operands' types (section 7.13). Only what can name a type declares one for it: for a type of the program's own files, those files, or a module that imports them (section 2.14). A type given to a call of a name that is declared nowhere, or that its module keeps to itself, isn't reported either, whether anything is missing or not, as the name may have been a generic's. A `using` field or parameter whose type is unknown, but written as one `using` may take (section 3.21), might be any struct, with a field of any name: a field, or in the procedure's body a name, found nowhere else isn't reported, nor is a pointer that might convert through it. A literal can't name a field reached through `using`, so a name of its that isn't its struct's own is reported all the same. A type's size is unknown when a mistake hides part of it: a struct's or a union's with a field of unknown type or one declared twice (whose literal in order may give a value for each written or for each kept), an enum's or a tagged union's when what is written for its integer type isn't one, and that of whatever holds such a type by value. `size_of` it is then an integer of unknown value, and nothing more is reported for want of that value: a constant or a count made from it says nothing, a top-level `#if` on it is one whose condition has an error, a `#run` that needs it doesn't run, and a procedure that passes such a type to C isn't said to pass one of size 0 (section 7.6).

In a procedure's body, a syntax error loses one statement, not the procedure. The statement is skipped to its end: the token after the next `;` outside the braces, parentheses and brackets it opened (its own `;` when its error is said after it, as a deferred declaration's is; a `;` with only a literal's braces open, `.{` not ending its line, ends it too, as no literal holds one, unless the next line is further right and starts no statement, more of the literal), the `}` that closes its block (one that begins a line left of the statement's first token does, even with a `{` the statement opened left open, unless it is right of the column the block's own `}` goes in, or at or right of where the statement's line begins: it is then the `}` of a header whose keyword was deleted and the space after it left, or of a statement that doesn't begin its line, `case 1; #if A B {`; a block's `}` goes where the line its statement or its procedure begins on does, or in its `{`'s column when that begins a line, and any column will do when the `{` doesn't end its line, or after a `case` on that line, `case 1; if x {`; but one inside parentheses or brackets opened before it that a `)` or `]` later on its line closes, `f(V.1, 2}, 3)` with the `{` forgotten, is the statement's, as is one followed by a `;`, which no block's `}` is (`x := V.1, 2};`, `x := .{[1}, 2};`), unless the statement opened parentheses and no `{` (`if x { print("a" };`, where it closes the block); a `)` whose `(` opens after the `}` closes none, so in `if x { print("a" } else { print("b"); }` the `}` closes the `if`'s block), in a switch's case the next `case` or `#through` outside the braces it opened, or the next line whose first token is at or left of the statement's first one, outside the braces it opened (but a line starting with `)`, `]` or `else`, which goes on with what came before), whichever comes first. A line at or left of the statement's first token that starts a declaration or a keyword's statement ends it even inside a literal's `{` it opened, the innermost `{` it left open coming right after a `.`, so a literal never closed, `v := Vec2.{1, 2` followed by more lines, doesn't swallow the block; but not inside a block's `{`, as a procedure or a struct declared in a body, which is refused (section 4.1), may have its lines unindented, nor in a body's `#if` with an error, whose branches may hold their statements unindented. Whatever it opened, it ends where a body never closed ends, at the end of the file or a declaration only the top level has in column 1, so a block it opened and never closed doesn't swallow the procedures after it. A line the statement ran into before its error, starting at or left of it with a declaration or a keyword's statement, is its end too, so `x := foo.` followed by `y := 2;` keeps `y`; so is one at or left of it, while parentheses or brackets it opened are open, that closes none of them and holds a `;` outside its own, a statement no argument is (`x := f(` followed by `print(a);`, but not `1, 2,`, a call's arguments on lines of their own); and so is a line starting with a name and its `:=`, `:` or `::`, at any column, when the statement failed there, at them or at a `,` of its names, with none of its parentheses and brackets open, nor a `{` but a literal's (a tab is one column, so a line indented with spaces under one indented with a tab is still the next statement; `x := g(1,` followed by `y: 2);` is an argument gone wrong). Only the statement's first error is reported, and the rest of the body is checked, so its later errors are reported, type errors included, and nothing the broken statement caused is.

A statement that starts as a declaration still declares its names: `x := 1 +;`, `x: Vec2 = ;`, `N :: ;` and `a, b := ;` each declare theirs, a variable with its type when one was written and a `=` or the next line follows it (`t: Table string, int);` declares `t` with no type); a name with no type is accepted by every use silently, as a variable whose value has an error is. So is a name any other broken statement would have declared: one followed by `:`, `:=` or `::` outside its braces, parentheses and brackets, but not a field's (`a.b := 1;`) nor a name in a `for`'s header, whose iterator is the loop's (`defer x := 1;` declares `x`, `defer a, b := f();` `a` and `b`); the names before a value, a cast or an array's type that a `:=` or `:` was forgotten before (`i 0;`, `ok true;`, `p cast(*u8) q;`, `names [..]string;` declare `i`, `ok`, `p` and `names`); each word of a declaration written as in C, but a built-in type's name (`int count = 5;` and `count int = 5;` declare `count`, `const char *s;` `const`, `char` and `s`, `int i, j;` `i` and `j`); and the names of a list one of them is missing from (`a, , c := f();` declares `a` and `c`). After a broken statement whose name is missing (`:= 5;`), as after a broken `#if`, no name in the rest of the body is reported as unknown, as after an `#if` whose condition has an error (section 4.9); so is no name in the body of a `for` whose iterator's name is missing (`for : 0..9 {`). `P *p = null;`, C's pointer, reads as a product: where `P` is a type it is `'P' is a type, not a value`, and where `P`'s own declaration has a syntax error `unknown identifier 'p'`, and either way it declares `p` as a broken statement would. A name a broken statement declares gives way, silently, to a declaration of it in the same block, before or after the statement; and one a statement that doesn't start as a declaration declares, to a declaration of it already visible there, in a block around it or at the top level: `square 3;`, a call's parentheses forgotten, hides no procedure `square`, so its later calls are checked. A procedure, a struct, a union or an enum declared in a body (section 4.1) is skipped whole, its name declared with no type. A `case` whose value has an error keeps its statements, which are checked, and the switch says nothing of the values it doesn't cover (section 6.14).

A header with an error, an `if`'s, an `else`'s, a `while`'s, a `for`'s, a `push_context`'s or a switch's, loses only its expression when its block's `{` follows on its line, or begins the next: the block is read and checked as any other, and the expression has no type, so nothing it caused is reported; a `for`'s iterator and `it_index` have no type, and the names its header would have declared (`for i 0..9 {` declares `i`) are its body's. So does an expression read whole with more after it before the `{` (`if n 2 {`), and one whose first line ends with a `{` when its error is on a later line (`if m == . {`, where the `{` was read as a literal's). A `{` inside parentheses or brackets opened before the error, which a `)` or `]` later on the line closes, is not the block's. Nor is one after a `;` outside the braces opened after the error, unless what follows that `;` starts neither a declaration, a keyword's statement nor a switch's next `case`, and it is one of the first two: it then ends a statement written before the condition, as C, C++ and Go take one (`if x := f(); x > 0 {`, `for i := 0; i < 10; i += 1 {`). Nor is one on the line of an `if`, a `while`, a `for` or an `#if` right after the `)` of a header with such a `;` in its parentheses (`for (int i = 0; i < 10; i++) if m {`), no `;` between them: that statement is given up with the header. The names a header's statement would have declared (`x`, `i`, C's `int i = 0` or `int i`) are declared in its block with no type, and in an `if`'s `else` parts; unlike a broken statement's, they hide any declaration of the name around the statement. An `else` followed by neither an `if` nor a `{` is an arm whose `if` was forgotten (`} else n % 3 == 0 {`), which an `else` may follow, and an `if` whose `{` is followed by a `case` is a switch whose `==` was forgotten (`expected '=='`, at the `{`), its cases checked against the value. A header whose `{` is missing, `expected '{'` (or `expected an expression` when its expression is unfinished, `if n ==` or `if n == }`), takes the lines after it that are right of it, and a `}` that begins a line at its column, as its block, a switch's `case`s too; any other line at or left of it ends it, its block's `}` forgotten too. The block is read and checked as any, and so are the `else`s after it, when the header is not a switch's or a body's `#if`'s and leaves no parenthesis, bracket or literal's brace open, its statement begins its line, and the next line is a statement (`if x := f(); x > 0` then `g(x);` and a `}`). Otherwise it is given up with the header, as is an `if` written with no braces at all that an `else` follows, C's, with its `else`s: one error. A `}` on the header's own line, after it, is its block's (`if n > 2 return 1; }`, `if n == }`), unless the statement doesn't begin its line (`f :: () { push_context c; }`), where the `}` closes the block the statement is in. An `if` given up so, a deferred one too, takes the `else`s after its block with it. A body's `#if` with an error is given up whole, its `}` its own all the same: when its branch's `{` follows on its line or begins the next, the statement ends with its branches and their `else`s, unless more of the line follows that `{`'s `}`, neither an `else`, a `}` nor a statement (a declaration, a keyword's, or an assignment or a call whose `;` is on the line with no `{` before it but a literal's, as in `#if A :: 1 { } y = 2;`), where the `{` was none of its branches' (`#if () {} true {`) and the statement goes on from there as any other does. An `#if`'s condition is never followed by a `;`, so in its header the first `;` after the error, when what follows starts neither a declaration (at the top level, one after stray tokens too, `.f :: () {}`) nor a keyword's statement, doesn't end the search for that `{`: it ends a statement written before the condition, as C++ and Go take one (`#if x := f(); x > 0 {`), or is stray (`#if OS == .WINDOWS; {`). A statement that is an expression with a `{` where its `;` goes, or a switch's `== {`, is a header whose keyword was forgotten (`OS == .WINDOWS { x := 1; } else { x := 2; }`, `n > 1 {`), and is given up whole as an `#if` with an error is, with its block and the `else`s after it (an `else`'s condition, over several lines too), its `{` on its line or beginning the next. So is an expression with a `..` there, a `for`'s range (`0..n {`), its error `expected ';', found '..'`. So is C's `do { f(); } while n > 1;` given up, to its `;`, the `while` on the `}`'s line and its `;` too, with no `{` between them but a literal's. As the keyword may have been `#if`, but not before a range, a switch's `==` or a `context {`, no name in the rest of the body is reported as unknown. But a `{` that begins the line after a call is a block of the body's own, the call's `;` forgotten, unless an `else` follows that block. An `else` where a statement starts in the block of an `if` or an `#if`, or in a block or a switch's case inside one, followed by a `{`, an `if` or an `#if`, or ending its line with a `{`, is that block's `}` forgotten, `expected '}', found 'else'`, when the `}`s after it are too few to close the block and those around it (`#if A { a := 1; else #if B { a := 2; }`): those in the file, or those before the next declaration only the top level has in column 1, so a `}` too many further on hides none. The block ends there, as does each block it's in up to that of the `if` the `else` can belong to, which takes it. A switch lacking only its own `}` doesn't end so, as it takes no `else`. With as few `}`s, an `else` right after a block of an `if` inside may be one of an `if` around it, whose `}` was forgotten: an `if` takes no `else #if`, an `#if` no `else if` and a switch no `else`, and any other is the inner one's unless its line begins left of the line the inner one begins on. Any other `else` where a statement starts is itself the mistake, `expected an expression, found 'else'`, and is given up with its block and the `else`s after it. A `case` where a statement starts in a block inside a switch's case is that block's `}` forgotten too, `expected '}', found 'case'`, and ends the blocks up to the case's statements. With as few `}`s, a `case` left of its switch's first, which begins a line, is the case of a switch around it when there is one: `expected '}', found 'case'`, and the inner switch ends there. In a body whose `{` no `}` in the file closes, a statement that begins a line in a block inside the body, left of the block's first statement that begins a line (a case's `case`, when its first statement is on its line), and at or left of the column the line of the block's `{` begins at, that `{` ending its line (but not in column 1), is that block's `}` forgotten: `expected '}'` there, once, and the block ends there, so the statements after it are the block's around it, not in the scope of the one before. A block's first statement sets its column, whatever its style: an `#if`'s branch's statements unindented, a case's under its `case` at its column, under a condition that goes on to a line further right, or indented with tabs under a `{` line indented with spaces are all read in place. A block whose `}` is missing otherwise ends where a body never closed ends (above), and its procedure is kept: its other statements are checked, and so are its calls. A generic's `#modify` block whose `}` is missing gives the declaration up, its body or fields never read. A block comment never closed that runs a body to the end of the file is the one message, `unterminated block comment`: no `expected '}'` follows it. A procedure with a syntax error in its body, a `}` missing included, is never reported as missing a `return`, and never runs while compiling: a `#run` that reaches it has no value, and what needs that value says nothing more (section 7.8); a generic one makes no instance (section 7.11), though a call to it with the wrong number of arguments is still reported. A token the lexer refused is the statement's error: an unterminated string runs to the end of its line (section 2.10), so the next line is read as the next statement. A `}` in that string that no `{` in it opens still closes its block, anywhere in a file, when the `}`s after it are too few to close the braces open there: `if n > 0 { print("a); }` is one error, at the quote.

```rig error
Vec2 :: struct { x: float; y: float; }

length :: (v: Vec2) -> float {
    squared := v.x * v.x + v.y * v.y
    return squared;
}

main :: () {
    length(.{3, 4}, 5);
}
```

```text
example.rig:5:5: error: expected ';', found 'return'
        return squared;
        ^
example.rig:9:5: error: 'length' takes 1 argument, but 2 were given
        length(.{3, 4}, 5);
        ^
```

Recovery treats an `#if` (section 4.9) as it treats a `#run`: one that starts a line outside any braces is the next top-level declaration, and after a signature it is where the body's `{` should be. One in column 1 is among the column-1 declarations that a body whose `}` is missing ends before, and the skipping after an error resumes at it inside braces too, as at a procedure's declaration in column 1. A top-level `#if` whose condition has an error, its branch's `{` on its line (found as a body's `#if` finds it) or beginning the next, is given up whole, its branches and their `else`s with it, and the recovery goes on at the next declaration after them, not at a name its condition read: `#if F :: 1; true { X :: 1; }` is one error, at the `::`: its branches aren't read, so a syntax error inside one is reported once the condition is fixed. So is one whose branch's `{` is missing, `expected '{'` after its condition (or after an `else`), when the `}` meant to close that branch is found. The branch is the lines after the header right of the column the `#if`'s line begins at, or every line when the first of them isn't right of it, as C's `#ifdef` is written. It ends at the first `}` that none of them opens, and the `else`s after it go with it, a `{` right after that `}` on its line being an `else`'s whose `else` was forgotten. A `}` that ends the header's own line, or is followed by an `else`, after a `;` or a `}` that comes after the token the header failed at (`#if OS == .WINDOWS X :: 1; }`) closes it too. With no such `}` before a line left of that column, before a line at it once one right of it came, or before the end of the file, or with no `}` after the `else`s to close each branch around the `#if`, after lines still that branch's (that `}` was then the branch's around it, its braces indented with its lines), the `#if` is given up as any declaration is. After a top-level `#if` given up for a mistake in its header or in an `else`'s, the skipping doesn't resume in column 1 inside its braces, as its branches may be written unindented, unless a `}` was forgotten: when the `}`s from a column-1 declaration to the end of the file are too few to close the braces open since the `#if` and every branch around it, that declaration is read. A `}` too many in a branch closes the `#if` early. For an `#if` at a file's top level (not one in column 1 that ended a body, a struct's fields or an enum's members whose `}` is missing, nor one pasted into a body or a type whose `}` comes after it, nor one the skipping after a declaration's error resumed at where the declaration failed, as after a signature, inside braces it left open, or after the declaration ran over lines, as among the lines of one whose `{` is missing: the `}` after its lines may be theirs; one after a declaration that failed on its only line, `X :: 1 +;`, is checked), or in a branch right of the column the line of that branch's `#if` begins at, when lines right of its column follow it (or its last `}` began a line right of its column) up to a `}` beginning a line at its column, and `}`s after that `}` and its `else`s, after lines still right of the column of that branch's `#if`'s line, still close each branch around the `#if`, the `}` that closed it is `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C`, naming that later `}`, which says nothing (unless the `#if` reported an error already, its one message), and the `#if` is given up whole, up to the later `}` and its `else`s (or, when an `else` after it has no `}` found, given up as any declaration is). An `#if` in front of a procedure's, an operator's, a struct's, a union's or an enum's declaration on its line, `#if h :: () -> int { return 3; }`, is a stray directive, and the declaration is read whole from its name, its `{` its own; so is one in front of any declaration when no branch's `{` follows on the line or begins the next (`#if N :: 5;`), unless the `}` meant to close its branch is found as above (`#if N :: 5` followed by indented lines and a `}` is given up whole). It doesn't end a body by itself, since unindented it is a statement there, unless a branch of it (or of an `#if` right inside one of its branches, at any depth) declares a procedure, an operator, a struct, a union, an enum or a library, or holds a `#run { }`, right inside its braces (not in a block inside the branch), which a body can't hold: it then ends the body as a procedure's declaration in column 1 does. An `#if` in column 1 ends a struct's fields, a union's or an enum's members when their `}` is missing: when too few `}`s follow it in the file to close them and every branch around them, or when a declaration in column 1 that ends a body too (a procedure's, say, but not a `#run g();`, nor another `#if`, whatever its branches declare) comes before that `}`, outside any braces opened after the `#if` (a branch's, or an anonymous member's). Any other `#if` among them, in column 1 or not, is `#if can't be among a struct's fields, for now` (`#if can't be among a union's members, for now`, `#if can't be among an enum's members, for now`), and the declaration is given up, up to its `}` when it has one, whatever is in column 1 before it. Inside a top-level `#if`'s branch, a declaration with an error is given up as at the top level, but the skipping stops at the `}` that closes the branch, or at an `else` beginning a line before which that `}` was forgotten (below), so the declarations after the `#if` are read as the top level's. No column-1 rule ends a branch, whose declarations may be unindented: only its `}` does, or an `else` before which that `}` was forgotten. An `else` where a declaration starts, in the branch of an `#if` or an `else #if` or in a branch inside it, is that branch's `}` forgotten when too few `}`s follow it in the file to close every branch around it: `expected '}', found 'else'`, and the branch ends there, as does each branch it's in up to that one, whose `#if` takes the `else`. When fewer `}`s than that are missing, as before an `else` in an `else` branch with only that branch's `}` forgotten, only as many branches end there, and the `else`, no `#if`'s, is skipped with its block, its message said. After the `}` of an `#if` inside a branch, such an `else` is the `#if`'s around it when its line begins left of the inner `#if`'s, and otherwise the inner one's. When the inner `#if` is given up, only an `else` that itself begins a line, left of the inner `#if`'s, is the outer's; any other is passed over with it. A declaration that fails at such an `else` beginning a line (`A :: 1`, its `;` forgotten) has said the one message; an `else` in the middle of a line is part of the declaration given up. What comes before the `else` may have been another branch's, so no name is reported as unknown. Nor is a `}` said to be missing before an `else` when a block comment never closed runs to the end of the file, as it may hold it. Any other `else` where a declaration starts is `expected identifier, found 'else'`, and is skipped with its block. A branch whose `}` is missing at the end of the file is `expected '}'` there (unless a body never closed in it said so already, or a block comment never closed ran the branch to the end of the file, `unterminated block comment` the one message), and the whole `#if` is given up. A branch not taken is parsed as any other, so its syntax errors are reported, unless its `#if` was given up for a syntax error in its condition, or for a `{` missing or a `}` too many before the branch's lines: the branches before that mistake are parsed, and their syntax errors reported.

Recovery treats a scope directive, `#scope_module`, `#scope_file` or `#scope_export` (section 2.14), as it treats a `#load`, though it names no file: one that starts a line outside any braces is where the next top-level declaration starts, so the visibility it sets still holds for what follows, and the declaration left unfinished before it is given up there, reported for what it lacks. One in column 1 is the top level's wherever it is, since a body, a struct or an enum can't hold one: it ends a body, a struct's fields or an enum's members whose `}` is missing, as a procedure's declaration in column 1 does. Anywhere else it is misplaced (section 2.7): in a body it is passed over, and the body kept, as a misplaced `#load` is; anywhere else the declaration is given up, or in a body the statement.

### 9.3 Representative messages

The sections defining each construct give its messages. Some of those met most often:

| Message | Section |
|---|---|
| `unknown identifier 'foo'` | 4.7 |
| `unknown type 'foo'` | 3.1 |
| `'x' is already declared at PATH:L:C` | 4.6, 4.7, 3.23, 2.14 |
| `'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C); import one by name, as in R :: #import "raylib";` | 2.14 |
| `'skip_spaces' isn't one of json's public names; it's #scope_module, at PATH:L:C` | 2.14 |
| `'J' is a module, not a value; name one of its declarations, as in J.name` | 2.14 |
| `a value of type 'int' doesn't convert to 'u8' implicitly` | 3.13 |
| `a value of type 'paint.Color' doesn't convert to 'program.Color' implicitly` | 9.1 |
| `300 doesn't fit in 'u8'` | 3.12 |
| `mismatched types 'u32' and 's32' for '+'; cast one of them` | 5.3 |
| `the condition of 'if' must be a bool, not 'int'` | 6.5 |
| `'if' takes only a condition; declare 'x' before it` | 6.5 |
| `an expression takes a block only after a keyword, as in if x > 0 { ... }` | 6.3 |
| `'for' goes over a range or a sequence, as in for i: 0..9` | 6.7 |
| `'puts' takes 1 argument, but 2 were given` | 5.10 |
| `'repeat' takes 1 to 3 arguments, but 4 were given` | 5.10 |
| `'J.parse' takes 1 argument, but 2 were given` | 5.10, 2.14 |
| `'separator' needs a default value, since a parameter before it has one` | 7.2 |
| `a default value can't use the parameter 'times'` | 7.2 |
| `a procedure type can't have default values` | 3.15 |
| `'#caller_location' can only be a parameter's default value, as in loc: Source_Code_Location = #caller_location` | 2.7, 7.2 |
| `'#caller_location' needs a parameter of type 'Source_Code_Location', not 'Any'` | 7.2 |
| `an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]` | 5.17, 5.20 |
| `'[]int' is a type, not a value` | 5.20 |
| `'==' compares a type only with a type, as in T == int` | 5.6, 5.20 |
| `'Type' only names types while compiling; a *Type_Info describes one at run time` | 3.1, 3.22, 7.12 |
| `'V' is a type, not a value` | 3.22, 5.20 |
| `'u8' is a built-in type` | 3.1, 3.22, 3.23 |
| `'$' declares a type parameter only in a procedure's parameter, as in max :: (a: $T, b: T) -> T` | 7.11 |
| `can't work out 'T' for 'max': argument 1 has no type of its own` | 7.11 |
| `can't work out 'T' for 'sum': no argument gives it` | 7.11 |
| `argument 1 of 'first' has type 'int', which doesn't fit '[]$T'` | 7.11 |
| `argument 1 of 'map_add' has type '*Vec2', which doesn't fit '*Map($K, $V)'` | 7.11 |
| `'max' is generic; call it, or wrap one instance in a procedure` | 7.11, 3.15 |
| `'f' is generic, so it can't be #foreign` | 7.11 |
| `'T' is declared twice; '$' goes on its first use only, as in (a: $T, b: T)` | 7.11 |
| `'T' is used before '$T' declares it` | 7.11 |
| `'grow' is instantiated more than 1000 levels deep, each instance's body making the next` | 7.11, 3.23, 9.4 |
| `'Grow' is instantiated more than 1000 levels deep, each instance's fields making the next` | 3.23, 9.4 |
| `a parameter that declares '$T' can't have a default value, for now` | 7.11 |
| `argument 2 of 'get' must be a type, for '$T: Type'` | 7.11 |
| `argument 1 of 'ring' must be known while compiling, for '$N: int'` | 7.11 |
| `argument 1 of 'h' must be known while compiling, for '$U: Type'` | 7.12 |
| `a '$' parameter is a type, '$T: Type', or a constant of a number, bool, enum or string type, not '[]int'` | 7.11 |
| `a '$' parameter can't be '..': a generic procedure's '..' parameter has one type, as in values: ..$T` | 7.11 |
| `a '$' parameter can't come after one with a default value, since each parameter after that needs one` | 7.11 |
| `'Map' is generic; write its arguments, as in Map(K, V)` | 3.23, 5.20 |
| `'Map(string, int)' is a type, not a value` | 3.23, 5.20 |
| `'Vec2' isn't generic, so it takes no arguments` | 3.23, 7.11 |
| `'Map' takes 2 arguments, but 1 was given` | 3.23, 7.11 |
| `argument 1 of 'Map' must be a type, for 'K: Type'` | 3.23 |
| `argument 2 of 'Ring' must be known while compiling, for 'N: int'` | 3.23 |
| `argument 1 of 'Box' must be known while compiling, for 'T: Type'` | 7.12 |
| `a struct's parameter is a type, 'T: Type', or a constant of a number, bool, enum or string type, not '[]int'` | 3.23 |
| `a union can't take parameters, for now` | 3.23 |
| `#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { ... }` | 7.12, 2.7 |
| `'#modify' is written twice` | 7.12, 2.7 |
| `a #modify block returns a bool, and may add a message, as in return T != string, "sum needs numbers";` | 7.12 |
| `'#modify' must return a bool on every path, and this one reaches its end` | 7.12 |
| `'T' is a variable of type 'Type', not a type; type_info(T) describes it, as in type_info(T).size` | 7.12 |
| `a variable of type 'Type' needs a value, as in t := int;` | 7.12, 3.1 |
| `can't take the address of 'T': it's a 'Type'` | 7.12 |
| `a value of type 'Type' can't be an 'Any'; type_info(T) describes the type` | 7.12 |
| `a value of type 'Type' can't be an argument of 'g'; type_info(T) describes the type` | 7.12 |
| `main is where the program starts; #modify can't call it` | 7.12 |
| `'sum' can't be used in its own #modify, which decides its instances` | 7.12 |
| `'sum' refused T = string: sum needs numbers` | 7.12, 3.23 |
| `#modify failed: runtime error: index 5 is out of bounds (count 2)` | 7.12, 7.8, 3.23 |
| `'&&' can't be overloaded; the operators that can are + - * / % & \| ^ << >> == != < <= > >= ~ and += -= *= /= %= &= \|= ^= <<= >>=` | 7.13 |
| `operator + needs a parameter whose type is a struct, a union or an enum, as in operator + :: (a: Vec2, b: Vec2) -> Vec2` | 7.13 |
| `'operator' is a keyword; it starts an operator's declaration, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }` | 2.6, 7.13 |
| `'*' of 'Vec2' and 'int' matches 2 operators equally: 'operator*(Vec2, s32)' at PATH:L:C and 'operator*(Vec2, float32)' at PATH:L:C` | 7.13 |
| `'+=' needs an operator that returns a 'Vec2', and 'operator+(Vec2, float32)' returns a 'float32'` | 7.13 |
| `'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors` | 7.12, 7.13 |
| `can't assign to 'a': it's a parameter` | 6.4 |
| `'f' must return a value on every path, and this one reaches its end` | 6.11 |
| `'A' is defined in terms of itself` | 4.8, 3.22, 7.12 |
| `a procedure called 'main' is needed` | 7.4 |
| `'#test' is written twice` | 7.14, 2.7 |
| `a test has a body: it takes no '#foreign'` | 7.14, 2.7 |
| `a test can't be generic` | 7.14 |
| `a test is Rig's own: it takes no '#c_call'` | 7.14 |
| `'main' can't be a test: it's where the program starts` | 7.14 |
| `a test takes one parameter, a *Test_State, and returns nothing` | 7.14 |
| `a test's parameter is a *Test_State, Testing's, not a '*int'` | 7.14 |
| `'test_add' is a test (#test): only rig test runs it` | 7.14 |
| `rig test needs Testing's test_main, Test and Test_State; PATH has no 'test_main'` | 7.14 |
| `#load can only be at the top level` | 2.7, 2.13 |
| `cannot read 'world/map.rig': MESSAGE` | 2.13 |
| `'notes.txt' isn't a .rig file` | 2.13 |
| `a #load path can't be empty` | 2.13 |
| `a #load path can't contain a zero byte` | 2.13 |
| `#import can only be at the top level` | 2.7, 2.14 |
| `expected a string after #import, as in #import "Basic";` | 2.14 |
| `'../x' isn't a module's name` | 2.14 |
| `'program' isn't a module's name: it names the program's own scope` | 2.14 |
| `there's no module 'Nope' (looked in PROJECT/modules, DIR1 and DIR2)` | 2.14 |
| `'json' (v0.1.0) isn't in the cache; run rig fetch` | 2.14, 10.9 |
| `'json' (v0.1.0) has no module.rig in the cache, at CACHE/sha256-HEX` | 2.14, 10.9 |
| `'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX; delete it and run rig fetch` | 2.14, 10.9 |
| `'json' (v0.1.0) isn't a directory in the cache, at CACHE/sha256-HEX; delete it and run rig fetch` | 2.14, 10.9 |
| `'json' (v0.1.0) is in rig.lock, but there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` | 2.14, 10.9 |
| `'json' (v0.1.0) is in rig.lock, but RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache` | 2.14, 10.9 |
| `'utf8' is json's dependency, not this program's; rig get https://github.com/someone/rig-utf8@v1.2.0 to use it directly` | 2.14, 10.9 |
| `'utf8' is json's dependency, not sneaky's` | 2.14, 10.9 |
| `modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0` | 2.14, 10.9 |
| `modules/greet is rig vendor's copy of greet v0.1.0 at sha256-…; run rig vendor to copy v0.1.0 at sha256-…` | 2.14, 10.9 |
| `modules/greet's .rig-vendor isn't rig vendor's marker of greet; move modules/greet away, then run rig vendor` | 2.14, 10.9 |
| `'PATH' is loaded by both json and the program; a file belongs to one module` | 2.14 |
| `#scope_file can only be at the top level` | 2.7, 2.14 |
| `#scope_file can't be in an #if's branch, for now` | 2.7, 2.14 |
| `#library can only be at the top level, as in raylib :: #library "lib/raylib";` | 2.7, 7.6 |
| `unknown #library modifier 'static'; the one there is is 'dynamic'` | 2.7, 7.6 |
| `'kernel' isn't a library; declare one with #library, #system_library or, on macOS, #system_framework` | 7.6 |
| `'raylib' is a library; it's named only after #foreign, as in InitWindow :: () #foreign raylib;` | 7.6 |
| `'R.raylib' is a library; #foreign names a module's library only through a plain #import, as in InitWindow :: () #foreign raylib;` | 7.6 |
| `a library's path can't be empty` | 7.6 |
| `a library's path can't contain a zero byte` | 7.6 |
| `a system library's name can't be empty` | 7.6 |
| `'GL/x' can't be a system library's name: it has a slash` | 7.6 |
| `#system_framework declares a framework of macOS; put it in an #if OS == .MACOS` | 7.6 |
| `'libc' is the C library's name; a library needs another` | 7.6 |
| `there's no library 'lib/raylib' (looked for lib/raylib.lib and lib/raylib.dll)` | 7.6, 10.6 |
| `there's no dynamic library 'lib/fast' (looked for lib/fast.dll); #library,dynamic links only a dynamic one` | 7.6 |
| `there's no library 'lib/raylib': lib/raylib.lib is an import library, and lib/raylib.dll isn't there` | 7.6, 10.6 |
| `there's no library 'lib/greet': lib/libgreet.so isn't an ELF shared library, and lib/libgreet.a isn't there` | 7.6 |
| `lib/ärger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII names only` | 7.6, 10.6 |
| `lib/libgreet.so has the SONAME '../escaped.so', which isn't a file's name` | 7.6, 10.6 |
| `lib/libgreet.dylib has the install name '/usr/local/lib/libgreet.dylib', not @rpath/libgreet.dylib; set it with install_name_tool -id` | 7.6, 10.6 |
| `there's no system library 'opengl33' (looked for C:\WINDOWS\system32\opengl33.dll)` | 7.6 |
| `#run can't call 'InitWindow': raylib has no dynamic library here (looked for lib/raylib.dll)` | 7.6, 10.8 |
| `#run can't call 'InitWindow': raylib's dynamic library lib/raylib.dll can't be loaded: REASON` | 7.6, 10.8 |
| `#run can't call 'f': foo's dynamic library /usr/lib/x86_64-linux-gnu/libfoo.so can't be loaded: it isn't an ELF file, and there's no libfoo.so.N beside it` | 7.6, 10.8 |
| `'InitWindow' isn't in raylib's dynamic library lib/raylib.dll` | 7.6, 10.8 |
| `rig: error: --dynamic rayblib names no library of the program` | 10.1 |
| `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program` | 7.9, 10.1 |
| `rig: error: two libraries would be copied beside the program as 'libgreet.so': A and B` | 10.1, 10.6 |
| `rig: error: workspace 'tools': two libraries would be copied as 'out/shared.dll': A, by workspace 'game', and B` | 7.9 |
| `rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'` | 7.9 |
| `#compiler is only for the modules that ship with rig` | 7.9 |
| `a #compiler procedure is the compiler's: it takes no '#c_call'` | 7.9 |
| `'create_workspace' can't be a value: the compiler does it` | 7.9 |
| `'__runtime_error' can't be a value: it has no code of its own, only calls` | 7.9 |
| `'create_workspace' can only be called while compiling` | 7.9 |
| `'main' needs more than 2147483520 bytes of stack for its variables, the most a procedure can have` | 9.4 |
| `the program and its variables take more than 1996488704 bytes, the most Windows runs` | 9.4 |
| `#run failed: runtime error: a program with 'main' can't create workspaces` | 7.9 |
| `#run failed: runtime error: there's no workspace with id 3` | 7.9 |
| `#run failed: runtime error: there's already a workspace 'game'` | 7.9 |
| `#run failed: runtime error: the output 'game.rig' ends in .rig; is it the source file?` | 7.9 |
| `#run failed: runtime error: the output 'bin/' names a directory, not a file` | 7.9 |
| `#run failed: runtime error: an output name can't contain a zero byte` | 7.9 |
| `#run failed: runtime error: a dynamic name can't be empty` | 7.9 |
| `#run failed: runtime error: 'src/x.txt' isn't a .rig file` | 7.9 |
| `#run failed: runtime error: there's no file 'src/x.rig'` | 7.9 |
| `#run failed: runtime error: 'create_workspace' was given a string with a negative count` | 7.9 |
| `#run failed: runtime error: 'create_workspace' was given a string with a count but no data` | 7.9 |
| `#run failed: runtime error: the compiler has no procedure 'NAME'` | 10.8 |
| `#run failed: runtime error: 'NAME' isn't declared as the compiler implements it` | 10.8 |
| `the build program created no workspace` | 7.9 |
| `workspace 'game' has no files` | 7.9 |
| `workspace 'game' is a build program; a workspace builds an ordinary program` | 7.9 |
| `rig: error: no file given and no build.rig in the current directory` | 10.1 |
| `rig: error: -o can't be used with a build program; its build options set the output` | 10.1 |
| `rig: error: the output 'out/' names a directory, not a file` | 10.1 |
| `rig: error: the program would be written to 'hello', which is a directory` | 10.1 |
| `rig: error: the program would be written to 'lib/shared.dll', which is a file it links` | 10.1 |
| `rig: error: the library copy 'out/shared.dll' would replace the program` | 10.1 |
| `rig: error: the library copy 'out/shared.dll' would replace the program's PDB` | 10.1 |
| `rig: error: the program's object would be written to '.build/hello.o', which is a file it links` | 10.1 |
| `rig: error: --no-bounds-checks can't be used with a build program; its build options set the bounds checks` | 10.1 |
| `rig: error: --optimize can't be used with a build program; its build options set optimize` | 10.1 |
| `rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries` | 10.1 |
| `rig: error: rig test takes no -o` | 10.1 |
| `rig: error: 'notes.txt' isn't a .rig file or a directory` | 10.1 |
| `rig: error: 'modules' has no module.rig` | 10.1 |
| `rig: error: .'s rig.lock names no module: add a 'module NAME' line to test it` | 10.1 |
| `rig: error: 'vendor/geo' isn't the module 'geo' this project finds; that is 'DIR'` | 10.1 |
| `rig: error: 'modules/geo' is the library 'geo' (rig.lock): rig test tests the project's own modules` | 10.1 |
| `rig: error: cannot run 'PATH': MESSAGE` | 10.1 |
| `rig: error: 'build.rig' is a build program; rig test tests programs and modules` | 10.1 |
| `rig test: no tests in main.rig's program` | 10.1 |
| `rig test: no tests in module geo` | 10.1 |
| `no test's name contains 'mni'` | 7.14, 10.1 |
| `rig: error: there's no module 'Preload' (looked in DIR1 and DIR2)` | 2.14, 10.1 |
| `rig: error: LOCK:1: expected 'rig.lock 1', the lock file's format` | 10.1 |
| `rig: error: LOCK:1: rig.lock format 2 isn't one this rig reads; it reads 1` | 10.1 |
| `rig: error: LOCK:2: expected 'module NAME'` | 10.1 |
| `rig: error: LOCK:2: 'x-y' isn't a module's name` | 10.1 |
| `rig: error: LOCK:2: 'program' isn't a module's name: it names the program's own scope` | 2.14, 10.1 |
| `rig: error: LOCK:2: 'Preload' isn't a name for the project's own module: Preload is always rig's` | 2.14, 10.1 |
| `rig: error: LOCK:3: a module line comes right after 'rig.lock 1'` | 10.1 |
| `rig: error: LOCK:3: expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…'` | 10.9 |
| `rig: error: LOCK:3: 'Preload' is always rig's, so no dependency can be named so` | 10.9 |
| `rig: error: LOCK:3: 'shapes' is the project's own module, so no dependency can be named so` | 10.9 |
| `rig: error: LOCK:3: 'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs` | 10.9 |
| `rig: error: LOCK:3: 'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one` | 10.9 |
| `rig: error: LOCK:3: 'a..b' isn't a tag's name` | 10.9 |
| `rig: error: LOCK:3: 'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits` | 10.9 |
| `rig: error: LOCK:4: 'json' is in rig.lock twice; it's first at line 3` | 10.9 |
| `rig: error: LOCK:4: 'LIB' differs from 'lib', at line 3, only in case; names in a lock must differ in more, as Windows holds modules/LIB and modules/lib as one` | 10.9 |
| `rig: error: cannot read 'LOCK': MESSAGE` | 10.1 |
| `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one` | 10.1 |
| `rig: error: 'json' (v0.1.0) from file://vendor/rig-json has the checksum sha256-…, but rig.lock says sha256-…; nothing was stored` | 10.9 |
| `rig: error: 'json' (v0.1.0) has changed in the cache, at CACHE/sha256-…: its files' checksum is sha256-…; delete it and run rig fetch` | 10.9 |
| `rig: error: 'json' (v0.1.0): cannot fetch https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: github.com refused the connection` | 10.9 |
| `rig: error: cannot fetch https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: a TLS failure: github.com's certificate isn't signed by an authority this system trusts` | 10.9 |
| `rig: error: 'json' (v9): https://github.com/WoozChucky/rig-json has no tag 'v9', or isn't a public repository (HTTP 404 from https://codeload.github.com/WoozChucky/rig-json/tar.gz/refs/tags/v9)` | 10.9 |
| `rig: error: 'json' (v1): https://gitlab.com/me/rig-json has no tag 'v1', or isn't a public repository (redirected to https://gitlab.com/users/sign_in)` | 10.9 |
| `rig: error: https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: 'rig-json-0.1.0/l.rig' is a symbolic link; rig unpacks only files and directories` | 10.9 |
| `rig: error: 'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); for a Gitea or Forgejo server, write rig get --gitea https://git.example.org/me/rig-x@v1` | 10.9 |
| `rig: error: 'x' (v1): 'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); a Gitea or Forgejo server's line in rig.lock has gitea after its URL, as rig get --gitea writes it` | 10.9 |
| `rig: error: 'codeberg.org' is a host rig knows; leave out --gitea` | 10.9 |
| `rig: error: 'x' (v1): 'codeberg.org' is a host rig knows, so its line in rig.lock takes no gitea` | 10.9 |
| `rig: error: 'https://github.com/me' isn't a repository on github.com; write https://github.com/OWNER/REPO` | 10.9 |
| `rig: error: 'https://me@github.com/o/rig-x' holds a user name; rig fetches only public repositories` | 10.9 |
| `rig: error: 'https://github.com/o/rig-x?a=1' has a query or a fragment; a repository's URL has neither` | 10.9 |
| `rig: error: 'https:///o/r' names no host` | 10.9 |
| `rig: error: --gitea marks a Gitea or Forgejo server's https:// URL, not a file:// one` | 10.9 |
| `rig: error: 'json' (v9): cannot read 'PATH': MESSAGE` | 10.9 |
| `rig: error: PATH: 'rig-json-v1/link.rig' is a symbolic link; rig unpacks only files and directories` | 10.9 |
| `rig: error: PATH: 't/CON.rig' has a name Windows can't hold` | 10.9 |
| `rig: error: PATH: it unpacks to more than 1 GiB, which rig doesn't unpack` | 9.4, 10.9 |
| `rig: error: 'file://vendor/rig-json' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0` | 10.1 |
| `rig: error: PATH: it has no module.rig in its top directory, so it's no Rig module` | 10.9 |
| `rig: error: PATH's rig.lock:1: rig.lock format 2 isn't one this rig reads; it reads 1` | 10.9 |
| `rig: error: 'my-lib', from file://vendor/rig-my-lib, isn't a module's name; choose one with as NAME` | 10.9 |
| `rig: error: 'x-y' isn't a module's name; choose another with as NAME` | 10.9 |
| `rig: error: 'Preload' is always rig's; choose another name with as NAME` | 10.9 |
| `rig: error: 'shapes' is this project's own module; choose another name with as NAME` | 10.9 |
| `rig: error: 'json' is already file://elsewhere/rig-json; choose another name with as NAME` | 10.9 |
| `rig: error: file://vendor/rig-json is already in rig.lock as 'json'; a library has one name in a project` | 10.9 |
| `rig: error: 'LIB' differs from 'lib', which rig.lock has, only in case; choose another name with as NAME` | 10.9 |
| `rig: error: json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get file://vendor/rig-utf8@TAG to choose one` | 10.9 |
| `rig: error: json wants utf8 from file://a/rig-utf8, but this project's utf8 is file://b/rig-utf8; to have both, rig remove utf8, then rig get file://b/rig-utf8@v1 as NAME` | 10.9 |
| `rig: error: json and chess want utf8 v1.2.0 with different checksums, sha256-… and sha256-…; its tag has moved since one of them locked it` | 10.9 |
| `rig: error: json wants utf8 from file://a/rig-utf8 but chess wants it from file://b/rig-utf8; two libraries can't share a name in a project` | 10.9 |
| `rig: error: json wants file://vendor/rig-utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one name in a project` | 10.9 |
| `rig: error: json wants a library named 'chess', which is this project's own module` | 10.9 |
| `rig: error: json wants a library named 'UTF8', which differs from 'utf8', in rig.lock, only in case; names in a lock must differ in more` | 10.9 |
| `rig: error: 'utf8' (v1.2.0) from file://vendor/rig-utf8 has the checksum sha256-…, but json's rig.lock says sha256-…; nothing was stored` | 10.9 |
| `rig: error: PATH's rig.lock:3: 'file://../utf8' is a relative file:// URL, which only a library from a file:// directory can use` | 10.9 |
| `rig: error: there's no rig.lock in 'DIR' or above it; there's nothing to remove` | 10.1 |
| `rig: error: there's no 'json' in rig.lock` | 10.9 |
| `rig: error: 'utf8' is json's dependency, not this program's; rig remove takes it out once nothing needs it` | 10.9 |
| `rig: error: 'chess' (v1.1.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch first` | 10.9 |
| `rig: error: 'utf8' (v1.2.0), which json's rig.lock names, isn't in the cache, and rig fetch fetches only rig.lock's lines; run rig get file://vendor/rig-utf8@v1.2.0 first` | 10.9 |
| `rig: error: utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get file://vendor/rig-utf8@TAG to choose one` | 10.9 |
| `rig: error: 'json' (v0.1.0) isn't in the cache; run rig fetch, then rig vendor` | 10.9 |
| `rig: error: 'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX; delete it and run rig fetch` | 10.9 |
| `rig: error: 'json' (v0.1.0) isn't a directory in the cache, at CACHE/sha256-HEX; delete it and run rig fetch` | 10.9 |
| `rig: error: 'PROJECT/modules/json' isn't a copy rig vendor made; move it away to vendor json` | 10.9 |
| `rig: error: 'PROJECT/modules/json' has changed since rig vendor wrote it; move it away to vendor json again` | 10.9 |
| `rig: error: cannot check 'PROJECT/modules/json': 'PATH' is a link` | 10.9 |
| `rig: error: 'json' (v0.1.0) has a .rig-vendor at its top, the name of rig vendor's marker; it can't be vendored` | 10.9 |
| `rig: error: 'json' (v0.2.0): cannot write 'PROJECT/modules/json': MESSAGE; the old copy is at 'PROJECT/modules/.json.old-PID': move it back to modules/json` | 10.9 |
| `rig: error: cannot remove 'PROJECT/modules/.json.old-PID': MESSAGE; delete it` | 10.9 |
| `rig: error: the output 'raylib.h' doesn't end in .rig` | 10.10 |
| `rig: error: --library 'my lib' isn't a name; it's the name of the library the bindings call, as in --library raylib` | 10.10 |
| `rig: error: --library context is a Rig keyword; it's the name of the library the bindings call, as in --library raylib` | 10.10 |
| `rig: error: rig bindings needs libclang, and PATH can't be loaded: REASON; rebuild Rig with build.bat, which puts it beside rig, or install Rig again` | 10.10 |
| `rig: error: PATH isn't the libclang 23 rig bindings needs: it has no clang_getClangVersion` | 10.10 |
| `rig: error: PATH isn't the libclang 23 rig bindings needs: it is Ubuntu clang version 21.1.8 (1ubuntu1)` | 10.10 |
| `rig: error: clang couldn't read raylib.h (above); no bindings were written` | 10.10 |
| `rig: error: the C library's headers are in the macOS SDK, which rig didn't find; install Apple's Command Line Tools with xcode-select --install (xcrun said: REASON)` | 10.10 |
| `rig: error: raylib.h's 'stat' (a struct) and 'stat' (a function) would both be 'stat' in Rig; rename one with the options file, as in rename struct stat stat_t` | 10.10 |
| `rig: error: raylib.h's 'CloseWindow' (a function) and 'IsKeyDown' (a function) would both be 'IsKeyDown' in Rig; change the rename on raylib.options:6` | 10.10 |
| `rig: error: --library raylib names raylib.h's 'raylib' too; choose another library name` | 10.10 |
| `rig: error: raylib.options:6: 'CloseWindow' is renamed to 'raylib', --library's name; choose another name` | 10.10 |
| `rig: error: raylib.options:3: unknown option 'skp'; the options are skip, type and rename` | 10.10, A.5 |
| `rig: error: raylib.options:3: 'skip' takes one C name, as in skip TraceLog` | 10.10, A.5 |
| `rig: error: raylib.options:3: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey` | 10.10, A.5 |
| `rig: error: raylib.options:3: 's32,y:s32' isn't one Rig type, as in *Color or [4]u8` | 10.10, A.5 |
| `rig: error: raylib.options:3: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window` | 10.10, A.5 |
| `rig: error: raylib.options:3: 'close-window' isn't a Rig name` | 10.10 |
| `rig: error: raylib.options:3: 'context' is a Rig keyword; a name needs another` | 10.10 |
| `rig: error: raylib.options:3: 'TraceLog' is skipped on line 2 already` | 10.10 |
| `rig: error: raylib.options:3: raylib.h declares no 'IsKeyDwn'` | 10.10 |
| `rig: error: raylib.options:3: 'IsKeyDown' has no parameter 'ky'` | 10.10 |
| `rig: error: raylib.options:3: 'IsKeyDown' is a function, not a struct` | 10.10 |
| `rig: error: raylib.options:3: 'KEY_A' is an enum member, not a function, a struct or a union` | 10.10 |
| `rig: error: raylib.options:3: 'GLvoid' names void, which Rig writes as itself, so it can't be renamed` | 10.10 |
| `rig: error: raylib.options:3: 'KEY_A' is an enum member, which skip can't leave out alone; skip its enum` | 10.10 |
| `rig: error: raylib.options:3: 'CloseWindow' returns void, which 'type' can't change` | 10.10 |
| `rig: error: raylib.options:3: 'Bits.flag' is a bit-field, which has no field of its own in Rig` | 10.10 |
| `rig: error: the bindings of raylib.h don't check as Rig (above); skip or rename those declarations with the options file` | 10.10 |
| `rig: error: raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'u8' is 1 byte` | 10.10 |
| `rig: error: raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'float32' is a float` | 10.10 |
| `rig: error: raylib.options:6: 'f.s' is 'struct Inc' in C, which has no size; skip it with the options file, as in skip f` | 10.10 |
| `rig: error: raylib.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed` | 10.10 |
| `rig: error: raylib.h's 'Wide' is aligned to 16 bytes in C but 4 in Rig; skip it with the options file, as in skip Wide` | 10.10 |
| `rig: error: raylib.h's 'Moved' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as in skip Moved` | 10.10 |
| `#run in a body must be a value, as in x := #run f();` | 2.7, 7.8 |
| `#run can't use 'x': it's a local, which doesn't exist while compiling` | 7.8, 7.12 |
| `main is where the program starts; #run can't call it` | 7.8 |
| `#run failed: runtime error: index 10 is out of bounds (count 10)` | 7.8 |
| `#run's result holds a pointer, which can't be baked, for now` | 7.8 |
| `a constant's pointer can only be null or a string literal's address` | 4.2, 3.16, 3.21 |
| `a global's value must be known while compiling, for now` | 4.3, 3.16, 3.21 |
| `a foreign procedure's C name can't be empty` | 7.6 |
| `'fr ee' can't be a C function's name: it has white space` | 7.6 |
| `'main' can't be a C function's name: it's where the program starts` | 7.6 |
| `'__rig_panic' can't be a C function's name: names starting with __rig_ are the compiler's own` | 7.6 |
| `'OS' is predeclared: it's the system the program is built for` | 2.5, 4.9 |
| `'Operating_System' is predeclared: it's the systems a program can be built for` | 2.5, 4.9 |
| `'array_add' is predeclared: it's built into the language, for resizable arrays` | 2.5, 3.17 |
| `argument 1 of 'array_add' must be a pointer to a resizable array (*[..]T), not '[..]int'` | 3.17 |
| `'array_add' can't be a value: it's built into the language` | 3.17 |
| `#run's result holds a resizable array, which can't be baked, for now` | 7.8, 3.17 |
| `the condition of '#if' must be a bool, not 'int'` | 4.9 |
| `the condition of '#if' must be known while compiling` | 4.9, 7.12, 7.13 |
| `an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }` | 4.9 |
| `'LEVEL' is declared in a top-level #if, so it can't decide another top-level #if` | 4.9 |
| `'LEVEL' is imported by an #import in a top-level #if, so it can't decide another top-level #if` | 4.9 |
| `'LEVEL' is loaded by a #load in a top-level #if, so it can't decide another top-level #if` | 4.9 |
| `a top-level #if's condition can't run code while compiling, for now` | 4.9, 7.12, 7.13 |
| `#if can't be among a struct's fields, for now` | 4.9, 9.2 |
| `rig: error: 'main.rig' loads 'linux.rig' only in an #if branch not taken` | 4.9, 10.1 |
| `defer can only be in a body` | 6.12 |
| `a deferred statement can't declare anything: its block ends when it runs` | 6.12 |
| `can't return from a deferred statement` | 6.12 |
| `'break' can't leave a deferred statement`, `'continue' can't leave a deferred statement` | 6.12 |
| `'context' is only in a body, where a procedure runs` | 7.10 |
| `push_context needs a 'Context', not 'Allocator'` | 6.13 |
| `push_context can only be in a body` | 6.13 |
| `a #c_call procedure has no context until it pushes one, as in push_context default_context { ... }` | 7.6, 7.10 |
| `'twice' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }` | 7.10, 7.13 |
| `only the arguments of a '..' parameter can be spread, as in f(..values)` | 5.10 |
| `'..' spreads a '[]int' into 'rest', which needs a '[]Any'` | 5.10 |
| `'total' needs a default value, since it comes after the '..' parameter` | 7.2 |
| `'first' can't have a default value, since a '..' parameter comes after it` | 7.2 |
| `a '..' parameter can't have a default value: given no arguments, it is empty` | 7.2 |
| `a procedure takes at most one '..' parameter` | 7.2 |
| `'log' can't be a value: its parameters after '..' take only their default values, which a procedure type doesn't keep` | 3.15 |
| `'log' takes no argument after a spread: 'loc', after its '..' parameter, takes only its default value` | 5.10 |
| `a foreign procedure can't take '..int': C's other arguments are written '..' alone, as in (format: *u8, ..)` | 7.6 |
| `this member's enum isn't known; write it with its enum, as in Mode.FREE` | 3.18 |
| `'Mode' has no member 'FRE'` | 3.18, 5.12 |
| `'.FREE' needs an enum type, not 'int'` | 3.18 |
| `an enum's type must be an integer type, not 'float32'` | 3.18 |
| `enums can only be declared at the top level, for now` | 3.18, 4.1 |
| `#if can't be among an enum's members, for now` | 3.18, 9.2 |
| `expected a member's name, found integer literal` | 3.18, 3.19 |
| `can't assign to 'Mode.FREE': it's an enum's member` | 3.18, 6.4 |
| `can't take the address of 'Mode.FREE': it's an enum's member` | 3.18, 5.13 |
| `can't cast 'Small' to 'Mode'` | 3.14, 3.18 |
| `a switch needs an integer, an enum, a bool, a string, a pointer or a tagged union, not 'float64'` | 6.14 |
| `a case's value must be known while compiling` | 6.14 |
| `a pointer's case can only be null, as in case null;` | 6.14 |
| `this value already has a case at PATH:L:C` | 6.14 |
| `this switch already has a 'case;' at PATH:L:C` | 6.14 |
| `this switch is #complete, but 'Mode.FREE_ALL' has no case` | 6.14 |
| `#complete needs an enum, not 'int'` | 6.14 |
| `#complete needs an enum, not the enum_flags 'Look'` | 6.14 |
| `#complete is for a switch, as in if #complete x == { ... }` | 2.7, 6.14 |
| `'case' can only be right inside a switch's braces, as in if x == { case 1; a(); }` | 6.14 |
| `#through must be its case's last statement` | 6.14 |
| `#through can't end the last case: there's no case after it` | 6.14 |
| `#through can only end a switch's case, as in case 1; a(); #through;` | 2.7, 6.14 |
| `a switch takes no else; its 'case;' runs when no case does` | 6.14 |
| `unions can only be declared at the top level, for now` | 3.19, 4.1 |
| `#if can't be among a union's members, for now` | 3.19, 9.2 |
| `anonymous members are nested too deeply (more than 1000 levels)` | 3.19, 9.4 |
| `'Value' has no member 'z'` | 3.19, 5.12 |
| `a union's literal names its one member, as in Value.{f = 1.5}` | 3.19, 5.17 |
| `a union's literal gives one member; 'i' is given already` | 3.19, 5.17 |
| `member 'i' is given twice` | 3.19, 5.17 |
| `#tagged is for a union, as in Shape :: union #tagged { ... }` | 2.7, 3.20 |
| `a tagged union needs at least one member` | 3.20 |
| `a tagged union's member needs a name, as in circle: Circle;` | 3.20 |
| `a tagged union can't be an anonymous member; declare it, as in Shape :: union #tagged { ... }` | 2.7, 3.20 |
| `a tagged union's tag must be an integer type, not 'float32'` | 3.20 |
| `a 'u8' tag can't count the 257 members of 'Big'` | 3.20 |
| `a tagged union's member is read in a switch: if s == { case .circle; ... it ... }` | 3.20, 5.12 |
| `'Shape.circle' holds a 'Circle'; make one with Shape.{circle = ...}` | 3.20, 5.12 |
| `'Shape.empty' holds nothing; test it with s == .empty` | 3.20, 5.12 |
| `'.circle' needs an enum type, not '*Shape'; write p.* == .circle` | 3.20, 5.6, 6.14 |
| `'Shape.circle' names a member of 'Shape', not '*Shape'; write p.* == Shape.circle` | 3.20, 5.6, 6.14 |
| `'Shape.empty' holds nothing; write Shape.empty` | 3.20, 5.17 |
| `a tagged union's literal names its one member, as in Shape.{circle = c}` | 3.20, 5.17 |
| `a tagged union's literal gives one member; 'circle' is given already` | 3.20, 5.17 |
| `a tagged union's case names one of its members, as in case .circle;` | 3.20, 6.14 |
| `'Shape.circle' already has a case at PATH:L:C` | 3.20, 6.14 |
| `this switch doesn't handle 'Shape.empty'; add its case or a 'case;'` | 3.20, 6.14 |
| `#through can't end a tagged union's case: the next case's 'it' is another member` | 3.20, 6.14 |
| `can't assign to 'it': it's a member of a switched value that isn't a place` | 3.20, 6.4 |
| `'==' compares a tagged union only with a member's name, as in s == .empty` | 3.20, 5.6 |
| `'using' needs a struct or a pointer to one, not 'int'` | 3.21 |
| `'using' can't reach into a tagged union, 'Shape': its members are read in a switch` | 3.21 |
| `'x' is ambiguous: 'a.x' or 'b.x'` | 3.21, 5.12 |
| `a literal can't name 'position', reached through 'entity'; name 'entity', as in Player.{entity = ...}` | 3.21, 5.17 |
| `'*Twice' converts to '*Entity' two ways, through 'a' and through 'b'; take the address of the one meant` | 3.13, 3.14, 3.21 |
| `can't assign to 'id': it's a field of the parameter 'e'` | 3.21, 7.2 |
| `can't take the address of 'id': it's a field of the parameter 'e'` | 3.21, 7.2 |
| `a default value can't use 'id', a field of the parameter 'e'` | 3.21, 7.2 |
| `#run can't use 'id': it's a field of the parameter 'e', which doesn't exist while compiling` | 3.21, 7.8 |

### 9.4 Limits

The compiler limits how deeply a program's constructs nest:

- An expression nests at most 1000 levels: each parenthesis, prefix operator, cast, call, dereference, field, element, compound literal and binary operator is a level above what it holds, so a chain of 1001 `+` is too deep. Deeper is `this expression is nested too deeply (more than 1000 levels)`, at the start of the outermost expression.
- Blocks nest at most 1000 levels, a procedure's body the first: `blocks are nested too deeply (more than 1000 levels)`, at the `{` one too many. A top-level `#if`'s branch is a block for this limit, so top-level `#if`s nest at most 1000 levels, and a procedure declared in branches has its body that many levels down already. In a body an `#if`'s branch is a block too, and so is each `defer`, whose statement is a block of its own (section 6.12): `defer { ... }` is two levels, the `defer` and its `{`, and the one too many is reported at whichever of them it is: a `defer` at its keyword, a `{` at the `{`. A switch's braces are a level, counted at their `{`, its cases' blocks inside it (section 6.14).
- Anonymous members (section 3.19) nest at most 1000 levels inside one another, each one's braces a level: `anonymous members are nested too deeply (more than 1000 levels)`, at the keyword of the one too many. Working out a layout counts each anonymous member's braces as a level around its fields' types, against the limit on declarations worked out inside one another (below): 1000 anonymous members around an `a: [1]int;` are `'S' is nested too deeply in the declarations that need it (more than 1000 levels)`.
- A written type nests at most 1000 levels, each `*`, `[]`, `[N]`, `[..]`, procedure type's `(` and instance's `(`, `Map(K, V)` (section 3.23), one: `types are nested too deeply (more than 1000 levels)`. Types and expressions inside each other count together: an array's count is inside its `[N]` level, and the type of `size_of`, of `type_info` and of a cast is a level below the expression.
- Top-level declarations worked out inside one another (a constant whose value names a constant declared after it, and so on) nest at most 1000 levels: `'A1001' is nested too deeply in the declarations that need it (more than 1000 levels)`. Declared in the order they are needed, a chain of any length compiles. A body a `#run` needs (section 7.8) is worked out inside the declaration or the body holding the `#run`, its blocks, expressions and types counted together from where that one is: a chain of bodies each running the next goes no deeper than 1000 levels either, and the body one too many is reported at its procedure's name, in the same words.
- The default values a call fills in (section 7.2), with those their own calls fill in, nest at most 1000 levels: a default counts its own levels as an expression does, plus the deepest that the default values go of any procedure whose direct call in it leaves parameters out, those the call gives included. So in a chain of procedures whose defaults each call the one before, `p0 :: (x: int = 0)` and `p1 :: (x: int = p0())` on to `p1000`, a call of `p1000()` fills in 1000 levels, and `p1001`'s default is one too many, even declared in that order, which the limit on declarations above lets be of any length: `this default value is nested too deeply with the default values its calls fill in (more than 1000 levels)`, at the start of the default.
- Instances of generic procedures (section 7.11) made inside one another, each by a call in the one before it, nest at most 1000 levels: a generic whose instance for `T` calls it for `*T` would make instances without end. The call that would make one inside the instance 1000 levels deep makes none and has no type: `'grow' is instantiated more than 1000 levels deep, each instance's body making the next`, at the call, followed by the chain of the instances it's in, the innermost and outermost ten. An instance's signature and default values are worked out where the call that makes it needs them, inside what needs that call: a generic whose default value instantiates it with a deeper type meets the limit on declarations worked out inside one another (above) first, said once, at the generic's name, with the chain, and that call and those it's inside have no type. Instances of generic structs (section 3.23) count with them, each made by a type written in the one before it, a struct's fields or a procedure's code: a generic struct whose instance for `T` names one for `*T` behind a pointer would make them without end, and the type that would make one inside the instance 1000 levels deep makes none and has no type: `'Grow' is instantiated more than 1000 levels deep, each instance's fields making the next`, where it's written, with the chain; written in the signature or the body of a procedure instance 1000 levels deep, `b: Box(T);` in `grow :: (v: $T) { b: Box(T); p: *T; grow(p); }`, it's `'Box' is instantiated more than 1000 levels deep, each instance's body making the next`, as for the call that would make the next procedure instance; and a generic procedure called in the fields of a struct instance 1000 levels deep, `a: [#run sz(T)]u8;`, is `'sz' is instantiated more than 1000 levels deep, each instance's fields making the next`. A struct instance held by value is laid out inside the layout that needs it, so a generic struct whose instance holds a deeper one meets the limit on declarations first, said once, at the generic's name, naming the instance too deep, with the chain; that instance has no type.

An `else if` chain, and an `else #if` chain, may have any number of arms.

`rig build` refuses a program that takes more memory than one can, and makes no executable. It finds out as it makes the program, so `rig check` says nothing of it, and what the optimiser removes from an optimised program counts for nothing:

- **The stack.** A procedure's stack frame, which holds its variables and its statements' temporaries (section 10.3), is at most 2147483520 bytes, 128 less than 2 GiB, on every system: `'main' needs more than 2147483520 bytes of stack for its variables, the most a procedure can have`. It is said once for each such procedure, at its largest variable, or at the statement that needs the memory (a call's result, an argument's copy), followed in an instance by its chain (section 7.11); in an optimised program, at the procedure's name when most of the frame is that of procedures inlined into it, and the largest variable may be one the optimiser removed. A smaller frame may still be more than the stack the system gives the program, 1 MiB on Windows and usually 8 MiB on Linux and macOS: the program then fails as it calls the procedure, as a C program would.
- **The program.** On Windows, the code, the global variables and the constants of a program, its C libraries' included, take at most 1996488704 bytes together: Windows starts no larger one. On Linux, code reaches a global variable by a signed 32-bit distance: the constants, which come before the code, take at most 2 GiB, the variables whose first value isn't all zeros, after it, 2 GiB more (a constant that holds an address counts with them), and a variable of zeros, which comes after those, in the order declared, starts within 2 GiB of the code that uses it, wherever it ends. On macOS that distance is 4 GiB, and the constants, which come after the code there, count with the variables. A program past its system's limit is `the program and its variables take more than 1996488704 bytes, the most Windows runs`, or, on Linux, `the program and its variables take more than 2147483648 bytes, the most its code can reach`, and the same with 4294967296 on macOS, at the largest of its variables and constants; when the program's own variables and constants are at most half of the limit, a C library's being the rest, it is said on Windows after `rig: error: `, with no place, and on Linux the linker says it, naming the object, before `rig: error: linking failed` (on macOS its linker says so only from 16 GiB, and nothing does before).

A library's archive (section 10.9) unpacks to at most 1 GiB: more is `it unpacks to more than 1 GiB, which rig doesn't unpack`, said after the archive's path, as deflate packs a run of one byte about a thousand to one, so an archive of a few dozen megabytes could otherwise unpack to more memory than there is (one of a megabyte already unpacks to a gigabyte, the most rig takes). Its paths are at most 4096 bytes long, Linux's `PATH_MAX`, `'NAME...' is a path longer than 4096 bytes, which rig doesn't unpack` with its first 100 bytes shown; below the archive's top directory, a path is at most 3072 bytes long, `'NAME...' is a path longer than 3072 bytes below its top directory, which rig doesn't unpack`, its first 100 bytes shown too, so that a tree that installs on one system installs on the other (section 10.9), and each name in it at most 255, Linux's `NAME_MAX`, within the 255 UTF-16 units NTFS allows: `'NAME' has a name longer than 255 bytes, which rig doesn't unpack`.

A fetch over HTTPS (section 10.9, **The network**) follows at most 5 redirects, `more than 5 redirects` past them; waits at most 30 seconds for a connection to each of the host's addresses, `github.com didn't answer in 30 seconds`, and at most 60 seconds for each piece of the answer, the TLS handshake's among them, `github.com stopped sending for 60 seconds`; reads at most 64 KiB of an answer's headers, `github.com's answer isn't HTTP rig reads: its headers are longer than 64 KiB`, and stops reading there, so a server whose headers never end can't fill the memory; and takes an archive of at most 1 GiB, `it's larger than 1 GiB, which rig doesn't fetch`, as much as an archive may unpack to.

## 10. Implementation

This section describes the compiler in this repository: how it compiles a Rig program (its command line, its stages, and the machine-level conventions of the programs it makes), the interpreter that runs a program's code inside it, and where a project's libraries come from.

### 10.1 The rig command

```text
rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... [--dynamic NAME]...
rig test FILE.rig|DIR [FILTER] [--no-bounds-checks] [--optimize] [--link FILE]... [--dynamic NAME]...
rig check FILE.rig [--stdin | --stdin-for FILE.rig]
rig lsp [--stdio]
rig get [--gitea] URL@TAG [as NAME]
rig fetch [--verify]
rig remove NAME
rig vendor
rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]
rig version [--verbose]
```

**`rig build`** compiles the program whose main file is `FILE.rig` into an executable: that file, Preload (section 2.14) and every file they load or import (sections 2.13, 2.14), each read from its path, which is relative to the current directory when it is not absolute. Once the program has checked with no errors, its top-level `#run`s run (section 7.8): what they print is `rig build`'s own output, and one that fails is an error, which stops the build once they have all run. The options may come in any order. With no file, `rig build` builds `build.rig` in the current directory, the usual name of a build program; when there is none, it is `rig: error: no file given and no build.rig in the current directory`, status 1.

A **build program** (section 7.9) isn't made into an executable: once its top-level `#run`s have run, rig builds the workspaces they made, each a program of its own, with the options the build program gave it, its files, its object file and its executable relative to the build program's directory. The list below, of where the files go and what the options do, is about an ordinary program. A build program's build options do their work, so once it has checked with no errors, and before its top-level `#run`s run, `-o` is refused, `rig: error: -o can't be used with a build program; its build options set the output`, and `--no-bounds-checks` likewise, `rig: error: --no-bounds-checks can't be used with a build program; its build options set the bounds checks`, and `--optimize` likewise, `rig: error: --optimize can't be used with a build program; its build options set optimize`, and `--link` too, as a workspace can't be given a file to link yet, `rig: error: --link can't be used with a build program, for now`, and `--dynamic` likewise, `rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries` (only the first of them is said, in that order, when several are given), each with status 2. A program with errors has them reported, status 1, before any of them is. A workspace's libraries (section 7.6) are linked by the default rule, statically when there is a static file, but for those its build options' `dynamic` names (section 7.9).

- The executable is written to the current directory, named after the main file without its directory and its `.rig`: `hello.exe` on Windows, `hello` on Linux, for `src/hello.rig`.
- `-o OUTPUT` names the executable otherwise. On Windows a name whose file name has no extension gets `.exe`. An output ending in `.rig` is refused: `rig: error: the output 'hello.rig' ends in .rig; is it the source file?`. So is an output that names a directory, its last part empty, `.` or `..` (`out/`, and `out\` on Windows, `.`, `bin/..`), or on Windows only dots and spaces, a dot among them (`out/...`), which Windows takes for the directory it's in, as it drops the dots and spaces that end a name: `rig: error: the output 'out/' names a directory, not a file`. Both are refused before the program is read, status 1. The executable's directory is made if it isn't there, with every directory above it that's missing: `rig build hello.rig -o bin/x64/hello` makes `bin/x64`. It is made once the program has compiled with no errors, before anything is written, so a build that fails before then makes none (one of a program that takes too much memory, section 9.4, fails later, and leaves it). One that can't be made, because a file is in its place say, is `rig: error: cannot create 'bin/x64': MESSAGE`, status 1, with the system's reason, and nothing is written. Whether `-o` names it or not, an executable whose path is a directory already is refused once the program has checked with no errors, before its top-level `#run`s run: `rig: error: the program would be written to 'hello', which is a directory`, status 1. On Windows this is the `.exe`'s path, so a directory `hello` doesn't stop `hello.exe`. A directory that's there but can't be written is the linker's error (section 10.6).
- `--no-bounds-checks` leaves out every bounds check (section 8.5) of the program. The code that `#run`s run while compiling keeps them (section 7.8).
- `--optimize` builds the program through LLVM's `default<O2>` pipeline (section 10.2), as a workspace with `optimize` is (section 7.9), and the report gets its `optimising` line. The code that `#run`s run while compiling is unaffected. `rig test` takes it too, and optimises the test program.
- `--quiet` leaves out the report (below). It is no build option, so a build program takes it too.
- `--link FILE` links the object file (`.obj` on Windows, `.o` on Linux) or static library (`.lib`, `.a`) `FILE` into the executable, after the program's own object file, so the program's foreign procedures can call C of the user's own, compiled for the platform (section 7.6): `rig build game.rig --link physics.o`. rig gives the linker each file by its absolute path, so a name starting with `-` or `@`, or with `/` on Windows, is a file's like any other, which the linker never takes for an option or for a file of more arguments of its own. It may be given any number of times, and the files are linked in the order given, where section 10.6's command lines have `OBJECTS...`. Each must be a file rig can read, which is checked before the program is read: one that isn't is `rig: error: cannot read 'physics.o': MESSAGE`, status 1, with the system's reason, a directory's the same however it's named (`obj`, `obj/`, or `obj\` on Windows). What is in it is the linker's to judge, and a name it lacks is the linker's error. The `#run`s don't see these files (section 10.8).
- `--dynamic NAME` links the program's library `NAME` (section 7.6) dynamically, through its DLL or `.so`, where by default a library with a static file links statically: `rig build game.rig --dynamic raylib`. `NAME` is every library of that name, the program's or a module's; when two scopes or more declare one, it is a mistake, `rig: error: --dynamic shared names libraries of two modules, a and b; write --dynamic a.shared or --dynamic b.shared` (of two scopes, `the program and a`, when the program's is one), and `MODULE.NAME` names the one `MODULE` declares, `program.NAME` the program's own. `--dynamic all` links every library that has a dynamic file dynamically, and leaves one with only a static file static. The option may be given any number of times, the same name twice or `all` beside a name included. Whether a name is a library's is known only once the program has checked, and before its top-level `#run`s run, each mistake said alone, status 1: a name that is no library's, `rig: error: --dynamic rayblib names no library of the program`, unless a `#library`, `#system_library` or `#system_framework` of that name (of that module, for `MODULE.NAME`) is declared in a branch of a top-level `#if` (section 4.9) of the files the program read, taken or not, so that one command line serves every system; and a library that has no dynamic file, `rig: error: --dynamic greet: greet has no dynamic library (looked for lib/greet.dll)`, or on Linux `(lib/libgreet.so isn't an ELF shared library)` when its `.so` is no shared library (section 7.6). A system library is always dynamic, so naming one changes nothing.
- The object file, one for the whole program, is written to a directory `.build` in the current directory, made if needed, named after the main file: `.build/hello.obj` on Windows, `.build/hello.o` on Linux. A `--link` file there by that name, or one the object's path leads to through a link, would be written over before the linker read it: that is an error before the top-level `#run`s run, `rig: error: the program's object would be written to '.build/hello.o', which is a file it links`, status 1. On Windows the import libraries of the DLLs the program links (section 10.6) are made in `.build/imports/`, and on Linux the copies of the shared libraries it links by name in `.build/libs/`.
- Each dynamic library of the program's own (not a system library) is copied next to the executable once it is linked, so the program finds it wherever it is run from: on Windows as its DLL's name, `raylib.dll`; on Linux as its SONAME when it has one, the name the program asks the loader for, `libraylib.so.620`, else as its file's name, `libraylib.so`; on macOS as its file's name, `libraylib.dylib` (section 10.6). On macOS the program records a dylib's install name, the name it asks the loader for, and finds `@rpath/libraylib.dylib` beside it through its rpath, `@executable_path`: so a dylib must have the install name `@rpath/FILE`, `FILE` being its file's name, and one with any other is an error at its string, `lib/libgreet.dylib has the install name '/usr/local/lib/libgreet.dylib', not @rpath/libgreet.dylib; set it with install_name_tool -id`, which says how to give it one (`install_name_tool -id @rpath/libgreet.dylib lib/libgreet.dylib`). A copy whose target is the library's own file is skipped: an executable written into its library's directory, on Windows, or on Linux for a library copied as its file's name, which has no other SONAME. On Linux a copy is written beside its target and renamed over it, so a copy an earlier build left is replaced, never rewritten in place, and a program still running from that build keeps the library it loaded; on Windows a DLL a running program has loaded can't be written over, and the copy fails. Two different files that would be copied as one name are an error before anything is linked, `rig: error: two libraries would be copied beside the program as 'libgreet.so': A and B`, status 1, and so are a copy that would be written over the executable, `rig: error: the library copy 'out/shared.dll' would replace the program`, or over its PDB, `rig: error: the library copy 'out/shared.dll' would replace the program's PDB` (no library is copied by a PDB's name: on Windows, a copy whose path is a link to the PDB), and an executable that would be written over a file the program links, a library's file or a `--link` file, `rig: error: the program would be written to 'lib/shared.dll', which is a file it links`, all before the top-level `#run`s run, status 1, paths being compared as files, a link at one followed or not as the file is written (section 7.9, **What a workspace writes**): `-o out/latest`, a link to a `--link` file, replaces the link and leaves the file as it was; and a copy that fails is `rig: error: cannot copy 'A' to 'B': MESSAGE`, status 1. A workspace's are said with its name first (section 7.9).
- On Windows the program's debug information is written beside it: the executable's name with `.pdb` for its `.exe` (in any case), `hello.pdb` for `hello.exe`, or with `.pdb` added to a name with another extension, `out.bin.pdb` for `out.bin` (section 10.7).
- On macOS it is written beside it too, in a directory named as the executable with `.dSYM` added, `hello.dSYM` for `hello`, `out.bin.dSYM` for `out.bin`, where `lldb` looks for it (sections 10.6 and 10.7). One already there is replaced. One that can't be written is `rig: error: couldn't write 'hello.dSYM': MESSAGE`, with what `dsymutil` said, status 1, the executable already linked.

**The report.** A `rig build` that succeeds ends with a report of where its time went, on its standard output, after everything the `#run`s printed: the main file's path as it was given, then a line for each part of the build with its time in milliseconds, to two decimals, and the total, with the lines compiled and how many a second. The parts are the stages of section 10.2, stages 1 to 3 on one line and stage 6 on two or three, and the `#run`s, on a line of their own (below). For `rig build hello.rig`, hello world's two lines and Preload's:

```text
hello.rig
  loading          0.57 ms
  checking         0.04 ms
  #run             0.00 ms
  lowering         0.04 ms
  llvm module      0.90 ms
  object file      2.47 ms
  linking         38.66 ms
  total           42.81 ms  84 lines, 1962 lines/s
```

- `loading` is stages 1 to 3: reading the files, lexing and parsing them, and deciding the top-level `#if`s (section 4.9).
- `checking` is stage 4, less the time of the expression `#run`s and the `#modify` blocks it runs, which is `#run`'s.
- `#run` is every `#run`'s, expression and top-level, and every `#modify` block's run (section 7.12), each from lowering what it reaches into the compile-time module to its end on the interpreter, the first one's setting up of the compile-time world included (sections 7.8 and 10.8).
- `lowering` is stage 5.
- `llvm module`, `optimising` and `object file` are stage 6: the IR into LLVM's module, which LLVM verifies; the module through LLVM's `default<O2>` pipeline, a line only for a workspace with `optimize` (section 7.9) or a program built with `--optimize`; and the object file's code made and written.
- `linking` is stage 7, with finding and choosing the program's libraries, done once it has checked (section 7.6), and, on Windows, making their import libraries, and copying the dynamic ones next to the executable (section 10.6).
- `total` is the whole compilation's, from before the main file is read to the executable written: a little more than its stages' sum.

The lines are those of every file the program read, each counted once however many times it is loaded: the main file, Preload, every file they `#load`, every file of every module they import, and a workspace's other files (section 7.9). A file in an `#if` branch not taken isn't read, so isn't counted. A file's lines are those section 2.2 numbers: one for each line break, and one more when text follows the last.

A build program's report (section 7.9) has its own stages under its path (`build.rig` when no file was given), which stop at `#run`, since it isn't lowered (section 10.2), its total ending when its top-level `#run`s have; then each workspace's it built, in the order they were made, under `workspace 'NAME'`, its total from before its first file is read to its executable written, its lines its own program's, Preload's included; then `all`, the whole `rig build`'s time, and every block's lines together. For `tests/build/two_workspaces`, after what its `#run`s printed:

```text
build.rig
  loading          0.68 ms
  checking         0.05 ms
  #run             0.23 ms
  total            0.98 ms  178 lines, 181633 lines/s
workspace 'greeter'
  loading          0.35 ms
  checking         0.01 ms
  #run             0.02 ms
  lowering         0.04 ms
  llvm module      0.66 ms
  object file      2.67 ms
  linking         41.35 ms
  total           45.26 ms  99 lines, 2187 lines/s
workspace 'counter'
  loading          0.49 ms
  checking         0.02 ms
  #run             0.03 ms
  lowering         0.02 ms
  llvm module      0.20 ms
  object file      1.33 ms
  linking         36.25 ms
  total           38.48 ms  98 lines, 2547 lines/s
all               84.90 ms  375 lines, 4417 lines/s
```

Each time is measured once, around its stage, on a clock that only goes forward. The times differ from one build to the next, and the first program a `rig build` compiles pays for setting LLVM up in its `llvm module`. A build that fails prints no report, even when some of a build program's workspaces were built, and nor does one that a `#run` ends with C's `exit`, whatever status it gives (section 7.8). `rig check` prints none.

**`rig check`** reads and checks the program as `rig build` does, the files it loads or imports included, prints the same diagnostics, but for those found only as the program is made (sections 7.9 and 9.4), and stops: it writes no file. A build program is checked as any program is, and builds nothing (section 7.9). Checking runs the program's expression `#run`s, since types can depend on them (`[LIMIT]int`), and the `#modify` blocks of the generics it uses, which decide their instances (section 7.12), and what they print goes where it would from any program, to `rig check`'s standard output or its standard error; it never runs the top-level `#run`s, which it checks all the same (section 7.8), so a program whose only error is a top-level `#run` that fails checks with none. It checks the program for the system rig runs on, as `rig build` builds it: only the taken branches of its `#if`s (section 4.9), so on Windows a branch for Linux shows its syntax errors and nothing else. With `--stdin` it reads the main file from standard input, which lets an editor check text that is not saved. `FILE.rig` is then the name its diagnostics give it, and its `#load`s, and its project (below), are found from `FILE.rig`'s directory, as if the text were in that file; the file need not exist. The files it loads are read from disk. With `--stdin-for LOADED.rig` (the usage's second `FILE.rig`) the program is `FILE.rig`'s, read from disk, but for `LOADED.rig`, whose text is read from standard input wherever the program loads or imports it (Preload's `module.rig` included, which every program imports, section 2.14), which lets an editor check a file a program loads as part of that program: checked alone, it would have no `main`, and the names the program's other files declare would be unknown. `LOADED.rig`, like `FILE.rig`, is a path from the current directory, not from `FILE.rig`'s; it is then known as `#load` knows a file (section 2.13), so the `#load` may write its path otherwise (`./b.rig` or `sub/../b.rig` for `b.rig`, and on Windows `B.RIG`), and it need not exist. Its diagnostics name it as its `#load` does, or by its absolute path when it is a module's `module.rig`, Preload's included (section 2.14). When `LOADED.rig` is `FILE.rig` itself, the option is `--stdin`.

**`rig lsp`** is Rig's language server, which an editor starts and talks to over its standard input and output with the Language Server Protocol 3.17: JSON-RPC 2.0 messages, each after a `Content-Length` header. It writes a log to its standard error, which editors show as the server's output, and nothing but messages to its standard output. `--stdio`, which some editors add, changes nothing. It takes positions in UTF-8 when the editor offers them, and in UTF-16 otherwise. It keeps the text of each document the editor has open, through every edit, in place of the file's. The settings it reads, from `initializationOptions` and from the `rig` section of a configuration change, are `runCompileTimeCode` (`true` unless the editor says otherwise; `false` in a workspace the editor doesn't trust), `check` (`onType`, `onSave` or `off`), `checkTimeout` (seconds, `0` for no limit, 10 by default), `checkDelay` (milliseconds of pause before a check, 150 by default), `main` (a program's main file, or a list of them, relative to the first workspace folder) and `exclude` (a list of globs, empty by default: `*` any characters within a name, `**` any number of names, `?` one character). It finds the programs of the workspace's folders: each `.rig` file no other file there loads or imports is a program's main file, checked as a build program when it or a file it loads or imports from its project imports `Compiler` and none of them declares `main`, else as a test program when one of them has `#test` procedures; so is each project's own module and the `main` setting's file. Each project's own module, and a module of its `modules` directory that nothing imports, is checked as a module, whatever it holds. An `#import` in any of a program's files is looked up from its main file's project, as `rig build` looks it up. Directories whose names start with `.`, the two directories rig's own modules are in, the cache and vendored libraries (section 10.9), and the files and directories the `exclude` setting's globs match, relative to a workspace folder, are left out: a glob that matches a directory leaves out everything under it, as `examples` and `**/node_modules` do, and a directory every file of which a glob matches, as `tests/**` matches every file of `tests`, isn't looked in. An excluded file is checked, alone, only while it is open. A directory the editor says was deleted takes the files under it out of the programs, and one it says was created, or renamed into, brings its files in. It checks each program in a child process of its own, `rig lsp-check`, with the editor's unsaved texts: every program once it has found them, and again when a file it holds changes, `checkDelay` milliseconds after the last edit; a newer edit stops a check that runs and starts it again, a check that runs past `checkTimeout` is stopped, and at most as many run at once as the machine has processors, up to 4. With `check` set to `onSave`, an edit is checked when its file is saved, and with `off` nothing is checked. With `runCompileTimeCode` false, the child runs no compile-time code (sections 7.8 and 7.12). It publishes each file's diagnostics: those of every program whose check read it, the same message at the same place once, in every file of the project, open or not, and clears them once no check finds them. An error in a library's file, or in rig's own modules, is shown where the project reaches it, its own place said in the message: on the first place in a project file that the lines after its caret name, a failed `#run`'s frame (section 7.8) or its instance's chain, where the call that made a generic procedure's instance starts or where a generic struct's instance was written (sections 7.11 and 3.23); else on the `#import` that reaches it; else at the start of the program's main file, as Preload's errors are, which every program imports without a string. A file open in no workspace folder, or left out by `exclude`, is checked alone, and what that check finds is shown in that file only, not in the files it loads. Where a document was edited after its check began, its diagnostics move with the edits, and one inside an edited range waits for the next check. A check that runs past `checkTimeout`, or that ends without an index, is said on the program's main file, with the last check's diagnostics kept: `checking took longer than 10 s and was stopped`; `rig lsp-check stopped without an answer (exit status N)` when its `rig lsp-check` exits with a status other than 0 (it crashed, a `#run` called `exit` with that status, or C that a `#run` called ran a Rig procedure outside every call the run makes, section 10.8); `rig lsp-check's output isn't an index: WHY` when it exits with 0 but its output isn't one (a `#run` that called `exit(0)`, which leaves no output, among them); and `rig lsp-check couldn't be started: WHY`; a program that can't be loaded says why there. With `check` set to `off`, nothing is shown. Its own request `rig/idle`, for tests, is answered with `null` once nothing is being scanned or checked or waits to be, every message after it waiting for that answer. It answers questions about the code from each program's last check, the positions mapped through the edits made since, never waiting for a check (a rename, below, waits): a position in text typed since, or a name edited since, has no answer until the next. Of a file's programs, the first that knows the place, and what it names as it still is, answers. Hover shows a name's declaration, as one line of Rig, and the comment of `//` lines right above the line it starts, as the text is now; on a call or a member, away from its names, the expression's type. Go to definition goes from a name to its declaration, from a named import's name to its module's `module.rig`, and from a `#load`'s or an `#import`'s string to the file it names; go to type definition from a name to its type's struct, union or enum, from an enum's member to its enum, and from a type alias to the struct, union or enum it names. Find references lists a declaration's uses in every program that reads its file, each place once; document highlights, its uses in the file, in every program of the file. A file's symbols are its top-level declarations, with struct and union fields and enum members under theirs; the workspace's symbols are the project's top-level declarations whose names hold the query's letters in order, in any case. A name in a generic's body whose meaning depends on its type parameters means what it means in the generic's first instance. A name in an `#if` branch not taken is known from another program of its file that takes the branch; with none, only the branch's declarations are, what the check left unknown, an inferred type among it, left out (a top-level branch's are still shown and listed, as the taken branch's are), and not the names the branch uses. Nothing is known of a built-in name. In a library's files and in rig's own modules, neither a procedure's parameters and locals nor an expression's type is known; their top-level declarations, fields and enum members, and the uses of these, are. Completion lists, after a `.`, the members of the value before it: a struct's or an untagged union's fields (a tagged union's value has none: its members are read in a switch), an anonymous member's and those its `using` fields reach included, through one pointer; an array's, a view's, a resizable array's and a string's `count` and `data`, and a resizable array's `allocated` and `allocator`; after an enum's name its members, after a tagged union's name its members that hold nothing, and after a named import's name its module's public names (those starting with `__`, here too, only when the word typed does, below). After a `.` with nothing before it, it lists the members of the enum the value must be, or of the tagged union those that hold nothing (all of them in a `case`), where that is known: a declaration's written type, the other side of an assignment, `==` or `!=`, a switch's subject in a `case`, a call's argument, a `return`. Elsewhere it lists the names visible at the place, nearest first: the locals declared above it, the parameters, a loop's `it` and `it_index` or a case's `it`, the fields a `using` parameter brings, the file's and its module's top-level names, the public names of the modules it imports and Preload's (those starting with `__` only when the word typed does), the built-in types and procedures, `OS` and `Operating_System`, the keywords that are values or start one (`true`, `false`, `null`, `cast`, `context`), and, where a statement or a declaration can start, every keyword; after `#`, the directives, only those that start one where one starts. Each name shows its declaration, and its comment once picked. Completion and signature help read the text as it is now, a place in text typed since standing where it was typed, so they answer there too; the names a check hasn't seen yet are known after the next one. Signature help, inside a call's parentheses, shows the procedure's declaration, as written, with the parameter the argument at the place fills marked, by the commas before it (a `..` parameter for every argument from it on), and the procedure's comment. Inlay hints show the type of each `x := value` declaration after its name, `: int`, where the declaration is as the last check read it; after each check it asks the editor, when it can be asked, to show them again. Rename renames a local, a parameter, a field, an enum's or a union's member, or a top-level declaration of the project's own, and every use of it in every program that reads its file, in open files and closed ones, never a comment or a string. It waits until those programs, and the other programs of the files it edits, have been checked since the last edit, asking for a check when none is on its way, for at most `checkDelay` and `checkTimeout` after it was asked (with no limit when `checkTimeout` is 0); it refuses when one of those programs hasn't been checked since the last edit and checking is off, when a check it waits for ends without an index or its program can't be loaded, when its document is edited while it waits, with `check` set to `onSave` when a file of a program whose check it asked for is edited while that check runs (with `onType`, that edit's own check is waited for instead), and when a use isn't where the last check saw it. It refuses, saying why and where, when the name is a library's or rig's own, predeclared, the program's `main`, a `#foreign` procedure's C name (one written after the library, `#foreign libc "puts"`, leaves the procedure's name free) or declared only in an `#if` branch not checked here; when the new name isn't a name, is a keyword or predeclared (a built-in type's name too), is `main` for a top-level declaration of the main file or the files it loads, is declared already where the old one is, is already a member of the struct, union or enum the old one is a member of, or would change what any written name means, hiding one or being hidden; when either name is written where no check here knows what it means: an `#if` branch not taken, a file only such a branch loads, a file of the project the exclude setting leaves out or no program reads (for a name that isn't a local's or a parameter's, every `.rig` file of its project is read, and one that can't be, or a project of too many, refuses too), a generic's body no call instantiates, a statement with an error; when another program that reads a file it edits means another declaration by the name there; or when a use reaches it through a generic's body, whose meaning depends on the instance. After `shutdown` and then `exit` it exits with status 0; with 1 after an `exit` with no `shutdown` before it, when its input ends, or can't be read, with no `shutdown`, when a message's header isn't right (it then can't tell where the next message starts), and when it can't write a message to its standard output (the editor has gone), even after a `shutdown`.

**`rig lsp-check`** is `rig lsp`'s child, not a command for people: it reads one JSON object on its standard input, `{"main": PATH, "mode": "program" | "test" | "module" | "build", "run_compile_time_code": BOOL, "overlays": {PATH: TEXT, ...}}`, every `PATH` absolute, and checks the program as `rig check` does: for `test` as `rig test` makes it, and for `module`, whose `main` is a module's `module.rig`, as `rig test DIR` makes it, DIR that file's directory. Each overlay's text is read in place of its file's wherever the program loads or imports it, and an overlay of a file the program never reaches is ignored. It writes one JSON object, the program's index, on its standard output: its diagnostics, and what every name written in it means, each place a byte offset into its file's text (`src/lsp_check.h` describes every field). What its code prints, a `#run`'s included, goes to its standard error. With `run_compile_time_code` false it runs no expression `#run` and no `#modify` block (sections 7.8 and 7.12). It exits with 0 when it wrote the index, errors or not: a program that can't be loaded (its main file can't be read, Preload can't be found or read, its project's `rig.lock` can't be read or isn't right, or, for `module`, `rig test DIR` would refuse the module) gives an index that says so, and the reason on its standard error; with 1 when its standard output can't be set aside, its input can't be read or isn't right, or the index can't be written, when C that a `#run` called runs a Rig procedure outside every call the run makes, with one line on its standard error and no diagnostics (section 10.8), and no index unless it had written it by then, as when an `atexit` handler is one, and on Linux when the `rig lsp` that started it, whose pid it is given in `RIG_LSP_SERVER_PID`, has already ended, so a check never runs on with no server to read it; and, when a `#run` calls `exit`, with that status, as `rig check` does.

**`rig test`** builds and runs the tests of a program or of a module, the procedures marked `#test` (section 7.14), and says how they went. Its first argument is a `.rig` file, the main file of a program read as `rig build` reads it, or a module, a directory with a `module.rig` or that `module.rig` itself (below). A second word, any other that doesn't start with `-`, is the **filter**: a test runs when its name contains it. `--no-bounds-checks`, `--optimize`, `--link` and `--dynamic` mean what they mean to `rig build`, for the test program, and `-o` and `--quiet` are for `rig build` alone: `rig: error: rig test takes no -o` (`--quiet`), alone, with exit status 2. A target that is neither a `.rig` file nor a directory is `rig: error: 'notes.txt' isn't a .rig file or a directory`. The program needs no `main`, and its own isn't where the test program starts, though a test may call it (section 7.14). In the program's project (below) `rig test` runs the tests of the code that the project's programmer wrote: the program's own files' and those of the project's modules the program imports, never a library's or those of the modules that ship with rig (section 7.14); given a module, only its own.

- **A module.** `rig test modules/geo` tests the module `geo` as a program that does `#import "geo";` and nothing else would: its `#scope_module` and `#scope_file` names mean what they mean to its users, and its project is the one around it (below), so its own `#import`s find what they would. NAME is the directory's own name, or, when the directory is the project's own module's, the `module.rig` beside the project's `rig.lock`, the lock's `module` line. With no `rig.lock` on the way the name is the directory's own too, and a directory in a `modules` directory, rig's own `modules/Basic` say, is found from the directory around that `modules`, as an import of it would find it. Only that module's tests run, whoever's module it is, and not those of other modules it imports. Modules are found by name, never by path (section 2.14), so the directory must be the one `#import "NAME";` finds from that project: any other, a directory that another module of that name takes the place of (a module of rig's that the project has its own of, say), is `rig: error: 'vendor/geo' isn't the module 'geo' this project finds; that is 'DIR'`, DIR being the directory that name finds. A library of the project's lock, a copy in `modules` included, is no module of the project's own: `rig: error: 'modules/geo' is the library 'geo' (rig.lock): rig test tests the project's own modules`. A directory with no `module.rig` is `rig: error: 'modules' has no module.rig`, and one whose `module.rig` is its project's own, beside a `rig.lock` that has no `module` line, is `rig: error: .'s rig.lock names no module: add a 'module NAME' line to test it`, the target named as it was given. The module's tests are named `geo.test_area`; one with none is `rig test: no tests in module geo` (below).
- **The test program** is made as `rig build` makes a program, its object file and its executable in the `.build` directory of the current directory, named after the main file, or the module, with `-test` added: `.build/main-test.exe`, with `.build/main-test.pdb` beside it, on Windows, and `.build/main-test` on Linux, so a debugger can run it. No report is printed. It is checked first, as `rig build` checks, with the same diagnostics and exit status 1 when it has errors, and nothing runs; a `#run` that fails is one of them (section 7.8). A file it would write over another is refused as `rig build` refuses one, before its top-level `#run`s run, with exit status 1: `rig test main.rig --link .build/main-test.o` is `rig: error: the program's object would be written to '.build/main-test.o', which is a file it links`.
- **The run.** The test program runs in the current directory, as a program that `rig build` made would if it were run from there, with the filter as its only argument, when there is one, and attached to the terminal `rig test` is run from: what it writes appears as it is written, a test's name before the test runs (section 7.14). Every test runs in that process, one after the other, the program's own first, in load order (section 2.13), then each module's, so a test that stops the process, a runtime error (section 8.1) say, stops the run, and the tests after it don't run. The test program's exit status is `rig test`'s: 0 when every test that ran passed, those skipped included; 1 when a test failed, or when the filter was given and no test's name contains it, a typo most likely (`no test's name contains 'mni'`, written by the runner, with nothing run); and 101 when a runtime error ended the process in a test, as it ends any program's. A test program that can't be started is `rig: error: cannot run 'PATH': MESSAGE`, with exit status 1. Stopping `rig test` stops the test program, so a hung test never runs on after it: on Windows the program, and what it started and left running, ends when `rig test` ends, however it ends (an editor ending its task, a CI's timeout, the console closing), while a Ctrl+C or Ctrl+Break at the console, which reaches the program too, is left to the program, and `rig test` ends when it does, with its status. On Linux a SIGINT, SIGTERM or SIGHUP that `rig test` is sent is passed on to the program, and `rig test` ends when it does: by that signal when it ended the program, as it would have with no program to pass it on to (a shell running `rig test` in a loop stops at Ctrl+C), and otherwise with its status.
- **No tests.** A program with no test among those that run is still checked, as `rig build` checks it, its own `main` where it starts: with errors, they are said, with exit status 1, as above. With none it is `rig test: no tests in main.rig's program`, the main file as it was given, and a module `rig test: no tests in module geo`, on `rig test`'s standard output, with exit status 0, and nothing is built.
- **A build program** (section 7.9) builds other programs and is no program itself, so `rig test` has none to make of it: given one, the main file of a program that reaches the Compiler module and declares no `main`, it says `rig: error: 'build.rig' is a build program; rig test tests programs and modules`, the main file as it was given, with exit status 1, whether it has tests or not. What a build program shares, in a module of the project, is tested as that module.
- **The exit status** of `rig test` is the test program's, as above, or 1 when the program has errors, can't be loaded, or has a `--link` file that can't be read, would write a file over another (above), can't be built or linked or run, or its `Testing` lacks a name that the test program needs (section 7.14), or a module's target is refused, or the main file's program is a build program (above); and 2 when the command line is malformed: no target, a second filter, `--no-bounds-checks` or `--optimize` twice, `--link` or `--dynamic` with no name or an empty one, or a word starting with `-` that is none of its options, `--stdin-for` or `--verbose` say, which is never taken for the target or the filter, in which case the usage is printed, and `-o` or `--quiet`, which it isn't.

**The project.** A program's **project** is the directory of the nearest file named `rig.lock` above its main file: rig makes the main file's directory absolute, by its text alone, so that neither the file nor its directory need exist (`rig check --stdin`), and looks in it, then in each directory above it up to the root, for a regular file of that name; a directory named `rig.lock` doesn't count. With none on the way, the project is the main file's own directory. `rig build` with no file starts from the current directory, where `build.rig` is, and a build program's workspaces are in its project (section 7.9). The project is where the program's own modules are (section 2.14): its `modules` directory, and its own module, the `module.rig` beside its lock, when the lock names one. The lock is read before anything else, a line at a time, a line ending at a line break, its words separated by spaces and tabs (a carriage return between them counts as one), a UTF-8 byte-order mark (EF BB BF) at its very start ignored, as before a source file's text (section 2.1):

- Blank lines, and lines whose first word starts with `#`, are skipped.
- The first other line is `rig.lock 1`, the lock's format.
- When the next such line's first word is `module`, its second word is the name of the project's own module, which must be a module's name (section 2.14), and not `Preload`, which is always rig's: `module shapes` makes `#import "shapes";` the project's `module.rig`. A `module` line anywhere else is `a module line comes right after 'rig.lock 1'`. A line of a dependency's shape, four words, or six whose fifth is `via`, each a word more with the `gitea` marker (section 10.9), whose second word starts with `https://` or `file://` as a URL does, is a dependency's wherever it is, even when its first word is `module`: a library may be named `module`. Any other line starting with `module` is a module line, so `module shapes # mine`, with a comment the lock has no place for, is `expected 'module NAME'`.
- The lines after those are the project's dependencies (section 10.9).

A project whose lock names its own module, `shapes`, its `module.rig` beside the lock, and a program of the project that imports it:

```rig file=rig.lock
# rig.lock
rig.lock 1
module shapes
```

```rig file=module.rig
#import "Basic";

describe :: () {
    print_line("a module of the project's own");
}
```

```rig
#import "shapes";

main :: () {
    describe();
}
```

The program prints:

```text
a module of the project's own
```

A lock that isn't right is said alone, before anything is checked, with status 1: `rig: error: LOCK:LINE: MESSAGE`, LOCK being the lock's absolute path and LINE its line, from 1, and MESSAGE one of `expected 'rig.lock 1', the lock file's format` (at line 1 when the lock has nothing but blank lines and comments), `rig.lock format 2 isn't one this rig reads; it reads 1`, `expected 'module NAME'` (a module line with no name, or with more than one word after it, but not a dependency's shape with a URL second), `'x-y' isn't a module's name`, `'program' isn't a module's name: it names the program's own scope`, `'Preload' isn't a name for the project's own module: Preload is always rig's` and `a module line comes right after 'rig.lock 1'`, or one of a dependency line's (section 10.9). One that can't be read is `rig: error: cannot read 'LOCK': MESSAGE`, with the system's reason.

**`rig get`** adds a library to the project's `rig.lock`, or moves the line of its name to another tag, and puts its tree in the cache, fetched and checked as `rig fetch` does (below), with the libraries its own `rig.lock` names, at any depth, each marked `via` the libraries that need it (section 10.9); it and `rig fetch` are the only commands that fetch anything. Its project is that of the current directory, found as `rig fetch` finds it; with no `rig.lock` at or above the current directory, it makes one there. Its word splits at its last `@`, into the library's URL and its tag (section 10.9): the URL of a repository on github.com, gitlab.com, codeberg.org or gitea.com, as in `rig get https://github.com/WoozChucky/rig-json@v0.1.0`, whose tag's archive the host serves over HTTPS, or a `file://` URL of a directory holding a library's archives. With no `@`, or nothing after it, it is `rig: error: 'file://vendor/rig-json' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`. The library is named by `as NAME` when it is given, else by its own `rig.lock`'s `module` line, else by its URL's last part without `rig-` (section 10.9). `--gitea`, before the URL, says that the URL's host is a Gitea or Forgejo server, one rig doesn't know by name, which the library's line then marks (section 10.9). It says what it did on its standard output, and why it couldn't on its standard error, `rig: error: MESSAGE`, having changed no lock (a refusal writes nothing, and trees may stay in the cache when only the lock, or a later tree, couldn't be written, section 10.9):

```text
$ rig get file://vendor/rig-json@v0.1.0
added json v0.1.0
added utf8 v1.2.0 via json
$ rig get file://vendor/rig-json@v0.2.0
updated json v0.2.0 (was v0.1.0)
$ rig get file://vendor/rig-json@v0.2.0
json v0.2.0 is in rig.lock already
$ rig get file://vendor/rig-chess@v1.0.0
rig: error: json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get file://vendor/rig-utf8@TAG to choose one
$ rig get file://vendor/rig-utf8@v2.0.0
updated utf8 v2.0.0 (was v1.2.0); it's a direct dependency now
kept utf8 v2.0.0, which json wants at v1.2.0
$ rig get file://vendor/rig-chess@v1.0.0
added chess v1.0.0
```

After the line of the library asked for, it prints a line for each other line of the lock that changed, as `added utf8 v1.2.0 via json` (section 10.9), then a note for each copy `rig vendor` made that the lock no longer has, or no longer has at its tree (below). A library whose line has a `via`, asked for itself, becomes a direct dependency: its line is written without the `via`, and, at the tag and the `gitea` marker it has, `utf8 v1.2.0 is a direct dependency now` is printed; otherwise `; it's a direct dependency now` follows the line said for another tag, `updated …`, or for another marker, `… is marked gitea now` or `… is no longer marked gitea`, as in `x v1 is marked gitea now; it's a direct dependency now`. Two libraries that need one library at different tags are a clash, which `rig get` refuses, writing nothing, until a direct `rig get` of that library chooses its tag for every library, as above.

**`rig fetch`** fills the cache (section 10.9) with the libraries the project's `rig.lock` names, so that its programs build; only it and `rig get` fetch anything, and a build never does. Its project is that of the current directory: the nearest `rig.lock` at or above it, found as a main file's is (above). With none, it is `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one`, DIR the current directory, absolute, and a lock that can't be read or isn't right is said as for `rig build`. It takes the lock's dependency lines in their order. A library whose tree the cache holds already is left as it is. Any other is fetched from its URL at its tag, over HTTPS from its host for an `https://` URL, or read from a directory for a `file://` one, its files checked against its line's checksum, and put in the cache, and `fetched NAME TAG` is printed. With `--verify`, each library whose tree the cache holds is hashed again, from the disk, and `verified NAME TAG` is printed when its files still have the lock's checksum. A library that can't be fetched or verified is said, `rig: error: MESSAGE` (section 10.9), and the lines after it are fetched all the same. What it prints goes to its standard output, the errors to its standard error:

```text
$ rig fetch
fetched json v0.1.0
fetched utf8 v1.2.0
$ rig fetch --verify
verified json v0.1.0
verified utf8 v1.2.0
```

**`rig remove NAME`** takes the library `NAME`, a direct dependency, out of the project's `rig.lock`, and the lines it alone needed with it: the lines the libraries' own locks reach are rebuilt from the direct lines left, as `rig get` rebuilds them, each library's lock read from the cache (section 10.9). Its project is found as `rig fetch` finds it; with none, it is `rig: error: there's no rig.lock in 'DIR' or above it; there's nothing to remove`. It fetches nothing, and leaves the cache as it is. It says what it did on its standard output, and why it couldn't on its standard error, `rig: error: MESSAGE`, having changed nothing. After the `rig get`s above, `utf8` v2.0.0 can't go while it settles `json`'s tag and `chess`'s; once `chess` has gone, it stays at the tag `json` wants, `via json`:

```text
$ rig remove utf8
rig: error: utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get file://vendor/rig-utf8@TAG to choose one
$ rig remove chess
removed chess v1.0.0
$ rig remove utf8
updated utf8 v1.2.0 (was v2.0.0) via json; it's no longer a direct dependency
```

**`rig vendor`** copies the tree of every library the project's `rig.lock` names, from the cache, into the project's `modules` directory, `PROJECT/modules/NAME`, where a build finds it before the cache (section 2.14): a project that commits them builds with no cache at all. It never fetches anything, so a tree the cache lacks is `rig: error: 'json' (v0.1.0) isn't in the cache; run rig fetch, then rig vendor`, and never writes the lock. Its project is found as `rig fetch` finds it; with none, it is `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one`, and a lock with no dependency lines has nothing to copy. Each copy holds a file, `.rig-vendor`, that says `rig vendor` made it. `rig vendor` replaces only those copies, and only when no one has edited them, and leaves anything else in `modules` as it is (section 10.9). It checks every line before it writes anything, so a refusal writes nothing. It says what it did on its standard output, a line for each library in the lock's order, and why it couldn't on its standard error, `rig: error: MESSAGE`. A copy whose line `rig get` or `rig remove` then moves to another tree is one they say, and one a build refuses until `rig vendor` copies the line again (section 10.9). After the `rig remove`s above:

```text
$ rig vendor
vendored json v0.2.0
vendored utf8 v1.2.0
$ rig get file://vendor/rig-utf8@v2.0.0
updated utf8 v2.0.0 (was v1.2.0); it's a direct dependency now
kept utf8 v2.0.0, which json wants at v1.2.0
modules/utf8 is rig vendor's copy of utf8 v1.2.0; run rig vendor to copy v2.0.0
$ rig vendor
json v0.2.0 is vendored already
vendored utf8 v2.0.0 (was v1.2.0)
```

**`rig bindings`** writes the declarations of a C header as Rig, into a file a program `#load`s to call the C library the header declares, through `#foreign` (section 7.6): `rig bindings raylib.h -o raylib.rig --library raylib`. It reads the header with clang's own C API, libclang, which ships beside `rig`; it is the only command that uses it, and every other works without it. Section 10.10 says what it takes and what it writes.

**`rig version`** says which compiler this is, on one line: its version, the commit of Rig's repository it was built from with that commit's date, and the version of the LLVM linked into it:

```text
rig 0.1.0 (3f9c2a1b7d4e 2026-11-13) LLVM 23.1.5
```

- The version is the one in the repository's `VERSION` file when the compiler was built. Rig's versions are `0.MILESTONE.PATCH`: finishing milestone N of the roadmap makes `0.N.0`, fixes between milestones raise the patch, and `1.0.0` waits until the language is stable.
- The commit is its hash's first 12 hex digits, followed by `-dirty` when the checkout had changes to tracked files that weren't committed (`3f9c2a1b7d4e-dirty`); untracked files don't count. The date is the commit's (`YYYY-MM-DD`), not the build's, so building the same commit again gives the same compiler. A compiler built without git, or from a source archive rather than a checkout, says `unknown` for both: `rig 0.1.0 (unknown unknown) LLVM 23.1.5`.
- The LLVM version is LLVM's own answer, so it is the version of the libraries really linked.

With `--verbose` that line is followed by one line for each part, `name: value`: the commit's full hash (or `unknown`), whether it was dirty (`yes` or `no`), its date, LLVM's version, the target triple the compiler builds for (`x86_64-pc-windows-msvc` or `x86_64-pc-linux-gnu`) and the kind of build of the compiler itself (`debug`, or `release` for an optimised build):

```text
rig 0.1.0 (3f9c2a1b7d4e 2026-11-13) LLVM 23.1.5
commit: 3f9c2a1b7d4e5f60718293a4b5c6d7e8f9012345
dirty: no
date: 2026-11-13
llvm: 23.1.5
target: x86_64-pc-linux-gnu
build: release
```

Both `build` and `check` take only a source file whose name ends in `.rig`, in any case: `rig: error: 'hello.txt' isn't a .rig file`. So does `--stdin-for`, its file's name judged after the main file's, and both before anything is read. A main file that cannot be read is `rig: error: cannot read 'hello.rig': MESSAGE`, with the system's reason (`rig: error: cannot read standard input: MESSAGE` with `--stdin`). With `--stdin-for` the main file is read from disk first, and standard input only once it has been, so a main file that cannot be read is said without waiting for standard input; standard input that cannot be read is then `rig: error: cannot read standard input: MESSAGE`. The project's `rig.lock` (below), then Preload, which every program imports, are looked for once the main file is read, and standard input with `--stdin` or `--stdin-for`; a lock that isn't right is said as Preload's absence is. For Preload, one that can't be found is `rig: error: there's no module 'Preload' (looked in DIR1 and DIR2)`, and one that can't be read `rig: error: cannot read 'PATH': MESSAGE`, alone, before anything is checked or whether the program loads the `--stdin-for` file is said (section 2.14). A loaded file that cannot be read, or isn't a `.rig` file, is a diagnostic at its `#load`'s string instead (section 2.13). A program that never loads the `--stdin-for` file is `rig: error: 'main.rig' doesn't load 'helper.rig'`, the two files named as the command line names them, alone: nothing is checked, and what loading the program found isn't printed, since that file isn't part of it. A program that loads it only in a branch of an `#if` not taken on this system, at any depth in that branch, is `rig: error: 'main.rig' loads 'linux.rig' only in an #if branch not taken`, alone too: the file isn't part of the program here, though it is on the other system, and an editor then shows nothing for it. A file that only a file loaded in a branch not taken loads is `doesn't load`, since that file isn't read. When a `#load` or an `#import` in any branch of an `#if` chain one of whose conditions has an error (any arm, before or after it), at any depth in it, names the file, rig says neither, even when one in a branch not taken names it too: no branch was taken, so the file may well be part of the program, which is checked, its errors printed, the condition's among them.

The exit status is 0 on success; 1 when the program has errors (a `#run` that fails among them), cannot be read, or has a `--link` file that cannot be, has no Preload that can be found and read (section 2.14), has a project whose `rig.lock` can't be read or isn't right (above), has an `#import` of a locked library that isn't in the cache (section 10.9), doesn't load the `--stdin-for` file or loads it only in an `#if` branch not taken, has a library whose files aren't found (section 7.6), has a `--dynamic` name that is a mistake (above), has an output that names a directory, is a directory already, or whose directory can't be made, or cannot be built or linked, or has a dynamic library that can't be copied next to it, when `rig build` is given no file and there is no `build.rig`, and when one of a build program's workspaces fails or the build program has an error of its own (section 7.9); and 2 when the command line is malformed (no command or an unknown one, no file for `rig check`, two files, an option but `--link` and `--dynamic` given twice, `-o`, `--link`, `--dynamic` or `--stdin-for` without a name or with an empty one, `--stdin` with `--stdin-for`, `-o`, `--no-bounds-checks`, `--optimize`, `--quiet`, `--link` or `--dynamic` given to `rig check`, `--stdin-for` given to `rig build`, even as `-o`'s, `--link`'s or `--dynamic`'s name, anything but `--verbose` after `rig version`, anything but `--stdio`, once, after `rig lsp`, anything after `rig lsp-check`, anything but `--verify`, once, after `rig fetch`, anything but one name after `rig remove`, anything after `rig vendor`, or, after `rig get`, no URL (`--gitea` alone among them), `as` with no name after it, or any word but `as NAME` after its URL, `--gitea` among them, or `--gitea` twice), in which case the usage is printed, and when `-o`, `--no-bounds-checks`, `--optimize`, `--link` or `--dynamic` is given with a build program (above), in which case it isn't. A word that is not an option is taken as the file's name: an unknown option alone is a file that isn't a `.rig` file, and beside the file it is a second file. The word after `-o`, `--link`, `--dynamic` or `--stdin-for` is its name, whatever it is: `--stdin-for --stdin` names a file `--stdin`, which isn't a `.rig` file. A `#run` whose code calls C's `exit` ends `rig` there, `rig build` or `rig check`, with the status it gives, after the diagnostics found so far (section 7.8).

`rig fetch` exits with 0 when every library its lock names is in the cache, fetched or there already (and, with `--verify`, verified), and with 1 when one couldn't be fetched or verified, when there is no `rig.lock` at or above the current directory or it can't be read or isn't right, and when the lock has dependency lines but there is no cache directory (section 10.9). `rig get` exits with 0 when the library is in the lock and its tree in the cache, added, updated or there already, and with 1 when it refuses the library or can't fetch, store or write it, or a library its lock reaches, when the libraries' locks clash (section 10.9), or when the lock at or above the current directory can't be read or isn't right. `rig remove` exits with 0 when the library's line is out of the lock, or kept only `via` the libraries that need it, and with 1 when there is no `rig.lock` at or above the current directory or it can't be read or isn't right, when the lock has no line of the name or has it `via` another library, when it must read a library's own lock and there is no cache directory, or the library's tree isn't in the cache, or its lock can't be read or isn't right, when the libraries' locks clash without the line, whether it settled the clash or the lock had it already, or when the lock can't be written (section 10.9). `rig vendor` exits with 0 when every library the lock names has its copy in the project's `modules`, made or there already, and with 1 when there is no `rig.lock` at or above the current directory or it can't be read or isn't right, when it refuses a library, its `modules/NAME` not a copy it made, edited since, or not one it can hash, its tree not in the cache, a link or a file at its name, changed there, or holding a `.rig-vendor` of its own, when there is no cache directory and a library must be copied, when a copy can't be written, or when a copy is written but the old copy it replaced can't be removed, which leaves the lines after it undone (section 10.9). `rig bindings` exits with 0 when it has written the bindings, with 1 when it can't (section 10.10), and with 2, with the usage, when its command line is malformed (section 10.10).

### 10.2 The compiler's stages

The compiler is a single program written in C++, with LLVM linked into it. It compiles a program in these stages:

1. **Lexer** (`src/lexer.cpp`): the source's bytes into tokens (section 2).
2. **Parser** (`src/parser.cpp`): the tokens into a syntax tree, by recursive descent, with expressions read by precedence climbing (Appendix A).
3. **Loader** (`src/load.cpp`): the main file first, then Preload, which every program imports, then every file they `#load` and every module they `#import`, the modules found as section 2.14 says: the project's own, its `modules`, the libraries its `rig.lock` names, in the cache (section 10.9), then the places beside rig, each file read once, through the lexer and the parser into the same tree, so the checker sees one program. Once the files outside every `#if` are read, the loader decides the top-level `#if`s (section 4.9), with a checker (stage 4) that knows only those files' declarations, adds the taken branches' declarations to the tree, reads the files their `#load`s and `#import`s reach, and puts the files in load order, Preload's first (section 2.13). The loader also finds whether the program is a build program (section 7.9), once the `#if`s are decided.
4. **Checker** (`src/checker.cpp`, `src/check_expr.cpp`, `src/check_run.cpp`, `src/check_generic.cpp`): resolves every name, works out every type and every struct's layout, folds the constant expressions, and checks the rules of sections 3 to 7. The checker runs even after syntax errors, so both kinds are reported together. It runs each expression's `#run` where it first needs its value (section 7.8), in the compile-time world (`src/run.cpp`): what the `#run` reaches is lowered (stage 5) into a compile-time module of the world's own, which grows as later `#run`s reach more, and run there on the interpreter (section 10.8), and the result is baked into the tree as if it had been written there. It runs a generic's `#modify` block (section 7.12) in that world too, the same way, once for each set of bindings its uses give, before the instance is made.
5. **Lowering** (`src/lower.cpp`): the checked tree into Rig's intermediate representation (`src/ir.h`), a list of procedures made of basic blocks of instructions on numbered values. Lowering adds the runtime checks of section 8 and the source positions and scopes that the debug information is made from, and lowers each deferred statement at each way out of its block, a copy for each (section 6.12).
6. **LLVM** (`src/llvm_backend.cpp`): the IR into an LLVM module through LLVM's C API, which LLVM verifies and compiles into an object file for x86-64: COFF on Windows (target `x86_64-pc-windows-msvc`), ELF on Linux (`x86_64-pc-linux-gnu`), position-independent on Linux. The code targets the baseline x86-64 processor. It is not optimised, unless a build program's workspace asks for it with `optimize` (section 7.9), or `rig build` or `rig test` is given `--optimize` (section 10.1). Optimised, the module is run through LLVM's `default<O2>` pipeline, the one clang's `-O2` runs, and compiled at LLVM's optimising code generation level, and its debug information is still made (section 10.7).
7. **Linker** (`src/link.cpp`): the object file into an executable with LLVM's linker and Rig's runtime, from the compiler's own directory, against the system's C runtime and the program's libraries (section 10.6). The libraries are found and chosen static or dynamic once the program has checked, before its top-level `#run`s run (section 7.6); on Windows the import libraries of their DLLs are made before the link, and after it the dynamic ones are copied next to the executable.

A build program (section 7.9) goes through stages 1 to 4, and its top-level `#run`s run, but it isn't lowered into a program of its own: each of its workspaces goes through every stage instead, as a program of its own.

`rig build`'s report (section 10.1) gives the stages' times, the `#run`s' on a line of their own: the checker's line leaves out the expression `#run`s and the `#modify` blocks it runs.

No integer instruction carries LLVM's `nsw`, `nuw` or `exact` flags, and no float instruction carries fast-math flags: Rig's integers wrap and its floats are IEEE 754's. No pointer arithmetic is marked `inbounds`, copies are `memmove`s (the two sides may overlap), and no pointer is assumed non-null. So an optimised program does what an unoptimised one does: the optimiser takes none of these for undefined. Optimised, every procedure is also marked as knowing none of the C library's functions, as clang's `-fno-builtin` marks a function: a program's own procedure may have a C function's name (section 7.6), and LLVM would otherwise take it for C's, and C's for it. And optimised, every stack slot is zeroed before the procedure's body runs, so a `---` local read before it is assigned is still an unspecified value (section 8.6): zero the first time, and in a loop the value the slot held in the iteration before, as unoptimised, and never a read of memory nothing stored, which the optimiser would take as undefined and could remove the code after.

After lowering, beside the LLVM and linker stages, a stage can run the IR rather than compile it: the **interpreter** (`src/interp.cpp`, calling C through `src/thunk.cpp`) runs lowered procedures inside the compiler, for code run while compiling (section 10.8). It runs the compile-time module, not the program's: the checker's `#run`s and `#modify` blocks while it checks, and in `rig build` the top-level `#run`s once it has checked, before the program itself is lowered (section 7.8). The interpreter optimises nothing away: every instruction of the IR runs, even one whose result is never used.

### 10.3 Data representation

- **Integers and floats** are stored in their natural sizes and alignments (section 3.11), little-endian.
- **Enums** are stored, passed and compared as their integer types (section 3.18): an `enum u8` is one byte, an `enum` with no type written eight. Nothing in memory says which enum a value is of, nor checks that a member has it.
- **bool** is one byte in memory, stored as 0 or 1 and read as "not 0".
- **Pointers** are 64-bit addresses; `null` is 0.
- **Structs** are laid out as C lays them out (section 3.9). A struct literal is built in zeroed memory, padding included.
- **Unions** are laid out as C lays them out (section 3.19): every member at offset 0, the size the largest member's rounded up to the largest alignment. A union's literal is built in zeroed memory too, then its one member stored at 0, so the bytes it doesn't cover are zero. An anonymous member is a field of its own anonymous struct or union type, at its offset in its outer type, its fields at their offsets in it; nothing is flattened. A `#run`'s union is its bytes, copied (section 7.8).
- **Tagged unions** are laid out as C lays out a struct of their tag and an anonymous union of their members (section 3.20): the tag, of its integer type, at offset 0, holding the index of the member the union holds, and every member at one offset after it. A tagged union's literal is built in zeroed memory, then its tag stored, then its member's value, if it has one. A switch on one reads the tag once, and each case's `it` is the member in the union's own memory, at that offset, never a copy. A `#run`'s tagged union is its tag and its member's value, baked as that member's type's values are (section 7.8).
- **Arrays** are their elements one after another.
- **Views and strings** are 16 bytes: the count, a 64-bit signed integer, at offset 0, and the data pointer at offset 8.
- **Resizable arrays** are 40 bytes, laid out as Preload's `Resizable_Array` (section 3.17): a view's 16, the count at offset 0 and the data pointer at 8, then `allocated`, a 64-bit signed integer, at 16, and the allocator, an `Allocator`, at 24. Once they have grown, their elements lie in memory their allocator gave, but for elements of 0 bytes, which take none; before, an array whose `data` a program set by hand has them wherever the program put them (section 3.17).
- **String literals and constants' data** are private, read-only constant data in the object file (on macOS a constant's has a local symbol, for a debugger, section 10.7). A string literal is its bytes followed by one zero byte, once for each literal written in the source that the program uses at run time, or that a constant holds, however many uses reach it, and not at all when it is only folded (`"abc".count`, section 5.9). A constant holding data (section 4.2) is there once, read by the code when the program uses it at run time: its value, laid out as its type is, with relocations for the addresses inside it (a string literal's, a procedure's), which the linker resolves (in one no code reads, a foreign procedure's address is null when the program doesn't otherwise use that procedure, section 4.2). A string constant is a 16-byte string there, whose data points at its literal's bytes; where it becomes a `*u8`, it is the literal's address itself. A pointer constant holding a string literal's address is 8 bytes there, that address, which a debugger reads (section 10.7) and no code does: each use is the address itself. A `#run`'s value that holds data (section 7.8), a string, a struct, an array or a view, is constant data too, its views' elements in constant data of their own, which the view points at: an expression's `#run` there once for each such `#run` the program uses at run time (a string `#run` used only where it becomes a `*u8` is its literal's address itself, as a string constant is), and a constant's once, whether code reads it or not, as any constant holding data is (section 4.2); one that is a number, a `bool`, `null` or a procedure occupies no storage, as such a constant doesn't (section 4.2).
- **Type descriptions** (section 3.16) are private, read-only constant data too, once for each type the program describes (by `type_info`, or by converting a value of it to `Any`) and for each type their descriptions reach, laid out as Preload's structs are: each a description of its kind's struct, with relocations, which the linker resolves, for the addresses inside it: the descriptions it points at, made before it or after, the bytes of its names, each a zero-ended string literal's of its own, and the read-only arrays its views see (a struct's members, a procedure type's parameter and result types, an enum's names and values), made only when not empty. An `Any` is 16 bytes, the description's address at offset 0 and the value's at 8, made in a slot of its procedure's frame where the conversion is (section 5.18).
- **Global variables** are data local to the program, initialised with their values' bytes. A global holding a string literal's or an array's address gets it through a relocation, which the linker resolves. The bytes of the strings a `#run` gave a global, and the elements of its views, are data local to the program too, writable, of that global's own (section 4.3).
- **Local variables** live in their procedure's stack frame. Every stack slot is allocated once, at the procedure's start, however often the block that declares it runs. A local the procedure returns may live in its caller's memory instead (section 10.4). The temporaries a statement makes, a call's result, a literal, an argument's copy, a string's or an array's view, an `Any` and the array a call's `..` arguments are gathered into, last until the statement ends, and the statements after it use the same slots for theirs; a statement holding others (an `if`, a loop, a switch, a `push_context`) keeps its own condition's, range's or value's until it ends. An array a view of a temporary sees (section 5.17), and the copy an `Any` of a value that isn't a place points at (section 3.16), keep slots of their own. That is unoptimised code; with a workspace's `optimize` (section 7.9) or `--optimize`, LLVM may keep a local in registers instead (section 10.7).

### 10.4 Calling convention

Rig follows the platform's C calling convention, as clang implements it: the Microsoft x64 convention on Windows, the System V AMD64 convention on Linux, and on macOS the Arm 64-bit procedure call standard (AAPCS64) as Apple has it.

- **Procedures** are local to the program (internal linkage), except `main`, which is exported as the C program's `main`, returning the C `int` 0 and taking C's `int argc` and `char **argv`. A debugger's `main` is therefore the Rig procedure itself. That `main` is the program scope's (section 7.4): a module's procedure or global called `main` is local to the program like any other, under the symbol `MODULE.main` (`shapes.main`), so it never takes the program's. The two are hidden parameters, which the program's start-up code always passes (Rig's runtime's, section 10.6) and `main`'s prologue hands to Preload's `__save_command_line` (sections 7.4, 10.5); a Rig call of `main` passes them as 0 and null. A program without Preload, which only the compiler's own unit tests make, has nothing to save them into, and its `main` takes neither. Its Rig type says neither that it returns C's `int` nor that it takes `argc` and `argv`, so `main` can't be a procedure value (section 7.4). **Foreign procedures** are external symbols, resolved by the linker against the C runtime.
- **Scalar parameters and results** (integers, floats, bools, pointers, enums) are passed as C passes values of the C types in section 7.6, an enum as its integer type. On Linux and macOS an `s8`, `u8`, `s16` or `u16` argument or result, or an enum's over one of them, is extended to 32 bits by the side that passes it, sign-extended if its type is signed and zero-extended if not, as clang does; on Windows the receiving side extends it. A `bool` is passed as a whole byte or more, 0 or 1 with every other bit zero, on both. Rig's own procedures follow the same rules as foreign ones, so a call and its callee always agree.
- **Variadic calls**, of a foreign procedure declared with C's bare `..` (section 7.6), follow C's convention for a call of a function declared with `...`, as clang makes it: the arguments after the named ones are passed after C's default argument promotions, as an `int`, a `long long`, a `double` or a pointer, so none is narrower than 32 bits. On Linux the caller also sets `al` to the number of vector registers the arguments use (at most 8), which the callee's `va_start` reads to know which to save. On Windows a `double` among the first four arguments goes in its integer register as well as its vector register, since the callee reads its arguments from the integer registers and the stack, as one list. On macOS every argument after the named ones goes on the stack, each in a slot of 8 bytes, whatever registers are left. A call of a Rig procedure with a `..T` parameter (section 7.2) is no variadic call: it passes one argument for that parameter, its view (below).
- **Aggregates** (structs, arrays, views, resizable arrays and strings) are never passed in registers between Rig's own procedures. An aggregate argument is passed as a pointer to a copy the caller makes; the callee only reads it. A literal, a call's result or a string literal is passed as the temporary it was built in, which is such a copy already. A `..T` parameter's view is one such argument, a pointer to the caller's copy of the 16-byte view: for gathered arguments, the view the caller builds over its temporary array is that copy; for a spread, the view is copied as any view argument is, and the elements never (section 5.10). An aggregate result is returned through a hidden pointer parameter: there is one per aggregate result, in result order, before the visible parameters, each pointing at memory of the caller's that the callee's code can't reach any other way, a temporary that the caller copies to its destination after the call: `return` writes the value there, a literal built there, and a call whose result it returns given that pointer as its own. A declaration that takes the call's result, `v := f();` or `n, v := g();`, gives the variable's own memory instead, and nothing is copied after the call, when the program never takes the variable's address (with `*`, as a view, as an `Any`, by `push_context`, `for *`, a switch on it, `.data` or a declared `op=`), so the callee's code still can't reach it; a declaration of a literal, `v := Vec2.{1, 2};`, builds it there under the same condition. A local the procedure returns has no memory of its own when the procedure isn't `#c_call` (below), every `return` in its scope gives it, by its name, as the same aggregate result, no `defer` is in its scope, and the program never takes its address: it lives in that result's memory, so `return v` copies nothing, and `v, ok := f(n - 1);` gives `f` the procedure's own result pointer. A `return` outside its scope may give that result anything else. When the aggregate is the procedure's only result, its pointer is the one C passes for a struct returned in memory (LLVM's `sret`), so the procedure also returns it, in `rax`, as C's convention says such a function does; on macOS, where C passes that pointer in a register of its own, `x8`, it is an ordinary first parameter instead, in `x0`, so that a debugger can call the procedure. That is Rig's own convention, between Rig's procedures. Across C's boundary, a foreign procedure's, a `#c_call` procedure's and a `#c_call` procedure type's, a struct, a union or a tagged union is passed and returned as the platform's C passes the C struct or union of its layout (section 7.6), as clang does, and C's code on the other side finds it where it looks. On Windows, one of 1, 2, 4 or 8 bytes is passed as an integer of its size, whatever its fields, in the argument's integer register or, past the fourth argument, its stack slot (a `Vector2` of two `float32`s in `rcx` and back in `rax`, not in `xmm0`); one of any other size is passed as a pointer to a copy the caller makes, and returned through a hidden pointer the caller passes first, as an aggregate result of Rig's is. On Linux, one over 16 bytes is passed as a copy on the stack (LLVM's `byval`) and returned through a hidden first pointer. One of 1 to 16 bytes is one or two eightbytes, bytes 0 to 7 and 8 to 15, each of a class: integer when any integer, `bool`, enum, pointer or procedure value lies in it, and floating otherwise, when only `float32`s and `float64`s do (an array counts by its elements, a union by every member, a tagged union by its tag and every member, so `union { i: s32; f: float32; }` is integer). Each eightbyte goes in the next free register of its class, an integer one (`rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`) or a vector one (`xmm0` to `xmm7`), and comes back in `rax` then `rdx`, or `xmm0` then `xmm1`. One whose eightbytes don't all fit in the registers left goes on the stack whole, as one over 16 bytes does, and the arguments after it still take the registers left: after five `s64`s, a struct of two `s64`s goes on the stack, and a struct of one after it in `r9`. On macOS, one made of 1 to 4 `float32`s, or of 1 to 4 `float64`s, and nothing else, at any depth (a homogeneous floating-point aggregate; an array counts by its elements, a union when each member is one of the same type) is one value per float, in the next of the vector registers `v0` to `v7`, and comes back in `v0` to `v3`. Any other one of 1 to 16 bytes is one or two eightbytes, each an integer whatever it holds, in the next of `x0` to `x7`, and comes back in `x0` then `x1`. One larger than both is passed as a pointer to a copy the caller makes, and returned through a hidden pointer the caller passes in `x8`. One whose values don't all fit in the registers of their kind left goes on the stack whole, and then no argument after it takes a register of that kind: after seven `s64`s, a struct of two `s64`s goes on the stack, and `x7` stays unused. A struct or a union of size 0 never crosses, nor one that holds one at any depth: C has no way to pass one, and on Windows clang's C lays out what holds one differently, so both are refused (section 7.6). An array, a view, a resizable array or a string is not passed to C itself (section 7.6).
- **The context** (section 7.10) is a hidden parameter too, a pointer to the current `Context`, after the hidden result pointers and before the visible parameters, so a lone aggregate result's pointer stays first, where C's convention has it. Every procedure with a body takes it but `main`, which C calls (section 7.4), and a `#c_call` procedure, which C may call: neither has a parameter for it. `main` keeps `default_context`'s address in a slot of its own, set before its first line, and a `#c_call` procedure has a slot only in each of its `push_context` blocks, which holds the address of what the block pushes, as every `push_context` block's does (section 6.13). A call through a value of a type that isn't `#c_call` passes the context, as a direct call does. Foreign and `#compiler` procedures take none. Each `#run`'s code is a procedure of its own, which takes none and starts as `main` does, with the compile-time world's `default_context` (section 7.8).
- **Calls through procedure values** (section 5.10) are indirect calls, of the address the value holds, made exactly as a direct call of a procedure of the value's type is: the same parameters, extensions, hidden result pointers and results. Every procedure of that type expects that call, so a value holding any of them calls it correctly. A procedure value is the address of the procedure's own code, the one a direct call reaches, and C receives it as a function pointer. A call through a `#c_call` type is C's call of a function pointer, its structs, unions and tagged unions passed and returned as C passes them (above), as a call of a `#c_call` or foreign procedure of the type passes them: so a Rig procedure that C holds is called as C calls it, and a C function that Rig holds as C would call it.
- **Several results**: when a procedure has more than one scalar result, they are returned together as one LLVM structure value, whose passing LLVM decides; a single scalar result is returned as itself. Only Rig's own procedures have several results, but a struct C returns in registers (above) is such a structure too, of its eightbytes or floats, which LLVM returns in the registers C reads: `rax` and `rdx`, `xmm0` and `xmm1`, or one of each in the eightbytes' order, as a `struct { int64_t i; double d; }` comes back in `rax` and `xmm0`; on macOS `x0` and `x1`, or `v0` to `v3`.
- **Frame pointers** are kept in every procedure (LLVM's `"frame-pointer"="all"`): each frame begins by saving the caller's `rbp` and pointing `rbp` at it, so debuggers and profilers can walk the stack through the chain of frames.
- **Stack probes**: a frame larger than a page touches each of its pages in order, so the guard page below the stack is always hit first. On Windows this is Rig's runtime's `__chkstk` (section 10.6); on Linux, inline probes (`"probe-stack"="inline-asm"`).

### 10.5 Runtime support

Besides Rig's runtime, which every program links (section 10.6), a program contains a few internal procedures the compiler adds to a program that needs them:

- `__rig_panic`, which ends the program with a runtime error: it calls `fflush(NULL)`, writes the message with `write` (`_write` on Windows) to file descriptor 2, and calls `exit(101)`;
- `__rig_bounds_failed`, which writes a failed bounds check's message, with its two numbers, and calls `__rig_panic`;
- `__rig_string_equal`, which compares two strings' counts and then their bytes, for `==` and `!=`, and a switch on a string (section 6.14);
- `__rig_no_case`, which writes the message of a `#complete` switch, or a tagged union's switch, without `case;` that meets a value no case has (sections 6.14, 3.20), the value in decimal, and calls `__rig_panic`.

Besides those, generated code calls the C library's `memmove`, `memset` and `memcpy` (to copy and zero memory) and, on Windows, Rig's runtime's `__chkstk`. A program's own procedures may have any of these names: Rig's procedures are internal to the program, and the compiler's calls still reach the C library's functions and the runtime's.

Preload's `__runtime_error(text: string, message_start: int) #compiler` (section 8.1) is no function at all, neither one the compiler adds nor one written in Rig, though Preload declares it: each call of it is the panic a failing check ends in, `__rig_panic` called with `text`'s bytes as its message (none for a count below 0 or null data), and, interpreted, `message_start` where the interpreter's MESSAGE starts in it (section 10.8). Basic's `assert` ends with it.

Preload's `__runtime_init`, which `main` and each `#run`'s code call first to set the default context up (section 7.10), is a procedure of Preload's, written in Rig, not one the compiler adds, but it has no debug information either, as the internal procedures above have none (section 10.7): a debugger steps over it, and `break main` stops at `main`'s first line with the context already set up.

Preload's `__save_command_line(argc: s32, argv: **u8) #c_call`, which `main` calls right after `__runtime_init`, with the `argc` and `argv` it was given (sections 7.4, 10.4), is Preload's too, written in Rig, and has no debug information either, so `break main` stops with the arguments already saved. It saves them into Preload's `__command_line_arguments`, a `[]string`, whose written value is the empty view. A null `argv` keeps what was saved, as a Rig call of `main` passes null. Otherwise an `argc` of 0 or less saves the empty view, and any other gives the view `argc` elements from one `__malloc`, the `i`-th viewing `argv[i]`'s bytes up to its zero, which stay where they are; when `__malloc` gives null, what was saved stays. It saves the `argv` given as it is, on both systems, whoever gives it: a compiled `main`'s, which on Windows the start-up has made UTF-8 already (section 10.6), one a program passes by hand, or the test mode's (section 10.8). Nothing it saves is ever freed.

The resizable arrays' built-in procedures (section 3.17) are calls of Preload's procedures too, written in Rig, which do the work: `array_add` calls `__array_add`, `array_insert` `__array_insert`, and so on for the nine. Each is passed the context, the array's pointer as a `*Resizable_Array`, the element's size in bytes, a constant, and then the built-in's other arguments, an item by the address of the caller's copy of it, or, for a local variable of the element's type whose address the program never takes, by the variable's own address, since such a variable is never one of the array's elements and nothing the helper calls can reach it, and `array_pop` the address of the caller's temporary its last element is copied to. The five that can reach the allocator, `__array_add`, `__array_insert`, `__array_reserve`, `__array_resize` and `__array_free`, are passed last the place of the built-in's name in its call, a `Source_Code_Location` made as a default `#caller_location` is (section 7.2), which they put in `context.allocation_location` while they call the allocator (section 3.17). The compiler makes the checks of section 3.17 around the call, at the built-in's name, and the helpers make none of them. Unlike `__runtime_init` and `__save_command_line` they have debug information, as every other procedure of Preload's has: a debugger steps into `__array_add`, and `break __array_add` stops there. They work the same compiled, interpreted and while compiling (section 10.8), since they are the program's own code in each.

### 10.6 Linking

Every program links the platform's C runtime, dynamically.

**Windows.** The linker is LLVM's `lld-link.exe`, from the compiler's own directory, with Rig's runtime and two import libraries beside it:

```text
lld-link /NOLOGO /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /MACHINE:X64 /OUT:OUTPUT
         /DEBUG:FULL /PDB:PDB /NODEFAULTLIB /lldignoreenv /ENTRY:mainCRTStartup
         OBJECTS... LIBRARIES... DIR\rig_runtime.lib DIR\ucrtbase.lib DIR\kernel32.lib
```

where `PDB` is the PDB's path (section 10.1), `OBJECTS...` the program's object file and then the files given with `--link`, in their order (section 10.1), `LIBRARIES...` the program's libraries (section 7.6, **Libraries** below), and `DIR` the compiler's own directory. Every library is given by its path, `/NODEFAULTLIB` keeps the linker from reading any library an object names as a default, and `/lldignoreenv` from taking options or library directories from the environment (`LINK`, `_LINK_`, `LIB`): nothing of Visual Studio's or of the Windows SDK's is read, even where they are installed and the linker finds them by itself, so a program links the same on a machine that has neither, whatever its environment. A program imports these two DLLs, which every Windows 10 and later has: the Universal C Runtime, `ucrtbase.dll`, and `kernel32.dll`; and besides them only the DLLs of its dynamic libraries (**Libraries**, below).

`ucrtbase.lib` and `kernel32.lib` are import libraries, made by the build from the names the two DLLs export, which the repository's `runtime/ucrtbase.def` and `runtime/kernel32.def` list (made from Windows' own DLLs by `scripts/def_from_dll.ps1`). `rig_runtime.lib` is Rig's runtime, compiled by the build from the C of the repository's `runtime/windows.c`, `runtime/windows_stdio.c`, `runtime/windows_wide.c`, `runtime/windows_gs.c` and `runtime/windows_tls.c`: what a program built with Visual Studio has from its static libraries, `msvcrt.lib`, `vcruntime.lib` and `legacy_stdio_definitions.lib`:

- `mainCRTStartup`, the start-up, the program's entry point: it starts the C runtime as a console program's start-up does. It first calls `__security_init_cookie` (below), then sets the printf and scanf families' options to a C program's defaults (`%.0f` of `2.5` is `2`, rounded to even; a wide format's `%s` is a wide string) through `__local_stdio_printf_options` and `__local_stdio_scanf_options`, as Visual Studio's start-up does, then makes the narrow `argv` and environment C code reads, runs the C objects' initialisers (below), calls `main` with its arguments in UTF-8 (below), and calls `exit` with what `main` returns, which runs the exit handlers and the C objects' destructors and flushes the C library's streams. The initialisers, `main` and `exit` run inside the C runtime's exception filter, `_seh_filter_exe`, as with Visual Studio's start-up: a hardware exception, such as an access violation, reaches the handler C's `signal` installed for `SIGSEGV`, `SIGILL` or `SIGFPE` only through it, and with no handler installed the program dies of the exception as without the filter. When the C runtime can't make the narrow `argv`, the program ends at once (`__fastfail(FAST_FAIL_FATAL_APP_EXIT)`), as with Visual Studio's; when it can't make the narrow environment, the program ends the same way, where Visual Studio's start-up goes on without it. When it can't register the destructors, which only a lack of memory causes, it ends the same way.
- The C objects' initialisers and destructors, run as glibc runs a program's on Linux. An initialiser is a function an object has a pointer to in a `.CRT$XI*` section, one that returns an `int`, or in a `.CRT$XC*` one, one that returns nothing, as Visual Studio has them; clang puts a function marked `__attribute__((constructor))` in `.CRT$XCU`, or, with a priority, in one that sorts earlier. The start-up calls all of `.CRT$XI*`, then all of `.CRT$XC*`, each in the order of the sections' names, and within one name in the order of the objects on the link line, once the C runtime is ready and before `main`: they may call any C function, `getenv` included, and read `__argv`. No Rig code runs before `main`; the program's global variables, which are data, have their written values from the start. When one of `.CRT$XI*` returns other than 0, the program ends at once with status 255, C's streams flushed and no exit handler run, as with Visual Studio's start-up. One may call `exit`, and then `main` never runs. A destructor is a function marked `__attribute__((destructor))`, which clang puts in `.CRT$XT*`. The destructors run when the program exits, by `exit` or by returning from `main`, after every exit handler and before C's streams are flushed, in the opposite of the initialisers' order. (Visual Studio's start-up doesn't run them in a program that uses the C runtime's DLL.) An object in a static library is linked, and so has its initialisers run, only when the program uses something else of it, as on Linux.
- `__chkstk`, the stack probe (section 10.4), and `_fltused`, which every object that uses floating point names.
- The stack protector's parts, which C compiled with clang's `-fstack-protector`, or with clang-cl's or Visual Studio's `/GS`, on by default there, calls:
  - `__security_cookie`, the cookie;
  - `__security_check_cookie`, which a function calls before it returns, with its frame's copy of the cookie: when the two differ, it ends the program at once with `__fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE)`. The program's status is then `0xC0000409`, and nothing else of it runs: no exception filter or handler, no exit handler, no flush of C's streams;
  - `__GSHandlerCheck` and, for a function with a `__try`, `__GSHandlerCheck_SEH`: the handlers Visual Studio gives such a function, which check its cookie the same way when an exception passes its frame, before any filter or `__except` runs, the frame's own or a caller's;
  - `__report_rangecheckfailure`, which Visual Studio's `/GS` code calls when an index it checks is outside its array, and which ends the program the same way (`FAST_FAIL_RANGE_CHECK_FAILURE`).

  The cookie starts as Visual Studio's default, `0x2B992DDFA232`. The runtime's load configuration, `_load_config_used`, names it, so the system gives it a value of its own when it loads the program, before any of the program's code runs. `__security_init_cookie`, which the start-up calls first, sets it from the time, the thread's and process's ids, the tick count, the performance counter and an address on the stack when it is still the default, as Visual Studio's does, and leaves it alone otherwise. So each run has a cookie of its own. `__GSHandlerCheck_EH` and `__GSHandlerCheck_EH4`, which only C++ code's frames name, aren't there, as nothing of C++'s runtime is. Each part is an object of its own in `rig_runtime.lib`, as in Visual Studio's libraries, so a link takes only the parts no linked object defines. The linker takes the load configuration for every program, as Visual Studio's does, and with it the cookie it names; the start-up takes `__security_init_cookie`. A linked object's own `__security_cookie` or `_load_config_used` takes the place of the runtime's: C that brings its own cookie and check, as C linked without Visual Studio's libraries often does, links beside the runtime, whose load configuration and `__security_init_cookie` then set that cookie when it is the default and leave it alone otherwise. Only an object that defines one of the two handlers and not the other collides with the runtime, once the link takes the runtime's handlers for the other, the linker stopping with `duplicate symbol`.
- Thread-local storage's parts, which a C `_Thread_local` or `__declspec(thread)` variable is reached through: `_tls_index`, and `_tls_used`, the thread-local storage directory, which the linker makes the program's. Its data runs from `_tls_start` (section `.tls`) to `_tls_end` (`.tls$ZZZ`), around the objects' own `.tls$` data. Its callbacks are those an object puts between `__xl_a` (`.CRT$XLA`) and `__xl_z` (`.CRT$XLZ`), which the system calls as the process and each thread start and end. The system gives each thread, the first and every one made later, its own copy of the variables, as they were when the program was linked, aligned as they ask. Only a program whose C uses thread-local storage, or names `_tls_used`, has the directory.
- `printf`, `sprintf`, `snprintf`, `fprintf`, `scanf` and the rest of their family, the 219 functions of `legacy_stdio_definitions.lib`: the Universal C Runtime exports none of them, since its headers define them as inline functions over its own entry points (`__stdio_common_vfprintf` and its kind). They are those inline functions, compiled, so a foreign procedure of any of their names links (section 7.6). Each reads the options at each call through `__local_stdio_printf_options` and `__local_stdio_scanf_options`, which give their address, as the inline functions do, so C code that changes them changes them for all. The two functions are the runtime's, in the start-up's object, each with storage of its own that starts at 0, which the start-up sets. Each of the 219, and each of the two, is a COMDAT of selection "any", as `legacy_stdio_definitions.lib`'s are. An object compiled against the Windows SDK's headers defines the two the same way, and each function of the family it calls and doesn't inline into its callers, as clang may at `-O2`, so it links beside them, given with `--link` as an object or inside a static library, whatever functions of the family the program calls too: the linker keeps one copy of each name, the first it finds, and drops the rest, and every copy reads the one set of options, set by the start-up through the copy of the two it kept. An object that defines a function of the family's names as an ordinary function, not a COMDAT, collides with the runtime's, the linker stopping with `duplicate symbol`, once the program calls a function of the family the object doesn't define, as with Visual Studio's library; and one that so defines `__local_stdio_printf_options` or `__local_stdio_scanf_options` collides in every program, one that calls no function of the family too, since the start-up's object, which every program links, defines them, as with Visual Studio's start-up.
- `__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib` and `__PLEASE_LINK_WITH_legacy_stdio_wide_specifiers.lib`, the symbols the Windows SDK's headers ask the linker for in C compiled with `_CRT_STDIO_ISO_WIDE_SPECIFIERS` or `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS`. The first comes with an initialiser, in `.CRT$XIC`, that has a wide format's `%s`, `%c` and `%[` be narrow text, as ISO C says, in the printf and scanf families; the second changes nothing, as wide text is what the start-up sets. The choice is the whole program's, Rig's own calls of the families included, so a program whose C makes both doesn't link, the linker stopping with `/failifmismatch: mismatch detected for '_CRT_STDIO_ISO_WIDE_SPECIFIERS'`, as with Visual Studio's two libraries. C++ compiled against the headers with neither macro counts as making the second choice, and C with neither as making none, so ordinary C++ links beside C that makes the second and not beside C that makes the first, also as with Visual Studio; `_CRT_STDIO_ARBITRARY_WIDE_SPECIFIERS` has the C++ make none.
- `atexit`, `at_quick_exit` and `_onexit`, over the Universal C Runtime's `_crt_atexit` and `_crt_at_quick_exit`.
- `msvcrt.lib`'s alternate names for functions the Universal C Runtime exports under others: `_stat` for `_stat32`, `_strcmpi` for `_stricmp`, and 18 more: `_findfirst`, `_findnext`, `_fstat` and `_stat`'s wide and 64-bit-size kin, `_getdcwd_nolock` and `_wgetdcwd_nolock`, `_mbscat`, `_mbscpy` and `_mbsdup` (which `ucrtbase.dll` exports itself, so its alias is never taken, as with `msvcrt.lib`). A name the program defines itself is its own.

The stack protector's and thread-local storage's parts are objects of their own in `rig_runtime.lib`, which need nothing of the start-up. So a DLL linked by `lld-link /dll /noentry` with `ucrtbase.lib`, `kernel32.lib`, then `rig_runtime.lib` takes them too, as the repository's tests link their C. The linker takes a library's member for a name still undefined when it reads the library, so what the two DLLs export, `__chkstk` among it, comes from them, and the runtime gives only what they lack. Such a DLL defines `_fltused` itself (`int _fltused = 0x9875;`), in an object given before `rig_runtime.lib`, when its C uses floating point, as those tests do: the runtime's is in the start-up's object, which names `main`, so taking it would stop the link with `undefined symbol: main`, and an `_fltused` given after the library, that object already taken, stops it with `duplicate symbol: _fltused`. Nor can its C need anything else of that object, which a DLL takes the same way: `atexit`, `at_quick_exit` and `_onexit`, and `__local_stdio_printf_options` and `__local_stdio_scanf_options`, which the runtime's printf and scanf families call, and the initialiser of the ISO wide specifiers' symbol; with its own `_fltused` the link stops with `duplicate symbol: _fltused` instead. Having no start-up to call `__security_init_cookie`, it has its cookie set by the system when it is loaded, through the load configuration. Nor does anything run its C's initialisers and destructors, or set its printf and scanf options, which start at 0. A DLL built with Visual Studio, or with clang and Visual Studio's libraries, has their start-up, which sets the options and runs the initialisers as the DLL is loaded, by the program or by a `#run`. A library's DLL that a `#run` loads gets its thread-local storage and its cookie the same way (section 10.8).

**C built against the Windows SDK's headers.** An object or a static library given with `--link` whose C was compiled against the Windows SDK's and the Universal C Runtime's headers, as clang compiles C for `x86_64-pc-windows-msvc` with its defaults, finds in the runtime what such C needs besides `ucrtbase.dll` and `kernel32.dll`: the printf and scanf families, sharing the program's options (above); `__chkstk`, `_fltused`, `atexit`, `at_quick_exit` and `_onexit`; the stack protector's parts, so C compiled with `/GS` links, and thread-local storage's, so C with `_Thread_local` variables does; the symbols `_CRT_STDIO_ISO_WIDE_SPECIFIERS` and `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS` ask for; `msvcrt.lib`'s alternate names; and a start-up that runs its initialisers. The rest of the C library is `ucrtbase.dll`'s, and the libraries such an object names as its defaults (`/DEFAULTLIB`: `msvcrt.lib` and `oldnames.lib` with clang's `-fms-runtime-lib=dll`) aren't read (`/NODEFAULTLIB`, above). One thing such C may ask for isn't there, and the program's link stops with the linker's `undefined symbol` error, naming what is missing: the POSIX names the SDK's headers declare, `strdup`, `fileno`, `isatty`, `unlink` and the rest, which only `oldnames.lib` makes other names for `ucrtbase.dll`'s `_strdup`, `_fileno` and the rest, so such C calls the underscored names instead.

The memory functions, `memcpy`, `memmove`, `memset` and the rest, are `ucrtbase.dll`'s. The Universal C Runtime exports none of its functions of a `time_t` under their C names either: its headers define each as an inline function, or a macro, over its 64-bit entry point, `time` over `_time64`, and nothing a program links defines them (Visual Studio's `msvcrt.lib` defined some as the 32-bit versions). So on Windows a `libc` foreign procedure whose C name is one of these, or another of the names below, is declared, and linked, as the 64-bit function its name calls in C:

| C name | Declared and linked as |
|---|---|
| `timespec_get` | `_timespec64_get` |
| `time` | `_time64` |
| `gmtime` | `_gmtime64` |
| `localtime` | `_localtime64` |
| `mktime` | `_mktime64` |
| `difftime` | `_difftime64` |
| `ctime` | `_ctime64` |
| `ctime_s` | `_ctime64_s` |
| `gmtime_s` | `_gmtime64_s` |
| `localtime_s` | `_localtime64_s` |
| `_mkgmtime` | `_mkgmtime64` |
| `_wctime` | `_wctime64` |
| `_wctime_s` | `_wctime64_s` |
| `_ftime`, `ftime` | `_ftime64` |
| `_ftime_s` | `_ftime64_s` |
| `_futime` | `_futime64` |
| `_utime`, `utime` | `_utime64` |
| `_wutime` | `_wutime64` |

So these functions' `time_t` is 64 bits compiled, as it is interpreted and on Linux. In a compiled program, two foreign procedures named `time` and `_time64` are then one C function. The runtime's alternate names, `_stat`, `_fstat`, `_findfirst` and their kin, aren't time functions and name the 32-bit versions, as `msvcrt.lib`'s do, so the times they fill in are still 32 bits. Interpreted, C17's seven, `timespec_get` to `ctime`, are the compiler's own copies, which are the 64-bit ones, and the others are looked up by the same 64-bit names (section 10.8). Likewise the Universal C Runtime's `<math.h>` defines `hypotf` as an inline function over `_hypotf`, which it exports, so on Windows a `libc` foreign procedure whose C name is `hypotf` is declared, and linked, as `_hypotf`; interpreted it is the compiler's own copy (section 10.8). `frexpf`, `ldexpf` and `fabsf` it has only as inline functions, with no export under any name, so they are not available to a compiled program on Windows; interpreted they work, from the compiler's own C library (section 10.8). These names are the C runtime's: a library's procedure (`#foreign raylib`, section 7.6) is declared, linked and looked up by its C name as it is, so a library's own `time` is its `time`.

**Linux.** The linker is LLVM's `ld.lld`, from the compiler's own directory, with Rig's runtime, `rig_runtime.o`, from the same directory, against glibc's shared libraries `libc.so.6` and `libm.so.6`, given by path from the first of `/usr/lib/x86_64-linux-gnu`, `/usr/lib64`, `/usr/lib`, `/lib/x86_64-linux-gnu` and `/lib64` that has both:

```text
ld.lld -o OUTPUT --eh-frame-hdr -m elf_x86_64
       -dynamic-linker /lib64/ld-linux-x86-64.so.2
       DIR/rig_runtime.o OBJECTS... LIBRARIES... LIBC/libc.so.6
       --as-needed /lib64/ld-linux-x86-64.so.2 --no-as-needed
       LIBC/libm.so.6 [-rpath $ORIGIN]
```

where `OBJECTS...` is the program's object file and then the files given with `--link`, in their order (section 10.1), `LIBRARIES...` the program's libraries, and `-rpath $ORIGIN` there only when one of them is copied next to the program (section 7.6, **Libraries** below), `DIR` the compiler's own directory and `LIBC` that directory of glibc's. Between the two, glibc's dynamic loader is linked too, as `libc.so`'s linker script links it, for the few names only the loader exports, such as `__tls_get_addr`: a program needs the loader as a library only when it uses one of them. `rig_runtime.o` is compiled by the build from the C of the repository's `runtime/linux.c`: what a C program has from glibc's development files, `crt1.o` and `libc_nonshared.a` (which `libc.so` adds to every link):

- `_start`, the program's entry point, as glibc's own: it calls glibc's `__libc_start_main` with `main` and the arguments and environment the system gives, which starts the C library, runs the program's initialisers, calls `main`, and calls `exit` with what `main` returns.
- `atexit`, `at_quick_exit` and `pthread_atfork`, over glibc's `__cxa_atexit`, `__cxa_at_quick_exit` and `__register_atfork`, which `libc.so.6` exports in their place.

Nothing of glibc's development files (`libc6-dev` on Debian and Ubuntu, `glibc-devel` on Fedora) is looked for or read, so a program links the same on a system that has only glibc's shared libraries, which every glibc system has. A program needs its dynamic libraries, if it has any (**Libraries**, below), then `libc.so.6` and `libm.so.6`, in that order, and glibc's dynamic loader, `/lib64/ld-linux-x86-64.so.2`.

A foreign procedure resolves against whatever the link line provides. On Linux that is Rig's runtime and glibc's `libc`, its dynamic loader and `libm`, which holds C's `<math.h>` functions (`sqrt`, `sin`, `pow`): every program depends on `libm.so.6`, which is in glibc's own package beside `libc.so.6`, whether it calls one of its functions or not. On Windows it is the libraries above, so the C runtime's math functions (but `frexpf`, `ldexpf` and `fabsf`, above) and `kernel32`'s functions resolve too. On both, so do the functions of the files given with `--link` (section 10.1), a static library's say, and of the program's libraries (section 7.6, **Libraries** below), which come before the C library on the link line: that is how a function of any other library is reached.

**macOS.** The linker is LLVM's `ld64.lld`, from the compiler's own directory, for Apple Silicon and macOS 14 or later, against the SDK of Apple's Command Line Tools and `libSystem`:

```text
ld64.lld -arch arm64 -platform_version macos 14.0 SDK_VERSION -syslibroot SDK -o OUTPUT
         OBJECTS... LIBRARIES... -lSystem [-rpath @executable_path]
```

where `SDK` and `SDK_VERSION` are what `xcrun --show-sdk-path` and `xcrun --show-sdk-version` say, asked once per run of `rig`, `OBJECTS...` and `LIBRARIES...` as on Linux, and `-rpath @executable_path` there only when one of the libraries is copied next to the program (**Libraries** below). `libSystem` is C's library, its `<math.h>` included, and the system's in one, and the system's start-up calls `main`, so there is no runtime of Rig's on macOS: `ld64.lld` is all the compiler needs beside it. A program needs `/usr/lib/libSystem.B.dylib`, which every Mac has, and its own dynamic libraries, if it has any. What a foreign procedure links against is what the SDK's stub of `libSystem` lists: C11's `quick_exit` and `at_quick_exit`, say, are there from the macOS 15 SDK on, so with an older SDK a program calling them doesn't link, as C compiled by clang doesn't. The SDK has the system's libraries as stubs, `.tbd` files, since a Mac keeps the libraries themselves in its shared cache, so the Command Line Tools are needed to link (`xcode-select --install` installs them); without them `rig build` says `rig needs Apple's Command Line Tools to link on macOS; install them with xcode-select --install (xcrun said: ...)`, with what `xcrun` said. `ld64.lld` signs the program ad hoc, as every arm64 program on macOS must be to run; it is not signed with a developer's identity, so a program copied from another Mac is one Gatekeeper may quarantine, as any unsigned download. Once the program is linked, `dsymutil`, of the Command Line Tools too, gathers its debug information out of its object files into the `.dSYM` beside it (section 10.7):

```
xcrun dsymutil OUTPUT -o OUTPUT.dSYM
```

**Libraries.** A program's libraries (section 7.6) are found by `rig build` once the program has checked. On Windows a dynamic library is linked through an import library, which Rig makes itself, with nothing of the Windows SDK's: it reads the names the DLL exports from the DLL's export table, as `scripts/def_from_dll.ps1` reads them for `ucrtbase.lib` (above), writes them to a module-definition file, each name in quotes, and has the `lld-link.exe` beside the compiler make the import library of it, with `lld-link /lib /def:`, in the build's `.build/imports/` directory. A name whose address is in a section that isn't executable is data, which the import library gives only as `__imp_NAME`, a pointer to it; one forwarded to another DLL is code, since the loader follows it; and one exported by ordinal alone, with no name, is left out. A file that isn't a 64-bit x64 DLL, or whose export table is damaged, is an error naming it, `rig: error: 'lib/raylib.dll' isn't a 64-bit Windows DLL` or `rig: error: 'lib/raylib.dll' is a DLL whose export table is damaged` (its path absolute), and the link fails (below). A `PATH.lib` is a static library unless it is an import library: an archive holding the short import objects an import library describes its names with, as Visual Studio and `lld-link` write one beside a DLL. Then the library is its `PATH.dll`, linked dynamically through the import library Rig makes of that DLL, never through the `PATH.lib`, so the program imports what the DLL itself exports; with no `PATH.dll` beside it, the library isn't found. A system library's DLL is in Windows' own system directory, the one `GetSystemDirectoryW` gives. On Linux a system library is looked for in the directories glibc is looked for in (above), in their order (section 7.6).

The libraries are `LIBRARIES...` on the command lines above, in the order they are declared, file by file in load order (section 2.13), each file once: two declarations of one file, two modules' paths to it, say, are one library there. On Windows a static library is given by its path, and a dynamic one, a system library's included, through the import library Rig makes of its DLL, `.build/imports/K-STEM.lib`, `K` being its place among the libraries and `STEM` the DLL's name without `.dll`, from `K-STEM.def` beside it; a `.def` whose text is already the one on disk, with its `.lib` there, isn't made again, so a rebuild doesn't run `lld-link /lib` for each DLL again. The import library names the DLL by its own name, `STEM.dll`, the one it is copied next to the program as, which must be ASCII, as the system reads it in its ANSI code page (section 7.6). On Linux a static library is given by its path; a dynamic one copied as its file's name, having no other SONAME, by a directory and that name, `-L DIR -l:FILE`, so the program needs it by `FILE` and never by its path, which needn't be one on another machine. `DIR` is `.build/libs/K`, `K` being its place among the libraries, emptied and given a copy of its file alone before each link: the linker looks for each `-l:` file in every `-L` directory of the line, in their order, so in its own directory it would lose to any file of that name in an earlier library's, one nothing declares say, and two libraries copied as one name are an error (section 10.1). Any other dynamic library is given by its path, the program needing it by its SONAME, and a system library by its path too, as `libc.so.6` is (a `libNAME.so` that is a linker script, glibc's `libm.so`, is read by the linker). After a successful link each dynamic library that isn't the system's is copied next to the executable (section 10.1): on Windows as `STEM.dll`, which the system looks for in the program's directory first; on Linux as its SONAME, or else its file's name, and only then does the program get a `RUNPATH` of `$ORIGIN`, its own directory, so that the loader finds it there wherever the program is run from (`-rpath $ORIGIN`, which `ld.lld` writes as `DT_RUNPATH`, which `LD_LIBRARY_PATH` comes before). A program with none keeps its line as it was, since a `RUNPATH` of `$ORIGIN` would have the loader take a `libc.so.6` that happens to be beside any program first. On macOS a static library, a dylib and a system library's or a framework's `.tbd` stub are each given by its path, and `-rpath @executable_path` comes when a dylib is copied next to the program, which finds it there by its install name, `@rpath/FILE` (section 7.6).

**The arguments.** On both systems the program's start-up code calls `main` with `argc` and `argv` (section 10.4): Rig's runtime's `mainCRTStartup` on Windows, through glibc's `__libc_start_main` from Rig's runtime's `_start` on Linux. On Windows the C runtime makes its own `argv`, `__argv`, from the command line, which Windows keeps in UTF-16, in the ANSI code page, where `Wörld`'s `ö` is one byte (`F6` in code page 1252) and `日本` is `??`, lost. So the start-up gives `main` the Universal C Runtime's wide arguments in its place: `_configure_wide_argv(1)`, which splits the command line, in UTF-16, into wide arguments by the same rules, expanding no wildcard, as the narrow `argv` was made, then `__p___argc` and `__p___wargv`, each argument converted to UTF-8 by `kernel32`'s `WideCharToMultiByte`, an unpaired surrogate, which a Windows command line may hold, becoming U+FFFD (`EF BF BD`). They are one block from the C runtime's heap, the pointers ended by a null as C's `argv` is, then the bytes, never freed. The narrow `argv` was split from the command line in the ANSI code page, so the two may count differently: U+FF02, a fullwidth quote, is `"` in code page 1252. The arguments are as many as the wide ones, the count `_configure_wide_argv` puts in the C runtime's `__argc`, and `__argc` then gets the narrow count back, so C code that reads it with `__argv`, which stays the narrow array, finds them matching. When the wide arguments can't be had or converted, or there is no memory for them, `main` gets the narrow ones. The environment stays the C runtime's narrow one, as a C program has it, and `main` is given none. Preload's `__save_command_line` saves the `argv` `main` is given (section 10.5). These functions are `ucrtbase.dll`'s and `kernel32.dll`'s, which every program imports already, so a program imports no library more. On Linux the arguments are `argv`'s bytes as the system gives them, with no encoding assumed.

When a tool is missing, an import library or a library's copy in `.build/libs/` can't be made, or the linker fails, the compiler prints the reason (rig's own error about a DLL or a file of `.build/imports/` or `.build/libs/`, `rig: error: ...`) or the linker's own output, then `rig: error: linking failed`, and exits with status 1.

A release archive, and an installation made from one, keeps beside `rig` the linker the compiler uses from its own directory (`lld-link.exe` on Windows, `ld.lld` on Linux, `ld64.lld` on macOS) and the files it links every program with from there (`rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib` on Windows, `rig_runtime.o` on Linux), so a program links with nothing installed besides Rig, and beside them the directory `modules`, with the modules that ship with rig, where `#import` finds them (section 2.14). It holds Preload too, which every program imports, so that without it rig can't compile any program. It holds raylib as well, with its static and dynamic libraries for the archive's system in `modules/raylib/lib`, its `raylib.h`, its zlib licence and the notices of the code it bundles (section 10.11). Beside them too are libclang (`libclang.dll` on Windows, `libclang.so.23.1` on Linux) and clang's own headers in `clang/include`, which only `rig bindings` loads (section 10.10).

### 10.7 Debug information

`rig build` always writes debug information. The LLVM backend writes it from the IR's positions and scopes: **CodeView** on Windows, which the linker gathers into a **PDB** beside the executable (`hello.pdb` for `hello.exe`), and **DWARF 5** on Linux, kept inside the executable (with no name index, `.debug_names`: gdb doesn't use one it didn't make, and warns that it ignores it). On macOS it is **DWARF 4**, in the object files, as the system's linker leaves it there, and gathered from them into a **`.dSYM`** beside the executable (`hello.dSYM` for `hello`), so the program can be debugged once `.build` is gone, or on another Mac with its `.dSYM`. Visual Studio, WinDbg and cdb read the PDB; gdb reads Linux's DWARF, and lldb macOS's.

The debug information holds:

- **A file entry for each source file** of the program, the main file, Preload's `module.rig` and every file they load or import (sections 2.13, 2.14), named by its absolute path (made from the path diagnostics name it by, section 9.1, and the directory the compiler ran in, which on Linux is named as the shell names it, `$PWD`, when that is the directory: reached through a symlink, it keeps the symlink's name, as the editor that sets a breakpoint knows it), with that directory and the MD5 checksum of the file's bytes, so a debugger finds each file and can tell when it has changed. On Windows a file on a network share (a UNC path, `\\server\share\dir\x.rig`) is named `/\server\share\dir\x.rig`: LLVM's CodeView writer keeps a name that starts with `/` as it is, where it would put the share after the directory's drive, and Windows reads `/\` as the `\\` that starts a UNC path, so a debugger finds the file on the share and takes a breakpoint on it by the share's name, the file's name alone or a drive path to it. Each procedure, struct and global variable below is in the file that declares it, so a breakpoint on a line of a loaded file is found there, and a backtrace names each frame's own file.
- **A compile unit** for the program, whose file is the main file's entry, as a C compiler's unit is the `.c` file it was given, not the headers that file includes. The unit's language is C (C99), whose expression syntax a debugger then uses (`a.count`, `a[i]`; Rig's `p.*` is C's `*p`), though a module's declarations are in a namespace (**Namespaces** below), which C has none of: gdb reads no namespace in a C unit, and names them as C would, while as C++ it would show the namespaces but print every type, enum, `bool` and procedure value as C++ does, and refuse a variable named by a C++ keyword (`new`, `class`); and its producer is `rig 0.1.0 (3f9c2a1b7d4e) (LLVM X.Y.Z)`: the compiler's version and commit as `rig version` gives them (section 10.1), without the date, `-dirty` after the hash when it was dirty and `unknown` without one, and X.Y.Z the version of the LLVM the compiler is built with.
- **A subprogram for each procedure with a body**, by its Rig name, with its line and the line its body starts on, so `break main`, or `break print_line` for a procedure of Basic's that isn't generic (cdb's `bp app!Basic::print_line`: **Namespaces** below), stops at the procedure and a backtrace names each frame. Each instance of a generic procedure (section 7.11) has its own, named as the instance is, `max(T = int)`, its function's symbol being the instance's, `max$T$int`; the generic procedure itself has none, having no code. So a backtrace names a frame in an instance as the instance, gdb's `pick(T = int) (context=..., a=3, b=4, first=true)` and cdb's `generics!pick(T = int)`, and each instance's parameters have its own types, a type or constant parameter being none of them (gdb's `ptype 'ring(N = 2, T = int)'`, the name quoted, is `void (int (*)[2], struct Context *)`: the result's address and the context). A line of a generic procedure's body has code in each instance: gdb sets a breakpoint on it in every one (`generics.rig:20. (2 locations)`) and stops in each that runs, while cdb, given more than one instance, refuses it, as it does a line whose code is in several places (below), `Ambiguous symbol error`; `bm generics!pick*` sets one on each instance by its name instead, at its first instruction, before its parameters are stored (a step reaches its first line), gdb's `break 'pick(T = int)'`, the name quoted, one on that instance, and gdb's `rbreak ^pick(` one on each instance, at its first line (gdb's `break pick` as its first command finds no function, no subprogram being named `pick`; once gdb has read the program's symbols, after any command that looks in them, `break main` say, it reads `pick(T = int)` as a function `pick` with a parameter list and sets one on each instance too, `pick. (2 locations)`, as `rbreak ^pick(` does). Basic's generics make instances as any others do (section 7.11): a program's `table_set(*ages, "ada", 36)` on a `Table(string, int)` calls `table_set(K = string, V = int)`, which a backtrace names, which gdb's `break 'table_set(K = string, V = int)'` and cdb's `bp @!"basic_generic!Basic::table_set(K = string, V = int)"` stop in, and whose `table` points at the struct `Table(string, int)` (**Types** below, gdb's `whatis *table`), and a program that imports Basic has the memory debugger's `table_set(K = *void, V = Basic::Memory_Debugger_Record)`, its type argument in Basic's namespace (**Namespaces** below), and its `Table(*void, Memory_Debugger_Record)` as well, which gdb's `info types Table(` shows, the struct's argument in Basic's namespace, `Table(*void, Basic::Memory_Debugger_Record)` (**Namespaces** below), and cdb's `x basic_generic!Basic::table_set*` shows as written, the pointer argument and all. A generic with a `#modify` (section 7.12) has the instances its block's bindings make, each named by its final bindings: with a `widen` whose block gives `u8` the instance of `int`, `widen(cast(u8) 3)` and `widen(4)` both call `widen(T = int)`, the only `widen` gdb's `info functions widen` (`static int widen(T = int);`) and cdb's `x modify!widen*` list, and gdb's `break 'widen(T = int)'` stops at both calls, its `v` 3, then 4. The block runs while compiling and has no code in the program, so it has no subprogram, and a debugger never stops in it. Each operator (section 7.13) has one, named as the operator is, by its parameters' types, `operator+(Vec2, Vec2)`, each instance of a generic operator by its own, `operator-(Vec(2), Vec(2))`, the generic itself having none, and its function's symbol is the operator's, `operator$add$Vec2$Vec2`. An instance whose `#modify` gives it a declared operator's types has that operator's name too (section 7.13), so two subprograms share it, told apart only by their symbols, `operator$add$Vec2$int` and `operator$add$Vec2$int$2`. With no space after `operator`, the name is the form gdb gives a C++ operator's, so gdb shows each as written, in `info functions operator` (`static void operator*(Vec2, int);`, `static bool operator<(Vec2, Vec2);`, `static void operator-(Vec(2), Vec(2));`) and in a backtrace (`operator*(Vec2, int) (result$=..., context=..., v=..., s=2)`), and stops in one by its name quoted, `break 'operator*(Vec2, int)'` and `break 'operator-(Vec(2), Vec(2))'`; once it has read the program's symbols, `break operator+` sets one on each `operator+`. A `#symmetric` operator's use written in the other order, `2 * b`, stops there with the parameters in the declaration's order, its `v` being `b` and its `s` 2. gdb refuses a quoted name that holds `<`, reading the closing quote as part of the name: `break 'operator<(Vec2, Vec2)'` is `Function "operator<(Vec2, Vec2)'" not defined.`, and `break -function 'operator<(Vec2, Vec2)'`, or the name unquoted, `break operator<(Vec2, Vec2)`, stops there. cdb lists them by name, `x operators!operator*` (the `*` a wildcard, so it lists every operator), stops in one by `bp @!"operators!operator-(Vec(2), Vec(2))"`, at its first instruction, before its parameters are stored, and names it in `k`, `operators!operator*(Vec2, int)`, an offset after it. Its `bp @!"..."` refuses a name that holds `*`, to it a wildcard, or `[`, as every multiplying operator's does, every compound one's, its first parameter a pointer, and that of any operator with a parameter that is a pointer, an array, a view or a resizable array: `bp @!"operators!operator*(Vec2, int)"` is `Couldn't resolve error at '@!"operators!operator*(Vec2, int)"'`, and so is `bp @!"operators!operator-(Vec2, [2]int)"` of an `operator - :: (a: Vec2, b: [2]int)`. `bm` with the name, `bm "operators!operator*(Vec2, int)"`, reads it as a pattern, which the name itself fits, a `[` in it too, and sets one there, and on each other operator a `*` in the pattern fits too: `operator+(Vec2, int)`, were it declared. The internal procedures of section 10.5 have none, and neither have Preload's `__runtime_init` and `__save_command_line` (also section 10.5), so a debugger steps over them. `main`'s hidden `argc` and `argv` (section 10.4) are described nowhere, neither in its subprogram's type nor as its variables, so `break main`, `main ()` in a backtrace and `ptype main` are what they would be without them: `main` takes nothing.
- **Namespaces:** one for each module (section 2.14), named after it, holding the module's procedures (its generics' instances and its operators too), global variables, top-level constants, structs, unions and enums, each still in its file. The program's declarations and Preload's are in none: Preload's names are the language's own, reserved in every scope (section 4.6), and written without a module's name everywhere. cdb, Visual Studio and VS Code name each of a module's declarations in its namespace: cdb's `x app!*skip_spaces*` lists `app!json::skip_spaces` and `app!paint::skip_spaces`, `bp app!json::skip_spaces` stops in json's, `bm app!*skip_spaces` in both, `k` shows `app!Basic::print_line`, `?? Basic::TIME_TEXT_MAX` prints Basic's constant, `?? json::red` json's global, and `dv /t` a pointer to json's struct as `struct json::Color *`; `bp app!print_line` finds no Basic `print_line`. gdb reads no namespace in a C unit (**A compile unit** above), and names them as before: `break skip_spaces` stops in every module's (`skip_spaces. (2 locations)`), `break print_line` in Basic's, a backtrace says `skip_spaces (context=..., ...)`, and `print red` and `ptype red` find json's global; `break json::skip_spaces` is `Function "json::skip_spaces" not defined.`. No two types of one namespace have one name, so a debugger finds each one's layout by its name, as cdb finds the layout behind a pointer. The only types of one scope that share a name are two files' `#scope_file` ones (section 2.14): each after the first in load order is named with `$2`, `$3`, ... after its name, `Node` and `Node$2`, which no type a program writes is. A view or a resizable array is in no namespace, and is named after its element as the debugger names it, a module's types qualified, so json's `[]Color` is `[]json::Color`, beside paint's `[]paint::Color` and the program's `[]Color`, and a `[..]Node$2` is apart from a `[..]Node`. An instance of a generic struct is in its generic's namespace, and its name writes its arguments as the debugger names them, a module's types qualified, at every depth: Basic's `Table(string, Value)` of a json `Value` is cdb's `Basic::Table(string, json::Value)`, and the program's `Box` made with json's `Color` is `Box(json::Color)`, beside its `Box(Color)` of its own `Color`; gdb shows the struct's own name, `Table(string, json::Value)`. An instance of a generic procedure, and an operator or its instance, writes its types so too, in gdb as well: m's `show` given n1's `#scope_module` `Hidden` and n2's is `m::show(T = n1::Hidden)` and `m::show(T = n2::Hidden)` to cdb, `show(T = n1::Hidden)` and `show(T = n2::Hidden)` to gdb, where messages say `show(T = Hidden)` for both (section 9.1), and json's `operator+` on its own `Color` is cdb's `json::operator+(json::Color, json::Color)`; a type of the program's or the language's is written alone, `max(T = int)`, and a repeated `#scope_file` one with its `$2`, `operator+(Node$2, int)`. A type's description (section 3.16) keeps the name the program writes, `Table(string, Value)`.
- **Symbols:** every procedure and global variable of the program has a symbol of its own, its name in the object file, however many scopes declare its name. A module's is its module's name, a `.` and the base: its name, or an instance's or an operator's symbol (sections 7.11, 7.13), `json.skip_spaces`, `json.count`, `Basic.max$T$int`, `json.operator$add$Color$Color`. The program's and Preload's are the base alone. One that an earlier declaration's symbol already has, in load order, is followed by `$2`, `$3`, ..., the first number none has: two files' `#scope_file` `helper`s of the program are `helper` and `helper$2`, and a module's `json.helper` and `json.helper$2`. No Rig name has a `.` or a `$`, so no two declarations share one. The program's `main` is `main`, exported (section 10.4), and a module's `MODULE.main`, as any of its declarations. A foreign procedure links to its C function by its C name whatever its symbol (section 7.6), so two modules' `puts :: (s: *u8) -> s32 #foreign libc;` both call C's `puts`; a `#c_call` procedure is called by C through its address, never its name (section 7.6), and has a symbol by the rule above; and a `#compiler` procedure is found by its name (section 10.8). A debugger names each by its Rig name, in its namespace, never by its symbol.
- **Lexical blocks** following the program's scopes (section 4.7): each `if`, `else`, `push_context` and standalone block, each loop's body, which starts at its `for` or `while`, and each case of a switch, which starts at its `case` (section 6.14); and one inside its block for each declaration of a local or a constant that hides a name a debugger shows (a global, a parameter, an outer local, a constant, a procedure), from the declaration to the end of the block (rustc starts one at every `let`), but a constant's after code that can't go on in its block, as after a `return`, `break` or `continue`, or after a block or an `if` that always ends in one (**Constants** below). An `#if` makes none, since it makes no scope (section 4.9): the taken branch's locals are in the block around it. Each copy of a deferred statement (section 6.12, and the line table below) is a block of its own, at the deferred statement, inside the block where the `defer` was reached, so what each copy declares is a variable of its own (and a name a block it leaves hides is, inside the copy, the one the deferred code reads); on Windows the blocks such a copy leaves can lose theirs (below).
- **A line table**, mapping machine code to source positions. Each instruction is at the first token of the statement it comes from; a loop's test and step are at its `for` or `while`, an `if`'s test at its `if` and the jump out of each of its blocks at that block's `}` (an `else if` chain is left from the block that ran straight to the code after the chain, so a debugger doesn't stop at the `}` of an arm that didn't run), a switch's value, the comparisons that pick its case (a string switch's too), the setting of each `it` its cases declare (a tagged union's switch) and its no-case failure at its `if`, the jump out of each case at the switch's `}` and a `#through`'s jump at the `#through`, which usually has no instruction, the next case being laid out right after it (so stepping from the `if` stops in the case that runs, never at a `case` line, and from a case's last statement at the switch's `}` or straight at the code after it, never at another case's line), a failing runtime check at the check's own position (the one its message names), and the return at the end of a body at its `}`. A parameter's default value that a call leaves out (section 7.2) is the caller's code, so all of its instructions, a failing check's included, are at the statement holding the call, as the call's own are, whatever file the default is written in, and so are those of the defaults its own calls leave out: stepping never stops at a default's own line, and only a failing check's message names the default's own place (section 8.1). An `#if` adds no code of its own: the taken branch's statements are at their own lines, so a line holding only an `#if` and its `{`, or only a branch's `}`, has none, and neither does the branch not taken (section 4.9). A deferred statement is compiled at each way out of its block, a copy for each (section 6.12), each copy's instructions at their own statements' positions, and the `defer` adds no code of its own, so its line has code only where the copies are. After the copies, the instruction that leaves is where it would be with no `defer`: a `return`'s, `break`'s or `continue`'s at its keyword, the jump out of an `if`'s block at that block's `}`, a loop body's jump to its test or step at the loop's keyword, and the return at the end of a body at its `}`. So stepping out of a block stops at the deferred lines, in the order they run, then at the place that leaves when it has code of its own there (a `return`'s, `break`'s or `continue`'s line, an `if` block's `}`, the loop's keyword, the body's `}`), and goes on. Only a `return` whose values take code to work out (a variable read, a call, an aggregate copied) stops at its line before the deferred lines too: a `return;`, a `return` of a constant, a `break` or a `continue` has none before them. A jump to the code laid out right after it has no instruction, with a `defer` or without, so a `break` at the end of a `while` body can go from the deferred lines straight on after the loop. A standalone block has no jump at its `}`, so after its deferred lines a debugger goes on to the statement after it. On Linux each entry has a line and a column; on Windows only a line, as clang writes CodeView, so a line is one entry however many columns its code spans.

- **Variables:** every local variable, parameter, loop iterator (`it`, `it_index` or a named one) and global variable, by its Rig name and with its type. A local is in the lexical block that declares it, or, when it hides a name a debugger shows (a variable, a procedure, or a constant below), in the one its declaration starts, since a debugger shows a block's variables over the whole block, but a declaration hides a name only from its end: so before `g := 10;` a debugger shows the variable `g` it hides, from the declaration on the new one (its initializer is still in the block around it, and reads the outer one), and on leaving its block the outer one again. Parameters are stored in their own stack slots before the body's first line, so a breakpoint at a procedure already shows them. A scalar parameter's slot is where the program itself reads it from, as clang's code does at `-O0`: a value a debugger writes there (gdb's `set var n = 2`, cdb's `?? n = 2`) is the one the program goes on with. A parameter passed by address (a struct, array, view, resizable array or string, a `..T` parameter's view included: a `..T` parameter is shown as the `[]T` it is, section 7.2) is described as what is passed, the same in DWARF and CodeView: a pointer to the value, held in its slot. So a debugger shows the address and names the fields through it (gdb's `p->a`, `*p`, and `p.a`, which gdb reads through a pointer too; cdb's `a->count`; Visual Studio's `a.count`), and calls the procedure with an address (see **Types**). A `#c_call` procedure's struct, union or tagged union parameter, which arrives as the platform's C passes it (section 10.4), is a parameter of its own type instead, as C's is: lowering puts it in a slot of its own before the body's first line, from the registers or the memory it came in, and the body reads it there, so a debugger shows it by value (gdb's `info args` in a `scale :: (v: Vector2, k: float32) -> Vector2 #c_call` is `v = {x = 1, y = 2}`, cdb's `dv /t` `struct Vector2 v`, and `v.y` names a field). On Windows a struct, union or tagged union of any size but 1, 2, 4 and 8 bytes is passed by a pointer to a copy (section 10.4), and cdb reads a parameter of one as that pointer, so the variable is a slot holding the address of the parameter's own slot: cdb's `dv /t` is `struct Matrix * m = 0x...`, and `?? m->m15` its field (`?? m.m15` is `Type is not struct/class/union for operator. '.m15'`), what the body itself reads. A `#c_call` procedure has no `result$`: it returns its struct as C does. A tagged union's switch's `it` (section 3.20), the member in the union itself, is described the same way: a pointer to the member's type (`*Circle`), in the case's lexical block, held in a slot of its own set before the case's first statement, so gdb's `print it.r` and `print *it` and cdb's `?? it->r` show the member in the union. Each hidden result pointer is a parameter too, before the visible ones, named `result$` (`result$1`, `result$2`, ... when there are several), a name no Rig variable can have but both debuggers take in an expression (gdb's `print result$`, cdb's `?? result$`). It points at the caller's memory for the result, a temporary, the variable the call declares, or the caller's own result memory (section 10.4), which holds the value once `return` has written it there, or, when a local the procedure returns lives there (section 10.4), as that local changes. Such a local is described where it lives, through `result$`. On Linux it is by value, so gdb's `info locals` and `print p.b` show it as any local's. On Windows it is a pointer to its type, as a struct parameter is, so cdb's `dv /t` is `struct Pair * p = 0x...` and `?? p->b` its field. On Linux `&p` is `result$` (`result$k` for the result it lives in, when there are several), and on Windows `p` itself; on both, what a debugger writes into it is the caller's variable. Two such locals in disjoint blocks share the memory, so a debugger may show one, outside its block, with the other's value. The context a procedure is given (sections 7.10, 10.4) is a parameter after them, before the visible ones, named `context`, a `*Context` marked artificial, as clang marks C++'s `this`: so gdb's `print context->allocator` and cdb's `?? context->allocator` show the current allocator, and a frame line shows it (`twice (context=0x..., n=4)`). `main`'s is a local `context`, holding `default_context`'s address, set before its first line, so `break main` already shows it. A `push_context` block's is a local `context` in the block's lexical block, the address of what it pushed, hiding the one around it. A `#c_call` procedure has one only in its `push_context` blocks: outside them, gdb's `print context` is `No symbol "context" in current context.`, and cdb's `dx context` can't bind the name.
- **Constants:** every constant the program declares (section 4.2), at the top level or in a body, used or not, by its Rig name and with its type, but a type alias (`V :: Vec2;`, section 3.22), which is a type, no value, and adds no type of its own: a debugger shows a value of it by the type's own name, `Vec2`; a library (`raylib :: #library "lib/raylib";`, section 7.6), which isn't a constant: it has no value, and nothing of it is in the debug information; and one naming a procedure (`OP :: add;`: a debugger knows the procedure by its own name) unless it hides a name a debugger shows, the predeclared `OS` (section 4.9), which the program doesn't declare, one in a nested block that can't run, after code that can't go on in the block around it (as after a `return`, `break` or `continue`, or after a block or an `if` that always ends in one: section 4.2), which has no code for a debugger to stop in, and one that hides a name, after such code in its own block, which would hide it only where there is no code. An untyped integer constant is shown as an `int`, an untyped float as a `float64`, so its value shows whole (section 3.12), and `N :: null;` as a `*void`. A number, an enum's value, a `bool` or `null` is a constant value with no storage (CodeView's `S_CONSTANT`, DWARF's `DW_AT_const_value`); a constant holding data (a string, a struct, an array, a `#run`'s view) is a variable at its read-only data (section 10.3), and so is a pointer to a string literal (`GREETING :: cast(*u8) "hi";`), at the 8 bytes holding its address there, since CodeView can't give an address as a value, and so is a body's constant naming a procedure that hides a name a debugger shows, at 8 bytes holding the procedure's address, so a debugger shows the procedure where the constant hides the name (under a top-level `OP :: 5;`, cdb's `?? OP` after `OP :: add;` is `add`'s address, not `0n5`). A body's constant that hides nothing is in the lexical block that declares it, even after a declaration that started one inside it: it needs no code where it is declared, and a debugger shows it wherever its block has code. One that hides a name a debugger shows is in the block its declaration starts, as a local is, and so is shown only where code follows it in its block: so in `{ y := x + STEP; LIMIT :: 99; z := LIMIT + y; }` under a top-level `LIMIT :: 12;`, a debugger shows `LIMIT` as 12 at `y`'s line, 99 at `z`'s, and 12 again after the block (on Windows, not when a `return`, `break` or `continue` leaves the block through deferred code: see below). A copy of deferred code (section 6.12) declares its constants anew, as it does its variables. gdb's `print` and `info locals`, cdb's `??` and `dv /t`, and VS Code's Watch, hover and Debug Console show them, on both systems (gdb's `print LIMIT` is `12`, and for `RATIO :: 0.1;`, an untyped float shown as a `float64`, `print RATIO` is `0.10000000000000001`; cdb's `?? LIMIT` is `int64 0n12`). cdb's `dx` doesn't find a top-level number constant, where `??` does; and VS Code's Variables view lists only what has storage: a body's constants holding data, its pointers to a string literal and its procedure constants that hide a name, not its numbers, `bool`s and `null`s.
- **Types:** the integer types, `bool` and the float types as base types (`u8` as an unsigned char, so a string's bytes show as text); pointers (`*void` as C's `void *`); structs with their fields and offsets, each instance of a generic struct (section 3.23) a struct of its own, named as the instance is, `Map(string, int)`, at its generic's line, its fields typed with its arguments, so a debugger shows a value of it by that name and follows a field that points at its own instance (gdb's `whatis p` of a `Pair(int, bool)` is `type = struct Pair(int, bool)`, its `print p` `{first = 7, second = true}`, `ptype head` of a `List(int)` `struct List(int) { int value; struct List(int) *next; }` and `print head.next.value` the next one's value; cdb's `dv /t` lists `struct Pair(int, bool) p` and `struct Ring(int, 3) r`, its `?? r` `items : [3] 0n0`, and `?? head.next->value` `0n2`); an instance a `#modify` block decides (section 7.12) is named by the bindings the block leaves, so `b: Box(u8)`, with a `Box` whose block gives `u8` the instance of `int`, is gdb's `type = struct Box(int)`, its `print b` `{v = 5}` for a 5, and cdb's `dv /t` `struct Box(int) b`. gdb reads a struct's name as C++ would before it shows it, so an instance whose one argument is a pointer to a type named by no C++ keyword, `Box(*u8)`, which C++ reads as a declaration of `u8` as a pointer to `Box`, shows in its `whatis`, `ptype` and `info types` as `Box* u8` (`Box(*Vec2)` as `Box* Vec2`), while `whatis/r` and `ptype/r` show the name as it is, `struct Box(*u8)`, as cdb's `dv /t` does, `struct Box(*u8) b`; `Box(*int)`, `Box(*bool)`, `Box(Box(*u8))` and `Two(*u8, int)` read as no declaration and show as written. An alias adds no type and no variable, whatever type it names (section 3.22): a value declared `Int_Pair` shows as the `Pair(int, bool)` it is, and neither gdb's `info types` and `info locals` nor cdb's `dv /t` lists the alias; unions (section 3.19) as union types, as C's are described, with their members, all at offset 0, so a debugger shows every member over the same bytes (gdb's `print v` of a `Value` holding 1.5 is `{i = 4609434218613702656, f = 1.5, p = 0x3ff8000000000000}`, its `ptype v` `union Value {...}`; cdb's `?? v` lists `i`, `f` and `p`, each at `+0x000`); an anonymous member as a member with no name, at its offset, of a struct or union type with no name, declared at the member's keyword, as clang describes C's, so a debugger reaches its fields as the outer type's (gdb's `print e.key.code`, cdb's `?? e.key.code`): gdb shows it as a value with no name among the outer one's (`{kind = 2, {key = {code = 65}, mouse = {x = 65, y = 0}}}`), and on Windows LLVM's CodeView lists its fields in the outer type, at their offsets, as Microsoft's compiler does C's, so cdb's `?? e` shows `key` and `mouse` at `+0x004`, after `kind`; a tagged union (section 3.20) as the C struct it is laid out as, named as the union, of two members: `tag`, at 0, of an enumeration with no name over the tag's type, an enumerator for each member named as the member and valued its index, so a debugger shows the member the tag names; and, unless every member is `void`, a member with no name at the members' offset, of a union with no name of the members that aren't `void`, each at 0, as clang describes C's anonymous union, so `s.circle` shows the member as it does in C, whichever the union holds (gdb's `print s` of a `Shape` holding a circle of radius 3 is `{tag = circle, {circle = {r = 3}, rect = {w = 3, h = 0}}}`, its `ptype s` `struct Shape { enum {circle, rect, empty} tag; union { struct Circle circle; struct Rect rect; }; }`; cdb's `?? s` writes the tag as its number and its enumerator's name, `0 ( circle )`, then lists `circle` and `rect` at `+0x004`, in the struct itself, as it lists any anonymous member's fields), a member named `tag` listed as `tag$`, a name no Rig member can have but both debuggers take in an expression, as `result$` is (listed as `tag`, it would be a second `tag` in the struct, through the union, and gdb crashes on `s.tag` then), so `s.tag` is the tag and `s.tag$` the member (gdb's `print k` of a `Token :: union #tagged { word: s32; tag: s32; }` holding its `tag` 5 is `{tag = tag, {word = 5, tag$ = 5}}`); enums (section 3.18) as enumeration types, as a C `enum` with a fixed type is described: named as the enum, at its declaration, over its integer type, with an enumerator for each member, in order, of the member's value (read as unsigned for an unsigned integer type, so an `enum u64`'s largest member is 18446744073709551615), so a debugger shows a value by its member's name and one that no member has as its number, and an `enum_flags` value as it shows a C `enum` of flags (gdb's `(VISIBLE | GLOWING)`, when each member is a bit of its own); `[N]T` as arrays of N elements; `[]T` and `string` as structs `{ count: int; data: *T; }` named `[]T`, `T` written as the debugger names it (**Namespaces** above: `[]json::Color`), and `string`; `[..]T` as a struct named `[..]T`, `T` so written, of its four members, `{ count: int; data: *T; allocated: int; allocator: Allocator; }` (section 3.17), so a debugger shows them and reaches the elements through `data` (`numbers.data[2]`, gdb's `print *numbers.data@numbers.count` for them all); and a procedure type as a pointer to the subroutine type of its signature, as C's function pointers are described, `#c_call` or not, one node for each procedure type. A procedure's type says how it is called (section 10.4), the same in DWARF and CodeView, which for Rig's own convention isn't how C would pass the same types: an aggregate parameter is a pointer to its type, each aggregate result a pointer parameter, `result$`, before the visible ones, and the context a `struct Context *` after the result pointers, in every procedure type that isn't `#c_call` (section 10.4), the procedure returning its one scalar result, or nothing when it has none or several (gdb's `ptype make` is `void (struct Pair *, struct Context *, int)`, `ptype sum` `int (struct Context *, struct Pair *)`; cdb's `dt make` `void (Pair*, Context*, int64)`). A C signature's type, a `#c_call` procedure's and a `#c_call` procedure type's, is C's, since its structs, unions and tagged unions cross as C passes them on the platform (section 10.4): it describes them as C's debug information does, a parameter of the struct's own type and the struct as the result, with no `result$`, whether the platform passes the struct in registers, copied onto the stack or by a pointer to a copy, or returns it through a pointer the caller gives, which the debugger works out from the platform's C rules, as it does for C's own functions. So gdb's `ptype scale` of `scale :: (v: Vector2, k: float32) -> Vector2 #c_call` is `struct Vector2 {...} (struct Vector2, float32)`, the struct's fields spelled out, and cdb's `dt scale` shows `Vector2 (Vector2, float)`, over three lines; gdb's `print scale(v, 3)` passes `v` by value and shows the `Vector2` it returns, `{x = 3, y = 6}`, and its `finish` out of `scale` shows `Value returned is $1 = {x = 3, y = 6}`, as for a C function (cdb's `.call` can't pass a struct by value, so it calls none of them that takes one). A value of a `#c_call` procedure type that takes or returns a struct is a pointer to the same signature. A debugger that calls a procedure from an expression passes what that type says, so a call passes addresses where the procedure takes them, and the context, which the frame's `context` gives: given `q`, a `Pair`, gdb's `print sum(context, &q)` and cdb's `.call sum(context, &q)` return `q.a + q.b`, and gdb's `print make(&q, context, 7)` and cdb's `.call make(&q, context, 7)` make `q` `{a = 7, b = 8}`; cdb refuses `.call make(7)` (`Too few arguments`). Where the frame has no `context`, in a `#c_call` procedure outside its pushes, `&default_context` is one to pass. A procedure's default values are its Rig callers' (section 7.2), and its type has none, so a debugger's call of it gives every argument. gdb's `finish` out of a procedure that returns an aggregate through `result$` shows no value, rather than whatever the registers held. After it the procedure's frame is gone, and `result$` with it: to see the value, print `result$` before leaving (gdb names the address `$1`, say) and `*$1` after `finish`, or print the variable the caller assigns once its call's line is done. A procedure whose parameters and results are all scalars is called as C's, the context first (gdb's `print twice(context, 4)`, cdb's `.call twice(context, 4)`), and a `#c_call` procedure, which takes none, with its arguments alone. A procedure value's subroutine type is the one a procedure of its type has, so a debugger shows the value as an address and the procedure there, and calls through it as it calls the procedure: gdb's `print f` is `(int (*)(struct Context *, int, int)) 0x401136 <add>` and `ptype` of a value holding `make` `void (*)(struct Pair *, struct Context *, int)`; cdb's `dx f` is `procedure_values!add+0x0 [Type: __int64 (__cdecl*)(Context *,__int64,__int64)]`, after the address. A null value shows as `0x0`. gdb calls through a value as C does, `print f(context, 10, 20)`; cdb's `.call` takes only a procedure's name, but calls through a value with C++'s expression evaluator, `.call @@c++(f)(context, 10, 20)`. CodeView keeps no names for the built-in types, so Microsoft's debuggers show C's names for them (`int` is `int64`, `s8` is `char`, `float64` is `double`); gdb shows Rig's.

**macOS.** lldb is the system's debugger, and comes with the Command Line Tools. What is said here of Linux holds there, but for these:

- It is DWARF 4, not 5: the `lldb` and `dsymutil` of Xcode 15 and older don't read all that LLVM writes in DWARF 5. DWARF 4 has no place for a file's MD5 checksum, so lldb can't tell that a file has changed since the program was built.
- lldb takes a procedure by its Rig name (`breakpoint set --name main`), a generic procedure's instance or an operator by a regular expression over its whole name (`breakpoint set --func-regex "^pick\(T = int\)$"`: Xcode 15's takes the parentheses in `--name` for a C++ signature). A frame mostly shows such a name without what is in its parentheses, `pick(context=...`, and ``image lookup --address `$pc` `` shows it whole. A module's types are named with its namespace, `shapes::Color`, as are the types in an instance's or an operator's name.
- The parameters `context` and `result$` aren't marked artificial (the `context` a procedure has as a local, `main`'s or a `push_context`'s, is): lldb leaves an artificial parameter out of the procedure's type, and then neither takes it in a call nor passes it. So `expression twice(context, 3)` and `expression make(&q, context, 7)` work as gdb's `print` of them does.
- A constant that is data (a struct, an array, a string, a pointer to a literal), top-level or a body's, has a symbol of its own in the program, `const.0` say, local to its object file, so no C object's name meets it: `dsymutil` and lldb find by its symbol where a variable is.
- lldb shows an `enum` value no member has as members it can take from it and the rest as a number (`FREE_ALL | 0x4`), an `enum_flags` value's way, where gdb shows the number alone.
- lldb writes the integer and float types by C's names, `long` for `int`, `float` for `float32`, and structs, views and arrays by Rig's. It has a summary of its own for any type named `Rect`, an old one of the Mac's, which fails on a program's (`summary string parsing error`); `expression --raw -- r` shows the struct.

`using` (section 3.21) changes nothing in the debug information, which describes what is laid out. A `using` field is a struct's member as any field is, so a debugger shows it by its name and reaches what it holds by its whole path: gdb's `print p` of a `Player` shows `entity = {id = 1, position = {x = 1, y = 2}}` among its fields and cdb's `?? p` lists `entity` at `+0x010`, and `p.entity.position.x` is the field `p.position.x` names, while `p.position` is no member to them (cdb's `Type does not have given member`). A `using` pointer field is the pointer it is, `s.transform.x` (cdb's `s.transform->x`). A `using` parameter is the parameter it is, its fields written through it, `e.position` (cdb's `e->position`): a name the body reaches through it, a bare `position`, is no variable to a debugger (gdb's `No symbol "position" in current context.`).

A line of deferred code that runs at more than one way out of its block has its code in several places, one per copy, and the debuggers treat a breakpoint on it by their own rules and LLVM's, not Rig's. cdb takes a breakpoint on a line only when the line's code is in one piece, as it refuses one on a `for` line, so it refuses one on such a line (`Ambiguous symbol error`). gdb keeps one place of a line per lexical block, and LLVM writes a lexical block only for a scope that declares a variable itself (a scope that holds only other scopes is folded into the one around it too): so the copies of a deferred line are one place, the first copy in the code, where a breakpoint stops only when that copy runs, unless the line is in a block of the deferred code that declares a variable itself. Both statements of `defer { t := f(); g(t); }` have a place per copy, but the `if` line of `defer if c { t := f(); g(t); }` one, since `t` is in a block inside it. Stepping goes through every copy that runs, in both debuggers.

A `return`, `break` or `continue` that runs the deferred statements of a block around the blocks it leaves puts their copies among those blocks' code, but outside them, so each block it leaves that declares a variable has its code in pieces. DWARF describes a block in pieces, and gdb shows each variable in its own block. LLVM's CodeView writer describes no block in pieces: it puts the variables such a block declares in the block around it, so on Windows a debugger shows them over that whole block, outside their own as `<value unavailable>`. A constant such a block declares has no range in CodeView, a number, `bool` or `null` (`S_CONSTANT`) or one at its read-only data (a static local: a constant holding data, a pointer to a string literal, a procedure constant that hides a name), so none to be unavailable outside: on Windows a debugger shows it with its value over the whole block around it, and one that hides an outer name hides it there too. In `main :: () { a := 1; defer putchar(97); putchar(10); { y := 5; LIMIT :: 99; LABEL :: "inner"; if y == 5 { return; } putchar(98); } }` under a top-level `LIMIT :: 12;` and `LABEL :: "outer";`, cdb's `dv /t` at `putchar(10);` lists `y`, `LIMIT` and `LABEL` as well as `a`, `?? LIMIT` there is `int64 0n99` and `?? LABEL` `"inner"`, where gdb's `print LIMIT` is `12` and `print LABEL` `"outer"`. A procedure's `defer free(p);` with a `return` in a loop does it to the loop's iterators.

A debug type is made at most 1000 levels deep (the limit of section 9.4), counting each type along its longest chain of fields, pointees and elements. A program can chain types more deeply (structs held by value, each declared after the one it holds, or each holding a pointer to the next); past the limit a pointer is described as `void *` and any other type as a declared struct of its name with no fields (a union as a declared union, an anonymous one with no name), so the compiler's work stays bounded.

A library's C (`#library`, `#system_library` and `#system_framework`, section 7.6) is described by the library's own symbols, when it ships them, never by Rig's: a debugger stops in its functions and shows their frames among the program's, with their C files and lines. A static library's debug information is gathered into the program's, the PDB beside the executable or the executable's DWARF, as an object file's given with `--link` is; a dynamic library's stays its own, the DLL's PDB, which a debugger finds by the path the DLL records (`rig build` copies the DLL next to the program, not its PDB, section 10.6), or the `.so`'s DWARF. So stopped in a library's `greet_twice`, called from the program's `twice_it`, cdb's `k` shows `greet!greet_twice [...\lib\greet.c @ 11]` (`app!greet_twice` when it is linked statically) above `app!twice_it+0x19 [...\app.rig @ 15]`, and gdb's `bt` `greet_twice (x=21) at lib/greet.c:11` above `twice_it (context=..., x=21) at .../app.rig:15`, and each shows the library's parameters (cdb's `dv`, `x = 0n21`; gdb's `info args`, `x = 21`). When a program links a library dynamically, its own `greet_twice` on Windows is the import thunk that jumps to the DLL's: cdb's `bm *!greet_twice` sets a breakpoint on both, and one on the library's line, ``bp `greet.c:11` ``, stops in the library's alone.

Frame pointers are kept (section 10.4), so the stack can be walked without unwind tables.

What this section says of the variables and their stack slots holds for unoptimised code, what `rig build` of a file makes without `--optimize`, and a build program's workspace without `optimize` (section 7.9): every local, parameter and iterator is shown with its value, and a parameter is in its own slot, as clang's `-O0` code has it, so a value a debugger writes is the one the program goes on with. With `optimize`, the debug information is still written, and marked as describing optimised code, but the optimiser may keep a variable in a register, or nowhere, for some of its life: a debugger may show it as optimised out, a line may be stepped through out of order or not at all, and writing a variable may have no effect. The optimiser may also drop the read-only data of a constant no code reads, and a debugger can't show that constant then.

### 10.8 The interpreter

The compiler can run a program's code itself, while compiling, on its interpreter (`src/interp.cpp`, section 10.2): `#run`'s code runs there (section 7.8), and so do the `#modify` blocks of generics (section 7.12). There is one interpreter per compilation, made when the first `#run` or `#modify` block runs, and every one of the compilation runs on it, in the compile-time module the checker lowers what each reaches into, so they share its globals (below). It runs the IR that lowering makes, the same the LLVM backend compiles, not the source and not a translation of it, and each instruction means what it means compiled: integers wrap, floats are IEEE 754's (a `float32` computed as one, never as a `float64`), a float converted to an integer saturates, copies are `memmove`s, and the runtime checks of section 8 are lowering's, so they are the same checks. The bounds checks are always there in the compile-time module, whatever `rig build --no-bounds-checks` says, except in a procedure marked `#no_abc` (section 7.7). A program gives the same results interpreted as compiled. The test suite holds it to that: every program of `tests/run` is run interpreted too, its top-level `#run`s first, then `main`, and must print the same output, exit with the same status and fail with the same runtime error as compiled, but for a program the interpreter can't run (one that hands C a Rig procedure, or whose C calls one, below), which must stop with that runtime error instead, after printing the start of its output (`CONTRIBUTING.md` has the details).

**Memory.** The interpreter's memory is native memory of the compiler's own, laid out as the target's (section 10.3), so a pointer is a plain address, and C's functions (`malloc`, `memcpy`, `strlen`) work on interpreted data directly. So a memory error that no check catches (section 8.6), such as a write through a dangling pointer, or past a local array with bounds checks off, or by C given a bad pointer, is one in the compiler's own memory, which holds the interpreter's stack and globals and the compiler's own data: it may corrupt the compiler or stop it, as it would the compiled program.

- **Globals** are made in memory from their bytes, and the addresses they hold (a string literal's, another global's, a procedure's) are written into them: a Rig procedure's is the address standing for it (below), a foreign one's its C function's. They are all writable, a string literal's bytes and a constant's data too, which a compiled program keeps read-only (writing them is a memory error no check catches, sections 3.8, 5.17 and 8.6). A `#run` that writes them so has made that memory error too: the `#run`s after it may see what it wrote, but the program keeps the value the constant was written or baked with. A large one takes the machine's memory only where a run uses it. They last as long as the interpreter: what one run leaves in a global, the next run sees, as every `#run` of a compilation shares them (section 7.8). The program's own globals are not these: it starts from their written values.
- **The context** (section 7.10) is the world's own: Preload's `default_context` and its temporary storage are globals of the world, as every global is. Each run's procedure calls Preload's `__runtime_init` first, as `main` does, and only the world's first call sets them up, so every run starts with the same default context, whose allocator is the heap of the C library the interpreter calls (below), and they share its temporary storage (section 7.8). No run's start calls `__save_command_line`, so the world's `__command_line_arguments` is the empty view, its written value, and a `#run` sees no command-line arguments, unless a run's own code saves some by hand (section 7.8).
- **Type descriptions** (section 3.16) are globals of the compile-time module too. A `#run`'s lowering writes those its code needs, on demand, before it runs, each the first time any `#run` needs it, and the interpreter maps them into its memory as it maps any global, laid out as the compiled program's (section 10.3), with the addresses they hold written in: once per type for the compile-time world, so every `#run` of the compilation sees one description per type, at one address.
- **Locals** live on the interpreter's own data stack, of 8 MB. Each call of a procedure gives it one slot per local (but a local living in its caller's result memory, section 10.4) and per temporary slot (temporaries share slots between statements, section 10.3), at its start, however often the block that makes it runs, as the compiled program's frame has one per stack slot (section 10.3): a loop that declares a local, or makes a temporary, uses the same slot on every turn.
- **Calls** keep their bookkeeping (each frame's values and the call it came from) on that stack too, so recursion that never ends runs out of it, however small its frames, and fails with the runtime error `stack overflow` (below), where the compiled program would crash. The interpreter keeps its frames there and never recurses itself, so deep recursion in Rig can't overflow the compiler's own stack.

**Procedure values.** A Rig procedure has no machine code to point at, so its value at compile time is an address standing for it: one of a range of 1 MB of the compiler's own code, which a call through the value maps back to the procedure. A Rig procedure, the k-th of the lowered program or of the compile-time module (counting from 0, the compiler's and foreign ones included, though a foreign one's place is never handed out), stands at 16 × k bytes past the range's start: 16 bytes apart, as functions' code is aligned. These values behave as the compiled program's do (section 3.15): each procedure's is distinct, never null, and the same however it is taken, from the procedure's name, from a global holding it, or cast to `*void` and back. A call through an address of the range that is no procedure's (made from an integer) is the runtime error `call of an address that isn't a procedure`. The range limits an interpreted program to 65,536 procedures, its foreign ones and the compiler's included; a larger one doesn't run: `the program has N procedures, more than the 65536 the interpreter can give addresses to`. A foreign procedure's value is its C function's real address. A call through a non-null address outside the range, such as a foreign procedure's value, is a call of C, made through the thunk (below): one through an address that holds no C function, such as a global's, is a memory error no check catches (section 8.6), in the compiler's own memory.

C can't call into the interpreter, so a Rig procedure can't be given to C at compile time. A call of C given one as any pointer argument, fixed or variadic, is the runtime error `a Rig procedure can't be passed to C at compile time, for now`, at the call: a `#c_call` procedure given to `qsort` as its comparison (section 7.6), and a procedure's value cast to `*void` too, since the IR doesn't tell a procedure value from any other pointer. So is one given inside a struct, a union or a tagged union that C takes by value: its pointer and procedure fields are checked the same way, at any depth (a field of a field, an element of an array field), in a piece's register or in its bytes alike. An integer argument isn't checked, since a count or a size may lie in the range by chance, nor is an integer field, unless a union or a tagged union lays it over a pointer or procedure member, whose offsets are checked whichever member it holds. A Rig procedure that reaches C some other way, stored in memory a pointer argument points to (a `sigaction`'s handler, a library's options) or cast to an integer, isn't seen, and can't run there either: when C calls it, the call of C that is running fails with the same runtime error, at that call, which may be a later one than the call that gave it. C is left where it was, as when a callback leaves it with C's `longjmp`: what it had taken by then, memory or a file, isn't given back, and a lock it holds stays held, so a later call of the same library that waits for that lock waits for ever; nor are a C++ library's destructors run. The compiler goes on, as after any failed run, but doesn't end with C's `exit`: it writes out C's streams, and runs no `atexit` handler and no library's destructor. On Windows, what a library built with another C runtime than `ucrtbase.dll` still has in its buffers then is lost.

A Rig procedure that C calls outside every call the interpreted code makes has no call to fail, and ends the compiler, with status 1, after `rig: error: C called a Rig procedure on another thread, from a signal, or as the compiler ended; a Rig procedure can't be passed to C at compile time, for now`: on a thread C made or on a fiber (Windows), from a signal that comes while Rig code runs or that the system gives another of the compiler's threads (as it gives an alarm, or a signal sent to the whole process), in a handler that runs as the process ends (`atexit`'s), or when the compiler itself writes out C's streams, before a run or as it ends, and a stream's write function is a Rig procedure (`fopencookie`'s on Linux). So does one that C's `exit`, called by the code, calls after it has printed the diagnostics (section 7.8), as a loaded library's destructor or a stream's write function on Linux: the diagnostics come out before the line, and the status is 1, not `exit`'s. What the code printed is kept, but for what is still in a C buffer when an earlier call of C was left as above, which may be lost; what is still in the buffer of a file the code or a library opened is lost, and so are diagnostics not printed yet. So a program whose signal handler is a Rig procedure can't be tested interpreted. C that calls null, or any other address that holds no code, ends the compiler as it ends a program. C that only reads through a Rig procedure's address gets bytes that mean nothing, as in the built program.

**Calling C.** A foreign procedure's C function is found by its C name (the string after `#foreign libc` or `#foreign raylib`, or else the procedure's own name, section 7.6) the first time it is needed: called, its value taken, or written into a global. It is called through a thunk, hand-written assembly for the platform's C calling convention (`src/thunk.cpp`), which passes the arguments and takes the result back as section 10.4 says, variadic calls included. A struct, a union or a tagged union crosses as the compiled program passes it to C (sections 7.6 and 10.4), lowered the same way for the platform the compiler runs on: its pieces are passed as any other scalar argument is, in a register or a stack slot; on Linux one passed in memory is copied onto the stack, in its place among the arguments that go there; and a result comes back in the registers C returns it in, `rax` and `rdx` for its integer pieces and `xmm0` and `xmm1` for its float ones, or, when C returns it in memory, through the pointer the call passes first. On macOS the convention is Apple's for arm64: the pieces go in `x0` to `x7` and `v0` to `v7`, each kind counted on its own, and one the C convention passes as a block, a struct of two to four floats or doubles or of two integer words, goes in registers whole or on the stack whole; a result comes back in `x0` and `x1`, or `v0` to `v3` for a struct of floats or doubles, or, when C returns it in memory, through the pointer the call passes in `x8`. A `libc` procedure's function comes from its platform's bullet of these, and a library's from the last:

- **Windows:** the compiler's own C library first. The compiler is linked with the C runtime statically, so it holds its own copy of the C library, with its own state: `stdout`'s buffer, the heap, `errno`. Each function of C17's `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`, `<ctype.h>`, `<time.h>` and `<locale.h>` (all but `aligned_alloc`, which the Universal C Runtime doesn't have; `printf` and its family included, which the Universal C Runtime has only as inline functions, section 10.6), and the three the runtime's `stdin`, `stdout`, `stderr`, `errno` and `MB_CUR_MAX` call (`__acrt_iob_func`, `_errno`, `___mb_cur_max_func`), is the compiler's own copy. `setlocale` is a copy that also sets `ucrtbase.dll`'s locale (**The C locale**, below). So a `printf` at compile time writes into the buffer the compiler's own output goes through, in order with it, and memory `malloc` gives, `free` takes back. Any other name is looked up in `kernel32.dll` (Windows' own functions, such as `GetCurrentProcessId`), then in `ucrtbase.dll` (the C runtime's extras, such as `_getpid`), whose functions are a second C runtime's and share no state with the compiler's. A time function of a `time_t` is looked up there by the 64-bit name a compiled program's declaration has (section 10.6), `_mkgmtime` as `_mkgmtime64`, as `ucrtbase.dll` exports only that.
- **Linux:** libc, the one the compiler is linked with dynamically, and the dynamic loader it depends on, then libm, which the compiler is linked with too, as a program is linked against section 10.6's `libc.so.6`, the loader and `libm.so.6`, in that order: a function only libm has, such as `sqrt`, is libm's, and one both have is libc's. No other library the compiler has loaded is searched (libstdc++'s functions aren't found, as no program could link them). `atexit`, `at_quick_exit` and `pthread_atfork`, which Rig's runtime defines in each program and `libc.so.6` doesn't export, are the compiler's own copies.
- **macOS:** `libSystem.B.dylib`, which the compiler is linked with, as every program is (section 10.6): the C library and its maths alike, `sqrt` as much as `printf`. No other library the compiler has loaded is searched (libc++'s functions aren't found, as no program could link them). `atexit` and `pthread_atfork` are the compiler's own copies, as on Linux.
- **A library's procedure** (`#foreign raylib`, section 7.6): only its library's dynamic file, none of the above, and only what that file exports itself, not what the libraries it needs do (on macOS a library it re-exports counts as its own, as the linker has it: `Cocoa` has no function itself and gives `AppKit`'s and `Foundation`'s), by the C name as it is (the C runtime's 64-bit names, section 10.6, are the C runtime's alone). On Linux a system library's function that its file doesn't export is then looked for as a `libc` procedure's is, above, in the compiler's own copies, libc, the loader and libm, which every program is linked with after its libraries (section 10.6), so that its linker finds the name there too: since glibc 2.34, `libpthread.so.0`, `libdl.so.2` and `librt.so.1` hold none of their functions, which are `libc.so.6`'s, so `#system_library "pthread"`'s `pthread_self` is libc's. On macOS it is looked for in the compiler's own copies and `libSystem.B.dylib` the same way. The file is found as `rig build` finds the library's files, from the directory the compiler runs in: a `#library`'s `PATH.dll`, `DIR/libBASE.so` or `DIR/libBASE.dylib`, a `#system_library`'s file in Windows' system directory or in the first of glibc's directories that has it. On macOS a `#system_library`'s file is the one its SDK stub, `SDK/usr/lib/libNAME.tbd`, names by its `install-name`, `/usr/lib/libz.1.dylib` for `"z"`, which the system finds in its shared cache though no such file is on disk; `"m"` and `"pthread"` both name `libSystem.B.dylib`. A `#system_framework`'s is the one its own stub names, `/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa` for `"Cocoa"`. The compiler loads it by its absolute path the first time any `#run` needs one of its functions, and keeps it loaded until it exits, so the library's state lasts from one `#run` to the next, as the globals do: on Windows with `LoadLibraryExW` and `LOAD_WITH_ALTERED_SEARCH_PATH`, so the DLLs it needs are looked for beside it first; on Linux and macOS with `dlopen`, `RTLD_NOW | RTLD_LOCAL`, so a symbol it needs that nothing has fails the load, and its names are found only through it. On Linux a system library's `libNAME.so` that is a linker script, as glibc's `libm.so` is, can't be loaded: the highest `libNAME.so.N` beside it is loaded in its place (section 7.6). On Windows a library's C uses its own C runtime, `ucrtbase.dll`'s or the one it was built with, which shares no state with the compiler's own copy: what it prints goes through that runtime's buffer, which the compiler keeps in order with a `#run`'s `printf` when it is `ucrtbase.dll`'s (below), and memory it allocates is freed by the library, not by a `libc` `free`, at compile time. On Linux and macOS it uses the compiler's C library, as the compiled program does. A call that can't be made fails with one of section 7.6's messages: the library has no dynamic file, its file can't be loaded, or the file doesn't export the function. On macOS a stub that names no file fails as `#run can't call 'NAME': LIB's dynamic library SDK/usr/lib/libLIB.tbd names no file to load (it has no install-name)`, and without the SDK a system library's or a framework's call fails as `#run can't call 'NAME': rig needs Apple's Command Line Tools to link on macOS; ...`, as `rig build` says it.

A `libc` procedure is never looked for in a library's file, and no other library the compiler has loaded is searched for one, a library's dynamic file included.

A name found nowhere is the runtime error `'NAME' isn't in the C library at compile time`, NAME being the C name, at the call, or where the procedure's value is taken. When a global holds its value, the run fails before it starts, with no frames.

What C writes at compile time goes to the compiler's own standard output and error. On Windows, a call of any C function that isn't the compiler's own copy (a library's, `kernel32.dll`'s or `ucrtbase.dll`'s, called directly or through its value) is made with the compiler's standard output and error flushed first, and `ucrtbase.dll`'s flushed after, `errno` and the thread's last error left as they were. So what a `#run`'s `printf` writes and what a library writes through `ucrtbase.dll`, as every library built for Rig and raylib does, come out in the order the code wrote them, to a console, a file or a pipe, as in the built program, where both write through `ucrtbase.dll`'s one buffer. A library built with another C runtime, `msvcrt.dll` or its own static copy, keeps its output in its own buffer until it flushes it, as it does in the built program. A library's function that one of the compiler's own copies calls, a comparison given to `qsort` or `bsearch`, is called with nothing flushed: what it writes through `ucrtbase.dll` can come out after what the code prints after the call. On Linux and macOS the compiler and every library share the C library's streams. `exit` really exits the compiler, with its status, after the C runtime flushes its streams: a `#run`'s code that calls it ends the compilation there, the diagnostics found so far printed first (section 7.8). A library's C that calls its C runtime's `exit` does the same. On Linux that `exit` is glibc's, the compiler's own. On Windows it is `ucrtbase.dll`'s, which runs only its own exit handlers, so the compiler adds one there, when it first loads a library or first calls C outside its own copies, whichever comes first, so that a library's `exit` called from a comparison the compiler's own `qsort` calls runs it too: it flushes the compiler's standard output and error, then `ucrtbase.dll`'s, so what the code printed, then what the library wrote, before its `exit` come out first, then does what the compiler's own `exit` does before ending the process, the diagnostics printed and the compiler's streams flushed; then `ucrtbase.dll`'s `exit` ends the process with the library's status. A library built with another C runtime, `msvcrt.dll` or its own static copy, ends the compiler with that runtime's `exit` without printing the diagnostics. When C crashes the compiler, faulting or calling `abort`, the compiler's own C streams are flushed first, so what the code printed before is kept, and the compiler still dies of the crash. On Windows what a library wrote through `ucrtbase.dll` during the call that crashes stays in that runtime's buffer and is lost, as in a built program; what it wrote in earlier calls was flushed after each of them. Some crashes are exceptions, and lose what is still in C's buffers, as with no flush: a C stack overflow on Linux and macOS; on macOS, a library's C whose stack cookie check fails; a fault inside C's own output functions (`printf` given a bad string) when the flush, going back into the same stream, faults again (when it doesn't, the output is kept, the partial line perhaps garbled); a crash on a thread C made, once a call of C was left (**Procedure values** above), but for `stdout`'s on Linux and macOS, kept unless its lock is held; and, on Windows, a fail-fast other than `abort`'s and a C function's given an invalid argument, such as a corrupt heap's. On Windows a library's C whose stack cookie check fails ends the compiler at once, as it ends a program (section 10.6): status `0xC0000409`, and nothing more written. What the code printed before the call is kept, as the compiler's output is flushed before any call of a library's C, but the diagnostics found so far aren't printed. On Linux the check is glibc's `__stack_chk_fail`, which writes `*** stack smashing detected ***` and calls `abort`: a crash as above. On macOS it is libSystem's, which ends the compiler with `SIGABRT` at once: nothing more is written, and what is in C's buffers is lost. A library's thread-local storage works at compile time too: the system gives a DLL it loads its own, on each thread, as glibc does a `.so`'s.

**The C locale.** Interpreted code starts in the `"C"` locale, as a program does, and a locale it sets with `setlocale` lasts from one run to the next, as the globals do (section 7.8), until the interpreter's runs are over: a workspace's `#run`s start in `"C"` again, whatever the build program set (section 7.9), and so does `main` interpreted by `bin/unit-tests --interpret`. Every C function a run calls follows it, as in the built program: on Windows `setlocale` and `localeconv` are the compiler's own copies (above), and `setlocale` sets `ucrtbase.dll`'s locale as well, so the compiler's copies (`strtod`, `printf`, `isalpha`, `mblen`), `ucrtbase.dll`'s functions (`mbrtowc`, `wcstod`) and a library's C that uses `ucrtbase.dll` agree, while a library built with another C runtime (`msvcrt.dll`, or its own static copy) keeps that runtime's locale, as in the built program; `_wsetlocale`, `_configthreadlocale`, `_create_locale` and the functions that take a `_locale_t` are `ucrtbase.dll`'s alone, so a locale `_wsetlocale` sets, or one a library's C sets with its own `setlocale` (the `ucrtbase.dll` one a DLL imports), reaches only `ucrtbase.dll`'s functions and the libraries', not the compiler's copies. On Linux they are all glibc's, and on macOS libSystem's, which the compiler and every library share. The compiler's own work never sees that locale: outside a run, its thread's C functions use a `"C"` locale of their own (`_configthreadlocale` on Windows, `uselocale` on Linux and macOS), so float literals, the floats in messages and in instances' names (section 7.11), and the files the compiler writes are the same whatever a `#run` set. The diagnostics printed when a run's `exit` ends the compilation (section 7.8) are written in that `"C"` too, and a reason the C library gives the compiler during a run (on Linux and macOS, why a library couldn't be loaded) is in the `"C"` locale's words, not translated by the run's. A thread's own locale a run sets itself, with `uselocale`, lasts until the run ends.

**Calling the compiler.** A call of a `#compiler` procedure (section 7.9), but Preload's `__runtime_error`, which is a panic (section 10.5), isn't a call of C, and doesn't go through the thunks: the interpreter hands it to the compiler's own C++ code (`src/compiler_module.cpp`), in the frame of its caller, with the compilation's own record of the workspaces it has made. The arguments and the results are where the IR has them, in the interpreter's memory: each aggregate argument is the address of the caller's copy, and an aggregate result is written through the hidden pointer the caller passes (section 10.4), so the compiler reads and writes Rig's structs and strings there, laid out as section 10.3 says. A failure is a runtime error, as a failing check's is, with the frames of the calls that led there (below), the innermost at the call's name. The compiler finds the procedure by its name, and checks its declaration against what it reads before reading anything: in the IR, as many parameters as it takes, each an address (the hidden result pointer counted), and no other result. A `#compiler` procedure it doesn't do, which a module of the places beside rig could declare, is `the compiler has no procedure 'NAME'`, and one declared otherwise than it does it is `'NAME' isn't declared as the compiler implements it`.

**Failures.** When interpreted code fails a runtime check (section 8.1), calls Preload's `__runtime_error` (section 8.1), runs out of its stack, calls an address of the range that is no procedure's, calls a C function found nowhere or takes its value, hands C a Rig procedure or calls C that calls one, and when a program can't run at all (it has too many procedures, or a global holds a C function found nowhere), the run stops, but the compiler doesn't. The interpreter gives the failure to its caller: the message, without the `PATH:LINE:COL: runtime error: ` that a compiled program writes before it (`index 10 is out of bounds (count 10)`; for `__runtime_error`, its text from `message_start` on, all of it when `message_start` is outside it, without its final line feed), and the chain of calls that led there, innermost first. Each frame is a procedure of the source and a position:

- When a runtime check fails, the innermost frame's position is the failing check's, the one section 8.1's message names.
- When a call of `__runtime_error` stops the run, the innermost frame is the procedure that made the call, at the call's name: for Basic's `assert`, `Basic::assert` itself, the place its own message names being its caller's.
- When a call fails (one of C, or one through an address of the range that is no procedure's) or a C function's value can't be taken, the innermost frame's position is the first token of the statement it is in.
- A call whose frame doesn't fit on the stack fails that way too, so in a recursion that never ends the innermost frame is the last caller's, at the statement of the call that didn't fit.
- When the call that fails is the one a failing bounds check makes of the compiler's own procedure, the position is the check's `[` instead.
- Every other frame's position is the call it was waiting on, at its statement's first token, where the line table puts it (section 10.7).

The procedures the compiler adds (section 10.5) are left out. A run that fails before its first frame is pushed has no frames: one of a program that can't run at all, one of a foreign procedure itself, which has no Rig frame, or one whose first procedure's frame is larger than the stack. The frames are given as text for the interpreter's caller to report, one per line, indented by four spaces, `in NAME (PATH:LINE:COL)`, NAME a module's procedure's name after its module's and `::`, as cdb names it (section 10.7), `in Basic::assert (assert.rig:66:5)`, the program's and Preload's their names alone, and an instance of a generic procedure's name for one of its frames, `in max(T = int) (tables.rig:3:5)` (section 7.11), and an operator's for one of its own, its instances' each by theirs, `in operator/(Money, int) (money.rig:3:62)` (section 7.13), their types written as the debugger names them (section 10.7), `in framed::show(T = hidden_b::Hidden) (...)` and `in framed::operator/(framed::Vec, int) (...)`:

```text
    in make_table (tables.rig:40:17)
    in main (tables.rig:52:5)
```

A failing `#run` writes them after its message (section 7.8), the outermost frame being the `#run`'s own procedure, `in #run (PATH:LINE:COL)`, and, for a `#run` in an instance's body, the instance's chain after them, `    in 'limit' with T = Big, called at PATH:LINE:COL` (section 7.11), which is the checker's, not a frame. A `#modify` block that fails while it runs writes them the same way (section 7.12), its outermost frame its own, `in #modify (PATH:LINE:COL)`, at the place in its block where it failed or made the call that did, then the checker's line of the instance its bindings would have made, `    in 'bad' with T = int, called at PATH:LINE:COL`, and that use's chain. The test mode that runs a program interpreted, `bin/unit-tests --interpret` (`CONTRIBUTING.md`), writes only the innermost frame's position before the message (the file alone when there is no frame), as a compiled program does: `tables.rig:40:17: runtime error: index 10 is out of bounds (count 10)`. A call of `__runtime_error` it writes as the compiled program does too, its `text` as given, so a failed `assert` names its caller's place interpreted as compiled. Its command line is `bin/unit-tests --interpret FILE.rig [--no-bounds-checks] [--c-library PATH]... [-- ARGS...]`. Each `--c-library` names a dynamic library (a `.dll` on Windows, a `.so` on Linux, by its path, or a bare name the system searches for), loaded before `FILE` is read, whose functions a `libc` procedure the C library doesn't have is then found in, in the order given: the test suite builds a test's own C into one for its interpreted run, as it links that C into the compiled program with `rig build --link`. One that can't be loaded is `unit-tests: error: cannot load 'PATH': MESSAGE`, status 1, with the system's reason. The test mode is no part of rig: a `#run` of `rig build` finds only the functions above. It calls `main` with `argc` and `argv` as a compiled program's start-up would (section 10.4): `argv[0]` is FILE as given, then each word after the `--`, as it is, a `--` or `--no-bounds-checks` there included, since the `--` ends the test mode's own words (so a word after it is never FILE: `--interpret greet.rig -- x.rig` runs greet.rig with `x.rig` as its argument, and `--interpret -- x.rig`, with no FILE, prints the usage), each a copy ended by a zero, as rig reads its own command line: in UTF-8 on Windows, and on Linux as the system's bytes, no encoding assumed. `__save_command_line` saves that `argv` as given (section 10.5), as it does a compiled program's, so given the same words, the program gets the arguments after its name that it would compiled. On Windows the test mode, as rig does, takes its words from the C runtime's wide arguments, split from the command line by the rules that split a compiled program's (section 10.6), so the same command line, a `""` inside quotes included, gives the program the same words interpreted as compiled. It refuses a build program (section 7.9), which has no `main` to run, once it has checked with no errors and before its top-level `#run`s: `unit-tests: error: a build program can't be interpreted`, status 1. A Preload that can't be found or read (section 2.14) it says as rig does, after `unit-tests: error: `, status 1, before anything is checked.

**No step limit.** The interpreter counts no steps: an endless loop runs until the compiler is stopped (Ctrl-C), as the compiled program would. An editor checking as one types may stop it (section 7.8).

### 10.9 Libraries: rig.lock, the cache and the checksum

A project's **libraries**, the modules it uses that are neither its own nor rig's, are named in its `rig.lock` (section 10.1), each pinned to the checksum of its files. Their trees are kept in a cache that every project of the user's shares, one directory per checksum, and an `#import` of one finds it there, after the project's `modules` and before rig's own modules (section 2.14). A build only reads them: it never fetches a library, never opens a connection, and never depends on anything in the cache but the trees its lock names.

**The dependency lines.** After the format line and the optional `module` line (section 10.1), every line that isn't blank or a comment is a dependency's: the name `#import` gives the library, the URL it is fetched from, for a repository on a Gitea or Forgejo server `gitea` (below), its tag, and the checksum of its files, then, for a library that another one needs rather than the project itself, `via` and the names of those that need it. A lock as `rig get` writes it, its columns aligned (the checksums shortened here):

```text
# rig.lock: written by rig get; commit it
rig.lock 1
module chess
json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-9f2c...
utf8  https://github.com/someone/rig-utf8     v1.2.0  sha256-41ab...  via json
```

The whole file, a byte at a time, in the notation of Appendix A:

```ebnf
lock_file       = [ bom ] { skipped_line } format_line { skipped_line } [ module_line ]
                  { skipped_line | dependency_line } .
skipped_line    = [ blank ] [ "#" { any byte but a line feed } ] line_end .
format_line     = [ blank ] "rig.lock" blank "1" [ blank ] line_end .
module_line     = [ blank ] "module" blank module_name [ blank ] line_end .
dependency_line = [ blank ] module_name blank url [ blank "gitea" ] blank tag blank checksum
                  [ blank "via" blank module_name { "," module_name } ] [ blank ] line_end .
module_name     = ascii_letter { ascii_letter | digit | "_" } .   (not program; section 2.14; digit is A.1's)
ascii_letter    = "A" … "Z" | "a" … "z" .
url             = ( "https://" | "file://" ) { word_byte } .
tag             = word_byte { word_byte } .                       (a tag's name, below)
checksum        = "sha256-" lower_hex { lower_hex } .             (64 lower_hex)
lower_hex       = digit | "a" … "f" .
word_byte       = any byte but a space, a tab, a carriage return and a line feed .
blank           = blank_byte { blank_byte } .
blank_byte      = a space | a tab | a carriage return .            (a carriage return between words is a blank)
line_end        = [ a carriage return ] a line feed | the end of the file .
bom             = the bytes EF BB BF .
```

Here `"x"` is the bytes of the text `x`, as Appendix A's `"x"` is a token; the bytes that are no text, a tab, a carriage return and a line feed, are named in words. A tag may be named `gitea`, so a line's words are read so: it has the `gitea` marker when it has five words or more, its third is `gitea` and its fifth is a checksum; otherwise its third word is its tag. `x https://h/o/r gitea v1 sha256-…` is marked, its tag `v1`, while `x https://h/o/r gitea sha256-…` is the tag `gitea`.

- **The name** is a module's name (section 2.14), the one `#import` gives the library. It isn't `Preload`, which is always rig's, `'Preload' is always rig's, so no dependency can be named so`, nor the project's own module's, which the lookup finds first, `'shapes' is the project's own module, so no dependency can be named so`. A direct dependency named as one of rig's, `Basic` say, takes the place of rig's for the whole project, its libraries too, while a line with `via` named so takes it for the libraries whose own locks name it alone, and a project's `modules/Basic` takes it for the program's side alone (section 2.14). It may be `module`: its line has a dependency's words, not a module line's two, and a URL second, so it is read as a dependency's, right after the format line too (section 10.1).
- **The URL** starts with `https://` or `file://`, and is otherwise kept as written: it is judged when the library is fetched, never by a build, which doesn't use it. Anything else is `'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs`. It is UTF-8, as the tag is: either that isn't is `the line's URL isn't UTF-8` or `the line's tag isn't UTF-8`, not shown, as it can't be shown as it is.
- **`gitea`** after the URL marks a repository on a Gitea or Forgejo server that isn't one of the hosts rig knows (**Hosts**, below), as `rig get --gitea` writes it. Which hosts rig knows is judged when the library is fetched, not by a build. A directory has no server: the marker after a `file://` URL is `'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one`.
- **The tag** is a tag's name, by git's rules for the name of a ref: it isn't empty; it holds no `..`, no control character or space, and none of `~ ^ : ? * [ \`; it holds no `@{`, and isn't `@` alone; it has no `/` first or last, and no `//`; it doesn't end in `.`; and no part of it between `/`s starts with `.` or ends in `.lock`. It may hold `/`, as `release/1.0` does. Anything else is `'a..b' isn't a tag's name`.
- **The checksum** is `sha256-` and 64 lowercase hex digits: the checksum of the library's files, and the name of its tree's directory in the cache. Anything else is `'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits`.
- **`via`** is followed by the names of the libraries that need this one, each a module's name, joined by commas with no space: one that isn't is `'x-y' isn't a module's name`, and an empty one, a comma first, last or doubled, `via's list 'a,,b' has an empty name; its names are joined by ','`. The names are the project's direct dependencies, the lines without `via`, whose own locks reach this library (**Dependencies of dependencies**, below), sorted by their bytes. `rig get` and `rig remove` write them, rebuilding every `via` each time they write the lock, so a `via` edited or merged by hand is put right then. A build reads them: a line with `via` may be imported only by the libraries whose own locks name it, without `via` there, never by the program, to which it's invisible: the program's `#import "utf8"` finds its own `modules/utf8`, or rig's, as with no such line, and only when there's none is it `'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly` (section 2.14, Who may import a library).
- A line of any other shape, with too few words or too many, a fifth that isn't `via`, or `via` with nothing after it, is `expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…'`.
- A name is in the lock once. A second line of it, as a merge of two branches that each added it may leave, is `'json' is in rig.lock twice; it's first at line 3`, at the second. Nor may two names differ in their letters' case alone, on any system: `rig vendor` would copy both into one directory of `modules` on Windows, whose names' case doesn't count, so a lock with `lib` and `LIB` is `'LIB' differs from 'lib', at line 3, only in case; names in a lock must differ in more, as Windows holds modules/LIB and modules/lib as one`, at the second, on Linux too, and reads the same everywhere.
- A library has one name in a project, as two would compile it twice, with two copies of its types that don't match. A line whose URL and tag are another's, written alike, is `'j2' is file://vendor/rig-json at v0.1.0, which is 'json' at line 3; a library has one name in a project`, and one whose checksum is another's, the same files, `'j2' has the files of 'json', at line 3, its checksum the same; a library has one name in a project`, each at the second line.
- The lines may come in any order. `rig get` writes them sorted by name, but a lock edited by hand or merged needn't be, and is read as it is.

Each mistake is said as section 10.1 says a lock's, `rig: error: LOCK:LINE: MESSAGE`, alone, before anything is checked, with status 1, whether the program imports the library or not.

**The cache** is the first of these directories that can be had:

- `RIG_CACHE`, when it is set and not empty, which must be an absolute path: a relative one would be another cache in each directory `rig` runs in, so it is refused, `RIG_CACHE must be an absolute path, as in C:\rig-cache` on Windows and `RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache` on Linux, by `rig fetch` and `rig get` as `rig: error: ...`, and by a build at an `#import` of a library the lock names, `'json' (v0.1.0) is in rig.lock, but RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache`;
- on Windows, `%LOCALAPPDATA%\rig\cache`, when `LOCALAPPDATA` is an absolute path;
- on Linux, `$XDG_CACHE_HOME/rig`, when `XDG_CACHE_HOME` is an absolute path (the XDG Base Directory specification says a relative one is to be ignored), else `$HOME/.cache/rig`, when `HOME` is one.

With none of them there's no cache, `there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` on Windows and `there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set` on Linux, which a build says only at an `#import` of a library the lock names (section 2.14), and `rig fetch` and `rig get` say as `rig: error: ...` (below). The cache is looked for once a build, and only when the lock has dependency lines; a build program's workspaces use their build program's (section 7.9). Each library's tree is a directory named by its checksum, `CACHE/sha256-HEX/`, holding the files of the library's archive without its top directory, with `module.rig` at its top.

A tree is put in the cache by the commands that fetch libraries, never by a build, and whole or not at all. When `CACHE/sha256-HEX` is a directory already, nothing is done; anything else at that name makes the install fail, as the rename never replaces it: a link, put there by hand, is `'PATH' in the cache is a link`, never followed, and a file `'PATH' in the cache isn't a directory`. Otherwise the cache directory is made, with its parents, and the files are written into a temporary directory of their own beside the trees, `CACHE/sha256-HEX.partial-HOST-PID-N/` (the machine's name, as the system gives it, cut to 63 bytes of ASCII letters in lower case, digits, `-` and `.`, any other byte made `_`; the process's id; and a number the process counts up so that its own temporary directories never share a name; one whose name is taken already is passed over), with the directories they need. Its name is longer than the tree's, so a path in the tree too long for the system fails while it is written or hashed back, never once the tree is installed; on Windows a path isn't held to 260 characters, and rig reaches one as long as Windows allows, 32,767 characters. A path below an archive's top directory is at most 3072 bytes (section 9.4), on every system, so that with the temporary directory's name, at most about 190 bytes, it is within Linux's `PATH_MAX`, 4096 bytes, whenever the cache's own path is under about 800: a tree that installs on one system installs on the other. That directory is then hashed again, from the disk, so whatever the file system did to the files' names or bytes is caught; only when its checksum is the one asked for is it renamed to `sha256-HEX`, in one step. So a build, or another `rig` fetching the same library, sees a tree whole or not at all, never half written. When another `rig` installed the same tree meanwhile, the rename finds it there, which is as good as this one's: the temporary directory is removed, and the tree counts as installed. On Windows, the rename is tried again for up to 2 seconds while another program, an antivirus or the search indexer, holds a file inside. Anything that fails removes the temporary directory and stores nothing: `cannot write 'PATH': MESSAGE`, with the system's reason, `what was written has the checksum sha256-…, not sha256-…`, or one of the reasons its files can't be hashed back, below. A tree in the cache holds only files and directories, as an archive does; when its files are hashed, a link found in it, put there by hand, is refused, `'PATH' in the cache is a link`, never followed, as is anything else that is neither, a pipe or a device, `'PATH' in the cache isn't a file or a directory`; what can't be read is `cannot read 'PATH': MESSAGE`. A `sha256-HEX.partial-*` directory is never read. One left by a `rig` that was killed is removed by a later one that installs a tree in the cache, once it is an hour old by its own modification time (an install takes seconds) and, when its name is this machine's, no process with its id is running: it is first renamed to a temporary name of that `rig`'s own, so of two removing it at once one does, and only then removed. The processes of another machine sharing the cache, on a network file system, can't be seen, nor can those of another PID namespace, a container sharing the cache and the machine's name, so their temporary directories are removed by their age alone: one whose install has taken more than an hour loses its temporary directory, fails as when a write fails, and stores nothing; it can be run again. Rig removes nothing else from the cache, and leaves its files writable.

**Offline builds.** `rig build` and `rig check` read only the program's source, the project's `modules`, its `rig.lock`, the trees its lock names in the cache, rig's own modules beside it (Preload among them), the `--link` files a build is given, and the files of the libraries `#library` and `#system_library` declare (section 7.6): `rig build` reads the program's libraries' files, and a `#run` that calls into a library loads its dynamic file, in `rig check` too. A tree is trusted by its directory's name: a build hashes nothing, so a file changed by hand in the cache changes what builds. A library whose tree isn't in the cache is an error at the `#import` that names it, which says to run `rig fetch`; the build fetches nothing, and opens no network connection, whatever URLs the lock names. A program of a project whose lock has dependencies, but which imports none of them, builds with nothing in the cache, and with no cache at all.

```rig file=rig.lock
rig.lock 1
json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f
```

```rig error
#import "json";

main :: () {}
```

```text
example.rig:1:9: error: 'json' (v0.1.0) isn't in the cache; run rig fetch
    #import "json";
            ^
```

**The checksum** of a library is that of its tree's files: `sha256-` and the SHA-256, in 64 lowercase hex digits, of one line for each regular file, its own bytes' SHA-256 in lowercase hex, two spaces, its path from the tree's top with `/` between its names, and a line feed, the lines sorted by their paths' bytes. Only the files' paths and bytes count: not their order in the archive, their modes or their times, nor the directories, so an empty directory counts for nothing, while an empty file counts. The lines are what `sha256sum` prints for the sorted files, so anyone can check a tree, a cache's or a checkout's, with the tools a Linux system has:

```text
cd TREE && find . -type f -printf '%P\n' | LC_ALL=C sort | xargs -r -d '\n' sha256sum -- | sha256sum
```

(`-r` runs nothing for an empty tree, and `--` keeps a path starting with `-` from being taken for an option.) It is Go's `h1` tree hash (`dirhash.Hash1`), written in hex rather than in base64.

**The archive** a library comes in is a `.tar.gz`, as a host serves a tag's (`git archive`'s): gzip (RFC 1952), its members one after another, each one's CRC-32 and size checked, around tar, POSIX ustar with pax extended headers, or GNU tar's. Rig reads them itself. All of an archive's files are in one top directory, whatever its name (`rig-json-v0.1.0/`, or `./` from `tar -C DIR .`), which is removed, its name never checked, since it isn't written: the tree is what that directory holds. Nothing of an archive is written before all of it has been read and checked, and one is refused when:

- an entry is neither a file nor a directory: `'rig-json-v1/link.rig' is a symbolic link; rig unpacks only files and directories`, and likewise `is a hard link`, `is a device` and `is a pipe`, or `is an entry of type 'S'` for a type tar has no name for here;
- a path is absolute, `'/etc/x' is an absolute path`, or has a `..` anywhere, `'t/../x.rig' reaches outside the archive with '..'`;
- a file isn't in the top directory, or there are two: `'README.md' is outside the archive's top directory; rig takes archives whose files are all in one directory, as a tag's archive is`, and `'t/a.rig' and 'u/b.rig' are in two top directories; rig takes archives whose files are all in one directory, as a tag's archive is`;
- a path is there twice, `'t/a.rig' is in the archive twice`, or is both a file and a directory, `'t/a' is both a file and a directory`;
- a name is one Windows can't hold, refused on every system, so that a library that unpacks on one unpacks on the others the same: a backslash, which Windows takes for a separator, `'t/a\b.rig' holds a backslash, which Windows takes for a separator`; or a control character, one of `: * ? " < > |`, a name ending in `.` or a space, or a device's name, `CON`, `PRN`, `AUX`, `NUL`, `COM1` to `COM9`, `LPT1` to `LPT9` (and `COM` and `LPT` with a superscript 1, 2 or 3), `CONIN$` or `CONOUT$`, in any case and with any extension, `'t/CON.rig' has a name Windows can't hold`;
- a name has the form of a Windows short name (8.3), at most 8 characters ending in `~` and digits, then an extension of at most 3, which Windows may take for another file's (`LONGFI~1.RIG` for `longfilename.rig`): `'t/LONGFI~1.RIG' has the form of a Windows short name (8.3), which can name another file`;
- two paths differ only in case: in the case of any letters, by Unicode's simple case folding (`É` and `é`, `Σ`, `σ` and `ς`, `K` and the Kelvin sign), with the dotless `ı` taken for `i`, as both are `I` in upper case: `'t/A.rig' and 't/a.rig' differ only in case`. That is more pairs than Windows takes for one, since NTFS keeps `σ` and `ς`, `K` and the Kelvin sign, and `ı` and `i` apart; but every pair it does take for one is among them, and refusing the others too, on every system, keeps the archives that unpack the same everywhere, on any file system that ignores case;
- a name isn't UTF-8, `'t/\xff.rig' isn't UTF-8`, a name between `/`s is longer than 255 bytes, a path below the top directory is longer than 3072, or a whole path longer than 4096 (section 9.4);
- the archive isn't gzip or isn't tar, is damaged or cut short, or unpacks to more than 1 GiB (section 9.4), or an entry gives its size in GNU's base-256, past the 8 GiB an octal size holds, or in a pax record past 2^62 bytes: `it isn't gzip-compressed`, `it's cut short`, `its compressed data is damaged: WHY` (WHY deflate's fault, as `a back-reference reaches before the start`), `its CRC-32 doesn't match what it unpacks to`, `the size it records doesn't match what it unpacks to`, `it's compressed with method 9, and rig reads only deflate, method 8`, `its header sets a flag gzip reserves`, `its header's CRC-16 doesn't match the header`, `it has bytes after its compressed data that aren't gzip`, `it unpacks to more than 1 GiB, which rig doesn't unpack`, `it isn't a tar archive`, `it has a block that isn't a tar header after 't/a.rig'`, `the header of 't/a.rig' has a wrong checksum`, `the header of 't/a.rig' has a size that isn't an octal number`, `the pax header 'NAME' is malformed` (NAME the pax header's own), `it's cut short, in 't/a.rig'`, `'t/a.rig' is larger than rig unpacks`.

Each is said after the archive's path: `rig: error: /srv/mirror/rig-json/v1.tar.gz: 'rig-json-v1/link.rig' is a symbolic link; rig unpacks only files and directories`. A name is shown as the archive has it, a control character in it written as an escape (`\n`, `\t`, `\x01`), and so is a byte that isn't UTF-8 (`\xff`).

**`file://` URLs** name a directory on the disk holding a library's archives, one for each tag, `DIR/TAG.tar.gz`, so the archive of a tag holding `/` (`release/1.0`) is in a subdirectory: a mirror, or the archives a project keeps beside its lock. The directory is written after `file://`, with `/` between its names (on Windows `\` too), and `%` and two hex digits for a byte, so that a lock line's word can name one holding a space (`%20`) or a `%` (`%25`); other bytes outside ASCII are written as they are. A relative directory in the project's lock is relative to the project's, so the archives a project keeps work in every checkout of it: `file://vendor/rig-json`; one in a library's own `rig.lock` is relative to that library's directory (**Dependencies of dependencies**, below). An absolute one is as written: `file:///srv/mirror/rig-json`, and on Windows `file://C:/mirror/rig-json` or `file:///C:/mirror/rig-json`. On Windows the directory must be a drive's or the project's: one that starts with two separators, a share on a server reached over the network (where Windows may send the user's credentials to whoever answers) or a device's path (`\\.\pipe\x`, `\\?\C:\x`), is refused, so that a lock someone commits can't make `rig fetch` reach out: `'file:////server/share/rig-json' names a network share or a device; rig reads file:// archives only from local directories`. On Linux two separators are one, `/`. A `%` not followed by two hex digits is `'file://x%2' has a bad escape`, a zero byte, which no path can hold, `'file://x%00' holds a zero byte, which no path can`, and nothing after `file://` is `'file://' names no directory`, as is a directory of separators alone, the root, `'file:///' names no directory`, each after the library's name and tag: `rig: error: 'json' (v0.1.0): 'file://x%2' has a bad escape`.

**Hosts.** An `https://` URL names a repository on a host, and the library is the archive of its tag that the host serves. The URL is `https://`, in lower case, as a lock line's URL starts (above), then a host of ASCII letters, digits, `-` and `.` (a name, or an IPv4 address), an optional port from 1 to 65535, and the repository's path. It has no user name, as rig fetches only public repositories, `'https://me@github.com/o/rig-x' holds a user name; rig fetches only public repositories`, and no query or fragment, `'https://github.com/o/rig-x?a=1' has a query or a fragment; a repository's URL has neither`; a port that isn't one is `'https://h:0/o/r' has a port that isn't 1 to 65535`, an IPv6 address `'https://[::1]/o/r' has an IPv6 address for its host; rig takes a host's name or an IPv4 address`, another host `'https://hé.org/o/r' has a host that isn't ASCII letters, digits, '-' and '.'`, and no host at all `'https:///o/r' names no host`. In these messages, and in those about a URL's host and path below, each control character of the URL is shown as `%` and two hex digits, so the message stays one line. Its **lock form**, the one `rig get` writes on a new line, has the host in lower case, no `:443`, each byte of its path that a URL's path can't hold as it is (outside RFC 3986's `pchar`, `/` and `%`), and each `%` not followed by two hex digits, written `%` and two hex digits, and no `/` or `.git` after it, however many there are: `https://GitHub.com/o/rig-json.git/` and `https://github.com/o/rig-json/.git` are `https://github.com/o/rig-json`, and `https://git.example.org/me/ção` is `https://git.example.org/me/%C3%A7%C3%A3o`. Two URLs are one repository when their lock forms are one, so a line written by hand with a `.git` is the library `rig get` is given without it. Rig knows four hosts, by their exact names (`www.github.com` is none of them), and where each serves a tag's archive:

| Host | The repository's path | The archive of TAG |
|---|---|---|
| `github.com` | `OWNER/REPO` | `https://github.com/OWNER/REPO/archive/refs/tags/TAG.tar.gz` |
| `gitlab.com` | `GROUP/PROJECT`, its groups nesting: `GROUP/SUBGROUP/PROJECT` | `https://gitlab.com/GROUP/PROJECT/-/archive/TAG/PROJECT-TAG.tar.gz` |
| `codeberg.org`, `gitea.com` | `OWNER/REPO` | `https://HOST/OWNER/REPO/archive/TAG.tar.gz` |

Any other host is taken only as a **Gitea or Forgejo** server, whose archives are where Codeberg's and gitea.com's are, and only when the library's line says so, with `gitea` after its URL: `rig get --gitea https://git.example.org:3000/me/rig-x@v1` writes `x  https://git.example.org:3000/me/rig-x  gitea  v1  sha256-…`, whose archive is `https://git.example.org:3000/me/rig-x/archive/v1.tar.gz`. A line `rig get --gitea` wrote is updated by `rig get` without it, the marker kept, and a line without the marker gets it from `rig get --gitea` of the same tag, printing `x v1 is marked gitea now`. A marked line of a host rig knows, which only a hand edit writes, isn't taken for `--gitea`: `rig get` writes it without the marker, at the same tag printing `x v1 is no longer marked gitea`. The tag keeps its `/`s in the archive's path (`release/1.0`), but has a `-` for each in GitLab's file name, `PROJECT-release-1.0.tar.gz`, as GitLab serves the archive under any file name, and each byte of it that a URL's path can't hold as it is (outside RFC 3986's `pchar`) is written `%` and two hex digits: the tag `v1#2` is `v1%232` in the URL.

These are refused before anything is fetched. `rig get` says them on their own, as the library's name may not be known yet, and `rig fetch` after the library's name and tag, `rig: error: 'x' (v1): ...`, in a lock line's words where they differ:

- a host rig doesn't know, with no marker: from `rig get`, `'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); for a Gitea or Forgejo server, write rig get --gitea https://git.example.org/me/rig-x@v1`, the command with ` as NAME` after it when `rig get` was given one that is a module's name and not `Preload`, and from a lock line, `'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); a Gitea or Forgejo server's line in rig.lock has gitea after its URL, as rig get --gitea writes it`;
- a host rig knows, marked, so that a lock spells each library one way: `'codeberg.org' is a host rig knows; leave out --gitea`, and from a lock line `'codeberg.org' is a host rig knows, so its line in rig.lock takes no gitea`;
- a path that isn't a repository's on its host, GitHub's or a Gitea server's not two parts, GitLab's fewer than two, or with a part that is `-` (which starts GitLab's own pages), empty, or `.` or `..` (which a server takes out, so that `https://gitlab.com/a/../b/c` would be a second URL of `https://gitlab.com/b/c`): `'https://github.com/me' isn't a repository on github.com; write https://github.com/OWNER/REPO`, `write https://gitlab.com/GROUP/PROJECT` on GitLab, and `write https://HOST/OWNER/REPO` on the others, HOST with its port;
- `--gitea` with a `file://` URL: `--gitea marks a Gitea or Forgejo server's https:// URL, not a file:// one`.

**The network.** Only `rig get` and `rig fetch` open network connections: `rig build`, `rig check` and every other command never do (**Offline builds**, above), and a connection asked for anywhere else is a bug in rig, which stops it. They fetch over HTTPS alone, an archive's URL (**Hosts**, above) with one HTTP/1.1 `GET`, which sends `Host`, `User-Agent: rig/VERSION`, `Accept: */*`, `Accept-Encoding: identity`, so that the archive comes as it is, and `Connection: close`, and no cookie, `Referer` or credentials. A redirect, `301`, `302`, `303`, `307` or `308`, is followed to its `Location`, resolved against the URL that answered by RFC 3986 (a path alone, `/gitea/runner/archive/v1.tar.gz`, is on the same host), with nothing of the answer carried into the next request; GitHub serves its archives from `codeload.github.com`, and a renamed repository adds a redirect to its new name. At most 5 are followed, each to `https://`: a sixth is `more than 5 redirects`, one to another scheme `a redirect to 'http://h/p', which isn't https://`, since a downgrade to plain HTTP would let anyone on the way change the archive, and one with no `Location` `a redirect (HTTP 302) with no Location`. Only a `200` answer is the archive, held in memory, at most 1 GiB (section 9.4), and read as **The archive** (above) says; one encoded by the server, with a `Content-Encoding` but `identity`, is `codeberg.org sent it encoded as 'br', which rig doesn't read`. Nothing is tried again: a failure is said, and running the command again is the retry. A failure is one of four kinds, said after the URL that was fetched:

- no connection: `github.com's name wasn't found`, `github.com refused the connection`, `github.com didn't answer in 30 seconds`, `github.com stopped sending for 60 seconds`, `the connection to github.com was lost`, or `there's no network route to github.com`;
- a TLS failure, `a TLS failure: ...`: the host's certificate isn't one rig trusts for it, `a TLS failure: github.com's certificate isn't signed by an authority this system trusts`, `a TLS failure: github.com's certificate is for another name` or `a TLS failure: github.com's certificate has expired or isn't valid yet`; there are no CA certificates to check it with, or, on Linux, rig's cryptography can't start (**The hosts' HTTPS**, below); or the handshake fails otherwise, as when the server sends a TLS alert, or answers in plain HTTP, `a TLS failure: the handshake with github.com failed`;
- an HTTP status, said without the server's own reason phrase (but for a `404` or a `410`, which **Fetching**, below, says as a missing tag): `HTTP 403 (forbidden); the host may be limiting how often it's asked, so try again later`; `HTTP 429 (too many requests); try again later`, with ` in 60 seconds` after it when the answer's `Retry-After` gives a number of seconds of at most 9 digits (` in 1 second` for one); `HTTP 503 (service unavailable); the host failed, so try again later`, the phrase that of `500` (internal server error), `502` (bad gateway), `503` or `504` (gateway timeout), and none for another `5xx`, `HTTP 599; the host failed, so try again later`; and any other status alone, `HTTP 401`;
- an answer rig doesn't follow or read: the redirects and the encoded answer above, `the answer was cut short`, `it's larger than 1 GiB, which rig doesn't fetch`, or `github.com's answer isn't HTTP rig reads: WHY`. An answer rig reads itself, on Linux (on Windows WinHTTP reads it, below, its headers held to the same 64 KiB), is HTTP/1.1, read to the end its framing gives, below, without waiting for the server to close the connection, or else to the connection's close: a status line `HTTP/1.x NNN`, `NNN` from 100 to 599 (else `its status line is 'ICY 200 OK'`), then headers, their names in any case, a bare line feed ending a line as `\r\n` does, at most 64 KiB of them with the status lines (`its headers are longer than 64 KiB`), and none folded onto a second line (`it folds a header onto a second line`). A `1xx` answer before the answer is skipped. The body is chunked when `Transfer-Encoding` says so, the only coding rig reads (`its Transfer-Encoding is 'gzip, chunked', and rig reads only chunked`), which wins over a `Content-Length`; else it's `Content-Length`'s bytes, two different ones refused (`it has two Content-Lengths, 5 and 6`); else it runs to the close, where a cut is the archive's own CRC-32 and size to find. A `204` or a `304` ends at its headers. Fewer bytes than the framing says, a chunk past the data or no last chunk, is `the answer was cut short`; a chunk whose size takes the body past 1 GiB is `it's larger than 1 GiB, which rig doesn't fetch` as soon as its size is read. A server's bytes in these messages, a redirect's `Location` among them, are shown with each control byte and each byte outside ASCII as `%` and two hex digits, at most 100 of them, then `...` when there are more.

**The hosts' HTTPS.** Both hosts speak TLS 1.2 or 1.3, and take a server's certificate only when it is signed by an authority the system trusts, is valid now, and is for the host's name, which is sent to the server too (SNI); no certificate's revocation is checked.

- **On Windows,** rig fetches through WinHTTP, Windows' own HTTP client, which takes the system's proxy settings, as the user's other programs do, and checks the certificate against Windows' certificate store, with Windows' TLS. A connection that WinHTTP finds reset in the handshake is `the connection to github.com was lost`, as WinHTTP tells it from no other. Once connected, a server that stops answering, in the TLS handshake as in the answer, is `github.com stopped sending for 60 seconds`, as on Linux; and an answer WinHTTP can't read before its body, as a status line that isn't HTTP's, is `github.com's answer isn't HTTP rig reads: WinHTTP couldn't read it`, and in its body, as a chunked body that stops before its last chunk, `the answer was cut short`.
- **On Linux,** rig speaks TLS itself, with mbedTLS 4.1.2 LTS and its TF-PSA-Crypto 1.1.2, compiled into it, over the system's sockets. It uses no proxy: it connects to the host itself. Finding the host's name takes as long as the system's resolver takes. The authorities it trusts are the system's: those of the file `SSL_CERT_FILE` names, alone, when it is set and not empty; else those of the first of `/etc/ssl/certs/ca-certificates.crt`, `/etc/pki/tls/certs/ca-bundle.crt`, `/etc/ssl/ca-bundle.pem`, `/etc/pki/tls/cacert.pem`, `/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem` and `/etc/ssl/cert.pem` (where the common distributions keep them) that holds a certificate rig can read, and else those of the files of the directory `/etc/ssl/certs`. They're read for each request, once it has connected (a fetch that follows a redirect reads them again), so a fetch that can't connect never depends on them. When none holds one, the fetch is `a TLS failure: there are no CA certificates to check github.com's with; rig looked in /etc/ssl/certs/ca-certificates.crt, ... and /etc/ssl/certs (install ca-certificates, or set SSL_CERT_FILE)`, all seven named, or, with `SSL_CERT_FILE` set, `a TLS failure: SSL_CERT_FILE names '/x.pem', which holds no certificate rig can read`. Should mbedTLS's cryptography fail to start, before the first handshake, the fetch is `a TLS failure: rig's cryptography couldn't start (PSA error -N)`, `-N` the number of PSA's error (`-134`, say).
- **On macOS,** rig speaks TLS as on Linux, with the same mbedTLS, its failures said the same way. Its certificate authorities are those of the file `SSL_CERT_FILE` names when it's set, else those of `/etc/ssl/cert.pem`, the file macOS keeps from its keychain's root certificates; when that holds none, the fetch is `a TLS failure: there are no CA certificates to check github.com's with; rig looked in /etc/ssl/cert.pem (set SSL_CERT_FILE)`.

**Fetching.** `rig fetch` (section 10.1) puts the trees the lock names in the cache. For each dependency line whose tree isn't there, it reads the line's archive and checks it (above), works out the checksum of its files, and compares it with the line's. When they differ nothing is stored: `rig: error: 'json' (v0.1.0) from file://vendor/rig-json has the checksum sha256-…, but rig.lock says sha256-…; nothing was stored`. Otherwise the tree is installed (above). An archive that can't be read is `rig: error: 'json' (v9): cannot read 'PATH': MESSAGE`, with the system's reason, and a tree that can't be installed `rig: error: 'json' (v0.1.0): REASON`, with one of the reasons above. An `https://` URL's host and path are checked first (**Hosts**, above), and then the archive its host serves for the tag is fetched (**The network**, above): for `json https://github.com/WoozChucky/rig-json v0.1.0 …`, `https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz`. A fetch that fails is said after the archive's URL, `rig: error: 'json' (v0.1.0): cannot fetch https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: github.com refused the connection`, with one of the reasons of **The network**, but for a `404` or a `410`, which a host answers alike for a tag it hasn't and for a repository that isn't there or isn't public: `rig: error: 'json' (v9): https://github.com/WoozChucky/rig-json has no tag 'v9', or isn't a public repository (HTTP 404 from https://codeload.github.com/WoozChucky/rig-json/tar.gz/refs/tags/v9)`, naming the URL that answered, after the redirects. GitLab answers a project that isn't there, or isn't public, with a redirect to its sign-in page, which a fetch then names, whatever the page answers: `rig: error: 'json' (v1): https://gitlab.com/me/rig-json has no tag 'v1', or isn't a public repository (redirected to https://gitlab.com/users/sign_in)`. An archive fetched that isn't one rig takes is said after its URL, as a `file://` one is after its path: `rig: error: https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: 'rig-json-0.1.0/l.rig' is a symbolic link; rig unpacks only files and directories`. A lock with dependency lines and no cache directory is `rig: error: there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` (on Linux `RIG_CACHE, XDG_CACHE_HOME and HOME aren't set`), and nothing is fetched.

A tree the cache holds already is trusted by its name, as a build trusts it, and left as it is. `rig fetch --verify` hashes it again, from the disk: a tree whose files no longer have its checksum, edited by hand or damaged, is `rig: error: 'json' (v0.1.0) has changed in the cache, at CACHE/sha256-…: its files' checksum is sha256-…; delete it and run rig fetch`, and one whose files can't be hashed is `rig: error: 'json' (v0.1.0): REASON`, REASON one of the reasons above: `'PATH' in the cache is a link`, `'PATH' in the cache isn't a file or a directory` or `cannot read 'PATH': MESSAGE`. Such a tree is left as it is, since a command asked to check changes nothing; deleting it and running `rig fetch` puts the lock's files back.

**Getting a library.** `rig get [--gitea] URL@TAG [as NAME]` (section 10.1) writes a library's dependency line. The URL and the tag must be a lock line's (above): `'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs`, `'a..b' isn't a tag's name`. An `https://` URL is written in its lock form on a new line, and its host and path are checked first, as **Hosts** (above) says, `gitea` written after it with `--gitea`. A `file://` URL is given as its directory is on the disk, a space or a `%` as it is, and written into the lock so that it reads back as that directory and stays one word: with `/` for `\` on Windows, `%20` for a space, `%25` for a `%`, and `%` and two hex digits for a control character. A relative one is the project's, as every relative `file://` URL in the project's lock is, not the current directory's. The library's files are fetched, read and checked as `rig fetch` fetches and reads them, and said as it says them, a `file://` URL's named, until their own lock names the library, by `as NAME` or the URL's last part, and an `https://` URL's, as its host's refusals are, with no name: `rig: error: cannot fetch https://git.example.org:3000/me/rig-x/archive/v1.tar.gz: git.example.org's name wasn't found`, `rig: error: https://github.com/o/rig-x has no tag 'v9', or isn't a public repository (HTTP 404 from https://codeload.github.com/o/rig-x/tar.gz/refs/tags/v9)`. They must have a `module.rig` at their top: `rig: error: PATH: it has no module.rig in its top directory, so it's no Rig module`, PATH the archive's path or URL.

The library's name is `as NAME`'s; else the `module` line of its own `rig.lock`, at its top, read as a project's lock is (one that isn't right is `rig: error: PATH's rig.lock:LINE: MESSAGE`, PATH the archive's), its dependency lines checked here and followed once the library is named (**Dependencies of dependencies**, below); else the last part of its URL, a `/` after it ignored, without a `rig-` in front, so `file://vendor/rig-json` is `json`. It must be a module's name, `'x-y' isn't a module's name; choose another with as NAME` (from the URL, `'my-lib', from file://vendor/rig-my-lib, isn't a module's name; choose one with as NAME`), and neither `Preload`, `'Preload' is always rig's; choose another name with as NAME`, nor the project's own module, `'shapes' is this project's own module; choose another name with as NAME`. A name names one library in a lock, and a library has one name: a line of the name at another URL is `'json' is already file://elsewhere/rig-json; choose another name with as NAME`, and the URL under another name `file://vendor/rig-json is already in rig.lock as 'json'; a library has one name in a project`, as two names would compile it twice, with two copies of its types that don't match. A name that is another line's in another case alone is `'LIB' differs from 'lib', which rig.lock has, only in case; choose another name with as NAME`, as a lock can't hold both (above). Two `file://` URLs are one library when they name one directory, however it is spelled: with a `/` after it, with `file:///` before a drive, relative or absolute, and on Windows, or on a macOS volume that ignores case, in either case of its letters; so are two `https://` URLs whose lock forms are one (**Hosts**, above). The line of the name then keeps the lock's spelling: with `x  https://GitHub.com/o/rig-x.git  v1  sha256-…` in the lock, `rig get https://github.com/o/rig-x@v2` writes `x  https://GitHub.com/o/rig-x.git  v2  sha256-…`. Nor may another directory or repository hold the same files, which would be the same tree in the cache under two names: `rig: error: 'g2' (v0.1.0) has the files of 'json', which rig.lock has already, its checksum the same; a library has one name in a project`. A tag the lock has already whose files are no longer those of its checksum has moved since it was locked, which is what the checksum is there to catch: `rig: error: 'json' (v0.1.0) from file://vendor/rig-json has the checksum sha256-…, but rig.lock says sha256-…; nothing was stored`, and the line must be removed by hand to take the new files. The library's own `rig.lock` is then followed, and the locks of the libraries it names, at any depth, each library's tree fetched in turn when the cache lacks it, and the project's lock rebuilt (**Dependencies of dependencies**, below). Each refusal writes nothing, neither the lock nor the cache: a clash between those locks, or a library one of them names that can't be fetched or checked, stores none of the trees fetched. Otherwise every tree fetched, the library's and those its lock reaches, is installed in the cache, in their names' order, and only then is the lock written, so it never names a tree that couldn't be stored; a tree that can't be installed stops `rig get` there, `rig: error: 'utf8' (v1.2.0): REASON`, the lock unwritten and the trees installed before it kept. A lock that can't be written then, `rig: error: cannot write 'PATH': MESSAGE`, or, when `rig.lock` is a link (below), `rig: error: cannot write 'TARGET', which 'PATH' links to: MESSAGE`, naming the file it reaches, beside which the new lock is written, is left as it was, and the trees installed stay in the cache, unused until a lock names them.

**Dependencies of dependencies.** A library's own `rig.lock` names the libraries it imports, as a project's does, and `rig get` follows it: those libraries, and the ones their locks name, at any depth, join the project's lock, each marked `via` the project's direct dependencies that need it. Getting `json`, whose lock names `utf8`, which needs `bytes`, writes:

```text
# rig.lock: written by rig get; commit it
rig.lock 1
bytes  https://github.com/someone/rig-bytes    v1.0.0  sha256-49af...  via json
json   https://github.com/WoozChucky/rig-json  v0.1.0  sha256-9f2c...
utf8   https://github.com/someone/rig-utf8     v1.2.0  sha256-41ab...  via json
```

- **The lock is rebuilt, never patched.** Its direct lines, the ones without `via`, are those the user chose; every other line follows from them. Each time `rig get` or `rig remove` writes the lock it rebuilds the `via` lines from the direct lines and each library's own lock, so a `via` never goes stale, and one edited or merged by hand is put right. For each direct line D, its own lock's lines are read, then the locks of the libraries they add, breadth first, at any depth. A line that joins the lock from D's has D in its `via`, whose names are sorted by their bytes and joined by `,`. The nearer lock wins: a name met already under D is skipped, as is D's own name or one met on the way to it, a cycle. The direct lines are walked in their names' order, but the library `rig get` was asked for comes last, so a clash names it second.
- **Each library's lock is read** from the files `rig get` fetched for it (the library asked for, `PATH's rig.lock`, PATH the archive's path or URL), else from its tree in the cache, `CACHE/sha256-…/rig.lock`, trusted by its directory's name as a build trusts it, else from its tree fetched and checked as `rig fetch` fetches it, and said as it says it, but for files whose checksum isn't the one the lock that named it gave: `rig: error: 'utf8' (v1.2.0) from https://github.com/someone/rig-utf8 has the checksum sha256-…, but json's rig.lock says sha256-…; nothing was stored`. A library with no `rig.lock` needs nothing. One that isn't right is `rig: error: PLACE:LINE: MESSAGE`, as a project's lock is said (section 10.1). Its `module` line and its own `via`s are ignored, and each line keeps its name, the one that library's `#import` gives, and its `gitea` marker. So in a fresh clone, with an empty cache, `rig get` fetches the trees of every direct line before it can write, as `rig fetch` would.
- **A library lock's URLs** are made the project's: an `https://` one is taken in its lock form (**Hosts**, above) and an absolute `file://` one as it is. A relative `file://` one is beside the library: it is joined to the directory of the library's own `file://` URL, by their text alone, `.` dropped and each `..` taking away the directory before it (a `..` a relative directory can't take away is kept, as the project's lock means it), then written back as a lock writes a `file://` URL; so `file://../utf8` in the lock of `file://vendor/json` is `file://vendor/utf8`, and a mirror keeps a library's dependencies beside it, as a checkout would. One that reaches above an absolute directory's root is `'file://../../../x' reaches above file:///m/json's root`, and on Windows above the drive a drive-relative one starts with, `'file://../../../x' reaches above the C: that file://C:m/json starts with`; one that leaves nothing but that root or drive names no library's directory, `'file://..' names file:///json's root, not a library's directory`. Each is said after the lock's place and line, as below. A library from an `https://` URL has no directory anyone can reach beside it, so a relative `file://` URL in its lock is `rig: error: https://github.com/o/rig-json/archive/refs/tags/v1.tar.gz's rig.lock:3: 'file://../utf8' is a relative file:// URL, which only a library from a file:// directory can use`.
- **One version of each.** A program has one copy of each library, so a line some lock names meets the line of its name already in the project's lock. A direct line that is the same library (the same directory, or the same repository, **Getting a library** above) settles it, at whatever tag: the line isn't followed, its own lock standing for it, and `rig get` of the direct line or of the library whose lock named it says what it kept, `kept utf8 v2.0.0, which json wants at v1.2.0`. A line an earlier direct dependency's lock gave is shared when it is the same library at the same tag and checksum, the line's `via` then naming both. Anything else is a clash, which stops `rig get` with status 1 and writes nothing, neither the lock nor the cache, the earlier library named first:
  - another tag: `json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get https://github.com/someone/rig-utf8@TAG to choose one`, the URL being the line's, as the lock writes it, with `--gitea` before it when the line has the marker. A direct `rig get` of the tag chosen settles it: the line loses its `via`, and every library uses that tag;
  - the same tag with other files: `json and chess want utf8 v1.2.0 with different checksums, sha256-… and sha256-…; its tag has moved since one of them locked it`;
  - another library under the name: `json wants utf8 from https://github.com/a/rig-utf8 but chess wants it from https://github.com/b/rig-utf8; two libraries can't share a name in a project`, or, against a direct line, `json wants utf8 from https://github.com/a/rig-utf8, but this project's utf8 is https://github.com/b/rig-utf8; to have both, rig remove utf8, then rig get https://github.com/b/rig-utf8@v1 as NAME`;
  - the same library under another name: `json wants https://github.com/someone/rig-utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one name in a project`, as for `rig get` itself;
  - the project's own module's name: `json wants a library named 'chess', which is this project's own module`;
  - another line's name in another case alone, which no lock may hold (above): `json wants a library named 'UTF8', which differs from 'utf8', in rig.lock, only in case; names in a lock must differ in more`.
- **All or nothing.** `rig get` resolves the whole lock before it writes anything. Then it installs every tree it fetched (**Getting a library**, above), and writes the lock once. When the lines rebuilt are the ones the lock has, the same words in any order and spacing, it writes nothing.

What `rig get` prints, after its line for the library asked for, is a line for each other line of the lock that changed, in their names' order: `added utf8 v1.2.0 via json`, `updated utf8 v1.3.0 (was v1.2.0) via json`, `changed utf8 v1.2.0: file://B/utf8 sha256-… (was file://A/utf8 sha256-…) via json` (the same tag from another URL, a mirror, or with other files, a tag that moved), `utf8 v1.2.0 is via chess,json now` (its `via` alone changed), and `removed utf8 v1.2.0, which nothing needs now` (a library moved to a tag whose lock no longer names it); then the `kept` notes (above); then the notes about `rig vendor`'s copies (**Vendoring**, below).

**Removing a library.** `rig remove NAME` (section 10.1) takes a direct dependency's line out of the lock. A name the lock hasn't is `rig: error: there's no 'json' in rig.lock`, and a `via` line, which is the libraries' that need it, `rig: error: 'utf8' is json's dependency, not this program's; rig remove takes it out once nothing needs it`, its `via` names listed as an `#import`'s message lists them (section 2.14). The lock is then rebuilt from the other direct lines, as `rig get` rebuilds it (**Dependencies of dependencies**, above), each library's own lock read from its tree in the cache, trusted by its directory's name: `rig remove` fetches nothing, so a tree the cache lacks is `rig: error: 'chess' (v1.1.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch first`, and a lock that isn't right is said as `rig get` says it. A line that no line of the lock has the checksum of, one only a library's lock names, isn't one `rig fetch` fetches: with `utf8` v2.0.0 direct, `rig get` of `json` keeps it, and never fetches the v1.2.0 that `json`'s lock names, which `rig remove utf8` must then read. A tree the cache lacks of such a line is `rig: error: 'utf8' (v1.2.0), which json's rig.lock names, isn't in the cache, and rig fetch fetches only rig.lock's lines; run rig get https://github.com/someone/rig-utf8@v1.2.0 first`, its URL and tag the line's, its URL made the project's (**A library lock's URLs**, above), with `--gitea` before the URL when the line has the marker; once that `rig get` has fetched it, `rig remove utf8` keeps the line `via json`. A clash the line removed settled, one the lock with that line resolves, is said after `utf8 can't go: `, the direct lines walked in their names' order: with `utf8` v2.0.0 direct, settling `json`'s v1.2.0 against `chess`'s v2.0.0, `rig remove utf8` is `rig: error: utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get https://github.com/someone/rig-utf8@TAG to choose one`. A clash the lock has with the line too, as a hand merge can leave it, isn't the line's, and is said as `rig get` says it, with nothing before it. When the lock with the line can't be read, as when its own tree isn't in the cache, which of the two it is can't be told, so that is what's said, `rig: error: 'utf8' (v3.0.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch first`, and once it's fetched, `rig remove utf8` says the clash as above. Each refusal writes nothing. Otherwise the lock is written as `rig get` writes it (**Editing the lock**, below), and the cache is left as it is: other projects may use its trees, and nothing prunes it. What it prints, on its standard output, is a line for the library removed, `removed json v0.1.0`, or, when a library left still needs it, `utf8 v1.2.0 is no longer a direct dependency; it stays via json`, its line kept `via` that library, at the tag that library's lock gives it, `updated utf8 v1.2.0 (was v2.0.0) via json; it's no longer a direct dependency` when that's another; then a line for each other line of the lock that changed, as `rig get` says them, `removed utf8 v1.2.0, which nothing needs now` or `bytes v1.0.0 is via chess now`; then the notes about `rig vendor`'s copies, as `rig get` says them (**Vendoring**, below), as in `modules/json, which rig vendor made, is still there; delete it, or the project keeps using it`.

**Vendoring.** `rig vendor` (section 10.1) copies each line's tree from the cache into the project, `PROJECT/modules/NAME`, `via` lines too: a library's `#import`s find its dependencies' copies there as the program finds its own (section 2.14), so a project that commits `modules` builds with no cache, and fetches nothing. It reads the cache alone: a tree the cache lacks is `rig: error: 'json' (v0.1.0) isn't in the cache; run rig fetch, then rig vendor`, as only `rig get` and `rig fetch` reach the network. A link at the tree's name, or a file, put there by hand, which `rig fetch` would refuse too, is said as a build says it (section 2.14): `rig: error: 'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX; delete it and run rig fetch`, or `rig: error: 'json' (v0.1.0) isn't a directory in the cache, at CACHE/sha256-HEX; delete it and run rig fetch`. A tree is hashed again before it's copied, as `rig fetch --verify` hashes it, since the copy gets committed: one whose files no longer have its checksum is `rig: error: 'json' (v0.1.0) has changed in the cache, at CACHE/sha256-…: its files' checksum is sha256-…; delete it and run rig fetch`. Each copy holds, beside the library's files, a marker, `.rig-vendor`, of one line, `# made by rig vendor; NAME URL TAG CHECKSUM`, the line it is a copy of; it isn't a `.rig` file, so no build reads it. That is how rig vendor tells its copies from the project's own modules, when `PROJECT/modules/NAME` is there already:

- a copy it made, whose files, the marker left out, still have the marker's checksum, at the line's checksum, is left as it is, `json v0.1.0 is vendored already`;
- the same at another checksum, the line moved since by `rig get`, is replaced, `vendored json v0.2.0 (was v0.1.0)`, or, at the same tag, a tag that moved or a mirror's other files, `vendored json v0.1.0 (was sha256-…)`, the old copy's checksum;
- a copy it made whose files have changed since is refused, `rig: error: 'PROJECT/modules/json' has changed since rig vendor wrote it; move it away to vendor json again`, so no edit is lost;
- anything else, with no marker, or one naming another library, a module of the project's own, or a file, is refused, `rig: error: 'PROJECT/modules/json' isn't a copy rig vendor made; move it away to vendor json`.

A copy it made whose files can't be hashed, a link in it say, is refused too, `rig: error: cannot check 'PROJECT/modules/json': REASON`, REASON as for a tree in the cache (**The cache**, above) but naming the path alone, with no `in the cache`: `'PATH' is a link`, `'PATH' isn't a file or a directory` or `cannot read 'PATH': MESSAGE`. A library whose tree holds a `.rig-vendor` of its own at its top, as a vendored copy published as a library would, can't be vendored, as the marker would take its place: `rig: error: 'json' (v0.1.0) has a .rig-vendor at its top, the name of rig vendor's marker; it can't be vendored` (on Windows, and on a macOS volume that ignores case, in any case of its letters).

Every line is checked, in the lock's order, before anything is written, so a refusal leaves `modules` as it was. Then each line is done in turn, said as above, or `vendored json v0.1.0` for a new copy: the files are written into a directory beside it whose name is no module's, `modules/.json.partial-PID`, then the marker, and that directory is hashed back, which must give the line's checksum; an old copy is renamed aside, to `modules/.json.old-PID`, the new one renamed to `modules/json`, and the old one removed. So `modules/json` is always a whole copy, the old or the new. A failure is said after the library's name and tag, as `rig fetch` says a tree it can't install, `rig: error: 'json' (v0.1.0): cannot write 'PATH': MESSAGE`, with the system's reason, or `rig: error: 'json' (v0.1.0): what was written has the checksum sha256-…, not sha256-…`, and stops it there, with status 1: the old copy is put back, nothing of the new one is left, and the copies done before it stay. When the new copy can't be renamed into place and the old one can't be renamed back either, the old one is left under its hidden name, which is said: `rig: error: 'json' (v0.2.0): cannot write 'PROJECT/modules/json': MESSAGE; the old copy is at 'PROJECT/modules/.json.old-PID': move it back to modules/json`. When the new copy is in place but the old one can't be removed, the line is said as done, then `rig: error: cannot remove 'PROJECT/modules/.json.old-PID': MESSAGE; delete it`, and it stops there too, with status 1: the new copy stays, the old one is left for the user to delete, and the lines after it are left undone, for a later `rig vendor`. `rig.lock` is never written, and copies of lines the lock no longer has are left, as `rig remove` says (above). A copy is found as the library is, by its name in the lock, and the rule of who may import a library holds for it as for the tree in the cache (section 2.14): the copy of a `via` line is one only with its marker, as a `modules/NAME` without one is the program's own module.

A copy is the lock line's tree only while its marker has the line's checksum. `rig get` and `rig remove` don't touch `modules`, so after either has moved a line to another tag, or after a lock pulled from a teammate that `rig vendor` hasn't followed, a copy can be another tree's: a build doesn't build it, but refuses it where the line's library is imported, at the `#import`'s string, or at a `#load` of its `module.rig` (section 2.14), `modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0`, naming both tags, or both trees when the tag is one, `modules/greet is rig vendor's copy of greet v0.1.0 at sha256-…; run rig vendor to copy v0.1.0 at sha256-…`. Only the marker is read, never the copy's files, so a build stays as quick as with the cache; `rig vendor` hashes them. A marker that isn't one of the line's, or names another library, is `modules/greet's .rig-vendor isn't rig vendor's marker of greet; move modules/greet away, then run rig vendor`, and one that can't be read `cannot read 'PATH': MESSAGE`. `rig get` and `rig remove` say each such copy after what they changed, in their names' order, with the same words, and each copy of a line that went, `modules/json, which rig vendor made, is still there; delete it, or the project keeps using it`: the copy, no library's now, is a module of the project's own (section 2.14), which they don't delete.

Line breaks count: git set to turn LF into CRLF on checkout, as Git for Windows is by default, changes a copy's files, and with them its checksum, which `rig vendor` then takes for an edit, `'PROJECT/modules/json' has changed since rig vendor wrote it`. The checksum is the tree's identity, the one `rig fetch --verify` checks, so `rig vendor` doesn't forgive it: commit the copies with their bytes as they are, which a line `modules/** -text` in the project's `.gitattributes` does, git then never changing their line breaks.

**Editing the lock.** `rig get` changes a lock in place: the line of the library's name is replaced, losing its `via`, since a library asked for is a direct dependency, or a new line is added, and the lines its libraries' locks reach are rebuilt (above). `rig remove` writes it the same way (**Removing a library**, above). Everything but the dependency lines is kept byte for byte: a byte-order mark, the comments and blank lines, the format and `module` lines, and each one's line break (a last line with none gets the file's when a line now follows it). The dependency lines are all written again:

- sorted by their names' bytes, into the places the dependency lines had, and, for a new line, one more right after the last of them (else after the `module` line, else after the format line), and, when there are fewer lines than places, the last places dropped, so a comment between two lines stays where it was. In a sorted lock a new line so goes right before the first line whose name sorts after it, under any comment above that line, or after the last; a lock whose lines were out of order, after a hand edit or a merge, comes out sorted;
- in aligned columns, as above: name, URL, the `gitea` marker, tag, checksum, then `via` and its names, the marker a column only when some line has it, spaces on the lines that haven't, and each column but a line's last padded with spaces to its longest entry in the lock, counted in characters, not bytes, then two spaces, so no line ends in a space. A longer name or URL realigns every line;
- each ending with the file's line break, `\r\n` when its first one is.

A lock `rig get` makes starts with `# rig.lock: written by rig get; commit it` and `rig.lock 1`, and so does an empty `rig.lock`, as `touch rig.lock` makes, which `rig get` takes for a new one. The new lock is written beside the old one, `rig.lock.partial-PID`, and renamed over it, so a build reading it meanwhile reads one or the other, never half of either. A `rig.lock` that is a link is written beside the file it reaches and renamed over that file, so the link stays a link; on Linux the file keeps its mode. When the line asked for is in the lock already, and the lines rebuilt are the lock's, the same words, nothing is written, even when the lock's lines aren't aligned; but a line asked for that has a `via` is written without one, as a direct dependency's.

### 10.10 The bindings generator

`rig bindings` writes a C header's declarations as Rig: what a program needs to call a C library through `#foreign` (section 7.6), in one file the program `#load`s. It reads the header with clang itself, through libclang, clang's C API, so the header means what it means to a C compiler.

```text
rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]
```

- `HEADER.h` is the header, read from its path, relative to the current directory when it isn't absolute.
- `-o OUT.rig` is the file it writes, whose name must end in `.rig`, in any case, so that the header given twice by mistake is never written over: `rig: error: the output 'raylib.h' doesn't end in .rig`.
- `--library NAME` names the library the bindings' foreign procedures call, `#foreign NAME`, which the program that loads them declares, as `NAME :: #library "lib/raylib";` (section 7.6). It must be an identifier (section 2.5), `rig: error: --library 'my lib' isn't a name; it's the name of the library the bindings call, as in --library raylib`, and not one Rig keeps for itself: a keyword, `rig: error: --library context is a Rig keyword; it's the name of the library the bindings call, as in --library raylib`, one of Rig's own types, `rig: error: --library u8 is Rig's own type; ...`, another predeclared name (section 2.5), `OS`, `Operating_System`, a resizable array's procedure, `size_of` or `type_info`, `rig: error: --library OS is predeclared in Rig; ...`, or a public name of Preload's, which every program sees (section 2.14), `rig: error: --library Any is declared by Preload; ...`; nor `libc`, the C library's name, which Preload's own foreign procedures call, `rig: error: --library libc is the C library's name; ...`, nor `main`, the program's entry point (section 7.4), `rig: error: --library main is where a Rig program starts; ...`, nor a name starting with `__rig_`, the prefix of the procedures the compiler adds (section 10.5), `rig: error: --library __rig_lib starts with __rig_, as the compiler's own names do; ...`.
- `--options FILE` names the bindings' options file (below), what to leave out, rename or give another type, read before clang reads the header: one that can't be read is `rig: error: cannot read 'raylib.options': MESSAGE`, with the system's reason.
- Every word after the first `--` is clang's, given to it as it is and in order, a second `--` or a `-o` among them: `-- -I include -DRAYLIB_STATIC`.

The words before `--` may come in any order. A command line with no header or two, without `-o` or `--library`, with `-o`, `--library` or `--options` twice, without its value or with an empty one, or with a word before `--` that starts with `-` and is none of them, is malformed: the usage is printed, status 2. The word after `-o`, `--library` or `--options` is its value, whatever it is, as `rig build`'s `-o` takes its name. Then these are checked, in this order, each mistake said alone, status 1, before libclang is loaded, and nothing is written: the output's name, the library's name, the header, which must be a file rig can read (`rig: error: cannot read 'raylib.h': MESSAGE`, with the system's reason, a directory's as `rig build` says it of a `--link` file), and the options file, which must be one rig can read, and whose lines must be options (below).

**libclang.** `rig bindings` loads libclang when it runs, from `rig`'s own directory: `libclang.dll` on Windows, `libclang.so.23.1` on Linux, the name the pinned LLVM release's libclang gives itself (its SONAME), and `libclang.dylib` on macOS; and clang's own headers (`stddef.h`, `stdarg.h`, `stdbool.h` and the rest a C compiler brings) are in `clang/include` beside it: libclang is given the directory `clang` as clang's resource directory, and finds them in its `include`. `build.bat` and `build.sh` put them in `bin/` beside `rig`, and the release archives carry them, with clang's licence. `rig` isn't linked with libclang, and no other command loads it: an installation without it, or with a broken one, builds and checks programs as before. When it can't be loaded, `rig bindings` says which file, by its absolute path, with the system's reason, and how to get it back, status 1, and writes nothing:

```text
rig: error: rig bindings needs libclang, and C:\Users\ana\AppData\Local\Programs\rig\libclang.dll can't be loaded: The specified module could not be found; rebuild Rig with build.bat, which puts it beside rig, or install Rig again
```

On Linux and macOS the message names `build.sh`, and the reason is the dynamic loader's (`cannot open shared object file: No such file or directory`). A file that loads but lacks a function `rig bindings` calls, as another release's libclang may, isn't the one it needs, and the first function it lacks is named: `rig: error: /home/ana/.local/share/rig/libclang.so.23.1 isn't the libclang 23 rig bindings needs: it has no clang_getClangVersion`. Nor is a libclang of another major version than the pinned release's, which would read the header with other headers than those in `clang/include`: it is named with the version it gives, `rig: error: /home/ana/.local/share/rig/libclang.so.23.1 isn't the libclang 23 rig bindings needs: it is Ubuntu clang version 21.1.8 (1ubuntu1)`. On Linux, libclang needs zlib's `libz.so.1`, which most systems have, as the linker `ld.lld` beside `rig` does, so `rig build` needs it too.

**Reading the header.** clang reads the header as C, `-x c`, with its own headers beside `rig` as its resource directory, `-resource-dir`, then the words after `--`, as they are: nothing else, so the C standard is clang's default and the target the system `rig bindings` runs on, whose bindings it writes, unless a `--target` after `--` names another (**One file for each system**, below). A diagnostic of clang's of severity error or fatal is printed as clang prints it, each one, and then `rig: error: clang couldn't read raylib.h (above); no bindings were written`, status 1, the header named as given; its warnings aren't printed. A word after `--` that clang doesn't know is such an error (`error: unknown argument: '-frobnicate'`). Words after `--` that clang refuses before reading anything, with no diagnostic, as a second input or a `-o` without its file, are `rig: error: clang couldn't read raylib.h with the arguments after --; no bindings were written`. A clang that crashes reading it is `rig: error: clang crashed reading raylib.h`.

```text
raylib.h:87:10: fatal error: 'stdarg.h' file not found
rig: error: clang couldn't read raylib.h (above); no bindings were written
```

**What is bound.** Every declaration and every object-like macro of the header, and of each header it includes that isn't a system header: one found through `-I`, or by a path relative to the file that includes it, is the header's own; one found in the system's directories, in clang's own or through `-isystem` is a system header. A header is one or the other by where it was found, whole: a `#pragma GCC system_header` or `#pragma clang system_header` in a header of the library's own, which makes clang treat the rest of that file as a system header's, doesn't make its declarations a system header's, and they are bound. A system header's struct, union, enum or typedef is bound only when one of those that is bound needs it, never for one that is skipped: a typedef of a number is that number (`size_t` is `u64`, `int32_t` `s32`), a struct or union is bound whole, or as `struct {}` when it is only pointed at (`FILE`, which a program only passes as a `*FILE`), and an enum is bound whole, after the header's own declarations. A declaration declared more than once (`struct Handle;` before `struct Handle { ... }`) is bound once, where it is first declared, with what its definition holds, or, for a function or a variable with no definition, what its last declaration says, which C makes the most complete: `int f();` then `int f(int x);` is a function of an `int` named `x`. A function or variable that a system header declares and the header declares again is the header's, bound where the header first declares it. The declarations and macros are in the header's order, an included header's at its `#include`.

**System headers.** A header that includes the C library's headers, `<stdio.h>` or `<time.h>`, needs them where `rig bindings` runs: on Windows those of the Windows SDK and its Universal C Runtime, which Visual Studio's C++ workload installs; on Linux those of `libc6-dev` (or the distribution's package of the C library's headers); on macOS those of the macOS SDK, which Apple's Command Line Tools bring. clang finds them as it does when it compiles; on macOS `rig` asks `xcrun` where the SDK is, as when it links (section 10.6), and has clang read its headers for macOS 14.0, the oldest Rig's programs run on, whatever the SDK's version and the variables `SDKROOT` and `MACOSX_DEPLOYMENT_TARGET` say, so a header's bindings are the same on every Mac. An `-isysroot` or a `--target` after `--` wins over both (a `--sysroot` doesn't: clang puts `SDKROOT` before it), and a `--target` of another system's reads none of the SDK's headers. When there is no SDK, a header that needs none is bound as ever, and after an error of clang's in a header read for macOS, `rig` says what to install:

```text
net.h:1:10: fatal error: 'stdio.h' file not found
rig: error: clang couldn't read net.h (above); no bindings were written
rig: error: the C library's headers are in the macOS SDK, which rig didn't find; install Apple's Command Line Tools with xcode-select --install (xcrun said: xcrun: error: missing DEVELOPER_DIR path: /nope)
```

A header that includes only clang's own, `<stddef.h>`, `<stdarg.h>`, `<stdbool.h>` and the like, as `raylib.h` does, needs none, and `-- -nostdlibinc` makes sure no system header is read. Building a program with the bindings never needs any: they are Rig.

**Macros.** clang evaluates each object-like macro, as C would, in a translation unit of its own that includes the header after it is read, with the same words after `--`, so a macro means what it meant in the header, and with clang's warnings off (`-w`), so a `-Werror` among them makes no error of that translation unit's own lines, and no error fatal (`-Wno-fatal-errors`), so a `-Wfatal-errors` among them doesn't hide the errors of the macros after the first that isn't a constant: each macro `M` is declared there as `static const __typeof__(M) __rig_macro_M = M;`, and what compiles, clang evaluates. A macro is a constant when its value is one of these:

- an integer, signed or unsigned as its C type is: `#define BIGV 0xFFFFFFFFFFFFFFFFull` is 18446744073709551615, `#define EXPR (ANSWER * 2)` 84, and a macro naming another macro or an enum's member is that one's value;
- a float, as a `float` or a `double`, as its C type is: `#define PI 3.14159265358979323846f` is the `float` closest to it;
- a string literal, its bytes as they are;
- a compound literal of a struct the header declares, `(Color){ 200, 200, 200, 255 }`, whether written so or through another macro (`CLITERAL(Color){ ... }`), whose initializers are, in their fields' order, numbers for fields of integer and float types, each the value C gives its field, or `{ ... }` of their own for fields that are structs or arrays.

Any other object-like macro is skipped, and why: one whose body is empty, `an empty macro`; a function-like one, `a function-like macro`; one that isn't an expression of those types, which C refuses there or clang can't evaluate (a type's name, a function's, a pointer), or that uses, itself or through another macro, one of the predefined macros whose value is where or when it is expanded, never the header's (`__FILE__`, `__FILE_NAME__`, `__BASE_FILE__`, `__LINE__`, `__DATE__`, `__TIME__`, `__TIMESTAMP__`, `__COUNTER__`, `__INCLUDE_LEVEL__`) or of the builtin functions of the same meaning (`__builtin_LINE()`, `__builtin_COLUMN()`, `__builtin_FILE()`, `__builtin_FILE_NAME()`, `__builtin_FUNCTION()`), `a macro that isn't a constant`; a string with a zero byte before its end, or a wide one, `a string Rig's literals can't write`; a compound literal with a designator (`.x = 1`), with a brace left out, with fewer elements for an array than it has (which C fills with zeros, where Rig's array literal gives every one), with an initializer for a field that is a pointer, a `_Bool` or an enum, of a struct with a bit-field (which Rig's struct holds as bytes, not as fields), or of a union or a system header's struct, whatever typedef names it, `a compound literal Rig's constants can't hold`; a value of a type Rig has none for, `'long double', which Rig has no type for`. A macro defined more than once is where it is first defined, and is what its last definition, the one in force at the header's end, makes it: `#define X`, `#undef X`, `#define X 5` is 5. A macro whose value is that of an enum's member of its own name, C's `#define PROTO_IP PROTO_IP`, which lets `#ifdef` test for the member, is left out, and not listed as skipped, when the member is bound: the member's constant declares that name with that value already.

**What it writes.** The file starts with a comment that says where it comes from and what was left out, then a blank line, then the declarations, in the header's order, macros among them, and a system header's types last. A struct, a union or an enum with fields or members is written over several lines, with four spaces before each field or member, and has a blank line before and after it; functions, aliases and constants are one line each, with no blank line between them, and so is a struct, a union or an enum with none, `Handle :: struct {}` or `Empty :: enum s32 {}`. Lines end with LF alone, on both systems, and the file with one. From this header:

```c
#include <stdarg.h>

#define RAYLIB_H
#define PI 3.14159265358979323846f
#define CLITERAL(type) (type)
#define RED CLITERAL(Color){ 230, 41, 55, 255 }

typedef struct Color { unsigned char r, g, b, a; } Color;
typedef struct Vector2 { float x, y; } Vector2;
typedef enum { FLAG_VSYNC = 64, FLAG_FULLSCREEN = 2 } ConfigFlags;
typedef void (*TraceLogCallback)(int logLevel, const char *text, va_list args);

void InitWindow(int width, int height, const char *title);
Vector2 GetMousePosition(void);
void SetTraceLogCallback(TraceLogCallback callback);
const char *TextFormat(const char *text, ...);
```

`rig bindings raylib.h -o raylib.rig --library raylib` writes:

```rig file=raylib.rig
// Bindings of raylib.h for Rig, made by rig bindings 0.6.0: make them again rather than edit them.
// library: raylib
// options: none
// clang arguments: none
//
// skipped:
//   RAYLIB_H: an empty macro
//   CLITERAL: a function-like macro
//   TraceLogCallback: it takes a va_list
//   SetTraceLogCallback: it uses 'TraceLogCallback', which is skipped

PI :: 3.1415927;
RED :: Color.{230, 41, 55, 255};

Color :: struct {
    r: u8;
    g: u8;
    b: u8;
    a: u8;
}

Vector2 :: struct {
    x: float32;
    y: float32;
}

ConfigFlags :: enum s32 {
    FLAG_VSYNC :: 64;
    FLAG_FULLSCREEN :: 2;
}

FLAG_VSYNC :: 64;
FLAG_FULLSCREEN :: 2;
InitWindow :: (width: s32, height: s32, title: *u8) #foreign raylib;
GetMousePosition :: () -> Vector2 #foreign raylib;
TextFormat :: (text: *u8, ..) -> *u8 #foreign raylib;
```

A program, or a module, declares the library and loads the file:

```rig fragment
raylib :: #library "lib/raylib";
#load "raylib.rig";
```

The comment's first line names the header by its file name and the version of `rig` that wrote it, never its commit, so every build of one version writes the same bytes; then the `--library` name, the options file's name (`none` without one), the words after `--` as they were given, joined by spaces, an empty word as `""` and a word holding a space, a tab or another control byte (DEL among them), or a `"` in double quotes, each `"` as `\"`, each `\` as `\\` and each control byte as `\xHH`, `"-DA=\x09b"` and `"-IC:\\My Dir\\"` (`none` without any), and the skipped declarations and macros, each by its C name with why, in the header's order (`skipped: nothing` when none is). The header and the options file are named by their file names alone, so the bytes don't depend on the directory they are in or how they were named: the same header and options give the same file from any directory, by a relative path or an absolute one.

**In a program.** `rig bindings` is a command, not part of a compilation, and the Compiler module (section 7.9) has no procedure that runs it: a program's `#run`, or a build program, can start it only as it starts any other command, with Basic's `run_command`. So a module commits the bindings it writes and makes them again when its header changes. What it writes is ordinary Rig, which the program uses as it would bindings written by hand: compiled, its foreign procedures call the library as section 7.6 says, statically or dynamically; a `#run`, and the test mode that interprets a program, call them through the library's dynamic file (sections 7.6, 10.8), but for a Rig procedure given to C as a callback, which the interpreter can't pass (section 10.8); and a debugger shows its structs, an anonymous union's members among them, its enums by their members' names and its procedure values as it shows any (section 10.7), each a module's type in the module's namespace to cdb, `raylib::Color` for a module `raylib`'s, as any module's is, and a run of bit-fields as its `_bitfields_N` bytes.

**Numbers.** A C type is written as the Rig type of section 7.6's table, by what it is after its typedefs: `_Bool` is `bool`; `signed char` `s8` and `unsigned char` `u8`; `short` `s16` and `unsigned short` `u16`; `int` `s32` and `unsigned int` `u32`; `long` and `unsigned long` `s32` and `u32` on Windows, `s64` and `u64` on Linux; `long long` `s64` and `unsigned long long` `u64`; `float` `float32` and `double` `float64`; `wchar_t`, `char16_t` and `char32_t` the integer types they are. Plain `char` is `u8` as a pointer's target or an array's element, where C keeps text, so a string literal passes for a `const char *` (section 3.13), and anywhere else `s8` when `char` is signed, as it is by default on both systems, since the C that takes one expects it so, and `u8` when it isn't (`-- -funsigned-char`). `void *` is `*void`, and a typedef of `void`, `typedef void GLvoid;`, is left out, its uses being `void` itself: `GLvoid *` is `*void`, and a function that returns a `GLvoid` returns nothing. `T *` is `*T`, `T[N]` is `[N]T`, and `const` and `volatile` are dropped. A system header's typedef of a number is that number: `size_t` is `u64`, `int32_t` `s32`. A declaration that uses a type Rig has none for, `long double`, `__int128`, `_Complex`, a vector type, `_Atomic` or `_BitInt`, is skipped: `'long double', which Rig has no type for`; and so is an enum whose integer type is one of them, C23's `enum E : __int128 { ... }`, `'__int128', which Rig has no type for`, with what uses it.

**Names.** A declaration keeps its C name, unless Rig keeps that name for itself: a keyword (section 2.6), one of Rig's own types, a predeclared name (section 2.5), `size_of`, `type_info`, a public name of Preload's (section 2.14), as the `rig` that runs finds Preload, or, for a declaration at the top level, an enum's member among them since it is a constant there too, `main`, which the program declares. Such a name gets a trailing `_`: `context` is `context_`, `Any` is `Any_`, `enum Entry { main, other };`'s `main` is `main_` in the enum and as its constant. A function so renamed keeps the name the library exports it by as its `#foreign` string, its C name, `context_ :: () #foreign raylib "context";`, so the library's own function is the one called. A field or a parameter so named gets as many `_` as make it unique among its struct's fields, an anonymous member's among them, or its function's parameters: beside a field `context_`, a field `context` is `context__`. A parameter C leaves unnamed is `argN`, `N` its place from 1, with a `_` after it when another parameter has that name. A typedef named as Rig's own type of the same number, `typedef unsigned char u8;` or `typedef int s32;`, is left out, its uses being that type; one of another type is renamed, `typedef int u8;` being `u8_ :: s32;`. A typedef of a struct, a union or an enum by its own name, `typedef struct context context;`, is left out too when the struct keeps its tag, its uses being the struct's `context_`. Two declarations that would have one name in Rig, whose names C keeps apart (a struct's tag and a function, `struct stat` and `stat`), or a name renamed onto another (`context` onto a `context_` the header has), are an error, the first two in the header's order said, and nothing is written; so is a declaration named as `--library` names the library, which the program declares. A name the options file gives (below) is said by its line, the one to change, since a second line can't rename the same declaration:

```text
rig: error: raylib.h's 'stat' (a struct) and 'stat' (a function) would both be 'stat' in Rig; rename one with the options file, as in rename struct stat stat_t
rig: error: raylib.h's 'CloseWindow' (a function) and 'IsKeyDown' (a function) would both be 'IsKeyDown' in Rig; change the rename on raylib.options:6
rig: error: --library raylib names raylib.h's 'raylib' too; choose another library name
rig: error: raylib.options:6: 'CloseWindow' is renamed to 'raylib', --library's name; choose another name
```

**Structs and unions.** A struct is `NAME :: struct { ... }`, a union `NAME :: union { ... }`, each field `name: T;`, in C's order. A struct named by one typedef only, and never by its tag in a declaration of the header's, takes the typedef's name, and the typedef is written as it: `typedef struct Pair_s { ... } Pair_t;` is `Pair_t :: struct`, `typedef struct _iobuf FILE;` is `FILE`. Otherwise it keeps its tag, and each typedef of it is an alias, `Pair_t :: Pair_s;` (section 3.22), and so is a typedef of a typedef, `Quaternion :: Vector4;`; a struct with no tag takes the name of its first typedef. A struct declared inside another is declared at the top level, after it, as C's scope has it. An anonymous member is written in its place as `union { ... };` or `struct { ... };` (section 3.19), and so is a struct or union held by its name with no field's, as Microsoft's C allows (clang's default for Windows, `-fms-extensions` elsewhere; windows.h's `DUMMYSTRUCTNAME`), `struct tagOuter { Inner; int c; };`: the struct is written as itself too, its fields under the same names in both places, and a field of the struct that holds it takes another `_` when the held struct's field has its name already, a run of bit-fields' (`_bitfields_0_`) or one of C's (`context__` when the held struct's `context` is `context_`); a named field whose struct has no name, `struct { int x; } pos;`, or that holds one through a pointer or as an array's elements, gets a struct of its own, named after its record and the field, `Anon_pos`, written right after it. A struct with no name that only a typedef of a pointer to it or of an array of it names, `typedef struct { ... } *PFOO;`, has no name Rig can give it: the typedef is skipped, `a pointer to a struct with no name`, or `an array of a struct with no name`, each level said (`an array of pointers to a struct with no name`), and what uses it with it; a declaration that names the struct itself, as a function whose parameter of the array's type C passes as a pointer to the struct, is skipped as `it uses a struct with no name`. A flexible array member, `int data[];`, is `data: [0]s32;`. A struct or union the header declares but doesn't define, which a program only points at, is `NAME :: struct {}`.

A run of consecutive **bit-fields**, which Rig hasn't got, becomes one field that keeps their bytes, `_bitfields_N`, `N` counting a struct's runs from 0, after a comment that names them:

```rig fragment
Bits :: struct {
    x: s32;
    // bit-fields a (3 bits) and b (5 bits), which Rig doesn't have
    _bitfields_0: [1]u32;
    y: s32;
}
```

It covers the bytes from the one that holds the run's first bit to the next field's offset, or to the struct's end after the last run; its type is `[K]uU`, `U` the widest of 8, 4, 2 and 1 bytes that is no wider than the widest of the run's bit-fields' types, nor than the struct's or union's alignment in C, and divides both where the run starts and how many bytes it covers, and `K` how many of those it takes: `struct { char a : 1; int b : 3; }` is `_bitfields_0: [1]u32;` on Linux, and `[2]u32` on Windows, where C puts `b` in an `int` of its own at byte 4. A run that covers no byte, of `: 0` bit-fields alone, has its comment and no field. C's alignment bounds `U` where C doesn't align a struct by its bit-fields: System V's C ignores unnamed ones in aligning a struct or a union, and Windows' C ignores every bit-field, named or not, in aligning a union, so `struct { long long : 64; }` is `_bitfields_0: [8]u8;` on Linux, aligned to 1 as C aligns it, and `_bitfields_0: [1]u64;` on Windows, and `union { char a : 1; int b : 3; }`'s `b` is `_bitfields_1: [4]u8;` on Windows. Where Rig, which puts the run at the first multiple of its element's size after the field before it, would put it before C does, or, for a run that covers no byte, would put what follows it before C does, at the first multiple of that one's alignment in C (the struct's, at the struct's end), the run covers from that field's end instead. That is the padding C leaves where it moves an unnamed bit-field that would straddle two units of its type to the start of the next, as System V's C does, or after a `: 0`, where System V's C moves what follows it to its type's next unit: `struct { int x; long long : 64; }`, whose bit-field is at byte 8 on Linux, is `x: s32; _bitfields_0: [3]u32;` there, and a run of `: 0` bit-fields alone that covers such padding keeps its bytes, `struct { char c; int : 0; char d; }` holding `_bitfields_0: [3]u8;` before `d`, at byte 4 on Linux. In a union, each bit-field is a run of its own, from its start to its type's size. A program reads and writes them by masking those bytes itself.

When one field for each run would leave a struct less aligned in Rig than in C, and the layout check (below) would therefore refuse it, each of its runs is **split**: cut before each bit-field whose storage unit, the `T`-byte unit of its type, at a multiple of `T`, that holds its first bit, starts at or past the end of every unit before it in the run, and of every bit-field's bits before it, which packing (`#pragma pack`, `packed`) can let run on past their unit, so each piece holds all the bits of the bit-fields its comment names. Each piece is a run of its own, with its own comment and `_bitfields_N`, `U` bounded by its own bit-fields' types; a later piece starts where its first bit-field's unit does, and a `: 0`, which has no unit, stays in the piece before it. `struct { short s; char a : 2; int b : 20; }`, whose `a` C keeps in the `char` at byte 2 and `b` in the `int` at byte 4, which aligns it to 4, is written so on both systems, where one run from byte 2 would be a `[3]u16`, aligned to 2:

```rig fragment
ShortThenInt :: struct {
    s: s16;
    // bit-field a (2 bits), which Rig doesn't have
    _bitfields_0: [2]u8;
    // bit-field b (20 bits), which Rig doesn't have
    _bitfields_1: [1]u32;
}
```

A struct that one field for each run already aligns as C does isn't split, as `struct { int x; short s; char a : 2; int b : 20; }`, which `x` aligns, keeps its `[3]u16`; so does `struct S { _Complex float z; short s; char a : 2; int b : 20; }` with `type S.z [2]float32`, which `z` aligns to 4. Each field counts as the layout check (below) would find it in Rig's struct: at the size and alignment of the type Rig writes for it, so a field of `typedef long long ll4 __attribute__((aligned(4)));`, which Rig writes `ll4 :: s64;`, is aligned to 8, whatever C aligns `ll4` to, and `struct { ll4 y; int i; char a : 2; long long b : 60; }` keeps one `[3]u32`; a field the options file gives a type counts at its size and alignment in C, as `z` does, of a type Rig has none for, which only a type line binds (The options file, below). An anonymous member counts at the alignment Rig would give it, and is split when the struct holding it would be refused otherwise; one that struct still lays out as C does is left as it is: `struct { int x; struct { short s; char a : 2; int b : 20; }; }`'s member keeps one `_bitfields_0: [3]u16;`, at byte 4 in Rig too, where `struct { short t; struct { short s; char a : 2; int b : 20; }; }`'s is split. Under `#pragma pack(2)`, Linux's C puts `struct { char c; char a : 6; char b : 6; short d : 4; }`'s `b` across bytes 1 and 2, so `d`'s `short` at byte 2 starts before `b` ends: nothing is cut, the run from byte 1 is a `[3]u8`, aligned to 1, and the layout check refuses the struct, aligned to 2 in C.

A bit-field that shares its storage with the field before it, as Linux's C puts `unsigned a : 3;` after a `char c;` in the `unsigned`'s bytes the `char` begins, makes a run that Rig aligns as its elements, where C aligns that storage as the bit-field's type. When that changes the struct's size, its alignment or a field's offset, as for `struct { char c; unsigned a : 3; }`, 4 bytes aligned to 4 in C, whose `_bitfields_0: [3]u8` Rig aligns to 1, the layout check (below) says so, and the struct is skipped with the options file: on Linux, splitting can't bind it either, as `a`'s unit, the `unsigned` at byte 0, begins where `c` does, before the run, where no field of Rig's for it can start. Otherwise it binds, as `struct { int x; char c; unsigned a : 3; }` does, which `x` aligns to 4 in Rig too. Windows' C never puts a bit-field in the storage of a field that isn't a bit-field, or of a bit-field whose type has another size, so there both structs bind. Nor can a struct be bound whose field C puts in the storage of the bit-field before it, as Linux's C puts `struct { short s; char a : 2; int b : 20; char z; }`'s `z` at byte 7, in `b`'s `int`, which aligns the struct to 4: a split piece ends where the next field starts, so `b`'s is a `[3]u8`, and the layout check refuses the struct, aligned to 2 in Rig. On Windows, `z` is at byte 8, and the struct binds.

**Enums.** A C enum is `NAME :: enum T { MEMBER :: VALUE; ... }` (section 3.18), each member with its value, and right after it each member again as an untyped constant, `MEMBER :: VALUE;`, as C's members are names of the file's scope, which a program passes where C takes an `int`. `T` comes from the values: when clang's integer type for the enum is of 32 bits, `s32` when every value fits in an `int`, `u32` when one doesn't; when it is of another size (an enum with a fixed type, `enum : unsigned char`, or a packed or 64-bit one), that type's Rig type, which C's layout and calls need, and `u8` for a fixed type `_Bool`, whose `true` is `1`. So an enum whose values all fit in an `int`, as raylib's do, has the same type on both systems, though clang gives raylib's enums `int` on Windows and `unsigned int` on Linux, which pass alike. One with a value from 0x80000000 up differs: on Linux it is `enum u32`, with that value, while on Windows, whose C makes every such enum an `int`, the value is wrapped into an `int`'s range, `-2147483648`, and the enum is `enum s32`. A typedef of an enum names it as a struct's typedef does, `typedef enum { ... } KeyboardKey;` being `KeyboardKey :: enum s32`; an enum with no name and no typedef is its constants alone, and a field or parameter of its type is of the enum's type `T`, as chosen above (`s32` when every value fits in an `int`), even when the enum is skipped. Such an enum is named by its first member where it is said to be skipped, `enum { A, ... }`. An enum whose integer type Rig has none for (above, **Numbers**) is skipped, and what uses it with it: by the enum's name, `it uses 'E', which is skipped`, or, for one with no name, which is written as its type, by its type's own reason, `'__int128', which Rig has no type for`.

**Functions.** A function is a foreign procedure, `NAME :: (PARAMS) -> RESULT #foreign LIBRARY;` (section 7.6), with no `->` when it returns `void`, and, after the library when its Rig name differs from it, the name the library exports it by: its C name, or the name an asm label gives it, as symbol versioning and compatibility shims do, `int foo(int x) __asm__("foo_v2");` being `foo :: (x: s32) -> s32 #foreign raylib "foo_v2";`, or `#pragma redefine_extname foo foo_v2` gives it, so the function C calls is the one Rig calls. On macOS a C function's symbol is its name after a `_`, which Rig puts before a `#foreign` name too, so a label there is written without its first `_`: `__asm__("_foo_v2")` is `"foo_v2"`. A parameter of an array type is a pointer to its element, as C passes it. `int f(void)` and `int f()` both take nothing. A variadic function takes `..` last, `TextFormat :: (text: *u8, ..) -> *u8 #foreign raylib;`; one that takes only C's `...`, with no parameter before it, is skipped: `it takes only C's '...', and Rig needs a parameter before it`. A pointer to a function is a `#c_call` procedure type (section 3.15), with its parameters' names when C names every one, `(level: s32, text: *u8) -> bool #c_call`, and without otherwise, `(s32, *u8) #c_call`, at every level, a parameter's own function pointer and the one a function pointer returns each by its own: `typedef void (*H)(int a, void (*cb)(int x));` is `H :: (a: s32, cb: (x: s32) #c_call) #c_call;`; a typedef of one is an alias, written `NAME :: #type (s32, *u8) #c_call;` when its parameters have no names, which `#type` makes a type, and so is a typedef of a pointer to one or of an array of them, `typedef void (**PP)(int);` being `PP :: #type *((s32) #c_call);`. A procedure type a function returns, or a pointer or an array holds, is in parentheses: `pick :: (which: s32) -> ((s32) -> s32 #c_call) #foreign lib;`, `*((s32) -> s32 #c_call)`. Rig's `#c_call` procedure types take no `..`, so a pointer to a variadic function is skipped: `a pointer to a variadic function, which a #c_call procedure type can't be`. These are skipped too, each with its reason:

- a function or a function pointer that takes or returns C's `va_list`, which Rig can't pass: `it takes a va_list`, `it returns a va_list`; a `va_list` anywhere else, in a struct's field or in a field's function pointer, `'va_list', which Rig has no type for`;
- a `static` or `inline` function, which the library doesn't export: `an inline function, which the library doesn't export`;
- a function named `main`, `'main' is where a Rig program starts`, or starting with `__rig_`, `names starting with __rig_ are the compiler's own` (section 7.6);
- a function of another calling convention than the system's C one (`__vectorcall`, `__attribute__((ms_abi))` on Linux): `its calling convention isn't C's`;
- an overloadable function, `__attribute__((overloadable))`, which the library exports by the name clang mangles as C++'s, and which C has no way to write: `an overloadable function, which the library exports by a mangled name`; and a function whose asm label holds a control byte, which no string literal of Rig's holds: `its asm label is a string Rig's literals can't write`; and, for macOS, one whose asm label doesn't start with a `_`, a symbol no `#foreign` name can give: `its asm label doesn't start with '_', as every C symbol Rig calls on macOS does`;
- a variable: `a variable; Rig binds C's functions, not its variables`;
- a function or a function pointer that passes, as a parameter or its result, a struct or union the header declares but doesn't define (`struct Inc;`), which has no size C could pass it with, by value: `it passes 'Inc', a struct the header doesn't define, by value`; or an empty one, whose fields, if any, hold nothing, `struct E {};`, `struct Z { int a[0]; };` (an array of none, an empty struct, a bit-field of 0 bits), which Rig writes as a struct of size 0, whatever C's size, which no foreign procedure passes, and for a System V target (Linux's, or one `--target` names) one of up to 16 bytes whose other fields are unnamed bit-fields, `struct B { int : 3; };`, which System V's C passes as nothing where Rig would pass their bytes (a bigger one System V passes in memory, as Rig does, and Windows' C passes them, as Rig does, so there it is passed), and for arm64's (macOS's), one of any size, which its C passes as nothing: `it passes 'E', an empty struct, by value` (GNU C makes `E` and `Z` of size 0, which Rig's are too, so on Linux the struct is bound; Windows' C makes each of 4 bytes, which the layout check, below, says); or one that holds an empty one among other fields, at any depth, in an array or in an anonymous member, `struct HX { struct E e; int x; };`, which no foreign procedure passes either: `it passes 'HX', which holds 'E', an empty struct, by value`, `it passes 'HN', which holds an empty anonymous struct, by value` (on Linux the struct is bound; on Windows the layout check says it, its `E` of 4 bytes in C); or, for a System V target, one of up to 16 bytes that System V's C passes without its unnamed bit-fields, otherwise than Rig would: C passes each eightbyte by what it holds, unnamed bit-fields ignored, where Rig counts a run of bit-fields' bytes as an integer's, so in `struct F { float f; int : 32; };` C passes `f` in a float register and not the bit-field's bytes, where Rig would pass all 8 in an integer one: `it passes 'F', which System V's C passes without its unnamed bit-fields, by value`, and so for a struct or union that holds one, by its own name (an eightbyte that a named bit-field or an integer shares C passes as an integer too, as Rig does, and Windows' C passes a struct by its size alone, so there it is passed); or, for arm64's, one that is up to 4 floats of one type to its C, which ignores a member of unnamed bit-fields alone and a bit-field of 0 bits, where Rig would pass that member's bytes as an integer's: `union U { float f; struct { int : 32; } b; };` goes in a float register, and `it passes 'U', which arm64's C passes without its unnamed bit-fields, by value` (that C passes `F` in an integer register, as Rig does, so there it is passed);
- a struct or union that holds two structs or unions by name, as Microsoft's C allows (**Structs and unions**, above), whose fields, under the names they are written with, have a name in common, as two runs of bit-fields' `_bitfields_0`, which it would declare twice: `its anonymous members 'tagA' and 'tagB' both have '_bitfields_0'`;
- a name that isn't an identifier of Rig's (section 2.5), as clang allows a `$` in one: `'a$b' isn't a Rig name`, and a struct's or union's whose field's name isn't, `its field 'x$y' isn't a Rig name`, or an enum's whose member's isn't, `its member 'café' isn't a Rig name`;
- whatever uses a skipped declaration, by its type, a parameter's, a field's or a compound literal's: `it uses 'TraceLogCallback', which is skipped`.

**Macros' constants.** A macro that is a constant is `NAME :: VALUE;`, untyped, as Rig's literals are (section 3.12), but for a compound literal, which is typed by its struct. An integer is written in decimal, with a `-` when it is negative, `BIGV :: 18446744073709551615;`. A float is written as the shortest of C's `%.1g` to `%.9g` for a `float`, `%.17g` for a `double`, that reads back as the same value, with `.0` added when it has neither a `.` nor an exponent: `PI :: 3.1415927;`, `100.0`, `1e-05`; an infinite one or a NaN, which Rig can't write, is skipped, `a float Rig can't write`. A string is a Rig string literal (section 2.10), `\n`, `\t`, `\r`, `\\` and `\"` escaped and every other byte from 0x20 up as it is, its UTF-8 included; one with another byte below 0x20 is skipped, `a string Rig's literals can't write`. A compound literal is `T.{V1, V2, ...}`, a struct field's own `{ ... }` as `.{ ... }` and an array field's as `.[ ... ]`: `NESTED :: Rect.{.{1, 2}, .{3, 4}};`.

**One file for each system.** For a header whose types don't depend on the system, the bindings are the same on every system. `rig bindings` writes those of the system it runs on, unless `--target` names another (below). A header whose bindings differ between Windows and Linux (a `long`, which is 4 bytes on Windows and 8 on Linux, as raylib 6.2's `long GetFileModTime(const char *fileName);` returns; a `wchar_t`; an enum with a value from 0x80000000 up, which Windows' C makes a negative `int`; a system header's struct) is bound for each, into a file for each, which a module loads by the system it is built for (section 4.9). From `struct Sizes { long l; int i; };`, `rig bindings` writes `Sizes :: struct { l: s32; i: s32; }` on Windows and `Sizes :: struct { l: s64; i: s32; }` on Linux, after their comments:

```rig file=sizes_windows.rig
Sizes :: struct {
    l: s32;
    i: s32;
}
```

```rig file=sizes_linux.rig
Sizes :: struct {
    l: s64;
    i: s32;
}
```

```rig fragment
sizes :: #library "lib/sizes";

#if OS == .WINDOWS {
    #load "sizes_windows.rig";
} else {
    #load "sizes_linux.rig";
}
```

macOS's are Linux's, so a module loads one file for both, unless the header passes a struct or a union with unnamed bit-fields by value, which each system's C does its own way (Functions, above), gives a function an asm label, or uses a system header's types: then macOS has a file of its own, loaded under `#if OS == .MACOS`.

One system writes every file. The words after `--` are clang's, and `--target` among them names the system clang reads the header for, `--target=x86_64-pc-linux-gnu`, `--target=x86_64-pc-windows-msvc` or `--target=arm64-apple-macos14.0`: what the header means is clang's, so the bindings written are that system's, the same bytes on every system, with the words in the header comment's `clang arguments:` line. The rules of its calling convention follow it too: what is skipped for passing a struct by value as System V's C would pass it otherwise (above) is skipped for a Linux target, on Windows and macOS as well. With `-nostdlibinc` too, no system's own headers are read, only clang's, beside `rig`, so the other system's headers needn't be installed. That is how the raylib module's three files are written, and checked, on each system (section 10.11):

```text
rig bindings raylib.h -o raylib_windows.rig --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-windows-msvc
rig bindings raylib.h -o raylib_linux.rig --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-linux-gnu
rig bindings raylib.h -o raylib_macos.rig --library raylib --options raylib.options -- -nostdlibinc --target=arm64-apple-macos14.0
```

**The options file.** `--options FILE` names a file of lines that change what is written: what is left out, the Rig type of a function's parameter or result or of a struct's field, and the Rig name of a declaration. It is read before the header is, line by line, as `rig.lock` is (section 10.9): its words are separated by spaces and tabs, a carriage return before a line break is ignored, a UTF-8 byte-order mark at its start is skipped, and a blank line, or one whose first word starts with `#`, is a comment. Its grammar is Appendix A.5's:

```text
# raylib's options
skip TraceLog
skip struct rAudioBuffer
type IsKeyDown.key KeyboardKey
type GetKeyPressed.return KeyboardKey
rename CloseWindow close_window
rename struct stat stat_t
```

- `skip NAME` leaves out every declaration and macro of that C name, a struct's, union's or enum's tag among them; `skip struct NAME` (or `union`, `enum`) only the struct, union or enum of that tag. What is left out is listed in the header comment, `TraceLog: skipped by raylib.options:2`, the options file by its file name, and whatever uses it is skipped, as for any skipped declaration: `it uses 'TraceLog', which is skipped`. A struct written under its typedef's name, `typedef struct Pair_s { ... } Pair_t;` being `Pair_t :: struct`, is skipped by that name, `skip Pair_t`, as the layout check's messages (below) say. A typedef left out because it names Rig's own type of its name, or `void`, is listed when it is skipped, and what uses it is skipped too. An enum's member can't be left out of its enum alone: `rig: error: raylib.options:4: 'KEY_A' is an enum member, which skip can't leave out alone; skip its enum`.
- `type FUNC.PARAM TYPE` writes a function's parameter with the Rig type `TYPE` in place of C's, the parameter named by its C name, or as `argN`, `N` its place from 1, when C leaves it unnamed and no parameter's C name is `argN` (in `void f(int, int arg1);`, `f.arg1` is the second); `type FUNC.return TYPE` writes the function's result so, and `type STRUCT.FIELD TYPE` a struct's or a union's field, the struct named by its tag or by a typedef's name, the field by its C name, an anonymous member's field too (one of a struct held by its name, Microsoft's way, above, is that struct's own, and its type is written wherever that struct's fields are). `TYPE` is one Rig type written without white space, `*Color`, `[4]u8`, `(level:s32,text:*u8)->bool#c_call`: its brackets and parentheses match, and a `,` or a `:` is only inside its parentheses, so it can't reach past its place in the text, as `s32,y:s32` would, adding a parameter: `rig: error: raylib.options:5: 's32,y:s32' isn't one Rig type, as in *Color or [4]u8`. It is written as it is, so it can name the bindings' own types: `type IsKeyDown.key KeyboardKey` writes `IsKeyDown :: (key: KeyboardKey) -> bool #foreign raylib;`, which a program calls as `IsKeyDown(.KEY_A)`; a result that is a procedure type is written in parentheses, as C's is. The parameter, result or field then has none of its C type's reasons to be skipped, and needs none of a system header's types: `type SetTraceLogCallback.callback *void` binds a function whose C parameter is a pointer to a function that takes a `va_list`. A result of `void` and a bit-field, which has no field of its own (above), can't be given a type. The layout check (below) says when a type isn't of its C type's size and kind.
- `rename NAME RIG_NAME` gives the declarations of that C name the Rig name `RIG_NAME`: a function, which keeps its C name as its `#foreign` string, `close_window :: () #foreign raylib "CloseWindow";`, a struct, union, enum or typedef, whose uses are written with the new name (but a typedef that names `void`, which Rig writes as `void` itself, has no name of its own to give: `rig: error: raylib.options:6: 'GLvoid' names void, which Rig writes as itself, so it can't be renamed`), a macro, or an enum's member, in its enum and as its constant; `rename struct NAME RIG_NAME` (or `union`, `enum`) renames only the struct, union or enum of that tag. A struct written under its typedef's name takes the typedef's rename, `rename Pair_t Pair`, or its own, `rename struct Pair_s Pair`; renamed both ways, to two names, `rename struct Pair_s Pair` and `rename Pair_t PairT`, it is written under its own, `Pair :: struct`, and the typedef as an alias of it, `PairT :: Pair;`, so each rename is written. A typedef left out because its struct is written under its name, `typedef struct A B;` once `rename struct A B` names the struct `B`, is listed when it is skipped and the struct isn't, and what uses it is skipped. `RIG_NAME` is an identifier, and not one Rig keeps for itself, `main` or one starting with `__rig_`, as `--library`'s name may not be: `rig: error: raylib.options:6: 'context' is a Rig keyword; a name needs another`. So two declarations that would have one name are parted, `rename struct stat stat_t`, and a name Rig would give a trailing `_` can be chosen.

A line without a tag is for every declaration of its C name but one that a line with a tag is for, whatever their order: `rename stat file_stat` and `rename struct stat stat_t` name C's function `file_stat` and its struct `stat_t`. The file's own mistakes are said before the header is read, the first of them, with the file's name as given and the line, status 1, and nothing is written:

```text
rig: error: raylib.options:3: unknown option 'skp'; the options are skip, type and rename
rig: error: raylib.options:3: 'skip' takes one C name, as in skip TraceLog
rig: error: raylib.options:3: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey
rig: error: raylib.options:3: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window
rig: error: raylib.options:3: 'close-window' isn't a Rig name
rig: error: raylib.options:3: 'TraceLog' is skipped on line 2 already
```

The last is a second line for one target: one C name, with its tag if it has one, skipped or renamed, or one `FUNC.PARAM` given a type. Once the header is read, the first line, in the file's order, whose target the header lacks is said, status 1, and nothing is written: a name it doesn't declare, a parameter or a field its function or struct hasn't, a declaration of another kind than the line's tag or `FUNC.return` says, or a type line's name that isn't a function's, a struct's or a union's:

```text
rig: error: raylib.options:3: raylib.h declares no 'IsKeyDwn'
rig: error: raylib.options:3: 'IsKeyDown' has no parameter 'ky'
rig: error: raylib.options:3: 'Color' has no field 'alpha'
rig: error: raylib.options:3: 'IsKeyDown' is a function, not a struct
rig: error: raylib.options:3: 'Color' is a struct, not a function
rig: error: raylib.options:3: 'KEY_A' is an enum member, not a function, a struct or a union
rig: error: raylib.options:3: 'CloseWindow' returns void, which 'type' can't change
rig: error: raylib.options:3: 'Bits.flag' is a bit-field, which has no field of its own in Rig
rig: error: raylib.options:3: 'Camera3D.up' is given a type on line 2 already
```

The last is a field that two type lines reach by two names, a struct's tag and its typedef's.

**The layout check.** Before anything is written, the text is checked as Rig, by `rig` itself, as part of a program whose main file, beside the output, declares the library, `raylib :: #system_library "raylib";`, `#load`s the output and declares an empty `main`. Its Preload is the one beside `rig`, as `rig build` finds it: when it can't be found or read, `rig bindings` says so as `rig build` would, status 1, and nothing is written. Neither that file nor the output is read from the disk: the main file is made in memory, and the output's text is the one about to be written. The program's project is the output's directory alone, so no `rig.lock` is read. A diagnostic of that check is printed as `rig check` prints it, at its place in the output's name, and then, status 1:

```text
rig: error: the bindings of raylib.h don't check as Rig (above); skip or rename those declarations with the options file
```

Then each type the options file gives a parameter, a result or a field is compared with its C type's size and kind. One of another size, which would pass, return or hold another value than C's, is said, every one, in the header's order, with the options file's line and the C type as C spells it, a parameter's as C passes it (an array's as a pointer), status 1, and nothing is written; the structs' layouts aren't compared then, since a field's own size makes its struct's differ:

```text
rig: error: raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'u8' is 1 byte
```

A parameter or a result of a struct the header declares but doesn't define, passed by value, has no size in C, and no Rig type is passed as C passes it, so it is said so, and its function is to be skipped:

```text
rig: error: raylib.options:6: 'f.s' is 'struct Inc' in C, which has no size; skip it with the options file, as in skip f
```

So is one, for a System V target, of a struct or union that System V's C passes without its unnamed bit-fields, which a function passing it by value is skipped for (Functions, above): `struct F { float f; int : 32; }` goes in a float register. A Rig type with the bit-field's bytes as an integer, of `F`'s size and kinds, `struct { f: float32; pad: u32; }`, goes in an integer one; one with them as a float would go where C passes `F`, but the kind check (below) refuses a float where C has a run of bit-fields; and one without them is too small. For arm64's, whose C passes `F` in an integer register, as Rig does, one is said so, `which arm64's C passes without its unnamed bit-fields`, when it is of unnamed bit-fields alone, which that C passes as nothing, or of floats beside such a struct, which it passes in float registers. For a Windows target, whose C passes a struct by its size, as Rig does, the type is compared as any other:

```text
rig: error: raylib.options:6: 'f.v' is 'struct F' in C, which System V's C passes without its unnamed bit-fields; skip it with the options file, as in skip f
```

A type of its C type's size must also be of its kind, which C passes and holds as its own: an integer, a `bool`, an enum, a pointer or a procedure type where C has an integer, a `_Bool`, an enum or a pointer; a float where C has a float; and an aggregate (a struct, a union, an array, a `string`, a view) where C has a struct or a union, or, for a field, an array. One of another kind, which C passes otherwise (an `int` in an integer register, a `float` in a float one), is said with those of another size, in the header's order, every one, and nothing is written; a type Rig has none for, or a `va_list`, is compared by its size alone:

```text
rig: error: raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'float32' is a float
rig: error: raylib.options:7: 'GetMousePosition.return' is an 8-byte 'Vector2' in C, but 'u64' is an integer
```

An aggregate is compared by its contents too, since C passes a struct by its fields' kinds (System V passes `struct { int a, b; }` in an integer register and `struct { float x, y; }` in a float one): where C has a struct, a struct; where it has a union, a union; and where it has an array, an array of as many elements. A struct's or a union's fields are compared as the bindings write them, an anonymous member as one field and a run of bit-fields as its bytes: Rig's must be as many, each at C's offset, of its size and compared so in turn, a run's bytes being integers, or an array of them; an array's elements are compared so. The first difference is said, at its byte from the start of the parameter, result or field, with what each type has there, `nothing` where one has no field:

```text
rig: error: raylib.options:8: 'DrawText.pos' is an 8-byte 'Point' in C, but 'Vector2' differs from it at byte 0: a 4-byte float where C has a 4-byte integer
rig: error: raylib.options:9: 'Glyph.name' is a 4-byte 'char[4]' in C, but '[2]u16' differs from it at byte 0: a 4-byte array of 2 where C has a 4-byte array of 4
```

Which type of the kind and size, an enum for an `int`, a pointer for a pointer, is the options file's to say.

Then every struct and union written with its fields is compared with clang's own layout of it, so that bindings whose layout differs from C's are never written: its size, its alignment, and the offset of each of its fields, those of its anonymous members included, and of each run of bit-fields' `_bitfields_N` at the byte its run starts at. C can lay a struct out as Rig can't, with `#pragma pack`, `__attribute__((packed))`, a field aligned beyond its type, `__attribute__((aligned(16)))` or Visual C's `__declspec(align(16))`, a bit-field that shares its storage with the field before it, or a field that C puts in the storage of the bit-field before it (`struct { short s; char a : 2; int b : 20; char z; }` on Linux, whose `z` is at byte 7, in `b`'s `int`). Each struct's first difference is said, its size first, then its alignment, then its fields in order, a field by its C name and a run of bit-fields by its first bit-field's, or by its `_bitfields_N` when that one has none; every struct is checked, each that differs said on a line of its own, and nothing is written, status 1:

```text
rig: error: raylib.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed
rig: error: raylib.h's 'Wide' is aligned to 16 bytes in C but 4 in Rig; skip it with the options file, as in skip Wide
rig: error: raylib.h's 'Moved' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as in skip Moved
```

A struct is named as the header comment names it, its typedef's name when it is written under that; one named after its field, `Anon_pos`, goes with the struct it is written after, whose skip the message gives. A struct the header declares but doesn't define, written `struct {}`, has no layout in C to compare.

**Writing.** The whole text is made and checked before anything is written, then written beside the output, as `OUT.tmp-PID`, `PID` the process's id, and renamed over it, so the output is never left half written, and a failure leaves the file that was there as it was. On success `rig bindings` prints nothing and exits with 0. An output it can't write is `rig: error: cannot write 'raylib.rig': MESSAGE`, with the system's reason, status 1.

### 10.11 The raylib module

`raylib`, one of the modules that ship with rig (section 2.14), is raylib 6.2, a C library for games and graphics, with its bindings: `#import "raylib";` opens a window. Its directory, `modules/raylib`, holds:

- `module.rig`, which declares the library and loads the bindings;
- `raylib_windows.rig`, `raylib_linux.rig` and `raylib_macos.rig`, the bindings, written by `rig bindings` (section 10.10);
- `raylib.options`, the bindings' options file, and `raylib.h`, raylib 6.2's own header, byte for byte, which they're written from;
- `lib/`, the libraries;
- `LICENSE`, raylib's zlib licence, `NOTICES`, the notices of the code raylib bundles that asks for them, and `README.md`.

**module.rig** declares, in this order:

- `raylib :: #library "lib/raylib";` (section 7.6), public, so a program may declare raylib's exports the bindings don't have, rlgl's say, `#foreign raylib`;
- under `#if OS == .WINDOWS` (section 4.9), a `#load` of `raylib_windows.rig`, under `#if OS == .MACOS` of `raylib_macos.rig`, and otherwise of `raylib_linux.rig`;
- `#scope_module`, and then, under `#if OS`, the system libraries raylib calls (`#system_library`, and `#system_framework` on macOS), as raylib's own Makefile links them: on Windows `opengl32`, `gdi32`, `winmm`, `user32` and `shell32`; on Linux `GL`, `X11`, `m`, `pthread`, `dl` and `rt`; on macOS the frameworks `Cocoa`, `IOKit`, `QuartzCore`, `CoreVideo` and `OpenGL`. A static raylib needs them, since a static library brings none of what it calls with it. They're the module's own, so a program sees none of them.

**The libraries.** `lib/` holds `raylib.lib`, a static library, and `raylib.dll` on Windows, and `libraylib.a` and `libraylib.so`, whose SONAME is `libraylib.so.620`, raylib's API version, on Linux, and `libraylib.a` and `libraylib.dylib`, whose install name is `@rpath/libraylib.dylib`, on macOS. A program links the static one, as `rig build` links a `#library` by default, and with `--dynamic raylib` (section 10.1) the dynamic one, which is copied next to the program, as `raylib.dll`, `libraylib.so.620` or `libraylib.dylib` (section 10.6). Both are built from raylib's source by `scripts/get_raylib.bat` and `scripts/get_raylib.sh`, which download its `6.2` release, check its SHA-256, and compile its seven sources with the pinned clang, for the desktop, as raylib's Makefile does: GLFW's window, compiled in, and OpenGL 3.3. On Windows they're compiled against the Windows SDK's and the Universal C Runtime's headers, as C built against them is (section 10.6), and `raylib.dll` is linked against Rig's own `ucrtbase.lib` and `kernel32.lib` and import libraries made from the system's DLLs. So a raylib program needs nothing of Visual Studio or the Windows SDK, statically or dynamically linked: the libraries need only the system's DLLs, `ucrtbase.dll` and `kernel32.dll` among them. On Linux `libraylib.so` needs `libX11.so.6`, `libm.so.6` and `libc.so.6`. On macOS they're compiled for Apple Silicon and macOS 14, against the SDK of Apple's Command Line Tools, and `libraylib.dylib` needs only the system's frameworks and libraries. The release archives carry `lib/`; in a checkout of Rig's repository, the scripts make it, and git ignores it.

**Running a window.** GLFW loads OpenGL when a window opens, not when the program starts. A window needs an OpenGL 3.3 driver, and on Linux an X server; `IsWindowReady()` says whether `InitWindow` opened one. On Linux a raylib program needs `libX11.so.6` and `libGL.so.1` to start, window or not, since it names every system library the module declares (section 10.6): Debian's and Ubuntu's `libx11-6` and `libgl1`. Sound is loaded the same way: on Linux `InitAudioDevice` loads ALSA's `libasound.so.2` or PulseAudio's `libpulse.so.0` to be heard. Without either, raylib plays to a silent device instead, and `IsAudioDeviceReady()` is still true. On macOS a window needs a user logged in at the Mac's screen and a display that isn't asleep, since GLFW finds no monitor otherwise; the OpenGL is macOS's own, and the sound its CoreAudio.

**#run and rig check.** A `#run` calls raylib's functions through the dynamic library, whether the program links it statically or not (section 7.6): those that need no window, `ColorToHSV` say, since a `#run` that opened one would open it while compiling. `rig check` reads no library file unless a `#run` calls raylib.

**The bindings** are `raylib.h`'s, written on any system for each with `--target` (section 10.10, **One file for each system**), with `raylib.options`, which holds only comments. They differ only in their comments and in `GetFileModTime`, whose C `long` is `s32` in `raylib_windows.rig` and `s64` in `raylib_linux.rig` and `raylib_macos.rig`. The module's README has the commands; `bin/run-tests` runs them on every system and fails when what they write isn't the committed files, byte for byte, but for the version on the first line, which a release changes. A program that keeps `GetFileModTime` as a value writes its type for each system, since a procedure type converts to no other (section 3.15):

```rig fragment
#import "raylib";

// The time a file was last changed, an s64 on every system.
modified :: (path: *u8) -> s64 {
    #if OS == .WINDOWS {
        mod_time: (*u8) -> s32 #c_call = GetFileModTime;
    } else {
        mod_time: (*u8) -> s64 #c_call = GetFileModTime;
    }
    return mod_time(path);
}
```

**Another raylib.** A project's own `modules/raylib`, or a library its lock names `raylib`, takes the place of rig's, as any module of rig's but Preload (section 2.14).

**Licence.** raylib is under the zlib licence, in `LICENSE`, which goes wherever the module goes, the release archives included. The libraries also hold code raylib bundles under licences of its own, some of which, the MIT licence among them, ask that their notice go with every copy, a program that links raylib included: `NOTICES` has them, and goes with `LICENSE`.

```rig fragment
#import "raylib";

draw_frame :: (x: s32) {
    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawRectangle(x, 10, 32, 64, RED);
    DrawText("Hello from Rig", 10, 90, 20, DARKGRAY);
    EndDrawing();
}
```

## Appendix A: Grammar

This appendix is the complete syntax of Rig, taken from the parser, and, in A.5, that of `rig bindings`' options file, which isn't Rig. It uses Extended Backus-Naur Form:

| Notation | Meaning |
|---|---|
| `Name = ... .` | a production, ended by `.` |
| `A B` | `A` followed by `B` |
| `A \| B` | `A` or `B` |
| `[ A ]` | `A` or nothing |
| `{ A }` | `A` any number of times, including none |
| `( A )` | grouping |
| `"x"` | the token `x` |
| `a … b` | any character from `a` to `b` |

Productions with capitalised names are syntax, over tokens; productions with lowercase names are lexical, over characters, and white space and comments may not appear inside them (section 2.3). A.5's are over the options file's words and lines instead (A.5).

### A.1 Lexical grammar

```ebnf
identifier  = letter { letter | digit } .            (not a keyword)
letter      = "A" … "Z" | "a" … "z" | "_" .
digit       = "0" … "9" .
hex_digit   = digit | "a" … "f" | "A" … "F" .

int_lit     = decimal_lit | hex_lit | binary_lit .
decimal_lit = digit { digit | "_" } .
hex_lit     = "0x" { hex_digit | "_" } .             (at least one hex_digit)
binary_lit  = "0b" { "0" | "1" | "_" } .             (at least one of "0" and "1")

float_lit   = decimal_lit "." digit { digit | "_" } [ exponent ]
            | decimal_lit exponent .
exponent    = ( "e" | "E" ) [ "+" | "-" ] digit { digit | "_" } .

string_lit  = `"` { string_char | escape } `"` .
string_char = any byte but `"`, `\`, a line feed, and a carriage return before a line feed .
escape      = `\n` | `\t` | `\r` | `\0` | `\\` | `\"` .

directive   = "#" letter { letter | digit } .
```

A number literal may not be followed directly by a letter or a digit (section 2.8). The keywords are listed in section 2.6, the operators and punctuation in section 2.12; the longest token is always taken, except that a `*` right after a `.` is a token by itself (section 2.4).

### A.2 Declarations

```ebnf
File           = { TopLevel } .
TopLevel       = ProcDecl | OperatorDecl | StructDecl | TaggedDecl | EnumDecl | ConstDecl | AliasDecl | VarDecl
               | LoadDecl | ImportDecl | LibraryDecl | RunDecl | IfDirective | ScopeDirective .
LoadDecl       = "#load" string_lit ";" .
ImportDecl     = [ identifier "::" ] "#import" string_lit ";" .
LibraryDecl    = identifier "::" ( "#library" [ "," identifier ] | "#system_library" | "#system_framework" ) string_lit ";" .
ScopeDirective = "#scope_module" | "#scope_file" | "#scope_export" .
RunDecl        = "#run" ( Block | Expression ";" ) .
IfDirective    = "#if" Expression Block [ "else" ( Block | IfDirective ) ] .

ProcDecl       = identifier "::" Signature ( { "#c_call" | "#no_abc" | "#test" } [ "#modify" Block ] Block
                                            | "#foreign" identifier [ string_lit ] ";" | "#compiler" ";" ) .
Signature      = "(" [ Params ] ")" [ "->" Results ] .
Results        = Type { "," Type } | "(" Type { "," Type } ")" .
Params         = Param { "," Param } [ "," ".." ] .
Param          = [ "using" ] [ "$" ] identifier ":" [ ".." ] Type [ "=" Expression ] .

OperatorDecl   = "operator" OverloadOp "::" Signature { "#no_abc" | "#symmetric" } [ "#modify" Block ] Block .
OverloadOp     = "+" | "-" | "*" | "/" | "%" | "&" | "|" | "^" | "<<" | ">>" | "==" | "!=" | "<" | "<=" | ">" | ">="
               | "~" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .

StructDecl     = identifier "::" ( "struct" [ "(" StructParam { "," StructParam } ")" [ "#modify" Block ] ] | "union" )
                 "{" { FieldDecl } "}" .
StructParam    = identifier ":" Type .
FieldDecl      = [ "using" ] identifier ":" Type ";"
               | ( "struct" | "union" ) "{" { FieldDecl } "}" ";" .
TaggedDecl     = identifier "::" "union" "#tagged" [ identifier ] "{" { identifier ":" Type ";" } "}" .

EnumDecl       = identifier "::" ( "enum" | "enum_flags" ) [ identifier ] "{" { MemberDecl } "}" .
MemberDecl     = identifier [ "::" Expression ] ";" .

ConstDecl      = identifier "::" Expression ";" .
AliasDecl      = identifier "::" ProcType ";" .
VarDecl        = identifier ":" Type [ "=" ( Expression | "---" ) ] ";"
               | identifier ":=" Expression ";" .
MultiVarDecl   = identifier "," identifier { "," identifier } ":=" Expression ";" .

Type           = "*" Type
               | "[" Expression "]" Type
               | "[" "]" Type
               | "[" ".." "]" Type
               | ProcType
               | TypeName
               | TypeName "(" [ TypeArgument { "," TypeArgument } ] ")"
               | "$" identifier .            (only in a Param's Type: section 7.11)
TypeName       = identifier | QualifiedName .
QualifiedName  = identifier "." identifier .
TypeArgument   = Type | Expression .
ProcType       = "(" [ ProcParam { "," ProcParam } ] ")" [ "->" ProcResults ] [ "#c_call" ] .
ProcParam      = [ identifier ":" ] [ ".." ] Type .
ProcResults    = Type | "(" Type { "," Type } ")" .
```

After `::`, a `(` followed by `)`, by `..`, by `using`, by `$`, or by an identifier and `:` or `:=`, begins a `Signature`; any other `(` begins a `ConstDecl`'s expression. A `Signature` that reaches its `;`, outside parentheses and brackets, before any `{`, any directive but `#c_call`, the next declaration (an identifier that starts a line, followed by `::`) or the end of the file, and that begins as above or whose `)` is followed by `->` (`(int) -> int`), is an `AliasDecl`, at the top level and in a body: a procedure type's alias, read as a `ProcType` (section 3.22). A `ConstDecl` whose `Expression` names a type is an alias too (section 4.2). A `Param`'s `=` and its default value come after its type: `name := value` as a parameter is `a parameter needs its type, as in n: int = 0`, at the `:=`. A `ProcParam` has no `=`: `a procedure type can't have default values`, at the `=`. Where a default value may be is section 7.2's. C's bare `..` in a `Signature` anywhere but last is `'..' must be the last parameter`, and one with no parameter before it `'..' needs a parameter before it, as in (format: *u8, ..)`. A `..` before a parameter's type is on one `Param` of a `Signature` at most, any one of them: on a second it is `a procedure takes at most one '..' parameter`; where a default value may be beside it is section 7.2's. In a `ProcType` it is allowed only on the last `ProcParam`: on any other it is `'..' must be the last parameter`. A `ProcType` has no bare `..` (`a procedure type can't take '..': a procedure that takes C's '..' can't be a value`). A `"$" identifier` `Type`, a type parameter's declaration, is part of a `Param`'s `Type` only, at any depth in it but an array's count, a `ProcType`'s `ProcParam`s and results inside it included: in any other `Type` it is `'$' declares a type parameter only in a procedure's parameter, as in max :: (a: $T, b: T) -> T`, at the `$` (section 7.11). `ProcDecl`, `OperatorDecl`, `StructDecl`, `TaggedDecl`, `EnumDecl`, `LoadDecl`, `ImportDecl` and `RunDecl` appear only at the top level, where an `IfDirective`'s `Block`s hold `TopLevel`s in place of `Statement`s, so they appear in a top-level `IfDirective`'s branches too (section 4.9). A `ScopeDirective` appears only at a file's own top level, not in such a branch, for now (`#scope_file can't be in an #if's branch, for now`), and anywhere else is `#scope_file can only be at the top level` (section 2.7). An `ImportDecl` with an identifier is a named import, its `#import` the declaration's start for its messages (section 2.14). In a `LibraryDecl`, the identifier after `,` is `dynamic`, and a `LibraryDecl` appears only at the top level, a top-level `IfDirective`'s branches included: it declares a C library, named after `#foreign` (sections 2.7, 7.6). After `else`, an `IfDirective` takes a `Block` or another `IfDirective`, never an `IfStmt` (`an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }`). A program is the `File` of its main file and of every file a `LoadDecl` names (section 2.13), and of the `module.rig` of Preload, which every program imports, and of every module an `ImportDecl` names (section 2.14); a `RunDecl`'s `Block` is a procedure's body (section 7.8). An `OperatorDecl` declares no name; its `Signature` is read as a `ProcDecl`'s, its `Param`s restricted by section 7.13, and `#no_abc` and `#symmetric` each appear at most once (`'#symmetric' is written twice`); `#symmetric` on a `ProcDecl` is `#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }`, and `#c_call`, `#foreign`, `#compiler` or `#test` on an `OperatorDecl` is `an operator takes no '#c_call'` (section 7.13). After `operator`, a `:`, `:=`, `::` or `=` is `'operator' is a keyword; it starts an operator's declaration, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }` (section 2.6). In a `ProcDecl`, `#c_call`, `#no_abc` and `#test` each appear at most once (`'#c_call' is written twice`, `'#test' is written twice`), and none with `#foreign` or `#compiler`: `#c_call` there is `a foreign procedure is C's already: it takes no '#c_call'` (`a #compiler procedure is the compiler's: it takes no '#c_call'`), `#no_abc` `expected '{', found directive`, and `#test` `a test has a body: it takes no '#foreign'` (`'#compiler'`); an operator takes no `#test` either (section 2.7). Only a file of one of the modules that ship with rig may declare a `#compiler` procedure (sections 2.14, 7.9).

In a `Type`, a `TypeName` followed by `(` is an instance of a generic struct (section 3.23), whose `TypeArgument` is a `Type` when it starts with `*`, `[` or `$`, or is an identifier, with or without its own `(` and `)`, or a `QualifiedName` with its own, followed by `,` or `)`, and an `Expression` otherwise, `size_of(...)` and `type_info(...)` among them, and a `QualifiedName` without its `(` and `)`, `J.Key` read as `Mode.B` is. A `QualifiedName` is a module's type, reached through a named import's name (section 2.14). An empty list is counted as any other is: `Map()` is `'Map' takes 2 arguments, but 0 were given`. A `StructParam` is a name and its type, with no `$`, `using`, `..` or default value, and a `StructDecl` that has parentheses has a `StructParam` in them; a `union` has none (section 3.23). A `#modify` `Block` is a generic's only: a `ProcDecl` whose `Signature` declares a type or constant parameter (a `$`), or a `StructDecl` with `StructParam`s; on any other, or after `union`, it is `#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { ... }`, and a second is `'#modify' is written twice` (section 7.12).

In `Results` and `ProcResults`, a `(` whose `)` is followed by `->` begins a `ProcType`, the one result; any other `(` there begins the parenthesized list. A `#c_call` after a `ProcType` belongs to the innermost `ProcType` that ends there. At the top level, a name followed by `:` and a `(` is a `VarDecl` with a `ProcType` when its `=` or `;` comes, outside parentheses and brackets, before a `{`, a directive other than `#c_call`, `#load`, `#import`, `#run`, `#if` and the `ScopeDirective`s, the next declaration (an identifier that starts a line, followed by `::`) or the end of the file. A `#load`, an `#import`, a `#run`, an `#if` or a `ScopeDirective` reached first begins the next declaration, so the `VarDecl` is missing its `;`. Otherwise it is taken for a `ProcDecl` with its `::` mistyped (`expected '::', found ':'`).

### A.3 Statements

```ebnf
Block           = "{" { Statement } "}" .
Statement       = VarDecl | ConstDecl | AliasDecl | MultiVarDecl
                | Assignment | MultiAssignment
                | ReturnStmt | Block | IfStmt | IfDirective | WhileStmt | ForStmt
                | "break" ";" | "continue" ";" | DeferStmt | PushContextStmt
                | Expression ";" .

Assignment      = Expression AssignOp Expression ";" .
AssignOp        = "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
MultiAssignment = Expression "," Expression { "," Expression } "=" Expression ";" .

ReturnStmt      = "return" [ Expression { "," Expression } ] ";" .
IfStmt          = "if" Expression Block [ "else" ( Block | IfStmt ) ]
                | "if" [ "#complete" ] Expression "==" "{" { Case } "}" .
Case            = "case" [ Expression ] ";" { Statement } [ "#through" ";" ] .
WhileStmt       = "while" Expression Block .
ForStmt         = "for" [ "*" ] [ identifier ":" ] Expression [ ".." Expression ] Block .
DeferStmt       = "defer" Statement .
PushContextStmt = "push_context" Expression Block .
```

A statement that starts with an identifier followed by `:`, `:=` or `::` is a declaration; one that starts with identifiers separated by commas and then `:=` is a `MultiVarDecl`. Otherwise a statement that starts with an expression is an `Assignment` when an assignment operator follows the expression, a `MultiAssignment` when a `,` does, and an expression statement when `;` does. In `IfStmt`, `IfDirective`, `WhileStmt`, `ForStmt` and `PushContextStmt`, the `{` of the block ends the expression before it. An `IfStmt` whose expression is followed by `"==" "{"` is a switch (section 6.14): a `Case`'s statements end at the next `case` or the `}`, a `"#through" ";"` is only a `Case`'s last statement and never in the last `Case`, a `"case"` or a `"#through"` starts no `Statement`, and a switch takes no `else`. `IfDirective` is the rule of A.2, its blocks holding statements here. In `ForStmt`, an identifier followed by `:` right after `for` (or `for *`) names the iterator. A `DeferStmt`'s `Statement` is not a declaration (`VarDecl`, `ConstDecl`, `AliasDecl` or `MultiVarDecl`), and a `DeferStmt` appears only in a body, never at the top level (section 6.12), as a `PushContextStmt` does (section 6.13).

### A.4 Expressions

```ebnf
Expression    = Unary { BinaryOp Unary } .
BinaryOp      = "||" | "&&"
              | "==" | "!=" | "<" | "<=" | ">" | ">="
              | "+" | "-" | "|" | "^"
              | "*" | "/" | "%" | "<<" | ">>" | "&" .

Unary         = ( "-" | "~" | "!" | "*" | ".." | "#run" ) Unary
              | Cast
              | Postfix .
Cast          = "cast" [ "," "trunc" ] "(" Type ")" Unary .

Postfix       = Primary { Arguments | Index | "." "*" | "." identifier | TypedLiteral } .
Arguments     = "(" [ Expression { "," Expression } ] ")" .
Index         = "[" Expression "]" .
TypedLiteral  = "." StructBody | "." ArrayBody .

Primary       = identifier
              | int_lit | float_lit | string_lit
              | "true" | "false" | "null"
              | "context"
              | "#caller_location"
              | "size_of" "(" Type ")"
              | "type_info" "(" Type ")"
              | "(" Expression ")"
              | "." StructBody
              | "." ArrayBody
              | "." identifier
              | TypeValue .
TypeValue     = "[" [ Expression | ".." ] "]" Type | "#type" Type .

StructBody    = "{" [ Field { "," Field } [ "," ] ] "}" .
Field         = [ identifier "=" ] Expression .
ArrayBody     = "[" [ Expression { "," Expression } [ "," ] ] "]" .
```

Binary operators bind by the levels of section 5.2, loosest first: `||`; `&&`; the comparisons; `+ - | ^`; `* / % << >> &`. Each level associates to the left. An `"=="` followed by `"{"` is never a `BinaryOp`: it ends the `Expression`, however deep, since no `Unary` starts with `"{"`, and only a switch's `IfStmt` reads it (section 6.14). A `TypedLiteral` follows only a `Primary` that is an identifier not in parentheses, which names the literal's type, or such a `Primary` and its `Arguments`, not in parentheses either, which name a generic struct's instance, the literal's type (sections 5.17, 3.23); or such a `Primary` and a `"." identifier`, a `QualifiedName`, `J.Value.{2}`, with or without its `Arguments`, `J.Box(int).{3}`, a module's type (section 2.14). In `Primary`, `size_of` and `type_info` are each an identifier followed by `(`, and `trunc` in `Cast` is an identifier, not a keyword. `#caller_location` is a directive (section 2.7), which the grammar allows wherever a `Primary` goes, and the checker only as a `Param`'s whole default value (section 7.2). A `#run` in `Unary` takes an expression only, never a `Block`, which only a `RunDecl` has (section 7.8). A `..` in `Unary` is a spread, a prefix operator as `-` is, so `..a + b` is `(..a) + b`; the grammar allows it wherever a `Unary` goes, and the checker only as a call's last argument for a `..T` parameter (section 5.10). In a `StructBody` the fields are all named or all unnamed; an `ArrayBody`'s values are never named. A `"." identifier` `Primary` is a member without its enum, `.FREE`; after a `Primary`, `"." identifier` is a member access, an enum's member when the `Primary` is the enum's name (sections 3.18, 5.12). A `"["` starting a `Primary` begins a `TypeValue`, since no expression starts with one (unless section 5.20 refuses it as a C-style array literal), and so does `#type`: a type written where a value goes, which the checker takes only where section 5.20 says; no `TypedLiteral` follows one, as it isn't an identifier.

### A.5 The bindings options file

The options file of `rig bindings` (section 10.10) isn't Rig, and isn't read by the lexer: it is read line by line, as `rig.lock` is (section 10.9), each line's words separated by spaces and tabs, a carriage return before a line break ignored, a UTF-8 byte-order mark at its start skipped, and a blank line, or one whose first word starts with `#`, a comment. Its productions are over those words and lines, not over tokens: `newline` is a line break, a line feed, and `RigType` is one word, which the prose below describes. Its lines are:

```ebnf
OptionsFile = { OptionLine } .
OptionLine  = ( Skip | TypeOption | Rename ) newline .
Skip        = "skip" CName .
TypeOption  = "type" identifier "." ( identifier | "return" ) RigType .
Rename      = "rename" CName identifier .
CName       = [ "struct" | "union" | "enum" ] identifier .
RigType     = a Rig type written without white space, as in *Color or [4]u8 .
```

Each `identifier` has A.1's form, but a C name may be a Rig keyword (`skip context`): the identifiers of a `CName` and those before and after a `TypeOption`'s `.` are C names, and none of them is a tag's keyword, `struct`, `union` or `enum`. The last `identifier` of a `Rename` is a Rig name, which Rig doesn't keep for itself (section 10.10). In a `TypeOption`, `identifier "." identifier` is one word, `IsKeyDown.key`. A `RigType` is one word whose brackets and parentheses match and whose `,` and `:` are inside its parentheses, made of names, numbers, `*`, `.`, `->` and `#c_call`, a `-` or a `>` only as `->`. The last line may end without a `newline`.

## Appendix B: Index of keywords and operators

| Keyword or operator | Meaning | Section |
|---|---|---|
| `break` | leave a loop | 6.9 |
| `case` | a case of a switch; `case;`, its default | 6.14 |
| `cast` | cast, checked or `cast,trunc` | 3.14 |
| `context` | the current context | 7.10, 5.1 |
| `continue` | next iteration | 6.9 |
| `defer` | run a statement when its block is left | 6.12 |
| `else` | alternative of `if` and of `#if` | 6.5, 4.9 |
| `enum` | enum type | 3.18 |
| `enum_flags` | enum type of flags | 3.18 |
| `union` | union type; an anonymous member, `union { ... };`; with `#tagged`, tagged union type | 3.19, 3.20, 4.5 |
| `using` | a field the fields of whose struct are reached as the outer struct's own, or a parameter whose struct's fields its body names directly | 3.21, 2.6, 7.2 |
| `false`, `true` | bool values | 2.11, 3.4 |
| `for` | loop over a range or a sequence | 6.7, 6.8 |
| `if` | conditional; with `x == {`, a switch | 6.5, 6.14 |
| `null` | the null pointer; the null procedure value | 3.5, 3.15 |
| `operator` | an operator for a program's own types | 7.13, 2.6 |
| `push_context` | run a block with another context | 6.13 |
| `return` | return from a procedure | 6.10 |
| `struct` | struct type; an anonymous member, `struct { ... };`; a generic struct, `struct (T: Type) { ... }` | 3.9, 4.5, 3.19, 3.23 |
| `while` | loop on a condition | 6.6 |
| `#foreign` | C procedure | 7.6 |
| `#c_call` | procedure that C can call; its procedure type | 7.6, 3.15 |
| `#no_abc` | no bounds checks in a procedure | 7.7 |
| `#compiler` | a procedure the compiler does (with one exception, section 7.9) | 7.9 |
| `#load` | another file of the program | 2.13 |
| `#import` | a module, rig's or the project's; `J :: #import "json";`, a named import | 2.14 |
| `#library` | a C library of the program's or a module's own, `raylib :: #library "lib/raylib";`; `#library,dynamic`, one linked only through its dynamic file | 7.6, 2.7 |
| `#system_library` | a library of the system, `opengl :: #system_library "opengl32";` | 7.6, 2.7 |
| `#system_framework` | a framework of macOS, `cocoa :: #system_framework "Cocoa";` | 7.6, 2.7 |
| `#scope_module`, `#scope_file`, `#scope_export` | who sees the declarations after it in its file: the module's files, the file alone, or the importers too | 2.14, 2.7 |
| `#run` | code run while compiling | 7.8 |
| `#if` | conditional compilation | 4.9 |
| `#caller_location` | the place of the call leaving out a parameter it is the default value of | 7.2, 2.7 |
| `#complete` | a switch on an enum naming every member's value | 6.14 |
| `#through` | the end of a switch's case, going on into the next case | 6.14 |
| `#tagged` | tagged union | 3.20 |
| `#type` | a type written where a value goes | 5.20, 2.7 |
| `#modify` | code run before each new set of a generic's bindings makes an instance | 7.12, 2.7 |
| `#symmetric` | an operator that also serves its operands swapped | 7.13, 2.7 |
| `#test` | a procedure only `rig test` runs | 7.14, 2.7 |
| `size_of` | a type's size | 5.16 |
| `type_info` | a type's description | 5.19, 3.16, 7.12 |
| `Type` | the type of types, while compiling only; a generic procedure's type parameter, `$T: Type`, and a generic struct's, `K: Type`; a `#modify` block's variables | 3.1, 5.20, 7.11, 3.23, 7.12 |
| `it`, `it_index` | a loop's iterator and index; `it`, a tagged union's switch's case's member | 6.7, 6.8, 3.20, 6.14 |
| `OS` | the system a program is built for, an `Operating_System` | 2.5, 4.9 |
| `Operating_System` | the predeclared enum of the systems a program can be built for, `WINDOWS` and `LINUX` | 2.5, 4.9, 3.18 |
| `array_add`, `array_insert`, `array_pop`, `array_remove_ordered`, `array_remove_unordered`, `array_reserve`, `array_resize`, `array_reset`, `array_free` | a resizable array's built-in procedures | 3.17, 2.5 |
| `+` `-` `*` `/` | arithmetic | 5.3, 5.4 |
| `%` | remainder | 5.4 |
| `&` `\|` `^` | bitwise and, or, exclusive or | 5.5 |
| `<<` `>>` | shifts | 5.5 |
| `==` `!=` `<` `<=` `>` `>=` | comparisons | 5.6 |
| `&&` `\|\|` | logical and, or | 5.7 |
| `!` | logical not | 5.7, 5.8 |
| `~` | bitwise complement | 5.5, 5.8 |
| `-` (prefix) | negation | 5.8 |
| `*` (prefix) | address of | 5.13 |
| `*` (in a type) | pointer type | 3.5 |
| `.*` | dereference | 5.13 |
| `.` | member access, an enum's member, compound literal; `.NAME`, a member without its enum; `J.Value`, a module's type | 5.12, 5.17, 3.18, 2.14 |
| `[ ]` | indexing, array and view types; `[..]`, resizable array types; starting an expression, a type where a value goes | 5.11, 3.6, 3.7, 3.17, 5.20 |
| `( )` | grouping, call, parameter list, procedure type, several results; a struct's parameters, `struct (K: Type, V: Type)`, and an instance's arguments, `Map(string, int)` | 5.1, 5.10, 7.1, 3.15, 3.23 |
| `{ }` | block, struct fields, enum members, struct literal | 6.1, 4.5, 3.18, 5.17 |
| `=` | assignment, initialiser, named field, default value | 6.4, 4.3, 5.17, 7.2 |
| `+=` `-=` `*=` `/=` `%=` `&=` `\|=` `^=` `<<=` `>>=` | compound assignment | 6.4 |
| `:` | variable's type, parameter, field, named iterator | 4.3, 7.1, 4.5, 6.7 |
| `::` | constant, procedure, operator, struct, union or enum declaration; a type alias, `V :: Vec2;`; an enum member's value | 4.1, 3.22, 3.18, 7.13 |
| `:=` | variable declaration with its value's type | 4.3, 6.2 |
| `->` | results of a procedure or of a procedure type | 7.1, 3.15 |
| `..` | range; a `..T` parameter and a spread; a variadic foreign procedure's other arguments; `[..]T` | 6.7, 7.2, 5.10, 7.6, 3.17 |
| `---` | uninitialised variable | 4.3 |
| `,` | separator; `cast,trunc` | 3.14, 5.10 |
| `;` | end of a statement or declaration | 6 |
| `$` | a generic procedure's type parameter, `$T`, declared in a parameter's type, or a constant one where an instance's struct takes a constant, `Ring($T, $N)`; before a parameter's name, a type or constant parameter, `$T: Type`, `$N: int` | 7.11 |
