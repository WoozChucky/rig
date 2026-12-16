// bundle.js: makes the extension VS Code loads, out/extension.js, with
// esbuild, and beside it out/THIRD-PARTY-NOTICES.txt.
//
//     npm ci                    the packages, exactly as package-lock.json has them
//     npm run bundle            then out/extension.js and the notices
//     node bundle.js OUTDIR     the same, into OUTDIR (test/check.js does)
//
// The bundle is extension.js with every module it requires, the extension's
// own and its npm packages' (vscode-languageclient and what that needs),
// in one CommonJS file: VS Code then loads one file, and the .vsix holds no
// node_modules. `vscode` stays outside it: VS Code gives it to the
// extension when it loads. The install scripts and the release run this
// before packing, every time, after `npm ci`, so a .vsix is always built
// from the lockfile.
//
// It isn't minified, and has no source map: a stack trace in a bug report
// then names the real functions and reads as the code does, which is worth
// more than the bytes minifying saves (about 53 KB in the .vsix). The same
// files make the same bytes, every run.
//
// The notices are what the bundle owes the packages it holds: esbuild's
// metafile says which files went in, and each one under node_modules is of
// a package, whose package.json gives its name, version and licence. Each
// package's part of the notices is a line `NAME VERSION (LICENSE)`, then
// its licence file and, if it has one, its thirdpartynotices.txt (the code
// of others it holds in turn), then a line of 72 dashes; the parts sorted
// by name. A package with no licence file, or whose package.json has no
// `license` string, fails the bundle: what can't be credited isn't
// shipped. esbuild itself, which only makes the bundle, is in none of it.
//
// It prints nothing when it works, but for esbuild's warnings, if it has
// any; when it doesn't work, it says why (esbuild prints its own errors)
// and exits with 1.

'use strict';

const fs = require('fs');
const path = require('path');
const esbuild = require('esbuild');

// The first line of the bundle.
const BANNER =
    "// Rig's VS Code extension, bundled from editors/vscode by bundle.js; the licences of the code of others in it are in THIRD-PARTY-NOTICES.txt.";

// The packages a metafile's inputs come from, sorted by name: each
// { name, version, license, dir }. An input is a path relative to this
// folder, with forward slashes, e.g.
// node_modules/vscode-jsonrpc/lib/node/main.js; its package is the one after
// the last node_modules/ (a scoped one, @scope/name, is two parts), and the
// directory up to it holds its package.json.
function bundledPackages(metafile) {
    const found = new Map();
    for (const input of Object.keys(metafile.inputs)) {
        const at = input.lastIndexOf('node_modules/');
        if (at < 0) continue;
        const parts = input.slice(at + 'node_modules/'.length).split('/');
        const name = parts[0].startsWith('@') ? `${parts[0]}/${parts[1]}` : parts[0];
        const dir = path.join(__dirname, input.slice(0, at), 'node_modules', name);
        if (found.has(dir)) continue;
        const manifest = JSON.parse(fs.readFileSync(path.join(dir, 'package.json'), 'utf8'));
        // The old forms, `licenses: [{ type }]` and `license: { type }`,
        // would read (undefined) or ([object Object]) in the notices.
        if (typeof manifest.license !== 'string') {
            throw new Error(`${manifest.name} ${manifest.version} has no license in its package.json`);
        }
        found.set(dir, { name: manifest.name, version: manifest.version, license: manifest.license, dir });
    }
    return [...found.values()].sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : a.version < b.version ? -1 : 1));
}

// A file of a package as text, its line endings \n, without the blank lines
// at its end.
function text(file) {
    return fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n').trimEnd();
}

// THIRD-PARTY-NOTICES.txt for the packages bundledPackages found. A
// package's licence files are those named LICENSE or LICENCE, any case, with
// or without an extension (LICENSE.md, License.txt), in its own directory.
function notices(packages) {
    if (packages.length === 0) return 'The bundle holds no code of others.\n';
    let out = '';
    for (const p of packages) {
        const names = fs.readdirSync(p.dir).sort();
        const licences = names.filter((n) => /^licen[cs]e(\.[a-z]+)?$/i.test(n));
        if (licences.length === 0) throw new Error(`${p.name} ${p.version} has no licence file in ${p.dir}`);
        out += `${p.name} ${p.version} (${p.license})\n\n`;
        for (const n of licences) out += `${text(path.join(p.dir, n))}\n\n`;
        for (const n of names.filter((n) => /^thirdpartynotices\.txt$/i.test(n))) out += `${text(path.join(p.dir, n))}\n\n`;
        out += `${'-'.repeat(72)}\n`;
    }
    return out;
}

function main() {
    const outdir = path.resolve(process.argv[2] || path.join(__dirname, 'out'));
    const result = esbuild.buildSync({
        absWorkingDir: __dirname,
        entryPoints: ['extension.js'],
        outfile: path.join(outdir, 'extension.js'),
        bundle: true,
        platform: 'node',
        format: 'cjs',
        target: 'node20',
        external: ['vscode'],
        legalComments: 'none',
        banner: { js: BANNER },
        metafile: true,
        logLevel: 'warning',
    });
    fs.writeFileSync(path.join(outdir, 'THIRD-PARTY-NOTICES.txt'), notices(bundledPackages(result.metafile)));
}

try {
    main();
} catch (e) {
    // esbuild's own failures have been printed already, as it found them.
    if (!e.errors) console.error(`bundle.js: ${e.message}`);
    process.exit(1);
}
