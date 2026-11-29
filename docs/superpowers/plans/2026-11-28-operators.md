# Operator overloading Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A program declares operators for its own types: `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, at the top level. The binary `+ - * / % & | ^ << >> == != < <= > >=`, the unary `-` and `~` and the ten compound assignments can be declared. At least one operand must be a struct, a union, a tagged union or an enum. `#symmetric` makes `operator * :: (v: Vec2, s: float) -> Vec2` also serve `2 * v`. A use picks the declaration whose parameter types are its operands' types; untyped constants convert as arguments do. `!=` comes from `==` and `a += b` from `a = a + b` unless they're declared. Generic operators work: `operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N)`. Precedence and the left-to-right order of evaluation stay the built-in operator's. The built-in operators enums have keep working exactly as today. All of this works compiled, interpreted, in a `#run` and in the debugger (`operator+(Vec2, Vec2)` in gdb and cdb), on Windows and Linux.

**Architecture:**
- **A declaration is a procedure** (Task 1). `operator` becomes a keyword. `parse_operator` makes an `Ast_Proc` whose `op` is the operator's token, named `operator+` by the parser, at the keyword. An operator declares no name: `declare_top_level` keeps it out of `c->top_level` and lists it in `Checker.operators[op]`. Once its signature has resolved, `check_operator_declaration` checks the operator's own rules. Then it renames the procedure `operator+(Vec2, Vec2)`, its name in every message and in the debugger, and gives it a symbol of its own, `operator$add$Vec2$Vec2`. Its body is any procedure's: checked, lowered and debugged as one.
- **A use becomes a call made by the checker** (Tasks 2 and 3). `check_binary`, `check_unary` and `check_assign` first let the built-in operator have the operands when it takes them: an enum's comparisons, a flags type's `| & ^ ~`, a tag test, a comparison of types. Otherwise, when a typed operand is a struct, a union or an enum, `use_operator` chooses among `Checker.operators[op]`. The chosen operator becomes an `Ast_Call` on the node (`Ast_Binary.call`, `Ast_Unary.call`, `Ast_Assign.call` or `.derived`), its arguments the operands in parameter order. The `#run` walk, lowering, the interpreter and the debug information then see an ordinary direct call. Only `Ast_Call.reversed` (a `#symmetric` swap, evaluated left first), `Ast_Binary.negated` (`!=` as `!(a == b)`) and the derived compound form (the place read once) are new to lowering. With no match, the built-in path runs as today and says today's message.
- **Generic operators go through #226's machinery** (Task 4). Choosing matches the operands against the patterns quietly (`match_operator_patterns`). The chosen generic then goes through `check_instance` with the operands as its arguments, `#modify` included. An instance is named by its parameter types, `operator+(Vec(2), Vec(2))`, not by its bindings, and its chain line names the generic as written: `    in 'operator+(Vec($N), Vec(N))' with N = 2, called at PATH:L:C`.

**Tech Stack:** C-style C++23 built with the pinned clang 23.1.5 (`build.bat`, `build.sh`), no STL; LLVM 23.1.5's C API; Rig for the tests; Node for the VS Code extension's checks; gdb and cdb for the debugger tests.

**Spec:** GitHub issue #229 (`gh issue view 229 </dev/null`). Its Decisions are settled design, except where Decision 10 below reconciles them with what landed after it was written. Section 9 of the milestone's design, `docs/superpowers/specs/2026-11-22-milestone-5-type-system-design.md`, binds every task. Its scope, non-goals, anti-goals and constraints all apply:
- non-goals: no overloading of procedures by name, no `operator []`, no methods;
- anti-goals: an error in generic code names the instance and the use that made it; nothing works compiled but not in `#run` or the debugger; today's code keeps compiling, but for the new keyword (Decision 2).

Also read:
- `docs/rig-spec.md`, which each task updates for what it builds;
- the plans of #226 (`docs/superpowers/plans/2026-11-26-generic-procedures.md`), #227 (`docs/superpowers/plans/2026-11-26-generic-structs.md`) and #228 (`docs/superpowers/plans/2026-11-27-modify.md`), whose interfaces this plan extends.

Executors read all of these and this plan.

## Global Constraints

- **Repository rules:**
  - C-style C++23, no STL. Unity build (`src/all.cpp`), so add no new source file. The checker code for uses goes in `src/check_expr.cpp`, under a section `// Operators (spec 7.13)`. The declarations' checks go in `src/checker.cpp`, and the generic parts in `src/check_generic.cpp`. A `TEST` name and a file-level `static` name are unique across the build.
  - `-Wall -Wextra` with no warnings, debug and `release`, on both hosts.
  - Code is study material. Each new piece says what it does and why, in the style of the comments around it, and cites the spec. The new spec section is **7.13 Operators**: Task 1 writes it, Tasks 2 to 5 grow it, and code cites it from Task 1 on. `checker.h` gains the section "Operators (issue #229, spec 7.13)".
  - `docs/rig-spec.md` is the source of truth and moves with the compiler, in the task that changes the behaviour. The old design doc is not updated.
  - The root `README.md` gains one line, in Task 4 (Decision 14).
  - Never name an assistant or the kind of tool that wrote the code, anywhere: code, comments, tests, docs, commit messages, the PR. No `Co-Authored-By`, no session links, no trailers.
  - No new public name in Basic or Preload. Neither declares an operator.
  - **Basic declares `Table`, `Int_Table`, `min`, `max` and more.** A test or spec example that imports Basic names its types `Vec2`, `Vec`, `Money`, `Mode`, `Look`, `Shape`, `Value`, `Meters`. Before using any other name, check with `grep -rn '^NAME ::' modules/`. Basic has no `Vec2` (only Preload's README shows one).
- **Expected files** (`tests/run/*.out`, `.build.out`, `tests/errors/*.err`, `tests/debug/*.expect`) are what rig, the program or the debugger prints. Generate them once the behaviour is right, then read them line by line against this plan. LF only. No existing expected file changes: if one does, find the bug; don't regenerate the file. Every use that matches no operator says today's message, byte for byte.
- **Same output on both hosts.** No test prints `OS`, an address or anything else that differs between Windows and Linux. `bin/run-tests` runs each `tests/run` program compiled, then interpreted. The top-level `#run`s go first, and their output is the `.build.out`. It runs `rig check` on every `tests/run` and `tests/errors` program. Spec ```` ```rig ```` blocks are built and run, ```` ```rig fragment ```` blocks only checked, and ```` ```rig error ```` blocks compared with their output block.
- **Both hosts for every commit.** Windows before the push, Linux right after. A Linux failure is fixed in a new commit. Debugger tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\229`): `$env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat`, then `.\bin\unit-tests.exe`, `.\bin\run-tests.exe`, and `node editors/vscode/test/check.js` whenever `tests/` or `editors/vscode` changes.
  - **Linux** (WSL), in `~/rig-wt/229`, tracking `origin/issue/229-operators`. The first time, run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/229 issue/229-operators`. Never go through `/mnt/c`. From Git Bash, each run goes to bash on stdin:
    ```bash
    MSYS_NO_PATHCONV=1 wsl -e bash -s <<'EOF'
    cd ~/rig-wt/229 && git pull -q --ff-only
    RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    EOF
    ```
    Add `$(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js` when `tests/` or `editors/vscode` changes. `~/rig/bin/rig` is a stale build: always build in the worktree.
  - Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Also run `cd site && npm ci && npm run docs:build`, since Task 4 changes `site/`.
- **Work flow:**
  - Branch `issue/229-operators`, worktree `C:\dev\rig-wt\229`, from `main` at 32f435b or later. This plan is the first commit, as `docs/superpowers/plans/2026-11-28-operators.md`.
  - Push and open a draft PR at once. Its body is `Fixes #229`, and says that `operator` is now a keyword, so a program that names anything `operator` must rename it. Labels `language`, `compiler` and `editor` (Decision 13). Milestone `5: The rest of the type system`.
  - Push after each commit. If anything merges into `main`, run `git merge origin/main` (a merge commit, never a rebase).
  - Commit messages: a short imperative summary line under 72 characters, a blank line, an optional body, and nothing else. Commit as the personal identity the repository is configured with: check `git config user.email` before the first commit.
  - Before the PR is marked ready, an independent review runs. Every finding in code and tests is fixed, minor ones included, and so is any wrong comment or doc. Comment and doc polish never holds the PR: it becomes GitHub issues labelled `documentation`.

## Facts (verified at 32f435b)

1. **Lexer.** `KEYWORDS` is at `lexer.cpp:131-139`, and `KEYWORD_SCOPES` (`tests/unit/test_grammar.cpp:74-81`) gives each keyword a VS Code scope. `operator` is no keyword today. No `.rig` file in the repository uses it as a name (`grep -rnw operator --include=*.rig` finds only comments).
2. **Parser.** `parse_declaration` (`parser.cpp:2903`) expects an identifier first, after `#run`, `#if`, `#load`, `defer`, `push_context` and `using`. `parse_procedure` (2298) makes its `Ast_Proc` from the name token it is given, then reads directives in a loop (from 2338). `#symmetric` there today is `unknown directive '#symmetric'` (2371), and `#modify` ends the loop (2351-2357). The recovery's places that ask whether a declaration starts:
   - `starts_declaration` (911), and `branch_declares_top_level` (934), which tells a top-level `#if` in a body by a branch that declares a procedure or a type;
   - `declares_in_column_1` (1591);
   - `skip_to_next_declaration` (3092);
   - `declaration_after_stray_tokens` (3141);
   - `looks_declared` (3262);
   - `broken_entry` (3292).

   `parse_statement` is at 1515.
3. **AST.** The nodes:
   - `Ast_Proc` (`ast.h:228`), `Ast_Assign` (535), `Ast_Unary` (548), `Ast_Binary` (673: `operand_type`, `tag_member`, `end`), `Ast_Call` (707: `callee`, `args`, `proc`, `builtin`, `callee_type`, `gathered`).
   - `compound_operator` (`ast.cpp:9`).
   - A procedure's dump: `(proc NAME (params ...) (returns ...) (no_abc) (modify ...) (block ...))` (`ast.cpp:137`). A pointer type dumps as `(ptr Vec2)`.
   - `ast_clone` copies an `AST_PROC` field by field (`ast.cpp:721`), so a new field it doesn't name stays zero in a clone.
4. **Checker.** The declarations:
   - `declare_top_level` (`checker.cpp:4013`) puts every procedure into `c->top_level` by its name. A broken entry without a name makes it return true (`lost_a_name`, a local of check()), check()'s rule for `main`. `broken_entry` (`parser.cpp:3292`) names an entry only when its first token is an identifier (or a directive before `::`), so a broken operator's entry has no name.
   - check()'s `Checker` is a local of check() (4378), its tables freed by `free_checker_fields` (4185) before it returns: a unit test can't read `top_level` or a new `operators` after check(). A decider (`check_decider_new`, `check_decider_free`, `checker.h:1854-1860`) is heap-allocated and runs `declare_top_level` too; `test_checker.cpp`'s `decide_all` uses one.
   - `resolve_signature` (3773) runs `check_signature` or `check_generic_signature` and counts the errors into `had_errors`.
   - `check()` (4375) runs the declarations pass, then the bodies pass.
   - `check_assign` (2225) takes `x op= e` on numbers, pointers and flags only. An expression statement other than a call is `only a call can be a statement, for now` (3010).
5. **Expressions** (`check_expr.cpp`). The functions:
   - `check_value`, `check_operand` and `check_member_operand` (905-938): the last two report a `.{...}` or a `.NAME` that waits for a type.
   - `check_call_context` (1460), `check_call` (1693), `check_unary` (1840).
   - `check_comparison` (2336), `takes_equality` (2269: never a struct or union), `check_unify_enums` (2301), `check_binary` (2725).

   Today's messages (probed with `bin\rig.exe check`):
   - `'+' needs numbers, not 'Vec2'`, `'-' needs a number, not 'Vec2'`, `'+=' needs numbers, not 'Vec2'`;
   - `'==' needs numbers, bools, pointers, procedure values, strings or enums, not 'Vec2'`;
   - `a + .{1, 2}` is `this literal's type isn't known; write it before the '.', as in Vec2.{1, 2}`, at the `.`;
   - `m + .B` is `this member's enum isn't known; write it with its enum, as in Mode.FREE`;
   - `~m` is `'~' needs an integer, not 'Mode'`;
   - `X :: f();` is `the value of constant 'X' isn't known while compiling`, at the value's start.

   `type_name` of an untyped integer is `int`, and of an untyped float `float32`.

   The built-in enum and flags operators (spec 3.18, probed): a flags value takes `0` and no other untyped integer, under a comparison, `| & ^` and `|= &= ^=` (`f | 0`, `0 | f`, `f == 0`, `f < 0` and `f |= 0` check; `f | 1` and `f == 1` are `mismatched types 'Look' and 'int' for '|'; cast one of them`, `f |= 1` is `a value of type 'int' doesn't convert to 'Look' implicitly`). A `.NAME` meets an enum operand under `== != | & ^` only (`check_member_operand`): `m < .B` and `f < .G` are today's `this member's enum isn't known; ...`.
6. **Generics** (`check_generic.cpp`). The functions:
   - `infer_bindings` (1264), which reports;
   - `match_type` (984), which binds a `$N` from an instance's constant through `Vec($N)`. It is quiet, but it doesn't look at a part of a pattern that names no parameter still to bind: `b: Vec(N)` once `N` is bound, or `s: float`, returns true for any type, the call's conversion saying a mismatch. So `Vec(2)` and `Vec(3)` both "match" `(a: Vec($N), b: Vec(N))` there;
   - `written_type_text` (1117, declared `static` at 358), `chain_line` (1486), `instance_symbol` (1589);
   - `make_instance` (1648), which names the instance and its symbol *before* `check_proc_signature`; the instance's `proc->name` stays the generic's (`ast_clone`), and its `Ast_Instance.name` is what `declare_proc` makes `source_name`;
   - `check_instance(c, generic, Array<Ast *> args, Ast *callee, Position called_at)` (1849), which runs `modify_bindings` before `find_instance`; `callee` is where `infer_bindings` says "no argument gives it", and `called_at` is where a refusal is said and what the chain line's "called at" names.

   `add :: (a: Vec($N), b: Vec(N)) -> Vec(N)` compiles and runs today (probed).
7. **The walk** (`check_run.cpp`): `push_operands` (97), `walk_expression` (243: an `AST_CALL` with `proc` reaches it), `walk_node`'s `AST_ASSIGN` (360), `has_failed_run` (709).
8. **Lowering.** The places:
   - `lower_expr`'s `AST_UNARY` (`lower.cpp:2226`) and `AST_BINARY` (2243: a bool-typed binary is a comparison);
   - `lower_argument` (2347: an aggregate is copied into a fresh slot);
   - `lower_call_results` (2817: the fixed arguments, lowered in order);
   - `AST_ASSIGN` (3902: `x op= e` loads `x` and calls `lower_operation`, scalars only);
   - `proc_symbol` (947: an instance's symbol, else the name);
   - `declare_proc` (5034; at 5090 `source_name` is the instance's name, else the procedure's).

   `begin_procedure_debug_info` (`llvm_backend.cpp:1346`) names each subprogram by `source_name`, with no linkage name.
9. **Debuggers** (probed with a C program whose DWARF and CodeView subprogram names were rewritten by hand; gdb 17.1, the SDK's cdb):
   - gdb canonicalises `operator +(Vec2, Vec2)` to `operator+(Vec2, Vec2)` in `info functions`. It keeps `operator -(Vec(2), Vec(2))` as written, since it can't parse `Vec(2)`, so a spaced name would show two ways. Without the space every name shows as written, parameters `*Vec2`, `[]int`, `Box(*u8)`, `Pair(int, bool)` and `Vec(2)` included.
   - gdb's `break 'operator+(Vec2, Vec2)'` and `break 'operator+(Vec(2), Vec(2))'` stop there, and `bt` shows `operator+(Vec2, Vec2) (a=..., b=...)`. Once symbols are read, `break operator+` sets one breakpoint on each `operator+`. `break 'operator+=(*Vec2, Vec2)'` works.
   - gdb refuses a quoted name that holds `<`: `break 'operator<<(Vec2, int)'` is `Function "operator<<(Vec2, int)'" not defined.` Unquoted, `break operator<<(Vec2, int)` works, and so does `break -function 'operator<<(Vec2, int)'`, for `operator<=(Pair(int, bool), Pair(int, bool))` too.
   - cdb keeps every name as written. `x m!operator*` lists them, `bp @!"m!operator+(Vec2, Vec2)"` and `bp @!"m!operator+(Vec(2), Vec(2))"` stop there, and `k` shows `m!operator+(Vec2, Vec2)`. `bm m!operator+*` matches every operator.
10. **`#if`.** A top-level `#if f() == 1` is `the condition of '#if' must be known while compiling`, and `#if #run (f() == 1)` is `a top-level #if's condition can't run code while compiling, for now`. In a body, `#if #run (f() == 1) { }` checks.
11. **VS Code** 0.12.0. Probed with `check.js`'s tokenizer: in `operator * :: (v: Vec2, s: float) -> Vec2 #symmetric {`, `operator` has no scope, `*` is `keyword.operator.arithmetic.rig`, `::` is `keyword.operator.declaration.rig`, and `#symmetric` is `keyword.other.directive.rig`.
12. **Spec places** (lines at 32f435b):

    | Line | Place |
    |---|---|
    | 143 | 2.6 |
    | 156 | 2.7 ("Rig has fourteen" at 158) |
    | 481 | 3.9, "Structs are not compared by any operator." |
    | 1048 | 3.18's **Operators** |
    | 1224 | 3.19's **Comparison** |
    | 1386 | 3.20's **Comparison** |
    | 1797 | 4.1 |
    | 1965 | 4.6 |
    | 2143 | 5.2 |
    | 2170 | 5.3 |
    | 2210 | 5.5 |
    | 2216 | 5.6 |
    | 2235 | 5.8 |
    | 2248 | 5.9 |
    | 2468 | 5.18 |
    | 2600, 2610 | 6.4 |
    | 2939 | 6.14's **What it switches on** (6.14 at 2898) |
    | 3049 | 7.1 |
    | 3492 | 7.8 |
    | 3913 | 7.11 |
    | 4169 | 7.12 (the new 7.13 goes before 8, at 4405) |
    | 4603 | 9.3 |
    | 5069 | 10.7 |
    | 5097 | 10.8 |
    | 5187 | A.2 |
    | 5307 | Appendix B |

    Also `site/features.md` line 11 ("Procedures"), README line 88 ("Generics").
13. **Unity order.** `src/all.cpp` includes `checker.cpp`, then `check_expr.cpp`, `check_run.cpp` and `check_generic.cpp`. A `static` function is seen only by the files included after its own, so a function another of these files calls is non-static and declared in `check.h` (as `check_value`, `check_instance` and `instance_context` are). So `check_assign` (`checker.cpp`) can't call a `static` `use_operator` of `check_expr.cpp`, nor can `checker.cpp` or `check_expr.cpp` call `check_generic.cpp`'s `static` `written_type_text` or a `static` `match_operator_patterns`.

## Decisions this plan makes

1. **One PR, five tasks**, each green on both hosts and each a reviewer's gate:
   1. Declarations.
   2. Binary and unary uses.
   3. Compound assignment.
   4. Generic operators.
   5. `#run`, the interpreter's frames and the debugger.
2. **Syntax** (spec 7.13, 2.6, 2.7, A.2).
   - `operator` is a keyword, `TOKEN_OPERATOR`, as in Jai (Q4). The VS Code group is `KEYWORDS_OTHER`.
   - The grammar:
     ```ebnf
     OperatorDecl = "operator" OverloadOp "::" Signature { "#no_abc" | "#symmetric" } [ "#modify" Block ] Block .
     OverloadOp   = "+" | "-" | "*" | "/" | "%" | "&" | "|" | "^" | "<<" | ">>" | "==" | "!=" | "<" | "<=" | ">" | ">="
                  | "~" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" .
     ```
   - `TopLevel` gains `OperatorDecl`, which is in a top-level `#if`'s branches too. `operator_can_be_declared` is the `OverloadOp` list.
   - `parse_operator` makes an `Ast_Proc` at the keyword: `name` `operator` followed by the token's text (`operator+`), and `op` the token. Then it calls `parse_procedure`'s signature, directive and body reading.
   - `#symmetric` sets `is_symmetric` and `symmetric_pos`. A second one is `'#symmetric' is written twice`. `#modify` is allowed when the signature has a `$`, by #228's rule, and ends the loop, so a `#symmetric` after its block is `expected '{', found directive`.
   - The parser refuses these forms, at the token named, and gives the declaration up:
     - `operator` followed by `:`, `:=`, `::` or `=`, which is how a program that used `operator` as a name now reads, at the top level and as a statement: `'operator' is a keyword; it starts an operator's declaration, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, at `operator`;
     - after `operator`, any other token outside `OverloadOp` that is an operator, punctuation or keyword (`&&`, `||`, `!`, `[`, `.`, `cast`): `'&&' can't be overloaded; the operators that can are + - * / % & | ^ << >> == != < <= > >= ~ and += -= *= /= %= &= |= ^= <<= >>=`;
     - any other token there: `expected an operator, found identifier 'foo'` (`error_expected`, which names an identifier);
     - no `::`: `expected '::', found '('`;
     - after `::`, anything but `(`: `an operator is a procedure, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`;
     - `#foreign`, `#compiler` or `#c_call` after an operator's signature: `an operator takes no '#foreign'` (`'#compiler'`, `'#c_call'`), at the directive;
     - `#symmetric` after the signature of a procedure that isn't an operator: `#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }`. Anywhere else it gets the error for what was expected there, as `#modify` does;
     - `operator` starting a statement in a body: `an operator is declared at the top level, as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`. Elsewhere in a body it is `expected an expression, found 'operator'`.
   - **Recovery.** `operator` starts a declaration wherever the recovery asks (Fact 2), as an `IDENT '::'` that begins a procedure does there: in column 1 where that place asks for column 1, at a branch's level, indented or not, in `branch_declares_top_level`, and later on the line in `declaration_after_stray_tokens`. A broken operator's entry is an `Ast_Proc` with `op` set and no name. `declare_top_level` skips it: it loses no name, since an operator declares none.
   - **Dumps:** `(proc operator* (params (v Vec2) (s float)) (returns Vec2) (symmetric) (block (return (name v))))`. `(symmetric)` comes after `(no_abc)` and before `(modify ...)`.
3. **The declaration's rules** (`check_operator_declaration`, Task 1, spec 7.13). These run in `resolve_signature`, after the signature's own check, for a declaration only, never an instance. Each failure is said at the `operator` keyword unless another place is named. It counts into `had_errors`, so the operator never matches.
   - **Count:**
     - `operator + takes 2 parameters, its operands, not 1`, for every binary one;
     - `operator - takes 1 parameter or 2, not 3`;
     - `operator ~ takes 1 parameter, its operand, not 2`;
     - `operator += takes 2 parameters, what it changes and the value, not 1`.
   - **Parameters:**
     - a default value is `an operator's parameters take no default value`, at the value's start;
     - a `..` is `an operator's parameters are its operands, so none is '..'`, at the `..`;
     - a `$` before a name is `an operator's parameters are its operands, so none has '$' before its name; write it in the type, as in operator * :: (v: Vec($N), s: float)`, at the `$`.
   - **A type of the program's own:** at least one operand's type must take operators (`type_takes_operators`: a struct, a union, a tagged union or an enum, an instance of a generic struct included). For a generic it is the written pattern that counts: `Vec($N)` is one, `$T` alone is not. Otherwise: `operator + needs a parameter whose type is a struct, a union or an enum, as in operator + :: (a: Vec2, b: Vec2) -> Vec2`. A compound operator's operands are what its first parameter points at and its second parameter.
   - **Compound** (`+=` ... `>>=`):
     - the first parameter's type must be a pointer: `operator += takes a pointer to what it changes first, as in operator += :: (a: *Vec2, b: Vec2)`, at that type;
     - results are `operator += returns nothing: it changes what its first parameter points at`, at the first result.
   - **Results:** any other operator returns exactly one value: `operator + returns one value, not 2` (`not none`, at the keyword).
     - The six comparisons return `bool`: `operator == returns a bool, not 'int'`, at the result. A condition and the derived `!=` need it.
   - **No built-in replaced** (`builtin_operator_takes`, Decision 5). Parameter types the built-in operator already takes are `'Mode' has '<' built in, which an operator can't replace`:
     - an enum's two values for the six comparisons;
     - a flags type's two values for `| & ^`;
     - a flags value for `~`;
     - `*Look` and `Look` for `|= &= ^=`.

     This is checked for a non-generic declaration only. A generic's instance for those types is never asked for, since the built-in takes the use first.
   - **`#symmetric`:**
     - on an operator without two operands, a unary one or a compound one: `#symmetric is for an operator of two operands`, at the `#symmetric`;
     - on any but `+ * & | ^ == !=`: `#symmetric is for an operator whose operands may swap, + * & | ^ == or !=, not '-'` (Q3);
     - two parameters of one type (resolved; a generic's written types compared without their `$`, so `Vec($N)` and `Vec(N)` are one): `#symmetric swaps operands of two types, and both of these are 'Vec2'`.
   - **Twice.** `check_operator_duplicates` runs in `check()`'s declarations pass, after the signatures, in declaration order. It is said at the later declaration, which also gets `had_errors`:
     - two non-generic declarations of one token with the same parameter types, or two generic ones with the same written text, are `'operator+(Vec2, Vec2)' is already declared at PATH:L:C`;
     - a `#symmetric` `(A, B)` and an `(B, A)` are `'operator*(float32, Vec2)' is already served by 'operator*(Vec2, float32)', #symmetric, at PATH:L:C`.
4. **Names and symbols** (`operator_name`, `operator_symbol`; Tasks 1 and 4; spec 7.13, 10.7).
   - A non-generic operator, once its signature resolves, is named `operator` + its token + `(` + each parameter's `type_name`, joined by `, ` + `)`, with no space after `operator`: `operator+(Vec2, Vec2)`, `operator*(Vec2, float32)` (written `float`), `operator-(Vec2)`, `operator+=(*Vec2, Vec2)`, `operator<(Pair(int, bool), Pair(int, bool))`.
   - A generic one uses each parameter's `written_type_text`: `operator+(Vec($N), Vec(N))`.
   - An instance uses its resolved parameter types: `operator+(Vec(2), Vec(2))`. It is named after its signature is checked.
   - The name is `Ast_Proc.name` from then on, so every message about the procedure uses it (`'operator+(Vec2, Vec2)' must return a value on every path, ...`). It is also the debugger's name (`source_name`) and the interpreter's frame name.
   - No space after `operator`: that is gdb's canonical form, so every operator shows in gdb as written (Fact 9). A spaced `operator +(Vec2, Vec2)` would show in gdb as `operator+(Vec2, Vec2)`, but `operator +(Vec(2), Vec(2))` with its space kept.
   - **The symbol** is `operator$` + its word + `$` + the text between the name's outer parentheses. Spaces are dropped, and every other byte that isn't a letter, a digit or `_` becomes `$`.
     - The words are `add sub mul div mod and or xor shl shr eq ne lt le gt ge compl`, and `WORD_assign` for the compound ones.
     - So: `operator$add$Vec2$Vec2`, `operator$sub$Vec2` (unary), `operator$add_assign$$Vec2$Vec2`, `operator$add$Vec$2$$Vec$2$`.
     - Two that collide, `operator+(*[]int, Vec2)` and `operator+([]*int, Vec2)`, are told apart as `instance_symbol` does: `$2`, `$3`, ... after the later, among the symbols of that token's operators and their instances.
     - No Rig name has a `$`, so no symbol is a procedure's. And `operator` is a keyword, so no procedure or generic is named `operator` and no instance's symbol (`max$T$int`) starts with `operator$` (settled by the maintainer, Q6). `proc_symbol` returns `proc->symbol` when it is set.
   - **Not a value:** an operator is in no scope, and `operator` is a keyword, so `f := operator+;` and `x := operator+(a, b);` are parse errors (`expected an expression, found 'operator'`); a statement `operator+(a, b);` starts with `operator`, so it gets Decision 2's `an operator is declared at the top level, ...`. Nothing more is needed.
5. **Which uses look for an operator** (Task 2, spec 7.13, 5.3 to 5.8).
   - In order: a comparison of types (spec 5.20) and a tag test (`s == .circle`) are taken first, as today.
   - The operands are checked with `check_value` or `check_member_operand`, as each operator does today. A `.{...}` or a `.NAME` keeps its waiting type for now.
   - If `builtin_operator_takes(op, left, right, zero)`, it's the built-in, as today (Fact 5). That holds for:
     - two values of one enum type under a comparison, or one and a `.NAME` under `==` or `!=`;
     - a flags value under a comparison, `|`, `&` or `^`, with one of its own type, the constant `0` (`zero`: the type alone can't tell `f | 0` from `f | 1`, which today is refused), or a `.NAME` under `== != | & ^`;
     - `~` of a flags value;
     - `|= &= ^=` of a flags target, with a value of its type, `0` or a `.NAME`.

     So an enum's comparisons and a flags type's operators still fold and decide `#if`s.
   - Otherwise an operator is looked for when a **typed** operand's type takes operators and `Checker.operators[op]` isn't empty. A `.{...}`, a `.NAME`, `null` or an untyped constant is never what makes the search: `.{1, 2} + .{3, 4}` stays today's literal error.
   - With no operator chosen, the built-in path runs on the same operands. It reports the waiting operands as `check_operand` did (`check_default_type`) and then says today's message.
   - `&& || !`, the unary `*` and the switch never look. A switch's cases are compared by the built-in `==` and must be known while compiling, so a switch on a struct stays refused, `operator ==` or not (spec 6.14).
6. **Choosing one** (`use_operator`, Task 2, spec 7.13).
   - **Candidates:** `Checker.operators[op]` with as many parameters as there are operands (`-` has both kinds). Each is resolved first (`check_proc_signature`). One with `had_errors` is skipped silently.
   - **Matching a non-generic** declaration against the operands, in parameter order:
     - a typed operand matches only its parameter's exact type: no implicit conversion, neither a narrower integer nor a `using` struct's pointer;
     - an untyped integer constant matches an integer or float parameter, and an untyped float constant a float one;
     - a `.NAME` matches an enum that has that member, or a tagged union whose `void` member it names. This is probed without a message;
     - a `.{...}` matches a struct or union parameter, a `.[...]` an array or view, and `null` a pointer or procedure parameter.
   - The match is **exact** when every untyped constant is at its default type (an integer at `int`, a float at `float32`) and there is no waiting operand. It is **by conversion** otherwise.
   - `#symmetric` (Decision 7) tries the swapped order when the direct one doesn't match, so a declaration matches at most once.
   - **Ranking** (Q1): exact beats by conversion. At the same level, a non-generic declaration beats a generic one. Two or more at the best level and kind are `'+' of 'Vec2' and 'int' matches 2 operators equally: 'operator+(Vec2, float32)' at PATH:L:C and 'operator+(Vec2, s32)' at PATH:L:C`, at the operator. All of them are named, in declaration order, joined by `, ` and a last ` and `, each at its `operator` keyword. A unary use says `'-' of 'Vec(2)' matches ...`, and a compound one `'+=' of 'Vec2' and 'int' ...`. Operand types are named by `type_name`, so an untyped integer is `'int'` (Fact 5). The use then has no type, and nothing more is said.
   - **Once chosen:** each untyped or waiting operand converts to its parameter's type (`check_convert`, else `report_no_conversion`), so `v * 300` with `(Vec2, u8)` is `300 doesn't fit in 'u8'`. The use's type is the operator's result.
   - The made call then goes through `check_call_context`, with the operator's name and the operator's position. In a `#c_call` body outside a push, that is `'operator+(Vec2, Vec2)' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`. In a default value, the default then needs a context.
7. **`#symmetric`** (spec 7.13). It serves its operands in either order: `s * v` calls `operator*(Vec2, float32)` with `v` first. The operands are still worked out left to right, `s` then `v` (`Ast_Call.reversed`), and then the procedure is called. With both orders matching one declaration, which only a generic's instance can do (`(a: $T, b: Vec2)` given two `Vec2`s), the direct order is taken.
8. **The made call** (Tasks 2 and 3).
   - `Ast_Binary.call` or `Ast_Unary.call` is an `Ast_Call` at the operator, with `start` the use's start. Its callee is an `Ast_Name` at the operator whose `decl` is the procedure: never checked as a value, as any call's callee. Its `proc` is the operator or its instance. Its `args` are the operands in parameter order. Its `type` is the result.
   - `!=` with no `!=` matching, but `==` matching, is `negated`: the call is `==`'s, and lowering flips its `i1`. A declared `!=` that matches comes first.
   - **Never a constant** (spec 5.9): a use of an operator runs a procedure, so it is never folded, of constants too:
     - `X :: A + A;` is the existing `the value of constant 'X' isn't known while compiling`;
     - a body's `#if A == A` is `the condition of '#if' must be known while compiling`;
     - `#run (A + A)` is how to get one, and `X :: #run (Mode.A + 1);` is a `Mode` constant.
   - **Top-level `#if`** (Fact 10). While a condition is decided (`c->deciding`), a typed operand whose type takes operators, with `Checker.operators[op]` not empty, makes the use `a top-level #if's condition can't run code while compiling, for now`, at the operator. Nothing is matched there. A decider knows only the base's declarations, so an operator declared in an `#if`'s branch isn't seen there, and the use gets the built-in's message. The spec says so.
   - **Not a statement:** `a + b;` stays `only a call can be a statement, for now`.
   - **The walk** (`check_run.cpp`) takes a node with a `call` as that call: it reaches the procedure, and its operands once, as the call's arguments. `push_operands` and `walk_expression` treat it so. An `Ast_Assign` with a `call` or `derived` walks it.
   - **Lowering:**
     - a binary or unary node with a `call` lowers it (`lower_call`), then flips the `i1` when `negated`;
     - `lower_call_results` works out a `reversed` call's two arguments last first, then passes them in order;
     - an aggregate result is the call's temporary, as any call's, so `(a + b).x`, an `Any` of `a + b`, and an operand of another operator work as they do with a call.
9. **Compound assignment** (Task 3, spec 6.4, 7.13). `x op= e` takes the built-in when `builtin_operator_takes` does (numbers, pointers, flags, as today). Otherwise, when a typed `x` or `e` takes operators:
   1. **Declared:** `use_operator` on `op=`, with the operands `*x` (an `Ast_Unary` made at `x`, of type `*T`) and `e`. `Ast_Assign.call` is that call, and lowering emits it as the statement. `x` is worked out once, as an address, then `e`, then the call, which matches spec 5.18's "An assignment works out its target's place ... before it evaluates the value".
   2. **Derived:** otherwise `use_operator` on `op` with the operands `x` and `e`. `Ast_Assign.derived` is that call, and its result must be `x`'s type exactly: `'+=' needs an operator that returns a 'Vec3', and 'operator+(Vec3, Vec2)' returns a 'Vec4'`, at the `+=`. Lowering works out `x`'s address once (`lower_address`) and reads `x` there. That value is the call's first argument: `lower_call_results`' `first`, copied as `lower_argument` copies an aggregate. Then come `e` and the call, and the result is stored at the address.
   3. **Neither:** today's message (`'+=' needs numbers, not 'Vec2'`).

   An ambiguity in either step is said as in Decision 6, with `'+='`. `#symmetric` serves the derived form as it serves `op`, and never a declared `op=`.
10. **Reconciled with what landed** (#226, #227, #228, #243, #246; Task 4).
    - **`$N` through `Vec($N)`:** a parameter pattern binds a constant from an instance's argument by #227's `match_type` (Fact 6). Choosing runs it quietly (`match_operator_patterns`), and an untyped constant at a `$T` binds its default type, as `infer_bindings` does. That match counts as exact. A `.NAME`, `.{...}` or `null` at a `$T` doesn't match. The constant parameters are #226's, scalars and strings (settled).
    - **Matching** (`match_operator_patterns`): `match_type` binds, but passes any operand at a part that names only bound parameters, or none (Fact 6), so after it each typed operand must still be exactly its parameter's type with the bindings put in, and an untyped one must convert as Decision 6 says: `Vec(2) + Vec(3)` matches no `(a: Vec($N), b: Vec(N))`, and gets the built-in's message. The type with the bindings put in is compared with the operand's, never made: resolving `Vec(N)` could make a struct instance and run its `#modify` (#228), which is neither quiet nor needed, since a struct instance that doesn't exist yet can't be the operand's type.
    - **Instances:** the chosen generic goes through `check_instance(c, generic, operands, callee, at)` (Fact 6): `operands` an `Array<Ast *>` in parameter order, `callee` the made call's `Ast_Name`, `at` the operator. It is cached and shared program-wide by bindings, as any generic's instances are: one `operator+(Vec(2), Vec(2))` for every use with `Vec(2)` operands, in any file, a `#run` or an instance's body.
    - **Instance naming:** #226 names an instance by its bindings, `max(T = int)`. An operator's instance is named by its parameter types instead (Decision 4). `operator+(N = 2)` would name two different generic operators' instances alike, and wouldn't say which operator it is.
    - **The chain:** `make_instance` keeps `chain_line`'s form with the generic's name: `    in 'operator+(Vec($N), Vec(N))' with N = 2, called at PATH:L:C`, the place being the operator. So an error in the instance's body names the instance and the use (the anti-goal).
    - **`#modify` on a generic operator:** allowed, as on any generic procedure (#228), written after `#symmetric` and `#no_abc`. It runs once per set of bindings given, in `check_instance`.
      - A refusal is the use's error, said at the operator: `'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors`. It is not a reason to choose another candidate (Q2). Choosing ends before the block runs.
      - A failure, a changed binding and the block using its own operator (`... can't be used in its own #modify, which decides its instances`) are as #228 has them.
    - **Settled earlier and unchanged:**
      - no `$` defaults (an operator takes no default anyway);
      - only structs take parameters;
      - a struct's parameters aren't read from outside it (`m.K`), so a body reads `N` from its own binding;
      - a `#modify` block holds types as handles;
      - no `cast(Type)`.
    - **gdb's C++ reading (#246):** an operator's name shows as written in gdb (Fact 9), unlike a struct named `Box(*u8)`. The one quirk is gdb's quoting of a name with `<`, which spec 10.7 states and the gdb test pins.
11. **Enums, flags, unions, structs** (spec 3.9, 3.18, 3.19, 3.20, 5.6).
    - **Structs and unions** have no built-in `==` (`takes_equality`), so a declared `operator ==` gives them one, and `!=` with it. Without one, today's message stays.
    - **Enum arithmetic:** an enum has the six comparisons built in, and no other operator. An operator declared on it is the one way to give it `+`, `-`, `~`, `|` and the rest: `operator + :: (m: Mode, n: int) -> Mode`. Its comparisons can't be replaced (Decision 3), and with a declared `operator + :: (m: Mode, n: int)`, `Mode.A < Mode.B` is still a constant.
    - **`enum_flags`:** `| & ^ ~` and `|= &= ^=` of its own type are built in and can't be replaced. It may get any other: `+`, `|` with a typed `int`, `-`.
    - **Tagged unions:** a tag test stays built in, whatever is declared. `s == t` of two tagged unions, refused today, may be declared.
12. **`#run` and the interpreter** (Tasks 2 and 5, spec 7.8, 10.8). The walk reaches an operator through its call, so a `#run`'s code may use operators, and a `#modify` block's may too. A failure inside one, at run time or in a `#run`, names its frame by the operator's name: `    in operator/(Money, int) (PATH:L:C)`.
13. **VS Code** (Task 1). `operator` gets `keyword.other.rig` through `test_grammar.cpp`'s `KEYWORD_SCOPES`. A new first rule in `declarations` matches `\b(operator)\s*(<<=|>>=|<<|>>|<=|>=|==|!=|\+=|-=|\*=|/=|%=|&=|\|=|\^=|[-+*/%&|^<>~])\s*(::)` and scopes:
    1. `keyword.other.rig`;
    2. `entity.name.function.rig`, since it names the procedure;
    3. `keyword.operator.declaration.rig`.

    `#symmetric` is already a directive (Fact 11). The extension's version goes to 0.13.0, so the PR has the `editor` label.
14. **Docs** (Task 4).
    - **`site/features.md`, "Procedures":** after the `#modify` clause, add: "operators declared for structs, unions and enums, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, chosen by their operands' types, generic ones too (`operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N)`), with `#symmetric` serving `2 * v` as `v * 2`, `!=` and `+=` worked out from `==` and `+` unless declared, and named `operator+(Vec2, Vec2)` in a debugger".
    - **README:** one new line after line 88: "**Operators for your own types:** `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }` on structs, unions and enums, generic ones too, with `#symmetric` for either order."
15. **Test names.**
    - Task 1: `tests/errors/operator_declarations`.
    - Task 2: `tests/run/operators` (`.out`, `.build.out`), `tests/run/operators_enums` (`.out`), `tests/errors/operator_uses`.
    - Task 3: `tests/run/operator_assignments` (`.out`, `.build.out`), `tests/errors/operator_assignments`.
    - Task 4: `tests/run/operators_generic` (`.out`, `.build.out`, with `tests/run/load/operators_generic.rig`), `tests/errors/operators_generic`.
    - Task 5: `tests/errors/operator_run_failure`, `tests/debug/operators` (`.rig`, `.gdb`, `.gdb.expect`, `.cdb`, `.cdb.expect`).

## Review Focus

1. **Each operand once, left to right, then the call.**
   - `#symmetric` swapping operands with side effects: `next() * v`, `v * next()`.
   - A derived `!=`.
   - A declared and a derived `items[pick()] += d`.

   Expected: the operands' prints in source order, each once, then the operator's own print. `pick` is called once per statement. Tests: Task 2's `tests/run/operators` (its `order` lines), Task 3's `tests/run/operator_assignments`.
2. **Built-ins untouched next to declared operators.**
   - With `operator + :: (m: Mode, n: int)`, `operator | :: (f: Look, n: int)` and `operator == :: (a: Shape, b: Shape)` declared, these stay built in, constant where they are today, and work in a body's and a top-level `#if`:
     - `Mode.A < Mode.B`, `m == .B`;
     - `Look.R | .G`, `f | 0`, `~f`, `f |= .G`;
     - `s == .circle`, `p == q` on `*Vec2`.
   - `f | n` with a typed `int n` takes the operator.
   - Every existing `.err` is unchanged.

   Test: Task 2's `operators_leave_builtins_alone`.
3. **Aggregate results going on.**
   - `(a + b).x`, `-(a + b) * 2`, `print("{}", a + b)` (an `Any` of a temporary);
   - `return a + b;`, an argument `f(a + b)`, `X :: #run (A + B);` baked as a constant struct;
   - a generic `sum :: (values: []$T) -> T` whose body's `t += it` uses `Vec2`'s operator.

   Expected: the same values compiled and interpreted, and a `.build.out` from a top-level `#run`. Tests: Task 2's `tests/run/operators`, Task 4's `tests/run/operators_generic`.
4. **Untyped operands and ranking.**
   - `v * 2` with only `(Vec2, float32)`: converts.
   - With `(Vec2, int)` as well: exact wins, and `v * 2.5` takes `float32`.
   - With `(Vec2, s32)` and `(Vec2, float32)`: ambiguous, both named.
   - `v * 300` with `(Vec2, u8)`: the fit error.
   - `m + .B`, and `v + .{1, 2}`.
   - `.{1, 2} + .{3, 4}`: today's literal error.
   - A typed `x: s32` with only `(Vec2, float32)`: today's `'*' needs numbers, not 'Vec2'`.

   Test: Task 2's `operators_convert_untyped_operands`.
5. **Generic operators' instances.**
   - `Vec(2) + Vec(2)` from `main`, from a `#load`ed file, from a `#run` and from a generic's body make one instance, `operator+(Vec(2), Vec(2))`, whose symbol isn't `operator-(Vec(2), Vec(2))`'s or a non-generic `operator+(Vec2, Vec2)`'s.
   - A `#modify` refusing `N = 0` is said at the `+`.
   - An error in the instance's body names the instance and the use.
   - gdb and cdb stop in the instance by its name.

   Tests: Task 4's `generic_operators_share_instances` and `tests/errors/operators_generic`, Task 5's `tests/debug/operators`.

---

### Task 1: Declarations

**Spec sections:**
- New **7.13 Operators**, its first part:
  - the syntax;
  - which operators;
  - the parameters, the results and a type of the program's own;
  - built-ins not replaced;
  - `#symmetric`'s rules;
  - twice declared;
  - the name in messages and the debugger, and the symbol;
  - not a value;
  - every message of Decisions 2 and 3;
  - a ```` ```rig error ```` block with its output.
- 2.6 (`operator` in the table, which is reflowed, and a sentence: it starts an operator's declaration, section 7.13, and is a syntax error anywhere else).
- 2.7 ("fifteen"; `#symmetric`'s bullet and placement rules).
- 4.1 and 4.6 (an operator declaration declares no name).
- 7.1 (a pointer to 7.13).
- A.2 (`OperatorDecl`, `TopLevel`).
- Appendix B (`operator`: "an operator for a program's own types | 7.13, 2.6"; `#symmetric`: "an operator that also serves its operands swapped | 7.13, 2.7").
- 9.3.

**Files:**
- Modify: `src/lexer.h`, `src/lexer.cpp` (`TOKEN_OPERATOR`, `KEYWORDS`), `src/tokens.cpp` (its name)
- Modify: `src/parser.cpp` (`parse_operator`, `parse_declaration`, `parse_procedure`'s loop, `parse_statement`, the recovery of Fact 2), `src/parser.h` (grammar comment)
- Modify: `src/ast.h`, `src/ast.cpp` (the `Ast_Proc` fields, `operator_can_be_declared`, `operator_word`, the dump, `ast_clone` copying `op`, `is_symmetric` and `symmetric_pos`)
- Modify: `src/check.h`, `src/checker.cpp` (`declare_top_level`, `resolve_signature`, `check()`'s duplicate pass, `free_checker_fields`, `check_operator_declaration`, `operator_name`, `operator_symbol`, `type_takes_operators`, `builtin_operator_takes`), `src/checker.h`
- Modify: `src/check_generic.cpp` (`written_type_text` no longer `static`, declared in `check.h`: `operator_name` and `#symmetric`'s check of a generic's written types, in `checker.cpp`, need it; Fact 13)
- Modify: `src/lower.cpp` (`proc_symbol`)
- Modify: `editors/vscode/syntaxes/rig.tmLanguage.template.json`, `rig.tmLanguage.json` (regenerated), `editors/vscode/README.md`, `package.json`, `vsix/extension.vsixmanifest`
- Create: `tests/errors/operator_declarations.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, `tests/unit/test_checker.cpp`, `tests/unit/test_ir.cpp`, `tests/unit/test_grammar.cpp`, `tests/unit/helpers.cpp` (`operator_named`), `editors/vscode/test/check.js`

**Interfaces** (Produces):
```cpp
// lexer.h
TOKEN_OPERATOR,  // operator: declares an operator for a program's own types (spec 7.13)
// ast.h
// Ast_Proc gains:
Token_Kind op;            // an operator's token (spec 7.13), TOKEN_PLUS ... TOKEN_SHIFT_RIGHT_EQUAL; TOKEN_OPERATOR
                          // on a broken operator's entry (broken_entry, its first token 'operator'), whose token
                          // may be none that can be declared; TOKEN_EOF for any other procedure. pos is the
                          // 'operator' keyword
bool is_symmetric;        // #symmetric
Position symmetric_pos;   // where that #symmetric is written
String symbol;            // an operator's symbol, set with its name by its check; empty for any other
bool operator_can_be_declared(Token_Kind op);  // OverloadOp (Decision 2)
const char *operator_word(Token_Kind op);      // "add" for +, "add_assign" for +=, ... (Decision 4)
// check.h
// Checker gains:
Array<Ast_Proc *> operators[TOKEN_KIND_COUNT];  // the operators declared, by token, in declaration order
                                                // (declare_top_level); never an instance
bool type_takes_operators(Type *t);             // a struct, a union, a tagged union or an enum
bool builtin_operator_takes(Token_Kind op, Type *left, Type *right, bool zero);  // right null for ~ and unary -;
                                                // for op=, left is the target's type; zero: the operand that
                                                // isn't the flags value is the constant 0 (spec 3.18), false
                                                // for a declaration's parameter types (Decision 5)
String written_type_text(Checker *c, Ast_Type *written);  // check_generic.cpp's, no longer static (Fact 13)
void check_operator_declaration(Checker *c, Ast_Proc *proc);  // resolve_signature: Decision 3, then name and
                                                              // symbol; a declaration only
void check_operator_duplicates(Checker *c);     // check()'s declarations pass (Decision 3)
String operator_name(Checker *c, Ast_Proc *proc);    // Decision 4: resolved types, or a generic's written ones
String operator_symbol(Checker *c, Ast_Proc *proc);  // Decision 4, numbered against the token's operators
// tests/unit/helpers.cpp
static Ast_Proc *operator_named(Ast_File *f, const char *name);  // a checked operator declaration by its name
```

- [ ] **Step 1: Write the failing tests.**
  - `test_parser.cpp`, `parses_operators`:
    - Source: `operator * :: (v: Vec2, s: float) -> Vec2 #no_abc #symmetric { return v; }\noperator += :: (a: *Vec2, b: Vec2) { }\noperator - :: (v: Vec2) -> Vec2 { return v; }\n`.
    - Expected dump: `(proc operator* (params (v Vec2) (s float)) (returns Vec2) (no_abc) (symmetric) (block (return (name v))))\n(proc operator+= (params (a (ptr Vec2)) (b Vec2)) (block))\n(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n`.
    - The first's `op` is `TOKEN_STAR` and its `pos` the keyword's (1:1).
  - `operator_syntax_mistakes`: each case alone, exactly the message of Decision 2 at its token:
    - `operator && :: (a: Vec2, b: Vec2) -> bool { }` → the `can't be overloaded` message, at `&&`
    - `operator [] :: (a: Vec2, i: int) -> int { }` → the same, with `'['`
    - `operator foo :: (a: Vec2) { }` → `expected an operator, found identifier 'foo'`
    - `operator + (a: Vec2, b: Vec2) -> Vec2 { }` → `expected '::', found '('`
    - `operator + :: 5;` → the `an operator is a procedure` message
    - `operator + :: (a: Vec2, b: Vec2) -> Vec2 #foreign libc;` → `an operator takes no '#foreign'`
    - `operator + :: (a: Vec2, b: Vec2) -> Vec2 #c_call { }` → `an operator takes no '#c_call'`
    - `f :: (a: int) #symmetric { }` → the `#symmetric is for an operator` message
    - `operator * :: (v: Vec2, s: float) -> Vec2 #symmetric #symmetric { }` → `'#symmetric' is written twice`
    - `main :: () { operator + :: (a: Vec2, b: Vec2) -> Vec2 { } }` → the `declared at the top level` message, at `operator`
    - `operator := 1;`, and `main :: () { operator := 1; }` → the `'operator' is a keyword` message, at `operator`

    Then the recovery: `operator && :: (a: Vec2) { }\nmain :: () { }\n` gives that one message and still parses `main`.
  - `test_checker.cpp`, under `// Issue #229: operators (spec 7.13).`, with Preload:
    - `operator_declarations_are_checked`:
      - Source: `Vec2 :: struct { x: float; y: float; }\noperator + :: (a: Vec2, b: Vec2) -> Vec2 { return a; }\noperator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return v; }\noperator += :: (a: *Vec2, b: Vec2) { }\noperator - :: (v: Vec2) -> Vec2 { return v; }\noperator == :: (a: Vec2, b: Vec2) -> bool { return true; }\nMode :: enum { A; B; }\noperator + :: (m: Mode, n: int) -> Mode { return m; }\nmain :: () { }`.
      - Expected: no messages. `operator_named` finds `operator+(Vec2, Vec2)` (symbol `operator$add$Vec2$Vec2`), `operator*(Vec2, float32)` (`operator$mul$Vec2$float32`), `operator+=(*Vec2, Vec2)` (`operator$add_assign$$Vec2$Vec2`), `operator-(Vec2)` (`operator$sub$Vec2`), `operator==(Vec2, Vec2)` and `operator+(Mode, int)`.
      - Read through a decider made on the checked tree (`check_decider_new`, then `check_decider_free`), since check()'s `Checker` is gone by then (Fact 4): its `operators[TOKEN_PLUS].count` is 2, and its `top_level` has neither `operator+` nor `operator+(Vec2, Vec2)`.
    - `operator_declaration_mistakes`: each case alone, with `Vec2`, `Mode :: enum { A; B; }` and `Look :: enum_flags { R; G; }` declared, exactly its Decision 3 message at its place:
      - `operator + :: (a: Vec2) -> Vec2 { return a; }`
      - `operator - :: (a: Vec2, b: Vec2, c: Vec2) -> Vec2 { return a; }`
      - `operator ~ :: (a: Vec2, b: Vec2) -> Vec2 { return a; }`
      - `operator += :: (a: *Vec2) { }`
      - `operator + :: (a: int, b: string) -> int { return a; }`
      - `operator + :: (a: $T, b: $U) -> T { return a; }`
      - `operator += :: (a: Vec2, b: Vec2) { }` (not a pointer)
      - `operator += :: (a: *Vec2, b: Vec2) -> Vec2 { return b; }`
      - `operator + :: (a: Vec2, b: Vec2) { }` (`returns one value, not none`)
      - `operator == :: (a: Vec2, b: Vec2) -> int { return 0; }`
      - `operator < :: (a: Mode, b: Mode) -> bool { return true; }`
      - `operator | :: (a: Look, b: Look) -> Look { return a; }`
      - `operator ~ :: (a: Look) -> Look { return a; }`
      - `operator |= :: (a: *Look, b: Look) { }`
      - `operator + :: (a: Vec2, b: Vec2 = .{}) -> Vec2 { return a; }`
      - `operator + :: (a: Vec2, b: ..Vec2) -> Vec2 { return a; }`
      - `operator + :: ($T: Type, b: Vec2) -> Vec2 { return b; }`
      - `operator - :: (a: Vec2) -> Vec2 #symmetric { return a; }`
      - `operator - :: (a: Vec2, b: float) -> Vec2 #symmetric { return a; }`
      - `operator + :: (a: Vec2, b: Vec2) -> Vec2 #symmetric { return a; }`
      - two `operator + :: (a: Vec2, b: Vec2) -> Vec2` → `already declared`, at the second
      - `operator * :: (v: Vec2, s: float) -> Vec2 #symmetric` and `operator * :: (s: float, v: Vec2) -> Vec2` → `already served`, at the second

      Then `operator + :: (a: Vec2, b: Vec2) -> Vec2 { }` → `'operator+(Vec2, Vec2)' must return a value on every path, and this one reaches its end`, by its name.
    - `Mode`'s `operator + :: (m: Mode, n: int)` and `operator - :: (m: Mode) -> Mode` check, with no messages.
  - `test_ir.cpp`, `operators_are_named_by_their_operands`: the program IR of `operator_declarations_are_checked`'s source has procs named `operator$add$Vec2$Vec2`, `operator$sub$Vec2` and `operator$add_assign$$Vec2$Vec2`, with `source_name` `operator+(Vec2, Vec2)`, `operator-(Vec2)` and `operator+=(*Vec2, Vec2)`.
  - `test_grammar.cpp`: `{"operator", KEYWORDS_OTHER}` in `KEYWORD_SCOPES`.
  - `check.js`, `the grammar colours an operator's declaration`:
    - `assertScopes('operator + :: (a: Vec2, b: Vec2) -> Vec2 {', { operator: 'keyword.other.rig', '+': 'entity.name.function.rig', '::': 'keyword.operator.declaration.rig', Vec2: TYPE })`;
    - `'operator <<= :: (v: *Vec2, n: int) {'` gives `<<=` `entity.name.function.rig`;
    - `'operator * :: (v: Vec2, s: float) -> Vec2 #symmetric {'` gives `#symmetric` `keyword.other.directive.rig`;
    - in `x := a + b;` the `+` stays `keyword.operator.arithmetic.rig`.
  - `tests/errors/operator_declarations.rig`: `operator_declaration_mistakes`' cases, each its own declaration, so that each message is said once. Its `.err` lists them in source order.
- [ ] **Step 2: Run** the Windows build, `.\bin\unit-tests.exe operator`, `.\bin\run-tests.exe` and `node editors/vscode/test/check.js`. The new tests fail, and so does `test_grammar`'s scope check once the keyword is added.
- [ ] **Step 3: Implement** Decisions 2 to 4 and 13:
  - the keyword, the parser and the AST;
  - in `declare_top_level`, an operator is added to `c->operators[op]` and never to `c->top_level`, and a broken one is skipped; `free_checker_fields` frees each `operators` list;
  - `check_operator_declaration`, called by `resolve_signature` when `proc->op` is set and `proc->instance` is null;
  - `check_operator_duplicates` in `check()`'s declarations pass, after the loop;
  - `proc_symbol`;
  - the VS Code rule, regenerated with `$env:RIG_BLESS='1'; .\bin\unit-tests.exe vscode_grammar; Remove-Item Env:RIG_BLESS`;
  - version 0.13.0 in `package.json` and the manifest, and the README's version list gaining "0.13.0 `operator` coloured as a keyword, and the operator it declares as a procedure's name".

  Update the spec, `checker.h` and the grammar comment as listed.
- [ ] **Step 4: Run all tests** on both hosts, `check.js` included.
- [ ] **Step 5: Commit** `Declare operators for a program's own types`. Push.

### Task 2: Binary and unary uses

**Spec sections:**
- 7.13, grown:
  - which uses look, the built-ins first (Decision 5);
  - choosing, untyped operands and ranking (Decision 6);
  - `#symmetric` at a use (Decision 7);
  - `!=` from `==`;
  - precedence and order of evaluation;
  - never a constant;
  - the context;
  - top-level `#if`;
  - a ```` ```rig ```` block with its output (`Vec2` `+`, `*` `#symmetric`, `==`/`!=`, unary `-`, `Mode + int`) and a ```` ```rig error ```` block with an ambiguity.
- 3.9 ("Structs are compared by no built-in operator; a program may declare `==`, section 7.13").
- 3.18's **Operators** ("No other operator is built in for an enum; a program may declare one, section 7.13; the built-in ones can't be replaced").
- 3.19 and 3.20's **Comparison**.
- 5.2 (a declared operator has its built-in's precedence).
- 5.3, 5.5, 5.6 and 5.8 (each: on a struct, union or enum operand, a declared operator, 7.13).
- 5.9 (an operator's use is no constant).
- 5.18 (an operator's operands, left to right, then its call, `#symmetric` too).
- 6.14 (a switch never uses a declared `==`).
- 4.9 (a top-level `#if`'s condition can't use one).
- 9.3.

**Files:**
- Modify: `src/ast.h` (`Ast_Binary.call`, `.negated`, `Ast_Unary.call`, `Ast_Call.reversed`), `src/check_expr.cpp` (`check_binary`, `check_unary`, the Operators section), `src/check_run.cpp` (`push_operands`, `walk_expression`), `src/lower.cpp` (`lower_expr`'s `AST_BINARY` and `AST_UNARY`, `lower_call_results`' `reversed`), `src/check.h` (`use_operator`), `src/checker.h`
- Create: `tests/run/operators.rig`, `.out`, `.build.out`; `tests/run/operators_enums.rig`, `.out`; `tests/errors/operator_uses.rig`, `.err`
- Test: `tests/unit/test_checker.cpp`, `tests/unit/test_ir.cpp`

**Interfaces:**
- Consumes: Task 1's `Checker.operators`, `type_takes_operators`, `builtin_operator_takes`, the operators' names.
- Produces:
```cpp
// ast.h
// Ast_Binary gains: Ast_Call *call;  // its operator's call (spec 7.13), made by the checker: args the operands in
//                                    // parameter order; null for a built-in operator
//                   bool negated;    // != worked out as !(a == b): call is =='s
// Ast_Unary gains:  Ast_Call *call;
// Ast_Call gains:   bool reversed;   // a #symmetric operator's swapped use: args[1], the left operand, is worked
//                                    // out first
// check_expr.cpp, declared in check.h: checker.cpp's check_assign, included before it, calls it in Task 3
// (Fact 13)
// The operator `op` chosen for `operands` (1 or 2, as written, left first), made into its call at `at`: Decision 6.
// `written` is the operator as written, which its messages name: `op` for a binary or unary use, and op= for
// both of Task 3's steps, which name their first operand by x's type ('+=' of 'Vec2' and 'int', Decision 9).
// Null with *said false when none matches (nothing said); null with *said true after an ambiguity or a
// conversion's error. Task 3 calls it for op= too.
Ast_Call *use_operator(Checker *c, Token_Kind op, Token_Kind written, Ast **operands, s64 count, Position at,
                       bool *said);
```

- [ ] **Step 1: Write the failing tests.** The `test_checker.cpp` tests use Preload, and a common source `OPERATORS`:
  ```rig
  Vec2 :: struct { x: float; y: float; }
  operator + :: (a: Vec2, b: Vec2) -> Vec2 { return .{a.x + b.x, a.y + b.y}; }
  operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { return .{v.x * s, v.y * s}; }
  operator == :: (a: Vec2, b: Vec2) -> bool { return a.x == b.x && a.y == b.y; }
  operator - :: (v: Vec2) -> Vec2 { return .{-v.x, -v.y}; }
  Mode :: enum { A; B; C; }
  operator + :: (m: Mode, n: int) -> Mode { return cast(Mode) (cast(int) m + n); }
  ```
  - `operators_choose_by_operand_types`:
    - Source: `main :: () { a := Vec2.{1, 2}; b := a + a; c := a * 2; d := 2 * a; e := a == b; f := a != b; g := -a; m := Mode.A + 1; h := a + .{3, 4}; }`.
    - Expected: no messages. `b`, `c`, `d`, `g` and `h` are `Vec2`, `e` and `f` `bool`, `m` `Mode`.
    - `d`'s binary has a `call` whose `proc` is `operator*(Vec2, float32)`, `reversed` true, `args[0]` the `a`.
    - `f`'s is `negated`, with `operator==(Vec2, Vec2)`.
    - `g`'s unary has a `call`.
    - None of them `is_constant`.
  - `operators_leave_builtins_alone` (Review Focus 2):
    - Source: `OPERATORS` plus `Look :: enum_flags { R; G; }`, `operator | :: (f: Look, n: int) -> Look { return f; }`, `Shape :: union #tagged { circle: float; empty: void; }`, `operator == :: (a: Shape, b: Shape) -> bool { return true; }`.
    - Its `main` has `k :: Mode.A < Mode.B; #if Mode.A < Mode.B { } m := Mode.B; t := m == .B; f := Look.R | .G; z := f | 0; n := 1; u := f | n; s: Shape; w := s == .circle; v := s == s; p: *Vec2; q := p == p; f |= .G;`.
    - Expected: no messages. `k` is a constant. The binaries of `t`, `f`, `z`, `w` and `q` have no `call` (`w`'s has `tag_member` 0), and those of `u` and `v` have one.
    - A top-level `#if Mode.A < Mode.B { X :: 1; }` declares `X`.
  - `operators_convert_untyped_operands` (Review Focus 4), each alone, exactly:
    - `OPERATORS`, `c := a * 2.5;` → no messages
    - with `operator * :: (v: Vec2, s: int) -> Vec2` added, `c := a * 2;` → no messages, the `int` one chosen, and `a * 2.5` the `float32` one
    - with only `operator * :: (v: Vec2, s: s32)` and `operator * :: (v: Vec2, s: float32)` → `'*' of 'Vec2' and 'int' matches 2 operators equally: 'operator*(Vec2, s32)' at test.rig:L:1 and 'operator*(Vec2, float32)' at test.rig:L:1`, at the `*`
    - with only `operator * :: (v: Vec2, s: u8)`, `a * 300` → `300 doesn't fit in 'u8'`, at `300`
    - `x: s32 = 2; c := a * x;` with only `(Vec2, float32)` → `'*' needs numbers, not 'Vec2'`
    - `c := .{1, 2} + .{3, 4};` → today's literal message
    - `n := m + .B;` with `operator + :: (m: Mode, n: Mode) -> Mode` added → no messages
  - `operator_use_mistakes`, each alone, exactly:
    - `A :: Vec2.{1, 2}; X :: A + A;` → `the value of constant 'X' isn't known while compiling`
    - in a body, `#if A == A { }` → `the condition of '#if' must be known while compiling`
    - at the top level, `#if A == A { Y :: 1; }` → `a top-level #if's condition can't run code while compiling, for now`, at the `==`
    - in a body, `#if #run (A == A) { }` → no messages
    - `a + a;` → `only a call can be a statement, for now`
    - `cb :: () #c_call { a := Vec2.{1, 2}; b := a + a; }` → `'operator+(Vec2, Vec2)' needs a context; a #c_call procedure has none until it pushes one, as in push_context default_context { ... }`, at the `+`
  - `test_ir.cpp`, `symmetric_operands_are_worked_out_left_to_right`: the IR of `d := f() * v;`, with `f :: () -> float`, has `f`'s call before the call of `operator$mul$Vec2$float32`, whose visible arguments are `v`'s copy, then `f`'s result.
  - `tests/run/operators.rig` (Basic's `print`), lines (Review Focus 1 and 3):
    - `a + b`, `a * 2`, `2 * a`, `-a`, `a == b`, `a != b` printed;
    - `(a + b).x`, `-(a + b) * 2`, `print("{}", a + b)`;
    - `twice(a + b)`, with `twice :: (v: Vec2) -> Vec2 { return v + v; }`;
    - `X :: #run (A + B);` printed;
    - `order`: `next(1) * at(2)` and `at(3) * next(4)`, where each helper prints its number and returns a value, and the operator prints `op`, giving `1 2 op 3 4 op`. Also `at(5) != at(6)`, giving `5 6 ==`.

    A top-level `#run { print("{}\n", A + B); }` → its `.build.out`.
  - `tests/run/operators_enums.rig`:
    - `Mode + int` and `Mode - Mode` (declared);
    - `~` on a non-flags `Mode`;
    - `Look + Look` on an `enum_flags`, next to its built-in `|`;
    - a union `Value`'s `==`;
    - a tagged union `Shape`'s `==`, beside `s == .empty`;
    - `R :: #run (Mode.A + 2);` printed as `C`.
  - `tests/errors/operator_uses.rig`: `operators_convert_untyped_operands`' ambiguity and fit error, and `operator_use_mistakes`, in source order.
- [ ] **Step 2: Run**; the new tests fail.
- [ ] **Step 3: Implement** Decisions 5 to 8, 11 and 12:
  - `use_operator` and its matching;
  - `check_binary` and `check_unary` checking operands with `check_value`/`check_member_operand`, then the built-in test, then `use_operator`, then the built-in path reporting what waits (`check_default_type`) as `check_operand` did;
  - the walk;
  - the lowering.

  Update the spec and `checker.h`.
- [ ] **Step 4: Run all tests** on both hosts, `check.js` included.
- [ ] **Step 5: Commit** `Choose a declared operator for a use by its operands`. Push.

### Task 3: Compound assignment

**Spec sections:**
- 6.4 (`x op= e` with a struct, union or enum `x` or `e`: a declared `op=`, else `x = x op e` with `x` worked out once, else today's message).
- 7.13 (a declared `op=` takes `*x`; the derived form's result type; `#symmetric` and `op=`).
- 5.18.
- 9.3.

**Files:**
- Modify: `src/ast.h` (`Ast_Assign.call`, `.derived`), `src/checker.cpp` (`check_assign`), `src/check_expr.cpp` (`use_operator` given `*x`), `src/check_run.cpp` (`AST_ASSIGN`), `src/lower.cpp` (`AST_ASSIGN`, `lower_call_results`' `first`), `src/checker.h`
- Create: `tests/run/operator_assignments.rig`, `.out`, `.build.out`; `tests/errors/operator_assignments.rig`, `.err`
- Test: `tests/unit/test_checker.cpp`

**Interfaces:**
- Consumes: Task 2's `use_operator`.
- Produces:
```cpp
// ast.h
// Ast_Assign gains: Ast_Call *call;     // a declared op= (spec 7.13): its args *x (made here) and e; the statement
//                   Ast_Call *derived;  // x = x op e: op's call, args[0] the target, read once at its place
// lower.cpp
// first >= 0: args[0] isn't lowered from the tree; `first` is its value (copied first when an aggregate)
static void lower_call_results(Lowering *l, Ast_Call *call, Array<s32> *results, s32 first);
```

- [ ] **Step 1: Write the failing tests.**
  - `test_checker.cpp`, `compound_operators_declared_and_derived`, with `OPERATORS` plus `operator -= :: (a: *Vec2, b: Vec2) { a.x -= b.x; a.y -= b.y; }`:
    - `a := Vec2.{1, 2}; a += a; a -= a; a *= 2; m := Mode.A; m += 1;` → no messages.
    - `a += a`'s assign has `derived` with `operator+(Vec2, Vec2)`, and `call` null.
    - `a -= a` has `call` with `operator-=(*Vec2, Vec2)`, whose `args[0]` is a `*` unary.
    - `a *= 2` has `derived` with `operator*(Vec2, float32)`.
  - `compound_operator_mistakes`, each alone, exactly:
    - `operator + :: (a: Vec2, b: float) -> float { return b; }` with `a += 1.5;` → `'+=' needs an operator that returns a 'Vec2', and 'operator+(Vec2, float32)' returns a 'float32'`, at the `+=`
    - `a /= a;` with no `/` or `/=` declared → `'/=' needs numbers, not 'Vec2'`
    - with `operator += :: (a: *Vec2, b: s32) { }` and `operator += :: (a: *Vec2, b: float) { }`, `a += 2;` → `'+=' of 'Vec2' and 'int' matches 2 operators equally: ...`
    - `Look`'s `f |= .G;` with an `operator | :: (f: Look, n: int)` declared → no messages, built in
  - `tests/run/operator_assignments.rig` (Review Focus 1):
    - `items[pick()] += d` with a derived `+`, and the same with a declared `-=`, `pick` printing once each;
    - `total += it` over a `[3]Vec2`;
    - `m += 1` on `Mode`;
    - `f: float = 1; f += v`, with `operator + :: (f: float, v: Vec2) -> float`.

    A top-level `#run` doing the first line → `.build.out`.
  - `tests/errors/operator_assignments.rig`: `compound_operator_mistakes`' messages in source order.
- [ ] **Step 2: Run**; the new tests fail.
- [ ] **Step 3: Implement** Decision 9: `check_assign`'s operator steps, the walk, the lowering (the load-and-store path for `derived`; the old "never an aggregate" comment rewritten). Update the spec and `checker.h`.
- [ ] **Step 4: Run all tests** on both hosts, `check.js` included.
- [ ] **Step 5: Commit** `Declare or derive compound assignments of operators`. Push.

### Task 4: Generic operators

**Spec sections:**
- 7.13, grown:
  - generic operators: inference through an instance's argument, `Vec($N)`;
  - an untyped operand at a `$T`;
  - non-generic first;
  - an instance named by its parameter types;
  - the chain line;
  - `#modify` on one, a refusal being the use's error;
  - a ```` ```rig ```` block with `Vec(N)`.
- 7.11 (an operator's instances are named by their parameter types, not their bindings).
- 7.12 (a generic operator's `#modify`).
- 9.3.
- **Docs:** `site/features.md` and `README.md` (Decision 14).

**Files:**
- Modify: `src/check_generic.cpp` (`match_operator_patterns`, `make_instance`'s naming of an operator's instance), `src/check_expr.cpp` (`use_operator`'s generic candidates), `src/check.h` (`match_operator_patterns`, which `check_expr.cpp`, included before `check_generic.cpp`, calls: Fact 13), `src/checker.h`, `README.md`, `site/features.md`
- Create: `tests/run/operators_generic.rig`, `.out`, `.build.out`; `tests/run/load/operators_generic.rig`; `tests/errors/operators_generic.rig`, `.err`
- Test: `tests/unit/test_checker.cpp`

**Interfaces:**
- Consumes: Task 2's `use_operator`; #226's `check_instance`, `match_type`, `generic_parameters`; #228's `modify_bindings`.
- Produces:
```cpp
// check_generic.cpp, declared in check.h: whether `operands`, in parameter order, fit generic operator
// `generic`'s parameter patterns (Decision 10), quietly: match_type's bindings, then each operand checked against
// its parameter's type with them put in, which match_type doesn't look at (Fact 6); *exact as Decision 6 has it.
bool match_operator_patterns(Checker *c, Ast_Proc *generic, Ast **operands, s64 count, bool *exact);
// make_instance: for generic->op, inst->name and inst->symbol are operator_name and operator_symbol of
// inst->proc, set after check_proc_signature(c, inst->proc)
```

- [ ] **Step 1: Write the failing tests.** The `test_checker.cpp` tests use Preload, and a common source:
  ```rig
  Vec :: struct (N: int) { v: [N]float; }
  operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N) #modify { return N > 0, "no empty vectors"; } {
      r: Vec(N); for 0..N-1 { r.v[it] = a.v[it] + b.v[it]; } return r;
  }
  operator * :: (a: Vec($N), s: float) -> Vec(N) #symmetric { r: Vec(N); for 0..N-1 { r.v[it] = a.v[it] * s; } return r; }
  ```
  - `generic_operators_share_instances` (Review Focus 5):
    - Source: `main :: () { a: Vec(2); b := a + a; c := a + b; d := 2 * a; e: Vec(3); f := e + e; }`.
    - Expected: no messages. `operator+(Vec($N), Vec(N))` has 2 instances, `operator+(Vec(2), Vec(2))` and `operator+(Vec(3), Vec(3))`, with symbols `operator$add$Vec$2$$Vec$2$` and `operator$add$Vec$3$$Vec$3$`.
    - `d`'s call is `operator*(Vec(2), float32)`, `reversed`.
    - The `#modify`'s `runs.count` is 2.
  - `generic_operators_rank_below_others`: with `operator + :: (a: Vec(2), b: Vec(2)) -> Vec(2)` added, `a + a` on `Vec(2)` calls it, and the generic makes no instance for `N = 2`. And `x: Vec(2); y: Vec(3); z := x + y;` is the built-in's `'+' needs numbers, not 'Vec(2)'`: no candidate matches (Decision 10's matching).
  - `generic_operator_mistakes`, each alone, exactly:
    - `z: Vec(0); y := z + z;` → `'operator+(Vec($N), Vec(N))' refused N = 0: no empty vectors`, at the `+`
    - a body error in an instance, with `operator - :: (a: Vec($N), b: Vec(N)) -> Vec(N) { r: Vec(N); r.w = 1; return r; }` and `x: Vec(2); y := x - x;` → `'Vec(2)' has no field 'w'` (its existing words, probed with a procedure), at the body's `w`, followed by `    in 'operator-(Vec($N), Vec(N))' with N = 2, called at test.rig:L:C\n`, L:C the `-`
    - `operator + :: (a: Vec($N), b: $T) -> Vec(N)` and `operator + :: (a: $T, b: Vec($N)) -> Vec(N)`, without the common source's `operator +` (with it, all three match exactly), with `x + x` → `'+' of 'Vec(2)' and 'Vec(2)' matches 2 operators equally: 'operator+(Vec($N), $T)' at ... and 'operator+($T, Vec($N))' at ...`
  - `generic_sum_uses_operators` (Review Focus 3): `sum :: (values: []$T) -> T { t: T; for values { t += it; } return t; }` called with a `[2]Vec2`, with `OPERATORS`' `+`, has no messages. `sum(T = Vec2)`'s body's assign has `derived`.
  - `tests/run/operators_generic.rig`: `Vec(2)` and `Vec(3)` sums and scalings printed. `add_in_file()`, declared in `#load "load/operators_generic.rig";` as `add_in_file :: () -> Vec(2) { a: Vec(2) = .{.[1, 2]}; return a + a; }`, gives the elements 2 and 4 (Basic's `print` writes a float's as `2.0` and `4.0`, with the common source's `[N]float`). `sum` over `[]Vec2` prints. A top-level `#run` printing a `Vec(2)` sum → `.build.out`.
  - `tests/errors/operators_generic.rig`: `generic_operator_mistakes`' messages, chain lines included, in source order.
- [ ] **Step 2: Run**; the new tests fail.
- [ ] **Step 3: Implement** Decision 10: generic candidates in `use_operator` (`match_operator_patterns`, then `check_instance` with the operands in parameter order and the operator's position), `make_instance`'s naming. Update the spec, `checker.h`, the README and the site.
- [ ] **Step 4: Run all tests** on both hosts, `check.js` included, then the site build.
- [ ] **Step 5: Commit** `Choose generic operators and name their instances`. Push.

### Task 5: `#run`, the interpreter's frames and the debugger

**Spec sections:**
- 7.13 (in a `#run`; what the debugger shows).
- 10.7:
  - each operator a subprogram named `operator+(Vec2, Vec2)`, its instances `operator+(Vec(2), Vec(2))`;
  - gdb's `break 'operator*(Vec2, int)'`, its `info functions operator`, and its refusal of a quoted name with `<`, with `break -function 'operator<(Vec2, Vec2)'` or the name unquoted instead;
  - cdb's `bp @!"operators!operator*(Vec2, int)"` and `x operators!operator*`.

  Say what the tests found.
- 10.8 (an operator's frame, `in operator/(Money, int) (PATH:L:C)`).

**Files:**
- Create: `tests/errors/operator_run_failure.rig`, `.err`; `tests/debug/operators.rig`, `.gdb`, `.gdb.expect`, `.cdb`, `.cdb.expect`
- Modify: `docs/rig-spec.md`

**Interfaces:**
- Consumes: Tasks 1 to 4. Produces nothing new: this task proves what the earlier ones built in every mode, and fixes what it finds.

- [ ] **Step 1: Write the failing tests.**
  - `tests/errors/operator_run_failure.rig`:
    - `Money :: struct { cents: int; }`, `operator / :: (m: Money, n: int) -> Money { return .{m.cents / n}; }`, and `X :: #run (Money.{100} / zero());`, with `zero :: () -> int { return 0; }`.
    - Its `.err`: what `report_failure` says of any failed `#run`, `#run failed: runtime error: division by zero`, then its frames, the innermost `    in operator/(Money, int) (PATH:L:C)` at the body's `/`, the outermost `    in #run (PATH:L:C)`.
  - `tests/debug/operators.rig`:
    - A header comment in the style of `generics.rig`, saying what each debugger shows and why, the `<` quoting included.
    - Declarations: `printf` foreign, `Vec2 :: struct { x: int; y: int; }`, `operator + :: (a: Vec2, b: Vec2) -> Vec2`, `operator * :: (v: Vec2, s: int) -> Vec2 #symmetric`, `operator < :: (a: Vec2, b: Vec2) -> bool`, `Vec :: struct (N: int) { v: [N]int; }` and a generic `operator - :: (a: Vec($N), b: Vec(N)) -> Vec(N)`. Each body is two statements, `r := ...; return r;`, so a breakpoint has a line to stop at.
    - `main`: `a := Vec2.{1, 2}; b := a + Vec2.{3, 4}; c := 2 * b; less := a < c; p: Vec(2) = .{.[5, 6]}; d := p - p;`, then one `printf` of them.
  - `operators.gdb`: `info functions operator`, `break 'operator*(Vec2, int)'`, `run`, `bt 2`, `info args`, `print *v`, `break 'operator<(Vec2, Vec2)'`, `break -function 'operator<(Vec2, Vec2)'`, `continue`, `bt 1`, `delete`, `break 'operator-(Vec(2), Vec(2))'`, `continue`, `bt 1`, `continue`. `operators.gdb.expect` holds these pieces, in order:
    - `operator+(Vec2, Vec2);`, `operator*(Vec2, int);`, `operator<(Vec2, Vec2);`, `operator-(Vec(2), Vec(2));`, each a line of `info functions`
    - `operator*(Vec2, int) (result$=`
    - `in main () at operators.rig:L` (the `c := 2 * b;` line)
    - `s = 2`
    - `{x = 4, y = 6}`
    - `Function "operator<(Vec2, Vec2)'" not defined.`
    - `operator<(Vec2, Vec2) (context=`
    - `operator-(Vec(2), Vec(2)) (result$=`
    - `exited normally`
    - `!.debug_names not created by gdb`
  - `operators.cdb`: `generics.cdb`'s setup lines, then `x operators!operator*`, `bp @!"operators!operator*(Vec2, int)"`, `bp @!"operators!operator-(Vec(2), Vec(2))"`, `g`, `p`, `k 2`, `dv /t`, `?? v->x`, `g`, `p`, `k 1`, `q`. cdb's breakpoint on a procedure stops at its first instruction, before the prologue has stored the parameters, so each stop steps to the body's first line (`p`) before reading them, as `generics.cdb` does after its `bm`. `operators.cdb.expect` holds these pieces, in order:
    - `operators!operator+(Vec2, Vec2)`, `operators!operator*(Vec2, int)`, `operators!operator<(Vec2, Vec2)` and `operators!operator-(Vec(2), Vec(2))` in `x`'s list
    - `operators!operator*(Vec2, int)` in `k`
    - `int64 s = 0n2`
    - `0n4`
    - `operators!operator-(Vec(2), Vec(2))`
  - Both pin what the debuggers do. Generate them from the real output and read them line by line. If a debugger shows another name, fix the name, not the expectation.
- [ ] **Step 2: Run** the tests on Windows, and on Linux with `RIG_DEBUGGER_TESTS=required`. Whatever fails is a bug in Tasks 1 to 4 to fix here.
- [ ] **Step 3: Implement** the fixes the tests find; expect none in debug information, since an operator is a procedure under its name. Update spec 7.13, 10.7 and 10.8.
- [ ] **Step 4: Run all tests** on both hosts. Then build `release` on both and run both test programs, then build the site (Global Constraints).
- [ ] **Step 5: Commit** `Test operators in the debugger and in #run`. Push.

## Not in this plan

- `operator []`, `cast`, `&& || !`, assignment, `.` and the pointer operators (the issue: not overloadable).
- Overloading procedures by name (a milestone non-goal).
- Implicit conversions of typed operands when choosing an operator (`u8` to `int`, `*Player` to `*Entity`): the issue's "exactly".
- A switch using a declared `==` (Decision 5).
- Operators in Basic and Preload, and the ECS test program's `Vec2` operators (#230).
- `#symmetric` on non-commutative operators (Q3).

## Settled by the maintainer

- A constant parameter is a scalar or a string (#226, #227).
- No default values for `$` parameters, for now (#226's Q2).
- Only structs take parameters, for now (#227's Q1).
- A struct's parameters aren't read from outside it, for now (#227's Q2).
- A `#modify` block holds types as handles (#228's Q1).
- No `cast(Type)` for now (#228's Q2).
- **Q1, the best match.** An exact match beats one that converts an untyped constant, and then a non-generic beats a generic. Two left equal are ambiguous.
- **Q2, a generic operator's `#modify` refusing.** It is an error at the use, as #228 made it for every generic.
- **Q3, `#symmetric`.** Only on `+ * & | ^ == !=`.
- **Q4, the word `operator`.** It is a reserved keyword, with a message of its own for a program that names something `operator`.
- **Q5, `enum_flags` operands.** The issue's "(not an `enum_flags` type for `| & ^ ~`, which are built in)" is read narrowly: only the built-in's own operand forms are refused (`Look | Look`, `~Look`, `*Look |= Look`, `Look | 0`). `operator | :: (f: Look, n: int)` is allowed, and `f | n` with a typed `int` calls it (Decisions 3, 5 and 11).
- **Q6, operator symbols.** An operator's symbol starts with `operator$`, not `operator_`: `operator$add$Vec2$Vec2`. A generic instance's symbol such as `operator_sub$Item$Vec2`, of a generic named `operator_sub`, can then never be an operator's. No procedure or generic can be named `operator`, since it is a keyword.
