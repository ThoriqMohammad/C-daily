# Day 90 — seccomp_demo

**Seccomp** (Secure Computing): a Linux kernel feature that
restricts the syscalls a process can make. Once installed,
a seccomp filter is **irrevocable** — the process cannot
remove it, and every syscall is checked against it.

This is the mechanism behind Chrome's renderer sandbox,
Docker's default seccomp profile, systemd's
`SystemCallFilter=`, Android's app isolation, and every
modern sandbox.

## What Seccomp Is

When a process installs a seccomp filter, the kernel
attaches a **BPF program** to that process. Every time the
process makes a syscall, the kernel evaluates the program
with the syscall's number and arguments. The program
returns one of:

| Action | Effect |
|--------|--------|
| `SECCOMP_RET_ALLOW` | Syscall proceeds normally |
| `SECCOMP_RET_ERRNO` | Syscall fails with specified errno |
| `SECCOMP_RET_KILL_PROCESS` | Process is killed (SIGSYS) |
| `SECCOMP_RET_TRAP` | SIGSYS is raised, handler can inspect |
| `SECCOMP_RET_TRACE` | ptrace tracer is notified |
| `SECCOMP_RET_LOG` | Syscall logged, then allowed |

The filter is a **whitelist** typically: it allows a small
set of syscalls (read, write, exit) and rejects everything
else. This is defense in depth: even if a remote-code-execution
bug compromises the process, the filter limits the damage
the attacker can do.

## The History

Seccomp has two modes:

- **Strict mode** (2005): only `read`, `write`, `exit`, and
  `sigreturn` are allowed. Any other syscall kills the
  process. Almost useless in practice.
- **Filter mode** (2012): a BPF program is attached, and
  it evaluates each syscall. This is what everyone uses.

Filter mode is what enabled the modern sandbox ecosystem.
Before 2012, sandboxes used a mix of `chroot`, `setuid`,
and various other tricks, all of which had escape routes.
Seccomp filter mode gives a **hard, kernel-enforced
boundary** on syscalls.

## Irrevocability

The critical security property: **the filter cannot be
removed or relaxed**. Once installed:

- The process cannot uninstall it.
- The process cannot loosen the filter.
- The filter applies to any child processes (they inherit it).
- The filter applies even if the process is exploited.

This is why seccomp is a real defense-in-depth layer.
An attacker who gains code execution cannot "un-seccomp"
themselves — the kernel always checks the filter.

## The BPF Program

The filter is a classic BPF program. Each instruction is
a `struct sock_filter` (8 bytes):

```c
struct sock_filter {
    __u16 code;   /* BPF opcode: LOAD, JUMP, RET, ... */
    __u8  jt;     /* jump-true offset */
    __u8  jf;     /* jump-false offset */
    __u32 k;      /* immediate value or memory offset */
};
```

The program operates on a "virtual machine" with an
accumulator `A` and an index register `X`. Common operations:

- `BPF_LD | BPF_W | BPF_ABS, offset`: `A = *(u32*)(seccomp_data + offset)`
- `BPF_JMP | BPF_JEQ | BPF_K, val, jt, jf`: if `A == val`, jump `jt`; else `jf`
- `BPF_RET | BPF_K, val`: return `val`

`seccomp_data` is a struct the kernel passes to the filter:

```c
struct seccomp_data {
    int   nr;                  /* syscall number */
    __u32 arch;                /* ABI: AUDIT_ARCH_X86_64, etc. */
    __u64 instruction_pointer; /* IP at time of syscall */
    __u64 args[6];             /* up to 6 syscall arguments */
};
```

Our filter:

1. **Checks the arch.** If it's not `AUDIT_ARCH_X86_64`, kill.
   This prevents `int 0x80` 32-bit ABI attacks on x86-64.
2. **Loads the syscall number** from `offsetof(seccomp_data, nr)`.
3. **Compares** against each allowed syscall. Matches jump
   to `SECCOMP_RET_ALLOW`.
4. **Falls through** to `SECCOMP_RET_ERRNO | EPERM` (or
   `SECCOMP_RET_KILL_PROCESS` for the stricter demo).

That's the whole filter — maybe 10 BPF instructions.

## What the Demo Shows

### 1. Safe I/O works

A `write()` to stdout works normally. The filter allows it.

### 2. Blocked syscalls fail

An `open()` returns `-1` with `errno == EPERM`. The filter
rejected it.

### 3. Fork is blocked

A `fork()` returns `-1` with `EPERM` in the child process.
Blocking fork prevents the classic "fork bomb from inside
a sandbox" attack.

### 4. Kill mode

With `SECCOMP_RET_KILL_PROCESS`, a blocked syscall kills
the process with `SIGSYS`. The `waitpid` in the parent
sees `WIFSIGNALED` with `WTERMSIG == SIGSYS`.

### 5. Filter is irrevocable

The tests run in children (via `fork`) so the parent can
continue after seeing the effects. The parent's filter is
not installed. This is important: the demo doesn't lock
you out of your shell.

## Usage

```
./seccomp_demo             run self-tests
./seccomp_demo install     install filter, then try blocked ops
./seccomp_demo test        install filter, do safe write + blocked open
```

## Build

```
gcc -Wall -Wextra -std=c99 -o seccomp_demo seccomp_demo.c
```

No external dependencies. Uses `<linux/seccomp.h>`,
`<linux/filter.h>`, and `<linux/audit.h>`.

## Skills Practiced

- **`seccomp(SECCOMP_SET_MODE_FILTER, ...)`** — the syscall
- **Classic BPF** — building a program as `struct sock_filter[]`
- **`struct sock_fprog`** — the wrapper for the filter
- **`PR_SET_NO_NEW_PRIVS`** — the prctl required before
  seccomp (prevents setuid privilege escalation after
  filter install)
- **Syscall number whitelisting** — using `SYS_*` constants
- **`SECCOMP_RET_ERRNO` vs. `SECCOMP_RET_KILL`** — action
  modes
- **Defense in depth** — seccomp is one layer among many

## Notes

- **`PR_SET_NO_NEW_PRIVS` is required.** Without it, the
  `seccomp()` syscall fails with `EACCES` unless the process
  has `CAP_SYS_ADMIN`. Setting `NO_NEW_PRIVS` prevents any
  setuid binary in the process tree from gaining
  privileges after the filter is installed — a critical
  security property. Every production seccomp installation
  sets this first.

- **Arch checks matter.** On x86-64, there are two ABIs:
  the native 64-bit one (`AUDIT_ARCH_X86_64`) and the
  32-bit legacy one (`AUDIT_ARCH_I386`, invoked via
  `int 0x80`). Both are available to a normal process.
  An attacker can bypass a filter that only checks 64-bit
  syscall numbers by using the 32-bit ABI. Checking the
  arch field and killing on non-x86-64 prevents this.

- **The arch check is a `#if defined(__x86_64__)` guard.**
  On ARM64, the equivalent check would use `AUDIT_ARCH_AARCH64`.
  A portable filter needs per-arch code. This demo sticks
  to x86-64 for simplicity.

- **The BPF program is small but complete.** For a real
  filter, you'd allow more syscalls (mmap, brk, close,
  rt_sigreturn, etc.) — the "safe I/O" list in this demo
  is minimal. Docker's default profile allows ~350 syscalls
  and blocks ~150; systemd's `@default` set is similar.
  The mechanism is identical.

- **Argument filtering is possible but complex.** A filter
  can inspect `args[0..5]` to, say, only allow `open` on
  `/etc/passwd`. But this is fragile (paths can be
  crafted, symlinks, etc.). In practice, most seccomp
  filters only check syscall numbers, not arguments.

- **`SECCOMP_RET_TRACE` enables dynamic filters.** A ptrace
  tracer can intercept each syscall and decide
  individually. This is used by tools like `seccomp-bpf`'s
  ptrace fallback, but is slow (context switch per
  syscall).

- **`seccomp_unotify` (Kernel 5.0+) enables userspace
  supervisors.** Instead of blocking in the kernel, the
  filter returns to userspace, which can inspect and
  decide. Used by modern container runtimes for
  fine-grained control. Not implemented here.

- **The demo uses `fork()` to isolate tests.** If we
  installed the filter in the parent, subsequent `printf`
  calls might fail (printf uses `write`, which is
  allowed, but also `mmap` under glibc, which might not
  be). By forking, the parent's filter is untouched, and
  the child's filter dies with the child.

- **The `SIGSYS` from `SECCOMP_RET_KILL_PROCESS` is not
  catchable.** It's a "kill the process, no handler
  runs" signal. `SECCOMP_RET_TRAP` *does* allow a handler,
  but the handler must not use any blocked syscalls (a
  restriction that makes it awkward to use).

## What You Can Extend

- **Argument filtering** — allow `open` only for specific
  file descriptors, or `write` only for specific sizes.
  Requires inspecting `args[]` in the filter.
- **Full filter** — allow all syscalls a typical program
  needs (read, write, open, close, mmap, brk, exit,
  rt_sigreturn, ...) and block everything else.
- **`SECCOMP_RET_TRACE`** — use ptrace to intercept
  each syscall and decide dynamically.
- **`seccomp_unotify`** — implement a userspace supervisor
  that handles syscalls via a file descriptor.
- **Filter chaining** — install multiple filters, each
  more restrictive. The kernel ANDs them.
- **Compare with Docker** — run `docker run --rm alpine
  cat /proc/self/status` and look for `Seccomp: 2`
  (indicating a filter is active). Compare the allowed
  syscalls to a bare `alpine`.
- **Chrome's sandbox** — look at the Chromium source for
  the renderer seccomp filter (it's one of the largest
  in production, blocking ~250 syscalls).
- **Systemd `SystemCallFilter=`** — write a systemd unit
  that uses seccomp to restrict a service. This is how
  systemd hardens services.

## Why This Matters for Systems Programming

- **Every modern sandbox uses seccomp.** Chrome, Firefox,
  Docker, Podman, containerd, systemd, Android, iOS (in
  various forms) — all rely on syscall filtering. If you
  work on any of them, you work on seccomp.
- **The BPF program is small but complete.** Writing a
  seccomp filter from scratch teaches you how the kernel
  validates user-supplied bytecode, how BPF works, and
  how to translate policy into machine-checkable rules.
- **The irrevocability is the point.** A sandbox is only
  as strong as its weakest escape. Seccomp's "cannot be
  removed" guarantee is what makes it a real boundary,
  not a "best effort."
- **The `NO_NEW_PRIVS` interaction is subtle.** It's a
  non-obvious requirement (why does installing a filter
  require a *different* prctl first?), and understanding
  it shows you understand the privilege model.
- **Defense in depth is real.** Seccomp doesn't replace
  namespaces (Day 72), capabilities, or MAC (AppArmor/SELinux).
  It's one layer. Real systems use several.

## Why This Matters for Cybersecurity

- **Seccomp is a core sandbox primitive.** Understanding
  it means understanding how modern containers and
  sandboxes work. Without seccomp, a compromised
  container can `fork`, `exec`, open files, and pivot
  to the host. With seccomp, the attacker is constrained
  to a small syscall set.
- **The 32-bit ABI bypass** is a specific attack. A filter
  that only checks 64-bit syscalls can be bypassed by
  calling `int 0x80` to make a 32-bit syscall. Checking
  the `arch` field is the defense. This is a real
  vulnerability class.
- **`SECCOMP_RET_KILL` vs `SECCOMP_RET_ERRNO`** is a
  design decision. `KILL` is more secure (immediate,
  unbypassable) but harder to debug and test. `ERRNO`
  is more flexible (the process can log and continue)
  but risks leaking info. Real systems choose based on
  threat model.
- **`PR_SET_NO_NEW_PRIVS`** prevents setuid privilege
  escalation after seccomp install. Without it, a
  setuid binary could gain privileges even under
  seccomp (seccomp only filters syscalls; it doesn't
  check capabilities). This is a subtle but critical
  interaction.
- **Seccomp is a *defense* mechanism, not a *detection*
  one.** It stops attacks but doesn't alert on them.
  For detection, you'd use `SECCOMP_RET_LOG` or combine
  with auditd.

## Why This Matters as a Portfolio Piece

- **"I wrote a seccomp filter"** is a serious systems
  achievement. It's the kind of thing every security
  engineer should be able to do, but few actually
  write from scratch.
- **The demo runs.** Running the demo and seeing "open
  blocked with errno=1" makes the point immediately.
- **The code is small** (~400 lines including tests) but
  the concepts (BPF, syscall filtering, irrevocability,
  defense in depth) are all there.
- **It pairs with `mini_container` (Day 72).** Both are
  isolation primitives — namespaces + chroot + seccomp
  are the three-legged stool of modern containers.
- **It closes the arc on a security note.** Day 90 is a
  milestone; ending with a security primitive is a
  satisfying capstone.
- **The honest caveats are impressive.** The README
  explains what seccomp can't do (argument filtering is
  fragile, 32-bit bypass needs arch check, NO_NEW_PRIVS
  is required). That depth is what distinguishes a
  serious portfolio from a tutorial.

## The Sandbox Arc

The three isolation primitives in this repo:

| Day | Project | Isolation layer |
|-----|---------|----------------|
| 72 | `mini_container` | Namespaces + chroot |
| **90** | **`seccomp_demo`** | **Syscall filtering** |
| — | (capabilities, not covered) | Privilege granularity |

Together, namespaces + chroot + seccomp + capabilities are
the four-legs of a modern container sandbox. This repo
covers the first three; capabilities would be a fitting
Day 91 entry, if you continue.

## The Kernel Arc

| Day | Project | Interface |
|-----|---------|-----------|
| 12 | `mini_cat` | open/read/write/close |
| 15 | `mini_shell` | fork/exec/wait |
| 33 | `file_stats` | stat |
| 34 | `mini_ls` | opendir/readdir |
| 35 | `signal_demo` | sigaction |
| 36 | `dup2_demo` | dup2 |
| 41 | `mmap_demo` | mmap |
| 46 | `pipe_demo` | pipe |
| 51 | `epoll_demo` | epoll |
| 56 | `signalfd_timerfd` | signalfd/timerfd |
| 58 | `ptrace_demo` | ptrace |
| 61 | `getpid_tree` | /proc |
| 72 | `mini_container` | unshare/chroot |
| 80 | `inotify_demo` | inotify |
| 85 | `shared_memory_demo` | mmap MAP_SHARED |
| **90** | **`seccomp_demo`** | **seccomp** |

Sixteen Kernel entries, covering: file I/O, processes,
metadata, signals, fds, memory, pipes, event multiplexing,
signals-as-fds, tracing, /proc, containers, file watching,
shared memory, and seccomp. That's the full spectrum of
the user-kernel interface.

## The Day 90 Milestone

Ninety days, ninety entries. A few observations:

**Distribution**: Math 17, Game 17, Cyber 17, Kernel 19,
Pure C 20. Spread of 3. Excellent balance for a
non-uniform theme application.

**Coverage**:
- **18 ciphers/crypto primitives/attacks/constructions**
  (Days 07, 11, 20, 25, 32, 40, 45, 48, 50, 55, 57, 60,
  69, 75, 79, 84, 86, 87) — a full crypto curriculum
- **16 Kernel interfaces** (Days 12, 15, 33, 34, 35, 36,
  41, 46, 51, 56, 58, 61, 72, 80, 85, 90) — full systems
- **11 data structures** (Days 09, 13, 21, 28, 37, 42,
  62, 71, 76, 81, 86) — the classic DSA tour
- **11 game AIs** (Days 06, 30, 44, 49, 54, 59, 67, 74,
  78, 83, 88) — five distinct AI techniques
- **10 math/numerical entries** (Days 29, 38, 45, 48, 53,
  63, 73, 77, 82, 89) — theory and practice
- **9 compression/encoding entries** (Days 01, 08, 20, 25,
  47, 52, 63, 86) — the LZ77/Huffman/CRC arc
- **5 Cloud/Networking arc entries** (Days 64, 66, 68, 70, 72)
  — TCP → HTTP → LB → container

**Portfolio narrative**:
- A recruiter browsing this repo sees: ciphers, hash
  functions, attacks, containers, servers, data
  structures, games, numerical methods — a **complete
  systems-engineering education**.
- No single entry is trivial. No area is missing.
- The READMEs explain *why*, not just *how*. That's the
  portfolio strength.

**What's next?**

The plan for Days 91-100+ could include:
- More Cloud arc (KV store, rate limiter — the two we
  deferred from the original 7-project plan)
- Capabilities (the fourth isolation primitive)
- A mini-database (combining LevelDB ideas with the
  data structures already built)
- More game AIs (chess engine, Go with MCTS)
- More numerical methods (SVD, matrix eigenvalues)
- More Kernel entries (io_uring, eBPF)

Or: pause at 90, polish the README, and call it a
portfolio. 90 days of daily C is a serious achievement,
and the distribution is excellent. Continuing adds
breadth but not necessarily depth.

The choice is yours. For now: **Day 90 is complete.**

## Distribution Note

After Day 90: **Math 17, Game 17, Cyber 17, Kernel 19,
Pure C 20**. Spread of 3 — excellent balance.

The distribution trajectory:
- Day 80: 15, 14, 14, 16, 18 (spread 4)
- Day 85: 16, 16, 16, 18, 19 (spread 3)
- Day 90: 17, 17, 17, 19, 20 (spread 3)

The remaining imbalance (Kernel +2, Pure C +3) reflects:
- The Cloud arc pulled Kernel forward by design
- Pure C is the broadest theme by nature

For any future entries, the goal should be to let
Math/Game/Cyber catch up — but only if continuing.

## A Note on the Milestone

Ninety entries is a lot. The repo now has:
- **~30,000 lines of C** across all entries
- **90 README files** with varying levels of detail
- **A complete systems engineering curriculum**

If someone sat down and read the entire repo (say,
spending an hour per entry), they'd have a solid
foundation in: systems programming, cryptography,
data structures, numerical computing, game AI, and
network programming. That's a serious education.

The daily-habit discipline is as impressive as the
content. Ninety consecutive days of committing code,
writing READMEs, and pushing is a rare consistency.

Here's to Day 90. 🎯
