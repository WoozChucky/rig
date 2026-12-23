# rig lsp's rename: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #315 (design section 5, Rename). `rig lsp` answers:
- `textDocument/prepareRename`: on a name the project owns, the name's range and the name as placeholder; on a name it refuses, an error whose message the editor shows at once (`'print' is Basic's; only the project's own names can be renamed`); off a name, `null`;
- `textDocument/rename`: a `WorkspaceEdit` that renames the declaration and every reference to it, in every program that reads its file, in open and unopened files, each place once; or an error saying why it won't: the new name isn't one, it would clash or change what another name means, the name is written where no check knows what it means (an `#if` branch not checked here, a file no check reads, a generic's body with no instance), or a reference reaches it through a generic's body with a meaning that depends on the instance.

Both wait until every program that reads the place's file has been checked since the last edit, as design section 5 says ("the rename waits for the checks, up to the time limit"): rename is the server's first request that waits. Its answer is then computed on indexes that hold the texts now, so no offset is mapped through edits.

What can be renamed: locals, parameters (`$T` too), fields, enum and union members, and the project's top-level declarations (procedures, structs, unions, enums, constants and aliases, globals, named imports, `#library` names). Comments and strings are never edited.

**Architecture:**
- **Nothing in `rig lsp-check` or its index changes** (Fact 4): every reference is there (struct literals' field names, `using` fields reached by name, enum members after a bare `.`, a written type's module), with dependent ones flagged, every declaration with its scope, the scopes, the `#if` branches and generic bodies never checked, the files only those load, and each top-level declaration's visibility.
- **Two small additions to what exists** (Task 1): `lsp_tokens` (the whole text lexed by Rig's lexer, factored out of `lsp_before`) and `lsp_visible_named` (the walk of `lsp_visible_names` for chosen names, every declaration of them, nearest first, none hidden); `checks_state` in the scheduler.
- **One index, pure** (Tasks 2-3, new `src/lsp_rename.h`/`.cpp`): what the place is and whether it may be renamed; where the declaration's name can mean it (its region); where the old name is written that the index can't vouch for (findings); whether the new name is a name, and whether it clashes; the messages; the `WorkspaceEdit`'s JSON. Nothing there knows the server.
- **The server** (Tasks 4-5, `src/lsp.cpp`): the requests that wait (a list of them, answered after events, cancelled by `$/cancelRequest`, refused at a deadline); the freshness of each program; the join over every program; the project files no check read (a walk of the declaration's project); the answers.
- **Six tasks**, each a commit run on both systems:
  1. tokens, named visible names, a program's check state;
  2. the place and the old name in one index;
  3. the new name and the edits' JSON;
  4. the requests: waiting, `prepareRename`, `rename`, capabilities;
  5. files no check read;
  6. the spec, the docs and the VS Code check.

**Tech Stack:** C++ (unity build), `lexer.h` (`lex`), `json.h`, `lsp_text.h`, `lsp_index.h`, `lsp_navigation.h`, `lsp_completion.h`, `lsp_checks.h`, `lsp_programs.h` (`scan_folders`, `lsp_glob_match`), `lsp.h`; unit tests (new `tests/unit/test_lsp_rename.cpp`, indexes made in-process by `test_lsp_check.cpp`'s `lsp_check_index_of`; #311's `Checks_Test` and its stand-in child for the server); the runner's sessions (`tests/lsp/session/`); `editors/vscode/test/check.js` (Windows only); Markdown spec and docs.

**Spec:**
- GitHub issue #315 (`gh issue view 315 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`:
  - section 5, Rename (the refusals and their messages, the wait);
  - section 4 ("references and rename join every program's index", Checking, Between checks);
  - section 3 (`references` with `instance_dependent`, `unchecked`, `files`' `project`);
  - "Settled after a builder's read": rename covers every program a file is in, refuses for code not checked here, refuses through a generic's dependent names.
- Plans' notes:
  - #321's `2026-12-11-lsp-check.md`, Notes ("Renaming (#315) refuses where...", "Dependent references (#315) ... matched by their name");
  - #311's `2026-12-15-lsp-diagnostics.md`, Notes, "For #313-#315" ("#315's rename, the first request that waits, adds the list of waiting requests and `$/cancelRequest`'s -32800");
  - #312's `2026-12-16-vscode-on-rig-lsp.md`, Notes, "For #313-#315" (the client registers rename with `prepareRename` when the server announces it);
  - #313's `2026-12-17-lsp-navigation.md`, Notes, "For #314 and #315" (`lsp_references_everywhere`, `lsp_edits_untouched`, `Lsp_Lookups` per request);
  - #314's `2026-12-18-lsp-completion.md`, Notes, "For #315 (rename)" (implicit names are no declarations; rename refuses a place in text typed since).
- `docs/rig-spec.md` 2.5 (`:127-141`, the predeclared names), 4.6-4.7 (`:2187-2228`, one set of names per scope, hiding), 3.21 (`using`), 7.6 (`:3609`, a `#foreign` procedure's C name), 10.1's `rig lsp` paragraph (`:5976`), which Task 6 extends.

## Global Constraints

- **Base:** `main` at `f2a6a9d3`. Every line number below was checked there.
  - Branch `issue/315-lsp-rename`, worktree `C:\dev\rig-wt\315` (WSL: `~/rig-wt/315`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-18-lsp-rename.md`.
- **Unchanged:**
  - `rig build`'s output, byte for byte; every other command; `rig lsp-check`'s index, every key.
  - What #313 and #314 answer and what `rig lsp` publishes. `lsp_visible_names` keeps its signature and answers (Task 1 only shares its walk).
  - The VS Code extension's code (`extension.js`): `vscode-languageclient` registers rename with `prepareRename` from the capability (Fact 10). Only `test/check.js` and `README.md` change.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec. The README stays one line per feature; details go on `site/features.md`.
  - Comments follow the files' style: what the code does and why, edge cases included. The new header opens with what the file is for, as `lsp_navigation.h` and `lsp_completion.h` do.
  - C-style C++, no STL, no exceptions; allocation through `base.h`'s arenas, `Array` and `Table`.
- **Release notes:** a list in the PR body under `## Added`:
  - `rig lsp` renames a local, a parameter, a field, an enum member or any of the project's own declarations across every program that reads it, open files and closed ones alike, after the checks of the latest edits; and says why when it won't: a library's or Rig's own name, a new name that clashes or would change what another name means, a name written in an `#if` branch or a file no check here reads, or one reached through a generic's body (#315).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-315` on Windows, `~/rig-scratch/cache-315` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\315`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\315\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-315"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
    While working on a task, run its own tests first: `.\bin\unit-tests.exe FILTER` runs the tests whose name or file holds FILTER, and `.\bin\run-tests.exe --only TEXT` the tests whose name holds TEXT (`--only "lsp session tests/lsp/session/rename"`). The full suites run at each task's end.
  - **Linux** (WSL, `~/rig-wt/315`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/315 issue/315-lsp-rename`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/315 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-315
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
    `node editors/vscode/test/check.js` runs on Windows only (the extension's packages are installed there). `RIG_VSCODE_RIG_TESTS=required` needs `npm ci` in the worktree's `editors/vscode` first.
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\315\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.in`, `.out` and `.rig` files are LF (`.gitattributes`: `* text=auto eol=lf`).
  - The machine is short of memory: one build or one suite at a time, across both systems.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #315` and the `## Added` list.
  - Label `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `f2a6a9d3`, 2026-12-18)

The probes used `rig.exe` built at `f2a6a9d3` (release), in a scratch copy of the tree with `modules/`, a copy of rig-json, and Python over the indexes `rig lsp-check` wrote, on Windows. Nothing of it is in the repository.

1. **What the server has** (`src/lsp.cpp`):
   - `Lsp_Server` (`:392-494`): `idle_id`/`idle_arena`/`held` (`:405-411`), the barrier `rig/idle` keeps; `settings.check_timeout`, `check_delay`, `check`, `exclude` (`Lsp_Settings`, `:316-331`); `workspace` with `places`, `cache`, `projects`; `checks`; `answers`; `scanning`; `workspace_ready`. Error codes `:496-500` (`LSP_INVALID_PARAMS` -32602 among them; no -32800 or -32803 yet).
   - `lsp_checking` (`:862`), `lsp_request_checks(s, ids, due, first_rank)` (`:878`), `lsp_programs_of` (`:896`).
   - `Lsp_Lookups` (`:1654`), `lsp_disk_text` (`:1671`), `lsp_lookup_map` (`:1732`), `lsp_uri_of(s, key, path, &uri, &version)` (`:1786`), giving an open document's version.
   - `lsp_request_place` (`:2375`) and `lsp_request_text` (`:2347`); `lsp_still_there` (`:2431`); `Lsp_Found_Place` (`:2467`), `Lsp_Finder` (`:2478`), `lsp_find_in` (`:2503`), `lsp_find_next` (`:2553`, the checked program first, an `#if` branch not taken last); `lsp_text_now` (`:2576`), `lsp_location_now` (`:2597`).
   - `Lsp_Declaration_Now` (`:2799`), `lsp_declaration_now` (`:2808`), `lsp_declaration_in` (`:2826`), `Lsp_Found_Reference` (`:2846`, with `flags`), `lsp_references_everywhere` (`:2863`), `lsp_references` (`:2917`).
   - `lsp_initialize` (`:3794`): the client's capabilities read at `:3799-3840`; the providers written from `:3891`, `inlayHintProvider` at `:3934` just before `workspace` (`:3936`).
   - `lsp_request` (`:3962-4019`; rig/idle's id copied at `:3986-3992`); `lsp_notification` (`:4370-4399`), whose closing comment (`:4394-4398`) says `$/cancelRequest` is dropped because no request waits.
   - The loop: `lsp_idle` (`:4456`), `lsp_held_kind` (`:4464`), `lsp_answer_idle` (`:4484`), `lsp_loop` (`:4573-4611`), whose wait (`:4583-4590`) wakes for the queue or `checks_next_wake` only.
   - Headers: `lsp.h:49-50` ends "Rename is to come (issue #315)"; `lsp.cpp`'s header (`:1-188`) has a paragraph per kind of request.
2. **What references (#313) does** (`lsp_references_everywhere`, `:2863-2886`): for each program with an answer, `lsp_declaration_in` finds the declaration by its file's key and its name's offset now, then every reference to that id, each mapped forward and still there; a stale program gives none. For rename that is incomplete in four ways: a stale program's references are silently missing (rename must wait instead); dependent references link only their first instance's declaration (Fact 5); names in code no check saw (`#if` branches, generic bodies with no instance, files no program read) aren't references at all; and nothing says whether a new name clashes.
3. **The scheduler** (`src/lsp_checks.h`): `Program_Check.state` (`CHECK_IDLE`, `CHECK_WAITING`, `CHECK_RUNNING`), `checks_idle` (`:106`); nothing tells one program's state.
4. **The index has what rename reads** (`src/lsp_check.h`, `src/lsp_index.h`; probed on the fixture of Task 2, Decision 15):
   - **References** (`lsp_check.h:189-202`, `lsp_index.h:138-143`): a struct literal's field name (`Ship.{speed = 2}`), a field reached through `using` by name (`id` in `steer`, `using s: *Ship`) and as `ship.id`, `.FAST`, `Mode.SLOW`, a written type and its module (`J.Value`), a `#foreign`'s library. Dependent ones have flag 1. A declaration's own name is none. Rig has no named arguments (`lsp_check.h:214`).
   - **Unchecked** (`lsp_check.h:234-250`, `lsp_index.h:199-209`): `"if"` ranges (a branch not taken; a top-level branch's declarations are still declared, `names.h:104-117`), `"generic"` ranges (a generic procedure's body with no instance: a name that depends on `$T` links nothing; one that doesn't is linked by the shadow), and `unchecked_files` (path and hash).
   - **Scopes and visibility:** every local, parameter (but one of a procedure with no body, `#foreign`'s, and a generic struct's: scope -1), local constant and enum member has its scope; each top-level declaration its `visibility`; each file its module and imports (`lsp_check.h:115-133`). A scope's names are visible from `from`: a statement's declarations from its end (`x := x + 1;` reads the outer `x`).
   - **Read-only files** (`lsp_check.h:99-111`): `project` false for Preload's, Basic's, a library's files; lean (no scopes, no unchecked ranges), but their references, dependent ones included, are kept.
   - **A `#foreign` procedure's display** ends in `#foreign LIB` with no C name, or `#foreign LIB "c_name"` (`puts :: (s: *u8) -> s32 #foreign libc`, probed).
5. **Dependent references, probed.** `getx :: (v: $T) -> int { return v.x; }` called with a `V` then a `W`: `v.x` links `V.x` alone, flag 1; `W.x` has no reference there. rig-json's test program has 30 dependent references, all in Basic's `table.rig` (the `Table` generic's own `Slot` fields `value`, `state`, `hash`, `key` and members `USED`, `EMPTY`, `REMOVED`), none in the project. rig-json's project declares three fields named `value` (`src/value.rig`, `src/write.rig`, `tests/parse.rig`): matching dependent references by name in Basic's code too would refuse renaming each of them (so they match by name in the project's files only: Settled by the maintainer, 2).
6. **The language's rules rename must keep** (spec 4.6-4.7, `checker.cpp:1197-1220`, `:831-869`; probed):
   - one block may not declare a name twice; an inner block may hide an outer one, or the top level's; a procedure's parameters are in its body's block;
   - a scope's top level is one set of names across its files, its `#scope_file` names included; names of two scopes never clash; the file's names, then its scope's, then its imports' public names (two imports' of one name: `'Color' is both raylib's ... and paint's`, an error at the use), then Preload's;
   - the predeclared `OS`, `Operating_System` and the nine `array_*` procedures, and Preload's public names, can't be taken by a top-level declaration (`d.rig`: `'Allocator' is already declared at .../Preload/module.rig:65:1`); a local may hide them;
   - a built-in type's name may be declared at the top level (`int :: 3;` checks) and as a local (`int := 3; x: int = 2;` checks): a written type looks it up apart; `Type` too (spec 2.5);
   - a type is looked up as a value is: a local `Vec` hides the struct `Vec` (`v: Vec;` is `'Vec' is not a type`);
   - fields and parameters take `using` (spec 3.21); locals don't.
7. **rig-json** (a copy; its `utf8` fetched into a scratch cache), one run each, on a loaded machine:
   - `tests/main.rig` (test mode): index 584,550 bytes, 41 files (13 the project's), 1,568 declarations, 6,802 references, one `"if"` range (`tests/locale.rig`'s `#if OS == .WINDOWS { LC_NUMERIC :: 4; ... } else { ... }`), no unchecked files; `rig lsp-check` 145 ms. `module.rig` (module mode): 428,478 bytes, 34 files, 1,250 declarations, 5,010 references; 70 ms.
   - The project's text: 3,277 lines, 137 KB.
   - The old name's rules (Decision 3), in Python over both indexes: of 915 project declarations, 911 pass; 4 are refused, `LC_NUMERIC` and `COMMA_LOCALES` in each branch of `tests/locale.rig`'s `#if`, as the design intends. The most referenced: `expect_error` 127 places, `position` 81, `json_free` 62, `Json_Value` 61. Python took 0.5 s for all 915; C does one declaration a request.
8. **Rig's repository** (#313's Fact 7 and new probes): 303 programs of `tests/run` hold 293,202 references; scanning all for one declaration's took 18.5 ms. Reading every `.rig` file under `tests/` (902 files, 1.2 MB) took 96 ms, `tests/run`'s alone (331) 21 ms (Python, warm). With `rig.exclude` `["tests/**","examples/**"]` (`.vscode/settings.json`) an opened test is a program checked alone (`Lsp_Program.alone`), and its project, with no `rig.lock` above it, is its own directory (`project_find`, `load.h:338-348`).
9. **The lexer** (`lexer.h:180`, `lex(Diagnostics *, s32 file, Arena *)`): `lsp_before` (`lsp_completion.cpp:89-151`) lexes a text and makes each token's offset from its `Position` by Rig's lines (`:108-130`), brackets matched by `lsp_match_brackets`. Keywords: `lexer.cpp:131-139` (21). Predeclared: `types.cpp:75-79` `NAMED_TYPES` (with `float` and `Type`), `checker.cpp:5487` `PREDECLARED_CONSTANTS` (`OS`), `OPERATING_SYSTEM`, `:5524` `BUILTIN_PROCEDURES`, and `size_of`, `type_info`, `it`, `it_index` (spec 2.5).
10. **VS Code** (`editors/vscode/node_modules/vscode-languageclient` 12.0.0, `lib/common/rename.js`):
    - `prepareRename` (`:101-135`): a Range or `{range, placeholder}` opens the rename box; `null` rejects with "The element can't be renamed."; an error's message is thrown as the rejection, which VS Code shows at the cursor.
    - `rename` (`:69-93`): an error goes to `handleFailedRequest(..., showNotification false)` (`client.js:1862-1894`), which logs it and rethrows: VS Code shows its message at the cursor. `-32800` (cancelled) with the token cancelled is quiet; `-32801` (content modified) returns `null`, silently, so rename's refusals use `-32803` (RequestFailed). A `documentChanges` edit whose version no longer matches is refused by `validateWorkspaceEdit` ("The rename edit returned from the server is not valid anymore").
    - The capability: `renameProvider: true` registers rename without `prepareRename`; `{prepareProvider: true}` with it.
11. **The tests' pins of `initialize`'s answer:** 44 `tests/lsp/session/*.out` files and `tests/runner.cpp`'s `LSP_INITIALIZE_RESULT` (`:6485-6492`) hold `"inlayHintProvider":true,"workspace":` once; `editors/vscode/test/check.js:6236-6262` checks the providers.
12. **The unity builds:** `src/all.cpp:91-92` includes `lsp_completion.cpp` then `lsp.cpp`; `tests/unit/unit.cpp:1264-1265` includes `test_lsp_completion.cpp` then `test_lsp_check.cpp`, whose `lsp_check_index_of(a, main, mode)` (`test_lsp_check.cpp:178-223`) checks a program in-process and gives its index's JSON, and `index_test_directory`, `index_test_file` (`:156-171`) write programs under `.build/tests/lsp_check/`.

## Decisions

1. **What the place is** (both requests; `lsp_find_next`'s order, so a program that checked the place answers before one whose `#if` branch there it didn't take).
   - A reference or a declaration's own name (`lsp_index_at`, `touching`, as references): its declaration, D.
   - An identifier the index links to nothing that is predeclared (Fact 9's names, `it` and `it_index` among them): refused, `'it' is predeclared; only the project's own names can be renamed`.
   - A name in an `#if` branch no program checked: refused, Decision 3's message.
   - Anything else (a keyword, a string, a number, white space, an unresolved name): `null`.
   - D in a read-only file: refused, `'print' is Basic's; only the project's own names can be renamed`, the owner being its file's module's name (`files[f].module` → `modules[m].name`: `Basic`, `Preload`, `json`), and `'x' is a library's; ...` when that name is empty.
   - D the program's `main` (a top-level procedure named `main` in module 0): `'main' is where the program starts; it can't be renamed`. A rename to `main` of a top-level declaration of module 0 is refused the same way (it would make one).
   - D a `#foreign` procedure whose display has no C name after the library (Fact 4): `'puts' is also its C function's name; write that after its library, #foreign libc "puts", to rename it`. (`#c_call` procedures are Rig's; their names are free.)
   - D declared in an `#if` branch every program that reads its file left unchecked: `'limit' is declared in an #if branch not checked here`.
2. **D's region**, where its name can mean it:
   - a local, a parameter with a scope, a local constant: its scope's range from its `from` (a parameter from the scope's start), in its file alone;
   - a parameter with no scope (a `#foreign` procedure's, a generic struct's): the range of the top-level declaration that holds it;
   - anything else (top-level declarations, fields, enum members): every project file of every program that knows D.
3. **The old name's findings** (N-independent; `prepareRename` and `rename`). In D's region, each identifier token of the old name O (Rig's lexer: never in a comment or a string), classed by the tokens around it: a **member** (after `.`), a **field name** (before `=`, inside a `.{`), or a **name**. For a local, a parameter or a local constant only names count. A token is a finding when the index can't vouch for it:
   - in an `"if"` range: `'limit' is also written at main.rig:32, in an #if branch not checked here`;
   - in a `"generic"` range with no reference at it: `'speed' is used in generic 'never' at main.rig:27, which no call instantiates, so what it names there isn't known; rename it by hand`;
   - a name with no reference at it and no declaration's own name there (`lsp_declaration_named`: a declaration's own name is no reference, Fact 4, so D's own and every other declaration of O would otherwise be findings), in checked code, where D is visible (`lsp_visible_named`): `'count' is also written at main.rig:12, where the last check couldn't tell what it names` (a broken statement, which recovery dropped);
   - a member or a field name outside those ranges with no reference, or a name where D isn't visible: nothing (a built-in member, `a.count` of an array, or an error the program shows).

   A finding is dropped when another program that holds the file vouches for the place: it has a reference there, or, for an `"if"` one, the place is outside its `"if"` ranges (`lsp_rename_settles`). And every **dependent reference** to D, and every dependent reference in a project file whose text is O (a member one only when D is a field or a member), is refused: `'id' is used in generic 'getid' at main.rig:25, where what it names depends on the instance; rename it by hand` (the wording and the project-files-only match as Settled by the maintainer, 1 and 2: a read-only file's dependent references count only when linked to D). The generic is the top-level declaration holding the place.
4. **Files no check read** (Task 5). For D outside a local's region (Decision 2's third case): every `.rig` file of D's project (its `Scanned_File.project`, else `project_find` of its path), as the scan walks a folder (`scan_folders` with no exclude: no dot directories, vendored libraries, rig's module places or the cache), that no program's index lists. Each one's text (the open document's, else the disk's) holding O as an identifier token is a finding:
   - in some program's `unchecked_files`: Decision 3's `#if` message (design: "or a file only such a branch loads");
   - one only a reader's `#if` branch not taken loads (a program that reads D's file: one of its `unchecked_files`, or of its closure as the scan has it, that no reader's index lists), walked or not, as the projects of readers' main files are walked too and such a file may be outside them (`#load "../plat/linux.rig";`) or in a dot directory: Decision 3's `#if` message as well;
   - one an exclude glob matches (`lsp_glob_match`, relative to its workspace folder): `'count' is also written at tests/parse.rig:12, in a file the exclude setting leaves out`;
   - any other (under no workspace folder, or no program's though scanned): `'count' is also written at old/main.rig:3, in a file no program here reads`.

   The new name N is looked for the same way (Decision 6). A walk that stops at `SCAN_MAX_FILES` refuses: `rename can't read every .rig file of PROJECT (more than 10000)`.
5. **The new name** (`rename` only, at once, before any wait):
   - not an identifier (spec 2.5): `'2x' isn't a name: a name is ASCII letters, digits and '_', not starting with a digit`;
   - a keyword (Fact 9): `'if' is a keyword`;
   - predeclared (Fact 9's names, built-in types, `Type`, `size_of`, `type_info`, `it`, `it_index`, `OS`, `Operating_System`, the `array_*` procedures): `'int' is predeclared`. This is stricter than the language (Fact 6: a local may hide them, a top-level built-in type's name is allowed) and settles what a written type means without modelling the checker's separate lookup;
   - the old name itself: an empty edit (`{"changes":{}}`, or `{"documentChanges":[]}`).
6. **Clashes**, in each program that knows D, in this order:
   - **Same scope** (`'steps' is already declared in this scope, at main.rig:16`): a declaration named N in D's scope (any `from`; a scope's implicit names too); for a top-level D, any top-level declaration named N of its module, in any file, any visibility, or a public one of Preload's (a top-level `#if` branch not taken is Decision 4/3's finding instead); for a parameter with no scope, a parameter or field named N inside its owner.
   - **Members** (`'id' is already a field of Ship, at main.rig:8`, `'SLOW' is already a member of Mode, at main.rig:6`): for a field, every struct or union whose members reach D's owner through `using` fields, at any depth, D's owner included, has no member named N at any depth (an anonymous member's fields are its container's, Fact 4); for an enum member, its enum has none.
   - **N in code no check knows**: Decision 3's `"if"` and unread-file findings for N, in D's region.
   - **Hidden** (`'total' at main.rig:20 would then name the 'speed' declared at main.rig:19`, or `... would then name Basic's 'print'`): at each reference to D that is a name, `lsp_visible_named(x, file, at, [O, N])`; a declaration named N other than D that comes before D.
   - **Hides** (`'total' at main.rig:20 would then name the renamed 'speed', not the 'total' declared at main.rig:17`, `... not Basic's 'print'`, or `... would then name the renamed 'ship'` for an N that names nothing now): at each identifier token N in D's region that is a name and no declaration's own, D comes before the first declaration named N there.
   - **Both** (`'x' at main.rig:3 would then be both a's and b's 'y'`): Hidden's or Hides' two are each another imported module's public name (`LSP_TIER_IMPORTED`), which the checker refuses as ambiguous; or two fields that one scope's `using` parameters bring at one depth (spec 3.21, `'x' at main.rig:3 would then be both B's and A's 'x'`): the hit's `owner` is the other field's struct, and the server names the renamed field's by `lsp_field_owner` (`renamed_owner`).
   - A type or constant parameter (`$T`, `$N: int`) and a generic struct's parameter are visible through the whole procedure or struct that has it, its signature, `#modify` block and fields too, which its scope doesn't hold: Hidden and Hides read it there, after the blocks and the using parameters' fields (spec 4.7).
   - Members and field names (Decision 3's classes) are left to the member rule: they aren't looked up by scope.
7. **Freshness and the wait** (design section 5: "the rename waits for the checks, up to the time limit").
   - **Settled:** no scan runs and the workspace is ready, and every program of the place's file (`lsp_programs_of`) is `CHECK_IDLE` (`checks_state`). Only then is the place read; when D's file is another, its programs must be idle too, else the wait goes on.
   - **Fresh:** a program is, when it has an answer with an index that was loaded and every project file of that index maps with no edits (`lsp_lookup_map` holds the file's text now, `count == 0`). Every program that lists D's file must be fresh.
   - **Asking:** a program that isn't (check `onSave` with unsaved edits, `off` never), the first time, gets a check asked for now, rank 0 (`lsp_request_checks`); the request waits again. A second time, or with checking off, it is refused: `rename can't know a.rig's program's uses of 'size': its last check didn't answer`, `...: it couldn't be loaded`, or `rename reads the last checks, and checking is off`.
   - **Deadline:** the request's arrival plus `checkDelay` plus `checkTimeout` (none when `checkTimeout` is 0): `rename waited 10 s for the checks of shared.rig's programs; try again once they've ended`, the seconds being the wait, `checkDelay` plus `checkTimeout`, as `lsp_seconds` writes them (10.15 s at the defaults; the example's 10 s is a `checkDelay` of 0).
   - **The document changed** (its version) while the request waited: `a.rig changed while rename waited for its checks; try again`.
   - **Cancelled** (`$/cancelRequest` with its id): error `-32800`, `the rename was cancelled`. **Shutdown** answers each that waits so first.
   - Each waiting request keeps a copy of its id (as `rig/idle`'s, `:3986-3992`), its method, uri, position, newName, its document's version, its deadline and whether it asked for checks. The loop answers those that settle after each event, before `rig/idle`'s answer, and wakes at the earliest deadline.
   - A request that settles at once is answered at once: a session after `rig/idle` never waits.
8. **`prepareRename`'s answer:** `{"range":R,"placeholder":NAME}`, R the name at the place (the reference's or the declaration's own, in the text now), NAME as written; Decisions 1 and 3-4's refusals as errors `-32803`; `null` per Decision 1.
9. **`rename`'s answer:** a `WorkspaceEdit` replacing D's name and every reference to it from every fresh program, with N.
   - **Places:** D's own name and its references; each checked, before anything is sent, to hold O exactly as a whole name in the text now (`lsp_whole_name`), else refused `'size' at a.rig:2 isn't where the last check saw it; try again after the next check`.
   - **Joined:** by file key, then start; the same place once; two places that overlap but differ refuse the same way.
   - **Shape:** with `workspace.workspaceEdit.documentChanges` from the client, `{"documentChanges":[{"textDocument":{"uri":U,"version":V},"edits":[{"range":R,"newText":N},...]},...]}`, V an open document's version, else `null`; otherwise `{"changes":{U:[...],...}}`. Files in key order, edits by start. URIs as `lsp_uri_of` gives them.
   - **Errors:** params with no textDocument's uri, position or string newName: `-32602` `textDocument/rename's params need a textDocument with a uri, a position and a newName`; refusals `-32803`.
10. **Messages:** Decisions 1, 3-7, 9's texts exactly. A place is `FILE:LINE`, the design's form: FILE relative to the workspace folder holding it, `/` between names, else the absolute path as the index has it; LINE 1-based. A read-only other is `Basic's 'print'`, a project one `the 'total' declared at main.rig:17`.
11. **Capabilities:** `"renameProvider":{"prepareProvider":true}` when the client sets `textDocument.rename.prepareSupport`, else `"renameProvider":true`, after `inlayHintProvider`. The client's `workspace.workspaceEdit.documentChanges` is read too. Codes: `LSP_REQUEST_CANCELLED = -32800`, `LSP_REQUEST_FAILED = -32803`.
12. **Comments and strings** are never edited: a declaration's `//` comment naming it, `#load "size.rig"`, a `print("size")` stay as written (the design lists only references).
13. **Cost:** the walk and the lexing run on the main thread, once per request. Budget: under 50 ms from settled to answered for rig-json's `expect_error` (127 places); under 300 ms in Rig's repository with `exclude` for a top-level name of a `tests/run` file (Fact 8's walk). Task 4 Step 5 and Task 5 Step 4 measure.
14. **Where the code goes.**
    - **`src/lsp_completion.*`:** `lsp_tokens`, `lsp_visible_named` (Task 1).
    - **`src/lsp_checks.*`:** `checks_state`.
    - **`src/lsp_rename.*` (new, pure):** Decisions 1-3, 5-6's analysis in one index, 10's messages, 8-9's JSON.
    - **`src/lsp.cpp`:** Decisions 4 and 7, the join, the requests.
15. **The unit fixture** (Tasks 2-3), `RENAME_MAIN` as `main.rig` and `RENAME_WORLD` as `world.rig` under `.build/tests/lsp_rename/fixture/`, checked in-process (Fact 12); probed: no diagnostics, the references and ranges below. Lines are 1-based:
    ```
    1  #import "Basic";
    2  #load "world.rig";
    3
    4  DEBUG :: false;
    5
    6  Mode :: enum { FAST; SLOW; }
    7
    8  Entity :: struct { id: int; }
    9
    10 Ship :: struct {
    11     using entity: Entity;
    12     speed: int;
    13     mode: Mode;
    14 }
    15
    16 steer :: (using s: *Ship, steps: int) -> int {
    17     total := id + steps;
    18     {
    19         speed := 2;
    20         total += speed;
    21     }
    22     return total + size;
    23 }
    24
    25 getid :: (v: $T) -> int { return v.id; }
    26
    27 never :: (v: $T) -> int { return v.speed; }
    28
    29 puts :: (s: *u8) -> s32 #foreign libc;
    30
    31 report :: () {
    32     #if DEBUG { print("%\n", limit); }
    33 }
    34
    35 main :: () {
    36     ship := Ship.{speed = 2, mode = .FAST};
    37     count := steer(*ship, 3) + getid(ship);
    38     for 0..count { ship.speed += it; }
    39     print("%\n", count);
    40 }
    ```
    `world.rig`: `// The world's size.` / `size :: 4;` / `limit :: 9;`. (Line 32 holds a backslash and an `n`, as Rig writes them.) Probed: `v.id` at 25:36 is dependent (`getid` is called with a `Ship`); `never`'s body 27:25-27:44 is a `"generic"` range, `v.speed` linking nothing, `v` linked; 32:15-32:39 is an `"if"` range; `steer`'s scope 16:46-23:2 holds `s`, `steps` (from 16:46) and `total` (from 17:25); the block 18:5-21:6 holds `speed` (from 19:20); `main`'s 35:12-40:2 holds `ship` (from 36:44) and `count` (from 37:44); `puts`'s `s` has no scope.

## Review Focus

1. **Safety over reach.** Every rule errs toward refusing: a rename that would change what any written name means, or that can't see a place the name may be used, refuses with where. Pinned by `lsp_rename_findings_*`, `lsp_rename_clash_*` and the `rename` sessions; the reviewer looks for a written use of the old or the new name that no rule reads.
2. **Regions and visibility** (Decisions 2, 6): `x := x + 1` (the right side is the outer `x`), a parameter's scope, a `using` parameter's fields, an enum member's scope, a field through `using` both ways. Pinned by `lsp_rename_clash_*`.
3. **Joining programs** (Decisions 3, 7, 9): a finding settled by another program, D's references from two programs once, a stale program asked to check once, a program that can't be loaded. Pinned by the server's tests.
4. **The wait** (Decision 7): no deadlock with `rig/idle`, a cancel, a deadline, a document edited while waiting, shutdown. Pinned by `lsp_rename_waits_*`.
5. **JSON.** Key order and shapes as Decisions 8-9; UTF-16 positions by default; versions; `null` for closed files. The sessions pin them.
6. **Budget** (Decision 13): Task 4 Step 5 and Task 5 Step 4 record the medians in the PR body.

---

### Task 1: Tokens, named visible names, a program's check state

**Files:**
- Modify `src/lsp_completion.h`/`.cpp`: `lsp_tokens`, factored out of `lsp_before` (`:89-151`) through a static core that both call, `lsp_before` on the text before the word (the core lexes and makes the offsets; `lsp_before` still needs the lexer's `Diagnostics` and the last raw `Token`'s position for `lsp_lexer_said`, so the core hands them to it, and `lsp_tokens` frees them); `lsp_visible_named`, sharing `lsp_visible_names`' walk (`:612-692`) through a static core with a name filter that, when set, adds every declaration of a given name and hides none.
- Modify `src/lsp_checks.h`/`.cpp`: `checks_state`.
- Modify `tests/unit/test_lsp_completion.cpp`, `tests/unit/test_lsp_checks.cpp`.

**Interfaces:**
- `void lsp_tokens(Arena *a, String text, Array<Lsp_Token> *out);`: every token of `text` but the end, Rig's lexer's, each `[start, end)` by Rig's lines (a byte-order mark's 3 bytes counted), brackets matched (`lsp_match_brackets`), cleared first; on the heap.
- `void lsp_visible_named(const Lsp_Index *x, s32 file, s64 offset, Array<String> names, Array<Lsp_Name> *out);`: the names `lsp_visible_names` would walk at `offset` (with `__` ones), only those in `names`, each declaration of them, a nearer one first, none hidden: two scopes' `x` both listed, the inner first; two imported modules' `y` both, in the order of `lsp_visible_names`' walk.
- `Check_State checks_state(const Checks *c, s64 program);`: the program's state, `CHECK_IDLE` for one the scheduler doesn't know.

- [ ] **Step 1: Write the failing tests.**
  - `lsp_tokens_whole_text` (`test_lsp_completion.cpp`): `a.b(c) // d\n"e" f` → IDENT a [0,1), DOT, IDENT b, LPAREN (match 5), IDENT c, RPAREN (match 3), STRING [12,15), IDENT f [16,17); no token for the comment; a text ending in a name without a line break gives that name as a token (`lsp_before` would take it as the word); a BOM shifts every offset by 3.
  - `lsp_before_unchanged`: `lsp_completion_kinds`, `lsp_before_word`, `lsp_before_brackets` and `lsp_before_inside` still pass (run, not edited).
  - `lsp_visible_named_every_declaration` (on `COMP_INDEX`, `test_lsp_completion.cpp:621`): a local `Mode` that hides the top-level `Mode`: with `["Mode"]`, both, the local first, its tier `LSP_TIER_SCOPE`, then the top level's `LSP_TIER_TOP`; with `["Mode", "steer"]` at the same place, the three in walk order; with `["nothing"]`, none; with `["int"]`, `int`, `LSP_NAME_BUILT_IN_TYPE`; `lsp_visible_names` at the same place still gives one `Mode`.
  - `checks_state_of_each` (`test_lsp_checks.cpp`): a program never asked for `CHECK_IDLE`; requested, `CHECK_WAITING`; polled at its due, `CHECK_RUNNING`; finished, `CHECK_IDLE`; one unknown id, `CHECK_IDLE`.
- [ ] **Step 2: Run them to see them fail:** `.\bin\unit-tests.exe lsp_tokens`, `.\bin\unit-tests.exe lsp_visible_named`, `.\bin\unit-tests.exe checks_state` (they don't compile).
- [ ] **Step 3: Write it.**
- [ ] **Step 4: Both hosts' full commands.** Commit `Lex whole texts and look up chosen names, for rig lsp's rename`, push, Linux.

---

### Task 2: The place and the old name in one index

**Files:**
- Create `src/lsp_rename.h`, `src/lsp_rename.cpp`; `src/all.cpp`: `#include "lsp_rename.cpp"` after `lsp_completion.cpp` (`:91`), and the comment above (`:68-77`) names it.
- Create `tests/unit/test_lsp_rename.cpp`; `tests/unit/unit.cpp`: after `test_lsp_check.cpp` (`:1265`), whose helpers it uses (Fact 12).
- Modify `tests/unit/test_lsp_check.cpp`'s `lsp_check_index_of`: its stand-in for stderr is `.build/tests/lsp_check/stderr.txt`, one path, but `bin/unit-tests -j` runs each test file in a process of its own, at once, so `test_lsp_check.cpp`'s and `test_lsp_rename.cpp`'s would share it (and `.build/tests/lsp_check/` needn't exist when the rename tests run first): it becomes `stderr.txt` in the main file's directory, which each caller made.

**Interfaces** (`src/lsp_rename.h`, its header saying what rename reads in one index and why each rule refuses, and that nothing here knows the server):
- `enum Lsp_Refusal_Kind`: `LSP_REFUSE_NONE`, `_READ_ONLY`, `_PREDECLARED_AT`, `_MAIN`, `_FOREIGN`, `_DECLARED_UNCHECKED`, `_WRITTEN_IF`, `_WRITTEN_EXCLUDED`, `_WRITTEN_UNREAD`, `_WRITTEN_UNLINKED`, `_DEPENDENT`, `_GENERIC_UNCHECKED`, `_NOT_A_NAME`, `_KEYWORD`, `_PREDECLARED`, `_SCOPE`, `_MEMBER`, `_HIDDEN`, `_HIDES`, `_BOTH`, `_CHECKS_OFF`, `_NO_ANSWER`, `_NOT_LOADED`, `_TIMED_OUT`, `_CHANGED`, `_MOVED`, `_TOO_MANY_FILES` (Decision 10's messages, one each).
- `struct Lsp_Rename_Hit { Lsp_Refusal_Kind kind; s32 file; s64 at; s32 other; s32 owner; };`: what one index found, `file` and `at` the place (a token's, a reference's), `other` the declaration it clashes with or the generic, `owner` a member clash's struct or enum; -1 for none.
- `struct Lsp_Region { s32 file; s64 start, end; };`: `file` -1 for every project file (Decision 2).
- `enum Lsp_Token_Use { LSP_USE_NAME, LSP_USE_MEMBER, LSP_USE_FIELD_NAME };` and `Lsp_Token_Use lsp_token_use(Array<Lsp_Token> tokens, s64 i);` (Decision 3's classes).
- `bool lsp_is_predeclared(String name);` and `bool lsp_is_keyword(String name);` (Fact 9's tables).
- `Lsp_Rename_Hit lsp_rename_place(const Lsp_Index *x, s32 d, bool everywhere_unchecked);` (Decision 1's refusals of D; `everywhere_unchecked` the server's join of `lsp_unchecked_at` over the file's programs).
- `String lsp_rename_owner(const Lsp_Index *x, s32 d);`: a read-only declaration's module's name, empty for none.
- `Lsp_Region lsp_rename_region(const Lsp_Index *x, s32 d);`
- `void lsp_rename_findings(Arena *a, const Lsp_Index *x, s32 d, String name, bool old_name, const String *texts, Array<Lsp_Rename_Hit> *out);`: Decision 3 in one index for `name` in D's region, `texts[f]` file f's text (only project files' read; the same texts the index holds, Decision 7). `old_name` false (Task 3's N) gives the `"if"` findings alone, as Decision 6's "N in code no check knows" lists them: no dependent, `"generic"` or unlinked rule (a name N in a generic's body that doesn't depend on `$T` is linked by the shadow, so Hides reads it).
- `bool lsp_rename_settles(const Lsp_Index *x, s32 file, const Lsp_Rename_Hit *hit);` (Decision 3's join).
- `s32 lsp_top_level_at(const Lsp_Index *x, s32 file, s64 offset);`: the top-level declaration whose range holds the offset (a generic's name for the messages).

**Tests** (`test_lsp_rename.cpp`): `rename_fixture(Arena *, Lsp_Index **x, String texts[])` writes Decision 15's two files, checks `main.rig` in-process (`lsp_check_index_of`), reads the index (`lsp_index_read`), and gives each file's text by index; `rename_at(x, texts, "main.rig", line, col)` the offset of a 1-based place; `rename_declaration(x, texts, "main.rig", line, col)` the declaration whose name is there. Each hit is checked as `KIND FILE:L:C` (`rename_hit_text`).

- [ ] **Step 1: Write the failing tests.**
  - `lsp_rename_fixture_checks`: the index has no diagnostics; Decision 15's probed facts hold (a dependent reference at 25:36, the `"generic"` range 27:25-27:44, the `"if"` range 32:15-32:39), so a later change to the checker that moves them fails here first.
  - `lsp_rename_token_uses`: in `x := a.b; T.{c = 1}; d == e; .{f = 2}; g = 3;`: `b` MEMBER, `c` FIELD_NAME, `f` FIELD_NAME, `d`, `e`, `g`, `a`, `x` NAME.
  - `lsp_rename_words`: `lsp_is_keyword`: `if`, `context`, `push_context` yes; `int`, `it` no. `lsp_is_predeclared`: `int`, `float`, `Type`, `string`, `size_of`, `type_info`, `it`, `it_index`, `OS`, `Operating_System`, `array_add`, `array_free` yes; `Allocator`, `print`, `x` no.
  - `lsp_rename_places`: `print` (39:5's reference's declaration) → `READ_ONLY`, `lsp_rename_owner` `Basic`; `main` (35:1) → `MAIN`; `puts` (29:1) → `FOREIGN`; `steer`, `size` (world 2:1), `id` (8:20), `FAST` (6:16), `ship` (36:5) → `NONE`; `steer` with `everywhere_unchecked` → `DECLARED_UNCHECKED`.
  - `lsp_rename_regions`: `total` → main.rig, [17:25, 23:2); the block's `speed` → [19:20, 21:6); `never`'s `v` → [27:25, 27:44); `puts`'s `s` → [29:1, 29:39); `count` → [37:44, 40:2); `size`, `id`, `FAST` → file -1.
  - `lsp_rename_findings_old`:
    - `limit` (world 3:1) → `WRITTEN_IF main.rig:32:30`;
    - `id` (8:20) → `DEPENDENT main.rig:25:36`, other `getid`;
    - the field `speed` (12:5) → `GENERIC_UNCHECKED main.rig:27:36`, other `never`;
    - `never`'s `v` (27:11) → none (27:34 has its reference);
    - `ship`, `count`, `total`, `steer`, `size`, the local `speed` → none;
    - a text where line 20 is `        total += speed` cut to `        total +=` (a broken statement, the fixture written so) gives `total` → `WRITTEN_UNLINKED main.rig:20:9`.
  - `lsp_rename_settled`: `WRITTEN_IF main.rig:32:30` isn't settled by the fixture's own index; a fixture of its own (`main.rig` can't be a main file and be loaded by another, which would declare its `main` and `DEBUG` twice) writes `main.rig` with line 4 blank, the other lines as Decision 15's, and two main files beside it, `one.rig` (`#load "main.rig";\nDEBUG :: false;\n`) and `other.rig` (`#load "main.rig";\nDEBUG :: true;\n`): `one.rig`'s index's `WRITTEN_IF` at main.rig:32:30 is settled by `other.rig`'s index, and not by `one.rig`'s own; `GENERIC_UNCHECKED` at 27:36 is settled by an index with a reference at 27:36 and by none without.
  - `lsp_rename_top_level`: 25:36 → `getid`; 27:36 → `never`; a blank line → -1.
- [ ] **Step 2: Run them to see them fail:** `.\bin\unit-tests.exe lsp_rename` (they don't compile).
- [ ] **Step 3: Write it** (Decisions 1-3).
- [ ] **Step 4: Both hosts' full commands.** Commit `Find what keeps a declaration from being renamed, in one index`, push, Linux.

---

### Task 3: The new name and the edits' JSON

**Files:**
- Modify `src/lsp_rename.h`, `src/lsp_rename.cpp`, `tests/unit/test_lsp_rename.cpp`.

**Interfaces:**
- `Lsp_Refusal_Kind lsp_rename_name(String name);`: `NOT_A_NAME`, `KEYWORD`, `PREDECLARED` or `NONE` (Decision 5).
- `Lsp_Rename_Hit lsp_rename_clash(Arena *a, const Lsp_Index *x, s32 d, String new_name, const String *texts);`: Decision 6's first clash in one index, in its order, `NONE` for none; N's unchecked findings are `lsp_rename_findings` with `old_name` false, which the server asks between the member rule and Hidden.
- `struct Lsp_Refusal { Lsp_Refusal_Kind kind; String name, new_name, other_name, owner, where, other_where, path; s64 milliseconds; };` and `String lsp_rename_message(Arena *a, const Lsp_Refusal *r);`: Decision 10's text of each kind, `where` and `other_where` given as `FILE:LINE` (`other_where` empty for a read-only other, whose `owner` is named instead); `_TIMED_OUT`'s wait in milliseconds, written by `lsp_seconds` (0.21 s needs them). `lsp_seconds` is a static of `lsp.cpp` (`:1474`), which the unity build includes after `lsp_rename.cpp`: it moves to `lsp_rename.cpp`, declared in `lsp_rename.h`, and `lsp.cpp` keeps calling it.
- `struct Lsp_Text_Edit { Lsp_Position start, end; };`, `struct Lsp_File_Edits { String uri; s64 version; bool versioned; Array<Lsp_Text_Edit> edits; };` and `void lsp_write_workspace_edit(Json_Writer *w, Array<Lsp_File_Edits> files, String new_name, bool document_changes);` (Decision 9's shapes, `version` `null` when not `versioned`).
- `void lsp_write_prepare_rename(Json_Writer *w, Lsp_Position start, Lsp_Position end, String placeholder);`

- [ ] **Step 1: Write the failing tests.**
  - `lsp_rename_names`: `extent`, `_`, `__x`, `x1` → NONE; `2x`, ``, `a-b`, `ä` → NOT_A_NAME; `if`, `context` → KEYWORD; `int`, `it`, `OS`, `array_add` → PREDECLARED.
  - `lsp_rename_clash_scope`: `total` → `steps`: `SCOPE`, other `steps` (16:27); `ship` → `count`: `SCOPE`, other 37:5 (the same block, though `count` is declared below); `size` → `limit`: `SCOPE`, other world 3:1; `steer` → `DEBUG`: `SCOPE`; `steer` → `Allocator`: `SCOPE`, other Preload's `Allocator`; `s` (steer's) → `steps`: `SCOPE`; `puts`'s `s` → `t`: `NONE`.
  - `lsp_rename_clash_members`: the field `mode` → `id`: `MEMBER`, owner `Ship`, other `id` (8:20, through `using entity`); `mode` → `speed`: `MEMBER`, other 12:5; `mode` → `heading`: `NONE`; `FAST` → `SLOW`: `MEMBER`, owner `Mode`, other 6:22.
  - `lsp_rename_clash_hidden`: `total` → `speed`: `HIDDEN main.rig:20:9`, other the local `speed` (19:9).
  - `lsp_rename_clash_hides`: the block's `speed` → `total`: `HIDES main.rig:20:9`, other `total` (17:5); `ship` → `print`: `HIDES main.rig:39:5`, other Basic's `print`.
  - `lsp_rename_clash_none`: `total` → `id` (the `id` at 17:14 is read before `total` is visible: `NONE`); `ship` → `boat`; `count` → `n`; `steer` → `drive`.
  - `lsp_rename_findings_new`: `steer` → `print`: `lsp_rename_findings(..., "print", false, ...)` gives `WRITTEN_IF main.rig:32:17`; `ship` → `print` gives none (32 is outside `main`).
  - `lsp_rename_clash_both`: a second fixture, `both/main.rig` `#import "a";\n#import "b";\nmain :: () { n := x + y; }\n`, `both/modules/a/module.rig` `x :: 1;\n`, `both/modules/b/module.rig` `y :: 2;\n`: a's `x` → `y`: `BOTH main.rig:3:19`, other b's `y`.
  - `lsp_rename_messages`: one of each kind, exactly Decision 10's text, among them `'total' at main.rig:20 would then name the 'speed' declared at main.rig:19`, `'print' at main.rig:39 would then name the renamed 'ship', not Basic's 'print'`, `'x' at main.rig:3 would then be both a's and b's 'y'`, `rename waited 10 s for the checks of shared.rig's programs; try again once they've ended`.
  - `lsp_rename_json`: two files, the first versioned 7 with two edits, the second not: with `document_changes`, `{"documentChanges":[{"textDocument":{"uri":"file:///a.rig","version":7},"edits":[{"range":R1,"newText":"extent"},{"range":R2,"newText":"extent"}]},{"textDocument":{"uri":"file:///b.rig","version":null},"edits":[...]}]}`; without, `{"changes":{"file:///a.rig":[...],"file:///b.rig":[...]}}`; no files: `{"changes":{}}` and `{"documentChanges":[]}`. `lsp_write_prepare_rename` → `{"range":R,"placeholder":"size"}`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 5, 6, 8-10).
- [ ] **Step 4: Both hosts' full commands.** Commit `Check a rename's new name for clashes, and write its edits`, push, Linux.

---

### Task 4: The requests: waiting, prepareRename, rename

**Files:**
- Modify `src/lsp.cpp`:
  - error codes (`:496-500`): `LSP_REQUEST_CANCELLED`, `LSP_REQUEST_FAILED`;
  - `Lsp_Server` (`:392-494`): `bool rename_prepare, document_changes;` read in `lsp_initialize` (Decision 11); `Array<Lsp_Waiting> waiting;`;
  - `lsp_initialize`'s capabilities after `inlayHintProvider` (`:3934-3935`);
  - `lsp_request` (`:3962-4019`): `textDocument/prepareRename`, `textDocument/rename`; `shutdown` answers the waiting ones first;
  - `lsp_notification` (`:4370-4399`): `$/cancelRequest`, and its closing comment;
  - `lsp_loop` (`:4573-4611`): answers the waiting requests that settle, before `rig/idle`'s, and wakes at the earliest deadline;
  - the header (`:1-188`): a paragraph on rename, the request that waits;
  - new statics, beside the questions (`:2298` on): `lsp_rename_settled`, `lsp_rename_fresh`, `lsp_rename_answer`, `lsp_prepare_rename`, `lsp_rename`, `lsp_rename_where`.
- Modify `src/lsp.h` (`:48-50`): rename is answered, waiting for the checks of what it reads.
- Modify every `.out` holding `initialize`'s answer and the runner's `LSP_INITIALIZE_RESULT` (Fact 11): `"inlayHintProvider":true,` becomes `"inlayHintProvider":true,"renameProvider":true,` (`sed -i` over `git grep -l '"inlayHintProvider":true,"workspace"' -- 'tests/lsp/session/*.out'`; the macro by hand, its quotes escaped). Sessions that send `prepareSupport` pin `{"prepareProvider":true}`.
- Create `tests/lsp/session/rename/{a,b,shared}.rig` and the sessions below.
- Modify `tests/unit/test_lsp_rename.cpp` (the server's part, with `test_lsp_checks.cpp`'s stand-in child).

**Interfaces** (`lsp.cpp`, static):
- `struct Lsp_Waiting { Json *id; Arena arena; String method, uri, new_name; Lsp_Position position; bool has_new_name; s64 document_version; s64 deadline; bool asked; };`
- `static bool lsp_rename_settled(Lsp_Server *, String path);` (Decision 7, Settled).
- `static bool lsp_rename_fresh(Lsp_Server *, Lsp_Lookups *, const Program_Answer *);` (Fresh).
- `static void lsp_rename_answer(Lsp_Server *, Lsp_Waiting *, bool *done);`: answers or keeps waiting (`*done` false), asking for checks once.
- `static String lsp_rename_where(Lsp_Server *, Lsp_Lookups *, String key, String path, String text, s64 offset);`: Decision 10's `FILE:LINE`.

The fixture `rename/`, 0-based lines as the protocol counts:
```
shared.rig                 a.rig                                   b.rig
0 // How big.              0 #load "shared.rig";                    0 #load "shared.rig";
1 size :: 4;               1 main :: () { n := size + size; }       1 main :: () { m := size; }
2 DEBUG :: false;
3 #if DEBUG { limit :: 1; }
```
Two programs, `a.rig` and `b.rig`, both read `shared.rig`.

- [ ] **Step 1: Write the failing tests.** `PR(N, FILE, L, C)` is `{"jsonrpc":"2.0","id":N,"method":"textDocument/prepareRename","params":{"textDocument":{"uri":"@SESSIONS@/FILE"},"position":{"line":L,"character":C}}}`, `RN(N, FILE, L, C, NAME)` the same with `"method":"textDocument/rename"` and `"newName":"NAME"`; `E(N, MESSAGE)` is `{"jsonrpc":"2.0","id":N,"error":{"code":-32803,"message":"MESSAGE"}}`.
  - Session `rename` (folder `rename`, capabilities `{"textDocument":{"rename":{"prepareSupport":true}}}`), after `rig/idle`:
    - `PR(3, rename/shared.rig, 1, 0)` → `{"range":{1:0-1:4},"placeholder":"size"}`; `PR(4, rename/a.rig, 1, 20)` → range 1:18-1:22;
    - `PR(5, rename/shared.rig, 3, 12)` → `E(5, 'limit' is declared in an #if branch not checked here)`;
    - `PR(6, rename/a.rig, 1, 0)` → `E(6, 'main' is where the program starts; it can't be renamed)`;
    - `PR(7, rename/a.rig, 0, 2)` (the `#load` directive) → `null`;
    - `RN(8, rename/a.rig, 1, 18, extent)` → `{"changes":{"@SESSIONS@/rename/a.rig":[1:18-1:22, 1:25-1:29],"@SESSIONS@/rename/b.rig":[1:18-1:22],"@SESSIONS@/rename/shared.rig":[1:0-1:4]}}`, each `{"range":R,"newText":"extent"}`;
    - `RN(9, rename/shared.rig, 2, 0, limit)` → `E(9, 'limit' is also written at shared.rig:4, in an #if branch not checked here)`;
    - `RN(10, rename/shared.rig, 1, 0, DEBUG)` → `E(10, 'DEBUG' is already declared in this scope, at shared.rig:3)`;
    - `RN(11, ..., 2x)` → `E(11, '2x' isn't a name: a name is ASCII letters, digits and '_', not starting with a digit)`; `RN(12, ..., if)` → `E(12, 'if' is a keyword)`;
    - `RN(13, rename/a.rig, 1, 13, size)` (`n`, whose region starts after its statement) → `{"changes":{"@SESSIONS@/rename/a.rig":[1:13-1:14 "size"]}}`;
    - `RN(14, rename/shared.rig, 1, 0, size)` → `{"changes":{}}`.
  - Session `rename_navigation` (folder `navigation`, capabilities `{"textDocument":{"rename":{"prepareSupport":true}},"workspace":{"workspaceEdit":{"documentChanges":true}}}`), `main.rig` opened as version 7 with the disk's text, after `rig/idle`:
    - `PR(3, navigation/main.rig, 22, 4)` → `E(3, 'print' is Basic's; only the project's own names can be renamed)`;
    - `RN(4, navigation/main.rig, 9, 4, px)` → `{"documentChanges":[{"textDocument":{"uri":".../main.rig","version":7},"edits":[9:4-9:5, 14:13-14:14, 18:15-18:16]}]}`;
    - `RN(5, navigation/world.rig, 1, 18, area)` → `documentChanges` `main.rig` (version 7, 22:23-22:27), then `world.rig` (`"version":null`, 1:18-1:22, 3:42-3:46);
    - `RN(6, navigation/main.rig, 13, 0, v)` → `E(6, 'length' at main.rig:21 would then name the 'v' declared at main.rig:19)`;
    - `RN(7, navigation/main.rig, 4, 0, Vec2)` → `E(7, 'Vec2' is already declared in this scope, at main.rig:9)`;
    - `RN(8, navigation/main.rig, 9, 4, y)` → `E(8, 'y' is already a field of Vec2, at main.rig:11)`;
    - `RN(9, navigation/main.rig, 19, 4, print)` → `E(9, 'print' at main.rig:23 would then name the renamed 'c', not Basic's 'print')`.
  - Session `rename_on_save` (folder `rename`, `initializationOptions` `{"check":"onSave"}`): after `rig/idle`, `a.rig` opened (version 1, the disk's text) and changed (version 2) to `main :: () { n := size + size + size; }` on line 1, not saved; `RN(3, rename/a.rig, 1, 18, extent)` waits for the check it asks for, then → `a.rig` three edits (1:18, 1:25, 1:32), `b.rig` one, `shared.rig` one.
  - Unit tests (`test_lsp_rename.cpp`, the stand-in child's `index DIR` mode with `MS`, as `test_lsp_navigation.cpp`'s requests; one program, `main.rig` and `world.rig`, a declaration `size` in `world.rig` and a reference in `main.rig`):
    - `lsp_rename_waits_for_the_check`: an edit to `main.rig`, then `RN` at once: nothing is written for it until the stand-in's check ends; then its answer, after the publish of that check;
    - `lsp_rename_waits_and_is_cancelled`: as above, then `$/cancelRequest` with its id → `{"code":-32800,"message":"the rename was cancelled"}` at once, and nothing more for it once the check ends;
    - `lsp_rename_waits_past_its_deadline`: `checkTimeout` 0.2 s, the stand-in sleeping 1 s, and `checks_initialize`'s `checkDelay` of 10 ms (it writes that key first, and `json_get` takes a key's first, so the options can't set it again): `E(..., rename waited 0.21 s for the checks of main.rig's programs; try again once they've ended)` (Decision 7's wait, as `lsp_seconds` writes it);
    - `lsp_rename_document_changed`: an edit to `main.rig` arrives while it waits → `E(..., main.rig changed while rename waited for its checks; try again)`;
    - `lsp_rename_checking_off`: `check` `off`, an unsaved edit → `E(..., rename reads the last checks, and checking is off)` at once;
    - `lsp_rename_no_answer`: under `onSave`, the stand-in giving no index for the asked check (its mode index can't exit 3: the test rewrites `main.json` to text that isn't JSON before the rename, so the check ends `CHECK_NO_ANSWER` and the program keeps its older index) → `E(..., rename can't know main.rig's program's uses of 'size': its last check didn't answer)`;
    - `lsp_rename_shutdown_answers_the_waiting`: `shutdown` while one waits → `-32800` for it, then shutdown's `null`;
    - `lsp_rename_params`: a rename without `newName` → `-32602` `textDocument/rename's params need a textDocument with a uri, a position and a newName`.
- [ ] **Step 2: Run them to see them fail:** `.\bin\unit-tests.exe lsp_rename_`, `.\bin\run-tests.exe --only "lsp session tests/lsp/session/rename"`.
- [ ] **Step 3: Write it** (Decisions 7-11, the findings and clashes of Tasks 2-3 joined over the fresh programs). Rewrite the 44 `.out` files and the macro (Fact 11), and read the diff: only `"renameProvider":true,` is added.
- [ ] **Step 4: The rest of the suites.** `.\bin\run-tests.exe --only "lsp session"`; `.\bin\unit-tests.exe lsp`.
- [ ] **Step 5: Measure** (release build, Windows; Decision 13). A short script drives `rig lsp` over its stdin: a copy of rig-json as the folder, `rig/idle`, then `prepareRename` and `rename` of `expect_error` (127 places, Fact 7) 20 times, timing request to answer. Under 50 ms median. Record it in the PR body.
- [ ] **Step 6: Both hosts' full commands.** Commit `Answer prepareRename and rename, waiting for fresh checks`, push, Linux.

---

### Task 5: Files no check read

**Files:**
- Modify `src/lsp.cpp`: `static bool lsp_rename_unread(Lsp_Server *, Lsp_Lookups *, String path, String old_name, String new_name, Lsp_Refusal *out);` (Decision 4), asked for a non-local D after the findings of Decision 3 (old name) and before Hidden (new name, Decision 6's order).
- Modify `tests/unit/test_lsp_rename.cpp`; create `tests/lsp/session/rename_unread/` and its session.

**Interfaces:**
- The walk is `scan_folders(folders, {}, &s->workspace.places, s->workspace.cache, SCAN_MAX_FILES, nullptr, &r)` (`lsp_programs.h:204`), `folders` an `Array<String>` holding the project's directory alone, its files less those any answer's index lists (by key); `scan_result_free` after.
- A file's class: some answer's `unchecked_files` holds its key (`Lsp_Index_Unchecked_File` has a `path` and no key: compared as `os_fold_case(path)`) → `WRITTEN_IF`; `workspace_takes` false for a path under a workspace folder with an exclude glob matching it (`lsp_glob_match`) → `WRITTEN_EXCLUDED`; else `WRITTEN_UNREAD`.

- [ ] **Step 1: Write the failing tests.**
  - Session `rename_unread` (folder `rename_unread`: `main.rig` `#load "shared.rig";\nmain :: () { x := size; }\n`, `shared.rig` `size :: 4;\n`, `tests/old.rig` `#load "../shared.rig";\nf :: () -> int { return size; }\n`; `initializationOptions` `{"exclude":["tests/**"]}`), after `rig/idle`: `RN(3, rename_unread/shared.rig, 0, 0, extent)` → `E(3, 'size' is also written at tests/old.rig:2, in a file the exclude setting leaves out)`; `RN(4, rename_unread/main.rig, 1, 13, y)` (a local) → `main.rig` 1:13-1:14 alone: locals don't walk.
  - `lsp_rename_unread_file` (unit, the stand-in): the index of `main.rig` lists `main.rig` and `world.rig`; the folder also holds `old.rig` writing `size` in a comment only (`// size`) and `stale.rig` writing `size + 1`: `E(..., 'size' is also written at stale.rig:1, in a file no program here reads)`; with `stale.rig` gone, the rename's edits.
  - `lsp_rename_unread_unchecked_file`: an index whose `unchecked_files` lists `linux.rig` (on the disk, writing `size`) → `E(..., 'size' is also written at linux.rig:1, in an #if branch not checked here)`.
  - `lsp_rename_unread_new_name`: `size` → `limit` with `old.rig` writing `limit := 2;` → `E(..., 'limit' is also written at old.rig:1, in a file no program here reads)`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decision 4).
- [ ] **Step 4: Measure** (release, Windows): a copy of Rig's repository with its `.vscode/settings.json` exclude, `tests/run/acceptance_2b.rig` open, `rename` of one of its top-level procedures 20 times: under 300 ms median (Decision 13); and without exclude, after `rig/idle`, the same rename. Record both in the PR body.
- [ ] **Step 5: Both hosts' full commands.** Commit `Refuse a rename whose name is written in a file no check read`, push, Linux.

---

### Task 6: The spec, the docs and the VS Code check

**Files:**
- Modify `docs/rig-spec.md` 10.1's `rig lsp` paragraph (`:5976`): before "After `shutdown`", rename.
- Modify `site/features.md:101` (the VS Code bullet), `README.md:177`, `editors/vscode/README.md:9`: rename joins the list.
- Modify `editors/vscode/test/check.js:6236-6262`: the test's name gains "and rename", and `assert.strictEqual(capabilities.renameProvider, true, where)`: its `runServer` (`:6035`) starts `rig lsp` as the extension does but sends `initialize` itself with `capabilities: {}`, no `prepareSupport`, so the server announces `true` there; `{"prepareProvider":true}`, what VS Code's client gets (its `fillClientCapabilities` sets `prepareSupport`), is pinned by the `rename` sessions.
- Modify `CONTRIBUTING.md` only if its sessions paragraph lists the folders (it doesn't name them today: check, and leave it otherwise).

- [ ] **Step 1: The spec**, one passage after inlay hints:
  > Rename renames a local, a parameter, a field, an enum's or a union's member, or a top-level declaration of the project's own, and every use of it in every program that reads its file, in open files and closed ones, never a comment or a string; it waits until those programs have been checked since the last edit, asking for the check when it isn't on its way, and refuses, saying why and where, when the name is a library's or rig's own, predeclared, the program's `main` or a `#foreign` procedure's C name; when the new name isn't a name, is a keyword or predeclared, is declared already where the old one is, or would change what any written name means, hiding one or being hidden; when either name is written where no check here knows what it means: an `#if` branch not taken, a file only such a branch loads, a file the exclude setting leaves out or no program reads, a generic's body no call instantiates, a statement with an error; or when a use reaches it through a generic's body, whose meaning depends on the instance.
- [ ] **Step 2: The docs and the check.** Run `node editors\vscode\test\check.js` with `RIG_VSCODE_RIG_TESTS=required`.
- [ ] **Step 3: Both hosts' full commands.** Commit `Describe rig lsp's rename in the spec, docs and VS Code check`, push, Linux.
- [ ] **Step 4: By hand,** on both systems, with a release build. Open a copy of the rig-json checkout (`C:\dev\rig-json` is read-only) in VS Code on Windows (a scratch `--user-data-dir` and `--extensions-dir`) and with Task 5's script on Linux:
  - F2 on `expect_error` in `src/tests.rig`: the box shows it; rename it to `expect_failure`: every file of both programs changes, closed ones too; then undo;
  - F2 on `print`: `'print' is Basic's; ...` at the cursor;
  - F2 on `LC_NUMERIC` in `tests/locale.rig`: refused with the other branch's line;
  - rename a field `value` to `data`: allowed (Settled by the maintainer, 2: Basic's `table.rig` dependent `value`s link `Table`'s own `Slot`, not the project's field): the project's places change, Basic's files don't; record it;
  - type in `src/parse.rig`, then F2 at once: the box opens after the check.

  Record what was done in the PR body.

## Notes

- **Known limits** (each refuses nothing it should, but may miss what no index holds):
  - A library's generic that reads a project field by name only through an instance after its first (Settled by the maintainer, 2): the next build says so.
  - A `.rig` file outside the projects walked that `#load`s a file in them by a relative path and that no program holds (the exclude setting or a dot directory leaves it out): no walk reaches it.
  - A member written in a statement with an error (`a.count` where `a`'s type is unknown) has no reference and isn't a finding: Decision 3 can't tell it from an array's `count`.
  - A name used as text by compile-time code (`type_info`'s field names compared with a string in a `#run`) is a string.
- **For #316 (other editors).** The server announces `renameProvider` with `prepareProvider` only to a client that sets `textDocument.rename.prepareSupport` (Neovim's does); every refusal is a `-32803` error with its message, which Neovim shows with `vim.notify`.
- **Later.** A `#foreign` procedure's rename could add its C name itself (`#foreign libc "puts"`) instead of refusing; renaming a module (its directory) or a file are other requests (`workspace/willRenameFiles`).

## Settled by the maintainer

1. **A use through a generic's body: the message leaves the type parameter out** (option a). `'id' is used in generic 'getid' at main.rig:25, where what it names depends on the instance; rename it by hand`, and for a generic no call instantiates, `'speed' is used in generic 'never' at main.rig:27, which no call instantiates, so what it names there isn't known; rename it by hand`. The index doesn't change.
2. **Dependent references match by name only in the project's files** (option a). In read-only files (libraries, Rig's own modules) they count only where the index links them to the declaration. Renaming a project field named like a library generic's own fields (`key`, `value`, `hash`, `state`) is allowed. The rare miss, a library generic reaching a project field by name only through a later instance, makes the next build fail saying where; the Notes say so.
