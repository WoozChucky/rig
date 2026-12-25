# The size of a type with a part missing is unknown (issue #423) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A struct with a field of a broken type no longer has a size that leaves the field out. Nothing that size decided is reported: C's rule against empty structs, a division by zero, a name of the branch a `#if` didn't take. The first mistake is, and so is every real error elsewhere, but for what Limits says.

**Architecture:** One fact on the type, `Type.size_unknown`: a mistake, already said, hides part of what decides its size. The layout sets it, and for an enum the check of its integer type, each where the mistake is said; an array's is its element's. The few places that read a size while checking ask for it. `size_of` such a type is an untyped integer with no value, which `has_failed_run` answers for as it does for a `#run` that failed. So every constant, count, `#if`, case and argument made from it is silent by the code that is there today.

**Tech Stack:** C++ (`src/types.*`, `src/checker.cpp`, `src/check_expr.cpp`, `src/check_run.cpp`), the unit tests, `tests/errors`.

**Spec:** `docs/rig-spec.md` 9.2.

**Prototype:** the whole change, tests and spec included, was built against main at aae1d11f and gave the results below. It isn't in the repository. The code and the tests in this plan are the prototype's, copied, but for an enum's size, where the check before implementation found it wrong (Fact 11): **where the two differ, the plan is right.** The corrected code was built too, each task's tests run before and after its code, and both suites passed with it on Windows, debug. The numbers of facts 7 to 9 are the prototype's.

## Global Constraints

- A valid program gives the same output and the same code, and takes the same time.
- Messages keep their wording. None is new.
- A build never succeeds after an error: a size may be silently unknown only once its mistake has been said (Review Focus 1).
- Comments are full sentences, wrapped like their neighbours.
- No expected output depends on the system.

## Facts (main at aae1d11f)

1. **The issue reproduces**: its program gives three errors on main, and `1:17: expected ':', found identifier 'int'` alone with the prototype.
2. **`lay_out` keeps a field with no type, at size 0.** So the struct's size is too small, and 0 when it has no other field. What makes a size wrong today:

   | The mistake | Today's size |
   |---|---|
   | a field whose type is broken, declared nowhere, in a file that failed to load, `void`, a circle or too big | without the field |
   | a field whose array's count failed, a late one's (`[nope]*int`) too | without the field |
   | a field declared twice | without the second |
   | a tagged union's tag over what isn't an integer type | with the default tag |
   | an enum over what isn't an integer type | an `int`'s |
   | anything that holds one of these by value: a struct, a union, a tagged union, an array, a generic's instance, an anonymous member, a `using` field, an alias of one | too small as well |

   The last three rows of mistakes need no broken type.
3. **A pointer, a view, a resizable array and a procedure type have their size** whatever they lead to, and nothing changes for a struct with only those.
4. **An enum gets its `Type` and its size before its integer type is looked at** (`declare_top_level`), and the mistake there is said only when its members are resolved. A top-level `#if` can read the size before that.
5. **A failed `#run` already has the behaviour wanted.** `has_failed_run(e)` is what every "must be known while compiling" message asks first: counts, constants, globals, `#if`s, cases, `$N` arguments, members, default values.
6. **Rig has no `align_of`, no alignment directives, no bit fields, no distinct types and no `#assert`.** The editor's hover shows a declaration as it is written and never a size. A local made from an unknown size has the type `int` there, as before; one made from a constant that has no value (`k := N + 1;`) has none, as with any constant that failed.
7. **Compared with main**, on generated programs: 27 kinds of field (22 of unknown size, 5 of known) in 14 containers, with 48 uses of the size. Errors were told apart by the same program with the mistake put right.

   | Inputs | False errors, main | Prototype | Fewer errors | The same | As many, others | More | Real errors newly shown | Newly lost |
   |---|---|---|---|---|---|---|---|---|
   | 18,144: every kind, container and use, nothing planted | 2,870 | 61 | 2,668 | 15,476 | 0 | 0 | 0 | 9 |
   | 18,144: the same with real errors planted | 3,965 | 95 | 3,085 | 14,734 | 325 | 0 | 523 | 153 |
   | 8,000: up to 6 uses and 6 planted errors | 5,490 | 97 | 2,748 | 5,148 | 104 | 0 | 458 | 378 |
   | 12,000: the same, another seed | 7,933 | 187 | 4,085 | 7,784 | 131 | 0 | 652 | 598 |

   - No crash, no timeout, no program that passes where main gives an error, and no false error that main doesn't have.
   - The false errors left are one, `'T' is not a type` said at every use of an alias of a constant (`NT :: 5; T :: NT;`). It has nothing to do with sizes, and main says the same.
   - Every real error lost is an unknown name, in a program with an `#if` on the unknown size. See Limits.
8. **Every `.rig` file in the repository** (1,031, but for the two that loop on purpose) gives the same output with `rig check` and with the untrusted `rig lsp-check`. The 316 programs of `tests/run` and `examples` that build give the same executables byte for byte, but for the link's time and the PDB's identifier. One bakes an address of the compiler's in, on purpose (`tests/run/union_run.rig`), and differs between two builds of main's too.
9. **Time**, `rig check` in seconds, release build, medians of 21:

   | Input | Main | Prototype |
   |---|---|---|
   | valid: 10,000 each of enums, structs, tagged unions, and their sizes in constants, counts, divisions, shifts and foreign signatures | 0.320 (fastest 0.262) | 0.289 (fastest 0.263) |
   | valid: 3,000 `#run`s over a struct | 0.027 | 0.028 |
   | valid: 20,000 procedures | 0.218 | 0.217 |
   | 10,000 structs of a broken type, each divided by | 0.088, 10,001 errors | 0.077, 1 error |
10. **Two bugs of main's in the same lines:**
    - `x: u8 = 1 << #run bad();`, with `bad` failing, adds `a value of type 'int' doesn't convert to 'u8' implicitly`. An untrusted `rig lsp-check`, which runs nothing, says so of a valid program: `y: u8 = 1 << #run f();`. `1 << size_of(S)` would do the same here, so it is fixed here (Task 1).
    - The alias's of fact 7, left alone.
11. **An alias of an integer type is no mistake after `enum`.** `Byte :: u8; E :: enum Byte { A; }` builds on main, with `E` over `int`: `declare_top_level` looks the name up only among the built-in types (`type_from_name`), and `check_enum_members` finds an integer type and says nothing. The prototype took any name that isn't a built-in integer type for a mistake from the start, so a size was unknown with no error. Four programs showed it:
    - `size_of(E)` of that `E`, valid: `rig check` passed, and `rig build` stopped at an assertion in `lower.cpp` ("not a value").
    - `V :: #run f();`, where `f` has an `E`: it didn't run, and nothing was said.
    - `p: *[0]E; n := p - p;`: main's `it has no size` was lost, and the program passed.
    - `Bytes :: [size_of(E)]u8; E :: enum Bytes { A; }`: no error at all, for main's `an enum's type must be an integer type, not '[8]u8'`.

    So an enum's size is unknown only from where its mistake is said (Decision 6). 11,600 generated programs of enums, aliases, tags, arrays, instances and circles, with sizes in counts, `#if`s and `#run`s, then gave no crash that isn't Fact 12's, none that passes where main gives an error, and none of the 417 that main builds refused but as Limits says.
12. **Main crashes on `Box :: struct (T: Type) { v: T; }`, `S :: struct { b: Box(S); }` and a top-level `#if size_of(S) > 0 { }`**: the condition finds the circle, the instance then has no type, and `declare_top_level` names it all the same (`name_scope` of null). Asking for an enum's type where its size is read finds circles through it while the `#if`s are decided (`S :: struct { b: Box(E); } H :: [3]S; E :: enum H { A; }`), so programs that gave errors on main would crash. The line that prevents it is here (Task 2, Step 5).

## Decisions

1. **One fact, on the type.** The other choice was a check at each message (`10 / size_of(S)`, the `#if`, C's rule). `has_failed_run` is asked at some 20 places already, and each new message would be wrong until someone remembered.
2. **Such a struct keeps its type.** A struct with no type at all, as one too big has, would hide `s.nofield`, a wrong argument and every other real error of its uses.
3. **`size_of` it is still an untyped integer**, only `is_constant` is false. So `s: string = size_of(S)` and `size_of(S) / 0` are still errors, and so is `l: Look = size_of(S)` for an `enum_flags`: only a known 0 is its empty set. A constant array's string at an index made from the size is silent where a `*u8` is wanted, as it's a literal at any index (`might_be_literal_string`). `N :: size_of(S)` has no type, as any constant whose value failed.
4. **`has_failed_run` answers for it, and keeps its name.** What it means, "no value, and the reason is said", is right. The name is short of it, but a new one touches some 40 lines that this change has no business in. Its comment says it.
5. **`type_is_empty(t)` replaces `t->size == 0`** where a message says "size 0": C's rule and a subtraction of pointers. An empty struct that is really empty is refused as before, inside a struct of unknown size too.
6. **An enum's mistake is said where its size is read** (`check_size_known`, `check_enum_type`), and only that makes the size unknown. Without it, `E :: enum Gone { A; }` with `#if size_of(E) > 0 { yes :: () {} }` compiled with no error at all: the condition was silent, a silent condition hides every unknown name (spec 4.9), and `Gone` was one. The prototype did that at first. `declare_top_level` doesn't set `size_unknown`: until `check_enum_type` has run, and while it runs, the size is `int`'s, as on main. So whatever is wrong with this errs on the side of main's errors, not of silence. An array has no flag of its own, which a later look at its element's enum would leave out of date: `check_size_known` and `type_is_empty` look through arrays. A decider sees only the names outside the top-level `#if`s, so a type it finds right is looked at again when the program is checked: a branch may import a second of its name.
7. **A `#run` that reaches such a type by value doesn't run**, as one that reaches a mistake doesn't: `walk_struct`, `walk_type`, `walk_enum` and `walk_expression` say no. So does `walk_expression` of a field reached through a pointer to such a struct, whose offset is a guess, and of such a pointer where it converts through a `using` field, moved by that offset (`check_base_conversion` marks it, `Ast.might_convert`). One that only has the pointer runs.
8. **Left alone, and why:**

   | Place | Why |
   |---|---|
   | "is too big", an array's or a struct's | a missing part can only make it bigger, so the message is true. An enum whose type is a mistake is the exception, taken for an `int`: over 2^37 of them by value are refused, though a `u8`'s might fit |
   | the levels a type nests (`MAX_DEPTH`) | they aren't a size |
   | `c_abi.cpp`, the lowering, type information | never reached: a program with an error isn't lowered, and a `#run` that would reach them doesn't run |
   | `p + 1`, `p[i]`, an array's `.count` | nothing is decided by the size while checking |
   | the integers' own sizes (`8 * size` bits) | built-in types' are always known |
   | an enum's members, when its type is wrong | they are checked against `int`, as before |

## Limits

- **An `#if` on an unknown size hides the unknown names it might have declared**: at the top level, those of the whole program, and in a body, those after it. This is 4.9's rule for a condition with an error, and why it's there holds: the branch might have declared them. It is all of the real errors lost in fact 7: 153 of 55,195, 378 of 36,359 and 598 of 54,975. They show once the size is known. Hiding only the names the branches do declare would serve every failed `#if`, not only this one, and is a change of its own.
- **An enum's type a top-level `#if` declares** (`#if true { Word :: u32; } E :: enum Word { A; }`) can't decide another by `size_of(E)`, or by the size of what holds an `E`: `'Word' is declared in a top-level #if, so it can't decide another top-level #if`. That's spec 4.9's rule for a name reached through types, and what a struct's field of such a type says already; main lets the enum's by, taking it for an `int`.
- **A second mistake of the same expression waits.** `C :: size_of(S) * f();` doesn't say that `f()` isn't known while compiling, nor `x: u8 = 300 + size_of(S);` that it doesn't fit, nor `p: *u8 = KINDS[f(size_of(S))];` that the string may not end with a zero. So it is with a failed `#run`.
- **What an unknown size makes has no type, or no value, so its other mistakes wait too.** `N :: size_of(S);`, `a: [size_of(S)]u8;` and `r: R(size_of(S));`, an instance of a generic: `r.zork = 1;` doesn't say that `R` has no field `zork`, nor does a call that takes `size_of(S)` for its `$N` say what's wrong in that instance's body. So it is with a failed `#run`.
- **`l: Look = size_of(S)` where `S` holds nothing but the broken field** is an error, though main took its wrong size, 0, for the empty set. It stays one once the field is right, unless the size is then really 0.
- **A `#run` that doesn't run says none of its own failures.** Main ran it over the wrong layout.
- **`while size_of(S) > 0 { }` at the end of a procedure** isn't known to go on forever, so `'f' must return a value on every path` is added. On main the same line gives it or not by whatever the wrong size was. Taking an unknown condition for a `true` one would hide it for `while i < size_of(S)`, a far likelier loop. The generated programs don't have this one.
- **A late field's array that is only too big** (`[2][1 << 39]*u8`) takes no room, as on main, and the size counts as known, so what it decides is still said (`division by zero`, a name of the `#if`'s other branch). Nothing has said that it's too big when the size is first read, and nothing ever will when what the array holds has a mistake (`[1 << 39]*Gone`): an unknown size would then hide that one behind an `#if`, and the program would have no error.
- **A count of 0 of an unknown type**, `[0]S`, is said to be unknown too, though it is 0 bytes.
- **An enum's type counts in the levels of what holds the enum** (`MAX_DEPTH`, 1000), as it's resolved where the size is first read, not in the enum's own turn. So a valid program with 600 structs each holding the next, the last an enum over an alias 500 aliases deep, is now `nested too deeply`. Starting the levels again there would weaken what keeps the stack from running out.

## Review Focus

1. **No build with no error.** `size_unknown` may be read silently only when its mistake is said, not when it's only to be: another mistake may keep it from being said. A struct's is said by the layout that sets it, an enum's by `check_enum_type`. Look for another type whose size is guessed before its mistake is said, above all while the top-level `#if`s are decided, where silence hides unknown names. `a_size_says_what_its_enums_type_got_wrong`, `a_size_over_an_alias_is_known` and `a_late_fields_array_too_big_hides_no_mistake` hold what was found.
2. **`check_enum_type` leaves the scopes it's called from.** It may be called from a body that has a local of the same name as the enum's type.
3. **A type kept from deciding to checking.** A top-level `#if`'s types are laid out once and kept, so `size_unknown` must be right the first time. An array has none: its element's is asked for each time, so when the array was made doesn't matter.
4. **C's classifier asserts a size over 0.** Main's error about size 0 kept it from being reached; now `walk_type` does. A `#run` with an `S` in a `#c_call` or a foreign signature, as a value, a field, a global, a result, or in `type_info`, was tried in 57 programs.
5. `Type`'s initializers in `types.cpp` are by position: the new field is last.

---

### Task 1: An untyped shift by an amount with no value

**Files:**
- Modify: `src/check_expr.cpp` (`check_shift`)
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests.** The first goes before `literals_name_a_structs_own_fields`, the second before `no_compile_time_code_modify_unknown`.

```cpp
TEST(a_shift_by_a_failed_run_takes_the_type_it_meets) {
    // 1 << n of a constant n takes the type it meets. A #run that failed is
    // a constant all the same, only its value isn't known.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "bad :: () -> int { x: int = \"s\"; return x; }\n"
                           "x: u8 = 1 << #run bad();\n"
                           "main :: () { n := 1; y: u8 = 1 << n; }\n"),
              "1:29: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "3:30: a value of type 'int' doesn't convert to 'u8' implicitly\n");
    arena_free(&a);
}

TEST(no_compile_time_code_shift) {
    // 1 << #run f() is a constant of the type it meets, an amount that never
    // ran too: a valid program has no error. A variable's amount is no
    // constant, so the 1 is an int.
    Arena a = arena_make();
    const char *text = "f :: () -> int { return 5; }\n"
                       "x: u8 = 1 << #run f();\n"
                       "main :: () { y: u8 = 1 << #run f(); n := 1; z: u8 = 1 << n; }\n";
    const char *errors = "3:53: a value of type 'int' doesn't convert to 'u8' implicitly\n";
    CHECK_STR(check_without_compile_time_code(&a, text), errors);
    CHECK_STR(check_with_preload(&a, text), errors);
    arena_free(&a);
}
```

- [ ] **Step 2: Run them:** `bin/unit-tests _shift`. Expected: `1 passed, 2 failed` (the one that passes is another test). Each adds `a value of type 'int' doesn't convert to 'u8' implicitly` at a shift by a `#run`: `2:9` in the first, `2:9` and `3:22` in the second.
- [ ] **Step 3: Write the code**, with its comment:

```cpp
// << and >> (spec 6.4). The result has the left operand's type: no
// promotion, and the right operand, the amount, may be any integer type.
// An untyped left operand stays untyped when the amount is a constant too
// (the whole shift is then a constant), or one with no value
// (has_failed_run), and is an int otherwise. The amount is masked to the
// left operand's width (an untyped one's is 64), at run time and here
// alike: x << 33 on an s32 shifts by 1.
static Type *check_shift(Checker *c, Ast_Binary *b, Type *left) {
    Type *t = left;
    if (type_is_untyped(left) && !b->right->is_constant && !has_failed_run(b->right)) {
        check_convert(c, b->left, &type_int);
        t = &type_int;
    }
```

- [ ] **Step 4: Run them again.** Expected: both pass. Commit: `An untyped number shifted by a #run with no value stays untyped`.

### Task 2: A size a mistake hides is unknown

**Files:**
- Modify: `src/types.h`, `src/types.cpp`, `src/ast.h`, `src/check.h`, `src/checker.cpp`, `src/check_expr.cpp`, `src/check_run.cpp`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests**, before Task 1's first.

```cpp
TEST(a_size_a_mistake_hides_is_unknown) {
    // A field whose type is a mistake, or nowhere to be found, may have any
    // size, and so has whatever holds it (issue #423): what needs that size
    // says nothing. Each of `mistakes` declares an S.
    static const char *const mistakes[][2] = {
        {"B :: struct { x int; }\nS :: struct { b: B; }", "1:17: expected ':', found identifier 'int'\n"},
        {"S :: struct { b: Gone; }", "1:18: unknown type 'Gone'\n"},
        {"S :: struct { b: void; }", "1:18: 'void' is only a pointer's target, as in *void\n"},
        {"S :: struct { b: [nope]int; }", "1:19: unknown identifier 'nope'\n"},
        {"S :: struct { b: [nope]*int; }", "1:19: unknown identifier 'nope'\n"},
        {"S :: struct { b: B; } B :: struct { b: B; }",
         "1:23: 'B' contains itself; it can hold a pointer to itself, *B\n"},
        {"S :: struct { b: E; } E :: enum Gone { A; }", "1:33: unknown type 'Gone'\n"},
        {"S :: struct { b: [2]E; } E :: enum float32 { A; }",
         "1:36: an enum's type must be an integer type, not 'float32'\n"},
        {"S :: struct { e: [0]int; e: int; }", "1:26: 'e' is already declared at test.rig:1:15\n"},
        {"S :: union { b: Gone; }", "1:17: unknown type 'Gone'\n"},
        {"S :: union #tagged { b: Gone; }", "1:25: unknown type 'Gone'\n"},
        {"S :: union #tagged Gone { b: int; }", "1:20: unknown type 'Gone'\n"},
        {"S :: struct { n: int; union { b: Gone; }; }", "1:34: unknown type 'Gone'\n"},
        {"Box :: struct (T: Type) { b: T; } B :: struct { x: Gone; } S :: Box(B);", "1:52: unknown type 'Gone'\n"},
        {"B :: struct { x: Gone; } H :: [3]B; S :: struct { n: int; h: H; }", "1:18: unknown type 'Gone'\n"},
    };
    Arena a = arena_make();
    for (s64 i = 0; i < (s64)(sizeof mistakes / sizeof *mistakes); i++) {
        CHECK_STR(check_loaded(&a,
                               string_cstr(&a, string_printf(&a,
                               "%s\n"
                               "f :: (s: S) -> S #foreign libc;\n"
                               "g :: (s: Holds) #c_call { }\n"
                               "Holds :: struct { s: S; }\n"
                               "N :: size_of(S);\n"
                               "buf: [N]int;\n"
                               "M: u8 = 1 << (size_of(S) & 3);\n"
                               "Members :: enum u8 { A :: size_of(S); B; }\n"
                               "Buffer :: struct { bytes: [size_of(Holds)]u8; }\n"
                               "h :: (b: Buffer) #foreign libc;\n"
                               "#if size_of(S) > 0 { yes :: () {} } else { no :: () {} }\n"
                               "main :: () {\n"
                               "    n := 10 / size_of(S) + 10 %% size_of([3]S);\n"
                               "    n /= size_of(Holds);\n"
                               "    p: *S; n = p - p;\n"
                               "    if n == { case size_of(S); case Members.B; }\n"
                               "    yes(); no();\n"
                               "}\n",
                               mistakes[i][0])),
                               SYSTEM_WINDOWS),
                  mistakes[i][1]);
    }
    arena_free(&a);
}

TEST(a_size_says_what_its_enums_type_got_wrong) {
    // A top-level #if with no value hides every unknown name (spec 4.9), so
    // the enum's, which is why it has none, is said where its size is read:
    // else the program would have no error at all. The name after the enum
    // is the top level's, whatever a body reading the size declares.
    Arena a = arena_make();
    CHECK_STR(check_loaded(&a,
                           "E :: enum Gone { A; }\n"
                           "#if size_of(E) > 0 { yes :: () {} }\n"
                           "main :: () { yes(); }\n",
                           SYSTEM_WINDOWS),
              "1:11: unknown type 'Gone'\n");
    CHECK_STR(check_loaded(&a,
                           "E :: enum Gone { A; }\n"
                           "H :: [2]E;\n"
                           "#if size_of(H) > 0 { yes :: () {} }\n"
                           "main :: () { yes(); }\n",
                           SYSTEM_WINDOWS),
              "1:11: unknown type 'Gone'\n");
    CHECK_STR(check_source(&a,
                           "x :: #run f();\n"
                           "f :: () -> int { Local :: u8; y: Local = 1; return size_of(E) + y; }\n"
                           "E :: enum Local { A; }\n"
                           "main :: () { }\n"),
              "3:11: unknown type 'Local'\n");
    // Its size is int's until then, in the count of the array it names too.
    CHECK_STR(check_loaded(&a,
                           "Bytes :: [size_of(E)]u8;\n"
                           "E :: enum Bytes { A; }\n"
                           "#if size_of(E) > 0 { yes :: () {} }\n"
                           "main :: () { yes(); }\n",
                           SYSTEM_WINDOWS),
              "2:11: an enum's type must be an integer type, not '[8]u8'\n");
    arena_free(&a);
}

TEST(a_size_over_an_alias_is_known) {
    // An alias of an integer type is no mistake after enum, so nothing is
    // silent for want of the enum's size: the #run has a value, 3, and an
    // array of none is of size 0.
    Arena a = arena_make();
    CHECK_STR(check_with_preload(&a,
                                 "Byte :: u8;\n"
                                 "E :: enum Byte { A; B; }\n"
                                 "S :: struct { e: [2]E; }\n"
                                 "f :: () -> int { s: S; s.e[0] = .B; return size_of(S) / size_of(E) + cast(int) s.e[0]; }\n"
                                 "N :: #run f();\n"
                                 "main :: () { n := 1 / (N - 3); p: *[0]E; n = p - p; }\n"),
              "6:21: division by zero\n"
              "6:48: can't subtract pointers to '[0]E': it has no size\n");
    arena_free(&a);
}

TEST(an_if_reaches_an_instance_in_a_circle) {
    // The instance has no type once the #if's condition finds the circle,
    // so there's nothing of it to name when the program is checked.
    Arena a = arena_make();
    CHECK_STR(check_loaded(&a,
                           "Box :: struct (T: Type) { v: T; }\n"
                           "S :: struct { b: Box(S); }\n"
                           "#if size_of(S) > 0 { yes :: () {} }\n"
                           "main :: () { yes(); }\n",
                           SYSTEM_WINDOWS),
              "2:1: 'S' contains itself; it can hold a pointer to itself, *S\n"
              "    in 'Box' with T = S, used at test.rig:2:18\n");
    CHECK_STR(check_loaded(&a,
                           "Box :: struct (T: Type) { v: T; }\n"
                           "S :: struct { b: Box(E); }\n"
                           "H :: [3]S;\n"
                           "E :: enum H { A; }\n"
                           "#if size_of(S) > 0 { yes :: () {} }\n"
                           "main :: () { yes(); }\n",
                           SYSTEM_WINDOWS),
              "2:1: 'S' is defined in terms of itself\n");
    arena_free(&a);
}

TEST(a_size_behind_a_mistake_is_known) {
    // A pointer, a view or a resizable array has its size whatever it leads
    // to, and an empty struct is empty beside a mistake.
    Arena a = arena_make();
    CHECK_STR(check_loaded(&a,
                           "B :: struct { x int; }\n"
                           "S :: struct { a: *B; b: []B; c: [2]*Gone; d: (b: B) -> B; }\n"
                           "Empty :: struct {}\n"
                           "Holds :: struct { b: B; e: Empty; }\n"
                           "f :: (h: Holds) #foreign libc;\n"
                           "N :: size_of(S) - 48;\n"
                           "#if size_of(S) == 48 { yes :: () {} } else { no :: () {} }\n"
                           "main :: () { yes(); no(); n := 1 / N; n = 1 / size_of(Empty); }\n",
                           SYSTEM_WINDOWS),
              "1:17: expected ':', found identifier 'int'\n"
              "2:37: unknown type 'Gone'\n"
              "5:10: a foreign procedure can't take 'Holds': it holds 'Empty', a struct of size 0, which C has no way to "
              "pass\n"
              "8:21: unknown identifier 'no'\n"
              "8:34: division by zero\n"
              "8:45: division by zero\n");
    arena_free(&a);
}

TEST(a_size_not_known_is_still_an_integer) {
    // Only the number is unknown: a size where no integer goes is an error,
    // and so is a mistake beside one.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "S :: struct { b: Gone; }\n"
                           "main :: () {\n"
                           "    s: string = size_of(S);\n"
                           "    n := size_of(S) * 2;\n"
                           "    n.x = 1;\n"
                           "    n = size_of(S) / 0;\n"
                           "    x: u8 = 1 << size_of(S);\n"
                           "    x = 1 << n;\n"
                           "    y: int = size_of(S) * 1.5;\n"
                           "    p: *S; s = p - p;\n"
                           "    if n == { case size_of(S); case 1; case 1; }\n"
                           "    if size_of(S) { }\n"
                           "}\n"),
              "1:18: unknown type 'Gone'\n"
              "3:17: a value of type 'int' doesn't convert to 'string' implicitly\n"
              "5:7: '.x' needs a struct or a pointer to one, not 'int'\n"
              "6:20: division by zero\n"
              "8:9: a value of type 'int' doesn't convert to 'u8' implicitly\n"
              "9:14: a value of type 'float32' doesn't convert to 'int' implicitly\n"
              "10:16: a value of type 'int' doesn't convert to 'string' implicitly\n"
              "11:45: this value already has a case at test.rig:11:37\n"
              "12:8: the condition of 'if' must be a bool, not 'int'\n");
    arena_free(&a);
}

TEST(no_run_uses_a_size_not_known) {
    // A #run that needs the size, or holds or describes a value of it,
    // doesn't run: it has no value, and what needs that says nothing more.
    // Any other does.
    Arena a = arena_make();
    CHECK_STR(check_with_preload(&a,
                                 "S :: struct { b: Gone; }\n"
                                 "D :: struct { a: int; a: int; }\n"
                                 "E :: enum float32 { A; }\n"
                                 "size :: () -> int { return 1 / (size_of(S) - size_of(S)); }\n"
                                 "held :: () -> int { d: D; return 1 / d.a; }\n"
                                 "moved :: () -> int { p: *S; p += 1; return 1 / (p - p); }\n"
                                 "enumerated :: () -> int { e := E.A; return 1 / cast(int) e; }\n"
                                 "described :: () -> int { return 1 / (type_info(E).size - 8); }\n"
                                 "fine :: () -> int { p: *S; return 1 / cast(int) p; }\n"
                                 "a: [#run size()]int;\n"
                                 "b :: #run held();\n"
                                 "c :: #run moved();\n"
                                 "d :: #run enumerated();\n"
                                 "e :: #run described();\n"
                                 "f :: #run fine();\n"
                                 "main :: () { n := b + c + d + e; }\n"),
              "1:18: unknown type 'Gone'\n"
              "2:23: 'a' is already declared at test.rig:2:15\n"
              "3:11: an enum's type must be an integer type, not 'float32'\n"
              "15:6: #run failed: runtime error: division by zero\n"
              "    in fine (test.rig:9:37)\n"
              "    in #run (test.rig:15:6)\n");
    arena_free(&a);
}

TEST(a_shift_by_a_failed_run
```

- [ ] **Step 2: Run them:** `bin/unit-tests size_`. Expected: `6 passed, 4 failed`. `a_size_says_what_its_enums_type_got_wrong` and `a_size_over_an_alias_is_known` pass on main, and must still pass at the end: they hold Decision 6. `bin/unit-tests an_if_reaches`, on its own: the program crashes (Fact 12). In `no_run_uses_a_size_not_known`, for one, main adds `4:30: division by zero`, `6:51: can't subtract pointers to 'S': it has no size` and three `#run failed: runtime error: division by zero`, at 11:6, 13:6 and 14:6.
- [ ] **Step 3: The type.** `types.h`, the last field of `Type`, and beside `type_align`:

```cpp
    bool size_unknown;    // TYPE_STRUCT, TYPE_ENUM: a mistake, said, hides part of what decides its
                          // size, as a field with no type does (spec 9.2), so size, align and the
                          // fields' offsets are a guess, and an array's of it too. Set only where
                          // the mistake is said. What reads a size while checking asks first
                          // (check.h's check_size_known)
};

// Whether t is of size 0, an empty struct or an array of none, and is known
// to be: false when its size, or its elements', isn't known
// (Type.size_unknown).
bool type_is_empty(Type *t);
```

  `types.cpp`, after `type_align`, and a last `false` in the three initializers (`BUILT_IN`, `type_string`, `float_name`):

```cpp
bool type_is_empty(Type *t) {
    if (t->size) return false;
    while (t->kind == TYPE_ARRAY) t = t->element;
    return !t->size_unknown;
}
```

- [ ] **Step 4: The layout**, `checker.cpp`:
  - `late_layout` returns whether the size is known: `true` for what has a size of its own, and for an array whose counts are right, one too big included (Limits):

```cpp
    u64 count = 0;
    bool counted = array_count(c, written, &count);
    if (!late_layout(c, written->element, size, align)) counted = false;
    // Dividing, as check_array_type does, so the check can't overflow.
    if (!counted || (*size && count > (u64)(TYPE_MAX_SIZE / *size))) {
        *size = 0;
        return counted;
    }
    *size *= (s64)count;
    return true;
}
```

  - `lay_out`: `t->size_unknown = true;` before the `continue` of a field declared twice; `if (!late_layout(c, field->type_expr, &size, &field_align)) t->size_unknown = true;` for a late field; and after the field's size is known, for any other:

```cpp
        if (!field->is_late && (!type || !check_size_known(c, type))) t->size_unknown = true;
```

  - `lay_out_tag`, after the tag's type is resolved:

```cpp
        t->size_unknown |= !written || written->kind != TYPE_INTEGER;
```

  - `refuse_empty_c_part` and `empty_held_by` ask `type_is_empty`.
- [ ] **Step 5: An enum's type.** `ast.h`, in `Ast_Enum`:

```cpp
    bool type_checked;           // type_expr's mistakes are said (checker.cpp's check_enum_type)
```

  `checker.cpp`, before `check_enum_members`, which now calls `check_enum_type(c, e)` in place of the code that is moved here. `check.h` declares `check_size_known`, with its comment, after `check_layout`:

```cpp
// The type written after enum e's keyword, resolved for its own mistakes,
// once: anything but an integer type is "an enum's type must be an integer
// type, not 'float32'", at it, and the enum is then over int, as
// declare_top_level made it, its size unknown from here on
// (Type.size_unknown). Until then, and while it's resolved, its size is
// int's, so nothing is silent for want of it before the mistake is said. It's
// resolved as a pointer's target is (behind_pointer): a struct named there
// isn't laid out, it's only named.
static void check_enum_type(Checker *c, Ast_Enum *e) {
    if (!e->type_expr || e->type_checked) return;
    e->type_checked = true;
    Outer_Scopes scopes = leave_scopes(c);  // its name is the top level's
    Type *written = resolve_written(c, e->type_expr, true);
    return_to_scopes(c, scopes);
    if (written && written->kind == TYPE_INTEGER) return;
    e->declared->size_unknown = true;
    if (!written) return;
    diag_error(c->diag, e->type_expr->pos, "an enum's type must be an integer type, not '" STR_FMT "'",
               STR_ARG(type_name(c->arena, written)));
}

bool check_size_known(Checker *c, Type *t) {
    while (t->kind == TYPE_ARRAY) t = t->element;
    if (t->kind == TYPE_ENUM) check_enum_type(c, t->enum_decl);
    return !t->size_unknown;
}

// Whether t's size, an array's elements' too, is known (Type.size_unknown).
// When it isn't, the mistake that hides it is said by then, so what needs
// the size says nothing: an enum's, in the type after its keyword, is
// looked for here, and said, if it wasn't yet, as an enum has its Type
// before that's looked at (declare_top_level).
bool check_size_known(Checker *c, Type *t);
```

  `declare_top_level` keeps its code for an enum, and only its comment changes: `check_enum_type` says what's wrong with the name now. Its loop over the instances a decider made passes over one with no type (Fact 12):

```cpp
    // The struct instances a decider made, in the order it made them, so
    // each one's arguments are named again before it: named again too. One
    // the decider found in a circle has no type to name.
    for (s64 i = 0; report && i < c->file->struct_instances.count; i++) {
        Ast_Instance *inst = c->file->struct_instances[i];
        if (!inst->structure->declared) continue;
```

- [ ] **Step 6: What reads a size.** `check_expr.cpp`: a subtraction of pointers asks `type_is_empty(left->pointee)`, and `check_size_of` ends:

```cpp
    size_of->is_constant = check_size_known(c, t);
    if (size_of->is_constant) size_of->constant = (u64)t->size;
    return &type_untyped_int;
```

  `check_run.cpp`: `has_failed_run` gets `case AST_SIZE_OF: return e->type && !e->is_constant;`. The walks:

```cpp
    // walk_expression
    if (!e->type || e->might_convert || (e->kind == AST_SIZE_OF && !e->is_constant)) return false;
    // walk_struct
    if (!check_finished_layout(r->c, t) || t->size_unknown) return false;
    // walk_enum
    if (!check_enum_values(r->c, t) || t->size_unknown) return false;
    // walk_type
    if (t->kind != TYPE_STRUCT) return check_size_known(r->c, t);
```

- [ ] **Step 7: The comments** of each function changed say what is new, in a sentence: `refuse_empty_c_part`, `late_layout`, `empty_held_by`, `lay_out`, `lay_out_tag`, `check_enum_members`, `declare_top_level`'s enum, `check_size_of`, `has_failed_run` (`check.h`), the four walks, `Ast_Size_Of` (`ast.h`), and `size_of`'s rule in `checker.h`.
- [ ] **Step 8: Run the tests of Step 2 again.** Expected: `10 passed, 0 failed`, and `1 passed` for `an_if_reaches`. Then all of `bin/unit-tests`: `2258 passed, 0 failed, 1 skipped`. Commit: `A type with a part missing has no known size`.

### Task 3: A whole program, the spec and the comparison

**Files:**
- Create: `tests/errors/broken_type_size.rig`, `tests/errors/broken_type_size.err`
- Modify: `docs/rig-spec.md`

- [ ] **Step 1: Write the program:**

```rig
// A struct with a field given up for a syntax error may have any size
// (issue #423), and so has what holds one. What needs that size says
// nothing: C's rule against empty structs, a division, a count, an #if's
// condition, a #run. Each mistake of its own is still said.
Header :: struct {
    magic u32;
}

Packet :: struct { header: Header; }
Packets :: struct { all: [4]Packet; }
Nothing :: struct {}

send :: (p: Packet) #foreign libc;
send_all :: (p: Packets) #foreign libc;
send_nothing :: (n: Nothing) #foreign libc;

SIZE :: size_of(Packet);
buffer: [SIZE]u8;

#if size_of(Packets) > 64 {
    BIG :: true;
} else {
    SMALL :: true;
}

per_page :: () -> int { return 4096 / size_of(Packet); }
PAGE :: #run per_page();

main :: () {
    count := buffer.count / size_of(Packet);
    if BIG { count = PAGE; }
    name: string = size_of(Packets);
    none := 1 / size_of(Nothing);
}
```

  and what it prints:

```
tests/errors/broken_type_size.rig:6:11: error: expected ':', found identifier 'u32'
        magic u32;
              ^
tests/errors/broken_type_size.rig:15:21: error: a foreign procedure can't take 'Nothing', a struct of size 0, which C has no way to pass
    send_nothing :: (n: Nothing) #foreign libc;
                        ^
tests/errors/broken_type_size.rig:32:20: error: a value of type 'int' doesn't convert to 'string' implicitly
        name: string = size_of(Packets);
                       ^
tests/errors/broken_type_size.rig:33:15: error: division by zero
        none := 1 / size_of(Nothing);
                  ^
```

- [ ] **Step 2: Run it:** `bin/run-tests --only errors/broken_type_size`. Expected: 5 passed. Main's `rig` gives nine errors: these four, and `'Packet'` at 13:13 and `'Packets'` at 14:17 of size 0, `division by zero` at 26:37 and 30:27, and `unknown identifier 'BIG'` at 31:8.
- [ ] **Step 3: The spec**, 9.2, added at the end of the paragraph that starts "An identifier found is named:":

  > A type's size is unknown when a mistake hides part of it: a struct's or a union's with a field of unknown type or one declared twice, an enum's or a tagged union's when what is written for its integer type isn't one, and that of whatever holds such a type by value. `size_of` it is then an integer of unknown value, and nothing more is reported for want of that value: a constant or a count made from it says nothing, a top-level `#if` on it is one whose condition has an error, a `#run` that needs it doesn't run, and a procedure that passes such a type to C isn't said to pass one of size 0 (section 7.6).

- [ ] **Step 4: Both full suites** on Windows, debug and release, and on Linux, debug. Expected on Windows: `2258 passed, 0 failed, 1 skipped` and `3903 passed, 0 failed, 5 skipped`. On Linux: `2242 passed, 0 failed` and `3874 passed, 0 failed, 6 skipped`.
- [ ] **Step 5: Compare with main** over every tracked `.rig` file, with `rig check` and an untrusted `rig lsp-check`: no file differs. Run the suite once in main's copy too, or give it the other's `.build/tests/cache`: two programs of `tests/projects/locked` load a file from there. Commit: `Spec and a test for a size a mistake hides`.

## Release note

> A struct with a field of a broken or unknown type no longer adds errors where its size is used, such as a division by zero, a struct "of size 0" passed to C or the names of an `#if`'s other branch. A generic struct's instance in a circle that a top-level `#if` reaches no longer crashes the compiler.

Label: `bug`.

## Settled

1. **No open choices.** The one fact on the type (Decision 1) stands.
2. **The untyped shift by a `#run` that didn't run** (Task 1) stays in this change: `1 << size_of(S)` needs it, and it takes a false error off a valid program in the editor.
3. **Found on main and filed apart:** an alias of a constant gives an error at every use as a type (#430), and a field declared twice makes a literal of the struct an error too (#431).
4. **Found on main, left alone and filed as #434:** an enum over an alias of an integer type is over `int` (Fact 11), where spec 3.18 and 3.22 make it the alias's type: `size_of(E)` of an `enum Byte` is 8, and a member may be 300. Mending it changes what valid programs do, so it isn't this change's.
