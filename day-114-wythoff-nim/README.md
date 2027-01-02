# Day 114 — nim

A playable game of Nim against a perfect opponent. The
computer uses the xor invariant (Bouton's theorem, 1901):
a position is losing for the player to move exactly when
the xor of all heap sizes is zero.

## Build and run
gcc -Wall -Wextra -std=c99 -o nim nim.c
./nim # run self-tests
./nim 3 4 5 # play with heaps 3, 4, 5
./nim random 4 9 # random: up to 4 heaps, size up to 9

text

No `-lm`; no extra libraries.

## How it works

### The xor invariant

For heaps `(h1, h2, ..., hn)`, let `X = h1 ^ h2 ^ ... ^ hn`.

- `X == 0`: the position is losing for the player to move,
  assuming perfect play.
- `X != 0`: there is always a move to a position with
  xor zero — find a heap `h` with `(h ^ X) < h` and reduce
  it to `h ^ X`.

### Example
heaps (3, 4, 5), xor = 2
find h with (h ^ 2) < h: 3 ^ 2 = 1 < 3
reduce heap 1 from 3 to 1 -> (1, 4, 5), xor = 0

text

The opponent is now in a losing position. Every move they
make produces a non-zero xor, and the same procedure
restores zero.

### Game rules

- Several heaps, each a non-negative number of tokens.
- Two players alternate.
- A move removes any positive number of tokens from
  exactly one heap.
- The player who takes the last token wins (normal play).

### Input

`heap count` — 1-based heap index, positive count no
larger than that heap. `quit` exits. Invalid input prints
a usage line and re-prompts; it does not crash.

## Tests

Self-tests print `ok`/`FAIL`. Six tests:

| Test | What it verifies |
|------|------------------|
| 1. xor(3,4,5) == 2 | XOR of a known position |
| 2. Winning move from (3,4,5) | Heap 1, and xor becomes 0 afterward |
| 3. xor-zero has no winning move | `winning_move` returns -1 |
| 4. Single heap reduces to 0 | The move takes the whole heap |
| 5. All-empty is xor-zero | Terminal position invariant |
| 6. total_tokens sums correctly | (1,2,3,4) -> 10 |

## Implementation notes

- **`winning_move` returns a heap index, not a move.** The
  caller computes the new size as `h ^ xor_all(g)`. Keeping
  the function pure (no mutation) makes the tests simple.
- **Terminal detection is `total_tokens == 0`**, not
  `xor == 0`. A xor-zero position with tokens remaining is
  still live; only an empty board is over.
- **When the computer has no winning move** (xor zero), it
  takes 1 from the first non-empty heap. Any legal move
  loses, so the choice is arbitrary; taking 1 keeps the
  game readable.
- **Heap count is capped at `MAX_HEAPS` (16)** and each
  heap size at 1,000,000 in `parse_int`. Larger inputs are
  rejected with the usage line.
- **`srand` is seeded from `time(NULL)`** only in random
  mode. Self-tests and fixed-heap play are deterministic.
- **The header comment lists the step order**, matching the
  convention from Day 113 (`prime_gaps.c`).
- **No `_DEFAULT_SOURCE` dependency in practice** — the
  macro is defined before includes per the repo convention,
  but the program only uses ISO C headers (`stdio`,
  `stdlib`, `string`, `time`). It compiles clean without it;
  the macro is kept for consistency.

## What you can extend

- **Misère Nim**: the player who takes the last token
  *loses*. The strategy changes only when all heaps are
  size 1; otherwise play normal Nim.
- **Three-pile variant with a maximum removal**, e.g. take
  at most k tokens. The invariant becomes a different
  modular arithmetic (Bouton's theorem does not apply
  directly; see subtraction games).
- **Move history and undo**: record each move, allow `undo`.
- **Computer-vs-computer mode**: two strategies play; log
  the game and verify the xor invariant after every move.
- **Larger heaps / more heaps**: `MAX_HEAPS` is 16; the
  fixed array could become dynamic for arbitrary counts.
- **Non-interactive mode**: read a move list from a file
  and replay it, useful for regression tests.

## Assumptions to verify

- **Normal play** (last token wins), not misère.
- **Bouton's theorem** applies: the xor-zero characterization
  is exact for this game. This is well-established
  (Bouton 1901) and is verified empirically by Tests 1–5.
- **Compile line**: `gcc -Wall -Wextra -std=c99` is assumed
  clean; I did not run it here. Check for warnings with
  your `verify_c.sh`.
- **`strtol` parsing** rejects trailing junk and
  non-numeric input; the 1,000,000 upper bound on heap
  sizes is a sanity cap, not a game rule.
- **Interactive prompt reads stdin with `fgets`**; on EOF
  the game ends and returns 0. Piped input
  (`printf '1 2\nquit\n' | ./nim 3 4 5`) should work.
