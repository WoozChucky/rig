# An Alias That Is No Type, and Two Parameters of One Name Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `T :: NT;` with `NT :: 5;` gives one `'T' is not a type`, at its first use as a type, not one at every use (issue #430). A generic struct with two parameters of one name and a `#modify` block says so once (issue #446).

**Architecture:** `check()` already keeps a note of each `'X' is not a type` said of a constant, and at its end withdraws those that repeat another mistake (`withdraw_repeated_not_a_type`). It now also follows each note's constant to the alias whose declaration is the mistake, and keeps only that alias's first note in file order. For #446, `check_modify` makes one variable per name.

**Tech Stack:** C++ (src/checker.cpp, src/check_generic.cpp, src/diag.cpp, and comments in their headers), the unit tests.

**Spec:** docs/rig-spec.md 3.22 (type aliases, changed), 3.23 and 7.12 (parameters and `#modify`, unchanged), 9.1 (the order errors are printed in).

**Prototype:** the whole change, tests and spec included, was built on main at 16dd5af6. It isn't in the repository. About 31 lines of code for #430, 1 for #446, 2 for its sibling (Fact 6); the rest is comments and tests.

## Global Constraints

- No message is reworded, and a program that builds today isn't touched.
- An error goes only when another one stays that says the same mistake.
- Nothing is decided where a use is met: only at the end of `check()`, from the final state.
- Commit summaries are at most 72 characters; no AI attribution.

## Facts (main at 16dd5af6)

1. The program of #430 gives three errors, 3:10, 3:16 and 3:23; that of #446 the same error twice, at 1:22. With three parameters of one name it's four errors for two mistakes.
2. Main says `unknown type 'Nope'` at every use, and `'NT' is not a type` at every direct use of `NT :: 5;`. There the use is the mistake. An alias is different: its declaration is one place, and mending it mends every use.
3. The end of `check()` is the place for it. The notes are there, with the messages' places; a decider's notes and a `#run`'s `exit()` go through it too; and a use only the editor checks (a generic's shadow) has left no note by then. The checker itself meets the uses in another order: globals and signatures first, then bodies.
4. After its message a use has no type, as before, so nothing around it changes.
5. On main an alias of a constant that failed says `'U' is not a type` or nothing, by the order of the declarations: with `v` a variable, `a: U; U :: T; T :: v;` says it, and `U :: T; a: U; T :: v;` and `T :: v; a: U; U :: T;` don't.
6. #446's siblings: a field named as a parameter, and one parameter named as a built-in type, are said once, with a block or without, in a struct and in a procedure. Two parameters named `int` were said twice, as `T` is. And a procedure's `($int: Type, $N: int)` has a follow-on error: that `$N`'s type can't be `int`, taken for the parameter's name.

## Decisions

- **The first use has the message,** in the order errors are printed in. It can't be at `T :: NT;`, which may be meant as a constant.
- **One mistake is one alias's declaration,** the last alias of a chain: T, for `U :: T; T :: NT;`. So uses of `T` and `U` give one error, and so do a module's `J.T`, uses in several files, and uses in a generic's signature and in its instances. An alias counts when its value is a name: a constant's, a procedure's, `J.COUNT` or `E.A`.
- **Two aliases of one constant** are two mistakes, `T :: NT;` and `U :: NT;`: each has to be mended.
- **`NT` itself used as a type** is said at each use, as on main (Fact 2), and so is `C :: size_of(S);`, whose value is no name.
- **A local alias in a generic's body** is said once per instance, as every mistake of a body is. A top-level alias used there is said once in all, in the instance made first.
- **An alias of a constant whose own mistake was said** says nothing, whatever the order (Fact 5): the same walk finds that constant.
- **A condition's note whose mistake `Checker.kept_messages` takes back** stays, as nothing else says it. Main withdraws it too, beside the error of the name that changed.
- **`check_modify` skips a parameter whose name an earlier one has,** as `generic_parameters` does for a procedure. The list itself can't drop it: a struct's arguments are matched to it by place. A struct with such a parameter makes no instance, so its block never runs.
- **`$N: int` beside `$int: Type`** takes `int` as the type, as spec 3.1 says; the other lookups of a parameter's name do already.

## Limits

- `MAX :: LIMIT;`, meant as a constant and used as a type in two unrelated places, now shows its second mistake once the first is mended.
- When a `#run`'s `exit()` ends the process, an alias not worked out yet isn't followed to the one it names, so each of the two may keep a note. Main keeps them all.
- In an editor, a file whose use isn't the first has no message of its own; the first use's file has it.
- Other messages about `T` stay, as they aren't notes: `argument 1 of 'g' must be a type, for '$X: Type'` for `g(T)`, and `T == int`'s.
- `T :: (NT);` is written as a value, so each use is still said.
- `Y :: X;` with `X :: K + 1;` and the mistake in `K`: `Y`'s first use is said when it comes before `Y` is worked out, and not after, as on main.
- `X :: f;` with `f :: (a: X) { }` says `'X' is defined in terms of itself` or `'X' is not a type`, by the order of the two, as on main.
- `U :: T;` with `T` in a circle through a value, `T :: C; C :: T == 5;`: `U`'s first use is said beside the circle. Main says every one.
- A chain of some 50 local aliases or more, longer than the program has top-level names, may be said more than once: the walk's bound counts only those names.
- A chain is walked once per use: 5,000 aliases in one chain, each used wrongly, take 0.118 s, and 0.028 s on main. No chain a person writes shows it, and a valid program never comes here.

## Review Focus

- Never no message: a note is withdrawn only for another that stays. An alias's first note is chosen among those not withdrawn already.
- A use in a generic nobody calls, or in an `#if` branch not taken, must not take the message from one that is checked.
- `follow_alias` ends: a circle of names has no notes, and the walk is bounded as `may_be_alias`'s is.
- `rig check` and `rig lsp-check` say the same.

### Task 1: One variable per name in a #modify block (#446)

**Files:** src/check_generic.cpp (`check_modify`, `check_baked_parameter`), src/check.h (comment); tests/unit/test_checker.cpp.

- [ ] **Step 1: the tests.** In `generic_struct_declaration_mistakes`, after the first case:

  | Declaration | Expected |
  |---|---|
  | `S :: struct (T: int, T: int) #modify { return true; } { }` | `1:22: 'T' is already declared at test.rig:1:14` |
  | `S :: struct (T: Type, T: int, T: Type) #modify { return T == int; } { a: T; }` | the same at `1:23` and at `1:31` |
  | `S :: struct (int: Type, int: Type) #modify { return true; } { }` | `1:14: 'int' is a built-in type`, `1:25: 'int' is already declared at test.rig:1:14` |
  | `S :: struct (T: Type) #modify { return true; } { T: int; }` | `1:50: 'T' is already declared at test.rig:1:14` (passes on main) |

  In `baked_parameter_mistakes`: `typo :: ($int: Type, $N: int, a: N) { }` gives `10:11: 'int' is a built-in type` and `10:34: 'N' is not a type`.
- [ ] **Step 2: run them.** `bin/unit-tests generic_struct_declaration_mistakes`: the first three fail, each `is already declared` said twice. `bin/unit-tests baked_parameter_mistakes`: 10:26 `a '$' parameter is a type, ... not 'int'` where 10:34 is expected.
- [ ] **Step 3: the code.** In `check_modify`'s loop, `if (binding_named(&declared, b->name) != b) continue;`. In `check_baked_parameter`, `named` also holds when `type_from_name(written->name)`.
- [ ] **Step 4:** both tests pass. **Commit.**

### Task 2: An alias of no type is one mistake (#430)

**Files:** src/checker.cpp (`follow_alias`, new; `withdraw_repeated_not_a_type`), src/diag.h and src/diag.cpp (`comes_before` becomes `diag_comes_before`), comments in src/checker.h and src/ast.h; docs/rig-spec.md 3.22; tests/unit/test_checker.cpp, tests/unit/test_names.cpp.

- [ ] **Step 1: the tests.** A new `an_alias_of_no_type_is_one_mistake`, before `a_failed_constant_says_nothing_more_as_a_type`. Each program ends with `main :: () { }` where it has no `main`:

  | Program (each statement on its own line) | Expected |
  |---|---|
  | `NT :: 5;` `T :: NT;` `f :: (a: T) -> T { b: T; return b; }` | `3:10: 'T' is not a type` |
  | `main :: () { x: T; }` `g: T;` `T :: NT;` `NT :: 5;` | `1:17: 'T' ...` |
  | `f :: () { a: T; }` `S :: struct { b: *T; }` `g: [2]T;` `T :: NT;` `NT :: 5;` | `1:14: 'T' ...` |
  | `NT :: 5;` `T :: NT;` `U :: T;` `g: U;` `h: T;` | `4:4: 'U' ...` |
  | `NT :: 5;` `T :: NT;` `U :: T;` `V :: U;` `g: V;` `h: T;` | `5:4: 'V' ...` |
  | `T :: f;` `f :: () { a: T; b: T; }` | `2:14: 'T' ...` |
  | `T :: E.A;` `E :: enum { A; }` `g: T;` `h: T;` | `3:4: 'T' ...` |
  | `NT :: 5;` `main :: () { T :: NT; x: T; y: T; }` | `2:26: 'T' ...` |
  | `f :: (a: $X) { T :: 5; U :: T; x: U; y: U; }` `main :: () { f(1); f(true); }` | `1:35: 'U' ...` twice, in each instance's chain |
  | `NT :: 5;` `T :: NT;` `f :: (a: $X) { x: T; y: T; }` `main :: () { f(1); f(true); }` | `3:19: 'T' ...`, in `f` with `X = int` |
  | `C :: 5;` `W :: C;` `f :: ($N: int) { a: N; }` `h :: ($M: int) { a: M; }` `main :: () { f(W); h(W); }` | `3:21: 'N' ...` and `4:21: 'M' ...`, each in its instance's chain |
  | `C :: 5;` `f :: ($N: int) { U :: N; V :: N; x: U; y: V; z: U; }` `main :: () { f(C); }` | `2:37: 'U' ...` and `2:43: 'V' ...`, in `f` with `N = 5` |
  | `NT :: 5;` `T :: NT;` `g: T;` `X :: cast(T) 1;` `h: X;` | `3:4: 'T' ...` |
  | `T :: NT;` `f :: (a: T) { }` `#if size_of(S) > 4 { }` `S :: struct { a: T; }` `NT :: 5;` | `2:10: 'T' ...` |
  | `g: U;` `U :: T;` `T :: v;` `v := 5;` `main :: () { x: U; }` | `3:6: the value of constant 'T' isn't known while compiling` |
  | `g: Y;` `Y :: X;` `X :: 1 + "a";` | `3:8: '+' needs numbers, not 'string'` |
  | `C :: 300 + cast(u8) 0;` `T :: C;` `g: T;` `h: T;` | `1:6: 300 doesn't fit in 'u8'`, `3:4: 'T' ...` |
  | `g: T;` `T :: NT;` `NT :: T == 5;` | `2:1: 'T' is defined in terms of itself` (passes on main) |
  | `NT :: 5;` `T :: NT;` `U :: NT;` `g: U;` `h: T;` `i: U;` | `4:4: 'U' ...`, `5:4: 'T' ...` |
  | `NT :: 5;` `T :: NT;` `g: NT;` `h: T;` `i: NT;` `j: T;` | `3:4: 'NT' ...`, `4:4: 'T' ...`, `5:4: 'NT' ...` |
  | `NT :: 5;` `T :: NT;` `g: T;` `h: T = 1 + "a";` | `3:4: 'T' ...`, `4:10: '+' needs numbers, not 'string'` |

  A new `a_modules_alias_of_no_type_is_one_mistake`, before `a_file_only_named_import` (the helpers it needs are above it): module `m` with `COUNT :: 5; T :: COUNT;`, `part.rig` with `g: U; h: J.T; i: T;`, and a main file of `#load "part.rig";`, `J :: #import "m";`, `#import "m";`, `U :: J.T;`, `main :: () { x: J.T; y: U; }`: only `main.rig:5:19: 'J.T' is not a type`.

  In `a_name_a_condition_read_that_changed_is_the_one_error`, a condition's use of an alias below another use that `Checker.kept_messages` withdraws: the condition's is said.

  In `shadows_say_nothing` (test_names.cpp), a generic nobody calls whose body uses an alias above `main`'s use of it: the editor's check says what the plain one does.
- [ ] **Step 2: run them.** `bin/unit-tests alias_of_no_type`: 0 passed, 2 failed, every program with an error too many. `shadows_say_nothing` passes on main: it guards the new code.
- [ ] **Step 3: the code.** `follow_alias(c, k, &alias)` walks from constant `k` through the constants its value names, by the `Ast_Name.decl` the checker set, while the value is a name (`written_as_name`). It ends at a constant parameter, whose binding's value is the call's argument: a parameter is no alias. It returns the last constant, and gives the last one whose value is a name. In `withdraw_repeated_not_a_type`, once for each note: is there an own mistake of the note's constant, as on main, or of the one `follow_alias` returns (an alias has one of its own in a circle, `T :: NT;` with `NT :: T == 5;`)? Then the note goes. If not, for each `alias` the note whose place comes first stays (`diag_comes_before`), and the others go; of two at one place, the one said first stays. What `Checker.kept_messages` takes back goes before all that, so no note goes because of it.
- [ ] **Step 4: the spec,** 3.22, two additions. After "`C :: size_of(S);`, written where a type goes, is `'C' is not a type`.": "An alias of what is no type, `T :: N;` with `N :: 5;`, is one mistake: `'T' is not a type` is said at its first use as a type, in the order errors are printed in (section 9.1), and its other uses, by another alias of it too, `U :: T;`, say nothing more." And of a constant whose own mistake was said, after "before its declaration or after": ", and neither does an alias of it, `Y :: X;`".
- [ ] **Step 5: both suites,** debug and release on Windows, debug on Linux: 0 failed. No file of tests/errors changes. The prototype: 2,289 unit tests and 3,930 of run-tests on Windows.
- [ ] **Step 6: compare with main** (see below), then **commit.**

## What the comparison gave (release builds, prototype and main both at 16dd5af6)

| Input | Result |
|---|---|
| 4,000 generated programs: chains of 1 to 4 aliases (and local ones) of constants, procedures, variables, enum members and modules' names, used as types in some 50 places over 1 to 3 files, in any order; `rig check`, and `rig lsp-check` trusted and not | each says main's errors less exactly the repeats the generator expects: 11,648 errors gone, 6,359 `is not a type` kept, 1,053 others all kept; the index is the same |
| 5,710 small programs broken a token at a time | no crash, the same exit codes, never a failure without a message; only repeats gone |
| 2,376 generics with clashing parameters, struct and procedure, with and without a block | as many errors as mistakes |
| 1,041 of the 1,043 tracked `.rig` files, all but the two that loop on purpose | the same output, `rig check` and untrusted `rig lsp-check` |
| `rig check` of 20,000 valid aliases and structs, median of 15 | 0.10 s on both |

## Release note

- **Fixed:** an alias of a constant used as a type, `T :: NT;` with `NT :: 5;`, is one error, at its first use, not one at every use.
- **Fixed:** a generic struct with two parameters of one name and a `#modify` block says so once.

## Settled

- **#430 is done as the plan has it:** the message stays at the alias's first use, and the others go. The mistake is in one declaration, and an error that depended on the order of the declarations goes with them (Fact 5). The first two of the Limits are its price.
- **Two commits,** Task 1 then Task 2, so that #446's fix stands alone if #430's is ever taken back.
