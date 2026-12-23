# Using rig lsp from other editors: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #316 (design section 7). A page on the docs site, `site/editors.md`, says how to use `rig lsp` from Neovim, Helix and Sublime Text: the file type, the command, the project root, the settings the server reads from `initializationOptions`, and where each editor shows the server's log. Every snippet on the page is the one that was run, on Windows and Linux, for Neovim and Helix. Sublime Text's section is marked not checked yet (Decision 7); Zed is left off the page (Settled 1). The page is in the site's nav, linked from Install and Features, and has one line in the README. A check in the site's build fails when the page's settings table and the settings `src/lsp.cpp` reads differ.

**Architecture:** Documentation only: no change to `rig`, the server or the VS Code extension.
- `site/editors.md`: the new page.
- `site/.vitepress/config.mts`: an Editors entry in the nav.
- `site/install.md`, `site/features.md`, `README.md`: a link each.
- `site/scripts/check-settings.mjs`: the settings check, run by `npm run docs:build`. The docs workflow also runs when `src/lsp.cpp` changes.
- **Two tasks:** the page and its links; the settings check. The editors are run against the page's snippets in each task's verification. They are downloaded into scratch directories and never committed.

**Spec:**
- GitHub issue #316 (`gh issue view 316 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`:
  - section 7 (the page);
  - section 4 (compile-time code: "`initializationOptions.runCompileTimeCode`, `true` when an editor doesn't say"; the server logs to standard error);
  - "Testing" ("By hand, before the milestone closes: rig-json in VS Code and in Neovim, on Windows and Linux, each feature").
- `docs/rig-spec.md` 10.1's `rig lsp` paragraph (`:5978`). It already lists every setting with its default and says what a file outside every workspace folder gets. The page agrees with it and links to it. The spec doesn't change.

## Global Constraints

- **Base:** `main` at `a6fcaba9`. Every line number below was checked there.
  - Branch `issue/316-other-editors`, worktree `C:\dev\rig-wt\316` (WSL: `~/rig-wt/316`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-18-other-editors.md`.
- **Unchanged:** every file under `src/`, `editors/` and `tests/`; `docs/rig-spec.md`.
- **Repository rules:**
  - The README stays one line per feature. Details go on the site.
  - The page follows the site's style, as `site/install.md` has it:
    - front matter `title:`;
    - plain sentences that say what happens;
    - tables for options;
    - VitePress `::: warning` boxes;
    - links to the spec as `/spec/implementation#101-the-rig-command`.
- **Release notes:** label `documentation` (Documentation in `.github/release.yml`). Milestone `7: Tools`. The PR body has a `## Documentation` list:
  - A page on using `rig lsp` from Neovim, Helix and Sublime Text: the command, the file type, the project root, every setting, and where each editor shows the server's log (#316).
- **Builds and checks.** The site needs Node 22.12 or later (`site/README.md`). Run in the worktree's `site`:
  ```powershell
  npm ci; npm run docs:build
  ```
  `docs:build` runs the spec's generator, `vitepress build`, `check-anchors.mjs`, and, after Task 2, `check-settings.mjs`. It fails on a dangling `#anchor`. Run it on Windows. The docs workflow runs it on Linux for the PR.
- **Editor checks (Decision 9):** in scratch directories outside the repository, never on the `PATH`, never in the user's editor configuration:
  - not `%APPDATA%\helix`, `%LOCALAPPDATA%\nvim*`, `%APPDATA%\Zed`, `~/.config`, Sublime's `Packages`;
  - each process gets `XDG_*`, or `APPDATA` for Helix on Windows, pointing into the scratch directory;
  - `RIG_CACHE` is a scratch directory every time `rig` runs.

  The rig they run is the worktree's `bin\rig.exe` (Windows) and `bin/rig` (WSL `~/rig-wt/316`), built release, put first on the `PATH` of the editor's process alone.
  - Each downloaded archive goes into a new empty directory of its own.
  - Its SHA-256 is checked against the `digest` GitHub publishes for the asset (`gh api repos/OWNER/REPO/releases/tags/TAG --jq '.assets[] | .name + " " + .digest'`).
  - Scripts live in a different directory.

  One editor or build at a time: the machine is short of memory.
- **Work flow:**
  - Open a draft PR with the plan's commit, `Fixes #316` in its body. Push after each commit. If `main` moves, `git merge origin/main` (never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links.
  - A reviewer checks each task. An independent review of the branch runs before the PR is marked ready. Every finding gets fixed: wrong statements on the page, a snippet that differs from the one run, the check's code. Polish never holds the PR: it becomes a `documentation` issue.

## Facts (read and probed at `a6fcaba9`, 2026-12-18)

The probes used:
- on Windows, `bin\rig.exe` built at `a6fcaba9` (release);
- on Linux, a scratch clone at `a6fcaba9`, built release;
- a scratch copy of rig-json `c81952d`, with its `utf8` fetched into a scratch `RIG_CACHE`.

Each editor was downloaded from its GitHub release into a scratch directory, its SHA-256 checked against GitHub's published digest:
- Neovim 0.13.0 (Windows `nvim-win64.zip`, Linux `nvim-linux-x86_64.tar.gz`);
- Neovim 0.11.7 (Linux);
- Helix 25.07.1 (Windows zip, Linux tar.xz).

Zed 1.6.3 is installed on the maintainer's machine. Sublime Text isn't installed.

1. **The command.**
   - `rig lsp`, with an optional `--stdio` that changes nothing (`src/lsp.cpp:5869-5872`; spec `:5978`).
   - It logs to standard error, each line `rig lsp: ...` (`lsp_log`, `:583-587`; `lsp_log_to_stderr`, `:5858-5860`, `:5903`), and writes only messages to standard output.
   - It runs its checks with its own executable (`:5888-5895`), so the `rig` an editor starts is the one whose modules every check reads.
   - `rig lsp` is not in any release yet: `v0.6.0` (`838f6d5a`) is older than #311, and `VERSION` still says 0.6.0. The page says "the releases after 0.6.0", as `site/install.md` says "From the release after 0.3.0 on".
2. **The settings** (`lsp_read_settings`, `src/lsp.cpp:845-939`, the function from `:850`):
   - The server reads them from `initialize`'s `initializationOptions` (`:5005`) and from `workspace/didChangeConfiguration`'s `settings.rig` (`:5445-5459`, `:5448`). Neither VS Code nor the server reads `workspace/configuration`.
   - A missing key, or `null`, keeps its value. A wrong value is said in the log (`the setting check must be "onType", "onSave" or "off"`) and keeps its value too. Options that aren't an object log `the settings must be an object` and change nothing (`:852-854`).
   - The defaults are in `lsp_server_make`, `:597-600`. The six keys:

   | Key | Line | Type | Default |
   |---|---|---|---|
   | `runCompileTimeCode` | `:857` | bool | `true` |
   | `check` | `:861` | `"onType"`, `"onSave"`, `"off"` | `"onType"` |
   | `checkTimeout` | `:876` | seconds, a number ≥ 0; `0` is no limit | `10` |
   | `checkDelay` | `:889` | milliseconds, a whole number ≥ 0 | `150` |
   | `main` | `:898` | a path or a list of paths, relative to the first workspace folder; `""` is none | none |
   | `exclude` | `:921` | a list of globs, relative to a workspace folder (`*`, `**`, `?`) | `[]` |

   - `runCompileTimeCode` is the permissive value when an editor doesn't say: every `#run` and `#modify` of the workspace's programs runs while checking (design section 4; spec `:3960`). With `false` they're left unknown, silently.
   - There's no inlay-hint setting: the server always announces `inlayHintProvider` (`:5074`). VS Code's `rig.inlayHints` is the client's alone (`editors/vscode/extension.js:909-913`).
   - The VS Code client sends five keys as `initializationOptions` (`serverSettings`, `extension.js:1016-1042`; no `checkDelay`). It sends `runCompileTimeCode: vscode.workspace.isTrusted` (`:1036`).
3. **Root and folders.**
   - `workspaceFolders` when the client gives them, else `rootUri` (`:4989-5004`).
   - With neither, the log says `no workspace folder` (`:811`). Every open file is then checked alone, and its diagnostics show in that file only (spec `:5978`, "A file open in no workspace folder ... is checked alone").
   - The scan of a folder stops at `SCAN_MAX_FILES` = 10,000 `.rig` files (`src/lsp_programs.h:118`) and logs `stopped looking for .rig files at 10000` (`src/lsp.cpp:1214`, `:1235`). A home directory as root is slow but not broken.
   - A project is the directory of its `rig.lock` (spec 10.9). A build program is `build.rig` at a project's root (spec 10.1, `rig build` with no file).
4. **File type.** The server never reads `languageId` (no `languageId` anywhere in `src/`). The editor only has to send `.rig` files to it.
5. **Positions:** UTF-8 when the client offers it, else UTF-16 (`lsp_initialize`, `:4924`; the encodings `:4930-4937`). Neovim 0.11.7, 0.13.0 and Helix 25.07.1 each offered UTF-8 and got it (`rig lsp: initialized by Neovim 0.13.0+v0.13.0: positions in utf-8`; `... by helix 25.07.1 (a05c151b): positions in utf-8`).
6. **Neovim, probed** (0.13.0 on Windows and Linux, 0.11.7 on Linux, `--headless -i NONE -u SCRATCH/init.lua`, driven by a Lua script; Appendix A):
   - The snippet of Decision 3 attaches the client `rig` to `tests/parse.rig`, root the rig-json copy, encoding `utf-8`, server `rig lsp 0.6.0`.
   - **What worked:**
     - Hover on `json_parse` gives its declaration and comment as Markdown.
     - Definition goes to `src/parse.rig:8`.
     - References: 32.
     - Signature help inside `json_parse(`.
     - Inlay hints on `value, error := json_parse("true")`: `: Json_Value`, `: Json_Error`.
     - Diagnostics after an edit: `a value of type 'string' doesn't convert to 'int' implicitly`.
     - Completion after `error.`: `message`, `line`, `column`.
     - `vim.lsp.buf.rename('blank')` on the local `zeroed` edits both places.
     - Definition into Basic's `builder.rig`.
   - **Default keymaps** (both versions): `K` hover; `grn` rename; `grr` references; `grt` type definition; `gO` document symbols; insert-mode `CTRL-S` signature help. `'omnifunc'` is set (`CTRL-X CTRL-O` completes) and `'tagfunc'` too (`CTRL-]` goes to the definition; `:help lsp-defaults`). `:lsp restart` exists from 0.12 (`:help :lsp-restart`).
   - **Without `reuse_client`**, Neovim's default (`runtime/lua/vim/lsp.lua:123-150`) starts a second `rig lsp` for a file whose root differs. Go to definition into Basic did that:
     - with `.git` among the markers, rooted at the whole Rig checkout, `C:/dev/rig`;
     - with no marker found, as for an installed Rig, whose modules have none, with no folder. Its lone check of `builder.rig` answered hover with nothing.
     - A fetched library has a `rig.lock` of its own (`RIG_CACHE/sha256-.../rig.lock`), so it would get a server rooted there.

     With `reuse_client` matching by name, one client served all three buffers, and hover worked in Basic's file.
   - `init_options = {}`, an empty Lua table, is sent as `[]`: the log said `the settings must be an object`, and the defaults stayed. A table with a key is sent as an object.
   - The server's standard error goes to `lsp.log` (`vim.lsp.log.get_filename()`; `:checkhealth vim.lsp` names it), each chunk logged as `[ERROR] ... "transport" "rig" "stderr" "rig lsp: ..."`. They are the server's log lines, not errors.
7. **Helix, probed.**
   - **Linux:** 25.07.1, its `languages.toml` and `config.toml` in a scratch `XDG_CONFIG_HOME`, driven in a `tmux` pane, with `-vv --log`.
     - Hover (`space k`) shows the declaration and comment.
     - `gd` goes to `src/parse.rig` line 8.
     - Rename (`space r`) edits both places.
     - Inlay hints show with `display-inlay-hints = true`.
     - Completion pops up after `error.` (`message`, `line`, `column`).
     - Diagnostics show in the gutter and in the workspace picker (`space D`).
   - **What Helix sends:**
     - `config` goes as `initializationOptions` (`{"runCompileTimeCode":true}`).
     - `workspaceFolders` is the `roots` match.
     - Helix also sends `workspace/didChangeConfiguration` with `{"settings":{"runCompileTimeCode":true}}`. That has no `rig` section, so the server ignores it (Fact 2): a change of `config` needs `:lsp-restart`.
     - The server's standard error goes to Helix's log as `helix_lsp::transport [ERROR] rig err <- "rig lsp: ..."` (`:log-open`).
     - `hx --health rig` shows the server found, and no highlight queries.
   - **A folder's own `.helix/languages.toml` is read without asking.** One holding `config = { runCompileTimeCode = false }` made the server log `runCompileTimeCode false`. So a folder can set the setting, or the `command`, either way.
   - **Windows** (`APPDATA` pointed into scratch): `hx --health rig` reads the same `languages.toml` and finds `rig` as `...\bin\rig.exe`. Helix wasn't driven on Windows: it has no headless mode, and nothing here drives a Windows console. Windows paths and URIs are covered by Neovim on Windows, which sends the same `file:///C:/...` URIs.
8. **Zed** (1.6.3; `zed.dev/docs/extensions/languages`, `/configuring-languages`, `/extensions/developing-extensions`, read 2026-12-18):
   - A language Zed doesn't know, and its language server, come only from an extension.
   - Its `languages/NAME/config.toml` requires `grammar`, a Tree-sitter grammar. Its language server's command comes from Rust compiled to WebAssembly (`language_server_command`).
   - Settings alone (`lsp.NAME.binary`, `initialization_options`, `file_types`, `languages.NAME.language_servers`) configure servers that an extension or Zed already registered, and map file names to languages Zed already has.
   - Rig has no Tree-sitter grammar. `rig-lang/tree-sitter-rig` on GitHub is another language's. Zed's extension registry has no Rig extension.
   - A dev extension is installed from the Extensions page (`zed: install dev extension`); no CLI flag does it.
9. **Sublime Text's LSP package** (`sublimelsp/LSP`, latest `4070-2.16.0`, 2026-10-18; read from the repository's docs and settings):
   - Since 2.10.0 (2026-04-18), custom servers go in `Packages/User/LanguageServers.sublime-settings`, each a top-level key with `enabled`, `command`, `selector` and `initialization_options` (snake case since 2.9.0; `initializationOptions` is deprecated). `"clients"` in `LSP.sublime-settings` still works but is deprecated.
   - `selector` is matched against the view's base scope, so `.rig` files need a syntax whose scope is `source.rig`.
   - `show_inlay_hints` is `false` by default (`LSP: Toggle Inlay Hints` per window).
   - The server's standard error shows in the LSP log panel (`LSP: Toggle Log Panel`; `plugin/core/windows.py:482-486`).
   - Since 2.10 the package sends `workspace/didChangeConfiguration` with the client's `settings`.
   - Sublime Text reads `.sublime-syntax` and plist `.tmLanguage` grammars, not the JSON TextMate form `editors/vscode/syntaxes/rig.tmLanguage.json` is in.
10. **Highlighting.**
    - Rig's only grammar is VS Code's TextMate grammar, `editors/vscode/syntaxes/rig.tmLanguage.json`. The site uses it too (`site/.vitepress/config.mts:10-13`).
    - Neovim, Helix and Zed colour with Tree-sitter grammars, and Neovim with Vim syntax files: none exists for Rig. Neovim 0.13's `vim/filetype.lua` doesn't know `.rig`.
    - The server has no semantic tokens (design: Out).
    - So no editor on the page colours Rig.
11. **The site.**
    - Nav: `site/.vitepress/config.mts:71-76` (Install, Features, Specification, Roadmap). `srcExclude: ['README.md']` (`:47`); any other `.md` under `site/` is a page.
    - `site/package.json:7`: `"docs:build": "node scripts/spec.mjs && vitepress build && node scripts/check-anchors.mjs"`.
    - `.github/workflows/docs.yml:8-18`: runs on `docs/**`, `site/**`, `editors/vscode/syntaxes/**` and itself, on pushes to `main` and on PRs, with `npm ci` and `npm run docs:build` (`:43-46`; the comment at `:45` says the build fails on a broken link in `docs/rig-spec.md`) on Linux.
    - `site/install.md:248` "## VS Code extension", `:262` its last paragraph. `site/features.md:101` the **VS Code** bullet. `README.md:176-178` "## Editor support".

## Decisions

1. **The page's structure.** `site/editors.md`, title "Editors", heading "Using rig lsp from other editors":
   - **Intro:**
     - VS Code has the extension, which starts `rig lsp` itself: [Install](/install#vs-code-extension).
     - Any other editor that speaks the Language Server Protocol runs `rig lsp`.
     - `rig lsp` is in the releases after 0.6.0 (Fact 1).
     - The page was checked with Neovim 0.11.7 and 0.13.0 and Helix 25.07.1, on Windows and Linux (Fact 7 says how far Helix was on Windows).
   - **## What every editor needs** (Facts 1-5):
     - The command: `rig lsp`, with the `rig` on the `PATH` or a full path. It must be the `rig` whose modules the programs use.
     - Files: `.rig`. The language id doesn't matter.
     - The root, the folder the server finds programs in: the nearest directory with `rig.lock` or `build.rig`, else the repository's. The server checks every program there and shows errors in files that aren't open too.
     - One server per project: files of Basic or of a library that go to definition opens are answered by the same server. A second one wouldn't know them (Fact 6).
     - A file opened in no folder is checked alone.
     - Inlay hints: the server always offers them, and each editor turns them on in its own way.
     - The log: standard error, `rig lsp: ...` lines, and where each editor shows it.
     - Colours: none (Fact 10). Say it once, plainly; promise nothing.
   - **## Settings:** the table of Fact 2, with one more column saying what each does, worded as spec 10.1 words it.
     - They go in `initializationOptions`.
     - A missing key keeps its default. A wrong value is logged and ignored.
     - An editor may also send them later in `workspace/didChangeConfiguration`, under a `rig` key (`settings = { rig = { ... } }` in Neovim, `"settings": { "rig": { ... } }` in Sublime Text). Helix can't, so a change there needs `:lsp-restart`.
   - **`::: warning Compile-time code`** box, right after the table:
     - Checking a program runs its `#run` code and `#modify` blocks, as `rig check` does.
     - `runCompileTimeCode` is `true` when the editor doesn't say.
     - VS Code turns it off in Restricted Mode. These editors have no such thing that `rig lsp` is told of.
     - Before opening a folder you didn't write, set it to `false`: its names that depend on a `#run` then show no type, with no error.
     - Helix also reads a folder's own `.helix/languages.toml` without asking, so a folder can turn it back on, or change the command (Fact 7).
   - **## Neovim**, **## Helix**, **## Sublime Text**: Decisions 3, 4, 5 and 7. No Zed section and no Zed claim anywhere on the page (Settled 1).
   - Then a line linking spec 10.1 for everything the server does (`/spec/implementation#101-the-rig-command`).
2. **Root markers:** `rig.lock`, then `build.rig`, then `.git` where the editor has a fallback list.
   - `rig.lock` is what makes a project (Fact 3).
   - `build.rig` marks a project with no libraries yet.
   - `.git` covers a program of several files with neither, which, checked alone, would show false errors in a `#load`ed file.
   - Helix's fallback is its own workspace (the `.git` directory above, or the directory `hx` started in), so its list is `["rig.lock", "build.rig"]`.
3. **Neovim (0.11 or later)**, in `init.lua`. This is the snippet that was run (Fact 6), byte for byte:
   ```lua
   vim.filetype.add({ extension = { rig = 'rig' } })

   vim.lsp.config('rig', {
     cmd = { 'rig', 'lsp' },
     filetypes = { 'rig' },
     root_markers = { 'rig.lock', 'build.rig', '.git' },
     -- One rig lsp for the whole session, as VS Code has one per window: a
     -- file of Basic or of a library that go to definition opens is one it
     -- knows already.
     reuse_client = function(client, config)
       return client.name == config.name
     end,
     init_options = {
       runCompileTimeCode = true, -- false in a folder you don't trust
     },
   })
   vim.lsp.enable('rig')
   vim.lsp.inlay_hint.enable(true)
   ```
   - The text says what each part does.
   - `runCompileTimeCode` is always written, so the table is never empty, which Neovim would send as `[]` (Fact 6).
   - Because of `reuse_client`, one Neovim serves one project: a second project's files opened in the same Neovim are checked alone, as files outside every folder are. A second project gets its own Neovim. This is the price of library files working; say it.
   - Keys: `K`, `CTRL-]`, `grr`, `grt`, `grn`, `gO`, insert-mode `CTRL-S`, completion with `CTRL-X CTRL-O` (`:help lsp-completion` for completion as you type), and `vim.diagnostic.setqflist()` for every file's errors.
   - Diagnostics show as signs and underlines (`vim.diagnostic.config({ virtual_text = true })` puts the message at the end of the line).
   - The log: `:checkhealth vim.lsp` names `lsp.log`. Each line there is marked `ERROR ... stderr`; they are the server's log, not errors.
   - `:lsp restart` from 0.12 on.
4. **Helix.** These snippets were run on Linux and read by `hx --health rig` on Windows (Fact 7):
   ```toml
   # languages.toml
   [language-server.rig]
   command = "rig"
   args = ["lsp"]
   config = { runCompileTimeCode = true } # false in a folder you don't trust

   [[language]]
   name = "rig"
   scope = "source.rig"
   file-types = ["rig"]
   roots = ["rig.lock", "build.rig"]
   language-servers = ["rig"]
   comment-token = "//"
   indent = { tab-width = 4, unit = "    " }
   ```
   ```toml
   # config.toml: the types of x := value declarations
   [editor.lsp]
   display-inlay-hints = true
   ```
   - Where the files are: `~/.config/helix/` on Linux, `%AppData%\helix\` on Windows.
   - `config` is sent as `initializationOptions` (Fact 7).
   - Keys: `space k`, `gd`, `gy`, `gr`, `space r`, `space s`, `space S`, `space d` and `space D`; completion and signature help as you type.
   - The log: `:log-open`, lines `rig err <- "rig lsp: ..."`.
   - `hx --health rig` says whether `rig` is found.
5. **Sublime Text (LSP package 2.10 or later).** Not run (Decision 7). The text says so on the page. Two files in `Packages/User` (Preferences > Browse Packages):
   ```yaml
   # Rig.sublime-syntax: .rig files as source.rig, for LSP's selector; it colours comments only
   %YAML 1.2
   ---
   name: Rig
   file_extensions: [rig]
   scope: source.rig
   contexts:
     main:
       - match: '//.*$'
         scope: comment.line.double-slash.rig
   ```
   ```json
   // LanguageServers.sublime-settings (Preferences: LSP Server Configurations)
   {
     "rig": {
       "enabled": true,
       "command": ["rig", "lsp"],
       "selector": "source.rig",
       "initialization_options": { "runCompileTimeCode": true }
     }
   }
   ```
   - Older LSP: the same object under `"clients"` in `LSP.sublime-settings`.
   - Inlay hints: `"show_inlay_hints": true` in `LSP.sublime-settings`, or `LSP: Toggle Inlay Hints`.
   - The root is the window's folders: open the project's folder (File > Open Folder, `subl .`).
   - The log: `LSP: Toggle Log Panel`.
   - Before writing the page, the implementer checks the syntax against Sublime's `sublime-syntax` documentation and the JSON against the LSP package's `sublime-package.json` schema (read, not run).
6. **Zed:** dropped (Settled 1). Zed is left off the page: no section, no snippet, no workaround, no follow-up issue. Fact 8 stays as the reason.
7. **What the page claims as checked:** Neovim 0.11.7 and 0.13.0, and Helix 25.07.1, with their versions on the page (Decision 1's intro). Sublime Text's section says it hasn't been checked yet and asks for a report if something doesn't work (Settled 2).
8. **Links:**
   - `config.mts` nav: `{ text: 'Editors', link: '/editors' }` after Install.
   - `site/install.md`'s VS Code section ends with "Other editors: [Editors](/editors)."
   - `site/features.md` gets a bullet after **VS Code**: "**Other editors:** `rig lsp` serves any editor that speaks the Language Server Protocol; [Editors](/editors) sets up Neovim, Helix and Sublime Text."
   - `README.md`'s Editor support gets one line: "Other editors run `rig lsp` themselves: [Editors](https://woozchucky.github.io/rig/editors) sets up Neovim, Helix and Sublime Text."
9. **Verification of the snippets** (settled: process, not what users see). Every snippet in Decisions 3 and 4 is copied out of `site/editors.md` into the scratch config, never retyped, and run against a scratch copy of rig-json.
   - **Neovim:** Appendix A's driver, headless, on Windows (0.13.0) and Linux (0.11.7, 0.13.0). Every line of Fact 6 must hold again: client and root, hover, definition, references, signature help (inside the parentheses, off the string), inlay hints, diagnostics after an edit, completion after `error.`, rename, definition into Basic with one client.
   - **Helix:** Appendix B, Linux, in `tmux`. Hover, `gd`, rename, completion, diagnostics and inlay hints as in Fact 7, plus `rig lsp: runCompileTimeCode true` in the log. On Windows, `hx --health rig`.
   - **Sublime Text:** none (Decision 7).
   - The PR body lists what ran where, with the editors' versions and the archives' SHA-256.
   - The design's by-hand run of Neovim on rig-json, on Windows and Linux, stays the maintainer's, before the milestone closes. This plan doesn't replace it.
10. **The settings check** (Task 2), `site/scripts/check-settings.mjs`. It reads:
    - `src/lsp.cpp`'s `lsp_read_settings` body: from `static bool lsp_read_settings(` to the next line that is `}`. In it, every `json_get(settings, "KEY")`.
    - `site/editors.md`'s settings table: the rows under `## Settings` whose first cell is `` `KEY` ``.

    It fails with each difference named (`src/lsp.cpp reads checkDelay, which site/editors.md's settings table doesn't list`; `site/editors.md lists foo, which src/lsp.cpp doesn't read`). It also fails when it finds no keys in either: a renamed function or heading. It runs first in `docs:build`, before `vitepress build`, so it fails fast. `docs.yml` gains `src/lsp.cpp` in both `paths` lists, so a server change that adds a setting runs it. It catches the page and the server drifting apart; nothing else does.

## Review Focus

1. **Every statement on the page is true of `a6fcaba9`.** Each one should trace to a Fact: defaults, types, what a missing key does, root, log, what isn't there (colours). The reviewer reads `lsp_read_settings` and spec 10.1 against the page.
2. **The snippets are the ones that ran:** byte for byte against the scratch configs of Decision 9, which the PR body records.
3. **The warning:** says that `runCompileTimeCode` is on unless set, what it runs, how to turn it off, and Helix's folder config.
4. **No promises:** no grammar, nothing about Zed (Settled 1), no Sublime claim beyond "not checked yet".
5. **The check:** fails on each kind of drift (a key missing from the page, a key the server doesn't read, no keys found). It reads only what it names, and runs in CI when `src/lsp.cpp` changes.

---

### Task 1: The page and its links

**Files:**
- Create `site/editors.md` (Decisions 1-5 and 7; Decision 6 is dropped).
- Modify:
  - `site/.vitepress/config.mts` (`:71-76`);
  - `site/install.md` (`:262`);
  - `site/features.md` (after `:101`);
  - `README.md` (`:176-178`).

- [ ] **Step 1: Write the page** as Decisions 1-5 and 7 say. The snippets are the plan's, unchanged. Each editor's section has the same order: what to install or have, the files with the snippets, the keys, inlay hints, the log, what's not there.
- [ ] **Step 2: The links** (Decision 8).
- [ ] **Step 3: Build:** in `site`, `npm ci; npm run docs:build`. It must pass, with no dangling anchor. Open `.vitepress/dist/editors.html` (or `npm run docs:preview`). Check:
  - the nav entry;
  - the warning box;
  - the four code blocks' highlighting (`lua`, `toml`, `yaml`, `json`: Shiki has them);
  - the links to Install and to spec 10.1.
- [ ] **Step 4: Run the snippets** (Decision 9, Appendices A and B), on Windows then Linux, one at a time:
  - release `rig` from the worktree, on Windows (`build.bat release`) and Linux (`./build.sh release`);
  - rig-json copied into scratch, `rig fetch` with a scratch `RIG_CACHE`;
  - the editors downloaded and checked.

  Every expectation must hold. If one doesn't, the page changes (or Decision 3/4 does, with the reviewer's agreement), and the run is repeated.
- [ ] **Step 5:** Commit `Docs: using rig lsp from Neovim, Helix and Sublime Text`, push.

---

### Task 2: The settings check

**Files:**
- Create `site/scripts/check-settings.mjs` (Decision 10), in `check-anchors.mjs`'s style: a header comment saying what it checks and when it fails; `node:fs`, `node:path` and `node:url` only (`fileURLToPath`, which `check-anchors.mjs` uses to find its own directory).
- Modify:
  - `site/package.json:7`: `"docs:build": "node scripts/check-settings.mjs && node scripts/spec.mjs && vitepress build && node scripts/check-anchors.mjs"`;
  - `.github/workflows/docs.yml:8-18`: `- 'src/lsp.cpp'` in both `paths`; the comment at `:45` also names the settings check;
  - `site/README.md`: one sentence on the check, beside `check-anchors.mjs`'s.

- [ ] **Step 1: Write it.** Paths come from the script's own directory (`../../src/lsp.cpp`, `../editors.md`), as `check-anchors.mjs` finds `dist`.
- [ ] **Step 2: See it pass:** `node scripts/check-settings.mjs` prints `check-settings: 6 settings, the same in src/lsp.cpp and editors.md` and exits 0.
- [ ] **Step 3: See it fail, by hand, in a scratch copy of the two files** (the script takes optional paths for this: `node scripts/check-settings.mjs [LSP_CPP] [EDITORS_MD]`). Each case must exit 1 with its message:
  - `checkDelay`'s row removed;
  - a row `` `foo` `` added;
  - `## Settings` renamed;
  - `lsp_read_settings` renamed.
- [ ] **Step 4:** `npm run docs:build` passes.
- [ ] **Step 5:** Commit `Check that the editors page lists every setting rig lsp reads`, push.

---

## Appendix A: the Neovim driver (scratch only, not committed)

Run from the rig-json copy. On Windows (PowerShell):

```powershell
$env:RIG_CACHE = "$S\cache"
$env:XDG_CONFIG_HOME = "$S\xdg\config"; $env:XDG_DATA_HOME = "$S\xdg\data"
$env:XDG_STATE_HOME = "$S\xdg\state"; $env:XDG_CACHE_HOME = "$S\xdg\cache"
$env:PATH = "C:\dev\rig-wt\316\bin;$env:PATH"
$env:RIG_NVIM_OUT = "$S\nvim.out"; $env:RIG_NVIM_FILE = 'tests\parse.rig'
& "$S\dl\nvim-win\x\nvim-win64\bin\nvim.exe" --headless -i NONE -u "$S\scripts\init.lua" -c "luafile $S\scripts\drive.lua"
```

On Linux it's the same with `export`.
- `$S` is the scratch directory the planner's downloads are in: on Windows `scratchpad\p316` (Neovim 0.13.0 in `dl\nvim-win\x\nvim-win64`, Helix in `dl\helix-win\x\helix-25.07.1-x86_64-windows`); in WSL `~/rig-scratch/p316` (Neovim 0.13.0 in `dl/nvim/nvim-linux-x86_64`, 0.11.7 in `dl/nvim011/nvim-linux-x86_64`, Helix in `dl/helix/helix-25.07.1-x86_64-linux`).
- `init.lua` is Decision 3's snippet, copied from the page.
- `drive.lua` opens `tests/parse.rig`, waits for the client and for `rig/idle`, and writes one line per check to `RIG_NVIM_OUT`. The planner's `$S/scripts/nvim/drive.lua` asks signature help at 4:34, inside the string, where the server answers null (`signature: nil` in its outputs); the 4:31 below is the position that answered (`drive2.lua`), so the driver is changed to it.

The protocol positions are 0-based, in rig-json `c81952d`:
- hover, definition and references at line 4, column 24 (`json_parse`);
- signature help at 4:31 (after `json_parse(`, before the string);
- `vim.lsp.inlay_hint.get` for lines 0-20 (`4:: Json_Value`, `4:: Json_Error`);
- `nvim_buf_set_lines(buf, 16, 16, true, { '    n: int = "a";', '    error.' })`, then `rig/idle`, then `vim.diagnostic.get` and completion at 17:10;

The cursor rows are 1-based, as `nvim_win_set_cursor` takes them:
- the two lines removed, then `vim.lsp.buf.rename('blank')` at row 16, column 4 (`zeroed`, 0-based line 15);
- `vim.lsp.buf.definition()` on `builder_to_string` at row 96 of `tests/parse.rig`, then `vim.lsp.get_clients()`: one.

## Appendix B: the Helix run (Linux, scratch only)

`languages.toml` and `config.toml`, copied from the page, go in `$S/xdg/config/helix/`. Then:

```bash
T="tmux -L p316"
$T new-session -d -s hx -x 160 -y 45 -c $S/work/rig-json \
  "env XDG_CONFIG_HOME=$S/xdg/config XDG_DATA_HOME=$S/xdg/data XDG_STATE_HOME=$S/xdg/state XDG_CACHE_HOME=$S/xdg/cache PATH=$WT/bin:/usr/bin:/bin RIG_CACHE=$S/cache $HX -vv --log $S/hx.log tests/parse.rig:5:25; sleep 30"
sleep 4; $T send-keys -t hx Space k; sleep 1.5; $T capture-pane -p -t hx   # hover popup
```

Then, one at a time, each followed by `capture-pane`:
1. `Escape`, `g d`: the status line says `src/parse.rig 8:1`.
2. `C-o`, `:16` `Enter`, `g s`, `Space r`, `C-u`, `blank` `Enter`: lines 16-17 say `blank`.
3. `:17` `Enter`, `o`, then `send-keys -l` for `n: int = "a";`, `Enter`, `error.`: the completion menu lists `message`, `line`, `column`.
4. `Escape`, `Space D`: the workspace diagnostics.
5. `:qa!`.

Then `grep -o 'rig lsp: [^"\\]*' $S/hx.log` must show `initialized by helix 25.07.1 ...: positions in utf-8` and `runCompileTimeCode true`.

## Notes

- **Neovim's empty `init_options`** is sent as `[]`, which the server logs as `the settings must be an object` and then ignores. The page's snippet avoids it (Decision 3). Taking an empty array as an empty object would be a server change. If wanted, file it as an issue; it's not this one's.
- **Helix's folder config** (Fact 7) is Helix's own behaviour, not something `rig lsp` can prevent. The page says so in the warning.
- **Zed** needs a Tree-sitter grammar for Rig before any extension. That would also give Neovim and Helix colours. It's a project of its own; the maintainer chose to leave Zed off the page with no follow-up issue (Settled 1).

## Settled by the maintainer

1. **Zed is left off the page** (option c). The page covers Neovim, Helix and Sublime Text; it has no Zed section and makes no Zed claim. Decision 6 and every "Zed" in the page's intro, headings, nav text, README line and `site/features.md` bullet are dropped (the Facts about Zed stay, as the reason). No follow-up issue is filed. Task 1's commit summary is `Docs: using rig lsp from Neovim, Helix and Sublime Text`.
2. **Sublime Text's section is published, marked "not checked yet"** (option a). The page's intro names the editors and versions that were checked (Neovim 0.11.7 and 0.13.0, Helix 25.07.1).
3. **The snippets write `runCompileTimeCode` as `true` explicitly** (option a), each commented that it should be `false` in a folder you don't trust, with the warning box after the settings table (including Helix reading a folder's own `.helix/languages.toml`).
