/* bignum_factorials.c
 *
 * Step order (what this program does):
 *
 *   1. Define a minimal bignum: an array of decimal digits
 *      (LSB first) with a length. Just enough to compute
 *      factorials and print them.
 *   2. Implement bignum-from-uint: convert a small unsigned
 *      integer (up to 2^32) to bignum digits.
 *   3. Implement bignum * uint (multiply a bignum by a small
 *      multiplier). This is the core operation: each digit
 *      is multiplied by the multiplier, plus carry, then
 *      reduce mod 10 and propagate carry.
 *   4. Implement factorial: n! = 1 * 2 * 3 * ... * n.
 *      Compute by repeatedly multiplying the running bignum
 *      by 2, 3, 4, ..., n. Each step is bignum * uint.
 *   5. Implement print: iterate digits MSB-first.
 *   6. Verify:
 *      a. 0! = 1, 1! = 1 (special cases).
 *      b. 5! = 120, 10! = 3628800 (small factorials, verify
 *         against uint64).
 *      c. 20! = 2432902008176640000 (fits in uint64, but
 *         barely — this is the largest n! that fits in
 *         uint64. Shows where 64-bit breaks).
 *      d. 25! has 26 digits (5! and 25! digit counts are
 *         well-known; verify).
 *      e. 100! has 158 digits (well-known; verify digit
 *         count and first/last digits).
 *      f. 100! mod 10^9+7 (a standard competitive-
 *         programming check) — verify against the known
 *         value.
 *
 * What bignums are:
 *
 *   Standard C integers are fixed-size: uint64_t holds up
 *   to ~1.8×10^19. Factorials grow very fast: 21! exceeds
 *   uint64_t (it's ~5.1×10^19). 100! has 158 digits, far
 *   beyond any fixed-width type.
 *
 *   A bignum represents arbitrary-precision integers as
 *   arrays of digits (in some base — decimal in this demo,
 *   binary in production libraries like GMP). Arithmetic
 *   is implemented digit-by-digit with carry propagation.
 *
 *   Base 10 (decimal) is the simplest: each digit is 0..9,
 *   carry propagates from low to high, and printing is
 *   just printing the digits. It's ~4 bits per digit
 *   instead of the 32 or 64 bits a machine word holds —
 *   so it's slower than binary-based bignums, but far
 *   simpler to implement.
 *
 *   Production libraries (GMP, OpenSSL BN, Python's int)
 *   use base 2^32 or 2^64 (words of the native word size),
 *   with sophisticated algorithms (Karatsuba, Toom-Cook,
 *   FFT) for large multiplications. Those are 100-1000x
 *   faster than decimal digit-by-digit but much more
 *   complex.
 *
 * Why factorials:
 *
 *   Factorials are the classic "bignum demo": they grow
 *   fast, they're easy to compute (just a loop of
 *   multiplications), and the results are memorable.
 *   100! is 158 digits; 1000! has 2568 digits. Even
 *   modest n produces huge numbers that no fixed-width
 *   type can hold.
 *
 * What this implementation does NOT do:
 *   - General bignum arithmetic (add, subtract, divide,
 *     modulo, comparison). Only "multiply by a small
 *     uint" is needed for factorials.
 *   - Karatsuba multiplication. The demo multiplies by
 *     a small uint (fits in a machine word), so the
 *     schoolbook O(n) multiplication is fine.
 *   - Negative numbers. Factorials are non-negative.
 *   - Arbitrary bases. Decimal only (simplest for
 *     printing).
 *   - Base 2^32 or 2^64. Decimal is simpler for the
 *     demo; production libraries use binary.
 *   Each is a real extension; the core is the carry-
 *   propagation multiply.
 *
 * Usage:
 *   ./bignum_factorials                run self-tests
 *   ./bignum_factorials 20             100! (or whatever n)
 *   ./bignum_factorials 0 100          0! through 100!
 *
 * Skills practiced:
 *   - Dynamic array of digits (LSB-first)
 *   - Carry propagation in multiplication
 *   - Big-integer arithmetic without a library
 *   - Verifying against known values (20!, 25!, 100!)
 *   - Digit-count checks (a cheap correctness check)
 *   - Modulo a large prime (a common verification)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ---------- bignum representation ---------- */

/* A bignum is an array of decimal digits, LSB first.
 * digits[0] is the ones place, digits[1] is the tens
 * place, etc. `len` is the number of digits (most
 * significant digit is at index len-1; leading zeros are
 * not stored, except that zero is represented as len=1
 * with digits[0]=0). */
typedef struct
{
    uint8_t *digits;
    size_t len;
} bignum_t;

/* ---------- bignum operations ---------- */

/* Allocate a bignum with space for `capacity` digits.
 * Initial content: zero. */
static bignum_t bignum_alloc(size_t capacity)
{
    bignum_t b;
    if (capacity < 1) capacity = 1;
    b.digits = calloc(capacity, sizeof(uint8_t));
    if (!b.digits) { perror("calloc"); exit(EXIT_FAILURE); }
    b.len = 1;
    b.digits[0] = 0;
    return b;
}

static void bignum_free(bignum_t *b)
{
    free(b->digits);
    b->digits = NULL;
    b->len = 0;
}

/* Create a bignum from an unsigned 32-bit integer. */
static bignum_t bignum_from_uint(uint32_t value)
{
    if (value == 0)
    {
        bignum_t b = bignum_alloc(1);
        b.digits[0] = 0;
        b.len = 1;
        return b;
    }

    /* Count digits */
    uint32_t tmp = value;
    size_t ndigits = 0;
    while (tmp > 0) { ndigits++; tmp /= 10; }

    bignum_t b = bignum_alloc(ndigits);

    for (size_t i = 0; i < ndigits; i++)
    {
        b.digits[i] = (uint8_t)(value % 10);
        value /= 10;
    }
    b.len = ndigits;

    return b;
}

/* Multiply b by a small unsigned 32-bit multiplier `m`.
 * The result is stored in a new bignum (caller must free).
 *
 * This is the core operation for factorials: multiply the
 * running result by the next integer. Each digit is
 * multiplied by `m` (which can produce a value up to
 * 9 * 2^32 - 1 ≈ 3.8×10^10, fitting in a uint64_t),
 * plus the incoming carry, then the result's low digit
 * is stored and the carry is the high part.
 *
 * The carry can grow during processing (up to ~3.8×10^9
 * after the last digit). We propagate it digit by digit
 * until the carry is exhausted. */
static bignum_t bignum_mul_uint(const bignum_t *b, uint32_t m)
{
    /* Max digits of result = b.len + (digits needed for carry)
     * The carry is at most m * 10 + 10 ≈ 4×10^10 for m up
     * to 2^32, which is 11 decimal digits. So result is at
     * most b.len + 11 digits. Allocate that much (plus
     * safety). */
    size_t alloc = b->len + 12;
    bignum_t r = bignum_alloc(alloc);

    uint64_t carry = 0;
    size_t i;
    for (i = 0; i < b->len; i++)
    {
        uint64_t prod = (uint64_t)b->digits[i] * m + carry;
        r.digits[i] = (uint8_t)(prod % 10);
        carry = prod / 10;
    }

    /* Propagate remaining carry */
    while (carry > 0)
    {
        r.digits[i++] = (uint8_t)(carry % 10);
        carry /= 10;
    }

    r.len = i;

    /* Strip trailing zero digits (shouldn't happen from
     * multiplication by nonzero, but just in case) */
    while (r.len > 1 && r.digits[r.len - 1] == 0)
        r.len--;

    return r;
}

/* Compute n! using bignum arithmetic. Returns the result
 * as a bignum. Caller must free. */
static bignum_t bignum_factorial(uint32_t n)
{
    bignum_t result = bignum_from_uint(1);

    for (uint32_t k = 2; k <= n; k++)
    {
        bignum_t new_result = bignum_mul_uint(&result, k);
        bignum_free(&result);
        result = new_result;
    }

    return result;
}

/* Print a bignum to stdout, MSB first. */
static void bignum_print(const bignum_t *b)
{
    for (size_t i = b->len; i > 0; i--)
        putchar('0' + b->digits[i - 1]);
}

/* ---------- comparison helpers ---------- */

/* Compare bignum to a uint64_t. Returns:
 *   -1 if b < v
 *    0 if b == v
 *   +1 if b > v */
static int bignum_cmp_uint64(const bignum_t *b, uint64_t v)
{
    /* Convert v to bignum, then compare digit arrays. */
    if (v == 0)
    {
        if (b->len == 1 && b->digits[0] == 0) return 0;
        return 1;
    }

    /* Count digits of v */
    uint64_t tmp = v;
    size_t vlen = 0;
    while (tmp > 0) { vlen++; tmp /= 10; }

    if (b->len != vlen)
        return (b->len < vlen) ? -1 : 1;

    /* Same length; compare MSB first */
    for (size_t i = b->len; i > 0; i--)
    {
        uint8_t vd = (uint8_t)(v % 10);
        v /= 10;
        if (b->digits[i - 1] != vd)
            return (b->digits[i - 1] < vd) ? -1 : 1;
    }
    return 0;
}

/* Compute bignum mod small prime. Returns the result as
 * uint32_t. Useful for verification (e.g., 100! mod
 * 10^9+7). */
static uint32_t bignum_mod(const bignum_t *b, uint32_t mod)
{
    uint64_t r = 0;
    for (size_t i = b->len; i > 0; i--)
        r = (r * 10 + b->digits[i - 1]) % mod;
    return (uint32_t)r;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_small_factorials(void)
{
    printf("Test 1: small factorials (fit in uint64)\n");

    bignum_t f0 = bignum_factorial(0);
    check("0! = 1", bignum_cmp_uint64(&f0, 1) == 0);
    bignum_free(&f0);

    bignum_t f1 = bignum_factorial(1);
    check("1! = 1", bignum_cmp_uint64(&f1, 1) == 0);
    bignum_free(&f1);

    bignum_t f5 = bignum_factorial(5);
    check("5! = 120", bignum_cmp_uint64(&f5, 120) == 0);
    bignum_free(&f5);

    bignum_t f10 = bignum_factorial(10);
    check("10! = 3628800", bignum_cmp_uint64(&f10, 3628800) == 0);
    bignum_free(&f10);

    printf("\n");
}

static void test_20_factorial(void)
{
    printf("Test 2: 20! (largest factorial in uint64)\n");

    /* 20! = 2432902008176640000. Fits in uint64 (max
     * is ~1.8×10^19). The next one, 21!, exceeds it. */
    bignum_t f20 = bignum_factorial(20);
    check("20! = 2432902008176640000",
          bignum_cmp_uint64(&f20, 2432902008176640000ULL) == 0);
    bignum_free(&f20);

    printf("\n");
}

static void test_digit_counts(void)
{
    printf("Test 3: digit counts\n");

    /* 25! has 26 digits (26! = 4×10^26, 25! = 1.55×10^25
     * so 26 digits). */
    bignum_t f25 = bignum_factorial(25);
    printf("  25! has %zu digits\n", f25.len);
    check("25! has 26 digits", f25.len == 26);
    bignum_free(&f25);

    /* 100! has 158 digits. */
    bignum_t f100 = bignum_factorial(100);
    printf("  100! has %zu digits\n", f100.len);
    check("100! has 158 digits", f100.len == 158);

    /* Also verify 100! > 10^157 (so it has 158 digits, not
     * 157). The MSB is nonzero (since len==158), so
     * 100! >= 10^157. */
    check("100! has nonzero MSB", f100.digits[157] != 0);

    bignum_free(&f100);

    printf("\n");
}

static void test_100_factorial_mod(void)
{
    printf("Test 4: 100! mod 10^9+7\n");

    /* 100! mod 1,000,000,007 = 437918130.
     * This is a well-known value from competitive
     * programming (100! mod 10^9+7). */
    bignum_t f100 = bignum_factorial(100);
    uint32_t mod = bignum_mod(&f100, 1000000007u);
    printf("  100! mod 10^9+7 = %u\n", mod);
    check("100! mod 10^9+7 = 437918130", mod == 437918130);
    bignum_free(&f100);

    printf("\n");
}

static void test_100_factorial_known_digits(void)
{
    printf("Test 5: 100! first and last digits\n");

    /* 100! = 93326215443944152681699238856266700490715968264381621468592963895217599993229915608941463976156518286253697920827223758251185210916864000000000000000000000000
     *
     * First 10 digits: 9332621544
     * Last 10 digits: 0000000000 (100! has 24 trailing zeros,
     * so the last 10 digits are all zeros). */

    bignum_t f100 = bignum_factorial(100);

    /* First 10 digits (MSB side): extract as uint64 by
     * reversing from the top. */
    uint64_t first10 = 0;
    for (size_t i = 0; i < 10 && i < f100.len; i++)
        first10 = first10 * 10 + f100.digits[f100.len - 1 - i];

    printf("  first 10 digits: %010llu\n",
           (unsigned long long)first10);
    check("first 10 digits are 9332621544",
          first10 == 9332621544ULL);

    /* Last 10 digits: check that digits[0..9] are all 0.
     * (100! has 24 trailing zeros.) */
    int trailing_zeros = 0;
    for (size_t i = 0; i < f100.len; i++)
    {
        if (f100.digits[i] == 0) trailing_zeros++;
        else break;
    }
    printf("  trailing zeros: %d\n", trailing_zeros);
    check("100! has 24 trailing zeros", trailing_zeros == 24);

    bignum_free(&f100);

    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "test") != 0)
    {
        /* CLI mode: print factorials for the given n values */
        for (int i = 1; i < argc; i++)
        {
            long n = strtol(argv[i], NULL, 10);
            if (n < 0 || n > 1000)
            {
                fprintf(stderr, "Invalid n: %s (0..1000)\n", argv[i]);
                return 1;
            }
            bignum_t f = bignum_factorial((uint32_t)n);
            printf("%ld! (%zu digits): ", n, f.len);
            bignum_print(&f);
            printf("\n");
            bignum_free(&f);
        }
        return 0;
    }

    printf("====================================\n");
    printf("        BIGNUM FACTORIALS            \n");
    printf("====================================\n\n");

    test_small_factorials();
    test_20_factorial();
    test_digit_counts();
    test_100_factorial_mod();
    test_100_factorial_known_digits();

    printf("All tests complete.\n");
    return 0;
}
