# A top-level condition's names (issues #449, #445, #444) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a built-in type's name that decided a top-level `#if` means one thing in the whole program (#449), and a condition with a name that means something else once the `#if`s are decided gives the one error that's true (#445), as does one that uses a named import (#444).

**Architecture:** #441 has the list this needs: each name an import gave a condition is noted (`Ast_File.decided_names`), and looked up again once the whole program is declared (`check_decided_names`). A built-in type's name read as a value joins the list. Each condition that said an error keeps which names it noted and which errors it said, and those said plainly of a changed name are withdrawn with the ones withdrawn already. The two shapes of #444 are two conditions in the lookup of what a branch gives.

**Tech Stack:** C++ (`src/checker.cpp`; fields in `src/ast.h` and `src/check.h`; comments in `src/checker.h` and `src/check_expr.cpp`), the unit tests, one program in `tests/errors`.

**Spec:** `docs/rig-spec.md` 4.9; 3.1 and 5.20 for `u8`, 2.14 for imports.

**Prototype:** the whole change, tests and spec included, was built against main at 7bd4465d (#451), and gave the results below there. It isn't in the repository. The code here is the prototype's, copied, but for Task 2's, which a review made smaller (the last point of Settled).

## Global Constraints

- No message is new, and none is reworded. A build never fails with no message, and never succeeds after a mistake.
- A program that main accepts means the same, or is refused by one of 4.9's messages. An accepted program costs no more time.
- Comments are full sentences, wrapped like their neighbours, 120 characters at most. No expected output depends on the system.
- `withdraw_repeated_not_a_type` gets one loop, and no other change.

## Facts (each run on main at 16dd5af6, and the same at 7bd4465d)

1. **What `u8` means.** A constant, a procedure, a variable or a named import may be called `u8` (3.1); a struct, an enum or an alias may not (`'u8' is a built-in type`). In an expression, `u8` is then that declaration; where a type goes, `x: u8`, `size_of(u8)`, `cast(u8)`, `[]u8`, `#type u8`, `u8.[1, 2]`, it's always the type (5.20).
2. **Outside every `#if`, main is right.** With `u8 :: 3; u16 :: 3;` beside the `#if`, after it, after `#scope_file`, in a plain import, or in the module whose `#if` it is, `#if u8 == u16` and a body's `u8 == u16` are both true. A procedure or a variable of the name gives both the same error. `T :: #import "types";` leaves `u8` the type for both, and `T.u8` the constant. A branch not taken leaves both the type. None of this changes.
3. **In a branch, silent.** With `#if true { u8 :: 3; u16 :: 3; }`, `#if u8 == u16` is false and a body's `u8 == u16` true, with no error. The same when the branch `#load`s or `#import`s it, when the module has it in its own `#if`, through a constant (`SAME :: u8 == u16; #if SAME`) or an alias, in a module that only a branch imports and that declares its own `u8 :: 3;`, and for a procedure's, a variable's or a named import's `u8`.
4. **Why.** `check_lookup` finds nothing, and `report_undeclared` lets a built-in type's name be the type without asking what the branches have. Nothing is noted, so nothing is looked at again.
5. **One place reads a name as a value**, `check_lookup`. Written types go through `find_name`, so noting in `check_lookup` leaves fact 1's written types alone. (Noting in `check_top_level_name`, the first attempt, refused `[N]u8` in a generic struct: see fact 10.)
6. **#445's error has a place.** A message about a whole value has the value's range (`ast_error`: `the condition of '#if' must be a bool, not 'int'`, at `N`). One at an operator, a call's `(` or a member's name has none (`diag_error`: `mismatched types ...` at `==`), but the condition's own operator is where its node is (`Ast.pos`), and that has the range.
7. **#444.** `C` is `declared in a top-level #if` or `imported by an #import` because `seen_from`, which asks if a use sees a branch's declaration, takes a named import, which is never passed on (2.14), for a public name. `C.GIVEN` is `isn't one of config's public names` because `report_not_public` doesn't ask what the branches have. Load order isn't known until the last `#if` is decided (`Ast_File.order`), so a decider goes by the order the files were read; `check()` knows it.
8. **Generated programs**, with a model of the rule that knows each one's errors, and each accepted one's values. Names of built-in types, imports' and the program's own, as constants, types, procedures and variables; in branches and outside, in files and modules read plainly, by name and in branches, after `#scope_file` and `#scope_module`; conditions of one name or two, of each kind; several `#if`s that decide one another.

   | The rule says | Main | Programs | Prototype |
   |---|---|---|---|
   | a built-in type's name changed | accepts | 1,264 | refuses, with the model's errors |
   | nothing changed, no other mistake | accepts | 2,880 | accepts, the same output |
   | nothing changed, another mistake | refuses | 286 | the same errors |
   | a name changed, or a named import's message | refuses | 4,570 | the model's errors, which main's differ from in all but 25 |

   9,000 programs, none off the model, an untrusted `rig lsp-check` saying what `rig check` says in each. 558 builds were run, and their 4,590 values are the model's. 8,000 more programs (these and three written ones) were broken a token at a time: no crash, no failure without an error, `rig lsp-check` trusted and untrusted. In 9 of them an error of another mistake went (a value of two names, among the Limits), always beside a syntax error; no other error went that wasn't to.

9. **Every tracked `.rig` file** (1,050: all but the two that loop on purpose) gives the same output as main at 7bd4465d with `rig check` and with an untrusted `rig lsp-check`, its index included. No file under `tests/errors` changes.
10. **A bug of main's that stays.** A generic struct's field written with a built-in type, `v: [N]u8`, is looked up as a name too (`check_generic.cpp`, where the parameters a field uses are found), so two imports that have a `u8` give a false `'u8' is both ...`, and an import's `u8` that a branch declares too a false `'u8' is declared in a top-level #if`, when a condition uses the struct (a branch's `u8` alone gives none). That's issue #452; the fix is a condition there.
11. **Time**, `rig check`, release builds at 7bd4465d, medians of 15 in seconds:

   | Input | Main | Prototype |
   |---|---|---|
   | 10,000 `#if`s that compare two built-in types | 0.036 | 0.037 |
   | the same after 10,000 `#if`s that declare 20,000 names | 0.059 | 0.060 |
   | 10,000 `#if`s, each on a constant of one of 40 imports | 0.064 | 0.062 |
   | 20,000 `#if`s on `OS` and a constant of the program's | 0.081 | 0.081 |
   | 20,000 structs, constants and procedures, no `#if` | 0.212 | 0.217 |

   The first two pay for the second look, 0.05 microseconds a name; the rest is noise. Programs refused for thousands of changed names take from 40% less to 12% more.

## Decisions

1. **Refuse, not reinterpret** (#449). The condition can't take the constant: the constant is in what the condition decides. The body can't take the type: 5.20 gives it the constant. So the two meanings are an error of 4.9's kind, whose rule this already is: "a name declared in a branch of a top-level `#if` read by then ... reached from another top-level condition" is refused, and "a name the file does see outside every `#if` ... must mean the same once every `#if` is decided".
2. **Looked at again at the end, not when read.** A branch not taken gives `u8` no second meaning, and 4.9's letter would refuse it, which main doesn't. The end knows which were taken. So a program refused is exactly one whose name has two meanings.
3. **`imported by an #import` for a constant written outside every `#if`.** `u8` can become a constant because a branch's `#import` shows a module that was read before, and `declared in a top-level #if` would be untrue there.
4. **An alias of the name isn't told twice.** `#if true { u8 :: s16; }` is `'u8' is a built-in type`, and the name stays the type's.
5. **One rule for what a condition said** (#445): *an error goes when a name that changed is where it's said, is in the value it's about, or, for an error at the condition's own operator, is anywhere in the condition.* It covers `N`, `!N`, `N == true`, `N()`, `N.x`, `N[0]`, `a && N`, `size_of(N)`, a struct's array count or a field's type, and `u8` for #449. `Nope` in `Nope == N` stays, and so does another condition's error. It asks positions alone, and looks for no node.
6. **It's worth its 45 lines of code.** Without it #449 makes two errors of programs that have one today (`#if true { u8 :: true; } #if u8 { }` says `'u8' is a type, not a value` too). Two other ways were weighed. The node at each error's place, looked for in the condition and in every declaration, with the name in the condition that reached each noted one: about 25 lines more, for one error instead of two in the third and fourth of the Limits. Every error of the condition from the name on, about 12 lines: it hides `Nope`, another mistake.
7. **#444's third shape is worth 11 lines.** The load order can't be known earlier, but `check_decided_names` runs when it is: the lookup it does for every other name says the ambiguity again, in load order, and the condition's error takes that text. Nothing is worked out twice in a program that's accepted.

## Limits

- **Programs that main accepts and this refuses** are those of fact 3, where the built-in type's name was read by a condition and a branch taken gives the file a constant, a procedure, a variable, a library or a named import of it. Two kinds had one answer all the same: a condition that doesn't depend on it, `u8 == u8`, and a program that never uses the name again. 4.9 has the same limit for an import's name.
- **One kind the spec allows in words today**, a file only a branch reads that sees `u8` through its own `#import`: refused too (the first point of Settled).
- **An error at an operator further in** stays beside the name's: `mismatched types 'int' and 'bool' for '=='` of `OS == .LINUX && N == true`, `'!' needs a bool, not 'int'` of `OS == .LINUX && !N`.
- **An error of a constant or an alias that has the name's value** stays too: `must be a bool, not 'int'` of `#if K { }` with `K :: N;`, `mismatched types` at the `==` of `K :: N == true;`, `'T' is not a type` of `size_of(T)` with `T :: N;`. Main says both errors for an import's name; for a built-in type's, `K :: u8 == 3;`, it says one, as #449 is new.
- **An error of a value that has two names** goes when either changed: `'&&' needs bools` of `N && M`, both imports' ints. It's back when the first is fixed.
- **An ambiguity that a branch then settles** by declaring the name keeps the order the files were read in. The error is true.
- **`u8 :: 3;` of two plain imports** still gives `'u8' is a type, not a value` beside `'u8' is both ...` where it's read alone, in conditions and bodies, as on main.

## Review Focus

1. **A condition that reads `u8` as a value and isn't noted.** `check_lookup` is the only caller that turns "found nowhere" into the type.
2. **No failure without a message.** A message is withdrawn only for a name found to have changed, and that is said, or was: at another use, as a syntax error of its new declaration, or as an ambiguity.
3. **`withdrawn_messages` are indices** into `Diagnostics.messages`, which `withdraw_repeated_not_a_type` cuts at `kept_messages` before anything else (#451). An index past the end is a message that's gone already. **They're withdrawn before the notes** (`'T' is not a type`). #451 keeps one note of an alias's, the first, and withdraws the others as its repeats: when the first is a condition's and goes for a name that changed, the next one, said where the name means what it did, is the one kept.
4. **`said`'s keys** are the addresses of declarations, whose bytes are the notes' own, and built-in types' names, as `float` and `float32` are one type: the table keeps the key's bytes by pointer, and is freed before the notes.

### Task 1: A built-in type's name in a condition (#449)

**Files:**
- Modify: `src/checker.cpp` (`the_import_that_has`, `check_lookup`, `say_in_a_branch`, `check_decided_names`; comments of `name_since_the_base`), comments in `src/ast.h`, `src/check_expr.cpp`, `src/checker.h`
- Test: `tests/unit/test_checker.cpp`, `tests/errors/if_changes_a_type_it_read.rig`, `.err`
- Spec: 4.9

- [ ] **Step 1: Write the tests.** `a_built_in_types_name_a_condition_read_keeps_its_meaning`, a table of `Branch_Read_Case`s run by `check_branch_read_cases`. Modules: `types` is `u8 :: 3; u16 :: 3;` (a line each), `more` is `u8 :: 4;`, `sees` is `#import "types";`, `gains` is `#if true { u8 :: 3; }`. Below, IN stands for ` in a top-level #if, so it can't decide another top-level #if`.

| Program (`x.rig` and `sound` in brackets) | Errors |
|---|---|
| `#if true { u8 :: 3; u16 :: 3; }`⏎`#if u8 == u16 { }`⏎`#if u8 == u8 { }`⏎`X : u8 = 300;` | `2:5: 'u8' is declared` IN, `2:11: 'u16' is declared` IN |
| `#if u8 != u16 { u8 :: 3; }` | `1:5: 'u8' is declared` IN |
| `#if u8 != u16 { }`⏎`#if true { u8 :: 3; }` | the same |
| `SAME :: u8 == u16;`⏎`#if true { u8 :: 3; }`⏎`#if !SAME { }` | `1:9: 'u8' is declared` IN |
| `Byte :: u8;`⏎`#if true { u8 :: 3; }`⏎`#if size_of(Byte) == 1 { }` | the same |
| `#if true { u8 :: 3; }`⏎`#if *u8 != *u16 { }` | `2:6: 'u8' is declared` IN |
| `#if true { u8 :: () { } }`, `{ u8 := 3; }` or `{ u8 :: #import "types"; }`⏎`#if u8 != u16 { }` | `2:5: 'u8' is declared` IN |
| `#if true { #load "x.rig"; }`⏎`#if u8 != u16 { }` [`u8 :: 3;`] | `2:5: 'u8' is loaded by a #load` IN |
| `#if true { #import "more"; }`⏎`#if u8 != u16 { }` | `2:5: 'u8' is imported by an #import` IN |
| `#import "gains";`⏎`#if u8 != u16 { }` | `2:5: 'u8' is declared` IN |
| `#if true { #import "types"; #import "more"; }`⏎`#if u8 != s8 { }` | `2:5: 'u8' is both types's (at DIR/modules/types/module.rig:1:1) and more's (at DIR/modules/more/module.rig:1:1); import one by name, as in T :: #import "types";` |
| `#import "types"; #import "more";`⏎`#if u8 != s8 { }`⏎`X : int = "a";` | the same, and `3:11: a value of type 'string' doesn't convert to 'int' implicitly` |
| `#import "sees";`⏎`#if true { #import "types"; }`⏎`#if u8 != s8 { }` | `3:5: 'u8' is imported by an #import` IN |
| `#import "sees";`⏎`#if true { #load "x.rig"; }`⏎`#if u8 != s8 { }` [`#import "types";`] | the same |
| `#import "sees";`⏎`#if true { #import "sound"; }` [`#import "types";`⏎`#if u8 != s8 { }`] | `modules/sound/module.rig:2:5: 'u8' is imported by an #import` IN |
| `#if true { #import "sound"; }` [`u8 :: 3;`⏎`#if u8 != s8 { }`] | the same |
| `#if true { u8 :: 3 4; }`⏎`#if u8 != s8 { }` | `1:20: expected ';', found integer literal` |
| `#if true { u8 :: s16; }` or `{ u8 :: struct { } }`⏎`#if u8 != s8 { }` | `1:12: 'u8' is a built-in type` |
| `#if true { float :: 3; float32 :: 4; }`⏎`#if float == float32 { }` | `2:5: 'float' is declared` IN, `2:14: 'float32' is declared` IN |

And the programs where the name means one thing, each `P` followed by `#if C { ZERO :: 0; } else { ZERO :: 1; }` on line 2 and `f :: () { n := 1 / (ZERO + cast(int) !(C)); }` on line 3, so that `main.rig:3:18: division by zero` is the one error when the condition and the body agree on true:

| `P` | `C` |
|---|---|
| `u8 :: 3; u16 :: 3;`, or `#import "types";` | `u8 == u16` |
| `#if false { u8 :: 3; u16 :: 3; }`, or `#if true { #load "x.rig"; }`, `x.rig` being `#scope_file`⏎`u8 :: 3;`⏎`u16 :: 3;` | `u8 != u16` |
| `T :: #import "types";` | `u8 != u16 && T.u8 == T.u16` |
| `#if true { u8 :: 3; }` | `size_of(u8) == 1 && cast(u8) 3 == 3 && []u8 != []u16 && #type u8 != #type u16` |
| `Box :: struct (T: Type) { v: T; u: u8; } #if true { u8 :: 3; }` | `size_of(Box(u8)) == 2` |

`a_condition_in_what_a_branch_read_uses_what_was_read_outside` has a row that this refuses (the first point of Settled). Its condition becomes `size_of(u8) == 1 && size_of(s8) == 1`, its comment "A built-in type's name where a type goes is the type's, whatever constant or named import has it."

`tests/errors/if_changes_a_type_it_read.rig`:

```rig
// A top-level #if's condition compared two built-in types, and the branch
// taken declares constants of their names, which an expression means then,
// main's u8 == u16 too, so each name would mean two things (issue #449, spec
// 4.9). It's said once for each, at the first use a condition reached, and
// nothing else is. A type written where a type goes is always the type.
#import "Basic";
#if size_of(u8) == 1 { u8 :: 3; u16 :: 3; }
#if u8 == u16 { which :: "same"; } else { which :: "different"; }
main :: () { print("{} {} {}\n", which, u8 == u16, never); }
```

Its `.err` has the two errors, at `8:5` and `8:11`.

- [ ] **Step 2: Run them.** `bin/unit-tests built_in_types_name` fails: main says nothing in the rows whose error is one of 4.9's. `bin/run-tests --only if_changes_a_type` fails: `unknown identifier 'never'` alone.

- [ ] **Step 3: The code**, in the order of the file. Before `the_import_that_has`, which calls the second:

```cpp
// Whether position `at` is in the text from `start` to just before `end`.
static bool within(Checker *c, Position at, Position start, Position end) {
    return at.file == start.file && !ast_before(c->file, at, start) && ast_before(c->file, at, end);
}

// Notes that a decider found `decl` for `name` at `at`, null for the
// built-in type of that name, for check_decided_names to look up again.
static void note_decided_name(Checker *c, String name, Position at, Ast *decl) {
    array_add(&c->file->decided_names, {name, at, decl});
}
```

In `check_lookup`, where nothing is found:

```cpp
    Ast *found = check_top_level_name(c, name, at);
    if (!found) {
        bool the_type = c->deciding && type_from_name(name) && !check_said_ambiguous(c, at);
        if (the_type) note_decided_name(c, name, at, nullptr);
        return nullptr;
    }
```

`say_in_a_branch` has a new last parameter, `bool shown`, false in `check_in_a_branch`, and before it a new procedure:

```cpp
// Whether top-level declaration `decl` is written in a branch: inside one
// of the top-level #if chains, each of which holds those nested in it.
static bool written_in_a_branch(Checker *c, Ast *decl) {
    Array<Ast_If_Directive *> &ifs = c->file->ifs;
    for (s64 i = 0; i < ifs.count; i++) {
        if (within(c, decl->pos, ifs[i]->start, ifs[i]->span_end)) return true;
    }
    return false;
}

// in say_in_a_branch:
    bool imported = through ? through->imports >= 0 : shown;
    const char *how = imported ? "imported by an #import" : through ? "loaded by a #load" : "declared";
```

`check_decided_names`' loop:

```cpp
        Decided_Name *read = &(*names)[i];
        String meant = read->decl ? pointer_key((const void *const *)&read->decl) : read->name;
        if (table_get(&said, meant)) continue;
        Ast *now = check_top_level_name(c, read->name, read->at);
        if (now ? now == read->decl : !check_said_ambiguous(c, read->at)) continue;
        if (now) {
            if (read->decl && check_scope_of(c, now->pos.file) == check_scope_of(c, read->decl->pos.file)) continue;
            if (!read->decl && now->kind == AST_CONST && may_be_alias(c, (Ast_Const *)now)) continue;
            if (is_broken_entry(now)) continue;
            say_in_a_branch(c, read->name, read->at, now, !read->decl && !written_in_a_branch(c, now));
        }
        table_put(&said, meant, true);
```

- [ ] **Step 4: The comments** that say a built-in type's name means the type whatever a branch declares: `Decided_Name`'s and `decided_names`' in `ast.h`, `report_undeclared`'s, `name_since_the_base`'s, `check_lookup`'s, `check_decided_names`', and the paragraph on issue #436 in `checker.h`.

- [ ] **Step 5: The spec**, 4.9, "What a condition may use". The bracket "(but not one named as a built-in type, `u8`, which means the type)" becomes "(but not one named as a built-in type, `u8`: below)". After "must mean the same once every `#if` is decided." comes "So must a built-in type's name in an expression, `u8 == T`: it means the type when the file sees no declaration of that name outside every `#if` (section 5.20), whatever a branch not taken declares." "would hide the import's (section 2.14): that too is" becomes "would hide the import's (section 2.14), or the type: that too is", and to the messages in brackets it adds ", or, for a `u8` that a branch's `#import` shows, or one in a file only a branch read, `is imported by an #import in a top-level #if`".

- [ ] **Step 6: Run both, then `bin/unit-tests condition`.** All pass.

### Task 2: One error for a name that changed (#445)

**Files:**
- Modify: `src/ast.h` (`Decided_Name`), `src/check.h` (`Checker`), `src/checker.cpp` (`note_decided_name`, `decide_if`, `check_decided_names`, `withdraw_repeated_not_a_type`, `free_checker_fields`)
- Test: `tests/unit/test_checker.cpp`
- Spec: 4.9

It needs Task 1's `within` and `note_decided_name`.

- [ ] **Step 1: Write the test**, `a_condition_says_one_error_of_a_name_that_changed`. Module `m` is `N :: 3; M :: 4; Text :: "t";` (a line each, as `n`), `n` is `N :: true; M :: true;`, `own` is `#import "m";`⏎`#if N { }`. Line 1 of each program is `#import "m"; #if true { N :: true; }`. N's error is `'N' is declared in a top-level #if, so it can't decide another top-level #if`.

| From line 2 | N's error at | Beside it |
|---|---|---|
| `#if N { }`, `#if N == true { }`, `#if N() { }`, `#if N.x { }`, `#if N[0] { }` | `2:5` | |
| `#if (N) { }`, `#if !N { }` | `2:6` | |
| `#if OS == OS && N { }` | `2:17` | |
| `#if size_of(N) == 1 { }` | `2:13` | |
| `#if M == 3 { } else #if N { }` | `2:25` | |
| `#if N { }`⏎`#if !N { }`⏎`#if N == true { }` | `2:5` | |
| `S :: struct { a: N; }`⏎`#if size_of(S) == 1 { }` | `2:18` | |
| `S :: struct { a: [N == 3]u8; }`⏎`#if size_of(S) == 1 { }` | `2:19` | |
| `#if OS == OS && N == true { }` | `2:17` | `2:19: mismatched types 'int' and 'bool' for '=='` |
| `K :: N;`⏎`#if K { }` | `2:6` | `3:5: the condition of '#if' must be a bool, not 'int'` |
| `K :: N == "a";`⏎`#if !K { }` | `2:6` | `2:8: mismatched types 'int' and 'string' for '=='` |
| `T :: N;`⏎`#if size_of(T) == 1 { }`⏎`#if size_of(T) == 2 { }` | `2:6` | `3:13: 'T' is not a type` |
| `#if Nope == N { }` | `2:13` | `2:5: unknown identifier 'Nope'` |
| `#if N == 3 && Nope { }` | `2:5` | `2:15: unknown identifier 'Nope'` |
| `#if N == 3 { }`⏎`#if M { }` | `2:5` | `3:5: the condition of '#if' must be a bool, not 'int'` |
| `S :: struct { a: Nope; }`⏎`#if N && size_of(S) == 1 { }` | `3:5` | `2:18: unknown type 'Nope'` |
| `S :: struct { a: [N]u8; b: S; }`⏎`#if size_of(S) == 1 { }` | `2:19` | `2:1: 'S' contains itself; it can hold a pointer to itself, *S` |
| `#import "own";`⏎`#if N { }` | `3:5` | `modules/own/module.rig:2:5: the condition of '#if' must be a bool, not 'int'` |

And whole programs:

| Program | Errors |
|---|---|
| `#import "m"; #if true { #import "n"; }`⏎`#if N { }`⏎`#if !N { }`⏎`#if M { }` | `2:5: 'N' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at DIR/modules/n/module.rig:1:1); import one by name, as in M :: #import "m";`, and the same of `'M'` at `4:5`, with both places `2:1`; and without the last `#if`, N's alone (its second message is past the ones kept) |
| `#import "m";`⏎`S :: struct { a: [Text]u8; }`⏎`#if size_of(S) == 1 { }`⏎`#if true { Text :: 3; }` | `2:19: 'Text' is declared` IN |
| `#if true { u8 :: true; }`⏎`#if u8 { }` | `2:5: 'u8' is declared` IN |
| `#import "m";`⏎`#if true { N :: 3 4; }`⏎`#if N { }` | `2:19: expected ';', found integer literal` |
| `#import "alias";`⏎`#if true { A :: 4; }`⏎`#if size_of(A) == 1 { }`⏎`#import "same";`, `alias` being `Q :: 3; A :: Q;` and `same` `#import "alias";`⏎`#if size_of(A) == 1 { }` | `3:13: 'A' is declared` IN, and `modules/same/module.rig:2:13: 'A' is not a type` |
| `#import "m";`⏎`#if false { N :: true; }`⏎`#if N { }` | `3:5: the condition of '#if' must be a bool, not 'int'` |

- [ ] **Step 2: Run it.** The first table's rows without a "beside" say the condition's error too, main's `must be a bool, not 'int'` or `mismatched types 'int' and 'bool' for '=='`.

- [ ] **Step 3: The fields.** `Decided_Name` gains `bool changed;` (it means something else now). `Ast_File` gains `Array<Failed_Condition> failed_conditions;`: each condition that said an error, with the names noted on the way and its errors, as indices. `Checker` gains `Array<s64> withdrawn_messages;`, freed in `free_checker_fields`. `note_decided_name` adds `{name, at, decl, false}`.

- [ ] **Step 4: Find the errors of a changed name**, beside `within` and before `decide_if`:

```cpp
static bool same_position(Position a, Position b) {
    return a.file == b.file && a.line == b.line && a.col == b.col;
}

// Withdraws the errors of a condition, `failed`, that are said of a name
// that means something else now (Decided_Name.changed): one said at the
// name, one said of a value it's written in (its range, Diagnostic.end),
// and one said at the condition's own operator, the `==` of N == true, when
// the name is anywhere in the condition. The others stay: another
// mistake's, and those that nothing so plain ties to the name, said at an
// operator further in, or of a constant whose value names it.
static void withdraw_failed_condition(Checker *c, Failed_Condition *failed) {
    Ast *condition = failed->condition;
    Array<Decided_Name> &names = c->file->decided_names;
    // Mostly none has changed, and then there's nothing to look for.
    while (failed->noted < failed->noted_end && !names[failed->noted].changed) failed->noted++;
    for (s64 m = failed->said; m < failed->said_end; m++) {
        Diagnostic *said = &c->diag->messages[m];
        Position at = said->pos, start = at, end = said->end.line ? said->end : at;
        if (same_position(at, condition->pos)) {
            start = condition->start;
            end = condition->span_end;
        }
        for (s64 i = failed->noted; i < failed->noted_end; i++) {
            Decided_Name *name = &names[i];
            if (!name->changed || !(same_position(name->at, at) || within(c, name->at, start, end))) continue;
            array_add(&c->withdrawn_messages, m);
            break;
        }
    }
}
```

In `decide_if`, around the condition's check:

```cpp
        s64 noted = c->file->decided_names.count, said = c->diag->messages.count;
        bool worked_out = check_if_condition(c, arm->condition);
        if (c->deciding && c->diag->messages.count > said) {
            array_add(&c->file->failed_conditions, {arm->condition, noted, c->file->decided_names.count, said,
                                                    c->diag->messages.count});
        }
```

- [ ] **Step 5: Withdraw them.** In `check_decided_names` every use is looked at now, not only the first that changed, so the `said` test moves down:

```cpp
        s64 before = c->diag->messages.count;
        Ast *now = check_top_level_name(c, read->name, read->at);
        // ... Task 1's tests of a name that didn't change, of the import's own scope and of an alias
        read->changed = true;
        if (now && is_broken_entry(now)) continue;
        if (table_get(&said, meant)) {
            // Two imports' name is told at each use looked up: once here.
            if (before < c->diag->messages.count) array_add(&c->withdrawn_messages, before);
            continue;
        }
        if (now) say_in_a_branch(c, read->name, read->at, now, !read->decl && !written_in_a_branch(c, now));
```

after the loop, before the lists are freed:

```cpp
    Array<Failed_Condition> *failed = &c->file->failed_conditions;
    for (s64 i = 0; i < failed->count; i++) withdraw_failed_condition(c, &(*failed)[i]);
```

and in `withdraw_repeated_not_a_type`, before the loop over the notes:

```cpp
    // What a condition said of a name that means something else now, and an
    // ambiguity's second message. Before the notes, so an alias keeps the
    // first of those left. Those from kept_messages on are gone already.
    for (s64 i = 0; i < c->withdrawn_messages.count; i++) {
        s64 m = c->withdrawn_messages[i];
        if (m < d->messages.count) withdraw[m] = true;
    }
```

- [ ] **Step 6: The spec**, 4.9: in the errors still said, "conditions' errors" becomes "conditions' errors (but not one at the name, about a value it is written in, or at the condition's own operator: `must be a bool, not 'int'` of an import's `N`)".

- [ ] **Step 7: Run `bin/unit-tests condition`.** All pass.

### Task 3: A named import and what a branch gives (#444, shapes 1 and 2)

**Files:**
- Modify: `src/checker.cpp` (`seen_from`, `check_in_a_branch`, `report_not_public`), `src/check.h`
- Test: `tests/unit/test_checker.cpp`
- Spec: 4.9

It needs neither of the others.

- [ ] **Step 1: Write the test**, `a_condition_and_a_named_import`. Modules: `config` is `#if false { GIVEN :: true; Byte :: u8; Box :: struct (T: Type) { v: T; } J :: #import "m"; OWN :: 3; }`⏎`#scope_module`⏎`#if true { HID :: true; }`⏎`OWN :: true;`, `sound` is `C :: #import "config";`, `loud` is `#if true { C :: #import "config"; }`.

| Program | Error |
|---|---|
| `#if true { #import "sound"; }`⏎`#if C.OWN { }`, and `#import "sound";`⏎`#if C.OWN { }` | `2:5: unknown identifier 'C'` |
| `#import "loud";`⏎`#if size_of(C.Byte) == 1 { }` | `2:13: unknown identifier 'C'` |

With `C :: #import "config";` on line 1:

| Line 2 | Error |
|---|---|
| `#if C.GIVEN { }` | `2:7: 'GIVEN' is declared` IN |
| `#if size_of(C.Byte) == 1 { }`, `#if size_of(C.Box(int)) == 8 { }` | `2:15: 'Byte' is declared` IN, `2:15: 'Box' is declared` IN |
| `#if C.HID { }`, `#if C.J { }`, `#if C.NONE { }` | `2:7: 'HID' isn't one of config's public names`, and so on |
| `#if C.OWN { }` | `2:7: 'OWN' isn't one of config's public names; it's #scope_module, at DIR/modules/config/module.rig:4:1` |
| `#if true { NONE :: true; }`⏎`#if C.NONE { }` | `3:7: 'NONE' isn't one of config's public names` |
| `f :: () { x := C.GIVEN; }` | `2:18: 'GIVEN' isn't one of config's public names` |

- [ ] **Step 2: Run it.** Main says `'C' is imported by an #import` IN and `'C' is declared` IN in the first table, and `isn't one of config's public names` of `GIVEN`, `Byte` and `Box`.

- [ ] **Step 3: The code.** In `seen_from`:

```cpp
    if (decl->kind == AST_LOAD || !public_in(v, scope)) return false;  // a named import isn't passed on
```

`check_in_a_branch` has a new last parameter, `s32 module = -1`, the scope of the module whose name it is:

```cpp
            Ast *decl = n->declarations[i].decl;
            found = module < 0 ? seen_from(c, decl, at)
                               : check_scope_of(c, decl->pos.file) == module && decl->kind != AST_LOAD &&
                                     public_in(ast_visibility(decl), module);
            if (found && place != BRANCH_NAME_WRITTEN) joined = decl;
```

and `report_not_public`, before it asks `lost_declarations`:

```cpp
    if (!hidden && c->deciding && check_in_a_branch(c, name, at, scope)) return;
```

- [ ] **Step 4: The spec**, 4.9: "A name the condition's file would see (section 2.14) declared in a branch" becomes "A name the condition's file would see (section 2.14), or reach through a named import, as `C.LEVEL`, declared in a branch".

- [ ] **Step 5: Run `bin/unit-tests condition`.** All pass.

### Task 4: Two modules in load order (#444, shape 3)

**Files:**
- Modify: `src/ast.h` (`Decided_Name`), `src/checker.cpp` (`note_decided_name`, `the_import_that_has`, `check_decided_names`)
- Test: `tests/unit/test_checker.cpp`

It needs Task 2's `withdrawn_messages`.

- [ ] **Step 1: Write the test**, `a_condition_names_two_modules_in_load_order`. Module `m` is `DEBUG :: true;`⏎`N :: 3;`, `n` is `DEBUG :: false;`. BOTH is `'DEBUG' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at DIR/modules/n/module.rig:1:1); import one by name, as in M :: #import "m";`.

| Program | Errors |
|---|---|
| `#if true { #import "m"; }`⏎`#if DEBUG { }`⏎`#import "n";`⏎`#import "m";`⏎`main :: () { x := DEBUG; y : int = "a"; }` | `2:5: BOTH`, `5:19: BOTH`, `5:36: a value of type 'string' doesn't convert to 'int' implicitly` |
| `#if true { #import "m"; N :: true; }`⏎`#if N { }`⏎`#if DEBUG { }`⏎`#import "n";`⏎`#import "m";` | `2:5: 'N' is declared` IN, `3:5: BOTH` |
| `#import "m"; #import "n";`⏎`#if DEBUG { }`⏎`#if true { DEBUG :: true; }` | `2:5: BOTH` |

- [ ] **Step 2: Run it.** At `2:5` main says n's, then m's, `as in N :: #import "n";`.

- [ ] **Step 3: The code.** `Decided_Name` gains `s64 ambiguous;`, before `changed`: the message that says two imports have it, -1 from `note_decided_name`. In `the_import_that_has`, before `say_ambiguous`:

```cpp
        // Said again at the end, in load order (check_decided_names).
        if (c->deciding && !check_said_ambiguous(c, at)) {
            array_add(&c->file->decided_names, {name, at, nullptr, c->diag->messages.count, false});
        }
```

In `check_decided_names`, right after the lookup:

```cpp
        if (read->ambiguous >= 0) {
            // Said by a decider, in the order the files were read: it says
            // what was said now, in load order (issue #444).
            if (before < c->diag->messages.count) {
                c->diag->messages[read->ambiguous].message = c->diag->messages[before].message;
                array_add(&c->withdrawn_messages, before);
            }
            continue;
        }
```

- [ ] **Step 4: Run both suites**, debug and release, Windows and Linux. The prototype at 7bd4465d, 0 failed:

| System | Build | Unit tests | run-tests |
|---|---|---|---|
| Windows | debug | 2302 passed, 1 skipped | 3947 passed, 5 skipped |
| Windows | release | 2302 passed, 1 skipped | 3947 passed, 5 skipped |
| Linux | debug | 2286 passed | 3918 passed, 6 skipped |

## Release note

- **Fixed:** a built-in type's name that a top-level `#if`'s condition compares, `#if u8 == T`, no longer means the type there and a constant `u8`, declared or imported in a branch, in the rest of the program: that's an error at the condition. A condition with such a name, or with an import's name that a branch declares too, gives that one error, not a second about the name's old value. A condition that uses a named import's name (`C.DEBUG`) says that a branch declares it when one does, and two modules are named in load order.

## Settled

- **A file that only a branch reads, whose own `#import` shows a constant called `u8`:** `#if u8 == u16` there is refused, as everywhere else. The name has two meanings, which is what #449 is about, and the reader sees the import right above the `#if`. A phrase of 4.9 changes, and a program that's accepted today is refused. Reading the constant in the condition instead would change what such a program means with no error.
- **Task 2 is kept,** in 45 lines: without it Task 1 gives two errors where main gives one, and #445 stays open. The first version looked for the node at each error's place, in the condition and in every declaration, and kept the name in the condition that reached each noted one. That was larger than Task 1, and grew with each review, for shapes hardly any program has. The rule is now the one of Decision 5, and those shapes are Limits.
- **One commit for each task,** in order: 1 and 3 stand alone, 2 needs 1, and 4 needs 2.
