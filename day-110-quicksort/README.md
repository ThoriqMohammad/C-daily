# Day 110 — quicksort

**Quicksort** in five variants: Lomuto partition, Hoare
partition, randomized pivot, hybrid (insertion sort for
small subarrays), and introsort (quicksort with heapsort
fallback). Tests on random, sorted, reverse-sorted, and
all-equal inputs.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o quicksort quicksort.c
./quicksort              # run self-tests
./quicksort bench        # benchmark the variants
```

No extra flags or libraries.

## How it works

### Quicksort basics

Quicksort is divide-and-conquer:

1. **Pick a pivot** from the array.
2. **Partition** the array so elements < pivot are on its
   left, elements > pivot on its right. The pivot ends up
   at its final sorted position.
3. **Recurse** on the left and right subarrays.

Average time: **O(n log n)**. Worst case: **O(n²)** (when
the pivot is consistently the min or max of the subarray).

### Lomuto partition

Simplest partition: one pointer `i` tracks the boundary
between < pivot and > pivot. `j` scans forward.

```
pivot = a[hi]
i = lo - 1
for j in lo..hi-1:
    if a[j] <= pivot:
        i++
        swap(a[i], a[j])
swap(a[i+1], a[hi])
return i+1
```

The pivot ends at index `i+1`. Elements `lo..i` are ≤
pivot; elements `i+2..hi` are > pivot.

Lomuto is easy to read but does more swaps than necessary
(swaps when `j == i` even when the element is already in
place).

### Hoare partition

Two pointers, `i` from the left and `j` from the right,
moving inward. On each step:

```
while a[i] < pivot: i++
while a[j] > pivot: j--
if i >= j: return j
swap(a[i], a[j])
```

Each pair of out-of-order elements is swapped once. Fewer
swaps than Lomuto in practice, and the resulting partition
is "looser" (the pivot isn't guaranteed to be at its final
position). That's fine — the two recursive calls still make
progress.

### Random pivot

For **any** input (sorted, reverse, all-equal, adversarial),
a fixed pivot choice (first or last element) can give O(n²).
The fix: pick a **random** index as pivot, swap it into
position (end for Lomuto, start for Hoare), then partition.

Expected time on any input: O(n log n). The randomness
"spreads out" the O(n²) cases so they don't occur in
expectation.

### Hybrid (insertion sort for small subarrays)

For n < 16, insertion sort is faster than quicksort (lower
constant factor, better cache behavior, no recursion
overhead). The hybrid:

- If the subarray has ≤ 16 elements: insertion sort.
- Otherwise: quicksort.

The threshold (16) is empirically good (Sedgewick's
"Algorithms"). The exact value matters less than having
one — 8 to 32 all work well.

### Introsort

Introsort (Musser, 1997) adds a **depth limit** to
quicksort. If recursion exceeds `2 * log2(n)`, it switches
to **heapsort** for the remaining subarray.

Heapsort is O(n log n) worst-case. So the combination:

- **Best/average case**: quicksort speed (O(n log n) with
  small constant).
- **Worst case**: heapsort guarantee (O(n log n), never
  O(n²)).

This is why `std::sort` in C++ (libc++ and libstdc++) and
many other production sorts use introsort.

### Edge cases

| Input | Expected | Notes |
|-------|----------|-------|
| Empty (n=0) | Sorted (trivially) | Not tested explicitly (quicksort on n=0 is a no-op) |
| Single element | Sorted | No recursive call |
| Two elements | Sorted | At most one swap |
| All equal | Sorted | Naive pivot gives O(n²); introsort avoids |
| Already sorted | Sorted | Naive pivot gives O(n²); introsort avoids |
| Reverse sorted | Sorted | Same as already-sorted |
| Many duplicates | Sorted | Same version is not stable |

## Tests

The self-tests print `ok`/`FAIL`. There are 5 tests with
~25 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Basic correctness | All 5 variants sort {5,2,8,1,9,3,7,4,6} to [1..9] |
| 2. Edge cases | Single element, all-equal, two elements, sorted, reverse |
| 3. Random arrays | Introsort on 100 random arrays (10-200 elements each) |
| 4. Large array | Introsort on 100,000 elements |
| 5. Benchmark | Lomuto on sorted input is slow; introsort is fast |

Test 5 is the interesting one: it runs **Lomuto quicksort**
on an **already-sorted** array of 5000 elements. Lomuto with
last-element pivot on sorted input is O(n²) — the pivot is
always the max element, so each call recurses on n-1
elements. This takes a noticeable fraction of a second (for
n=5000, ~12.5M comparisons/swaps). Introsort, with random
pivot, takes ~n log n (~60K operations) — sub-millisecond.

The exact timings depend on hardware, but the ratio (Lomuto
hundreds of ms, Introsort < 1 ms) is dramatic.

## Implementation notes

- **Lomuto's inner loop does unnecessary swaps.** When
  `a[j] <= pivot` and `j == i+1`, we swap `a[i+1]` with
  itself. This is a no-op but costs a function call
  (unless inlined). A micro-optimization is `if (i != j)
  swap(...)` — but the branch costs more than the
  self-swap on modern CPUs. The simple version is fine.

- **Hoare's return value.** Hoare returns `j` where all
  elements in `a[lo..j]` are ≤ pivot and all elements in
  `a[j+1..hi]` are ≥ pivot. This is DIFFERENT from Lomuto
  (which returns the pivot's final index). The recursion
  for Hoare is `quicksort(a, lo, j)` and
  `quicksort(a, j+1, hi)` — NOT `(lo, j-1)` and `(j+1, hi)`.
  The demo uses the correct recursion.

- **Hoare on all-equal input.** With all elements equal,
  the `a[i] < pivot` and `a[j] > pivot` loops don't advance
  (since all elements ARE equal to pivot), so `i` stops
  at `lo - 1 + 1 = lo` and `j` stops at `hi + 1 - 1 = hi`.
  Swap, then `i` and `j` meet in the middle. Recursion is
  balanced. Hoare handles all-equal input in O(n log n)
  even with fixed pivot. (Lomuto with fixed pivot would
  be O(n²) on all-equal, unless you special-case.)

- **The random pivot version uses `rand()`.** Not
  cryptographically secure (fine for sorting — we don't
  need unpredictable randomness, just "unrelated to the
  input"). `rand()` is seeded once with `srand(time(NULL))`
  at program start, so different runs have different
  pivot choices. For reproducibility (e.g., benchmarking),
  you'd seed with a fixed value.

- **Introsort uses `partition_hoare`.** The Hoare
  partition is typically faster than Lomuto (fewer swaps).
  The demo's introsort uses Hoare with random pivot
  (swapped to `lo` before partition). The `introsort_rec`
  calls the Hoare recursion shape: `(lo, p)` and
  `(p+1, hi)`, not `(lo, p-1)` and `(p+1, hi)`. This
  matches Hoare's return convention.

- **The depth limit for introsort is `2 * log2(n)`.**
  For n=100,000, log2(n) ≈ 17, so depth limit ≈ 34.
  If recursion exceeds 34 levels, heapsort on the
  subarray. For random input, recursion depth is
  O(log n) — well within limit. For sorted input,
  Lomuto's O(n) depth would exceed limit; introsort
  would fall back to heapsort early.

- **Heapsort fallback in introsort.** When depth limit
  is reached, `heapsort(a + lo, hi - lo + 1)` sorts the
  subarray `a[lo..hi]`. Heapsort is O(n log n) worst-case
  and doesn't recurse — so the recursion terminates and
  the total is O(n log n).

- **`is_sorted` is O(n).** Used in tests to verify
  results. Cheap and clear.

- **No stability.** Quicksort isn't stable: equal elements
  may not preserve their relative order. For sorting
  ints, this doesn't matter (equal ints are
  indistinguishable). For sorting records with a
  primary key (name) but with a secondary attribute
  (creation timestamp), you'd need a stable sort
  (mergesort, TimSort) or sort with a composite key
  that includes the tiebreaker. The demo sorts ints,
  so stability is moot.

- **`memcmp` for comparing int arrays.** In `test_basic_correctness`,
  the comparison uses `memcmp(copy, expected, n * sizeof(int)) == 0`.
  This works because both arrays are `int[]` and comparison
  is element-by-element via byte equality. For IEEE
  floats, NaN comparison would be wrong (NaN != NaN),
  but we're comparing ints. Safe here.

- **`malloc(n * sizeof(int))` with `n` potentially 0.**
  The demo's tests always pass `n >= 1`. For n=0,
  `malloc(0)` might return NULL (implementation-defined).
  The demo doesn't test n=0 explicitly; `quicksort(a, 0, -1)`
  would be a no-op (lo > hi check).

- **The `quicksort_lomuto(a, 0, n-1)` call with n=0** passes
  `hi = -1`. The `if (lo < hi)` check: `0 < -1` is false,
  returns. Good.

- **`rand() % (hi - lo + 1)`** for random pivot: `hi - lo + 1`
  is the subarray size. For n=1, it's 1, `rand() % 1 = 0`,
  pivot index is `lo + 0 = lo`. Correct for single-element.

- **Large array test (100,000 elements).** Introsort on
  100,000 elements should complete in ~10-50 ms. If it
  takes much longer, there's an issue (e.g., depth
  limit too high, or heapsort fallback not triggering).

- **Benchmark function uses `clock()` (CPU time).** For
  wall-clock timing, use `clock_gettime(CLOCK_MONOTONIC)`.
  `clock()` measures CPU time consumed by the process —
  fine for single-threaded benchmarks. The difference
  between CPU time and wall time is negligible for
  sorting (no I/O, no blocking).

## What you can extend

- **Three-way partition (Dutch National Flag):** for
  arrays with many duplicate keys, three-way partition
  handles all-equal input in O(n) instead of O(n²).
  Used in TimSort and Java's `Arrays.sort` for
  primitives. More complex than two-way; not
  implemented.
- **Dual-pivot quicksort:** Java's `Arrays.sort` uses
  dual-pivot (two pivots, three partitions). ~10-20%
  faster in practice. Not implemented.
- **Merge sort for comparison:** mergesort is O(n log n)
  worst-case and stable. Slower in practice due to
  copying, but worth comparing. Not implemented.
- **Timsort:** hybrid of mergesort and insertion sort.
  Used in Python's `sort()` and Java's
  `Arrays.sort` for objects. Not implemented.
- **Comparable interface / comparator callback:**
  the demo sorts `int[]` directly. For sorting
  arbitrary types (structs, strings), you'd need a
  comparator. The C standard library's `qsort` uses
  a comparison callback; a custom implementation
  could too. Not implemented.
- **Parallel quicksort:** partition in parallel across
  threads (each subarray sorted by a different thread).
  For large arrays on multi-core machines, 2-4x
  speedup. Requires thread management. Not
  implemented.
- **Median-of-three pivot:** instead of random pivot,
  use `median(a[lo], a[hi], a[(lo+hi)/2])`. Faster
  than random (no `rand()` calls), typically better
  on sorted and reverse-sorted input. Not
  implemented (random is simpler for the demo).
- **Ninther (median-of-three medians):** Tukey's
  generalization of median-of-three. Even better
  pivot quality. Used in some high-performance
  sorts. Not implemented.
- **Measure on more inputs:** already-sorted,
  reverse-sorted, all-equal, sawtooth, random.
  The demo tests correctness on these but
  doesn't benchmark all of them (only Lomuto vs.
  introsort on sorted).
- **Stability test:** sort pairs (key, original_index)
  and verify that equal keys preserve original order.
  Not implemented (quicksort isn't stable).
- **Compare with C's `qsort()`:** benchmark quicksort
  vs. the standard library's sort. Useful for
  context ("how does mine compare to glibc's?").
  Not implemented.
- **Verify with a reference:** use `is_sorted` after
  sort, plus check that the multiset of elements is
  preserved (sort doesn't lose or duplicate). Not
  implemented (the random tests indirectly check
  this since `is_sorted` fails on loss/duplication,
  but an explicit multiset check would be stronger).

## Assumptions to verify

- **Lomuto quicksort on sorted input is O(n²).** The
  demo's benchmark runs this (5000 elements on sorted
  input). It should take noticeably longer than
  introsort. If both are fast, something is wrong
  with the test (maybe the input isn't really sorted,
  or the pivot selection is different).

- **Introsort's depth limit prevents O(n²).** The
  depth limit is `2 * log2(n)`. For adversarial
  input (e.g., sorted with naive pivot), the recursion
  exceeds the limit and falls back to heapsort. So
  introsort is always O(n log n), never O(n²). The
  benchmark should show this.

- **`rand() % (hi - lo + 1)` is uniform.** For a
  divisor that's not a power of 2, `rand() % k` is
  slightly biased (some residues have one more
  representation than others). For sorting, this
  doesn't matter — the pivot doesn't need to be
  perfectly uniform, just "unrelated to input
  order". A slight bias is fine.

- **`rand()` is not thread-safe.** The demo is
  single-threaded. If you added parallelization,
  each thread should use its own PRNG (or
  `rand_r` with a thread-local seed, or
  `getrandom`). Not relevant for the demo.

- **`clock()` is CPU time, not wall time.** For the
  benchmark, this is fine (single-threaded, no I/O).
  If you ran the benchmark with CPU throttling (e.g.,
  thermal limits), CPU time is more accurate than
  wall time.

- **Insertion sort threshold of 16 is empirically
  good.** The exact value (16) comes from Sedgewick's
  "Algorithms" and various papers. It's not
  derived from first principles — it depends on
  cache line sizes, CPU speed, and other hardware
  factors. Different thresholds (8, 24, 32) give
  similar performance. Not a correctness issue,
  just performance tuning.

- **The demo doesn't test n=0 explicitly.** Passing
  `quicksort(a, 0, -1)` should be a no-op (the
  `if (lo < hi)` check fails). Passing n=0 to
  `introsort(a, 0)` also: `depth_limit` is 0
  (`while (tmp > 1)` with tmp=0 doesn't execute),
  `introsort_rec(a, 0, -1, 0)` — `lo >= hi` (0 >= -1)
  is true, returns. So no crash. Not tested but
  works.

- **No stack overflow on large inputs.** Quicksort
  recursion depth is O(log n) average, O(n) worst.
  For n=100,000 with worst-case pivot, depth
  could be 100,000 — overflow the stack (usually
  8 MB, ~100K frames of small size). Introsort
  prevents this via the depth limit. The demo
  tests introsort on 100,000 elements (should not
  overflow). It doesn't test Lomuto on 100,000
  sorted elements (which would likely overflow).

- **`memcmp` on int arrays.** In tests, `memcmp(copy,
  expected, n * sizeof(int)) == 0`. This is valid
  for ints on all platforms (int has no padding,
  no weird representation). For structs, `memcmp`
  would be invalid (padding bytes have unspecified
  values). The demo uses `int[]`, so safe.

- **No performance claims.** The README describes
  relative performance (Lomuto slower than introsort
  on sorted input) but doesn't claim specific
  milliseconds. The benchmark's output depends on
  the machine.

- **The test uses `srand(12345)` for reproducibility.**
  In `test_random_arrays`, we seed with a fixed value
  so the tests are deterministic. In `main`, we seed
  with `time(NULL)` for different runs. In the tests,
  the seed ensures that if a test fails, re-running
  gives the same failure (easier to debug). But
  different runs of the same test file still use the
  same seed → same results. That's fine for a demo.

- **Python 3.9+ is not relevant here** — this is C.

## Commit message

```
Day 110: quicksort — Lomuto, Hoare, random pivot, introsort
```
