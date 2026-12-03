# Day 84 — merkle_tree_demo

A **Merkle tree** in C: a binary tree of hashes where each leaf hashes a data
block and each internal node hashes its two children. The single root hash
commits to the entire dataset, and an inclusion proof lets you verify one leaf
against a trusted root in O(log n) hashes.

Variants of this idea sit under Git, Bitcoin, IPFS, ZFS and Certificate
Transparency (see [Where Merkle trees show up](#where-merkle-trees-show-up)).

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o merkle_tree_demo merkle_tree.c
./merkle_tree_demo
```

No external dependencies; SHA-256 is reused from Day 57. Runs five demos:

1. Leaf and internal hashing with domain separation
2. Build a tree and check the root is deterministic
3. Inclusion proofs for all 8 leaves
4. Tamper detection (leaf, sibling, root)
5. Proof size vs. full tree size

## How it works

```text
leaf     = H(0x00 || data)
internal = H(0x01 || left_hash || right_hash)
```

Example with 4 leaves:

```text
                 ROOT = H(0x01 || AB || CD)
                /                          \
     AB = H(0x01 || A || B)        CD = H(0x01 || C || D)
        /            \                /            \
  A = H(0x00||a)  B = H(0x00||b)  C = H(0x00||c)  D = H(0x00||d)
       |               |              |               |
     data_a          data_b         data_c          data_d
```

Change any leaf and the root changes.

**Verifying `data_c`** needs only the data and two sibling hashes (`D`, then
`AB`):

```text
C          = H(0x00 || data_c)
CD         = H(0x01 || C  || D)
ROOT_check = H(0x01 || AB || CD)
assert ROOT_check == trusted_root
```

If the recomputed root matches the trusted one, the leaf is in the tree, and
the verifier never downloaded the rest of it.

## Domain separation

The `0x00` / `0x01` prefixes keep leaf hashes and internal hashes in different
"domains". Without them:

- leaf hash = `H(data)` (any length)
- internal hash = `H(left || right)` (exactly 64 bytes)

An attacker can present the 64-byte concatenation of two internal hashes as a
*leaf*. It hashes to the same value as the real internal node, so a shorter,
forged tree or proof verifies against the same root. This is a second-preimage
attack on the tree structure; SHA-256 itself is never broken.

With the prefixes, a leaf can never be mistaken for an internal node. This
implementation uses the same prefixes as RFC 6962 (Certificate Transparency).
Not every deployed tree does: Bitcoin's merkle tree has no domain separation.

## Inclusion proofs

An inclusion proof is the list of sibling hashes along the path from a leaf to
the root. For `n` leaves:

| Quantity         | Cost                                              |
|------------------|---------------------------------------------------|
| Proof size       | `ceil(log2 n)` hashes                             |
| Verification     | `ceil(log2 n) + 1` hashes (leaf, then one per level) |
| Full tree        | `n` leaves + `n - 1` internal nodes               |

For `n = 1024`, a proof is 10 hashes (320 bytes), about 100x smaller than the
1,024 leaf hashes (32 KB) and under 1% of the 2,047-node tree. A light client
can check one leaf against a root without the rest of the tree.

**Which side is each sibling on?** The verifier must know whether to hash
`sibling || current` or `current || sibling`. The side comes from the leaf
index: at level `i`, the sibling is on the **left iff bit `i` of the index is
1** (`(leaf_index >> i) & 1`). The proof stores an `is_left` flag per entry;
alternatively it could carry only the index and let verification derive the
sides.

`proof_t` is a fixed array of 32 entries, enough for 2³² leaves.

## Implementation notes

- **Odd number of nodes at a level.** Two conventions exist: *duplicate* the
  last node (Bitcoin) or *promote* it unchanged. This implementation
  duplicates (`if (r >= level_size) r = l;` in both `build_tree` and
  `build_proof`). The choice changes the root, so check it before
  interoperating with another implementation.
  - **Known weakness of duplication:** leaves `[a, b, c]` and `[a, b, c, c]`
    produce the same root. Domain separation does not fix this. Bitcoin hit it
    as CVE-2012-2459.
  - **RFC 6962 does neither:** it splits at the largest power of two below
    `n`, so roots match this implementation only when `n` is a power of two.
- **`build_proof` re-pairs the levels.** Nodes store `left` / `right` pointers
  but no leaf indices, so `build_proof` collects the leaves in order and pairs
  them level by level. That is O(n) per proof; parent pointers or an index map
  would make it O(log n).
- **`collect_leaves` is a nested function, a GCC-only extension.** Clang
  rejects it and `-pedantic` warns. For portability, make it a static helper
  taking an output array and a counter pointer.
- **`hash_leaf` mallocs a prefix + data buffer.** Fine for tiny leaves. For
  large ones, use a streaming SHA-256 (`sha256_update` with the prefix, then
  the data) to avoid the copy.
- **`build_tree` returns `NULL` for `n == 0`.** Callers must handle it. The
  demos always use `n >= 4`, so it isn't exercised.

## Tests

| Test                | Verifies                                              |
|---------------------|-------------------------------------------------------|
| 1. Hash functions   | Determinism, domain separation                        |
| 2. Tree build       | Root exists, is non-zero, is deterministic            |
| 3. Proofs           | All 8 leaves' proofs verify                           |
| 4. Tamper detection | Tampered leaf, sibling and root all fail              |
| 5. Efficiency       | Proof is under 2% of the full tree for n = 1024       |

- **Test 1** includes the check `internal != leaf_of_concat`, which is what
  fails if domain separation is removed.
- **Test 4** is the payoff: if a tampered leaf ever verifies, the tree is
  broken.

## Where Merkle trees show up

| System                  | How it uses hash trees                                         |
|-------------------------|----------------------------------------------------------------|
| Git                     | Tree objects hash their entries, so one hash per commit covers the repo. A Merkle-style DAG, not a binary tree, with no inclusion proofs. |
| Bitcoin                 | Block header holds the merkle root of the transactions; SPV clients verify a transaction with an O(log n) proof. Uses double SHA-256 and duplicates odd nodes. |
| Certificate Transparency| Append-only logs (RFC 6962). Monitors and auditors check inclusion and consistency proofs. |
| Sigstore (Rekor)        | A transparency log for software signatures, also a Merkle log. |
| IPFS                    | Files and directories form a Merkle DAG; the root hash is the content address. |
| ZFS                     | Each block pointer stores its child's checksum, so a read catches corruption anywhere on the path. |
| dm-verity               | Linux block-level integrity for read-only volumes via a hash tree, checked against a trusted root hash. |
| Ethereum                | Merkle-Patricia (hexary) tries. Account records hold a storage root and code hash. |

## Why it matters for security

- **Integrity without the full dataset.** A trusted root hash plus a short
  proof answers "has this been tampered with?".
- **Transparency logs** (Certificate Transparency, Sigstore) make mis-issued
  certificates and tampered artifacts publicly detectable.
- **Correct primitive, broken protocol.** SHA-256 was fine in the attack
  above; the structural ambiguity was the flaw. The duplicate-node issue in
  Bitcoin is another real example.

## What you can extend

- **RFC 6962 tree hash:** split at the largest power of two, to match real CT
  logs
- **Consistency proofs:** prove one root's history is a prefix of another's
- **Multi-proofs:** prove several leaves with one combined proof
- **Incremental (append-only) tree**, for log-style use
- **Sparse Merkle tree** for fixed-size key spaces
- **Merkle-Patricia trie** (pairs with Day 71 `bit_trie`)
- **Bitcoin SPV verifier:** verify a transaction against a block header (needs
  double SHA-256 and Bitcoin's byte-order conventions)
- **Mini Git:** build trees and commits (see Day 21 for tree basics)

## Related days and skills

- Day 57 `sha256` (hash), Day 60 `hmac` (keyed hash), Day 75
  `length_extension` (attack on Merkle-Damgård), Day 21 `binary_tree`, Day 71
  `bit_trie`
- Skills practiced: SHA-256 reuse, level-by-level tree construction, domain
  separation, authentication paths, root recomputation, tamper detection,
  O(log n) vs O(n) comparison
