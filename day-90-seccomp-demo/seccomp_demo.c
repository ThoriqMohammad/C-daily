/* seccomp_demo.c
 *
 * Step order (what this program does):
 *
 *   1. Explain seccomp: a Linux kernel feature that lets a
 *      process install a BPF (Berkeley Packet Filter) program
 *      that filters syscalls. Once installed, every syscall
 *      the process makes is checked against the filter. If
 *      the filter rejects the syscall, the kernel takes a
 *      configured action (kill, return error, or trap).
 *   2. Build a BPF program that:
 *      a. Allows only read, write, exit, and exit_group.
 *      b. Returns EPERM (or kills) for everything else.
 *      c. Whitelists by syscall number.
 *   3. Install the filter with seccomp(SECCOMP_SET_MODE_FILTER).
 *   4. Verify:
 *      a. After installation, allowed syscalls work.
 *      b. After installation, blocked syscalls fail with
 *         EPERM (or kill the process).
 *   5. Demonstrate:
 *      a. A "safe" process that only does I/O — works fine.
 *      b. A "malicious" attempt to open a file — blocked.
 *      c. Optionally: SECCOMP_RET_KILL behavior.
 *   6. Compare with:
 *      a. AppArmor/SELinux (path-based, at LSM level)
 *      b. Chroot/namespaces (filesystem isolation)
 *      c. Capabilities (privilege granularity)
 *      Seccomp is orthogonal — it filters syscalls, not paths
 *      or privileges.
 *
 * What seccomp is:
 *
 *   Seccomp (Secure Computing) is a Linux kernel mechanism
 *   that restricts the syscalls a process can make. Once a
 *   seccomp filter is installed, the kernel evaluates the
 *   filter on EVERY syscall, and the filter's return value
 *   determines what happens:
 *
 *     SECCOMP_RET_ALLOW   - syscall proceeds normally
 *     SECCOMP_RET_ERRNO   - syscall fails with errno
 *     SECCOMP_RET_KILL    - process is killed (SIGSYS)
 *     SECCOMP_RET_TRAP    - SIGSYS is raised, handler can inspect
 *     SECCOMP_RET_TRACE   - tracer is notified (ptrace)
 *     SECCOMP_RET_LOG     - syscall is logged, then allowed
 *
 *   The filter is a BPF program — a sequence of classic BPF
 *   instructions (LOAD, JMP, RET) that inspects the syscall
 *   number and arguments, then returns an action.
 *
 *   Once installed, the filter is IRREVOCABLE:
 *     - Cannot be removed.
 *     - Cannot be relaxed.
 *     - Applies to the calling process AND all descendants
 *       (unless they're fork'd before the filter, but those
 *       would be a separate process).
 *
 *   The irrevocability is the point. A compromised process
 *   cannot escape the sandbox by un-installing the filter.
 *   This is why Chrome's renderer, Docker containers, and
 *   systemd services use seccomp as a defense-in-depth layer.
 *
 * History:
 *
 *   - seccomp (2005): only allowed "strict" mode (kill on
 *     any syscall except read/write/exit/sigreturn).
 *   - seccomp_filter (2012): BPF-based filter, arbitrary
 *     syscalls allowed/denied. This is what everyone uses.
 *   - Kernel 5.x+: seccomp is a standard security primitive.
 *
 * What this implementation does NOT do:
 *   - Architecture-specific syscall numbers (uses x86-64
 *     numbers; would need #ifdef for ARM, RISC-V, etc.)
 *   - Argument filtering (only checks syscall number, not
 *     arguments like file path or pointer)
 *   - Filter chaining (multiple filters, AND-combined)
 *   - SECCOMP_RET_TRACE (ptrace-based dynamic filtering)
 *   - SECCOMP_RET_KILL (returns EPERM instead, so the demo
 *     doesn't die)
 *   - Modern seccomp_unotify (userspace supervisor)
 *   Each is a real feature; the demo covers the core.
 *
 * Usage:
 *   ./seccomp_demo             run self-tests
 *   ./seccomp_demo install     install the filter, then exit
 *   ./seccomp_demo test        install the filter, try to open
 *                              a file (should fail with EPERM)
 *
 * Skills practiced:
 *   - The seccomp() syscall
 *   - Classic BPF programs (struct sock_filter, struct sock_fprog)
 *   - Syscall number whitelisting
 *   - EPERM vs. kill behavior
 *   - Defense in depth (seccomp is one layer)
 *   - The "irrevocable filter" property
 *   - The security model of syscall filtering
 */

#define _GNU_SOURCE

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>

#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/prctl.h>

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>

/* ---------- BPF filter program ---------- */

/* Classic BPF instructions for our filter. Each instruction is
 * 8 bytes (a struct sock_filter). The program checks the
 * syscall number (loaded from the seccomp_data structure) and
 * returns ALLOW or ERRNO accordingly.
 *
 * Layout:
 *   1. Load arch field (for ABI check).
 *   2. If not x86_64, kill (defense against 32-bit attacks).
 *   3. Load syscall number.
 *   4. Compare against each allowed syscall; if match, jump
 *      to ALLOW.
 *   5. If no match, fall through to ERRNO (or KILL).
 *
 * The filter's return values use the seccomp_data struct:
 *   - offsetof(struct seccomp_data, nr)   for the syscall number
 *   - offsetof(struct seccomp_data, arch) for the ABI
 *
 * SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA) returns EPERM
 * SECCOMP_RET_KILL_PROCESS kills the whole process
 * SECCOMP_RET_ALLOW lets the syscall proceed */

/* The allow-list: syscall numbers that survive. */
static const int allowed_syscalls[] = {
    SYS_read,
    SYS_write,
    SYS_exit,
    SYS_exit_group,
    /* Optional: allow close, brk, mmap for cleaner shutdown.
     * Not in our filter — a "safe" process should get by with
     * just these. */
};

#define NUM_ALLOWED (sizeof(allowed_syscalls) / sizeof(allowed_syscalls[0]))

/* Build a seccomp filter program as a C array of BPF instructions.
 *
 * This is a compile-time construction: we know the list of
 * allowed syscalls, so we emit the sequence once, at startup.
 *
 * For a general-purpose sandbox (like Docker's), the filter
 * allows ~300 syscalls and blocks ~150. Our toy filter allows
 * 4 and blocks everything else. The mechanism is identical. */
#define MAX_FILTER_INSNS 64
static struct sock_filter filter_prog[MAX_FILTER_INSNS];
static int filter_len = 0;

static void bpf_emit(struct sock_filter insn)
{
    filter_prog[filter_len++] = insn;
}

static void build_filter(int ret_kill)
{
    filter_len = 0;

    /* Step 1: check architecture. If not x86_64, kill the process.
     * This prevents 32-bit ABI attacks (e.g., int 0x80 on x86_64
     * uses a different syscall table). */
    #if defined(__x86_64__)
    bpf_emit((struct sock_filter) BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        (uint32_t)offsetof(struct seccomp_data, arch)));
    bpf_emit((struct sock_filter) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
        AUDIT_ARCH_X86_64, 1, 0));
    bpf_emit((struct sock_filter) BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_KILL_PROCESS));
    #endif

    /* Step 2: load syscall number */
    bpf_emit((struct sock_filter) BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        (uint32_t)offsetof(struct seccomp_data, nr)));

    /* Step 3: compare against each allowed syscall.
     * BPF_JUMP(jeq, val, jt, jf): if A == val, jump jt insns
     * forward; else jump jf insns. We want to jump to the ALLOW
     * return if matched, and fall through to the next comparison
     * if not.
     *
     * Strategy: for each allowed syscall, emit a jump to the
     * "allow" RETURN instruction (which is at the end). The
     * fallthrough is the next comparison.
     *
     * But BPF jumps are relative offsets (max 255 forward), so
     * we compute them iteratively. */

    int remaining = NUM_ALLOWED;
    for (size_t i = 0; i < NUM_ALLOWED; i++)
    {
        remaining--;
        /* If this is the last comparison, no fallthrough
         * (jump 0 forward on failure means "next instruction",
         * which is the ERRNO return). */
        bpf_emit((struct sock_filter) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
            (uint32_t)allowed_syscalls[i],
            (uint8_t)(remaining + 1),   /* jump to ALLOW (skip remaining comparisons + 1) */
            0));                        /* fall through to next check */
    }

    /* Step 4: default action (no syscall matched) */
    if (ret_kill)
        bpf_emit((struct sock_filter) BPF_STMT(BPF_RET | BPF_K,
            SECCOMP_RET_KILL_PROCESS));
    else
        bpf_emit((struct sock_filter) BPF_STMT(BPF_RET | BPF_K,
            SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));

    /* Step 5: allow return (destination for matched syscalls) */
    bpf_emit((struct sock_filter) BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ALLOW));
}

/* ---------- install the filter ---------- */

static int install_seccomp(int ret_kill)
{
    build_filter(ret_kill);

    struct sock_fprog prog = {
        .len = (unsigned short)filter_len,
        .filter = filter_prog,
    };

    /* PR_SET_NO_NEW_PRIVS is required before installing a
     * seccomp filter, unless the process has CAP_SYS_ADMIN.
     * It prevents setuid binaries from gaining privileges
     * after the filter is installed. Every modern seccomp
     * installation sets this. */
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == -1)
    {
        perror("prctl(PR_SET_NO_NEW_PRIVS)");
        return -1;
    }

    /* Install the filter. */
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == -1)
    {
        perror("seccomp");
        return -1;
    }

    return 0;
}

/* ---------- demos ---------- */

/* A "safe" operation: write to stdout and exit. This should
 * always work. */
static void demo_safe_io(void)
{
    printf("  Trying safe I/O (write)... ");
    fflush(stdout);
    const char *msg = "OK\n";
    write(STDOUT_FILENO, msg, 3);
    printf("  (this line appeared: the write succeeded)\n");
}

/* A "malicious" operation: open a file. With the filter installed,
 * this fails with EPERM (or kills the process if ret_kill). */
static void demo_blocked_open(void)
{
    printf("  Trying to open /etc/passwd... ");
    fflush(stdout);

    int fd = open("/etc/passwd", O_RDONLY);
    if (fd == -1)
    {
        printf("blocked with errno=%d (%s)\n", errno, strerror(errno));
    }
    else
    {
        printf("SUCCESS (fd=%d) — filter did not block open!\n", fd);
        close(fd);
    }
}

/* Another blocked syscall: fork. */
static void demo_blocked_fork(void)
{
    printf("  Trying to fork()... ");
    fflush(stdout);

    pid_t pid = fork();
    if (pid == -1)
    {
        printf("blocked with errno=%d (%s)\n", errno, strerror(errno));
    }
    else if (pid == 0)
    {
        /* Child: shouldn't reach here if fork was blocked */
        _exit(0);
    }
    else
    {
        printf("SUCCESS (child pid=%d) — filter did not block fork!\n", pid);
    }
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_filter_built(void)
{
    printf("Test 1: filter builds correctly\n");

    build_filter(0);   /* EPERM mode */
    check("filter has instructions", filter_len > 0);
    check("filter fits in MAX_FILTER_INSNS", filter_len <= MAX_FILTER_INSNS);
    printf("  Filter length: %d instructions\n", filter_len);

    printf("\n");
}

static void test_safe_before(void)
{
    printf("Test 2: safe I/O works (before filter install)\n");

    /* This test runs in a fork, so installing the filter in the
     * child doesn't affect the parent's ability to continue. */
    pid_t pid = fork();
    if (pid == 0)
    {
        demo_safe_io();
        _exit(0);
    }

    int status;
    waitpid(pid, &status, 0);
    check("child exited normally", WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

static void test_filter_installed(void)
{
    printf("Test 3: after installing filter, safe I/O still works,\n");
    printf("         but blocked syscalls fail with EPERM\n");

    pid_t pid = fork();
    if (pid == 0)
    {
        if (install_seccomp(0) != 0)
        {
            fprintf(stderr, "  filter install failed\n");
            _exit(1);
        }

        /* Safe I/O should still work */
        const char *msg = "  [child] write works after filter\n";
        write(STDOUT_FILENO, msg, strlen(msg));

        /* Blocked: open */
        int fd = open("/etc/passwd", O_RDONLY);
        if (fd == -1 && errno == EPERM)
        {
            const char *msg2 = "  [child] open blocked with EPERM\n";
            write(STDOUT_FILENO, msg2, strlen(msg2));
        }
        else
        {
            const char *msg2 = "  [child] open NOT blocked (bug)\n";
            write(STDOUT_FILENO, msg2, strlen(msg2));
            if (fd >= 0) close(fd);
            _exit(2);
        }

        _exit(0);
    }

    int status;
    waitpid(pid, &status, 0);
    check("filter installs and allows safe I/O, blocks open",
          WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

static void test_blocked_fork(void)
{
    printf("Test 4: fork is blocked by the filter\n");

    pid_t pid = fork();
    if (pid == 0)
    {
        if (install_seccomp(0) != 0) _exit(1);

        pid_t grandchild = fork();
        if (grandchild == -1 && errno == EPERM)
        {
            _exit(0);   /* expected */
        }
        _exit(2);   /* fork succeeded: bug */
    }

    int status;
    waitpid(pid, &status, 0);
    check("fork blocked with EPERM",
          WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("\n");
}

static void test_kill_mode(void)
{
    printf("Test 5: SECCOMP_RET_KILL kills the process\n");

    pid_t pid = fork();
    if (pid == 0)
    {
        if (install_seccomp(1) != 0) _exit(1);   /* kill mode */

        /* Try a blocked syscall: should die with SIGSYS */
        open("/etc/passwd", O_RDONLY);
        _exit(2);   /* should not reach here */
    }

    int status;
    waitpid(pid, &status, 0);
    check("process killed by SIGSYS",
          WIFSIGNALED(status) && WTERMSIG(status) == SIGSYS);
    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "install") == 0)
    {
        if (install_seccomp(0) != 0) return 1;
        printf("seccomp filter installed. Attempting blocked operations...\n");
        demo_blocked_open();
        demo_blocked_fork();
        printf("Exiting cleanly.\n");
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "test") == 0)
    {
        if (install_seccomp(0) != 0) return 1;
        printf("seccomp filter installed. Safe I/O: ");
        fflush(stdout);
        write(STDOUT_FILENO, "write works\n", 11);
        printf("Blocked open: ");
        fflush(stdout);
        int fd = open("/etc/passwd", O_RDONLY);
        if (fd == -1)
            printf("errno=%d\n", errno);
        else
        {
            printf("NOT BLOCKED\n");
            close(fd);
        }
        return 0;
    }

    printf("====================================\n");
    printf("           SECCOMP DEMO             \n");
    printf("====================================\n\n");

    test_filter_built();
    test_safe_before();
    test_filter_installed();
    test_blocked_fork();
    test_kill_mode();

    printf("All tests complete.\n");
    printf("\nRun with 'install' or 'test' to see the filter in action:\n");
    printf("  %s install    install filter, then try blocked ops\n", argv[0]);
    printf("  %s test       install filter, do one safe write + one blocked open\n", argv[0]);
    return 0;
}
