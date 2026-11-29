# Day 80 — inotify_demo

A file system watcher built on **inotify**, the Linux
subsystem that reports file changes as events. No polling,
no polling interval — the kernel pushes events to a
file descriptor when things change.

## What inotify Is

`inotify` is a Linux kernel subsystem that watches for file
system events. A program can ask the kernel: "notify me when
this file is modified, or when any file is created in this
directory, or when it's deleted." The kernel responds by
making a file descriptor readable with event records.

Unlike polling (checking every N seconds for changes),
inotify is event-driven. There's minimal latency and no CPU
wasted on unchanged files. The kernel queues events, the
program reads them, done.

Common uses:

| Program | What it watches for |
|---------|---------------------|
| `tail -f` | file appends |
| IDEs (VS Code, JetBrains) | source file changes |
| Build tools (`cargo-watch`, `watchexec`, `entr`) | file rebuild triggers |
| Backup tools | file changes to back up |
| Sync tools (Dropbox, Syncthing) | two-way file replication |
| Docker `bind` mounts | config file changes |
| Every file-watching library in every language | the underlying mechanism |

## The API: Three Calls

Everything in inotify is three calls plus a `read`:

```c
int fd = inotify_init1(IN_CLOEXEC);                    // create
int wd = inotify_add_watch(fd, path, mask);            // add watch
ssize_t n = read(fd, buf, sizeof buf);                 // events
inotify_rm_watch(fd, wd);                              // remove
```

That's it. `inotify_init1` returns a file descriptor.
`inotify_add_watch` registers interest in a path with a
bitmask of events. `read` blocks until events are available
and returns one or more event records. `inotify_rm_watch`
unregisters.

`IN_CLOEXEC` is the file-descriptor hygiene flag — close the
fd on `exec()`. Same as `SFD_CLOEXEC` for signalfd (Day 56),
same idea for every fd-returning syscall. Always use it.

## The Event Mask

`inotify_add_watch` takes a mask specifying what to watch:

| Flag | Meaning |
|------|---------|
| `IN_ACCESS` | file was read |
| `IN_MODIFY` | file was written |
| `IN_ATTRIB` | metadata changed (chmod, chown, ...) |
| `IN_CLOSE_WRITE` | file was closed after writing |
| `IN_CLOSE_NOWRITE` | file was closed without writing |
| `IN_OPEN` | file was opened |
| `IN_CREATE` | file or directory created |
| `IN_DELETE` | file or directory deleted |
| `IN_DELETE_SELF` | the watched path was deleted |
| `IN_MOVED_FROM` | source of a move/rename |
| `IN_MOVED_TO` | destination of a move/rename |
| `IN_MOVE_SELF` | the watched path was moved |

Plus a few special bits that can appear in returned events:

- `IN_ISDIR` — the event was for a directory, not a file
- `IN_IGNORED` — the watch was removed (path deleted or unmounted)
- `IN_Q_OVERFLOW` — the kernel's event queue overflowed (events were dropped)
- `IN_UNMOUNT` — the containing filesystem was unmounted

The mask you pass to `inotify_add_watch` is a bitmask of the
events you want. In the events you read back, each event
normally has one event type, sometimes combined with flag
bits like `IN_ISDIR`.

The demo requests a generous set: creation, deletion,
modification, open, close, moves, and the self-events for the
watched path itself.

## Parsing Events

The event buffer from `read()` is a sequence of
variable-length records:

```c
struct inotify_event {
    int      wd;       /* watch descriptor                */
    uint32_t mask;     /* what happened                   */
    uint32_t cookie;   /* for pairing MOVED_FROM/MOVED_TO */
    uint32_t len;      /* size of the name field          */
    char     name[];   /* null-terminated, may be empty   */
};
```

The structure itself is 16 bytes. The `name` field follows
immediately. `len` is the total size of `name`, including the
null terminator and any extra padding bytes the kernel adds to
keep the next record aligned. It is 0 if the event is about
the watched path itself (e.g., `IN_DELETE_SELF`).

The parser in `process_events` walks the buffer:

```c
const char *p = buf;
const char *end = buf + len;
while (p < end) {
    const struct inotify_event *ev = (const struct inotify_event *)p;
    // ... use ev ...
    p += sizeof(struct inotify_event) + ev->len;
}
```

That's it. No delimiters, no length-prefixed headers — just
consecutive records until you reach the end of the buffer.
The same pattern as parsing network packets, or any
record-oriented binary format.

## The cookie Field

`cookie` is only meaningful for move events. When a file is
renamed:

```text
IN_MOVED_FROM  cookie=123  name="old_name"
IN_MOVED_TO    cookie=123  name="new_name"
```

The matching cookie ties the pair together. A production
watcher uses this to reconstruct the rename as a single
logical event ("old_name → new_name"), not two separate
events.

The demo prints both events with their cookies but doesn't
pair them. That's the correct split: the kernel delivers the
raw events; the application decides how to interpret them.
