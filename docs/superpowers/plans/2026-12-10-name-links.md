# What every written name means, for editors: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** After `check()`, the compiler can say, for every name written in a program, what it means: where it is (a range), which declaration it names (and that declaration's file, range, kind, type and `//` comment), and which names are visible at any position. Every diagnostic gets a range, not just a point. This is issue #309, design section 2. Nothing a user runs changes: `rig build`'s output stays byte for byte the same, and so does `rig check`'s. The language server's issues read it: #310 (`rig lsp-check`, the index), #313 (navigation), #314 (completion), #315 (rename).

**Architecture:**
- **Ends on nodes** (Task 1). A new base field, `Ast.span_end`, means "just past its last token". The parser sets it. The six derived `end` fields mean other things and stay.
- **Ranged diagnostics** (Task 2).
  - `Diagnostic.end`.
  - A message about a whole node (one said at a node's `->start` today) gets the node's range.
  - Any other message gets the end of the token at its position, filled in afterwards by `diag_fill_ends`. That is the token the message is about: a name, an operator, the token a syntax error found.
  - Rendering doesn't change.
- **Editor mode** (`Ast_File.editor`). Only the editor's paths set it: in this issue, the unit tests and `bin/unit-tests --names`; in #310, `rig lsp-check`. With it, `check()` does three more things, all after everything it does today:
  1. checks each generic's own body once, as a *shadow* (Task 4);
  2. records each local declaration with the scope it is declared in (Task 5);
  3. keeps its top-level lookup tables instead of freeing them (Task 5).

  `rig build`, `rig test` and `rig check` never set it, so their output is the same by construction.
- **The written types' links** (Task 3).
  - `Ast_Type.decl`, `Ast_Type.qualifier_decl` and `Ast_Type.resolved` are filled where the checker resolves a written type. Today it keeps nothing.
  - `resolved` is a field of its own: `Ast.type` of a result's `Ast_Type` already holds the result's type, and lowering reads it (Fact 5).
- **The names index** (Task 3, `src/names.h`, `src/names.cpp`). It is a walk over the checked tree that reads what the checker left on the nodes:
  - `Ast_Name.decl`, `.through` and `.module`;
  - `Ast_Member`'s `index`, `of_enum` and `of_tagged`;
  - `Ast_Dot_Name`, a literal's `fields`, `Ast_Case.member`;
  - the new `Ast_Type` fields.

  From these it builds:
  - **declarations:** the node, the name's range, the kind and the whole declaration's range;
  - **references:** a range, the declaration's index, and flags `dependent` and `implicit`;
  - **strings:** a `#load`'s or `#import`'s string, and the file it names;
  - **scopes:** each block's range, its parent, and its declarations, each with the position it is visible from.

  A clone's declaration (an instance's, a shadow's) is the generic's own, joined by the name's position. `names_comment` reads a declaration's comment from the file's text.
- **Tests before any server exists.**
  - New `bin/unit-tests --names FILE.rig [--dump]` mode, beside `--interpret`. It checks a program in editor mode, prints its diagnostics as `rig check` does, checks the index's invariants, and with `--dump` prints the main file's names.
  - `bin/run-tests` runs it:
    - on every `tests/run` and `tests/errors` program, held to the same expectations as `rig check`;
    - on `tests/names/NAME.rig`, whose dump must equal `NAME.names`.
  - Unit tests cover the ranges, the diagnostics' ranges, comments, scopes and the kept top level.
- **Five tasks:**
  1. ends;
  2. ranged diagnostics;
  3. the index, written types, the `--names` mode and its tests;
  4. generic bodies;
  5. scopes and the top level kept.

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_parser.cpp`, `tests/unit/test_checker.cpp`, new `tests/unit/test_names.cpp`), a new mode of `bin/unit-tests` (`tests/unit/names_mode.cpp`), runner tests (`tests/runner.cpp`, new `tests/names/`).

**Spec:**
- GitHub issue #309 (`gh issue view 309 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`, section 2 and "Settled after a builder's read" (generic bodies). Section 3's index and section 5's features say what reads this.
- `docs/rig-spec.md` doesn't change: no program means anything new, and no output changes.

## Global Constraints

- **Base:** `main` at `cd1f9920`. Every line number below was checked there.
  - Branch `issue/309-name-links`, worktree `C:\dev\rig-wt\309` (WSL: `~/rig-wt/309`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-10-name-links.md`.
- **Unchanged:**
  - What `rig build`, `rig test` and `rig check` print, write and exit with. That includes every `.err`, `.check.err`, `.out` and `.build.out`, and every unit test's expectation. No existing expectation changes: this plan only adds tests.
  - `diag_render`'s format (`FILE:L:C: error: MSG`, the source line, the caret). The VS Code extension parses it (`editors/vscode/diagnostics.js:48-74`) and keeps working untouched.
  - Lowering, the interpreter and the backend: no shadow, kept scope or new field reaches them.
  - `docs/rig-spec.md`, the README and `site/`.
- **Repository rules:**
  - Comments follow the files' style: what the code does and why, edge cases included.
  - `ast.h` comments every field. New fields say who fills them and when.
  - `src/names.h`'s header describes the index and the dump format completely, as `parser.h`'s describes the grammar.
- **Release notes:** this changes nothing a user sees. The PR body says so under `## Changed`: "Nothing visible: the compiler now records what every written name means, for the coming language server (#309)." Label `compiler`.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-309` on Windows, `~/rig-scratch/cache-309` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\309`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\309\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-309"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
  - **Linux** (WSL, `~/rig-wt/309`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/309 issue/309-name-links`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/309 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-309
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\309\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.names` files are written with LF line endings. `.gitattributes`'s `* text=auto eol=lf` already keeps them so (it has no line of `.err`'s own): it doesn't change.
  - The machine is short of memory: run one build or one suite at a time.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #309` and the `## Changed` line.
  - Label `compiler` (the issue's; "Compiler" in `.github/release.yml`). Milestone `7: Tools` (the issue's).
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `cd1f9920`, 2026-12-10)

The probes used `C:\dev\rig\bin\rig.exe` and a prototype: a copy of the repository without `.git`, built on Windows (release). It had Tasks 3 and 4 roughly written, and the new fields of Tasks 1 and 3 without the parser setting ends. It was driven through a temporary `rig check --names` flag, standing in for Task 3's `bin/unit-tests --names --dump`. The test programs and dumps in Tasks 3 and 4 are its output, in this plan's final format.

1. **Positions.**
   - `Position {file, line, col}` (`diag.h`): a column is a 1-based byte.
   - Every node has `pos` (its name, operator or keyword) and `start` (its first token), both set by `ast_new` (`ast.h:1416-1424`). The parser moves `start` back for postfix, binary and qualified nodes (`parser.cpp:587, 615, 664, 700, 707, 762, 777, 968, 3439`).
   - No node has a general end. Six derived nodes have an `end` that means something else each:
     - `Ast_Type.end`: an instance's `)` (`ast.h:176`);
     - `Ast_Block.end`: its `}` (`:209`);
     - `Ast_Const.end`: its `;` (`:538`);
     - `Ast_Binary.end`: just past its right operand, for messages that quote it (`:827`, set at `parser.cpp:972-974`, read at `check_expr.cpp:3208`);
     - `Ast_Switch.end` (`:968`);
     - `Ast_Error.end`: the last token skipped (`:1156`).
   - A token's end is `pos.col + text.count`, plus 1 for a directive, whose `text` leaves out the `#` (`parser.cpp:973`). No token spans lines: a string ends at its line (spec 2.10), and Rig has no multi-line string.
2. **Diagnostics.**
   - `Diagnostic {pos, message, lines, context}` (`diag.h:54-66`) has no end. `diag_error(d, pos, fmt, ...)` (`diag.cpp:17`) is called from about 420 places:
     - `check_expr.cpp` 122;
     - `checker.cpp` 138;
     - `parser.cpp` 74;
     - `check_generic.cpp` 45;
     - `lexer.cpp` 13;
     - `driver.cpp` 11;
     - and a few others.
   - 70 of those give a node's `->start` (`grep -n "diag_error([^,]*, [^,]*->start," src/*.cpp`: 31 in `check_expr.cpp`, 30 in `checker.cpp`, 8 in `check_generic.cpp`, 1 in `parser.cpp`; a narrower pattern without `[`, `]`, `*` and spaces misses the four that index, such as `call->args[i + 1]->start`). Each is a message about a whole value, such as `'[3]int' has 3 elements, but this literal gives 2` at a literal (`check_expr.cpp:617`).
   - `diag_render` prints `FILE:L:C: error: MSG`, the line and a caret. The VS Code extension reads the first line of each (`editors/vscode/diagnostics.js:48-74`).
3. **Names after checking.**
   - **Plain names.** `Ast_Name.decl` is the declaration a name found (`ast.h:888-905`, set by `check_named`, `check_expr.cpp:1198`). `through` is the using chain, and `module` is the `J` of `J.x`:
     - `name_module_member` (`check_expr.cpp:65-82`) rewrites an `Ast_Member` `J.x` in place into that `Ast_Name`, with `memcpy`;
     - `static_assert` at `:56` keeps an `Ast_Member` big enough for it.
   - **Members.** `Ast_Member.index` is the field's index in the operand's type. `of_enum` and `of_tagged` mark `E.NAME` and a tagged union's member (`ast.h:751-762`).
   - **Synthetic members.** `member_chain` (`check_expr.cpp:4652`) makes a member node for each anonymous member and `using` field between the operand and the field. All of them are at the written name's position, with names that aren't written there.
   - **Enum members and switches.** `.NAME` is an `Ast_Dot_Name` whose type is the enum (`convert_member`, `check_expr.cpp:825`). A `case`'s tagged member is `Ast_Case.member` (`ast.h:946-955`).
   - **Literals.** A literal's `name =` resolves to `Ast_Literal.fields` (`ast.h:773-804`). `place_named_values` (`check_expr.cpp:4956`) regroups them under anonymous members.
   - **Aliases.** A type alias `V :: Vec2;` is found as its `Ast_Alias` (`alias_in_place`, `checker.cpp:623`, called by `find_name`, `:868`, at `:871` and `:881`), at the constant's position (`ast.h:407-417`). That is why a link to an alias reaches the constant: the two share a position.
   - **Written types.** An `Ast_Type` keeps nothing of what it resolved to (`ast.h:152-181`):
     - `resolve_declared_type` knows the declaration (`checker.cpp:436`);
     - `resolve_qualified_name` knows the module (`:387`);
     - `written_generic` knows the generic struct (`check_generic.cpp:417`).
   - **Loads.** `Ast_Load` keeps `path_pos`, `alias_pos`, `file` and `imports` (`ast.h:1046-1062`). For an import, `scopes[imports].module_file` is its `module.rig`.
   - **Probe.** The prototype's walk over these fields linked:
     - every name, member, enum member, literal name, tagged case, alias, module-qualified name, generic struct instance and load string of the test programs below;
     - 26,090 names in the main files of the 524 programs of `tests/run`, `tests/errors`, `examples` and `tests/names`, with no crash.
4. **Checker-made nodes at a written name.** A link is kept only where its name is written: the file's text at the position must be the name. This drops three kinds of node, each correctly:
   - the synthetic members of a chain (`inner` at `id` in `p.id` through `using inner`);
   - a `$T` binding's `Ast_Alias`, which sits at the `$`;
   - a struct instance's cloned name, `Table(string, int)`.

   In the probe, 71 links were dropped for `hello.rig` with Basic and 97 for a program importing Basic, raylib and Testing; each was one of the three.

   An empty name never matches, though an empty slice of the text equals it: an anonymous member's (`union { ... };`, a synthetic member in `p.id`'s chain) and the entry `place_named_values` leaves in the outer literal for a group, with an empty name at the group's first name (`check_expr.cpp:5026-5034`). That entry is walked before the group itself, so it would take `32:29` in `members.names` from `id`.
5. **`Ast.type` of a written type is read by lowering.**
   - `resolve_signature` stores each result's type in its `Ast_Type`'s `type` (`checker.cpp:4403-4407`).
   - `made_again` (`:2547`), calls (`check_expr.cpp:1403`, `:2422`), `#run` (`check_run.cpp:221`) and the bindings (`bindings_check.cpp:545`) read it.

   Storing every written type's type in `Ast.type` could change what they read, so the new type goes in `Ast_Type.resolved`, which nothing in the compiler reads.
6. **Generics today.**
   - A generic procedure's own body is never type-checked. `check_generic_names` (`check_generic.cpp:2948-3239`) only walks its names as strings, for `unknown identifier`. Its signature's written types are resolved once, at the generic (spec 7.11).
   - **Instances.** Each instance is an `ast_clone` of the generic (`ast.cpp:878`). `ast_clone` copies `pos`, `start` and the written fields, and leaves every field the checker fills zero (`ast.h:1426-1444`). The instance gets its bindings, made by `make_bindings` (`check_generic.cpp:1813`) and `make_instance` (`:1850`):
     - an `Ast_Alias` for each type parameter, at its `$`;
     - an `Ast_Const` for each constant parameter.
   - **When instance bodies are checked:** in `check()`'s last loop (`checker.cpp:6281-6293`). `check_body` skips an instance whose generic had errors (`:3731-3739`).
   - **Clones share positions with the generic,** so a declaration's identity by position joins a generic and all its clones.
   - **Generic structs.** A generic struct's fields are checked only in its instances (`check_struct_instance`, `check_generic.cpp:2890-2935`).
7. **Scopes today.**
   - `Checker.scopes` is a stack of `Table<Ast *>`. `push_scope` and `pop_scope` (`checker.cpp:530-537`) know no node. There are 9 `push_scope` calls: an enum's members (`check_enum_members`, `:1857`, at the top level, under `leave_scopes`), a statement's or a then/else block (`check_scoped_block`, `:2853`), a `while` (`:2958`, its body), a `for` (`:3027`), a `defer` (`:3086`), a tagged union's case (`:3255`), any other switch case (`:3444`), a procedure's body (`check_body`, `:3768`), and the default values' parameters (`check_defaults`, `:4226`, which `table_put`s them without `declare()`). `leave_scopes` and `Outer_Scopes` set the stack aside for a nested body (`:539-582`). A `using` makes no scope and declares nothing: a using parameter's fields are found through `Checker.using_params`.
   - **Locals.** `declare()` (`checker.cpp:1053-1064`) puts every local in the innermost table. It has 13 callers:
     - variables, `:1123`;
     - constants, `:1540`;
     - an enum's members, `:1905`;
     - multiple variables, `:2651`;
     - a loop's iterator and index, `:3035-3037`;
     - a broken `for` header's names, `:3046`;
     - a case's `it`, `:3263`, `:3452`;
     - a broken statement's guessed names, `:3526`;
     - parameters, an instance's bindings and a `#modify` block's variables, `:3769-3781`.
   - **Visibility.** A local is visible from its declaration on (spec 3.22, 4.7). It is declared after its value is checked, so `x := x + 1;` reads the outer `x`.
   - **The top level.** The top-level lookup is `check_top_level_name` (`checker.cpp:721`). It reads, in order:
     - `predeclared`;
     - the file's `#scope_file` names (`file_names`);
     - its scope's names (`check_scopes`);
     - the file's and the scope's imports (`file_imports`, `Check_Scope.imports`);
     - Preload.

     All of these are freed by `free_checker_fields` (`:5834-5854`) when `check()` ends.
8. **Comments.** The loader keeps each file's text (`Source_File.text`). Basic and the libraries write a declaration's comment as `//` lines directly above it (`json_parse` in rig-json's `src/parse.rig:3-8`).
9. **How tests reach the compiler.**
   - `bin/unit-tests` includes all of `src/all.cpp` (`tests/unit/unit.cpp:18`) and has a `--interpret` mode (`unit.cpp:459-480`, `interpret_mode.cpp`). The runner runs that mode on every `tests/run` program (`interpreted_test`, `runner.cpp:1590`). `with_module_placeholders` maps the module paths of `unit-tests`'s loader as it does `rig`'s.
   - `rig check`'s path is `command_check` (`driver.cpp:1794-1834`): `compilation_load`, `compilation_check`, `compilation_print`. These are static in the same unity build, so a unit-tests mode can call them.
   - The runner's `rig check` tests are `check_error_test` and `check_run_test` (`runner.cpp:7016-7034`, run at `:7483-7484`).
10. **Cost, measured on the prototype** (Windows, release, `rig check`, median of 25 runs; "editor" is the shadow pass plus the index built):

    | Program | `main`'s rig | prototype, plain | prototype, editor | links | shadows |
    |---|---|---|---|---|---|
    | `hello.rig` + Basic | 38.3 ms, 20.3 MB | 37.7 ms, 21.0 MB | 39.9 ms, 23.4 MB | 6,272 | 38 |
    | Basic + raylib + Testing | 43.9 ms, 25.8 MB | 44.2 ms, 26.2 MB | 47.5 ms, 28.7 MB | 11,022 | 50 |
    | rig-json `tests/main.rig` | 66.7 ms, 31.1 MB | 66.5 ms, 31.9 MB | 74.6 ms, 36.3 MB | 13,487 | 50 |

    - Memory is the peak working set.
    - The shadow pass took under 1 ms.
    - The index walk took 1.5-4.4 ms, once each file's line starts were cached. Without that cache it took 92 ms.
    - Plain mode costs under 1 MB, from the new fields: one `Position` on every node, three pointers on `Ast_Type`.
    - Editor mode costs 2.5-5 MB and 2-8 ms. That is within the design's budget: under 100 ms from a pause to diagnostics for rig-json's tests.
11. **Equivalence.** The prototype's editor-mode `rig check` printed exactly what `main`'s does on all 520 programs of `tests/errors`, `tests/run` and `examples`. The only differences were the `modules` directory beside each binary in "looked in" messages. No program crashed. This is after one fix: a constant parameter's shadow binding needs its type (`ring_sum :: (r: Ring($T, $N))` crashed without it; Decision 5).

## Decisions

1. **`Ast.span_end`, just past a node's last token.**
   - It is named so that it doesn't hide the six derived `end` fields, which mean other things (Fact 1). The design leaves the storing to the builder.
   - A node's range is `start` to `span_end`.
   - **Statements and declarations include their `;`.** That covers a variable, a constant, a field, an assignment, a `return`, a `break`, a `defer`, an `Ast_Error`, and an enum member with its `;`.
   - **Expressions don't.** An expression statement (`f(x);`) is its expression's node, so its range has no `;`.
   - **Blocks and declarations with a body** include their `}`.
   - **Parentheses:** `(a)` makes no node of its own: its node is `a`'s. But `a`'s `start` is already moved to the outermost `(` (`parser.cpp:587`, which `ast_in_parentheses` and the messages about a whole value read), so its `span_end` is moved past the matching `)` there too, and the range `(a)` stays balanced. An `Ast_Binary`'s `end` already counts a right operand's `)` this way.
   - `node_like` (`ast.cpp:846-850`) and `ast_clone` copy it.
   - `name_module_member` gives the `Ast_Name` the member's range: `J.x`, its `pos` at `x`.
   - `member_chain`'s synthetic members end where the written name ends. Their `start` stays as today (`check_member` passes the whole member's, `ast_in_parentheses` and the messages at `->start` read it), so nothing said changes.
2. **Diagnostic ranges.**
   - `Diagnostic.end`, with `{}` meaning not given.
   - `diag_error_range(d, start, end, fmt, ...)` gives one. `diag_error` and it share one `va_list` core.
   - **Whole nodes.** The 70 calls at a node's `->start` become `ast_error(d, node, fmt, ...)` (`ast.cpp`), which is `diag_error_range(d, node->start, node->span_end, ...)`.
   - **Everything else** gets its end from `diag_fill_ends(d)`, called only by the editor's paths: the end of the token at its position, by the lexer's rules (`lex_token_end`, Task 2). At a line's end, or past the text, the end is one column on.
   - **Range examples:**
     - `unknown identifier 'putz'` covers `putz`;
     - `mismatched types ... for '*'` covers the `*`;
     - `expected ';', found identifier 'y'` covers `y`.
   - Diagnostics are sorted and printed as today: `end` is never printed, and it doesn't change sorting or deduplication.
3. **Written types.** `Ast_Type` gains:
   - `Ast *decl`: the declaration a name resolved to. That is an `Ast_Struct` or `Ast_Enum`, an `Ast_Alias` (a type alias's, which `find_name` gives in its constant's place, at the constant's name, or an instance's binding), or the generic `Ast_Struct` of an instance. It is null for a built-in type.
   - `Ast_Load *qualifier_decl`: `J`'s import in `J.Value`.
   - `Type *resolved`: what it resolved to.

   They are set in `resolve_declared_type`, `resolve_qualified_name`, `resolve_written` (a wrapper that stores `resolved`) and `written_generic`/`check_written_instance`. Nothing in the compiler reads them (Fact 5).
4. **The index** (`Names`, Task 3).
   - **Building it.** `names_build(Names *, Ast_File *, Diagnostics *)` walks, in this order:
     1. the generics' own declarations, procedures and structs, collecting each declaration by its name's position. These are the originals that clones stand for.
     2. the checked code: non-generic procedures, `#modify` blocks, globals, top-level `#run`s and loads;
     3. the shadows (Task 4);
     4. last, with the `dependent` flag, the instances and struct instances.
   - **Which link wins.**
     - A reference is recorded only where its name is written (Fact 4).
     - The first reference at a position wins. So a name in a generic's body links as the shadow says, and only a name the shadow couldn't link takes the first instance's meaning, marked `dependent`.
   - **Canonical declarations.** A reference's declaration is the one recorded at the declaration's name position, the original's. So a clone's local, an instance's binding, an alias's `Ast_Alias` and a struct instance's field all reach the generic's or the constant's own node.
   - **Name positions.**
     - A generic procedure's binding, a `$T`'s `Ast_Alias` or a `$N`'s `Ast_Const`, sits at the `$` (`add_generic_parameter`'s `declared`); its name is one column on. A generic struct's instance's binding sits at the parameter's name (`struct_parameters`).
     - An import's name is at `alias_pos`.
   - **Kinds** are the design's: procedure, struct, union, enum, enum member, field, constant, global, local, parameter, module, library.
     - A tagged union is a union.
     - A type alias is a constant.
     - `$T` and `$N` are parameters.
   - **Implicit names.** An implicit `it` or `it_index` links to its declaration, which is at its statement's keyword (`for`, `case`), with the `implicit` flag. That declaration has no "declares" line: no name is written there.
   - **No place.** A built-in has no place and no link (`array_add`).
   - **Strings.** A `#load`'s or `#import`'s string, quotes included, links to the file it loaded, or to the module's `module.rig`. It is a reference of its own kind.
5. **Generic bodies: the shadow pass** (Task 4). This is the design's "resolved once, at its declaration, as far as it can be without its parameters". In editor mode, after the instance bodies (`checker.cpp:6293`), each generic procedure is checked again, without its parameters' values:
   - **The clone.** Each generic procedure that isn't broken is cloned, as an instance is, and its baked parameters dropped.
   - **Its bindings.**
     - Each type parameter is bound to an `Ast_Alias` with `aliased = null`, at the `$`. A type with no type is accepted silently everywhere, as after an error.
     - Each constant parameter is bound to an `Ast_Const` with its name and `type`, `resolve = RESOLVE_DONE`, and no value. The type is needed: without it `ring_sum` crashed (Fact 11).
   - **Checking it.** `check_proc_signature`, then `check_body`, with `Checker.shadowing` set. While it is set:
     - no instance is made: `check_instance` returns an existing instance with the same bindings, without recording a user, or else null. A generic with a `#modify` gets null before `modify_bindings` (which runs the block and writes the generic's `had_errors`), so no `#modify` runs;
     - `check_struct_instance` makes none either and refuses a `#modify`;
     - no `#run` runs: `check_run` returns its type unrun;
     - `check_body`'s "its generic had errors" skip is bypassed.
   - **Afterwards.** Every diagnostic said is withdrawn (`diag_withdraw`), and `Ast_File.constants_not_types` is truncated back.
   - **Why this is safe.** The pass runs after every other check, so a "said once" table it fills (`ambiguous`) can't hide a real message. It writes only to its clones and to caches.
   - **Generic structs.** A generic struct's own field types link by name: a parameter's name to its `Ast_Param`, any other name to the top level (`check_top_level_name`, quiet; `find_qualified` for `J.X`).
   - **Result.** A name that doesn't depend on `T` (`scale.x` with `scale: Vec2`) links as anywhere else. One that does (`a.x` with `a: $T`) gets no link from the shadow, so the first instance's meaning wins, marked `dependent`. A generic nobody calls still links what doesn't depend on `T`.
6. **Scopes** (Task 5).
   - **Owners.** `push_scope(c, owner)` takes the node whose scope it is, at its 9 calls (Fact 7): an enum (its members), a block, a `while`, a `for` (its iterator), a `defer`, a `case`, a procedure (its parameters, in `check_body` and in `check_defaults`). `Checker.scope_owners` runs parallel to `scopes`, and `Outer_Scopes` carries it too.
   - **Recording.** In editor mode, `push_scope` appends `{owner, outer owner}` to `Ast_File.kept_scopes`, and `declare()` appends `{decl, owner}` to `Ast_File.kept_declarations`. Neither records anything while an instance is checked: the shadow stands for the generic's body.
   - **What `names_build` makes of them:**
     - **ranges:** a scope's range is its owner's: a procedure's body block for its parameters, a `for`'s or a `while`'s block for its own. Owners of one range are one scope.
     - **visibility:** parameters, bindings, a `#modify` block's variables, iterators and `it` are visible from the scope's start. A statement's declaration is visible from the statement's `span_end`.
   - **The top level.** `check()` in editor mode hands its top-level tables to a heap `Checker` kept on `Ast_File.kept` instead of freeing them:
     - the tables are `predeclared`, `check_scopes`, `file_names` and `file_imports`;
     - lookups read them through the existing functions: `check_top_level_name(kept, name, at, true)`;
     - a new `check_visible_names(kept, file, &out)` lists every top-level declaration visible from a file;
     - `check_kept_free` frees them.
7. **Comments.** `names_comment(a, text, start)` gives the run of lines directly above the declaration's line, with no blank line between, whose first non-blank characters are `//`.
   - Each line loses its `//` and one space after it. The lines are joined by `\n`.
   - It is empty when the declaration doesn't start its line: a field after another on one line, a parameter.
8. **Testing without a server: `bin/unit-tests --names FILE.rig [--dump]`.**
   - **Why a unit-tests mode.** It sits beside `--interpret`, for the same reason: the runner has no compiler, and this adds no command or flag to `rig`.
   - **What it does.**
     1. It loads and checks the program as `rig check` does (`compilation_load`, then `tree->editor = true`, then `compilation_check`, then `compilation_print`).
     2. It builds the index and checks its invariants:
        - every node has a range on a line, ending at or after its start (but an enum member's implicit value, which the checker makes with no text: Task 1);
        - every reference's text is its name;
        - every reference's declaration is one of the index's.

        A broken invariant is `unit-tests: names: PATH:L:C: WHAT` on stderr, exit 3.
     3. With `--dump` it writes the main file's names to stdout (format in Task 3).
   - It exits 1 when the program has errors, as `rig check` does, and 0 otherwise. Its stdout is binary on Windows, so a dump has `\n` line endings.
   - **How the runner uses it.**
     - On every `tests/run` and `tests/errors` program it is held to exactly what `rig check` is held to: the editor's check says the same as `rig check`.
     - On `tests/names/NAME.rig`, with `--dump`, its stdout must be `NAME.names`.
   - **Cost.** One more check of about 520 programs, about 30 s more per run on Windows.

9. **A type name written where a value goes links too** (settled by the maintainer's coordinator, as the issue asks: "a written type links to its declaration"). `V :: Vec2;`, `T == Vec2` and `make(Vec2)` for a `$T: Type` parameter go through `check_type_value` (`check_expr.cpp:3314-3341`, `written_type_of`), which builds a throwaway `Ast_Type`, so the written `Ast_Name` keeps `decl = null` today. In editor mode only, copy the throwaway `Ast_Type`'s declaration onto the written name (Ast_Name has no room for a new pointer, because of the `static_assert` against `Ast_Member`, so reuse its existing link field), so #315's rename finds these places. Outside editor mode nothing changes. Pinned by `14:6-14:10 Vec2` in `declarations.names`; add a `T == Vec2` and a `make(Vec2)` case to Task 3's tests with their exact lines. They go in a test program of their own, `tests/names/type_values.rig` with its `.names`, so `declarations.names` keeps the lines above. A `T == Vec2` is written in a generic's body (as `tests/run/generic_procedures.rig`'s `#if T == Vec2`), which Task 3 walks only through its instances: there its `T` and `Vec2` carry ` dependent`. Task 4's shadow links them first, so Task 4 drops the flag from those lines of `type_values.names`, the one expectation of this branch a later task changes.

## Review Focus

1. **`rig build` byte for byte.** `editor` is set only in `tests/unit/names_mode.cpp` and the unit tests (`grep -rn "editor = true" src tests`). Check that no new field is read by lowering, the interpreter or `#run`, `Ast_Type.resolved` above all (Fact 5). Check that `Ast.type` of a written type is never written by the new code.
2. **The shadow pass leaves nothing behind** (Decision 5). Check that:
   - no instance or struct instance is added to `Ast_File`;
   - no `#run` or `#modify` runs;
   - every diagnostic it says is withdrawn;
   - `constants_not_types` is restored;
   - no flag of a non-clone node changes (`had_errors`, `resolve`, `users`).

   The runner's `names` tests catch a message or exit that differs. A crash shows as an exit that isn't 0 or 1.
3. **Ends on every node** (Decision 1). The `--names` invariant checks every node of 520 programs, but only nodes those programs have. Read the parser for nodes made in loops (postfix, binary, a literal's values, a switch's cases, a struct's fields) whose `span_end` would be the loop's last token, not their own.
4. **Canonical declarations** (Decision 4). A reference through an instance, a shadow, an alias or a struct instance must name the generic's or the constant's node, never a clone. Otherwise #315's rename would miss it. Pinned by `generics.names` and `declarations.names`.
5. **Scopes** (Decision 6). `visible_from` must follow the checker's rule exactly: `x := x + 1` reads the outer `x`. `leave_scopes` must carry the owners. Instance bodies must record nothing.

---

### Task 1: Every node knows where it ends

**Files:**
- Modify: `src/ast.h` (`Ast` gains `span_end`, `:113-132`; its comment says what a range covers, Decision 1).
- Modify: `src/ast.cpp` (`node_like` copies it, `:846-850`; `ast_clone`'s copy keeps it). Add `ast_each_child`.
- Modify: `src/parser.cpp` (`finish`, and the places below). Add a paragraph on positions to `src/parser.h`, which has none yet: `pos`, `start` and `span_end`, what a range covers.
- Modify: `src/check_expr.cpp` (`name_module_member` keeps the member's range, `:65-82`; `member_chain`'s nodes, `:4652`; `place_named_values`'s nodes, `:4956`).
- Test: `tests/unit/test_parser.cpp`.

**Interfaces:**
- `Position Ast.span_end`: just past the node's last token, `{}` for a node the checker makes with no text of its own (an instance's binding; an enum member's implicit value, `integer_literal` at the member's name, `checker.cpp:1894`; the empty message a `#modify` block's one-value `return` gets, `checker.cpp:2811-2813`).
- `static void finish(Parser *p, Ast *node)` (`parser.cpp`): sets `node->span_end` to the end of the last token read (`p->tokens[p->next - 1]`: `col + text.count`, plus 1 for a directive, Fact 1).
- `void ast_each_child(Ast *node, void (*visit)(Ast *child, void *data), void *data)` (`ast.cpp`): calls `visit` on each direct child of every kind. It covers every field `ast_clone` copies that holds a node: written types, values, statements, parameters, results, fields, members, cases, a literal's values, an `Ast_Error`'s `partial` and `declares`. It covers too the written children of the top-level nodes `ast_clone` never copies: an `Ast_Enum`'s `type_expr` and `members`, and an `Ast_Run`'s `operand` or, for a top-level `#run { }`, its `proc` (`ast_clone` asserts it has none). It never recurses. An if's or an #if's next arm (`else if`, `else #if`) is not its child: a walk follows the arms along a loop with `Ast *ast_next_arm(Ast *node)`, so a chain of 10,000 arms costs no call depth (Task 3's walks do too).

- [ ] **Step 1: Write the failing test.** In `tests/unit/test_parser.cpp`, after the body-recovery tests, add a helper and a test:
  - `static String ranges_dump(Arena *a, const char *text)` parses `text` (`src`, `parse`). It visits every node reachable from `file->procs`, `file->globals`, `file->runs` and `file->loads` with `ast_each_child`, and gives one line per node, `L:C-L:C TEXT`. TEXT is the file's text from `start` to `span_end`, each line break written `\n`. The lines are sorted by start, the longer range first.
  - `TEST(every_node_has_its_range)`: `ranges_dump` of
    ```
    Vec2 :: struct { x: float; y: float; }
    f :: () {
        x := foo(1, b.c) + 2;
        p: *[2]Vec2 = null;
    }
    ```
    is exactly:
    ```
    1:1-1:39 Vec2 :: struct { x: float; y: float; }
    1:18-1:27 x: float;
    1:21-1:26 float
    1:28-1:37 y: float;
    1:31-1:36 float
    2:1-5:2 f :: () {\n    x := foo(1, b.c) + 2;\n    p: *[2]Vec2 = null;\n}
    2:9-5:2 {\n    x := foo(1, b.c) + 2;\n    p: *[2]Vec2 = null;\n}
    3:5-3:26 x := foo(1, b.c) + 2;
    3:10-3:25 foo(1, b.c) + 2
    3:10-3:21 foo(1, b.c)
    3:10-3:13 foo
    3:14-3:15 1
    3:17-3:20 b.c
    3:17-3:18 b
    3:24-3:25 2
    4:5-4:24 p: *[2]Vec2 = null;
    4:8-4:16 *[2]Vec2
    4:9-4:16 [2]Vec2
    4:10-4:11 2
    4:12-4:16 Vec2
    4:19-4:23 null
    ```
  - `TEST(a_broken_statement_has_its_range)`: `ranges_dump` of `"f :: () {\n    x := 1 +;\n}\n"` holds `2:5-2:14 x := 1 +;` twice, once for the `Ast_Var` and once for its `Ast_Error`, which starts at the statement's first token (`recover_statement`, `parser.cpp:2694`) and ends past its last skipped token, the `;`. It also holds `2:10-2:11 1`, the error's `partial`.
- [ ] **Step 2: Run it and see it fail.** First the build fails: `span_end` and `ast_each_child` don't exist. With the field and `ast_each_child` added (Step 3's interface, no end set yet), `bin/unit-tests` reports both tests failing, with empty ranges (`0:0`).
- [ ] **Step 3: Set the ends.**
  - **`finish` at the end of each `parse_` function that returns a node,** through a wrapper that calls it only when `span_end` isn't set yet. An inner node keeps its own end; `(a)` is the exception, whose `a` gets the `)`'s end where `parse_primary` moves its `start` to the `(` (`:587`, Decision 1). The wrappers go around:
    - `parse_primary`;
    - `parse_unary` and the cast;
    - `parse_whole_type` and `parse_type`;
    - `parse_param`;
    - each statement in `parse_statements` (`:2879`; the statement is read and added at `:2982-2992`), after its `;`;
    - each top-level declaration in `parse_top_level_declaration` (`:4941`; read and added at `:4958-5004`);
    - each field, union member and enum member in their loops.
  - **Explicitly, inside loops:**
    - each postfix node as it is made (`.*` `:700`, `.x` `:707`, `[i]` `:762`, call `:777`);
    - each `Ast_Binary` (`:968-974`), which has the same value as its `end`;
    - each literal's `}` or `]`;
    - each block's `}` (`parse_block_rest`, `:2225`, and the switch's, `:1626`, and the block `parse_if` wraps a switch in, `:1718`);
    - each `case`;
    - each `Ast_Error`, past its last skipped token (`:1474`, `:2695`, `:2797`);
    - each `else if` branch (`parse_if`'s loop, `:1726`) and each `#if` arm (`else #if`, `:1772`), which the statement's wrapper doesn't reach: it sets the first's;
    - each generic struct's parameter (`parse_struct_params`'s loop, `:4054`), which `parse_param` doesn't read.
  - **The written types the parser makes from tokens it has read already,** outside `parse_type`: a literal's type from its name (`T.{...}`, `:718`, the name's range) or from its call (`Pair(u8, u8).{}`, `:745`, the call's range), a tagged union's tag type (`:4107`) and an enum's integer type (`:4157`), each its name's range. And a top-level `#run { }`'s procedure (`:4361`), the run's range.
  - `node_like` copies it, and so `ast_clone` keeps it (every case of `ast_clone` makes its node with `node_like`, field by field; nothing copies the base whole).
  - The variables the parser makes from one token: a `for`'s named iterator (`loop_variable`, `parse_for`), each name of a multiple declaration (`a, b := f();`, `:1300`) and a broken statement's guesses (`guessed_var`) get their name's range; the implicit `it` and `it_index`, which have no text of their own, get the `for` keyword's. One guess is the statement itself: the `Ast_Var` that `recover_statement` returns for `x := 1 +;` (`guessed_var` at `:2706`, its `value` the error) gets the statement's range, its error's, as the second test expects, set there explicitly since the statement's wrapper won't override the name's.
  - So `names_check`'s range invariant holds for every node `ast_each_child` reaches, but the checker's nodes with no text (`span_end` `{}`, the Interfaces above): an enum member's implicit value is the one it reaches, and it skips it (an `Ast_Int` at its `Ast_Const` member's own `pos`).
  - `name_module_member` sets the `Ast_Name`'s `start` and `span_end` from the member's. `member_chain` (through `member_link`) gives each node it makes the written name's `span_end`, its `start` left as today (Decision 1). `place_named_values` gives each group literal it makes (at its first name) the range from that name to its last value's `span_end`.
- [ ] **Step 4: Run the tests and see them pass.** Run every unit test and `bin/run-tests`: nothing else changes (no dump prints `span_end`).
- [ ] **Step 5: Commit.** `Give every node the end of its range`, on both hosts.

### Task 2: Diagnostics carry a range

**Files:**
- Modify: `src/diag.h`, `src/diag.cpp` (`Diagnostic.end`, `diag_error_range`, `diag_fill_ends`).
- Modify: `src/lexer.cpp`, `src/lexer.h` (`lex_token_end`; `lex()`'s loop, `:455-492`, keeps calling the same per-kind functions).
- Modify: `src/ast.h`, `src/ast.cpp` (`ast_error`).
- Modify: the 70 calls at a node's `->start` (Fact 2) in `src/check_expr.cpp`, `src/checker.cpp`, `src/check_generic.cpp` and `src/parser.cpp`.
- Test: `tests/unit/test_diag.cpp`, `tests/unit/test_checker.cpp`.

**Interfaces:**
- `Position Diagnostic.end`: just past what the message is about; `{}` until given or filled.
- `void diag_error_range(Diagnostics *d, Position start, Position end, const char *fmt, ...)`: `diag_error` with an end. Both call `static void diag_error_v(Diagnostics *, Position, Position, const char *, va_list)`.
- `void ast_error(Diagnostics *d, Ast *node, const char *fmt, ...)`: the message about the whole of `node`, `start` to `span_end`.
- `s32 lex_token_end(String text, Position at)`: the column just past the token that starts at `at`, by the lexer's rules, with no diagnostics. It lexes one token with the existing per-kind functions on a lexer of its own, whose diagnostics are freed. At a line's end or past the text it is `at.col + 1`.
- `void diag_fill_ends(Diagnostics *d)`: each message whose `end` is `{}` gets `{pos.file, pos.line, lex_token_end(text, pos)}`, its file's text. A message with no position (`pos.line == 0`) is left as it is.

- [ ] **Step 1: Write the failing tests.**
  - `tests/unit/test_diag.cpp`, `TEST(a_token_ends_where_the_lexer_says)`: `lex_token_end` of `"x := foo.bar(\"a b\", 12.5e3) #run\n"` at:
    - column 1 is 2;
    - 3 is 5 (`:=`);
    - 6 is 9;
    - 14 is 19 (the string, quotes included);
    - 21 is 27;
    - 29 is 33 (`#run`);
    - 33 (the line's end) is 34.
  - `tests/unit/test_checker.cpp`, with a helper `ranged_messages(Arena *a, const char *text)`. It is `check_source`'s steps, then `diag_fill_ends`, then each message as `L:C-L:C: MESSAGE\n` in order. `TEST(diagnostics_have_ranges)`: of
    ```
    main :: () {
        a: [3]int = .[1, 2];
        putz("hi");
        b := 1 +;
    }
    ```
    it is exactly
    ```
    2:17-2:24: '[3]int' has 3 elements, but this literal gives 2
    3:5-3:9: unknown identifier 'putz'
    4:13-4:14: expected an expression, found ';'
    ```
- [ ] **Step 2: Run them and see them fail** (the functions don't exist: the build fails).
- [ ] **Step 3: Write it.** Convert the 70 calls: `diag_error(c->diag, X->start, ...)` becomes `ast_error(c->diag, X, ...)`. Each conversion keeps the message's words and position, and Fact 2's `grep` must then find none.
- [ ] **Step 4: Run every test.** `bin/run-tests` passes unchanged: `diag_render` never reads `end`.
- [ ] **Step 5: Commit.** `Give each diagnostic a range`, on both hosts.

### Task 3: The names index

**Files:**
- Create: `src/names.h`, `src/names.cpp` (included in `src/all.cpp` after `check_generic.cpp`).
- Modify: `src/ast.h` (`Ast_Type.decl`, `qualifier_decl`, `resolved`; `Ast_File.editor`).
- Modify: `src/checker.cpp` (`resolve_written` stores `resolved`; `resolve_declared_type` stores `decl`; `resolve_qualified_name` stores `qualifier_decl`).
- Modify: `src/check_generic.cpp` (`written_generic` and `check_written_instance` store `decl`, the generic struct).
- Create: `tests/unit/names_mode.cpp`. Modify: `tests/unit/unit.cpp` (dispatch `--names` as `--interpret` is, before `helper_mode`, `:459-480`; usage comment `:7-16`).
- Create: `tests/unit/test_names.cpp` (included after `test_checker.cpp`).
- Create: `tests/names/declarations.rig`, `members.rig`, `modules.rig`, `type_values.rig` (Decision 9), `load/other.rig`, `modules/Shapes/module.rig`, and their `.names`.
- Modify: `tests/runner.cpp` (`names_run_test`, `names_error_test`, `names_dump_tests`; header comment), `CONTRIBUTING.md` (a bullet after "Interpreted", `:103`).

**Interfaces** (`src/names.h`):
```cpp
enum Name_Kind : u8 { NAME_PROCEDURE, NAME_STRUCT, NAME_UNION, NAME_ENUM, NAME_ENUM_MEMBER, NAME_FIELD,
                      NAME_CONSTANT, NAME_GLOBAL, NAME_LOCAL, NAME_PARAMETER, NAME_MODULE, NAME_LIBRARY };
enum Name_Flags : u8 { NAME_DEPENDENT = 1, NAME_IMPLICIT = 2 };

struct Name_Declaration {
    Ast *decl;        // the declaration's own node (a generic's, never a clone's)
    Position name;    // its name, as written (a $T's after the '$', an import's at its alias)
    s32 length;       // the name's bytes
    Name_Kind kind;
    s32 scope;        // its Name_Scope, -1 at the top level: added by Task 5
};
struct Name_Reference { Position at; s32 length; s32 declaration; u8 flags; };
struct Name_String { Position at; s32 length; s32 file; };  // a #load's or #import's string, quotes included
struct Names {
    Diagnostics *d;
    Arena arena;
    Array<Name_Declaration> declarations;
    Array<Name_Reference> references;   // the declarations' own names are not among them
    Array<Name_String> strings;
    Array<Name_Scope> scopes;           // added by Task 5, which defines Name_Scope
    Table<s32> by_name;                 // a declaration's index, by its name's position
    Table<s32> by_reference;            // a reference's index, by its position
    Array<Array<s64>> line_starts;      // each file's, made when first needed
};
void names_build(Names *n, Ast_File *file, Diagnostics *d);
s32 names_declaration_at(Names *n, Position at);   // the declaration whose name, or a reference to it, is at `at`; -1
String names_comment(Arena *a, String text, Position start);   // Decision 7
const char *names_kind(Name_Kind kind);           // "procedure", ..., "enum member", ...
String names_dump(Arena *a, Names *n, s32 file);
bool names_check(Names *n, Ast_File *file, String *why);   // Decision 8's invariants
void names_free(Names *n);
```

**The dump** (`names_dump`, documented in `names.h`). It covers the declarations, references and strings written in `file`, sorted by position, one a line:
- `L:C-L:C NAME declares KIND`, then each line of its comment as `    // TEXT`;
- `L:C-L:C NAME -> PATH:L:C KIND`, the declaration's name position, then ` dependent` or ` implicit` when flagged;
- `L:C-L:C "STRING" -> PATH`.

A path under the current directory is shown relative, with `/`; any other is shown as loaded.

- [ ] **Step 1: Write the test programs and their expectations,** each byte for byte as here.
  - `tests/names/declarations.rig`:
    ```rig
    // What each name written in a program means (issue #309): locals,
    // parameters, globals, constants, procedures, structs, enums and aliases,
    // each linked to its declaration, with its comment.

    // A point on the plane.
    Vec2 :: struct {
        // Across.
        x: float;
        y: float;
    }

    Mode :: enum { FREE; BUSY; }

    V :: Vec2;
    LIMIT :: 10;
    counter: int;
    kept: float;

    // The length of v, squared.
    length_squared :: (v: V) -> float {
        return v.x * v.x + v.y * v.y;
    }

    main :: () {
        p := Vec2.{x = 3, y = 4};
        m: Mode = .BUSY;
        if m == Mode.BUSY { keep(length_squared(p)); }
        for i: 0..LIMIT {
            counter += i;
        }
        {
            counter := 1;
            counter += 2;
        }
    }

    keep :: (f: float) {
        kept = f;
    }
    ```
    `tests/names/declarations.names`:
    ```text
    6:1-6:5 Vec2 declares struct
        // A point on the plane.
    8:5-8:6 x declares field
        // Across.
    9:5-9:6 y declares field
    12:1-12:5 Mode declares enum
    12:16-12:20 FREE declares enum member
    12:22-12:26 BUSY declares enum member
    14:1-14:2 V declares constant
    14:6-14:10 Vec2 -> tests/names/declarations.rig:6:1 struct
    15:1-15:6 LIMIT declares constant
    16:1-16:8 counter declares global
    17:1-17:5 kept declares global
    20:1-20:15 length_squared declares procedure
        // The length of v, squared.
    20:20-20:21 v declares parameter
    20:23-20:24 V -> tests/names/declarations.rig:14:1 constant
    21:12-21:13 v -> tests/names/declarations.rig:20:20 parameter
    21:14-21:15 x -> tests/names/declarations.rig:8:5 field
    21:18-21:19 v -> tests/names/declarations.rig:20:20 parameter
    21:20-21:21 x -> tests/names/declarations.rig:8:5 field
    21:24-21:25 v -> tests/names/declarations.rig:20:20 parameter
    21:26-21:27 y -> tests/names/declarations.rig:9:5 field
    21:30-21:31 v -> tests/names/declarations.rig:20:20 parameter
    21:32-21:33 y -> tests/names/declarations.rig:9:5 field
    24:1-24:5 main declares procedure
    25:5-25:6 p declares local
    25:10-25:14 Vec2 -> tests/names/declarations.rig:6:1 struct
    25:16-25:17 x -> tests/names/declarations.rig:8:5 field
    25:23-25:24 y -> tests/names/declarations.rig:9:5 field
    26:5-26:6 m declares local
    26:8-26:12 Mode -> tests/names/declarations.rig:12:1 enum
    26:16-26:20 BUSY -> tests/names/declarations.rig:12:22 enum member
    27:8-27:9 m -> tests/names/declarations.rig:26:5 local
    27:13-27:17 Mode -> tests/names/declarations.rig:12:1 enum
    27:18-27:22 BUSY -> tests/names/declarations.rig:12:22 enum member
    27:25-27:29 keep -> tests/names/declarations.rig:37:1 procedure
    27:30-27:44 length_squared -> tests/names/declarations.rig:20:1 procedure
    27:45-27:46 p -> tests/names/declarations.rig:25:5 local
    28:9-28:10 i declares local
    28:15-28:20 LIMIT -> tests/names/declarations.rig:15:1 constant
    29:9-29:16 counter -> tests/names/declarations.rig:16:1 global
    29:20-29:21 i -> tests/names/declarations.rig:28:9 local
    32:9-32:16 counter declares local
    33:9-33:16 counter -> tests/names/declarations.rig:32:9 local
    37:1-37:5 keep declares procedure
    37:10-37:11 f declares parameter
    38:5-38:9 kept -> tests/names/declarations.rig:17:1 global
    38:12-38:13 f -> tests/names/declarations.rig:37:10 parameter
    ```
  - `tests/names/members.rig`:
    ```rig
    // Fields reached through using and anonymous members, a using parameter's
    // fields, a tagged union's members and a literal's names, each linked to
    // the field as written (issue #309).

    Vec2 :: struct { x: float; y: float; }

    Entity :: struct {
        position: Vec2;
        union { id: int; key: s64; };
    }

    Player :: struct {
        using entity: Entity;
        name: string;
    }

    Shape :: union #tagged { circle: float; empty: void; }

    move :: (using p: *Player, by: float) {
        position.x += by;
    }

    area :: (s: Shape) -> float {
        if s == {
            case .circle; return it * it * 3;
            case .empty; return 0;
        }
        return 0;
    }

    main :: () {
        p := Player.{entity = .{id = 7}, name = "a"};
        move(*p, 1);
        p.position.y = p.position.x;
        p.id = 8;
        k := p.key;
        s := Shape.empty;
        area(s);
    }
    ```
    `tests/names/members.names`:
    ```text
    5:1-5:5 Vec2 declares struct
    5:18-5:19 x declares field
    5:28-5:29 y declares field
    7:1-7:7 Entity declares struct
    8:5-8:13 position declares field
    8:15-8:19 Vec2 -> tests/names/members.rig:5:1 struct
    9:13-9:15 id declares field
    9:22-9:25 key declares field
    12:1-12:7 Player declares struct
    13:11-13:17 entity declares field
    13:19-13:25 Entity -> tests/names/members.rig:7:1 struct
    14:5-14:9 name declares field
    17:1-17:6 Shape declares union
    17:26-17:32 circle declares field
    17:41-17:46 empty declares field
    19:1-19:5 move declares procedure
    19:16-19:17 p declares parameter
    19:20-19:26 Player -> tests/names/members.rig:12:1 struct
    19:28-19:30 by declares parameter
    20:5-20:13 position -> tests/names/members.rig:8:5 field
    20:14-20:15 x -> tests/names/members.rig:5:18 field
    20:19-20:21 by -> tests/names/members.rig:19:28 parameter
    23:1-23:5 area declares procedure
    23:10-23:11 s declares parameter
    23:13-23:18 Shape -> tests/names/members.rig:17:1 union
    24:8-24:9 s -> tests/names/members.rig:23:10 parameter
    25:15-25:21 circle -> tests/names/members.rig:17:26 field
    25:30-25:32 it -> tests/names/members.rig:25:9 local implicit
    25:35-25:37 it -> tests/names/members.rig:25:9 local implicit
    26:15-26:20 empty -> tests/names/members.rig:17:41 field
    31:1-31:5 main declares procedure
    32:5-32:6 p declares local
    32:10-32:16 Player -> tests/names/members.rig:12:1 struct
    32:18-32:24 entity -> tests/names/members.rig:13:11 field
    32:29-32:31 id -> tests/names/members.rig:9:13 field
    32:38-32:42 name -> tests/names/members.rig:14:5 field
    33:5-33:9 move -> tests/names/members.rig:19:1 procedure
    33:11-33:12 p -> tests/names/members.rig:32:5 local
    34:5-34:6 p -> tests/names/members.rig:32:5 local
    34:7-34:15 position -> tests/names/members.rig:8:5 field
    34:16-34:17 y -> tests/names/members.rig:5:28 field
    34:20-34:21 p -> tests/names/members.rig:32:5 local
    34:22-34:30 position -> tests/names/members.rig:8:5 field
    34:31-34:32 x -> tests/names/members.rig:5:18 field
    35:5-35:6 p -> tests/names/members.rig:32:5 local
    35:7-35:9 id -> tests/names/members.rig:9:13 field
    36:5-36:6 k declares local
    36:10-36:11 p -> tests/names/members.rig:32:5 local
    36:12-36:15 key -> tests/names/members.rig:9:22 field
    37:5-37:6 s declares local
    37:10-37:15 Shape -> tests/names/members.rig:17:1 union
    37:16-37:21 empty -> tests/names/members.rig:17:41 field
    38:5-38:9 area -> tests/names/members.rig:23:1 procedure
    38:10-38:11 s -> tests/names/members.rig:37:5 local
    ```
  - `tests/names/modules.rig`:
    ```rig
    // #import and #load strings link to the module's module.rig and the file,
    // a named import's name to its module, and S.x to the module's
    // declaration (issue #309).

    #import "Shapes";
    S :: #import "Shapes";
    #load "load/other.rig";

    main :: () {
        c: S.Circle;
        c.radius = cast(float) other_value();
        total := S.area(c) + area(c) + cast(float) OTHER_LIMIT;
    }
    ```
    `tests/names/modules/Shapes/module.rig`:
    ```rig
    // The module modules.rig imports.

    Circle :: struct { radius: float; }

    // The area of c.
    area :: (c: Circle) -> float { return c.radius * c.radius * 3; }
    ```
    `tests/names/load/other.rig`:
    ```rig
    // The file modules.rig loads.

    // The answer.
    other_value :: () -> int { return OTHER_LIMIT; }

    OTHER_LIMIT :: 42;
    ```
    `tests/names/modules.names`:
    ```text
    5:9-5:17 "Shapes" -> tests/names/modules/Shapes/module.rig
    6:1-6:2 S declares module
    6:14-6:22 "Shapes" -> tests/names/modules/Shapes/module.rig
    7:7-7:23 "load/other.rig" -> tests/names/load/other.rig
    9:1-9:5 main declares procedure
    10:5-10:6 c declares local
    10:8-10:9 S -> tests/names/modules.rig:6:1 module
    10:10-10:16 Circle -> tests/names/modules/Shapes/module.rig:3:1 struct
    11:5-11:6 c -> tests/names/modules.rig:10:5 local
    11:7-11:13 radius -> tests/names/modules/Shapes/module.rig:3:20 field
    11:28-11:39 other_value -> tests/names/load/other.rig:4:1 procedure
    12:5-12:10 total declares local
    12:14-12:15 S -> tests/names/modules.rig:6:1 module
    12:16-12:20 area -> tests/names/modules/Shapes/module.rig:6:1 procedure
    12:21-12:22 c -> tests/names/modules.rig:10:5 local
    12:26-12:30 area -> tests/names/modules/Shapes/module.rig:6:1 procedure
    12:31-12:32 c -> tests/names/modules.rig:10:5 local
    12:48-12:59 OTHER_LIMIT -> tests/names/load/other.rig:6:1 constant
    ```
  - **The runner.** Add `names_dump_tests`, which lists `tests/names/*.rig` (not its subdirectories) and runs `UNIT_TESTS --names tests/names/NAME.rig --dump` for each, reported as `names tests/names/NAME`. Its stdout must equal `NAME.names`, its stderr must be empty, and it must exit 0. Also add `names_run_test` and `names_error_test`, `run_directory`'d over `RUN_PROGRAMS` and `ERROR_PROGRAMS` right after the interpreted tests (`runner.cpp:14252`), reported as `names tests/run/NAME` and `names tests/errors/NAME`. Each runs `UNIT_TESTS --names FILE` and holds its exit and stderr to exactly what `check_run_test` and `check_error_test` hold `rig check`'s to, `.check.err` included, after `with_module_placeholders` with `unit_tests_modules` (as `interpreted_test` does).
  - **`tests/unit/test_names.cpp`, `TEST(a_declarations_comment)`.** Take `text` =
    ```
    // One.
    // Two.
    f :: () {}

    // Apart.

    g :: () {}
    x := 1; // after code
    h :: () {}
        //   Indented.
        k :: 1;
    T :: struct { a: int; b: int; }
    ```
    `names_comment(&a, text, P)` is:
    - at `{0, 3, 1}`: `"One.\nTwo."`;
    - at `{0, 7, 1}`: `""` (a blank line between);
    - at `{0, 9, 1}`: `""` (the line above isn't a comment);
    - at `{0, 11, 5}`: `"  Indented."` (one space taken);
    - at `{0, 12, 23}`, `b`: `""` (it doesn't start its line).
- [ ] **Step 2: Run them and see them fail** (the `--names` mode doesn't exist: unit-tests takes `--names` as a test filter, runs no test and prints `0 passed, 0 failed`, so the runner reports each `names` test failing on that stdout).
- [ ] **Step 3: Write it.**
  - **The written types' fields** (Decision 3). In `resolve_written`, the inner body becomes `resolve_written_inner` and the wrapper stores `written->resolved`. Rejected alternative: storing in `written->type` (Fact 5).
  - **`names_build`'s walk** (Decision 4), one function a node kind, recursing with `ast_each_child` and following an if's arms along a loop (`ast_next_arm`):
    - `Ast_Name`: its `decl`; its `module`'s import at `module_pos`. A name with `through` (a using parameter's field) has the parameter as its `decl` (`ast.h:895-896`): that isn't linked, and each field of `through`'s chain whose name is written is instead (`20:5-20:13 position -> ... field` in `members.names`, not the parameter `p`).
    - `Ast_Member`:
      - `of_enum`: the enum member;
      - `of_tagged`: the tagged member;
      - otherwise: the field at `index` of the operand's type, through a pointer.
    - `Ast_Dot_Name`: the enum's member of that name, or the tagged member.
    - `Ast_Literal`: each name at `name_positions[i]`, its field `fields[i]` of the literal's type.
    - `Ast_Case`: its `member`; and its `it` (`Ast_Case.it`, which the checker makes at the `case`, `checker.cpp:3257`, and no child field holds), a declaration with no "declares" line (Decision 4's implicit names).
    - A declaration a reference reaches that no walk met (a broken switch's guessed `it`, `checker.cpp:3449`, which nothing holds) is recorded when first reached, at its position, so `names_check`'s third invariant holds.
    - A generic's call's baked arguments (`g(int, 1)` for `g :: ($T: Type, x: T)`): `check_generic_call` drops them from `Ast_Call.args` after checking, so a walk over the checked call never reaches the written `int` (`ast_each_child`'s comment). `names_build` must still link the names in them: through the instance's bindings, or by keeping the written arguments where the walk finds them.
    - `Ast_Type`:
      - `decl`;
      - `qualifier_decl` at `qualifier_pos`;
      - a `$T` that `declares` is a declaration, at one column past its `pos`.
    - **Declarations:**
      - `Ast_Proc`, `Ast_Param`, `Ast_Var`, `Ast_Const`, `Ast_Struct` (and its `Ast_Field`s), `Ast_Enum` (and its members, which mark their kind), `Ast_Library`;
      - `Ast_Load` (its alias, a module);
      - an `Ast_Error`'s `declares`.
    - **Strings:** each `Ast_Load`'s string, from `path_pos` to its closing quote, naming `scopes[imports].module_file` for an import and `file` for a load. The order is Decision 4's: the instances and struct instances are walked here already, last, with `NAME_DEPENDENT`; Task 4 adds the shadows before them.
  - **`names_check`** walks every node, as Step 1 of Task 1's test does, for the range invariant.
  - **`names_mode.cpp`:**
    - `static void names_mode(void *data)`, given a `Names_Mode {argc, argv, status}`, run on the compiler's stack by `os_run_on_stack` as `interpret_mode` is (`Interpret_Mode`, `unit.cpp`). It is dispatched before `helper_mode`, so it makes stdout and stderr binary itself (`_setmode`, as `helper_mode` does).
    - Usage on stderr, `usage: unit-tests --names FILE.rig [--dump]`, exit 2.
    - Then Decision 8's steps.
- [ ] **Step 4: Run every test.** The new `names` tests pass on both hosts, and so do all the others, unchanged.
- [ ] **Step 5: Commit.** `Record what every written name means`, on both hosts.

### Task 4: A generic's own body, resolved once

**Files:**
- Modify: `src/check.h` (`Checker.shadowing`), `src/ast.h` (`Ast_File.shadows`, `Ast_Instance.shadow`).
- Modify: `src/check_generic.cpp`:
  - `check_generic_shadows`, new;
  - in `check_instance` (`:2079`) and `check_struct_instance` (`:2890-2935`), the `shadowing` cases;
  - the generic struct's own fields (`shadow_fields`).
- Modify: `src/check_run.cpp` (`check_run`, `:657-712`: no run while shadowing), `src/checker.cpp` (`check_body`'s skip, `:3731-3739`; `check()` calls `check_generic_shadows` before `mark_test_only`, `:6294`, in editor mode).
- Modify: `src/names.cpp` (walk the shadows, before the instances Task 3 walks with `NAME_DEPENDENT`).
- Create: `tests/names/generics.rig`, `tests/names/generics.names`. Modify: `tests/names/type_values.names` (Decision 9: its `T == Vec2` lines lose ` dependent`).
- Test: `tests/unit/test_names.cpp`.

**Interfaces:**
- `bool Checker.shadowing`: set while `check_generic_shadows` checks a shadow (Decision 5).
- `void check_generic_shadows(Checker *c)`: one shadow for each generic procedure in `file->procs` that isn't broken, in order. Each shadow's `Ast_Instance` has `shadow = true` and goes in `file->shadows`, never in `file->instances` or in the generic's `instances`.
- `Array<Ast_Instance *> Ast_File.shadows`: what the index walks for a generic's own body.

- [ ] **Step 1: Write the failing tests.**
  - `tests/names/generics.rig`:
    ```rig
    // A generic's own body is linked once, at its declaration (issue #309): a
    // name that doesn't depend on T as anywhere else, one that does as in the
    // first instance, marked dependent. One no call instantiates still links
    // what doesn't depend on T.

    Vec2 :: struct { x: float; y: float; }
    Vec3 :: struct { x: float; y: float; z: float; }

    Pair_List :: struct (K: Type, V: Type) {
        keys: [..]K;
        values: [..]V;
    }

    sum_x :: (a: $T, b: T, scale: Vec2) -> float {
        total := a.x + b.x;
        return total * scale.x;
    }

    never_called :: (a: $T, origin: Vec2) -> float {
        return origin.y + a.size;
    }

    repeat :: ($N: int, v: Vec2) -> float {
        return v.x * cast(float) N;
    }

    main :: () {
        v := Vec2.{1, 2};
        w := Vec3.{1, 2, 3};
        sum_x(v, v, v);
        sum_x(w, w, v);
        repeat(3, v);
        list: Pair_List(string, int);
        list.keys.count = 0;
    }
    ```
    `tests/names/generics.names`:
    ```text
    6:1-6:5 Vec2 declares struct
    6:18-6:19 x declares field
    6:28-6:29 y declares field
    7:1-7:5 Vec3 declares struct
    7:18-7:19 x declares field
    7:28-7:29 y declares field
    7:38-7:39 z declares field
    9:1-9:10 Pair_List declares struct
    9:22-9:23 K declares parameter
    9:31-9:32 V declares parameter
    10:5-10:9 keys declares field
    10:15-10:16 K -> tests/names/generics.rig:9:22 parameter
    11:5-11:11 values declares field
    11:17-11:18 V -> tests/names/generics.rig:9:31 parameter
    14:1-14:6 sum_x declares procedure
    14:11-14:12 a declares parameter
    14:15-14:16 T declares parameter
    14:18-14:19 b declares parameter
    14:21-14:22 T -> tests/names/generics.rig:14:15 parameter
    14:24-14:29 scale declares parameter
    14:31-14:35 Vec2 -> tests/names/generics.rig:6:1 struct
    15:5-15:10 total declares local
    15:14-15:15 a -> tests/names/generics.rig:14:11 parameter
    15:16-15:17 x -> tests/names/generics.rig:6:18 field dependent
    15:20-15:21 b -> tests/names/generics.rig:14:18 parameter
    15:22-15:23 x -> tests/names/generics.rig:6:18 field dependent
    16:12-16:17 total -> tests/names/generics.rig:15:5 local
    16:20-16:25 scale -> tests/names/generics.rig:14:24 parameter
    16:26-16:27 x -> tests/names/generics.rig:6:18 field
    19:1-19:13 never_called declares procedure
    19:18-19:19 a declares parameter
    19:22-19:23 T declares parameter
    19:25-19:31 origin declares parameter
    19:33-19:37 Vec2 -> tests/names/generics.rig:6:1 struct
    20:12-20:18 origin -> tests/names/generics.rig:19:25 parameter
    20:19-20:20 y -> tests/names/generics.rig:6:28 field
    20:23-20:24 a -> tests/names/generics.rig:19:18 parameter
    23:1-23:7 repeat declares procedure
    23:13-23:14 N declares parameter
    23:21-23:22 v declares parameter
    23:24-23:28 Vec2 -> tests/names/generics.rig:6:1 struct
    24:12-24:13 v -> tests/names/generics.rig:23:21 parameter
    24:14-24:15 x -> tests/names/generics.rig:6:18 field
    24:30-24:31 N -> tests/names/generics.rig:23:13 parameter
    27:1-27:5 main declares procedure
    28:5-28:6 v declares local
    28:10-28:14 Vec2 -> tests/names/generics.rig:6:1 struct
    29:5-29:6 w declares local
    29:10-29:14 Vec3 -> tests/names/generics.rig:7:1 struct
    30:5-30:10 sum_x -> tests/names/generics.rig:14:1 procedure
    30:11-30:12 v -> tests/names/generics.rig:28:5 local
    30:14-30:15 v -> tests/names/generics.rig:28:5 local
    30:17-30:18 v -> tests/names/generics.rig:28:5 local
    31:5-31:10 sum_x -> tests/names/generics.rig:14:1 procedure
    31:11-31:12 w -> tests/names/generics.rig:29:5 local
    31:14-31:15 w -> tests/names/generics.rig:29:5 local
    31:17-31:18 v -> tests/names/generics.rig:28:5 local
    32:5-32:11 repeat -> tests/names/generics.rig:23:1 procedure
    32:15-32:16 v -> tests/names/generics.rig:28:5 local
    33:5-33:9 list declares local
    33:11-33:20 Pair_List -> tests/names/generics.rig:9:1 struct
    34:5-34:9 list -> tests/names/generics.rig:33:5 local
    34:10-34:14 keys -> tests/names/generics.rig:10:5 field
    ```
    The lines it pins:
    - `15:16-15:17 x -> ... field dependent`: `a.x` with `a: $T`, the first instance's (`Vec2`) field.
    - `16:26-16:27 x -> ... field`, not dependent: `scale.x` inside the generic.
    - `20:19-20:20 y -> ... field`: in `never_called`, which no call instantiates. `a.size` there links nothing.
    - `24:30-24:31 N -> tests/names/generics.rig:23:13 parameter`: a constant parameter's use links to its declaration, and so does `T` (`14:21-14:22`).
    - `34:10-34:14 keys -> tests/names/generics.rig:10:5 field`: through a struct instance, the generic struct's own field.
  - `tests/unit/test_names.cpp`, `TEST(shadows_say_nothing)`: `check_with_preload`'s steps with `editor` set (`load_program`, `file->editor = true`, `check`), on `tests/errors/generic_struct_procedures.rig`'s text read from the file. Its messages, sorted, are exactly those of the same steps without `editor`. And `file->instances.count`, `file->struct_instances.count` and `file->constants_not_types.count` are the same both ways. This is the program a constant parameter's untyped binding crashed on (Fact 11).
- [ ] **Step 2: Run them and see them fail.** `names tests/names/generics` fails: with no shadow, `16:26 x` is `dependent` and `20:19 y` is missing.
- [ ] **Step 3: Write it** (Decision 5).
- [ ] **Step 4: Run every test.** The `names tests/errors/*` and `names tests/run/*` runs are what show the shadows say nothing and never crash.
- [ ] **Step 5: Commit.** `Resolve a generic's own body once, for editors`, on both hosts.

### Task 5: Scopes and the top level, kept

**Files:**
- Modify: `src/check.h` (`Checker.scope_owners`; `check_visible_names`, `check_kept_free`), `src/checker.cpp`:
  - `push_scope(c, owner)` at its 9 calls (Fact 7);
  - `pop_scope`;
  - `Outer_Scopes`, `leave_scopes` and `return_to_scopes`;
  - `declare()` records;
  - `check()` keeps the top level;
  - `check_visible_names`.
- Modify: `src/ast.h` (`Ast_File.kept_scopes`, `Ast_File.kept_declarations`, `Ast_File.kept`).
- Modify: `src/names.h`, `src/names.cpp` (`Name_Scope`, `names_scopes_dump`).
- Test: `tests/unit/test_names.cpp`.

**Interfaces:**
- `struct Kept_Scope { Ast *owner; Ast *outer; }` (`ast.h`): one for each `push_scope` in editor mode, outside instances, so a scope with no names is kept too. `outer` is the owner of the scope around it, null at a body's outermost.
- `struct Kept_Declaration { Ast *decl; Ast *owner; }` (`ast.h`): one for each `declare()`, in the same cases. `owner` is the node of the scope `decl` was declared in.
- `struct Name_Visible { s32 declaration; Position from; }` and `struct Name_Scope { Position start, end; s32 parent; Array<Name_Visible> names; }`. `parent` is -1 for a body's outermost scope.
- `String names_scopes_dump(Arena *a, Names *n, s32 file)`: each scope of `file` as `L:C-L:C in L:C-L:C: NAME from L:C, ...`, sorted by start. It reads `in the top level` when there is no parent, and `(none)` when the scope has no names.
- `void check_visible_names(Checker *kept, s32 file, Array<Ast *> *out)`: every top-level declaration visible from `file`, each once. That covers its `#scope_file` names, its scope's names, its and its scope's imports' public names, and Preload's. It leaves out `predeclared`, which have no place.
- `Checker *Ast_File.kept`: in editor mode, the checker holding the top level (Decision 6); `check_kept_free(Ast_File *)` frees it.

- [ ] **Step 1: Write the failing tests** in `tests/unit/test_names.cpp`:
  - `TEST(scopes_are_kept)`: `check_source`'s steps with `editor`, `names_build`, then `names_scopes_dump(a, &n, 0)` of
    ```
    f :: (a: int) -> int {
        b := a;
        if b > 0 {
            c := b;
            return c;
        }
        return b;
    }
    main :: () {}
    ```
    is exactly
    ```
    1:22-8:2 in the top level: a from 1:22, b from 2:12
    3:14-6:6 in 1:22-8:2: c from 4:16
    9:12-9:14 in the top level: (none)
    ```
  - `TEST(a_local_is_visible_after_its_statement)`: in `"main :: () {\n    x := 1;\n    {\n        x := x + 1;\n    }\n}\n"`:
    - `names_declaration_at` the `x` read at `4:14` is the `x` declared at `2:5`;
    - the inner scope's dump line is `3:5-5:6 in 1:12-6:2: x from 4:20`.
  - `TEST(the_top_level_is_kept)`: of `"main :: () {}\nG :: 1;\n#scope_file\nh :: () {}\n"`, checked with `editor` by `check_source`'s steps (one file, no Preload, whose names `check_visible_names` would list too):
    - `check_visible_names(file->kept, 0, &out)`, sorted by name, is `G`, `h`, `main`;
    - `check_top_level_name(file->kept, str("h"), {0, 1, 1}, true)` is `h`'s `Ast_Proc`;
    - `file->kept` is null when `editor` isn't set.
- [ ] **Step 2: Run them and see them fail.**
- [ ] **Step 3: Write it** (Decision 6).
- [ ] **Step 4: Run every test** on both hosts, debug and release.
- [ ] **Step 5: Commit.** `Keep the scopes and the top level for editors`, on both hosts. Then the independent review of the whole branch.

## Notes

- **What later issues add on this.**
  - #310: `rig lsp-check` sets `editor`, calls `diag_fill_ends`, and writes the index from `Names` and `Ast_File.kept`. It also adds `declarations` display text, each `:=`'s type (`Ast_Var.type`) and call signatures. Its `unchecked` list is `Names.unchecked` (below), plus the project files only such branches load.
  - #313: hover uses `names_comment`. Go to type definition uses `Ast_Type.resolved` and a node's `type`.
  - #314: completion uses `Name_Scope`, `check_visible_names` and `Ast_Error.partial`. No scope inside a branch of an `#if` on `T` (one the shadow couldn't decide) is ever kept, not even a `for`'s: the shadow checks it in a scope of its own, which is no instance's, and an instance's scopes aren't kept. Its declarations are in no `Name_Scope`.
  - #315: rename refuses through `NAME_DEPENDENT`, scans `#if` branches' text, and checks clashes with `Name_Scope`.
- **Built-in names** (`array_add`, `size_of`, `int`) get no link: they have no place to go to. Hover on them, if wanted, is #313's.
- **After the branch review** (findings on PR #319):
  - **Members of a struct instance a shadow can't make** (`b.count` for `b: *Box($T)`, `local.count` for a `Box(int)` nothing else writes) link by what's written (`names.cpp`'s `written_type`): the struct the value's written type names and its own field of the name. That's the generic struct's own field for every instance, so it isn't `dependent`, `item: T` included. A name none of its own fields has (one a `using` field may reach) is left to the instances. A member's operand reaches its struct through one pointer at most, as the checker's `.` does (`pp.count` for `pp: **Box($T)` links nothing). The same reading links a struct literal's field names, by its written type (`Box(T).{count = 1}`, whatever it's given to) or, for `.{...}` alone, by its variable's or its assignment's target's; and `E.X` in a generic struct's own field's `#run` count (rename stays correct: the link is the same in every instance). A literal whose type the shadow can't make (`Box(T).{item = a, count = LIMIT + n}`) has its values checked there all the same (`check_expr.cpp`'s `check_literal`, in the shadow only), so `a`, `LIMIT` and `n` link as anywhere else.
  - **`#if` on `T` in a shadow.** Every condition is checked, and every branch, each in a scope of its own that isn't kept (`check_undecided_branches`), so `T` in each arm and `LIMIT` link as anywhere else. Such a branch is its own scope in the shadow, but in an instance it shares the scope around the `#if`, as `#if` makes no scope: only broken code tells them apart, a redeclaration (`x := 1;` before `#if T == float { x := 2.0; }`), which the instance taking the branch says and the shadow doesn't.
  - **Unchecked.** Each `#if` branch no check reached is in `Names.unchecked` and the dump (`L:C-L:C unchecked`), for #315's refusal: one not taken, top-level or in a body, and a generic's that no clone took, its shadow or an instance (a branch the shadow checked undecided is in no instance, so it's unchecked, though the shadow linked what in it doesn't depend on `T`). An arm whose condition was never checked either, an arm after the true one or after one that failed, or each arm of an `#if` never reached, is unchecked from its condition (`else #if OTHER == 2 {`: from `OTHER`), so the names in it, which link nothing, are in the range too; any other from its `{`. Which conditions were checked is `Ast_If_Directive.checked` (`decide_if`), and for a generic's own `#if`, any clone's.
  - **Left, by design:** in a generic no call instantiates, a name that depends on `T` (`a.size` for `a: $T`) links nothing, as it means nothing yet. So does, in a shadow, a `.{...}`'s field name where only an argument's or a result's type would give the struct, and a member of a call result that isn't one written result. With an instance, these link `dependent`. #315 should treat such a written name as it treats one in an `unchecked` range.
- **Linux** wasn't prototyped. Nothing here depends on the system, but paths in a dump are shown with `/` on both.

## Questions for the maintainer

None.
