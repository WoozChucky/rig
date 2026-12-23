# Network

Network is Rig's sockets library, written in Rig over the system's own calls: IPv4 and IPv6 addresses, name lookup, TCP, UDP, and waiting on many sockets at once, on Windows, Linux and macOS, with the same names, the same results and the same errors on each. It is the raw level: no protocol, no buffering, no event loop. TLS and HTTP will be modules of their own, written on it. A program without threads serves many clients by waiting on all of them with `net_poll`; one with threads (the Threads module) may use Network from all of them (Threads, below).

Nothing in Network prints, and nothing ends the program: a failure is always returned, as a `Net_Error` beside the result. Windows' start-up (`WSAStartup`) is done by the first call that needs it, so a program has no set-up call to make.

## Importing it

Network ships with rig, so a program imports it by its name (spec 2.14), beside Basic, which it uses:

```rig
#import "Basic";
#import "Network";
```

Network is a scope of its own (spec 2.14). A program that imports it sees the public names below and none of the system's: `socket`, `bind`, `send`, `connect`, `shutdown` and the rest are `#scope_module`, so the program may have a `send` or a `connect` of its own.

## An echo server

This serves any number of clients, up to `MAX_CLIENTS`, in one thread: each step waits in `net_poll` for the listener or a client, then accepts a connection, echoes what a client sent, or closes a client whose end has come. It is `tests/network/readme_example.rig`, which runs it against itself on the loopback interface (`rig test tests/network/readme_example.rig`), so it compiles and works on every system.

```rig
#import "Basic";
#import "Network";

MAX_CLIENTS :: 8;

// A listener, and the streams it has accepted. A stream whose socket is zero
// is a free slot, and net_poll skips it.
Echo_Server :: struct {
    listener: Tcp_Listener;
    clients: [MAX_CLIENTS]Tcp_Stream;
}

// Listens at endpoint, port 0 for any free port.
echo_start :: (endpoint: Endpoint) -> Echo_Server, Net_Error {
    server: Echo_Server;
    error: Net_Error;
    server.listener, error = tcp_listen(endpoint);
    return server, error;
}

// Waits up to timeout_ms (-1: as long as it takes) until the listener or a
// client is ready, and serves what is: it accepts a connection, echoes what
// a client sent, and closes a client whose end has come. Gives how many
// sockets were ready, 0 when the time ran out.
echo_step :: (server: *Echo_Server, timeout_ms: int) -> int, Net_Error {
    items: [1 + MAX_CLIENTS]Poll_Item;
    items[0].socket = server.listener.socket;
    items[0].wants = .READ;
    for i: 0..MAX_CLIENTS - 1 {
        items[1 + i].socket = server.clients[i].socket;
        items[1 + i].wants = .READ;
    }
    view: []Poll_Item;
    view.data = *items[0];
    view.count = 1 + MAX_CLIENTS;
    ready, error := net_poll(view, timeout_ms);
    if error != .NONE || ready == 0 { return ready, error; }

    if (items[0].ready & .READ) != 0 {
        stream, from, accept_error := tcp_accept(server.listener);
        if accept_error == .NONE {
            // The first free slot; a client with none is turned away.
            placed := false;
            for i: 0..MAX_CLIENTS - 1 {
                if !placed && server.clients[i].socket.stored == 0 {
                    server.clients[i] = stream;
                    items[1 + i].ready = 0;
                    placed = true;
                }
            }
            if !placed { stream_close(*stream); }
        }
    }
    for i: 0..MAX_CLIENTS - 1 {
        if (items[1 + i].ready & .READ) == 0 { continue; }
        buffer: [1024]u8;
        chunk: []u8;
        chunk.data = *buffer[0];
        chunk.count = 1024;
        got, read_error := stream_read(server.clients[i], chunk);
        if read_error == .NONE && got > 0 {
            chunk.count = got;
            if stream_write_all(server.clients[i], chunk) != .NONE {
                stream_close(*server.clients[i]);
            }
        } else {
            // 0 bytes and NONE: the client ended its side. Anything else
            // is an error, and the stream is done too.
            stream_close(*server.clients[i]);
        }
    }
    return ready, .NONE;
}
```

A program runs it with a `main` that steps until something fails:

```rig
main :: () {
    server, error := echo_start(endpoint(IPV4_ANY, 7000));
    if error != .NONE {
        print("cannot listen: {}\n", net_error_string(error));
        return;
    }
    while true {
        ready, step_error := echo_step(*server, -1);
        if step_error != .NONE {
            print("stopped: {}\n", net_error_string(step_error));
            return;
        }
    }
}
```

## Errors

`Net_Error` is the one enum of what can go wrong. Every call that can fail gives one back beside its result, `NONE` when it didn't; the codes of the system (`errno`, `WSAGetLastError`) are mapped onto it in one place per system, so a program never sees a code that means different things on two of them.

- `NONE`
- `WOULD_BLOCK`: a non-blocking call would have to wait; try again when `net_poll` says the socket is ready.
- `TIMED_OUT`: a timeout ran out (Timeouts, below), or the system's own did: a connect the peer never answered, or a stream whose peer stopped answering while a call waited on it (keep-alive or unacknowledged data).
- `REFUSED`: nothing is listening there.
- `RESET`: the peer reset the connection, or, writing, has closed it; also a write after the program shut its own writing down.
- `ABORTED`: `tcp_accept` found a pending connection the system dropped before it could be taken (`ECONNABORTED`, or Windows' `WSAECONNRESET` from `accept`), which they give rarely; the listener goes on. A connection the peer reset while it waited is accepted all the same, and its first read gives `RESET`; but on macOS an IPv6 one comes with no peer, and is `ABORTED`.
- `NOT_CONNECTED`: the socket has no peer: `udp_send` on a socket that isn't connected, and on Linux and macOS some calls after a reset or a failed connect (What it doesn't hide, below).
- `ADDRESS_IN_USE`: another socket has the port, on that address or, for a listener, on another address of the machine's (macOS differs: What it doesn't hide, below).
- `ADDRESS_NOT_AVAILABLE`: not an address of this machine (an IPv4-mapped address, `::ffff:a.b.c.d`, is none of an IPv6 socket's, which is IPv6 only); no destination: the any address (`0.0.0.0`, `::`), which is no host, an IPv4-mapped address, which an IPv6-only socket can't reach, or port 0, which is no port; or, for UDP, an endpoint of the other address family than the socket's.
- `UNREACHABLE`: the host or the network, or, for a lookup, a resolver that can't be reached for now.
- `NOT_FOUND`: name lookup: no such host.
- `MESSAGE_TOO_LONG`: UDP.
- `ACCESS_DENIED`: broadcast not enabled, or, on Linux and macOS, a port below 1024 for a program without the right to it (Windows keeps no ports for the privileged, and macOS lets any program have one on the any address).
- `NO_RESOURCES`: out of sockets, buffers or memory.
- `INVALID`: a bad argument, or a closed or never-opened handle.
- `OTHER`: anything else; `net_last_system_error()` gives the system's own code of the last one.

`net_error_string(error) -> string` is the text of an error, `"connection refused"` for `REFUSED`: a constant string, never freed.

A peer that closes its end in an orderly way is not an error: a read gives 0 bytes and `NONE`.

## Addresses (`address.rig`)

Pure Rig: nothing here calls the system.

- `Address_Family`: `IPV4`, `IPV6`.
- `Address`: `family`, `bytes: [16]u8` (an IPv4 address in the first four, in network order, as on the wire) and `scope_id: u32` (IPv6's: the interface of a link-local address, otherwise 0). A zeroed `Address` is `0.0.0.0`.
- `Endpoint`: an `address` and a `port: u16`, in the host's order. `endpoint(address, port) -> Endpoint` makes one.
- `IPV4_ANY` (`0.0.0.0`), `IPV4_LOOPBACK` (`127.0.0.1`), `IPV6_ANY` (`::`), `IPV6_LOOPBACK` (`::1`).
- `parse_address(text: string) -> Address, bool`: reads `"127.0.0.1"` (four decimal numbers, 0 to 255, none with a leading zero), and IPv6 as RFC 4291 gives it: groups of one to four hexadecimal digits, one `::`, a trailing IPv4 part (`::ffff:1.2.3.4`), and after a `%` a scope id. The scope id is numeric only (`fe80::1%3`): an interface's name (`fe80::1%eth0`) is refused, as is anything else that isn't an address. False, and a zeroed address, then.
- `address_to_string(address, allocator := context.allocator) -> string`: as RFC 5952 writes it: IPv6 in lowercase with no leading zeros, the longest run of two or more zero groups as `::`, an IPv4-mapped address with its IPv4 part dotted, and a scope id other than 0 after a `%`.
- `endpoint_to_string(endpoint, allocator := context.allocator) -> string`: `"127.0.0.1:80"`, and `"[::1]:80"` for IPv6.

When the allocator has no memory to give, `address_to_string` and `endpoint_to_string` give the zeroed string, count 0 and data null, as Basic's string procedures do, and the program goes on; an address's text is never empty otherwise.

## Name lookup (`resolve.rig`)

- `resolve(host: string, port: u16, allocator := context.allocator) -> []Endpoint, Net_Error`: the endpoints a host's name has, each with `port`, through the system's own resolver (`getaddrinfo`; `GetAddrInfoW` on Windows), so it reads what the machine reads: its hosts file, its DNS. Both families, in the order the system gives them, each once. A numeric address resolves to itself with no lookup. The view is one allocation from `allocator`, which the caller frees: `free(view.data, allocator)`. An error gives an empty view.

It blocks until the system answers, and can't be polled: the system gives no portable way to. What it answers is the same on every system:

- ASCII names only. An empty name, one longer than 255 bytes, one with a zero byte, one with a `:` that isn't an address, and any with a byte of 0x80 or more are `INVALID`. A program that wants an internationalised name passes its Punycode form (`"xn--mnchen-3ya.de"`).
- Dotted decimal, exactly, is the only numeric form. What C's `inet_aton` also reads (hexadecimal, octal, fewer than four parts: `127.1`, `0x7f000001`), and any of these forms with a dot at the end (`1.2.3.4.`, which glibc reads as `1.2.3.4`), is `NOT_FOUND`, with no lookup, since the systems don't agree on which of those they read.
- `"invalid"`, and any name ending in `".invalid"`, in any case and with or without a dot at the end, is `NOT_FOUND` with no lookup: RFC 6761 (6.4) keeps that domain from ever existing and asks that it be answered so locally, so no query for it leaves the machine.
- A name the system doesn't know is `NOT_FOUND`. A resolver that can't be reached for now (`EAI_AGAIN`, `WSATRY_AGAIN`) is `UNREACHABLE`, where the system says so: macOS's may say of a name it couldn't ask about, with no network, that it isn't known, so `NOT_FOUND` there isn't always for good.

## Sockets (`socket.rig`)

- `Socket`: the handle every typed handle holds. It stores the system's handle plus one, so 0 is no socket on every system. Rig has no field defaults, so a handle that is declared and never opened is all zero bytes; on Linux and macOS 0 is standard input's descriptor, and closing a handle that never was open must not close it. A call on a zeroed or closed handle gives `INVALID`.
- `SYSTEM_SOCKET`: the system's own handle type, `u64` (`SOCKET`) on Windows and `s32` (the descriptor) on Linux and macOS. `socket_system_handle(socket) -> SYSTEM_SOCKET` and `socket_from_system(handle) -> Socket` go between the two, for whatever Network doesn't cover; the `Socket` made from a system handle owns it, and closing it closes the handle. The field is never the system's value: use these. Timeouts are kept by handle (Timeouts, below), so a handle of a Network socket that was closed some other way, and that the system then gives again, may come to `socket_from_system` with that socket's timeouts: close Network's sockets through Network, or set both timeouts (`-1` for none) on the `Socket` it gives. On macOS a socket made elsewhere raises `SIGPIPE`, which ends the program, on a write to a closed connection, unless its maker set `SO_NOSIGPIPE`: Network sets it on those it makes.
- `local_endpoint(socket) -> Endpoint, Net_Error`: where the socket is, the port the system chose for port 0 included.
- `set_non_blocking(socket, on: bool) -> Net_Error`, `set_read_timeout(socket, ms: int) -> Net_Error`, `set_write_timeout(socket, ms: int) -> Net_Error` (below).
- `set_receive_buffer(socket, bytes: int) -> Net_Error`, `set_send_buffer(socket, bytes: int) -> Net_Error`: how much the system holds; it may round it, and Linux doubles it.
- `net_last_system_error() -> s32`: the system's own code (`errno`, or `WSAGetLastError`'s) of the last failure that was given as `OTHER`, on whichever thread it came; 0 before there was one.

## TCP (`tcp.rig`)

- `Tcp_Listener`, `Tcp_Stream`: a `socket: Socket` each. `Shutdown`: `READ`, `WRITE`, `BOTH`.
- `tcp_listen(endpoint, backlog := 128) -> Tcp_Listener, Net_Error`: listens. The port may be taken again at once after a server that held it ended (`SO_REUSEADDR`; on Windows its safe equivalent, `SO_EXCLUSIVEADDRUSE`, since Windows' `SO_REUSEADDR` means something else). `ADDRESS_IN_USE` when a listener has the port, `ADDRESS_NOT_AVAILABLE` for an address that isn't this machine's, `ACCESS_DENIED` for a port the program may not take (on Linux and macOS). A port a listener holds on another address of the machine, the any address and the loopback say, is `ADDRESS_IN_USE` on Windows and Linux (What it doesn't hide, below, for macOS). Listening on the IPv6 any address listens on IPv6 only, on every system (`IPV6_V6ONLY` is set; the systems' defaults differ): a server for both listens twice.
- `tcp_accept(listener) -> Tcp_Stream, Endpoint, Net_Error`: waits for a connection and takes it: the stream, and the peer's endpoint. The stream is always blocking and has no timeouts, whatever the listener's mode (Windows' and macOS's accepted sockets inherit the listener's; Linux's don't). A connection the peer reset while it waited is taken, and its first read is `RESET` (`ABORTED` on macOS over IPv6); `ABORTED` is also for one the system dropped itself, rarely (Errors, above). After either the listener goes on.
- `tcp_connect(endpoint, timeout_ms := -1) -> Tcp_Stream, Net_Error`: connects, and gives a blocking stream. `-1` waits as long as the system does. `REFUSED` when nothing listens there, `UNREACHABLE`, `TIMED_OUT` when the time ran out (the half-made socket is closed). A timeout below -1 is `INVALID`; one over 2^31-1 (`MAX_TIMEOUT_MS`) is that long. The any address (`0.0.0.0`, `::`), an IPv4-mapped address and port 0 are no destination: `ADDRESS_NOT_AVAILABLE`, with no call to the system, on every system (Linux would connect the any address to this machine, and says `UNREACHABLE` and `REFUSED` for the other two). Windows takes about 2 s to say `REFUSED` (What it doesn't hide, below).
- `tcp_connect_start(endpoint) -> Tcp_Stream, Net_Error` and `tcp_connect_finish(stream) -> Net_Error`: connecting without waiting, for a program that polls. The start gives a non-blocking stream, and `NONE` when it is connected already or `WOULD_BLOCK` when the connect is in progress. When `net_poll` says the stream is `WRITE`, the connect is over, either way, and `tcp_connect_finish` says how: `NONE`, or why it failed (`REFUSED`, `UNREACHABLE`, `TIMED_OUT`), or `WOULD_BLOCK` if it is still in progress. `set_non_blocking(stream.socket, false)` makes the stream blocking. Call `tcp_connect_finish` once per connect: after a failure, Linux and macOS give the socket's error to the first call only, so a second gives `NOT_CONNECTED` there, where Windows gives the failure again. A stream whose connect failed is for closing: what any other call gives on it differs by system.
- `stream_read(stream, buffer: []u8) -> int, Net_Error`: waits for at least a byte and reads up to the buffer's size: how many. 0 and `NONE`: the peer ended its side. An empty buffer is `INVALID`, as 0 would read as the end.
- `stream_write(stream, data: []u8) -> int, Net_Error`: waits until the system takes some: how many bytes it took, which may be fewer than all. Writing to a connection the peer has closed is `RESET` on every system, and never kills the program (Linux's and macOS's `SIGPIPE` is turned off).
- `stream_write_all(stream, data: []u8) -> Net_Error`: writes it all, in as many calls as it takes. On a non-blocking stream it stops with `WOULD_BLOCK` when the system takes no more, having written a part it doesn't say: write such a stream with `stream_write`, which says how much went.
- `stream_shutdown(stream, how: Shutdown) -> Net_Error`: ends the reading, the writing or both. Ending the writing tells the peer, who reads 0 and `NONE` after what was written, while this side can go on reading; a write after it is `RESET`, on every system. After ending the reading, a read that waits gives 0 and `NONE` on each; the rest of `Shutdown.READ` is the system's (What it doesn't hide, below).
- `stream_close(stream: *Tcp_Stream)`, `tcp_listener_close(listener: *Tcp_Listener)`: close the system's handle and zero the handle, so closing twice, or a handle never opened, does nothing. They are two names because Rig has no overloading.
- `peer_endpoint(stream) -> Endpoint, Net_Error`: what the stream is connected to. After the peer reset the connection the systems differ (What it doesn't hide, below).
- `set_no_delay(stream, on: bool) -> Net_Error`, `set_keep_alive(stream, on: bool) -> Net_Error`.

## UDP (`udp.rig`)

- `Udp_Socket`: a `socket: Socket`. `MAX_DATAGRAM`: 65535, the most a datagram holds.
- `udp_bind(endpoint) -> Udp_Socket, Net_Error`: binds, to receive at and send from (port 0 for any free port). `udp_open(family) -> Udp_Socket, Net_Error`: a socket that isn't bound, for sending; the system binds it to a free port on the first send.
- `udp_send_to(udp, data: []u8, to: Endpoint) -> int, Net_Error`: sends one datagram: all of it, or none and an error. The any address (`0.0.0.0`, `::`), an IPv4-mapped address and port 0 as `to` are `ADDRESS_NOT_AVAILABLE`, as they are for `udp_connect`, with no call to the system (Linux would send to this machine, say `UNREACHABLE`, and fail a send to port 0 as `INVALID`; Windows sends to port 0). `udp_receive_from(udp, buffer: []u8) -> int, Endpoint, Net_Error`: waits for a datagram and gives how many bytes of it fit in the buffer, and the sender's endpoint. A datagram longer than the buffer is cut, and the read says `MESSAGE_TOO_LONG` with the bytes it kept, on every system; the rest is lost. A datagram of no bytes is valid, to send and to receive.
- `udp_connect(udp, endpoint) -> Net_Error`, `udp_send(udp, data) -> int, Net_Error`, `udp_receive(udp, buffer) -> int, Net_Error`: a socket connected to one endpoint sends to it and takes datagrams from it alone (the system drops the others). `udp_send` on a socket that isn't connected is `NOT_CONNECTED`.
- `udp_close(udp: *Udp_Socket)`, `set_broadcast(udp, on: bool) -> Net_Error`: sending to the broadcast address (`255.255.255.255`) without it is `ACCESS_DENIED`.

A datagram over 65535 bytes is `MESSAGE_TOO_LONG` with no call to the system, whatever the count's size. An endpoint of the other address family than the socket's (an IPv6 socket and an IPv4 endpoint, or the reverse) is `ADDRESS_NOT_AVAILABLE`, from `udp_send_to` and `udp_connect`.

Where a closed port is reported differs by system, and Network makes it one behaviour. Windows' habit of failing a receive for an earlier send's unreachable port is turned off (`SIO_UDP_CONNRESET`) for an unconnected socket, so an unconnected socket never reports a reset from a closed port. A connected socket does: `udp_receive` gives `REFUSED` on every system; on Linux and macOS `udp_send` may give it first, which Windows' doesn't.

## Waiting on many sockets (`poll.rig`)

- `Poll_Events`: flags `READ`, `WRITE`, `ERROR`, `HANG_UP`.
- `Poll_Item`: a `socket: Socket`, what is wanted of it, `wants: Poll_Events` (`READ`, `WRITE`), and what `net_poll` found, `ready: Poll_Events`.
- `MAX_TIMEOUT_MS`: 2147483647 (2^31-1, about 24.8 days), the longest wait: a longer timeout, for `net_poll`, `tcp_connect` or a socket, is cut to it.
- `net_poll(items: []Poll_Item, timeout_ms: int) -> int, Net_Error`: waits until a socket of `items` is ready or the time runs out (`-1`: no limit, 0: doesn't wait), and sets each item's `ready`. Gives how many items are ready, 0 when the time ran out, never before. A timeout below -1 is `INVALID`, one over `MAX_TIMEOUT_MS` is that long. An item whose socket is zeroed is skipped and its `ready` cleared, so a table of clients can keep closed ones' slots; with no item to wait on, it sleeps the timeout, and `INVALID` with no limit as well, as it would never return. A wait that a signal interrupts goes on for the time left.

What is ready: a listener is `READ` when a connection waits to be accepted; a stream when it has data or its peer's end came; a UDP socket when a datagram came. A socket is `WRITE` when a write would take some of its data, and a connect in progress when it is over, either way.

- `HANG_UP` means the peer will send nothing more: it shut down its writing side, or closed, gracefully or not. It always comes with `READ`, wanted or not, and the read says which: 0 bytes and `NONE` for a graceful end, an error such as `RESET` otherwise. The program's own writing side is unaffected: a stream with `HANG_UP` can still be written to until the peer resets it. It is level-triggered: once the peer has shut down its sending side, every poll that includes the socket reports `READ` and `HANG_UP` at once, also when only `WRITE` is wanted, so a program waiting to write on a half-closed stream should expect to wake repeatedly.
- A socket's error is not a flag of its own. It shows as `READ` when it is wanted, `WRITE` when that is (and `HANG_UP`, with `READ`, for a stream whose peer is gone), and the next call gives it. A UDP socket's (a connected one's unreachable port) is `READ`, and `udp_receive` gives `REFUSED`. A non-blocking connect that failed polls `READ`, `WRITE` and `HANG_UP` together, on every system, and `tcp_connect_finish` says why. An item that wants neither `READ` nor `WRITE` isn't told of an error, and the wait goes on, on every system.
- `ERROR` means only a handle the system doesn't know: the socket was closed some other way than through Network. It comes at once, wanted or not.

`net_poll` allocates nothing for up to `POLL_ON_STACK` (64) items; for more it takes room for the system's copy of them from the context's allocator and gives it back before it returns (`NO_RESOURCES` when it can't). macOS waits on no more items in one call than the program may have descriptors open (often 256, unless it raised the limit), nor on more than 10240: past either, `INVALID`. Items that hold one socket count one each.

## Timeouts

A socket is one of three: blocking, blocking with a limit, or non-blocking.

- `set_read_timeout(socket, ms)` limits how long `stream_read`, `tcp_accept`, `udp_receive` and `udp_receive_from` wait; `set_write_timeout(socket, ms)` how long `stream_write`, `stream_write_all`, `udp_send` and `udp_send_to` wait for the system to take more. `-1` is no limit (the default), 0 doesn't wait. A value over 2^31-1 (about 24.8 days) is that long; one below -1 is `INVALID`.
- A read or write that runs out of time gives `TIMED_OUT`, never `WOULD_BLOCK`, and the stream stays usable: it is as it was.
- `stream_write_all` applies the timeout per wait, not across the whole call: a peer that reads slowly but goes on reading is waited for. When a wait runs out it stops with `TIMED_OUT`, having written a part.
- Network keeps the timeouts itself, never the system's `SO_RCVTIMEO` and `SO_SNDTIMEO`, which on Windows leave a socket in a state Winsock doesn't define once they fire. They are in a table of 1024 sockets (`MAX_TIMED_SOCKETS`), so keeping them allocates nothing: a 1025th socket with a timeout gets `NO_RESOURCES`. An entry goes when both timeouts are -1, when the socket is made non-blocking, and when it is closed through Network. A program with that many sockets to serve waits on them with `net_poll`.
- Turning non-blocking on drops a socket's timeouts, and setting a timeout of 0 or more makes it blocking again.

## Threads

Threads (the Threads module's) may call Network at the same time, each on sockets of its own: the one thing the sockets share, the table of timeouts, has a lock, held only while the table is read or changed and never while a call waits. A socket is for one thread at a time. In particular, don't close one another thread is using: the system may give its handle to the next socket opened, and the other thread would go on with that. `net_last_system_error` is one value for the whole program.

## What it hides between the systems

- **`SIGPIPE`.** Linux and macOS kill a program that writes to a connection the peer closed. Network sends with `MSG_NOSIGNAL` on Linux, and sets `SO_NOSIGPIPE` on each socket it makes on macOS, so the write is `RESET` on every system.
- **Dual-stack.** The systems' defaults for an IPv6 socket differ. Network sets `IPV6_V6ONLY`: an IPv6 listener takes IPv6 connections only, on each.
- **`HANG_UP`.** Linux says `POLLIN` for a peer's half-close and `POLLHUP` only when both directions are down; Windows' `WSAPoll` says `POLLHUP` for a graceful close. Network asks Linux for `POLLRDHUP` too and maps both onto `HANG_UP` (Waiting on many sockets, above). Where `WSAPoll` differs further (a failed non-blocking connect it doesn't report on older Windows, a call with no socket the system knows), the Windows layer puts it right, and the `select` that finds a failed connect there isn't misled by out-of-band data on a connected stream. Linux's `poll` reports an error even to an item that wants nothing, which Windows' doesn't: Network leaves that socket out of the rest of the wait, so it waits on the others as Windows does, with no extra wakeups.
- **macOS's `poll`.** It says `POLLHUP` for a peer's half-close, as Windows does, but also when this side shut its own writing down, and then not whether there is room to write: Network asks again for each direction by itself. It answers only one of several items that hold one socket: Network asks once for what they all want, and tells each. And a wait on a stream with unread data sleeps through the peer's end, unless `READ` is wanted: Network looks again every 100 ms while an item in the call doesn't want `READ`.
- **A wait's end on macOS's sends.** macOS waits in a send that was told not to. For a socket with a write timeout Network makes each send non-blocking by the socket's mode, and puts the mode back after it.
- **Long datagrams.** macOS sends none over 9216 bytes until the socket's send buffer is made larger. Network makes it large enough for any datagram; `set_send_buffer` can make it smaller again.
- **`SIO_UDP_CONNRESET`.** Windows' UDP reports a connection reset after an ICMP port-unreachable, even for a socket that isn't connected; the others' don't. Network turns it off, and on again for a connected socket (UDP, above).
- **Winsock's start-up.** The first call that needs Winsock starts it (`WSAStartup` 2.2), once, with a module-scope flag, and never cleans up; the process's end does. When it fails the call gives `NO_RESOURCES`. Threads whose first calls come at once may each start it, which Winsock allows.
- **Accepted sockets and timeouts**, as above: accepted streams are blocking on each, and a timeout is Network's own on each.
- **Errors Windows names its own way.** A write after the program shut its writing down (`WSAESHUTDOWN`) is `RESET`, as Linux's `EPIPE` is, and a read after it shut its reading down is 0 and `NONE`, as on Linux. A connection Windows aborted (`WSAECONNABORTED`) is `RESET` for a read as for a write. An accept the system failed for a pending connection it dropped is `ABORTED` on each (Windows says `WSAECONNRESET`). A port held on another address is `ADDRESS_IN_USE` (Windows says `WSAEACCES` under `SO_EXCLUSIVEADDRUSE`).
- **No destination.** Linux connects and sends to `0.0.0.0` or `::` as to this machine; Windows refuses. For an IPv4-mapped address on an IPv6-only socket Linux says `UNREACHABLE` (and `INVALID` to bind one), Windows `ADDRESS_NOT_AVAILABLE`. For port 0 a TCP connect is `REFUSED` on Linux and `ADDRESS_NOT_AVAILABLE` on Windows; a UDP connect to it succeeds on both, and a UDP send to it is `INVALID` on Linux and sent on Windows. macOS connects to `0.0.0.0` as Linux does, and refuses port 0 as Windows' TCP does. Network gives `ADDRESS_NOT_AVAILABLE` for each, on every system, before any system call (to bind an IPv4-mapped address too).
- **Numbers with a dot at the end.** glibc reads `1.2.3.4.` as an address; Windows looks it up as a name. `resolve` says `NOT_FOUND` for it on each, as for C's other old forms.
- **A keep-alive failure's code.** Windows' documentation gives `WSAENETRESET` for a stream keep-alive found broken; it is `TIMED_OUT`, as Linux's `ETIMEDOUT` for it is (and, for UDP, an ICMP time-exceeded, `UNREACHABLE`, as Linux's `EHOSTUNREACH` is).
- **`.invalid` names.** `resolve` answers them itself, `NOT_FOUND`, so no system's resolver sends a query for one.
- **`getpeername` after the end.** For a stream whose connection is over macOS says `EINVAL` where Linux says `ENOTCONN`: `peer_endpoint` gives `NOT_CONNECTED` for both. It refuses to set an option on such a stream too, where the others take it: that is `NONE` on each.

## What it doesn't hide

Some of what the systems do is left to them, as hiding it would cost a system call on every read, or turn a graceful end into an error, or need a guess about a timing the program can't see. Each is a case a program rarely meets.

- **A refused connect on Windows takes about 2 s.** Windows tries a refused connect again before it gives up, so `tcp_connect` to a port nothing listens on gives `REFUSED` after about 2 s there, at once on the others. A connect timeout under about 2 s can't tell refused from timed out on Windows: it gives `TIMED_OUT`.
- **A full backlog.** Windows refuses a connect to a listener whose queue is full (`REFUSED`); Linux and macOS drop it, and the connect waits, until its timeout (`TIMED_OUT`).
- **A keep-alive failure found while no call waited.** A call that waits when keep-alive finds the peer gone gives `TIMED_OUT`. Found between calls, Windows gives `RESET` to every call after; Linux gives `TIMED_OUT` to the next call, then 0 and `NONE` to a read and `RESET` to a write. Making them one would mean keeping each socket's history, for a stream that is only for closing either way.
- **A read after writing to a closed peer.** When the peer has closed and this side writes anyway, the peer's system answers with a reset. A read after that gives `RESET` on Windows and macOS, which drop the peer's end for the reset, and 0 and `NONE` on Linux, which gives the end first. Likewise a second read after a reset: `RESET` again on Windows, 0 and `NONE` on the others.
- **`Shutdown.READ`.** A read that waits gives 0 and `NONE` on each, but on Windows `net_poll` doesn't see the shutdown (no `READ` or `HANG_UP`, where the others give both), and a read with a timeout waits it out (`TIMED_OUT`, where the others give 0 and `NONE`). Data the peer sends afterwards resets the connection on Windows and macOS; Linux keeps the connection and takes the data.
- **After a peer's reset**, `peer_endpoint` still gives the peer and `stream_shutdown` gives `NONE` on Windows; both give `NOT_CONNECTED` on the others.
- **After a failed connect**, `tcp_connect_finish` gives the failure again on Windows and `NOT_CONNECTED` on the others, and other calls on the stream differ too: close it.
- **A UDP port on two addresses.** `udp_bind` of a port another UDP socket holds on another address of the machine (the any address and the loopback, say) succeeds on Windows and is `ADDRESS_IN_USE` on the others.
- **A listener's port on two addresses.** `tcp_listen` on a port another listener holds on another address of the machine is `ADDRESS_IN_USE` on Windows and Linux. macOS gives it, and a connection goes to the listener whose address is the more exact one; the same address twice is `ADDRESS_IN_USE` there too. It comes with `SO_REUSEADDR`, without which a server couldn't be started again at once.
- **A connected UDP socket's closed port** is `REFUSED` from `udp_receive` on every system, but on Linux and macOS `udp_send` may give it first (UDP, above).
- **Buffer sizes.** Linux doubles what `set_receive_buffer` and `set_send_buffer` ask for, and any system may round it.

## What allocates

Only `resolve`, `address_to_string` and `endpoint_to_string` hand back memory, from the allocator they are given, the context's unless another is; the caller frees it. `net_poll` takes memory from the context's allocator for more than 64 items, and frees it before it returns. A name for the system is copied on the stack. Nothing else allocates.

## For programs that run

Network is for programs at run time, not for a `#run` or a build program. On Linux the compiler carries a statically linked C library, whose `getaddrinfo` often can't look names up, and rig's own builds are offline (spec 10.9). Windows may happen to work; it isn't promised or tested.

Everything above is public. The system's functions and constants (`system_windows.rig`, `system_posix.rig`) and the helpers of each part (the sockaddr's layout, the timeouts' table, the waiting that timeouts and `tcp_connect` are built on) are `#scope_module`, the module's own. Its tests, `tests/network`, run with `rig test tests/network/NAME.rig`.
