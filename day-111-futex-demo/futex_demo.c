/* futex_demo.c
 *
 * Step order (what this program does):
 *
 *   1. Explain futex: "fast userspace mutex". A futex is a
 *      32-bit integer in shared memory. Userspace does the
 *      fast path (atomic compare-and-swap) without any
 *      syscall. Only on contention (when the fast path
 *      fails) does it call the futex() syscall to sleep.
 *   2. Implement a minimal mutex using a futex:
 *      a. lock(): atomic compare-and-swap 0 -> 1. If it
 *         succeeds, we're done (fast path, no syscall).
 *         If it fails (contended), call futex(FUTEX_WAIT)
 *         to sleep until the holder wakes us.
 *      b. unlock(): atomic swap 1 -> 0. Then call
 *         futex(FUTEX_WAKE) to wake one waiter (if any).
 *   3. Demonstrate the mutex with:
 *      a. A parent and child process sharing a futex
 *         (via MAP_SHARED anonymous memory).
 *      b. A counter protected by the futex mutex, incremented
 *         by both processes. Without the mutex, the counter
 *         would race. With it, the total is deterministic.
 *   4. Verify:
 *      a. The counter reaches the expected total.
 *      b. Two processes can both acquire and release the
 *         mutex in turn.
 *      c. Without the mutex (a control run), the counter
 *         is likely wrong (race condition).
 *   5. Show the fast-path property: uncontended lock/unlock
 *      does zero syscalls (only atomic ops).
 *
 * What a futex is:
 *
 *   A futex (fast userspace mutex) is a Linux-specific
 *   primitive. It's a 32-bit integer in memory (shared
 *   between threads or processes), plus a set of syscalls
 *   to wait on or wake it.
 *
 *   The design is "optimistic": userspace does the common
 *   case (uncontended lock) with a single atomic
 *   compare-and-swap instruction, no syscall. Only when
 *   there's contention (the CAS fails because the lock is
 *   held) does userspace call the kernel to sleep.
 *
 *   This is why pthread mutexes on Linux are so fast for
 *   uncontended locks: they're just a futex with a CAS
 *   fast path. The kernel is only involved when threads
 *   actually need to wait.
 *
 *   The futex syscall:
 *
 *       int futex(int *uaddr, int futex_op, int val,
 *                 const struct timespec *timeout,
 *                 int *uaddr2, int val3);
 *
 *   Common ops:
 *     FUTEX_WAIT: if *uaddr == val, sleep until FUTEX_WAKE
 *                 or signal or timeout. Returns 0 on wake,
 *                 -1 with EAGAIN if *uaddr != val.
 *     FUTEX_WAKE: wake up to `val` waiters on *uaddr.
 *
 *   The "fast path" of a futex mutex:
 *
 *     lock():
 *       if atomic_cas(&futex, 0, 1) succeeds: return  // no syscall
 *       while atomic_cas(&futex, 0, 1) fails:
 *           futex(&futex, FUTEX_WAIT, 1, NULL);       // sleep
 *     unlock():
 *       atomic_store(&futex, 0);
 *       futex(&futex, FUTEX_WAKE, 1);                 // wake one
 *
 *   For an uncontended lock: one CAS, no syscall. For a
 *   contended lock: the waiter sleeps via futex(), the
 *   holder calls futex(WAKE) to wake it.
 *
 * What this implementation does NOT do:
 *   - Priority inheritance (PI futexes: FUTEX_LOCK_PI).
 *     Prevents priority inversion. Not implemented.
 *   - Robust futexes (FUTEX_ROBUST): handles the case
 *     where a thread dies while holding a lock. The
 *     kernel can clean up. Not implemented.
 *   - Timeouts (FUTEX_WAIT with a timeout). Not used
 *     (the demo sleeps indefinitely).
 *   - Multiple waiters (FUTEX_WAKE with count > 1).
 *     Not demonstrated; the demo wakes one.
 *   - The atomic CAS is done with GCC's __atomic
 *     builtins. A production implementation might use
 *     inline assembly for specific architectures.
 *   Each is a real extension; the core is the
 *   CAS-fail-then-futex pattern.
 *
 * Usage:
 *   ./futex_demo              run self-tests
 *   ./futex_demo test         same
 *
 * Skills practiced:
 *   - The futex() syscall (SYS_futex)
 *   - FUTEX_WAIT / FUTEX_WAKE semantics
 *   - Atomic compare-and-swap (__atomic_compare_exchange)
 *   - Shared memory (mmap MAP_SHARED | MAP_ANONYMOUS)
 *   - fork() with shared state
 *   - The "fast path" optimization (no syscall when
 *     uncontended)
 *   - Race condition demonstration (without mutex)
 *   - The difference between atomic ops and kernel
 *     synchronization
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <linux/futex.h>
#include <time.h>

/* ---------- futex syscall wrapper ---------- */

static int futex(uint32_t *uaddr, int futex_op, uint32_t val,
                 const struct timespec *timeout,
                 uint32_t *uaddr2, uint32_t val3)
{
    return (int)syscall(SYS_futex, uaddr, futex_op, val,
                        timeout, uaddr2, val3);
}

/* ---------- atomic helpers (GCC builtins) ---------- */

/* Atomic compare-and-swap: if *ptr == *expected, set *ptr = desired.
 * Returns 1 if the swap happened, 0 otherwise.
 * Note: __atomic_compare_exchange updates *expected on failure
 * (to the actual value). We don't use that here. */
static int atomic_cas(uint32_t *ptr, uint32_t expected, uint32_t desired)
{
    uint32_t exp = expected;
    return __atomic_compare_exchange_n(ptr, &exp, desired, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

/* Atomic store */
static void atomic_store(uint32_t *ptr, uint32_t val)
{
    __atomic_store_n(ptr, val, __ATOMIC_RELEASE);
}

/* Atomic load */
static uint32_t atomic_load(const uint32_t *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

/* ---------- futex mutex ---------- */

/* A mutex using a futex. The futex is a uint32_t:
 *   0 = unlocked
 *   1 = locked, no waiters
 *   2 = locked, possibly waiters (the "contended" state)
 *
 * The three states are a common optimization (from Drepper's
 * "Futexes Are Tricky"). State 2 tells the unlock path that
 * it needs to call FUTEX_WAKE (state 1 tells it nobody is
 * waiting, so it can skip the syscall). */
typedef struct
{
    uint32_t state;
} futex_mutex_t;

static void fmutex_init(futex_mutex_t *m)
{
    m->state = 0;
}

static void fmutex_lock(futex_mutex_t *m)
{
    uint32_t c = 0;

    /* Fast path: try to CAS 0 -> 1. If it works, we're done,
     * no syscall. */
    if (atomic_cas(&m->state, 0, 1))
        return;

    /* Slow path: the lock is held (state is 1 or 2). */
    if (c != 2)
    {
        /* Try to set state to 2 (contended). If CAS succeeds,
         * we're now the "owner" but the previous holder knows
         * there's a waiter (via state 2). If CAS fails, the
         * previous holder is still in the middle of unlocking. */
        c = atomic_load(&m->state);
        if (c != 0)
        {
            /* Set state to 2 if it was 1 */
            uint32_t expected = 1;
            __atomic_compare_exchange_n(&m->state, &expected, 2, 0,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
        }
    }

    /* Now sleep until the lock is free. Loop because we might
     * wake up but another thread grabbed the lock first. */
    for (;;)
    {
        /* If state is 0, try to acquire (CAS 0 -> 2, since we
         * might still have waiters). */
        c = atomic_load(&m->state);
        if (c == 0)
        {
            if (atomic_cas(&m->state, 0, 2))
                return;
        }

        /* Sleep until state changes. We pass expected value 2
         * (the contended state). If *state != 2, FUTEX_WAIT
         * returns EAGAIN immediately. */
        futex(&m->state, FUTEX_WAIT, 2, NULL, NULL, 0);
    }
}

static void fmutex_unlock(futex_mutex_t *m)
{
    /* Try to set state 1 (unlocked, no waiters). If it succeeds,
     * no waiters were present, so no futex call needed. */
    uint32_t c = 1;
    if (__atomic_compare_exchange_n(&m->state, &c, 0, 0,
                                    __ATOMIC_RELEASE, __ATOMIC_RELAXED))
        return;

    /* If state was 2 (contended), we need to wake waiters.
     * Set state to 0, then FUTEX_WAKE one. */
    atomic_store(&m->state, 0);
    futex(&m->state, FUTEX_WAKE, 1, NULL, NULL, 0);
}

/* ---------- shared counter (for race demo) ---------- */

typedef struct
{
    uint32_t counter;           /* non-atomic for race demo */
    futex_mutex_t mutex;        /* for synchronized demo */
} shared_t;

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_basic_mutex(void)
{
    printf("Test 1: basic lock/unlock (single process)\n");

    futex_mutex_t m;
    fmutex_init(&m);

    check("initial state is 0", atomic_load(&m.state) == 0);

    fmutex_lock(&m);
    check("locked state is 1 or 2",
          atomic_load(&m.state) == 1 || atomic_load(&m.state) == 2);

    fmutex_unlock(&m);
    check("unlocked state is 0", atomic_load(&m.state) == 0);

    /* Lock and unlock again */
    fmutex_lock(&m);
    fmutex_unlock(&m);
    check("second lock/unlock works", atomic_load(&m.state) == 0);

    printf("\n");
}

static void test_race_without_mutex(void)
{
    printf("Test 2: race condition WITHOUT mutex\n");

    /* Two processes both increment a shared counter 100,000 times.
     * Without synchronization, the counter will be wrong (some
     * increments lost). */
    shared_t *shared = mmap(NULL, sizeof(*shared),
                            PROT_READ | PROT_WRITE,
                            MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED)
    {
        perror("mmap");
        return;
    }
    memset(shared, 0, sizeof(*shared));

    const int n = 100000;

    pid_t pid = fork();
    if (pid == 0)
    {
        for (int i = 0; i < n; i++)
            shared->counter++;   /* race! */
        _exit(0);
    }

    for (int i = 0; i < n; i++)
        shared->counter++;       /* race! */

    waitpid(pid, NULL, 0);

    printf("  counter after both processes: %u (expected %d)\n",
           shared->counter, 2 * n);

    /* The counter will almost certainly be < 2n (lost updates).
     * We check that it's NOT exactly 2n to demonstrate the race. */
    check("counter is wrong (race condition occurred)",
          shared->counter != (uint32_t)(2 * n));

    munmap(shared, sizeof(*shared));
    printf("\n");
}

static void test_synchronized_with_mutex(void)
{
    printf("Test 3: synchronized WITH futex mutex\n");

    shared_t *shared = mmap(NULL, sizeof(*shared),
                            PROT_READ | PROT_WRITE,
                            MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED)
    {
        perror("mmap");
        return;
    }
    memset(shared, 0, sizeof(*shared));
    fmutex_init(&shared->mutex);

    const int n = 100000;

    pid_t pid = fork();
    if (pid == 0)
    {
        for (int i = 0; i < n; i++)
        {
            fmutex_lock(&shared->mutex);
            shared->counter++;
            fmutex_unlock(&shared->mutex);
        }
        _exit(0);
    }

    for (int i = 0; i < n; i++)
    {
        fmutex_lock(&shared->mutex);
        shared->counter++;
        fmutex_unlock(&shared->mutex);
    }

    waitpid(pid, NULL, 0);

    printf("  counter after both processes: %u (expected %d)\n",
           shared->counter, 2 * n);

    check("counter is exactly 200,000", shared->counter == (uint32_t)(2 * n));

    munmap(shared, sizeof(*shared));
    printf("\n");
}

static void test_fast_path(void)
{
    printf("Test 4: fast path (uncontended lock/unlock)\n");

    futex_mutex_t m;
    fmutex_init(&m);

    /* Measure 1M uncontended lock/unlock pairs. If the fast
     * path is working, there should be zero syscalls (all
     * atomic ops). If it were falling back to futex() every
     * time, it'd be 10-50x slower. */
    const int iters = 1000000;
    struct timespec t0, t1;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < iters; i++)
    {
        fmutex_lock(&m);
        fmutex_unlock(&m);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);

    double ns = (double)(t1.tv_sec - t0.tv_sec) * 1e9
              + (double)(t1.tv_nsec - t0.tv_nsec);
    double per_op = ns / iters;

    printf("  %d uncontended lock/unlock pairs: %.1f ns/pair\n",
           iters, per_op);

    /* Uncontended futex lock should be ~10-50 ns (a few atomic
     * ops). If it were doing syscalls every time, it'd be
     * 500-2000 ns. So < 100 ns indicates fast path works. */
    check("uncontended lock/unlock is fast (< 100 ns)",
          per_op < 100.0);

    printf("\n");
}

/* ---------- main ---------- */

int main(void)
{
    printf("====================================\n");
    printf("           FUTEX DEMO                \n");
    printf("====================================\n\n");

    test_basic_mutex();
    test_race_without_mutex();
    test_synchronized_with_mutex();
    test_fast_path();

    printf("All tests complete.\n");
    return 0;
}
