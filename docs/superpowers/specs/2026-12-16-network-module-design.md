# The Network module

A module that ships with rig, beside Basic and Testing, that gives Rig programs sockets on Windows and Linux: addresses, name lookup, TCP, UDP, and waiting on many sockets at once. It is the raw level. TLS and HTTP will be separate modules built on it later.

## Why

Rig programs can't talk to a network today. The compiler itself can (`src/net.h`, for `rig get`), but nothing is there for a program. A prototype in a playground project (`modules/Network`, Windows only, listen and bind only) showed that the system calls are reachable from Rig with `#foreign` and `#system_library`. It also showed what a standard module needs and the prototype lacks: a place in rig's `modules/`, Linux, the rest of TCP and UDP, parsed addresses and name lookup, errors that say why, no printing, no set-up call for the program to make, and the system's functions kept out of the importer's names.

Network is the base the later TLS and HTTP modules, and programs such as a game server, will be written on. So its first job is to be correct and the same on both systems, not to be convenient at a high level.

## Goals

- Sockets for Rig programs on Windows x64 and Linux x86-64, with the same behaviour, the same errors and the same names on both.
- IPv4 and IPv6 addresses, held parsed; endpoints (an address and a port); text to address and back.
- Name lookup: a host's name to its addresses.
- TCP: listen, accept, connect (with a timeout), read, write, shut down one direction, close; the common options.
- UDP: bind, send to, receive from, connected UDP, broadcast.
- Blocking calls by default, with timeouts; non-blocking mode when asked; one call that waits on many sockets.
- Errors as an enum, the same on both systems, returned beside results. Never printed.
- Tested on both systems over the loopback interface.

## Non-goals

- TLS and HTTP: modules of their own, later.
- A `Stream` interface (a struct of procedures, as `Allocator` is) to make TCP, TLS, files and buffers interchangeable. That belongs with TLS and HTTP, and probably in Basic so files can use it. Network will then gain a small adapter, `tcp_stream_as_stream`.
- An event loop, callbacks, a scheduler, or anything that decides how a program is structured.
- Threads. Rig has none yet (spec 7.10, "left for later"). Waiting on many sockets is how a single-threaded program serves many clients.
- Unix-domain sockets, raw IP, multicast, `sendfile`, scatter/gather I/O, out-of-band data.
- Name lookup that can be polled. The system gives no portable way to, so `resolve` blocks.
- macOS or any system rig doesn't build for.
- **Networking while compiling** (`#run`, build programs) (*my call, after the builder check*). Only run-time programs are supported. On Linux the compiler carries a statically linked C library (spec 10.8), whose `getaddrinfo` often can't look names up, and spec 10.9 keeps the compiler's own builds offline. The README says so. Windows may happen to work; it isn't promised or tested.

## Anti-goals

These would make it a failure even if it works:

- **It prints, or ends the program.** A library that writes "Failed to bind" to standard output takes a decision that is the program's. Every failure is returned.
- **One system's behaviour shows through.** Where Windows and Linux differ (error codes, `SIGPIPE`, IPv6 dual-stack defaults, what a closed peer gives), the program sees one behaviour, Network's.
- **The system's functions leak into the importer.** `socket`, `bind`, `send`, `connect`, `shutdown` and the rest are declared `#scope_module`, so a program that imports Network can still have a `send` of its own.
- **A set-up call the program has to know about.** Windows needs `WSAStartup`; Linux needs nothing. Network does Windows' start-up itself.
- **Allocation the program can't control.** Anything that hands back memory takes the context's allocator unless given another, as Basic does (spec 7.10).

## Approaches

Two decisions shaped the design. Both were taken in the conversation that led to this document.

**How it waits.**
1. Blocking calls with timeouts only. Simplest, but without threads a server serves one client at a time.
2. **Blocking calls, plus waiting on many sockets** (`poll` on Linux, `WSAPoll` on Windows), with non-blocking mode when asked. **Chosen:** it stays at the raw level, works without threads, and leaves TLS and HTTP free to be written either way.
3. An event loop with callbacks. Most capable, but a framework, not a raw layer, and it would decide for TLS and HTTP how they must be written.

**How raw the API is.**
1. One `Socket` type and procedures named after the system's calls, options passed through. Nothing hidden, but misuse (`accept` on a UDP socket) is only found at run time.
2. **Typed handles over the same calls:** `Tcp_Listener`, `Tcp_Stream`, `Udp_Socket`, each holding a `Socket`, with named option procedures. **Chosen:** still the raw level (no protocols, no buffering, no loop), but misuse is a compile error and TLS later has one clear thing to wrap. The `Socket` inside each handle stays reachable for whatever the module doesn't cover.

Structs of procedure pointers were considered for the handles and left out. Network has only one system per build, chosen at compile time with `#if OS`, so a table of procedures would cost indirect calls and buy nothing. The interface belongs where code must treat different streams alike (Non-goals, above).

## Design

The names and signatures here are the design's proposal. The builder may adjust a detail where the language makes the given one awkward, keeping its intent, and says so.

### Where it lives

`modules/Network/`, shipped with rig as Basic, Testing and Compiler are, imported as `#import "Network";`. The module file loads its parts; the system's functions sit in one file per system, all `#scope_module`. The playground's prototype is not carried over.

### Addresses

```rig
Address_Family :: enum { IPV4; IPV6; }

Address :: struct {
    family: Address_Family;
    bytes: [16]u8;      // IPv4 in the first 4, in network order
    scope_id: u32;      // IPv6 only: the interface of a link-local address
}

Endpoint :: struct {
    address: Address;
    port: u16;
}

parse_address :: (text: string) -> Address, bool;       // "127.0.0.1", "::1", "fe80::1%3"
address_to_string :: (address: Address, allocator := context.allocator) -> string;
endpoint_to_string :: (endpoint: Endpoint, allocator := context.allocator) -> string;  // "127.0.0.1:80", "[::1]:80"
```

**Scope ids are numeric only** (*decided during the build*): `fe80::1%3` is read, an interface's name (`fe80::1%eth0`) is refused, since reading one needs a system call and parsing is pure.

Constants and helpers for the common addresses: the IPv4 and IPv6 any and loopback addresses, and making an endpoint from an address and a port. `print` should show an `Address` and an `Endpoint` readably if Basic's printing gives a way to; otherwise `address_to_string` is the way.

### Name lookup

```rig
resolve :: (host: string, port: u16, allocator := context.allocator) -> []Endpoint, Net_Error;
```

Through the system's `getaddrinfo`, both families, in the order the system gives, without duplicates. A numeric address resolves to itself without a lookup. The view is the caller's to free. It blocks.

Decided during the build, so that both systems answer alike:
- `"invalid"` and any name ending in `".invalid"` (any case, an optional dot at the end) give `NOT_FOUND` with no lookup, after the checks below: RFC 6761 (6.4) keeps that domain from existing and asks that it be answered locally, so no query for it leaves the machine.
- ASCII names only. Any byte >= 0x80 gives `INVALID`; a program that wants an internationalised name passes its Punycode `xn--` form. (This replaces the design's `GetAddrInfoW` for non-ASCII names, in the builder's list below.)
- Dotted decimal is the only numeric form. What C's `inet_aton` also reads (hexadecimal, octal, fewer than four parts), and any of these forms with a dot at the end (`1.2.3.4.`, which glibc reads as an address; decided in review), gives `NOT_FOUND` without a lookup, since one system reads those and the other doesn't.
- A temporary resolver failure (`EAI_AGAIN`, `WSATRY_AGAIN`) gives `UNREACHABLE`.

### Errors

```rig
Net_Error :: enum {
    NONE;
    WOULD_BLOCK;            // non-blocking: try again when ready
    TIMED_OUT;
    REFUSED;                // nothing listening there
    RESET;                  // the peer reset the connection
    ABORTED;                // decided during the build: accept found a pending connection the system dropped (rare)
    NOT_CONNECTED;
    ADDRESS_IN_USE;
    ADDRESS_NOT_AVAILABLE;  // not an address of this machine, or no destination (the any address, IPv4-mapped, port 0)
    UNREACHABLE;            // host or network
    NOT_FOUND;              // name lookup: no such host
    MESSAGE_TOO_LONG;       // UDP
    ACCESS_DENIED;          // e.g. a port below 1024 (on Linux), or broadcast not enabled
    NO_RESOURCES;           // out of sockets, buffers or memory
    INVALID;                // a bad argument or a closed handle
    OTHER;                  // anything else
}

net_error_string :: (error: Net_Error) -> string;   // "connection refused"
net_last_system_error :: () -> s32;                 // errno or WSAGetLastError() of the last OTHER
```

Each system's codes map onto these in one place per system. A peer that closes its end in an orderly way is not an error: a read gives 0 bytes and `NONE`.

### Sockets and handles

```rig
Socket :: struct { stored: u64; }   // 0: no socket (see below)

Tcp_Listener :: struct { socket: Socket; }
Tcp_Stream   :: struct { socket: Socket; }
Udp_Socket   :: struct { socket: Socket; }

socket_system_handle :: (socket: Socket) -> SYSTEM_SOCKET;   // the system's own: SOCKET on Windows, the fd on Linux
socket_from_system   :: (handle: SYSTEM_SOCKET) -> Socket;
```

**A zeroed handle is no socket, on both systems** (*my call, after the builder check*). Rig has no field defaults: `s: Tcp_Stream;` is all zero bytes (spec 3.9, 4.3). On Linux fd 0 is standard input, so if the stored value were the fd itself, closing a handle that was never opened would close standard input. So `Socket` stores the system's handle plus one: 0 means no socket on both systems, and the system's own value is reached through `socket_system_handle`, never the field. That keeps the anti-goal: one behaviour, Network's.

Closing takes a pointer, closes the system's handle and sets the handle to 0, so closing twice does nothing. A call on a closed or never-opened handle gives `INVALID`.

### TCP

```rig
tcp_listen  :: (endpoint: Endpoint, backlog := 128) -> Tcp_Listener, Net_Error;
tcp_accept  :: (listener: Tcp_Listener) -> Tcp_Stream, Endpoint, Net_Error;    // the peer's endpoint
tcp_connect :: (endpoint: Endpoint, timeout_ms := -1) -> Tcp_Stream, Net_Error;

stream_read      :: (stream: Tcp_Stream, buffer: []u8) -> int, Net_Error;    // 0 and NONE: the peer closed
stream_write     :: (stream: Tcp_Stream, data: []u8) -> int, Net_Error;      // may write fewer
stream_write_all :: (stream: Tcp_Stream, data: []u8) -> Net_Error;           // loops until all are written
stream_shutdown  :: (stream: Tcp_Stream, how: Shutdown) -> Net_Error;        // Shutdown :: enum { READ; WRITE; BOTH; }

tcp_listener_close :: (listener: *Tcp_Listener);   // decided during the build: Rig has no overloading,
stream_close       :: (stream: *Tcp_Stream);       // so the design's two tcp_close are these two names

local_endpoint :: (socket: Socket) -> Endpoint, Net_Error;
peer_endpoint  :: (stream: Tcp_Stream) -> Endpoint, Net_Error;
```

- `tcp_listen` sets reuse-address before binding (on Windows, the safe equivalent, `SO_EXCLUSIVEADDRUSE`, not `SO_REUSEADDR`, which there means something else), so a server restarted at once can bind again.
- **Connecting without waiting** (*my call, after the builder check*): a program that polls starts a connect and finishes it separately:
  ```rig
  tcp_connect_start  :: (endpoint: Endpoint) -> Tcp_Stream, Net_Error;  // non-blocking; NONE: connected already, WOULD_BLOCK: in progress
  tcp_connect_finish :: (stream: Tcp_Stream) -> Net_Error;              // after net_poll says WRITE (decided during the build; the design said WRITE or ERROR): NONE, or why it failed
  ```
  The stream `tcp_connect_start` gives is non-blocking; `set_non_blocking(s, false)` turns it back. `tcp_connect_finish` reads the socket's error (`SO_ERROR`) and maps it like any other (`REFUSED`, `UNREACHABLE`, `TIMED_OUT`). Called before the connect is done, it gives `WOULD_BLOCK`. **Call it once per connect** (*decided during the build*): after a failure Linux gives the socket's error to the first call only, so a second call gives `NOT_CONNECTED` there, where Windows gives the failure again. The difference is documented, not hidden.
- `tcp_connect` (blocking) is built on those two: start, then `net_poll` on the one socket with the timeout, then finish, then back to blocking. A timeout gives `TIMED_OUT` and closes the half-made socket. `-1` waits as long as the system does.
- Writing to a connection the peer has closed gives `RESET` on both systems. On Linux that means sending with `MSG_NOSIGNAL`, so the program isn't killed by `SIGPIPE`.
- Endpoints are IPv4 or IPv6. Listening on the IPv6 any address listens on IPv6 only, on both systems (`IPV6_V6ONLY` set; the two systems' defaults differ). A server for both listens twice.

Decided during the build (after the final review), so that both systems answer alike:
- The any address (`0.0.0.0`, `::`) as a destination gives `ADDRESS_NOT_AVAILABLE` from `tcp_connect_start` (so `tcp_connect`), `udp_connect` and `udp_send_to`, before any system call. Linux would take it for this machine; Windows refuses. It is not mapped to the loopback: explicit beats magic. So do an IPv4-mapped address (an IPv6 socket is IPv6 only; Linux says `UNREACHABLE`) and port 0 (Linux refuses a connect and fails a send as `INVALID`, Windows sends), and binding an IPv4-mapped address (Linux says `INVALID`): decided in review.
- A port a listener holds on another address of the machine is `ADDRESS_IN_USE` on both (Windows says `WSAEACCES` under `SO_EXCLUSIVEADDRUSE`, and keeps no ports for the privileged, so its `WSAEACCES` from a bind is always this).
- A write after the program shut its own writing down is `RESET` on both (Windows' `WSAESHUTDOWN`, Linux's `EPIPE`); a read after it shut its reading down, that waits, gives 0 and `NONE` on both. Windows' `WSAECONNABORTED` is `RESET` for a read as for a write.
- A connection the peer reset while it waited to be accepted is accepted on both, and its first read is `RESET` (found in review; the build had expected `ABORTED`). `ABORTED` is for an accept the system fails for a pending connection it dropped (Linux's `ECONNABORTED`; Windows' `WSAECONNRESET` from `accept`), which both give rarely.

Left to the systems, and documented (the README's "What it doesn't hide"):
- A refused connect takes Windows about 2 s, as it tries the SYN again; Linux says `REFUSED` at once. A connect timeout under about 2 s can't tell refused from timed out on Windows (`TIMED_OUT`). Not hideable cheaply.
- A read after writing to a peer that had closed (its system answers the write with a reset): Windows `RESET`, Linux 0 and `NONE`, as Linux gives the end it had first; a second read after a reset likewise. Reading the socket's error on every end could turn a graceful close into an error, so it isn't.
- The rest of `Shutdown.READ`: on Windows `net_poll` and a read with a timeout don't see it (no `READ | HANG_UP`, `TIMED_OUT`), and data that arrives afterwards resets the connection; Linux sees it and takes the data.
- After a peer's reset, `peer_endpoint` and `stream_shutdown` give `NONE` on Windows and `NOT_CONNECTED` on Linux. A stream whose connect failed is for closing.

### UDP

```rig
udp_bind     :: (endpoint: Endpoint) -> Udp_Socket, Net_Error;
udp_open     :: (family: Address_Family) -> Udp_Socket, Net_Error;          // unbound, for sending
udp_send_to  :: (udp: Udp_Socket, data: []u8, to: Endpoint) -> int, Net_Error;
udp_receive_from :: (udp: Udp_Socket, buffer: []u8) -> int, Endpoint, Net_Error;
udp_connect  :: (udp: Udp_Socket, endpoint: Endpoint) -> Net_Error;        // then udp_send / udp_receive
udp_send     :: (udp: Udp_Socket, data: []u8) -> int, Net_Error;
udp_receive  :: (udp: Udp_Socket, buffer: []u8) -> int, Net_Error;
udp_close    :: (udp: *Udp_Socket);
```

A datagram longer than the buffer is cut, and the read says `MESSAGE_TOO_LONG` with the bytes it kept, on both systems (Windows reports it; Linux needs `MSG_TRUNC` to know).

Decided during the build, so that both systems answer alike:
- A datagram over 65535 bytes gives `MESSAGE_TOO_LONG` with no system call.
- A family mismatch between socket and endpoint (an IPv6 socket and an IPv4 endpoint, or the reverse) gives `ADDRESS_NOT_AVAILABLE`. `udp_send` on a socket that isn't connected gives `NOT_CONNECTED`.
- An unconnected socket never reports a reset from a closed port (`SIO_UDP_CONNRESET` off on Windows). A connected one reports `REFUSED` from `udp_receive` on both systems, and from `udp_send` too on Linux.

### Options and timeouts

```rig
set_non_blocking   :: (socket: Socket, on: bool) -> Net_Error;
set_read_timeout   :: (socket: Socket, ms: int) -> Net_Error;   // -1: none
set_write_timeout  :: (socket: Socket, ms: int) -> Net_Error;
set_no_delay       :: (stream: Tcp_Stream, on: bool) -> Net_Error;
set_keep_alive     :: (stream: Tcp_Stream, on: bool) -> Net_Error;
set_broadcast      :: (udp: Udp_Socket, on: bool) -> Net_Error;
set_receive_buffer :: (socket: Socket, bytes: int) -> Net_Error;
set_send_buffer    :: (socket: Socket, bytes: int) -> Net_Error;
```

Times are milliseconds as `int`, as Basic's `sleep_milliseconds` takes them. A read or write that runs past its timeout gives `TIMED_OUT`.

Decided during the build:
- Network keeps the read and write timeouts itself, never the system's `SO_RCVTIMEO` and `SO_SNDTIMEO`, in a fixed table of 1024 sockets (so keeping them allocates nothing). A 1025th socket with a timeout gets `NO_RESOURCES`.
- Turning non-blocking on drops a socket's timeouts; setting a timeout >= 0 makes the socket blocking again. A socket is blocking, blocking with a limit, or non-blocking.
- A timeout above 2^31-1 ms is clamped to it; one below -1 is `INVALID`.
- `stream_write_all` applies the timeout per wait, not across the whole call.
- A timed read or write gives `TIMED_OUT`, never `WOULD_BLOCK`, and the stream stays usable.

### Waiting on many sockets

```rig
Poll_Events :: enum_flags { READ; WRITE; ERROR; HANG_UP; }

Poll_Item :: struct {
    socket: Socket;
    wants: Poll_Events;    // READ, WRITE
    ready: Poll_Events;    // set by net_poll; HANG_UP (with READ) and ERROR (an unknown handle) even when not wanted
}

net_poll :: (items: []Poll_Item, timeout_ms: int) -> int, Net_Error;   // how many are ready; 0 on a timeout
```

A listener is readable when a connection is waiting to be accepted; a stream when it has data or the peer closed; a UDP socket when a datagram has arrived. A connect in progress is writable when it finished; `tcp_connect_finish` says how it went. (The design said `ERROR` for a failed one; see below.)

**What `ERROR` and a socket's error mean** (*decided during the build*): `ERROR` means only a handle the system doesn't know (it was closed some other way than through Network). A socket error is not a flag of its own, since Linux's `POLLERR` goes once the error is taken and Windows' stays, and Windows shows a UDP error as readable: it shows as `READ` or `WRITE`, whichever is wanted (and `HANG_UP` for a stream), and the next call gives it. A failed non-blocking connect polls `READ | WRITE | HANG_UP` on both systems, and `tcp_connect_finish` says why.

**`HANG_UP` is level-triggered** (*decided during the build*): once the peer has shut down its sending side, every poll that includes the socket reports `READ | HANG_UP` at once, also when only `WRITE` is wanted. A program waiting to write on a half-closed stream should expect to wake repeatedly.

**`HANG_UP`** (*my call, after the builder check*) means the peer will send nothing more: it shut down its writing side or closed, gracefully or not. It always comes with `READ`, and the read tells which: 0 bytes and `NONE` for a graceful end, an error such as `RESET` otherwise. The two systems report this differently (Linux gives `POLLIN` for a peer's half-close and `POLLHUP` only when both directions are down; Windows' `WSAPoll` gives `POLLHUP` on a graceful close), so Network asks Linux for `POLLRDHUP` and maps both to this one meaning. The program's own writing side is unaffected: a stream with `HANG_UP` can still be written to until the peer resets it. `poll` on Linux, `WSAPoll` on Windows; where `WSAPoll` is known to differ (it doesn't report a failed non-blocking connect on older Windows), Network checks the socket's error itself so the program sees the same result.

### Windows start-up

The first call that needs Winsock starts it (`WSAStartup` 2.2), once, with a module-scope flag. It is never cleaned up; the process's end does that. If it fails, the call gives `NO_RESOURCES`. Rig has no threads, so the flag needs no lock; when threads come this must be revisited.

### Memory

Only `resolve`, `address_to_string` and `endpoint_to_string` hand back memory, from the allocator given, the context's by default. A host's name for the system is copied on the stack (decided during the build: names are ASCII and at most 255 bytes, so Windows' UTF-16 copy fits too). When the allocator has no memory, `address_to_string` and `endpoint_to_string` give the zeroed string, as Basic's string procedures do (decided during the build). Nothing else allocates.

## Testing

- **Where:** test programs under `tests/` that `#import "Network"` and `#import "Testing"`, with `#test` procedures, run by the test runner with `rig test`. Not `#test`s inside the module's files, so that importing Network never loads Testing.
- **Over the loopback interface only,** on both systems, never the internet: name lookup tests use `localhost` and numeric addresses.
- **What they cover:**
  - Address parsing and printing: IPv4, IPv6, zero compression, scope ids, bad text.
  - TCP over IPv4 and IPv6: listen on port 0 (the system picks one; `local_endpoint` says which), connect, write, read, the peer closing (0 and `NONE`), shutting down one direction.
  - Errors, the same on both systems: connecting to a closed port (`REFUSED`), also through `tcp_connect_start` and `tcp_connect_finish`; binding a port in use (`ADDRESS_IN_USE`); writing after the peer closed (`RESET`, and the program still running on Linux); a read timeout (`TIMED_OUT`); a call on a closed or never-opened (zeroed) handle (`INVALID`, and standard input untouched).
  - **The connect timeout** (*my call, after the builder check*): over loopback a connect is accepted or refused at once, so a real connect timeout can't be made there on both systems. On Linux, filling a listener's backlog makes the connect hang, and the test checks `TIMED_OUT` there. On Windows the same test is skipped, saying why, since Windows refuses instead.
  - UDP: send to and receive from, a connected socket, a datagram longer than the buffer (`MESSAGE_TOO_LONG`).
  - Polling: a listener, several streams and a UDP socket in one `net_poll`, non-blocking reads giving `WOULD_BLOCK`, a timeout returning 0, a non-blocking connect finishing.
  - A small echo server that serves several clients at once with `net_poll`, in one thread.
  - Name lookup: `localhost` gives at least one loopback endpoint; a name that can't exist (`.invalid`) gives `NOT_FOUND`.
- **Both systems:** the suites run on Windows and Linux (WSL or CI) before the work is merged.

## Documentation

- `modules/Network/README.md` and the module file's header, in Basic's style: what it does, each procedure, what allocates, how the systems differ underneath and how Network hides it.
- `docs/rig-spec.md` 2.14: Network among the modules shipped with rig.
- The repository's README, where it lists the modules.

## Left to the builder

- How the module's files are split, and the system layer's internal names.
- How each system's error codes map onto `Net_Error`, beyond the cases named above.
- Whether `tcp_close` can be one name for two types in Rig, or needs two names. (*Decided during the build:* two, `stream_close` and `tcp_listener_close`.)
- The exact text of `net_error_string`.
- How the tests are wired into rig's runner, following how existing `rig test` cases run.
- Points the builder check raised that keep one behaviour on both systems, for the builder to handle:
  - Linux's `EAGAIN` from a timed-out read versus non-blocking's `WOULD_BLOCK`. Map a timeout to `TIMED_OUT`.
  - Accepted sockets inherit the listener's non-blocking mode on Windows, not on Linux. Make them blocking on both.
  - Windows' UDP reports a connection reset after an ICMP port-unreachable, Linux's doesn't for unconnected sockets. Turn it off with `SIO_UDP_CONNRESET`.
  - Windows' read and write timeout options leave a socket in an undefined state after they fire. Build timeouts by polling where that matters, so a stream stays usable after `TIMED_OUT`.
  - Name lookup on Windows through `GetAddrInfoW`, for non-ASCII names. (*Decided during the build:* ASCII names only; see Name lookup.)
  - IPv6 tests skip, saying why, where `::1` isn't configured (some CI containers).
- **CI runs on Linux only.** The Windows suites run locally before merging.

## After this

- **Playground:** delete the prototype in the playground's `modules/Network`, and use rig's.
- **Later modules:** a `Stream` interface with TLS and HTTP; threads, then revisiting Windows' start-up flag.
