# Day 87 — hybrid_encryption

**Hybrid encryption** in C: use public-key encryption for a small key, and
symmetric encryption for the bulk of the data. Most secure protocols (TLS,
OpenPGP, S/MIME, SSH, Signal) are built on this pattern.

This program demonstrates the pattern with a **toy RSA** and a **toy block
cipher**. The algorithms are tiny and insecure, but the architecture is the
real one.

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o hybrid_encryption hybrid_encryption.c
./hybrid_encryption
```

## The problem it solves

- **Public-key encryption** (RSA) is slow, and an RSA operation can only
  encrypt a message smaller than its modulus (under 256 bytes for RSA-2048).
  Encrypting 1 MB with RSA alone would take thousands of operations. Each
  private-key operation costs around a millisecond, so decrypting takes
  seconds.
- **Symmetric encryption** (AES, ChaCha20) is fast, running at gigabytes per
  second with hardware support, so 1 MB takes well under a millisecond. But
  both sides need the same secret key, and they have no secure way to agree on
  one if they have never met.

Hybrid encryption uses public-key crypto only to move a small session key
securely, and symmetric crypto for everything else.

## The pattern

```text
Sender (Alice)
  1. Generate a random session key K            (e.g. 256 bits, from a CSPRNG)
  2. Encrypt K with Bob's public key:           C_K = RSA_enc(K, pub_Bob)
  3. Encrypt the message M with K:              C_M = Sym_enc(M, K)
  4. Send (C_K, C_M)

Receiver (Bob)
  1. Decrypt C_K with his private key:          K = RSA_dec(C_K, priv_Bob)
  2. Decrypt C_M with K:                        M = Sym_dec(C_M, K)
```

The cost is **one** RSA operation on a small key plus **one** fast symmetric
pass over the message. That is far cheaper than RSA on everything, and far
more flexible than symmetric-only, which needs a pre-shared key.

**Key transport vs. key agreement.** Encrypting K under a public key (above,
and in this demo) is *key transport*. Many modern protocols instead use
*key agreement* (Diffie-Hellman), where both sides derive K and nothing is
encrypted at all. Both give the same hybrid structure: public-key math sets up
a key, symmetric crypto carries the data. Key agreement with ephemeral keys
also gives forward secrecy; RSA key transport does not.

## What is real and what is toy

| Component           | In real systems                      | In this demo                                  |
|---------------------|--------------------------------------|-----------------------------------------------|
| Public-key part     | RSA-2048+ with OAEP padding, or ECDH | Toy RSA from Day 50: 30-bit modulus, no padding |
| Session key         | 128-256 bits from a CSPRNG           | Must fit under the 30-bit modulus, so the 16-bit cipher key is used |
| Symmetric cipher    | AES-GCM, ChaCha20-Poly1305           | 16-bit block, 16-bit key SPN with the AES S-box and one round |
| Message integrity   | Built into the AEAD cipher           | None                                          |

The toy cipher is **not secure**: a 16-bit key can be brute-forced instantly,
a 30-bit modulus factors instantly, and one SPN round is trivially broken. It
keeps the *structure* of a real cipher (S-box, permutation, round key) at tiny
sizes. A correct AES is a separate project of roughly 500 lines.

## What the demo shows

### 1. Toy cipher round-trip

```text
Original:  0x1234
Encrypted: 0x8A6C
Decrypted: 0x1234
```

The cipher decrypts correctly, as any block cipher must (it is a bijection on
16-bit blocks).

### 2. Hybrid round-trip

```text
Message: "The quick brown fox jumps over the lazy dog"
Length: 43 bytes
RSA-encrypted session key: <30-bit number>
Cipher-encrypted message: 44 bytes (padded to even)
Recovered (first 43 bytes): "The quick brown fox jumps over the lazy dog"
```

The whole cycle works: generate a session key, RSA-encrypt it, encrypt the
message with it, then reverse. The message is padded to a whole number of
16-bit blocks, so the receiver has to know the original length. Real systems
use a self-describing padding scheme such as PKCS#7, or a mode that needs no
padding.

### 3. Tampered session key

Flipping a bit in the RSA-encrypted key makes RSA decryption produce a
*different* session key, so the message decrypts to garbage. Textbook RSA does
not notice; it only shows up if the recipient compares the result to the
original. Real RSA uses OAEP padding, which rejects a tampered ciphertext.

### 4. Tampered ciphertext

Flipping a bit in the encrypted message changes the recovered plaintext, and
the receiver gets no warning. Unauthenticated encryption has real attacks:
bit-flipping, and padding oracles on CBC (Day 69). Modern systems use
**authenticated encryption** (AES-GCM, ChaCha20-Poly1305), which rejects any
modified ciphertext before returning plaintext.

### 5. Timing

```text
RSA decrypt (one operation): ~50 us
Cipher decrypt (one block):  ~1 ns
Ratio: ~50,000x
```

This is for the *toy* parameters (a 30-bit modulus and a 16-bit cipher), so
the ratio is only illustrative. In practice an RSA-2048 private-key operation
takes around a millisecond, while AES with hardware support moves gigabytes per
second. So RSA over a 1 MB message takes seconds, while hybrid takes
milliseconds. That gap is why hybrid encryption exists.

## Where it is used

| Protocol                      | Public-key part                                  | Symmetric part                          |
|-------------------------------|--------------------------------------------------|-----------------------------------------|
| TLS 1.2 (RSA key exchange)    | Client encrypts a premaster secret with the server's RSA key; both sides derive session keys from it | AES-GCM, AES-CBC + HMAC, ChaCha20-Poly1305 |
| TLS 1.2 (ECDHE) and TLS 1.3   | Ephemeral (EC)DH key agreement, keys derived with a KDF; **no RSA key transport** | AEAD (AES-GCM, ChaCha20-Poly1305) |
| OpenPGP                       | Session key encrypted to the recipient's public key (RSA or ECC) | AES (older: IDEA, CAST5) |
| S/MIME                        | Session key encrypted with the recipient's certificate key | AES                       |
| SSH                           | DH / ECDH key exchange                           | AES or ChaCha20-Poly1305                |
| Signal                        | X3DH (now PQXDH) plus the Double Ratchet, which derives fresh keys per message | AES-256-CBC + HMAC-SHA-256 in the reference implementation |

TLS 1.2 with RSA key exchange looks like this:

```text
Client                                                   Server
  | ClientHello (versions, ciphers, random) ------------>  |
  | <---- ServerHello, Certificate (RSA public key), ServerHelloDone
  | ClientKeyExchange (premaster secret, RSA-encrypted) ->  |
  |   both sides derive the master secret and session keys  |
  | ChangeCipherSpec, Finished -------------------------->  |
  | <------------------------- ChangeCipherSpec, Finished  |
  | <==== application data under symmetric keys (AES-GCM) ====>
```

## What hybrid encryption alone does not give you

- **Sender authentication.** Anyone can encrypt to Bob's public key, so Bob
  cannot tell the message came from Alice. Real systems add a signature or a
  MAC keyed from an authenticated handshake.
- **Integrity.** Needs an authenticated cipher mode or encrypt-then-MAC.
- **Forward secrecy.** If K is encrypted to Bob's long-term RSA key, stealing
  that key later decrypts old traffic. Ephemeral Diffie-Hellman avoids this.
- **Safe parameters.** A fresh random key per message, a unique nonce, and
  OAEP padding for RSA all matter.

Not to be confused with "hybrid" post-quantum key exchange (for example
X25519 + ML-KEM), which combines two *public-key* schemes.

## Related days and extensions

- **Related days:** 07 Caesar and 40 Vigenere (classical ciphers), 11 XOR
  (stream-cipher basics), 50 RSA (the public-key half), 57 SHA-256, 60 HMAC,
  69 padding oracle
- **Extend:**
  - add encrypt-then-MAC using your Day 60 HMAC
  - sign the message so the receiver can authenticate the sender
  - replace the RSA key transport with a Diffie-Hellman key agreement (Day 55)
  - implement OAEP padding for the toy RSA
