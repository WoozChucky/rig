# One mistake with an else or a '}' is one error (issues #377, #378, #379, #383 and #384) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `}` forgotten before an `else`, an `else` too many, an `if` or a body's `#if` with a broken header, and a string never closed that runs over a `}`, each give one error at the mistake. The statements after it are still parsed and checked.

**Architecture:** One question decides about every `else` in a body: are the `}`s after it enough to close the blocks around it? `too_few_closes_in_body` answers it from the two counts the parser already keeps. With too few, a block ends before the `else`. When the `else` follows an inner `if`'s block, what it is followed by, and then its column, say whose it is. With enough, the `else` itself is the mistake and goes with its block. An `if` given up takes its `else`s along. `header_brace` finds a `{` beginning the next line for every header. The `}`s a string never closed ran over become tokens again, before parsing, when the file lacks them.

**Tech Stack:** C++ (`src/parser.cpp`), the unit tests, `tests/errors`.

**Spec:** `docs/rig-spec.md` 9.2.

**Prototype:** the whole change, tests and spec included, was built against main at 76d8f62a. It isn't in the repository.

## Global Constraints

- A program with no syntax error gives the same output as before, and takes the same time.
- Messages keep their wording. None is new.
- Parsing stays linear in the file's size wherever it is today.
- Comments are full sentences, wrapped like their neighbours.
- Out of scope: #381, #389, #403, #414.

## Facts (main at 76d8f62a)

1. **The five issues reproduce.** All but #377's have a type error after the mistake, which both main and the prototype show.

   | Issue | The mistake | Main | Prototype |
   |---|---|---|---|
   | #377 | `B :: "x; }` ends a top-level `#if` | the string's error and `expected '}', found end of file` | the string's |
   | #377 | `#if A { a := "x; }` in a body, `else {` on the next line | the string's and `expected '}', found identifier 'N'` | the string's |
   | #378 | `#if A {`, `if x { }` inside, its own `}` missing, `else #if B {` | `expected '{', found directive` and `expected '}'` at the statement after the chain | `expected '}', found 'else'` |
   | #378 | the same with `else {` | `expected '}'` at the statement after the chain, the wrong place | `expected '}', found 'else'` |
   | #378 | the same with a switch inside | `a switch takes no else; ...` | `expected '}', found 'else'` |
   | #379 | `#if A { a := 1; else { a := 2; } }` | `expected '}', found 'else'` and `expected identifier, found '}'` at the body's `}` | `expected an expression, found 'else'` |
   | #379 | `if x { if n == { case 1; while y { g(); else { h(); } } }` | `expected '}'` and `expected an expression` at the one `else` | `expected '}', found 'else'` |
   | #383 | `if (n > 0)`, `g();`, `else`, `h();`, C's way | `expected '{'` and `expected an expression, found 'else'` | `expected '{'` |
   | #384 | `#if OS 1`, the `{` on the next line, `} else {` | `expected '{'` and `expected an expression, found 'else'` | `expected '{'` |

2. **Main ends a then block at any `else` followed by a `{` or an `if`** (`else_of_an_if`), whatever the count of `}`s. It counts only before an `else #if`. That is the cause of #379, and of the body that ends early.
3. **Both counts exist and are linear.** `closes_to_come` counts the `}`s to the end of the file. `closes_before_declaration` counts those before the next declaration only the top level has. The first alone is fooled by a `}` too many further on, the second by nothing outside the procedure. `type_close` already uses both.
4. **`p->then_level` alone isn't the block's own level.** In `if x { while y { g(); else { h(); } }` the count is enough for the `if`'s block and one short for the `while`'s. `p->blocks - p->defers` is the innermost block's level.
5. **An unterminated string is the last token on its line**, a `TOKEN_ERROR` whose text starts with its quote. A closed string with a bad escape is a `TOKEN_ERROR` too, and anything may follow it.
6. **A body's `#if` with its `{` on the header's line is already given up whole**, "as its branches might have declared anything" (`note_missing_brace`'s comment). Only the `{` on the next line differs.

## Decisions

1. **The count comes first, the column second.** The count reads what the text has. The column decides only when the count leaves two answers: whose an `else {` is after an inner block. An `else` with every `}` there is the mistake, wherever its line begins: the prototype let its column end the block, as main does, and one mistake then gave a second error at the `}` left over.
2. **What follows the `else` decides before the column.** An `if` takes no `else #if`, an `#if` no `else if`, a switch no `else`. This holds on one line and in any indentation.
3. **An `else` in a switch's case** cuts the switch only when the count is short for the `if`'s block itself, as a switch can't take the `else`. It reuses `p->cut_at` and `p->cut_level`.
4. **An `else` that is the mistake goes with its block** and the `else`s after it. Reading the block as statements of the block around it was tried and rejected. In an `#if`'s branch it checks the other system's code, and gives false `unknown identifier` errors.
5. **An `else` after an `if` given up**, a deferred one too, is skipped by `statement_end` in its "branches" mode, through `p->keyword_missing_at`, which already means "a header given up at this `{`". No new state is needed.
6. **`}`s are given back before parsing, not while parsing.** The parser looks ahead by token index in many places, so tokens can't be added later. The pass runs only when an error was said already, in this file or in one read before it (they share `d`), so a correct program doesn't pay for it.
7. **A `}` is given back only when the file lacks it**, and never one that a `{` in the string opens. `print("{a});` with its quote forgotten keeps its text.
8. **All five issues are in.** #377 is a rule of another kind, but it is one separate function, and the `else` rules rely on the count it repairs.
9. **A switch in another's case, its own `}` forgotten,** ends at the first `case` left of its own first one, when the `}`s after it are too few: `expected '}', found 'case'`. Kept before an `else`, where main gave it up, it would otherwise have the other's cases, and the checker would say things of them that aren't so. Marking such switches, for the checker to pass over their cases, was tried and rejected: a `}` missing anywhere after a switch in the same body marks it too, which hid the switch's own errors.

## Limits

- **Errors in what is given up aren't shown until the mistake is fixed.** This now includes the block of an `else` too many, the `else`s of an `if` given up, and a body's `#if` whose `{` begins the next line. See Settled.
- **A switch in another's case, its `}` forgotten, all on one line or with the other's cases at its own column,** takes them, as on main, and the checker may say that a value is there twice, missing or of another type.
- **An `else` typed after a block that takes none, its own `}` not typed yet,** is taken for one of an `if` around it: `else {` after a switch, or `else if x {` after an `#if`'s block, says `expected '}', found 'else'`, and a second error at the outer's own `else` or, inside another `#if`, that an `#if` takes no `else if`. Main says only that a switch takes no `else`, or an `#if` no `else if`. With its `}` typed, so does this.
- **Two mistakes in one procedure** can cancel in the count, or make a `}` look missing where it isn't: 53 of 10,000 generated inputs with two mistakes got more errors, 1,561 got fewer.
- **A quote forgotten with more quotes later on its line** pairs with the next one, so the string is closed and nothing is given back: `X :: "a; } else { X :: "b"; }`.
- **An `else` too many in the middle of a line, its block on lines of its own**, still gives two errors, as on main: `if x { g(); else {`, then `h();`, `}` and `}` on lines of their own. `statement_end` takes the first `}`, left of the `else`, as the `if`'s.
- **A body's `#if` whose `else` is followed by neither a `{` nor an `#if`** isn't covered by #384: with its `{` on the next line (`} else foo`, then `{`), the block is read as one of the body's, as on main. The error is still one.
- **A `{` a string never closed ran over isn't given back.** `} else "{` leaves its `}` one too many.

## Review Focus

1. `too_few_closes_in_body` subtracts `p->branches` only for the second count: the `}`s before the next procedure close the body's blocks, not the top-level branches around it.
2. `parse_switch`'s rule for a `case` left of the switch's first: only in another switch's case, with too few `}`s after it, and only when the switch's first begins a line.
3. `recover_statement`'s loop leaves `p->keyword_missing_at` at the last `else`'s `{`. The end of the function compares it with the token the statement failed at, which comes before. The loop moves on at least one token each time.
4. `give_back_closes` runs before anything keeps a token index, and resets `p->closes`, which it made for the old tokens.
5. An `else` whose error was already said at its place is given up silently. No other token is.

---

### Task 1: Whose an else is (#378, #379)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write the tests**, after `body_recovery_ends_a_branch_at_an_else_if_directive`, each a table of body, dump and errors as that one is. `Y` stands for `b := 3;` on a line of its own after the case, which must stay the body's last statement.
  - `body_recovery_gives_an_else_to_the_if_it_fits`:

| Body | Errors |
|---|---|
| `#if A {` / `if x {` / `g();` / `}` / `else #if B {` / `h();` / `}` / Y, the else at the `#if`'s column | `6:5: expected '}', found 'else'` |
| `#if A { if x { g(); } else #if B { h(); }` | `2:27: expected '}', found 'else'` |
| the first with `if x`, `#if A` and `else if y` | `6:5: expected '}', found 'else'` |
| the first with `else {` | `6:5: expected '}', found 'else'` |
| `if x {` / `if y {` / `g();` / `}` / `} else {` / `h();` / Y, the `else` at the outer's column, after a `}` that closes the outer | `8:5: expected '}', found identifier 'b'`; the `else` is the outer `if`'s |
| the inner `if` with an `else` of its own, then `else {` at the `#if`'s column | `8:5: expected '}', found 'else'` |
| the inner chain `if y { } else if x { }`, then `else {` at the outer's column | `6:5: expected '}', found 'else'` |
| a switch inside, then `else {` | `6:5: expected '}', found 'else'` |
| `if x { if n == { case 1; g(); } else { h(); } }` | `2:37: a switch takes no else; its 'case;' runs when no case does` |
| every `}` there, the inner `if`'s `else` at the outer's column | none; the `else` is the inner `if`'s |

  - `body_recovery_counts_the_closes_before_an_else`:

| Body | Errors |
|---|---|
| `#if A { a := 1; else { a := 2; } }` | `2:21: expected an expression, found 'else'` |
| `if x { g(); else if y { h(); } else { } a := 1; }` (`a` stays declared) | `2:17: expected an expression, found 'else'` |
| `if x { while y { g(); else { h(); } } }` | `2:27: expected an expression, found 'else'` |
| `if x { while y { g(); else { h(); } }` | `2:27: expected '}', found 'else'` |
| `if x { if n == { case 1; while y { g(); else { h(); }` (the `if` takes the `else`) | `2:45: expected '}', found 'else'` |
| `if x { if n == { case 1; while y { g(); else { h(); } } }` | `2:45: expected '}', found 'else'` |
| `if x { if n == { case 1; g(); else { h(); } } }` | `2:35: expected an expression, found 'else'` |
| `#if A {` / `g(); else { h(); }` / `}`, all at column 5 | `3:10: expected an expression, found 'else'` |
| `if x {` / `g();` / `else {` / `h();` / `}` / `}`, the else and both `}` at column 5 | `4:5: expected an expression, found 'else'` |

    Two whole files after the table. `#if A { g(); else #if B { h(); }` in `f`, with a `}` too many after `g`: `2:18: expected '}', found 'else'` and `6:1: expected identifier, found '}'`. And `#if B { g(); else { h(); } }` in the first of two procedures in a top-level `#if`, every `}` there: `3:18: expected an expression, found 'else'` alone.
  - In `body_recovery_ends_a_branch_at_an_else_if_directive`, the case `#if A { while x { g(); else #if B { h(); } }` changes. It had two errors, and has one: `2:28: expected '}', found 'else'`, dump `(block (#if (name A) (block (while (name x) (block (call g))) (error))) (var b _ (int 3)))`. Its comment ("too few for the else to be the #if's") changes with it. So does the one on the first whole file after the table, "ends the branch whatever the count says": the errors stay, but now the count before the next procedure finds the `}` missing.
- [ ] **Step 2: Run them:** `bin/unit-tests body_recovery`. Expected on main's code: the two new tests and the changed one fail, for instance `got "2:21: expected '}', found 'else'\n4:1: ..."` for the first case of the second test.
- [ ] **Step 3: The questions.** Beside `parse_then_block`, with `too_few_closes_in_body` after `too_few_closes`. Three need declaring before their first use: `too_few_closes_in_body` before these questions, `line_column` beside `begins_line`'s declaration, and `closes_before_declaration` before `too_few_closes_in_body`.

```cpp
static bool too_few_closes_in_body(Parser *p, s32 open) {
    if (ends_in_comment(p, p->tokens.count - 1)) return false;
    return closes_to_come(p) < open || closes_before_declaration(p) < open - p->branches;
}

static bool arm_follows_else(Parser *p) {
    Token_Kind after = peek(p, 1)->kind;
    if (after == TOKEN_LBRACE || after == TOKEN_IF || is_directive(peek(p, 1), "if")) return true;
    s64 last = p->next;  // the last token on the else's line
    while (p->tokens[last + 1].kind != TOKEN_EOF && !begins_line(p, last + 1)) last++;
    return p->tokens[last].kind == TOKEN_LBRACE;
}

static bool else_lacks_close(Parser *p) {
    return p->then_level > 0 && arm_follows_else(p) && too_few_closes_in_body(p, p->then_level);
}

static bool else_of_an_outer_if(Parser *p, s64 first, Token *arm) {
    if (!else_lacks_close(p)) return false;
    bool directive = is_directive(&p->tokens[first], "if");
    if (directive ? peek(p, 1)->kind == TOKEN_IF : is_directive(peek(p, 1), "if")) return true;
    return peek(p)->pos.line != arm->pos.line && line_column(p, p->next) < line_column(p, first);
}
```

  Each gets a comment that says what it asks and why. The last one's says that an `else` on the arm's own line isn't asked about, so a chain on one line isn't walked back at every arm.
- [ ] **Step 4: Who asks them.**
  - `parse_if` keeps `first_at`, the chain's first token. It returns the chain when `else_of_an_outer_if(p, first_at, keyword)`, and says "a switch takes no else" only when `!else_lacks_close(p)`.
  - `parse_if_directive`: in a body, `outer` is `else_of_an_outer_if(p, first_at, directive)`. The top level keeps its own rule.
  - `block_ends_at_else` replaces `else_of_an_if`:

```cpp
static bool block_ends_at_else(Parser *p, bool in_case, s32 indent) {
    if (in_case) return else_lacks_close(p);
    if (p->then_level == 0 || !arm_follows_else(p)) return false;
    if (too_few_closes_in_body(p, p->blocks - p->defers)) return true;
    bool starts_line = begins_line(p, p->next) ||
                       (p->tokens[p->next - 1].kind == TOKEN_RBRACE && begins_line(p, p->next - 1));
    return starts_line && line_column(p, p->next) <= indent;
}
```

  - `parse_statements` asks it in a case too, and there sets `p->cut_at = p->next` and `p->cut_level = p->blocks` before it ends. An `else` whose error was said at its place (`reported_at`) isn't parsed, only recovered from.
- [ ] **Step 5: The else too many goes with its block.** In `recover_statement`:

```cpp
    bool stray = p->tokens[start].kind == TOKEN_ELSE;
    s64 end = stray ? start : statement_end(p, start, failed, in_case, close, missing >= 0);
    p->next = end;
    while (stray && peek(p)->kind == TOKEN_ELSE) {
        p->next = end + 1;
        s64 brace = header_brace(p, 0, true);
        s64 keyword_missing_at = p->keyword_missing_at;  // the statement's own, asked for below
        if (brace >= 0) p->keyword_missing_at = brace;
        end = statement_end(p, end, brace >= 0 ? brace : end, in_case, close, false);
        p->keyword_missing_at = keyword_missing_at;
        p->next = end;
    }
```

- [ ] **Step 6: Correct the comments** that say the old rule: `Parser.then_level`, `Parser.keyword_missing_at`, the one on `Parser.cut_at` and `cut_level` (an `else` in a case sets them too, in any body), `parse_if`'s on a switch's `else`, `parse_if_directive`'s on an `else` left of the chain, `parse_statements`' two on an `else` (above it and in it), `statement_end`'s on `#if`s and forgotten keywords, and `recover_statement`'s.
- [ ] **Step 7: Build and run** `bin/unit-tests pars`. Expected: 0 failed.
- [ ] **Step 8: Commit:** "Give an else to the if whose '}' is missing (#378, #379)" (56 characters).

### Task 2: What an if given up takes with it (#383, #384)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write the tests.** Each case ends with `b := 3;`, which must stay a statement of its own.
  - `body_recovery_gives_up_an_ifs_elses`:

| Body | Errors |
|---|---|
| `if (n > 0)` / `g();` / `else` / `h();` | `3:9: expected '{', found identifier 'g'` |
| `if n >` / `g();` / `else if n` / `h();` / `else` / `g();` | `3:12: expected '{', found ';'` |
| the same, the elses with their blocks, one `{` on the next line, the statements unindented | `3:12: expected '{', found ';'` |
| that `if` in `if x {`, its `}` missing, then `else {` at the outer's column | `4:16: expected '{', found ';'` and `5:5: expected '}', found 'else'` |
| that `if` and its `else` in `if x {`, then `} else {` | `4:16: expected '{', found ';'`; the outer `if` keeps its `else` |

  - `body_recovery_finds_a_directives_brace_on_the_next_line`:

| Body | Dump and errors |
|---|---|
| `#if A 1` / `{` / `a := 1;` / `} else {` / `a := 2;` / `}` | `(block (error (might_declare)) (var b _ (int 3)))`, `2:11: expected '{', found integer literal` |
| `#if A ==` with `{` and `else #if B` each on lines of their own | the same dump, `2:11: expected '{', found '=='` |
| `#if A 1; g();` / `{` / `a := 1;` / `}` | the call and the block are the body's: `(block (error (might_declare)) (call g) (block (var a _ (int 1))) (var b _ (int 3)))` |

- [ ] **Step 2: Run them:** `bin/unit-tests body_recovery`. Expected: both fail, with `expected an expression, found 'else'` as a second error.
- [ ] **Step 3: The loop in `recover_statement`** runs for an `if` and an `#if` too, but not for an `else` of an `if` around them:

```cpp
    bool is_if = p->tokens[start].kind == TOKEN_IF || is_directive(&p->tokens[start], "if");
    while (peek(p)->kind == TOKEN_ELSE &&
           (stray || (is_if && !else_of_an_outer_if(p, start, &p->tokens[start])))) {
```

- [ ] **Step 4: `header_brace`'s end** drops its condition on `body` and `p->statement`:

```cpp
    if (!ended && open == 0 && p->tokens[i].kind == TOKEN_LBRACE) return i;
```

  Correct its comment and `parse_if_directive`'s: the `{` may begin the next line in a body too.
- [ ] **Step 5: Build and run** `bin/unit-tests pars`. Expected: 0 failed.
- [ ] **Step 6: Commit:** "Give up a broken if with its elses (#383, #384)" (47 characters).

### Task 3: The '}'s a string never closed ran over (#377)

**Files:**
- Modify: `src/parser.cpp`
- Test: `tests/unit/test_parser.cpp`

- [ ] **Step 1: Write `strings_never_closed_give_back_their_closes`**, whole files through `lex_and_parse`:

| File | Errors |
|---|---|
| `if x { g("a); }` then `else { h(); }` in `f` | `2:14: unterminated string literal` |
| `#if A {` / `X :: 1;` / `Y :: "a; }` / `N :: 1;` | `3:10: unterminated string literal`; `N` is outside the `#if` |
| `#if A { X :: "a; }` / `else { X :: "b"; }` | `1:14: unterminated string literal` |
| `f :: () { if x { g("a{}); } }` / `N :: 1;` | `1:20: unterminated string literal` |
| `g("a});` in an `if` that has its `}` | `3:11: unterminated string literal` |
| `f :: () {` / `g("{});` / `N :: 1;`, the body's `}` missing | `2:7: unterminated string literal` and `3:1: expected '}', found identifier 'N'` |
| `x := "\q }" + 1;` in a body with no `}` | `2:11: unknown escape sequence '\q'` and `4:1: expected '}', found end of file` |
| `g("a); }` then `/* }` | `2:7: unterminated string literal` and `3:5: unterminated block comment` |

- [ ] **Step 2: Run it:** `bin/unit-tests strings_never`. Expected: fails with a second error, `expected '}'`, in the first four cases.
- [ ] **Step 3: Write `give_back_closes`** before `parse_into`, and call it there as `if (first > 0) give_back_closes(&p);`, where `first` is the count of messages already in `d`: the lexer's errors are among them.

```cpp
static void give_back_closes(Parser *p) {
    s64 last = p->tokens.count - 1;  // its TOKEN_EOF
    s32 open = 0;                    // the braces open before the next token
    Array<Token> tokens = {};
    s64 copied = 0;
    for (; p->next < last; p->next++) {
        Token *t = peek(p);
        if (t->kind == TOKEN_LBRACE) open++;
        if (t->kind == TOKEN_RBRACE && open > 0) open--;
        if (t->kind != TOKEN_ERROR || t->text.data[0] != '"') continue;
        if (p->next + 1 < last && !begins_line(p, p->next + 1)) continue;
        s64 inside = 0;  // the '{'s in the string open before character k
        for (s64 k = 1; k < t->text.count; k++) {
            u8 c = t->text.data[k];
            if (c == '{') inside++;
            if (c != '}' || --inside >= 0) continue;
            inside = 0;
            if (!too_few_closes(p, open)) break;
            for (; copied <= p->next; copied++) array_add(&tokens, p->tokens[copied]);
            Token close = {};
            close.kind = TOKEN_RBRACE;
            close.pos = {t->pos.file, t->pos.line, t->pos.col + (s32)k};
            close.text = string_slice(t->text, k, 1);
            array_add(&tokens, close);
            open--;
        }
    }
    p->next = 0;
    if (tokens.count == 0) return;
    for (; copied <= last; copied++) array_add(&tokens, p->tokens[copied]);
    Token *data = arena_new_array<Token>(p->arena, tokens.count);
    for (s64 i = 0; i < tokens.count; i++) data[i] = tokens[i];
    p->tokens = {data, tokens.count, tokens.count};
    p->closes = nullptr;
    array_free(&tokens);
}
```

  `ends_in_comment`'s comment says that a string "swallows no '}'": correct it.
- [ ] **Step 4: Build and run** `bin/unit-tests pars`. Expected: 229 passed, 0 failed.
- [ ] **Step 5: Commit:** "Keep the '}' an unterminated string ran over (#377)" (51 characters).

### Task 4: The whole, end to end

**Files:**
- Create: `tests/errors/body_recovery_else.rig` and `.err`
- Modify: `docs/rig-spec.md`, `src/parser.h`

- [ ] **Step 1: Write `body_recovery_else.rig`**, nine mistakes in one file, each followed by `wrong: int = "a string";`: a `}` missing before `else #if` after an `if`, before `else {` after an `#if`, and before `else {` after a switch; an `else` too many in an `#if` on one line; an `else` in a `while` in a case, one `}` missing; C's `if (n > 0)` with an `else`; `#if OS 1` with its `{` on the next line and an `else`; `name("one); }` with an `else` on the next line; and a top-level `#if` whose last line is `NAME :: "windows; }`. Expected: 18 errors, a syntax error and `a value of type 'string' doesn't convert to 'int' implicitly` for each. The syntax errors, in that order: `expected '}', found 'else'` (3 times), `expected an expression, found 'else'`, `expected '}', found 'else'`, `expected '{', found identifier 'helper'`, `expected '{', found integer literal`, `unterminated string literal` (twice). Main gives 24.
- [ ] **Step 2: Edit the spec** (below) and `parser.h`'s account of the recovery: a body's `#if` finds its `{` on the next line, an `if`'s `else`s go with it, the rule for an `else`, and the string's `}`s.
- [ ] **Step 3: Run both suites**, debug and release on Windows, debug on Linux.
- [ ] **Step 4: Commit:** "Test and document one error for an else (#378)" (46 characters).

## The spec's text (9.2)

1. In the paragraph on headers, before "A body's `#if` with an error is given up whole", add: "An `if` given up so takes the `else`s after its block with it." In the next sentence, "when its branch's `{` follows on its line" becomes "when its branch's `{` follows on its line or begins the next".
2. In the same paragraph, the sentence that starts "An `else` where a statement starts in an `if`'s block" becomes:

   > An `else` where a statement starts in the block of an `if` or an `#if`, or in a block or a switch's case inside one, followed by a `{`, an `if` or an `#if`, or ending its line with a `{`, is that block's `}` forgotten, `expected '}', found 'else'`, when the `}`s after it are too few to close the block and those around it (`#if A { a := 1; else #if B { a := 2; }`): those in the file, or those before the next declaration only the top level has in column 1, so a `}` too many further on hides none. The block ends there, as does each block it's in up to that of the `if` the `else` can belong to, which takes it. A switch lacking only its own `}` doesn't end so, as it takes no `else`. With as few `}`s, an `else` right after a block of an `if` inside may be one of an `if` around it, whose `}` was forgotten: an `if` takes no `else #if`, an `#if` no `else if` and a switch no `else`, and any other is the inner one's unless its line begins left of the line the inner one begins on. Any other `else` where a statement starts is itself the mistake, `expected an expression, found 'else'`, and is given up with its block and the `else`s after it. A `case` where a statement starts in a block inside a switch's case is that block's `}` forgotten too, `expected '}', found 'case'`, and ends the blocks up to the case's statements. With as few `}`s, a `case` left of its switch's first, which begins a line, is the case of a switch around it when there is one: `expected '}', found 'case'`, and the inner switch ends there.

3. After "an unterminated string runs to the end of its line (section 2.10), so the next line is read as the next statement.", add:

   > A `}` in that string that no `{` in it opens still closes its block, anywhere in a file, when the `}`s after it are too few to close the braces open there: `if n > 0 { print("a); }` is one error, at the quote.

Section 4.9 stays true as it is.

## Release note

Under **Fixed**, label `compiler`:

- One mistake with an `else` or a `}` now gives one error, where it gave two or three: a `}` forgotten before an `else` that follows another `if`, `#if` or switch (#378), an `else` too many (#379), C's `if (x)` with no braces and an `else` (#383), a broken `#if` with its `{` on the next line (#384), and a string with no closing quote that runs over a `}` (#377).

## Checked with the prototype

- **Suites:** Windows, debug and release each: 2228 unit tests, 1 skipped, and 3873 of `run-tests`, 5 skipped. Linux, debug: 2212 and 3844, 6 skipped. None failed.
- **Each task stands alone.** With Task 1's code only, the tests of Tasks 2 and 3 are the only ones that fail; with Tasks 1 and 2, only Task 3's.
- **Every tracked `.rig` file** (1,023) gives main's output. Left out: raylib's, whose libraries weren't there, and the two language server files that loop forever on purpose.
- **Fuzz, the repository's files.** 40,000 inputs, one mistake each, a type error after many of the statements. "Errors" are those the mistake caused.

  | | Inputs |
  |---|---|
  | The same output | 38,057 |
  | Fewer errors | 1,776 |
  | As many, others | 160 |
  | More errors | 7 |

  602 inputs show more of the real errors after the mistake, and 33 fewer. The 7 are 4 different inputs, all in `tests/errors` files, where the mistake added meets one written there on purpose.
- **Fuzz, generated bodies** (`if`, `#if`, switch, loops, `defer`, nested, in five brace styles):

  | | One mistake | Two mistakes |
  |---|---|---|
  | Inputs | 20,000 | 10,000 |
  | Fewer errors | 1,731 | 1,561 |
  | As many, others | 355 | 360 |
  | More errors | 8 | 53 |
  | More real errors shown, fewer | 751, 43 | 623, 74 |

  With one mistake, 14,302 inputs give exactly one error, 12,968 on main. The 8: an `else { }` typed in place of a block's `}` before its `else` (3), a line, a brace or an `else` whose loss or addition leaves the `}`s balanced or one over (3), and a quote typed before a `{` or a `}` (2). In 2 of them the body ends early where main's didn't.
- **A debug build** took 11,000 more inputs, some with three mistakes, with no assertion.
- **Mutations.** 20 single changes to the new rules each fail at least one unit test.
- **Time**, `rig check`, release, main then the prototype. 400,000 lines with 40,000 `#if`s and 120,000 `else`s: 0.44 s and 0.49 s at best, 0.60 s and 0.60 s in the middle of 12 runs. One `}` missing in its first procedure: 0.47 s and 0.46 s. An `else` too many in each procedure: 1.51 s and 0.62 s. A string never closed in each of 2,000 procedures: 0.32 s and 0.07 s. Chains of 50,000 arms on one line: the same.
- **Slow on main too, and unchanged:** a `}` missing in each of 20,000 procedures, and 20,000 `else`s too many on one line, both over a minute.
- **Not tested:** macOS. The change is in the parser only.

## Settled

1. **A body's `#if` with a broken condition and its `{` on the next line is given up whole (#384)**, as it already is when the `{` is on the header's line, and as at the top level. No false errors come from the other system's branch. The cost: errors inside the first branch wait until the condition is fixed, where main showed them. The other choice, to give it up whole only when an `else` follows its block, would have kept those errors, with a rule that depends on what comes after the block.
