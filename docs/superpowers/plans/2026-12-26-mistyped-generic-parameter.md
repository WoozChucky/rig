# A Parameter Whose Own Type Is a Mistake Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig lsp-check` no longer crashes on a generic procedure whose `$T: Typ` parameter has a mistyped type, and `rig check` says that one mistake once (issue #440).

**Architecture:** For the editor, each generic's body is checked once more as a shadow (`check_shadow`), where a `$` parameter that isn't a `$T: Type` is bound to a constant with a type and no value. When its own type is a mistake it has no type either, and `resolve_declared_type` read the value it doesn't have. One test of the value stops that. The same mistake also made `rig check` say `'T' is not a type` at each use of `T`; a `Generic_Binding` now remembers that its own type is a mistake (`mistyped`), and its uses say nothing more.

**Tech Stack:** C++ (src/check_generic.cpp, src/check_expr.cpp, src/checker.cpp, src/check.h), the unit tests.

**Spec:** docs/rig-spec.md 7.11 (types and constants as parameters), 3.23 (generic structs), 9.2 (one error per mistake).

## Global Constraints

- No message is new or reworded, and a program that builds today isn't touched.
- An error may go only when the parameter's own type was said to be a mistake, or a lost file may declare it. One exception, at a call and in a `#modify` block: `'int' is a type, not a value` and `'T' is not a type` also go when the parameter has no type because it was refused for another reason, said there (see Limits).
- `$T: int` with `T` used as a type keeps its `'T' is not a type`: that is the mistake.
- Commit summaries are at most 72 characters; no AI attribution.

## Facts (main at f891481f)

1. `f :: ($T: Typ, a: T) { }` crashes `rig lsp-check` (0xC0000005 on Windows, 139 on Linux), and so does any use of `T` as a type in the body, a result or a local. It's the state of a file while `$T: Type` is being typed, so an editor loses its messages, hover and completion until the word is complete. `rig check` makes no shadows and doesn't crash.
2. `rig check` gives follow-on errors for the same mistake: `'T' is not a type` at each use in the signature, `'int' is a type, not a value` at a call's `f(int, 3)`, and for `$U: T` the message that `T` can't be a parameter's type.
3. It's the same for a type that can't be a parameter's: `$T: *int`, `$T: Vec`, `$T: []Typ`.
   The crash alone also comes with a type that is fine, when the parameter was refused before its type was looked at and is used as a type: `$N: int = 3`, `$T: ..int`, `$M: T` before `$T: Type`, any `$` parameter of an operator; and with `$N` in `Ring($T, $N)` when `Ring`'s own `N: Typ` is the mistake. The guard covers them all.
4. A generic struct's `T: Typ` gives `'T' is not a type` at each use in its fields. It has no shadow, so it doesn't crash; its uses, `S(int)`, already say nothing.

## Decisions

- **The guard is in `resolve_declared_type`,** not in `check_shadow`: a constant with no type and no value is what a shadow binds, and everything else there already copes with it.
- **The mark is on the binding** (`Generic_Binding.mistyped`), set where the parameter's own type is refused, and not worked out from the messages said.
- **`$U: T` with `T` mistyped** says nothing and is mistyped too.
- **At a call,** an argument that names a type is checked as a type when its parameter has no type of its own.
- **In a `#modify` block,** the variable of a parameter with no type is a guess (`Ast_Var.is_guess`), whose use as a type says nothing already.
- **A type that is a circle,** `f :: ($N: A, a: N)` with `A :: #type [f(1, 2)]int;`, is the parameter's mistake too: `'f' is defined in terms of itself` is the one error, without main's `'N' is not a type`.
- **A built-in type's name** always means the type (spec 3.1), whatever a mistyped parameter is named: `$int: Typ` silences nothing said of `int`.

## Limits

- A use before the parameter, `f :: (a: T, $T: Typ)`, still says `'T' is not a type` first, as the parameter's own type isn't looked at until its turn. Rare: `$T` goes first.
- A mistake in the body that has nothing to do with `T` is still said, as before.
- These keep `'T' is not a type` at each use in the signature, as on main, since the mark isn't set there: a parameter refused before its type is looked at (Fact 3), an operator's, and `$N` in `Ring($T, $N)` with `Ring`'s `N: Typ`.
- A call checked before the generic's signature, `x := f(int, 1);` above `f`, still says `'int' is a type, not a value`.
- At a call, a type given to a `$N: int` refused for its default, its place or its `..` says nothing until that is fixed: `mistyped_parameter` asks only whether the parameter has a type. The program has that refusal's message.
- In a `#modify` block, the same: `size_of(N)` with `$N: int = 3` says nothing until the default is gone. And a guess gives way to a declaration of its name, so `T := 1;` in the block of a `$T: Typ` isn't `'T' is already declared` until `Typ` is right.
- `f(void, 1)` with `$T: Typ` says `'void' is only a pointer's target, as in *void`, as it does with `$T: Type`, where main says `'void' is a type, not a value`.

## Review Focus

- No program fails with no message, or builds after a mistake: the mark must follow a message, or a lost file.
- A `$T: int` or `T: int` used as a type keeps its message, in a procedure and in a struct.
- A call before the generic is checked says what it said on main. A signature that is a circle keeps its message, and only that one (see Decisions).
- `rig lsp-check` and `rig check` give the same messages, with compile-time code on and off.
- An operator, a `#modify` block and a `using $T: Typ` with such a parameter: no crash.

### Task 1: One mistake, no crash

**Files:** src/check.h, src/check_generic.cpp, src/check_expr.cpp, src/checker.cpp; tests/unit/test_names.cpp, tests/unit/test_checker.cpp.

- [ ] **Step 1: the tests.** In `shadows_say_nothing` (test_names.cpp), a program whose `$T: Typ` is used as a type in the signature, the body and a call; and one for Fact 3's crash with a type that is fine, `f :: ($N: int = 3, a: N) { x: N; }` (not in the prototype). In `baked_parameter_mistakes` (test_checker.cpp), next to `count :: ($N: int, a: N)`: the unknown type with uses, `$U: T` and a call; `*int`; a second mistake beside it; and the use before it. In `generic_struct_declaration_mistakes` (test_checker.cpp), next to `S :: struct (N: int) { a: N; }`: the unknown type and `*int`.
- [ ] **Step 2: run them.** `bin/unit-tests shadows_say_nothing` crashes; the two tables fail with the follow-on errors.
- [ ] **Step 3: the code.** `Generic_Binding.mistyped`; `is_mistyped` and `mark_mistyped`; set in `check_baked_parameter` and `struct_parameters`; read in `at_generic_instance`, `at_generic_type_name` and `check_baked_parameter`; `mistyped_parameter` in check_expr.cpp, read in `check_generic_call`; the null value's test in `resolve_declared_type`; the guess in `check_modify`.
- [ ] **Step 4: both suites,** debug and release, on Windows and Linux: 0 failed.
- [ ] **Step 5: compare with main** over generated shapes (the parameter's type, the signature, the result, the body, the call) with `rig check` and `rig lsp-check`: no crash, the same exit code, and only follow-on errors gone.
- [ ] **Step 6: commit.**

## Release note

- **Fixed:** the editor no longer loses a file's messages and completion while the type of a `$T: Type` parameter is half typed: `rig lsp-check` crashed there. That mistake, `$T: Typ`, is now one error, without a `'T' is not a type` at each use of `T`.

## Settled

- The follow-on errors are part of this change, though the issue is about the crash: they come from the same unset type, and the crash's guard alone would show them in the editor for the first time.
