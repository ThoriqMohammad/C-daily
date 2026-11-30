# Day 81 — bit_vector

A compact, resizable **bit vector** (bitset) in C: `n` booleans packed 64 per
`uint64_t` word, with set / clear / flip / get, popcount, find-first, and
bitwise operations between vectors.

Memory is about 8x smaller than a `char[]`; each access costs a shift and a
mask. For 10,000 elements that is 157 words (1,256 bytes) instead of 10,000
bytes.

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o bit_vector bit_vector.c
./bit_vector
```

Runs six self-tests and prints `ok` / `FAIL` for each. No dependencies. Uses
GCC/Clang builtins for popcount, ctz and clz, with portable fallbacks for
other compilers.

## API

| Group      | Functions                                                    |
|------------|--------------------------------------------------------------|
| Single bit | `bv_set(bv, i)` `bv_clear(bv, i)` `bv_flip(bv, i)` `bv_get(bv, i)` |
| Aggregates | `bv_count(bv)` `bv_find_first_set(bv)` `bv_find_first_clear(bv)` |
| Bitwise    | `bv_and(a, b)` `bv_or(a, b)` `bv_xor(a, b)` `bv_not(a)`      |
| Size       | `bv_resize(bv, n)`                                           |

- `bv_find_first_set` / `bv_find_first_clear` return the index, or `-1`.
- Bitwise operations take two vectors of the same length.
- Out-of-bounds indices are a no-op (writes) or return 0 (reads).

## How it works

### Layout and indexing

Bit `i` lives in word `i / 64` at position `i % 64`, **LSB-first**: bit 0 is
the least significant bit of word 0. This matches `fd_set` and most filesystem
bitmaps.

```c
word_index = i / 64;
bit_index  = i % 64;
bit = (bv->words[word_index] >> bit_index) & 1;   // get
bv->words[word_index] |= (1ULL << bit_index);     // set
```

The compiler turns `/ 64` and `% 64` into `>> 6` and `& 63`.

### Padding bits and the last word

`nbits` is rarely a multiple of 64, so the last word has **padding bits**
beyond `nbits`. The invariant: *padding bits are always zero.*

| Operation          | Can it dirty the padding?                      | Mask needed? |
|--------------------|------------------------------------------------|--------------|
| `bv_and`           | No, AND can only clear bits                    | No           |
| `bv_or`            | Only if an input was already dirty             | No           |
| `bv_xor`, `bv_not` | Yes, `bv_not` turns padding zeros into ones    | **Yes**      |
| `bv_resize` (down) | Yes, bits past the new `nbits` are still stored| **Yes**      |

```c
if (a->nbits % 64 != 0) {
    uint64_t mask = (1ULL << (a->nbits % 64)) - 1;
    r->words[nwords - 1] &= mask;
}
```

Dirty padding corrupts `bv_count` and `bv_find_first_set`.

### Builtins and fallbacks

| Operation        | GCC / Clang builtin    | x86-64          | ARM            |
|------------------|------------------------|-----------------|----------------|
| popcount         | `__builtin_popcountll` | `popcnt`        | NEON `cnt` + sum |
| count trailing 0 | `__builtin_ctzll`      | `tzcnt` / `bsf` | `rbit` + `clz` |
| count leading 0  | `__builtin_clzll`      | `lzcnt` / `bsr` | `clz`          |

- The builtin only becomes a single `popcnt` with the right target flags
  (`-mpopcnt` or `-march=native`). Otherwise the compiler emits a software
  routine.
- The fallbacks (SWAR popcount, manual ctz) are for MSVC and embedded
  toolchains. They work but are several times slower.
- `ctz(0)` and `clz(0)` are **undefined** for the builtins, so the code checks
  `x == 0` first. The fallbacks return 64 for zero, which the caller must
  handle.

### Find first set / clear

```text
for each word in words:
    if word != 0:                       // find first clear: if ~word != 0
        return word_index * 64 + ctz(word)   // ... ctz(~word)
return -1
```

The `!= 0` test skips empty words with one branch, so a sparse vector costs
O(words up to the first set bit), often one word. Find-first-clear is the
allocation primitive: with a bitmap of free blocks, it returns the next free
one.

> **Watch the padding:** padding bits are 0, so `~word` sees them as clear.
> Find-first-clear must check that the result is `< nbits`, otherwise return
> `-1`.

### Resize and capacity

`nbits` is how many bits are addressable; `capacity` is how many are
allocated. Shrinking only lowers `nbits` (and masks the last word), so a later
grow back up to the old size doesn't reallocate. A production version might
`realloc` down to save memory.

## Design notes

- **`calloc`, not `malloc`.** Zeroed memory means no spurious set bits.
- **Silent out-of-bounds.** No-op / return 0 keeps callers simple but can hide
  bugs; a production version might assert or return an error.
- **Not thread-safe.** Two threads calling `bv_set` on the same word race.
  Use a lock or atomics (C11 `atomic_fetch_or`, or GCC's
  `__atomic_fetch_or`).

## Tests

| Test           | Verifies                                                    |
|----------------|-------------------------------------------------------------|
| 1. Basic       | set/clear/flip/get at bits 0, 63, 64, 99; out-of-bounds     |
| 2. Count       | popcount on empty, partial and full vectors                 |
| 3. Find        | find-first-set / clear on known patterns                    |
| 4. Bitwise     | AND / OR / XOR / NOT with known results                     |
| 5. Resize      | grow and shrink keep or discard bits correctly              |
| 6. Edge sizes  | `n` = 0, 1, 64, 65, 129                                     |

Test 6 matters most: word-boundary bugs live at `n = 64` (exactly one word)
and `n = 65` (one word plus one bit), and show up as crashes or wrong counts.

## Where bit vectors show up

| Structure / system        | Use                                                  |
|---------------------------|------------------------------------------------------|
| `bloom_filter` (Day 42)   | bit array + hash indices                             |
| `bit_trie` (Day 71)       | branching on bit values                              |
| Filesystems (e.g. ext4)   | per-block-group free-block bitmaps                   |
| Page tables               | present / dirty / accessed flag bits per entry       |
| Linux capabilities        | permission bitmasks (`CAP_NET_ADMIN`, ...)           |
| `select` / `poll`         | `fd_set` is a fixed bit vector (hence `FD_SETSIZE` = 1024) |
| Compilers                 | register-allocation liveness sets                    |
| Coverage-guided fuzzing   | coverage bitmaps, one bit per edge or branch seen    |

## Extensions

- Range operations: `bv_set_range`, `bv_clear_range`, `bv_count_range`
- `bv_find_next_set(from)` to iterate over all set bits
- `bv_select(k)`: index of the k-th set bit
- Zero-extending bitwise ops for vectors of different lengths
- Atomic bitset for lock-free set / clear
- Roaring-style compression for sparse vectors
- `mmap` the raw words to a file (Day 41)
- Compile a C++ `std::bitset` version and benchmark against it

## Skills practiced

Bit manipulation (shift, mask, xor, popcount) · word-granular indexing ·
CPU builtins and portable fallbacks · dynamic resizing with `realloc` ·
word-boundary testing
