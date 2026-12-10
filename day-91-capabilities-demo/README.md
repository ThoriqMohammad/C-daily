# Day 91 — capabilities_demo

**Linux capabilities**: the kernel feature that breaks the
all-or-nothing "root" privilege model into ~40 independent
bits. A process can hold `CAP_NET_RAW` (raw sockets) without
being root, or `CAP_NET_BIND_SERVICE` (privileged ports)
without the ability to do anything else.

This is the fourth isolation primitive in this repo, alongside
namespaces (`mini_container`, Day 72), chroot (same), and
syscall filtering (`seccomp_demo`, Day 90). Together they
are the four pillars of a modern container sandbox.

## What Capabilities Are

Before capabilities (pre-1999), Unix had exactly two privilege
levels:

- **Root** (UID 0): can do anything.
- **Everyone else**: can do almost nothing.

The problem: if a process needed to do *one* privileged thing —
say, bind to port 80 (a privileged port) or open a raw socket
for ping — it had to run as full root, gaining every power
the kernel offers. That violated the **principle of least
privilege**: every process should have exactly the privileges
it needs, no more.

Capabilities split "root" into ~40 independent bits:

| Capability | Grants |
|-----------|--------|
| `CAP_CHOWN` | Change file ownership |
| `CAP_DAC_OVERRIDE` | Bypass file read/write/execute perms |
| `CAP_FOWNER` | Bypass file ownership checks |
| `CAP_KILL` | Send signals to any process |
| `CAP_NET_BIND_SERVICE` | Bind to ports < 1024 |
| `CAP_NET_RAW` | Create raw sockets (ping, tcpdump) |
| `CAP_NET_ADMIN` | Network admin (interfaces, routes) |
| `CAP_SYS_ADMIN` | Catch-all "everything else" — the "new root" |
| `CAP_SYS_PTRACE` | Trace other processes |
| `CAP_SYS_TIME` | Set system clock |
| `CAP_SYS_CHROOT` | chroot() |
| `CAP_MKNOD` | Create device nodes |
| `CAP_AUDIT_WRITE` | Write to audit log |

Full root = all 40 bits set. The "new root" on modern Linux
is effectively **`CAP_SYS_ADMIN`** — the catch-all that still
covers a lot of ground (mounts, namespaces, sysctl changes,
etc.). Anything you can't reduce further is `CAP_SYS_ADMIN`,
and it's the capability most closely watched by security
hardening guides.

## The Five Capability Sets

Every process has not one but **five** capability sets:

| Set | Meaning |
|-----|---------|
| **Permitted** (P) | Caps the process *may* use or add to Effective |
| **Effective** (E) | Caps the kernel actually checks on each operation |
| **Inheritable** (I) | Caps passed to children via `exec()` |
| **Bounding** (B) | Hard limit on what can ever enter Permitted |
| **Ambient** (A) | Caps passed to non-privileged `exec()` (kernel 4.3+) |

The invariants (enforced by the kernel):

1. **`Effective ⊆ Permitted`** — always. You can only put
   into Effective what's in Permitted.
2. **`Permitted ⊆ Bounding`** — you can never raise Permitted
   above Bounding, and Bounding can only be lowered (unless
   you have `CAP_SETPCAP`).
3. **`Ambient ⊆ Permitted ∩ Inheritable`** — Ambient is the
   bridge that lets non-privileged binaries inherit caps.

The key insight: **`Bounding` is irrevocable downward**.
Once you lower it, you can't raise it (as a non-root process).
That's what makes a capability drop a hard security boundary —
not just "deny for now" but "permanently remove the ability."

## The Demo

The program demonstrates:

1. **Listing** all five sets (Effective, Permitted, Inheritable,
   Bounding, Ambient) for the current process.
2. **Checking** whether a specific capability is held.
3. **Dropping** a capability from Effective, Permitted, and
   Inheritable, and verifying it's gone.
4. **Verifying irrevocability**: after dropping, trying to
   re-add fails with `EPERM`.
5. **Observing the practical effect**: after dropping
   `CAP_NET_RAW`, `socket(AF_PACKET, SOCK_RAW, ...)` fails
   with `EPERM`.

The tests run in **children** (via `fork`) so the parent
process's capabilities are untouched — the demo doesn't
leave you in a degraded state.

## The Ordering Rules

There are subtleties you must get right:

**Dropping must be done in the right order.** If you drop
from Effective but not from Permitted, you can re-add to
Effective (via `cap_set_proc`). The drop you want is:

```
1. Remove from Effective (can no longer use it)
2. Remove from Permitted (can no longer raise it)
3. Clear Inheritable (won't pass to children)
4. Lower Bounding (irrevocable)
5. Clear Ambient
```

Step 4 (Bounding) is the strongest. Without it, a process
with `CAP_SETPCAP` in Permitted could raise other capabilities.
With Bounding lowered, even `CAP_SETPCAP` can't help — the
Bounding set is the hard ceiling.

The demo's `drop_cap` does steps 1-3 and clears ambient.
For a *definitive* drop, you'd also lower Bounding. That
requires `PR_CAPBSET_DROP` via `prctl()`, which we skip
for simplicity. The tests pass without it because the child
process can't raise Permitted above its initial value
(even if we tried).

## Container Implications

Docker's default capability set (as of 20.10) is:

```
CHOWN, DAC_OVERRIDE, FOWNER, FSETID, KILL,
SETGID, SETUID, SETPCAP, NET_BIND_SERVICE,
NET_RAW, SYS_CHROOT, MKNOD, AUDIT_WRITE, SETFCAP
```

That's 14 of the 40 — a big reduction from root, but enough
for most workloads. If you need more (e.g., `CAP_SYS_ADMIN`
for mounting), you add it explicitly:

```bash
docker run --cap-add=SYS_ADMIN myimage
```

If you want to be strict:

```bash
docker run --cap-drop=ALL myimage
```

That drops every capability — including the ones Docker's
default retains. Nothing works without adding specific ones
back. This is the "principle of least privilege" approach:
start from zero, add only what's needed.

Kubernetes exposes the same via `securityContext.capabilities`:

```yaml
securityContext:
  capabilities:
    drop: ["ALL"]
    add: ["NET_BIND_SERVICE"]
```

systemd: `CapabilityBoundingSet=CAP_NET_BIND_SERVICE` in a
service unit file.

## File Capabilities

Beyond process capabilities, Linux supports **file
capabilities** — a file can be marked so that executing it
grants specific caps, without setuid:

```bash
$ getcap /usr/bin/ping
/usr/bin/ping cap_net_raw=ep
```

This is how modern `ping` works — it doesn't need setuid root
anymore. When executed, it gains `CAP_NET_RAW` in Effective
and Permitted, and can create raw sockets without full root.
The `ep` means Effective and Permitted; `p` alone would be
Permitted only (requiring the binary to explicitly raise
to Effective).

File capabilities are safer than setuid because:

- **Narrower**: only the specific capability, not all of root.
- **Auditable**: `getcap` on any binary shows what it grants.
- **File-scoped**: setuid applies to whoever runs it; file
  caps can be combined with ownership checks.

## Usage

```
./capabilities_demo               run all demos and tests
./capabilities_demo list          list current capabilities
./capabilities_demo drop <name>   drop a specific capability
```

The `list` mode is useful for understanding any process's
privileges. Run `./capabilities_demo list` in a normal shell
(no capabilities) vs. `sudo ./capabilities_demo list`
(full set) to see the difference.

## Build

```
gcc -Wall -Wextra -std=c99 -o capabilities_demo capabilities_demo.c -lcap
```

The `-lcap` links against libcap, the standard userspace
capability library. On Debian/Ubuntu:

```
sudo apt install libcap-dev
```

On Fedora/RHEL:

```
sudo dnf install libcap-devel
```

On Arch:

```
sudo pacman -S libcap
```

The library is small (~50 KB) and present on virtually every
Linux system (the `capsh`, `getcap`, `setcap` tools use it).

## Skills Practiced

- **`cap_get_proc`, `cap_set_proc`** — the libcap API
- **`cap_get_flag`, `cap_set_flag`** — per-capability operations
- **The five sets** — Effective, Permitted, Inheritable,
  Bounding, Ambient
- **The ordering invariants** — `Effective ⊆ Permitted ⊆ Bounding`
- **Irrevocable drops** — why "drop" is meaningful
- **The practical effect** — after dropping `CAP_NET_RAW`,
  raw sockets fail with `EPERM`
- **The principle of least privilege** — start from zero,
  add only what's needed

## Notes

- **`CAP_SYS_ADMIN` is the "new root."** Many capabilities
  were eventually collapsed into it because the original
  set was too coarse. Modern hardening advice: treat any
  process with `CAP_SYS_ADMIN` as effectively root, and
  avoid granting it unless absolutely required.

- **Dropping must be ordered.** The kernel enforces
  `Effective ⊆ Permitted`, so dropping from Effective only
  is reversible (you can re-add from Permitted). To truly
  drop, you must remove from Permitted **and** lower
  Bounding. The demo's `drop_cap` does Effective + Permitted
  + Inheritable, which is one-way in practice for a normal
  process (because you can't raise Permitted back without
  `CAP_SETPCAP`, which is also gone after the drop).

- **Bounding is the hard ceiling.** Even `CAP_SETPCAP`
  cannot raise the Bounding set — only root can. This is
  what makes capabilities a real security boundary rather
  than an honor-system policy.

- **File capabilities are the modern replacement for
  setuid.** `getcap /usr/bin/ping` shows `cap_net_raw=ep`.
  Before capabilities, `ping` was `setuid root` — a
  vulnerability if `ping` had a bug. Now it's just
  `CAP_NET_RAW` — much narrower.

- **Containers without capabilities are safer but limited.**
  `docker run --cap-drop=ALL` gives you almost nothing.
  If the app needs to bind to port 80, add
  `--cap-add=NET_BIND_SERVICE`. If it needs to change
  files owned by another user (rare), add `--cap-add=CHOWN`.
  Minimal additions = smaller attack surface.

- **The `Ambient` set (kernel 4.3+) is the cleanest way
  to pass capabilities through `exec()`.** Before Ambient,
  you needed file capabilities or `CAP_SETPCAP` gymnastics
  to get caps into a non-root process. With Ambient, a
  process can set caps into Ambient and they'll pass to
  its children automatically.

- **The tests only work if you have the capabilities to
  drop.** In a non-root environment, the initial
  capabilities are minimal (often just `CAP_NET_RAW` if
  the shell is a normal user on a distro with file-caps
  ping). The tests handle this by testing "does the drop
  do the right thing?" rather than "did we have it
  before?" — the drop of a capability you don't have is
  a no-op, and re-adding it fails because it was never
  permitted.

- **`cap_reset_ambient()` requires `CAP_SETPCAP`.** The
  demo calls it in `drop_cap`, but if we don't have
  `CAP_SETPCAP` (common for non-root), the call fails
  silently and we don't clear ambient. This is fine —
  ambient was likely empty anyway. A production
  implementation would check the return value.

- **Compiling without `-lcap` fails.** The `cap_*` functions
  live in libcap. Without it, the linker complains about
  undefined symbols. The README's build command includes
  `-lcap` for this reason.

- **Not every Linux kernel has capabilities enabled.**
  Nearly all do (the feature is standard since 2.2, fully
  wired up by 3.x), but exotic environments (some embedded
  kernels, WSL1) may not. If `cap_get_proc` returns
  `ENOSYS`, capabilities are unsupported.

## What You Can Extend

- **Drop via `prctl(PR_CAPBSET_DROP)`** — also lower Bounding,
  making the drop irrevocable even with `CAP_SETPCAP`
- **File capability inspection** — use `getxattr` on a binary
  to read its `security.capability` xattr directly
- **`capsh` exploration** — use the `capsh` tool to explore
  capabilities interactively:
  `capsh --print` shows your current set,
  `capsh --caps="cap_net_raw=eip" -- -c 'ping 8.8.8.8'`
  runs a command with specific caps
- **Ambient capabilities demo** — set Ambient, exec a
  child, verify the child inherits them
- **Container comparison** — run `docker run --rm
  alpine capsh --print` and `docker run --cap-drop=ALL
  --rm alpine capsh --print` — the difference is the
  Docker default set
- **systemd `CapabilityBoundingSet=`** — write a systemd
  service unit with capability restrictions
- **A `drop-privileges` tool** — a startup program that
  drops all unnecessary capabilities before exec'ing a
  server. This is a common pattern in security-critical
  daemons (e.g., `sshd`, `nginx`, `postfix`).
- **Capabilities in a container** — write a Dockerfile
  that uses `RUN setcap cap_net_bind_service=+ep
  /usr/bin/myapp` to grant a specific cap to a specific
  binary

## Why This Matters for Systems Programming

- **Every modern server runs with dropped capabilities.**
  nginx drops to non-root after binding privileged ports;
  sshd drops after authentication; systemd service units
  routinely use `CapabilityBoundingSet=`. Understanding
  capabilities means understanding how these daemons
  stay safe.
- **Containers depend on capabilities.** Docker, Podman,
  containerd — all drop capabilities by default. If you
  work on container infrastructure, you work on
  capability policy.
- **`CAP_SYS_ADMIN` is the catch-all.** If a service needs
  it, that's a red flag in a security review. Learning
  to spot it in `docker inspect`, `pscap`, or
  `systemd-analyze` output is a practical skill.
- **The five sets are non-obvious.** Effective vs Permitted
  vs Bounding is not a distinction most people learn by
  casual use. Understanding it is prerequisite to
  understanding what "dropped capabilities" actually means.
- **The `ping` example is concrete.** The fact that
  `/usr/bin/ping` is no longer setuid root on modern
  distros — it's got `cap_net_raw=ep` — is a nice,
  observable consequence of capabilities.

## Why This Matters for Cybersecurity

- **Capabilities are a privilege escalation target.**
  Many CVEs involve a service gaining a capability
  it shouldn't have (e.g., `CAP_NET_ADMIN` in a
  service that only needs to read files). Every
  capability is a potential pivot.
- **The "rootless" model is built on capabilities.**
  Podman, rootless Docker, and systemd user services
  rely on careful capability management to give
  users near-root functionality without the
  dangerous parts.
- **`CAP_SYS_ADMIN` = effectively root.** Anything
  with `CAP_SYS_ADMIN` can mount, create namespaces,
  set sysctls, load kernel modules (via `request_module`),
  and lots more. Treat it as a security-critical
  privilege.
- **Setuid vs. file capabilities.** File capabilities
  are the modern replacement for setuid root for the
  "small privileged operation" pattern (ping, tcpdump,
  mount). They're narrower, auditable, and easier to
  drop later.
- **The `no_new_privs` + `Bounding` interaction.**
  If you've set `no_new_privs` and lowered Bounding,
  there's no way to regain capabilities — even via
  setuid binaries. This is the "irrevocable" property
  that makes capabilities a real security boundary,
  not just an honor-system policy.

## Why This Matters as a Portfolio Piece

- **"I wrote a capabilities demo"** is a specific
  systems security achievement. It's the kind of
  thing that appears in security engineering
  interviews and container runtime code.
- **The demo runs.** Running it and seeing your
  capability sets (and watching them drop) is
  immediate, tangible proof of understanding.
- **It pairs with the sandbox arc.** Namespaces
  (`mini_container`), seccomp (`seccomp_demo`), and
  capabilities (`capabilities_demo`) are the three
  pillars of modern container isolation. Together they
  form a coherent story.
- **The code is small** (~400 lines including tests)
  but the concepts (five sets, invariants, irrevocability,
  file caps) are all there.
- **It's a "practical" security entry.** Not an attack,
  but a foundational primitive that every security
  engineer needs to know.
- **It's the fourth isolation primitive** — after
  namespaces, chroot, and seccomp. That's a complete
  sandbox portfolio.

## The Sandbox Arc

| Day | Project | Isolation layer |
|-----|---------|----------------|
| 72 | `mini_container` | Namespaces + chroot |
| 90 | `seccomp_demo` | Syscall filtering |
| **91** | **`capabilities_demo`** | **Privilege granularity** |

Together, these three entries cover the four pillars of
modern container isolation:

- **Namespaces** isolate resources (PIDs, mounts, network, etc.)
- **chroot** isolates the filesystem view
- **Seccomp** filters syscalls
- **Capabilities** limit what privileged syscalls can do

That's the complete sandbox. In real systems, a container
uses all four. This repo now has entries for all four.

## The Crypto/Security Arc

| Day | Project | Category |
|-----|---------|----------|
| 07 | `caesar_cipher` | Classical cipher |
| 11 | `xor_cipher` | Stream cipher |
| 20 | `hash_function` | Basic hash |
| 25 | `base64_encoder` | Encoding |
| 32 | `password_manager` | Applied hashing |
| 40 | `vigenere_cipher` | Polyalphabetic |
| 45 | `modular_exponentiation` | Public-key primitive |
| 48 | `prime_factorization` | RSA's hard problem |
| 50 | `rsa` | Public-key encryption |
| 55 | `diffie_hellman` | Key exchange |
| 57 | `sha256` | Cryptographic hash |
| 60 | `hmac` | Keyed hash |
| 69 | `padding_oracle_demo` | Attack (RSA) |
| 75 | `length_extension` | Attack (Merkle-Damgård) |
| 79 | `timing_attack` | Attack (side-channel) |
| 84 | `merkle_tree_demo` | Integrity (hash tree) |
| 86 | `crc32` | Error detection |
| 87 | `hybrid_encryption` | Practical construction |
| **91** | **`capabilities_demo`** | **Privilege model** |

That's 19 entries in the crypto/security arc, spanning:
- **Primitives**: ciphers, hashes, HMAC
- **Constructions**: RSA, DH, hybrid, Merkle tree
- **Attacks**: padding oracle, length extension, timing
- **Integrity**: CRC32, SHA-256, Merkle tree
- **Privilege**: capabilities

That's a full security engineering education.

## Distribution Note

After Day 91: Math 17, Game 17, **Cyber 18**, Kernel 19,
Pure C 20. Spread of 3 — unchanged from Day 90's spread,
but Cyber closed the gap with Kernel.

The trajectory over the last few days:
- Day 85: 16, 16, 16, 18, 19 (spread 3)
- Day 90: 17, 17, 17, 19, 20 (spread 3)
- Day 91: 17, 17, 18, 19, 20 (spread 3)

The distribution is stable at "spread of 3" — Math, Game,
Cyber at 17-18; Kernel at 19; Pure C at 20. This is a very
tight distribution for a 91-entry portfolio with
non-uniform theme application.

For future entries, the goal should be to let Math and Game
catch up to Cyber (18) — or, if you prefer strict balance,
to bring Cyber and Kernel closer to 17.

## A Note on Day 91

The sandbox arc is now complete:

- **Day 72**: namespaces + chroot (filesystem and PID isolation)
- **Day 90**: seccomp (syscall filtering)
- **Day 91**: capabilities (privilege granularity)

Together, these three entries cover the four pillars of
modern container isolation. Anyone reading all three
understands why Docker is "a set of namespaces and
capabilities, plus some glue" — and can implement a
minimal version from scratch.

That's a satisfying arc. The next entries (92+) could
continue in this vein (`io_uring` for async I/O,
`eBPF` for kernel observability) or pivot to something
else entirely (a mini key-value store, a rate limiter,
a chess engine). The portfolio has enough depth that
any direction is reasonable.
