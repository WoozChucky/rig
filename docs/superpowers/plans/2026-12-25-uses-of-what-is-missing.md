# What a broken or missing declaration might have declared (issues #382, #404, #408, #409 and #411) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A struct with a syntax error, a switch's broken value, a file that can't be read, an `#if` given up and a comment never closed each give their own error, and none for the uses of what they would have declared. Every mistake that no missing declaration could make right is still said.

**Architecture:** Three pieces of state already answer "might the broken or missing thing have declared this?": a declaration with no type (null `Type *`), `Ast_File.lost_a_file` and `Checker.lost_a_local`. The change makes more places ask them.

- A `using` whose type is unknown stays a `using`. A member not found past one says nothing, and neither does a pointer that might convert through one.
- `lost_a_file` is also kept per scope, so an operator is only forgiven where the missing part could have declared it.
- An alias of a declaration given up on may be a type.
- A switch with no type looks a tagged union's member up, and doesn't check it as a value.

**Tech Stack:** C++ (`src/checker.cpp`, `src/check_expr.cpp`, `src/load.cpp`, `src/parser.cpp`, `src/ast.cpp`), the unit tests, `tests/errors`.

**Spec:** `docs/rig-spec.md` 9.2, with 3.21, 4.9, 6.14 and 7.13.

**Prototype:** the whole change, tests and spec included, was built against main at 6e46a967. It isn't in the repository. Task 4's `lost_own_file` isn't in it: the check of this plan against the code added it, built and tested on top of the prototype.

## Global Constraints

- A program with none of these mistakes gives the same output as before, and takes the same time.
- Messages keep their wording. None is new.
- An error is left out only when the broken or missing thing could have declared or changed what it is about.
- Comments are full sentences, wrapped like their neighbours.
- Out of scope: a struct's size when a field's type is unknown (see Limits).

## Facts (main at 6e46a967)

1. **The five issues reproduce.** Each program below has one mistake.

   | Issue | The mistake | Main also says |
   |---|---|---|
   | #382 | `if s 1 == { case Shape.rect; }` | `'Shape.rect' holds a 'Rect'; make one with Shape.{rect = ...}` |
   | #404 | `x int;` in `Entity`, reached by `using` | `unknown identifier 'id'`, `'Player' has no field 'id'` |
   | #408 | `x int;` in `Vec2`, `W :: Vec2;`, `#if size_of(W) == 8` | `'W' is not a type` |
   | #409 | `a int;` in a struct right before `/* x` | `a procedure called 'main' is needed` |
   | #411 | `#load "missing.rig";`, then `v + v`, `make(int)`, `p.id` through `using` | `'+' needs numbers, not 'V'`, `'int' is a type, not a value`, `'P' has no field 'id'` |

2. **`using_takes` refuses a type that is unknown**, so the field becomes an ordinary one, and no later stage can tell that it might hold the name.
3. **`broken_operator_might_serve` asks only `operators_broken`**, never `lost_a_file`. `x op= e` and the unary operators go through it too.
4. **Operators have no scope** (spec 7.13), but one needs a type it can name. A module can't name the program's types, unless the main file is a module's `module.rig` that it imports back (spec 2.14). So a failed `#import` can't have declared `+` for a struct of the program, and a failed `#load` in the program can.
5. **`lost_a_file` is one flag for the whole program.** It doesn't say whose file is missing. `J.foo` with `J`'s own file missing is `'foo' isn't one of J's public names` on main.
6. **An unclosed comment hides `main` only by accident.** The parser's broken entry with no name does it, and a broken struct right before the comment takes that entry's place (#409). Names behind the comment are always reported: 77 of 77 small programs got a list of `unknown identifier` and `unknown type`.
7. **`may_be_alias` and `may_call_instance` follow a name to a struct or an enum**, and take a broken entry (an `Ast_Proc` with `is_broken`) for a procedure.
8. **A default value can't name a parameter's field** (spec 7.2), so an unknown name there is wrong whatever the `using` parameter's type has.
9. **`#run` never lowers an expression with no type**, so clearing `e->type` is the safe way to say nothing. A pointer that might convert keeps its type, as what else is wrong with it must be said, and is marked instead (`Ast.might_convert`).
10. **Two more errors follow from a broken struct**, found by the comparison: `U.{r = .{4}}`, `r` of a broken type, in a global is `a global's value must be known while compiling, for now`; and `a + .{1}`, `a` of one, is `this literal's type isn't known; ...`.

## Decisions

1. **All five issues are in.** Four ask one question. #382 is smaller: the switch has no type, so no member can be of the wrong kind.
2. **An unknown `using` keeps `is_using`, with a null type.** Member lookup, `using` parameters and pointer conversion read that one state. A second flag was not needed. Only a name, an instance or one pointer to either does: `using a: [2]Gone` can't take a `using`, whatever `Gone` is, so it becomes an ordinary field.
3. **What is found still wins.** A field at any depth, a global or a procedure found by a name is what the name means, even past an unknown `using`. So calls of known procedures in a `using` body stay checked. The other choice, giving every such name no type, would silence most of a body.
4. **`-2` from `check_find_member`** means "not found, but an unknown `using` was on the way". Only the callers that say "not found" tell it from 0. A literal's field name (`B.{x = 1}`) isn't one of them: a literal can't name a field reached through `using`, so that error stays.
5. **An unknown name in a `using` body sets `lost_a_local`**, which already means "a name declared nowhere may exist". In a default value it is still reported (fact 8).
6. **The scope keeps its own `lost_a_file`** (`Ast_Scope.lost_a_file`). It is set for a `#load`, an `#if` and a comment, not for an `#import`, whether the loader or the parser lost it: `#import;`, or an `#import` in a body, leaves `v + v` an error, as on main. An operator on a type of the program's files is forgiven only when the program's scope lacks something, or, when a module imports that scope, when anything is missing. On a module's type, it is forgiven when anything is missing.
7. **Only an operator a program may declare is forgiven** (`operator_can_be_declared`). `!v`, `v && v`, `v[0]`, `for v`, `n + "a"` and `p + p` are still reported.
8. **A call of a name nothing declares may be a generic's**, so a type among its arguments is checked as a type. This covers a missing file, two imports' name (main's `ambiguous` test, now replaced) and a plain typo: `mak(int)` says `unknown identifier 'mak'` once. A wrong argument is still said.
9. **An unclosed comment counts as a missing file.** That is what it is: the rest of the file isn't there. See Settled.
10. **A `.{...}` or a `.NAME` with an unknown type on the other side says nothing**, as a field's value or as an operand of an operator that can be declared. It is fact 10, two lines, and the same rule.

## Limits

- **A struct's size leaves out a field of unknown type.** `B :: struct { x int; }`, `S :: struct { b: B; }`: `10 / size_of(S)` is `division by zero`, `#if size_of(S) > 0` takes the wrong branch, and a foreign procedure that takes an `S` is refused as of size 0. This is another question ("how big?"), it is so on main, and it needs its own issue.
- **A declaration given up on with no name** (`Box x :: struct { ... }`) hides only a missing `main`, as on main. Uses of `Box` are `unknown type 'Box'`.
- **A guess can be wrong when the name exists elsewhere.** With `using a1: A; using c1: C;`, `A` broken, `b.x` is `C`'s `x`, even if `A` has one too. An error about its type may then follow.
- **An alias hides what is written behind it.** `W :: [2]Gone;`, `using a: W;`: `W` has no type, and only its name is written, so `a` counts as unknown, though no `Gone` could make it a struct.
- **A pointer that might convert is only looked at where one type meets another.** Given to a generic's pattern (`f :: (b: *Box($T))`) or to a declared operator (`v + *p`), it still says that it doesn't fit, as on main.
- **A named import with no string** (`J :: #import;`) has no scope to be looked in: `J.make(int)` still says `'int' is a type, not a value`, as on main.
- **A broken operator beside a whole one of the same token:** a use takes the whole one, and may say what is wrong with that.
- **Real errors now hidden until the first mistake is fixed:** a misspelt name in the body of a procedure with a `using` parameter of unknown type; a misspelt field of a struct with such a `using`; an operator nobody declared, on a struct or an enum, while a file is missing; any unknown name while a comment isn't closed.
- **`lost_a_file` still hides unknown names in every scope**, so a file missing in a module that is imported by name also hides a typo in the program, as on main.

## Review Focus

1. `take_using_struct` sets `*lost` only for a field reached by the walk, after `check_late_field` had its turn. A late field refused by `using_takes` has `is_using` false, so it isn't unknown.
2. `find_through_using` returns `-2` only with nothing found and nothing said. `check_find_using` never returns it.
3. `might_hold_base` follows value `using` fields only, as `type_find_base` does. It runs only after a conversion has failed.
4. `check_convert` returns true for a pointer that might convert, which keeps its type and is marked `Ast.might_convert`: a `#run` that reaches one must not run, and whether it is known while compiling is still checked where a global's or a constant's value is.
5. `lose_load` when a file already known to be unreadable is named again: that scope lacks it too.
6. `shadow_unsure` relied on `is_using` being cleared for a type the shadow doesn't know. It now looks at the type.

---

### Task 1: A switch with no type (#382)

**Files:**
- Modify: `src/check_expr.cpp`, `src/checker.cpp`, `src/check.h`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the test** `a_switch_with_no_type_takes_any_member`, before `a_syntax_error_says_no_missing_return`:

```rig
Rect :: struct { w: int; }
Shape :: union #tagged { rect: Rect; count: int; none: void; }
f :: (s: Shape) {
    if s 1 == { case Shape.rect; case Shape.none; case Shape.nope; case 1 + "a"; }
    if s. == { case Shape.count; n := it + 1; case .nope; }
    if 1.5 == { case Shape.rect; case Rect; }
    if nope == { case Shape.rect; it.w = 1; case missing; }
}
main :: () {}
```

```text
4:10: expected '{', found integer literal
4:62: 'Shape' has no member 'nope'
4:75: '+' needs numbers, not 'string'
5:11: expected a field's name, found '=='
6:8: a switch needs an integer, an enum, a bool, a string, a pointer or a tagged union, not 'float32'
6:39: 'Rect' is a type, not a value
7:8: unknown identifier 'nope'
7:50: unknown identifier 'missing'
```

  And, with nothing broken, `f :: (s: Shape) { if s == { case Shape.count; } n := Shape.count; }` on line 2 after `Shape :: union #tagged { count: int; }`: `2:60: 'Shape.count' holds a 'int'; make one with Shape.{count = ...}`.
- [ ] **Step 2: Run it:** `bin/unit-tests a_switch_with_no_type`. Expected on main's code: it fails, with `4:28: 'Shape.rect' holds a 'Rect'; ...` and three more like it.
- [ ] **Step 3: The rule**, after `names_a_member`:

```cpp
void check_unmatched_case(Checker *c, Ast *value) {
    if (value->kind != AST_MEMBER || !names_a_member(c, value)) {
        check_value(c, value);
        return;
    }
    Ast *operand = ((Ast_Member *)value)->operand;
    Ast_Struct *s = (Ast_Struct *)through_alias(lookup_name(c, (Ast_Name *)operand, nullptr));
    if (s->declared) tagged_member_named(c, s->declared, value);
}
```

  `check_switch` calls it where it called `check_value` for `!t`. Declare it in `check.h` after `tagged_member_named`, with a comment that says a member is right for a switch on its union, whatever it holds.
- [ ] **Step 4: Run** `bin/unit-tests switch`. Expected: all pass. Commit: `A switch with no type takes any union's member`.

### Task 2: An alias of a broken declaration (#408)

**Files:**
- Modify: `src/checker.cpp`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the test** `an_alias_of_a_broken_declaration_is_a_type`, through `check_loaded(..., SYSTEM_WINDOWS)`:

```rig
V :: struct { x int; }
L :: struct (T: Type) { x int; }
W :: V;
W2 :: *W;
W3 :: L(int);
N :: 5;
S :: struct { a: W; b: W2; c: W3; d: N; }
#if size_of(W) == 8 { E1 :: 1; }
#if size_of(W2) == 8 { E2 :: 1; }
#if size_of(W3) == 8 { E3 :: 1; }
main :: () { a: W3; b: W; b.x = 1; }
```

```text
1:17: expected ':', found identifier 'int'
2:27: expected ':', found identifier 'int'
7:38: 'N' is not a type
```

- [ ] **Step 2: Run it:** `bin/unit-tests an_alias_of_a_broken`. Expected on main's code: it fails, with `7:31: 'W3' is not a type` and four more like it.
- [ ] **Step 3: The rule.** `is_broken_entry(Ast *decl)`, before `may_call_instance`: `decl->kind == AST_PROC && ((Ast_Proc *)decl)->is_broken`. `may_call_instance` returns true for one, and so does `may_be_alias` where it accepts a struct or an enum. Both comments say why: the name may have been a type's.
- [ ] **Step 4: Run** `bin/unit-tests alias`. Expected: all pass. Commit: `An alias of a broken declaration may be a type`.

### Task 3: A using of unknown type (#404, and #411's third case)

**Files:**
- Modify: `src/checker.cpp`, `src/check_expr.cpp`, `src/check.h`, `src/types.h`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests**, before `literals_name_a_structs_own_fields`.
  - `a_using_field_of_unknown_type_may_have_any_name`:

```rig
A :: struct { a int; }
B :: struct { using a1: A; b: int; }
C :: struct { using b1: *B; c: int; }
D :: struct { union { using c1: C; z: int; }; }
K :: struct { k: int; }
main :: () {
    b: B; b.x = 1; b.b = "b";
    c: C; c.x = c.y; c.c = "c";
    d: D; d.x = 1; d.b = "d"; d.z.q = 1;
    k: K; k.x = 1;
    l := B.{x = 1};
}
```

```text
1:17: expected ':', found identifier 'int'
7:26: a value of type 'string' doesn't convert to 'int' implicitly
8:28: a value of type 'string' doesn't convert to 'int' implicitly
9:26: a value of type 'string' doesn't convert to 'int' implicitly
9:35: '.q' needs a struct or a pointer to one, not 'int'
10:13: 'K' has no field 'x'
11:13: 'B' has no field 'x'
```

    And an instance: `Box :: struct (T: Type) { using held: A; item: T; }`, `Kept :: struct (T: Type) { using held: T; }`, `K` as above, and on line 5 `main :: () { b: Box(int); b.x = 1; b.item = "b"; k: Kept(K); k.x = 1; }`: the syntax error, `5:45: a value of type 'string' doesn't convert to 'int' implicitly` and `5:64: 'Kept(K)' has no field 'x'`.
  - `a_using_parameter_of_unknown_type_may_have_any_name`:

```rig
A :: struct { a int; }
B :: struct { using a1: A; b: int; }
one :: (n: int) {}
f :: (using p: A) { x = 1; y(); one("a"); t: Nope; }
g :: (using p: *B) { x = 1; b = "b"; { z += x; } }
h :: (using p: *B, v: $T) { x = 1; b = v; t: Nope; }
i :: (using p: A, n: int = x) {}
j :: (using p: B, n: int = x) {}
k :: () { x = 1; }
main :: () { b: B; h(*b, 1); }
```

```text
1:17: expected ':', found identifier 'int'
4:37: argument 1 of 'one' has type 'string', which can't be converted to 'int'
4:46: unknown type 'Nope'
5:33: a value of type 'string' doesn't convert to 'int' implicitly
6:46: unknown type 'Nope'
7:28: unknown identifier 'x'
8:28: unknown identifier 'x'
9:11: unknown identifier 'x'
```

  - `a_pointer_may_convert_through_a_using_of_unknown_type`:

```rig
Gone :: struct { x int; }
Base :: struct { id: int; }
Mid :: struct { using gone: Gone; }
P :: struct { using mid: Mid; }
P2 :: struct { using mid: *Mid; }
P3 :: struct { mid: Mid; }
f :: (b: *Base) {}
two :: () -> (*P, *P2) { return null, null; }
main :: () {
    p: P; p2: P2; p3: P3;
    f(*p); b: *Base = *p; same := *p == b;
    f(*p2);
    f(*p3);
    n: *int = *p;
    b, b = two();
}
```

```text
1:20: expected ':', found identifier 'int'
12:7: argument 1 of 'f' has type '*P2', which can't be converted to '*Base'
13:7: argument 1 of 'f' has type '*P3', which can't be converted to '*Base'
14:15: a value of type '*P' doesn't convert to '*int' implicitly
15:8: a value of type '*P2' doesn't convert to '*Base' implicitly
```

  - `a_literal_beside_an_unknown_type_says_nothing_more`, before `a_syntax_error_says_no_missing_return`:

```rig
R :: struct { w int; }
U :: union #tagged { r: R; none: void; }
g1: U = .{r = .{4}};
g2: U = .{r = .A};
g3: U = .{r = R.{4}};
v: int;
g4: U = .{r = v};
main :: () {
    r: R;
    a := r + .{1};
    b := .{1} - r;
    u: U = .{r = nope};
    c := .{1} && r;
    d := 1 + .{1};
}
```

```text
1:17: expected ':', found identifier 'int'
7:15: a global's value must be known while compiling, for now
12:18: unknown identifier 'nope'
13:10: this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}
14:14: this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}
```

  - In `using_takes_a_struct_or_a_pointer_to_one`, the case with `using a: Nope; using b: *Nope;` loses its third line, `2:27: 'S' has no field 'zz'`, and its comment says that a use of a field it may have says nothing.
- [ ] **Step 2: Run them:** `bin/unit-tests using`, `bin/unit-tests a_pointer_may` and `bin/unit-tests a_literal_beside`. Expected on main's code: the four new tests and the changed one fail.
- [ ] **Step 3: The state** (`src/checker.cpp`).
  - `using_takes` returns true for a null type.
  - `add_using_params` adds a parameter whose type is known, and sets `c->lost_a_local = true` for a `using` one whose type isn't.
  - `shadow_unsure` compares with `!(copy->is_using && copy->type)`, where `copy` is `proc->params[own++]`.
- [ ] **Step 4: The lookup** (`src/check_expr.cpp`).
  - `take_using_struct` takes a `bool *lost`, and sets it after `check_late_field`: `if (field->is_using && !field->type) *lost = true;`.
  - `find_through_using` ends with `if (!found && lost) found = -2;`.
  - `check_find_using` turns `-2` into `c->lost_a_local = true; return 0;`: the name may be a top-level one.
  - `place_named_values` tells `-1` (said) from `-2`: `reached == -1`, `reached > 0`.
  - `report_undeclared` asks `!c->lost_a_file && (!c->lost_a_local || c->default_of)`.
- [ ] **Step 5: The conversion.** `might_hold_base` and its walk, after `check_base_conversion`:

```cpp
static bool holds_unknown_base(Type *t, Array<Type *> *seen) {
    for (s64 i = 0; i < seen->count; i++) {
        if ((*seen)[i] == t) return false;
    }
    array_add(seen, t);
    for (s64 i = 0; t->decl && i < t->decl->fields.count; i++) {
        Ast_Field *field = t->decl->fields[i];
        if (field->index < 0) continue;
        Type_Field *held = &t->fields[field->index];
        if (!field->anonymous && (!held->is_using || holds_pointer_or_view(field->type_expr))) continue;
        if (!held->type) return true;
        if (held->type->kind == TYPE_STRUCT && holds_unknown_base(held->type, seen)) return true;
    }
    return false;
}

bool might_hold_base(Type *from, Type *to) {
    if (!type_is_pointer(from) || !type_is_pointer(to)) return false;
    if (from->pointee->kind != TYPE_STRUCT || to->pointee->kind != TYPE_STRUCT) return false;
    Array<Type *> seen = {};
    bool might = holds_unknown_base(from->pointee, &seen);
    array_free(&seen);
    return might;
}
```

  Three callers, each after its conversion failed: `check_convert` marks the value (`Ast.might_convert`, at which `walk_expression` stops a `#run`), leaves it its type and returns true, so a global's or a constant's value is still checked to be known; `check_unify_pointers` returns null, asking both ways; `check_multi_assign` clears its target's type and goes on.
- [ ] **Step 6: The literal.** `check_field_value` ends with `if (!field_type && value->type && type_waits_for_one(value->type)) value->type = nullptr;`. In `check_binary`, before the two `builtin_operand` calls: `if ((!left || !right) && operator_can_be_declared(b->op)) return nullptr;`.
- [ ] **Step 7: Run** the three filters again, and `bin/unit-tests generic`. Expected: all pass. Commit: `A using of unknown type may have any field`.

### Task 4: What a missing file may declare (#411)

**Files:**
- Modify: `src/ast.h`, `src/ast.cpp`, `src/load.cpp`, `src/parser.cpp`, `src/checker.cpp`, `src/check_expr.cpp`, `src/check.h`
- Test: `tests/unit/test_checker.cpp`, `tests/unit/test_load.cpp`

- [ ] **Step 1: Write the tests.**
  - `what_a_missing_file_may_declare`, before `literals_name_a_structs_own_fields`: the tree parsed, `file->lost_a_file = true`, then checked.

```rig
V :: struct { x: int; }
E :: enum { A; B; }
P :: struct { using b: Base; n: int; }
one :: (n: int) {}
main :: () {
    v: V; e: E; p: P; n: int;
    a := v + v; b := -v; v += 1; c := v == v; d := e + 1; f := v + .{1};
    g := make(int); h := make(*V, n); i := x.make(V);
    p.id = 1; q: *V = *p;
    n + "a";
    j := !v;
    v.y = 1;
    p.n = "a";
    one(int);
    v[0];
}
```

```text
10:7: '+' needs numbers, not 'string'
11:10: '!' needs a bool, not 'V'
12:7: 'V' has no field 'y'
13:11: a value of type 'string' doesn't convert to 'int' implicitly
14:9: 'int' is a type, not a value
15:6: '[]' needs an array, a view, a string or a pointer, not 'V'
```

    And a whole program, line 2 `main :: () { a := mak(int); b := mak(*V, 1 + "a"); }`: `2:19: unknown identifier 'mak'`, `2:34: unknown identifier 'mak'` and `2:44: '+' needs numbers, not 'string'`.
  - `what_a_scope_lacks_is_its_own`, before `foreign_says_nothing_more_of_a_name_said`: module `a` has `MV`, `known` and, on line 3, `#load "gone";`; module `b` has `BV`.

```rig
A :: #import "a";
B :: #import "b";
V :: struct { x: int; }
main :: () {
    A.lost(); w: A.Lost; A.known(1);
    m: A.MV; n := m + m;
    B.lost();
    b: B.BV; c := b + b;
    v: V; x := v + v;
}
```

```text
main.rig:5:26: 'A.known' takes 0 arguments, but 1 was given
main.rig:7:7: 'lost' isn't one of b's public names
main.rig:9:18: '+' needs numbers, not 'V'
modules/a/module.rig:3:7: 'DIR/modules/a/gone' isn't a .rig file
```

    A path with no `.rig` keeps the system's own words for a missing file out of the test.
  - `load_failure_loses_a_scopes_file`, before `import_finds_a_module_in_the_first_place_that_has_it`: a table of the main file's text, `scopes[0].lost_a_file` and `scopes[1].lost_a_file`. `Whole` lacks nothing. `Lacks` has a `#load` that fails, `Undecided` an `#if nope`.

| Main file | Program's | Module's |
|---|---|---|
| `#import "Whole";` | false | false |
| the same, `#import;` | false | false |
| the same, `J :: #import;` | false | false |
| the same, `f :: () { #import "Nope"; }` | false | false |
| the same, `#load;` | true | false |
| the same, `f :: () { #load "gone.rig"; }` | true | false |
| the same, `#if x :: 1 { y :: 2; }` | true | false |
| the same, `#import "Nope";` | false | false |
| the same, `#load "gone.rig";` | true | false |
| the same, `#if nope { x :: 1; }` | true | false |
| `#import "Lacks";` | false | true |
| `#import "Undecided";` | false | true |
| `#import "Lacks";` and a `#load` of the same missing file | true | true |

- [ ] **Step 2: Run them:** `bin/unit-tests what_a_missing`. Expected on main's code: it fails, with `7:12: '+' needs numbers, not 'V'` first. `what_a_scope_lacks_is_its_own` fails too; the third needs `Ast_Scope.lost_a_file` to build.
- [ ] **Step 3: The state.** `bool lost_a_file` at the end of `Ast_Scope` (`new_scope`'s initializer in `load.cpp` gives it too), and in `ast.cpp`:

```cpp
void ast_lose_file(Ast_File *file, s32 f) {
    file->lost_a_file = true;
    if (file->scopes.count) file->scopes[ast_scope_of(file, f)].lost_a_file = true;
}
```

  In `load.cpp`, `lose_load(tree, load, holder)` sets only the tree's flag for an `#import`, and calls `ast_lose_file` for a `#load`. It replaces the four assignments in `follow_load`, and is also called where a file already known to be unreadable is named again (`file < 0`). A failed `#if` condition calls `ast_lose_file(tree, holder)`.

  The parser's `p->lost_a_file` doesn't tell a `#load` from an `#import`, so `Parser` gets `bool lost_own_file` after it: the file's own scope lacks it. A helper after `is_load_or_import` sets them:

```cpp
static void note_lost_load(Parser *p, Token *t) {
    if (!is_load_or_import(t)) return;
    p->lost_a_file = true;
    if (is_directive(t, "load")) p->lost_own_file = true;
}
```

  It replaces the five `if (is_load_or_import(...)) p->lost_a_file = true;` (`error_misplaced_load`, `skip_to_header_brace`, `statement_end`, `skip_to_next_declaration`, `resume_after_stray_tokens`) and `parse_load`'s assignment. The two for an `#if` (`parse_top_level_declaration`, `parse_top_level_block`) set both. `parse_statements` keeps and restores both. The end of `parse_into` becomes:

```cpp
    if (p.lost_a_file) file->lost_a_file = true;
    if (p.lost_own_file) ast_lose_file(file, p.tokens[p.tokens.count - 1].pos.file);
```
- [ ] **Step 4: Who asks it.** `lost_declarations(c, scope)` in `checker.cpp`: `c->lost_a_file && (!c->file->scopes.count || c->file->scopes[scope].lost_a_file)`. `report_not_public` returns when nothing hides the name and the module lost declarations. In `check_expr.cpp`:

```cpp
static bool lost_operand_operator(Checker *c, Ast **operands, s64 count) {
    for (s64 i = 0; c->lost_a_file && i < count; i++) {
        Type *t = operands[i]->type;
        if (!type_takes_operators(t)) continue;
        Ast *decl = t->kind == TYPE_ENUM ? (Ast *)t->enum_decl : (Ast *)t->decl;
        if (check_scope_of(c, decl->pos.file) != 0 || lost_declarations(c, 0)) return true;
    }
    return false;
}
```

  `broken_operator_might_serve` starts with `if (operator_can_be_declared(op) && lost_operand_operator(c, operands, count)) return true;`.
- [ ] **Step 5: The callee**, before `check_call`'s comment. It replaces the `ambiguous` test:

```cpp
static bool callee_undeclared(Ast *callee) {
    if (callee->kind == AST_MEMBER) callee = ((Ast_Member *)callee)->operand;
    if (callee->kind != AST_NAME || ((Ast_Name *)callee)->decl) return false;
    return ((Ast_Name *)callee)->module || !type_from_name(((Ast_Name *)callee)->name);
}
```

- [ ] **Step 6: Run** `bin/unit-tests what_a_`, `bin/unit-tests load_` and `bin/unit-tests operator`. Expected: all pass. Commit: `What a missing file may have declared says nothing more`.

### Task 5: A comment never closed (#409)

**Files:**
- Modify: `src/parser.cpp`, `src/ast.h`, `src/check.h`, `src/checker.cpp` (comments in the last three)
- Test: `tests/unit/test_checker.cpp`, `tests/unit/test_load.cpp`

- [ ] **Step 1: Write the test** `an_unclosed_comment_may_hold_declarations`, through `check_loaded` (`src()` accepts no lexer error). `S :: struct {`, `    a int;`, `}`, `/* x`, `main :: () { }`: `2:7: expected ':', found identifier 'int'` and `4:1: unterminated block comment`. And:

```rig
V :: struct { x: int; }
main :: () { v: V; w := v + v; helper(); t: Lost; v.y = 1; n: int = "a"; }
/* x
helper :: () { }
```

```text
2:53: 'V' has no field 'y'
2:69: a value of type 'string' doesn't convert to 'int' implicitly
3:1: unterminated block comment
```

  In `load_failure_loses_a_scopes_file`, two more rows: `#import "Whole";` and `/* x` is true and false, and `#import "Comment";`, whose module is `x :: 1;` and `/* y :: 1;`, is false and true.
- [ ] **Step 2: Run it:** `bin/unit-tests an_unclosed_comment`. Expected on main's code: it fails, with `1:1: a procedure called 'main' is needed` first.
- [ ] **Step 3: The rule.** The end of `parse_into`:

```cpp
    s64 last = p.tokens.count - 1;  // its TOKEN_EOF
    if (p.lost_a_file) file->lost_a_file = true;
    if (p.lost_own_file || ends_in_comment(&p, last)) ast_lose_file(file, p.tokens[last].pos.file);
```

- [ ] **Step 4: Run** `bin/unit-tests comment` and `bin/unit-tests load_failure`. Expected: all pass. Commit: `An unclosed comment may hold any declaration`.

### Task 6: The whole, end to end

**Files:**
- Create: `tests/errors/broken_type_uses.rig`, `tests/errors/broken_type_alias.rig`, `tests/errors/load_missing_uses.rig`, and their `.err`
- Modify: `docs/rig-spec.md`, `src/checker.h`

- [ ] **Step 1: Write the three programs**, each with real mistakes beside the broken or missing thing. A `.err` has the source line and the caret under each error, as its neighbours do. `@NO_SUCH_FILE@` stands for the system's own words.
  - `broken_type_uses.rig` (#382, #404): `Entity` with `x int;`, `Player` with `using base: Entity;`, a tagged union `Shape`, `using` parameters, `if s 1 == {`. Six errors: the two syntax errors, `'Shape' has no member 'nope'`, `hp = "full"` and `p.hp = "none"` (`a value of type 'string' doesn't convert to 'int' implicitly`), and `'heal' takes 2 arguments, but 1 was given`. Main says four more.
  - `broken_type_alias.rig` (#408): `Entity` again, `Handle :: Entity;`, `Count :: 5;`, `#if size_of(Handle) == 8`, `c: Count;`. Two errors: the syntax error and `'Count' is not a type`. Main says one more. It is a program of its own because an `#if` that fails loses a file, as this one does, and then no unknown name is said in the whole program.
  - `load_missing_uses.rig` (#411): `#load "load/nope.rig";`, then `v + v`, `v *= 2`, `v == -v`, `make(int)`, `p.id` and `e: *Entity = *p`, which say nothing, and four mistakes that do: `area(v) + "a"`, `v.z`, `area(p.hp)`, `!v`. Main says five more.

  #409 gets no program here: the runner's `names` test of one refuses a comment never closed that runs over more than one line, on main too, as its node's range is on no line of the file. The unit test goes through the loader.
- [ ] **Step 2: Run them:** `bin/run-tests --only _uses` and `--only broken_type`. Expected: all pass, and with main's `rig` the three fail.
- [ ] **Step 3: The spec**, 9.2's first text paragraph after the example. Its last sentence ends "..., and one with a branch that ended at an `else`, its `}` forgotten (below)." It goes on:

  > ; so is a block comment never closed, as it holds the rest of its file. While something is missing so, a call to a name declared nowhere may have been a generic's, so it may be given a type, and an operator that no declaration matches isn't reported when the missing part might have declared it for one of its operands' types (section 7.13): for a type of the program's own files, only a part those files lack themselves, as a module can't name it. A `using` field or parameter whose type is unknown, its declaration given up on or missing (section 3.21), might have a field of any name and be any struct: a field, or in the procedure's body a name, found nowhere else isn't reported, nor is a pointer that might convert through it.

- [ ] **Step 4: `checker.h`.** The `using` section says that a field of unknown type stays a `using` one. The operators' section adds what the program lacks to what is broken. The recovery section, at the end, adds the comment, the public names, the type arguments and the operators.
- [ ] **Step 5: Both full suites** on Windows, debug and release, and on Linux, debug. Expected on Windows: `2240 passed, 0 failed, 1 skipped` and `3883 passed, 0 failed, 5 skipped`. Commit: `Spec and tests for uses of what is broken or missing`.
- [ ] **Step 6: Compare with main** over every tracked `.rig` file, with `rig check` and an untrusted `rig lsp-check`. Expected: the same output but for one file, `tests/run/load/generic_struct_values.rig` checked alone, where `Ring(int, 4)`, `Ring` unknown, no longer adds `'int' is a type, not a value`.

## What the prototype showed

- **One thing broken at a time** (a field, a field's type, a `using`'s type, a type's header, a `#load`'s or an `#import`'s path, an `#if`'s condition, an operator's, a generic's or any other declaration, a switch's value, a token, a `/*` put in), in every `.rig` file of the repository and in 40 generated programs of up to five files: 16,165 inputs. 1,908 gave fewer errors than main, 14,257 the same, none more. None lost its last error.
- **A block of 30 known mistakes** (wrong fields, arguments, conversions, operators on built-in types, members, cases) put in front of each of the 16,165: every one main says, the prototype says too. The one error that went, 51 times, is `a procedure called 'main' is needed`, with `main` behind the comment never closed.
- **What went:**

  | Error | Times | Why it was false |
  |---|---|---|
  | `... isn't a library; ...` | 5,778 | a comment never closed might hold the `#library`; nearly all are files of the raylib module checked alone, which lack it anyway |
  | `unknown identifier`, `unknown type` | 4,965 | in the comment, or a field of an unknown `using` |
  | an operator's (`needs numbers`, `mismatched types`, ...) | 1,107 | declared in the missing part |
  | `... has no field ...` | 391 | an unknown `using` |
  | `... is a type, not a value` | 365 | a missing generic's argument |
  | `... is not a type` | 147 | an alias of a broken type |
  | `... holds a ...` | 127 | a case of a switch with no type |
  | a pointer's conversion | 91 | an unknown base |
  | the others (`main`, a global's value, a literal's or a member's type) | 69 | decisions 9 and 10 |

- **A valid file of 136,502 lines** takes 0.56 s to check with main and 0.57 s with the prototype, medians of 15 runs; the fastest took 0.55 s with both.

## Release note

> A type with a syntax error, a missing file, an `#if` given up or a comment never closed no longer adds errors where its declarations are used: through `using`, by an operator, in a generic's call, in an alias or in a switch's cases.

Label: the bug-fix category's.

## Settled

1. **A comment that is never closed hides every unknown name, type and operator, as a missing file does**, not only a missing `main` (#409). Forgetting `*/` near the top of a file then gives one error in place of a list of everything the rest declared. The cost: a misspelt name before the comment is reported only once the comment is closed. The other choice, a flag that only the `main` check reads, would have kept misspelt names visible, among the false errors.
2. **Found on main and filed apart:** a struct's size with a field of unknown type (#423), a name lost to a mistake right after it (#424), and the range of a comment never closed (#425), which is why #409 has no program in `tests/errors`.
