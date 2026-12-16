// libraries.js: what the Rig Libraries view knows of a project's
// libraries, for extension.js. Plain Node, no VS Code: test/check.js loads
// it as it is.
//
// A project is the directory of its rig.lock (spec 10.1), which names the
// libraries rig get added, each by its URL, tag and checksum, and those
// they need, `via` the ones that need them. Their files are in the cache,
// one tree a library, named by its checksum (spec 10.9). Rig has no command
// that lists a lock, so the view reads it here, as rig reads it: a lock rig
// refuses is refused here too, with rig's message, and the view can show
// it in a workspace that isn't trusted, where rig can't run. Rig stays the
// judge of everything else: the view's actions run rig get, rig remove and
// rig fetch, and never write the lock or the cache themselves.
//
// This module holds the parts that need no VS Code: the lock's reader, the
// project a directory is in, the cache and whether a library's tree is in
// it, the view's tree, and the actions' command lines and the checks of
// what's typed for them. extension.js does the rest: the view itself, the
// watchers, the commands, and running rig.

'use strict';

const fs = require('fs');
const path = require('path');

// --- rig.lock ---------------------------------------------------------------
//
// A port of rig's reader, project_read_lock in src/load.cpp, check by check
// and in its order, so that the first mistake found is rig's, with rig's
// message. Rig reads bytes, and so does this: each word is held as a
// `latin1` string, one character a byte, so comparing and checking them is
// bytewise as rig's is. A message is built the same way, the words it
// quotes as they are, and decoded as UTF-8 once, as a terminal would show
// rig's; so are the strings a dependency is read into.

// The bytes of `bytes`, a latin1 string, read as UTF-8.
function decode(bytes) {
    return Buffer.from(bytes, 'latin1').toString('utf8');
}

// A word as rig's messages show it, each zero byte written \0
// (load_shown_name), so a message is never cut short at one.
function shown(word) {
    return word.split('\0').join('\\0');
}

// Whether `name` is a module's name: ASCII letters, digits and '_', a
// letter first, and not program, which names the program's own scope
// (is_module_name).
function isModuleName(name) {
    return name !== 'program' && /^[A-Za-z][A-Za-z0-9_]*$/.test(name);
}

// The message for `name`, which isn't a module's name (not_a_module_name).
function notAModuleName(name) {
    if (name === 'program') return "'program' isn't a module's name: it names the program's own scope";
    return `'${shown(name)}' isn't a module's name`;
}

// The words of a lock's line, separated by spaces, tabs and CRs, as spec
// 10.9's blank says: a \r\n line break leaves a \r at a line's end, and a
// \r separates words anywhere else too (lock_words). Rig keeps seven and
// counts the rest; every one is kept here, which decides nothing
// differently, since no check reads past the seventh.
function lockWords(line) {
    return line.split(/[ \t\r]+/).filter((word) => word !== '');
}

// Whether `checksum` is one a lock holds: sha256- and 64 lowercase hex
// digits (is_lock_checksum).
function isLockChecksum(checksum) {
    return /^sha256-[0-9a-f]{64}$/.test(checksum);
}

// The length of the UTF-8 sequence at `at` in the bytes `s`, or 0 when
// there isn't a valid one: an overlong form, a surrogate, past U+10FFFF, or
// cut short (utf8_length, src/base.cpp). Buffer.isUtf8 would do, but it's
// newer than the Node of the oldest VS Code the extension runs in.
function utf8Length(s, at) {
    const c = s.charCodeAt(at);
    if (c < 0x80) return 1;
    let length;
    let low = 0x80;
    let high = 0xbf;
    if (c >= 0xc2 && c <= 0xdf) {
        length = 2;  // 0xc0 and 0xc1 start only overlong forms
    } else if (c >= 0xe0 && c <= 0xef) {
        length = 3;
        if (c === 0xe0) low = 0xa0;   // below: overlong
        if (c === 0xed) high = 0x9f;  // above: the surrogates, U+D800 to U+DFFF
    } else if (c >= 0xf0 && c <= 0xf4) {
        length = 4;
        if (c === 0xf0) low = 0x90;   // below: overlong
        if (c === 0xf4) high = 0x8f;  // above: past U+10FFFF
    } else {
        return 0;
    }
    if (s.length - at < length) return 0;
    const second = s.charCodeAt(at + 1);
    if (second < low || second > high) return 0;
    for (let i = 2; i < length; i++) {
        if ((s.charCodeAt(at + i) & 0xc0) !== 0x80) return 0;
    }
    return length;
}

// Whether the bytes `s` are UTF-8 (utf8_valid).
function utf8Valid(s) {
    for (let i = 0; i < s.length;) {
        const length = utf8Length(s, i);
        if (length === 0) return false;
        i += length;
    }
    return true;
}

// Whether `tag` is one git takes for a tag's name, as rig checks it
// (lock_tag_is_valid).
function lockTagIsValid(tag) {
    if (tag === '' || tag === '@') return false;
    if (tag.startsWith('/') || tag.endsWith('/') || tag.endsWith('.')) return false;
    for (let i = 0; i < tag.length; i++) {
        const c = tag.charCodeAt(i);
        // Control characters, a zero byte among them, space, and git's
        // special characters.
        if (c < 0x20 || c === 0x7f || '~^:?*[\\ '.includes(tag[i])) return false;
        const pair = tag.slice(i, i + 2);
        if (pair === '..' || pair === '@{' || pair === '//') return false;
    }
    // Each segment between the '/'s: none starts with '.', and none ends in
    // ".lock", which git keeps for its own lock files.
    return tag.split('/').every((segment) => !segment.startsWith('.') && !segment.endsWith('.lock'));
}

// What a malformed dependency line is told: its shape, and an example. As
// bytes, as every message is built: its last character, '…' (U+2026), is
// its three bytes of UTF-8.
const LOCK_DEPENDENCY_SHAPE =
    "expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-\xE2\x80\xA6'";

// Whether `url` starts as a lock's URL must, with https:// or file://
// (lock_url_scheme).
function lockUrlScheme(url) {
    return url.startsWith('https://') || url.startsWith('file://');
}

// Whether `words` has the gitea marker after its URL (spec 10.9): five
// words or more, its third gitea and its fifth a checksum. When it has, the
// marker is taken out of `words`, so the line reads as one without it
// (lock_gitea_marker). A line whose third word is gitea but whose fifth
// isn't a checksum has a tag named gitea.
function lockGiteaMarker(words) {
    if (words.length < 5 || words[2] !== 'gitea' || !isLockChecksum(words[4])) return false;
    words.splice(2, 1);
    return true;
}

// Whether names `x` and `y` differ in the case of ASCII letters alone
// (lock_names_differ_in_case_alone).
function namesDifferInCaseAlone(x, y) {
    const lower = (name) => name.replace(/[A-Z]/g, (c) => c.toLowerCase());
    return x.length === y.length && x !== y && lower(x) === lower(y);
}

// The dependency line `number` whose words are `words` (the gitea marker
// taken out, `gitea` saying whether there was one), after the lines
// `earlier` read, of a lock whose own module is `ownModule` (or null): its
// dependency, its strings still bytes, or its mistake's message, as bytes
// too (read_dependency).
function readDependency(ownModule, earlier, words, gitea, number) {
    // NAME URL TAG CHECKSUM, then `via LIST` or nothing.
    if (words.length !== 4 && !(words.length === 6 && words[4] === 'via')) return LOCK_DEPENDENCY_SHAPE;
    const [name, url, tag, checksum] = words;
    if (!isModuleName(name)) return notAModuleName(name);
    if (name === 'Preload') return "'Preload' is always rig's, so no dependency can be named so";
    if (name === ownModule) return `'${name}' is the project's own module, so no dependency can be named so`;
    if (!lockUrlScheme(url)) return `'${shown(url)}' isn't a URL rig fetches from; it takes https:// and file:// URLs`;
    if (gitea && url.startsWith('file://')) return "'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one";
    if (!utf8Valid(url)) return "the line's URL isn't UTF-8";
    if (!utf8Valid(tag)) return "the line's tag isn't UTF-8";
    if (!lockTagIsValid(tag)) return `'${shown(tag)}' isn't a tag's name`;
    if (!isLockChecksum(checksum)) {
        return `'${shown(checksum)}' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits`;
    }
    // The via names, split at their commas, each checked as it comes.
    const via = [];
    if (words.length === 6) {
        const list = words[5];
        for (const neededBy of list.split(',')) {
            if (neededBy === '') return `via's list '${shown(list)}' has an empty name; its names are joined by ','`;
            if (!isModuleName(neededBy)) return notAModuleName(neededBy);
            via.push(neededBy);
        }
    }
    // A name twice, two names of other case alone, and a library under two
    // names, its URL and tag or its files another line's.
    for (const other of earlier) {
        if (other.name === name) return `'${name}' is in rig.lock twice; it's first at line ${other.line}`;
        if (namesDifferInCaseAlone(other.name, name)) {
            return `'${name}' differs from '${other.name}', at line ${other.line}, only in case; names in a lock must ` +
                `differ in more, as Windows holds modules/${name} and modules/${other.name} as one`;
        }
        if (other.url === url && other.tag === tag) {
            return `'${name}' is ${shown(url)} at ${tag}, which is '${other.name}' at line ${other.line}; ` +
                'a library has one name in a project';
        }
        if (other.checksum === checksum) {
            return `'${name}' has the files of '${other.name}', at line ${other.line}, its checksum the same; ` +
                'a library has one name in a project';
        }
    }
    return { name, url, gitea, tag, checksum, via, line: number };
}

// The lock whose file holds `bytes` (a Buffer), read as rig reads it
// (project_read_lock): { ownModule, dependencies }, the own module's name
// or null, and the dependency lines in the order they're written, each
// { name, url, gitea, tag, checksum, via, line }. Or, for a lock rig
// refuses, { error: { line, message } }: its first mistake, with the
// message rig prints after the lock's path and the line.
function parseLock(bytes) {
    let text = bytes.toString('latin1');
    // A UTF-8 byte order mark first, which some Windows editors write, is
    // skipped.
    if (text.startsWith('\xEF\xBB\xBF')) text = text.slice(3);
    let formatRead = false;
    let afterFormat = false;  // whether the line read is the first after the format's
    let ownModule = null;
    const dependencies = [];
    let message = null;       // the mistake of line `number`, when there's one
    let number = 0;
    for (let start = 0; start < text.length && message === null;) {
        let end = text.indexOf('\n', start);
        if (end < 0) end = text.length;
        const words = lockWords(text.slice(start, end));
        start = end + 1;
        number++;
        if (words.length === 0 || words[0].startsWith('#')) continue;  // blank, or a comment
        if (!formatRead) {
            // `rig.lock 1`, and nothing else: another number is another
            // format, one a later rig may read; anything else isn't a lock.
            const lockWord = words[0] === 'rig.lock';
            if (lockWord && words.length === 2 && words[1] !== '1') {
                message = `rig.lock format ${shown(words[1])} isn't one this rig reads; it reads 1`;
            } else if (!lockWord || words.length !== 2) {
                message = "expected 'rig.lock 1', the lock file's format";
            }
            formatRead = true;
            afterFormat = true;
            continue;
        }
        const first = afterFormat;
        afterFormat = false;
        // The line right after the format may be the project's own module,
        // and no other may. A line of a dependency's shape, four words or
        // six with via, whose second word starts as a URL must, is a
        // dependency's though its first word is module: a library may be
        // named so. The gitea marker is taken out first, so its line has
        // that shape too.
        const gitea = lockGiteaMarker(words);
        const n = words.length;
        const dependencyShape = (n === 4 || (n === 6 && words[4] === 'via')) && lockUrlScheme(words[1]);
        if (words[0] === 'module' && !dependencyShape) {
            if (!first) {
                message = "a module line comes right after 'rig.lock 1'";
            } else if (n !== 2) {
                message = "expected 'module NAME'";
            } else if (!isModuleName(words[1])) {
                message = notAModuleName(words[1]);
            } else if (words[1] === 'Preload') {
                message = "'Preload' isn't a name for the project's own module: Preload is always rig's";
            } else {
                ownModule = words[1];
            }
            continue;
        }
        // Every other line is a dependency's, in any order.
        const read = readDependency(ownModule, dependencies, words, gitea, number);
        if (typeof read === 'string') message = read;
        else dependencies.push(read);
    }
    if (!formatRead) {
        number = 1;
        message = "expected 'rig.lock 1', the lock file's format";
    }
    if (message !== null) return { error: { line: number, message: decode(message) } };
    return {
        ownModule: ownModule === null ? null : decode(ownModule),
        dependencies: dependencies.map((d) => ({
            name: decode(d.name),
            url: decode(d.url),
            gitea: d.gitea,
            tag: decode(d.tag),
            checksum: d.checksum,
            via: d.via.map(decode),
            line: d.line,
        })),
    };
}

// Node's reason for the failure `e` of a file system call, in libuv's
// words, which aren't always the system's or rig's: "no such file or
// directory" of "ENOENT: no such file or directory, open 'X'", which names
// the call and the file again, or "illegal operation on a directory" of
// "EISDIR: illegal operation on a directory, read".
function nodeReason(e) {
    const m = /^[A-Z]+: (.*?), \w+(?: '.*')?$/s.exec(e.message);
    return m ? m[1] : e.message;
}

// The lock at `lockPath`, read and parsed (parseLock). One that can't be
// read is an error at line 0, which is no line of it, said as rig says it,
// with Node's reason. So is one too big for the view: Node reads no file
// past 2 GiB, and decodes none past about 512 MiB, its longest string,
// where rig reads any. Nothing is thrown, so no lock can stop the view, or
// the extension, which makes the view as it starts.
function readLock(lockPath) {
    const unreadable = (e) => {
        const tooBig = e.code === 'ERR_FS_FILE_TOO_LARGE' || e.code === 'ERR_STRING_TOO_LONG';
        const reason = tooBig ? "it's too big for the Libraries view to read" : nodeReason(e);
        return { error: { line: 0, message: `cannot read '${lockPath}': ${reason}` } };
    };
    let bytes;
    try {
        bytes = fs.readFileSync(lockPath);
    } catch (e) {
        return unreadable(e);
    }
    try {
        return parseLock(bytes);
    } catch (e) {
        return unreadable(e);
    }
}

// --- The project ------------------------------------------------------------

// Whether `file` is inside the directory `dir` (at any depth). Outside, the
// relative path climbs out: it is `..` or starts with `../` (`..\` on
// Windows). A directory whose name merely starts with dots, like `..cache`,
// is inside. extension.js uses this one too.
function isInside(file, dir) {
    const relative = path.relative(dir, file);
    return relative !== '' && relative !== '..' && !relative.startsWith(`..${path.sep}`) && !path.isAbsolute(relative);
}

// Whether `file` exists and is a regular file, following links as rig
// does: a directory named rig.lock is no lock. extension.js uses this one
// too.
function isFile(file) {
    try {
        return fs.statSync(file).isFile();
    } catch {
        return false; // not there, or not to be looked at: no file either way
    }
}

// Whether two paths name the same file: Windows' file names ignore case.
// extension.js uses this one: the tasks, the Libraries view and RigServer
// compare paths with it.
function samePath(a, b) {
    const x = path.resolve(a);
    const y = path.resolve(b);
    return process.platform === 'win32' ? x.toLowerCase() === y.toLowerCase() : x === y;
}

// Whether a file at `relative` (from its workspace folder, either
// separator) is outside every .build directory: false when any of its
// directories is named .build.
//
// .build is where rig writes what it builds, and where this repository's
// tests write projects of their own, locks and .rig files among them; none
// of them is a file being edited. extension.js uses this one: the Libraries
// view leaves their locks alone, and their .rig files don't make a
// workspace a Rig one.
function searchable(relative) {
    const directories = relative.split(/[\\/]/).slice(0, -1);
    return !directories.includes('.build');
}

// Whether there's anything at `file`, its own name, a link itself
// included, not followed: rig's os_file_kind isn't FILE_KIND_NONE.
function isThere(file) {
    try {
        fs.lstatSync(file);
        return true;
    } catch {
        return false;
    }
}

// Whether there's anything at `file`, as rig's os_file_exists tells it:
// following a link on Linux (stat), and not on Windows, where the link
// itself is something.
function exists(file) {
    try {
        if (process.platform === 'win32') fs.lstatSync(file);
        else fs.statSync(file);
        return true;
    } catch {
        return false;
    }
}

// The project `directory` is in (spec 10.1, project_find_in): the nearest
// directory at or above it that holds a regular file named rig.lock, as
// { directory, lock }, the lock's absolute path; null when there's none up
// to the root. A relative `directory` is made absolute by its text, as
// rig's is.
function findProject(directory) {
    for (let at = path.resolve(directory); ;) {
        const lock = path.join(at, 'rig.lock');
        if (isFile(lock)) return { directory: at, lock };
        const parent = path.dirname(at);
        if (parent === at) return null;  // the root is its own parent
        at = parent;
    }
}

// Whether two absolute directories are the same: Windows' file names ignore
// case (as samePath).
function sameDirectory(a, b) {
    return process.platform === 'win32' ? a.toLowerCase() === b.toLowerCase() : a === b;
}

// The project the view takes `directory` to be in, with `cache` the cache's
// directory, if there's one: { project }, findProject's answer but for the
// libraries' own files, which hold a lock of their own that is no
// project's. Rig takes such a lock for the project of a file there; the
// view doesn't, as rig get or rig remove there would change a library's
// files, which only rig fetch and rig vendor write:
//
// - a library's tree in the cache, where a change would leave a tree that
//   every project shares with files no longer matching the checksum it's
//   named by. A directory in the cache, or the cache itself, is in no
//   project: { project: null, library: true };
// - a library's copy that rig vendor made, PROJECT/modules/NAME, which it
//   marks with its .rig-vendor (spec 10.9; rig takes anything at that name
//   for the marker, as here), and which it won't replace once edited. A
//   lock at or under such a directory is passed over, and the project is
//   the one the copy is in, found from above it; or, with none, there's
//   none: { project: null, library: true }.
//
// So the walk goes up to the root, past the lock it finds, to see whether
// a copy is above it.
function viewedProject(directory, cache) {
    const start = path.resolve(directory);
    if (cache !== undefined && (sameDirectory(start, cache) || isInside(start, cache))) return { project: null, library: true };
    let project = null;
    let library = false;
    for (let at = start; ;) {
        if (isThere(path.join(at, '.rig-vendor'))) {
            project = null;  // the copy's own lock, or one inside it
            library = true;
        } else if (project === null) {
            const lock = path.join(at, 'rig.lock');
            if (isFile(lock)) project = { directory: at, lock };
        }
        const parent = path.dirname(at);
        if (parent === at) break;  // the root is its own parent
        at = parent;
    }
    return { project, library: project === null && library };
}

// The projects the view shows, for the workspace `folders` (their absolute
// paths), the file of the active editor, `activeFile`, if any, and the
// cache's directory, `cache`, if there's one, in order: { directory, lock,
// folder }, where lock is null when there's none, and folder is the
// workspace folder the project was found from, absent when none leads to
// it. Each is viewedProject's, which a library's own files are in none of.
//
// First the active file's project, when it has one: the file being edited
// says which project matters most, and a nested project (a folder whose
// src/ has a lock of its own) is reached no other way. A file in a
// library's tree in the cache, as when the debugger steps into a library,
// is as one under no lock. Then each folder's, skipping every folder that
// holds the active file when its project was shown, since the active
// file's is the nearer: with one folder inside another, both. A folder in
// no project is shown as one with no lock, which Add Library makes there:
// rig get makes rig.lock in the directory it runs in. But a folder of a
// library's own files isn't, as rig get would make its lock there: a
// folder opened on the cache, to read a library's sources, shows nothing.
// An active file in no project, with no folder of its own, shows nothing
// either: it has no directory rig get should make a lock in. Each project
// is shown once, though several folders, or a folder and the active file,
// are in it, even when their paths write it in another case on Windows;
// an active file outside every folder whose project a folder is in takes
// that folder.
function shownProjects({ folders, activeFile, cache }) {
    const projects = [];
    const add = (project) => {
        const known = projects.find((other) => sameDirectory(other.directory, project.directory));
        if (!known) projects.push(project);
        else if (known.folder === undefined && project.folder !== undefined) known.folder = project.folder;
    };
    // The innermost folder holding `file`, when a folder holds another.
    const folderOf = (file) => folders.filter((f) => isInside(file, f)).sort((a, b) => b.length - a.length)[0];
    let activeFolder;
    if (activeFile) {
        const { project } = viewedProject(path.dirname(activeFile), cache);
        if (project) {
            activeFolder = folderOf(activeFile);
            add(activeFolder === undefined ? project : { ...project, folder: activeFolder });
        }
    }
    for (const folder of folders) {
        if (activeFolder !== undefined && isInside(activeFile, folder)) continue;
        const { project, library } = viewedProject(folder, cache);
        if (project) add({ ...project, folder });
        else if (!library) add({ directory: path.resolve(folder), lock: null, folder });
    }
    return projects;
}

// --- The cache --------------------------------------------------------------

// The cache's directory, as rig finds it in the environment `env` on the
// system `platform` (src/cache.cpp, spec 10.9): { directory }, or { error }
// with rig's message when there's none. Only Windows ('win32') and the
// rest, Linux's rules, are told apart, and a path is made by that system's
// rules whichever this runs on.
//
// RIG_CACHE first: when it's set, and not empty, it must be absolute, and
// one that isn't is refused. Then LOCALAPPDATA\rig\cache on Windows, or
// $XDG_CACHE_HOME/rig and then $HOME/.cache/rig elsewhere, where a variable
// that's empty or isn't absolute is taken as not set, so the cache never
// moves with the directory rig runs in. "Absolute" is judged by the
// text: on Windows a drive and a separator, C:\x, or two separators,
// \\server\share, but not C:x or \x; elsewhere a leading '/'.
function cacheDirectory(env, platform) {
    const windows = platform === 'win32';
    const p = windows ? path.win32 : path.posix;
    const absolute = (dir) => (windows ? /^([A-Za-z]:[\\/]|[\\/]{2})/.test(dir) : dir.startsWith('/'));
    const variable = (name) => env[name] || '';
    const rigCache = variable('RIG_CACHE');
    if (rigCache) {
        if (!absolute(rigCache)) {
            return { error: `RIG_CACHE must be an absolute path, as in ${windows ? 'C:\\rig-cache' : '/var/tmp/rig-cache'}` };
        }
        return { directory: p.resolve(rigCache) };
    }
    if (windows) {
        const localAppData = variable('LOCALAPPDATA');
        if (absolute(localAppData)) return { directory: p.resolve(localAppData, 'rig', 'cache') };
        return { error: "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set" };
    }
    const xdgCacheHome = variable('XDG_CACHE_HOME');
    if (absolute(xdgCacheHome)) return { directory: p.resolve(xdgCacheHome, 'rig') };
    const home = variable('HOME');
    if (absolute(home)) return { directory: p.resolve(home, '.cache', 'rig') };
    return { error: "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set" };
}

// Whether the tree of the library whose checksum is `checksum` is in
// `cache` (cacheDirectory's answer), as a build looks for it
// (locked_module in src/load.cpp): { state, path, reason }, where state is
//
//   'present'       a directory is there, the tree, with a module.rig;
//   'missing'       nothing is, as before rig fetch;
//   'link'          a link is, which rig never follows;
//   'notDirectory'  a file is, or anything else but a directory;
//   'noModule'      a directory with no module.rig at its top is, as one
//                   emptied by hand leaves it;
//   'noCache'       there's no cache (with no path).
//
// The reason, for any state but present, says why a build can't use the
// tree, and what to do, as it reads after the library's name and tag:
// `'json' (v0.1.0) REASON`. A link's and a file's are rig's words, and so
// is noModule's, with what to do added: rig fetch leaves a directory that's
// there as it is. noCache's is rig's message of the cache
// (cache_directory), which rig puts after `is in rig.lock, but`. A missing
// tree's is rig's first words, then the view's own: rig says to run rig
// fetch, the view names its Fetch Libraries. The tree is looked at, not
// followed (lstat), as rig does.
function treeState(cache, checksum) {
    if (cache.error !== undefined) return { state: 'noCache', reason: cache.error };
    const tree = path.join(cache.directory, checksum);
    let stat;
    try {
        stat = fs.lstatSync(tree);
    } catch {
        return {
            state: 'missing',
            path: tree,
            reason: `isn't in the cache, at ${tree}: Fetch Libraries (the view's refresh button) puts it there`,
        };
    }
    if (stat.isSymbolicLink()) {
        return { state: 'link', path: tree, reason: `is a link in the cache, at ${tree}; delete it and run rig fetch` };
    }
    if (!stat.isDirectory()) {
        return { state: 'notDirectory', path: tree, reason: `isn't a directory in the cache, at ${tree}; delete it and run rig fetch` };
    }
    if (!exists(path.join(tree, 'module.rig'))) {
        return { state: 'noModule', path: tree, reason: `has no module.rig in the cache, at ${tree}; delete it and run rig fetch` };
    }
    return { state: 'present', path: tree };
}

// --- The view's tree --------------------------------------------------------

// The view's nodes for a lock, `parsed` (parseLock's or readLock's answer),
// whose libraries' trees are looked for in `cache` (cacheDirectory's), in
// the order shown:
//
//   { kind: 'module', name }   the project's own module, when it names one;
//   { kind: 'library', direct, dependency, state, children }
//                              each library rig get added (a direct one, no
//                              via list), by name, with the libraries it
//                              needs as children, by name: each line whose
//                              via list names it, so a library several
//                              need is under each. Then any via line none
//                              of whose via names is a direct line's, as a
//                              hand edit can leave one. `dependency` is the
//                              parsed line, `state` treeState's answer;
//   { kind: 'empty' }          alone, for a lock with no line but its
//                              format's, so the view never looks like it
//                              has no lock;
//   { kind: 'error', line, message }
//                              alone, for a lock rig refuses, or one that
//                              can't be read (line 0).
//
// Names are compared as JavaScript compares strings, by UTF-16 code units,
// which for a module's name, ASCII, is by its bytes, as rig sorts the lock.
function libraryTree(parsed, cache) {
    if (parsed.error) return [{ kind: 'error', line: parsed.error.line, message: parsed.error.message }];
    const { ownModule, dependencies } = parsed;
    if (ownModule === null && dependencies.length === 0) return [{ kind: 'empty' }];
    const byName = (a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
    const library = (dependency, children) => ({
        kind: 'library',
        direct: dependency.via.length === 0,
        dependency,
        state: treeState(cache, dependency.checksum),
        children,
    });
    const direct = dependencies.filter((d) => d.via.length === 0).sort(byName);
    const needed = dependencies.filter((d) => d.via.length > 0).sort(byName);
    const nodes = ownModule === null ? [] : [{ kind: 'module', name: ownModule }];
    for (const d of direct) {
        nodes.push(library(d, needed.filter((n) => n.via.includes(d.name)).map((n) => library(n, []))));
    }
    for (const n of needed) {
        if (!n.via.some((name) => direct.some((d) => d.name === name))) nodes.push(library(n, []));
    }
    return nodes;
}

// --- The actions ------------------------------------------------------------

// The command lines of rig get, rig remove and rig fetch, without rig
// itself, as the view's actions run them in the project's directory. rig
// get takes the URL@TAG as one argument, which may hold a space (a
// file:// directory's), and a name, when one is given, as two more, `as`
// and NAME: rig takes no `as NAME` in one.
function getArgs(target, name) {
    return name ? ['get', target, 'as', name] : ['get', target];
}

function removeArgs(name) {
    return ['remove', name];
}

function fetchArgs() {
    return ['fetch'];
}

// What's wrong with the URL@TAG `text` typed for Add Library, by rig get's
// first checks and in its words (src/package.cpp), or undefined: it names
// a tag, after its last '@', since a URL may hold one too; and its URL
// starts https:// or file://. Rig judges the rest when it runs.
function validateTarget(text) {
    const at = text.lastIndexOf('@');
    if (at < 0 || at === text.length - 1) {
        return `'${shown(text)}' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`;
    }
    const url = text.slice(0, at);
    if (!lockUrlScheme(url)) return `'${shown(url)}' isn't a URL rig fetches from; it takes https:// and file:// URLs`;
    return undefined;
}

// What's wrong with the name `text` typed for Add Library, or undefined:
// none, which leaves the name to the library, or a module's name, as a
// lock's line must have, which isn't Preload.
function validateName(text) {
    if (text === '') return undefined;
    if (!isModuleName(text)) return notAModuleName(text);
    if (text === 'Preload') return "'Preload' is always rig's; choose another name";
    return undefined;
}

// The message of rig's last error in its standard error `stderr`: of the
// lines that start `rig: error: `, the last one, without that prefix,
// whatever lines come after it; undefined when there's none, as when rig
// printed its usage. Lines may end in \r\n, as rig's do on Windows.
function rigError(stderr) {
    let message;
    for (const line of stderr.split(/\r?\n/)) {
        if (line.startsWith('rig: error: ')) message = line.slice('rig: error: '.length);
    }
    return message;
}

module.exports = {
    parseLock,
    readLock,
    isInside,
    isFile,
    samePath,
    searchable,
    findProject,
    shownProjects,
    cacheDirectory,
    treeState,
    libraryTree,
    getArgs,
    removeArgs,
    fetchArgs,
    validateTarget,
    validateName,
    rigError,
};
