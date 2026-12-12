# Day 93 — xor_shred

A small file-shredding utility that overwrites a file's
contents with random data before deleting it. Demonstrates
the difference between `unlink()` (removes the directory
entry, leaves the data) and overwriting (actually destroys
the bytes in place).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o xor_shred xor_shred.c

./xor_shred <file>          # default 3 passes
./xor_shred <file> 7        # 7 passes
```

No extra flags or libraries needed. Compiles cleanly with
`-Wall -Wextra -std=c99`.

## How it works

1. `open(path, O_RDWR)` and `fstat` to get the file size.
2. For each pass: seek to byte 0, write `size` bytes of random
   data in 64 KB chunks, then `fsync` to force those writes
   to the underlying storage before the next pass.
3. `ftruncate(fd, 0)` to zero the file.
4. `unlink(path)` to remove the directory entry.

Randomness comes from `/dev/urandom`, with a deterministic
xorshift fallback if `/dev/urandom` is unavailable.

**Example:**

```
$ echo "secret" > /tmp/x
$ ls -l /tmp/x
-rw-r--r-- 1 user user 7 ... /tmp/x
$ ./xor_shred /tmp/x 3
$ ls /tmp/x
ls: cannot access '/tmp/x': No such file or directory
```

The data was overwritten three times with random bytes before
the directory entry was removed. In principle, forensic tools
can't recover the original contents from the data blocks
(see "Implementation notes" for why "in principle" is doing
a lot of work here).

## Tests

Run `./xor_shred` with no arguments to see usage, then create
a test file and check the following:

| Test | What it verifies |
|------|------------------|
| No args | Prints usage and exits 1 |
| Nonexistent file | `perror` message, exits 1 |
| Empty file | Deletes successfully without writing |
| Normal file | File is gone after run |
| Passes = 0 | Rejected with "Passes must be between 1 and 100" |
| Passes = 101 | Rejected |
| Passes = 1, 7 | Both work |
| Read-only file | `open` fails, exits 1 |

There is no automated test harness; each check is a manual
`./xor_shred` invocation. Verify by creating a test file with
known contents, running the tool, and confirming the file
no longer exists.

## Implementation notes

- **Not a secure shredder.** On modern filesystems (ext4,
  XFS, Btrfs, ZFS) and SSDs, overwriting the file's logical
  blocks does not necessarily overwrite the physical storage.
  Reasons include:
  - **Journalling** (ext4, XFS) may have copies of the old
    data in the journal.
  - **Copy-on-write** (Btrfs, ZFS) never overwrites in place
    — the write goes to new blocks and the old blocks stay
    until the next garbage collection.
  - **Snapshots** preserve old states indefinitely.
  - **SSD wear levelling** means the drive remaps physical
    blocks internally; writing to logical block N might
    physically write to block M, leaving the old data on
    block N.
  - **Backups** (and filesystem-level copies) may still have
    the data.

  For these reasons, tools like `shred(1)` are best-effort on
  modern storage. The only reliable way to destroy data on an
  SSD is to use the drive's secure-erase command (ATA
  `SECURITY ERASE`, NVMe `Format NVM`).

- **No argument injection.** The file path is passed to
  `open`/`unlink` directly. Shell metacharacters are not
  interpreted by this program (they're the shell's
  responsibility).

- **No symlink following.** `open` follows symlinks by
  default, so shredding a symlink actually shreds the target.
  A production tool would use `O_NOFOLLOW` or `lstat` to
  reject symlinks. This is left as an exercise.

- **Randomness source.** `/dev/urandom` is the standard Linux
  source. On non-Linux systems it may not exist; the code
  falls back to a deterministic xorshift, which is fine for
  a demo but not for security purposes.

- **`fsync` between passes.** Without `fsync`, the OS may
  coalesce writes across passes in the page cache, so the
  physical storage only sees the final pass. `fsync`
  forces durability per pass.

- **Errors after `ftruncate`.** If `ftruncate` succeeds but
  `unlink` fails (e.g., directory not writable), the file
  is zeroed but still present. That's a valid intermediate
  state; the caller can retry the `unlink`.

- **No progress output.** A production tool would print
  per-pass progress. This one is silent on success.

## What you can extend

- Add a `-v` flag for verbose per-pass output.
- Add a `-z` flag for a final zero pass (cosmetic on modern
  storage but requested by some compliance specs).
- Refuse symlinks with `lstat` + `O_NOFOLLOW`.
- Support directories (walk and shred each file).
- Add a "rename before unlink" step (some tools do this to
  hide the filename from casual inspection).
- Compare behavior on ext4 vs. tmpfs vs. Btrfs by reading the
  raw device with `dd` before and after.
- Integrate with `shred(1)` and `srm(1)` for comparison —
  observe that on SSD they all have the same fundamental
  limitation.

## Assumptions to verify

- **Linux or POSIX system.** `/dev/urandom`, `fsync`,
  `ftruncate`, and `unlink` are POSIX. Should work on any
  modern Unix.
- **The user has write permission on the file and the
  directory.** `open(path, O_RDWR)` requires write on the
  file; `unlink` requires write on the parent directory.
- **The filesystem is not journalling or copy-on-write** for
  the "overwrite destroys data" claim to hold. As noted in
  "Implementation notes," this is often false on modern
  systems.
- **`fsync` is supported.** Some virtual filesystems (tmpfs,
  procfs) may not support `fsync`. The code logs a warning
  and continues.
- **No SELinux/AppArmor restrictions** on writing to the
  target file or unlink from the target directory.

## Commit message

```
Day 93: xor_shred — overwrite-then-delete file shredding utility
```
