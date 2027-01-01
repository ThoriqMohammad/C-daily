/* getaddrinfo_demo.c
 *
 * Step order (what this program does):
 *
 *   1. Explain getaddrinfo: the modern API for resolving
 *      hostnames (and port names) into socket addresses.
 *      Replaces gethostbyname (IPv4-only, not thread-safe,
 *      no IPv6). getaddrinfo handles:
 *        - IPv4 and IPv6
 *        - Hostnames, IP literals, and "localhost"
 *        - Service names (via /etc/services) or numeric ports
 *        - Multiple results (a host can have both A and AAAA)
 *        - Hints (AF_INET vs AF_INET6, SOCK_STREAM vs SOCK_DGRAM)
 *   2. Implement lookups in several modes:
 *      a. Hostname only (e.g., "example.com")
 *      b. Hostname + numeric port ("example.com", "80")
 *      c. Hostname + service name ("example.com", "http")
 *      d. IP literal ("1.1.1.1" — skips DNS, just parses)
 *      e. IPv6 literal ("::1")
 *      f. "localhost" (usually resolves to 127.0.0.1 and ::1)
 *   3. Iterate the returned addrinfo linked list. For each
 *      result:
 *      a. Print family (AF_INET/AF_INET6), socktype
 *         (SOCK_STREAM/SOCK_DGRAM), protocol, address,
 *         and port.
 *      b. Show how to use the result: create a socket with
 *         socket(ai_family, ai_socktype, ai_protocol),
 *         then bind or connect with ai_addr / ai_addrlen.
 *   4. Verify:
 *      a. Numeric-only results (no DNS needed) produce
 *         expected addresses.
 *      b. "localhost" resolves to 127.0.0.1 (and possibly ::1).
 *      c. Invalid hostnames return EAI_NONAME or EAI_FAIL.
 *      d. Each result has the expected family/socktype.
 *      e. The result list is properly freed with freeaddrinfo.
 *
 * What getaddrinfo is:
 *
 *   getaddrinfo is a POSIX function (RFC 3493) that converts
 *   a hostname + service into a list of socket addresses.
 *   It's the recommended replacement for gethostbyname (IPv4
 *   only, not reentrant, error handling is a global) and
 *   getservbyname (deprecated for similar reasons).
 *
 *   Signature:
 *
 *       int getaddrinfo(
 *           const char *node,           // hostname or IP literal
 *           const char *service,        // port number or service name
 *           const struct addrinfo *hints,  // constraints
 *           struct addrinfo **res       // output list
 *       );
 *
 *   Returns 0 on success, or an EAI_* error code (not
 *   errno!). The output is a linked list of `struct addrinfo`:
 *
 *       struct addrinfo {
 *           int ai_flags;              // AI_PASSIVE, AI_CANONNAME, ...
 *           int ai_family;             // AF_INET, AF_INET6, AF_UNSPEC
 *           int ai_socktype;           // SOCK_STREAM, SOCK_DGRAM
 *           int ai_protocol;           // IPPROTO_TCP, IPPROTO_UDP
 *           socklen_t ai_addrlen;      // length of ai_addr
 *           struct sockaddr *ai_addr;  // the address
 *           char *ai_canonname;        // canonical name (AI_CANONNAME)
 *           struct addrinfo *ai_next;  // next result
 *       };
 *
 *   The list has multiple entries because:
 *     - A hostname might resolve to both IPv4 (A records)
 *       and IPv6 (AAAA records).
 *     - The hints might allow both TCP and UDP
 *       (SOCK_STREAM and SOCK_DGRAM).
 *     - Same host, same family, but different address
 *       (e.g., "www.example.com" has multiple A records
 *       for load balancing).
 *
 * Why getaddrinfo is better than gethostbyname:
 *
 *   1. Thread-safe. gethostbyname returns a pointer to a
 *      static buffer that can be overwritten by another
 *      call. getaddrinfo returns a heap-allocated list
 *      (freed by freeaddrinfo), so multiple threads can
 *      call it concurrently.
 *
 *   2. Protocol-agnostic. gethostbyname only returns IPv4
 *      addresses. getaddrinfo returns IPv4 and IPv6
 *      addresses, along with the appropriate address family
 *      for each.
 *
 *   3. Handles service names. gethostbyname takes a
 *      hostname; getaddrinfo takes hostname + service.
 *      The service can be "80", "http" (resolved via
 *      /etc/services), or NULL.
 *
 *   4. Portable. Available on all modern POSIX systems
 *      (Linux, macOS, BSD, Windows via Winsock). In
 *      Windows, the function is `getaddrinfo` too
 *      (Windows has a header-compatible version).
 *
 * What this implementation does NOT do:
 *   - AI_CANONNAME (return the canonical name). We don't
 *     use it; the demo doesn't need canonical names.
 *   - AI_NUMERICHOST (refuse to do DNS). Useful when
 *     you want to parse IP literals only; the demo
 *     doesn't use this flag.
 *   - AI_ADDRCONFIG (only return addresses from configured
 *     families). Some systems only have IPv4; AI_ADDRCONFIG
 *     excludes IPv6 results to avoid useless entries.
 *   - Async DNS. getaddrinfo is blocking; it may take
 *     seconds for a DNS lookup. A production client
 *     would use a thread or use a non-blocking
 *     resolver library (c-ares, or system async DNS
 *     via getaddrinfo_a on Linux).
 *   - DNS cache. Each call makes a DNS query. Repeated
 *     calls for the same host re-query. The OS often
 *     has a caching resolver (systemd-resolved,
 *     dnsmasq) but that's outside this code.
 *   Each is a real extension; the core is the API usage.
 *
 * Usage:
 *   ./getaddrinfo_demo                run self-tests
 *   ./getaddrinfo_demo example.com    look up example.com
 *   ./getaddrinfo_demo example.com 80 look up with port
 *   ./getaddrinfo_demo example.com http look up with service
 *
 * Skills practiced:
 *   - getaddrinfo / freeaddrinfo API
 *   - struct addrinfo fields
 *   - Iterating the returned linked list
 *   - Setting hints (family, socktype, flags)
 *   - EAI_* error handling (gai_strerror)
 *   - Using the result to create a socket (ai_family, ai_socktype, ai_protocol)
 *   - Using the address for connect/bind (ai_addr, ai_addrlen)
 *   - Handling IPv4 and IPv6 uniformly
 *   - The /etc/services lookup for service names
 */

#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <errno.h>
#include <unistd.h>

/* ---------- printing ---------- */

/* Print one addrinfo entry in a readable form.
 *
 * Shows: family, socktype, protocol, address, port.
 * The address is converted with getnameinfo (which
 * handles both IPv4 and IPv6 addresses, and produces a
 * number-and-port string). */
static void print_addrinfo(const struct addrinfo *ai)
{
    char host[NI_MAXHOST];
    char serv[NI_MAXSERV];

    /* getnameinfo: convert sockaddr to host + port strings */
    int rc = getnameinfo(ai->ai_addr, ai->ai_addrlen,
                         host, sizeof(host),
                         serv, sizeof(serv),
                         NI_NUMERICHOST | NI_NUMERICSERV);
    if (rc != 0)
    {
        fprintf(stderr, "getnameinfo: %s\n", gai_strerror(rc));
        return;
    }

    const char *family_str =
        (ai->ai_family == AF_INET)  ? "AF_INET " :
        (ai->ai_family == AF_INET6) ? "AF_INET6" :
        (ai->ai_family == AF_UNSPEC)? "AF_UNSPEC" : "other";

    const char *socktype_str =
        (ai->ai_socktype == SOCK_STREAM) ? "SOCK_STREAM" :
        (ai->ai_socktype == SOCK_DGRAM)  ? "SOCK_DGRAM " :
        "other     ";

    const char *proto_str =
        (ai->ai_protocol == IPPROTO_TCP) ? "IPPROTO_TCP" :
        (ai->ai_protocol == IPPROTO_UDP) ? "IPPROTO_UDP" :
        (ai->ai_protocol == 0)           ? "(default) " :
        "other     ";

    printf("  [%s %s %s] %s:%s\n",
           family_str, socktype_str, proto_str, host, serv);
}

/* Look up `node` + `service` with the given hints, print
 * the results, free them. */
static int lookup(const char *node, const char *service,
                  const struct addrinfo *hints)
{
    struct addrinfo *res;
    int rc = getaddrinfo(node, service, hints, &res);

    if (rc != 0)
    {
        printf("  lookup failed: %s\n", gai_strerror(rc));
        return -1;
    }

    int count = 0;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next)
    {
        print_addrinfo(ai);
        count++;
    }

    freeaddrinfo(res);
    return count;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

/* Count results of a lookup with the given hints. */
static int count_results(const char *node, const char *service,
                         const struct addrinfo *hints)
{
    struct addrinfo *res;
    int rc = getaddrinfo(node, service, hints, &res);
    if (rc != 0) return -1;

    int count = 0;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next)
        count++;
    freeaddrinfo(res);
    return count;
}

static void test_numeric_ipv4(void)
{
    printf("Test 1: numeric IPv4 literal\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res;
    int rc = getaddrinfo("127.0.0.1", "8080", &hints, &res);

    check("getaddrinfo succeeded", rc == 0);
    if (rc == 0)
    {
        check("at least one result", res != NULL);
        check("family is AF_INET", res->ai_family == AF_INET);
        check("socktype is SOCK_STREAM", res->ai_socktype == SOCK_STREAM);
        check("protocol is IPPROTO_TCP", res->ai_protocol == IPPROTO_TCP);

        /* Verify the address is 127.0.0.1 and port is 8080 */
        struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf));
        check("address is 127.0.0.1", strcmp(buf, "127.0.0.1") == 0);
        check("port is 8080", ntohs(sin->sin_port) == 8080);

        freeaddrinfo(res);
    }

    printf("\n");
}

static void test_numeric_ipv6(void)
{
    printf("Test 2: numeric IPv6 literal\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res;
    int rc = getaddrinfo("::1", "8080", &hints, &res);

    check("getaddrinfo succeeded", rc == 0);
    if (rc == 0)
    {
        check("at least one result", res != NULL);
        check("family is AF_INET6", res->ai_family == AF_INET6);
        check("socktype is SOCK_STREAM", res->ai_socktype == SOCK_STREAM);

        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)res->ai_addr;
        char buf[INET6_ADDRSTRLEN];
        inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf));
        check("address is ::1", strcmp(buf, "::1") == 0);
        check("port is 8080", ntohs(sin6->sin6_port) == 8080);

        freeaddrinfo(res);
    }

    printf("\n");
}

static void test_localhost(void)
{
    printf("Test 3: localhost resolution\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res;
    int rc = getaddrinfo("localhost", "80", &hints, &res);

    check("getaddrinfo succeeded", rc == 0);
    if (rc == 0)
    {
        check("at least one result", res != NULL);

        /* localhost should resolve to 127.0.0.1 (AF_INET) and
         * possibly ::1 (AF_INET6). At minimum, 127.0.0.1. */
        int has_v4_loopback = 0;
        int has_v6_loopback = 0;

        for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next)
        {
            char host[NI_MAXHOST];
            if (getnameinfo(ai->ai_addr, ai->ai_addrlen,
                            host, sizeof(host), NULL, 0,
                            NI_NUMERICHOST) != 0)
                continue;

            if (strcmp(host, "127.0.0.1") == 0) has_v4_loopback = 1;
            if (strcmp(host, "::1") == 0) has_v6_loopback = 1;
        }

        printf("  has 127.0.0.1: %s\n", has_v4_loopback ? "yes" : "no");
        printf("  has ::1: %s\n", has_v6_loopback ? "yes" : "no");

        check("localhost resolves to 127.0.0.1", has_v4_loopback);

        freeaddrinfo(res);
    }

    printf("\n");
}

static void test_service_names(void)
{
    printf("Test 4: service name resolution\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res;
    /* "http" should resolve via /etc/services to port 80 */
    int rc = getaddrinfo("127.0.0.1", "http", &hints, &res);

    check("getaddrinfo succeeded", rc == 0);
    if (rc == 0)
    {
        struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
        int port = ntohs(sin->sin_port);
        printf("  port for service 'http': %d\n", port);
        check("'http' service resolves to port 80", port == 80);

        freeaddrinfo(res);
    }

    printf("\n");
}

static void test_errors(void)
{
    printf("Test 5: error handling\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    /* Invalid hostname that doesn't resolve */
    struct addrinfo *res;
    int rc = getaddrinfo("this-hostname-does-not-exist-12345.invalid",
                         "80", &hints, &res);
    printf("  rc for invalid hostname: %d (%s)\n", rc, gai_strerror(rc));
    check("invalid hostname returns error", rc != 0);

    /* AI_NUMERICHOST + hostname (not a numeric host) should fail */
    hints.ai_flags = AI_NUMERICHOST;
    rc = getaddrinfo("localhost", "80", &hints, &res);
    printf("  rc for localhost with AI_NUMERICHOST: %d (%s)\n",
           rc, gai_strerror(rc));
    check("AI_NUMERICHOST rejects 'localhost'", rc != 0);

    /* AI_NUMERICHOST + numeric IP should succeed */
    rc = getaddrinfo("127.0.0.1", "80", &hints, &res);
    check("AI_NUMERICHOST accepts numeric IP", rc == 0);
    if (rc == 0) freeaddrinfo(res);

    printf("\n");
}

static void test_hints(void)
{
    printf("Test 6: hints affect results\n");

    /* AF_UNSPEC: both families allowed */
    struct addrinfo hints = {0};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int count_unspec = count_results("localhost", "80", &hints);
    printf("  AF_UNSPEC results: %d\n", count_unspec);
    check("AF_UNSPEC returns >= 1 result", count_unspec >= 1);

    /* AF_INET only: IPv4 addresses only */
    hints.ai_family = AF_INET;
    int count_v4 = count_results("localhost", "80", &hints);
    printf("  AF_INET results: %d\n", count_v4);
    check("AF_INET returns >= 1 result", count_v4 >= 1);

    /* AF_INET6 only: IPv6 addresses only. May fail on
     * systems without IPv6. */
    hints.ai_family = AF_INET6;
    int count_v6 = count_results("localhost", "80", &hints);
    printf("  AF_INET6 results: %d\n", count_v6);
    printf("  (0 is OK if system has no IPv6; localhost ::1 usually exists)\n");

    printf("\n");
}

static void test_socket_creation(void)
{
    printf("Test 7: use getaddrinfo result to create a socket\n");

    struct addrinfo hints = {0};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res;
    int rc = getaddrinfo("127.0.0.1", "0", &hints, &res);
    if (rc != 0)
    {
        check("getaddrinfo succeeded", 0);
        printf("\n");
        return;
    }

    /* Create a socket using the fields from addrinfo */
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    check("socket() succeeded with addrinfo fields", fd >= 0);

    if (fd >= 0)
    {
        /* We don't connect (nothing is listening). Just verify
         * the fd is a valid socket. */
        int so_type = 0;
        socklen_t len = sizeof(so_type);
        int ok = getsockopt(fd, SOL_SOCKET, SO_TYPE, &so_type, &len) == 0;
        check("getsockopt(SO_TYPE) works", ok);
        check("SO_TYPE is SOCK_STREAM", so_type == SOCK_STREAM);
        close(fd);
    }

    freeaddrinfo(res);
    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "test") != 0)
    {
        /* CLI mode: look up hostname (with optional port) */
        const char *node = argv[1];
        const char *service = (argc >= 3) ? argv[2] : "80";

        printf("Looking up %s:%s\n", node, service);

        struct addrinfo hints = {0};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        int count = lookup(node, service, &hints);
        if (count < 0)
            return 1;
        printf("  (%d result%s)\n", count, count == 1 ? "" : "s");
        return 0;
    }

    printf("====================================\n");
    printf("          GETADDRINFO                \n");
    printf("====================================\n\n");

    test_numeric_ipv4();
    test_numeric_ipv6();
    test_localhost();
    test_service_names();
    test_errors();
    test_hints();
    test_socket_creation();

    printf("All tests complete.\n");
    return 0;
}
