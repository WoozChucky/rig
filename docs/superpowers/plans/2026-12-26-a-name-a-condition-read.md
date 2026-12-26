# A name a condition read keeps its meaning (issue #436) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a name that decided a top-level `#if` means one thing in the whole program. When a branch taken declares a name the condition found through an `#import`, or imports a second module that has it, that's an error, and the program doesn't build. Today it builds, with two answers for one name.

**Architecture:** while the top-level `#if`s are decided, the checker notes each name it finds among the imports' (`check_top_level_name`). Once all are decided and `check()` has declared the whole program's names, `check_decided_names` looks each up again from the same place. One that means something else gets a message main has already; nothing more is said, and no code runs.

**Tech Stack:** C++ (`src/checker.cpp`, a list in `ast.h`, a field in `check.h`), the unit tests, one program in `tests/errors`.

**Spec:** `docs/rig-spec.md` 2.14, 4.9.

**Prototype:** the whole change, tests and spec included, was built against main at 75aa601a and gave the results below. It applies to 307b456a (#439) as it is, and passes there too. It isn't in the repository. The code here is the prototype's, copied.

## Global Constraints

- A program with no top-level `#if`, or whose conditions read only `OS` and the program's own names, gives the same output and takes the same time.
- No message is new, and none is reworded.
- One mistake gives one error, and a build never succeeds after a mistake with no error.
- Comments are full sentences, wrapped like their neighbours. No expected output depends on the system.

## Facts (main at 75aa601a; 1, 4, 7, 8's `rig check` and 10 hold at 307b456a too)

1. **The issue reproduces, and not only for types.** With a module's `LEVEL :: 2;` and `K :: LEVEL + 1; #if K == 3 { LEVEL :: 7; }`, `K` prints 3 and `LEVEL` 7. A later `#if`'s branch, another file's, and an `#if` of the second module's own do the same.
2. **Why.** The conditions are worked out by a checker of its own (`check_decider_new`) that knows only what's outside every `#if`. The constants, layouts and enums it works out stay on the tree. `check()` then declares the names anew, with the branches', and doesn't redo what is worked out.
3. **Every plain name goes through one function**, `check_top_level_name`: a type's, a constant's, a generic's, a default's, an enum's member's value, in a file of any scope. So one place sees every step of a chain, however long. `M.x` is looked up in M's own names only.
4. **Only a name found among the imports' can change with no error**, but for the last of the Limits. Each other place is safe already:

   | Where the condition found it | What a branch that has another gives on main |
   |---|---|
   | the file's scope, or its `#scope_file` names | `'X' is already declared at ...` |
   | Preload's, or a predeclared name | the same, or that it's predeclared |
   | `M.x` | a second `x` in M, or a second `M`: `already declared` |
   | nowhere, but for a built-in type's name read as a value (Limits) | `'X' is declared in a top-level #if, so it can't decide another top-level #if` |
   | a plain import's names | **nothing** |

5. **An operator can't change a condition.** One the program could declare for the operands is refused in a top-level condition already, and a built-in one can't be replaced (7.13). Five programs tried.
6. **Generated programs:** 20,000. The condition reads a constant, alias, struct, enum or generic struct through 0 to 4 steps (constant, struct, array, count, enum, union, instance, alias), from a plain or `#scope_file` import, a module's loaded file, a named import, the program or Preload, in the program or a module. The branch declares it, `#load`s, `#import`s (plain, named, hidden, through a file or an `#if` of the module) or does nothing of the kind; it is the same `#if`'s, a nested one's, or a later one's of any file or scope; taken or not; in every order. The generator knows if the meaning changes:

   | Meaning | Main | Programs | Prototype |
   |---|---|---|---|
   | changes | accepts | 3,061 | one error in each, where the name is written |
   | changes | refuses, for errors that follow from it or others | 2,241 | the same one error |
   | stays | accepts | 11,784 | as main |
   | stays | refuses | 2,914 | as main, but for one (fact 7) |

   Two builds checked the rule. The prototype, with *every* lookup of the deciding noted (each place of fact 4, `M.x`'s and the silent ones too) and looked up again at the end, found no change in a program that passes. Main with the same check found a change in exactly the 3,061. In 3,000 more programs, an untrusted `rig lsp-check` said what `rig check` says.
7. **The one that differs** has `X :: #import "E";` in a branch, `X :: u8;` outside, and `enum X` read by the condition. Main says `'X' is a module, not a type` twice, of the enum and of another use, and that `X` is declared twice. The enum's is no longer said: a decider's answer isn't looked at again (Task 2).
8. **Every tracked `.rig` file** (1,033, and 1,034 at 307b456a: all but the two that loop on purpose) gives the same output with `rig check` and an untrusted `rig lsp-check`. So do the 13 files of the `rig-json` module, and its tests.
9. **Time**, `rig check`, release build, medians of 15 in seconds:

   | Input | Main | Prototype |
   |---|---|---|
   | 20,000 structs, constants and procedures, no `#if` | 0.194 | 0.193 |
   | 20,000 `#if`s on `OS` and a constant of the program's | 0.073 | 0.073 |
   | 5,000 `#if`s, each on a struct of 5 types, the program's | 0.056 | 0.056 |
   | the same, the types an import's | 0.056 | 0.058 |
   | 10,000 `#if`s, each on a constant of one of 40 imports | 0.047 | 0.056 |

   The last is the worst found: each name is looked for in all 40 modules, once more than on main. 1 microsecond a name.
10. **A branch's declaration with a syntax error says nothing on top of its own.** Written as in C (`struct Byte {`, `int Byte = 5;`, `Byte x = 5;`, `typedef struct { } Byte;`), its names are guesses (`Ast_Proc.is_guess`, more of them since #439), and a guess gives way to an import's in `check_top_level_name`: the name still means what it did. Any other (`Byte :: 3 4;`) is a broken entry, which `check_decided_names` passes over. 11 programs tried, `rig check` and `rig lsp-check` with compile-time code on and off saying the same.

## Decisions

1. **Look again at the end, not refuse at the declaration.** Refusing when a branch is taken needs the names each `#load`ed file, each import and each of *their* `#if`s bring, as they are decided, against the names read so far, and the other way round for a file read late: the scope rules a second time. Refusing any name that some branch declares, as fact 4's last-but-one row does, would refuse valid programs, whose branch isn't taken. Looking again uses the one lookup there is, once, when all is known.
2. **Only names found among the imports' are noted** (fact 4). Noting all is no simpler, costs time in every program with an `#if`, and gives errors on top of `already declared`.
3. **The messages are the ones main has.** A name that is now declared in a branch is what fact 4's row for "nowhere" says, with its `loaded by a #load` and `imported by an #import` variants; it is what the same program gets when the import isn't there. Two imports' is `'Byte' is both m's (at ...) and n's (at ...); import one by name, ...`. Both are true, and name what to change.
4. **At the first use a condition reached, once for each declaration.** That is the line whose meaning is in doubt; the declaration in the branch is a fine one by itself.
5. **Then nothing else is said, and nothing runs.** The branches were taken on a meaning the name doesn't have. Letting the check go on gave follow-on errors (`unknown identifier 'big'`, declared in the other branch; `a value of type 'u16' doesn't convert to 'u8'`), and ran a `#run` of a program that is wrong. Returning at once was tried and rejected: an editor needs the checked tree. So `check()` goes on, and what it says is dropped (`Checker.kept_messages`), by the function that drops repeated messages already. What was said before stays: syntax errors, names declared twice, a condition's own error.
6. **No error where the change is another mistake's**, said already: a second declaration in the import's own scope, or a broken declaration in the branch.
7. **`check_enum_type`'s second look goes.** It was #434's, for the name two imports bring, which is now found for every name (Task 2).

## Limits

- **Two kinds of program built with one consistent meaning and are refused now.** Spec 4.9 forbids both already, and no tracked program is of either:
  - the condition reached the name, but its answer doesn't depend on it: `#if size_of(*Byte) == 8 { Byte :: u16; }`, or a generic struct's field `p: *Byte`. Main refuses the same line when the import isn't there. A plain struct's `p: *Byte` isn't reached for its size, and stays fine.
  - the branch declares the same meaning: `Byte :: Q.Byte;` with `Q` the same module, or a second module with the same alias. A constant's or type's equality would be a rule of its own, for a program that gains nothing by the line.
- **Other mistakes wait.** Independent errors that `check()` would say show once this one is fixed (Decision 5).
- **A program with a circle, or a condition's other error, may give this one beside it.** Both are true. So may a branch that imports a second module whose `Byte` has a syntax error: it's told both, as a use of `Byte` is on main.
- **A built-in type's name read as a value may still change with no error**, as on main. A constant may be called `u8`, and an expression's `u8` is then the constant, and the built-in type when there's none: with `K :: u8 == s64;` and `#if !K { u8 :: 1; s64 :: 1; }`, or a branch's `#import` of a module with the two, `K` is false and the same expression elsewhere true. A written type, `x: u8` or `size_of(u8)`, is always the built-in one. A rule for it would be for a program nobody writes: a constant with a built-in type's name, declared only in a branch, and a condition that compares that type as a value.

## Review Focus

1. **A way for a decider to find a name in an import that isn't through `check_top_level_name`**, or with `quiet` and then use what it found. The build that noted every lookup found none.
2. **No failure without a message.** `kept_messages` is set only right after a message is said, and to a count over 0.
3. **`base_files` is now `Ast_File`'s**, as `check()`'s checker needs it for the message's `#load` and `#import` variants. It is set only when a decider is made. `reached_through` is called only after one.
4. **`decided_names` is freed by `check()`.** Nothing reads it after.
5. **#439 (issue #427) changed `src/checker.cpp` and `src/ast.h`** since the prototype, in other functions. Apply the edits by the text around them, not by line.

---

### Task 1: Look the names up again

**Files:**
- Modify: `src/ast.h` (`Decided_Name`, `Ast_File`), `src/check.h` (`Checker`), `src/checker.cpp` (`check_top_level_name`, `check_decider_new`, `reached_through`, `check_in_a_branch`, `withdraw_repeated_not_a_type`, `check`)
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests.** They replace `an_enum_keeps_the_type_a_condition_read`, whose program is now an error.

```cpp
TEST(a_name_a_condition_read_keeps_its_meaning) {
    // A name a top-level #if's condition reached through an import, which a
    // taken branch then declares, or imports a second of, would have two
    // meanings in one program (issue #436): an error, at the first use the
    // conditions reached, however many they reached. m's Byte is a u8, and
    // the other Bytes are u16s: the branch's own, loaded.rig's, n's, and
    // that of k's own #if.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_name_a_condition_read");
    write_scope_module(&a, dir, "m", "module.rig", "Byte :: u8;\nLEVEL :: 2;\n");
    write_scope_module(&a, dir, "n", "module.rig", "Byte :: u16;\n");
    write_scope_module(&a, dir, "k", "module.rig", "#if true { Byte :: u16; }\n");
    CHECK(os_write_file(string_printf(&a, STR_FMT "/loaded.rig", STR_ARG(dir)), str("Byte :: u16;\n")));
    CHECK(os_write_file(string_printf(&a, STR_FMT "/reads.rig", STR_ARG(dir)),
                        str("#if size_of(Byte) == 1 { one :: 1; }\n#scope_file\nByte :: u16;\n")));
    CHECK(os_write_file(string_printf(&a, STR_FMT "/imports.rig", STR_ARG(dir)),
                        str("#if size_of(Byte) == 1 { one :: 1; }\n#scope_file\n#import \"n\";\n")));
    const char *written = "'Byte' is declared in a top-level #if, so it can't decide another top-level #if";
    const char *read = "'Byte' is loaded by a #load in a top-level #if, so it can't decide another top-level #if";
    const char *both_n = "'Byte' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at "
                         "DIR/modules/n/module.rig:1:1); import one by name, as in M :: #import \"m\";";
    const char *both_k = "'Byte' is both m's (at DIR/modules/m/module.rig:1:1) and k's (at "
                         "DIR/modules/k/module.rig:1:12); import one by name, as in M :: #import \"m\";";
    const char *const programs[][3] = {
        // The branch declares it, whatever way the condition reached m's.
        {"S :: struct { b: Byte; }\n#if size_of(S) == 1 { Byte :: u16; }", "main.rig:2:18", written},
        {"#if size_of(Byte) == 1 { Byte :: u16; }", "main.rig:2:13", written},
        {"#if Byte == u8 { Byte :: () {} }", "main.rig:2:5", written},
        {"#if size_of(Byte) == 1 { Byte :: #import \"n\"; }", "main.rig:2:13", written},
        {"xs: [3]Byte;\n#if xs.count == 3 { Byte :: u16; }", "main.rig:2:8", written},
        {"E :: enum Byte { A; }\nS :: struct { e: E; }\n#if size_of(S) == 1 { Byte :: u16; }", "main.rig:2:11",
         written},
        {"A :: B; B :: #type [2]Byte; N :: size_of(A);\n#if N == 2 { Byte :: u16; }", "main.rig:2:23", written},
        {"Box :: struct (T: Type) { v: T; }\n#if size_of(Box(Byte)) == 1 { Byte :: u16; }", "main.rig:3:17", written},
        {"Box :: struct (T: Type) { v: T; b: Byte; }\n#if size_of(Box(int)) == 16 { Byte :: u16; }", "main.rig:2:36",
         written},
        // Another #if's branch does, before it or after it, nested or not.
        {"#if true { Byte :: u16; }\n#if size_of(Byte) == 1 { one :: 1; }", "main.rig:3:13", written},
        {"#if size_of(Byte) == 1 { one :: 1; }\n#if false { } else { #if true { Byte :: u16; } }", "main.rig:2:13",
         written},
        // A file or a module a branch brings has it.
        {"#if size_of(Byte) == 1 { #load \"loaded.rig\"; }", "main.rig:2:13", read},
        {"S :: struct { b: Byte; }\n#if size_of(S) == 1 { #import \"n\"; }", "main.rig:2:18", both_n},
        {"#if size_of(Byte) == 1 { #import \"k\"; }", "main.rig:2:13", both_k},
        {"#import \"k\";\n#if size_of(Byte) == 1 { one :: 1; }", "main.rig:3:13", both_k},
        // The condition is in a file a branch loads, which has its own.
        {"#if true { #load \"reads.rig\"; }", "reads.rig:1:13", read},
        {"#if true { #load \"imports.rig\"; }", "imports.rig:1:13", both_n},
        // One error, however many uses the conditions reached.
        {"S :: struct { b: Byte; bs: [2]Byte; }\nT :: struct { b: Byte; }\n"
         "#if size_of(S) == 3 && size_of(T) == 1 && size_of(Byte) == 1 { Byte :: u16; }",
         "main.rig:2:18", written},
    };
    for (s64 i = 0; i < (s64)(sizeof programs / sizeof *programs); i++) {
        CHECK_STR(check_scoped(&a, dir,
                               string_cstr(&a, string_printf(&a, "#import \"m\";\n%s\nmain :: () { }\n",
                                                             programs[i][0]))),
                  string_cstr(&a, string_printf(&a, "%s: %s\n", programs[i][1], programs[i][2])));
    }
    // Two names, each once.
    CHECK_STR(check_scoped(&a, dir,
                           "#import \"m\";\nN :: size_of(Byte) + LEVEL;\n#if N == 3 { Byte :: u16; LEVEL :: 3; }\n"
                           "main :: () { }\n"),
              "main.rig:2:14: 'Byte' is declared in a top-level #if, so it can't decide another top-level #if\n"
              "main.rig:2:22: 'LEVEL' is declared in a top-level #if, so it can't decide another top-level #if\n");
    arena_free(&a);
}

TEST(a_name_a_condition_read_that_changed_is_the_one_error) {
    // The #if's branches were picked on m's Byte, so nothing found wrong in
    // the program they make is said, big's having no declaration among it,
    // nor in what no branch touches, Y. Where the name changed only through
    // a mistake said already, a syntax error or a name declared twice, that
    // one is all that's said.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_name_that_changed");
    write_scope_module(&a, dir, "m", "module.rig", "Byte :: u8;\n");
    write_scope_module(&a, dir, "twice", "module.rig", "#if true { Byte :: u16; }\nByte :: u8;\n");
    CHECK_STR(check_scoped(&a, dir,
                           "#import \"m\";\n"
                           "S :: struct { b: Byte; }\n"
                           "#if size_of(S) == 1 { Byte :: u16; small :: () {} } else { big :: () {} }\n"
                           "T :: struct { b: Byte; }\n"
                           "Y : int = \"text\";\n"
                           "main :: () { s: S; t: T; s.b = 300; s.b = t.b; big(); }\n"),
              "main.rig:2:18: 'Byte' is declared in a top-level #if, so it can't decide another top-level #if\n");
    CHECK_STR(check_scoped(&a, dir,
                           "#import \"m\";\nS :: struct { b: Byte; }\n#if size_of(S) == 1 { Byte :: 3 4; }\n"
                           "main :: () { }\n"),
              "main.rig:3:33: expected ';', found integer literal\n");
    CHECK_STR(check_scoped(&a, dir,
                           "#import \"twice\";\nS :: struct { b: Byte; }\n#if size_of(S) == 1 { one :: 1; }\n"
                           "main :: () { }\n"),
              "modules/twice/module.rig:2:1: 'Byte' is already declared at DIR/modules/twice/module.rig:1:12\n");
    arena_free(&a);
}

TEST(a_branch_declares_what_no_condition_read) {
    // A branch may declare a name an import has when no condition reached it
    // there: none at all, a branch not taken's, a condition of a module's
    // own, another file's #scope_file one, a second module's the program
    // doesn't see, m's own again, and one the condition's struct only
    // points at. Every use then means one thing: each division is by zero.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_branch_declares_what_no_condition_read");
    write_scope_module(&a, dir, "m", "module.rig", "Byte :: u8;\n");
    write_scope_module(&a, dir, "reads", "module.rig",
                       "#import \"m\";\nR :: struct { b: Byte; }\n#if size_of(R) == 1 { ONE :: 1; }\n");
    write_scope_module(&a, dir, "hides", "module.rig", "#scope_module\nByte :: u16;\n");
    CHECK(os_write_file(string_printf(&a, STR_FMT "/alone.rig", STR_ARG(dir)),
                        str("#scope_file\n#if true { Byte :: u16; }\n")));
    const char *const programs[][2] = {
        {"T :: struct { b: Byte; }\n#if OS == OS { Byte :: u16; }", "size_of(T) - 2"},
        {"S :: struct { b: Byte; }\n#if size_of(S) == 2 { Byte :: u16; }", "size_of(S) - size_of(Byte)"},
        {"#import \"reads\";\nN :: size_of(R) + 1;\n#if N == 2 { Byte :: u16; }", "size_of(R) + 1 - size_of(Byte)"},
        {"#load \"alone.rig\";\n#if size_of(Byte) == 1 { one :: 1; }", "size_of(Byte) - 1"},
        {"#if size_of(Byte) == 1 { #import \"hides\"; H :: #import \"hides\"; }", "size_of(Byte) - 1"},
        {"#if size_of(Byte) == 1 { #import \"m\"; }", "size_of(Byte) - 1"},
        {"S :: struct { p: *Byte; }\n#if size_of(S) == 8 { Byte :: u16; }", "size_of([1]Byte) - 2"},
    };
    for (s64 i = 0; i < (s64)(sizeof programs / sizeof *programs); i++) {
        CHECK_STR(check_scoped(&a, dir,
                               string_cstr(&a, string_printf(&a, "main :: () { n := 1 / (%s); }\n#import \"m\";\n%s\n",
                                                             programs[i][1], programs[i][0]))),
                  "main.rig:1:21: division by zero\n");
    }
    arena_free(&a);
}
```

- [ ] **Step 2: Run them:** `bin/unit-tests a_name_a_condition` and `bin/unit-tests a_branch_declares`. Expected: `0 passed, 2 failed`, the first with `got ""` 19 times, and `1 passed, 0 failed`: the third holds what must stay.
- [ ] **Step 3: The notes.** In `src/ast.h`, after `Constant_Not_A_Type`:

```cpp
// A name an import gave a top-level #if's condition, or what one reached:
// the name, where it's written, and the declaration it meant when the #if
// was decided (Ast_File.decided_names).
struct Decided_Name {
    String name;
    Position at;
    Ast *decl;
};
```

  In `Ast_File`, after `constants_not_types`:

```cpp
    // Each name a decider found among the imports' (spec 4.9), in the order
    // it looked, one use more than once maybe: a branch taken then or later
    // may change what it means, which check() looks at first
    // (checker.cpp's check_decided_names), freeing the list.
    Array<Decided_Name> decided_names;
    s64 base_files;  // how many files were read when the decider was made, those outside every #if; a
                     // file numbered from here on was read by a branch's #load or #import, or by a file
                     // one of those read. 0 in a program with no top-level #if
```

  The comment of `no_compile_time_code` ends:

```cpp
    // test and rig check never set it, but check() itself does in a program
    // whose #ifs were decided on a name that means something else now
    // (checker.cpp's check_decided_names). False by default.
    bool no_compile_time_code;
```

  In `src/check.h`, `Checker.base_files` goes, and after `branch_names` comes:

```cpp
    s64 kept_messages;           // how many messages, from the first, check()'s end keeps, when a name a
                                 // decider read means something else now (check_decided_names); 0: all
```

  `check_top_level_name`'s comment there ends: "What a decider finds among the imports' names is noted (Ast_File.decided_names), for check() to look up again."
- [ ] **Step 4: `src/checker.cpp`.** In `check_top_level_name`, `if (first) return first;` becomes:

```cpp
    if (first) {
        // A branch may yet hide it or bring another (check_decided_names).
        // Nothing found above can change so: a second declaration of a name
        // in its own set is an error of its own (declare_top_level), as one
        // of Preload's names is.
        if (c->deciding && !quiet) array_add(&c->file->decided_names, {name, at, first});
        return first;
    }
```

  `check_decider_new` sets `file->base_files`, and `reached_through` and its comment read `c->file->base_files`. Before `check_in_a_branch`'s comment, whose last paragraph moves here:

```cpp
// Says that `name`, written at `at` where a top-level #if's condition reads
// it, can't decide one: a branch declares it (spec 4.9). `joined` is its
// declaration when that joined the top level, null when it's only written
// in a branch. One that joined from a file a branch's #load or #import read
// (reached_through) isn't written in the #if, so the message says how it
// came, "'LEVEL' is imported by an #import in a top-level #if" or "is
// loaded by a #load in a top-level #if"; the rule is the same.
static void say_in_a_branch(Checker *c, String name, Position at, Ast *joined) {
    Ast_Load *through = joined ? reached_through(c, joined->pos.file) : nullptr;
    const char *how = !through ? "declared" : through->imports >= 0 ? "imported by an #import" : "loaded by a #load";
    diag_error(c->diag, at, "'" STR_FMT "' is %s in a top-level #if, so it can't decide another top-level #if",
               STR_ARG(name), how);
}
```

  `check_in_a_branch` ends with `if (found) say_in_a_branch(c, name, at, joined);` and `return found;`. After it:

```cpp
// First in check(), once the whole program's names are declared: looks up
// again, from the same places, the names a decider found among the imports'
// (Ast_File.decided_names). A decider knows only what's outside every
// top-level #if, so a branch taken may have declared a name an import had,
// which hides the import's, or imported a second module that has it. The
// #if, and the types and constants its condition reached, were then worked
// out with one meaning, and the rest of the program would be with another
// (issue #436). That is what check_in_a_branch says of a name found
// nowhere outside the #ifs (say_in_a_branch), or, of two imports', what any
// use of it is told (say_ambiguous), at the first use of the import's
// declaration a condition reached, once however many reached it.
//
// The branches taken were picked on a meaning the name doesn't have, so
// this isn't the program that was written, and nothing found wrong in it
// from here on is said (Checker.kept_messages), nor any of its code run. A
// name whose new declaration is in the import's own scope was declared
// twice there, and a broken one had a syntax error: said already, both.
static void check_decided_names(Checker *c) {
    Array<Decided_Name> *names = &c->file->decided_names;
    Table<bool> said = {};  // the imports' declarations something was said of, by their addresses
    for (s64 i = 0; i < names->count; i++) {
        Decided_Name *read = &(*names)[i];
        if (table_get(&said, pointer_key((const void *const *)&read->decl))) continue;
        Ast *now = check_top_level_name(c, read->name, read->at);
        if (now == read->decl) continue;
        if (now) {
            if (check_scope_of(c, now->pos.file) == check_scope_of(c, read->decl->pos.file)) continue;
            if (is_broken_entry(now)) continue;
            say_in_a_branch(c, read->name, read->at, now);
        } else if (!check_said_ambiguous(c, read->at)) {
            continue;
        }
        table_put(&said, pointer_key((const void *const *)&read->decl), true);
        c->kept_messages = c->diag->messages.count;
        c->file->no_compile_time_code = true;
    }
    table_free(&said);
    array_free(names);
}
```

  `withdraw_repeated_not_a_type` starts each message with `array_add(&withdraw, c->kept_messages && m >= c->kept_messages);`, and `withdraw[message] = own;` becomes `if (own) withdraw[message] = true;`. In `check()`, right after `declare_top_level`:

```cpp
    // Then whether the names that decided the top-level #ifs still mean what
    // they did, before anything is worked out with them.
    check_decided_names(&c);
```

- [ ] **Step 5: Run** the filters of Step 2, `import_ambiguity` and `enum`. Expected: `2 passed`, `1 passed`, `2 passed`, `30 passed`, none failed. Commit: `A name a condition read keeps its meaning`.

### Task 2: An enum's type is looked at once

**Files:**
- Modify: `src/checker.cpp` (`check_enum_type`, `resolve_written`'s comment), `src/ast.h` (`Ast_Type.resolved`'s comment), `tests/unit/test_checker.cpp` (a comment)

- [ ] **Step 1: Remove** from `check_enum_type` the variable `decided` (`else if (!decided)` is `else`), the line `if (c->deciding && !e->declared->size_unknown) e->type_checked = false;`, and the comment's paragraph on deciders. The two comments no longer name `check_enum_type`:

```cpp
    Type *resolved;             // the type it resolved to, the last time the checker resolved it with no
                                // mistake (checker.cpp's resolve_written), for an editor; null until then
```

```cpp
// resolve_written_inner, the type kept on the written type for an editor
// (Ast_Type.resolved): not in its Ast.type, which a result's written type
// holds for lowering (resolve_signature). A resolution that fails, its
// mistake said, leaves what an earlier one found. An enum's integer type is
// worked out here, where a struct's layout would be, whatever names the
// enum: its own name, a module's, an alias or a type parameter.
```

  In `import_ambiguity_after_an_if` the enum's comment becomes:

```cpp
    // The name of an enum's type, which a top-level #if's condition read for
    // the enum's size, is looked up again once the program is whole: the
    // #if's branch may import another of its name (issue #436).
```

- [ ] **Step 2: Run** `bin/unit-tests enum` and `bin/unit-tests import_ambiguity`. Expected: `30 passed, 0 failed` and `2 passed, 0 failed`, as before the change: this removes code only. Commit: `An enum's type is looked at once`.

### Task 3: A program, the spec, and the whole suites

**Files:**
- Create: `tests/errors/if_changes_a_name_it_read.rig`, `.err`
- Modify: `docs/rig-spec.md`, `src/checker.h`

- [ ] **Step 1: The program**, `if_changes_a_name_it_read.rig`:

```
// A top-level #if's condition read Basic's File_Mode, through a struct and a
// constant, and Basic's PI; the branches taken then declare both, so each
// name would mean two things (issue #436, spec 4.9). It's said once for
// each, at the first use a condition reached, and nothing else is: neither
// the mistake in main nor what the branches picked lack. Nor does the #run
// run: it would print.
#import "Basic";
Log :: struct { mode: File_Mode; count: int; }
SIZE :: size_of(Log);
#if SIZE > 0 && PI > 3 { File_Mode :: u8; } else { never :: () {} }
#if true { PI :: 3; }
RAN :: #run ran();
ran :: () -> int { print("ran\n"); return 1; }
main :: () { mode: File_Mode = 300; never(); }
```

  and its `.err`:

```
tests/errors/if_changes_a_name_it_read.rig:8:23: error: 'File_Mode' is declared in a top-level #if, so it can't decide another top-level #if
    Log :: struct { mode: File_Mode; count: int; }
                          ^
tests/errors/if_changes_a_name_it_read.rig:10:17: error: 'PI' is declared in a top-level #if, so it can't decide another top-level #if
    #if SIZE > 0 && PI > 3 { File_Mode :: u8; } else { never :: () {} }
                    ^
```

- [ ] **Step 2: Run** `bin/run-tests --only if_changes`. Expected: `5 passed, 0 failed`. On main all five fail: the first error is `300 doesn't fit in 'u8'`, and `ran` is printed.
- [ ] **Step 3: The spec.** In 4.9, "What a condition may use", after "is no name of the file's, and is `unknown identifier`.":

  > A name the file does see outside every `#if`, through an `#import`, must mean the same once every `#if` is decided. A taken branch, this `#if`'s or another's, that declares it, or brings a file that does, would hide the import's (section 2.14): that is the same error, at the first use of the name the conditions reached. One that imports a second module that has it is `'Byte' is both m's (at PATH:L:C) and n's (at PATH:L:C); import one by name, as in M :: #import "m";` there (section 2.14). The branches were then picked on a meaning the name doesn't have, so nothing found in the program they make is said, and none of its code runs while compiling. A branch may declare a name that only an import has when no condition reached it, and a branch not taken changes nothing.

- [ ] **Step 4: `src/checker.h`**, at the end of the rules on top-level `#if`s:

```cpp
// - A name a condition reached that an import had may mean something else
//   once the branches are taken: one declares it, which hides the import's,
//   or imports a second module that has it (issue #436). check() looks each
//   up again before anything else (checker.cpp's check_decided_names), and
//   one that changed is told what it would have been had no import had it,
//   "'Byte' is declared in a top-level #if, so it can't decide another
//   top-level #if", or "'Byte' is both m's (at ...) and n's (at ...); ...",
//   at the first use a condition reached. That is then all check() says,
//   and it runs no code: the branches were picked on another meaning.
```

- [ ] **Step 5: Both full suites**, on Windows in debug and release and on Linux in debug. Expected on Windows: `2283 passed, 0 failed, 1 skipped` and `3919 passed, 0 failed, 5 skipped`. On Linux: `2267 passed, 0 failed` and `3890 passed, 0 failed, 6 skipped`. These are for main at 307b456a; what lands before adds its own.
- [ ] **Step 6: Compare with main** over every tracked `.rig` file but the new one, with `rig check` and an untrusted `rig lsp-check`: no file differs. Run each build in its own checkout, as each finds its own `modules`; `tests/raylib/colors.rig` differs where only one checkout has raylib's library. Commit: `A test and the spec for a name a condition read`.

## Release note

> **Some programs that built are now refused.** When a top-level `#if`'s condition reads a name that comes from a plain `#import`, directly or through other constants and types, and a branch that is taken declares that name, or imports a second module that has it, the name had two meanings in one program: `S` below was laid out with the module's `Byte`, and everything else used the branch's. It's now an error, `'Byte' is declared in a top-level #if, so it can't decide another top-level #if`, or `'Byte' is both m's (at ...) and n's (at ...)`. Give the branch's declaration another name, or import the module by name (`M :: #import "m";`) and write `M.Byte` in what the condition reads.
>
> ```
> #import "m";                // Byte :: u8;
> S :: struct { b: Byte; }
> #if size_of(S) == 1 { Byte :: u16; }
> ```

Label: `bug`.

## Settled

1. **The two kinds of program under Limits are refused.** Spec 4.9 forbids both already, and main refuses the first when there is no import. The release note says so, as they build today.
2. **The plan was written before #439 was merged.** The prototype applies to main at 307b456a as it is, and the suites' counts in Task 3 are for it there.
