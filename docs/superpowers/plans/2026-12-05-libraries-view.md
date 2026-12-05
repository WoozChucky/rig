# VS Code: a Libraries view, and rig.lock and options files highlighted, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The VS Code extension highlights `rig.lock` and `rig bindings` options files. An Explorer view, "Rig Libraries", lists a project's libraries from its `rig.lock` and adds, removes and fetches them by running `rig get`, `rig remove` and `rig fetch`.

**Architecture:**
- **Two grammars and two languages**, data only. `rig-lock` is matched by the file name `rig.lock`, and `rig-options` by the extension `.options`. They share one language configuration (`#` line comments). `test/check.js`'s tokenizer learns to run any grammar, not only Rig's.
- **`libraries.js`**, a new module that needs no VS Code, as `debug.js`, `diagnostics.js` and `program.js` don't. It holds:
  - the lock parser, a port of rig's own (`src/load.cpp`);
  - the project lookup;
  - the cache's directory and a tree's presence there (`src/cache.cpp`);
  - the view's tree model;
  - the actions' command lines and input checks.
  `check.js` tests all of it with plain Node.
- **The glue in `extension.js`:** the tree data provider, the watchers, the commands, running rig with progress and the output channel, and the trust rules.
- **Rig stays the judge.** The extension never writes `rig.lock` or the cache. It runs rig in the project's directory, and rig's own messages reach the user.

**Tech Stack:** VS Code extension API (engine `^1.75.0`), CommonJS, Node built-ins only, TextMate grammars (JSON), `test/check.js` with Node's `assert`, and optionally a real `bin/rig` for the integration checks.

**Spec:** GitHub issue #288 (`gh issue view 288 </dev/null`): its Decisions are binding. `docs/rig-spec.md` 10.1 (the project, the lock's lines, `rig get`/`fetch`/`remove` and their messages), 10.9 (the lock's grammar, the cache), and 10.10 with Appendix A.5 (the options file). The spec doesn't change (Decision 13).

## Global Constraints

- **Base:** `main` at `023db6f3`. Every line number below was checked there.
  - Branch `issue/288-libraries-view`, worktree `C:\dev\rig-wt\288` (WSL: `~/rig-wt/288`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-05-libraries-view.md`.
- **No npm packages, no build step** (`extension.js:29-33`, `check.js:6-7`). `extension.js` requires only `vscode`, Node built-ins and its own modules. `libraries.js` requires Node built-ins only. The check at `check.js:1815` enforces both and is extended to `libraries.js`.
- **Engine stays `^1.75.0`.** Everything used is in 1.75:
  - `contributes.views`, `viewsWelcome`, `TreeDataProvider` and `createTreeView`;
  - `window.withProgress`, `showInputBox` with `validateInput`, `showQuickPick`, modal `showWarningMessage`;
  - `RelativePattern` with a `Uri` base;
  - `setContext`, and the `isWorkspaceTrusted` context key.
  - A contributed view activates the extension by itself since 1.74, but this view has a `when` (Decision 3), so activation comes from `workspaceContains`.
- **Version:** `0.15.0` → `0.16.0` in `package.json:5` and `vsix/extension.vsixmanifest:6`, once, in Task 1 (`check.js:1893-1895` compares the two).
- **Packing:** every new file goes in both lists, `install.sh:26` and `install.bat:26` (`check.js:1851` checks this). All are `.json` or `.js`, which `[Content_Types].xml` covers already.
- **Docs:**
  - `editors/vscode/README.md` gets the full account: a "Libraries" section, highlighting in its intro, the "Checking it" and "Changing it" lists, and the version note "0.16.0 the Libraries view, and `rig.lock` and options files coloured".
  - `README.md:175` gets at most one line's change.
  - `site/features.md` gets a new bullet (Decision 12).
  - `CONTRIBUTING.md:131` mentions the real-rig checks (Decision 11).
- **Both hosts for every commit:**
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\288`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js; Remove-Item Env:RIG_VSCODE_RIG_TESTS
    ```
    `build.bat` is needed only once, for `bin\rig.exe`. No compiler source changes, so `bin\unit-tests` and `bin\run-tests` need not run, except that `test_grammar.cpp`'s `vscode_grammar_is_current` still passes. Run `bin\unit-tests.exe vscode_grammar` once at the end.
  - **Linux:** WSL has no `node` (probed). As settled (Question 2), Node's official tarball, its SHASUMS256 checked, is unpacked under `~/rig-scratch/node` (nothing installed, PATH unchanged), and after `./build.sh` in `~/rig-wt/288`, `RIG_VSCODE_RIG_TESTS=required ~/rig-scratch/node/bin/node editors/vscode/test/check.js` runs there. CI's `linux` job runs it too, with `bin/rig` built (`ci.yml:158-161`).
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #288`, then a `## Changed` list kept current by every task.
  - Labels: `editor` and `enhancement` (the issue's). Milestone `6: Libraries`.
  - If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no links.
  - A reviewer checks each task before the next starts, and an independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minors included. Doc polish becomes `documentation` issues.
  - Never install the extension into VS Code from a subagent. The manual steps (Task 4) are the maintainer's or the main session's.
- **Order:** Task 1 is independent. Task 2 comes before Task 3, and Task 3 before Task 4.

## Facts (read and probed at `023db6f3`, 2026-12-05)

1. **The extension today:**
   - **Files:** `extension.js` (1473 lines), `debug.js`, `diagnostics.js`, `program.js`, the Rig grammar (`syntaxes/rig.tmLanguage.json`, generated from `rig.tmLanguage.template.json` by `tests/unit/test_grammar.cpp`), `language-configuration.json`, and `snippets/rig.json`.
   - **Contributions:** three commands (`package.json:41-59`), menus restricted to `rig` files (`:61-85`), one language (`:204-216`) and one grammar (`:217-223`).
   - **Activation:** `onLanguage:rig`, the task, debug and `onCommand:rig.debugFile` events (`:33-39`). The capability `untrustedWorkspaces: limited` is at `:24-32`.
   - **No view, no `contributes.views`.**
   - **Shared pieces:**
     - `activate` (`extension.js:1395-1466`) makes the output channel `Rig` (`:1398`) and one watcher, `**/*.rig` (`:1403`).
     - `LiveCheck.refreshAll()` (`:1378-1384`) re-checks every open `.rig` document.
     - `findCompiler(file, folder)` (`:149-205`) finds rig. `compilerError` (`:266`) reports it missing.
     - `startProcess`/`endProcess` (`:286-310`) and `compilerFailure` (`:315`) start and stop processes.
     - The trust rules: the `UNTRUSTED` text (`:338-340`), `runFile`'s refusal with "Manage Workspace Trust" (`:594-599`), and the live check, which skips untrusted workspaces (`:1141`).
     - `forTests` (`:1473`).
2. **`test/check.js`** is run as `node editors/vscode/test/check.js`. It uses Node's `assert` alone.
   - **Grammar checks:** its tokenizer, `grammar()` `:565`, `rulesOf` `:588`, `scan` `:646` and `tokenize` `:706`, is bound to the Rig grammar and `ROOT_SCOPE` (`:552`). It refuses regex features JavaScript reads otherwise (`regExp`, `:571-582`). `assertScopes` (`:741`) and the regex check (`:750`) build on it.
   - **The VS Code stand-in** (`:1909-2233`): `reset()` `:1938` and the `activated` record `:1973`.
     - `createFileSystemWatcher` (`:2118-2129`) gives every watcher the same `fsCreate`/`fsChange`/`fsDelete` events.
     - `executeCommand` (`:2161-2164`) records every call in `stub.commands`, which checks compare.
     - `showErrorMessage` (`:2141`) takes its answers from `stub.answers`.
   - **Stand-in compilers:** Node runs a script named like rig's command, `node check …` running `check.js` (`:2413-2520`, `withStandIn` `:2588`).
   - **Packaging and manifest checks** (`:1841-1907`): the command list must be exactly the three, and every menu item needs `editorLangId == rig` or `resourceLangId == rig` (`:1570-1582`). It also holds the requires check (`:1815`), `node --check` of each file (`:1832`), and the trust capability (`:1898`).
   - **The runner** (`:4478`) prints `ok`/`FAIL` and has no skip.
3. **CI:**
   - `ci.yml:158-161` runs `check.js` last in the `linux` job, after `bin/rig` is built and swapped for the packed one.
   - `release.yml:202-203` runs it before packing `rig-vscode.vsix` with `install.sh --vsix`. `bin/rig` exists there too.
   - Neither sets anything for the extension.
4. **Rig has no machine-readable listing of a lock.** Its commands are `build`, `check`, `get`, `fetch`, `remove`, `vendor`, `bindings` and `version` (`src/main.cpp:51-100`). The view has to read `rig.lock` itself.
5. **The lock reader** is `project_read_lock` (`src/load.cpp:341-435`). Its parts:
   - `read_dependency` (`:202-339`) reads a dependency line;
   - `lock_words` (`:110-124`) splits words on space, tab and CR, keeping 7 and counting more;
   - `lock_gitea_marker` (`:187-193`) finds the marker;
   - `is_lock_checksum` (`:130-137`) and `lock_tag_is_valid` (`:139-162`) check those words;
   - `is_module_name` and `not_a_module_name` (`:86-104`) check names;
   - `lock_names_differ_in_case_alone` (`:520-529`) compares names;
   - `load_shown_name` (`:826-835`) shows a word in a message with each zero byte written `\0`;
   - `utf8_valid` (`src/base.cpp:644-677`, with `utf8_length`) refuses overlong forms, surrogates and anything past U+10FFFF.

   How it reads:
   - It works on bytes and skips a BOM.
   - It reports the first mistake only, as `LOCK:LINE: MESSAGE`.
   - The order of its checks is fixed. For a dependency line: shape, then name, `Preload`, the own module, the URL's scheme, `gitea` with `file://`, UTF-8 of the URL, UTF-8 of the tag, the tag's form, the checksum, the via list (an empty name, then each name's form), and then, against each earlier line, a second line of the name, a name differing in case alone, the same URL and tag, and the same checksum.

   Every check is textual, so a JavaScript port is exact and needs no rig.
6. **The project** (spec 10.1, `project_find_in`, `load.cpp:447-475`) is the nearest regular file named `rig.lock` at or above the directory. A directory named `rig.lock` doesn't count. The path is made absolute by its text. `rig get` with no lock makes one in the current directory. `fetch` and `remove` refuse with `there's no rig.lock in 'DIR' or above it; …`.
7. **The cache** (`src/cache.cpp:17-76`, spec 10.9). It is the first of these:
   - `RIG_CACHE`, which must be absolute: else `RIG_CACHE must be an absolute path, as in C:\rig-cache` or `… /var/tmp/rig-cache`;
   - Windows: `%LOCALAPPDATA%\rig\cache`;
   - Linux: `$XDG_CACHE_HOME/rig`, else `$HOME/.cache/rig`.

   "Absolute" is judged by text:
   - Windows: a drive and a separator, or two separators.
   - Linux: a leading `/`.

   An unusable variable counts as unset, with `there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` on Windows and `…: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set` on Linux. A tree is `CACHE/sha256-HEX`, and a build uses it when it is a directory with `module.rig` at its top (`load.cpp:512-516`; `rig get` refuses a library without one, `package.cpp:1573`). The view's `treeState` looks for it too (`noModule`, Decision 4). A link or a file there is `is a link in the cache` or `isn't a directory in the cache` (`load.cpp:481-517`).
8. **Rig's actions, probed** on Windows with `C:\dev\rig\bin\rig.exe` (`023db6f3`). The probe used a temporary project and `RIG_CACHE`, with archives written by a 30-line Node ustar writer (`zlib.gzipSync`). Rig took them.
   - `rig get file://../archives/rig-bytes@v1.0.0` printed `added bytes v1.0.0` on stdout, status 0, and made `rig.lock` with the header comment.
   - `rig get URL@TAG 'as unicode'` as one argument gave the usage, status 2. `as` and `NAME` must be separate arguments.
   - `rig remove bytes` printed `removed bytes v1.0.0`. `rig remove nothere` printed `rig: error: there's no 'nothere' in rig.lock` on stderr, status 1.
   - `rig fetch` with everything cached printed nothing, status 0. With the cache deleted, it printed `fetched unicode v1.2.0`.
   - A lock with tag `a..b`:
     - `rig check PROJ\libraries-view.rig --stdin` (stdin `main :: () {}`, the file absent) gave `rig: error: C:\…\proj\rig.lock:2: 'a..b' isn't a tag's name`, status 1, and wrote nothing.
     - `rig get` refused with the same message.
   - Output lines end in `\r\n` on Windows.
9. **The repository's files to colour:**
   - **Locks:** 26 tracked `rig.lock` files, under `tests/archives/*/*/`, `tests/build/workspace_project{,/src}/` and `tests/projects/*/` (one in `vendored_via/modules/utf8/`). They contain:
     - comments, the format line and module lines;
     - `file://` and `https://` URLs, and `via` lists;
     - two refused locks: `tests/projects/bad_lock/rig.lock` (`rig.lock 2`) and `tests/projects/bad_dependency/rig.lock` (`json https://x v1 sha256-AB`);
     - none with `gitea`, a BOM or CRLF.
   - **Options files:** `modules/raylib/raylib.options` (comments only) and `tests/libraries/bindings_program/modules/thing/thing.options` (`skip`, `rename` and `type` lines). Spec 10.10 has a seven-line example (`rig-spec.md:6568-6576`).
10. **Language clashes:** none of VS Code 1.149's built-in languages claims `.options` or the file name `rig.lock` (probed by reading every built-in `package.json`). `composer.lock`, `bun.lock` and `berksfile.lock` are claimed by name, as `rig.lock` will be.
11. **The Linux side:** WSL (`~/rig`, `bin/rig` at `c133453e`) has no `node`. The Windows host has Node 26.13.

## Decisions this plan makes

1. **The lock is parsed in JavaScript** (Fact 4), by a faithful port of `project_read_lock` (Fact 5).
   - It works on the file's bytes, holding each word as a `latin1` string so each character is one byte. Comparisons and checks are then bytewise, as rig's are, and only the strings shown are decoded as UTF-8.
   - Its UTF-8 check is a port of `utf8_valid` (Fact 5): `Buffer.isUtf8` is newer (Node 18.14) than the Node of VS Code 1.75 (Electron 19, Node 16).
   - It returns rig's first mistake with its message, word for word, words in it shown as `load_shown_name` shows them.
   - Why this design:
     - the view works in an untrusted workspace, where rig can't run;
     - a refused lock shows rig's own message;
     - and `check.js` can prove it against the real rig (Decision 11).
   - An unreadable lock shows `cannot read 'PATH': REASON`, with Node's reason, or, for one too big for Node to read or decode (past 2 GiB, or about 512 MiB), `it's too big for the Libraries view to read`. Nothing the view reads throws: a refresh that fails anyway says so once in the output channel Rig, so it can't stop `activate`.
2. **The project** (issue Decision, Fact 6). `findProject(dir)` walks up from an absolute directory to the first regular file named `rig.lock`. The projects shown, `shownProjects`, are:
   - the active editor's project, when its document is a `file:` and the walk from its directory finds a lock;
   - then each workspace folder's project, the walk from the folder. When nothing is found, the project is the folder itself, with no lock. A folder that holds the active file is skipped when the active file's project was shown.
   - A library's own files are no project, though rig takes their lock for a file's project there, since `rig get` or `rig remove` there would change them: a directory in the cache, or the cache itself, is in no project, and a lock at or under a directory holding `.rig-vendor` (a copy `rig vendor` made, `PROJECT/modules/NAME`, spec 10.9) is passed over, the walk going on above it to the project the copy is in (`viewedProject`). A folder of a library's own files is shown as no project, not as one with no lock.

   Projects are deduplicated by directory. With one project, the view shows its contents at the top level. With several, it shows one node per project, labelled with the folder's name, and with the project's directory relative to the folder when the two differ. Rig commands run in the project's directory, so a project with no lock is always a workspace folder, and `rig get` makes `rig.lock` there.
3. **The view is shown only in a Rig workspace** (Question 1). It is `rigLibraries` in `explorer`, named "Rig Libraries", with `when: rig.libraries.relevant`.
   - At activation, the extension sets that context key with `findFiles('**/{rig.lock,*.rig}', '**/.build/**', 1)`.
   - It also sets it once a `.rig` or `rig.lock` file is created or opened.
   - `activationEvents` gain `workspaceContains:**/rig.lock` and `workspaceContains:**/*.rig`.
4. **The tree** (`libraryTree`, pure). Its top level, in order:
   - the own module, when the lock names one: label `NAME`, description `this project's module`;
   - each direct line, sorted by its name's bytes: label `NAME`, description `TAG`. It is expanded, with its children the `via` lines naming it, sorted. A child has description `TAG · via A, B`;
   - any `via` line none of whose `via` names is a direct line, as a hand edit can leave it;
   - a lock with no line at all: one item, `rig.lock names no libraries`, so the welcome view (empty tree) never claims there's no lock;
   - a refused or unreadable lock: one error item, `rig.lock:LINE: MESSAGE` (the full path in its tooltip), which opens the lock at that line. An unreadable lock (`readLock`'s line 0) shows its message alone, and opens nothing;
   - under a project node (several projects shown), a project with no lock: one `info` item, `no rig.lock: Add Library makes one`.

   Cache state:
   - Each library's state is `present`, `missing`, `link`, `notDirectory`, `noModule` or `noCache`, from `cacheDirectory(process.env, process.platform)` and `treeState`, which uses `lstat`. The extension and the rig it starts share `process.env`, so they see one cache.
   - Any state but `present` appends ` · not in the cache` to the description and uses the `warning` icon. The tooltip gives the reason after the library's name and tag, `'json' (v0.1.0) REASON` (`missing`: `isn't in the cache, at PATH: Fetch Libraries (the view's refresh button) puts it there`; `link`, `notDirectory` and `noModule`: rig's wording, `noModule`'s with `; delete it and run rig fetch` added, as rig fetch leaves a directory that's there; `noCache`: `is in rig.lock, but` and rig's message).
   - A `via` item's tooltip names the libraries that need it: `utf8 v1.2.0 is needed by json and chess; rig remove takes it out once nothing needs it`. A direct item's tooltip gives the URL, `gitea` when marked, the tag, the checksum and the lock line.
   - Icons are `ThemeIcon`s: `package` (library), `home` (module), `warning`, `error`, `info` (no libraries) and `root-folder` (project).
5. **Context values and menus.** Context values are `rigProject`, `rigLibrary.direct` and `rigLibrary.via`, with nothing for the others. Commands:

   | Command | Title (category `Rig`) | Icon | Where |
   |---|---|---|---|
   | `rig.addLibrary` | Add Library | `$(add)` | view title (`navigation`); inline on `rigProject`; palette |
   | `rig.removeLibrary` | Remove Library | `$(trash)` | inline and context on `rigLibrary.direct`; palette |
   | `rig.fetchLibraries` | Fetch Libraries | `$(refresh)` | view title (`navigation`), the issue's Refresh; inline on `rigProject`; palette |

   Every menu entry's `when` includes `isWorkspaceTrusted`, and the view entries include `view == rigLibraries`. `viewsWelcome` (empty tree, one project with no lock) has two entries:
   - when `isWorkspaceTrusted`: `This project has no rig.lock.` and `[Add Library](command:rig.addLibrary)`;
   - when `!isWorkspaceTrusted`: `This project has no rig.lock. Adding a library runs rig, which needs a trusted workspace.`

   With no workspace folder and no active project, the tree is empty too. `rig.libraries.state == noProject` then picks a third text: `Open a folder, or a file of a Rig project, to see its libraries.` With folders but no project, each folder being a library's own files (Decision 2), `rig.libraries.state == library` picks a fourth: `This folder holds a library's files, in rig's cache or copied by rig vendor, so it's no project: its rig.lock is the library's own. Open a project that uses it to manage its libraries.` The key is set on each refresh to `noProject`, `library`, `noLock` or `ok`, and the welcome entries test it.
6. **The actions** run rig as `findCompiler(path.join(dir, 'rig.lock'), folder)` gives it, `folder` being the `vscode.WorkspaceFolder` whose path is the project's `folder` (`findCompiler` reads `folder.uri.fsPath`; `shownProjects` gives a path), or `undefined`. A missing rig goes to `compilerError`.
   - **Where:** the working directory is the project's. The arguments are `['get', TARGET]` or `['get', TARGET, 'as', NAME]` (Fact 8), `['remove', NAME]` and `['fetch']`.
   - **Output channel:** the `Rig` channel gets `> COMPILER ARGS… (in DIR)`, then rig's stdout and stderr lines as they come, CRLF made LF. When the status isn't 0, a last line says `rig exited with status N`.
   - **Progress:** a `ProgressLocation.Notification` titled `Rig: rig get TARGET` (`… remove NAME`, `… fetch`), cancellable. Cancelling ends rig with `endProcess`, which is safe: spec 10.9 says rig writes trees and the lock whole or not at all.
   - **One action at a time:** a second one says `Rig: rig get is still running.` and does nothing.
   - **Failure:** `showErrorMessage('Rig: ' + MESSAGE, 'Show Output')`, MESSAGE being rig's last `rig: error: ` line without that prefix. When there's no such line (a usage error), it says `Rig: rig get failed (status N); see the output channel Rig.` A rig that can't start goes to `compilerError(compilerFailure(…))`.
   - **Success:** `setStatusBarMessage('Rig: ' + FIRST_STDOUT_LINE, 5000)`, or `Rig: every library is in the cache` when `rig fetch` printed nothing.
   - **After any action**, whatever its status (`rig fetch` changes the cache, not the lock), the view refreshes and `live.refreshAll()` runs.
7. **Add** asks twice:
   - `showInputBox` for `URL@TAG` (placeholder `https://github.com/WoozChucky/rig-json@v0.1.0`), checked by `validateTarget`, which takes two of rig's messages: no `@`, or nothing after the last one, is `'X' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`; a URL part not starting `https://` or `file://` is `'X' isn't a URL rig fetches from; it takes https:// and file:// URLs`.
   - then for an optional name (empty means none), checked by `validateName`: a module's name, not `program` (its own message), not `Preload` (`'Preload' is always rig's; choose another name`).

   Rig judges everything else and its message is shown (Decision 6). The text is passed as one argument, so a `file://` directory with a space works. `--gitea` isn't offered (Not in this plan).

   From a project node, Add is for that project. From the title or the palette with several projects, a quick pick of the projects comes first.
8. **Remove** works on a direct item, or from the palette through a quick pick of direct libraries (`NAME`, description `TAG`, detail the project's directory when there are several). It asks `showWarningMessage('Remove NAME TAG from rig.lock?', { modal: true, detail: 'rig remove NAME takes it out, with the libraries only it needed. The cache keeps their files.' }, 'Remove')` and runs only on `Remove`.
9. **Staying current.** The view refreshes on:
   - a `**/rig.lock` watcher's create, change and delete, which sees a nearer lock appear too;
   - a `RelativePattern(Uri.file(dir), 'rig.lock')` watcher for each shown project whose directory is outside every workspace folder, made and disposed as the shown set changes;
   - the active editor changing, the workspace folders changing, trust being granted, and the window regaining focus (the cache may have been cleared).

   Lock events are debounced by 200 ms and also run `live.refreshAll()`, since a lock pulled by git changes what imports resolve. This goes beyond the issue's "after an action", and is cheap. A refresh fires `onDidChangeTreeData` only when something shown changed.
10. **Trust.** In an untrusted workspace, the view lists libraries (no rig runs). The menus hide the actions (`isWorkspaceTrusted`). The commands, reached any other way, refuse as `runFile` does: `Rig: managing libraries runs rig, which needs a trusted workspace. The Libraries view still lists them.`, with `Manage Workspace Trust`. `capabilities.untrustedWorkspaces.description` mentions the libraries actions.
11. **Tests against the real rig, when there is one.** `check.js` gains a skip, printed `skip  NAME` and counted apart.
    - The checks that need rig use the repository's `bin/rig.exe` or `bin/rig`. When it's missing they skip, unless `RIG_VSCODE_RIG_TESTS=required`, which makes them fail.
    - `ci.yml`'s step sets `RIG_VSCODE_RIG_TESTS: required`.
    - Each run makes its own `RIG_CACHE`, project and `file://` archives (a ustar writer in `check.js`, Fact 8) in a temporary directory, so nothing touches the user's cache or the network.
    - Every other check uses Node stand-ins and runs everywhere.
12. **Docs.**
    - `README.md:175`'s sentence gains ", a Libraries view that adds, removes and fetches the project's libraries, and highlighting for `rig.lock` and options files". It's still one line.
    - `site/features.md` has no editor bullet, so one goes after **Debug information**: **VS Code:** the extension, its highlighting (`.rig`, `rig.lock`, options files), errors as you type, build, run and debug commands, and the Libraries view. Two sentences, linking `editors/vscode`.
13. **No spec change.** Spec 10.1 already names the extension's output channel. The view adds nothing to the language or rig's behaviour.
14. **The grammars judge one line at a time.** TextMate carries no state between these lines.
    - Shown as invalid: a word that is wrong by its shape on its own line.
    - Left to the view's error item: mistakes that need other lines, such as a module line out of place, a name twice or differing in case, two names for one URL and tag or one checksum, or a name equal to the own module.

    The lock grammar's scopes (`*.rig-lock`):

    | Text | Scope |
    |---|---|
    | comment line (first word starts with `#`) | `comment.line.number-sign` |
    | `rig.lock` / `1` | `keyword.other.format` / `constant.numeric.format` |
    | `module` | `keyword.other.module` |
    | a name: dependency, module or `via` | `entity.name.namespace` |
    | URL | `markup.underline.link` |
    | `gitea` marker | `storage.modifier.gitea` |
    | tag | `string.unquoted.tag` |
    | checksum | `constant.numeric.checksum` |
    | `via` / `,` | `keyword.other.via` / `punctuation.separator.comma` |
    | any word the line's shape refuses | `invalid.illegal` |

    How the lock grammar reads a line:
    - **Dependency rule:** matches the shape loosely, 4 words or 6 with `via`, with the second word starting `https://` or `file://`, as `load.cpp:390` does. It comes before the module rule, so a library named `module` is a dependency.
    - **`gitea` marker:** taken only when `[ \t\r]+[^ \t\r]+[ \t\r]+sha256-[0-9a-f]{64}(?=[ \t\r]|$)` follows (`load.cpp:187-193`). Otherwise `gitea` is the tag.
    - **Each word's capture:** gets two patterns, its valid form first (name, tag per `lock_tag_is_valid`, checksum, via list) and then a `.+` fallback that is `invalid.illegal`.
    - **Format line and module line:** each has its own rule, built the same way: `rig.lock` plus one word, valid when that word is `1`; `module` plus one name, valid unless it is `program` or `Preload`.
    - **Every other non-blank word:** a final rule `[^ \t\r]+` makes it `invalid.illegal`.
    - **Whitespace:** classes are `[ \t\r]`, never `\s` or `\S`, so JavaScript and Oniguruma agree (`check.js:539-551`).

    The options grammar's scopes (`*.rig-options`):

    | Text | Scope |
    |---|---|
    | comment line | `comment.line.number-sign` |
    | `skip` `type` `rename` | `keyword.other.option` |
    | `struct` `union` `enum` | `storage.type.tag` |
    | a C name (`CName`, `FUNC` of `FUNC.PARAM`) | `entity.name.function.c` |
    | `.` in `FUNC.PARAM` | `punctuation.accessor` |
    | `PARAM` / `return` | `variable.parameter` / `keyword.other.return` |
    | a RigType's names / `*` `->` / numbers / `#c_call` / brackets and `.` `[](),:.` (A.5) | `entity.name.type` / `keyword.operator` / `constant.numeric` / `keyword.other.directive` / `punctuation` |
    | the Rig name of `rename` | `variable.other.rig` |
    | a line of no option's shape (A.5) | `invalid.illegal` |

    Each scope but punctuation's, the operators' and the URL's (underlined) is one VS Code's default themes colour (Dark Modern, Light Modern, Dark+, Light+, and both High Contrast ones): `comment`, `keyword`, `storage`, `string`, `constant.numeric`, `entity.name.function`, `entity.name.namespace`, `entity.name.type`, `variable` or `invalid`. `constant.other.*` and a bare `entity.name.*` get the text's own colour there, and so does `keyword.operator`: the themes colour only word-like operators (`keyword.operator.new`, `.sizeof`, `.cast` and the like), none of which `*` or `->` is, so they stay `keyword.operator`, as in Rig's own grammar, and plain.

    The options grammar doesn't check a RigType's brackets: rig's message does. A C name may be a Rig keyword (`skip context`). `struct`/`union`/`enum` can't be the C name itself.
15. **Language contributions:**
    - `{ "id": "rig-lock", "aliases": ["Rig Lock"], "filenames": ["rig.lock"], "configuration": "./language-configuration-hash.json" }` with grammar `source.rig-lock` at `./syntaxes/rig-lock.tmLanguage.json`;
    - `{ "id": "rig-options", "aliases": ["Rig Bindings Options"], "extensions": [".options"], "configuration": "./language-configuration-hash.json" }` with grammar `source.rig-options` at `./syntaxes/rig-options.tmLanguage.json`.

    `language-configuration-hash.json` is `{ "comments": { "lineComment": "#" } }`, plus `brackets` `[]` and `()` (harmless in a lock, useful in options types). `.options` is the issue's choice, and nothing built-in claims it (Fact 10). A more specific `filenamePatterns` isn't possible, since an options file is named freely.

## Review Focus

1. **A lock that rig refuses but the view shows as fine, or the other way round.** The port drifts from `load.cpp` in check order, the via-list rules or the gitea marker. Task 2's cross-check runs the parser and real rig on every repository lock and on the refused-lock table, and compares the verdict and the message.
2. **A lock in CRLF, with a BOM, or with a CR inside a line** (Git for Windows checks out with CRLF by default, spec 10.9; this repository's `.gitattributes` keeps LF, and Fact 9 says none of the tests has it). Expected: read as rig reads it, CR a blank, BOM skipped, and coloured fully, but for a CR alone inside a line, which VS Code takes for a line break, so both halves show as wrong. Task 1 (grammar on CRLF and BOM text) and Task 2 (parser table) each get a case.
3. **A lock with no libraries, or an empty `rig.lock` (`touch`).** Expected: the view shows `rig.lock names no libraries` or the refusal at line 1, never the "no rig.lock" welcome. Add still works, since `rig get` takes an empty lock as new. Task 3 tests both trees.
4. **The cache seen differently from rig:** a relative `RIG_CACHE`, `XDG_CACHE_HOME` relative, `LOCALAPPDATA` unset, or a link or file at a tree's name. Expected: every library is marked with rig's reason, never shown present. Task 2 tests `cacheDirectory` for both platforms' rules on any host (`path.win32`/`path.posix`) and `treeState` on a file, a directory and a link (the link skips where symlinks can't be made).
5. **Several workspace folders or projects:** nested folders resolving to one lock, an active file whose nearer lock is inside a folder (`tests/build/workspace_project/src/rig.lock`), or an active file outside every folder. Expected: one node per project, no duplicates, and actions in the right directory. Task 2 tests `shownProjects`, and Task 4 asserts each stand-in action's working directory.

---

### Task 1: rig.lock and options files highlighted

**Files:**
- Create: `editors/vscode/syntaxes/rig-lock.tmLanguage.json`, `editors/vscode/syntaxes/rig-options.tmLanguage.json`, `editors/vscode/language-configuration-hash.json`.
- Modify:
  - `editors/vscode/package.json`: languages and grammars (Decision 15); `version` `0.16.0`; `description` adds "rig.lock and options files";
  - `editors/vscode/vsix/extension.vsixmanifest:6,8`: version and description;
  - `editors/vscode/install.sh:26`, `editors/vscode/install.bat:26`: the three new files;
  - `editors/vscode/README.md`: the intro, a short "rig.lock and options files" paragraph, and the version note;
  - `editors/vscode/test/check.js`.

**Interfaces:**
- Produces, in `check.js`:
  - `tokenizeWith(g, rootScope, source)`, with `tokenize(source)` kept as `tokenizeWith(grammar(), ROOT_SCOPE, source)`;
  - `rulesOf(patterns, g)`, whose `$self` and `#name` resolve in `g`;
  - `scopesOf(source, word, tokenizer = tokenize)` and `assertScopes(source, expected, tokenizer = tokenize)`;
  - `tokenizeLock(source)` and `tokenizeOptions(source)`: `tokenizeWith` with `lockGrammar()` and `source.rig-lock`, or `optionsGrammar()` and `source.rig-options`, the tokenizers Step 2 passes;
  - `lockGrammar()`, `optionsGrammar()`, and `trackedFiles(test)`, a walk of `tests/` and `modules/` skipping `.build` that returns the absolute paths a predicate accepts. Task 2 uses `trackedFiles`.

- [ ] **Step 1: Generalise the tokenizer.** Thread `g` through `rulesOf`, `applyCaptures` and `scan`, with `flattened` keyed per grammar (a `WeakMap` from grammar to its `Map`). Run `node editors/vscode/test/check.js`. Expected: all existing checks pass, the same count as before.
- [ ] **Step 2: Write the failing checks.**
  - `every JSON file parses` lists the three new files.
  - `every regex of every grammar runs in JavaScript as it does in Oniguruma` covers all three grammars.
  - `package.json contributes rig-lock by name and rig-options by extension, with their grammars and the # comment` asserts Decision 15's objects exactly.
  - `the lock grammar colours every line of the repository's locks`. For each `rig.lock` from `trackedFiles`, every non-blank character has a scope besides the root, and none is `invalid.illegal`, except `2` in `tests/projects/bad_lock/rig.lock` and `sha256-AB` in `tests/projects/bad_dependency/rig.lock` (Fact 9).
  - `the lock grammar colours a lock's words`, with `assertScopes(…, tokenizeLock)` on:
    - `json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-` + 64 hex, then the same line with `  via chess,json`: names, URL, tag, checksum, `via`, `,`;
    - `x https://h/o/r gitea v1 sha256-…`: `gitea` is `storage.modifier.gitea`, `v1` a tag;
    - `x https://h/o/r gitea sha256-…`: `gitea` is the tag;
    - `module https://h/o/rig-module v1 sha256-…`: the first `module` is a name;
    - `module shapes`, then `module shapes # mine`: every word of the second is `invalid.illegal`;
    - `module program`, `module Preload`: the name is invalid;
    - tags: `release/1.0` valid; `a..b`, `v1.lock`, `.x`, `x.`, `/x`, `@`, `a@{b`, `a~b` invalid;
    - `sha256-AB`, and an uppercase hex checksum: invalid;
    - `via a,,b`: invalid;
    - `ftp://x` in the URL position: the line isn't dependency-shaped, so every word is invalid;
    - `rig.lock 2`: `2` invalid;
    - the whole `tests/projects/via_dependencies/rig.lock` text with CRLF line breaks and a leading BOM: the same scopes as with LF.
  - `the options grammar colours the repository's options files and the spec's example`. Every word of `raylib.options`, `thing.options` and spec 10.10's seven lines is scoped as Decision 14 says, with none invalid. Then `assertScopes` on:
    - `type IsKeyDown.key KeyboardKey`: `IsKeyDown` `entity.name.function.c`, `.` accessor, `key` parameter, `KeyboardKey` `entity.name.type`;
    - `type GetKeyPressed.return KeyboardKey`: `return` is `keyword.other.return`;
    - `type SetTraceLogCallback.callback (level:s32,text:*u8)->bool#c_call`: `->` is an operator, `#c_call` a directive;
    - `rename struct stat stat_t`: `struct` `storage.type.tag`, `stat_t` `variable.other.rig`;
    - `skip context`: `context` is a C name, not invalid;
    - `skp TraceLog`, `skip`, `rename a`: every word invalid.

  Run the checks. Expected: each new check fails (missing files or contributions).
- [ ] **Step 3: Write the two grammars and the configuration** (Decisions 14 and 15), with `"name"`, `"scopeName"`, `"patterns"` and `"repository"`, using only the rule keys `check.js` knows (`:559-562`). Add the contributions, the version, the descriptions and the install lists. Run the checks. Expected: all pass.
- [ ] **Step 4: The README paragraph and version note.** The Rig grammar itself doesn't change, so nothing is blessed. Run `bin\unit-tests.exe vscode_grammar`. Expected: pass.
- [ ] **Step 5: Commit** `Colour rig.lock and rig bindings options files in VS Code`. Push, open the draft PR, and start `## Changed`: "VS Code colours `rig.lock` and `rig bindings` options files (`.options`), and toggles their `#` comments."

### Task 2: libraries.js: the lock, the project, the cache and the tree

**Files:**
- Create: `editors/vscode/libraries.js`.
- Modify:
  - `editors/vscode/install.sh:26` and `install.bat:26` (add `libraries.js`);
  - `editors/vscode/test/check.js`: new section `--- The libraries: libraries.js ---`, placed after `program.js`'s (`:362-473`); the skip support (Decision 11); `libraries.js` added to the built-ins-only and `node --check` lists (`:1815-1840`). It isn't yet in `ownModules()`, since `extension.js` doesn't require it until Task 3.

**Interfaces** (all exported from `libraries.js`, none needing VS Code):
- `parseLock(bytes: Buffer) -> { ownModule: string|null, dependencies: Dependency[] } | { error: { line: number, message: string } }`, where `Dependency = { name, url, gitea: boolean, tag, checksum, via: string[], line: number }`. Strings are decoded as UTF-8 for display. The message has no `rig: error:` and no path.
- `readLock(lockPath) -> parseLock's result`, or `{ error: { line: 0, message: "cannot read 'PATH': REASON" } }`.
- `findProject(directory: string) -> { directory, lock } | null`, where `lock` is the absolute path of the regular file `rig.lock`.
- `shownProjects({ folders: string[], activeFile?: string, cache?: string }) -> Array<{ directory, lock: string|null, folder?: string }>` (Decision 2).
- `cacheDirectory(env, platform) -> { directory } | { error }`. Only `'win32'` and anything else (Linux) are told apart.
- `treeState(cache: {directory}|{error}, checksum) -> { state: 'present'|'missing'|'link'|'notDirectory'|'noModule'|'noCache', path?: string, reason?: string }`.
- `libraryTree(parsed, cache) -> Node[]`. Decision 4's model:
  - `{ kind: 'module', name }`;
  - `{ kind: 'library', direct: boolean, dependency, state, children: Node[] }`;
  - `{ kind: 'empty' }`;
  - `{ kind: 'error', line, message }`.
- `getArgs(target, name?) -> string[]`, `removeArgs(name) -> string[]`, `fetchArgs() -> string[]`.
- `validateTarget(text) -> string|undefined`, `validateName(text) -> string|undefined` (Decision 7).
- `rigError(stderr) -> string|undefined`: the last `rig: error: ` line's message.

- [ ] **Step 1: Write the failing parser checks.**
  - `the lock parser reads every lock of the repository as rig does`. Over `trackedFiles`, `parseLock` accepts all but the two refused locks, whose results are `{ line: 1, message: "rig.lock format 2 isn't one this rig reads; it reads 1" }` and `{ line: 2, message: "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits" }`. `via_dependencies` gives `bytes` and `utf8` `via: ['json']`, and `sneaky` and `json` direct. `own_module` gives `ownModule: 'shapes'`.
  - `the lock parser refuses what rig refuses, with rig's message`. A table of `[text, line, message]`, each message copied from `load.cpp`/spec 10.1 and 10.9:
    - empty text, and comments only: `1`, `expected 'rig.lock 1', the lock file's format`;
    - `rig.lock 1 x`;
    - `module` alone; `module a b`; `module x-y`; `module program`; `module Preload`;
    - a module line after a dependency: `a module line comes right after 'rig.lock 1'`;
    - five words;
    - a sixth word that isn't `via`;
    - a name `x-y`; `Preload`; the own module's name;
    - `ftp://x`; `gitea` with `file://`;
    - a URL and a tag that aren't UTF-8 (bytes `0xff`);
    - `a..b`;
    - an uppercase checksum;
    - `via a,,b`; `via ,a`; `via a-b`;
    - a name twice (`it's first at line 2`); `lib` then `LIB`; the same URL and tag; the same checksum.

    And a few accepted ones: BOM, CRLF, CR between words, tabs, a missing final newline, `x https://h/o/r gitea sha256-…` (tag `gitea`, `gitea: false`), a dependency named `module` right after the format line, and lines out of order.
  - Run. Expected: FAIL, `Cannot find module '…/libraries.js'`.
- [ ] **Step 2: Implement `parseLock` and `readLock`**, following `load.cpp:86-435` check by check, in rig's order (Fact 5). A comment above each function names the `load.cpp` function it mirrors. Run. Expected: the parser checks pass.
- [ ] **Step 3: Write the cross-check with the real rig** (Decision 11, Review Focus 1): `the lock parser and rig agree on every lock`.
  - For each repository lock and each refused-table entry, written into a temporary project's `rig.lock` (`RIG_CACHE` an empty temporary directory), run `RIG check DIR/libraries-view.rig --stdin` with stdin `main :: () {}\n`, its working directory `DIR`. (Probed on Windows at `023db6f3`: rig accepts the 24 others and refuses the two of Fact 9 this way.)
  - Accepted by the parser: rig's stderr has no line starting `rig: error: LOCK:`.
  - Refused: rig's stderr is exactly `rig: error: LOCK:LINE: MESSAGE` with the parser's line and message, CRLF made LF.
  - It skips without a `bin/rig` unless required. Run it on Windows with `RIG_VSCODE_RIG_TESTS=required`. Expected: pass. When it fails, fix the port, never the table.
- [ ] **Step 4: Write the failing project, cache and tree checks.**
  - `findProject finds the nearest rig.lock at or above a directory`, in a temporary tree:
    - a lock at the start;
    - a lock two levels up;
    - a directory named `rig.lock` passed over for the lock above it;
    - none (`null`).
  - `shownProjects shows the active file's project, then each folder's`:
    - one folder with no lock: `[{ directory: F, lock: null, folder: F }]`;
    - one folder whose `src/` has its own lock, with the active file in `src/`: only `src`'s project;
    - the same with the active file elsewhere in the folder: the folder's;
    - two folders, one nested in the other's project: deduplicated;
    - an active file outside every folder, under a lock: that project first, then the folder's;
    - an active file outside every folder, under no lock: not shown.
  - `cacheDirectory follows rig's rules on both systems`. Each case of Fact 7 as `(env, platform)`:
    - Windows: `RIG_CACHE=C:\c`, `RIG_CACHE=\\srv\c`, `RIG_CACHE=c` (error), `RIG_CACHE=\c` (error), `LOCALAPPDATA=C:\L` (`C:\L\rig\cache`), and none (rig's message);
    - Linux: `XDG_CACHE_HOME=/x` (`/x/rig`), `XDG_CACHE_HOME=x` with `HOME=/h` (`/h/.cache/rig`), and none;
    - and `RIG_CACHE=''` counting as unset.

    Paths are compared through `path.win32`/`path.posix`, so every case runs on either host.
  - `treeState tells a tree from a missing one, a file and a link`, in a temporary cache. A link is made with `fs.symlinkSync(…, 'dir')`, or `'junction'` on Windows; if neither can be made, that case is skipped.
  - `libraryTree puts each via library under every direct library that needs it`, from a parsed text:
    - `json` direct; `chess` direct; `utf8 via chess,json`; `bytes via json`; `orphan via gone`; `module shapes`.

    Expected order: module `shapes`; `chess` [`utf8`]; `json` [`bytes`, `utf8`]; `orphan`. The states come from a cache holding only `json`'s tree. Also:
    - a lock with no lines gives `[{ kind: 'empty' }]`;
    - a refused one gives `[{ kind: 'error', line, message }]`;
    - with `{ error }` for the cache, every library is `noCache`.
  - `the actions' command lines and checks`:
    - `getArgs('file://x@v1')` is `['get', 'file://x@v1']`, and `getArgs('file://x@v1', 'j')` is `['get', 'file://x@v1', 'as', 'j']`;
    - `removeArgs('json')` and `fetchArgs()`;
    - `validateTarget`: `file://vendor/rig-json` and `file://x@` get rig's no-tag message with the URL quoted; `ftp://x@v1` the scheme message; `file://my dir/rig-x@v1` and `https://github.com/o/rig-x@release/1.0` are accepted;
    - `validateName`: `''` and `json` are accepted; `x-y`, `program` and `Preload` get their messages;
    - `rigError` takes the last `rig: error: ` line from `\r\n` output.

  Run. Expected: these fail.
- [ ] **Step 5: Implement them.** Run. Expected: all pass, on Windows with `RIG_VSCODE_RIG_TESTS=required`.
- [ ] **Step 6: Commit** `Read rig.lock, the project and the cache for VS Code`. Push.

### Task 3: The Rig Libraries view

**Files:**
- Modify:
  - `editors/vscode/package.json`: `views.explorer`, `viewsWelcome`, the activation events (Decision 3), and the `untrustedWorkspaces` description (Decision 10). The commands and menus come in Task 4;
  - `editors/vscode/extension.js`: a section `--- The Libraries view ---` before `activate`, with `class LibrariesView` (the `TreeDataProvider`), and its wiring in `activate`; the header comment (`:1-33`) gains the view and `libraries.js`; `forTests` unchanged;
  - `editors/vscode/test/check.js`, the stand-in:
    - `TreeItem`, `TreeItemCollapsibleState`, `ThemeIcon`, `ThemeColor`, `MarkdownString` (if used), and `window.createTreeView`, which records `activated.treeViews[id] = options.treeDataProvider`;
    - `window.onDidChangeActiveTextEditor` (`listen('activeEditor')`) and `window.onDidChangeWindowState` (`listen('windowState')`);
    - `executeCommand('setContext', key, value)` recorded in `stub.contexts[key]`, never in `stub.commands`, so existing comparisons are untouched;
    - `createFileSystemWatcher` fires per pattern: `**/*.rig` keeps `fsCreate`/`fsChange`/`fsDelete`, and any other pattern gets `watch:EVENT:PATTERN`, with `PATTERN` the glob, or `DIR|GLOB` for a `RelativePattern`. Each watcher records `disposed` too. `activate` still makes the `**/*.rig` watcher first: `activate listens to the documents for the live check` (`check.js:2390-2393`) takes `activated.watchers[0]` as it;
    - `findFiles` (`:2108-2112`) takes a string glob too, Decision 3's `**/{rig.lock,*.rig}` at activation, finding `rig.lock` and `.rig` files in every stub folder (none at activation). Today it reads `include.base` and would throw on a string. `stub.searches` still records the call, which comes before any check's `reset()`, so the live check's search check (`:3116-3125`, every search a `**/*.rig` `RelativePattern` with no exclude) is untouched;
    - `ownModules()` now expects `libraries.js`.

**Interfaces:**
- Consumes: Task 2's `readLock`, `shownProjects`, `cacheDirectory` and `libraryTree`.
- Produces:
  - `class LibrariesView { constructor(output, live); refresh(); projects: Project[]; getChildren(element?); getTreeItem(element); dispose() }`. Its elements are `{ project, node }` pairs, or `{ project }` for a project node.
  - Task 4's commands take one of those elements, or `undefined`.
  - `refresh()` recomputes the projects and fires `onDidChangeTreeData` only on a change.

- [ ] **Step 1: Write the failing checks**, with the stand-in and temporary folders:
  - `package.json shows Rig Libraries in the Explorer in a Rig workspace`:
    - `views.explorer` is `[{ id: 'rigLibraries', name: 'Rig Libraries', when: 'rig.libraries.relevant' }]`;
    - `activationEvents` include both `workspaceContains` entries;
    - `viewsWelcome` has the four entries of Decision 5;
    - `registered('createTreeView')` is `['rigLibraries']`.
  - `the view shows the lock's libraries, with via libraries under each that needs them`:
    - one folder holding `tests/projects/via_dependencies/rig.lock`'s text, and `RIG_CACHE` a temporary directory with `json`'s tree only (saved and restored around the check);
    - `getChildren()` gives `json` (description `v0.1.0`, context value `rigLibrary.direct`, children `bytes` and `utf8` with `v1.2.0 · via json` and `rigLibrary.via`) and `sneaky`;
    - every one but `json` has ` · not in the cache` and the `warning` icon;
    - `utf8`'s tooltip names `json`.
  - `the view says why a lock is refused, and that a lock has no libraries`: `bad_dependency`'s text gives one item, `rig.lock:2: 'sha256-AB' isn't a checksum; …`, whose command opens the lock at line 2. `rig.lock 1` alone gives `rig.lock names no libraries`. Empty text gives the line-1 refusal.
  - `with no rig.lock the view is empty and says so`: `getChildren()` is `[]`, and `stub.contexts['rig.libraries.state']` is `'noLock'`. With no folder and no active file, it is `'noProject'`.
  - `the view follows the active editor and the lock`:
    - the active document in a nested project (`src/rig.lock`) switches the view to it;
    - firing `watch:change:**/rig.lock` re-reads it after the debounce, and calls `live.refreshAll` (an open `.rig` document is checked again: the stand-in's `calls.log` gains a `check` line);
    - with two folders, `getChildren()` gives two `rigProject` nodes;
    - a shown project outside every folder gets a `RelativePattern` watcher, disposed when it's no longer shown.
  - `the view lists libraries in an untrusted workspace`: `stub.trusted = false`, and the tree is as above.

  Run. Expected: these fail.
- [ ] **Step 2: Implement `LibrariesView` and the wiring** (Decisions 2-5, 9 and 10). Use `vscode.window.createTreeView('rigLibraries', { treeDataProvider, showCollapseAll: true })`. Set `rig.libraries.relevant` as Decision 3 says. Give each item a stable `id` (`LOCK#NAME`, `LOCK#PARENT/NAME`). Run. Expected: all checks pass, the old ones included.
- [ ] **Step 3: README.** Add a "Libraries" section: what the view shows, the project rule, multi-root, the cache marks and why, trust, and that it follows the lock. Commit `Show a Rig project's libraries in VS Code's Explorer`. Push, and update `## Changed`.

### Task 4: Add, Remove and Fetch, and the docs

**Files:**
- Modify:
  - `editors/vscode/package.json`: the three commands and their menus (Decision 5);
  - `editors/vscode/extension.js`: `addLibrary`, `removeLibrary`, `fetchLibraries` and the shared `runLibraryAction(project, args)` (Decision 6), registered in `activate` as `registerCommand('rig.addLibrary', …)` with the name written out (`check.js:1560-1564` reads literals);
  - `editors/vscode/test/check.js`:
    - the stand-in gains `showInputBox` (answers from `stub.inputs`, and records each `validateInput`), `showQuickPick` (from `stub.picks`), `showWarningMessage` (records in `stub.warnings`, answers from `stub.answers`), `setStatusBarMessage` (`stub.status`), `withProgress` (a token with `stub.cancel` and `onCancellationRequested`), and `ProgressLocation`;
    - the command check (`:1570-1582`) expects six commands. A menu item passes when its `when` names `rig` files, or names `isWorkspaceTrusted` for the library commands;
    - a ustar `tarGz(entries)` helper and `libraryArchives(dir)`, which writes `json` v0.1.0 (its lock naming `utf8` by `file://../rig-utf8`, at the checksum of `utf8`'s files by spec 10.9's recipe, computed with Node's `crypto`) and `utf8` v1.2.0 as `DIR/rig-json/v0.1.0.tar.gz` and `DIR/rig-utf8/v1.2.0.tar.gz`, each with `module.rig` and `rig.lock` (`module NAME`) at its top;
  - `.github/workflows/ci.yml:158-161`: `env: RIG_VSCODE_RIG_TESTS: required`, with a comment that the extension's checks run the `bin/rig` built above against `file://` archives they write, offline;
  - `editors/vscode/README.md`: the actions in "Libraries", and "Checking it" (the real-rig checks, the variable);
  - `README.md:175` and `site/features.md` (Decision 12), and `CONTRIBUTING.md:131`: `RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js` after a build, to run the real-rig checks.

**Interfaces:**
- Consumes: Task 2's `getArgs`, `removeArgs`, `fetchArgs`, `validateTarget`, `validateName` and `rigError`; Task 3's `LibrariesView` and its elements; `findCompiler`, `startProcess`, `endProcess`, `compilerFailure`, `compilerError`, the `Rig` output channel, and `LiveCheck.refreshAll`.
- Produces: `rig.addLibrary(element?)`, `rig.removeLibrary(element?)` and `rig.fetchLibraries(element?)`. Each returns a promise that settles when rig has ended and the view and the live check have refreshed, which is what the checks wait for.

- [ ] **Step 1: Write the failing checks with stand-ins.** These are Node scripts `get.js`, `remove.js` and `fetch.js` in each project directory of a temporary folder, with `rig.compilerPath` set to Node, as `withStandIn` does (Node runs `node get …` as `get.js` in the working directory, as it runs `check.js`). Each appends `{ cwd, args }` (`args` with its own command first, `['get', …]`) to `actions.log`, apart from the live check stand-in's `calls.log` and `answers.log` (`check.js:2446-2536`), which the re-check after an action writes in the same folder. Then it prints by its arguments: `added json v0.1.0` / status 0; for `nothere`, `rig: error: 'nothere' (v1): cannot read 'X': no such file` / status 1; for `usage`, the usage / status 2; for `slow`, it waits 5 s, then appends to `actions-answered.log`.
  - `Add runs rig get TARGET [as NAME] in the project's directory`:
    - `stub.inputs = ['file://../a/rig-json@v0.1.0', '']` gives `['get', 'file://../a/rig-json@v0.1.0']`. Its `cwd` is the folder;
    - with the name `j`, `['get', …, 'as', 'j']`;
    - the output channel has `> NODE get … (in DIR)` and `added json v0.1.0`;
    - `stub.status` is `Rig: added json v0.1.0`;
    - an open `.rig` document is checked again afterwards;
    - an input of `undefined` (Escape) runs nothing.
  - `Add's input boxes check the target and the name`: the recorded `validateInput`s give Task 2's messages.
  - `Add from a project node runs in that project; from the title with two projects it asks which`: the quick pick lists both. The answer's directory is the `cwd`.
  - `Remove asks first, and runs rig remove NAME`:
    - on the `json` element, `stub.answers = [undefined]` runs nothing;
    - `['Remove']` runs `['remove', 'json']`;
    - the warning's text is Decision 8's;
    - from the palette, the quick pick lists only direct libraries;
    - a `rigLibrary.via` element is refused (no menu offers it, but the command checks).
  - `Fetch runs rig fetch, and says when there was nothing to fetch`: `['fetch']`, then `stub.status` is `Rig: every library is in the cache` when the stand-in printed nothing.
  - `a failing action shows rig's error, and Show Output`:
    - `nothere` gives `stub.errors` `["Rig: 'nothere' (v1): cannot read 'X': no such file"]`. Answering `Show Output` shows the channel;
    - `usage` gives `Rig: rig get failed (status 2); see the output channel Rig.`;
    - a missing compiler goes through `compilerError`.
  - `cancelling an action ends rig`: `slow` with `stub.cancel` set ends the process (the stand-in's `actions-answered.log` never written), and the view refreshes.
  - `one action at a time`: a second action during `slow` gives `Rig: rig get is still running.`
  - `the library commands refuse in an untrusted workspace`: `stub.trusted = false`; each command shows Decision 10's message with `Manage Workspace Trust` and runs nothing.

  Run. Expected: these fail.
- [ ] **Step 2: Implement the commands, the menus and `runLibraryAction`** (Decisions 5-8 and 10). Run. Expected: all checks pass.
- [ ] **Step 3: Write the real-rig integration check** (Decision 11): `the actions work with the real rig against file:// archives, offline`. In a temporary directory with `libraryArchives`, a project folder, `RIG_CACHE` and `stub.compilerPath = bin/rig`:
  1. Add `file://../archives/rig-json@v0.1.0`. Expected: the channel has `added json v0.1.0` and `added utf8 v1.2.0 via json`, and the tree shows `json` with `utf8` under it, both present.
  2. Delete `RIG_CACHE`'s trees, then refresh the view. Expected: both are marked ` · not in the cache`.
  3. Fetch. Expected: `fetched json v0.1.0` and `fetched utf8 v1.2.0`, and both present.
  4. Add `file://../archives/rig-nothere@v1`. Expected: one `stub.errors` entry matching `/^Rig: .*cannot read/`, and the lock unchanged.
  5. Remove `json` (answer `Remove`). Expected: `removed json v0.1.0`, and the tree is `rig.lock names no libraries`.

  It skips without `bin/rig` unless required. Run it on Windows with the variable set. Expected: pass.
- [ ] **Step 4: Docs** (Files, above). Make `ci.yml`'s change. After the push, check its YAML parses in the WSL worktree: `git -C ~/rig-wt/288 pull -q --ff-only && python3 -c 'import sys,yaml; yaml.safe_load(open(sys.argv[1]))' ~/rig-wt/288/.github/workflows/ci.yml` (or `actionlint`, if installed).
- [ ] **Step 5: Commit** `Add, remove and fetch a project's libraries from VS Code`. Push. Update `## Changed`: "The Rig Libraries view in VS Code's Explorer lists the project's libraries (those brought in `via` another under each that needs them, and the ones missing from the cache), and adds, removes and fetches them with `rig get`, `rig remove` and `rig fetch`, also from the Command Palette."
- [ ] **Step 6: Watch CI.** The `linux` job's `VS Code extension` step must run every check with none skipped (the real-rig checks are required there).
- [ ] **Step 7: Manual verification, on both systems** (the maintainer's, or the main session's; never a subagent's). The steps run in this order, each from where the one before left off, against a cache of their own, never the user's. The same list, unticked, is in the PR body's Tests section as "Manual checks (maintainer)", where the results go.
  - **Windows** (PowerShell):
    1. Set up. In the worktree, after a `bin\run-tests` (which writes `.build\tests\archives`): make `C:\scratch\libs\project`, copy `.build\tests\archives` into it as `archives`, and give it `.vscode\settings.json` with `{ "rig.compilerPath": "C:\\dev\\rig-wt\\288\\bin\\rig.exe" }`. Run `editors\vscode\install.bat`. Close every VS Code window, then start one with a scratch cache, which the extension and the rig it starts both see: `$env:RIG_CACHE='C:\scratch\libs\cache'; code C:\scratch\libs\project`. Trust the folder.
    2. Expected: no Rig Libraries view in the Explorer (no `rig.lock` or `.rig` file). Create `main.rig` with `main :: () {}`. Expected: the view shows, with "This project has no rig.lock." and an Add Library button.
    3. Add Library. Type `file://archives/json`. Expected: the box says `'file://archives/json' names no tag; write URL@TAG, ...`. Add `@v0.1.0`, Enter. In the name box type `x-y`. Expected: `'x-y' isn't a module's name`. Clear it, Enter. Expected: a notification "Rig: rig get file://archives/json@v0.1.0" while rig runs, then `Rig: added json v0.1.0` in the status bar; the view has `json` (`v0.1.0`) with `bytes` and `utf8` under it (`v1.0.0 · via json`, `v1.2.0 · via json`); the output channel Rig has the command and rig's lines.
    4. Open `rig.lock`. Expected: the status bar's language is Rig Lock; the names, the URLs (underlined), the tags, the checksums and `via` are coloured, and "Developer: Inspect Editor Tokens and Scopes" gives a tag `string.unquoted.tag.rig-lock` and a checksum `constant.numeric.checksum.rig-lock`; `Ctrl+/` toggles a `#`. Save a copy as `foo.lock` (File > Save As). Expected: `foo.lock` isn't Rig Lock, and isn't coloured. Close it and delete `foo.lock`.
    5. Hover `utf8`. Expected: no bin button, and its context menu has no Remove Library. Hover `json`. Expected: a bin button, and Remove Library in its context menu (don't click it).
    6. Make `main.rig` `#import "json";` and `main :: () {}`, and save. Expected: no error.
    7. Delete `C:\scratch\libs\cache\sha256-…`, the directory named by the checksum in `json`'s tooltip. Switch to another window and back. Expected: `json` is `v0.1.0 · not in the cache`, with a warning icon, and its tooltip ends `'json' (v0.1.0) isn't in the cache, at C:\scratch\libs\cache\sha256-…: Fetch Libraries (the view's refresh button) puts it there`. Click Fetch Libraries (the refresh button in the view's title). Expected: `Rig: fetched json v0.1.0` in the status bar, and the mark goes.
    8. Delete `module.rig` from that directory, and switch windows again. Expected: `json` is marked, its tooltip ending `has no module.rig in the cache, at ...; delete it and run rig fetch`. Fetch. Expected: `Rig: every library is in the cache`, and the mark stays. Delete the directory, then Fetch. Expected: the mark goes.
    9. Add `file://archives/nothere@v1`, with no name. Expected: an error notification, `Rig: ` and rig's message (`... cannot read ...`), with a Show Output button, which shows the channel Rig, ending `rig exited with status 1`. `rig.lock` is unchanged.
    10. Add to `rig.lock` the line `slow https://192.0.2.1/o/rig-slow gitea v1 sha256-` followed by 64 `0`s, and save. Expected: `slow` shows, `· not in the cache`. Fetch. Expected: the notification stays while rig waits for the address (up to 30 seconds); click its Cancel. Expected: it goes at once, the channel says `rig fetch was stopped`, and no error shows. (If rig fails at once instead, the network refuses that address: try another that doesn't answer.) Take the line out and save.
    11. Add `file://archives/greetings@v0.1.0` with the name `hello`. Expected: `Rig: added hello v0.1.0`, and `hello` in the view.
    12. In the Command Palette, run "Rig: Remove Library". Expected: a list of `hello` and `json` (not `bytes` or `utf8`). Pick `hello`. Expected: a modal question, "Remove hello v0.1.0 from rig.lock?", which says the cache keeps the files. Answer Remove. Expected: `Rig: removed hello v0.1.0`, and `hello` goes from the view.
    13. Change `json`'s tag in `rig.lock` to `a..b`, and save. Expected: the view's one item is the error, `rig.lock:N: 'a..b' isn't a tag's name`, and the editor marks `a..b`; clicking the item opens the lock at that line. Undo, and save.
    14. In the integrated terminal, in the project, run `C:\dev\rig-wt\288\bin\rig.exe vendor`. Open `modules\json\module.rig`. Expected: the view still shows the project's libraries, `json` with `bytes` and `utf8` under it, not the copy's own lock. Close it and delete `modules`.
    15. From the PowerShell of step 1 (RIG_CACHE set), run `code -n C:\scratch\libs\cache`. Expected: in that window, the view says "This folder holds a library's files, in rig's cache or copied by rig vendor, so it's no project: ...", with no Add Library button. Close that window.
    16. On `json`, click the bin, and answer Remove. Expected: `Rig: removed json v0.1.0`; the view says `rig.lock names no libraries`, and `main.rig`, unedited, now shows the import's error.
    17. File > Add Folder to Workspace: `C:\dev\rig-wt\288`. Expected: one node per project, `project` and `288`, the second with `no rig.lock: Add Library makes one`. Open `tests\build\workspace_project\src\main.rig`. Expected: that project's node, named `288`, with `tests\build\workspace_project\src` beside it. Remove the folder from the workspace.
    18. "Workspaces: Manage Workspace Trust" → Don't Trust. Expected: the list stays, the view has no buttons, and the Command Palette offers no "Rig: Add Library", "Rig: Remove Library" or "Rig: Fetch Libraries". Trust it again.
    19. Open `C:\dev\rig-wt\288\modules\raylib\raylib.options` and `C:\dev\rig-wt\288\tests\libraries\bindings_program\modules\thing\thing.options`. Expected: `skip`, `type` and `rename` coloured as keywords, the C names as functions, the Rig types as types and a `rename`'s Rig name as a variable; `Ctrl+/` toggles `#`.
  - **Linux** (a WSL window; `code` and `python3` in WSL): the same steps, in `~/rig-scratch/libs/project` with `rig.compilerPath` `/home/USER/rig-wt/288/bin/rig`, after `./editors/vscode/install.sh`; `bin/rig vendor` in step 14. VS Code's server in WSL keeps the environment it started with, so first close every WSL window and end the server, from a WSL terminal outside VS Code: `pkill -f .vscode-server` (then `pgrep -f .vscode-server` prints nothing). In that terminal, `export RIG_CACHE=$HOME/rig-scratch/libs/cache` and `code ~/rig-scratch/libs/project`. Then steps 1-7 once more, in a new `~/rig-scratch/libs/project2`, with XDG's cache: close every WSL window, end the server as before, and in that terminal `unset RIG_CACHE`, `export XDG_CACHE_HOME=$HOME/rig-scratch/libs/xdg` and `code ~/rig-scratch/libs/project2`. Expected: a library's tooltip in step 7 names `~/rig-scratch/libs/xdg/rig/sha256-…`, where rig looks too.
  - Record the results in the PR body's "Manual checks (maintainer)".

## Not in this plan

- Changing a library's version (that's `rig get URL@NEWTAG`), `rig vendor`, `rig bindings` (the issue's out of scope), and `--gitea` in Add. A Gitea library is added from the terminal and shown like any other, marked `gitea` in its tooltip.
- `rig fetch --verify`.
- Showing a vendored copy (`modules/NAME`) in the view.
- Making the options grammar check a RigType's brackets, or the lock grammar judge across lines (Decision 14).
- A Windows CI job: CI stays Linux-only, so Windows runs locally.

## Questions for the maintainer

1. **When the view is shown.** The extension is installed for every workspace, and a view contributed to the Explorer shows in all of them.
   - **(a) Only in a Rig workspace** (Decision 3): one with a `rig.lock` or a `.rig` file, through `workspaceContains` activation and a context key. Other projects never see it.
   - **(b) Always.** Simpler, no activation events, and the welcome text explains it. But every non-Rig workspace gets a "Rig Libraries" section until the user hides it.
   - **Recommendation: (a).** The plan is written for (a). (b) drops the `when` and the two activation events.
2. **Running `check.js` on Linux before CI.** WSL has no Node (Fact 11), and installing packages globally is against the rules here.
   - **(a) A Node tarball** from nodejs.org, unpacked into `~/rig-scratch/node`, with nothing installed, run as `~/rig-scratch/node/bin/node editors/vscode/test/check.js` in `~/rig-wt/288` with `bin/rig` built there.
   - **(b) CI only.** Its `linux` job runs every check with the real rig required. Local Linux testing is then only the manual WSL steps.
   - **(c) `sudo apt install nodejs`** in WSL (a global install, the maintainer's call).
   - **Recommendation: (a).** The checks touch path and cache rules that differ by system, and (a) catches a Linux failure before the push at no cost to the system.
3. **The Refresh button's name.** The issue calls the view title's button Refresh, and the palette command "Rig: Fetch Libraries". The plan uses one command, so the button's tooltip reads "Fetch Libraries" with the `refresh` icon.
   - **(a) One command, "Fetch Libraries"** (the plan). It says what the button does, and the view needs no plain reload, since it follows the lock and the window's focus.
   - **(b) A second command `rig.refreshLibraries`**, titled "Refresh", for the button alone, running the same `rig fetch`.
   - **Recommendation: (a).**
4. **Re-checking open files when the lock changes outside an action** (Decision 9). The issue asks for a re-check after an action. The plan also re-checks after any change to the lock, such as a `git pull` or an edit, since that changes what `#import`s find.
   - **(a) Yes** (the plan), debounced.
   - **(b) Only after actions**, as the issue words it. A changed lock then shows stale errors until each file is edited or saved.
   - **Recommendation: (a).**

## Settled by the maintainer

1. **Where the view shows:** only in workspaces with a `rig.lock` or a `.rig` file.
2. **Linux `check.js` before CI:** Node is unpacked from its official tarball under `~/rig-scratch` (nothing installed, PATH unchanged) to run `check.js` locally in WSL; CI's `linux` job runs it too.
3. **Refresh:** one command, "Fetch Libraries", whose title-bar button has the refresh icon and that tooltip; it's the same command as in the Command Palette.
4. **Re-checking:** any change to `rig.lock`, from the view's actions or from outside (a `git pull`, a `rig get` in the terminal), reloads the view and re-runs the live check on open `.rig` files.
