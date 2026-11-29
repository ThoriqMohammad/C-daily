# Day 81 — bit_vector

A **bit vector** (a.k.a. bitset or bitmap) is a compact array of bits with
addressable indices. It stores `n` bits in `ceil(n / 64)` 64-bit words, and
supports fast set / clear / flip / get, popcount, find-first, and bitwise
operations between vectors.

## Contents

- [What a bit vector is](#what-a-bit-vector-is)
- [Why it's a core primitive](#why-its-a-core-primitive)
- [Word granularity](#word-granularity)
- [Popcount](#popcount)
- [Find first set](#find-first-set)
- [Find first clear](#find-first-clear)
- [Bitwise operations and the last word](#bitwise-operations-and-the-last-word)

## What a bit vector is

A bit vector stores `n` booleans in `n` bits, packed 64 per word. Each bit is
addressed by index.

**Basic operations**

```c
bv_set(bv, i);    // set bit i to 1
bv_clear(bv, i);  // clear bit i to 0
bv_flip(bv, i);   // toggle bit i
bv_get(bv, i);    // read bit i
```

**Aggregates**

```c
bv_count(bv);             // how many bits are set
bv_find_first_set(bv);    // index of first set bit, or -1
bv_find_first_clear(bv);  // index of first clear bit, or -1
```

**Bitwise operations** (on two vectors of the same length)

```c
bv_and(a, b);  // bitwise AND
bv_or(a, b);   // bitwise OR
bv_xor(a, b);  // bitwise XOR
bv_not(a);     // bitwise NOT
```

**The tradeoff:** each operation costs a few more CPU cycles than a plain
`char[]` (shift, mask, memory access), but memory use is about 8x smaller.
For 10,000 elements a bit vector needs 157 words (1,256 bytes); a `char`
array needs 10,000 bytes. When the data really is just bits (bitmaps,
permissions, Bloom filters), the memory savings dominate.

## Why it's a core primitive

Almost every structure that answers "is this position set?" uses a bit vector
underneath:

| Higher-level structure        | Uses a bit vector for                  |
|-------------------------------|----------------------------------------|
| `bloom_filter` (Day 42)       | bit array + hash indices               |
| `bit_trie` (Day 71)           | branching on bit values                |
| Hash sets                     | membership bitmap                      |
| Filesystem block allocation   | which blocks are free                  |
| OS page tables                | dirty / used pages                     |
| Compilers                     | register-allocation liveness           |
| NUMA / CPU affinity           | CPU and memory masks                   |
| `select` / `poll` fd sets     | which file descriptors to watch        |

Learning the bit vector means understanding all of these at the
implementation level, not just the abstraction.

## Word granularity

Bits are stored in `uint64_t` words. Accessing bit `i`:

```c
word_index = i / 64;
bit_index  = i % 64;
bit        = (bv->words[word_index] >> bit_index) & 1;
```

Setting a bit is similar:

```c
bv->words[word_index] |= (1ULL << bit_index);
```

The compiler turns `/ 64` and `% 64` into `>> 6` and `& 63`, so this is fast:
roughly 3 cycles on x86-64 when the word is in cache.

`nbits` is not necessarily a multiple of 64, so the last word has **padding
bits** beyond `nbits`. This implementation keeps them zero and masks them
where needed (see [below](#bitwise-operations-and-the-last-word)).

## Popcount

Counting set bits in a word is common enough that CPUs have an instruction
for it:

- **x86-64:** `popcnt` (introduced alongside SSE4.2)
- **ARM:** NEON `cnt` (per byte, summed afterwards)
- **GCC / Clang:** `__builtin_popcountll`

With the right target flags (e.g. `-mpopcnt` or `-march=native`) the builtin
compiles to a single `popcnt`. Without them the compiler falls back to a
software routine. A portable fallback (SWAR, "SIMD within a register") counts
a 64-bit word in about 12 arithmetic operations. The demo uses the builtin,
with a SWAR fallback for non-GCC compilers.

## Find first set

Finding the first set bit in a word uses count-trailing-zeros (`ctz`):

- **x86-64:** `tzcnt` (BMI1) or `bsf` (older)
- **ARM:** `rbit` + `clz`
- **GCC / Clang:** `__builtin_ctzll`

Pseudocode:

```text
for each word in words:
    if word != 0:
        return word_index * 64 + ctz(word)
return -1
```

The `word != 0` check skips empty words with a single branch. On a sparse
vector the cost is O(words up to the first set bit), often just one word.

## Find first clear

Same trick, applied to the inverted word:

```text
for each word in words:
    if ~word != 0:
        return word_index * 64 + ctz(~word)
return -1
```

This is the allocation primitive: if the vector tracks free blocks in a
filesystem, "find first clear" gives the next one. The `~word != 0` check is
the same skip-empty-words optimization on the complement.

> **Watch the padding:** padding bits in the last word are 0, so `~word` sees
> them as clear. Check that the returned index is `< nbits`, otherwise return
> -1.

## Bitwise operations and the last word

AND, OR and XOR apply the operation word by word. The only subtlety is the
last word, whose padding bits must stay zero or the result would contain
garbage beyond `nbits`.

- `bv_and`, `bv_or`: no mask needed. AND can't set a bit that wasn't set in
  the inputs, and OR just inherits padding bits that are already zero.
- `bv_xor`, `bv_not`: mask required. `bv_not` flips padding zeros to ones,
  and `bv_xor` can too if either input's padding is dirty.

```c
if (a->nbits % 64 != 0) {
    uint64_t mask = (1ULL << (a->nbits % 64)) - 1;
    r->words[nwords - 1] &= mask;
}
```
