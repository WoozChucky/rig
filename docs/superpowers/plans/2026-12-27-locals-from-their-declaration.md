# A Debugger Shows a Local Only from Its Declaration On

**Goal:** stopped before a local's declaration, or at it, a debugger doesn't list the local; from the declaration's end on it does, with its value (issue #133). In gdb, cdb and lldb.

## Why

A debugger shows a lexical block's variables over the whole block, and today only a local that hides a name starts a block. So at `p := malloc(64);`, a procedure's first line, cdb lists `p`, `x`, `y` and `z`, each with what the stack happened to hold (`y = 0n2291490170848`).

The design below was measured against e1ef15ca: the programs of tests/run and tests/debug, with a breakpoint on every line, and programs made at random, of nested blocks, loops, defers, hiding names and ways out: 117 (counted in the table) and 306 more, with `continue`s, constants in loops and several statements on a `while` line.

| | Windows (cdb) | Linux (gdb) |
|---|---|---|
| `.text` that differs, debug and `--optimize` | 0 | 0 |
| Local listed at a stop, over all stops, that main lists and this doesn't | 67,554 | 101,479 |
| Of those, in scope at the stop | 0 | 0 |
| Local listed at its own declaration's line or before it, deferred lines apart: main, now | not counted | 74,451, 150 |
| Stops, repository's programs: main, now | 9,114, 9,115 | 11,447, 11,454 |
| Lines newly refused, or with fewer places | 0 | 0 |

The 150 are all on lines that hold more than the declaration, the exception below. Deferred lines are left out because a local declared after the `defer` is rightly listed there, at a way out past it. In the 306, cdb newly refuses 13 lines, each with a local that hides a shown name and more code after it ("A line is never in two scopes" below), and takes many more that main refuses. Counting every stop in gdb, over all the programs, there are 280,375 on main and 283,711 now: none is missing, and the new ones are at `while` lines (issue #467's) and deferred lines. Optimised, the stops and the values shown are main's.

The debug information grows by 3% (tests) and 4.6% (bench) in a .pdb, and by 11.5% and 12.1% in DWARF, of which 2.6 points are the blocks `mark_scopes` keeps; with `--optimize` by nothing. Compile time grows by about 1%, which is within the noise.

## Decisions

- **Every local's declaration starts a scope at its end**, after all its code: the initializer and the store (today a hiding local's store is inside its scope). It lasts to the block's end. A declaration of several names starts one for all. With no initializer the scope starts after the zeroing; with `---`, which has no code, at the next statement. A returned local kept in the caller's memory is declared like any other. (Rig has no `using` local: `using` is for a parameter or a field.)
- **Constants stay over their block**, but one that hides a name, as today. A constant is never garbage, needs no code, and in a scope started late it could be in one with no code and never be shown.
- **Not moved:** a loop's `it` and `it_index` (set at the loop's own line, in the loop's scope), a tagged union switch's `it`, a `push_context`'s `context`, parameters and `result$`. The compiler's own hidden slots aren't described at all.
- **Nothing special for a declaration with no code after it**, last in its block or before code that can't go on: its scope has no code and LLVM drops it. There's no line left to stop at. Statements after a `return` aren't lowered, as today.
- **A run of declarations doesn't share a scope.** Each has code, so sharing would show the second too early; the ones without (`---`) give nested scopes of equal range, which cost a few bytes.
- **A line is never in two scopes.** cdb refuses a breakpoint on a line whose code is in two scopes. So a local with more code after it on its line (`print(y); x := 10; print(x);`), up to the block's `}`, is declared before the line's code, unless it hides a name a debugger shows: its scope starts before the line's first statement (`lower_statements`), not in the scope the lines before are in. No stop tells the difference: a line is a debugger's step. One that does hide such a name has its line in two scopes, so cdb refuses a breakpoint on `n := 66; print(n);` where `n` hides a parameter, which it takes on main: main's local starts its scope before its store. That's the price of not showing it before it has its value.
- **A copy of deferred code is in its way out's scope**, not in the scope the `defer` was reached in; but outside each scope that hides a name the deferred code may read. Otherwise `p := f(); defer free(p); x := g(); if x == 0 { return; } y := ...` puts `x`'s scope in pieces, and CodeView, which describes no block in pieces, shows `x` and `y` in `p`'s, `<value unavailable>`; and `x` is lost at the deferred line, where main shows it. With it, only a scope that hides a name can be in pieces, so cdb shows better than main what a `return` leaves.
- **What a scope hides** (`Ir_Hides`) is one of three: nothing; a name a debugger shows (a global, a parameter, a local, a constant, a procedure); or one it shows nothing by, though the code reads it: a `using` parameter's field, an instance's `$N`, a constant naming a procedure. For the last two a copy of deferred code is outside the scope. Only a name a debugger shows changes the declaration's own scope: it's what a constant starts one for, and what keeps a local from being declared before its line, so for the rest breakpoints and constants stay as on main. A constant that hides an unshown name is over its whole block, so that block is one the copies are outside of. A type's or a generic procedure's name doesn't count: it stands for no value.
- **A loop's or a block's scope that declares nothing itself declares a type for gdb** (`mark_scopes`, llvm_backend.cpp). gdb keeps one place of a line per lexical block, and neither LLVM's DWARF writer nor gdb keeps a block that declares nothing, which a loop's or a deferred block's scope is once its locals are in scopes of their own. Then a breakpoint on a `while` line stops at the entry only, and one in `defer { a(); t := f(); g(t); }` with two `return`s in one block at the first copy only (main: at each test, and at both). So each loop's scope, and each scope with a declaration's directly inside it, declares `block$`, a `DW_TAG_typedef` of nothing (`void`), when it declares no variable or constant. No debugger lists a type among a frame's variables, and `$` is in no Rig name. `LLVMDIBuilderCreateTypedef` with the lexical block as its scope puts it in the subprogram's `retainedNodes`, which is what makes LLVM keep the block; a `DILabel` doesn't. Not for CodeView, as cdb keeps every place of a line, nor optimised, as a local is in its block's scope there. It also makes gdb stop at the tests of a loop whose body declares nothing, which it doesn't on main (issue #467).
- **A `while`'s test and the jump back to it are in the loop's scope**, as on main, so at its line a debugger shows no local of the body, and the names its condition reads. (Main lists the body's locals there, which are in the loop's scope: before the first iteration with what the stack held, then with the last one's values.)
- **At most 1000 declarations' scopes inside one another.** LLVM recurses over them and walks up from each instruction. A later declaration goes in the scope that's current, so it's shown from the 1000th on.
- **Optimised, a local that hides no name a debugger shows stays in its block's scope** (llvm_backend.cpp folds the scope into its parent). LLVM records where such a local has a value, so none is shown before it does, and it drops the records outside the variable's scope: without this, a value main shows is `<value unavailable>` at 353 places on Windows and 83 on Linux. And a copy of deferred code is, optimised, in the scope its `defer` was reached in, as on main (`Ir_Scope.reached`): the way out's block would have every local declared in it, one that hides a name the copy reads too.
- **`hides_a_name` stays**, in `name_hides`: for constants, for the copies of deferred code and for a declaration with more on its line.

## Limits

20,000 locals in one block, a release `rig`, the whole build. No crash and no more memory with the bound; the debuggers read 20,000 nested blocks (cdb) and 5,000 (gdb).

| | main | no bound | bound 1000 |
|---|---|---|---|
| Windows, `xN := N;` | 0.6 s | 6.7 s | 0.9 s |
| Windows, `xN := f(N);` | 1.4 s | 10.2 s | 2.9 s |
| Linux, `xN := N;` | 0.4 s | stack overflow in LLVM | 1.0 s |
| Linux, `xN := f(N);` | 1.4 s | not measured | 2.5 s |

5,000 locals cost 0.1 s more, 1,000 about 0.02 s. With 4,000 locals, each followed by an `if` whose block declares another `y`, the build takes 0.5 s on Linux (main 0.2 s): `in_scope` goes on from where its last search ended, or it would take 27 s. It never has to start again from the current scope: names are searched last to first, so while none is visible the scopes only go outwards. Starting again made 4,000 blocks that each declare `y`, 990 locals and 4,000 more blocks take 36 s; it takes 0.6 s (main 0.3 s). The bound counts hiding declarations too: on main 20,000 locals that each hide a global overflow the stack on Linux and take 6 s on Windows, and with it under 1 s on both.

Debuggers' limits stay. A block that hides a name, left through deferred code, is still in pieces on Windows (defer_return.rig pins it). LLVM writes the blocks inside such a one before the copy's, and cdb stops looking for a stop's blocks at the first that starts after it: so when a local whose block has no code but what follows the copy, one no code uses, is declared last, cdb lists no local of the deferred block in that copy (one of the 306 programs above). And where a local in pieces hides another, cdb lists both in the block around it, as on main, but the `<value unavailable>` one can now come first: the innermost block's are.

## Files

- src/ir.h: `Ir_Hides`; `Ir_Scope` gets `hides`, `of_loop`, `of_declaration`, `reached`, `declarations`; "Scopes" and "Constants" say the new rules.
- src/lower.cpp: `start_scope`, `declares_at_line`, `line_declares`, `name_hides` and the names it looks in (`Lowering.unshown`), `mark_constants`, `scope_of_copy`, `new_for_scope`; their callers: the declarations, `lower_deferred`, `lower_defers`, `lower_loop_body`, both `for`s, `lower_statements`, `lower_block`, `lower_body`.
- src/llvm_backend.cpp: `begin_procedure_debug_info` folds the scopes of locals that hide no shown name when optimising, and puts a copy in the scope its `defer` was reached in; `mark_scopes`.
- tests/debug, tests/unit/test_ir.cpp, tests/unit/test_llvm.cpp; the header of tests/runner.cpp; CONTRIBUTING.md's debugging paragraph; docs/rig-spec.md 6.12 and 10.7.

About 400 lines added in src, more than half of them comments.

## The task

- [ ] **Test first, declarations** (tests/debug/declarations.rig with .cdb, .gdb, .lldb and a .expect each). `half` has `p := malloc(8); defer free(p); x := n / 2; if x == 0 { return -1; } y := x * 10; return y;`; `main` has a declaration of two names, `zero: int;`, a `while` with a local and another right after it. Expect: at `half`'s first line no local; at `y`'s own line `x` and `p`, no `y`; at the next line `y` with its value; at the `defer`'s line `x` and `p` at the first return, and `y` too at the second; in gdb a stop at the second `while` at each test. To ask for a name that must not be there: gdb `info locals ^y$` (`No matching locals.`), cdb `?? y` (`Couldn't resolve error at 'y'`), lldb `expression -- y` (`use of undeclared identifier 'y'`). On main it fails at the first of them.
- [ ] **Test first, defer_places** (same files): a deferred block of four lines with `t := id(p);` and `u := t * 2;`, three returns, two of them in one block. gdb stops at each copy's lines, 15 and 16, three times; `t` and `u` aren't listed before their declarations and are after. On main only that part fails.
- [ ] **Test first, hidden_names** (same files): a `while` whose body hides the name its condition reads, after a local that doesn't; a deferred line reading a `using` parameter's field its block's local hides; a declaration in the middle of a line; a `#c_call` procedure that starts with a `while`. gdb stops once an iteration at both loops and lists the outer `x`, and no local of the body, at the first; the field's hiding `x` isn't listed at the deferred line (in cdb `<value unavailable>`); the line's local isn't at the line before.
- [ ] **Test first, line_places** (same files): a breakpoint on each `while` line of a procedure with four loops, one after a statement on its line, one that goes back by a `continue`, one whose body declares nothing (#467), one whose body has a constant; on an `else` line with a declaration; and on a deferred line whose block's local hides the body's. gdb stops at each test and at each copy. On main it fails at the loop that declares nothing. The .lldb files, this one's and those of declarations and hidden_names, expect one stop more on the way into a loop than gdb on x64 makes: on arm64 the jump into a loop always has code of its own.
- [ ] **Unit tests** (test_ir.cpp): `a_declaration_starts_a_scope_at_its_end` (now `a_declaration_that_hides_a_name_starts_a_scope`), `a_declaration_with_more_on_its_line_is_declared_before_it`, `declarations_scopes_nest_to_a_limit` (1005 locals, 1000 scopes), `deferred_code_is_in_the_scope_of_its_way_out`, `a_while_goes_back_in_its_own_scope`, `a_line_with_a_declaration_and_code_after_it_is_in_its_scope`, `deferred_code_is_outside_the_scopes_that_hide_what_it_may_read`, `a_constant_that_hides_a_name_not_shown_stays_in_its_blocks_scope`, `deferred_code_is_outside_the_scopes_of_a_loop_a_case_and_a_push`, `a_name_that_hides_one_past_the_limit_keeps_deferred_code_outside`, `a_constant_naming_a_procedure_is_visible_in_its_block_only`, `a_using_field_of_its_own_type_is_looked_in_once`; in test_llvm.cpp `llvm_optimised_locals_are_their_blocks`, `llvm_blocks_that_declare_nothing_are_kept_for_gdb`. About 35 tests that write scope numbers out get new ones; no instruction changes in any.
- [ ] **Lowering:** the scope at the declaration's end; then the same-line rule; the deferred copies' scope; the bound. Run `bin/run-tests --only tests/debug` after each: until the backend marks scopes, declarations.gdb (the `while`), defer_places.gdb and line_places.gdb fail.
- [ ] **Backend:** the fold when optimising, and a copy's scope then (`llvm_optimised_locals_are_their_blocks`); the type that keeps a loop's and a block's scope (`llvm_blocks_that_declare_nothing_are_kept_for_gdb`).
- [ ] **Existing debugger expectations.** gdb and cdb list the innermost block first, so locals come last declared first: enums, generic_structs, implicit_context, loaded, modify, procedure_constant, procedure_values, resizable_array, shadowing, tagged_unions, unions and variables change order only (constants.lldb.expect too: lldb lists the outer block first, and the constants are in it). c_by_value.cdb.expect loses `t`, listed at its own declaration.
  - aggregates: its scripts pass `&x`, `&y`, `&z` to calls before they're declared. `words();` moves to the end of `main`, and the calls after it.
  - returned_variable: gdb and lldb `finish` instead of `up`, since `q` isn't declared until `make` returns.
  - defer_return: the two hiding constants move before `y := 5;`, so it goes on pinning a block in pieces.
- [ ] **Docs:** the text below, 6.12's sentence, CONTRIBUTING.md and the runner's header.
- [ ] Both suites on Windows and Linux; macOS on CI, where the .lldb expectations run for the first time (they are written by reasoning, from the same DWARF blocks gdb reads).

## The specification, 10.7

**Lexical blocks**, in place of "and one inside its block for each declaration of a local or a constant that hides a name ... below)":

> and one inside its block for each declaration of a local, of one name or several, from the declaration's end to the end of the block, as rustc starts one at every `let` (**Variables** below), and for each of a constant that hides a name a debugger shows (a global, a parameter, a local, a constant, a procedure), but one after code that can't go on in its block, as after a `return`, `break` or `continue`, or after a block or an `if` that always ends in one (**Constants** below). So a loop's block, or one that holds a block a declaration starts, may declare nothing itself, and LLVM's DWARF writer leaves such a block out, but gdb needs it: it keeps one place of a line per lexical block, so a breakpoint on a `while` line stops at the loop's tests, not only on the way in, because the loop is one. So in an unoptimised program's DWARF each of these that declares no variable or constant declares a type, `block$`, a name for `void` that no Rig name can be and that no debugger lists among the variables.

and in place of "is a block of its own, at the deferred statement, inside the block where the `defer` was reached ... (below)":

> is a block of its own, at the deferred statement, so what each copy declares is a variable of its own. It is inside the block of the way out it runs at, so a debugger shows there the locals it shows at the way out, but outside a block that hides a name the deferred code may read, so a name a debugger shows inside the copy is the one the deferred code reads: a name a debugger shows, or one it shows nothing by, a `using` parameter's field (section 3.21), a generic's `$N` (section 7.11) or a constant naming a procedure; on Windows a block it is outside of can lose its variables (below).

**Variables**, in place of "A local is in the lexical block that declares it ... the outer one again.":

> A local is in the lexical block its declaration starts, since a debugger shows a block's variables over the whole block, but a local is visible only from its declaration's end (section 4.7), and before it its memory holds whatever was there: so stopped before `y := x * 2;`, or at it, a debugger doesn't list `y`, and after it does, with its value (zero, for a declaration without one; for `---`, whatever the memory holds, from the statement after it on, as it has no code of its own). All of the declaration's code, its initializer and the store, is in the block around: so at `g := g + 1;` a debugger shows the variable `g` it hides, after it the new one, and on leaving its block the outer one again. A debugger lists the innermost block's variables first, so the last declared first. A few locals are shown from earlier on. One with more code after it on its line (`print(y); x := 10; print(x);`), a debugger's smallest step, is shown from the line's start, unless it hides a name a debugger shows: a line in two blocks is in two pieces to cdb, which refuses a breakpoint on it, as it does on `n := 66; print(n);` where `n` hides a parameter. At most 1000 blocks that declarations start are inside one another: what a block declares after them is shown from the last one's declaration on, so the compiler's work stays bounded. And a loop's `it` and `it_index` are in the loop's block, a switch's `it` in its case's. An optimised program's locals (`rig build --optimize`) are in the block of the source that declares them, but one that hides a name a debugger shows: there a debugger knows where a local has a value from what the optimiser records of each, and shows it as `<optimized out>` or `<value unavailable>` elsewhere, and LLVM keeps no such record outside the local's own block. So there a copy of a deferred statement is in the block its `defer` is in, not in its way out's.

**Constants**, in place of the two sentences from "A body's constant that hides nothing":

> A body's constant that hides no name a debugger shows is in the lexical block of the source that declares it, not in one a declaration started inside it: it has its value from the start and needs no code where it is declared, and a debugger shows it wherever its block has code. One that hides a name a debugger shows is in the block its declaration starts, as a local is,

**A line of deferred code**, in place of "gdb keeps one place ... inside it.":

> gdb keeps one place of a line per lexical block, and knows only those that declare a variable or a constant, or directly hold a block a declaration starts, and the loops' (**Lexical blocks** above): so the copies whose ways out are in one such block, as two `return`s with no local declared between them are, are one place, the first of them in the code, where a breakpoint stops only when that copy runs, unless the line is in a block of the deferred code that is one. With two such `return`s, both statements of `defer { t := f(); g(t); }` have a place per copy, but the `if` line of `defer if c { t := f(); g(t); }` one, since `t` is in a block inside it.

**A `return`, `break` or `continue`**, in place of the paragraph's first sentence; its example declares `LIMIT` and `LABEL` before `y := 5;`, and its last sentence becomes the second below:

> A copy of a deferred statement is inside the blocks its `return`, `break` or `continue` leaves, so their code is in one piece, but for a block that hides a name the deferred code may read (**Lexical blocks** above), a local's, a constant's, or a loop's inside another loop, whose `it` it hides: a copy at a way out of it is outside it and every block inside it, among their code, so each of them that declares a variable has its code in pieces.

> With no constant in the block, `y` is shown only from its declaration on, and in the copy its `return` runs too, on both systems. A procedure's `defer free(p);` with a `return` in a loop inside a loop does it to the inner loop's iterators.

6.12's sentence ends: "and in gdb stops at one of the copies whose ways out are in one block, unless the line is in a block of the deferred code that declares a variable, or in a loop of it (section 10.7)."

## Release note

**A debugger shows a local from its declaration on** (#133). Before it, gdb, cdb, lldb, Visual Studio and VS Code listed it with whatever its memory held. They now list the last declared first. On Windows a local is also shown, and its neighbours no longer as `<value unavailable>`, when a `return` leaves its block through a `defer`. gdb also stops at a `while` line at each test when the body declares nothing (#467).
