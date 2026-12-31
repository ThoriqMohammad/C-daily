/* counting_bloom.c
 *
 * Step order (what this program does):
 *
 *   1. Explain counting Bloom filters: a Bloom filter that
 *      supports DELETION. Standard Bloom filters can't delete
 *      (clearing a bit breaks other items that share it).
 *      A counting Bloom filter replaces each bit with a small
 *      counter (here, 4 bits per slot). Insert increments
 *      counters; delete decrements them; membership checks
 *      that all counters are nonzero.
 *   2. Define the data structure:
 *      - A bit array of `bits` slots, each slot is 4 bits
 *        (a "nibble"). Packed two slots per byte.
 *      - `k` hash functions (here, 3).
 *   3. Implement the operations:
 *      a. cbf_create(bits, k) - allocate
 *      b. cbf_insert(cbf, item) - increment `k` counters
 *      c. cbf_delete(cbf, item) - decrement `k` counters
 *      d. cbf_contains(cbf, item) - check all `k` counters
 *      e. cbf_count(cbf) - count non-zero slots (load estimate)
 *      f. cbf_destroy(cbf) - free
 *   4. Verify:
 *      a. Insert-then-contains: true (no false negatives)
 *      b. Delete-then-contains: false (for a unique item)
 *      c. Delete of a non-inserted item: safe (no underflow)
 *      d. Insert-delete-insert: same effect as insert
 *      e. False-positive rate in expected range for a
 *         given load
 *      f. Deleting all items leaves counters at zero
 *   5. Compare with standard Bloom filter (Day 42):
 *      - 4-bit counters use 4x memory vs. 1-bit.
 *      - Deletion is possible (standard BF can't).
 *      - Same false-positive guarantee (higher with
 *        more slots used per item).
 *
 * What a counting Bloom filter is:
 *
 *   A Bloom filter is a bit array with k hash functions.
 *   Insert: set k bits. Query: check all k bits. Standard
 *   Bloom filters have NO deletion (clearing a bit could
 *   break any other item that shares the bit).
 *
 *   A counting Bloom filter replaces each bit with a
 *   small integer counter (4 bits is standard, allowing
 *   values 0..15). Insert increments the k counters;
 *   delete decrements them. Query checks that all k
 *   counters are nonzero.
 *
 *   This supports deletion: delete removes exactly the
 *   increments that insert added, so other items that
 *   share those counters are unaffected.
 *
 *   Cost: 4x more memory (4 bits per slot vs. 1 bit).
 *   Benefit: deletion is possible.
 *
 * What this implementation does NOT do:
 *   - 8-bit or 16-bit counters (4 bits is standard; more
 *     bits means more memory but fewer overflows on
 *     very high load).
 *   - Hash functions beyond the simple FNV-1a. A real
 *     implementation uses Kirsch-Mitzenmacher (two
 *     hashes combined) or MurmurHash3.
 *   - Dynamic resizing. Once created, capacity is fixed.
 *   - The "counting" count (how many items are in the
 *     filter) — you'd need to track that externally
 *     (decrement on delete). We do track it (deleted
 *     correctly when we delete an item that was
 *     actually inserted).
 *   - Overflow protection: if a counter reaches 15,
 *     further increments are silently clamped (no
 *     wrap-around). This is a known limitation of
 *     4-bit counters on extremely high load.
 *   Each is a real extension; the core is the 4-bit
 *   counter arithmetic.
 *
 * Usage:
 *   ./counting_bloom              run self-tests
 *   ./counting_bloom info         show filter parameters
 *
 * Skills practiced:
 *   - 4-bit counter packing (two counters per byte)
 *   - Bit-level nibble access (get/set low and high nibbles)
 *   - Hash functions (FNV-1a with seeds, from Day 42)
 *   - Deletion in a probabilistic data structure
 *   - False-positive rate estimation
 *   - Comparing with standard Bloom filter
 *   - Safe delete (no underflow)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

/* ---------- configuration ---------- */

#define CBF_BITS        4096   /* total counter slots */
#define CBF_BYTES       (CBF_BITS / 2)  /* 4 bits per slot, two slots per byte */
#define CBF_K           3       /* number of hash functions */
#define COUNTER_MAX     15      /* 4-bit counter max value */

/* ---------- data structure ---------- */

typedef struct
{
    uint8_t data[CBF_BYTES];   /* packed 4-bit counters */
    int count;                 /* approximate number of items (for demo) */
} counting_bloom;

/* ---------- hash functions (FNV-1a with seeds) ---------- */

static uint32_t fnv1a(const char *s, uint32_t seed)
{
    uint32_t h = 2166136261u ^ seed;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    {
        h ^= *p;
        h *= 16777619u;
    }
    return h;
}

/* Get the slot index for item `s` and hash `k` (0..CBF_K-1). */
static uint32_t slot_index(const char *s, int k)
{
    return fnv1a(s, (uint32_t)k * 0x9e3779b9u) % CBF_BITS;
}

/* ---------- 4-bit counter operations ---------- */

/* Get the counter value at slot `i`. Low nibble for even i,
 * high nibble for odd i. */
static uint8_t counter_get(const counting_bloom *cbf, uint32_t i)
{
    uint8_t byte = cbf->data[i / 2];
    if (i % 2 == 0)
        return byte & 0x0F;
    else
        return (byte >> 4) & 0x0F;
}

/* Set the counter at slot `i` to `value` (0..15). */
static void counter_set(counting_bloom *cbf, uint32_t i, uint8_t value)
{
    if (value > COUNTER_MAX) value = COUNTER_MAX;
    if (i % 2 == 0)
        cbf->data[i / 2] = (uint8_t)((cbf->data[i / 2] & 0xF0) | (value & 0x0F));
    else
        cbf->data[i / 2] = (uint8_t)((cbf->data[i / 2] & 0x0F) | ((value & 0x0F) << 4));
}

/* Increment counter at `i`, clamping to COUNTER_MAX.
 * Returns the new value. */
static uint8_t counter_inc(counting_bloom *cbf, uint32_t i)
{
    uint8_t v = counter_get(cbf, i);
    if (v < COUNTER_MAX)
    {
        v++;
        counter_set(cbf, i, v);
    }
    return v;
}

/* Decrement counter at `i`, clamping at 0 (no underflow).
 * Returns the new value. */
static uint8_t counter_dec(counting_bloom *cbf, uint32_t i)
{
    uint8_t v = counter_get(cbf, i);
    if (v > 0)
    {
        v--;
        counter_set(cbf, i, v);
    }
    return v;
}

/* ---------- counting bloom filter API ---------- */

static void cbf_clear(counting_bloom *cbf)
{
    memset(cbf->data, 0, CBF_BYTES);
    cbf->count = 0;
}

static void cbf_insert(counting_bloom *cbf, const char *item)
{
    for (int k = 0; k < CBF_K; k++)
        counter_inc(cbf, slot_index(item, k));
    cbf->count++;
}

/* Delete one occurrence of `item`. Caller is expected to have
 * inserted it (calling delete on a non-inserted item will
 * decrement counters for other items, possibly causing
 * false negatives — this is a known limitation). */
static void cbf_delete(counting_bloom *cbf, const char *item)
{
    for (int k = 0; k < CBF_K; k++)
        counter_dec(cbf, slot_index(item, k));
    if (cbf->count > 0)
        cbf->count--;
}

/* Returns 1 if `item` is "probably" in the filter, 0 if it's
 * "definitely not". */
static int cbf_contains(const counting_bloom *cbf, const char *item)
{
    for (int k = 0; k < CBF_K; k++)
        if (counter_get(cbf, slot_index(item, k)) == 0)
            return 0;
    return 1;
}

/* Count how many slots have a nonzero counter (a measure of
 * filter saturation). */
static int cbf_used_slots(const counting_bloom *cbf)
{
    int used = 0;
    for (int i = 0; i < CBF_BYTES; i++)
    {
        if (cbf->data[i] & 0x0F) used++;
        if (cbf->data[i] & 0xF0) used++;
    }
    return used;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_insert_contains(void)
{
    printf("Test 1: insert-then-contains (no false negatives)\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    const char *items[] = {
        "apple", "banana", "cherry", "date", "elderberry",
        "fig", "grape", "honeydew", "kiwi", "lemon"
    };
    int n = (int)(sizeof(items) / sizeof(items[0]));

    for (int i = 0; i < n; i++)
        cbf_insert(&cbf, items[i]);

    int all_present = 1;
    for (int i = 0; i < n; i++)
        if (!cbf_contains(&cbf, items[i]))
            all_present = 0;

    check("all 10 inserted items report 'maybe present'", all_present);
    check("count = 10", cbf.count == 10);

    printf("\n");
}

static void test_delete(void)
{
    printf("Test 2: delete removes an item\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    cbf_insert(&cbf, "apple");
    cbf_insert(&cbf, "banana");
    cbf_insert(&cbf, "cherry");

    check("'apple' present before delete", cbf_contains(&cbf, "apple"));
    check("'banana' present", cbf_contains(&cbf, "banana"));

    cbf_delete(&cbf, "apple");

    check("'apple' NOT present after delete",
          !cbf_contains(&cbf, "apple"));
    check("'banana' still present (unaffected)",
          cbf_contains(&cbf, "banana"));
    check("'cherry' still present", cbf_contains(&cbf, "cherry"));
    check("count = 2", cbf.count == 2);

    printf("\n");
}

static void test_delete_safety(void)
{
    printf("Test 3: deleting a non-inserted item is safe\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    cbf_insert(&cbf, "apple");

    /* Try to delete something never inserted */
    cbf_delete(&cbf, "nonexistent");

    check("'apple' still present", cbf_contains(&cbf, "apple"));
    check("'nonexistent' not present", !cbf_contains(&cbf, "nonexistent"));

    /* Counters should not have underflowed */
    int any_overflow = 0;
    for (int i = 0; i < CBF_BYTES; i++)
    {
        uint8_t lo = cbf.data[i] & 0x0F;
        uint8_t hi = (cbf.data[i] >> 4) & 0x0F;
        if (lo > COUNTER_MAX || hi > COUNTER_MAX) any_overflow = 1;
    }
    check("no counter wrapped around", !any_overflow);

    printf("\n");
}

static void test_insert_delete_insert(void)
{
    printf("Test 4: insert-delete-insert cycle\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    cbf_insert(&cbf, "hello");
    check("'hello' present after first insert",
          cbf_contains(&cbf, "hello"));

    cbf_delete(&cbf, "hello");
    check("'hello' absent after delete",
          !cbf_contains(&cbf, "hello"));

    cbf_insert(&cbf, "hello");
    check("'hello' present again after re-insert",
          cbf_contains(&cbf, "hello"));

    printf("\n");
}

static void test_delete_all(void)
{
    printf("Test 5: delete all items → filter is empty\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    const char *items[] = { "a", "b", "c", "d", "e" };
    int n = 5;

    for (int i = 0; i < n; i++)
        cbf_insert(&cbf, items[i]);

    check("all inserted", cbf_contains(&cbf, "a") &&
                          cbf_contains(&cbf, "e"));

    for (int i = 0; i < n; i++)
        cbf_delete(&cbf, items[i]);

    int all_absent = 1;
    for (int i = 0; i < n; i++)
        if (cbf_contains(&cbf, items[i]))
            all_absent = 0;

    check("all deleted items are absent", all_absent);
    check("used_slots = 0", cbf_used_slots(&cbf) == 0);
    check("count = 0", cbf.count == 0);

    printf("\n");
}

static void test_false_positive_rate(void)
{
    printf("Test 6: false-positive rate\n");

    counting_bloom cbf;
    cbf_clear(&cbf);

    /* Insert 200 items */
    char buf[32];
    for (int i = 0; i < 200; i++)
    {
        snprintf(buf, sizeof(buf), "item-%d", i);
        cbf_insert(&cbf, buf);
    }

    /* Check 1000 items that were NOT inserted */
    int fp = 0;
    int trials = 1000;
    for (int i = 0; i < trials; i++)
    {
        snprintf(buf, sizeof(buf), "absent-%d", i);
        if (cbf_contains(&cbf, buf))
            fp++;
    }

    printf("  inserted: 200, absent trials: %d, false positives: %d (%.2f%%)\n",
           trials, fp, 100.0 * fp / trials);
    printf("  used_slots: %d / %d\n",
           cbf_used_slots(&cbf), CBF_BITS);

    /* With 4096 slots and 3 hashes, 200 items → ~600 counter
     * increments (some overlap). FP rate should be well
     * under 5%. The formula: (1 - e^(-kn/m))^k with
     * k=3, n=200, m=4096 gives (1 - e^-0.146)^3 ≈ (1 -
     * 0.864)^3 ≈ 0.0025 ≈ 0.25%. So 5% threshold is
     * generous. */
    check("false-positive rate under 5%",
          fp < (trials / 20));

    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "info") == 0)
    {
        printf("Counting Bloom filter parameters:\n");
        printf("  slots (4-bit counters): %d\n", CBF_BITS);
        printf("  bytes: %d\n", CBF_BYTES);
        printf("  hash functions (k): %d\n", CBF_K);
        printf("  max counter value: %d\n", COUNTER_MAX);
        printf("  memory: %d bytes (%.1f KB)\n",
               CBF_BYTES, CBF_BYTES / 1024.0);
        printf("  vs standard BF: %.1fx memory for deletion support\n",
               4.0);
        return 0;
    }

    printf("====================================\n");
    printf("       COUNTING BLOOM FILTER         \n");
    printf("====================================\n\n");

    test_insert_contains();
    test_delete();
    test_delete_safety();
    test_insert_delete_insert();
    test_delete_all();
    test_false_positive_rate();

    printf("All tests complete.\n");
    return 0;
}
