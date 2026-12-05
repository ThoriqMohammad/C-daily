# Day 86 — crc32

**CRC-32** in C: the 32-bit cyclic redundancy check used by ZIP, gzip, PNG and
Ethernet. This program implements the standard **CRC-32/ISO-HDLC** two ways,
bit-by-bit (for teaching) and table-driven (for speed), and checks both
against known test vectors.

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o crc32 crc32.c
./crc32
```

## What CRC-32 is

CRC-32 is a **checksum**, not a cryptographic hash. It detects **accidental**
errors (bit flips, line noise, disk corruption), not deliberate tampering.

The idea is polynomial division over **GF(2)**, the field with two elements.
The input bits are the coefficients of a polynomial, and the CRC is the
remainder after dividing by a fixed **generator polynomial**. In GF(2),
subtraction is XOR and there are no carries, so the whole computation is
shifts and XORs. That is why it is cheap.

The generator for CRC-32 is x³² + x²⁶ + x²³ + ... + x + 1, which is 33 bits
wide (`0x1_04C11DB7`). The top bit is implicit, so the 32-bit constant
`0x04C11DB7` is how it is usually written.

(Strictly, the message is first multiplied by x³², which means appending 32
zero bits, and the init and final-XOR values below adjust the result. The
loops in this file handle all of that.)

## Parameters

This program implements **CRC-32/ISO-HDLC**, also known as CRC-32,
CRC-32/ADCCP, CRC-32/V-42, CRC-32/XZ and PKZIP's CRC:

| Parameter        | Value                                              |
|------------------|----------------------------------------------------|
| Polynomial       | `0x04C11DB7` (normal), `0xEDB88320` (reflected)    |
| Initial value    | `0xFFFFFFFF`                                       |
| Reflect input    | yes (each byte processed LSB-first)                |
| Reflect output   | yes                                                |
| Final XOR        | `0xFFFFFFFF`                                       |
| Check value      | `CRC("123456789") = 0xCBF43926`                    |

"Reflected" means bits are processed least-significant first, and the
polynomial constant is bit-reversed (`0xEDB88320` is `0x04C11DB7` with its 32
bits reversed). Change *any* parameter and you get a different, incompatible
checksum.

## The bit-by-bit algorithm

```c
uint32_t crc = 0xFFFFFFFF;
for (each byte b in input) {
    crc ^= b;
    for (int i = 0; i < 8; i++) {
        if (crc & 1)
            crc = (crc >> 1) ^ 0xEDB88320;
        else
            crc >>= 1;
    }
}
return crc ^ 0xFFFFFFFF;
```

Each inner iteration is one step of long division: shift the CRC right by one,
and if the bit that fell off was 1, XOR in the polynomial.

Cost is `8 * n` iterations of shift / test / XOR, so 8 million for 1 MB, which
takes milliseconds to tens of milliseconds depending on the CPU.

Why the reflected form? It matches the LSB-first order of bits on the wire, so
software does not have to reverse the bits of every input byte. It is the
usual choice, though non-reflected CRC-32 variants exist (for example
CRC-32/MPEG-2 and CRC-32/BZIP2).

## The table-driven algorithm

Look at what the eight inner iterations depend on: only the **low byte** of
`crc ^ byte`. The upper 24 bits of the CRC just shift down by 8. So the effect
of those eight steps can be precomputed for all 256 possible values:

```c
/* once, at startup */
for (uint32_t i = 0; i < 256; i++) {
    uint32_t crc = i;
    for (int j = 0; j < 8; j++) {
        if (crc & 1) crc = (crc >> 1) ^ 0xEDB88320;
        else         crc >>= 1;
    }
    table[i] = crc;
}

/* then one lookup per byte */
crc = (crc >> 8) ^ table[(crc ^ byte) & 0xFF];
```

That single line replaces the eight-iteration inner loop and is the core of
most software CRC-32 implementations. The speedup is typically around 5-10x,
since eight shift-and-branch steps become one shift, one XOR and one lookup in
a 1 KB table.

Precomputing a lookup table is a common pattern wherever a small computation
repeats on every input: AES T-tables, Huffman decoding and popcount tables are
other examples.

Sanity check: `table[0] = 0x00000000`, `table[1] = 0x77073096`,
`table[2] = 0xEE0E612C`, `table[255] = 0x2D02EF8D`.

## Test vectors

Standard CRC-32 values you can check both implementations against:

| Input                                         | CRC-32       |
|-----------------------------------------------|--------------|
| `""` (empty)                                  | `0x00000000` |
| `"a"`                                         | `0xE8B7BE43` |
| `"abc"`                                       | `0x352441C2` |
| `"123456789"`                                 | `0xCBF43926` |
| `"The quick brown fox jumps over the lazy dog"` | `0x414FA339` |

## Other CRC-32 variants

"CRC32" is ambiguous. This one is ISO-HDLC. A different polynomial gives an
unrelated checksum:

- **CRC-32C (Castagnoli):** polynomial `0x1EDC6F41` (reflected `0x82F63B78`).
  Used by iSCSI, ext4 and Btrfs metadata, and has a hardware instruction on
  x86 (SSE4.2 `crc32`) and ARM.
- **CRC-32/BZIP2, CRC-32/MPEG-2:** same polynomial as ISO-HDLC but
  non-reflected.

## Not for security

CRCs are **linear** over GF(2): the CRC of `a XOR b` is related to the CRCs of
`a` and `b` by XOR. An attacker can therefore craft modified data with a
chosen CRC, so a CRC offers no protection against tampering. Use a
cryptographic hash or MAC (Day 57 `sha256`, Day 60 `hmac`) for that.

## What you can extend

- **Streaming API:** `crc32_update(crc, buf, len)` so large inputs can be fed
  in chunks
- **Slicing-by-8:** several tables, several bytes per step, for a large
  further speedup
- **Hardware CRC:** CRC-32C via the SSE4.2 `crc32` instruction
- **Compile-time table**, instead of building it at startup
- **CRC combine:** the CRC of concatenated data from the two CRCs and the
  second length
- **Forge a CRC:** pick four bytes that make any message hit a chosen CRC, to
  demonstrate the linearity above
