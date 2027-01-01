/* capabilities_demo.c
 *
 * Step order (what this program does):
 *
 *   1. Explain capabilities: Linux's replacement for the
 *      all-or-nothing "root" privilege model. A process has
 *      a set of capability bits; each bit grants a specific
 *      privileged operation (CAP_NET_RAW for raw sockets,
 *      CAP_SYS_ADMIN for mounts, etc.).
 *   2. Implement three operations:
 *      a. cap_list(): print the current process's capability
 *         sets (Permitted, Effective, Inheritable, Bounding,
 *         Ambient) as readable lists.
 *      b. cap_check(cap): is the given capability in the
 *         current Effective set?
 *      c. cap_drop(cap): remove a capability from Effective
 *         and Permitted (irrevocable if we also clear
 *         Inheritable).
 *   3. Demonstrate:
 *      a. Show initial capabilities.
 *      b. Drop CAP_NET_RAW (if we have it).
 *      c. Try to create a raw socket — fails with EPERM
 *         after the drop.
 *      d. Show that the drop is permanent (cannot re-add).
 *   4. Verify:
 *      a. cap_get on a capability we have returns 1.
 *      b. cap_get on a capability we don't have returns 0.
 *      c. Dropping and re-checking returns 0.
 *      d. Attempting to re-add a dropped capability fails.
 *
 * What capabilities are:
 *
 *   Before capabilities (pre-1999), Unix had two privilege
 *   levels: root (UID 0) and everyone else. Root could do
 *   anything; non-root could do almost nothing. The problem:
 *   a process that only needs to, say, bind to a privileged
 *   port (port < 1024) had to run as full root.
 *
 *   Capabilities split "root" into ~40 independent privileges:
 *
 *     CAP_CHOWN          change file ownership
 *     CAP_DAC_OVERRIDE   bypass file read/write/execute perms
 *     CAP_FOWNER         bypass file ownership checks
 *     CAP_KILL           send signals to any process
 *     CAP_NET_BIND_SERVICE  bind to ports < 1024
 *     CAP_NET_RAW        create raw sockets (ping, tcpdump)
 *     CAP_NET_ADMIN      network admin (interfaces, routes)
 *     CAP_SYS_ADMIN      catch-all "everything else" (mounts,
 *                        namespaces, etc.) — the "new root"
 *     CAP_SYS_PTRACE     trace other processes
 *     CAP_SYS_TIME       set system clock
 *     ...and ~30 more
 *
 *   A process has FIVE capability sets:
 *     Permitted   — capabilities the process can use or add
 *     Effective   — capabilities currently in effect
 *     Inheritable — passed to children via exec
 *     Bounding    — hard limit on what can ever be Permitted
 *     Ambient     — passed to non-privileged exec'd programs
 *
 *   The rules:
 *     - Effective ⊆ Permitted (always)
 *     - Permitted can be raised only up to Bounding
 *     - A child's Permitted ⊆ parent's (Permitted ∪ Inheritable)
 *     - Bounding, once lowered, cannot be raised (by non-root)
 *     - Ambient is the modern (4.3+) way to pass capabilities
 *       through exec without setuid
 *
 *   For a container runtime, the standard practice is to
 *   START with root's full set and DROP everything except:
 *     CAP_CHOWN, CAP_DAC_OVERRIDE, CAP_FOWNER, CAP_FSETID,
 *     CAP_KILL, CAP_SETGID, CAP_SETUID, CAP_SETPCAP,
 *     CAP_NET_BIND_SERVICE, CAP_NET_RAW, CAP_SYS_CHROOT,
 *     CAP_MKNOD, CAP_AUDIT_WRITE, CAP_SETFCAP
 *   That's Docker's default capability set.
 *
 * Where capabilities matter:
 *
 *   - Docker's --cap-drop=ALL, --cap-add=SYS_ADMIN
 *   - systemd's CapabilityBoundingSet=
 *   - Kubernetes securityContext.capabilities
 *   - The ping binary on modern distros (CAP_NET_RAW via
 *     file capabilities, not setuid root)
 *   - sudo's fine-grained capability model
 *   - Every "privilege escalation" vulnerability, which
 *     often gains a capability rather than full root
 *
 * Usage:
 *   ./capabilities_demo               run all demos
 *   ./capabilities_demo list          list capabilities
 *   ./capabilities_demo drop <name>   drop a specific capability
 *
 * Skills practiced:
 *   - The capget / capset syscalls (via libcap)
 *   - The five capability sets and their semantics
 *   - Effective vs Permitted vs Bounding
 *   - Irrevocable privilege drops
 *   - File capabilities (getcap/setcap)
 *   - Comparing capabilities to setuid root
 *   - The "principle of least privilege" in practice
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/capability.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>

/* ---------- capability names ---------- */

/* Map capability numbers to names. There are 41 defined
 * capabilities in modern Linux (kernel 5.x). We list the
 * common ones; unknown caps get "CAP_UNKNOWN_N". */
static const char *cap_name(int cap)
{
    static const char *names[] = {
        "CAP_CHOWN", "CAP_DAC_OVERRIDE", "CAP_DAC_READ_SEARCH",
        "CAP_FOWNER", "CAP_FSETID", "CAP_KILL",
        "CAP_SETGID", "CAP_SETUID", "CAP_SETPCAP",
        "CAP_LINUX_IMMUTABLE", "CAP_NET_BIND_SERVICE", "CAP_NET_BROADCAST",
        "CAP_NET_ADMIN", "CAP_NET_RAW", "CAP_IPC_LOCK",
        "CAP_IPC_OWNER", "CAP_SYS_MODULE", "CAP_SYS_RAWIO",
        "CAP_SYS_CHROOT", "CAP_SYS_PTRACE", "CAP_SYS_PACCT",
        "CAP_SYS_ADMIN", "CAP_SYS_BOOT", "CAP_SYS_NICE",
        "CAP_SYS_RESOURCE", "CAP_SYS_TIME", "CAP_SYS_TTY_CONFIG",
        "CAP_MKNOD", "CAP_LEASE", "CAP_AUDIT_WRITE",
        "CAP_AUDIT_CONTROL", "CAP_SETFCAP", "CAP_MAC_OVERRIDE",
        "CAP_MAC_ADMIN", "CAP_SYSLOG", "CAP_WAKE_ALARM",
        "CAP_BLOCK_SUSPEND", "CAP_AUDIT_READ", "CAP_PERFMON",
        "CAP_BPF", "CAP_CHECKPOINT_RESTORE"
    };
    static char buf[32];
    if (cap >= 0 && cap < (int)(sizeof(names) / sizeof(names[0])))
        return names[cap];
    snprintf(buf, sizeof(buf), "CAP_UNKNOWN_%d", cap);
    return buf;
}

/* ---------- list capabilities ---------- */

static void list_one_set(cap_t caps, cap_flag_t flag, const char *label)
{
    cap_t current = cap_get_proc();
    if (!current) { perror("cap_get_proc"); return; }

    printf("  %-12s: ", label);

    int any = 0;
    for (int cap = 0; cap < 64; cap++)
    {
        cap_flag_value_t val;
        if (cap_get_flag(current, cap, flag, &val) == 0 &&
            val == CAP_SET)
        {
            if (any) printf(", ");
            printf("%s", cap_name(cap));
            any = 1;
        }
    }
    if (!any) printf("(none)");
    printf("\n");

    cap_free(current);
    (void)caps;
}

static void list_all(void)
{
    cap_t current = cap_get_proc();
    if (!current)
    {
        perror("cap_get_proc");
        return;
    }

    printf("Process %d (uid %d) capability sets:\n",
           (int)getpid(), (int)getuid());
    printf("\n");

    list_one_set(current, CAP_EFFECTIVE,   "Effective");
    list_one_set(current, CAP_PERMITTED,   "Permitted");
    list_one_set(current, CAP_INHERITABLE, "Inheritable");

    printf("  Bounding    : ");
    int any = 0;
    for (int cap = 0; cap < 64; cap++)
    {
        if (cap_get_bound(cap) == 1)
        {
            if (any) printf(", ");
            printf("%s", cap_name(cap));
            any = 1;
        }
    }
    if (!any) printf("(none)");
    printf("\n");

    printf("  Ambient     : ");
    any = 0;
    for (int cap = 0; cap < 64; cap++)
    {
        if (cap_get_ambient(cap) == 1)
        {
            if (any) printf(", ");
            printf("%s", cap_name(cap));
            any = 1;
        }
    }
    if (!any) printf("(none)");
    printf("\n");

    cap_free(current);
    printf("\n");
}

/* ---------- check a capability ---------- */

/* Return 1 if the given capability is in the Effective set. */
static int has_cap_effective(int cap)
{
    cap_t current = cap_get_proc();
    if (!current) return 0;

    cap_flag_value_t val = CAP_CLEAR;
    cap_get_flag(current, cap, CAP_EFFECTIVE, &val);
    cap_free(current);
    return val == CAP_SET;
}

/* Return 1 if the given capability is in the Permitted set. */
static int has_cap_permitted(int cap)
{
    cap_t current = cap_get_proc();
    if (!current) return 0;

    cap_flag_value_t val = CAP_CLEAR;
    cap_get_flag(current, cap, CAP_PERMITTED, &val);
    cap_free(current);
    return val == CAP_SET;
}

/* ---------- drop a capability ---------- */

/* Drop a capability from Effective, Permitted, and Inheritable
 * (and Ambient, if set). This is one-way: the capability
 * cannot be re-added without CAP_SETPCAP (which most processes
 * don't have after the drop). */
static int drop_cap(int cap)
{
    cap_t current = cap_get_proc();
    if (!current) return -1;

    cap_value_t cap_val = (cap_value_t)cap;
    cap_set_flag(current, CAP_EFFECTIVE,   1, &cap_val, CAP_CLEAR);
    cap_set_flag(current, CAP_PERMITTED,   1, &cap_val, CAP_CLEAR);
    cap_set_flag(current, CAP_INHERITABLE, 1, &cap_val, CAP_CLEAR);

    if (cap_set_proc(current) != 0)
    {
        perror("cap_set_proc");
        cap_free(current);
        return -1;
    }

    cap_free(current);

    /* Also clear from Ambient (requires CAP_SETPCAP, which we
     * may or may not have) */
    cap_reset_ambient();

    return 0;
}

/* ---------- demos ---------- */

/* Try to create a raw socket (needs CAP_NET_RAW). */
static int try_raw_socket(void)
{
    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd == -1) return -1;
    close(fd);
    return 0;
}

/* Try to bind to a privileged port (needs CAP_NET_BIND_SERVICE). */
static int try_bind_privileged(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) return -1;

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(80);   /* privileged port */

    int rc = bind(fd, (struct sockaddr *)&addr, sizeof(addr));
    close(fd);
    return rc;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_capget(void)
{
    printf("Test 1: cap_get_proc works\n");

    cap_t caps = cap_get_proc();
    check("cap_get_proc returns non-NULL", caps != NULL);

    if (caps)
    {
        char *text = cap_to_text(caps, NULL);
        check("cap_to_text produces a string", text != NULL);
        if (text) cap_free(text);
        cap_free(caps);
    }

    printf("\n");
}

static void test_effective_subset_permitted(void)
{
    printf("Test 2: Effective is a subset of Permitted\n");

    /* This is a Linux invariant: Effective ⊆ Permitted
     * always. Test for each capability. */
    int consistent = 1;
    cap_t caps = cap_get_proc();
    if (!caps) { check("cap_get_proc failed", 0); return; }

    for (int cap = 0; cap < 64; cap++)
    {
        cap_flag_value_t eff = CAP_CLEAR, perm = CAP_CLEAR;
        cap_get_flag(caps, cap, CAP_EFFECTIVE, &eff);
        cap_get_flag(caps, cap, CAP_PERMITTED, &perm);

        if (eff == CAP_SET && perm != CAP_SET)
        {
            consistent = 0;
            break;
        }
    }

    check("Effective ⊆ Permitted for all caps", consistent);
    cap_free(caps);
    printf("\n");
}

static void test_drop(void)
{
    printf("Test 3: drop a capability (in a child, so parent keeps it)\n");

    pid_t pid = fork();
    if (pid == -1)
    {
        perror("fork");
        return;
    }

    if (pid == 0)
    {
        /* Child: try to drop CAP_NET_RAW.
         * We only check if the drop succeeded and whether the
         * capability is now gone. Whether we HAD it to start
         * depends on how the test runs (root vs non-root). */

        int had_raw = has_cap_effective(CAP_NET_RAW);
        int drop_rc = drop_cap(CAP_NET_RAW);
        int now_has = has_cap_effective(CAP_NET_RAW);

        printf("    had CAP_NET_RAW:    %d\n", had_raw);
        printf("    drop_rc:            %d\n", drop_rc);
        printf("    after drop:         %d\n", now_has);

        /* After drop, we should not have CAP_NET_RAW. */
        if (now_has == 0)
            _exit(0);
        else
            _exit(1);
    }

    int status;
    waitpid(pid, &status, 0);
    check("dropped capability no longer in Effective",
          WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

static void test_irrevocable(void)
{
    printf("Test 4: dropped capability cannot be re-added\n");

    pid_t pid = fork();
    if (pid == -1) { perror("fork"); return; }

    if (pid == 0)
    {
        /* Drop CAP_NET_RAW */
        drop_cap(CAP_NET_RAW);

        /* Try to re-add it */
        cap_t caps = cap_get_proc();
        if (!caps) _exit(1);

        cap_value_t cap_val = CAP_NET_RAW;
        cap_set_flag(caps, CAP_EFFECTIVE,   1, &cap_val, CAP_SET);
        cap_set_flag(caps, CAP_PERMITTED,   1, &cap_val, CAP_SET);

        int rc = cap_set_proc(caps);
        cap_free(caps);

        /* Re-add should FAIL (EPERM) because CAP_NET_RAW is no
         * longer in Permitted, and we can't raise Permitted
         * beyond what it was. */
        if (rc == -1 && errno == EPERM)
            _exit(0);    /* expected */
        _exit(1);        /* unexpected: re-add succeeded */
    }

    int status;
    waitpid(pid, &status, 0);
    check("re-adding dropped capability fails with EPERM",
          WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

static void test_raw_socket(void)
{
    printf("Test 5: raw socket requires CAP_NET_RAW\n");

    pid_t pid = fork();
    if (pid == -1) { perror("fork"); return; }

    if (pid == 0)
    {
        /* Before drop: try raw socket. May or may not work
         * depending on privileges. */
        int before = try_raw_socket();

        /* Drop CAP_NET_RAW */
        drop_cap(CAP_NET_RAW);

        /* After drop: raw socket should fail with EPERM. */
        int after = try_raw_socket();
        int after_errno = errno;

        printf("    raw socket before drop: %s\n",
               before == 0 ? "OK" : "failed");
        printf("    raw socket after drop:  %s (errno=%d)\n",
               after == 0 ? "OK" : "failed", after_errno);

        if (after == -1 && after_errno == EPERM)
            _exit(0);    /* expected */
        _exit(1);
    }

    int status;
    waitpid(pid, &status, 0);
    check("raw socket fails with EPERM after dropping CAP_NET_RAW",
          WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "list") == 0)
    {
        list_all();
        return 0;
    }

    if (argc >= 3 && strcmp(argv[1], "drop") == 0)
    {
        /* Parse capability name "CAP_XXX" */
        int cap = -1;
        for (int i = 0; i < 64; i++)
        {
            const char *n = cap_name(i);
            if (strcmp(n, argv[2]) == 0) { cap = i; break; }
        }
        if (cap < 0)
        {
            fprintf(stderr, "Unknown capability: %s\n", argv[2]);
            return 1;
        }

        printf("Before drop:\n");
        list_all();

        if (drop_cap(cap) != 0)
        {
            fprintf(stderr, "Drop failed\n");
            return 1;
        }

        printf("After dropping %s:\n", argv[2]);
        list_all();
        return 0;
    }

    printf("====================================\n");
    printf("          CAPABILITIES              \n");
    printf("====================================\n\n");

    printf("Current user: %d (uid) / %d (euid)\n",
           (int)getuid(), (int)geteuid());
    printf("Running as root: %s\n\n",
           geteuid() == 0 ? "yes" : "no");

    printf("Current capabilities:\n");
    list_all();

    test_capget();
    test_effective_subset_permitted();
    test_drop();
    test_irrevocable();
    test_raw_socket();

    printf("All tests complete.\n");
    return 0;
}
