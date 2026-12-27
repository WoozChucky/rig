# Two Message Bugs Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `T :: f;` with `f :: (a: T) { }` is `'T' is not a type`, in either order (issue #450). A built-in type's name that two imports have, read as a value, is told that alone (issue #456).

**Architecture:** #450: `may_be_alias` (`src/checker.cpp`) follows a constant being worked out to what it names, as it does one not worked out yet, where it now takes it for a circle. #456: the places that take a built-in type's name for the type ask first whether two imports have it (`check_said_ambiguous`), as they do for any other name.

**Tech Stack:** C++ (`src/checker.cpp`, `src/check_expr.cpp`), two unit tests.

**Spec:** `docs/rig-spec.md` 2.14 ("It is said once at each use, which then means neither, nothing more being said of it"), 3.22 and 4.8, unchanged.

**Prototype:** both changes and their tests were built on main at ee98e69c. Both full suites passed with them: on Windows in debug and in release (unit 2315, end-to-end 3947), on Linux in debug (2299 and 3918). It isn't in the repository.

## Facts (main at ee98e69c)

1. **Why #450 happens.** `T` first: its value needs `f`'s signature, which names `T`, now under way. `may_be_alias` returns true for any constant under way, so `find_name` works it out again, and that is the circle. `f` first: `may_be_alias` follows `T` to `f`, a procedure, and returns false.
2. **Its shapes.** Main gives the circle in some orders, and the prototype one error, the same in every order, for `T` in:
   - a parameter, a result, a default's `size_of(T)`; behind `*`, `[2]`, `[]`;
   - a chain, `U :: T;`, `U :: *T;` (main has three answers for `U :: T; T :: f; f :: (a: U) { }`);
   - a struct's field, a generic struct's field or argument, a `#type`, each reached from `f`'s signature;
   - a variable's type, `T :: g; g: T;`, a constant's value, `T :: N; N :: size_of(T);`, and code a `#run` reaches;
   - another module's `f`, naming it `A.T`.
3. **Another error may take the circle's place.** When something else is wrong with `T`'s value, main says it in the other order, and now it's said in both: `'f' is generic; call it, ...`, `the value of constant 'T' isn't known while compiling`.
4. **What stays a circle:** `A :: B; B :: A;`, `T :: *T;`, `T :: #type (a: T) -> int;`, and one through `T`'s value, `f :: (a: [T]int)`.
5. **The second place.** `resolve_declared_type` says nothing of a constant under way, because its circle was said. With `may_be_alias` changed alone, `T` would be no type with nothing said. Its test must be `may_be_alias` itself.
6. **#456 is more than one message.** `report_undeclared` is where `'u8' is a type, not a value` comes from, and `'u8' isn't a procedure, ...` for a call. But with `u8` ambiguous:
   - `N :: u8;` makes `N` an alias of the type, so `x := N;` is `'N' is a type, not a value`;
   - `u8 == 3` is `'==' compares a type only with a type`;
   - `R(u8)`, for a struct's constant parameter, says `'u8' is a type, not a value` itself;
   - `u8([]int)` says `'[]int' is a type, not a value`.

   The first three come from `expr_names_type`, the last from `callee_undeclared`.
7. **A pointer declared as in C needs a line of its own.** `u8 *p = null;` declares `p` because `u8` names a type (issue #427). With fact 6's change alone, `p` would become `unknown identifier 'p'`, a new error.
8. **Comparison for #450.** 2460 generated programs in 11726 orders, main's build against the prototype's:
   - Every program that builds on main builds, and no failing one lost its last error. There was no crash.
   - 1311 answers changed. All but 10 are answers main itself gives for the same declarations in another order, looked for in up to 80 other orders. One of the 10 is such an answer too, found by trying more orders. The other nine have a circle or a count through a value as well, and each error said is true.
   - Where every circle is of names and types only, main says a circle of an alias that ends at no type 646 times, the prototype never.
9. **Comparison for #456.** 2760 generated programs that read a built-in type's name, most with two imports of it, and 440 with one meaning for the name:
   - 1496 changed, and none lost an ambiguity or its last error. One gained an error: `Row(P.{n = K0})`, with `K0 :: bool;`, now has its other mistake said, that `P` is no `s64`.
   - The prototype says of `u8` what it says of a name that is no type's, `zz`, declared and read in the same places. The exceptions are facts 7 and 10, and `*u8` where a constant goes, a type written out.
10. **An uncalled generic's body** with `x := u8;` still builds with nothing said, as on main. `zz` there is told. That would refuse a program that builds, so it stays.
11. `rig check` and an untrusted `rig lsp-check` give the same output for each of the 1051 tracked `.rig` files compared (all but `tests/lsp/session/cancel` and `hang`). On generated programs the editor's check changes where `rig check` does. It also shows no type for `x := f(u8);`, with `f :: ($T: Type)` and `u8` ambiguous, as for `zz`.

## Decisions

- **`'T' is not a type`, not the circle.** It's true whatever `f`'s signature says, it's what the other order gives, and it points at the place to change.
- **A constant found in a circle (`RESOLVE_CYCLE`) still counts as an alias.** Its circle was said, so its uses say nothing more.
- **A typeless constant that is done stays silent.** Following it to its procedure too, one line more, was tried. All unit tests passed, but it adds errors to programs that aren't these bugs, and still leaves most of the differences under Limits.
- **`expr_names_type` answers for an ambiguous name**, rather than each of its callers, so a new caller is right by itself.

## Limits

- Which declaration a real circle is said at still depends on the order, as spec 4.8 says.
- A use of `T` is told or not by the order when `f` has a mistake of its own: `T :: f; f :: (a: Nope) { } g :: (b: T) { }` gives one error, and with `g` first two. Main does the same.
- `*u8 *p = null;`, a `*` before the type too, with `u8` ambiguous, isn't seen by fact 7's line: `unknown identifier 'p'` at its uses, new for `u8`, as main says for any other ambiguous name.
- In a generic's body `u8 *p = null;` is `unknown identifier 'p'`, ambiguous or not, as on main.
- Each use of an alias under way now walks its chain: 2000 parameters of an alias 900 names long take 0.1 s to check instead of 0.03.
- An ambiguity is said once, in the first instance of a generic that looks the name up. So `f :: (a: $T) { N :: u8 + 1; z: N; }`, with `u8` ambiguous and two instances, says `'N' is not a type` too, for the second: two errors where main gives three. Noting each instance's lookup would drop it, and was tried: 45 lines with its tests, too much for that program.
- `#if u8 == s32 { }`, with `u8` ambiguous, is now a condition with an error, as with any other ambiguous name; main took it for false. So a name that nothing declares is said only once the condition is fixed (spec 4.9). In the same way, a `#modify` block's missing `return` after `if T == u8 { }` is said only once the ambiguity is.

## Global Constraints

- No message is new, and no program that builds on main changes.
- About 3 lines of code for #450 and 12 for #456. No other lookup is touched.

## Review Focus

- `resolve_declared_type`: no constant may reach the end of that branch with nothing said anywhere (fact 5).
- `may_be_alias`'s other callers: `find_name`, `check_module_name`, `alias_under_way` (a generic's field naming such a `T` no longer waits, and is said at once) and `check_decided_names`.
- `check_said_ambiguous` is asked by position: only after the name was looked up there, and only when the lookup found nothing.

### Task 1: An alias of a procedure (#450)

**Files:** `src/checker.cpp` (`resolve_declared_type`, `may_be_alias`); `tests/unit/test_checker.cpp`.

- [ ] **Step 1: the test,** after `an_alias_of_no_type_is_one_mistake`:

```cpp
TEST(an_alias_of_a_procedure_its_signature_names) {
    // `T :: f;` with f a procedure is no alias, whatever f's signature says
    // of T: "'T' is not a type", at its first use as a type, whichever of
    // the two is worked out first, and no circle (issue #450).
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *message;
    };
    const Case cases[] = {
        {"T :: f;\nf :: (a: T) { }\n", "2:10: 'T' is not a type\n"},
        {"f :: (a: T) { }\nT :: f;\n", "1:10: 'T' is not a type\n"},
        {"T :: f;\nf :: (a: [2]*T, b: T) -> T { x: T; return x; }\n", "2:14: 'T' is not a type\n"},
        {"T :: f;\nf :: (n: int = size_of(T)) { }\n", "2:24: 'T' is not a type\n"},
        // Through more aliases, the one said being the one f names.
        {"U :: T;\nT :: f;\nf :: (a: U) { }\n", "3:10: 'U' is not a type\n"},
        {"T :: f;\nU :: *T;\nf :: (a: U) { }\n", "3:10: 'U' is not a type\n"},
        {"U :: T;\nT :: f;\nf :: (a: T) { }\n", "3:10: 'T' is not a type\n"},
        // Through a struct's field, a generic's and a written type.
        {"T :: f;\nf :: (a: S) { }\nS :: struct { t: T; }\n", "3:18: 'T' is not a type\n"},
        {"T :: f;\nf :: (a: B(int)) { }\nB :: struct (X: Type) { x: X; t: T; }\n", "3:34: 'T' is not a type\n"},
        {"T :: f;\nf :: (a: F) { }\nF :: #type (a: T) -> int;\n", "3:16: 'T' is not a type\n"},
        // Nor is a variable a type, nor a constant that is a number.
        {"T :: g;\ng: *T = null;\n", "2:5: 'T' is not a type\n"},
        {"T :: N;\nN :: size_of(T);\n", "2:14: 'T' is not a type\n"},
        // What needs itself is a circle still: a type, or T's value.
        {"T :: #type (a: T) -> int;\n", "1:1: 'T' is defined in terms of itself\n"},
        {"T :: U;\nU :: *T;\nf :: (a: T) { }\n", "1:1: 'T' is defined in terms of itself\n"},
        {"T :: f;\nf :: (a: [T]int, b: T) { }\n", "1:1: 'T' is defined in terms of itself\n"},
    };
    for (const Case &k : cases) {
        CHECK_STR(check_source(&a, string_cstr(&a, string_printf(&a, "%smain :: () { }\n", k.text))), k.message);
    }
    arena_free(&a);
}
```

- [ ] **Step 2:** `bin/unit-tests an_alias_of_a_procedure` fails, with `'T' is defined in terms of itself` or `'U' ...` for `T :: f;`'s programs.
- [ ] **Step 3: the code.** In `may_be_alias`, `if (constant->resolve != RESOLVE_NOT_YET) return true;` becomes:

```cpp
        if (constant->resolve == RESOLVE_CYCLE) return true;
```

  In `resolve_declared_type`, the constant's branch is:

```cpp
    } else if (decl->kind == AST_CONST && !decl->type && ((Ast_Const *)decl)->value &&
               written_as_top_level_type(c, ((Ast_Const *)decl)->value) &&
               may_be_alias(c, (Ast_Const *)decl)) {
```

  `may_be_alias` asks `may_call_instance` first and answers true for a typeless constant that is done, so the two tests that go are in it.
- [ ] **Step 4: the comments.** `may_be_alias`'s: a constant's value may name one that "was found in a circle", no longer "is under way", and what the change is for:

```cpp
// field, g.a. That holds of a constant under way too: `T :: f;` with `f ::
// (a: T) {}` is no alias, so T in f's signature is "'T' is not a type",
// whichever of the two is worked out first, and no circle (issue #450).
```

  In `resolve_declared_type`'s, "procedure (may_call_instance), whether worked out yet or not" becomes "procedure, whether worked out yet, or under way, or not".
- [ ] **Step 5:** the test passes. **Commit.**

### Task 2: A built-in type's name two imports have (#456)

**Files:** `src/check_expr.cpp` (`report_undeclared`, `callee_undeclared`, `expr_names_type`); `src/checker.cpp` (`check_statement`); `tests/unit/test_checker.cpp`.

- [ ] **Step 1: the test,** after `import_ambiguity`:

```cpp
TEST(import_ambiguity_of_a_built_in_types_name) {
    // u8 read as a value, two imports having it, is told that alone, as any
    // name is, wherever a value goes: not that it's a type too, nor what a
    // type can't do there (issue #456). Where a type goes it's the type.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "import_ambiguity_of_a_built_in_types_name");
    write_scope_module(&a, dir, "m", "module.rig", "u8 :: 3;\n");
    write_scope_module(&a, dir, "n", "module.rig", "u8 :: 4;\n");
#define BOTH(at)                                                                                                       \
    "main.rig:" at ": 'u8' is both m's (at DIR/modules/m/module.rig:1:1) and n's (at DIR/modules/n/module.rig:1:1); " \
    "import one by name, as in M :: #import \"m\";\n"
    struct Case {
        const char *text;
        const char *messages;
    };
    const Case cases[] = {
        {"main :: () { y := u8; z: [u8]s32; w: u8 = 1; w = u8 + 1; }\n", BOTH("2:19") BOTH("2:27") BOTH("2:50")},
        {"f :: ($N: int) { }\ng :: (n: int = u8) { }\nmain :: () { f(u8); }\n", BOTH("3:16") BOTH("4:16")},
        {"R :: struct (N: int) { a: [N]u8; }\nmain :: () { r: R(u8); }\n", BOTH("3:19")},
        // A constant of it is no alias of the type.
        {"N :: u8;\nmain :: () { x := N; y: N; z: [N]int; }\n", BOTH("2:6")},
        {"#if u8 == 3 { A :: 1; }\nmain :: () { }\n", BOTH("2:5")},
        {"main :: () { x := 1; if x == { case u8; x = 2; case; x = 3; } }\n", BOTH("2:37")},
        {"main :: () { x := u8 == int; }\n", BOTH("2:19")},
        // Called, its arguments may be types.
        {"main :: () { u8(1); x := u8([]int); }\n", BOTH("2:14") BOTH("2:26")},
        // In a generic, whose instances are checked each on its own.
        {"f :: (a: $T) { x := u8; }\nmain :: () { f(1); f(true); }\n", BOTH("2:21")},
        // A pointer declared as in C declares p (issue #427).
        {"main :: () { u8 *p = null; p = null; }\n", BOTH("2:14")},
    };
    const char *imports[] = {"#import \"m\"; #import \"n\";", "#import \"m\"; #if true { #import \"n\"; }"};
    for (const char *import : imports) {
        for (const Case &k : cases) {
            CHECK_STR(check_scoped(&a, dir, string_cstr(&a, string_printf(&a, "%s\n%s", import, k.text))), k.messages);
        }
    }
#undef BOTH
    arena_free(&a);
}
```

- [ ] **Step 2:** `bin/unit-tests import_ambiguity_of` fails, with fact 6's errors beside the ambiguities.
- [ ] **Step 3: the code.** In `report_undeclared`, the ambiguity is asked of every name:

```cpp
    } else if (check_said_ambiguous(c, name->pos)) {
        // Said once, where it was looked up (spec 2.14).
    } else if (!type_from_name(name->name)) {
        if (c->deciding && check_in_a_branch(c, name->name, name->pos)) return;
```

  In `expr_names_type`:

```cpp
    if (!decl) {
        return e->kind == AST_NAME && !((Ast_Name *)e)->module && type_from_name(((Ast_Name *)e)->name) &&
               !check_said_ambiguous(c, e->pos);
    }
```

  `callee_undeclared` takes the checker, and its one caller, `check_call`, gives it:

```cpp
    return ((Ast_Name *)callee)->module || !type_from_name(((Ast_Name *)callee)->name) ||
           check_said_ambiguous(c, callee->pos);
```

  In `check_statement`, a pointer declared as in C:

```cpp
        bool built_in = type->kind == AST_NAME && type_from_name(((Ast_Name *)type)->name);
        bool is_type = expr_names_type(c, type) || (built_in && check_said_ambiguous(c, type->pos));
```

- [ ] **Step 4: the comments** above the four say it: a name two imports have, a built-in type's too, means neither (`report_undeclared`, `expr_names_type`); "A built-in type's name that no two imports have is the type's" (`callee_undeclared`); "A built-in type's name is the type's here, though two imports have it" (`check_statement`).
- [ ] **Step 5:** the test passes, then both full suites, on Windows and Linux.
- [ ] **Step 6: compare with main** over every tracked `.rig` file but `tests/lsp/session/cancel` and `hang`, `rig check` and an untrusted `rig lsp-check`: the same output. **Commit.**

## Release note

- **Fixed:** an alias of a procedure whose own signature uses the alias is `'T' is not a type` whatever the order of the two, no longer sometimes `'T' is defined in terms of itself`.
- **Fixed:** a built-in type's name that two imported modules declare, used as a value, gives one error, no longer a second one that calls it a type.

## Settled

- **`Color *p = null;`, with `Color` in two imports, is left as it is:** the ambiguity, and `unknown identifier 'p'` too. It's another program's messages, and has an issue of its own.
