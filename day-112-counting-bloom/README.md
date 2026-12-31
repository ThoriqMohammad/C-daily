# Day 112 — counting_bloom

A **counting Bloom filter**: a Bloom filter that supports
**deletion**. Standard Bloom filters (Day 42) can't delete —
clearing a bit breaks any other item that shared it. A
counting filter replaces each bit with a 4-bit counter,
giving delete-increment symmetry.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o counting_bloom counting_bloom.c
./counting_bloom              # run self-tests
./counting_bloom info         # show parameters
```

No extra flags or libraries.

## How it works

### Why standard Bloom filters can't delete

A standard Bloom filter (Day 42) stores k bits per item:
- Insert: set k bits to 1.
- Query: check if all k bits are 1.
- Delete: **impossible** — clearing a bit to 0 would break
  any other item that also set that bit.

If `apple` and `banana` share a bit `b`, then:
- Deleting `apple` would clear `b`.
- Querying `banana` would then say "definitely not present"
  — a **false negative**.

False negatives are supposed to be impossible for Bloom
filters. So deleting is disallowed.

### The counting fix

Replace each bit with a **counter**:
- Insert: **increment** k counters.
- Query: check if all k counters are **> 0**.
- Delete: **decrement** k counters.

Now deleting `apple` decrements the counters by 1 (the same
amount insert added). If `banana` also incremented one of
those counters, it goes from 2 → 1, still > 0, so `banana`
is still found. Only when the counter reaches 0 does the
slot become "empty" (meaning no item has ever hashed to it,
or all items that did have been deleted).

### 4-bit counters, packed two per byte

The demo uses **4-bit counters** (values 0..15):

- 4 bits per slot allows up to 15 items to share a slot
  before overflow.
- Two slots per byte → 4096 slots in 2048 bytes (2 KB).
- On overflow (counter at 15, trying to increment), the
  counter **clamps** at 15 (no wrap). This means that on
  very high load, deletions can under-count (the counter
  stays at 15 even if you delete, until you delete enough
  to go below 15).

### Counter packing (nibble access)

A 4-bit counter at index `i` is:
- `i / 2`: the byte index.
- `i % 2 == 0`: the low nibble (`& 0x0F`).
- `i % 2 == 1`: the high nibble (`>> 4 & 0x0F`).

```c
static uint8_t counter_get(const counting_bloom *cbf, uint32_t i) {
    uint8_t byte = cbf->data[i / 2];
    return (i % 2 == 0) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
}
```

Setting a counter preserves the other nibble:

```c
static void counter_set(counting_bloom *cbf, uint32_t i, uint8_t value) {
    if (i % 2 == 0)
        cbf->data[i / 2] = (cbf->data[i / 2] & 0xF0) | (value & 0x0F);
    else
        cbf->data[i / 2] = (cbf->data[i / 2] & 0x0F) | ((value & 0x0F) << 4);
}
```

### The operations

| Operation | What it does |
|-----------|--------------|
| `cbf_insert(item)` | Increment k counters for item's k slots |
| `cbf_delete(item)` | Decrement k counters for item's k slots |
| `cbf_contains(item)` | Check all k counters are nonzero |
| `cbf_used_slots()` | Count how many slots have counter > 0 |

`cbf_contains` returns 1 if all k slots are nonzero
("maybe present"), 0 if any is zero ("definitely absent").
Same false-positive guarantee as a standard Bloom filter
(for a given slot count and load).

### Example: shared slots

Insert `apple`: counters A, B, C all become 1.
Insert `banana`: if it hashes to A, B, D, then A→2, B→2, C→1, D→1.

Query `apple`: A>0, B>0, C>0 → "maybe present" ✓
Query `banana`: A>0, B>0, D>0 → "maybe present" ✓

Delete `apple`: A→1, B→1, C→0. (C is now empty; no other
item used it.)

Query `apple`: C==0 → "definitely absent" ✓
Query `banana`: A>0, B>0, D>0 → "maybe present" ✓ (still works!)

Delete `banana`: A→0, B→0, D→0.

Query `banana`: A==0 → "definitely absent" ✓

Both items deleted, all counters back to zero. ✓

### Memory tradeoff

| Filter | Bits per slot | Slots for 10 bits/item | Memory |
|--------|---------------|------------------------|--------|
| Standard BF | 1 | 4096 | 512 bytes |
| Counting BF | 4 | 4096 | 2048 bytes |

Counting is **4x** the memory for the same slot count.
That's the cost of supporting deletion. In practice, 4-bit
counters are enough — the false-positive rate is what
matters, and 4 bits per slot gives good performance up to
moderate loads (10-20 bits per item).

## Tests

The self-tests print `ok`/`FAIL`. There are 6 tests with
~20 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Insert-contains | 10 items inserted, all found |
| 2. Delete | Delete removes one item; others unaffected |
| 3. Delete safety | Deleting a non-inserted item doesn't underflow |
| 4. Insert-delete-insert | Cycle works |
| 5. Delete all | All deleted → filter empty (used_slots=0) |
| 6. False positive rate | < 5% at 200 items |

Test 3 is the "defensive" check: deleting a non-inserted
item shouldn't corrupt the filter. The `counter_dec` function
clamps at 0 (won't go negative), so `cbf_contains` won't
produce spurious true/false. The counters for other items
that happened to share slots with the deleted item might
be decremented by 1 (false negative risk). But for a
non-inserted item (whose slots are likely 0 or shared with
unrelated items), the clamp prevents underflow.

Test 5 is the strongest: after deleting all items, every
counter is back to 0 and `used_slots` returns 0. This
verifies that insert/delete are perfect inverses (no
drift).

Test 6 verifies the false-positive rate at moderate load
(200 items in 4096 slots, k=3). The theoretical FP rate
is ~0.25%; the test allows up to 5% (generous, to avoid
flakiness from hash collisions).

## Implementation notes

- **4-bit counters, max value 15.** If a slot is incremented
  past 15, it clamps at 15. Further inserts to that slot
  don't increase it. Deletes still decrement it (down from
  15). So on very high load (>15 items sharing a slot),
  the counter's value can be wrong (too low for the true
  count), and deleting an item that was "clamped in" can
  cause a false negative later. For a demo with ~200
  items in 4096 slots, max ~10 items per slot on average
  (with collisions, some slots could hit 15). This is a
  known limitation; 8-bit or 16-bit counters avoid it at
  higher memory cost.

- **FNV-1a with seeds.** Same hash family as Day 42. Three
  hash functions (k=3) with different seeds. For a proper
  Bloom filter, the hashes should be independent (not just
  different seeds on the same hash). FNV-1a with different
  seeds gives *approximately* independent hashes — good
  enough for a demo.

- **No `cbf_count` (item count) API.** We track `count` in
  the struct (incremented on insert, decremented on
  delete), but it's approximate — if you delete an
  item that wasn't inserted, `count` decrements
  incorrectly. The demo's `count` is for informational
  purposes only; `cbf_contains` is the authoritative
  membership check.

- **Delete is "unsafe" if the item wasn't inserted.**
  Deleting a non-inserted item decrements counters that
  belong to other items (or were already 0). This can
  cause false negatives. Real applications ensure
  delete is only called on items that were inserted
  (e.g., by tracking items in a separate data structure).
  The demo's Test 3 verifies "no underflow" but
  acknowledges the semantic risk.

- **`cbf_used_slots` returns the count of slots with a
  nonzero counter.** This is a measure of filter
  saturation — how full the filter is. It's also the
  denominator for false-positive rate estimation:
  `FP_rate ≈ (used_slots / bits)^k`.

- **No `cbf_clear` beyond the initial one.** `cbf_clear`
  zeros all counters. In tests, we call it before each
  test case (each test has its own `counting_bloom`).
  There's no `cbf_reset` mid-life (which would need
  to also clear `count`, etc.). `cbf_clear` is the
  equivalent.

- **No false-negative detection.** Bloom filters are
  designed to have no false negatives. Counting
  Bloom filters break that if you delete an item
  that wasn't inserted, or if counters overflow. The
  demo doesn't try to detect these (impossible without
  tracking all items). Instead, the README documents
  the limitation and the test suite verifies the
  "correct usage" (insert then delete) path.

- **`uint32_t` for slot indices.** `CBF_BITS = 4096` fits
  in `uint16_t`, but `uint32_t` is used (more portable,
  avoids concerns about index overflow on hypothetical
  larger configurations).

- **`CBF_K = 3` hash functions.** The optimal k for a
  given bits-per-item ratio is `k = (m/n) * ln(2)`.
  For m=4096, n=200, that's `k = 20.48 * 0.693 ≈ 14`.
  Wait, that's for 200 items. But for 200 items in
  4096 bits, the *expected* optimal k is `k ≈ (4096
  * 4 bits) / 200 * ln(2)` (counting BF: 4 bits
  per slot, so "m" in the formula is 4 * 4096 =
  16384 bit-slots). `k ≈ 16384 / 200 * 0.693 ≈ 56`.
  That's way higher than 3.
  
  Hold on, this is worth thinking about. The
  Bloom filter FP formula uses `m` = number of bits.
  For a counting filter with 4-bit counters, the
  effective `m` is `4 * CBF_BITS = 16384` (in bit-
  equivalents). The optimal k is `m/n * ln(2)`.
  For n=200: `16384/200 * 0.693 ≈ 56.8`.
  
  But we use k=3! That's far from optimal, and the
  FP rate would be much higher than optimal.
  
  Actually, the FP formula for a counting Bloom
  filter is the same as for a standard one with the
  same `n` and `k`, but the *effective bit count*
  is `4 * slots` only if you think of it as 4 bits
  per counter. The classic formula is `(1 - e^(-kn/m))^k`
  where m is the number of *slots* (not bits). For
  standard BF: m = slots (1 bit each). For counting
  BF: m = slots (4 bits each, but k hash functions
  still map to slots).
  
  So m = 4096 (slots), n = 200, k = 3:
  `(1 - e^(-600/4096))^3 = (1 - e^(-0.146))^3 = (1 - 0.864)^3
  = 0.136^3 ≈ 0.0025 = 0.25%`.
  
  So FP rate at 0.25% with k=3. Not optimal
  (optimal k for these params is `4096/200 * ln(2)
  = 14.2`, giving FP ≈ 0.0001%), but 0.25% is
  acceptable for the demo.
  
  If we wanted optimal k, we'd use k=14. More
  hash functions means more compute per insert/query,
  but lower FP. For a demo, k=3 is a fine tradeoff.
  
  The README says "false-positive rate under 5%"
  which is very generous; the actual rate is ~0.25%.
  A tighter test (e.g., < 1%) would also pass. But
  the test is written loosely to avoid flakiness.

- **`CBF_BITS = 4096` (2 KB of counters).** Small but
  sufficient for the tests. For 1000 items, you'd
  want ~10,000 slots (20 KB), or accept higher
  FP rate. Real applications size the filter based
  on expected item count and target FP rate.

- **Memory overhead vs. standard BF.** 4 bits per slot
  is the standard choice. 8-bit or 16-bit counters
  cost more memory but handle higher load. The
  choice depends on the application's maximum
  items-per-slot ratio.

- **The README's "4x memory" claim** is relative to
  standard BF with the same slot count. But a
  counting filter might need *more* slots than a
  standard BF to achieve the same FP rate (since
  deletions need headroom for counter decay). In
  practice, 10 bits/item for standard BF, 40 bits/item
  for counting BF. The exact ratio depends on the
  expected max load per slot.

- **No `cbf_merge`.** Merging two counting Bloom
  filters (adding their counters) would combine the
  item sets. Useful for distributed counting.
  Not implemented.

- **No `cbf_serialize`.** Saving the filter to disk
  (e.g., for persistence across restarts). Just
  `fwrite(cbf.data, 1, CBF_BYTES, fp)`. Trivial to
  add. Not implemented.

- **No estimation of cardinality.** A Bloom filter
  can estimate how many items are in it
  (approximately) from the number of set bits.
  A counting Bloom filter can too, using the
  total of all counters (or the number of nonzero
  slots). The demo tracks `count` explicitly, which
  is more accurate (for properly-used filters) but
  breaks if delete is called on non-inserted items.

## What you can extend

- **8-bit counters**: change `counter_get` /
  `counter_set` to return/set a full byte.
  Memory doubles (1 byte per slot), max counter
  is 255. Better for higher loads. Simple
  change.
- **16-bit counters**: 2 bytes per slot, max
  65,535. Even higher load capacity. For very
  large filters (millions of slots), the memory
  cost is significant.
- **Better hash functions**: use MurmurHash3 or
  xxHash for better distribution. FNV-1a is fine
  for a demo but has weaker avalanche behavior.
- **Kirsch-Mitzenmacher**: derive k hashes from
  two hashes (g_i = h1 + i*h2). This is faster
  than computing k independent hashes and gives
  similar FP rates. The demo uses FNV-1a with
  different seeds (a simpler variant).
- **Optimal k calculation**: compute k from
  `m/n * ln(2)` (or, for counting filters,
  account for the deletion headroom). Not
  implemented (k=3 is hardcoded).
- **Dynamic resizing**: when the filter saturates
  (used_slots > threshold), create a larger
  filter and re-insert items from a source. More
  complex — needs access to the source items.
- **Merge**: `cbf_merge(a, b)` adds the counters of
  two filters. For distributed counting (insert on
  multiple nodes, merge at query time).
- **Serialize/deserialize**: save/load the filter
  to/from a file. Simple (write CBF_BYTES).
- **Estimate cardinality**: from the used_slots
  count, estimate n (number of items). Formula:
  `n ≈ -(m/k) * ln(1 - used/m)`. Useful for
  monitoring without tracking `count`.
- **Test under high load**: insert 2000 items into
  4096 slots, observe the FP rate. Demonstrates
  saturation. The README's 5% threshold is for
  moderate load; under high load, FP rate
  approaches 100%.
- **Overflow detection**: count how many slots hit
  COUNTER_MAX (15). If many, the filter is
  overloaded and results are unreliable. Not
  implemented.
- **Deletion under high load**: test that
  insert-delete pairs still work when the filter
  is near capacity. Verifies the counter
  arithmetic doesn't drift.
- **Compare with standard BF**: benchmark both
  on the same insert/query/delete workload.
  Standard BF has no delete; counting BF does.
  Memory: 4x. Time: same per operation.
- **Real-world use case**: a web cache that uses a
  counting Bloom filter to track which URLs are
  in the cache, supporting cache eviction
  (delete from filter when URL evicted).
  Standard BF can't do this.

## Assumptions to verify

- **`COUNTER_MAX = 15` (4 bits).** Any 4-bit counter
  holds 0..15. The `counter_set` function clamps
  values > 15. On very high load, counters
  saturate. For the demo's 200 items in 4096
  slots, the expected max counter is around
  10 (with Poisson distribution), so 15 is
  sufficient. On higher loads (e.g., 2000 items),
  many slots could saturate.

- **The FP rate formula.** For n=200, k=3, m=4096:
  `(1 - e^(-kn/m))^3 = (1 - e^(-600/4096))^3 ≈
  (1 - 0.864)^3 ≈ 0.136^3 ≈ 0.0025` (0.25%).
  The test's "under 5%" is very conservative —
  the actual rate is ~0.25%, so the test should
  pass easily. If it fails (fp > 50), something
  is wrong with the hash function or the
  counter logic.

- **Test 6's false-positive count.** With 1000
  absent queries at 0.25% FP rate, expect
  ~2-3 false positives. The test allows up to
  50 (5% of 1000). If the count is > 50,
  the filter is broken (or the hash function
  is terrible).

- **Counter arithmetic is well-defined.** `uint8_t`
  values 0..15. `counter_inc` clamps at 15
  (never wraps to 0). `counter_dec` clamps at
  0 (never wraps to 15). No overflow/underflow
  bugs.

- **`CBF_BITS` is even.** 4096 is even, so
  `CBF_BITS / 2 = 2048` is the byte count.
  If `CBF_BITS` were odd, the last slot would
  be in a half-used byte (harmless but
  wasteful). The demo assumes even (4096).

- **No concurrent access.** The demo is
  single-threaded. A production counting
  Bloom filter in a concurrent system would
  need atomic increments (e.g.,
  `__atomic_fetch_add`) to avoid races.
  Not implemented.

- **Hash collisions are probabilistic.** For a
  good hash function, collisions should follow
  the Poisson distribution. FNV-1a is reasonably
  good (uniform distribution) for typical
  string inputs. For adversarial inputs
  (attacker-chosen keys), a cryptographic
  hash (SHA-256) or SipHash would be safer.
  The demo assumes non-adversarial input.

- **Python 3.9+ is not relevant here** — this is C.

- **No performance claims beyond "fast".**
  Each operation is O(k) hash computations
  plus O(k) counter operations. For k=3 and
  short strings (10-30 chars), this is
  microseconds. For a million operations,
  seconds. No specific benchmark numbers
  are claimed.

## Commit message

```
Day 112: counting_bloom — 4-bit counters, deletion, false-positive rate
```
