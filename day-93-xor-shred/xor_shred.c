/* xor_shred.c
 *
 * Step order (what this program does):
 *
 *   1. Parse arguments: a file path, and an optional number
 *      of overwrite passes (default: 3).
 *   2. Open the file read-write.
 *   3. Determine the file size (fstat).
 *   4. For each pass:
 *      a. Seek to the start.
 *      b. Write file_size bytes of pseudo-random data.
 *      c. fflush and fsync to force the writes to disk
 *         before the next pass (so the OS doesn't coalesce).
 *   5. Truncate the file to zero length (ftruncate).
 *   6. Close and unlink the file.
 *
 * What this demo teaches:
 *
 *   "Deleting" a file with unlink() removes the directory
 *   entry but leaves the data blocks on disk. Those blocks
 *   can be recovered with forensic tools until they are
 *   overwritten by something else. Overwriting before
 *   deleting is called "shredding" or "wiping."
 *
 *   This is a teaching demo, not a production shredder. See
 *   the README for the many reasons real secure deletion is
 *   hard (journalling, copy-on-write filesystems, SSD wear
 *   levelling, snapshots, backups).
 *
 * Usage:
 *   ./xor_shred <file> [passes]
 *
 * Skills practiced:
 *   - open with O_RDWR
 *   - fstat to get file size
 *   - pwrite / lseek + write for overwriting in place
 *   - fsync to force durability between passes
 *   - ftruncate to zero, then unlink
 *   - Reading from /dev/urandom for randomness
 *   - Distinguishing "unlink" from "overwrite"
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>

#define DEFAULT_PASSES 3
#define BUF_SIZE       65536

/* Fill buf with random bytes from /dev/urandom.
 * Falls back to a simple xorshift if /dev/urandom can't be
 * opened (which would be very unusual on Linux). */
static void fill_random(unsigned char *buf, size_t len)
{
    static int urandom_fd = -1;

    if (urandom_fd < 0)
    {
        urandom_fd = open("/dev/urandom", O_RDONLY);
        if (urandom_fd < 0)
            perror("open /dev/urandom (falling back to xorshift)");
    }

    if (urandom_fd >= 0)
    {
        size_t got = 0;
        while (got < len)
        {
            ssize_t n = read(urandom_fd, buf + got, len - got);
            if (n <= 0)
            {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            got += (size_t)n;
        }
        if (got == len) return;
    }

    /* Fallback: very simple xorshift; not cryptographically
     * secure, but fine for a demo that just needs "some bytes". */
    static unsigned long x = 88172645463325252UL;
    for (size_t i = 0; i < len; i++)
    {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        buf[i] = (unsigned char)x;
    }
}

/* Overwrite the file with random bytes, `passes` times.
 * Returns 0 on success, -1 on error (errno set). */
static int shred_file(const char *path, int passes)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;

    struct stat st;
    if (fstat(fd, &st) < 0)
    {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    off_t size = st.st_size;
    if (size == 0)
    {
        /* Nothing to overwrite; just truncate and unlink. */
        close(fd);
        return 0;
    }

    unsigned char *buf = malloc(BUF_SIZE);
    if (!buf)
    {
        close(fd);
        errno = ENOMEM;
        return -1;
    }

    for (int p = 0; p < passes; p++)
    {
        if (lseek(fd, 0, SEEK_SET) < 0)
        {
            int saved = errno;
            free(buf);
            close(fd);
            errno = saved;
            return -1;
        }

        off_t written = 0;
        while (written < size)
        {
            size_t chunk = (size - written) < BUF_SIZE
                         ? (size_t)(size - written) : BUF_SIZE;

            fill_random(buf, chunk);

            ssize_t n = write(fd, buf, chunk);
            if (n < 0)
            {
                if (errno == EINTR) continue;
                int saved = errno;
                free(buf);
                close(fd);
                errno = saved;
                return -1;
            }
            written += n;
        }

        /* Force the data to disk so the next pass overwrites
         * the actual storage, not just the page cache. */
        if (fsync(fd) < 0)
        {
            /* Not fatal: some filesystems (tmpfs) may not
             * support fsync, and we still want to continue. */
            perror("fsync (continuing)");
        }
    }

    /* Optionally do a final zero pass. Some shredders do this;
     * it's cosmetic on modern storage. We skip it for simplicity. */

    if (ftruncate(fd, 0) < 0)
    {
        int saved = errno;
        free(buf);
        close(fd);
        errno = saved;
        return -1;
    }

    free(buf);
    close(fd);
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || argc > 3)
    {
        fprintf(stderr, "Usage: %s <file> [passes]\n", argv[0]);
        fprintf(stderr, "  Overwrites <file> with random data <passes> times,\n");
        fprintf(stderr, "  then truncates and deletes it.\n");
        fprintf(stderr, "  Default passes: %d\n", DEFAULT_PASSES);
        return 1;
    }

    const char *path = argv[1];
    int passes = DEFAULT_PASSES;
    if (argc == 3)
    {
        char *end = NULL;
        errno = 0;
        long parsed = strtol(argv[2], &end, 10);
        if (errno != 0 || end == argv[2] || *end != '\0' ||
            parsed < 1 || parsed > 100)
        {
            fprintf(stderr, "Passes must be between 1 and 100\n");
            return 1;
        }
        passes = (int)parsed;
    }

    if (shred_file(path, passes) < 0)
    {
        perror(path);
        return 1;
    }

    if (unlink(path) < 0)
    {
        perror("unlink");
        return 1;
    }

    return 0;
}
