# macOS, the modules: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Basic's directories and the whole of Network work on Apple Silicon macOS, compiled and interpreted, with Windows and Linux unchanged.

**Architecture:** Both modules already split per system with `#if OS == .WINDOWS { ... } else { ... }`; the `else` is POSIX and stays shared. Inside it, a nested `#if OS == .MACOS { ... } else { ... }` gives each number or layout that differs its macOS value, under one name the rest of the module uses (libc.rig already does this for `errno`). Network's POSIX file is renamed `system_posix.rig`, since it now serves two systems. Where macOS lacks a facility Linux has (`MSG_NOSIGNAL`, `SO_DOMAIN`, `MSG_TRUNC` on input, `POLLRDHUP`), the macOS branch reaches the same behaviour another way, checked on the system. Two of the spec's items need nothing: Basic declares no `stdin` or `stdout` (it writes through `putchar` and `write`), and never calls `open` (its files go through `fopen`); `errno` through `__error()` is in already.

**Tech Stack:** Rig modules (`modules/Basic`, `modules/Network`), the runner's `rig test` cases in `tests/network/`, `tests/run/basic_*`, `tests/macos-pending`.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, part 5 ("The modules").

## Global Constraints

- The repository is public: no machine names, user names, LAN addresses or local paths in files, commits or PR text. No references to plans, parts, milestones or designs in code, comments or commit messages.
- Commit messages: a plain sentence saying what changed, e.g. `On macOS Basic lists a directory's names`. No trailers.
- Line endings LF in every committed blob (`git show ":$f" | tr -cd '\r' | wc -c` is 0).
- Windows and Linux behaviour does not change: their suites stay green (Windows locally, Linux in CI).
- From the spec: "An `else` that meant Linux becomes `#if OS == .LINUX`, or covers both where they agree." A comment or README line that says what the `else` branch does says "Linux and macOS" where they agree, and names each system where they don't.
- Every macOS number below was read from the SDK's headers on an Apple Silicon Mac (macOS 14 SDK or later); a comment states such a value as a fact of the system, not of this work.
- Windows runs need `RIG_LLVM_DIR` set to the Windows LLVM (`deps/llvm-windows`).
- A test this part makes pass comes off `tests/macos-pending` in the same commit.

## Review Focus

1. A datagram exactly the size of the receive buffer, on macOS: the whole datagram and `NONE`, not `MESSAGE_TOO_LONG` (the truncation flag is read from `recvmsg`'s `msg_flags`). Task 3 adds `test_datagram_fills_buffer`.
2. A write to a stream whose peer closed, on the stream `tcp_accept` gave (not the one `tcp_connect` gave): `RESET`, and the program goes on (no `SIGPIPE`). The accepted socket inherits `SO_NOSIGPIPE` from the listener on macOS. Task 2 adds `test_accepted_write_after_peer_closed`.
3. A name the resolver doesn't know, on macOS, whose `getaddrinfo` codes are positive (`EAI_NONAME` 8): `NOT_FOUND`, never `OTHER`. `test_not_found` covers it once Task 2's names are in; Task 2 checks it passes.
4. A directory or file name that isn't valid UTF-8, on macOS: APFS refuses it (`EILSEQ`, 92), so Basic's calls give false with nothing allocated, as on Windows. Task 1 edits the two Basic tests' branches.
5. A half-closed peer seen by `net_poll` on macOS: `HANG_UP | READ` (macOS's `poll` gives `POLLIN | POLLHUP`, `0x11`, after the peer's `shutdown(SHUT_WR)`). `test_stream_readable_and_hang_up` covers it; Task 3 checks it passes.

---

### Task 1: Basic's directories on macOS

**Files:**
- Modify: `modules/Basic/libc.rig` (the POSIX branch: `C_Stat`, `C_DIRENT_NAME_OFFSET`)
- Modify: comments in `modules/Basic/directory.rig`, `file.rig`, `environment.rig`, `time.rig`; `modules/Basic/README.md`
- Modify: `tests/run/basic_directory.rig`, `tests/run/basic_file_utf8.rig` (their invalid-UTF-8 branches)
- Modify: `tests/macos-pending` (4 lines: `tests/run/basic_directory`, `tests/run/basic_file_utf8`, and their `interpreted` lines)

**Interfaces:**
- Produces: `C_Stat` with a field `mode` on both systems (`u32` on Linux, `u16` on macOS), `C_S_IFMT`, `C_S_IFDIR` (unchanged, the same on both), `C_DIRENT_NAME_OFFSET` (19 on Linux, 21 on macOS).

- [ ] **Step 1: See the tests fail on the Mac**

Run on the Mac: `bin/run-tests --only basic_directory --only basic_file_utf8`
Expected: 4 `PENDING`, with `made: true false false` and `listed: true [] [] [] []`.

- [ ] **Step 2: Give `C_Stat` and `C_DIRENT_NAME_OFFSET` their macOS layout**

In libc.rig's POSIX branch, `#if OS == .MACOS { ... } else { ... }` around the two:
- macOS `struct stat` (64-bit inode, the only one on arm64): 144 bytes, `st_dev` `s32` at 0, `st_mode` `u16` at 4, `st_nlink` `u16` at 6, then 136 bytes. Declare `C_Stat :: struct { device: s32; mode: u16; links: u16; rest: [136]u8; }`.
- macOS `struct dirent`: `d_ino` (8), `d_seekoff` (8), `d_reclen` (2), `d_namlen` (2), `d_type` (1), so `d_name` at 21.
- Linux keeps its declarations as they are.

- [ ] **Step 3: Make the tests' invalid-UTF-8 branches macOS's**

In both tests, the branch that expects a name that isn't UTF-8 to be refused is the Windows one today. On macOS APFS refuses it with `EILSEQ`, so that branch is macOS's too: `#if OS == .WINDOWS` becomes `#if OS != .LINUX` where the branch is about refusing such a name, and the comment says Windows refuses it before asking the file system and macOS's file system refuses it. Where a Windows branch checks something else (UTF-16 names built by hand, drives), it stays Windows only. The `.out` files don't change: the lines print the same on every system.

- [ ] **Step 4: Run the tests on the Mac**

Run: `bin/run-tests --only basic_directory --only basic_file_utf8`
Expected: 4 `FAIL ... is in tests/macos-pending but passes`.

- [ ] **Step 5: Take the 4 lines off `tests/macos-pending`; rerun**

Expected: 4 `PASS`.

- [ ] **Step 6: Comments and README**

Comments that say what the POSIX branch does say "Linux and macOS" where they agree. Where they don't, each system is named: a name that isn't valid UTF-8 is made and listed as its bytes on Linux, refused on macOS (APFS) and Windows. `C_Stat`'s and `C_DIRENT_NAME_OFFSET`'s comments give both layouts. Basic's README: "Windows (the UCRT), Linux (glibc's `libc`, ...) and macOS (libSystem)", and `C_Fpos`, `C_Timespec`, `c_remove`, `c_getenv`, `c_system` say "Linux and macOS" where they say Linux.

- [ ] **Step 7: Windows still passes**

Run: `bin\run-tests.exe --only basic_` (with `RIG_LLVM_DIR`)
Expected: every case PASS.

- [ ] **Step 8: Commit**

`git commit -m "On macOS Basic reads a file's kind and lists a directory's names"`

---

### Task 2: Network's TCP and name lookup on macOS

**Files:**
- Rename: `modules/Network/system_linux.rig` → `modules/Network/system_posix.rig` (`git mv`), and every mention (`module.rig`'s `#load` and list, `socket.rig`, `system_windows.rig`, `README.md`)
- Modify: `modules/Network/system_posix.rig`, `modules/Network/socket.rig`
- Modify: `modules/Network/README.md`, `docs/rig-spec.md` (the list of the modules that ship with rig: "the same on Windows and Linux" becomes "the same on Windows, Linux and macOS")
- Test: `tests/network/tcp.rig` (new `test_accepted_write_after_peer_closed`)
- Modify: `tests/macos-pending` (`tests/network/tcp`, `tests/network/resolve`, `tests/network/readme_example`)

**Interfaces:**
- Produces, in `system_posix.rig`, the per-system names the rest of the module uses: the constants of the table below, `ERRNO_*` for each code `map_system_error` names, `LOOKUP_*` for each `getaddrinfo` code `sys_lookup` names, `ADDRINFO_ADDRESS_WORD`.
- Produces, in `socket.rig`: `sockaddr_family(storage: *Sockaddr) -> int`, the family a sockaddr the system wrote holds, used by `read_sockaddr` and `sys_family`.
- `os_ioctl :: (descriptor: s32, command: u64, ..) -> s32 #foreign libc "ioctl";` on both systems (C declares it variadic, and on Apple arm64 a variadic argument goes on the stack).

**The numbers** (Linux's are today's):

| Name | Linux | macOS |
|---|---|---|
| `AF_INET6` | 10 | 30 |
| `LEVEL_SOCKET` | 1 | 0xffff |
| `OPTION_REUSE_ADDRESS` | 2 | 0x4 |
| `OPTION_BROADCAST` | 6 | 0x20 |
| `OPTION_KEEP_ALIVE` | 9 | 0x8 |
| `OPTION_SEND_BUFFER` | 7 | 0x1001 |
| `OPTION_RECEIVE_BUFFER` | 8 | 0x1002 |
| `OPTION_ERROR` | 4 | 0x1007 |
| `OPTION_IPV6_ONLY` | 26 | 27 |
| `OPTION_NO_SIGPIPE` | — | 0x1022 |
| `COMMAND_NON_BLOCKING` | 0x5421 | 0x8004667e |
| `SEND_NO_SIGNAL` | 0x4000 | 0 |
| `RECEIVE_TRUNCATE` | 0x20 | 0x10 |
| `DONT_WAIT` | 0x40 | 0x80 |
| `POLL_PEER_CLOSED` | 0x2000 | 0 |
| `CLOCK_MONOTONIC` | 1 | 6 |
| `ADDRINFO_ADDRESS_WORD` | 3 | 4 |

The same on both, kept shared: `AF_INET` 2, `SOCK_STREAM` 1, `SOCK_DGRAM` 2, `SHUTDOWN_*` 0/1/2, `LEVEL_TCP` 6, `LEVEL_IPV6` 41, `OPTION_NO_DELAY` 1, `POLL_READ` 1, `POLL_WRITE` 4, `POLL_ERROR` 8, `POLL_HANG_UP` 0x10, `POLL_INVALID` 0x20, `ERRNO_INTERRUPTED` 4, `System_Poll`, `System_Time`. `OPTION_DOMAIN` goes (see Step 4).

errno, Linux / macOS: `EAGAIN` 11/35, `EINPROGRESS` 115/36, `EALREADY` 114/37, `ETIMEDOUT` 110/60, `ENETRESET` 102/52, `ECONNREFUSED` 111/61, `ECONNRESET` 104/54, `EPIPE` 32/32, `ECONNABORTED` 103/53, `ENOTCONN` 107/57, `EDESTADDRREQ` 89/39, `EADDRINUSE` 98/48, `EADDRNOTAVAIL` 99/49, `EAFNOSUPPORT` 97/47, `ENETDOWN` 100/50, `ENETUNREACH` 101/51, `EHOSTDOWN` 112/64, `EHOSTUNREACH` 113/65, `EMSGSIZE` 90/40, `EACCES` 13/13, `EPERM` 1/1, `EMFILE` 24/24, `ENFILE` 23/23, `ENOBUFS` 105/55, `ENOMEM` 12/12, `EBADF` 9/9, `EINVAL` 22/22, `ENOTSOCK` 88/38, `EFAULT` 14/14, `EPROTONOSUPPORT` 93/43, `EISCONN` 106/56.

`getaddrinfo`, Linux / macOS: `EAI_NONAME` -2/8, `EAI_NODATA` -5/7, `EAI_ADDRFAMILY` -9/1, `EAI_AGAIN` -3/2, `EAI_MEMORY` -10/6, `EAI_SYSTEM` -11/11, `EAI_BADFLAGS` -1/3, `EAI_FAMILY` -6/5, `EAI_SOCKTYPE` -7/10, `EAI_SERVICE` -8/9, `EAI_OVERFLOW` -12/14.

- [ ] **Step 1: See the tests fail on the Mac**

Run: `bin/rig test tests/network/tcp.rig`, `tests/network/resolve.rig`, `tests/network/readme_example.rig`
Expected: tcp's `expected NONE, got INVALID`; resolve's `null pointer dereference` in `test_localhost`; readme_example `expected NONE, got INVALID`.

- [ ] **Step 2: Write `test_accepted_write_after_peer_closed`**

As `test_write_after_peer_closed`, with the roles swapped: `connect_pair`, then `stream_close(*client)`, and the server writes 1024-byte blocks until an error, at most 200 tries. Asserts: the error is `RESET`, and the test goes on to its end (a check after the loop passes). Run it on the Mac with the rest of tcp: it fails with them (Step 1's cause).

- [ ] **Step 3: Rename the file; put the numbers under names**

`git mv` and the mentions first, as its own commit: `Network's POSIX system calls are in system_posix.rig` (Windows suite and Linux CI unchanged by it). Then in `system_posix.rig`: the table above in `#if OS == .MACOS { ... } else { ... }`, `ERRNO_*` and `LOOKUP_*` names likewise, and `map_system_error` and `sys_lookup` written with the names, mapping each code to what it maps to today. `os_ioctl` variadic, called as today. `sys_lookup_entry` reads `ai_addr` at word `ADDRINFO_ADDRESS_WORD` (macOS's `struct addrinfo` has `ai_canonname` before `ai_addr`; `ai_addrlen` is at byte 16 and `ai_next` at byte 40 on both).

- [ ] **Step 4: The sockaddr's length byte, and the family without `SO_DOMAIN`**

`socket.rig`: on macOS a sockaddr starts with its length (`sin_len`, `sin6_len`: 16 or 28) and a 1-byte family at 1; on Linux the family is a 2-byte little-endian number at 0. `write_sockaddr` writes each system's form; `sockaddr_family` reads it, and `read_sockaddr` uses it. `sys_family` asks `getsockname` (which gives the family for a socket not yet bound too, checked on both systems) and reads it with `sockaddr_family`, on both systems; `OPTION_DOMAIN` goes.

- [ ] **Step 5: No `SIGPIPE` on macOS**

macOS has no `MSG_NOSIGNAL`. On macOS `sys_socket` sets `OPTION_NO_SIGPIPE` to 1 on every socket it makes, before anything else; a failure closes the socket and gives the error. A socket `accept` gives inherits it from the listener (checked on the system), so `sys_accept` sets nothing. A socket a program wraps with `socket_from_system` has what the program gave it: the README says so.

- [ ] **Step 6: Run the tests on the Mac**

Run: Step 1's three, then `bin/run-tests --only tests/network`
Expected: the three pass, including `test_accepted_write_after_peer_closed` and `test_not_found`. Any failure left that comes from macOS answering differently from Linux (as `test_connect_to_any_ipv4`, `test_no_destination` may): hide it in the module when a mapping with no extra system call does, as the README's "What it hides between the systems" does for Windows; otherwise branch the test's expectation on `OS` and list it under the README's "What it doesn't hide". Each is a ledgered ruling. Then the three lines come off `tests/macos-pending` → `PASS`.

- [ ] **Step 7: README and spec**

README: the systems are Windows, Linux and macOS throughout; `SYSTEM_SOCKET` is `s32` (the descriptor) on Linux and macOS; "What it hides": `SIGPIPE` (`MSG_NOSIGNAL` on Linux, `SO_NOSIGPIPE` on macOS, on the sockets Network makes and those it accepts), each macOS difference Step 6 hid; "What it doesn't hide": each one it left. The spec's module list: "the same on Windows, Linux and macOS".

- [ ] **Step 8: Windows still passes; commit**

Run: `bin\run-tests.exe --only tests/network --only docs`
Expected: PASS.
`git commit -m "On macOS Network connects, listens and looks names up"`

---

### Task 3: Network's datagrams and waiting on macOS

**Files:**
- Modify: `modules/Network/system_posix.rig` (`sys_receive_from`, macOS branch)
- Modify: `modules/Network/README.md`, comments in `poll.rig`
- Test: `tests/network/udp.rig` (new `test_datagram_fills_buffer`)
- Modify: `tests/macos-pending` (`tests/network/udp`, `tests/network/poll`, `tests/network/timeouts`)

**Interfaces:**
- Consumes: Task 2's `RECEIVE_TRUNCATE` (0x10 on macOS), `DONT_WAIT`, `POLL_PEER_CLOSED` (0 on macOS).
- Produces: on macOS, `os_recvmsg :: (descriptor: s32, message: *System_Message, flags: s32) -> s64 #foreign libc "recvmsg";` with `System_Message` (`struct msghdr`, 48 bytes: `name: *void` at 0, `name_length: u32` at 8, `vectors: *System_Vector` at 16, `vector_count: s32` at 24, `control: *void` at 32, `control_length: u32` at 40, `flags: s32` at 44) and `System_Vector` (`struct iovec`: `base: *void`, `length: u64`).

- [ ] **Step 1: Write `test_datagram_fills_buffer`**

IPv4 loopback: a datagram of 64 bytes into a 64-byte buffer. Asserts: count 64, `NONE`, the bytes equal. Then the same with IPv6. Run the whole of udp.rig on the Mac: it fails with the rest (`INVALID` before Task 2; with Task 2 in, `test_truncated_*` fails and the run may hang, which the runner's 60 s limit ends).

- [ ] **Step 2: A cut datagram on macOS**

macOS's `recvfrom` takes no `MSG_TRUNC` on input and gives the bytes it kept, so a cut datagram can't be told from a whole one (checked: a 10-byte datagram into 4 bytes gives 4, no error). On macOS `sys_receive_from` calls `os_recvmsg` with one vector over the buffer and the sockaddr room as its name, and says `MESSAGE_TOO_LONG` with the count kept when `flags & RECEIVE_TRUNCATE` is set; the name length comes back as `length`. `EINTR` is tried again, `DONT_WAIT` as today. Linux keeps `recvfrom` with `MSG_TRUNC`.

- [ ] **Step 3: Run udp, poll and timeouts on the Mac**

Run: `bin/rig test tests/network/udp.rig`, `poll.rig`, `timeouts.rig`
Expected: all pass, `test_datagram_fills_buffer` and `test_stream_readable_and_hang_up` among them. A failure from a macOS difference is handled by Task 2 Step 6's rule. Then the three lines come off `tests/macos-pending`, and `bin/run-tests --only tests/network` → every case `PASS`, none hanging.

- [ ] **Step 4: README and comments**

"What it hides": `HANG_UP` (macOS's `poll` gives `POLLHUP` for a peer's half-close itself, so nothing more is asked for there), a cut datagram (Linux's `MSG_TRUNC` gives the real length; macOS's `recvmsg` flags it). `poll.rig`'s comment on `POLL_PEER_CLOSED` says it is 0 on macOS and why.

- [ ] **Step 5: Windows still passes; commit**

Run: `bin\run-tests.exe --only tests/network`
Expected: PASS.
`git commit -m "On macOS Network sends and receives datagrams and waits on sockets"`

---

### Task 4: The pending list, and CI

**Files:**
- Modify: `tests/macos-pending` (only if a line this part's work made pass is left)

- [ ] **Step 1: Full suites on the Mac**

Run: `bin/unit-tests`, then `bin/run-tests`
Expected: 0 failed; no `is in tests/macos-pending but passes`; pending down by 10 from 69 end-to-end (the 4 Basic lines and 6 network lines). A test that timed out under load is rerun with `--only` before it counts.

- [ ] **Step 2: Full suites on Windows**

Run: `build.bat`, `bin\unit-tests.exe`, `bin\run-tests.exe`
Expected: 0 failed.

- [ ] **Step 3: PR and CI**

Push `macos/part-5-the-modules`; a draft PR into `milestone/macos`. Expected: every CI job green, Linux and macOS included. A failure is fixed on the branch and the run repeated.
