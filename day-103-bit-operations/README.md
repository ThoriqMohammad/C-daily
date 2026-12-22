# Day 103 — bit_operations_demo

A reference for the bit-level primitives used throughout the
series: **popcount**, **ctz** (count trailing zeros), **clz**
(count leading zeros), **bit reversal**, and **bit range
operations** (extract, set, clear, toggle). Each operation is
implemented two ways — a CPU **builtin** (single instruction
on modern hardware) and a **portable SWAR fallback** (Hacker's
Delight) — and verified to agree on all test values.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o bit_operations bit_operations.c
./bit_operations           # tests + benchmark
./bit_operations test      # tests only
./bit_operations bench     # benchmark only
```

No extra flags or libraries. Uses GCC/Clang builtins when
available (`__builtin_popcountll`, etc.); falls back to
portable code otherwise.

## How it works

### The five core operations

| Operation | What it returns | Example (x = 0xABCD) |
|-----------|-----------------|---------------------|
| **popcount** | Number of set bits | popcount(0xABCD) = 10 |
| **ctz** | Position of lowest set bit (count from LSB) | ctz(0xABCD) = 0 |
| **clz** | Position of highest set bit (count from MSB) | clz(0xABCD) = 48 |
| **bit_reverse** | All bits reversed | reverse(1) = 0x8000...0000 |
| **extract_bits(x, lo, hi)** | Bits [lo..hi] as an int | extract(0xABCD, 4, 7) = 0xC |

### Builtin vs. portable

**Builtin** (GCC/Clang intrinsics):
- `__builtin_popcountll(x)` → `popcnt` instruction (1 cycle on modern x86)
- `__builtin_ctzll(x)` → `tzcnt` (1 cycle)
- `__builtin_clzll(x)` → `lzcnt` (1 cycle)

**Portable** (SWAR techniques from Hacker's Delight):
- `popcount64_portable` uses a sequence of ~12 arithmetic
  operations (mask, shift, add, multiply) that compute
  the popcount of a 64-bit word in parallel.
- `ctz64_portable` / `clz64_portable` use a simple loop
  (up to 64 iterations, but usually much fewer).
- `bit_reverse64_portable` uses a sequence of 6 swaps
  (at scales 1, 2, 4, 8, 16, 32 bits).

The builtins are ~5-10x faster than the portable versions
on x86-64 with POPCNT/TZCNT/LZCNT. On platforms without
these instructions (some ARM, older x86), GCC emits a
library call or an inline sequence — closer to the
portable cost.

### The SWAR popcount

The popcount SWAR algorithm works by summing pairs of
adjacent bits, then pairs of pairs, and so on:

```
x = 0b01_10_11_01_10_00_11_10   (8 bits example)
step 1: sum adjacent pairs
  01 -> 01, 10 -> 01, 11 -> 10, 01 -> 01, ...
  result: 01_01_10_01_01_00_10_01  (each 2-bit field has its pair-sum)
step 2: sum adjacent pairs of pairs
  ...
step 3: sum adjacent quads
  ...
```

For 64 bits, this takes 6 stages (each halving the
remaining bits). The final multiply (`* 0x0101010101010101`)
packs the byte sums into the top byte, which is the
result.

The magic: every stage operates on all bits in parallel
(SIMD Within A Register), so 64 bits are processed at
once. The whole popcount is ~15 instructions instead of
64 loop iterations.

### The bit reversal SWAR

Reverse a 64-bit word by swapping bit-groups in stages:

```
step 1: swap adjacent bits (within each pair)
  x = swap_adjacent(x)
step 2: swap adjacent 2-bit groups
  x = swap_pairs(x)
step 3: swap adjacent 4-bit groups
  x = swap_nibbles(x)
step 4: swap bytes
step 5: swap 16-bit halves
step 6: swap 32-bit halves
```

Each step is a mask + shift + OR:

```c
x = ((x >> 1) & 0x55...) | ((x & 0x55...) << 1);
```

After 6 steps, every bit has been reversed. The masks
(`0x55...`, `0x33...`, `0x0F...`, `0x00FF...`, `0x0000FFFF...`,
`0xFFFFFFFF`) select the alternating bits to move.

This is the same pattern used in FFT bit-reversal
permutation (Day 53). In fact, the FFT bit-reversal is
applied to indices `0..n-1` (which are `log2(n)` bits wide),
while this reverses the full 64 bits.

## Tests

The self-tests print `ok`/`FAIL`. There are 5 test groups
with ~30 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Popcount | Known values; all single-bit values give popcount 1 |
| 2. ctz/clz | Known values; clz(2^i) + i = 63, ctz(2^i) = i for all i |
| 3. Bit reversal | reverse(reverse(x)) = x for 7 test values |
| 4. Range ops | extract, set, clear, toggle on specific patterns |
| 5. Practical | Bitmap popcount; next-set-bit; highest pow2 |
| 6. Benchmark | Builtin vs. portable speed, ~5-10x speedup |

Test 2 is the structural check: for every `i` in 0..63,
`clz(2^i) + i = 63` and `ctz(2^i) = i`. This exhaustively
verifies the ctz/clz logic for single-bit inputs.

Test 6 is the benchmark: 1M iterations of each popcount
variant, report ns/call and speedup. Typical result on
modern x86-64 with POPCNT: builtin ~1ns, portable ~8-10ns,
speedup ~8-10x. The exact numbers depend on hardware.

## Implementation notes

- **`__builtin_popcountll` returns `int`**, not `uint64_t`.
  The result is always <= 64, so `int` is fine. But you
  might want to cast to `unsigned` for clarity.

- **`__builtin_ctzll(0)` and `__builtin_clzll(0)` are
  undefined behavior.** The demo guards against this by
  checking `x == 0` before calling. The portable versions
  define a return value (64) for `x == 0`, which is a
  reasonable sentinel.

- **`extract_bits` with `width >= 64` is special-cased.**
  Computing `(1ULL << 64)` is undefined behavior in C
  (shifting by the word width). The demo checks for this
  and returns the appropriate mask. Similarly for the
  other range functions.

- **`bit_reverse64` has no builtin.** There's no `__builtin_bit_reverse`.
  The portable SWAR version is what all implementations
  use (except architectures like ARM with an `rbit`
  instruction, which GCC may emit for the portable
  code). For 32-bit words, `__builtin_bitreverse32`
  exists in some GCC versions (13+); for 64-bit, use the
  portable version.

- **The benchmark uses `volatile`?** No — the `sum1` and
  `sum2` accumulators are `uint64_t` and used in a
  final comparison, so the compiler can't eliminate the
  loop entirely. GCC `-O2` may still optimize some of
  the multiplication patterns, but the popcount calls
  won't be eliminated (they're intrinsics, which the
  compiler respects).

- **Timing granularity is nanoseconds** via `clock_gettime(CLOCK_MONOTONIC)`.
  For 1M iterations of ~1ns each, the total is ~1ms — well
  above the timer's resolution (typically 10-100ns
  depending on OS). The measurement is reliable for
  comparing the two implementations.

- **The portable popcount returns `int`** while the
  builtin returns `int` as well (via `__builtin_popcountll`).
  Both fit in 7 bits (max 64), so `int` is fine.

- **The portable bit_reverse uses 6 stages** — one per
  power of two from 1 to 32. Each stage is a mask + shift
  + OR. The total is ~60 arithmetic operations, which
  is comparable to the popcount portable (also ~60 ops
  for a popcount of 64 bits, though the popcount has a
  multiply at the end).

- **No support for arbitrary-width bit reversal** (e.g.,
  reverse only the low 32 bits of a uint64). The demo
  reverses all 64 bits. For width-specific reversal, you'd
  mask to the desired width, then reverse, then shift.

- **`extract_bits` uses `uint64_t` for both input and
  output**, but the extracted value is at most `width` bits
  wide. For small widths (e.g., 4 bits), the result fits
  in a byte but is returned as `uint64_t`. Casting to
  `uint8_t` etc. is the caller's choice.

- **No `sign_extend` helper.** A common bit operation is
  "extract `width` bits and sign-extend to 64 bits" (useful
  for signed fields in packed structures). Not implemented.
  Adding it would be: `int64_t v = extract_bits(x, lo, hi); if
  (v & (1ULL << (width-1))) v |= ~((1ULL << width) - 1);`
  (with the standard care for width == 64).

- **The demo doesn't validate input ranges.** `extract_bits`
  with `lo > hi` returns garbage (undefined shift behavior).
  A production version would assert or return an error.
  For a demo, the tests use valid ranges.

- **No comparison with `_pdep_u32`/`_pdep_u64` (BMI2)**.
  These x86 instructions scatter bits from a source to
  positions selected by a mask. Useful for some bit
  packing but niche. Not needed here.

## What you can extend

- **Sign-extend helper**: `sign_extend(value, width)` that
  takes a `width`-bit unsigned value and returns a signed
  int with the same bit pattern. Common in parsing
  signed fields from bit-packed data.
- **Deposit / extract (PDEP / PEXT)**: x86 BMI2 instructions
  that gather/scatter bits based on a mask. Useful for
  fast bit packing.
- **Rotate left/right**: `rotl(x, n)` and `rotr(x, n)`
  (circular shift). GCC has `__builtin_rotateleft64`
  (C23) or use the shift-and-or idiom.
- **Next-power-of-2**: `next_pow2(n)` that rounds up to
  the next power of 2. Common in allocators and FFT
  padding.
- **Parity check**: `parity(x)` returning 1 if the number
  of set bits is odd, 0 if even. Can be computed from
  popcount: `popcount(x) & 1`. Or via XOR folding
  (parallel parity).
- **Bit-swap macro**: `swap_bits(x, i, j)` that swaps two
  bits in a word. Simple: `((x >> i) & 1) != ((x >> j) & 1)
  ? x ^ ((1ULL << i) | (1ULL << j)) : x`.
- **Comparison with `std::popcount` (C++20)** or Rust's
  `u64::count_ones()`: language-level equivalents that
  compile to the same instructions.
- **Benchmark with `-O0` vs `-O2`**: the builtin-vs-portable
  speedup is different without optimization (the portable
  loop doesn't get unrolled, the builtin is still one
  instruction). Worth knowing for build-config decisions.
- **SIMD versions**: use SSE/AVX to popcount 32 or 64
  bytes at once (with an algorithm like the Harley-Seal
  popcount). Much faster for bulk data.
- **A mini "explain this bit pattern" tool**: given a
  `uint64_t`, print the binary, popcount, ctz, clz,
  which nibbles are set, etc. Useful for debugging.

## Assumptions to verify

- **GCC or Clang compiler.** The builtins
  (`__builtin_popcountll`, `__builtin_ctzll`,
  `__builtin_clzll`) are GCC/Clang extensions. MSVC has
  different intrinsics (`_BitScanForward`, `_BitScanReverse`,
  `__popcnt64`) with different signatures. The demo
  falls back to portable if the builtins aren't declared
  (`__GNUC__` and `__clang__` checks).
- **`popcnt`, `tzcnt`, `lzcnt` instructions available on
  the target CPU.** The builtin compiles to these
  instructions if the compiler's `-march` allows them
  (e.g., `-march=native`, or `-mpopcnt` explicitly).
  Without them, GCC emits a library call (e.g.,
  `__popcountdi2` for popcount of a 64-bit value on
  targets without hardware popcount). The library call
  is ~5-10x slower than the hardware instruction. If
  the benchmark shows a small speedup, the CPU may not
  have the instruction enabled (check `-mpopcnt` flag).
- **`double` arithmetic in the benchmark is not the
  bottleneck.** The benchmark measures `(t1 - t0) / iters`,
  which is a double division. If the loop is very fast
  (~1ns per iteration), the division itself could be a
  significant fraction. For the builtin popcount, 1M
  iterations at 1ns = 1ms total, so the division is
  ~1ns — same order as the popcount. The reported
  ns/call might include the division cost. For a
  more accurate benchmark, use larger `iters` (e.g.,
  10M) or measure the total and divide once.
- **The test matrix is comprehensive but not exhaustive.**
  The popcount tests check specific values (0, 1, all-ones,
  0x55..., 0xAA..., single bits). The portable-vs-builtin
  comparison for ctz/clz checks all `1ULL << i` for i in
  0..63. The bit_reverse tests use 7 values (including
  patterns). A truly exhaustive test would check all 2^64
  values (impossible in reasonable time). The current
  tests cover the common edge cases.
- **The range operations are 32-bit-safe in the examples.**
  `extract_bits(0xABCD, 4, 7)` uses a 16-bit input value
  that fits in a `uint64_t`. The tests use small
  integers for readability. For 64-bit inputs, all
  the shift arithmetic should still work (as long as
  width <= 63, which the code checks).
- **No signed bit operations.** All operations treat
  values as unsigned `uint64_t`. Signed operations
  (arithmetic shift, sign extension) are not included.
  For signed bit manipulation, you'd cast `int64_t` to
  `uint64_t` before these operations, and cast back
  after.
- **The benchmark's "builtin vs portable" claim is
  for the *popcount* operation only.** The other
  operations (ctz, clz) have different builtin-vs-portable
  characteristics (ctz/clz builtins are often one
  instruction; portable is a loop). The bit_reverse
  operation has no builtin in standard C (GCC 13+
  has `__builtin_bitreverse64` for some targets, but
  not universally). The README's "5-10x faster"
  claim applies specifically to popcount on x86-64 with
  POPCNT.
- **Python 3.9+ is not relevant here** — this is C.

## Commit message

```
Day 103: bit_operations_demo — popcount, ctz, clz, bit reversal, range ops
```
