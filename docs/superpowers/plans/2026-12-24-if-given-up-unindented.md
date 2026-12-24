# An unindented top-level #if with a broken header (issue #356) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A top-level `#if` given up for a syntax error in its header gives one error, the header's, whether or not its branches are indented. Its branches and `else` parts are skipped to its last `}`. When a `}` of it is missing, the declarations after it are still read, as on main.

**Architecture:** Parser only (`src/parser.cpp`), two conditions and no new function. `skip_to_next_declaration`, skipping after a failed top-level `#if`, passes over a column-1 declaration inside braces as long as the `}`s still to come close those braces and the branches around the `#if`. The count is `closes_to_come`, which #365 and #355 added. And `header_brace` finds a top-level `#if`'s `{` when it begins the next line.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (`:5474`). 4.9 stays as it is.

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- No new message. One mistake gives one message.
- Valid programs are untouched, their `rig lsp-check` index included.
- A broken `#if` whose `}` is missing keeps the messages it has on main, and the declarations after it are read.
- Nothing takes time that grows with the square of the file.
- #377 to #379, #381 to #384, #389, #391, #403, #404, #408, #409, #411 and #412 are not fixed here.
- `OS` is `.WINDOWS`, `.LINUX` or `.MACOS`: no test's expected output may depend on which.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`).
- Commit with the repository's configured identity, no AI attribution trailers. The PR gets the `bug` and `compiler` labels, and closes #356.

## Facts (main at e694ebf3)

`src/parser.cpp` is the same at f94a59a9.

1. **The cause.** `skip_to_next_declaration` (`:5788`) counts braces from the `#if` on, but its loop returns at a column-1 `#if` or a declaration only the top level has whatever that count is (`if_in_column_1(p) || starts_declaration(p)`, `:5820`). That is right for a body whose `}` was forgotten. In a broken `#if`'s branch, the declaration is the branch's. It is read as the top level's, and the branch's `}` is then a stray one: `expected identifier, found '}'`.
2. **Where it resumes.** `starts_declaration` (`:1237`) holds for a procedure, a struct, a union, an enum, a library, an operator, `#run {` and a `#scope_` directive; `if_in_column_1` (`:5711`) for an `#if`. Constants, globals, type aliases, `#run f();`, `#import` and `#load` aren't among them, so a branch of only those gives one message on main.
3. **Every `}` of the chain adds one.** After each stray `}` the reading goes on into the `else`, so an `#if` with two `else` parts, a column-1 procedure in each, gives 4 messages. It gives 6 when all three declare the same name, each `else`'s being `already declared`.
4. **How the header is given up.** `parse_if_directive` (`:2453`) sets `p->if_given_up` when `header_brace` (`:1571`) finds the branch's `{` (`:2485`). `parse_top_level_declaration` (`:6089`) then goes to the skipping (`:6196`), with no way back to a name the condition read (`:6135`). Without that `{`, `missing_brace_end` looks for the `}` by indentation and sets `p->if_end`.
5. **The `{` on the next line** is found only for a body's statements (`:1617`), so a top-level `#if` with it counts as having none. The condition's name is then taken for a stray declaration's (`x :: 1` is read as a constant), or `branch_close` looks for the `}` by indentation.
6. **The count is there.** `closes_to_come` (`:2339`) gives how many of the braces open before the next token the later `}`s close. It is counted once for the whole file. `p->branches` counts the top-level `#if` branches open.
7. **The names.** Any top-level `#if` that fails sets `p->lost_a_file` (`:6191`). The checker then reports no unknown identifier, type, module or library, and no missing `main`, anywhere in the program (`check_expr.cpp:1195`, `checker.cpp:384`, `:436`, `:4221`, `:6755`). It doesn't depend on what is skipped.
8. **How branches are written.** Of the 133 top-level `#if`s in the tracked files, 63 have an indented branch, 51 are on one line and 19 aren't indented, 2 of those in `modules/raylib/module.rig`.

## Decisions

1. **The rule.** After a top-level `#if` that failed, with `depth` braces open since it, a column-1 declaration is passed over when `closes_to_come(p) >= p->branches + depth`. With fewer `}`s to come, one was forgotten before it, and the skipping resumes there, as on main.
2. **No indentation in it.** Column-1 declarations are normal in these branches, so #355's second condition (one before the `}` means the `}` is missing) can't be used. One use of indentation was built and measured: in a branch whose first line is indented, a column-1 declaration means the `}` is missing. It lost fewer declarations with three mistakes (Limits, first point): 599 inputs instead of 761, and 285 instead of 385. But it brought back main's second message for a branch with mixed indentation, one mistake: 104 of the 5,000 inputs with only the header broken. One mistake is likelier than three.
3. **Not through `p->if_end`.** #355's plan suggested setting it to the end of the chain when the `}`s close the `#if`. This wasn't built. It asks the count once, at the `#if`, and its walk to the end must then handle an `else` whose `}` is missing by itself. Asked at each column-1 declaration, the same count needs no walk, and the `else`'s case comes with it.
4. **The `{` that begins the next line** is a top-level `#if`'s. Without this the rule doesn't apply there, and `#if x :: 1` with `{` below keeps 3 messages (2 when indented). `p->statement < 0` says the header is a top-level one's. See Settled, 1.
5. **A stray `#if` in front of a declaration** stays as it is, with the `{` on the next line too: `#if h :: () -> int { return 3; }` keeps `h` (`if_hides_block_declaration`).
6. **What is hidden until the header is fixed:** mistakes in the branches' column-1 declarations, their `already declared`s, and a module or a file missing there. That is what #277 settled for these `#if`s, and what an indented branch does on main. Those declarations also leave the editor's index, as an indented branch's do.
7. **Limits:**
   - **Three mistakes lose declarations main reads.** The header is broken, the `#if`'s `}` is missing, and there is a `}` too many later. The declarations up to that `}` are skipped, and one message is left of main's two:

     ```rig
     #if x :: 1 {
     f :: () { }
     main :: () { y: int = "a"; }
     g :: () { z: int = "b"; } }
     h :: () { z: int = "c"; }
     ```

     Main reports 1:7, 3:23, 4:20, 4:27 and 5:20, the fix 1:7 and 5:20. This is worse than main. But with the header fixed, those declarations are in the branch for the parser too: no rule ends a branch at a column-1 declaration. When the `#if` is itself in a branch, that `}` was the outer one's, which is then missing at the end of the file.
   - **A header with an unbalanced literal brace** (`#if X == .{1 {`), or a `.` right before the `{` (`#if OS == . {`), which reads as a literal's: the branch's `{` is counted wrongly or isn't found, and a second message can stay, as on main.
   - **An unclosed string in a branch that swallows a `}`** (#377's kind) makes the count one short, so the messages are main's.
   - **A `}` missing before an unindented `else`** keeps main's 4 messages (1 when indented).
   - **The `{` on the next line and a `}` too many in that branch** give 2 messages, as with the `{` on the header's line. Main gives 1, but reads nothing up to the next unmatched `}`.
   - **A `}` missing later in the `#if` around the broken one** (in its last `else`, say) is `expected '}'` at the end of the file, and that `#if` is given up whole, as when no header is broken. Main's stray `}`s closed it early, so what followed was read. The same goes for a broken `#if` in a branch, its `{` on the next line, whose own `}` is missing, as main has it with the `{` on the header's line.

### Main and the fix (`rig check`)

Numbers are messages. A column-1 procedure is in each branch unless the row says otherwise.

| Input | main | fix |
|---|---|---|
| the issue's, `f` used by `main` or not | 2 | 1 |
| the same, indented | 1 | 1, the same |
| `} else #if B {` and `} else {`, each declaring `f` | 6 | 1 |
| the same, the `else #if` broken too | 7 | 1 |
| only the `else #if` broken | 4 | 1 |
| `else if B {`, an `else` after it | 4 | 1 |
| a struct, an enum, a library, an operator, `#run {`, `#scope_file` or an `#if` in column 1 | 2 | 1 |
| a constant, an alias, a global, `#import`, `#load` or `#run f();` in column 1 | 1 | 1, the same |
| a nested column-1 `#if`; broken too, a procedure after it in the branch | 2; 4 | 1 |
| an indented nested `#if`, its procedure in column 1 | 2 | 1 |
| no condition; the error at the header's end; a `(` left open | 2 | 1 |
| the `{` on the next line, after `x :: 1`; with an `else` | 3; 5 | 1 |
| the same, the branch indented | 2 | 1 |
| inside another top-level `#if`'s branch; that one with an `else` declaring `f` too | 2; 4 | 1 |
| the first line of the branch indented, the next ones not | 2 | 1 |
| a later procedure missing its `}` | 3 | 2: the header's and that one |
| the branch's `}` missing | 1 | 1, the same, what follows read |
| an `else`'s `}` missing, both branches declaring `f` | 3 | 1, what follows read |
| the branch's `}` missing, a `}` too many later | 2 | 1, what is between not read (Limits) |
| the branch's `}` missing before an unindented `else` | 4 | 4, the same |
| a `}` too many in the branch, a procedure between it and the branch's own | 3 | 2, as when indented |
| `#if h :: () -> int { return 3; }`, `#if N :: 5;` | 1 | 1, the same |
| a good header, a broken declaration in the branch | 1 | 1, the same |

### Checked on the prototype (debug, asserts on, Windows)

- **Suites,** with this plan's tests in. `bin/unit-tests`: 2217 passed, 0 failed, 1 skipped. `bin/run-tests`: 3832 passed, 0 failed, 5 skipped (raylib's library and the network, not set up there).
- **Tracked files.** `rig check` and the untrusted `rig lsp-check` give the same output as main for all 1020 tracked `.rig` files (less `tests/lsp/session/cancel` and `hang`).
- **Mutations.** Each of these fails a unit test: `p->branches` dropped from the count, `<=` for `<`, the condition for the `#if` dropped, never resuming inside its braces, the next line's `{` dropped.
- **Fuzz.** 52,500 inputs, each through `rig check` on both and the untrusted `rig lsp-check` on the fix. The headers of top-level `#if`s are broken in generated files, in tracked files whose declarations are wrapped in `#if`s, and in tracked files as they are: indented or not, on one line or several, with `else` parts and nesting. No crash, assert or hang that main doesn't have. "Lost" counts the inputs where a procedure after the `#if` that main reads isn't read.

  | Inputs, 2,500 each | fewer messages | more | lost |
  |---|---|---|---|
  | generated, only headers broken | 1391 | 1 | 43 |
  | a `}` deleted in a branch | 519 | 2 | 46 |
  | a `}` added in a branch | 896 | 158 | 36 |
  | a `}` deleted after the `#if` | 1346 | 0 | 25 |
  | a `}` added after the `#if` | 1142 | 268 | 36 |
  | the `#if`'s last `}` deleted, in half a `}` added later | 1415 | 7 | 761 |
  | one token edited near the `#if` | 1193 | 7 | 55 |
  | tracked files wrapped in `#if`s, only headers broken | 1644 | 9 | 0 |
  | a `}` deleted in a branch | 164 | 1 | 0 |
  | a `}` added in a branch | 997 | 155 | 0 |
  | a `}` deleted after the `#if` | 1668 | 9 | 0 |
  | a `}` added after the `#if` | 1349 | 297 | 0 |
  | the `#if`'s last `}` deleted, in half a `}` added later | 1155 | 6 | 385 |
  | one token edited near the `#if` | 1340 | 13 | 0 |
  | tracked files' own `#if`s, only headers broken | 546 | 0 | 0 |
  | a `}` deleted in a branch | 163 | 0 | 0 |
  | a `}` added in a branch | 434 | 3 | 0 |
  | a `}` deleted after the `#if` | 513 | 0 | 0 |
  | a `}` added after the `#if` | 497 | 0 | 0 |
  | the `#if`'s last `}` deleted, in half a `}` added later | 1226 | 7 | 907 |
  | one token edited near the `#if` | 436 | 0 | 0 |

  - **Against the indented input.** With only headers broken, the unindented input gives the messages the indented one gives in 3065 of 3066 comparisons. Main does in 447. The other one has an unclosed string that swallows a `}` in the branch (Limits).
  - **Lost, no `}` added after a deleted one:** in every such input the procedure is in a branch of a broken `#if` that has its `}`s, where it should be skipped.
  - **Lost, a `}` added after a deleted one:** the three mistakes of Limits, first point. This is every lost input in the tracked rows and the wrapped ones, and nearly all of the generated 761.
  - **More messages: 943.** In 884 a `{` is on the next line, nearly all with a `}` too many (Limits, last point). In 41 the new messages are about names or types only: uses of a skipped operator, generic or field that main doesn't silence either when the branch is indented (Found, 1 to 3), or the mismatches left where main said `already declared`. The other 18 have two or three mistakes, most of them inside an outer `#if`'s branch, which main's stray `}` closed early.
- **Time,** `rig check`, best of 3. Messages in brackets.

  | File, 10,000 of each | main | fix |
  |---|---|---|
  | broken `#if`s, closed, a column-1 procedure in each | 5.39 s (20,000) | 2.72 s (10,000) |
  | the same, indented | 3.01 s (10,000) | 2.95 s (10,000) |
  | the same in one top-level branch | 4.79 s (19,999) | 2.43 s (10,000) |
  | the `{` on the next line | 10.53 s (30,000) | 2.27 s (10,000) |
  | every `}` missing | 2.41 s (10,000) | 2.31 s (10,000) |
  | every `}` missing, 10,000 `}`s at the end | 2.33 s (10,001) | 0.04 s (1) |
  | every `}` missing, 5,000 `}`s at the end | 2.63 s (10,001) | 0.72 s (5,001) |
  | every `}` missing, a comment never closed at the end | 2.62 s (10,001) | 2.63 s (10,001) |
  | `else #if`s in one broken `#if` | 2.77 s (10,002) | 0.05 s (1) |
  | the same, all broken | 6.08 s (20,002) | 0.05 s (1) |
  | valid `#if`s | 0.06 s | 0.06 s |

  With 40,000 `else #if`s: 44.39 s on main, 0.12 s with the fix. The seconds are the messages', whose printing takes time that grows with the square of their number (#391).

Linux and macOS weren't run.

## Review Focus

1. **The one condition** in `skip_to_next_declaration`'s loop decides everything. It is asked only at a column-1 `#if` or declaration, and only after a failed `#if`. Outside the `#if`'s braces (`depth <= 0`) the other conditions there still stop at whatever starts a line.
2. **The check where the declaration stopped,** before the loop, stays as it is: guarding it too changed no test, so the plan leaves it out.
3. **`p->branches + depth`:** without `p->branches`, a broken `#if` missing its `}` inside a branch takes the branch's.
4. **`header_brace`'s new case** is only for the top level (`p->statement < 0`). A body's `#if` with its `{` on the next line is #384.
5. **Decision 7's first limit** is where the fix is worse than main.

---

### Task 1: An unindented #if with a broken header is one mistake

**Files:**
- Modify: `src/parser.cpp`: `header_brace` (`:1571`), `skip_to_next_declaration` (`:5788`) and comments
- Modify: `src/parser.h`: two comments (`:556`, `:591`)
- Modify: `docs/rig-spec.md`: 9.2 (`:5474`)
- Create: `tests/errors/if_given_up_unindented.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, a new test before `if_missing_brace_is_one_mistake` (`:4183`)

**Interfaces:**
- Consumes: `static s32 closes_to_come(Parser *p)`, `p->branches`, `p->statement`, `if_in_column_1`, `starts_declaration`, `is_directive`
- Produces: nothing new; no signature changes

- [ ] **Step 1: Write the failing unit test**

Before `if_missing_brace_is_one_mistake`:

```cpp
TEST(if_given_up_unindented_is_one_mistake) {
    // A top-level #if given up for its header is one mistake when its
    // branches hold declarations in column 1 too (issue #356): the skipping
    // passes over them, to the chain's last '}'. With a '}' missing, too
    // few after such a declaration to close the #if's braces and the
    // branches around it, it's read, as after any error.
    Arena a = arena_make();
    struct {
        const char *text;  // `main :: () {}` follows each
        const char *errors;
        const char *dump;
        bool lost;  // Ast_File.lost_a_file
    } cases[] = {
        {"#if x :: 1 {\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Each declaration the skipping stops at in column 1.
        {"#if x :: 1 {\nS :: struct {\n    a: int;\n}\nU :: union { a: int; }\nE :: enum { A; }\nl :: #library \"l\";\n"
         "operator + :: (a: S, b: S) -> S { return a; }\n#run { f(); }\n#scope_file\n#if B { }\n}\n",
         "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Its else parts, a broken one too, and an else whose own header is
        // the mistake.
        {"#if x :: 1 {\nf :: () {}\n} else #if y :: 2 {\nf :: () {}\n}\nelse {\nf :: () {}\n}\n",
         "1:7: expected '{', found '::'\n", "(broken)\n", true},
        {"#if A {\nf :: () {}\n} else #if {\nf :: () {}\n} else {\nf :: () {}\n}\n",
         "3:12: expected an expression, found '{'\n", "(broken)\n", true},
        {"#if A {\nf :: () {}\n} else if B {\nf :: () {}\n} else {\nf :: () {}\n}\n",
         "3:8: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n", "(broken)\n", true},
        // An #if inside, in column 1 or not, broken too.
        {"#if A == {\n#if x :: 1 {\nf :: () {}\n}\n    #if B {\nf :: () {}\n    }\ng :: () {}\n}\n",
         "1:7: expected '{', found '=='\n", "(broken)\n", true},
        // Its first line indented and the next ones not.
        {"#if x :: 1 {\n    N :: 1;\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Its '{' beginning the next line, after a name the condition read.
        {"#if x :: 1\n{\nf :: () {}\n}\nelse\n{\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        {"#if x := g();\n{\n    f :: () {}\n}\n", "1:7: expected '{', found ':='\n", "(broken)\n", true},
        // But a stray #if's declaration still has its own there.
        {"#if h :: () -> int\n{\n    return 3;\n}\n", "1:7: expected '{', found '::'\n",
         "(proc h (params) (returns int) (block (return (int 3))))\n", false},
        // In a branch: the rest of that branch is read.
        {"#if A {\n#if x :: 1 {\nf :: () {}\n}\nelse {\nf :: () {}\n}\ng :: () {}\n}\n",
         "2:7: expected '{', found '::'\n", "(#if (name A) (block (broken) (proc g (params) (block))))\n", true},
        // A later procedure's '}' missing isn't the #if's.
        {"#if x :: 1 {\nf :: () {}\n}\ng :: () {\n", "1:7: expected '{', found '::'\n5:1: expected '}', found identifier 'main'\n",
         "(broken)\n(proc g (params) (block))\n", true},
        // Its '}' missing, or its else's: what follows is read.
        {"#if x :: 1 {\nf :: () {}\n", "1:7: expected '{', found '::'\n", "(broken)\n(proc f (params) (block))\n", true},
        {"#if x :: 1 {\nf :: () {}\n} else {\ng :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc g (params) (block))\n", true},
        {"#if A {\n#if x :: 1 {\nf :: () {}\n}\n", "2:7: expected '{', found '::'\n",
         "(#if (name A) (block (broken) (proc f (params) (block))))\n", true},
        // With a '}' too many later, up to that one is the branch, as it is
        // once the header is fixed.
        {"#if x :: 1 {\nf :: () {}\ng :: () { } }\nh :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc h (params) (block))\n", true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        const char *text = string_cstr(&a, string_printf(&a, "%smain :: () {}\n", cases[i].text));
        Token_List *list = src(text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        const char *dump = string_cstr(&a, string_printf(&a, "%s(proc main (params) (block))\n", cases[i].dump));
        CHECK_STR(ast_dump(&a, file), dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    arena_free(&a);
}
```

- [ ] **Step 2: Write the error test**

`tests/errors/if_given_up_unindented.rig`:

```rig
// A top-level #if given up for a mistake in its header is one mistake when
// its branches are written unindented too (issue #356, spec 9.2): the
// skipping doesn't resume at a declaration in column 1 inside them. What
// follows the #if is read and checked, and no name its branches might have
// declared is unknown, nor is a file they import looked for.
#import "Basic";

#if OS = .WINDOWS {
handle :: () -> int { return 1; }
Handle :: struct {
    value: int;
}
} else #if OS == .LINUX {
#import "NoSuchModule";
handle :: () -> int { return 2; }
Handle :: struct { value: s32; }
}
else {
#if true {
handle :: () -> int { return 3; }
}
LIMIT :: 4;
}
a :: (h: *Handle) { h.value = handle() + LIMIT; bad: int = "checked"; }

#if version := 2
{
b_name :: () -> string { return "two"; }
}
b :: () { print("{}\n", b_name()); bad: int = "checked"; }

#if true {
#if {
c_name :: () { }
}
c :: () { c_name(); bad: int = "checked"; }
}

// Its '}' forgotten: d is read.
#if OS == .MACOS && {
#run { d(); }
d :: () { bad: int = "checked"; }

main :: () { a(null); b(); c(); d(); bad: int = "checked"; }
```

Its `.err` holds these messages, each with its path, source line and caret as in the other `.err` files:

```text
8:8: error: expected '{', found '='
24:60: error: a value of type 'string' doesn't convert to 'int' implicitly
26:13: error: expected '{', found ':='
30:47: error: a value of type 'string' doesn't convert to 'int' implicitly
33:5: error: expected an expression, found '{'
36:32: error: a value of type 'string' doesn't convert to 'int' implicitly
40:21: error: expected an expression, found '{'
42:22: error: a value of type 'string' doesn't convert to 'int' implicitly
44:49: error: a value of type 'string' doesn't convert to 'int' implicitly
```

- [ ] **Step 3: Build and run them to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe if_given_up` and `bin\run-tests.exe --only if_given_up_unindented`.
Expected: `if_given_up_unindented_is_one_mistake` FAILS, the first row getting `3:1: expected identifier, found '}'` too. The error test FAILS with 19 messages, not 9.

- [ ] **Step 4: Implement**

1. In `skip_to_next_declaration`, before the comment "At least one token is skipped":

   ```cpp
       bool in_if = is_directive(&p->tokens[start], "if");
   ```

   and the loop's first condition becomes:

   ```cpp
           if (!first && starts_line &&
               ((depth <= 0 && t->kind == TOKEN_IDENT && peek(p, 1)->kind == TOKEN_COLON_COLON) ||
                (depth <= 0 && t->kind == TOKEN_OPERATOR) ||
                ((if_in_column_1(p) || starts_declaration(p)) &&
                 (!in_if || closes_to_come(p) < p->branches + depth)))) {
               return;
           }
   ```

2. Its comment, after the paragraph that ends "as at a procedure's declaration there (if_in_column_1).":

   ```cpp
   // But when it's a top-level #if that failed (issue #356), a declaration in
   // column 1 inside its braces is a branch's, which may be written unindented,
   // and is passed over: the '}'s from there on close those braces and the
   // branches around the #if (closes_to_come). Only when they're too few was a
   // '}' forgotten before it, and it's where the skipping resumes.
   //
   ```

3. `header_brace`'s last lines:

   ```cpp
       // Token i begins the next line.
       if ((body || p->statement < 0) && !ended && open == 0 && p->tokens[i].kind == TOKEN_LBRACE) return i;
       return ended ? NO_BRACE : BRACE_MISSING;
   ```

   and in its comment, "or, with `body`, for the header of a body's statement but an #if, the '{' that begins the next line, when neither a ';' nor a group left open ends the search before it." becomes:

   ```cpp
   // below); or the '{' that begins the next line, when neither a ';' nor a
   // group left open ends the search before it: for the header of a top-level
   // #if or of its else, and, with `body`, for that of a body's statement but
   // an #if.
   ```

4. The comments that say a top-level `#if`'s `{` is "on its line" now say it is found, or follows it: the file header (`:17`), `Parser.if_given_up` (`:147`), `missing_brace_close` (`:2129`), `parse_if_directive` (`:2398`), `declaration_after_stray_tokens` (`:5871`), `parse_top_level_declaration` (`:6109`, `:6148`), and `src/parser.h:556` ("its branch's '{' on its line (or, at the top level, beginning the next)"). `src/parser.h:591`, on where the skipping resumes in column 1, gets "(but at neither in the branches of a top-level #if given up, unless a '}' is missing)", and so does `if_in_column_1`'s comment (`src/parser.cpp:5708`), which says the same.

- [ ] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe if_`, `bin\run-tests.exe --only if_`.
Expected: all PASS.

- [ ] **Step 6: Update the spec**

Three edits in 9.2 (`:5474`):

- "its branch's `{` on its line (found as a body's `#if` finds it), is given up whole," becomes:

  > its branch's `{` on its line (found as a body's `#if` finds it) or beginning the next, is given up whole,

- After "the `#if` is given up as any declaration is." and before "A `}` too many in a branch closes the `#if` early." (not where the prototype has it, after "reported once the condition is fixed.": the sentence that follows there, "So is one whose branch's `{` is missing", means given up whole, and would seem to say that the declaration is read):

  > After a top-level `#if` given up for a mistake in its header or in an `else`'s, the skipping doesn't resume in column 1 inside its braces, as its branches may be written unindented, unless a `}` was forgotten: when the `}`s from a column-1 declaration to the end of the file are too few to close the braces open since the `#if` and every branch around it, that declaration is read.

- "when no branch's `{` follows on the line (`#if N :: 5;`)," becomes:

  > when no branch's `{` follows on the line or begins the next (`#if N :: 5;`),

- [ ] **Step 7: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, no other `.err` changed. Linux comes after Step 8, since its checkout pulls the pushed commit: `./build.sh && bin/unit-tests && bin/run-tests`, 0 failed.

- [ ] **Step 8: Commit**

```bash
git add src/parser.cpp src/parser.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/if_given_up_unindented.rig tests/errors/if_given_up_unindented.err docs/superpowers/plans/2026-12-24-if-given-up-unindented.md
git commit -m "An unindented #if with a broken header is one mistake (#356)"
```

## Related issues

The repros of #377, #378, #379, #381, #382, #383, #384, #389, #403, #404, #408 and #409 give the same messages on main and with the fix.

- **#384** is the same `{` on the next line, for a body's `#if`. Its recovery is another one (`statement_end`), so it stays.
- **#403** is a column-1 declaration in a closed type. The skipping isn't what stops there (`braced_next` is), so this rule doesn't reach it.
- **#404**'s cause, a field reached through `using`, also shows after a given-up `#if` (Found, 3).

## Found (on main, not fixed here: 1 to 3 are #411, 4 is #412)

1. **An operator declared in a given-up `#if`** isn't silenced, nor is one from a missing `#load`:

   ```rig
   V :: struct { x: int; }
   #if x :: 1 {
       operator + :: (a: V, b: V) -> V { return a; }
   }
   main :: () { v: V; w := v + v; }
   ```

   ```text
   2:7: error: expected '{', found '::'
   5:27: error: '+' needs numbers, not 'V'
   ```

   Expected: only the first. `broken_operator_might_serve` (`check_expr.cpp:2509`) doesn't look at `lost_a_file`. With the operator in column 1, main reads it and reports the stray `}` instead; the fix gives the two messages above.

2. **A generic from a given-up `#if` called with a type argument,** the same after a missing `#load`:

   ```rig
   #if x :: 1 {
       make :: ($T: Type) -> T { v: T; return v; }
   }
   main :: () { n := make(int); }
   ```

   ```text
   1:7: error: expected '{', found '::'
   4:24: error: 'int' is a type, not a value
   ```

3. **A field through `using` of a type in a given-up `#if`** (#404's kind, but the type is skipped, not broken):

   ```rig
   #if x :: 1 {
       Base :: struct { id: int; }
   }
   P :: struct { using b: Base; }
   main :: () { p: P; p.id = 1; }
   ```

   ```text
   1:7: error: expected '{', found '::'
   5:22: error: 'P' has no field 'id'
   ```

4. **Quadratic time** for many top-level `#if`s with an unknown name in the condition, after a missing `#load` or a given-up `#if`. The file is `#load "missing.rig";`, then N of these, then `main`:

   ```rig
   #if A {
   f0 :: () {}
   }
   ```

   One message each time, in 0.55 s for 5,000, 1.83 s for 10,000 and 7.62 s for 20,000. With `A :: true;` instead of the `#load`, 20,000 take 0.10 s. The cause wasn't looked into.

5. **The compiler exits without a message** on Windows when C aborts inside a `#run`, as for `setlocale` with a category that doesn't exist:

   ```rig
   setlocale :: (category: s32, locale: *u8) -> *u8 #foreign libc;
   f :: () -> int { setlocale(6, "de-DE"); return 1; }
   N :: #run f();
   main :: () { }
   ```

   `rig check` prints nothing and exits with 0xC0000409. It has nothing to do with `#if`.

## Settled

1. **The `{` that begins the next line is in.** It is one condition, and that style otherwise keeps 3 messages (2 when indented). Its cost is one more message when that branch also has a `}` too many, the number a `{` on the header's line gives.
2. **Losing declarations with three mistakes is accepted** (Limits, first point). The indentation condition of Decision 2 avoids a fifth to a quarter of those losses, but gives a branch of mixed indentation, one mistake, main's second message again.
3. **The bugs found on the way stay out of this change:** #411 (Found, 1 to 3) and #412 (Found, 4). A built program stops the same way as Found, 5, so it isn't filed.
