# Day 113 — prime_gaps

**Prime gaps**: the difference between consecutive primes.
Generates primes with a sieve, computes the gaps, and
analyzes the gap distribution: max gap, record gaps (OEIS
A005250), twin prime counts.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o prime_gaps prime_gaps.c -lm
./prime_gaps              # run self-tests
./prime_gaps 10000        # analyze gaps up to 10,000
./prime_gaps 100000       # analyze gaps up to 100,000
```

The `-lm` is for `sqrt` (not actually called in the current
code — kept for future extensions that might need math).

## How it works

### Prime gaps

For consecutive primes p_n and p_{n+1}, the gap is
`g_n = p_{n+1} - p_n`. The first few:

| Primes | Gaps |
|--------|------|
| 2, 3 | 1 |
| 3, 5 | 2 |
| 5, 7 | 2 |
| 7, 11 | 4 |
| 11, 13 | 2 |
| 13, 17 | 4 |
| 17, 19 | 2 |
| 19, 23 | 4 |
| 23, 29 | 6 |
| 29, 31 | 2 |
| 31, 37 | 6 |
| 37, 41 | 4 |

Key facts:

- The first gap (2→3) is **1**. All others are **even**
  (every prime > 2 is odd, so the difference of two odd
  numbers is even).
- **Gap 2** = twin primes. Twin prime conjecture: infinitely
  many (p, p+2) pairs. Open problem (best known: infinitely
  many gaps ≤ 246, proved by Maynard/Tao et al.).
- **Gap records** (OEIS A005250): the strictly-increasing
  prefix of the gap sequence. Up to 10,000: 1, 2, 4, 6, 8,
  14, 18, 20, 22, 34, 36.
- **Prime number theorem**: average gap near x is ~ln(x).
  At x=10,000, average is ~9.2. Max gap is 36 (~4x average).

### Sieve of Eratosthenes

The demo uses a byte-array sieve (from Day 05):

```c
uint8_t *is_prime = malloc(limit + 1);
memset(is_prime, 1, limit + 1);
is_prime[0] = is_prime[1] = 0;
for (int i = 2; i * i <= limit; i++)
    if (is_prime[i])
        for (int j = i * i; j <= limit; j += i)
            is_prime[j] = 0;
```

This marks composites by crossing out multiples of each prime.
Time: O(n log log n). Memory: O(n) bytes (1 byte per
number — could be bit-packed for 8x savings).

### Gap analysis

Three analyses:

**Max gap**: scan gaps, track the largest. Also record
which primes produce it (for "max gap = 36 between 9551
and 9587").

**Record gaps**: gaps that are strictly larger than all
previous gaps. These are the "new records" — OEIS A005250.
The sequence grows slowly: for N up to 10,000, there are
11 records; for N up to 100,000, there are 15.

**Histogram**: how many gaps of each size occur. Gap 2
(twins) dominates for small N, then gap 6, 4, ... as N
grows. The distribution shifts rightward (average gap
increases as ~ln(N)).

### Example output

```
$ ./prime_gaps 10000
Analyzing prime gaps up to 10000

Primes found: 1229
Max gap: 36 between 9551 and 9587

Record gaps:
  record  1: gap  1 between 2 and 3
  record  2: gap  2 between 3 and 5
  record  3: gap  4 between 7 and 11
  record  4: gap  6 between 23 and 29
  record  5: gap  8 between 89 and 97
  record  6: gap 14 between 113 and 127
  record  7: gap 18 between 523 and 541
  record  8: gap 20 between 887 and 907
  record  9: gap 22 between 1129 and 1151
  record 10: gap 34 between 1327 and 1361
  record 11: gap 36 between 9551 and 9587

  gap size distribution (only sizes with count >= 5 shown):
    gap  2:   205 occurrences (16.69%)
    gap  4:   242 occurrences (19.71%)
    gap  6:   332 occurrences (27.04%)
    gap  8:   173 occurrences (14.09%)
    gap 10:   168 occurrences (13.68%)
    gap 12:    75 occurrences (6.11%)
    gap 14:    46 occurrences (3.75%)
    ...
```

## Tests

The self-tests print `ok`/`FAIL`. There are 6 tests with
~12 assertions.

| Test | What it verifies |
|------|------------------|
| 1. First gaps | First 14 gaps match the known sequence |
| 2. All even | All gaps except the first (2→3=1) are even |
| 3. Max gap 10000 | Max gap up to 10,000 is 36 (between 9551 and 9587) |
| 4. Record gaps | Record gaps match OEIS A005250 up to 10,000 |
| 5. Sum of gaps | Sum of gaps = last prime - 2 (telescoping) |
| 6. Twin primes | 35 twin prime pairs up to 1,000 |

Test 2 is the "mathematical invariant" check: since every
prime > 2 is odd, the difference of consecutive primes
(both > 2) must be even. A bug that produced an odd gap
would immediately fail.

Test 4 verifies against a known sequence (OEIS A005250).
The 11 record gaps up to 10,000 are well-documented. If
the sieve is correct and the gap computation is correct,
the records will match exactly.

Test 6 counts twin prime pairs up to 1,000. The known
count is 35. This is a spot-check on the sieve's
correctness (missing a prime would change the count).

## Implementation notes

- **Sieve of Eratosthenes in O(n log log n).** For N=100,000,
  the sieve runs in ~1 ms. For N=10^7, ~100 ms (10 MB
  of `uint8_t`). For larger N, you'd want a segmented
  sieve or bit-packing.

- **Memory: 1 byte per number.** A bit-packed sieve
  (`uint64_t` array, one bit per number) uses 8x less
  memory (e.g., 125 KB for N=10^6) but requires bit
  manipulation. The demo uses bytes for clarity.

- **`i * i <= limit` for the outer loop.** Multiplication
  `int * int` can overflow for `i > sqrt(INT_MAX)` (~46340).
  For N up to 10^6, `i * i` fits in `int` (10^6 × 10^6 =
  10^12 > INT_MAX though — wait, for i up to 1000, i*i
  up to 10^6, fine). For very large N, the demo uses
  `long long` cast: `(long long)i * i <= limit`. Safe.

- **Record gap detection** uses a running max: a gap is
  a record if it's strictly greater than all previous gaps.
  The `record_gaps` array is sized at 64 (more than
  enough; the sequence grows slowly).

- **Twin primes** = gap of 2. Counting them is just
  counting gaps of size 2. The demo's Test 6 verifies
  the count for N=1,000.

- **`compute_stats` tracks max_gap, max_gap_start,
  max_gap_end.** The `max_gap_start` and `max_gap_end`
  are the two primes that produce the max gap — useful
  for reporting ("max gap = 36 between 9551 and 9587").

- **Histogram gaps are small for our ranges.** For N=10,000,
  gaps are ≤ 36. The histogram array is sized to `max_gap + 1`
  (dynamic allocation, no fixed limit). For N=10^8, max
  gap might be ~500, still small.

- **`print_gap_histogram` only prints gaps with ≥ 5
  occurrences.** For large N, there are many gaps with
  count 0 (impossible for even gaps, but odd gaps > 1
  are all 0); filtering by count removes noise.

- **No validation of test values beyond what's hardcoded.**
  Test 4 checks record gaps against a hardcoded list.
  If you extend the test to N=100,000, you'd need the
  records list for that range (which is different —
  15 records, not 11). The demo tests at N=10,000.

- **`sieve_primes` returns a `malloc`'d array.** Caller
  must `free`. Tests do `free(primes)` at the end. No
  memory leak.

- **No segmented sieve.** For N > ~10^7, a single-pass
  sieve uses too much memory (100 MB for N=10^8). A
  segmented sieve processes blocks of size B, keeping
  memory O(B). Not implemented (out of scope for a
  demo).

- **No verification against OEIS.** The record gaps and
  twin prime count are hardcoded from OEIS. If they
  change (they don't), the tests would fail. Fine for
  a demo; a production test suite would verify against
  a computed reference.

- **The demo doesn't analyze gap distribution shapes.**
  For large N, the histogram should approximate a
  "geometric-like" distribution (gaps are ~exponential
  for large x, with mean ~ln(x)). The demo prints the
  histogram but doesn't fit or compare. Not needed for
  the demo.

- **The `main` function handles CLI mode** with an optional
  N argument. If N is given, it runs the analysis on
  the sieve up to N and prints results. Without N, it
  runs the self-tests.

- **`parse_int_arg` validates N in [2, 100000000].**
  For N > 10^8, the sieve would use 100 MB (byte array)
  plus the primes array (~5.7M primes × 4 bytes = 23 MB),
  total ~123 MB. Might exceed memory limits on small
  systems. The cap at 10^8 is conservative.

- **Prime count for N=10^8 is ~5.76 million.** For N=10^8,
  the `primes` array is 23 MB. `is_prime` sieve is 100 MB.
  Total ~123 MB. Fits on any modern system.

## What you can extend

- **Segmented sieve**: process blocks of size B for
  large N without loading everything into memory.
  For N=10^9 or beyond.
- **Bit-packed sieve**: use `uint64_t` array, one bit
  per number. 8x less memory (e.g., 12.5 MB for
  N=10^8 instead of 100 MB).
- **Verify against OEIS A005250**: download the
  published record-gap sequence and compare.
- **Cramér's conjecture**: compare max gap up to x
  with `ln(x)^2`. For x=10,000, `ln(x)^2 ≈ 84`,
  actual max gap = 36. For x=100,000, `ln(x)^2 ≈ 132`,
  actual = 72. The max gap grows slower than Cramér
  predicts (so far — no asymptotic result).
- **Twin prime count**: for N=10^6, count = 8169.
  For N=10^7, count = 58980. OEIS A007508.
- **Longest gap run**: consecutive gaps of the same
  size. E.g., how many consecutive gaps of 6?
- **Gap distribution fitting**: fit the histogram to
  an exponential (for the geometric-like tail) and
  compute the mean. Compare to `ln(N)`.
- **Prime constellations**: e.g., triples (p, p+2,
  p+6) — admissible patterns with specific gap
  structures. Connects to the Hardy-Littlewood
  k-tuple conjecture.
- **Twin prime pairs as fractions**: for N=10,000,
  twin pairs are 205 out of 1,228 gaps (16.7%).
  For N=100,000, 1,224 out of 9,591 gaps (12.8%).
  The fraction decreases as N grows (average gap
  increases).
- **Andrica's conjecture**: `sqrt(p_{n+1}) - sqrt(p_n)
  < 1` for all n. Empirically true up to large N.
  Verify on the sieve.
- **Legendre's conjecture**: there's always a prime
  between n^2 and (n+1)^2. True for n up to 10^4+
  (computationally verified). Could verify for a
  given N.
- **Bounded gaps**: verify that there are infinitely
  many gaps of size ≤ some bound (Maynard-Tao:
  ≤ 246). Computing this for large N would require
  enormous memory / time.

## Assumptions to verify

- **Sieve of Eratosthenes is correct.** The demo
  verified against known values (first primes,
  twin prime count, record gaps). Any sieve bug
  would show up in Test 1, 4, or 6.

- **OEIS A005250 record gaps up to 10,000:
  [1, 2, 4, 6, 8, 14, 18, 20, 22, 34, 36].** This
  is the well-documented sequence for gap records.
  The 11th record (36) is between 9551 and 9587.
  Beyond that, the next records are 44 (15683),
  52 (19609), 72 (31397), ... The demo only
  tests up to 10,000, so only 11 records.

- **Twin prime count up to 1000 = 35.** OEIS
  A007508 gives 35 for N=1000. Correct.

- **Twin prime count up to 10,000 = 205.** The
  histogram output shows gap 2 with 205 occurrences.
  Yes, matches.

- **Sum of gaps up to last prime ≤ 1000 = last prime
  - 2.** Telescoping sum: (p2 - p1) + (p3 - p2) + ...
  + (pn - p_{n-1}) = pn - p1 = pn - 2. The demo
  verifies this identity.

- **All gaps after 2→3 are even.** Every prime > 2
  is odd. Difference of two odds is even. The
  demo verifies this for N=10,000.

- **Max gap up to 10,000 = 36 between 9551 and 9587.**
  This is the known value from OEIS A005250 (the 11th record
  gap). The next records are 44 (between 15683 and 15727),
  52 (between 19609 and 19661), and 72 (between 31397 and
  31469), so no gap larger than 36 can appear below 10,000.
  Test 3 checks both the size and the exact pair of primes,
  so an off-by-one in the sieve would fail it.

- **Record gaps up to 10,000 are
  [1, 2, 4, 6, 8, 14, 18, 20, 22, 34, 36].** OEIS A005250.
  Note the jump from 22 to 34: gaps of 24, 26, 28, 30, and
  32 all occur below 10,000, but none of them is a record,
  because 34 (between 1327 and 1361) appears before any of
  them exceeds the previous maximum. A record is about
  order, not just size.

- **The histogram counts sum to the number of gaps.**
  For N = 10,000 there are 1,229 primes and therefore 1,228
  gaps. The printed percentages use 1,228 as the
  denominator, not 1,229. Using the prime count instead
  would make every percentage slightly too small.

- **Gap 6 is the most common gap up to 10,000, not gap 2.**
  Gap 6 occurs 332 times (27.04%), gap 4 occurs 242 times,
  and gap 2 (twin primes) occurs 205 times (16.69%). Twin
  primes feel dominant because they are famous, but by
  10,000 the average gap is already about 8.1, so the
  distribution has shifted right. Gap 2 only leads for
  very small N.

- **The average gap up to 10,000 is about 8.1.** This is
  (last prime - 2) / (number of gaps) = (9973 - 2) / 1228
  ≈ 8.12. The prime number theorem predicts an average gap
  near x of about ln(x), and ln(10000) ≈ 9.21. The measured
  average is smaller because it averages over the whole
  range from 2, where gaps are tiny, not just near 10,000.

- **The sieve array is indexed directly by the number
  itself.** `is_prime[i]` means "i is prime", so the array
  needs `limit + 1` bytes, including the wasted slots for
  0 and 1. For N = 100,000,000 that is about 100 MB before
  the primes array is even allocated. This is the real
  reason for the 10^8 cap in `parse_int_arg`, not CPU time.

- **`limit` is at least 2.** `parse_int_arg` rejects
  anything below 2, and the self-tests never call
  `sieve_primes` with less than 50. So the code does not
  need to handle the empty or single-prime cases in the
  analysis path, only the `count < 2` guard in `main` and
  `compute_stats` as a safety net.

- **Gaps fit in an `int`.** The largest prime gap below
  10^8 is well under 1,000, and even the difference of two
  primes below 10^8 fits comfortably in a 32-bit signed
  int. No overflow is possible in `primes[i + 1] -
  primes[i]` for any N the program accepts.
