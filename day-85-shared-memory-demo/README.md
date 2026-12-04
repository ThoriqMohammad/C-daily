# Day 85 — shared_memory_demo

**Shared memory** is the fastest IPC mechanism: two processes map the same
physical pages, so a write in one is visible in the other with no copy and no
syscall per access.

This program demonstrates three things:

1. **Anonymous shared memory** between a parent and child (`mmap` + `fork`)
2. **Named shared memory** between independent processes (`shm_open`)
3. **A benchmark** comparing shared memory with a pipe for bulk data

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -D_DEFAULT_SOURCE -o shared_memory_demo shared_memory_demo.c
./shared_memory_demo
```

`-D_DEFAULT_SOURCE` is needed under `-std=c99` for `MAP_ANONYMOUS`, `usleep`
and `ftruncate`. On glibc older than 2.34, add `-lrt` for `shm_open`.

## What shared memory is

The kernel maps the same **physical pages** into two address spaces. Each
process has its own virtual address, but both resolve to the same memory:

```text
  Process A            Physical            Process B
  +--------+           memory              +--------+
  | 0x1000 | ------->  [ page ]  <-------  | 0x8000 |
  +--------+                               +--------+
```

Write to `0x1000` in A and B sees it at `0x8000`. Once the pages are mapped
(and faulted in), accesses are plain loads and stores: no `read()`, no
`write()`.

- **Speed:** pipes, sockets and message queues copy every byte through kernel
  buffers; shared memory does not copy between processes at all. For bulk
  data, expect several times the throughput of a pipe (the benchmark below
  measures it).
- **Tradeoff:** both processes touch the same bytes, so they must
  **synchronize**. See [Synchronization](#synchronization).

## Anonymous shared memory

The simplest form is `mmap(MAP_SHARED | MAP_ANONYMOUS)` *before* `fork()`. The
child inherits the mapping, so both processes see the same pages.

```c
int *shared = mmap(NULL, size, PROT_READ | PROT_WRITE,
                   MAP_SHARED | MAP_ANONYMOUS, -1, 0);
if (shared == MAP_FAILED) { perror("mmap"); exit(1); }
fork();
/* parent and child now share the region */
```

- No file, no name, no cleanup: the region is freed once every process has
  unmapped it or exited.
- Only **related** processes can share this way, because the sharing comes
  from `fork()` inheriting the mapping.
- This is the same `MAP_SHARED` flag as `mmap_demo` (Day 41), with `fork()`
  adding a second process.
- Real-world example: since 9.3, PostgreSQL's main shared memory
  (`shared_buffers`) is an anonymous shared mapping that the postmaster
  creates before forking its backends.

## Named shared memory

For unrelated processes (no common ancestor), use POSIX `shm_open()`:

```c
int fd = shm_open("/mysegment", O_CREAT | O_RDWR, 0600);
ftruncate(fd, size);
char *shared = mmap(NULL, size, PROT_READ | PROT_WRITE,
                    MAP_SHARED, fd, 0);
/* another process opens "/mysegment" by name and maps it the same way */
```

- On Linux the segment lives in `/dev/shm/` (a tmpfs), named after the string
  passed to `shm_open`. Any process with permission can open it.
- **Cleanup:** `shm_unlink` removes the name, and the memory is freed once all
  mappings are gone. If you forget to unlink, the segment **outlives the
  processes** and stays in `/dev/shm` until you delete it or reboot.
- PostgreSQL's *dynamic* shared memory uses this mechanism by default.

## The pipe comparison

`demo_pipe_comparison` moves the same 4 MB through a pipe. With Linux's default
64 KB pipe capacity, each 64 KB chunk costs:

- one `write()` syscall (kernel copies user buffer to pipe buffer)
- one `read()` syscall (kernel copies pipe buffer to user buffer)

That is 64 chunks x 2 syscalls = **128 syscalls** and **two copies of every
byte** (8 MB of copying for a 4 MB payload).

Shared memory needs no syscalls or inter-process copies after the initial
`mmap`; the only extra costs are the setup, page faults on first touch, and
the final `munmap`.

Typical results are 5-10x in favor of shared memory, depending on hardware.
Shared memory runs at roughly memory-bandwidth speed (10+ GB/s on a modern
desktop); pipes top out at a few GB/s. Run the benchmark on your own machine
for real numbers.

## Synchronization

The demos coordinate with `usleep(100000)` (100 ms). That is a hack: it assumes
the writer finishes before the reader looks, and under load the assumption
fails.

### Why a naive flag is not safe

```c
volatile int *flag = shared;
*flag = 0;
/* producer: */  write_data(); *flag = 1;
/* consumer: */  while (*flag == 0) { /* spin */ }  read_data();
```

This often appears to work on x86, but it is wrong:

- **It is a data race.** In C11 terms, `volatile` is not synchronization, so
  the behavior is undefined.
- **Compiler reordering.** Without `volatile` the compiler may hoist the load
  of `*flag` out of the loop. `volatile` stops that for the flag itself, but
  the compiler can still move *other* (non-volatile) accesses around it.
- **CPU reordering.** x86 is strongly ordered (only store-load reordering), so
  simple patterns often work. ARM is weakly ordered: the consumer can see the
  flag set while the data is still stale. You need acquire/release atomics or
  a barrier.
- **Multiple writers.** A single flag written by one side is fine; counters
  and locks need real atomic read-modify-write operations.
- **Spinning burns CPU.** Real code sleeps until the flag changes, using a
  futex (Linux's fast userspace mutex) or something built on one.

### Correct primitives

| Primitive            | Across processes?                                         | Notes |
|----------------------|-----------------------------------------------------------|-------|
| C11 atomics          | Yes, for lock-free types, if the atomic lives in the shared region | Fastest; spin-wait only |
| POSIX semaphores     | Yes: `sem_init(&s, 1, n)` in shared memory, or `sem_open`  | Blocks instead of spinning |
| `pthread` mutex/condvar | Yes, but only with `PTHREAD_PROCESS_SHARED` set, stored in shared memory | Add `PTHREAD_MUTEX_ROBUST` to survive an owner crashing |
| futex                | Yes (Linux-only syscall)                                  | What the others are built on; rarely used raw |
| `volatile` flag      | Not a synchronization primitive                           | Incorrect, avoid |

### Single producer, single consumer with C11 atomics

For a simple "data is ready" signal, release/acquire atomics are enough. The
flag must live **inside the shared region**; a plain `atomic_int flag` in each
process would just be two private copies.

```c
#include <stdatomic.h>

struct block {
    atomic_int ready;
    char data[4096];
};

struct block *blk = mmap(NULL, sizeof *blk, PROT_READ | PROT_WRITE,
                         MAP_SHARED | MAP_ANONYMOUS, -1, 0);
atomic_init(&blk->ready, 0);        /* before fork() */

/* producer */
write_data(blk->data);
atomic_store_explicit(&blk->ready, 1, memory_order_release);

/* consumer */
while (atomic_load_explicit(&blk->ready, memory_order_acquire) == 0) { }
read_data(blk->data);
```

The consumer's acquire load that sees `1` synchronizes with the producer's
release store, so every data write made before the store is visible after the
load. That is the property the naive flag lacks.

For anything more complex (locks, several writers, waiting on a condition),
use a semaphore or a process-shared mutex plus condition variable. This
program does not implement those; the sync section is a warning and a
pointer.

## What you can extend

- Replace the `usleep` coordination with a process-shared semaphore or a
  release/acquire flag
- A single-producer / single-consumer ring buffer in shared memory
- A process-shared robust mutex and condition variable
- A raw `futex` wait/wake wrapper
- `memfd_create` plus passing the file descriptor over a Unix socket
- System V shared memory (`shmget`) for comparison with the POSIX API
- A fairer benchmark: repeat runs, vary chunk size, report median and spread
