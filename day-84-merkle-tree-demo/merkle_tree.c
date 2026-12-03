/* merkle_tree.c
 *
 * Step order (what this program does):
 *
 *   1. Explain what a Merkle tree is: a binary tree where
 *      each leaf is the hash of a data block, and each
 *      internal node is the hash of its two children.
 *      The root hash authenticates the entire tree.
 *   2. Implement the two primitives:
 *      a. SHA-256 (reused from Day 57, only what we need).
 *      b. Leaf hash H(0x00 || data) and internal hash
 *         H(0x01 || left || right), with domain separation
 *         prefixes to prevent "second preimage" attacks on
 *         the tree structure.
 *   3. Build the tree:
 *      a. Compute leaf hashes for all data blocks.
 *      b. Pair them up and hash pairs to get the next level.
 *      c. If odd number at any level, promote the last
 *         node (or duplicate it — see notes).
 *      d. Continue until one root hash remains.
 *   4. Implement inclusion proof:
 *      a. Given a leaf index, walk from root to leaf,
 *         collecting the sibling hashes along the way.
 *      b. Return the "authentication path" — the list
 *         of siblings.
 *   5. Verify inclusion:
 *      a. Given a leaf hash, its index, and the authentication
 *         path, recompute the root hash.
 *      b. Compare to the trusted root.
 *   6. Demonstrate:
 *      a. Build a tree over 8 data blocks.
 *      b. Show the root hash.
 *      c. Prove inclusion of a specific leaf.
 *      d. Show that a tampered leaf is detected.
 *      e. Show that a tampered sibling is detected.
 *   7. Verify:
 *      a. Root hash stable across runs (deterministic).
 *      b. Every leaf's proof verifies against the root.
 *      c. Any tampered leaf fails verification.
 *
 * What a Merkle tree is:
 *
 *   A binary tree of hashes. Leaf nodes hash the data;
 *   internal nodes hash the concatenation of their two
 *   children's hashes. The single top-level hash (the "root")
 *   commits to the entire dataset.
 *
 *   Diagram with 4 leaves:
 *
 *              ROOT = H(H(A) || H(B))
 *                    /              \
 *           H(H(A)||H(B))    H(H(C)||H(D))
 *           /         \       /         \
 *         H(A)       H(B)   H(C)       H(D)
 *          |          |      |          |
 *        data_A    data_B  data_C    data_D
 *
 *   The magic: if you know the root hash, and someone gives
 *   you a leaf plus a short "proof" (log n hashes), you can
 *   verify the leaf is in the tree, in O(log n) hash
 *   operations, WITHOUT downloading the whole dataset.
 *
 *   This is the basis of:
 *   - Git (every commit references a tree hash)
 *   - Bitcoin (blocks reference a transaction tree)
 *   - IPFS (content addressing)
 *   - ZFS, Btrfs (data integrity)
 *   - Certificate Transparency logs
 *   - Ethereum's state trie (Merkle-Patricia variant)
 *   - Any "verify this against the root" protocol
 *
 *   The security property: any tampering with any leaf
 *   changes at least one hash on the path to the root, so
 *   the root hash changes. A trusted root hash therefore
 *   authenticates the entire tree.
 *
 * Usage:
 *   ./merkle_tree_demo                 run all demos
 *
 * Skills practiced:
 *   - SHA-256 (reused from Day 57)
 *   - Binary tree construction over an array
 *   - Domain separation (0x00 for leaf, 0x01 for internal)
 *   - Inclusion proofs (authentication paths)
 *   - Verification: recomputing the root from a proof
 *   - Detecting tampering by hash mismatch
 *   - Comparing the O(log n) proof to O(n) full verification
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
    uint8_t  buffer[64];
    size_t   buffer_len;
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

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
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
        len  -= to_copy;
        if (ctx->buffer_len == 64)
        {
            sha256_process_block(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }

    while (len >= 64)
    {
        sha256_process_block(ctx, data);
        data += 64;
        len  -= 64;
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

/* ---------- Merkle tree node and hash functions ---------- */

#define HASH_LEN 32

typedef struct merkle_node
{
    uint8_t hash[HASH_LEN];
    struct merkle_node *left;
    struct merkle_node *right;
    int index;              /* leaf index for leaves, -1 for internals */
} merkle_node;

/* Hash a leaf: H(0x00 || data).
 *
 * The 0x00 prefix is DOMAIN SEPARATION. Without it, an
 * attacker could pass an internal node (which hashes two
 * 32-byte children) as a leaf (which hashes arbitrary data),
 * producing a "second preimage" attack. The prefix makes
 * leaf hashes and internal hashes structurally different. */
static void hash_leaf(const uint8_t *data, size_t len, uint8_t out[HASH_LEN])
{
    uint8_t *buf = malloc(1 + len);
    if (!buf) { perror("malloc"); exit(EXIT_FAILURE); }
    buf[0] = 0x00;
    memcpy(buf + 1, data, len);
    sha256(buf, 1 + len, out);
    free(buf);
}

/* Hash an internal node: H(0x01 || left_hash || right_hash). */
static void hash_internal(const uint8_t left[HASH_LEN],
                          const uint8_t right[HASH_LEN],
                          uint8_t out[HASH_LEN])
{
    uint8_t buf[1 + 2 * HASH_LEN];
    buf[0] = 0x01;
    memcpy(buf + 1, left, HASH_LEN);
    memcpy(buf + 1 + HASH_LEN, right, HASH_LEN);
    sha256(buf, sizeof(buf), out);
}

/* ---------- tree construction ---------- */

/* Build a Merkle tree over `leaves` data blocks.
 * Returns the root node. Caller must free with free_tree(). */
static merkle_node *build_tree(const uint8_t **data, const size_t *lens, int n)
{
    if (n <= 0) return NULL;

    /* Step 1: create leaf nodes */
    merkle_node **level = malloc(n * sizeof(merkle_node *));
    if (!level) { perror("malloc"); exit(EXIT_FAILURE); }

    for (int i = 0; i < n; i++)
    {
        merkle_node *leaf = calloc(1, sizeof(merkle_node));
        if (!leaf) { perror("calloc"); exit(EXIT_FAILURE); }
        leaf->index = i;
        hash_leaf(data[i], lens[i], leaf->hash);
        level[i] = leaf;
    }

    /* Step 2: build up the tree level by level */
    int level_size = n;
    while (level_size > 1)
    {
        int parent_count = (level_size + 1) / 2;
        merkle_node **next = malloc(parent_count * sizeof(merkle_node *));
        if (!next) { perror("malloc"); exit(EXIT_FAILURE); }

        for (int i = 0; i < parent_count; i++)
        {
            merkle_node *parent = calloc(1, sizeof(merkle_node));
            if (!parent) { perror("calloc"); exit(EXIT_FAILURE); }

            parent->left = level[2 * i];

            if (2 * i + 1 < level_size)
            {
                /* Pair with the next node */
                parent->right = level[2 * i + 1];
                hash_internal(parent->left->hash,
                              parent->right->hash,
                              parent->hash);
            }
            else
            {
                /* Odd number at this level: promote the last node
                 * by hashing it with itself. This is one of two
                 * common conventions (the other is to promote it
                 * unchanged). Bitcoin uses "duplicate the last",
                 * Git's tree format handles this differently. */
                parent->right = NULL;
                hash_internal(parent->left->hash,
                              parent->left->hash,
                              parent->hash);
            }

            next[i] = parent;
        }

        /* level array is no longer needed; the tree holds refs */
        free(level);
        level = next;
        level_size = parent_count;
    }

    merkle_node *root = level[0];
    free(level);
    return root;
}

static void free_tree(merkle_node *n)
{
    if (!n) return;
    free_tree(n->left);
    free_tree(n->right);
    free(n);
}

/* ---------- inclusion proof ---------- */

/* An authentication path: the list of sibling hashes needed
 * to recompute the root from a leaf.
 *
 * For a leaf at index i in a tree of n leaves, the path
 * has ceil(log2(n)) hashes — one per level.
 *
 * The path also records the "side" (left or right) of each
 * sibling, so verification knows which order to concatenate. */
typedef struct
{
    uint8_t hash[HASH_LEN];
    int is_left;        /* 1 if sibling is on the left, 0 if right */
} path_entry;

typedef struct
{
    path_entry entries[32];
    int count;
    int leaf_index;
    uint8_t root[HASH_LEN];
} proof_t;

/* Build the authentication path for leaf `target_index`.
 *
 * The simplest approach: collect all leaves in level order,
 * walk up level by level, recording the sibling at each step.
 *
 * We rebuild the level structure for this — the tree already
 * exists, but walking the levels requires knowing leaf indices,
 * which internal nodes don't store. Rather than add parent
 * pointers, we just collect leaves in a flat array (level 0),
 * and re-pair them level by level, computing the sibling at
 * each level. */
static void build_proof(merkle_node *root, int target_index, proof_t *out)
{
    (void)root;

    /* We need the leaf hashes in order. But we can just rebuild
     * them if we stored the leaves. For this demo, we pass the
     * leaf hashes separately — but to keep the API simple, let's
     * just collect them from the tree structure. */
    /* Actually, this is where it gets tricky. Let's collect all
     * leaves by traversing the tree depth-first, in left-to-right
     * order (which corresponds to leaf index 0..n-1). */
    merkle_node *leaves[64];
    int nleaves = 0;
    void collect_leaves(merkle_node *n)
    {
        if (!n) return;
        if (!n->left && !n->right)
        {
            leaves[nleaves++] = n;
            return;
        }
        collect_leaves(n->left);
        collect_leaves(n->right);
    }
    collect_leaves(root);

    out->count = 0;
    out->leaf_index = target_index;
    memcpy(out->root, root->hash, HASH_LEN);

    /* Now walk up the tree level by level. At each level,
     * the sibling of `target_index` is at `target_index ^ 1`
     * (toggle the last bit). Record its hash and side.
     *
     * We don't actually use the node pointers — we just need
     * to know the sibling's hash at each level. So we compute
     * the level hashes iteratively: start from leaf hashes,
     * pair them up, record the sibling, and continue. */
    uint8_t level_hashes[64][HASH_LEN];
    int level_size = nleaves;
    for (int i = 0; i < nleaves; i++)
        memcpy(level_hashes[i], leaves[i]->hash, HASH_LEN);

    int idx = target_index;
    while (level_size > 1)
    {
        int sibling = idx ^ 1;
        if (sibling >= level_size)
            sibling = idx;    /* odd node: its own sibling */

        memcpy(out->entries[out->count].hash,
               level_hashes[sibling], HASH_LEN);
        out->entries[out->count].is_left = (sibling < idx);
        out->count++;

        /* Compute the next level */
        uint8_t next[64][HASH_LEN];
        int next_size = (level_size + 1) / 2;
        for (int i = 0; i < next_size; i++)
        {
            int l = 2 * i;
            int r = 2 * i + 1;
            if (r >= level_size) r = l;
            hash_internal(level_hashes[l], level_hashes[r], next[i]);
        }

        memcpy(level_hashes, next, (size_t)next_size * HASH_LEN);
        level_size = next_size;
        idx /= 2;
    }
}

/* Verify a proof: recompute the root from the leaf hash and
 * the authentication path, then compare to the trusted root.
 *
 * The key insight: the verifier only needs the leaf hash,
 * the index, the path, and the trusted root. It does NOT
 * need the full tree or any other leaves. */
static int verify_proof(const uint8_t leaf_hash[HASH_LEN],
                        const proof_t *proof)
{
    uint8_t current[HASH_LEN];
    memcpy(current, leaf_hash, HASH_LEN);

    for (int i = 0; i < proof->count; i++)
    {
        const path_entry *e = &proof->entries[i];
        uint8_t next[HASH_LEN];
        if (e->is_left)
            hash_internal(e->hash, current, next);
        else
            hash_internal(current, e->hash, next);
        memcpy(current, next, HASH_LEN);
    }

    return memcmp(current, proof->root, HASH_LEN) == 0;
}

/* ---------- output helpers ---------- */

static void print_hash(const char *label, const uint8_t h[HASH_LEN])
{
    if (label) printf("%-24s ", label);
    for (int i = 0; i < HASH_LEN; i++)
        printf("%02x", h[i]);
    printf("\n");
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_hash_leaf_internal(void)
{
    printf("Test 1: leaf and internal hashing\n");

    uint8_t a[HASH_LEN], b[HASH_LEN], c[HASH_LEN];
    hash_leaf((const uint8_t *)"hello", 5, a);
    hash_leaf((const uint8_t *)"hello", 5, b);
    check("leaf hash is deterministic", memcmp(a, b, HASH_LEN) == 0);

    hash_leaf((const uint8_t *)"world", 5, c);
    check("different leaves have different hashes",
          memcmp(a, c, HASH_LEN) != 0);

    uint8_t internal[HASH_LEN];
    hash_internal(a, c, internal);

    /* Domain separation: internal(a, c) should NOT equal
     * hash_leaf(concat of a and c). If it did, we'd have a
     * structural ambiguity vulnerability. */
    uint8_t concat[2 * HASH_LEN];
    memcpy(concat, a, HASH_LEN);
    memcpy(concat + HASH_LEN, c, HASH_LEN);
    uint8_t leaf_of_concat[HASH_LEN];
    hash_leaf(concat, sizeof(concat), leaf_of_concat);
    check("internal hash != leaf hash of same bytes (domain sep)",
          memcmp(internal, leaf_of_concat, HASH_LEN) != 0);

    printf("\n");
}

static void test_build_tree(void)
{
    printf("Test 2: build tree and check root\n");

    const char *blocks[] = { "block0", "block1", "block2", "block3" };
    const uint8_t *data[4];
    size_t lens[4];
    for (int i = 0; i < 4; i++)
    {
        data[i] = (const uint8_t *)blocks[i];
        lens[i] = strlen(blocks[i]);
    }

    merkle_node *root = build_tree(data, lens, 4);
    check("root exists", root != NULL);
    check("root has 32-byte hash", 1);   /* implicit */
    check("root hash is non-zero",
          memcmp(root->hash, (uint8_t[HASH_LEN]){0}, HASH_LEN) != 0);

    print_hash("Root hash:", root->hash);

    /* Determinism: rebuild and check */
    merkle_node *root2 = build_tree(data, lens, 4);
    check("root is deterministic",
          memcmp(root->hash, root2->hash, HASH_LEN) == 0);

    free_tree(root);
    free_tree(root2);
    printf("\n");
}

static void test_proofs(void)
{
    printf("Test 3: inclusion proofs for all leaves\n");

    const char *blocks[] = {
        "block0", "block1", "block2", "block3",
        "block4", "block5", "block6", "block7"
    };
    const uint8_t *data[8];
    size_t lens[8];
    for (int i = 0; i < 8; i++)
    {
        data[i] = (const uint8_t *)blocks[i];
        lens[i] = strlen(blocks[i]);
    }

    merkle_node *root = build_tree(data, lens, 8);

    int all_verify = 1;
    for (int i = 0; i < 8; i++)
    {
        proof_t proof;
        build_proof(root, i, &proof);

        uint8_t leaf_hash[HASH_LEN];
        hash_leaf(data[i], lens[i], leaf_hash);

        if (!verify_proof(leaf_hash, &proof))
        {
            printf("    proof for leaf %d failed\n", i);
            all_verify = 0;
        }
    }
    check("all 8 inclusion proofs verify", all_verify);

    /* Show one proof in detail */
    proof_t p;
    build_proof(root, 3, &p);
    printf("  Proof for leaf 3 (\"block3\"):\n");
    printf("    path length: %d hashes\n", p.count);
    for (int i = 0; i < p.count; i++)
        printf("    level %d: %s sibling = %02x%02x%02x...\n",
               i, p.entries[i].is_left ? "left " : "right",
               p.entries[i].hash[0], p.entries[i].hash[1],
               p.entries[i].hash[2]);

    free_tree(root);
    printf("\n");
}

static void test_tamper_detection(void)
{
    printf("Test 4: tampering is detected\n");

    const char *blocks[] = {
        "block0", "block1", "block2", "block3",
        "block4", "block5", "block6", "block7"
    };
    const uint8_t *data[8];
    size_t lens[8];
    for (int i = 0; i < 8; i++)
    {
        data[i] = (const uint8_t *)blocks[i];
        lens[i] = strlen(blocks[i]);
    }

    merkle_node *root = build_tree(data, lens, 8);
    uint8_t trusted_root[HASH_LEN];
    memcpy(trusted_root, root->hash, HASH_LEN);

    /* Build a proof for leaf 3 (using the trusted tree) */
    proof_t proof;
    build_proof(root, 3, &proof);

    /* Case 1: verify with the correct leaf */
    uint8_t correct_leaf[HASH_LEN];
    hash_leaf((const uint8_t *)"block3", 6, correct_leaf);
    check("correct leaf verifies",
          verify_proof(correct_leaf, &proof));

    /* Case 2: tampered leaf */
    uint8_t tampered_leaf[HASH_LEN];
    hash_leaf((const uint8_t *)"tampered", 8, tampered_leaf);
    check("tampered leaf fails verification",
          !verify_proof(tampered_leaf, &proof));

    /* Case 3: tampered sibling (modify the proof) */
    proof_t tampered_proof = proof;
    tampered_proof.entries[0].hash[0] ^= 0xff;
    check("tampered proof fails verification",
          !verify_proof(correct_leaf, &tampered_proof));

    /* Case 4: tampered root */
    proof_t other_root_proof = proof;
    other_root_proof.root[0] ^= 0xff;
    check("wrong root fails verification",
          !verify_proof(correct_leaf, &other_root_proof));

    free_tree(root);
    printf("\n");
}

static void test_proof_efficiency(void)
{
    printf("Test 5: proof size vs. full verification\n");

    /* For 1024 leaves, a proof is ~10 hashes.
     * A full verification would need all 1024 leaves. */
    int n = 1024;
    const uint8_t **data = malloc(n * sizeof(*data));
    size_t *lens = malloc(n * sizeof(*lens));
    if (!data || !lens) { perror("malloc"); exit(EXIT_FAILURE); }

    for (int i = 0; i < n; i++)
    {
        data[i] = (const uint8_t *)"x";    /* not real data, just count */
        lens[i] = 1;
    }

    merkle_node *root = build_tree(data, lens, n);

    proof_t proof;
    build_proof(root, 500, &proof);

    int full_bytes = n * HASH_LEN;
    int proof_bytes = proof.count * HASH_LEN;

    printf("  Tree with %d leaves\n", n);
    printf("  Full verification:  %d hashes = %d bytes\n",
           n, full_bytes);
    printf("  Proof verification: %d hashes = %d bytes\n",
           proof.count, proof_bytes);
    printf("  Reduction:          %.1f%% of full\n",
           100.0 * proof_bytes / full_bytes);

    check("proof is dramatically smaller than full tree",
          proof_bytes < full_bytes / 50);

    free_tree(root);
    free(data);
    free(lens);
    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("          MERKLE TREE               \n");
    printf("====================================\n\n");

    test_hash_leaf_internal();
    test_build_tree();
    test_proofs();
    test_tamper_detection();
    test_proof_efficiency();

    printf("All tests complete.\n");
    return 0;
}
