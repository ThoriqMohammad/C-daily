# Day 96 — cbc_bit_flipping

The **CBC bit-flipping attack**: flipping a bit in one ciphertext block of a CBC-mode-encrypted message causes a predictable bit flip in the *next* block's plaintext, without knowing the key. The "cost" is that the block containing the flip gets scrambled. Demonstrates why authenticated encryption (AES-GCM, ChaCha20-Poly1305) replaced raw CBC for confidentiality.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o cbc_bit_flipping cbc_bit_flipping.c
./cbc_bit_flipping
```

No extra flags or libraries.

## How it works

### CBC mode

Cipher-block chaining encrypts a sequence of 16-byte blocks:

```
C_0 = E(P_0 XOR IV)
C_i = E(P_i XOR C_{i-1})   for i > 0
```

Where `E` is the block cipher (AES, in a real system; XOR-with-key
in this demo, which is enough to demonstrate the *chaining*
structure).

Decryption is:

```
P_0 = D(C_0) XOR IV
P_i = D(C_i) XOR C_{i-1}
```

The key property: `P_i` is computed as `D(C_i)` XOR `C_{i-1}`.
`D(C_i)` is fixed once the ciphertext is set (the attacker can't
change it without the key). But `C_{i-1}` is *also* part of the
ciphertext, and the attacker can modify it.

If the attacker flips bit `b` in `C_{i-1}`, then:

- `P_i[b]` flips (predictable — the attacker knows what changes).
- `P_{i-1}` becomes scrambled (because `D(C_{i-1})` is now a
  different value, being the decryption of the modified ciphertext).

**The attack is a consequence of CBC's chaining structure**, not
of a weak underlying block cipher. AES-CBC has the same vulnerability.

### The attack in code

Setup (from `test_bit_flip_attack`):

```
plaintext  = "AAAAAAAAAAAAAAAA" "admin=0;user=ali"
              ^ block 0          ^ block 1
```

The attacker wants `admin=0` to become `admin=1`. The '0' is at
byte 6 of block 1.

The attack:

1. Flip bit 0 of byte 6 in ciphertext block 0:
   `ciphertext[6] ^= 0x01`.
2. Decrypt the modified ciphertext.
3. Block 1's plaintext at byte 6 changes from `'0'` (0x30) to
   `'1'` (0x31) — exactly the change the attacker wanted.
4. Block 0's plaintext becomes garbage — the "cost" the attacker
   pays.

In this demo, block 0 is `"AAAAAAAAAAAAAAAA"` (all A's), so the
garbage is harmless. A real attack would arrange for block 0 to
contain something the attacker doesn't care about (a session ID,
a checksum, a timestamp, etc.) — or accept the corruption as
acceptable noise.

### Why this matters

The attack is well-known and has been exploited:

- **ASP.NET ViewState (2010)** — a concrete CVE. The encrypted
  ViewState contained the user's role; by flipping bits in the
  previous block, attackers could set the `admin` flag in the
  next block.
- **Various cookie/session systems** — any system that uses
  CBC encryption of sensitive data without a MAC.

The fix: **authenticated encryption** (AEAD). AES-GCM and
ChaCha20-Poly1305 provide confidentiality *and* integrity. A
tampered ciphertext fails the authentication tag check and is
rejected — no manipulated plaintext.

CBC with HMAC (Encrypt-then-MAC) is also safe if implemented
correctly. The rule: **never decrypt without first verifying
a MAC** (or use an AEAD mode).

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 5
tests, each verifying a specific aspect of the attack or the fix.

| Test | What it verifies |
|------|------------------|
| 1. CBC round-trip | `decrypt(encrypt(plaintext))` returns the original |
| 2. Bit-flipping attack | After flipping `ciphertext[6]`, `'0'` in block 1 becomes `'1'` |
| 3. Two-block difference | Block 1 differs in exactly 1 byte; block 0 is scrambled |
| 4. Three-block attack | Attack on block 2 scrambles block 1 but leaves block 0 intact |
| 5. Authenticated fix | A MAC detects the tampering |

Test 2 is the demonstration: the attacker doesn't need the key,
doesn't need to decrypt, and gets a predictable plaintext change.
Test 3 verifies the "cost" (block 0 scrambled) and the "control"
(block 1 changed at exactly one byte). Test 5 shows the fix
authenticated encryption — a MAC computed over the ciphertext
detects the flip.

## Implementation notes

- **The block cipher is a toy.** `cipher_encrypt` is just
  `plaintext XOR key`. Real AES does 10-14 rounds of substitution
  and permutation with a key schedule. But the CBC attack does
  not depend on the block cipher being weak — it's a property of
  the chaining mode. Any block cipher (AES-128, AES-256, the
  toy one here) exhibits it under CBC.

- **No padding.** The plaintext must be a multiple of 16 bytes
  for this demo. Real CBC implementations use PKCS#7 padding
  to fill the last block, which introduces the *padding oracle*
  attack (a different vulnerability — see Day 69). For this
  demo, the plaintext is exactly 32 bytes (two 16-byte blocks),
  so no padding is needed.

- **No authentication.** CBC alone provides confidentiality but
  not integrity. The demo's `test_authenticated_fix` shows the
  fix conceptually: compute a MAC over the ciphertext, and
  verify it before decrypting. If the attacker flips a bit,
  the MAC won't match, and decryption is refused.

- **The MAC in test 5 is also a toy.** It's XOR-with-key, which
  is trivially forgeable. A real MAC is HMAC-SHA256 (Day 60)
  or similar. The point is conceptual: *any* MAC over the
  ciphertext would prevent the attack, because the attacker
  can't forge a valid MAC after tampering without the key.

- **The block size is 16 bytes** (128 bits), matching AES.
  Real CBC with AES uses this block size. The demo's toy cipher
  doesn't have blocks per se (it's a byte-wise XOR), but the
  CBC wrapper treats it as a 16-byte-block cipher.

- **The IV is fixed** in the demo (`"abcdefghijklmnop"`). In
  real use, the IV must be random and unpredictable per
  message (otherwise the first block leaks information). The
  demo doesn't simulate IV reuse or IV-misuse attacks; those
  are separate vulnerabilities.

- **No key schedule.** The demo's `cipher_ctx` is just a
  16-byte key. Real ciphers expand a short key into many
  round keys. Irrelevant for demonstrating the CBC attack.

- **The attack is byte-oriented** in this demo (we flip bit 0
  of a byte). Bit-level attacks (flipping a specific bit of a
  specific byte) work the same way — the math is identical,
  the granularity is finer. The demo's byte-level choice keeps
  the code simpler and the outputs readable (printable ASCII).

- **Real-world attacks are usually field-level.** The attacker
  knows the plaintext structure (e.g., "session ID is at
  bytes 0-15, admin flag is at byte 16") and flips the bit
  that changes a specific field. The demo's `"admin=0"` ->
  `"admin=1"` example is exactly this pattern.

## What you can extend

- **Real AES-CBC**: replace the toy cipher with AES-128-ECB
  (the raw block cipher, no mode wrapper). The CBC logic
  stays the same. Requires ~300 lines of AES code or a
  library like OpenSSL.
- **PKCS#7 padding**: add padding before CBC encryption
  (and unpadding after decryption). This opens up the
  padding oracle attack as a follow-up demo.
- **Encrypt-then-MAC**: implement the HMAC-SHA256-based
  authenticated encryption scheme. Verify that tampered
  ciphertexts are rejected before decryption.
- **AES-GCM**: the modern alternative. Uses a completely
  different construction (counter mode + GHASH for
  authentication). No CBC, no bit-flipping vulnerability.
- **CTR mode attack**: in CTR mode, flipping a bit in the
  ciphertext flips the same bit in the plaintext (no
  chaining to scramble). Similar attack, no "cost" block.
- **Padding oracle demo**: combine this with a padding
  oracle to show how CBC + padding + error messages = full
  decryption. That's a much more powerful attack; Day 69
  in this repo has a related demo for RSA.
- **IV reuse attack**: encrypt two messages with the same
  IV. The XOR of their ciphertexts equals the XOR of their
  plaintexts. Classic information leak.

## Assumptions to verify

- **The underlying block cipher is deterministic.** CBC
  requires the block cipher `E` to be a function (same input
  → same output). This demo's toy cipher is (XOR-with-key is
  a function). Real AES is. Not an issue.

- **The attacker knows the plaintext structure.** The attack
  requires the attacker to know *what* they want to change
  (e.g., '0' -> '1' in the admin flag). If the attacker
  doesn't know where the field is, they can't target a
  specific bit. For known protocols (ASP.NET ViewState,
  cookies), the structure is public.

- **The attacker can submit modified ciphertexts.** The
  attack assumes the attacker can modify ciphertext and
  get the recipient to decrypt it. In a network protocol,
  this is easy. In some contexts (e.g., local storage with
  no network access), the attack is irrelevant.

- **The demo's toy cipher is intentionally weak.** The
  README says so explicitly. The CBC bit-flipping attack
  does not require a weak cipher — it works against AES-CBC
  too. But the demo's toy cipher means you can't use this
  code to explore *other* attacks (e.g., key recovery).

- **No performance claims.** The demo operates on 32-byte
  and 48-byte plaintexts. Performance is microseconds.
  The README doesn't claim it's fast or slow — it's a
  correctness demo, not a benchmark.

- **The MAC in test 5 is illustrative.** It's XOR-based,
  not a real MAC. A real MAC (HMAC) is unforgeable. The
  demo's claim "MAC detects tampering" is true for the
  specific tampering in the test; it doesn't claim the
  toy MAC is secure against all forgery.

## Commit message

```
Day 96: cbc_bit_flipping — CBC mode malleability, bit-flip attack
```
