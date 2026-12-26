# A declaration written as in C, one pasted into a body and a field declared twice are one error (issues #427, #428 and #431) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Each of these is one error, at the mistake: a declaration written as in C, C++, Go or Rust, or with a type's parameters before its `::`; declarations pasted in column 1 into a body or a type that is closed after all; a field or an enum's member declared twice. What follows is still parsed and checked.

**Architecture:** Three small rules on top of what #424 and #403 brought. (1) A declaration given up on that begins with two words in a row keeps each of its words as a guess (`Ast_Proc.is_guess`), and the recovery resumes at one, so each keeps its own names. (2) Where a body is about to be ended by a declaration in column 1, the parser first asks whether the body's `}` surely comes after what was pasted. If so it sets the pasted declarations aside, goes on with the body, and reads them after it. Types do the same with the same two helpers. (3) A literal in order goes by the fields as written when it gives more values than the fields kept.

**Tech Stack:** C++ (`src/parser.cpp`; a few lines in `src/checker.cpp`, `src/check_expr.cpp` and `src/check_generic.cpp`), the unit tests, `tests/errors`.

**Spec:** `docs/rig-spec.md` 9.2.

**Prototype:** the whole change, tests and spec included, was built and tested against main at 89e2b0eb. It isn't in the repository. The code below is its code. It applies to 75aa601a (#437), this branch's base, as it is, and both suites pass with it there (Windows, debug), as each task's tests do with that task's code and those before it.

## Global Constraints

- A program with no syntax error never reaches the new parser rules, gives the same output as before, and takes the same time.
- Messages keep their wording. None is new.
- Parsing stays linear in the file's size wherever it is today. Every new search ends at the end of its line, or at the next line in column 1.
- A build never succeeds after a mistake: a name is only ever kept silently after an error was said.
- Comments are full sentences, wrapped like their neighbours.

## Facts (main at 89e2b0eb; 1 to 5 and 7 hold at 75aa601a)

1. **All three reproduce.** Errors in all, uses included:

   | Issue | The mistake | Main | Prototype |
   |---|---|---|---|
   | #427 | `struct Box { n: int; }`, `int counter = 5;`, `void f(int a) { }`, each used once | 4: the first declaration's, and three uses | 3: one at each declaration |
   | #427 | `Box (T: Type) :: struct { a: T; }`, used once | `expected '::', found '('`, `unknown type 'Box'` | the first |
   | #427 | `int x = 5;` in a body, then a use | `expected ';', found identifier 'x'`, `unknown identifier 'x'` | the first |
   | #427 | `P *p = null;` in a body, then a use | `'P' is a type, not a value`, `unknown identifier 'p'` twice | the first |
   | #428 | a procedure, a type, an operator, a `#run { }`, a `#scope_file` or an `#if` that holds a procedure, in column 1 in a closed body | `expected '}'` at it, a syntax error at the next statement, often one more at the `}` | the first |
   | #428 | two procedures so in a type | `expected '}'`, `expected identifier, found '}'` | the first |
   | #428 | `N :: 4;` or `x: int = 1;` so in a type | `expected ':', found '::'` (`expected ';', found '='`), and each use | the first |
   | #431 | `S :: struct { a: int; a: int; }`, `S.{1, 2}` | `'a' is already declared at ...`, `'S' has 1 field, but this literal gives 2` | the first |

2. **Main says one error for a run of C declarations, not one each.** The skipping passes over the second and the third, so their names are lost with no error of theirs. To keep them the recovery must resume at each, and each then says its own error. That is right: each is a mistake to fix.
3. **A constant, a global, an `#import` and a `#run g();` in column 1 in a closed body are no new problem.** The first two are valid locals, the third is one error already, and so is the last. Only when they're next to a declaration a body can't hold are they taken with it.
4. **The `}`s to come aren't enough to tell a closed body.** A `}` too many further on hides a missing one. What tells is where the `}` that would close it is: with no other line in column 1 before it but a brace's, and in the column of the line the procedure begins on. That is the rule types have since #403.
5. **Names declared twice elsewhere.** Parameters, results, locals, operators, a union's and a tagged union's members, a generic struct's parameters and a second `using` of a name give no false second error on main. Nor does a literal of a generic struct with a field declared twice: a use after the mistake makes no instance, so nothing is said of it, a real mistake neither (`check_generic_fields`, `src/check_generic.cpp`). A literal in order does, of a struct or an anonymous member; and so does an enum's member declared twice, `if #complete` saying that it has no case. A literal by name goes to the first field of that name, whose type is known, so what it says is sure.
6. **Compared with main**, on programs with a mistake of these kinds put in and real errors planted in most:

   | One mistake | Programs | False errors past the first, main | Prototype | Real errors only the prototype shows | Only main shows |
   |---|---|---|---|---|---|
   | written as in C, at the top level | 2,629 generated / 2,425 from the repository | 9,316 / 3,131 | 40 / 9 | 0 / 6 | 0 / 0 |
   | written as in C, in a body | 2,669 / 933 | 2,425 / 2,313 | 0 / 405 | 0 / 0 | 0 / 0 |
   | a declaration pasted in column 1 | 2,749 / 1,884 | 6,499 / 2,308 | 1,967 / 642 | 2,989 / 278 | 0 / 0 |
   | one moved there from elsewhere | 2,683 / 1,669 | 6,808 / 2,151 | 2,041 / 886 | 3,285 / 229 | 2 / 0 |
   | a field, member or parameter twice | 2,621 / 608 | 1,024 / 174 | 460 / 138 | 112 / 0 | 25 / 0 |
   | a `}` missing | 2,649 / 2,354 | 183 / 163 | 125 / 153 | 37 / 18 | 0 / 0 |
   | 30 kinds of mistake, these among them | 10,000 generated | 10,731 | 3,074 | 2,170 | 11 |
   | two mistakes | 12,000 / 7,993 | 27,799 / 6,989 | 8,578 / 2,795 | 5,057 / 381 | 44 / 3 |

   - **Real errors lost with one mistake:** 38, in 32 of 35,873 programs (0.09%). 35 are a literal with one value too many of a struct with a field declared twice (Decision 9). 3 are in a procedure of an `#if`'s branch that isn't taken (Limits).
   - **More false errors than main with one mistake:** 29 programs. 22 are such literals, now said to have a wrong type. The others are pastes into a branch that isn't taken, or between a header and its `{`.
   - **With two:** 32 of 19,993 programs lose 47 real errors (0.16%), and 102 give more false errors, mostly the second mistake's own, which main hid.
   - **What is left** for pastes is mostly in files whose bodies' `}` is indented as their statements are, where nothing tells that the `}` is the body's. In the repository's bodies the 405 are names the test's own text used that those files don't have.
   - None made the compiler crash or hang. In a sample of 1,500, and the same 1,500 cut short at a random byte, no `rig build` tried (300) succeeded and no range in the names index was wrong.
7. **Every `.rig` file in the repository** gives the same output with `rig check`. With the untrusted `rig lsp-check` five files, all with syntax errors, have the same errors and an index that differs: four have one more name, such as the `int` of `counter int = 0;`, a guess; and in `recovery_one_mistake.rig` the range of `Table`, a type with a procedure pasted into it, now ends at its `}`, not where the procedure begins. Compare with a compiler whose `modules` are the same directory: messages and the index hold its path.
8. **Time**, `rig check` in seconds, release build, median of 3:

   | 10,000 of | Main | Prototype |
   |---|---|---|
   | valid procedures and types | 0.192 | 0.191 |
   | valid literals and `#complete` switches | 0.065 | 0.062 |
   | `struct Box { n: int; }`, each used | 0.045 | 0.053 |
   | `int p(int a) {` ... `}` | 0.034, 1 error | 0.062, 10,000 errors |
   | `Box (T: Type) :: struct { a: T; }` | 0.036, 1 error | 0.055, 10,000 errors |
   | one line of 10,000 words | 0.020 | 0.024 |
   | `int x = 5;` in one body | 0.056 | 0.061 |
   | `P *x = null;` in one body | 0.070 | 0.048 |
   | bodies with a procedure pasted | 0.208 | 0.133 |
   | one body with 10,000 procedures pasted | 0.030 | 0.037 |
   | one body, a procedure, then 10,000 statements | 0.028 | 0.032 |
   | bodies never closed | 0.500 | 0.589 |
   | types with a procedure pasted | 0.085 | 0.066 |
   | types with a constant pasted | 0.062 | 0.071 |
   | `S.{1, 2, 3}`, a field declared twice | 0.061 | 0.042 |

   Each was timed at half the count too. Only the bodies never closed grow faster than the count, as on main.

## Decisions

1. **Every word is kept, as a guess.** `after_words` finds two or more words in a row: names or a type's keyword, with `*`s between them, and more names after a `,`. No rule says which one is the name, so no list of C's keywords is needed, and one rule serves `struct Box {`, `const int *p = q;`, `typedef int Num;`, `static int f(`, `class Box {`, `type Box struct {`, `func f(`, `pub fn f(`, `var x int = 5`, `let mut x = 5;` and `int a, b;`. #424 set the precedent, and `is_guess` makes an import's name win. A `typedef struct { ... } Box;` has its name after the `}`, so its last word is kept too.
2. **`NAME (params)` counts when a `::`, a `{` or a `->` follows the `)` on its line** (`parameters_on_line`). `foo("x");` outside any body declares nothing, as on main.
3. **The recovery resumes at such a declaration in column 1**, outside every brace and parameter list, where it resumes at a global (`starts_foreign_declaration`). Only when what follows the words is what follows a name: `=`, `:`, `;`, `{`, `(` or `[`.
4. **`P *p = null;` in a body is the checker's.** To the parser it is a product. Only a type on its left tells, and the message says so already. What's new is that `p` is then declared as a guess. A product of values is as before, so `a * b;` with an unknown `b` still says so. In a generic's own check, which knows no types, `p` is said to be unknown once.
5. **A body goes on after what was pasted only when its `}` is surely its own** (Fact 4), whatever the depth. Otherwise it ends there, as today. The cases that stay as they are: a `}` missing, a second paste further on, a line of the body's own in column 1, a `}` that isn't in the column its procedure's line begins at, as where braces are indented with the statements, and a pasted declaration that would end at a `}` on a later line than its first and not in column 1, or with a `}` inside a `(` or a `[` opened after its `{`, which may be that of a block or a literal in it with its `{` missing.
6. **What was pasted is read after the declaration it's in, as the top level's.** The two bodies don't share the parser's state so. In an `#if`'s branch written indented it is read after the whole `#if`: in column 1, it isn't the branch's. Read in the branch, one not taken made every use of it an error (up to 50 in a program). In a branch written in column 1 it stays the branch's.
7. **The run of constants and globals right before the pasted declaration goes with it**, as when the `}` is missing. They are in column 1, which the body's lines aren't.
8. **Types use the same code.** `after_pasted` and `closed_from` replace the search inside `closed_type_end`, and `p->pasted` replaces `p->type_end`. So a type may hold several declarations pasted together, and an anonymous member's braces may be open. One pasted alone whose end isn't known (Decision 5) is read to wherever it ends, as on main. The rule that nothing else may be declared in the rest of a type stays, as that rest isn't read.
9. **A literal in order goes by the fields as written only when it gives more values than are kept.** With as many as are kept, or fewer, nothing changes. So no error is lost, but where a literal has just as many values too many as there are fields declared twice.
10. **Left out: a rule for each form that isn't worth one.** See Limits.

## Limits

- **Still more than one error, as on main:** `#define LIMIT 5`; `struct Bar : Foo {`, whose `Bar : Foo` reads as a global; `using X = int;`; `type Str string` with no `;`, right after another mistake; `template <...>`.
- **A kept word hides its uses.** After `const int n = 5;`, an unknown `const` elsewhere says nothing until the line is fixed; nor, after `static Err f(int a) {`, does an `Err` declared nowhere. The editor's outline lists the words while it is there.
- **A guess gives way to an import's.** `fn min(...)` in a file that imports a module with a `min` has its calls checked against the module's, as on main.
- **A literal with one value too many of a struct with a field declared twice** isn't said to have too many until the field is fixed. These are nearly all the real errors lost.
- **The fields after what was pasted into a type** aren't read, as on main, so a default of the wrong type or an unknown type there isn't said until the type is fixed. Main read them, as globals, when several declarations were pasted, and showed those errors among its false ones.
- **In an `#if`'s branch in column 1 that isn't taken,** the procedure something was pasted into is now read as the branch's, and so isn't checked, and what was pasted isn't declared. Main read the rest of it as the top level's, among its false errors, and showed real ones there. The rest of a generic procedure's body, which makes no instance until its syntax error is fixed, and of a body's `#if` branch that isn't taken aren't checked either.
- **A second declaration on a pasted one's line,** in a body (`h :: () { } i :: () { }`), is read as the body's: "procedures can only be declared at the top level", its uses are unknown and the errors in it aren't said, which main showed.
- **Pasted between a header and its `{`, or between a `}` and its `else`,** or right after a switch's `{`: two errors or more, as on main. `#scope_file` pasted in a branch in column 1 also says that it can't be there.
- **A pasted procedure with two mistakes that hide each other,** a literal's `{` and a `}` missing (`h :: () { if a { v := V.1, 2}; }`), is read on over the rest of the body it's in, whose errors are then said twice. In some 7,000 mutated programs with errors, one was.
- **A constant or a global pasted alone into a body** is a local, and its uses in other procedures are unknown: nothing tells it from a local.

## Review Focus

1. `p->pasted` lists the declarations of each body and type, in an `#if`'s branch of several. `pasted_in_body` says no while they're read (`p->reading_pasted`), when the recovery went back to before them, or a body among them ran on past its `}` (`p->scanned`). `parse_top_level_declaration` drops them once it has read them, or when the recovery went back to before them; and `statement_end` passes over those in a statement that fails, so nothing is read twice or lost.
2. `after_pasted` must end where the parser ends each declaration. Look for a declaration that ends elsewhere: a `}` followed by more, or one with no `;`.
3. The searches must stop at the next line in column 1, or at the line's end. A file of bodies never closed, each asking, is otherwise quadratic. So is adding a line's words through `add_declared`, which looks for each among those before it.
4. `pasted_field` asks only when the type's first field isn't in column 1. A struct written unindented has fields that look like globals.
5. `check_literal_values`: `Type.fields` holds an anonymous member as one field, as the declaration does, so the indexes agree.
6. `pointer_declared_as_in_c` must declare nothing unless an error was said for the statement.

---

### Task 1: A field or a member declared twice (#431)

**Files:**
- Modify: `src/check_expr.cpp`, `src/checker.cpp`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the test**, at the end of the file:

```cpp
TEST(a_name_declared_twice_is_one_error) {
    // What follows from a field or a member declared twice says nothing
    // (issue #431): a literal may give a value for each written, the second's
    // going nowhere; one for each kept; or go by name, the first's.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "S :: struct { a: int; b: string; a: string; c: int; }\n"
                           "main :: () { s := S.{1, \"b\", \"a\", 2}; t := S.{1, \"b\", 2}; u := S.{c = 1, a = 2}; }\n"),
              "1:34: 'a' is already declared at test.rig:1:15\n");
    // A real mistake in one is still said.
    CHECK_STR(check_source(&a,
                           "S :: struct { a: int; b: string; a: string; c: int; }\n"
                           "main :: () { s := S.{\"a\", \"b\", nope, \"c\"}; t := S.{\"a\"}; u := S.{1, \"b\", \"a\", 2, 3}; }\n"),
              "1:34: 'a' is already declared at test.rig:1:15\n"
              "2:22: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "2:32: unknown identifier 'nope'\n"
              "2:38: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "2:52: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "2:63: 'S' has 4 fields, but this literal gives 5\n");
    // In a generic struct, an anonymous member and a nested literal.
    CHECK_STR(check_source(&a,
                           "G :: struct (T: Type) { a: T; a: T; b: T; }\n"
                           "O :: struct { g: G(int); struct { x: int; x: int; }; }\n"
                           "main :: () { g := G(int).{1, 2, 3}; o := O.{.{1, 2, 3}, .{4, 5}}; }\n"),
              "1:31: 'a' is already declared at test.rig:1:25\n"
              "2:43: 'x' is already declared at test.rig:2:35\n");
    // An enum's second is no value a #complete switch lacks.
    CHECK_STR(check_source(&a,
                           "E :: enum { A; B; A; C; }\n"
                           "main :: () { e := E.A; if #complete e == { case .A; case .B; } }\n"),
              "1:19: 'A' is already declared at test.rig:1:13\n"
              "2:27: this switch is #complete, but 'E.C' has no case\n");
    arena_free(&a);
}
```

- [ ] **Step 2: Run it:** `bin/unit-tests a_name_declared_twice`. Expected on main's code: fails, the first case with `2:19: 'S' has 3 fields, but this literal gives 4` besides.
- [ ] **Step 3: `check_literal_values`.** Its comment says why, and its first branch becomes:

```cpp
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
```

  In the comment above it, after `fields, but this literal gives 3", at the literal`: `(a field declared twice may be given two, the second going nowhere: which is meant isn't known, and its mistake was said where it's declared)`.
- [ ] **Step 4: `check_switch`.** In the loop over an enum's members that no case names, first:

```cpp
                // The second of a name declared twice, said, which no case
                // can name.
                if (enum_member_index(c, e, member->name) != i) continue;
```

- [ ] **Step 5: Run** `bin/unit-tests` with no filter. Expected: no failure. Commit.

### Task 2: A declaration written as in C (#427)

**Files:**
- Modify: `src/parser.cpp`, `src/checker.cpp`, `src/check.h`, `src/check_generic.cpp`
- Test: `tests/unit/test_parser.cpp`, `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests.** In `tests/unit/test_parser.cpp`, before `a_declaration_in_column_1_inside_a_type`, with the helper it needs:

```cpp
static s64 count_lines(String s) {
    s64 lines = 0;
    for (s64 i = 0; i < s.count; i++) lines += s.data[i] == '\n';
    return lines;
}

TEST(a_declaration_written_as_in_c_keeps_its_name) {
    // Each is one error, and its uses say nothing (issue #427).
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "struct Box { n: int; }\nint counter = 5;\nvoid f(int a) { }\n"
                           "Pair (T: Type) :: struct { a: T; }\nLIMIT :: 3;\n"
                           "main :: () { b: Box; b.n = 1; counter = 2; f(1); p: Pair(int); p.a = LIMIT; nope(); }\n"),
              "1:1: expected identifier, found 'struct'\n"
              "2:5: expected '::', found identifier 'counter'\n"
              "3:6: expected '::', found identifier 'f'\n"
              "4:6: expected '::', found '('\n"
              "6:77: unknown identifier 'nope'\n");
    static const char *const DECLARATIONS[] = {
        "enum N { A, B };",       "union N { int a; float b; };",         "typedef struct { int a; } N;",
        "typedef int N;",         "typedef struct N { int a; } N;",       "static const int N = 3;",
        "const char *N;",         "int N[3];",                            "int a, N;",
        "static int N(int a);",   "const char *N(void)\n{\n}",            "type N struct {\n    a int\n}",
        "func N(a int) int {\n}", "fn N(a: int) -> int { return a; }",    "N (a: int) -> int { return a; }",
        "N (a: int) :: enum {\n}", "class N {\n}",
    };
    for (s64 i = 0; i < (s64)(sizeof DECLARATIONS / sizeof DECLARATIONS[0]); i++) {
        // Alone, and right after another mistake of the kind.
        for (s64 twice = 0; twice < 2; twice++) {
            String source = string_printf(&a, "%s%s\nmain :: () { N(1); x := N; y: N; nope(); }\n",
                                          twice ? "int first = 1;\n" : "", DECLARATIONS[i]);
            String errors = check_source(&a, (const char *)source.data);
            CHECK_EQ(count_lines(errors), 2 + twice);
            CHECK(contains(errors, ": unknown identifier 'nope'\n"));
        }
    }
    // A stray call or a product declares nothing.
    CHECK_STR(check_source(&a, "g(1);\nmain :: () { g(1); }\n"),
              "1:2: expected '::', found '('\n2:14: unknown identifier 'g'\n");
    CHECK_STR(check_source(&a, "g * 2;\nmain :: () { g(1); }\n"),
              "1:3: expected '::', found '*'\n2:14: unknown identifier 'g'\n");
    arena_free(&a);
}
```

  In `tests/unit/test_checker.cpp`, at the end:

```cpp
TEST(a_pointer_declared_as_in_c_is_one_error) {
    // `P *p = e;` is read as a product: P, a type, is the mistake, and p is
    // declared (issue #427). A product of values is as before.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "P :: struct { x: int; }\n"
                           "main :: () { P *p = null; p.x = 1; int **n; n = 2; p = \"a\" + 1; }\n"),
              "2:14: 'P' is a type, not a value\n2:36: 'int' is a type, not a value\n"
              "2:60: '+' needs numbers, not 'string'\n");
    CHECK_STR(check_source(&a, "main :: () { a := 1; a * b; a * c = 2; b = 1; }\n"),
              "1:26: unknown identifier 'b'\n1:33: unknown identifier 'c'\n1:40: unknown identifier 'b'\n");
    CHECK_STR(check_source(&a,
                           "P :: struct { x: int; }\n"
                           "f :: (t: $T) { P *p = null; p.x = 1; }\nmain :: () { f(1); }\n"),
              "2:19: unknown identifier 'p'\n");
    // In a #modify block, where a type is a value.
    CHECK_STR(check_source(&a,
                           "f :: (a: $T) -> T #modify { int *p = null; return p == null; } { return a; }\n"
                           "main :: () { x := f(1); }\n"),
              "1:29: 'int' is a type, not a value\n");
    arena_free(&a);
}
```

  In `body_recovery_declares_what_a_broken_statement_would`, `count int = 5;` now gives `(block (error (declares count) (declares int)))`, and after it come:

| Body | Dump | Error |
|---|---|---|
| `int count = 5;` | `(block (error (declares int) (declares count)))` | `2:9: expected ';', found identifier 'count'` |
| `const char *s;` | `(block (error (declares const) (declares char) (declares s)))` | `2:11: expected ';', found identifier 'char'` |
| `int i, j;` | `(block (error (declares int) (declares i) (declares j)))` | `2:9: expected ';', found identifier 'i'` |
| `int d[3];` | `(block (error (declares int) (declares d)))` | `2:9: expected ';', found identifier 'd'` |

  Two dumps of today change: in `a_broken_global_keeps_its_name`, `counter int = 0; y: int = 3;` gives `(broken counter)\n(broken int)\n(var y int (int 3))\n`; in `body_recovery_gives_up_a_header_missing_its_keyword`, `(block (error (declares foo)))` becomes `(block (error (declares foo) (declares bar)))`.
- [ ] **Step 2: Run them:** `bin/unit-tests a_declaration_written`, `a_pointer_declared`, `body_recovery` and `a_broken_global`. Expected on main's code: all four fail, the first with `unknown type 'Box'` and `unknown identifier 'counter'` among its errors.
- [ ] **Step 3: The words of a declaration**, before `looks_declared`, `after_words` and `starts_foreign_declaration` also declared at the top with the other recovery functions:

```cpp
// Where the words end that begin a declaration at token `start` as C, C++, Go
// and Rust write one (issue #427), its name among them: two or more in a row
// on a line, names or a type's keywords, with '*'s between them and more names
// after a ',' (`struct Box {`, `const int *p =`, `type Box struct {`, `int a,
// b;`, `fn f(`). -1 with none: two words in a row begin no expression, so only
// a product, `a * b`, looks so too, and no statement or declaration is one.
static s64 after_words(Parser *p, s64 start) {
    s64 words = 0;
    bool named = false;
    s64 i = start;
    for (; i == start || !begins_line(p, i); i++) {
        Token_Kind kind = p->tokens[i].kind;
        bool keyword = kind == TOKEN_STRUCT || kind == TOKEN_UNION || kind == TOKEN_ENUM || kind == TOKEN_ENUM_FLAGS;
        if (kind == TOKEN_IDENT || keyword) {
            words++;
            named |= kind == TOKEN_IDENT;
        } else if (i == start || (kind == TOKEN_COMMA ? words < 2 : kind != TOKEN_STAR)) {
            break;
        }
    }
    return named && words > 1 ? i : -1;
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
```

  `looks_declared`'s `TOKEN_LPAREN` returns `parameters_follow(p, start + 1) || parameters_on_line(p, start + 1)`. `skip_to_next_declaration` asks `starts_global(p) || starts_foreign_declaration(p)` in both places where it asks `starts_global(p)`.
- [ ] **Step 4: Keep them.** The loop that adds an entry for each name in front of a declaration becomes a function, before `read_top_level_declaration`:

```cpp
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
```

  `read_top_level_declaration` calls it in three places: `keep_names(p, start, resume, into)` where the loop was; `keep_names(p, start + 1, after_words(p, start), into)` right after the entry of a global that failed before another declaration on its line; and at its end:

```cpp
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
```

- [ ] **Step 5: In a body**, `recover_statement`, in the place of the names that lack a `:=`:

```cpp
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
    if (words < 0 && p->tokens[names].kind == TOKEN_IDENT && failed > names && lacks_colons(p, names + 1, failed)) {
        for (s64 i = start; i <= names; i += 2) add_declared(p, error, &p->tokens[i]);
    }
```

- [ ] **Step 6: A pointer.** In `src/checker.cpp`, before `check_statement`, and at its start (its comment is in `src/check.h`, before `expr_names_type`'s: "The name p of a statement that reads `X *p = e;` or `X *p;`, or with more '*'s, or null: a product, which no statement is, so when X is a type, p was declared as in C (issue #427)."):

```cpp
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

static void check_statement(Checker *c, Ast *statement) {
    // `Player *p = null;`: "'Player' is a type, not a value" at the type, and
    // p is declared as a broken statement's name is (AST_ERROR, below).
    if (Ast *name = pointer_declared_as_in_c(statement)) {
        Ast *product = statement->kind == AST_ASSIGN ? ((Ast_Assign *)statement)->targets[0] : statement;
        Ast *type = ((Ast_Binary *)product)->left;
        if (expr_names_type(c, type)) {
            check_expression(c, type);  // not check_value, which takes one in a #modify block
            if (statement->kind == AST_ASSIGN) check_value(c, ((Ast_Assign *)statement)->value);
            Ast_Var *guess = ast_new<Ast_Var>(c->arena, AST_VAR, name->pos);
            guess->name = ((Ast_Name *)name)->name;
            guess->is_guess = true;
            if (!visible(c, guess->name, guess->pos)) declare(c, guess->name, guess);
            return;
        }
    }
```

  In `src/check_generic.cpp`'s `names_statement`, the assignment and the last case `break` in the place of `return`, and after the switch:

```cpp
    // `T *p = null;` or `T *p;`, C's way: p is said to be unknown there alone.
    if (Ast *name = pointer_declared_as_in_c(statement)) array_add(&w->names, ((Ast_Name *)name)->name);
```

- [ ] **Step 7: Run** `bin/unit-tests`. Expected: no failure. Commit.

### Task 3: A declaration in column 1 inside a body or a type (#428)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write the tests**, the first right before `a_declaration_in_column_1_inside_a_type`, after Task 2's `count_lines`:

```cpp
TEST(a_declaration_in_column_1_inside_a_body) {
    // One pasted in column 1 into a body that is closed after all ends no
    // block: "expected '}'" at it, once, and it's read after the procedure,
    // whose statements after it are its own (issue #428).
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    k();\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (call k)))\n(proc h (params) (block))\n"
                    "(proc m (params) (block))\n");
    // Inside blocks, with globals and constants in front of it and behind it,
    // which are the top level's then, braces on lines of their own, and in an
    // #if's branch, whose it is only when that isn't indented.
    dump = parse_src(&a,
                     "f :: ()\n{\n    if x\n    {\n        g();\nN :: 4;\ny := 1;\nh :: ()\n{\n}\nz := 2;\n"
                     "        k();\n    }\n    else { g(); }\n}\n",
                     &errors);
    CHECK_STR(errors, "6:1: expected '}', found identifier 'N'\n");
    CHECK_STR(dump, "(proc f (params) (block (if (name x) (block (call g) (call k)) (block (call g)))))\n"
                    "(const N (int 4))\n(var y _ (int 1))\n(proc h (params) (block))\n(var z _ (int 2))\n");
    dump = parse_src(&a, "#if A {\n    f :: () {\nh :: () { }\n        k();\n    }\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call k)))))\n(proc h (params) (block))\n"
                    "(proc m (params) (block))\n");
    dump = parse_src(&a, "#if A {\nf :: () {\nh :: () { }\n    k();\n}\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call k))) (proc h (params) (block))))\n"
                    "(proc m (params) (block))\n");
    // Anything only the top level has.
    static const char *const PASTED[] = {
        "S :: struct { n: int; }", "operator + :: (a: S, b: S) -> S { return a; }", "#run { g(); }", "#scope_file",
        "#if A { h :: () { } }", "#if A {\n    h :: () { }\n} else {\n    h :: () { }\n}", "L :: #library \"l\";",
        "h :: (t: $T) #modify { return true; } { }",
    };
    for (s64 i = 0; i < (s64)(sizeof PASTED / sizeof PASTED[0]); i++) {
        String source = string_printf(&a, "f :: () {\n    g();\n%s\n    k();\n}\nm :: () { }\n", PASTED[i]);
        dump = parse_src(&a, (const char *)source.data, &errors);
        CHECK(starts_with(errors, "3:1: expected '}', found "));
        CHECK_EQ(count_lines(errors), 1);
        CHECK(starts_with(dump, "(proc f (params) (block (call g) (call k)))\n"));
        CHECK(contains(dump, "(proc m "));
    }
    // A body with a '}' missing, or whose '}' is no longer surely its own, as
    // when another line in column 1 comes before it, ends there.
    dump = parse_src(&a, "f :: () {\n    if x {\n        g();\nh :: () { }\n    k();\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'h'\n5:6: expected '::', found '('\n");
    dump = parse_src(&a, "f :: () {\n    g();\n\nh :: () { }\nm :: () {\n    k();\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g)))\n(proc h (params) (block))\n"
                    "(proc m (params) (block (call k)))\n");
    // Both bodies are checked, and what is declared there is declared.
    CHECK_STR(check_source(&a,
                           "f :: () {\n    x := 1;\nh :: () { q: int = \"h\"; }\n    y: string = x;\n}\n"
                           "main :: () { f(); h(); nope(); }\n"),
              "3:1: expected '}', found identifier 'h'\n"
              "3:20: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "4:17: a value of type 'int' doesn't convert to 'string' implicitly\n"
              "6:24: unknown identifier 'nope'\n");
    arena_free(&a);
}
```

  In `a_declaration_in_column_1_inside_a_type`:

| Source | Errors | Was |
|---|---|---|
| `S :: struct {\nf :: () { }\nh :: () { }\n}\n` | `2:1: expected '}', found identifier 'f'`; dump `(broken S)\n(proc f (params) (block))\n(proc h (params) (block))\n` | a second one at `4:1` |
| `S :: struct {\n    a: int;\nf :: () { } y: int = 3;\n    b: int;\n}\nmain :: () { f(); y = 1; }\n` | `3:1: expected '}', found identifier 'f'` | a second one at `5:1` |
| `S :: struct {\nf :: () { }\n    a: int;\nh :: () { }\n}\n` | `2:1: expected '}', found identifier 'f'`, `5:1: expected identifier, found '}'` | the same |
| `S :: struct {\n    union {\nf :: () { }\n        a: int;\n    };\n    b: int;\n}\n` | `3:1: expected '}', found identifier 'f'` | a second one at `5:5` |
| the case of today with `#run g();` in an enum in `#if A {` | as today; dump `(#if (name A) (block (broken E) (proc h (params) (block))))\n(run (call g))\n` | the `#run` in the branch |
| `S :: struct {\n    a: int;\nN :: 4;\n    b: int;\n}\nmain :: () { n := N; s: S; s.b = "b"; q: int = "e"; }\n` | `3:3: expected ':', found '::'`, `6:48: a value of type 'string' doesn't convert to 'int' implicitly` | and `N` unknown |
| `S :: struct {\n    a: int;\ny: int = 1;\n    b: int;\n}\nmain :: () { y = "e"; }\n` | `3:8: expected ';', found '='`, `6:18: a value of type 'string' doesn't convert to 'int' implicitly` | `y` unknown |
| `S :: struct {\n    a: int;\n\nN :: 4;\nmain :: () { n := N; }\n` | `4:3: expected ':', found '::'` | and `N` unknown |

  In `if_missing_brace_is_one_mistake`, the body that `#if A {\n    g :: () {}\n}` is pasted into gives `3:1: expected '}', found directive` alone, and `(proc f (params) (block (var x _ (int 1)) (var y _ (name x))))\n(#if (name A) (block (proc g (params) (block))))\n(proc main (params) (block))\n`.
- [ ] **Step 2: Run them:** `bin/unit-tests column_1` and `bin/unit-tests if_missing_brace`. Expected on main's code: both fail, the first body with `4:6: expected '::', found '('` besides.
- [ ] **Step 3: The parser's state.** `s64 type_end` goes, and in its place, both starting at -1 in `parse_into`:

```cpp
    // The declarations in column 1 pasted into a body or a type that is
    // closed after all (pasted_in_body, closed_type_end), read after the
    // declaration they're in (parse_top_level_declaration): the first token
    // of the first, or -1, and the token after the last.
    s64 pasted;
    s64 pasted_end;
```

- [ ] **Step 4: Find them, and the `}`**, after `only_names_before`, in the place of today's `closed_type_end`; `pasted_in_body` and `closed_type_end` are also declared at the top with the other recovery functions, as Steps 5 and 6 use them before it:

```cpp
// The token after the declarations in column 1 that begin at token `from`,
// one right after another, as they were pasted: those only the top level has
// (declaration_at), and the globals, constants, loads, runs and #ifs among
// them (declares_in_column_1). `from` when none begins there. -1 when one of
// them doesn't end before another line in column 1, but one that starts with a
// '{' or a '}', whatever is open there: so a file of declarations never closed
// is read in time linear in its size.
static s64 after_pasted(Parser *p, s64 from) {
    s64 i = from;
    for (;;) {
        s64 start = i;
        bool braced = declaration_at(p, start);  // it may end with its '}'
        s64 next = p->next;
        p->next = start;
        bool declares = p->tokens[start].pos.col == 1 && (braced || declares_in_column_1(p));
        p->next = next;
        if (!declares) return start;
        // An #if goes on after a '}' when a '{' or an else follows it, and a
        // generic after its #modify block's.
        bool is_if = is_directive(&p->tokens[start], "if");
        bool modify = false;
        s64 depth = 0;
        s64 groups = 0;
        for (bool ended = is_scope_directive(&p->tokens[i]); !ended; i++) {
            Token *t = &p->tokens[i];
            bool brace = t->kind == TOKEN_LBRACE || t->kind == TOKEN_RBRACE;
            if (t->kind == TOKEN_EOF || (i > start && t->pos.col == 1 && !brace)) return -1;
            if (t->kind == TOKEN_LPAREN || t->kind == TOKEN_LBRACKET) groups++;
            if (t->kind == TOKEN_RPAREN || t->kind == TOKEN_RBRACKET) groups--;
            if (t->kind == TOKEN_LBRACE) depth++;
            if (t->kind == TOKEN_RBRACE && --depth < 0) return -1;
            if (depth > 0 || groups > 0) continue;
            modify |= is_directive(t, "modify");
            if (t->kind == TOKEN_SEMICOLON) ended = true;
            if (t->kind != TOKEN_RBRACE || !braced) continue;
            Token_Kind after = p->tokens[i + 1].kind;
            ended = !modify && !(is_if && (after == TOKEN_LBRACE || after == TOKEN_ELSE));
            modify = false;
        }
        if (is_scope_directive(&p->tokens[start])) i++;
    }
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
// (p->pasted, which holds those of one body); the body goes on after them.
static bool pasted_in_body(Parser *p) {
    s32 open = p->blocks - p->defers;
    if (p->pasted >= 0 || closes_to_come(p) < open) return false;
    s64 after = after_pasted(p, p->next);
    if (after <= p->next || closed_from(p, p->declaration, after, open - p->branches) < 0) return false;
    if (!reported_at(p, peek(p)->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
    p->recovered++;
    p->pasted = p->next;
    p->pasted_end = after;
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
// was pasted there (after_pasted), which ends at p->pasted_end, with what
// follows on its last line, a global too; or when another body or type holds
// some, not read yet (p->pasted). -1 too when a declaration that isn't a field
// or a member is between them, indented or on that line: IDENT '::', but for
// an enum's member with its value, an operator's, or an #if, which may hold
// some. Passed over, its errors would be hidden and its uses unknown.
static s64 closed_type_end(Parser *p, s64 start) {
    s64 open = 0;  // its own brace and its anonymous members'
    for (s64 i = start; i < p->next; i++) {
        if (p->tokens[i].kind == TOKEN_LBRACE) open++;
        if (p->tokens[i].kind == TOKEN_RBRACE) open--;
    }
    if (p->pasted >= 0 || closes_to_come(p) < p->branches + open) return -1;
    s64 after = after_pasted(p, p->next);
    s64 end = after > p->next ? closed_from(p, start, after, open) : -1;
    Token_Kind type = p->tokens[start + 2].kind;  // after IDENT '::'; the type's '{' at least is before the next token
    bool values = type == TOKEN_ENUM || type == TOKEN_ENUM_FLAGS;
    s64 depth = 0;
    p->pasted_end = after;
    while (p->pasted_end < end && !begins_line(p, p->pasted_end)) p->pasted_end++;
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
```

- [ ] **Step 5: Use them.** In `parse_statements`, at the end of a block at a declaration, once the run is taken back and before `end_never_closed(p)`:

```cpp
            if (pasted_in_body(p)) {
                run = -1;
                continue;
            }
```

  In `read_top_level_declaration`, where a struct never closed ended:

```cpp
        s64 end = closed_type_end(p, start);
        if (end >= 0) {
            p->pasted = p->resume;
            resume_after_stray_tokens(p, p->pasted_end, end + 1);
        }
        p->resumed_at = p->resume;
        p->resume = -1;
```

  And `parse_top_level_declaration` becomes:

```cpp
// The next declaration (read_top_level_declaration), then those pasted in
// column 1 into its body or its type (p->pasted), the parser going on after
// its '}'; or, when it's indented in an #if's branch, after the #if: in column
// 1, they're none of the branch's, which may not be taken.
static void parse_top_level_declaration(Parser *p, Array<Ast *> *into) {
    s64 start = p->next;
    read_top_level_declaration(p, into);
    if (p->pasted < 0 || (p->branches > 0 && line_column(p, start) > 1)) return;
    s64 next = p->next;
    s64 pasted_end = p->pasted_end;
    p->next = p->pasted;
    p->pasted = -1;
    while (p->next < pasted_end) {
        // The '}' that closes the body or the type after an #if isn't one the
        // #if's branch lacks (parse_if_directive).
        p->resumed_at = p->next;
        read_top_level_declaration(p, into);
    }
    p->next = next;
}
```

- [ ] **Step 6: A constant or a global in a type**, before the comment of `parse_members`:

```cpp
// After a field of `s` that began at token `start` failed, its error said: a
// constant or a global in column 1, when the fields before it aren't there,
// is the top level's, pasted there or after the '}' forgotten, and the top
// level resumes at it (p->resume). But not when the '}' comes and nothing
// tells that it's the type's (closed_type_end). Always false, for the caller
// to return.
static bool pasted_field(Parser *p, Ast_Struct *s, s64 start) {
    if (p->tokens[start].pos.col > 1 || !s->fields.count || s->fields[0]->pos.col == 1) return false;
    s64 failed = p->next;
    p->next = start;
    if (closes_to_come(p) < p->branches + p->anonymous + 1 || closed_type_end(p, p->declaration) >= 0) p->resume = start;
    p->next = failed;
    return false;
}
```

  In `parse_members`, with `start` the field's first token: a missing `:` returns `peek(p)->kind == TOKEN_COLON_COLON && pasted_field(p, s, start)`, and a missing `;` after the type `peek(p)->kind == TOKEN_EQUAL && pasted_field(p, s, start)`.
- [ ] **Step 7: Run** `bin/unit-tests`. Expected: no failure, and no test slower than before. Commit.

### Task 4: The whole, end to end

**Files:**
- Create: `tests/errors/recovery_c_and_pasted.rig`, `tests/errors/recovery_c_and_pasted.err`
- Modify: `docs/rig-spec.md`, and the comments that describe recovery: the head of `src/parser.cpp`, `parse_block_rest`, `skip_to_next_declaration`, `looks_declared`, `recover_statement`, `resume_after_stray_tokens`, `read_top_level_declaration`'s at a struct never closed, `src/parser.h`'s account of it, `Ast_Proc.is_guess` in `src/ast.h`

- [ ] **Step 1: Write the test.** `recovery_c_and_pasted.rig`:

```
// Declarations written as in C, declarations pasted in column 1 into a body
// and a type that are closed after all, and a field declared twice: one error
// each, at the mistake, while what comes after is checked (spec 9.2).
struct Box { n: int; }
int counter = 5;
int twice(int a) { return a; }
Pair (T: Type) :: struct { a: T; b: T; }

Point :: struct { x: int; y: int; x: int; }

Table :: struct {
    count: int;
LIMIT :: 4;
    names: [4]string;
}

update :: (b: Box) {
    if counter > LIMIT {
        const int step = 2;
        Point *p = null;
pasted :: () -> int {
    return "checked";
}
        p.x = step;
        a: int = "checked";
    }
    c: int = "checked";
}

main :: () {
    b: Box;
    b.n = twice(counter);
    update(b);
    q: Pair(int);
    q.a = pasted();
    r := Point.{1, 2, 3};
    d: int = "checked";
}
```

  `recovery_c_and_pasted.err`:

```
tests/errors/recovery_c_and_pasted.rig:4:1: error: expected identifier, found 'struct'
    struct Box { n: int; }
    ^
tests/errors/recovery_c_and_pasted.rig:5:5: error: expected '::', found identifier 'counter'
    int counter = 5;
        ^
tests/errors/recovery_c_and_pasted.rig:6:5: error: expected '::', found identifier 'twice'
    int twice(int a) { return a; }
        ^
tests/errors/recovery_c_and_pasted.rig:7:6: error: expected '::', found '('
    Pair (T: Type) :: struct { a: T; b: T; }
         ^
tests/errors/recovery_c_and_pasted.rig:9:35: error: 'x' is already declared at tests/errors/recovery_c_and_pasted.rig:9:19
    Point :: struct { x: int; y: int; x: int; }
                                      ^
tests/errors/recovery_c_and_pasted.rig:13:7: error: expected ':', found '::'
    LIMIT :: 4;
          ^
tests/errors/recovery_c_and_pasted.rig:19:15: error: expected ';', found identifier 'int'
            const int step = 2;
                  ^
tests/errors/recovery_c_and_pasted.rig:20:9: error: 'Point' is a type, not a value
            Point *p = null;
            ^
tests/errors/recovery_c_and_pasted.rig:21:1: error: expected '}', found identifier 'pasted'
    pasted :: () -> int {
    ^
tests/errors/recovery_c_and_pasted.rig:22:12: error: a value of type 'string' doesn't convert to 'int' implicitly
        return "checked";
               ^
tests/errors/recovery_c_and_pasted.rig:25:18: error: a value of type 'string' doesn't convert to 'int' implicitly
            a: int = "checked";
                     ^
tests/errors/recovery_c_and_pasted.rig:27:14: error: a value of type 'string' doesn't convert to 'int' implicitly
        c: int = "checked";
                 ^
tests/errors/recovery_c_and_pasted.rig:37:14: error: a value of type 'string' doesn't convert to 'int' implicitly
        d: int = "checked";
                 ^
```

  Main gives 18 errors, and only two of the four `"checked"`.
- [ ] **Step 2: The spec's text**, below, and the comments listed above.
- [ ] **Step 3: Run both suites:** `bin/unit-tests` and `bin/run-tests`, debug and release, on Windows and Linux. Expected: no failure.
- [ ] **Step 4: Compare with main:** every `.rig` file in the repository gives the same `rig check` output.

## The spec's text (9.2)

1. In "So does each name in front of the one declared, ... but not a single name in front of `main`; such a name, ...", the end becomes:

   > but not a single name in front of `main`; and so does each word of a declaration written as in C, C++, Go or Rust (`struct Box {`, `const int *p = q;`, `func f(`, `Box (T: Type) :: struct {`). Such a name, or the first of `counter int = 0;`, gives way to an import's.

2. "When a type's `}` follows the declaration in column 1 that ended it after all, ..." becomes:

   > When a type's `}` follows the declarations in column 1 that ended it after all, one right after another, in the column of the line the type begins on and with no other declaration between them, nor a line in column 1 but a brace's, they are read and the rest of the type passed over. When a body's `}` does so, they are read as the top level's, outside an `#if` whose branch is indented, and the body goes on after them. A constant or a global in column 1 between a type's indented fields is the top level's too.

3. After "a struct's or a union's with a field of unknown type or one declared twice", add: `(whose literal in order may give a value for each written or for each kept)`.

## Release note

A declaration written as in C (`struct Box {`, `int counter = 5;`), one pasted into the middle of a procedure, and a field declared twice are one error each: their uses, the rest of the procedure and the struct's literals no longer give more.

## Settled

1. **A declaration pasted into a closed body keeps saying `expected '}', found identifier 'f'`.** No wording changes here, and the message is the same whether the `}` is missing or not. It points at the right line with the wrong reason; saying `procedures can only be declared at the top level, for now` instead would be a change of its own.
2. **All three issues go in one PR**, a commit for each, as they share the recovery's code and its tests.
