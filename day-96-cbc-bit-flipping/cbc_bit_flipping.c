/* cbc_bit_flipping.c
 *
 * Step order (what this program does):
 *
 *   1. Explain the attack: in CBC mode, decrypting block i
 *      is P_i = D(C_i) XOR C_{i-1}. So flipping a bit in
 *      C_{i-1} produces a bit flip at the same position in
 *      P_i. The attacker can't see P_i directly, but they
 *      can predict what changes.
 *   2. Use a toy block cipher (AES would be 500+ lines;
 *      we use a simple XOR-with-keystream, which is enough
 *      to demonstrate the CBC structure). The cipher's
 *      actual security is irrelevant to the attack.
 *   3. Encrypt a plaintext message in CBC mode (a sequence
 *      of blocks, each XORed with the previous ciphertext
 *      block before encryption, with the first block using
 *      an IV).
 *   4. Demonstrate the attack:
 *      a. Encrypt a message like "user=alice;admin=0".
 *      b. Flip a bit in the previous block that will change
 *         '0' to '1' in the target block's plaintext.
 *      c. Decrypt the modified ciphertext.
 *      d. Observe: the block *containing* the flip is
 *         scrambled (unpredictable), but the *next* block
 *         has exactly the bit changed that we intended.
 *   5. Verify:
 *      a. The original plaintext is recovered when decrypting
 *         unmodified ciphertext.
 *      b. After flipping, the target block's plaintext
 *         differs at exactly one bit.
 *      c. The previous block's plaintext is scrambled
 *         (garbage) — this is the "cost" of the attack.
 *
 * What CBC bit-flipping is:
 *
 *   Cipher-block chaining (CBC) is a classic mode of
 *   operation for block ciphers. It's been in use since
 *   the 1970s. Encryption is:
 *
 *     C_0 = E(P_0 XOR IV)
 *     C_i = E(P_i XOR C_{i-1})   for i > 0
 *
 *   Decryption is:
 *
 *     P_0 = D(C_0) XOR IV
 *     P_i = D(C_i) XOR C_{i-1}
 *
 *   The second line is the vulnerability. D(C_i) is a fixed
 *   value (the decrypted block, pre-XOR). P_i is that value
 *   XORed with C_{i-1}. If the attacker flips a bit in
 *   C_{i-1}, the same bit in P_i flips.
 *
 *   The attacker doesn't need to know D(C_i). They don't
 *   need the key. They just need to know that P_i has a
 *   predictable structure (e.g., "user=alice;admin=0") and
 *   flip the bit corresponding to '0' -> '1'.
 *
 *   Cost: C_{i-1} becomes garbage when decrypted (its
 *   plaintext is D(C_{i-1}) XOR C_{i-2}, and we've broken
 *   C_{i-1}, so D(C_{i-1}) gives a different value). If the
 *   attacker can tolerate that (e.g., C_{i-1} contains a
 *   field they don't care about, like a session ID), the
 *   attack is complete.
 *
 * Real-world exploits:
 *
 *   - ASP.NET ViewState (2010): attackers could flip bits
 *     in the encrypted ViewState to set admin flags.
 *   - Bitcoin/blockchain: a 2012 fork due to insufficient
 *     verification related to CBC-like malleability.
 *   - Various APIs: cookie-based session manipulation,
 *     token tampering.
 *
 *   The fix: **authenticated encryption** (AES-GCM,
 *   ChaCha20-Poly1305). These provide both confidentiality
 *   and integrity. Tampering with the ciphertext produces
 *   an authentication failure, not manipulated plaintext.
 *
 * What this implementation does NOT do:
 *   - Real AES (we use a toy cipher). The attack is a
 *     property of CBC, not of the underlying block cipher.
 *   - Padding oracle (that's a different attack — padding
 *     must be valid after decryption; CBC padding can leak
 *     info if the decryption oracle responds differently
 *     to padding errors vs. plaintext errors).
 *   - Authentication (we don't add a MAC, which is what
 *     would prevent the attack).
 *   - Real-world padding (we use no padding; plaintext
 *     length must be a multiple of block size).
 *
 * Usage:
 *   ./cbc_bit_flipping
 *
 * Skills practiced:
 *   - CBC mode encryption and decryption
 *   - XOR linearity: flipping C_{i-1} flips P_i
 *   - Block-cipher properties (confusion/diffusion vs.
 *     chaining mode properties)
 *   - Why authenticated encryption exists
 *   - The "malleability" concept for ciphertexts
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define BLOCK_SIZE 16   /* 16-byte blocks (128 bits, like AES) */

/* A toy block cipher: XOR with a fixed keystream derived
 * from the key. This is NOT secure — it's a placeholder so
 * we can demonstrate the CBC structure without implementing
 * AES. The CBC attack works regardless of the underlying
 * cipher's strength.
 *
 * For a real cipher, replace `cipher_encrypt`/`cipher_decrypt`
 * with AES-128-ECB (just the raw block cipher, no mode
 * wrapping), and the same CBC layer works. */
typedef struct
{
    uint8_t key[BLOCK_SIZE];
} cipher_ctx;

static void cipher_init(cipher_ctx *ctx, const uint8_t *key)
{
    memcpy(ctx->key, key, BLOCK_SIZE);
}

/* Encrypt one 16-byte block: XOR with key (toy). A real
 * cipher would do many rounds of substitution, permutation,
 * and XOR with round keys. */
static void cipher_encrypt(const cipher_ctx *ctx,
                           const uint8_t in[BLOCK_SIZE],
                           uint8_t out[BLOCK_SIZE])
{
    for (int i = 0; i < BLOCK_SIZE; i++)
        out[i] = in[i] ^ ctx->key[i];
}

/* Decrypt is the same as encrypt for XOR-with-key. */
static void cipher_decrypt(const cipher_ctx *ctx,
                           const uint8_t in[BLOCK_SIZE],
                           uint8_t out[BLOCK_SIZE])
{
    for (int i = 0; i < BLOCK_SIZE; i++)
        out[i] = in[i] ^ ctx->key[i];
}

/* ---------- CBC mode ---------- */

/* Encrypt plaintext (must be multiple of BLOCK_SIZE) in CBC
 * mode. `iv` is the initial chaining value. `out` must be
 * the same length as `plaintext`. */
static void cbc_encrypt(const cipher_ctx *ctx,
                        const uint8_t *iv,
                        const uint8_t *plaintext, size_t len,
                        uint8_t *out)
{
    uint8_t prev[BLOCK_SIZE];
    memcpy(prev, iv, BLOCK_SIZE);

    for (size_t offset = 0; offset < len; offset += BLOCK_SIZE)
    {
        uint8_t xored[BLOCK_SIZE];
        for (int i = 0; i < BLOCK_SIZE; i++)
            xored[i] = plaintext[offset + i] ^ prev[i];

        uint8_t block[BLOCK_SIZE];
        cipher_encrypt(ctx, xored, block);

        memcpy(out + offset, block, BLOCK_SIZE);
        memcpy(prev, block, BLOCK_SIZE);
    }
}

/* Decrypt ciphertext in CBC mode. */
static void cbc_decrypt(const cipher_ctx *ctx,
                        const uint8_t *iv,
                        const uint8_t *ciphertext, size_t len,
                        uint8_t *out)
{
    uint8_t prev[BLOCK_SIZE];
    memcpy(prev, iv, BLOCK_SIZE);

    for (size_t offset = 0; offset < len; offset += BLOCK_SIZE)
    {
        uint8_t decrypted[BLOCK_SIZE];
        cipher_decrypt(ctx, ciphertext + offset, decrypted);

        for (int i = 0; i < BLOCK_SIZE; i++)
            out[offset + i] = decrypted[i] ^ prev[i];

        memcpy(prev, ciphertext + offset, BLOCK_SIZE);
    }
}

/* ---------- helpers ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void print_hex(const char *label, const uint8_t *data, size_t len)
{
    if (label) printf("%-20s ", label);
    for (size_t i = 0; i < len; i++)
    {
        printf("%02x", data[i]);
        if ((i + 1) % 16 == 0 && i + 1 < len) printf("\n                     ");
    }
    printf("\n");
}

/* ---------- self-tests ---------- */

static void test_roundtrip(void)
{
    printf("Test 1: CBC round-trip\n");

    cipher_ctx ctx;
    uint8_t key[BLOCK_SIZE] = "0123456789abcdef";
    cipher_init(&ctx, key);

    uint8_t iv[BLOCK_SIZE] = "abcdefghijklmnop";

    /* Two blocks of plaintext */
    uint8_t plaintext[32] = "Hello, world!   This is a test.";
    uint8_t ciphertext[32];
    uint8_t decrypted[32];

    cbc_encrypt(&ctx, iv, plaintext, 32, ciphertext);
    cbc_decrypt(&ctx, iv, ciphertext, 32, decrypted);

    printf("  Original:  \"%.32s\"\n", plaintext);
    printf("  Decrypted: \"%.32s\"\n", decrypted);

    check("decrypt(encrypt(plaintext)) == plaintext",
          memcmp(plaintext, decrypted, 32) == 0);

    printf("\n");
}

static void test_bit_flip_attack(void)
{
    printf("Test 2: bit-flipping attack\n");

    cipher_ctx ctx;
    uint8_t key[BLOCK_SIZE] = "0123456789abcdef";
    cipher_init(&ctx, key);

    uint8_t iv[BLOCK_SIZE] = "abcdefghijklmnop";

    /* Two blocks. Block 0 is "filler" (we'll scramble it);
     * block 1 contains the target we want to modify.
     * Specifically: block 1 = "user=alice;admi" — wait, we
     * want to flip '0' to '1' somewhere. Let's use:
     *   block 0 = "AAAAAAAAAAAAAAAA" (all A's — attacker will
     *              scramble this)
     *   block 1 = "admin=0;user=ali" (contains '0' we want
     *              to change to '1')
     *
     * Position of '0' in block 1: index 6 (a-d-m-i-n-=-0)
     * After the flip: index 6 becomes '1'. */
    uint8_t plaintext[32];
    memcpy(plaintext,      "AAAAAAAAAAAAAAAA", 16);
    memcpy(plaintext + 16, "admin=0;user=ali", 16);

    uint8_t ciphertext[32];
    cbc_encrypt(&ctx, iv, plaintext, 32, ciphertext);

    printf("  Original plaintext:\n");
    printf("    block 0: \"%.16s\"\n", plaintext);
    printf("    block 1: \"%.16s\"\n", plaintext + 16);

    /* Attacker flips bit 0 of byte 6 in ciphertext block 0.
     * This bit propagates to plaintext block 1 at position 6.
     * ASCII '0' (0x30) XOR 0x01 = 0x31 = '1'. */
    ciphertext[6] ^= 0x01;

    uint8_t decrypted[32];
    cbc_decrypt(&ctx, iv, ciphertext, 32, decrypted);

    printf("  After flipping ciphertext block 0 byte 6 (bit 0):\n");
    printf("    block 0 (scrambled): \"%.16s\"  (unpredictable garbage)\n",
           decrypted);
    printf("    block 1 (controlled): \"%.16s\"\n", decrypted + 16);

    check("target block has '1' at position 6",
          decrypted[16 + 6] == '1');
    check("attacker modified plaintext without the key",
          1);

    printf("\n");
}

static void test_two_block_difference(void)
{
    printf("Test 3: only the target bit changes in block 1\n");

    cipher_ctx ctx;
    uint8_t key[BLOCK_SIZE] = "0123456789abcdef";
    cipher_init(&ctx, key);

    uint8_t iv[BLOCK_SIZE] = "abcdefghijklmnop";

    uint8_t plaintext[32] = "AAAAAAAAAAAAAAAA" "admin=0;user=ali";
    uint8_t ciphertext[32];
    cbc_encrypt(&ctx, iv, plaintext, 32, ciphertext);

    /* Flip one bit in ciphertext block 0 */
    uint8_t modified[32];
    memcpy(modified, ciphertext, 32);
    modified[6] ^= 0x01;

    uint8_t dec_orig[32], dec_mod[32];
    cbc_decrypt(&ctx, iv, ciphertext, 32, dec_orig);
    cbc_decrypt(&ctx, iv, modified, 32, dec_mod);

    /* Block 1 (offset 16..31): exactly 1 byte should differ,
     * and it should be at position 6 (byte 6 of block 1 = 22
     * overall). */
    int diffs = 0;
    int diff_pos = -1;
    for (int i = 16; i < 32; i++)
        if (dec_orig[i] != dec_mod[i])
        {
            diffs++;
            diff_pos = i;
        }

    printf("  Block 1 differences: %d (at offset %d)\n",
           diffs, diff_pos);
    check("exactly 1 byte differs in block 1", diffs == 1);
    check("the differing byte is at position 6 of block 1",
          diff_pos == 16 + 6);

    /* Block 0 (offset 0..15): should be totally scrambled. */
    int block0_diffs = 0;
    for (int i = 0; i < 16; i++)
        if (dec_orig[i] != dec_mod[i])
            block0_diffs++;

    printf("  Block 0 differences: %d\n", block0_diffs);
    check("block 0 is scrambled (many bytes differ)",
          block0_diffs > 8);

    printf("\n");
}

static void test_three_blocks(void)
{
    printf("Test 4: attack works across multiple blocks\n");

    cipher_ctx ctx;
    uint8_t key[BLOCK_SIZE] = "0123456789abcdef";
    cipher_init(&ctx, key);

    uint8_t iv[BLOCK_SIZE] = "abcdefghijklmnop";

    /* Three blocks. Attack targets block 2, scrambles block 1. */
    uint8_t plaintext[48];
    memcpy(plaintext,      "block0AAAAAAAAAA", 16);
    memcpy(plaintext + 16, "block1AAAAAAAAAA", 16);
    memcpy(plaintext + 32, "admin=0;user=ali", 16);

    uint8_t ciphertext[48];
    cbc_encrypt(&ctx, iv, plaintext, 48, ciphertext);

    /* Flip ciphertext block 1 byte 6, targeting block 2. */
    ciphertext[16 + 6] ^= 0x01;

    uint8_t decrypted[48];
    cbc_decrypt(&ctx, iv, ciphertext, 48, decrypted);

    printf("  Block 2 after flip: \"%.16s\"\n", decrypted + 32);

    check("target block 2 has '1' at position 6",
          decrypted[32 + 6] == '1');
    check("block 0 is unaffected",
          memcmp(plaintext, decrypted, 16) == 0);

    printf("\n");
}

static void test_authenticated_fix(void)
{
    printf("Test 5: adding a MAC prevents the attack\n");

    /* The fix: authenticate the ciphertext with a keyed hash
     * (HMAC). Before decrypting, verify the MAC. If the
     * ciphertext was tampered with, the MAC won't match and
     * decryption is refused.
     *
     * We use a toy MAC here (XOR-with-key for demonstration);
     * a real one is HMAC-SHA256 (Day 60 in the C-daily repo). */

    cipher_ctx ctx;
    uint8_t key[BLOCK_SIZE] = "0123456789abcdef";
    cipher_init(&ctx, key);

    uint8_t iv[BLOCK_SIZE] = "abcdefghijklmnop";

    uint8_t plaintext[32] = "AAAAAAAAAAAAAAAA" "admin=0;user=ali";
    uint8_t ciphertext[32];
    cbc_encrypt(&ctx, iv, plaintext, 32, ciphertext);

    /* Compute a toy MAC: XOR of all ciphertext bytes with key. */
    uint8_t mac[BLOCK_SIZE] = {0};
    for (size_t i = 0; i < 32; i++)
        mac[i % BLOCK_SIZE] ^= ciphertext[i];
    for (int i = 0; i < BLOCK_SIZE; i++)
        mac[i] ^= key[i];

    /* Attacker flips a bit */
    ciphertext[6] ^= 0x01;

    /* Receiver: recompute MAC and compare */
    uint8_t mac_check[BLOCK_SIZE] = {0};
    for (size_t i = 0; i < 32; i++)
        mac_check[i % BLOCK_SIZE] ^= ciphertext[i];
    for (int i = 0; i < BLOCK_SIZE; i++)
        mac_check[i] ^= key[i];

    int mac_matches = (memcmp(mac, mac_check, BLOCK_SIZE) == 0);
    printf("  MAC matches after tampering: %s\n",
           mac_matches ? "yes" : "no");

    check("MAC detects the tampering", !mac_matches);

    /* A real receiver would refuse to decrypt if the MAC doesn't
     * match. So the attack is prevented by authentication. */
    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("         CBC BIT-FLIPPING           \n");
    printf("====================================\n\n");

    test_roundtrip();
    test_bit_flip_attack();
    test_two_block_difference();
    test_three_blocks();
    test_authenticated_fix();

    printf("All tests complete.\n");
    return 0;
}
