# A top-level #if's condition finds a branch's name in an index (issue #412) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deciding the top-level `#if`s of a file takes time in proportion to their number, whatever names their conditions miss. No output changes.

**Architecture:** When a condition uses a name the decider doesn't know, `check_in_a_branch` asks whether a top-level `#if` declares it. It walks every branch of every `#if` read, each time. Instead, the decider keeps an index of the names those branches declare, made at the first miss and extended at each later one with what the tree gained since.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), unit tests (`tests/unit/test_load.cpp`).

**Spec:** none changes (4.9 has the rule).

## Global Constraints

- Every message is byte for byte what main gives.
- A program whose conditions miss no name makes no index.

## Facts (main at 3c69a66d)

1. **The cause.** `check_in_a_branch` (`src/checker.cpp`) goes through the procedures, globals and loads that joined the top level since the decider's base, then copies all of `file->ifs` into a worklist and walks every branch, comparing names. Its callers ask it for each name found nowhere.
2. **It isn't about a missing file.** Any unknown name does it, and so does a name another `#if` declares.
3. **Which declaration is found matters only among the joined ones**, since the message says how that one came (`reached_through`): the first procedure a use there would see, then the first global, then the first load. Among those written in a branch, only whether there is one matters.
4. **The lists only grow** while there is a decider: `ast_add_declaration` and the reading of files append to them. They are sorted at the end of `walk_in_load_order`, when the decider makes no more decisions. A branch's own statements never change.

`rig check`, release builds on Windows, seconds for 5,000 / 10,000 / 20,000 `#if`s, one run each, the same output from both:

| Conditions | main | prototype |
|---|---|---|
| `A`, unknown, after a missing `#load` | 0.35 / 1.26 / 6.07 | 0.09 / 0.05 / 0.07 |
| `A`, unknown | 0.35 / 1.29 / 5.80 | 0.03 / 0.04 / 0.06 |
| `A0`, `A1`, ..., unknown | 0.35 / 1.24 / 5.36 | 0.03 / 0.04 / 0.05 |
| `B0`, `B1`, ..., each declared in an `#if` not taken | 0.26 / 0.94 / 3.95 | 0.04 / 0.06 / 0.09 |
| `B0`, `B1`, ..., each declared in a taken `#if` | 0.24 / 0.62 / 1.90 | 0.17 / 0.18 / 0.09 |
| `A0`, `A1`, ..., each `#if` nested in a taken one | 0.53 / 3.56 / 16.03 | 0.03 / 0.05 / 0.07 |
| `A`, a constant outside every `#if` | 0.04 / 0.05 / 0.07 | 0.03 / 0.04 / 0.06 |

A release build of the prototype on Windows passes `run-tests --only tests/errors` and the unit tests, except five that load a DLL and fail in a copy of main in the same long folder too.

## Decisions

1. **An index extended at each miss**, not one made once: a taken branch may load files with more `#if`s.
2. **Each name keeps every declaration of it**, in order, since the first may be one the use can't see (`seen_from`).
3. **No test measures time.** The suites' machines differ too much. The PR gives the times.

## Review Focus

1. A name whose first declaration can't be seen from the use, with a later one that can.
2. Declarations that join, and `#if`s that are read, after the index was first made.
3. The order of the joined ones: a procedure before a global, whichever came first.
4. The keys and declarations point into the tree, which outlives the decider.
5. `free_checker_fields` frees the index. A pointer from `table_get` isn't kept across a `table_put`.

---

### Task 1: Look a branch's name up in an index

**Files:**
- Modify: `src/check.h` (`Checker`), `src/checker.cpp` (`check_in_a_branch`, `branch_declares`, `check_decider_new`, `free_checker_fields`)
- Test: `tests/unit/test_load.cpp`; `tests/unit/test_checker.cpp` (a comment only)

**Interfaces:**
- Produces, in `src/check.h`: `struct Branch_Names`, with a `Table` from a name to its first and last declaration for each of four places (procedures, globals and loads that joined, and those written in a branch), the declarations in one array with the index of the next, and how many of `file->procs`, `globals`, `loads` and `ifs` it covers; `Branch_Names Checker.branch_names`.
- Removes: `Checker.base_procs`, `base_globals` and `base_loads`, whose values the counts start from. `base_files` stays.
- `check_in_a_branch(Checker *c, String name, Position at)` keeps its signature, message and result.

- [ ] **Step 1: Write the tests**, after `if_condition_cant_see_a_name_in_an_if_of_a_file_a_branch_reads`, in its style (`load_test_directory`, `write_source`, `load_text`):
  - `if_condition_sees_what_joined_since_the_last_unknown_name`. `w.rig` is `LATE :: true;` and, on line 2, `#if false { LATER :: 1; }`. Main is `#if X { }`, `#if true { OWN :: true; #load "w.rig"; }`, `#if OWN { }`, `#if LATE { }`, `#if LATER { }`, a line each. Messages: `1:5: unknown identifier 'X'`; `3:5: 'OWN' is declared in a top-level #if, ...`; `4:5: 'LATE' is loaded by a #load in a top-level #if, ...`; `5:5: 'LATER' is declared in a top-level #if, ...`, each ending `so it can't decide another top-level #if`.
  - `if_condition_name_declared_twice_in_branches`. With `h1.rig` = `#scope_file` and `#if true { H :: 1; }`, and `h2.rig` = `#if false { H :: 1; }`, main's `#if H > 0 { }` after loading both is `3:5: 'H' is declared in a top-level #if, ...`; after loading only `h1.rig` it is `2:5: unknown identifier 'H'`. With a module `m` whose `module.rig` is `N :: 1;`, and `p.rig` = `N :: () {}`, main's `#if true { #import "m"; #load "p.rig"; }` and then `#if N { }` give `2:5: 'N' is loaded by a #load in a top-level #if, ...`: the procedure's, though the constant joined first.

- [ ] **Step 2: Run them on main's code.** They pass: they pin what must not change. In a scratch copy, once step 3 is done, put each of three mistakes in its code, one at a time, and check that a test fails: the index not extended after the first miss (the first test), the look stopped at a name's first declaration, and the globals looked through before the procedures (both the second).

- [ ] **Step 3: Implement.** The nested `#if`s go through a worklist and an `else #if` chain along a loop, as today: a chain of generated arms may be long. `branch_declares` goes, and the comment in `tests/unit/test_checker.cpp` that names it (`the_decider_and_the_checker_share_an_enum`) names `check_in_a_branch` instead. The comments of `check_in_a_branch` in both files, and the one in `src/driver.cpp` that says how it walks the branches (`branch_declares_library`), say what is true after the change.

- [ ] **Step 4: Run** `bin/unit-tests if_condition`, `bin/unit-tests decid`, `bin/unit-tests foreign_library` and `bin/run-tests --only tests/errors`. Expected: all pass.

- [ ] **Step 5: Compare with main.** `rig check` and the untrusted `rig lsp-check` give the same bytes as a main build for every tracked `.rig` file (less `tests/lsp/session/cancel` and `hang`), and for each of the table's shapes.

- [ ] **Step 6: Time it** on the table's shapes with 5,000, 10,000 and 20,000 `#if`s: twice the `#if`s take about twice the time.

- [ ] **Step 7: Run both suites** on Windows and Linux, then commit: "Look a branch's name up in an index (#412)".

## Limits

- A name declared very many times where the condition can't see it is still looked at each time.
- The other lookups that are quadratic are #416's.
