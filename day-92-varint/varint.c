/* varint.c
 *
 * Step order (what this program does):
 *
 *   1. Explain varint: variable-length integer encoding where
 *      small values take few bytes and large values take more.
 *      Uses the high bit of each byte as a continuation flag:
 *        bit 7 == 1 -> more bytes follow
 *        bit 7 == 0 -> last byte
 *      The remaining 7 bits of each byte carry data (little-
 *      endian ordering — lowest 7-bit group first).
 *   2. Implement encode: value -> byte sequence.
 *   3. Implement decode: byte sequence -> (value, bytes consumed).
 *   4. Implement zigzag encoding for signed integers:
 *        signed 0, -1, 1, -2, 2, ... -> unsigned 0, 1, 2, 3, 4, ...
 *      so that small negative numbers also encode compactly.
 *   5. Test with known byte vectors and round-trips.
 *   6. Show the size savings: for typical small values
 *      (0..127), varint uses 1 byte vs 8 for uint64.
 *
 * What varints are:
 *
 *   A varint encodes an unsigned integer in 1 to 10 bytes:
 *
 *   - 1 byte:   0 to 127 (7 bits)
 *   - 2 bytes:  128 to 16,383 (14 bits)
 *   - 3 bytes:  16,384 to 2,097,151 (21 bits)
 *   - ...
 *   - 10 bytes: full 64-bit range
 *
 *   Each byte holds 7 data bits, plus 1 continuation bit.
 *   The bytes are ordered LSB-first (little-endian groups):
 *   the first byte holds the least-significant 7 bits.
 *
 *   Example: the value 300 (0x12C)
 *     300 = 0b1_0010_1100
 *     Split into 7-bit groups, LSB first:
 *       group 0: 0101100  (0x2C)  — continuation: 1
 *       group 1: 0000010  (0x02)  — continuation: 0
 *     Encoded: [0xAC, 0x02]
 *
 *   The decoder reads each byte, masks off the high bit,
 *   shifts into position, and stops when a byte has its
 *   high bit clear.
 *
 * Why varints matter:
 *
 *   When serializing integers to disk or network, most
 *   values are small. A 64-bit counter rarely exceeds 1
 *   million (3 bytes). A 64-bit timestamp does, but so
 *   do most IDs. Variable-length encoding saves 4-7 bytes
 *   per value on typical data.
 *
 *   Used by:
 *   - Protocol Buffers (protobuf): every int32, int64, sint32,
 *     sint64, uint32, uint64 is encoded as a varint
 *   - SQLite: internal record format uses varints for
 *     column values
 *   - LevelDB / RocksDB: keys and values in the memtable
 *   - Apache Thrift, Avro: same idea, slightly different format
 *   - Git: the packfile format uses varints for delta headers
 *   - QUIC: connection IDs and frame headers use varints
 *
 *   Every major serialization format uses varints for
 *   integers, because fixed-width integers waste bytes.
 *
 * What this implementation does NOT do:
 *   - Fixed-length long form (used for stable encoding,
 *     e.g., protobuf's FieldMask or UTF-8 style)
 *   - Group varint (a SIMD-friendly variant that encodes
 *     four 32-bit values with one control byte)
 *   - Stream-oriented decoding (we take a buffer + length;
 *     a real implementation reads one byte at a time
 *     from a file or socket)
 *   - Error handling for truncated buffers (we return
 *     -1 and the caller should check)
 *   Each is a real extension; the core algorithm is
 *   the encode/decode pair.
 *
 * Usage:
 *   ./varint                        run self-tests
 *   ./varint 300                    encode 300 and decode it back
 *   ./varint -42                    encode zigzag(-42) and decode
 *
 * Skills practiced:
 *   - Bit manipulation: shifts, masks, byte extraction
 *   - Variable-length encoding (prefix code, like UTF-8)
 *   - Little-endian byte grouping
 *   - Signed integer zigzag encoding
 *   - Byte buffer manipulation (read/write with bounds)
 *   - Round-trip verification
 *   - Comparing sizes: varint vs. fixed-width
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

/* ---------- varint encoding ---------- */

/* Maximum bytes for a 64-bit varint: ceil(64/7) = 10 */
#define VARINT_MAX_BYTES 10

/* Encode an unsigned 64-bit value as a varint.
 * Writes up to 10 bytes into `out` and returns the number
 * of bytes written. */
static int varint_encode(uint64_t value, uint8_t *out)
{
    int i = 0;
    while (value >= 0x80)
    {
        out[i++] = (uint8_t)(value | 0x80);
        value >>= 7;
    }
    out[i++] = (uint8_t)value;
    return i;
}

/* Decode a varint from `buf`. Writes the value into
 * `*out_value` and returns the number of bytes consumed.
 *
 * Returns -1 if the buffer is truncated (no terminating byte
 * within `max_bytes`) or if the encoding is invalid.
 *
 * The caller must ensure `max_bytes` is large enough (typically
 * VARINT_MAX_BYTES). We stop reading at `max_bytes` bytes
 * regardless of whether we've seen a terminating byte. */
static int varint_decode(const uint8_t *buf, int max_bytes, uint64_t *out_value)
{
    uint64_t result = 0;
    int shift = 0;

    for (int i = 0; i < max_bytes && i < VARINT_MAX_BYTES; i++)
    {
        uint8_t byte = buf[i];
        result |= (uint64_t)(byte & 0x7F) << shift;

        if ((byte & 0x80) == 0)
        {
            *out_value = result;
            return i + 1;
        }
        shift += 7;
    }

    return -1;    /* truncated or over-long */
}

/* ---------- zigzag encoding (for signed) ---------- */

/* Zigzag maps signed integers to unsigned so that small
 * magnitudes (positive or negative) encode compactly:
 *
 *     signed  ->  unsigned
 *        0         0
 *       -1         1
 *        1         2
 *       -2         3
 *        2         4
 *       -3         5
 *        ...
 *
 * Formula: (n << 1) ^ (n >> 63) for 64-bit signed.
 * The shift by 63 replicates the sign bit; the XOR produces
 * the zigzag mapping.
 *
 * Without zigzag, -1 would encode as 0xFFFFFFFFFFFFFFFF,
 * a 10-byte varint. With zigzag, -1 encodes as 0x01,
 * a 1-byte varint. Huge savings for small negatives. */
static uint64_t zigzag_encode(int64_t n)
{
    return (uint64_t)((n << 1) ^ (n >> 63));
}

static int64_t zigzag_decode(uint64_t u)
{
    return (int64_t)((u >> 1) ^ (~(u & 1) + 1));
}

/* ---------- output helpers ---------- */

static void print_hex(const uint8_t *buf, int len)
{
    for (int i = 0; i < len; i++)
        printf("%02x ", buf[i]);
}

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

/* ---------- self-tests ---------- */

static void test_known_vectors(void)
{
    printf("Test 1: known encoding vectors\n");

    struct { uint64_t value; int expected_len; uint8_t expected[10]; } cases[] = {
        { 0,      1, { 0x00 } },
        { 1,      1, { 0x01 } },
        { 127,    1, { 0x7F } },
        { 128,    2, { 0x80, 0x01 } },
        { 300,    2, { 0xAC, 0x02 } },
        { 16383,  2, { 0xFF, 0x7F } },
        { 16384,  3, { 0x80, 0x80, 0x01 } },
        { 2097151, 3, { 0xFF, 0xFF, 0x7F } },
        { 2097152, 4, { 0x80, 0x80, 0x80, 0x01 } },
    };

    int n = sizeof(cases) / sizeof(cases[0]);

    for (int i = 0; i < n; i++)
    {
        uint8_t buf[10];
        int len = varint_encode(cases[i].value, buf);

        char label[80];
        snprintf(label, sizeof(label), "encode %llu -> %d byte(s)",
                 (unsigned long long)cases[i].value, cases[i].expected_len);
        int ok = (len == cases[i].expected_len);
        for (int j = 0; ok && j < len; j++)
            if (buf[j] != cases[i].expected[j]) ok = 0;
        check(label, ok);
    }

    printf("\n");
}

static void test_roundtrip(void)
{
    printf("Test 2: round-trip on many values\n");

    uint64_t values[] = {
        0, 1, 2, 3, 42, 127, 128, 129, 1000, 16383, 16384,
        100000, 1000000, 10000000, 100000000,
        0xFFFFFFFFULL,              /* 2^32 - 1 */
        0x7FFFFFFFFFFFFFFFULL,      /* 2^63 - 1 */
        0xFFFFFFFFFFFFFFFFULL       /* 2^64 - 1 */
    };
    int n = sizeof(values) / sizeof(values[0]);

    int all_ok = 1;
    for (int i = 0; i < n; i++)
    {
        uint8_t buf[10];
        int enc_len = varint_encode(values[i], buf);

        uint64_t decoded;
        int dec_len = varint_decode(buf, enc_len, &decoded);

        if (dec_len != enc_len || decoded != values[i])
        {
            printf("    mismatch at value %llu (enc=%d, dec=%d)\n",
                   (unsigned long long)values[i], enc_len, dec_len);
            all_ok = 0;
        }
    }

    check("all round-trips succeed", all_ok);
    printf("\n");
}

static void test_zigzag(void)
{
    printf("Test 3: zigzag encoding for signed integers\n");

    struct { int64_t input; uint64_t expected; } cases[] = {
        { 0,   0 },
        { -1,  1 },
        { 1,   2 },
        { -2,  3 },
        { 2,   4 },
        { -3,  5 },
        { 3,   6 },
        { -100, 199 },
        { 100,  200 },
        { INT64_MIN, UINT64_MAX },
        { INT64_MAX, UINT64_MAX - 1 },
    };
    int n = sizeof(cases) / sizeof(cases[0]);

    int all_ok = 1;
    for (int i = 0; i < n; i++)
    {
        uint64_t enc = zigzag_encode(cases[i].input);
        int64_t dec = zigzag_decode(enc);

        if (enc != cases[i].expected || dec != cases[i].input)
        {
            printf("    mismatch at %lld: expected %llu, got %llu\n",
                   (long long)cases[i].input,
                   (unsigned long long)cases[i].expected,
                   (unsigned long long)enc);
            all_ok = 0;
        }
    }

    check("zigzag encode/decode match expected", all_ok);
    printf("\n");
}

static void test_size_comparison(void)
{
    printf("Test 4: size savings vs fixed-width\n");

    printf("  %-20s %-10s %-10s\n", "value", "varint", "fixed-64");
    printf("  %-20s %-10s %-10s\n", "--------------------", "----------", "----------");

    uint64_t values[] = { 1, 127, 128, 16383, 16384, 1000000, 0xFFFFFFFFULL };
    int n = sizeof(values) / sizeof(values[0]);

    int total_varint = 0, total_fixed = 0;
    for (int i = 0; i < n; i++)
    {
        uint8_t buf[10];
        int len = varint_encode(values[i], buf);
        printf("  %-20llu %-10d %-10d\n",
               (unsigned long long)values[i], len, 8);
        total_varint += len;
        total_fixed += 8;
    }

    printf("  %-20s %-10d %-10d\n", "TOTAL", total_varint, total_fixed);
    printf("  Savings: %.1f%%\n\n",
           100.0 * (total_fixed - total_varint) / total_fixed);

    check("varint is more compact than fixed-64",
          total_varint < total_fixed);
    printf("\n");
}

static void test_truncated(void)
{
    printf("Test 5: truncated input is detected\n");

    /* Buffer that ends with the continuation bit set — incomplete */
    uint8_t buf[3] = { 0x80, 0x80, 0x80 };

    uint64_t value;
    int rc = varint_decode(buf, sizeof(buf), &value);

    check("truncated varint returns -1", rc == -1);

    /* Empty buffer should also fail */
    rc = varint_decode(buf, 0, &value);
    check("empty buffer returns -1", rc == -1);

    printf("\n");
}

static void test_overlong(void)
{
    printf("Test 6: over-long input is rejected\n");

    /* 11 bytes, all continuation — exceeds the 10-byte max
     * for a 64-bit value */
    uint8_t buf[11] = { 0x80, 0x80, 0x80, 0x80, 0x80,
                        0x80, 0x80, 0x80, 0x80, 0x80, 0x80 };

    uint64_t value;
    int rc = varint_decode(buf, sizeof(buf), &value);

    check("11-byte varint rejected", rc == -1);

    printf("\n");
}

/* ---------- CLI mode ---------- */

static void run_cli(const char *arg)
{
    int64_t signed_val = atoll(arg);

    uint64_t unsigned_val = zigzag_encode(signed_val);

    uint8_t buf[10];
    int len = varint_encode(unsigned_val, buf);

    printf("Input (signed):  %lld\n", (long long)signed_val);
    printf("Zigzag:          %llu\n", (unsigned long long)unsigned_val);
    printf("Encoded:         ");
    print_hex(buf, len);
    printf("\n");
    printf("Bytes:           %d\n", len);

    uint64_t decoded;
    int rc = varint_decode(buf, len, &decoded);
    if (rc != len)
    {
        fprintf(stderr, "Decode failed\n");
        return;
    }

    int64_t recovered = zigzag_decode(decoded);
    printf("Decoded:         %lld (match: %s)\n",
           (long long)recovered,
           recovered == signed_val ? "yes" : "NO");
}

int main(int argc, char *argv[])
{
    if (argc >= 2)
    {
        run_cli(argv[1]);
        return 0;
    }

    printf("====================================\n");
    printf("             VARINT                 \n");
    printf("====================================\n\n");

    test_known_vectors();
    test_roundtrip();
    test_zigzag();
    test_size_comparison();
    test_truncated();
    test_overlong();

    printf("All tests complete.\n");
    return 0;
}
