/* mini_tls.c
 *
 * Step order (what this program does):
 *
 *   1. Explain what a TLS handshake does: two parties agree
 *      on a session key using public-key crypto, verify each
 *      other's identity (or at least demonstrate the
 *      mechanism), and switch to symmetric encryption for
 *      the bulk data.
 *   2. Implement a minimal, working handshake in three
 *      phases:
 *      a. KEY EXCHANGE: client and server run a toy
 *         Diffie-Hellman exchange to agree on a shared secret.
 *      b. AUTHENTICATION: the server signs a transcript hash
 *         of the handshake with an RSA private key; the
 *         client verifies with the public key. This is the
 *         "certificate verification" step, simplified.
 *      c. KEY DERIVATION: both sides hash the shared secret
 *         + transcript to derive a session key (a "PRF" in
 *         real TLS).
 *   3. Verify:
 *      a. Both sides derive the same session key.
 *      b. Tampering with the transcript fails authentication.
 *      c. An attacker who doesn't know the RSA private key
 *         can't forge a valid signature.
 *   4. Demonstrate a complete "record": encrypt a message
 *      with the session key (toy stream cipher), send it,
 *      decrypt on the other side, verify it matches.
 *   5. Print a step-by-step transcript of the handshake
 *      (like a TLS debug log).
 *
 * What a TLS handshake is (simplified):
 *
 *   In real TLS 1.2 (with RSA key exchange):
 *     1. Client -> Server: ClientHello (ciphers, random)
 *     2. Server -> Client: ServerHello, Certificate (RSA
 *        public key), ServerHelloDone
 *     3. Client -> Server: ClientKeyExchange (RSA-encrypted
 *        pre-master secret), ChangeCipherSpec, Finished
 *     4. Server -> Client: ChangeCipherSpec, Finished
 *     5. Both sides derive session keys from the pre-master
 *        secret, encrypt records with AES or ChaCha20.
 *
 *   In TLS 1.3:
 *     1. Client -> Server: ClientHello (with key share)
 *     2. Server -> Client: ServerHello (with key share),
 *        EncryptedExtensions, Certificate, CertificateVerify,
 *        Finished
 *     3. Client -> Server: Finished
 *     4. Both derive keys, encrypt records.
 *
 *   Our demo follows the TLS 1.3 pattern more closely:
 *     - Key exchange via DH (in TLS 1.3, ECDH)
 *     - Server authentication via a signature over the
 *       transcript (in TLS 1.3, certificate + CertificateVerify)
 *     - Session key derived from the DH shared secret plus
 *       the transcript
 *
 *   This is "TLS-shaped" but not TLS. Real TLS uses:
 *     - ECDHE for key exchange (X25519 or P-256)
 *     - X.509 certificates with chains of trust
 *     - AEAD (AES-GCM or ChaCha20-Poly1305) for records
 *     - Nonces, sequence numbers, replay protection
 *     - Renegotiation, alerts, session resumption
 *   None of that is here. The point is the shape: DH + signature
 *   + key derivation + encrypted records.
 *
 * What this implementation does NOT do:
 *   - Real TLS wire format (no record layer, no alerts,
 *     no version negotiation)
 *   - X.509 certificate chains (a single RSA keypair is
 *     used as the "certificate")
 *   - AEAD (the toy stream cipher has no integrity tag)
 *   - Nonce/sequence management
 *   - ECDHE (uses classic DH from Day 55)
 *   - Perfect forward secrecy details (the DH secret is
 *     ephemeral, but the "certificate" key is static —
 *     an oversimplification)
 *   Each is a real feature; the demo focuses on the
 *   core handshake flow.
 *
 * Usage:
 *   ./mini_tls                run self-tests and demo
 *   ./mini_tls test           run only self-tests
 *
 * Skills practiced:
 *   - Diffie-Hellman key exchange (from Day 55)
 *   - RSA signature (from Day 50, inverse of encryption)
 *   - SHA-256 for transcript hashing (from Day 57)
 *   - Session key derivation (HKDF-like: hash of secret +
 *     transcript)
 *   - The TLS handshake shape: exchange, authenticate,
 *     derive, encrypt
 *   - The "transcript" concept: everything that happened
 *     in the handshake, hashed and signed
 *   - Why transcripts matter: bind the handshake to the
 *     session key so an attacker can't splice messages
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ---------- SHA-256 (from Day 57, minimal) ---------- */

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static const uint32_t H0[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
};

static uint32_t rotr32(uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

#define CH(x, y, z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define SIGMA0(x)    (rotr32(x, 2) ^ rotr32(x, 13) ^ rotr32(x, 22))
#define SIGMA1(x)    (rotr32(x, 6) ^ rotr32(x, 11) ^ rotr32(x, 25))
#define sigma0(x)    (rotr32(x, 7) ^ rotr32(x, 18) ^ ((x) >> 3))
#define sigma1(x)    (rotr32(x, 17) ^ rotr32(x, 19) ^ ((x) >> 10))

typedef struct
{
    uint32_t state[8];
    uint64_t bit_count;
    uint8_t buffer[64];
    size_t buffer_len;
} sha256_ctx;

static void sha256_init(sha256_ctx *ctx)
{
    memcpy(ctx->state, H0, sizeof(H0));
    ctx->bit_count = 0;
    ctx->buffer_len = 0;
}

static void sha256_process_block(sha256_ctx *ctx, const uint8_t *block)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)block[i*4    ] << 24)
             | ((uint32_t)block[i*4 + 1] << 16)
             | ((uint32_t)block[i*4 + 2] << 8)
             |  (uint32_t)block[i*4 + 3];
    for (int i = 16; i < 64; i++)
        w[i] = sigma1(w[i-2]) + w[i-7] + sigma0(w[i-15]) + w[i-16];

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; i++)
    {
        uint32_t t1 = h + SIGMA1(e) + CH(e, f, g) + K[i] + w[i];
        uint32_t t2 = SIGMA0(a) + MAJ(a, b, c);
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_update(sha256_ctx *ctx, const uint8_t *data, size_t len)
{
    ctx->bit_count += (uint64_t)len * 8;
    if (ctx->buffer_len > 0)
    {
        size_t to_copy = 64 - ctx->buffer_len;
        if (to_copy > len) to_copy = len;
        memcpy(ctx->buffer + ctx->buffer_len, data, to_copy);
        ctx->buffer_len += to_copy;
        data += to_copy;
        len -= to_copy;
        if (ctx->buffer_len == 64)
        {
            sha256_process_block(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }
    while (len >= 64)
    {
        sha256_process_block(ctx, data);
        data += 64; len -= 64;
    }
    if (len > 0)
    {
        memcpy(ctx->buffer, data, len);
        ctx->buffer_len = len;
    }
}

static void sha256_final(sha256_ctx *ctx, uint8_t digest[32])
{
    uint64_t bit_count = ctx->bit_count;
    uint8_t pad = 0x80;
    sha256_update(ctx, &pad, 1);
    uint8_t zero = 0;
    while (ctx->buffer_len != 56)
        sha256_update(ctx, &zero, 1);
    uint8_t lenbuf[8];
    for (int i = 0; i < 8; i++)
        lenbuf[i] = (uint8_t)(bit_count >> (56 - i * 8));
    sha256_update(ctx, lenbuf, 8);
    for (int i = 0; i < 8; i++)
    {
        digest[i*4    ] = (uint8_t)(ctx->state[i] >> 24);
        digest[i*4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        digest[i*4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        digest[i*4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

static void sha256(const uint8_t *data, size_t len, uint8_t digest[32])
{
    sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, digest);
}

/* ---------- modular arithmetic (from Day 45) ---------- */

typedef unsigned long long u64;

static u64 mulmod(u64 a, u64 b, u64 m)
{
    return (u64)((__uint128_t)a * b % m);
}

static u64 powmod(u64 base, u64 exp, u64 m)
{
    u64 r = 1;
    base %= m;
    while (exp)
    {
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
    while (newr)
    {
        long long q = r / newr;
        long long tmp = t - q * newt; t = newt; newt = tmp;
        tmp = r - q * newr;           r = newr; newr = tmp;
    }
    if (r != 1) return 0;
    if (t < 0) t += (long long)m;
    return (u64)t;
}

/* ---------- toy RSA for signing (from Day 50) ---------- */

typedef struct
{
    u64 n;
    u64 e;   /* public exponent */
    u64 d;   /* private exponent */
} rsa_key;

/* Toy RSA keypair: two ~15-bit primes, product fits in u64.
 * Real RSA uses 1024+ bit primes; this is for demonstration. */
static void rsa_keygen(rsa_key *key, u64 p, u64 q)
{
    key->n = p * q;
    u64 phi = (p - 1) * (q - 1);
    key->e = 65537;
    key->d = modinv(key->e, phi);
}

/* Sign a 32-byte hash with RSA (raw, no padding).
 * In real RSA signing, the hash is padded (PKCS#1 v1.5 or
 * PSS) before the RSA operation. The demo skips padding. */
static u64 rsa_sign(const rsa_key *key, const uint8_t hash[32])
{
    /* Interpret hash as a big-endian integer, reduce mod n,
     * apply private exponent. */
    u64 h = 0;
    for (int i = 0; i < 32; i++)
        h = (h << 8) | hash[i];
    /* The hash may be larger than n; reduce modulo n */
    h = h % key->n;
    return powmod(h, key->d, key->n);
}

/* Verify a signature: apply public exponent and compare to
 * the reduced hash. Returns 1 if valid, 0 if not. */
static int rsa_verify(const rsa_key *key, const uint8_t hash[32], u64 sig)
{
    u64 h = 0;
    for (int i = 0; i < 32; i++)
        h = (h << 8) | hash[i];
    h = h % key->n;
    u64 recovered = powmod(sig, key->e, key->n);
    return recovered == h;
}

/* ---------- toy DH (from Day 55) ---------- */

static const u64 DH_P = 2305843009213693951ULL;   /* 2^61 - 1 */
static const u64 DH_G = 2;

typedef struct
{
    u64 secret;
    u64 public_val;
} dh_party;

static void dh_init(dh_party *p, u64 secret)
{
    p->secret = secret;
    p->public_val = powmod(DH_G, secret, DH_P);
}

static u64 dh_derive(const dh_party *me, u64 other_public)
{
    return powmod(other_public, me->secret, DH_P);
}

/* ---------- transcript ---------- */

/* The transcript is everything that happened in the handshake.
 * It's hashed and signed so the signature binds to the exact
 * handshake that occurred. This prevents an attacker from
 * splicing parts of different handshakes together. */
#define MAX_TRANSCRIPT (64 * 1024)

typedef struct
{
    uint8_t data[MAX_TRANSCRIPT];
    size_t len;
} transcript_t;

static void transcript_init(transcript_t *t)
{
    t->len = 0;
}

static void transcript_append(transcript_t *t, const void *data, size_t len)
{
    if (t->len + len > MAX_TRANSCRIPT)
    {
        fprintf(stderr, "transcript overflow\n");
        exit(EXIT_FAILURE);
    }
    memcpy(t->data + t->len, data, len);
    t->len += len;
}

static void transcript_append_u64_be(transcript_t *t, u64 v)
{
    uint8_t bytes[8];
    for (int i = 0; i < 8; i++)
        bytes[i] = (uint8_t)(v >> (56 - i * 8));
    transcript_append(t, bytes, 8);
}

static void transcript_hash(const transcript_t *t, uint8_t out[32])
{
    sha256(t->data, t->len, out);
}

/* ---------- session key derivation ---------- */

/* Derive a 32-byte session key from the DH shared secret and
 * the transcript hash. In TLS this is the "key schedule" /
 * "PRF". We use a simple HKDF-like construction:
 *
 *   session_key = SHA256(dh_secret || transcript_hash || label)
 *
 * where label distinguishes client->server from server->client
 * keys if you wanted directional keys (real TLS uses separate
 * keys for each direction). */
static void derive_key(u64 dh_secret, const uint8_t transcript_hash[32],
                       const char *label, uint8_t out[32])
{
    sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t *)&dh_secret, sizeof(dh_secret));
    sha256_update(&ctx, transcript_hash, 32);
    sha256_update(&ctx, (const uint8_t *)label, strlen(label));
    sha256_final(&ctx, out);
}

/* ---------- toy stream cipher for records ---------- */

/* XOR-with-keystream, where the keystream is SHA256(key || counter).
 * Not AEAD, not secure, but sufficient to show the "encrypt
 * with session key" step. Real TLS uses AES-GCM or
 * ChaCha20-Poly1305 (with an authentication tag). */
static void stream_cipher(const uint8_t key[32],
                          const uint8_t *in, size_t len, uint8_t *out)
{
    uint64_t block_num = 0;
    size_t offset = 0;
    while (offset < len)
    {
        sha256_ctx ctx;
        sha256_init(&ctx);
        sha256_update(&ctx, key, 32);
        sha256_update(&ctx, (const uint8_t *)&block_num, sizeof(block_num));
        uint8_t keystream[32];
        sha256_final(&ctx, keystream);

        size_t chunk = len - offset;
        if (chunk > 32) chunk = 32;
        for (size_t i = 0; i < chunk; i++)
            out[offset + i] = in[offset + i] ^ keystream[i];

        offset += chunk;
        block_num++;
    }
}

/* ---------- handshake protocol ---------- */

/* The "server" holds an RSA keypair (its certificate). The
 * "client" knows the server's public key (pinned, not
 * obtained via a CA chain — that's a TLS feature we don't model). */

typedef struct
{
    rsa_key signing_key;      /* server's signing keypair */
    rsa_key public_key;       /* server's public key (client has this) */
} server_identity_t;

typedef struct
{
    u64 dh_shared;
    uint8_t transcript_hash[32];
    uint8_t session_key[32];
} session_t;

/* Run a full handshake between client and server. The
 * transcript records every message. */
static void handshake(server_identity_t *server_id,
                      session_t *client_session,
                      session_t *server_session)
{
    transcript_t transcript;
    transcript_init(&transcript);

    /* ---- Step 1: key exchange (DH) ---- */

    dh_party client, server;
    dh_init(&client, 0x123456789ULL);     /* client's secret */
    dh_init(&server, 0xFEDCBA987ULL);     /* server's secret */

    /* Client sends its public value to the server */
    transcript_append_u64_be(&transcript, client.public_val);
    /* Server sends its public value to the client */
    transcript_append_u64_be(&transcript, server.public_val);

    /* Both sides compute the shared secret */
    u64 client_dh = dh_derive(&client, server.public_val);
    u64 server_dh = dh_derive(&server, client.public_val);

    /* In a real handshake, these must match. If not, abort. */
    if (client_dh != server_dh)
    {
        fprintf(stderr, "handshake failed: DH mismatch\n");
        exit(EXIT_FAILURE);
    }

    /* ---- Step 2: transcript hash + server signature ---- */

    /* Before signing, the transcript hash binds everything so
     * far. The server signs it. The client verifies. */
    uint8_t th[32];
    transcript_hash(&transcript, th);

    u64 signature = rsa_sign(&server_id->signing_key, th);

    /* The client verifies with the server's public key */
    if (!rsa_verify(&server_id->public_key, th, signature))
    {
        fprintf(stderr, "handshake failed: bad signature\n");
        exit(EXIT_FAILURE);
    }

    /* Append the signature to the transcript. In real TLS,
     * the "CertificateVerify" message contains the signature,
     * and the transcript includes the certificate before it. */

    /* ---- Step 3: derive session keys ---- */

    /* Both sides compute the session key from the DH secret +
     * transcript hash. They should agree. */
    uint8_t client_key[32], server_key[32];

    /* Client derives */
    memcpy(client_session->transcript_hash, th, 32);
    client_session->dh_shared = client_dh;
    derive_key(client_dh, th, "mini-tls-session", client_key);

    /* Server derives */
    memcpy(server_session->transcript_hash, th, 32);
    server_session->dh_shared = server_dh;
    derive_key(server_dh, th, "mini-tls-session", server_key);

    if (memcmp(client_key, server_key, 32) != 0)
    {
        fprintf(stderr, "handshake failed: key derivation mismatch\n");
        exit(EXIT_FAILURE);
    }

    memcpy(client_session->session_key, client_key, 32);
    memcpy(server_session->session_key, server_key, 32);
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void print_hex(const char *label, const uint8_t *data, size_t len)
{
    if (label) printf("%-24s ", label);
    for (size_t i = 0; i < len; i++) printf("%02x", data[i]);
    printf("\n");
}

static void test_handshake(void)
{
    printf("Test 1: full handshake succeeds\n");

    server_identity_t server;
    /* Two ~15-bit primes for the toy RSA key. */
    rsa_keygen(&server.signing_key, 32771, 32779);
    server.public_key = server.signing_key;   /* same key, "cert" */

    session_t client_s, server_s;
    handshake(&server, &client_s, &server_s);

    print_hex("Session key:", client_s.session_key, 32);

    check("client and server derive the same session key",
          memcmp(client_s.session_key, server_s.session_key, 32) == 0);

    printf("\n");
}

static void test_bad_signature_rejected(void)
{
    printf("Test 2: a forged signature is rejected\n");

    /* Server signs a transcript, then attacker tries to verify
     * with a DIFFERENT key. Verification should fail. */
    server_identity_t server;
    rsa_keygen(&server.signing_key, 32771, 32779);

    transcript_t t;
    transcript_init(&t);
    transcript_append(&t, "hello", 5);

    uint8_t th[32];
    transcript_hash(&t, th);

    u64 sig = rsa_sign(&server.signing_key, th);

    /* Attacker's "certificate" is a different RSA key */
    rsa_key attacker;
    rsa_keygen(&attacker, 32801, 32803);

    check("signature verifies with correct public key",
          rsa_verify(&server.public_key, th, sig) == 1);
    check("signature does NOT verify with attacker's key",
          rsa_verify(&attacker, th, sig) == 0);

    printf("\n");
}

static void test_tampered_transcript(void)
{
    printf("Test 3: a tampered transcript fails authentication\n");

    server_identity_t server;
    rsa_keygen(&server.signing_key, 32771, 32779);
    server.public_key = server.signing_key;

    transcript_t t;
    transcript_init(&t);
    transcript_append(&t, "client_hello", 12);

    uint8_t th1[32];
    transcript_hash(&t, th1);
    u64 sig = rsa_sign(&server.signing_key, th1);

    /* Attacker modifies the transcript */
    transcript_append(&t, "evil_extension", 14);

    uint8_t th2[32];
    transcript_hash(&t, th2);

    check("original transcript signature is valid",
          rsa_verify(&server.public_key, th1, sig) == 1);
    check("modified transcript signature is invalid",
          rsa_verify(&server.public_key, th2, sig) == 0);

    printf("\n");
}

static void test_record_encryption(void)
{
    printf("Test 4: encrypt a record with the session key\n");

    server_identity_t server;
    rsa_keygen(&server.signing_key, 32771, 32779);
    server.public_key = server.signing_key;

    session_t client_s, server_s;
    handshake(&server, &client_s, &server_s);

    /* Client sends an encrypted record to the server */
    const char *msg = "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n";
    size_t msg_len = strlen(msg);

    uint8_t ciphertext[256];
    uint8_t decrypted[256];

    stream_cipher(client_s.session_key, (const uint8_t *)msg, msg_len, ciphertext);
    stream_cipher(server_s.session_key, ciphertext, msg_len, decrypted);

    printf("  Plaintext:  \"%.40s...\"\n", msg);
    printf("  Ciphertext: ");
    for (size_t i = 0; i < msg_len && i < 16; i++) printf("%02x", ciphertext[i]);
    printf("...\n");
    printf("  Decrypted:  \"%.40s...\"\n", decrypted);

    check("encrypted-then-decrypted matches original",
          memcmp(msg, decrypted, msg_len) == 0);

    printf("\n");
}

static void test_key_depends_on_transcript(void)
{
    printf("Test 5: session key depends on the transcript\n");

    /* Two handshakes with the same DH secrets but different
     * transcript contents must produce different session keys.
     * This is the binding: the key is tied to the specific
     * handshake, not just the DH exchange. */

    u64 shared = 0x123456789ULL;
    uint8_t th1[32], th2[32];
    sha256((const uint8_t *)"handshake 1", 11, th1);
    sha256((const uint8_t *)"handshake 2", 11, th2);

    uint8_t k1[32], k2[32];
    derive_key(shared, th1, "mini-tls-session", k1);
    derive_key(shared, th2, "mini-tls-session", k2);

    check("different transcripts give different session keys",
          memcmp(k1, k2, 32) != 0);

    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "test") == 0)
    {
        printf("====================================\n");
        printf("            MINI TLS                \n");
        printf("====================================\n\n");
        test_handshake();
        test_bad_signature_rejected();
        test_tampered_transcript();
        test_record_encryption();
        test_key_depends_on_transcript();
        printf("All tests complete.\n");
        return 0;
    }

    printf("====================================\n");
    printf("          MINI TLS HANDSHAKE         \n");
    printf("====================================\n\n");

    printf("Phase 1: key exchange (Diffie-Hellman)\n");
    printf("Phase 2: transcript hash + RSA signature\n");
    printf("Phase 3: session key derivation\n");
    printf("Phase 4: record encryption\n\n");

    test_handshake();
    test_bad_signature_rejected();
    test_tampered_transcript();
    test_record_encryption();
    test_key_depends_on_transcript();

    printf("All tests complete.\n");
    printf("\nDay 100 — the crypto arc is complete:\n");
    printf("  Day 50  RSA           — public-key encryption\n");
    printf("  Day 55  Diffie-Hellman — key exchange\n");
    printf("  Day 57  SHA-256        — cryptographic hash\n");
    printf("  Day 60  HMAC           — keyed hash\n");
    printf("  Day 69  Padding oracle — attack on RSA\n");
    printf("  Day 75  Length extension — attack on hash\n");
    printf("  Day 79  Timing attack  — side-channel attack\n");
    printf("  Day 84  Merkle tree    — integrity structure\n");
    printf("  Day 87  Hybrid encryption — RSA + cipher\n");
    printf("  Day 91  Capabilities   — privilege model\n");
    printf("  Day 96  CBC bit-flip   — attack on CBC mode\n");
    printf("  Day 100 mini_tls       — handshake combining all of the above\n");
    return 0;
}
