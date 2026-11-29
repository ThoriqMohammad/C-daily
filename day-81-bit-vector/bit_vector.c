/* bit_vector.c
 *
 * Step order (what this program does):
 *
 *   1. Define the bit_vector struct: a uint64_t* array of
 *      words, plus a bit count. All operations address bits
 *      by index, but storage is word-granular.
 *   2. Implement the basic operations:
 *      a. bv_create(nbits)   -> allocate a vector with nbits capacity
 *      b. bv_destroy(bv)     -> free
 *      c. bv_set(bv, i)      -> set bit i to 1
 *      d. bv_clear(bv, i)    -> clear bit i to 0
 *      e. bv_get(bv, i)      -> read bit i
 *      f. bv_flip(bv, i)     -> toggle bit i
 *   3. Implement the aggregate operations:
 *      g. bv_count(bv)       -> number of set bits (popcount)
 *      h. bv_find_first_set -> index of first set bit, or -1
 *      i. bv_find_first_clear -> index of first clear bit
 *   4. Implement bitwise operations between two vectors:
 *      AND, OR, XOR, NOT (lengths must match for bitwise ops)
 *   5. Implement growable resize: bv_resize(bv, new_nbits)
 *   6. Test all operations with edge cases:
 *      - size 0, size 1, size not multiple of 64
 *      - boundary bits (bit 0, bit n-1, bit n)
 *      - cross-word operations
 *      - popcount and find_first on known patterns
 *
 * What a bit vector is:
 *
 *   A bit vector (also called a bitset or bitmap) is a compact
 *   array of bits. Each bit is addressable as an index, and
 *   the whole thing takes ceil(n / 8) bytes.
 *
 *   Compare to `char bits[n]`: same semantics, 8x more memory.
 *   For a set of 10,000 elements, a bit vector uses 1,250 bytes;
 *   a char array uses 10,000 bytes.
 *
 *   The tradeoff is access speed: setting or reading a single
 *   bit requires a shift, a mask, and a memory read. Reading
 *   a char is one memory read. On modern hardware the bit ops
 *   are essentially free — a handful of cycles — so the
 *   memory savings usually win.
 *
 * Where bit vectors are used:
 *
 *   - Filesystem block allocation (ext4, XFS, Btrfs)
 *   - Page tables in the OS (physical pages, dirty pages)
 *   - Permission masks (capabilities, ACLs)
 *   - Bloom filters (Day 42)
 *   - Bit tries (Day 71)
 *   - Hash set implementations (boost::dynamic_bitset,
 *     Rust's bit-set crate)
 *   - Compilers (register allocation liveness)
 *   - Compressible bitmaps (Roaring bitmaps are a
 *     higher-level structure built on top of bit vectors)
 *
 * What this implementation does NOT do:
 *   - Roaring bitmaps (compressed sparse bitmaps)
 *   - Thread-safe operations
 *   - Iteration over all set bits (via a find_next API)
 *   - Bulk operations like count_range [a, b]
 *   Each is a real extension; none are needed to understand
 *   the core data structure.
 *
 * Usage:
 *   ./bit_vector                run self-tests
 *
 * Skills practiced:
 *   - Bit manipulation (shift, mask, xor)
 *   - Word-granular indexing of bit-granular data
 *   - __builtin_popcount, __builtin_ctz, __builtin_clz
 *   - Dynamic array resizing with reallocation
 *   - Testing bit-level boundary conditions
 *   - Comparing to higher-level data structures built on bits
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

/* ---------- bit vector structure ---------- */

typedef struct
{
    uint64_t *words;     /* packed bit storage */
    size_t    nbits;     /* number of usable bits */
    size_t    capacity;  /* number of usable bits allocated */
} bit_vector;

/* ---------- helpers ---------- */

/* Word index and bit-in-word index for a given bit position */
static inline size_t word_of(size_t i)   { return i / 64; }
static inline size_t bit_in_word(size_t i) { return i % 64; }

/* Number of 64-bit words needed for nbits bits */
static inline size_t words_for(size_t nbits) { return (nbits + 63) / 64; }

/* Count set bits in a 64-bit word. Uses the CPU's popcount
 * instruction if available, else a portable fallback. */
static inline int popcount64(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(x);
#else
    /* Portable fallback: SWAR popcount (Hacker's Delight 5-2) */
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (int)((x * 0x0101010101010101ULL) >> 56);
#endif
}

/* Count trailing zeros: position of the lowest set bit.
 * Returns 64 if x == 0. */
static inline int ctz64(uint64_t x)
{
    if (x == 0) return 64;
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(x);
#else
    int n = 0;
    while ((x & 1) == 0) { x >>= 1; n++; }
    return n;
#endif
}

/* Count leading zeros: position of the highest set bit,
 * counted from the top. Returns 64 if x == 0. */
static inline int clz64(uint64_t x)
{
    if (x == 0) return 64;
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_clzll(x);
#else
    int n = 0;
    uint64_t mask = 1ULL << 63;
    while ((x & mask) == 0) { mask >>= 1; n++; }
    return n;
#endif
}

/* ---------- create / destroy / resize ---------- */

bit_vector *bv_create(size_t nbits)
{
    bit_vector *bv = malloc(sizeof(*bv));
    if (!bv) { perror("malloc"); exit(EXIT_FAILURE); }

    size_t nwords = words_for(nbits);
    /* calloc zeroes the words, so all bits start as 0 */
    bv->words = (nwords > 0) ? calloc(nwords, sizeof(uint64_t)) : NULL;
    if (nwords > 0 && !bv->words)
    {
        perror("calloc");
        free(bv);
        exit(EXIT_FAILURE);
    }

    bv->nbits = nbits;
    bv->capacity = nbits;
    return bv;
}

void bv_destroy(bit_vector *bv)
{
    if (!bv) return;
    free(bv->words);
    free(bv);
}

/* Resize to new_nbits. If growing, new bits are zero.
 * If shrinking, bits beyond new_nbits are discarded. */
void bv_resize(bit_vector *bv, size_t new_nbits)
{
    if (new_nbits == bv->nbits) return;

    size_t old_words = words_for(bv->nbits);
    size_t new_words = words_for(new_nbits);

    if (new_words > old_words)
    {
        uint64_t *new_words_ptr = realloc(bv->words,
                                          new_words * sizeof(uint64_t));
        if (!new_words_ptr)
        {
            perror("realloc");
            exit(EXIT_FAILURE);
        }
        bv->words = new_words_ptr;

        /* Zero the newly-added words */
        for (size_t i = old_words; i < new_words; i++)
            bv->words[i] = 0;
    }
    /* If shrinking, we keep the words allocated (capacity stays
     * large enough for future grows without realloc). */

    bv->nbits = new_nbits;
    if (bv->capacity < new_nbits) bv->capacity = new_nbits;

    /* If the new nbits cuts off bits in the last word, clear
     * those trailing bits so that popcount doesn't see them. */
    size_t last_word = words_for(new_nbits);
    if (last_word > 0 && new_nbits % 64 != 0)
    {
        size_t bits_in_last = new_nbits % 64;
        uint64_t mask = (1ULL << bits_in_last) - 1;
        bv->words[last_word - 1] &= mask;
    }
}

/* ---------- single-bit operations ---------- */

void bv_set(bit_vector *bv, size_t i)
{
    if (i >= bv->nbits) return;
    bv->words[word_of(i)] |= (1ULL << bit_in_word(i));
}

void bv_clear(bit_vector *bv, size_t i)
{
    if (i >= bv->nbits) return;
    bv->words[word_of(i)] &= ~(1ULL << bit_in_word(i));
}

void bv_flip(bit_vector *bv, size_t i)
{
    if (i >= bv->nbits) return;
    bv->words[word_of(i)] ^= (1ULL << bit_in_word(i));
}

int bv_get(const bit_vector *bv, size_t i)
{
    if (i >= bv->nbits) return 0;
    return (int)((bv->words[word_of(i)] >> bit_in_word(i)) & 1);
}

/* ---------- aggregate operations ---------- */

/* Count of set bits across the whole vector. Iterates over
 * all words with popcount; O(n/64). */
size_t bv_count(const bit_vector *bv)
{
    size_t total = 0;
    size_t nwords = words_for(bv->nbits);
    for (size_t i = 0; i < nwords; i++)
        total += popcount64(bv->words[i]);
    return total;
}

/* Index of first set bit, or (size_t)-1 if none.
 * Uses ctz to skip 64 bits at a time. */
size_t bv_find_first_set(const bit_vector *bv)
{
    size_t nwords = words_for(bv->nbits);
    for (size_t w = 0; w < nwords; w++)
    {
        if (bv->words[w] != 0)
        {
            size_t base = w * 64;
            int offset = ctz64(bv->words[w]);
            size_t idx = base + (size_t)offset;
            if (idx < bv->nbits) return idx;
            return (size_t)-1;
        }
    }
    return (size_t)-1;
}

/* Index of first clear (zero) bit, or (size_t)-1 if all set.
 * Uses ctz on the inverted word. */
size_t bv_find_first_clear(const bit_vector *bv)
{
    size_t nwords = words_for(bv->nbits);
    for (size_t w = 0; w < nwords; w++)
    {
        uint64_t inv = ~bv->words[w];
        if (inv != 0)
        {
            size_t base = w * 64;
            int offset = ctz64(inv);
            size_t idx = base + (size_t)offset;
            if (idx < bv->nbits) return idx;
        }
    }
    return (size_t)-1;
}

/* ---------- bitwise operations ---------- */

/* These require equal lengths. A production implementation
 * would handle mismatched lengths by treating the shorter one
 * as zero-extended; we require equal lengths for simplicity. */

bit_vector *bv_and(const bit_vector *a, const bit_vector *b)
{
    if (a->nbits != b->nbits) return NULL;
    bit_vector *r = bv_create(a->nbits);
    size_t nwords = words_for(a->nbits);
    for (size_t i = 0; i < nwords; i++)
        r->words[i] = a->words[i] & b->words[i];
    return r;
}

bit_vector *bv_or(const bit_vector *a, const bit_vector *b)
{
    if (a->nbits != b->nbits) return NULL;
    bit_vector *r = bv_create(a->nbits);
    size_t nwords = words_for(a->nbits);
    for (size_t i = 0; i < nwords; i++)
        r->words[i] = a->words[i] | b->words[i];
    return r;
}

bit_vector *bv_xor(const bit_vector *a, const bit_vector *b)
{
    if (a->nbits != b->nbits) return NULL;
    bit_vector *r = bv_create(a->nbits);
    size_t nwords = words_for(a->nbits);
    for (size_t i = 0; i < nwords; i++)
        r->words[i] = a->words[i] ^ b->words[i];
    /* Clear trailing bits beyond nbits */
    if (a->nbits % 64 != 0)
    {
        size_t bits_in_last = a->nbits % 64;
        uint64_t mask = (1ULL << bits_in_last) - 1;
        r->words[nwords - 1] &= mask;
    }
    return r;
}

bit_vector *bv_not(const bit_vector *a)
{
    bit_vector *r = bv_create(a->nbits);
    size_t nwords = words_for(a->nbits);
    for (size_t i = 0; i < nwords; i++)
        r->words[i] = ~a->words[i];
    /* Clear trailing bits beyond nbits */
    if (a->nbits % 64 != 0)
    {
        size_t bits_in_last = a->nbits % 64;
        uint64_t mask = (1ULL << bits_in_last) - 1;
        r->words[nwords - 1] &= mask;
    }
    return r;
}

/* ---------- debug printing ---------- */

void bv_print(const char *label, const bit_vector *bv)
{
    printf("%-12s [", label ? label : "");
    for (size_t i = 0; i < bv->nbits; i++)
        putchar(bv_get(bv, i) ? '1' : '0');
    printf("]\n");
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_basic(void)
{
    printf("Test 1: basic set/get/clear/flip\n");

    bit_vector *bv = bv_create(100);

    check("bit 0 is clear initially", bv_get(bv, 0) == 0);
    check("bit 99 is clear initially", bv_get(bv, 99) == 0);

    bv_set(bv, 0);
    check("after set, bit 0 is 1", bv_get(bv, 0) == 1);

    bv_set(bv, 63);
    check("bit 63 (last bit of word 0) is 1", bv_get(bv, 63) == 1);

    bv_set(bv, 64);
    check("bit 64 (first bit of word 1) is 1", bv_get(bv, 64) == 1);

    bv_set(bv, 99);
    check("bit 99 (last bit) is 1", bv_get(bv, 99) == 1);

    bv_clear(bv, 0);
    check("after clear, bit 0 is 0", bv_get(bv, 0) == 0);

    bv_flip(bv, 0);
    check("after flip, bit 0 is 1", bv_get(bv, 0) == 1);

    bv_flip(bv, 0);
    check("after flip again, bit 0 is 0", bv_get(bv, 0) == 0);

    /* Out-of-bounds: should be safe no-op / return 0 */
    bv_set(bv, 100);
    check("setting out-of-bounds bit is no-op", bv_get(bv, 100) == 0);

    bv_destroy(bv);
    printf("\n");
}

static void test_count(void)
{
    printf("Test 2: popcount\n");

    bit_vector *bv = bv_create(100);
    check("empty vector has 0 bits set", bv_count(bv) == 0);

    bv_set(bv, 0);
    check("after 1 set, count is 1", bv_count(bv) == 1);

    bv_set(bv, 50);
    bv_set(bv, 99);
    check("after 3 sets, count is 3", bv_count(bv) == 3);

    /* Set every bit; count should be 100 */
    for (size_t i = 0; i < 100; i++)
        bv_set(bv, i);
    check("all set, count is 100", bv_count(bv) == 100);

    bv_destroy(bv);
    printf("\n");
}

static void test_find(void)
{
    printf("Test 3: find first set / first clear\n");

    bit_vector *bv = bv_create(200);

    check("empty vector: first set is -1",
          bv_find_first_set(bv) == (size_t)-1);
    check("empty vector: first clear is 0",
          bv_find_first_clear(bv) == 0);

    bv_set(bv, 37);
    check("after set(37), first set is 37",
          bv_find_first_set(bv) == 37);
    check("still first clear is 0",
          bv_find_first_clear(bv) == 0);

    /* Fill 0..99, first clear should be 100 */
    for (size_t i = 0; i < 100; i++)
        bv_set(bv, i);
    check("after setting 0..99, first clear is 100",
          bv_find_first_clear(bv) == 100);

    /* Clear everything, first set should be -1 */
    for (size_t i = 0; i < 200; i++)
        bv_clear(bv, i);
    check("after clearing all, first set is -1",
          bv_find_first_set(bv) == (size_t)-1);

    bv_destroy(bv);
    printf("\n");
}

static void test_bitwise(void)
{
    printf("Test 4: bitwise operations\n");

    bit_vector *a = bv_create(10);
    bit_vector *b = bv_create(10);

    /* a = 1111100000 */
    for (size_t i = 0; i < 5; i++) bv_set(a, i);
    /* b = 1010101010 */
    for (size_t i = 0; i < 10; i += 2) bv_set(b, i);

    bit_vector *and_v = bv_and(a, b);
    bit_vector *or_v  = bv_or(a, b);
    bit_vector *xor_v = bv_xor(a, b);
    bit_vector *not_v = bv_not(a);

    bv_print("a", a);
    bv_print("b", b);
    bv_print("a AND b", and_v);
    bv_print("a OR b", or_v);
    bv_print("a XOR b", xor_v);
    bv_print("NOT a", not_v);

    /* a = bits 0..4; b = even bits 0,2,4,6,8
     * a AND b: bits 0,2,4 = 1010100000... wait, need to compute
     * Let me just count:
     *   a AND b: positions in both a and b: 0, 2, 4 -> 3 bits
     *   a OR b:  positions in a or b: 0..4 union {0,2,4,6,8} = 0,1,2,3,4,6,8 -> 7 bits
     *   a XOR b: positions in exactly one: 1,3,5,6,7,8,9 -> check: a has 0-4, b has 0,2,4,6,8
     *            a xor b = {1,3,5,6,7,8,9} -> 7 bits... hmm let me recount.
     *            a = {0,1,2,3,4}, b = {0,2,4,6,8}
     *            xor = {0^0, 1, 2^2, 3, 4^4, 6, 8} = {1,3,5,6,7,8,9} -> 7 bits
     *   NOT a: bits 5..9 (10 bits total, 5 in a) -> 5 bits
     */

    check("AND has 3 bits", bv_count(and_v) == 3);
    check("OR has 7 bits",  bv_count(or_v) == 7);
    check("XOR has 7 bits", bv_count(xor_v) == 7);
    check("NOT has 5 bits", bv_count(not_v) == 5);

    /* AND should be bits 0, 2, 4 */
    check("AND bit 0 set", bv_get(and_v, 0));
    check("AND bit 1 clear", !bv_get(and_v, 1));
    check("AND bit 2 set", bv_get(and_v, 2));

    bv_destroy(a);
    bv_destroy(b);
    bv_destroy(and_v);
    bv_destroy(or_v);
    bv_destroy(xor_v);
    bv_destroy(not_v);
    printf("\n");
}

static void test_resize(void)
{
    printf("Test 5: resize\n");

    bit_vector *bv = bv_create(10);
    bv_set(bv, 5);
    check("size 10, bit 5 set", bv_get(bv, 5));

    bv_resize(bv, 20);
    check("after grow, size is 20", bv->nbits == 20);
    check("bit 5 still set after grow", bv_get(bv, 5));
    check("new bits (15) are clear", bv_get(bv, 15) == 0);

    bv_set(bv, 19);
    check("bit 19 settable after grow", bv_get(bv, 19));

    bv_resize(bv, 5);
    check("after shrink, size is 5", bv->nbits == 5);
    check("bit 5 out of bounds now", bv_get(bv, 5) == 0);

    bv_destroy(bv);
    printf("\n");
}

static void test_edge_sizes(void)
{
    printf("Test 6: edge sizes\n");

    /* Size 0: should work but do nothing */
    bit_vector *bv = bv_create(0);
    check("size 0: count is 0", bv_count(bv) == 0);
    check("size 0: first set is -1",
          bv_find_first_set(bv) == (size_t)-1);
    bv_destroy(bv);

    /* Size 1 */
    bv = bv_create(1);
    check("size 1: bit 0 clear", bv_get(bv, 0) == 0);
    bv_set(bv, 0);
    check("size 1: after set, count is 1", bv_count(bv) == 1);
    bv_destroy(bv);

    /* Size 64 (exactly one word) */
    bv = bv_create(64);
    for (size_t i = 0; i < 64; i++) bv_set(bv, i);
    check("size 64: all set, count is 64", bv_count(bv) == 64);
    check("size 64: first set is 0", bv_find_first_set(bv) == 0);
    bv_destroy(bv);

    /* Size 65 (one full word + 1 bit) */
    bv = bv_create(65);
    bv_set(bv, 64);
    check("size 65: bit 64 set, count is 1", bv_count(bv) == 1);
    check("size 65: first set is 64", bv_find_first_set(bv) == 64);
    bv_destroy(bv);

    /* Size 129 (crosses two full words + 1 bit) */
    bv = bv_create(129);
    bv_set(bv, 128);
    check("size 129: bit 128 set, count is 1", bv_count(bv) == 1);
    bv_destroy(bv);

    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("           BIT VECTOR               \n");
    printf("====================================\n\n");

    test_basic();
    test_count();
    test_find();
    test_bitwise();
    test_resize();
    test_edge_sizes();

    printf("All tests complete.\n");
    return 0;
}
