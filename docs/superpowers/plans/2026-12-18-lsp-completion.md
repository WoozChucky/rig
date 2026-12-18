# rig lsp's completion, signature help and inlay hints: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #314 (design section 5). `rig lsp` answers:
- `textDocument/completion`:
  - after `.`, the members of the value before it: fields through one pointer, the fields `using` fields reach, an array's, a view's, a resizable array's or a string's built-in members; after an enum's name its members, after a tagged union's name its members that hold nothing, after a named import's name its module's public names;
  - after a `.` with nothing before it, an enum's members (a tagged union's in a `case`) where the expected type is known: a declaration's written type, an assignment's or a comparison's other side, a switch's `case`, a call's argument, a `return`;
  - otherwise the names visible at the place, the built-in names, and the keywords where a statement or a declaration can start; after `#`, the directives;
- `completionItem/resolve`: the item's documentation, its declaration's comment;
- `textDocument/signatureHelp`: inside a call's parentheses, the procedure's declaration, its parameters, the active one by the commas before the cursor;
- `textDocument/inlayHint`: `: TYPE` after the name of each `x := value` declaration in the range, and `workspace/inlayHint/refresh` after a check when the client takes it.

Completion is asked while the text is typed, so its place is almost always in text the last check never saw. It reads the text now, with Rig's own lexer, for what is being typed and the expression before the cursor, and the last check's index for what the names mean: the scopes at the place the cursor maps back to, nearest, and the declarations' types. `rig lsp-check`'s index gains four small things for it (Fact 4).

**Architecture:**
- **The index gains** (Task 1, `lsp_check.*`, `lsp_index.*`): a `using` field's and parameter's flag; a procedure's first result's type name and declaration; each parameter's type declaration; each scope's implicit names (a `for`'s `it` and `it_index`, a case's `it`) with their types.
- **One index and one text, pure** (Tasks 2-3, new `src/lsp_completion.h`, `src/lsp_completion.cpp`). Nothing there knows the server:
  - the text before the cursor, lexed (`lsp_before`): inside a comment or a string, the word typed, the tokens before it with their brackets matched;
  - what is completed there (`lsp_completion_at`), the postfix chain before a `.` (`lsp_chain`), the expected type's place before a bare `.` (`lsp_expected_at`), the call around the cursor (`lsp_call_at`);
  - the names visible at an offset of an index (`lsp_visible_names`), a chain's type (`lsp_chain_type`), the procedure a callee chain names (`lsp_chain_callee`), a type's members (`lsp_members`), a parameter's type (`lsp_parameter_type`), a signature's parameters (`lsp_signature_parameters`);
  - the built-in names, keywords and directives, from the compiler's own tables;
  - the answers' JSON.
- **The requests** (Tasks 4-6, `src/lsp.cpp`), on the main thread, answered at once:
  - **The program:** the first of `lsp_programs_of`'s whose index lists the file and holds its text now; one whose place is in an `#if` branch it didn't take comes last. The place is mapped back through the edits, nearest (`lsp_edits_unmap_near`), so text typed since maps to where it was typed.
  - **Results** (item ranges, data, hints) are in the text now.
- **Capabilities** are announced as each task adds its request.
- **Seven tasks**, each a commit run on both systems:
  1. the index's additions;
  2. the text before the cursor;
  3. names and types in one index;
  4. completion and resolve;
  5. signature help;
  6. inlay hints;
  7. the spec, the docs and the VS Code check.

**Tech Stack:** C++ (unity build), `lexer.h` (`lex`), `json.h`, `lsp_text.h`, `lsp_index.h`, `lsp_navigation.h` (`lsp_matches`, `lsp_edits_untouched`, `lsp_whole_name`, `lsp_unchecked_at`), `lsp.h`; unit tests (new `tests/unit/test_lsp_completion.cpp`, `test_lsp_index.cpp`, #311's `Checks_Test` and its stand-in `index DIR`); the runner's index tests (`tests/lsp/index/`) and sessions (`tests/lsp/session/`); `editors/vscode/test/check.js` (Windows only); Markdown spec and docs.

**Spec:**
- GitHub issue #314 (`gh issue view 314 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`:
  - section 5 (Completion, Signature help, Inlay hints);
  - section 4, Between checks: "Completion is the exception: it is asked mid-word, so it uses the newest index's scopes at the mapped position plus the text before the cursor";
  - section 3 (the index's `scopes`, `members`, `types`, `calls`);
  - section 6 (`rig.inlayHints`).
- Plans' notes:
  - #321's `docs/superpowers/plans/2026-12-11-lsp-check.md`, Notes ("The top level (#314). Replicate `check_visible_names`' tiers");
  - #311's `2026-12-15-lsp-diagnostics.md`, Notes, "For #313-#315";
  - #312's `2026-12-16-vscode-on-rig-lsp.md`, Notes, "For #313-#315" (the client registers what the server announces; `rig.inlayHints`' gate is the extension's middleware);
  - #313's `2026-12-17-lsp-navigation.md`, Notes, "For #314 and #315", and its Decisions 2-5.
- `docs/rig-spec.md` 10.1's **`rig lsp`** paragraph (`:5976`), which Task 7 extends.

## Global Constraints

- **Base:** `main` at `a5413765`. Every line number below was checked there.
  - Branch `issue/314-lsp-completion`, worktree `C:\dev\rig-wt\314` (WSL: `~/rig-wt/314`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-18-lsp-completion.md`.
- **Unchanged:**
  - `rig build`'s output, byte for byte; every other command.
  - What #313 answers (hover, definitions, references, highlights, symbols) and what `rig lsp` publishes.
  - The index's existing keys and their meaning: Task 1 only adds keys, which an older `rig lsp` ignores (`lsp_index.h`: "Keys the index doesn't have are ignored"). No format version: the server and its child are one executable.
  - The VS Code extension's code (`extension.js`): the client registers what the server announces, and its middleware already gates inlay hints by `rig.inlayHints` (#312's Decision 12). Only `test/check.js` and `README.md` change.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec. The README stays one line per feature; details go on `site/features.md`.
  - Comments follow the files' style: what the code does and why, edge cases included. The new header opens with what the file is for, as `lsp_navigation.h` does.
  - C-style C++, no STL, no exceptions; allocation through `base.h`'s arenas, `Array` and `Table`.
- **Release notes:** a list in the PR body under `## Added`:
  - `rig lsp` completes members after `.`, a module's names after its name, an enum's members after a bare `.` where the type is known, and the names, keywords and directives visible where you type, with each name's comment; shows a call's signature and the parameter being written; and shows the type of each `x := value` as an inlay hint (`rig.inlayHints` in VS Code) (#314).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-314` on Windows, `~/rig-scratch/cache-314` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\314`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\314\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-314"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
    While working on a task, run its own tests first: `.\bin\unit-tests.exe FILTER` runs the tests whose name or file holds FILTER, and `.\bin\run-tests.exe --only TEXT` the tests whose name holds TEXT (`--only "lsp index tests/lsp/index/completion"`, `--only "lsp session tests/lsp/session/completion"`). The full suites run at each task's end.
  - **Linux** (WSL, `~/rig-wt/314`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/314 issue/314-lsp-completion`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/314 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-314
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
    `node editors/vscode/test/check.js` runs on Windows only (the extension's packages are installed there). `RIG_VSCODE_RIG_TESTS=required` needs `npm ci` in the worktree's `editors/vscode` first.
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\314\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.in`, `.out`, `.rig` and `.json` files are LF (`.gitattributes`: `* text=auto eol=lf`).
  - The machine is short of memory: one build or one suite at a time, across both systems.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #314` and the `## Added` list.
  - Label `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `a5413765`, 2026-12-17)

The probes used `rig.exe` built at `a5413765` (release), copied with `modules/` into a scratch folder, with a copy of rig-json and of Rig's `tests/run`, on Windows. Task 1's additions were prototyped there (some 60 lines in `lsp_check.cpp`) to measure them. Nothing of it is in the repository.

1. **What the index has for completion** (`src/lsp_check.h:115-230`, `src/lsp_index.h:118-170`):
   - **Scopes:** the project files' only (read-only files are lean). Each `[start, end)`, its parent (-1 for a body's outermost scope, which sits in the top level, and for an enum's), and `names`: `[declaration, from]`, a statement's declarations visible from the statement's end, a parameter, a `for`'s named iterator and a `$T` from the scope's start (`names.h:118-145`).
   - **The top level:** each top-level declaration's `visibility` (`export`, `module`, `file`), each file's `module` and `imports`, each module's `imports`, `preload`. `lsp_check.h:127-133` says how they make `check_visible_names`' tiers (`src/checker.cpp:6158-6199`): the file's `#scope_file` names, its module's, the imported modules' `export` ones, then Preload's, a nearer tier's name hiding a farther's. An `#if` branch not taken declares its top-level names too (`visibility` set, `lsp_check.h:127-128`), inside an `"if"` unchecked range.
   - **Declarations:** `display` is `NAME: TYPE` for a global, local, parameter or field, the checked type's name (`type_name`), `NAME: ..T` for a `..T` parameter (`lsp_check.cpp:451-472`); a procedure's display is its text from its name to its body's `{`, default values included (`steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship`); an enum member's `ENUM.NAME`. `type_declaration` is the struct, union or enum the type peels to (pointers, arrays, views, resizable arrays), a generic struct instance's generic (`lsp_check.cpp:628-642`). `inferred` is a `:=` variable's type's name (`lsp_check.cpp:647-652`, `:722-725`). `members`: a struct's or union's fields (an anonymous member's in its place) or an enum's members, in order. `parameters`: the procedure's parameters' display texts.
   - **Types:** `[file, start, end, type, declaration?]` for the project files' calls and members. **Calls:** `[file, open_paren, end, procedure, arguments]`, each argument `[start, end, parameter]`, -1 past the fixed parameters; a generic's baked `$T: Type` counted (`lsp_check.h:203-216`).
   - **Type names are unqualified** (`Json_Value`, `*Test_State`, `[..]Json_Value`): a type's shape (pointer, array, view, resizable array, string) reads from its text's first characters.
2. **What it lacks** (probed on `probe/main.rig`, a struct with `using entity: Entity`, a `using s: *Ship` parameter, a `for` over `[..]Ship`, a tagged union switch):
   - **`using`:** a `using` field's display is `entity: Entity`, a `using` parameter's `s: *Ship`. Only the field's range, which starts at `using`, and the struct's display (`using entity: Entity;`) tell it.
   - **A procedure's result:** no key. `foo().` typed since the check has no type; nor has `return .`.
   - **A parameter's type declaration:** only a project procedure's parameters are declarations (with `type_declaration`); Basic's and a library's are display texts alone, so `f(x, .` can't know an enum parameter of theirs.
   - **Implicit names:** a `for`'s implicit `it` and `it_index` and a tagged case's `it` are left out with every reference to them (`lsp_check.h:107-110`, `:178-180`, `index_keeps` at `lsp_check.cpp:388-394`): `it.` has nothing. rig-json writes `it` 128 times.
3. **Body recovery leaves little where the user types.** `main :: () {\n v: Vec2;\n w := v.\n k := 1;\n print("%\n", v.x, \n}`: the parser reads `v.k` (the next line's name) as the member, then `expected ';', found ':='`; `w` is declared with no type, `k` is, and the `print(` statement is dropped. Neither `v` nor `print` is a reference there. So the index rarely has evidence at the place being typed: names resolve from the scopes, by their text.
4. **Task 1's additions, prototyped** (`using`, `result`, `result_declaration`, `parameter_types` written only when one of them is a declaration, scopes' `implicit` as `[name, type, declaration]`):
   - **rig-json's test program:** 7 `using`s, 270 results (26 with a declaration), 251 `parameter_types`, 72 scopes with implicit names. Its index 562,074 → 577,956 bytes (+2.8%); its module's 408,914 → 421,555 (+3.1%).
   - **Rig's `tests/run`,** 303 programs, untrusted: 29,287,253 → 30,127,532 bytes (+2.87%).
   - **Time:** `rig lsp-check` of rig-json's tests, 15 runs: median 40.5 ms before, 40.8 ms after, within noise.
   - **The fixture** `completion/main.rig` (Task 1) checks with no diagnostics; its `for * ships` scope (22:17-22:38) has `[["it","*Ship",Ship],["it_index","int",-1]]`, its case scope (25:9-25:40) `[["it","float32",-1]]`, `steer` `result` `*Ship` with Ship's id and `parameter_types` `[Ship, Mode, -1]`, `s` and `entity` `using`.
5. **Sizes** (Python over the indexes, an upper bound for C):
   - rig-json `tests/main.rig` sees 465 top-level names (29.7 KB of display texts). A completion list of all of them, each with detail, sort text, text edit and data `{uri, at}`, is about 200 KB of JSON; 119 KB without data. Listing them took 0.26 ms.
   - `tests/raylib/window.rig` sees 1,089 (1,067 without `__` names).
   - **Preload** exports 48 names, 24 of them starting with `__` (`__array_add`, `__malloc`, `__runtime_error`, ...), the runtime's own.
6. **The compiler's word lists,** visible in the unity build: `lexer.cpp:131-139` `KEYWORDS` (21); `types.cpp:75` `NAMED_TYPES`; `checker.cpp:5487-5489` `PREDECLARED_CONSTANTS` (`OS`), `:5496` `OPERATING_SYSTEM` (`Operating_System`), `:5511-5522` `BUILTIN_PROCEDURES` (`array_add` ...), and `size_of` and `type_info`, which the parser reads (`parser.cpp:528-529`). The `Operating_System` members are written inline at `checker.cpp:5625-5626` (`WINDOWS`, `LINUX`). There is no directive table: spec 2.7 (`docs/rig-spec.md:156-180`) lists Rig's twenty-one, and `tests/unit/test_grammar.cpp` reads the compiler's tables the same way (its header, `:13-27`).
7. **Rig's lexer** (`lexer.h:180`, `lex(Diagnostics *, s32 file, Arena *)`) takes a `Diagnostics` file's text (`diag_add_file`, `diag.h:92`) and gives every token with its `Position`. Comments nest; a string is on one line; an unterminated one is a `TOKEN_ERROR` ending before the line break; `1.` is INT DOT, `0..9` INT DOT_DOT INT, and a `*` right after `.` is read alone (`p.*.x` is `. * .`). Identifiers are ASCII.
8. **What the server has** (`src/lsp.cpp`):
   - `lsp_request_place` (`:2270-2303`), `Lsp_Lookups` (`:1604`), `lsp_lookup_map` (`:1682`), `lsp_programs_of` (`:846`), `lsp_program_answer`, `Lsp_Finder`/`lsp_find_next` (`:2364-2460`, the `#if` ordering), `lsp_text_now` (`:2462`), `lsp_comment_now` (`:2528-2537`), `Lsp_Declaration_Now`, `lsp_declaration_now`, `lsp_declaration_in` (`:2685-2730`).
   - **Edits:** `lsp_edits_unmap` (`lsp_text.h:203`) fails for a place in text typed since; `lsp_edits_unmap_end` (`:212`) for a cursor just past it too. Completion's place is almost always there.
   - **Capabilities:** `lsp_initialize` (`:3096-3227`) writes them at `:3190-3204`, `workspaceSymbolProvider` last before `workspace`. The client's are read at `:3101-3141` (`hover_markdown`, `hierarchical_symbols`, fields at `:436-437`).
   - **Requests:** `lsp_request` (`:3231-3287`). The server's own request to the client is `lsp_watch_files` (`:3289-3326`), id `"rig/watch"`; `lsp_response` (`:3665-3675`) logs an error answer and ignores any other.
   - **After a check:** `lsp_checked` (`:2122-2150`); `changed` holds when the answer was kept and the check wasn't stopped.
   - **Headers:** `lsp.h:36-41` ends "Completion and rename are to come (issues #314, #315)"; `lsp.cpp:2223` opens the questions' section.
9. **The tests' pins of `initialize`'s answer:** 37 `tests/lsp/session/*.out` files and `tests/runner.cpp`'s `LSP_INITIALIZE_RESULT` (`:6485-6492`), each holding `"workspaceSymbolProvider":true,"workspace":` once; `editors/vscode/test/check.js:6233-6256` checks the providers by name.
10. **The index tests' dump** (`tests/runner.cpp:6960-7030` declarations, `:7083-7120` scopes) writes each key it knows, in order; the 8 `.out` files whose programs have a procedure with a result, a `using` or a `for` (`calls`, `generic`, `module_mode`, `overlay`, `run_output`, `test_mode`, `trusted`, `untrusted`) change with Task 1.
11. **VS Code:** the middleware asks `rig lsp` for inlay hints only while `rig.inlayHints` is on (`editors/vscode/extension.js:909-913`, `:986-991`, `:1305-1309`), and `inlayHintsChanged` (`:1376-1393`) fires the provider's change. `editors/vscode/README.md:200` says "Today's `rig lsp` gives no hints yet".
12. **The unity build:** `src/all.cpp:87-89`, `lsp_navigation.cpp` before `lsp.cpp`; `tests/unit/unit.cpp:1261-1263` includes `test_lsp_checks.cpp`, `test_lsp_diagnostics.cpp`, `test_lsp_navigation.cpp` in one unit, so a later test file uses their helpers (`checks_begin`, `checks_write_index`, `checks_index_file`, `checks_edit`, `nav_request`, `nav_ask`, `nav_answer`).

## Decisions

1. **The index's additions** (Task 1, design section 3 "members", "calls"; Facts 2, 4). Each is written only where it holds; an older index without them reads as none.
   - `"using": true` on a field or a parameter written with `using` (`Ast_Field.is_using`, `Ast_Param.is_using`).
   - `"result"`: a procedure's first result's type name (`type_name`), when it has results and the type is known; `"result_declaration"`: that type's peeled struct, union or enum, as `type_declaration` peels.
   - `"parameter_types"`: one id for each of `parameters`, its type's peeled declaration or -1; written only when one isn't -1.
   - A scope's `"implicit"`: `[name, type, declaration]` for each implicit name it holds (a `for`'s `it`, `it_index`, a tagged case's `it`: a `Name_Declaration` the index leaves out, an `Ast_Var` with `is_iterator` or `is_case_member`), its type's name and peeled declaration or -1; written only when there are any. They are visible from the scope's start. They are no declarations: nothing links them, and rename (#315) never sees them.
   - `lsp_type_definition` keeps answering -1 for a procedure (`lsp_navigation.cpp:83-100`): the result isn't `type_declaration`.
2. **The text before the cursor** is lexed by Rig's lexer (Fact 7), never a second scanner (design's anti-goal "never a second parser"):
   - **The word:** the identifier bytes just before the cursor, `[word_start, offset)`; a `#` right before it makes it a directive's.
   - **The tokens:** `lex` over the text from its start to `word_start` (to the `#` for a directive), each token's offset from its `Position` through the text's lines (`rig_offset`'s rule), each bracket matched with its partner.
   - **Inside:** after the last token, the bytes to `word_start` are white space and comments: an unclosed `/*` (nesting counted) or a `//` with no line break after it puts the cursor in a comment; a last token that is an unterminated string (a `TOKEN_ERROR` starting with `"` that reaches the end) in a string. Either gives no completion and no signature help: `null`.
   - **Cost:** the whole file before the cursor each request. Lexing is linear; Task 4 Step 5 measures it on rig-json's largest file.
3. **What is completed** (`lsp_completion_at`), by the significant tokens before the word:
   - `.` after an identifier, `)`, `]`, `*` (of `.*`) or the keyword `context` (Settled 2): **members** of the chain before the `.` (Decision 5).
   - `.` after an INT or a FLOAT: nothing (`1.`).
   - `..` (a spread, a range): **names**.
   - any other `.`: a **bare `.`**, the expected type's members (Decision 7).
   - `#` before the word: **directives** (Decision 9).
   - none, `;`, `{`, `}`, `else` (an `if`, an `#if` or a block follows) or a scope directive (`#scope_file`, written alone with no `;`, spec 2.14) before the word: a **statement's start**, names and every keyword.
   - anything else: **names**, and the keywords that are values (`true`, `false`, `null`, `cast`, `context`).
4. **The program that answers** (design section 4; #313's Decision 2 without a hit):
   - In `lsp_programs_of`'s order, the first answer whose index lists the file and holds its text now (`lsp_lookup_map`).
   - **The place, mapped nearest** (`lsp_edits_unmap_near`, new in `lsp_text`): as `lsp_edits_unmap`, but a place inside bytes an edit inserted maps to the start of the bytes that edit replaced, and one at their end to the replaced bytes' end. So text typed since stands where it was typed, in the scopes that held that place.
   - A program whose mapped place is in an `#if` branch it didn't take (`lsp_unchecked_at`) comes after every other, as #313's `Lsp_Finder` orders them.
   - **None:** before any check has answered, or every index stale for the file. Then only what needs no index: keywords, built-in names and directives by Decision 3; a member or a bare `.` gets an empty list.
   - **Incomplete** (`isIncomplete: true`) when no program answered or the answering index's map of the file has edits: the client asks again as the user types, and the answer improves once the check of those edits lands. Incomplete too for a names list or a module's names while the word is empty or `_`: the `__` names are left out (Decision 8) and the word may still grow into `__`. `false` otherwise: the list then holds every match of the word, so the client's own filtering of what is typed next is right.
5. **A chain's type** (`lsp_chain_type`). The chain is the postfix expression before the `.`: a name (or the keyword `context`, a `LSP_STEP_NAME` step named `context`: no identifier can be, Settled 2), then `.NAME`, `[...]`, `(...)`, `.*`, in any order; anything else (a parenthesised expression, a literal) has no type and gives an empty list. A type is `Lsp_Type {text, declaration, module, names_type}`: the type's name (Fact 1), its peeled struct, union or enum, a named import's module, and whether the expression names a type rather than a value.
   - **Evidence first.** At each step, when the expression so far is untouched since the check (its range maps back with `lsp_edits_unmap` and `lsp_edits_untouched`) and the index has a `types` entry with exactly that range, that entry's type is the step's; a name with a reference at its place, that reference's declaration. This answers a generic instance's call (`make(int)[0].`), which the name alone can't.
   - **Else by name.** The first step's name is looked up among the names visible at the mapped place (Decision 6): a local, a parameter, a global, a field brought by `using`, a constant: its display's type and `type_declaration` (a `..T` parameter's type is `[]T`); an implicit name: its type; a struct, a union or an enum: the type itself, `names_type`; a module: its module; a procedure: only as a call's callee. `OS` is the built-in `Operating_System`. `context` is a value of Preload's `Context` (Settled 2): the struct named `Context` among the top-level declarations of the files whose module is the index's `preload`, its type text `Context`.
   - **Steps:**
     - `.NAME` on a module: its public declaration NAME (Decision 8); on a value of a struct or union, through one leading `*`: the member NAME, its own, then through `using` fields depth by depth (spec 5.12); on an array, a view, a resizable array or a string: `count` (`int`), `data` (`*` of the element; `*u8` for a string), a resizable array's `allocated` (`int`) and `allocator` (`Allocator`, Preload's struct); on an enum's name: a value of the enum.
     - `[...]`: the text's leading `[N]`, `[]`, `[..]` or `*` taken off; a string's `u8`.
     - `(...)`: a procedure's `result` and `result_declaration`.
     - `.*`: one leading `*` taken off.
     - A step that can't be followed (an unknown name, `**T` before a member, a generic's `T`) ends it: no type.
6. **The names visible at an offset** (`lsp_visible_names`), nearest first, each name once (a nearer one hides a farther one of the same name):
   - **Scopes:** the file's scopes holding the offset (`start <= offset < end`), innermost first, each scope's names with `from <= offset`, then its implicit names (Decision 1); a `using` parameter brings its struct's members (and those its `using` fields reach) after the scope's own names. Tier 0.
   - **The top level,** by `check_visible_names`' tiers (Fact 1): the file's `#scope_file` names and its module's (tier 1; the file's own first, which hide its module's, as the checker's separate tiers do), the imported modules' `export` ones (tier 2), Preload's (tier 3). A declaration in an `"if"` unchecked range is left out, unless the offset is in that range too.
   - **`__` names** (Fact 5) are left out of tiers 2 and 3 unless the word typed starts with `__`: they are the runtime's, never a program's to call.
   - **Built-in names** (tier 4): `NAMED_TYPES`, `BUILTIN_PROCEDURES`, `size_of`, `type_info`, `OS`, `Operating_System` (Fact 6). Keywords are tier 5.
   - A read-only file has no scopes: its places see the top level alone.
7. **The expected type before a bare `.`** (`lsp_expected_at`, design: "where the expected type is an enum"), by the tokens before the `.`:
   - `NAME : TYPE =`: the written TYPE, a name or `J.Name`, looked up as a type;
   - `=` after any other chain, `==` or `!=`: that chain's type;
   - `case`: the subject of the switch whose `{` is the innermost unclosed one, `if [#complete] SUBJECT == {`;
   - `return`: the result declaration of the procedure whose range holds the mapped place;
   - `(` or `,` inside a call (Decision 11's call): the callee's `parameter_types` at the argument, a `..T` parameter's for every argument from it on.
   - The members offered: an enum's members; a tagged union's members in a `case`, only those that hold nothing (`: void` display) after `==` or `=` (spec 3.20); anything else, or no type, an empty list.
8. **A module's names** after `J.`: the top-level declarations with `export` visibility in the files whose module is J's (`lsp_module_target`'s file's `module`), `__` ones left out as in Decision 6.
9. **Directives** (spec 2.7's twenty-one, a new table `LSP_DIRECTIVES` checked against the spec by a unit test). At a statement's or a declaration's start (Decision 3's tokens), those that begin one: `#if`, `#run`, `#load`, `#import`, `#scope_module`, `#scope_file`, `#scope_export`, `#through`; anywhere else, all twenty-one.
10. **The items** (`CompletionItem`), in order of `sortText`, then label; filtered on the server by the word typed (`lsp_matches`, an ASCII-folded subsequence: a superset of what VS Code's and Neovim's filters keep, so `isIncomplete: false` stays right). Each:
    - `label`: the name (`#load` for a directive);
    - `kind`: procedure 3 (Function), struct and union 22 (Struct), enum 13, enum member 20, field and a built-in member 5, constant 21, global, local, parameter and an implicit name 6 (Variable), module and library 9 (Module), keyword and directive 14, a built-in type 22, a built-in procedure 3, `OS` 21, `Operating_System` 13;
    - `detail`: the declaration's display; an implicit name's `it: *Ship`; a built-in member's `count: int`; a built-in procedure's or `OS`'s meaning (`predeclared_meaning`); none for a keyword, a directive or a built-in type;
    - `sortText`: a names list's tier digit then the label (`0shape`, `1Ship`, `5push_context`); a members list's `0` then the member's order, ten digits, as wide as any `s32`'s (`00000000002`), those reached through `using` `1` then their running order (`10000000000`), so the struct's order shows;
    - `textEdit`: `{"range":[word_start, cursor],"newText":LABEL}`, the range from the `#` for a directive; plain text, no snippet (Settled 1: a procedure's name alone);
    - `data`: `{"uri":U,"at":N}` for an item that is a declaration, U its file's URI (`lsp_uri_of`) and N its name's offset in that file's text now (`lsp_declaration_now`), so a resolve finds it after a newer check (Decision 12). None for the others.
    - **No commit characters:** an item is taken only as the editor's own keys take it.
    - **Answer:** `{"isIncomplete":B,"items":[...]}`; `null` in a comment or a string, or for a URI that isn't a file.
11. **Signature help** (`lsp_call_at`, `lsp_signature_parameters`):
    - **The call:** the innermost unclosed bracket before the cursor, outward: a `[` is passed; a `{` ends the search (`null`: a block or a literal); a `(` right after a chain is the call; a `(` after anything else (a keyword, an operator, a cast's `cast(T)`) is a group, passed.
    - **The active argument:** the commas at the `(`'s own depth between it and the cursor.
    - **The procedure:** when the callee and its `(` are untouched since the check (the range from the callee chain's head to the `(`, so a name retyped just before the `(` isn't) and a `calls` entry has the `(` as `open_paren`, that entry's procedure; else the callee chain's (Decision 5): a procedure, or a value whose display's type starts with `(` (a procedure value: its type is the label). Built-ins have no declaration: `null`.
    - **The label:** the procedure's display (Fact 1), default values included; a generic's own, `$T`s as written (design: "for a generic, its declaration's signature").
    - **The parameters:** the first parenthesised list after `::` (after the first `: ` for a procedure value), split at the commas of its own depth outside strings, each trimmed: `using s: *Ship`, `steps: int = 2`, `..`, `$T: Type`. A generic's `$T: Type` is one, as the index counts it.
    - **Active:** the argument's index, at most a `..T` or `..` parameter's; past the last of a procedure with neither, the index as it is (no parameter shown active).
    - **Label offsets:** `[start, end]` in the positions' units (UTF-16 or UTF-8, as agreed) when the client sets `signatureHelp.signatureInformation.parameterInformation.labelOffsetSupport`; else the parameter's text.
    - **Documentation:** the procedure's comment now (`lsp_comment_now`), Markdown or plain by `signatureHelp.signatureInformation.documentationFormat`'s first of the two, as hover reads `contentFormat`; none without a comment.
    - **Answer:** `{"signatures":[{"label":L,["documentation":D,]"parameters":[...]}],"activeSignature":0,"activeParameter":N}`; `null` outside a call, in a comment or a string, or with no procedure. Rig has no overloading (only operators, never called by name) and no named arguments (`lsp_check.h:214`): one signature.
12. **`completionItem/resolve`:** the item as given, every key in its order, then `"documentation"`: the comment of the declaration `data` names, found in the programs of its file (`lsp_programs_of`, `lsp_declaration_in`, its `Lsp_Declaration_Now` made of `data`'s file, `data`'s `at` and the item's `label` as its name); when no program knows it there, as once more typed above it in its file moves it off `data`'s `at` while the client filters the list it has, by its name alone (`lsp_declaration_alone`): the file's only declaration of that name, still there now, in each program that knows one, unless a program knows two of it or two programs' ones are at two places now. Its comment is read now (`lsp_comment_now`), Markdown or plain by `completion.completionItem.documentationFormat`. An item with no `data`, a declaration neither at its place nor known by its name alone, or one with no comment: as given. Params that aren't an object: `-32602` `completionItem/resolve's params must be a completion item`.
13. **Inlay hints** (design section 5: "`: TYPE` after the name of each `x := value` declaration in the requested range"):
    - **Which:** in every program of the file (`lsp_programs_of`) whose index holds its text now, each declaration of the file with `inferred` whose whole range is untouched since the check (`lsp_edits_untouched`) and whose name is still there; each place once, the first program's.
    - **Each:** `{"position":P,"label":": TYPE","kind":1}`, P just past the name now, kept when `range.start <= P <= range.end`; sorted by P.
    - **Answer:** the array; `null` when no program holds the file's text now. Params: `-32602` `textDocument/inlayHint's params need a textDocument with a uri and a range`.
    - **`rig.inlayHints`** stays the VS Code middleware's (Fact 11): the server always answers, so another editor gets hints when it asks.
    - **Refresh:** when the client sets `workspace.inlayHint.refreshSupport`, `lsp_checked` sends `{"jsonrpc":"2.0","id":"rig/inlayHint/N","method":"workspace/inlayHint/refresh"}` after each kept answer (`changed`), N counting from 1. A check's types reach hints shown without an edit. `lsp_response` ignores the answer, as it does `rig/watch`'s.
14. **Capabilities** (`lsp_initialize`), each after `workspaceSymbolProvider` as its task adds it:
    - `"completionProvider":{"triggerCharacters":[".","#"],"resolveProvider":true}`;
    - `"signatureHelpProvider":{"triggerCharacters":["(",","],"retriggerCharacters":[")"]}`;
    - `"inlayHintProvider":true`.

    Read from the client: `textDocument.completion.completionItem.documentationFormat`, `textDocument.signatureHelp.signatureInformation.documentationFormat` and `.parameterInformation.labelOffsetSupport`, `workspace.inlayHint.refreshSupport`.
15. **Where the code goes.**
    - **`src/lsp_completion.*` (pure).** The text before the cursor, the contexts, names and types in one index, members, parameters, the built-in lists, and every answer's JSON. Unit tests reach all of it with no server.
    - **`lsp_text.*`:** `lsp_edits_unmap_near`.
    - **`checker.cpp`:** `OPERATING_SYSTEM_MEMBERS`, the table `operating_system`'s two lines (`:5625-5626`, the enum `declare_predeclared` declares) become a loop over, which completion reads.
    - **`lsp.cpp`:** the program that answers, the request handlers, the refresh.

## Review Focus

1. **Mapping nearest** (Decision 4): a place in text typed since, at its end, after it; a replacement; several edits. A local declared just before the typed text is visible, one declared after it isn't. Pinned by `lsp_edits_unmap_near` and the `completion` session's names probe.
2. **The lexer's view** (Decision 2): a `.` on the line before the word (`a.\n sh` is `a.sh`), `1.`, `..`, `p.*.`, a nested `/* /* */`, an unterminated string, a `#` alone. Pinned by `lsp_completion_kinds` and `lsp_before_inside`.
3. **Chains and evidence** (Decision 5): evidence only from untouched ranges; by name otherwise; one pointer through `.`, none through `**`; `using` depth by depth; the built-in members. Pinned by `lsp_chain_types`, `lsp_chain_evidence`, `lsp_members_of`.
4. **Visible names** (Decision 6): tiers and hiding as `check_visible_names`; `#if` branches not taken; `__`; using parameters; implicit names. Pinned by `lsp_visible_names_*`.
5. **JSON.** Key order and shapes exactly as Decisions 10-13; UTF-16 positions by default, label offsets in the agreed units. The sessions pin them.
6. **Budget** (brief: completion within about 50 ms on rig-json). Task 4 Step 5 and Task 5 Step 4 record each request's median.

---

### Task 1: The index gains what completion reads

**Files:**
- Modify `src/lsp_check.cpp`:
  - `write_declaration` (`:670-750`): `using`, `result`, `result_declaration`, `parameter_types` (Decision 1), after `parameters`;
  - `write_names`' scopes (`:792-819`): a scope's `implicit`, after `names`, from the names `index_keeps` leaves out that are an `Ast_Var` with `is_iterator` or `is_case_member` and a known type.
- Modify `src/lsp_check.h`: the header's declarations (`:112-174`) and scopes (`:189-192`) paragraphs say the new keys.
- Modify `src/lsp_index.h`:
  - `Lsp_Index_Declaration` (`:118-132`) gains `bool is_using; String result; s32 result_declaration; Lsp_Slice<s32> parameter_types;` (`result_declaration` -1 and `parameter_types` empty when not written);
  - `struct Lsp_Index_Implicit { String name; String type; s32 declaration; };` and `Lsp_Index_Scope` (`:154-159`) gains `Lsp_Slice<Lsp_Index_Implicit> implicit;`;
  - the refusals' list in `lsp_index_read`'s comment gains `declarations[0].parameter_types must have one per parameter`, `declarations[0].parameter_types[0] names declaration 7 of 3`, `scopes[0].implicit[0] must be [name, type, declaration]`. (`result_declaration` is read with `decode_id`, as `type_declaration` is: `declarations[0].result_declaration must name one of the 3 declarations`, the list's "and so on for each field".)
- Modify `src/lsp_index.cpp`: decode and check them (`:336-378` declarations, `:427-467` scopes).
- Modify `tests/runner.cpp`'s dump, `lsp_index_names` (`:6890`, which `lsp_index_dump` calls):
  - declarations (`:6960-7030`), after `parameters`: ` using`, ` result "T"`, ` result type PLACE`, ` parameter types P,-,P` (each a declaration's place or `-`);
  - scopes (`:7083-7120`), after the names: ` implicit NAME "TYPE"[ PLACE], ...`;
  - the header's index paragraph (`:731-748`) unchanged; `lsp_index_dump`'s comment, which lists the dump's words (`:7230-7280`, its `declaration` and `scope` lines `:7244-7254`), says the new words.
- Modify the 8 index tests' `.out` files of Fact 10.
- Create `tests/lsp/index/completion.in` (`{"main": "completion/main.rig", "mode": "program", "run_compile_time_code": true, "overlays": {}}`), `completion/main.rig`, `completion.out`.
- Modify `tests/unit/test_lsp_index.cpp`.

**The fixture** `completion/main.rig`, a line each, 1-based as the dump counts:
```
1  #import "Basic";
2
3  Mode :: enum { FAST; SLOW; }
4
5  Entity :: struct { id: int; }
6
7  Ship :: struct {
8      using entity: Entity;
9      mode: Mode;
10     next: *Ship;
11 }
12
13 Shape :: union #tagged { circle: float32; empty: void; }
14
15 steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship {
16     id = steps;
17     return s.next;
18 }
19
20 main :: () {
21     ships: [..]Ship;
22     for * ships { steer(it, .FAST); }
23     shape: Shape;
24     if shape == {
25         case .circle; print("%\n", it);
26         case;
27     }
28 }
```
(line 25 holds a backslash and an `n`, as Rig writes them).

- [ ] **Step 1: Write the failing tests.**
  - `completion.out` (the runner's dump; the lines that pin this task, the others as the dump writes them, read through once):
    - `declaration completion/main.rig:8:11 entity field 8:5-8:26 "entity: Entity" type completion/main.rig:5:1 using`
    - `declaration completion/main.rig:15:1 steer procedure 15:1-18:2 export "steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship" parameters "s: *Ship", "mode: Mode", "steps: int" result "*Ship" result type completion/main.rig:7:1 parameter types completion/main.rig:7:1,completion/main.rig:3:1,-`
    - `declaration completion/main.rig:15:17 s parameter 15:11-15:25 scope 15:64 "s: *Ship" type completion/main.rig:7:1 using`
    - `declaration completion/main.rig:20:1 main procedure 20:1-28:2 export "main :: ()"` (no result, no parameters)
    - `scope completion/main.rig:22:17-22:38 parent 20:12 implicit it "*Ship" completion/main.rig:7:1, it_index "int"`
    - `scope completion/main.rig:25:9-25:40 parent 20:12 implicit it "float32"`
  - `test_lsp_index.cpp`:
    - `lsp_index_reads_completion_keys`: a declaration with `"using":true`, `"result":"*Ship"`, `"result_declaration":0`, `"parameter_types":[0,-1]` beside two `parameters`, and a scope with `"implicit":[["it","*Ship",0],["it_index","int",-1]]` read into those fields; a declaration without them: `is_using` false, `result` empty, `result_declaration` -1, `parameter_types.count` 0, a scope's `implicit.count` 0.
    - `lsp_index_refuses_completion_keys`: `"parameter_types":[0]` beside two parameters → `declarations[0].parameter_types must have one per parameter`; `"parameter_types":[7,-1]` with 3 declarations → `declarations[0].parameter_types[0] names declaration 7 of 3`; `"result_declaration":9` → `declarations[0].result_declaration must name one of the 3 declarations`; `"implicit":[["it"]]` → `scopes[0].implicit[0] must be [name, type, declaration]`.
- [ ] **Step 2: Run them to see them fail:** `.\bin\unit-tests.exe lsp_index`, `.\bin\run-tests.exe --only "lsp index tests/lsp/index/completion"`.
- [ ] **Step 3: Write it** (Decision 1). Then rewrite the 8 `.out` files of Fact 10 from the runner's output and read each diff: only ` using`, ` result ...`, ` parameter types ...` and ` implicit ...` are added.
- [ ] **Step 4: Measure** (release build, Windows): `rig lsp-check` on rig-json's test program and module, sizes and the median of 15 runs, against Fact 4's. Record them in the PR body.
- [ ] **Step 5: Both hosts' full commands.** Commit `Index using fields, results, parameter types and implicit names`, push, Linux.

---

### Task 2: The text before the cursor

**Files:**
- Create `src/lsp_completion.h`, `src/lsp_completion.cpp`; `src/all.cpp`: `#include "lsp_completion.cpp"` after `lsp_navigation.cpp` (`:88`), and the comment above (`:68-76`) names it.
- Modify `src/lsp_text.h`/`.cpp`: `lsp_edits_unmap_near`, after `lsp_edits_unmap_end` (`:212`), its comment saying Decision 4's rule.
- Modify `src/checker.cpp`: `OPERATING_SYSTEM_MEMBERS` (`{"WINDOWS", SYSTEM_WINDOWS}, {"LINUX", SYSTEM_LINUX}`) beside `OPERATING_SYSTEM` (`:5496`); `operating_system`'s `:5625-5626` loop over it.
- Create `tests/unit/test_lsp_completion.cpp`; `tests/unit/unit.cpp`: after `test_lsp_navigation.cpp` (`:1263`).

**Interfaces** (`src/lsp_completion.h`, its header saying what completion, signature help and inlay hints read and that nothing here knows the server):
- `enum Lsp_Inside { LSP_IN_CODE, LSP_IN_COMMENT, LSP_IN_STRING };`
- `struct Lsp_Token { Token_Kind kind; s64 start, end; s32 match; String text; };`: `match` the partner bracket's index for `(` `)` `[` `]` `{` `}`, -1 for none.
- `struct Lsp_Before { Lsp_Inside inside; s64 word_start; bool directive; Array<Lsp_Token> tokens; };` and `void lsp_before(Arena *a, String text, s64 offset, Lsp_Before *out);` / `lsp_before_free` (Decision 2).
- `enum Lsp_Completion_Kind { LSP_COMPLETE_NOTHING, LSP_COMPLETE_NAMES, LSP_COMPLETE_STATEMENT, LSP_COMPLETE_MEMBERS, LSP_COMPLETE_EXPECTED, LSP_COMPLETE_DIRECTIVES, LSP_COMPLETE_STARTING_DIRECTIVES };`
- `struct Lsp_Completion_At { Lsp_Completion_Kind kind; s32 dot; };` (`dot` the `.` token's index, -1) and `Lsp_Completion_At lsp_completion_at(const Lsp_Before *b);` (Decision 3).
- `enum Lsp_Step_Kind { LSP_STEP_NAME, LSP_STEP_MEMBER, LSP_STEP_INDEX, LSP_STEP_CALL, LSP_STEP_DEREF };`, `struct Lsp_Step { Lsp_Step_Kind kind; String name; s64 start, end; };` (`[start, end)` the expression up to and including the step), and `bool lsp_chain(const Lsp_Before *b, s32 last, Array<Lsp_Step> *steps);`: the postfix chain whose last token is `last`; false for none.
- `enum Lsp_Expected_Kind { LSP_EXPECT_NONE, LSP_EXPECT_WRITTEN_TYPE, LSP_EXPECT_VALUE, LSP_EXPECT_CASE, LSP_EXPECT_RETURN, LSP_EXPECT_ARGUMENT };`, `struct Lsp_Expected { Lsp_Expected_Kind kind; s32 last; s32 argument; bool in_case; };` (`last` the chain's last token) and `Lsp_Expected lsp_expected_at(const Lsp_Before *b, s32 dot);` (Decision 7).
- `struct Lsp_Call_At { s32 callee_last; s32 open; s32 argument; };` and `bool lsp_call_at(const Lsp_Before *b, Lsp_Call_At *out);` (Decision 11).
- `bool lsp_edits_unmap_near(const Lsp_Edit *edits, s64 count, s64 *offset);` (`lsp_text.h`; false only for an offset outside the text after the edits).
- `extern const char *const LSP_DIRECTIVES[21];` and `bool lsp_starts_a_statement(const char *directive);` (Decision 9).

- [ ] **Step 1: Write the failing tests** (`test_lsp_completion.cpp`; `|` marks the cursor in each text, which the test takes out):
  - `lsp_before_inside`: `x := "ab|` STRING; `x := "ab"|` CODE; `// x|` COMMENT; `/* /* */ x|` COMMENT; `/* /* */ */ x|` CODE; `"//" x|` CODE; `x //\n y|` CODE.
  - `lsp_before_word`: `    pars|` word_start 4; `x.na|me` word_start 2; `#lo|` directive, word_start 1; `x := a.|` word_start 7, the last token `.`; a BOM before `#load "x.rig";\nm|`: the tokens' offsets count the BOM's 3 bytes.
  - `lsp_before_brackets`: in `f(a[1], {b}) g(|`, `)` matches `(` at 1, `]` `[` at 3; the last `(`'s match -1.
  - `lsp_completion_kinds`:
    - `main :: () { sh|` STATEMENT; `x := 1; sh|` STATEMENT; `|` STATEMENT;
    - `x := sh|` NAMES; `for 0..n|` NAMES; `f(..v|` NAMES;
    - `x := a.b|` MEMBERS, dot the `.`; `x := a.\n    sh|` MEMBERS (the lexer's view); `p.*.|` MEMBERS; `f(x).|` MEMBERS; `a[0].|` MEMBERS; `context.|` MEMBERS (Settled 2), not EXPECTED;
    - `x := 1.|` NOTHING; `// a.|` NOTHING; `"a.|"` NOTHING;
    - `f(.|` EXPECTED; `x = .|` EXPECTED;
    - `#lo|` STARTING_DIRECTIVES; `f :: () #fo|` DIRECTIVES.
  - `lsp_chains`: `a.b[1].c(2).*.|` → NAME a, MEMBER b, INDEX, MEMBER c, CALL, DEREF, each `[start, end)` from `a`; `J.f(1).|` → NAME J, MEMBER f, CALL; `context.allocator.|` → NAME `context`, MEMBER allocator; `(a).b.|` → false; `"s".|` → false.
  - `lsp_expected_places`:
    - `c: Color = .|` WRITTEN_TYPE, chain `Color`; `c: J.Color = .|` chain `J.Color`;
    - `c = .|` VALUE `c`; `if s.mode == .|` VALUE `s.mode`; `if m != .|` VALUE `m`;
    - `if #complete m == {\n case .A;\n case .|` CASE, chain `m`;
    - `return .|` RETURN;
    - `steer(a, .|` ARGUMENT 1, callee `steer`; `f(g(x), .|` ARGUMENT 1, callee `f`; `f(.|` ARGUMENT 0;
    - `x := .|` NONE; `a + .|` NONE.
  - `lsp_calls_at`: `steer(ships[0], |` steer, 1; `steer(ships[|` steer, 0; `f(g(1, 2), |` f, 1; `(a + |` false; `f(Vec2.{1, |` false; `f("(", |` f, 1; `J.f(|` callee `J.f`, 0; `if (|` false.
  - `lsp_edits_unmap_near`: an insert of 5 at 10: 12 → 10, 15 → 10, 20 → 15, 8 → 8; a replacement of [10, 13) by 2 bytes: 11 → 10, 12 → 13, 14 → 15; two edits, an insert of 3 at 0 then of 2 at 13: 14 → 10.
  - `lsp_directives_are_the_spec_s`: reads `docs/rig-spec.md`, takes section 2.7 (from `### 2.7` to `### 2.8`), and from each bullet (`- ` lines) the leading `` `#NAME` ``s, separated by `, ` or ` and `; their set is `LSP_DIRECTIVES`', 21 of them, none twice. `lsp_starts_a_statement` is true for Decision 9's eight alone.
- [ ] **Step 2: Run them to see them fail** (`.\bin\unit-tests.exe lsp_completion`, `.\bin\unit-tests.exe lsp_edits_unmap_near`: they don't compile).
- [ ] **Step 3: Write it** (Decisions 2, 3, 7's places, 9, 11's call).
- [ ] **Step 4: Both hosts' full commands.** Commit `Read what is typed before the cursor, for rig lsp's completion`, push, Linux.

---

### Task 3: Names and types in one index

**Files:**
- Modify `src/lsp_completion.h`, `src/lsp_completion.cpp`.
- Modify `tests/unit/test_lsp_completion.cpp`.

**Interfaces** (`src/lsp_completion.h`):
- `enum Lsp_Tier { LSP_TIER_SCOPE, LSP_TIER_TOP, LSP_TIER_IMPORTED, LSP_TIER_PRELOAD, LSP_TIER_BUILT_IN, LSP_TIER_KEYWORD };`
- `enum Lsp_Name_Kind { LSP_NAME_DECLARATION, LSP_NAME_IMPLICIT, LSP_NAME_BUILT_IN_TYPE, LSP_NAME_BUILT_IN_PROCEDURE, LSP_NAME_OS, LSP_NAME_OPERATING_SYSTEM };`
- `struct Lsp_Name { String name; Lsp_Name_Kind kind; s32 declaration; Lsp_Tier tier; String type; s32 type_declaration; };`: `declaration` for a declaration (a field a `using` parameter brings included), `type`/`type_declaration` an implicit name's.
- `void lsp_visible_names(Arena *a, const Lsp_Index *x, s32 file, s64 offset, bool with_double_underscore, Array<Lsp_Name> *out);` (Decision 6), nearest first, each name once; `const Lsp_Name *lsp_find_name(Array<Lsp_Name> names, String name);`.
- `struct Lsp_Type { String text; s32 declaration; s32 module; bool names_type; };`; `bool lsp_declaration_type(const Lsp_Index *x, s32 declaration, Lsp_Type *out);`.
- `bool lsp_chain_type(const Lsp_Index *x, s32 file, Array<Lsp_Name> names, String text, const Lsp_Edit *edits, s64 count, Array<Lsp_Step> steps, Lsp_Type *out);` (Decision 5; `text` the text now, `edits` the file's since the check).
- `s32 lsp_chain_callee(const Lsp_Index *x, s32 file, Array<Lsp_Name> names, String text, const Lsp_Edit *edits, s64 count, Array<Lsp_Step> steps);`: the declaration a callee chain (the chain before a call's `(`, its last step a NAME or a MEMBER) names, the steps before its last followed as `lsp_chain_type` follows them: a procedure, or a value whose display's type starts with `(` (a procedure value); -1 for anything else. The callee a bare `.`'s argument place (Decision 7) and signature help (Decision 11) read when no `calls` entry answers.
- `struct Lsp_Member { String name; s32 declaration; String detail; s32 order; bool through_using; };` and `void lsp_members(Arena *a, const Lsp_Index *x, Lsp_Type type, Lsp_Expected_Kind expected, Array<Lsp_Member> *out);`: a value's or a type's members (Decisions 5, 7, 8), `expected` telling a `case` from `==` for a tagged union.
- `s32 lsp_parameter_type(const Lsp_Index *x, s32 procedure, s32 argument);` (Decision 7).
- `s32 lsp_procedure_at(const Lsp_Index *x, s32 file, s64 offset);`: the top-level procedure whose range holds `offset`, -1 (for `return .`).

- [ ] **Step 1: Write the failing tests.** The index is a JSON text in the test, read with `lsp_index_read`, as `test_lsp_navigation.cpp`'s `NAV_INDEX` is: Task 1's fixture's declarations, scopes (with `implicit`) and the files' modules, file 0 `main.rig` (module 0, imports `[2]`), file 1 Preload's `module.rig` (module 1), file 2 a module `shapes`' `module.rig` (module 2) with an `export` struct `Circle`, a `module` struct `Hidden` and an `export` `__internal`; `preload` 1, Preload declaring `Allocator`, `Context` (a struct whose fields are `allocator: Allocator`, `temporary_storage: *Temporary_Storage` and `allocation_location: Source_Code_Location`, as Preload's) and `__malloc`.
  - `lsp_visible_names_scopes`:
    - at the offset of `main`'s `for` line, before `for`: `ships` (from its `;`), no `shape` (declared below), `main`, `steer`, `Ship` ...;
    - inside the `for` body: `it` (implicit, `*Ship`, Ship) and `it_index` first, then `ships`;
    - inside `steer`'s body: `s`, `mode`, `steps`, then `entity`, `next` and `id` (brought by `using s`; Ship's field `mode` is hidden by the parameter, spec 3.21), tier 0;
    - a local `Mode` declared in a body hides the top-level `Mode`: one `Mode`, the local.
  - `lsp_visible_names_top_level`: from `main.rig`'s top level: tier 1 its own names; tier 2 `Circle`, not `Hidden` (module visibility), not `__internal`; tier 3 `Allocator`, not `__malloc`; tier 4 `int`, `array_add`, `size_of`, `OS`, `Operating_System`. With `with_double_underscore`, `__internal` and `__malloc` too. A file name declared in tier 1 and tier 3 comes once, tier 1's.
  - `lsp_visible_names_untaken_branch`: a top-level `f` inside an `"if"` unchecked range is left out at an offset outside it, and listed at one inside it.
  - `lsp_declaration_types`: `ships` → `{"[..]Ship", Ship}`; `s` → `{"*Ship", Ship}`; a parameter `rest: ..int` → `{"[]int", -1}`; `Mode` → `names_type`; a module declaration → its module.
  - `lsp_chain_types` (by name, no edits needed but the text's): `ships[0]` → `Ship`; `ships[0].next` → `*Ship`; `steer(x)` → `*Ship`; `it` in the `for` body → `*Ship`; `ships.count` → `int`; `ships.data` → `*Ship`; `s.id` (through `using entity`) → `int`; `OS` → `Operating_System`, `names_type` false; `context` → `{"Context", Preload's Context}`, `names_type` false; `context.allocator` → `{"Allocator", Allocator}`; `unknown.x` → false.
  - `lsp_chain_evidence`: a `types` entry `[file, 10, 20, "Box(int)"]` (no declaration: the index leaves it out, and `lsp_index_read` refuses a fifth item of -1) on text `make(int)` at 10 answers that chain with no edits; with an edit inside [10, 20) it doesn't, and the chain is resolved by name (`make`, a generic with no `result`: false).
  - `lsp_members_of`:
    - `Ship` value → `entity` (order 0), `mode` (1), `next` (2), then `id` (`through_using`); `*Ship` → the same; `**Ship` → none;
    - `[..]Ship` → `count: int`, `data: *Ship`, `allocated: int`, `allocator: Allocator`; `[3]int` and `string` → `count`, `data`;
    - `Mode` (names a type) → `FAST`, `SLOW`; a `Mode` value with `expected` NONE (a `.` after it) → none, with `expected` VALUE (a bare `.`'s) → `FAST`, `SLOW`;
    - `Shape` names a type → `empty` alone; a `Shape` value in a `case` → `circle`, `empty`; after `==` → `empty`;
    - `Operating_System` → `WINDOWS`, `LINUX`;
    - the module `shapes` → `Circle`.
  - `lsp_chain_callees`: `steer` → `steer`; `ships[0].next` → -1 (a field, no procedure); `unknown` → -1.
  - `lsp_parameter_types`: `steer`'s argument 1 → `Mode`; 2 → -1; 7 → -1; a `sum :: (first: int, rest: ..Mode)` argument 4 → `Mode`.
  - `lsp_procedures_at`: an offset in `steer`'s body → `steer`; on a blank line between declarations → -1.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 5-8).
- [ ] **Step 4: Both hosts' full commands.** Commit `Find the names and types an index knows at a place, for completion`, push, Linux.

---

### Task 4: Completion and resolve

**Files:**
- Modify `src/lsp_completion.h`/`.cpp`: the items and their JSON.
- Modify `src/lsp.cpp`:
  - `Lsp_Server` (`:359-445`) gains `bool completion_markdown;`, read in `lsp_initialize` (`:3101-3141`); the capability (Decision 14) after `workspaceSymbolProvider` (`:3203-3204`);
  - `lsp_request` (`:3231-3287`): `textDocument/completion`, `completionItem/resolve`;
  - `static bool lsp_completion_answer(...)` (Decision 4), `static void lsp_completion(...)`, `static void lsp_completion_resolve(...)`;
  - the header's questions paragraph (`:98-150`) and the section at `:2223` say how completion finds its place.
- Modify `src/lsp.h` (`:36-41`): completion is answered.
- Modify every `.out` holding `initialize`'s answer and `tests/runner.cpp`'s `LSP_INITIALIZE_RESULT` (Fact 9): the `.out` files in one pass (`sed -i` over `git grep -l '"workspaceSymbolProvider":true,' -- 'tests/lsp/session/*.out'`; a `git grep` over the whole tree also lists the plans, which stay as they are), the runner's macro by hand (its quotes are escaped, `\"`): `"workspaceSymbolProvider":true,` becomes `"workspaceSymbolProvider":true,"completionProvider":{"triggerCharacters":[".","#"],"resolveProvider":true},`.
- Create `tests/lsp/session/completion/main.rig` and the sessions below.
- Modify `tests/unit/test_lsp_completion.cpp`.

**Interfaces:**
- `struct Lsp_Completion_Item { String label; s32 kind; String detail; String sort; Lsp_Position from, to; String uri; s64 at; };` (`uri` empty for an item with no data).
- `void lsp_write_completion_list(Json_Writer *w, bool incomplete, Array<Lsp_Completion_Item> items);` (Decision 10's shape and key order: `label`, `kind`, `detail`, `sortText`, `textEdit`, `data`).
- `s32 lsp_completion_kind(Lsp_Declaration_Kind kind);` (Decision 10).
- `void lsp_sort_items(Array<Lsp_Completion_Item> *items);` (by `sort`, then label, bytes).
- `lsp.cpp`, static: `struct Lsp_Completion_Place { const Program_Answer *answer; s32 file; Lsp_File_Map map; s64 offset; };` (the map copied, `offset` mapped nearest) and `static bool lsp_completion_answer(Lsp_Server *, Lsp_Lookups *, const Lsp_Place *, Lsp_Completion_Place *);`.

**The session fixture** `tests/lsp/session/completion/main.rig`, 0-based lines as the protocol counts them:
```
0  // How fast a ship goes.
1  Mode :: enum { FAST; SLOW; }
2
3  Entity :: struct { id: int; }
4
5  // A ship of a fleet.
6  Ship :: struct {
7      using entity: Entity;
8      mode: Mode;
9      // The next in its fleet.
10     next: *Ship;
11 }
12
13 Shape :: union #tagged { circle: float32; empty: void; }
14
15 // Moves s, steps times.
16 steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship {
17     id = steps;
18     return s.next;
19 }
20
21 main :: () {
22     ships: [..]Ship;
23     for * ships { steer(it, .FAST); }
24     shape: Shape;
25     count := ships.count;
26     if shape == {
27         case .circle;
28         case;
29     }
30 }
```
It imports nothing, so Preload's are the only names not its own. Probed: no diagnostics; the names' offsets: `FAST` 40, `SLOW` 46, `id` 74, `Ship` 108, `entity` 135, `mode` (field) 155, `next` 201, `Shape` 217, `circle` 242, `empty` 259, `steer` 300, `ships` 420, `shape` 479, `count` 497; `steer`'s parameter spans in its display `[10,24]`, `[26,36]`, `[38,52]`; `count`'s name ends at (25,9).

**Notation:** #313's `Q`, `A`, `R`, `I`, `N`, `W`, `S`, `SR`, `X`, `R16` (now with this task's capability), and:
- `C(N, FILE, L, C)` is `Q`'s message with method `textDocument/completion`;
- `E(V, L1:C1-L2:C2, TEXT)` is a `didChange` of `completion/main.rig` to version V replacing that range by TEXT;
- `IT(LABEL, KIND, DETAIL, SORT, L1:C1-L2:C2, AT)` is `{"label":LABEL,"kind":KIND,"detail":DETAIL,"sortText":SORT,"textEdit":{"range":R(...),"newText":LABEL},"data":{"uri":"@SESSIONS@/completion/main.rig","at":AT}}`, and `KW(LABEL, SORT, RANGE)` the same with kind 14, no detail, no data;
- `L(B, ITEMS)` is `{"isIncomplete":B,"items":[ITEMS]}`;
- `DOC` is `{"textDocument":{"completion":{"completionItem":{"documentationFormat":["markdown","plaintext"]}}}}`.

- [ ] **Step 1: Write the failing tests.**
  - **Session `completion`**, `I(completion, DOC, {"check":"onSave"})`, `N`, `W(2)` → `R16`, `A(2, null)`; didOpen `completion/main.rig` v1 with the disk's text. Each probe is typed, asked, then taken out again, so each is alone:
    - `C(3, 23, 29)` (just past `.FAST`'s `.`, text untouched: the call's evidence) → `A(3, L(false, IT(FAST, 20, "Mode.FAST", "00000000000", 23:29-23:29, 40), IT(SLOW, 20, "Mode.SLOW", "00000000001", 23:29-23:29, 46)))`;
    - `E(2, 24:17-24:17, "\n    ships[0].")`; `C(4, 25, 13)` → `L(true, IT(entity, 5, "entity: Entity", "00000000000", 25:13-25:13, 135), IT(mode, 5, "mode: Mode", "00000000001", ..., 155), IT(next, 5, "next: *Ship", "00000000002", ..., 201), IT(id, 5, "id: int", "10000000000", ..., 74))`;
    - `E(3, 25:13-25:13, "next.")`; `C(5, 25, 18)` → the same four, ranges 25:18-25:18 (through the pointer);
    - `E(4, 24:17-25:18, "")`; `E(5, 24:17-24:17, "\n    steer(ships[0], .")`; `C(6, 25, 21)` → `L(true, FAST and SLOW as in 3, ranges 25:21-25:21)` (by `steer`'s name; its `parameter_types`);
    - `E(6, 24:17-25:21, "")`; `E(7, 24:17-24:17, "\n    sh")`; `C(7, 25, 6)` → `L(true, IT(shape, 6, "shape: Shape", "0shape", 25:4-25:6, 479), IT(ships, 6, "ships: [..]Ship", "0ships", ..., 420), IT(Shape, 22, "Shape :: union #tagged { circle: float32; empty: void; }", "1Shape", ..., 217), IT(Ship, 22, "Ship :: struct { using entity: Entity; mode: Mode; next: *Ship; }", "1Ship", ..., 108), KW(push_context, "5push_context", 25:4-25:6))`: `count`, declared below, isn't there;
    - `E(8, 24:17-25:6, "")`; `E(9, 27:21-27:21, "\n        case .")`; `C(8, 28, 14)` → `L(true, IT(circle, 5, "circle: float32", "00000000000", 28:14-28:14, 242), IT(empty, 5, "empty: void", "00000000001", ..., 259))`;
    - `E(10, 27:21-28:14, "")`; `E(11, 24:17-24:17, "\n    context.")`; `C(9, 25, 12)` → `L(true, ...)` with Preload's `Context`'s three fields (Settled 2), each `{"label":NAME,"kind":5,"detail":DISPLAY,"sortText":S,"textEdit":{"range":R(25:12-25:12),"newText":NAME},"data":{"uri":"@MODULES@/Preload/module.rig","at":N}}`: `allocator`, `"allocator: Allocator"`, `"00000000000"`; `temporary_storage`, `"temporary_storage: *Temporary_Storage"`, `"00000000001"`; `allocation_location`, `"allocation_location: Source_Code_Location"`, `"00000000002"`; N their names' offsets in Preload's `module.rig` (14007, 14029 and 14068 at `a5413765`; read them again from the file);
    - `E(12, 24:17-25:12, "")`; `E(13, 0:0-0:0, "#lo\n")`; `C(10, 0, 3)` → `L(true, KW(#load, "5#load", 0:0-0:3))` (`#caller_location` matches `lo` too, but starts nothing);
    - `C(11, 1, 5)`, inside `// How fast a ship goes.`, now line 1 → `A(11, null)`.
  - **Session `completion_resolve`**, `I(completion, DOC, {"check":"onSave"})`, didOpen v1, `E(2, 24:17-24:17, "\n    ships[0].")`, `C(3, 25, 13)` → as `completion`'s `C(4)`; then `completionItem/resolve` with:
    - `next`'s item as answered → it with `,"documentation":{"kind":"markdown","value":"The next in its fleet."}` after `data`;
    - `mode`'s → as given (no comment);
    - `{"label":"push_context","kind":14}` → as given.
  - **Unit tests** (`test_lsp_completion.cpp`, the stand-in `index DIR`):
    - `lsp_completion_items_written`: two items, one with data → the exact JSON of Decision 10, keys in order; `lsp_sort_items` puts `0shape` before `1Shape` before `1Ship`.
    - `lsp_completion_before_any_answer`: the stand-in `sleep 2000`; `C` at `sh|` in a body right after `initialized` → `isIncomplete` true, the keywords and built-ins matching `sh` (`push_context`), nothing else, before the check ends.
    - `lsp_completion_first_program_that_holds`: two programs `a.rig` and `b.rig` load `w.rig`; `a.json`'s hash for it stale, `b.json`'s right with a local `zebra` in `w.rig`'s procedure: `zeb|` there lists `zebra`.
    - `lsp_completion_untaken_branch_last`: `a.json` has the place in an `"if"` unchecked range, `b.json` not: `b`'s scopes answer.
    - `lsp_completion_module`: `main.json` with `J :: #import "shapes"` (a module declaration whose string targets file 2) and file 2's `export` `Circle` and `module` `Hidden`: `J.|` → `Circle` alone, `isIncomplete` true though the index read the text as it is (the word may still grow into `__`).
    - `lsp_completion_context` (Settled 2): an index whose Preload declares `Context` with its three fields: `context.|` in a body → `allocator`, `temporary_storage`, `allocation_location`, in that order, `isIncomplete` false; `context.allocator.|` → `Allocator`'s fields.
    - `lsp_completion_in_a_string`: `print("a.|` → `null`.
    - `lsp_completion_resolve_after_a_check`: an item's `data` from one index; a newer index (the stand-in answering again after an edit above the declaration, `index DIR 300`) has it moved: resolve finds it by its place now and gives its comment.
    - `lsp_completion_resolve_moved`: an item whose declaration a line typed above has moved off its `at` resolves by its name alone; with its name typed on, or two of its name in the file, as given.
    - `lsp_completion_resolve_in_two_programs`: a program that knows the item at its place answers before one that knows another of its name alone; by name alone, a program with two of the name, or two programs whose ones are at two places, as given, and a stale program's say nothing.
    - `lsp_completion_resolve_params`: params `5` → `{"code":-32602,"message":"completionItem/resolve's params must be a completion item"}`; a completion with no position → `textDocument/completion's params need a textDocument with a uri and a position`.
    - `lsp_completion_plaintext`: without `DOC`, resolve's documentation is `{"kind":"plaintext","value":...}`.
- [ ] **Step 2: Run them to see them fail** (`.\bin\unit-tests.exe lsp_completion`, `.\bin\run-tests.exe --only "tests/lsp/session/completion"`).
- [ ] **Step 3: Write it** (Decisions 4-6, 8-10, 12, 14).
- [ ] **Step 4: Both hosts' quick suites:** `bin/unit-tests lsp` and `bin/run-tests --only lsp`.
- [ ] **Step 5: Measure** (Review Focus 6), release build, Windows. A short script (Python, outside the repository) drives `rig lsp` over its stdin as #313's Task 3 Step 4 did: initialize with a folder, initialized, `rig/idle`, didOpen, then each request 20 times, timing request to answer:
  - **rig-json** (a copy): in `tests/main.rig`'s first procedure, a names completion with an empty word after typing a new line (all of Fact 5's 465 names), one with `pa`, and `v.` on a `Json_Value` local; resolve of one item; and the same three in `src/tests.rig`, its largest file (38.9 KB; `src/parse.rig` is 22.5 KB), for the lexing's cost. Each under 50 ms.
  - **`tests/raylib/window.rig`** (a copy of Rig's repository): an empty-word completion (Fact 5's 1,067 names). Record its size and time; over 50 ms, say so in the PR body.
  - Record the medians and the answers' sizes in the PR body.
- [ ] **Step 6: Both hosts' full commands.** Commit `Complete names, members and directives in rig lsp`, push, Linux.

---

### Task 5: Signature help

**Files:**
- Modify `src/lsp_completion.h`/`.cpp`: the parameters and the JSON.
- Modify `src/lsp.cpp`: `Lsp_Server` gains `bool signature_markdown; bool label_offsets;`, read in `lsp_initialize`; the capability after `completionProvider`; `textDocument/signatureHelp`, `static void lsp_signature_help(...)`.
- Modify every `.out` with `initialize`'s answer and `LSP_INITIALIZE_RESULT`, as Task 4 does (the `.out` files by `sed -i` over `tests/lsp/session/*.out`, the macro by hand): `"resolveProvider":true},` becomes `"resolveProvider":true},"signatureHelpProvider":{"triggerCharacters":["(",","],"retriggerCharacters":[")"]},`.
- Create the sessions below; modify `tests/unit/test_lsp_completion.cpp`.

**Interfaces:**
- `struct Lsp_Span { s64 start, end; };` and `void lsp_signature_parameters(String label, Array<Lsp_Span> *out);` (Decision 11, bytes into `label`).
- `s32 lsp_active_parameter(String label, Array<Lsp_Span> spans, s32 argument);`.
- `void lsp_write_signature_help(Json_Writer *w, String label, String documentation, bool markdown, Array<Lsp_Span> spans, bool offsets, Lsp_Encoding e, s32 active);`: offsets converted from bytes to `e`'s units of `label`.

- [ ] **Step 1: Write the failing tests.**
  - **Session `signature_help`**, `I(completion, {"textDocument":{"signatureHelp":{"signatureInformation":{"documentationFormat":["markdown","plaintext"],"parameterInformation":{"labelOffsetSupport":true}}}}}, {"check":"onSave"})`, didOpen v1. `SH(N, L, C)` is `Q`'s message with method `textDocument/signatureHelp`; `SIG(ACTIVE)` is `{"signatures":[{"label":"steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship","documentation":{"kind":"markdown","value":"Moves s, steps times."},"parameters":[{"label":[10,24]},{"label":[26,36]},{"label":[38,52]}]}],"activeSignature":0,"activeParameter":ACTIVE}`:
    - `SH(3, 23, 28)` (in `steer(it, .FAST)`, untouched: the `calls` entry) → `A(3, SIG(1))`;
    - `E(2, 24:17-24:17, "\n    steer(ships[0], ")`; `SH(4, 25, 20)` → `SIG(1)`; `SH(5, 25, 10)` (just past `(`) → `SIG(0)`; `SH(6, 25, 16)` (in `ships[`) → `SIG(0)`;
    - `SH(7, 23, 4)` (before `for`) → `null`; `SH(8, 0, 5)` (in the comment) → `null`.
  - **Session `signature_help_plain`**, `I(completion, {}, {"check":"onSave"})`: `SH(3, 23, 28)` → the same signature with `"documentation":{"kind":"plaintext","value":"Moves s, steps times."}` and `"parameters":[{"label":"using s: *Ship"},{"label":"mode: Mode"},{"label":"steps: int = 2"}]`, `activeParameter` 1.
  - **Unit tests:**
    - `lsp_signature_parameters_split`:
      - Fact 1's `steer` → the three spans above;
      - `printf :: (format: *u8, ..) -> s32 #foreign libc` → `format: *u8`, `..`;
      - `apply :: (f: (int) -> int, n: int) -> int` → `f: (int) -> int`, `n: int`;
      - `log :: (s: string = "a, (b", n: int)` → `s: string = "a, (b"`, `n: int`;
      - `make :: ($T: Type, n: int) -> int` → `$T: Type`, `n: int`;
      - `op: (int, int) -> int` (a field) → `int`, `int`;
      - `main :: ()` → none.
    - `lsp_active_parameters`: `sum :: (first: int, rest: ..int)` argument 5 → 1; `steer` argument 3 → 3; `printf` argument 4 → 1.
    - `lsp_signature_help_typed_since`: `onSave`, a call of `greet` typed on a new line → answered by `greet`'s name.
    - `lsp_signature_help_module`: `J.f(` with the stand-in's `J` module declaration and `f` exported from file 2 → `f`'s display.
    - `lsp_signature_help_encodings`: `f :: (s: string = "é", n: int)` (é two bytes, one UTF-16 unit): its parameters' labels are `[6,21]` and `[23,29]` in UTF-16, `[6,22]` and `[24,30]` with `utf-8` agreed.
    - `lsp_signature_help_value`: a field `op: (int) -> int` called as `s.op(` → label `op: (int) -> int`, one parameter `int`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 11, 14).
- [ ] **Step 4: Measure** as Task 4 Step 5: signature help inside a call in rig-json's `src/tests.rig` (its largest file), under 10 ms.
- [ ] **Step 5: Both hosts' full commands.** Commit `Show a call's signature and active parameter in rig lsp`, push, Linux.

---

### Task 6: Inlay hints

**Files:**
- Modify `src/lsp_completion.h`/`.cpp`: `struct Lsp_Inlay_Hint { Lsp_Position at; String type; };`, `void lsp_write_inlay_hints(Json_Writer *w, Array<Lsp_Inlay_Hint> hints);`.
- Modify `src/lsp.cpp`:
  - `Lsp_Server` gains `bool inlay_refresh; s64 inlay_refreshes;`, read in `lsp_initialize`; the capability after `signatureHelpProvider`;
  - `static bool lsp_request_range(...)`, as `lsp_request_place` for a `range` (`textDocument/inlayHint's params need a textDocument with a uri and a range`);
  - `textDocument/inlayHint`, `static void lsp_inlay_hints(...)`;
  - `lsp_checked` (`:2122-2150`): the refresh (Decision 13) after `lsp_publish_files`, when `changed`;
  - the comments that say the server's own requests name `workspace/inlayHint/refresh`: `lsp_checked`'s (`:2118-2121`) and `lsp_response`'s (`:3661-3664`, "registerCapability's answer changes nothing"). The header has no paragraph on them.
- Modify every `.out` with `initialize`'s answer and `LSP_INITIALIZE_RESULT`, as Task 4 does: `"retriggerCharacters":[")"]},` becomes `"retriggerCharacters":[")"]},"inlayHintProvider":true,`. Then `R16` is exactly:
  ```
  {"jsonrpc":"2.0","id":1,"result":{"capabilities":{"positionEncoding":"utf-16","textDocumentSync":{"openClose":true,"change":2,"save":{"includeText":false}},"hoverProvider":true,"definitionProvider":true,"typeDefinitionProvider":true,"referencesProvider":true,"documentHighlightProvider":true,"documentSymbolProvider":true,"workspaceSymbolProvider":true,"completionProvider":{"triggerCharacters":[".","#"],"resolveProvider":true},"signatureHelpProvider":{"triggerCharacters":["(",","],"retriggerCharacters":[")"]},"inlayHintProvider":true,"workspace":{"workspaceFolders":{"supported":true,"changeNotifications":true}}},"serverInfo":{"name":"rig lsp","version":"@VERSION@"}}}
  ```
- Create the sessions below; modify `tests/unit/test_lsp_completion.cpp`.

- [ ] **Step 1: Write the failing tests.** `IH(N, L1:C1-L2:C2)` is `{"jsonrpc":"2.0","id":N,"method":"textDocument/inlayHint","params":{"textDocument":{"uri":"@SESSIONS@/completion/main.rig"},"range":R(...)}}`; `H(L, C)` is `{"position":{"line":L,"character":C},"label":": int","kind":1}`.
  - **Session `inlay_hints`**, `I(completion)`, `N`, `W(2)`: `IH(3, 0:0-31:0)` → `A(3, [H(25, 9)])`; `IH(4, 0:0-20:0)` → `A(4, [])`; `IH(5, 25:9-25:9)` → `[H(25, 9)]` (the ends count).
  - **Session `inlay_hints_edits`**, `I(completion, {}, {"check":"onSave"})`, didOpen v1: `E(2, 0:0-0:0, "\n")`; `IH(3, 0:0-32:0)` → `[H(26, 9)]`; `E(3, 26:24-26:24, " + 1")` (in `count`'s value) → `IH(4, 0:0-32:0)` → `[]`.
  - **Session `inlay_hints_refresh`**, `I(completion, {"workspace":{"inlayHint":{"refreshSupport":true}}})`, `N`, `W(2)` → `R16`, then `{"jsonrpc":"2.0","id":"rig/inlayHint/1","method":"workspace/inlayHint/refresh"}`, then `A(2, null)`; the client answers `{"jsonrpc":"2.0","id":"rig/inlayHint/1","result":null}`; `S`, `X`.
  - **Unit tests:**
    - `lsp_inlay_hints_written`: two hints → the exact JSON.
    - `lsp_inlay_hints_every_program`: `a.json` and `b.json` both hold `w.rig`; a `:=` local in an `#if` branch only `b` took (its `inferred` in `b.json` alone) and one both have: two hints, each once.
    - `lsp_inlay_hints_stale`: the only program's hash for the file stale → `null`.
    - `lsp_inlay_hints_name_typed_on`: `count` made `countx` → no hint.
    - `lsp_inlay_hints_refresh_per_answer`: with `refreshSupport`, two checks kept → `rig/inlayHint/1` and `rig/inlayHint/2`; a stopped check → none; without it → none.
    - `lsp_inlay_hints_params`: no `range` → the `-32602` message.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 13-14).
- [ ] **Step 4: Both hosts' full commands.** Commit `Show the types of := declarations as inlay hints in rig lsp`, push, Linux.

---

### Task 7: The spec, the docs and the VS Code check

**Files:**
- Modify `docs/rig-spec.md` 10.1, `rig lsp`'s paragraph (`:5976`).
- Modify `README.md:177`, `site/features.md:101`, `site/install.md:238`, `editors/vscode/README.md:9`: "hover, definitions, references and outline" gains "completion, signature help and inlay hints" (each line's own phrasing).
- Modify `editors/vscode/README.md:200`: "Today's `rig lsp` gives no hints yet: the setting is there for the one that will." becomes "Other editors get the hints whenever they ask `rig lsp` for them." Its check list (`:209`) gains "completion with its resolve, signature help and inlay hints" among what `rig lsp` announces.
- Modify `editors/vscode/test/check.js` (`:6233-6256`, and its comment, `:6228-6232`).

- [ ] **Step 1: The VS Code check** (Windows; skipped without a built rig, as its neighbours): renamed `rig lsp, started as the extension starts it, offers hover, definitions, references, symbols, completion, signature help and inlay hints`. Beside the seven `true` providers: `capabilities.completionProvider` deep-equals `{triggerCharacters: ['.', '#'], resolveProvider: true}`, `signatureHelpProvider` `{triggerCharacters: ['(', ','], retriggerCharacters: [')']}`, `inlayHintProvider` `true`. The setting and the middleware are #312's checks (`:2857`, `:4927`, `:5976`), unchanged.
- [ ] **Step 2: The spec.** In `:5976`, after "... their top-level declarations, fields and enum members, and the uses of these, are." (the sentences after the workspace's symbols, from "A name in a generic's body ...", qualify what the questions about the code know, and stay with them), before "After `shutdown` and then `exit` ...", add:
  > Completion lists, after a `.`, the members of the value before it: a struct's or a union's fields, an anonymous member's and those its `using` fields reach included, through one pointer; an array's, a view's, a resizable array's and a string's `count` and `data`, and a resizable array's `allocated` and `allocator`; after an enum's name its members, after a tagged union's name its members that hold nothing, and after a named import's name its module's public names. After a `.` with nothing before it, it lists the members of the enum the value must be, where that is known: a declaration's written type, the other side of an assignment, `==` or `!=`, a switch's subject in a `case` (a tagged union's members there), a call's argument, a `return`. Elsewhere it lists the names visible at the place, nearest first: the locals declared above it, the parameters, a loop's or a case's `it`, the fields a `using` parameter brings, the file's and its module's top-level names, the public names of the modules it imports and Preload's (those starting with `__` only when the word typed does), the built-in types and procedures, `OS`, and, where a statement or a declaration can start, the keywords; after `#`, the directives, only those that start one where one starts. Each name shows its declaration, and its comment once picked. It reads the text as it is now, and the names a check hasn't seen yet are known after the next one. Signature help, inside a call's parentheses, shows the procedure's declaration, as written, with the parameter the argument at the place fills marked, by the commas before it (a `..` parameter for every argument from it on), and the procedure's comment. Inlay hints show the type of each `x := value` declaration after its name, `: int`, where the declaration is as the last check read it; after each check it asks the editor, when it can be asked, to show them again.
- [ ] **Step 3: Both hosts' full commands.** Commit `Describe rig lsp's completion and hints in the spec and docs`, push, Linux.
- [ ] **Step 4: By hand,** on both systems, with a release build. Open a copy of the rig-json checkout as the workspace (`C:\dev\rig-json` is read-only), in VS Code on Windows (`rig.inlayHints` on, a scratch `--user-data-dir` and `--extensions-dir`) and with Task 4 Step 5's script on Linux. In `tests/parse.rig`'s first test (rig-json's tests import json unnamed, `#import "json";`, and its procedures are `json_*`):
  - type `t.` on a `*Test_State` (members); `J :: #import "json";` at the file's top level, then, once a check has seen it, `J.` in the test (the module's names); a new `x := json_parse(` (signature help, then its argument); `.` after `==` on a `Json_Value` (a tagged union: its members that hold nothing, `none`);
  - type a word fast and check the list keeps up (`isIncomplete`), then pause and check a new local appears once the check lands;
  - check the hints on `:=` declarations, gone with `rig.inlayHints` off.

  Record what was done in the PR body.

## Notes

- **For #315 (rename).** Task 1's `using` flag and implicit names don't change what rename reads: implicit names are no declarations and nothing links them. `lsp_edits_unmap_near` is completion's alone: rename must refuse a place in text typed since, as `lsp_edits_unmap` does.
- **For #316 (other editors).** The server always answers inlay hints; an editor's own setting decides whether it asks. Neovim's `vim.lsp.inlay_hint.enable()` is the one to name.
- **Not done, and why.**
  - **Struct literals' field names** after `T.{` or a literal's `,`: the design doesn't ask it; the literal's type is Decision 5's chain before `.{`, and its fields Decision 5's members, when it is wanted.
  - **`#import "` strings:** the module names a project can import; the design doesn't ask it.
  - **Signature help for built-ins** (`array_add`, `size_of`): they have no declaration to show. `BUILTIN_PROCEDURES`' flags could make a label.
  - **Names a check hasn't seen** (a local typed since): known from the next check. The text could be scanned for `NAME :=`, but with no type; the design reads the newest index's scopes.
  - **`enum_flags`' `|`:** `.A | .` has an expected type only through the other operand; Decision 7 doesn't read it.

## Settled by the maintainer

1. **Picking a procedure inserts its name alone** (option a). Typing `(` then brings signature help (Task 5), and the item suits every place a procedure's name goes: a call, a procedure value (`f := repeat;`), `#run f()`. No snippets.
2. **`context.` lists the members of Preload's `Context`** (`allocator`, `temporary_storage`, `allocation_location`). The keyword `context` (spec 7.10) is taken as the head of a chain whose type is `Context`, so `context.allocator.` and longer chains work too. Task 2's context reading treats `context` before a `.` as a chain head, not a bare `.`; Task 3's `lsp_chain_type` gives it Preload's `Context`; Task 4 adds a unit test and a session probe for `context.`.
