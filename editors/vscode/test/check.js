// check.js: checks of the VS Code extension, run with plain Node from the
// repository root (or anywhere):
//
//     node editors/vscode/test/check.js
//
// The extension has no test framework: this file uses Node's `assert` and
// nothing else, so most of it runs with no npm package installed. It can't
// start VS Code; it checks what can go wrong without it: a JSON file that
// doesn't parse, a problem matcher whose regular expression misses the
// compiler's diagnostics, a command declared in package.json but never
// registered by extension.js, and the like. It isn't part of the compiler's
// tests (bin/run-tests); CI runs it as a step of its own.
//
// A few checks run the rig this repository built, bin/rig.exe or bin/rig,
// in temporary directories of their own, with a cache of their own. A few
// others need the extension's packages, which `npm ci` in editors/vscode
// installs from the lockfile: they run bundle.js, which needs esbuild, or
// load vscode-languageclient from node_modules. With no such rig, or no
// node_modules, they're skipped, unless RIG_VSCODE_RIG_TESTS is
// `required`, which makes them fail instead:
//
//     RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js

'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');

const extension = path.join(__dirname, '..');           // editors/vscode
const root = path.join(extension, '..', '..');          // the repository

// Each check is a named function; a failing one is reported and the rest
// still run, so one run shows every problem.
const checks = [];
function check(name, fn) {
    checks.push({ name, fn });
}

// A check that can't run here, for want of something this host or this
// checkout lacks (a built rig, a link the system won't make), throws
// Skipped: it's reported as `skip` and counted apart, neither passed nor
// failed.
class Skipped extends Error {}

// The rig this repository's build made, bin/rig.exe or bin/rig, for the
// checks that run the real one. Without it they're skipped, unless
// RIG_VSCODE_RIG_TESTS is `required` (CI sets it, after building rig), when
// they fail instead: a check that should have run never passes by skipping.
function realRig() {
    const rig = path.join(root, 'bin', process.platform === 'win32' ? 'rig.exe' : 'rig');
    if (fs.existsSync(rig)) return rig;
    if (process.env.RIG_VSCODE_RIG_TESTS === 'required') {
        assert.fail(`${rig} is missing, and RIG_VSCODE_RIG_TESTS is required: build rig first`);
    }
    throw new Skipped(`${rig} is missing: build rig to run this check`);
}

// The extension's packages, editors/vscode/node_modules, which `npm ci`
// installs from package-lock.json, for the checks that run bundle.js or
// load vscode-languageclient from them.
// Without them those checks are skipped, unless RIG_VSCODE_RIG_TESTS is
// `required`, as with realRig: CI runs `npm ci` first.
function packages() {
    const modules = path.join(extension, 'node_modules');
    if (fs.existsSync(modules)) return modules;
    if (process.env.RIG_VSCODE_RIG_TESTS === 'required') {
        assert.fail(`${modules} is missing, and RIG_VSCODE_RIG_TESTS is required: run npm ci in editors/vscode first`);
    }
    throw new Skipped('Run npm ci in editors/vscode to run this check');
}

function read(file) {
    return fs.readFileSync(path.join(extension, file), 'utf8');
}

function readJson(file) {
    return JSON.parse(read(file));
}

// --- JSON files ------------------------------------------------------------

// VS Code reads these with a JSON parser that tolerates comments and
// trailing commas, but a file that plain JSON.parse rejects is still a
// mistake here: none of them uses either.
check('every JSON file parses', () => {
    const files = [
        'package.json',
        'language-configuration.json',
        'snippets/rig.json',
        'syntaxes/rig.tmLanguage.json',
        'syntaxes/rig.tmLanguage.template.json',
        'syntaxes/rig-lock.tmLanguage.json',
        'syntaxes/rig-options.tmLanguage.json',
        'language-configuration-hash.json',
    ];
    for (const file of files) {
        assert.doesNotThrow(() => readJson(file), `${file} isn't valid JSON`);
    }
});

// `test` is a task command too: `rig test FILE`, where FILE is a .rig file or
// a module's folder; it builds the tests and runs them, with no run of the
// program after it.
check('a rig task with command test runs `rig test FILE`, for a file and for a module folder', async () => {
    loadExtension();
    await withDebugging(async (dir, folder, file) => {
        for (const target of ['sort.rig', 'modules/geo']) {
            stub.taskOutput = '';
            let ended = false;
            const listener = vscodeStub.tasks.onDidEndTask(() => (ended = true));
            const given = { definition: { type: 'rig', command: 'test', file: target }, scope: folder, name: 'mine' };
            await vscodeStub.tasks.executeTask(activated.taskProvider.resolveTask(given));
            await until('rig test to end', () => ended);
            listener.dispose();
            assert.ok(stub.taskOutput.includes(`${process.execPath} test ${target.split('/').join(path.sep)}`), `the task said:\n${stub.taskOutput}`);
            assert.ok(!stub.taskOutput.includes(' build '), `the task built:\n${stub.taskOutput}`);
        }
    });
});

// A test that writes its program's process id to pid.txt, a line, and then
// never ends.
const HUNG_TEST = `#import "Basic";
#import "Testing";

#if OS == .WINDOWS {
    process_id :: () -> u32 #foreign libc "GetCurrentProcessId";
} else {
    process_id :: () -> s32 #foreign libc "getpid";
}

test_hangs :: (t: *Test_State) #test {
    write_entire_file("pid.txt", tprint("{}\\n", process_id()));
    x := 0;
    while true { x += 1; }
}

main :: () {}
`;

// Whether the process `pid` is running: signal 0 asks without sending one.
function running(pid) {
    try {
        process.kill(pid, 0);
        return true;
    } catch (e) {
        return e.code === 'EPERM';
    }
}

// A test task whose test hangs, stopped by Ctrl+C in its terminal or by
// closing it, ends, and so does the program rig test runs, rather than run
// on holding the output, and the task with it, forever. With the real rig:
// on Windows the extension ends rig alone, and rig, ended, ends the program
// it runs; elsewhere rig.compilerPath names a script that starts rig
// without exec, as it may, so the extension must end the process group it
// started (endProcess), the script, rig and the program.
check('stopping a test task ends the test program too, and the task', async () => {
    const rig = realRig();
    loadExtension();
    const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-check-'));
    let pid = 0;
    let terminal = null;
    try {
        for (const how of ['Ctrl+C', 'closing the terminal']) {
            const dir = path.join(scratch, how === 'Ctrl+C' ? 'interrupted' : 'closed');
            fs.mkdirSync(dir);
            const file = path.join(dir, 'hang.rig');
            fs.writeFileSync(file, HUNG_TEST);
            reset();
            stub.compilerPath = rig;
            if (process.platform !== 'win32') {
                stub.compilerPath = path.join(dir, 'rig');
                fs.writeFileSync(stub.compilerPath, `#!/bin/sh\n'${rig}' "$@"\nexit $?\n`, { mode: 0o755 });
            }
            const folder = fakeFolder(dir);
            stub.folders = [folder];
            stub.document = savedDocument(file);
            terminal = null;
            let status = null;
            stub.taskRunner = async (task, execution) => {
                terminal = await task.execution.callback(task.definition);
                terminal.onDidWrite((text) => (stub.taskOutput += text));
                terminal.onDidClose((code) => (status = code));
                terminal.open();
                return execution;
            };
            const given = { definition: { type: 'rig', command: 'test', file: 'hang.rig' }, scope: folder, name: 'hang' };
            await vscodeStub.tasks.executeTask(activated.taskProvider.resolveTask(given));
            // rig builds the test program first, which takes a few seconds.
            const pidFile = path.join(dir, 'pid.txt');
            const started = () => fs.existsSync(pidFile) && fs.readFileSync(pidFile, 'utf8').endsWith('\n');
            for (let waited = 0; !started(); waited += 50) {
                if (waited > 60000 || (terminal && status !== null)) assert.fail(`${how}: the test didn't start:\n${stub.taskOutput}`);
                await sleep(50);
            }
            pid = Number(fs.readFileSync(pidFile, 'utf8').trim());
            assert.ok(pid > 0 && running(pid), `${how}: pid.txt says ${pid}`);
            if (how === 'Ctrl+C') terminal.handleInput('\x03');
            else terminal.close();
            // The task's process ends once nothing holds its output open: a
            // closed terminal says nothing more, an interrupted one its status.
            await until(`${how}: the task to end`, () => terminal.child === null);
            if (how === 'Ctrl+C') await until(`${how}: the task's status`, () => status !== null);
            await until(`${how}: the test program to end`, () => !running(pid));
            pid = 0;
        }
    } finally {
        // After a failure, nothing is left running, nor the scratch
        // directory, whose removal (on Windows a program just ended may hold
        // its file a moment longer) hides no failure.
        if (terminal) terminal.close();
        if (pid && running(pid)) process.kill(pid);
        for (let waited = 0; pid && running(pid) && waited < 5000; waited += 50) await sleep(50);
        try {
            fs.rmSync(scratch, { recursive: true, force: true, maxRetries: 20, retryDelay: 100 });
        } catch (e) {
            console.log(`      couldn't remove ${scratch}: ${e.message}`);
        }
    }
});

// --- The problem matcher ---------------------------------------------------

// The `$rig` problem matcher's one pattern, as package.json declares it.
function matcher() {
    const matchers = readJson('package.json').contributes.problemMatchers || [];
    const rig = matchers.find((m) => m.name === 'rig');
    assert.ok(rig, 'package.json declares no problem matcher named "rig"');
    return rig;
}

function matcherRegExp() {
    const pattern = matcher().pattern;
    // A single pattern may be written as an object or a one-element array.
    const p = Array.isArray(pattern) ? pattern[0] : pattern;
    return { regexp: new RegExp(p.regexp), groups: p };
}

// What the matcher makes of one line of output: null, or the diagnostic.
function match(line) {
    const { regexp, groups } = matcherRegExp();
    const m = regexp.exec(line);
    if (!m) return null;
    return {
        file: m[groups.file],
        line: Number(m[groups.line]),
        column: Number(m[groups.column]),
        severity: m[groups.severity],
        message: m[groups.message],
    };
}

check('the problem matcher is $rig, owned by rig-build, paths from the workspace folder', () => {
    const rig = matcher();
    assert.strictEqual(rig.owner, 'rig-build');
    assert.strictEqual(rig.source, 'rig');
    assert.deepStrictEqual(rig.fileLocation, ['autoDetect', '${workspaceFolder}']);
});

// VS Code keeps the problems of a problem matcher, and of a diagnostic
// collection, under an owner: the matcher's `owner`, the collection's name.
// A task's matcher replaces or clears its owner's problems for the files it
// reports, so a matcher owned by the collection rig lsp's diagnostics go to
// (the client's diagnosticCollectionName) would wipe them whenever a task
// using it ran.
check('no problem matcher shares its owner with rig lsp\'s diagnostics', async () => {
    reset();
    stub.compilerPath = process.execPath;
    await withActivation(async (server) => {
        const collection = server.client.clientOptions.diagnosticCollectionName;
        assert.ok(collection, 'the client has no diagnosticCollectionName');
        const owners = readJson('package.json').contributes.problemMatchers.map((m) => m.owner);
        assert.deepStrictEqual(owners, ['rig-build', 'rig-runtime']);
        assert.ok(!owners.includes(collection), `a problem matcher is owned by '${collection}'`);
    });
});

// tests/errors/NAME.err is what `rig build tests/errors/NAME.rig` prints,
// run from the repository root: for each error a line
// `FILE:LINE:COLUMN: error: MESSAGE`, then the source line and a caret under
// the column, both indented by four spaces. FILE is NAME.rig, a file it
// #loads in tests/errors/load/, or a module's file, written
// @MODULES@/MODULE/FILE.rig (an error inside an instance of one of a
// module's generics). The matcher must take each first line, with the
// file, line and column the source and caret lines confirm, and no indented
// line. A NAME.check.err, what `rig check` prints instead for a program
// whose errors only `rig build` finds, may be empty, and is left out
// (buildErrFiles).
function buildErrFiles(dir) {
    return fs.readdirSync(dir).filter((f) => f.endsWith('.err') && !f.endsWith('.check.err'));
}

check('the problem matcher reads every diagnostic of tests/errors', () => {
    const dir = path.join(root, 'tests', 'errors');
    const files = buildErrFiles(dir);
    assert.ok(files.length > 0, 'tests/errors has no .err files');
    for (const name of files) {
        const lines = fs.readFileSync(path.join(dir, name), 'utf8').replace(/\r\n/g, '\n').split('\n');
        if (lines[lines.length - 1] === '') lines.pop();
        let diagnostics = 0;
        for (let i = 0; i < lines.length; i++) {
            const where = `${name}, line ${i + 1}`;
            // An indented line belongs to the diagnostic above it.
            if (/^\s/.test(lines[i])) {
                assert.strictEqual(match(lines[i]), null, `${where}: the matcher takes an indented line`);
                continue;
            }
            diagnostics++;
            const [first, source, caret] = lines.slice(i, i + 3);
            const d = match(first);
            assert.ok(d, `${where}: the matcher misses ${JSON.stringify(first)}`);
            assert.strictEqual(d.severity, 'error', where);
            // A diagnostic is in the test's own file, in a file it loads, or
            // in a module's, where the runner writes @MODULES@ for the
            // repository's modules directory (an error inside an instance of
            // one of Basic's generics, say), and @PROJECT@ for tests/errors,
            // whose modules/ holds modules of its own (spec 2.14).
            const own = `tests/errors/${name.replace(/\.err$/, '.rig')}`;
            const module = /^(?:@MODULES@|@PROJECT@\/modules)\/[^/]+\/[^/]+\.rig$/.test(d.file);
            assert.ok(d.file === own || /^tests\/errors\/load\/[^/]+\.rig$/.test(d.file) || module, `${where}: ${d.file}`);
            assert.ok(d.message.length > 0, where);

            // When the source and caret lines follow (they do in every file
            // today), they confirm the line and column the matcher took:
            // the source line is line LINE of the file (less a byte order
            // mark and a CR), and the caret stands under the column (the
            // caret line copies the source line's tabs, so one character
            // is one column here).
            if (source === undefined || caret === undefined || !/^ {4}/.test(source) || !/^ {4}/.test(caret)) continue;
            const file = d.file.startsWith('@MODULES@/') ? path.join(root, 'modules', d.file.slice('@MODULES@/'.length))
                : d.file.startsWith('@PROJECT@/') ? path.join(dir, d.file.slice('@PROJECT@/'.length))
                : path.join(root, d.file);
            const text = fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, '');
            const sourceLine = text.split('\n')[d.line - 1].replace(/\r$/, '');
            assert.strictEqual(source, `    ${sourceLine}`, `${where}: line ${d.line} of ${d.file}`);
            assert.strictEqual(caret.indexOf('^') - 4 + 1, d.column, `${where}: the caret's column`);
        }
        assert.ok(diagnostics > 0, `${name} has no diagnostic`);
    }
});

// A failed check of a #test (`rig test`) is printed as a compile error is.
check('the problem matcher reads the line of a failed test check', () => {
    assert.deepStrictEqual(match('main.rig:53:5: error: expected 8, got 9'), {
        file: 'main.rig',
        line: 53,
        column: 5,
        severity: 'error',
        message: 'expected 8, got 9',
    });
});

check('the problem matcher reads a Windows path with a drive letter', () => {
    assert.deepStrictEqual(match('C:\\x\\y.rig:3:5: error: unknown identifier \'putz\''), {
        file: 'C:\\x\\y.rig',
        line: 3,
        column: 5,
        severity: 'error',
        message: "unknown identifier 'putz'",
    });
});

// A runtime error, as a program built by rig prints it (spec 6.4):
// `PATH:LINE:COL: runtime error: MESSAGE`. It's an error in the Problems
// panel like any other.
check('the problem matcher reads a runtime error', () => {
    assert.deepStrictEqual(match('tests/run/x.rig:4:13: runtime error: division by zero'), {
        file: 'tests/run/x.rig',
        line: 4,
        column: 13,
        severity: 'error',
        message: 'division by zero',
    });
});

// Under rig test, Testing writes a test's name, `NAME ... `, to stdout before
// the test runs, and a runtime error that ends it goes to stderr: a task's
// terminal shows the two as one line, whose file is what follows the name,
// a relative path or a Windows one, for a program's test or a module's
// (geo.test_area), or one named by its file (sub/a.rig:test_x). The line
// tests/test/crash expects, its stdout's last line and stderr's first, is
// read too.
check('the problem matcher reads a test\'s runtime error after the test\'s name', () => {
    assert.deepStrictEqual(match('test_null ... main.rig:12:6: runtime error: null pointer dereference'), {
        file: 'main.rig',
        line: 12,
        column: 6,
        severity: 'error',
        message: 'null pointer dereference',
    });
    assert.strictEqual(match('test_x ... C:\\p\\main.rig:12:6: runtime error: division by zero').file, 'C:\\p\\main.rig');
    assert.strictEqual(match('geo.test_area ... C:\\p\\modules\\geo\\module.rig:3:5: runtime error: x').file,
        'C:\\p\\modules\\geo\\module.rig');
    assert.strictEqual(match('sub/a.rig:test_x ... sub/a.rig:7:2: runtime error: x').file, 'sub/a.rig');
    assert.strictEqual(matchRuntime('test_null ... main.rig:12:6: runtime error: overflow').file, 'main.rig');
    const crash = path.join(root, 'tests', 'test', 'crash');
    const out = fs.readFileSync(path.join(crash, 'expected.out'), 'utf8').replace(/\r\n/g, '\n').split('\n');
    const err = fs.readFileSync(path.join(crash, 'expected.err'), 'utf8').replace(/\r\n/g, '\n').split('\n');
    const line = out[out.length - 1] + err[0];
    assert.match(line, /^test_crashes \.\.\. main\.rig:/);
    assert.deepStrictEqual(match(line), { file: 'main.rig', line: 10, column: 12, severity: 'error', message: 'index 3 is out of bounds (count 3)' });
});

check('the problem matcher reads a warning, and not rig\'s own errors', () => {
    assert.strictEqual(match('a.rig:1:2: warning: unused').severity, 'warning');
    // No line or column: nothing to put in the Problems panel.
    assert.strictEqual(match("rig: error: cannot read 'a.rig': no such file"), null);
});

// --- $rig-runtime ----------------------------------------------------------

// The second problem matcher, for the extension's own build and run tasks
// while `rig lsp` shows the compile errors as you type (rig.check isn't
// off): only a running program's `runtime error` lines, so a build doesn't
// list the compile errors a second time.
function runtimeMatcher() {
    const matchers = readJson('package.json').contributes.problemMatchers || [];
    const runtime = matchers.find((m) => m.name === 'rig-runtime');
    assert.ok(runtime, 'package.json declares no problem matcher named "rig-runtime"');
    return runtime;
}

function matchRuntime(line) {
    const p = runtimeMatcher().pattern;
    const m = new RegExp(p.regexp).exec(line);
    return m ? { file: m[p.file], line: Number(m[p.line]), column: Number(m[p.column]), severity: m[p.severity], message: m[p.message] } : null;
}

check('$rig-runtime reads a runtime error, from the workspace folder as $rig does', () => {
    const runtime = runtimeMatcher();
    // An owner of its own: VS Code clears a matcher's markers by owner, and
    // rig lsp's diagnostics are the collection 'rig''s.
    assert.strictEqual(runtime.owner, 'rig-runtime');
    assert.strictEqual(runtime.source, 'rig');
    assert.deepStrictEqual(runtime.fileLocation, matcher().fileLocation);
    assert.deepStrictEqual(matchRuntime('tests/run/x.rig:4:13: runtime error: division by zero'), {
        file: 'tests/run/x.rig',
        line: 4,
        column: 13,
        severity: 'error',
        message: 'division by zero',
    });
    assert.strictEqual(matchRuntime('C:\\x\\y.rig:3:5: runtime error: overflow').file, 'C:\\x\\y.rig');
});

check('$rig-runtime takes no line of tests/errors', () => {
    const dir = path.join(root, 'tests', 'errors');
    for (const name of fs.readdirSync(dir).filter((f) => f.endsWith('.err'))) {
        for (const line of fs.readFileSync(path.join(dir, name), 'utf8').split(/\r?\n/)) {
            assert.strictEqual(matchRuntime(line), null, `${name}: $rig-runtime takes ${JSON.stringify(line)}`);
        }
    }
});

// --- The libraries: libraries.js -------------------------------------------

// What the Rig Libraries view knows without VS Code: rig.lock read as rig
// reads it, the project a directory is in, the cache and what's in it, the
// view's tree, and the command lines the actions run. extension.js requires
// it; so does this file, with no stand-in needed.
function libraries() {
    return require(path.join(extension, 'libraries.js'));
}

// The repository's locks: every rig.lock the tests use.
function repositoryLocks() {
    return trackedFiles((file) => path.basename(file) === 'rig.lock');
}

// The two of them rig refuses, each with the line and the message it says.
const REFUSED_LOCKS = {
    bad_lock: { line: 1, message: "rig.lock format 2 isn't one this rig reads; it reads 1" },
    bad_dependency: { line: 2, message: "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits" },
};

// Which of REFUSED_LOCKS `lock` is, by its project's directory, or undefined.
function refusedLock(lock) {
    const project = path.basename(path.dirname(lock));
    return path.basename(path.dirname(path.dirname(lock))) === 'projects' ? REFUSED_LOCKS[project] : undefined;
}

// A checksum of 64 `digit`s, so a lock's lines can each have their own.
const sum = (digit) => `sha256-${digit.repeat(64)}`;

// Locks rig refuses, as [text, line, message]: the text as bytes, one
// character each (latin1), the message as rig prints it after the lock's
// path and line, each copied from src/load.cpp. In rig's order of checks,
// for a line and against the earlier lines.
function lockRefusals() {
    const head = '# rig.lock: written by rig get; commit it\nrig.lock 1\n';
    const line = (name, url, tag, checksum, via) => `${name} ${url} ${tag} ${checksum}${via ? ` via ${via}` : ''}\n`;
    const json = line('json', 'https://github.com/o/rig-json', 'v0.1.0', sum('a'));
    const format = "expected 'rig.lock 1', the lock file's format";
    const shape = "expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…'";
    return [
        // The format line.
        ['', 1, format],
        ['# only a comment\n\n   \n# and another\n', 1, format],
        ['rig.lock 1 x\n', 1, format],
        ['rig.lock\n', 1, format],
        ['json https://h/o/rig-json v1 ' + sum('a') + '\n', 1, format],
        ['rig.lock 2\n', 1, "rig.lock format 2 isn't one this rig reads; it reads 1"],
        // The module line.
        [head + 'module\n', 3, "expected 'module NAME'"],
        [head + 'module a b\n', 3, "expected 'module NAME'"],
        [head + 'module shapes # mine\n', 3, "expected 'module NAME'"],
        [head + 'module x-y\n', 3, "'x-y' isn't a module's name"],
        [head + 'module program\n', 3, "'program' isn't a module's name: it names the program's own scope"],
        [head + 'module Preload\n', 3, "'Preload' isn't a name for the project's own module: Preload is always rig's"],
        [head + json + 'module shapes\n', 4, "a module line comes right after 'rig.lock 1'"],
        [head + '# a comment\nmodule shapes\nmodule other\n', 5, "a module line comes right after 'rig.lock 1'"],
        // A dependency line's shape.
        [head + `json https://h/o/rig-json v1 ${sum('a')} extra\n`, 3, shape],
        [head + `json https://h/o/rig-json v1 ${sum('a')} by chess\n`, 3, shape],
        [head + `json https://h/o/rig-json v1 ${sum('a')} via chess extra\n`, 3, shape],
        [head + 'a b c d e f g h\n', 3, shape],
        [head + 'json https://h/o/rig-json v1\n', 3, shape],
        // Its name.
        [head + line('x-y', 'https://h/o/r', 'v1', sum('a')), 3, "'x-y' isn't a module's name"],
        [head + line('_x', 'https://h/o/r', 'v1', sum('a')), 3, "'_x' isn't a module's name"],
        [head + line('1x', 'https://h/o/r', 'v1', sum('a')), 3, "'1x' isn't a module's name"],
        [head + line('a\0b', 'https://h/o/r', 'v1', sum('a')), 3, "'a\\0b' isn't a module's name"],
        [head + line('program', 'https://h/o/r', 'v1', sum('a')), 3, "'program' isn't a module's name: it names the program's own scope"],
        [head + line('Preload', 'https://h/o/r', 'v1', sum('a')), 3, "'Preload' is always rig's, so no dependency can be named so"],
        [head + 'module shapes\n' + line('shapes', 'https://h/o/r', 'v1', sum('a')), 4, "'shapes' is the project's own module, so no dependency can be named so"],
        // Its URL.
        [head + line('json', 'ftp://x', 'v1', sum('a')), 3, "'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs"],
        [head + `json file://x gitea v1 ${sum('a')}\n`, 3, "'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one"],
        // gitea third is the marker only when a checksum is fifth: else
        // it's the tag, and the line is read as one without a marker.
        [head + 'json https://h/o gitea v1 sha256-AB\n', 3, shape],
        [head + 'json https://h/o gitea v1 via a\n', 3, "'v1' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"],
        [head + line('json', 'https://h/\xff', 'v1', sum('a')), 3, "the line's URL isn't UTF-8"],
        [head + line('json', 'https://h/\xc0\xaf', 'v1', sum('a')), 3, "the line's URL isn't UTF-8"],      // overlong
        [head + line('json', 'https://h/\xed\xa0\x80', 'v1', sum('a')), 3, "the line's URL isn't UTF-8"],  // a surrogate
        // Its tag.
        [head + line('json', 'https://h/o', 'v\xff', sum('a')), 3, "the line's tag isn't UTF-8"],
        [head + line('json', 'https://h/o', 'v\xf4\x90\x80\x80', sum('a')), 3, "the line's tag isn't UTF-8"],  // past U+10FFFF
        [head + line('json', 'https://h/o', 'v\xc3', sum('a')), 3, "the line's tag isn't UTF-8"],              // cut short
        [head + line('json', 'https://h/o', 'v\xe0\x80\x80', sum('a')), 3, "the line's tag isn't UTF-8"],      // overlong
        [head + line('json', 'https://h/o', 'v\xf0\x80\x80\x80', sum('a')), 3, "the line's tag isn't UTF-8"],  // overlong
        [head + line('json', 'https://h/o', 'v\xe2\x82X', sum('a')), 3, "the line's tag isn't UTF-8"],          // a bad third byte
        [head + line('json', 'https://h/o', 'v\xf0\x9f\x9aX', sum('a')), 3, "the line's tag isn't UTF-8"],      // a bad fourth byte
        [head + line('json', 'https://h/o', 'a..b', sum('a')), 3, "'a..b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'v1.lock', sum('a')), 3, "'v1.lock' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'x/y.lock/z', sum('a')), 3, "'x/y.lock/z' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'x/.y', sum('a')), 3, "'x/.y' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a@{b', sum('a')), 3, "'a@{b' isn't a tag's name"],
        [head + line('json', 'https://h/o', '@', sum('a')), 3, "'@' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'x/', sum('a')), 3, "'x/' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a\0b', sum('a')), 3, "'a\\0b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a\x7fb', sum('a')), 3, "'a\x7fb' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a\x01b', sum('a')), 3, "'a\x01b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a~b', sum('a')), 3, "'a~b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a^b', sum('a')), 3, "'a^b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a:b', sum('a')), 3, "'a:b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a?b', sum('a')), 3, "'a?b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a*b', sum('a')), 3, "'a*b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a[b', sum('a')), 3, "'a[b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a\\b', sum('a')), 3, "'a\\b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'a//b', sum('a')), 3, "'a//b' isn't a tag's name"],
        [head + line('json', 'https://h/o', '/x', sum('a')), 3, "'/x' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'x.', sum('a')), 3, "'x.' isn't a tag's name"],
        // Its checksum.
        [head + line('json', 'https://h/o', 'v1', sum('A')), 3, `'${sum('A')}' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits`],
        [head + line('json', 'https://h/o', 'v1', 'sha256-AB'), 3, "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"],
        // Its via list.
        [head + line('json', 'https://h/o', 'v1', sum('a'), 'a,,b'), 3, "via's list 'a,,b' has an empty name; its names are joined by ','"],
        [head + line('json', 'https://h/o', 'v1', sum('a'), ',a'), 3, "via's list ',a' has an empty name; its names are joined by ','"],
        [head + line('json', 'https://h/o', 'v1', sum('a'), 'a,'), 3, "via's list 'a,' has an empty name; its names are joined by ','"],
        [head + line('json', 'https://h/o', 'v1', sum('a'), 'a-b'), 3, "'a-b' isn't a module's name"],
        [head + line('json', 'https://h/o', 'v1', sum('a'), 'a,program'), 3, "'program' isn't a module's name: it names the program's own scope"],
        // Against the earlier lines.
        [head + json + line('json', 'https://h/o/other', 'v2', sum('b')), 4, "'json' is in rig.lock twice; it's first at line 3"],
        [head + line('lib', 'https://h/o/a', 'v1', sum('a')) + line('LIB', 'https://h/o/b', 'v1', sum('b')), 4,
            "'LIB' differs from 'lib', at line 3, only in case; names in a lock must differ in more, as Windows holds modules/LIB and modules/lib as one"],
        [head + line('a', 'https://h/o/r', 'v1', sum('a')) + line('b', 'https://h/o/r', 'v1', sum('b')), 4,
            "'b' is https://h/o/r at v1, which is 'a' at line 3; a library has one name in a project"],
        [head + line('a', 'https://h/o/r', 'v1', sum('a')) + line('b', 'https://h/o/s', 'v1', sum('a')), 4,
            "'b' has the files of 'a', at line 3, its checksum the same; a library has one name in a project"],
        // Two mistakes: rig names the one it checks first, so these pin its
        // order.
        [head + json + 'module a b\n', 4, "a module line comes right after 'rig.lock 1'"],
        [head + 'x-y https://h/o v1\n', 3, shape],
        [head + line('x-y', 'ftp://x', 'v1', sum('a')), 3, "'x-y' isn't a module's name"],
        [head + line('Preload', 'https://h/o', 'v1', 'sha256-AB'), 3, "'Preload' is always rig's, so no dependency can be named so"],
        [head + 'module shapes\n' + line('shapes', 'ftp://x', 'v1', sum('a')), 4, "'shapes' is the project's own module, so no dependency can be named so"],
        [head + `json file://\xff gitea v1 ${sum('a')}\n`, 3, "'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one"],
        [head + line('json', 'https://h/\xff', 'v\xff', sum('a')), 3, "the line's URL isn't UTF-8"],
        [head + line('json', 'https://h/o', '\xff..', sum('a')), 3, "the line's tag isn't UTF-8"],
        [head + line('json', 'https://h/o', 'v\xff', sum('a'), 'a-b'), 3, "the line's tag isn't UTF-8"],
        [head + line('json', 'https://h/o', 'a..b', 'sha256-AB'), 3, "'a..b' isn't a tag's name"],
        [head + line('json', 'https://h/o', 'v1', 'sha256-AB', 'a,,b'), 3, "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"],
        [head + line('json', 'https://h/o', 'v1', sum('a'), 'a-b,,c'), 3, "'a-b' isn't a module's name"],
        [head + json + json, 4, "'json' is in rig.lock twice; it's first at line 3"],
        [head + line('lib', 'https://h/o/a', 'v1', sum('a')) + line('LIB', 'https://h/o/a', 'v1', sum('a')), 4,
            "'LIB' differs from 'lib', at line 3, only in case; names in a lock must differ in more, as Windows holds modules/LIB and modules/lib as one"],
        [head + line('a', 'https://h/o/r', 'v1', sum('a')) + line('b', 'https://h/o/r', 'v1', sum('a')), 4,
            "'b' is https://h/o/r at v1, which is 'a' at line 3; a library has one name in a project"],
        // The earlier lines in order, each with every check: the first
        // line's library before the second line's name.
        [head + line('a', 'https://h/o/r', 'v1', sum('a')) + line('b', 'https://h/o/s', 'v1', sum('b')) +
            line('b', 'https://h/o/r', 'v1', sum('c')), 5,
            "'b' is https://h/o/r at v1, which is 'a' at line 3; a library has one name in a project"],
    ];
}

// Locks rig reads, as [text, parsed]: the text as bytes, as above, and
// parseLock's answer. A line's words are separated by spaces, tabs and CRs,
// anywhere; a BOM first is skipped; lines may come in any order.
function lockAcceptances() {
    const json = (more) => ({ name: 'json', url: 'https://h/o/rig-json', gitea: false, tag: 'v1', checksum: sum('a'), via: [], line: 2, ...more });
    const one = (more) => ({ ownModule: null, dependencies: [json(more)] });
    return [
        [`rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n`, one()],
        [`\xef\xbb\xbfrig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n`, one()],
        [`rig.lock 1\r\njson https://h/o/rig-json v1 ${sum('a')}\r\n`, one()],
        [`rig.lock\r1\njson\rhttps://h/o/rig-json\rv1\r${sum('a')}\n`, one()],
        [`\trig.lock\t1\njson\thttps://h/o/rig-json \t v1\t${sum('a')}\t`, one()],
        [`rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}`, one()],
        [`rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')} via a,b`, one({ via: ['a', 'b'] })],
        // gitea is the marker only when a tag and a checksum follow it.
        [`rig.lock 1\njson https://h/o/rig-json gitea ${sum('a')}\n`, one({ tag: 'gitea' })],
        [`rig.lock 1\njson https://h/o/rig-json gitea v1 ${sum('a')}\n`, one({ gitea: true })],
        [`rig.lock 1\njson https://h/o/rig-json gitea v1 ${sum('a')} via a\n`, one({ gitea: true, via: ['a'] })],
        // A library may be named module: its line is a dependency's, with
        // the gitea marker or without.
        [`rig.lock 1\nmodule https://h/o/rig-module v1 ${sum('a')}\n`,
            { ownModule: null, dependencies: [json({ name: 'module', url: 'https://h/o/rig-module' })] }],
        [`rig.lock 1\nmodule https://h/o/rig-module gitea v1 ${sum('a')}\n`,
            { ownModule: null, dependencies: [json({ name: 'module', url: 'https://h/o/rig-module', gitea: true })] }],
        // Comments and blank lines count as lines; the own module, then the
        // dependencies in the order they're written.
        [`# x\nrig.lock 1\n#y\nmodule shapes\n\nz https://h/o/z v2 ${sum('b')} via a\n# z\na https://h/o/a v1 ${sum('a')}\n`, {
            ownModule: 'shapes',
            dependencies: [
                { name: 'z', url: 'https://h/o/z', gitea: false, tag: 'v2', checksum: sum('b'), via: ['a'], line: 6 },
                { name: 'a', url: 'https://h/o/a', gitea: false, tag: 'v1', checksum: sum('a'), via: [], line: 8 },
            ],
        }],
        // A lock with no line but its format's names no library.
        ['rig.lock 1\n', { ownModule: null, dependencies: [] }],
        // Its strings are UTF-8, of 2, 3 and 4 bytes a character, decoded
        // for showing.
        [`rig.lock 1\njson https://h/\xc3\xa9 caf\xc3\xa9 ${sum('a')}\n`, one({ url: 'https://h/é', tag: 'café' })],
        [`rig.lock 1\njson https://h/o/rig-json v1-\xe2\x82\xac ${sum('a')}\n`, one({ tag: 'v1-€' })],
        [`rig.lock 1\njson https://h/o/rig-json v1-\xf0\x9f\x9a\x80 ${sum('a')}\n`, one({ tag: 'v1-🚀' })],
        // A tag may hold a '/' between segments, an '@' not before a '{',
        // and dots but at the start of a segment or the end of the tag.
        [`rig.lock 1\njson https://h/o/rig-json release/1.0 ${sum('a')}\n`, one({ tag: 'release/1.0' })],
        [`rig.lock 1\njson https://h/o/rig-json a@b ${sum('a')}\n`, one({ tag: 'a@b' })],
        [`rig.lock 1\njson https://h/o/rig-json a./b ${sum('a')}\n`, one({ tag: 'a./b' })],
        [`rig.lock 1\njson https://h/o/rig-json v1.0-rc.1 ${sum('a')}\n`, one({ tag: 'v1.0-rc.1' })],
    ];
}

check('the lock parser reads every lock of the repository as rig does', () => {
    const { parseLock } = libraries();
    // 26 when this was written; more may come, none should go unseen.
    const locks = repositoryLocks();
    assert.ok(locks.length >= 26, `only ${locks.length} locks found`);
    let refusedCount = 0;
    for (const lock of locks) {
        const parsed = parseLock(fs.readFileSync(lock));
        const refused = refusedLock(lock);
        if (refused) {
            assert.deepStrictEqual(parsed, { error: refused }, lock);
            refusedCount++;
        } else {
            assert.ok(!parsed.error, `${lock}:${parsed.error && parsed.error.line}: ${parsed.error && parsed.error.message}`);
        }
    }
    assert.strictEqual(refusedCount, Object.keys(REFUSED_LOCKS).length, 'a lock rig refuses went unfound');
    const via = parseLock(fs.readFileSync(path.join(root, 'tests', 'projects', 'via_dependencies', 'rig.lock')));
    assert.strictEqual(via.ownModule, null);
    assert.deepStrictEqual(via.dependencies.map((d) => [d.name, d.via]), [['bytes', ['json']], ['json', []], ['sneaky', []], ['utf8', ['json']]]);
    assert.deepStrictEqual(via.dependencies[1], {
        name: 'json',
        url: 'file://../../../.build/tests/archives/json',
        gitea: false,
        tag: 'v0.1.0',
        checksum: 'sha256-11aa08ac0df0889aca8a2dcbd2ee06341ef20136cabd5f0bc4c9dd97b3287dcb',
        via: [],
        line: 4,
    });
    const own = parseLock(fs.readFileSync(path.join(root, 'tests', 'projects', 'own_module', 'rig.lock')));
    assert.deepStrictEqual(own, { ownModule: 'shapes', dependencies: [] });
});

check('the lock parser refuses what rig refuses, with rig\'s message', () => {
    const { parseLock } = libraries();
    for (const [text, line, message] of lockRefusals()) {
        assert.deepStrictEqual(parseLock(Buffer.from(text, 'latin1')), { error: { line, message } }, JSON.stringify(text));
    }

    // And what it reads, as rig reads it.
    for (const [text, parsed] of lockAcceptances()) {
        assert.deepStrictEqual(parseLock(Buffer.from(text, 'latin1')), parsed, JSON.stringify(text));
    }
});

// The parser against the real rig: each lock, written into a project of
// its own, is read by rig check, which reads the project's lock before
// anything else, with a main file given on standard input that imports
// nothing, so no library need be in the cache, which is an empty one of
// the check's own. Where the parser reads the lock, rig checks the program
// and says nothing; where it refuses it, rig refuses it at the same line
// with the same message.
check('the lock parser and rig agree on every lock', () => {
    const rig = realRig();
    const { parseLock } = libraries();
    withScratch((dir) => {
        const project = path.join(dir, 'project');
        const cache = path.join(dir, 'cache');
        fs.mkdirSync(project);
        fs.mkdirSync(cache);
        const lock = path.join(project, 'rig.lock');
        const texts = [
            ...repositoryLocks().map((file) => [file, fs.readFileSync(file)]),
            ...lockRefusals().map(([text]) => [JSON.stringify(text), Buffer.from(text, 'latin1')]),
            ...lockAcceptances().map(([text]) => [JSON.stringify(text), Buffer.from(text, 'latin1')]),
        ];
        for (const [what, bytes] of texts) {
            fs.writeFileSync(lock, bytes);
            const result = require('child_process').spawnSync(rig, ['check', path.join(project, 'libraries-view.rig'), '--stdin'], {
                cwd: project,
                input: 'main :: () {}\n',
                env: { ...process.env, RIG_CACHE: cache },
                encoding: 'utf8',
            });
            assert.ok(!result.error, `${what}: ${result.error}`);
            const stderr = result.stderr.replace(/\r\n/g, '\n');
            const parsed = parseLock(bytes);
            if (parsed.error) {
                assert.strictEqual(stderr, `rig: error: ${lock}:${parsed.error.line}: ${parsed.error.message}\n`, what);
                assert.strictEqual(result.status, 1, what);
            } else {
                assert.strictEqual(stderr, '', what);
                assert.strictEqual(result.status, 0, `${what}: ${stderr}`);
            }
        }
    });
});

check('readLock says why a lock can\'t be read', () => {
    const { readLock } = libraries();
    withScratch((dir) => {
        // Node's reason alone, which is libuv's and the same on every
        // system, without the code, the call and the path Node adds.
        const lock = path.join(dir, 'rig.lock');
        assert.deepStrictEqual(readLock(lock), { error: { line: 0, message: `cannot read '${lock}': no such file or directory` } });
        const directory = path.join(dir, 'directory');
        fs.mkdirSync(directory);
        assert.deepStrictEqual(readLock(directory),
            { error: { line: 0, message: `cannot read '${directory}': illegal operation on a directory` } });
        fs.writeFileSync(lock, 'rig.lock 1\nmodule shapes\n');
        assert.deepStrictEqual(readLock(lock), { ownModule: 'shapes', dependencies: [] });

        // One too big for a string, past about 512 MiB, which Node reads
        // but can't decode, as it would a lock past 2 GiB, which it can't
        // read: said, never thrown. A stand-in for the bytes throws as
        // Node's Buffer does, so no such file need be written.
        const tooLong = Object.assign(new Error('Cannot create a string longer than 0x1fffffe8 characters'), { code: 'ERR_STRING_TOO_LONG' });
        const tooLarge = Object.assign(new RangeError('File size (2147483648) is greater than 2 GiB'), { code: 'ERR_FS_FILE_TOO_LARGE' });
        const bigLock = { error: { line: 0, message: `cannot read '${lock}': it's too big for the Libraries view to read` } };
        withBigLocks(() => tooLong, () => assert.deepStrictEqual(readLock(lock), bigLock));
        withBigLocks(() => { throw tooLarge; }, () => assert.deepStrictEqual(readLock(lock), bigLock));
    });
});

// Runs `fn`, and waits for it when it's async, while fs.readFileSync calls
// `read` for every file named rig.lock: `read` throws what reading such a
// file throws, or returns the error decoding its bytes throws, which the
// bytes read then throw from toString, as a Buffer too big for a string
// does.
function withBigLocks(read, fn) {
    const readFileSync = fs.readFileSync;
    fs.readFileSync = function (file, ...rest) {
        if (path.basename(String(file)) !== 'rig.lock') return readFileSync.call(this, file, ...rest);
        const error = read();
        return {
            toString() {
                throw error;
            },
        };
    };
    const restore = () => {
        fs.readFileSync = readFileSync;
    };
    let result;
    try {
        result = fn();
    } catch (e) {
        restore();
        throw e;
    }
    if (result && typeof result.then === 'function') return result.finally(restore);
    restore();
    return result;
}

// Makes the directories and files `tree` names under `dir`: a string is a
// file's text, an object a directory's entries.
function makeTree(dir, tree) {
    for (const [name, entry] of Object.entries(tree)) {
        const at = path.join(dir, name);
        if (typeof entry === 'string') {
            fs.writeFileSync(at, entry);
        } else {
            fs.mkdirSync(at, { recursive: true });
            makeTree(at, entry);
        }
    }
}

// Two paths name the same file whatever their case on Windows, whose file
// names ignore it, and only there; a relative one is from the current
// directory.
check('samePath ignores case on Windows only', () => {
    const { samePath } = libraries();
    const file = path.resolve('w', 'hello.rig');
    assert.strictEqual(samePath(file, file), true);
    assert.strictEqual(samePath(file, path.join('w', 'x', '..', 'hello.rig')), true);
    assert.strictEqual(samePath(file, file.toUpperCase()), process.platform === 'win32');
    assert.strictEqual(samePath(file, path.resolve('w', 'other.rig')), false);
});

// rig writes its object files to .build, and this repository's tests write
// projects of their own there, locks and .rig files among them: none of
// them is a file being edited.
check('searchable leaves out what is under a .build directory', () => {
    const { searchable } = libraries();
    for (const relative of ['a.rig', 'sub/a.rig', '.builder/a.rig', '.build']) {
        assert.strictEqual(searchable(relative), true, relative);
    }
    for (const relative of ['.build/a.rig', 'x/.build/y/a.rig', 'x\\.build\\a.rig']) {
        assert.strictEqual(searchable(relative), false, relative);
    }
});

check('findProject finds the nearest rig.lock at or above a directory', () => {
    const { findProject } = libraries();
    withScratch((dir) => {
        makeTree(dir, { p: { 'rig.lock': 'rig.lock 1\n', a: { b: {} }, c: { 'rig.lock': {}, d: {} } }, q: {} });
        const p = path.join(dir, 'p');
        const lock = path.join(p, 'rig.lock');
        assert.deepStrictEqual(findProject(p), { directory: p, lock });
        assert.deepStrictEqual(findProject(path.join(p, 'a', 'b')), { directory: p, lock });
        // A directory named rig.lock is no lock.
        assert.deepStrictEqual(findProject(path.join(p, 'c', 'd')), { directory: p, lock });
        assert.deepStrictEqual(findProject(path.join(p, 'c')), { directory: p, lock });
        // None up to the root (unless the temporary directory is in a
        // project, which it isn't meant to be).
        assert.strictEqual(findProject(path.join(dir, 'q')), null);
    });
});

check('shownProjects shows the active file\'s project, then each folder\'s', () => {
    const { shownProjects } = libraries();
    withScratch((dir) => {
        makeTree(dir, {
            plain: { 'a.rig': '' },
            nested: { 'rig.lock': 'rig.lock 1\n', 'top.rig': '', src: { 'rig.lock': 'rig.lock 1\n', 'main.rig': '' }, inner: {} },
            bare: { 'b.rig': '', other: { 'rig.lock': 'rig.lock 1\n', 'main.rig': '' } },
            outside: { 'rig.lock': 'rig.lock 1\n', 'o.rig': '' },
            loose: { 'l.rig': '' },
        });
        const at = (...names) => path.join(dir, ...names);
        const plain = at('plain');
        const nested = at('nested');
        const bare = at('bare');
        // A folder with no lock: the folder itself, with none.
        assert.deepStrictEqual(shownProjects({ folders: [plain] }), [{ directory: plain, lock: null, folder: plain }]);
        assert.deepStrictEqual(shownProjects({ folders: [plain], activeFile: at('plain', 'a.rig') }), [{ directory: plain, lock: null, folder: plain }]);
        // The active file's project, nearer than the folder's: that one alone,
        // as the folder holds the active file.
        const src = { directory: at('nested', 'src'), lock: at('nested', 'src', 'rig.lock'), folder: nested };
        assert.deepStrictEqual(shownProjects({ folders: [nested], activeFile: at('nested', 'src', 'main.rig') }), [src]);
        // Elsewhere in the folder: the folder's.
        const top = { directory: nested, lock: at('nested', 'rig.lock'), folder: nested };
        assert.deepStrictEqual(shownProjects({ folders: [nested], activeFile: at('nested', 'top.rig') }), [top]);
        assert.deepStrictEqual(shownProjects({ folders: [nested] }), [top]);
        // A folder with no lock of its own, whose active file is in a
        // project below it: that project alone, else the folder.
        const other = { directory: at('bare', 'other'), lock: at('bare', 'other', 'rig.lock'), folder: bare };
        assert.deepStrictEqual(shownProjects({ folders: [bare], activeFile: at('bare', 'other', 'main.rig') }), [other]);
        assert.deepStrictEqual(shownProjects({ folders: [bare], activeFile: at('bare', 'b.rig') }), [{ directory: bare, lock: null, folder: bare }]);
        // Two folders in one project: shown once.
        assert.deepStrictEqual(shownProjects({ folders: [nested, at('nested', 'inner')] }), [top]);
        assert.deepStrictEqual(shownProjects({ folders: [at('nested', 'inner'), nested] }), [{ ...top, folder: at('nested', 'inner') }]);
        // On Windows, whose file names ignore case, though their paths are
        // written in another case.
        if (process.platform === 'win32') {
            assert.deepStrictEqual(shownProjects({ folders: [nested, at('NESTED', 'inner')] }), [top]);
            assert.deepStrictEqual(shownProjects({ folders: [at('NESTED', 'inner')], activeFile: at('nested', 'top.rig') }),
                [{ ...top, folder: at('NESTED', 'inner') }]);
        }
        // An active file in two folders, one in the other: its project's
        // folder is the inner one, whichever comes first.
        const srcFolder = { ...src, folder: at('nested', 'src') };
        assert.deepStrictEqual(shownProjects({ folders: [nested, at('nested', 'src')], activeFile: at('nested', 'src', 'main.rig') }), [srcFolder]);
        assert.deepStrictEqual(shownProjects({ folders: [at('nested', 'src'), nested], activeFile: at('nested', 'src', 'main.rig') }), [srcFolder]);
        // An active file outside every folder, in a folder's project: that
        // project once, with the folder that leads to it.
        assert.deepStrictEqual(shownProjects({ folders: [at('nested', 'inner')], activeFile: at('nested', 'top.rig') }),
            [{ ...top, folder: at('nested', 'inner') }]);
        // Two folders, two projects.
        assert.deepStrictEqual(shownProjects({ folders: [plain, nested] }), [{ directory: plain, lock: null, folder: plain }, top]);
        // An active file outside every folder, under a lock: its project
        // first, with no folder, then the folders'.
        assert.deepStrictEqual(shownProjects({ folders: [plain], activeFile: at('outside', 'o.rig') }), [
            { directory: at('outside'), lock: at('outside', 'rig.lock') },
            { directory: plain, lock: null, folder: plain },
        ]);
        // Under no lock: not shown.
        assert.deepStrictEqual(shownProjects({ folders: [plain], activeFile: at('loose', 'l.rig') }), [{ directory: plain, lock: null, folder: plain }]);
        // No folder, no active project: nothing.
        assert.deepStrictEqual(shownProjects({ folders: [] }), []);
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: at('loose', 'l.rig') }), []);
        // A library's tree in the cache has a lock of its own, but is no
        // project: an active file there is as one under no lock.
        const tree = at('cache', sum('a'));
        makeTree(dir, { cache: { [sum('a')]: { 'rig.lock': 'rig.lock 1\n', 'module.rig': '' } } });
        const inTree = path.join(tree, 'module.rig');
        assert.deepStrictEqual(shownProjects({ folders: [plain], activeFile: inTree, cache: at('cache') }),
            [{ directory: plain, lock: null, folder: plain }]);
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: inTree, cache: at('cache') }), []);
        if (process.platform === 'win32') {
            assert.deepStrictEqual(shownProjects({ folders: [], activeFile: inTree, cache: at('CACHE') }), []);
        }
        // Another cache leaves it a project.
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: inTree, cache: at('other-cache') }),
            [{ directory: tree, lock: path.join(tree, 'rig.lock') }]);
    });
});

// A workspace folder opened on the cache, or on a library's tree there, to
// read a library's sources, is no project either: not one with the tree's
// lock, nor one with no lock, where Add Library would make CACHE/rig.lock.
// Nor is an active file in it, though the folder holds it.
check('shownProjects shows no project for a folder in the cache', () => {
    const { shownProjects } = libraries();
    withScratch((dir) => {
        const at = (...names) => path.join(dir, ...names);
        makeTree(dir, {
            cache: { [sum('a')]: { 'rig.lock': 'rig.lock 1\n', 'module.rig': '', src: {} } },
            plain: {},
        });
        const cache = at('cache');
        const tree = at('cache', sum('a'));
        const plain = { directory: at('plain'), lock: null, folder: at('plain') };
        for (const folder of [tree, cache, path.join(tree, 'src')]) {
            assert.deepStrictEqual(shownProjects({ folders: [folder], cache }), [], folder);
            assert.deepStrictEqual(shownProjects({ folders: [folder], activeFile: path.join(tree, 'module.rig'), cache }), [], folder);
            // The other folders are shown as ever.
            assert.deepStrictEqual(shownProjects({ folders: [folder, at('plain')], cache }), [plain], folder);
        }
        if (process.platform === 'win32') {
            assert.deepStrictEqual(shownProjects({ folders: [tree], cache: at('CACHE') }), []);
            assert.deepStrictEqual(shownProjects({ folders: [cache], cache: at('CACHE') }), []);
        }
        // With no cache, the tree is a project like any other.
        assert.deepStrictEqual(shownProjects({ folders: [tree] }), [{ directory: tree, lock: path.join(tree, 'rig.lock'), folder: tree }]);
    });
});

// rig vendor copies a library's whole tree, its rig.lock too, into
// PROJECT/modules/NAME, with its marker, .rig-vendor (spec 10.9). Rig takes
// that lock for the project of a file there; the view doesn't, as rig get
// or rig remove there would edit the copy, which rig vendor then refuses to
// replace. The project is the one the copy is in, found from above it.
check('shownProjects passes over a library rig vendor copied', () => {
    const { shownProjects } = libraries();
    withScratch((dir) => {
        const at = (...names) => path.join(dir, ...names);
        const marker = `# made by rig vendor; json https://h/o/rig-json v1 ${sum('a')}\n`;
        makeTree(dir, {
            p: {
                'rig.lock': `rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n`,
                'main.rig': '',
                modules: {
                    json: { 'rig.lock': 'rig.lock 1\n', '.rig-vendor': marker, 'module.rig': '', tests: { 'rig.lock': 'rig.lock 1\n', 't.rig': '' } },
                    // A module of the project's own, with no marker, which
                    // may be a project of its own.
                    mine: { 'rig.lock': 'rig.lock 1\n', 'module.rig': '' },
                },
            },
            // A copy moved out of its project: in no project at all.
            loose: { 'rig.lock': 'rig.lock 1\n', '.rig-vendor': marker, 'module.rig': '' },
        });
        const p = { directory: at('p'), lock: at('p', 'rig.lock') };
        const json = at('p', 'modules', 'json');
        // An active file in the copy, or in a project inside it: the project.
        assert.deepStrictEqual(shownProjects({ folders: [at('p')], activeFile: path.join(json, 'module.rig') }), [{ ...p, folder: at('p') }]);
        assert.deepStrictEqual(shownProjects({ folders: [at('p')], activeFile: path.join(json, 'tests', 't.rig') }), [{ ...p, folder: at('p') }]);
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: path.join(json, 'module.rig') }), [p]);
        // A folder opened on the copy: the project it's in.
        assert.deepStrictEqual(shownProjects({ folders: [json] }), [{ ...p, folder: json }]);
        // A module of the project's own is no copy.
        const mine = at('p', 'modules', 'mine');
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: path.join(mine, 'module.rig') }),
            [{ directory: mine, lock: path.join(mine, 'rig.lock') }]);
        // A copy in no project: nothing, not even a folder with no lock,
        // where Add Library would make a lock in the copy.
        assert.deepStrictEqual(shownProjects({ folders: [], activeFile: at('loose', 'module.rig') }), []);
        assert.deepStrictEqual(shownProjects({ folders: [at('loose')] }), []);
        // Anything at the marker's name is one, as rig takes it: a link to
        // nothing too, which is looked at, not followed. (Where no link can
        // be made, Windows without the privilege, that's left unchecked.)
        makeTree(dir, { p: { modules: { linked: { 'rig.lock': 'rig.lock 1\n', 'module.rig': '' } } } });
        const linked = at('p', 'modules', 'linked');
        let made = true;
        try {
            fs.symlinkSync(at('nowhere'), path.join(linked, '.rig-vendor'), 'file');
        } catch {
            made = false;
        }
        if (made) assert.deepStrictEqual(shownProjects({ folders: [], activeFile: path.join(linked, 'module.rig') }), [p]);
    });
});

// Rig's rules for where the cache is (src/cache.cpp), by each system's,
// whichever this runs on: the paths are made with that system's path
// module, as the extension makes them.
check('cacheDirectory follows rig\'s rules on both systems', () => {
    const { cacheDirectory } = libraries();
    const windows = (env) => cacheDirectory(env, 'win32');
    const linux = (env) => cacheDirectory(env, 'linux');
    const noWindowsCache = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
    const noLinuxCache = "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set";

    // RIG_CACHE, which must be absolute, before anything else.
    assert.deepStrictEqual(windows({ RIG_CACHE: 'C:\\c', LOCALAPPDATA: 'C:\\L' }), { directory: 'C:\\c' });
    assert.deepStrictEqual(windows({ RIG_CACHE: 'C:/c/' }), { directory: 'C:\\c' });
    // A share's root keeps its separator, as Node writes one.
    assert.deepStrictEqual(windows({ RIG_CACHE: '\\\\srv\\c' }), { directory: '\\\\srv\\c\\' });
    assert.deepStrictEqual(windows({ RIG_CACHE: 'c', LOCALAPPDATA: 'C:\\L' }), { error: 'RIG_CACHE must be an absolute path, as in C:\\rig-cache' });
    assert.deepStrictEqual(windows({ RIG_CACHE: '\\c' }), { error: 'RIG_CACHE must be an absolute path, as in C:\\rig-cache' });
    assert.deepStrictEqual(windows({ RIG_CACHE: 'C:c' }), { error: 'RIG_CACHE must be an absolute path, as in C:\\rig-cache' });
    assert.deepStrictEqual(linux({ RIG_CACHE: '/c', XDG_CACHE_HOME: '/x' }), { directory: '/c' });
    assert.deepStrictEqual(linux({ RIG_CACHE: 'c', HOME: '/h' }), { error: 'RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache' });
    // Then LOCALAPPDATA's, on Windows; one that isn't absolute isn't set.
    assert.deepStrictEqual(windows({ LOCALAPPDATA: 'C:\\L' }), { directory: 'C:\\L\\rig\\cache' });
    assert.deepStrictEqual(windows({ LOCALAPPDATA: 'L' }), { error: noWindowsCache });
    assert.deepStrictEqual(windows({ XDG_CACHE_HOME: 'C:\\x', HOME: 'C:\\h' }), { error: noWindowsCache });
    assert.deepStrictEqual(windows({}), { error: noWindowsCache });
    // Or XDG_CACHE_HOME's, then HOME's, on Linux.
    assert.deepStrictEqual(linux({ XDG_CACHE_HOME: '/x', HOME: '/h' }), { directory: '/x/rig' });
    assert.deepStrictEqual(linux({ XDG_CACHE_HOME: 'x', HOME: '/h' }), { directory: '/h/.cache/rig' });
    assert.deepStrictEqual(linux({ HOME: '/h/' }), { directory: '/h/.cache/rig' });
    assert.deepStrictEqual(linux({ HOME: 'h', LOCALAPPDATA: 'C:\\L' }), { error: noLinuxCache });
    assert.deepStrictEqual(linux({}), { error: noLinuxCache });
    // A variable set to nothing is one that isn't set.
    assert.deepStrictEqual(windows({ RIG_CACHE: '', LOCALAPPDATA: 'C:\\L' }), { directory: 'C:\\L\\rig\\cache' });
    assert.deepStrictEqual(linux({ RIG_CACHE: '', XDG_CACHE_HOME: '', HOME: '/h' }), { directory: '/h/.cache/rig' });
});

// Makes a link at `link` to the directory `target`: a symbolic link, or a
// junction on Windows, where a symbolic link may need a privilege the user
// hasn't. False when neither can be made.
function makeDirectoryLink(target, link) {
    for (const type of process.platform === 'win32' ? ['dir', 'junction'] : ['dir']) {
        try {
            fs.symlinkSync(target, link, type);
            return true;
        } catch (e) {
            // Try the next kind.
        }
    }
    return false;
}

check('treeState tells a tree from a missing one and a file', () => {
    const { treeState } = libraries();
    withScratch((dir) => {
        const cache = { directory: dir };
        const at = (digit) => path.join(dir, sum(digit));
        fs.mkdirSync(at('a'));
        fs.writeFileSync(path.join(at('a'), 'module.rig'), '');
        fs.writeFileSync(at('b'), '');
        assert.deepStrictEqual(treeState(cache, sum('a')), { state: 'present', path: at('a') });
        assert.deepStrictEqual(treeState(cache, sum('c')), {
            state: 'missing',
            path: at('c'),
            reason: `isn't in the cache, at ${at('c')}: Fetch Libraries (the view's refresh button) puts it there`,
        });
        assert.deepStrictEqual(treeState(cache, sum('b')), {
            state: 'notDirectory',
            path: at('b'),
            reason: `isn't a directory in the cache, at ${at('b')}; delete it and run rig fetch`,
        });
        const cacheError = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
        assert.deepStrictEqual(treeState({ error: cacheError }, sum('a')), { state: 'noCache', reason: cacheError });
        // A tree with no module.rig at its top, emptied by hand say, which
        // a build refuses, and which rig fetch leaves as it is, a directory
        // being there.
        fs.mkdirSync(at('e'));
        fs.mkdirSync(path.join(at('e'), 'src'));
        fs.writeFileSync(path.join(at('e'), 'src', 'module.rig'), '');
        assert.deepStrictEqual(treeState(cache, sum('e')), {
            state: 'noModule',
            path: at('e'),
            reason: `has no module.rig in the cache, at ${at('e')}; delete it and run rig fetch`,
        });
    });
});

// A link to a tree is never followed, by rig or here.
check('treeState tells a link in the cache from a tree', () => {
    const { treeState } = libraries();
    withScratch((dir) => {
        const at = (digit) => path.join(dir, sum(digit));
        fs.mkdirSync(at('a'));
        fs.writeFileSync(path.join(at('a'), 'module.rig'), '');
        if (!makeDirectoryLink(at('a'), at('d'))) throw new Skipped('no link could be made here');
        assert.deepStrictEqual(treeState({ directory: dir }, sum('d')), {
            state: 'link',
            path: at('d'),
            reason: `is a link in the cache, at ${at('d')}; delete it and run rig fetch`,
        });
    });
});

check('libraryTree puts each via library under every direct library that needs it', () => {
    const { parseLock, libraryTree } = libraries();
    withScratch((dir) => {
        const sums = { json: sum('1'), chess: sum('2'), utf8: sum('3'), bytes: sum('4'), orphan: sum('5'), half: sum('6'), Zed: sum('7') };
        const parsed = parseLock(Buffer.from([
            'rig.lock 1',
            'module shapes',
            `utf8 https://h/o/rig-utf8 v1.2.0 ${sums.utf8} via chess,json`,
            `json https://h/o/rig-json v0.1.0 ${sums.json}`,
            `orphan https://h/o/rig-orphan v1 ${sums.orphan} via gone`,
            `chess https://h/o/rig-chess v1.1.0 ${sums.chess}`,
            `bytes https://h/o/rig-bytes v1.0.0 ${sums.bytes} via json`,
            `half https://h/o/rig-half v1 ${sums.half} via json,gone`,
            `Zed https://h/o/rig-zed v1 ${sums.Zed}`,
            '',
        ].join('\n')));
        assert.ok(!parsed.error, parsed.error && parsed.error.message);
        makeTree(dir, { [sums.json]: { 'module.rig': '' } });
        const cache = { directory: dir };
        const named = (name) => parsed.dependencies.find((d) => d.name === name);
        const library = (name, direct, children = []) => {
            const state = name === 'json'
                ? { state: 'present', path: path.join(dir, sums.json) }
                : {
                    state: 'missing',
                    path: path.join(dir, sums[name]),
                    reason: `isn't in the cache, at ${path.join(dir, sums[name])}: Fetch Libraries (the view's refresh button) puts it there`,
                };
            return { kind: 'library', direct, dependency: named(name), state, children };
        };
        // By the names' bytes, so Zed before chess; half, which one direct
        // library needs, is under it and nowhere else.
        assert.deepStrictEqual(libraryTree(parsed, cache), [
            { kind: 'module', name: 'shapes' },
            library('Zed', true),
            library('chess', true, [library('utf8', false)]),
            library('json', true, [library('bytes', false), library('half', false), library('utf8', false)]),
            library('orphan', false),
        ]);

        // A lock that names nothing, a refused one, and no cache.
        assert.deepStrictEqual(libraryTree(parseLock(Buffer.from('rig.lock 1\n')), cache), [{ kind: 'empty' }]);
        assert.deepStrictEqual(libraryTree(parseLock(Buffer.from('rig.lock 1\nmodule shapes\n')), cache), [{ kind: 'module', name: 'shapes' }]);
        assert.deepStrictEqual(libraryTree(parseLock(Buffer.from('rig.lock 2\n')), cache),
            [{ kind: 'error', line: 1, message: "rig.lock format 2 isn't one this rig reads; it reads 1" }]);
        const noCache = libraryTree(parsed, { error: 'no cache' });
        const states = [];
        const walk = (nodes) => nodes.forEach((n) => {
            if (n.kind === 'library') {
                states.push(n.state);
                walk(n.children);
            }
        });
        walk(noCache);
        assert.strictEqual(states.length, 8);
        for (const state of states) assert.deepStrictEqual(state, { state: 'noCache', reason: 'no cache' });
    });
});

check('the actions\' command lines and checks', () => {
    const { getArgs, removeArgs, fetchArgs, validateTarget, validateName, rigError } = libraries();
    assert.deepStrictEqual(getArgs('file://x@v1'), ['get', 'file://x@v1']);
    assert.deepStrictEqual(getArgs('file://x@v1', ''), ['get', 'file://x@v1']);
    assert.deepStrictEqual(getArgs('file://x@v1', 'j'), ['get', 'file://x@v1', 'as', 'j']);
    assert.deepStrictEqual(removeArgs('json'), ['remove', 'json']);
    assert.deepStrictEqual(fetchArgs(), ['fetch']);

    // rig get's own messages, for what it would refuse before anything else.
    const noTag = (text) => `'${text}' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`;
    assert.strictEqual(validateTarget('file://vendor/rig-json'), noTag('file://vendor/rig-json'));
    assert.strictEqual(validateTarget('file://x@'), noTag('file://x@'));
    assert.strictEqual(validateTarget(''), noTag(''));
    assert.strictEqual(validateTarget('ftp://x@v1'), "'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs");
    assert.strictEqual(validateTarget('x@v1'), "'x' isn't a URL rig fetches from; it takes https:// and file:// URLs");
    assert.strictEqual(validateTarget('file://my dir/rig-x@v1'), undefined);
    assert.strictEqual(validateTarget('https://github.com/o/rig-x@release/1.0'), undefined);
    // The last '@' ends the URL, which may hold one too. Split at the
    // first '@', the second would name a tag, and the third's URL would
    // be 'ftp://u'.
    assert.strictEqual(validateTarget('https://user@host/o/rig-x@v1'), undefined);
    assert.strictEqual(validateTarget('https://u@h/o/rig-x@'), noTag('https://u@h/o/rig-x@'));
    assert.strictEqual(validateTarget('ftp://u@h/x@v1'), "'ftp://u@h/x' isn't a URL rig fetches from; it takes https:// and file:// URLs");

    assert.strictEqual(validateName(''), undefined);
    assert.strictEqual(validateName('json'), undefined);
    assert.strictEqual(validateName('Basic'), undefined);
    assert.strictEqual(validateName('x-y'), "'x-y' isn't a module's name");
    assert.strictEqual(validateName('1x'), "'1x' isn't a module's name");
    assert.strictEqual(validateName('program'), "'program' isn't a module's name: it names the program's own scope");
    assert.strictEqual(validateName('Preload'), "'Preload' is always rig's; choose another name");

    assert.strictEqual(rigError("rig: error: first\r\nnote\r\nrig: error: 'x' (v1): cannot read 'X': no such file\r\n"), "'x' (v1): cannot read 'X': no such file");
    assert.strictEqual(rigError('rig: error: only\n'), 'only');
    assert.strictEqual(rigError('usage: rig get URL@TAG [as NAME]\n'), undefined);
    assert.strictEqual(rigError(''), undefined);
    // A line quoted under another, indented, isn't rig's.
    assert.strictEqual(rigError('rig: error: mine\n    rig: error: quoted\n'), 'mine');
});

// --- Snippets --------------------------------------------------------------

// A snippet's body is a string or an array of lines; either way, its text.
function snippetText(snippet) {
    return Array.isArray(snippet.body) ? snippet.body.join('\n') : snippet.body;
}

check('package.json contributes the snippets for Rig', () => {
    const snippets = readJson('package.json').contributes.snippets || [];
    assert.deepStrictEqual(snippets, [{ language: 'rig', path: './snippets/rig.json' }]);
});

// The prefixes are what's typed; the bodies follow the language's syntax
// (spec 6.1 and 6.7), with the placeholders in the order Tab visits them
// and the defaults it offers. A change to a snippet changes this table too.
check('the snippets are the expected ones, written in Rig\'s syntax', () => {
    const expected = {
        proc: '${1:name} :: (${2}) -> ${3:int} {\n\t$0\n}',
        main: 'main :: () {\n\t$0\n}',
        foreign: '${1:name} :: (${2}) -> ${3:s32} #foreign libc;',
        if: 'if ${1:condition} {\n\t$0\n}',
        ife: 'if ${1:condition} {\n\t$2\n} else {\n\t$0\n}',
        while: 'while ${1:condition} {\n\t$0\n}',
        for: 'for ${1:0}..${2:9} {\n\t$0\n}',
        fori: 'for ${1:i}: ${2:0}..${3:9} {\n\t$0\n}',
        var: '${1:name} : ${2:int} = ${3:0};',
        let: '${1:name} := $0;',
        const: '${1:NAME} :: $0;',
        test: 'test_${1:name} :: (t: *Test_State) #test {\n\t$0\n}',
    };
    const byPrefix = {};
    for (const s of Object.values(readJson('snippets/rig.json'))) {
        assert.strictEqual(typeof s.prefix, 'string', `a snippet's prefix: ${JSON.stringify(s.prefix)}`);
        assert.ok(s.description, `the snippet ${s.prefix} has no description`);
        assert.ok(!(s.prefix in byPrefix), `two snippets have the prefix ${s.prefix}`);
        byPrefix[s.prefix] = snippetText(s);
    }
    assert.deepStrictEqual(Object.keys(byPrefix).sort(), Object.keys(expected).sort());
    for (const prefix of Object.keys(expected)) {
        assert.strictEqual(byPrefix[prefix], expected[prefix], `the snippet ${prefix}`);
    }
});

// --- The grammar: what it colours -------------------------------------------

// VS Code colours a .rig file by running syntaxes/rig.tmLanguage.json over it
// with vscode-textmate, an npm package this file can't have (and a rig.lock
// and an options file with their own grammars, below). tokenizeWith() applies
// a grammar as vscode-textmate does, as far as these grammars need:
//
// - One line at a time (without its line break), carrying the begin/end
//   rules still open from one line to the next.
// - At each position, every pattern of the innermost open rule (its `end`
//   first, then its `patterns`, includes resolved in place) searches from
//   there; the leftmost match wins, and of two at the same place, the one
//   listed first.
// - A `match` rule gives its text its `name`, then each capture its
//   `captures` name; a capture with `patterns` is tokenized again with them,
//   on the line up to the capture's end. A `begin` rule does the same with
//   `beginCaptures` (or `captures`) and stays open, its `name` on everything,
//   until its `end` matches (`endCaptures`, or `captures`).
// - A match rule that matches nothing, or a begin/end rule that ends where
//   it began, makes vscode-textmate give up on the rest of the line: here
//   it's an error, so a check fails instead.
//
// The regular expressions are JavaScript's RegExp, not Oniguruma, which
// vscode-textmate uses. They read the three grammars' regexes alike, with
// these differences, which the grammars avoid:
//
// - \w and \b are ASCII in JavaScript and Unicode in Oniguruma. Rig's names
//   are ASCII, so the grammars' names are [A-Za-z_][A-Za-z0-9_]*, and \b
//   only stands beside one.
// - $ is the end of the text in JavaScript, and the end of a line in
//   Oniguruma, before a line break. vscode-textmate adds a "\n" to each line;
//   tokenizeWith() gives none, so $ is the line's end in both.
// - Oniguruma's \G, \A, \z, \Z, \h, \H, \R, \X, \K, \p{...} and \x{...}, and
//   its inline flags (?i) (?m) (?x), mean nothing or something else in
//   JavaScript, which reads most of them as a plain letter: regExp() refuses
//   a regex with one of them.
const ROOT_SCOPE = 'source.rig';
const TYPE = 'entity.name.type.rig';
const PRIMITIVE = 'support.type.primitive.rig';

// The keys a rule may have, each one tokenizeWith() handles. A rule using
// another of TextMate's (while, applyEndPatternLast, injections...) fails
// the checks until tokenizeWith() learns it.
const RULE_KEYS = new Set([
    'comment', 'name', 'contentName', 'match', 'captures',
    'begin', 'end', 'beginCaptures', 'endCaptures', 'patterns', 'include',
]);

let theGrammar = null;
function grammar() {
    if (!theGrammar) theGrammar = readJson('syntaxes/rig.tmLanguage.json');
    return theGrammar;
}

const regExps = new Map();
function regExp(source) {
    let re = regExps.get(source);
    if (re) return re;
    // An escaped backslash is a backslash, not the start of an escape.
    const unsupported = /\\[GAzZhHRXKpP]|\\x\{|\(\?[imx]/.exec(source.replace(/\\\\/g, ''));
    if (unsupported) {
        throw new Error(`the grammar's regex ${source} uses ${unsupported[0]}, which JavaScript reads otherwise: avoid it`);
    }
    re = new RegExp(source, 'dg');   // d: each group's indices, for the captures
    regExps.set(source, re);
    return re;
}

// The rules a list of patterns of the grammar `g` stands for, in order: an
// include is the rule it names (#name, g's repository's; $self and $base,
// g's top level), and a rule with only `patterns` stands for those. Each
// grammar has its own map of lists done, as one list's includes mean
// another grammar's rules there.
const flattened = new WeakMap();
function rulesOf(patterns, g) {
    if (!flattened.has(g)) flattened.set(g, new Map());
    const done = flattened.get(g);
    if (done.has(patterns)) return done.get(patterns);
    const rules = [];
    const seen = new Set();
    const add = (rule) => {
        for (const key of Object.keys(rule)) assert.ok(RULE_KEYS.has(key), `tokenizeWith() doesn't know a rule's "${key}"`);
        if (rule.include !== undefined) {
            let target;
            if (rule.include === '$self' || rule.include === '$base') target = { patterns: g.patterns };
            else if (rule.include.startsWith('#')) target = g.repository[rule.include.slice(1)];
            assert.ok(target, `the grammar includes ${rule.include}, which it doesn't have`);
            add(target);
        } else if (rule.match !== undefined || rule.begin !== undefined) {
            assert.ok(rule.match === undefined || rule.begin === undefined, `a rule has both match and begin: ${rule.match}`);
            assert.ok(rule.begin === undefined || rule.end !== undefined, `the rule ${rule.begin} has no end`);
            rules.push(rule);
        } else {
            assert.ok(Array.isArray(rule.patterns), `a rule with no match, begin, include or patterns: ${JSON.stringify(rule)}`);
            // Included twice, it adds nothing: the first one wins.
            if (seen.has(rule.patterns)) return;
            seen.add(rule.patterns);
            for (const p of rule.patterns) add(p);
        }
    };
    for (const p of patterns) add(p);
    done.set(patterns, rules);
    return rules;
}

// Gives the characters from..to of a line the scopes `scopes`.
function fill(out, from, to, scopes) {
    for (let i = from; i < to; i++) out[i] = scopes;
}

// A match's captures, as `spec` (a rule's captures, beginCaptures or
// endCaptures, of the grammar `g`) names them: in the order of their
// numbers, so a group inside another gets its scope inside the other's.
function applyCaptures(g, text, m, spec, out, line) {
    if (!spec) return;
    for (let i = 0; i < m.length; i++) {
        const capture = spec[i];
        if (!capture || !m.indices[i]) continue;
        const [start, end] = m.indices[i];
        if (start === end) continue;
        if (capture.name) {
            for (let k = start; k < end; k++) out[k] = [...out[k], capture.name];
        }
        if (capture.patterns) {
            const base = out[start];
            const stack = [{ rule: null, end: null, rules: rulesOf(capture.patterns, g), content: base }];
            scan(g, text.slice(0, end), start, stack, out, line);
        }
    }
}

// Tokenizes `text` from `pos` with the open rules `stack` (innermost last)
// of the grammar `g`, which it updates, writing each character's scopes
// into `out`.
function scan(g, text, pos, stack, out, line) {
    for (let steps = 0; ; steps++) {
        assert.ok(steps < 100000, `tokenizeWith() is in a loop on ${JSON.stringify(text)}`);
        const frame = stack[stack.length - 1];
        let best = null;
        const consider = (re, rule) => {
            re.lastIndex = pos;
            const m = re.exec(text);
            if (m && (!best || m.index < best.m.index)) best = { m, rule };
        };
        if (frame.end) consider(frame.end, null);
        for (const rule of frame.rules) consider(regExp(rule.match !== undefined ? rule.match : rule.begin), rule);
        if (!best) {
            fill(out, pos, text.length, frame.content);
            return;
        }
        const { m, rule } = best;
        const start = m.index;
        const end = start + m[0].length;
        fill(out, pos, start, frame.content);
        if (!rule) {
            // The open rule's end.
            if (end === pos && frame.line === line && frame.at === pos) {
                throw new Error(`the rule ${frame.rule.begin} ends where it began, column ${pos + 1} of ${JSON.stringify(text)}`);
            }
            fill(out, start, end, frame.outer);
            applyCaptures(g, text, m, frame.rule.endCaptures || frame.rule.captures, out, line);
            stack.pop();
            pos = end;
            continue;
        }
        const outer = rule.name ? [...frame.content, rule.name] : frame.content;
        fill(out, start, end, outer);
        if (rule.match !== undefined) {
            if (end === pos) throw new Error(`the rule ${rule.match} matches nothing, column ${pos + 1} of ${JSON.stringify(text)}`);
            applyCaptures(g, text, m, rule.captures, out, line);
            pos = end;
            continue;
        }
        applyCaptures(g, text, m, rule.beginCaptures || rule.captures, out, line);
        if (end === pos && frame.rule === rule) throw new Error(`the rule ${rule.begin} begins again where it began, column ${pos + 1} of ${JSON.stringify(text)}`);
        stack.push({
            rule,
            end: regExp(rule.end),
            rules: rulesOf(rule.patterns || [], g),
            outer,
            content: rule.contentName ? [...outer, rule.contentName] : outer,
            // Where the scan that found the begin started, as vscode-textmate
            // records it: an end there, matching nothing, means the rule
            // began and ended without taking any text.
            line,
            at: pos,
        });
        pos = end;
    }
}

// Each line of `source` as the grammar `g` gives the scopes of each of its
// characters, from the file's (`rootScope`) to the innermost. A byte order
// mark isn't part of the text, and lines end at CRLF, LF or a CR alone, as
// in VS Code.
function tokenizeWith(g, rootScope, source) {
    const lines = source.replace(/^﻿/, '').split(/\r\n|\r|\n/);
    const stack = [{ rule: null, end: null, rules: rulesOf(g.patterns, g), content: [rootScope] }];
    return lines.map((text, line) => {
        const out = new Array(text.length);
        scan(g, text, 0, stack, out, line);
        return { text, scopes: out };
    });
}

// A .rig file's lines, as the Rig grammar colours them.
function tokenize(source) {
    return tokenizeWith(grammar(), ROOT_SCOPE, source);
}

// The grammars of a rig.lock and of rig bindings' options file, and their
// lines as those colour them.
const LOCK_SCOPE = 'source.rig-lock';
const OPTIONS_SCOPE = 'source.rig-options';
let theLockGrammar = null;
function lockGrammar() {
    if (!theLockGrammar) theLockGrammar = readJson('syntaxes/rig-lock.tmLanguage.json');
    return theLockGrammar;
}

let theOptionsGrammar = null;
function optionsGrammar() {
    if (!theOptionsGrammar) theOptionsGrammar = readJson('syntaxes/rig-options.tmLanguage.json');
    return theOptionsGrammar;
}

function tokenizeLock(source) {
    return tokenizeWith(lockGrammar(), LOCK_SCOPE, source);
}

function tokenizeOptions(source) {
    return tokenizeWith(optionsGrammar(), OPTIONS_SCOPE, source);
}

// The repository's files under tests/ and modules/ that `test` takes, given
// each one's absolute path, in path order; what a build or a test run left
// under a .build directory isn't the repository's.
function trackedFiles(test) {
    const found = [];
    const walk = (dir) => {
        if (!fs.existsSync(dir)) return;
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
            const file = path.join(dir, entry.name);
            if (entry.isDirectory()) {
                if (entry.name !== '.build') walk(file);
            } else if (entry.isFile() && test(file)) {
                found.push(file);
            }
        }
    };
    walk(path.join(root, 'tests'));
    walk(path.join(root, 'modules'));
    return found.sort();
}

// The scope of the text at columns from..from+length (0-based) of a
// tokenized line: the innermost of its scopes, which every character of it
// must have alike; null when it has none but the file's.
function scopeAt(tokenized, from, length) {
    const all = tokenized.scopes.slice(from, from + length).map((s) => s.join(' '));
    assert.ok(all.every((s) => s === all[0]), `${JSON.stringify(tokenized.text.substr(from, length))} in ${JSON.stringify(tokenized.text)} has several scopes: ${all.join(' | ')}`);
    const scopes = tokenized.scopes[from];
    return scopes.length > 1 ? scopes[scopes.length - 1] : null;
}

// The scope of each occurrence of `word` in `source`, as `tokenizer` (a
// grammar's: tokenize, tokenizeLock, tokenizeOptions) colours it, in order:
// a name or a number as a whole word, anything else as it's written.
function scopesOf(source, word, tokenizer = tokenize) {
    const escaped = word.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
    const re = new RegExp(/^\w+$/.test(word) ? `\\b${escaped}\\b` : escaped, 'g');
    const found = [];
    for (const tokenized of tokenizer(source)) {
        for (const m of tokenized.text.matchAll(re)) found.push(scopeAt(tokenized, m.index, word.length));
    }
    return found;
}

// Checks the scopes of words in `source`, as `tokenizer` colours it:
// `expected` gives each word the scope of every occurrence, or a list with
// each occurrence's, in order (null: none but the file's).
function assertScopes(source, expected, tokenizer = tokenize) {
    for (const [word, scope] of Object.entries(expected)) {
        const got = scopesOf(source, word, tokenizer);
        assert.ok(got.length > 0, `${JSON.stringify(word)} isn't in ${JSON.stringify(source)}`);
        const want = Array.isArray(scope) ? scope : got.map(() => scope);
        assert.deepStrictEqual(got, want, `the scopes of ${JSON.stringify(word)} in ${JSON.stringify(source)}`);
    }
}

check('every regex of every grammar runs in JavaScript as it does in Oniguruma', () => {
    // Each grammar, and the fewest regexes it has.
    const grammars = [
        ['syntaxes/rig.tmLanguage.json', grammar(), 30],
        ['syntaxes/rig-lock.tmLanguage.json', lockGrammar(), 10],
        ['syntaxes/rig-options.tmLanguage.json', optionsGrammar(), 10],
    ];
    for (const [file, g, fewest] of grammars) {
        const sources = [];
        const visit = (node) => {
            if (Array.isArray(node)) return node.forEach(visit);
            if (!node || typeof node !== 'object') return;
            for (const key of ['match', 'begin', 'end']) if (typeof node[key] === 'string') sources.push(node[key]);
            Object.values(node).forEach(visit);
        };
        visit(g);
        assert.ok(sources.length > fewest, `${file}: only ${sources.length} regexes`);
        for (const source of sources) assert.doesNotThrow(() => regExp(source), `${file}: ${source}`);
        // And every rule, from the top, is one tokenizeWith() knows.
        assert.doesNotThrow(() => rulesOf(g.patterns, g), file);
        assert.doesNotThrow(() => Object.keys(g.repository).forEach((name) => rulesOf([{ include: `#${name}` }], g)), file);
    }
});

// The type names, wherever a type is written: after a single ':' (a
// parameter, a field, a variable), after '->' (every result), in a
// procedure type's parameters, before a literal, and in cast() and
// size_of(), through the prefixes * [N] and []. A built-in type stays
// support.type.primitive.rig.
check('the grammar colours the types of parameters, results, fields and variables', () => {
    assertScopes('swap :: (a: Vec2, b: Vec2) -> Vec2, Vec2 {', {
        Vec2: [TYPE, TYPE, TYPE, TYPE],
        swap: 'entity.name.function.rig',
        '::': 'keyword.operator.declaration.rig',
        a: null,
        b: null,
        // The first two are the '::'.
        ':': ['keyword.operator.declaration.rig', 'keyword.operator.declaration.rig', 'punctuation.separator.colon.rig', 'punctuation.separator.colon.rig'],
        ',': 'punctuation.separator.comma.rig',
        '->': 'keyword.operator.arrow.rig',
    });
    assertScopes('divmod :: (a: int, b: int) -> int, int {', { int: PRIMITIVE, a: null });
    assertScopes('bump :: (v: Vec2) -> Vec2 {', { Vec2: TYPE, v: null });
    assertScopes('Line :: struct { a: Vec2; b: Vec2; }', {
        Line: TYPE,
        struct: 'storage.type.rig',
        Vec2: TYPE,
        ';': 'punctuation.terminator.statement.rig',
    });
    assertScopes('Node :: struct {\n    value: int;\n    next: *Node;\n}', { Node: [TYPE, TYPE], value: null, int: PRIMITIVE, next: null });
    assertScopes('shared : Vec2;', { shared: null, Vec2: TYPE });
    assertScopes('x : Vec2 = Vec2.{1, 2};', {
        x: null,
        Vec2: [TYPE, TYPE],
        '=': 'keyword.operator.assignment.rig',
        1: 'constant.numeric.integer.rig',
    });
    assertScopes('p : *int = null;', { int: PRIMITIVE, null: 'constant.language.rig', p: null });
    assertScopes('x:Vec2;', { Vec2: TYPE });
    assertScopes('print :: (s: string) {', { string: PRIMITIVE, s: null });
    assertScopes('printf :: (format: *u8, ..) -> s32 #foreign libc;', {
        u8: PRIMITIVE,
        s32: PRIMITIVE,
        '..': 'keyword.operator.range.rig',
        '#foreign': 'keyword.other.directive.rig',
        libc: 'entity.name.namespace.rig',
    });
});

check('the grammar colours a type through its prefixes * [N] and [], which keep their scopes', () => {
    assertScopes('walk :: (p: *Vec2, v: []Vec2, pp: **Node) {', {
        Vec2: [TYPE, TYPE],
        Node: TYPE,
        '*': 'keyword.operator.arithmetic.rig',
        p: null,
        v: null,
        pp: null,
    });
    assertScopes('g : [4]Vec2;', { g: null, 4: 'constant.numeric.integer.rig', Vec2: TYPE });
    // The count is an expression: its names aren't types.
    assertScopes('m : [N + 1]*Vec2;', { N: null, '+': 'keyword.operator.arithmetic.rig', 1: 'constant.numeric.integer.rig', Vec2: TYPE });
    assertScopes('q : [SIZES[2]]Vec2;', { SIZES: null, 2: 'constant.numeric.integer.rig', Vec2: TYPE });
    assertScopes('n : [size_of(Vec2)]u8;', { Vec2: TYPE, u8: PRIMITIVE, size_of: 'entity.name.function.call.rig' });
    assertScopes('Node :: struct { pairs: [][2]Node; v: int; }', { Node: [TYPE, TYPE], pairs: null, v: null, int: PRIMITIVE });
    assertScopes('Link :: struct { next: *[2]Link; }', { Link: [TYPE, TYPE], 2: 'constant.numeric.integer.rig' });
    assertScopes('push :: (list: *Node, value: int) -> *Node {', { Node: [TYPE, TYPE], list: null, value: null });
    assertScopes('make :: (n: int) -> *Node #foreign libc;', { Node: TYPE, libc: 'entity.name.namespace.rig' });
    assertScopes('squares :: () -> [4]Vec2 {', { 4: 'constant.numeric.integer.rig', Vec2: TYPE });
});

check('the grammar colours the types of procedure types', () => {
    // A procedure type as a parameter's type: after it, n is a parameter.
    assertScopes('apply :: (f: (Vec2) -> Vec2, n: int) -> Vec2 {', {
        Vec2: [TYPE, TYPE, TYPE],
        f: null,
        n: null,
        int: PRIMITIVE,
        '->': ['keyword.operator.arrow.rig', 'keyword.operator.arrow.rig'],
    });
    assertScopes('f: (Vec2) -> Vec2, n: int', { Vec2: [TYPE, TYPE], n: null, int: PRIMITIVE });
    // Its parameters' names aren't types; their types are.
    assertScopes('process :: (f: (a: Vec2, b: int) -> Vec2, x: int) -> int {', {
        Vec2: [TYPE, TYPE],
        a: null,
        b: null,
        x: null,
        int: [PRIMITIVE, PRIMITIVE, PRIMITIVE],
    });
    assertScopes('run : (Vec2, int) -> Vec2;', { Vec2: [TYPE, TYPE], int: PRIMITIVE, run: null });
    // The ':' after a parameter's name is a colon there too.
    assertScopes('run : (a: Vec2, b: int) -> Vec2;', { ':': 'punctuation.separator.colon.rig', a: null, b: null, Vec2: [TYPE, TYPE] });
    assertScopes('Op :: struct { symbol: *u8; run: (int, int) -> int; }', { Op: TYPE, run: null, int: PRIMITIVE });
    assertScopes('table : [2](Vec2, int) -> int = .[add, sub];', { Vec2: TYPE, add: null, sub: null, 2: 'constant.numeric.integer.rig' });
    assertScopes('v : [](int, int) -> int = table;', { int: PRIMITIVE, table: null });
    // Several results in parentheses, and a procedure type as the result.
    assertScopes('f :: () -> (Vec2, int) {', { Vec2: TYPE, int: PRIMITIVE });
    assertScopes('g :: () -> (Vec2) -> Vec2 {', { Vec2: [TYPE, TYPE] });
    assertScopes('compare :: (a: *void, b: *void) -> s32 #c_call {', {
        void: PRIMITIVE,
        s32: PRIMITIVE,
        '#c_call': 'keyword.other.directive.rig',
    });
    assertScopes('cb : (*Vec2) -> s32 #c_call;', { Vec2: TYPE, '#c_call': 'keyword.other.directive.rig' });
});

// A '..T' parameter's '..' and a spread's are the range's operator, as C's
// bare '..' is; the T after it is a type, and the names around it aren't.
check('the grammar colours a \'..T\' parameter and a spread', () => {
    const RANGE = 'keyword.operator.range.rig';
    assertScopes('sum :: (first: int, rest: ..int) -> int {', {
        rest: null,
        '..': RANGE,
        int: [PRIMITIVE, PRIMITIVE, PRIMITIVE],
    });
    assertScopes('total_x :: (points: ..Vec2) -> int {', { points: null, '..': RANGE, Vec2: TYPE });
    assertScopes('op : (int, ..int) -> int;', { '..': RANGE, int: [PRIMITIVE, PRIMITIVE, PRIMITIVE] });
    assertScopes('n := sum(0, ..more);', { more: null, '..': RANGE, sum: 'entity.name.function.call.rig' });
    assertScopes('x := sum(1, ..f(a), ..b[0]);', { '..': [RANGE, RANGE], b: null });
});

// A resizable array's type (issue #158), [..]T, is a type through its
// prefix as []T is, the '..' in it the range's operator; a call of a
// built-in that grows one is a call, as any procedure's.
check('the grammar colours resizable array types', () => {
    const RANGE = 'keyword.operator.range.rig';
    assertScopes('numbers : [..]int;', { numbers: null, '..': RANGE, int: PRIMITIVE });
    assertScopes('f :: (a: *[..]Vec2) -> [..]int { }', {
        Vec2: TYPE,
        int: PRIMITIVE,
        '..': [RANGE, RANGE],
        a: null,
    });
    assertScopes('array_add(*numbers, 3);', { array_add: 'entity.name.function.call.rig', numbers: null });
    assertScopes('array_reserve(*numbers, 8);', { array_reserve: 'entity.name.function.call.rig' });
});

// A default parameter value (issue #155) is an expression after the
// parameter's type and its '=': a value's name in it isn't coloured, a
// literal's type is a type, a call in it is a call, and `f :: (n := 0)` is
// a procedure, if a wrong one, as the parser reads it, while
// `N :: (1 + 2);` is still a constant. A '=' in a procedure type, which the
// parser refuses, leaves the types around it coloured.
check('the grammar colours default parameter values', () => {
    const ASSIGNMENT = 'keyword.operator.assignment.rig';
    assertScopes('repeat :: (s: string, times: int = 2, separator: string = " ") {', {
        repeat: 'entity.name.function.rig',
        times: null,
        '=': [ASSIGNMENT, ASSIGNMENT],
        2: 'constant.numeric.integer.rig',
    });
    assertScopes('place :: (p: Vec2 = .{1, 2}, q: Vec2 = Vec2.{3, 4}) -> int {', { Vec2: [TYPE, TYPE, TYPE], p: null, q: null });
    assertScopes('g :: (x: int = h(1, 2), cb: (int) -> int = twice) #foreign libc;', {
        h: 'entity.name.function.call.rig',
        twice: null,
        cb: null,
    });
    assertScopes('t : (a: int = 1) -> int;', { int: [PRIMITIVE, PRIMITIVE] });
    assertScopes('f :: (n := 0) { }', { f: 'entity.name.function.rig' });
    assertScopes('N :: (1 + 2);', { N: 'variable.other.constant.rig' });
});

// A default #caller_location (issue #194) is a directive as any #name is,
// and the parameter's type, Preload's Source_Code_Location, a type, in the
// parameter and in the result: the grammar needed no change for it.
check('the grammar colours a default #caller_location', () => {
    assertScopes('here :: (loc: Source_Code_Location = #caller_location) -> Source_Code_Location {', {
        here: 'entity.name.function.rig',
        loc: null,
        Source_Code_Location: [TYPE, TYPE],
        '=': 'keyword.operator.assignment.rig',
        '#caller_location': 'keyword.other.directive.rig',
    });
});

check('the grammar colours the type of a literal, a cast and size_of', () => {
    assertScopes('v := Vec2.{1, 2};', { v: null, Vec2: TYPE, '.': 'punctuation.accessor.rig' });
    assertScopes('ps := Vec2.[.{1, 2}, .{3, 4}];', { Vec2: TYPE, ps: null });
    assertScopes('n := int.[1, 2];', { int: PRIMITIVE });
    // Spaces around the '.', as the lexer allows them.
    assertScopes('v := Vec2 .{1, 2};', { v: null, Vec2: TYPE, '.': 'punctuation.accessor.rig' });
    assertScopes('w := Vec2. {3, 4};', { w: null, Vec2: TYPE });
    assertScopes('a := int .[1, 2];', { a: null, int: PRIMITIVE });
    // A generic struct's instance before a literal is a type, its arguments
    // coloured as anywhere, one's own parentheses too (spec 3.23); a call
    // followed by no literal stays a call.
    assertScopes('p := Pair(string, int).{"a", 1};', { p: null, Pair: TYPE, string: PRIMITIVE, int: PRIMITIVE });
    assertScopes('r := Ring(int, 3) .[];', { Ring: TYPE, int: PRIMITIVE });
    assertScopes('m := Map(int, Map(string, *u8)).{};', { Map: [TYPE, 'entity.name.function.call.rig'], u8: PRIMITIVE });
    assertScopes('n := twice(2) + 1;', { twice: 'entity.name.function.call.rig' });
    // A keyword before an untyped literal stays a keyword; a range and a
    // dereference aren't literals.
    assertScopes('return .{a, b};', { return: 'keyword.control.rig', a: null });
    assertScopes('for 0 .. n { x := a .. b; }', { n: null, a: null, b: null, '..': 'keyword.operator.range.rig' });
    assertScopes('q := p.*.{1};', { p: null, '*': 'keyword.operator.dereference.rig' });
    assertScopes('ops := Op.[.{"add", add}, .{"sub", sub}];', { Op: TYPE, add: ['string.quoted.double.rig', null] });
    assertScopes('q := cast(*Vec2) p;', { cast: 'keyword.other.cast.rig', Vec2: TYPE, p: null, '*': 'keyword.operator.arithmetic.rig' });
    assertScopes('h := cast((Vec2, int) -> Vec2) p;', { Vec2: [TYPE, TYPE], int: PRIMITIVE, p: null });
    assertScopes('putchar(cast(s32) (n % 10) + 48);', { s32: PRIMITIVE, n: null, putchar: 'entity.name.function.call.rig' });
    assertScopes('b := cast,trunc(u8) big;', {
        cast: 'keyword.other.cast.rig',
        ',': 'punctuation.separator.comma.rig',
        trunc: 'keyword.other.cast-modifier.rig',
        u8: PRIMITIVE,
        big: null,
    });
    assertScopes('s := cast , trunc (Small) x;', { trunc: 'keyword.other.cast-modifier.rig', Small: TYPE, x: null });
    assertScopes('if size_of(Vec2) == 8 {', { size_of: 'entity.name.function.call.rig', Vec2: TYPE, 8: 'constant.numeric.integer.rig' });
    assertScopes('n := size_of(*Vec2) + size_of([4]Vec2);', { Vec2: [TYPE, TYPE], 4: 'constant.numeric.integer.rig' });
    // A '(' left unclosed while typing ends with its line: the next line's
    // names aren't types.
    assertScopes('q := cast(\ny := foo(1);', { y: null, foo: 'entity.name.function.call.rig' });
    assertScopes('q := cast,trunc(\ny := foo(1);', { y: null, foo: 'entity.name.function.call.rig' });
    assertScopes('n := size_of(\ny := foo(1);', { y: null, foo: 'entity.name.function.call.rig' });
    // But a procedure type's parameters may go on over lines, to their ')'.
    assertScopes('h := cast((a: int,\n          b: Vec2) -> Vec2) p;', { Vec2: [TYPE, TYPE], b: null, p: null });
});

// type_info(T) is read as size_of(T) is: the name followed by '(' takes a
// type; without the '(' it's a name like any other.
check('the grammar colours type_info as it does size_of', () => {
    assertScopes('t := type_info(Vec2);', { type_info: 'entity.name.function.call.rig', Vec2: TYPE, t: null });
    assertScopes('n := type_info(*Vec2) == type_info([]u8);', { Vec2: TYPE, u8: PRIMITIVE });
    assertScopes('p := type_info((int, ..u8) -> bool);', { int: PRIMITIVE, u8: PRIMITIVE, bool: PRIMITIVE });
    assertScopes('t := type_info(\ny := foo(1);', { y: null, foo: 'entity.name.function.call.rig' });
    assertScopes('type_info := 1;', { type_info: null });
});

// The context's keywords (issue #156): push_context decides what a block
// runs with, as defer decides when a statement runs; context is a variable
// the language gives, as a for loop's it is.
check('the grammar colours context and push_context', () => {
    assertScopes('push_context with_arena {', { push_context: 'keyword.control.rig', with_arena: null });
    assertScopes('context.allocator = arena_allocator(*arena);', {
        context: 'variable.language.rig',
        '.': 'punctuation.accessor.rig',
        arena_allocator: 'entity.name.function.call.rig',
    });
    assertScopes('p := *context;', { context: 'variable.language.rig' });
});

check('the grammar colours no type where none is written', () => {
    // A for loop's named iterator: what follows its ':' is an expression.
    assertScopes('for n: numbers { total += n; }', { for: 'keyword.control.rig', n: null, numbers: null, ':': 'punctuation.separator.colon.rig' });
    assertScopes('for i: 1..10 {', { i: null, 1: 'constant.numeric.integer.rig', '..': 'keyword.operator.range.rig' });
    assertScopes('for i: 1..a.count - 1 {', { a: null, count: null });
    assertScopes('for * p: items { p.* = 0; }', { '*': ['keyword.operator.arithmetic.rig', 'keyword.operator.dereference.rig'], p: null, items: null });
    assertScopes('for*cell:row.* { cell.* = it_index; }', { cell: null, row: null, it_index: 'variable.language.rig' });
    assertScopes('for pt: poly.points { sum += pt.x; }', { pt: null, poly: null, points: null, x: null });
    assertScopes('for b: "xyz" { putchar(b); }', { b: null, xyz: 'string.quoted.double.rig' });
    // Names in expressions, declarations without a type, constants, fields,
    // calls.
    assertScopes('x := y + z;', { x: null, y: null, z: null, ':=': 'keyword.operator.declaration.rig' });
    assertScopes('q, r := divmod(17, 5);', { q: null, r: null, divmod: 'entity.name.function.call.rig' });
    assertScopes('N :: 5;', { N: 'variable.other.constant.rig' });
    assertScopes('total := v.x + v.y;', { v: null, x: null, y: null });
    assertScopes('show(shared);', { show: 'entity.name.function.call.rig', shared: null });
    assertScopes('x : int = y;', { y: null });
    assertScopes('v = .{v.y, v.x};', { v: null, y: null });
    assertScopes('a : Vec2; b := a;', { a: [null, null], b: null, Vec2: TYPE });
    assertScopes('return b, a;', { return: 'keyword.control.rig', a: null, b: null });
    // A type ends with its line: an unfinished one takes nothing after it,
    // after a ':' or a '->'.
    assertScopes('x :\ny := 5;', { y: null });
    assertScopes('f :: () -> int\ny := 5;', { int: PRIMITIVE, y: null });
    // A comment in a type is a comment, its ':' included.
    assertScopes('f :: () -> int // the count: Foo', {
        int: PRIMITIVE,
        '//': 'comment.line.double-slash.rig',
        the: 'comment.line.double-slash.rig',
        count: 'comment.line.double-slash.rig',
        Foo: 'comment.line.double-slash.rig',
    });
    assertScopes('f :: () -> Vec2 /* first */, Node {', {
        Vec2: TYPE,
        first: 'comment.block.rig',
        ',': 'punctuation.separator.comma.rig',
        Node: TYPE,
    });
    assertScopes('x : Vec2 /* a: Foo */;', { Vec2: TYPE, Foo: 'comment.block.rig' });
    // A ':' in a comment or a string is the comment's or the string's.
    assertScopes('// note: Vec2 here', { Vec2: 'comment.line.double-slash.rig' });
    assertScopes('/* a: Vec2\n   b: Vec2 */ c: Vec2;', { Vec2: ['comment.block.rig', 'comment.block.rig', TYPE] });
    assertScopes('puts("a: Vec2");', { Vec2: 'string.quoted.double.rig' });
});

// The rules that were there before types were coloured, on lines of
// tests/run.
check('the grammar\'s other rules still colour as they did', () => {
    assertScopes('putchar :: (c: s32) -> s32 #foreign libc;', {
        putchar: 'entity.name.function.rig',
        '#foreign': 'keyword.other.directive.rig',
        libc: 'entity.name.namespace.rig',
    });
    assertScopes('Vec2 :: struct { x: int; y: int; }', { Vec2: TYPE, struct: 'storage.type.rig', x: null });
    assertScopes('MAX :: 10;', { MAX: 'variable.other.constant.rig', 10: 'constant.numeric.integer.rig' });
    assertScopes('printf("%d %d\\n", f == add, f == sub);', {
        printf: 'entity.name.function.call.rig',
        '\\n': 'constant.character.escape.rig',
        '"': ['punctuation.definition.string.begin.rig', 'punctuation.definition.string.end.rig'],
        '==': 'keyword.operator.comparison.rig',
    });
    // #foreign's C name after the library (issue #135) is a string, the
    // name of a C function in it too.
    assertScopes('c_free :: (p: *void) #foreign libc "free";', {
        c_free: 'entity.name.function.rig',
        '#foreign': 'keyword.other.directive.rig',
        libc: 'entity.name.namespace.rig',
        free: 'string.quoted.double.rig',
        '"': ['punctuation.definition.string.begin.rig', 'punctuation.definition.string.end.rig'],
        ';': 'punctuation.terminator.statement.rig',
    });
    // After results too, which run on to the ';': the name in the string
    // isn't a type, nor is a ';' or a '{' in it the results' end.
    assertScopes('c_malloc :: (size: u64) -> *void #foreign libc "malloc";', {
        void: PRIMITIVE,
        libc: 'entity.name.namespace.rig',
        malloc: 'string.quoted.double.rig',
        ';': 'punctuation.terminator.statement.rig',
    });
    assertScopes('odd :: () -> s32 #foreign libc "a;{b";', {
        a: 'string.quoted.double.rig',
        b: 'string.quoted.double.rig',
        ';': ['string.quoted.double.rig', 'punctuation.terminator.statement.rig'],
    });
    assertScopes('s := "bad \\q";', { '\\q': 'invalid.illegal.unknown-escape.rig' });
    assertScopes('s := "open', { open: 'invalid.illegal.unterminated-string.rig' });
    assertScopes('// Itself: a copy whose two sides are the same bytes.', { Itself: 'comment.line.double-slash.rig', copy: 'comment.line.double-slash.rig' });
    assertScopes('/* a /* b */ c */ d', { c: 'comment.block.rig', d: null });
    assertScopes('x = p.*;', { '.': 'punctuation.accessor.rig', '*': 'keyword.operator.dereference.rig' });
    assertScopes('p.*=5;', { '*': 'keyword.operator.dereference.rig', '=': 'keyword.operator.assignment.rig' });
    assertScopes('if cast,trunc(u8) big == 44 { puts("trunc keeps the low bits"); }', {
        if: 'keyword.control.rig',
        trunc: ['keyword.other.cast-modifier.rig', 'string.quoted.double.rig'],
        44: 'constant.numeric.integer.rig',
    });
    assertScopes('x := cast,trunc', { cast: 'keyword.other.cast.rig', trunc: 'keyword.other.cast-modifier.rig' });
    assertScopes('n := 0x1F + 0b101 + 1.5 + 1e3;', {
        '0x1F': 'constant.numeric.hex.rig',
        '0b101': 'constant.numeric.binary.rig',
        '1.5': 'constant.numeric.float.rig',
        '1e3': 'constant.numeric.float.rig',
    });
    assertScopes('n := 12ab;', { '12ab': 'invalid.illegal.number.rig' });
    assertScopes('x : int = ---;', { '---': 'constant.language.uninitialized.rig' });
    assertScopes('a <<= 2;', { '<<=': 'keyword.operator.assignment.compound.rig' });
    assertScopes('for 0..9 { total += it; }', { it: 'variable.language.rig', '+=': 'keyword.operator.assignment.compound.rig' });
    assertScopes('x := a @ b;', { '@': 'invalid.illegal.character.rig' });
    assertScopes('#load "load/shapes.rig";', { '#load': 'keyword.other.directive.rig' });
    assertScopes('defer free(p);', { defer: 'keyword.control.rig', free: 'entity.name.function.call.rig' });
    // The predeclared constant OS (issues #147, #221), from the checker's
    // table; a name that only ends in it is the program's own, and so is a
    // member of its enum written after a '.'.
    assertScopes('#if OS == .WINDOWS {', {
        '#if': 'keyword.other.directive.rig',
        OS: 'support.constant.rig',
        WINDOWS: null,
    });
    assertScopes('MY_OS := OS;', { MY_OS: null, OS: 'support.constant.rig' });
    // The predeclared enum, OS's type (spec 2.5), from the checker's name
    // for it, the same where a value and where a type is written; a name
    // that only ends in it is the program's own.
    assertScopes('#if OS == Operating_System.LINUX {', { Operating_System: 'support.type.rig', LINUX: null });
    assertScopes('system : Operating_System = OS;', { Operating_System: 'support.type.rig', OS: 'support.constant.rig' });
    assertScopes('My_Operating_System :: struct {}', { My_Operating_System: TYPE });
});

// An enum's name is a type's, as a struct's is, after either keyword
// (issue #221), and its integer type a built-in type.
check('the grammar colours enum declarations', () => {
    assertScopes('Look :: enum_flags u8 {', { Look: TYPE, enum_flags: 'storage.type.rig', u8: PRIMITIVE });
    assertScopes('Mode :: enum {', { Mode: TYPE, enum: 'storage.type.rig' });
});

// A union's name is a type's, as a struct's is (issue #223), and union
// itself a storage type wherever it's written: an anonymous member's
// keyword too, whose fields' types are coloured as a struct's are.
check('the grammar colours union declarations and anonymous members', () => {
    assertScopes('Value :: union {', { Value: TYPE, union: 'storage.type.rig' });
    assertScopes('    union { key: Key; };', { union: 'storage.type.rig', Key: TYPE, key: null });
    assertScopes('    struct { lo: u16; hi: u16; };', { struct: 'storage.type.rig', u16: [PRIMITIVE, PRIMITIVE] });
});

// A tagged union's name is a type's too (issue #224), #tagged a directive
// as any, and its tag's type a built-in type, as an enum's integer type is.
check('the grammar colours tagged union declarations', () => {
    assertScopes('Shape :: union #tagged u32 {', {
        Shape: TYPE,
        union: 'storage.type.rig',
        '#tagged': 'keyword.other.directive.rig',
        u32: PRIMITIVE,
    });
});

// using (issue #225) is a keyword as it was, before a field's name or a
// parameter's, whose type is coloured as any; a procedure whose parameter
// list starts with it is still one, its name a function's.
check('the grammar colours using fields and parameters', () => {
    assertScopes('move :: (using e: *Entity, dx: float) {', {
        move: 'entity.name.function.rig',
        using: 'keyword.other.rig',
        Entity: TYPE,
        e: null,
        float: PRIMITIVE,
    });
    assertScopes('    using entity: Entity;', { using: 'keyword.other.rig', Entity: TYPE, entity: null });
});

// The switch (issue #222): case is a keyword of control, as if is; #complete
// and #through are directives, which one rule colours, whatever their name.
check('the grammar colours a switch', () => {
    assertScopes('if #complete m == {', { if: 'keyword.control.rig', '#complete': 'keyword.other.directive.rig' });
    assertScopes('case .FREE; #through;', { case: 'keyword.control.rig', '#through': 'keyword.other.directive.rig' });
});

// A type where a value goes (issue #226, spec 5.20): #type is a directive
// as any, and the type after it is coloured as a cast's is, a procedure
// type's parameters too; Type, the type of types, is a built-in type's
// name.
check('the grammar colours #type and the type after it', () => {
    assertScopes('f := #type (int) -> int;', {
        '#type': 'keyword.other.directive.rig',
        int: [PRIMITIVE, PRIMITIVE],
        '->': 'keyword.operator.arrow.rig',
        f: null,
    });
    assertScopes('same := #type (Vec2) -> Vec2 == #type (Vec2) -> Vec2;', { Vec2: [TYPE, TYPE, TYPE, TYPE] });
    assertScopes('x := Type;', { Type: PRIMITIVE });
    // The type ends where a value would: what follows it is no type.
    assertScopes('f(#type *u8, count);', { u8: PRIMITIVE, count: null });
    assertScopes('ok := g(#type int) + n;', { int: PRIMITIVE, n: null });
    assertScopes('b := #type (int) -> int != x;', { x: null });
    assertScopes('#if A == #type (int) -> int && N == 3 {}', { N: null });
    assertScopes('#if A == #type (int) -> int || N == 3 {}', { N: null });
});

// Module scopes (issue #252, spec 2.14): a named import's name is a
// module's, coloured as #foreign's library is, and #import after it, like
// #scope_module, #scope_file and #scope_export, is a directive as any.
check('the grammar colours a named import and the scope directives', () => {
    assertScopes('J :: #import "json";', {
        J: 'entity.name.namespace.rig',
        '::': 'keyword.operator.declaration.rig',
        '#import': 'keyword.other.directive.rig',
    });
    assertScopes('#scope_file', { '#scope_file': 'keyword.other.directive.rig' });
    assertScopes('#scope_module', { '#scope_module': 'keyword.other.directive.rig' });
    assertScopes('#scope_export', { '#scope_export': 'keyword.other.directive.rig' });
    // A plain #import has no name before it.
    assertScopes('#import "Basic";', { '#import': 'keyword.other.directive.rig' });
    // A module's type, reached through the import's name, as written where
    // a type goes: the name is the module's, the type after it a type.
    assertScopes('v: J.Value;', { J: 'entity.name.namespace.rig', Value: TYPE });
    assertScopes('f :: (p: *J.Value) -> J.Map(int, J.Key) {', {
        J: 'entity.name.namespace.rig',
        Value: TYPE,
        Map: TYPE,
        Key: TYPE,
    });
    // An alias of a module's type, or of a pointer to one, names a type:
    // the alias is coloured as one.
    assertScopes('V :: J.Vec2;', { V: TYPE, J: 'entity.name.namespace.rig', Vec2: TYPE });
    assertScopes('P :: *J.Node;', { P: TYPE, Node: TYPE });
});

// C libraries (issue #257, spec 7.6): a library's name is what #foreign
// names, coloured as #foreign's library and a named import's name are;
// #library, #system_library and #system_framework are directives, and so is
// #library's dynamic modifier.
check('the grammar colours a library declaration', () => {
    // The second raylib is the path's, in the string.
    assertScopes('raylib :: #library,dynamic "lib/raylib";', {
        raylib: ['entity.name.namespace.rig', 'string.quoted.double.rig'],
        '::': 'keyword.operator.declaration.rig',
        '#library': 'keyword.other.directive.rig',
        ',': 'punctuation.separator.comma.rig',
        dynamic: 'keyword.other.directive.rig',
    });
    assertScopes('raylib :: #library "lib/raylib";', {
        raylib: ['entity.name.namespace.rig', 'string.quoted.double.rig'],
        '#library': 'keyword.other.directive.rig',
    });
    assertScopes('gl :: #system_library "GL";', {
        gl: 'entity.name.namespace.rig',
        '::': 'keyword.operator.declaration.rig',
        '#system_library': 'keyword.other.directive.rig',
    });
    assertScopes('cocoa :: #system_framework "Cocoa";', {
        cocoa: 'entity.name.namespace.rig',
        '::': 'keyword.operator.declaration.rig',
        '#system_framework': 'keyword.other.directive.rig',
    });
    // The library's name after #foreign is coloured alike.
    assertScopes('InitWindow :: () #foreign raylib;', { raylib: 'entity.name.namespace.rig' });
});

// Generic procedures (issue #226, spec 7.11): the '$' that declares a type
// parameter has a scope of its own, and the name after it is a type's, as
// every use of it is, in a procedure type's parameters too.
check('the grammar colours a type parameter', () => {
    assertScopes('max :: (a: $T, b: T) -> T {', {
        max: 'entity.name.function.rig',
        $: 'storage.modifier.type-parameter.rig',
        T: [TYPE, TYPE, TYPE],
        a: null,
        b: null,
    });
    assertScopes('first :: (items: []$T, f: ($T) -> T) -> T {', {
        first: 'entity.name.function.rig',
        $: ['storage.modifier.type-parameter.rig', 'storage.modifier.type-parameter.rig'],
        T: [TYPE, TYPE, TYPE, TYPE],
    });
});

check('the grammar colours a signature that starts with a type parameter', () => {
    assertScopes('make :: ($T: Type) -> T {', {
        make: 'entity.name.function.rig',
        $: 'storage.modifier.type-parameter.rig',
        Type: PRIMITIVE,
    });
    assertScopes('fill :: ($N: int, items: *[N]$T) {', {
        fill: 'entity.name.function.rig',
        $: ['storage.modifier.type-parameter.rig', 'storage.modifier.type-parameter.rig'],
        int: PRIMITIVE,
    });
});

// #modify (issue #228, spec 7.12) is a directive as any other, after a
// generic's signature or a generic struct's parameters: its procedure's
// name and its struct's keep their scopes, and the block is code.
check('the grammar colours #modify as a directive, its generic as ever', () => {
    assertScopes('sum :: (values: []$T) -> T #modify { return T != string, "sum needs numbers"; } {', {
        sum: ['entity.name.function.rig', 'string.quoted.double.rig'],
        '#modify': 'keyword.other.directive.rig',
        string: PRIMITIVE,
    });
    assertScopes('Box :: struct (T: Type) #modify {', {
        Box: TYPE,
        '#modify': 'keyword.other.directive.rig',
    });
});

// Type aliases (issue #227, spec 3.22): a signature that ends at its ';',
// with no body and no directive but #c_call, is a procedure type's alias,
// its name a type's, and so is a constant whose value is written with
// #type; with a body, or #foreign, it's a procedure. A parenthesised
// constant stays a constant.
check('the grammar colours a procedure type\'s alias as a type', () => {
    assertScopes('Cb :: (code: int, name: string) -> bool;', {
        Cb: TYPE,
        int: PRIMITIVE,
        string: PRIMITIVE,
        bool: PRIMITIVE,
    });
    assertScopes('Raw :: (int) -> int #c_call;', { Raw: TYPE });
    // A type written with #type is an alias's value too.
    assertScopes('Cb :: #type (int) -> int;', { Cb: TYPE, '#type': 'keyword.other.directive.rig', int: [PRIMITIVE, PRIMITIVE] });
    assertScopes('    P :: #type *Vec2;', { P: TYPE, Vec2: TYPE });
    assertScopes('    Cb :: () -> int; // a callback', { Cb: TYPE });
    assertScopes('greet :: (name: string) {', { greet: 'entity.name.function.rig' });
    assertScopes('g :: (a: int) #foreign libc;', { g: 'entity.name.function.rig' });
    assertScopes('N :: (1 + 2);', { N: 'variable.other.constant.rig' });
});

// An alias whose value is a type written without #type (issue #246): the
// value is surely a type when it starts with '*' or '[' and goes on to a
// name, or is a built-in type, and taken for one when it's a name that
// starts with a capital and has a lowercase letter, with or without an
// instance's arguments, in which instances nest two deep at most. A value
// whose name is in capitals or starts lowercase, called or not, a literal
// or a member is a constant's; a call of a capitalised procedure, R ::
// Repeat(3);, is taken for an instance, an accepted mistake. In an
// instance's arguments, a constant parameter, N in *Ring(T, N), is still
// coloured as a type: its text is a type parameter's, T.
check('the grammar colours an alias of a named type as a type', () => {
    const CONSTANT = 'variable.other.constant.rig';
    assertScopes('V :: Vec2;', { V: TYPE, Vec2: TYPE });
    assertScopes('P :: *V;', { P: TYPE, V: TYPE });
    assertScopes('My_Int :: int;', { My_Int: TYPE, int: PRIMITIVE });
    assertScopes('Ints :: [..]int;', { Ints: TYPE, int: PRIMITIVE });
    assertScopes('    Two :: [2]T;', { Two: TYPE, T: TYPE });
    assertScopes('Int_Pair :: Pair(int, bool);', { Int_Pair: TYPE, Pair: TYPE, int: PRIMITIVE, bool: PRIMITIVE });
    assertScopes('R4 :: Ring(int, 4); // four', { R4: TYPE, Ring: TYPE, int: PRIMITIVE });
    assertScopes('Ptr :: *Node(int);', { Ptr: TYPE, Node: TYPE });
    assertScopes('B :: Box(Pair(int, bool));', { B: TYPE, Box: TYPE, Pair: TYPE, int: PRIMITIVE, bool: PRIMITIVE });
    assertScopes('B :: Box(Pair(int, Box(u8)));', { B: TYPE, Box: TYPE, Pair: TYPE, int: PRIMITIVE, u8: PRIMITIVE });
    // Instances nest two deep in the arguments at most: a deeper one is
    // taken for a constant's value.
    assertScopes('B :: Box(Box(Box(Box(u8))));', { B: CONSTANT });
    assertScopes('Rp :: *Ring(T, N);', { Rp: TYPE, Ring: TYPE, T: TYPE, N: TYPE });
    // Prefixes stack, and an array's length may be a constant's name.
    assertScopes('Q :: **Node;', { Q: TYPE, Node: TYPE });
    assertScopes('S :: []*T;', { S: TYPE, T: TYPE });
    assertScopes('Buf :: [SIZE]u8;', { Buf: TYPE, u8: PRIMITIVE });
    // A constant naming a value, which no text tells from a type's name
    // but its capitals.
    assertScopes('ADD :: add;', { ADD: CONSTANT });
    assertScopes('SAME :: SQUARES;', { SAME: CONSTANT });
    assertScopes('MINE :: OS;', { MINE: CONSTANT });
    assertScopes('VERBOSE :: true;', { VERBOSE: CONSTANT });
    // A call of a capitalised procedure is taken for an instance: the
    // accepted mistake the README names.
    assertScopes('R :: Repeat(3);', { R: TYPE, Repeat: TYPE });
    assertScopes('R :: repeat(3);', { R: CONSTANT });
    assertScopes('A :: [2]int.[1, 2];', { A: CONSTANT });
    assertScopes('LIMIT :: 10;', { LIMIT: CONSTANT });
    assertScopes('M :: Mode.A;', { M: CONSTANT });
    assertScopes('X :: Vec2.{1, 2};', { X: CONSTANT, Vec2: TYPE });
});

// Operators (issue #229, spec 7.13): `operator` is a keyword, and the
// operator it declares names the procedure, coloured as a procedure's name
// is, before its '::'. Anywhere else an operator keeps its own scope.
check('the grammar colours an operator\'s declaration', () => {
    assertScopes('operator + :: (a: Vec2, b: Vec2) -> Vec2 {', {
        operator: 'keyword.other.rig',
        '+': 'entity.name.function.rig',
        '::': 'keyword.operator.declaration.rig',
        Vec2: TYPE,
    });
    assertScopes('operator <<= :: (v: *Vec2, n: int) {', { '<<=': 'entity.name.function.rig' });
    assertScopes('operator * :: (v: Vec2, s: float) -> Vec2 #symmetric {', {
        '*': 'entity.name.function.rig',
        '#symmetric': 'keyword.other.directive.rig',
    });
    assertScopes('    x := a + b;', { '+': 'keyword.operator.arithmetic.rig' });
});

// Every program of tests/run and tests/build (the build programs and the
// programs they build), through the grammar: no line breaks it, the
// parameters, fields and results written `name: Type` of every procedure and
// struct get their type coloured, and nothing is coloured as a type but the
// names its structs, unions and enums are declared with, its $T parameters,
// its generic structs' type parameters and its type aliases.
check('the grammar colours the types in every program of tests/run and tests/build', () => {
    const files = [];
    const walk = (dir) => {
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
            const file = path.join(dir, entry.name);
            if (entry.isDirectory()) walk(file);
            else if (entry.name.endsWith('.rig')) files.push(file);
        }
    };
    walk(path.join(root, 'tests', 'run'));
    walk(path.join(root, 'tests', 'build'));
    assert.ok(files.length > 50, `only ${files.length} programs`);

    const sources = new Map(files.map((f) => [f, fs.readFileSync(f, 'utf8')]));
    // The structs, unions and enums a program may name: its own,
    // Preload's, which every program imports (modules/Preload's Allocator,
    // say), and those of the modules a program #imports or #loads. The
    // predeclared enum Operating_System, which no file declares (spec 2.5),
    // has a scope of its own, support.type.rig.
    const modules = [];
    const walkModules = (dir) => {
        if (!fs.existsSync(dir)) return;
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
            const file = path.join(dir, entry.name);
            if (entry.isDirectory()) walkModules(file);
            else if (entry.name.endsWith('.rig')) modules.push(fs.readFileSync(file, 'utf8'));
        }
    };
    walkModules(path.join(root, 'modules'));
    const typeNames = new Set();
    for (const source of [...sources.values(), ...modules]) {
        for (const m of source.matchAll(/\b([A-Za-z_]\w*)\s*::\s*(?:struct|union|enum|enum_flags)\b/g)) typeNames.add(m[1]);
        // And a generic procedure's type parameters, $T (spec 7.11), and a
        // generic struct's, K in `Map :: struct (K: Type, V: Type)` (spec
        // 3.23), as `keys: [..]K;` colours its K as a type.
        for (const m of source.matchAll(/\$([A-Za-z_]\w*)/g)) typeNames.add(m[1]);
        for (const m of source.matchAll(/\b[A-Za-z_]\w*\s*::\s*struct\s*\(([^)]*)\)/g)) {
            for (const p of m[1].matchAll(/([A-Za-z_]\w*)\s*:\s*Type\b/g)) typeNames.add(p[1]);
        }
    }
    assert.ok(typeNames.has('Vec2') && typeNames.has('Node') && typeNames.has('Mode'));
    // And a type alias's name (spec 3.22), as `v: V` colours its V as a type,
    // learned from the given sources into `names`: a constant whose value is a
    // type written with #type, or a procedure type written on one line as a
    // signature (its '(' holding nothing or starting with a parameter, or its
    // ')' followed by '->', as the grammar's rule reads it) with no body and
    // no directive but #c_call; or one whose value is a name, after any '*'
    // and '[...]', that is a type's, or such a name with arguments, a generic
    // struct's instance, `Int_Pair :: Pair(int, int);` (spec 3.23), or a
    // module's, `V :: J.Vec2;` (spec 2.14). NAME :: X; is an alias when X is a
    // type: a built-in one, or one of the names known, an alias's included,
    // declared in any order, so the look goes on until it finds no more. A
    // constant naming a value, `ADD :: add;` or `VERBOSE :: true;`, is none,
    // nor is a value in parentheses, `N :: (1 + 2);`.
    const builtIn = new RegExp(`^(?:${grammar().repository.types.match})$`);
    const learnAliases = (from, names) => {
        const aliases = [];   // [NAME, X] of each NAME :: X;, after any '*' and '[...]'
        for (const source of from) {
            for (const m of source.matchAll(/\b([A-Za-z_]\w*)\s*::\s*(?:\*\s*|\[[^\][]*\]\s*)*(?:[A-Za-z_]\w*\s*\.\s*)?([A-Za-z_]\w*)\s*(?:\([^;{}\n]*\)\s*)?;/g)) aliases.push([m[1], m[2]]);
            for (const m of source.matchAll(/\b([A-Za-z_]\w*)\s*::\s*#type\b/g)) names.add(m[1]);
            const signature = /^[ \t]*([A-Za-z_]\w*)[ \t]*::[ \t]*\((?:[ \t]*\)|[ \t]*(?:using[ \t]+)?\$?[A-Za-z_]\w*[ \t]*:(?!:)|[^;{#\n]*\)[ \t]*->)[^;{#\n]*(?:#c_call\b[^;{#\n]*)?;/gm;
            for (const m of source.matchAll(signature)) names.add(m[1]);
        }
        for (let found = true; found; ) {
            found = false;
            for (const [name, value] of aliases) {
                if (names.has(name) || !(builtIn.test(value) || names.has(value))) continue;
                names.add(name);
                found = true;
            }
        }
    };
    // The modules' aliases may be named by any program that imports them;
    // a program's own only by it, so a local alias of one (`x :: s8;`)
    // doesn't let another colour its x as a type.
    const shared = new Set(typeNames);
    learnAliases(modules, shared);
    // Preload's Allocator_Proc, a procedure type's alias, is learned from
    // its signature, so a program's own parameter of that type colours it.
    assert.ok(shared.has('Allocator_Proc'), 'Preload\'s Allocator_Proc is not learned as a type');
    // A constant whose value starts with a parenthesis, as a value offset
    // Basic's tables once had, is no signature.
    const offset = new Set();
    learnAliases(['VALUE_OFFSET :: (size_of(Entry) + 7) & ~7;'], offset);
    assert.ok(!offset.has('VALUE_OFFSET'), 'VALUE_OFFSET is learned as a type');

    const typeScopes = new Set([TYPE, PRIMITIVE, 'support.type.rig']);
    const checked = {};   // file -> procedure -> the parameters and results checked
    for (const [file, source] of sources) {
        const name = path.relative(root, file).replace(/\\/g, '/');
        const names = new Set(shared);
        learnAliases([source], names);
        let lines;
        assert.doesNotThrow(() => (lines = tokenize(source)), name);
        lines.forEach((tokenized, n) => {
            const where = `${name}:${n + 1}: ${tokenized.text}`;
            const text = tokenized.text;
            // Each name coloured as a type is a struct's, a union's, an
            // enum's, a $T parameter's, a generic struct's type
            // parameter's or a type alias's.
            // (A word in a string may be split by an escape: \there.)
            for (const m of text.matchAll(/\b[A-Za-z_]\w*\b/g)) {
                const scopes = tokenized.scopes[m.index];
                if (scopes[scopes.length - 1] !== TYPE) continue;
                assert.strictEqual(scopeAt(tokenized, m.index, m[0].length), TYPE, where);
                assert.ok(names.has(m[0]), `${where}: ${m[0]} is coloured as a type`);
            }
            const procedure = /^\s*([A-Za-z_]\w*)\s*::\s*\(/.exec(text);
            const count = (what) => {
                if (!procedure) return;
                const byProcedure = (checked[name] = checked[name] || {});
                byProcedure[procedure[1]] = (byProcedure[procedure[1]] || 0) + what;
            };
            // name: Type, with prefixes, outside comments and strings; a
            // module's type, J.Value, its J the named import's (spec 2.14).
            for (const m of text.matchAll(/\b([A-Za-z_]\w*)\s*(:)(?![:=])\s*((?:\*\s*|\[[^\][]*\]\s*)*)(?:[A-Za-z_]\w*\s*\.\s*)?([A-Za-z_]\w*)/g)) {
                const colon = m.index + m[0].indexOf(':', m[1].length);
                if (scopeAt(tokenized, colon, 1) !== 'punctuation.separator.colon.rig') continue;
                const type = m.index + m[0].length - m[4].length;
                if (/\bfor\s*(?:\*\s*)?$/.test(text.slice(0, m.index))) {
                    // A for loop's iterator, and its sequence or range.
                    assert.strictEqual(scopeAt(tokenized, type, m[4].length) === TYPE, false, `${where}: ${m[4]} is coloured as a type`);
                    continue;
                }
                assert.strictEqual(scopeAt(tokenized, m.index, m[1].length), null, `${where}: the name ${m[1]}`);
                assert.ok(typeScopes.has(scopeAt(tokenized, type, m[4].length)), `${where}: the type ${m[4]}`);
                count(1);
            }
            // -> Type, Type {: each result, of a procedure whose parameters
            // and results hold no procedure type.
            const results = /^\s*[A-Za-z_]\w*\s*::\s*\([^()]*\)\s*->\s*\(?([^{;#()]*)/d.exec(text);
            if (results) {
                let at = results.indices[1][0];
                for (const part of results[1].split(',')) {
                    const t = /([A-Za-z_]\w*)\s*$/.exec(part);
                    assert.ok(t, `${where}: a result`);
                    assert.ok(typeScopes.has(scopeAt(tokenized, at + t.index, t[1].length)), `${where}: the result ${t[1]}`);
                    at += part.length + 1;
                    count(1);
                }
            }
        });
    }
    // The specification's examples, which the website colours with this
    // grammar too: none breaks it.
    const spec = fs.readFileSync(path.join(root, 'docs', 'rig-spec.md'), 'utf8');
    const examples = [...spec.matchAll(/^```rig[^\n]*\n([\s\S]*?)^```/gm)].map((m) => m[1]);
    assert.ok(examples.length > 20, `only ${examples.length} examples in docs/rig-spec.md`);
    examples.forEach((example, i) => assert.doesNotThrow(() => tokenize(example), `docs/rig-spec.md's example ${i + 1}`));

    // Some known procedures, every parameter and result of them checked.
    const known = {
        'tests/run/struct_copies.rig': { show: 1, bump: 2, swap: 4, f: 2 },
        'tests/run/acceptance_2b.rig': { push: 3, malloc: 2 },
        'tests/run/constant_data.rig': { length: 2, sum: 2 },
        'tests/run/procedure_values.rig': { add: 3 },
        'tests/build/options/sums.rig': { bounds: 2, flipped: 2, fibonacci: 2 },
    };
    for (const [file, procedures] of Object.entries(known)) {
        for (const [procedure, n] of Object.entries(procedures)) {
            assert.strictEqual((checked[file] || {})[procedure], n, `${file}: ${procedure}'s parameters and results`);
        }
    }
});

// --- The rig.lock and options file grammars ---------------------------------

// A rig.lock (spec 10.9) and rig bindings' options file (spec 10.10,
// Appendix A.5) are read a line at a time, as these grammars colour them: a
// word that is wrong by its line's shape alone is invalid.illegal, and what
// needs other lines (a module line out of place, a name twice) is rig's to
// say. Their scopes:
const LOCK = {
    comment: 'comment.line.number-sign.rig-lock',
    format: 'keyword.other.format.rig-lock',
    version: 'constant.numeric.format.rig-lock',
    module: 'keyword.other.module.rig-lock',
    name: 'entity.name.namespace.rig-lock',
    url: 'markup.underline.link.rig-lock',
    gitea: 'storage.modifier.gitea.rig-lock',
    tag: 'string.unquoted.tag.rig-lock',
    checksum: 'constant.numeric.checksum.rig-lock',
    via: 'keyword.other.via.rig-lock',
    comma: 'punctuation.separator.comma.rig-lock',
    invalid: 'invalid.illegal.rig-lock',
};
const OPTIONS = {
    comment: 'comment.line.number-sign.rig-options',
    option: 'keyword.other.option.rig-options',
    tag: 'storage.type.tag.rig-options',
    cName: 'entity.name.function.c.rig-options',
    accessor: 'punctuation.accessor.rig-options',
    parameter: 'variable.parameter.rig-options',
    result: 'keyword.other.return.rig-options',
    type: 'entity.name.type.rig-options',
    operator: 'keyword.operator.rig-options',
    number: 'constant.numeric.rig-options',
    directive: 'keyword.other.directive.rig-options',
    punctuation: 'punctuation.rig-options',
    rigName: 'variable.other.rig.rig-options',
    invalid: 'invalid.illegal.rig-options',
};

// The selectors of VS Code's default themes (Dark Modern, Light Modern,
// Dark+, Light+ and the two High Contrast ones, in its extension
// theme-defaults) that match these grammars' words, each with a colour in
// all six. A scope none of them matches, such as constant.other.tag or
// entity.name.c, is shown in the text's own colour there. So is
// keyword.operator, though keyword matches it: each theme gives it the
// text's own colour, or nearly, and colours only word-like operators
// (keyword.operator.new, .sizeof, .cast and the like).
const THEME_COLOURED = [
    'comment',
    'keyword',
    'storage',
    'string',
    'constant.numeric',
    'entity.name.function',
    'entity.name.namespace',
    'entity.name.type',
    'variable',
    'invalid',
];

check('every word the lock and options grammars name is coloured by VS Code\'s default themes', () => {
    // Punctuation and a RigType's `*` and `->` are left plain, as the
    // themes leave every symbol operator, and the URL is underlined, which
    // every theme does.
    const plain = [LOCK.url, LOCK.comma, OPTIONS.accessor, OPTIONS.operator, OPTIONS.punctuation];
    for (const scope of [...Object.values(LOCK), ...Object.values(OPTIONS)]) {
        if (plain.includes(scope)) continue;
        assert.ok(THEME_COLOURED.some((selector) => scope.startsWith(`${selector}.`)), `${scope} gets no colour`);
    }
});

// The text of each run of characters whose innermost scope is `invalid` in
// the tokenized `lines`, after checking that every character but a blank has
// a scope besides the file's: what `where` names is coloured throughout.
function invalidWords(lines, invalid, where) {
    const words = [];
    lines.forEach(({ text, scopes }, n) => {
        let run = '';
        for (let i = 0; i <= text.length; i++) {
            const blank = i === text.length || /[ \t\r]/.test(text[i]);
            if (!blank) assert.ok(scopes[i].length > 1, `${where}:${n + 1}: ${JSON.stringify(text[i])} at column ${i + 1} of ${JSON.stringify(text)} has no scope`);
            if (!blank && scopes[i][scopes[i].length - 1] === invalid) {
                run += text[i];
            } else if (run) {
                words.push(run);
                run = '';
            }
        }
    });
    return words;
}

const HEX = '0123456789abcdef'.repeat(4);   // a checksum's 64 digits
const SUM = `sha256-${HEX}`;

check('package.json contributes rig-lock by name and rig-options by extension, with their grammars and the # comment', () => {
    const contributes = readJson('package.json').contributes;
    const language = (id) => contributes.languages.find((l) => l.id === id);
    const grammarOf = (id) => contributes.grammars.find((g) => g.language === id);
    assert.deepStrictEqual(language('rig-lock'), {
        id: 'rig-lock',
        aliases: ['Rig Lock'],
        filenames: ['rig.lock'],
        configuration: './language-configuration-hash.json',
    });
    assert.deepStrictEqual(language('rig-options'), {
        id: 'rig-options',
        aliases: ['Rig Bindings Options'],
        extensions: ['.options'],
        configuration: './language-configuration-hash.json',
    });
    assert.deepStrictEqual(grammarOf('rig-lock'), {
        language: 'rig-lock',
        scopeName: 'source.rig-lock',
        path: './syntaxes/rig-lock.tmLanguage.json',
    });
    assert.deepStrictEqual(grammarOf('rig-options'), {
        language: 'rig-options',
        scopeName: 'source.rig-options',
        path: './syntaxes/rig-options.tmLanguage.json',
    });
    // Each grammar names itself as package.json does.
    assert.strictEqual(lockGrammar().scopeName, LOCK_SCOPE);
    assert.strictEqual(optionsGrammar().scopeName, OPTIONS_SCOPE);
    // Ctrl+/ toggles a # comment, and an options file's types match their
    // brackets.
    assert.deepStrictEqual(readJson('language-configuration-hash.json'), {
        comments: { lineComment: '#' },
        brackets: [['[', ']'], ['(', ')']],
    });
});

check('the lock grammar colours every line of the repository\'s locks', () => {
    const locks = trackedFiles((file) => path.basename(file) === 'rig.lock');
    assert.ok(locks.length >= 26, `only ${locks.length} locks`);
    // The two that rig refuses for a word of their own: a format it doesn't
    // read, and a checksum too short.
    const refused = {
        'tests/projects/bad_lock/rig.lock': ['2'],
        'tests/projects/bad_dependency/rig.lock': ['sha256-AB'],
    };
    for (const file of locks) {
        const name = path.relative(root, file).replace(/\\/g, '/');
        const lines = tokenizeLock(fs.readFileSync(file, 'utf8'));
        assert.deepStrictEqual(invalidWords(lines, LOCK.invalid, name), refused[name] || [], `${name}'s invalid words`);
    }
});

check('the lock grammar colours a lock\'s words', () => {
    const json = `json  https://github.com/WoozChucky/rig-json  v0.1.0  ${SUM}`;
    // `json` again in the URL's rig-json.
    assertScopes(json, {
        json: [LOCK.name, LOCK.url],
        'https://github.com/WoozChucky/rig-json': LOCK.url,
        'v0.1.0': LOCK.tag,
        [SUM]: LOCK.checksum,
    }, tokenizeLock);
    assertScopes(`${json}  via chess,json`, {
        json: [LOCK.name, LOCK.url, LOCK.name],
        chess: LOCK.name,
        via: LOCK.via,
        ',': LOCK.comma,
        [SUM]: LOCK.checksum,
    }, tokenizeLock);
    assertScopes('# rig.lock: written by rig get; commit it\nrig.lock 1\nmodule shapes', {
        written: LOCK.comment,
        'rig.lock': [LOCK.comment, LOCK.format],
        1: LOCK.version,
        module: LOCK.module,
        shapes: LOCK.name,
    }, tokenizeLock);
    // Leading blanks and tabs are a blank's, as rig reads them.
    assertScopes(`\t lib\thttps://h/o/r v1 ${SUM}  `, { lib: LOCK.name, v1: LOCK.tag, [SUM]: LOCK.checksum }, tokenizeLock);

    // The gitea marker, taken only with a tag and a checksum after it;
    // otherwise gitea is the tag. A file:// URL can't have it.
    assertScopes(`x https://h/o/r gitea v1 ${SUM}`, { gitea: LOCK.gitea, v1: LOCK.tag, x: LOCK.name }, tokenizeLock);
    assertScopes(`x https://h/o/r gitea v1 ${SUM} via y`, { gitea: LOCK.gitea, v1: LOCK.tag, y: LOCK.name }, tokenizeLock);
    assertScopes(`x https://h/o/r gitea ${SUM}`, { gitea: LOCK.tag, [SUM]: LOCK.checksum }, tokenizeLock);
    assertScopes(`x file://h/o/r gitea v1 ${SUM}`, { gitea: LOCK.invalid, v1: LOCK.tag, 'file://h/o/r': LOCK.url }, tokenizeLock);
    // Five words whose fifth isn't a checksum: gitea isn't the marker, so
    // the line is of no shape, and wrong throughout.
    for (const line of [`x https://h/o/r gitea v1 sha256-AB`, `x https://h/o/r gitea v1 ${SUM}x`]) {
        for (const word of line.split(' ')) assertScopes(line, { [word]: LOCK.invalid }, tokenizeLock);
    }

    // A library may be named module: its line is a dependency's.
    assertScopes(`module https://h/o/rig-module v1 ${SUM}`, { module: [LOCK.name, LOCK.url] }, tokenizeLock);
    // A module line with more than its name is wrong throughout; a
    // module's name is a module's, never program or Preload.
    for (const word of ['module', 'shapes', '#', 'mine']) {
        assertScopes('module shapes # mine', { [word]: LOCK.invalid }, tokenizeLock);
    }
    assertScopes('module program', { module: LOCK.module, program: LOCK.invalid }, tokenizeLock);
    assertScopes('module Preload', { module: LOCK.module, Preload: LOCK.invalid }, tokenizeLock);
    assertScopes('module x-y', { 'x-y': LOCK.invalid }, tokenizeLock);
    assertScopes('module', { module: LOCK.invalid }, tokenizeLock);

    // A dependency's name likewise.
    for (const name of ['x-y', 'program', 'Preload', '_x', '1x']) {
        assertScopes(`${name} https://h/o/r v1 ${SUM}`, { [name]: LOCK.invalid, v1: LOCK.tag, [SUM]: LOCK.checksum }, tokenizeLock);
    }
    assertScopes(`Basic https://h/o/r v1 ${SUM}`, { Basic: LOCK.name }, tokenizeLock);
    // A name that only starts with program or Preload is a module's.
    assertScopes(`programs https://h/o/r v1 ${SUM}`, { programs: LOCK.name }, tokenizeLock);
    assertScopes('module Preloader', { module: LOCK.module, Preloader: LOCK.name }, tokenizeLock);

    // Tags, as lock_tag_is_valid takes them (load.cpp).
    for (const tag of ['release/1.0', 'v1', 'a./b', 'a@b', 'v1.0-rc.1', 'héllo']) {
        assertScopes(`lib https://h/o/r ${tag} ${SUM}`, { [tag]: LOCK.tag }, tokenizeLock);
    }
    for (const tag of ['a..b', 'v1.lock', 'x/y.lock/z', '.x', 'x/.y', 'x.', '/x', 'x/', 'a//b', '@', 'a@{b', 'a~b', 'a^b', 'a:b', 'a?b', 'a*b', 'a[b', 'a\\b', 'a\x01b', 'a\x7fb']) {
        assertScopes(`lib https://h/o/r ${tag} ${SUM}`, { [tag]: LOCK.invalid, [SUM]: LOCK.checksum }, tokenizeLock);
    }

    // Checksums: sha256- and 64 lowercase hex digits.
    for (const sum of ['sha256-AB', `sha256-${HEX.toUpperCase()}`, `sha256-${HEX}0`, `sha256-${HEX.slice(1)}`, `sha512-${HEX}`]) {
        assertScopes(`lib https://h/o/r v1 ${sum}`, { [sum]: LOCK.invalid, v1: LOCK.tag }, tokenizeLock);
    }

    // via's list: module names joined by ','. program is none, first or
    // later, but programs is, and so is Preload.
    for (const list of ['a,,b', ',a', 'a,', 'a-b', 'a,program', 'program', 'program,a']) {
        assertScopes(`lib https://h/o/r v1 ${SUM} via ${list}`, { [list]: LOCK.invalid, via: LOCK.via }, tokenizeLock);
    }
    assertScopes(`lib https://h/o/r v1 ${SUM} via programs,Preload`, { programs: LOCK.name, ',': LOCK.comma, Preload: LOCK.name }, tokenizeLock);

    // A line of no dependency's shape is wrong throughout: a URL rig
    // doesn't fetch from, five words, a sixth that isn't via.
    for (const line of [`lib ftp://x v1 ${SUM}`, `lib https://h/o/r v1 ${SUM} x`, `lib https://h/o/r v1 ${SUM} by a`, 'lib https://h/o/r v1']) {
        for (const word of line.split(' ')) assertScopes(line, { [word]: LOCK.invalid }, tokenizeLock);
    }

    // The format line: rig.lock and 1.
    assertScopes('rig.lock 2', { 'rig.lock': LOCK.format, 2: LOCK.invalid }, tokenizeLock);
    assertScopes('rig.lock 1 x', { 'rig.lock': LOCK.invalid, 1: LOCK.invalid, x: LOCK.invalid }, tokenizeLock);
    assertScopes('rig.lock 10', { 'rig.lock': LOCK.format, 10: LOCK.invalid }, tokenizeLock);

    // A comment may start after blanks, as rig skips them.
    assertScopes('  # x', { x: LOCK.comment }, tokenizeLock);

    // A carriage return alone between words is a blank to rig, which reads
    // the line (and so does the view's parser), but a line break to VS
    // Code: its two lines are each of no shape, every word wrong.
    const cr = `lib\rhttps://h/o/r v1 ${SUM}`;
    for (const word of ['lib', 'https://h/o/r', 'v1', SUM]) assertScopes(cr, { [word]: LOCK.invalid }, tokenizeLock);

    // CRLF line breaks and a byte order mark change nothing. This checks
    // the tokenizer here, which, as VS Code does, takes both off before the
    // grammar sees a line.
    const lf = fs.readFileSync(path.join(root, 'tests', 'projects', 'via_dependencies', 'rig.lock'), 'utf8');
    assert.ok(!lf.includes('\r') && !lf.startsWith('﻿'));
    const crlf = '﻿' + lf.replace(/\n/g, '\r\n');
    assert.deepStrictEqual(tokenizeLock(crlf), tokenizeLock(lf));
    assert.deepStrictEqual(invalidWords(tokenizeLock(crlf), LOCK.invalid, 'via_dependencies with CRLF'), []);
});

check('the options grammar colours the repository\'s options files and the spec\'s example', () => {
    const files = trackedFiles((file) => file.endsWith('.options')).map((file) => path.relative(root, file).replace(/\\/g, '/'));
    assert.deepStrictEqual(files, ['modules/raylib/raylib.options', 'tests/libraries/bindings_program/modules/thing/thing.options']);
    const spec = fs.readFileSync(path.join(root, 'docs', 'rig-spec.md'), 'utf8');
    const example = /^```text\n(# raylib's options\n[\s\S]*?)^```/m.exec(spec);
    assert.ok(example, 'docs/rig-spec.md has no options file example');
    assert.strictEqual(example[1].split('\n').filter((l) => l).length, 7);
    const sources = { 'docs/rig-spec.md': example[1] };
    for (const file of files) sources[file] = fs.readFileSync(path.join(root, file), 'utf8');
    for (const [name, source] of Object.entries(sources)) {
        assert.deepStrictEqual(invalidWords(tokenizeOptions(source), OPTIONS.invalid, name), [], `${name}'s invalid words`);
    }

    assertScopes(example[1], {
        raylib: OPTIONS.comment,
        skip: OPTIONS.option,
        type: OPTIONS.option,
        rename: OPTIONS.option,
        TraceLog: OPTIONS.cName,
        struct: [OPTIONS.tag, OPTIONS.tag],
        rAudioBuffer: OPTIONS.cName,
        IsKeyDown: OPTIONS.cName,
        key: OPTIONS.parameter,
        KeyboardKey: OPTIONS.type,
        GetKeyPressed: OPTIONS.cName,
        return: OPTIONS.result,
        CloseWindow: OPTIONS.cName,
        close_window: OPTIONS.rigName,
        stat: OPTIONS.cName,
        stat_t: OPTIONS.rigName,
    }, tokenizeOptions);
    assertScopes(sources['tests/libraries/bindings_program/modules/thing/thing.options'], {
        thing_skipped: OPTIONS.cName,
        thing_old_name: OPTIONS.cName,
        thing_new_name: OPTIONS.rigName,
        thing_key_typed: OPTIONS.cName,
        KeyboardKey: OPTIONS.type,
    }, tokenizeOptions);

    assertScopes('type IsKeyDown.key KeyboardKey', {
        type: OPTIONS.option,
        IsKeyDown: OPTIONS.cName,
        '.': OPTIONS.accessor,
        key: OPTIONS.parameter,
        KeyboardKey: OPTIONS.type,
    }, tokenizeOptions);
    assertScopes('type GetKeyPressed.return KeyboardKey', { return: OPTIONS.result, GetKeyPressed: OPTIONS.cName }, tokenizeOptions);
    assertScopes('type SetTraceLogCallback.callback (level:s32,text:*u8)->bool#c_call', {
        SetTraceLogCallback: OPTIONS.cName,
        callback: OPTIONS.parameter,
        '(': OPTIONS.punctuation,
        ')': OPTIONS.punctuation,
        ':': [OPTIONS.punctuation, OPTIONS.punctuation],
        ',': OPTIONS.punctuation,
        s32: OPTIONS.type,
        '*': OPTIONS.operator,
        u8: OPTIONS.type,
        '->': OPTIONS.operator,
        bool: OPTIONS.type,
        '#c_call': OPTIONS.directive,
    }, tokenizeOptions);
    assertScopes('type Image.data [4]u8', { '[': OPTIONS.punctuation, 4: OPTIONS.number, ']': OPTIONS.punctuation, u8: OPTIONS.type }, tokenizeOptions);
    assertScopes('type Model.meshes *J.Mesh', {
        J: OPTIONS.type,
        Mesh: OPTIONS.type,
        '*': OPTIONS.operator,
        '.': [OPTIONS.accessor, OPTIONS.punctuation],
    }, tokenizeOptions);
    assertScopes('rename struct stat stat_t', { struct: OPTIONS.tag, stat: OPTIONS.cName, stat_t: OPTIONS.rigName }, tokenizeOptions);
    assertScopes('skip union u', { union: OPTIONS.tag, u: OPTIONS.cName }, tokenizeOptions);
    assertScopes('  skip\tenum e  ', { enum: OPTIONS.tag, e: OPTIONS.cName }, tokenizeOptions);
    // A C name may be a Rig keyword, but never a tag's keyword, on either
    // side of a member's dot; one that only starts with one is a C name.
    assertScopes('skip context', { skip: OPTIONS.option, context: OPTIONS.cName }, tokenizeOptions);
    assertScopes('skip struct', { struct: OPTIONS.invalid }, tokenizeOptions);
    assertScopes('rename enum x', { enum: OPTIONS.invalid, x: OPTIONS.rigName }, tokenizeOptions);
    assertScopes('type struct.x T', { 'struct.x': OPTIONS.invalid }, tokenizeOptions);
    assertScopes('type f.struct T', { 'f.struct': OPTIONS.invalid }, tokenizeOptions);
    assertScopes('skip structure', { structure: OPTIONS.cName }, tokenizeOptions);
    // A comment may start after blanks, as rig skips them.
    assertScopes('  # x', { x: OPTIONS.comment }, tokenizeOptions);

    // A word that's wrong in a line of an option's shape.
    assertScopes('skip x-y', { 'x-y': OPTIONS.invalid }, tokenizeOptions);
    assertScopes('rename a b-c', { a: OPTIONS.cName, 'b-c': OPTIONS.invalid }, tokenizeOptions);
    assertScopes('rename a 1b', { a: OPTIONS.cName, '1b': OPTIONS.invalid }, tokenizeOptions);
    for (const member of ['f', 'f.x.y', 'f.', '.x', '1f.x']) {
        assertScopes(`type ${member} T`, { [member]: OPTIONS.invalid, T: OPTIONS.type }, tokenizeOptions);
    }
    // A Rig type's characters, as bindings_is_type_text takes them; its
    // brackets' matching, and where its ',' and ':' are, are rig's to judge.
    for (const rigType of ['s32;', 'a-b', 'a>b', '-', '#run', '#c_callx', '"x"', '{}']) {
        assertScopes(`type f.x ${rigType}`, { [rigType]: OPTIONS.invalid, f: OPTIONS.cName }, tokenizeOptions);
    }

    // A line of no option's shape is wrong throughout.
    for (const line of ['skp TraceLog', 'skip', 'rename a', 'skip a b', 'type f.x', 'type f.x T U', 'rename a b c']) {
        for (const word of line.split(' ')) assertScopes(line, { [word]: OPTIONS.invalid }, tokenizeOptions);
    }
});

// --- extension.js: commands, tasks, settings --------------------------------

// The names extension.js passes, as string literals, to one of VS Code's
// register functions: registerCommand('rig.buildFile', ...) gives
// 'rig.buildFile'. A name kept in a variable wouldn't be seen, so the
// extension writes them out in the calls.
function registered(fn) {
    const re = new RegExp(`\\b${fn}\\(\\s*['"]([^'"]+)['"]`, 'g');
    return [...read('extension.js').matchAll(re)].map((m) => m[1]);
}

// The Libraries view's commands, which run rig get, rig remove and rig fetch.
const LIBRARY_COMMANDS = ['rig.addLibrary', 'rig.removeLibrary', 'rig.fetchLibraries'];

check('every command in package.json is registered by extension.js', () => {
    const contributes = readJson('package.json').contributes;
    const commands = (contributes.commands || []).map((c) => c.command);
    assert.deepStrictEqual(commands.sort(), [
        'rig.addLibrary',
        'rig.buildFile',
        'rig.debugFile',
        'rig.fetchLibraries',
        'rig.removeLibrary',
        'rig.runFile',
    ]);
    assert.deepStrictEqual(registered('registerCommand').sort(), commands);
    // Menus may only name declared commands. A file's command shows on .rig
    // files only; a library's, which runs rig, in a trusted workspace only.
    for (const [menu, items] of Object.entries(contributes.menus || {})) {
        for (const item of items) {
            assert.ok(commands.includes(item.command), `menu ${menu} names an unknown ${item.command}`);
            const wanted = LIBRARY_COMMANDS.includes(item.command)
                ? /(^|&& )isWorkspaceTrusted\b/
                : /\b(editorLangId|resourceLangId) == rig\b/;
            assert.match(item.when || '', wanted, `menu ${menu}: ${item.command}`);
        }
    }
});

// Add and Fetch in the view's title, Fetch's the refresh button; both on a
// project's node, when the view has several; Remove on a library rig get
// added, inline and in its context menu, never on one brought in via
// another; and all three in the Command Palette, in a Rig workspace. Each
// in a trusted workspace only, as each runs rig.
check('package.json offers Add, Remove and Fetch in the Libraries view and the Command Palette', () => {
    const { commands, menus } = readJson('package.json').contributes;
    assert.deepStrictEqual(commands.filter((c) => LIBRARY_COMMANDS.includes(c.command)), [
        { command: 'rig.addLibrary', category: 'Rig', title: 'Add Library', icon: '$(add)' },
        { command: 'rig.removeLibrary', category: 'Rig', title: 'Remove Library', icon: '$(trash)' },
        { command: 'rig.fetchLibraries', category: 'Rig', title: 'Fetch Libraries', icon: '$(refresh)' },
    ]);
    const trusted = 'rig.libraries.relevant && isWorkspaceTrusted';
    assert.deepStrictEqual(menus.commandPalette.filter((m) => LIBRARY_COMMANDS.includes(m.command)), [
        { command: 'rig.addLibrary', when: trusted },
        { command: 'rig.removeLibrary', when: trusted },
        { command: 'rig.fetchLibraries', when: trusted },
    ]);
    const view = 'view == rigLibraries && isWorkspaceTrusted';
    assert.deepStrictEqual(menus['view/title'], [
        { command: 'rig.addLibrary', when: view, group: 'navigation@1' },
        { command: 'rig.fetchLibraries', when: view, group: 'navigation@2' },
    ]);
    const project = 'view == rigLibraries && viewItem == rigProject && isWorkspaceTrusted';
    const direct = 'view == rigLibraries && viewItem == rigLibrary.direct && isWorkspaceTrusted';
    assert.deepStrictEqual(menus['view/item/context'], [
        { command: 'rig.addLibrary', when: project, group: 'inline@1' },
        { command: 'rig.fetchLibraries', when: project, group: 'inline@2' },
        { command: 'rig.removeLibrary', when: direct, group: 'inline' },
        { command: 'rig.removeLibrary', when: direct, group: '1_library' },
    ]);
});

check('every task type in package.json has a provider in extension.js', () => {
    const definitions = readJson('package.json').contributes.taskDefinitions || [];
    assert.deepStrictEqual(definitions.map((d) => d.type), ['rig']);
    assert.deepStrictEqual(registered('registerTaskProvider'), ['rig']);
    // The values tasks.json may give `command`; extension.js handles each.
    const source = read('extension.js');
    assert.deepStrictEqual(definitions[0].properties.command.enum, ['build', 'run', 'test']);
    for (const command of definitions[0].properties.command.enum) {
        assert.ok(source.includes(`'${command}'`), `extension.js never mentions the task command '${command}'`);
    }
    // Its tasks report through the problem matchers package.json declares.
    assert.ok(source.includes("'$rig'"), "extension.js doesn't use the problem matcher '$rig'");
    assert.ok(source.includes("'$rig-runtime'"), "extension.js doesn't use the problem matcher '$rig-runtime'");
});

check('the setting rig.compilerPath is declared and read', () => {
    const properties = readJson('package.json').contributes.configuration.properties;
    assert.strictEqual(properties['rig.compilerPath'].type, 'string');
    assert.strictEqual(properties['rig.compilerPath'].default, '');
    assert.ok(read('extension.js').includes("'compilerPath'"), "extension.js never reads 'compilerPath'");
});

// The settings rig lsp gets (serverSettings): when it checks, the window's,
// onType, onSave or off; how long a check may run, since a #run runs code
// while checking (spec 7.8) that may never finish, and the main file of a
// workspace folder's program, each a resource setting, so each folder has
// its own. Each description says what rig lsp does with it.
check('the settings rig.check, rig.checkTimeout and rig.main are declared', () => {
    const properties = readJson('package.json').contributes.configuration.properties;
    const check = properties['rig.check'];
    assert.ok(check, 'package.json declares no setting rig.check');
    assert.strictEqual(check.type, 'string');
    assert.deepStrictEqual(check.enum, ['onType', 'onSave', 'off']);
    assert.strictEqual(check.default, 'onType');
    assert.strictEqual(check.scope, undefined, 'rig.check is the window\'s');
    assert.strictEqual((check.enumDescriptions || []).length, 3, 'one description per value');
    const timeout = properties['rig.checkTimeout'];
    assert.ok(timeout, 'package.json declares no setting rig.checkTimeout');
    assert.strictEqual(timeout.type, 'number');
    assert.strictEqual(timeout.default, 10);
    assert.strictEqual(timeout.minimum, 0);
    assert.strictEqual(timeout.scope, 'resource');
    const main = properties['rig.main'];
    assert.ok(main, 'package.json declares no setting rig.main');
    assert.strictEqual(main.type, 'string');
    assert.strictEqual(main.default, '');
    assert.strictEqual(main.scope, 'resource');
    for (const [name, setting] of Object.entries({ check, checkTimeout: timeout, main })) {
        assert.match(setting.markdownDescription || '', /`rig lsp`/, `rig.${name}'s description doesn't name rig lsp`);
        assert.ok(read('extension.js').includes(`'${name}'`), `extension.js never reads '${name}'`);
    }
});

// The files rig lsp leaves out of the workspace's programs, globs relative to
// a workspace folder, and whether the editor asks it for inlay hints, off
// by default (design section 5: off in VS Code, on when a client asks).
// Both resource settings: each folder has its own.
check('package.json declares rig.exclude and rig.inlayHints', () => {
    const properties = readJson('package.json').contributes.configuration.properties;
    const exclude = properties['rig.exclude'];
    assert.ok(exclude, 'package.json declares no setting rig.exclude');
    assert.strictEqual(exclude.type, 'array');
    assert.deepStrictEqual(exclude.items, { type: 'string' });
    assert.deepStrictEqual(exclude.default, []);
    assert.strictEqual(exclude.scope, 'resource');
    const hints = properties['rig.inlayHints'];
    assert.ok(hints, 'package.json declares no setting rig.inlayHints');
    assert.strictEqual(hints.type, 'boolean');
    assert.strictEqual(hints.default, false);
    assert.strictEqual(hints.scope, 'resource');
    for (const [name, setting] of Object.entries({ exclude, inlayHints: hints })) {
        assert.match(setting.markdownDescription || '', /`rig lsp`/, `rig.${name}'s description doesn't name rig lsp`);
        assert.ok(read('extension.js').includes(`'${name}'`), `extension.js never reads '${name}'`);
    }
    assert.match(exclude.markdownDescription, /each folder's globs apply in all of them/);
});

// Opening this repository in VS Code has rig lsp leave out the some 800
// programs of tests/ and examples/, each a program of its own (rig's own
// modules/ it leaves out by itself, when the repository's bin/rig runs it);
// a test opened is still checked, alone. The file is JSON with comments, as
// VS Code reads it.
check('Rig\'s .vscode/settings.json leaves tests and examples out of rig lsp', () => {
    const text = fs.readFileSync(path.join(root, '.vscode', 'settings.json'), 'utf8');
    const json = text.replace(/^\s*\/\/.*$/gm, '');
    assert.deepStrictEqual(JSON.parse(json), { 'rig.exclude': ['tests/**', 'examples/**'] });
});

// --- Debugging: package.json ------------------------------------------------

// VS Code lets the editor's gutter set breakpoints only in the languages
// some extension lists under `breakpoints`; Microsoft's C/C++ extension
// lists C, C++ and a few others, not Rig.
check('breakpoints are enabled for rig', () => {
    assert.deepStrictEqual(readJson('package.json').contributes.breakpoints, [{ language: 'rig' }]);
});

// The debug type `rig`: what launch.json may say about it, and what VS Code
// writes into a new launch.json (initialConfigurations) or offers when one
// is edited (configurationSnippets). Every configuration needs a type, a
// request and a name, or VS Code refuses it.
check('the rig debugger is declared', () => {
    const debuggers = readJson('package.json').contributes.debuggers || [];
    assert.strictEqual(debuggers.length, 1, 'package.json declares one debugger');
    const rig = debuggers[0];
    assert.strictEqual(rig.type, 'rig');
    assert.strictEqual(rig.label, 'Rig');
    assert.deepStrictEqual(rig.languages, ['rig']);
    const properties = rig.configurationAttributes.launch.properties;
    assert.deepStrictEqual(Object.keys(properties).sort(), ['args', 'file']);
    assert.strictEqual(properties.file.type, 'string');
    assert.strictEqual(properties.args.type, 'array');
    for (const p of Object.values(properties)) assert.ok(p.description, 'a launch attribute has no description');
    const configurations = [...rig.initialConfigurations, ...rig.configurationSnippets.map((s) => s.body)];
    assert.ok(rig.initialConfigurations.length > 0 && rig.configurationSnippets.length > 0);
    for (const c of configurations) {
        assert.strictEqual(c.type, 'rig', JSON.stringify(c));
        assert.strictEqual(c.request, 'launch', JSON.stringify(c));
        assert.ok(typeof c.name === 'string' && c.name, JSON.stringify(c));
    }
    for (const s of rig.configurationSnippets) assert.ok(s.label && s.description, `a snippet has no label or description`);
});

check('registered debug configuration providers', () => {
    assert.deepStrictEqual(registered('registerDebugConfigurationProvider'), ['rig']);
});

// VS Code starts the extension when it needs the `rig` type resolved (F5,
// a launch.json entry), when it writes a new launch.json, and for the
// command.
check('activation events cover debugging', () => {
    const events = readJson('package.json').activationEvents;
    for (const event of ['onDebugResolve:rig', 'onDebugInitialConfigurations', 'onCommand:rig.debugFile']) {
        assert.ok(events.includes(event), `no activation event ${event}`);
    }
});

// --- Debugging: debug.js ----------------------------------------------------

// The part of debugging that needs no VS Code: where the program is, and the
// launch configuration of Microsoft's C/C++ extension that debugs it. It
// takes the platform as an argument, so each is checked on any.
function debugModule() {
    return require(path.join(extension, 'debug.js'));
}

check('programPath and debugConfiguration for win32', () => {
    const { programPath, debugConfiguration } = debugModule();
    const dir = 'C:\\work\\rig';
    const built = 'C:\\Temp\\rig-debug\\rig-0123456789ab';
    assert.strictEqual(programPath('win32', 'C:\\work\\rig\\tests\\x.rig', dir), path.win32.join(dir, 'x.exe'));
    assert.strictEqual(programPath('win32', 'C:\\work\\rig\\X.RIG', dir), path.win32.join(dir, 'X.exe'));
    // The program where it was built, run in the workspace folder.
    assert.deepStrictEqual(debugConfiguration('win32', 'C:\\work\\rig\\tests\\x.rig', built, dir, ['a', 'b']), {
        type: 'cppvsdbg',
        request: 'launch',
        name: 'Rig: debug x',
        program: path.win32.join(built, 'x.exe'),
        args: ['a', 'b'],
        cwd: dir,
        console: 'integratedTerminal',
    });
});

check('programPath and debugConfiguration for linux', () => {
    const { programPath, debugConfiguration } = debugModule();
    const dir = '/home/me/rig';
    const built = '/tmp/rig-debug-1000/rig-0123456789ab';
    assert.strictEqual(programPath('linux', '/home/me/rig/tests/x.rig', dir), path.posix.join(dir, 'x'));
    // A name that's only `.rig` keeps it, as rig does.
    assert.strictEqual(programPath('linux', '/home/me/.rig', dir), path.posix.join(dir, '.rig'));
    assert.deepStrictEqual(debugConfiguration('linux', '/home/me/rig/tests/x.rig', built, dir, []), {
        type: 'cppdbg',
        request: 'launch',
        name: 'Rig: debug x',
        program: path.posix.join(built, 'x'),
        args: [],
        cwd: dir,
        MIMode: 'gdb',
        setupCommands: [{ text: '-enable-pretty-printing', ignoreFailures: true }],
        externalConsole: false,
    });
});

// lldb instead of gdb, and nothing said to it: -enable-pretty-printing is a
// command of gdb's.
check('programPath and debugConfiguration for darwin', () => {
    const { programPath, debugConfiguration } = debugModule();
    const dir = '/Users/me/rig';
    const built = '/tmp/rig-debug-501/rig-0123456789ab';
    assert.strictEqual(programPath('darwin', '/Users/me/rig/tests/x.rig', dir), path.posix.join(dir, 'x'));
    assert.deepStrictEqual(debugConfiguration('darwin', '/Users/me/rig/tests/x.rig', built, dir, ['a']), {
        type: 'cppdbg',
        request: 'launch',
        name: 'Rig: debug x',
        program: path.posix.join(built, 'x'),
        args: ['a'],
        cwd: dir,
        MIMode: 'lldb',
        externalConsole: false,
    });
});

// The configuration launched: debugConfiguration's attributes over the
// given configuration's, which keeps the rest, all but its `file`; the
// given one is left as it was.
check('launchConfiguration keeps what the extension doesn\'t set', () => {
    const { debugConfiguration, launchConfiguration } = debugModule();
    const generated = debugConfiguration('linux', '/home/me/x.rig', '/tmp/rig-debug-1000/me-0123456789ab', '/home/me', ['a']);
    const config = { type: 'rig', name: 'mine', file: 'x.rig', args: ['b'], preLaunchTask: 'p', noDebug: true };
    assert.deepStrictEqual(launchConfiguration(config, generated), { ...generated, preLaunchTask: 'p', noDebug: true });
    assert.deepStrictEqual(Object.keys(config), ['type', 'name', 'file', 'args', 'preLaunchTask', 'noDebug']);
});

// Issue #104: a program built to be debugged is built outside the
// workspace, in a directory of the system's temporary one that's the
// workspace folder's own: the same one each time, another for another
// folder, named after the folder (a name that's only a root has none). On
// Windows a folder named in another case, or with '/', is the same folder.
// On Linux the temporary directory, /tmp, is every user's, so the folders'
// directories are in one of the user's own, named by their uid: another
// user's is another directory.
check('debugBuildDirectory is the folder\'s own, under the temporary directory', () => {
    const { debugBuildDirectory } = debugModule();
    const linux = debugBuildDirectory('linux', '/home/me/rig', '/tmp', 1000);
    assert.match(linux, /^\/tmp\/rig-debug-1000\/rig-[0-9a-f]{12}$/);
    assert.strictEqual(debugBuildDirectory('linux', '/home/me/rig', '/tmp', 1000), linux);
    assert.notStrictEqual(debugBuildDirectory('linux', '/home/you/rig', '/tmp', 1000), linux);
    assert.notStrictEqual(debugBuildDirectory('linux', '/home/me/Rig', '/tmp', 1000), linux);
    assert.match(debugBuildDirectory('linux', '/home/me/rig', '/tmp', 1001), /^\/tmp\/rig-debug-1001\/rig-[0-9a-f]{12}$/);
    assert.match(debugBuildDirectory('linux', '/', '/tmp', 0), /^\/tmp\/rig-debug-0\/[0-9a-f]{12}$/);
    // Windows' temporary directory is the user's own already, and Node
    // gives no uid there (-1).
    const windows = debugBuildDirectory('win32', 'C:\\Work\\Rig', 'C:\\Temp', -1);
    assert.match(windows, /^C:\\Temp\\rig-debug\\Rig-[0-9a-f]{12}$/);
    assert.strictEqual(debugBuildDirectory('win32', 'c:/work/rig', 'C:\\Temp', -1).toLowerCase(), windows.toLowerCase());
    assert.notStrictEqual(debugBuildDirectory('win32', 'C:\\Work\\Other', 'C:\\Temp', -1), windows);
});

// The user's own directory of debug builds on Linux, under the shared /tmp,
// is used only when it's a directory (not a symlink to one) that the user
// owns: one another user made first, to have programs built where they
// can swap them, is refused, as is anything else at its name.
check('a directory of debug builds that isn\'t the user\'s own is refused', () => {
    const { foreignDirectory } = debugModule();
    const stat = (kind, uid) => ({ uid, isDirectory: () => kind === 'directory', isSymbolicLink: () => kind === 'symlink' });
    assert.strictEqual(foreignDirectory(stat('directory', 1000), 1000), null);
    assert.match(foreignDirectory(stat('directory', 1001), 1000), /belongs to another user \(uid 1001\)/);
    assert.match(foreignDirectory(stat('symlink', 1000), 1000), /is a symbolic link/);
    assert.match(foreignDirectory(stat('file', 1000), 1000), /isn't a directory/);
});

// What a file passes to require().
function requires(file) {
    return [...read(file).matchAll(/\brequire\(\s*['"]([^'"]+)['"]\s*\)/g)].map((m) => m[1]);
}

// The extension's own modules extension.js requires ('./debug'), as files
// of this folder ('debug.js'), in alphabetical order.
function ownModules() {
    return requires('extension.js')
        .filter((name) => name.startsWith('./'))
        .map((name) => path.posix.normalize(name.endsWith('.js') ? name : `${name}.js`))
        .sort();
}

// One npm package, the language client, which bundle.js bundles with the
// rest: VS Code's API, the client, Node's own modules and the extension's
// own files only. debug.js and libraries.js don't need VS Code at all, so
// this file can test them as they are.
check('extension.js requires only vscode, the language client, Node\'s built-in modules and its own', () => {
    const builtIn = ['child_process', 'crypto', 'path', 'fs', 'os'];
    const required = requires('extension.js');
    assert.ok(required.includes('vscode'), 'extension.js never requires vscode');
    assert.ok(required.includes('vscode-languageclient/node'), 'extension.js never requires vscode-languageclient/node');
    assert.deepStrictEqual(ownModules(), ['debug.js', 'libraries.js']);
    for (const name of required) {
        const allowed = name === 'vscode' || name === 'vscode-languageclient/node' || name.startsWith('./') || builtIn.includes(name);
        assert.ok(allowed, `extension.js requires '${name}'`);
    }
    for (const file of ['debug.js', 'libraries.js']) {
        for (const name of requires(file)) {
            assert.ok(builtIn.includes(name), `${file} requires '${name}'`);
        }
    }
    // bundle.js isn't part of the extension: it runs esbuild, at packing.
    for (const name of requires('bundle.js')) {
        assert.ok(['esbuild', 'fs', 'path'].includes(name), `bundle.js requires '${name}'`);
    }
});

// Node parses the files without running them: a syntax error shows here
// rather than when VS Code loads the extension, or when it's packed.
check('node --check extension.js, debug.js, libraries.js and bundle.js', () => {
    for (const file of ['extension.js', 'debug.js', 'libraries.js', 'bundle.js']) {
        const result = require('child_process').spawnSync(process.execPath, ['--check', path.join(extension, file)], {
            encoding: 'utf8',
        });
        assert.strictEqual(result.status, 0, `${file}: ${result.stderr}`);
    }
});

// --- Packaging -------------------------------------------------------------

// The extension's files each install script packs, from its one list:
// install.sh's `files="..."` and install.bat's `set "FILES=..."`.
function packedFiles(script, re) {
    const m = read(script).match(re);
    assert.ok(m, `${script} has no list of files`);
    return m[1].trim().split(/\s+/).map((f) => f.replace(/\\/g, '/'));
}

check('both install scripts pack the same files, every one package.json needs', () => {
    const sh = packedFiles('install.sh', /^files="([^"]*)"/m);
    const bat = packedFiles('install.bat', /^set "FILES=([^"]*)"/m);
    assert.deepStrictEqual(bat, sh, 'install.bat and install.sh list different files');
    // out/ is the bundle's, which the scripts write before packing; it
    // isn't in the repository.
    for (const f of sh) {
        if (!f.startsWith('out/')) assert.ok(fs.existsSync(path.join(extension, f)), `${f} is packed but missing`);
    }

    // Every file package.json points VS Code at (the bundle, which holds
    // extension.js's modules), the bundle's notices, and the README the
    // manifest shows as the extension's page.
    const p = readJson('package.json');
    const needed = [
        p.main,
        'out/THIRD-PARTY-NOTICES.txt',
        ...p.contributes.languages.map((l) => l.configuration),
        ...p.contributes.grammars.map((g) => g.path),
        ...p.contributes.snippets.map((s) => s.path),
        'README.md',
    ].map((f) => path.posix.normalize(f));
    for (const f of needed) assert.ok(sh.includes(f), `the install scripts don't pack ${f}`);

    // Each script installs the packages from the lockfile, then bundles,
    // every time: a .vsix is never packed from a stale bundle.
    // install.bat calls npm, a batch file (npm.cmd), with `call`, or it
    // wouldn't come back, and stops if either fails. (CI runs install.sh;
    // nothing runs install.bat but by hand.)
    const order = (script, ci, bundle) => {
        const text = read(script);
        const at = text.indexOf(ci);
        assert.ok(at >= 0, `${script} doesn't run ${ci}`);
        assert.ok(text.indexOf(bundle, at) > at, `${script} doesn't run ${bundle} after ${ci}`);
    };
    order('install.sh', 'npm ci --no-audit --no-fund --loglevel=error', 'npm run bundle');
    order('install.bat', 'call npm ci --no-audit --no-fund --loglevel=error || goto npmfailed', 'call npm run bundle || goto npmfailed');
});

// A .vsix is an Open Packaging Conventions zip: [Content_Types].xml must
// give a content type for every file extension in it.
check('[Content_Types].xml covers every packed file', () => {
    const types = read('vsix/[Content_Types].xml');
    const extensions = new Set(['.vsixmanifest']);
    for (const f of packedFiles('install.sh', /^files="([^"]*)"/m)) extensions.add(path.extname(f));
    for (const ext of extensions) {
        assert.ok(types.includes(`Extension="${ext}"`), `[Content_Types].xml has no type for ${ext} files`);
    }
});

// The extension starts the compiler, so it runs where the files and rig are:
// on the WSL side in a WSL window ("workspace"), falling back to the local
// side ("ui") when there's no remote.
check('extensionKind is workspace first, in package.json and the manifest alike', () => {
    const p = readJson('package.json');
    assert.deepStrictEqual(p.extensionKind, ['workspace', 'ui']);
    const manifest = read('vsix/extension.vsixmanifest');
    const kind = manifest.match(/Id="Microsoft\.VisualStudio\.Code\.ExtensionKind" Value="([^"]*)"/);
    assert.ok(kind, 'the manifest has no ExtensionKind property');
    assert.strictEqual(kind[1], p.extensionKind.join(','));
    // The installer reads these from the manifest, VS Code from package.json.
    const identity = manifest.match(/<Identity [^>]*Id="([^"]*)" Version="([^"]*)" Publisher="([^"]*)"/);
    assert.ok(identity, 'the manifest has no Identity');
    assert.deepStrictEqual(identity.slice(1), [p.name, p.version, p.publisher]);
    // And the description, which the Extensions view shows from either.
    const description = manifest.match(/<Description xml:space="preserve">([^<]*)<\/Description>/);
    assert.ok(description, 'the manifest has no Description');
    assert.strictEqual(description[1], p.description);
    assert.match(p.description, /Libraries view/);
});

// The VS Code the extension needs is engines.vscode's, the client's own
// (the check below): an older one refuses to install it. The README and the
// docs site's install page say which, and must say the same, so a new
// client's engine is raised in all four places (renovate.json's note).
check('the README and site/install.md name the VS Code engines.vscode needs', () => {
    const engine = readJson('package.json').engines.vscode.match(/^\^(\d+\.\d+)\.0$/);
    assert.ok(engine, 'engines.vscode isn\'t ^MAJOR.MINOR.0');
    for (const [file, text] of [
        ['editors/vscode/README.md', read('README.md')],
        ['site/install.md', fs.readFileSync(path.join(root, 'site', 'install.md'), 'utf8')],
    ]) {
        const named = [...text.matchAll(/VS Code (\d+\.\d+) or later/g)].map((m) => m[1]);
        assert.ok(named.length > 0, `${file} doesn't say which VS Code the extension needs`);
        for (const version of named) assert.strictEqual(version, engine[1], `${file} names VS Code ${version}, not ${engine[1]}`);
    }
});

// The README's "Changing it" lists what each version added: raising the
// version adds it there too, last.
check('the README\'s versions end with package.json\'s', () => {
    const line = read('README.md').split('\n').find((l) => l.includes('raises the version in both'));
    assert.ok(line, 'the README has no list of versions');
    const versions = [...line.matchAll(/(?:\(|, )(\d+\.\d+\.\d+) /g)].map((m) => m[1]);
    assert.strictEqual(versions[versions.length - 1], readJson('package.json').version);
});

check('package.json says the extension is limited in an untrusted workspace', () => {
    // Without this, VS Code may turn the whole extension off in Restricted
    // Mode, grammar and snippets included. With it, only what runs code is
    // held back: the tasks (VS Code's own rule), the commands (extension.js
    // checks), rig lsp's #run code (runCompileTimeCode), and a workspace's
    // rig.compilerPath (VS Code ignores it). The description says what
    // still works, and how.
    const trust = ((readJson('package.json').capabilities || {}).untrustedWorkspaces) || {};
    assert.strictEqual(trust.supported, 'limited');
    assert.strictEqual(
        trust.description,
        'Building, running, debugging and adding, removing or fetching libraries need a trusted workspace: they run rig and the program it builds. ' +
            'Errors as you type are shown everywhere, but in Restricted Mode with a rig from outside the workspace and without running the program\'s #run code. ' +
            'The grammar, the snippets and the Libraries view\'s list work everywhere.',
    );
    assert.deepStrictEqual(trust.restrictedConfigurations, ['rig.compilerPath']);
});

check('.gitignore leaves out the extension\'s node_modules and out', () => {
    const lines = fs.readFileSync(path.join(root, '.gitignore'), 'utf8').split(/\r?\n/);
    assert.ok(lines.includes('/editors/vscode/node_modules/'), '.gitignore has no /editors/vscode/node_modules/');
    assert.ok(lines.includes('/editors/vscode/out/'), '.gitignore has no /editors/vscode/out/');
});

// --- The packages and the bundle -------------------------------------------

// The extension's npm packages, exact, and package-lock.json, which `npm ci`
// installs from: every package it brings at one version, from npm's
// registry, with the hash npm checks the download against. The versions
// aren't named here: Renovate's updates change package.json and the lock
// together, and pass as long as the two agree.
check('package.json pins its two packages exactly, and the lockfile every package it brings', () => {
    const p = readJson('package.json');
    assert.deepStrictEqual(Object.keys(p.dependencies), ['vscode-languageclient']);
    assert.deepStrictEqual(Object.keys(p.devDependencies), ['esbuild']);
    for (const version of [...Object.values(p.dependencies), ...Object.values(p.devDependencies)]) {
        assert.match(version, /^\d+\.\d+\.\d+$/);
    }
    const lock = readJson('package-lock.json');
    assert.strictEqual(lock.lockfileVersion, 3);
    // npm ci doesn't mind a stale name or version here, so a version raised
    // in package.json alone would go unseen.
    assert.strictEqual(lock.name, p.name);
    assert.strictEqual(lock.version, p.version);
    assert.strictEqual(lock.packages[''].name, p.name);
    assert.strictEqual(lock.packages[''].version, p.version);
    assert.deepStrictEqual(lock.packages[''].dependencies, p.dependencies);
    assert.deepStrictEqual(lock.packages[''].devDependencies, p.devDependencies);
    for (const [name, version] of Object.entries({ ...p.dependencies, ...p.devDependencies })) {
        assert.strictEqual((lock.packages[`node_modules/${name}`] || {}).version, version, `the lock's ${name} isn't ${version}`);
    }
    for (const [name, entry] of Object.entries(lock.packages)) {
        if (name === '') continue;
        assert.ok(entry.version, `the lock's ${name} has no version`);
        assert.ok(String(entry.resolved).startsWith('https://registry.npmjs.org/'), `the lock's ${name} comes from ${entry.resolved}`);
        assert.ok(String(entry.integrity).startsWith('sha512-'), `the lock's ${name} has the integrity ${entry.integrity}`);
    }
});

// The client throws in a VS Code older than its own engines.vscode, so the
// extension declares the same: VS Code from package.json, the installer
// from the manifest. The lock holds the client's engines, so this needs no
// node_modules.
check('engines.vscode is vscode-languageclient\'s, in package.json and the manifest', () => {
    const p = readJson('package.json');
    const client = readJson('package-lock.json').packages['node_modules/vscode-languageclient'];
    assert.ok(client, 'the lock has no vscode-languageclient');
    assert.strictEqual(p.engines.vscode, client.engines.vscode);
    const engine = read('vsix/extension.vsixmanifest').match(/Id="Microsoft\.VisualStudio\.Code\.Engine" Value="([^"]*)"/);
    assert.ok(engine, 'the manifest has no Engine property');
    assert.strictEqual(engine[1], p.engines.vscode);
});

// bundle.js run into a temporary directory of its own, `fn(dir)` called
// with it, and the directory removed after.
function withBundle(fn) {
    packages();
    return withScratch((dir) => {
        const result = require('child_process').spawnSync(process.execPath, [path.join(extension, 'bundle.js'), dir], {
            encoding: 'utf8',
        });
        assert.strictEqual(result.status, 0, `bundle.js failed: ${result.stderr}`);
        assert.strictEqual(result.stdout, '', 'bundle.js printed something');
        return fn(dir);
    });
}

// The classes vscode-languageclient extends when it's loaded: a bundle that
// holds it needs them in the `vscode` it's given.
const CLIENT_CLASSES = [
    'CancellationError', 'CallHierarchyItem', 'CodeAction', 'CodeLens', 'CompletionItem',
    'Diagnostic', 'DocumentLink', 'InlayHint', 'TypeHierarchyItem', 'SymbolInformation',
];

check('package.json runs out/extension.js, which bundle.js writes', () => {
    const p = readJson('package.json');
    assert.strictEqual(p.main, './out/extension.js');
    assert.strictEqual(p.scripts.bundle, 'node bundle.js');
    const bytes = withBundle((dir) => fs.readFileSync(path.join(dir, 'extension.js')));
    withBundle((dir) => {
        const file = path.join(dir, 'extension.js');
        assert.ok(fs.readFileSync(file).equals(bytes), 'two bundles differ');
        const text = bytes.toString('utf8');
        assert.strictEqual(
            text.split('\n')[0],
            '// Rig\'s VS Code extension, bundled from editors/vscode by bundle.js; the licences of the code of others in it are in THIRD-PARTY-NOTICES.txt.',
        );
        assert.ok(text.includes('require("vscode")'), 'the bundle doesn\'t require vscode');
        assert.ok(!text.includes('require("vscode-languageclient'), 'the bundle requires the client rather than holding it');

        // Not minified, with no source map, for node20: extension.js's
        // activate, deactivate and async functions read as they're written
        // (minifying renames them; an older target rewrites the async ones).
        // No source map, in the bundle or a file beside it.
        const declared = read('extension.js').match(/^(?:async function \w+|function (?:activate|deactivate))\(/gm) || [];
        assert.ok(declared.length >= 3, 'extension.js declares no activate, deactivate or async function');
        for (const head of declared) assert.ok(text.includes(head), `the bundle has no ${head}`);
        assert.ok(!text.includes('sourceMappingURL'), 'the bundle has a source map');
        assert.deepStrictEqual(fs.readdirSync(dir).sort(), ['THIRD-PARTY-NOTICES.txt', 'extension.js'], 'bundle.js wrote more than the bundle and its notices');

        // And laid out as it's written, a statement a line: activate's first
        // three statements, each a line of extension.js, are the bundle's
        // lines after its head, as esbuild prints them (its comments
        // dropped, indented by two spaces, its strings in double quotes).
        // Minifying puts them on one line, or joins the declarations.
        const source = read('extension.js').replace(/\r\n/g, '\n').split('\n');
        const head = source.indexOf('function activate(context) {');
        assert.ok(head >= 0, 'extension.js has no `function activate(context) {` line');
        const first = source.slice(head + 1).filter((line) => !line.trim().startsWith('//')).slice(0, 3);
        for (const line of first) {
            assert.ok(/^ {4}\S.*;$/.test(line) && !line.includes('"'), `activate's statement \`${line.trim()}\` isn't a line of its own, without double quotes`);
        }
        const printed = first.map((line) => `  ${line.trim().replace(/'/g, '"')}`);
        assert.ok(text.includes(['function activate(context) {', ...printed].join('\n')), 'the bundle\'s activate isn\'t laid out as extension.js\'s');

        // Loaded in a Node of its own, with a `vscode` that has only what the
        // client needs to load: nothing of the extension's runs until
        // activate.
        const load = `
            const Module = require('module');
            const resolve = Module._resolveFilename;
            Module._resolveFilename = function (request, ...rest) {
                return request === 'vscode' ? 'vscode' : resolve.call(this, request, ...rest);
            };
            const vscode = { version: '1.91.0' };
            for (const name of ${JSON.stringify(CLIENT_CLASSES)}) vscode[name] = class {};
            require.cache.vscode = { id: 'vscode', filename: 'vscode', loaded: true, exports: vscode };
            const m = require(process.argv[1]);
            console.log(typeof m.activate, typeof m.deactivate);
        `;
        const result = require('child_process').spawnSync(process.execPath, ['-e', load, file], { encoding: 'utf8' });
        assert.strictEqual(result.status, 0, `loading the bundle failed: ${result.stderr}`);
        assert.strictEqual(result.stdout.trim(), 'function function');
    });
});

// A file of a package as bundle.js puts it in the notices: its line endings
// \n, without the blank lines at its end.
function noticeText(file) {
    return fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n').trimEnd();
}

// THIRD-PARTY-NOTICES.txt, packed beside the bundle: a part for each
// package the bundle holds code of, headed `NAME VERSION (LICENSE)`, then
// the package's licence files and its thirdpartynotices.txt, and ended by
// a line of dashes. The packages extension.js may require are the lock's
// that aren't dev: true; esbuild only makes the bundle.
check('the notices give the licence of each package the bundle holds', () => {
    withBundle((dir) => {
        const notices = fs.readFileSync(path.join(dir, 'THIRD-PARTY-NOTICES.txt'), 'utf8');
        const parts = notices.split(`${'-'.repeat(72)}\n`).filter((part) => part.trim());
        const heads = parts.map((part) => part.split('\n')[0]);
        const lock = readJson('package-lock.json');
        for (const [key, entry] of Object.entries(lock.packages)) {
            if (key === '' || entry.dev) continue;
            const name = key.slice(key.lastIndexOf('node_modules/') + 'node_modules/'.length);
            const part = parts[heads.indexOf(`${name} ${entry.version} (${entry.license})`)];
            assert.ok(part, `the notices have no part for ${name} ${entry.version}`);
            const files = fs.readdirSync(path.join(extension, key)).filter((n) => /^(licen[cs]e(\.[a-z]+)?|thirdpartynotices\.txt)$/i.test(n));
            assert.ok(files.some((n) => /^licen/i.test(n)), `${name} has no licence file`);
            for (const n of files) {
                assert.ok(part.includes(noticeText(path.join(extension, key, n))), `the notices' part for ${name} hasn't its ${n}`);
            }
        }
        for (const head of heads) assert.ok(!/^(esbuild|@esbuild\/)/.test(head), `the notices name ${head}`);
    });
});

// bundle.js run in a temporary directory of its own, beside an extension.js
// and the packages of `files` (each path relative to it, with its text):
// `fn(dir, result)` gets spawnSync's result. esbuild is the extension's,
// through NODE_PATH.
function withOwnBundle(files, fn) {
    const modules = packages();
    return withScratch((dir) => {
        fs.copyFileSync(path.join(extension, 'bundle.js'), path.join(dir, 'bundle.js'));
        for (const [file, text] of Object.entries(files)) {
            fs.mkdirSync(path.dirname(path.join(dir, file)), { recursive: true });
            fs.writeFileSync(path.join(dir, file), text);
        }
        const result = require('child_process').spawnSync(process.execPath, [path.join(dir, 'bundle.js'), path.join(dir, 'out')], {
            encoding: 'utf8',
            env: { ...process.env, NODE_PATH: modules },
        });
        return fn(dir, result);
    });
}

// A package of a scratch bundle: its package.json, with `manifest` merged
// in, and an index.js.
function scratchPackage(name, manifest) {
    return {
        [`node_modules/${name}/package.json`]: JSON.stringify({ name, version: '1.0.0', license: 'MIT', main: 'index.js', ...manifest }),
        [`node_modules/${name}/index.js`]: 'module.exports = 1;\n',
    };
}

// What bundle.js does with packages of its own making: each one's part
// holds its licence files and thirdpartynotices.txt, and one it can't
// credit, or an extension.js that doesn't parse, fails it. A package
// nested in another's node_modules is credited as itself, and two versions
// of one name each have a part, in the order of their version strings. A
// bundle of no package's code says so.
check('bundle.js credits each package it bundles, and fails on one it can\'t', () => {
    const dashes = `${'-'.repeat(72)}\n`;
    withOwnBundle({
        'extension.js': "require('credited');\nrequire('@scope/other');\nrequire('inner');\n",
        ...scratchPackage('credited', { version: '1.2.3' }),
        'node_modules/credited/index.js': "module.exports = require('inner');\n",
        'node_modules/credited/LICENSE': 'The licence of credited.\r\n\r\n\r\n',
        'node_modules/credited/ThirdPartyNotices.txt': 'The code of others credited holds.\n',
        'node_modules/credited/README.md': 'Not a notice.\n',
        ...scratchPackage('credited/node_modules/inner', { name: 'inner', version: '2.0.0' }),
        'node_modules/credited/node_modules/inner/LICENSE': 'The licence of inner 2.\n',
        ...scratchPackage('inner'),
        'node_modules/inner/LICENSE': 'The licence of inner 1.\n',
        ...scratchPackage('@scope/other', { license: 'ISC' }),
        'node_modules/@scope/other/LICENCE.md': 'The licence of other.\n',
    }, (dir, result) => {
        assert.strictEqual(result.status, 0, `bundle.js failed: ${result.stderr}`);
        assert.strictEqual(
            fs.readFileSync(path.join(dir, 'out', 'THIRD-PARTY-NOTICES.txt'), 'utf8'),
            `@scope/other 1.0.0 (ISC)\n\nThe licence of other.\n\n${dashes}` +
                `credited 1.2.3 (MIT)\n\nThe licence of credited.\n\nThe code of others credited holds.\n\n${dashes}` +
                `inner 1.0.0 (MIT)\n\nThe licence of inner 1.\n\n${dashes}` +
                `inner 2.0.0 (MIT)\n\nThe licence of inner 2.\n\n${dashes}`,
        );
    });
    withOwnBundle({ 'extension.js': "require('fs');\n" }, (dir, result) => {
        assert.strictEqual(result.status, 0, `bundle.js failed: ${result.stderr}`);
        assert.strictEqual(fs.readFileSync(path.join(dir, 'out', 'THIRD-PARTY-NOTICES.txt'), 'utf8'), 'The bundle holds no code of others.\n');
    });
    const fails = (files, message) => withOwnBundle(files, (dir, result) => {
        assert.strictEqual(result.status, 1, `bundle.js didn't fail: ${result.stderr}`);
        assert.ok(result.stderr.includes(message), `bundle.js said ${result.stderr}`);
    });
    fails({ 'extension.js': "require('bare');\n", ...scratchPackage('bare') }, 'bundle.js: bare 1.0.0 has no licence file in ');
    fails(
        { 'extension.js': "require('old');\n", ...scratchPackage('old', { license: undefined, licenses: [{ type: 'MIT' }] }), 'node_modules/old/LICENSE': 'MIT\n' },
        'bundle.js: old 1.0.0 has no license in its package.json',
    );
    fails({ 'extension.js': 'function (\n' }, 'extension.js:1:');
});

// --- extension.js's behaviour, with a stand-in vscode ----------------------

// extension.js requires 'vscode', which only exists inside VS Code. These
// checks give it a stand-in instead: plain objects with the few parts of
// VS Code's API it uses, whose state each check sets (the active editor,
// the setting, whether the workspace is trusted) and whose calls it records
// (error messages, commands, tasks started). It requires the language
// client too, vscode-languageclient/node, which can't load with the
// stand-in (CLIENT_CLASSES), and gets a stand-in for it as well
// (FakeClient). extension.js exports its helpers as `forTests` for them.
const Module = require('module');
const os = require('os');

class EventEmitter {
    constructor() {
        this.listeners = [];
        this.event = (listener) => {
            this.listeners.push(listener);
            return { dispose() {} };
        };
    }
    fire(value) {
        for (const listener of this.listeners) listener(value);
    }
    dispose() {
        this.listeners = [];
    }
}

const fileUri = (p) => ({ scheme: 'file', fsPath: path.resolve(p), toString: () => `file://${p}` });
const fakeFolder = (p) => ({ uri: fileUri(p), name: path.basename(p), index: 0 });

// What a check sets, and what extension.js did; reset() before each use.
const stub = {};
function reset() {
    Object.assign(stub, {
        folders: [],             // workspace folders
        compilerPath: '',        // the setting rig.compilerPath, where compilerPaths has none
        compilerPaths: {},       // the setting rig.compilerPath, by the path of its workspace folder
        check: 'onType',         // the setting rig.check
        checkTimeout: 10,        // the setting rig.checkTimeout, where checkTimeouts has none
        checkTimeouts: {},       // the setting rig.checkTimeout, by the path of its workspace folder
        mains: {},               // the setting rig.main, by the path of its workspace folder
        exclude: [],             // the setting rig.exclude, where excludes has none
        excludes: {},            // the setting rig.exclude, by the path of its workspace folder
        inlayHints: false,       // the setting rig.inlayHints, where folderInlayHints has none
        folderInlayHints: {},    // the setting rig.inlayHints, by the path of its workspace folder
        trusted: true,           // vscode.workspace.isTrusted
        document: undefined,     // the active editor's document
        documents: [],           // the other open documents
        answers: [],             // what showErrorMessage's and showWarningMessage's buttons answer, in turn
        errors: [],              // the messages showErrorMessage showed
        errorButtons: [],        // and the buttons each had
        warnings: [],            // showWarningMessage's calls: the message, then its options and buttons
        inputs: [],              // what showInputBox's boxes answer, in turn (undefined: Escape)
        inputBoxes: [],          // the options each was shown with, validateInput among them
        picks: [],               // the label of the item showQuickPick's lists answer, in turn
        pickLists: [],           // the items each list offered
        progress: [],            // withProgress's calls: { options, cancel() }, which cancels it
        status: undefined,       // the last setStatusBarMessage's text
        statusTimeout: undefined, // and how long, in ms, it was to show
        outputShown: false,      // whether the output channel Rig was shown
        commands: [],            // executeCommand's calls, but setContext's (in contexts)
        onCommand: () => {},     // what a command does
        executed: [],            // tasks started
        runTasks: false,         // whether executeTask runs them, or only records them
        taskRunner: null,        // instead, what executeTask does: (task, execution) => what it resolves with
        taskOutput: '',          // what the tasks it ran wrote to their terminals
        extensions: ['ms-vscode.cpptools'], // the extensions installed
        debugged: [],            // startDebugging's calls: { folder, config }
        launched: [],            // what each resolved to, as VS Code would launch it
        searches: [],            // findFiles' calls: the arguments of each
        rigs: [],                // the stand-in compilers started (withStandIn): { cwd, args, ended }
        output: [],              // the lines written to the output channel Rig
        channels: [],            // the output channels made, in order (createOutputChannel)
        contexts: {},            // the context keys set with setContext, by name
        clients: [],             // the language clients made (FakeClient), in order
        clientLog: [],           // what they did, in order: 'start N', 'started N' and 'stop N', N a client's index in clients
        clientStart: undefined,  // what each client's start() rejects with, when set: an Error, or a string as the real one's
        clientStartDelay: 0,     // how long, in ms, each client's start() takes
        inlayProviders: [],      // the inlay hint providers the clients' feature gives: { documents, onDidChangeInlayHints }
    });
}
reset();

// What activate() set up once, for every check: the listeners it gave each
// of VS Code's events, by the event's name, the task provider, the debug
// configuration providers, by debug type, the file system watchers it made
// (and those made since), the output channels it made, by name (each
// writes its lines to stub.output), the tree data providers of the views it
// made, and the options each was made with, by the view's id, and its
// context.
const activated = {
    listeners: {},
    taskProvider: null,
    debugProviders: {},
    watchers: [],
    channels: {},
    treeViews: {},
    treeViewOptions: {},
    context: null,
};

function listen(event) {
    return (listener) => {
        const listeners = (activated.listeners[event] = activated.listeners[event] || []);
        listeners.push(listener);
        return {
            dispose() {
                const at = listeners.indexOf(listener);
                if (at >= 0) listeners.splice(at, 1);
            },
        };
    };
}

class Position {
    constructor(line, character) {
        Object.assign(this, { line, character });
    }
}

class Range {
    constructor(start, end) {
        Object.assign(this, { start, end });
    }
}

// A glob pattern within a folder, as createFileSystemWatcher takes it.
// `base` is a WorkspaceFolder or a Uri, as VS Code allows.
class RelativePattern {
    constructor(base, pattern) {
        Object.assign(this, { base, pattern });
    }
}

// The workspace folder `scope` names for getConfiguration: a WorkspaceFolder,
// a folder's Uri, or a file's Uri, whose folder holds it.
function scopeFolder(scope) {
    if (!scope) return undefined;
    const uri = scope.uri || scope;
    return stub.folders.find((f) => f.uri.fsPath === uri.fsPath) || vscodeStub.workspace.getWorkspaceFolder(uri);
}

// The files that make a workspace a Rig one under `dir`, at any depth but
// none under a .build directory: each rig.lock and .rig file.
function rigWorkspaceFiles(dir) {
    const found = [];
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
        const file = path.join(dir, entry.name);
        if (entry.isDirectory()) {
            if (entry.name !== '.build') found.push(...rigWorkspaceFiles(file));
        } else if (entry.name === 'rig.lock' || /\.rig$/i.test(entry.name)) {
            found.push(file);
        }
    }
    return found;
}

// A tree view's item, as VS Code's TreeItem holds it: a label and whether
// it's collapsed, and the rest set on it.
class TreeItem {
    constructor(label, collapsibleState = 0) {
        Object.assign(this, { label, collapsibleState });
    }
}

// An icon of the theme's, by its id, in a colour of the theme's (a
// ThemeColor), if any.
class ThemeIcon {
    constructor(id, color) {
        Object.assign(this, { id, color });
    }
}

class ThemeColor {
    constructor(id) {
        this.id = id;
    }
}

const vscodeStub = {
    EventEmitter,
    Position,
    Range,
    RelativePattern,
    TreeItem,
    TreeItemCollapsibleState: { None: 0, Collapsed: 1, Expanded: 2 },
    ThemeIcon,
    ThemeColor,
    ProgressLocation: { SourceControl: 1, Window: 10, Notification: 15 },
    Uri: { file: fileUri },
    TaskGroup: { Build: 'build' },
    TaskRevealKind: { Always: 1 },
    TaskScope: { Global: 1, Workspace: 2 },
    CustomExecution: class {
        constructor(callback) {
            this.callback = callback;
        }
    },
    Task: class {
        constructor(definition, scope, name, source, execution, problemMatchers) {
            Object.assign(this, { definition, scope, name, source, execution, problemMatchers });
        }
    },
    workspace: {
        get workspaceFolders() {
            return stub.folders;
        },
        get isTrusted() {
            return stub.trusted;
        },
        // The other open documents, and the active editor's.
        get textDocuments() {
            const open = stub.documents.slice();
            if (stub.document && !open.includes(stub.document)) open.push(stub.document);
            return open;
        },
        getWorkspaceFolder: (uri) => stub.folders.find((f) => uri.fsPath.startsWith(f.uri.fsPath + path.sep)),
        // rig.compilerPath, rig.main, rig.checkTimeout, rig.exclude and
        // rig.inlayHints are the scope's folder's (scopeFolder), the
        // window's where the folder has none; rig.check is the same
        // everywhere.
        getConfiguration: (section, scope) => ({
            get: (key, fallback) => {
                const folder = scopeFolder(scope);
                const own = (byFolder) => folder && byFolder[folder.uri.fsPath];
                const either = (byFolder, window) => (own(byFolder) !== undefined ? own(byFolder) : window);
                if (key === 'compilerPath') return either(stub.compilerPaths, stub.compilerPath);
                if (key === 'check') return stub.check;
                if (key === 'checkTimeout') return either(stub.checkTimeouts, stub.checkTimeout);
                if (key === 'main') return either(stub.mains, '');
                if (key === 'exclude') return either(stub.excludes, stub.exclude);
                if (key === 'inlayHints') return either(stub.folderInlayHints, stub.inlayHints);
                return fallback;
            },
        }),
        // Each call is recorded in stub.searches, which the checks compare
        // with the arguments it should be given. It's the Libraries view's
        // search of every folder for a Rig workspace's files: it finds each
        // rig.lock and .rig file not under a .build directory, up to its
        // limit, whatever glob and exclude it's given. (Checking them here
        // would only reject the promise, which the extension takes for a
        // search VS Code couldn't make.)
        findFiles: async (include, ...rest) => {
            stub.searches.push([include, ...rest]);
            return stub.folders.flatMap((f) => rigWorkspaceFiles(f.uri.fsPath)).slice(0, rest[1]).map(fileUri);
        },
        // Each watcher made is recorded in activated.watchers, with its glob
        // pattern, and its name, by which its events are fired: the .rig
        // files', '**/*.rig', fires fsCreate, fsChange and fsDelete, and
        // any other fires watch:create:NAME, watch:change:NAME and
        // watch:delete:NAME, its name the glob, or DIR|GLOB for a
        // RelativePattern. Disposing of one sets its `disposed`, and takes
        // its listeners away, as VS Code's watcher sends no more events.
        createFileSystemWatcher: (pattern) => {
            const name =
                typeof pattern === 'string' ? pattern : `${(pattern.base.uri || pattern.base).fsPath}|${pattern.pattern}`;
            const events =
                name === '**/*.rig'
                    ? ['fsCreate', 'fsChange', 'fsDelete']
                    : ['create', 'change', 'delete'].map((event) => `watch:${event}:${name}`);
            const subscriptions = [];
            const on = (event) => (listener) => {
                const subscription = listen(event)(listener);
                subscriptions.push(subscription);
                return subscription;
            };
            const watcher = {
                pattern,
                name,
                disposed: false,
                onDidCreate: on(events[0]),
                onDidChange: on(events[1]),
                onDidDelete: on(events[2]),
                dispose() {
                    watcher.disposed = true;
                    for (const subscription of subscriptions) subscription.dispose();
                },
            };
            activated.watchers.push(watcher);
            return watcher;
        },
        onDidOpenTextDocument: listen('open'),
        onDidChangeTextDocument: listen('change'),
        onDidSaveTextDocument: listen('save'),
        onDidCloseTextDocument: listen('close'),
        onDidChangeConfiguration: listen('configuration'),
        onDidGrantWorkspaceTrust: listen('trust'),
        onDidChangeWorkspaceFolders: listen('folders'),
    },
    window: {
        get activeTextEditor() {
            return stub.document ? { document: stub.document } : undefined;
        },
        showErrorMessage: (message, ...buttons) => {
            stub.errors.push(message);
            stub.errorButtons.push(buttons);
            return Promise.resolve(stub.answers.shift());
        },
        showWarningMessage: (message, ...rest) => {
            stub.warnings.push([message, ...rest]);
            return Promise.resolve(stub.answers.shift());
        },
        // An input box answers stub.inputs' next text. VS Code takes no
        // answer its validateInput refuses, so neither does this.
        showInputBox: (options = {}) => {
            stub.inputBoxes.push(options);
            const answer = stub.inputs.shift();
            if (answer !== undefined && options.validateInput) {
                const refused = options.validateInput(answer);
                if (refused) assert.fail(`the input box refuses '${answer}': ${refused}`);
            }
            return Promise.resolve(answer);
        },
        // A quick pick answers the item labelled stub.picks' next label, or
        // undefined (Escape) when there's none.
        showQuickPick: (items) => {
            stub.pickLists.push(items);
            const label = stub.picks.shift();
            return Promise.resolve(items.find((item) => item.label === label));
        },
        setStatusBarMessage: (text, timeout) => {
            stub.status = text;
            stub.statusTimeout = timeout;
            return { dispose() {} };
        },
        // Runs `task` at once, with a token a check cancels through
        // stub.progress: as when the notification's Cancel is pressed.
        withProgress: (options, task) => {
            const cancelled = new EventEmitter();
            const token = { isCancellationRequested: false, onCancellationRequested: cancelled.event };
            stub.progress.push({
                options,
                cancel() {
                    token.isCancellationRequested = true;
                    cancelled.fire();
                },
            });
            return Promise.resolve(task({ report() {} }, token));
        },
        // Each channel made is recorded in stub.channels too, with the
        // options it was made with; disposing of one sets its `disposed`.
        // A channel disposed of takes no more lines: VS Code's throws. Its
        // appendLine writes to stub.output; a log channel's levels (info(),
        // error() and the rest, which the language client writes with) to
        // the channel's own `lines`.
        createOutputChannel: (name, options) => {
            const open = () => {
                if (channel.disposed) throw new Error('Channel has been closed');
            };
            const channel = {
                name,
                options,
                disposed: false,
                lines: [],
                appendLine: (line) => {
                    open();
                    stub.output.push(line);
                },
                show: () => (stub.outputShown = true),
                dispose() {
                    channel.disposed = true;
                },
            };
            for (const level of ['trace', 'debug', 'info', 'warn', 'error']) {
                channel[level] = (line) => {
                    open();
                    channel.lines.push(line);
                };
            }
            activated.channels[name] = channel;
            stub.channels.push(channel);
            return channel;
        },
        // The view's tree data provider is recorded, by the view's id, and
        // the options it was made with.
        createTreeView: (id, options) => {
            activated.treeViews[id] = options.treeDataProvider;
            activated.treeViewOptions[id] = options;
            return { dispose() {} };
        },
        onDidChangeActiveTextEditor: listen('activeEditor'),
        onDidChangeWindowState: listen('windowState'),
    },
    commands: {
        registerCommand: (name, fn) => {
            stub.registered = stub.registered || {};
            stub.registered[name] = fn;
            return { dispose() {} };
        },
        // setContext sets a context key, in stub.contexts; every other
        // command is recorded in stub.commands, and does what stub.onCommand
        // does.
        executeCommand: (...args) => {
            if (args[0] === 'setContext') {
                stub.contexts[args[1]] = args[2];
                return Promise.resolve();
            }
            stub.commands.push(args);
            return Promise.resolve(stub.onCommand(...args));
        },
    },
    tasks: {
        registerTaskProvider: (type, provider) => {
            activated.taskProvider = provider;
            return { dispose() {} };
        },
        // As VS Code does with a CustomExecution task, when stub.runTasks
        // is set: makes its pseudoterminal from the definition, opens it, and
        // when it closes, fires onDidEndTaskProcess with the execution this
        // returned and the status it closed with, then onDidEndTask. A
        // check that sets stub.taskRunner does what that does instead.
        executeTask: async (task) => {
            stub.executed.push(task);
            const execution = { task };
            if (stub.taskRunner) return stub.taskRunner(task, execution);
            if (!stub.runTasks) return execution;
            const terminal = await task.execution.callback(task.definition);
            terminal.onDidWrite((text) => (stub.taskOutput += text));
            terminal.onDidClose((exitCode) => {
                fire('endTaskProcess', { execution, exitCode });
                fire('endTask', { execution });
            });
            terminal.open();
            return execution;
        },
        onDidEndTaskProcess: listen('endTaskProcess'),
        onDidEndTask: listen('endTask'),
    },
    debug: {
        registerDebugConfigurationProvider: (type, provider) => {
            activated.debugProviders[type] = provider;
            return { dispose() {} };
        },
        // As VS Code starts a session: the configuration goes to the
        // provider of its type, and again while the type changes; what's
        // left is launched by its type's debugger (recorded here), unless a
        // provider returned undefined, which cancels it.
        startDebugging: async (folder, config) => {
            stub.debugged.push({ folder, config });
            let resolved = config;
            for (let seen = new Set(); resolved && activated.debugProviders[resolved.type] && !seen.has(resolved.type); ) {
                seen.add(resolved.type);
                resolved = await activated.debugProviders[resolved.type].resolveDebugConfiguration(folder, resolved);
            }
            if (!resolved) return false;
            stub.launched.push(resolved);
            return true;
        },
    },
    extensions: {
        getExtension: (id) => (stub.extensions.includes(id) ? { id } : undefined),
    },
};

// The client's states (its `state`), as vscode-languageclient numbers them.
const CLIENT_STATE = { Stopped: 1, Running: 2, Starting: 3, StartFailed: 4 };

// The stand-in for vscode-languageclient's LanguageClient, which starts no
// server: it's pushed to stub.clients, and records how it was made, whether
// it was started and stopped (stub.clientLog has the order across clients),
// and the notifications it was asked to send. As the real one does:
//
// - its start() asks for clientOptions.initializationOptions, and keeps the
//   answer as `initialized`; it resolves, after stub.clientStartDelay ms,
//   or fails with stub.clientStart when that's set (the real one rejects
//   with a string when it can't spawn the server). A start that fails says
//   so itself first, as an error shown whatever revealOutputChannelOn says
//   (error() with 'force');
// - its stop() refuses (throws) to stop a client that isn't running: one
//   starting, or whose start failed. Stopping one that's starting still
//   ends its server, as the real one's does: that start fails at once;
// - its state is one of CLIENT_STATE's;
// - it logs to clientOptions.outputChannel, or, without one, to a channel
//   of its own, named clientOptions.outputChannelName, which it makes as
//   it starts or logs an error, and disposes of as it stops, when it does.
//
// getFeature('textDocument/inlayHint') gives the inlay hint feature (any
// other, nothing), whose getProvider(document) gives the first of
// stub.inlayProviders whose `documents` hold the document, as the real one
// gives the first whose document selector matches it.
// createDefaultErrorHandler gives a handler whose answers say they're the
// default's.
class FakeClient {
    constructor(id, name, serverOptions, clientOptions) {
        Object.assign(this, { id, name, serverOptions, clientOptions, started: false, stopped: false, notifications: [] });
        this.state = CLIENT_STATE.Stopped;
        this.index = stub.clients.length;
        stub.clients.push(this);
    }
    get outputChannel() {
        if (!this.channel) {
            this.channel =
                this.clientOptions.outputChannel ||
                vscodeStub.window.createOutputChannel(this.clientOptions.outputChannelName || this.name, { log: true });
        }
        return this.channel;
    }
    async start() {
        stub.clientLog.push(`start ${this.index}`);
        this.state = CLIENT_STATE.Starting;
        this.outputChannel.info(`starting ${this.name}`);
        const options = this.clientOptions.initializationOptions;
        this.initialized = typeof options === 'function' ? options() : options;
        // The wait ends early when stop() ends the server meanwhile.
        if (stub.clientStartDelay) {
            await new Promise((resolve) => {
                const timer = setTimeout(resolve, stub.clientStartDelay);
                this.end = () => {
                    clearTimeout(timer);
                    resolve();
                };
            });
        }
        const failure = this.ended ? new Error('the server ended') : stub.clientStart;
        if (failure !== undefined) {
            this.state = CLIENT_STATE.StartFailed;
            this.error(`${this.name} client: couldn't create connection to server.`, failure, 'force');
            throw failure;
        }
        this.state = CLIENT_STATE.Running;
        this.started = true;
        stub.clientLog.push(`started ${this.index}`);
    }
    async stop() {
        stub.clientLog.push(`stop ${this.index}`);
        if (this.state !== CLIENT_STATE.Running && this.state !== CLIENT_STATE.Stopped) {
            if (this.state === CLIENT_STATE.Starting && this.end) {
                this.ended = true;
                this.end();
            }
            throw new Error(`Client is not running and can't be stopped. It's current state is: ${this.state}`);
        }
        this.state = CLIENT_STATE.Stopped;
        this.stopped = true;
        if (this.channel && this.channel !== this.clientOptions.outputChannel) this.channel.dispose();
        this.channel = undefined;
    }
    error(message, data, showNotification = true) {
        this.outputChannel.error(message);
        if (showNotification === 'force') vscodeStub.window.showErrorMessage(message, 'Go to output');
    }
    createDefaultErrorHandler() {
        return { error: () => ({ action: 'the default error action' }), closed: () => ({ action: 'the default close action' }) };
    }
    async sendNotification(method, params) {
        this.notifications.push({ method, params });
    }
    getFeature(method) {
        if (method !== 'textDocument/inlayHint') return undefined;
        return { getProvider: (document) => stub.inlayProviders.find((p) => p.documents.includes(document)) };
    }
}

const clientStub = {
    LanguageClient: FakeClient,
    TransportKind: { stdio: 0 },
    RevealOutputChannelOn: { Never: 4 },
    State: CLIENT_STATE,
    ErrorAction: { Continue: 1, Shutdown: 2 },
    CloseAction: { DoNotRestart: 1, Restart: 2 },
};

// Loads extension.js with the stand-ins as 'vscode' and
// 'vscode-languageclient/node', once, and activates it.
let loaded = null;
function loadExtension() {
    if (loaded) return loaded;
    const resolve = Module._resolveFilename;
    const standIns = { vscode: vscodeStub, 'vscode-languageclient/node': clientStub };
    Module._resolveFilename = function (request, ...rest) {
        return request in standIns ? request : resolve.call(this, request, ...rest);
    };
    for (const [name, exports] of Object.entries(standIns)) {
        require.cache[name] = { id: name, filename: name, loaded: true, exports };
    }
    loaded = require(path.join(extension, 'extension.js'));
    activated.context = { subscriptions: [] };
    loaded.activate(activated.context);
    assert.ok(loaded.forTests, 'extension.js exports no forTests');
    return loaded;
}

// Activates the extension again, on a context of its own, for a check of
// its language server, with the stand-ins as they are set: `fn(server,
// context)` gets the RigServer it made, once its first start is over. The
// workspace is taken for a Rig one, and the server started (start()), as
// the extension does once it finds a Rig file; with `start` false it isn't,
// and fn gets it once the activation's own search for those files is over.
// Its listeners are its own: those of the first activation (loadExtension)
// hear none of the events fired meanwhile, so no other server acts on
// them. After, it's deactivated and its context disposed of, as VS Code
// does, and the first activation's listeners, view, channel, providers and
// commands are put back: they're the ones the other checks read and run.
async function withActivation(fn, start = true) {
    const { activate, deactivate, forTests } = loadExtension();
    const kept = {
        listeners: activated.listeners,
        taskProvider: activated.taskProvider,
        debugProviders: { ...activated.debugProviders },
        channels: { ...activated.channels },
        treeViews: { ...activated.treeViews },
        treeViewOptions: { ...activated.treeViewOptions },
        registered: { ...stub.registered },
    };
    activated.listeners = {};
    const context = { subscriptions: [] };
    try {
        activate(context);
        const server = forTests.server();
        if (start) {
            await server.start();
        } else {
            await until('the search for Rig files', () => stub.searches.length > 0);
            await settle();
            await server.refresh();
        }
        return await fn(server, context);
    } finally {
        await deactivate();
        for (const subscription of context.subscriptions) subscription.dispose();
        stub.registered = kept.registered;
        delete kept.registered;
        Object.assign(activated, kept);
    }
}

// A scratch directory, removed after `fn`.
function withScratch(fn) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-check-'));
    try {
        return fn(dir);
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

// withScratch for an async fn: the directory is removed once it's done.
async function withAsyncScratch(fn) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-check-'));
    try {
        return await fn(dir);
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

check('a file under a directory named ..cache is inside the folder', () => {
    const { isInside } = loadExtension().forTests;
    const dir = path.resolve('w');
    assert.strictEqual(isInside(path.join(dir, '..cache', 'a.rig'), dir), true);
    assert.strictEqual(isInside(path.join(dir, '..x'), dir), true);
    assert.strictEqual(isInside(path.join(dir, 'a', 'b.rig'), dir), true);
    assert.strictEqual(isInside(path.join(dir, '..', 'a.rig'), dir), false);
    assert.strictEqual(isInside(path.join(dir, '..'), dir), false);
    assert.strictEqual(isInside(dir, dir), false);
});

// '${workspaceFolder}/bin/rig' outside a folder would otherwise become
// '/bin/rig', a real path at the root on Linux: another rig than the one
// the setting means.
check('rig.compilerPath with ${workspaceFolder} and no folder is an error', () => {
    const { findCompiler } = loadExtension().forTests;
    reset();
    stub.compilerPath = '${workspaceFolder}/bin/rig';
    const found = findCompiler(path.resolve('a.rig'), undefined);
    assert.ok(found.error, `found ${found.compiler}`);
    assert.match(found.error, /\$\{workspaceFolder\}/);
    assert.match(found.error, /isn't in a workspace folder/);
    // Likewise a relative path, which is taken from the folder.
    stub.compilerPath = 'bin/rig';
    const relative = findCompiler(path.resolve('a.rig'), undefined);
    assert.ok(relative.error, `found ${relative.compiler}`);
    assert.match(relative.error, /isn't in a workspace folder/);
    // rig lsp's compiler is looked for with no file: with no folder open,
    // that's what's said.
    assert.deepStrictEqual(findCompiler(undefined, undefined), {
        error: 'The setting rig.compilerPath is "bin/rig", a path relative to the workspace folder, but no folder is open.',
    });
    stub.compilerPath = '${workspaceFolder}/bin/rig';
    assert.deepStrictEqual(findCompiler(undefined, undefined), {
        error: 'The setting rig.compilerPath is "${workspaceFolder}/bin/rig", which uses ${workspaceFolder}, but no folder is open.',
    });
    reset();
});

// settings.json may hold any JSON as rig.compilerPath: null is no setting,
// and what isn't a string is no path, an error rather than another rig.
check('rig.compilerPath that isn\'t a string is an error, and null is none', () => {
    const { findCompiler } = loadExtension().forTests;
    withScratch((dir) => {
        reset();
        const rig = fakeRig(dir);
        const folder = fakeFolder(dir);
        stub.folders = [folder];
        stub.compilerPath = null;
        assert.deepStrictEqual(findCompiler(path.join(dir, 'a.rig'), folder), { compiler: rig });
        assert.deepStrictEqual(findCompiler(undefined, folder), { compiler: rig });
        stub.compilerPath = [rig];
        assert.deepStrictEqual(findCompiler(path.join(dir, 'a.rig'), folder), {
            error: `The setting rig.compilerPath is ${JSON.stringify([rig])}, which isn't a path.`,
        });
        reset();
    });
});

// On Windows a program is NAME.exe, and the setting may leave off the .exe
// as a shell lets you; elsewhere nothing is added.
check('rig.compilerPath may leave off .exe on Windows', () => {
    const { findCompiler } = loadExtension().forTests;
    withScratch((dir) => {
        reset();
        fs.writeFileSync(path.join(dir, 'rig.exe'), '');
        fs.chmodSync(path.join(dir, 'rig.exe'), 0o755);
        const folder = fakeFolder(dir);
        stub.folders = [folder];
        for (const setting of [path.join(dir, 'rig'), 'rig', '${workspaceFolder}/rig']) {
            // A bare name is looked for on the PATH, so make it relative.
            stub.compilerPath = setting === 'rig' ? './rig' : setting;
            const found = findCompiler(path.join(dir, 'a.rig'), folder);
            if (process.platform === 'win32') {
                assert.deepStrictEqual(found, { compiler: path.join(dir, 'rig.exe') }, setting);
            } else {
                assert.ok(found.error, `${setting}: found ${found.compiler}`);
            }
        }
    });
});

check('a relative task file with no workspace folder is an error', () => {
    const { taskFile } = loadExtension().forTests;
    reset();
    const relative = taskFile({ type: 'rig', command: 'build', file: 'hello.rig' }, undefined);
    assert.ok(relative.error, `took ${relative.file}`);
    assert.match(relative.error, /workspace folder/);
    const absolute = path.resolve('x', 'hello.rig');
    assert.deepStrictEqual(taskFile({ type: 'rig', command: 'build', file: absolute }, undefined), { file: absolute });
    const folder = fakeFolder(path.resolve('w'));
    assert.deepStrictEqual(taskFile({ type: 'rig', command: 'build', file: 'hello.rig' }, folder), {
        file: path.join(folder.uri.fsPath, 'hello.rig'),
    });
    // A launch configuration's file is said to be one, not a task's.
    const launched = taskFile({ file: 'hello.rig' }, undefined, 'launch configuration');
    assert.match(
        launched.error || '',
        /^the launch configuration's file "hello\.rig" is relative, but the launch configuration isn't in a workspace folder/,
    );
});

// What reaches the program from what's typed: escape sequences (arrow keys,
// Alt+key, or inside a pasted text) are dropped wherever they are; a Tab is
// kept.
check('typed input drops escape sequences anywhere and keeps Tab', () => {
    const { RigTerminal } = loadExtension().forTests;
    const terminal = new RigTerminal({ type: 'rig', command: 'run' }, undefined);
    let sent = '';
    terminal.child = { stdin: { write: (s) => (sent += s), end() {} }, kill() {} };
    terminal.handleInput('ab\x1b[Acd\te\x1bOBf\x1b[1;5Cg\x1bxh\x1b[200~i\x1b[201~\r');
    assert.strictEqual(sent, 'abcd\tefghi\n');
    sent = '';
    terminal.handleInput('\x1b[D');
    terminal.handleInput('x\x7fy\r');
    assert.strictEqual(sent, 'y\n');
});

const untitled = { uri: { scheme: 'untitled', fsPath: 'Untitled-1', toString: () => 'untitled:Untitled-1' }, languageId: 'rig', isUntitled: true, isDirty: true };

check('an untitled .rig file asks to be saved, then builds', async () => {
    loadExtension();
    reset();
    stub.document = untitled;
    await stub.registered['rig.runFile']();
    assert.strictEqual(stub.executed.length, 0);
    assert.strictEqual(stub.errors.length, 1);
    assert.match(stub.errors[0], /save/i);
    assert.doesNotMatch(stub.errors[0], /open a \.rig file/);

    // Its button saves it (Save As), and the run goes on with the new file.
    reset();
    stub.document = untitled;
    const saved = path.resolve('w', 'hello.rig');
    stub.answers = ['Save As...'];
    stub.onCommand = (name) => {
        if (name === 'workbench.action.files.saveAs') stub.document = { uri: fileUri(saved), languageId: 'rig', isDirty: false };
    };
    await stub.registered['rig.runFile']();
    assert.deepStrictEqual(stub.commands.map((c) => c[0]), ['workbench.action.files.saveAs']);
    assert.strictEqual(stub.executed.length, 1);
    assert.strictEqual(stub.executed[0].definition.command, 'run');

    // Still no file (the dialog cancelled): nothing runs, no second message.
    reset();
    stub.document = untitled;
    stub.answers = ['Save As...'];
    await stub.registered['rig.buildFile']();
    assert.strictEqual(stub.executed.length, 0);
    assert.strictEqual(stub.errors.length, 1);
});

check('the commands do nothing in an untrusted workspace but say so', async () => {
    loadExtension();
    reset();
    stub.trusted = false;
    stub.document = { uri: fileUri(path.resolve('w', 'hello.rig')), languageId: 'rig', isDirty: false };
    await stub.registered['rig.buildFile']();
    assert.strictEqual(stub.executed.length, 0);
    assert.strictEqual(stub.errors.length, 1);
    assert.match(stub.errors[0], /trust/i);
    // And a trusted one builds.
    stub.trusted = true;
    await stub.registered['rig.buildFile']();
    assert.strictEqual(stub.executed.length, 1);
});

// rig lsp hears of the settings, the folders and trust through the
// extension; the .rig files' watcher is the Libraries view's, which shows
// once one is created.
check('activate listens to the settings, the folders, trust and the .rig files', () => {
    loadExtension();
    for (const event of ['configuration', 'folders', 'trust', 'fsCreate']) {
        assert.ok((activated.listeners[event] || []).length > 0, `no listener for ${event}`);
    }
    // The .rig files at any depth, not only the folder's own; disposed of
    // with the extension.
    const [watcher] = activated.watchers;
    assert.ok(watcher, 'no file system watcher');
    assert.strictEqual(watcher.pattern, '**/*.rig');
    assert.ok(activated.context.subscriptions.includes(watcher), 'the file system watcher is never disposed of');
    // The output channel Rig, made once, and disposed of with the extension.
    const channel = activated.channels.Rig;
    assert.ok(channel, "no output channel 'Rig'");
    assert.ok(activated.context.subscriptions.includes(channel), 'the output channel is never disposed of');
});

// While rig lsp shows the compile errors, the tasks' matcher takes
// only runtime errors, or the Problems panel would list each error twice.
check('the tasks use $rig-runtime while rig.check is on, $rig when it is off', () => {
    loadExtension();
    reset();
    for (const [setting, expected] of [['onType', '$rig-runtime'], ['onSave', '$rig-runtime'], ['off', '$rig']]) {
        stub.check = setting;
        for (const task of activated.taskProvider.provideTasks()) {
            assert.strictEqual(task.problemMatchers, expected, `rig.check ${setting}: ${task.name}`);
        }
    }
});

// A test task's failed checks are `PATH:LINE:COL: error: MESSAGE` lines,
// which rig lsp never shows: its matcher is $rig, which reads them,
// whatever rig.check says.
check('a test task uses $rig, which reads a failed check, with rig.check on or off', () => {
    loadExtension();
    reset();
    for (const setting of ['onType', 'onSave', 'off']) {
        stub.check = setting;
        const given = { definition: { type: 'rig', command: 'test', file: 'main.rig' }, scope: undefined, name: 'tests' };
        const task = activated.taskProvider.resolveTask(given);
        assert.strictEqual(task.problemMatchers, '$rig', `rig.check ${setting}`);
    }
    assert.deepStrictEqual(match('main.rig:16:40: error: expected 3, got 2'), {
        file: 'main.rig',
        line: 16,
        column: 40,
        severity: 'error',
        message: 'expected 3, got 2',
    });
    assert.strictEqual(matchRuntime('main.rig:16:40: error: expected 3, got 2'), null);
});

// --- Documents, events and a stand-in compiler -------------------------------
//
// What the checks below and the Libraries view's share: a stand-in for an
// open document, VS Code's events fired at the extension's listeners, and
// Node as "the compiler", which the actions' checks give scripts of their
// own to run.

// An open document of the .rig file at `file`, with the text `text`; the
// file needn't be on disk.
function fakeDocument(file, text) {
    return {
        uri: fileUri(file),
        languageId: 'rig',
        isUntitled: false,
        isDirty: true,
        text,
        getText() {
            return this.text;
        },
    };
}

// Fires one of VS Code's events at the extension's listeners (a copy of
// the list, since a listener may dispose of itself).
function fire(event, value) {
    for (const listener of [...(activated.listeners[event] || [])]) listener(value);
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// Waits, up to 10 s, for `condition` to hold.
async function until(what, condition) {
    for (let waited = 0; !condition(); waited += 20) {
        if (waited > 10000) assert.fail(`still waiting for ${what}`);
        await sleep(20);
    }
}

// withScratch for an async fn, with Node as the compiler: the folder is a
// workspace folder, and rig.compilerPath is Node. Each process the
// extension starts meanwhile is recorded in stub.rigs as it starts, its
// directory, the words after the first (what Node runs), and whether it
// has ended yet.
async function withStandIn(fn) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-check-'));
    const child_process = require('child_process');
    const spawn = child_process.spawn;
    try {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = process.execPath;
        child_process.spawn = (program, args, options, ...rest) => {
            const child = spawn.call(child_process, program, args, options, ...rest);
            const rig = { cwd: options && options.cwd, args: args.slice(1), ended: false };
            stub.rigs.push(rig);
            child.on('close', () => (rig.ended = true));
            return child;
        };
        await fn(dir);
    } finally {
        child_process.spawn = spawn;
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

// A compiler that's there but that Node can't start, and which it says so
// about by throwing from spawn at once rather than with the 'error' event
// later. On Windows that's a .cmd or .bat file (rig.cmd, a common wrapper),
// which needs a shell; findCompiler accepts it, since on Windows it can only
// ask whether a file exists. Elsewhere spawn throws only for rarer reasons
// (ELOOP, E2BIG), so there the check makes spawn throw for that one file
// itself. `fn` gets the file's path; afterwards no promise may have been
// left rejected with nobody to handle it.
async function withUnstartable(dir, fn) {
    const windows = process.platform === 'win32';
    const program = path.join(dir, windows ? 'rig.cmd' : 'rig');
    fs.writeFileSync(program, windows ? '@echo off\r\n' : '#!/bin/sh\n', { mode: 0o755 });
    const child_process = require('child_process');
    const spawn = child_process.spawn;
    if (!windows) {
        child_process.spawn = (file, ...rest) => {
            if (file !== program) return spawn.call(child_process, file, ...rest);
            throw Object.assign(new Error('spawn ELOOP'), { code: 'ELOOP' });
        };
    }
    const rejections = [];
    const rejected = (e) => rejections.push(String(e));
    process.on('unhandledRejection', rejected);
    try {
        await fn(program);
        await sleep(50); // Node reports an unhandled rejection after the current task
        assert.deepStrictEqual(rejections, [], 'a promise was rejected and nothing handled it');
    } finally {
        child_process.spawn = spawn;
        process.off('unhandledRejection', rejected);
    }
}

check('a build whose compiler Node can\'t start says so and fails', async () => {
    const { RigTerminal } = loadExtension().forTests;
    await withStandIn(async (dir) => {
        await withUnstartable(dir, async (program) => {
            const terminal = new RigTerminal({ type: 'rig', command: 'build' }, undefined);
            let text = '';
            terminal.onDidWrite((t) => (text += t));
            assert.strictEqual(await terminal.spawn(program, ['build', 'a.rig'], dir), 1);
            assert.ok(text.includes(`Couldn't run ${program}`), text);
            assert.strictEqual(terminal.child, null);
        });
    });
});

// --- The language server, with a stand-in client -----------------------------
//
// extension.js starts rig lsp through the language client, for which
// FakeClient stands in: these checks see the clients the extension made,
// how, and what it sent them, as the settings, the folders and the
// compiler change. Each runs on an activation of its own (withActivation).
// The compiler is a file of a scratch directory's (fakeRig), which the
// stand-in never runs.

// An empty program file at `name` in `dir`, by default bin/rig.exe
// (Windows) or bin/rig, where findCompiler looks in a workspace folder:
// its path.
function fakeRig(dir, name = path.join('bin', process.platform === 'win32' ? 'rig.exe' : 'rig')) {
    const file = path.join(dir, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, '', { mode: 0o755 });
    return file;
}

// A configuration event that affects the settings `names` (rig.check), and
// so `rig` too, as VS Code's does: a setting's section ends at a dot, so
// rig.check doesn't cover rig.checkTimeout.
function settingsChanged(...names) {
    return { affectsConfiguration: (section) => section === 'rig' || names.includes(section) };
}

// What serverSettings gives rig lsp with every setting as reset() leaves it,
// in a trusted workspace.
const DEFAULT_SETTINGS = { runCompileTimeCode: true, check: 'onType', checkTimeout: 10, main: [], exclude: [] };

// settings.json may give rig.checkTimeout anything: what isn't a number of
// at least 0 is the default, 10. One of 2^62 ms or more, which rig lsp
// may not take (it takes up to 2^63 ms), is no limit, 0; so is a number
// too big for a double, 1e400 in the file, which reads as Infinity, which
// JSON can't send.
check('rig.checkTimeout reads as its default when it isn\'t a number of at least 0', () => {
    const { checkTimeout } = loadExtension().forTests;
    reset();
    const uri = fileUri(path.join(os.tmpdir(), 'a.rig'));
    const limit = (value) => {
        stub.checkTimeout = value;
        return checkTimeout(uri);
    };
    const longest = 2 ** 62 / 1000;
    assert.deepStrictEqual([10, 0, 2.5, 1, 1e9, longest * 0.999].map(limit), [10, 0, 2.5, 1, 1e9, longest * 0.999]);
    assert.deepStrictEqual([undefined, null, '5', -1, NaN].map(limit), [10, 10, 10, 10, 10]);
    assert.deepStrictEqual([longest, 1e16, 1e21, Infinity].map(limit), [0, 0, 0, 0]);
    reset();
});

check('rig.main expands ${workspaceFolder} and ~, and is from the folder', () => {
    const { mainSetting } = loadExtension().forTests;
    withScratch((dir) => {
        reset();
        const folder = fakeFolder(dir);
        stub.folders = [folder];
        const m = path.join(dir, 'm.rig');
        fs.writeFileSync(m, 'main :: () {}\n');
        assert.deepStrictEqual(mainSetting(folder), {});
        // Only white space is no setting, and white space around a path isn't
        // part of it.
        stub.mains[dir] = '  ';
        assert.deepStrictEqual(mainSetting(folder), {});
        for (const setting of ['${workspaceFolder}/sub/../m.rig', 'm.rig', './m.rig', ' m.rig ']) {
            stub.mains[dir] = setting;
            assert.deepStrictEqual(mainSetting(folder), { file: m }, setting);
        }
        // .rig in any case, as rig takes it. (On Windows M.RIG is m.rig.)
        const upper = path.join(dir, 'M.RIG');
        fs.writeFileSync(upper, 'main :: () {}\n');
        stub.mains[dir] = 'M.RIG';
        assert.deepStrictEqual(mainSetting(folder), { file: upper });
        // ~ with either slash on Windows, where both separate names.
        const home = path.join(os.homedir(), 'm.rig');
        for (const setting of process.platform === 'win32' ? ['~/m.rig', '~\\m.rig'] : ['~/m.rig']) {
            stub.mains[dir] = setting;
            const expected = fs.existsSync(home)
                ? { file: home }
                : { error: `The setting rig.main is "${setting}", but there's no file ${home}.` };
            assert.deepStrictEqual(mainSetting(folder), expected, setting);
        }
        // A directory named like a .rig file is no file.
        fs.mkdirSync(path.join(dir, 'd.rig'));
        stub.mains[dir] = 'd.rig';
        assert.deepStrictEqual(mainSetting(folder), {
            error: `The setting rig.main is "d.rig", but there's no file ${path.join(dir, 'd.rig')}.`,
        });
        // Nor is a file that isn't a .rig file, there or not.
        stub.mains[dir] = 'm.txt';
        assert.deepStrictEqual(mainSetting(folder), {
            error: `The setting rig.main is "m.txt", but ${path.join(dir, 'm.txt')} isn't a .rig file.`,
        });
        // settings.json may hold any JSON: null is no setting, and what
        // isn't a string no path.
        stub.mains[dir] = null;
        assert.deepStrictEqual(mainSetting(folder), {});
        stub.mains[dir] = ['m.rig', 'M.RIG'];
        assert.deepStrictEqual(mainSetting(folder), { error: 'The setting rig.main is ["m.rig","M.RIG"], which isn\'t a path.' });
        stub.mains[dir] = 5;
        assert.deepStrictEqual(mainSetting(folder), { error: "The setting rig.main is 5, which isn't a path." });
        // A $ in the folder's path is taken as it is: $& there isn't what
        // ${workspaceFolder} matched.
        const odd = path.join(dir, 'a$&b');
        fs.mkdirSync(odd);
        const oddM = path.join(odd, 'm.rig');
        fs.writeFileSync(oddM, 'main :: () {}\n');
        const oddFolder = fakeFolder(odd);
        stub.folders = [oddFolder];
        stub.mains[odd] = '${workspaceFolder}/m.rig';
        assert.deepStrictEqual(mainSetting(oddFolder), { file: oddM });
    });
});

// One server for the window, `rig lsp` from the compiler the first folder's
// build would use, its bin/rig here, run in the user's home directory (not
// in a folder, which Windows wouldn't let be deleted or renamed while rig
// lsp runs there, even once it's removed from the workspace), for the .rig
// files on disk: an untitled one or a diff view's isn't checked.
// Its diagnostics go to the collection 'rig', and its log to a channel of
// its own. The extension sends the settings itself, and never shows the
// client's own errors' output channel. With no folder open, rig lsp runs
// there too, with the window's settings.
check('activate starts rig lsp from the compiler a build uses, for .rig files on disk', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const rig = fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        await withActivation(async (server) => {
            assert.strictEqual(stub.clients.length, 1);
            const [client] = stub.clients;
            assert.strictEqual(server.client, client);
            assert.strictEqual(client.id, 'rig');
            assert.strictEqual(client.name, 'Rig Language Server');
            assert.deepStrictEqual(client.serverOptions, {
                command: rig,
                args: ['lsp'],
                transport: 0,
                options: { cwd: os.homedir(), windowsHide: true },
            });
            const options = client.clientOptions;
            assert.deepStrictEqual(options.documentSelector, [{ scheme: 'file', language: 'rig' }]);
            assert.strictEqual(options.diagnosticCollectionName, 'rig');
            assert.strictEqual(options.outputChannel.name, 'Rig Language Server');
            assert.deepStrictEqual(options.outputChannel.options, { log: true });
            assert.strictEqual(options.revealOutputChannelOn, 4);
            assert.strictEqual(options.initializationFailedHandler(), false);
            assert.strictEqual(options.synchronize, undefined, 'the client sends settings of its own');
            assert.strictEqual(client.started, true);
            assert.deepStrictEqual(client.initialized, DEFAULT_SETTINGS);
            assert.deepStrictEqual(stub.errors, []);
        });
        // Its settings are then the window's: its rig.checkTimeout, and no
        // main.
        reset();
        stub.compilerPath = rig;
        stub.checkTimeout = 3;
        await withActivation(async (server) => {
            assert.deepStrictEqual(server.client.serverOptions.options, { cwd: os.homedir(), windowsHide: true });
            assert.deepStrictEqual(server.client.initialized, { ...DEFAULT_SETTINGS, checkTimeout: 3 });
        });
        // rig.compilerPath is read for the first folder: a folder's own
        // value, in a workspace of several, is the one that runs.
        reset();
        const a = path.join(dir, 'A');
        const b = path.join(dir, 'B');
        stub.folders = [fakeFolder(a), fakeFolder(b)];
        stub.compilerPaths = { [a]: fakeRig(dir, path.join('a', 'rig.exe')), [b]: fakeRig(dir, path.join('b', 'rig.exe')) };
        await withActivation(async (server) => {
            assert.strictEqual(server.client.serverOptions.command, stub.compilerPaths[a]);
        });
    });
});

// The extension starts in windows that aren't Rig ones too (to create a
// launch.json, say): rig lsp starts once the workspace is a Rig one, as the
// Libraries view shows, a .rig file or rig.lock found in a folder, created
// there, or opened. Till then nothing runs, nothing is said of a missing
// compiler, and a change of a setting or the folders starts nothing.
check('rig lsp starts once the workspace is a Rig one', async () => {
    await withAsyncScratch(async (dir) => {
        makeTree(dir, { plain: { 'notes.txt': '' }, game: { 'main.rig': '' } });
        const plain = path.join(dir, 'plain');
        const rig = process.platform === 'win32' ? 'rig.exe' : 'rig';
        const searched = process.env.PATH;
        process.env.PATH = '';
        try {
            for (const how of ['created', 'opened', 'with no compiler']) {
                reset();
                stub.folders = [fakeFolder(plain)];
                if (how !== 'with no compiler') fakeRig(plain);
                await withActivation(async (server) => {
                    fire('configuration', settingsChanged('rig.compilerPath'));
                    fire('folders', { added: [], removed: [] });
                    await server.refresh();
                    assert.deepStrictEqual([stub.clients.length, stub.errors], [0, []], how);
                    if (how === 'opened') fire('open', fakeDocument(path.join(dir, 'game', 'main.rig'), ''));
                    else fire('fsCreate', fileUri(path.join(plain, 'a.rig')));
                    await server.refresh();
                    if (how === 'with no compiler') {
                        assert.strictEqual(stub.clients.length, 0);
                        assert.match(stub.errors.join('\n'), new RegExp(`^Rig: Can't find the Rig compiler\\. Tried: .*${rig} on the PATH`));
                    } else {
                        assert.strictEqual(stub.clients.length, 1, how);
                        assert.ok(stub.clients[0].started, how);
                    }
                }, false);
                fs.rmSync(path.join(plain, 'bin'), { recursive: true, force: true });
            }
            // A folder that holds a .rig file starts it as the extension
            // starts.
            reset();
            stub.folders = [fakeFolder(path.join(dir, 'game'))];
            fakeRig(path.join(dir, 'game'));
            await withActivation(async () => {
                assert.strictEqual(stub.clients.length, 1);
                assert.ok(stub.clients[0].started);
            }, false);
        } finally {
            process.env.PATH = searched;
        }
    });
});

// The client restarts a rig lsp that stops, and says so, whatever
// revealOutputChannelOn says, but not while the extension starts it: a
// start that fails is the extension's to say (see 'a rig lsp that can't
// start is said once, with what it needs', and with the real client, 'the
// real client runs a rig lsp that can't start once, and only the extension
// says so'), and one that stops as it starts isn't started again. Once it's
// running, the client handles it as it would by default.
check('a rig lsp that stops as it starts isn\'t restarted, and only the extension says so', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        fakeRig(dir);
        stub.clientStartDelay = 100;
        await withActivation(async (server) => {
            const starting = server.start();
            await until('the start', () => stub.clients.length === 1);
            const [client] = stub.clients;
            const handler = client.clientOptions.errorHandler;
            assert.ok(handler, 'no error handler');
            const quiet = { action: clientStub.CloseAction.DoNotRestart, handled: true };
            assert.deepStrictEqual(handler.closed(), quiet);
            assert.deepStrictEqual(handler.error(new Error('broken pipe'), undefined, 1), { action: clientStub.ErrorAction.Continue, handled: true });
            client.error('a forced error', undefined, 'force');
            assert.deepStrictEqual(stub.errors, [], 'the client showed an error while starting');
            await starting;
            assert.strictEqual(server.client, client);
            assert.deepStrictEqual(handler.closed(), { action: 'the default close action' });
            assert.deepStrictEqual(handler.error(new Error('broken pipe'), undefined, 1), { action: 'the default error action' });
            client.error('a forced error', undefined, 'force');
            assert.deepStrictEqual(stub.errors, ['a forced error']);
        }, false);
    });
});

// serverSettings: rig.check, the window's, onType when it isn't one of its
// three values; the longest of the folders' rig.checkTimeout, 0 (no limit)
// the longest of all; each folder's rig.main, in the folders' order,
// absolute, and a wrong one left out and said once, with the button to the
// setting, till rig.main changes; and whether the workspace is trusted,
// which lets rig lsp run a program's #run code.
check('the settings reach rig lsp: check, the longest checkTimeout, each folder\'s main, and trust', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const a = path.join(dir, 'A');
        const b = path.join(dir, 'B');
        fs.mkdirSync(path.join(a, 'src'), { recursive: true });
        fs.mkdirSync(b);
        const main = path.join(a, 'src', 'main.rig');
        fs.writeFileSync(main, 'main :: () {}\n');
        stub.folders = [fakeFolder(a), fakeFolder(b)];
        stub.compilerPath = fakeRig(dir);
        stub.check = 'onSave';
        stub.checkTimeouts = { [a]: 2.5, [b]: 7 };
        stub.mains = { [a]: '${workspaceFolder}/src/main.rig', [b]: 'nothere.rig' };
        await withActivation(async (server) => {
            const settings = server.client.clientOptions.initializationOptions;
            const expected = { runCompileTimeCode: true, check: 'onSave', checkTimeout: 7, main: [main], exclude: [] };
            assert.deepStrictEqual(server.client.initialized, expected);
            assert.deepStrictEqual(settings(), expected);
            assert.deepStrictEqual(stub.errors, [`Rig: The setting rig.main is "nothere.rig", but there's no file ${path.join(b, 'nothere.rig')}.`]);
            assert.deepStrictEqual(stub.errorButtons, [['Open Settings']]);
            // Another setting changed, the main still wrong: not said again.
            stub.checkTimeouts[a] = 3;
            fire('configuration', settingsChanged('rig.checkTimeout'));
            fire('configuration', settingsChanged('rig.check'));
            await server.start();
            assert.strictEqual(stub.errors.length, 1, 'the wrong rig.main was said again as another setting changed');
            // Changed, and wrong again: said again, once.
            stub.mains[b] = 'gone.rig';
            fire('configuration', settingsChanged('rig.main'));
            await server.start();
            assert.deepStrictEqual(stub.errors.slice(1), [`Rig: The setting rig.main is "gone.rig", but there's no file ${path.join(b, 'gone.rig')}.`]);
            assert.deepStrictEqual(stub.errorButtons.slice(1), [['Open Settings']]);
            stub.mains[b] = 'nothere.rig';
            stub.checkTimeouts[b] = 0;
            assert.strictEqual(settings().checkTimeout, 0);
            stub.checkTimeouts = { [a]: 'x', [b]: 'x' };
            assert.strictEqual(settings().checkTimeout, 10);
            stub.check = 'never';
            assert.strictEqual(settings().check, 'onType');
            stub.trusted = false;
            assert.strictEqual(settings().runCompileTimeCode, false);
            assert.strictEqual(stub.errors.length, 2, 'the wrong rig.main was said again');
            // The folders in their order: B's main first, once B is first.
            fs.writeFileSync(path.join(b, 'nothere.rig'), 'main :: () {}\n');
            stub.folders.reverse();
            assert.deepStrictEqual(settings().main, [path.join(b, 'nothere.rig'), main]);
        });
    });
});

// The settings go to rig lsp as workspace/didChangeConfiguration, each time
// they're not as last sent: a change of a setting it takes, or of the
// workspace folders. A change that leaves them as they were, or of another
// setting, sends nothing.
check('a setting change sends the settings again, once, and only when they changed', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        await withActivation(async (server) => {
            const client = server.client;
            const sent = (settings) => ({ method: 'workspace/didChangeConfiguration', params: { settings: { rig: settings } } });
            // rig lsp got the settings as it started: as they are, they
            // aren't sent again.
            fire('configuration', settingsChanged('rig.compilerPath'));
            fire('folders', { added: [], removed: [] });
            await server.start();
            assert.deepStrictEqual(client.notifications, [], 'the settings rig lsp started with were sent again');
            stub.check = 'off';
            fire('configuration', settingsChanged('rig.check'));
            await server.start();
            const off = { ...DEFAULT_SETTINGS, check: 'off' };
            assert.deepStrictEqual(client.notifications, [sent(off)]);
            fire('configuration', settingsChanged('rig.check'));
            await server.start();
            assert.strictEqual(client.notifications.length, 1, 'the same settings were sent again');
            fire('configuration', settingsChanged('rig.compilerPath'));
            fire('configuration', settingsChanged('editor.tabSize'));
            await server.start();
            assert.strictEqual(client.notifications.length, 1, 'settings were sent when none changed');
            assert.strictEqual(stub.clients.length, 1, 'the same compiler started rig lsp again');

            stub.checkTimeout = 3;
            fire('configuration', settingsChanged('rig.checkTimeout'));
            await server.start();
            const longer = { ...off, checkTimeout: 3 };
            assert.deepStrictEqual(client.notifications[1], sent(longer));
            const main = path.join(dir, 'main.rig');
            fs.writeFileSync(main, 'main :: () {}\n');
            stub.mains[dir] = 'main.rig';
            fire('configuration', settingsChanged('rig.main'));
            await server.start();
            assert.deepStrictEqual(client.notifications[2], sent({ ...longer, main: [main] }));
            // A folder added: its main too, after the first folder's.
            const other = path.join(dir, 'other');
            fs.mkdirSync(other);
            fs.writeFileSync(path.join(other, 'm.rig'), 'main :: () {}\n');
            stub.folders.push(fakeFolder(other));
            stub.mains[other] = 'm.rig';
            fire('folders', { added: [stub.folders[1]], removed: [] });
            await server.start();
            assert.deepStrictEqual(client.notifications[3], sent({ ...longer, main: [main, path.join(other, 'm.rig')] }));
            assert.strictEqual(client.notifications.length, 4);
            assert.deepStrictEqual(stub.errors, []);
        });
    });
});

// rig.main may name a file not there yet, or gone for a while (a branch
// checked out): it's left out, and sent once it's created, with no setting
// changed; left out again once it's deleted, and said again, since it was
// right in between. Another .rig file created sends nothing; one created or
// deleted under .build, where rig writes (thousands, as Rig's own tests
// run), isn't even looked at.
check('a main file created or deleted sends the settings again', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        stub.mains[dir] = 'src/game.rig';
        const game = path.join(dir, 'src', 'game.rig');
        const missing = `Rig: The setting rig.main is "src/game.rig", but there's no file ${game}.`;
        await withActivation(async (server) => {
            const client = server.client;
            const sent = (settings) => ({ method: 'workspace/didChangeConfiguration', params: { settings: { rig: settings } } });
            assert.deepStrictEqual(client.initialized, DEFAULT_SETTINGS);
            assert.deepStrictEqual(stub.errors, [missing]);
            fs.mkdirSync(path.dirname(game));
            fs.writeFileSync(game, 'main :: () {}\n');
            fire('fsCreate', fileUri(game));
            await server.start();
            assert.deepStrictEqual(client.notifications, [sent({ ...DEFAULT_SETTINGS, main: [game] })]);
            fire('fsCreate', fileUri(path.join(dir, 'other.rig')));
            await server.start();
            assert.strictEqual(client.notifications.length, 1, 'the same settings were sent again');
            let looked = 0;
            const rigFilesChanged = server.rigFilesChanged.bind(server);
            server.rigFilesChanged = () => {
                looked++;
                return rigFilesChanged();
            };
            const built = path.join(dir, '.build', 'tests', 'a.rig');
            fire('fsCreate', fileUri(built));
            fire('fsDelete', fileUri(built));
            assert.strictEqual(looked, 0, 'a .rig file under .build was looked at');
            fs.rmSync(game);
            fire('fsDelete', fileUri(game));
            await server.start();
            assert.strictEqual(looked, 1);
            assert.deepStrictEqual(client.notifications.slice(1), [sent(DEFAULT_SETTINGS)]);
            assert.deepStrictEqual(stub.errors, [missing, missing]);
            assert.strictEqual(stub.clients.length, 1);
        });
    });
});

// settings.json may give rig.main a list (rig lsp's own main is one): it's
// no path, said as a wrong rig.main is, and left out; rig lsp still starts.
check('a rig.main that isn\'t a string is said, and rig lsp starts without it', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        stub.mains[dir] = ['a.rig', 'b.rig'];
        await withActivation(async (server) => {
            assert.ok(server.client && server.client.started, 'rig lsp didn\'t start');
            assert.deepStrictEqual(server.client.initialized, DEFAULT_SETTINGS);
            assert.deepStrictEqual(stub.errors, ['Rig: The setting rig.main is ["a.rig","b.rig"], which isn\'t a path.']);
            assert.deepStrictEqual(stub.errorButtons, [['Open Settings']]);
        });
    });
});

// rig lsp has one exclude list for every folder: it gets the folders'
// rig.exclude joined, in the folders' order, each glob once, what isn't a
// string left out (settings.json may hold anything), as is a value that
// isn't a list. A folder with none of its own has the window's, as VS Code
// gives it; with no folder open, the window's is all there is. A change of
// the setting sends them again.
check('rig.exclude: each folder\'s globs, joined', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const a = path.join(dir, 'A');
        const b = path.join(dir, 'B');
        fs.mkdirSync(a);
        fs.mkdirSync(b);
        stub.folders = [fakeFolder(a), fakeFolder(b)];
        stub.compilerPath = fakeRig(dir);
        stub.excludes = { [a]: ['tests/**', 7, 'a/**'], [b]: ['tests/**', 'b'] };
        const { serverSettings } = loadExtension().forTests;
        await withActivation(async (server) => {
            const client = server.client;
            assert.deepStrictEqual(client.initialized, { ...DEFAULT_SETTINGS, exclude: ['tests/**', 'a/**', 'b'] });
            stub.excludes[b] = ['b', 'c/*.rig'];
            fire('configuration', settingsChanged('rig.exclude'));
            await server.start();
            const sent = { ...DEFAULT_SETTINGS, exclude: ['tests/**', 'a/**', 'b', 'c/*.rig'] };
            assert.deepStrictEqual(client.notifications, [{ method: 'workspace/didChangeConfiguration', params: { settings: { rig: sent } } }]);
            assert.strictEqual(stub.clients.length, 1);
        });
        stub.excludes = { [a]: 'tests/**' };
        stub.exclude = ['w/**'];
        assert.deepStrictEqual(serverSettings().exclude, ['w/**'], 'A\'s isn\'t a list, and B, with none of its own, has the window\'s');
        stub.excludes = {};
        stub.folders = [];
        stub.exclude = ['x/**', 'x/**', '', 'y'];
        assert.deepStrictEqual(serverSettings().exclude, ['x/**', 'y']);
        stub.exclude = 'x/**';
        assert.deepStrictEqual(serverSettings().exclude, []);
    });
});

// An inlay hint provider of the stand-in client's feature, for the
// documents `documents`: its onDidChangeInlayHints counts how often it's
// fired, in `fired`.
function inlayProvider(documents) {
    const provider = { documents, onDidChangeInlayHints: new EventEmitter(), fired: 0 };
    provider.onDidChangeInlayHints.event(() => provider.fired++);
    return provider;
}

// rig.inlayHints is off by default: the editor asks the client for a
// document's hints, and the client asks rig lsp through the middleware,
// which gives none when the document's setting is off, without asking. When
// the setting changes, VS Code is told the hints of each provider that has
// an open document changed, once each, so it asks again, as rig lsp's
// workspace/inlayHint/refresh would have it; rig lsp itself is sent nothing.
check('rig.inlayHints: hints asked of rig lsp only when on, and asked again when it changes', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        await withActivation(async (server) => {
            const client = server.client;
            const provide = client.clientOptions.middleware.provideInlayHints;
            const document = fakeDocument(path.join(dir, 'a.rig'), 'x := 1;\n');
            const range = new Range(new Position(0, 0), new Position(1, 0));
            const token = { isCancellationRequested: false };
            const hints = [{ label: ': int' }];
            const asked = [];
            const next = (...args) => {
                asked.push(args);
                return hints;
            };
            assert.deepStrictEqual(provide(document, range, token, next), []);
            assert.deepStrictEqual(asked, [], 'rig lsp was asked with rig.inlayHints off');
            stub.folderInlayHints[dir] = true;
            assert.strictEqual(provide(document, range, token, next), hints);
            assert.strictEqual(asked.length, 1);
            assert.ok(asked[0][0] === document && asked[0][1] === range && asked[0][2] === token, 'next got other arguments');
            stub.folderInlayHints[dir] = 'yes';
            assert.deepStrictEqual(provide(document, range, token, next), [], 'a setting that isn\'t true is off');

            const one = fakeDocument(path.join(dir, 'one.rig'), '');
            const two = fakeDocument(path.join(dir, 'two.rig'), '');
            const three = fakeDocument(path.join(dir, 'three.rig'), '');
            stub.documents = [one, two, three, { ...fakeDocument(path.join(dir, 'notes.txt'), ''), languageId: 'plaintext' }];
            stub.inlayProviders = [inlayProvider([one, two]), inlayProvider([three]), inlayProvider([])];
            fire('configuration', settingsChanged('rig.check'));
            await server.start();
            assert.deepStrictEqual(stub.inlayProviders.map((p) => p.fired), [0, 0, 0], 'another setting asked for the hints again');
            fire('configuration', settingsChanged('rig.inlayHints'));
            await server.start();
            assert.deepStrictEqual(stub.inlayProviders.map((p) => p.fired), [1, 1, 0]);
            assert.deepStrictEqual(client.notifications, [], 'rig lsp was sent something');
            assert.strictEqual(stub.clients.length, 1);

            // Deactivated, with no rig lsp left, a change fires nothing,
            // and says nothing.
            await loadExtension().deactivate();
            fire('configuration', settingsChanged('rig.inlayHints'));
            await server.refresh();
            assert.deepStrictEqual(stub.inlayProviders.map((p) => p.fired), [1, 1, 0], 'fired after deactivate');
            assert.deepStrictEqual(stub.output, []);
        });
    });
});

// With no rig lsp running (here no compiler), there are no hints to ask
// for again: a change of rig.inlayHints does nothing, and says nothing.
check('rig.inlayHints changed with no rig lsp running does nothing', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = path.join(dir, 'nothere', RIG_FILE);
        await withActivation(async (server) => {
            assert.strictEqual(server.client, null);
            fire('configuration', settingsChanged('rig.inlayHints'));
            await server.refresh();
            assert.deepStrictEqual(stub.output, []);
            assert.strictEqual(stub.errors.length, 1, 'more said than the missing compiler');
        });
    });
});

// Another compiler, set or found, is another rig lsp: the old one stops
// before the new one starts, so there's never two. Changes made one after
// another are taken in order, each once the last is done.
check('a new compiler restarts rig lsp', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const first = fakeRig(dir, path.join('one', 'rig.exe'));
        const second = fakeRig(dir, path.join('two', 'rig.exe'));
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = first;
        await withActivation(async (server) => {
            stub.compilerPath = second;
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            assert.strictEqual(stub.clients.length, 2);
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'started 0', 'stop 0', 'start 1', 'started 1']);
            assert.strictEqual(stub.clients[1].serverOptions.command, second);
            assert.strictEqual(server.client, stub.clients[1]);
            assert.ok(stub.clients[1].started);

            // A change while a start is under way waits for it: back to
            // the first, whose start is slow, and to the second meanwhile.
            stub.clientStartDelay = 200;
            stub.compilerPath = first;
            fire('configuration', settingsChanged('rig.compilerPath'));
            await until('the slow start', () => stub.clients.length === 3);
            stub.compilerPath = second;
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'started 0', 'stop 0', 'start 1', 'started 1', 'stop 1', 'start 2', 'started 2', 'stop 2', 'start 3', 'started 3']);
            assert.deepStrictEqual(stub.clients.map((c) => c.serverOptions.command), [first, second, first, second]);
            assert.strictEqual(server.client, stub.clients[3]);
            assert.deepStrictEqual(stub.errors, []);
        });
    });
});

// The build command says where it looked too; this is said once, until
// rig.compilerPath changes, and rig lsp starts once there's a compiler.
check('with no compiler, it\'s said once, and rig lsp starts once there is one', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        const searched = process.env.PATH;
        process.env.PATH = '';
        try {
            await withActivation(async (server) => {
                assert.strictEqual(stub.clients.length, 0);
                assert.strictEqual(server.client, null);
                const rig = process.platform === 'win32' ? 'rig.exe' : 'rig';
                assert.deepStrictEqual(stub.errors, [
                    `Rig: Can't find the Rig compiler. Tried: ${path.join(dir, 'bin', rig)}, ${rig} on the PATH. Set rig.compilerPath to the path of ${rig}.`,
                ]);
                assert.deepStrictEqual(stub.errorButtons, [['Open Settings']]);
                await server.refresh();
                fire('folders', { added: [], removed: [] });
                await server.start();
                assert.strictEqual(stub.errors.length, 1, 'said again');
                stub.compilerPath = fakeRig(dir, rig);
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.strictEqual(stub.clients.length, 1);
                assert.ok(stub.clients[0].started);
                assert.strictEqual(server.client, stub.clients[0]);
                // A wrong compiler stops it, and is said: once again, since
                // the setting changed.
                stub.compilerPath = path.join(dir, 'nothere', rig);
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.ok(stub.clients[0].stopped);
                assert.strictEqual(server.client, null);
                assert.strictEqual(stub.errors.length, 2);
                assert.match(stub.errors[1], /^Rig: The setting rig\.compilerPath is ".*", but .* isn't a program\.$/);
                // Put back, the compiler that ran before starts rig lsp
                // again.
                stub.compilerPath = stub.clients[0].serverOptions.command;
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.strictEqual(stub.clients.length, 2);
                assert.ok(stub.clients[1].started);
                assert.strictEqual(server.client, stub.clients[1]);
            });
        } finally {
            process.env.PATH = searched;
        }
    });
});

// A build in a workspace folder (build.bat, build.sh) makes its bin/rig,
// changing no setting. While there's no compiler, that one starts rig lsp,
// once the build is done writing it: a second after its last change.
check('with no compiler, the bin/rig a build makes starts rig lsp once it\'s written', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        const searched = process.env.PATH;
        process.env.PATH = '';
        loadExtension();
        const first = activated.watchers.length;
        try {
            await withActivation(async (server) => {
                assert.strictEqual(stub.clients.length, 0);
                assert.strictEqual(stub.errors.length, 1);
                const name = process.platform === 'win32' ? '**/bin/rig.exe' : '**/bin/rig';
                const made = activated.watchers.slice(first).filter((w) => w.name === name);
                assert.strictEqual(made.length, 1, "no watcher of the folders' bin/rig");
                const rig = fakeRig(dir);
                fire(`watch:create:${name}`, fileUri(rig));
                await sleep(400);
                fire(`watch:change:${name}`, fileUri(rig));
                await sleep(400);
                assert.strictEqual(stub.clients.length, 0, 'started while the build still wrote it');
                await until('the start', () => stub.clients.length === 1);
                await server.start();
                assert.ok(stub.clients[0].started);
                assert.strictEqual(server.client, stub.clients[0]);
                assert.strictEqual(stub.clients[0].serverOptions.command, rig);
                assert.strictEqual(stub.errors.length, 1);
            });
        } finally {
            process.env.PATH = searched;
        }
    });
});

// The bin/rig a build makes in the folder comes before the PATH's rig, for
// a build as for rig lsp: once it's written, rig lsp starts anew from it,
// whether the PATH's rig runs rig lsp or failed to start it.
check('the bin/rig a build makes takes rig lsp over from the PATH\'s rig', async () => {
    await withAsyncScratch(async (dir) => {
        const outside = fakeRig(dir, path.join('path', RIG_FILE));
        const name = process.platform === 'win32' ? '**/bin/rig.exe' : '**/bin/rig';
        for (const failed of [false, true]) {
            const what = failed ? 'failed to start' : 'running';
            const folder = path.join(dir, failed ? 'failed' : 'running');
            fs.mkdirSync(folder);
            reset();
            stub.folders = [fakeFolder(folder)];
            if (failed) stub.clientStart = new Error('spawn EINVAL');
            await withSearchPath([path.dirname(outside)], () =>
                withActivation(async (server) => {
                    assert.strictEqual(stub.clients.length, 1, what);
                    assert.strictEqual(stub.clients[0].serverOptions.command, outside, what);
                    assert.strictEqual(server.client, failed ? null : stub.clients[0], what);
                    stub.clientStart = undefined;
                    const rig = fakeRig(folder);
                    fire(`watch:create:${name}`, fileUri(rig));
                    await sleep(400);
                    fire(`watch:change:${name}`, fileUri(rig));
                    await sleep(400);
                    assert.strictEqual(stub.clients.length, 1, `${what}: started while the build still wrote it`);
                    await until(`${what}: the start`, () => stub.clients.length === 2);
                    await server.start();
                    assert.strictEqual(server.client, stub.clients[1], what);
                    assert.ok(stub.clients[1].started, what);
                    assert.strictEqual(stub.clients[1].serverOptions.command, rig, what);
                    assert.ok(failed || stub.clients[0].stopped, `${what}: the PATH's rig lsp runs on`);
                    assert.strictEqual(stub.errors.length, failed ? 1 : 0, what);
                }),
            );
        }
    });
});

// The client's start() fails when rig can't be run, or when it's a rig
// from before rig lsp, which prints its usage and exits: said once, by the
// extension alone, with the button to rig.compilerPath, and not tried
// again until the compiler changes. The client is stopped, which ends the
// process it may have started. The real client rejects with a string when
// it can't spawn the program, which is said as an Error's message is.
check('a rig lsp that can\'t start is said once, with what it needs', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const rig = fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        stub.clientStart = `Launching server using command ${rig} failed. Error: spawn ${rig} ENOENT`;
        await withActivation(async () => {
            assert.deepStrictEqual(stub.errors, [
                `Rig: couldn't run ${rig}: Launching server using command ${rig} failed. Error: spawn ${rig} ENOENT. A rig from 0.6.0 or before has no rig lsp; update it.`,
            ]);
        });
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.clientStart = new Error('spawn EINVAL');
        await withActivation(async (server) => {
            assert.deepStrictEqual(stub.errors, [`Rig: couldn't run ${rig}: spawn EINVAL. A rig from 0.6.0 or before has no rig lsp; update it.`]);
            assert.deepStrictEqual(stub.errorButtons, [['Open Settings']]);
            assert.strictEqual(server.client, null);
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'stop 0']);
            await server.refresh();
            fire('configuration', settingsChanged('rig.check'));
            await server.start();
            assert.strictEqual(stub.errors.length, 1, 'said again');
            assert.strictEqual(stub.clients.length, 1, 'started again with the same compiler');
            // Another compiler is tried.
            stub.clientStart = undefined;
            stub.compilerPath = fakeRig(dir, path.join('other', 'rig.exe'));
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            assert.strictEqual(stub.clients.length, 2);
            assert.strictEqual(server.client, stub.clients[1]);
            assert.ok(stub.clients[1].started);
        });
        // A .cmd wrapper in rig.compilerPath, which the client can't spawn
        // on Windows, where it needs a shell: said as the tasks say it, and
        // not as a rig too old. Elsewhere it's a program like any other.
        reset();
        const wrapper = fakeRig(dir, 'rig.cmd');
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = wrapper;
        stub.clientStart = new Error('spawn EINVAL');
        await withActivation(async () => {
            const advice =
                process.platform === 'win32'
                    ? 'A .bat or .cmd file needs a shell; set rig.compilerPath to rig.exe itself.'
                    : 'A rig from 0.6.0 or before has no rig lsp; update it.';
            assert.deepStrictEqual(stub.errors, [`Rig: couldn't run ${wrapper}: spawn EINVAL. ${advice}`]);
        });
    });
});

// rig lsp's log is one output channel, Rig Language Server: every client
// writes to it, through a start that failed, another compiler and a
// restart, and it goes as the extension stops.
check('rig lsp\'s log is one channel, kept through failed starts and restarts', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        stub.clientStart = new Error('spawn EINVAL');
        const logs = () => stub.channels.filter((channel) => channel.name === 'Rig Language Server');
        await withActivation(async (server) => {
            assert.strictEqual(server.client, null);
            stub.clientStart = undefined;
            stub.compilerPath = fakeRig(dir, path.join('other', RIG_FILE));
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            await server.restart();
            assert.strictEqual(stub.clients.length, 3);
            assert.ok(server.client === stub.clients[2] && server.client.started);
            const [log] = logs();
            assert.deepStrictEqual(logs(), [log], 'more than one channel Rig Language Server');
            assert.strictEqual(log.disposed, false);
            for (const client of stub.clients) assert.strictEqual(client.clientOptions.outputChannel, log);
        });
        assert.deepStrictEqual(logs().map((channel) => channel.disposed), [true]);
    });
});

// A rig lsp that never answers initialize (a wrapper script that waits on
// its input, say) holds nothing up for good: its start is given up after
// startTimeout, said as a start that failed, and the client stopped, which
// ends it; another compiler then starts rig lsp. A client starting rig lsp
// again after a crash is waited for as long at most: deactivate resolves.
check('a rig lsp that never answers is given up, and holds nothing up', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const rig = fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        stub.clientStartDelay = 10000;
        await withActivation(async (server) => {
            server.startTimeout = 100;
            await server.start();
            assert.deepStrictEqual(stub.errors, [
                `Rig: couldn't run ${rig}: rig lsp didn't answer in 0.1 s. A rig from 0.6.0 or before has no rig lsp; update it.`,
            ]);
            assert.strictEqual(server.client, null);
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'stop 0']);
            await until('the stop to end its server', () => stub.clients[0].state === CLIENT_STATE.StartFailed);
            stub.clientStartDelay = 0;
            stub.compilerPath = fakeRig(dir, path.join('other', RIG_FILE));
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            const client = server.client;
            assert.ok(client === stub.clients[1] && client.started);
            // The client starts it again after a crash, and that start never
            // ends.
            let answer;
            client.state = CLIENT_STATE.Starting;
            client.start = () => new Promise((resolve) => (answer = resolve));
            let timer;
            const late = new Promise((resolve) => (timer = setTimeout(resolve, 5000, 'late')));
            try {
                const ended = await Promise.race([loadExtension().deactivate().then(() => 'done'), late]);
                assert.strictEqual(ended, 'done', 'deactivate waits for a start that never ends');
            } finally {
                clearTimeout(timer);
                if (answer) answer(); // so the queue goes on, whatever happened
            }
            assert.strictEqual(stub.errors.length, 1, stub.errors.join('\n'));
        }, false);
    });
});

// A rig lsp that stopped is started again by the client, which then
// refuses to stop it until that start has settled: a new compiler, or
// deactivate, meanwhile waits for it, and stops it after, so it doesn't
// run on beside the new one, or after the extension. Meanwhile the client
// is the extension's again: if that start fails, it doesn't try once more,
// nor say so.
check('a rig lsp the client is starting again is stopped once that start is over', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir, path.join('one', 'rig.exe'));
        await withActivation(async (server) => {
            for (const done of ['started', 'failed']) {
                const client = server.client;
                let settle;
                const restart = new Promise((resolve, reject) => (settle = done === 'started' ? resolve : reject));
                client.state = CLIENT_STATE.Starting;
                client.start = () =>
                    restart.then(
                        () => (client.state = CLIENT_STATE.Running),
                        (e) => {
                            client.state = CLIENT_STATE.StartFailed;
                            throw e;
                        },
                    );
                const before = stub.clientLog.length;
                stub.compilerPath = fakeRig(dir, path.join(done, 'rig.exe'));
                fire('configuration', settingsChanged('rig.compilerPath'));
                await sleep(50);
                // What it did meanwhile is checked once the start is over:
                // till then, deactivate (after a failed check) would wait
                // for it forever. Being stopped, it starts nothing again and
                // shows nothing, however that start ends.
                const meanwhile = stub.clientLog.slice(before);
                const closed = client.clientOptions.errorHandler.closed();
                client.error('a forced error', undefined, 'force');
                const shown = stub.errors.slice();
                settle(new Error('spawn ENOENT'));
                await server.start();
                assert.deepStrictEqual(meanwhile, [], `${done}: stopped while starting`);
                assert.deepStrictEqual(closed, { action: clientStub.CloseAction.DoNotRestart, handled: true }, done);
                assert.deepStrictEqual(shown, [], `${done}: the client showed an error while being stopped`);
                const index = stub.clients.indexOf(client);
                assert.deepStrictEqual(stub.clientLog.slice(before, before + 2), [`stop ${index}`, `start ${index + 1}`], done);
                assert.strictEqual(client.stopped, done === 'started', `${done}: the restarted rig lsp runs on`);
                assert.strictEqual(server.client, stub.clients[index + 1]);
            }
            assert.deepStrictEqual(stub.errors, []);
        });
    });
});

// Runs `fn` with the PATH `dirs`, its directories, and puts the PATH back.
async function withSearchPath(dirs, fn) {
    const searched = process.env.PATH;
    process.env.PATH = dirs.join(path.delimiter);
    try {
        return await fn();
    } finally {
        process.env.PATH = searched;
    }
}

// The compiler's file name: rig.exe on Windows, rig elsewhere.
const RIG_FILE = process.platform === 'win32' ? 'rig.exe' : 'rig';

// What the output channel Rig says when rig lsp doesn't start in Restricted
// Mode: there's no rig outside the workspace, or the one found (`rig`) is in
// it.
const NO_OUTSIDE_RIG =
    "rig lsp isn't started in Restricted Mode: there's no rig outside the workspace (on the PATH or in your user settings' rig.compilerPath).";
const inWorkspace = (rig) =>
    `rig lsp isn't started in Restricted Mode with ${rig}, which is in the workspace: ` +
    "trust the workspace, or put rig on the PATH or in your user settings' rig.compilerPath.";

// In Restricted Mode rig lsp still checks, without running a program's #run
// code: runCompileTimeCode is false from the very first initialize. rig
// itself mustn't come from the folder, which may be a stranger's: the
// folder's bin/rig, which a build in a trusted one would run, is passed
// over for the PATH's, outside it. Nothing is wrong, so nothing is said.
check('in Restricted Mode rig lsp runs no #run, with a rig from outside the workspace', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const folder = path.join(dir, 'ws');
        fakeRig(folder);
        const outside = fakeRig(dir, path.join('path', RIG_FILE));
        stub.folders = [fakeFolder(folder)];
        stub.trusted = false;
        await withSearchPath([path.dirname(outside)], () =>
            withActivation(async (server) => {
                assert.strictEqual(stub.clients.length, 1);
                const [client] = stub.clients;
                assert.strictEqual(server.client, client);
                assert.ok(client.started);
                assert.strictEqual(client.serverOptions.command, outside);
                assert.deepStrictEqual(client.initialized, { ...DEFAULT_SETTINGS, runCompileTimeCode: false });
                assert.strictEqual(client.clientOptions.initializationOptions().runCompileTimeCode, false);
                assert.deepStrictEqual([stub.errors, stub.output], [[], []]);
            }),
        );
    });
});

// Every way to a compiler in the workspace is refused in Restricted Mode:
// a user rig.compilerPath with ${workspaceFolder} or a relative path (a
// workspace's own isn't given, VS Code's rule), a PATH entry into the
// folder, one that's a link into it, as its real path shows, one into the
// real folder of a folder opened through a link, one into a folder other
// than the first, and on Windows one by the folder's short name. That's no error: one line in the output channel
// Rig, once, however often the server looks again; and so is there being
// no rig outside at all, or a user rig.compilerPath naming none, or one
// that isn't a path. A relative PATH entry names no rig: the extension
// would look for it from its own directory, here one with a bin/rig, but
// rig lsp would run what it names from the workspace folder, the folder's
// own bin/rig.
check('in Restricted Mode a rig inside the workspace isn\'t run, and that\'s said once, quietly', async () => {
    await withAsyncScratch(async (dir) => {
        const folder = path.join(dir, 'ws');
        const rig = fakeRig(folder);
        const link = path.join(dir, 'link');
        fs.symlinkSync(path.dirname(rig), link, 'junction');
        const linkedFolder = path.join(dir, 'ws-link');
        fs.symlinkSync(folder, linkedFolder, 'junction');
        const second = path.join(dir, 'ws2');
        const secondRig = fakeRig(second);
        fakeRig(dir);
        const nothere = path.join(dir, 'nothere', RIG_FILE);
        const cases = [
            ['no rig outside', '', [], NO_OUTSIDE_RIG],
            [
                'a rig.compilerPath that isn\'t there',
                nothere,
                [],
                `rig lsp isn't started in Restricted Mode. The setting rig.compilerPath is "${nothere}", but ${nothere} isn't a program.`,
            ],
            [
                'a rig.compilerPath that isn\'t a path',
                5,
                [],
                "rig lsp isn't started in Restricted Mode. The setting rig.compilerPath is 5, which isn't a path.",
            ],
            ['${workspaceFolder}', '${workspaceFolder}/bin/rig', [], inWorkspace(rig)],
            ['a relative rig.compilerPath', 'bin/rig', [], inWorkspace(rig)],
            ['a PATH entry in the folder', '', [path.dirname(rig)], inWorkspace(rig)],
            ['a PATH entry linked into it', '', [link], inWorkspace(path.join(link, RIG_FILE))],
            ['a folder opened through a link', '', [path.dirname(rig)], inWorkspace(rig), [linkedFolder]],
            ['a PATH entry in the second folder', '', [path.dirname(secondRig)], inWorkspace(secondRig), [folder, second]],
            ['a relative PATH entry', '', ['bin'], NO_OUTSIDE_RIG],
        ];
        // On Windows a PATH entry may name the folder by its short (8.3)
        // name, as PATH entries often do (C:\PROGRA~1): its real path is the
        // long one. A volume that keeps no short names can't give one, which
        // is said once the other cases have passed.
        const short = process.platform === 'win32' ? shortPath(path.dirname(rig)) : '';
        if (short.includes('~')) cases.push(['a PATH entry by its short name', '', [short], inWorkspace(path.join(short, RIG_FILE))]);
        const cwd = process.cwd();
        for (const [what, setting, searched, line, folders = [folder]] of cases) {
            reset();
            stub.folders = folders.map(fakeFolder);
            stub.trusted = false;
            stub.compilerPath = setting;
            // The extension's directory holds a bin/rig, outside the workspace.
            process.chdir(dir);
            try {
                await withSearchPath(searched, () =>
                    withActivation(async (server) => {
                        assert.deepStrictEqual([stub.clients.length, server.client], [0, null], what);
                        assert.deepStrictEqual(stub.errors, [], what);
                        assert.deepStrictEqual(stub.output, [line], what);
                        await server.refresh();
                        fire('configuration', settingsChanged('rig.check'));
                        fire('folders', { added: [], removed: [] });
                        await server.start();
                        assert.deepStrictEqual(stub.output, [line], `${what}: said again`);
                        assert.strictEqual(stub.clients.length, 0, what);
                    }),
                );
            } finally {
                process.chdir(cwd);
            }
        }
        if (process.platform === 'win32' && !short.includes('~')) {
            throw new Skipped(`the volume gives ${path.dirname(rig)} no short name: the other cases passed`);
        }
    });
});

// `file`'s short (8.3) path, as cmd's %~s gives it, on Windows: the path as
// it is where the volume keeps no short names.
function shortPath(file) {
    return require('child_process').execSync(`for %I in ("${file}") do @echo %~sI`, { encoding: 'utf8', windowsHide: true }).trim();
}

// The line is said once till the reason changes: another reason is said
// at once, and so is the same one again once a compiler was found between.
check('in Restricted Mode the line is said again for another reason, or after a compiler', async () => {
    await withAsyncScratch(async (dir) => {
        const folder = path.join(dir, 'ws');
        const rig = fakeRig(folder);
        const outside = fakeRig(dir, path.join('path', RIG_FILE));
        reset();
        stub.folders = [fakeFolder(folder)];
        stub.trusted = false;
        await withSearchPath([], () =>
            withActivation(async (server) => {
                assert.deepStrictEqual(stub.output, [NO_OUTSIDE_RIG]);
                stub.compilerPath = '${workspaceFolder}/bin/rig';
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.deepStrictEqual(stub.output, [NO_OUTSIDE_RIG, inWorkspace(rig)]);
                stub.compilerPath = '';
                process.env.PATH = path.dirname(outside);
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.strictEqual(stub.clients.length, 1);
                assert.strictEqual(server.client, stub.clients[0]);
                assert.strictEqual(stub.clients[0].serverOptions.command, outside);
                stub.compilerPath = '${workspaceFolder}/bin/rig';
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.strictEqual(server.client, null);
                assert.ok(stub.clients[0].stopped);
                assert.deepStrictEqual(stub.output, [NO_OUTSIDE_RIG, inWorkspace(rig), inWorkspace(rig)]);
                stub.compilerPath = '';
                process.env.PATH = '';
                fire('configuration', settingsChanged('rig.compilerPath'));
                await server.start();
                assert.deepStrictEqual(stub.output, [NO_OUTSIDE_RIG, inWorkspace(rig), inWorkspace(rig), NO_OUTSIDE_RIG]);
                assert.strictEqual(stub.clients.length, 1);
                assert.deepStrictEqual(stub.errors, []);
            }),
        );
    });
});

// Trust granted, rig lsp runs #run code: the same compiler gets the settings
// again, runCompileTimeCode true, and checks every program again. The
// folder's bin/rig, allowed now, is another compiler, and restarts it; with
// none running before, it starts it.
check('granting trust checks again with #run, or restarts with the folder\'s rig', async () => {
    await withAsyncScratch(async (dir) => {
        const folder = path.join(dir, 'ws');
        fs.mkdirSync(folder);
        const outside = fakeRig(dir, path.join('path', RIG_FILE));
        const sent = (settings) => ({ method: 'workspace/didChangeConfiguration', params: { settings: { rig: settings } } });
        const untrusted = { ...DEFAULT_SETTINGS, runCompileTimeCode: false };

        // The PATH's rig the only one: the same rig lsp, told.
        reset();
        stub.folders = [fakeFolder(folder)];
        stub.trusted = false;
        await withSearchPath([path.dirname(outside)], () =>
            withActivation(async (server) => {
                const [client] = stub.clients;
                assert.deepStrictEqual(client.initialized, untrusted);
                stub.trusted = true;
                fire('trust');
                await server.start();
                assert.strictEqual(stub.clients.length, 1, 'restarted for the same compiler');
                assert.deepStrictEqual(client.notifications, [sent(DEFAULT_SETTINGS)]);
                assert.deepStrictEqual(stub.errors, []);
            }),
        );

        // The folder's bin/rig there too: rig lsp starts anew from it.
        const rig = fakeRig(folder);
        reset();
        stub.folders = [fakeFolder(folder)];
        stub.trusted = false;
        await withSearchPath([path.dirname(outside)], () =>
            withActivation(async (server) => {
                stub.trusted = true;
                fire('trust');
                await server.start();
                assert.deepStrictEqual(stub.clientLog, ['start 0', 'started 0', 'stop 0', 'start 1', 'started 1']);
                assert.deepStrictEqual(stub.clients.map((c) => c.serverOptions.command), [outside, rig]);
                assert.deepStrictEqual(stub.clients.map((c) => c.initialized), [untrusted, DEFAULT_SETTINGS]);
                assert.strictEqual(server.client, stub.clients[1]);
                assert.deepStrictEqual(stub.clients[0].notifications, [], 'the stopped rig lsp was told');
            }),
        );

        // No rig outside: none ran, and the folder's starts it.
        reset();
        stub.folders = [fakeFolder(folder)];
        stub.trusted = false;
        await withSearchPath([], () =>
            withActivation(async (server) => {
                assert.deepStrictEqual([stub.clients.length, stub.output], [0, [NO_OUTSIDE_RIG]]);
                stub.trusted = true;
                fire('trust');
                await server.start();
                assert.strictEqual(stub.clients.length, 1);
                assert.strictEqual(server.client, stub.clients[0]);
                assert.strictEqual(stub.clients[0].serverOptions.command, rig);
                assert.deepStrictEqual(stub.clients[0].initialized, DEFAULT_SETTINGS);
                assert.deepStrictEqual(stub.errors, []);
            }),
        );
    });
});

// A build writes the compiler rig lsp runs (building Rig, with its own
// repository open): it restarts, from the new one, once the file has
// stopped changing for a second, so a rig half written never starts. A
// delete does nothing, since the build's create follows (build.bat moves the
// running rig.exe aside first). One that couldn't start is tried again once
// rebuilt. A restart while another still starts rig lsp waits for it.
// Another compiler is watched instead, and a wait for the old one's build
// is dropped; none is watched once the extension stops.
check('a rebuilt compiler restarts rig lsp, once its file has stopped changing', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const rig = fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        loadExtension();
        const first = activated.watchers.length;
        const name = `${path.dirname(rig)}|${path.basename(rig)}`;
        const watchers = () => activated.watchers.slice(first).filter((w) => w.name === name);
        await withActivation(async (server) => {
            assert.strictEqual(watchers().length, 1, "no watcher of the compiler's file");
            const [watcher] = watchers();
            assert.ok(watcher.pattern instanceof RelativePattern);
            assert.strictEqual(watcher.pattern.base.fsPath, path.dirname(rig));
            assert.strictEqual(watcher.pattern.pattern, path.basename(rig));
            for (let i = 0; i < 3; i++) {
                if (i) await sleep(300);
                fire(`watch:change:${name}`, fileUri(rig));
            }
            await sleep(700);
            assert.strictEqual(stub.clients.length, 1, 'restarted while the build still wrote it');
            await sleep(600);
            assert.strictEqual(stub.clients.length, 2, 'not restarted a second after the build wrote it');
            await server.start();
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'started 0', 'stop 0', 'start 1', 'started 1']);
            assert.strictEqual(server.client, stub.clients[1]);
            assert.strictEqual(stub.clients[1].serverOptions.command, rig);
            assert.deepStrictEqual(watchers().filter((w) => !w.disposed), [watcher], 'the compiler is watched twice');

            fire(`watch:delete:${name}`, fileUri(rig));
            await sleep(1300);
            assert.strictEqual(stub.clients.length, 2, 'a delete restarted rig lsp');

            // A rebuilt rig that can't start is said, and the next build's
            // tried.
            stub.clientStart = new Error('spawn EINVAL');
            fire(`watch:create:${name}`, fileUri(rig));
            await until('the failed restart', () => stub.clients.length === 3);
            await server.start();
            assert.strictEqual(server.client, null);
            assert.deepStrictEqual(stub.errors, [`Rig: couldn't run ${rig}: spawn EINVAL. A rig from 0.6.0 or before has no rig lsp; update it.`]);
            stub.clientStart = undefined;
            fire(`watch:change:${name}`, fileUri(rig));
            await until('the next restart', () => stub.clients.length === 4);
            await server.start();
            assert.strictEqual(server.client, stub.clients[3]);
            assert.ok(stub.clients[3].started);

            // A restart that comes while the one before still starts rig lsp
            // waits for it: never two at once, each stopped before the next.
            stub.clientStartDelay = 1500;
            const before = stub.clientLog.length;
            fire(`watch:change:${name}`, fileUri(rig));
            await sleep(1300);
            fire(`watch:change:${name}`, fileUri(rig));
            await until('both restarts', () => stub.clients.length === 6 && stub.clients[5].started);
            await server.start();
            assert.deepStrictEqual(stub.clientLog.slice(before), ['stop 3', 'start 4', 'started 4', 'stop 4', 'start 5', 'started 5']);
            assert.strictEqual(server.client, stub.clients[5]);
            stub.clientStartDelay = 0;

            // Another compiler: the first is no longer watched, and its
            // changes restart nothing, nor does a build of it that was still
            // being waited for.
            fire(`watch:change:${name}`, fileUri(rig));
            await sleep(300);
            const other = fakeRig(dir, path.join('other', RIG_FILE));
            stub.compilerPath = other;
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            assert.strictEqual(stub.clients.length, 7);
            assert.ok(watcher.disposed, 'the old compiler is still watched');
            const otherName = `${path.dirname(other)}|${path.basename(other)}`;
            const otherWatchers = activated.watchers.slice(first).filter((w) => w.name === otherName);
            assert.strictEqual(otherWatchers.length, 1, 'the new compiler isn\'t watched');
            fire(`watch:change:${name}`, fileUri(rig));
            await sleep(1300);
            assert.strictEqual(stub.clients.length, 7, 'the old compiler restarted rig lsp');
            await loadExtension().deactivate();
            assert.ok(otherWatchers[0].disposed, 'the compiler is watched after the extension stopped');
        });
    });
});

// A compiler no longer found (here a rig.compilerPath that names nothing)
// is no longer watched: a build of it restarts nothing.
check('a compiler no longer found is no longer watched', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        const rig = fakeRig(dir);
        stub.folders = [fakeFolder(dir)];
        loadExtension();
        const first = activated.watchers.length;
        const name = `${path.dirname(rig)}|${path.basename(rig)}`;
        await withActivation(async (server) => {
            const [watcher] = activated.watchers.slice(first).filter((w) => w.name === name);
            assert.ok(watcher, "no watcher of the compiler's file");
            assert.strictEqual(stub.clients.length, 1);
            stub.compilerPath = path.join(dir, 'nowhere', RIG_FILE);
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.start();
            assert.strictEqual(server.client, null);
            assert.strictEqual(stub.errors.length, 1, 'the missing compiler is not said');
            assert.ok(watcher.disposed, 'the compiler no longer found is still watched');
            fire(`watch:change:${name}`, fileUri(rig));
            await sleep(1300);
            assert.strictEqual(stub.clients.length, 1, 'the compiler no longer found restarted rig lsp');
        });
    });
});

// deactivate, which VS Code awaits, stops rig lsp and resolves once it has
// stopped; nothing starts it again after.
check('deactivate stops rig lsp', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        await withActivation(async (server) => {
            const client = server.client;
            client.stop = () => sleep(100).then(() => (client.stopped = true));
            await loadExtension().deactivate();
            assert.ok(client.stopped, 'deactivate resolved before rig lsp stopped');
            assert.strictEqual(server.client, null);
            stub.compilerPath = fakeRig(dir, path.join('other', 'rig.exe'));
            fire('configuration', settingsChanged('rig.compilerPath'));
            await server.refresh();
            assert.strictEqual(stub.clients.length, 1, 'rig lsp started after deactivate');
        });
    });
});

// deactivate while a change of compiler waits for the old rig lsp to stop:
// the new compiler is neither started nor watched, with nothing left to
// dispose of its watcher.
check('deactivate during a change of compiler starts and watches nothing', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        loadExtension();
        const first = activated.watchers.length;
        await withActivation(async (server) => {
            const client = server.client;
            client.stop = () => sleep(200).then(() => (client.stopped = true));
            const other = fakeRig(dir, path.join('other', RIG_FILE));
            stub.compilerPath = other;
            fire('configuration', settingsChanged('rig.compilerPath'));
            await sleep(50);
            await loadExtension().deactivate();
            assert.ok(client.stopped, 'deactivate resolved before rig lsp stopped');
            assert.strictEqual(stub.clients.length, 1, 'rig lsp started after deactivate');
            const otherName = `${path.dirname(other)}|${path.basename(other)}`;
            const watched = activated.watchers.slice(first).filter((w) => w.name === otherName);
            assert.deepStrictEqual(watched, [], 'the new compiler is watched after deactivate');
        });
    });
});

// deactivate while rig lsp's first start waits for its answer: once it's
// started, it's stopped, and deactivate resolves only then. Left running,
// nothing would be left to stop it.
check('deactivate during rig lsp\'s first start stops it once it has started', async () => {
    await withAsyncScratch(async (dir) => {
        reset();
        stub.folders = [fakeFolder(dir)];
        stub.compilerPath = fakeRig(dir);
        await withActivation(async (server) => {
            assert.strictEqual(stub.clients.length, 0, 'rig lsp started in a workspace that isn\'t a Rig one');
            stub.clientStartDelay = 300;
            server.start();
            await until('the start', () => stub.clients.length === 1);
            await loadExtension().deactivate();
            assert.deepStrictEqual(stub.clientLog, ['start 0', 'started 0', 'stop 0']);
            assert.ok(stub.clients[0].stopped, 'rig lsp was left running');
            assert.strictEqual(server.client, null);
            assert.strictEqual(stub.clients.length, 1);
        }, false);
    });
});

// --- The language server, with the real client -------------------------------
//
// FakeClient does what the checks above need of the client. These run the
// real one, vscode-languageclient: as the bundle holds it, against a rig
// lsp that can't start, to see what the user would: how often it runs,
// and every message shown; and from node_modules, to pin the parts of its
// API the extension relies on (the inlay hint feature).

// Run as a Node of its own (-e), with the bundle's path, a workspace
// folder, the compiler (rig.compilerPath), how it fails (`gone`: removed
// between findCompiler and the spawn, as a build may do; else as it is)
// and CLIENT_CLASSES as JSON: activates the bundle with a stand-in vscode,
// the folder a Rig one, waits for rig lsp's start and 3 s more, for the
// client's restarts, if any, and deactivates it. It prints, as its last
// line, RESULT and the messages shown, as JSON. The stand-in has what the
// extension reads and the client loads with; whatever else of VS Code's it
// touches is `anything`, which can be called, made, or read further, and
// does nothing.
async function realClientChild() {
    const [bundle, folder, compiler, how, classes] = process.argv.slice(1);
    const Module = require('module');
    const path = require('path');
    const resolve = Module._resolveFilename;
    Module._resolveFilename = function (request, ...rest) {
        return request === 'vscode' ? 'vscode' : resolve.call(this, request, ...rest);
    };
    if (how === 'gone') {
        const child_process = require('child_process');
        const spawn = child_process.spawn;
        child_process.spawn = (command, ...rest) => spawn(`${command}.gone`, ...rest);
    }
    const anything = () =>
        new Proxy(function () {}, {
            get: (target, key) => (key === 'then' ? undefined : key === Symbol.toPrimitive ? () => '' : anything()),
            apply: () => anything(),
            construct: () => anything(),
        });
    const withRest = (known) => new Proxy(known, { get: (target, key) => (key in target ? target[key] : anything()) });
    const shown = [];
    const show = (message) => {
        shown.push(message);
        return Promise.resolve(undefined);
    };
    const uri = (p) => ({ scheme: 'file', fsPath: p, path: p, toString: () => `file://${p}` });
    class EventEmitter {
        constructor() {
            this.event = () => ({ dispose() {} });
        }
        fire() {}
        dispose() {}
    }
    const vscode = withRest({
        version: '1.91.0',
        EventEmitter,
        Uri: withRest({ file: uri }),
        workspace: withRest({
            workspaceFolders: [{ uri: uri(folder), name: path.basename(folder), index: 0 }],
            isTrusted: true,
            textDocuments: [],
            getConfiguration: () => ({ get: (key, fallback) => (key === 'compilerPath' ? compiler : fallback) }),
            findFiles: async () => [uri(path.join(folder, 'main.rig'))],
        }),
        window: withRest({ showErrorMessage: show, showWarningMessage: show, showInformationMessage: show }),
        commands: withRest({ executeCommand: async () => undefined }),
    });
    for (const name of JSON.parse(classes)) vscode[name] = class {};
    require.cache.vscode = { id: 'vscode', filename: 'vscode', loaded: true, exports: vscode };
    const extension = require(bundle);
    const sleep = (ms) => new Promise((done) => setTimeout(done, ms));
    extension.activate({ subscriptions: [] });
    await sleep(500);
    await extension.forTests.server().start();
    await sleep(3000);
    await extension.deactivate();
    console.log(`RESULT ${JSON.stringify(shown)}`);
    process.exit(0);
}

// A rig from before rig lsp prints its usage and exits as rig lsp starts:
// the client would start it again, four times, and show its own errors,
// each time, whatever revealOutputChannelOn says. It runs once, and the
// extension's error is the one message. The same for a rig the client
// can't spawn, which it rejects with a string, not an Error. Node stands
// in for the old rig: `node lsp --stdio`, run in the home directory, which
// is the folder here (HOME and USERPROFILE, which os.homedir reads), runs
// the folder's lsp.js, which notes it ran.
check('the real client runs a rig lsp that can\'t start once, and only the extension says so', () => {
    withBundle((out) => {
        const dir = path.join(out, 'folder');
        fs.mkdirSync(dir);
        makeTree(dir, {
            'main.rig': 'main :: () {}\n',
            'lsp.js':
                "require('fs').appendFileSync(require('path').join(__dirname, 'ran.log'), 'ran\\n');\n" +
                "process.stderr.write('usage: rig build [FILE.rig]\\n');\n" +
                'process.exit(2);\n',
        });
        const run = (how) => {
            const result = require('child_process').spawnSync(
                process.execPath,
                ['-e', `(${realClientChild})()`, path.join(out, 'extension.js'), dir, process.execPath, how, JSON.stringify(CLIENT_CLASSES)],
                { encoding: 'utf8', timeout: 60000, env: { ...process.env, HOME: dir, USERPROFILE: dir } },
            );
            const last = result.stdout.trim().split('\n').pop();
            assert.ok(last.startsWith('RESULT '), `the real client's run failed (${result.status}): ${result.stdout}${result.stderr}`);
            return JSON.parse(last.slice('RESULT '.length));
        };
        const node = process.execPath;
        const ending = '. A rig from 0.6.0 or before has no rig lsp; update it.';
        const old = run('old');
        assert.strictEqual(fs.readFileSync(path.join(dir, 'ran.log'), 'utf8'), 'ran\n', 'the old rig ran more than once');
        assert.strictEqual(old.length, 1, old.join('\n---\n'));
        assert.ok(old[0].startsWith(`Rig: couldn't run ${node}: `) && old[0].endsWith(ending), old[0]);
        const gone = run('gone');
        assert.strictEqual(gone.length, 1, gone.join('\n---\n'));
        assert.ok(gone[0].startsWith(`Rig: couldn't run ${node}: `) && gone[0].endsWith(ending), gone[0]);
        assert.ok(gone[0].includes('ENOENT') && !gone[0].includes('undefined'), gone[0]);
    });
});

// Run as a Node of its own (-e), with editors/vscode/node_modules and
// CLIENT_CLASSES as JSON: makes the real client with a stand-in vscode
// (anything but what's named, as realClientChild's) and a middleware that
// records its calls, registers the inlay hint provider a rig lsp
// announcing hints would have it register, and asks the feature for a Rig
// document's provider, and for another's, then fires the one and asks it
// for hints. It prints, as its last line, RESULT and what it saw, as JSON.
async function realInlayChild() {
    const [modules, classes] = process.argv.slice(1);
    const Module = require('module');
    const path = require('path');
    const resolve = Module._resolveFilename;
    Module._resolveFilename = function (request, ...rest) {
        return request === 'vscode' ? 'vscode' : resolve.call(this, request, ...rest);
    };
    const anything = () =>
        new Proxy(function () {}, {
            get: (target, key) => (key === 'then' ? undefined : key === Symbol.toPrimitive ? () => '' : anything()),
            apply: () => anything(),
            construct: () => anything(),
        });
    const withRest = (known) => new Proxy(known, { get: (target, key) => (key in target ? target[key] : anything()) });
    let fired = 0;
    class EventEmitter {
        constructor() {
            this.event = () => ({ dispose() {} });
        }
        fire() {
            fired++;
        }
        dispose() {}
    }
    const vscode = withRest({
        version: '1.91.0',
        EventEmitter,
        // A document selector matches a document of its language.
        languages: withRest({ match: (selector, document) => (selector.some((s) => s.language === document.languageId) ? 10 : 0) }),
    });
    for (const name of JSON.parse(classes)) vscode[name] = class {};
    require.cache.vscode = { id: 'vscode', filename: 'vscode', loaded: true, exports: vscode };
    // As extension.js requires it, through the package's exports.
    const { LanguageClient } = require(require.resolve('vscode-languageclient/node', { paths: [path.dirname(modules)] }));
    const asked = [];
    const selector = [{ scheme: 'file', language: 'rig' }];
    const client = new LanguageClient('rig', 'Rig Language Server', { command: 'rig' }, {
        documentSelector: selector,
        middleware: {
            provideInlayHints: (document, range, token, next) => {
                asked.push([document.languageId, range, token, typeof next]);
                return [];
            },
        },
    });
    const feature = client.getFeature('textDocument/inlayHint');
    const rig = { uri: { scheme: 'file', fsPath: '/a.rig' }, languageId: 'rig' };
    const other = { uri: { scheme: 'file', fsPath: '/a.txt' }, languageId: 'plaintext' };
    const result = { getProvider: typeof feature.getProvider, before: feature.getProvider(rig) === undefined };
    feature.register({ id: 'hints', registerOptions: { documentSelector: selector } });
    const provider = feature.getProvider(rig);
    result.other = feature.getProvider(other) === undefined;
    result.emitter = provider.onDidChangeInlayHints instanceof EventEmitter;
    provider.onDidChangeInlayHints.fire();
    result.fired = fired;
    result.hints = await provider.provider.provideInlayHints(rig, 'the range', 'the token');
    result.asked = asked;
    console.log(`RESULT ${JSON.stringify(result)}`);
    process.exit(0);
}

// The extension refreshes the hints through the client's inlay hint
// feature, getFeature('textDocument/inlayHint'): getProvider(document) is
// the provider registered for a document, if any, and its
// onDidChangeInlayHints an EventEmitter (FakeClient stands in for them).
// A provider asks the middleware for hints, with the document, the range,
// the token and the client's own way to ask rig lsp, next. All as the
// real client does it, in the version the lockfile pins.
check('the real client\'s inlay hint feature is as the extension uses it', () => {
    const modules = packages();
    const result = require('child_process').spawnSync(
        process.execPath,
        ['-e', `(${realInlayChild})()`, modules, JSON.stringify(CLIENT_CLASSES)],
        { encoding: 'utf8', timeout: 60000 },
    );
    const last = result.stdout.trim().split('\n').pop();
    assert.ok(last.startsWith('RESULT '), `the real client's run failed (${result.status}): ${result.stdout}${result.stderr}`);
    assert.deepStrictEqual(JSON.parse(last.slice('RESULT '.length)), {
        getProvider: 'function',
        before: true,
        other: true,
        emitter: true,
        fired: 1,
        hints: [],
        asked: [['rig', 'the range', 'the token', 'function']],
    });
});

// --- The language server, the real one ---------------------------------------
//
// rig lsp itself, as the stand-in client was told to start it: what the
// extension gives it, the settings first, works with the rig this
// repository built.

const url = require('url');

// A file's path as a publish's URI names it, or as the check names it, the
// same for the same file: its real path (the temporary directory may be
// named through a link, or by a short name on Windows), in any case on
// Windows.
function samePlace(file) {
    let real = file;
    try {
        real = fs.realpathSync.native(file);
    } catch {
        // gone: as it's named
    }
    return process.platform === 'win32' ? real.toLowerCase() : real;
}

// The real rig lsp, started as the stand-in client was told to (an
// activation of its own, withActivation, with the stand-ins as the caller
// set them): serverOptions' command, with its arguments and --stdio, which
// the real client adds for the stdio transport, in its cwd, with a cache
// of its own as RIG_CACHE. A driver speaks LSP to it over its pipes, in
// Content-Length frames: initialize, with `folder` the workspace folder and
// the client's initializationOptions; initialized; and rig/idle, a request
// rig lsp answers once nothing is checked or waits to be. Then, for each
// of `settingsChanges` (settings objects), workspace/didChangeConfiguration
// with it, and rig/idle again; then shutdown and exit. A request of the
// server's (registerCapability, for its file watchers) is answered null.
//
// Resolves with { phases, capabilities, status, log }: what rig lsp
// published before each rig/idle's answer, a Map from each file
// (samePlace) to the last diagnostics it got; the capabilities its answer
// to initialize announced; the status it exited with; and what it wrote to
// stderr, its log. It fails if the log says a setting was refused.
async function runServer(folder, settingsChanges = []) {
    return withActivation(async (server) => {
        const client = server.client;
        assert.ok(client && client.started, `the extension started no rig lsp: ${stub.errors.join('\n')}`);
        const { command, args, options } = client.serverOptions;
        const cache = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-cache-'));
        const child = require('child_process').spawn(command, [...args, '--stdio'], {
            cwd: options.cwd,
            env: { ...process.env, RIG_CACHE: cache },
            windowsHide: true,
        });
        let log = '';
        child.stderr.setEncoding('utf8');
        child.stderr.on('data', (text) => (log += text));
        child.stdin.on('error', () => {}); // it ended before reading it all: the requests fail below
        const pending = new Map(); // a request's id -> { resolve, reject }
        const status = new Promise((resolve) =>
            child.on('close', (code) => {
                for (const { reject } of pending.values()) reject(new Error(`rig lsp ended (status ${code}):\n${log}`));
                pending.clear();
                resolve(code);
            }),
        );
        const send = (message) => {
            const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...message }), 'utf8');
            child.stdin.write(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`, 'latin1'), body]));
        };
        let lastId = 0;
        const request = (method, params) =>
            new Promise((resolve, reject) => {
                const id = ++lastId;
                pending.set(id, { resolve, reject });
                send(params === undefined ? { id, method } : { id, method, params });
            });
        const phases = [new Map()];
        let input = Buffer.alloc(0);
        child.stdout.on('data', (chunk) => {
            input = Buffer.concat([input, chunk]);
            for (;;) {
                const end = input.indexOf('\r\n\r\n');
                if (end < 0) return;
                const length = Number((/Content-Length: *(\d+)/i.exec(input.subarray(0, end).toString('latin1')) || [])[1]);
                if (input.length < end + 4 + length) return;
                const message = JSON.parse(input.subarray(end + 4, end + 4 + length).toString('utf8'));
                input = input.subarray(end + 4 + length);
                if (message.method !== undefined && message.id !== undefined) {
                    send({ id: message.id, result: null });
                } else if (message.method === 'textDocument/publishDiagnostics') {
                    phases[phases.length - 1].set(samePlace(url.fileURLToPath(message.params.uri)), message.params.diagnostics);
                } else if (message.id !== undefined && pending.has(message.id)) {
                    pending.get(message.id).resolve(message);
                    pending.delete(message.id);
                }
            }
        });
        // A server that never answers fails the check, rather than holding
        // the run for good.
        const timer = setTimeout(() => child.kill(), 120000);
        try {
            const initialized = await request('initialize', {
                processId: null,
                rootUri: null,
                workspaceFolders: [{ uri: url.pathToFileURL(folder).href, name: path.basename(folder) }],
                capabilities: {},
                initializationOptions: client.clientOptions.initializationOptions(),
            });
            assert.ok(initialized.result, `initialize failed: ${JSON.stringify(initialized)}`);
            send({ method: 'initialized', params: {} });
            await request('rig/idle');
            for (const settings of settingsChanges) {
                phases.push(new Map());
                send({ method: 'workspace/didChangeConfiguration', params: { settings: { rig: settings } } });
                await request('rig/idle');
            }
            await request('shutdown');
            send({ method: 'exit' });
            const result = { phases, capabilities: initialized.result.capabilities, status: await status, log };
            // rig lsp only logs a setting it can't read, and keeps its own.
            assert.doesNotMatch(log, /the settings? \w* ?must be/, `rig lsp refused a setting:\n${log}`);
            return result;
        } finally {
            clearTimeout(timer);
            child.kill(); // ended already, unless a request failed
            await status;
            fs.rmSync(cache, { recursive: true, force: true });
        }
    });
}

// A file's diagnostics as [line, character, end line, end character,
// message], UTF-16 positions from 0, as rig lsp sends them.
function shownDiagnostics(diagnostics) {
    return (diagnostics || []).map((d) => [d.range.start.line, d.range.start.character, d.range.end.line, d.range.end.character, d.message]);
}

// The folder of the checks of the real rig lsp: main.rig, a program that
// loads world.rig, each with an error of its own (main.rig's after an é,
// one UTF-16 unit and two bytes); tests/t.rig, a program of its own with
// an error; and run.rig, whose #run ends the check with exit(3), before
// its error is found, when compile-time code runs.
function serverFolder(dir) {
    makeTree(dir, {
        'main.rig': '#load "world.rig";\n\nmain :: () {\n    s := "é"; greet(nosuch);\n}\n',
        'world.rig': 'greet :: (x: int) { y: int = "no"; }\n',
        tests: { 't.rig': 'main :: () { nope(); }\n' },
        'run.rig': 'exit :: (status: s32) #foreign libc;\nstop :: () -> int { exit(3); return 0; }\nN :: #run stop();\nmain :: () { x := nosuch; }\n',
    });
    return (name) => samePlace(path.join(dir, ...name.split('/')));
}

// Every file's errors, world.rig's though no editor opened it, before
// rig/idle's answer; in a trusted workspace run.rig's #run runs, and the
// check that ran it ends without an answer, which is said on its first
// line. rig.check off, sent as a change, clears every file's. A rig.main
// (main.rig, a program as it is) and a rig.checkTimeout of the folder's
// are sent as rig lsp takes them: it refuses neither (runServer).
check('rig lsp, started as the extension starts it, shows a program\'s errors in every file and takes the settings', async () => {
    const rig = realRig();
    await withAsyncScratch(async (dir) => {
        const file = serverFolder(dir);
        reset();
        stub.compilerPath = rig;
        stub.folders = [fakeFolder(dir)];
        stub.mains[dir] = 'main.rig';
        stub.checkTimeouts[dir] = 60;
        const { forTests } = loadExtension();
        const off = { ...forTests.serverSettings(), check: 'off' };
        assert.deepStrictEqual([off.main, off.checkTimeout], [[path.join(dir, 'main.rig')], 60]);
        const { phases, status, log } = await runServer(dir, [off]);
        const [first, cleared] = phases;
        const where = `\nrig lsp's log:\n${log}`;
        assert.deepStrictEqual(shownDiagnostics(first.get(file('main.rig'))), [[3, 20, 3, 26, "unknown identifier 'nosuch'"]], where);
        assert.deepStrictEqual(
            shownDiagnostics(first.get(file('world.rig'))),
            [[0, 29, 0, 33, "a value of type 'string' doesn't convert to 'int' implicitly"]],
            where,
        );
        assert.deepStrictEqual(
            shownDiagnostics(first.get(file('run.rig'))),
            [[0, 0, 0, 0, 'rig lsp-check stopped without an answer (exit status 3)']],
            where,
        );
        assert.deepStrictEqual(shownDiagnostics(first.get(file('tests/t.rig'))), [[0, 13, 0, 17, "unknown identifier 'nope'"]], where);
        for (const name of ['main.rig', 'world.rig', 'run.rig', 'tests/t.rig']) {
            assert.deepStrictEqual(cleared.get(file(name)), [], `${name}'s errors weren't cleared${where}`);
        }
        assert.strictEqual(status, 0, where);
    });
});

// In Restricted Mode, with a rig from outside the folder (this repository's,
// as a user's rig.compilerPath), rig lsp checks without running #run code:
// run.rig's #run doesn't end the check, and its own error is found.
check('in Restricted Mode rig lsp, started as the extension starts it, runs no #run code', async () => {
    const rig = realRig();
    await withAsyncScratch(async (dir) => {
        const file = serverFolder(dir);
        reset();
        stub.compilerPath = rig;
        stub.folders = [fakeFolder(dir)];
        stub.trusted = false;
        const { phases, status, log } = await runServer(dir);
        const [first] = phases;
        const where = `\nrig lsp's log:\n${log}`;
        assert.deepStrictEqual(shownDiagnostics(first.get(file('run.rig'))), [[3, 18, 3, 24, "unknown identifier 'nosuch'"]], where);
        assert.deepStrictEqual(shownDiagnostics(first.get(file('main.rig'))), [[3, 20, 3, 26, "unknown identifier 'nosuch'"]], where);
        for (const [name, diagnostics] of first) {
            for (const d of diagnostics) assert.doesNotMatch(d.message, /exit status 3/, `${name}${where}`);
        }
        assert.strictEqual(status, 0, where);
    });
});

// The folder's rig.exclude reaches rig lsp: tests/t.rig, a program of its
// own, is left out of the workspace's programs, and nothing is published
// for it; the other programs are checked as before.
check('rig lsp, started as the extension starts it, leaves out what rig.exclude names', async () => {
    const rig = realRig();
    await withAsyncScratch(async (dir) => {
        const file = serverFolder(dir);
        reset();
        stub.compilerPath = rig;
        stub.folders = [fakeFolder(dir)];
        stub.excludes[dir] = ['tests/**'];
        const { phases, status, log } = await runServer(dir);
        const [first] = phases;
        const where = `\nrig lsp's log:\n${log}`;
        assert.ok(!first.has(file('tests/t.rig')), `tests/t.rig got a publish${where}`);
        assert.deepStrictEqual(shownDiagnostics(first.get(file('main.rig'))), [[3, 20, 3, 26, "unknown identifier 'nosuch'"]], where);
        assert.strictEqual(status, 0, where);
    });
});

// rig lsp says it answers hover, go to definition and type definition, find
// references, document highlights, the document's and the workspace's
// symbols, completion with its resolve, signature help, inlay hints and
// rename. The extension's code has nothing of its own for them:
// vscode-languageclient turns on a feature for each capability the server
// announces in its answer to initialize, and the characters that ask for
// completion and signature help are the server's. The middleware that asks
// for inlay hints only while rig.inlayHints is on is checked with the
// setting, above. runServer's initialize says nothing of prepareRename, so
// the server announces rename as true here; to VS Code's client, which says
// it can ask prepareRename, it announces {prepareProvider: true}, as the
// rename sessions of tests/lsp/session pin.
check('rig lsp, started as the extension starts it, offers hover, definitions, references, symbols, completion, signature help, inlay hints and rename', async () => {
    const rig = realRig();
    await withAsyncScratch(async (dir) => {
        serverFolder(dir);
        reset();
        stub.compilerPath = rig;
        stub.folders = [fakeFolder(dir)];
        const { capabilities, status, log } = await runServer(dir);
        const where = `\nrig lsp's log:\n${log}`;
        const providers = [
            'hoverProvider',
            'definitionProvider',
            'typeDefinitionProvider',
            'referencesProvider',
            'documentHighlightProvider',
            'documentSymbolProvider',
            'workspaceSymbolProvider',
        ];
        for (const provider of providers) {
            assert.strictEqual(capabilities && capabilities[provider], true, `${provider} isn't true in ${JSON.stringify(capabilities)}${where}`);
        }
        assert.deepStrictEqual(capabilities.completionProvider, { triggerCharacters: ['.', '#'], resolveProvider: true }, where);
        assert.deepStrictEqual(capabilities.signatureHelpProvider, { triggerCharacters: ['(', ','], retriggerCharacters: [')'] }, where);
        assert.strictEqual(capabilities.inlayHintProvider, true, where);
        assert.strictEqual(capabilities.renameProvider, true, where);
        assert.strictEqual(status, 0, where);
    });
});

// --- The Libraries view ----------------------------------------------------
//
// The Explorer's view "Rig Libraries" lists a project's libraries from its
// rig.lock, as libraries.js reads it. These checks drive the view's tree
// data provider, as activate() made it, with the stand-in: they set the
// workspace folders, the active editor and RIG_CACHE, and compare the
// items it gives VS Code.

check('package.json shows Rig Libraries in the Explorer in a Rig workspace', () => {
    const p = readJson('package.json');
    assert.deepStrictEqual(p.contributes.views, {
        explorer: [{ id: 'rigLibraries', name: 'Rig Libraries', when: 'rig.libraries.relevant' }],
    });
    // A view with a `when` doesn't start the extension by itself: a Rig
    // workspace does.
    for (const event of ['workspaceContains:**/rig.lock', 'workspaceContains:**/*.rig']) {
        assert.ok(p.activationEvents.includes(event), `no activation event ${event}`);
    }
    // What the view says when its tree is empty: a project with no lock,
    // trusted or not, and no project at all.
    assert.deepStrictEqual(p.contributes.viewsWelcome, [
        {
            view: 'rigLibraries',
            contents: 'This project has no rig.lock.\n[Add Library](command:rig.addLibrary)',
            when: 'rig.libraries.state == noLock && isWorkspaceTrusted',
        },
        {
            view: 'rigLibraries',
            contents: 'This project has no rig.lock. Adding a library runs rig, which needs a trusted workspace.',
            when: 'rig.libraries.state == noLock && !isWorkspaceTrusted',
        },
        {
            view: 'rigLibraries',
            contents: 'Open a folder, or a file of a Rig project, to see its libraries.',
            when: 'rig.libraries.state == noProject',
        },
        {
            view: 'rigLibraries',
            contents: "This folder holds a library's files, in rig's cache or copied by rig vendor, so it's no project: its rig.lock is the library's own. Open a project that uses it to manage its libraries.",
            when: 'rig.libraries.state == library',
        },
    ]);
    assert.deepStrictEqual(registered('createTreeView'), ['rigLibraries']);
    // Its title bar has Collapse All.
    librariesView();
    assert.strictEqual(activated.treeViewOptions.rigLibraries.showCollapseAll, true);
    // The untrusted workspace's description says what the view still does.
    assert.match(p.capabilities.untrustedWorkspaces.description, /librar/);
});

// Lets the promises and timers already due run.
const settle = () => new Promise((resolve) => setImmediate(resolve));

// The view is shown in a Rig workspace only: one whose folders hold a
// rig.lock or a .rig file (but under .build, where rig writes), found when
// the extension starts or a folder is added, or once one is created; or
// one with a Rig file opened, wherever it is.
check('the view shows in a workspace with a rig.lock or a .rig file', async () => {
    loadExtension();
    const relevant = () => stub.contexts['rig.libraries.relevant'];
    await withAsyncScratch(async (dir) => {
        makeTree(dir, { plain: { 'notes.txt': '', '.build': { 'x.rig': '' } }, game: { src: { 'main.rig': '' } } });
        const folderAdded = async (folder) => {
            reset();
            stub.folders = [fakeFolder(path.join(dir, folder))];
            fire('folders', { added: stub.folders, removed: [] });
            await until('the search', () => stub.searches.length > 0);
            await settle();
            // Every folder at once, for one such file, but for those under
            // .build.
            assert.deepStrictEqual(stub.searches, [['**/{rig.lock,*.rig}', '**/.build/**', 1]]);
        };
        await folderAdded('plain');
        assert.strictEqual(relevant(), undefined, 'a folder with no Rig file');
        await folderAdded('game');
        assert.strictEqual(relevant(), true, 'a folder with a .rig file');

        reset();
        fire('fsCreate', fileUri(path.join(dir, 'plain', 'a.rig')));
        assert.strictEqual(relevant(), true, 'a .rig file created');
        reset();
        fire('watch:create:**/rig.lock', fileUri(path.join(dir, 'plain', 'rig.lock')));
        assert.strictEqual(relevant(), true, 'a rig.lock created');
        // But not one created under .build.
        reset();
        stub.folders = [fakeFolder(path.join(dir, 'plain'))];
        fire('fsCreate', fileUri(path.join(dir, 'plain', '.build', 'b.rig')));
        fire('watch:create:**/rig.lock', fileUri(path.join(dir, 'plain', '.build', 'rig.lock')));
        assert.strictEqual(relevant(), undefined, 'a file created under .build');
        reset();
        fire('open', { uri: fileUri(path.join(dir, 'plain', 'rig.lock')), languageId: 'rig-lock' });
        assert.strictEqual(relevant(), true, 'a rig.lock opened');
        reset();
        const opened = fakeDocument(path.join(dir, 'plain', 'b.rig'), '');
        fire('open', opened);
        assert.strictEqual(relevant(), true, 'a .rig file opened');
        fire('close', opened);
        reset();
        fire('open', { uri: fileUri(path.join(dir, 'plain', 'notes.txt')), languageId: 'plaintext' });
        assert.strictEqual(relevant(), undefined, 'another file opened');
        // The view reads a lock created again after a pause: that's let
        // pass here, so it doesn't land in the next check.
        await sleep(300);
    });
});

// And when the extension starts: a workspace whose folders hold a Rig file,
// or a Rig document open by then, which had no open event, such as the .rig
// file opened from outside any folder whose opening started the extension.
// Each is a second activation, on a context of its own, disposed of after
// (withActivation).
check('the view shows when the extension starts in a Rig workspace or with a Rig file open', async () => {
    const relevant = () => stub.contexts['rig.libraries.relevant'];
    // Every watcher each activation made, disposed of with it.
    const made = [];
    const start = async () => {
        const first = activated.watchers.length;
        try {
            await withActivation(() => settle());
        } finally {
            made.push(...activated.watchers.slice(first));
        }
    };
    await withAsyncScratch(async (dir) => {
        makeTree(dir, { game: { 'main.rig': '' }, project: { 'rig.lock': 'rig.lock 1\n', 'main.rig': '' } });
        reset();
        stub.folders = [fakeFolder(path.join(dir, 'game'))];
        await start();
        assert.deepStrictEqual(stub.searches, [['**/{rig.lock,*.rig}', '**/.build/**', 1]]);
        assert.strictEqual(relevant(), true, 'a folder with a .rig file');
        // No folder, and a .rig file open.
        reset();
        stub.document = fakeDocument(path.join(dir, 'project', 'main.rig'), '');
        await start();
        assert.strictEqual(relevant(), true, 'a .rig file open in no folder');
        reset();
        stub.documents = [{ uri: fileUri(path.join(dir, 'project', 'rig.lock')), languageId: 'rig-lock' }];
        await start();
        assert.strictEqual(relevant(), true, 'a rig.lock open in no folder');
        // And no Rig file anywhere: not shown.
        reset();
        stub.documents = [{ uri: fileUri(path.join(dir, 'notes.txt')), languageId: 'plaintext' }];
        await start();
        assert.strictEqual(relevant(), undefined, 'no Rig file');
        // The view's watchers among them: of every lock in the folders,
        // and of the project outside them, the .rig file's.
        const names = made.map((w) => w.name);
        assert.ok(names.includes('**/rig.lock'), names.join(', '));
        assert.ok(names.includes(`${path.join(dir, 'project')}|rig.lock`), names.join(', '));
        for (const watcher of made) assert.ok(watcher.disposed, `${watcher.name} outlives its activation`);
    });
    reset();
    librariesView().refresh();
});

// The view activate() made, its tree data provider.
function librariesView() {
    loadExtension();
    const view = activated.treeViews.rigLibraries;
    assert.ok(view, 'no view rigLibraries');
    return view;
}

// The items the view gives VS Code for `elements` (by default its top
// level), each with its label, description, context value and icon's id
// where it has them, and its children when it can be expanded.
function shownItems(view, elements = view.getChildren()) {
    return elements.map((element) => {
        const item = view.getTreeItem(element);
        const shown = {};
        for (const [key, value] of [
            ['label', item.label],
            ['description', item.description],
            ['contextValue', item.contextValue],
            ['icon', item.iconPath && item.iconPath.id],
        ]) {
            if (value !== undefined) shown[key] = value;
        }
        if (item.collapsibleState) shown.children = shownItems(view, view.getChildren(element));
        return shown;
    });
}

// The view's first item labelled `label`, at any depth (a library under
// another too), and the element it's for.
function shownItem(view, label, elements = view.getChildren()) {
    for (const element of elements) {
        const item = view.getTreeItem(element);
        if (item.label === label) return { element, item };
        if (item.collapsibleState) {
            const found = shownItem(view, label, view.getChildren(element));
            if (found) return found;
        }
    }
    return undefined;
}

// A scratch directory with a workspace folder, `folder`, made of `tree`
// (makeTree), and a cache, `cache`, of its own as RIG_CACHE: the async `fn`
// gets the two, with the stand-in reset and the folder its only one.
// RIG_CACHE is put back after, and the view refreshed for the next check.
async function withLibraries(tree, fn) {
    const saved = process.env.RIG_CACHE;
    try {
        await withAsyncScratch(async (dir) => {
            const folder = path.join(dir, 'folder');
            const cache = path.join(dir, 'cache');
            fs.mkdirSync(folder);
            fs.mkdirSync(cache);
            makeTree(folder, tree);
            process.env.RIG_CACHE = cache;
            reset();
            stub.folders = [fakeFolder(folder)];
            await fn(folder, cache);
        });
    } finally {
        if (saved === undefined) delete process.env.RIG_CACHE;
        else process.env.RIG_CACHE = saved;
        reset();
        librariesView().refresh();
    }
}

const VIA_LOCK = path.join(root, 'tests', 'projects', 'via_dependencies', 'rig.lock');
const NOT_CACHED = ' · not in the cache';

check('the view shows the lock\'s libraries, with via libraries under each that needs them', async () => {
    const view = librariesView();
    const text = fs.readFileSync(VIA_LOCK, 'utf8');
    await withLibraries({ 'rig.lock': text }, async (folder, cache) => {
        const json = libraries().parseLock(Buffer.from(text)).dependencies.find((d) => d.name === 'json');
        makeTree(cache, { [json.checksum]: { 'module.rig': '' } });
        view.refresh();
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'ok');
        // One project: its libraries at the top level.
        assert.deepStrictEqual(shownItems(view), [
            {
                label: 'json',
                description: 'v0.1.0',
                contextValue: 'rigLibrary.direct',
                icon: 'package',
                children: [
                    { label: 'bytes', description: `v1.0.0 · via json${NOT_CACHED}`, contextValue: 'rigLibrary.via', icon: 'warning' },
                    { label: 'utf8', description: `v1.2.0 · via json${NOT_CACHED}`, contextValue: 'rigLibrary.via', icon: 'warning' },
                ],
            },
            { label: 'sneaky', description: `v1.0.0${NOT_CACHED}`, contextValue: 'rigLibrary.direct', icon: 'warning' },
        ]);

        const lock = path.join(folder, 'rig.lock');
        const jsonItem = shownItem(view, 'json').item;
        assert.strictEqual(jsonItem.id, `${lock}#json`);
        assert.strictEqual(jsonItem.collapsibleState, vscodeStub.TreeItemCollapsibleState.Expanded);
        // Its tooltip: where it's from, its tag and checksum, and its line.
        assert.strictEqual(jsonItem.tooltip, `${json.url}\ntag v0.1.0, checksum ${json.checksum}\nrig.lock line 4`);
        // A via library's names the libraries that need it; one not in the
        // cache says where it was looked for, and what to do.
        const dependency = (name) => libraries().parseLock(Buffer.from(text)).dependencies.find((d) => d.name === name);
        const utf8Line = dependency('utf8');
        const utf8 = shownItem(view, 'utf8').item;
        assert.strictEqual(utf8.id, `${lock}#json/utf8`);
        assert.strictEqual(
            utf8.tooltip,
            'utf8 v1.2.0 is needed by json; rig remove takes it out once nothing needs it\n' +
                `${utf8Line.url}\ntag v1.2.0, checksum ${utf8Line.checksum}\nrig.lock line 6\n` +
                `'utf8' (v1.2.0) isn't in the cache, at ${path.join(cache, utf8Line.checksum)}: ` +
                'Fetch Libraries (the view\'s refresh button) puts it there',
        );
        const sneakyLine = dependency('sneaky');
        const sneaky = shownItem(view, 'sneaky').item;
        assert.strictEqual(
            sneaky.tooltip,
            `${sneakyLine.url}\ntag v1.0.0, checksum ${sneakyLine.checksum}\nrig.lock line 5\n` +
                `'sneaky' (v1.0.0) isn't in the cache, at ${path.join(cache, sneakyLine.checksum)}: ` +
                'Fetch Libraries (the view\'s refresh button) puts it there',
        );
        assert.ok(sneaky.iconPath.color instanceof ThemeColor, 'the warning icon has no colour');

        // The ids are each an item's own, as VS Code needs.
        const ids = [];
        const collect = (elements) => elements.forEach((element) => {
            ids.push(view.getTreeItem(element).id);
            collect(view.getChildren(element));
        });
        collect(view.getChildren());
        assert.strictEqual(new Set(ids).size, ids.length, ids.join(', '));

        // A link or a file where a tree should be is said as rig says it.
        fs.rmSync(path.join(cache, json.checksum), { recursive: true });
        fs.writeFileSync(path.join(cache, json.checksum), '');
        view.refresh();
        const file = shownItem(view, 'json').item;
        assert.strictEqual(file.description, `v0.1.0${NOT_CACHED}`);
        assert.ok(file.tooltip.includes("'json' (v0.1.0) isn't a directory in the cache, at "), file.tooltip);
        // And a tree with no module.rig, which Fetch alone wouldn't mend.
        fs.rmSync(path.join(cache, json.checksum));
        fs.mkdirSync(path.join(cache, json.checksum));
        view.refresh();
        const empty = shownItem(view, 'json').item;
        assert.strictEqual(empty.description, `v0.1.0${NOT_CACHED}`);
        assert.strictEqual(empty.iconPath.id, 'warning');
        assert.ok(
            empty.tooltip.endsWith(
                `\n'json' (v0.1.0) has no module.rig in the cache, at ${path.join(cache, json.checksum)}; delete it and run rig fetch`,
            ),
            empty.tooltip,
        );
        // And no cache at all, with rig's message.
        process.env.RIG_CACHE = 'relative';
        view.refresh();
        assert.ok(
            shownItem(view, 'json').item.tooltip.includes("'json' (v0.1.0) is in rig.lock, but RIG_CACHE must be an absolute path"),
            shownItem(view, 'json').item.tooltip,
        );
    });
});

// A library on a Gitea or Forgejo server, which the lock marks gitea, says
// so after its URL; another doesn't.
check('a library\'s tooltip says gitea when the lock marks it', async () => {
    const view = librariesView();
    await withLibraries({ 'rig.lock': `rig.lock 1\ng https://h/o/rig-g gitea v1 ${sum('a')}\nh https://h/o/rig-h v1 ${sum('b')}\n` }, async () => {
        view.refresh();
        const firstLine = (label) => shownItem(view, label).item.tooltip.split('\n')[0];
        assert.strictEqual(firstLine('g'), 'https://h/o/rig-g (gitea: a Gitea or Forgejo server)');
        assert.strictEqual(firstLine('h'), 'https://h/o/rig-h');
    });
});

// A library several others need is under each of them, with an id of its
// own under each, and names them all: `a, b` in its description, and `a and
// b`, or `a, b and c`, in its tooltip.
check('a library several need is under each, and names them', async () => {
    const view = librariesView();
    const line = (name, digit, via) => `${name} https://h/o/rig-${name} v1 ${sum(digit)}${via ? ` via ${via}` : ''}\n`;
    await withLibraries({ 'rig.lock': 'rig.lock 1\n' + line('chess', 'a') + line('json', 'b') + line('utf8', 'c', 'chess,json') }, async (folder) => {
        const lock = path.join(folder, 'rig.lock');
        view.refresh();
        for (const parent of ['chess', 'json']) {
            const children = view.getChildren(shownItem(view, parent).element);
            assert.strictEqual(children.length, 1, `${parent} has ${children.length} libraries under it`);
            const item = view.getTreeItem(children[0]);
            assert.strictEqual(item.label, 'utf8');
            assert.strictEqual(item.id, `${lock}#${parent}/utf8`);
            assert.strictEqual(item.description, `v1 · via chess, json${NOT_CACHED}`);
            assert.ok(item.tooltip.includes('utf8 v1 is needed by chess and json; '), item.tooltip);
        }
        fs.writeFileSync(lock, 'rig.lock 1\n' + line('a', 'a') + line('b', 'b') + line('c', 'c') + line('d', 'd', 'a,b,c'));
        view.refresh();
        const d = shownItem(view, 'd').item;
        assert.strictEqual(d.description, `v1 · via a, b, c${NOT_CACHED}`);
        assert.ok(d.tooltip.includes('d v1 is needed by a, b and c; '), d.tooltip);
    });
});

check('the view says why a lock is refused, and that a lock has no libraries', async () => {
    const view = librariesView();
    const bad = fs.readFileSync(path.join(root, 'tests', 'projects', 'bad_dependency', 'rig.lock'));
    await withLibraries({ 'rig.lock': bad.toString('latin1') }, async (folder) => {
        const lock = path.join(folder, 'rig.lock');
        view.refresh();
        const message = "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits";
        assert.deepStrictEqual(shownItems(view), [{ label: `rig.lock:2: ${message}`, icon: 'error' }]);
        const [element] = view.getChildren();
        const item = view.getTreeItem(element);
        assert.strictEqual(item.tooltip, `${lock}:2: ${message}`);
        // It opens the lock at the line.
        assert.strictEqual(item.command.command, 'vscode.open');
        const [uri, options] = item.command.arguments;
        assert.strictEqual(uri.fsPath, lock);
        assert.deepStrictEqual([options.selection.start.line, options.selection.start.character], [1, 0]);

        // A lock that names nothing says so, so the view never looks like
        // it has none.
        fs.writeFileSync(lock, 'rig.lock 1\n');
        view.refresh();
        assert.deepStrictEqual(shownItems(view), [{ label: 'rig.lock names no libraries', icon: 'info' }]);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'ok');
        // An empty one (touch rig.lock) is refused at line 1.
        fs.writeFileSync(lock, '');
        view.refresh();
        assert.deepStrictEqual(shownItems(view), [{ label: "rig.lock:1: expected 'rig.lock 1', the lock file's format", icon: 'error' }]);
        // The own module, by its name.
        fs.writeFileSync(lock, 'rig.lock 1\nmodule shapes\n');
        view.refresh();
        assert.deepStrictEqual(shownItems(view), [{ label: 'shapes', description: "this project's module", icon: 'home' }]);
        // A lock that can't be read is said, at no line, and opens nothing.
        const unread = view.getTreeItem({ project: view.projects[0], node: { kind: 'error', line: 0, message: `cannot read '${lock}': x` } });
        assert.strictEqual(unread.label, `cannot read '${lock}': x`);
        assert.strictEqual(unread.command, undefined);
    });
});

// A library's tree in the cache holds a lock of its own, but it's no
// project: rig get or rig remove there would change a tree every project
// shares. A file in it, as when the debugger steps into a library, shows
// the folders' projects, as a file under no lock does.
check('a library\'s tree in the cache is no project', async () => {
    const view = librariesView();
    await withLibraries({ 'rig.lock': `rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n` }, async (folder, cache) => {
        makeTree(cache, { [sum('a')]: { 'rig.lock': `rig.lock 1\nutf8 https://h/o/rig-utf8 v1 ${sum('b')}\n`, 'module.rig': '' } });
        stub.document = fakeDocument(path.join(cache, sum('a'), 'module.rig'), '');
        fire('activeEditor', { document: stub.document });
        assert.deepStrictEqual(view.getChildren().map((element) => view.getTreeItem(element).label), ['json']);
        // With no folder, VS Code opened on a file alone: no project.
        stub.folders = [];
        view.refresh();
        assert.deepStrictEqual(view.getChildren(), []);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'noProject');
        // A folder opened on the tree, or on the cache, to read a library:
        // no project, and the welcome text says why, with no Add Library.
        for (const opened of [path.join(cache, sum('a')), cache]) {
            stub.folders = [fakeFolder(opened)];
            view.refresh();
            assert.deepStrictEqual(view.getChildren(), [], opened);
            assert.strictEqual(stub.contexts['rig.libraries.state'], 'library', opened);
        }
    });
});

// A copy rig vendor made, PROJECT/modules/NAME with its .rig-vendor, holds
// the library's own lock: an active file there shows the project's.
check('a library rig vendor copied is no project', async () => {
    const view = librariesView();
    const marker = `# made by rig vendor; json https://h/o/rig-json v1 ${sum('a')}\n`;
    await withLibraries({
        'rig.lock': `rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n`,
        modules: { json: { 'rig.lock': `rig.lock 1\nutf8 https://h/o/rig-utf8 v1 ${sum('b')}\n`, '.rig-vendor': marker, 'module.rig': '' } },
    }, async (folder) => {
        stub.document = fakeDocument(path.join(folder, 'modules', 'json', 'module.rig'), '');
        fire('activeEditor', { document: stub.document });
        assert.deepStrictEqual(view.getChildren().map((element) => view.getTreeItem(element).label), ['json']);
        assert.strictEqual(view.projects[0].lock, path.join(folder, 'rig.lock'));
    });
});

// A lock too big for the view to read is said as one that can't be read,
// and the extension still starts: activate makes the view before the
// commands, and the view reads the locks at once.
check('a lock too big to read is said, and the extension starts', async () => {
    const { activate } = loadExtension();
    const saved = { view: activated.treeViews.rigLibraries, channel: activated.channels.Rig, commands: { ...stub.registered } };
    await withLibraries({ 'rig.lock': 'rig.lock 1\n' }, async (folder) => {
        const tooLong = Object.assign(new Error('Cannot create a string longer than 0x1fffffe8 characters'), { code: 'ERR_STRING_TOO_LONG' });
        const context = { subscriptions: [] };
        try {
            await withBigLocks(() => tooLong, async () => {
                activate(context);
                await settle();
                const view = activated.treeViews.rigLibraries;
                assert.notStrictEqual(view, saved.view, 'no view made');
                assert.deepStrictEqual(shownItems(view), [
                    { label: `cannot read '${path.join(folder, 'rig.lock')}': it's too big for the Libraries view to read`, icon: 'error' },
                ]);
                assert.ok(stub.registered['rig.buildFile'] !== saved.commands['rig.buildFile'], 'the commands weren\'t registered');
            });
        } finally {
            for (const subscription of context.subscriptions) subscription.dispose();
            activated.treeViews.rigLibraries = saved.view;
            activated.channels.Rig = saved.channel;
            stub.registered = saved.commands;
        }
    });
});

// Whatever goes wrong in a refresh, which runs at activation and on VS
// Code's events, the view says it in the output channel Rig, once while
// it lasts, and doesn't throw.
check('a refresh that fails says so once, and throws nothing', async () => {
    const view = librariesView();
    await withLibraries({ 'rig.lock': 'rig.lock 1\n' }, async (folder) => {
        const broken = { uri: { scheme: 'file', get fsPath() { throw new Error('no path'); } }, name: 'broken', index: 0 };
        stub.folders = [broken];
        view.refresh();
        view.refresh();
        assert.deepStrictEqual(stub.output, ["The Libraries view couldn't be refreshed: no path"]);
        // Once it works again, a new failure is said again.
        stub.folders = [fakeFolder(folder)];
        view.refresh();
        assert.deepStrictEqual(shownItems(view), [{ label: 'rig.lock names no libraries', icon: 'info' }]);
        stub.folders = [broken];
        view.refresh();
        assert.strictEqual(stub.output.length, 2);
    });
});

check('with no rig.lock the view is empty and says so', async () => {
    const view = librariesView();
    await withLibraries({ 'main.rig': 'main :: () {}\n' }, async () => {
        view.refresh();
        assert.deepStrictEqual(view.getChildren(), []);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'noLock');
        // No folder and no active file: no project at all.
        stub.folders = [];
        view.refresh();
        assert.deepStrictEqual(view.getChildren(), []);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'noProject');
    });
});

check('the view follows the active editor and the lock', async () => {
    const view = librariesView();
    const firstWatcher = activated.watchers.length;
    const line = (name, digit) => `${name} https://h/o/rig-${name} v1 ${sum(digit)}\n`;
    let changes = 0;
    view.onDidChangeTreeData(() => changes++);
    await withLibraries({
        'rig.lock': 'rig.lock 1\n' + line('json', 'a'),
        src: { 'rig.lock': 'rig.lock 1\n' + line('chess', 'b'), 'main.rig': '' },
    }, async (folder, cache) => {
        const labels = () => view.getChildren().map((element) => view.getTreeItem(element).label);
        view.refresh();
        assert.deepStrictEqual(labels(), ['json']);
        // Nothing changed, nothing to redraw.
        const before = changes;
        view.refresh();
        assert.strictEqual(changes, before);

        // The active editor's file in a nested project: that project.
        stub.document = fakeDocument(path.join(folder, 'src', 'main.rig'), '');
        fire('activeEditor', { document: stub.document });
        assert.deepStrictEqual(labels(), ['chess']);
        assert.strictEqual(changes, before + 1);

        // The window regaining focus looks at the cache again: it may have
        // been cleared, or filled, meanwhile. Losing it doesn't.
        const chess = () => view.getTreeItem(view.getChildren()[0]).description;
        assert.strictEqual(chess(), `v1${NOT_CACHED}`);
        makeTree(cache, { [sum('b')]: { 'module.rig': '' } });
        fire('windowState', { focused: false });
        assert.strictEqual(chess(), `v1${NOT_CACHED}`);
        fire('windowState', { focused: true });
        assert.strictEqual(chess(), 'v1');

        // Two folders, two projects, each a node of its own: the one with
        // no lock says so.
        stub.document = undefined;
        const other = path.join(folder, '..', 'other');
        fs.mkdirSync(other);
        stub.folders = [fakeFolder(folder), fakeFolder(other)];
        fire('folders', { added: [stub.folders[1]], removed: [] });
        assert.deepStrictEqual(shownItems(view), [
            { label: 'folder', contextValue: 'rigProject', icon: 'root-folder', children: [{ label: 'json', description: `v1${NOT_CACHED}`, contextValue: 'rigLibrary.direct', icon: 'warning' }] },
            { label: 'other', contextValue: 'rigProject', icon: 'root-folder', children: [{ label: 'no rig.lock: Add Library makes one', icon: 'info' }] },
        ]);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'ok');
        // Each is a folder's own, which **/rig.lock watches: no watcher
        // of its own. (Of those made by this check's view, not another's.)
        const ownWatchers = () =>
            activated.watchers.slice(firstWatcher).filter((w) => w.name.endsWith('|rig.lock') && !w.disposed);
        assert.deepStrictEqual(ownWatchers().map((w) => w.name), []);

        // A project outside every folder, the active file's, is named by
        // its directory, which its node shows. It's watched by a watcher of
        // its own, whose events read its lock again, and which is disposed
        // of once the project isn't shown.
        stub.folders = [fakeFolder(other)];
        stub.document = fakeDocument(path.join(folder, 'src', 'main.rig'), '');
        fire('activeEditor', { document: stub.document });
        const src = path.join(folder, 'src');
        const projectNodes = () => shownItems(view).map(({ children, ...node }) => node);
        assert.deepStrictEqual(projectNodes(), [
            { label: 'src', description: src, contextValue: 'rigProject', icon: 'root-folder' },
            { label: 'other', contextValue: 'rigProject', icon: 'root-folder' },
        ]);
        const name = `${src}|rig.lock`;
        const watchers = () => activated.watchers.filter((w) => w.name === name);
        assert.strictEqual(watchers().length, 1, 'no watcher of the project outside the folders');
        assert.strictEqual(watchers()[0].disposed, false);
        assert.ok(watchers()[0].pattern instanceof RelativePattern);
        fs.writeFileSync(path.join(src, 'rig.lock'), 'rig.lock 1\n' + line('chess', 'b') + line('png', 'c'));
        fire(`watch:change:${name}`, fileUri(path.join(src, 'rig.lock')));
        const srcLibraries = () => view.getChildren(view.getChildren()[0]).map((element) => view.getTreeItem(element).label);
        await until('the outside lock read again', () => srcLibraries().length === 2);
        assert.deepStrictEqual(srcLibraries(), ['chess', 'png']);
        // A lock made there, as one deleted and written again is, too.
        fs.writeFileSync(path.join(src, 'rig.lock'), 'rig.lock 1\n' + line('chess', 'b') + line('png', 'c') + line('zlib', 'd'));
        fire(`watch:create:${name}`, fileUri(path.join(src, 'rig.lock')));
        await until('the outside lock made again read', () => srcLibraries().length === 3);
        view.refresh();
        assert.strictEqual(watchers().length, 1, 'a second watcher of the same project');
        stub.document = undefined;
        fire('activeEditor', undefined);
        assert.strictEqual(watchers()[0].disposed, true, 'the watcher outlives its project');

        // A folder in a project above it: its node is named by the folder,
        // and says where the project is from there.
        fs.mkdirSync(path.join(folder, 'docs'));
        stub.folders = [fakeFolder(path.join(folder, 'docs')), fakeFolder(other)];
        fire('folders', { added: [stub.folders[0]], removed: [] });
        assert.deepStrictEqual(projectNodes(), [
            { label: 'docs', description: '..', contextValue: 'rigProject', icon: 'root-folder' },
            { label: 'other', contextValue: 'rigProject', icon: 'root-folder' },
        ]);
        assert.strictEqual(view.getTreeItem(view.getChildren()[0]).id, folder);
        // Its lock is outside the folders, so it has a watcher of its own
        // too, whose events read it again.
        const above = `${folder}|rig.lock`;
        assert.deepStrictEqual(ownWatchers().map((w) => w.name), [above]);
        fs.writeFileSync(path.join(folder, 'rig.lock'), 'rig.lock 1\n' + line('json', 'a') + line('png', 'c'));
        fire(`watch:change:${above}`, fileUri(path.join(folder, 'rig.lock')));
        const docsLibraries = () => view.getChildren(view.getChildren()[0]).map((element) => view.getTreeItem(element).label);
        await until('the lock above the folder read again', () => docsLibraries().length === 2);
        assert.deepStrictEqual(docsLibraries(), ['json', 'png']);

        // The locks under .build are left alone, but for a shown project's
        // own: the active file's, there.
        const built = path.join(folder, '.build', 'p');
        fs.mkdirSync(built, { recursive: true });
        fs.writeFileSync(path.join(built, 'rig.lock'), 'rig.lock 1\n' + line('json', 'a'));
        stub.folders = [fakeFolder(folder)];
        stub.document = fakeDocument(path.join(built, 'main.rig'), '');
        fire('activeEditor', { document: stub.document });
        assert.deepStrictEqual(labels(), ['json']);
        fs.writeFileSync(path.join(built, 'rig.lock'), 'rig.lock 1\n' + line('json', 'a') + line('png', 'c'));
        fire('watch:change:**/rig.lock', fileUri(path.join(built, 'rig.lock')));
        await until('the lock under .build read again', () => labels().length === 2);
        assert.deepStrictEqual(labels(), ['json', 'png']);
    });
});

// A lock made or changed on disk (rig get in a terminal, git pull) is read
// again, once its writes have stopped for a moment. A burst of changes is
// read once; a lock under .build, where rig's tests write hundreds in a
// run, isn't read at all. The extension tells rig lsp nothing of it: the
// server watches the locks itself, and checks again what they change.
check('the view reads the lock again when it changes', async () => {
    const view = librariesView();
    const saved = process.env.RIG_CACHE;
    let refreshes = 0;
    view.refresh = function () {
        refreshes++;
        return Object.getPrototypeOf(this).refresh.call(this);
    };
    try {
        await withStandIn(async (dir) => {
            process.env.RIG_CACHE = path.join(dir, 'cache');
            // rig lsp runs, Node standing in for rig.
            fire('configuration', settingsChanged('rig.compilerPath'));
            await view.server.start();
            const client = view.server.client;
            assert.ok(client && client.started, 'rig lsp isn\'t running');
            const sent = client.notifications.length;
            const lock = path.join(dir, 'rig.lock');
            view.refresh();
            const labels = () => view.getChildren().map((element) => view.getTreeItem(element).label);
            assert.deepStrictEqual(labels(), []);
            assert.strictEqual(stub.contexts['rig.libraries.state'], 'noLock');
            refreshes = 0;
            fire('watch:change:**/rig.lock', fileUri(path.join(dir, '.build', 'tests', 'rig.lock')));
            await sleep(300);
            assert.strictEqual(refreshes, 0, 'a lock under .build was read');
            // A lock made, as rig get in a terminal makes one.
            fs.writeFileSync(lock, 'rig.lock 1\n');
            fire('watch:create:**/rig.lock', fileUri(lock));
            await until('the new lock read', () => labels()[0] === 'rig.lock names no libraries');
            fs.writeFileSync(lock, `rig.lock 1\njson https://h/o/rig-json v1 ${sum('a')}\n`);
            refreshes = 0;
            for (let i = 0; i < 3; i++) fire('watch:change:**/rig.lock', fileUri(lock));
            // Not at once: after the pause, and once.
            assert.deepStrictEqual(labels(), ['rig.lock names no libraries']);
            await until('the lock read again', () => labels()[0] === 'json');
            await sleep(300);
            assert.strictEqual(refreshes, 1, 'a burst of changes was read more than once');
            // A lock deleted: the folder has none.
            fs.rmSync(lock);
            fire('watch:delete:**/rig.lock', fileUri(lock));
            await until('the lock gone', () => view.getChildren().length === 0);
            assert.strictEqual(stub.contexts['rig.libraries.state'], 'noLock');
            await view.server.start();
            assert.strictEqual(client.notifications.length, sent, 'the extension told rig lsp of a lock');
        });
    } finally {
        delete view.refresh;
        if (saved === undefined) delete process.env.RIG_CACHE;
        else process.env.RIG_CACHE = saved;
        reset();
        view.refresh();
    }
});

// A burst of changes to a lock comes over some milliseconds in VS Code
// (a git checkout, a save through a temporary file): the view waits until
// they've stopped for 200 ms, and reads the lock once.
check('the view reads a lock once its changes have stopped for 200 ms', async () => {
    const view = librariesView();
    let refreshes = 0;
    view.refresh = function () {
        refreshes++;
        return Object.getPrototypeOf(this).refresh.call(this);
    };
    try {
        await withLibraries({ 'rig.lock': 'rig.lock 1\n' }, async (folder) => {
            const lock = fileUri(path.join(folder, 'rig.lock'));
            refreshes = 0;
            fire('watch:change:**/rig.lock', lock);
            await sleep(100);
            assert.strictEqual(refreshes, 0, 'read before 200 ms had passed');
            fire('watch:change:**/rig.lock', lock);
            // 250 ms after the first change, 150 ms after the second.
            await sleep(150);
            assert.strictEqual(refreshes, 0, 'read 200 ms after the first change, though another came since');
            await until('the lock read', () => refreshes === 1);
            await sleep(300);
            assert.strictEqual(refreshes, 1, 'read more than once');
        });
    } finally {
        delete view.refresh;
    }
});

// The view only reads: it lists the libraries where rig can't run.
check('the view lists libraries in an untrusted workspace', async () => {
    const view = librariesView();
    await withLibraries({ 'rig.lock': fs.readFileSync(VIA_LOCK, 'utf8') }, async (folder) => {
        stub.trusted = false;
        view.refresh();
        assert.deepStrictEqual(shownItems(view).map((item) => [item.label, (item.children || []).map((c) => c.label)]), [
            ['json', ['bytes', 'utf8']],
            ['sneaky', []],
        ]);
        // Trusting the workspace reads the lock again.
        fs.writeFileSync(path.join(folder, 'rig.lock'), `rig.lock 1\npng https://h/o/rig-png v1 ${sum('a')}\n`);
        delete stub.contexts['rig.libraries.state'];
        stub.trusted = true;
        fire('trust');
        assert.deepStrictEqual(view.getChildren().map((element) => view.getTreeItem(element).label), ['png']);
        assert.strictEqual(stub.contexts['rig.libraries.state'], 'ok');
    });
});

// --- The Libraries view's actions, with a stand-in rig ---------------------
//
// Add, Remove and Fetch run rig get, rig remove and rig fetch in the
// project's directory. These checks use Node as "the compiler"
// (withStandIn), so that the extension runs `node get ...`, `node remove ...`
// and `node fetch`, which Node runs as the scripts get.js, remove.js and
// fetch.js of the directory (ACTION_STAND_IN, each a copy of it). Each adds
// its directory and its command line, its own command first, to
// actions.log there, a line of JSON, and then answers as rig would, its
// lines ending in \r\n as rig's do on Windows:
//
// - for a target holding `nothere`, rig's error that it can't read the
//   archive, status 1;
// - for one holding `usage`, rig's usage, status 2;
// - for one holding `slow`, a line, `starting`, and the start of another,
//   `partial`, with no line break, which the extension writes once rig's
//   output ends; then nothing for 5 s, and then it adds the same line to
//   actions-answered.log, so a check can tell that a rig it ended never
//   got that far;
// - for one holding `killed`, it sends itself SIGTERM, which ends it on
//   Linux as a signal would end rig (the checks use it there only);
// - for one holding `split`, an error line ending in '…', a character of
//   three bytes in UTF-8, written in two parts 100 ms apart, split after
//   its first byte, so that the extension reads it in two; status 1;
// - otherwise, `added json v0.1.0` from get, `removed NAME v0.1.0` from
//   remove, and from fetch the text of fetched.txt when there's one, else
//   nothing, status 0.

const ACTION_STAND_IN = `
const fs = require('fs');
const path = require('path');
const args = [path.basename(__filename, '.js'), ...process.argv.slice(2)];
fs.appendFileSync('actions.log', JSON.stringify({ cwd: process.cwd(), args }) + '\\n');
const say = (stream, line) => stream.write(line + '\\r\\n');
const target = args[1] || '';
if (target.includes('nothere')) {
    say(process.stderr, "rig: error: 'nothere' (v1): cannot read 'X': no such file");
    process.exitCode = 1;
} else if (target.includes('usage')) {
    say(process.stderr, 'usage: rig get URL@TAG [as NAME]');
    say(process.stderr, '       rig remove NAME');
    process.exitCode = 2;
} else if (target.includes('slow')) {
    process.stdout.write('starting\\r\\npartial');
    setTimeout(() => fs.appendFileSync('actions-answered.log', JSON.stringify({ cwd: process.cwd(), args }) + '\\n'), 5000);
} else if (target.includes('killed')) {
    process.kill(process.pid, 'SIGTERM');
} else if (target.includes('split')) {
    const text = Buffer.from('rig: error: split\\u2026\\r\\n');
    const cut = text.indexOf(0xe2) + 1;
    process.stderr.write(text.subarray(0, cut));
    setTimeout(() => process.stderr.write(text.subarray(cut)), 100);
    process.exitCode = 1;
} else if (args[0] === 'get') {
    say(process.stdout, 'added json v0.1.0');
} else if (args[0] === 'remove') {
    say(process.stdout, 'removed ' + target + ' v0.1.0');
} else if (fs.existsSync('fetched.txt')) {
    process.stdout.write(fs.readFileSync('fetched.txt', 'utf8'));
}
`;

// Puts the stand-in rig's get.js, remove.js and fetch.js in `dir`.
function writeActionStandIns(dir) {
    for (const command of ['get', 'remove', 'fetch']) fs.writeFileSync(path.join(dir, `${command}.js`), ACTION_STAND_IN);
}

// The command lines the stand-in rig ran in `dir`, in order, each the
// list of its words, its command first, as `log` there has them:
// actions.log, or actions-answered.log for the slow ones that answered.
// Each ran in `dir` itself, which its directory says too.
function actions(dir, log = 'actions.log') {
    const file = path.join(dir, log);
    if (!fs.existsSync(file)) return [];
    return fs
        .readFileSync(file, 'utf8')
        .split('\n')
        .filter((line) => line)
        .map((line) => {
            const { cwd, args } = JSON.parse(line);
            assert.strictEqual(fs.realpathSync(cwd), fs.realpathSync(dir), `${args.join(' ')} ran in ${cwd}`);
            return args;
        });
}

// withStandIn for the actions: the folder has the stand-in rig's scripts,
// and a cache of its own as RIG_CACHE, the view showing the folder's
// project. `fn` gets the folder and the view. RIG_CACHE is put back after,
// and the view refreshed for the next check.
async function withActions(fn) {
    const view = librariesView();
    const saved = process.env.RIG_CACHE;
    try {
        await withStandIn(async (dir) => {
            process.env.RIG_CACHE = path.join(dir, 'cache');
            writeActionStandIns(dir);
            view.refresh();
            await fn(dir, view);
        });
    } finally {
        if (saved === undefined) delete process.env.RIG_CACHE;
        else process.env.RIG_CACHE = saved;
        reset();
        view.refresh();
    }
}

const addLibrary = (element) => stub.registered['rig.addLibrary'](element);
const removeLibrary = (element) => stub.registered['rig.removeLibrary'](element);
const fetchLibraries = (element) => stub.registered['rig.fetchLibraries'](element);

// Waits for every rig started so far, the stand-in actions, to have
// ended, so the folder can go.
const rigsEnded = () => until('every rig ended', () => stub.rigs.every((rig) => rig.ended));

check('Add runs rig get TARGET [as NAME] in the project\'s directory', async () => {
    await withActions(async (dir) => {
        stub.inputs = ['file://../a/rig-json@v0.1.0', ''];
        await addLibrary();
        assert.deepStrictEqual(actions(dir), [['get', 'file://../a/rig-json@v0.1.0']]);
        assert.deepStrictEqual(stub.output, [
            `> ${process.execPath} get file://../a/rig-json@v0.1.0 (in ${dir})`,
            'added json v0.1.0',
        ]);
        assert.strictEqual(stub.status, 'Rig: added json v0.1.0');
        assert.strictEqual(stub.statusTimeout, 5000, 'the status bar message stays for 5 s');
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(stub.progress.map((p) => p.options), [
            { location: vscodeStub.ProgressLocation.Notification, title: 'Rig: rig get file://../a/rig-json@v0.1.0', cancellable: true },
        ]);
        await rigsEnded();

        // A name: `as` and the name, two words, as rig takes them. The
        // text typed is taken without blanks around it.
        stub.documents = [];
        stub.inputs = [' file://../a/rig-json@v0.1.0 ', ' j '];
        await addLibrary();
        assert.deepStrictEqual(actions(dir)[1], ['get', 'file://../a/rig-json@v0.1.0', 'as', 'j']);

        // Escape, at either box: nothing runs.
        stub.inputs = [undefined];
        await addLibrary();
        stub.inputs = ['file://x@v1', undefined];
        await addLibrary();
        assert.strictEqual(actions(dir).length, 2);
        await rigsEnded();
    });
});

check('Add\'s input boxes check the target and the name', async () => {
    await withActions(async (dir) => {
        stub.inputs = ['file://x@v1', undefined];
        await addLibrary();
        const [target, name] = stub.inputBoxes;
        assert.strictEqual(target.placeHolder, 'https://github.com/WoozChucky/rig-json@v0.1.0');
        const noTag = (text) => `'${text}' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`;
        assert.strictEqual(target.validateInput('file://vendor/rig-json'), noTag('file://vendor/rig-json'));
        assert.strictEqual(target.validateInput('file://x@'), noTag('file://x@'));
        assert.strictEqual(target.validateInput('ftp://x@v1'), "'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs");
        assert.strictEqual(target.validateInput('file://my dir/rig-x@v1'), undefined);
        assert.strictEqual(target.validateInput(' https://github.com/o/rig-x@release/1.0 '), undefined);
        assert.strictEqual(name.validateInput(''), undefined);
        assert.strictEqual(name.validateInput('json'), undefined);
        assert.strictEqual(name.validateInput('x-y'), "'x-y' isn't a module's name");
        assert.strictEqual(name.validateInput('program'), "'program' isn't a module's name: it names the program's own scope");
        assert.strictEqual(name.validateInput('Preload'), "'Preload' is always rig's; choose another name");
        assert.deepStrictEqual(actions(dir), []);
    });
});

// Two workspace folders, `one` and `two`, each with the stand-in rig's
// scripts, as the workspace's folders. `fn` gets their directories.
async function withTwoFolders(dir, fn) {
    const one = path.join(dir, 'one');
    const two = path.join(dir, 'two');
    for (const folder of [one, two]) {
        fs.mkdirSync(folder);
        writeActionStandIns(folder);
    }
    stub.folders = [fakeFolder(one), fakeFolder(two)];
    await fn(one, two);
}

check('Add from a project node runs in that project; from the title with two projects it asks which', async () => {
    await withActions(async (dir, view) => {
        await withTwoFolders(dir, async (one, two) => {
            view.refresh();
            stub.inputs = ['file://x@v1', ''];
            await addLibrary(view.getChildren()[1]);
            assert.deepStrictEqual(stub.pickLists, []);
            assert.deepStrictEqual([actions(one), actions(two)], [[], [['get', 'file://x@v1']]]);

            // From the title or the Command Palette: which project, first.
            stub.picks = ['one'];
            stub.inputs = ['file://y@v1', ''];
            await addLibrary();
            assert.deepStrictEqual(stub.pickLists.map((items) => items.map((item) => item.label)), [['one', 'two']]);
            assert.deepStrictEqual(actions(one), [['get', 'file://y@v1']]);
            // Escape there asks nothing more.
            stub.inputBoxes = [];
            stub.picks = [undefined];
            await addLibrary();
            assert.deepStrictEqual(stub.inputBoxes, []);
            assert.strictEqual(actions(one).length + actions(two).length, 2);
            await rigsEnded();
        });
    });
});

const ACTIONS_LOCK =
    'rig.lock 1\n' +
    `json https://h/o/rig-json v0.1.0 ${sum('a')}\n` +
    `sneaky https://h/o/rig-sneaky v1.0.0 ${sum('b')}\n` +
    `utf8 https://h/o/rig-utf8 v1.2.0 ${sum('c')} via json\n`;

check('Remove asks first, and runs rig remove NAME', async () => {
    await withActions(async (dir, view) => {
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        view.refresh();
        const json = shownItem(view, 'json').element;
        stub.answers = [undefined];
        await removeLibrary(json);
        assert.deepStrictEqual(stub.warnings, [
            [
                'Remove json v0.1.0 from rig.lock?',
                { modal: true, detail: 'rig remove json takes it out, with the libraries only it needed. The cache keeps their files.' },
                'Remove',
            ],
        ]);
        assert.deepStrictEqual(actions(dir), []);
        stub.answers = ['Remove'];
        await removeLibrary(json);
        assert.deepStrictEqual(actions(dir), [['remove', 'json']]);
        assert.strictEqual(stub.status, 'Rig: removed json v0.1.0');
        assert.deepStrictEqual(stub.progress.map((p) => p.options.title), ['Rig: rig remove json']);

        // From the Command Palette: a list of the libraries rig get added,
        // with no project's directory, as there's one.
        stub.picks = ['sneaky'];
        stub.answers = ['Remove'];
        await removeLibrary();
        assert.deepStrictEqual(
            stub.pickLists.map((items) => items.map((item) => [item.label, item.description, item.detail])),
            [[['json', 'v0.1.0', undefined], ['sneaky', 'v1.0.0', undefined]]],
        );
        assert.deepStrictEqual(actions(dir)[1], ['remove', 'sneaky']);

        // A library brought in via another isn't removed by itself: no
        // menu offers it, and the command says why.
        stub.warnings = [];
        await removeLibrary(shownItem(view, 'utf8').element);
        assert.deepStrictEqual(stub.errors, ['Rig: utf8 v1.2.0 is needed by json; rig remove takes it out once nothing needs it.']);
        assert.deepStrictEqual(stub.warnings, []);
        assert.strictEqual(actions(dir).length, 2);
        await rigsEnded();
    });
});

check('Remove from the Command Palette with two projects lists both\'s libraries, with their directories', async () => {
    await withActions(async (dir, view) => {
        await withTwoFolders(dir, async (one, two) => {
            fs.writeFileSync(path.join(one, 'rig.lock'), ACTIONS_LOCK);
            fs.writeFileSync(path.join(two, 'rig.lock'), `rig.lock 1\npng https://h/o/rig-png v1.0.0 ${sum('d')}\n`);
            stub.picks = ['png'];
            stub.answers = ['Remove'];
            await removeLibrary();
            assert.deepStrictEqual(
                stub.pickLists.map((items) => items.map((item) => [item.label, item.description, item.detail])),
                [[['json', 'v0.1.0', one], ['sneaky', 'v1.0.0', one], ['png', 'v1.0.0', two]]],
            );
            assert.deepStrictEqual([actions(one), actions(two)], [[], [['remove', 'png']]]);

            // From a library under the second project's node: in that
            // project, with nothing asked.
            stub.answers = ['Remove'];
            await removeLibrary(shownItem(view, 'png').element);
            assert.strictEqual(stub.pickLists.length, 1);
            assert.deepStrictEqual([actions(one), actions(two)], [[], [['remove', 'png'], ['remove', 'png']]]);

            // No lock names a library rig get added: nothing to pick.
            for (const folder of [one, two]) fs.writeFileSync(path.join(folder, 'rig.lock'), 'rig.lock 1\n');
            stub.pickLists = [];
            await removeLibrary();
            assert.deepStrictEqual(stub.errors, ['Rig: no rig.lock shown names a library rig get added.']);
            assert.deepStrictEqual(stub.pickLists, []);
            assert.strictEqual(actions(one).length + actions(two).length, 2);
            await rigsEnded();
        });
    });
});

check('Fetch runs rig fetch, and says when there was nothing to fetch', async () => {
    await withActions(async (dir, view) => {
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        view.refresh();
        await fetchLibraries();
        assert.deepStrictEqual(actions(dir), [['fetch']]);
        assert.strictEqual(stub.status, 'Rig: every library is in the cache');
        assert.strictEqual(stub.statusTimeout, 5000);
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(stub.progress.map((p) => p.options.title), ['Rig: rig fetch']);

        // What it fetched: its first line, and every line in the output
        // channel, the last one too, though no line break ends it. The
        // view looks in the cache again after it: given the project's
        // node, Fetch reads nothing before rig runs, so the tree put in
        // the cache meanwhile is seen only then.
        const json = () => shownItem(view, 'json').item.description;
        makeTree(dir, { cache: { [sum('a')]: { 'module.rig': '' } } });
        assert.strictEqual(json(), `v0.1.0${NOT_CACHED}`);
        fs.writeFileSync(path.join(dir, 'fetched.txt'), 'fetched json v0.1.0\r\nfetched sneaky v1.0.0');
        stub.output = [];
        await fetchLibraries({ project: view.projects[0] });
        assert.strictEqual(stub.status, 'Rig: fetched json v0.1.0');
        assert.strictEqual(stub.statusTimeout, 5000);
        assert.deepStrictEqual(stub.output.slice(1), ['fetched json v0.1.0', 'fetched sneaky v1.0.0']);
        assert.strictEqual(json(), 'v0.1.0');
        await rigsEnded();
    });
});

check('Fetch runs in a project node\'s project, or in the one with a rig.lock, or asks which', async () => {
    await withActions(async (dir, view) => {
        await withTwoFolders(dir, async (one, two) => {
            // Neither has a lock: nothing to fetch, which is said, with
            // nothing asked and no rig run.
            await fetchLibraries();
            assert.deepStrictEqual(stub.errors, ["Rig: no project shown has a rig.lock, so there's nothing to fetch; Add Library makes one."]);
            assert.deepStrictEqual([stub.pickLists, stub.rigs], [[], []]);

            // Only two has a lock: one has nothing to fetch, so two is
            // the project, and nothing is asked.
            fs.writeFileSync(path.join(two, 'rig.lock'), ACTIONS_LOCK);
            await fetchLibraries();
            assert.deepStrictEqual(stub.pickLists, []);
            assert.deepStrictEqual([actions(one), actions(two)], [[], [['fetch']]]);

            // Both have one: which, first.
            fs.writeFileSync(path.join(one, 'rig.lock'), ACTIONS_LOCK);
            stub.picks = ['one'];
            await fetchLibraries();
            assert.deepStrictEqual(stub.pickLists.map((items) => items.map((item) => [item.label, item.description])), [
                [['one', one], ['two', two]],
            ]);
            assert.deepStrictEqual(actions(one), [['fetch']]);

            // From a project's node: its project, with nothing asked.
            await fetchLibraries(view.getChildren()[1]);
            assert.strictEqual(stub.pickLists.length, 1);
            assert.deepStrictEqual(actions(two), [['fetch'], ['fetch']]);
            await rigsEnded();
        });
    });
});

// An action finds rig as for a file of its project's workspace folder: that
// folder's bin/rig before another folder's, and ${workspaceFolder} in
// rig.compilerPath is that folder. Here each folder has a bin/rig, which
// starts Node in its place: the stand-in.
check('an action runs the rig of its project\'s workspace folder', async () => {
    await withActions(async (dir, view) => {
        await withTwoFolders(dir, async (one, two) => {
            const rigs = [one, two].map((folder) => path.join(folder, 'bin', process.platform === 'win32' ? 'rig.exe' : 'rig'));
            for (const rig of rigs) {
                fs.mkdirSync(path.dirname(rig));
                fs.writeFileSync(rig, '', { mode: 0o755 });
            }
            const child_process = require('child_process');
            const spawn = child_process.spawn;
            const started = [];
            child_process.spawn = (program, ...rest) => {
                started.push(program);
                return spawn.call(child_process, rigs.includes(program) ? process.execPath : program, ...rest);
            };
            try {
                view.refresh();
                for (const setting of ['', '${workspaceFolder}/bin/rig']) {
                    stub.compilerPath = setting;
                    await fetchLibraries(view.getChildren()[1]);
                }
            } finally {
                child_process.spawn = spawn;
            }
            assert.deepStrictEqual(stub.errors, []);
            assert.deepStrictEqual(started, [rigs[1], rigs[1]]);
            assert.deepStrictEqual([actions(one), actions(two)], [[], [['fetch'], ['fetch']]]);
            await rigsEnded();
        });
    });
});

// A file of a nested project, whose src has a lock of its own, as
// tests/build/workspace_project has: the view shows that project, and the
// actions run there, not in the workspace folder. rig lsp is told of that
// project's rig.lock.
check('the actions run in a nested project\'s directory', async () => {
    await withActions(async (dir, view) => {
        const src = path.join(dir, 'src');
        fs.mkdirSync(src);
        writeActionStandIns(src);
        fs.writeFileSync(path.join(src, 'rig.lock'), ACTIONS_LOCK);
        stub.document = fakeDocument(path.join(src, 'a.rig'), 'main :: () {}\n');
        // rig lsp runs, Node standing in for rig.
        fire('configuration', settingsChanged('rig.compilerPath'));
        await view.server.start();
        stub.inputs = ['file://x@v1', ''];
        await addLibrary();
        await fetchLibraries();
        await view.server.start();
        assert.deepStrictEqual(stub.pickLists, []);
        assert.deepStrictEqual([actions(dir), actions(src)], [[], [['get', 'file://x@v1'], ['fetch']]]);
        assert.deepStrictEqual(view.server.client.notifications.slice(-1), [lockChangedNotification(path.join(src, 'rig.lock'))]);
        await rigsEnded();
    });
});

check('with no project, Add and Fetch say what to open', async () => {
    await withActions(async (dir, view) => {
        stub.folders = [];
        view.refresh();
        await addLibrary();
        await fetchLibraries();
        const none = 'Rig: open a folder, or a file of a Rig project, to manage its libraries.';
        assert.deepStrictEqual(stub.errors, [none, none]);
        assert.deepStrictEqual([stub.inputBoxes, stub.rigs], [[], []]);
    });
});

check('a failing action shows rig\'s error, and Show Output', async () => {
    await withActions(async (dir, view) => {
        // After it too, the view is read again. From the project's node,
        // Add reads nothing before rig runs, so the lock written meanwhile
        // is seen only after.
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        // rig lsp runs, Node standing in for rig, and is told of the lock
        // after a failed action too: a rig fetch may have fetched some.
        fire('configuration', settingsChanged('rig.compilerPath'));
        await view.server.start();
        stub.inputs = ['file://../nothere@v1', ''];
        stub.answers = ['Show Output'];
        await addLibrary({ project: view.projects[0] });
        await view.server.start();
        assert.deepStrictEqual(view.server.client.notifications.slice(-1), [lockChangedNotification(path.join(dir, 'rig.lock'))]);
        assert.deepStrictEqual(stub.errors, ["Rig: 'nothere' (v1): cannot read 'X': no such file"]);
        assert.deepStrictEqual(stub.errorButtons, [['Show Output']]);
        await settle();
        assert.strictEqual(stub.outputShown, true);
        assert.deepStrictEqual(stub.output.slice(1), [
            "rig: error: 'nothere' (v1): cannot read 'X': no such file",
            'rig exited with status 1',
        ]);
        assert.strictEqual(stub.status, undefined);
        assert.deepStrictEqual(view.getChildren().map((element) => view.getTreeItem(element).label), ['json', 'sneaky']);
        await rigsEnded();

        // No error line: rig's usage, say.
        stub.errors = [];
        stub.inputs = ['file://usage@v1', ''];
        await addLibrary();
        assert.deepStrictEqual(stub.errors, ['Rig: rig get failed (status 2); see the output channel Rig.']);

        // A character rig's output has split across two reads is whole.
        stub.errors = [];
        stub.inputs = ['file://split@v1', ''];
        await addLibrary();
        assert.deepStrictEqual(stub.errors, ['Rig: split…']);
        assert.ok(stub.output.includes('rig: error: split…'), stub.output.join('\n'));

        // No rig: the button to the setting, and nothing runs.
        stub.errors = [];
        stub.compilerPath = path.join(dir, 'no-such-rig');
        await fetchLibraries();
        assert.strictEqual(stub.errors.length, 1, stub.errors.join('\n'));
        assert.match(stub.errors[0], /^Rig: .*rig\.compilerPath/);
        assert.deepStrictEqual(stub.errorButtons[stub.errorButtons.length - 1], ['Open Settings']);
        assert.strictEqual(actions(dir).length, 3);

        // A rig Node can't start: said as the other commands say it.
        await withUnstartable(dir, async (program) => {
            stub.errors = [];
            stub.compilerPath = program;
            await fetchLibraries();
            assert.strictEqual(stub.errors.length, 1, stub.errors.join('\n'));
            assert.ok(stub.errors[0].startsWith(`Rig: couldn't run ${program}`), stub.errors[0]);
        });

        // A rig a signal ended, with no error line: said so. Only Linux
        // ends a process with a signal.
        if (process.platform !== 'win32') {
            stub.errors = [];
            stub.compilerPath = process.execPath;
            stub.inputs = ['file://killed@v1', ''];
            await addLibrary();
            assert.strictEqual(stub.output[stub.output.length - 1], 'rig was killed by SIGTERM');
            assert.deepStrictEqual(stub.errors, ['Rig: rig get failed (killed by SIGTERM); see the output channel Rig.']);
        }
        await rigsEnded();
    });
});

check('cancelling an action ends rig', async () => {
    await withActions(async (dir, view) => {
        // rig lsp runs, and is told of the lock after a cancelled action
        // too: rig may have written it before it was ended.
        fire('configuration', settingsChanged('rig.compilerPath'));
        await view.server.start();
        stub.inputs = ['file://../slow@v1', ''];
        const adding = addLibrary();
        await until('rig started', () => actions(dir).length === 1);
        // Meanwhile, the lock changed: the view reads it again after.
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        stub.progress[0].cancel();
        await adding;
        await view.server.start();
        assert.deepStrictEqual(view.server.client.notifications.slice(-1), [lockChangedNotification(path.join(dir, 'rig.lock'))]);
        assert.ok(stub.rigs[0].ended, 'the action ended before rig did');
        assert.deepStrictEqual(actions(dir, 'actions-answered.log'), []);
        assert.strictEqual(stub.output[stub.output.length - 1], 'rig get was stopped');
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(view.getChildren().map((element) => view.getTreeItem(element).label), ['json', 'sneaky']);
        await rigsEnded();
    });
});

// rig get and rig remove change the lock, and rig fetch the cache, which
// rig lsp can't see: after each action, the extension tells it the
// project's rig.lock changed, as its file watcher would, and the server
// checks again every program under the lock's directory. It's told
// nothing else: the open files aren't otherwise checked again.
check('a Libraries action tells rig lsp the project\'s rig.lock changed', async () => {
    await withActions(async (dir, view) => {
        const lock = path.join(dir, 'rig.lock');
        fs.writeFileSync(lock, ACTIONS_LOCK);
        view.refresh();
        // rig lsp runs, Node standing in for rig.
        fire('configuration', settingsChanged('rig.compilerPath'));
        await view.server.start();
        const client = view.server.client;
        assert.ok(client && client.started, 'rig lsp isn\'t running');
        const sent = client.notifications.length;
        await fetchLibraries();
        await view.server.start();
        assert.deepStrictEqual(actions(dir), [['fetch']]);
        assert.deepStrictEqual(client.notifications.slice(sent), [lockChangedNotification(lock)]);
        await rigsEnded();
    });
});

// What the extension sends rig lsp when the rig.lock at `lock` changed, as
// its file watcher would: workspace/didChangeWatchedFiles, the lock
// changed (type 2).
function lockChangedNotification(lock) {
    return { method: 'workspace/didChangeWatchedFiles', params: { changes: [{ uri: vscodeStub.Uri.file(lock).toString(), type: 2 }] } };
}

check('one action at a time', async () => {
    await withActions(async (dir) => {
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        stub.inputs = ['file://../slow@v1', ''];
        const adding = addLibrary();
        await until('rig started', () => actions(dir).length === 1);
        await fetchLibraries();
        await addLibrary();
        assert.deepStrictEqual(stub.warnings, [['Rig: rig get is still running.'], ['Rig: rig get is still running.']]);
        assert.strictEqual(stub.inputBoxes.length, 2, 'the second Add asked for a library');
        assert.strictEqual(actions(dir).length, 1);
        stub.progress[0].cancel();
        await adding;
        // Once it's ended, another runs.
        await fetchLibraries();
        assert.deepStrictEqual(actions(dir).map((args) => args[0]), ['get', 'fetch']);
        await rigsEnded();

        // An Add whose input box was open when another action started,
        // and is answered while that one's rig runs: it was let through
        // before, so it's refused as it would start its rig.
        let answer;
        const answered = new Promise((resolve) => (answer = resolve));
        const showInputBox = vscodeStub.window.showInputBox;
        let held = false;
        vscodeStub.window.showInputBox = () => {
            vscodeStub.window.showInputBox = showInputBox;
            held = true;
            return answered;
        };
        stub.warnings = [];
        let waiting;
        try {
            waiting = addLibrary();
            await until('the input box held', () => held);
        } finally {
            vscodeStub.window.showInputBox = showInputBox;
        }
        stub.inputs = ['file://../slow@v1', '', ''];
        const slow = addLibrary();
        await until('rig started', () => actions(dir).length === 3);
        answer('file://x@v1');
        await waiting;
        assert.deepStrictEqual(stub.warnings, [['Rig: rig get is still running.']]);
        assert.strictEqual(actions(dir).length, 3);
        stub.progress[stub.progress.length - 1].cancel();
        await slow;
        await rigsEnded();
    });
});

// Disposing of the view, with the extension, ends an action's rig, and the
// action then says and starts nothing: no error, no refresh, no word to
// rig lsp, which has stopped, and none of what rig printed last goes to
// the output channel, which is disposed of first, and so would throw. An
// action asked for before, whose input box is answered after, starts no
// rig either. A second activation, on a context of its own, runs a slow
// Add, and is disposed of while its rig runs, and another Add's input box
// is open.
check('disposing of the view ends an action\'s rig, and nothing follows', async () => {
    const { activate } = loadExtension();
    const firstView = activated.treeViews.rigLibraries;
    const channel = activated.channels.Rig;
    const commands = { ...stub.registered };
    await withActions(async (dir) => {
        const context = { subscriptions: [] };
        const showInputBox = vscodeStub.window.showInputBox;
        const first = activated.watchers.length;
        try {
            activate(context);
            // Its rig lsp runs, as it does in a Rig workspace.
            await loadExtension().forTests.server().start();
            // An Add whose first input box is held open.
            let answer;
            const answered = new Promise((resolve) => (answer = resolve));
            let held = false;
            vscodeStub.window.showInputBox = () => {
                vscodeStub.window.showInputBox = showInputBox;
                held = true;
                return answered;
            };
            const waiting = addLibrary();
            await until('the input box held', () => held);
            stub.inputs = ['file://../slow@v1', ''];
            const adding = addLibrary();
            await until('rig started', () => actions(dir).length === 1);
            // rig's first line is in; the start of its next one, which has
            // no line break, is written only once its output ends.
            await until('rig\'s first line', () => stub.output.includes('starting'));
            for (const subscription of context.subscriptions) subscription.dispose();
            for (const watcher of activated.watchers.slice(first)) assert.ok(watcher.disposed, `${watcher.name} outlives the view`);
            delete stub.contexts['rig.libraries.state'];
            await adding;
            stub.inputs = [''];
            answer('file://x@v1');
            await waiting;
            await sleep(500);
            assert.deepStrictEqual(actions(dir, 'actions-answered.log'), []);
            assert.strictEqual(stub.rigs.length, 1, 'a rig started after the action');
            assert.ok(stub.rigs[0].ended, 'the action ended before rig did');
            assert.ok(!stub.output.includes('partial'), 'rig\'s last line was written after the view was disposed of');
            assert.deepStrictEqual(stub.errors, []);
            assert.strictEqual(stub.contexts['rig.libraries.state'], undefined, 'the view was refreshed');
            // This activation's rig lsp, stopped with it, heard nothing.
            assert.strictEqual(stub.clients.length, 1);
            assert.ok(stub.clients[0].stopped, 'rig lsp outlives the extension');
            assert.deepStrictEqual(stub.clients[0].notifications, []);
        } finally {
            vscodeStub.window.showInputBox = showInputBox;
            // The first activation's view, channel and commands are the
            // ones the other checks read and run.
            activated.treeViews.rigLibraries = firstView;
            activated.channels.Rig = channel;
            stub.registered = commands;
        }
    });
});

check('the library commands refuse in an untrusted workspace', async () => {
    await withActions(async (dir, view) => {
        fs.writeFileSync(path.join(dir, 'rig.lock'), ACTIONS_LOCK);
        view.refresh();
        stub.trusted = false;
        const json = shownItem(view, 'json').element;
        stub.answers = ['Manage Workspace Trust', 'Manage Workspace Trust', undefined];
        await addLibrary();
        await removeLibrary(json);
        await fetchLibraries();
        const refusal = 'Rig: managing libraries runs rig, which needs a trusted workspace. The Libraries view still lists them.';
        assert.deepStrictEqual(stub.errors, [refusal, refusal, refusal]);
        assert.deepStrictEqual(stub.errorButtons, [['Manage Workspace Trust'], ['Manage Workspace Trust'], ['Manage Workspace Trust']]);
        await settle();
        assert.deepStrictEqual(stub.commands, [['workbench.trust.manage'], ['workbench.trust.manage']]);
        assert.deepStrictEqual([stub.inputBoxes, stub.warnings, stub.pickLists, stub.rigs], [[], [], [], []]);
        assert.deepStrictEqual(actions(dir), []);
    });
});

// --- The Libraries view's actions, with the real rig -----------------------
//
// The stand-in can't tell whether rig takes what the actions give it. This
// runs the rig this repository built (realRig) against libraries in
// archives this file writes, behind file:// URLs: no network, and a cache
// of its own.

// A .tar.gz of `entries`, each [PATH, TEXT], or [PATH, null] for a
// directory, written as POSIX ustar, which rig reads (spec 10.9, The
// archive): a 512-byte header for each, its fields octal numbers, its
// checksum the sum of its bytes with that field's spaces, then the file's
// bytes padded to 512, and two blocks of zeros at the end.
function tarGz(entries) {
    const zlib = require('zlib');
    const blocks = [];
    for (const [name, text] of entries) {
        const body = Buffer.from(text === null ? '' : text);
        const header = Buffer.alloc(512);
        const put = (offset, value) => header.write(value, offset, 'latin1');
        const octal = (n, width) => `${n.toString(8).padStart(width - 1, '0')}\0`;
        put(0, name);
        put(100, octal(text === null ? 0o755 : 0o644, 8));
        put(108, octal(0, 8));
        put(116, octal(0, 8));
        put(124, octal(body.length, 12));
        put(136, octal(0, 12));
        put(148, ' '.repeat(8));
        put(156, text === null ? '5' : '0');
        put(257, 'ustar\0');
        put(263, '00');
        put(148, `${header.reduce((total, byte) => total + byte, 0).toString(8).padStart(6, '0')}\0 `);
        blocks.push(header, body, Buffer.alloc((512 - (body.length % 512)) % 512));
    }
    blocks.push(Buffer.alloc(1024));
    return zlib.gzipSync(Buffer.concat(blocks));
}

// The checksum of a library whose tree is `files`, { PATH: TEXT }, by spec
// 10.9's recipe: the SHA-256 of a line for each file, its bytes' SHA-256 in
// hex, two spaces and its path, the lines sorted by their paths' bytes.
function treeChecksum(files) {
    const crypto = require('crypto');
    const sha256 = (data) => crypto.createHash('sha256').update(data).digest('hex');
    const lines = Object.keys(files)
        .sort((a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b)))
        .map((file) => `${sha256(files[file])}  ${file}\n`);
    return `sha256-${sha256(lines.join(''))}`;
}

// Two libraries' archives, under `dir`: json v0.1.0, DIR/rig-json/v0.1.0.tar.gz,
// whose lock names utf8 v1.2.0 by file://../rig-utf8 (from json's own
// directory), and utf8, DIR/rig-utf8/v1.2.0.tar.gz. Each has its module.rig
// and its rig.lock, naming its module, in one top directory. Gives their
// checksums.
function libraryArchives(dir) {
    const utf8 = {
        'module.rig': 'utf8_valid :: (s: string) -> bool { return true; }\n',
        'rig.lock': 'rig.lock 1\nmodule utf8\n',
    };
    const json = {
        'module.rig': '#import "utf8";\n\njson_valid :: (s: string) -> bool { return utf8_valid(s); }\n',
        'rig.lock': `rig.lock 1\nmodule json\nutf8 file://../rig-utf8 v1.2.0 ${treeChecksum(utf8)}\n`,
    };
    for (const [name, tag, files] of [['json', 'v0.1.0', json], ['utf8', 'v1.2.0', utf8]]) {
        const top = `rig-${name}-${tag}`;
        const entries = [[`${top}/`, null], ...Object.entries(files).map(([file, text]) => [`${top}/${file}`, text])];
        fs.mkdirSync(path.join(dir, `rig-${name}`), { recursive: true });
        fs.writeFileSync(path.join(dir, `rig-${name}`, `${tag}.tar.gz`), tarGz(entries));
    }
    return { json: treeChecksum(json), utf8: treeChecksum(utf8) };
}

check('the actions work with the real rig against file:// archives, offline', async () => {
    const rig = realRig();
    const view = librariesView();
    const saved = process.env.RIG_CACHE;
    try {
        await withAsyncScratch(async (dir) => {
            const project = path.join(dir, 'project');
            const cache = path.join(dir, 'cache');
            fs.mkdirSync(project);
            const sums = libraryArchives(path.join(dir, 'archives'));
            process.env.RIG_CACHE = cache;
            reset();
            stub.folders = [fakeFolder(project)];
            stub.compilerPath = rig;
            view.refresh();
            const lock = path.join(project, 'rig.lock');
            const tree = () =>
                shownItems(view).map((item) => [item.label, item.description, (item.children || []).map((c) => [c.label, c.description])]);

            // 1. Add: json, and utf8, which json's lock names.
            stub.inputs = ['file://../archives/rig-json@v0.1.0', ''];
            await addLibrary();
            assert.deepStrictEqual(stub.errors, [], stub.output.join('\n'));
            assert.ok(stub.output.includes('added json v0.1.0'), stub.output.join('\n'));
            assert.ok(stub.output.includes('added utf8 v1.2.0 via json'), stub.output.join('\n'));
            assert.deepStrictEqual(tree(), [['json', 'v0.1.0', [['utf8', 'v1.2.0 · via json']]]]);

            // 2. The cache cleared: both marked.
            for (const sum of Object.values(sums)) fs.rmSync(path.join(cache, sum), { recursive: true });
            view.refresh();
            assert.deepStrictEqual(tree(), [['json', `v0.1.0${NOT_CACHED}`, [['utf8', `v1.2.0 · via json${NOT_CACHED}`]]]]);

            // 3. Fetch puts them back.
            stub.output = [];
            await fetchLibraries();
            assert.deepStrictEqual(stub.errors, [], stub.output.join('\n'));
            assert.ok(stub.output.includes('fetched json v0.1.0'), stub.output.join('\n'));
            assert.ok(stub.output.includes('fetched utf8 v1.2.0'), stub.output.join('\n'));
            assert.deepStrictEqual(tree(), [['json', 'v0.1.0', [['utf8', 'v1.2.0 · via json']]]]);

            // 4. A library that isn't there: rig's error, and the lock as it was.
            const before = fs.readFileSync(lock);
            stub.inputs = ['file://../archives/rig-nothere@v1', ''];
            await addLibrary();
            assert.strictEqual(stub.errors.length, 1, stub.errors.join('\n'));
            assert.match(stub.errors[0], /^Rig: .*cannot read/);
            assert.ok(fs.readFileSync(lock).equals(before), 'the lock changed');

            // 5. Remove json, and utf8 goes with it.
            stub.answers = ['Remove'];
            await removeLibrary(shownItem(view, 'json').element);
            assert.ok(stub.output.includes('removed json v0.1.0'), stub.output.join('\n'));
            assert.deepStrictEqual(tree(), [['rig.lock names no libraries', undefined, []]]);
        });
    } finally {
        if (saved === undefined) delete process.env.RIG_CACHE;
        else process.env.RIG_CACHE = saved;
        reset();
        view.refresh();
    }
});

// --- Debugging, with a stand-in compiler ------------------------------------
//
// The `rig` debug type: its provider builds the file with the build task and
// returns the launch configuration of Microsoft's C/C++ extension for the
// program. As for the Libraries view's actions, Node stands in for rig: the
// extension runs `node build FILE` where it builds a program to debug, the
// folder's directory under the temporary one (debugDirectoryOf), which it
// makes. Node doesn't get as far as looking for a script named build
// there: NODE_OPTIONS has it load build.js first, from the check's scratch
// directory, a stand-in for `rig build` that writes an empty "program"
// where rig would, or fails as rig does when the file says `fail`, and then
// exits. The stub's executeTask runs the task's terminal (stub.runTasks)
// and fires onDidEndTaskProcess with its status.

const BUILD_STAND_IN = `
const fs = require('fs');
const path = require('path');
const file = process.argv[2];
const text = fs.readFileSync(file, 'utf8');
if (text.includes('fail')) {
    process.stderr.write(file + ":1:1: error: unknown identifier 'fail'\\n");
    process.exit(1);
}
let name = path.basename(file).slice(0, -4);
fs.writeFileSync(name + (process.platform === 'win32' ? '.exe' : ''), '');
process.exit(0);
`;

// A .rig file on disk with no unsaved changes, as an editor's document.
function savedDocument(file) {
    return { uri: fileUri(file), languageId: 'rig', isUntitled: false, isDirty: false };
}

// The environment variables os.tmpdir() reads, on Windows and elsewhere.
const TMP_VARIABLES = ['TMPDIR', 'TMP', 'TEMP'];

// `fn(dir, folder, file)` with the stand-in set up: dir is a workspace
// folder (named "work") holding sort.rig, which is open in the editor;
// rig.compilerPath is Node, which loads build.js first (NODE_OPTIONS); tasks
// run. The temporary directory (os.tmpdir(), here and in the extension) is
// one of the check's own, so the builds' directories are made there, by the
// extension, and none is left in the real one, which on Linux every user
// shares.
async function withDebugging(fn) {
    const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'rig-vscode-check-'));
    const saved = {};
    for (const name of [...TMP_VARIABLES, 'NODE_OPTIONS']) saved[name] = process.env[name];
    try {
        const dir = path.join(scratch, 'work');
        const tmp = path.join(scratch, 'tmp');
        fs.mkdirSync(dir);
        fs.mkdirSync(tmp);
        const standIn = path.join(scratch, 'build.js');
        fs.writeFileSync(standIn, BUILD_STAND_IN);
        for (const name of TMP_VARIABLES) process.env[name] = tmp;
        // NODE_OPTIONS takes a backslash as an escape: the path has /.
        process.env.NODE_OPTIONS = `--require "${standIn.replace(/\\/g, '/')}"`;
        const file = path.join(dir, 'sort.rig');
        fs.writeFileSync(file, 'main :: () {}\n');
        reset();
        const folder = Object.assign(fakeFolder(dir), { name: 'work' });
        stub.folders = [folder];
        stub.compilerPath = process.execPath;
        stub.runTasks = true;
        stub.document = savedDocument(file);
        await fn(dir, folder, file);
    } finally {
        for (const name of Object.keys(saved)) {
            if (saved[name] === undefined) delete process.env[name];
            else process.env[name] = saved[name];
        }
        fs.rmSync(scratch, { recursive: true, force: true });
    }
}

// The uid the extension names a user's directory of debug builds by: -1 on
// Windows, which has none.
function uid() {
    return typeof process.getuid === 'function' ? process.getuid() : -1;
}

// Where the extension builds a program of workspace folder `dir` to debug it.
function debugDirectoryOf(dir) {
    return debugModule().debugBuildDirectory(process.platform, dir, os.tmpdir(), uid());
}

// The configuration launched for `file` of workspace folder `dir`.
function launched(file, dir, args) {
    return debugModule().debugConfiguration(process.platform, file, debugDirectoryOf(dir), dir, args);
}

function debugProvider() {
    loadExtension();
    const provider = activated.debugProviders.rig;
    assert.ok(provider && provider.resolveDebugConfiguration, 'no debug configuration provider for rig');
    return provider;
}

// F5 in a folder with no launch.json asks the provider to resolve `{}`:
// the active editor's file, built, then debugged where the build put it.
// The program is built outside the workspace (issue #104: it left a
// program in it), in the folder's debug build directory, made if need be,
// from the file's absolute path as VS Code names it; it runs in the folder.
check('resolving {} builds the open .rig file and debugs its program', async () => {
    const provider = debugProvider();
    const { programPath } = debugModule();
    await withDebugging(async (dir, folder, file) => {
        const resolved = await provider.resolveDebugConfiguration(folder, {});
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(resolved, launched(file, dir, []));
        assert.strictEqual(stub.executed.length, 1);
        assert.strictEqual(stub.executed[0].definition.command, 'build');
        assert.strictEqual(stub.executed[0].name, 'build current file');
        assert.ok(fs.existsSync(programPath(process.platform, file, debugDirectoryOf(dir))), `no program; the task said:\n${stub.taskOutput}`);
        assert.ok(!fs.existsSync(programPath(process.platform, file, dir)), 'a program in the workspace');
        assert.ok(stub.taskOutput.includes(` build ${file}`), `rig wasn't given the file's path; the task said:\n${stub.taskOutput}`);
    });
});

// The build's directory is made for it, in the user's directory of debug
// builds. On Linux, where /tmp is every user's, that one is private: the
// user's, mode 0700, so no other user can put anything in it, or swap the
// program between its build and its launch; one the user made with other
// permissions is made private.
check('a program to debug is built in a directory made for it, private to the user on Linux', async () => {
    const provider = debugProvider();
    for (const before of [undefined, 0o755]) {
        await withDebugging(async (dir, folder) => {
            const built = debugDirectoryOf(dir);
            const own = path.dirname(built);
            if (before !== undefined) fs.mkdirSync(own, { mode: before });
            assert.ok(!fs.existsSync(built));
            const resolved = await provider.resolveDebugConfiguration(folder, {});
            assert.deepStrictEqual(stub.errors, [], stub.taskOutput);
            assert.ok(resolved);
            assert.ok(fs.statSync(built).isDirectory());
            if (process.platform === 'win32') return;
            const stat = fs.lstatSync(own);
            assert.ok(stat.isDirectory());
            assert.strictEqual(stat.uid, uid());
            assert.strictEqual(stat.mode & 0o777, 0o700, `mode ${(stat.mode & 0o777).toString(8)}`);
        });
    }
});

// A directory of debug builds that can't be made (a file has its name), or
// on Linux isn't the user's own (here a symbolic link to another directory,
// as another user could leave in /tmp), stops the build: the terminal says
// why, the launch is cancelled, and nothing is built through the link.
check('a directory of debug builds that can\'t be made, or isn\'t the user\'s, stops the build and says so', async () => {
    const provider = debugProvider();
    const cases = [['a file', (own) => fs.writeFileSync(own, ''), /Couldn't make the directory /]];
    if (process.platform !== 'win32') {
        cases.push([
            'a symbolic link',
            (own, elsewhere) => fs.symlinkSync(elsewhere, own),
            /Couldn't make the directory .*is a symbolic link/,
        ]);
    }
    for (const [what, make, said] of cases) {
        await withDebugging(async (dir, folder) => {
            const own = path.dirname(debugDirectoryOf(dir));
            const elsewhere = path.join(dir, 'elsewhere');
            fs.mkdirSync(elsewhere);
            make(own, elsewhere);
            const resolved = await provider.resolveDebugConfiguration(folder, {});
            assert.strictEqual(resolved, undefined, what);
            assert.deepStrictEqual(stub.errors, ['Rig: the build failed; see the terminal and the Problems panel.'], what);
            assert.match(stub.taskOutput, said, what);
            assert.ok(!stub.taskOutput.includes(' build '), `${what}: rig ran; the task said:\n${stub.taskOutput}`);
            assert.deepStrictEqual(fs.readdirSync(elsewhere), [], what);
        });
    }
});

// Where a build to debug goes is the debug provider's to say, not a task
// definition's: a `rig` task in tasks.json with a `directory` (which the
// task type doesn't declare) builds in the workspace folder as any other.
check('a rig task\'s definition can\'t say where rig runs', async () => {
    const { programPath } = debugModule();
    const definitions = readJson('package.json').contributes.taskDefinitions;
    assert.deepStrictEqual(Object.keys(definitions[0].properties), ['command', 'file']);
    loadExtension();
    await withDebugging(async (dir, folder, file) => {
        const elsewhere = path.join(dir, 'elsewhere');
        const given = { definition: { type: 'rig', command: 'build', file, directory: elsewhere }, scope: folder, name: 'mine' };
        const task = activated.taskProvider.resolveTask(given);
        await vscodeStub.tasks.executeTask(task);
        await until('the build to end', () => stub.taskOutput.includes(' build '));
        await until('the program', () => fs.existsSync(programPath(process.platform, file, dir)));
        assert.ok(!fs.existsSync(elsewhere), `${elsewhere} was made; the task said:\n${stub.taskOutput}`);
    });
});

// A launch.json entry's file, with the variables VS Code would replace
// only after the provider has run, and its args.
check('a configuration\'s file may use ${file} and ${workspaceFolder}; args go to the program', async () => {
    const provider = debugProvider();
    await withDebugging(async (dir, folder, file) => {
        const other = path.join(dir, 'other.rig');
        fs.writeFileSync(other, 'main :: () {}\n');
        const cases = [
            ['${file}', file],
            ['other.rig', other],
            ['${workspaceFolder}/other.rig', other],
            ['${workspaceFolder:work}/other.rig', other],
            [other, other],
        ];
        for (const [given, expected] of cases) {
            stub.executed = [];
            const config = { type: 'rig', request: 'launch', name: 'x', file: given, args: ['1', 'two'] };
            const resolved = await provider.resolveDebugConfiguration(folder, config);
            assert.deepStrictEqual(stub.errors, [], given);
            assert.deepStrictEqual(resolved, launched(expected, dir, ['1', 'two']), given);
            assert.deepStrictEqual(stub.executed[0].definition.file, expected, given);
        }
    });
});

check('a configuration\'s file with another variable is refused', async () => {
    const provider = debugProvider();
    await withDebugging(async (dir, folder) => {
        for (const given of ['${env:X}/a.rig', '${workspaceFolder:nowhere}/a.rig']) {
            stub.errors = [];
            const resolved = await provider.resolveDebugConfiguration(folder, { type: 'rig', request: 'launch', name: 'x', file: given });
            assert.strictEqual(resolved, undefined, given);
            assert.strictEqual(stub.errors.length, 1, given);
            assert.ok(stub.errors[0].includes(given.slice(0, given.indexOf('}') + 1)), stub.errors[0]);
        }
        assert.strictEqual(stub.executed.length, 0);
    });
});

// Each case cancels the launch (undefined) and says why, with a button
// (pressed here) that runs the command which helps, with its argument; a
// failed build has no button.
check('untrusted, untitled, no compiler, no C/C++ extension and a failed build cancel with a reason', async () => {
    const provider = debugProvider();
    const cases = [
        ['untrusted', () => (stub.trusted = false), /trust/i, 'Manage Workspace Trust', ['workbench.trust.manage', undefined]],
        ['untitled', () => (stub.document = untitled), /save the file first/, 'Save As...', ['workbench.action.files.saveAs', undefined]],
        [
            'no compiler',
            (dir) => (stub.compilerPath = path.join(dir, 'no-such-rig')),
            /rig\.compilerPath/,
            'Open Settings',
            ['workbench.action.openSettings', 'rig.compilerPath'],
        ],
        [
            'no C/C++ extension',
            () => (stub.extensions = []),
            /C\/C\+\+ extension/,
            'Install C/C++ Extension',
            ['workbench.extensions.installExtension', 'ms-vscode.cpptools'],
        ],
        ['a failed build', (dir, file) => fs.writeFileSync(file, 'main :: () { fail(); }\n'), /^Rig: the build failed; see the terminal and the Problems panel\.$/],
    ];
    for (const [what, set, message, button, command] of cases) {
        await withDebugging(async (dir, folder, file) => {
            set(dir, file);
            stub.answers = button ? [button] : [];
            const resolved = await provider.resolveDebugConfiguration(folder, {});
            assert.strictEqual(resolved, undefined, what);
            assert.strictEqual(stub.errors.length, 1, `${what}: ${stub.errors.join(' | ')}`);
            assert.match(stub.errors[0], message, what);
            assert.strictEqual(stub.executed.length, what === 'a failed build' ? 1 : 0, what);
            await sleep(0); // the button's answer comes after the provider has returned
            assert.deepStrictEqual(stub.commands, command ? [command] : [], what);
        });
    }
});

// The build's end, however it comes: stopped (Terminate Task closes its
// terminal with no status), ended with no process end (onDidEndTask
// alone), even before executeTask has resolved, or never started
// (executeTask gives no execution). Each cancels the launch and says what
// happened, rather than waiting for good, and leaves no listener behind.
check('a build that\'s stopped, ends with no process or never starts cancels the launch and says so', async () => {
    const provider = debugProvider();
    const cases = [
        [
            'stopped',
            (task, execution) => {
                setImmediate(() => {
                    fire('endTaskProcess', { execution, exitCode: undefined });
                    fire('endTask', { execution });
                });
                return execution;
            },
            /^Rig: the build was stopped\.$/,
        ],
        [
            'no process end',
            (task, execution) => {
                setImmediate(() => fire('endTask', { execution }));
                return execution;
            },
            /^Rig: the build was stopped\.$/,
        ],
        [
            'ended before executeTask resolved',
            (task, execution) => {
                fire('endTask', { execution });
                return execution;
            },
            /^Rig: the build was stopped\.$/,
        ],
        ['no execution', () => undefined, /^Rig: couldn't start the build: /],
    ];
    for (const [what, runner, message] of cases) {
        await withDebugging(async (dir, folder) => {
            stub.taskRunner = runner;
            const resolution = provider.resolveDebugConfiguration(folder, {});
            const resolved = await Promise.race([resolution, sleep(2000).then(() => 'still waiting')]);
            assert.strictEqual(resolved, undefined, what);
            assert.strictEqual(stub.errors.length, 1, `${what}: ${stub.errors.join(' | ')}`);
            assert.match(stub.errors[0], message, what);
            assert.deepStrictEqual(activated.listeners.endTaskProcess || [], [], `${what}: a listener is left`);
            assert.deepStrictEqual(activated.listeners.endTask || [], [], `${what}: a listener is left`);
        });
    }
});

// Run Without Debugging (Ctrl+F5) marks the configuration noDebug, which
// the C/C++ extension's configuration keeps.
check('noDebug is kept', async () => {
    const provider = debugProvider();
    await withDebugging(async (dir, folder, file) => {
        const resolved = await provider.resolveDebugConfiguration(folder, { noDebug: true });
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(resolved, Object.assign(launched(file, dir, []), { noDebug: true }));
    });
});

// Issue #104: the attributes of a `rig` configuration that the extension
// doesn't set itself are VS Code's (preLaunchTask, postDebugTask,
// presentation, internalConsoleOptions...) or the C/C++ extension's
// (environment, stopAtEntry...), and the configuration launched keeps
// them. Those it sets are its own; `file`, Rig's, goes.
check('a configuration\'s other attributes are kept', async () => {
    const provider = debugProvider();
    await withDebugging(async (dir, folder, file) => {
        const others = {
            preLaunchTask: 'prepare',
            postDebugTask: 'clean up',
            presentation: { group: 'rig', order: 2 },
            internalConsoleOptions: 'neverOpen',
            environment: [{ name: 'X', value: '1' }],
            stopAtEntry: true,
        };
        const config = { type: 'rig', request: 'launch', name: 'Debug sort', file: 'sort.rig', args: ['1'], ...others };
        const resolved = await provider.resolveDebugConfiguration(folder, config);
        assert.deepStrictEqual(stub.errors, []);
        assert.deepStrictEqual(resolved, { ...others, ...launched(file, dir, ['1']) });
        assert.strictEqual(config.file, 'sort.rig', 'the configuration given was changed');
    });
});

// A launch configuration in a .code-workspace file has no folder, so a
// relative file has nothing to be relative to: it's refused, and the
// message calls it a launch configuration, not a task.
check('a relative file in a launch configuration with no folder is refused as a launch configuration\'s', async () => {
    const provider = debugProvider();
    await withDebugging(async () => {
        const config = { type: 'rig', request: 'launch', name: 'x', file: 'sort.rig' };
        const resolved = await provider.resolveDebugConfiguration(undefined, config);
        assert.strictEqual(resolved, undefined);
        assert.strictEqual(stub.errors.length, 1, stub.errors.join(' | '));
        assert.match(
            stub.errors[0],
            /^Rig: the launch configuration's file "sort\.rig" is relative, but the launch configuration isn't in a workspace folder/,
        );
        assert.strictEqual(stub.executed.length, 0);
    });
});

// The editor title's button and the command palette: a `rig`
// configuration for the file, which VS Code resolves through the provider.
check('rig.debugFile starts the rig configuration, which resolves to the platform\'s', async () => {
    const provider = debugProvider();
    assert.ok(provider);
    await withDebugging(async (dir, folder, file) => {
        // From the command palette: the active editor's file.
        await stub.registered['rig.debugFile']();
        assert.strictEqual(stub.debugged.length, 1);
        assert.strictEqual(stub.debugged[0].folder, folder);
        assert.deepStrictEqual(stub.debugged[0].config, { type: 'rig', request: 'launch', name: 'Debug the current .rig file', file });
        assert.deepStrictEqual(stub.launched, [launched(file, dir, [])]);

        // From the editor title's button: the file it was pressed on.
        const other = path.join(dir, 'other.rig');
        fs.writeFileSync(other, 'main :: () {}\n');
        stub.debugged = [];
        stub.launched = [];
        await stub.registered['rig.debugFile'](fileUri(other));
        assert.strictEqual(stub.debugged[0].config.file, other);
        assert.deepStrictEqual(stub.launched, [launched(other, dir, [])]);
    });
});

// --- Running them ----------------------------------------------------------

(async () => {
    let failed = 0;
    let skipped = 0;
    for (const { name, fn } of checks) {
        try {
            await fn();
            console.log(`ok    ${name}`);
        } catch (e) {
            const skip = e instanceof Skipped;
            if (skip) skipped++;
            else failed++;
            console.log(`${skip ? 'skip' : 'FAIL'}  ${name}\n      ${String(e.message).split('\n').join('\n      ')}`);
        }
    }
    const ran = checks.length - skipped;
    const summary = failed ? `${failed} of ${ran} checks failed` : `all ${ran} checks passed`;
    console.log(skipped ? `${summary}, ${skipped} skipped` : summary);
    process.exitCode = failed ? 1 : 0;
})();
