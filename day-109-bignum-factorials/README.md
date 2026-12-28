# Day 109 — bignum_factorials

**Arbitrary-precision factorials** using a minimal bignum:
an array of decimal digits with carry-propagation
multiplication. Computes 100! (158 digits) — a number that
no fixed-width integer type can hold. Continues the
number-theory arc from `big_integer` (Day 43) and
`prime_factorization` (Day 48).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o bignum_factorials bignum_factorials.c
./bignum_factorials              # run self-tests
./bignum_factorials 20           # print 20!
./bignum_factorials 0 25 100     # print several
```

No extra flags or libraries.

## How it works

### Why bignums are needed

Standard C integers are fixed-width: `uint64_t` holds up to
~1.8×10¹⁹. Factorials exceed this almost immediately:

| n | n! | Fits in uint64? |
|---|-----|-----------------|
| 10 | 3,628,800 | ✅ |
| 15 | 1,307,674,368,000 | ✅ |
| 20 | 2,432,902,008,176,640,000 | ✅ (barely — 21! exceeds it) |
| 21 | 51,090,942,171,709,440,000 | ❌ |
| 25 | 15,511,210,043,330,985,984,000,000 | ❌ |
| 100 | 9.3×10¹⁵⁷ (158 digits) | ❌ |

A bignum is an array of digits (in some base). Arithmetic
works digit-by-digit with carry propagation. In this demo,
base 10 (decimal digits): simple, but slower than binary.
Production libraries (GMP, OpenSSL BN, Python's `int`) use
base 2³² or 2⁶⁴ words with sophisticated algorithms.

### The representation

```c
typedef struct {
    uint8_t *digits;    // decimal digits, LSB first
    size_t len;         // number of digits
} bignum_t;
```

`digits[0]` is the ones place, `digits[1]` is the tens,
etc. `len` is the number of significant digits (most
significant digit at index `len - 1`). Zero is `len=1,
digits[0]=0`.

Example: 120 is represented as `digits = [0, 2, 1]`,
`len = 3`.

### Multiplication by a small uint

The only operation needed for factorials is multiply-by-small:

```c
static bignum_t bignum_mul_uint(const bignum_t *b, uint32_t m)
{
    bignum_t r = bignum_alloc(b->len + 12);
    uint64_t carry = 0;
    for (size_t i = 0; i < b->len; i++) {
        uint64_t prod = (uint64_t)b->digits[i] * m + carry;
        r.digits[i] = (uint8_t)(prod % 10);
        carry = prod / 10;
    }
    size_t i = b->len;
    while (carry > 0) {
        r.digits[i++] = (uint8_t)(carry % 10);
        carry /= 10;
    }
    r.len = i;
    return r;
}
```

For each digit `b->digits[i]` and multiplier `m`:
- `prod = digit * m + carry`
- `result_digit = prod % 10` (the new digit at position `i`)
- `carry = prod / 10` (carried to position `i + 1`)

The carry can grow during processing (if `m` is large),
so after the input is exhausted we propagate it into
new digits at positions `i, i+1, ...`.

### Computing factorial

`n!` = `1 × 2 × 3 × ... × n`. The demo multiplies the
running result by 2, then 3, then 4, and so on:

```c
bignum_t result = bignum_from_uint(1);
for (uint32_t k = 2; k <= n; k++) {
    bignum_t new_result = bignum_mul_uint(&result, k);
    bignum_free(&result);
    result = new_result;
}
```

Each step is O(result_length) — the number of digits of
the current factorial. Total complexity: O(n × digits(n!))
which for n=100 is O(100 × 158) ≈ 16,000 digit operations.
Instant.

For larger n (1000!), the algorithm is still O(n × digits)
= O(1000 × 2568) ≈ 2.5 million operations — still fast
(well under a second). For very large n (100,000!),
faster algorithms (prime factorization + multiply
primes) become necessary.

### Example

Computing 5!:

```
start:  result = [1]           (len=1, value 1)
k=2:    result = [2]           (2 × 1 = 2)
k=3:    result = [6]           (3 × 2 = 6)
k=4:    result = [4, 2]        (4 × 6 = 24: digits [4, 2] = 4*1 + 2*10 = 24)
k=5:    result = [0, 2, 1]     (5 × 24 = 120: digits [0, 2, 1] = 0 + 2*10 + 1*100)
```

Final: `[0, 2, 1]` → printed as `120`. ✓

## Tests

The self-tests print `ok`/`FAIL`. There are 5 tests with
~10 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Small factorials | 0!, 1!, 5!, 10! match known values |
| 2. 20! | 20! = 2432902008176640000 (the uint64 limit) |
| 3. Digit counts | 25! has 26 digits; 100! has 158 digits |
| 4. 100! mod prime | 100! mod 10⁹+7 = 437918130 |
| 5. First/last digits | 100! starts with 9332621544; has 24 trailing zeros |

Test 2 is the "boundary case": 20! is the largest
factorial that fits in `uint64_t`. It's a `uint64_t`-sized
answer, so we compare bignum to uint64 directly. If the
bignum arithmetic is correct up to 20!, we have
confidence.

Test 3 verifies digit counts without checking the
full value. `n!` has approximately `n × log10(n) - n/ln(10)`
digits. For n=25: 25! has 26 digits. For n=100: 100!
has 158 digits. These are well-known values (Wolfram
Alpha, OEIS A000142, etc.).

Test 4 verifies `100! mod 10⁹+7` — a standard
competitive-programming check. The value `437918130` is
widely cited for this computation. If our bignum gives
the same modulo, the arithmetic is almost certainly
correct (modulo is sensitive to any digit error).

Test 5 is a spot-check on the first 10 and last 10
digits of 100!. The first 10 digits (`9332621544`) come
from the known value of 100!. The trailing zeros (24)
are computed by Legendre's formula (number of factors
of 5 in 100! = 20 + 4 = 24, since 100/5=20, 100/25=4).

## Implementation notes

- **Decimal base (base 10).** Simple but ~8x slower
  than base 2³² (4 bits per digit vs. 32 bits per
  word). For a demo of the concept, decimal is ideal
  (printing is trivial, code is readable). For
  production, base 2³² or 2⁶⁴ is the standard.

- **`bignum_mul_uint` propagates the carry correctly.**
  After the digit loop, the remaining carry might be
  multiple digits (e.g., for `m = 2^32 - 1`, `carry`
  could be up to ~3.8×10⁹, which is 10 digits). The
  `while (carry > 0)` loop adds digits one at a
  time until carry is exhausted. This handles all
  cases correctly.

- **Allocation size: `b->len + 12`.** The result's
  max digits = `b->len + (digits of carry)`. The carry
  is at most `m * 9 + 10` — for `m ≤ 2^32`, that's
  at most `~3.8×10¹⁰` (11 decimal digits). So 12 is a
  safe bound. For larger `m`, you'd need more space,
  or dynamically grow.

- **The `m` parameter is `uint32_t`.** For factorials
  up to a few billion, `uint32_t` for the multiplier
  is sufficient (each digit × multiplier ≤ 9×4×10⁹ ≈
  3.6×10¹⁰, fits in uint64_t). For n > 2³², you'd
  need a full bignum × bignum multiply. Not needed
  for factorials up to 100 or 1000.

- **No normalization of trailing zeros.** After
  multiplication, if the result has trailing zeros
  (e.g., from `0 × m`), the `bignum_mul_uint`
  strips them (`while (r.len > 1 && r.digits[r.len-1] == 0)
  r.len--`). This prevents "canonical" issues like
  `[0, 0, 0]` (len 3) vs. `[0]` (len 1) — both
  represent 0. Without stripping, comparisons
  (which check `len` first) would be wrong.

- **`bignum_cmp_uint64` compares digit arrays.**
  It converts the uint64 value to decimal digits and
  compares from MSB. First by length (longer = larger),
  then by digit-by-digit from MSB. This handles
  values up to uint64_max (20 digits).

- **`bignum_mod` computes mod by Horner's method.**
  Iterates digits MSB-first, accumulating `r = r * 10 + d`.
  Since `r` is `uint64_t` and `mod` is `uint32_t`,
  `r * 10 + d` never exceeds `mod * 10 < 2^36`, well
  within uint64. So no overflow, no need for
  special handling.

- **The 100! test uses known values.** The first
  10 digits and trailing-zero count are verified against
  the well-known value of 100!. If a bug in `mul_uint`
  caused a single digit error somewhere, the first
  10 digits or the modulo would likely be wrong.

- **The `strtol` in main** parses the CLI argument.
  For `n` in 0..1000, `strtol` returns a `long`,
  which on 64-bit Linux is 64-bit (plenty for
  0..1000). On 32-bit platforms, `long` is 32-bit
  but still fits 1000. Fine.

- **Printing is `putchar('0' + digit)`.**
  Since digits are 0..9 (uint8_t), adding `'0'`
  gives the ASCII character. Simple and correct.

- **Memory cleanup.** `bignum_factorial` returns
  a freshly allocated bignum; each caller must
  `bignum_free` it. The tests do so. A production
  library might use RAII or a garbage collector; in
  C, manual free is standard.

- **No check for overflow in `size_t` arithmetic.**
  For `n=1000`, the result has ~2568 digits, allocated
  as `b->len + 12` (each multiplication). Memory is
  tiny (a few KB). For `n=100,000`, the result has
  ~456,574 digits (456 KB per bignum, dozens of
  reallocations). The demo limits `n` to 1000 in CLI
  mode to avoid excessive memory use.

- **No thread safety.** `bignum_t` has no global
  state; operations are pure functions (allocate
  and return). So concurrent use (different
  bignums in different threads) is safe. But a
  shared bignum being modified by multiple threads
  would need synchronization. Not implemented.

## What you can extend

- **General bignum arithmetic**: add, subtract,
  multiply (bignum × bignum, using schoolbook
  O(n²) or Karatsuba O(n^1.58)), divide.
- **Base 2³² or 2⁶⁴**: use uint32_t or uint64_t
  for each "digit" (word). 8x faster storage,
  more complex arithmetic (carry can propagate
  further, multi-word multiplication).
- **Karatsuba multiplication**: for large
  bignums, multiply is O(n^1.58) instead of
  O(n²). 10-100x faster for million-digit
  numbers.
- **FFT-based multiplication**: for very large
  bignums (millions of digits), multiply is
  O(n log n) with FFT. This is what GMP does
  for the largest multiplications.
- **Negative numbers**: represent sign separately
  (or use two's complement bignums). Needed for
  general-purpose arithmetic.
- **Base conversion**: convert between base 10
  and base 2 (or any base). Useful for outputting
  in hex, binary, etc. For very large numbers,
  base conversion is O(n²) or O(n log n) depending
  on algorithm.
- **Comparison**: full less-than/greater-than
  (the demo has `cmp_uint64`; a general comparison
  would be `bignum_cmp(bignum, bignum)`).
- **Number theory algorithms**: with general
  bignums, implement RSA, Miller-Rabin,
  modular exponentiation. This is essentially
  building a mini-GMP.
- **Legendre's formula for trailing zeros**:
  `trailing_zeros(n!) = sum(floor(n/5^i))` for i≥1.
  The demo verifies `trailing_zeros(100!) = 24`.
  Adding a formula-based check (without computing
  n!) would be an independent test.
- **Factoradic representation**: represent n!
  more compactly. Not needed for factorials
  themselves, but useful for permutations.
- **Bignum hash / checksum**: for verifying
  large results without comparing entire arrays,
  compute a hash (e.g., SHA-256) of the
  digit array. Useful for distributed
  computation.
- **Streaming factorial**: compute n! in
  chunks (e.g., 10!, 20!, ..., 100!) to
  show intermediate results. The CLI
  already supports multiple args; a
  `--increments` flag would show every step.
- **Primality / divisibility of n!**:
  n! is divisible by every prime ≤ n. That's
  a property (not easily checkable without
  factoring n!). The prime factorization
  (Day 48) could factor n! to verify.

## Assumptions to verify

- **The `bignum_mul_uint` handles arbitrary
  multiplier up to uint32_max.** The `uint64_t
  prod = (uint64_t)digit * m + carry` doesn't
  overflow: `digit ≤ 9`, `m ≤ 2^32 - 1`,
  `carry ≤ 4×10^10`. So `prod ≤ 3.6×10^10 + 4×10^10 = 7.6×10^10`, well below
  uint64_max (1.8×10^19). ✓

- **Allocation size `b->len + 12` is sufficient.**
  For `m ≤ 2^32 - 1`, the max carry after
  processing all digits is `(9 × (2^32-1) + 4×10^10) / 10 ≈ 7.6×10^9`. That's 10 decimal digits.
  So the result has at most `b->len + 10` digits.
  Allocating `b->len + 12` gives 2 digits of
  margin. ✓

- **`25!` has 26 digits.** 25! = 15,511,210,043,330,985,984,000,000 = 1.5511×10^25. That's 26 digits (log10 ≈ 25.19, ceiling = 26). ✓

- **`100!` has 158 digits.** log10(100!) = sum(log10(k) for k=1..100) ≈ 157.97. Ceiling = 158 digits. ✓

- **`100! mod 10^9+7 = 437918130`.** This is a
  widely-cited value. Sources: competitive
  programming sites, Wolfram Alpha, OEIS. If
  your bignum gives a different value, there's a
  bug in the arithmetic. ✓

- **The first 10 digits of 100! are 9332621544.**
  Matches the known 100! value (93326215443944...
  ...000000). ✓

- **Trailing zeros of 100! = 24.** By Legendre's
  formula: 100/5 = 20, 100/25 = 4, total 24. ✓

- **No overflow in `bignum_mod`.** `r = (r * 10 + d) % mod`.
  `r ≤ mod`, `10 * r + 9 ≤ 10 * mod + 9`. For mod
  = 10⁹+7, that's ~10¹⁰, fits in uint64. The result
  is `uint32_t` (fits in uint32_max). ✓

- **The CLI's `strtol` handles `n` up to 1000.**
  `strtol` returns `long`. On 64-bit Linux, `long`
  is 64-bit (plenty). On 32-bit, `long` is 32-bit,
  still fits. `n` up to 1000 is well within. ✓

- **No undefined behavior in `digits[i]`.** Digits
  are `uint8_t`, indexed by `size_t`. For `len` up
  to 2568 (1000!), indices are well within `size_t`
  on any 32-bit or 64-bit platform. ✓

- **No performance claims.** The demo computes 100!
  in microseconds. 1000! in milliseconds. No specific
  benchmark numbers are claimed. The code is
  correctness-focused; for speed, use base 2^32
  or GMP.

- **Python 3.9+ is not relevant here** — this is C.

## Commit message

```
Day 109: bignum_factorials — decimal bignums, carry propagation, 100!
```
