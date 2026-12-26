# A Generic's Built-in Types Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a built-in type written in a generic struct's field, or in a generic procedure's or operator's signature, is the type, whatever is declared as its name (issue #452).

**Architecture:** one condition. `at_generic_type_name` (`src/check_generic.cpp`) looks a written type's name up before resolving it, so that an alias is worked out first. It must skip a built-in type's name, as `written_generic` and `field_name_decl` in the same file do.

**Tech Stack:** C++ (`src/check_generic.cpp`), one unit test.

**Spec:** `docs/rig-spec.md` 3.1 ("The built-in type names always mean the built-in types") and 5.20, unchanged.

**Prototype:** the change and its test were built on main at 7bd4465d, in debug on Windows. The full suites haven't been run with it.

## Facts (each run on main at 7bd4465d)

1. Two modules, each with `u8 :: N;`, both imported plainly: `Row :: struct (N: int) { v: [N]u8; }`, `f :: (a: $T, b: u8)` and `operator + :: (a: V($N), b: u8)` give `'u8' is both a's ... and b's ...`. A plain struct or procedure with the same types builds.
2. One such import, and a branch that declares `u8` too: a condition that lays the struct out, `#if size_of(Row(3)) == 3`, gives `'u8' is declared in a top-level #if, so it can't decide another top-level #if`.
3. These build on main already: `Box(u8)` in a generic struct's field (in a generic's signature it's refused, as in 1), a `$N: u8` parameter, `size_of(u8)` in a generic's body, a struct's argument, `R(u8)`.
4. These stay errors, and are right: `f(u8)` for `f :: ($T: Type)` and `T == u8` in a `#modify` block read `u8` as an expression, which is then the constant (5.20).
5. A constant that names another is worked out by the lookup too, as it may be an alias: `u8 :: A; A :: size_of(R(2));`, with `R :: struct (N: int) { v: [N]u8; }`, is `'u8' is defined in terms of itself` on main, and builds with the change, rightly. `u8 :: A; A :: int;` stays `'u8' is a built-in type`, said in the constant's own turn.

## Global Constraints

- No message is new, and no program that builds on main changes.
- The change stays one condition.

## Review Focus

- A `$u8` parameter, refused, and a constant parameter named as a built-in type: the tests before the changed line (`is_type_parameter`, `is_mistyped`, `is_constant_parameter`) come first, as now.
- What the skipped lookup did besides finding the name: it works an alias out, and an alias can't be named as a built-in type; a constant's own mistake is still said in its own turn (fact 5).
- Any other place where a generic looks a written type's name up without asking `type_from_name` first.

### Task 1: The lookup

**Files:** `src/check_generic.cpp` (`at_generic_type_name`); `tests/unit/test_checker.cpp`.

- [ ] **Step 1: the test,** before the comment on `Branch_Read_Case`:

```cpp
TEST(a_generic_writes_a_built_in_type) {
    // u8 written where a type goes is always the type, in a generic struct's
    // field and a generic procedure's or operator's signature as anywhere
    // else, whatever two imports, or an import and a branch, declare as u8
    // (issue #452, spec 3.1).
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_generic_writes_a_built_in_type");
    write_scope_module(&a, dir, "m", "module.rig", "u8 :: 3;\n");
    write_scope_module(&a, dir, "n", "module.rig", "u8 :: 4;\n");
    const char *rows = "Box :: struct (T: Type) { v: T; }\n"
                       "Row :: struct (N: int) { a: [N]u8; b: *u8; c: []u8; d: Box(u8); e: (u8) -> u8; }\n"
                       "pick :: (a: $T, b: u8, c: []u8, d: Box(u8)) -> u8 { return b; }\n"
                       "operator + :: (a: Box($T), b: u8) -> u8 { return b; }\n"
                       "main :: () { r: Row(3); r.a[0] = pick(1, 2, .[], r.d); r.b = null; r.a[1] = r.d + r.a[0]; }\n";
    CHECK_STR(check_scoped(&a, dir,
                           string_cstr(&a, string_printf(&a, "#import \"m\";\n#import \"n\";\n%s", rows))),
              "");
    CHECK_STR(check_scoped(&a, dir,
                           string_cstr(&a, string_printf(&a,
                                                         "#import \"m\";\n#if true { u8 :: 4; }\n"
                                                         "#if size_of(Row(3)) == 48 { ZERO :: 0; }\n%s"
                                                         "f :: () { x := 1 / ZERO; }\n",
                                                         rows))),
              "main.rig:9:18: division by zero\n");
    arena_free(&a);
}
```

- [ ] **Step 2:** `bin/unit-tests a_generic_writes` fails: the first program gives fact 1's error at each `u8` but `Row`'s `Box(u8)`, the second fact 2's alone, at `Row`'s first `u8`.
- [ ] **Step 3: the code:**

```cpp
    } else if (!type_from_name(written->name)) {  // u8 is the type, whatever is declared as it (spec 3.1)
        find_name(c, written->name, written->pos);
```

- [ ] **Step 4:** the test passes, then both full suites, on Windows and Linux.
- [ ] **Step 5: compare with main** over every tracked `.rig` file, `rig check` and an untrusted `rig lsp-check`: the same output. **Commit.**

## Release note

- **Fixed:** a built-in type in a generic struct's field, or in a generic procedure's or operator's parameters, is no longer refused when imported modules declare something of its name.

## Settled

- **One line, no more:** nothing in the spec changes, and no other lookup is touched.
