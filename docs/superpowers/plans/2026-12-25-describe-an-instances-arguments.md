# A #run describes a generic struct's arguments whole (issue #433) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `#run` that describes a generic struct's instance, `type_info(Box(Item))`, no longer crashes the compiler, or gives a wrong description, when the type given to it is reached no other way.

**Architecture:** An instance's description holds its arguments (`describe_parameters` in `src/lower.cpp`). The walk of what a `#run` describes (`walk_described` in `src/check_run.cpp`), which lays out and finishes each type before lowering writes its description, follows an instance's fields only. It now follows its arguments too.

**Tech Stack:** C++ (`src/check_run.cpp`), the unit tests.

**Spec:** `docs/rig-spec.md` 3.16 already says a description reaches an instance's arguments; 7.8 gets one clause.

**Prototype:** the whole change, tests and spec included, was built against main at f434b1c2 and gave the results below. It isn't in the repository. It lacked the check of a type argument that lost its type (fact 6), which Step 3's code has.

## Global Constraints

- The first mistake is reported, and a `#run` whose description would need what a mistake left out doesn't run.
- Messages keep their wording. None is new.
- No expected output depends on the system.

## Facts (main at f434b1c2)

1. **The issue reproduces.** With `Box :: struct (T: Type) { v: u8; }` and `type_info(Box(Item))` in a `#run`:

   | `Item` | main | with the change |
   |---|---|---|
   | `struct { next: *int; }` | a segmentation fault | no error |
   | `struct { next: Gone; }` | a segmentation fault | `unknown type 'Gone'` |
   | `enum { A :: nope; }` | `internal compiler error: assertion failed: member->is_constant` | `unknown identifier 'nope'` |
   | a struct declared later, given as `*Item` | no error, but described with no members | described whole |

2. **A constant argument has the same fault:** its `Any` points at the description of its type. `Mode :: enum { A; B :: nope; }` and `type_info(Tag(.A))` fail the same assertion.
3. **Why it's rare:** a field that holds the argument (`v: T`) reaches it, and so does anything else the `#run` describes. Compiled code isn't affected, as everything is finished by then.
4. **A circle main lets by:** `S :: struct { a: [#run f()]u8; }`, where `f` describes `Box(S)`, describes an `S` still being laid out. It is `'S' is defined in terms of itself` with the change, as describing `*S` there is (spec 7.8).
5. **The suites pass with the prototype** (Windows, debug): 2265 unit tests, 1 skipped, and 3903 end-to-end tests, 5 skipped. `tests/debug/break_at_allocation` failed once in the full run, on a busy machine, and passed 3 of 3 alone.
6. **An argument may have no type any more.** `Ast_Alias.aliased` is null once every struct is laid out when a struct in it was in a circle or too big (`made_again_bindings` in `src/checker.cpp`), and a body's `#run` comes after that. With `B :: Box(*Bad);` and `Bad :: struct { b: Bad; }`, a `#run` in `main` that describes `B` is `assertion failed: aliased` in `describe_parameters` on main, and a segmentation fault with the prototype. The walk must fail there, saying nothing: `Bad`'s own error is said already.
7. **A `#modify` block has the fault and the circle too.** A block that reads the members of `Box(Late)`'s argument finds none on main, and finds them with the change. With `Check :: struct (T: Type) #modify { return type_info(T).size > 0; } { v: u8; }`, `Use :: struct { l: Check(Box(*Use)); }` passes on main and is `'Check' can't be used in its own #modify, which decides its instances` with the change, as `Check(*Use)` is on main (spec 7.12).
8. **Only a struct has parameters:** a union, tagged or not, can't take any (spec 3.23), and a constant one is a number, a bool, an enum's value or a string, so its value holds no description of its own.

## Decisions

1. **`walk_described` follows the arguments** through a small function of its own, `reach_arguments`, written as `describe_parameters` is: a type's binding reaches the type and `*Type_Info`, which its `Any` is of; a constant's reaches the constant's type. Only an instance's own copy has arguments (`inst->structure == t->decl`), not an anonymous member's struct in it. It returns false, which ends the walk, for a type argument with no type (fact 6).
2. **The new circle error stays.** The spec asks for it, and main's description of such an `S` was wrong. So does a `#modify` block's (fact 7), even when the block reads only the instance's size: a type is described whole or not at all, as `*S` is.

## Limits

- None known.

## Review Focus

1. **Another path from a description that the walk doesn't follow.** Compare every type `describe_type` and what it calls ask for with what `walk_described` reaches: members, tags, parameters, results, defaults, constants that hold values with descriptions of their own (an `Any` inside constant data).
2. **A generic instance inside a generic**, whose arguments are its own parameters, and an instance made while its generic's shadow is checked: is each binding's type known when the walk asks?
3. **A `#modify` block** that describes an instance goes through the same walk.
4. **A new false circle:** a valid program that describes an instance given a type under way, in a way main got right.

## Task 1: The walk follows an instance's arguments

**Files:** `src/check_run.cpp`, `tests/unit/test_checker.cpp`, `docs/rig-spec.md`.

- [ ] **Step 1: Write the failing tests**, in `tests/unit/test_checker.cpp` beside `a_run_doesnt_describe_an_enum_with_an_unknown_member`:
  - `a_run_describes_an_instances_arguments`: four `#run`s, each the first to reach a type declared after it, through `Box(Late)`, `Box(Box(Other))`, `Box(Mode)` and the second argument of `Pair(u8, Kind)`. Each reads a value that needs the type whole: 16, 24, 4 and 9. A fifth, through `Tag(.A)`, reads 7: checking `.A` works out `Level`'s values before the walk, so it only checks the description, and the walk of a constant's type is tested by `Tag(.A)` in the next test. And a `#modify` block given `Box(Last)`, which refuses it unless it reads 32 through `Last`'s field.
  - `a_run_doesnt_describe_an_instance_with_a_broken_argument`: a struct with an unknown field type, an enum with an unknown value, an enum constant's type with one, and a `*Bad` whose `Bad` contains itself, described by a `#run` in a body through an alias (fact 6). Each gives its own mistake alone.
  - One more program in `describing_a_struct_being_laid_out_is_a_circle`: `S`'s count describes `Box(S)`, `1:1: 'S' is defined in terms of itself`.
- [ ] **Step 2: Run each alone.** Expected: the first two crash the test program, and the third fails.
- [ ] **Step 3: Add `reach_arguments`** above `walk_described`'s comment, end the `TYPE_STRUCT` case with `return reach_arguments(r, t);` after the tag, and name it in the comment, where it says what is walked and when it's false:

```cpp
// The arguments of struct t, when it's a generic struct's instance, whose
// description holds an Any of each (lower.cpp's describe_parameters): a
// type's is a *Type_Info that points at the type's own description, a
// constant's is of the constant's type. No field need hold any of them.
// False when a type argument has no type any more (Ast_Alias.aliased): a
// struct in it was found in a circle, or too big, said.
static bool reach_arguments(Reach *r, Type *t) {
    Ast_Instance *inst = t->decl ? t->decl->instance : nullptr;
    if (!inst || inst->structure != t->decl) return true;  // an anonymous member's struct has none
    for (s64 i = 0; i < inst->bindings.count; i++) {
        Ast *bound = inst->bindings[i];
        if (bound->kind == AST_ALIAS) {
            Type *aliased = ((Ast_Alias *)bound)->aliased;
            if (!aliased) return false;
            reach_described(r, aliased);
            reach_described(r, type_pointer_to(r->c->file->type_info_type));
        } else {
            reach_described(r, bound->type);
        }
    }
    return true;
}
```

- [ ] **Step 4: Spec 7.8**, in "A type the code describes": "behind pointers, in views and in procedure types too, and as a generic struct's arguments, since the description holds their sizes and offsets."
- [ ] **Step 5: Run both suites** on both systems. Expected: 2 unit tests more than main, and as many end-to-end tests.
- [ ] **Step 6: Commit** "A #run describes a generic struct's arguments whole".

## Release note

**Fixed**
- Describing a generic struct's instance in a `#run` no longer crashes the compiler, or gives a wrong description, when none of the instance's fields holds its argument.

## Settled

1. **No open choices.**
