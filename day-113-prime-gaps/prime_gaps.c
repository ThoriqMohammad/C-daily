/* prime_gaps.c
 *
 * Step order (what this program does):
 *
 *   1. Explain prime gaps: the difference between consecutive
 *      primes. For primes p_1, p_2, p_3, ..., the gap g_n =
 *      p_{n+1} - p_n. The sequence starts: 1, 2, 2, 4, 2, 4,
 *      2, 4, 6, 2, 6, 4, 2, ...
 *   2. Generate primes up to N using a sieve of Eratosthenes.
 *   3. Compute the gaps between consecutive primes.
 *   4. Analyze:
 *      a. Maximum gap up to N (which primes produce it?).
 *      b. Distribution of gap sizes (how many gaps of each
 *         even size occur up to N).
 *      c. Note that all gaps after 2-3 are even (because
 *         every prime > 2 is odd, so the difference is even).
 *   5. Verify:
 *      a. First few gaps match the known sequence.
 *      b. Sum of gaps up to p_k equals p_k - 2.
 *      c. All gaps except the first (1) are even.
 *      d. Max gap up to 10,000 is 36 (between 9551 and 9587).
 *      e. Prime gap records: 1, 2, 4, 6, 8, 14, 18, 20, 22,
 *         34, 36, ... (OEIS A005250).
 *
 * What prime gaps are:
 *
 *   For consecutive primes p_n and p_{n+1}, the gap is
 *   g_n = p_{n+1} - p_n. The first few:
 *
 *     primes:   2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, ...
 *     gaps:       1, 2, 2, 4,  2,  4,  2,  4,  6,  2,  6, ...
 *
 *   Key facts:
 *   - The first gap (2→3) is 1. All others are even
 *     (since every prime > 2 is odd, so the difference of
 *     two odd numbers is even).
 *   - Gap 2 (twin primes) is the smallest even gap. Twin
 *     prime conjecture: infinitely many twin primes
 *     (p, p+2). Open problem — proven for "at most 246" by
 *     bounded-gap results (Maynard, Tao, et al.).
 *   - Gaps grow slowly. The maximum gap up to 10,000 is 36
 *     (between 9551 and 9587). Up to 100,000 it's 72
 *     (between 31397 and 31469).
 *   - Prime gap records (OEIS A005250): the gaps that are
 *     larger than all previous gaps. Sequence: 1, 2, 4, 6,
 *     8, 14, 18, 20, 22, 34, 36, 44, 52, 72, ...
 *   - Prime number theorem: average gap near x is ~ln(x).
 *     For x = 10,000, ln(x) ≈ 9.2. The actual max gap is 36
 *     (4x the average). For x = 100,000, ln(x) ≈ 11.5, max
 *     gap is 72 (6x average).
 *
 * Why this is interesting:
 *
 *   Prime gaps connect to several deep questions:
 *   - Twin prime conjecture (gap 2 infinitely often?)
 *   - Bounded gaps between primes (proven: infinitely many
 *     gaps ≤ 246)
 *   - Cramér's conjecture (max gap up to x is ~ln(x)^2)
 *   - Prime gap records: how irregularly does the gap
 *     sequence grow?
 *
 *   Computationally, it's a nice exercise in:
 *   - Sieve of Eratosthenes (simple, fast)
 *   - Scanning sorted values
 *   - Frequency counting
 *   - Extracting max/record statistics
 *
 * What this implementation does NOT do:
 *   - Segmented sieve (for N > memory / RAM). The demo
 *     sieves up to N in a single pass. For N = 10^8, you'd
 *     want a segmented sieve that processes blocks.
 *   - Count primes in residue classes (Dirichlet).
 *   - Verify gap records against OEIS automatically.
 *   - Prove anything about the distribution.
 *   Each is a real extension; the core is the sieve
 *   and the gap computation.
 *
 * Usage:
 *   ./prime_gaps                run self-tests
 *   ./prime_gaps 10000          analyze gaps up to 10,000
 *   ./prime_gaps 100000         analyze gaps up to 100,000
 *
 * Skills practiced:
 *   - Sieve of Eratosthenes (Day 05, revisited)
 *   - Scanning sorted arrays
 *   - Frequency counting (histogram of gap sizes)
 *   - Max/record tracking
 *   - Verifying against known values (OEIS)
 *   - Noting mathematical facts (all gaps even except 1)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

/* ---------- sieve ---------- */

/* Generate all primes up to `limit`. Returns a malloc'd array
 * of primes; writes the count into *out_count.
 *
 * Uses sieve of Eratosthenes: O(n log log n) time, O(n) memory.
 * The sieve marks composites; then we collect the unmarked
 * indices. */
static int *sieve_primes(int limit, int *out_count)
{
    /* We use a uint8_t array (1 = prime, 0 = composite).
     * Alternatively, a bit-packed array uses 8x less memory
     * but is slightly more code. For N up to ~10^7, plain
     * bytes are fine (10 MB). */
    uint8_t *is_prime = malloc((size_t)(limit + 1));
    if (!is_prime) { perror("malloc"); exit(EXIT_FAILURE); }

    memset(is_prime, 1, (size_t)(limit + 1));
    is_prime[0] = 0;
    if (limit >= 1) is_prime[1] = 0;

    for (int i = 2; (long long)i * i <= limit; i++)
    {
        if (!is_prime[i]) continue;
        for (int j = i * i; j <= limit; j += i)
            is_prime[j] = 0;
    }

    /* Count primes */
    int count = 0;
    for (int i = 2; i <= limit; i++)
        if (is_prime[i]) count++;

    int *primes = malloc((size_t)count * sizeof(int));
    if (!primes) { perror("malloc"); free(is_prime); exit(EXIT_FAILURE); }

    int idx = 0;
    for (int i = 2; i <= limit; i++)
        if (is_prime[i]) primes[idx++] = i;

    free(is_prime);
    *out_count = count;
    return primes;
}

/* ---------- gap analysis ---------- */

typedef struct
{
    int max_gap;
    int max_gap_start;      /* prime before the max gap */
    int max_gap_end;        /* prime after the max gap  */
    int record_count;       /* number of record gaps    */
} gap_stats_t;

/* Compute gap statistics from the prime list. */
static gap_stats_t compute_stats(const int *primes, int count)
{
    gap_stats_t stats = { 0, 0, 0, 0 };
    if (count < 2) return stats;

    int max_gap = 0;
    int record_gaps[64];
    int record_count = 0;

    for (int i = 0; i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];

        if (gap > max_gap)
        {
            max_gap = gap;
            stats.max_gap_start = primes[i];
            stats.max_gap_end = primes[i + 1];
        }

        /* Record gap: strictly larger than all previous gaps
         * (except the initial gap, which is trivially a record) */
        if (record_count == 0 || gap > record_gaps[record_count - 1])
        {
            if (record_count < 64)
                record_gaps[record_count++] = gap;
        }
    }

    stats.max_gap = max_gap;
    stats.record_count = record_count;

    return stats;
}

/* Print the record gaps (the strictly-increasing prefix of the
 * gap sequence). Each record is "gap G at p START -> END". */
static void print_record_gaps(const int *primes, int count)
{
    if (count < 2) return;

    int prev_record = 0;
    int printed = 0;

    for (int i = 0; i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];
        if (gap > prev_record)
        {
            printf("  record %2d: gap %2d between %d and %d\n",
                   printed + 1, gap, primes[i], primes[i + 1]);
            prev_record = gap;
            printed++;
        }
    }
}

/* Count occurrences of each gap size. Prints a histogram:
 * "gap G: N occurrences (P%)". */
static void print_gap_histogram(const int *primes, int count)
{
    if (count < 2) return;

    /* Count gaps. Gaps are small for our ranges; use a
     * dynamic array sized to the max gap. */
    int max_gap = 0;
    for (int i = 0; i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];
        if (gap > max_gap) max_gap = gap;
    }

    int *hist = calloc((size_t)(max_gap + 1), sizeof(int));
    if (!hist) { perror("calloc"); return; }

    for (int i = 0; i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];
        hist[gap]++;
    }

    int total = count - 1;

    printf("  gap size distribution (only sizes with count >= 5 shown):\n");
    for (int g = 1; g <= max_gap; g++)
    {
        if (hist[g] >= 5)
            printf("    gap %2d: %5d occurrences (%.2f%%)\n",
                   g, hist[g], 100.0 * hist[g] / total);
    }

    free(hist);
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_first_gaps(void)
{
    printf("Test 1: first few prime gaps\n");

    int count;
    int *primes = sieve_primes(50, &count);

    /* First 15 primes: 2, 3, 5, 7, 11, 13, 17, 19, 23, 29,
     * 31, 37, 41, 43, 47
     *
     * First 14 gaps: 1, 2, 2, 4, 2, 4, 2, 4, 6, 2, 6, 4, 2, 4
     */
    int expected_gaps[] = { 1, 2, 2, 4, 2, 4, 2, 4, 6, 2, 6, 4, 2, 4 };
    int n_expected = (int)(sizeof(expected_gaps) / sizeof(expected_gaps[0]));

    int all_match = 1;
    for (int i = 0; i < n_expected && i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];
        if (gap != expected_gaps[i]) all_match = 0;
    }

    check("first 14 gaps match known sequence", all_match);
    check("first prime is 2", primes[0] == 2);
    check("last prime <= 50 is 47", primes[count - 1] == 47);

    free(primes);
    printf("\n");
}

static void test_all_even_after_first(void)
{
    printf("Test 2: all gaps except the first are even\n");

    int count;
    int *primes = sieve_primes(10000, &count);

    int all_even = 1;
    for (int i = 1; i < count - 1; i++)   /* skip gap 0 (2→3=1) */
    {
        int gap = primes[i + 1] - primes[i];
        if (gap % 2 != 0)
        {
            all_even = 0;
            printf("    odd gap %d at %d->%d\n",
                   gap, primes[i], primes[i + 1]);
            break;
        }
    }

    check("all gaps after 2->3 are even", all_even);

    free(primes);
    printf("\n");
}

static void test_max_gap_10000(void)
{
    printf("Test 3: max gap up to 10,000\n");

    int count;
    int *primes = sieve_primes(10000, &count);
    gap_stats_t stats = compute_stats(primes, count);

    printf("  max gap: %d between %d and %d\n",
           stats.max_gap, stats.max_gap_start, stats.max_gap_end);

    /* Max gap up to 10,000: 36 (between 9551 and 9587). */
    check("max gap = 36", stats.max_gap == 36);
    check("between 9551 and 9587",
          stats.max_gap_start == 9551 && stats.max_gap_end == 9587);

    free(primes);
    printf("\n");
}

static void test_record_gaps(void)
{
    printf("Test 4: prime gap records up to 10,000\n");

    int count;
    int *primes = sieve_primes(10000, &count);

    /* Record gaps (OEIS A005250) up to 10,000:
     * 1, 2, 4, 6, 8, 14, 18, 20, 22, 34, 36 */
    int expected_records[] = { 1, 2, 4, 6, 8, 14, 18, 20, 22, 34, 36 };
    int n_expected = (int)(sizeof(expected_records) / sizeof(expected_records[0]));

    int record_gaps[64];
    int record_count = 0;
    int max_so_far = 0;

    for (int i = 0; i < count - 1; i++)
    {
        int gap = primes[i + 1] - primes[i];
        if (gap > max_so_far)
        {
            record_gaps[record_count++] = gap;
            max_so_far = gap;
        }
    }

    int all_match = (record_count == n_expected);
    for (int i = 0; i < n_expected && i < record_count; i++)
        if (record_gaps[i] != expected_records[i]) all_match = 0;

    printf("  found %d record gaps: ", record_count);
    for (int i = 0; i < record_count; i++)
        printf("%d ", record_gaps[i]);
    printf("\n");

    check("record gaps match OEIS A005250", all_match);

    free(primes);
    printf("\n");
}

static void test_sum_of_gaps(void)
{
    printf("Test 5: sum of gaps equals last prime minus 2\n");

    int count;
    int *primes = sieve_primes(1000, &count);

    int sum = 0;
    for (int i = 0; i < count - 1; i++)
        sum += primes[i + 1] - primes[i];

    /* Telescoping sum: (p2-p1) + (p3-p2) + ... + (pn - p_{n-1})
     * = pn - p1 = pn - 2 */
    int expected = primes[count - 1] - 2;

    printf("  sum of %d gaps = %d, last prime - 2 = %d\n",
           count - 1, sum, expected);

    check("sum of gaps = last prime - 2", sum == expected);

    free(primes);
    printf("\n");
}

static void test_twin_primes(void)
{
    printf("Test 6: twin primes (gaps of 2)\n");

    int count;
    int *primes = sieve_primes(1000, &count);

    /* Count gaps of 2 (twin prime pairs) */
    int twin_count = 0;
    for (int i = 0; i < count - 1; i++)
        if (primes[i + 1] - primes[i] == 2)
            twin_count++;

    printf("  twin prime pairs up to 1000: %d\n", twin_count);

    /* Known: 35 twin prime pairs up to 1000 (counting (3,5),
     * (5,7), (11,13), ..., (881,883)). This is OEIS
     * A007508's prefix (partial count). */
    check("twin prime pairs up to 1000 = 35", twin_count == 35);

    free(primes);
    printf("\n");
}

/* ---------- main ---------- */

static int parse_int_arg(const char *s)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (*end != '\0' || v < 2 || v > 100000000)
    {
        fprintf(stderr, "Invalid N: %s (2..100000000)\n", s);
        exit(EXIT_FAILURE);
    }
    return (int)v;
}

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "test") != 0)
    {
        int limit = parse_int_arg(argv[1]);
        printf("Analyzing prime gaps up to %d\n\n", limit);

        int count;
        int *primes = sieve_primes(limit, &count);

        printf("Primes found: %d\n", count);
        if (count < 2)
        {
            free(primes);
            return 0;
        }

        gap_stats_t stats = compute_stats(primes, count);
        printf("Max gap: %d between %d and %d\n",
               stats.max_gap, stats.max_gap_start, stats.max_gap_end);

        printf("\nRecord gaps:\n");
        print_record_gaps(primes, count);

        printf("\n");
        print_gap_histogram(primes, count);

        free(primes);
        return 0;
    }

    printf("====================================\n");
    printf("           PRIME GAPS                \n");
    printf("====================================\n\n");

    test_first_gaps();
    test_all_even_after_first();
    test_max_gap_10000();
    test_record_gaps();
    test_sum_of_gaps();
    test_twin_primes();

    printf("All tests complete.\n");
    return 0;
}
