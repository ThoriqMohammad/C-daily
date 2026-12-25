# Day 106 — io_uring_demo

Linux's **io_uring**: async I/O via two shared-memory rings
(submission and completion). The successor to AIO and epoll
for high-concurrency I/O; used in libuv, tokio, nginx,
PostgreSQL, RocksDB, and many others. Kernel 5.1+.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o io_uring_demo io_uring_demo.c
./io_uring_demo           # run self-tests
./io_uring_demo info      # just probe kernel support
```

No extra flags or libraries. Requires kernel 5.1+ and a
process not blocked by seccomp from the `io_uring_setup`
syscall (some container runtimes block it by default).

## How it works

### The two-ring architecture

io_uring uses two **shared-memory rings** between user space
and the kernel:

```
┌──────────────────────┐        ┌──────────────────────┐
│  Submission Queue    │        │  Completion Queue    │
│  (userspace → kernel)│        │  (kernel → userspace)│
│                      │        │                      │
│  SQE SQE SQE ...     │        │  CQE CQE CQE ...     │
└──────────────────────┘        └──────────────────────┘
      (mmap'd from kernel)              (mmap'd from kernel)
```

- **SQ (Submission Queue):** userspace writes `io_uring_sqe`
  structures (one per operation) describing what to do:
  which fd, what opcode (READ/WRITE/NOP/FSYNC/...), what
  arguments.
- **CQ (Completion Queue):** kernel writes `io_uring_cqe`
  structures describing results (the return value, the
  `user_data` tag, optional flags).

Both rings are `mmap`'d into userspace. Reading/writing them
is just memory operations. The only syscall is
`io_uring_enter()` to notify the kernel (or wait for
completions).

### The rings' layout

Each ring buffer is a shared region containing:

- `head`: consumer index (kernel advances for CQ; userspace
  advances for... wait, no — for SQ, kernel is the
  consumer; for CQ, userspace is the consumer).
- `tail`: producer index.
- `ring_mask`: `ring_entries - 1` (for fast modulo).
- `ring_entries`: queue depth.
- `flags`: overflow/in-progress indicators.

For the SQ, userspace is the producer (writes SQEs,
advances `sq_tail`). Kernel is the consumer (reads SQEs,
advances `sq_head`). The gap `sq_tail - sq_head` tells
userspace how many SQEs are pending; if the gap equals
`sq_entries`, the SQ is full.

For the CQ, kernel is the producer (writes CQEs, advances
`cq_tail`). Userspace is the consumer (reads CQEs, advances
`cq_head`). Symmetric.

### The three syscalls

**`io_uring_setup(entries, &params)`** — create the ring.
Returns a file descriptor. `params` is filled with offsets
(where to `mmap` the SQ ring, CQ ring, and SQE array).
`entries` is the requested queue depth (rounded up to a
power of 2, capped by `RLIMIT_MEMLOCK`).

**`mmap(fd, offset)`** — three `mmap` calls map the SQ ring,
CQ ring, and SQE array into userspace. The offsets come from
`params.sq_off.array`, `params.cq_off.cqes`, etc.

**`io_uring_enter(fd, to_submit, min_complete, flags, ...)`**
— notify the kernel of `to_submit` new SQEs (advance the SQ
tail pointer); optionally wait for `min_complete` completions
(`IORING_ENTER_GETEVENTS` flag).

### A full operation

To do a READ:

1. Get an SQE: `sqe = uring_get_sqe(&u)`.
   - Checks SQ not full (`tail - head < sq_entries`).
   - Returns pointer to next free SQE.
2. Fill SQE:
   - `sqe->opcode = IORING_OP_READ`
   - `sqe->fd = fd`
   - `sqe->addr = (uintptr_t)buf`
   - `sqe->len = n`
   - `sqe->off = offset`
   - `sqe->user_data = tag` (arbitrary tag returned in CQE)
3. Advance SQ tail: `*sq_tail = tail + 1`.
4. Syscall: `io_uring_enter(fd, /*submit=*/1, /*wait=*/1, GETEVENTS, ...)`.
   Kernel consumes the SQE, executes the READ, writes a CQE
   with the result (bytes read, or -errno).
5. Peek CQE: `cqe = uring_peek_cqe(&u)`. Read `cqe->res`
   (the return value) and `cqe->user_data` (your tag).
6. Advance CQ head: `*cq_head = head + 1` (consume the
   completion).

### Batching

You don't have to `io_uring_enter` per op. Fill N SQEs,
advance tail by N, then one `io_uring_enter(fd, N, ...)`
submits all N in one syscall. The kernel processes them
sequentially (or in parallel, for parallel I/O).

This is one of io_uring's key performance features: **N ops
in 1 syscall**. For a server doing many small I/Os,
this amortizes the syscall overhead dramatically.

### Chaining (not implemented here)

io_uring supports chained ops: `IOSQE_IO_LINK` on SQE A means
"when A completes, start B". Used for:
- READ then WRITE (copy between fds)
- WRITE then FSYNC (write + flush)
- Multiple READs in sequence (streaming)

The demo doesn't demonstrate chaining directly, but the
API supports it via `sqe->flags |= IOSQE_IO_LINK`. If SQE A
completes with an error, B is skipped (cancelled); use
`IOSQE_IO_HARDLINK` to run B even on error.

### Why io_uring matters

Compared to alternatives:

| | Blocking | Epoll | AIO (old) | io_uring |
|---|---|---|---|---|
| Any fd? | yes | yes | no (O_DIRECT files only) | yes |
| Per-op syscall | 1 | 1 (read/write) | 1 (submit) | 0 (batched) |
| Completion-based | no | no (readiness) | yes | yes |
| Batch submit | no | no | yes | yes |
| Chaining | no | no | no | yes |

The "0 syscalls per op" claim: after submitting a batch via
`io_uring_enter`, the kernel processes SQEs and writes CQEs
without further syscalls. The userspace code just reads the
CQ ring. Completions are observed by checking the CQ tail
pointer — no syscall needed.

For a server with 1000 concurrent connections doing
reads/writes, this can mean the difference between
thousands of syscalls per second and a few dozen.

## Tests

The self-tests print `ok`/`FAIL`. There are 4 tests.

| Test | What it verifies |
|------|------------------|
| 1. NOP | Submit a NOP, get CQE with user_data intact and res=0 |
| 2. READ/WRITE | Write to a file, read it back, verify content |
| 3. Batch | Submit 4 NOPs in one `io_uring_enter`, receive 4 CQEs |
| 4. SQ full | Filling the SQ returns NULL from `get_sqe` at the right point |

Test 1 is the basic round trip: submit one op, wait for its
completion. If this fails, the ring setup (mmap, pointer
wiring) is wrong.

Test 2 is the real I/O test: a WRITE SQE with the file's
content, then a READ SQE reading it back. The CQE's `res`
field should equal the byte count. The read buffer should
match the written content.

Test 3 verifies batching: 4 SQEs submitted in a single
`io_uring_enter` (not 4 separate enters). The CQ should
have 4 completions.

Test 4 verifies the SQ-full detection: when the SQ is full,
`get_sqe` should return NULL, not overwrite existing SQEs.
This is a safety check; in practice, callers should submit
before filling the queue.

## Implementation notes

- **No liburing.** liburing is the standard user-space wrapper
  (a C library providing clean abstractions over the raw
  syscalls). It's not a hard dependency — the syscalls are
  the primitive — and the demo uses them directly. If you
  want the nicer API (`io_uring_queue_init`, `io_uring_prep_read`,
  `io_uring_submit`), you'd add liburing (a few hundred KB,
  available in most distros).

- **Requires kernel 5.1+.** io_uring was introduced in 5.1
  (May 2019). Older kernels return `ENOSYS` from
  `io_uring_setup`. Most modern distros have 5.4+ or
  later. If you're on an LTS kernel from before 5.1
  (e.g., Ubuntu 18.04 with 4.15), the demo won't run.

- **May be blocked by seccomp.** Some container runtimes
  (Docker with default seccomp profile on some versions,
  gVisor, etc.) block `io_uring_setup` for security
  reasons (io_uring has had some security issues in
  the past). If you see `EPERM`, that's why. The demo
  prints an explanatory message and skips the tests.

- **mmap sizes.** The SQ ring size depends on `params.sq_off.array`
  (the offset of the array within the ring buffer) plus
  `sq_entries * sizeof(unsigned)`. The CQ ring size is
  `params.cq_off.cqes` plus `cq_entries * sizeof(struct
  io_uring_cqe)`. The SQE array is `sq_entries * sizeof(struct
  io_uring_sqe)`. These come from `io_uring_setup`'s
  `params` output.

- **No `munmap` on destroy.** `uring_destroy` closes the
  ring fd but doesn't unmap the three regions. The process
  exit cleans up the mappings. For a long-running process
  that creates/destroys many rings, this would leak. A
  proper implementation would store the mmap sizes and
  `munmap` them in `destroy`. For the demo, it's fine.

- **`MAP_POPULATE` flag.** Used in the `mmap` calls to
  pre-fault the pages. Without it, the first access to
  the ring might page-fault. `MAP_POPULATE` avoids that
  at the cost of an initial mmap-time cost. For a ring
  created once and used many times, this is a wash —
  `MAP_POPULATE` is standard for io_uring.

- **The `pending_count` static variable.** In the demo,
  `pending_count` is a module-global. This is a hack:
  in a real program, you'd track submission per-ring,
  not globally. Multiple `uring_t` instances would
  share the same counter (bug). For a single-ring demo,
  it works. To fix: add `pending_count` to `uring_t`.

- **Single-threaded demo.** io_uring is often used in
  multi-threaded servers where multiple threads submit
  and consume concurrently. The SQ and CQ head/tail
  pointers have atomic access requirements. The demo
  is single-threaded so no atomics needed.

- **No `IOSQE_ASYNC` / `IOSQE_IO_LINK` demo.** The
  flags for forcing async execution or chaining are
  not exercised. A production use might use them, but
  for a simple demo the default flags (all zero)
  work.

- **O_DIRECT not used.** Some of io_uring's benefits
  (bypassing the page cache) are most visible with
  O_DIRECT. The demo uses regular files (buffered I/O)
  which works fine — io_uring handles buffered reads
  and writes too.

- **The READ op with `off=0`.** Reads from the beginning
  of the file. For sequential reads (e.g., streaming
  a large file), you'd submit multiple READ SQEs with
  different `off` values in one batch. The demo
  uses `off=0` for a small file.

- **No check for `io_uring_params` overflow.** The
  `params.sq_off` and `params.cq_off` fields have
  offsets for various ring-buffer components. A
  malformed `params` (impossible from a real kernel)
  would crash. Trust the kernel's output.

## What you can extend

- **liburing version**: use the standard wrapper
  (`io_uring_queue_init`, `io_uring_prep_read`,
  `io_uring_submit`, `io_uring_wait_cqe`). Much shorter
  code, slightly less educational.
- **Chaining (`IOSQE_IO_LINK`)**: submit WRITE then
  FSYNC, linked, so fsync starts only when write
  completes. One `io_uring_enter` submits both.
- **Registered buffers**: `io_uring_register(IORING_REGISTER_BUFFERS)`
  to pre-register the read/write buffers. The kernel
  avoids per-op buffer lookup, giving 10-30% speedup.
- **Registered files**: `io_uring_register(IORING_REGISTER_FILES)`
  to pre-register fds, avoiding per-op fd lookup. Similar
  speedup.
- **`IORING_SETUP_SQPOLL`**: kernel thread polls the SQ
  in the background, so userspace doesn't need to call
  `io_uring_enter` at all. Fastest path, requires
  root or CAP_SYS_ADMIN.
- **`IORING_SETUP_IOPOLL`**: busy-polling the device
  for completions. Lowers latency for NVMe. Requires
  O_DIRECT + block device.
- **Accept loop**: use io_uring with `IORING_OP_ACCEPT`
  for a server. Submit accept, when it completes submit
  another accept; meanwhile submit reads on accepted
  fds. All in one thread, batched.
- **Multishot ops**: `IORING_OP_ACCEPT_MULTI` accepts
  multiple connections with one SQE. Or
  `IORING_OP_READ_MULTISHOT` for repeated reads.
  (Newer kernels: 5.19+.)
- **Benchmark**: compare throughput of io_uring vs
  epoll for a simple echo server or file-copy workload.
  Both are legitimate; the crossover point varies.
- **Compare with `aio`** (the old AIO API): `io_setup`,
  `io_submit`, `io_getevents`. Useful for understanding
  why io_uring was needed.
- **The `io_uring` syscall wrapper library**: some
  distributions (older) don't have `SYS_io_uring_setup`
  defined in `<sys/syscall.h>`. If the compile fails
  with "SYS_io_uring_setup undeclared", you may need
  to define it manually:
  `#define SYS_io_uring_setup 425` (x86-64).

## Assumptions to verify

- **Kernel 5.1+.** io_uring was introduced in 5.1
  (Linux 5.1, May 2019). `io_uring_setup` returns
  `ENOSYS` on older kernels. The demo's `uring_probe`
  handles this gracefully.
- **Not blocked by seccomp.** Some container runtimes
  (Docker, Kubernetes) block `io_uring_setup` in their
  default seccomp profiles. If you see `EPERM`, that's
  why. The demo skips tests gracefully.
- **`<linux/io_uring.h>` header available.** This is the
  kernel header for io_uring structures and constants.
  Installed with the kernel headers. On some systems
  (older userspace, custom toolchains), it might be
  missing. In that case, you'd need to define the structs
  manually (from the kernel source).
- **`SYS_io_uring_setup` and `SYS_io_uring_enter` defined.**
  In `<sys/syscall.h>`, from glibc 2.30+. Older glibc
  might not define them. If you get "undeclared", you
  need to define the syscall numbers manually. On x86-64:
  `SYS_io_uring_setup = 425`, `SYS_io_uring_enter = 426`.
  On aarch64: `io_uring_setup = 425`, `io_uring_enter = 426`.
  (ARM64 also uses 425/426.)
- **The test file `/tmp/io_uring_demo_test.txt` is
  writable.** The demo creates, reads, and unlinks it.
  If `/tmp` isn't writable (unusual), the test fails.
- **`MAX_DEPTH` and struct sizes.** The demo uses
  `io_uring_params`, `io_uring_sqe`, `io_uring_cqe`
  from the kernel header. These have fixed sizes (64, 64,
  16 bytes respectively) and don't change across kernel
  versions (compatibility is preserved). The structs
  are forward-compatible: newer kernels may add fields
  at the end, but the leading fields are stable.
- **The demo doesn't handle cancellation.** Real io_uring
  usage involves cancellation (IORING_OP_ASYNC_CANCEL)
  for timeouts and shutdown. Not needed for a demo but
  required for production.
- **No concurrency / thread safety.** The demo is
  single-threaded. For multi-threaded use, the SQ
  and CQ head/tail pointers need atomic operations
  (or use `io_uring_submit` from a single thread).
  Not implemented.
- **No error handling for partial mmap failure.** If
  one of the three mmap calls fails after previous
  ones succeeded, the previous ones aren't unmapped
  (they'd be cleaned up at process exit). Minor leak
  for the demo, but a production impl would unmap.

## Commit message

```
Day 106: io_uring_demo — async I/O via SQ/CQ rings, kernel 5.1+
```
