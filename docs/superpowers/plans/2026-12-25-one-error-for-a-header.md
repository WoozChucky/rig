# A header's missing '{', a declaration in a type and a name too many are one error (issues #381, #403, #414, #424 and #425) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Each of these is one error, at the mistake: a statement's `{` forgotten, after a statement written before the condition too; a declaration pasted in column 1 between a type's fields; a top-level `#if` with a `(` left open or a stray `operator`; a name too many in front of a declaration. What follows is still parsed and checked. A block comment never closed has its true range in the syntax tree.

**Architecture:** The main change is to read the block of a header whose `{` is missing, where main skips it. `header_brace` already knows the `{` is missing. `block_without_brace` says where the block begins, and `parse_block` reads it with no `{`. It ends at its `}` or at a line at or left of the statement. So nothing in the block is lost, and the `else`s after it are read as any. An `if` with no braces at all that an `else` follows is still skipped. The other issues are small: two conditions relaxed (#414), one question asked where a type ends early (#403), more broken entries (#424), and the end of one token (#425).

**Tech Stack:** C++ (`src/parser.cpp`, one line in `src/checker.cpp`), the unit tests, `tests/errors`.

**Spec:** `docs/rig-spec.md` 9.2.

**Prototype:** the whole change, tests and spec included, was built against main at 0dfcc777. It isn't in the repository. The check of this plan found two walks in it that were quadratic, `closed_type_end` (Task 3) and the entries of a list's names (Task 4). The code below has both corrected: where it and the prototype differ, follow the plan. The reviews then changed Decisions 2, 3, 4, 8 and 10, which say what the rules are now. The tasks' code and tests are as first planned: Task 1's Step 6 for the `else`s, and the dumps of `if`s with no braces at all, are gone.

## Global Constraints

- A program with no syntax error gives the same output as before, and takes the same time.
- Messages keep their wording. None is new.
- Parsing stays linear in the file's size wherever it is today.
- Comments are full sentences, wrapped like their neighbours.
- Out of scope: #389. See Limits.

## Facts (main at 0dfcc777)

1. **All six issues reproduce.** #381's first message has changed since it was filed. The others are as filed.

   | Issue | The mistake | Main | Prototype |
   |---|---|---|---|
   | #381 | `if x := n; x > 0`, `y := x;`, `}` | `'if' takes only a condition; declare 'x' before it`, `expected ';', found identifier 'y'`, `expected identifier, found '}'` | the first |
   | #389 | `if n 2 { while m ] { g(); } } g();` | `expected '{', found integer literal`, `expected '::', found '('` | the same two |
   | #403 | `S :: struct {`, `a: int;`, `f :: () {}` in column 1, `}` | `expected '}', found identifier 'f'`, `expected identifier, found '}'` | the first |
   | #414 | `#if x := f(1`, then `{`, a procedure, `}` | `expected '{', found ':='`, `expected ')', found '{'`, `expected identifier, found '}'` | the first |
   | #414 | `#if true operator {`, a procedure, `}` | `expected '{', found 'operator'`, `'{' can't be overloaded; ...`, `expected identifier, found '}'` | the first |
   | #424 | `Box x :: struct { n: int; }`, `Box` used twice | `expected '::', found identifier 'x'`, `unknown type 'Box'` twice | the first |
   | #425 | a block comment never closed, over two lines | one error, and a range that ends past the end of its line | the same error, and a range that ends where the file does |

2. **Main skips the whole block of a header whose `{` is missing**, also in the plain `if n > 2` then `return 1;` then `}`. No error in that block shows until the `{` is there. Giving the block up for #381 too was tried first. About a quarter of the inputs with that mistake then lost a real error that main shows.
3. **`header_brace` answers `NO_BRACE` after any `;` it didn't pass over**, and `note_missing_brace` asks it again with no `;` allowed. So after `if x := n; x > 0` the `{` isn't known to be missing. That is the whole of #381.
4. **A type that ends early always ends at a declaration in column 1**, `p->resume`. Whether its `}` is there after all can be told from the counts `closes_to_come` keeps.
5. **A comment never closed is a `TOKEN_ERROR` whose text runs to the end of the file.** `token_end` adds its length to its column, as if it were one line. Who reads that range:

   | Reader | Main | Prototype |
   |---|---|---|
   | `bin/unit-tests --names` | rejects the program: `a node of kind 0 has no range on its file's lines from its start` | accepts it |
   | the index of `rig lsp-check`, so `rig lsp`'s outline and folding | a procedure that holds the comment has its name alone for its range: `main` is bytes 12 to 16 | bytes 12 to 57, the end of the file |
   | the diagnostic | the `/*` alone | the same |
   | `src/lsp_completion.cpp` | reads the token's text to the end of the file, and needs it so | the same |

   A string never closed has no such fault: it ends at its line, at the end of the file too.
6. **Compared with main**, on programs with a mistake put in and real errors planted elsewhere:

   | Inputs | Fewer errors | The same | As many, others | More | Lost a real error main shows |
   |---|---|---|---|---|---|
   | 40,000 generated, one mistake | 3,067 | 36,039 | 179 | 715 | 231 (0.6%) |
   | 30,000 generated, two | 4,189 | 24,491 | 322 | 998 | 348 (1.2%) |
   | 10,000 from the repository's files, one | 256 | 9,626 | 57 | 61 | 4 |
   | 8,000 from the repository's files, two | 407 | 7,461 | 62 | 69 | 7 |

   About a third of the mistakes are those of these issues, so real programs differ less often.

   - With one mistake in a generated program the prototype shows 4,022 real errors that main hides, and hides 323 that main shows. It drops 11,291 of main's false errors.
   - The real errors lost, one mistake: in a switch or an `#if` given up whole (163 inputs), or a use of the unknown name that was put in front of a declaration (68 inputs, `zz_unknown x :: 5;`). In the repository's files: three `#if`s, and one unknown type in the rest of a type passed over. See Limits.
   - "More" with one mistake is the real errors now shown. Two of the 715 also have a new syntax error: a stray `}` in a condition (`else if m && } n < 3`), and a `for` in the place of a `case`.
   - With two mistakes, 65 of the 30,000 have more syntax errors than on main. Of 40 of them read, about 30 only show the second mistake, which main hid. The others add errors that main too gives for that second mistake alone.
   - 25,000 generated programs cut short at a random place gave no crash. `--names` accepted the ranges of the 5,000 of them it was asked about.
   - The final code, with more of these issues' mistakes among the inputs: of 40,000 generated programs with one mistake, 3,488 show fewer errors, 1,141 more and 289 (0.7%) lose a real one; of 24,000 with two, 3,757, 1,223 and 351 (1.5%). All 427 losses in 68,000 inputs with one mistake were classified: Limits has them, but for 1 that also lacks another brace.

7. **Every `.rig` file in the repository** gives the same output with `rig check` and with the untrusted `rig lsp-check`, but for `tests/errors/body_recovery_braces.rig`: the same errors, and more names and scopes in its index, as blocks main skipped are read.
8. **Time**, `rig check` in seconds, release build, median of 3:

   | 10,000 of | Main | Prototype |
   |---|---|---|
   | valid procedures and types | 0.189 | 0.189 |
   | `if x := n; x > 0` with no `{` | 0.028, 5 errors: it gives up | 0.053, 10,000 errors |
   | `if n > 0` with no `{`, then two `else`s | 0.062 | 0.070 |
   | the same with no `}` either | 0.042 | 0.045 |
   | a body's `#if` with no `{`, then two `else`s | 0.052 | 0.053 |
   | `#if x := f(1` | 1.186 | 0.048 |
   | `#if true operator {` | 0.121 | 0.047 |
   | types with a procedure in column 1 | 0.113 | 0.067 |
   | one type, a procedure, then 10,000 fields | 0.045 | 0.021 |
   | types never closed | 0.058 | 0.057 |
   | `Box struct {` | 0.065 | 0.055 |
   | `Box x :: struct {` (2,000 of them) | 0.411 | 0.022 |

   Each was timed at half the count too. The first `#if` and the last line are on main. None of these forms is quadratic in the prototype, but two others were, now corrected (debug build):

   | Input | Main | Prototype | As planned here |
   |---|---|---|---|
   | the unit test `column_1_ifs_in_30000_structs_never_closed` | 0.35 s | minutes | under 1 s |
   | `a0, a1, ... := 5;`, 5,000 names and 10,000 | 0.02 s, 0.03 s | 0.61 s, 2.40 s | 0.02 s, 0.03 s |

## Decisions

1. **The block is read, not skipped.** It is what the programmer wrote and meant. It serves a `{` forgotten at the end of a header, a mistake anyone makes, on `if`, `while`, `for` and `push_context`, with or without C's or Go's statement before the condition.
2. **The next line must look like a block.** `block_without_brace` says no when:
   - the statement doesn't begin its line, or the next line isn't right of it: nothing says whose the lines are;
   - a `(`, a `[` or a literal's `{` is left open: the header may go on there;
   - a `}` that nothing on the header's line opens is on it: it is the block's own;
   - the next line starts with `case`, or the header ends with `==` or its value follows a `#complete`: a switch, read by other code;
   - an `else` with no `}` before it comes in the block, or an `else` ends a block with no `}`: C's `if` with no braces (Decision 4);
   - the next line isn't a statement (`starts_a_statement`, or `line_is_a_statement` with no `{` before its `;` but a literal's: the header goes on in `while g(n) and` then `g(2) { n += 1; }`).

   Then the header is given up with the lines right of it, as on main.
3. **Such a block ends at a line at or left of the statement.** Its `}` was forgotten with its `{`, and that is one mistake. A `}` left of the statement closes the block around, so it isn't taken. A block with neither brace is a level with no `}` to come, as a `defer`'s is (`p->defers`): counted as one that has it, it made an `else` further on look like a `}` forgotten.
4. **C's `if` with no braces is given up whole when an `else` follows, as on main.** `if (n > 0)`, `g();`, `else`, `h();` lacks two `{`s. That is one habit, and one error on main. Reading each arm's block was tried: `parse_if` had to remember that an arm had no `{`, tell an arm that lacks only that from one with a mistake of its own, and keep whatever is in the block from taking the `else`. That took some 100 lines, and an `else` or a declaration further on still got a second, false error: `expected '}'`, in 84 of 5,948 generated programs with the braces of one `if` or loop removed, and 6 lost an error main shows. Without that code 6 have a second one and none lost any. With its `}`s, each arm's missing `{` is a mistake of its own, and said.
5. **A body's `#if` is still given up whole.** Reading its block would check the other system's code. It now also stops at an `else` that begins its line, so `recover_statement` can pass the `else`'s own block. Before, an `else` with its `{` on the next line gave a second error.
6. **A `{` that begins a line is the block's, even with a `(` left open (#414).** No expression has a `{` at the start of a line inside parentheses but a literal's, right after its `.`: the header's line goes on there. An open `{` still stops the search: a literal's or another statement's.
7. **`operator {` isn't an operator's declaration (#414).** `operator_at` says so for every caller.
8. **The rest of a type is passed over only when it surely is the type's (#403).** All must hold: the `}`s to come are enough; no other declaration or line in column 1 comes before the type's `}`, in a block of the declaration's either, but one that starts with a `{` or a `}`; that `}` is in the column of the line the type begins on; no other declaration, indented or on the declaration's line, comes before it (`IDENT ::` but for an enum's member with its value, an operator's, an `#if`), as its errors would be hidden and its uses unknown. #403 says why a looser rule isn't safe. The declaration is read first, then the rest is passed over.
9. **Every name in front of the declared one is kept (#424), when there are only names.** Nobody can tell whether `Box x :: struct` meant `Box` or `x`, and a false `unknown type 'Box'` at every use is the fault to remove. What each text gives:

   | Text | Kept |
   |---|---|
   | `Box x :: struct {`, `f x :: ()` | both names |
   | `a, b := 5;` | both |
   | `Box : struct`, `Box = struct` | `Box`, as on main |
   | `Box struct {`, `Box {`, `f -> int {` | the name. Main keeps none |
   | `export main :: () {` | `main` alone: what was meant is plain |
   | `print("x");` | none: it is a call |
   | `x = 5;` | `x`, as on main |

10. **A kept name that is only a guess gives way to an import's.** `Table t = 5;` is C's way to declare `t`. With `Table` from a module, the module's `Table` stays, and its uses are still checked. `Ast_Proc.is_guess` says so, and `check_top_level_name` asks it: a guess is the answer only when no import of the use's file has the name, whichever scope or file the guess is in.
11. **#425 is fixed in `token_end`, not in the lexer.** Completion relies on the comment's text as it is.
12. **#389 is left out.** See Limits.

## Limits

- **#389.** Its example has two mistakes and shows two errors. A rule for it was written and removed. It took some 20 lines in `statement_end`, served only a stray `)` or `]` in a second header on the same line, and the count of errors stayed two.
- **A switch whose `{` is missing, and an `#if` whose `{` is missing or whose condition is broken, are given up whole**, as main does without a `;` or a `(`. For the forms of #381 and #414, main read some of what follows by accident, among its false errors, and showed real errors there. These are the real errors lost: see the comparison. They show once the mistake is fixed.
- **The rest of a type passed over isn't checked** (#403), nor are the type's uses, as it is broken. Main read some of its fields as globals.
- **A kept name hides its uses.** `zz x :: 5;` says nothing about an unknown `zz` elsewhere until the declaration is fixed. `export greet ::` keeps `export`.
- **One line:** `if x := n; x > 0 return;` gives what it gave: two or three errors.
- **A header that goes on after the line it failed on, or with a `(` or a literal's `{` left open,** has its block skipped, as on main. One that failed on its last line has it read.
- **A type with two declarations**, one in column 1 and another anywhere, or one before a line of its own in column 1 (a statement of the pasted procedure's, not indented), gives a second error at its `}`, as on main.
- **An `if` with no braces at all that an `else` follows** has its blocks skipped, as on main. With a statement before its condition too (`if x := f(); x > 0`, `g(x);`, `else`, `h();`) main read them, among its false errors, and showed real errors there.
- **A `}` indented as the block's statements are** (Whitesmiths' or Ratliff's style): after a header with neither brace, the `}` of the block around is at the header's column and is taken for its own. An `else` or a declaration after it is then a second error, or the body lacks its `}`, which hides real errors (2 of 68,000). Main took it so too, with one error before an `else`, but not after a header with a `;`, where it gave two.

## Review Focus

1. The end of the file, and code that relied on the next token being the block's `{`. Fuzzing crashed the prototype twice: in `block_without_brace` with `TOKEN_EOF` next, and in `declare_header_names`, which ran on into the block and past the end. It also declared names of the block's as the header's. The tests hold all three. Look for a third such place: every use of `header_error` and `skip_to_header_brace`.
2. `p->block_at` is set only by `skip_to_header_brace` and cleared by the `parse_block` that reads the block. `reach_header_brace` compares it with `p->next`. No path may leave it set.
3. `parse_block_rest` with `left`: a `}` that begins a line left of the statement isn't consumed.
4. `header_brace`'s last lines. In a body, a line that ends with a `;` still ends the statement (`NO_BRACE`). An open `{` is `BRACE_MISSING`, as on main.
5. `closed_type_end` scans on from the declaration, to the next line in column 1 at most, whatever is open there. It must stay so, or a file of broken types is quadratic: the prototype went on past such a line inside braces, and `column_1_ifs_in_30000_structs_never_closed` took minutes.
6. `only_names_before` and `main`: a test of today (`export main ::`) says that a program with that line has no other error.
7. `p->block_closed` goes with `p->block_at`: whether the block has its `}`.

---

### Task 1: Read the block of a header with no '{' (#381)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write the tests.** In `body_recovery_finds_the_block_of_a_header_missing_its_brace`, whose bodies start at line 2, column 5, and whose indented lines are at column 9. The dump of each case is `(block X (var y _ (int 2)))`, as each ends with `y := 2;`.

| Body | X | Errors |
|---|---|---|
| `if n > 2` / `return 1;` / `}` | `(if (error) (block (return (int 1))))` | `3:9: expected '{', found 'return'` |
| `if n >` / `return 1;` / `}` | `(if (error (name n)) (block (return (int 1))))` | `3:9: expected an expression, found 'return'` |
| `while n > 0` / `n -= 1;` / `}` | `(while (error) (block (assign -= (name n) (int 1))))` | `3:9: expected '{', found identifier 'n'` |
| `push_context c` / `g();` / `}` | `(push_context (error) (block (call g)))` | `3:9: expected '{', found identifier 'g'` |
| `if n > 0 {` / `} else` / `g();` / `}` | `(if (binary > (name n) (int 0)) (block) (if (error) (block (call g))))` | `4:9: expected '{', found identifier 'g'` |
| `if x := f(); x > 0` / `g(x);` / `}` | `(if (error (declares x)) (block (call g (name x))))` | `2:10: 'if' takes only a condition; declare 'x' before it` |
| `for i := 0; i < 9; i += 1` / `g(i);` / `}` | `(for it (error (declares i)) (block (call g (name i))))` | `2:11: expected ':' after the iterator's name, as in for i: 0..9` |
| `if *n = 4` / `a, x = f();` / `}` | `(if (error) (block (assign = ((name a) (name x)) (call f))))`: the error declares no name | `2:11: expected '{', found '='` |
| `if n > 2` / `g();` / `} else if m {` / `h();` / `} else {` / `}` | `(if (error) (block (call g)) (if (name m) (block (call h)) (block)))` | `3:9: expected '{', found identifier 'g'` |
| the same, each `}`, `else` and `{` on a line of its own | the same | the same |
| `#if x := 1; A` / `x := 1;` / `}` | `(error (declares x) (might_declare))` | `2:11: expected '{', found ':='` |
| `#if A` / `g();` / `}` / `else #if B` / `{` / `}` / `else` / `{` / `}` | `(error (might_declare))` | `3:9: expected '{', found identifier 'g'` |
| `if n > 2` / `g();`, no `}` | `(if (error) (block (call g)))` | `3:9: expected '{', found identifier 'g'` |
| `while m {` / `if n > 2` / `g();` (column 13) / `}` (column 5) | `(while (name m) (block (if (error) (block (call g)))))` | `4:13: expected '{', found identifier 'g'` |
| `while f(1` / `g();` / `}` | `(error)` | `3:9: expected ')', found identifier 'g'` |
| `if n > 2 g(1);` | `(error)` | `2:14: expected '{', found identifier 'g'` |

    The two cases after them, a switch and an `#if` with no `;`, stay as they are. `if n > 2` / `x := 1;` / `}` alone gives `(block (if (error) (block (var x _ (int 1)))))`. After the table, three whole files whose end comes early: `f :: () {\n    if n == /* 1 {\n` gives `(proc f (params) (block (error (name n))))`, `f :: () {\n    if n > 1 2\n        ` gives `(proc f (params) (block (error)))`, and `f :: () {\n    while n = 3\n        if n == /* a\n` gives `(proc f (params) (block (while (error) (block (error (name n))))))`.
  - These cases of other tests now keep the block. Only the dumps change; the errors stay:

| Body | New dump |
|---|---|
| `if x { g(); } else if a +` / `return;` | `(block (if (name x) (block (call g)) (if (error (name a)) (block (return)))))` |
| `for i: 0..n` / `g(i);` / `}` / `h();` | `(block (for i (error) (block (call g (name i)))) (call h))` |
| `if n > 2` / `g();` / `}` / `else {` / `g();` / `}` / `h();` | `(block (if (error) (block (call g)) (block (call g))) (call h))` |
| `for (int i = 0; i < 9; i++)` / `g(i);` / `}` / `y := 2;` | `(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))` |
| `for ; n > 0;` / `g();` / `}` / `y := 2;` | `(block (for it (error) (block (call g))) (var y _ (int 2)))` |
| `if n > 0 g(n` / `{ g(q); }` / `y := 2;` | `(block (if (error) (block (call g (name q)))) (var y _ (int 2)))` |
| `if (n > 0)` / `g();` / `else` / `h();` / `b := 3;` | `(block (if (error) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))` |
| `defer if (n > 1)` / `g();` / `else if x` / `h();` / `else {` / `h();` / `}` / `b := 3;` | `(block (defer (if (error) (block (call g)) (if (error) (block (call h)) (block (call h))))) (var b _ (int 3)))` |

- [ ] **Step 2: Run them:** `bin/unit-tests body_recovery`. Expected on main's code: fails, with `(block (error) (var y _ (int 2)))` for the first case, and three errors for `if x := f(); x > 0`.
- [ ] **Step 3: What `header_brace` answers.** It counts the braces open among `open` in `braces`. Its end becomes:

```cpp
    if (!ended && braces == 0 && p->tokens[i].kind == TOKEN_LBRACE) return i;
    if (p->statement >= 0 && open == 0 && p->tokens[i - 1].kind == TOKEN_SEMICOLON) ended = true;
    return ended || braces > 0 ? NO_BRACE : BRACE_MISSING;
```

  `braces == 0` for `open == 0` is #414's half of it (Task 2). `note_missing_brace(p, brace)` takes the answer its caller has, and no longer asks. `parse_if_directive`'s call for a `{` missing after a whole condition passes `header_brace(p)`.
- [ ] **Step 4: Where the block begins.** After `note_missing_brace`:

```cpp
static s64 block_without_brace(Parser *p, s64 from) {
    if (p->statement < 0 || !begins_line(p, p->statement)) return -1;
    if (is_directive(&p->tokens[from - 1], "complete")) return -1;  // the header's keyword at least is before it
    s64 groups = 0;  // the header's still open
    s64 i = from;
    for (; p->tokens[i].kind != TOKEN_EOF && (i < p->next || !begins_line(p, i)); i++) {
        Token_Kind kind = p->tokens[i].kind;
        if (kind == TOKEN_LPAREN || kind == TOKEN_LBRACKET) groups++;
        if ((kind == TOKEN_RPAREN || kind == TOKEN_RBRACKET) && groups > 0) groups--;
    }
    Token_Kind first = p->tokens[i].kind;
    if (first == TOKEN_EOF || first == TOKEN_CASE || first == TOKEN_LBRACE || first == TOKEN_SEMICOLON) return -1;
    bool block = groups == 0 && p->tokens[i].pos.col > p->tokens[p->statement].pos.col &&
                 p->tokens[i - 1].kind != TOKEN_EQUAL_EQUAL &&
                 (starts_a_statement(p, i) || line_is_a_statement(p, i));
    return block ? i : -1;
}
```

  `skip_to_header_brace` asks `block_without_brace` when `brace == BRACE_MISSING`, before it gives the statement up, and with an answer sets `p->block_at = brace = block`. `line_is_a_statement` is defined further down, so it needs a declaration before `block_without_brace`. `Parser.block_at` is a new field, -1 with none, set in `parse_into` too. `reach_header_brace` returns true when `p->next == p->block_at`.

  `declare_header_names` looks for the header's first `;` or `{` and relied on finding one. Both its loops now stop at `p->next`, where the block begins. So do the names `recover_for_header` reads after the header's first (`for i: n` then `g(n);`, `for v,` then `a, b = f();`), which the prototype took from the block.
- [ ] **Step 5: Read it.** `parse_block`:

```cpp
    bool missing = p->next == p->block_at;
    p->block_at = -1;
    Token *open = missing ? peek(p) : expect(p, TOKEN_LBRACE);
```

  and it passes `missing ? p->tokens[p->statement].pos.col : 0` to `parse_block_rest(p, open, left)`, which passes it on to `parse_statements` (a last parameter, `s32 left = 0`). There, after the test for a `case`:

```cpp
        if (left > 0 && begins_line(p, p->next) && peek(p)->pos.col <= left) break;
```

  In `parse_block_rest` a `}` that begins a line left of `left` isn't consumed.
- [ ] **Step 6: The elses.** In `parse_if`, `bool unbraced = false;` beside `lost`. After an arm's condition, `unbraced |= p->next == p->block_at;`. With it set, the two errors for a missing `{` are said only when more than the `{` is wrong: for a lost `if`, `if (!unbraced || header_brace(p, 2, true) >= 0)`, and otherwise `error_header(p, from, "if");` unless the arm's block is next, on lines of its own or on this one. In `statement_end`, before the test for a `}`:

```cpp
            } else if (missing && unindented && line && t->kind == TOKEN_ELSE) {
                break;  // passed by itself, as any else after it (recover_statement)
```

- [ ] **Step 7: Correct the comments** that say the old rule: `header_brace`'s, `note_missing_brace`'s, `skip_to_header_brace`'s, `reach_header_brace`'s last sentence, `parse_if`'s on a block without its `{`, `recover_for_header`'s last sentence, `statement_end`'s on the lines right of the statement, and those of `parse_block`, `parse_block_rest` and `parse_statements`.
- [ ] **Step 8: Build and run** `bin/unit-tests pars`. Expected: 0 failed.
- [ ] **Step 9: Commit:** "Read the block of a header with no '{' (#381)" (45 characters).

### Task 2: A top-level #if's '{' (#414)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write `top_level_if_with_a_broken_condition_and_its_brace`**, two whole files, each with `h :: () { }` after the `#if` and the dump `(broken)` then `(proc h (params) (block))`:

| File | Errors |
|---|---|
| `#if x := f(1` / `{` / `f :: () { }` / `}` | `1:7: expected '{', found ':='` |
| `#if A operator {` / `f :: () { }` / `}` | `1:7: expected '{', found 'operator'` |

- [ ] **Step 2: Run it:** `bin/unit-tests top_level_if_with`. Expected on main's code: fails, with three errors for each. After Task 1 only the second still does.
- [ ] **Step 3: `operator_at`** ends with:

```cpp
    Token_Kind after = p->tokens[i + 1].kind;  // a token follows: the last is TOKEN_EOF
    return !after_a_name(after) && after != TOKEN_LBRACE;
```

- [ ] **Step 4: Build and run** `bin/unit-tests pars`. Expected: 0 failed.
- [ ] **Step 5: Commit:** "Find a broken top-level #if's '{' (#414)" (40 characters).

### Task 3: A declaration in column 1 inside a type (#403)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write `a_declaration_in_column_1_inside_a_type`:**

| File | Errors | Dump |
|---|---|---|
| `S :: struct {` / `a: int;` / `f :: () { g(); }` / `b: int;` / `}` / `h :: () { }` | `3:1: expected '}', found identifier 'f'` | `(broken S)`, `(proc f ...)`, `(proc h ...)` |
| in `#if A {`: `E :: enum {` / `X;` / `#run g();` in column 1 / `Y;` / `}` / `h :: () { }` | `4:1: expected '}', found directive` | `(#if (name A) (block (broken E) (run (call g)) (proc h (params) (block))))` |
| `#if A {` / `S :: struct {` / `a: int;` / `f :: () { }` / `}` / `h :: () { }`, one `}` missing | `4:1: expected '}', found identifier 'f'` | the `}` is the branch's: `h` is outside the `#if` |
| `S :: struct {` / `f :: () { }` / `h :: () { }` / `}` | `2:1: expected '}', found identifier 'f'` and `4:1: expected identifier, found '}'` | as on main |

- [ ] **Step 2: Run it:** `bin/unit-tests a_declaration_in_column_1`. Expected: fails with `expected identifier, found '}'` as a second error in the first case.
- [ ] **Step 3: The question**, before `parse_top_level_declaration`:

```cpp
static s64 closed_type_end(Parser *p, s32 col) {
    if (closes_to_come(p) < p->branches + 1) return -1;
    s64 depth = 0;
    for (s64 i = p->next + 1;; i++) {
        Token *t = &p->tokens[i];
        bool brace = t->kind == TOKEN_LBRACE || t->kind == TOKEN_RBRACE;
        if (t->kind == TOKEN_EOF || (t->pos.col == 1 && !brace)) return -1;
        if (t->kind == TOKEN_LBRACE) depth++;
        if (t->kind == TOKEN_RBRACE && --depth < 0) return begins_line(p, i) && t->pos.col == col ? i : -1;
    }
}
```

  A declaration only the top level has is in column 1 (`declaration_at`), so the test of the column finds it too. The test must hold at any `depth` (Review Focus 5).
- [ ] **Step 4: Use it.** `parse_top_level_declaration` becomes `read_top_level_declaration`. Where that one resumes at `p->resume`, after `p->next = p->resume;`, it sets `p->type_end = closed_type_end(p, line_column(p, start));`, a new field, -1 for none, in `parse_into` too. A new `parse_top_level_declaration` around it passes over the rest:

```cpp
static void parse_top_level_declaration(Parser *p, Array<Ast *> *into) {
    s64 type_end = p->type_end;
    p->type_end = -1;
    read_top_level_declaration(p, into);
    if (p->next <= type_end) resume_after_stray_tokens(p, p->next, type_end + 1);
}
```

- [ ] **Step 5: Build and run** `bin/unit-tests pars`. Expected: 0 failed, in a few seconds. `bin/unit-tests column_1_ifs_in_30000` alone takes under a second.
- [ ] **Step 6: Commit:** "Pass over a type closed after a declaration (#403)" (50 characters).

### Task 4: A name too many (#424)

**Files:**
- Modify: `src/parser.cpp`, `src/ast.h`, `src/checker.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write the tests**, in `a_broken_global_keeps_its_name`, with `check_source`:

| File | Errors |
|---|---|
| `Box x :: struct { n: int; }` / `f y :: (b: Box) { }` / `a, b, c := 5;` / `main :: () { v: Box; f(v); a = b; }` | `1:5: expected '::', found identifier 'x'`, `2:3: expected '::', found identifier 'y'`, `3:2: expected '::', found ','` |
| `Box struct { n: int; }` / `main :: () { v: Box; }` | `1:5: expected '::', found 'struct'` |
| `Box { n: int; }` / `main :: () { v: Box; }` | `1:5: expected '::', found '{'` |
| `f -> int { return 1; }` / `main :: () { f(); }` | `1:3: expected '::', found '->'` |
| `g(1);` / `main :: () { g(2); }` | `1:2: expected '::', found '('` and `2:14: unknown identifier 'g'` |

- [ ] **Step 2: Run it:** `bin/unit-tests a_broken_global`. Expected: fails with `unknown type 'Box'`.
- [ ] **Step 3: `looks_declared`** says yes for `TOKEN_LBRACE` after the name. Its last case takes a `::`, a `struct`, `union`, `enum` or `enum_flags`, or a `->` found on the line before any `(`, `{` or `operator`.
- [ ] **Step 4: The names in front.** `Ast_Proc.is_guess`, beside `is_broken`. `broken_entry` sets it when the name is followed by another. Before `read_top_level_declaration`:

```cpp
static bool only_names_before(Parser *p, s64 start, s64 resume) {
    if (p->tokens[resume].kind != TOKEN_IDENT) return false;
    if (resume == start + 1 && string_eq(p->tokens[resume].text, str("main"))) return false;
    s64 i = start;
    while (i < resume && p->tokens[i].kind == TOKEN_IDENT) i += p->tokens[i + 1].kind == TOKEN_COMMA ? 2 : 1;
    return i == resume;
}
```

  When it says yes, each name gets a broken entry with that name, `is_guess`, its own range and the visibility in force, in place of the one entry of today. The entry is made there (`ast_new<Ast_Proc>`, `is_broken`), not by `broken_entry`: `looks_declared` would read to the end of the line for each name before a `,`, which is quadratic in a long list.
- [ ] **Step 5: An import's name comes first.** In `declare_top_level`, before a broken entry is put:

```cpp
        if (proc->is_guess && check_top_level_name(c, proc->name, proc->pos, true)) continue;
```

- [ ] **Step 6: Build and run** `bin/unit-tests pars` and `bin/unit-tests check`. Expected: 0 failed.
- [ ] **Step 7: Commit:** "Keep each name in front of a declaration (#424)" (47 characters).

### Task 5: A comment never closed (#425)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`
- Create: `tests/errors/comment_never_closed.rig` and `.err`

- [ ] **Step 1: Write `a_comment_never_closed_ends_a_range_at_the_end_of_the_file`.** `ranges_dump` allows no lexer error, so the test lexes by hand. The file `f :: () {\n    x := 1 + /* y\n}` has the range `2:5-3:2 x := 1 + /* y\n}` twice and `1:1-3:2` with the whole text once.
- [ ] **Step 2: Write `comment_never_closed.rig`**: a `main` with `n: int = "checked";`, then a block comment that isn't closed, on two lines. Expected: `6:14: error: a value of type 'string' doesn't convert to 'int' implicitly` and `9:1: error: unterminated block comment`. It earns its place because the suite runs `--names` on every program in `tests/errors`, and no program there has a token that spans lines.
- [ ] **Step 3: Run them:** `bin/unit-tests a_comment_never` and `bin/run-tests --only comment_never_closed`. Expected on main's code: the first fails; in the second `names tests/errors/comment_never_closed` fails with `a node of kind 0 has no range on its file's lines from its start: 9:1-9:40`, and the errors themselves pass.
- [ ] **Step 4: The token's end.** Before `token_end`, whose first line becomes `if (comment_never_closed(t)) return t[1].pos;`, with `TOKEN_EOF` always after it:

```cpp
static bool comment_never_closed(Token *t) {
    return t->kind == TOKEN_ERROR && t->text.count >= 2 && t->text.data[0] == '/' && t->text.data[1] == '*';
}
```

  `ends_in_comment` uses it.
- [ ] **Step 5: Build and run** both again. Expected: 0 failed.
- [ ] **Step 6: Commit:** "End an unclosed comment where the file does (#425)" (50 characters).

### Task 6: The whole, end to end

**Files:**
- Create: `tests/errors/recovery_one_mistake.rig` and `.err`
- Modify: `docs/rig-spec.md`, `src/parser.h`

- [ ] **Step 1: Write `recovery_one_mistake.rig`**: a procedure with `if x := next(); x > 0`, its block, `} else if n > 1 {` and `} else {`, then `while n > 0` and its block, no `{` on either; a struct with a procedure in column 1 between its fields; `Box x :: struct { n: int; }` and a procedure that uses `Box`. In each block, `NAME: int = "checked";`. Expected: 10 errors, 4 of syntax and 6 of type:

```
8:10: 'if' takes only a condition; declare 'x' before it
10:18: a value of type 'string' doesn't convert to 'int' implicitly
12:18: a value of type 'string' doesn't convert to 'int' implicitly
17:9: expected '{', found identifier 'e'
17:18: a value of type 'string' doesn't convert to 'int' implicitly
19:14: a value of type 'string' doesn't convert to 'int' implicitly
24:1: expected '}', found identifier 'pasted'
25:12: a value of type 'string' doesn't convert to 'int' implicitly
30:5: expected '::', found identifier 'x'
34:14: a value of type 'string' doesn't convert to 'int' implicitly
```

  Main gives 11: three false syntax errors and three false `unknown type 'Box'`, and not all of the type errors.
- [ ] **Step 2: Edit the spec** (below) and `parser.h`'s account of the recovery: the ranges, the names kept, a struct closed after all, and the header whose `{` is missing.
- [ ] **Step 3: Run both suites**, debug and release on Windows, debug on Linux. No `.err` file of today changes.
- [ ] **Step 4: Commit:** "Test and document one error for a mistake (#381)" (48 characters).

## The spec's text (9.2)

1. After "nothing more is reported about it or its uses, so one mistake gives one message.", add:

   > So does each name in front of the one declared, when there are only names there (`Box x :: struct {`, `a, b := 5;`), as any may be the one meant, but not a single name in front of `main`; such a name, or the first of `counter int = 0;`, gives way to an import's.

2. After "any `#run` in column 1 ends a struct's fields or an enum's members, which can't hold one.", add:

   > When a type's `}` follows the declaration in column 1 that ended it after all, in the column of the line the type begins on and with no other declaration between them, nor a line in column 1 but a brace's, the declaration is read and the rest of the type passed over.

3. After "any other line at or left of it ends it, its block's `}` forgotten too.", add:

   > The block is read and checked as any, and so are the `else`s after it, when the header is not a switch's or a body's `#if`'s and leaves no parenthesis, bracket or literal's brace open, its statement begins its line, and the next line is a statement (`if x := f(); x > 0` then `g(x);` and a `}`). Otherwise it is given up with the header, as is an `if` written with no braces at all that an `else` follows, C's, with its `else`s: one error.

## Release note

A forgotten `{` after an `if`, a `while` or a `for` is one error, and the block after it is checked. A declaration pasted into a struct, a word too many in front of a declaration (`Box x :: struct`) and a broken top-level `#if` are one error each too. The editor's outline is right in a file with a block comment that isn't closed.

## Settled

1. **A chain with no braces at all gives one error, not one for each arm.** `if (n > 0)`, `g();`, `else`, `h();` lacks two `{`s, from one habit. It is one error on main too. The cost: errors in its blocks show only once it has its braces, as on main.
2. **`Box x :: struct` keeps both names.** Whichever was meant, its uses give no false error. The cost: with `zz x :: 5;`, a real unknown `zz` elsewhere is said only once the declaration is fixed.
3. **#389 is left out and stays open.** Its example has two mistakes and gives two errors, and the rule tried for it didn't change that.
4. **Found on main and filed apart:** a declaration written as in C loses its name (#427), and a declaration in column 1 inside a closed body, or a constant in a closed struct, gives several errors (#428).
