// Checks that editors.md's settings table lists the settings rig lsp reads,
// no more and no fewer: the keys lsp_read_settings in src/lsp.cpp asks
// json_get for, and the rows under editors.md's "## Settings" heading whose
// first cell is a `key`. It prints each key only one of them has, or that
// the page lists twice, and exits with status 1 if there is one, or if it
// finds no keys in one of them, as when the function or the heading is
// renamed. Run before `vitepress build`, so a server change that adds a
// setting fails the build until the page has it.
// The two files can be given, `node scripts/check-settings.mjs [LSP_CPP]
// [EDITORS_MD]`, to see it fail on copies of them.
import { existsSync, readFileSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const siteDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const lspFile = process.argv[2] ?? path.join(siteDir, '..', 'src', 'lsp.cpp')
const editorsFile = process.argv[3] ?? path.join(siteDir, 'editors.md')
// The names the messages use: the repository's for the real files, the path
// given for a copy.
const lspName = process.argv[2] ?? 'src/lsp.cpp'
const editorsName = process.argv[3] ?? 'site/editors.md'

for (const file of [lspFile, editorsFile]) {
  if (!existsSync(file)) {
    console.error(`check-settings: ${file} doesn't exist`)
    process.exit(1)
  }
}

// The keys the server reads: each json_get(settings, "KEY") in the body of
// lsp_read_settings, from its first line to the next line that is a lone
// '}', the function's end.
function serverKeys() {
  const lines = readFileSync(lspFile, 'utf8').split(/\r?\n/)
  const start = lines.findIndex((line) => line.startsWith('static bool lsp_read_settings('))
  if (start < 0) return []
  let end = lines.indexOf('}', start)
  if (end < 0) end = lines.length
  const body = lines.slice(start, end).join('\n')
  return [...body.matchAll(/json_get\(settings, "([^"]*)"\)/g)].map((m) => m[1])
}

// The keys the page lists: the first cell of each row of the table under
// "## Settings", up to the next heading of that level or above.
function pageKeys() {
  const lines = readFileSync(editorsFile, 'utf8').split(/\r?\n/)
  const start = lines.indexOf('## Settings')
  if (start < 0) return []
  const keys = []
  for (const line of lines.slice(start + 1)) {
    if (/^#{1,2} /.test(line)) break
    const m = line.match(/^\|\s*`([^`]+)`\s*\|/)
    if (m) keys.push(m[1])
  }
  return keys
}

const server = serverKeys()
const page = pageKeys()
const problems = []
if (server.length === 0) {
  problems.push(`found no settings in ${lspName}: no json_get(settings, "KEY") in lsp_read_settings, or no lsp_read_settings`)
}
if (page.length === 0) {
  problems.push(`found no settings in ${editorsName}: no row starting with a \`key\` under "## Settings", or no "## Settings"`)
}
if (server.length > 0 && page.length > 0) {
  for (const key of server) {
    if (!page.includes(key)) problems.push(`${lspName} reads ${key}, which ${editorsName}'s settings table doesn't list`)
  }
  for (const key of page) {
    if (!server.includes(key)) problems.push(`${editorsName} lists ${key}, which ${lspName} doesn't read`)
  }
  for (const key of new Set(page.filter((key, i) => page.indexOf(key) !== i))) {
    problems.push(`${editorsName} lists ${key} more than once`)
  }
}

for (const p of problems) console.error(`check-settings: ${p}`)
if (problems.length > 0) process.exit(1)
console.log(`check-settings: ${server.length} settings, the same in ${lspName} and ${path.basename(editorsName)}`)
