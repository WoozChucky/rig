# Large Files in Time That Follows Their Size Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig check` of a file with thousands of operators, instances of one generic, or built types, and of one with thousands of bodies never closed, takes time in proportion to its size, or close to it (issue #416). No message, symbol, executable or editor index changes.

**Architecture:** each kind is a list searched once per declaration or use. Built types and instances are found through a *hash tree*, two links in each type or instance, so nothing is allocated and nothing is freed apart. Operators are compared only with those whose operands are the same, listed through a `Table`, and their symbols are kept in another. A body's `{` is looked up in the count of `}`s the parser already keeps for each token.

**Tech Stack:** C++ (src/base.h, src/base.cpp, src/types.h, src/types.cpp, src/ast.h, src/check_generic.cpp, src/check.h, src/checker.cpp, src/parser.cpp), the unit tests.

**Spec:** docs/rig-spec.md, unchanged. 7.11 (instances), 7.13 (operators) and 10.7 (symbols) describe the behaviour that must stay.

**Prototype:** the whole change, tests included, was built on main at 7bd4465d. It isn't in the repository. Lines of code in src added and removed, comments aside: Task 1 11 and 0, Task 2 18 and 16, Task 3 39 and 18, Task 4 101 and 21, Task 5 7 and 3. The check of this plan against the code found three faults in the prototype's Task 4, marked *corrected* below, and built and compared the corrected one again: Task 4's numbers here are its.

## Global Constraints

- Nothing a user sees changes: the same messages in the same order, the same symbols, executables and index.
- An ordinary program takes no more time or memory.
- No test measures time: the tests hold what the tables must find.
- Each kind is a commit of its own, so that any can be dropped. Tasks 2, 3 and 4 use Task 1's helper, and nothing else of each other. Each of Tasks 2 to 5 was built on Task 1 alone, and its unit tests passed.
- Commit summaries are at most 72 characters; no AI attribution.

## Facts (main at 7bd4465d)

Release builds on Windows, medians of 5 runs of `rig check`, in seconds of processor time, on a machine that had other work: on a quiet one main takes about half to three quarters of what the largest sizes show. `rig check` of an empty `main` takes 0.015 to 0.03.

1. The seven kinds of the issue, all still quadratic:

   | Kind | Sizes | main | prototype |
   |---|---|---|---|
   | an operator on each of n types | 1,000 / 2,000 / 4,000 | 0.34 / 1.34 / 5.8 | 0.03 / 0.03 / 0.06 |
   | n instances of one generic, each on an array type | 5,000 / 10,000 / 20,000 | 0.42 / 1.8 / 8.2 | 0.06 / 0.11 / 0.20 |
   | n bodies never closed, each with another mistake | 5,000 / 10,000 / 20,000 | 0.20 / 0.88 / 8.0 | 0.08 / 0.17 / 0.67 |
   | n bodies with an `if` that lacks its `}` | 5,000 / 10,000 / 20,000 | 0.91 / 6.3 / 22 | 0.08 / 0.14 / 0.23 |
   | n locals of a type in one generic body | 5,000 / 10,000 / 20,000 | 0.08 / 0.19 / 0.61 | left out |
   | n `else`s too many on one line | 1,250 / 2,500 / 5,000 | 0.22 / 0.81 / 4.0 | left out |
   | n aliases of one failed constant | 5,000 / 10,000 / 20,000 | 0.06 / 0.38 / 1.5 | left out |

2. Variants:

   | Kind | Sizes | main | prototype |
   |---|---|---|---|
   | three operators on each type, one `#symmetric` with a `float` | 1,000 / 2,000 / 4,000 | 1.0 / 4.3 / 9.2 | 0.05 / 0.06 / 0.08 |
   | the pairs of few types | 1,000 / 2,000 / 4,000 | 0.25 / 0.97 / 4.1 | 0.03 / 0.03 / 0.05 |
   | a quarter of them duplicated | 1,000 / 2,000 / 4,000 | 0.23 / 0.88 / 3.9 | 0.02 / 0.03 / 0.05 |
   | on instances of n generic structs | 1,000 / 2,000 / 4,000 | 0.64 / 2.6 / 11 | 0.02 / 0.03 / 0.05 |
   | instances by a type and a constant | 5,000 / 10,000 / 20,000 | 0.34 / 1.5 / 6.3 | 0.05 / 0.08 / 0.16 |
   | instances of a module's generic | 5,000 / 10,000 / 20,000 | 0.23 / 1.1 / 4.6 | 0.06 / 0.11 / 0.17 |
   | instances of a generic struct | 5,000 / 10,000 / 20,000 | 0.16 / 0.66 / 2.8 | 0.05 / 0.08 / 0.17 |
   | array types of `int` | 5,000 / 10,000 / 20,000 | 0.13 / 0.42 / 2.4 | 0.03 / 0.05 / 0.08 |
   | callbacks that take one handle first | 5,000 / 10,000 / 20,000 | 0.17 / 1.0 / 4.1 | 0.06 / 0.09 / 0.17 |
   | bodies never closed three blocks deep | 5,000 / 10,000 / 20,000 | 0.22 / 0.80 / 4.4 | 0.05 / 0.13 / 0.44 |

   Operators on pointers, on views and in two modules go as those on n types do.

3. Where main's time goes, from stack samples:

   | Kind | Where |
   |---|---|
   | operators | 96% in `check_operator_duplicates`, which looks up the names of both operators' types for every pair; `generic_operands_alike` for generic ones (71%); `operator_symbol_taken`, a string compare with each earlier operator, is quadratic too |
   | instances of a generic | `find_instance` 37 to 84%, `instance_symbol` 11 to 18%, and `type_array_of` 34% when the types are arrays |
   | procedure types | `proc_type_is` 90%, when all the signatures share the type that anchors them, as a C library's callbacks that take one handle do |
   | bodies never closed | `never_closed` 83%, `reported_at` 12% |
   | an `if` that lacks its `}` in every body | `never_closed` 95% |
   | an `else` too many | 97% in printing: every error prints its line, and here all are on one, so the output itself is quadratic (a file of 57 KB gives 216 MB of errors) |
   | a generic body of thousands of locals | `name_known` 88% |
   | aliases of a failed constant | `holds_own_mistake` 91 to 94% |

4. Realistic sizes. The bindings of raylib in this repository have 618 foreign procedures, 5 array types and no operator. Bindings of a large C library have thousands of procedures and of signatures. A mathematics library with an operator for each pair of its types has hundreds. Program-wide generics (a table's, a list's, a print's) have hundreds of instances in a large program, thousands in generated code.
5. `Ast_Instance.users` is searched too, at each call, so main's time is quadratic in the procedures that call one instance: 0.25 s for 20,000, and 0.11 with the prototype. Calls in a row come from one body, so when a user is there already it's nearly always the last.

## Decisions

- **A hash tree, not a `Table`, for types and instances.** A `Table`'s slots are on the heap and types live in arenas, or for the whole run, so a table per type or generic would have to be found and freed apart. Two links in each thing cost 16 bytes each and nothing else: a type with one array type does one comparison, as today. Nothing walks a tree, so its shape, which follows addresses, shows nowhere; `Ast_Proc.instances` stays the list, in the order made.
- **Two trees per generic procedure,** by bindings and by symbol. Two instances' symbols clash when their names differ only in bytes a symbol drops, and `instance_symbol` tries number after number, so a count alone doesn't do.
- **An instance is added to its tree after it's made.** Making it may make another of the same generic. A binding that later loses its type (`made_again_bindings`) makes its instance match nothing, as on main: `same_bindings` still compares at each step.
- **`users` compares with the last one only.** A repeated user changes nothing `mark_test_only` works out.
- **Operators are listed by a key, then compared as before.** Two declared twice have the same operand types, in some order, so the key is the sum of each type's hash. Two generic ones are alike as written but for their parameters' names, so theirs is the sum of a hash of each type's text, read as `written_alike` reads it: every `$` skipped, one in a string or a comment too, and each name the operator declares hashed as the same one (*corrected*: `[]U(int)` beside `Box($U)` is alike to `[]T(int)` beside `Box($T)`, and `Box($T, "$Box")` to `Box($T, "Box")`). `may_be_declared_twice` and `declared_twice` still decide each pair; the key only leaves out pairs they'd refuse. Each list is in declaration order, so the first of several duplicates is the one named.
- **Two lists of operators, one by name and one by type.** Before the parameters' types are checked, which only a use in a constant's or a global's value meets, an operand's type is told by its name alone, and one that isn't told (`[]S`, `Vec(2)`, `J.Color`) is compared with every other, as on main. This decides whose types are laid out, so it must stay as wide as main's. After that, each is listed by its parameters' own types.
- **Listing by name looks up no name that main doesn't** (*corrected*). A lookup may say a mistake, a name two imports have or a generic struct's own, and said while a use in an instance's body is checked it has that instance's chain, and keeps a `#run` that reaches the body from running. Of the declarations with as many operands, generic or not alike, main compares each with the first, so it looks up all of the others' names, but the first's second operand only beside one whose operand may be its first's, and nothing of one alone. So the first of them is compared with every other, as one whose types aren't told is, and so is any of more than two operands (a mistake). The pairs are compared in the declarations' order, as on main: each declaration beside those before it, the earlier of a pair first, before the next declaration is (*corrected*). That decides what is looked up, and comparing two generic ones works out their structs' parameters' types, which may tell a later one's operand (`K :: J.Color;`). The names a generic declares are read by `generic_parameters` without the checker, which then looks up none of the structs they name.
- **The list by name is made unless every declaration's signature is checked** (`resolve` is `RESOLVE_DONE`; *corrected*). `params_checked` is never set for a generic, so with one generic operator beside them, thousands whose names tell no type were compared pair by pair in every program: 1.1 s for 2,000 (main: 1.3), and 0.05 corrected.
- **An operator's symbol is looked up in a table** of those given, by scope. Only `operator_symbol` gives such symbols, once each.
- **`never_closed` still leaves `reported_at` quadratic** (Limits), which shows from some 20,000 bodies on.
- **`never_closed` searches as before until one search reaches the end of the file.** From then on it reads `closes_to_come`, which counts the `}`s left for every token, once. A file whose bodies are closed never makes that table for it.

## Limits

- **Each use of an operator still goes through every declaration of its token.** n operators each used once take 0.06 s for 1,000, 0.23 for 2,000 and 0.97 for 4,000 (main: 0.23, 0.89 and 3.8), nearly all of it in `might_serve`; 20,000 uses of 300 operators take 0.6 s on both, and 5,000 uses of 30 about 0.04. A quicker way must keep `might_serve` as wide as it is: a first prototype asked a checked parameter's own type there, and a generated program with a broken operand type got a second error, `'+' needs numbers, not 'A'`, that main doesn't give. For the same reason main is quiet about `x + x`, of two `A`s, beside `operator + :: (a: A, b: C)` with `C :: struct { c: C; }`.
- **Operators whose operands' names don't tell their types, with a use in a global's value,** are compared pair by pair as on main: 0.22 s for 1,000 (main: 0.30), 0.05 for 300.
- **Thousands of duplicates of one operator** stay quadratic (2,000 take 0.55 s, and 6.0 on main): each is compared with all, which only a mistake makes.
- **Left out, with what each costs:**

  | Kind | Cost in a realistic file | Why |
  |---|---|---|
  | an `else` too many | none: one line rarely has two | the time is the output's, which has to stay; an editor's check, which prints no line, takes 0.2 s for 2,500 |
  | locals in one generic body | 5,000 locals in one body: about 0.03 s | no body is so long; 10,000 valid ones take 0.05 s |
  | aliases of a failed constant, or many failed constants | 2,000: about 0.01 s; 5,000: 0.04 | some 15 lines, for an index of the messages by line, in code that decides what is withdrawn |
  | `reported_at`, a search of all the messages for each `}` missing | 5,000 bodies never closed: 0.02 s | some 12 lines, and it must follow the messages the parser withdraws |
  | the fields of one struct, each looked up once | 2,500 fields: 0.05 s; 5,000: 0.2 | no struct is so long |
  | a `#modify` block run for each of n bindings | 1,250: 0.04 s; 5,000: 0.34 (main: 0.77) | `Ast_Modify.runs` is searched as the instances were; few generics have such a block |

## Review Focus

- `bindings_link`'s hash reads all that `same_bindings` compares and nothing more: a type by its address, a string by its bytes, any other constant by its value.
- `operands_key` is the same for every pair `declared_twice` accepts: same types in any order, generic ones by any parameter names, behind `*`s, `[]`s and a module's name.
- The list by name says no mistake that main's pairs don't say there, and leaves out none they do.
- `needed`, in `check_operator_duplicates`, is what main has, so the same parameters are checked in the same order. An operator not yet checked must be compared by its name, never by a type it has already.
- `Type`'s initialisers are positional: each has `{}` where `next_array` and `next_proc` are.
- `never_closed` puts `p->next` back.

### Task 1: Hash trees

**Files:** src/base.h, src/base.cpp; tests/unit/test_base.cpp.

- [ ] **Step 1: the test.** `a_hash_tree_finds_what_hangs_off_it`: 1,000 things hung by number are each found again in fewer than 40 steps; a number none has ends at an empty link; 100 things of one hash, all ones, are found each at its place in a row, past the hash's 64 bits; `hash_add` of 1 then 2 isn't that of 2 then 1.
- [ ] **Step 2: the code.** `hash_tree_next(T *(&links)[2], u64 *hash)` returns `&links[*hash >> 63]` and shifts the hash left by one. `hash_add(hash, value)` multiplies `hash ^ value` by the constant `table_first_slot` uses, then xors its high half into its low one. A section in base.h says how a search goes and why a table wouldn't do, and the header comment names it.
- [ ] **Step 3:** `bin/unit-tests a_hash_tree`: 1 passed. **Commit.**

### Task 2: Built types

**Files:** src/types.h, src/types.cpp; tests/unit/test_checker.cpp.

- [ ] **Step 1: the test.** `built_types_are_found_again_among_many`, before `array_count_rules`: 300 array types of `bool` and 300 procedure types anchored in it, each asked for twice, are the same pointer the second time and differ from their neighbour. Six signatures of the same two parts (both parameters; one of each; both results; `#c_call`; variadic; both marks) are six types. It passes on main too: it guards what the tree must tell apart.
- [ ] **Step 2: the code.** `Type.next_array` and `next_proc` become `Type *[2]`. `type_array_of` walks from `&element->arrays` by `hash_add(0, count)`, and puts a new type at the empty link it ends at. `type_proc_of` does so from `&anchor->procs`, its hash the parameters' count, then each part's address; `proc_type_is` still compares, marks included. The three positional initialisers get `{}`.
- [ ] **Step 3:** the test and `bin/unit-tests type` pass. **Commit.**

### Task 3: Instances of a generic

**Files:** src/ast.h, src/check_generic.cpp; tests/unit/test_checker.cpp.

- [ ] **Step 1: the tests.** `an_instance_made_while_making_another_is_found_again`, where an enum's values make two of `f`'s, one for the same bindings, while another is being made, and `main` then finds them. `instances_are_found_again_among_many`, before it: `f :: (x: $T, $N: int, $S: string)`, a generic struct `Ring(T, N)` and `g :: (r: Ring($T, $N))`, each used with 100 sets of bindings, twice: 100 instances each, in the order of the first uses, the 1st, 2nd and 100th with their names and symbols; and two more of `f`, on `*[]int` and `[]*int`, whose symbols clash: the later ends in `$102`. In `a_numbered_symbol_is_checked_again`, the two instances made by hand are added to the tree: `*symbol_link(&generic, made->symbol) = made;`. In tests/unit/test_names.cpp, `a_shadow_finds_the_instances_made`, before `scopes_are_kept`: in a generic never called, the editor's shadow finds the instances of `f` and of `Box` that `main` made.
- [ ] **Step 2: the code.** `Ast_Proc` gets `by_bindings` and `by_symbol`, `Ast_Struct` `by_bindings`, and `Ast_Instance` `next_by_bindings[2]` and `next_by_symbol[2]`. `bindings_link(root, bindings)` replaces `find_instance`: it returns the link that holds the instance, or the empty one. `add_by_bindings`, called by `make_instance` and `make_struct_instance` once the instance is in `instances`, looks for it again. `symbol_link` serves `instance_symbol`. An operator's instance gets another symbol after it's added and is found by neither, which is right: no instance has its first one any more, so another may be given it, as on main, and none is first given one like its new one.
- [ ] **Step 3: `users`,** in `check_instance`: add the user unless it's the last one. The comment in src/ast.h says "once for calls in a row".
- [ ] **Step 4:** `bin/unit-tests instance` and `bin/unit-tests build_` pass. **Commit.**

### Task 4: Operators

**Files:** src/check.h, src/checker.cpp; tests/unit/test_checker.cpp.

- [ ] **Step 1: the tests,** the first two before `operator_names_a_two_argument_instance`, the third before `import_ambiguity_after_an_if`. All pass on main: they guard what the lists must find, and what they mustn't look up.

  `operators_declared_twice_among_many`: an operator `+` on each of 40 structs S0 to S39, then these, with `A :: S3;`, once with `G := 1;` as the first line and once with `G := S7.{1} + S7.{2};`, which compares them before their signatures are checked:

  | Declaration | Expected |
  |---|---|
  | `(a: A, b: S3)` | `'operator+(S3, S3)' is already declared at` S3's |
  | `(a: S4, b: S5) #symmetric`, `(a: S5, b: S4)` | the second `is already served by` the first |
  | `(a: []S1, b: S1)`, `(a: []S2, b: S1)`, `(a: S1, b: []S1) #symmetric` | the third `is #symmetric, so it serves` the first |
  | `(a: Box($T), b: S1)`, `(a: Box($U), b: S1)`, `(a: Box($T), b: S2)` | the second `is already declared at` the first |
  | `(a: Box(int), b: S1)`, `(a: Box(S1), b: S1)`, `(a: Box(int), b: S1)` | the third `is already declared at` the first |
  | `(a: S3, b: S3)`, again | `is already declared at` S3's, the first of the three |
  | `(a: S3)`; `(a: [2]S1, b: Nope)` | their own mistakes only |
  | `(a: Box($V), b: S2)` | `is already declared at` `(a: Box($T), b: S2)` |
  | `(a: Named($T, "$Named"), b: S1)`, `(a: Named($T, "Named"), b: S1)` | the second `is already declared at` the first |
  | `(a: [2 /* $( */]Box($T), b: S1)`, `(a: [2 /* ( */]Box($T), b: S1)` | the second `is already declared at` the first |
  | `(a: S6, b: S8)`, `(a: S8, b: S6)`, `(a: S8, b: S6)` | the third `is already declared at` the second: a list is walked past its first |
  | `(a: S8, b: S6) { }`, with no result | its own mistake only |

  `operator_symbols_are_told_apart_among_many`: `+` on `(*[]int, S)`, `([]*int, S)`, `(Box($T), S)`, `([][]int, S)` and `(***int, S)`, `-` on `(*[]int, S)`, and uses that make two instances whose symbols clash: `operator$add$$$$int$S`, then `$2` and `$3`, and so for the instances.

  `operators_compared_early_look_up_no_more` (*corrected*: the prototype fails it): modules m and n both have `X` and a generic struct `Box`, and the program imports both. `G :: #run f(1);`, with `f :: (x: $T) -> int { a: A; b := a - a; return 1; }`, compares these `-` early; the one message, "is both", has f's chain (`Diagnostic.context`) or none. `check_scoped` doesn't give the chain, so the test loads and checks the program itself.

  | Declarations | The message's chain |
  |---|---|
  | `(a: C, b: X)`, `(a: A, b: A)` | none |
  | `(a: A, b: A)`, `(a: C, b: X)` | f's |
  | `(a: A, b: A)`, `(a: Box($T))` | none |
  | `(a: Vec($T))`, `(a: Box($T))`, `(a: A, b: A)` | f's |
  | `(a: Vec($T), b: A)`, `(a: C, b: X)`, `(a: A, b: A)` | none |
  | `(a: A, b: A)`, `(a: C, b: X, c: A)` | none; the three operands are a second message |
  | `(a: C, b: X)`, `(a: A, b: A)`, `(a: [2]A, b: A)` | none |
  | `(a: A, b: A)`, `(a: X)` | none |

  And after `(a: A, b: A)` and `(a: Box($T), b: A)`, `(a: []T(int), b: Box($T))` and `(a: []U(int), b: Box($U))` are said there, `'T' isn't generic` and `'U' isn't generic`, before `G`'s `#run`, which then doesn't run: the key leaves out a name the operator declares. And with `J :: #import "m";` and m's `Y`, `(a: J.Y, b: A)`, after `(a: A, b: A)` and `(a: Y, b: A)`, `is already declared at` the second: one not told is compared with those before it too. And with `g :: (x: [#run f(1)]int) { }` between `(a: A, b: A)` and two of `(a: B, b: B)`, the second of those `is already declared at` the first: some are checked by then, not all. And with `K :: J.Color;` and `Gen :: struct (T: Type, N: K)`, `(a: K, b: S)`, `(a: Gen($T, $N), b: A)`, `(a: Gen($T, $N), b: D)`, `(a: D, b: S)` and `(a: A, b: A)`, where S's size reads the constant whose value uses `-`, are no mistake: the generic ones are compared before `(a: D, b: S)`.
- [ ] **Step 2: the lists.** `operands_key(c, proc, checked, &key)`, `struct Same_Operands { key, first, last, next }` and `list_same_operands(c, declared, checked, &lists, &untold)`, which gives each declaration the index of its list's first and of the next in it. `check_operator_duplicates` returns at once with fewer than two declarations. If any declaration's `resolve` isn't `RESOLVE_DONE`, it lists them by name, then compares each in turn with those before it in its list and those untold, or, untold itself, with all before it, the earlier of a pair first; the first of as many operands, generic or not alike, and any of more than two, is untold there, its names not looked up. `generic_operands_key(c, generic)`, in src/check_generic.cpp beside `written_alike`, gives a generic's key; it asks `generic_parameters` for the names declared with a null checker, which looks up no struct. Then it lists them by type, and the two passes that follow go over `for (j = lists[i].first; j < i; j = lists[j].next)`.
- [ ] **Step 3: the symbols.** `Checker.operator_symbols`, a `Table<bool>` freed with the operators, replaces `operator_symbol_taken`. Its key is the scope's number, a space and the symbol; the symbol returned is the rest of the key.
- [ ] **Step 4:** `bin/unit-tests operator` passes: 41 tests. **Commit.**

### Task 5: Bodies never closed

**Files:** src/parser.cpp; tests/unit/test_parser.cpp.

- [ ] **Step 1: the test.** `a_body_after_one_never_closed_reads_the_same`, before `recovery_keeps_the_globals_after_a_body_never_closed`: five bodies (three closed, one of them with a `"}"` in a string and one with a line left of its `if`'s statements; an `if` that lacks its `}`; a nested one) give the errors they give alone after one body never closed, and after two. It passes on main.
- [ ] **Step 2: the code.** In `never_closed`, the loop runs only while `!p->closes`. After it, `closes_to_come(p) > 0`, asked with `p->next` at the token after the `{`, says whether it's closed; `p->next` is put back.
- [ ] **Step 3:** `bin/unit-tests never_closed` passes.
- [ ] **Step 4: both suites,** debug and release on Windows, debug on Linux: 0 failed. No file under tests changes but the four unit test files. The prototype: 2,304 unit tests and 3,942 of run-tests on Windows, in debug and in release, and 2,288 and 3,913 on Linux; the third test of Task 4 and the shadow's of Task 3 each make the counts of unit tests one more, and #454 and #453, merged since, add their own.
- [ ] **Step 5: compare with main** (see below), then **commit.**

## What the comparison gave (release builds, prototype and main both at 7bd4465d)

| Input | Result |
|---|---|
| 5,000 generated programs of operators: plain, generic, `#symmetric`, duplicated, on aliases, views, instances and a module's types, over up to 3 files and a module, some used in a global's value or a `#run`; 2,396 valid | the same output of `rig check`, and of `rig lsp-check` trusted and not |
| 1,000 more of operators, with the corrected Task 4 | the same |
| 2,500 of operators used early, in a `#run`, a global's value or an `#if`'s condition, over names of two imports and generic structs with mistakes; `rig check` and trusted `rig lsp-check` | the same with the corrected Task 4; the prototype differs in 20 |
| 2,000 of instances of generics, their names clashing, some refused; 1,191 valid | the same |
| 2,000 of broken bodies | the same |
| 600 of the first two, built: 321 executables | identical but for the link's time and the GUID; each runs and ends with 0 |
| 1,050 of the 1,052 tracked `.rig` files, all but the two that loop on purpose | the same output, `rig check` and untrusted `rig lsp-check` |
| the 313 executables of tests/run and examples | identical but for the time and the GUID, except `union_run`, which keeps an address of the compile and differs between two builds of main too |
| ordinary files, `rig check` and `rig lsp-check`, medians of 60 | medians within 0.8 ms of main's 17 to 50, mostly 0.1 above; the shortest times above and below main's; no more memory than 0.01 MB |

Twelve wrong versions of the change (a list by the wrong key, a list with a link lost, the operators not told left out, a string hashed by its address, an instance added to no tree, a mark not compared, the count read a token early) each fail at least one unit test.

## Release note

- **Changed:** large files are checked faster: thousands of operators, of instances of one generic, or of array and procedure types take time in proportion to their number, no longer to its square, and files with thousands of missing `}`s are checked much faster.

## Settled

- **#416 is closed when this is merged.** What is left out is in the Limits, with what it costs in a realistic file. A real file that shows one of them gets an issue of its own.
- **All five tasks are done,** a commit each, so that any can be taken back.
