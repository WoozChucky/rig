# A slim container image of Rig

Status: approved design (short), 2026-12-17.

## Intent

The smallest image in which `rig` builds and runs Rig programs: `docker run` a build without installing Rig, and a
base for CI jobs and experiments. "Smallest and fastest" means small to pull; Rig's binaries are native, so start-up
needs nothing. This first image is **slim**: it leaves out `rig bindings`.

## What Rig needs, measured on 0.6.0

| File | Size (unpacked, already stripped) | In slim |
|---|---|---|
| `libclang.so.23.1` and `clang/` | 157 MB | no: only `rig bindings` uses them |
| `ld.lld` | 138 MB | yes |
| `rig` | 47 MB | yes |
| `modules/`, `rig_runtime.o`, licences | 6 MB | yes |

`rig` and `ld.lld` need glibc 2.38 or later (`libc.so.6`, `libm.so.6`, `ld-linux-x86-64.so.2`), `libstdc++.so.6`,
`libgcc_s.so.1`, and `ld.lld` also `libz.so.1`. `rig build` links programs against glibc's `libc.so.6` and `libm.so.6`
(specification 10.6), and the programs need glibc to run.

## Approaches

1. **Distroless (chosen).** `gcr.io/distroless/cc-debian13` (glibc 2.41, libstdc++, libgcc, CA certificates, `/tmp`,
   a non-root user, no shell), plus `libz.so.1` copied from `debian:trixie-slim`, plus Rig's files. About 195 MB
   unpacked, about 65 MB to pull.
2. **`scratch` with the six libraries copied in.** About 15 MB smaller (7%), but no CA certificates (`rig get` and
   `rig fetch` fail), no `/tmp`, no user. Not worth it.
3. **Alpine.** Out: musl, not glibc. Rig's binaries don't start on it, and the programs it builds link against glibc.
   Workarounds (`gcompat`, an old glibc package) are unreliable or too old.

A leaner `ld.lld` (x86-64 only, about 100 MB less) is the next step, as its own change to how releases build lld.

## Design

- **Where:** `docker/Dockerfile.slim` and a workflow `.github/workflows/image.yml` in this repository.
- **Built from a published release, not from source:** the workflow downloads `rig-linux-x64.tar.gz` and `SHA256SUMS`
  from the GitHub release, checks the archive's checksum, and builds the image from it. So the image holds exactly the
  released files.
- **When:** on `release: published` (the release workflow only drafts; publishing it by hand is the moment it's out),
  and by hand (`workflow_dispatch`, input `version`), to build an existing release such as 0.6.0.
- **Image:**
  - Stage 1, `debian:trixie-slim`: unpack the archive into `/opt/rig`, minus `libclang.so*` and `clang/`; take
    `libz.so.1` (the real file the link names).
  - Stage 2, `gcr.io/distroless/cc-debian13:nonroot`: `/opt/rig`, and `libz.so.1` in `/usr/lib/x86_64-linux-gnu/`.
    `PATH` starts with `/opt/rig`; `WORKDIR /work`; `ENTRYPOINT ["rig"]`; user `nonroot` (65532).
  - Both base images pinned by digest, so Renovate updates them.
  - OCI labels: source (this repository), version, licence (MIT), description.
- **Tags:** `ghcr.io/woozchucky/rig:X.Y.Z-slim` and `ghcr.io/woozchucky/rig:slim` (the newest release). `linux/amd64`
  only, as Rig's Linux build is.
- **Tested before it's pushed:** with the built image,
  - `rig version` names the release's version;
  - hello world builds in a mounted directory (`docker run --user "$(id -u)" -v "$PWD:/work" ... build hello.rig`),
    and the program it wrote runs in the same image and prints `Hello, World!`;
  - `rig bindings` fails with Rig's own error that libclang is missing, not a crash.
  If one fails, nothing is pushed.
- **Runner:** GitHub's hosted `ubuntu-latest` (Docker preinstalled, free for this public repository), a fresh machine
  each run: the job holds a token that can push packages, and needs no docker-in-docker.
- **Permissions:** `contents: read`, `packages: write`, for this workflow only.
- **Documentation:** a "Container image" section on the website's Install page: how to build with it, that the
  mounted directory must be writable by the user it runs as (`--user "$(id -u)"`), and that `rig bindings` needs the
  full archive.

## Non-goals

A full image with `rig bindings`; a leaner `ld.lld`; arm64, Windows or musl images; building Rig itself in a container.

## Left to the builder

The exact Dockerfile and workflow steps; the hello-world source (the one the Install page uses); how the
`rig bindings` test asserts the message. After the first push, a maintainer makes the GHCR package public once (package
settings), unless it already is.
