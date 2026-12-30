# Day 111 — futex_demo

**Futex** ("fast userspace mutex"): Linux's primitive for
sleeping when a lock is contended, without paying for a
syscall when it isn't. Implements a minimal mutex from
scratch, demonstrates a race condition without it, then shows
the synchronized version. The fast path (uncontended lock)
does **zero syscalls** — just atomic compare-and-swap.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o futex_demo futex_demo.c
./futex_demo
```

No extra flags or libraries. Requires Linux (futex is
Linux-specific).

## How it works

### The futex idea

A futex is a **32-bit integer in shared memory**. Userspace
does the common case (uncontended lock) with an **atomic
compare-and-swap** instruction — no syscall. Only when the
CAS fails (the lock is held by someone else) does userspace
call the `futex()` syscall to sleep.

This is why pthread mutexes on Linux are fast for
uncontended locks: they're just a futex with a CAS fast
path. The kernel is only involved when threads actually
need to wait.

### The three states (Drepper's optimization)

The demo uses the "three-state" futex (from Drepper's
*Futexes Are Tricky*):

| State | Meaning |
|-------|---------|
| `0` | unlocked |
| `1` | locked, no waiters |
| `2` | locked, possibly waiters |

State `2` tells the unlock path that it **needs to call
`FUTEX_WAKE`**. State `1` tells it nobody is waiting, so it
can skip the syscall entirely.

### The lock fast path

```c
if (atomic_cas(&m->state, 0, 1))
    return;   /* acquired, no syscall */
```

One atomic instruction. If the lock is free (state 0), we
set it to 1 and return. No kernel involvement.

### The lock slow path

If the CAS fails (lock held), we:

1. Set state to `2` (via CAS from `1` to `2`) to signal
   "there's a waiter."
2. Loop: check if state is 0 (lock free). If so, CAS 0→2
   (acquire, keep the waiter flag for the next unlock).
3. Otherwise call `futex(&state, FUTEX_WAIT, 2, ...)` to
   sleep until woken.

The `FUTEX_WAIT` call takes the expected value (`2`). If
`*state != 2` when the kernel checks, it returns `EAGAIN`
immediately (the lock state changed before we slept). The
loop handles this.

### The unlock path

```c
if (atomic_cas(&m->state, 1, 0))
    return;   /* no waiters, no syscall */

/* State was 2: wake a waiter */
atomic_store(&m->state, 0);
futex(&m->state, FUTEX_WAKE, 1, ...);
```

If state is `1` (no waiters), CAS to `0` and return — no
syscall. If state is `2` (waiters), set to `0` and call
`FUTEX_WAKE` to wake one.

### The race demo

**Without mutex:** two processes both increment
`shared->counter` 100,000 times. `counter++` is not atomic
(load, add, store). Both processes load the same value,
both add 1, both store — one increment is lost. The final
counter is almost always **less than** 200,000.

**With mutex:** the same loop, but each increment is wrapped
in `fmutex_lock` / `fmutex_unlock`. The counter is always
exactly **200,000**.

The demo prints both results, so you can see the race in
action.

### The fast-path benchmark

1,000,000 uncontended lock/unlock pairs. If the fast path
works (no syscalls), this takes **~10-50 ns per pair**.
If it were doing syscalls every time, it'd be
**500-2000 ns per pair**. The test checks `< 100 ns` to
confirm the fast path is active.

## Tests

The self-tests print `ok`/`FAIL`. There are 4 tests.

| Test | What it verifies |
|------|------------------|
| 1. Basic mutex | Lock/unlock works, state transitions 0→1→0 |
| 2. Race without mutex | Counter is wrong (< 200,000) due to lost updates |
| 3. Synchronized with mutex | Counter is exactly 200,000 |
| 4. Fast path | Uncontended lock/unlock is < 100 ns (no syscalls) |

Test 2 is the "negative control": it proves that without
synchronization, the race actually happens. Test 3 is the
"positive control": with the mutex, it doesn't. Together
they show the mutex is doing its job.

Test 4 is the "why futex" test: if the fast path weren't
working (e.g., if `futex_lock` always called the syscall),
the per-operation time would be 10-40x higher. The `< 100 ns`
threshold distinguishes the two cases.

## Implementation notes

- **The atomic operations use GCC's `__atomic` builtins.**
  `__atomic_compare_exchange_n` (CAS),
  `__atomic_store_n`, `__atomic_load_n`. These compile
  to the appropriate atomic instructions (`lock cmpxchg`
  on x86-64, `ldaxr/stlxr` on ARM). A production
  implementation might use inline assembly for exact
  control over memory ordering, but the builtins are
  portable and correct.

- **Memory ordering.** The CAS uses `__ATOMIC_ACQUIRE`
  for success and `__ATOMIC_RELAXED` for failure. The
  store uses `__ATOMIC_RELEASE`, the load `__ATOMIC_ACQUIRE`.
  This is the standard "acquire on lock, release on
  unlock" pattern. The acquire ensures subsequent
  reads/writes in the critical section see the writes
  that happened before the previous unlock (via release).
  Without this, the compiler/CPU could reorder memory
  accesses across the lock boundary.

- **The `FUTEX_WAIT` expected value is `2`.** The caller
  passes the value it expects to see. If `*state != 2`,
  the kernel returns `EAGAIN` (no sleep). This is
  important: between the caller checking `state == 2`
  and calling `futex(WAIT, 2)`, the holder might have
  unlocked (state 0) and a new thread might have locked
  (state 1). If we passed `1` or `0` as expected, we'd
  sleep and miss the wakeup. Passing `2` means "I only
  want to sleep if the state is still contended."

- **The futex syscall number is `SYS_futex`.** Defined
  in `<sys/syscall.h>` (via `<linux/futex.h>`). On
  x86-64 it's 202; on ARM64 it's 98. The syscall takes
  6 arguments (the `futex()` wrapper passes them through).
  The demo uses `syscall(SYS_futex, ...)` directly
  rather than `libc`'s `futex()` (which isn't universally
  available).

- **`FUTEX_WAIT` returns `EAGAIN` if `*uaddr != val`.**
  This is the "spurious wakeup" case. The lock loop
  handles it by re-checking state and re-trying CAS.
  Without this handling, the mutex could deadlock or
  spin.

- **`FUTEX_WAKE` with count `1`.** The demo wakes one
  waiter per unlock. If multiple waiters are sleeping,
  they'll wake in turn as the lock becomes available.
  A more sophisticated mutex might wake all waiters
  (thundering herd) or use `FUTEX_WAKE_OP` for
  atomic wake-and-modify.

- **The race demo uses `MAP_SHARED | MAP_ANONYMOUS`.**
  This creates a shared memory region visible to both
  parent and child (after `fork()`). The `shared_t`
  struct (counter + mutex) lives in this region. Both
  processes see the same memory.

- **`fork()` after `mmap()`.** The child inherits the
  mapping. `MAP_SHARED` means writes by one process are
  visible to the other. `MAP_PRIVATE` would give each
  process its own copy (copy-on-write), and the race
  demo would show counter = 100,000 (each process
  incrementing its own copy). The demo uses `MAP_SHARED`
  so the race actually happens.

- **The counter is `uint32_t` (non-atomic).** `counter++`
  compiles to `load; add; store`. Without synchronization,
  two processes can interleave these operations. The
  demo doesn't use `__atomic_fetch_add` for the counter
  (that would be atomic and race-free) — the point is
  to show the race.

- **`clock_gettime(CLOCK_MONOTONIC)` for the benchmark.**
  Monotonic time doesn't jump backward (unlike
  `CLOCK_REALTIME`). For measuring durations, always use
  monotonic. The demo computes ns/pair from the elapsed
  time.

- **The benchmark's `per_op < 100.0` threshold.** On a
  modern x86-64, uncontended futex lock/unlock is
  typically 10-30 ns (a few atomic ops + function call
  overhead). On slower hardware (ARM, embedded), it
  might be 50-80 ns. The 100 ns threshold is generous
  enough to pass on reasonable hardware, strict enough
  to catch "always calling syscall" (which would be
  500+ ns).

- **No `FUTEX_LOCK_PI` (priority inheritance).**
  Real-time systems need priority inheritance to prevent
  priority inversion. Not implemented. The demo's
  mutex is a "normal" futex.

- **No `FUTEX_ROBUST`.** If a thread dies while holding
  the lock, the mutex stays locked forever. Robust
  futexes let the kernel clean up on thread death.
  Not implemented.

- **The demo is single-threaded except for `fork()`.**
  It uses two processes (parent + child), not two
  threads. Futexes work for both. The `fork()` version
  is simpler to reason about for the race demo (no
  thread scheduling subtleties).

- **No timeout on `FUTEX_WAIT`.** The demo passes `NULL`
  for the timeout, meaning "sleep indefinitely until
  woken." A production mutex might have a timeout
  (try-lock with deadline). Not implemented.

## What you can extend

- **`pthread_mutex_t` comparison**: implement a
  pthread-style mutex and benchmark against the
  glibc one. Glibc's is also futex-based, so the
  performance should be similar.
- **Threads instead of processes**: use
  `pthread_create` with shared memory (or just
  globals) to demonstrate the same mutex with
  threads. The futex works identically.
- **Try-lock (`fmutex_trylock`)**: CAS 0→1; return 0
  on success, -1 on failure. No sleeping. Useful for
  "try, and if busy do something else" patterns.
- **Semaphore via futex**: a counting semaphore
  (N permits) with futex. Different state
  encoding (counter value, not 0/1/2).
- **Condition variable via futex**: a condvar has
  a sequence number (futex) and a mutex. Waiters
  sleep on the sequence; signal increments it and
  wakes. More complex than a mutex.
- **Reader-writer lock via futex**: multiple readers
  or one writer. State encoding is more involved
  (reader count + writer flag).
- **Priority inheritance**: implement `FUTEX_LOCK_PI`
  (the kernel handles priority boosting). Useful
  for real-time scheduling.
- **Robust mutex**: use `FUTEX_ROBUST` to handle
  thread death. The kernel cleans up the mutex
  when the owner dies.
- **Benchmark with contention**: spawn 4-8
  processes all contending for the same mutex,
  measure throughput. Shows the slow path in
  action.
- **`FUTEX_WAKE_OP`**: atomic wake + modify
  operation. Used in some high-performance
  mutexes (e.g., glibc's `lll_lock`).
- **Compare with `pthread_mutex`**: time
  uncontended and contended cases. Should be
  similar (glibc's mutex is futex-based).
- **Use `getrandom` for the race demo's timing**:
  vary the number of iterations and observe how
  the race's severity changes. With fewer
  iterations, the race is less likely to manifest.
- **The `atomic_cas` helper's memory ordering.**
  The demo uses `__ATOMIC_ACQUIRE` on success. For
  a lock, acquire is correct (we want to see the
  previous holder's writes). On failure,
  `__ATOMIC_RELAXED` is fine (we're just going to
  retry or sleep). This is standard.

## Assumptions to verify

- **Linux only.** `futex` is Linux-specific. The
  `SYS_futex` syscall, `<linux/futex.h>`, and
  `FUTEX_WAIT`/`FUTEX_WAKE` constants are Linux
  headers. The demo won't compile on macOS, BSD,
  or Windows.

- **GCC or Clang for `__atomic` builtins.** The
  `__atomic_compare_exchange_n`, `__atomic_store_n`,
  `__atomic_load_n` builtins are GCC/Clang
  extensions. MSVC has different intrinsics
  (`_InterlockedCompareExchange`). The demo assumes
  GCC/Clang.

- **`fork()` works with shared memory.** The race
  demo uses `fork()` + `MAP_SHARED | MAP_ANONYMOUS`.
  This is standard POSIX. Some restricted
  environments (seccomp) might block `fork` or
  `mmap`. If `fork()` fails, the demo's race
  results would be wrong (only one process
  incrementing).

- **The race condition actually occurs.** On a
  single-core system, the race might not happen
  (the scheduler might not preempt between load
  and store). On multi-core, it almost always
  happens. If the race demo's counter equals
  200,000 (no race), the system might be
  single-core or the scheduler is being
  unusually cooperative. The test would fail
  (checking `counter != 200000`). This is a
  known limitation of race demos: they're
  probabilistic. On most modern multi-core
  systems, the race happens reliably.

- **The fast-path benchmark's timing.** The
  `< 100 ns` threshold assumes a modern CPU
  (x86-64 or ARM64). On very slow hardware
  (embedded, or heavily loaded), uncontended
  lock/unlock might exceed 100 ns due to
  function call overhead, cache misses, or
  CPU throttling. If the test fails, check the
  actual ns/pair printed — if it's 100-150 ns
  on a slow machine, that's still fast path
  (no syscalls), just slow hardware. The
  threshold could be relaxed.

- **`SYS_futex` syscall number.** The demo uses
  `syscall(SYS_futex, ...)`. The `SYS_futex`
  constant is defined in `<sys/syscall.h>`
  (via `<linux/futex.h>`). On some older
  systems or non-standard libc, it might not
  be defined. If the compile fails with
  "SYS_futex undeclared", you'd need to define
  it manually (202 on x86-64, 98 on ARM64).

- **The `futex()` wrapper's 6-argument signature.**
  The raw syscall takes 6 arguments: `uaddr`,
  `futex_op`, `val`, `timeout`, `uaddr2`, `val3`.
  The demo's wrapper passes all 6. For `WAIT`
  and `WAKE`, only the first 3 are used;
  the rest are NULL/0. Some older kernels
  might have different signatures, but the
  syscall interface is stable.

- **No performance claims beyond the fast-path
  benchmark.** The README says "~10-50 ns per
  uncontended lock/unlock" (approximate) and
  "500-2000 ns if syscall every time"
  (approximate). No exact numbers are
  claimed; the benchmark's output varies by
  hardware.

- **`uint32_t` for the futex state.** Futexes
  require a 32-bit aligned integer. `uint32_t`
  is 32 bits on all modern platforms (Linux
  x86-64, ARM64). The demo assumes this.
  `int` would also work (32-bit on Linux),
  but `uint32_t` is explicit.

## Commit message

```
Day 111: futex_demo — fast userspace mutex, CAS fast path, FUTEX_WAIT/WAKE
```
