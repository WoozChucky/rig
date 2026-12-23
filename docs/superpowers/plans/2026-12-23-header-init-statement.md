# A statement before the condition in a body's header (issue #353) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A C-style init statement in an `if`, `while` or `for` header in a body (`if x := f(); x > 0 {`, `for i := 0; i < 10; i += 1 {`) gives one error. The block and the rest of the body are read, and the names it declares are not unknown in the block.

**Architecture:** The parser's search for a broken header's `{` (`header_brace`, `src/parser.cpp`) already passes one `;` for an `#if` (#277). The other headers now pass up to two, and also take a `{` that begins the next line. The header's `Ast_Error` lists the names the header would have declared, as a `for`'s already does. The checker declares them in the block, and in an `if`'s `else` parts; the walk over a generic body's names (`src/check_generic.cpp`) knows them there too. Task 2 gives two of these mistakes a clearer message.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (the paragraph "A header with an error"), 6.5, 6.6, 6.7.

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- One mistake gives one message. Valid programs are untouched, their `rig lsp-check` index included.
- An `#if`'s header stays exactly as #277 left it.
- #354, #355, #356, #377, #378, #379, #381, #382, #383 and #384 are not fixed here.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`).
- Commit as Nuno Silva, with no AI attribution trailers. The PR gets the `bug` label and milestone 7: Tools, and closes #353.

## Facts (main at e2ccc6d8)

1. **The cause.** After a header's error, `skip_to_header_brace` (`src/parser.cpp:1582`) asks `header_brace` (`:1514`) for the block's `{` on the line. A `;` ends that search, so the whole statement is given up at the init's `;`. `x > 0 { }` is then read as a statement (`expected ';', found '{'`). Over several lines, the block's `}` then closes the body.
2. **What #277 has.** `header_brace(p, true)`, called only by `parse_if_directive` (`:2343`), passes one `;` when neither a declaration nor a keyword's statement follows it (`starts_a_statement`, `operator_at`). `note_missing_brace` (`:1563`) asks again without the flag, so an `#if` with no `{` on its line ends at its `;` as before.
3. **One place covers every body header.** `parse_if` (switches included), `parse_while`, `recover_for_header` and `parse_push_context` all go through `skip_to_header_brace` and `header_error` (`:1607`).
4. **Names.** `recover_for_header` (`:2448`) puts a `for`'s guessed names in `Ast_Error.declares`, and `check_for` (`src/checker.cpp:3253`) declares them in the loop. For an `if`, a `while`, a switch or a `push_context`, `declares` stays empty and the checker never looks. So even `if x := f() { g(x); }`, with no `;`, gives a second error on main. `rig check` never type-checks a generic's own body: `names_statement` (`src/check_generic.cpp`) looks its names up, and it too reads `declares` for a `for`'s header alone.
5. **`declare_names`** (`:3266`) finds the names before `:=`, `:` and `::` in a range of tokens, lists too, outside braces and groups.
6. **Messages today.** `for i := 0; ...` says `expected ':' after the iterator's name, as in for i: 0..9`, which names Rig's own form (spec 6.7) and stays. `if x := 1; ...` says `expected '{', found ':='`. `for (int i = 0; ...` says `expected ')', found identifier 'i'`.

## Decisions

1. **The rule is #277's, with two `;`s.** In a broken header, a `;` followed by neither a declaration nor a keyword's statement doesn't end the search for the `{`. An `if` or a `while` needs one, a `for` two. All of them get two, so the parser needn't ask which it is.
2. **No test that the header "begins with an init".** I tried it: pass a `;` only when the header failed at `:=`, `:`, `,`, `;` or an assignment operator. It gave more messages than the plain rule in 549 of 15502 edited inputs and fewer in 24. Of the 24, 23 are modules checked alone, whose own errors (a missing `main`, names from other files) show again once the rest of the file isn't lost; the last is an error test whose own errors do the same. `if n > 0 g(); { h(); }` (a forgotten `{`, then a block) reads that block as the `if`'s: one message either way.
3. **Where a forgotten `{` still ends the statement:**
   - a declaration, a keyword or a switch's next `case` after the `;`: `if n > 0 q := 1; if n > 1 { }` still reads the second `if`;
   - an `if`, a `while`, a `for` or an `#if` right after the `)` of a header with a `;` in its parentheses, C's body of one statement, its `{` on the line before any `;`: `for (int i = 0; i < n; i++) if m { }` is given up whole;
   - no `{` before the line ends: `if x > 0 return;`, `if n > 0` with `y := 1;` on the next line;
   - a `}` that nothing on the line opens: `if m { if n return; }`.
4. **The `{` may begin the next line.** `if x := f(); x > 0` with `{` on a line of its own is ordinary C and C# style, and Rig takes it after a valid header. The rule holds for any broken header except an `#if`'s: limiting it to headers with an init takes one more condition and leaves two bugs in place. `if n 2` / `{ ... }` / `else { ... }` gives two errors on main, and `for i 0..3` / `{ use(i); }` says `i` is unknown.
5. **Names.** `header_error` fills `declares`, after skipping the header's leading `(`s:
   - what `declare_names` finds;
   - a name before an `=` that follows a name, a `*` or a `,`, up to the first `;` or `{`: `int i = 0`, `T *p = q`, `i = 0, n = 9`;
   - when a `;` ends that statement and a type begins it, a name with no value too: `int i`, `int i, j = 0`.

   A name alone before `=` is not taken: in `if n = 1 {`, a typo for `==`, `n` keeps its real type in the block. Nor is one after a longer expression that no `;` ends (`if a.b * n = 4 {`), or after a `*` that begins the header (`if *n = 4 {`). C's `for (i = 0; ...` is the exception, as `for i = 0; ...` already declares `i`.
6. **Scope.** The names are declared as guesses in the block's scope and hide an outer name. For an `if` they reach the later `else if`s and the `else`, as in C++ and Go. That takes one more scope around the arms, opened only when there are names, so other programs' indexes don't change.
7. **`push_context` and switches** share the parser's code, and need three lines and one line in the checker.
8. **Messages (Task 2; settled below).** `'if' takes only a condition; declare 'x' before it` (`'while'` too), at the `:=` or the `,`. And `'for' goes over a range or a sequence, as in for i: 0..9`, at the header's first token, for C's form: `(` with a `;` inside it on the line, or a `;` first.
9. **Limits, as on main:**
   - an init and a missing `{` too are two mistakes, and the body can still end early (Found, 1);
   - a second declaration after the `;`: `if x := f(); y := x; y > 0 {`;
   - a third `;`: `for i := 0; i < 9; i += 1; {`;
   - C's type without parentheses in a `for`: `for int i = 0; ...` is one message, but declares `int` too.

   One limit is new: a `;` typed inside a `push_context`'s literal that holds another literal's `{` later (`push_context .{a.; {b, c}, d} {`) goes from 1 message to 4, that `{` taken for the block's. Knowing it apart needs the tokens before the error; it's 2 of the 51966 fuzzed inputs, and stays.

### Main and the fix (`rig check`, inside a body)

| Input | main | fix |
|---|---|---|
| `if x := 1; x > 0 { }` | 2: `expected '{', found ':='`, `expected ';', found '{'` | 1: `'if' takes only a condition; declare 'x' before it` |
| the same over several lines, then `else { }` | 3, the body ends early | 1 |
| `if x: int = 1; x > 0 { use(x); }` | 2 | 1: `expected '{', found ':'` |
| `if a, b := f(); a > b { }`, `while x := f(); x > 0 { }` | 2 | 1 |
| `if x := f(); ... { } else if y := x; ... { } else { use(x + y); }`, several lines | 5, the body ends early | 2, one at each init |
| `for i := 0; i < 10; i += 1 { use(i); }` | 3 (4 over several lines) | 1: `expected ':' after the iterator's name, as in for i: 0..9` |
| `for i: int = 0; ...`, `for i = 0; ...`, `for i: 0; ...` | 3 | 1 |
| `for ;; { }`, `for ; n < 9; n += 1 { }` | 2, 3 | 1: `'for' goes over a range or a sequence, as in for i: 0..9` |
| `for (int i = 0; i < 10; i++) { use(i); }` | 1: `expected ')', found identifier 'i'`, the block not checked | 1: `'for' goes over ...`, the block checked |
| the same with `{` on its own line | 2 (`unknown identifier 'i'`) | 1 |
| `if x := f(); x == { case 1; use(x); }` | 2 | 1 |
| `if x := f() { use(x); }` | 2 | 1 |
| `if n > 0; { }`, `if n > 0 return;`, `if n > 0 q := 1; if n > 1 { }` | 1 | 1 |

### Checked on a scratch build of the prototype (debug, asserts on, Windows)

- **A generic's body** wasn't in the prototype: each use of a header's names in one was `unknown identifier 'x'`. The pre-implementation check found it, added Step 5's item 5 and the test's `generic` and `gone` to a copy, and ran both suites there: the same counts as below.
- **Suites.** `bin/unit-tests`: 2170 passed. `bin/run-tests`: 3807 passed, 5 skipped. Both with this plan's tests.
- **Valid programs.** `rig check` and the untrusted `rig lsp-check` index are the same for all 1007 tracked `.rig` files (1009 less `tests/lsp/session/cancel` and `hang`).
- **Fuzz.** 51966 inputs through `rig check` and the untrusted `rig lsp-check`, main against the prototype. No crash, assert or internal compiler error on either.

  | Inputs | count | fewer messages | more | exactly one of its own, main | fix |
  |---|---|---|---|---|---|
  | init put in a header of the tracked files (12 forms for an `if`, 10 for a `for`) | 22700 | 17763 | 608 | 4627 | 21602 |
  | generated bodies, most headers with inits, nested, 1 to 3 deep | 3000 | 1360 | 659 | 981 | 3000 |
  | the generated ones with one init, one token deleted or inserted on a header's line | 5592 | 3029 | 329 | | |
  | the tracked files, the same edits | 19395 | 2162 | 113 | | |

  - The two rows of tracked files leave out `modules/Preload`, which the two builds load from different folders (1279 inputs).
  - **"Exactly one"** is the file's own messages and one per init. All 659 generated bodies with more messages have exactly one per init: main skipped the blocks that held the others. For the tracked files, 23 of 22700 have more than one. 18 are two switches on a tagged union (Found, 2), 4 are in error tests whose own missing braces the edit moves, and 1 is a top-level `push_context`.
  - **Edited generated bodies.** All 329 with more were compared with the same program whose init is a valid header. 324 give that program's messages and one more, or fewer; the other 5 I read: the edit's own second mistake, in a block now read.
  - **Edited tracked files.** 101 of the 113 give at most one message beyond the file's own. The other 12: in 10 the edit ran into the iterator's name (`for ireturn; : 0..n {`), so `i` really is undeclared; in 2, both with a `;` put inside a literal (`push_context .{Allocator.; {named_proc, lit}, ...} {`), the literal's `{` is taken for the block's, 4 messages instead of 1.
  - The tracked files' two rows ran on a build that differs from the last in one condition of `is_c_for` (a header that begins a line). The rest ran on the last.

## Review Focus

1. **A block after a forgotten `{` must not lose its `}`.** `if m { if n return; }` then `{ g(); }` on the next line: the second block is the body's, not the inner `if`'s. Unit row.
2. **A name in scope with another type.** With a parameter `x: string`, `if x := next(); x > 0 { a: int = x; }` says nothing about `x`'s type. In the error test.
3. **`else` parts see the names, statements after the chain don't.** The scopes `check_if` opens are all closed, also after `else if`s with inits of their own. In the error test (`gone`, and the last `print` of `generic`).
4. **A typo for `==` keeps the variable's type.** `if n = 1 { g(n); }` declares nothing. Unit row.
5. **A valid `for` with parentheses and semicolons in its body.** `is_c_for` stops at the first `{` and at the line's end, and never passes the header's closing `)`. `for (0..n) { ... }` keeps its own message (in the error test), and `for (n { g(); }`, `for (n); { g(); }`, `for (n` with `g();` on the next line and a `for` alone on its line theirs (unit rows, Task 2).

---

### Task 1: A header's `{` is found past an init, and its names declared

**Files:**
- Modify: `src/parser.cpp`: `header_brace` and its comment (`:1474-1555`), `skip_to_header_brace` (`:1569-1600`), `header_error` (`:1602-1619`), `parse_if_directive` (`:2343`), `recover_for_header` (`:2435-2466`)
- Modify: `src/checker.cpp`: `check_if` (`:3040`), `check_while` (`:3165`), `check_for` (`:3252-3257`), `check_push_context` (`:3327`), `check_switch` (around its case loop)
- Modify: `src/check_generic.cpp`: `names_statement` (`:3182`), its `AST_IF`, `AST_WHILE`, `AST_FOR`, `AST_PUSH_CONTEXT` and `AST_SWITCH`
- Modify: comments in `src/parser.h:695-699` and `src/ast.h:1237-1242`, `:1258-1261`, which say only a `for`'s header declares names; `src/ast.h:1307` (`Kept_Scope`) and the Scopes part of `src/names.h`'s header: an `if` whose failed header declares names owns a scope too, its own range, and the names of a failed header other than a `for`'s are visible from the header's end
- Modify: `docs/rig-spec.md:5447` (9.2)
- Create: `tests/errors/body_recovery_init.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, before `body_recovery_finds_the_block_of_a_header_missing_its_brace` (`:7184`)

**Interfaces:**
- Consumes: `declare_names`, `add_declared`, `is_broken_value`, `declare`, `push_scope`, `pop_scope`
- Produces: `static s64 header_brace(Parser *p, s64 inits = 0, bool body = false)`; `static void declare_header_names(Parser *p, Ast_Error *error, s64 from)` (parser); `static void declare_header_names(Checker *c, Ast *header)` (checker); `static void add_header_names(Name_Walk *w, Ast *header)` (check_generic)

- [ ] **Step 1: Write the failing unit test**

```cpp
TEST(body_recovery_reads_the_block_after_an_init_statement) {
    // A statement before the condition in a header, as C, C++ and Go take one
    // (issue #353), is one mistake: the block's '{' is found past up to two
    // ';'s, each followed by neither a declaration nor a keyword's statement,
    // or at the start of the next line, and the names it would have declared
    // are the error's, for the checker to declare in the block.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        // An if's, its else's, a while's, a for's, a switch's and a push_context's.
        {"if x := f(); x > 0 {\n        g(x);\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g (name x)))) (var y _ (int 2)))",
         "2:10: expected '{', found ':='\n"},
        {"if x: int = 1; x > 0 { g(x); } else { }",
         "(block (if (error (declares x)) (block (call g (name x))) (block)))",
         "2:9: expected '{', found ':'\n"},
        {"if n > 0 { } else if a, b := f(); a > b { g(a); }",
         "(block (if (binary > (name n) (int 0)) (block) (if (error (declares a) (declares b)) (block (call g (name a))))))",
         "2:27: expected '{', found ','\n"},
        {"while x = f(); x > 0 { g(); }",
         "(block (while (error) (block (call g))))",
         "2:13: expected '{', found '='\n"},
        {"for i := 0; i < 9; i += 1 { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"for i: int = 0; i < 9; i++ { g(i); }",
         "(block (for i (error) (block (call g (name i)))))",
         "2:16: expected '..' or the loop's '{', found '='\n"},
        {"for ;; { g(); }",
         "(block (for it (error) (block (call g))))",
         "2:9: expected an expression, found ';'\n"},
        {"if x := f(); x == { case 1; g(x); }",
         "(block (switch (error (declares x)) (case (int 1) (block (call g (name x))))))",
         "2:10: expected '{', found ':='\n"},
        {"push_context c := d; c { g(); }",
         "(block (push_context (error (declares c)) (block (call g))))",
         "2:20: expected '{', found ':='\n"},
        // With parentheses, and C's types.
        {"if (x := f(); x > 0) { g(x); }",
         "(block (if (error (declares x)) (block (call g (name x)))))",
         "2:11: expected ')', found ':='\n"},
        {"for (int i = 0; i < 9; i++) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:14: expected ')', found identifier 'i'\n"},
        {"for (T *t = a, u = b; t; t = t.next) { g(t); }",
         "(block (for it (error (declares t) (declares u)) (block (call g (name t)))))",
         "2:15: expected ')', found '='\n"},
        {"for (i = 0; i < 9; i++) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:12: expected ')', found '='\n"},
        // Its '{' on the next line, with or without a statement before it; with no ';'; and a stray ';'.
        {"if x := f(); x > 0\n    {\n        g(x);\n    } else {\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g (name x))) (block)) (var y _ (int 2)))",
         "2:10: expected '{', found ':='\n"},
        {"for i 0..9\n    {\n        g(i);\n    }\n    y := 2;",
         "(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"if x := f() { g(x); }",
         "(block (if (error (declares x)) (block (call g (name x)))))",
         "2:10: expected '{', found ':='\n"},
        {"if n > 0; { g(); }",
         "(block (if (error) (block (call g))))",
         "2:13: expected '{', found ';'\n"},
        // Not a '{' after a declaration, a keyword's statement or a third ';', nor on a line after a '}' of the block it's in.
        {"if n > 0 x := 1; if n > 1 { g(); }",
         "(block (error (declares x)) (if (binary > (name n) (int 1)) (block (call g))))",
         "2:14: expected '{', found identifier 'x'\n"},
        {"for i := 0; i < 9; i += 1; { g(i); }",
         "(block (error) (binary < (name i) (int 9)) (assign += (name i) (int 1)) (block (call g (name i))))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"if n > 0 return;\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:14: expected '{', found 'return'\n"},
        // Nor one that begins the next line after such a ';', or with a '('
        // left open.
        {"if n > 0 return; q := 1;\n    { g(q); }\n    y := 2;",
         "(block (error) (var q _ (int 1)) (block (call g (name q))) (var y _ (int 2)))",
         "2:14: expected '{', found 'return'\n"},
        {"if n > 0 g(n\n    { g(q); }\n    y := 2;",
         "(block (error) (block (call g (name q))) (var y _ (int 2)))",
         "2:14: expected '{', found identifier 'g'\n"},
        {"if m { if n return; }\n    { g(); }\n    y := 2;",
         "(block (if (name m) (block (error))) (block (call g)) (var y _ (int 2)))",
         "2:17: expected '{', found 'return'\n"},
        // A name before an '=' is declared up to the first ';' or '{' only.
        {"for (int i = 0; i < 9; i++, j = 1) { g(j); }",
         "(block (for it (error (declares i)) (block (call g (name j)))))",
         "2:14: expected ')', found identifier 'i'\n"},
        {"if x := V.{a = 1, b = 2} { g(b); }",
         "(block (if (error (declares x)) (block (call g (name b)))))",
         "2:10: expected '{', found ':='\n"},
        // A name assigned is declared by no typo for '=='.
        {"if n = 1 { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:10: expected '{', found '='\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}
```

- [ ] **Step 2: Write the error test**

`tests/errors/body_recovery_init.rig`:

```rig
// A statement before the condition in an if's, a while's or a for's header,
// as C, C++ and Go take one (issue #353), is one mistake: the block after it
// is read and checked, its uses of the names the statement declares say
// nothing more, whatever those names are around it, and so do the else
// parts'. The statements after it are the body's.
#import "Basic";

next :: () -> int { return 1; }
pair :: () -> int, int { return 1, 2; }

inits :: (n: int, x: string) {
    if x := next(); x > 0 {
        a: int = x;
        b: int = "checked";
    } else if y, z := pair(); y > z {
        b: int = x + y;
    } else {
        b: int = x + y + z;
        c: int = "checked";
    }
    while line: int = next(); line > 0 { d: int = line; }
    for i := 0; i < 10; i += 1 {
        print("{}\n", i);
        e: int = "checked";
    }
    for i: int = 0; i < 10; i++ { print("{}\n", i); }
    if kind := next(); kind == {
        case kind; print("{}\n", kind);
        case; f: int = "checked";
    }
    // Its '{' on a line of its own.
    if g := next(); g > 0
    {
        print("{}\n", g);
    }
    // With no ';' too.
    if h := next() { print("{}\n", h); }
    push_context x := context; x { k: int = x; l: int = "checked"; }
    // Not an init's: the statement of a block whose '{' is missing.
    if n > 0 return; if n > 1 { j: int = "checked"; }
    // The names end with the if's else parts.
    gone: int = z;
    wrong: int = "a string";
}

main :: () {
    inits(1, "x");
}

// A generic's body alike, though its types are never checked.
generic :: (v: $T) {
    if x := next(); x > 0 {
        print("{}\n", x);
    } else if y, z := pair(); y > z {
        print("{}\n", x + y);
    } else {
        print("{}\n", x + y + z);
    }
    while line := next(); line > 0 { print("{}\n", line); }
    for i := 0; i < 10; i += 1 { print("{}\n", i); }
    if kind := next(); kind == { case kind; print("{}\n", kind); }
    push_context c := context; c { d := c; }
    // None of the names outlives its statement.
    print("{}\n", z);
    print("{}\n", line);
    print("{}\n", kind);
    d := c;
}
```

Its `.err` holds these messages, each with its source line and caret as in the other `.err` files:

```text
12:10: error: expected '{', found ':='
14:18: error: a value of type 'string' doesn't convert to 'int' implicitly
15:16: error: expected '{', found ','
19:18: error: a value of type 'string' doesn't convert to 'int' implicitly
21:15: error: expected '{', found ':'
22:11: error: expected ':' after the iterator's name, as in for i: 0..9
24:18: error: a value of type 'string' doesn't convert to 'int' implicitly
26:16: error: expected '..' or the loop's '{', found '='
27:13: error: expected '{', found ':='
29:24: error: a value of type 'string' doesn't convert to 'int' implicitly
32:10: error: expected '{', found ':='
37:10: error: expected '{', found ':='
38:20: error: expected '{', found ':='
38:57: error: a value of type 'string' doesn't convert to 'int' implicitly
40:14: error: expected '{', found 'return'
40:42: error: a value of type 'string' doesn't convert to 'int' implicitly
42:17: error: unknown identifier 'z'
43:18: error: a value of type 'string' doesn't convert to 'int' implicitly
52:10: error: expected '{', found ':='
54:16: error: expected '{', found ','
59:16: error: expected '{', found ':='
60:11: error: expected ':' after the iterator's name, as in for i: 0..9
61:13: error: expected '{', found ':='
62:20: error: expected '{', found ':='
64:19: error: unknown identifier 'z'
65:19: error: unknown identifier 'line'
66:19: error: unknown identifier 'kind'
67:10: error: unknown identifier 'c'
```

- [ ] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe after_an_init` and `bin\run-tests.exe --only body_recovery_init`.
Expected: `FAIL body_recovery_reads_the_block_after_an_init_statement`, its first row's dump starting `(block (error (declares x)) (error))`, the block lost; the error test gets `12:27: error: expected ';', found '{'`.

- [ ] **Step 4: Implement the search in `src/parser.cpp`**

1. `header_brace`: `inits` takes the place of `if_header` and `past_init`. It is how many `;`s may still be passed; the conditions on what follows the `;` don't change, and each one passed takes one off. `parse_if_directive` passes 1.
2. `header_brace`: with `body`, when the line ends with no `;` that ended the search and no group open (`open == 0`), and the next token is a `{`, return it. This goes after the loop only: a line with a `}` that nothing opens returns before.
3. `skip_to_header_brace` calls `header_brace(p, 2, true)`. `note_missing_brace` still passes neither.
4. Rewrite the comments of both: the `;` rule is no longer the `#if`'s alone.

- [ ] **Step 5: Implement the names**

1. `src/parser.cpp`: `declare_header_names`, called by `header_error` before it takes `p->partial`. It skips `(`s from `from`, calls `declare_names(p, error, from, p->next, -1)`, then adds each name of Decision 5's second kind. `add_declared` and `declare_names` are defined further down (`:3246`, `:3266`): declare them before it. `guessed_var`'s declaration at `:2435` then has no use.
2. `recover_for_header`: add names with `add_declared`, since `header_error` may have them already, and add the name in C's `(i = 0`: after one or more `(`, a name followed by `=`. Only after a `(`: in `for i: int = 0` that name would be `int`.
3. `src/checker.cpp`: `declare_header_names` declares each of the header's `declares` in the innermost scope, or does nothing when the header isn't an `Ast_Error`. Call it:
   - in `check_while`, after `push_scope(c, loop)`;
   - in `check_for`, in place of its loop (`might_declare` stays);
   - in `check_switch`, in a `push_scope(c, s)` around the case loop, opened only when there are names, so the cases' values see them too;
   - in `check_push_context`, between a `push_scope(c, push->block)` and `check_block`, in place of `check_scoped_block`.
4. `check_if`: when an arm's condition is an `Ast_Error` with names, `push_scope(c, branch)` and declare them before its block. Pop every scope opened so once the chain ends.
5. `src/check_generic.cpp`: `add_header_names` adds the header's `declares` to `w->names`, or nothing when the header is null or no `Ast_Error`. `names_statement` calls it for an `if`'s arms (the names stay for the later arms and the `else`), a `while`, a `push_context` and a switch (before its cases, whose values know the names too), setting `w->names.count` back after the statement, and for a `for` in place of its loop (`might_declare` stays).
6. In `body_recovery_declares_what_a_broken_statement_would` (`tests/unit/test_parser.cpp:6976`), the row `for v, i: a {` now dumps `(declares i) (declares v)`. The order means nothing.

- [ ] **Step 6: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe body_recovery`, `bin\unit-tests.exe if_condition`, `bin\run-tests.exe --only recovery`.
Expected: all PASS.

- [ ] **Step 7: Update the spec, 9.2**

In the paragraph that begins "A header with an error":

1. Replace "loses only its expression when its block's `{` follows on its line" with "loses only its expression when its block's `{` follows on its line, or begins the next".
2. Replace "A `{` inside parentheses or brackets opened before the error, which a `)` or `]` later on the line closes, and one after a `;` outside the braces opened after the error, are not the block's." with:

> A `{` inside parentheses or brackets opened before the error, which a `)` or `]` later on the line closes, is not the block's. Nor is one after a `;` outside the braces opened after the error, unless what follows that `;` starts neither a declaration nor a keyword's statement, and it is one of the first two: it then ends a statement written before the condition, as C, C++ and Go take one (`if x := f(); x > 0 {`, `for i := 0; i < 10; i += 1 {`). The names a header's statement would have declared (`x`, `i`, C's `int i = 0`) are declared in its block with no type, and in an `if`'s `else` parts; unlike a broken statement's, they hide any declaration of the name around the statement.

- [ ] **Step 8: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, no other `.err` changed. Then the same on Linux, in a WSL worktree: `./build.sh && bin/unit-tests && bin/run-tests`.

- [ ] **Step 9: Commit**

```bash
git add src/parser.cpp src/parser.h src/ast.h src/names.h src/checker.cpp src/check_generic.cpp docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/body_recovery_init.rig tests/errors/body_recovery_init.err docs/superpowers/plans/2026-12-23-header-init-statement.md
git commit -m "A statement before a header's condition is one mistake (#353)"
```

### Task 2: Messages that say what to write instead

**Files:**
- Modify: `src/parser.cpp`: `reach_header_brace` (`:1628`), `parse_if` (`:1848-1850`), `parse_while` (`:2417`), `parse_push_context` (`:2607`), `parse_for` (`:2501-2503`, and its comment)
- Modify: `src/parser.h:383` (the `for`'s messages)
- Modify: `docs/rig-spec.md`: 6.5 (`:2847`), 6.6, 6.7 (`:2883`), 9.3 (`:5491`)
- Modify: `tests/errors/body_recovery_init.rig`, `.err`; `tests/unit/test_parser.cpp`; `tests/unit/test_names.cpp`

**Interfaces:**
- Consumes: `names_declared_from`, `recover_for_header`, and Task 1's `declare_header_names`
- Produces: `static void error_header(Parser *p, s64 from, const char *keyword)`; `static bool is_c_for(Parser *p)`; `reach_header_brace(Parser *p, s64 from, bool *skipped, const char *keyword)`

- [ ] **Step 1: Change the tests**

In Task 1's unit test:

| Rows | New message |
|---|---|
| each `if` with `x := f()` outside parentheses | `2:10: 'if' takes only a condition; declare 'x' before it` |
| the `else if a, b := f()` | `2:27: 'if' takes only a condition; declare 'a' before it` |
| `for ;; {`, and the five `for (` rows | `2:9: 'for' goes over a range or a sequence, as in for i: 0..9` |

The others stay: `if x: int = 1`, `while x = f()`, `push_context c := d`, `if (x := f(); ...`, `for i := 0`, `for i: int = 0`. New rows: C's `for` with its `)` missing (the block is read), the four of Review Focus 5, and an `if` and a `while` alone on their line above `x := f();` (`expected '{', found ':='`). After the rows, a token the lexer refused where the header's expression stops: `for (@ i = 0; ...` and `for (i @ = 0; ...` give the lexer's message alone, while `for (char c = 'a'; ...` gives the `for`'s too. In `tests/unit/test_names.cpp`, `a_broken_headers_names_are_visible_from_its_end` gets the new messages too, at 2:10, 4:16, 9:13 and 11:10.

Append to `tests/errors/body_recovery_init.rig`, after a blank line:

```rig
// C's own for says what a for takes instead, once, wherever its '{' is.
c_fors :: (n: int) {
    for (int i = 0; i < n; i++) {
        print("{}\n", i);
        a: int = "checked";
    }
    for (int i = 0; i < n; i++)
    {
        print("{}\n", i);
    }
    for ; n > 0; { b: int = "checked"; }
    for (0..n) { print("{}\n", it); }
    wrong: int = "a string";
}
```

In the `.err`, the messages at 12:10, 15:16, 27:13, 32:10, 37:10, 52:10, 54:16 and 61:13 become `'if' takes only a condition; declare 'NAME' before it`, with `x`, `y`, `kind`, `g`, `h`, `x`, `y` and `kind`, and the one at 59:16 the `while`'s, with `line`. It also gains:

```text
72:9: error: 'for' goes over a range or a sequence, as in for i: 0..9
74:18: error: a value of type 'string' doesn't convert to 'int' implicitly
76:9: error: 'for' goes over a range or a sequence, as in for i: 0..9
80:9: error: 'for' goes over a range or a sequence, as in for i: 0..9
80:29: error: a value of type 'string' doesn't convert to 'int' implicitly
81:11: error: expected ')', found '..'
82:18: error: a value of type 'string' doesn't convert to 'int' implicitly
```

- [ ] **Step 2: Run them to verify they fail**

Run: `build.bat`, `bin\unit-tests.exe after_an_init`, `bin\run-tests.exe --only body_recovery_init`.
Expected: both FAIL, the unit test's first row getting `2:10: expected '{', found ':='`.

- [ ] **Step 3: Implement**

1. `error_header`: the error of a header whose expression, from token `from`, was read whole with no `{` after it. When `keyword` isn't null, token `from` doesn't begin a line and `names_declared_from(p, from) >= 0`, it is `'KEYWORD' takes only a condition; declare 'NAME' before it` at the next token, NAME being the first name. Otherwise it is `error_expected_or_load(p, token_kind_name(TOKEN_LBRACE))`, as today. `parse_if` (its second arm only, not the `lost` one) and `reach_header_brace` call it. `parse_while` passes `"while"`, `parse_push_context` null.
2. `is_c_for`: whether the for's header, at the next token, is C's. From that token to the end of its line, none when it begins a line: true at a `;`, false at a `{`, a token the lexer refused where the header's expression would stop (first after the `(`s, or after a name there: its message is the header's), the end of the file, or a token that leaves no `(` open.
3. `parse_for`: when `is_c_for(p)`, right before the first `parse_expression`, say the message at the next token and return `recover_for_header(p, loop, from)`. When the header's `(` isn't closed on its line, go on from past its `(`s; and when `header_brace(p, 2, true)` finds no `{` from there either, from where the header ends (`skip_c_for_header`): the next line, a `}`, or a `;` a statement or a case follows.

- [ ] **Step 4: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe after_an_init`, `bin\run-tests.exe --only recovery`.
Expected: all PASS.

- [ ] **Step 5: Update the spec**

- 6.5, after "an integer is not one (...)": "A declaration can't come before it, as C++ and Go let one: `if x := f(); x > 0 {` is `'if' takes only a condition; declare 'x' before it`." 6.6 gets the same for `while`, in a clause.
- 6.7, at the end of the paragraph on the iterator: "C's `for (int i = 0; i < 10; i++) {` is `'for' goes over a range or a sequence, as in for i: 0..9`."
- 9.3, two rows after `the condition of 'if' must be a bool, not 'int'`: the first message with section 6.5, the second with 6.7.

- [ ] **Step 6: Run every test, on Windows and Linux, as in Task 1 Step 8**

- [ ] **Step 7: Commit**

```bash
git add src/parser.cpp src/parser.h docs/rig-spec.md tests/unit/test_parser.cpp tests/unit/test_names.cpp tests/errors/body_recovery_init.rig tests/errors/body_recovery_init.err docs/superpowers/plans/2026-12-23-header-init-statement.md
git commit -m "Say what to write for a C-style if or for header (#353)"
```

## Related issues

The repros of #354, #355, #356, #377, #378, #379, #382, #383 and #384 give the same messages on main and with the fix. #381's gives as many, at the same places; its first, at the init, is Task 2's `'if' takes only a condition; ...`.

## Found (on main, not fixed here)

Filed as #381 (1), #382 (2), #383 (3) and #384 (4).

1. **An init and a missing `{` end the body early.** `if x := n; x > 0` with the block's lines and a `}` under it gives `expected '{', found ':='`, `expected ';', found identifier 'n'`, and `expected identifier, found '}'` at the body's `}`.
2. **A switch on a tagged union whose value has an error** reports its cases. `if s 1 == { case Shape.rect; }` gives `expected '{', found integer literal` and then `'Shape.rect' holds a 'Rect'; make one with Shape.{rect = ...}`.
3. **An `if` and `else` without braces, as C allows,** is two messages: `if (n > 0)` / `n = 2;` / `else` / `n = 3;` gives `expected '{', found identifier 'n'` and `expected an expression, found 'else'`.
4. **A body's `#if` with an error whose `{` is on the next line, with an `else`,** says a second message at the `else`, `expected an expression, found 'else'`. Decision 4 fixes this for `if`s only.

## Settled

Both messages of Task 2 go in, as recommended. The maintainer was away and had left such choices to the recommended option; the PR lists them.

1. `if x := f(); x > 0 {` is `'if' takes only a condition; declare 'x' before it`, and a `while` the same.
2. C's `for (int i = 0; i < 10; i++) {` is `'for' goes over a range or a sequence, as in for i: 0..9`.
