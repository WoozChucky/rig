# rig lsp's navigation: hover, definitions, references and symbols: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #313 (design section 5). `rig lsp` answers:
- `textDocument/hover`: a name's declaration, its display text in a `rig` code block, then its comment; for a call or a member that isn't on a name, its type;
- `textDocument/definition`: names, members, written types, enum members, modules, `#load` and `#import` strings;
- `textDocument/typeDefinition`;
- `textDocument/references`, with or without the declaration, joined across every program that holds the declaration's file;
- `textDocument/documentHighlight`: the name's references in the file;
- `textDocument/documentSymbol`: the file's top-level declarations, struct and union fields and enum members as children;
- `workspace/symbol`: the project's top-level declarations, by a case-insensitive subsequence of the query.

Every answer comes from the programs' newest indexes, which #311 keeps in memory (`Lsp_Index`), with positions mapped through the edits made since each check began. Nothing in `rig lsp-check` or its index changes: it already holds all these need (Fact 4). The query layer is built so #314 (completion, signature help, inlay hints) and #315 (rename) reuse it: what an index has at an offset, a request's place mapped into a program's index, a declaration known across programs, and every program's references to it.

**Architecture:**
- **One index, pure** (Task 1, new `src/lsp_navigation.h`, `src/lsp_navigation.cpp`). Nothing there knows the server: an `Lsp_Index`, offsets and texts come in, entries and JSON go out.
  - `lsp_index_at`: the reference, declaration name, string or typed expression at an offset.
  - Type definitions, an enum member's enum, the subsequence match, symbol kinds, hover text.
  - `lsp_edits_untouched` and `lsp_whole_name`: whether a range still holds what the index saw.
  - Locations joined (sorted, repeats dropped), and the JSON of each answer.
- **The requests** (Tasks 2-4, `src/lsp.cpp`), on the main thread, answered at once, never waiting for a check:
  - **The place:** the request's URI and position become a path and an offset into the file's text now (the open document's, else the disk's).
  - **The first program that answers:** in `lsp_programs_of`'s order, the first whose index holds the file's text (`lsp_answer_file_map`), maps the offset back (`lsp_edits_unmap`), has an entry there, and whose entry is still there in the text now.
  - **Results** are mapped forward to the text now and turned into the client's positions. A request reads each closed file from the disk at most once (`Lsp_Lookups`).
  - **References** know a declaration across programs by its file and its name's offset in the file's text now. Each program's index is searched for it, its references gathered, then joined.
- **Capabilities** are announced as each task adds its requests. Every session's `initialize` answer gains them.
- **Five tasks**, each a commit run on both systems:
  1. the query layer on one index;
  2. the requests' plumbing, hover, definition and type definition;
  3. references and highlights;
  4. document and workspace symbols;
  5. the spec, the docs and the VS Code check.

**Tech Stack:** C++ (unity build), `json.h`, `lsp_text.h`, `lsp_index.h`, `lsp_diagnostics.h` (`lsp_name_end`), `names.h` (`names_comment_text`), `lsp.h`; unit tests (new `tests/unit/test_lsp_navigation.cpp`, with #311's `Checks_Test` and its stand-in `index DIR`); the runner's sessions (`tests/lsp/session/`); `editors/vscode/test/check.js` (Windows only); Markdown spec and docs.

**Spec:**
- GitHub issue #313 (`gh issue view 313 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`:
  - section 5 (Hover, Go to definition, find references, document highlight, document and workspace symbols);
  - section 4 ("queries answer from the first of its programs", "references and rename join every program's index", Between checks);
  - section 3 (a declaration's identity across indexes is its file's path and its name's range);
  - "Settled after a builder's read" (generic bodies link to the first instance for hover and definition).
- Plans' notes:
  - #321's `docs/superpowers/plans/2026-12-11-lsp-check.md`, "Notes for #311's second part, #313, #314 and #315";
  - #311's `docs/superpowers/plans/2026-12-15-lsp-diagnostics.md`, Notes, "For #313-#315";
  - #309's `docs/superpowers/plans/2026-12-10-name-links.md`, Notes (built-in names have no link);
  - #312's `docs/superpowers/plans/2026-12-16-vscode-on-rig-lsp.md`, Notes, "For #313-#315" (the client registers what the server announces; nothing of the extension's is needed).
- `docs/rig-spec.md` 10.1's **`rig lsp`** paragraph (`:5976`): "It doesn't yet answer questions about the code." becomes Task 5's text.

## Global Constraints

- **Base:** `main` at `70a8c320`. Every line number below was checked there.
  - Branch `issue/313-lsp-navigation`, worktree `C:\dev\rig-wt\313` (WSL: `~/rig-wt/313`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-17-lsp-navigation.md`.
- **Unchanged:**
  - `rig lsp-check`, its input and its index (`lsp_check.h`), and `lsp_index.*`.
  - What `rig lsp` publishes (`lsp_diagnostics.*`, `lsp_file_diagnostics`), its checks and its scheduler.
  - `rig build`'s output, byte for byte; every other command.
  - The VS Code extension's code (`extension.js`): the client registers what the server announces. Only `test/check.js` and `README.md` change.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec. The README stays one line per feature; details go on `site/features.md`.
  - Comments follow the files' style: what the code does and why, edge cases included. The new header opens with what the file is for, as `lsp_diagnostics.h` does.
  - C-style C++, no STL, no exceptions; allocation through `base.h`'s arenas, `Array` and `Table`.
- **Release notes:** a list in the PR body under `## Added`:
  - `rig lsp` answers hover (a name's declaration and its comment, an expression's type), go to definition and type definition, find references across every program a file is in, document highlights, the outline of a file and the project's symbols. It answers from each program's last check, through the edits made since (#313).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-313` on Windows, `~/rig-scratch/cache-313` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\313`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\313\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-313"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
    While working on a task, run its own tests first: `.\bin\unit-tests.exe FILTER` runs the tests whose name or file holds FILTER.
  - **Linux** (WSL, `~/rig-wt/313`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/313 issue/313-lsp-navigation`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/313 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-313
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
    `node editors/vscode/test/check.js` runs on Windows only (the extension's packages are installed there). `RIG_VSCODE_RIG_TESTS=required` needs `npm ci` in the worktree's `editors/vscode` first.
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\313\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.in`, `.out` and `.rig` files are LF (`.gitattributes`: `* text=auto eol=lf`).
  - The machine is short of memory: one build or one suite at a time.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #313` and the `## Added` list.
  - Label `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `70a8c320`, 2026-12-16)

The probes used `rig.exe` built at `70a8c320`, copied with `modules/` into a scratch folder, and copies of rig-json and of Rig's `tests/run`, on Windows. `rig lsp-check` was run on them, and small Python scripts read the indexes. Nothing of it is in the repository.

1. **What the server has** (`src/lsp.h`, `src/lsp.cpp`):
   - **Answers.** `Program_Answer` (`lsp.h:309-319`): each program's newest `Lsp_Index`, null until a check answers, and the text marks of that check.
   - **File maps.** `lsp_answer_file_map` (`lsp.h:354`, `lsp.cpp:1500-1521`) gives a file of an answer's index as it is now: the text, `from_disk`, and the edits since. It returns false when the index's entries there are stale, the file made, or unreadable. A closed file is read from the disk into the arena and hashed on every call.
   - **Edits.** `lsp_edits_map` and `lsp_edits_unmap` (`lsp_text.h`) map ranges forward and back. An empty range maps as its start; an end in replaced or inserted bytes has none.
   - **A file's programs.** `lsp_programs_of` (`lsp.h:362`, `lsp.cpp:781-805`): the scan's programs holding it, then those whose index lists it, read-only files too, in the workspace's order.
   - **Positions.** `lsp_offset` and `lsp_position` (`lsp_text.h:91-97`) convert between the client's positions and bytes, `from_disk` telling a file's byte-order mark from an open document's text.
   - **URIs.** `lsp_uri_of(s, key, path, &uri, &version)` (`lsp.cpp:1564-1588`) gives a file's URI: the open document's as the client gave it, else the one it was last published under, else `lsp_uri_from_path`.
   - **Diagnostics' helpers**, all static in `lsp.cpp`:
     - `Lsp_Mapped_File` and `lsp_mapped` (`:1704-1722`), each answer's file maps, looked up once;
     - `lsp_map_range` (`:1728-1735`), a range mapped and converted;
     - `lsp_key_order` (`:1857-1862`), keys in byte order.
   - **Requests.** `lsp_request` (`:2159-2194`) knows `initialize`, `shutdown` and `rig/idle`; anything else gets `-32601 unknown method`. Every request but `rig/idle` is answered at once.
     - `lsp_document_index(s, uri)` (`:2256`), the open document of a URI, is defined after `lsp_request`: handlers above it declare it first, as `lsp.cpp` does `lsp_publish_shown` (`:840`).
   - **Capabilities.** `lsp_initialize` (`:2059-2154`) reads the client's capabilities (encoding, watched files, related information) and writes `positionEncoding`, `textDocumentSync`, `workspace` (`:2115-2143`).
   - **The header.** `lsp.h:33-34` says "It answers no question about the code yet: those read the answers too (issues #313-#315)".
2. **What the index holds** (`lsp_check.h`'s header, `lsp_index.h`):
   - **Declarations:** name, kind, file, `at` (the name's offset, `name.count` bytes long), whole range, scope, visibility, display text, comment range, `type_declaration`, `inferred`, `members`, `parameters`.
     - `visibility` is set for top-level declarations alone (taken or untaken `#if` branches' too), and is `NONE` for every other.
     - The declaration's own name is no reference.
   - **References:** `[file, at, length, declaration, flags]`, flag 1 dependent.
     - Each is the name as written, and links only to a declaration of its own name (`names.h:52-98`).
     - A dependent one, a name in a generic's body whose meaning depends on its parameters, links the first instance's declaration alone.
   - **Strings:** `#load`'s and `#import`'s, quotes included, with the file they name (an import's `module.rig`).
   - **Types:** the project files' calls and members, `[file, start, end, type, declaration?]`, the declaration being the struct, union or enum the type peels to. Void and unknown types are left out.
   - **Read-only files are lean:** top-level declarations, their fields and members, strings, and every reference to a declaration kept. No locals, parameters, scopes, types, calls or unchecked ranges.
   - **Neither is sorted.** References and declarations come in the walk's order, not by file and offset (probed). No declaration place repeats in an index.
   - **Comments:** `names_comment_text(a, text, from, to)` (`names.h:293`) turns a comment range into its text, lines joined by `\n`, the `//` and one space dropped.
   - **Built-in names** (`int`, `size_of`, `array_add`) have no reference: no place to go (#309's Notes).
3. **Probed: a small program's index.** It has a named import, a `#load`, an enum used as `.GREEN` and `Color.RED`, a struct literal, a local struct and a procedure in a body.
   - **Links.** `B` in `B.print` links the `module` declaration `B :: #import "Basic"`, whose range holds the string naming `Basic/module.rig`. `.GREEN`, `Color.RED`'s `RED`, the literal's `x =` and `w.size` each link their declaration.
   - **Kinds.** A procedure or a struct in a body is a `constant` whose display is all its text. It is also an error, `procedures can only be declared at the top level, for now` and `structs can only be declared at the top level, for now`. So the design's "a procedure's nested procedures as children" has nothing to show today.
   - **Types.** `types` holds `v.x` `float32`, `length(v)` `float32`, `make_world()` `World` with World's id, and `Color.RED` `Color`. `print(...)`, void, is left out.
4. **Nothing is missing from the index for #313.** For each feature, what it reads:
   - **Hover:** a reference or a declaration name gives the declaration's `display` and `comment`. An expression that isn't on a name is the innermost `types` range.
   - **Definition:** a reference's declaration `at`, a string's target, a module declaration's string.
   - **Type definition:** `type_declaration`, a struct, union or enum itself, an enum member's enum (the enum whose `members` hold it), or a `types` entry's declaration.
   - **References and highlights:** `references` by declaration id. Across programs, by file and offset (design section 3).
   - **Document symbols:** declarations with a visibility (top level), `members` as children, `range` and `at`.
   - **Workspace symbols:** the same, in project files, from every answer.

   What none of them can give, by the index's design:
   - hover or definition on a local inside a library's body (read-only files are lean);
   - anything on a built-in name;
   - anything in an `#if` branch not taken, whose names link nothing;
   - for a name in a generic that depends on `T`, any meaning but its first instance's.
5. **Probed: the session fixture** `navigation/` (Task 2), checked by `rig lsp-check` with no diagnostics. Positions are 0-based lines and UTF-16 characters (all ASCII). `main.rig`, a line each:
   ```
   0  #import "Basic";
   1  #load "world.rig";
   2
   3  // A colour.
   4  Color :: enum { RED; GREEN; }
   5
   6  // A point
   7  // in space.
   8  Vec2 :: struct {
   9      x: float32;
   10     y: float32;
   11 }
   12
   13 length :: (v: Vec2) -> float32 {
   14     return v.x + v.y;
   15 }
   16
   17 main :: () {
   18     v := Vec2.{x = 1, y = 2};
   19     c: Color = .GREEN;
   20     n := length(v);
   21     w := make_world();
   22     print("% % %\n", w.size, n, c);
   23 }
   ```
   (line 22 holds a backslash and an `n`, as Rig writes them). `world.rig`: `// The world.\nWorld :: struct { size: int; }\n\nmake_world :: () -> World { return World.{size = 1}; }\n`. Its index:
   - **Declarations.** In `main.rig`:
     - `Color` enum, name (4,0)-(4,5), range (4,0)-(4,29), comment "A colour.", members `RED` (4,16)-(4,19), range to (4,20), and `GREEN` (4,21)-(4,26), range to (4,27);
     - `Vec2` struct, (8,0)-(8,4), range to (11,1), comment "A point\nin space.", fields `x` (9,4)-(9,5) and `y` (10,4)-(10,5), each range to `;`, (9,15) and (10,15);
     - `length` procedure (13,0)-(13,6), range to (15,1), display `length :: (v: Vec2) -> float32`; parameter `v` (13,11), display `v: Vec2`, `type_declaration` Vec2;
     - `main` (17,0)-(17,4), range to (23,1), display `main :: ()`; locals `v: Vec2` (18,4), `c: Color` (19,4), `n: float32` (20,4), `w: World` (21,4).

     In `world.rig`: `World` (1,0)-(1,5), range to (1,30), comment "The world.", field `size` (1,18)-(1,22); `make_world` (3,0)-(3,10), range to (3,54).
   - **References in `main.rig`:**
     - `Vec2` (13,14), (18,9);
     - `v` param (14,11), (14,17); `x` (14,13), (18,15); `y` (14,19), (18,22);
     - `Color` (19,7); `GREEN` (19,16); `length` (20,9); `v` local (20,16); `make_world` (21,9);
     - `print` (22,4), Basic's; `w` (22,21); `size` (22,23); `n` (22,29); `c` (22,32).

     In `world.rig`: `World` (3,20), (3,35); `size` (3,42).
   - **Strings:** (0,8)-(0,15) → `modules/Basic/module.rig`; (1,6)-(1,17) → `world.rig`.
   - **Types:** (14,11)-(14,14) and (14,17)-(14,20) `float32`; (20,9)-(20,18) `float32`; (21,9)-(21,21) `World`, World's id; (22,21)-(22,27) `int`.
6. **Probed: `shared_names/`** (Task 3). `a.rig` and `b.rig` are each `#load "shared.rig";\nmain :: () { f(); }\n`, two programs, and `shared.rig` is `// Does nothing.\nf :: () {}\n`. Each index has `f` at (1,0)-(1,1), range to (1,10), comment "Does nothing.", and a reference at (1,13)-(1,14) of its own main file. No diagnostics.
7. **Measured: sizes and costs.** Python over the indexes, an upper bound for C.
   - **rig-json's test program:** 37 files (24 read-only), 1,549 declarations, 6,769 references, 89 strings, 456 scopes, 1,546 types, 1,715 calls (562 KB); its module 409 KB.
     - References of its most used project declaration, the field `position`: 81 in each of the two programs, 81 places once joined, 0.9 ms.
     - A linear search for the reference at an offset among 6,769: 0.2 ms.
   - **Rig's `tests/run`, 303 programs** (untrusted, standing for Rig's repository without `exclude`): 116,347 declarations and 293,202 references in all.
     - References of Basic's `print`: 156 programs hold `print.rig`, 1,327 references, 926 places once joined, in 107 files. Scanning all 303 indexes for them took 18.5 ms.
     - Reading those 107 files (312 KB) took 7 ms. A request that read each closed file once per program holding it would read Basic's files hundreds of times (Decision 3).
     - Workspace symbols over all 303: 2,384 top-level project declarations, 13.6 ms.
8. **The sessions** (`tests/runner.cpp`):
   - `lsp_session_test` (`:6272-6291`) puts `@VERSION@`, `@WORKSPACE@` and `@SESSIONS@` in place. It has no placeholder for rig's own `modules/`.
   - `rig_modules` (`:1009`, set at `:16093` by `module_places_of`, `:1017-1021`) is `<rig's directory>/../modules`, the place rig reads Basic from, and the `.err` files' `@MODULES@`.
   - The answer to `initialize` is pinned in 24 `.out` files, each holding `"workspace":{"workspaceFolders":` once, and in the runner's `LSP_INITIALIZE_RESULT` (`:6315-6319`, escaped: `\"workspace\":"` then `"{\"workspaceFolders\":`), which the framing's cases expect. `test_lsp.cpp:344` looks only for `positionEncoding`, with `contains`; `test_lsp_checks.cpp`'s `checks_initialize_answer` (`:1876`) reads `lifecycle.out`'s.
   - **`textDocument/hover` is the tests' unknown request:** `unknown_methods.in`/`.out` and `test_lsp_checks.cpp`'s `lsp_idle_holds_the_quit` (`:1947-1953`) expect `-32601 unknown method 'textDocument/hover'`. Elsewhere (`after_shutdown.in`, `before_initialize.in`, `runner.cpp:6356`, `test_lsp.cpp:842`) it's refused by the state or never answered, which doesn't change.
9. **The unit tests' stand-in** (`tests/unit/test_lsp_checks.cpp`):
   - `checks_begin(&t, NAME, "index", nullptr, MS)` (`:397`) writes `main.rig` (`CHECKS_MAIN`, `:347`) and `world.rig`.
   - `checks_write_index` (`:1318`) writes `NAME.json`, which the stand-in answers for `NAME.rig`; `checks_index_file` (`:1308`) writes a project file's entry with its text's hash.
   - `checks_initialize` (`:429`), `programs_run` (`test_lsp_programs.cpp:1081`), `checks_bodies` (`:570`), `checks_edit` (`:2079`) and `programs_document` (`test_lsp_programs.cpp:1087`) drive it.
   - `unit.cpp` includes `test_lsp_checks.cpp` then `test_lsp_diagnostics.cpp` (`:914-915`) in one unit, so a later test file uses these helpers.
10. **The unity build:** `src/all.cpp:81-87`, `lsp_diagnostics.cpp` before `lsp.cpp`.
11. **VS Code** (`editors/vscode/test/check.js`):
    - `runServer` (`:6018-6121`, its comment included) drives the real `rig lsp` as the extension starts it. It resolves with `{phases, status, log}` and keeps `initialize`'s answer only to assert it.
    - The extension's README says "Whatever else `rig lsp` says it can do, the client turns on by itself" (`editors/vscode/README.md:43`).

## Decisions

1. **The place of a request.**
   - **Reading it.** `params.textDocument.uri` and `params.position` are required: without them, `-32602` with `METHOD's params need a textDocument with a uri and a position`. `workspace/symbol` needs a string `query`: `workspace/symbol's params need a query`.
   - **Not a file.** A URI that isn't a file's (`untitled:`) has no answer: `null`.
   - **The text.** The open document's whose URI is the request's (`lsp_document_index`), else the file's on the disk, `from_disk`. An unreadable file has no answer.
   - **The offset** is `lsp_offset(text, position, encoding, from_disk)`.
2. **The program that answers** (design section 4: "the first of its programs"). In `lsp_programs_of(path)`'s order, the first program with an answer whose index:
   - lists the file (`lsp_index_file`);
   - holds its text now (`lsp_answer_file_map`; stale goes on to the next);
   - maps the offset back (`lsp_edits_unmap`; text typed since goes on to the next);
   - has an entry there (`lsp_index_at`, Decision 4);
   - and whose entry is still there in the text now (Decision 5).

   Going on to the next program when one has nothing there lets a file two programs read differently answer: an `#if` branch one takes and the other doesn't, or one program checked since an edit and the other not. With no such program the answer is `null`, also before any check has answered: queries never wait (design section 4).

   *Changed in review:* a program whose entry is in an `#if` branch its check didn't take (an `"if"` unchecked range, `lsp_unchecked_at`) declares the branch's names but knows nothing of what they mean: it comes after every other (`Lsp_Finder`, `lsp_find_next`). And a request takes the first program whose answer it can give whole: one whose target (a declaration's name, a file) isn't still there in its own index gives way to the next. Hover falls back to the first program's display, without a comment, when none's declaration is there.
3. **Each request reads each file once** (Fact 7). `Lsp_Lookups`, made per request and freed at its end:
   - **Disk texts:** each closed file's text by key, read and hashed once, or remembered as unreadable.
   - **File maps:** each answer's file maps, looked up once, `lsp_mapped`'s way.

   A static `lsp_file_map_in(s, answer, file, a, lookups, out)` does `lsp_answer_file_map`'s work, a closed file's text taken from `lookups` when given one, else read into `a`. `lsp_answer_file_map` keeps its signature and calls it with none, so publishing reads as it does today (Global Constraints); sharing the lookups with it is left for when a publish is found slow.
4. **What is at an offset** (`lsp_index_at(x, file, offset, touching)`), the first of:
   - a reference or a declaration's name with `start <= offset < end`;
   - a string, quotes included, likewise;
   - with `touching`, a reference or a declaration's name with `end == offset`, so a cursor just past a name means it. It is used by definition, type definition, references and highlights, which a keyboard cursor asks for. Hover's position is the character under the mouse, so hover doesn't use it: on a call's `(`, hover gives the call's type, not the procedure;
   - the smallest `types` range with `start <= offset < end` (an expression);
   - otherwise nothing.
5. **Still there.** Text edited since the check may have changed what an entry is. An entry's range from the index, mapped forward, counts only when:
   - no edit since replaced or inserted bytes strictly inside it (`lsp_edits_untouched`). An insert at its start or end doesn't count;
   - and, for a name, the bytes just before and after it in the text now aren't ASCII letters, digits or `_` (`lsp_whole_name`), so `length` typed on into `lengthx` is no longer `length`;
   - and, for a string, its first and last bytes now are `"`.

   This holds for the entry a request lands on (Decision 2) and for every location answered. A location that fails is left out, until the next check, which that edit asked for. A document symbol's whole range only needs to map, `lsp_edits_map`'s way: an edit inside a procedure grows its range. (*Changed in review:* the comment is read from the text now, Decision 6.)
6. **Hover.**
   - **On a name:** the declaration's display, then its comment.
   - **On an expression:** its type alone (an answer of hover is short: type definition goes to the declaration).
   - **The comment** is read from the declaration's file's text now, by the check's own rule (`names_comment`: the `//` lines right above the line the declaration starts, its start mapped forward). A file whose text is stale, or a declaration whose start an edit cut into, shows no comment. (*Changed in review:* it was the index's comment range mapped forward, which showed a line of code typed among the comment's lines as part of it.)
   - **The contents.** With `markdown` the first of `markdown` and `plaintext` in `capabilities.textDocument.hover.contentFormat`, which is in the client's order of preference (*changed in review*: it was `markdown` anywhere in it), `{"kind":"markdown","value":"```rig\nDISPLAY\n```\n\nCOMMENT"}`, the comment as written: Basic's comments read well as Markdown, and none uses backticks. Otherwise `{"kind":"plaintext","value":"DISPLAY\n\nCOMMENT"}`. Without a comment, the block or the display alone.
   - **The answer:** `{"contents":C,"range":R}`, R the name's or the expression's range now.
   - **Nothing else:** a string, and, outside every call and member the index has a type for, a keyword, a built-in name, white space: `null`. Inside one, they are that expression (Decision 4), so hover shows its type: on `array_pop` in `array_pop(*a)`, or the space after a call's comma, the call's.
   - **Generics.** A dependent name's hover is its first instance's declaration, as the design settles.
7. **Definition:** one `Location` (`{"uri":U,"range":R}`) or `null`.
   - **A reference or a declaration's own name:** the declaration's name. VS Code, at a definition that is where it is, offers the references.
   - **A module declaration** (a named import), from a reference (`J` in `J.Value`) or its own name: its module's `module.rig` at (0,0)-(0,0). That is the string inside the declaration's range; the declaration itself when there's none. Design section 2: "a named import's name to its module".
   - **A string:** its target file at (0,0)-(0,0).
   - **Not through types:** an expression, `null`.
   - **The target's URI** is `lsp_uri_of`'s. Its range is in its text now, a closed file's read from the disk and checked against the index's hash; a stale one gives `null`.
8. **Type definition** (`lsp_type_definition(x, declaration)`):
   - a struct, a union or an enum: itself;
   - an enum member: its enum (`lsp_enum_of`, the enum whose `members` hold it);
   - another declaration: its `type_declaration`, else `null`; a type alias's is the struct, union or enum the type it names is, pointers, arrays and views peeled off (*added in review*);
   - an expression (`types`): its declaration, else `null`;
   - a string, a module or a procedure: `null`.
9. **References across programs** (design section 4: "references and rename join every program's index").
   - **The declaration's place now.** The declaration the request lands on (Decision 2) is known by `Lsp_Declaration_Now {key, path, at, name}`: its file's key and its name's offset mapped forward to the text now. A declaration whose name is no longer there (Decision 5) has no references: `null`.
   - **Each answer.** In the workspace's order, each answer whose index lists that file and holds its text now:
     - maps `at` back (`lsp_edits_unmap`) and finds its declaration with that file and `at` (`lsp_declaration_named`);
     - adds each reference to it, dependent ones included, mapped forward and still there.
   - **The declaration itself,** with `context.includeDeclaration`, once.
   - **Joined.** Sorted by the file's key (`lsp_key_order`), then start, then end, repeats dropped (`lsp_locations_join`).
   - **The answer** is the array, `[]` when every one was stale.
   - **Known limit.** A name in a generic that depends on `T` is found only from its first instance's declaration (Fact 2).
   - **A string or an expression:** `null`.
10. **Highlights:** within one file. (*Changed in review:* from every program of the file, as references join them, so a branch of an `#if` the first program doesn't take is in another's; from the answering program's index alone only when no program's declaration's name is still there.)
    - **Which:** the declaration's name, when it is in this file, and every reference to it in this file.
    - **Each** is `{"range":R}`, with no kind: the index doesn't tell a read from a write.
    - **Order:** sorted by start, repeats dropped.
    - `null` off a name.
11. **Document symbols.**
    - **From which index.** The first program in `lsp_programs_of`'s order whose index lists the file and holds its text now. `null` when none does.
    - **Which declarations.** The file's declarations with a visibility (the top level), by `at`.
      - **Children:** `members` (struct and union fields, an anonymous member's fields in its place, enum members), in order.
      - **Left out:** a declaration whose name isn't still there (Decision 5) or whose whole range doesn't map, with its children.
      - **Nested procedures:** none. Only the top level may declare a procedure (Fact 3); locals aren't symbols.
    - **Kinds** (`lsp_symbol_kind`): procedure 12 (Function), struct and union 23 (Struct), enum 10, enum member 22, field 8, constant 14, global 13 (Variable), module 2, library 4 (Package). Local and parameter, never symbols, are 13 too, so every kind has one.
    - **Hierarchical** when `capabilities.textDocument.documentSymbol.hierarchicalDocumentSymbolSupport` is true: `{"name":N,"kind":K,"range":R,"selectionRange":S[,"children":[...]]}`, R the whole declaration, S its name, `children` only when there are any.
    - **Otherwise flat:** `SymbolInformation` `{"name":N,"kind":K,"location":{"uri":U,"range":R}[,"containerName":P]}`, each parent before its children, R the whole declaration, so a client nests them by their ranges.
12. **Workspace symbols** (design: "the project's top-level declarations, by a case-insensitive subsequence of the query").
    - **Which.** From every answer's index, its project files' declarations with a visibility, whose name matches (`lsp_matches`: the query's bytes in order in the name, ASCII case folded; an empty query matches all).
    - **Each once,** by key and name's offset now; still there (Decision 5).
    - **Each** is `{"name":N,"kind":K,"location":{"uri":U,"range":R}}`, R the name: the editor lands on it.
    - **Order:** name (ASCII case folded), then key, then offset.
    - **Leaving out read-only files' declarations** (Basic's, libraries') keeps a search to the project, as the design says.
13. **Capabilities** (`lsp_initialize`): `hoverProvider`, `definitionProvider`, `typeDefinitionProvider`, `referencesProvider`, `documentHighlightProvider`, `documentSymbolProvider` and `workspaceSymbolProvider`, each `true`. Each is written after `textDocumentSync` and before `workspace`, as its task adds it. Read from the client: `textDocument.hover.contentFormat` and `textDocument.documentSymbol.hierarchicalDocumentSymbolSupport`.
14. **Sessions' `@MODULES@`:** the `file:` URI of `rig_modules` (Fact 8), made by `lsp_file_uri`. A definition into Basic is tested on the `#import "Basic"` string alone, whose target, `module.rig` at (0,0), doesn't move as Basic changes.
15. **Where the code goes.**
    - **`src/lsp_navigation.*` (pure).** What one index has at an offset, `lsp_edits_untouched`, `lsp_whole_name`, `lsp_matches`, kinds, hover text, locations joined, and every answer's JSON. Unit tests reach all of it with no server.
    - **`lsp.cpp`.** `Lsp_Lookups`, the place, the program that answers, across programs, and the request handlers. That is where `Lsp_Server` is, as #311 kept publishing there.
    - **Not in the runner:** the runner doesn't need the new file.

## Review Focus

1. **Mapping** (Decisions 2, 5):
   - the request's offset back, each result forward;
   - an insert at a name's start, at its end, inside it;
   - a request in text typed since;
   - a closed file whose disk changed;
   - a document opened after the check;
   - the first program stale and the second not.

   Pinned by `lsp_navigation_through_edits` and `lsp_navigation_first_program_that_maps`.
2. **Identity across programs** (Decision 9): a declaration found by key and offset now, in each index through its own map. Two programs that read different texts of the shared file, one stale, must give one answer, never a wrong place. Pinned by `lsp_navigation_references_join` and `lsp_navigation_references_stale`.
3. **Reads** (Decision 3): a closed file is read once per request, however many programs hold it. Pinned by `lsp_navigation_reads_each_file_once`; Task 3 Step 4 measures the cost.
4. **Bounds.** An index's offset may lie past its file's end (`lsp_index.h`). Every read of a text at an offset clamps or checks, `lsp_whole_name` and the string check included.
5. **JSON.** Key order and shapes exactly as Decisions 6-12, and UTF-16 positions by default. The sessions pin them.
6. **Budget** (design: hover and definition under 10 ms from the index). Task 3 Step 4 records:
   - hover, definition and references on rig-json;
   - references of `print` across Rig's repository without `exclude`, which must be under 100 ms.

---

### Task 1: The query layer on one index

**Files:**
- Create `src/lsp_navigation.h`, `src/lsp_navigation.cpp`; `src/all.cpp`: `#include "lsp_navigation.cpp"` after `lsp_diagnostics.cpp` (`:86`), and its comment (`:68-74`) names it.
- Create `tests/unit/test_lsp_navigation.cpp`; `tests/unit/unit.cpp`: after `test_lsp_diagnostics.cpp` (`:915`).

**Interfaces** (`src/lsp_navigation.h`, its header saying what navigation answers and that nothing here knows the server):
- `enum Lsp_Hit_Kind { LSP_HIT_NONE, LSP_HIT_REFERENCE, LSP_HIT_DECLARATION, LSP_HIT_STRING, LSP_HIT_TYPE };`
- `struct Lsp_Hit { Lsp_Hit_Kind kind; s32 entry; s32 declaration; s64 start, end; };`
  - `entry` is the reference's, string's or type's index in its section, or the declaration's id for `LSP_HIT_DECLARATION`;
  - `declaration` is the declaration a name means, or a type's declaration, -1 for none;
  - `[start, end)` is the name, the string or the expression, in the index's text.
- `Lsp_Hit lsp_index_at(const Lsp_Index *x, s32 file, s64 offset, bool touching);` (Decision 4).
- `s32 lsp_declaration_named(const Lsp_Index *x, s32 file, s64 at);`: the declaration whose name is at `at` in `file`, or -1.
- `s32 lsp_enum_of(const Lsp_Index *x, s32 member);` and `s32 lsp_type_definition(const Lsp_Index *x, s32 declaration);` (Decision 8).
- `s32 lsp_module_target(const Lsp_Index *x, s32 declaration);`: a module declaration's string's target file, or -1 (Decision 7).
- `bool lsp_edits_untouched(const Lsp_Edit *edits, s64 count, s64 start, s64 end);` (Decision 5): false when an edit since replaced or inserted bytes strictly inside `[start, end)`, the range carried through each edit in turn.
- `bool lsp_whole_name(String text, s64 start, s64 end);`: `0 <= start <= end <= text.count`, and no identifier byte just before `start` or at `end`.
- `bool lsp_matches(String name, String query);` (Decision 12).
- `s32 lsp_symbol_kind(Lsp_Declaration_Kind kind);` (Decision 11).
- `String lsp_hover_value(Arena *a, String code, String comment, bool markdown);` (Decision 6).
- `struct Lsp_Location { String key; String uri; Lsp_Position start, end; };` and `void lsp_locations_join(Array<Lsp_Location> *ls);` (sorted by key in byte order, then start, then end; repeats dropped).
- `struct Lsp_Symbol { String name; s32 kind; String uri; Lsp_Position start, end, name_start, name_end; s32 parent; };`: `parent` is the index in the same array of the symbol it is a child of, -1 for the top level.
- The answers' JSON, each written into a `Json_Writer` after the caller's `"result":` key:
  - `lsp_write_range(w, start, end)`;
  - `lsp_write_location(w, const Lsp_Location *)`;
  - `lsp_write_hover(w, String value, bool markdown, Lsp_Position start, Lsp_Position end)`;
  - `lsp_write_highlights(w, Array<Lsp_Location>)`;
  - `lsp_write_document_symbols(w, Array<Lsp_Symbol>, bool hierarchical)`;
  - `lsp_write_workspace_symbols(w, Array<Lsp_Symbol>)`.

- [ ] **Step 1: Write the failing tests** (`test_lsp_navigation.cpp`). The index for them is Fact 5's, read with `lsp_index_read` from a JSON text in the test: file 0 `main.rig`, file 1 `world.rig`, both project files, the declarations, references, strings and types at Fact 5's offsets in the texts the test holds.
  - `lsp_index_at_names`. The offsets of Fact 5's places, through `rig_offset`:
    - inside `Vec2` at (18,10): `REFERENCE`, Vec2's id, `[start,end)` the name;
    - at (18,13), just past it: `NONE` without `touching`, the reference with it;
    - on `Vec2`'s own name (8,1): `DECLARATION`;
    - on the `#load` string (1,8): `STRING`, target 1;
    - on `make_world()`'s `)` (21,20): `TYPE`, World's id, the range (21,9)-(21,21);
    - on `make_world()`'s `(` (21,19): `TYPE` without `touching` (the call's type), `REFERENCE` to `make_world` with it;
    - on `return` (14,5): `NONE`.
  - `lsp_index_at_innermost_type`: with two `types` ranges, [10,30) and [12,20), offset 15 gives the second.
  - `lsp_type_definitions`:
    - `Vec2` itself;
    - `GREEN` gives `Color` (`lsp_enum_of`);
    - the local `w` gives `World`;
    - `n` (`float32`) gives -1;
    - `length` gives -1;
    - `lsp_module_target` of a module declaration holding a string gives its target; of `length`, -1.
  - `lsp_declaration_named`: `Vec2` at its offset gives its id; one byte after it gives -1.
  - `lsp_edits_untouched`, with the range [10, 20):
    - an insert at 10 or at 20, or an edit at [0,5) or [25,30), leaves it untouched;
    - an insert at 15, an edit [18, 22) or [5, 12) touches it;
    - with two edits, an insert of 3 at 0 and then one at 13, the second falls at the range's 10 (moved to 13), its start: untouched.
  - `lsp_whole_name`, in `  lengthx(v)`:
    - [2,8) is false (`x` follows); [2,9) is true;
    - [0,0) is true; [5,40) is false (past the end).
  - `lsp_matching`:
    - `("Vec2","vec")`, `("make_world","mw")`, `("main","MN")` and `("x","")` match;
    - `("main","nm")` and `("Vec2","vec3")` don't.
  - `lsp_symbol_kinds`: each kind against Decision 11's numbers.
  - `lsp_hover_values`:
    - `("Vec2 :: struct { x: float32; y: float32; }", "A point\nin space.", true)` → "```rig\nVec2 :: struct { x: float32; y: float32; }\n```\n\nA point\nin space.";
    - plaintext → `Vec2 :: struct { x: float32; y: float32; }\n\nA point\nin space.`;
    - no comment → the block alone.
  - `lsp_locations_joined`: keys `b`, `a`, `b` with the same range, `a` at an earlier line → `a` (earlier), `a`, `b`, one each.
  - `lsp_symbols_written`: Color with RED and GREEN, then Vec2 with no children:
    - hierarchical → `[{"name":"Color","kind":10,"range":R,"selectionRange":S,"children":[{"name":"RED","kind":22,...},{"name":"GREEN",...}]},{"name":"Vec2","kind":23,"range":R2,"selectionRange":S2}]`;
    - flat → four `SymbolInformation`s, RED's and GREEN's with `"containerName":"Color"`.
- [ ] **Step 2: Run them to see them fail** (`.\bin\unit-tests.exe lsp_navigation`: they don't compile).
- [ ] **Step 3: Write it.**
- [ ] **Step 4: Both hosts' full commands.** Commit `Answer what an index says is at a place, for rig lsp's queries`, push, Linux.

---

### Task 2: The requests, hover, definition and type definition

**Files:**
- Modify `src/lsp.cpp`:
  - `Lsp_Lookups` and `lsp_file_map_in` (Decision 3); `lsp_answer_file_map` (`:1500-1521`) calls it with none. Publishing (`lsp_mapped`, `lsp_file_diagnostics`) is unchanged.
  - `Lsp_Server` gains `s64 disk_reads`, the closed files the queries have read, for the tests.
  - `Lsp_Server` (`:303-378`) gains `bool hover_markdown; bool hierarchical_symbols;`, read in `lsp_initialize` (`:2059`), where the three capabilities are written (`:2115-2143`).
  - `lsp_request` (`:2159-2194`): `textDocument/hover`, `textDocument/definition`, `textDocument/typeDefinition`.
  - The header comment (`:1-96`) gains a paragraph walking a query: the place, the program that answers, still there, the answer.
- Modify `src/lsp.h`'s header (`:15-34`): what it answers.
- Modify `tests/runner.cpp`: `lsp_session_test` (`:6272-6291`) puts `@MODULES@` in place in `.in` and `.out`. The header's sessions paragraph (`:708-720`) and the sessions' comment (`:6121-6138`) say so. `LSP_INITIALIZE_RESULT` (`:6315-6319`) gains the three capabilities as the `.out` files do (Fact 8).
- Modify every `tests/lsp/session/*.out` holding `initialize`'s answer (Fact 8). Replace `,"workspace":{"workspaceFolders":` with `,"hoverProvider":true,"definitionProvider":true,"typeDefinitionProvider":true,"workspace":{"workspaceFolders":`, in one pass, for example `sed -i` over `git grep -l`.
- The unknown request of `unknown_methods.in`/`.out` (and its comment) and of `test_lsp_checks.cpp`'s `lsp_idle_holds_the_quit` becomes `textDocument/frob`, a method no issue plans: `textDocument/hover` is known now (Fact 8).
- Create `tests/lsp/session/navigation/main.rig` and `world.rig` (Fact 5), and the sessions below.
- Modify `tests/unit/test_lsp_navigation.cpp`.

**Interfaces** (`lsp.cpp`, static):
- `struct Lsp_Lookups { Array<Lsp_Disk_Text> disk; Array<Lsp_Answer_File> maps; };`, `lsp_lookups_free`.
  - `Lsp_Disk_Text` is `{key, text, hash, read}`.
  - `Lsp_Answer_File` is `{program, file, mapped, map}`: `Lsp_Mapped_File`'s, kept per answer and file.
- `static const Lsp_File_Map *lsp_lookup_map(Lsp_Server *, Lsp_Lookups *, const Program_Answer *, s32 file);`: null when stale. The pointer is into `maps`, which moves as it grows: valid until the next lookup, so whatever keeps a map copies it.
- `struct Lsp_Place { String path, key, uri, text; bool from_disk; s64 offset; };` and `static bool lsp_request_place(Lsp_Server *, String method, const Json *id, const Json *params, Lsp_Place *);`. False after it has answered: an error for bad params, `null` for no file.
- `struct Lsp_Found { const Program_Answer *answer; s32 file; Lsp_File_Map map; s64 offset; Lsp_Hit hit; };` (the map copied, as above) and `static bool lsp_find(Lsp_Server *, Lsp_Lookups *, const Lsp_Place *, bool touching, Lsp_Found *);` (Decision 2).
- `enum Lsp_Still { LSP_STILL_NAME, LSP_STILL_STRING, LSP_STILL_MAPS };`: what Decision 5 asks of a range, `MAPS` only that it maps (a comment, a symbol's whole range).
- `static bool lsp_location_now(Lsp_Server *, Lsp_Lookups *, const Program_Answer *, s32 file, s64 start, s64 end, Lsp_Still still, Lsp_Location *);`:
  - the range mapped forward and still there (Decision 5);
  - its URI by `lsp_uri_of`, its key the file's.
- `static void lsp_hover(...)`, `lsp_definition(...)`, `lsp_type_definition_request(...)`, each `(Lsp_Server *, const Json *id, const Json *params)`.

**Notation** for the sessions (the files hold them written out):
- `Q(N, METHOD, FILE, L, C)` is `{"jsonrpc":"2.0","id":N,"method":"textDocument/METHOD","params":{"textDocument":{"uri":"@SESSIONS@/FILE"},"position":{"line":L,"character":C}}}`.
- `A(N, X)` is `{"jsonrpc":"2.0","id":N,"result":X}`.
- `R(L1:C1-L2:C2)` is `{"start":{"line":L1,"character":C1},"end":{"line":L2,"character":C2}}`.
- `LOC(FILE, L1:C1-L2:C2)` is `{"uri":"@SESSIONS@/FILE","range":R(...)}`.
- `HM(V, RANGE)` is `{"contents":{"kind":"markdown","value":V},"range":R(RANGE)}`; `HP` the same with `plaintext`.
- `I(FOLDER[, CAPS[, OPTIONS]])` is #311's `I(FOLDER[, OPTIONS])` (its plan's Task 4 notation) with `"capabilities":CAPS` in place of `{}` when given. `N`, `W(N)`, `S`, `SR`, `X` and `R16` are #311's and the foundation's. `R16` now holds this task's capabilities.
- `MD` is `{"textDocument":{"hover":{"contentFormat":["markdown","plaintext"]}}}`.

- [ ] **Step 1: Write the failing tests.**
  - **Sessions** (folder `navigation/`). Each opens with `I(navigation, ...)`, `N` and `W(2)` → `R16`, `A(2, null)`, and ends with `S`, `X` → `SR`:
    - `hover`, `I(navigation, MD)`, each request → its answer:
      - `Q(3, hover, navigation/main.rig, 19, 10)` → `A(3, HM("```rig\nColor :: enum { RED; GREEN; }\n```\n\nA colour.", 19:7-19:12))`;
      - `Q(4, ..., 18, 10)` → Vec2's block and "A point\nin space.", range 18:9-18:13;
      - `Q(5, ..., 13, 11)` → "```rig\nv: Vec2\n```", 13:11-13:12;
      - `Q(6, ..., 19, 17)` → "```rig\nColor.GREEN\n```", 19:16-19:21;
      - `Q(7, ..., 21, 20)` → "```rig\nWorld\n```", 21:9-21:21 (on `)`: the call's type);
      - `Q(8, ..., 21, 12)` → "```rig\nmake_world :: () -> World\n```", 21:9-21:19 (no comment);
      - `Q(9, ..., 2, 0)` (an empty line), `Q(10, ..., 0, 10)` (the `#import` string), `Q(11, ..., 14, 5)` (`return`) → `A(N, null)` each.
    - `hover_plaintext`, `I(navigation)`: `Q(3, hover, ..., 18, 10)` → `A(3, HP("Vec2 :: struct { x: float32; y: float32; }\n\nA point\nin space.", 18:9-18:13))`.
    - `definition`, `I(navigation)`:
      - `Q(3, definition, ..., 18, 10)` → `A(3, LOC(navigation/main.rig, 8:0-8:4))`;
      - `Q(4, ..., 19, 17)` → GREEN, `4:21-4:26`;
      - `Q(5, ..., 21, 12)` → `LOC(navigation/world.rig, 3:0-3:10)`, a closed file;
      - `Q(6, ..., 22, 24)` → `LOC(navigation/world.rig, 1:18-1:22)`;
      - `Q(7, ..., 1, 8)` → `LOC(navigation/world.rig, 0:0-0:0)`;
      - `Q(8, ..., 0, 10)` → `{"uri":"@MODULES@/Basic/module.rig","range":R(0:0-0:0)}`;
      - `Q(9, ..., 8, 1)` → `LOC(navigation/main.rig, 8:0-8:4)` (its own name);
      - `Q(10, ..., 20, 15)` → `LOC(navigation/main.rig, 13:0-13:6)` (just past `length`);
      - `Q(11, ..., 14, 5)` → `A(11, null)`.
    - `type_definition`, `I(navigation)`:
      - `Q(3, typeDefinition, ..., 22, 21)` → `LOC(navigation/world.rig, 1:0-1:5)`;
      - `Q(4, ..., 19, 17)` → `LOC(navigation/main.rig, 4:0-4:5)`;
      - `Q(5, ..., 21, 20)` → World, as 3;
      - `Q(6, ..., 8, 1)` → `8:0-8:4`;
      - `Q(7, ..., 20, 5)` (`n`, a `float32`) → `null`.
    - `navigation_edits`, `I(navigation, {}, {"check":"onSave"})`, so no edit is checked:
      - didOpen `main.rig` v1 with the disk's text: nothing is checked, the programs read that text already;
      - didChange v2, an insert of `\n\n` at (0,0);
      - `Q(3, hover, ..., 20, 10)` → `A(3, HP("Vec2 :: struct { x: float32; y: float32; }\n\nA point\nin space.", 20:9-20:13))`, moved two lines;
      - `Q(4, hover, ..., 0, 0)` → `null` (typed since);
      - `Q(5, definition, ..., 22, 12)` → `LOC(navigation/main.rig, 15:0-15:6)`: `length`, its declaration moved too;
      - didChange v3, an insert of `x` at (22,15), just past `length` in `n := length(v);`;
      - `Q(6, definition, ..., 22, 12)` → `null` (`lengthx` is no longer the name);
      - `Q(7, definition, ..., 20, 10)` (`Vec2` in the literal) → `LOC(navigation/main.rig, 10:0-10:4)`: the rest of the line still answers.
  - **Unit tests** (`test_lsp_navigation.cpp`, the stand-in `index DIR`, indexes the tests write with their files' hashes, as #311's do):
    - `lsp_navigation_first_program_that_maps`:
      - `a.rig` and `b.rig` both `#load "w.rig"`, which declares `g` and calls it;
      - `a.json` lists `w.rig` with another text's hash, so it's stale; `b.json` with its own;
      - a hover on the call's `g`, in `w.rig`, answers from `b`'s index;
      - with `b.json`'s hash wrong too, `null`.
    - `lsp_navigation_through_edits`, Review Focus 1's cases, `check` `onSave`, the stand-in `index DIR 300`, from `CHECKS_MAIN` with `greet` written in `main`:
      - an insert at the name's start → `null`;
      - an insert after a line before it → the name moved;
      - a document opened after the check began with the index's text → answers.
    - `lsp_navigation_read_only`:
      - `main.json` lists `lib/x.rig`, `"project":false`, written on the disk by the test, with a declaration there and a reference from `main.rig`;
      - definition → `lsp_uri_from_path` of `lib/x.rig`, its range from the disk's text;
      - the disk rewritten with other bytes → `null`.
    - `lsp_navigation_before_any_answer`: the stand-in `sleep 2000`. A hover right after initialized → `null`, no waiting: the answer comes before the check's end.
    - `lsp_navigation_params`:
      - a hover with no `position` → `{"code":-32602,"message":"textDocument/hover's params need a textDocument with a uri and a position"}`;
      - on `untitled:x` → `null`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 1-8, 13-15).
- [ ] **Step 4: Both hosts' full commands.** Commit `Answer hover, definition and type definition in rig lsp`, push, Linux.

---

### Task 3: References and highlights across every program

**Files:**
- Modify `src/lsp.cpp`: `textDocument/references`, `textDocument/documentHighlight`; the two capabilities.
- Modify every `.out` with `initialize`'s answer, and `tests/runner.cpp`'s `LSP_INITIALIZE_RESULT`: `"typeDefinitionProvider":true,` becomes `"typeDefinitionProvider":true,"referencesProvider":true,"documentHighlightProvider":true,`.
- Create `tests/lsp/session/shared_names/` (Fact 6), the sessions below; modify `tests/unit/test_lsp_navigation.cpp`.

**Interfaces** (`lsp.cpp`, static; #315's rename builds on them):
- `struct Lsp_Declaration_Now { String key, path, name; s64 at; };`
- `static bool lsp_declaration_now(Lsp_Server *, Lsp_Lookups *, const Program_Answer *, s32 declaration, Lsp_Declaration_Now *);`
- `static s32 lsp_declaration_in(Lsp_Server *, Lsp_Lookups *, const Program_Answer *, const Lsp_Declaration_Now *, s32 *file);`: its id in another answer's index, or -1.
- `struct Lsp_Found_Reference { const Program_Answer *answer; s32 reference; s32 flags; Lsp_Location location; };`
- `static void lsp_references_everywhere(Lsp_Server *, Lsp_Lookups *, const Lsp_Declaration_Now *, Array<Lsp_Found_Reference> *);` (Decision 9, before joining). References turns them into locations and joins them; #315 will read `flags`.

- [ ] **Step 1: Write the failing tests.**
  - **Sessions.** `REF(N, FILE, L, C, INCL)` is `Q`'s message with method `textDocument/references` and `"context":{"includeDeclaration":INCL}` after `position`.
    - `references`, `I(navigation)`:
      - `REF(3, navigation/main.rig, 9, 4, true)` → `[LOC(main, 9:4-9:5), LOC(main, 14:13-14:14), LOC(main, 18:15-18:16)]`;
      - `REF(4, ..., 9, 4, false)` → the last two;
      - `REF(5, navigation/world.rig, 3, 21, true)` (a closed file) → `[LOC(world, 1:0-1:5), LOC(world, 3:20-3:25), LOC(world, 3:35-3:40)]`;
      - `REF(6, navigation/main.rig, 14, 5, true)` (`return`) → `null`.
    - `references_shared`, `I(shared_names)`. Two programs; `f`'s references are joined, each once:
      - `REF(3, shared_names/shared.rig, 1, 0, true)` → `[LOC(shared_names/a.rig, 1:13-1:14), LOC(shared_names/b.rig, 1:13-1:14), LOC(shared_names/shared.rig, 1:0-1:1)]`;
      - `REF(4, shared_names/a.rig, 1, 13, false)` → the first two.
    - `highlight`, `I(navigation)`:
      - `Q(3, documentHighlight, navigation/main.rig, 14, 11)` → `[{"range":R(13:11-13:12)},{"range":R(14:11-14:12)},{"range":R(14:17-14:18)}]`;
      - `Q(4, ..., 2, 0)` → `null`.
  - **Unit tests:**
    - `lsp_navigation_references_join`:
      - `a.json` and `b.json` both list `w.rig` (the same hash) with `g` at offset 0 and a reference in `w.rig` at 20;
      - `a.json` has a reference in `a.rig`, `b.json` in `b.rig`, one of them flag 1 (dependent);
      - references with the declaration → four locations, `a.rig`, `b.rig`, then `w.rig`'s two, sorted, each once; the dependent one is there.
    - `lsp_navigation_references_stale`:
      - as above, `check` `onSave`, but after the first checks `w.rig` is opened with the disk's text and edited (an insert before `g`); then `b.json` is rewritten for the edited text (its hash, `g` moved) and `b.rig` saved (`didSave`), which checks `b` alone (`lsp_did_save`). The stand-in's one `MS` can't put an edit between two programs' checks, and under `onType` the edit would check `a` again too;
      - `a`'s index holds the text before the edit and maps through it, `b`'s holds the text after;
      - both find `g`, at the same offset now;
      - a third program whose `w.rig` hash is neither's adds nothing.
    - `lsp_navigation_highlights_one_file`: a declaration with references in two files → only this file's, and the declaration when it's here.
    - `lsp_navigation_reads_each_file_once`: three programs, `main.rig`, `a.rig` and `b.rig`, none open. Each index lists the read-only `lib/x.rig` (on the disk, the index's hash), with a declaration in it and a reference to it from its own main file. References of the declaration, asked from `main.rig`, give the three references and grow `s->disk_reads` by 4: `lib/x.rig` once, and each main file once.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 9-10).
- [ ] **Step 4: Measure** (Review Focus 6), release build, Windows. A short script drives `rig lsp` over its stdin: initialize with a folder, initialized, `rig/idle`, then each request 20 times, timing request to answer.
  - **rig-json** (a copy): hover and definition on a name in `src/parse.rig`; references of the field `position` (81 places, Fact 7). Hover and definition must be under 10 ms each.
  - **Rig's repository** (a copy, without `exclude`, its `modules/` being rig's own: run the copy's own `bin/rig`): references of Basic's `print` from a file of `tests/run`. Under 100 ms.
  - Record the medians in the PR body against Fact 7.
- [ ] **Step 5: Both hosts' full commands.** Commit `Find references and highlights across every program in rig lsp`, push, Linux.

---

### Task 4: Document and workspace symbols

**Files:**
- Modify `src/lsp.cpp`: `textDocument/documentSymbol`, `workspace/symbol`; the two capabilities.
- Modify every `.out` with `initialize`'s answer, and `tests/runner.cpp`'s `LSP_INITIALIZE_RESULT`: `"documentHighlightProvider":true,` becomes `"documentHighlightProvider":true,"documentSymbolProvider":true,"workspaceSymbolProvider":true,`. Then `R16` is exactly:
  ```
  {"jsonrpc":"2.0","id":1,"result":{"capabilities":{"positionEncoding":"utf-16","textDocumentSync":{"openClose":true,"change":2,"save":{"includeText":false}},"hoverProvider":true,"definitionProvider":true,"typeDefinitionProvider":true,"referencesProvider":true,"documentHighlightProvider":true,"documentSymbolProvider":true,"workspaceSymbolProvider":true,"workspace":{"workspaceFolders":{"supported":true,"changeNotifications":true}}},"serverInfo":{"name":"rig lsp","version":"@VERSION@"}}}
  ```
- Create the sessions below; modify `tests/unit/test_lsp_navigation.cpp`.

- [ ] **Step 1: Write the failing tests.**
  - **Sessions.** `DS(N, FILE)` is `{"jsonrpc":"2.0","id":N,"method":"textDocument/documentSymbol","params":{"textDocument":{"uri":"@SESSIONS@/FILE"}}}`; `WS(N, Q)` is `{"jsonrpc":"2.0","id":N,"method":"workspace/symbol","params":{"query":"Q"}}`.
    - `document_symbols`, `I(navigation, {"textDocument":{"documentSymbol":{"hierarchicalDocumentSymbolSupport":true}}})`. `DS(3, navigation/main.rig)` → `A(3, [...])`, in order:
      - `Color`, kind 10, `range` 4:0-4:29, `selectionRange` 4:0-4:5, `children`:
        - `RED`, 22, 4:16-4:20 / 4:16-4:19;
        - `GREEN`, 22, 4:21-4:27 / 4:21-4:26;
      - `Vec2`, 23, 8:0-11:1 / 8:0-8:4, `children`:
        - `x`, 8, 9:4-9:15 / 9:4-9:5;
        - `y`, 8, 10:4-10:15 / 10:4-10:5;
      - `length`, 12, 13:0-15:1 / 13:0-13:6;
      - `main`, 12, 17:0-23:1 / 17:0-17:4.

      `DS(4, navigation/world.rig)` → `World`, 23, 1:0-1:30 / 1:0-1:5, `children` `size`, 8, 1:18-1:28 / 1:18-1:22; then `make_world`, 12, 3:0-3:54 / 3:0-3:10.
    - `document_symbols_flat`, `I(navigation)`: `DS(3, navigation/main.rig)` → the same eight as `SymbolInformation`s, each `location` its whole range in `navigation/main.rig`, the members with `"containerName":"Color"` or `"Vec2"`.
    - `workspace_symbols`, `I(shared_names)`:
      - `WS(3, )` → `[f (12, LOC(shared_names/shared.rig, 1:0-1:1)), main (12, LOC(shared_names/a.rig, 1:0-1:4)), main (12, LOC(shared_names/b.rig, 1:0-1:4))]`: `f` once though both programs hold it;
      - `WS(4, MN)` → the two `main`s;
      - `WS(5, zz)` → `[]`.
    - `workspace_symbols_project`, `I(navigation)`:
      - `WS(3, vec)` → `[Vec2 (23, LOC(navigation/main.rig, 8:0-8:4))]`;
      - `WS(4, print)` → `[]`: Basic's `print` is in the index, read-only, and left out.
  - **Unit tests:**
    - `lsp_navigation_symbols_through_edits`: `onSave`. An insert inside `main`'s body leaves it, its range grown. An edit that cuts its name leaves it out.
    - `lsp_navigation_symbols_stale_first`: the first program stale for the file, the second answers.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 11-12).
- [ ] **Step 4: Both hosts' full commands.** Commit `Give rig lsp's document and workspace symbols`, push, Linux.

---

### Task 5: The spec, the docs and the VS Code check

**Files:**
- Modify `docs/rig-spec.md` 10.1, `rig lsp`'s paragraph (`:5976`).
- Modify `CONTRIBUTING.md`: the sessions bullet (`:124`), `@MODULES@`.
- Modify `README.md:177`, `site/features.md:101`, `site/install.md:238` and `editors/vscode/README.md:9`: the extension shows hover, definitions, references and the outline from `rig lsp`, one phrase each.
- Modify `editors/vscode/test/check.js`:
  - `runServer` (`:6018-6121`) resolves with `capabilities` too, `initialize`'s answer's;
  - one check, below.

- [ ] **Step 1: The VS Code check** (Windows; skipped without a built rig, as its neighbours): `rig lsp, started as the extension starts it, offers hover, definitions, references and symbols`. On `serverFolder`, `runServer(dir)`'s `capabilities` has `hoverProvider`, `definitionProvider`, `typeDefinitionProvider`, `referencesProvider`, `documentHighlightProvider`, `documentSymbolProvider` and `workspaceSymbolProvider` each `true`. vscode-languageclient turns on a feature for each (#312's Notes).
- [ ] **Step 2: The spec.** In `:5976`, "It doesn't yet answer questions about the code." becomes:
  > It answers questions about the code from each program's last check, the positions mapped through the edits made since, never waiting for a check: a position in text typed since, or a name edited since, has no answer until the next. Hover shows a name's declaration, as one line of Rig, and the comment of `//` lines right above it; on a call or a member, away from its names, the expression's type. Go to definition goes from a name to its declaration, from a named import's name to its module's `module.rig`, and from a `#load`'s or an `#import`'s string to the file it names; go to type definition from a name to its type's struct, union or enum, from an enum's member to its enum. Find references lists a declaration's uses in every program that reads its file, each place once; document highlights, its uses in the file. A file's symbols are its top-level declarations, with struct and union fields and enum members under theirs; the workspace's symbols are the project's top-level declarations whose names hold the query's letters in order, in any case. A name in a generic's body whose meaning depends on its type parameters means what it means in the generic's first instance. Nothing is known of a name in an `#if` branch not taken, of a built-in name, or of a local inside a library's or rig's own module's procedure.
- [ ] **Step 3: CONTRIBUTING.** The sessions bullet gains `@MODULES@`, the `file:` URI of rig's own `modules/`.
- [ ] **Step 4: Both hosts' full commands.** Commit `Describe rig lsp's navigation in the spec, docs and VS Code checks`, push, Linux.
- [ ] **Step 5: By hand,** on both systems, with a release build. Open the rig-json checkout as the workspace, in VS Code on Windows and with the Task 3 script on Linux. Try each request on:
  - a field of `src/value.rig` used in `tests/`;
  - a call of Basic's `print`;
  - the `#import "json"` of `tests/main.rig`.

  Check that references of the field come from both programs, once each. In VS Code, also check the outline of `src/parse.rig`, Ctrl+T `jv` finding `Json_Value`, and hover's Markdown block. Record what was done in the PR body.

## Notes

- **For #314 and #315.**
  - **The place.** `lsp_request_place` and `lsp_find` give the answering program's index, the file and the offset in the index's text. Completion reads `scopes` there (with `touching`, to find the word being typed), and signature help reads `calls`.
  - **Rename** uses `lsp_references_everywhere`. Its `flags` say which references are dependent, for the refusal (#321's Notes: matched by name, not id). Every location it gives is already still there (Decision 5), and a stale program is one whose index is older than the edits: the rename waits for it (design).
  - **`lsp_edits_untouched`** tells a range a check hasn't seen since it was edited, which rename must refuse.
  - **`Lsp_Lookups`** belongs to one request. A request that waits (#315) makes a new one when it's answered.
- **Not done, and why.**
  - **Hover on a `#load`'s or an `#import`'s string** could show the file's path, for a library's in the cache; the design doesn't ask it.
  - **Hover on a call of a generic** shows the generic's own signature (its declaration). The instance's result type is in `types`, on the call's parentheses.
  - **Highlights' kinds** (read or write) need the index to say which a reference is.
  - **Built-in names** have nothing to show.
- **The design's "nested procedures as children"** waits for procedures in bodies, which the language doesn't have yet (Fact 3).

## Questions for the maintainer

None. Each choice the design leaves open is settled above from its text and the probes:
- **A named import's definition** goes to its module (Decision 7), as design section 2 links it.
- **The expression hover** shows the type alone (Decision 6).
- **Workspace symbols** stay the project's (Decision 12).
- **Queries never wait** for a check (Decision 2), as section 4 says.
