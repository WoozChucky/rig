# The Network module Implementation Plan

**Goal:** A `Network` module shipped with rig that gives Rig programs addresses, name lookup, TCP, UDP and polling of many sockets, the same on Windows x64 and Linux x86-64.

**Architecture:** Pure Rig in `modules/Network/`, over each system's socket calls declared `#scope_module` in one file per system (`ws2_32` on Windows, libc on Linux). Typed handles (`Tcp_Listener`, `Tcp_Stream`, `Udp_Socket`) hold a `Socket` that stores the system's handle plus one, so a zeroed handle is no socket. Every result comes with a `Net_Error`. Tests are `#test` programs in `tests/network/`, run by rig's test runner with `rig test`.

**Tech Stack:** Rig, Winsock 2 (`ws2_32`), Linux libc sockets, rig's `Testing` module, `tests/runner.cpp`.

**Spec:** `docs/superpowers/specs/2026-12-16-network-module-design.md`. Read it whole before any task; it is the authority where this plan is silent.

## Global Constraints

- Windows x64 and Linux x86-64 alike: the same names, results and `Net_Error` on both. Every task's tests run on both. Windows natively; Linux in WSL (`wsl -d Ubuntu`, the repository at `/mnt/c/dev/personal/rig`: `./build.sh && bin/run-tests`).
- Style as Basic's (`modules/Basic/file.rig`, `libc.rig`): procedures `snake_case`, types `Ada_Case`, enum values `UPPER_CASE`; a file header and a comment before each declaration saying what it is and why.
- The system's functions and constants are `#scope_module`. A program importing Network sees only the API in the spec.
- Nothing prints and nothing ends the program. Every failure is a returned `Net_Error`.
- Memory: only `resolve`, `address_to_string` and `endpoint_to_string` hand back memory, from their `allocator` parameter, `context.allocator` by default. Nothing else allocates beyond scratch freed before returning.
- Rig has no procedure overloading (only operators), so each API name is used once. The spec's `tcp_close` for two types becomes `tcp_listener_close(*Tcp_Listener)` and `stream_close(*Tcp_Stream)`.
- Times are milliseconds as `int`; `-1` means no limit.
- Tests use the loopback interface only, never the internet.
- No AI attribution anywhere: commits, code, comments, docs.
- Known baseline on the Windows machine: 5 tests fail for lack of system C headers: unit `read_system_types`, `read_system_function_redeclared`; run-tests "a C object built with the Windows SDK's headers shares printf and its options with the program", "a static library holding that object shares them too", `tests/bindings/system_types`. A task passes when only those fail.

## Review Focus

1. **An empty buffer.** `stream_read(s, buffer)` with `buffer.count == 0` would give `0, NONE`, which means "peer closed". A reasonable caller expects a mistake to be called one. It gives `0, INVALID`, and `stream_write` with no data gives `0, NONE` (nothing to do). Pinned in Task 2.
2. **Writes bigger than the socket's buffer.** A few megabytes through `stream_write_all` must arrive intact and in order. Single-threaded, that only works with the reader polled. Pinned in Task 4 (4 MiB through a poll loop, checked byte for byte).
3. **A closed slot in a poll list.** A server keeps `Poll_Item`s in an array and closes some. An item whose socket is zero (no socket) is skipped, with `ready` cleared, never an error, as `poll` skips a negative fd. Pinned in Task 4.
4. **Port 0 and the endpoints a server reports.** Listening on port 0 gets a real port from `local_endpoint`. The accepted stream's `peer_endpoint` equals the client's `local_endpoint`. Pinned in Task 2.
5. **IPv6 text forms.** `::ffff:1.2.3.4` (IPv4-mapped), `fe80::1%3` (scope id), the longest zero run compressed and lowercase hex on output, and `[::1]:80` for an endpoint. Pinned in Task 1.

---

### Task 1: The module, addresses and errors, and the test suite

**Files:**
- Create: `modules/Network/module.rig` (the header and `#load`s), `modules/Network/address.rig`, `modules/Network/error.rig`
- Create: `tests/network/address.rig`
- Modify: `tests/runner.cpp` (a `tests/network` step after `testing_own_tests_test`; its rule in the header comment)

**Interfaces:**
- Produces:
  - `Address_Family :: enum { IPV4; IPV6; }`
  - `Address :: struct { family: Address_Family; bytes: [16]u8; scope_id: u32; }` (IPv4 in `bytes[0..3]`, network order)
  - `Endpoint :: struct { address: Address; port: u16; }`
  - `parse_address :: (text: string) -> Address, bool`
  - `address_to_string :: (address: Address, allocator := context.allocator) -> string`
  - `endpoint_to_string :: (endpoint: Endpoint, allocator := context.allocator) -> string`
  - `endpoint :: (address: Address, port: u16) -> Endpoint`
  - `IPV4_ANY`, `IPV4_LOOPBACK`, `IPV6_ANY`, `IPV6_LOOPBACK`: `Address` constants
  - `Net_Error`: the spec's enum, values in its order
  - `net_error_string :: (error: Net_Error) -> string`, a constant string per value
  - The runner step: each `tests/network/NAME.rig` runs as `RIG test tests/network/NAME.rig` from the repository's root. It passes when the exit code is 0 and stderr is empty, and is reported as `tests/network/NAME`. Output isn't compared, since skips differ by system.

- [ ] **Step 1: Fetch Linux's LLVM, once.** In WSL: `cd /mnt/c/dev/personal/rig && scripts/get_llvm.sh && ./build.sh && bin/unit-tests && bin/run-tests`. Expected: builds, and the suites pass except anything Linux-environmental, which you record as Linux's baseline in your report. Skip this if `deps/llvm-linux` exists and builds.
- [ ] **Step 2: Write `tests/network/address.rig`**, a `#test` per case:
  - `test_parse_ipv4`: `"127.0.0.1"` → IPV4, bytes `127,0,0,1`. Bad: `"256.0.0.1"`, `"1.2.3"`, `"1.2.3.4.5"`, `""`, `"01.2.3.4"` → `false`.
  - `test_parse_ipv6`: `"::1"`, `"::"`, `"2001:db8::8a2e:370:7334"`, `"::ffff:1.2.3.4"` (bytes 10, 11 = 0xff, last four `1,2,3,4`), `"fe80::1%3"` (scope_id 3). Bad: `":::"`, `"1::2::3"`, `"12345::"`, `"fe80::1%"`.
  - `test_address_text`: round trip of each good address. Output is lowercase, the longest run of zero groups compressed (the first of equal runs), a single zero group not compressed, `::ffff:1.2.3.4` kept dotted, and `%3` kept.
  - `test_endpoint_text`: `"127.0.0.1:80"`, `"[::1]:80"`, `"[fe80::1%3]:8080"`.
  - `test_constants`: `IPV4_LOOPBACK` prints `"127.0.0.1"`, `IPV6_LOOPBACK` `"::1"`, `IPV4_ANY` `"0.0.0.0"`, `IPV6_ANY` `"::"`.
  - `test_error_strings`: every `Net_Error` value has a non-empty string, and `REFUSED`'s is `"connection refused"`.
  - Free every string the tests make; the Testing module's leak check must stay quiet.
- [ ] **Step 3: Wire the runner step.** Run `bin/run-tests`. Expected: `tests/network/address` FAILS (`there's no module 'Network'`).
- [ ] **Step 4: Implement** the module file and the two files, in pure Rig, with no system calls. The module header says what Network is, what allocates, and that it is for run-time programs only (not `#run`; spec Non-goals).
- [ ] **Step 5: Run** `build.bat`, `bin/run-tests`, `bin/unit-tests` on Windows, and `./build.sh && bin/run-tests && bin/unit-tests` in WSL. Expected: `tests/network/address` passes on both, and only the baseline fails.
- [ ] **Step 6: Commit** — "Network: addresses and errors"

### Task 2: Sockets and TCP

**Files:**
- Create: `modules/Network/system_windows.rig`, `modules/Network/system_linux.rig` (each under `#if OS`, all `#scope_module`), `modules/Network/socket.rig`, `modules/Network/tcp.rig`
- Create: `tests/network/tcp.rig`

**Interfaces:**
- Consumes: Task 1's `Address`, `Endpoint`, `Net_Error`, `IPV4_LOOPBACK`, `IPV6_LOOPBACK`.
- Produces:
  - `Socket :: struct { stored: u64; }`: the system's handle plus one, 0 for none (spec, Sockets and handles)
  - `SYSTEM_SOCKET`: `u64` on Windows, `s32` on Linux
  - `socket_system_handle :: (socket: Socket) -> SYSTEM_SOCKET`
  - `socket_from_system :: (handle: SYSTEM_SOCKET) -> Socket`
  - `Tcp_Listener :: struct { socket: Socket; }`, `Tcp_Stream :: struct { socket: Socket; }`
  - `Shutdown :: enum { READ; WRITE; BOTH; }`
  - `tcp_listen :: (endpoint: Endpoint, backlog := 128) -> Tcp_Listener, Net_Error`
  - `tcp_accept :: (listener: Tcp_Listener) -> Tcp_Stream, Endpoint, Net_Error`
  - `tcp_connect :: (endpoint: Endpoint) -> Tcp_Stream, Net_Error` (blocking; Task 4 adds `timeout_ms := -1`)
  - `stream_read :: (stream: Tcp_Stream, buffer: []u8) -> int, Net_Error`
  - `stream_write :: (stream: Tcp_Stream, data: []u8) -> int, Net_Error`
  - `stream_write_all :: (stream: Tcp_Stream, data: []u8) -> Net_Error`
  - `stream_shutdown :: (stream: Tcp_Stream, how: Shutdown) -> Net_Error`
  - `stream_close :: (stream: *Tcp_Stream)`, `tcp_listener_close :: (listener: *Tcp_Listener)`
  - `local_endpoint :: (socket: Socket) -> Endpoint, Net_Error`, `peer_endpoint :: (stream: Tcp_Stream) -> Endpoint, Net_Error`
  - `set_no_delay`, `set_keep_alive :: (stream: Tcp_Stream, on: bool) -> Net_Error`; `set_receive_buffer`, `set_send_buffer :: (socket: Socket, bytes: int) -> Net_Error`
  - `net_last_system_error :: () -> s32`
  - Module-internal, for Tasks 3-5: the system layer's socket, bind, connect, sockaddr conversion, error mapping (`map_system_error`) and Winsock's start-up on first use (`ensure_started() -> bool`).

- [ ] **Step 1: Write `tests/network/tcp.rig`.** IPv4 and IPv6 each. Each IPv6 case first tries to listen on `[::1]:0` and calls `skip(t, "no IPv6 loopback")` when that gives `ADDRESS_NOT_AVAILABLE`.
  - `test_echo_ipv4` / `test_echo_ipv6`: listen on port 0; `local_endpoint` gives a nonzero port; connect; accept; `peer_endpoint(accepted)` equals the client's `local_endpoint` (Review Focus 4); write `"hello"` with `stream_write_all`; read `"hello"` exactly; the client shuts down `WRITE`, and the server's read gives `0, NONE`.
  - `test_refused`: connect to a port taken from a listener that was then closed → `REFUSED`.
  - `test_address_in_use`: listen twice on one port → the second gives `ADDRESS_IN_USE`.
  - `test_write_after_peer_closed`: the server closes the accepted stream; the client writes until an error. It must be `RESET`, and the program keeps running (no `SIGPIPE` on Linux).
  - `test_zeroed_handle`: `s: Tcp_Stream;` (zeroed) → `stream_read` gives `INVALID`; `stream_close(*s)` twice is harmless; then writing to standard output with `print` still works.
  - `test_empty_buffers` (Review Focus 1): reading into an empty view gives `0, INVALID`; writing an empty view gives `0, NONE`.
  - `test_options`: `set_no_delay`, `set_keep_alive`, `set_receive_buffer(65536)` and `set_send_buffer(65536)` give `NONE` on a connected stream.
  - `test_listen_restart`: listen, accept one connection, close both, listen again on the same port at once → `NONE`.
  - `test_ipv6_only`: a listener on `[::]:P` refuses an IPv4 connect to `127.0.0.1:P` (`REFUSED`), on both systems. Skipped like the other IPv6 cases.
- [ ] **Step 2: Run** `bin/run-tests`. Expected: `tests/network/tcp` FAILS (unknown procedures).
- [ ] **Step 3: Implement.**
  - Windows: `ws2_32` through `#system_library "ws2_32"`. Winsock starts on first use (`WSAStartup` 2.2, a module-scope flag; failure gives `NO_RESOURCES`). Reuse-address is `SO_EXCLUSIVEADDRUSE`.
  - Linux: `#foreign libc`. Reuse-address is `SO_REUSEADDR`. Writes use `MSG_NOSIGNAL`.
  - Both:
    - Accepted streams are made blocking.
    - `IPV6_V6ONLY` is set on every IPv6 socket.
    - `sockaddr_in`/`sockaddr_in6` are laid out per system. Check each struct's size with a `#assert`, or a comment where Rig has none.
    - Error codes map in each system's file, to the spec's names.
- [ ] **Step 4: Run** the suites on Windows and in WSL. Expected: `tests/network/tcp` and `address` pass on both; only the baseline fails.
- [ ] **Step 5: Commit** — "Network: sockets and TCP"

### Task 3: UDP

**Files:**
- Create: `modules/Network/udp.rig`
- Modify: the system files (the calls UDP needs)
- Create: `tests/network/udp.rig`

**Interfaces:**
- Consumes: Task 2's `Socket`, the system layer, `map_system_error`, `ensure_started`.
- Produces:
  - `Udp_Socket :: struct { socket: Socket; }`
  - `udp_bind :: (endpoint: Endpoint) -> Udp_Socket, Net_Error`
  - `udp_open :: (family: Address_Family) -> Udp_Socket, Net_Error`
  - `udp_send_to :: (udp: Udp_Socket, data: []u8, to: Endpoint) -> int, Net_Error`
  - `udp_receive_from :: (udp: Udp_Socket, buffer: []u8) -> int, Endpoint, Net_Error`
  - `udp_connect :: (udp: Udp_Socket, endpoint: Endpoint) -> Net_Error`
  - `udp_send :: (udp: Udp_Socket, data: []u8) -> int, Net_Error`, `udp_receive :: (udp: Udp_Socket, buffer: []u8) -> int, Net_Error`
  - `udp_close :: (udp: *Udp_Socket)`
  - `set_broadcast :: (udp: Udp_Socket, on: bool) -> Net_Error`

- [ ] **Step 1: Write `tests/network/udp.rig`**, IPv4 and IPv6, with IPv6 skipped as in Task 2:
  - `test_send_receive`: bind on port 0; an `udp_open` socket sends `"ping"` to it; `udp_receive_from` gives 4 bytes `"ping"` and the sender's endpoint, which equals the sender's `local_endpoint`.
  - `test_connected`: `udp_connect` both ways; `udp_send` and `udp_receive` work.
  - `test_truncated`: a 100-byte datagram into a 10-byte buffer gives `10, MESSAGE_TOO_LONG` and the first 10 bytes, on both systems.
  - `test_no_reset_after_unreachable`: send to a closed loopback port from an unconnected socket, then receive with another sender's datagram queued. The receive gives that datagram, not `RESET` (`SIO_UDP_CONNRESET` off on Windows).
  - `test_broadcast_option`: `set_broadcast(u, true)` gives `NONE`.
  - `test_zeroed`: a zeroed `Udp_Socket` gives `INVALID`.
- [ ] **Step 2: Run** `bin/run-tests`. Expected: `tests/network/udp` FAILS.
- [ ] **Step 3: Implement.** On Linux, receive with `MSG_TRUNC` to learn a datagram's real length. On Windows, `WSAEMSGSIZE` means it was truncated.
- [ ] **Step 4: Run** the suites on Windows and in WSL. Expected: `tests/network/*` pass on both; only the baseline fails.
- [ ] **Step 5: Commit** — "Network: UDP"

### Task 4: Polling, non-blocking mode and timeouts

**Files:**
- Create: `modules/Network/poll.rig`
- Modify: `modules/Network/tcp.rig` (`tcp_connect_start`, `tcp_connect_finish`, `tcp_connect`'s timeout), `modules/Network/socket.rig` (non-blocking, timeouts), the system files
- Create: `tests/network/poll.rig`, `tests/network/timeouts.rig`

**Interfaces:**
- Consumes: Tasks 2 and 3.
- Produces:
  - `Poll_Events :: enum_flags { READ; WRITE; ERROR; HANG_UP; }`
  - `Poll_Item :: struct { socket: Socket; wants: Poll_Events; ready: Poll_Events; }`
  - `net_poll :: (items: []Poll_Item, timeout_ms: int) -> int, Net_Error`
  - `set_non_blocking :: (socket: Socket, on: bool) -> Net_Error`
  - `set_read_timeout`, `set_write_timeout :: (socket: Socket, ms: int) -> Net_Error`
  - `tcp_connect_start :: (endpoint: Endpoint) -> Tcp_Stream, Net_Error`
  - `tcp_connect_finish :: (stream: Tcp_Stream) -> Net_Error`
  - `tcp_connect :: (endpoint: Endpoint, timeout_ms := -1) -> Tcp_Stream, Net_Error` (Task 2's, now with a timeout)

- [ ] **Step 1: Write `tests/network/poll.rig`:**
  - `test_listener_readable`: an empty poll of a listener with a timeout of 0 gives 0. After a connect, it gives `READ`.
  - `test_stream_readable_and_hang_up`: data gives `READ`. The peer's `stream_shutdown(WRITE)` gives `READ | HANG_UP`, and the read gives `0, NONE`. A peer that closes with data it never read resets the connection: poll gives `READ | HANG_UP`, and the read gives `RESET`.
  - `test_would_block`: a non-blocking stream with no data reads `WOULD_BLOCK`. A non-blocking listener with nothing waiting accepts `WOULD_BLOCK`.
  - `test_connect_start_finish`: `tcp_connect_start` to a listener gives `NONE` or `WOULD_BLOCK`. Poll for `WRITE`, then `tcp_connect_finish` gives `NONE`. To a closed port: poll gives `ERROR` or `WRITE`, and finish gives `REFUSED`, on both systems.
  - `test_zero_slot` (Review Focus 3): an item with a zeroed socket among live ones is skipped, `ready` cleared, and the call doesn't fail.
  - `test_echo_server_many_clients`: one listener, 5 clients, everything non-blocking in one poll loop. Each client sends its index and gets it echoed back; the loop ends when all 5 are answered and closed.
  - `test_large_transfer` (Review Focus 2): 4 MiB of a known pattern through a poll loop, writer non-blocking. The reader gets every byte, in order.
  - `test_udp_readable`: a datagram makes a `Udp_Socket` `READ`.
- [ ] **Step 2: Write `tests/network/timeouts.rig`:**
  - `test_read_timeout`: `set_read_timeout(s, 100)`. A read with no data gives `TIMED_OUT` after at least 100 ms. Data sent afterwards is then read normally: the stream stays usable.
  - `test_connect_timeout`: Linux only, `skip(t, "Windows refuses a full backlog instead of letting a connect hang")` on Windows. Fill a backlog-1 listener that never accepts until a connect hangs, then `tcp_connect(ep, 200)` gives `TIMED_OUT`.
  - `test_connect_timeout_refused`: `tcp_connect(closed_port, 1000)` gives `REFUSED` quickly, not `TIMED_OUT`.
- [ ] **Step 3: Run** `bin/run-tests`. Expected: both FAIL.
- [ ] **Step 4: Implement.**
  - Polling: `poll` with `POLLRDHUP` on Linux, `WSAPoll` on Windows, mapping to the spec's meaning of `HANG_UP` (spec, Waiting on many sockets).
  - On Windows, a non-blocking connect that failed is found by reading `SO_ERROR` after `WSAPoll`, so the result matches Linux.
  - Read and write timeouts are built by polling inside `stream_read`/`stream_write` when a timeout is set, kept per socket in module-scope state keyed by the handle, or in another way you justify, so a stream stays usable after `TIMED_OUT` on Windows (spec, Left to the builder). Linux's `EAGAIN` from a timeout maps to `TIMED_OUT`, never `WOULD_BLOCK`.
- [ ] **Step 5: Run** the suites on Windows and in WSL. Expected: all `tests/network/*` pass, with `test_connect_timeout` skipped on Windows; only the baseline fails.
- [ ] **Step 6: Commit** — "Network: polling, non-blocking mode and timeouts"

### Task 5: Name lookup

**Files:**
- Create: `modules/Network/resolve.rig`
- Modify: the system files (`getaddrinfo` on Linux; `GetAddrInfoW` on Windows, with the name in UTF-16 as Basic's `wide.rig` makes it)
- Create: `tests/network/resolve.rig`

**Interfaces:**
- Consumes: Tasks 1-2.
- Produces: `resolve :: (host: string, port: u16, allocator := context.allocator) -> []Endpoint, Net_Error`

- [ ] **Step 1: Write `tests/network/resolve.rig`:**
  - `test_numeric`: `resolve("127.0.0.1", 80)` gives exactly one endpoint, `127.0.0.1:80`. `"::1"` gives `[::1]:80`.
  - `test_localhost`: `resolve("localhost", 8080)` gives at least one endpoint, each a loopback address with port 8080, without duplicates.
  - `test_not_found`: `resolve("does-not-exist.invalid", 80)` gives `NOT_FOUND` and an empty view.
  - `test_connect_by_name`: listen on `127.0.0.1:0`, resolve `localhost` with that port, and connect to the first IPv4 endpoint.
  - `test_allocator`: with a pool allocator given, the view comes from it, and nothing comes from the context's allocator (the leak check stays quiet).
- [ ] **Step 2: Run** `bin/run-tests`. Expected: FAIL.
- [ ] **Step 3: Implement.** A numeric address resolves without a lookup. Duplicates are dropped. The system's list is freed before returning.
- [ ] **Step 4: Run** the suites on Windows and in WSL. Expected: pass on both; only the baseline fails.
- [ ] **Step 5: Commit** — "Network: name lookup"

### Task 6: Documentation

**Files:**
- Create: `modules/Network/README.md`
- Modify: `modules/Network/module.rig` (the header, complete), `docs/rig-spec.md` 2.14 (the modules shipped with rig), `README.md` (wherever it lists modules), `CONTRIBUTING.md` (the `tests/network` suite, beside the others)

- [ ] **Step 1: Write** the README in Basic's README style:
  - What Network is (the raw level; TLS and HTTP are other modules).
  - A short echo-server example using `net_poll`.
  - Every procedure, grouped as in the spec.
  - The errors, and what allocates.
  - What it hides between the systems: `SIGPIPE`, dual-stack, `HANG_UP`, `SIO_UDP_CONNRESET`, Winsock's start-up.
  - That it is for run-time programs only.
  - Spec 2.14 gains Network in its list, with one line on what it is.
- [ ] **Step 2: Check** that the README's example compiles. Put it in `tests/network/readme_example.rig` as a `#test` that runs it against itself on loopback.
- [ ] **Step 3: Run** the suites on Windows and in WSL. Expected: only the baseline fails.
- [ ] **Step 4: Commit** — "Network: documentation"
