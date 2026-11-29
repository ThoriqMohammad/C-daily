/* inotify_demo.c
 *
 * Step order (what this program does):
 *
 *   1. Parse args: a path to watch (file or directory).
 *   2. Create an inotify instance with inotify_init1(IN_CLOEXEC).
 *   3. Add a watch on the given path with inotify_add_watch(),
 *      requesting all event types we care about.
 *   4. Enter a read loop:
 *      a. read() blocks until one or more events are available.
 *      b. Parse the returned buffer: it's a sequence of
 *         "struct inotify_event" headers, each followed by a
 *         variable-length name.
 *      c. Print each event: type, affected name, watch descriptor.
 *   5. Exit on Ctrl+C (SIGINT), or on error.
 *
 * What inotify is:
 *
 *   inotify is a Linux kernel subsystem that reports filesystem
 *   events: file created, deleted, modified, moved, opened,
 *   closed, attributes changed, etc. Programs that need to
 *   react to filesystem changes use inotify instead of
 *   polling (which wastes CPU and has latency).
 *
 *   Uses:
 *   - `tail -f` (watching a file for new lines)
 *   - IDEs (detecting when a source file changes)
 *   - Build tools (watchexec, entr, cargo-watch)
 *   - Backup tools (triggering a backup when files change)
 *   - Sync tools (Dropbox, Syncthing, mutagen)
 *   - Docker's bind mounts
 *   - Every file-watching library (`chokidar` in Node,
 *     `watchdog` in Python)
 *
 *   The interface is a single file descriptor: you add watches,
 *   then read() events. Same shape as Day 56's signalfd and
 *   timerfd — everything is a file descriptor, and event
 *   sources become readable.
 *
 * What this program does NOT do:
 *   - Recursive watching (need one inotify_add_watch per
 *     directory, or inotifywait-style scanning)
 *   - Rename detection (IN_MOVED_FROM and IN_MOVED_TO are
 *     paired by cookie, but this demo prints them separately)
 *   - Debouncing (multiple rapid events get printed as-is)
 *   - Error handling for watch limits (the default is 128
 *     watches per user, tunable via /proc/sys/fs/inotify/)
 *   Each is a real feature of production watchers; none
 *   are needed to understand the core API.
 *
 * Usage:
 *   ./inotify_demo <path>
 *
 * Example:
 *   ./inotify_demo /tmp &
 *   touch /tmp/hello
 *   echo "hi" > /tmp/hello
 *   rm /tmp/hello
 *   mv /tmp/foo /tmp/bar
 *   kill %1
 *
 * Skills practiced:
 *   - inotify_init1, inotify_add_watch, struct inotify_event
 *   - Event bitmasks (IN_CREATE, IN_DELETE, IN_MODIFY, ...)
 *   - Parsing variable-length records from a single read()
 *   - Signal handling for clean shutdown
 *   - File watching as a file-descriptor-based pattern
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sys/inotify.h>
#include <sys/select.h>

#define MAX_EVENTS_PER_READ 64
#define EVENT_BUF_LEN (MAX_EVENTS_PER_READ * (sizeof(struct inotify_event) + 256))

/* ---------- event decoding ---------- */

/* Decode a bitmask of events into a readable string.
 * Multiple events can be combined in a single mask. */
static void print_event_mask(uint32_t mask)
{
    if (mask & IN_ACCESS)        printf("ACCESS ");
    if (mask & IN_MODIFY)        printf("MODIFY ");
    if (mask & IN_ATTRIB)        printf("ATTRIB ");
    if (mask & IN_CLOSE_WRITE)   printf("CLOSE_WRITE ");
    if (mask & IN_CLOSE_NOWRITE) printf("CLOSE_NOWRITE ");
    if (mask & IN_OPEN)          printf("OPEN ");
    if (mask & IN_MOVED_FROM)    printf("MOVED_FROM ");
    if (mask & IN_MOVED_TO)      printf("MOVED_TO ");
    if (mask & IN_CREATE)        printf("CREATE ");
    if (mask & IN_DELETE)        printf("DELETE ");
    if (mask & IN_DELETE_SELF)   printf("DELETE_SELF ");
    if (mask & IN_MOVE_SELF)     printf("MOVE_SELF ");
    if (mask & IN_ISDIR)         printf("[DIR] ");
    if (mask & IN_IGNORED)       printf("IGNORED ");
    if (mask & IN_Q_OVERFLOW)    printf("QUEUE_OVERFLOW ");
    if (mask & IN_UNMOUNT)       printf("UNMOUNT ");
}

/* ---------- signal handling ---------- */

static volatile sig_atomic_t g_stop = 0;

static void on_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

/* ---------- main loop ---------- */

/* Buffer for read()'s output. Holds multiple inotify_event
 * records; we walk them by increasing pointer. */
static char event_buf[EVENT_BUF_LEN]
    __attribute__((aligned(__alignof__(struct inotify_event))));

/* Process a buffer full of events. Returns the number of events
 * decoded. */
static int process_events(const char *buf, ssize_t len,
                          int watch_fd, const char *watch_path)
{
    int count = 0;
    const char *p = buf;
    const char *end = buf + len;

    while (p < end)
    {
        const struct inotify_event *ev = (const struct inotify_event *)p;

        printf("[%s] wd=%d ", watch_path, ev->wd);
        print_event_mask(ev->mask);
        if (ev->len > 0)
            printf("name=\"%s\"", ev->name);
        printf(" cookie=%u\n", ev->cookie);
        fflush(stdout);

        /* Advance to the next event: header + name length */
        p += sizeof(struct inotify_event) + ev->len;
        count++;

        if (ev->mask & IN_IGNORED)
        {
            /* Watch was removed (path deleted/unmounted). */
            (void)watch_fd;
        }
    }

    return count;
}

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <path>\n", argv[0]);
        fprintf(stderr, "  Watches <path> for filesystem events.\n");
        fprintf(stderr, "  Ctrl+C to exit.\n");
        return 1;
    }

    const char *watch_path = argv[1];

    /* Handle Ctrl+C for clean shutdown */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Step 1: create the inotify instance.
     * IN_CLOEXEC closes the fd on exec — good practice. */
    int ifd = inotify_init1(IN_CLOEXEC);
    if (ifd == -1)
    {
        perror("inotify_init1");
        return 1;
    }

    /* Step 2: add the watch. Request every event type we care
     * about. IN_MOVED_FROM/IN_MOVED_TO come in pairs (matched
     * by cookie). IN_CREATE/IN_DELETE for entries in the
     * directory. IN_MODIFY for writes. IN_ATTRIB for chmod. */
    uint32_t watch_mask =
          IN_CREATE       /* file created      */
        | IN_DELETE       /* file deleted      */
        | IN_MODIFY       /* file written      */
        | IN_ATTRIB       /* chmod, chown, ... */
        | IN_MOVED_FROM   /* source of a move  */
        | IN_MOVED_TO     /* destination       */
        | IN_CLOSE_WRITE  /* writer closed it  */
        | IN_OPEN         /* file opened       */
        | IN_DELETE_SELF  /* the watched path  */
        | IN_MOVE_SELF;   /* the watched path  */

    int wd = inotify_add_watch(ifd, watch_path, watch_mask);
    if (wd == -1)
    {
        perror("inotify_add_watch");
        close(ifd);
        return 1;
    }

    printf("Watching %s (wd=%d)\n", watch_path, wd);
    printf("Press Ctrl+C to exit.\n\n");
    fflush(stdout);

    /* Step 3: read loop. inotify's fd becomes readable when
     * events are queued. read() blocks until data is ready.
     * To also handle Ctrl+C cleanly, use select() with a
     * timeout so we can check the g_stop flag regularly. */
    while (!g_stop)
    {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(ifd, &rfds);

        struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };

        int rc = select(ifd + 1, &rfds, NULL, NULL, &tv);
        if (rc == -1)
        {
            if (errno == EINTR) continue;   /* signal */
            perror("select");
            break;
        }
        if (rc == 0) continue;              /* timeout, check g_stop */
        if (!FD_ISSET(ifd, &rfds)) continue;

        /* Read available events. May return multiple. */
        ssize_t n = read(ifd, event_buf, sizeof(event_buf));
        if (n == -1)
        {
            if (errno == EINTR) continue;
            perror("read");
            break;
        }
        if (n == 0) break;    /* shouldn't happen */

        int count = process_events(event_buf, n, wd, watch_path);
        printf("-- %d event(s)\n\n", count);
        fflush(stdout);
    }

    printf("\nShutting down. Removing watch.\n");
    inotify_rm_watch(ifd, wd);
    close(ifd);
    return 0;
}
