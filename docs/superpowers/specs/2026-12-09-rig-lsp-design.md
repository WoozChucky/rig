# rig lsp, the language server: design

## Intent

Milestone 7 gives Rig its tools. `rig test` shipped in 0.6.0. This design is for the other one: `rig lsp`, a language server inside the `rig` command, so that VS Code and any editor that speaks the Language Server Protocol (Neovim, Helix, Zed, Sublime, Emacs) understand Rig: errors as you type, hover, go to definition, find references, completion, rename, an outline.

Today the VS Code extension shows errors only. It runs a fresh `rig check --stdin` (or `--stdin-for MAIN`) on each edit and reads the error lines back, and its own JavaScript searches for the program a `#load`ed file belongs to. Nothing else in an editor knows what a name means. The original design (`2026-11-11-rig-language-design.md`) promised `rig lsp` reusing the compiler's front end, and made the front end recover from errors and keep exact positions for it.

Milestone 7's language server is done when, in VS Code and in one other LSP editor (Neovim), on Windows and Linux, a user editing rig-json can hover any name for its type and comment, jump to its declaration (in the project, in Basic, in a fetched library), find its references, rename a local or a project declaration, complete names and members as they type, and see every error of the program while typing, including inside the procedure they are typing in.

## Scope

**In:**
- the `rig lsp` command: a server over standard input and output, JSON-RPC 2.0, LSP 3.17;
- diagnostics for the whole program as you type, with ranges, in every file of the project;
- hover: a declaration's type or signature and its comment;
- go to definition, go to type definition, find references, document highlights;
- document symbols (the outline) and workspace symbols;
- completion: names in scope, members after `.`, a module's names after `J.`, an enum's names after `.` where the type is known, keywords and directives;
- signature help in calls;
- rename of locals, parameters, fields and the project's own declarations;
- inlay hints: the type of a `x := ...` declaration;
- the front-end work these need: recovery inside a procedure's body, end positions, every written name linked to its declaration, block scopes kept;
- the VS Code extension moved onto the server, through Microsoft's `vscode-languageclient`, replacing its own live check;
- a page on using `rig lsp` from other editors.

**Out (non-goals):**
- formatting (`rig fmt` is later, design line 43);
- semantic tokens: the TextMate grammar colours Rig well today; later, if needed;
- code actions and quick fixes;
- incremental checking: every check is a whole program's, from scratch (see Approaches);
- a debug adapter: debugging stays with cpptools as today;
- renaming across fetched libraries or Rig's own modules: they aren't the project's code.

**Anti-goals:**
- an editor that runs a stranger's compile-time code because a folder was opened (see `#run` below);
- a server a broken program, a hanging `#run` or a crash can take down;
- answers that disagree with `rig build`: the server checks with the compiler itself, never a second parser.

## Constraints

- **The compiler is the checker.** Every answer comes from `rig`'s own loader and checker, the same that `rig build` runs.
- **Cheap enough to redo.** Measured on Windows with Rig 0.6.0: `rig check` of hello world with Basic (6,900 lines) takes 20 ms; rig-json's tests (11,000 lines) 42 ms, of which loading is 12 ms, checking 4 ms and expression `#run`s 14 ms; starting a `rig` process is about 11 ms. A whole-program check per edit is affordable for programs of this size.
- **The front end mutates its tree** (the checker writes types and declarations into the nodes, and clones generics' bodies), so a checked tree can't be reused for the next check: every check loads and parses again, Preload and Basic included.
- **What the checker keeps today** (recon, 2026-12-09): nodes have a start position, not an end; identifiers point at their declaration (`Ast_Name.decl`), calls at their procedure, operators at theirs; member accesses keep only a field index; written type names (`Ast_Type`) keep no declaration; a generic's own body is never resolved, only its instances' clones; block scopes are popped and the top-level tables freed when checking ends.
- **No recovery inside bodies.** One syntax error drops the whole procedure being edited, so the place a user is typing has no tree at all (`parser.h:216`). Top-level recovery is good.
- **Expression `#run`s and `#modify` blocks run during a check**, in the checking process: they can print to stdout, call `exit`, loop forever, load DLLs (which stay loaded, and on Windows locked, for the process's life).
- **Columns are bytes**, 1-based; a tab is one column. LSP counts UTF-16 code units unless the client accepts UTF-8 (`positionEncoding`, LSP 3.17).
- **No JSON code in `src/`.** JSON-RPC needs a reader and a writer.
- **No third-party C++ dependencies** beyond LLVM, libclang and mbedTLS (Linux); the server is Rig's own C++.
- **The VS Code extension** targets VS Code 1.75 and has no npm dependencies today; it gains `vscode-languageclient` (as settled), so it gains `node_modules`, a lockfile and a bundling step.

## Approaches considered

**A. In-process, whole-program check per edit.** `rig lsp` keeps the documents and, after an edit, loads and checks the program inside its own process, in a fresh arena, then answers from the tree. Fast (no process start), and the tree is right there for queries. But the front end isn't built to run indefinitely in one process: AST arrays are `malloc`ed and never freed, derived types accumulate, a `#run`'s DLLs stay loaded and locked, an `atexit` handler holds a static pointer; and a `#run` that prints corrupts the JSON-RPC channel on stdout, one that calls `exit` kills the server, one that loops hangs it. Every one of those would have to be fixed, and stay fixed.

**B. A long-lived server and a checking child per check (chosen).** `rig lsp` holds the protocol, the documents and the latest results, and never checks anything itself. For each check it starts `rig lsp-check`, a child process of the same executable, hands it the program's main file and the editor's unsaved texts, and reads back an **index**: every diagnostic, declaration, reference, scope and hover text of the program, as JSON. It answers every query from the newest index. A child that hangs is killed at a time limit; one that crashes or exits costs one check; its memory, DLLs and output go away with it. The price is a process start (about 11 ms) and writing the index (a few ms for 11,000 lines), within the 100 ms budget below. Queries never wait on a check: they answer from the last index, mapped through the edits made since (below).

**C. Incremental checking.** Reuse unchanged files' trees and re-check only what an edit touched. Fastest for very large programs, but the checker mutates the tree and resolves across files and modules in passes; making that incremental is a rewrite of the checker. Not justified at today's sizes (11,000 lines in 42 ms). Left for when programs outgrow B: B's index is the boundary such a change would sit behind.

**For VS Code's side:** the extension's own small client (no npm) was weighed against Microsoft's `vscode-languageclient`; the maintainer chose `vscode-languageclient`, which brings every LSP feature with no glue to write, at the cost of npm dependencies and a bundling step.

## The design

### 1. Recovery inside a procedure's body

The parser recovers at statement level, so a syntax error inside a body loses one statement, not the procedure:

- a statement that fails to parse is skipped to the next `;` at its own nesting depth, or to the `}` that closes its block, or to the next line whose indentation is at or left of the statement's start, whichever comes first, and becomes an `Ast_Error_Statement` holding its range;
- an expression that fails inside a statement keeps what parsed before it (`x := foo.` keeps `x := foo` with a member access missing its name, a node the checker marks as an error and skips), so completion after `foo.` has `foo`'s type;
- a block missing its `}` ends where the top-level recovery already ends one (a declaration in column 1);
- only the first error of each statement is reported, as today for each declaration; the checker checks the rest of the body, and names declared before the error are in scope after it.

**No knock-on errors** (settled by the maintainer): a procedure with a syntax error reports that error and the real errors in the rest of its body, never errors the broken statement caused. So a broken statement that starts as a declaration (`x := 1 +;`, `x: Vec2 = ;`, `x :: `) still declares `x`, with the written type if there is one and otherwise an unknown type that every use of it accepts silently, as a failed `#run`'s value is today; a procedure with a syntax error is never told it is missing a `return`, nor that code after the broken statement is unreachable; and an expression whose operand is an error node is not checked further. Spec 9.2, which today says why a body is dropped whole, is rewritten to say this. `tests/errors` expectations change where a body's real later errors now appear; each new case pins one kind of broken statement and the absence of knock-ons.

This is useful to every user, not only editors, and lands first.

### 2. What an editor asks of the front end

The checker records, for every name written in the program, what it means:

- **Ends.** Every node that a query can land on gets an end position (`Ast.end`): names, members, types, literals, calls, blocks, declarations. A diagnostic carries a range (start and end), not a point: the node it is about, or the token for a syntax error.
- **Written types.** An `Ast_Type` naming a type (`Vec2`, `J.Value`, `Table(string, int)`, `*Node`) links to its declaration and keeps the type it resolved to; an alias keeps its alias.
- **Members.** `a.b` links to the `Ast_Field` (through `using` and anonymous members too, each link at the name as written), an enum's `.NAME` and `E.NAME` to the enum member, a struct literal's `name =` to its field, a tagged union's case to its member.
- **Generics.** A generic procedure's or struct's own body is resolved once, at its declaration, as far as it can be without its parameters: names that don't depend on `$T` link as anywhere else, and a name whose meaning depends on the instance links to what it means in the first instance, if any. Instances are never shown to the user as places.
- **Scopes.** Each block's declarations, with the position from which each is visible, are kept after checking, and the top level's lookup (the program's names, `#scope_file`, imports, Preload) is kept as data, so the index can say what is visible at any position.
- **Comments.** A declaration's comment is the run of `//` lines directly above it (no blank line between), as Basic and the libraries already write them; the loader keeps each file's text, so the index reads it from there.
- **Modules and files.** `#import "json"` links to the module's `module.rig`, `#load "x.rig"` to the file, a named import's name to its module.

Nothing here changes what a program means or how it compiles; `rig build`'s output is byte for byte the same.

### 3. The index

`rig lsp-check` checks one program and writes one JSON object, the **index**, describing it. Its input, on standard input, is a JSON object:

```json
{ "main": "C:/proj/src/main.rig", "mode": "program",
  "run_compile_time_code": true,
  "overlays": { "C:/proj/src/world.rig": "...the editor's text..." } }
```

- `mode` is `program` (an ordinary main file), `test` (a `rig test` program: no `main` needed, as `rig test` checks it), `module` (a module's own `module.rig`, checked as `rig test DIR` would make it a program) or `build` (a build program);
- `overlays` replace any number of files' texts, the editor's unsaved ones (today's `--stdin-for` replaces one);
- `run_compile_time_code: false` makes every expression `#run` and `#modify` block unknown instead of run: a name that depends on one is unknown, silently, as after a failed `#run` today (`has_failed_run`), never a false error.

Its output, the index, holds, for every file of the program (Preload, Basic and libraries included, so navigation reaches them):

- `diagnostics`: severity, range, message, and the indented lines `rig build` prints after them (the `#run` call chain, the generic instance chain) as related information;
- `declarations`: an id, name, kind (procedure, struct, union, enum, enum member, field, constant, global, local, parameter, module, library), range of the whole declaration and of its name, the scope it is in, display text for hover (`max :: (a: $T, b: T) -> T`, `x: int`, `Vec2 :: struct { x: float32; y: float32; }`), its comment, and the type's declaration for go to type definition;
- `references`: every place a declaration's name is written, with the declaration's id, the declaration itself included;
- `references` that pass through a generic's body with a meaning that depends on the instance (`a.x` with `a: $T`) are marked `instance_dependent`;
- `scopes`: each block's range, its parent, and its declarations with the position each becomes visible from; each file's top-level visibility (program, module, `#scope_file`, imports);
- `members`: each struct's, union's and enum's members, for completion after `.`;
- `types`: the type of each `:=` declaration without one written, for inlay hints, and of each expression a hover can land on that isn't a name (a call, a member), as display text;
- `calls`: each call's range and its procedure's parameters, for signature help;
- `files`: each file's path, whether it is the project's (editable, renamable) or a library's or Rig's (read-only), and its text's hash, so the server knows which of its documents the index describes;
- `unchecked`: for each project file, the ranges of `#if` branches not taken, and the project files only such branches load (parsed, so their text is known, but not checked).

A declaration's identity across indexes is its file's path and its name's range, never an id of one index, so the server can join the indexes of several programs (section 4).

The child keeps its own standard output for the index and points the C library's standard output, which a `#run` prints to, at a pipe the server reads into its log, so a `#run`'s output never mixes with the index.

### 4. `rig lsp`, the server

`rig lsp` speaks JSON-RPC 2.0 over standard input and output (`Content-Length` framing), LSP 3.17. It logs to standard error, which editors show as the server's output.

- **Encoding.** It offers `utf-8` positions and uses them when the client accepts them; otherwise `utf-16`, converting columns through each document's text.
- **Documents.** It keeps the text of every open document (`textDocument/didOpen`, `didChange` with incremental edits, `didClose`) and watches the project's `.rig` files and `rig.lock` (`workspace/didChangeWatchedFiles`).
- **Programs** (settled by the maintainer: every program, not one per file). A file can belong to several programs: rig-json's `src/parse.rig` is part of the `json` module and of the test program `tests/main.rig`, which imports it. The server finds every program of the workspace and keeps an index for each:
  - its **roots** are the project's `.rig` files that no other project file `#load`s (found by a scan of `#load` lines, refreshed as files change), each checked as `program` when it declares `main`, `build` when it is a build program, `test` when it has `#test` procedures or loads files that do; plus the project's own module, the `module.rig` beside a `rig.lock` with a `module` line, as `module`; plus the client's `rig.main` setting, if set, as `program`;
  - a file belongs to every program whose index lists it;
  - **diagnostics** for a file are those of all its programs, the same message at the same range shown once;
  - **queries** (hover, definition, completion) answer from the first of its programs in the order above, a file's own program first, that knows the place and what it names (one that didn't take an `#if` branch the place is in comes after the others); **references and rename** join every program's index, by the declarations' identity (section 3), and **document highlights** the indexes of the file's programs;
  - a file no program reaches (a `#load`ed file of a program that doesn't exist yet) is checked alone, as `program`, with its diagnostics only.
- **Checking.** All programs are checked once at start, and again when a file they hold changes on disk. After an edit, every program holding the edited file is checked again once the user pauses (150 ms, configurable), in a child (section 3) each with the open documents as overlays: the program the editor is answering from first, then the others, up to as many children at once as the machine has cores, at most 4. One check per program at a time: a newer edit cancels a running check (the child is killed) and starts again. A check that runs past its time limit (10 s, configurable, as `rig.checkTimeout` today) is killed, and the server reports it as a diagnostic on the main file, `checking took longer than 10 s and was stopped`, keeping the last index.
- **Between checks.** Queries answer from the newest index of the document's program. Positions in a document edited since that index are mapped through the edits (a position after an edit moves with it; one inside an edited range has no answer), so hover and definition keep working while a check runs. Completion is the exception: it is asked mid-word, so it uses the newest index's scopes at the mapped position plus the text before the cursor (the word being typed, the operand before a `.`).
- **Diagnostics** are published for every project file the index has errors in, and cleared for those it no longer has; a library's or Rig's own file gets none (an error there is shown on the `#import` that reaches it).
- **Compile-time code.** The server runs `#run` code only when told the workspace is trusted: `initializationOptions.runCompileTimeCode`, `true` when an editor doesn't say. VS Code's extension passes its Workspace Trust (false in Restricted Mode, and the check redone when trust is granted). In an untrusted workspace every check is `run_compile_time_code: false`.
- **Robustness.** A child that crashes or exits without an index costs that check: the server logs it, keeps the last index, and reports `rig lsp-check stopped without an answer (exit status N)` on the main file. The server never checks in its own process, so nothing a program does reaches it.

### 5. The features

From the index, the server answers:

- **Hover:** the declaration's display text in a `rig` code block, then its comment; for an expression that isn't a name, its type.
- **Go to definition** (names, members, types, enum members, modules, `#load` and `#import` strings), **go to type definition**, **find references** (with or without the declaration), **document highlight** (a name's references in the file).
- **Document symbols:** the file's top-level declarations, with struct fields, enum members and a procedure's nested procedures as children; **workspace symbols:** the project's top-level declarations, by a case-insensitive subsequence of the query.
- **Completion:** after `.`, the members of the operand's type (through pointers, and `using` fields as their own names), or after a module's name its public names; after `.` with nothing before it, an enum's members where the expected type is an enum; otherwise the names visible at the position (locals declared above it, parameters, the file's and module's names, imports, Preload), then keywords and directives where a statement or a declaration can start. Each item has its kind and the declaration's display text as detail, and its comment as documentation, given when the item is resolved (`completionItem/resolve`).
- **Signature help:** inside a call's parentheses, the procedure's parameters, the active one by the commas before the cursor; for a generic, its declaration's signature.
- **Rename:** of a local, a parameter, a field, an enum member or a project declaration; `prepareRename` gives the name's range. Edits cover every reference in every program's index, in open and unopened files. It is refused, with a message, when:
  - the declaration is a library's or Rig's own: `'print' is Basic's; only the project's own names can be renamed`;
  - the new name would clash in any scope it is visible in: `'count' is already declared in this scope`;
  - the name is written, as a whole word, in an `#if` branch not taken or a file only such a branch loads (settled by the maintainer), since what it means there isn't known: `'count' is also written at linux.rig:12, in an #if branch not checked here`;
  - a reference reaches the declaration through a generic's body with a meaning that depends on the instance: `'x' is used through T in generic 'length' at vec.rig:8; rename it by hand`;
  - a program's index is older than the edits made since (a check is running): the rename waits for the checks, up to the time limit.
- **Inlay hints:** `: TYPE` after the name of each `x := value` declaration in the requested range, off by default in VS Code (`rig.inlayHints`), on when a client asks.

### 6. VS Code

The extension moves onto the server through `vscode-languageclient`:

- **Added:** `package.json` gains `dependencies` (`vscode-languageclient`) and `devDependencies` (`esbuild`), a `package-lock.json` is committed, and `npm ci` then a bundle step (`esbuild extension.js --bundle --platform=node --external:vscode`) write `out/extension.js`, which the `.vsix` and the install scripts ship instead of the separate files. `install.bat`/`install.sh` and the release workflow run that step; the release's Windows job needs Node.
- **Replaced:** the live check (`extension.js`'s check loop, `program.js`'s search, `diagnostics.js`'s parsing and column conversion) becomes the client: start `rig lsp` from `rig.compilerPath`, pass the settings and Workspace Trust, restart it when the compiler path changes.
- **Settings:** `rig.check` (`onType`, `onSave`, `off`) and `rig.checkTimeout` and `rig.main` keep their meaning, passed to the server; `rig.inlayHints` is new.
- **Kept as they are:** tasks and problem matchers, build/run/debug commands, the debugger, the Libraries view, the grammars and snippets.
- The version becomes 0.18.0.

### 7. Other editors

A page on the docs site, `site/editors.md`, says how to use `rig lsp` from Neovim (`vim.lsp.config`), Helix (`languages.toml`), Zed and Sublime (LSP package), with the file type, the command and the settings the server reads from `initializationOptions`; Neovim is the one the milestone's tests cover by hand.

## Testing

- **Unit tests** (`tests/unit`): the JSON reader and writer; position mapping through edits; UTF-8/UTF-16 conversion; body recovery's statement boundaries; each link section 2 adds (a written type's declaration, a member's field, a generic body's names).
- **Index tests** (`tests/lsp/index/`): a program and the expected index, as JSON, compared after sorting, for each kind of declaration and reference, on both systems.
- **Protocol tests** (`tests/lsp/session/`): a script of client messages (initialize, open, change, hover at a position, ...) and the server's expected replies, run against `rig lsp` by `run-tests`, covering every feature, cancellation, a hanging `#run` killed at a short time limit, a crashing child, an untrusted workspace, and both encodings.
- **Error tests** (`tests/errors`): the new recovery, one case per kind of broken statement.
- **VS Code** (`editors/vscode/test`): the client starts the server and receives diagnostics, as `test/check.js` checks today's live check.
- **By hand, before the milestone closes:** rig-json in VS Code and in Neovim, on Windows and Linux, each feature.
- **Budget:** from the end of a pause to published diagnostics, under 100 ms for rig-json's tests (about 11,000 lines) on the maintainer's machine; hover and definition under 10 ms from the index.

## Issues, in order

1. #308 **Recovery inside a procedure's body** (section 1).
2. #309 **What an editor asks of the front end**: ends, written types, members, generic bodies, scopes, comments, modules (section 2).
3. #310 **`rig lsp-check` and the index** (section 3), with `run_compile_time_code` and overlays.
4. #311 **`rig lsp`: the server, documents, programs and diagnostics** (section 4).
5. #312 **VS Code on `rig lsp`** (section 6): `vscode-languageclient`, the bundle, the live check replaced. Lands right after 4, so the extension never has two ways of checking.
6. #313 **Navigation**: hover, definition, type definition, references, highlights, document and workspace symbols (section 5).
7. #314 **Completion, signature help and inlay hints** (section 5).
8. #315 **Rename** (section 5).
9. #316 **Other editors** (section 7).

Milestone 7's other issues (#260 debug info as C++ namespaces, #174 benchmarks, #133 the debugger's locals from their declaration) stay in the milestone, after these.

## Settled after a builder's read

A builder read the design cold; the maintainer settled three questions, and the rest were settled as below.

- **By the maintainer:** references and rename cover every program a file belongs to (section 4); rename refuses when the name is written in code not checked here (section 5); recovery reports real errors and no knock-on errors (section 1).
- **Test programs** are found as roots: a file no project file loads, with `#test` procedures or loading files that have them, is a `test` program, so rig-json's `tests/parse.rig` is checked as part of `tests/main.rig`, not alone (section 4). Today's extension checks it alone, with false errors.
- **Generic bodies:** a name whose meaning depends on the instance links, for hover and definition, to its meaning in the first instance; for references it is listed, marked; rename refuses through it (sections 3, 5).

## Left to the builder

- The child's index format's exact field names, and whether it is written all at once or streamed.
- How the end positions are stored (a field on `Ast`, or a side table).
- The statement-recovery heuristics' exact rules, judged by the error tests.
- How the scan for roots is cached and invalidated.
- Log verbosity and the server's own settings beyond those named here.
