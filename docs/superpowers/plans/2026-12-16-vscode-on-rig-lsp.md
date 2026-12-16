# VS Code on rig lsp: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #312 (design section 6). The VS Code extension stops checking by itself and starts `rig lsp` through Microsoft's `vscode-languageclient`. The live check goes: `extension.js`'s check loop, `program.js`'s search for a loaded file's program, and `diagnostics.js`'s parsing of `rig check`'s output. In its place one server per window gets the settings `rig.check`, `rig.checkTimeout`, `rig.main` and the new `rig.exclude`, and Workspace Trust as `runCompileTimeCode`. The server publishes every project file's errors, open or not. The new `rig.inlayHints` setting gates the hints #314 will serve. The extension is bundled with esbuild into `out/extension.js`, its packages pinned in a committed lockfile; the install scripts, CI and the release build that bundle. Tasks, debugging, the Libraries view, the grammars and the snippets work as before. Rig's own repository gets `.vscode/settings.json` with `"rig.exclude": ["tests/**", "examples/**"]`, so opening it checks 4 programs, not some 800. The extension's version becomes 0.18.0. Hover, definition, references, completion and rename are #313-#315: the client shows each once the server announces it, with no change here.

**Architecture:**
- **The bundle** (Task 1). `package.json` gains `dependencies` (`vscode-languageclient` 12.0.0) and `devDependencies` (`esbuild` 0.28.2), exact. `package-lock.json` is committed. A small `bundle.js` runs esbuild's API and writes `out/extension.js` with `out/THIRD-PARTY-NOTICES.txt`, the licences of the packages the bundle holds. `npm ci` then `npm run bundle` is what `install.sh`, `install.bat`, CI and the release run. `node_modules/` and `out/` aren't committed.
- **The client** (Task 2, `extension.js`'s section "The language server", replacing "The live check"). `RigServer` owns one `LanguageClient`: `rig lsp` from the compiler `findCompiler` finds, stdio, for `.rig` files on disk. Its settings object goes as `initializationOptions` and again as `workspace/didChangeConfiguration` whenever it changes. A new compiler restarts it. After a Libraries action it sends `workspace/didChangeWatchedFiles` for the project's `rig.lock`, so `rig lsp` checks again what `rig fetch` may have fixed.
- **Trust and the compiler** (Task 3). In Restricted Mode the server runs with `runCompileTimeCode: false`, and only with a `rig` outside every workspace folder; granting trust sends `true` or restarts with the folder's `rig`. The server restarts when its compiler's file changes on disk, and `build.bat` moves a running `bin\rig.exe` aside, so building Rig with VS Code open works.
- **The new settings** (Task 4): `rig.exclude` and `rig.inlayHints`; Rig's `.vscode/settings.json`.
- **The docs and the version** (Task 5).
- **Five tasks**, each a commit.

**Tech Stack:** JavaScript (CommonJS, Node 20 in VS Code 1.91's extension host), `vscode-languageclient` 12.0.0, esbuild 0.28.2, npm 11 (lockfile v3); `editors/vscode/test/check.js` (plain Node and `assert`); `build.bat`; GitHub Actions; Markdown.

**Spec:**
- GitHub issue #312 (`gh issue view 312 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`: section 6, section 4 (Compile-time code, Checking), section 5 (Inlay hints), Testing ("VS Code").
- #320's plan `docs/superpowers/plans/2026-12-10-lsp-server-foundation.md`: Decision 12 (the settings), "Settled by the maintainer" 1 (`rig.exclude`, and Rig's `.vscode/settings.json`, "with #312").
- #311's plan `docs/superpowers/plans/2026-12-15-lsp-diagnostics.md`: Decisions 1, 8 and 13 (what is published, the outcome diagnostics, `rig/idle`).

## Global Constraints

- **Base:** `main` at `3d330a9f`. Every line number below was checked there.
  - Branch `issue/312-vscode-lsp` (draft PR #328), worktree `C:\dev\rig-wt\312` (WSL: `~/rig-wt/312`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-16-vscode-on-rig-lsp.md`.
- **Unchanged:**
  - The compiler and `rig lsp` (`src/`), their tests, and every command's behaviour. The one change outside `editors/vscode` that touches building is `build.bat`'s move of a running `bin\rig.exe` (Task 3).
  - Tasks and problem matchers, the build, run and debug commands, the debugger, the Libraries view's list and actions, the grammars, the snippets, `extensionKind`.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included. `extension.js`'s header (`:1-44`) says what the file holds; it's rewritten for the client.
  - The extension's README keeps its sections' depth; the root README keeps one line for the extension.
- **Release notes:** a list in the PR body under `## Changed`:
  - The VS Code extension (0.18.0) checks as you type through `rig lsp`: every file of each program, open or not, shows its errors, the same error once, and a `#load`ed file is checked as part of every program that loads it. In Restricted Mode it still checks, without running `#run` code. New settings: `rig.exclude`, globs of files to leave out, and `rig.inlayHints`, for the type hints to come. It needs VS Code 1.91 or later and a `rig` with `rig lsp`; installing it from the repository needs Node.js (npm) (#312).
- **Hosts.** Node isn't in WSL, so `check.js` runs on Windows here and on Linux in CI, as today. Point `RIG_CACHE` at a fresh scratch directory every time (the session's scratch directory on Windows, `~/rig-scratch` in WSL), never the real cache.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\312`). The worktree's `bin\rig.exe` is what `check.js`'s real-rig checks run (and, copied, the by-hand steps), so build once (and again after Task 3's `build.bat` change):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\312\build.bat
    Push-Location editors\vscode; npm ci --no-audit --no-fund; Pop-Location
    $env:RIG_CACHE = "SCRATCH\rig-cache-312"; $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
  - **Linux:** CI's `VS Code extension` step, after the push. In WSL (`~/rig-wt/312`, no Node), once at the end: `./build.sh`, `bin/unit-tests` and `bin/run-tests` (`RIG_LLVM_DIR` exported), and `editors/vscode/install.sh --vsix ~/rig-scratch/x.vsix` without `npm` gives Decision 3's message and exit 1.
  - **By hand in VS Code**, never the user's own VS Code or profile, and never on `C:\dev\rig`: `install.bat --user-data-dir SCRATCH\vscode-data --extensions-dir SCRATCH\vscode-ext` (the scratch install; `install.bat` passes its arguments to `code`), and `code` started with the same two options on a scratch copy of a project (rig-json's, or `git archive HEAD` of the worktree). A running `rig lsp` locks its `rig.exe`: run it only from a copy's `bin`, or stop it by its PID before building the worktree.
  - Task 3 also runs the Windows suites (`.\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; .\bin\run-tests.exe` with `RIG_DEBUGGER_TESTS`, `RIG_NETWORK_TESTS` and `RIG_RAYLIB_TESTS` `required`), and `build.bat release` once, since the release builds with `build.bat`.
  - The machine is short of memory: one build or one suite at a time.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #312` and the `## Changed` list. Label `editor`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `3d330a9f`, 2026-12-16)

The probes ran on Windows in a scratch copy of `editors/vscode`, with Node 26.13, npm 11.9, VS Code 1.151 and the checkout's `bin\rig.exe` at `3d330a9f`. A throwaway extension started `rig lsp` through the client in an Extension Development Host with a scratch profile. Nothing of it is in the repository.

1. **vscode-languageclient.**
   - 12.0.0 is the latest (2026-11-27). 10.x, 11.x and 12.0.0 all need `engines.vscode` `^1.91.0`; 9.0.1 needed `^1.82.0`. The extension declares `^1.75.0` (`package.json:13-15`, the manifest `vsix/extension.vsixmanifest:13`).
   - The client checks it when it starts: `REQUIRED_VSCODE_VERSION = '^1.91.0'` (`lib/node/main.js:58`), and an older VS Code throws.
   - 12.0.0 brings, exact in the lockfile: `vscode-languageserver-protocol` 3.18.7, `vscode-jsonrpc` 10.0.2, `vscode-languageserver-types` 3.18.6, `vscode-languageserver-textdocument` 1.0.16, `semver` 7.8.6 (ISC), `minimatch` 11.0.13 and `@isaacs/nonrecursive-glob-match` 1.1.0 (BlueOak-1.0.0), `brace-expansion` 5.1.4, `balanced-match` 4.0.4; the rest MIT. esbuild 0.28.2 (MIT, Node 18+) adds `@esbuild/*`. `minimatch` needs Node `20 || >=22`.
   - **Settings.** Without `synchronize.configurationSection`, the client sends no `workspace/didChangeConfiguration` (`lib/common/configuration.js:145-156`). With it, it sends the raw section of `getConfiguration(section)`: window scope, `~` and `${workspaceFolder}` unexpanded, and no trust.
   - **Loading.** Ten of its classes extend VS Code's at load time (`CancellationError`, `CallHierarchyItem`, `CodeAction`, `CodeLens`, `CompletionItem`, `Diagnostic`, `DocumentLink`, `InlayHint`, `TypeHierarchyItem`, `SymbolInformation`), so `check.js`'s stand-in `vscode` can't load the real client.
   - **Transport.** `TransportKind.stdio` appends `--stdio` to the arguments (`lib/node/main.js:340`, `:398`, `:453`); `rig lsp` takes it (`src/lsp.cpp:2874`).
   - **Inlay hints.** The provider calls `middleware.provideInlayHints(document, range, token, next)` when given (`lib/common/inlayHint.js:59-62`). `getFeature('textDocument/inlayHint').getProvider(document)` gives the provider registered for a document, `{ provider, onDidChangeInlayHints }`, the latter an `EventEmitter` (`lib/common/features.js`, `inlayHint.js:86`). The feature has no `getProviders()` (only workspace features do); its `getAllProviders()` is protected.
   - **Failures.** A connection that closes is restarted up to 4 times in 3 minutes, then said (`DefaultErrorHandler`, `lib/common/client.js:172-198`). `sendNotification` before `start` resolves waits for it, and rejects once the client has stopped (`:670-673`).
   - **Encoding.** It offers only UTF-16, and `rig lsp` answered `"positionEncoding":"utf-16"`.
2. **Measured: the bundle.**
   - `npm ci` from npm's cache: 1.0 s, 12 packages, `node_modules` 16 MB. The bundle: 0.36 s, the same bytes each run.
   - `out/extension.js` with today's `extension.js` and the client: 1,078,653 bytes unminified (173 KB gzipped); minified 491,663 (120 KB). Today's five `.js` files are 164,323 bytes.
   - Loading the bundle: 12 ms; its first `require` of the client's modules, 22-26 ms (70 cold). From `node_modules`, unbundled: 54-63 ms.
   - The licence files of the 10 bundled packages, with the `thirdpartynotices.txt` four of them carry: 13 KB.
3. **Measured: in VS Code 1.151.**
   - A folder with `main.rig` (`#load "world.rig";`, an unknown name, a `é` before it) and `world.rig` (an error of its own, never opened):
     - initialize answered 73-92 ms after activation;
     - the first `publishDiagnostics` arrived 157 ms after activation, for both files; the unopened `world.rig`'s too;
     - an edit fixing `main.rig`'s error cleared it in 238-277 ms, the 150 ms `checkDelay` included;
     - the UTF-16 range was right past the `é`, and `rig/idle` was answered through `client.sendRequest`.
   - A copy of Rig's tree (`git archive HEAD`):
     - with `exclude` `["tests/**","examples/**"]`: idle 128-425 ms after initialize, the server at 61 MiB private;
     - without: idle after 20.3 s, 296 files with diagnostics (the 244 `tests/errors` programs' among them), 166 MiB;
     - the 2 files with diagnostics under `exclude` are `modules/Preload` and `modules/Compiler` of the copy, which isn't rig's own module place. In place, the scan skips `modules/` (#311's plan, Fact 7).
4. **A running rig.exe can't be written over** (Windows). With `t.exe lsp` running, `rig build h.rig -o t.exe` fails with `lld-link: error: failed to write output 't.exe': permission denied`, and so does `cp`. Renaming the running file (`mv t.exe t.old`) works. `build.bat` links straight to `bin\rig.exe` (`build.bat:125`). On Linux, lld writes a new file and renames it over the old, which a running process doesn't stop.
5. **The server's side** (`src/lsp.cpp`):
   - **Settings** (`lsp_read_settings`, `:651-734`). It reads `runCompileTimeCode`, `check`, `checkTimeout` (seconds, `0` for none), `checkDelay`, `main` (a path or a list, relative to the first folder, `""` none; `lsp_set_main`, `:566-583`) and `exclude` (a list of globs; `lsp_set_exclude`, `:586-599`). An absent or null key keeps its value; one of the wrong type is logged and kept; unknown keys are ignored.
   - **Changes** (`lsp_did_change_configuration`, `:2451-2476`) read `params.settings.rig`. A new `exclude` scans again. `runCompileTimeCode` turning true, or `check` turning on, checks every program. `check` turning off clears every file's diagnostics.
   - **Locks** (`lsp_files_changed`, `:940-990`). A `workspace/didChangeWatchedFiles` entry for a `rig.lock` checks again every program whose main file is below its directory, whatever its type and whether the file changed (`:946-947`, `:978-983`).
   - **Watching.** After `initialized` it registers watchers for `**/*.rig`, `**/rig.lock` and directories (`lsp_watch_files`, `:2203-2240`), which the client turns into VS Code file watchers.
   - **The child** is the server's own executable, `lsp-check` (`:2895-2904`).
   - **Initialize.** The folders come from `workspaceFolders`, else `rootUri` (`:2091-2105`), and then `initializationOptions` is read (`:2107`). The result announces only `textDocumentSync` and `workspaceFolders` (`:2117-2140`).
6. **The extension today** (`editors/vscode`):
   - **Requires.** `extension.js` requires `debug.js`, `diagnostics.js` (`samePath`, `parseDiagnostics`, `otherFilesError`, `characterOfByteColumn`), `program.js` (`declaresMain`, `pathOrder`, `searchable`, `doesntLoad`, `notTaken`, `tooOld`) and `libraries.js` (`:53-75`). Of those two files only `samePath` (tasks `:440`, `:473`; the view `:1561`, `:1567`, `:1637`) and `searchable` (`inBuildDirectory`, `:1472-1475`) outlive the live check.
   - **The live check** is `:872-1433`: `CHECK_DELAY` 400, `checkSetting` (`:880-882`, which `makeTask` keeps using, `:584`), `checkTimeout` (`:894-898`), `mainSetting(file, folder)` (`:909-921`), `toDiagnostic`, `inFolder` and `LiveCheck`. `activate` wires it at `:2071`, `:2076` (`new LibrariesView(output, live)`), `:2099-2101`, `:2127-2139`, `:2147-2179` and `:2184`.
   - **It doesn't check in Restricted Mode** (`:1178`).
   - **The compiler.** `findCompiler(file, folder)` (`:162-218`) looks at `rig.compilerPath`, then `bin/rig[.exe]` in each workspace folder (the file's first), then the `PATH`. `rig.compilerPath` is `machine-overridable` and a restricted configuration (`package.json:25-31`, `:267-271`), so in Restricted Mode VS Code gives only the user's value.
   - **The Libraries view** has the live check checked again after a lock changes (`lockChanged`, `:1557-1577`, `this.acted`/`this.recheck`) and after each action (`runLibraryAction`'s `finally`, `:1976-1985`), `rig fetch`'s too: it fills the cache without changing the lock.
   - **Settings** (`package.json:264-301`): `rig.check` (window scope), `rig.checkTimeout` and `rig.main` (resource). The tasks' matcher is `$rig-runtime` while `rig.check` isn't `off` (`extension.js:584`).
   - **Packing.** `main` is `./extension.js` (`package.json:23`). The install scripts' file lists (`install.sh` `files=`, `install.bat` `FILES=`) name the five `.js` files. `[Content_Types].xml` has `.json`, `.js`, `.md` and `.vsixmanifest`.
   - **Tests.** `check.js` loads `extension.js` with a stand-in `vscode` (`loadExtension`, `test/check.js:3788-3800`). It runs its real-`rig` checks against the repository's `bin/rig`, skipped without it unless `RIG_VSCODE_RIG_TESTS=required` (`:42-54`). Its live-check checks are:
     - `:435-664` (`diagnostics.js`, `program.js`);
     - `:3003`, `:3016`, `:3033` and `:3046` (the settings and the document listeners; `:3024`, `rig.compilerPath`'s, stays);
     - `:3959-3978`;
     - `:4012-5679`, but for `a build whose compiler Node can't start says so and fails` (`:4590`), a task's, which stays, and `:4344` and `:4641`, which change with `checkTimeout` and `mainSetting`.

     Its Libraries checks of re-checking are `:6329-6395` and `:6977-7036`; others assert a re-check in passing: `the view lists libraries in an untrusted workspace` (`:6425`, its `view.live.refreshAll` count, `:6429-6453`), Add (`:6588-6590`), `a failing action ...` (`:6903`) and `cancelling an action ends rig` (`:6968`).

     `:4012-4222` also holds helpers the rest of `check.js` uses, which stay: `fakeDocument`, `fire`, `sleep`, `until` and `withStandIn` (`withActions`, `:6546`). `STAND_IN` (the stand-in `rig check`, which `withStandIn` writes), `calls` and `answers` serve only the live check and the re-check assertions above, and go with them.
7. **CI and the release.**
   - CI's Linux job runs `node editors/vscode/test/check.js` with `RIG_VSCODE_RIG_TESTS: required` (`.github/workflows/ci.yml:158-167`), on the runner's Node.
   - The release packs `rig-vscode.vsix` on the **Linux** job: `node editors/vscode/test/check.js && editors/vscode/install.sh --vsix dist/rig-vscode.vsix` (`release.yml:202-207`). The Windows job packs nothing of the extension, so it needs no Node, whatever the design's section 6 says.
   - `docs.yml:37-43` sets Node up with `actions/setup-node@v7`, `lts/*` and an npm cache keyed on its lockfile.
   - Renovate (`renovate.json`, `config:recommended`) will find `editors/vscode/package.json` by itself.
8. **The repository's `.vscode/`** tracks `c_cpp_properties.json`, `extensions.json` (with `//` comments), `launch.json` and `tasks.json`. `.gitignore` ignores none of `.vscode/settings.json`, `editors/vscode/node_modules/` or `editors/vscode/out/`.
9. **Docs naming what changes:**
   - the extension's README: the header's "shows the compiler's errors as you type" (`:9`) and file list (`:13`), "Installing" (`:15-37`), "Errors as you type" (`:39-66`), "Errors from a build" (`:68-72`), `rig.compilerPath` (`:179-187`), `rig.main` (`:189-193`), "Checking it" (`:195-209`), "Changing it" (`:211-230`, the versions at `:225`, the install lists at `:228`);
   - `README.md:176`; `site/features.md:82`; `site/install.md:78` ("VS Code 1.75 or later"), `:238`, `:250`; `CONTRIBUTING.md:137`;
   - `docs/rig-spec.md:3976` (the extension stops a check after `rig.checkTimeout`) and `:6110` (it says a branch not taken in its output channel).

## Decisions

1. **Packages, pinned.**
   - `vscode-languageclient` 12.0.0, the latest, and `esbuild` 0.28.2, exact (no `^`). `engines.vscode` becomes `^1.91.0`, the client's own (Fact 1), in `package.json` and the manifest's `Microsoft.VisualStudio.Code.Engine`.
   - `package-lock.json` (lockfile v3) is committed, every entry with `resolved` from `registry.npmjs.org` and an `integrity`.
   - `"scripts": {"bundle": "node bundle.js"}`.
   - **Renovate.** A rule for `editors/vscode/**`: minor and patch updates in one pull request, "VS Code extension". A `vscode-languageclient` major waits for the dashboard's approval, with a note: raise `engines.vscode` to the new one's in `package.json` and the manifest, and the minimum in the README and `site/install.md`. `check.js` fails until they agree.
2. **The bundle** (`bundle.js`, plain Node, run by `npm run bundle` or `node bundle.js [OUTDIR]`, `OUTDIR` default `out`).
   - esbuild's `buildSync`: `extension.js` in, `OUTDIR/extension.js` out, `bundle`, `platform: 'node'`, `format: 'cjs'`, `target: 'node20'`, `external: ['vscode']`, `legalComments: 'none'`, `metafile: true`, `logLevel: 'warning'`.
   - A banner: `// Rig's VS Code extension, bundled from editors/vscode by bundle.js; the licences of the code of others in it are in THIRD-PARTY-NOTICES.txt.`
   - **Not minified**, no source map. A stack trace in a bug report then names real functions. It costs 53 KB in the `.vsix` (Fact 2).
   - **Notices.** `OUTDIR/THIRD-PARTY-NOTICES.txt` lists each package the metafile's inputs come from, sorted by name: `NAME VERSION (LICENSE)`, then its licence file and its `thirdpartynotices.txt` if it has one, then a line of 72 `-`. A package with no licence file fails the bundle. With none bundled, the file says `The bundle holds no code of others.`
   - `out/` and `node_modules/` are ignored (`/editors/vscode/out/`, `/editors/vscode/node_modules/`).
3. **Packing.**
   - `install.sh` and `install.bat` run `npm ci --no-audit --no-fund --loglevel=error`, then `npm run bundle`, in the extension's folder, every time, so a `.vsix` is always built from the lockfile. `install.sh` does it in a subshell (`(cd "$here" && ...)`), so `--vsix FILE` stays relative to the caller's directory, as the release passes it.
   - Without `npm` on the `PATH`: `install.sh: npm (Node.js 20 or later) is needed to bundle the extension; install Node.js` (`install.bat:` likewise), exit 1.
   - The packed files: `package.json language-configuration.json language-configuration-hash.json README.md out/extension.js out/THIRD-PARTY-NOTICES.txt syntaxes/rig.tmLanguage.json syntaxes/rig-lock.tmLanguage.json syntaxes/rig-options.tmLanguage.json snippets/rig.json`. `main` is `./out/extension.js`. `[Content_Types].xml` gains `.txt` (`text/plain`).
   - `install.bat` calls `npm` with `call` (it's `npm.cmd`).
4. **CI and the release.**
   - Before the extension's step, `actions/setup-node@v7` with `node-version: lts/*`, `cache: npm` and `cache-dependency-path: editors/vscode/package-lock.json`, as `docs.yml` does.
   - The step runs `npm ci --prefix editors/vscode --no-audit --no-fund` before `check.js`.
   - The release's Linux job gets the same; its `install.sh --vsix` bundles again from the lockfile. The Windows job is unchanged (Fact 7).
5. **One server for the window** (`RigServer`).
   - **The client:** `new LanguageClient('rig', 'Rig Language Server', serverOptions, clientOptions)`.
     - `serverOptions`: `{ command: COMPILER, args: ['lsp'], transport: TransportKind.stdio, options: { cwd: FIRST_FOLDER } }`, the cwd left out with no folder.
     - `clientOptions`: `documentSelector: [{ scheme: 'file', language: 'rig' }]` (an untitled file or a diff view's isn't checked, as today), `diagnosticCollectionName: 'rig'` (the live check's name, which no problem matcher owns), `outputChannelName: 'Rig Language Server'` (the server's log; the channel `Rig` stays the extension's own), `revealOutputChannelOn: RevealOutputChannelOn.Never`, `initializationOptions: () => serverSettings()`, `initializationFailedHandler: () => false`, and `middleware.provideInlayHints` (Decision 12).
     - No `synchronize`: the extension sends the settings itself (Fact 1).
   - **The folders:** the client sends `workspace/didChangeWorkspaceFolders` itself.
   - **The compiler** is `findCompiler`'s for the first workspace folder, with that folder as the scope. In no folder, the scope is the window and a relative `rig.compilerPath` is an error: `The setting rig.compilerPath is "X", a path relative to the workspace folder, but no folder is open.`; one with `${workspaceFolder}` likewise: `The setting rig.compilerPath is "X", which uses ${workspaceFolder}, but no folder is open.` (`findCompiler` today names a file there, and reads the setting for it: Task 2's Interfaces.)
   - **One change at a time:** `start`, `refresh`, restarts and `stop` run in order on one promise chain, so a refresh during a start waits for it.
6. **The settings** (`serverSettings()`, plain values):
   - `runCompileTimeCode`: `vscode.workspace.isTrusted`.
   - `check`: `rig.check`, `"onType"` when it isn't one of the three.
   - `checkTimeout`: the longest of the workspace folders' `rig.checkTimeout` (the window's with no folder), each `checkTimeout(uri)`: 10 when it isn't a number of at least 0. `0` (no limit) counts as the longest. So no folder's checks stop sooner than its setting says. `LONGEST_TIMER` goes: Node's timers no longer time checks, the server does (`lsp.cpp:677-686`).
   - `main`: each folder's `mainSetting(folder).file`, absolute, in folder order. A wrong one is said once, with the button, as today (`toldMain`, reset when `rig.main` changes), and left out.
   - `exclude`: Decision 11.
   - **Sent:** as `initializationOptions`, then as `workspace/didChangeConfiguration` `{"settings":{"rig":S}}` whenever `S`, compared as JSON, differs from what was last sent. A refresh asks after:
     - a configuration change that affects `rig.check`, `rig.checkTimeout`, `rig.main`, `rig.exclude` or `rig.compilerPath`;
     - a change of the workspace folders;
     - trust granted.
     A refresh whose compiler is new restarts the server instead (Decision 7).
7. **Restarts.** `refresh()` finds the compiler again.
   - **Another compiler** (`samePath` false, or one and not the other): the old client stopped (awaited, its failure ignored), then a new one started.
   - **The same:** the settings, if they changed.
   - **The compiler's file changed on disk:** a file watcher, `createFileSystemWatcher(new RelativePattern(Uri.file(dirname), basename))`, made for the running compiler. Its create or change events restart the server once they've stopped for `COMPILER_DELAY` (1000 ms): a rebuilt `rig` then runs at once. A delete does nothing; the build's create follows.
8. **Restricted Mode** (design section 4: "false in Restricted Mode, and the check redone when trust is granted").
   - The server runs, with `runCompileTimeCode: false`, so a folder's errors show without a `#run` or `#modify` running.
   - **Only a rig outside the workspace.** `rig` itself must not come from the folder, which may be a stranger's. `findCompiler(file, folder, { inFolders: false })` skips step 2 (`bin/rig` in a folder). A found compiler whose real path (`fs.realpathSync`) is inside any workspace folder's real path is refused: a `PATH` entry or a user `rig.compilerPath` into the folder.
   - **Said quietly.** A refused or missing compiler in Restricted Mode is a line in the output channel `Rig`, once until the reason changes, not a pop-up: nothing is wrong. The line: `rig lsp isn't started in Restricted Mode with PATH, which is in the workspace: trust the workspace, or put rig on the PATH or in your user settings' rig.compilerPath.` For no compiler at all: `rig lsp isn't started in Restricted Mode: there's no rig outside the workspace (on the PATH or in your user settings' rig.compilerPath).`
   - **Trust granted:** a refresh. The same compiler gets `runCompileTimeCode: true`, which checks everything again (Fact 5). The folder's `bin/rig`, now allowed, is another compiler and restarts the server.
9. **Failures, said once.**
   - **No compiler** (trusted): `compilerError(`Rig: ${found.error}`)`, once, until `rig.compilerPath` changes (as `toldMissing` today). The tasks say it again.
   - **A start that fails** (the client's `start()` rejects: the program couldn't run, or a rig too old for `rig lsp` printed its usage and exited): `compilerError(`Rig: ${compilerFailure(compiler, e)}. A rig from 0.6.0 or before has no rig lsp; update it.`)`, once, until the compiler changes. No server; a refresh with another compiler tries again.
   - **A crash later:** the client's own handling (Fact 1).
10. **What goes.**
    - From `extension.js`: the live check (`:872-1433`), but for `checkSetting`, `checkTimeout` (simplified, Decision 6) and `mainSetting`, which becomes `mainSetting(folder)`, read with `getConfiguration('rig', folder.uri)`. Also its listeners in `activate`; the `**/*.rig` watcher stays, for the Libraries view's `created`.
    - `program.js` and `diagnostics.js` are deleted. `samePath` and `searchable` move to `libraries.js`, which `extension.js` already takes `isInside` and `isFile` from.
    - **The Libraries view** keeps no `live`. `lockChanged` only refreshes the view: the server watches `rig.lock` itself (Fact 5). After each action, `runLibraryAction`'s `finally` calls `server.lockChanged(path.join(directory, 'rig.lock'))`. That sends `workspace/didChangeWatchedFiles` `{"changes":[{"uri":LOCK_URI,"type":2}]}`, so `rig fetch`'s new cache is checked against. `acted` and `recheck` go.
11. **`rig.exclude`**: an array of strings, default `[]`, scope `resource`. The server has one list for every folder (`exclude` is relative to "a workspace folder"). So the client sends the folders' lists joined in folder order, repeats and non-strings dropped, the window's alone with no folder. The setting's description says that in a workspace of several folders each folder's globs apply in all of them. Single-folder workspaces, Rig's own included, see exactly their setting.
12. **`rig.inlayHints`**: a boolean, default `false`, scope `resource` ("off by default in VS Code, on when a client asks").
    - `middleware.provideInlayHints(document, range, token, next)` returns `[]` when the document's setting is off, else `next(...)`. The server gets no setting for it.
    - On a change of the setting, each provider `getFeature('textDocument/inlayHint').getProvider(document)` gives for an open document fires its `onDidChangeInlayHints`, once, so VS Code asks again.
    - Until #314 the server announces no `inlayHintProvider`, so there's no provider.
13. **`build.bat`** moves a running `bin\rig.exe` aside (Fact 4), once the new one is linked. The editor's running `rig lsp` starts `rig lsp-check` from `bin\rig.exe`, by the path it worked out when it started, for every check, so `bin\rig.exe` must stay there while Rig compiles, and after a compile that fails. Before the link at `:125`: `.build\old` is made if missing, and `del /q .build\old\rig-*.exe 2>nul` drops the earlier ones no longer running. The link writes `.build\rig-new.exe`, with `-Wl,/PDB:bin\rig.pdb` so the PDB is still `bin\rig.pdb` (and a release's `/PDBALTPATH:%_PDB%` still `rig.pdb`). Then `if exist bin\rig.exe move /y bin\rig.exe .build\old\rig-%RANDOM%%RANDOM%.exe >nul || exit /b 1` and `move /y .build\rig-new.exe bin\rig.exe >nul || exit /b 1`. A compile that fails leaves the old `bin\rig.exe` in place; there's none only between the two moves. `build.sh` needs nothing (Fact 4).
14. **Rig's `.vscode/settings.json`**: JSON with comments, as `extensions.json` is:
    ```jsonc
    {
        // rig lsp checks every program in the folder; tests/ and examples/
        // hold some 800, each a program of its own (a test opened is still
        // checked, alone).
        "rig.exclude": ["tests/**", "examples/**"]
    }
    ```
15. **`package.json`'s texts.**
    - `description` (and the manifest's): `The Rig programming language: syntax highlighting (rig.lock and options files too), snippets, errors as you type (rig lsp), build, run and test commands, debugging, and a Libraries view (rig get, remove, fetch)`.
    - `untrustedWorkspaces.description`: `Building, running, debugging and adding, removing or fetching libraries need a trusted workspace: they run rig and the program it builds. Errors as you type are shown everywhere, but in Restricted Mode with a rig from outside the workspace and without running the program's #run code. The grammar, the snippets and the Libraries view's list work everywhere.`
    - `rig.check`'s, `rig.checkTimeout`'s and `rig.main`'s descriptions say what `rig lsp` does with them (Task 2's Step 3 has the texts).
16. **Testing without VS Code.**
    - **A stand-in client.** `check.js` gives `extension.js` a stand-in for `vscode-languageclient/node`, as it gives one for `vscode`. The real client can't load there (Fact 1).
    - **The real server.** The settings are tested against the real `rig lsp` by a small LSP driver in `check.js`: `Content-Length` frames over the child's pipes. It is started as the stand-in client was told to start it.
    - **Checks that need `npm ci`'s packages** (the bundle, the notices, the engines) skip without `node_modules`, and fail instead when `RIG_VSCODE_RIG_TESTS` is `required`, as CI sets it.

## Review Focus

1. **Restricted Mode runs nothing of the workspace's** (Decision 8):
   - every path to a compiler in it: `bin/rig`, a `PATH` entry into a folder, a user `rig.compilerPath` with `${workspaceFolder}` or a relative path, a link into the folder (real paths);
   - `runCompileTimeCode` false in the very first `initialize`;
   - a trust grant that restarts rather than only flipping the flag when the compiler changes.
2. **Starts and stops in order** (Decisions 5, 7). A refresh during a start, a watcher restart during a refresh, a failed start then a refresh, `deactivate` during a restart: never two clients, never a notification to a stopped one, never an unhandled rejection.
3. **The settings** (Decision 6): absolute `main`s, the longest timeout with `0`, the folders' order, nothing sent when nothing changed, and every change that matters sent: trust, folders, each setting.
4. **Nothing of the live check left:** `--stdin-for`, `LiveCheck`, `parseDiagnostics`, `declaresMain`, `toldOld`, `CHECK_DELAY` and `program.js` appear nowhere but the versions' history in the README. And nothing the tasks, debugging or the view need went with it.
5. **Packing:**
   - the `.vsix` runs with no `node_modules` (by hand, Task 5);
   - `npm ci` is from the lockfile alone;
   - the notices cover every bundled package;
   - `install.bat`'s `call`s and error paths clean up as its other failures do.

---

### Task 1: The bundle, its packages pinned, and what builds it

**Files:**
- Modify `editors/vscode/package.json`: `main`, `engines`, `dependencies`, `devDependencies`, `scripts` (Decisions 1-3).
- Create `editors/vscode/package-lock.json` (`npm install --save-exact vscode-languageclient@12.0.0` and `npm install --save-exact --save-dev esbuild@0.28.2`), `editors/vscode/bundle.js`.
- Modify `editors/vscode/install.sh`, `install.bat` (npm, the lists), `vsix/[Content_Types].xml` (`.txt`), `vsix/extension.vsixmanifest` (Engine).
- Modify `.gitignore`, `.github/workflows/ci.yml` (`:158-167`), `.github/workflows/release.yml` (`:202-207`), `renovate.json`.
- Modify `editors/vscode/test/check.js`: the packaging checks (`:3245-3316`) and the requires checks (`:3219-3243`).

**Interfaces:**
- `bundle.js`: `node bundle.js [OUTDIR]` writes `OUTDIR/extension.js` and `OUTDIR/THIRD-PARTY-NOTICES.txt`, prints nothing on success, and exits 1 with esbuild's message on failure. It exports nothing.
- `check.js`: `function packages()` gives the path of `editors/vscode/node_modules`, or throws `Skipped` (`Run npm ci in editors/vscode to run this check`). With `RIG_VSCODE_RIG_TESTS=required` it fails instead (`assert.fail`, as `realRig` does).

- [ ] **Step 1: Write the failing checks** (`check.js`):
  - `package.json pins its two packages exactly, and the lockfile every package it brings`:
    - `dependencies` is `{"vscode-languageclient": "12.0.0"}` and `devDependencies` `{"esbuild": "0.28.2"}`, each matching `/^\d+\.\d+\.\d+$/`;
    - the lock's `lockfileVersion` is 3 and its `packages[""]` has the same two maps;
    - every other entry has a `version`, a `resolved` starting `https://registry.npmjs.org/` and an `integrity` starting `sha512-`.
  - `engines.vscode is vscode-languageclient's, in package.json and the manifest`: `package.json`'s `engines.vscode` equals the lock's `packages["node_modules/vscode-languageclient"].engines.vscode` (`^1.91.0`) and the manifest's `Microsoft.VisualStudio.Code.Engine` value. Needs no `node_modules`: the lock holds `engines`.
  - `package.json runs out/extension.js, which bundle.js writes`:
    - `main` is `./out/extension.js` and `scripts.bundle` is `node bundle.js`;
    - with `packages()`, `node bundle.js TMP` twice (two temporary directories) gives the same `extension.js` bytes;
    - its first line is the banner; it has `require("vscode")` and no `require("vscode-languageclient`;
    - loaded with a `vscode` that has only `version` and the ten classes of Fact 1, it exports `activate` and `deactivate`.
  - `the notices give the licence of each package the bundle holds`: for each `node_modules/*` entry of the lock without `dev: true`, once the bundle requires one (Task 2), `NAME VERSION (LICENSE)` heads a part of `TMP/THIRD-PARTY-NOTICES.txt`; `esbuild` heads none. Now: the file is `The bundle holds no code of others.\n`.
  - `both install scripts pack the same files, every one package.json needs` (`:3255`) changes:
    - `needed` is `p.main`, `out/THIRD-PARTY-NOTICES.txt`, the configurations, grammars, snippets and `README.md`; `ownModules()` no longer counts;
    - an `out/` file is packed but not in the repository, so the existence test skips `out/`;
    - each script runs `npm ci` before `npm run bundle`: `install.sh` has `npm ci --no-audit --no-fund --loglevel=error` then `npm run bundle`, and `install.bat` the same after `call `.
  - `[Content_Types].xml covers every packed file` gains `.txt` through the list.
  - `.gitignore leaves out the extension's node_modules and out`: `/editors/vscode/node_modules/` and `/editors/vscode/out/` are lines of the root `.gitignore`.
  - `extension.js requires only vscode, Node's built-in modules and its own` (`:3219`) and `node --check ...` (`:3236`) gain `bundle.js`, which may require `esbuild`, `fs` and `path`.
- [ ] **Step 2: Run them to see them fail** (`node editors\vscode\test\check.js`).
- [ ] **Step 3: Write it** (Decisions 1-4).
  - `bundle.js`'s header says what it makes, why it isn't minified, and where the notices come from.
  - CI's step comment says `npm ci` comes from the lockfile. The release's step and the header (`release.yml:10`) say the vsix is bundled.
  - `renovate.json` gets Decision 1's rule, its `prBodyNotes` listing the four places of the engine.
  - Nothing of `extension.js` changes yet: the bundle is today's extension, and so are the notices.
- [ ] **Step 4: Run it** (Windows commands), then the scratch install (Global Constraints, "By hand in VS Code"). A `.rig` file of a scratch project is coloured, shows its live check's errors as today, and **Rig: Build Current File** builds. Commit `Bundle the VS Code extension with esbuild, its packages pinned`, push; CI's Linux step passes.

---

### Task 2: rig lsp in place of the live check

**Files:**
- Modify `editors/vscode/extension.js`:
  - the header (`:1-44`);
  - the requires (`:53-75`): `require('vscode-languageclient/node')`, no `diagnostics` or `program`;
  - `findCompiler` (`:162-218`, the no-folder message of Decision 5);
  - the section "The live check" (`:872-1433`) becomes "The language server";
  - `LibrariesView` (`:1508-1577`, `:1976-1985`);
  - `activate` (`:2067-2187`), `deactivate` (`:2189`), `forTests` (`:2194`).
- Delete `editors/vscode/program.js`, `editors/vscode/diagnostics.js`. Move `samePath` and `searchable`, with their comments, to `libraries.js` and its exports.
- Modify `editors/vscode/package.json`: `rig.check`'s, `rig.checkTimeout`'s and `rig.main`'s descriptions.
- Modify `editors/vscode/test/check.js`:
  - drop the checks of Fact 6's live-check ranges, and the re-check assertions of the Libraries checks it lists;
  - the requires checks (`:3219`, `:3236`): `extension.js`'s own modules are `debug.js` and `libraries.js`, it may require `vscode-languageclient/node` too, and `diagnostics.js` and `program.js` leave both lists;
  - the stand-in client;
  - the new checks;
  - `samePath`'s and `searchable`'s checks moved to `libraries.js`'s section.

**Interfaces** (`extension.js`):
- `function serverSettings()` → `{ runCompileTimeCode, check, checkTimeout, main, exclude }` (Decision 6; `exclude` is `[]` until Task 4).
- `function serverCompiler()` → `{ compiler }` or `{ error }` (Decision 5; Task 3 adds Restricted Mode).
- `findCompiler(file, folder)`: `file` may be `undefined` (the server's call), when the setting is read for `folder.uri` (the window's with no folder) and the two no-folder errors end `but no folder is open.` (Decision 5). With a file, as today.
- `function mainSetting(folder)` → `{}`, `{ file }` or `{ error }`, as today but read for the folder.
- `function checkTimeout(uri)` → seconds, 10 for what isn't a number of at least 0.
- `class RigServer`:
  - `constructor(output)`;
  - `start()` → Promise;
  - `refresh()` → Promise;
  - `lockChanged(lock)` → Promise;
  - `stop()` → Promise, also `deactivate`'s;
  - `dispose()`;
  - `client`: the running `LanguageClient` or `null`, for tests.
- `forTests` gains `serverSettings`, `serverCompiler` and `server()` (the `RigServer` `activate` made). It loses nothing that stays.
- The stand-in (`check.js`): `vscode-languageclient/node` resolves to `{ LanguageClient: FakeClient, TransportKind: { stdio: 0 }, RevealOutputChannelOn: { Never: 4 } }`. Each `FakeClient` is pushed to `stub.clients` and records `{ id, name, serverOptions, clientOptions, started, stopped, notifications: [{ method, params }] }`. `start()` resolves, or rejects with `stub.clientStart` when that's an `Error`. `stop()` resolves. `sendNotification(method, params)` records. `getFeature(method)` gives, for `textDocument/inlayHint`, `{ getProvider: (document) => the first of stub.inlayProviders whose documents hold it }` (Task 4).

- [ ] **Step 1: Write the failing checks** (`check.js`, section "The language server, with a stand-in client"):
  - `activate starts rig lsp from the compiler a build uses, for .rig files on disk`:
    - a folder holding `bin/rig[.exe]` (a copy of `process.execPath`);
    - one client, `id` `rig`, `name` `Rig Language Server`;
    - `serverOptions` `{ command: FOLDER/bin/rig[.exe], args: ['lsp'], transport: 0, options: { cwd: FOLDER } }`;
    - `documentSelector` `[{ scheme: 'file', language: 'rig' }]`, `diagnosticCollectionName` `rig`, `outputChannelName` `Rig Language Server`, `revealOutputChannelOn` 4;
    - `initializationFailedHandler()` is false; `started` is true.
  - `the settings reach rig lsp: check, the longest checkTimeout, each folder's main, and trust`:
    - two folders A and B; `stub.check = 'onSave'`; `stub.checkTimeouts` A 2.5 and B 7; `stub.mains` A `${workspaceFolder}/src/main.rig` (the file written) and B `nothere.rig`;
    - `clientOptions.initializationOptions()` is `{ runCompileTimeCode: true, check: 'onSave', checkTimeout: 7, main: [A/src/main.rig], exclude: [] }`, the path absolute and normalised;
    - B's wrong `rig.main` is shown once, `The setting rig.main is "nothere.rig", but there's no file B/nothere.rig.`, with **Open Settings**;
    - with B's timeout 0 it is 0; with `'x'` for both, 10; with `stub.check = 'never'`, `'onType'`.
  - `a setting change sends the settings again, once, and only when they changed`:
    - `stub.check = 'off'` and a configuration event that affects `rig.check`: one notification, `workspace/didChangeConfiguration` with `{ settings: { rig: S } }`, `S.check` `'off'`;
    - the same event again: none more;
    - an event that affects only `rig.compilerPath`, with the same compiler: none.
  - `a new compiler restarts rig lsp`: `stub.compilerPath` set to another copy of `process.execPath` and its event. The first client is `stopped` before the second `started`, whose `command` is the new path. Exactly two clients.
  - `the tasks use $rig-runtime while rig.check is on, $rig when it is off` and `a test task uses $rig ...` (`:3979`, `:3993`) stay as they are.
  - `no problem matcher shares its owner with rig lsp's diagnostics` (`:250`): the owners `rig-build` and `rig-runtime` are not `clientOptions.diagnosticCollectionName`.
  - `with no compiler, it's said once, and rig lsp starts once there is one`:
    - no `bin/rig` and an empty `PATH`: no client, and one error naming what was tried, with **Open Settings**;
    - a second refresh shows nothing more;
    - `stub.compilerPath` set to a real one and its event: one client, started.
  - `a rig lsp that can't start is said once, with what it needs`: `stub.clientStart = new Error('spawn EINVAL')`. One error, `Rig: couldn't run COMPILER: spawn EINVAL. A rig from 0.6.0 or before has no rig lsp; update it.`; a refresh says nothing more.
  - `a Libraries action tells rig lsp the project's rig.lock changed`: after a Fetch with the action stand-in (`withActions`), the client's last notification is `workspace/didChangeWatchedFiles` `{ changes: [{ uri: LOCK_URI, type: 2 }] }`. The open files aren't otherwise re-checked; replaces `:6977`'s check.
  - `the view reads the lock again when it changes` (`:6329`, renamed): the view refreshes, and the extension sends nothing (the server watches the lock).
  - `deactivate stops rig lsp`: `deactivate()` resolves once the client's `stop()` has.
  - `the settings rig.check, rig.checkTimeout and rig.main are declared` (`:3003`, `:3033`, `:3046`, merged): types, defaults and scopes as today; each description names `rig lsp`.
- [ ] **Step 2: Write the failing real-server check** (needs `realRig()`; `RIG_CACHE` a temporary directory):
  - `rig lsp, started as the extension starts it, shows a program's errors in every file and takes the settings`:
    - The folder: `main.rig` (`#load "world.rig";\n\nmain :: () {\n    s := "é"; greet(nosuch);\n}\n`), `world.rig` (`greet :: (x: int) { y: int = "no"; }\n`), `tests/t.rig` (`main :: () { nope(); }\n`), and `run.rig` (`exit :: (status: s32) #foreign libc;\nstop :: () -> int { exit(3); return 0; }\nN :: #run stop();\nmain :: () { x := nosuch; }\n`).
    - `stub.compilerPath` is `realRig()`.
    - The driver spawns `serverOptions.command` with `[...serverOptions.args, '--stdio']` in `options.cwd`. It sends initialize (`processId` null, the folder as `workspaceFolders`, `capabilities` `{}`, `initializationOptions` the stand-in client's), then `initialized`, then `rig/idle`.
    - Before the idle answer: `main.rig` `3:20-3:26 unknown identifier 'nosuch'` (UTF-16: `é` one unit) and `world.rig` `0:29-0:33 a value of type 'string' doesn't convert to 'int' implicitly`, which no editor opened.
    - `run.rig`'s publish says `rig lsp-check stopped without an answer (exit status 3)` at `0:0-0:0`: trusted, its `#run` ran.
    - `tests/t.rig` gets one too (Task 4 leaves it out).
    - `shutdown`, `exit`: status 0.
  - The driver is a function of its own, `runServer(folder, settingsChanges)`, which Tasks 3 and 4 run again.
- [ ] **Step 3: Run them to see them fail.**
- [ ] **Step 4: Write it** (Decisions 5-7, 9, 10).
  - The section's comment walks the client's life: start, settings, restarts, failures.
  - `extension.js`'s header lists the client among the parts, and its requires: `vscode`, `vscode-languageclient`, Node's built-ins, `debug.js` and `libraries.js`.
  - `rig.check`'s `markdownDescription`: `When rig lsp, Rig's language server, checks the programs of the workspace and shows their errors in the editor and the Problems panel, without building: as you type (after a pause) and when a file is saved, or only when one is saved, or never. While it's on, the build and run tasks list only a program's runtime errors, since the compile errors are already there.`
  - `rig.checkTimeout`'s: `The seconds rig lsp lets a check run before it stops it, since a #run runs code while checking, and that code may never finish (section 7.8 of the specification). A stopped check is said on the program's main file, and its last errors stay. 0: no limit. In a workspace of several folders, the longest of theirs applies.`
  - `rig.main`'s: `A main file of this workspace folder's program, checked by rig lsp as a program whatever it holds (~ and ${workspaceFolder} work; a relative path is from the workspace folder). rig lsp finds the other programs by itself: each .rig file no other file loads.`
  - The Restricted Mode path stays as today (no server) until Task 3: `serverCompiler` returns `{ error, quiet: true }` there (Task 3's form), said in the channel `Rig`.
- [ ] **Step 5: Run it** (Windows commands; `npm ci` first, since the bundle now holds the client). The notices check now lists the 10 packages. Install it the scratch way, open a scratch copy of rig-json: an error typed in `src/parse.rig` shows, once, and goes when fixed. Commit `Check as you type through rig lsp, with vscode-languageclient`, push; CI passes.

---

### Task 3: Restricted Mode, and a new rig restarting the server

**Files:**
- Modify `editors/vscode/extension.js`: `findCompiler`'s `{ inFolders }`, `serverCompiler`, `RigServer`'s watcher and trust handling, `activate`'s `onDidGrantWorkspaceTrust` (`:2166-2169`).
- Modify `editors/vscode/package.json`: `untrustedWorkspaces.description` (Decision 15).
- Modify `build.bat` (`:124-125`): Decision 13.
- Modify `editors/vscode/test/check.js`.

**Interfaces:**
- `findCompiler(file, folder, { inFolders = true } = {})`: with `inFolders` false, step 2 isn't tried.
- `serverCompiler()` → `{ compiler }`, `{ error }` or `{ error, quiet: true }`, the last for Restricted Mode's reasons (Decision 8), which go to the channel `Rig`.
- `const COMPILER_DELAY = 1000;`

- [ ] **Step 1: Write the failing checks:**
  - `in Restricted Mode rig lsp runs no #run, with a rig from outside the workspace`:
    - `stub.trusted = false`, a folder holding `bin/rig[.exe]`, and `PATH` holding a directory outside it with `rig[.exe]`;
    - the client's `command` is the `PATH` one, and `initializationOptions().runCompileTimeCode` is false.
  - `in Restricted Mode a rig inside the workspace isn't run, and that's said once, quietly`:
    - with no `PATH` rig: no client, no error message, and one line in `stub.output`, Decision 8's "no rig outside the workspace";
    - with `stub.compilerPath` `${workspaceFolder}/bin/rig`: no client, and the "which is in the workspace" line once;
    - with `PATH` holding the folder's `bin`: likewise;
    - a refresh adds no line.
  - `granting trust checks again with #run, or restarts with the folder's rig`:
    - from the first case's state, `stub.trusted = true` and `fire('trust')` (the stand-in's `onDidGrantWorkspaceTrust`) with `PATH`'s rig the only one: one notification with `runCompileTimeCode` true, no new client;
    - with the folder's `bin/rig` present: the first client stopped, a second started with `FOLDER/bin/rig[.exe]`.
  - `a rebuilt compiler restarts rig lsp, once its file has stopped changing`:
    - the watcher made for the compiler's directory and name;
    - three change events 300 ms apart: no restart until 1 s after the last, then exactly one (a second client).
  - `package.json says the extension is limited in an untrusted workspace` (`:3307`): the description is Decision 15's, and `restrictedConfigurations` is still `['rig.compilerPath']`.
  - The real-server check (Task 2's folder and `runServer`), untrusted: `stub.trusted = false`, the compiler `realRig()`, outside the folder. `run.rig` publishes `3:18-3:24 unknown identifier 'nosuch'` and nothing with `exit status 3`: its `#run` didn't run.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 7, 8, 13). `build.bat`'s comment says why the rig is moved (an editor's `rig lsp` runs it, and runs it again for each check), why only once the new one is linked, and why the old copies are deleted only when they can be.
- [ ] **Step 4: Run it.**
  - The Windows commands, the full suites and `build.bat release`.
  - By hand: a scratch copy of the worktree (`git archive HEAD`), built there once with `build.bat`, opened with the scratch install, so `rig lsp` runs the copy's `bin\rig.exe`. Run the copy's `build.bat` from a terminal: it succeeds, and the output channel `Rig Language Server` shows the server starting again about a second after the link. A second `build.bat` deletes the first moved copy, or leaves it while it still runs.
  - Commit `Run rig lsp in Restricted Mode, and restart it for a new rig`, push; CI passes.

---

### Task 4: rig.exclude, rig.inlayHints, and Rig's own settings

**Files:**
- Modify `editors/vscode/package.json`: `rig.exclude`, `rig.inlayHints` (Decisions 11, 12).
- Modify `editors/vscode/extension.js`: `serverSettings`' `exclude`, the middleware, the hint refresh in `activate`'s configuration listener.
- Create `.vscode/settings.json` (Decision 14).
- Modify `editors/vscode/test/check.js`. The stand-in's `getConfiguration` gains `exclude` (`stub.exclude`, the window's, default `[]`, and `stub.excludes`, by the folder's path, as `stub.mains`) and `inlayHints` (`stub.inlayHints`, default `false`).

**Interfaces:**
- `rig.exclude`: `{ "type": "array", "items": { "type": "string" }, "default": [], "scope": "resource", "markdownDescription": "Globs of files rig lsp leaves out of the workspace's programs, relative to the workspace folder: * within a name, ** across folders, ? one character; a glob that names a folder leaves out what's in it (tests/**, examples). A file left out is checked only while it's open, alone. In a workspace of several folders, each folder's globs apply in all of them." }`
- `rig.inlayHints`: `{ "type": "boolean", "default": false, "scope": "resource", "markdownDescription": "Show the type rig lsp infers for each x := value declaration after its name, as an inlay hint." }`

- [ ] **Step 1: Write the failing checks:**
  - `rig.exclude: each folder's globs, joined`:
    - folders A `["tests/**", 7, "a/**"]` and B `["tests/**", "b"]`: `exclude` is `["tests/**", "a/**", "b"]`;
    - a configuration event affecting `rig.exclude` sends them again;
    - with no folder, the window's value.
  - `rig.inlayHints: hints asked of rig lsp only when on, and asked again when it changes`:
    - `clientOptions.middleware.provideInlayHints(doc, range, token, next)` with the setting off returns `[]` and never calls `next`; on, it returns `next`'s result;
    - a configuration event affecting `rig.inlayHints` fires the `onDidChangeInlayHints` of each of `stub.inlayProviders` that has an open document once, and sends no notification.
  - `the real client's inlay hint feature is as the extension uses it` (needs `packages()`): the real client, loaded in a Node of its own, has `getProvider(document)`, whose provider's `onDidChangeInlayHints` is an `EventEmitter` and whose `provideInlayHints` calls the middleware with `next`.
  - `package.json declares rig.exclude and rig.inlayHints`: types, defaults and scopes as the Interfaces say.
  - `Rig's .vscode/settings.json leaves tests and examples out of rig lsp`: the file, its `//` comments taken out, parses to `{ "rig.exclude": ["tests/**", "examples/**"] }`.
  - The real-server check (Task 2) with `stub.excludes[FOLDER] = ['tests/**']`: `tests/t.rig` gets no publish before the idle answer.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it.**
- [ ] **Step 4: Run it.** By hand: a scratch copy of the worktree (`git archive HEAD`, its `.vscode/settings.json` included) opened with the scratch install. The `Rig Language Server` channel lists the scan's programs with none under `tests/` or `examples/`, and the Problems panel is empty. A `tests/run` file opened shows its errors alone, if any. Commit `Add rig.exclude and rig.inlayHints; leave Rig's tests out of rig lsp`, push; CI passes.

---

### Task 5: The docs, and version 0.18.0

**Files:**
- Modify `editors/vscode/package.json` (`version`, `description`), `vsix/extension.vsixmanifest` (`Version`, `Description`).
- Modify `editors/vscode/README.md`, `README.md:176`, `site/features.md:82`, `site/install.md:78`, `:238`, `:250`, `CONTRIBUTING.md:137`, `docs/rig-spec.md:3976`, `:6110`.

- [ ] **Step 1: The extension's README** (Fact 9's sections):
  - **The header** (`:9`, `:13`): errors as you type through `rig lsp`; what the extension is made of, `extension.js`, `debug.js` and `libraries.js` bundled with `vscode-languageclient` into `out/extension.js`. "No npm, no packages, no build step" goes.
  - **Installing:** VS Code 1.91 or later. The scripts need Node.js 20 or later (npm), and run `npm ci` and `npm run bundle` first; a release's `rig-vscode.vsix` needs nothing. In WSL, Node is needed there too, or the Windows install copied with VS Code's "Install Local Extensions in 'WSL'".
  - **"Errors as you type"** is rewritten:
    - `rig lsp`, started from the compiler below, for the whole window;
    - every program it finds (each `.rig` file no other loads, test programs, the project's module, `rig.main`);
    - every file's errors, open or not, the same error once, a loaded file as part of each program that loads it;
    - `rig.check`'s table;
    - `rig.checkTimeout`, said on the main file;
    - `rig.exclude`;
    - Restricted Mode (Decision 8);
    - the output channel `Rig Language Server`;
    - a rebuilt `rig` restarting it;
    - a `rig` too old for `rig lsp`.
  - **"Errors from a build":** the live check becomes `rig lsp`, the owner `rig` still.
  - **`rig.compilerPath`:** the server uses it too; Restricted Mode's rule.
  - **`rig.main`** is rewritten after Task 2's description; **`rig.inlayHints`** gets a line.
  - **"Checking it":** the new checks replace the live check's list. `npm ci` comes first, and the bundle's checks need it.
  - **"Changing it":**
    - 0.18.0 in the versions (`:225`): `the live check replaced by rig lsp through vscode-languageclient, bundled with esbuild, errors in every file of the program, checking in Restricted Mode without #run, and rig.exclude and rig.inlayHints`;
    - the packed files (`:228`) are `out/` and the data files: a new module is bundled, not listed;
    - the bundle and the notices; updating a package with `npm install --save-exact`, then the engine's four places.
- [ ] **Step 2: The rest.**
  - `README.md:176`: "the compiler's errors as you type" becomes "the errors of `rig lsp`, Rig's language server, as you type".
  - `site/features.md:82` likewise.
  - `site/install.md:78`: `VS Code 1.91 or later`. `:238`: errors as you type through `rig lsp`. `:250`: it runs the `rig` on your `PATH`, which needs `rig lsp` (this release's).
  - `CONTRIBUTING.md:137`: `npm ci` in `editors/vscode` before `check.js`; installing from the repository needs Node.js.
  - `docs/rig-spec.md:3976`: "An editor may stop a check that runs too long: `rig lsp` stops one after its `checkTimeout`, 10 seconds unless set, which the VS Code extension takes from `rig.checkTimeout`."
  - `docs/rig-spec.md:6110`: the parenthesis "(the VS Code extension says why, once, in its output channel, `Rig`)" goes.
- [ ] **Step 3: The version.** 0.18.0 in `package.json` and the manifest; both descriptions Decision 15's (`extensionKind is workspace first, in package.json and the manifest alike` checks they agree).
- [ ] **Step 4: Run it** (Windows commands). Commit `Describe the extension on rig lsp; version 0.18.0`, push; CI passes.
- [ ] **Step 5: By hand, before the final review.**
  - **Windows:** the scratch install, then open a scratch copy of rig-json:
    - an error typed in `src/parse.rig` shows once, though both programs hold it;
    - an error in an unopened file shows in the Problems panel;
    - `rig.check` `onSave` and `off` behave as their table says;
    - a `#run` that loops forever, at `rig.checkTimeout` 1, shows `checking took longer than 1 s and was stopped` on its main file;
    - **Rig: Build Current File**, **Debug Current File**, a test task and the Libraries view's Fetch still work, and Fetch re-checks.
  - **Restricted Mode:** the same copy opened in a new window of the scratch install as untrusted ("Don't Trust"), with `rig` on the `PATH`:
    - errors show, and the `#run` program shows its non-`#run` errors only;
    - trusting it checks again.
  - **WSL:** in a WSL window, "Install Local Extensions in 'WSL'", `rig.compilerPath` in the user settings set to `~/rig-wt/312/bin/rig`, a scratch copy of rig-json in WSL: the same first two checks. Only from the scratch install's window, and only if the extension can be installed in WSL without touching the user's own `~/.vscode-server`; otherwise skipped and said so in the PR (CI's Linux job and the WSL suites cover Linux).
  - **The `.vsix`:** unzipped, it holds no `node_modules`, and `extension/out/` holds the bundle and the notices.

## Notes

- **For #313-#315.** The client registers each feature the server announces in `initialize`'s result: hover, definition, type definition, references, highlights, symbols, completion (with `completionItem/resolve`), signature help, rename with `prepareRename`, inlay hints. They need nothing of the extension's but `rig.inlayHints`' gate (Decision 12). A hover's ```` ```rig ```` block is coloured by the extension's grammar.
- **Per-folder excludes.** `rig.exclude` joins the folders' globs (Decision 11). Applying each folder's to it alone needs `rig lsp` to take `exclude` per folder; worth an issue if a multi-folder workspace wants it.
- **A rig too old.** The extension can't tell a `rig` from before `rig lsp` from one that fails otherwise: its message names both (Decision 9). The release pairs `rig-vscode.vsix` 0.18.0 with the first Rig that has `rig lsp`.

## Questions for the maintainer

None.
