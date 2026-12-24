#!/bin/sh
# test_install.sh: tests site/public/install.sh, the one-line installer, as
# its users run it: piped into sh. CI runs it on Linux (ci.yml's
# install-script job), and the release workflow on macOS (release.yml's
# macos job); so can anyone on Linux x86-64 or a Mac with Apple Silicon,
# since it changes nothing of theirs.
#
# Every run gets a HOME of its own in a temporary directory, and a PATH of
# the system's folders only: no ~/.local/bin, and no real VS Code. A stand-in
# `code` records its arguments instead, so the extension step is checked
# without installing anything into an editor.
#
# What it checks:
#   - A script cut short anywhere, its last line included, runs nothing.
#   - --help, and each failure: an unknown option, a release that doesn't
#     exist, a checksum that doesn't match, no network, a server's error
#     (with curl, with wget, and with a wget that prints no status line),
#     another system or architecture, and on macOS an Intel Mac, a macOS
#     that is too old, no Command Line Tools, tools that don't work, and a
#     release with no macOS download. Each stops with its message, before
#     anything is installed: HOME stays empty.
#   - The hello world check: a build that fails gets the requirements
#     message from a release without Rig's runtime (0.3.0 and before), and
#     the message asking for a bug report from one with it; a program that
#     builds but doesn't run gets another (two stand-in releases, whose rig
#     is a script, say which).
#   - An upgrade replaces the archive's modules/ and clang/ whole: a file
#     the old ones had and the new ones haven't doesn't stay behind, and
#     the folders are installed over themselves without an error (the
#     first stand-in release, without Rig's runtime).
#   - The shell files each system gets the PATH line in: on macOS
#     ~/.zshrc, made if it isn't there, as zsh is its shell.
#   - Installing the latest release: rig on the PATH's link, hello world
#     built and run, the PATH line added to the shell files, the extension
#     installed. On macOS the release is the archive RIG_TEST_ARCHIVE
#     names, which scripts/package_macos.sh packed, served from a file://
#     URL.
#   - Running it again upgrades in place (a damaged rig is replaced) and
#     adds no second PATH line.
#   - --version 0.2.0 installs 0.2.0, on Linux; macOS has no 0.2.0, and
#     says so.
#   - --uninstall removes everything it added, and says so even when the
#     folder was already gone.
#
# Both systems' cases run on either one, but for the real installs: stand-ins
# for uname and Apple's commands say which system it is.
#
# The installs download releases from GitHub, so it needs the network; the
# failures need none (a checksum mismatch and the stand-in releases are
# served from file:// URLs, and the server's errors by python3 on this
# computer). It needs curl, wget (on macOS, which has none, wget's cases are
# skipped without it) and python3. The real releases' hello
# world needs glibc's development files (libc6-dev) only for a release up
# to 0.3.0, which links with them; a later one needs nothing installed.

set -eu
# macOS's sh is bash in its POSIX mode, which keeps VARIABLE=value written
# before a function's name after the call, as the cases below don't expect.
# install.sh itself still runs in sh.
if [ -n "${BASH_VERSION:-}" ]; then
    # shellcheck disable=SC3040 # bash alone gets here
    set +o posix
fi
cd "$(dirname "$0")/.." || exit 1
script="$(pwd)/site/public/install.sh"
[ -f "$script" ] || { echo "test_install.sh: $script is missing" >&2; exit 1; }
host=$(uname -s)
tools="curl wget python3"
if [ "$host" = Darwin ]; then
    tools="curl python3"
    [ -f "${RIG_TEST_ARCHIVE:-}" ] || {
        echo "test_install.sh: on macOS RIG_TEST_ARCHIVE names the archive to install, dist/rig-macos-arm64.tar.gz, which scripts/package_macos.sh writes" >&2
        exit 1
    }
    test_archive=$(cd "$(dirname "$RIG_TEST_ARCHIVE")" && pwd)/$(basename "$RIG_TEST_ARCHIVE")
fi
for tool in $tools; do
    command -v "$tool" > /dev/null || { echo "test_install.sh: it needs $tool" >&2; exit 1; }
done
# write_sums DIR FILE...: DIR's SHA256SUMS, as a release's.
write_sums() {
    (
        cd "$1"
        shift
        if command -v sha256sum > /dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi > SHA256SUMS
    )
}

work=$(mktemp -d)
server_pid=
# shellcheck disable=SC2329 # called by the EXIT trap
cleanup() {
    if [ -n "$server_pid" ]; then kill "$server_pid" 2> /dev/null || true; fi
    rm -rf "$work"
}
trap cleanup EXIT
# dash runs the EXIT trap on a signal only if the shell exits through it.
trap 'exit 1' INT TERM HUP

# The marked line install.sh adds, as it should appear in a shell file.
# shellcheck disable=SC2016
path_line='export PATH="$HOME/.local/bin:$PATH"  # added by Rig'"'"'s installer'

fail() {
    echo "test_install.sh: FAILED: $*" >&2
    if [ -f "$work/out" ]; then
        echo "--- install.sh's output:" >&2
        cat "$work/out" >&2
    fi
    exit 1
}

pass() {
    echo "ok: $*"
}

# The stand-in for VS Code's `code`: it appends its arguments, one line per
# call, to code.log.
mkdir "$work/bin"
cat > "$work/bin/code" <<EOF
#!/bin/sh
echo "\$*" >> "$work/code.log"
EOF
chmod +x "$work/bin/code"
# macOS's sysctl is in /usr/sbin.
export PATH="$work/system:$work/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin"

# stand_in NAME LINE...: a command NAME, a script of the lines, first on the
# PATH.
stand_in() {
    name=$1
    shift
    printf '%s\n' '#!/bin/sh' "$@" > "$work/system/$name"
    chmod +x "$work/system/$name"
}

# on SYSTEM ARCHITECTURE: the installer's next runs find themselves on that
# system: uname says so, and for Darwin Apple's commands answer as on an
# Apple Silicon Mac with macOS 14.0 and the Command Line Tools; a case that
# wants another answer writes its own stand-in after it.
on() {
    rm -rf "${work:?}/system"
    mkdir "$work/system"
    stand_in uname "case \"\$1\" in -m) echo $2 ;; *) echo $1 ;; esac"
    if [ "$1" = Darwin ]; then
        stand_in sysctl 'echo 1'
        stand_in sw_vers 'echo 14.0'
        stand_in xcode-select 'echo /Library/Developer/CommandLineTools'
        stand_in xcrun 'echo /Library/Developer/CommandLineTools/SDKs/MacOSX.sdk'
    fi
}

# This computer's own system, for the real installs.
on_this_system() {
    rm -rf "${work:?}/system"
}

# A fresh, empty HOME.
fresh_home() {
    rm -rf "${work:?}/home" "${work:?}/code.log"
    mkdir "$work/home"
    export HOME="$work/home"
}

# Runs install.sh piped into sh with the given options, its output (both
# streams) in $work/out. Succeeds or fails as install.sh does.
installer() {
    sh -s -- "$@" < "$script" > "$work/out" 2>&1
}

# Whether the output has a line containing the text.
says() {
    grep -qF -- "$1" "$work/out"
}

# HOME holds nothing: nothing was installed and no shell file was made.
home_is_empty() {
    [ -z "$(ls -A "$HOME")" ]
}

# How many lines of a file are the PATH line (0 for a missing file).
path_lines() {
    if [ -f "$1" ]; then
        grep -cxF "$path_line" "$1" || true
    else
        echo 0
    fi
}

# --- A download cut short runs nothing ------------------------------------
#
# sh is given the script cut after each of its lines but the last, in the
# middle of lines, and after every byte of the last line but its end: none
# may run a command (HOME stays empty, and nothing is printed but sh's
# syntax error). A cut inside the last line matters most: one that ran
# `main` without its options would install where --uninstall was asked.
# Should a cut run something anyway, the releases' URL is one where
# nothing answers, so that it stops before downloading.
fresh_home
lines=$(wc -l < "$script")
size=$(wc -c < "$script")
last_line=$(tail -n 1 "$script")
# shellcheck disable=SC2016 # the text of the line, not an expansion
[ "$last_line" = '{ main "$@"; }' ] || fail "install.sh's last line is '$last_line', not the call of main"
before_last=$((size - ${#last_line} - 1))
# cut_runs_nothing WHERE: pipes $work/cut, the script cut short, into sh,
# with options, as `curl ... | sh -s -- --uninstall` would.
cut_runs_nothing() {
    RIG_INSTALL_BASE_URL=http://127.0.0.1:9 sh -s -- --uninstall < "$work/cut" > "$work/out" 2>&1 || true
    home_is_empty || fail "install.sh cut after $1 ran something"
    ! says "Rig" || fail "install.sh cut after $1 ran something"
    cuts=$((cuts + 1))
}
cuts=0
n=1
while [ "$n" -lt "$lines" ]; do
    head -n "$n" "$script" > "$work/cut"
    cut_runs_nothing "line $n"
    n=$((n + 1))
done
n=1
while [ "$n" -le "$before_last" ]; do
    head -c "$n" "$script" > "$work/cut"
    cut_runs_nothing "byte $n"
    n=$((n + 97))
done
# Every byte of the last line, but the whole of it (size - 1 bytes is the
# line without its newline, which is the whole script).
n=$((before_last + 1))
while [ "$n" -lt $((size - 1)) ]; do
    head -c "$n" "$script" > "$work/cut"
    cut_runs_nothing "byte $n, in the last line"
    n=$((n + 1))
done
pass "cut short in $cuts places, every byte of the last line among them, install.sh runs nothing"

# --- --help and the failures ----------------------------------------------

on Linux x86_64
fresh_home
installer --help || fail "--help failed"
says "--no-modify-path" || fail "--help doesn't list the options"
home_is_empty || fail "--help changed HOME"
pass "--help"

fresh_home
if installer --frobnicate; then fail "an unknown option succeeded"; fi
says "unknown option --frobnicate" || fail "an unknown option's message"
home_is_empty || fail "an unknown option changed HOME"
pass "an unknown option stops it"

fresh_home
if installer --version 9.9.9; then fail "--version 9.9.9 succeeded"; fi
says "there is no Rig 9.9.9" || fail "--version 9.9.9's message"
home_is_empty || fail "--version 9.9.9 changed HOME"
pass "--version 9.9.9 stops it: no such release"

# A release whose archive isn't the one its SHA256SUMS names, served from
# a folder laid out as GitHub's releases are.
fresh_home
release="$work/releases/download/v0.2.0"
mkdir -p "$release"
echo "not Rig" > "$release/rig-linux-x64.tar.gz"
printf '%064d  rig-linux-x64.tar.gz\n' 0 > "$release/SHA256SUMS"
if RIG_INSTALL_BASE_URL="file://$work/releases" installer --version 0.2.0 --no-vscode; then
    fail "a checksum mismatch succeeded"
fi
says "rig-linux-x64.tar.gz: FAILED, its checksum is not the one in SHA256SUMS" || fail "a checksum mismatch's message"
home_is_empty || fail "a checksum mismatch changed HOME"
pass "a checksum mismatch stops it"

# Port 9 (discard) of this computer: nothing listens there, so the
# connection is refused, as with no network.
fresh_home
if RIG_INSTALL_BASE_URL=http://127.0.0.1:9 installer; then fail "no network succeeded"; fi
says "check your network connection" || fail "no network's message"
home_is_empty || fail "no network changed HOME"
pass "no network stops it"

# A server that answers with errors, on this computer: 404 for the files of
# a release 9.9.9, as GitHub answers for one that doesn't exist, and 503
# (GitHub having trouble) for everything else. Only 404 means there is no
# such file; any other status must be reported as itself.
cat > "$work/server.py" <<'EOF'
import http.server, os, socketserver, sys

class Errors(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        status = 404 if "/download/v9.9.9/" in self.path else 503
        self.send_response(status)
        self.end_headers()
        self.wfile.write(b"an error page")

    def log_message(self, *args):
        pass

# Not http.server's own HTTPServer: as it starts it looks up this computer's
# name, which can take longer than the wait below on a Mac.
server = socketserver.TCPServer(("127.0.0.1", 0), Errors)
with open(sys.argv[1] + ".new", "w") as port:
    port.write(str(server.server_address[1]))
os.replace(sys.argv[1] + ".new", sys.argv[1])
server.serve_forever()
EOF
python3 "$work/server.py" "$work/port" &
server_pid=$!
tries=0
until [ -s "$work/port" ]; do
    tries=$((tries + 1))
    kill -0 "$server_pid" 2>/dev/null || fail "the test's HTTP server stopped as it started"
    [ "$tries" -lt 600 ] || fail "the test's HTTP server didn't start in a minute"
    sleep 0.1
done
errors="http://127.0.0.1:$(cat "$work/port")"

fresh_home
if RIG_INSTALL_BASE_URL=$errors installer --no-vscode; then fail "a server error succeeded"; fi
says "the server answered with HTTP status 503" || fail "a server error's message, with curl"
! says "isn't there" || fail "a server error was taken for a missing file, with curl"
home_is_empty || fail "a server error changed HOME"
pass "a server error (503) stops it, reported as such, with curl"

# The same with wget, the downloader when curl isn't installed: a folder of
# links to the system's commands but curl stands for the system's folders.
if ! command -v wget > /dev/null; then
    echo "skipped: wget's cases, as this system has no wget"
else
mkdir "$work/nocurl"
for command in /usr/bin/* /bin/*; do
    name=${command##*/}
    # -L too: a link to a command that is itself a broken link isn't -e.
    if [ "$name" != curl ] && [ ! -e "$work/nocurl/$name" ] && [ ! -L "$work/nocurl/$name" ]; then
        ln -s "$command" "$work/nocurl/$name"
    fi
done
fresh_home
if PATH="$work/system:$work/bin:$work/nocurl" RIG_INSTALL_BASE_URL=$errors installer --no-vscode; then fail "a server error succeeded, with wget"; fi
says "the server answered with HTTP status 503" || fail "a server error's message, with wget"
! says "isn't there" || fail "a server error was taken for a missing file, with wget"
home_is_empty || fail "a server error changed HOME, with wget"
fresh_home
if PATH="$work/system:$work/bin:$work/nocurl" RIG_INSTALL_BASE_URL=$errors installer --version 9.9.9 --no-vscode; then fail "--version 9.9.9 succeeded, with wget"; fi
says "there is no Rig 9.9.9" || fail "--version 9.9.9's message, with wget"
home_is_empty || fail "--version 9.9.9 changed HOME, with wget"
pass "with wget, a server error (503) and a missing release (404) stop it, each with its message"
# A wget that says the server sent an error (status 8) but prints no
# headers, as wget2 (Fedora's wget) may with --quiet: the status is unknown,
# and the message mustn't show a blank one.
mkdir "$work/silentwget"
printf '%s\n' '#!/bin/sh' 'exit 8' > "$work/silentwget/wget"
chmod +x "$work/silentwget/wget"
fresh_home
if PATH="$work/silentwget:$work/system:$work/bin:$work/nocurl" RIG_INSTALL_BASE_URL=$errors installer --no-vscode; then fail "a server error without headers succeeded"; fi
says "the server answered with an error" || fail "a server error without headers: the message"
! says "HTTP status" || fail "a server error without headers is reported with a blank status"
home_is_empty || fail "a server error without headers changed HOME"
fresh_home
if PATH="$work/silentwget:$work/system:$work/bin:$work/nocurl" RIG_INSTALL_BASE_URL=$errors installer --version 9.9.9 --no-vscode; then fail "--version 9.9.9 succeeded, with a wget that prints no headers"; fi
says "there may be no Rig 9.9.9" || fail "--version 9.9.9 with a wget that prints no headers: the message"
home_is_empty || fail "--version 9.9.9 with a wget that prints no headers changed HOME"
rm -rf "$work/silentwget"
pass "with a wget that prints no headers, a server error stops it, with no blank status"
fi
kill "$server_pid" 2> /dev/null || true
server_pid=

# Another architecture, then another system.
for system in "Linux aarch64" "FreeBSD amd64"; do
    fresh_home
    on "${system% *}" "${system#* }"
    if installer; then fail "$system succeeded"; fi
    says "Rig is built for x86-64 Linux, x64 Windows and Apple Silicon Macs; this system is $system" || fail "$system's message"
    home_is_empty || fail "$system changed HOME"
    pass "$system is refused"
done
on Linux x86_64

# --- The hello world check, with stand-in releases --------------------------
#
# A release 9.0.0 served from a file:// URL, whose rig is a script: `rig
# version` says what it is, and `rig build` does as FAKE_RIG (passed on
# through install.sh) says. By default it writes a hello that prints
# "Hello, World!"; with build-fails, the build fails as a missing C
# library makes it; with run-fails, it writes a hello that can't run, as a
# temporary folder mounted noexec makes it. Beside rig, as in a release's
# archive, are modules/, with Basic's module.rig, and clang/, with a header
# standing for clang's own, and no rig_runtime.o: it stands for a release
# without Rig's runtime (0.3.0 and before), which sets it apart from the
# second stand-in, below.
fake="$work/fake/download/v9.0.0"
mkdir -p "$fake" "$work/fakerig/modules/Basic"
echo "// Basic, as a stand-in release ships it." > "$work/fakerig/modules/Basic/module.rig"
mkdir -p "$work/fakerig/clang/include"
echo "/* stdarg.h, as a stand-in release ships it. */" > "$work/fakerig/clang/include/stdarg.h"
cat > "$work/fakerig/rig" <<'EOF'
#!/bin/sh
case $1 in
    version) echo "rig 9.0.0 (a stand-in)" ;;
    build)
        if [ "${FAKE_RIG:-}" = build-fails ]; then
            echo "ld.lld: error: unable to find library -lc" >&2
            exit 1
        fi
        if [ "${FAKE_RIG:-}" = run-fails ]; then
            printf '#!/bin/sh\necho "./hello: Permission denied" >&2\nexit 126\n' > hello
        else
            printf '#!/bin/sh\necho "Hello, World!"\n' > hello
        fi
        chmod +x hello
        ;;
esac
EOF
chmod +x "$work/fakerig/rig"
tar -czf "$fake/rig-linux-x64.tar.gz" -C "$work/fakerig" rig modules clang
write_sums "$fake" rig-linux-x64.tar.gz
fake_installer() {
    RIG_INSTALL_BASE_URL="file://$work/fake" installer --version 9.0.0 --no-vscode "$@"
}

fresh_home
FAKE_RIG=build-fails fake_installer --no-modify-path || fail "a failing hello world build failed the install"
says "Rig is installed, but it couldn't build hello world" || fail "a failing build's message"
says "unable to find library -lc" || fail "a failing build's message doesn't show the build's output"
says "glibc's development files" || fail "a failing build doesn't get the requirements message"
! says "please report it" || fail "a failing build of a release without Rig's runtime got the bug message"
pass "a hello world that doesn't build gets the requirements message, and the build's output"

# A second stand-in release 9.0.0, served from its own file:// URL, whose
# archive also holds rig_runtime.o (empty), as every release after 0.3.0
# does: that rig links with its own runtime and needs nothing installed, so
# a build that fails is a bug to report, not a missing requirement.
fake_runtime="$work/fake-runtime/download/v9.0.0"
mkdir -p "$fake_runtime"
: > "$work/fakerig/rig_runtime.o"
tar -czf "$fake_runtime/rig-linux-x64.tar.gz" -C "$work/fakerig" rig modules rig_runtime.o
write_sums "$fake_runtime" rig-linux-x64.tar.gz

fresh_home
FAKE_RIG=build-fails RIG_INSTALL_BASE_URL="file://$work/fake-runtime" installer --version 9.0.0 --no-vscode --no-modify-path || fail "a failing hello world build of a release with Rig's runtime failed the install"
says "please report it" || fail "a failing build of a release with Rig's runtime doesn't get the bug message"
says "https://github.com/WoozChucky/rig/issues" || fail "a failing build of a release with Rig's runtime: the bug message doesn't say where to report it"
! says "glibc's development files" || fail "a failing build of a release with Rig's runtime got the requirements message"
says "unable to find library -lc" || fail "a failing build of a release with Rig's runtime: the message doesn't show the build's output"
pass "a release with Rig's runtime whose hello world doesn't build gets the bug message, and the build's output"

# The release without the runtime installed over the one with it, as
# `--version 0.3.0` over a newer release: the installer moves the archive's
# files over the old ones and leaves the rest, so the newer rig_runtime.o
# stays in the folder, and whether the release has the runtime must be read
# from its archive, not from the folder.
FAKE_RIG=build-fails fake_installer --no-modify-path || fail "a failing hello world build of an older release over a newer one failed the install"
[ -e "$HOME/.local/share/rig/rig_runtime.o" ] || fail "installing an older release over a newer one didn't leave the newer rig_runtime.o behind"
says "glibc's development files" || fail "a failing build of an older release over a newer one doesn't get the requirements message"
! says "please report it" || fail "a failing build of an older release over a newer one got the bug message"
pass "an older release without Rig's runtime, over a newer one with it, gets the requirements message"

fresh_home
FAKE_RIG=run-fails fake_installer --no-modify-path || fail "a hello world that doesn't run failed the install"
says "built hello world, but running it failed (exit status 126)" || fail "a hello world that doesn't run: the message"
says "./hello: Permission denied" || fail "a hello world that doesn't run: the program's output"
! says "glibc's development files" || fail "a hello world that built but didn't run got the requirements message"
pass "a hello world that builds but doesn't run is said to, without the requirements message"

# The archive's modules/ and clang/ are installed beside rig, and
# installing again replaces them whole: stale.rig and stale.h, added by
# hand, stand for files an older release had and the new one hasn't, which
# mustn't stay behind. (mv can't move a folder over one that isn't empty:
# without the old one removed, the second install fails.)
fresh_home
fake_installer --no-modify-path || fail "installing the stand-in release failed"
modules="$HOME/.local/share/rig/modules"
clang="$HOME/.local/share/rig/clang"
[ -f "$modules/Basic/module.rig" ] || fail "the stand-in release's modules/Basic/module.rig isn't installed"
[ -f "$clang/include/stdarg.h" ] || fail "the stand-in release's clang/include/stdarg.h isn't installed"
touch "$modules/Basic/stale.rig" "$clang/include/stale.h"
fake_installer --no-modify-path || fail "installing the stand-in release again, over its modules/ and clang/, failed"
[ -f "$modules/Basic/module.rig" ] || fail "installing again lost modules/Basic/module.rig"
[ ! -e "$modules/Basic/stale.rig" ] || fail "installing again left modules/Basic/stale.rig, which the release hasn't got"
[ -f "$clang/include/stdarg.h" ] || fail "installing again lost clang/include/stdarg.h"
[ ! -e "$clang/include/stale.h" ] || fail "installing again left clang/include/stale.h, which the release hasn't got"
pass "installing again replaces modules/ and clang/ whole: a file the release hasn't got doesn't stay behind"

# --uninstall when the folder and the link are already gone (deleted by
# hand) still removes the PATH lines, and says Rig is uninstalled.
fresh_home
fake_installer || fail "installing the stand-in release failed"
says "Built and ran hello world" || fail "the stand-in release's hello world check failed"
[ "$(path_lines "$HOME/.profile")" = 1 ] || fail "the stand-in release's PATH line"
rm -rf "$HOME/.local/share/rig" "$HOME/.local/bin/rig"
installer --uninstall --no-vscode || fail "--uninstall after a folder deleted by hand failed"
[ "$(path_lines "$HOME/.profile")" = 0 ] || fail "--uninstall left the PATH line in ~/.profile"
says "Rig is uninstalled." || fail "--uninstall that removed the PATH lines doesn't say Rig is uninstalled"
! says "nothing to remove" || fail "--uninstall that removed the PATH lines says there was nothing to remove"
installer --uninstall --no-vscode || fail "--uninstall with nothing installed failed"
says "nothing to remove" || fail "--uninstall with nothing installed doesn't say so"
pass "--uninstall after the folder was deleted by hand removes the PATH lines, and says so"

# A shell file that can't be read while its PATH line is taken out (grep -v
# failing with status 2, as a read error makes it, told by a stand-in grep)
# stops --uninstall, and the file keeps everything it had.
fresh_home
fake_installer || fail "installing the stand-in release failed"
echo "# the user's own line" >> "$HOME/.profile"
cp "$HOME/.profile" "$work/profile.before"
mkdir "$work/badgrep"
cat > "$work/badgrep/grep" <<EOF
#!/bin/sh
case "\$1" in -vxF) echo "grep: a read error" >&2; exit 2 ;; esac
exec $(command -v grep) "\$@"
EOF
chmod +x "$work/badgrep/grep"
if PATH="$work/badgrep:$PATH" installer --uninstall --no-vscode; then fail "--uninstall succeeded with a shell file it couldn't read"; fi
says "couldn't read $HOME/.profile" || fail "a shell file that can't be read: the message"
cmp -s "$HOME/.profile" "$work/profile.before" || fail "a shell file that couldn't be read lost lines: $(cat "$HOME/.profile")"
rm -rf "$work/badgrep"
pass "--uninstall stops at a shell file it can't read, and leaves the file as it was"

# --- macOS ------------------------------------------------------------------
#
# The stand-in release again, as releases with a macOS download hold it, and
# a release 0.6.0 without one: its SHA256SUMS lists Linux's archive alone.
fake_macos="$work/fake-macos/download/v9.0.0"
mkdir -p "$fake_macos" "$work/fake-macos/download/v0.6.0" "$work/fake-old/latest"
rm "$work/fakerig/rig_runtime.o"
tar -czf "$fake_macos/rig-macos-arm64.tar.gz" -C "$work/fakerig" rig modules clang
write_sums "$fake_macos" rig-macos-arm64.tar.gz
cp "$fake/rig-linux-x64.tar.gz" "$fake/SHA256SUMS" "$work/fake-macos/download/v0.6.0/"
cp -R "$work/fake-macos/download/v0.6.0" "$work/fake-old/latest/download"
macos_installer() {
    RIG_INSTALL_BASE_URL="file://$work/fake-macos" installer --version 9.0.0 --no-vscode "$@"
}

# refused WHAT MESSAGE...: the installer stops, says each MESSAGE, and
# leaves HOME empty.
refused() {
    what=$1
    shift
    fresh_home
    if macos_installer; then fail "$what succeeded"; fi
    for message in "$@"; do says "$message" || fail "$what: it doesn't say \"$message\""; done
    home_is_empty || fail "$what changed HOME"
    ! says "Downloading" || fail "$what was found only after the download began"
    pass "$what is refused before anything is downloaded"
}

on Darwin x86_64
stand_in sysctl 'echo "sysctl: unknown oid" >&2' 'exit 1'
refused "an Intel Mac" "Rig for macOS needs a Mac with Apple Silicon"
on Darwin arm64
stand_in sw_vers 'echo 13.6.1'
refused "macOS 13" "Rig needs macOS 14 or later; this is macOS 13.6.1"
on Darwin arm64
stand_in xcode-select 'echo "xcode-select: error: unable to get active developer directory" >&2' 'exit 2'
stand_in xcrun "touch \"$work/window\"" 'exit 1'
refused "a Mac without the Command Line Tools" "Command Line Tools" "xcode-select --install"
[ ! -e "$work/window" ] || fail "without the tools it ran xcrun, which opens a window to install them"
on Darwin arm64
stand_in xcrun 'echo "xcrun: error: You have not agreed to the Xcode license agreements" >&2' 'exit 69'
refused "a Mac whose Command Line Tools don't work" "xcode-select --install" "You have not agreed to the Xcode license agreements"

# A terminal under Rosetta, whose uname names the processor it imitates.
on Darwin x86_64
fresh_home
macos_installer --no-modify-path || fail "a terminal under Rosetta failed"
says "Built and ran hello world" || fail "a terminal under Rosetta: hello world"
pass "a terminal under Rosetta on an Apple Silicon Mac installs"

on Darwin arm64
fresh_home
if RIG_INSTALL_BASE_URL="file://$work/fake-macos" installer --version 0.6.0 --no-vscode; then fail "a release without a macOS download succeeded"; fi
says "Rig 0.6.0 has no macOS download" || fail "a release without a macOS download: the message"
says "Rig 0.6.0 and earlier have no macOS download" || fail "a release without a macOS download: since when there is one"
home_is_empty || fail "a release without a macOS download changed HOME"
if RIG_INSTALL_BASE_URL="file://$work/fake-old" installer --no-vscode; then fail "a latest release without a macOS download succeeded"; fi
says "Rig 0.6.0 and earlier have no macOS download" || fail "a latest release without a macOS download: the message"
home_is_empty || fail "a latest release without a macOS download changed HOME"
if RIG_INSTALL_BASE_URL="file://$work/fake-macos" installer --version 9.9.9 --no-vscode; then fail "--version 9.9.9 succeeded on macOS"; fi
says "there is no Rig 9.9.9" || fail "--version 9.9.9's message on macOS"
pass "a release without a macOS download is told from one that doesn't exist"

fresh_home
FAKE_RIG=build-fails macos_installer --no-modify-path || fail "a failing hello world build failed the install on macOS"
says "please report it" || fail "a failing build on macOS doesn't get the bug message"
! says "glibc" || fail "a failing build on macOS names glibc"
says "in ~/.zshrc" || fail "--no-modify-path on macOS doesn't name ~/.zshrc"
pass "on macOS a hello world that doesn't build gets the bug message"

# The shell files: zsh reads ~/.zshrc, bash ~/.bash_profile or, without
# one, ~/.profile.
fresh_home
macos_installer || fail "installing the stand-in release on macOS failed"
macos_installer || fail "installing the stand-in release again on macOS failed"
[ "$(path_lines "$HOME/.zshrc")" = 1 ] || fail "on macOS the PATH line isn't in ~/.zshrc once"
[ "$(path_lines "$HOME/.profile")" = 1 ] || fail "on macOS the PATH line isn't in ~/.profile once"
[ ! -e "$HOME/.bash_profile" ] || fail "on macOS install.sh made a ~/.bash_profile, which hides ~/.profile from bash"
[ ! -e "$HOME/.bashrc" ] || fail "on macOS install.sh made a ~/.bashrc"
printf '%s' "# the user's own line" > "$HOME/.bash_profile"
macos_installer || fail "installing with a ~/.bash_profile failed"
[ "$(path_lines "$HOME/.bash_profile")" = 1 ] || fail "on macOS the PATH line isn't in a ~/.bash_profile once"
# Uninstalling needs none of what installing does.
stand_in xcode-select 'exit 2'
stand_in sw_vers 'echo 13.6.1'
installer --uninstall --no-vscode || fail "--uninstall without the Command Line Tools failed"
for file in .zshrc .profile .bash_profile; do
    [ "$(path_lines "$HOME/$file")" = 0 ] || fail "--uninstall left the PATH line in ~/$file"
done
grep -qxF "# the user's own line" "$HOME/.bash_profile" || fail "--uninstall removed the user's own line from ~/.bash_profile"
leftovers=$(find "$HOME" -iname '*rig*')
[ -z "$leftovers" ] || fail "--uninstall left $leftovers"
pass "on macOS the PATH line goes into zsh's and bash's files, once, and --uninstall takes it out"

# A zsh told to read its files from another folder doesn't read ~/.zshrc:
# install.sh leaves that folder alone, and says what to add there.
stand_in xcode-select 'echo /Library/Developer/CommandLineTools'
stand_in sw_vers 'echo 15.7.1'
fresh_home
mkdir -p "$HOME/zsh files"
ZDOTDIR="$HOME/zsh files" macos_installer || fail "installing with a ZDOTDIR failed"
says "zsh reads its files from $HOME/zsh files here, not ~/.zshrc: add this line to the .zshrc there" || fail "nothing said of ZDOTDIR"
[ -z "$(ls -A "$HOME/zsh files")" ] || fail "install.sh wrote into ZDOTDIR"
fresh_home
ZDOTDIR="$HOME" macos_installer || fail "installing with ZDOTDIR the home folder failed"
! says "zsh reads its files from" || fail "speaks of a ZDOTDIR that is the home folder"
pass "on macOS a ZDOTDIR elsewhere is said to need the PATH line"

on_this_system

# --- Installing -------------------------------------------------------------

# On macOS the release is the packed archive, in a folder laid out as
# GitHub's, with a stand-in extension.
linker=ld.lld
if [ "$host" = Darwin ]; then
    linker=ld64.lld
    latest_release="$work/packed/latest/download"
    mkdir -p "$latest_release"
    cp "$test_archive" "$latest_release/rig-macos-arm64.tar.gz"
    echo "a stand-in extension" > "$latest_release/rig-vscode.vsix"
    write_sums "$latest_release" rig-macos-arm64.tar.gz rig-vscode.vsix
    export RIG_INSTALL_BASE_URL="file://$work/packed"
fi
# The shell files install.sh makes on this system, and the one it doesn't.
if [ "$host" = Darwin ]; then
    first=.zshrc second=.profile other=.bash_profile
else
    first=.profile second=.bashrc other=.zshrc
fi

fresh_home
installer || fail "installing the latest release failed"
[ -L "$HOME/.local/bin/rig" ] || fail "the link ~/.local/bin/rig is missing"
[ "$(readlink "$HOME/.local/bin/rig")" = "$HOME/.local/share/rig/rig" ] || fail "the link ~/.local/bin/rig doesn't point to ~/.local/share/rig/rig"
[ -x "$HOME/.local/share/rig/$linker" ] || fail "$linker isn't beside rig"
latest=$("$HOME/.local/bin/rig" version) || fail "rig version failed"
case $latest in rig\ *) ;; *) fail "rig version says '$latest'" ;; esac
says "$latest" || fail "install.sh doesn't end with rig version's line"
says "Built and ran hello world" || fail "install.sh's hello world check failed"
says "Open a new terminal" || fail "install.sh doesn't say to open a new terminal"
# Hello world again, built here as a user would.
mkdir "$work/hello"
printf '%s\n' 'puts :: (s: *u8) -> s32 #foreign libc;' 'main :: () { puts("Hello, World!"); }' > "$work/hello/hello.rig"
(cd "$work/hello" && "$HOME/.local/bin/rig" build hello.rig > /dev/null && ./hello > hello.txt) || fail "building hello world failed"
[ "$(cat "$work/hello/hello.txt")" = "Hello, World!" ] || fail "hello world printed '$(cat "$work/hello/hello.txt")'"
[ "$(path_lines "$HOME/$first")" = 1 ] || fail "the PATH line isn't in ~/$first once"
[ "$(path_lines "$HOME/$second")" = 1 ] || fail "the PATH line isn't in ~/$second once"
[ ! -e "$HOME/$other" ] || fail "install.sh made a ~/$other"
grep -qx -- "--install-extension .*/rig-vscode.vsix --force" "$work/code.log" || fail "the extension wasn't installed: $(cat "$work/code.log" 2>/dev/null)"
pass "installs $latest: rig version, hello world, the PATH line, the extension"

# --- Running it again upgrades ----------------------------------------------
#
# A rig that no longer runs, as an old version stands for, is replaced; the
# other shell file, made since, gets the line; the first two don't get a
# second one.
echo broken > "$HOME/.local/share/rig/rig"
touch "$HOME/$other"
installer || fail "running install.sh again failed"
[ "$("$HOME/.local/bin/rig" version)" = "$latest" ] || fail "running it again didn't replace rig"
[ "$(path_lines "$HOME/$first")" = 1 ] || fail "the PATH line is in ~/$first twice"
[ "$(path_lines "$HOME/$second")" = 1 ] || fail "the PATH line is in ~/$second twice"
[ "$(path_lines "$HOME/$other")" = 1 ] || fail "the PATH line isn't in ~/$other once"
pass "running it again upgrades in place, and adds no second PATH line"

# With ~/.local/bin on the PATH, no shell file is touched.
rm -f "$HOME/$other"
cp "$HOME/$second" "$work/shell_file.before"
sed '/added by Rig/d' "$work/shell_file.before" > "$HOME/$second"
PATH="$HOME/.local/bin:$PATH" installer || fail "installing with ~/.local/bin on the PATH failed"
[ "$(path_lines "$HOME/$second")" = 0 ] || fail "the PATH line went into ~/$second with ~/.local/bin on the PATH"
! says "Open a new terminal" || fail "says to open a new terminal with the PATH unchanged"
cp "$work/shell_file.before" "$HOME/$second"
pass "with ~/.local/bin on the PATH, the shell files are left alone"

# --- --version --------------------------------------------------------------

if [ "$host" = Darwin ]; then
    # From GitHub, whose 0.2.0 has no file for macOS; what is installed stays.
    if (unset RIG_INSTALL_BASE_URL && installer --version 0.2.0 --no-vscode); then fail "--version 0.2.0 succeeded on macOS"; fi
    says "Rig 0.2.0 has no macOS download" || fail "--version 0.2.0's message on macOS"
    [ "$("$HOME/.local/bin/rig" version)" = "$latest" ] || fail "--version 0.2.0 changed the installed rig"
    pass "--version 0.2.0 stops: it has no macOS download"
else
    installer --version 0.2.0 --no-vscode || fail "--version 0.2.0 failed"
    case $("$HOME/.local/bin/rig" version) in
        "rig 0.2.0 "*) ;;
        *) fail "--version 0.2.0 installed '$("$HOME/.local/bin/rig" version)'" ;;
    esac
    pass "--version 0.2.0 installs 0.2.0"
fi

# --- --uninstall --------------------------------------------------------------

echo "# the user's own line" >> "$HOME/$second"
: > "$work/code.log"
installer --uninstall || fail "--uninstall failed"
[ ! -e "$HOME/.local/share/rig" ] || fail "--uninstall left ~/.local/share/rig"
if [ -e "$HOME/.local/bin/rig" ] || [ -L "$HOME/.local/bin/rig" ]; then fail "--uninstall left ~/.local/bin/rig"; fi
[ "$(path_lines "$HOME/$first")" = 0 ] || fail "--uninstall left the PATH line in ~/$first"
[ "$(path_lines "$HOME/$second")" = 0 ] || fail "--uninstall left the PATH line in ~/$second"
grep -qxF "# the user's own line" "$HOME/$second" || fail "--uninstall removed the user's own line"
leftovers=$(find "$HOME" -iname '*rig*')
[ -z "$leftovers" ] || fail "--uninstall left $leftovers"
grep -qx -- "--uninstall-extension woozchucky.rig-language" "$work/code.log" || fail "--uninstall didn't remove the extension"
pass "--uninstall removes Rig, its link, its PATH lines and the extension, and nothing else"

echo "test_install.sh: all passed"
