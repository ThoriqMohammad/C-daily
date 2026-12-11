# Day 92 — varint

**Varints** (variable-length integers): an encoding where small values take 1 byte and large values take more. Uses the high bit of each byte as a continuation flag, and 7 data bits per byte. Used by Protocol Buffers, SQLite, LevelDB, Git, QUIC, and any serialization format that cares about compact integer storage.

## What Varints Are

A varint encodes an unsigned integer in 1 to 10 bytes:

| Bytes | Range (unsigned) |
|-------|------------------|
| 1 | 0 to 127 (2^7 - 1) |
| 2 | 128 to 16,383 (2^14 - 1) |
| 3 | 16,384 to 2,097,151 (2^21 - 1) |
| 4 | 2,097,152 to 268,435,455 (2^28 - 1) |
| 5 | up to 2^35 - 1 |
| ... | ... |
| 10 | up to 2^64 - 1 (full 64-bit range) |

Each byte holds **7 data bits** plus **1 continuation bit**:

```
  7     1
 ┌─────┬─┐
 │ data│C│    C=1 → more bytes follow
 └─────┴─┘    C=0 → this is the last byte
```

The bytes are **little-endian groups**: the first byte holds the least-significant 7 bits, the second byte the next 7, and so on. This matches how x86-64 and ARM64 store multi-byte integers (little-endian), and makes the decoder simple (accumulate shifted groups).

## Example: Encoding 300

The value 300 in binary:

```
300 = 0b1_0010_1100
```

Split into 7-bit groups (LSB first):

```
group 0 (bits 0-6):   0101100 = 0x2C
group 1 (bits 7-13):  0000010 = 0x02
```

Set the continuation bit on all but the last:

```
byte 0: 0x2C | 0x80 = 0xAC   (continuation set)
byte 1: 0x02 | 0x00 = 0x02   (last byte)
```

Encoded: `[0xAC, 0x02]` — 2 bytes for the value 300.

Decoding:

```
byte 0: 0xAC & 0x7F = 0x2C → 44, shifted 0 → 44
byte 1: 0x02 & 0x7F = 0x02 → 2,  shifted 7 → 256
total: 44 + 256 = 300  ✓
```

## Encoding

The encode loop is:

```c
while (value >= 0x80) {
    out[i++] = (value & 0x7F) | 0x80;   // data bits + continuation
    value >>= 7;
}
out[i++] = value;                       // last byte, no continuation
```

The condition `value >= 0x80` means "the remaining value needs more than 7 bits," so another byte is needed. When `value < 0x80`, the last 7 bits fit in one byte, and we emit it without the continuation flag.

For `value = 0`, the loop body never runs, and we emit one byte `0x00`. Correct — zero is one byte.

## Decoding

The decode loop:

```c
for (i = 0; i < max_bytes; i++) {
    byte = buf[i];
    result |= (byte & 0x7F) << shift;
    if ((byte & 0x80) == 0) {
        *out_value = result;
        return i + 1;
    }
    shift += 7;
}
return -1;   // truncated or over-long
```

Each iteration reads one byte, masks off the continuation bit, shifts into position, and ORs into the accumulator. It stops when a byte with the high bit clear is found.

The `max_bytes` guard prevents an infinite loop on a malformed input (e.g., a stream of bytes with the continuation bit set). For a 64-bit varint, `max_bytes` is at most 10.

## Zigzag Encoding for Signed Integers

Unsigned varints are great for positive values, but signed integers have a problem: `-1` in two's complement is `0xFFFFFFFFFFFFFFFF`, which encodes as a 10-byte varint (all bytes have the continuation bit set). That defeats the purpose.

**Zigzag encoding** maps signed integers to unsigned so that small magnitudes (positive or negative) encode compactly:

| Signed | Unsigned |
|--------|----------|
| 0 | 0 |
| -1 | 1 |
| 1 | 2 |
| -2 | 3 |
| 2 | 4 |
| -3 | 5 |
| 3 | 6 |
| ... | ... |

The formula:

```c
uint64_t zigzag_encode(int64_t n) {
    return (n << 1) ^ (n >> 63);
}
```

`n >> 63` is arithmetic shift (sign bit replicated), so it's `0` for non-negative `n` and `-1` (all 1s) for negative `n`. The XOR produces the zigzag mapping.

Decoding:

```c
int64_t zigzag_decode(uint64_t u) {
    return (u >> 1) ^ (~(u & 1) + 1);
}
```

`~(u & 1) + 1` is `0` if the low bit is 0 (positive) and `-1` (all 1s) if it's 1 (negative). XOR with `u >> 1` recovers the signed value.

**Result**: `-1` encodes as `0x01` (1 byte) instead of `0xFF...FF` (10 bytes). For mixed-sign data (like coordinate deltas in a game, or signed IDs in a database), zigzag is essential.

## Size Savings

For a typical data set of mostly small values:

| Value | Varint | Fixed 64-bit |
|-------|--------|--------------|
| 1 | 1 | 8 |
| 127 | 1 | 8 |
| 128 | 2 | 8 |
| 16,383 | 2 | 8 |
| 16,384 | 3 | 8 |
| 1,000,000 | 3 | 8 |
| 2^32 - 1 | 5 | 8 |

For small values, varints use 1-2 bytes instead of 8. That's a **6-7x reduction** in storage. For a database with a million rows of small integer IDs, that's the difference between 8 MB and 1-2 MB — an enormous win for both storage and I/O.

For values that are typically large (timestamps near 2^32, IDs near 2^40), varints still save 3-5 bytes. But for values that are mostly 0-127 (small enum values, flags, small counts), varints are dramatically better.

That's why **every** modern serialization format uses varints for integers. Even when the value is sometimes large, the average is small enough that varints win.

## Where Varints Are Used

### Protocol Buffers (protobuf)

Every `int32`, `int64`, `uint32`, `uint64` field in a `.proto` file is encoded as a varint. Every field tag (the field number) is also a varint. For messages with many small fields, this is a substantial savings.

### SQLite

SQLite's internal record format uses varints for:
- Column count in a record
- Column type codes
- Integer values in `INTEGER` columns (when they fit)

For a table with `(id INTEGER, flag INTEGER)`, both columns use 1-2 byte varints instead of 8-byte integers.

### LevelDB / RocksDB

The memtable's keys and values are encoded with varints for the same reason. For a database with millions of small entries, varint encoding reduces the memtable's memory footprint by 2-3x.

### Git

Git's packfile format uses varints for:
- Object sizes in delta headers
- Offset deltas between objects
- File offsets in index files

Without varints, Git repositories would be substantially larger.

### QUIC

QUIC's connection IDs, frame types, and some frame fields use a 1-, 2-, or 4-byte varint encoding (a slightly different variant from protobuf's, with different ranges). The QUIC variant saves space for common values.

### Apache Thrift, Avro, Cap'n Proto

All use varint-family encodings. The specific byte layout varies (some use different continuation strategies, some use group varints for SIMD), but the core idea is the same.

## The Trade-off

Varints are not free:

| Aspect | Fixed-width | Varint |
|--------|-------------|--------|
| Encoding speed | Instant | Loop, shift, mask |
| Decoding speed | Instant | Loop, shift, mask, bounds check |
| Random access | O(1) — fixed offset | O(n) — must scan from start |
| Total size (small values) | 8x | 1-2x |

For **sequential** access (streaming, parsing, serialization), varints win big. For **random access** (e.g., jumping to the 10,000th element in an array), varints lose — you have to decode from the start to know where the 10,000th element begins.

That's why databases like SQLite use varints inside a record but use fixed-width **offsets** in the record header. The header is small and fixed; the body is variable.

## Usage

```
./varint                        run self-tests
./varint 300                    encode 300 and decode it back
./varint -42                    encode zigzag(-42) and decode
```

## Build

```
gcc -Wall -Wextra -std=c99 -o varint varint.c
```

No external dependencies.

## The Test Suite

| Test | What it verifies |
|------|------------------|
| 1. Known vectors | Specific values encode to expected bytes |
| 2. Round-trip | Encode-then-decode recovers the value |
| 3. Zigzag | Signed values map to expected unsigned |
| 4. Size comparison | Varint is smaller than fixed-64 |
| 5. Truncated input | Incomplete encoding returns -1 |
| 6. Over-long input | 11+ continuation bytes rejected |

Test 1 verifies the exact encoding — every byte must match. If any byte differs, the encoder is wrong.

Test 5 and 6 are the security-focused tests. A naive decoder that reads until it sees a byte with the high bit clear will happily consume an attacker-supplied stream of 0x80 bytes forever. The `max_bytes` cap prevents that (and `VARINT_MAX_BYTES = 10` is the correct bound for a 64-bit value).

## Skills Practiced

- **Bit manipulation**: `& 0x7F` (mask), `| 0x80` (set continuation), `>> 7` (shift), `<< 7` (shift back)
- **Variable-length prefix codes**: the high bit tells the reader when to stop
- **Little-endian byte groups**: first byte is least significant
- **Zigzag encoding**: mapping signed to unsigned so small magnitudes are small
- **Buffer bounds checking**: `max_bytes` prevents infinite loops
- **Round-trip verification**: the primary correctness test
- **Byte-level debugging**: printing hex, comparing against known vectors

## Notes

- **The max_bytes cap matters for security.** Without it, a malicious input `[0x80, 0x80, 0x80, ...]` (never terminating) would cause the decoder to loop forever reading past the buffer. With `max_bytes = 10`, it returns -1 immediately. This is the kind of bug that's easy to introduce and hard to spot in code review.

- **Over-long encodings exist and are invalid.** A value that could be encoded in 2 bytes *can* also be encoded in 3 (with a leading continuation byte containing only zeros). Real implementations reject over-long encodings to prevent "canonical form" confusion — otherwise two byte sequences might encode the same value, breaking signature schemes or content addressing. Our demo doesn't reject over-long (it decodes them correctly), but a production varint library should.

- **Zigzag is a protobuf convention.** Other formats (e.g., Thrift) use different signed-integer encodings. If you're implementing a specific protocol, check its spec — the zigzag mapping is standard but the *field names* (e.g., `sint32` vs `int32`) tell you which encoding is used.

- **The 64-bit limit is arbitrary.** A 128-bit varint would use up to 19 bytes (ceil(128/7)). The encoding extends naturally. Our demo sticks to 64-bit because that's what protobuf supports for scalar types.

- **`varint_decode` returns bytes consumed, not success/failure.** This is important for streaming decoders: the caller advances their buffer pointer by the returned amount, then decodes the next value. The -1 return distinguishes errors from any valid length (which is always >= 1).

- **No SIMD, no group varints.** For maximum speed, formats like Cap'n Proto use "group varints" — one control byte for a group of 4-8 values, then the values packed together. SIMD-friendly, much faster to decode. But also more complex. Our demo is the simple byte-at-a-time version.

- **The demo's CLI encodes signed values.** Even though the core is unsigned, the CLI uses zigzag so users can pass negative numbers. Try `./varint -1` and `./varint 1` — both encode to 1 byte, different bytes (0x01 and 0x02 respectively).

- **Truncation vs. over-long are different errors.** A truncated varint ends with a continuation byte and no terminator (e.g., `[0x80, 0x80]` at end of buffer). An over-long varint has 11+ bytes (exceeding the 64-bit max). Both return -1 in our demo, but a production library would distinguish them (for better error messages).

- **The `zigzag_encode(INT64_MIN)` case is worth understanding.** `INT64_MIN = -9223372036854775808 = -(2^63)`. Zigzag maps it to `UINT64_MAX`, which encodes as 10 bytes. This is unavoidable — the *value* is huge in magnitude. Zigzag helps for *small* negative numbers, not for the theoretical edge cases.

## What You Can Extend

- **Reject over-long encodings** — after decoding, re-encode and check that the byte count matches. If not, reject. Prevents canonical-form confusion.
- **Streaming decoder** — read from a `FILE*` or file descriptor one byte at a time, blocking on I/O. Essential for real use.
- **Group varints** — encode four 32-bit values with one control byte (like Cap'n Proto). Much faster decode, slightly larger output.
- **128-bit support** — extend to `__int128`. Same algorithm, more bits.
- **UTF-8 comparison** — UTF-8 uses a similar variable-length scheme for characters, but with different semantics (no continuation bits, leading bits encode the length). Comparing varint and UTF-8 is instructive.
- **Protocol Buffers message** — implement a minimal `.proto` encoder that uses varints for tags and values. Demonstrates how the format works in practice.
- **Benchmark** — encode 1 million small integers with varint vs. fixed-width. Measure both size and time.
- **Cross-language comparison** — implement in Rust or Go and verify byte-for-byte compatibility with protobuf's reference encoder.

## Why This Matters for Systems Programming

- **Every serialization format uses varints.** Protobuf, Thrift, Avro, Cap'n Proto, MessagePack, CBOR — all use variable-length integers somewhere. Understanding varints is prerequisite to understanding any of them.
- **Databases use varints heavily.** SQLite, LevelDB, RocksDB, MySQL — all use varints for internal record encoding. When you see "compressed" database storage, part of what's happening is varint encoding.
- **Network protocols use varints.** QUIC, HTTP/2 HPACK (for length fields), and gRPC (which uses protobuf) all use varints. Any high-performance protocol that encodes integers uses variable-length encoding.
- **The zigzag trick generalizes.** Whenever you have signed values that are mostly near zero, zigzag makes the distribution non-negative and small. This pattern appears in delta encoding (video codecs), compressed indexing (search engines), and time-series databases.
- **Buffer bounds checking is a core skill.** The `max_bytes` cap is the difference between a decoder that works and one that hangs on malicious input. Every parser should have this kind of guard.

## Why This Matters for Cybersecurity

- **Malformed varints are a fuzzing target.** Any parser that reads untrusted input (protobuf messages from the network, file formats from disk) is subject to varint fuzzing. Attackers send malformed varints to crash parsers, cause hangs, or trigger buffer overflows. The `max_bytes` cap and bounds checking are the first line of defense.
- **Over-long varints can break signatures.** Some signature schemes (e.g., in content-addressed storage) require canonical byte representations. If two byte sequences encode the same value, an attacker can substitute one for the other and break the scheme. Rejecting over-long encodings is the fix.
- **Zigzag prevents information leakage.** Without zigzag, small negative values (like temperature readings, or deltas) encode as huge 64-bit numbers, wasting space and leaking information about the sign. Zigzag is a mitigation for side-channel *size* leaks in some contexts.
- **Canonical form is security-critical.** This same principle appears in JSON parsers (rejecting duplicate keys), XML parsers (rejecting oversized attributes), and crypto (rejecting non-canonical signatures). The varint over-long case is a specific instance of a general rule: **only accept the canonical encoding of a value**.
- **Fuzzing varints** is a standard exercise in security testing. Libraries like `libprotobuf-mutator` specifically test malformed varints. Understanding the encoding means understanding the attack surface.

## Why This Matters as a Portfolio Piece

- **"I implemented varint"** is a small but real achievement. Every programmer uses varint-encoded data (protobuf, SQLite, etc.), few have written the encoder from scratch.
- **The test suite is thorough.** Known byte vectors, round-trips, zigzag, size comparison, truncation, over-long — six tests covering correctness *and* robustness. That's the sign of production-quality work.
- **The code is small** (~400 lines including tests) but the concepts (bit manipulation, variable-length codes, zigzag, bounds checking) are all there.
- **It pairs with `crc32` (Day 86) and `bit_vector` (Day 81).** All three work at the bit level; varint is the "serialization" side of bit manipulation.
- **It's genuinely practical.** SQLite and protobuf are everywhere; understanding their encoding means understanding how real data formats work.
- **The security discussion is meaningful.** The truncated/over-long tests aren't academic — they're the actual defenses that production varint parsers need. A weaker portfolio would skip these; this one includes them.

## The Bit-Level Data Processing Arc

| Day | Project | Purpose |
|-----|---------|---------|
| 71 | `bit_trie` | Bit-level lookup |
| 81 | `bit_vector` | Packed bitset |
| 86 | `crc32` | Bit-level checksum |
| **92** | **`varint`** | **Variable-length integers** |

Four entries, each manipulating bits at a different level of abstraction:
- **bit_trie**: uses bits as tree paths (lookup)
- **bit_vector**: packs booleans into words (storage)
- **crc32**: processes bits through polynomial division (detection)
- **varint**: extracts 7-bit groups (encoding)

Together they show that bit manipulation isn't a single topic — it's a family of techniques that apply in very different contexts.

## The Pure C Arc

| Day | Project | Category |
|-----|---------|----------|
| 09 | `linked_list` | Basic data structure |
| 13 | `binary_search` | Algorithms |
| 21 | `binary_tree` | Trees |
| 24 | `dynamic_array` | Resizable arrays |
| 28 | `hash_table` | Hash maps |
| 37 | `ring_buffer` | Circular queues |
| 42 | `bloom_filter` | Probabilistic |
| 47 | `huffman_coding` | Compression |
| 52 | `lz77` | Compression |
| 62 | `lru_cache` | Caching |
| 65 | `simple_regex` | Parsing |
| 71 | `bit_trie` | Prefix structures |
| 76 | `skip_list` | Probabilistic |
| 81 | `bit_vector` | Bit packing |
| 86 | `crc32` | Error detection |
| **92** | **`varint`** | **Encoding** |

Sixteen Pure C entries, covering data structures, algorithms, compression, parsing, and encoding. That's the full "core C" curriculum.

## Distribution Note

After Day 92: Math 17, Game 17, Cyber 18, Kernel 19, **Pure C 21**. Pure C grows to 21 (+4 ahead). Spread of 4 — the gap widened by 1 from Day 91's spread of 3.

The trajectory:
- Day 85: 16, 16, 16, 18, 19 (spread 3)
- Day 90: 17, 17, 17, 19, 20 (spread 3)
- Day 91: 17, 17, 18, 19, 20 (spread 3)
- Day 92: 17, 17, 18, 19, 21 (spread 4)

Pure C is now +4 ahead of Math/Game. The remaining entries should prioritize Math and Game (both at 17) to close the gap. Cyber at 18 and Kernel at 19 are in the middle; Pure C at 21 is the outlier.

For the next several entries, the plan should be:
- **Day 93**: Math or Game (to 18) — closes the +4 to +3
- **Day 94**: Math or Game (to 18 or 19) — closes more
- **Day 95**: Pure C would be allowed again by rotation, but skip it if possible
- Ultimately: bring Math and Game up to 19-20, keep Cyber and Kernel at 19-20, and Pure C stays at 21. That gives spread of 2 (19-21), which is excellent.

## A Note on Day 92

The bit-level arc is now well-populated: `bit_trie`, `bit_vector`, `crc32`, `varint`. Together they cover:
- **Lookup** (`bit_trie`)
- **Storage** (`bit_vector`)
- **Detection** (`crc32`)
- **Encoding** (`varint`)

Each uses a different bit-level technique, and each is genuinely used in real systems. A reviewer browsing the Pure C section of the repo sees: linked lists, hash tables, binary search, compression, and now bit-level encoding. That's a comprehensive data-processing toolkit.

The next entries (93+) should probably move back to Math or Game to balance the distribution. Math is due for a `matrix_eigenvalues` (power iteration, pairs with Day 89's linear regression) or `monte_carlo_pi` (probability, pairs with Day 73's HyperLogLog). Game is due for a `chess_perft` (move generation, performance test) or `backgammon` (dice probability, evaluation). Either would be a strong next entry.
