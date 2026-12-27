---
title: Editors
---

# Using rig lsp from other editors

VS Code has [the extension](/install#vs-code-extension), which starts `rig lsp`, Rig's language server, itself. Any other editor that speaks the Language Server Protocol can run `rig lsp` too, and this page says how for Neovim, Helix and Sublime Text. `rig lsp` is in the releases after 0.6.0; until one is out, [build Rig from source](/install#build-from-source) for it.

The setups for Neovim and Helix below are the ones that were checked: Neovim 0.13.0 on Windows and Linux, Neovim 0.11.7 on Linux, and Helix 25.07.1 on Linux, whose files Helix 25.07.1 on Windows reads too (`hx --health rig` finds the server with them). Sublime Text's hasn't been checked yet.

## What every editor needs

- **The command:** `rig lsp`, with `rig` found on the `PATH` or named by its full path. The server checks programs with its own executable, so it must be the `rig` whose modules your programs use: the one you build them with. `--stdio`, which some editors add, changes nothing.
- **The files:** `.rig` files. The server doesn't read the language id the editor gives them, so any name will do.
- **The root:** the folder the server finds programs in, the project's: the directory of its `rig.lock`, or of its `build.rig` for a project with no libraries yet, else the repository's. The server checks every program it finds there, and shows the errors of files that aren't open too. A file opened in no folder is checked alone, and its errors show in that file only.
- **One server for the project:** go to definition opens files of Basic, or of a library in the cache, which are outside the project's folder. The server that checks the project knows them, and answers there too. A second server started for such a file would check it alone, and know nothing of it: Neovim's setup below keeps it from starting one.
- **Inlay hints:** the server always offers them, the type of each `x := value` declaration after its name. Each editor turns them on in its own way, below.
- **The log:** the server writes a log to its standard error, each line starting `rig lsp:`: whether it runs compile-time code, a setting whose value is wrong, the folders it scans, the checks it runs. Each editor shows it in a place of its own, below.
- **Colours:** none. Rig's only grammar is the VS Code extension's, and these editors colour with grammars of their own, which Rig doesn't have; the server sends no colours either. `.rig` files show as plain text (Sublime Text's setup below colours their comments), with everything else the server does.

## Settings

The server reads its settings from `initializationOptions`, the object an editor sends when it starts the server. A setting left out keeps its default; one whose value is wrong is said in the log, and keeps its value too. An editor may also send them later, in a `workspace/didChangeConfiguration` notification, under a `rig` key: `settings = { rig = { ... } }` in Neovim's `vim.lsp.config`, `"settings": { "rig": { ... } }` in Sublime Text's server configuration. Helix sends its `config` there without the `rig` key, so the server doesn't read it there, and a change of it needs `:lsp-restart`. Give `runCompileTimeCode` in `initializationOptions` all the same, as the setups below do: the server starts checking once it has found the programs, without waiting for that notification. A `false` that comes only there stops the checks that run, and the programs are checked again without it, but some compile-time code may have run by then.

| Setting | Value | Default | What it does |
|---|---|---|---|
| `runCompileTimeCode` | `true` or `false` | `true` | With `false`, a check runs no compile-time code (see the warning below). |
| `check` | `"onType"`, `"onSave"` or `"off"` | `"onType"` | When a program is checked: after each edit, when a file is saved, or never, with nothing shown. |
| `checkTimeout` | seconds, a number of 0 or more | `10` | A check that runs longer is stopped, and said on the program's main file; `0` is no limit. |
| `checkDelay` | milliseconds, a whole number of 0 or more | `150` | How long after the last edit a check starts. |
| `main` | a path, or a list of paths, relative to the first workspace folder | none | A program's main file, or several; `""` is none. |
| `exclude` | a list of globs, relative to a workspace folder | `[]` | The files and directories the server leaves out: `*` is any characters within a name, `**` any number of names, `?` one character. An excluded file is checked, alone, only while it is open. |

::: warning Compile-time code
Checking a program runs its compile-time code, as `rig check` does: each `#run` in an expression, and the `#modify` blocks of its generics. That code runs as you, and can read and write files and start programs. A top-level `#run`, which runs only when the program is built, never runs while checking.

`runCompileTimeCode` is `true` when the editor doesn't say. The VS Code extension sets it to `false` in Restricted Mode, for a folder you haven't trusted; these editors have nothing of the kind that `rig lsp` is told of. Before you open a folder you didn't write, set it to `false` in the setup below: the names whose types depend on a `#run` then show no type, with no error.

Helix also reads a folder's own `.helix/languages.toml` without asking, so a folder can set `runCompileTimeCode` back to `true`, or change the command Helix starts.
:::

## Neovim

Neovim 0.11 or later, with `rig` on its `PATH` (or a full path in `cmd`). In your `init.lua` (`:echo stdpath('config')` says which folder it is in):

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
    return client.name == config.name and not client:is_stopped()
  end,
  init_options = {
    runCompileTimeCode = true, -- false in a folder you don't trust
  },
})
vim.lsp.enable('rig')
vim.lsp.inlay_hint.enable(true)
```

- `vim.filetype.add` gives `.rig` files the file type `rig`, which Neovim doesn't know.
- `vim.lsp.config` says how to start the server, for which file type, and where its root is: the nearest directory above the file with a `rig.lock`; with none, the nearest with a `build.rig`; with neither, the nearest with `.git`.
- `reuse_client` sends every `.rig` file to the one server, while it runs; a file opened while it stops, after `:lsp stop`, starts a new one. Without it, Neovim starts another server for a file whose root is another, as Basic's files and a library's are. So one Neovim serves one project: a second project's files opened in it are checked alone, as a file in no folder is. Open a second project in a Neovim of its own.
- `init_options` holds the [settings](#settings). Keep a key in it: Neovim sends an empty table as `[]`, which isn't an object, and the server says so in its log and reads none.
- `vim.lsp.enable` starts the server when a `.rig` file opens, and `vim.lsp.inlay_hint.enable` shows the inlay hints, in every buffer.

The keys are Neovim's own: `K` shows what a name is, `CTRL-]` goes to its definition, `grt` to its type's (from Neovim 0.11.3 on), `grr` lists its references, `grn` renames it, `gO` lists the file's symbols, and `CTRL-S` in insert mode shows the call's signature. `CTRL-X CTRL-O` completes (`:help lsp-completion` says how to complete as you type). The errors show as signs and underlines; `vim.diagnostic.config({ virtual_text = true })` puts each message at the end of its line, and `:lua vim.diagnostic.setqflist()` lists every file's in the quickfix list.

The log: `:checkhealth vim.lsp` names Neovim's `lsp.log`, where what the server writes is logged in entries marked `[ERROR]` and `"rig" "stderr"`, several of its lines to an entry. They are the server's log, not errors. `:lsp restart` restarts the server, from Neovim 0.12 on; in 0.11, `:lua vim.lsp.stop_client(vim.lsp.get_clients({ name = 'rig' }))` and then `:edit` do.

## Helix

Helix with `rig` on its `PATH` (or a full path in `command`). In `languages.toml`, in `~/.config/helix/` on Linux and `%AppData%\helix\` on Windows:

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

- `[language-server.rig]` says how to start the server. Helix sends its `config` as `initializationOptions`: it holds the [settings](#settings).
- `[[language]]` makes `.rig` files the language `rig`, served by `rig lsp`. The root is the outermost directory that holds `rig.lock` or `build.rig`, looked for up to Helix's workspace: the repository `hx` was started in, or, outside one, the directory it was started in. With neither, it is the repository; outside one, the server gets no folder and checks each file alone, as a file opened in no folder is. So outside a repository, start `hx` in the project's folder. `comment-token` and `indent` are for Helix's own commands, commenting lines and indenting.
- `hx --health rig` says whether Helix finds `rig`.

The inlay hints show with this in `config.toml`, in the same folder:

```toml
# config.toml: the types of x := value declarations
[editor.lsp]
display-inlay-hints = true
```

The keys are Helix's own: `space k` shows what a name is, `gd` goes to its definition, `gy` to its type's, `gr` lists its references, `space r` renames it, `space s` lists the file's symbols and `space S` the workspace's, and `space d` lists the file's errors and `space D` the workspace's. Completion and the call's signature show as you type.

The log: `:log-open`, where each line the server writes shows as `rig err <- "rig lsp: ..."`, marked `[ERROR]`. They are the server's log, not errors. `:lsp-restart` restarts the server, which a change of `config` needs.

## Sublime Text

::: warning Not checked yet
Unlike Neovim's and Helix's, this setup hasn't been run. If something in it doesn't work, please [open an issue](https://github.com/WoozChucky/rig/issues) saying what.
:::

Sublime Text 4, with the LSP package 2.10 or later (Package Control's `LSP`) and `rig` on its `PATH` (or a full path in `command`). LSP starts a server for the files whose scope its `selector` names, and Sublime Text knows no `.rig` files, so two files go in `Packages/User` (Preferences > Browse Packages...). The first gives `.rig` files the scope `source.rig`:

```yaml
%YAML 1.2
---
# Rig.sublime-syntax: .rig files as source.rig, for LSP's selector; it colours comments only
name: Rig
file_extensions: [rig]
scope: source.rig
contexts:
  main:
    - match: '//.*$'
      scope: comment.line.double-slash.rig
```

The second says how to start the server, with the [settings](#settings) in `initialization_options`:

```json
// LanguageServers.sublime-settings (Preferences: LSP Server Configurations)
{
  "rig": {
    "enabled": true,
    "command": ["rig", "lsp"],
    "selector": "source.rig",
    "initialization_options": { "runCompileTimeCode": true } // false in a folder you don't trust
  }
}
```

With LSP 2.9, the same `"rig"` object goes under `"clients"` in `LSP.sublime-settings` (Preferences: LSP Settings). LSP before 2.9 reads `initializationOptions` there, not `initialization_options`, and leaves the settings out otherwise: `runCompileTimeCode` then stays `true`.

The root is the window's folders: open the project's folder (File > Open Folder..., or `subl .` in it).

The commands are in the command palette: `LSP: Goto Definition`, `LSP: Goto Type Definition`, `LSP: Find References`, `LSP: Rename Symbol`, `LSP: Goto Symbol`, `LSP: Goto Symbol in Project` and `LSP: Toggle Diagnostics Panel`; `Preferences: LSP Key Bindings` binds keys to them. The inlay hints show with `"show_inlay_hints": true` in `LSP.sublime-settings`, or `LSP: Toggle Inlay Hints` in a window.

The log: `LSP: Toggle Log Panel`. `LSP: Restart Server` restarts the server.

Everything `rig lsp` does, from the programs it finds to what each request answers, is in section 10.1 of [the specification](/spec/implementation#101-the-rig-command).
