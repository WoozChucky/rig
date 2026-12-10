# Recovery inside a procedure's body, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A syntax error inside a procedure's body loses one statement, not the procedure (issue #308, design section 1). `rig build` and `rig check` then report the syntax error and the real errors in the rest of the body, never errors the broken statement caused. On `main` today, `greet :: () { puts("Hello") }` called as `greet("everyone")` says only `expected ';', found '}'`; after this plan it also says `'greet' takes 0 arguments, but 1 was given` (`tests/errors/syntax_and_type_errors`).

**Architecture:**
- **One new node, `Ast_Error` (`AST_ERROR`).** It stands for a statement that failed to parse, and is the value of a broken declaration (`x := 1 +;`). It holds the statement's range, the expression read before the error (`foo` in `x := foo.`), and the names the statement would have declared. The checker gives it no type, which every use already accepts silently (Fact 4). So no expression tree ever holds an error operand: the broken statement is one node, and every use of what it declared sees a value with no type.
- **The parser recovers statement by statement** (`parse_statements`). A failed statement is skipped to its end (Decision 2), becomes an `Ast_Error`, or a declaration whose value is one, and the next statement is read. A body with such a statement, or with a block never closed, is marked (`Ast_Proc.syntax_error`).
- **The checker reads the mark:** no "must return" for that procedure, and it counts as having errors, so a `#run` never runs it and a generic makes no instance of it (Decision 5).
- **Three tasks.**
  1. **Statements recover** (Task 1): the node, the recovery, the broken declarations, the checker's side.
  2. **A block never closed keeps its procedure** (Task 2): where today the whole declaration is given up.
  3. **A broken `case` keeps its switch** (Task 3).

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_parser.cpp`, `tests/unit/test_checker.cpp`), error tests (`tests/errors`), Markdown spec. No runner change.

**Spec:** GitHub issue #308 (`gh issue view 308 </dev/null`), design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md` section 1 and "Settled after a builder's read", and `docs/rig-spec.md`. These change:
- 9.2 (`:5430-5444`), rewritten: its first paragraph says the compiler gives up on the declaration it was in, and the body's case becomes a paragraph of its own (Tasks 1-3);
- 7.13's last sentence about broken operators (`:4910`): an operator with a syntax error in its body is no longer given up (Task 1);
- 2.13's failed `#load` (`:309`): one in a statement skipped after its error is passed over too (Task 1);
- the sentences that say a mistake gives the declaration up where the mistake can be in a body: 2.7's "After any of these the declaration is given up" (`:180`, a misplaced directive where a value goes, a local constant's `#library`), 7.12's "Each gives the declaration up" (`:4673`), 7.13's "Each mistake gives the declaration up" (`:4910`) and 9.2's scope-directive "anywhere else the declaration is given up" (`:5444`): each says that in a body the statement is lost instead (Task 1).

Nothing else in the spec changes. 6.12's `defer x := f();` message, 4.1's local procedure messages (`:2040`) and 9.4's limits keep their words: only what follows them changes, which 9.2 says.

## Global Constraints

- **Base:** `main` at `008411ec`. Every line number below was checked there.
  - Branch `issue/308-body-recovery`, worktree `C:\dev\rig-wt\308` (WSL: `~/rig-wt/308`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-09-body-recovery.md`.
- **Unchanged:**
  - Top-level recovery: what a declaration that fails outside a body becomes, and where the top level resumes (`parser.cpp:3551-3591`, `3800-3856`).
  - Every message's words. A message may appear where it didn't, because the body it is in is no longer dropped, but no message changes its text.
  - The lexer. An unterminated string already ends at its line (spec 2.10), an unterminated block comment at the end of the file (`lexer.cpp:82-102`).
  - Lowering, the interpreter, the backend: none of them ever sees an `Ast_Error`, since a program with an error is never lowered and a body with one never runs (Decision 5).
  - The VS Code extension: it reads every diagnostic of a file already (Fact 9).
  - README and `site/`: `site/index.md:44` says syntax errors and type errors are reported together, still true.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
  - `parser.h`'s header (`:1-597`) describes every rule of the grammar and of the recovery. Each task updates the paragraphs it makes wrong (each task's Files lists them).
- **Release notes:** a list in the PR body under `## Changed`:
  - A syntax error inside a procedure's body no longer hides the rest of the procedure. The statement with the error is skipped, to its `;`, to the `}` closing its block or to the next line at or left of where it starts, and the rest of the body is checked: its other errors are reported, type errors included, and so are wrong calls of the procedure (#308).
  - Nothing the broken statement caused is reported: a variable it declared is known, with its type when one was written, and its uses say nothing more; the procedure isn't said to be missing a `return`.
  - A block whose `}` is missing no longer loses its procedure: it ends where the next top-level declaration starts, as before, and the procedure is checked.
  - A `case` with a mistake in its value keeps its statements, which are checked.
  - A header with a mistake, an `if`'s, an `else`'s, a `while`'s, a `for`'s, a switch's or a `push_context`'s, loses only its expression: its block is read and checked.
  - A `{` or a `}` forgotten no longer throws the rest of the procedure off: a header missing its `{` keeps its block, a `}` forgotten before an `else` or a `case` is `expected '}', found 'else'` there, and one forgotten in the middle of a body is reported where the next line goes back left of its block.
  - A switch whose `==` is forgotten, `if m {` followed by `case`s, is `expected '=='`, and its cases are checked.
  - A declaration whose `:=` or `:` is forgotten (`count int = 5;`, `ok true;`, `names [..]string;`) still declares its name, so its uses say nothing more.
  - A block comment never closed that runs a body, or a top-level `#if`'s branch, to the end of the file is one message, `unterminated block comment`, with no `expected '}'` after it.
  - In VS Code, the live check now shows errors in the rest of the procedure being typed.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-308` on Windows, `~/rig-scratch/cache-308` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\308`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\308\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-308"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
  - **Linux** (WSL, `~/rig-wt/308`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/308 issue/308-body-recovery`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/308 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-308
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\308\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.err` files are written with LF line endings (`.gitattributes` keeps them LF; rig on Windows writes `\r\n`, so a `.err` made by redirecting its stderr needs its `\r` taken out).
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #308` and the `## Changed` list.
  - Label `compiler` (the issue's; "Compiler" in `.github/release.yml`). Milestone `7: Tools` (the issue's).
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `008411ec`, 2026-12-09)

The probes used `C:\dev\rig\bin\rig.exe` (main's build) and a prototype: a copy of the repository without `.git`, with this plan's three tasks roughly written, built on Windows (debug). None of the probe files is in the repository: the tasks write out what they need.

1. **How a body is parsed today.** `parse_procedure_rest` reads the body with `parse_block` (`parser.cpp:2675-2682`), which reads statements with `parse_statements` (`:1837-1885`). Each `parse_` function returns null after reporting its error (`parser.cpp:3-8`). `parse_statements` returns false at the first statement that fails (`:1877-1880`), so the null travels up through every block to `parse_declaration` (`:3338-3387`). `parse_top_level_declaration` (`:3800-3856`) then keeps a broken entry, an `Ast_Proc` with `is_broken` and only its name (`broken_entry`, `:3767-3780`), and skips to the next declaration (`skip_to_next_declaration`, `:3551-3591`). The header says it: "the parser has no recovery inside a body" (`parser.h:216-221`), and the recovery paragraphs (`parser.h:559-597`). The exceptions: a misplaced `#load`, `#import` or `#scope_` directive is skipped and the body kept (`parse_statements`, `:1856-1870`, `parser.h:425-441`, `:470-472`).
2. **Where a block never closed ends.** At the end of the file, or at a declaration only the top level has, in column 1 (`starts_declaration`, `parser.cpp:1039-1048`), `parse_statements` reports `expected '}'`, takes the block to end before the run of column-1 declarations right before (`run`, `:1838-1857`), sets `p->resume` and returns false (`:1842-1849`). The declaration is given up and the top level resumes there (`:3818-3825`). `parse_switch` does the same before a `case` (`:1314-1325`) and after a `#through` (`:1346-1350`).
3. **Spec 9.2** (`docs/rig-spec.md:5430-5444`): "After a syntax error the compiler gives up on the declaration it was in and goes on at the next one, ... The declaration given up on keeps its name when the text still looks like a declaration of it, and nothing more is reported about it or its uses, so one mistake gives one message." Nothing in it is about a body but the block never closed.
4. **A value with no type is accepted silently by every use.** Probed on `main`: after `a, b := nope();` and `N :: nope2;`, every one of `a + b`, `N + 1`, `[N]int`, `for 0..N`, `if a`, `while b`, `for i: 0..a`, `for a`, `if a == { case 1; }`, `defer print(a)`, `push_context a`, `x: int = a`, `a = 5`, `a += 1`, `a.x = 1`, `a[0] = 1`, `a.*`, `*a`, `cast(int) a`, `-a`, `a(1)` and `q: Any = a` says nothing; only the two `unknown identifier`s are reported. The mechanism is the type left null: `check_var_value` (`checker.cpp:1039-1061`) gives the variable its value's type, null after an error; `check_convert` returns true for a null type (`check_expr.cpp:881-883`); `check_named` returns the variable's type (`check_expr.cpp:1206`). A failed `#run`'s value is the same (`has_failed_run`, `check_run.cpp:737-764`): it has no value, and what needs it checks `has_failed_run` before saying a value must be known (`checker.cpp:57`, `1165`, `1189`, `3379`). So an `Ast_Error` with no type needs nothing new from the expressions that use it.
5. **"Unreachable" is no error in Rig.** `reaches_end` (`checker.cpp:3601-3609`): "a statement after a return or a `while true` is never run, but isn't an error either". The only flow error is `'f' must return a value on every path, and this one reaches its end` (`checker.cpp:3701-3708`).
6. **A failed `#if` in a body** already makes every later unknown name silent: `first->failed` sets `c->lost_a_local` (`checker.cpp:2914`), which `report_undeclared` reads (`check_expr.cpp:1157`). In a generic's body the name walk has `any_field` for the same purpose (`check_generic.cpp:2953`, `2994`).
7. **What runs a body.** `walk_proc` refuses a procedure that `is_broken` or `had_errors` (`check_run.cpp:214`); `check_reached_body` returns `!proc->had_errors` (`checker.cpp:3755-3769`); `check_body` sets `had_errors` from the error count (`checker.cpp:3711`); a generic's `had_errors` from its name walk (`check_generic.cpp:3203`), and an instance of a generic with errors isn't checked (`checker.cpp:3648-3652`). A body whose statements are recovered silently reports no error during `check_body`, so without a mark a `#run` would lower and run an `Ast_Error`.
8. **Lexer errors.** A refused token is a `TOKEN_ERROR`, reported by the lexer; `error_expected` says nothing more at one (`parser.cpp:124-134`). An unterminated string runs to the end of its line, so the next line is lexed as usual; an unterminated block comment runs to the end of the file. Probed on `main`: `s := "abc;` then `y: int = "s";` reports only `unterminated string literal`, `g`'s type error in another procedure after it too. Rig has no character literal (spec 2.11).
9. **Consumers of the diagnostics.** `rig check --stdin` and `--stdin-for` run the same loader, parser and checker as `rig build` (`driver.cpp`). The VS Code extension reads every `FILE:LINE:COL: error: ...` line of a file (`editors/vscode/diagnostics.js:48-74`), and `editors/vscode/test/check.js:457-488` checks that against every `tests/errors/*.err`, so the new cases are checked there too with no change. Prototype: `RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js`, all 188 checks pass with the new `.err` files.
10. **Other walkers of a body.** `ast_dump` and `ast_clone` (`ast.cpp:244`, `859`) switch over every kind and assert at the end (`ast.cpp:1255`); so do `check_expression` (`check_expr.cpp:5190`) and `walk_names` (`check_generic.cpp:212-240`). `names_statement` (`check_generic.cpp:3090-3182`) walks a generic's body. `reach`'s statements (`check_run.cpp:380-460`) and lowering only see bodies with no errors.
11. **The prototype**, Tasks 1-3 as written below, against `main`'s tests:
    - `bin/unit-tests`: 39 tests fail, every one an expectation this plan changes (Appendix A). 37 are in `test_parser.cpp`: dumps where `(broken NAME)` becomes the procedure with its body, and message changes (Decisions 9 and 10). Two are in `test_checker.cpp`: `a_broken_main_is_still_main` (Task 1, its body is closed) and `calls_to_a_broken_procedure_are_not_reported` (Task 2).
    - `bin/run-tests`: `tests/errors/load_in_a_broken_body` and `tests/errors/syntax_and_type_errors` change, built and under `rig check`; nothing else, the spec's examples, `examples/`, the projects' `errors/` and `tests/debug` included. 1977 passed before the new cases.
    - The nine new `tests/errors` cases below give exactly the `.err` each task lists.
12. **`x := foo.` followed by a line** reads the next line's first name as the field: `x := v.` then `b := 2;` is `v.b`, then `:=`, `expected ';', found ':='` at `b`'s line (`main` and prototype agree on the message). Hence Decision 2's going back to a line the statement ran into.
13. **Prototype dumps** (`body_dump`, body on line 2): `x := foo.` gives `(block (var x _ (error (name foo))))`, `3:1: expected a field's name, found '}'`; `x := 1 +;` then `y := x;` gives `(block (var x _ (error (int 1))) (var y _ (name x)))`; `defer x := 1;` gives `(block (error (declares x)))`; `x y := 2;` gives `(block (error (declares y)))`; `#if A == {` gives `(block (error (might_declare)))`; `if (n == ) {` with `g();` inside, then `h();`, gives `(block (error (name n)) (call h))`.

## Decisions

1. **One node, and no error operands.**
   - `Ast_Error` (`AST_ERROR`, after `AST_LIBRARY` in `ast.h:43-99`) is either a statement of a block, or the `value` of an `Ast_Var`, `Ast_Const` or `Ast_Multi_Var` whose statement failed, or (Task 3) the `value` of an `Ast_Case` whose value failed. Nothing else holds one.
   - Its fields: `Position end` (the last token skipped), `Ast *partial` (the expression read before the error: the operand of a `.` with no name after it, or the left operand of a binary operator with none after it; the innermost one when several), `Array<Ast_Var *> declares` and `bool might_declare` (Decision 4).
   - `check_expression` gives it no type and says nothing (Fact 4). So "an expression whose operand is an error node is not checked further" holds by construction: the statement holding the error is the node itself, and a use of what it declared sees a value with no type.
   - **`partial` is kept, never checked or walked.** Checking it could run a `#run` inside a statement already reported, or say a second error about one statement (`x := undeclared.`: the issue reports one per statement). Completion (#314) types it when it needs `foo`'s type; the tree keeps `foo` for it now. When the recovery goes back to an earlier line (Decision 2), `partial` is dropped: it may hold tokens of the line read again.
   - A dump is `(error)`, `(error PARTIAL)`, then ` (declares NAME)` for each declared name and ` (might_declare)`.
2. **Where a broken statement ends** (`statement_end`). Counting from the statement's first token the braces it opens, and its parentheses and brackets together ("groups"):
   - **Before the failure, a line the statement ran into** ends it, when that line's first token is at or left of the statement's first token, outside the braces it opened, and starts a declaration (`IDENT ':'`, `':='`, `'::'`, or `IDENT {',' IDENT} ':='`) or a keyword's statement (`return`, `if`, `while`, `for`, `break`, `continue`, `defer`, `push_context`, `#if`). The parser goes back there (Fact 12). Any other line is not gone back to: `x := a.` then `b c;` at the same indent is one statement, read as a.b and failed at c.
   - **From the failure on,** whichever comes first:
     - the token after a `;` outside its braces and groups;
     - the `}` that closes the block (a `}` its braces don't open), whatever groups are open;
     - a `case` or `#through` outside its braces, in a switch's case;
     - the first token of a line at or left of the statement's first token, outside its braces, but a `)`, a `]` or an `else`, which go on with what came before; groups don't count, as at the top level (`skip_to_next_declaration`'s rule, `parser.cpp:3543-3545`: a call's or a value's parentheses left open don't count, `count_open`);
     - the end of the file.
   - At least one token is skipped. A `#load` or `#import` skipped names a file the program then lacks (`p->lost_a_file`), as the top level's skipping does.
3. **A broken declaration declares its names** (Task 1). The statement's first tokens decide:
   - `IDENT ':'` or `IDENT ':='`: an `Ast_Var`, its `type_expr` the type written when `parse_variable` read it whole before the error, its `value` the `Ast_Error`. `x: Vec2 = ;` keeps `Vec2`, so `x.z` is still `'Vec2' has no field 'z'`.
   - `IDENT '::'`: an `Ast_Const`, its `value` the `Ast_Error`, its `end` the error's. A local procedure, struct, union or enum (`parse_local_declaration`, `:1162-1186`) is this case: its braces are skipped with it and its name has no type, so `helper();` and `p: Point;` say nothing more.
   - `IDENT {',' IDENT} ':='`: an `Ast_Multi_Var`, each name an `Ast_Var`, its `value` the `Ast_Error`.
4. **What any other broken statement declares.**
   - Every name followed by `:`, `:=` or `::` among its tokens, outside its braces and groups, with the names before a `:=` in a list (`a, b :=`), is in `declares`, as an `Ast_Var` with no type; but none in a `for`'s header, whose iterator is the loop's. So `defer x := 1;` (refused, spec 6.12) still declares `x`, and so does `x y := 2;` `y`. The checker declares each where the statement is.
   - One that starts with `#if` has `might_declare`: its branches might have declared anything a body's `#if` declares, so the checker sets `lost_a_local` (Fact 6), and a generic's name walk sets `any_field`.
5. **A procedure with a syntax error** (`Ast_Proc.syntax_error`, set by the parser for a body, a `#modify` block's or a top-level `#run { }`'s in which a statement failed or a block was never closed):
   - `check_body` reports no missing `return` for it (`checker.cpp:3701`).
   - `check_body` and `check_generic_names` set `had_errors` for it, so a `#run` reaching it doesn't run (Fact 7), and what needs the `#run`'s value says nothing more (`has_failed_run`); a generic with one makes no instance whose errors would be its own again.
   - Rig reports no unreachable code (Fact 5), so nothing else is suppressed.
   - The good statements of such a body are checked as any, so an expression `#run` in one of them runs while checking, as in a body with a type error elsewhere (spec 7.8). Before this plan such a body was never checked, so its `#run`s never ran.
6. **A block never closed keeps its procedure** (Task 2). Where `parse_statements` reports `expected '}'` (Fact 2), it keeps the statements before the column-1 run (dropping those of the run, which the top level reads again), sets `p->resume`, counts the error (`p->recovered`) and returns true. Every enclosing `parse_statements`, `parse_switch` and the body's callers stop where they are, reading no `}`; the block's `end` is the token it ends before; `parse_top_level_declaration` keeps the declaration and resumes at `p->resume`. This is "a block missing its `}` ends where the top-level recovery already ends one", with the procedure checked. Its signature is now known, so its calls are checked, as Task 1 already does for a body whose `}` is there (`syntax_and_type_errors`' `'greet' takes 0 arguments, but 1 was given`, a real error that the broken entry hid: `greet`'s body is closed, so that is Task 1's). A struct's fields never closed still give the struct up (unchanged).
7. **A broken `case` keeps its switch** (Task 3). A `case` whose value or `;` fails is skipped with `statement_end` (Decision 2, in a case) and gets an `Ast_Error` as its value; its statements are read after it. The checker gives that value no type, so the switch says nothing of values it doesn't cover (a `#complete` enum's, `checker.cpp:3401-3427`, `cases_fine` false), and a tagged union's switch takes it as no member, silently (`checker.cpp:3187`). The other `parse_switch` errors (`expected 'case'` before the first, the `#through` ones) still give the switch up, as a statement.
8. **One message a place.** A statement read again can say a mistake again: after the recovery goes back to a line (Decision 2), and when a column-1 statement that failed in a body never closed is read again at the top level (`main :: () {` then `counter := 1 2;` in column 1 then `f :: () {}`). `parse_into` withdraws every message it added at the place of one it added before (`diag_withdraw`, `diag.cpp`). Prototype: `counter := 1 2;` says `3:14: expected ';', found integer literal` once, with `3:1: expected '}', found identifier 'counter'`.
9. **What the recovery gets wrong, accepted.** Each is a mistake whose braces or brackets don't balance; the rules above read them as written:
   - `#if A }` (a `}` typed for `{`): that `}` closes the body, so the body's own `}` is stray at the top level: `2:11: expected '{', found '}'` and `3:1: expected identifier, found '}'` (`parse_if_directive_errors`, `test_parser.cpp:3577-3578`).
   - `x := .{[1}, 2};` (a `}` typed for `]`): the second `}` closes the body, and the `;` after it is stray: `2:14: expected ']', found '}'` and `2:19: expected identifier, found ';'` (`parses_types_where_values_go`, `:4680-4681`).
   - A procedure's body on one line with a `(` left open, `f :: () { print("a" }`: the `}` closes the body, one message. Counting groups for `}` too would fix the second case above and break this one, which is the likelier while typing.
   - Real errors inside the broken statement itself, before its error, are not reported (`x := undeclared.` says only the syntax error): one message a statement, as the design says.
10. **New messages that are real errors**, which the dropped body hid:
    - A `#load` or `#import` in a body after a broken statement is `#load can only be at the top level` (`parse_load_inside_a_broken_body`, `parse_import_misplaced`, `tests/errors/load_in_a_broken_body`).
    - A body really never closed, ended by `#run {` or an `#if` in column 1 after a broken statement, is `expected '}'` there (`parse_run_after_a_body_never_closed`, `parse_if_directive_in_column_1_resumes`).
    - A procedure whose body has a syntax error (Task 1) or was never closed (Task 2) is kept, so its signature is checked, and its calls against it (Task 1: `a_broken_main_is_still_main`, `tests/errors/syntax_and_type_errors`; Task 2: `calls_to_a_broken_procedure_are_not_reported`).

## Review Focus

1. **Knock-on errors.** Each kind of broken statement in the new `tests/errors` cases must say its syntax error and only the real errors after it. Look for a use of a name a broken statement declared that says something (a field, a call, a conversion, a `for`, a switch), and for a procedure with a syntax error said to be missing a `return`.
2. **Where a statement ends** (Decision 2). A rule that stops too early reports a second syntax error for one mistake; one that stops too late swallows real statements. Pinned by `body_recovery_ends_a_statement`'s cases and `body_recovery_lines`. In particular: the going back never goes back to the statement's own first token (no loop), and the `}` that closes the block is never consumed by a statement.
3. **Nothing runs or lowers an `Ast_Error`.** `syntax_error` must be set for every body that holds one (a procedure's, a `#modify` block's, a top-level `#run { }`'s, a generic's, an operator's), and `had_errors` with it. Pinned by `body_recovery_run` and `a_syntax_error_stops_a_run`.
4. **The column-1 run** (Fact 2) with Task 2: the statements of the run are dropped from the block before the top level reads them again, with their misplaced loads (`p->held_loads`), and nothing is said twice (Decision 8).
5. **Every walker of a body handles `AST_ERROR`** (Fact 10): `ast_dump`, `ast_clone` (a generic's body is cloned for an instance), `check_statement`, `check_expression`, `walk_names`, `names_statement`.

---

### Task 1: Statements recover

**Files:**
- Modify `src/ast.h`:
  - `Ast_Kind` (`:43-99`): `AST_ERROR` after `AST_LIBRARY`, and the header (`:3-22`): a statement or a declaration's value that failed to parse;
  - `struct Ast_Error` (Decision 1), with its comment, before `Ast_Push_Context` (`:1100`);
  - `Ast_Proc`: `bool syntax_error;` after `is_broken` (`:282`), and the struct's comment (`:227-234`): a body with a syntax error is kept, marked.
- Modify `src/ast.cpp`: `dump_bare` (`:244`, the `AST_ERROR` case after `AST_LIBRARY`'s, `:805-816`), `ast_clone` (`:859`, before the `AST_ENUM` group at `:1249`; and `syntax_error` copied with the other `Ast_Proc` fields, `:862-896`).
- Modify `src/parser.cpp`:
  - the header (`:1-8`): a failed statement in a body doesn't give the declaration up;
  - the other comments that say a statement's error gives the body or the declaration up: `report_too_deep` (`:236-240`), `parse_defer` (`:1584-1588`), `skip_misplaced_load` (`:1750-1753`), `parse_block_rest` (`:1806-1809`, "or a statement fails and the body is given up");
  - `Parser` (`:12-59`): `s64 recovered; s64 statement; Ast *partial; s64 partial_of; Ast_Type *broken_type; s64 broken_type_of;`, each commented, and their initial values in `parse_into` (`:3941`: `0, -1, nullptr, -1, nullptr, -1`);
  - `parse_postfix`'s missing field name (`:678-681`) and `parse_expression`'s missing right operand (`:884-886`) set `p->partial` (and `partial_of = p->statement`) when it is null;
  - `parse_variable` (`:1131-1133`): after the type is read, `p->broken_type`, `p->broken_type_of`;
  - new, after `parse_block_rest` (`:1826-1831`): `begins_line`, `starts_a_statement`, `statement_end`, `recover_statement` (Interfaces), with `statement_end` declared before `parse_switch` (`:1267-1268`) for Task 3;
  - `parse_statements` (`:1837-1885`);
  - new `parse_body`, used by `parse_modify` (`:2426-2430`), `parse_procedure_rest` (`:2675-2680`) and `parse_run` (`:3219-3223`);
  - `parse_into` (`:3939-3951`): Decision 8.
- Modify `src/parser.h`: `:207-221` (a too-deep statement: now that statement is lost, its names declared), `:387-400` (a deferred declaration: the procedure isn't given up), `:425-441` (a `#load` where a statement starts: "anywhere else, the declaration is given up" holds outside a body only), `:559-597` (a new paragraph on statement recovery: Decisions 2-4 and 8, and that the body's procedure is kept and marked).
- Modify `src/check_expr.cpp`: `check_expression` (`:5188-5190`): `case AST_ERROR`.
- Modify `src/checker.cpp`: `check_statement` (`:3431-3463`): `case AST_ERROR`; `check_body` (`:3701`, `:3711`), with its comment (`:3624-3638`); `check_tagged_switch` (`:3187`) for Task 3 is not here.
- Modify `src/check_generic.cpp`: `walk_names` (`:212-213`), `names_statement` (`:3180-3181`), `check_generic_names` (`:3203`).
- Modify `src/check.h:118-122` (`lost_a_local`: a broken `#if` statement sets it too).
- Modify `docs/rig-spec.md`: 9.2 (`:5440`, `:5444`), 7.13 (`:4910`), 7.12 (`:4673`), 2.13 (`:309`), 2.7 (`:180`).
- Create `tests/errors/body_recovery_{declarations,headers,defer,nested,lines,if_directive,run}.rig` and `.err`.
- Modify `tests/errors/load_in_a_broken_body.rig` (its comment) and `.err`.
- Modify `tests/errors/syntax_and_type_errors.err`: `greet`'s body is closed, its broken statement ends at its `}`, so `greet` is kept and its call checked in this task.
- Test: `tests/unit/test_parser.cpp` (new tests at the end; the Task 1 expectations of Appendix A), `tests/unit/test_checker.cpp` (new tests after `a_broken_declaration_without_a_name_might_be_main`; `a_broken_main_is_still_main`, `:228-236`, whose body is closed).

**Interfaces** (all `static` in `src/parser.cpp`):
- `bool begins_line(Parser *p, s64 i)`: token `i` is the first on its line. (Not `first_on_line`: `parser.cpp:3634` has a `Token_Kind first_on_line(Parser *, s64, s64, const Token_Kind *, s64)` already.)
- `bool starts_a_statement(Parser *p, s64 i)`: the tokens from `i` start a declaration or a keyword's statement (Decision 2's list).
- `s64 statement_end(Parser *p, s64 start, s64 failed, bool in_case)`: the token the body goes on at, for the statement that began at token `start` and failed at token `failed` (Decision 2); sets `p->lost_a_file` for a `#load` or `#import` in `[start, end)`. Always `> start`.
- `Ast *recover_statement(Parser *p, s64 start, bool in_case)`: after the statement that began at `start` failed, its error said: moves `p->next` to `statement_end`, counts `p->recovered`, and returns the `Ast_Var`, `Ast_Const`, `Ast_Multi_Var` or `Ast_Error` that stands for it (Decisions 1, 3, 4). `partial` is taken only when `p->partial_of == start` and the end isn't before `failed`; the type only when `p->broken_type_of == start`.
- `Ast_Block *parse_body(Parser *p, Ast_Proc *proc)`: `parse_block`, then `body->proc`, `proc->body_levels` (as the three callers do now) and `proc->syntax_error = p->recovered changed`.
- In `parse_statements`, around each statement: `p->statement` is the statement's first token (saved and restored, as statements nest), `p->partial` cleared; after a null, `recover_statement` unless `p->resume >= 0` (a block never closed: unchanged in this task, `return false` as today).

- [ ] **Step 1: Write the failing tests**
  - **`tests/unit/test_parser.cpp`**, at the end:
    - `TEST(body_recovery_keeps_the_statements_after_an_error)`: `body_dump` of each, the dump and the errors (Fact 13):
      - `"x := foo."` -> `(block (var x _ (error (name foo))))`, `3:1: expected a field's name, found '}'\n`;
      - `"x := 1 +;\n    y := x;"` -> `(block (var x _ (error (int 1))) (var y _ (name x)))`, `2:13: expected an expression, found ';'\n`;
      - `"x: Vec2 = ;"` -> `(block (var x Vec2 (error)))`, `2:15: expected an expression, found ';'\n`;
      - `"c :: ;"` -> `(block (const c (error)))`, `2:10: expected an expression, found ';'\n`;
      - `"a, b := ;"` -> `(block (multi-var (a b) (error)))`, `2:13: expected an expression, found ';'\n`;
      - `"x : ;"` -> `(block (var x _ (error)))`, `2:9: expected a type, found ';'\n`;
      - `"x := a.b.;"` -> `(block (var x _ (error (member (name a) b))))`, `2:14: expected a field's name, found ';'\n`.
    - `TEST(body_recovery_declares_what_a_broken_statement_would)`:
      - `"defer x := 1;"` -> `(block (error (declares x)))`, `2:11: a deferred statement can't declare anything: its block ends when it runs\n`;
      - `"x y := 2;"` -> `(block (error (declares y)))`, `2:7: expected ';', found identifier 'y'\n`;
      - `"#if A == {\n        n := 1;\n    }"` -> `(block (error (might_declare)))`, `2:11: expected '{', found '=='\n`;
      - `"for i: 0.. {\n        g(i);\n    }\n    h();"` -> `(block (error) (call h))`, `2:16: expected an expression, found '{'\n` (no `(declares i)`).
    - `TEST(body_recovery_ends_a_statement)` (Decision 2):
      - at its `;`: `"x := (1; y := 1); g();"` -> `(block (var x _ (error)) (call g))`, `2:12: expected ')', found ';'\n` (the `;` inside the parentheses doesn't end it, the one after them does: `g();` on the same line is the next statement);
      - at the next line: `"f(1;\n    g();"` -> `(block (error) (call g))`, `2:8: expected ')', found ';'\n`;
      - going back to a line it ran into: `"x := foo.\n    y := 2;"` -> `(block (var x _ (error)) (var y _ (int 2)))`, `3:7: expected ';', found ':='\n`;
      - with the braces it opened: `"if (n == ) {\n        g();\n    }\n    h();"` -> `(block (error (name n)) (call h))`, `2:14: expected an expression, found ')'\n`;
      - an `else` doesn't end it: `"if x {\n    } else y {\n    }\n    h();"` -> `(block (error) (call h))`, `3:12: expected '{', found identifier 'y'\n`;
      - at the block's `}`: `parse_src` of `"f :: () -> int {\n    x := ;\n}\n"` -> `(proc f (params) (returns int) (block (var x _ (error))))\n`, `2:10: expected an expression, found ';'\n`;
      - a skipped `#load` (the tree read with `src` and `parse`, as `parse_load_inside_a_broken_body` does, since `parse_src` returns only the dump): `"f :: () {\n    x := 1 2 #load \"a.rig\";\n}\n"` -> `2:12: expected ';', found integer literal\n` alone, `file->lost_a_file` set, `file->loads.count` 0 (the `#load` is after the error, so it is skipped unreported, and `statement_end` alone marks the file lost).
    - `TEST(body_recovery_marks_the_procedure)`, each tree read with `src` and `parse`: of `"f :: () { x := ; }\ng :: () { y := 1; }\n"`, `f`'s `syntax_error` true, `g`'s false; of `"#run { x := ; }\n"`, the run's procedure's (`file->runs[0]->proc`) true; and of `"m :: (a: $T) #modify { x := ; } {}\n"`, the `#modify` procedure's (`modify->proc`) true.
    - `TEST(body_recovery_says_one_message_a_place)` (Decision 8):
      - `parse_src` of `"f :: () {\n    x := foo(1,\n    b c);\n}\n"` gives one message, `3:7: expected ')', found identifier 'c'\n`. (Decision 2 doesn't go back to `b c);`, which starts no declaration: the `)` closes the group and the `;` after it ends the statement, so this holds without the withdrawal too.)
      - the withdrawal itself: `"main :: () {\n    x := 1;\ncounter := 1 2;\nf :: () {}\n"`, its errors sorted (`diag_sort`), are `3:1: expected '}', found identifier 'counter'\n3:14: expected ';', found integer literal\n`: the column-1 statement fails in the body (recovered), then the body is found never closed before it, and the top level reads it again, saying `3:14` a second time, which `parse_into` withdraws. This happens with Task 1 alone (the dump is Task 2's test). So does `parse_load_starting_the_next_line`'s last case (`:2554-2558`), whose misplaced `#load` is said by the failed statement and again by the body's `report_misplaced_loads`.
  - **`tests/unit/test_checker.cpp`**, after `a_broken_declaration_without_a_name_might_be_main`, each with `check_source` (`helpers.cpp`: parsed, checked, sorted; `check_errors` asserts the parse had no error) and a `main :: () {}` (else `a procedure called 'main' is needed`):
    - `TEST(a_broken_declaration_is_used_silently)`: a program whose `f :: () -> int` declares `x := 1 +;`, `v: Vec2 = ;`, `N :: ;`, then uses `x + 1`, `v.x`, `v.z`, `[N]int`, `return x;` (in statements that are no error of their own, `y := x + 1;`, `w := v.x;`): exactly the three syntax errors and `'Vec2' has no field 'z'`.
    - `TEST(a_syntax_error_says_no_missing_return)`: `f :: () -> int { x := ; }` gives only `expected an expression, found ';'`.
    - `TEST(a_syntax_error_stops_a_run)`: `f :: () -> int { x := ; return 1; }` and `N :: #run f();` and `a: [N]int;` in `main`: only the syntax error.
  - **`tests/errors`**, each `.rig` with its comment, each `.err` exactly as here (paths as the runner gives them):
    - `body_recovery_declarations.rig`:
      ```rig
      // A declaration whose statement fails to parse still declares its names
      // (spec 9.2): with the type written, or with no type, which every use
      // accepts silently. Only the syntax errors and the real type errors after
      // them are said.
      #import "Basic";

      Vec2 :: struct { x: float; y: float; }

      declarations :: () -> int {
          a := 1 +;
          b: Vec2 = ;
          c :: ;
          d, e := ;
          f : ;
          print("%\n", a + c + d + e + f);
          b.x = 2.0;
          b.z = 1.0;
          wrong: int = "a string";
      }

      main :: () {
          declarations();
      }
      ```
      ```text
      tests/errors/body_recovery_declarations.rig:10:13: error: expected an expression, found ';'
              a := 1 +;
                      ^
      tests/errors/body_recovery_declarations.rig:11:15: error: expected an expression, found ';'
              b: Vec2 = ;
                        ^
      tests/errors/body_recovery_declarations.rig:12:10: error: expected an expression, found ';'
              c :: ;
                   ^
      tests/errors/body_recovery_declarations.rig:13:13: error: expected an expression, found ';'
              d, e := ;
                      ^
      tests/errors/body_recovery_declarations.rig:14:9: error: expected a type, found ';'
              f : ;
                  ^
      tests/errors/body_recovery_declarations.rig:17:7: error: 'Vec2' has no field 'z'
              b.z = 1.0;
                ^
      tests/errors/body_recovery_declarations.rig:18:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
    - `body_recovery_headers.rig`:
      ```rig
      // A statement whose header fails, an if's, a while's, a for's, a
      // push_context's or an else's, is skipped with its blocks, up to the next
      // line at or left of where it starts (spec 9.2). The statements after it
      // are checked, and the procedure isn't said to be missing a return.
      #import "Basic";

      headers :: (n: int) -> int {
          if (n == ) {
              print("never checked %\n", undeclared);
          }
          while n > {
          }
          for i: 0.. {
              print("%\n", i);
          }
          push_context {
          }
          if n > 0 {
          } else n {
          }
          wrong: int = "a string";
      }

      main :: () {
          headers(1);
      }
      ```
      ```text
      tests/errors/body_recovery_headers.rig:8:14: error: expected an expression, found ')'
              if (n == ) {
                       ^
      tests/errors/body_recovery_headers.rig:11:15: error: expected an expression, found '{'
              while n > {
                        ^
      tests/errors/body_recovery_headers.rig:13:16: error: expected an expression, found '{'
              for i: 0.. {
                         ^
      tests/errors/body_recovery_headers.rig:16:18: error: expected an expression, found '{'
              push_context {
                           ^
      tests/errors/body_recovery_headers.rig:19:12: error: expected '{', found identifier 'n'
              } else n {
                     ^
      tests/errors/body_recovery_headers.rig:21:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
    - `body_recovery_defer.rig`:
      ```rig
      // A deferred declaration is refused (spec 6.12), and the name it would
      // have declared is declared, with no type, so its uses say nothing more.
      #import "Basic";

      deferred :: () {
          defer x := 1;
          print("%\n", x);
          wrong: int = "a string";
      }

      main :: () {}
      ```
      ```text
      tests/errors/body_recovery_defer.rig:6:11: error: a deferred statement can't declare anything: its block ends when it runs
              defer x := 1;
                    ^
      tests/errors/body_recovery_defer.rig:8:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
    - `body_recovery_nested.rig`:
      ```rig
      // A procedure, a struct, an enum or a union declared in a body is refused
      // (spec 4.1), its braces skipped, and its name declared as a constant with
      // no value, so its uses say nothing more.
      #import "Basic";

      nested :: () {
          helper :: () {
              inside: int = "never checked";
          }
          helper();
          Point :: struct { x: int; }
          p: Point;
          p.x = 1;
          Mode :: enum { A; }
          m := Mode.A;
          wrong: int = "a string";
      }

      main :: () {}
      ```
      ```text
      tests/errors/body_recovery_nested.rig:7:5: error: procedures can only be declared at the top level, for now
              helper :: () {
              ^
      tests/errors/body_recovery_nested.rig:11:5: error: structs can only be declared at the top level, for now
              Point :: struct { x: int; }
              ^
      tests/errors/body_recovery_nested.rig:14:5: error: enums can only be declared at the top level, for now
              Mode :: enum { A; }
              ^
      tests/errors/body_recovery_nested.rig:16:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
    - `body_recovery_lines.rig`:
      ```rig
      // A statement that runs on into the next line, at or left of where it
      // starts, ends before that line when the line begins a declaration or a
      // keyword's statement (spec 9.2): `x := foo.` then `y := 2;` keeps y. An
      // unclosed parenthesis or string ends at its line too.
      #import "Basic";

      Vec2 :: struct { x: float; y: float; }

      lines :: (v: Vec2) {
          a := v.
          b := 2;
          print("%\n", a, b);
          print("unclosed %\n", b
          c: int = "a string";
          s := "unterminated;
          d: int = s;
          e: int = "another";
      }

      main :: () {}
      ```
      ```text
      tests/errors/body_recovery_lines.rig:11:7: error: expected ';', found ':='
              b := 2;
                ^
      tests/errors/body_recovery_lines.rig:14:5: error: expected ')', found identifier 'c'
              c: int = "a string";
              ^
      tests/errors/body_recovery_lines.rig:14:14: error: a value of type 'string' doesn't convert to 'int' implicitly
              c: int = "a string";
                       ^
      tests/errors/body_recovery_lines.rig:15:10: error: unterminated string literal
              s := "unterminated;
                   ^
      tests/errors/body_recovery_lines.rig:17:14: error: a value of type 'string' doesn't convert to 'int' implicitly
              e: int = "another";
                       ^
      ```
    - `body_recovery_if_directive.rig`:
      ```rig
      // An #if in a body whose header fails might have declared any name in its
      // branches, so no name after it is said to be unknown; other errors are.
      #import "Basic";

      conditional :: () {
          #if OS == {
              only_here := 1;
          }
          print("%\n", only_here);
          wrong: int = "a string";
      }

      main :: () {}
      ```
      ```text
      tests/errors/body_recovery_if_directive.rig:6:12: error: expected '{', found '=='
              #if OS == {
                     ^
      tests/errors/body_recovery_if_directive.rig:10:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
    - `body_recovery_run.rig`:
      ```rig
      // A procedure with a syntax error in its body never runs while compiling:
      // a #run that reaches it has no value, and what needs that value says
      // nothing more. A generic one with a syntax error makes no instance whose
      // errors would be said again.
      #import "Basic";

      broken :: (n: int) -> int {
          x := n +;
          return x;
      }

      generic :: (a: $T) -> T {
          b := a +;
          return b;
      }

      N :: #run broken(1);

      main :: () {
          values: [N]int;
          generic(1);
          generic("two");
          wrong: int = "a string";
      }
      ```
      ```text
      tests/errors/body_recovery_run.rig:8:13: error: expected an expression, found ';'
              x := n +;
                      ^
      tests/errors/body_recovery_run.rig:13:13: error: expected an expression, found ';'
              b := a +;
                      ^
      tests/errors/body_recovery_run.rig:23:18: error: a value of type 'string' doesn't convert to 'int' implicitly
              wrong: int = "a string";
                           ^
      ```
  - **`tests/errors/load_in_a_broken_body`**: the `.rig`'s comment (`:1-5`) becomes: "A #load in a body after another error is misplaced, as anywhere in a body: the statement with the error is skipped and the body kept (spec 9.2), so the #load is reported. The file it names isn't loaded, and the program lacks it: greet, which it declares, isn't reported as unknown." The `.err`:
    ```text
    tests/errors/load_in_a_broken_body.rig:7:10: error: expected an expression, found ';'
            x := ;
                 ^
    tests/errors/load_in_a_broken_body.rig:8:5: error: #load can only be at the top level
            #load "load/other_main.rig";
            ^
    ```
  - **`tests/errors/syntax_and_type_errors.err`** becomes (`greet`'s `puts("Hello")` misses its `;` before the `}` that closes its body, so the broken statement ends there and `greet` is kept):
    ```text
    tests/errors/syntax_and_type_errors.rig:4:5: error: 'greet' takes 0 arguments, but 1 was given
            greet("everyone");
            ^
    tests/errors/syntax_and_type_errors.rig:5:10: error: argument 1 of 'puts' has type 'int', which can't be converted to '*u8'
            puts(42);
                 ^
    tests/errors/syntax_and_type_errors.rig:10:1: error: expected ';', found '}'
        }
        ^
    ```
  - **`tests/unit/test_checker.cpp`, `a_broken_main_is_still_main`** (its body `{ x ( }` is closed, so `main` is kept and its signature checked): the second check becomes `"IDENT:main :: ( IDENT:x : ) { }"`, expected `1:11: expected a type, found ')'\n`, the comment: "Nor is its signature checked: a signature that fails is lost with the rest." (A body that fails is now kept, and its signature checked: Decision 5.)

- [ ] **Step 2: Run them to see them fail.** On `main`'s code, each new `tests/errors` case gives only its first syntax error; the unit tests fail on their dumps (`(broken f)`).

- [ ] **Step 3: The node and the parser** (Interfaces, Decisions 1-4, 8). Each comment says what it does and why: `statement_end`'s rules one by one with the mistake each one is for, `recover_statement`'s three declaration shapes and the `declares` scan, and in `parse_into` why a place gets one message.

- [ ] **Step 4: The checker.**
  - `check_expression`: `case AST_ERROR: t = nullptr; break;` with a comment: its error was said, and with no type, what uses it says nothing more.
  - `check_statement`: `case AST_ERROR`: declare each of `declares` (`declare(c, var->name, var)`), and set `c->lost_a_local` when `might_declare`.
  - `check_body`: no missing-return message when `proc->syntax_error`; `proc->had_errors |= ... || proc->syntax_error`.
  - `check_generic.cpp`: `walk_names`' `AST_ERROR` returns (no name: its partial is never checked); `names_statement`'s `AST_ERROR` adds `declares`' names and sets `w->any_field` for `might_declare`; `check_generic_names` sets `had_errors` for `syntax_error`.
  - `ast.cpp`: the dump (Decision 1) and the clone (`end`, `partial`, `declares` cloned, `might_declare`).

- [ ] **Step 5: The spec.**
  - **9.2** (`:5440`). The paragraph's second sentence becomes: "After a syntax error outside a procedure's body, the compiler gives up on the declaration it was in and goes on at the next one, ..." (the rest of the paragraph as it is). After the paragraph, a new one:

    > In a procedure's body, a syntax error loses one statement, not the procedure. The statement is skipped to its end: the token after the next `;` outside the braces, parentheses and brackets it opened, the `}` that closes its block, or the next line whose first token is at or left of the statement's first one, outside the braces it opened (but a line starting with `)`, `]` or `else`, which goes on with what came before), whichever comes first. A line the statement ran into before its error, starting at or left of it with a declaration or a keyword's statement, is its end too, so `x := foo.` followed by `y := 2;` keeps `y`. Only the statement's first error is reported, and the rest of the body is checked, so its later errors are reported, type errors included, and nothing the broken statement caused is. A statement that starts as a declaration still declares its names: `x := 1 +;`, `x: Vec2 = ;`, `N :: ;` and `a, b := ;` each declare theirs, a variable with its type when one was written; a name with no type is accepted by every use silently, as a variable whose value has an error is. So is a name any other broken statement would have declared, one followed by `:`, `:=` or `::` outside its braces and parentheses but in a `for`'s header (`defer x := 1;` declares `x`); and after a broken `#if` no name in the rest of the body is reported as unknown, as after an `#if` whose condition has an error (section 4.9). A procedure, a struct, a union or an enum declared in a body (section 4.1) is skipped whole, its name declared with no type. A procedure with a syntax error in its body is never reported as missing a `return`, and never runs while compiling: a `#run` that reaches it has no value, and what needs that value says nothing more (section 7.8); a generic one makes no instance (section 7.11). A token the lexer refused is the statement's error: an unterminated string runs to the end of its line (section 2.10), so the next line is read as the next statement.

    Then this example, which the spec's test checks:
    ````text
    ```rig error
    Vec2 :: struct { x: float; y: float; }

    length :: (v: Vec2) -> float {
        squared := v.x * v.x + v.y * v.y
        return squared;
    }

    main :: () {
        length(.{3, 4}, 5);
    }
    ```

    ```text
    example.rig:5:5: error: expected ';', found 'return'
        return squared;
        ^
    example.rig:9:5: error: 'length' takes 1 argument, but 2 were given
        length(.{3, 4}, 5);
        ^
    ```
    ````
    (The source and caret lines are indented by four spaces in the spec's `text` block, as 9.1's are.) Probed: `main` says only the first; the prototype says both.
  - **7.13** (`:4910`): the sentence "A declaration given up on, of an operator that can be declared, a syntax error in its body too, says nothing more ..." loses ", a syntax error in its body too"; its example becomes a signature's mistake, `operator * :: (a: Vec2, b: Vec2) -> Vec2 #c_call { ... }`, which the parser gives up (`operator_syntax_mistakes` has the message). An operator with a syntax error in its body is kept: its uses find it, and say nothing more either.
  - **2.13** (`:309`): "One in a declaration given up after an earlier error (section 9.2) is passed over with it" becomes "One in a declaration given up after an earlier error, or in a statement of a body skipped after its error (section 9.2), is passed over with it".
  - **2.7** (`:180`) "After any of these the declaration is given up, its name kept when it has one (section 9.2)", **7.12** (`:4673`) "Each gives the declaration up (section 9.2)", **7.13** (`:4910`) "Each mistake gives the declaration up (section 9.2)" and **9.2**'s scope-directive paragraph (`:5444`) "anywhere else the declaration is given up": each adds that in a body only the statement is lost (`, or in a body the statement`), since each of those mistakes can be in a body (a local constant's `#library`, `x := #modify;`, `operator` starting a statement, a scope directive where a value goes).

- [ ] **Step 6: Update the unit tests' expectations** (Appendix A, the entries marked Task 1). Each test's comment that says the body or the procedure is given up after a statement's error is rewritten to say the statement is lost and the body kept (`local_procedure_is_reported`, `recovery_skips_the_rest_of_a_body`, `parse_defer_refuses_a_declaration`, `push_context_errors`, `parse_load_inside_a_broken_body`, ...). `parse_if_directive_errors` (`:3577-3578`) and `parses_types_where_values_go` (`:4680-4681`) get Decision 9's second messages, with a comment saying why.
  - Two `test_checker.cpp` tests keep passing but stop testing what their comments say, since the declaration they meant as broken now has its syntax error in a closed body and is kept: the generic `get :: ($T: Type) -> int { x := 1 return 0; }` (`:13512-13518`, "A generic the parser gave up on is a broken entry") and the operators of `:17964-17988` ("One the parser gave up on says its syntax error alone"). For the generic, move its mistake into the signature, so it is still given up, and take the messages the build gives; for the operators, rewrite the comment to say what 7.13 now says (an operator with a syntax error in its body is kept, its uses find it and say nothing more), keeping the inputs, and pin an operator given up in its signature (7.13's new example, `#c_call`) in a case of its own, so a broken operator's silent uses stay tested.

- [ ] **Step 7: Run everything on Windows.** All pass. Then commit, push, Linux:
  ```bash
  git add -A && git commit -m "Recover from a syntax error at the statement it is in"
  git push
  ```
  Then run the Linux block: all pass.

---

### Task 2: A block never closed keeps its procedure

**Files:**
- Modify `src/parser.cpp`:
  - `parse_statements` (`:1838-1849`): Decision 6, keeping `run_statements`, the block's statement count when the run began, to drop the run's statements; after each statement, stop when `p->resume >= 0`; the failure path no longer returns false when `p->resume >= 0` (the statement holding the block never closed ends the block too);
  - `parse_block_rest` (`:1826-1831`): `block->end` is `peek(p)->pos` without reading a `}` when `p->resume >= 0`;
  - `parse_switch` (`:1314-1325`, `:1346-1350`, `:1361-1365`): where the braces were never closed (before a `case`, after a `#through`, or a case's statements ending with `p->resume >= 0`), count `p->recovered`, keep the cases read and return the switch, its `end` the token it ends before;
  - `parse_top_level_declaration` (`:3815-3825`): a declaration returned with `p->resume >= 0` is kept, `p->next = p->resume`, `p->resume = -1`;
  - an unterminated block comment ran to the end of the file and said so: at the end of the file right after a `TOKEN_ERROR`, `parse_statements` says no `expected '}'` (one message for one mistake, Fact 8).
- Modify `src/parser.h`: `:574-593` ("A body never closed ends ...": the procedure is kept, its statements up to there its body) and `:595-597`.
- Modify `docs/rig-spec.md` 9.2: in the paragraph on bodies (Task 1), after "A procedure, a struct, a union or an enum declared in a body ... with no type.": "A block whose `}` is missing ends where a body never closed ends (above), and its procedure is kept: its other statements are checked, and so are its calls."; and the first paragraph's "A body, a struct or an enum whose `}` is missing ends before ..." stays, as it says where.
- Create `tests/errors/body_recovery_unclosed.rig` and `.err`.
- Test: `tests/unit/test_parser.cpp` (new test; Appendix A's Task 2 entries), `tests/unit/test_checker.cpp` (`calls_to_a_broken_procedure_are_not_reported`, `:207-216`). (`a_broken_main_is_still_main` and `tests/errors/syntax_and_type_errors` change in Task 1: their bodies are closed.)

**Interfaces:** none new. `parse_statements` keeps its `bool`, though after this task nothing makes it false: a failed statement is recovered (Task 1) and a block never closed ends the block, told by `p->resume >= 0` (Task 3's switch that gives up returns null from `parse_switch`, a failed statement). Its callers may drop the check, or the bool may go; the implementer's choice.

- [ ] **Step 1: Write the failing tests**
  - `tests/unit/test_parser.cpp`, `TEST(a_body_never_closed_keeps_its_procedure)`: `parse_src` of `"f :: () {\n    if x {\n        g();\n\nmain :: () {}\n"` -> `(proc f (params) (block (if (name x) (block (call g)))))\n(proc main (params) (block))\n`, errors `5:1: expected '}', found identifier 'main'\n`; and of `"main :: () {\n    x := 1;\ncounter := 1 2;\nf :: () {}\n"` -> `(proc main (params) (block (var x _ (int 1))))\n(broken counter)\n(proc f (params) (block))\n`, errors (sorted) `3:1: expected '}', found identifier 'counter'\n3:14: expected ';', found integer literal\n` (Decision 8: once).
  - `tests/unit/test_checker.cpp`:
    - `calls_to_a_broken_procedure_are_not_reported`: `g`'s signature broken in place of its body never closed, `"IDENT:g :: ( IDENT:x : ) { }"`, so it is still a broken entry; expected `1:41: unknown identifier 'nope'\n2:11: expected a type, found ')'\n` (the column from `toks`' two columns a token; check it against the build). Its comment keeps saying what it tests.
    - new `TEST(a_body_never_closed_is_checked)`: the old first input of `calls_to_a_broken_procedure_are_not_reported`, `g :: ( ) {` never closed: `1:19: 'g' takes 0 arguments, but 2 were given\n1:33: only a call can be a statement, for now\n1:37: 'g' takes 0 arguments, but 1 was given\n1:41: unknown identifier 'nope'\n2:11: expected '}', found end of file\n`.
  - `tests/errors/body_recovery_unclosed.rig`:
    ```rig
    // A block whose '}' is missing ends before the declarations in column 1
    // right before the next procedure (spec 9.2), and the procedure is kept:
    // its body's errors, and those of its calls, are said; that it might not
    // return isn't.
    #import "Basic";

    unclosed :: (n: int) -> int {
        if n > 0 {
            wrong: int = "a string";
            return n;

    counter := 1;

    main :: () {
        unclosed("one");
        print("%\n", counter);
    }
    ```
    ```text
    tests/errors/body_recovery_unclosed.rig:9:22: error: a value of type 'string' doesn't convert to 'int' implicitly
                wrong: int = "a string";
                             ^
    tests/errors/body_recovery_unclosed.rig:12:1: error: expected '}', found identifier 'counter'
        counter := 1;
        ^
    tests/errors/body_recovery_unclosed.rig:15:14: error: argument 1 of 'unclosed' has type 'string', which can't be converted to 'int'
            unclosed("one");
                     ^
    ```

- [ ] **Step 2: Run them to see them fail.**

- [ ] **Step 3: The parser** (Decision 6), with `parse_block_rest`'s comment on a block never closed (`:1789-1825`, which `parse_statements` carries out) rewritten: the block ends there and is kept; the statements of the run are read again at the top level and dropped from the block.

- [ ] **Step 4: The spec** (Files) and `parser.h`.

- [ ] **Step 5: Update the unit tests' expectations** (Appendix A, the entries marked Task 2), each comment that says the body is given up rewritten.

- [ ] **Step 6: Run everything on Windows.** All pass. Then commit, push, Linux:
  ```bash
  git add -A && git commit -m "Keep a procedure whose body is never closed"
  git push
  ```
  Then run the Linux block: all pass.

---

### Task 3: A broken case keeps its switch

**Files:**
- Modify `src/parser.cpp`: `parse_switch` (`:1327-1339`): Decision 7; its comment (`:1270-1295`).
- Modify `src/checker.cpp`: `check_tagged_switch` (`:3187`): a value that is an `AST_ERROR` is no member, said nowhere: `laid_out && k->value->kind != AST_ERROR ? tagged_member_named(...) : -1`, with a comment.
- Modify `src/parser.h:89-93` (the switch's grammar note: a case whose value fails keeps its statements).
- Modify `docs/rig-spec.md` 9.2's body paragraph: after the procedure sentence, "A `case` whose value has an error keeps its statements, which are checked, and the switch says nothing of the values it doesn't cover (section 6.14)."
- Create `tests/errors/body_recovery_switch.rig` and `.err`.
- Test: `tests/unit/test_parser.cpp`, new test.

- [ ] **Step 1: Write the failing tests**
  - `TEST(a_broken_case_keeps_its_switch)`: `parse_src` of `"f :: (x: int) {\n    if x == {\n    case 1 2;\n        g();\n    case;\n    }\n}\n"` -> `(proc f (params (x int)) (block (switch (name x) (case (error) (block (call g))) (case _ (block)))))\n`, errors `3:12: expected ';', found integer literal\n`.
  - `tests/errors/body_recovery_switch.rig`:
    ```rig
    // A case whose value fails keeps its statements, and the switch says
    // nothing of the values it doesn't cover: the broken case might have been
    // any (spec 9.2).
    #import "Basic";

    Mode :: enum { A; B; C; }
    Shape :: union #tagged { circle: float; square: float; }

    cases :: (m: Mode, s: Shape) {
        if #complete m == {
        case .A 1;
            wrong: int = "in a broken case";
        case .B;
        }
        if s == {
        case .circle +;
            print("%\n", it);
        }
    }

    main :: () {}
    ```
    ```text
    tests/errors/body_recovery_switch.rig:11:13: error: expected ';', found integer literal
            case .A 1;
                    ^
    tests/errors/body_recovery_switch.rig:12:22: error: a value of type 'string' doesn't convert to 'int' implicitly
                wrong: int = "in a broken case";
                             ^
    tests/errors/body_recovery_switch.rig:16:19: error: expected an expression, found ';'
            case .circle +;
                          ^
    ```
    (No `this switch is #complete, but 'Mode.C' has no case`, no `this switch doesn't handle 'Shape.square'`, nothing about `it`.)

- [ ] **Step 2: Run them to see them fail.** With Task 1 only, each switch is one broken statement: `wrong`'s error isn't said.

- [ ] **Step 3: The parser and the checker** (Decision 7).

- [ ] **Step 4: Run everything on Windows.** All pass. Then commit, push, Linux:
  ```bash
  git add -A && git commit -m "Keep a switch whose case fails to parse"
  git push
  ```
  Then run the Linux block: all pass.

- [ ] **Step 5: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the test commands each: all pass.

- [ ] **Step 6: By hand in VS Code** (the extension's live check, `rig check --stdin`): open `tests/errors/body_recovery_lines.rig`; every error of the `.err` shows, and typing `x := v.` on a new line in `lines` adds one error and hides none of the others.

## Appendix A: unit-test expectations that change

From the prototype (Fact 11), as `bin/unit-tests` printed them (`got`); `\n` is a line break. The line numbers are `main`'s. Task 2's entries are the inputs whose body is never closed (an `expected '}'` among the test's errors, or a source ending inside a body); all others are Task 1's, but `a_switch_never_closed_ends_before_a_declaration`, Task 2's. Where Task 1 lands alone, Task 2's entries stay `(broken NAME)` until Task 2; but the rest of such an entry may change in Task 1 already: a statement recovered before the body is found never closed now lets the `expected '}'` be said (`:3040`, `:3475`), and a top-level `#run { }` read after it recovers its own statements (`:3039`'s `(run (block (var y _ (error))))`). At Task 1, take those parts from the build when they match the entry. A dump holding `(error)` gets its partial or its declared names as Decision 1 says; the prototype's exact output is given.

`test_parser.cpp`, `parser_recovers_at_next_declaration`:
- `:112` -> `(proc a (params) (block (error)))\n(broken b)\n(proc c (params) (block (call g)))\n`

`test_parser.cpp`, `missing_brace_before_next_declaration`:
- `:126` -> `(proc main (params) (block (call puts (string "a"))))\n(proc f (params) (block (call g)))\n`

`test_parser.cpp`, `lexer_errors_are_not_reported_twice`:
- `:146` -> `(proc main (params) (block (error)))\n(proc ok (params) (block))\n`

`test_parser.cpp`, `local_procedure_is_reported`:
- `:449` -> `(proc main (params) (block (const helper (error))))\n(proc g (params) (block))\n`

`test_parser.cpp`, `recovery_skips_the_rest_of_a_body`:
- `:468` -> `(proc f (params) (block (var x _ (error)) (const N (int 5)) (var y _ (name N))))\n(proc g (params) (block))\n`

`test_parser.cpp`, `recovery_stops_at_a_global`:
- `:854` -> `(proc f (params) (block (var x _ (error)) (var y int)))\n(var counter int)\n(var start _ (int 1))\n(proc main (params) (block))\n`
- `:865` -> `(proc main (params) (block (var x _ (error)) (var y int)))\n`
- `:903` -> `(proc main (params) (block (error)))\n(var counter _ (int 1))\n`

`test_parser.cpp`, `recovery_keeps_the_globals_after_a_body_never_closed`:
- `:943` -> `(proc main (params) (block (var x _ (int 1))))\n(var counter int)\n(const N (int 2))\n(proc f (params) (block))\n`
- `:948` -> `(proc main (params) (block (if (bool true) (block (var x _ (int 1))))))\n(var counter int)\n(proc f (params) (block))\n`
- `:954` -> `(proc main (params) (block (var x _ (int 1)) (assign = (name x) (int 2)) (block (var y _ (int 3)))))\n(var counter int)\n(proc f (params) (block))\n`
- `:958` -> `(proc main (params) (block (var x _ (int 1))))\n(var counter int)\n`
- `:963` -> `(proc main (params) (block (var x _ (int 1))))\n(proc f (params) (block))\n`

`test_parser.cpp`, `a_local_constant_in_column_1_is_a_statement`:
- `:1128` -> `(proc main (params) (block (var x _ (int 1))))\n(proc f (params) (block))\n(proc g (params (n int)) (block))\n`
- `:1134` -> `(proc main (params) (block (var x _ (error)) (const N (int 5)) (var y _ (name N))))\n(proc f (params) (block))\n`

`test_parser.cpp`, `struct_in_a_body_is_reported`:
- `:1424` -> `(proc main (params) (block (const Vec2 (error))))\n(proc g (params) (block))\n`

`test_parser.cpp`, `unclosed_body_ends_at_a_union`:
- `:1537` -> `(proc main (params) (block (var x _ (int 1))))\n(union Value (i s64))\n(proc g (params) (block))\n`
- `:1540` -> `(proc main (params) (block (var x _ (int 1))))\n(#if (name X) (block (union U (a int))))\n(proc g (params) (block))\n`

`test_parser.cpp`, `unclosed_body_ends_at_a_struct`:
- `:1557` -> `(proc main (params) (block (var x _ (int 1))))\n(struct Vec2 (x int))\n(proc g (params) (block))\n`

`test_parser.cpp`, `parse_load_in_a_body`:
- `:2357` -> `(block (error))`
- `:2359` -> `(block (error))`
- `:2362` -> `(proc main (params) (block))\n`

`test_parser.cpp`, `parse_load_in_an_expression`:
- `:2440` -> `(proc main (params) (block (var x _ (error))))\n`

`test_parser.cpp`, `parse_load_where_a_token_is_expected`:
- `:2477` -> `(proc main (params) (block (var x _ (error))))\n`
- `:2477` -> `(proc main (params) (block (error)))\n`
- `:2477` -> `(proc main (params) (block (var x _ (error (name a)))))\n`
- `:2477` -> `(proc main (params) (block (error)))\n`
- `:2477` -> `(proc main (params) (block (error)))\n`

`test_parser.cpp`, `parse_load_in_a_type`:
- `:2493` -> `(block (var x _ (error)))`

`test_parser.cpp`, `parse_load_starting_the_next_line`:
- `:2550` -> `(proc main (params) (block))\n(proc helper (params) (block))\n(broken N)\n(load "a.rig")\n(proc f (params) (block))\n`
- `:2558` -> `(proc main (params) (block (var x _ (error))))\n`

`test_parser.cpp`, `parse_load_after_a_body_never_closed`:
- `:2574` -> `(proc main (params) (block (var x _ (int 1))))\n(const N (int 5))\n(load "a.rig")\n(proc helper (params) (block))\n`
- `:2581` -> `(proc main (params) (block (var x _ (int 1))))\n(load "b.rig")\n(const N (int 1))\n`
- `:2587` -> `(proc main (params) (block (var x _ (int 1))))\n(proc helper (params) (block))\n`
- `:2604` -> `(proc main (params) (block (var x _ (error))))\n(proc helper (params) (block))\n`

`test_parser.cpp`, `parse_load_inside_a_broken_body`:
- `:2628` -> `2:10: expected an expression, found ';'\n3:1: #load can only be at the top level\n`
- `:2628` -> `2:10: expected an expression, found ';'\n3:5: #load can only be at the top level\n`
- `:2631` -> `(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n`
- `:2631` -> `(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n`
- `:2631` -> `(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n`

`test_parser.cpp`, `parse_load_after_parentheses`:
- `:2724` -> `(block (const N (error)))`

`test_parser.cpp`, `parse_run_at_the_top_level_broken`:
- `:2940` -> `(run (block (call g)))\n`

`test_parser.cpp`, `parse_run_block_only_at_the_top_level`:
- `:2952` -> `(proc main (params) (block (var x _ (error))))\n`
- `:2956` -> `(proc main (params) (block (error)))\n`

`test_parser.cpp`, `parse_run_after_a_body_never_closed`:
- `:3016` -> `(proc main (params) (block (var x _ (int 1))))\n(run (call g))\n`
- `:3023` -> `(proc main (params) (block (var x _ (int 1))))\n(run (block (call g)))\n`
- `:3037` -> `(proc main (params) (block (var x _ (error)) (run (call g))))\n(proc h (params) (block (var y _ (error))))\n`
- `:3039` -> `(proc main (params) (block (var x _ (error))))\n(run (block (var y _ (error))))\n`
- `:3040` -> `2:10: expected an expression, found ';'\n3:1: expected '}', found directive\n4:10: expected an expression, found ';'\n`

`test_parser.cpp`, `parse_import_misplaced`:
- `:3174` -> `(proc main (params) (block (var x _ (error))))\n`
- `:3174` -> `(proc main (params) (block (var x _ (error))))\n`
- `:3174` -> `(proc main (params) (block (error)))\n`
- `:3174` -> `(proc main (params) (block (var x _ (error (name a)))))\n`
- `:3174` -> `(proc main (params) (block (error)))\n`
- `:3174` -> `(proc main (params) (block (error)))\n`
- `:3174` -> `(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n`
- `:3173` -> `2:10: expected an expression, found ';'\n3:1: #import can only be at the top level\n`

`test_parser.cpp`, `parse_if_directive_in_a_body`:
- `:3320` -> `(proc main (params) (block (#if (name A) (block (const helper (error))))))\n`

`test_parser.cpp`, `parse_if_directive_recovers_inside_a_branch`:
- `:3383` -> `(#if (name A) (block (proc f (params) (block (var x _ (error)))) (proc g (params) (block))))\n(proc main (params) (block))\n`
- `:3405` -> `(#if (name A) (block (proc f (params) (block (var x _ (int 1)))) (proc g (params) (block))))\n(proc main (params) (block))\n`

`test_parser.cpp`, `parse_if_directive_in_column_1_resumes`:
- `:3464` -> `(proc f (params) (block (var x _ (int 1))))\n(var G _ (int 2))\n(#if (name A) (block))\n(proc main (params) (block))\n`
- `:3474` -> `(proc f (params) (block (var x _ (error))))\n(#if (name A) (block))\n(proc main (params) (block))\n`
- `:3475` -> `2:10: expected an expression, found ';'\n3:1: expected '}', found directive\n`
- `:3477` -> `(proc f (params) (block (var x _ (error)) (#if (name A) (block))))\n(proc main (params) (block))\n`
- `:3481` -> `(proc f (params) (block (var x _ (error (int 1)))))\n(#if (name A) (block))\n(proc main (params) (block))\n`
- `:3488` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (bool true) (block (proc helper (params) (block))))\n(proc main (params) (block))\n`
- `:3491` -> `(proc f (params) (block))\n(#if (name A) (block) (block (struct S (x int))))\n(proc main (params) (block))\n`
- `:3496` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (run (block (call g)))))\n(proc main (params) (block))\n`
- `:3499` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (run (block (call g)))))\n(proc main (params) (block))\n`
- `:3506` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (#if (name B) (block (proc g (params) (block))))))\n(proc main (params) (block))\n`
- `:3510` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (#if (name B) (block (proc g (params) (block))))))\n(proc main (params) (block))\n`
- `:3513` -> `(proc f (params) (block))\n(#if (name A) (block (#if (name B) (block) (#if (name C) (block) (block (struct S))))))\n`
- `:3519` -> `(proc f (params) (block (#if (name A) (block (#if (name B) (block (if (name c) (block (const g (error))))))))))\n`
- `:3528` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (load "a.rig")))\n(proc main (params) (block))\n`

`test_parser.cpp`, `parse_if_directive_errors`:
- `:3578` -> `2:11: expected '{', found '}'\n3:1: expected identifier, found '}'\n`

`test_parser.cpp`, `parse_if_directives_nested_too_deeply`:
- `:3616` -> `(proc main (params) (block (#if (name A) (block (#if (name A ... (999 nested #if statements, the 1000th, whose `{` is too deep, `(error (might_declare))` innermost: Decision 4; the source holds no `helper`; check the exact dump against the build)`
- `:3630` -> `count_of(dump, "(block (broken f))")` is 0: `f` is kept, the too-deep block its statement that failed; the check becomes `count_of(dump, "(proc f (params) (block (error)))")` is 1 (check the exact dump against the build)

`test_parser.cpp`, `parse_defer_refuses_a_declaration`:
- `:3705` -> `(block (error (declares x)))`
- `:3705` -> `(block (error (declares N)))`
- `:3705` -> `(block (error (declares a) (declares b)))`

`test_parser.cpp`, `push_context_errors`:
- `:4045` -> `(proc f (params) (block (error)))\n(proc main (params) (block))\n`
- `:4048` -> `(proc f (params) (block (error)))\n(proc main (params) (block))\n`

`test_parser.cpp`, `enum_declaration_mistakes`:
- `:4208` -> `(proc main (params) (block (var x _ (int 1))))\n(#if (name X) (block (enum_flags E _ (A))))\n`
- `:4211` -> `(proc main (params) (block (var x _ (int 1))))\n(enum E _ (A))\n`

`test_parser.cpp`, `a_switch_never_closed_ends_before_a_declaration`:
- `:4409` -> `(proc f (params (x int)) (block (switch (name x))))\n(proc main (params) (block))\n`
- `:4409` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block)))))\n(proc main (params) (block))\n`
- `:4409` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block (assign += (name x) (int 1)))))))\n(proc main (params) (block))\n`
- `:4409` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block) #through))))\n(proc main (params) (block))\n`
- `:4413` -> `(proc f (params (x int)) (block (switch (name x))))\n`
- `:4413` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block)))))\n`
- `:4413` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block (assign += (name x) (int 1)))))))\n`
- `:4413` -> `(proc f (params (x int)) (block (switch (name x) (case (int 1) (block) #through))))\n`

`test_parser.cpp`, `parses_types_where_values_go`:
- `:4681` -> `2:14: expected ']', found '}'\n2:19: expected identifier, found ';'\n`

`test_parser.cpp`, `operator_syntax_mistakes`:
- `:5300` -> `(proc main (params) (block (var x _ (int 1))))\n(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n`
- `:5323` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (bool true) (block (proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))))\n`

`test_parser.cpp`, `library_mistakes`:
- `:5589` -> `(proc main (params) (block (const x (error))))\n`

`test_parser.cpp`, `unclosed_body_ends_at_a_library`:
- `:5653` -> `(proc main (params) (block (var x _ (int 1))))\n(library raylib "lib/raylib")\n(proc g (params) (block))\n`
- `:5662` -> `(proc main (params) (block (var x _ (int 1))))\n(#if (binary == (name OS) (dot WINDOWS)) (block (system_library gl "opengl32")))\n(proc g (params) (block))\n`

`test_parser.cpp`, `scope_directive_mistakes`:
- `:5819` -> `(proc main (params) (block (var x _ (error))))\n`
- `:5819` -> `(proc f (params) (block (var x _ (int 1))))\n(scope_file (const g (int 1)))\n`
- `:5819` -> `(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (const N (int 1))))\n`
- `:5819` -> `(proc main (params) (block (const J (error))))\n`

`test_checker.cpp`, `calls_to_a_broken_procedure_are_not_reported`:
- `:215` -> `1:19: 'g' takes 0 arguments, but 2 were given\n1:33: only a call can be a statement, for now\n1:37: 'g' takes 0 arguments, but 1 was given\n1:41: unknown identifier 'nope'\n2:11: expected '}', found end of file\n`

`test_checker.cpp`, `a_broken_main_is_still_main`:
- `:234` -> `1:1: 'main' must take no arguments and return nothing\n1:21: expected an expression, found '}'\n`

## Notes

- **Linux** was not prototyped: the parser and the checker have no system-dependent code on these paths. The Linux block of each task is the check.
- **#309** (end positions) will give `Ast_Error.end` a real end column; this plan keeps the last skipped token's position. **#314** (completion) types `Ast_Error.partial`.

## Questions for the maintainer

None.
