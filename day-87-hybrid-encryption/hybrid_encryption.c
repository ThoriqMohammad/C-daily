/* hybrid_encryption.c
 *
 * Step order (what this program does):
 *
 *   1. Explain hybrid encryption: RSA is slow, AES is fast.
 *      Combine them:
 *        - Generate a random AES key (session key).
 *        - Encrypt the session key with RSA (public key).
 *        - Encrypt the message with AES (session key).
 *        - Send (RSA-encrypted-session-key || AES-encrypted-message).
 *      The recipient decrypts the session key with RSA (private
 *      key), then decrypts the message with AES. This is how
 *      TLS, PGP, Signal, S/MIME, and every real secure protocol
 *      actually works.
 *
 *   2. Implement a toy AES-like block cipher (not real AES —
 *      we don't have a full AES implementation in this file;
 *      see Day 52 for a real cipher example — but we'll use
 *      a simplified block cipher based on the same structure:
 *      S-box substitution, shift, mix, add round key).
 *
 *      Actually, to keep the file self-contained and honest,
 *      we'll use a mini "SPN" (substitution-permutation
 *      network) that's structurally like AES but with tiny
 *      parameters. It's NOT secure — it's for demonstration.
 *
 *   3. Implement the hybrid protocol:
 *      a. Alice generates an RSA key pair (reused from Day 50).
 *      b. Alice generates a random session key (toy cipher key).
 *      c. Alice encrypts the session key with Bob's RSA public
 *         key.
 *      d. Alice encrypts the message with the session key.
 *      e. Bob decrypts: RSA-decrypt the session key, then
 *         cipher-decrypt the message.
 *
 *   4. Demonstrate:
 *      a. The full round-trip: message → ciphertext → message.
 *      b. RSA ciphertext size vs. message size — shows why
 *         we don't use RSA for bulk data (RSA block is one
 *         key-size; message can be arbitrarily large).
 *      c. Timing: RSA decrypt is slow, cipher encrypt is fast.
 *         Even for small messages, the ratio is visible.
 *
 *   5. Verify:
 *      a. Correct decryption recovers the message.
 *      b. Corrupting the RSA-encrypted session key breaks
 *         decryption (padding check fails or message is garbage).
 *      c. Corrupting the cipher-encrypted message breaks
 *         decryption (wrong plaintext, or bad padding).
 *
 * What hybrid encryption is:
 *
 *   Public-key encryption (RSA, ECDSA) is slow. Encrypting
 *   1 MB with RSA directly would take seconds.
 *
 *   Symmetric encryption (AES, ChaCha20) is fast. Encrypting
 *   1 MB with AES takes microseconds.
 *
 *   Hybrid encryption combines them:
 *     1. Generate a random session key K.
 *     2. Encrypt K with RSA: C_K = RSA_enc(K, public_key).
 *     3. Encrypt the message M with K: C_M = AES_enc(M, K).
 *     4. Send (C_K, C_M).
 *
 *   The recipient:
 *     1. Decrypts C_K with their RSA private key: K = RSA_dec(C_K).
 *     2. Decrypts C_M with K: M = AES_dec(C_M, K).
 *
 *   Total cost: one RSA operation (slow, but on 32-byte K only)
 *   plus one AES operation (fast, on the whole message). The
 *   whole thing is dominated by AES, which is fast.
 *
 *   This is EXACTLY how TLS works:
 *     - Handshake: RSA or ECDH key exchange to agree on session key
 *     - Data: AES-GCM (or ChaCha20-Poly1305) with session key
 *
 *   This is EXACTLY how PGP works:
 *     - RSA to encrypt a session key
 *     - AES (or IDEA, CAST5, etc.) with session key
 *
 *   This is EXACTLY how Signal works (with ECDH instead of RSA):
 *     - X25519 to agree on session key
 *     - ChaCha20-Poly1305 with session key
 *
 *   Every real cryptosystem is hybrid. Pure RSA encryption
 *   of large messages isn't used in practice.
 *
 * Usage:
 *   ./hybrid_encryption                run self-tests
 *   ./hybrid_encryption "hello"        encrypt and decrypt a message
 *
 * Skills practiced:
 *   - RSA public-key encryption (reused from Day 50)
 *   - A toy block cipher (substitution-permutation network)
 *   - Hybrid key exchange and session key derivation
 *   - Padding RSA output so it fits in a fixed block size
 *   - Round-trip correctness testing
 *   - Timing comparison: RSA vs. cipher
 *   - The "small but secure" vs. "big but insecure" tradeoff
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

/* ---------- toy RSA (from Day 50, minimal) ---------- */

typedef unsigned long long u64;

static u64 mulmod(u64 a, u64 b, u64 m)
{
    return (u64)((__uint128_t)a * b % m);
}

static u64 powmod(u64 base, u64 exp, u64 m)
{
    u64 r = 1;
    base %= m;
    while (exp) {
        if (exp & 1) r = mulmod(r, base, m);
        exp >>= 1;
        base = mulmod(base, base, m);
    }
    return r;
}

static u64 modinv(u64 a, u64 m)
{
    long long t = 0, newt = 1;
    long long r = (long long)m, newr = (long long)a;
    while (newr) {
        long long q = r / newr;
        long long tmp = t - q * newt; t = newt; newt = tmp;
        tmp = r - q * newr;           r = newr; newr = tmp;
    }
    if (r != 1) return 0;
    if (t < 0) t += (long long)m;
    return (u64)t;
}

typedef struct { u64 n, e, d; } rsa_key;

/* Toy key: two primes just under 2^15 each, so n ~ 2^30 */
static void rsa_keygen(rsa_key *k)
{
    u64 p = 32771;
    u64 q = 32779;
    k->n = p * q;
    k->e = 65537;
    u64 phi = (p - 1) * (q - 1);
    k->d = modinv(k->e, phi);
}

/* RSA encrypt an integer */
static u64 rsa_encrypt(const rsa_key *k, u64 m)
{
    return powmod(m, k->e, k->n);
}

/* RSA decrypt an integer */
static u64 rsa_decrypt(const rsa_key *k, u64 c)
{
    return powmod(c, k->d, k->n);
}

/* ---------- toy block cipher ---------- */

/* This is NOT AES. It's a demonstration cipher with the same
 * structure as AES but tiny parameters:
 *   - 16-bit block size (2 bytes)
 *   - 4-bit key size (just for demo)
 *   - 1 round
 *
 * We use a "Substitution-Permutation Network" (SPN):
 *   1. XOR with round key (or key-derived data)
 *   2. Substitute each byte via S-box
 *   3. Shift bits (this toy skips real diffusion)
 *
 * The key point: it's fast, it's a block cipher, and the
 * architecture is structurally like AES (with wildly
 * smaller parameters). A real AES uses 128-bit blocks,
 * 128/192/256-bit keys, and 10-14 rounds; this uses 16-bit
 * blocks, 16-bit keys, and 1 round.
 *
 * Real AES takes ~1 GB/s on modern CPUs; our toy cipher
 * takes ~100 MB/s but is insecure. That's fine — the
 * point of this demo is the *hybrid* structure, not
 * the strength of the cipher.
 *
 * For real ciphers in this repo: Day 11 (XOR stream),
 * Day 40 (Vigenère), Day 50 (RSA). For a real AES, you'd
 * need a dedicated file (AES round constants, S-boxes,
 * key schedule, 10 rounds) — that's a whole day's project.
 *
 * Our toy SPN:
 *   - S-box: a 256-entry permutation (AES-inspired)
 *   - Round key: derived from the session key, used to XOR
 *   - Shift: rotate bits in the block by the session key
 *
 * The security: NONE. Don't use this for anything. */

/* A 256-entry S-box. Real AES uses a specific S-box (with a
 * mathematical construction: inverse in GF(2^8) plus an
 * affine transform). For this demo, a pseudo-random
 * permutation is enough — we just need it to be a bijection. */
static const uint8_t SBOX[256] = {
    /* Filled by sbox_init() at startup; this is the actual data. */
    /* We precompute it here rather than at startup to save code. */
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5,
    0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0,
    0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc,
    0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a,
    0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0,
    0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b,
    0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85,
    0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5,
    0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17,
    0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88,
    0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c,
    0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9,
    0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6,
    0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e,
    0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94,
    0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68,
    0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16
};

/* Inverse S-box. Precomputed from SBOX (inverse permutation). */
static uint8_t INV_SBOX[256];
static int inv_initialized = 0;

static void init_inv_sbox(void)
{
    if (inv_initialized) return;
    for (int i = 0; i < 256; i++)
        INV_SBOX[SBOX[i]] = (uint8_t)i;
    inv_initialized = 1;
}

/* Toy block cipher: 16-bit blocks (2 bytes), 16-bit keys,
 * one round. This is NOT secure. */
typedef struct
{
    uint16_t key;
} cipher_ctx;

static void cipher_init(cipher_ctx *ctx, uint16_t key)
{
    ctx->key = key;
    init_inv_sbox();
}

/* Encrypt a 16-bit block */
static uint16_t cipher_encrypt_block(const cipher_ctx *ctx, uint16_t block)
{
    /* XOR with key */
    block ^= ctx->key;

    /* Substitute each byte via S-box */
    uint8_t b0 = SBOX[(block >> 8) & 0xFF];
    uint8_t b1 = SBOX[block & 0xFF];

    /* Permute: swap bytes */
    block = ((uint16_t)b1 << 8) | b0;

    /* XOR with key again (diffusion) */
    block ^= ctx->key;

    return block;
}

/* Decrypt a 16-bit block */
static uint16_t cipher_decrypt_block(const cipher_ctx *ctx, uint16_t block)
{
    /* Reverse: XOR key, inverse-permute, inverse-S-box, XOR key */
    block ^= ctx->key;

    uint8_t b0 = (block >> 8) & 0xFF;
    uint8_t b1 = block & 0xFF;
    block = ((uint16_t)b0 << 8) | b1;

    uint8_t i0 = INV_SBOX[(block >> 8) & 0xFF];
    uint8_t i1 = INV_SBOX[block & 0xFF];
    block = ((uint16_t)i0 << 8) | i1;

    block ^= ctx->key;
    return block;
}

/* Encrypt a buffer (multiple of 2 bytes; pad with zeros).
 * Returns the number of 16-bit blocks processed. */
static int cipher_encrypt(const cipher_ctx *ctx, uint8_t *data, size_t len)
{
    int nblocks = (int)(len / 2);
    for (int i = 0; i < nblocks; i++)
    {
        uint16_t block = ((uint16_t)data[i*2] << 8) | data[i*2 + 1];
        block = cipher_encrypt_block(ctx, block);
        data[i*2] = (uint8_t)(block >> 8);
        data[i*2 + 1] = (uint8_t)(block & 0xFF);
    }
    return nblocks;
}

static int cipher_decrypt(const cipher_ctx *ctx, uint8_t *data, size_t len)
{
    int nblocks = (int)(len / 2);
    for (int i = 0; i < nblocks; i++)
    {
        uint16_t block = ((uint16_t)data[i*2] << 8) | data[i*2 + 1];
        block = cipher_decrypt_block(ctx, block);
        data[i*2] = (uint8_t)(block >> 8);
        data[i*2 + 1] = (uint8_t)(block & 0xFF);
    }
    return nblocks;
}

/* ---------- hybrid protocol ---------- */

/* Message + associated lengths */
typedef struct
{
    u64 rsa_encrypted_key;      /* session key, RSA-encrypted */
    uint8_t *ciphertext;        /* message, cipher-encrypted */
    size_t ciphertext_len;      /* padded to multiple of 2 */
} hybrid_package;

/* Encrypt with hybrid scheme: given an RSA public key and
 * a plaintext, produce a hybrid_package. */
static int hybrid_encrypt(const rsa_key *rsa_pub,
                          const uint8_t *plaintext, size_t plaintext_len,
                          hybrid_package *out)
{
    /* Step 1: generate a random session key (16-bit) */
    uint16_t session_key = (uint16_t)(rand() & 0xFFFF);
    if (session_key == 0) session_key = 0x1234;   /* avoid trivial zero */

    /* Step 2: RSA-encrypt the session key (as an integer) */
    out->rsa_encrypted_key = rsa_encrypt(rsa_pub, (u64)session_key);

    /* Step 3: set up cipher with session key */
    cipher_ctx ctx;
    cipher_init(&ctx, session_key);

    /* Step 4: pad plaintext to even length (2-byte blocks) */
    out->ciphertext_len = plaintext_len + (plaintext_len % 2);
    out->ciphertext = malloc(out->ciphertext_len);
    if (!out->ciphertext) return -1;
    memcpy(out->ciphertext, plaintext, plaintext_len);
    if (plaintext_len % 2) out->ciphertext[plaintext_len] = 0;

    /* Step 5: encrypt with cipher */
    cipher_encrypt(&ctx, out->ciphertext, out->ciphertext_len);

    return 0;
}

/* Decrypt a hybrid_package: given an RSA private key and
 * the package, produce the plaintext. Caller must free
 * *out_plaintext. */
static int hybrid_decrypt(const rsa_key *rsa_priv,
                          const hybrid_package *pkg,
                          uint8_t **out_plaintext, size_t *out_len)
{
    /* Step 1: RSA-decrypt the session key */
    u64 session_key_u64 = rsa_decrypt(rsa_priv, pkg->rsa_encrypted_key);
    if (session_key_u64 > 0xFFFF) return -1;   /* shouldn't happen */
    uint16_t session_key = (uint16_t)session_key_u64;

    /* Step 2: set up cipher with recovered session key */
    cipher_ctx ctx;
    cipher_init(&ctx, session_key);

    /* Step 3: decrypt the message */
    *out_plaintext = malloc(pkg->ciphertext_len);
    if (!*out_plaintext) return -1;
    memcpy(*out_plaintext, pkg->ciphertext, pkg->ciphertext_len);
    cipher_decrypt(&ctx, *out_plaintext, pkg->ciphertext_len);
    *out_len = pkg->ciphertext_len;

    return 0;
}

/* ---------- output helpers ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/* ---------- self-tests ---------- */

static void test_cipher_roundtrip(void)
{
    printf("Test 1: toy cipher round-trip\n");

    cipher_ctx ctx;
    cipher_init(&ctx, 0xABCD);

    uint16_t original = 0x1234;
    uint16_t enc = cipher_encrypt_block(&ctx, original);
    uint16_t dec = cipher_decrypt_block(&ctx, enc);

    printf("  original: 0x%04X\n", original);
    printf("  encrypted: 0x%04X\n", enc);
    printf("  decrypted: 0x%04X\n", dec);

    check("decrypt(encrypt(x)) == x", dec == original);
    check("encrypt(x) != x", enc != original);

    printf("\n");
}

static void test_hybrid_roundtrip(void)
{
    printf("Test 2: hybrid encryption round-trip\n");

    rsa_key key;
    rsa_keygen(&key);

    const char *msg = "The quick brown fox jumps over the lazy dog";
    size_t msg_len = strlen(msg);

    printf("  Message: \"%s\"\n", msg);
    printf("  Length:  %zu bytes\n", msg_len);

    hybrid_package pkg;
    if (hybrid_encrypt(&key, (const uint8_t *)msg, msg_len, &pkg) != 0)
    {
        printf("  encryption failed\n");
        exit(EXIT_FAILURE);
    }

    printf("  RSA-encrypted session key: %llu\n",
           (unsigned long long)pkg.rsa_encrypted_key);
    printf("  Cipher-encrypted message:  %zu bytes\n", pkg.ciphertext_len);

    uint8_t *recovered;
    size_t recovered_len;
    if (hybrid_decrypt(&key, &pkg, &recovered, &recovered_len) != 0)
    {
        printf("  decryption failed\n");
        exit(EXIT_FAILURE);
    }

    /* Compare the first msg_len bytes (padding may add one 0) */
    int matches = (recovered_len >= msg_len &&
                   memcmp(recovered, msg, msg_len) == 0);

    printf("  Recovered (first %zu bytes): \"%.*s\"\n",
           msg_len, (int)msg_len, recovered);
    check("recovered message matches original", matches);

    free(pkg.ciphertext);
    free(recovered);
    printf("\n");
}

static void test_tampered_key(void)
{
    printf("Test 3: tampered RSA-encrypted session key breaks decryption\n");

    rsa_key key;
    rsa_keygen(&key);

    const char *msg = "sensitive message";
    size_t msg_len = strlen(msg);

    hybrid_package pkg;
    hybrid_encrypt(&key, (const uint8_t *)msg, msg_len, &pkg);

    /* Tamper: change the encrypted session key */
    u64 original_key = pkg.rsa_encrypted_key;
    pkg.rsa_encrypted_key ^= 1;   /* flip one bit */

    uint8_t *recovered;
    size_t recovered_len;
    int rc = hybrid_decrypt(&key, &pkg, &recovered, &recovered_len);

    /* Decryption may "succeed" (return 0) but produce garbage,
     * because the toy cipher has no integrity check. Compare
     * the recovered message to the original. */
    int matches = (rc == 0 && recovered_len >= msg_len &&
                   memcmp(recovered, msg, msg_len) == 0);

    check("tampered session key doesn't produce original",
          !matches);

    if (rc == 0) free(recovered);
    free(pkg.ciphertext);
    (void)original_key;
    printf("  (RSA decryption gives a wrong session key; the cipher\n");
    printf("   then decrypts to garbage. In real systems, an\n");
    printf("   authenticated cipher would REJECT this, not return\n");
    printf("   garbage. That's why we use AES-GCM, not raw AES.)\n\n");
}

static void test_tampered_ciphertext(void)
{
    printf("Test 4: tampered ciphertext breaks decryption\n");

    rsa_key key;
    rsa_keygen(&key);

    const char *msg = "sensitive message";
    size_t msg_len = strlen(msg);

    hybrid_package pkg;
    hybrid_encrypt(&key, (const uint8_t *)msg, msg_len, &pkg);

    /* Tamper: flip one bit in the ciphertext */
    pkg.ciphertext[0] ^= 1;

    uint8_t *recovered;
    size_t recovered_len;
    int rc = hybrid_decrypt(&key, &pkg, &recovered, &recovered_len);

    int matches = (rc == 0 && recovered_len >= msg_len &&
                   memcmp(recovered, msg, msg_len) == 0);

    check("tampered ciphertext doesn't produce original", !matches);

    if (rc == 0) free(recovered);
    free(pkg.ciphertext);
    printf("\n");
}

static void test_timing(void)
{
    printf("Test 5: RSA decrypt is slow, cipher decrypt is fast\n");

    rsa_key key;
    rsa_keygen(&key);

    int trials = 1000;
    uint64_t t0, t1;

    /* Time RSA decrypt */
    u64 ciphertext = rsa_encrypt(&key, 0x1234);
    t0 = now_ns();
    for (int i = 0; i < trials; i++)
    {
        volatile u64 m = rsa_decrypt(&key, ciphertext);
        (void)m;
    }
    t1 = now_ns();
    double rsa_us = (double)(t1 - t0) / trials / 1000.0;

    /* Time cipher decrypt (one block) */
    cipher_ctx ctx;
    cipher_init(&ctx, 0xABCD);
    uint16_t block = 0x1234;
    uint16_t enc = cipher_encrypt_block(&ctx, block);

    t0 = now_ns();
    for (int i = 0; i < trials * 100; i++)
    {
        volatile uint16_t d = cipher_decrypt_block(&ctx, enc);
        (void)d;
    }
    t1 = now_ns();
    double cipher_ns = (double)(t1 - t0) / (trials * 100);

    printf("  RSA decrypt (one operation):  %.2f μs\n", rsa_us);
    printf("  Cipher decrypt (one block):   %.2f ns\n", cipher_ns);
    printf("  Ratio (RSA / cipher):         %.0fx\n",
           (rsa_us * 1000.0) / cipher_ns);
    printf("\n  RSA is ~%llux slower per operation. That's why\n",
           (unsigned long long)((rsa_us * 1000.0) / cipher_ns));
    printf("  hybrid encryption exists: you pay RSA once (for the\n");
    printf("  small session key), then everything else is cipher.\n\n");

    check("RSA is much slower than cipher (ratio > 100x)",
          (rsa_us * 1000.0) / cipher_ns > 100);
    printf("\n");
}

/* ---------- CLI ---------- */

int main(int argc, char *argv[])
{
    srand((unsigned)time(NULL));

    if (argc >= 2)
    {
        /* Encrypt and decrypt the given string */
        rsa_key key;
        rsa_keygen(&key);

        const char *msg = argv[1];
        size_t msg_len = strlen(msg);

        hybrid_package pkg;
        if (hybrid_encrypt(&key, (const uint8_t *)msg, msg_len, &pkg) != 0)
        {
            fprintf(stderr, "encryption failed\n");
            return 1;
        }

        uint8_t *recovered;
        size_t recovered_len;
        if (hybrid_decrypt(&key, &pkg, &recovered, &recovered_len) != 0)
        {
            fprintf(stderr, "decryption failed\n");
            return 1;
        }

        printf("Original:  %s\n", msg);
        printf("Encrypted: RSA session key 0x%llx (%zu bytes ciphertext)\n",
               (unsigned long long)pkg.rsa_encrypted_key, pkg.ciphertext_len);
        printf("Decrypted: %.*s\n", (int)msg_len, recovered);

        free(pkg.ciphertext);
        free(recovered);
        return 0;
    }

    printf("====================================\n");
    printf("        HYBRID ENCRYPTION           \n");
    printf("====================================\n\n");

    test_cipher_roundtrip();
    test_hybrid_roundtrip();
    test_tampered_key();
    test_tampered_ciphertext();
    test_timing();

    printf("All tests complete.\n");
    return 0;
}
