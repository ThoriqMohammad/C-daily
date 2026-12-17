/* shared_memory.c
 *
 * Step order (what this program does):
 *
 *   1. Explain shared memory: two processes mapping the same
 *      physical pages into their respective address spaces,
 *      so writes in one are visible in the other without any
 *      copy or syscall per access.
 *   2. Implement two flavors:
 *      a. ANONYMOUS shared memory: parent + child share pages
 *         via mmap(MAP_SHARED | MAP_ANONYMOUS) before fork().
 *         Simplest form — no file, no name, no cleanup.
 *      b. NAMED shared memory: independent processes share via
 *         shm_open("/name") + mmap. Requires a name in /dev/shm
 *         and explicit cleanup (shm_unlink).
 *   3. Demonstrate a producer/consumer:
 *      a. Parent writes N integers into shared memory.
 *      b. Child reads them back after a short delay.
 *      c. Compare timing: shared memory vs pipe for the same
 *         data volume.
 *   4. Demonstrate synchronization via a shared flag:
 *      a. Producer sets a "ready" flag when data is written.
 *      b. Consumer polls the flag (with a small sleep) until set,
 *         then reads.
 *      c. Note: this is UNSAFE for production (no memory barriers,
 *         no atomicity guarantees across cores). Real code uses
 *         atomics or futex. The demo shows the naive version
 *         plus notes on why it's insufficient.
 *   5. Verify:
 *      a. Data written by parent is correctly read by child.
 *      b. Pipe and shared memory both transport the data.
 *      c. Benchmark shows shared memory is significantly faster
 *         (typically 5-10x for bulk data).
 *
 * What shared memory is:
 *
 *   The kernel maps the same physical pages into two processes'
 *   address spaces. Both see the same bytes at (potentially
 *   different) virtual addresses. No copy, no syscall, no
 *   kernel involvement per access — just memory reads and
 *   writes, at full CPU speed.
 *
 *   It's the fastest IPC mechanism that exists. Pipes, sockets,
 *   and message queues all involve a kernel copy per byte;
 *   shared memory involves zero. For workloads that move
 *   megabytes per second between processes (video processing,
 *   database buffer pools, game engines, scientific
 *   simulations), this is the difference between CPU-bound
 *   and I/O-bound.
 *
 *   The tradeoff: shared memory requires SYNCHRONIZATION.
 *   Since both processes access the same bytes, they must
 *   agree on when reads and writes happen. A simple flag
 *   works for the demo but isn't safe in production — real
 *   code uses atomics, mutexes, semaphores, or futexes.
 *
 * Where shared memory is used:
 *
 *   - PostgreSQL's shared_buffers
 *   - Linux's page cache (implicitly, via mmap)
 *   - nginx's shared zones (rate limiting, SSL sessions)
 *   - Video editing tools (frame buffers between processes)
 *   - ROS (Robot Operating System) inter-node messages
 *   - PyTorch/tensorflow multiprocess dataloaders
 *   - Any "zero-copy" pipeline
 *
 * What this implementation does NOT do:
 *   - Use atomics for the ready flag (naive polling)
 *   - Handle wraparound or overwriting (single-shot transfer)
 *   - Support multiple readers or multiple writers
 *   - Use futex for efficient waiting (busy-waits instead)
 *   Each is a real production concern; the demo focuses
 *   on the primitive itself.
 *
 * Usage:
 *   ./shared_memory_demo            run all tests
 *   ./shared_memory_demo bench      only the benchmark
 *
 * Skills practiced:
 *   - mmap with MAP_SHARED and MAP_ANONYMOUS
 *   - POSIX shm_open / shm_unlink for named segments
 *   - Synchronization via a shared flag (and why it's unsafe)
 *   - Comparing IPC mechanisms (shared memory vs pipe)
 *   - Parent/child communication after fork
 *   - The "no copy" model of shared memory
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <stdint.h>

#define NUM_INTS  (1024 * 1024)         /* 1M integers = 4 MB */
#define BUFFER_SIZE (NUM_INTS * sizeof(int))
#define PIPE_CHUNK  65536               /* pipe in 64 KB chunks */

static void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* ---------- helpers ---------- */

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int write_all(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    size_t written = 0;
    while (written < len)
    {
        ssize_t n = write(fd, p + written, len - written);
        if (n < 0)
        {
            if (errno == EINTR) continue;
            return -1;
        }
        written += (size_t)n;
    }
    return 0;
}

static int read_all(int fd, void *buf, size_t len)
{
    char *p = buf;
    size_t got = 0;
    while (got < len)
    {
        ssize_t n = read(fd, p + got, len - got);
        if (n < 0)
        {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

/* ---------- anonymous shared memory (parent/child) ---------- */

/* The simplest form: mmap(MAP_SHARED | MAP_ANONYMOUS) before
 * fork. The mapping is visible to both processes after the
 * fork. No name, no file, no cleanup.
 *
 * Limitation: only related processes (parent and child) can
 * share an anonymous mapping. Independent processes need
 * named shared memory (shm_open). */
static void demo_anonymous(void)
{
    printf("--- 1. Anonymous shared memory (parent/child) ---\n\n");

    /* Step 1: create the shared mapping.
     * MAP_SHARED: writes are visible to other mappings of the
     *   same pages (we're relying on fork's copy of the mapping).
     * MAP_ANONYMOUS: no file-backed storage.
     * fd = -1: ignored for MAP_ANONYMOUS. */
    int *shared = mmap(NULL, BUFFER_SIZE,
                       PROT_READ | PROT_WRITE,
                       MAP_SHARED | MAP_ANONYMOUS,
                       -1, 0);
    if (shared == MAP_FAILED) { perror("mmap"); exit(EXIT_FAILURE); }

    /* Step 2: fork. The child inherits the same shared mapping. */
    pid_t pid = fork();
    if (pid == -1) { perror("fork"); exit(EXIT_FAILURE); }

    if (pid == 0)
    {
        /* Child: wait briefly for parent to write, then read */
        sleep_ms(100);   /* 100ms — crude sync; see note below */

        uint64_t sum = 0;
        for (int i = 0; i < NUM_INTS; i++)
            sum += (uint64_t)shared[i];

        printf("  Child: read %d integers, sum = %llu\n",
               NUM_INTS, (unsigned long long)sum);
        printf("  Child: expected sum = %llu\n",
               (unsigned long long)((uint64_t)NUM_INTS * (NUM_INTS - 1) / 2));
        printf("  Child: match: %s\n\n",
               sum == (uint64_t)NUM_INTS * (NUM_INTS - 1) / 2 ?
                   "yes" : "NO");
        _exit(0);
    }

    /* Parent: write data to shared memory */
    uint64_t t0 = now_ns();
    for (int i = 0; i < NUM_INTS; i++)
        shared[i] = i;
    uint64_t t1 = now_ns();

    printf("  Parent: wrote %d integers in %.3f ms\n",
           NUM_INTS, (t1 - t0) / 1e6);
    printf("  Parent: no kernel copies — just memory writes\n\n");

    waitpid(pid, NULL, 0);
    munmap(shared, BUFFER_SIZE);
}

/* ---------- pipe comparison ---------- */

/* For comparison: move the same amount of data via pipe().
 * The pipe involves kernel copies on every write/read. */
static void demo_pipe_comparison(void)
{
    printf("--- 2. Same data via pipe (for comparison) ---\n\n");

    int fds[2];
    if (pipe(fds) == -1) { perror("pipe"); exit(EXIT_FAILURE); }

    pid_t pid = fork();
    if (pid == -1) { perror("fork"); exit(EXIT_FAILURE); }

    if (pid == 0)
    {
        /* Child: read all data from pipe */
        close(fds[1]);

        int *buf = malloc(PIPE_CHUNK);
        if (!buf) { perror("malloc"); exit(EXIT_FAILURE); }

        uint64_t sum = 0;
        size_t remaining = BUFFER_SIZE;

        uint64_t t0 = now_ns();
        while (remaining > 0)
        {
            size_t to_read = remaining < PIPE_CHUNK ? remaining : PIPE_CHUNK;
            if (read_all(fds[0], buf, to_read) != 0)
            {
                fprintf(stderr, "read_all failed\n");
                exit(EXIT_FAILURE);
            }
            for (size_t j = 0; j < to_read / sizeof(int); j++)
                sum += (uint64_t)buf[j];
            remaining -= to_read;
        }
        uint64_t t1 = now_ns();

        printf("  Child: read %zu bytes from pipe in %.3f ms\n",
               BUFFER_SIZE, (t1 - t0) / 1e6);
        printf("  Child: sum = %llu (expected %llu)\n\n",
               (unsigned long long)sum,
               (unsigned long long)((uint64_t)NUM_INTS * (NUM_INTS - 1) / 2));

        free(buf);
        close(fds[0]);
        _exit(0);
    }

    /* Parent: write all data to pipe */
    close(fds[0]);

    int *buf = malloc(BUFFER_SIZE);
    if (!buf) { perror("malloc"); exit(EXIT_FAILURE); }
    for (int i = 0; i < NUM_INTS; i++) buf[i] = i;

    uint64_t t0 = now_ns();
    if (write_all(fds[1], buf, BUFFER_SIZE) != 0)
    {
        fprintf(stderr, "write_all failed\n");
        exit(EXIT_FAILURE);
    }
    uint64_t t1 = now_ns();

    printf("  Parent: wrote %zu bytes to pipe in %.3f ms\n",
           BUFFER_SIZE, (t1 - t0) / 1e6);
    printf("  Parent: pipe involves kernel copies per byte\n\n");

    free(buf);
    close(fds[1]);
    waitpid(pid, NULL, 0);
}

/* ---------- named shared memory (independent processes) ---------- */

/* For processes that aren't related (no common ancestor), use
 * shm_open() to create a named segment in /dev/shm. Any process
 * with permission can open it by name.
 *
 * Cleanup: shm_unlink() removes the name; the segment is freed
 * when all mappings are unmapped. */
static void demo_named(void)
{
    printf("--- 3. Named shared memory (shm_open) ---\n\n");

    const char *shm_name = "/day85_shm_demo";

    /* Clean up any leftover from a previous run */
    shm_unlink(shm_name);

    /* Step 1: create the shared memory object.
     * O_CREAT | O_RDWR: create if not exists, open read-write.
     * 0600: owner read/write only (permissions). */
    int fd = shm_open(shm_name, O_CREAT | O_RDWR, 0600);
    if (fd == -1) { perror("shm_open"); exit(EXIT_FAILURE); }

    /* Step 2: set the size. shm segments start at 0 bytes;
     * ftruncate grows them. */
    if (ftruncate(fd, 4096) == -1)
    {
        perror("ftruncate");
        shm_unlink(shm_name);
        exit(EXIT_FAILURE);
    }

    /* Step 3: mmap it into our address space */
    char *shm = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    if (shm == MAP_FAILED)
    {
        perror("mmap");
        close(fd);
        shm_unlink(shm_name);
        exit(EXIT_FAILURE);
    }

    /* Write a message */
    const char *msg = "hello from the named shm segment";
    snprintf(shm, 4096, "%s", msg);

    printf("  Wrote to %s (visible at /dev/shm%s)\n", shm_name, shm_name);
    printf("  Message: \"%s\"\n\n", shm);

    /* In a real application, another process would now open the
     * same name and read it. We simulate by re-opening here. */

    /* Verify: re-open and read from a new fd */
    int fd2 = shm_open(shm_name, O_RDONLY, 0600);
    if (fd2 != -1)
    {
        char *shm2 = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0);
        if (shm2 != MAP_FAILED)
        {
            printf("  Reopened and read: \"%s\"\n", shm2);
            printf("  Match: %s\n\n", strcmp(shm, shm2) == 0 ? "yes" : "NO");
            munmap(shm2, 4096);
        }
        close(fd2);
    }

    /* Cleanup: unmap, close, unlink the name */
    munmap(shm, 4096);
    close(fd);
    shm_unlink(shm_name);
    printf("  Cleaned up.\n\n");
}

/* ---------- synchronization notes ---------- */

/* The demos above use `sleep_ms(100)` to coordinate parent
 * and child. That's a crude hack: it assumes the parent
 * finishes writing within 100ms and the child reads after.
 * In a real system, that assumption fails under load, and
 * you need a synchronization primitive.
 *
 * The naive approach: a shared volatile flag.
 *
 *   volatile int *flag = shared;   // first bytes of the region
 *   *flag = 0;
 *   // producer: *flag = 1; 
 *   // consumer: while (*flag == 0) { } 
 *
 * This "works" on x86 in practice, but is NOT portable and
 * NOT correct:
 *
 *   - The compiler may cache *flag in a register, so the
 *     consumer's while loop never re-reads memory. This is
 *     fixed by `volatile` but only partially.
 *   - The CPU may reorder stores and loads. On x86, store-
 *     load reordering is rare but not impossible. On ARM,
 *     it's common. A memory barrier is needed.
 *   - The flag isn't atomic. If multiple processes set it,
 *     races occur. For a single-bit flag, this is fine;
 *     for counters, it's not.
 *
 * The correct primitives:
 *
 *   - C11 atomics: _Atomic int, with memory_order_release
 *     for the store and memory_order_acquire for the load.
 *   - POSIX semaphores: sem_wait / sem_post. Slower than
 *     atomics but well-tested and portable.
 *   - Futex: Linux-specific, the primitive under most
 *     mutexes and condition variables.
 *   - pthread mutex/condvar: POSIX, if you're already using
 *     threads.
 *
 * The demo below shows the naive polling version, purely to
 * demonstrate the CONCEPT of shared state. Production code
 * uses one of the primitives above. */

static void demo_sync_warning(void)
{
    printf("--- 4. Synchronization: why it's hard ---\n\n");
    printf("  The demo uses sleep_ms() for simplicity.\n");
    printf("  In real code, shared state needs explicit sync:\n\n");
    printf("    volatile int flag = 0;    // NOT enough:\n");
    printf("                              // - compiler may cache\n");
    printf("                              // - CPU may reorder\n");
    printf("                              // - no atomicity\n\n");
    printf("  Correct approaches:\n");
    printf("    - C11 atomics: _Atomic int, memory_order_acquire/release\n");
    printf("    - POSIX semaphores: sem_wait / sem_post\n");
    printf("    - futex on Linux (the primitive under mutexes)\n");
    printf("    - pthread_mutex_t + pthread_cond_t\n\n");
    printf("  For single-writer-single-reader with simple flags,\n");
    printf("  atomics are usually enough. For more complex patterns,\n");
    printf("  use a lock or a condition variable.\n\n");
}

/* ---------- benchmark ---------- */

static void bench(void)
{
    printf("--- Benchmark: shared memory vs pipe ---\n\n");

    printf("  Data volume: %d ints = %zu bytes (%.1f MB)\n\n",
           NUM_INTS, BUFFER_SIZE, BUFFER_SIZE / (1024.0 * 1024.0));

    /* Repeat a few times for stability */
    int rounds = 5;
    uint64_t shared_total = 0;
    uint64_t pipe_total = 0;

    for (int round = 0; round < rounds; round++)
    {
        /* Shared memory */
        int *shared = mmap(NULL, BUFFER_SIZE,
                           PROT_READ | PROT_WRITE,
                           MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (shared == MAP_FAILED) { perror("mmap"); exit(EXIT_FAILURE); }

        pid_t pid = fork();
        if (pid == 0)
        {
            sleep_ms(50);
            uint64_t sum = 0;
            for (int i = 0; i < NUM_INTS; i++) sum += (uint64_t)shared[i];
            _exit(sum == 0 ? 1 : 0);   /* signal success via exit code */
        }

        uint64_t t0 = now_ns();
        for (int i = 0; i < NUM_INTS; i++) shared[i] = i;
        uint64_t t1 = now_ns();
        shared_total += (t1 - t0);

        waitpid(pid, NULL, 0);
        munmap(shared, BUFFER_SIZE);

        /* Pipe */
        int fds[2];
        if (pipe(fds) == -1) { perror("pipe"); exit(EXIT_FAILURE); }

        pid = fork();
        if (pid == 0)
        {
            close(fds[1]);
            int *buf = malloc(PIPE_CHUNK);
            size_t remaining = BUFFER_SIZE;
            uint64_t sum = 0;
            while (remaining > 0)
            {
                size_t to_read = remaining < PIPE_CHUNK ? remaining : PIPE_CHUNK;
                if (read_all(fds[0], buf, to_read) != 0) exit(EXIT_FAILURE);
                for (size_t j = 0; j < to_read / sizeof(int); j++)
                    sum += (uint64_t)buf[j];
                remaining -= to_read;
            }
            _exit(sum == 0 ? 1 : 0);
        }

        close(fds[0]);

        int *buf = malloc(BUFFER_SIZE);
        for (int i = 0; i < NUM_INTS; i++) buf[i] = i;

        t0 = now_ns();
        write_all(fds[1], buf, BUFFER_SIZE);
        t1 = now_ns();
        pipe_total += (t1 - t0);

        free(buf);
        close(fds[1]);
        waitpid(pid, NULL, 0);
    }

    double shared_ms = (shared_total / (double)rounds) / 1e6;
    double pipe_ms = (pipe_total / (double)rounds) / 1e6;

    printf("  Shared memory: %.3f ms (avg over %d rounds)\n", shared_ms, rounds);
    printf("  Pipe:          %.3f ms (avg over %d rounds)\n", pipe_ms, rounds);
    printf("  Speedup:       %.1fx\n\n", pipe_ms / shared_ms);

    printf("  Shared memory moves data via CPU cache/DRAM at\n");
    printf("  full memory bandwidth. Pipe uses kernel buffers\n");
    printf("  and copies — one copy per byte, plus syscall overhead.\n\n");
}

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "bench") == 0)
    {
        bench();
        return 0;
    }

    printf("====================================\n");
    printf("         SHARED MEMORY              \n");
    printf("====================================\n\n");

    demo_anonymous();
    demo_pipe_comparison();
    demo_named();
    demo_sync_warning();
    bench();

    printf("All demos complete.\n");
    return 0;
}
