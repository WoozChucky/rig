# rig get and rig fetch over HTTPS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig get https://HOST/OWNER/REPO@TAG` and `rig fetch` download a tag's `.tar.gz` over HTTPS from GitHub, GitLab, Codeberg, gitea.com or a declared Gitea/Forgejo host (`--gitea`). Windows uses WinHTTP. Linux uses a vendored mbedTLS 4.1.2 LTS (with its TF-PSA-Crypto 1.1.2), which reads the system's CA certificates. The network code is its own module, which only `get` and `fetch` call.

**Architecture:**
- **#253's `fetch_files` stays the only door.** It's in `src/package.cpp` (#253 Task 5), and it serves `file://` today. #254 adds the `https://` branch behind it: the host rules turn the repository URL and tag into an archive URL, `https_get` downloads it, and #253's `archive_files` reads it. Nothing else in #253 changes, apart from the lock's `gitea` marker.
- **The network module, `src/net.h`:**
  - `src/net.cpp` is pure and the same on both hosts: URLs, redirects, HTTP/1.1 parsing, status messages and the gate. It's tested on both hosts with canned bytes and a fake transport.
  - `src/net_windows.cpp` (WinHTTP) and `src/net_linux.cpp` (sockets with mbedTLS) each do one request, `net_get_once`, and follow no redirect.
- **mbedTLS 4.1.2** goes in `third_party/mbedtls/`: upstream's `.c` and `.h` files from `include/` and `library/`, and from TF-PSA-Crypto's `include/`, `core/`, `dispatch/`, `drivers/builtin/`, `extras/`, `platform/` and `utilities/`, with both `LICENSE` files. They're unchanged, at their release paths.
  - `build.sh` compiles the 110 `.c` files as C with the pinned clang into `.build/mbedtls/*.o`, only when the sources are newer than its stamp, and links the objects into `rig` and `unit-tests`.
  - Windows compiles none of it, and links `winhttp.lib`.

**Tech Stack:** C-style C++23 (`src/`, `tests/`), WinHTTP (Windows SDK), mbedTLS 4.1.2 LTS with TF-PSA-Crypto 1.1.2 (C99, Apache-2.0; the PSA Crypto API), POSIX sockets, sh/bat build scripts, GitHub Actions.

**Spec:** GitHub issue #254 (`gh issue view 254 </dev/null`). Its Decisions are binding. Also read:
- `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`: section 3 ("Hosts", "The network"), Scope, the non-goals (no proxies beyond WinHTTP's own; no authentication) and the anti-goals (a `rig build` or `rig check` never opens a connection);
- `docs/superpowers/specs/2026-11-11-rig-language-design.md` section 8;
- #253's plan, `docs/superpowers/plans/2026-12-01-lock-cache-offline.md` (merged with PR #269). Its Decisions 8, 12 to 15 and its Task 5 and 6 interfaces are what this plugs into.

## Global Constraints

- **Base.**
  - Start only after PR #269 (#253) is merged.
  - Branch `issue/254-https` from that `main`, in worktree `C:\dev\rig-wt\254` (WSL: `~/rig-wt/254`). Draft PR #278.
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-02-https-fetch.md`.
  - **Every line number below was re-checked at `db5b4d2c`** (`main` with #253, PR #269, and #257, PR #276, merged), and corrected where it had moved since `cd277c6c` and #253's plan.
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the same commit as the behaviour it describes.
  - `site/features.md` extends #253's **Libraries** bullet.
  - **README.md:** exactly one new line, which #253 left to this issue (Task 5).
  - VS Code grammar: unchanged, since there's no directive. Appendix A: unchanged, since the lock's EBNF lives in 10.9 (#253, settled).
  - Every new function, struct field and rule gets a comment in its file's style: what it does, its edge cases, and why.
- **The network stays out of the core.**
  - Only `net.cpp`, `net_windows.cpp`, `net_linux.cpp` and `package.cpp` use the network API.
  - `main.cpp` calls only `command_get` and `command_fetch`.
  - Task 3 has a test that enforces this, and a runtime gate.
- **Licences.** mbedTLS and TF-PSA-Crypto are each dual Apache-2.0 OR GPL-2.0-or-later. Rig takes them under Apache-2.0. Their two `LICENSE` files, which differ only in their first lines, ship as `LICENSE-MBEDTLS.txt` and `LICENSE-TF-PSA-CRYPTO.txt` in `rig-linux-x64.tar.gz` only, since Windows links no mbedTLS. Neither project has a `NOTICE` file.
- **Changed behaviour goes in a release-notes list in the PR body,** under `## Changed`, kept current by every task. It starts with:
  - `rig get` and `rig fetch` fetch `https://` URLs from github.com, gitlab.com (nested groups too), codeberg.org and gitea.com. Any other Gitea or Forgejo host is declared with `rig get --gitea`, and its `rig.lock` line carries `gitea` after the URL.
  - HTTPS only, through WinHTTP on Windows and mbedTLS 4.1.2 LTS on Linux. Linux reads the system's CA certificates, or `SSL_CERT_FILE`. At most 5 redirects are followed, each to `https://`.
  - The Linux release archive gains `LICENSE-MBEDTLS.txt` and `LICENSE-TF-PSA-CRYPTO.txt`.
  - `rig build` and `rig check` still never open a connection.
- **Tests:**
  - Unit tests go in the new `tests/unit/test_net.cpp`, listed in `tests/unit/unit.cpp`, plus #253's `test_package.cpp` and `test_load.cpp`.
  - The commands are tested by the runner's lock cases (#253 Decision 15), in `.build/tests/lock/CASE/`, each with its own `RIG_CACHE`. Tests never touch the user's cache.
  - **Network cases** run only with `RIG_NETWORK_TESTS=required`, and are `SKIP`ped otherwise (Decision 12).
  - No `#run` or debugger test, since nothing in the language changes.
- **Both hosts for every commit.** Run Windows before the push and Linux right after.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\254`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, never `/mnt/c`). If needed, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/254 issue/254-https`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/254 && git pull -q --ff-only
    RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required bin/run-tests
    EOF
    ```
  - **Before the final review:**
    - `build.bat release` and `./build.sh release`, each followed by both test programs;
    - `scripts/package_linux.sh` in WSL, then check that `tar -tzf dist/rig-linux-x64.tar.gz` lists `LICENSE-MBEDTLS.txt` and `LICENSE-TF-PSA-CRYPTO.txt`;
    - `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #254` and the `## Changed` list.
  - Label `tooling` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge, never a rebase).
  - **Commits:** a summary line of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no session links, in commits or in the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included. Doc polish never holds the PR: it becomes `documentation` issues.
  - **Order:** the tasks run in order, 1 to 5.
    - Task 1 creates `src/net.h`, `src/net.cpp` and `tests/unit/test_net.cpp`, which Tasks 2, 3 and 4 add to; Task 3 also consumes Task 1's `Url`. Task 2's build changes are otherwise independent of Tasks 1 and 3.
    - Task 4 needs 2 and 3. Task 5 needs all of them.

## Facts (probed 2026-12-02; line numbers at `db5b4d2c`)

1. **What #253 provides** (merged; names checked at `db5b4d2c`):
   - `bool fetch_files(Arena *a, String project_directory, String url, String tag, Array<Archive_File> *files, String *source, String *why)` (`package.h:61`, `package.cpp:105-127`) is "the one place #254 adds https behind" (#253 Task 5). `*source` is what messages name the archive by. When it's empty, `*why` is the rest of a message that starts with `'NAME' (TAG)`, beginning with its own `": "` or `" "`, and the caller prints the two together (`package.cpp:182-186`, `534-537`).
   - `rig get`'s `get_library` reads a `file://` library's files first, but defers an `https://` one until after its name and lock checks, only to refuse it (`package.cpp:527-548`, `608-612`).
   - `https://` lines give `'json' (v0.1.0) is at https://…; rig can't fetch https:// URLs yet, only file:// ones` (#253 Decision 13). The runner case `fetch_https_not_yet` (`runner.cpp:5910-5925`) pins it, and so do `get_refusals`' `https` and `https-as` entries (`runner.cpp:6561-6566`; #253 Task 6). Task 5 removes all three.
   - `struct Lock_Dependency { String name, url, tag, checksum; Array<String> via; s64 line; }` (`load.h:250-255`) is read by `project_read_lock` (#253 Decision 8; URLs are `https://` or `file://`, checked when fetched). `package.cpp:648` builds one by position, `{name, url, tag, checksum, {}, 0}`.
   - `String lock_set_dependency(Arena *, String text, const Lock_Dependency *)` writes the lock in aligned columns (#253 Decision 14, Settled 4).
   - **Both read a line's words with `lock_words(line, words, 6)`** (`load.cpp:320`, `package.cpp:333`; `lock_words` is `static` in `load.cpp:110`, reached from `package.cpp` through the unity build), and each tells a dependency's line by its shape, 4 words or 6 with `via` (`load.cpp:346`, `package.cpp:335`). A line with the `gitea` marker and `via` has 7 words, so both read 7, and both shapes gain the marker's 5 and 7 (Decision 3).
   - `bool library_name(...)` takes the URL's last segment, without a leading `rig-`.
   - `#253 Q 5` (settled): one URL has one name in a lock.
   - `archive_files(Arena *, String bytes, Array<Archive_File> *, String *why)`, `ARCHIVE_MAX_BYTES = 1ull << 30` and `archive_size_text` are in `src/archive.h` (`:113`, `:19`, `:56`). `archive_size_text(8)` is `8 bytes`.
   - `void sha256(String bytes, u8 out[32])` is in `base.h:424` (#253).
   - `os_environment(Arena *, String name, String *value)` is in `os.h:226` (#253 Task 3).
   - The runner's lock cases each run in `.build/tests/lock/CASE/` with their own `RIG_CACHE` (#253 Decision 15). Their list is `lock_tests` (`runner.cpp:6984`), which takes `passed` and `failed` but no `skipped` count: the network cases need one, as `debug_tests`' `(*skipped)++` (`runner.cpp:7699`).
2. **The command line:**
   - `print_usage` is at `main.cpp:6-14`, and the dispatch at `:52-76` (in `run_command`). #253 added `rig get URL@TAG [as NAME]` and `rig fetch [--verify]`.
   - `main.cpp:3` includes `"package.h"`, the only file of `src/` outside `package.*` that names it, and `main.cpp:68`, `:73` call `command_get` and `command_fetch`.
   - `CONTRIBUTING.md:39-45` repeats the usage, and `runner.cpp:3255-3262`'s expected usage text pins it.
3. **The builds:**
   - **`build.sh`:**
     - `RUNTIME_CC` (the pinned `clang`, used as C) is at `:47`;
     - `FLAGS` at `:104`;
     - `SYSTEM_LIBS="-lpthread -lrt -ldl -lm"` at `:113`;
     - the links of `bin/rig`, `bin/unit-tests` and `bin/run-tests` at `:116`, `:118` and `:120`.
   - **The pinned LLVM on Linux keeps no `llvm-ar`.** `deps/llvm-linux/bin` holds only `clang`, `clang++`, `clang-23`, `lld` and `llvm-config` (`scripts/get_llvm.sh:47-48`). So mbedTLS's objects are linked as objects, not as an archive.
   - **`build.bat`:**
     - `SYSTEM_LIBS=-lpsapi -lshell32 -lole32 -luuid -ladvapi32 -lws2_32 -lntdll` is at `:92`, used by both `rig.exe` (`:99`) and `unit-tests.exe` (`:101`);
     - clang links through Visual Studio's `link.exe` and finds the SDK's import libraries;
     - `-lwinhttp` links with the pinned `clang++.exe` (probed: `clang++ -x c probe.c -lwinhttp` builds and runs). `winhttp.lib` is in `Windows Kits\10\Lib\10.0.26100.0\um\x64`.
   - `.build/` is git-ignored (`.gitignore`).
4. **Packaging and CI:**
   - **`scripts/package_linux.sh`:** `files=` at `:37`, the licence copies at `:50-51`, and its header comment lists the archive's files (`:16-18`).
   - `scripts/package_windows.bat` doesn't change.
   - `third_party/README.md:5-8` is the licence table. `CONTRIBUTING.md:130` lists the archives' contents.
   - **`ci.yml`:**
     - the Linux end-to-end steps set `RIG_DEBUGGER_TESTS: required` (`:52`, `:78`);
     - the `debian:stable-slim` step (`:62-65`, its comment `:55-61`) runs `bin/unit-tests && bin/run-tests` in an image with no `ca-certificates`.
   - **`release.yml`:** Linux's end-to-end step is at `:155-159`. Windows' at `:235-236` is the only Windows run on GitHub.
   - `renovate.json` tracks LLVM with a regex manager, behind dashboard approval.
5. **What the hosts serve** (`curl -sI`/`-D -`, HTTP/1.1, 2026-12-02):

   | URL | Answer |
   |---|---|
   | `github.com/WoozChucky/rig/archive/refs/tags/v0.2.0.tar.gz` | `302`, `Location: https://codeload.github.com/WoozChucky/rig/tar.gz/refs/tags/v0.2.0`, then `200`, `Transfer-Encoding: chunked`, `application/x-gzip`, no `Content-Encoding` |
   | same for `v9.9.9` (no such tag) | `302` to codeload, then `404`, `Content-Length: 14` |
   | `github.com/WoozChucky/no-such-repo-xyz/…` | `404` at github.com itself |
   | `github.com/jonschlinkert/is-odd/…/3.0.1.tar.gz` | `301` to the renamed owner's URL, then `302` to codeload: renamed repositories add a hop |
   | `gitlab.com/gitlab-org/gitlab-test/-/archive/v1.1.0/gitlab-test-v1.1.0.tar.gz` | `200`, chunked, `ratelimit-*` headers (500 per window, unauthenticated) |
   | GitLab, missing tag | `404` (an HTML page) |
   | GitLab nested group: `gitlab.com/gitlab-org/security-products/analyzers/semgrep/-/archive/v6.41.0/semgrep-v6.41.0.tar.gz` | `200`. PROJECT is the last segment. Any file name is accepted (`…/v6.41.0/anything.tar.gz` gives `200` too) |
   | `codeberg.org/dnkl/tllist/archive/1.1.0.tar.gz` | `200`, `Content-Length: 7639` (not chunked) |
   | Codeberg, missing tag | `404` |
   | `gitea.com/gitea/act_runner/archive/v0.2.11.tar.gz` | `301` with a **relative** `Location: /gitea/runner/archive/v0.2.11.tar.gz` (a renamed repository), then `200` chunked |

   Rate limits (`403`/`429`) couldn't be triggered. Their handling below follows the hosts' documentation, not a probe.
6. **WinHTTP** (a probe built with the pinned clang, run on this Windows 11):
   - `WinHttpOpen(..., WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, ...)` works.
   - Setting `WINHTTP_OPTION_SECURE_PROTOCOLS` to TLS 1.2 | TLS 1.3 succeeds.
   - `WINHTTP_OPTION_REDIRECT_POLICY_NEVER` hands the `302` and its `Location` back, and gitea.com's relative one as is.
   - codeload's 668,560 bytes are read in 0.5 s.
   - **Errors:**

     | Case | Error | Time |
     |---|---|---|
     | `127.0.0.1:1` | `12029` (`ERROR_WINHTTP_CANNOT_CONNECT`) | after 2.0 s |
     | `no-such-host.invalid` | `12007` (`NAME_NOT_RESOLVED`) | |
     | `expired.badssl.com` | `12175` (`SECURE_FAILURE`), callback flags `0x20` (`CERT_DATE_INVALID`) | |
     | `wrong.host.badssl.com` | `12175`, flags `0x10` (`CERT_CN_INVALID`) | |
     | `self-signed.badssl.com`, `untrusted-root.badssl.com` | `12175`, flags `0x8` (`INVALID_CA`) | |

   - **A local server** that answers plain HTTP or sends a TLS fatal alert, then reads until the client closes, gives `12175` with the channel's flag `0x80000000` (`WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR`), after WinHTTP has tried a second connection: `a TLS failure: the handshake with HOST failed`, as on Linux. (Task 4's tests found this; the first probe's server closed with the client's bytes unread, which sends a reset.) Only a connection reset in the handshake gives `12030` (`ERROR_WINHTTP_CONNECTION_ERROR`) with no secure-failure flags, which is `the connection to HOST was lost`.
   - **An answer cut short** (checked over plain HTTP, Task 4's review): `Content-Length: 10`, then `four` and a clean close, is read as 4 bytes and the end, with no error, so `net_get_once` compares the body with `WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64` itself; a chunked body with no last chunk fails `WinHttpReadData` with `12152` (`ERROR_WINHTTP_INVALID_SERVER_RESPONSE`). Both are `the answer was cut short`, as on Linux.
   - **Header values:** `WinHttpQueryHeaders` widens each byte through the system's code page (`Location: /caf\xc3\xa9` comes back as U+00C3 U+00A9 under cp1252); with `WINHTTP_QUERY_FLAG_WIRE_ENCODING` it gives the bytes as they came, which `net_get_once` asks for first.
7. **mbedTLS 4.1.2 LTS** (probed in WSL `~/rig-scratch/p254-41`; the checksum, the counts, the layout, the error codes and the warning-free compile of the 110 files with the pinned clang re-checked at `~/rig-scratch/p254-check`):
   - **The release:**
     - `mbedtls-4.1.2.tar.bz2`, released 2026-11-16, 6.5 MB, SHA-256 `392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126` (it matches the release's `mbedtls-4.1.2-sha256sum.txt`);
     - the latest 4.1.x. `BRANCHES.md` says 4.1 LTS is supported until March 2029.
   - **The layout** (the TF-PSA-Crypto split). The tarball holds `tf-psa-crypto/` (TF-PSA-Crypto 1.1.2, `TF_PSA_CRYPTO_VERSION_STRING`) beside mbedTLS's own `include/` and `library/`. `3rdparty/` is empty.
   - **What `library/Makefile` and `tf-psa-crypto/core/crypto-library.make` compile** with the default config, 110 `.c` files in all:

     | Directory | `.c` files |
     |---|---|
     | `library/` (TLS, X.509) | 33 |
     | `tf-psa-crypto/core/` | 10 |
     | `tf-psa-crypto/drivers/builtin/src/` | 46 |
     | `tf-psa-crypto/extras/` | 10 |
     | `tf-psa-crypto/platform/` | 4 |
     | `tf-psa-crypto/utilities/` | 7 |

     - `tf-psa-crypto/dispatch/` holds only `psa_crypto_driver_wrappers_no_static.h`, which `core/` needs. Without it, 3 files fail to compile.
     - `drivers/everest` and `drivers/p256-m` are compiled by the Makefile, but empty unless `MBEDTLS_ECDH_VARIANT_EVEREST_ENABLED` / `MBEDTLS_PSA_P256M_DRIVER_ENABLED` are set, and both are off in the default `tf-psa-crypto/include/psa/crypto_config.h`. They're left out.
     - No two of the 110 files share a base name.
     - The generated files (`psa_crypto_driver_wrappers.h`, `psa_crypto_driver_wrappers_no_static.c`, `tf_psa_crypto_config_check_*.h`, `error.c`, `ssl_debug_helpers_generated.c`, `version_features.c`) ship in the tarball. Their `.gitignore` lines are commented out there, so no Python generator is needed.
   - **Include directories:**
     - **to compile mbedTLS** (the Makefile's): `include`, `library`, `tf-psa-crypto/include`, `tf-psa-crypto/drivers/builtin/include`, `tf-psa-crypto/core`, `tf-psa-crypto/drivers/builtin/src`, `tf-psa-crypto/dispatch`, `tf-psa-crypto/extras`, `tf-psa-crypto/platform`, `tf-psa-crypto/utilities`, with `-D_FILE_OFFSET_BITS=64`;
     - **for a client** (the public API): `include`, `tf-psa-crypto/include` and `tf-psa-crypto/drivers/builtin/include`.
   - **The vendored subset:** the `.c`/`.h` files of those directories, with the two `LICENSE` files.
     - That's 281 sources + 2 licences, 7.7 MB, 1.3 MB gzipped. No file has CRLF.
     - The build files (`CMakeLists.txt`, `Makefile`, `*.make`) and the nested `.gitignore`s are left out: `library/.gitignore` ignores `libmbed*`, `include/.gitignore` ignores `Makefile`, and none should be in Rig's tree.
   - **The licences:** `LICENSE` (553 lines) and `tf-psa-crypto/LICENSE` (552 lines) are both "Apache-2.0 OR GPL-2.0-or-later". They differ only in naming the project in their first line and one blank line. There's no `NOTICE` file.
   - **Compiling it:** all 110 files compile with the pinned clang 23.1.5 (`-std=c99 -O2 -Wall -Wextra -D_FILE_OFFSET_BITS=64` and the include directories above) with **no warnings**, from the full tarball and from the vendored subset. That takes 7.0 s serially, or 1.0 s with `xargs -P 24`.
   - **Its public headers in C++:** `mbedtls/ssl.h`, `x509_crt.h`, `error.h`, `version.h` and `psa/crypto.h` compile under `-std=c++23 -fno-exceptions -fno-rtti -Wall -Wextra` with no warnings, as `-I` and as `-isystem`, and link with the 110 objects.
     - `psa_hash_compute(PSA_ALG_SHA_256, "abc")` gives `ba7816bf…`.
     - `MBEDTLS_VERSION_STRING` is `"4.1.2"`.
   - **A client** linked with all the objects is 880 KB (765 KB stripped).
   - **4.x's API changes that matter here** (from `docs/4.0-migration-guide.md` and the headers):
     - `psa_crypto_init()` must succeed before any TLS or X.509 call;
     - `mbedtls_ssl_conf_rng()` is gone, along with `mbedtls_entropy_*`/`mbedtls_ctr_drbg_*` setup: TLS draws from the PSA random generator, which on Linux reads `getrandom()` (`MBEDTLS_PSA_BUILTIN_GET_ENTROPY`);
     - the legacy hash headers (`mbedtls/sha256.h`) aren't public: hashing is `psa_hash_compute`;
     - `mbedtls_strerror` no longer knows crypto-layer codes (`-0x3e00` prints `UNKNOWN ERROR CODE`). Rig doesn't use it.
     - `mbedtls_ssl_conf_min_tls_version`, `_authmode`, `_ca_chain`, `mbedtls_ssl_set_hostname`, `mbedtls_ssl_set_bio`, `mbedtls_x509_crt_parse_file` and `_parse_path` are as in 3.6.
   - **With the default config and Ubuntu 26.04's `/etc/ssl/certs/ca-certificates.crt`** (0 certificates skipped):
     - codeload.github.com, github.com, gitlab.com and codeberg.org negotiate TLS 1.3 with `TLS1-3-CHACHA20-POLY1305-SHA256`, and gitea.com `TLS1-3-AES-128-GCM-SHA256`;
     - every body ends with `MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY`;
     - **`mbedtls_ssl_read` returns `MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET` (`-0x7B00`) once or twice per connection on every host** (3.6 didn't), so the read loop must go on past it;
     - no file is written in the working directory (`MBEDTLS_PSA_ITS_FILE_C` writes only persistent keys, which rig never makes).
   - **Failures:**

     | Case | Error | Flags |
     |---|---|---|
     | expired certificate | `MBEDTLS_ERR_X509_CERT_VERIFY_FAILED` (`-0x2700`) | `MBEDTLS_X509_BADCERT_EXPIRED` (1) |
     | wrong host, or a hostname that isn't the server's | `-0x2700` | `BADCERT_CN_MISMATCH` (4) |
     | self-signed or untrusted root, or a CA file holding one unrelated root (against github.com) | `-0x2700` | `BADCERT_NOT_TRUSTED` (8) |
     | no `mbedtls_ssl_set_hostname` | `-0x5d80` (`CERTIFICATE_VERIFICATION_WITHOUT_HOSTNAME`) | |
     | a missing CA file (`mbedtls_x509_crt_parse_file`) | `-0x3e00` | |
     | a local server sending a fatal alert | `MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE` (`-0x7780`) | |
     | a local server answering plain HTTP | `MBEDTLS_ERR_SSL_INVALID_RECORD` (`-0x7200`) | |
     | `127.0.0.1:1` (with `net_sockets`) | `MBEDTLS_ERR_NET_CONNECT_FAILED` (`-0x44`) | |
8. **The pinned public tag for the CI test:** `https://github.com/WoozChucky/rig` `v0.2.0`, the maintainer's own public repository and a release tag. (`v0.1.0` isn't public: codeload answers `404`.)
   - The archive is 668,560 bytes, and unpacks to 2,856,960 bytes: 432 files and 29 directories.
   - Nothing in it breaks #253's entry rules: no links, no names Windows can't hold, no case twins, and the longest path is 91 bytes.
   - Its tree checksum, by #253's recipe, is `sha256-7a9c4ddd4f0108b3dc687154b4cc86edcaae6c3bb7fee3c7dd0a7e3ed1b0b663`.
   - It has no top-level `module.rig`, so `rig get` refuses it as no Rig module. `rig fetch` of a lock line takes it.
9. **The runner:**
   - `debugger_required()` (`runner.cpp:7595-7598`) reads `RIG_DEBUGGER_TESTS`. Skips print `SKIP` and are counted (`:7697-7699`).
   - `TIMEOUT` is 60 s (`:541`). `os_run_for(…, seconds, …)` takes its own.
10. **Unit tests read the repository's files** relative to the working directory, the root: `test_checker.cpp:20228` reads `modules/*/README.md`, and `test_ir.cpp:3861` lists `tests/run`. So a test that scans `src/` is in the suite's style.
    - `test_os.cpp:75-90`'s `variable_save`, `variable_set` and `variable_restore` set an environment variable for a test and put it back (`test_cache.cpp` uses them), so `test_net.cpp` goes after `test_os.cpp` in `unit.cpp`'s list.
    - The tests run in the order they're defined, and `bin/unit-tests NAME` runs those whose name or file's name contains NAME.
11. **Nothing in `src/` today** uses sockets, `getaddrinfo`, WinHTTP or mbedTLS (`grep` at `db5b4d2c`; `os.h` mentions "socket" only in comments, never `socket(`).

## Decisions this plan makes

The issue's Decisions are binding. These are the rest. A decision marked **(Settled n)** follows the maintainer's answer n in "Settled by the maintainer", at the end.

1. **The files.**
   - `src/net.h` / `src/net.cpp`: `Url`, the HTTP/1.1 text, the redirect loop, the messages, `ca_bundle_candidates` and the gate. All pure, compiled and tested on both hosts.
   - `src/net_windows.cpp`, `src/net_linux.cpp`: `net_get_once`.
   - The host rules (`host_archive_url`) go in `package.cpp`, beside #253's `file_url_archive`: they're about libraries, not the network.
   - In `src/all.cpp`, `net.cpp` and the host's `net_*.cpp` come right before `package.cpp`.
2. **Hosts** (`host_archive_url`):
   - **Which host:** it's matched in ASCII lowercase, exactly: `github.com`, `gitlab.com`, `codeberg.org`, `gitea.com`. `www.github.com` is unknown.
   - **The repository URL** is `https://HOST[:PORT]/SEGMENTS`, with no user, query or fragment. A trailing `/` and a trailing `.git` are dropped. That's the form `rig get` writes into the lock (`repo_url_normal`), and the form #253 Q 5 compares.
   - **GitHub:** exactly 2 segments, giving `https://github.com/OWNER/REPO/archive/refs/tags/TAG.tar.gz`.
   - **GitLab:** 2 or more segments, none of them `-`, giving `https://gitlab.com/PATH/-/archive/TAG/PROJECT-TAG'.tar.gz`. PROJECT is the last segment, and TAG' is the tag with `/` written as `-`, since the file name is free (Fact 5).
   - **Codeberg, gitea.com and `--gitea` hosts:** exactly 2 segments, giving `https://HOST[:PORT]/OWNER/REPO/archive/TAG.tar.gz`.
   - **The tag in a path** keeps `/` between segments. Every byte outside RFC 3986's `pchar` is written `%XX` (`#` → `%23`, `%` → `%25`, non-ASCII as UTF-8 bytes).
   - **`--gitea`, or a lock line's `gitea`, with a known host** is refused, so that a lock has one spelling.
   - **`rig get` without `--gitea`** on a URL that the lock already has with `gitea` keeps the marker. That's an update.
   - **An unknown host without the marker** is refused, and the message names `--gitea`.
3. **The lock's marker** (`Lock_Dependency.gitea`, `bool`):
   - **The EBNF** in 10.9 (in its own notation, byte by byte) becomes `dependency_line = [ blank ] module_name blank url [ blank "gitea" ] blank tag blank checksum [ blank "via" blank module_name { "," module_name } ] [ blank ] line_end .`, with the reading rule below to settle a tag named `gitea`.
   - **Reading:** a line has the marker when it has at least 5 words, its third word is `gitea`, and its fifth is a checksum. Otherwise the third word is the tag. So a tag named `gitea` still reads.
   - **A marker on a `file://` URL** is the error `'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one`.
   - **Whether the host is known** is checked by `rig fetch`/`rig get`, not by the loader. The loader learns no host names.
   - **Writing:** the marker is a column of its own, after the URL. It's present only when some line has it. Lines without it pad that column with spaces, the same aligned-columns rule as #253 Decision 14.
4. **URLs** (`url_parse`, `url_resolve`):
   - **The scheme** is `https` only (case-insensitive).
   - **The host** is ASCII: letters, digits, `-` and `.`. An IPv4 literal is allowed, so tests can use `127.0.0.1`. IPv6 literals and non-ASCII hosts are refused.
   - **The port** is 1–65535, and 443 by default.
   - **The path** keeps its query, and the fragment is dropped.
   - **A user (`user@`) is refused** in a repository URL, since private repositories are a non-goal.
   - **Redirects** resolve `Location` against the URL asked, by RFC 3986 section 5.2: absolute, `//host/p`, `/p`, relative `p` and `../p`, and `?q`, with dot segments removed. The result must be `https://`.
5. **HTTP** (shared rules):
   - **Every request** is `GET`, HTTP/1.1, with `Host`, `User-Agent: rig/VERSION` (`build_stamp().version`), `Accept: */*`, `Accept-Encoding: identity` and `Connection: close`.
   - **Redirects:** `301`, `302`, `303`, `307` and `308` are followed, at most 5 (a 6th is an error), each to `https://`. No cookies and no `Referer` are sent.
   - **`200`** is the archive. Any other status is an error.
   - **A `Content-Encoding`** other than `identity` is refused.
   - **The body** is held in memory, at most `ARCHIVE_MAX_BYTES` (1 GiB), then handed to `archive_files`.
     - Not streamed to a file: #253 reads archives whole, and a `file://` archive is read whole too.
     - No progress is shown: stdout keeps #253's `fetched NAME TAG` lines.
   - **No retries.** A `403` or `429` says to try again later, with `Retry-After`'s seconds when it gives a number.
6. **Linux's HTTP/1.1 client** (`http_parse_response` over the whole answer, read until the connection closes):
   - **The status line** is `HTTP/1.x NNN reason`.
   - **Headers** are at most 64 KiB in all. Names are case-insensitive. Line folding is refused. A bare LF ends a line, as RFC 9112 allows.
   - **`1xx` answers** are skipped.
   - **`Transfer-Encoding`:** only `chunked`, which wins over `Content-Length`. Chunk extensions and trailers are skipped. A chunk size past the data is "cut short".
   - **`Content-Length`:** two different values are refused. Fewer bytes than it says is "cut short".
   - **With neither,** the body runs to the close (the archive's own CRC-32 catches a cut).
7. **Linux's transport** (`net_linux.cpp`):
   - **Connecting:** `getaddrinfo` with `AF_UNSPEC`. Each address in turn gets a non-blocking `connect`, then `poll` for 30 s.
   - **Reading:** every read waits at most 60 s (`poll`).
   - **The read's cap:** `http_parse_response`'s 64 KiB check sees an answer already read, so it bounds no memory by itself (review of Task 3). The read stops on its own: the first time it holds more than `HTTP_MAX_HEADER_BYTES` bytes, `http_parse_response` on them decides the headers, and `its headers are longer than 64 KiB` stops it there; and it never holds more than `limit + limit / 8 + HTTP_MAX_HEADER_BYTES` bytes (room for the headers and the chunks' framing), past which it's `it's larger than 1 GiB, which rig doesn't fetch`.
   - **Sending:** `send(..., MSG_NOSIGNAL)`, so a closed peer can't kill rig with `SIGPIPE`. `EINTR` is retried.
   - Own BIO callbacks for mbedTLS; `MBEDTLS_NET_C`'s `net_sockets.c` is compiled but not called.
   - **TLS setup** (mbedTLS 4.1's API, Fact 7):
     - `psa_crypto_init()` runs once per process, before the first handshake. A failure is `a TLS failure: rig's cryptography couldn't start (PSA error N)`.
     - **There's no RNG setup:** no `mbedtls_entropy`, `ctr_drbg` or `mbedtls_ssl_conf_rng`, which 4.x removed. TLS uses PSA's generator.
     - **Per request:** `mbedtls_ssl_config_defaults(CLIENT, STREAM, PRESET_DEFAULT)`, `mbedtls_ssl_conf_min_tls_version(MBEDTLS_SSL_VERSION_TLS1_2)` (1.3 by default), `VERIFY_REQUIRED`, the CA chain, and `mbedtls_ssl_set_hostname(host)`, which gives SNI and hostname checking.
   - **Ends of the body:** `PEER_CLOSE_NOTIFY`, a clean close, or a TCP close without a `close_notify` all end it, and the framing decides whether it was whole.
   - **`MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET`,** which 4.1 returns once or twice per connection (Fact 7), means read again, never an error.
   - **CA certificates** are loaded per request, after the TCP connect, so "no connection" never depends on them. Nothing is cached in a global.
     - `ca_bundle_candidates`: `SSL_CERT_FILE` alone when it's set and not empty.
     - Else the first of `/etc/ssl/certs/ca-certificates.crt`, `/etc/pki/tls/certs/ca-bundle.crt`, `/etc/ssl/ca-bundle.pem`, `/etc/pki/tls/cacert.pem`, `/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem` and `/etc/ssl/cert.pem` that exists (Go's list), then the directory `/etc/ssl/certs` (`mbedtls_x509_crt_parse_path`).
     - A source counts when at least one certificate parses.
   - **No proxy on Linux:** a non-goal. The spec says so.
   - **No revocation check**, on either host.
8. **Windows' transport** (`net_windows.cpp`):
   - **The session:** `WinHttpOpen(L"rig/VERSION", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, …)`, which takes the system's proxy settings, as the non-goal allows.
   - **TLS:** `WINHTTP_OPTION_SECURE_PROTOCOLS` = TLS 1.2 | TLS 1.3. If that's refused, as on older Windows, it's retried with TLS 1.2 alone. Schannel uses the Windows certificate store.
   - **Timeouts:** `WinHttpSetTimeouts(30 s resolve, 30 s connect, 30 s send, 60 s receive)`.
   - **The request:**
     - `WINHTTP_OPTION_REDIRECT_POLICY_NEVER`, since `https_get` follows redirects itself, so both hosts share one rule;
     - `WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE`, since the path is already escaped;
     - no `WINHTTP_OPTION_DECOMPRESSION`;
     - the headers of Decision 5 that WinHTTP doesn't add itself.
   - **Reading the answer:** `WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE` set to `HTTP_MAX_HEADER_BYTES` (64 KiB, its default, so spec 9.4's limit is both hosts'); the status (`WINHTTP_QUERY_STATUS_CODE | FLAG_NUMBER`), then `Location`, `Content-Encoding` and `Retry-After`, then a `WinHttpReadData` loop capped at the limit.
   - **Secure-failure flags** come from a `WINHTTP_CALLBACK_FLAG_SECURE_FAILURE` status callback, into a per-request context.
   - `winhttp.dll` is linked normally (`-lwinhttp`), not delay-loaded.
9. **Errors.** `net_get_once` returns a `Net_Failure` (kind and reason), and the messages are made in `net.cpp`, so both hosts word them alike. The reasons, exactly:
   - **No connection:**
     - `HOST's name wasn't found` (WinHTTP `12007`; `EAI_NONAME`/`EAI_AGAIN`);
     - `HOST refused the connection` (`12029`; `ECONNREFUSED`);
     - `HOST didn't answer in 30 seconds` (`12002` while connecting; the connect poll);
     - `HOST stopped sending for 60 seconds`;
     - `the connection to HOST was lost` (`12030`; `ECONNRESET`, `EPIPE`);
     - `there's no network route to HOST` (`ENETUNREACH`, `EHOSTUNREACH`, `ENETDOWN`, `EAFNOSUPPORT`). Of a host's addresses, none of which connects, the last one's failure is said, but no route to an address never hides an earlier one's, and `getaddrinfo` is asked with `AI_ADDRCONFIG`, so a machine with IPv4 alone isn't given IPv6 addresses.
   - **A TLS failure:**
     - `a TLS failure: HOST's certificate isn't signed by an authority this system trusts` (flags `0x8`; `BADCERT_NOT_TRUSTED`);
     - `a TLS failure: HOST's certificate is for another name` (`0x10`; `CN_MISMATCH`);
     - `a TLS failure: HOST's certificate has expired or isn't valid yet` (`0x20`; `EXPIRED`/`FUTURE`);
     - `a TLS failure: the handshake with HOST failed` (any other `12175`; any other mbedTLS handshake error);
     - Linux only: `a TLS failure: there are no CA certificates to check HOST's with; rig looked in /etc/ssl/certs/ca-certificates.crt, … and /etc/ssl/certs (install ca-certificates, or set SSL_CERT_FILE)`;
     - Linux only: `a TLS failure: SSL_CERT_FILE names 'PATH', which holds no certificate rig can read`.
   - **An HTTP status:**
     - `HTTP 403 (forbidden); the host may be limiting how often it's asked, so try again later`;
     - `HTTP 429 (too many requests); try again later` (+ ` in N seconds` from `Retry-After`);
     - `HTTP 5xx (…); the host failed, so try again later`, with the phrase from a fixed table (500, 502, 503, 504), else `HTTP NNN`;
     - any other status: `HTTP 404 (not found)` for 404 (Task 3's `https_get_failures`; the package turns a 404 into Decision 10's tag message), else `HTTP NNN`.
   - **The answer:**
     - `more than 5 redirects`;
     - `a redirect to 'URL', which isn't https://`;
     - `a redirect (HTTP 302) with no Location`;
     - `it's larger than 1 GiB, which rig doesn't fetch` (the size is `archive_size_text(limit)`);
     - `the answer was cut short` (on Windows, a body shorter than its `Content-Length`, or `12152` while the body is read: Fact 6);
     - `HOST's answer isn't HTTP rig reads: WHY` (on Windows, WinHTTP's `12182`, `ERROR_WINHTTP_HEADER_SIZE_OVERFLOW`, is `HOST's answer isn't HTTP rig reads: its headers are longer than 64 KiB`, as on Linux);
     - `HOST sent it encoded as 'br', which rig doesn't read`.
10. **What the commands print** (package):
    - `rig fetch`'s failures: `rig: error: 'NAME' (TAG): cannot fetch ARCHIVE_URL: REASON`.
    - `rig get`'s: `rig: error: cannot fetch ARCHIVE_URL: REASON`, since the name may not be known yet. So every one of `rig get`'s `https://` refusals below (the hosts', the URL's shape, the missing tag) is said without #253's `'NAME' (TAG)` in front, while `rig fetch` says each after it, as `fetch_files`' `*why` convention has it (Fact 1); a `file://` URL's stay as #253 says them.
    - **A `404` or `410`** is the missing tag: `… REPO_URL has no tag 'TAG', or isn't a public repository (HTTP 404 from LAST_URL)`, where LAST_URL is the URL that answered (codeload, for GitHub).
    - `*source`, for #253's archive errors, is ARCHIVE_URL: `rig: error: https://…/v1.tar.gz: 'x/l.rig' is a symbolic link; …`.
    - **An unknown host:**
      - from `rig get`: `rig: error: 'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); for a Gitea or Forgejo server, write rig get --gitea https://git.example.org/me/rig-x@v1`;
      - from a lock line: `rig: error: 'x' (v1): 'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); a Gitea or Forgejo server's line in rig.lock has gitea after its URL, as rig get --gitea writes it`.
    - **The URL's shape:** `'https://github.com/me' isn't a repository on github.com; write https://github.com/OWNER/REPO`. GitLab says `https://gitlab.com/GROUP/PROJECT`, and the Gitea hosts `https://HOST/OWNER/REPO`.
    - **`--gitea` on a known host:** `'codeberg.org' is a host rig knows; leave out --gitea`. From a lock line: `… is a host rig knows, so its line in rig.lock takes no gitea`.
    - **The usage** becomes `rig get [--gitea] URL@TAG [as NAME]`. `--gitea` comes only before the URL. `rig get --gitea` with nothing after it exits 2 with the usage.
11. **The gate.** `net_permit()` sets a flag that only `command_get` and `command_fetch` call, first thing. `https_get` without it returns `false` with `rig opens network connections only for rig get and rig fetch` and stops rig with an assertion (`RIG_ASSERT`, in every build). It's a second line behind the source scan (Task 3).
12. **Network tests (Settled 3).**
    - The runner's network cases run only when `RIG_NETWORK_TESTS` is `required`, and otherwise each prints `SKIP network NAME: RIG_NETWORK_TESTS isn't required`, counted.
    - `ci.yml`'s two Linux end-to-end steps and `release.yml`'s Linux and Windows end-to-end steps set it. The `debian:stable-slim` step doesn't, as it has no CA certificates.
    - Each network case runs with a 120 s timeout.
13. **mbedTLS in the tree and the build:**
    - **The tree:** `third_party/mbedtls/` mirrors the release's paths. It holds the `.c` and `.h` files, byte for byte, of:
      - `include/` and `library/`;
      - `tf-psa-crypto/include/`, `core/`, `dispatch/`, `drivers/builtin/include/`, `drivers/builtin/src/`, `extras/`, `platform/` and `utilities/`;
      - plus `LICENSE` and `tf-psa-crypto/LICENSE`.

      No build files, `.gitignore`s, everest or p256-m (Fact 7).
    - **`scripts/get_mbedtls.sh`** (`VERSION=4.1.2`, `SHA256=392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126`):
      1. it downloads `mbedtls-$VERSION.tar.bz2` from the GitHub release and checks it;
      2. it removes `third_party/mbedtls`;
      3. it copies that list in, with `find DIR -type f \( -name '*.c' -o -name '*.h' \)` per directory, keeping each file's path. Recursive, since the public headers are in subdirectories (`include/mbedtls/`, `include/mbedtls/private/`, `tf-psa-crypto/include/psa/`, `tf-psa-crypto/include/tf-psa-crypto/`, `…/mbedtls/private/` and so on): `-maxdepth 1` copies 188 files and no public header. The source directories have no subdirectory, so this gives exactly Fact 7's 281.

      It's the only way the tree changes. The script's header names the list, and why each directory is there.
    - **`build.sh`:**
      - **The compile:** `MBEDTLS_SOURCES` is the 110 `.c` files of `library`, `tf-psa-crypto/core`, `drivers/builtin/src`, `extras`, `platform` and `utilities`. Each compiles with `$RUNTIME_CC -std=c99 -O2 -Wall -Wextra -D_FILE_OFFSET_BITS=64` and Fact 7's ten private include directories.
      - **The objects:** `.build/mbedtls/DIR_NAME.o`, named from the path, so a later release that repeats a base name still builds. They're the same for both kinds of build, with no `-g`, like the runtime.
      - **When:** in parallel (`xargs -P "$(nproc)"`), and only when `.build/mbedtls/stamp` is missing or a file in `third_party/mbedtls` is newer than it.
      - **`FLAGS`** gains `-isystem` for the three public directories: `third_party/mbedtls/include`, `third_party/mbedtls/tf-psa-crypto/include` and `third_party/mbedtls/tf-psa-crypto/drivers/builtin/include`.
      - **The links:** `bin/rig` and `bin/unit-tests` link `.build/mbedtls/*.o`.
      - **Warnings:** a warning in mbedTLS fails nothing, but is shown. Today there's none (Fact 7).
    - **The default configs, unmodified:** `include/mbedtls/mbedtls_config.h` and `tf-psa-crypto/include/psa/crypto_config.h`.
    - **Renovate** tracks `scripts/get_mbedtls.sh` on `Mbed-TLS/mbedtls` releases, held to `4.1.x` (the LTS line), behind dashboard approval, as LLVM is. Its note lists:
      - update `SHA256=`;
      - run the script;
      - change `third_party/README.md`'s mbedTLS and TF-PSA-Crypto versions;
      - check that the release's `library/Makefile` and `crypto-library.make` still compile the same directories.
14. **The live test's tag (Settled 2):** `rig_source https://github.com/WoozChucky/rig v0.2.0 sha256-7a9c4ddd4f0108b3dc687154b4cc86edcaae6c3bb7fee3c7dd0a7e3ed1b0b663` (Fact 8), until #256's `rig-json v0.1.0` replaces it.

## Review Focus

1. **Redirect handling across hosts.**
   - Cases: GitHub's `302` to codeload; a renamed repository's `301` then `302`; gitea.com's relative `Location`; a `Location` with a query; a loop; a downgrade to `http://`.
   - Each must follow the same rule on both hosts. WinHTTP must never follow one itself.
   - Tests: Task 3's `https_get_redirects`, Task 5's `network_fetch_github`.
2. **Truncated or hostile answers on Linux.**
   - Cases: a chunk size of `ffffffffffffffff`; a header block with no end; `Content-Length` larger than the data; a server that never closes; an answer of 2 GiB.
   - Each must be a bounded error, never a hang past the timeouts, an overflow or an allocation past the limit.
   - Tests: Task 3's `http_parse_refusals`, and Task 4's local-server tests.
3. **TLS really verifies.**
   - A wrong host, an untrusted root, an expired certificate and a missing hostname must all fail. Nothing may set `VERIFY_OPTIONAL` or `NONE`, and `set_hostname` must always run.
   - Tests:
     - Task 4's `tls_failure_reasons` (the mapping);
     - Task 5's `network_untrusted_ca` (Linux, live, with `SSL_CERT_FILE`);
     - the reviewer reads the `mbedtls_ssl_conf_authmode` call and its neighbours;
     - Windows is covered only by the mapping (Settled 4).
4. **The core never reaches the network.**
   - A later edit that calls `https_get`, or #253's `fetch_files`, from `load.cpp` or `driver.cpp` must fail a test.
   - Tests: Task 3's `network_code_stays_in_its_files` and `network_refused_unless_permitted`, and Task 5's `build_and_check_stay_offline`.
5. **A lock the hosts' rules change.**
   - Cases: a hand-written line with `.git`, a trailing `/` or upper-case host letters; a `gitea` marker on a known host; a tag named `gitea`; a tag with `/` or `#`.
   - Each must give a lock that reads the same back, and a URL the host serves.
   - Tests: Task 1's `lock_gitea_marker`, `host_archive_url_rules` and `lock_set_dependency_gitea_column`.

---

### Task 1: Hosts, URLs and the lock's `gitea` marker

**Spec sections:**
- **10.9 "Hosts"** (new): the four known hosts and their archive URLs, GitLab's nested groups, `--gitea` and its marker, the URL's normal form, and Decision 10's refusals.
- **10.9:** the lock's EBNF gains `[ blank "gitea" ]` (Decision 3).
- **10.1:** the usage line becomes `rig get [--gitea] URL@TAG [as NAME]`, as `main.cpp`'s does in this task (the runner's usage case says it's spec 10.1's). Task 5 changes the rest of 10.1.
- **9.3:** the messages.

**Files:**
- Create: `src/net.h`, `src/net.cpp` (the `Url` part), `tests/unit/test_net.cpp`.
- Modify:
  - `src/all.cpp`;
  - `src/load.h`, `src/load.cpp` (the marker, in `project_read_lock`);
  - `src/package.h`, `src/package.cpp` (`host_archive_url`, `repo_url_normal`, the marker in `lock_set_dependency`, `--gitea` in `command_get`, and the unknown-host and known-host refusals in `fetch_files`; a known host still gives #253's "can't fetch https:// URLs yet" until Task 5);
  - `src/main.cpp` (the usage);
  - `tests/runner.cpp` (the new cases, and the usage pinned at `:3255-3262`), `tests/unit/unit.cpp`, `tests/unit/test_load.cpp`, `tests/unit/test_package.cpp`;
  - `CONTRIBUTING.md` (the usage), `docs/rig-spec.md`.

**Interfaces:**
- Consumes: #253's `Lock_Dependency`, `project_read_lock`, `lock_set_dependency`, `fetch_files` and `command_get`.
- Produces:
```cpp
// net.h
struct Url {
    String host;  // ASCII, lowercase
    u16 port;     // 443 unless given
    String path;  // starts with '/', with its query, without a fragment; escaped as it goes on the wire
};
bool url_parse(Arena *a, String text, Url *url, String *why);         // Decision 4; *why names the text
String url_text(Arena *a, const Url *url);                            // https://host[:port]path, ":443" left out
bool url_resolve(Arena *a, const Url *base, String reference, Url *out, String *why);  // RFC 3986 5.2
// load.h: Lock_Dependency gains `bool gitea;`
// package.h
// The lock's form of a repository URL: lowercase host, no trailing '/' or ".git"; false with *why (Decision 2).
bool repo_url_normal(Arena *a, String url, String *normal, String *why);
// The archive URL of repo_url@tag (Decision 2); false with *why, one of Decision 10's sentences.
// `from_get`: the unknown-host and known-host refusals in rig get's words (naming --gitea), else in a
// lock line's (rig fetch), since Decision 10 words them differently.
bool host_archive_url(Arena *a, String repo_url, String tag, bool gitea, bool from_get, String *archive_url,
                      String *why);
// fetch_files gains `bool gitea, bool from_get` after `tag`, passed to host_archive_url.
```

- [ ] **Step 1: Write the failing tests.**
  - `test_net.cpp`:
    - `url_parse_rules`:
      - `https://GitHub.com/a/b` gives host `github.com`, port 443, path `/a/b`;
      - `https://h:8443/x?q=1#f` gives port 8443 and path `/x?q=1`;
      - `https://h` gives path `/`;
      - refused, each with its message: `http://h/x` → `'http://h/x' isn't an https:// URL; rig fetches only over HTTPS`; `https://me@h/x` → `… holds a user name; rig fetches only public repositories`; `https://h:0/`, `https://h:70000/` and `https://[::1]/`; `https://hé.org/`.
    - `url_resolve_references`, against `https://gitea.com/gitea/act_runner/archive/v1.tar.gz`:
      - `/gitea/runner/archive/v1.tar.gz` → `https://gitea.com/gitea/runner/archive/v1.tar.gz`;
      - `https://codeload.github.com/o/r/tar.gz/refs/tags/v1`, as is;
      - `//other.org/p` → `https://other.org/p`;
      - `x.tar.gz` → `…/archive/x.tar.gz`;
      - `../y` → `…/act_runner/y`;
      - `?q` → `…/v1.tar.gz?q`;
      - `http://h/p` is refused: `a redirect to 'http://h/p', which isn't https://`.
  - `test_package.cpp`:
    - `host_archive_url_rules`:
      - `https://github.com/WoozChucky/rig-json` + `v0.1.0` → `https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz`;
      - `https://gitlab.com/a/b/c` + `v1` → `https://gitlab.com/a/b/c/-/archive/v1/c-v1.tar.gz`;
      - GitLab + `release/1.0` → `…/-/archive/release/1.0/c-release-1.0.tar.gz`;
      - `https://codeberg.org/dnkl/tllist` + `1.1.0` → `https://codeberg.org/dnkl/tllist/archive/1.1.0.tar.gz`;
      - gitea.com likewise;
      - `https://git.example.org:3000/me/x` with `gitea` → `https://git.example.org:3000/me/x/archive/v1.tar.gz`;
      - tag `v1#2` → `…/v1%232.tar.gz`;
      - every Decision 10 refusal, exactly: an unknown host, GitHub with 1 or 3 segments, GitLab with a `-` segment, and `gitea` with `codeberg.org`.
    - `repo_url_normal_rules`: `https://GitHub.com/o/r.git/` → `https://github.com/o/r`.
    - `lock_set_dependency_gitea_column`:
      - a lock with `a`, `b`, and a new `c` with `gitea` comes out aligned, with the marker column padded on `a`'s and `b`'s lines and no trailing spaces;
      - replacing `c` with a line without `gitea` drops the column.
  - `test_load.cpp`, `lock_gitea_marker`:
    - `x https://h/o/r gitea v1 sha256-<64>` reads with `gitea` true and tag `v1`;
    - `x https://h/o/r gitea sha256-<64>` reads as the tag `gitea`;
    - `… gitea v1 sha256-<64> via a` keeps `via`;
    - `x file://m gitea v1 sha256-<64>` → `rig.lock:2: 'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe url_` and `bin\unit-tests.exe host_archive`. Expected: compile errors, since `url_parse` is undeclared.
- [ ] **Step 3: Implement** Decisions 2, 3, 4 and 10's host messages. Then the runner cases, in `.build/tests/lock/CASE/`:
  - `get_unknown_host`: `rig get https://git.example.org/me/rig-x@v1` gives Decision 10's message, exits 1, and writes no lock;
  - `get_gitea_on_a_known_host`: `rig get --gitea https://codeberg.org/o/r@v1` gives its refusal;
  - `fetch_unknown_host`: a lock line on `git.example.org` without the marker gives the lock form of the message, and exits 1;
  - `COMMAND_CASES`: `rig get --gitea` exits 2 with the usage.
- [ ] **Step 4: Write the spec, then run the tests.** Write the sections above. Then run both hosts' full commands. Expected: all pass, #253's lock tests unchanged.
- [ ] **Step 5: Commit.** `git commit -m "Build tag archive URLs for GitHub, GitLab and Gitea hosts"`, then push.

### Task 2: Vendor mbedTLS 4.1.2, build it on Linux, link WinHTTP on Windows

**Spec sections:** none. The release archive's contents are in `CONTRIBUTING.md` (Releasing).

**Files:**
- Create:
  - `scripts/get_mbedtls.sh`;
  - `third_party/mbedtls/**`: Decision 13's list, about 283 files, all written by the script.
- Modify:
  - `build.sh` (Decision 13);
  - `build.bat` (`-lwinhttp` in `SYSTEM_LIBS`, `:92`);
  - **`third_party/README.md`:**
    - the table gains two rows, `mbedtls/LICENSE` → `LICENSE-MBEDTLS.txt` and `mbedtls/tf-psa-crypto/LICENSE` → `LICENSE-TF-PSA-CRYPTO.txt`, both in the Linux archive only;
    - a paragraph says `mbedtls/` is upstream's source of mbedTLS 4.1.2 and TF-PSA-Crypto 1.1.2, the subset Decision 13 names, refreshed only by the script, and taken under Apache-2.0;
  - `scripts/package_linux.sh`:
    - `files=` gains `LICENSE-MBEDTLS.txt LICENSE-TF-PSA-CRYPTO.txt`;
    - the two copies are `cp third_party/mbedtls/LICENSE "$stage/pack/LICENSE-MBEDTLS.txt"` and `cp third_party/mbedtls/tf-psa-crypto/LICENSE "$stage/pack/LICENSE-TF-PSA-CRYPTO.txt"`;
    - the header comment lists them;
  - `CONTRIBUTING.md` (`:121`'s list of the archives' files, and the build's needs: `bzip2` only for the script);
  - `renovate.json`;
  - `tests/unit/test_net.cpp`.

**Interfaces:**
- Produces:
  - the objects in `.build/mbedtls/`;
  - Decision 13's three `-isystem` directories in Linux's `FLAGS`, so that `net_linux.cpp` (Task 4) can `#include "mbedtls/ssl.h"`, `"mbedtls/x509_crt.h"` and `"psa/crypto.h"`;
  - `winhttp.lib` in Windows' links.

- [ ] **Step 1: Vendor.**
  - Write `get_mbedtls.sh`: POSIX sh, `set -e`, with Decision 13's `VERSION=` and `SHA256=`.
    - A temporary directory is removed on exit (and on `INT TERM HUP`, as `package_linux.sh` does).
    - It runs `sha256sum -c`, `tar -xjf`, then copies Decision 13's list.
    - At the end it checks that `third_party/mbedtls` holds 110 `.c` files in the compiled directories, so a release that moved files fails loudly.
  - Run it in WSL.
  - Commit only what it writes: `git commit -m "Vendor mbedTLS 4.1.2 LTS for HTTPS on Linux"`. That way the review can check this commit by running the script again and seeing `git diff --exit-code third_party/mbedtls` pass.
- [ ] **Step 2: Write the failing test.** In `test_net.cpp`, by host:
  - **Linux,** `mbedtls_is_built_in`:
    - `MBEDTLS_VERSION_STRING` is `"4.1.2"`, and `TF_PSA_CRYPTO_VERSION_STRING` is `"1.1.2"`;
    - `psa_crypto_init() == PSA_SUCCESS`;
    - `psa_hash_compute(PSA_ALG_SHA_256, "abc", …)` gives 32 bytes equal to #253's `sha256` (`base.h`) of `"abc"`, `ba7816bf…20015ad`.
  - **Windows,** `winhttp_is_linked`: `WinHttpCheckPlatform()` is `TRUE`.
- [ ] **Step 3: Run it to see it fail.** Run `./build.sh` in WSL and `build.bat`. Expected: Linux fails to compile, since `mbedtls/version.h` isn't found; Windows fails to link, with an unresolved `WinHttpCheckPlatform`.
- [ ] **Step 4: Change the builds and packaging** (Decision 13, and the files above). The renovate rule is:
  - a `customManagers` regex on `^scripts/get_mbedtls\.sh$` (`VERSION=`);
  - `depNameTemplate: Mbed-TLS/mbedtls`, `extractVersionTemplate: ^mbedtls-(?<version>.+)$`, `allowedVersions: /^4\.1\./`;
  - `dependencyDashboardApproval`, with Decision 13's `prBodyNotes` checklist.
- [ ] **Step 5: Run the tests.** Run both hosts' full commands, then in WSL:
  - `touch third_party/mbedtls/tf-psa-crypto/core/psa_crypto.c && ./build.sh`: it recompiles mbedTLS;
  - `./build.sh` again: it doesn't;
  - `scripts/package_linux.sh`, then `tar -tzf dist/rig-linux-x64.tar.gz | grep -E '^LICENSE-(MBEDTLS|TF-PSA-CRYPTO)\.txt$'` shows both.
  Expected: all pass, and no warning from mbedTLS's compile.
- [ ] **Step 6: Commit.** `git commit -m "Build mbedTLS into rig on Linux and link WinHTTP on Windows"`, then push.

### Task 3: HTTP answers, redirects, the network's messages and its gate

**Spec sections:** **10.9 "The network"** (new): HTTPS only; at most 5 redirects, each to `https://`; Decision 5's request and its no-retry rule; the error kinds. **9.4:** the limits (5 redirects, 30 s to connect, 60 s without data, 64 KiB of headers, 1 GiB fetched).

**Files:**
- Modify: `src/net.h`, `src/net.cpp`, `src/package.cpp` (`net_permit()` in `command_get` and `command_fetch`), `tests/unit/test_net.cpp`, `docs/rig-spec.md`.

**Interfaces:**
- Consumes: Task 1's `Url`, `url_parse`, `url_resolve` and `url_text`; #253's `ARCHIVE_MAX_BYTES`.
- Produces:
```cpp
// net.h
struct Http_Response {
    s32 status;
    String location, content_encoding, retry_after;  // empty when absent
    String body;
};
enum Net_Failure_Kind { NET_NO_CONNECTION, NET_TLS, NET_ANSWER };
struct Net_Failure { Net_Failure_Kind kind; String reason; };  // reason: one of Decision 9's sentences
// One GET of `url`, no redirect followed, at most `limit` bytes of body: the host's transport (Task 4).
typedef bool (*Net_Get_Once)(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure);
struct Net_Result {
    bool ok;
    String body;     // when ok
    s32 status;      // the last HTTP status, 0 when none came
    String last_url; // the URL asked last (a redirect's target, answered or not)
    String why;      // when !ok: Decision 9's reason
};
// GET `url`, following Decision 5's redirects; `get_once` is net_get_once but in tests.
Net_Result https_get(Arena *a, String url, u64 limit, Net_Get_Once get_once);
void net_permit();                                     // Decision 11
extern bool net_assert_permitted;                      // true in rig; a test sets it false to see the refusal
String http_request_text(Arena *a, const Url *url);    // Linux's request bytes (Decision 5)
// The whole of an answer from `host` read until the close (Decision 6); false with *why, Decision 9's
// reason as it is: `the answer was cut short`, `it's larger than …`, or `HOST's answer isn't HTTP rig
// reads: WHY`. (`host` names the server in that last one only, so the transport passes *why on as it is.)
bool http_parse_response(Arena *a, String host, String raw, u64 limit, Http_Response *response, String *why);
String http_status_reason(Arena *a, s32 status, String retry_after);  // Decision 9's HTTP sentences
```

- [ ] **Step 1: Write the failing tests** (`test_net.cpp`):
  - `http_request_text_exact`: for `https://codeberg.org/dnkl/tllist/archive/1.1.0.tar.gz` it's exactly `GET /dnkl/tllist/archive/1.1.0.tar.gz HTTP/1.1\r\nHost: codeberg.org\r\nUser-Agent: rig/VERSION\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n`, with VERSION the stamp's. A port other than 443 is in `Host`.
  - `http_parse_bodies`:
    - `Content-Length: 5`, then `hello`;
    - chunked `5;ext=1\r\nhello\r\n6\r\n world\r\n0\r\nX-T: 1\r\n\r\n` → `hello world`;
    - mixed-case header names;
    - bare-LF lines;
    - a `100 Continue` before the `200`;
    - neither length → the bytes to the end;
    - `Transfer-Encoding: chunked` beside a `Content-Length`, where the chunks win;
    - a `302`'s `Location` and a `429`'s `Retry-After` read.
  - `http_parse_refusals`, each with its `why`:
    - `HTTP/1.1 2x` (no status) and `ICY 200 OK`;
    - a header block with no end, and one past 64 KiB;
    - a folded header;
    - `Transfer-Encoding: gzip, chunked`;
    - `Content-Length: 5` and `Content-Length: 6` together;
    - `Content-Length: 10` with 4 bytes → `the answer was cut short`;
    - a chunk size `ffffffffffffffff`, or past the data → cut short;
    - a missing final chunk;
    - a body past `limit` → `it's larger than 1 GiB, which rig doesn't fetch` (tested with `limit` 8, whose text says `8 bytes`, through `archive_size_text`).
  - `https_get_redirects`, with a fake `Net_Get_Once` that serves a table of URL → answer and records the URLs asked:
    - GitHub's `302` to codeload, then `200`: the body, and `last_url` is codeload's;
    - `301` → `302` → `200`;
    - a relative `Location`;
    - `303`, `307` and `308` each followed;
    - 5 redirects then `200` passes, while 6 → `more than 5 redirects`;
    - a `Location` to `http://` is refused, and nothing more is asked;
    - a `302` with no `Location`.
  - `https_get_failures`:
    - `404` → `ok` false, `status` 404, and `why` `HTTP 404 (not found)`;
    - `429` with `Retry-After: 60` → `HTTP 429 (too many requests); try again later in 60 seconds`;
    - `403`;
    - `503`;
    - `Content-Encoding: br` → Decision 9's sentence;
    - a transport failure (`NET_TLS`, a reason) passes through as `why`.
  - `network_refused_unless_permitted`: before `net_permit()`, `https_get` gives `rig opens network connections only for rig get and rig fetch` and never calls its transport. The assertion is skipped in this test through the test hook `net_assert_permitted` (a `bool`, true in rig). Nothing undoes `net_permit()`, and the tests run in the order they're defined (Fact 10), so this test is defined in `test_net.cpp` before every test that calls `net_permit()`, `https_get_redirects` and `https_get_failures` among them.
  - `network_code_stays_in_its_files`: for every file in `src/` but `net.h`, `net.cpp`, `net_windows.cpp`, `net_linux.cpp`, `package.h`, `package.cpp` and `all.cpp`, none of these appears in its text: `https_get`, `net_get_once`, `net_permit`, `Net_Get_Once`, `fetch_files`, `"net.h"`, `"package.h"`, `winhttp`, `WinHttp`, `mbedtls`, `psa_crypto`, `getaddrinfo`, `socket(`, `command_get`, `command_fetch`. `main.cpp` alone may name `"package.h"`, `command_get` and `command_fetch`, which it includes and calls today (Fact 2). A failure names the file and the word.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe http_` and `bin\unit-tests.exe network_`. Expected: compile errors.
- [ ] **Step 3: Implement** Decisions 5, 6, 9 and 11 in `net.cpp`, with `net_permit()` called first thing in `command_get` and `command_fetch` (`package.cpp`).
- [ ] **Step 4: Write the spec, then run the tests.** Run both hosts' full commands. Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "Parse HTTP answers and follow redirects for rig's network code"`, then push.

### Task 4: The transports: WinHTTP and mbedTLS

**Spec sections:** 10.9 "The network" gains the hosts' parts:
- **Windows:** WinHTTP, the system's proxy settings, its certificate store and TLS.
- **Linux:** mbedTLS 4.1.2 LTS with TF-PSA-Crypto; the CA certificate files in Decision 7's order, `SSL_CERT_FILE` and `/etc/ssl/certs`; no proxy.
- **Both:** TLS 1.2 or 1.3, and the host's name checked against its certificate.

**Files:**
- Create: `src/net_windows.cpp`, `src/net_linux.cpp`, `tests/net/untrusted-ca.pem`. It's a self-signed P-256 certificate, `CN=rig-test-untrusted`, valid for 100 years, made with `openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -subj /CN=rig-test-untrusted -days 36500 -keyout /dev/null -out tests/net/untrusted-ca.pem`. The recipe goes in `CONTRIBUTING.md`'s list of test files.
- Modify: `src/net.h`, `src/net.cpp` (`ca_bundle_candidates`), `src/all.cpp`, `tests/unit/test_net.cpp`, `docs/rig-spec.md` (10.9 "The network"), `CONTRIBUTING.md` (the certificate's recipe).

**Interfaces:**
- Consumes: Task 3's `Http_Response`, `Net_Failure`, `http_request_text` and `http_parse_response`; Task 2's build.
- Produces:
```cpp
// net_windows.cpp / net_linux.cpp, each its host's; https_get's transport in rig
bool net_get_once(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure);
// net_windows.cpp: a WinHTTP error and the secure-failure flags as Decision 9's failure (pure)
Net_Failure winhttp_failure(Arena *a, u32 error, u32 secure_flags, String host);
// net_linux.cpp: an mbedTLS error and verify flags as Decision 9's failure (pure)
Net_Failure tls_failure(Arena *a, int error, u32 verify_flags, String host);
// net.cpp (both hosts, pure): where Linux looks for CA certificates, in order (Decision 7)
Array<String> ca_bundle_candidates(Arena *a, String ssl_cert_file);
```

- [ ] **Step 1: Write the failing tests** (`test_net.cpp`):
  - `ca_bundle_candidates_order`: `""` gives Go's six files, then `/etc/ssl/certs`. `"/x.pem"` gives `/x.pem` alone.
  - **Windows,** `winhttp_failure_reasons`: Fact 6's errors and flags, and `12182`, each give Decision 9's sentence, exactly.
  - **Linux,** `tls_failure_reasons`: Fact 7's errors and flags each give Decision 9's sentence, exactly.
  - **The local-server tests** use a test helper, `test_server_start(const char *reply, s64 count, u16 *port)`. It's a thread (`CreateThread` with Winsock, or `pthread` with BSD sockets) that listens on `127.0.0.1:0` and serves every connection until the test stops it (WinHTTP connects again after a failed handshake): it reads up to 4 KiB, writes `reply`, then reads until the client closes, at most 10 s, so it sends no reset, and it gives up after 30 s with no connection. The refusal test needs no server: it binds a port, closes it, and connects to it. Each test calls `net_permit()`.
    - `net_connection_refused`: a port bound, then closed, then asked → `NET_NO_CONNECTION`, `127.0.0.1 refused the connection`.
    - `net_tls_alert`: the reply is the fatal alert `15 03 03 00 02 02 28`.
      - On Linux, with `SSL_CERT_FILE` set to `tests/net/untrusted-ca.pem` for the test (restored after): `NET_TLS`, `a TLS failure: the handshake with 127.0.0.1 failed`.
      - On Windows: `NET_TLS`, `a TLS failure: the handshake with 127.0.0.1 failed` too (Fact 6: WinHTTP's `12175` with the channel's flag). The test server reads until the client closes, so it sends no reset, which would be `12030`.
    - `net_plain_http_answer`: the reply is `HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nplain`, with the same expectations as `net_tls_alert`. A TLS client never takes plain HTTP.
    - **Linux,** `net_missing_ca_file`: `SSL_CERT_FILE=/nonexistent.pem` against the alert server → `a TLS failure: SSL_CERT_FILE names '/nonexistent.pem', which holds no certificate rig can read`. The TCP connect comes first, so the server is needed.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe net_` and `bin/unit-tests tls_`. Expected: compile errors, since `net_get_once` is undeclared.
- [ ] **Step 3: Implement** Decisions 7 and 8.
- [ ] **Step 4: Run the tests.** Run both hosts' full commands. The `debian:stable-slim` image has no CA bundle, but no unit test needs one. Check that by running, in WSL, `docker run --rm -v "$PWD:/rig" -w /rig debian:stable-slim bin/unit-tests net_`, if Docker is there. Otherwise note it for CI. Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "Fetch over HTTPS with WinHTTP on Windows and mbedTLS on Linux"`, then push.

### Task 5: `rig get` and `rig fetch` over HTTPS, the live tests, and the docs

**Spec sections:**
- **10.1:** the paragraphs on `get` and `fetch` say `https://` and its hosts (the usage line has `[--gitea]` since Task 1). The "yet" sentences go, there and in 10.9's **Fetching** and **Getting a library**.
- **10.9:** fetching over HTTPS: what is downloaded (the archive URL of Task 1), Decision 10's messages, and offline builds unchanged.
- **9.3:** the messages.

**Files:**
- Modify:
  - `src/package.cpp` (the `https://` branch of `fetch_files`; Decision 10's messages; #253's "can't fetch https:// URLs yet" goes);
  - `src/main.cpp`, `CONTRIBUTING.md` (usage, `RIG_NETWORK_TESTS`, the network cases);
  - `tests/runner.cpp`;
  - `.github/workflows/ci.yml` (`:52`, `:78`), `.github/workflows/release.yml` (`:157`, `:236`);
  - `docs/rig-spec.md`, `site/features.md`, `README.md`.
- Create: `tests/projects/fetched_from_github/rig.lock`, holding only Decision 14's line, used by `network_fetch_github`. (It's not a runner-fetched project: it has no `fetch.out`, #253 Decision 15.)

**Interfaces:**
- Consumes: Task 1's `host_archive_url` and `repo_url_normal`, Task 3's `https_get` and `Net_Result`, Task 4's `net_get_once`, and #253's `archive_files`.
- Produces: the user-visible commands. No new functions for later tasks.

- [ ] **Step 1: Write the failing runner cases.**
  - **Offline,** always run:
    - `get_no_connection`: `rig get --gitea https://127.0.0.1:1/me/rig-x@v1` → exactly `rig: error: cannot fetch https://127.0.0.1:1/me/rig-x/archive/v1.tar.gz: 127.0.0.1 refused the connection`. It exits 1, with no lock written and nothing in the cache.
    - `build_and_check_stay_offline`: a project whose lock has `json https://github.com/WoozChucky/rig-json v0.1.0 sha256-0f…` and an empty cache.
      - `rig build main.rig` and `rig check main.rig`, with `main.rig` = `#import "json"; main :: () {}`, each give #253's `'json' (v0.1.0) isn't in the cache; run rig fetch`.
      - The cache stays empty: no `sha256-*` and no `.partial-*`.
    - #253's `fetch_https_not_yet` and `get_refusals`' `https` and `https-as` entries are removed.
  - **Network** (Decision 12):
    - `network_fetch_github`: `rig fetch` in a copy of `tests/projects/fetched_from_github` prints `fetched rig_source v0.2.0` and exits 0. `CACHE/sha256-7a9c4ddd…b663/VERSION` holds `0.2.0\n` (checked in the probe), and no `.partial-*` is left. A second `rig fetch` prints nothing.
    - `network_missing_tag`: the lock line with `v9.9.9` and any checksum → exactly `rig: error: 'rig_source' (v9.9.9): https://github.com/WoozChucky/rig has no tag 'v9.9.9', or isn't a public repository (HTTP 404 from https://codeload.github.com/WoozChucky/rig/tar.gz/refs/tags/v9.9.9)`, exit 1.
    - `network_get_needs_a_module`: `rig get https://github.com/WoozChucky/rig@v0.2.0` → `rig: error: https://github.com/WoozChucky/rig/archive/refs/tags/v0.2.0.tar.gz: it has no module.rig in its top directory, so it's no Rig module` (#253's message), exit 1, with no lock written. That's the whole of `get`'s network path until #256.
    - **Linux,** `network_untrusted_ca`: `network_fetch_github`'s lock with `SSL_CERT_FILE=@ROOT@/tests/net/untrusted-ca.pem` → `rig: error: 'rig_source' (v0.2.0): cannot fetch https://github.com/WoozChucky/rig/archive/refs/tags/v0.2.0.tar.gz: a TLS failure: github.com's certificate isn't signed by an authority this system trusts`, exit 1.
- [ ] **Step 2: Run them to see them fail.** Run `bin\run-tests.exe` with `RIG_NETWORK_TESTS=required`. Expected: the new cases fail with #253's "can't fetch https:// URLs yet".
- [ ] **Step 3: Implement** the `https://` branch:
  1. `fetch_files` → `host_archive_url`;
  2. `https_get(…, ARCHIVE_MAX_BYTES, net_get_once)`;
  3. a 404 or 410 → Decision 10's tag message, any other failure → `cannot fetch ARCHIVE_URL: WHY`;
  4. `archive_files`, with `*source` = ARCHIVE_URL.

  `rig get` writes `repo_url_normal`'s URL and the `gitea` marker. Its `https://` branch reads the files first, as its `file://` one does (Fact 1), so the `module.rig` check, the name from the library's own lock and the checksum apply to both. Then add the runner's `RIG_NETWORK_TESTS` gate (Decision 12, documented in its header and in `CONTRIBUTING.md` beside `RIG_DEBUGGER_TESTS`), and set it in both workflows.
- [ ] **Step 4: The docs.**
  - **`site/features.md`:** #253's **Libraries** bullet says `rig get https://github.com/OWNER/REPO@TAG`, names the four hosts and `--gitea`, and says that fetching is HTTPS only, through WinHTTP or mbedTLS, with builds never using the network.
  - **`README.md`:** one line after **Programs and modules**: `- **Libraries:** \`rig get https://github.com/OWNER/REPO@TAG\` locks a library in \`rig.lock\` by its files' checksum, \`rig fetch\` fills the cache over HTTPS, and builds stay offline.`
  - Finish the `## Changed` list.
- [ ] **Step 5: Run the tests.** Run both hosts' full commands with `RIG_NETWORK_TESTS=required`, and once without it, which shows the network cases' `SKIP`s: four on Linux, three on Windows, which has no `network_untrusted_ca`. Then run both release builds with both test programs, `scripts/package_linux.sh`, and `cd site && npm ci && npm run docs:build`. Expected: everything passes.
- [ ] **Step 6: Commit.** `git commit -m "Fetch libraries over HTTPS in rig get and rig fetch"`, then push. The independent review of the whole branch follows. The PR stays a draft, for the maintainer to mark ready.

## Not in this plan

- **Self-hosted GitLab** (any host but gitlab.com): the issue names only gitlab.com. A `--gitlab` like `--gitea` would be its own issue.
- **Private repositories, tokens, proxies on Linux, and retries:** non-goals, or Decision 5.
- **Revocation checks** (OCSP/CRL) on either host.
- **A progress display** for long downloads.
- **`rig get` of a real Rig library over HTTPS, `via`, `rig remove` and `rig vendor`:** #255 and #256. #256 replaces `rig_source` with `rig-json v0.1.0` in the live tests.
- **Trimming mbedTLS's config** (no server, no DTLS, and so on): the default configs are kept, so the vendored tree stays byte-identical to the release. Linking every object costs little (Fact 7).

## Limitations found

1. **On Windows a connection reset in the handshake** comes back from WinHTTP as `12030`, which it gives for any lost connection, so it's reported as `the connection to HOST was lost`, not as a TLS failure (Fact 6). A fatal alert or plain HTTP from a server that then waits for the client is `12175` with the channel's flag, the handshake's failure, as on Linux.
2. **DNS has no timeout of rig's on Linux.** `getaddrinfo` waits as long as the system resolver does (about 5 s per try with glibc's defaults).
3. **Slash tags** (`release/1.0`) follow each host's documented routes, and are tested only against the URL shapes. No public repository with such a tag was found to probe.
4. **A `#run` in the user's own program** can still open sockets through `#foreign`. That's the program's doing, not rig's, and the anti-goal is about rig's own build.

## Questions for the maintainer

None open. The four questions below were answered: see "Settled by the maintainer".

### As asked

1. **mbedTLS 3.6 LTS is supported only until March 2027** (its `BRANCHES.md`). 4.1 LTS (March 2026) is supported until March 2029.
   - **(a) 3.6.8 now, as the issue decides,** with a `dependencies` issue to move to 4.1 LTS before March 2027.
     - The client is one file (`net_linux.cpp`), so the move mostly changes the vendored tree and its build.
     - 4.x splits the crypto into TF-PSA-Crypto and drops the legacy RNG API, so it's a few hours, not a bump.
   - **(b) 4.1 LTS now.** One migration fewer, but it departs from a binding decision, and 4.x's build layout is unprobed here.
   - **(c) 3.6.8, and decide nearer March.**
   - **Recommendation: (a).**
2. **Which public tag should the live CI test fetch until `rig-json` exists?**
   - **(a) `https://github.com/WoozChucky/rig` at `v0.2.0`:** 668 KB, yours, a release tag that won't be retagged or deleted, and it passes every entry rule (Fact 8). It asks only that the tag is kept.
   - **(b) A third party's small tag:** smaller, but out of your control. `jonschlinkert/is-odd`, for one, was renamed and now redirects.
   - **(c) A new tiny repository of yours** (`rig-fetch-test` with a `module.rig`): it could test `rig get`'s success too, but it's a new repository, and #256's rig-json will do that.
   - **Recommendation: (a)**, replaced by `rig-json v0.1.0` in #256.
3. **Should the runner's network tests run by default?**
   - **(a) Only with `RIG_NETWORK_TESTS=required`,** set by CI's two Linux steps, the release's Linux and Windows steps, and the local commands in this plan. An offline laptop or a sandbox stays green. Without it they're `SKIP`ped and counted, as debugger tests are without a debugger.
   - **(b) Always:** a run without a network fails.
   - **(c) Always, but skipped when the probe fails to connect:** a broken network and a broken rig then look the same.
   - **Recommendation: (a).**
4. **How should a real TLS failure be tested on Windows?** On Linux, the live test points `SSL_CERT_FILE` at an unrelated certificate and expects github.com to fail verification. Windows can't swap its certificate store for one process.
   - **(a) No live test on Windows:** the WinHTTP error mapping is unit-tested with Fact 6's codes and flags, and the local-server tests show a failed handshake is an error.
   - **(b) Also fetch from `self-signed.badssl.com` and `expired.badssl.com`** in the network tests, on both hosts. They're real, but third-party hosts the project doesn't control, and their certificates have broken before.
   - **Recommendation: (a).**

## Settled by the maintainer

1. **mbedTLS: 4.1 LTS now, not 3.6.** The plan uses the latest 4.1.x, **4.1.2** (with TF-PSA-Crypto 1.1.2), supported until March 2029.
   - This departed from the issue's first "mbedTLS 3.6 LTS" by the maintainer's decision; the issue now says 4.1 LTS, and its comment records the four answers. The spec and `third_party/README.md` name 4.1.2.
   - Fact 7 is its probe: checksum, layout, 110 files compiled with no warnings, TLS 1.3 to the five hosts with hostname checking.
   - What follows from it:
     - Decision 7: `psa_crypto_init` and no RNG setup; the session-ticket return read past;
     - Decision 13: the TF-PSA-Crypto directories, the include paths, the default configs, and Renovate held to `4.1.x`;
     - Task 2: `get_mbedtls.sh`, `build.sh`, `psa_hash_compute` in the test, and the two licence files in the Linux archive.
   - No follow-up to move versions is planned.
2. **CI tag:** `https://github.com/WoozChucky/rig` `v0.2.0` (Decision 14), until `rig-json v0.1.0` exists (#256).
3. **Network tests:** only with `RIG_NETWORK_TESTS=required` (Decision 12), set by CI's two Linux end-to-end steps, the release's Linux and Windows end-to-end steps, and this plan's local commands.
4. **Windows TLS failure:** unit tests of the WinHTTP error mapping only (`winhttp_failure_reasons`), with no live Windows TLS-failure test. Linux keeps its live `SSL_CERT_FILE` test.
