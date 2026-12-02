# rig.lock, the cache and offline builds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig.lock` gains dependency lines, `NAME URL TAG sha256-HEX [via NAME,...]`. `#import` finds a locked library in a content-addressed cache, as the third place it looks, with no network and no hashing at build time. `rig fetch [--verify]` fills the cache from `file://` archives and checks each tree against its checksum. `rig get file://DIR@TAG [as NAME]` adds or updates a line. Rig reads `.tar.gz` itself: gzip, its own inflate, and tar. The checksum is Go's `h1` tree hash with SHA-256, written as hex.

**Architecture:**
- **Pure code, no system calls:** `src/base.cpp` gains `sha256` and `crc32`, beside `md5`. A new `src/archive.cpp` has inflate, gzip, tar, the entry rules and the tree hash.
- **The cache:** a new `src/cache.cpp` holds where the cache is, how a tree is installed (temporary directory, hashed back from disk, renamed into place) and how a tree is hashed from disk.
- **The loader** (`src/load.cpp`, #252's) reads the lock's dependency lines. `module_find`'s step 3 maps a name to `CACHE/sha256-HEX/module.rig`, which it trusts by its name.
- **The commands:** a new `src/package.cpp` has `rig fetch` and `rig get`, the only code that fetches anything. #254's network code goes under it, and the loader never calls it.

**Tech Stack:** C-style C++23 (`src/`, `tests/`), the Win32 API and POSIX for the new `os_` functions, Rig (test programs and modules), Node for the site build.

**Spec:** GitHub issue #253 (`gh issue view 253 </dev/null`). Its Decisions are binding. Also read:
- sections 2 and 3 (the `file://` part) of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, with its scope, non-goals, anti-goals and "Settled after a builder's read". Two anti-goals matter most here: a `rig build` or `rig check` must never open a connection, and its result must never depend on anything in the cache but the checksummed trees the lock names;
- #252's plan, `docs/superpowers/plans/2026-11-29-module-scopes.md`, Decisions 1 to 3, which this builds on;
- `docs/rig-spec.md`: 2.13, 2.14 ("Finding a module", "A module's file"), 9.1, 9.3, 9.4, 10.1 ("The project" and the exit statuses) and 10.8.

## Global Constraints

- **Base.** `main` at `cd277c6c`: PR #262 (#252) is merged, then #264/#265's polish (PR #267) and #217 (PR #268). Every `load.*`, runner and spec reference below is checked there. Branch `issue/253-lock-cache-offline`, worktree `C:\dev\rig-wt\253`, draft PR #269. This plan is the first commit, as `docs/superpowers/plans/2026-12-01-lock-cache-offline.md`.
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the same commit as the behaviour it describes.
  - Every user-visible change also goes in `site/features.md` (Task 6) and `CONTRIBUTING.md` (the runner's new rules, Tasks 3 and 5).
  - **README.md:** no line in this issue. `rig get` reaches only `file://` until #254, which adds the one line once a tag on GitHub can be fetched.
  - **VS Code grammar:** unchanged, since there is no new directive.
  - **Appendix A:** unchanged, since the lock is no Rig source. Its EBNF goes in the new section 10.9.
  - Code is study material. Every new function, struct field and rule gets a comment in its file's style: what, the edge cases, and why.
- **No network code.** Nothing in this issue opens a socket or links a network library. `rig fetch` and `rig get` take `file://` URLs. An `https://` line is read and kept, but fetching one is an error until #254. The loader (`load.cpp`) never includes `package.h` and calls nothing of `archive.cpp` or `package.cpp`: of the new code it calls only `cache_directory` and `cache_tree_path` (`cache.h`, which includes `archive.h` for `Archive_File` alone). A build only lists directories and reads files.
- **No dependency.** SHA-256, CRC-32, inflate, gzip and tar are written for Rig (Decision 2). Nothing is vendored, and there's no licence to ship.
- **Changed behaviour goes in a release-notes list in the PR body,** under `## Changed`, kept current by every task. It starts with these entries:
  - `rig.lock`'s dependency lines are read. `#import "NAME"` finds a locked library in the cache, after the project's `modules/` and before rig's own modules. A malformed line is an error at `rig.lock:LINE`.
  - A locked library missing from the cache is `'json' (v0.1.0) isn't in the cache; run rig fetch`. Builds never fetch.
  - `there's no module` lists the project's `rig.lock` among the places it looked, when the lock has dependency lines.
  - New commands: `rig fetch [--verify]` and `rig get file://DIR@TAG [as NAME]`. HTTPS comes with #254.
  - The cache is `%LOCALAPPDATA%\rig\cache` on Windows, and `$XDG_CACHE_HOME/rig` or `~/.cache/rig` on Linux. `RIG_CACHE` overrides both.
- **Tests:**
  - Unit tests go in `tests/unit/test_base.cpp`, plus the new `test_archive.cpp`, `test_cache.cpp` and `test_package.cpp`, listed at the end of `tests/unit/unit.cpp`, and `test_load.cpp`.
  - Programs go in `tests/projects/NAME/tests`, and errors in `tests/projects/NAME/errors`. Each program is built, interpreted and checked. Not in `tests/run` or `tests/errors`: their project is the directory itself (#252's Fact 5), and a `rig.lock` there would be every program's.
  - The commands are tested by the runner's fixed cases (Tasks 5 and 6), in `.build/tests/lock/`.
  - **`#run`:** a top-level `#run` calls a cached module's procedure (Task 5).
  - **Debugger:** no new debugger test. A cached module is a module like any other, and #252's `module_scopes` tests cover its namespace. Its files are named by their absolute paths in the cache, as every module's are.
  - Tests never touch the user's cache. The runner sets `RIG_CACHE` (Task 3).
- **Expected files.** Generate each one only once the behaviour is right, then read it line by line against this plan. Use LF line endings. `* text=auto eol=lf` (`.gitattributes:1`) keeps `tests/archives/**` byte-identical on both hosts, which the pinned checksums need.
- **Both hosts for every commit.** Run Windows before the push and Linux right after.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\253`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/253` tracking the branch; never `/mnt/c`). If the worktree doesn't exist yet, run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/253 issue/253-lock-cache-offline` first. From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/253 && git pull -q --ff-only
    RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    EOF
    ```
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by both test programs, then `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #253` and the `## Changed` list.
  - Labels `tooling` (the issue's) and `compiler` (the loader's lookup). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary line of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no session links, in commits or in the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.
  - **Order:** Tasks 1 and 2 (`base`, `archive`) and Task 3 (`load`, `cache` location) touch different files, except the lists in `src/all.cpp` and `tests/unit/unit.cpp`, so they may run in parallel worktrees. Task 4 needs 2 and 3, and Tasks 5 and 6 run in order after it.

## Facts (verified 2026-11-30 at `e8dee97a`; line numbers re-checked 2026-12-01 at main `cd277c6c`)

1. **#252 reads only the lock's first two lines.**
   - `project_read_lock` (`load.cpp:146-215`) reads `rig.lock 1`, then the `module NAME` line, and returns `true` at the first other line (`:180-208`).
   - `Project` (`load.h:237-241`) is `directory`, `lock_path` and `own_module`.
   - `project_find(a, path, ...)` (`load.cpp:217-247`) starts at a main file's directory.
   - `module_find` (`load.cpp:249-277`) tries the project's own module, then the `dirs[]` loop: `PROJECT/modules`, place 1, place 2. The comment `(lock dependencies, #253)` in #252's plan, Decision 3, marks step 3's slot.
   - `module_find` has three callers: `load_target` (`:483`), `module_loaded` (`:460`, a `#load` of a `module.rig`) and `add_preload` (`:610`). A new parameter reaches all three, and `test_load.cpp`'s seven calls. A cached tree's directory is `sha256-HEX`, no module's name, so `module_loaded` never takes a `#load` of a cached `module.rig` for an `#import`.
   - `no_module_message` is at `:429-437`, and `load_target` calls `module_find` at `:483-486`.
   - `load_program` copies a given project's three strings for a workspace (`:873-877`). New `Project` fields need copying there too. It hands the project to the driver at `:882` (`*options->project_found = l.project`), right after reading it, so anything `load_program` adds to `l.project` (the cache) must be set before that line, or a workspace never gets it.
   - `is_module_name` is at `:107`.
2. **#252 tests this issue changes:**
   - `tests/unit/test_load.cpp:2973` `project_lock_module_line` uses `json https://x v1 sha256-0` and `json a` as lines "#253's, not read". Both become errors, so the test's lines get valid checksums, and its last two cases become `project_lock_dependency_mistakes` cases.
   - `module_find_order` (`:3104`) expects 3 places looked for a lock with no dependency lines. It stays 3 (Decision 11).
3. **The spec at #252.**
   - 2.14's "Finding a module" (`rig-spec.md:338`) lists four places.
   - 10.1: the usage block is at `:5509`; "The project" at `:5584`; "The lines after those are the project's dependencies, for a later rig to read; this one doesn't." at `:5589`; the lock's messages at `:5621`; the exit statuses at `:5647`.
   - 9.3 is at `:5261`, 9.4 at `:5489`. 10.8 (`:5823`) is the last of section 10, so a new 10.9 renumbers nothing.
4. **The command line.**
   - `print_usage` is at `main.cpp:5-10`, and the dispatch at `:43-65`.
   - `command_build` and `command_check` (`driver.cpp:671, 789`) take `(Arena *, Array<String> words, void (*print_usage)())`. `rig get` and `rig fetch` follow that shape.
   - The runner's `COMMAND_CASES` (`runner.cpp:3007`) check a stderr *prefix*: `"usage: rig build [FILE.rig] ..."`, and `CHECK_CASES`' first (`:4319`) the first two usage lines. New usage lines after `rig check`'s don't break them.
   - `CONTRIBUTING.md:39-43` ("Using rig") repeats the usage block, which gains the new commands with the spec's.
5. **Checksums and archives today.**
   - `md5` is written for Rig: `base.cpp:357-452`, `base.h:367-372`, tested at `test_base.cpp:373-398`. That's the precedent for `sha256` and `crc32`.
   - Nothing in `src/` hashes with SHA-256, inflates or reads tar. The one CRC-32 is zlib's, below.
   - The zlib that LLVM was built with is stubbed out (`src/llvm_compression_stubs.cpp`; `build.bat` says it isn't shipped). `third_party/` holds only LLVM's and lld's licences.
     - The stubs define zlib's own `extern "C" unsigned long crc32(unsigned long crc, const unsigned char *buf, unsigned int len)` (`:29`), a real CRC-32 that `llvm::crc32` calls. It stays, with zlib's signature, for LLVM.
     - `base`'s `crc32(String, u32)` has C++ linkage, so it overloads that one: legal (one function of a name may have C linkage), and clean under `-Wall -Wextra` with the pinned clang (checked). The runner doesn't include the stubs, so there it's the only one.
6. **`os.h` lacks most of what the cache needs.**
   - It has `os_read_file`, `os_write_file`, `os_file_exists`, `os_is_file` (#252), `os_make_directory` (one level, `:67`) and `os_list_directory` (sorted names, no kinds, `:71`).
   - There's no environment lookup: the only `getenv` rig calls is `os_linux.cpp:468`'s `PWD`. (`interp_c_functions.cpp:112` only hands C's `getenv` to interpreted programs.)
   - There's no rename, recursive removal or process id.
   - Windows paths go through `to_wide` (`os_windows.cpp:22`) with no `\\?\` prefix, so a path past 260 characters fails.
7. **The runner** (`tests/runner.cpp` at `cd277c6c`):
   - It includes only `common.cpp`, `base.cpp` and the host's `os_*.cpp` (`:353-359`). So `crc32` in `base` is usable there, and `archive.cpp` isn't needed.
   - `main` (`:5151`) sets its test variables with `_putenv_s`/`setenv` (`:5172-5182`), and every program inherits them. On Windows `_putenv_s` takes the ANSI code page, so the values outside ASCII are set with `SetEnvironmentVariableW` instead (its comment, `:5168`).
   - `with_module_placeholders` (`:469`) knows `@MODULES@`, `@BIN_MODULES@` and `@PROJECT@`.
   - `project_tests` (`:4480`) runs `tests/projects/NAME/tests` and `/errors` in place, with outputs in `.build/tests/projects/NAME`.
   - `remove_tree` and `copy_tree` exist (`:1654, 1674`).
8. **What hosts serve.** Probed: GitHub `jonschlinkert/is-odd` 3.0.1, Codeberg `dnkl/tllist` 1.1.0, GitLab `gitlab-org/gitlab-test` v1.1.0. All three are `git archive` output:
   - the gzip header is `1f8b0800000000000003`: no flags, mtime 0;
   - first comes a pax global header (type `g`, name `pax_global_header`, `52 comment=<commit id>\n`);
   - then ustar headers (`ustar\0` `00`), with directories as type `5` and files as type `0`.
   - The top directories differ: `is-odd-3.0.1/`, `tllist/` (Codeberg: the repository's name alone), and `gitlab-test-v1.1.0/`. So the top directory is stripped whatever its name.
9. **What tools emit.**
   - **`git archive`** (2.53): a path past 100 bytes goes in the ustar `prefix` field when it splits there, at a `/`, into a prefix of at most 155 bytes and a name of at most 100; else in a pax `x` header (`144 path=...\n`, the `x` header's ustar name `HASH.paxheader`, the entry's own `HASH.data`). A symbolic link is type `2`. The first deflate block is dynamic Huffman.
     - So a long *directory* name, whose last segment can't fit the name field, goes through pax, and a short file name under it through `prefix`. In Task 1's fixture the pax `path` header is the `src/nnn…/` directory entry's, and both long files come through `prefix` (checked with git 2.53).
   - **GNU tar** (1.35, `tar czf`): its magic is `ustar  \0`, and long names are `L` entries named `././@LongLink`. With `-C dir .` every path starts `./`, under a `./` directory entry.
   - **Windows' `tar.exe`** (bsdtar 3.8.9): pax `x` headers with `path` and `mtime` records, the `prefix` field used, and a gzip mtime.
10. **Pinned values** (Python's `hashlib`, and for trees `cd T && find . -type f -printf '%P\n' | LC_ALL=C sort | xargs -r -d '\n' sha256sum -- | sha256sum`, which agree; `-r` runs nothing for an empty tree and `--` keeps a path starting with `-` from being taken for an option, and the spec quotes this form):
    - **SHA-256:**
      - `""` → `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`;
      - `"abc"` → `ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`;
      - the 448-bit `"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"` → `248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1`;
      - the 896-bit `"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu"` → `cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1`;
      - a million `a` → `cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0`;
      - 55, 56, 63, 64 and 65 `a`s → `9f4390f8…f734318`, `b35439a4…ec6738a`, `7d3e74a0…57ddc2f34`, `ffe054fe…f154668eb`, `635361c4…f17eb0ae0`. The full values are in the test step.
    - **CRC-32:** `"123456789"` → `cbf43926`, and `"abc"` → `352441c2`.
    - **The tree hash** of `module.rig` = `x :: 1;\n`, `a/b.rig` = `y\n` and `a/empty.rig` = empty is `sha256-7a97f02e5e505e45632ffbe5b0a162bb767d91ebb06b9af935efe0c8abc0d0ad`. Its lines are `3bb2…0877  a/b.rig`, `e3b0…b855  a/empty.rig` and `7afe…ce62  module.rig`.
    - **Raw deflate:**
      - stored: `011800e7ff68656c6c6f2c2068656c6c6f2c2068656c6c6f207269670a` → `hello, hello, hello rig\n`;
      - fixed Huffman: `cb48cdc9c9d751c840a2148a32d3b900` → the same text;
      - `4b4acc034285a4c4bc14284d2d2e1700` → `"banana bandana " * 6 + "\n"` (overlapping copies);
      - `4b040200` → `aaaa`;
      - `030200` is a back-reference before any output (zlib: "invalid distance too far back");
      - `07` is block type 3.
    - **The test libraries** (Task 5's files, byte for byte as given there) have the checksums:
      - `greetings/v0.1.0`: `sha256-3dc7270068fdf89687db5b3d04e6dfefbd1c3e175f57fec3f4a50ab216e09595`;
      - `greetings/v0.2.0`: `sha256-274abc8524dc758a6a0593ae032219adf46d216f37cfd85b95fea1ceb884d099`;
      - `rig-shout/v1.0.0`: `sha256-c7b72363cfa46e3175be7e7d42879eb3bdb01a00b59ee23c60ed7d64732e4497`.
    - **The `git archive` fixture** (Task 1, Step 1's recipe) has the tree checksum `sha256-1062065e84fbab43e48e9713ca4b2a7168fce51521778a7666c89e76bb346add`.
11. **Renaming a directory** (documented behaviour, not probed here):
    - Windows' `MoveFileExW` can't replace an existing directory. It also fails with `ERROR_ACCESS_DENIED` or `ERROR_SHARING_VIOLATION` while another process, an antivirus or the indexer, holds a file inside the directory. Go's module cache retries those errors for up to 2 s (`cmd/go/internal/robustio`).
    - Linux's `rename(2)` replaces an *empty* target directory, and fails with `ENOTEMPTY` or `EEXIST` on a non-empty one.
12. **Go's `dirhash.Hash1`** hashes the same lines and writes the SHA-256 in base64 after `h1:`. Rig writes the same digest in lowercase hex after `sha256-`.

## Decisions this plan makes

The issue's Decisions are binding. These are the rest. A decision marked **(Q n)** is question n at the end, which the maintainer has answered ("Settled by the maintainer"). The plan follows those answers, which are the recommendations but for Q 4: lock lines are written in aligned columns (Decision 14).

1. **Where the code lives.**
   - `base.cpp`: `sha256`, `crc32` and `hex_lower`.
   - `archive.cpp`: inflate, gzip, tar, the entry rules and `tree_hash`. It touches no file and calls no `os_`.
   - `cache.cpp`: the cache's place, `cache_install` and `tree_hash_directory`.
   - `package.cpp`: `rig fetch` and `rig get`.
   - `load.cpp` needs from these only `cache_directory` and `cache_tree_path`. In `src/all.cpp` the order is `archive.cpp` after `base`/`os`, `cache.cpp` before `load.cpp`, and `package.cpp` after `driver.cpp`.
2. **Inflate is written for Rig** (RFC 1951), in about 250 lines.
   - It decodes canonical Huffman codes one bit at a time, from count and symbol tables, as zlib's `contrib/puff` does. It's a model, not copied code.
   - The bit reader is bounds-checked: running out of input is an error, never a read past the end.
   - Every RFC refusal is checked:
     - block type 3;
     - a stored block's `LEN`/`NLEN` mismatch;
     - `HLIT` > 286 and `HDIST` > 30;
     - over-subscribed code lengths, and incomplete ones except a code of a single length-1 code, in either tree (puff's rule, and zlib's: both accept it for the literal/length code too, so refusing it there would refuse streams zlib reads);
     - a repeat with no previous length, or past the count;
     - symbols 286, 287, 30 and 31;
     - a distance before the output's start.
   - Why not vendor puff (zlib licence) or tinf: `md5` set the precedent; the code is meant to be read; nothing ships or needs a `-W` exception; and archives are small, so puff-style speed (tens of MB/s) is plenty.
3. **gzip** (RFC 1952):
   - `ID1 ID2` = `1f 8b`, `CM` = 8, and the reserved `FLG` bits are zero.
   - `FEXTRA`, `FNAME` and `FCOMMENT` are skipped, and `FHCRC` is checked (the low 16 bits of the header's CRC-32).
   - Each member's CRC-32 and `ISIZE` are checked. Concatenated members are read as one stream. Anything after a member that isn't another member is an error.
4. **tar** (POSIX ustar, pax, GNU):
   - **Headers:** the magic is `ustar\0` or `ustar  \0`. Each header's checksum is the unsigned or the signed byte sum, the checksum field taken as spaces. Sizes are octal; a base-256 size is refused.
   - **Names:** ustar's `prefix` + `/` + `name` is used for `ustar\0` headers only (GNU puts other fields there).
   - **pax:** an `x` header's records apply to the next entry: `path`, and `size`. Other keys are ignored, and a malformed record is an error. `g` headers are read and ignored.
   - **GNU long names:** `L` gives the next entry's name. `K` is skipped, as its entry is a link and refused anyway.
   - **Types:**
     - `0`, `\0` and `7` are regular files;
     - `5` is a directory, and so is a `0` whose name ends in `/` (V7);
     - `1`, `2`, `3`, `4` and `6` are refused as a hard link, a symbolic link, a device, a device and a pipe;
     - any other type is refused by its letter.
   - **The end:** a zero block, or the end of the data at a block boundary.
5. **Entry paths.**
   - A path splits at `/`. Its first segment is the top directory, which every entry shares and which may be `.` (`tar -C dir .`, Fact 9). The entry that is the top directory itself is skipped.
   - After the top, empty and `.` segments are dropped.
   - **Refused** (each message in Task 2):
     - `..` anywhere;
     - an absolute path;
     - a file directly at the top, or a second top directory;
     - a path twice;
     - a path that is both a file and a directory;
     - **(Q 2)** names Windows can't hold: `\`, `:`, `*?"<>|`, control characters (`\n` among them, which would break the hash's lines), a segment ending in `.` or a space, or `CON`, `PRN`, `AUX`, `NUL`, `COM1`-`COM9` and `LPT1`-`LPT9` (and `COM` and `LPT` with a superscript 1, 2 or 3), `CONIN$` and `CONOUT$`, with any extension, in any case;
     - two paths that differ only in ASCII case;
     - a path that isn't UTF-8, a segment longer than 255 bytes (Linux's `NAME_MAX`, within NTFS's 255 UTF-16 units), or a name longer than 4096 bytes (Linux's `PATH_MAX`).
   - Refusals are the same on every host, so a lock that fetches on one fetches on the other.
6. **The tree hash.** `"sha256-"` + hex of SHA-256 over `HEX  PATH\n`, one line per regular file, two spaces, sorted by the bytes of `PATH`. Empty files count, directories don't, and modes are ignored. It equals Fact 10's `sha256sum` recipe, which the spec quotes so anyone can check a tree.
7. **Limit:** an archive that unpacks to more than 1 GiB (`ARCHIVE_MAX_BYTES = 1 << 30`) is refused, a defence against a few kilobytes that inflate to gigabytes. It's listed in spec 9.4.
8. **Lock dependency lines** (spec 10.9 gets the EBNF): `NAME URL TAG CHECKSUM [via NAME{,NAME}]`, words separated by spaces and tabs, read after the optional `module` line.
   - **NAME** is a module's name (`is_module_name`). It isn't `Preload`, and it isn't the lock's own `module` name, which would make it unreachable.
   - **URL** starts with `https://` or `file://`, and is otherwise kept as written. It's checked when fetched, not when built.
   - **TAG** follows git's ref-name rules:
     - no `..`, no control characters or spaces, and none of `~^:?*[\`;
     - no `@{`, and not `@`;
     - no leading or trailing `/`, and no `//`;
     - no segment starting with `.` or ending in `.lock`.
     It may hold `/` (`release/1.0`).
   - **CHECKSUM** is `sha256-` and 64 lowercase hex digits.
   - **`via`** is kept in `Lock_Dependency.via`. Using it is #255's.
   - A name twice is an error. **(Q 6)** The lines' order isn't checked when read. `rig get` writes them sorted.
   - The messages, each `LOCK:LINE: MESSAGE`:
     - `expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…'` for the wrong number of words, a fifth word that isn't `via`, or `via` with no list;
     - `'x-y' isn't a module's name`, for the name or a `via` name;
     - `'Preload' is always rig's, so no dependency can be named so`;
     - `'shapes' is the project's own module, so no dependency can be named so`;
     - `'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs`;
     - `'a..b' isn't a tag's name`;
     - `'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits`;
     - `'json' is in rig.lock twice; it's first at line 3`;
     - `a module line comes right after 'rig.lock 1'`, for a `module` line later.
9. **Where the cache is** (`cache_directory_from`, pure, tested for both hosts on either):
   - `RIG_CACHE` comes first when it isn't empty, made absolute from the current directory.
   - **Windows:** `LOCALAPPDATA\rig\cache`, when `LOCALAPPDATA` isn't empty and is absolute.
   - **Linux:** `$XDG_CACHE_HOME/rig` when it isn't empty and is absolute (the XDG spec ignores a relative value), else `$HOME/.cache/rig` when `HOME` is absolute.
   - With none of them it fails: `there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set` on Windows, `... RIG_CACHE, XDG_CACHE_HOME and HOME aren't set` on Linux.
   - The directory is made, with its parents, only when something is installed.
10. **The cache's layout and installing a tree.**
    - A tree lives in `CACHE/sha256-HEX/`.
    - **`cache_install`:**
      1. When `CACHE/sha256-HEX` exists, it's done.
      2. Else it writes the files under `CACHE/.partial-PID-N/`, where `N` is a counter, and makes parent directories as needed.
      3. It hashes that directory back from disk (`tree_hash_directory`) and compares the result with the expected checksum. That catches what the file system did to the names.
      4. It renames the directory to `sha256-HEX`.
      5. If the rename fails and `sha256-HEX` is now a directory, another process got there first: its own partial directory is removed, and it's a success.
      6. Any failure removes the partial directory and stores nothing.
    - **Windows:** `os_rename_directory` retries `ERROR_ACCESS_DENIED` and `ERROR_SHARING_VIOLATION` for up to 2 s, as Go does (Fact 11).
    - Files are left writable. Nothing is ever pruned. A `.partial-*` directory left by a killed `rig` is never read, and the spec says it may be deleted.
11. **Finding a locked module** (`module_find`'s step 3, after `PROJECT/modules`, before rig's places):
    - The lock's line for NAME gives `CACHE/sha256-HEX/module.rig`, trusted by its directory's name. Nothing is hashed.
    - With no tree there: `'json' (v0.1.0) isn't in the cache; run rig fetch`.
    - With the tree but no `module.rig`: `'json' (v0.1.0) has no module.rig in the cache, at CACHE/sha256-HEX`.
    - With no cache directory: `'json' (v0.1.0) is in rig.lock, but ` + Decision 9's reason.
    - Each of these is at the `#import`'s string, losing the file, as "there's no module" does.
    - The lock's path joins the `looked` list, after `PROJECT/modules`, only when the lock has dependency lines.
    - `load_program` resolves the cache once, when the lock has dependency lines, into `Project.cache`, or `Project.cache_failure` with the reason. A workspace gets its build program's.
    - A cached tree's files are outside rig's places, so `#compiler` is refused there, as in a project module.
12. **`file://` URLs (Q 1).**
    - `file://` is followed by a directory, `DIR`. `%XX` escapes are decoded, and `/` separates on both hosts (`\` too on Windows).
    - A relative `DIR` is relative to the project's directory. An absolute one stays: `file:///srv/mirror/rig-json`, and on Windows `file://C:/mirror/rig-json` or `file:///C:/mirror/rig-json`.
    - The archive is `DIR/TAG.tar.gz`, so a tag with `/` is a subdirectory.
    - `rig get` writes the URL with `/` separators, and with a space as `%20`, `%` as `%25` and control bytes as `%XX`. Non-ASCII is written as UTF-8.
13. **`rig fetch [--verify]`.**
    - **The project:** the nearest `rig.lock` from the current directory up (`project_find_in`). With none: `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one`, status 1.
    - **Each line, in the lock's order:**
      - A tree already in the cache is skipped.
      - Else its archive is read, unpacked and hashed. A mismatch is `rig: error: 'greet' (v0.1.0) from file://DIR has the checksum sha256-AAA, but rig.lock says sha256-BBB; nothing was stored`.
      - Else the tree is installed, and `fetched greet v0.1.0` goes to stdout.
    - **`https://` lines** are `rig: error: 'json' (v0.1.0) is at https://…; rig can't fetch https:// URLs yet, only file:// ones` until #254.
    - **Archive errors** are `rig: error: PATH: REASON`: `rig: error: /m/rig-x/v1.tar.gz: 'rig-x-v1/link.rig' is a symbolic link; rig unpacks only files and directories`.
    - A failure doesn't stop the other lines. The status is 1 if any line failed.
    - **`--verify`** also re-hashes every tree the lock names that is in the cache, and prints `verified greet v0.1.0` for each good one. **(Q 3)** A changed tree is `rig: error: 'greet' (v0.1.0) has changed in the cache, at CACHE/sha256-…: its files' checksum is sha256-…; delete it and run rig fetch`, status 1, and the tree is left as it is.
14. **`rig get URL@TAG [as NAME]`.**
    - The word splits at its last `@`. With no `@`, or an empty tag: `rig: error: 'WORD' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`, status 1.
    - **The project:** the nearest lock from the current directory up. With none, `rig.lock` is created in the current directory: `# rig.lock: written by rig get; commit it\nrig.lock 1\n`, then the line.
    - It fetches and checks as `rig fetch` does, then installs.
    - **The name:** `as NAME`; else the archive's own `rig.lock`'s `module` line, read with `project_read_lock`, whose errors are `rig: error: PATH's rig.lock:LINE: MESSAGE`; else the URL's last segment, without a leading `rig-`.
    - **Refused, each with status 1 and nothing written:**
      - `'x-y' isn't a module's name; choose another with as NAME` (from the directory: `'my-lib', from file://…/rig-my-lib, isn't a module's name; choose one with as NAME`);
      - `'Preload' is always rig's; choose another name with as NAME`;
      - `'shapes' is this project's own module; choose another name with as NAME`;
      - `'greet' is already file://OTHER; choose another name with as NAME`;
      - **(Q 5)** `file://DIR is already in rig.lock as 'greet'; a library has one name in a project`;
      - `PATH: it has no module.rig in its top directory, so it's no Rig module`.
    - **The output, on stdout:** `added greet v0.1.0`, `updated greet v0.2.0 (was v0.1.0)`, or `greet v0.1.0 is in rig.lock already`.
    - **Writing the lock** edits it in place (`lock_set_dependency`):
      - NAME's line is replaced and loses any `via` (a direct get settles it); other lines keep theirs. Else a new line is added.
      - **Settled 6: always written sorted.** Comments, blank lines, the format line and the `module` line keep their places and bytes. The dependency lines' places are kept too, plus, for a new line, one more right after the last dependency line (else after the `module` or format line). The dependency lines, the new one included, sorted by the bytes of their names, are written into those places in order. In a sorted lock that puts a new line right before the first dependency line whose name sorts after it, with a comment above that line still above it, else after the last one. A lock whose lines were out of order (a hand edit, a merge) comes out sorted.
      - **(Q 4) Settled: aligned columns.** Every dependency line is rewritten: name, URL, tag, checksum, then `via LIST` (`via`, one space, the names joined by `,`) when the line has one, each column but the last padded with spaces to its longest entry in the lock, then two spaces. No line ends in a space. One line alone is its words two spaces apart.
      - New and rewritten lines take the file's line break (`\r\n` when its first one is).
      - The file is written to `rig.lock.partial-PID` beside it, then renamed over it (`os_replace_file`). When NAME's line is already the one asked for (`greet v0.1.0 is in rig.lock already`), nothing is written, even in a lock that isn't aligned.
    - The library's own dependency lines aren't followed: that's #255's.
15. **The runner** (Tasks 3 and 5):
    - **The cache:** at the start, `.build/tests/cache` is removed, made, and set as `RIG_CACHE`, absolute, in the runner's environment. `@CACHE@` stands for it in expectations.
    - **On Windows** `RIG_CACHE` is set with `SetEnvironmentVariableW`, as the runner's variables outside ASCII are (Fact 7), so a checkout under a non-ASCII path still works.
    - **Test archives:** each `tests/archives/LIB/TAG/` is packed by `tests/archive_writer.cpp` into `.build/tests/archives/LIB/TAG.tar.gz`. Each holds a pax global header with `comment=` and 40 zeros, a top directory `LIB-TAG/`, directory entries, and the files in byte order, gzip with stored blocks. The writer also makes the bad archives (Task 5).
    - **Projects:** a project with a `fetch.out` is fetched before its programs run. `RIG fetch` runs in it, and must exit 0 and print exactly `NAME/fetch.out`. A project without one isn't fetched: `modules_before_lock` (Task 3) locks a tree on purpose that no archive holds, and every project shares the one cache, so a second project fetching a library a first one fetched would print nothing.
    - **The commands' cases** run in `.build/tests/lock/CASE/`, each with its own `RIG_CACHE` (`CASE/cache`), restored after.
16. **The spec.**
    - **A new 10.9, "Libraries: rig.lock, the cache and the checksum":** the lock's format and EBNF, the cache's place and layout, the checksum with its `sha256sum` recipe, the archive rules, `file://` URLs, offline builds, and what `rig fetch` and `rig get` do.
    - **2.14:** "Finding a module" gains step 3, and "A module's file" covers cached trees.
    - **10.1:** the two commands in the usage and a paragraph each, "The project" refers to 10.9 for the dependency lines, and the exit statuses gain the new cases.
    - **9.3:** the messages. **9.4:** 1 GiB.

## Review Focus

1. **Hostile archives.**
   - Truncated or bit-flipped gzip, deflate or tar must give an error, never a crash or a read out of bounds.
   - Entries that try to escape must be refused before anything is written: `..`, `/abs`, `C:x`, `a\..\..\x`, which Windows reads with `\` as a separator.
   - Duplicates and case twins must never give a tree whose disk hash differs from the lock's.
   - Tests: Task 1's `inflate_survives_damage`, Task 2's `tar_refusals`, Task 4's `cache_install_checks_what_it_wrote`.
2. **Concurrency and interruption.**
   - Two `rig fetch` at once, a `rig build` during a fetch, a killed fetch that leaves `.partial-*`, and a scanner holding a file during the rename must never leave a half tree under a `sha256-*` name.
   - Tests: Task 4's `cache_install_when_another_got_there_first` and `cache_install_leaves_nothing_on_failure`.
3. **Locks edited by hand or merged.**
   - A lock with CRLF, a BOM, comments between dependency lines, lines out of order, trailing spaces, or a name twice after a merge.
   - `rig get` keeps everything it doesn't own, byte for byte: all but the dependency lines, which it sorts and aligns (Decision 14).
   - Tests: Task 3's `lock_dependency_lines` and `project_lock_dependency_mistakes`, Task 6's `lock_set_dependency_sorts_and_aligns` and `lock_set_dependency_keeps_the_rest`.
4. **Paths with spaces and non-ASCII** (`C:\Users\João Silva\…`), in `RIG_CACHE`, `LOCALAPPDATA`, the project and a `file://` DIR.
   - `rig fetch`, `rig get` and `rig build` must all work, and the lock line stays one line of words.
   - Tests: Task 3's `cache_directory_rules`, Task 5's `fetch_from_a_directory_with_a_space`, Task 6's `file_url_written`.
5. **The lookup order and its fallbacks.**
   - The cases: one name as a project module, a lock dependency and a rig module; a lock dependency named `Basic`, which takes rig's place; a cached module that itself imports Basic; a workspace using its build program's lock; a lock with dependencies but no cache directory, whose program never imports them and builds.
   - Tests: Task 3's `module_find_through_lock`, `tests/projects/modules_before_lock`, Task 5's `tests/projects/locked`.

---

### Task 1: SHA-256, CRC-32, and gzip with Rig's own inflate

**Spec sections:** none yet. The checksum and the archive rules are written with the behaviour that uses them (Tasks 3 and 5).

**Files:**
- Modify: `src/base.h`, `src/base.cpp` (after `md5`); `src/all.cpp` (`archive.cpp` after the host's `os_*.cpp`); `tests/unit/unit.cpp` (the list).
- Create: `src/archive.h`, `src/archive.cpp`, `tests/archive_writer.cpp` (test-only, included by `tests/unit/unit.cpp` as `"../archive_writer.cpp"` and, from Task 5, `tests/runner.cpp`; it uses only `common` and `base`, `crc32` among them, since the runner has nothing else), `tests/unit/test_archive.cpp`.
- Test: `tests/unit/test_base.cpp`, `tests/unit/test_archive.cpp`.

**Interfaces:**
- Produces:
```cpp
// base.h
void sha256(String bytes, u8 out[32]);          // FIPS 180-4; printed from out[0], what sha256sum shows
u32 crc32(String bytes, u32 crc = 0);           // gzip's CRC-32 (reflected 0xEDB88320), continuing from `crc`
String hex_lower(Arena *a, const u8 *bytes, s64 count);
// archive.h
const u64 ARCHIVE_MAX_BYTES = 1ull << 30;       // what an archive may unpack to (spec 9.4)
// Raw deflate `in` (RFC 1951) appended to *out, at most `limit` bytes in all; *used: the bytes of `in` it took.
// False with *why a fixed sentence ("a back-reference reaches before the start", ...).
bool inflate(String in, s64 *used, u64 limit, Array<u8> *out, const char **why);
// The bytes of gzip file `bytes` (RFC 1952), its members one after another, in the arena; false with *why,
// a sentence without the file's name: "it isn't gzip-compressed", "it's cut short",
// "its compressed data is damaged: WHY", "its CRC-32 doesn't match what it unpacks to",
// "it unpacks to more than 1 GiB, which rig doesn't unpack".
bool gzip_unpack(Arena *a, String bytes, u64 limit, String *out, String *why);
// tests/archive_writer.cpp
String deflate_stored(Arena *a, String data);   // stored blocks of at most 65535 bytes, the last final
String gzip_wrap(Arena *a, String deflated, String data, u8 flags);  // header (with FEXTRA/FNAME/FCOMMENT/FHCRC as
                                                                     // `flags` asks), the data, CRC-32 and ISIZE
```

- [ ] **Step 1: Make the `git archive` fixture.** In WSL's `~/rig-scratch`, run `git init`, then:
  - write `module.rig` (`x :: 1;\n`), an empty `empty.rig`, and `src/b.rig` (`y :: 2;\n`, `chmod +x`);
  - write `src/` + 110 `n` + `/long.rig` (`z :: 3;\n`), and `src/deep/` + 95 `p` + `/prefixed.rig` (`w :: 4;\n`);
  - commit with `GIT_AUTHOR_DATE=2026-11-30T00:00:00Z GIT_COMMITTER_DATE=2026-11-30T00:00:00Z git commit` (each variable its own assignment; give the scratch repository a `user.name` and `user.email` first, which only change the commit id in the global header), tag `v1.0.0`, and run `git archive --format=tar.gz --prefix=rig-fixture-v1.0.0/ v1.0.0`.

  That gives about 490 bytes (489 or 490: the commit id in the global header changes how it compresses), 10240 unpacked, holding a pax global header, a pax `path` header (the `src/nnn…/` directory entry's, Fact 9), a ustar `prefix` (both long files'), and a dynamic first block. Embed it in `test_archive.cpp` as `GIT_FIXTURE[]`, with this recipe in a comment.
- [ ] **Step 2: Write the failing tests.**
  - `test_base.cpp`:
    - `sha256_matches_fips_180_4`: Fact 10's vectors, the boundary lengths in full:
      - 55 `a` → `9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318`;
      - 56 → `b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a`;
      - 63 → `7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34`;
      - 64 → `ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb`;
      - 65 → `635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0`.
    - `crc32_check_values`: `crc32("123456789") == 0xcbf43926`, `crc32("abc") == 0x352441c2`, `crc32("456789", crc32("123")) == 0xcbf43926`, and `crc32("") == 0`.
  - `test_archive.cpp`:
    - `inflate_blocks`: each Fact 10 vector gives its text, with `used` equal to the vector's length.
    - `inflate_refusals`: `030200`, `07`, a stored block with a wrong `NLEN` (`011800e8ff…`), and every proper prefix of each good vector each give `false` and a non-empty `why`.
    - `inflate_limit`: the banana vector with `limit` 10 is refused.
    - `gzip_reads_git_archive`: `GIT_FIXTURE` unpacks to 10240 bytes, whose first header's name is `pax_global_header`.
    - `gzip_header_fields`: `gzip_wrap` with each of FEXTRA, FNAME, FCOMMENT and FHCRC, and all four, round-trips `"some text\n"`. A wrong FHCRC, `CM` = 7, a reserved flag, and a changed CRC-32 or `ISIZE` each give their message. Two members give the concatenation. A member followed by `"xyz"` is refused.
    - `inflate_survives_damage`: every prefix of `GIT_FIXTURE`, and the fixture with each byte in turn XOR `0x01`, `0x80` and `0xFF`, gives an error or (for a few flips) bytes whose CRC-32 check fails. It never crashes or trips an assert, in the debug build.
- [ ] **Step 3: Run them to see them fail.** Run `bin\unit-tests.exe sha256`, `bin\unit-tests.exe crc32` and `bin\unit-tests.exe inflate`. Expected: compile errors, since `sha256` and `inflate` are undeclared, and no `crc32` takes a `String` (the stubs' zlib one is declared, Fact 5).
- [ ] **Step 4: Implement** Decisions 2, 3 and 7. The output grows in an `Array<u8>` (heap) and is copied into the arena once.
- [ ] **Step 5: Run the tests** on both hosts' full commands. Expected: all pass.
- [ ] **Step 6: Commit.** `git commit -m "Add SHA-256, CRC-32 and a gzip reader with Rig's own inflate"`, then push and open the draft PR.

### Task 2: Reading tar, the entry rules, and the tree hash

**Spec sections:** none yet (Task 5 writes them with `rig fetch`).

**Files:**
- Modify: `src/archive.h`, `src/archive.cpp`, `tests/archive_writer.cpp`.
- Test: `tests/unit/test_archive.cpp`.

**Interfaces:**
- Consumes: Task 1's `gzip_unpack`, `sha256` and `hex_lower`.
- Produces:
```cpp
// archive.h
struct Archive_File {
    String path;  // below the top directory, '/'-separated, no empty, '.' or '..' segment (Decision 5)
    String data;
};
// The regular files of tar archive `tar`, the top directory removed, in the archive's order (Decisions 4, 5);
// false with *why, a sentence naming the entry as the archive names it. Strings in the arena.
bool tar_files(Arena *a, String tar, Array<Archive_File> *files, String *why);
// gzip_unpack (ARCHIVE_MAX_BYTES), then tar_files.
bool archive_files(Arena *a, String bytes, Array<Archive_File> *files, String *why);
// "sha256-" and 64 lowercase hex digits (Decision 6): the files sorted by path's bytes (a copy is sorted).
String tree_hash(Arena *a, Array<Archive_File> files);
// tests/archive_writer.cpp
struct Tar_Entry { String name; char type; String data; String link; bool gnu; };  // gnu: GNU magic, 'L' long names;
                                                                                  // else ustar, pax 'x' past 100 bytes
String tar_build(Arena *a, Array<Tar_Entry> entries, String global_comment);  // global_comment: a 'g' header first
                                                                             // when not empty; two zero blocks last
String tar_gz(Arena *a, Array<Tar_Entry> entries, String global_comment);    // tar_build, deflate_stored, gzip_wrap
```

- [ ] **Step 1: Write the failing tests** in `test_archive.cpp`:
  - `tree_hash_vector`: Fact 10's three files, in any order, give `sha256-7a97f02e5e505e45632ffbe5b0a162bb767d91ebb06b9af935efe0c8abc0d0ad`. No files give `sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`. Files `B.rig` and `a.rig` hash in that order (bytes, not locale).
  - `tar_reads_git_archive`: `archive_files(GIT_FIXTURE)` gives exactly five files:
    - `empty.rig` (0 bytes);
    - `module.rig`;
    - `src/b.rig`;
    - `src/nnn…/long.rig` and `src/deep/ppp…/prefixed.rig`, paths of 123 and 117 bytes, each from the ustar prefix.

    The `src/nnn…/` directory's name comes from its pax `path` header: read without it, that entry would be `HASH.data`, a second top directory, and refused.

    Its `tree_hash` is `sha256-1062065e84fbab43e48e9713ca4b2a7168fce51521778a7666c89e76bb346add`.
  - `tar_formats`, built with the writer:
    - GNU magic with an `L` long name;
    - a pax header with `path` and `mtime` records (bsdtar's);
    - a `./`-topped archive (`./`, `./module.rig`, `./src/x.rig`), which gives `module.rig` and `src/x.rig`;
    - a V7 directory (type `0`, name ending `/`), which is no file;
    - an empty directory, which isn't listed;
    - a pax `size` that overrides the header's;
    - an archive ending at a block boundary with no zero blocks, read fully;
    - `a/./b//c.rig` read as `b/c.rig` (top `a`).
  - `tar_refusals`, each exactly the `*why` shown. Entry names are as written; the top is `t/`.
    - `'t/l.rig' is a symbolic link; rig unpacks only files and directories`, and likewise `a hard link`, `a device` (types 3 and 4) and `a pipe`;
    - `'t/s' is an entry of type 'S'; rig unpacks only files and directories`;
    - `'/etc/x' is an absolute path`;
    - `'t/../x.rig' reaches outside the archive with '..'`;
    - `'README.md' is outside the archive's top directory; rig takes archives whose files are all in one directory, as a tag's archive is`;
    - `'t/a.rig' and 'u/b.rig' are in two top directories; rig takes archives whose files are all in one directory, as a tag's archive is`;
    - `'t/a.rig' is in the archive twice`;
    - `'t/a' is both a file and a directory`;
    - (Q 2) `'t/a\b.rig' holds a backslash, which Windows takes for a separator`;
    - `'t/x:y.rig' has a name Windows can't hold`, and so do `t/CON.rig`, `t/aux`, `t/x.` and `t/x ` (each its own name);
    - `'t/new\nline' has a name Windows can't hold` (the name shown with `\n` written as `\n`, as `load_shown_name` shows `\0`);
    - `'t/A.rig' and 't/a.rig' differ only in case`;
    - `'t/\xff.rig' isn't UTF-8` (the byte shown as `\xff`);
    - a name past 4096 bytes: `'NAME...' is a path longer than 4096 bytes, which rig doesn't unpack`, its first 100 bytes shown;
    - a header with a wrong checksum: `the header of 't/a.rig' has a wrong checksum`;
    - data cut inside an entry: `it's cut short, in 't/a.rig'`;
    - 512 bytes of `x`: `it isn't a tar archive`;
    - a base-256 size: `'t/a.rig' is larger than rig unpacks`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe tar_` and `bin\unit-tests.exe tree_hash`. Expected: compile errors, since `tar_files` is undeclared.
- [ ] **Step 3: Implement** Decisions 4 to 6. Duplicates and case twins are found by sorting a copy of the paths, case-folded for the second check. A file-and-directory clash is a path that is a prefix of another followed by `/`, among files and directories both.
- [ ] **Step 4: Run the tests** on both hosts' full commands. Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "Read tar archives, refuse unsafe entries, and hash file trees"`, then push.

### Task 3: The lock's dependencies, the cache's place, and offline builds

**Spec sections:**
- 2.14 "Finding a module": five places, with step 3 the lock's dependencies in the cache (Decision 11). "A module's file": cached trees are named by their absolute paths in the cache, and `#compiler` is refused there.
- 10.1:
  - "The project": the bullet at `:5589` becomes "The lines after those are the project's dependencies (section 10.9)."
  - The exit statuses gain "has an `#import` of a locked library that isn't in the cache".
- New 10.9 (first part):
  - the lock's dependency lines, with their EBNF and Decision 8's messages, and the design's example lock;
  - the cache's place (Decision 9) and layout (Decision 10's `sha256-HEX`);
  - offline builds: a build reads only the source, `PROJECT/modules`, `rig.lock` and the cache, and trusts a tree by its name;
  - a `rig error` example:
    ```rig file=rig.lock
    rig.lock 1
    json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f
    ```
    (written as `rig get` writes a line, Decision 14)
    ```rig error
    #import "json";

    main :: () {}
    ```
    with output
    ```text
    example.rig:1:9: error: 'json' (v0.1.0) isn't in the cache; run rig fetch
        #import "json";
                ^
    ```
- 9.3: the new messages.

**Files:**
- Modify: `src/load.h`, `src/load.cpp`, `src/os.h`, `src/os_windows.cpp`, `src/os_linux.cpp`, `src/all.cpp`, `tests/runner.cpp`, `CONTRIBUTING.md` (`RIG_CACHE` and `@CACHE@`), `tests/unit/test_load.cpp` (Fact 2), `tests/unit/unit.cpp`.
- Create:
  - `src/cache.h` and `src/cache.cpp`, `tests/unit/test_cache.cpp`;
  - `tests/projects/not_fetched/`:
    - `rig.lock`: `rig.lock 1\njson https://github.com/WoozChucky/rig-json v0.1.0 sha256-` + `0f` 32 times (64 hex digits);
    - `errors/import_not_fetched.rig` with its `.err`;
    - `errors/import_unknown.rig` with its `.err`;
  - `tests/projects/modules_before_lock/`:
    - `rig.lock`: `rig.lock 1\ngreet https://github.com/WoozChucky/rig-greet v0.1.0 sha256-` + `0f` 32 times, a tree no archive holds. It has no `fetch.out`, so the runner never fetches it (Decision 15), and a lookup that wrongly tried the lock before `modules/` would fail with "isn't in the cache";
    - `modules/greet/module.rig`;
    - `tests/uses_project_greet.rig` with its `.out`;
  - `tests/projects/bad_dependency/`: `rig.lock` (`rig.lock 1\njson https://x v1 sha256-AB\n`), and `errors/any.rig` with its `.err`.

**Interfaces:**
- Consumes: #252's `Project`, `project_find`, `project_read_lock` and `module_find`.
- Produces:
```cpp
// load.h
struct Lock_Dependency {
    String name, url, tag, checksum;  // checksum: "sha256-" + 64 lowercase hex digits
    Array<String> via;                // empty for a direct dependency (#255 uses it)
    s64 line;                         // its line in the lock, from 1
};
// Project gains:
//   Array<Lock_Dependency> dependencies;  // in the lock's order
//   String cache;          // the cache directory, absolute; set by load_program when there are dependencies
//   String cache_failure;  // why there's none, when cache is empty and there are dependencies
// The project of a command run in `directory` (rig get, rig fetch): as project_find, from there.
bool project_find_in(Arena *a, String directory, Project *project, String *why);
// Whether `tag` is a tag's name (Decision 8).
bool lock_tag_is_valid(String tag);
// module_find gains a last parameter, String *why: set, with {} returned, when the lock names NAME but its tree
// can't be used (Decision 11's three messages); the caller says *why in place of "there's no module".
// Load_Options gains: String cache;  // tests: the cache directory to use; empty: cache_directory()
// cache.h
bool cache_directory_from(Arena *a, bool windows, String current_directory, String rig_cache, String local_app_data,
                          String xdg_cache_home, String home, String *directory, String *why);
bool cache_directory(Arena *a, String *directory, String *why);  // the environment's, through os_environment
String cache_tree_path(Arena *a, String cache, String checksum);  // CACHE, the host's separator, checksum
// os.h
bool os_environment(Arena *a, String name, String *value);  // false when unset; UTF-8 on both hosts
```

- [ ] **Step 1: Write the failing unit tests.**
  - `test_load.cpp`:
    - `project_lock_module_line` loses its two `#253` cases to the next test.
    - `lock_dependency_lines`: with `BOM`, CRLF, tabs and a comment between them, `rig.lock 1\nmodule app\njson https://github.com/WoozChucky/rig-json v0.1.0 sha256-<64 hex>\nutf8 file://../mirror/rig-utf8 release/1.2 sha256-<64 hex> via json,app2\n` gives two dependencies. Their fields are exact, the second's `via` is `json` and `app2`, and the `line`s are 3 and 4. Lines out of order are read as they are (Q 6).
    - `project_lock_dependency_mistakes`: each of Decision 8's messages, exactly, as `LOCK:LINE: …`, the old `json a` and `module` cases among them.
    - `module_find_through_lock`: a project whose lock has dependencies `util`, `Basic` and `gone`, and whose `Project.cache` holds `sha256-A/module.rig` for `util` and `sha256-B/module.rig` for `Basic`. `PROJECT/modules/util` exists too.
      - `util` → `PROJECT/modules/util/module.rig` (step 2 first);
      - `Basic` → `CACHE/sha256-B/module.rig`, before the places;
      - `gone` → `{}`, with `why` = `'gone' (v1) isn't in the cache; run rig fetch`;
      - a tree with no `module.rig` → Decision 11's message;
      - `Nope` → `{}`, with `looked` = `PROJECT/modules`, `PROJECT/rig.lock`, place 1 and place 2;
      - `Project.cache` empty with `cache_failure` set → `'Basic' (v1) is in rig.lock, but there's no cache directory: …` (not `util`, which `PROJECT/modules` still gives first), while `Nope` is still "there's no module".
    - `workspace_keeps_the_lock`: `Load_Options.project` with dependencies reaches a cached module from a workspace main file elsewhere.
  - `test_cache.cpp`, `cache_directory_rules`:
    - **Windows** (`windows` true): `RIG_CACHE` = `x\c` from `C:\w` → `C:\w\x\c`; LOCALAPPDATA `C:\Users\João Silva\AppData\Local` → `…\Local\rig\cache`; LOCALAPPDATA relative or empty, with no `RIG_CACHE` → `there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set`.
    - **Linux** (`windows` false): XDG `/x` → `/x/rig`; XDG `rel` and HOME `/home/me` → `/home/me/.cache/rig`; nothing → `… RIG_CACHE, XDG_CACHE_HOME and HOME aren't set`.
    - `cache_tree_path` joins with the host's separator.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe lock_dependency` and `bin\unit-tests.exe cache_directory`. Expected: compile errors, since `Lock_Dependency` is undeclared.
- [ ] **Step 3: Implement** Decisions 8, 9 and 11.
  - `project_read_lock` reads every line, and `project_find` calls `project_find_in`.
  - `load_program` sets `cache` and `cache_failure` before it fills `*options->project_found` (`:882`, Fact 1), and copies `dependencies`, `cache` and `cache_failure` for a workspace (`:873-877`).
  - `module_find`'s new `why` reaches its three callers (Fact 1): `load_target` says it in place of `no_module_message`; `module_loaded` and `add_preload` pass one and ignore it (Preload is never looked for in the lock).
  - `os_environment` uses `GetEnvironmentVariableW` on Windows (UTF-16 to UTF-8) and `getenv` on Linux.
- [ ] **Step 4: The runner and the end-to-end tests.**
  - The runner: Decision 15's `RIG_CACHE` and `@CACHE@`, documented in its header and in `CONTRIBUTING.md`.
  - `tests/projects/not_fetched`:
    - `import_not_fetched.rig` is `#import "json";\n\nmain :: () {}\n`, and its `.err` is `tests/projects/not_fetched/errors/import_not_fetched.rig:1:9: error: 'json' (v0.1.0) isn't in the cache; run rig fetch`, then the line and caret. (The main file is named as the runner passes it, relative, as in `tests/errors`; `@PROJECT@` stands only for the absolute paths rig makes.)
    - `import_unknown.rig` imports `nope`, written as `import_not_fetched.rig` is: `tests/projects/not_fetched/errors/import_unknown.rig:1:9: error: there's no module 'nope' (looked in @PROJECT@/modules, @PROJECT@/rig.lock, @BIN_MODULES@ and @MODULES@)`.
  - `modules_before_lock`: `module.rig` declares `#import "Basic"; greet :: () { print_line("the project's own greet"); }`, and the test prints that line, compiled, interpreted and checked, with an empty cache.
  - `bad_dependency/errors/any.err`: `rig: error: @PROJECT@/rig.lock:2: 'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits`.
- [ ] **Step 5: Write the spec, then run the tests.** Write the sections above and add the `## Changed` entries. Then run both hosts' full commands. Expected: everything passes, the spec example included, and #252's project tests are unchanged.
- [ ] **Step 6: Commit.** `git commit -m "Read rig.lock's dependencies and find locked modules in the cache"`, then push.

### Task 4: Installing a checked tree in the cache

**Spec sections:** 10.9's layout paragraph gains the temporary directory, the check from disk, the rename, the concurrent case, and the `.partial-*` leftovers (Decision 10).

**Files:**
- Modify: `src/os.h`, `src/os_windows.cpp`, `src/os_linux.cpp`, `src/cache.h`, `src/cache.cpp`, `tests/unit/test_os.cpp`.
- Test: `tests/unit/test_cache.cpp`.

**Interfaces:**
- Consumes: Task 2's `Archive_File` and `tree_hash`, and Task 3's `cache_tree_path`.
- Produces:
```cpp
// os.h
enum File_Kind { FILE_KIND_NONE, FILE_KIND_FILE, FILE_KIND_DIRECTORY, FILE_KIND_LINK, FILE_KIND_OTHER };
File_Kind os_file_kind(String path);              // the entry itself, never following a link (lstat; Windows: a
                                                  // reparse point is a link)
bool os_make_directories(String path);            // with its parents; true when it exists already
bool os_rename_directory(String from, String to); // false when `to` exists; Windows retries Fact 11's errors 2 s
bool os_replace_file(String from, String to);     // MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH); rename(2)
bool os_remove_tree(String path);                 // removes links as links, never what they point at
u64 os_process_id();
// cache.h
// The tree `files` installed as CACHE/checksum (Decision 10): true when it's there, now or already; false with
// *why ("cannot write 'PATH': ...", or "what was written has the checksum sha256-X, not sha256-Y"), nothing left.
bool cache_install(Arena *a, String cache, String checksum, Array<Archive_File> files, String *why);
// The tree hash of `directory`'s regular files, read from disk; false with *why for a link or anything else that
// isn't a file or a directory ("'PATH' in the cache is a link").
bool tree_hash_directory(Arena *a, String directory, String *checksum, String *why);
```

- [ ] **Step 1: Write the failing tests.**
  - `test_os.cpp`:
    - `os_rename_directory_refuses_an_existing_one`: the target is non-empty on both hosts. On Linux an *empty* target is refused too, through `renameat2(RENAME_NOREPLACE)`, falling back to a check and `rename` where it's unsupported (`EINVAL`).
    - `os_remove_tree_keeps_what_links_reach`, on Linux with a symbolic link, and on Windows with a junction made by `cmd /c mklink /J` through `os_run` (`mklink` is a `cmd` built-in).
    - `os_file_kind_of_each`.
    - `os_make_directories_makes_parents`.
  - `test_cache.cpp`:
    - `cache_install_writes_the_tree`: Fact 10's three files with their checksum give `CACHE/sha256-7a97…/module.rig`, `a/b.rig` and `a/empty.rig`, byte for byte. No `.partial-*` is left, and `tree_hash_directory` of it gives the checksum back.
    - `cache_install_when_another_got_there_first`: with the target already made, it returns true, leaves the target alone, and leaves no `.partial-*`.
    - `cache_install_leaves_nothing_on_failure`: a wrong expected checksum gives `what was written has the checksum sha256-7a97…, not sha256-<given>`, no target, and no `.partial-*`.
    - `cache_install_checks_what_it_wrote`: with a file in a partial directory changed between writing and hashing (through a test hook, `cache_install_after_write`, a function pointer that is null in rig), install fails.
    - `tree_hash_directory_refuses_links` (Linux; on Windows a junction): `'PATH' in the cache is a link`.
    - A path with a space and `ã` in `CACHE` works.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe cache_install` and `bin\unit-tests.exe os_rename`. Expected: compile errors.
- [ ] **Step 3: Implement** Decision 10 and the `os_` functions.
- [ ] **Step 4: Write the spec, then run the tests.** Run both hosts' full commands. Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "Install checked trees in the cache, atomically"`, then push.

### Task 5: `rig fetch`, from `file://` archives

**Spec sections:**
- 10.1:
  - the usage gains `rig fetch [--verify]`, after `rig check`;
  - a paragraph says what it does (Decision 13), with its output;
  - the exit statuses gain `rig fetch`'s: 1 for a dependency it couldn't fetch or verify, or no lock; 2 for anything but one `--verify`.
- 10.9:
  - the archive rules (Decisions 3 to 5, 7) and the checksum (Decision 6, with Fact 10's `sha256sum` recipe and its Go `h1` kinship);
  - `file://` URLs (Decision 12) as tests and mirrors;
  - fetching, checking and `--verify`.
- 9.3: the messages. 9.4: the 1 GiB limit.

**Files:**
- Create:
  - `src/package.h` and `src/package.cpp`;
  - `tests/unit/test_package.cpp`;
  - `tests/archives/greetings/v0.1.0/` and `v0.2.0/`, and `tests/archives/rig-shout/v1.0.0/`, below;
  - `tests/projects/locked/`:
    - `rig.lock`: `rig.lock 1\ngreet file://../../../.build/tests/archives/greetings v0.1.0 sha256-3dc7270068fdf89687db5b3d04e6dfefbd1c3e175f57fec3f4a50ab216e09595\n`;
    - `fetch.out`: `fetched greet v0.1.0`;
    - `tests/uses_greet.rig` with its `.out` and `.build.out`;
    - `errors/hidden_name.rig` with its `.err`.
- Modify: `src/main.cpp`, `src/all.cpp`, `tests/runner.cpp` (`#include "archive_writer.cpp"`, Decision 15's archives and fetching, the fetch cases, new `COMMAND_CASES`), `tests/unit/unit.cpp`, `CONTRIBUTING.md`.

**The test libraries,** byte for byte, LF:
- `greetings/v0.1.0/`:
  - `module.rig`: `#import "Basic";\n#load "words.rig";\n\ngreet :: (name: string) {\n    print_string(salutation());\n    print_line(name);\n}\n`;
  - `words.rig`: `#scope_module\nsalutation :: () -> string { return "Hello, "; }\n`;
  - `rig.lock`: `rig.lock 1\nmodule greet\n`.
- `greetings/v0.2.0/`: the same, but `"Hi, "` for `"Hello, "`.
- `rig-shout/v1.0.0/module.rig`: `#import "Basic";\n\nshout :: (text: string) {\n    print_string(text);\n    print_line("!");\n}\n`, with no lock.

Their checksums are Fact 10's. A changed byte changes them: recompute with the `sha256sum` recipe and update every place that pins one.

**Interfaces:**
- Consumes: Task 2's `archive_files`, Task 3's `project_find_in` and `Lock_Dependency`, and Task 4's `cache_install` and `tree_hash_directory`.
- Produces:
```cpp
// package.h
// The archive a file:// URL names for `tag`, absolute (Decision 12); false with *why.
bool file_url_archive(Arena *a, String project_directory, String url, String tag, String *archive, String *why);
// The files of url@tag, unpacked and checked by archive_files; *source is what messages name it by (the
// archive's path for file://). The one place #254 adds https behind.
bool fetch_files(Arena *a, String project_directory, String url, String tag, Array<Archive_File> *files,
                 String *source, String *why);
int command_fetch(Arena *a, Array<String> words, void (*print_usage)());
```

- [ ] **Step 1: Write the failing unit test** `file_url_archive_rules` (`test_package.cpp`):
  - `file://archives/rig-json` + `v1` from project `P` → `P/archives/rig-json/v1.tar.gz`;
  - `file:///srv/m` → `/srv/m/v1.tar.gz` (Linux);
  - `file://C:/m` and `file:///C:/m` → `C:\m\v1.tar.gz` (Windows);
  - `file://a%20b/c%25d` → `P/a b/c%d/…`;
  - tag `release/1.0` → `…/release/1.0.tar.gz`;
  - `%2` and `%zz` → `'file://x%2' has a bad escape`.
- [ ] **Step 2: Run it to see it fail.** Run `bin\unit-tests.exe file_url`. Expected: compile error.
- [ ] **Step 3: Implement** `package.cpp`, Decisions 12 and 13. Add `rig fetch` to `main.cpp`'s dispatch and to the usage (and to `CONTRIBUTING.md`'s copy, Fact 4), after `rig check`:
  ```
  usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--quiet] [--link FILE]...
         rig check FILE.rig [--stdin | --stdin-for FILE.rig]
         rig fetch [--verify]
         rig version [--verbose]
  ```
- [ ] **Step 4: The runner and the end-to-end tests.**
  - **Archives:** Decision 15's generation, before any test. The bad ones go in `.build/tests/archives/bad/NAME.tar.gz`, one per Task 2 refusal of an entry, plus `no_module` (a tree without `module.rig`, for Task 6). `.build/tests/archives/greetings-tampered/v0.1.0.tar.gz` is v0.1.0 with `"Howdy, "`.
  - **Projects:** fetching before a project's programs (Decision 15).
  - `tests/projects/locked/tests/uses_greet.rig` is `#import "greet";\n\n#run { greet("while compiling"); }\n\nmain :: () {\n    greet("lock");\n}\n`. Its `.build.out` is `Hello, while compiling`, and its `.out` is `Hello, lock`. It's interpreted too, its output the two lines.
  - `errors/hidden_name.rig` is `G :: #import "greet";\n\nmain :: () {\n    G.salutation();\n}\n`. Its `.err` is `tests/projects/locked/errors/hidden_name.rig:4:7: error: 'salutation' isn't one of greet's public names; it's #scope_module, at @CACHE@/sha256-3dc7…09595/words.rig:2:1`, then the line and the caret at `salutation`. `@CACHE@` is a fourth place of `with_module_placeholders` (`:469`), so on Windows the rest of the path's `\` become `/` as after the others.
  - **The fetch cases,** each `report`ed by name:
    - `fetch_fills_the_cache`: a lock with `greet` (`file://ARCH/greetings`, absolute) and `shout`, and an empty cache.
      - `rig build` fails with `import_not_fetched`'s message.
      - `rig fetch` prints `fetched greet v0.1.0\nfetched shout v1.0.0\n` and exits 0, leaving the two `sha256-*` directories and no `.partial-*`.
      - `rig build` then runs, and a second `rig fetch` prints nothing.
    - `fetch_from_a_subdirectory`: `rig fetch` from `app/sub` finds `app/rig.lock`, with `file://../mirror/greetings` relative to `app`.
    - `fetch_from_a_directory_with_a_space`: the mirror is `mirror dir é/greetings`, written `file://…/mirror%20dir%20é/greetings`, and `RIG_CACHE` has a space too.
    - `fetch_checksum_mismatch`: a lock line pointing at `greetings-tampered` with v0.1.0's checksum gives exactly `rig: error: 'greet' (v0.1.0) from file://ARCH/greetings-tampered has the checksum sha256-<tampered>, but rig.lock says sha256-3dc7…09595; nothing was stored`. It exits 1, and the cache holds no `sha256-*` and no `.partial-*`.
    - `fetch_refuses_bad_archives`: one lock with a line per bad archive (`bad_link file://ARCH/bad link sha256-0f…`, and so on) gives each refusal, in lock order, as `rig: error: ARCH/bad/link.tar.gz: 'bad-link/l.rig' is a symbolic link; …`. It exits 1 with nothing stored.
    - `fetch_missing_archive`: `rig: error: 'greet' (v9): cannot read 'ARCH/greetings/v9.tar.gz': @NO_SUCH_FILE@`.
    - In these messages an archive's path is `file_url_archive`'s, absolute with the host's separators (`C:\m\v1.tar.gz`, Step 1), so on Windows the cases expect `ARCH\bad\link.tar.gz` and `ARCH\greetings\v9.tar.gz`, ARCH there with `\` too. A URL (`from file://ARCH/greetings-tampered`) is as the lock writes it, with `/`.
    - `fetch_https_not_yet`: a lock with `json https://github.com/WoozChucky/rig-json v0.1.0 …` and `greet` prints `fetched greet v0.1.0`, then the https message on stderr, and exits 1.
    - `fetch_without_a_lock`: `rig: error: there's no rig.lock in 'DIR' or above it; rig get makes one`, exit 1.
    - `fetch_verify`:
      1. On a fresh fetch, `rig fetch --verify` prints `verified greet v0.1.0`.
      2. With `words.rig` in the cache edited to `"Yo, "`, `rig build` prints `Yo, lock`: trusted by name.
      3. `rig fetch --verify` then gives Decision 13's changed-tree message, exits 1, and leaves the tree as it is (Q 3).
  - **`COMMAND_CASES`:** `rig fetch extra`, `rig fetch --verify --verify` and `rig fetch --frob` each exit 2 with the usage.
- [ ] **Step 5: Write the spec, then run the tests.** Write the sections above, `CONTRIBUTING.md`'s `tests/archives`, fetch-before-projects and lock-case rules, and the `## Changed` entry. Then run both hosts' full commands. Expected: everything passes.
- [ ] **Step 6: Commit.** `git commit -m "Add rig fetch, from file:// archives, and rig fetch --verify"`, then push.

### Task 6: `rig get`, editing `rig.lock`, and the docs

**Spec sections:**
- 10.1: the usage gains `rig get URL@TAG [as NAME]` before `rig fetch`, and a paragraph says what it does (Decision 14). The exit statuses gain its 1s, and its 2s for a missing URL, `as` without a name, or a word after the name.
- 10.9: naming a library, refusals, and editing the lock in place: sorted, in aligned columns (Decision 14).
- 9.3: the messages.

**Files:**
- Modify: `src/package.h`, `src/package.cpp`, `src/main.cpp`, `tests/runner.cpp`, `site/features.md`, `CONTRIBUTING.md`, `docs/rig-spec.md`.
- Test: `tests/unit/test_package.cpp`.

**Interfaces:**
- Consumes: Task 5's `fetch_files` and `file_url_archive`, Task 3's `project_read_lock` and `lock_tag_is_valid`, and Task 4's `cache_install`.
- Produces:
```cpp
// package.h
// Lock text `text`, a lock project_read_lock accepts, with `dependency`'s line set (Decision 14): NAME's replaced,
// or a new one added; the dependency lines sorted into their places and aligned in columns, everything else kept
// byte for byte. A text without a format line is a new lock (its header, then the line).
String lock_set_dependency(Arena *a, String text, const Lock_Dependency *dependency);
// `url` as the lock keeps it (Decision 12): '/' separators, %20, %25, %XX for control bytes.
String file_url_written(Arena *a, String url);
// The name rig get gives url's library: its own lock's module line among `files`, else the URL's last segment
// without "rig-"; false with *why (a library lock that isn't right, "SOURCE's rig.lock:LINE: MESSAGE", or a name
// that isn't a module's). `source` is what messages name the archive by (fetch_files' *source).
bool library_name(Arena *a, String url, String source, Array<Archive_File> files, String *name, String *why);
int command_get(Arena *a, Array<String> words, void (*print_usage)());
```

- [ ] **Step 1: Write the failing unit tests** (`test_package.cpp`):
  - `lock_set_dependency_inserts_in_order`: into `rig.lock 1\nb … \nd … \n`, `a` goes first, `c` between, and `e` last. Into `rig.lock 1\nmodule m\n`, it goes after `module m`. Into an empty text, it gives `# rig.lock: written by rig get; commit it\nrig.lock 1\n` + the line, its words two spaces apart.
  - `lock_set_dependency_sorts_and_aligns`: lines `d`, `# about b`, `b` (out of order) with `c` added come out `b`, `# about b`, `c`, `d`: the comment keeps its place, and the dependency lines are sorted into theirs. Names, URLs and tags of different lengths come out in columns, each two spaces after its column's longest entry, with no trailing space; a `via` is the last column of its line.
  - `lock_set_dependency_keeps_the_rest`: a CRLF lock with a BOM, a comment between two dependency lines, trailing spaces on a comment line, a dependency line with tabs between its words, and `via` on the replaced line and on another. The BOM, the comments and the format and `module` lines are byte for byte as they were. The dependency lines are realigned, each ending `\r\n`; the replaced line has no `via`, and the other keeps its own.
  - `file_url_written`: `file://C:\Users\João Silva\m` → `file://C:/Users/João%20Silva/m` (Windows). `%` → `%25`, and a tab → `%09`.
  - `library_name_rules`:
    - an archive whose `rig.lock` says `module greet`, from `file://x/greetings` → `greet`;
    - `file://x/rig-shout` with no lock → `shout`;
    - `file://x/rig-my-lib` → `'my-lib', from file://x/rig-my-lib, isn't a module's name; choose one with as NAME`;
    - a library lock `rig.lock 2`, with `source` `ARCHIVE` → `ARCHIVE's rig.lock:1: rig.lock format 2 isn't one this rig reads; it reads 1`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe lock_set` and `bin\unit-tests.exe library_name`. Expected: compile errors.
- [ ] **Step 3: Implement** Decision 14. The usage becomes (in `main.cpp`, the spec and `CONTRIBUTING.md`):
  ```
  usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--quiet] [--link FILE]...
         rig check FILE.rig [--stdin | --stdin-for FILE.rig]
         rig get URL@TAG [as NAME]
         rig fetch [--verify]
         rig version [--verbose]
  ```
- [ ] **Step 4: The get cases,** each in a fresh `.build/tests/lock/CASE/app` with its own cache. `ARCH` is `.build/tests/archives`, absolute, as `/`-separated text.
  - `get_creates_the_lock`: `rig get file://ARCH/greetings@v0.1.0` prints `added greet v0.1.0`.
    - `rig.lock` is exactly `# rig.lock: written by rig get; commit it\nrig.lock 1\ngreet  file://ARCH/greetings  v0.1.0  sha256-3dc7270068fdf89687db5b3d04e6dfefbd1c3e175f57fec3f4a50ab216e09595\n`.
    - The tree is cached, and `rig build main.rig` (`#import "greet"; main :: () { greet("get"); }`) prints `Hello, get`.
  - `get_names`:
    - `rig get file://ARCH/rig-shout@v1.0.0` adds `shout`, after `greet`.
    - `… as hello` of greetings v0.1.0 is refused under Q 5: `file://ARCH/greetings is already in rig.lock as 'greet'; a library has one name in a project`.
    - In another project, `as hello` adds `hello`.
  - `get_updates`:
    - `rig get file://ARCH/greetings@v0.2.0` prints `updated greet v0.2.0 (was v0.1.0)`. The line is replaced in its place, with v0.2.0's checksum (Fact 10), the lines realigned, and the build prints `Hi, get`.
    - Running it again prints `greet v0.2.0 is in rig.lock already`, and the lock is byte-identical.
  - `get_refusals`, each with exit 1, the lock byte-identical (or absent if there was none), and nothing new in the cache:
    - a lock with `greet file:///elsewhere …`: `'greet' is already file:///elsewhere; choose another name with as NAME`;
    - `as x-y`, `as Preload`, and `as app` with `module app` in the lock;
    - `rig-my-lib`, a copy of `rig-shout` packed by the runner;
    - `bad/no_module`: `ARCH/bad/no_module.tar.gz: it has no module.rig in its top directory, so it's no Rig module` (the archive's path with the host's separators, as in Task 5's cases);
    - a bad archive (`bad/link`), with no lock before, leaves no lock;
    - `rig get file://ARCH/greetings` (no tag): `'file://ARCH/greetings' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0`;
    - `rig get https://github.com/WoozChucky/rig-json@v0.1.0`: the https message. Nothing is fetched to read a library lock from, so its name is `as NAME`'s, else the URL's last segment without `rig-`: `'json' (v0.1.0) is at https://github.com/WoozChucky/rig-json; rig can't fetch https:// URLs yet, only file:// ones`.
  - `get_keeps_a_hand_written_lock`: a CRLF lock with comments, its dependency lines single-spaced and out of order, gets its line inserted with `\r\n`. The dependency lines come out sorted and aligned, and everything else is unchanged.
  - `COMMAND_CASES`: `rig get`, `rig get X@1 as`, `rig get X@1 as n extra` and `rig get X@1 frob` each exit 2 with the usage.
- [ ] **Step 5: The docs.**
  - `site/features.md` gets a **Libraries** bullet after **Modules**: `rig get file://DIR@TAG [as NAME]` locks a library in `rig.lock` by its tree's checksum, `rig fetch` fills the cache from the lock and checks each tree, builds read only the lock and the cache, never the network, and `#import "json";` finds a locked library after the project's `modules/`.
  - `CONTRIBUTING.md` describes the lock cases.
  - Finish the `## Changed` list. README stays as it is (Global Constraints).
- [ ] **Step 6: Run the tests.** Run both hosts' full commands, then both release builds with both test programs, then `cd site && npm ci && npm run docs:build`. Expected: everything passes.
- [ ] **Step 7: Commit.** `git commit -m "Add rig get for file:// archives, editing rig.lock in place"`, then push. The independent review of the whole branch follows; the PR stays a draft, for the maintainer to mark ready.

## Not in this plan

- HTTPS, the hosts, `--gitea` and its lock word, WinHTTP and mbedTLS. They're #254's, which adds them behind `fetch_files` and replaces the "can't fetch https:// URLs yet" message.
- Following a library's own `rig.lock` dependencies, `via`'s import rule, `rig remove` and `rig vendor`: #255.
  - Until then, `rig get` ignores a library's dependency lines.
  - A cached module's `#import`s use the program's lookup, project steps included. Design section 4 says they should look only in the lock and rig's places; #255 changes that.
- Pruning the cache, and removing stale `.partial-*` directories.
- The `rig-json` repository (#256).

## Limitations found

1. **Windows' 260-character paths** (Fact 6). The cache's prefix is about 115 characters (`C:\Users\NAME\AppData\Local\rig\cache\sha256-` + 64), so a library path past about 140 characters fails to install on Windows. The message is the system's, `cannot write 'PATH': …`, and nothing is stored. `RIG_CACHE` can point somewhere shorter. Lifting it means `\\?\` paths throughout `os_windows.cpp`, an issue of its own.
2. **A cached tree is trusted by its name**, as the issue decides. A file changed in the cache changes what builds until `rig fetch --verify` is run (Task 5's `fetch_verify` pins this).
3. **Relative `file://` URLs in a committed lock** depend on the directory layout. The runner's `tests/projects/locked` uses `file://../../../.build/tests/archives/greetings`, valid only from the repository's root layout.
4. **The two hash checks per install:** `cache_install` hashes the tree in memory and again from disk. For a 1 GiB tree that's two passes. It only happens when installing.

## Questions for the maintainer

1. **How is a `file://` URL written, and may it be relative?** The issue says only "`DIR/TAG.tar.gz`". A lock line is space-separated words, so a directory with a space can't be written as it is.
   - **(a) `file://` + a path.**
     - A relative path is relative to the project's directory, `file://vendor/archives/rig-json`.
     - An absolute path stays: `file:///srv/m/rig-json`, and `file://C:/m/rig-json` or `file:///C:/m/rig-json`.
     - `/` is written on both hosts, a space as `%20` and `%` as `%25`.
     - A team can commit its archives beside the lock as a mirror that works on every checkout. The runner's committed test project needs this too.
   - **(b) Strict RFC 8089:** absolute only, percent-encoded. That's standard, but a committed lock then holds one machine's paths and works nowhere else.
   - **(c) (b), plus relative paths without encoding,** refusing a space. Simple, but `C:\Users\João Silva\…` can't be a mirror.
   - **Recommendation: (a).**
2. **Which archive entries are refused beyond the issue's links, devices, absolute paths and `..`?** A tar may hold names Windows can't create (`a\b`, `x:y`, `CON.rig`, `x.`), names that differ only in case, or bytes that aren't UTF-8.
   - **(a) Refuse them on every host.** A lock that fetches on Linux fetches on Windows. The tree hash, which is the same everywhere, never names a tree one host can't hold. `\` and `C:` can't become separators or drives on Windows.
   - **(b) Refuse them only where they can't be written,** on Windows. Linux libraries may use any name, but a lock that works on Linux then fails on Windows.
   - **(c) Refuse only `\`,** which is a safety issue on Windows. Leave the rest to fail at write time.
   - **Recommendation: (a).** Git repositories meant for both hosts already avoid these names.
3. **What does `rig fetch --verify` do with a tree that has changed in the cache?**
   - **(a) Report it and exit 1, leaving it.** The message names the tree's directory and says to delete it and run `rig fetch`. Go's `go mod verify` does the same. Nothing is changed by a command asked only to check.
   - **(b) Report it, replace it with a fresh fetch, and exit 0** when the replacement checks. It's convenient, but it silently repairs what may be tampering, and CI then sees no failure.
   - **(c) Report it, replace it, and still exit 1.**
   - **Recommendation: (a).**
4. **How does `rig get` lay out a line?** The design's example aligns the words in columns.
   - **(a) Single spaces:** `json https://github.com/WoozChucky/rig-json v0.1.0 sha256-…`. Adding a dependency changes one line, so diffs and merges stay small.
   - **(b) Aligned columns,** as in the design. Easier to read, but a longer name or URL realigns every line, so diffs and merges conflict.
   - Reading accepts both either way.
   - **Recommendation: (a).**
5. **May one library be in a lock under two names?** `rig get file://m/rig-json@v1 as j2`, when `json` already is that URL.
   - **(a) Refuse it:** `… is already in rig.lock as 'json'; a library has one name in a project`. Two names would compile it twice, with two copies of its types that don't match (`json.Value` isn't `j2.Value`), close to the non-goal "two versions of one library in one program".
   - **(b) Allow it,** as two independent modules.
   - **Recommendation: (a).**
6. **Must the dependency lines be in order when read?** The issue says they're "sorted by name" and that a malformed line is an error.
   - **(a) Write them sorted, and read any order.** A hand edit or a merge out of order still builds. Duplicates are always an error.
   - **(b) Refuse lines out of order,** `rig.lock:LINE: 'a' comes after 'b'; the lines are sorted by name`. Stricter and as the issue reads, but a merge of two branches that each ran `rig get` can stop every build until someone reorders by hand.
   - **Recommendation: (a).**

## Settled by the maintainer

1. **`file://` form:** (a) `file://` followed by a path, which may be relative to the project, with `%20`/`%25` escapes.
2. **Names Windows can't hold** *(the recommendation, settled without asking)*: refused on every host.
3. **`rig fetch --verify` on a changed tree:** (a) report it (the library, both checksums), exit 1, and leave the tree alone.
4. **Lock line layout:** **aligned columns**, as in the design's example (not single spaces). `rig get` and `rig remove` rewrite the dependency lines with each column padded to its longest entry (name, URL, tag, checksum, then `via ...`), separated by at least two spaces. Reading accepts any run of spaces or tabs between fields, so hand-edited or differently aligned locks still read. Comments and the format/`module` lines are kept as they are.
5. **One library under two names:** (a) refused, naming the existing one.
6. **Out-of-order lines** *(the recommendation, settled without asking)*: any order is read, and the lines are always written sorted.

7. **Departures from the issue's "Done when"** (asked after the plan check): the lock file's EBNF goes in the new spec section 10.9, not Appendix A, which is Rig's source grammar. The VS Code grammar is unchanged, since there's no new directive. The programs live in `tests/projects`, because a `rig.lock` in `tests/run` or `tests/errors` would become every program's lock. The maintainer agreed to all three.
