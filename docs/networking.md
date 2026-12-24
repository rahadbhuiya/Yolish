# Networking & HTTP

## 44. Networking: y.net.*

TCP client sockets. Two independent implementations exist, with **different
capabilities** — read this section carefully before relying on either.

### Interpreter + VM (`ys file.y`, `ys vm file.y`)

Full-featured: hostnames, arbitrary-length receive buffers, string return
values.

```yolish
y.net.connect(host, port)  -- opens a TCP connection, returns a socket
                            -- handle (int), or -1 on failure/timeout
                            -- (10s default connect timeout)
y.net.send(sock, data)     -- sends a string, returns bytes sent or -1
y.net.recv(sock, maxlen)   -- reads up to maxlen bytes, returns a string
                            -- ("" on EOF/closed connection or error)
y.net.close(sock)          -- closes the socket
y.net.listen(port)         -- binds + listens on 0.0.0.0:port (backlog
                            -- 128), returns a listening socket, or -1
y.net.accept(server_sock)  -- blocks until a client connects, returns a
                            -- new connected socket for that client, or -1
y.net.set_timeout(sock, ms) -- sets a receive timeout: makes accept()
                            -- (on a listening socket) or recv() (on a
                            -- connected socket) give up and return -1
                            -- after ms milliseconds instead of blocking
                            -- forever. ms<=0 clears it (blocks again,
                            -- the default). Returns bool (success).
y.net.last_error()         -- string describing the most recent y.net.*
                            -- failure, for debugging
```

```yolish
let sock = y.net.connect("example.com", 80)
if sock == -1 {
    y.println("connect failed: " + y.net.last_error())
} else {
    y.net.send(sock, "GET / HTTP/1.0\r\nHost: example.com\r\n\r\n")
    let resp = y.net.recv(sock, 4096)
    y.println(resp)
    y.net.close(sock)
}
```

A minimal echo server:

```yolish
let srv = y.net.listen(9000)
while true {
    let client = y.net.accept(srv)
    let msg = y.net.recv(client, 1024)
    y.net.send(client, msg)
    y.net.close(client)
}
```

`host` accepts both hostnames (resolved via `getaddrinfo`, IPv4 and IPv6
both tried) and literal IP addresses.

> The Makefile's `windows`/cross-compile target and native Windows
> builds both link against `ws2_32` automatically as of v2.17. Building
> by hand outside the Makefile (e.g. a custom MSVC project) still needs
> it added explicitly (`gcc ... -lws2_32`, or `ws2_32.lib` in MSVC).

### Notes

- `y.net.connect` uses a non-blocking connect + a 10-second timeout
  internally, rather than a bare blocking `connect()` — against an
  unreachable or silently-filtered address, a bare blocking connect can
  hang for the OS's own (often much longer) TCP timeout instead of
  failing promptly.
- By default `y.net.accept` blocks until a client connects and
  `y.net.recv` blocks until data arrives — the normal shape of a
  server accept loop / a blocking read. Use `y.net.set_timeout(sock,
  ms)` if you need either to give up after a while instead (tested:
  both an idle listener and a connected-but-silent peer correctly
  time out and report `y.net.last_error()` as "accept timed out" /
  "recv timed out", distinguishable from other failures).
- `y.net.send` loops internally until all of `data` is sent (or an
  error occurs) — a single underlying `send()` syscall can write fewer
  bytes than requested for large payloads (a "short write"), so this
  matters for anything much bigger than a few KB. Tested with a 5MB
  payload sent whole in one `y.net.send` call.

### Handling more than one client at once: process.fork()

The echo server example above handles exactly one client, start to
finish, before accepting the next — fine for testing, not for a real
server. Fork a child process per connection instead:

```yolish
let srv = y.net.listen(9000)
while true {
    let client = y.net.accept(srv)
    let pid = process.fork()
    if pid == 0 {
        -- child: handle this one client, then exit
        let msg = y.net.recv(client, 1024)
        y.net.send(client, msg)
        y.net.close(client)
        y.exit(0)
    } else {
        -- parent: drop its copy of the fd (the child has its own) and
        -- go straight back to accepting the next connection
        y.net.close(client)
    }
}
```

```yolish
process.fork()      -- returns 0 in the child, the child's pid in the
                     -- parent, or -1 on failure. POSIX only — always
                     -- returns -1 on Windows (fork() doesn't exist
                     -- there; there's no substitute wired up yet).
process.wait(pid)    -- blocks until the given child exits, returns its
                     -- exit code, or -1 on failure
```

`process.fork()` sets `SIGCHLD` to `SIG_IGN` the first time it's
called, so the OS auto-reaps finished children without your script
needing to call `process.wait()` on each one — the right default for a
fire-and-forget fork-per-connection loop like the example above. If you
do need to track a *specific* child (e.g. a worker you're coordinating
with rather than a fire-and-forget connection handler), `process.wait
(pid)` still works — `SIG_IGN` only skips automatic cleanup for
children nobody ever waits on.

Verified with two real clients connecting at the same moment: the
server forked two children, each received the right message with no
cross-talk between connections.

Not implemented for **native compilation** — `process.fork` is an
interpreter/VM builtin only right now, same tier as the rest of
`process.*`.

### UDP: y.net.udp_*

Connectionless datagram sockets — no handshake, no ordering or
delivery guarantees, each send/receive is one whole packet.

```yolish
y.net.udp_socket()                    -- an unbound socket (OS assigns
                                       -- a local port on first send) —
                                       -- for a "client" that sends and
                                       -- waits for replies
y.net.udp_bind(port)                  -- a socket bound to 0.0.0.0:port
                                       -- — for a "server" that needs a
                                       -- known port to receive on
y.net.udp_send(sock, host, port, data) -- sends one datagram, returns
                                       -- bytes sent or -1
y.net.udp_recv(sock, maxlen)          -- blocks for one datagram (unless
                                       -- y.net.set_timeout was called),
                                       -- returns a map {data, host,
                                       -- port} describing it and who
                                       -- sent it, or nil on failure
y.net.udp_close(sock)
```

`udp_recv` returning the sender's address isn't just a nice-to-have —
unlike TCP, where the peer is already known from `connect()`/
`accept()`, a UDP socket can receive from anyone, so knowing who sent
a datagram is usually essential (e.g. to reply to it).

```yolish
-- server
let srv = y.net.udp_bind(9000)
let msg = y.net.udp_recv(srv, 1024)
y.println(y.map.get(msg, "data"))
y.net.udp_send(srv, y.map.get(msg, "host"), y.map.get(msg, "port"),
                "echo: " + y.map.get(msg, "data"))
y.net.udp_close(srv)

-- client
let sock = y.net.udp_socket()
y.net.udp_send(sock, "127.0.0.1", 9000, "hello")
let resp = y.net.udp_recv(sock, 1024)
y.println(y.map.get(resp, "data"))
y.net.udp_close(sock)
```

Tested with a real two-process client/server exchange (client sends,
server receives + replies to the captured sender address, client
receives the reply) on both the interpreter and the VM, and with
`y.net.set_timeout` on a UDP socket (works identically to the TCP
case — same underlying `SO_RCVTIMEO` mechanism, verified it actually
times out rather than blocking).

`y.net.udp_close` is literally `y.net.close` under the hood — closing
a UDP socket is identical to closing a TCP one at the OS level.

Implemented for native compilation too — see `y.net.udp_socket`/
`udp_bind`/`udp_send`/`udp_recv_print`/`udp_recv_reply_print`/
`udp_close` in the "Native compilation" section further down.

### TLS / HTTPS: y.net.tls_*

Real TLS via OpenSSL — **not** a custom crypto implementation. This
wraps OpenSSL's `SSL_*` API (an audited, industry-standard library)
rather than hand-rolling a handshake/cipher suite/certificate parser,
which would be a project on its own and not something to trust without
serious dedicated security review.

**Opt-in at build time** — the default `ys`/`ys.exe` does **not**
include TLS support, so `y.net.tls_*` returns a clear "not compiled
in" error unless built with `make tls` (see BUILD.md). This is
specifically so the project's existing build pipeline (including
Windows CI, where an OpenSSL setup isn't guaranteed) keeps working
unchanged; TLS becomes available wherever the extra dependency is
added — trivial on Linux/macOS, not currently supported on Windows.

```yolish
y.net.tls_connect(host, port)  -- TLS handshake over a new TCP
                                -- connection, returns a handle, or -1
                                -- on failure (bad cert, handshake
                                -- error, or plain connect failure)
y.net.tls_send(handle, data)   -- sends a string, returns bytes sent
                                -- or -1 (loops internally on short
                                -- writes, same as y.net.send)
y.net.tls_recv(handle, maxlen) -- reads up to maxlen bytes, returns a
                                -- string ("" on EOF/error)
y.net.tls_close(handle)        -- closes the connection
```

```yolish
let sock = y.net.tls_connect("example.com", 443)
if sock == -1 {
    y.println("TLS connect failed: " + y.net.last_error())
} else {
    y.net.tls_send(sock, "GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n")
    y.println(y.net.tls_recv(sock, 4096))
    y.net.tls_close(sock)
}
```

**Certificate verification is enabled and enforced** — this was
specifically tested, not just assumed from reading OpenSSL's docs: a
connection to a server presenting a self-signed/untrusted certificate
(verified against a local test server) is correctly rejected with a
"TLS handshake failed" error, while a connection to a server with a
valid certificate (verified against a real public HTTPS endpoint)
succeeds and returns real response data. SNI is sent
(`SSL_set_tlsext_host_name`), required by most modern virtual-hosted
HTTPS servers, and hostname verification is checked against the
certificate (`SSL_set1_host`), not just chain-of-trust validity.

### Notes

- `y.net.tls_connect` reuses `y.net.connect` for the underlying TCP
  connection, so the same 10-second connect timeout applies.
- TLS handles are a **separate id space** from plain `y.net.*` socket
  handles — a TLS handle must only be used with `y.net.tls_*`
  functions, never with plain `y.net.send`/`recv`/`close`, and vice
  versa. Mixing them is a programming error this layer doesn't try to
  detect for you.
- `y.net.listen`/`y.net.accept` have no TLS equivalent yet — this
  batch covers the client side only.
- Not implemented for Windows even in the interpreter/VM build (the
  OpenSSL dependency isn't wired up for MinGW builds yet). Native
  compilation has its own, separate, narrower TLS API — see "Native
  TLS public API" further down in this section — which is Linux-only
  too.

### Native compilation, Linux only (`ys -c file.y --target linux`)

Raw syscalls (`socket`/`connect`/`bind`/`listen`/`accept`/`read`/`write`/
`close`), no libc linking — this backend produces a fully static ELF
binary with no dynamic linker at all, which is why the API shape here
is narrower:

```yolish
y.net.connect(host_or_ip, port)  -- MUST be a string literal (see below).
                                  -- Accepts an IPv4 literal
                                  -- ("93.184.216.34"), an IPv6 literal
                                  -- ("::1", "2001:db8::1"), or a
                                  -- hostname ("example.com") — the
                                  -- latter is resolved via a hand-
                                  -- written DNS client at connect time,
                                  -- trying an A (IPv4) lookup first and
                                  -- falling back to AAAA (IPv6) if that
                                  -- comes back empty (see "Hostname
                                  -- resolution" below).
                                  -- Returns a socket fd, or -1.
y.net.send(sock, data)          -- data MUST be a string literal.
                                 -- Returns bytes sent, or -1.
y.net.recv_print(sock, maxlen)  -- reads up to maxlen bytes (capped at an
                                 -- internal 4096-byte buffer) and prints
                                 -- them straight to stdout. NOT the same
                                 -- as y.net.recv — see below.
y.net.listen(port)              -- binds 0.0.0.0:port (backlog 128),
                                 -- returns a listening socket, or -1
y.net.accept(server_sock)       -- blocks for a client, returns its
                                 -- socket, or -1
y.net.close(sock)

y.net.udp_socket()              -- an unbound UDP socket (OS assigns a
                                 -- local port on first send) for a
                                 -- client, or -1
y.net.udp_bind(port)            -- a UDP socket bound to 0.0.0.0:port
                                 -- for a server, or -1
y.net.udp_send(sock, host, port, data)
                                 -- host and data MUST be string
                                 -- literals. host may be an IPv4
                                 -- dotted-decimal literal or a hostname
                                 -- literal (resolved via DNS at
                                 -- runtime, same as y.net.connect's
                                 -- hostname branch). Returns bytes
                                 -- sent, or -1.
y.net.udp_recv_print(sock, maxlen)
                                 -- reads one datagram and prints its
                                 -- payload to stdout. The sender's
                                 -- address is discarded — see
                                 -- udp_recv_reply_print below if you
                                 -- need to react to it.
y.net.udp_recv_reply_print(sock, maxlen, reply_data)
                                 -- reads one datagram, prints its
                                 -- payload, then sends reply_data back
                                 -- to whichever address it arrived
                                 -- from. reply_data MUST be a string
                                 -- literal. This is the native
                                 -- workaround for udp_recv normally
                                 -- returning the sender's address as
                                 -- part of a y.map (see "Native UDP"
                                 -- below) — replying to the sender is
                                 -- by far the most common reason a
                                 -- program needs that address at all.
y.net.udp_close(sock)           -- same as y.net.close; provided under
                                 -- both names for symmetry with the
                                 -- udp_* family.

y.net.dynlink_test()            -- proof-of-concept call into real
                                 -- libc.so.6 functions (puts, exit)
                                 -- through a genuinely dynamically-
                                 -- linked ELF, rather than the fully
                                 -- static output every other native
                                 -- program produces. Not a general
                                 -- FFI — see "Native dynamic linking"
                                 -- below.
```

```yolish
let sock = y.net.connect("example.com", 80)
if sock < 0 {
    y.println("connect failed")
} else {
    y.net.send(sock, "GET / HTTP/1.0\r\nHost: example.com\r\n\r\n")
    y.net.recv_print(sock, 500)
    y.net.close(sock)
}
```

A minimal native server:

```yolish
let srv = y.net.listen(9000)
let client = y.net.accept(srv)
y.net.recv_print(client, 1024)
y.net.send(client, "hello from native Yolish")
y.net.close(client)
y.net.close(srv)
```

Native and interpreter/VM sockets are wire-compatible — a native-compiled
server can accept a connection from an interpreted client and vice versa,
they're both just standard TCP underneath.

`y.net.listen` sets `SO_REUSEADDR` here too, matching the interpreter/VM
version — a restarted native server can rebind the same port
immediately rather than hitting "address already in use" while the
previous instance's socket sits in `TIME_WAIT`. Verified both via
`strace` (confirmed the exact `setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
[1], 4)` call) and in practice (bound, used, closed, and immediately
rebound the same port in one run with no failure).

**Why the native API is different, not just a subset:**

- **`host_or_ip` and `data` must be string literals**, not variables or
  expressions. The native backend has no general runtime string type —
  only compile-time string literals exist as a concept there (the same
  ceiling `y.print`/`y.println` already have for non-literal strings).
  `port` and `sock`, by contrast, can be any integer expression
  (variables, arithmetic, etc.) — only the *string* arguments are
  literal-only.
- **`recv_print` instead of `recv`.** A value-returning `recv(sock,
  maxlen)` would need to hand back a string of runtime-determined
  length, which — again — the native backend has no representation for.
  `recv_print` reads into an internal fixed buffer and writes it
  directly to stdout instead of returning it as a value.
- **No connect timeout.** `connect()` is a bare blocking syscall; against
  an unreachable address this can hang for a long time (whatever the
  kernel's own TCP connect timeout is), not just fail fast.

**Hostname resolution (`ys -c`, Linux):** since nothing is dynamically
linked here (no libc, so no `getaddrinfo`), hostname literals passed to
`y.net.connect` are resolved by a small hand-written DNS client instead:
it reads the first `nameserver` line out of `/etc/resolv.conf` (falling
back to `8.8.8.8` if that file is missing or has none), sends a UDP
query for the A record over raw `socket`/`sendto`/`recvfrom` syscalls,
and tries connecting to every A record in the response in turn, not
just the first, stopping at whichever one actually connects. CNAME
chains work with no special handling — anything that isn't an A record
is just skipped over, which surfaces the eventual A record later in the
same answer section, the way a recursive resolver returns it for a
name chain. Each connect attempt is capped at 3 seconds (non-blocking
connect + `poll` + `SO_ERROR`, not a plain blocking `connect`), so an
unreachable or blackholed record fails fast into the next one instead
of hanging for the OS's default TCP connect timeout on every dead
record before getting anywhere. `SO_RCVTIMEO` (3s) separately covers
the DNS query itself, in case that goes unanswered. This all happens at
runtime; the DNS query packet itself is built at compile time, same as
the address string, since the hostname is already a compile-time
literal either way. Dotted-decimal IPv4 literals skip all of this and
go straight to a plain octet parser, with no DNS round trip.

If the A lookup comes back with nothing connectable, an AAAA (IPv6)
lookup is tried next, with the identical resolv.conf/CNAME/multi-record/
timeout behavior described above, just matching 16-byte AAAA records
and connecting over `AF_INET6`/`sockaddr_in6` instead. IPv4 is always
tried first — an A success skips the AAAA attempt entirely. IPv6
literals ("::1", "2001:db8::1") skip DNS the same way IPv4 literals do:
parsed straight to 16 bytes at compile time and connected directly.

**`/etc/hosts` is never consulted, only real DNS.** glibc's
`getaddrinfo` normally checks `/etc/hosts` before ever sending a DNS
query — this hand-written resolver has no such step, since it isn't
going through libc at all. The practical surprise this causes: `"localhost"`
is a bad hostname to test either `y.net.connect` or `y.net.udp_send`
with. It conventionally resolves via `/etc/hosts`, not DNS, so asking
a real resolver about it over the wire typically comes back
NXDOMAIN/no-answer rather than `127.0.0.1` — a `-1` for `"localhost"`
specifically isn't a bug, it's this resolver's known scope. `"127.0.0.1"`
(an IPv4 literal) works fine for loopback testing, since that skips
DNS entirely; testing hostname resolution itself needs a real,
publicly-DNS-resolvable name (`"example.com"`, `"dns.google"`, etc.).

**Native UDP (`ys -c`, Linux):** `udp_socket`/`udp_bind`/`udp_send`/
`udp_close` map directly onto the interpreter/VM versions with no
capability loss. `udp_recv` is where the native backend's limits show
up: the interpreter returns `{data, host, port}` as a `y.map`, since a
UDP socket (unlike a connected TCP one) can receive from anyone, so the
sender's address matters as much as the payload — but there's no map
type and no runtime string type here to construct that value with. Two
narrower primitives cover it instead. `udp_recv_print` reads a datagram
and prints the payload, the same "print instead of return" trade the
TCP side already makes with `recv_print` — the sender's address is
simply dropped. `udp_recv_reply_print` additionally sends a reply back
to that sender: the address recvfrom fills in is kept in the runtime
function's own stack memory and fed straight into the reply's sendto,
without ever becoming a value the Yolish program itself can see or
store. That covers the case that actually needs the sender's address
most of the time (an echo/reply server) without needing a map or
string type to do it — a program that needs the raw address for
something else (logging it, filtering by it, etc.) doesn't have a
native path yet.

`udp_send`'s `host` accepts a hostname literal as well as an IPv4
literal (v2.32) — resolved via the same DNS-query-at-compile-time,
resolve-at-runtime approach `y.net.connect`'s hostname branch uses,
through a dedicated `__ys_net_udp_send_host` runtime routine rather
than a change to `y.net.connect`'s own proven resolver code
(`__ys_net_connect_host`, left untouched — see that function's own
comment, and `__ys_net_udp_send_host`'s, for why duplication was the
deliberate, lower-risk choice over refactoring shared code out of an
already-working path). Unlike the TCP side, there's no multi-record
retry here: UDP's `sendto` either succeeds against the first A record
found or it doesn't, so this stops at the first one rather than trying
several the way `y.net.connect`'s hostname resolution does for TCP.

**Native dynamic linking (`ys -c`, Linux):** everything described so
far in this section is fully static — no libc, no dynamic linking at
all, every syscall hand-assembled directly. `y.net.dynlink_test()` is
a deliberate, narrow exception: it calls two real functions
(`puts` then `exit`) from the system's actual `libc.so.6`, proving out
the `PT_INTERP`/`PT_DYNAMIC` machinery needed to eventually link
against a real TLS library, rather than hand-rolling cryptography in
raw machine code (a serious, unreviewable security risk). A program
that calls it produces a genuinely dynamically-linked ELF executable
(`file` reports "dynamically linked, interpreter
/lib64/ld-linux-x86-64.so.2") instead of the usual fully static one —
every other native program is completely unaffected and stays static.
This is not a general foreign-function interface: there's no
mechanism yet for importing an arbitrary function with an arbitrary
signature from Yolish source, just this one hardcoded proof that the
underlying ELF dynamic-linking machinery works correctly end to end.

**Native TLS proof-of-concept (`ys -c`, Linux):** building on the
above, `y.net.tls_test()`, `y.net.tls_handshake_test()`, and
`y.net.tls_get_test()` link against the system's real `libssl.so.3`
(OpenSSL) instead of `libc.so.6`. `tls_test` just checks that a
versioned OpenSSL export resolves at all; `tls_handshake_test`
performs a genuine TLS 1.3 handshake (`TLS_client_method` →
`SSL_CTX_new` → `SSL_new` → `SSL_set_fd` → `SSL_connect`) against a
hardcoded host over a real TCP connection; `tls_get_test` goes one
step further and sends a real HTTPS GET via `SSL_write`, printing
whatever `SSL_read` decrypts back. All three are hardcoded
proof-of-concept functions, not a general API — no host/port
argument, no cleanup (`SSL_free`/`SSL_CTX_free`/closing the socket),
and calling any of them twice in one program isn't meaningful.

**Native TLS public API (`ys -c`, Linux only — v2.30):**

```yolish
y.net.tls_connect(host, port)  -- host MUST be a string literal, same
                                -- three shapes as y.net.connect
                                -- (IPv4/IPv6 literal or hostname).
                                -- Returns a handle (0..3) or -1.
y.net.tls_send(handle, data)   -- data MUST be a string literal.
                                -- Returns bytes written, or -1.
y.net.tls_recv_print(handle, maxlen) -- reads up to maxlen bytes
                                -- (clamped to 4095) and writes them
                                -- straight to stdout, same "print
                                -- instead of return" reasoning as the
                                -- plain-TCP recv_print (no runtime
                                -- string type to hand a decrypted
                                -- buffer back as a value). Returns
                                -- bytes received, or -1.
y.net.tls_close(handle)        -- frees the TLS session and closes
                                -- the socket. Always returns 0, even
                                -- for an invalid handle (no-op).
```

```yolish
let sock = y.net.tls_connect("example.com", 443)
if sock >= 0 {
    y.net.tls_send(sock, "GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n")
    y.net.tls_recv_print(sock, 4000)
    y.net.tls_close(sock)
}
```

Backed by a small fixed-size, round-robin connection-handle table (4
slots) rather than a real allocator — this backend has no struct/map
type to hand back a `{fd, ctx, ssl}` bundle directly, and no dynamic
memory allocation to give each connection its own heap-allocated
slot. **At most 4 TLS connections can be open at once**; opening a
5th silently reuses (and overwrites) the oldest still-open slot rather
than erroring — close connections you're done with, and don't rely on
more than 4 being live simultaneously. SNI is sent
(`SSL_set_tlsext_host_name`) for the hostname branch — not sent for an
IPv4/IPv6-literal `host`, since an IP address isn't valid SNI content.
Certificate verification **is** enabled (v2.33) — `SSL_VERIFY_PEER`,
TLS 1.2 minimum, the system's default CA trust store
(`SSL_CTX_set_default_verify_paths`), and hostname matching
(`SSL_set1_host`) for the hostname branch, matching the interpreter/VM
`make tls` build's already-tested approach. A self-signed or otherwise
untrusted certificate now makes `tls_connect` return `-1` rather than
silently completing the handshake anyway. All four functions no-op/
return `-1` if compiled for a non-Linux `--target`, since they depend
on the same ELF-only dynlink machinery as `tls_test`/
`tls_handshake_test`/`tls_get_test` above.

**Native TLS server (`ys -c`, Linux only — v2.31):**

```yolish
y.net.tls_listen(port, certfile, keyfile) -- certfile/keyfile MUST be
                                           -- string literals (PEM
                                           -- paths, loaded from disk
                                           -- at runtime). Returns a
                                           -- server handle (0 or 1)
                                           -- or -1.
y.net.tls_accept(server_handle)           -- blocks for one client,
                                           -- completes a server-side
                                           -- handshake. Returns a
                                           -- connection handle in the
                                           -- SAME id space as
                                           -- tls_connect's — use
                                           -- tls_send/tls_recv_print/
                                           -- tls_close on it exactly
                                           -- as you would a client
                                           -- connection.
```

```yolish
let srv = y.net.tls_listen(9443, "cert.pem", "key.pem")
let conn = y.net.tls_accept(srv)
if conn >= 0 {
    y.net.tls_recv_print(conn, 500)
    y.net.tls_send(conn, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK")
    y.net.tls_close(conn)
}
```

Backed by its own small round-robin table (2 slots, `{listen_fd,
ctx}` each) — a separate handle space from the client-connection
table, since a listening socket's `SSL_CTX` is long-lived and shared
across every connection `tls_accept` produces from it, unlike a
client connection's one-shot `{fd, ctx, ssl}`. Accepted connections
are stored into the regular client-connection table with `ctx` set to
0 (not the listening socket's real, shared context) specifically so
that `tls_close` on an accepted connection doesn't free the shared
context out from under future `tls_accept` calls — `SSL_CTX_free(0)`
is a documented no-op, the same property `tls_close` already relies
on for `SSL_free`. **At most 2 listening sockets** can be open at
once, same reuse-oldest-slot behavior as the connection table above.
Verified with a real self-signed cert against a real client
(`y.net.tls_connect`) in the same process pair, sending in both
directions.

**Native compilation on macOS (v2.34, UNVERIFIED):**

Plain TCP/UDP (`y.net.connect`/`send`/`recv_print`/`close`/`listen`/
`accept`/`udp_socket`/`udp_bind`/`udp_send`/`udp_recv_print`/
`udp_recv_reply_print`) now has a macOS/Darwin implementation, guarded
by `--target macos`, alongside the existing Linux one. It is
**untested against real macOS** — there is no macOS environment
anywhere in this project's toolchain to run a single line of it on.
Confirmed so far: it produces a valid Mach-O binary, and every
Darwin-specific constant this port depends on (syscall numbers,
`sockaddr_in`/`sockaddr_in6` layout, `SOL_SOCKET`/`SO_REUSEADDR`)
appears exactly as intended in the actual emitted machine code,
checked instruction-by-instruction with a disassembler. That confirms
the *compiler* emits what was designed — it does not confirm the
design itself is correct, since nothing has actually executed it. If
you're running this on real macOS and hit something wrong, that's the
first place to look: a syscall number or struct offset that's subtly
off, not (per everything else in this file) a logic bug in the
codegen pattern itself, which is otherwise identical to the
already-verified Linux version.

Two things macOS specifically does **not** get in this pass, both
returning `-1` safely (a real gap, not silently wrong output):
- **Hostname resolution.** `y.net.connect`/`udp_send` with a hostname
  (not an IPv4/IPv6 literal) needs the ~480-line resolv.conf/DNS-
  query/answer-parsing logic `__ys_net_connect_host` implements for
  Linux — porting that a second (and third, for UDP) time was out of
  scope for this pass. IPv4 and IPv6 *literals* work.
- **TLS and the HTTP client.** These depend on this backend's ELF-only
  dynamic-linking machinery, which has no Mach-O counterpart at all —
  building one would be roughly the scope v2.27's whole ELF milestone
  was, for a different object format.

Calling any of `y.net.tls_*`/`y.http.*` while compiling for macOS
still hits the "unresolved symbol" safety net (a clean compile
failure, not a broken binary).

**Native HTTP client (`ys -c`, Linux only — v2.31):**

```yolish
y.http.get_print(url)                      -- url MUST be a string
                                            -- literal. Returns bytes
                                            -- received or -1,
                                            -- response printed to
                                            -- stdout.
y.http.post_print(url, body, content_type) -- body/content_type MUST
                                            -- also be string
                                            -- literals. content_type
                                            -- defaults to
                                            -- "text/plain" if
                                            -- omitted.
```

```yolish
y.http.get_print("https://example.com/")
y.http.post_print("http://127.0.0.1:8080/submit",
                   "name=yolish&x=1", "application/x-www-form-urlencoded")
```

`http://` vs `https://` in the URL picks plain TCP or TLS
automatically — scheme, host, optional `:port`, and optional path are
all parsed out of the URL literal at *compile time* (never at
runtime), so there's no map/struct return type needed here either:
just a request built once, at compile time, and a
connect-send-read/print-close sequence, reusing the exact same
`__ys_net_connect*`/`y.net.tls_connect` machinery described above —
this is a thin composition layer, not a separate networking
implementation.

Reads the response in a loop until the connection closes, not a
single read — a real bug this rebuild's testing caught: a real local
test server sent HTTP headers and body as two separate writes, which
arrived as two separate TCP segments, and a single read (the same
one-shot approach `y.net.recv_print`/`y.net.tls_recv_print` use, by
design, elsewhere in this file) only ever captured the headers,
silently dropping the body with no error. `y.net.recv_print`/
`tls_recv_print` themselves are unchanged — this loop is local to the
HTTP client, layered on top of the same underlying connect/send
primitives, not a change to their documented one-shot behavior.

Chunked transfer-encoding is decoded (v2.33) — hex chunk-size lines
and chunk-boundary CRLFs are stripped out, leaving just the actual
payload bytes, detected by scanning the header section for the
substring `"chunked"`. This changed how the response is read
internally: instead of printing each `read()`/`SSL_read()` chunk
immediately as it streams in (the loop described above), the whole
response is accumulated into the same buffer `tls_recv_print` uses
(4095 bytes) *before* anything is decoded or printed — chunk
boundaries can split across separate reads the same way headers/body
did, so decoding needs the complete response in hand first. The real
trade-off: a chunked response **larger than 4095 bytes now gets
silently truncated**, where the old streaming approach could at least
print an arbitrarily large *non-chunked* response in full (chunked
ones were always garbled past the first read anyway, so this isn't a
regression for chunked responses specifically — just a now-documented
limit that didn't exist for non-chunked ones before). Non-chunked
responses still print in full up to that same 4095-byte cap, same as
before.

No redirects, no cookies — still a genuinely minimal client, thinner
even than the interpreter/VM one described in section 44a: no status-
line/header parsing into structured data, just the connection
sequence and a decoded print of whatever comes back.

---

## 44a. HTTP client: y.http.*

A convenience layer on top of `y.net.*`/`y.net.tls_*` — builds a
correct HTTP/1.1 request, sends it, reads the full response, and
parses out the status code, headers, and body for you, instead of
making you hand-build a raw request and parse the response yourself.

```yolish
y.http.get(url)                      -- GET request
y.http.post(url, body, content_type) -- POST request; content_type
                                      -- defaults to
                                      -- "application/octet-stream"
                                      -- if omitted
```

Both return a `y.map` with three keys, or `nil` on failure (check
`y.net.last_error()`):

```yolish
{
    status:  200,                       -- int
    body:    "...",                     -- string
    headers: { "content-type": "...", ... }  -- y.map, lowercased keys
}
```

```yolish
let r = y.http.get("https://pypi.org/")
if r == nil {
    y.println("request failed: " + y.net.last_error())
} else {
    y.println(y.map.get(r, "status"))
    let headers = y.map.get(r, "headers")
    y.println(y.map.get(headers, "content-type"))
    y.println(y.map.get(r, "body"))
}

let r2 = y.http.post("https://httpbin.example/post",
                      "name=yolish&version=2.15",
                      "application/x-www-form-urlencoded")
y.println(y.map.get(r2, "status"))
```

`https://` URLs need TLS support compiled in (`make tls`) — with the
default build, `y.http.get`/`post` on an `https://` URL returns `nil`
with a clear error rather than silently trying plaintext or crashing.

### What this does and doesn't handle

- Reads the response with a simple "read until the connection closes"
  strategy, relying on the request always sending `Connection: close`
  — correct framing for both `Content-Length` and chunked bodies as
  long as the server honors the header (virtually all do).
- **Chunked `Transfer-Encoding` is decoded** — tested directly against
  a server that deliberately sent a three-chunk response; the
  reassembled body matched exactly.
- **3xx redirects are followed automatically**, up to 10 hops (a loop
  or excessively long chain fails cleanly with "too many redirects"
  rather than hanging — tested directly against a server that always
  redirects back to itself). `Location` can be a full URL or a
  relative path, both are handled; the final response (after
  following) is what's returned. Method/body handling on redirect
  matches curl/browser default behavior: a `303` always downgrades to
  `GET` with no body; `301`/`302` downgrade a `POST` to `GET` too
  (servers commonly rely on this); `307`/`308` preserve the original
  method and body unchanged. All three cases were tested directly
  against local servers built to check exactly what arrived at the
  redirect target.
- No cookies, no compression (`Accept-Encoding` isn't sent, so a
  compliant server responds uncompressed), no connection reuse
  (matches the `Connection: close` framing strategy above — each
  request/redirect hop opens a fresh connection).
- This is a basic client for straightforward request/response use, not
  a full-featured one.

Implemented for native compilation too (v2.31) — see "Native HTTP
client" further down in the "Native compilation" section. It's a
narrower, print-based counterpart (`y.http.get_print`/`post_print`,
no returned map, same "print instead of return" reasoning as
`y.net.recv_print`/`tls_recv_print`), built directly on
`y.net.connect`/`y.net.tls_connect` under the hood — not the same
implementation as this interpreter/VM version, which does return a
map and does follow redirects.

---
