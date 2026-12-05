/* crc32.c
 *
 * Step order (what this program does):
 *
 *   1. Explain CRC32: a 32-bit checksum used for detecting
 *      accidental errors (bit flips, transmission noise).
 *      Not a cryptographic hash — designed to be fast,
 *      not collision-resistant.
 *   2. Implement two CRC32 variants:
 *      a. BIT-BY-BIT: process one bit at a time via polynomial
 *         division (XOR-shifting). Clear but slow — ~8x
 *         slower than table-driven.
 *      b. TABLE-DRIVEN: precompute a 256-entry lookup table
 *         (one entry per possible byte value), then process
 *         one byte at a time. 8x faster. This is what
 *         zlib's crc32() and every real implementation use.
 *   3. Use the standard CRC32 polynomial (IEEE 802.3, also
 *      called "reflected" or "CRC-32/ISO-HDLC"):
 *        polynomial: 0x04C11DB7 (normal) = 0xEDB88320 (reversed)
 *        init:       0xFFFFFFFF
 *        final xor:  0xFFFFFFFF
 *      This is the exact CRC used by ZIP, PNG, gzip, Ethernet,
 *      and most other applications.
 *   4. Verify against known test vectors:
 *        CRC32("") = 0x00000000
 *        CRC32("a") = 0xE8B7BE43
 *        CRC32("abc") = 0x352441C2
 *        CRC32("The quick brown fox jumps over the lazy dog")
 *                   = 0x414FA339
 *      These are the canonical values every CRC32 implementation
 *      should produce.
 *   5. Demonstrate error detection:
 *      a. Flip one bit in a buffer; CRC changes.
 *      b. Flip two bits; still changes.
 *      c. Verify CRC catches bursts of up to 32 bits.
 *   6. Compare timings: bit-by-bit vs table-driven.
 *
 * What CRC32 is:
 *
 *   CRC = Cyclic Redundancy Check. A checksum computed by
 *   treating the input as a polynomial over GF(2) (the field
 *   with two elements, 0 and 1) and computing the remainder
 *   of that polynomial divided by a fixed "generator"
 *   polynomial.
 *
 *   For CRC32, the generator is 0x04C11DB7 (33 bits, since
 *   the leading 1 is implicit). Division is done bit by bit
 *   using XOR — no carries, since GF(2) addition is XOR.
 *
 *   "Reflected" CRC32 (the standard one) uses the reversed
 *   polynomial 0xEDB88320 and processes bits LSB-first.
 *   This is why every CRC32 implementation has that magic
 *   number.
 *
 *   The CRC's job: detect ACCIDENTAL errors. If a message is
 *   corrupted in transit (bit flip, burst error, dropped
 *   byte), the CRC will almost certainly not match.
 *
 *   CRC is NOT a cryptographic hash. It's trivial to construct
 *   two messages with the same CRC (linearity makes it easy).
 *   Do not use CRC32 for integrity against an ATTACKER — use
 *   SHA-256 or HMAC. CRC32 is for INTERFERENCE (noise, disk
 *   errors, transmission glitches).
 *
 * Where CRC32 is used:
 *
 *   - ZIP, PNG, gzip: file integrity
 *   - Ethernet: frame check sequence (FCS)
 *   - PNG: chunk integrity
 *   - gzip: compressed data integrity
 *   - bzip2, xz: block checksums
 *   - SATA, PCIe, USB, many buses: error detection
 *   - Raid, filesystems: block integrity
 *
 * What this implementation does NOT do:
 *   - Table generation at compile time (uses runtime init)
 *   - Incremental CRC across chunks (though the API supports it)
 *   - Other CRC variants (CRC-16, CRC-64, CRC-CCITT)
 *   - Accelerated versions (SSE4.2 has a CRC32 instruction
 *     on x86-64; SIMD versions are 10-100x faster)
 *   Each is a real extension; this demo focuses on the core
 *   algorithm and its optimizations.
 *
 * Usage:
 *   ./crc32                    run self-tests
 *   ./crc32 "hello"            compute CRC32 of a string
 *   ./crc32 -f file            compute CRC32 of a file
 *
 * Skills practiced:
 *   - Bit-level polynomial arithmetic (GF(2))
 *   - Precomputed lookup tables as a performance technique
 *   - The reflected CRC32 convention
 *   - Verifying against published test vectors
 *   - Distinguishing CRC (error detection) from hash (crypto)
 *   - Comparing two algorithms with the same output
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

/* ---------- constants ---------- */

/* Reflected polynomial for CRC-32/ISO-HDLC, the standard
 * used by ZIP, PNG, gzip, Ethernet, etc.
 *
 * The "normal" polynomial is 0x04C11DB7. The "reflected"
 * (bit-reversed) version is 0xEDB88320. Since CRC32 processes
 * bytes LSB-first (reflected), we use the reflected form. */
#define CRC32_POLY 0xEDB88320u

/* ---------- bit-by-bit implementation ---------- */

/* Compute CRC32 by processing one bit at a time.
 *
 * This is the "textbook" definition: for each bit of the
 * input, XOR it into the low bit of the CRC, and if that bit
 * is 1, XOR the polynomial.
 *
 * Slow but clear. Every CRC32 implementation reduces to
 * this. */
static uint32_t crc32_bitwise(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
        {
            if (crc & 1)
                crc = (crc >> 1) ^ CRC32_POLY;
            else
                crc >>= 1;
        }
    }

    return crc ^ 0xFFFFFFFFu;
}

/* ---------- table-driven implementation ---------- */

/* The 256-entry lookup table. Each entry is "what does the
 * CRC become after processing one byte, if the incoming byte
 * is this value and the current CRC is zero?".
 *
 * Computed once at startup. Once available, processing each
 * byte is:
 *   crc = (crc >> 8) ^ table[(crc ^ byte) & 0xFF];
 *
 * That's 4 operations per byte (shift, XOR, mask, table lookup)
 * vs. 8 iterations of the bit-by-bit loop (32+ operations).
 * Hence the 8-10x speedup. */
static uint32_t crc_table[256];
static int table_initialized = 0;

static void crc32_init_table(void)
{
    if (table_initialized) return;

    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t crc = i;
        for (int b = 0; b < 8; b++)
        {
            if (crc & 1)
                crc = (crc >> 1) ^ CRC32_POLY;
            else
                crc >>= 1;
        }
        crc_table[i] = crc;
    }
    table_initialized = 1;
}

/* Fast CRC32 using the precomputed table. */
static uint32_t crc32_table(const uint8_t *data, size_t len)
{
    if (!table_initialized) crc32_init_table();

    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
    {
        crc = (crc >> 8) ^ crc_table[(crc ^ data[i]) & 0xFF];
    }
    return crc ^ 0xFFFFFFFFu;
}

/* Incremental API: allows computing CRC32 across multiple
 * chunks without re-hashing the whole buffer. */
uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    if (!table_initialized) crc32_init_table();
    crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
    {
        crc = (crc >> 8) ^ crc_table[(crc ^ data[i]) & 0xFF];
    }
    return crc ^ 0xFFFFFFFFu;
}

/* ---------- output helpers ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/* ---------- self-tests ---------- */

static void test_known_vectors(void)
{
    printf("Test 1: known CRC32 test vectors\n");

    struct { const char *input; uint32_t expected; } cases[] = {
        { "",              0x00000000u },
        { "a",             0xE8B7BE43u },
        { "abc",           0x352441C2u },
        { "123456789",     0xCBF43926u },   /* check value for CRC-32 */
        { "The quick brown fox jumps over the lazy dog",
                           0x414FA339u },
    };

    int n = sizeof(cases) / sizeof(cases[0]);

    for (int i = 0; i < n; i++)
    {
        uint32_t table_crc = crc32_table((const uint8_t *)cases[i].input,
                                         strlen(cases[i].input));
        uint32_t bit_crc = crc32_bitwise((const uint8_t *)cases[i].input,
                                         strlen(cases[i].input));

        char label[100];
        snprintf(label, sizeof(label),
                 "CRC32(\"%.30s\") = 0x%08X",
                 strlen(cases[i].input) > 30 ? "(long)" : cases[i].input,
                 cases[i].expected);

        check(label, table_crc == cases[i].expected);
        check("  bit-by-bit matches table-driven", bit_crc == table_crc);
    }

    printf("\n");
}

static void test_error_detection(void)
{
    printf("Test 2: error detection\n");

    const char *msg = "The quick brown fox jumps over the lazy dog";
    size_t len = strlen(msg);
    uint8_t buf[64];
    memcpy(buf, msg, len);

    uint32_t orig = crc32_table(buf, len);
    printf("  Original CRC: 0x%08X\n", orig);

    /* Flip bit 0 of byte 0 */
    buf[0] ^= 0x01;
    uint32_t flipped1 = crc32_table(buf, len);
    printf("  After flipping bit 0: 0x%08X  (changed: %s)\n",
           flipped1, flipped1 != orig ? "yes" : "NO");
    check("single bit flip changes CRC", flipped1 != orig);

    /* Restore, flip two bits */
    buf[0] ^= 0x01;
    buf[10] ^= 0x80;
    uint32_t flipped2 = crc32_table(buf, len);
    printf("  After flipping 2 bits: 0x%08X  (changed: %s)\n",
           flipped2, flipped2 != orig ? "yes" : "NO");
    check("two bit flips change CRC", flipped2 != orig);

    /* A burst error: flip a contiguous 32-bit region */
    buf[10] ^= 0x80;    /* restore */
    for (int i = 5; i < 9; i++) buf[i] ^= 0xFF;
    uint32_t burst = crc32_table(buf, len);
    printf("  After 32-bit burst: 0x%08X  (changed: %s)\n",
           burst, burst != orig ? "yes" : "NO");
    check("burst error changes CRC", burst != orig);

    printf("\n");
}

static void test_incremental(void)
{
    printf("Test 3: incremental CRC32\n");

    /* Compute CRC32 of "hello, world" in one shot, then in
     * multiple chunks. The results must match. */
    const char *msg = "hello, world, how are you today?";
    size_t len = strlen(msg);

    uint32_t whole = crc32_table((const uint8_t *)msg, len);

    /* Chunked: [0..5], [5..15], [15..end] */
    uint32_t chunked = crc32_update(0,
                                    (const uint8_t *)msg, 5);
    chunked = crc32_update(chunked, (const uint8_t *)msg + 5, 10);
    chunked = crc32_update(chunked, (const uint8_t *)msg + 15, len - 15);

    printf("  Whole:   0x%08X\n", whole);
    printf("  Chunked: 0x%08X\n", chunked);
    check("chunked == whole", whole == chunked);

    printf("\n");
}

static void test_bitwise_vs_table(void)
{
    printf("Test 4: bit-by-bit and table-driven agree on random data\n");

    srand(12345);
    uint8_t buf[256];

    int all_match = 1;
    for (int trial = 0; trial < 20; trial++)
    {
        for (int i = 0; i < 256; i++)
            buf[i] = (uint8_t)(rand() & 0xFF);

        uint32_t bit_crc = crc32_bitwise(buf, 256);
        uint32_t tab_crc = crc32_table(buf, 256);

        if (bit_crc != tab_crc)
        {
            printf("    mismatch at trial %d\n", trial);
            all_match = 0;
        }
    }

    check("all 20 random trials match", all_match);
    printf("\n");
}

static void test_benchmark(void)
{
    printf("Test 5: bit-by-bit vs table-driven timing\n");

    size_t size = 1024 * 1024;   /* 1 MB */
    uint8_t *buf = malloc(size);
    if (!buf) { perror("malloc"); exit(EXIT_FAILURE); }

    for (size_t i = 0; i < size; i++)
        buf[i] = (uint8_t)(i * 7 + 13);

    int rounds = 5;
    uint64_t bit_total = 0, tab_total = 0;

    for (int r = 0; r < rounds; r++)
    {
        uint64_t t0 = now_ns();
        volatile uint32_t c1 = crc32_bitwise(buf, size);
        uint64_t t1 = now_ns();
        bit_total += (t1 - t0);

        t0 = now_ns();
        volatile uint32_t c2 = crc32_table(buf, size);
        t1 = now_ns();
        tab_total += (t1 - t0);

        (void)c1; (void)c2;
    }

    double bit_ms = (bit_total / (double)rounds) / 1e6;
    double tab_ms = (tab_total / (double)rounds) / 1e6;

    printf("  Data size: 1 MB, %d rounds\n", rounds);
    printf("  Bit-by-bit:  %.3f ms (%.1f MB/s)\n",
           bit_ms, size / (bit_ms * 1000.0) * 1000.0);
    printf("  Table:       %.3f ms (%.1f MB/s)\n",
           tab_ms, size / (tab_ms * 1000.0) * 1000.0);
    printf("  Speedup:     %.1fx\n", bit_ms / tab_ms);

    check("table-driven is at least 4x faster", bit_ms > tab_ms * 4);

    free(buf);
    printf("\n");
}

/* ---------- CLI mode ---------- */

static uint32_t crc32_file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror(path); return 0; }

    if (!table_initialized) crc32_init_table();

    uint32_t crc = 0xFFFFFFFFu;
    uint8_t buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
    {
        for (size_t i = 0; i < n; i++)
            crc = (crc >> 8) ^ crc_table[(crc ^ buf[i]) & 0xFF];
    }
    fclose(fp);
    return crc ^ 0xFFFFFFFFu;
}

int main(int argc, char *argv[])
{
    if (argc >= 2)
    {
        if (strcmp(argv[1], "-f") == 0 && argc >= 3)
        {
            uint32_t c = crc32_file(argv[2]);
            printf("0x%08X  %s\n", c, argv[2]);
            return 0;
        }
        /* Treat argv[1] as a string to hash */
        uint32_t c = crc32_table((const uint8_t *)argv[1],
                                 strlen(argv[1]));
        printf("0x%08X  \"%s\"\n", c, argv[1]);
        return 0;
    }

    printf("====================================\n");
    printf("              CRC32                 \n");
    printf("====================================\n\n");

    test_known_vectors();
    test_error_detection();
    test_incremental();
    test_bitwise_vs_table();
    test_benchmark();

    printf("All tests complete.\n");
    return 0;
}
