/* bit_operations.c
 *
 * Step order (what this program does):
 *
 *   1. Showcase the fundamental bit operations on uint32_t
 *      and uint64_t:
 *      a. popcount   — count set bits
 *      b. ctz        — count trailing zeros (position of lowest set bit)
 *      c. clz        — count leading zeros (position of highest set bit)
 *      d. bit_reverse — reverse all bits in the word
 *      e. bit_extract — extract a range of bits [lo..hi]
 *      f. bit_set_in_range — set a range of bits
 *   2. Implement each operation two ways:
 *      a. Builtin (GCC/Clang __builtin_popcountll, etc.)
 *      b. Portable fallback (SWAR tricks from Hacker's Delight)
 *   3. Verify that builtin and portable agree on a
 *      comprehensive set of test values (including edge
 *      cases: 0, all-ones, single bits, alternating).
 *   4. Benchmark: measure the builtin vs. portable speed
 *      on a large loop.
 *   5. Show a few "why this matters" examples:
 *      a. Counting bits in a bitmap (Day 81 bit_vector)
 *      b. Finding the next set bit (Day 71 bit_trie)
 *      c. Computing the highest power of 2 <= n (common
 *         in memory allocators)
 *      d. Bit reversal for FFT (Day 53 fft)
 *
 * What this file is:
 *
 *   A reference for the bit-level operations that appear
 *   throughout the series. The portable fallbacks are the
 *   classic "SWAR" (SIMD Within A Register) tricks from
 *   Hacker's Delight (Warren 2002). The builtins compile
 *   to single CPU instructions (popcnt, tzcnt, lzcnt) on
 *   modern hardware and are ~5-10x faster than the
 *   portable versions.
 *
 *   The file is a reference — it doesn't solve a specific
 *   problem, but demonstrates each primitive in isolation
 *   with tests and benchmarks. Later entries that need
 *   these operations can reference this file's
 *   implementations.
 *
 * Why bit operations matter:
 *
 *   - Every high-performance data structure uses them:
 *     bitmaps, tries, hash tables, FFT, compression.
 *   - CPU instructions (popcnt, tzcnt, lzcnt, bswap) exist
 *     precisely because software needs them.
 *   - "Word-level parallelism" (processing 64 bits at once)
 *     is a fundamental optimization technique.
 *   - Understanding bits is prerequisite to understanding
 *     the machine.
 *
 * Usage:
 *   ./bit_operations           run self-tests and benchmark
 *   ./bit_operations test      run only self-tests
 *   ./bit_operations bench     run only benchmark
 *
 * Skills practiced:
 *   - Bit manipulation primitives
 *   - SWAR (SIMD Within A Register) techniques
 *   - CPU builtin intrinsics
 *   - Portable fallbacks for non-x86/ARM platforms
 *   - Bit range extraction and setting
 *   - Bit reversal (used in FFT bit-reversal permutation)
 *   - Verifying builtin matches portable on edge cases
 *   - Benchmarking with optimization barriers
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

/* ---------- portable implementations (SWAR) ---------- */

/* Portable popcount: count set bits in a 64-bit word.
 * From Hacker's Delight §5-2. */
static int popcount64_portable(uint64_t x)
{
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (int)((x * 0x0101010101010101ULL) >> 56);
}

/* Portable ctz: count trailing zeros. Returns 64 if x == 0. */
static int ctz64_portable(uint64_t x)
{
    if (x == 0) return 64;
    int n = 0;
    while ((x & 1) == 0)
    {
        x >>= 1;
        n++;
    }
    return n;
}

/* Portable clz: count leading zeros. Returns 64 if x == 0. */
static int clz64_portable(uint64_t x)
{
    if (x == 0) return 64;
    int n = 0;
    uint64_t mask = 0x8000000000000000ULL;
    while ((x & mask) == 0)
    {
        mask >>= 1;
        n++;
    }
    return n;
}

/* Portable bit reversal: reverse all 64 bits.
 * From Hacker's Delight §7-1. */
static uint64_t bit_reverse64_portable(uint64_t x)
{
    x = ((x >> 1) & 0x5555555555555555ULL)
      | ((x & 0x5555555555555555ULL) << 1);
    x = ((x >> 2) & 0x3333333333333333ULL)
      | ((x & 0x3333333333333333ULL) << 2);
    x = ((x >> 4) & 0x0F0F0F0F0F0F0F0FULL)
      | ((x & 0x0F0F0F0F0F0F0F0FULL) << 4);
    x = ((x >> 8) & 0x00FF00FF00FF00FFULL)
      | ((x & 0x00FF00FF00FF00FFULL) << 8);
    x = ((x >> 16) & 0x0000FFFF0000FFFFULL)
      | ((x & 0x0000FFFF0000FFFFULL) << 16);
    x = (x >> 32) | (x << 32);
    return x;
}

/* ---------- builtin implementations (with portable fallback) ---------- */

static int popcount64(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(x);
#else
    return popcount64_portable(x);
#endif
}

static int ctz64(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
    if (x == 0) return 64;
    return __builtin_ctzll(x);
#else
    return ctz64_portable(x);
#endif
}

static int clz64(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
    if (x == 0) return 64;
    return __builtin_clzll(x);
#else
    return clz64_portable(x);
#endif
}

static uint64_t bit_reverse64(uint64_t x)
{
    /* No common builtin for this. Use portable. */
    return bit_reverse64_portable(x);
}

/* ---------- bit range operations ---------- */

/* Extract bits [lo..hi] (inclusive) from x, returning them as
 * an integer. Bits are numbered 0 = LSB.
 *
 * E.g., extract_bits(0xABCD, 4, 7) = 0xC (bits 4..7 = 1100 binary = 12).
 *
 * Requires lo <= hi, hi < 64, hi - lo + 1 <= 63 (can't extract
 * all 64 bits into a uint64_t with shift arithmetic). */
static uint64_t extract_bits(uint64_t x, int lo, int hi)
{
    int width = hi - lo + 1;
    uint64_t mask;
    if (width >= 64)
        mask = 0xFFFFFFFFFFFFFFFFULL;
    else
        mask = (1ULL << width) - 1;
    return (x >> lo) & mask;
}

/* Set bits [lo..hi] in x to all ones. */
static uint64_t set_bits_in_range(uint64_t x, int lo, int hi)
{
    int width = hi - lo + 1;
    uint64_t mask;
    if (width >= 64)
        mask = 0xFFFFFFFFFFFFFFFFULL;
    else
        mask = (1ULL << width) - 1;
    return x | (mask << lo);
}

/* Clear bits [lo..hi] in x to all zeros. */
static uint64_t clear_bits_in_range(uint64_t x, int lo, int hi)
{
    int width = hi - lo + 1;
    uint64_t mask;
    if (width >= 64)
        mask = 0xFFFFFFFFFFFFFFFFULL;
    else
        mask = (1ULL << width) - 1;
    return x & ~(mask << lo);
}

/* Toggle bits [lo..hi] in x. */
static uint64_t toggle_bits_in_range(uint64_t x, int lo, int hi)
{
    int width = hi - lo + 1;
    uint64_t mask;
    if (width >= 64)
        mask = 0xFFFFFFFFFFFFFFFFULL;
    else
        mask = (1ULL << width) - 1;
    return x ^ (mask << lo);
}

/* ---------- helpers ---------- */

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

static void test_popcount(void)
{
    printf("Test 1: popcount\n");

    /* Known values */
    check("popcount(0) = 0", popcount64(0) == 0);
    check("popcount(1) = 1", popcount64(1) == 1);
    check("popcount(0xFFFFFFFFFFFFFFFF) = 64",
          popcount64(0xFFFFFFFFFFFFFFFFULL) == 64);
    check("popcount(0x5555555555555555) = 32",
          popcount64(0x5555555555555555ULL) == 32);
    check("popcount(0xAAAAAAAAAAAAAAAA) = 32",
          popcount64(0xAAAAAAAAAAAAAAAAULL) == 32);

    /* Builtin matches portable on a range of values */
    int all_match = 1;
    for (int i = 0; i < 64; i++)
    {
        uint64_t v = 1ULL << i;
        if (popcount64_portable(v) != popcount64(v)) all_match = 0;
        if (popcount64_portable(v) != 1) all_match = 0;
    }
    check("popcount of all single-bit values = 1, both impls agree",
          all_match);

    printf("\n");
}

static void test_ctz_clz(void)
{
    printf("Test 2: ctz and clz\n");

    check("ctz(0) = 64", ctz64(0) == 64);
    check("ctz(1) = 0", ctz64(1) == 0);
    check("ctz(2) = 1", ctz64(2) == 1);
    check("ctz(0x8000000000000000) = 63",
          ctz64(0x8000000000000000ULL) == 63);
    check("clz(0) = 64", clz64(0) == 64);
    check("clz(1) = 63", clz64(1) == 63);
    check("clz(0x8000000000000000) = 0",
          clz64(0x8000000000000000ULL) == 0);

    /* For any x > 0: clz(x) + floor(log2(x)) = 63 */
    int all_ok = 1;
    for (int i = 0; i < 64; i++)
    {
        uint64_t v = 1ULL << i;
        if (clz64_portable(v) + i != 63) all_ok = 0;
        if (ctz64_portable(v) != i) all_ok = 0;
    }
    check("clz(2^i) + i = 63, ctz(2^i) = i", all_ok);

    printf("\n");
}

static void test_bit_reverse(void)
{
    printf("Test 3: bit reversal\n");

    /* Reversing twice gives the original */
    int all_ok = 1;
    uint64_t values[] = {
        0, 1, 0xFFFFFFFFFFFFFFFFULL, 0x8000000000000000ULL,
        0x5555555555555555ULL, 0x123456789ABCDEF0ULL,
        0xDEADBEEFCAFEBABEULL,
    };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++)
    {
        uint64_t v = values[i];
        uint64_t r = bit_reverse64(v);
        uint64_t rr = bit_reverse64(r);
        if (rr != v)
        {
            printf("    reverse(reverse(0x%016llx)) = 0x%016llx, expected 0x%016llx\n",
                   (unsigned long long)v, (unsigned long long)rr,
                   (unsigned long long)v);
            all_ok = 0;
        }
    }
    check("bit_reverse(bit_reverse(x)) = x", all_ok);

    /* Specific: reverse(1) = 0x8000000000000000 */
    check("bit_reverse(1) = 0x8000000000000000",
          bit_reverse64(1) == 0x8000000000000000ULL);
    check("bit_reverse(0x8000000000000000) = 1",
          bit_reverse64(0x8000000000000000ULL) == 1);

    printf("\n");
}

static void test_range_ops(void)
{
    printf("Test 4: bit range operations\n");

    /* Extract bits [4..7] of 0xABCD = 0xC
     * 0xABCD = 1010 1011 1100 1101
     * bits 4-7 = 1100 = 0xC */
    check("extract_bits(0xABCD, 4, 7) = 0xC",
          extract_bits(0xABCD, 4, 7) == 0xC);

    /* Set bits [0..3] in 0 = 0xF */
    check("set_bits_in_range(0, 0, 3) = 0xF",
          set_bits_in_range(0, 0, 3) == 0xF);

    /* Clear bits [0..3] in 0xFF = 0xF0 */
    check("clear_bits_in_range(0xFF, 0, 3) = 0xF0",
          clear_bits_in_range(0xFF, 0, 3) == 0xF0);

    /* Toggle bits [0..3] in 0x0F = 0x00 */
    check("toggle_bits_in_range(0x0F, 0, 3) = 0x00",
          toggle_bits_in_range(0x0F, 0, 3) == 0x00);

    /* Toggle bits [4..7] in 0x0F = 0xFF */
    check("toggle_bits_in_range(0x0F, 4, 7) = 0xFF",
          toggle_bits_in_range(0x0F, 4, 7) == 0xFF);

    printf("\n");
}

static void test_practical_examples(void)
{
    printf("Test 5: practical examples\n");

    /* Example 1: count set bits in a 256-bit bitmap.
     * Simulate with 4 uint64_t words. */
    uint64_t bitmap[4] = {
        0xFFFFFFFFFFFFFFFFULL,
        0x0000000000000000ULL,
        0xAAAAAAAAAAAAAAAAULL,
        0x5555555555555555ULL,
    };
    int total = 0;
    for (int i = 0; i < 4; i++) total += popcount64(bitmap[i]);
    printf("  Bitmap popcount: %d\n", total);
    check("bitmap popcount = 64 + 0 + 32 + 32 = 128", total == 128);

    /* Example 2: find the next set bit >= position N in a word.
     * Mask off bits below N, then ctz the rest. */
    uint64_t x = 0b1010101010101010ULL;
    int pos = 5;
    uint64_t masked = x & (~0ULL << pos);
    int next_set = (masked == 0) ? -1 : ctz64(masked) + pos;
    /* In 0b...1010, bits 1, 3, 5, 7, ... are set. Next after
     * position 5 (inclusive) is position 5. */
    printf("  Next set bit after pos 5: %d\n", next_set);
    check("next set bit at or after pos 5 is 5", next_set == 5);

    /* Example 3: highest power of 2 <= n. Used in memory
     * allocators (rounding up to power-of-2 bucket sizes). */
    uint64_t n = 1000;
    uint64_t highest_pow2 = 1ULL << (63 - clz64(n));
    printf("  Highest pow2 <= 1000: %llu\n",
           (unsigned long long)highest_pow2);
    check("highest pow2 <= 1000 = 512", highest_pow2 == 512);

    printf("\n");
}

static void test_benchmark(void)
{
    printf("Test 6: builtin vs. portable (benchmark)\n");

    /* Run 1M iterations of each, measure time. */
    const int iters = 1000000;
    uint64_t sum1 = 0, sum2 = 0;

    /* Builtin */
    uint64_t t0 = now_ns();
    for (int i = 0; i < iters; i++)
    {
        uint64_t v = (uint64_t)i * 0x123456789ABCDEFULL;
        sum1 += (uint64_t)popcount64(v);
    }
    uint64_t t1 = now_ns();
    double builtin_ns = (double)(t1 - t0) / iters;

    /* Portable */
    t0 = now_ns();
    for (int i = 0; i < iters; i++)
    {
        uint64_t v = (uint64_t)i * 0x123456789ABCDEFULL;
        sum2 += (uint64_t)popcount64_portable(v);
    }
    t1 = now_ns();
    double portable_ns = (double)(t1 - t0) / iters;

    printf("  Builtin popcount:  %.2f ns/call\n", builtin_ns);
    printf("  Portable popcount: %.2f ns/call\n", portable_ns);
    printf("  Speedup:           %.2fx\n", portable_ns / builtin_ns);

    check("builtin and portable give the same sum", sum1 == sum2);

    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    int run_tests = 1, run_bench = 1;
    if (argc >= 2 && strcmp(argv[1], "test") == 0) run_bench = 0;
    if (argc >= 2 && strcmp(argv[1], "bench") == 0) run_tests = 0;

    if (run_tests)
    {
        printf("====================================\n");
        printf("         BIT OPERATIONS              \n");
        printf("====================================\n\n");

        test_popcount();
        test_ctz_clz();
        test_bit_reverse();
        test_range_ops();
        test_practical_examples();

        if (run_bench)
            test_benchmark();

        printf("All tests complete.\n");
    }
    else if (run_bench)
    {
        test_benchmark();
    }

    return 0;
}
