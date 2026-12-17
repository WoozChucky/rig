# Slim container image Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Publish `ghcr.io/woozchucky/rig:X.Y.Z-slim` and `:slim`, a distroless image holding a release's `rig`, `ld.lld`, runtime and modules, without `rig bindings`.

**Architecture:** A two-stage `docker/Dockerfile.slim` unpacks a release archive (checksum-checked by the workflow) on `debian:trixie-slim` and copies the files and `libz.so.1` onto `gcr.io/distroless/cc-debian13:nonroot`. `docker/test-image.sh` proves an image works. `.github/workflows/image.yml` builds, tests, and only then pushes; on pull requests it builds and tests without pushing.

**Tech Stack:** Docker (BuildKit), GitHub Actions on `ubuntu-latest`, GHCR, POSIX sh.

**Spec:** `docs/superpowers/specs/2026-12-17-container-image-design.md`

## Global Constraints

- Base images: `debian:trixie-slim` (stage 1) and `gcr.io/distroless/cc-debian13:nonroot` (stage 2), both pinned by digest (`image:tag@sha256:...`), so Renovate (`config:recommended`, Dockerfile manager on) updates them.
- Image layout: everything of the archive under `/opt/rig` except `libclang.so*` and `clang/`; `libz.so.1` in `/usr/lib/x86_64-linux-gnu/`; `PATH` begins with `/opt/rig`; `WORKDIR /work`; `ENTRYPOINT ["rig"]`; user `nonroot` (65532).
- OCI labels: `org.opencontainers.image.source=https://github.com/WoozChucky/rig`, `.version=X.Y.Z`, `.licenses=MIT`, `.description`.
- Tags: `ghcr.io/woozchucky/rig:X.Y.Z-slim` and `ghcr.io/woozchucky/rig:slim`; platform `linux/amd64` only.
- The archive is `rig-linux-x64.tar.gz` of release `vX.Y.Z`, checked against that release's `SHA256SUMS` before use.
- Workflow triggers: `release: types: [published]`; `workflow_dispatch` with input `version` (e.g. `0.6.0`); `pull_request` on paths `docker/**` and `.github/workflows/image.yml` (build and test the newest release, never push).
- Runner `ubuntu-latest`; permissions `contents: read`, `packages: write` (push job only needs write; PR runs never push).
- Nothing is pushed unless `docker/test-image.sh` passed on the built image.
- Hello world, as on the Install page: `puts :: (s: *u8) -> s32 #foreign libc;` / `main :: () { puts("Hello, World!"); }`.

## Review Focus

1. A mounted `/work` owned by another uid: `rig build` must fail with a clear "can't write" error, not hang; the docs say to pass `--user "$(id -u)"` (covered by the docs in Task 2; the test runs with `--user`).
2. `rig get`/`rig fetch` over HTTPS needs CA certificates: distroless has them; the test checks `/etc/ssl/certs/ca-certificates.crt` exists in the image (Task 1).
3. A release whose archive layout changes (a new top-level file) must still land in `/opt/rig`: the Dockerfile copies the whole unpacked tree minus the two exclusions rather than naming files (Task 1).
4. `version` input with a leading `v` (`v0.6.0`): the workflow strips it, so tags never become `vv0.6.0`/`v0.6.0-slim` (Task 2).
5. A checksum mismatch must stop the job before `docker build` (Task 2's step order).

---

### Task 1: The image and its test

**Files:**
- Create: `docker/test-image.sh`
- Create: `docker/Dockerfile.slim`
- Create: `docker/.dockerignore` is not needed: the build context is a temporary directory holding only the archive.

**Interfaces:**
- Produces: `docker/test-image.sh IMAGE VERSION` — exits 0 when the image works, non-zero with a message otherwise. `docker/Dockerfile.slim` built with `--build-arg VERSION=X.Y.Z` from a context directory containing `rig-linux-x64.tar.gz`.

- [ ] **Step 1: Write `docker/test-image.sh IMAGE VERSION`** (POSIX sh, `set -eu`), each check printing `ok: ...` or `FAIL: ...` and exiting 1 on the first failure:
  1. `docker run --rm IMAGE version` prints a line starting `rig VERSION `.
  2. In a fresh `mktemp -d` directory: write `hello.rig` (the Global Constraints source); `docker run --rm --user "$(id -u):$(id -g)" -v "$dir:/work" IMAGE build hello.rig --quiet` exits 0 and leaves `$dir/hello`; `docker run --rm --user "$(id -u):$(id -g)" -v "$dir:/work" --entrypoint /work/hello IMAGE` prints exactly `Hello, World!`.
  3. With an empty `h.h` in that directory: `docker run ... IMAGE bindings h.h -o out.rig` exits 1 and its stderr contains `rig bindings needs libclang`.
  4. `docker run --rm --entrypoint /opt/rig/rig IMAGE version` works (the entrypoint path is real) and the image has no `/opt/rig/libclang.so.23.1` and no `/opt/rig/clang` (check by `docker create` + `docker export IMAGE_CONTAINER | tar -t` listing, since there is no shell), and has `etc/ssl/certs/ca-certificates.crt`.
  5. Print the image's size (`docker image inspect -f '{{.Size}}'`) in MB.

- [ ] **Step 2: Run it against an image that can't pass, to see it fail**

Run: `sh docker/test-image.sh gcr.io/distroless/cc-debian13:nonroot 0.6.0` (on a machine with Docker: a GitHub runner via the PR of Task 2, or any Docker host)
Expected: `FAIL:` on check 1 (no `rig` there), exit 1.

- [ ] **Step 3: Write `docker/Dockerfile.slim`**
  - `ARG VERSION`; stage `unpack` FROM `debian:trixie-slim@sha256:...`: `COPY rig-linux-x64.tar.gz /tmp/`, extract into `/opt/rig`, `rm -rf /opt/rig/libclang.so* /opt/rig/clang`, and copy the real file behind `/usr/lib/x86_64-linux-gnu/libz.so.1` to a known path (e.g. `cp -L`).
  - Final stage FROM `gcr.io/distroless/cc-debian13:nonroot@sha256:...`: `COPY --from=unpack /opt/rig /opt/rig`, the `libz.so.1` copy to `/usr/lib/x86_64-linux-gnu/libz.so.1`, `ENV PATH=/opt/rig:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin`, `WORKDIR /work`, `USER nonroot`, `ENTRYPOINT ["rig"]`, the four OCI labels (version from `ARG VERSION`).
  - Look up the two digests with `docker buildx imagetools inspect` (or `crane digest`) for `linux/amd64`'s index digest and pin them.

- [ ] **Step 4: Build 0.6.0 and run the test**

Run (Docker host):
```sh
ctx=$(mktemp -d); gh release download v0.6.0 -R WoozChucky/rig -p rig-linux-x64.tar.gz -p SHA256SUMS -D "$ctx"
(cd "$ctx" && grep ' rig-linux-x64.tar.gz$' SHA256SUMS | sha256sum -c -)
docker build -f docker/Dockerfile.slim --build-arg VERSION=0.6.0 -t rig:0.6.0-slim "$ctx"
sh docker/test-image.sh rig:0.6.0-slim 0.6.0
```
Expected: `ok:` for all checks, size printed about 200 MB, exit 0.

- [ ] **Step 5: Commit**

```bash
git add docker/Dockerfile.slim docker/test-image.sh
git commit -m "feat(image): a slim distroless image of a Rig release"
```

### Task 2: The workflow and the docs

**Files:**
- Create: `.github/workflows/image.yml`
- Modify: `site/install.md` (new section `## Container image` after `## Install by hand`'s subsections, before `## Requirements`)

**Interfaces:**
- Consumes: `docker/Dockerfile.slim`, `docker/test-image.sh IMAGE VERSION` (Task 1).

- [ ] **Step 1: Write `.github/workflows/image.yml`** with the Global Constraints' triggers, `concurrency: group: image-${{ github.ref }}`, one job `slim` on `ubuntu-latest`, top-level `permissions: contents: read` and job-level `packages: write` only when not a PR. Steps in this order:
  1. Resolve `VERSION`: the release's tag (`github.event.release.tag_name`), the dispatch input, or for a PR the newest release (`gh release view --json tagName`); strip a leading `v`.
  2. `actions/checkout`.
  3. Download `rig-linux-x64.tar.gz` and `SHA256SUMS` of `vVERSION` into a temporary context directory with `gh release download`; check the archive's line with `sha256sum -c` — a mismatch fails the job here.
  4. `docker build -f docker/Dockerfile.slim --build-arg VERSION=$VERSION -t ghcr.io/woozchucky/rig:$VERSION-slim -t ghcr.io/woozchucky/rig:slim <context>`.
  5. `sh docker/test-image.sh ghcr.io/woozchucky/rig:$VERSION-slim $VERSION`.
  6. Unless `github.event_name == 'pull_request'`: `docker/login-action` to `ghcr.io` with `GITHUB_TOKEN`, then push both tags. `:slim` is pushed only when `VERSION` is the newest release (compare with `gh release view --json tagName`), so rebuilding an old release by hand doesn't move `:slim` back.
  7. Write the image size and tags to `$GITHUB_STEP_SUMMARY`.
  Pin third-party actions by full commit SHA with a version comment, as `ci.yml` does.

- [ ] **Step 2: Open the PR; the `pull_request` run is the test**

Run: push the branch, `gh pr create`, then `gh run watch` on the `image` run.
Expected: steps 1–5 green, step 6 skipped, summary shows `0.6.0-slim` and about 200 MB. Also check the run log shows the `sha256sum -c` line `rig-linux-x64.tar.gz: OK`.

- [ ] **Step 3: Write the `## Container image` section of `site/install.md`**: what the image is (`ghcr.io/woozchucky/rig:slim` and per-version tags; slim = no `rig bindings`, for which the full archive is needed), how to build a program with it:
```sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" ghcr.io/woozchucky/rig:slim build hello.rig
```
that the mounted directory must be writable by the user it runs as, that the programs it builds need glibc 2.38 or later where they run, and that it is `linux/amd64` only.

- [ ] **Step 4: Check the site builds**

Run: the docs workflow on the PR (or `npm ci && npm run build` in `site/` locally).
Expected: green; the Install page shows the new section.

- [ ] **Step 5: Commit and push**

```bash
git add .github/workflows/image.yml site/install.md
git commit -m "ci(image): build, test and publish the slim image of each release"
git push
```

### After merge (a maintainer, once)

Run the workflow by hand with `version: 0.6.0`; then in GitHub, Packages → `rig` → Package settings, set the visibility to Public.
