// extension.js: the part of Rig's VS Code extension that runs code.
//
// The rest of this folder is data VS Code reads by itself: the grammars
// (Rig's, rig.lock's and options files'), the two language configurations,
// the snippets, and in package.json the view's declaration and the problem
// matcher `$rig`. This file adds what needs code:
//
// - a task provider for the task type `rig`, with two tasks: "build current
//   file" runs `rig build FILE`; "run current file" does the same and then,
//   if the build worked, starts the program. Their output goes through the
//   problem matcher `$rig`, which puts the compiler's diagnostics in the
//   Problems panel; a task of tasks.json may also be "test", which runs
//   `rig test FILE`;
// - the commands "Rig: Build Current File" and "Rig: Run Current File"
//   (rig.buildFile, rig.runFile), which start those same tasks, so a build
//   shows its output and errors in one place however it was started;
// - the live check: `rig check FILE --stdin` on an open .rig file as you
//   type, or for a file a program loads, `rig check MAIN --stdin-for FILE`
//   with the program's main file (the setting rig.main, else one found in
//   the workspace folder), its errors shown as squiggles and in the
//   Problems panel without building (the setting rig.check), and a check
//   that runs too long stopped (rig.checkTimeout). While the live check is
//   on, the tasks use the problem matcher `$rig-runtime` instead, which
//   takes only a program's runtime errors, so a build doesn't list the
//   compile errors twice;
// - debugging: the debug type `rig`, which builds the file with the build
//   task and then debugs the program with Microsoft's C/C++ extension
//   (Visual Studio's debugger on Windows, gdb on Linux), and the command
//   "Rig: Debug Current File" (rig.debugFile), which starts it;
// - the Explorer's view "Rig Libraries", in a workspace with a rig.lock or
//   a .rig file: the libraries the project's rig.lock names, those brought
//   in `via` another under each that needs them, and those whose files
//   aren't in the cache marked, read again whenever the lock changes; and
//   its commands "Rig: Add Library", "Rig: Remove Library" and "Rig: Fetch
//   Libraries" (rig.addLibrary, rig.removeLibrary, rig.fetchLibraries),
//   which run rig get, rig remove and rig fetch in the project's directory.
//
// It's CommonJS and requires only VS Code's API, Node's built-in modules and
// four files beside it that need no VS Code: debug.js (the C/C++ extension's
// launch configuration for a program), diagnostics.js (reading rig's
// output), libraries.js (reading rig.lock, the project and the cache for the
// Libraries view, and its actions' command lines and checks of what's
// typed) and program.js (finding the program a loaded file belongs to).
// bundle.js bundles it with them into out/extension.js, the file VS Code
// loads.

'use strict';

const vscode = require('vscode');
const child_process = require('child_process');
const path = require('path');
const fs = require('fs');
const os = require('os');
const {
    programPath,
    debugBuildDirectory,
    makeDebugBuildDirectory,
    debugConfiguration,
    launchConfiguration,
} = require('./debug');
const { samePath, parseDiagnostics, otherFilesError, characterOfByteColumn } = require('./diagnostics');
const { declaresMain, pathOrder, searchable, doesntLoad, notTaken, tooOld } = require('./program');
const {
    readLock,
    isInside,
    isFile,
    shownProjects,
    cacheDirectory,
    libraryTree,
    getArgs,
    removeArgs,
    fetchArgs,
    validateTarget,
    validateName,
    rigError,
} = require('./libraries');

const windows = process.platform === 'win32';

// The user's uid, which names their directory of debug builds on Linux
// (debugBuildDirectory); -1 on Windows, which has none.
function uid() {
    return typeof process.getuid === 'function' ? process.getuid() : -1;
}

// The task names VS Code lists ("rig: build current file").
const TASK_NAMES = { build: 'build current file', run: 'run current file' };

// --- Finding the files ------------------------------------------------------

// isInside(file, dir) and isFile(file) are libraries.js's.

// Whether `file` exists and is a file that can be run.
function isProgram(file) {
    try {
        if (!fs.statSync(file).isFile()) return false;
        fs.accessSync(file, fs.constants.X_OK);  // on Windows, only existence
        return true;
    } catch {
        return false;
    }
}

// `file`'s text, or undefined when it can't be read: it isn't there, say.
function fileText(file) {
    try {
        return fs.readFileSync(file, 'utf8');
    } catch {
        return undefined;
    }
}

// When `file` was last modified, in ms, or undefined when it can't be told.
function modifiedTime(file) {
    try {
        return fs.statSync(file).mtimeMs;
    } catch {
        return undefined;
    }
}

// The compiler named by a bare name ("rig"), as a shell finds it: the first
// directory on the PATH that has it. On Windows only NAME.exe counts, since
// Node can't start a .bat or .cmd without a shell.
function searchPath(name) {
    const file = windows && !name.toLowerCase().endsWith('.exe') ? `${name}.exe` : name;
    for (const dir of (process.env.PATH || '').split(path.delimiter)) {
        if (dir && isProgram(path.join(dir, file))) return path.join(dir, file);
    }
    return null;
}

// A path setting's value (rig.compilerPath, rig.main) with what it may
// stand for spelled out: ${workspaceFolder} as `folder`'s path, and a ~
// alone or before a slash, of either kind, as the home directory (a ~
// path comes back joined to it, and so normalised). Nothing else is done
// to it: what a relative path is from, a setting that uses
// ${workspaceFolder} outside a folder (`folder` is used only when it does)
// and whether the file is there are each caller's to judge, so the two
// settings expand alike and judge as they need.
function expandPath(setting, folder) {
    // A function as the replacement, so a $ in the folder's path is taken
    // as it is, not as one of replace's patterns.
    const wanted = setting.replace(/\$\{workspaceFolder\}/g, () => folder.uri.fsPath);
    if (wanted === '~' || wanted.startsWith('~/') || wanted.startsWith('~\\')) {
        return path.join(os.homedir(), wanted.slice(1));
    }
    return wanted;
}

// Where the compiler is, for a build of `file` in workspace folder `folder`
// (undefined outside one): { compiler } or { error } saying what was tried.
//
// 1. The setting rig.compilerPath, when set. It wins: a path that isn't
//    there is an error, rather than quietly building with another rig. A
//    leading ~ is the home directory, ${workspaceFolder} the folder, and a
//    relative path is taken from the folder; a bare name (no slash) is
//    looked for on the PATH. On Windows a path may leave off the .exe, as
//    a shell lets you.
// 2. bin/rig.exe (Windows) or bin/rig in a workspace folder, the file's
//    first: where this repository's build.bat and build.sh put it.
// 3. rig on the PATH.
function findCompiler(file, folder) {
    const setting = vscode.workspace
        .getConfiguration('rig', vscode.Uri.file(file))
        .get('compilerPath', '')
        .trim();
    if (setting) {
        // Outside a workspace folder, ${workspaceFolder} and a relative
        // path have no folder to start from. Replacing the variable with
        // nothing would turn '${workspaceFolder}/bin/rig' into '/bin/rig',
        // a real path on Linux and another rig: an error instead.
        const usesFolder = /\$\{workspaceFolder\}/.test(setting);
        if (usesFolder && !folder) {
            return {
                error: `The setting rig.compilerPath is "${setting}", which uses \${workspaceFolder}, but ${file} isn't in a workspace folder.`,
            };
        }
        let wanted = expandPath(setting, folder);
        if (!/[\\/]/.test(wanted)) {
            const found = searchPath(wanted);
            if (found) return { compiler: found };
            return { error: `The setting rig.compilerPath is "${setting}", which isn't on the PATH.` };
        }
        if (!path.isAbsolute(wanted)) {
            if (!folder) {
                return {
                    error: `The setting rig.compilerPath is "${setting}", a path relative to the workspace folder, but ${file} isn't in a workspace folder.`,
                };
            }
            wanted = path.join(folder.uri.fsPath, wanted);
        }
        // One kind of slash ('${workspaceFolder}/bin/rig' on Windows mixes
        // them), as the terminal shows the command.
        wanted = path.normalize(wanted);
        // Windows runs NAME.exe for NAME; so does this, for a path with no
        // extension (C:\tools\rig, bin/rig), as searchPath does for a name.
        if (windows && path.extname(wanted) === '' && isProgram(`${wanted}.exe`)) wanted = `${wanted}.exe`;
        if (isProgram(wanted)) return { compiler: wanted };
        return { error: `The setting rig.compilerPath is "${setting}", but ${wanted} isn't a program.` };
    }

    const tried = [];
    const folders = (vscode.workspace.workspaceFolders || []).slice();
    if (folder) folders.sort((a, b) => (a === folder ? -1 : b === folder ? 1 : 0));
    for (const f of folders) {
        const candidate = path.join(f.uri.fsPath, 'bin', windows ? 'rig.exe' : 'rig');
        if (isProgram(candidate)) return { compiler: candidate };
        tried.push(candidate);
    }
    const found = searchPath('rig');
    if (found) return { compiler: found };
    tried.push(windows ? 'rig.exe on the PATH' : 'rig on the PATH');
    return {
        error:
            `Can't find the Rig compiler. Tried: ${tried.join(', ')}. ` +
            'Set rig.compilerPath to the path of rig' + (windows ? '.exe' : '') + '.',
    };
}

// The .rig file of an editor's document, as { file }, or { error } saying
// why there's none to build. rig reads files on disk, so a document that
// isn't one can't be built: an untitled one (Ctrl+N) must be saved first,
// and says so with `untitled`, for the commands to offer Save As.
function documentFile(document) {
    if (!document || document.languageId !== 'rig') return { error: 'open a .rig file to build it.' };
    if (document.uri.scheme === 'file') return { file: document.uri.fsPath };
    if (document.isUntitled || document.uri.scheme === 'untitled') {
        return { error: 'save the file first: rig builds files on disk.', untitled: true };
    }
    return { error: `${document.uri.toString()} isn't a file on disk, and rig builds files on disk.` };
}

function activeDocument() {
    const editor = vscode.window.activeTextEditor;
    return editor ? editor.document : undefined;
}

// The .rig file a task works on, as { file } or { error }: the definition's
// `file` when given (VS Code has already replaced variables like ${file}),
// else the active editor's file. A relative `file` is from the task's
// workspace folder; a task with none (one in a .code-workspace file, or with
// no folder open) has nothing to take it from, and needs a full path.
// `what` names the definition in that message: a task, or the debugger's
// launch configuration, whose file is taken the same way.
function taskFile(definition, folder, what = 'task') {
    if (definition.file) {
        if (path.isAbsolute(definition.file)) return { file: path.resolve(definition.file) };
        if (folder) return { file: path.resolve(folder.uri.fsPath, definition.file) };
        return {
            error:
                `the ${what}'s file "${definition.file}" is relative, but the ${what} isn't in a workspace folder ` +
                `to take it from: give the full path, or \${workspaceFolder:NAME}/${definition.file}.`,
        };
    }
    return documentFile(activeDocument());
}

// The workspace folder a build of `file` belongs to: the file's own, else
// `scope`, the task's (a file from outside the workspace), else none.
function buildFolder(file, scope) {
    return vscode.workspace.getWorkspaceFolder(vscode.Uri.file(file)) || (scope && scope.uri ? scope : undefined);
}

// Where rig runs to build a file, given buildFolder's answer: the workspace
// folder, or the file's directory when there's none. rig writes the program
// and .build/ there.
function buildDirectory(file, folder) {
    return folder ? folder.uri.fsPath : path.dirname(file);
}

// Shows `message` with a button that opens the setting `setting`.
function settingError(message, setting) {
    vscode.window.showErrorMessage(message, 'Open Settings').then((choice) => {
        if (choice) vscode.commands.executeCommand('workbench.action.openSettings', setting);
    });
}

// Shows an error with a button that opens the setting rig.compilerPath.
function compilerError(message) {
    settingError(message, 'rig.compilerPath');
}

// --- Starting processes -----------------------------------------------------

// Starts `program` with `args` in `cwd`, its stdin, stdout and stderr pipes:
// the ChildProcess, or the Error if Node refused to start it at once.
//
// Node reports a program that can't be started in one of two ways. Most
// failures (no such file, no permission) come later, as the child's 'error'
// event. Others make spawn throw right away: on Windows, a .bat or .cmd file
// (EINVAL: it needs a shell, which these processes don't get) or a file
// that isn't a program at all (EFTYPE). findCompiler can't tell those apart
// on Windows, where it only asks whether the file exists, so rig.compilerPath
// may name one. Returning the error, rather than letting it be thrown, has
// each caller handle both ways in one place.
//
// With `group`, except on Windows, the process leads a process group of its
// own, which endProcess ends whole: anything it started ends with it.
function startProcess(program, args, cwd, group = false) {
    try {
        return child_process.spawn(program, args, { cwd, windowsHide: true, detached: group && process.platform !== 'win32' });
    } catch (e) {
        return e instanceof Error ? e : new Error(String(e));
    }
}

// Ends `child`, started by startProcess with `group`, with its process
// group. rig.compilerPath may name a script that starts rig without exec:
// ending the script alone would leave rig running, perhaps a #run that
// never ends. When there's no group to end (on Windows, or the child never
// started, or it has ended with all it started), the child itself is
// ended, which then does nothing if it isn't running.
function endProcess(child) {
    if (process.platform !== 'win32' && child.pid) {
        try {
            process.kill(-child.pid, 'SIGTERM');
            return;
        } catch {
            // no such group: fall through
        }
    }
    child.kill();
}

// What to say when the compiler, `program`, couldn't be started, Node's
// error `e` (whose message is often as short as "spawn EINVAL"). For a .bat
// or .cmd file on Windows, also what to do about it.
function compilerFailure(program, e) {
    let text = `couldn't run ${program}: ${e.message}`;
    if (windows && /^\.(bat|cmd)$/i.test(path.extname(program))) {
        text += '. A .bat or .cmd file needs a shell; set rig.compilerPath to rig.exe itself.';
    }
    return text;
}

// --- The terminal a task runs in --------------------------------------------

// Text for the terminal: it needs \r\n, where programs on Linux write \n.
function forTerminal(text) {
    return text.replace(/\r?\n/g, '\r\n');
}

// The escape sequences a terminal sends for keys that aren't text, which
// a line of input has no use for: the arrows, Home, F1 and the like
// (ESC [ ... a final byte, or ESC O and a letter), Alt+key (ESC and the
// key), and the markers around a pasted text (ESC [200~ and ESC [201~). A
// lone ESC at the end goes too.
const ESCAPES = /\x1b(?:\[[0-?]*[ -\/]*[@-~]|O[\s\S]|[\s\S])?/g;

// Why the commands, tasks and debugging don't run in Restricted Mode.
const UNTRUSTED =
    'building, running and debugging need a trusted workspace: they run rig and the program it builds. ' +
    'The grammar and snippets still work.';

// A task's work and the terminal VS Code shows it in. This is a
// Pseudoterminal: VS Code asks it for text to show (onDidWrite), tells it
// what the user types (handleInput), and learns from onDidClose when the
// task has finished and with what status. The problem matcher reads the
// text it writes.
//
// Tasks run this way (vscode.CustomExecution) rather than through a shell,
// because the extension starts the processes itself: the user's shell
// doesn't matter (Windows PowerShell 5.1 has no `&&` to chain the build and
// the run), and file names need no quoting.
class RigTerminal {
    // `directory`: where rig runs for a build to debug (debugBuildDirectory),
    // or undefined for the workspace folder (buildDirectory).
    constructor(definition, scope, directory) {
        this.definition = definition;
        this.directory = directory;
        // The workspace folder the task belongs to, or undefined.
        this.scope = scope && scope.uri ? scope : undefined;
        this.writeEmitter = new vscode.EventEmitter();
        this.closeEmitter = new vscode.EventEmitter();
        this.onDidWrite = this.writeEmitter.event;
        this.onDidClose = this.closeEmitter.event;
        this.child = null;   // the process running now, if any
        this.grouped = false; // whether it leads a process group (startProcess), rig's do
        this.closed = false; // the user closed the terminal
        this.line = '';      // what's typed for the program, before Enter
    }

    write(text) {
        if (!this.closed) this.writeEmitter.fire(forTerminal(text));
    }

    // A line of the extension's own, in grey: what runs, how it ended.
    note(text) {
        this.write(`\x1b[90m${text}\x1b[0m\n`);
    }

    fail(text) {
        this.write(`\x1b[31m${text}\x1b[0m\n`);
        this.finish(1);
    }

    finish(status) {
        if (!this.closed) this.closeEmitter.fire(status);
    }

    // VS Code calls open once the terminal shows; the work starts then, so
    // nothing written is lost.
    open() {
        this.run().catch((e) => this.fail(`rig: ${e && e.message ? e.message : e}`));
    }

    close() {
        this.closed = true;
        this.stop();
    }

    // Ends the running process: rig with its process group (endProcess),
    // so the program rig test runs, or a rig that rig.compilerPath's script
    // started, ends with it, and doesn't hold the output open, the task
    // running on, a hung test's forever (on Windows rig ends the program it
    // runs itself when it's ended); a program the run task started, alone.
    stop() {
        if (!this.child) return;
        if (this.grouped) endProcess(this.child);
        else this.child.kill();
    }

    async run() {
        const command = this.definition.command;
        if (command !== 'build' && command !== 'run' && command !== 'test') {
            return this.fail(`A rig task's command is 'build', 'run' or 'test', not '${command}'.`);
        }
        // VS Code runs no task in Restricted Mode; this is in case it ever
        // does, since a build runs rig and a run runs the program.
        if (!vscode.workspace.isTrusted) return this.fail(`Rig: ${UNTRUSTED}`);
        const target = taskFile(this.definition, this.scope);
        if (target.error) {
            vscode.window.showErrorMessage(`Rig: ${target.error}`);
            return this.fail(`Rig: ${target.error}`);
        }
        const file = target.file;
        const folder = buildFolder(file, this.scope);

        // Build what's on screen, not what was last saved.
        const document = vscode.workspace.textDocuments.find((d) => d.uri.scheme === 'file' && samePath(d.uri.fsPath, file));
        if (document && document.isDirty && !(await document.save())) {
            return this.fail(`Couldn't save ${file}.`);
        }

        const found = findCompiler(file, folder);
        if (found.error) {
            compilerError(`Rig: ${found.error}`);
            return this.fail(found.error);
        }

        // rig runs in the workspace folder (the file's directory when there's
        // none), where it writes the program and .build/ with the object file;
        // or, for a build to debug, in the directory the debug provider gave
        // the task (debugBuildDirectory), made if need be, and on Linux only
        // if it's safe (makeDebugBuildDirectory). Its diagnostics name the
        // file as it was given. The problem matcher takes a relative name from
        // the task's workspace folder (${workspaceFolder}), and an absolute
        // one as it is, so rig gets a relative name only when the task's
        // folder is the one rig runs in and the file is inside it: usually so,
        // and the shorter output. A build to debug gets the file's absolute
        // path as VS Code names it, which the debug information then names it
        // by, so a breakpoint VS Code sets in the file finds it; on Linux a
        // directory rig works out from a relative one could be named another
        // way (by its real path, for a folder opened through a symlink).
        const cwd = this.directory || buildDirectory(file, folder);
        if (this.directory) {
            try {
                makeDebugBuildDirectory(process.platform, cwd, uid());
            } catch (e) {
                return this.fail(`Couldn't make the directory ${cwd}: ${e && e.message ? e.message : e}`);
            }
        }
        const relative = this.scope && samePath(this.scope.uri.fsPath, cwd) && isInside(file, cwd);
        const argument = relative ? path.relative(cwd, file) : file;

        // rig test builds the file's tests (or a module folder's) and runs
        // them, in cwd; its failures name a file and a line as a build's do.
        if (command === 'test') {
            this.note(`> ${found.compiler} test ${argument}`);
            return this.finish(await this.spawn(found.compiler, ['test', argument], cwd, true));
        }

        this.note(`> ${found.compiler} build ${argument}`);
        const built = await this.spawn(found.compiler, ['build', argument], cwd, true);
        if (built !== 0 || command === 'build') return this.finish(built);

        const program = programPath(process.platform, file, cwd);
        this.note(`> ${program}`);
        const status = await this.spawn(program, [], cwd);
        this.note(`${path.basename(program)} exited with status ${status}`);
        this.finish(status);
    }

    // Starts a process and copies what it writes, stdout and stderr, to the
    // terminal. Resolves with its exit status, or 1 if it couldn't start or
    // was killed by a signal (Linux), after saying so. With `group`, rig's,
    // it leads a process group of its own (startProcess), which stop() ends.
    spawn(program, args, cwd, group = false) {
        return new Promise((resolve) => {
            let done = false;
            const end = (status) => {
                if (done) return;
                done = true;
                this.child = null;
                resolve(status);
            };
            if (this.closed) return end(1);
            // It couldn't start: Node says so by throwing (startProcess
            // returns the error) or with the 'error' event.
            const couldntRun = (e) => {
                this.write(`\x1b[31mCouldn't run ${program}: ${e.message}\x1b[0m\n`);
                end(1);
            };
            const child = startProcess(program, args, cwd, group);
            if (child instanceof Error) return couldntRun(child);
            this.child = child;
            this.grouped = group;
            this.line = '';
            child.stdout.setEncoding('utf8'); // whole UTF-8 characters, even split across reads
            child.stderr.setEncoding('utf8');
            child.stdout.on('data', (text) => this.write(text));
            child.stderr.on('data', (text) => this.write(text));
            child.stdin.on('error', () => {}); // the program exited before reading what was typed
            child.on('error', couldntRun);
            child.on('close', (code, signal) => {
                if (signal) this.write(`\x1b[31m${path.basename(program)} was killed by ${signal}\x1b[0m\n`);
                end(code === null ? 1 : code);
            });
        });
    }

    // What the user types in the terminal goes to the running program's
    // standard input a line at a time, as a terminal would send it: echoed,
    // with Backspace, Enter sending the line, Tab kept, Ctrl+D ending the
    // input and Ctrl+C stopping the program. Escape sequences (ESCAPES) are
    // dropped wherever they are, and other control characters too.
    handleInput(data) {
        const child = this.child;
        if (!child) return;
        for (const ch of data.replace(ESCAPES, '')) {
            if (ch === '\r') {
                this.write('\n');
                child.stdin.write(`${this.line}\n`);
                this.line = '';
            } else if (ch === '\x7f' || ch === '\b') {
                if (this.line) {
                    this.line = this.line.slice(0, -1);
                    this.write('\b \b');
                }
            } else if (ch === '\x04') {
                if (this.line) child.stdin.write(this.line);
                this.line = '';
                child.stdin.end();
            } else if (ch === '\x03') {
                this.write('^C\n');
                this.stop();
            } else if (ch >= ' ' || ch === '\t') {
                this.line += ch;
                this.write(ch);
            }
        }
    }
}

// --- Tasks and commands -----------------------------------------------------

// A task of type rig: `definition` is { type: 'rig', command: 'build' or
// 'run' or 'test', file? }. Its terminal is made when it runs, from the definition
// with VS Code's variables replaced. `directory` is where rig runs for a
// build to debug (debugBuildDirectory), which only the debug provider
// gives: it's the task's execution's, not part of the definition, which
// tasks.json can set, so a task there can't build somewhere else.
//
// Its problem matcher: `$rig`, every diagnostic, when the live check is off
// (the build is the only place the compile errors come from); otherwise
// `$rig-runtime`, a program's runtime errors alone, since the live check
// already shows the compile errors and the Problems panel would list each
// one twice. The setting is the task's workspace folder's. A test task's is
// `$rig` whatever the setting: a failed check of a test is printed as a
// compile error is, `PATH:LINE:COL: error: MESSAGE`, which no live check
// shows, and `$rig-runtime` would miss it.
function makeTask(definition, scope, name, directory) {
    const execution = new vscode.CustomExecution(async (resolved) => new RigTerminal(resolved, scope, directory));
    const matcher = definition.command === 'test' || checkSetting(scope && scope.uri) === 'off' ? '$rig' : '$rig-runtime';
    const task = new vscode.Task(definition, scope, name, 'rig', execution, matcher);
    if (definition.command === 'build') task.group = vscode.TaskGroup.Build;
    // Each run starts on a clean terminal, so the output is this run's.
    task.presentationOptions = { reveal: vscode.TaskRevealKind.Always, clear: true };
    return task;
}

// The workspace folder tasks belong to: the active file's, else the first
// one, else the workspace as a whole (no folder open).
function defaultScope(file) {
    const folder = file && vscode.workspace.getWorkspaceFolder(vscode.Uri.file(file));
    if (folder) return folder;
    const folders = vscode.workspace.workspaceFolders;
    return folders && folders.length ? folders[0] : vscode.TaskScope.Workspace;
}

// The active editor's .rig file, or undefined.
function activeRigFile() {
    return documentFile(activeDocument()).file;
}

// The task provider: VS Code asks it for the tasks to list (Terminal > Run
// Task..., Ctrl+Shift+B for build tasks), and to complete a task tasks.json
// declares with "type": "rig" (resolveTask), which needs this execution.
const taskProvider = {
    provideTasks() {
        const scope = defaultScope(activeRigFile());
        return [
            makeTask({ type: 'rig', command: 'build' }, scope, TASK_NAMES.build),
            makeTask({ type: 'rig', command: 'run' }, scope, TASK_NAMES.run),
        ];
    },
    resolveTask(task) {
        if (task.definition.type !== 'rig') return undefined;
        // The same definition object: VS Code matches the two by it.
        return makeTask(task.definition, task.scope, task.name);
    },
};

// rig.buildFile and rig.runFile: run the task for the file. From the editor
// title's button VS Code passes the file's uri; from the command palette,
// nothing, and the task takes the active editor's file.
//
// In Restricted Mode (a folder not trusted) they only say why they don't
// run. An untitled file gets a Save As button; once saved, the command goes
// on with the new file.
async function runFile(command, uri) {
    if (!vscode.workspace.isTrusted) {
        const choice = await vscode.window.showErrorMessage(`Rig: ${UNTRUSTED}`, 'Manage Workspace Trust');
        if (choice) vscode.commands.executeCommand('workbench.trust.manage');
        return;
    }
    let target = uri && uri.scheme === 'file' ? { file: uri.fsPath } : documentFile(activeDocument());
    if (target.untitled) {
        const choice = await vscode.window.showErrorMessage(`Rig: ${target.error}`, 'Save As...');
        if (!choice) return;
        await vscode.commands.executeCommand('workbench.action.files.saveAs');
        // Saved: the editor now shows the file. Cancelled: still untitled,
        // and the message has been seen once already.
        target = documentFile(activeDocument());
        if (target.error) return;
    } else if (target.error) {
        vscode.window.showErrorMessage(`Rig: ${target.error}`);
        return;
    }
    const file = target.file;
    const definition = { type: 'rig', command };
    if (uri && uri.scheme === 'file') definition.file = uri.fsPath;
    return vscode.tasks.executeTask(makeTask(definition, defaultScope(file), TASK_NAMES[command]));
}

// --- Debugging ----------------------------------------------------------------
//
// A program rig builds carries debug information a C debugger reads (a PDB on
// Windows, DWARF on Linux), so debugging it needs no debugger of Rig's own:
// Microsoft's C/C++ extension has one for each platform, and debug.js makes
// its launch configuration. What's left is the debug type `rig`, declared
// in package.json: a launch configuration of that type ({ "type": "rig" } in
// launch.json, or the one F5 makes up in a folder with none) comes to
// debugProvider below before anything starts. The provider builds the file,
// then returns the C/C++ extension's configuration for the program in its
// place. VS Code sees the type has changed, asks that type's providers in
// turn, and launches it with the C/C++ extension's debugger; had the
// provider returned undefined, nothing would start.

// The name of the configuration that debugs the active file: the one
// package.json gives launch.json, and the one rig.debugFile starts.
const DEBUG_CURRENT = 'Debug the current .rig file';

// The extension whose debuggers debug a Rig program.
const CPPTOOLS = 'ms-vscode.cpptools';

// A launch configuration's `file`, its variables replaced, as { file } or
// { error }.
//
// VS Code replaces the ${...} variables of a launch configuration only after
// the providers have resolved it, and this provider needs the file before:
// it builds it. So it replaces the ones a file is named with itself: ${file}
// (the active editor's file), ${workspaceFolder} (the folder whose
// launch.json this is) and ${workspaceFolder:NAME}. Any other is refused
// rather than handed to rig as it is.
function expandFile(given, folder) {
    let error = null;
    const file = given.replace(/\$\{([^}]*)\}/g, (variable, name) => {
        if (error) return variable;
        const named = /^workspaceFolder:(.*)$/.exec(name);
        if (name === 'file') {
            const document = activeDocument();
            if (document && document.uri.scheme === 'file') return document.uri.fsPath;
            error = `uses ${variable}, but the active editor has no file on disk.`;
        } else if (name === 'workspaceFolder') {
            if (folder) return folder.uri.fsPath;
            error = `uses ${variable}, but the configuration isn't in a workspace folder.`;
        } else if (named) {
            const found = (vscode.workspace.workspaceFolders || []).find((f) => f.name === named[1]);
            if (found) return found.uri.fsPath;
            error = `uses ${variable}, but no workspace folder is named "${named[1]}".`;
        } else {
            error =
                `uses ${variable}, which the Rig debugger can't replace: it builds the file before VS Code ` +
                'replaces variables. Use ${file}, ${workspaceFolder}, ${workspaceFolder:NAME} or a path.';
        }
        return variable;
    });
    return error ? { error: `the launch configuration's file "${given}" ${error}` } : { file };
}

// Runs the build task for `file` (the task "Rig: Build Current File" runs,
// its output in a terminal and its errors in the Problems panel), with rig
// run in `directory`, where it writes the program, and resolves with its
// exit status: 0 when it built, undefined if the task was stopped.
//
// VS Code says a task's process has ended with onDidEndTaskProcess, with
// its exit status, and then that the task has ended with onDidEndTask;
// both are events for every task, so the build's are told apart by the
// TaskExecution executeTask returns. A task can end with no process end
// (stopped before its process ended, say), so the task's end alone
// resolves too, with no status: whatever happened, the launch doesn't wait
// for good. The listeners are in place before the task starts, so its end
// can't be missed; events that come before executeTask has said which
// execution is the build's are kept until it has.
function build(file, scope, directory) {
    return new Promise((resolve, reject) => {
        let execution;    // the build's, once executeTask resolves
        let early = [];   // events that came before then, in order: { ended, status }
        let finished = false;
        const subscriptions = [];
        const finish = (settle, value) => {
            if (finished) return;
            finished = true;
            for (const subscription of subscriptions) subscription.dispose();
            settle(value);
        };
        // `ended`: the task's end (true) or its process's (false).
        const heard = (event, ended) => {
            if (execution === undefined) early.push({ event, ended });
            else if (event.execution === execution) finish(resolve, ended ? undefined : event.exitCode);
        };
        subscriptions.push(vscode.tasks.onDidEndTaskProcess((event) => heard(event, false)));
        subscriptions.push(vscode.tasks.onDidEndTask((event) => heard(event, true)));
        const task = makeTask({ type: 'rig', command: 'build', file }, scope, TASK_NAMES.build, directory);
        vscode.tasks.executeTask(task).then(
            (started) => {
                if (!started) {
                    finish(reject, new Error('VS Code started no task'));
                    return;
                }
                execution = started;
                const before = early;
                early = [];
                for (const { event, ended } of before) heard(event, ended);
            },
            (e) => finish(reject, e),
        );
    });
}

// Shows `message` with one button, which runs `command` (with `arg`). The
// provider doesn't wait for the answer: a message left unanswered would
// hold the launch up for good.
function errorWithAction(message, button, command, arg) {
    vscode.window.showErrorMessage(message, button).then((choice) => {
        if (choice) vscode.commands.executeCommand(command, arg);
    });
}

// The provider of the debug type `rig`. VS Code calls
// resolveDebugConfiguration with the configuration to launch (from
// launch.json, `{}` for F5 without one, or rig.debugFile's) and the
// workspace folder it belongs to, if any. It returns the configuration to
// launch instead, or undefined to launch nothing, after saying why.
//
// The configuration's own attributes are `file` (by default the active
// editor's) and `args`, the program's command line; the others are kept
// (launchConfiguration).
const debugProvider = {
    async resolveDebugConfiguration(folder, config) {
        // Debugging runs rig and the program; VS Code has no debugging in
        // Restricted Mode either.
        if (!vscode.workspace.isTrusted) {
            errorWithAction(`Rig: ${UNTRUSTED}`, 'Manage Workspace Trust', 'workbench.trust.manage');
            return undefined;
        }
        let target;
        if (config.file) {
            target = expandFile(String(config.file), folder);
            // A relative path is from the configuration's folder, as a task's is.
            if (!target.error) target = taskFile({ file: target.file }, folder, 'launch configuration');
        } else {
            target = documentFile(activeDocument());
        }
        if (target.untitled) {
            // Once it's saved, F5 again debugs it.
            errorWithAction(`Rig: ${target.error}`, 'Save As...', 'workbench.action.files.saveAs');
            return undefined;
        }
        if (target.error) {
            vscode.window.showErrorMessage(`Rig: ${target.error}`);
            return undefined;
        }
        const file = target.file;

        // The build would say there's no compiler too; said here, the
        // launch stops before it, with the button to the setting.
        const scope = folder || defaultScope(file);
        const buildIn = buildFolder(file, scope);
        const found = findCompiler(file, buildIn);
        if (found.error) {
            compilerError(`Rig: ${found.error}`);
            return undefined;
        }
        // Without it, the configuration returned would name a debug type
        // VS Code doesn't know. In a WSL window it must be installed in WSL,
        // where this extension and the program run.
        if (!vscode.extensions.getExtension(CPPTOOLS)) {
            errorWithAction(
                `Rig: debugging needs Microsoft's C/C++ extension (${CPPTOOLS}), installed where this extension runs ` +
                    '(in a WSL window, in WSL): its debuggers read the debug information rig writes.',
                'Install C/C++ Extension',
                'workbench.extensions.installExtension',
                CPPTOOLS,
            );
            return undefined;
        }

        // The program is built outside the workspace, in a directory of
        // its own (debugBuildDirectory), and runs in the workspace folder
        // as the run task's does.
        const cwd = buildDirectory(file, buildIn);
        const built = debugBuildDirectory(process.platform, cwd, os.tmpdir(), uid());
        let status;
        try {
            status = await build(file, scope, built);
        } catch (e) {
            vscode.window.showErrorMessage(`Rig: couldn't start the build: ${e && e.message ? e.message : e}`);
            return undefined;
        }
        // No status: the build was stopped (Terminate Task), or ended
        // without its process saying how.
        if (status === undefined) {
            vscode.window.showErrorMessage('Rig: the build was stopped.');
            return undefined;
        }
        if (status !== 0) {
            vscode.window.showErrorMessage('Rig: the build failed; see the terminal and the Problems panel.');
            return undefined;
        }
        // With the configuration's other attributes (launchConfiguration):
        // noDebug among them, which Run Without Debugging (Ctrl+F5) sets,
        // and the C/C++ extension's debuggers then just run the program.
        const generated = debugConfiguration(process.platform, file, built, cwd, config.args || []);
        return launchConfiguration(config, generated);
    },
};

// rig.debugFile: debugs the file the editor title's button was pressed on
// (its uri), or from the command palette the active editor's, by starting
// the `rig` configuration for it: the provider does the rest, so F5 and
// this behave alike. With no file, the provider says why.
function debugFile(uri) {
    const file = uri && uri.scheme === 'file' ? uri.fsPath : activeRigFile();
    const config = { type: 'rig', request: 'launch', name: DEBUG_CURRENT };
    if (file) config.file = file;
    const folder = file ? vscode.workspace.getWorkspaceFolder(vscode.Uri.file(file)) : undefined;
    return vscode.debug.startDebugging(folder, config);
}

// --- The live check -----------------------------------------------------------

// How long the live check waits after the last change before checking, so
// it runs once at a pause in the typing rather than once per keystroke.
const CHECK_DELAY = 400;

// The setting rig.check for a document or folder (its uri; undefined for
// none): 'onType', 'onSave' or 'off'.
function checkSetting(uri) {
    return vscode.workspace.getConfiguration('rig', uri).get('check', 'onType');
}

// The longest a timer waits, in ms: Node fires a longer one at once.
const LONGEST_TIMER = 2 ** 31 - 1;

// The setting rig.checkTimeout for a document (its uri): the seconds a
// check may run before it's stopped, 0 for no limit. A #run runs code while
// checking (spec 7.8), and that code may never finish; rig check itself has
// no limit. The settings editor holds the setting to a number of at least
// 0, but settings.json may hold anything: what isn't such a number is the
// default, 10, and a limit longer than a timer can wait (about 24 days) is
// none.
function checkTimeout(uri) {
    const seconds = vscode.workspace.getConfiguration('rig', uri).get('checkTimeout', 10);
    if (typeof seconds !== 'number' || !(seconds >= 0)) return 10;
    return seconds * 1000 > LONGEST_TIMER ? 0 : seconds;
}

// The setting rig.main for `file`, in the workspace folder `folder` (the live
// check reads it only for a file in one): {} when it's empty, { file } with
// the main file's absolute path, normalised, or { error } saying what's wrong
// with it. As in rig.compilerPath (findCompiler), ${workspaceFolder} is the
// folder, a leading ~ the home directory (expandPath, which the two share),
// and a relative path is from the folder. It must name a .rig file, in any
// case, as rig takes one: the setting is said to be wrong for that whether
// or not the file exists, and otherwise when there's no file there (a
// directory, or nothing).
function mainSetting(file, folder) {
    const setting = vscode.workspace
        .getConfiguration('rig', vscode.Uri.file(file))
        .get('main', '')
        .trim();
    if (!setting) return {};
    // From the folder when relative; either way absolute and normalised, with
    // one kind of slash and no `..`, as the message and rig are given it.
    const wanted = path.resolve(folder.uri.fsPath, expandPath(setting, folder));
    if (!/\.rig$/i.test(wanted)) return { error: `The setting rig.main is "${setting}", but ${wanted} isn't a .rig file.` };
    if (!isFile(wanted)) return { error: `The setting rig.main is "${setting}", but there's no file ${wanted}.` };
    return { file: wanted };
}

// One rig diagnostic ({ line, column, severity, message }, from
// parseDiagnostics, or otherFilesError's count of the other files' errors,
// at line 1, column 1) as VS Code's, in `document`. rig's column counts
// bytes, VS Code's characters, hence characterOfByteColumn. The range runs
// from the column to the end of the word there (`putz` in `putz("x")`), or
// is one character when there's no word (a stray `;`, or the '#' of a
// first line's #load). The document may have changed since rig read it, so
// the line is kept within it.
function toDiagnostic(document, d) {
    const line = Math.max(0, Math.min(d.line - 1, document.lineCount - 1));
    const text = document.lineAt(line).text;
    const character = characterOfByteColumn(text, d.column);
    const start = new vscode.Position(line, character);
    // A word that merely ends at the column (the position touches it) is
    // the word before: not this diagnostic's.
    const word = document.getWordRangeAtPosition(start);
    const end =
        word && word.end.character > character ? word.end : new vscode.Position(line, Math.min(character + 1, text.length));
    const severity = d.severity === 'warning' ? vscode.DiagnosticSeverity.Warning : vscode.DiagnosticSeverity.Error;
    const diagnostic = new vscode.Diagnostic(new vscode.Range(start, end), d.message, severity);
    diagnostic.source = 'rig';
    return diagnostic;
}

// Whether `document` is in the workspace folder `folder`.
function inFolder(document, folder) {
    const its = vscode.workspace.getWorkspaceFolder(document.uri);
    return Boolean(its) && its.uri.toString() === folder.uri.toString();
}

// The live check: runs rig on open .rig files, with the document's text on
// its standard input, so what's checked is what's on screen, saved or not,
// and puts the errors in a diagnostic collection, the extension's own list
// of problems, which VS Code shows as squiggles and in the Problems panel.
// Each check replaces the document's list.
//
// A document is checked as part of its program. One that declares main is a
// program's main file, and is checked as one: `rig check FILE --stdin`. One
// that doesn't is most likely a file a program #loads, which checked alone
// would show main as missing and the names of the program's other files as
// unknown. So it's checked with the program's main file, MAIN, as
// `rig check MAIN --stdin-for FILE`: rig reads the program from disk, except
// FILE, whose text is the document's. MAIN is the setting rig.main when its
// program loads FILE, else the first file of the workspace folder, in path
// order (candidates), that declares main and whose program does.
//
// A document is checked alone, as a program by itself, when it declares
// main or rig.main names it, both a main file; when it's in no workspace
// folder; when no program of its folder loads it, or VS Code couldn't
// search the folder; and when rig is from before --stdin-for, which can't
// check it with its program, and is said to be too old, once.
//
// A program may load the document only in an #if branch not taken on this
// system (a file for another system), which rig says instead of checking it
// (notTaken). That ends the search, as MAIN is its program, but not here:
// the document shows no problems, MAIN is remembered as its program, and
// the output channel Rig says why, once while the document is open
// (this.toldNotTaken).
//
// The search runs a whole check for each main file it tries, so its answer
// is remembered for the document (this.programs), and the next check tries
// that main file alone. What the search saw may change, though: a main file
// added, deleted, or edited to #load the document or not. So when a .rig
// file is created, changed, deleted or saved, the answers of the documents
// it concerns are forgotten: those of its workspace folder, where the
// search looks, and those with a rig.main, whose program may load files
// anywhere (concerned). All of them are forgotten when the workspace
// folders change, or the setting rig.main does. A document's own is
// forgotten when it closes, or rig.check turns off for it (forget). A
// remembered main file that's gone, or whose program no longer loads the
// document, is forgotten too, and the search goes on without it.
//
// The errors rig finds in the program's other files, the main file among
// them, aren't listed under their own names, but counted in one error on
// the document's first line.
//
// One check per document at a time: a newer one ends the older's process,
// and the older's output, if any comes, is ignored; an older one still
// looking for the main file stops where it is. Checking writes no file, so
// ending it halfway does no harm.
//
// A check runs the program's #runs (spec 7.8), whose code may never finish,
// so one that runs longer than the setting rig.checkTimeout (checkTimeout)
// is ended too. The document's problems stay as they were, as the stopped
// check found nothing, and its program isn't remembered. In the search for
// the main file, it ends the search, as a compiler that can't start does:
// neither the next main file nor the document alone is tried. It's said
// once, with the button to the setting, and again only once the setting
// changes.
class LiveCheck {
    // `output` is the output channel Rig, where what isn't a problem of the
    // document is said.
    constructor(output) {
        this.output = output;
        this.collection = vscode.languages.createDiagnosticCollection('rig');
        this.timers = new Map();  // a document's uri (as a string) -> its pending onType check
        this.running = new Map(); // a document's uri -> the rig process checking it now
        // A document's uri -> its checks so far, counted by stop(): a check
        // notes the count when it starts, and once it has changed, a newer
        // check (or a close) has taken over. A count is never dropped, even
        // when its document closes: started over, it could match a stale
        // check's again.
        this.generations = new Map();
        // A document's uri -> its program's main file, as the search found
        // it, or null when no program of its folder loads it, so it's
        // checked alone. Only an open document's; none when not known.
        this.programs = new Map();
        // A document's uri -> how many times forgetPrograms forgot its
        // program. A check notes the count when it starts, and once it has
        // changed, what the check's search saw may be out of date: it
        // remembers nothing. Never dropped, as a generation isn't.
        this.forgotten = new Map();
        // A saved .rig file's uri -> its time of modification on disk just
        // after the save, till the file is changed otherwise (changed), or
        // created or deleted.
        this.savedTimes = new Map();
        this.toldMissing = false; // said once that there's no compiler
        this.toldMain = false;    // said once that rig.main is wrong
        this.toldOld = false;     // said once that the compiler is too old for --stdin-for
        this.toldTimeout = false; // said once that a check ran past rig.checkTimeout
        // The uris of the documents whose program loads them only in an #if
        // branch not taken, said in the output channel since they opened:
        // each is dropped when its document closes (forget).
        this.toldNotTaken = new Set();
    }

    // Whether a document is one to check: a .rig file on disk. An untitled
    // one has no file name for rig to report, and isn't checked.
    wanted(document) {
        return document && document.languageId === 'rig' && document.uri && document.uri.scheme === 'file';
    }

    // Checks `document` CHECK_DELAY ms from now, unless it changes again
    // before then, which starts the wait over.
    schedule(document) {
        const key = document.uri.toString();
        clearTimeout(this.timers.get(key));
        this.timers.set(
            key,
            setTimeout(() => {
                this.timers.delete(key);
                this.run(document);
            }, CHECK_DELAY),
        );
    }

    // Ends the check of a document, if one is running, so its output is
    // ignored, and drops its pending one. A check still looking for the main
    // file sees its generation has changed, and stops.
    stop(key) {
        clearTimeout(this.timers.get(key));
        this.timers.delete(key);
        this.generations.set(key, (this.generations.get(key) || 0) + 1);
        const child = this.running.get(key);
        if (child) {
            this.running.delete(key);
            endProcess(child);
        }
    }

    // A document closed, or no longer to be checked: no check, no problems,
    // and its program isn't remembered (it may have changed by the time
    // the document is open again), nor that it was said to be loaded only
    // in a branch not taken.
    forget(document) {
        if (!document || !document.uri) return;
        this.stop(document.uri.toString());
        this.programs.delete(document.uri.toString());
        this.toldNotTaken.delete(document.uri.toString());
        this.collection.delete(document.uri);
    }

    // The open documents to check whose program the .rig file at `uri` may
    // be part of, a main file or a file it loads: those of its workspace
    // folder, where the search looks, and those with a rig.main, whose
    // program may load files of any folder, or of none (~/game/lib.rig),
    // as well as rig.main itself. A main file of a document's folder may
    // load a file of another folder too, through "../", but that's rare,
    // and isn't followed: such a file concerns the document only when it
    // has a rig.main.
    concerned(uri) {
        const folder = vscode.workspace.getWorkspaceFolder(uri);
        return vscode.workspace.textDocuments.filter((document) => {
            if (!this.wanted(document)) return false;
            if (folder && inFolder(document, folder)) return true;
            const its = vscode.workspace.getWorkspaceFolder(document.uri);
            return Boolean(its && mainSetting(document.uri.fsPath, its).file);
        });
    }

    // A .rig file at `uri` was created, changed, deleted or saved, which
    // may change which program loads each document it concerns: their
    // programs are forgotten, and searched for again on their next check.
    // A check of one that's already under way may have searched before the
    // change, so it remembers nothing (this.forgotten). Returns those
    // documents.
    forgetPrograms(uri) {
        this.savedTimes.delete(uri.toString());
        const concerned = this.concerned(uri);
        for (const document of concerned) {
            const key = document.uri.toString();
            this.programs.delete(key);
            this.forgotten.set(key, (this.forgotten.get(key) || 0) + 1);
        }
        return concerned;
    }

    // The file system watcher saw the .rig file at `uri` change. It sees
    // the files VS Code saves as well as those changed outside it, so this
    // may be a save's own write, which saved() has handled already: when
    // the file's time of modification is still the save's, nothing more is
    // forgotten, and the programs the save's checks found are kept.
    changed(uri) {
        const time = this.savedTimes.get(uri.toString());
        if (time !== undefined && time === modifiedTime(uri.fsPath)) return [];
        return this.forgetPrograms(uri);
    }

    // `document` was saved. A .rig file may be part of the program of the
    // other open documents it concerns, so they're all checked again, with
    // their programs searched for again, as rig reads the file from disk.
    // Its time of modification is noted, for changed(). Resolves when the
    // checks are done, which only test/check.js waits for.
    saved(document) {
        if (!this.wanted(document)) return this.run(document);
        const key = document.uri.toString();
        const others = this.forgetPrograms(document.uri).filter((other) => other.uri.toString() !== key);
        const time = modifiedTime(document.uri.fsPath);
        if (time !== undefined) this.savedTimes.set(key, time);
        return Promise.all([document, ...others].map((d) => this.run(d)));
    }

    // Checks `document` now. Resolves when the check is done, or a newer one
    // has taken over; nothing waits for that but test/check.js.
    async run(document) {
        if (!this.wanted(document)) return;
        const key = document.uri.toString();
        this.stop(key);
        // Each `await` below gives a newer check of the document the chance
        // to start (stop() counts it). A check that isn't the newest anymore
        // returns, starting, setting, remembering and saying nothing: it
        // asks after each await, that of through() too, and again just
        // before each rig it starts. through() asks after its own rig, but a
        // newer check may start in the moment between that and run() going
        // on after `await through(...)`, to the search, the next rig or the
        // document alone.
        const generation = this.generations.get(key);
        const current = () => this.generations.get(key) === generation;
        // `main` (or null) as the document's program, unless its program has
        // been forgotten since the check started.
        const forgotten = this.forgotten.get(key);
        const remember = (main) => {
            if (this.forgotten.get(key) === forgotten) this.programs.set(key, main);
        };
        // Checking runs rig, so not in Restricted Mode, as building doesn't.
        if (checkSetting(document.uri) === 'off' || !vscode.workspace.isTrusted) return;
        const file = document.uri.fsPath;
        const folder = vscode.workspace.getWorkspaceFolder(document.uri);
        const found = findCompiler(file, folder);
        if (found.error) {
            // Said once, with the button to the setting; on every keystroke
            // it would be in the way. The build command says it again.
            this.collection.delete(document.uri);
            if (!this.toldMissing) {
                this.toldMissing = true;
                compilerError(`Rig: ${found.error}`);
            }
            return;
        }

        // rig runs where a build would, the file's workspace folder (or its
        // directory), and gets the file's full path. The file needn't exist:
        // with --stdin or --stdin-for the text is stdin's. With --stdin the
        // diagnostics name the file as given, and its #loads are found from
        // its directory; with --stdin-for they name it by the path the
        // program's #load of it gives (from the loading file's directory),
        // which parseDiagnostics resolves from cwd and compares with
        // samePath.
        const cwd = buildDirectory(file, folder);
        // How long each rig of this check may run, in seconds; 0 for ever.
        const seconds = checkTimeout(document.uri);

        // rig's answer as the document's diagnostics: its own, then one for
        // the errors rig found in the program's other files, if any
        // (otherFilesError). When the compiler couldn't be started (it was
        // deleted, or isn't a program), no problems listed, and said once,
        // like a missing compiler. When it ran past the time limit, the
        // problems stay as they were, and that's said once.
        const show = (result) => {
            if (result.timedOut) {
                if (!this.toldTimeout) {
                    this.toldTimeout = true;
                    const limit = `${result.seconds} second${result.seconds === 1 ? '' : 's'}`;
                    settingError(
                        `Rig: a check took more than ${limit} and was stopped; a #run may never finish.`,
                        'rig.checkTimeout',
                    );
                }
                return;
            }
            if (result.error) {
                this.collection.delete(document.uri);
                if (!this.toldMissing) {
                    this.toldMissing = true;
                    compilerError(`Rig: ${compilerFailure(found.compiler, result.error)}`);
                }
                return;
            }
            const diagnostics = parseDiagnostics(result.output, file, cwd);
            const elsewhere = otherFilesError(result.output, file, cwd);
            if (elsewhere) diagnostics.push(elsewhere);
            this.collection.set(document.uri, diagnostics.map((d) => toDiagnostic(document, d)));
        };

        // Checks the document as part of `main`'s program. Resolves 'done'
        // when that's the document's check, now shown (or a newer check has
        // taken over), and remembers main as its program (remember), unless
        // rig couldn't be started or was stopped; 'elsewhere' when main's
        // program doesn't load the document, and the next main file is to be
        // tried; 'alone' when this rig is too old to know --stdin-for, which
        // is said once, and the document is to be checked alone. When main
        // loads the document only in an #if branch not taken, that's 'done'
        // too: no problems, main remembered, and why said in the output
        // channel, unless it was since the document opened. Each rig gets
        // the text as it is when it starts: what's on screen.
        const through = async (main) => {
            if (!current()) return 'done';
            const args = ['check', main, '--stdin-for', file];
            const result = await this.runRig(key, found.compiler, args, cwd, document.getText(), seconds);
            if (!current()) return 'done';
            if (!result.error && !result.timedOut) {
                if (doesntLoad(result.code, result.output)) return 'elsewhere';
                if (notTaken(result.code, result.output)) {
                    this.collection.set(document.uri, []);
                    remember(main);
                    if (!this.toldNotTaken.has(key)) {
                        this.toldNotTaken.add(key);
                        this.output.appendLine(
                            `${file} isn't checked: ${main} loads it only in an #if branch not taken on this system.`,
                        );
                    }
                    return 'done';
                }
                if (tooOld(result.code, result.output)) {
                    if (!this.toldOld) {
                        this.toldOld = true;
                        compilerError('Rig: this rig is too old to check a loaded file as part of its program; update it.');
                    }
                    return 'alone';
                }
                remember(main);
            }
            show(result);
            return 'done';
        };

        // Finds the document's program and checks the document as part of
        // it. Resolves 'done' when that's done (or a newer check has taken
        // over), or 'alone' when the document is to be checked alone.
        const asPart = async () => {
            // A document that declares main, or that rig.main names, is its
            // own program's main file. A wrong rig.main is said once, with
            // the button to the setting, and the search goes on as if it
            // were empty.
            if (!folder || declaresMain(document.getText())) return 'alone';
            const setting = mainSetting(file, folder);
            if (setting.error && !this.toldMain) {
                this.toldMain = true;
                settingError(`Rig: ${setting.error}`, 'rig.main');
            }
            const main = setting.file;
            if (main && samePath(main, file)) return 'alone';
            // A remembered main file that's gone, deleted with no event for
            // it (where the file system watcher doesn't look, or missed it),
            // is forgotten: rig couldn't read it.
            let known = this.programs.get(key);
            if (known && !isFile(known)) {
                this.programs.delete(key);
                known = undefined;
            }
            if (known === null) return 'alone';

            // The remembered main file, then rig.main, before the folder is
            // searched at all: when there's one, it's normally the answer.
            // One whose program doesn't load the document is forgotten, and
            // not tried again in the search.
            const tried = [];
            for (const first of [known, main]) {
                if (!first || tried.some((t) => samePath(t, first))) continue;
                const answer = await through(first);
                if (!current()) return 'done';
                if (answer !== 'elsewhere') return answer;
                if (first === known) this.programs.delete(key);
                tried.push(first);
            }
            const candidates = await this.candidates(folder);
            if (!current()) return 'done';
            for (const candidate of candidates || []) {
                if (samePath(candidate, file) || tried.some((t) => samePath(t, candidate))) continue;
                const answer = await through(candidate);
                if (!current()) return 'done';
                if (answer !== 'elsewhere') return answer;
            }
            // No program of the folder loads it. That's remembered too, but
            // not when VS Code couldn't search the folder: it may next time.
            if (candidates) remember(null);
            return 'alone';
        };
        if ((await asPart()) === 'done') return;

        // Alone: a main file, a file no program in its folder loads, or one
        // this rig can't check as part of its program.
        if (!current()) return;
        const args = ['check', file, '--stdin'];
        const result = await this.runRig(key, found.compiler, args, cwd, document.getText(), seconds);
        if (current()) show(result);
    }

    // Runs rig as the check of `key`, with `args`, in `cwd`, and `text` on its
    // standard input. this.running holds the process while it runs, so
    // stop(key) ends it, with what it started (endProcess). Resolves
    // { code, output } once it closes, `output` all it wrote to stderr and
    // `code` null when it was killed, or { error } when it couldn't start:
    // Node says so in one of two ways (see startProcess), by throwing here
    // or with the 'error' event. With `seconds` > 0, a rig still running
    // after that long is ended, and it resolves { timedOut: true, seconds }
    // at once, whatever comes after.
    runRig(key, compiler, args, cwd, text, seconds) {
        return new Promise((resolve) => {
            const child = startProcess(compiler, args, cwd, true);
            if (child instanceof Error) return resolve({ error: child });
            this.running.set(key, child);
            let timer;
            // The first call settles it; a later one, the 'close' of a rig
            // ended by the timer, changes nothing.
            const end = (result) => {
                clearTimeout(timer);
                if (this.running.get(key) === child) this.running.delete(key);
                resolve(result);
            };
            if (seconds > 0) {
                timer = setTimeout(() => {
                    endProcess(child);
                    end({ timedOut: true, seconds });
                }, seconds * 1000);
            }
            let output = '';
            child.stderr.setEncoding('utf8'); // whole UTF-8 characters, even split across reads
            child.stderr.on('data', (chunk) => (output += chunk));
            // rig check writes there only what a #run prints (spec 10.1),
            // which isn't a diagnostic, but a pipe must be drained, or a run
            // that prints much would wait on it forever.
            child.stdout.resume();
            child.stdin.on('error', () => {}); // rig ended (or was ended) before reading it all
            child.stdin.end(text);
            child.on('error', (e) => end({ error: e }));
            child.on('close', (code) => end({ code, output }));
        });
    }

    // The files of workspace folder `folder` that may be its program's main
    // file, in the order the live check tries them: the .rig files, at any
    // depth, but none under a .build directory (searchable), that declare
    // main (declaresMain), in path order (pathOrder). They're judged by their
    // text on disk, not an editor's, since that's what rig reads. findFiles
    // leaves out what the setting files.exclude does. null when VS Code
    // couldn't search the folder: then the document is checked alone.
    async candidates(folder) {
        let uris;
        try {
            uris = await vscode.workspace.findFiles(new vscode.RelativePattern(folder, '**/*.rig'));
        } catch {
            return null;
        }
        const searched = uris.filter((uri) => searchable(path.relative(folder.uri.fsPath, uri.fsPath)));
        const decoder = new TextDecoder(); // UTF-8, as rig reads a file
        const declared = await Promise.all(
            searched.map(async (uri) => {
                try {
                    return declaresMain(decoder.decode(await vscode.workspace.fs.readFile(uri)));
                } catch {
                    return false; // gone since it was found, or unreadable: rig couldn't read it either
                }
            }),
        );
        const mains = searched.filter((uri, i) => declared[i]).map((uri) => uri.fsPath);
        return pathOrder(folder.uri.fsPath, mains);
    }

    // Every open document again, when the extension starts, after the
    // settings, the workspace's trust or the workspace folders changed,
    // once a rig.lock has changed (LibrariesView.lockChanged), and after
    // each of the Libraries view's actions (runLibraryAction), rig fetch's
    // too, which fills the cache: what the #imports find may have changed.
    // Each is checked, or with rig.check off, forgotten.
    refreshAll() {
        for (const document of vscode.workspace.textDocuments) {
            if (!this.wanted(document)) continue;
            if (checkSetting(document.uri) === 'off') this.forget(document);
            else this.run(document);
        }
    }

    // Every check ends, a pending one or one looking for the main file too,
    // which then starts nothing: stop() counts a generation for each.
    dispose() {
        const keys = new Set([...this.timers.keys(), ...this.running.keys(), ...this.generations.keys()]);
        for (const key of keys) this.stop(key);
        this.collection.dispose();
    }
}

// --- The Libraries view -----------------------------------------------------

// How long the view waits after the last change to a rig.lock before reading
// it again, so a burst of changes (git switching branches, an editor saving
// through a temporary file) is read once, when it's over.
const LOCK_DELAY = 200;

// How long the status bar shows what an action did, in milliseconds.
const ACTION_SHOWN = 5000;

// Why the view's actions don't run in Restricted Mode.
const UNTRUSTED_LIBRARIES =
    'managing libraries runs rig, which needs a trusted workspace. The Libraries view still lists them.';

// Names as a sentence lists them: `a`, `a and b`, `a, b and c`.
function namesList(names) {
    if (names.length < 2) return names.join('');
    return `${names.slice(0, -1).join(', ')} and ${names[names.length - 1]}`;
}

// Why the tree of `dependency` (a lock's line, parsed) can't be used, as
// treeState found it in `state`: a line for its tooltip, its name and tag
// first, as rig shows them (locked_module in src/load.cpp), and then
// treeState's reason, which reads after them, or for no cache at all,
// rig's words before its message of the cache. Undefined when the tree is
// there.
function cacheNote(dependency, state) {
    const shown = `'${dependency.name}' (${dependency.tag})`;
    if (state.state === 'present') return undefined;
    if (state.state === 'noCache') return `${shown} is in rig.lock, but ${state.reason}`;
    return `${shown} ${state.reason}`;
}

// Whether `uri` is under a .build directory of its workspace folder (or,
// in none, of its path), where rig writes what it builds, and where this
// repository's tests write projects of their own, locks and .rig files
// among them. The search for the main file skips those too (searchable).
function inBuildDirectory(uri) {
    const folder = vscode.workspace.getWorkspaceFolder(uri);
    return !searchable(folder ? path.relative(folder.uri.fsPath, uri.fsPath) : uri.fsPath);
}

// The view "Rig Libraries" (rigLibraries in package.json): VS Code's tree
// data provider for it. Its elements are { project, node }, a node of
// libraryTree's in one of the projects shown, with `parent`, the name of the
// library it's under, for a library under another; or { project } for a
// project's own node, which the view has only when it shows several; or
// { project, node: { kind: 'noLock' } }, the view's own, under the node of
// a project with no lock.
//
// The projects are shownProjects': the active editor's file's, then each
// workspace folder's. With several, the view has a node for each. With
// one, its libraries are at the top, and with no lock there's nothing: VS
// Code then shows the view's welcome text (package.json's viewsWelcome),
// picked by the context key rig.libraries.state: noProject when there's no
// project at all, library when there's none because each workspace folder
// holds a library's own files (shownProjects), noLock for one project
// with no lock, else ok.
//
// refresh() works out everything at once: the projects, each lock read
// (readLock) and each library's tree looked for in the cache (treeState,
// through libraryTree). VS Code asks for the items as it draws them, and
// gets what the last refresh found. A refresh asks VS Code to draw the view
// again (onDidChangeTreeData) only when what it found isn't what's shown.
// It runs when the extension starts, when the active editor changes, when
// the workspace folders do, when the workspace is trusted, when the window
// regains the focus (the cache may have been cleared, or filled,
// meanwhile), a moment after a rig.lock changes on disk (lockChanged),
// whoever changed it, and after each of the view's actions.
//
// The view only reads, so it lists the libraries in an untrusted workspace
// too: no rig runs. Its actions, Add, Remove and Fetch (addLibrary and the
// others, below), run rig, and so need a trusted workspace.
class LibrariesView {
    // `output` is the output channel Rig, where the actions write what rig
    // says; `live`, the live check, which checks the open files again once
    // a lock has changed, and after each action.
    constructor(output, live) {
        this.output = output;
        this.live = live;
        this.changes = new vscode.EventEmitter();
        this.onDidChangeTreeData = this.changes.event;
        this.projects = [];     // what's shown: shownProjects', each with its `name` and `nodes`
        this.shown = undefined; // this.projects as JSON, which a refresh compares its own with
        this.timer = undefined; // the pending refresh of lockChanged
        this.running = undefined; // the action under way, as `rig get`, while there's one
        this.child = undefined;   // and its rig, once started
        this.disposed = false;    // whether dispose() has run, after which an action does nothing more
        this.acted = undefined;   // the lock the last action left, { lock, text }, which the open files were checked against
        this.recheck = false;     // whether the pending refresh of lockChanged checks the open files again
        this.failure = undefined; // what the last refresh that failed said, while refreshes fail
        // A rig.lock created, changed or deleted in any workspace folder:
        // a shown project's, or one nearer the active file than its
        // project's. VS Code watches only the folders' files, so each shown
        // project outside them has a watcher of its own (watchOutside).
        this.locks = vscode.workspace.createFileSystemWatcher('**/rig.lock');
        this.watchLock(this.locks);
        this.outside = new Map(); // a project's directory, outside every folder -> its lock's watcher
        this.refresh();
    }

    // Has `watcher`'s every event refresh the view, after the pause.
    watchLock(watcher) {
        const changed = (uri) => this.lockChanged(uri);
        watcher.onDidCreate(changed);
        watcher.onDidChange(changed);
        watcher.onDidDelete(changed);
    }

    // The lock at `uri` changed on disk. Once the locks' changes have
    // stopped for LOCK_DELAY ms, the view is refreshed, and the open .rig
    // files are checked again, since what their #imports find may have
    // changed with it: a rig get in a terminal, a git pull, an edit. A lock
    // under a .build directory is left alone, but for a shown project's
    // own, or one an open file is under: rig's tests write hundreds there
    // in a run, none of them a lock the view or the open files use.
    //
    // A lock just as the last action left it (rig get and rig remove write
    // it, and the watcher says so a moment later) is no reason to check
    // the open files again: runLibraryAction did, against that lock. Any
    // other change is, and once the files have been checked for it, even
    // the action's lock as it was is a change again.
    lockChanged(uri) {
        const directory = path.dirname(uri.fsPath);
        if (
            inBuildDirectory(uri) &&
            !this.projects.some((p) => samePath(path.join(p.directory, 'rig.lock'), uri.fsPath)) &&
            !vscode.workspace.textDocuments.some((d) => d.uri.scheme === 'file' && isInside(d.uri.fsPath, directory))
        ) {
            return;
        }
        const acted = this.acted;
        if (!acted || !samePath(acted.lock, uri.fsPath) || fileText(uri.fsPath) !== acted.text) this.recheck = true;
        clearTimeout(this.timer);
        this.timer = setTimeout(() => {
            this.timer = undefined;
            this.refresh();
            if (!this.recheck) return;
            this.recheck = false;
            this.acted = undefined;
            this.live.refreshAll();
        }, LOCK_DELAY);
    }

    // Reads the projects again (update), and has VS Code draw the view again
    // when they've changed. Nothing it reads should throw (readLock says why
    // a lock can't be read, as one of its items), but whatever does mustn't
    // stop what called it: activate, which makes the view before it
    // registers the commands, or the lock's timer, which checks the open
    // files again after. It's said in the output channel Rig instead, once
    // while refreshes fail the same way, and the view stays as it was.
    refresh() {
        try {
            this.update();
            this.failure = undefined;
        } catch (e) {
            const said = `The Libraries view couldn't be refreshed: ${e && e.message}`;
            if (said !== this.failure) this.output.appendLine(said);
            this.failure = said;
        }
    }

    update() {
        const workspaceFolders = vscode.workspace.workspaceFolders || [];
        const folders = workspaceFolders.map((f) => f.uri.fsPath);
        const document = activeDocument();
        const activeFile = document && document.uri.scheme === 'file' ? document.uri.fsPath : undefined;
        // The cache as the rig the actions start sees it, as they share this
        // process's environment: where each library's tree is looked for,
        // and whose trees are no projects.
        const cache = cacheDirectory(process.env, process.platform);
        const projects = shownProjects({ folders, activeFile, cache: cache.directory }).map((project) => {
            // A project node is named by its workspace folder, as the
            // Explorer names it, or by its directory when it's in none.
            const folder = workspaceFolders.find((f) => f.uri.fsPath === project.folder);
            return {
                ...project,
                name: folder ? folder.name : path.basename(project.directory),
                nodes: project.lock ? libraryTree(readLock(project.lock), cache) : [],
            };
        });
        this.watchOutside(projects, folders);
        // A folder shows no project only when it holds a library's files:
        // any other is one, with a lock or none.
        let state = 'ok';
        if (projects.length === 0) state = folders.length ? 'library' : 'noProject';
        else if (projects.length === 1 && !projects[0].lock) state = 'noLock';
        vscode.commands.executeCommand('setContext', 'rig.libraries.state', state);
        const shown = JSON.stringify(projects);
        if (shown === this.shown) return;
        this.shown = shown;
        this.projects = projects;
        this.changes.fire(undefined);
    }

    // Each shown project in no workspace folder, the active file's from
    // outside the workspace or one above a folder, has a watcher of its
    // own for its directory's rig.lock, made when it's first shown and
    // disposed of once it isn't.
    watchOutside(projects, folders) {
        const outside = projects
            .map((project) => project.directory)
            .filter((directory) => !folders.some((f) => samePath(f, directory) || isInside(directory, f)));
        for (const [directory, watcher] of this.outside) {
            if (outside.includes(directory)) continue;
            watcher.dispose();
            this.outside.delete(directory);
        }
        for (const directory of outside) {
            if (this.outside.has(directory)) continue;
            const watcher = vscode.workspace.createFileSystemWatcher(
                new vscode.RelativePattern(vscode.Uri.file(directory), 'rig.lock'),
            );
            this.watchLock(watcher);
            this.outside.set(directory, watcher);
        }
    }

    // A project's nodes, as the view's elements.
    elementsOf(project) {
        return project.nodes.map((node) => ({ project, node }));
    }

    getChildren(element) {
        if (!element) {
            if (this.projects.length === 1) return this.elementsOf(this.projects[0]);
            return this.projects.map((project) => ({ project }));
        }
        const { project, node } = element;
        // A project's node: its libraries, or, with no lock, that there's
        // none, and what makes one.
        if (!node) return project.lock ? this.elementsOf(project) : [{ project, node: { kind: 'noLock' } }];
        if (node.kind !== 'library') return [];
        return node.children.map((child) => ({ project, node: child, parent: node.dependency.name }));
    }

    // The item VS Code shows for an element. Each has an id of its own, the
    // same from one refresh to the next, so VS Code keeps what's expanded
    // and selected: a project's is its directory, and a lock's items' are
    // the lock's path, `#`, and a library's name (PARENT/NAME under
    // another), or for the others ':' and a word, which no library's name
    // can be (after the directory, for a project with no lock).
    getTreeItem(element) {
        const { project, node, parent } = element;
        const { TreeItem, TreeItemCollapsibleState, ThemeIcon, ThemeColor } = vscode;
        if (!node) {
            const item = new TreeItem(project.name, TreeItemCollapsibleState.Expanded);
            item.id = project.directory;
            // Where the project is, when that's not the folder itself.
            const where = project.folder ? path.relative(project.folder, project.directory) : project.directory;
            if (where) item.description = where;
            item.tooltip = project.lock || `${project.directory}: no rig.lock`;
            item.contextValue = 'rigProject';
            item.iconPath = new ThemeIcon('root-folder');
            return item;
        }
        const lockId = `${project.lock}#`;
        if (node.kind === 'module') {
            const item = new TreeItem(node.name);
            item.id = `${lockId}:module`;
            item.description = "this project's module";
            item.tooltip = `module ${node.name}: #import "${node.name}"; finds the module.rig beside rig.lock`;
            item.iconPath = new ThemeIcon('home');
            return item;
        }
        if (node.kind === 'empty') {
            const item = new TreeItem('rig.lock names no libraries');
            item.id = `${lockId}:empty`;
            item.tooltip = project.lock;
            item.iconPath = new ThemeIcon('info');
            return item;
        }
        if (node.kind === 'noLock') {
            const item = new TreeItem('no rig.lock: Add Library makes one');
            item.id = `${project.directory}#:noLock`;
            item.tooltip = `${project.directory} has no rig.lock; rig get makes one there`;
            item.iconPath = new ThemeIcon('info');
            return item;
        }
        if (node.kind === 'error') {
            // A lock rig refuses, at its line, which the item opens; or
            // one that can't be read, at none (line 0), said alone.
            const at = node.line > 0 ? `:${node.line}: ` : '';
            const item = new TreeItem(at ? `rig.lock${at}${node.message}` : node.message);
            item.id = `${lockId}:error`;
            item.tooltip = at ? `${project.lock}${at}${node.message}` : node.message;
            item.iconPath = new ThemeIcon('error', new ThemeColor('list.errorForeground'));
            if (at) {
                const start = new vscode.Position(node.line - 1, 0);
                item.command = {
                    command: 'vscode.open',
                    title: 'Open rig.lock',
                    arguments: [vscode.Uri.file(project.lock), { selection: new vscode.Range(start, start) }],
                };
            }
            return item;
        }

        // A library: by its name and tag, those brought in `via` another
        // saying which, and those whose tree a build can't use marked.
        const dependency = node.dependency;
        const item = new TreeItem(
            dependency.name,
            node.children.length ? TreeItemCollapsibleState.Expanded : TreeItemCollapsibleState.None,
        );
        item.id = `${lockId}${parent ? `${parent}/` : ''}${dependency.name}`;
        const note = cacheNote(dependency, node.state);
        let description = dependency.tag;
        if (!node.direct) description += ` · via ${dependency.via.join(', ')}`;
        if (note) description += ' · not in the cache';
        item.description = description;
        const tooltip = [];
        if (!node.direct) {
            tooltip.push(
                `${dependency.name} ${dependency.tag} is needed by ${namesList(dependency.via)}; ` +
                    'rig remove takes it out once nothing needs it',
            );
        }
        tooltip.push(`${dependency.url}${dependency.gitea ? ' (gitea: a Gitea or Forgejo server)' : ''}`);
        tooltip.push(`tag ${dependency.tag}, checksum ${dependency.checksum}`);
        tooltip.push(`rig.lock line ${dependency.line}`);
        if (note) tooltip.push(note);
        item.tooltip = tooltip.join('\n');
        item.contextValue = node.direct ? 'rigLibrary.direct' : 'rigLibrary.via';
        item.iconPath = note
            ? new ThemeIcon('warning', new ThemeColor('list.warningForeground'))
            : new ThemeIcon('package');
        return item;
    }

    // --- Add, Remove and Fetch ---
    //
    // rig.addLibrary, rig.removeLibrary and rig.fetchLibraries. Each takes
    // the element it was given (a project's node, or a library's, from the
    // view's menus) or none (the view's title, the Command Palette, the
    // welcome text's link). One that runs rig resolves once rig has ended,
    // the view has been read again, and the live check has started
    // checking the open files again; one refused, or left at a box, a list
    // or a question, resolves with nothing run.

    // Whether an action can't run now, having said why: in Restricted Mode,
    // as runFile says it, with a button to the trust settings; and while
    // another action runs: two rigs writing one lock would each write it
    // from the lock they read, and the later one's rename would drop the
    // other's change, with no error (spec 10.9).
    async refused() {
        if (!vscode.workspace.isTrusted) {
            const choice = await vscode.window.showErrorMessage(`Rig: ${UNTRUSTED_LIBRARIES}`, 'Manage Workspace Trust');
            if (choice) vscode.commands.executeCommand('workbench.trust.manage');
            return true;
        }
        if (this.running) {
            vscode.window.showWarningMessage(`Rig: ${this.running} is still running.`);
            return true;
        }
        return false;
    }

    // The project an action is for: `element`'s, from the view; else, of
    // `projects` (some of the projects shown), the only one, or the one
    // picked from a list of them, which says `question`. Undefined when
    // there's none, which is said, or none was picked.
    async pickProject(element, projects, question) {
        if (element) return element.project;
        if (projects.length === 0) {
            vscode.window.showErrorMessage('Rig: open a folder, or a file of a Rig project, to manage its libraries.');
            return undefined;
        }
        if (projects.length === 1) return projects[0];
        const items = projects.map((project) => ({ label: project.name, description: project.directory, project }));
        const picked = await vscode.window.showQuickPick(items, { placeHolder: question });
        return picked && picked.project;
    }

    // Add Library: rig get URL@TAG, or rig get URL@TAG as NAME, asked for
    // in two input boxes, each checked as it's typed by rig get's first
    // checks (validateTarget, validateName); rig judges the rest. Blanks
    // around what's typed are dropped. Without rig.lock, rig get makes one.
    async addLibrary(element) {
        if (await this.refused()) return;
        if (!element) this.refresh();
        const project = await this.pickProject(element, this.projects, 'Add a library to which project?');
        if (!project) return;
        const target = await vscode.window.showInputBox({
            title: 'Rig: Add Library',
            prompt: 'The library: its URL, @ and its tag, for rig get',
            placeHolder: 'https://github.com/WoozChucky/rig-json@v0.1.0',
            ignoreFocusOut: true,
            validateInput: (text) => validateTarget(text.trim()),
        });
        if (target === undefined) return;
        const name = await vscode.window.showInputBox({
            title: 'Rig: Add Library',
            prompt: `The name #import gives it, or nothing for the library's own: rig get ${target.trim()} as NAME`,
            ignoreFocusOut: true,
            validateInput: (text) => validateName(text.trim()),
        });
        if (name === undefined) return;
        return this.runLibraryAction(project, getArgs(target.trim(), name.trim()));
    }

    // Remove Library: rig remove NAME, once confirmed, for a library rig
    // get added, the element's, or one picked from a list of those the
    // projects shown have. A library brought in via another isn't removed
    // by itself (no menu offers it): it goes when nothing needs it.
    async removeLibrary(element) {
        if (await this.refused()) return;
        let project;
        let dependency;
        if (element && element.node && element.node.kind === 'library') {
            dependency = element.node.dependency;
            if (!element.node.direct) {
                vscode.window.showErrorMessage(
                    `Rig: ${dependency.name} ${dependency.tag} is needed by ${namesList(dependency.via)}; ` +
                        'rig remove takes it out once nothing needs it.',
                );
                return;
            }
            project = element.project;
        } else {
            this.refresh();
            const several = this.projects.length > 1;
            const items = this.projects.flatMap((p) =>
                p.nodes
                    .filter((node) => node.kind === 'library' && node.direct)
                    .map((node) => ({
                        label: node.dependency.name,
                        description: node.dependency.tag,
                        detail: several ? p.directory : undefined,
                        project: p,
                        dependency: node.dependency,
                    })),
            );
            if (items.length === 0) {
                vscode.window.showErrorMessage('Rig: no rig.lock shown names a library rig get added.');
                return;
            }
            const picked = await vscode.window.showQuickPick(items, { placeHolder: 'Remove which library?' });
            if (!picked) return;
            ({ project, dependency } = picked);
        }
        const { name, tag } = dependency;
        const choice = await vscode.window.showWarningMessage(
            `Remove ${name} ${tag} from rig.lock?`,
            {
                modal: true,
                detail: `rig remove ${name} takes it out, with the libraries only it needed. The cache keeps their files.`,
            },
            'Remove',
        );
        if (choice !== 'Remove') return;
        return this.runLibraryAction(project, removeArgs(name));
    }

    // Fetch Libraries, the view's refresh button: rig fetch, which puts
    // in the cache the trees of the lock's libraries that aren't there. A
    // project with no lock has nothing to fetch, so only those with one
    // are offered; when no project shown has one, that's said, and no rig
    // runs. (A project's node, which has a Fetch of its own, is given to
    // rig as it is, which says when it has no lock.)
    async fetchLibraries(element) {
        if (await this.refused()) return;
        if (!element) this.refresh();
        const locked = this.projects.filter((project) => project.lock);
        if (!element && this.projects.length && !locked.length) {
            vscode.window.showErrorMessage("Rig: no project shown has a rig.lock, so there's nothing to fetch; Add Library makes one.");
            return;
        }
        const project = await this.pickProject(element, locked, 'Fetch the libraries of which project?');
        if (!project) return;
        return this.runLibraryAction(project, fetchArgs());
    }

    // Runs rig with `args` in `project`'s directory, where rig finds the
    // project's lock (or, for rig get, makes one), as findCompiler finds
    // rig for a file there: one action at a time, under a notification
    // whose Cancel ends rig, which is safe, as rig writes a tree and the
    // lock whole or not at all (spec 10.9). The output channel gets the
    // command and rig's every line as it comes. Then:
    //
    // - when it worked, the status bar shows rig's first line (`added json
    //   v0.1.0`), or for a rig fetch that printed nothing, that every
    //   library was in the cache;
    // - when it didn't, an error shows rig's last error, or for one with
    //   none (its usage) that it failed, with a button to the output;
    // - a rig that couldn't be started is said as the other commands say
    //   it, with the button to the setting rig.compilerPath.
    //
    // Whatever happened, the view is refreshed, and the open files checked
    // again: rig get and rig remove change the lock, and so what #imports
    // find, and rig fetch the cache. But once the view has been disposed
    // of, with the extension, which ended rig, nothing more is said or
    // done; and an action that gets here after that, its input box or
    // question answered late, starts no rig.
    async runLibraryAction(project, args) {
        const command = `rig ${args[0]}`;
        if (this.disposed) return;
        // refused() said this before the boxes and lists, but another
        // action may have started while they were open: Add's two input
        // boxes, a quick pick, Remove's question.
        if (this.running) {
            vscode.window.showWarningMessage(`Rig: ${this.running} is still running.`);
            return;
        }
        const directory = project.directory;
        const folder = (vscode.workspace.workspaceFolders || []).find((f) => f.uri.fsPath === project.folder);
        const found = findCompiler(path.join(directory, 'rig.lock'), folder);
        if (found.error) {
            compilerError(`Rig: ${found.error}`);
            return;
        }
        this.running = command;
        try {
            const result = await vscode.window.withProgress(
                { location: vscode.ProgressLocation.Notification, title: `Rig: rig ${args.join(' ')}`, cancellable: true },
                (progress, token) => this.runAction(found.compiler, args, directory, token),
            );
            if (this.disposed) return;
            if (result.error) {
                const failure = compilerFailure(found.compiler, result.error);
                this.output.appendLine(failure);
                compilerError(`Rig: ${failure}`);
            } else if (result.stopped) {
                this.output.appendLine(`${command} was stopped`);
            } else if (result.signal || result.code !== 0) {
                const ended = result.signal ? `was killed by ${result.signal}` : `exited with status ${result.code}`;
                this.output.appendLine(`rig ${ended}`);
                const why = rigError(result.stderr);
                const failed = result.signal ? `killed by ${result.signal}` : `status ${result.code}`;
                vscode.window
                    .showErrorMessage(`Rig: ${why || `${command} failed (${failed}); see the output channel Rig.`}`, 'Show Output')
                    .then((choice) => {
                        if (choice) this.output.show(true);
                    });
            } else {
                const said = result.stdout.find((line) => line.trim());
                if (said) vscode.window.setStatusBarMessage(`Rig: ${said}`, ACTION_SHOWN);
                else if (args[0] === 'fetch') vscode.window.setStatusBarMessage('Rig: every library is in the cache', ACTION_SHOWN);
            }
        } finally {
            this.running = undefined;
            if (!this.disposed) {
                // The lock as rig left it, which the watcher's report of
                // its change needn't check the open files against again;
                // nor need a change reported already, which is on disk.
                const lock = path.join(directory, 'rig.lock');
                this.acted = { lock, text: fileText(lock) };
                this.recheck = false;
                this.refresh();
                this.live.refreshAll();
            }
        }
    }

    // Starts `compiler` with `args` in `cwd`, writing its every line, of
    // standard output and error as they come, to the output channel, with
    // \r\n made one line break. Resolves, once it has ended, with { code,
    // signal, stdout, stderr }: its status, or the signal that ended it
    // (Linux), its standard output's lines, and its standard error; with
    // { stopped } when `token` was cancelled, which ends it (endProcess,
    // its process group, as rig.compilerPath may name a script); or with
    // { error } when Node couldn't start it.
    runAction(compiler, args, cwd, token) {
        return new Promise((resolve) => {
            this.output.appendLine(`> ${compiler} ${args.join(' ')} (in ${cwd})`);
            const child = startProcess(compiler, args, cwd, true);
            if (child instanceof Error) return resolve({ error: child });
            this.child = child;
            let stopped = false;
            const cancelled = token.onCancellationRequested(() => {
                stopped = true;
                endProcess(child);
            });
            let done = false;
            const end = (result) => {
                if (done) return;
                done = true;
                this.child = undefined;
                cancelled.dispose();
                resolve(result);
            };
            const stdout = [];
            let stderr = '';
            // Each whole line of `stream` to `each`, and what's left of the
            // last when it ends, whether or not a line break ends it.
            const lines = (stream, each) => {
                let partial = '';
                const line = (text) => each(text.endsWith('\r') ? text.slice(0, -1) : text);
                stream.setEncoding('utf8'); // whole UTF-8 characters, even split across reads
                stream.on('data', (chunk) => {
                    const parts = (partial + chunk).split('\n');
                    partial = parts.pop();
                    parts.forEach(line);
                });
                stream.on('end', () => {
                    if (partial) line(partial);
                });
            };
            // Once the view has been disposed of, so has the channel, which
            // would throw: what rig printed last, still on its way when it
            // was ended, is dropped.
            const write = (text) => {
                if (!this.disposed) this.output.appendLine(text);
            };
            lines(child.stdout, (text) => {
                stdout.push(text);
                write(text);
            });
            lines(child.stderr, (text) => {
                stderr += `${text}\n`;
                write(text);
            });
            child.stdin.on('error', () => {}); // rig ended before its stdin was closed
            child.stdin.end();
            child.on('error', (e) => end({ error: e }));
            // After 'close', the streams have ended: every line is in.
            child.on('close', (code, signal) => end(stopped ? { stopped } : { code, signal, stdout, stderr }));
        });
    }

    dispose() {
        this.disposed = true;
        clearTimeout(this.timer);
        // An action's rig ends with the extension, as the live check's do.
        if (this.child) endProcess(this.child);
        this.locks.dispose();
        for (const watcher of this.outside.values()) watcher.dispose();
        this.outside.clear();
        this.changes.dispose();
    }
}

function activate(context) {
    // Where the extension says what isn't a problem of a document's: made
    // once, and disposed of with the extension.
    const output = vscode.window.createOutputChannel('Rig');
    const live = new LiveCheck(output);
    // A .rig file created, changed or deleted, in VS Code or outside it,
    // may change the program of the documents it concerns. A change may be
    // a save's own, which forgets nothing more (changed).
    const rigFiles = vscode.workspace.createFileSystemWatcher('**/*.rig');
    const libraries = new LibrariesView(output, live);
    // The Libraries view is shown in a Rig workspace only (its `when` in
    // package.json): one whose folders hold a rig.lock or a .rig file, but
    // for those under .build, where rig writes, or with a Rig file open,
    // wherever it is. The folders' files are looked for when the extension
    // starts and when workspace folders are added, and seen when one is
    // created; a Rig file is seen when it's opened, or was open already
    // when the extension started. Once shown, the view stays.
    const relevant = () => vscode.commands.executeCommand('setContext', 'rig.libraries.relevant', true);
    const created = (uri) => {
        if (!inBuildDirectory(uri)) relevant();
    };
    const isRigDocument = (document) => document.languageId === 'rig' || document.languageId === 'rig-lock';
    const lookForRigFiles = () =>
        vscode.workspace.findFiles('**/{rig.lock,*.rig}', '**/.build/**', 1).then(
            (found) => {
                if (found.length) relevant();
            },
            () => {}, // VS Code couldn't search: the view shows once a file is opened
        );
    context.subscriptions.push(
        output,
        rigFiles,
        rigFiles.onDidCreate((uri) => live.forgetPrograms(uri)),
        rigFiles.onDidChange((uri) => live.changed(uri)),
        rigFiles.onDidDelete((uri) => live.forgetPrograms(uri)),
        libraries,
        vscode.window.createTreeView('rigLibraries', { treeDataProvider: libraries, showCollapseAll: true }),
        rigFiles.onDidCreate(created),
        libraries.locks.onDidCreate(created),
        vscode.workspace.onDidOpenTextDocument((document) => {
            if (isRigDocument(document)) relevant();
        }),
        // The view shows the active file's project first.
        vscode.window.onDidChangeActiveTextEditor(() => libraries.refresh()),
        // Its marks of what's in the cache may be out of date by the time
        // the window has the focus again: rig ran in a terminal meanwhile,
        // or the cache was cleared.
        vscode.window.onDidChangeWindowState((state) => {
            if (state.focused) libraries.refresh();
        }),
        vscode.tasks.registerTaskProvider('rig', taskProvider),
        vscode.commands.registerCommand('rig.buildFile', (uri) => runFile('build', uri)),
        vscode.commands.registerCommand('rig.runFile', (uri) => runFile('run', uri)),
        vscode.commands.registerCommand('rig.debugFile', (uri) => debugFile(uri)),
        // The Libraries view's actions, given the element their menu entry
        // was on, if any.
        vscode.commands.registerCommand('rig.addLibrary', (element) => libraries.addLibrary(element)),
        vscode.commands.registerCommand('rig.removeLibrary', (element) => libraries.removeLibrary(element)),
        vscode.commands.registerCommand('rig.fetchLibraries', (element) => libraries.fetchLibraries(element)),
        vscode.debug.registerDebugConfigurationProvider('rig', debugProvider),
        live,
        // On open and save with onType and onSave alike; on each change,
        // after a pause, with onType only. (A change event with no changes
        // is the document becoming dirty or clean: nothing to check.) A save
        // checks the other open documents it concerns too.
        vscode.workspace.onDidOpenTextDocument((document) => live.run(document)),
        vscode.workspace.onDidSaveTextDocument((document) => live.saved(document)),
        vscode.workspace.onDidChangeTextDocument((event) => {
            const document = event.document;
            if (!event.contentChanges.length || !live.wanted(document)) return;
            if (checkSetting(document.uri) === 'onType') live.schedule(document);
        }),
        vscode.workspace.onDidCloseTextDocument((document) => live.forget(document)),
        // A setting that changes what's checked, or how, checks every open
        // document again. A new compiler or main file may be wrong in a new
        // way, and is said to be once more; a new main file is each loaded
        // document's program to find again. A new time limit may let a check
        // it stopped finish, or stop checks again, which is said once more.
        // (rig.check doesn't cover rig.checkTimeout: a setting's section
        // ends at a dot.)
        vscode.workspace.onDidChangeConfiguration((event) => {
            if (event.affectsConfiguration('rig.compilerPath')) {
                live.toldMissing = false;
                live.toldOld = false;
            }
            if (event.affectsConfiguration('rig.main')) {
                live.toldMain = false;
                live.programs.clear();
            }
            if (event.affectsConfiguration('rig.checkTimeout')) live.toldTimeout = false;
            if (
                event.affectsConfiguration('rig.check') ||
                event.affectsConfiguration('rig.checkTimeout') ||
                event.affectsConfiguration('rig.compilerPath') ||
                event.affectsConfiguration('rig.main')
            ) {
                live.refreshAll();
            }
        }),
        vscode.workspace.onDidGrantWorkspaceTrust(() => {
            live.refreshAll();
            libraries.refresh();
        }),
        // A folder added or removed changes which folder a document is in,
        // and so where its program is looked for: every program is found
        // again, at once. It changes the projects the Libraries view shows
        // too, and a folder added may make the workspace a Rig one.
        vscode.workspace.onDidChangeWorkspaceFolders(() => {
            live.programs.clear();
            live.refreshAll();
            libraries.refresh();
            lookForRigFiles();
        }),
    );
    // The documents open before the extension started (the one whose
    // opening started it, among them) had no open event for it: they're
    // checked, and a Rig one shows the view, as it would have when opened.
    live.refreshAll();
    if (vscode.workspace.textDocuments.some(isRigDocument)) relevant();
    lookForRigFiles();
}

function deactivate() {}

// VS Code needs activate and deactivate. forTests is for test/check.js,
// which loads this file with a stand-in for VS Code's API and checks the
// helpers' behaviour.
module.exports = { activate, deactivate, forTests: { isInside, findCompiler, mainSetting, checkTimeout, taskFile, RigTerminal } };
