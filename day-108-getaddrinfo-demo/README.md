# Day 108 — getaddrinfo_demo

The **getaddrinfo** API: modern hostname resolution replacing
`gethostbyname`. Handles IPv4 and IPv6, hostnames and IP
literals, service names via `/etc/services`, and hint-based
filtering. Returns a list of socket addresses ready to pass
to `socket()`, `connect()`, or `bind()`.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o getaddrinfo_demo getaddrinfo_demo.c
./getaddrinfo_demo                     # run self-tests
./getaddrinfo_demo example.com         # look up example.com:80
./getaddrinfo_demo example.com 443     # port 443
./getaddrinfo_demo example.com https   # service name
```

No extra flags or libraries.

## How it works

### The getaddrinfo signature

```c
int getaddrinfo(
    const char *node,                 // hostname or IP literal
    const char *service,              // port or service name
    const struct addrinfo *hints,     // constraints (may be NULL)
    struct addrinfo **res             // output (heap-allocated list)
);
```

`node` and `service` can be:
- `node`: `"example.com"`, `"127.0.0.1"`, `"::1"`, `"localhost"`, or `NULL`
- `service`: `"80"`, `"http"`, `"https"`, or `NULL`

Returns 0 on success. On error, returns an `EAI_*` code —
**not** `-1` with `errno`. Use `gai_strerror(rc)` to get a
human-readable message.

### The `struct addrinfo`

```c
struct addrinfo {
    int              ai_flags;      // AI_PASSIVE, AI_CANONNAME, ...
    int              ai_family;     // AF_INET, AF_INET6, AF_UNSPEC
    int              ai_socktype;   // SOCK_STREAM, SOCK_DGRAM, 0
    int              ai_protocol;   // IPPROTO_TCP, IPPROTO_UDP, 0
    socklen_t        ai_addrlen;    // sizeof(ai_addr)
    struct sockaddr *ai_addr;       // the address (cast to sockaddr_in* or sockaddr_in6*)
    char            *ai_canonname;  // canonical name (if AI_CANONNAME)
    struct addrinfo *ai_next;       // next result or NULL
};
```

The result is a linked list. Each node has the fields
needed to create a socket:

```c
int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
connect(fd, ai->ai_addr, ai->ai_addrlen);
```

Or to bind (server):

```c
int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
bind(fd, ai->ai_addr, ai->ai_addrlen);
```

### Why a list, not a single address?

A hostname can have multiple addresses:

- **Multiple A records (IPv4)** — e.g., `www.example.com` might
  resolve to `93.184.216.34`, `93.184.216.35`, `93.184.216.36`
  (round-robin DNS for load balancing).
- **Multiple AAAA records (IPv6)** — similar.
- **Both IPv4 and IPv6** — a dual-stack host has both
  A and AAAA records.
- **TCP and UDP** — if `hints.ai_socktype == 0`, the result
  includes both.

The caller iterates the list and tries each entry until one
works (e.g., `connect()` succeeds, or `bind()` doesn't fail):

```c
for (ai = res; ai != NULL; ai = ai->ai_next) {
    fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0) continue;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
    close(fd);
}
```

That's the "happy eyeballs" pattern — if IPv6 fails, fall back
to IPv4. RFC 8305 describes it in detail.

### The `hints` parameter

`hints` is optional (can be NULL for "give me everything").
The interesting fields:

| Field | Common values |
|-------|---------------|
| `ai_family` | `AF_UNSPEC` (any), `AF_INET` (IPv4 only), `AF_INET6` (IPv6 only) |
| `ai_socktype` | `SOCK_STREAM` (TCP), `SOCK_DGRAM` (UDP), `0` (any) |
| `ai_protocol` | `IPPROTO_TCP`, `IPPROTO_UDP`, `0` (default for socktype) |
| `ai_flags` | `AI_PASSIVE`, `AI_NUMERICHOST`, `AI_CANONNAME`, `AI_ADDRCONFIG` |

**`AI_PASSIVE`**: with `node = NULL`, returns an address suitable
for `bind()` (usually `0.0.0.0` or `::`). Without AI_PASSIVE,
`node = NULL` returns the loopback address (`127.0.0.1` or `::1`).

**`AI_NUMERICHOST`**: refuse to do DNS. `node` must be a numeric
IP literal (`"127.0.0.1"`, not `"localhost"`). Useful for
"parse this IP string" use cases.

**`AI_CANONNAME`**: fill in `ai_canonname` with the canonical
name of the host (from reverse DNS or the authoritative
record). Useful for logging / verification.

**`AI_ADDRCONFIG`**: only return addresses for families the
local system is configured to use. On a system with only IPv4
configured, IPv6 addresses are excluded. Useful to avoid
useless results on IPv4-only systems.

### IPv4 vs IPv6 uniformity

The result's `ai_family` tells you which struct to cast
`ai_addr` to:

```c
if (ai->ai_family == AF_INET) {
    struct sockaddr_in *sin = (struct sockaddr_in *)ai->ai_addr;
    /* sin->sin_addr, sin->sin_port */
} else if (ai->ai_family == AF_INET6) {
    struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)ai->ai_addr;
    /* sin6->sin6_addr, sin6->sin6_port */
}
```

`getnameinfo(ai_addr, ai_addrlen, host, sizeof host, port, sizeof port, NI_NUMERICHOST | NI_NUMERICSERV)`
produces string forms uniformly for both families. That's what
the demo uses for printing (avoids the family-specific casts).

### Service names

`service` can be a numeric string (`"80"`, `"8080"`) or a
service name (`"http"`, `"ssh"`). Service names are looked up
in `/etc/services`:

```
$ grep -E '^(http|https|ssh)\s' /etc/services
http            80/tcp
https           443/tcp
ssh             22/tcp
```

The `getaddrinfo` call with `service = "http"` returns port 80.
The demo's `test_service_names` verifies this (on a system with
standard `/etc/services`).

### Example: looking up `example.com:80`

```
$ ./getaddrinfo_demo example.com
Looking up example.com:80
  [AF_INET  SOCK_STREAM IPPROTO_TCP] 93.184.216.34:80
  [AF_INET  SOCK_STREAM IPPROTO_TCP] 93.184.216.35:80
  ...
```

The exact addresses depend on DNS at the time of the query.
The output shows family, socktype, protocol, address, port.
Each result is ready to pass to `socket(ai_family, ai_socktype,
ai_protocol)`.

## Tests

The self-tests print `ok`/`FAIL`. There are 7 tests with
~25 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Numeric IPv4 | `"127.0.0.1":8080` → AF_INET, SOCK_STREAM, IPPROTO_TCP |
| 2. Numeric IPv6 | `"::1":8080` → AF_INET6, SOCK_STREAM |
| 3. localhost | Resolves to 127.0.0.1 (and possibly ::1) |
| 4. Service names | `"127.0.0.1":"http"` → port 80 |
| 5. Errors | Invalid hostname → error; AI_NUMERICHOST rejects hostnames |
| 6. Hints | AF_UNSPEC/AF_INET/AF_INET6 filter results |
| 7. Socket creation | `socket(ai_family, ai_socktype, ai_protocol)` succeeds |

Test 1 is the most reliable (no DNS needed — numeric IP
parses directly). Test 3 requires localhost to resolve, which
it almost always does via `/etc/hosts`.

Test 4 requires `/etc/services` to have `http 80/tcp`. On
almost all Unix systems this is the case. On minimal
containers without `/etc/services`, the service lookup fails;
the demo prints a descriptive message and the test fails.
The demo assumes standard `/etc/services`.

Test 5's second check (`AI_NUMERICHOST` + `"localhost"`) should
return `EAI_NONAME`. If it returns 0 (success), the
implementation is unusual (some libc versions might behave
differently). On standard Linux, it fails as expected.

## Implementation notes

- **No `AI_CANONNAME`.** The demo doesn't fill in
  `ai_canonname`. It's useful but not needed for the
  basic API demonstration. A caller can add
  `hints.ai_flags |= AI_CANONNAME` to get canonical
  names for logging.

- **No `AI_ADDRCONFIG`.** On systems with IPv6 configured,
  `AF_UNSPEC` returns both families; on IPv4-only
  systems, `AF_UNSPEC` still returns IPv6 addresses (but
  they won't connect). `AI_ADDRCONFIG` filters. The
  demo relies on `AF_UNSPEC` returning everything,
  which is fine for a demo but not ideal for a
  production client (it'll try IPv6 first, wait for
  timeout, then fall back).

- **Blocking DNS.** `getaddrinfo` may block for seconds
  when the resolver is slow (network issues, no
  DNS server). The demo calls it synchronously.
  For a network server handling many clients,
  getaddrinfo should be called on a worker thread or
  a pre-resolved cache. Or use `getaddrinfo_a` (GNU
  extension) for async.

- **No DNS cache.** Each call hits the resolver. OS-level
  DNS caches (systemd-resolved, dnsmasq, or glibc's own
  nscd) help, but if the hostname is queried frequently
  (e.g., a client connecting to a server in a loop), you'd
  want an application-level cache (a hash table of
  hostname → address, refreshed periodically).

- **The demo's `test_errors` uses a `.invalid` TLD.**
  `.invalid` (RFC 2606) is guaranteed not to resolve.
  Some DNS resolvers might return a "sinkhole" IP for
  `.invalid` queries (some ISPs do this for ad
  blocking), in which case the test would fail. On a
  standard system, `.invalid` returns NXDOMAIN, so
  `getaddrinfo` returns `EAI_NONAME`. The test assumes
  standard behavior.

- **IPv6 test depends on IPv6 availability.** The test
  uses `"::1"` (numeric), which doesn't require IPv6
  connectivity (just that the API accepts the format).
  On systems where AF_INET6 is unavailable, the test
  could fail. But most modern systems have IPv6
  (at least loopback).

- **The `test_hints` test calls `count_results` three
  times.** Each does a DNS lookup (unless localhost is
  in `/etc/hosts`, which is the case for `"localhost"`
  — it's fast). The test compares counts but doesn't
  assert exact numbers (which depend on the system's
  network configuration). Instead, it checks "≥ 1"
  for each family. This makes the test robust across
  different systems.

- **The demo doesn't test `AI_PASSIVE`.** For server
  bind, `AI_PASSIVE` is needed with `node = NULL` to
  get `0.0.0.0` instead of `127.0.0.1`. Not
  demonstrated; a server example would use it.

- **`getnameinfo` is used to convert back.** The demo
  uses `getnameinfo(ai_addr, ai_addrlen, ..., NI_NUMERICHOST
  | NI_NUMERICSERV)` to print addresses. `NI_NUMERICHOST`
  means "numeric form, don't do reverse DNS" (which is
  slow and might fail). `NI_NUMERICSERV` means "numeric
  port, don't look up service name" (which might give
  `"http"` instead of `"80"`). Both flags are useful
  for logging / display.

- **The result's `ai_protocol` may be 0.** When
  `hints.ai_socktype = SOCK_STREAM`, the protocol is
  usually IPPROTO_TCP (6). When `socktype = 0`, the
  protocol might be 0 ("default for family+socktype").
  The demo prints "(default) " for protocol == 0.
  `socket()` with protocol 0 uses the default for the
  family+socktype (TCP for AF_INET+SOCK_STREAM).

- **`freeaddrinfo` must be called.** The result is
  heap-allocated. Not freeing leaks memory. The demo
  calls `freeaddrinfo(res)` in every code path (after
  iterating). If an error occurs partway through
  iteration, ensure cleanup. The demo's tests
  carefully free even on failure.

- **IPv4 vs IPv6 literals can be ambiguous.** `"1.1.1.1"`
  is IPv4. `"::1"` is IPv6. `"1.1.1.1"` with AF_INET6
  hints would fail (IPv4 address, IPv6 hint). The
  demo uses matching hints.

## What you can extend

- **Happy eyeballs**: implement RFC 8305. Connect to
  all addresses in parallel (or staggered), use the
  first to succeed. This is how browsers and
  modern clients handle dual-stack hosts.
- **`AI_CANONNAME`**: get the canonical hostname (for
  logging, or for verifying a certificate matches).
- **`AI_ADDRCONFIG`**: filter by the system's
  configured families. Useful for production clients.
- **`getaddrinfo_a` (GNU)**: async version. Submit
  multiple lookups and wait for all (or any) to
  complete. Linux-only.
- **DNS cache**: an app-level cache for repeated
  hostnames. Should be time-limited (respect TTL from
  DNS, or use a fixed timeout).
- **Resolve multiple hostnames at once**: parallel
  `getaddrinfo` on threads, or use `getaddrinfo_a`
  for async. Speeds up startup when connecting to
  many backends.
- **Display all fields**: also print `ai_flags`,
  `ai_canonname` (if set), and `ai_next` chain length.
  The demo prints the essential fields only.
- **IPv6 scope IDs**: link-local IPv6 addresses have
  scope IDs (e.g., `fe80::1%eth0`). The `%eth0` part
  is the scope ID. `getaddrinfo` handles this in the
  `node` string if the interface exists. Not
  demonstrated.
- **Compare with `gethostbyname`**: show the old
  IPv4-only API. Useful for understanding why
  getaddrinfo was introduced.
- **The "localhost vs 127.0.0.1" distinction**:
  localhost can be intercepted by `/etc/hosts`, so
  it may resolve to different addresses on different
  systems. `127.0.0.1` is a literal, no lookup.
  The demo's `test_localhost` assumes localhost
  resolves to 127.0.0.1; on most systems this is
  true (via `/etc/hosts` line `127.0.0.1 localhost`).
- **Use `getaddrinfo` in a real client**: replace
  the hardcoded IP in `tcp_echo` (Day 64) or
  `http_server` (Day 68) with `getaddrinfo`. The
  client becomes able to connect by hostname
  instead of IP.
- **`getnameinfo` with `NI_NAMEREQD`**: require
  reverse DNS. If reverse DNS fails, return an
  error instead of a numeric string. Useful for
  audit logging where you want a name, not an IP.
- **Error handling table**: `EAI_AGAIN` (temporary
  failure, retry), `EAI_FAIL` (permanent), `EAI_NONAME`
  (no such name), `EAI_NODATA` (name exists but no
  address records), `EAI_SYSTEM` (see errno). The
  demo just prints `gai_strerror(rc)`; a production
  client might want to distinguish (e.g., retry
  on EAI_AGAIN).

## Assumptions to verify

- **Standard `/etc/services` with `http 80/tcp`.**
  The `test_service_names` test looks up `"http"` and
  expects port 80. On minimal containers without
  `/etc/services`, the lookup fails. On standard
  systems (Debian, Ubuntu, Fedora, macOS), `/etc/services`
  exists and has the standard mapping.

- **`localhost` resolves to `127.0.0.1`.** The
  `test_localhost` test expects this. Most systems
  have `127.0.0.1 localhost` in `/etc/hosts`. If your
  `/etc/hosts` is missing that line (unusual), the
  test could fail.

- **`.invalid` TLD does not resolve.** The `test_errors`
  test uses a `.invalid` hostname and expects failure.
  RFC 2606 reserves `.invalid` for this purpose.
  Some ISPs intercept NXDOMAIN queries and return
  a "sinkhole" IP (e.g., 0.0.0.0 or a 404 page
  address). In that case, `getaddrinfo` would succeed
  with that IP, and the test would fail. On standard
  systems with a normal resolver, `.invalid` fails
  as expected.

- **`AI_NUMERICHOST` rejects hostnames.** The test
  checks that `"localhost"` with `AI_NUMERICHOST`
  fails. Standard behavior: yes, it should fail with
  `EAI_NONAME`. If your libc has a bug or unusual
  extension, it might behave differently. Rare.

- **`::1` is a valid IPv6 address.** The IPv6 test
  uses `"::1"`. This is the IPv6 loopback. On any
  system with IPv6 support, parsing this should
  succeed. If the kernel is built without IPv6
  (extremely rare in modern systems), the test
  would fail at `socket()` time (not at
  `getaddrinfo()` — which might still succeed in
  parsing the address format).

- **`ai_protocol` is IPPROTO_TCP for SOCK_STREAM.**
  Standard behavior: when `hints.ai_socktype = SOCK_STREAM`
  and `hints.ai_family = AF_INET`, the returned
  `ai_protocol` is `IPPROTO_TCP` (6). The demo's
  test 1 checks this. On some non-standard systems
  (older libc, embedded), it might be 0 ("use
  default"). Both work for `socket()`; only the
  exact value differs.

- **`getaddrinfo` is not blocking indefinitely.**
  If DNS is unreachable, `getaddrinfo` may take
  up to the resolver's timeout (usually 5-30
  seconds). The demo doesn't set a timeout (there's
  no per-call timeout in the API). For a demo,
  fine. For a server, use a thread or
  `getaddrinfo_a`.

- **No `SIGPIPE` issues.** The demo doesn't do
  `connect()` (only `socket()`). No chance of
  `SIGPIPE` (which fires on `write()` to closed
  socket). Not relevant.

- **`INET_ADDRSTRLEN` / `INET6_ADDRSTRLEN` / `NI_MAXHOST`
  / `NI_MAXSERV` sizes.** The demo uses these
  constants as buffer sizes for `inet_ntop` and
  `getnameinfo`. They're defined in standard
  headers (`<arpa/inet.h>`, `<netdb.h>`). On some
  systems the constants might be named differently
  (older POSIX); modern systems have them.

- **No `EAI_SYSTEM` handling in tests.** The demo
  prints `gai_strerror(rc)` for all errors. For
  `EAI_SYSTEM`, `gai_strerror` returns "System
  error" (and the actual error is in `errno`).
  The demo doesn't distinguish; a production
  client would check `rc == EAI_SYSTEM` and print
  `strerror(errno)`.

## Commit message

```
Day 108: getaddrinfo_demo — hostname resolution, IPv4/IPv6, service names
```
