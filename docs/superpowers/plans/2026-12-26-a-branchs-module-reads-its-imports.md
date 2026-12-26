# A branch's module reads its imports in its own `#if`s (issue #442) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a module that only a top-level `#if`'s branch imports, or a file that only a branch loads, has `#if`s of its own that read the names its `#import`s show of a module read outside every `#if`. Today such a name is `unknown identifier` or `unknown type`, though the file sees it, and a named import's is refused as a branch's.

**Architecture:** the top-level `#if`s are decided by a checker of their own, the decider, which knows the declarations and the `#import`s read before the first decision, the base. It already keeps an index of what joined the program since, to say why a name is refused. That index now keeps, by scope and by file, the names that joined and the `#import`s written outside every `#if`. A condition in a file a branch read, when the base has no answer for a name, looks through those `#import`s at the base's declarations. What it finds is noted, and looked up again at the end, as #441 does for every other name an import gave.

**Tech Stack:** C++ (`src/checker.cpp`, two lists in `check.h`, a flag in `ast.h` that `parser.cpp` sets), the unit tests, one program in `tests/run` with three modules.

**Spec:** `docs/rig-spec.md` 2.13, 2.14, 4.9.

**Prototype:** the whole change, tests and spec included, was built against main at f891481f and gave the results below. It isn't in the repository. The code here is the prototype's, copied. Built again on main at 7b81b018 (#443), it gives the results of the steps below, the Windows debug counts of Task 2 included.

## Global Constraints

- A program main accepts is accepted, and means the same.
- What main finds for a name, it finds as before: the new look comes last, for a condition in a file a branch read, where main has nothing.
- No message is new, and none is reworded.
- A program with no top-level `#if`, or with none in what a branch reads, gives the same output and takes the same time.
- One mistake gives one error (Limits say where it doesn't), and a build never succeeds after a mistake with no error.
- Comments are full sentences, wrapped like their neighbours. No expected output depends on the system.

## Facts (main at f891481f)

1. **The issue reproduces**, for a constant, a type, a generic struct and an enum; for a plain import and one after `#scope_file`; in the module's `module.rig`, in a file it loads, in a module it imports, and in a file a branch loads into the program's own scope. With a named import, `C :: #import "config"; #if C.DEBUG`, it's `'C' is imported by an #import in a top-level #if, so it can't decide another top-level #if`.
2. **Why.** `check_top_level_name` looks in the imports of a scope only if the scope was there when the decider was made. For a file a branch loads into an older scope, it looks in the imports the scope had then.
3. **Two questions, kept apart.** Whether a name may decide a condition hangs on where it's *declared*: outside every `#if`, in a file read outside every `#if`. Whether the condition's file sees it hangs on the *`#import`s*. The files outside every `#if` are all read before the first condition is decided, so a module imported both outside and in a branch is one of them, whichever `#import` is first in the file. The spec says "a file that **only** a taken branch loads"; the code compares the file's number with `Ast_File.base_files`, and the decider's tables hold no other file's names. Both orders build on main when the condition is in the main file, and with the prototype when it's in the branch's module.
4. **An `#import` in a branch shows a condition nothing, on main.** With `config` read through another module, `#if true { #import "config"; } #if DEBUG { }` is `unknown identifier 'DEBUG'`. The unit test `if_condition_name_of_a_module_read_before_the_branches` holds it. The spec doesn't say it.
5. **A module's own names, when only a branch reads it, can't decide its `#if`s.** `LEVEL :: 2; #if LEVEL > 1 { }` there is `'LEVEL' is imported by an #import in a top-level #if, ...`. The spec says the same: "declared [...] in a file that only a taken branch loads and that has been read by then, reached from another top-level condition". Main and the spec agree, so nothing changes here (Settled, at the end).
6. **17,000 random programs, 0 wrong.** Each has 2 to 5 modules and up to 3 files of the program's, read outside every `#if`, in branches or both; plain, named and file-only imports; `#scope_module` and `#scope_file` names; constants, types, structs, enums, generic structs and chains of them; conditions in every file, nested ones too. A model of 2.13, 2.14 and 4.9 written apart from the checker gives each program's answer: accepted, or each error's file, line, kind and name. It was run with main's rule and with the new one, and each compiler gave its own model's answer in all.

   | Main | Prototype | Programs |
   |---|---|---|
   | refuses | accepts | 7,748 |
   | accepts | accepts, same output | 1,859 |
   | refuses | refuses, same errors | 2,075 |
   | refuses | refuses, other errors, those of the new rule | 5,318 |
   | accepts | refuses | 0 |

   Every tenth accepted program of 13,500 was built by the prototype, and by main if it accepts it: 946 builds. Its top-level `#run`s print which branches were taken and what each name means in each file: 15,727 values, all as the model has them.
7. **No name gets two meanings.** 2,000 of those programs ran through a build that looks up again, at the end of a check with no error, every name the decider looked up, whatever it found and wherever: none changed.
8. **The editor agrees.** For 1,500 of them an untrusted `rig lsp-check` has the errors `rig check` has. In 5 of those that both compilers refuse, its index differs from main's: it has links for the names that are now found and, in two, the branch that is now decided.
9. **#436's programs** (4,200, a name a branch hides or brings a second of) give what main gives, 200 of them built and run too. 2,400 programs of this issue's shape, broken a token at a time: no crash, no hang, no failure without an error, and the editor says the same.
10. **Every tracked `.rig` file** (1,036, all but the two that loop on purpose) gives the same output with `rig check` and an untrusted `rig lsp-check`. So do the 13 files of the `rig-json` module, and its tests.
11. **Time**, `rig check`, release build, medians in seconds. Main refuses the programs with the modules in a branch, so the same with the `#import`s outside is beside them. At half these sizes the columns are as close to each other, so nothing grows faster than on main.

    | Input | Prototype | Main, imports outside | Main, refused |
    |---|---|---|---|
    | 400 modules in a branch, each 10 `#if`s on names of 10 of 40 imports | 0.833 | | 0.831 |
    | 200 of them | 0.523 | 0.503 | 0.520 |
    | 1,000 modules in a branch, half with a `DEBUG` of their own, half reading `config`'s | 0.788 | 0.776 | 1.105 |
    | 2,000 files a branch loads, each with its `#import` and `#if` | 0.327 | 0.295 | 0.369 |
    | 1,000 branches, each loading one such file; `config` has 5,000 constants | 0.149 | | 0.145 |
    | one module in a branch: 20,000 `#if`s on names of 40 imports | 0.108 | 0.104 | 0.067 |

    What both accept, 21 runs each, main then the prototype: 1,000 modules in a branch whose `#if`s read `OS` alone, 0.398 and 0.387; 20,000 structs, constants and procedures with no `#if`, 0.191 and 0.189; 20,000 `#if`s on `OS` and a constant of the program's, 0.073 and 0.073; 5,000 `#if`s on structs of an import's types, 0.061 and 0.060; 10,000, each on a constant of one of 40 imports, 0.058 and 0.058. Main timed against a copy of itself differs as much.

## Decisions

1. **Look through the new files' `#import`s, last.** Three ways were compared:
   - *Declare the new scopes in the decider's own tables.* The names a branch gave would sit among the base's, each lookup having to tell them apart, and a condition in the main file would begin to see what a branch's file imports. The lists beside the old tables leave every answer main has.
   - *Look only through the imports, without the names that joined.* A module's own `N :: true;` hides an import's `N :: 3;`, so the condition would be worked out with the wrong one, and a false `must be a bool, not 'int'` said first. The names are kept for that.
   - *Make the decider again when files were read.* Four lines in `load.cpp`, and wrong: it accepts names a branch gave, which the spec refuses (`LEVEL` of fact 5, for one). It also declares the whole program again for each branch that reads a file: fact 11's row of 1,000 branches takes 0.460 instead of 0.149.
2. **A name a branch gave is still refused, at once, as main says it**: the module's own, one of a module only a branch read, and one a branch gave a module read outside. `name_since_the_base` returns null for it, and `check_in_a_branch` says why. If two modules have the name and one is a branch's, it's that message too.
3. **Two modules read outside that have the name** are `'DEBUG' is both config's (at ...) and other's (at ...); import one by name, ...`, at the use. Main says `unknown identifier`.
4. **A named import counts as an `#import`, not as a name a branch declared.** By the letter of 4.9, `C` in a file only a branch reads is such a name. But `C.DEBUG` is `config`'s constant, declared outside every `#if`, which that file sees: what 4.9 lets a condition use. The spec gets the exception (Task 2). A `C` written in a branch, or one of a module only a branch reads, is refused as today.
5. **An `#import` in a branch shows nothing, as today** (fact 4), in the new files too. The parser marks it (`Ast_Load.in_branch`). Otherwise whether a condition can be decided would hang on which branch was taken.
6. **A condition in a file read outside every `#if` sees what it did.** After `#if true { #load "x.rig"; }`, with an `#import "config";` in `x.rig`, the main file's `#if DEBUG` stays `unknown identifier`, for the same reason.

## Limits

- **A module's own constants still can't decide its `#if`s when only a branch reads it** (fact 5), nor can a name for an import's, `D :: DEBUG;`.
- **Two messages are less good than today's**, each what main says when the same module is imported outside every `#if`:
  - `#if C.GIVEN`, where one of `config`'s own `#if`s declares `GIVEN`, is `'GIVEN' isn't one of config's public names`. It was `'C' is imported by an #import in a top-level #if, ...`.
  - `#if N { }` and then `#if true { N :: true; }`, where `config` has `N :: 3;`, is two errors, `must be a bool, not 'int'` and `'N' is imported by an #import in a top-level #if, ...`. It was `'N' is declared in a top-level #if, ...` alone. Two such errors are among the limits of #441's plan.
- **A name that a later branch hides may be told by its `#import` or `#load`**, where main says `is declared in a top-level #if`: it's said at the end now, when the branch is known. 4.9 has both.
- **A name that is a built-in type's too still means the type**, as on main: where `config` has `u8 :: 3;`, `#if u8 == 3` in a branch's module is `'==' compares a type only with a type, as in T == int`, though `u8` is `config`'s constant anywhere else there. The prototype found the constant, so `#if u8 == u16`, which main accepts, took the other branch when `config` had `u16 :: 3;` too, or was refused.

## Review Focus

1. **`joined_scopes` and `joined_files` hold every scope and file read so far** when `name_since_the_base` looks in them, a tree no loader made included (its one scope, the program's). `index_branches` makes them, and is called first. An early prototype missed that tree, and the unit tests stopped at an assertion.
2. **A null from `name_since_the_base` for a name that joined must have an error.** `check_in_a_branch` finds it in the same index, and sees at least what the new lists see (`seen_from` counts the `#import`s in branches too).
3. **A named import whose module isn't there** (`imports` is -1) is returned, so nothing more than `there's no module 'x'` is said. Main says two.
4. **Another change to `src/checker.cpp` may land first** (#438's, PR #448; #440's is in, as #443). Apply the edits by the text around them, not by line.

---

### Task 1: The imports of what a branch reads

**Files:**
- Modify: `src/ast.h` (`Ast_Load`), `src/parser.cpp` (`take_visibility`), `src/check.h` (`Checker`, a comment), `src/checker.cpp` (`check_top_level_name`, `declare_imports`, `free_checker_fields`, `index_branches`), `src/checker.h` (a comment)
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests**, before `TEST(an_enum_over_a_named_imports_type)`:

```cpp
// A program of modules/m, read outside every #if, and a module or a file a
// branch reads, for the three tests below: modules/sound/module.rig and
// part.rig beside it, x.rig, main.rig, each empty when null, and what
// checking it says.
struct Branch_Read_Case {
    const char *sound;
    const char *part;
    const char *x;
    const char *main;
    const char *said;
};

static void check_branch_read_cases(Arena *a, String dir, const Branch_Read_Case *cases, s64 count) {
    for (s64 i = 0; i < count; i++) {
        const Branch_Read_Case &k = cases[i];
        write_scope_module(a, dir, "sound", "module.rig", k.sound ? k.sound : "");
        write_scope_module(a, dir, "sound", "part.rig", k.part ? k.part : "");
        CHECK(os_write_file(string_printf(a, STR_FMT "/x.rig", STR_ARG(dir)), str(k.x ? k.x : "")));
        CHECK_STR(check_scoped(a, dir, string_cstr(a, string_printf(a, "%s\nmain :: () { }\n", k.main))), k.said);
    }
}
```

  `TEST(a_condition_in_what_a_branch_read_uses_what_was_read_outside)`: `m` is `DEBUG :: true;\nByte :: u8;\nBox :: struct (T: Type) { v: T; w: T; }\nLEVEL :: size_of(Pair) + 1;\nPair :: struct { a: Byte; b: Box(Byte); }\nMode :: enum Byte { A; B; }`, `other` is `#import "m";`, `loud` is `#import "sound";`, and main is `#import "m";\n#if true { #import "sound"; }` where the table names no other. IF(C) stands for `#if C { ZERO :: 0; } else { ZERO :: 1; }` and USES for `f :: () { n := 1 / ZERO; }`, so a true condition is `division by zero`, at the place given:

  | `sound`, and the others | Place |
  |---|---|
  | `#import "m";\nIF(C)\nUSES`, C being each of `DEBUG`, `size_of(Byte) == 1`, `size_of(Box(Byte)) == 2`, `LEVEL == 4 && Mode.B != .A` | `modules/sound/module.rig:3:18` |
  | `M :: #import "m";\nIF(M.DEBUG && size_of(M.Box(M.Byte)) == 2)\nUSES` | the same |
  | `IF(DEBUG)\n#import "m";\nUSES` | the same |
  | `#scope_file\n#import "m";\nIF(DEBUG)\nUSES` | `modules/sound/module.rig:4:18` |
  | `#load "part.rig";\n#import "m";`, `part.rig` being `IF(DEBUG)\nUSES` | `modules/sound/part.rig:2:18` |
  | `#load "part.rig";\nIF(DEBUG)\nUSES`, `part.rig` being `#import "m";` | `modules/sound/module.rig:3:18` |
  | `#import "m";\nIF(DEBUG)\nUSES`, main's branch importing `loud`, then `m` and `sound`, with the `#import "m";` outside after the `#if` and before it | the same, each |
  | none; `x.rig` being `#import "m";\nIF(DEBUG)\nUSES` and main `#import "other";\n#if true { #load "x.rig"; }` | `x.rig:3:18` |
  | `#import "types";\ns8 :: #import "types";\nIF(u8 != u16 && s8 != s16)\nUSES`, `types`, which main imports, being `u8 :: 3;\nu16 :: 3;` | `modules/sound/module.rig:4:18` |

  `TEST(a_condition_in_what_a_branch_read_uses_nothing_a_branch_gave)`: `m` is `DEBUG :: true;\nN :: 3;\n#if true { GIVEN :: true; }\n#scope_module\nOWN :: true;`, `n` is `DEBUG :: true;`, `late` is `LATE :: true;\nDEBUG :: true;`, and main is `#import "m";\nK :: #import "n";\n#if true { #import "sound"; }`. IMPORTED stands for `is imported by an #import in a top-level #if, so it can't decide another top-level #if`, and the place is in `modules/sound/module.rig`:

  | `sound` | Said |
  |---|---|
  | `LEVEL :: 2;\n#if LEVEL > 1 { }` | 2:5: `'LEVEL'` IMPORTED |
  | `#import "m";\nD :: DEBUG;\n#if D { }` | 3:5: `'D'` IMPORTED |
  | `#import "m";\nN :: true;\n#if N { }` | 3:5: `'N'` IMPORTED |
  | `#import "late";\n#if LATE { }` | 2:5: `'LATE'` IMPORTED |
  | `L :: #import "late";\n#if L.LATE { }` | 2:5: `'L'` IMPORTED |
  | `#import "m";\n#import "late";\n#if DEBUG { }` | 3:5: `'DEBUG'` IMPORTED |
  | `#import "m";\n#if GIVEN { }` | 2:5: `'GIVEN' is declared in a top-level #if, so it can't decide another top-level #if` |
  | `#if true { M :: #import "m"; }\n#if M.DEBUG { }` | 2:5: `'M'` IMPORTED |
  | `#if true { #import "m"; }\n#if DEBUG { }` | 2:5: `unknown identifier 'DEBUG'` |
  | `#import "m";\n#if OWN { }` | 2:5: `unknown identifier 'OWN'` |
  | `M :: #import "m";\n#if M.OWN { }` | 2:7: `'OWN' isn't one of m's public names; it's #scope_module, at DIR/modules/m/module.rig:5:1` |
  | `#import "n";\n#import "m";\n#if DEBUG { }` | 3:5: `'DEBUG' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at DIR/modules/n/module.rig:1:1); import one by name, as in M :: #import "m";` |

  and one with no `sound`: `x.rig` is `#import "m";\n#if DEBUG { }`, main is `O :: #import "m";\n#if true { #load "x.rig"; }\n#if DEBUG { }`, and `main.rig:3:5: unknown identifier 'DEBUG'` is the one error.

  `TEST(a_name_a_branchs_file_read_keeps_its_meaning)`: `m` is `Byte :: u8;`, `n` is `Byte :: u16;`, `other` is `#import "m";`, main is `#import "m";\n#if true { #import "sound"; }`. Each `sound` starts with `#import "m";\n#if size_of(Byte) == 1`, and the place is its 2:13:

  | What follows | Said |
  |---|---|
  | ` { Byte :: u16; }\nX : u8 = 300;` | `'Byte'` IMPORTED, alone |
  | ` { #load "part.rig"; }`, `part.rig` being `Byte :: u16;` | `'Byte'` IMPORTED |
  | ` { #import "n"; }` | `'Byte' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at DIR/modules/n/module.rig:1:1); import one by name, as in M :: #import "m";` |
  | ` { #import "m"; } else { Byte :: u16; }` | nothing |

  and with no `sound`, `x.rig` being `#import "m";\n#if size_of(Byte) == 1 { }` and main `#import "other";\n#if true { #load "x.rig"; }\n#if true { Byte :: u16; }`: `x.rig:2:13: 'Byte' is declared in a top-level #if, so it can't decide another top-level #if`.

- [ ] **Step 2: Run them:** `bin/unit-tests a_condition_in_what` and `bin/unit-tests a_name_a_branchs`. Expected: `0 passed, 2 failed` and `0 passed, 1 failed`, with `got "modules/sound/module.rig:2:5: unknown identifier 'DEBUG'` first.
- [ ] **Step 3: The flag.** In `src/ast.h`, in `Ast_Load` after `visibility`:

```cpp
    bool in_branch;     // the parser's: written in a top-level #if's branch, so what it imports decides no
                        // top-level #if (spec 4.9)
```

  In `src/parser.cpp`, `take_visibility`'s `case AST_LOAD` sets it too: `((Ast_Load *)decl)->in_branch = p->branches > 0;`.

- [ ] **Step 4: The lists.** In `src/check.h`, in `Checker` after `branch_names`:

```cpp
    // A decider's too, brought up to date with branch_names: what joined the
    // top level since the base, through the branches taken, by scope and, the
    // #scope_file names and imports, by file. Apart from check_scopes, as only
    // the conditions in the files the branches read see any of it
    // (checker.cpp's name_since_the_base). An #import written in a branch
    // isn't among the imports.
    Array<Check_Scope> joined_scopes;  // by Ast_File.scopes index
    Array<Check_Scope> joined_files;   // by file (Position.file)
```

  The end of `check_scopes`' comment there, "one it lacks declares nothing it knows", becomes "one it lacks declares nothing a condition may use, but its imports do (joined_scopes)". `check_top_level_name`'s comment ends: "For a use in a file a top-level #if's branch read, a decider looks last in what such files' #imports show (checker.cpp's name_since_the_base)."

  In `src/checker.cpp`, `free_checker_fields` frees each one's `names` and `imports`, then the two lists, with `check_scopes`: one loop over `Array<Check_Scope> *all[] = {&c->check_scopes, &c->joined_scopes, &c->joined_files};` does the three.

- [ ] **Step 5: `check_top_level_name`.** Its loop over the imports, and what follows it, become two functions, so the new look uses them too. Before it:

```cpp
// What the public names of some imported scopes have of a name: the first
// two different declarations in load order, and a guess, kept for when
// there's no other.
struct Imported_Name {
    Ast *first;
    Ast *second;
    Ast *guess;
};

// Adds to *found what the scopes of `imports` have of `name`, a module
// imported twice giving one declaration.
static void look_in_imports(Checker *c, Array<s32> *imports, String name, Imported_Name *found) {
    for (s64 i = 0; i < imports->count; i++) {
        Ast *decl = public_name(c, (*imports)[i], name);
        if (!decl || decl == found->first || decl == found->second) continue;
        if (is_guessed_entry(decl)) {
            if (!found->guess) found->guess = decl;
            continue;
        }
        if (!found->first || ast_before(c->file, decl->pos, found->first->pos)) {
            found->second = found->first;
            found->first = decl;
        } else if (!found->second || ast_before(c->file, decl->pos, found->second->pos)) {
            found->second = decl;
        }
    }
}

// What `name` at `at` means, the imports having it (`found`, its first set):
// that one, or neither of two, said unless quiet.
static Ast *the_import_that_has(Checker *c, String name, Position at, bool quiet, Imported_Name *found) {
    if (found->second && !quiet) {
        say_ambiguous(c, name, at, found->first, found->second);
        return nullptr;
    }
    // A branch may yet hide it or bring another (check_decided_names).
    // Nothing found elsewhere can change so: a second declaration of a name
    // in its own set is an error of its own (declare_top_level), as one of
    // Preload's names is.
    if (c->deciding) array_add(&c->file->decided_names, {name, at, found->first});
    return found->first;
}

static Ast *name_since_the_base(Checker *c, String name, Position at, bool quiet);
```

  In the function, `Ast *guess` becomes `Imported_Name imported = {};`, its `guess` the one kept from the file's and the scope's own names. From the comment on the imports' public names to the end it becomes:

```cpp
    // The imports' public names, the file's and its scope's together.
    if (at.file >= 0 && at.file < c->file_imports.count) look_in_imports(c, &c->file_imports[at.file], name, &imported);
    if (scope < c->check_scopes.count) look_in_imports(c, &c->check_scopes[scope].imports, name, &imported);
    if (imported.first) return the_import_that_has(c, name, at, quiet, &imported);
    if (imported.guess) return imported.guess;
    // Preload's, which every scope sees.
    s32 preload = c->file->preload_scope;
    Ast *preloads = preload != scope ? public_name(c, preload, name) : nullptr;
    // Then, for a condition in a file a branch read, what its imports show.
    if (preloads || !c->deciding || at.file < c->file->base_files) return preloads;
    return name_since_the_base(c, name, at, quiet);
}
```

- [ ] **Step 6: What joined.** `declare_imports`' test for a scope listed already becomes a function before it, `static void add_import(Array<s32> *imports, s32 scope)`, which adds `scope` unless it's there. `declare_imports` calls it: `add_import(file_only ? &c->file_imports[holder] : &c->check_scopes[scope].imports, load->imports);`. Its comment ends: "A decider knows the loads read when it was made here, and those of the files the branches read apart (Checker.joined_scopes)."

  Before `index_branches`' comment:

```cpp
// Adds `decl`, which declares `name` and joined the top level since the
// base, to the index in `place`, and to the names that joined its scope, or
// its file when it's #scope_file (Checker.joined_scopes, joined_files): the
// first of a name, a guess giving way to any other (Ast_Proc.is_guess).
static void index_joined_name(Checker *c, Branch_Name_Place place, String name, Ast *decl) {
    index_branch_name(&c->branch_names, place, name, decl);
    s32 file = decl->pos.file;
    bool file_only = ast_visibility(decl) == VISIBILITY_FILE;
    Check_Scope *joined = file_only ? &c->joined_files[file] : &c->joined_scopes[check_scope_of(c, file)];
    Ast **found = table_get(&joined->names, name);
    if (!found || is_guessed_entry(*found)) table_put(&joined->names, name, decl);
}
```

  In `index_branches`, the loops over `procs` and `globals` call it in place of `index_branch_name(n, ...)`. The lists grow first, after `n`:

```cpp
    // The program's scope alone in a tree no loader made, as in declare_top_level.
    s64 scopes = file->scopes.count ? file->scopes.count : 1;
    while (c->joined_scopes.count < scopes) array_add(&c->joined_scopes, Check_Scope{});
    while (c->joined_files.count < c->diag->files.count) array_add(&c->joined_files, Check_Scope{});
```

  and the body of the loop over `loads`, after `load`, becomes the following. The rest stays; the comment above says "named imports among them, and the #imports that did in files the branches read (Checker.joined_scopes), then".

```cpp
        if (load->alias.count) {
            index_joined_name(c, BRANCH_NAME_LOAD, load->alias, load);
        } else if (load->imports >= 0 && !load->in_branch) {
            s32 holder = load->pos.file;
            bool file_only = load->visibility == VISIBILITY_FILE;
            Check_Scope *joined = file_only ? &c->joined_files[holder] : &c->joined_scopes[check_scope_of(c, holder)];
            add_import(&joined->imports, load->imports);
        }
```

- [ ] **Step 7: The look.** After `index_branches`:

```cpp
// The declaration `name` means at `at`, in a file a branch's #load or
// #import read, when what a decider knew from the start has none for it
// (check_top_level_name): one of the base's all the same, outside every #if
// (spec 4.9), which an #import written outside every #if shows at's file, in
// that file or in another of its scope a branch read; or a named import, C,
// there, of a module of the base's, to reach one by, C.DEBUG. Null for a name
// that joined the top level through a branch, which check_in_a_branch then
// says: one of at's own scope, which hides an import's as ever, or one that
// a module it imports has; and null for none's. What the branches taken from
// here on change of a name found so is told at the end
// (check_decided_names), as of any an import had.
static Ast *name_since_the_base(Checker *c, String name, Position at, bool quiet) {
    // A built-in type's name, which a constant may have too, means the type
    // here, as when a branch declares the constant (report_undeclared).
    if (type_from_name(name)) return nullptr;
    index_branches(c);
    s32 scope = check_scope_of(c, at.file);
    Check_Scope *in_file = &c->joined_files[at.file], *in_scope = &c->joined_scopes[scope];
    Ast **own = table_get(&in_file->names, name);
    if (!own || is_guessed_entry(*own)) own = table_get(&in_scope->names, name);
    if (own && !is_guessed_entry(*own)) {
        if ((*own)->kind != AST_LOAD) return nullptr;
        Ast_Load *module = (Ast_Load *)*own;
        return !module->in_branch && module->imports < c->check_scopes.count ? module : nullptr;
    }
    // The base's imports of the scope show nothing of the base's by the name,
    // but a branch may have given one of them the name since.
    Array<s32> *of_the_base = scope < c->check_scopes.count ? &c->check_scopes[scope].imports : nullptr;
    Array<s32> *imports[] = {&in_file->imports, &in_scope->imports, of_the_base};
    Imported_Name imported = {};
    for (Array<s32> *scopes : imports) {
        for (s64 i = 0; scopes && i < scopes->count; i++) {
            s32 other = (*scopes)[i];
            Ast **joined = table_get(&c->joined_scopes[other].names, name);
            if (!joined || (*joined)->kind == AST_LOAD || is_guessed_entry(*joined)) continue;
            if (public_in(ast_visibility(*joined), other)) return nullptr;
        }
        if (scopes) look_in_imports(c, scopes, name, &imported);
    }
    return imported.first ? the_import_that_has(c, name, at, quiet, &imported) : imported.guess;
}
```

  In `src/checker.h`, among the decider's rules, after "(unless a load or a condition has failed, or a block comment is never closed).", the paragraph going on after it on the same line, wrapped again, with "A #run reached from a condition, ...":

```cpp
//   closed). A condition in a file a branch read uses the base's names too,
//   as the #imports show them that such files of its scope have outside every
//   #if, a named import's name with them (issue #442, checker.cpp's
//   name_since_the_base); any other condition sees nothing of those files'
//   #imports.
```

- [ ] **Step 8: Run** the filters of Step 2, then `a_name_a_condition`, `if_condition` and `decider`. Expected: `2 passed`, `1 passed`, `2 passed`, `10 passed`, `5 passed`, none failed. Commit: `A branch's module reads its imports in its own #ifs`.

### Task 2: A program, the spec, and the whole suites

**Files:**
- Create: `tests/run/if_in_a_branchs_module.rig`, `.out`, `tests/run/modules/settings/module.rig`, `tests/run/modules/sound/module.rig`, `tests/run/modules/sound/mixer.rig`, `tests/run/modules/echo/module.rig`
- Modify: `docs/rig-spec.md`

- [ ] **Step 1: The program**, `if_in_a_branchs_module.rig`:

```
// sound, a module only a top-level #if's branch imports, and echo, which
// sound imports, have #ifs of their own that read settings' names (issue
// #442, spec 4.9): settings is read outside every #if too, here, so they may.
#import "Basic";
#import "settings";

#if OS == OS { #import "sound"; }

main :: () {
    play();
    print("main: {}\n", CHANNELS);
}
```

  its `.out`:

```
play: verbose, 2 channels, a frame of 4
echo: stereo
main: 2
```

  and `settings/module.rig`, `sound/module.rig`, `sound/mixer.rig` and `echo/module.rig` in `modules`, in this order:

```
// settings, a module of tests/run's project: what the #ifs of sound and echo
// read, for if_in_a_branchs_module.rig.
VERBOSE :: true;
Sample :: struct { level: u16; }
Frame :: struct (T: Type) { left: T; right: T; }
CHANNELS :: size_of(Frame(Sample)) / size_of(Sample);
```

```
// sound, a module of tests/run's project that if_in_a_branchs_module.rig
// imports in a top-level #if's branch alone. Its #ifs, here and in
// mixer.rig, read settings' names, which it imports for both files.
#import "Basic";
#import "settings";
#import "echo";
#load "mixer.rig";

#if VERBOSE {
    play :: () { print("play: verbose, {} channels, a frame of {}\n", CHANNELS, mixed()); echo(); }
} else {
    play :: () { print("play: quiet\n"); }
}
```

```
// sound's other file: its #if reads what module.rig's #import shows.
#if size_of(Frame(Sample)) == 4 {
    mixed :: () -> int { return size_of(Frame(Sample)); }
} else {
    mixed :: () -> int { return 0; }
}
```

```
// echo, which only sound imports: settings by name.
#import "Basic";
S :: #import "settings";

#if S.CHANNELS == 2 && size_of(S.Sample) == 2 {
    echo :: () { print("echo: stereo\n"); }
} else {
    echo :: () { print("echo: mono\n"); }
}
```

- [ ] **Step 2: Run it:** `bin/run-tests --only if_in_a_branchs`. Expected: `6 passed, 0 failed`. On main 5 of the 6 fail, with `unknown identifier 'VERBOSE'` and, twice, `'S' is imported by an #import in a top-level #if, ...`.
- [ ] **Step 3: The spec.** In 4.9, "What a condition may use", after "and the structs and enums whose sizes they take).":

  > The `#if`s of a module that only a branch imports, or of a file that only a branch loads, may use such constants of the modules read outside every `#if`, whatever branches import those as well: an `#import` written outside every `#if`, in that file or in another of its scope that a branch read, shows them (but not one named as a built-in type, `u8`, which means the type), or, a named one, reaches them, as `C.DEBUG`. A constant or a type of those modules that the condition's file sees only through a plain `#import` in a branch, or, when that file is read outside every `#if`, only through one in a file a branch read, is `unknown identifier` there, or `unknown type`.

  and in the next sentence, "a file that only a taken branch loads and that has been read by then" gets "(but for such a `C`, used in a file only a branch read)" after it.
- [ ] **Step 4: Both full suites**, on Windows in debug and release and on Linux in debug. Expected on Windows: `2287 passed, 0 failed, 1 skipped` and `3930 passed, 0 failed, 5 skipped`. On Linux: `2271 passed, 0 failed` and `3901 passed, 0 failed, 6 skipped`.
- [ ] **Step 5: Compare with main** over every tracked `.rig` file, with `rig check` and an untrusted `rig lsp-check`: no file differs. Compare trees without a `.build`. Commit: `A program and the spec for a branch's module that reads its imports`.

## Release note

> A module imported only in a top-level `#if`'s branch, or a file loaded only there, can use the names it imports in its own top-level `#if`s, when their module is also read outside every `#if`: with `#import "config";` in the program and in `sound`, `#if DEBUG` in `sound` works wherever `sound` is imported. It was `unknown identifier 'DEBUG'`.

Label: `bug`.

## Settled

- **A module that only a branch imports still can't use its own constants in its `#if`s.** Main and spec 4.9 agree on it (fact 5). Allowing it changes a rule of the spec, and the decider would have to declare those files whole, so it's left for an issue of its own, if it's wanted.
- **A named import's name may be used (decision 4).** By the letter of 4.9 it was refused, so this changes the spec, and accepts programs that it refused. The maintainer decides it on the pull request. Without it, `name_since_the_base` returns null for every name of the scope's own, and the spec's exception goes.
- `main` moved to 7b81b018 (#443) after the prototype was made. It applies there unchanged, and #443 added no test, so Task 2's counts hold: without this change they are 3 and 6 fewer.
