# Day 100 — mini_tls

A **TLS-shaped handshake** combining the crypto primitives
from the entire series: Diffie-Hellman key exchange (Day 55),
RSA signatures (Day 50), SHA-256 transcript hashing (Day 57),
session key derivation (HKDF-like), and stream encryption for
records. Not real TLS — but the same shape: exchange,
authenticate, derive, encrypt.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o mini_tls mini_tls.c
./mini_tls              # run all demos and tests
./mini_tls test         # run only self-tests
```

No extra flags or libraries.

## How it works

### The handshake, in four phases

**Phase 1: Key exchange (Diffie-Hellman)**

Client and server each pick a DH secret, compute their public
value, and exchange them. Both derive the same shared secret
`dh_shared`. This is Day 55's protocol, inlined.

**Phase 2: Transcript hash + RSA signature**

All messages so far (the DH public values) are concatenated
into a **transcript**. The transcript is hashed with SHA-256.
The server signs the hash with its RSA private key. The client
verifies the signature with the server's public key.

This is the "certificate verification" step, simplified.
In real TLS, the server sends an X.509 certificate (which
contains the public key) and a `CertificateVerify` message
(signature over the transcript). Here, the "certificate"
is just the RSA keypair, and the signature is over the
transcript hash.

**Phase 3: Session key derivation**

Both sides compute:

```
session_key = SHA256(dh_secret || transcript_hash || "mini-tls-session")
```

This is an **HKDF-like key derivation**: the session key is
bound to both the DH secret and the specific handshake
transcript. If an attacker modifies the transcript, the
transcript hash changes, and the session key changes.

**Phase 4: Record encryption**

Messages are XORed with a keystream derived from the session
key (stream cipher). Both sides can encrypt and decrypt.

### Why transcripts matter

The transcript is what makes the handshake **bound** to the
session key. Without it:

- An attacker could splice messages from different handshakes.
- A man-in-the-middle could substitute DH values without
  detection.
- The signature would only cover "the key exchange happened,"
  not "the exact exchange that happened."

By hashing the entire transcript and signing that hash, the
server commits to the specific handshake. The client verifies
that the transcript it saw is the one the server signed. If
anything was tampered with, the hash differs and the
signature fails.

### Example: a complete handshake

```
Phase 1: key exchange
  Client DH public:  0x1a2b3c4d...
  Server DH public:  0x9e8f7a6b...
  Shared secret:     0x5d4c3b2a... (both sides agree)

Phase 2: transcript hash + signature
  Transcript hash:   0x1234abcd...
  Server signs with RSA private key -> signature
  Client verifies with RSA public key -> valid

Phase 3: derive session key
  Client derives:    0x6f7e8d9c... (32 bytes)
  Server derives:    0x6f7e8d9c... (matches)

Phase 4: encrypt record
  Plaintext:  "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n"
  Ciphertext: 0x4a5b6c7d...
  Decrypted:  "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n"
```

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 5
tests with 8 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Handshake | Client and server derive the same session key |
| 2. Bad signature | Forged signature with a different key is rejected |
| 3. Tampered transcript | Modifying the transcript invalidates the signature |
| 4. Record encryption | Encrypted message decrypts back to original |
| 5. Key depends on transcript | Different transcripts give different session keys |

Test 3 is the most important: it verifies that the transcript
is actually bound into the signature. If the transcript hash
isn't part of what the server signs, this test would fail
(the signature would verify against the modified transcript).

Test 5 is a complementary check: even with the same DH secret,
different transcripts produce different session keys. This
is the "transcript binding" property — the session key is
tied to the specific handshake, not just the key exchange.

## Implementation notes

- **Not real TLS.** No wire format, no record layer, no
  version negotiation, no alerts, no X.509 certificates,
  no AEAD, no nonce management. The demo is the *shape*
  of a TLS handshake: DH exchange, signature over
  transcript, key derivation, encrypted records.

- **The RSA keypair is the "certificate".** In real TLS,
  the certificate is an X.509 structure containing the
  server's public key, signed by a CA. The client
  validates the certificate chain. The demo skips the
  CA chain entirely — the client "already knows" the
  server's public key (pinned). This models the case
  where the client trusts the server's identity by
  some out-of-band mechanism.

- **RSA signing without padding.** Real RSA signatures
  use PKCS#1 v1.5 or PSS padding to prevent forging.
  The demo skips padding: it applies `powmod(hash_mod_n,
  d, n)` directly. This is insecure (deterministic,
  no padding), but it demonstrates the "sign a hash
  with private exponent" mechanics. Day 50's RSA
  implementation also skips padding for the same
  pedagogical reason.

- **The DH exchange is ephemeral.** Both parties pick a
  random secret for this handshake. In real TLS 1.3,
  ECDHE is used (ephemeral elliptic-curve DH), which
  gives **perfect forward secrecy**: even if the server's
  long-term key is later compromised, past handshakes
  can't be decrypted because the ephemeral DH secrets
  were discarded. The demo's DH is classic (integer
  DH from Day 55, not ECDHE), but the ephemeral-ness
  is the same idea.

- **The session key derivation is HKDF-like but
  simplified.** Real HKDF (RFC 5869) has two phases:
  extract (combine multiple inputs into a pseudo-random
  key) and expand (produce multiple output keys from
  that). Real TLS derives 4 keys per session (client
  write key, server write key, client write IV, server
  write IV). The demo derives a single 32-byte key
  from `dh_secret || transcript_hash || label`.

- **The stream cipher is not AEAD.** Real TLS records
  use authenticated encryption (AES-GCM or ChaCha20-Poly1305),
  which produces both ciphertext and an authentication
  tag. Tampering with the ciphertext is detected (the
  tag won't verify). The demo's stream cipher (XOR
  with SHA256-derived keystream) has **no integrity
  tag**: an attacker can flip bits in the ciphertext
  and the decryption produces bit-flipped plaintext.
  This is exactly the vulnerability that Day 96's
  CBC bit-flipping attack demonstrates. Real TLS
  uses AEAD specifically to prevent this.

- **The transcript is a byte buffer, not a hash chain.**
  Real TLS accumulates the transcript as a rolling
  hash (or a data structure that lets it re-hash).
  The demo appends all messages to a buffer and
  hashes at the end. For a small handshake, this is
  fine. For long sessions (with renegotiation), you'd
  want the rolling hash.

- **The server signs the transcript *before* the client
  has sent its final message.** In real TLS 1.3, the
  server signs after `ServerHello`, but the client's
  final `Finished` message is also part of the transcript,
  and both sides verify the transcript hash at the end.
  The demo signs early (after DH exchange, before any
  other messages) to keep the flow simple. Real TLS
  has more steps because it wants the client to prove
  its own possession of the session key (the `Finished`
  message is an HMAC over the transcript with the
  session key).

- **No "Finished" message.** Real TLS has a `Finished`
  message at the end of the handshake: an HMAC over the
  transcript, computed with the session key. This
  verifies that both sides have the same session key
  and that the transcript wasn't tampered with. The
  demo skips this — both sides just compute the key
  and assume it's shared. (The DH check and signature
  check serve as partial substitutes, but `Finished`
  is a distinct step.)

- **No nonce / sequence number for records.** Each
  record in real TLS has a sequence number (implicit,
  incremented per record) and (in TLS 1.3) an explicit
  nonce. This prevents replay attacks and ensures that
  identical plaintexts produce different ciphertexts.
  The demo's stream cipher doesn't have nonces, so
  identical plaintexts produce identical ciphertexts.
  Fine for a demo, not for production.

- **The RSA key sizes are tiny.** `rsa_keygen(&server.signing_key,
  32771, 32779)` uses two ~15-bit primes, giving a
  30-bit modulus. This is trivially factorable. Real
  RSA uses 2048-bit moduli. The demo's RSA is for
  demonstrating the sign/verify flow, not security.

- **The DH prime is 2^61 - 1.** This is a Mersenne
  prime; the discrete-log problem for it is not
  hard at scale (a 61-bit prime can be brute-forced
  in hours with specialized hardware, and much faster
  with a quantum computer). Day 55 used the same
  prime for the same reason — real DH uses 2048+ bit
  primes. The demo's DH is for structure, not security.

## What you can extend

- **Real AEAD**: use ChaCha20-Poly1305 or AES-GCM.
  Adds an authentication tag to each record, so
  tampering is detected. Requires implementing the
  Poly1305 MAC (or GHASH for AES-GCM).
- **Nonce management**: add per-record sequence numbers
  and nonces (like real TLS's implicit nonces).
- **`Finished` message**: HMAC over the transcript
  with the session key, at the end of the handshake.
  Verifies both sides agree on the key.
- **X.509 certificate parsing**: parse a DER-encoded
  X.509 cert and extract the public key + signature.
  Validates against a CA (a separate keypair).
- **ECDHE**: replace integer DH with elliptic-curve
  DH (X25519 or P-256). Much shorter keys, similar
  security.
- **Key schedule**: full HKDF (extract + expand) to
  derive multiple keys (client/server write keys,
  IVs).
- **Record layer**: length-prefixed records, sequence
  numbers, rekeying after N bytes.
- **Alerts**: `close_notify`, `handshake_failure`,
  etc. Real TLS has a full alert protocol.
- **Renegotiation**: start a new handshake mid-session.
  Complex, mostly deprecated in modern TLS.
- **Compare with OpenSSL**: run `openssl s_server` and
  `s_client` with a self-signed cert, use `-msg` to
  dump the handshake messages. The demo's messages
  are a subset of what you'll see.
- **TLS 1.3 exact flow**: implement the exact message
  sequence (ClientHello, ServerHello, EncryptedExtensions,
  Certificate, CertificateVerify, Finished) with the
  exact transcript hash ordering. This would let you
  interop with real TLS 1.3 servers (modulo the
  cryptographic primitives).

## Assumptions to verify

- **Not real TLS.** The demo does not produce wire-format
  TLS messages and cannot interoperate with any TLS
  library or server. It is "TLS-shaped" — same
  conceptual steps, simplified implementations. Do not
  use this for any real security purpose.
- **RSA signing is unpadded.** No PKCS#1 v1.5 or PSS
  padding. Signing the same hash twice produces the
  same signature. Not secure against chosen-message
  attacks. Real RSA signing uses padding for
  security. Day 50 and Day 69's READMEs discuss
  why padding matters.
- **DH uses a 61-bit prime.** Not secure at scale.
  Real DH uses 2048+ bit primes (or ECDHE for
  equivalent security at shorter keys). The demo
  is for demonstrating the *protocol shape*, not
  achieving cryptographic security.
- **The session key derivation is a simplified HKDF.**
  Real HKDF has extract and expand phases, and
  derives multiple keys. The demo derives one key
  from `SHA256(dh_secret || transcript_hash || label)`.
- **The stream cipher is XOR-with-SHA256 keystream.**
  No authentication tag. Tampering is not detected
  (bit-flipping the ciphertext flips bits in the
  plaintext). Real TLS uses AEAD.
- **The transcript binds the handshake to the session
  key.** Modifying the transcript changes the
  transcript hash, which changes the session key,
  which (if the attacker modifies records after the
  handshake) causes decryption to produce garbage.
  This is a partial integrity guarantee, not full
  AEAD-level integrity.
- **No verification of DH public values.** Real TLS
  rejects DH public values that are 0, 1, or in
  small subgroups (to prevent small-subgroup attacks).
  The demo doesn't validate them.
- **No replay protection.** Real TLS has per-record
  sequence numbers and MACs over them. The demo
  doesn't. Identical messages produce identical
  ciphertexts, which is a known weakness (chosen-
  plaintext analysis is easier).
- **The RSA keypair is used for both signing and
  "certificate identity".** Real TLS separates these:
  the certificate contains a public key (for
  signature verification), and the server proves
  possession of the private key via the
  CertificateVerify signature. The demo conflates
  these — the "certificate" IS the RSA keypair.
- **No external tools were used to verify the demo.**
  The tests verify internal consistency (both sides
  derive the same key, tampered transcript fails,
  etc.). Interoperability with real TLS
  implementations is not tested — and would fail
  because the wire format doesn't match.

## Commit message

```
Day 100: mini_tls — TLS-shaped handshake from DH, RSA, SHA-256, hybrid crypto
```
