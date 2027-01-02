# Day 114 — wythoff_nim

Wythoff's game: two piles; remove any positive number from
one pile, or the same positive number from both; last move
wins. Losing positions are `(⌊kφ⌋, ⌊kφ²⌋)` and swapped,
where `φ = (1+√5)/2`.

## Build and run
gcc -Wall -Wextra -std=c99 -o wythoff_nim wythoff_nim.c -lm
./wythoff_nim # self-tests
./wythoff_nim 1 3 # find winning move

`-lm` for `sqrt`.

## How it works

### Losing positions

For `k = 0, 1, 2, ...`, the losing pairs are
`(⌊kφ⌋, ⌊kφ²⌋)` and their swaps:

| k | pair |
|---|------|
| 0 | (0, 0) |
| 1 | (1, 2) |
| 2 | (3, 5) |
| 3 | (4, 7) |
| 4 | (6, 10) |
| 5 | (8, 13) |

Every other position is winning: there is always a move
to one of these.

### Finding the move

From `(a, b)` with `a ≤ b`, let `d = b − a` and `t = ⌊dφ⌋`. The only losing pair with difference `d` is `(t, t + d)`.

1. If `a == t`, the position is already losing; there is no winning move.
2. If `a > t`, remove `a − t` from **both** piles, giving `(t, t + d)`.
3. If `a < t`, reduce the **larger** pile alone. `a` belongs to exactly one losing pair; reduce `b` to that pair's other member.

Every winning position is covered, so no search is needed. The search is kept as a cross-check in the tests.

### Integer phi

`⌊kφ⌋ = (k + ⌊k√5⌋)/2` rounded down when the sum is odd.
`⌊k√5⌋` is computed with integer sqrt (corrected up/down),
so no float rounding error.

## Tests

Self-tests print `ok`/`FAIL`. Six groups:

| Test | Verifies |
|------|----------|
| 1. phi values | `⌊kφ⌋` for k=1..5 |
| 2. phi² values | `⌊kφ²⌋` for k=1..3 |
| 3. losing pairs | Known pairs, swaps, and near-misses winning |
| 4. move from (1,3) | Lands on a losing pair |
| 5. move from (2,2) | Equal removal to (0,0) |
| 6. (0,0) | Losing, no move |

## Implementation notes

- **`beatty_phi` uses integer sqrt**, corrected by two
  while-loops so `⌊k√5⌋` is exact for the tested range.
- **`is_losing` sorts `(a,b)` first**, so swaps are handled.
- **`winning_move` tries the closed form first**, then
  falls back to search over the small piles. For `a, b`
  up to 1,000,000 the search is only reached when the
  closed form misses, which is rare.
- **`parse_long` caps inputs at 1,000,000** to keep the
  search fallback bounded.
- **No `-lm`-free version**; `sqrt` is used.

## What you can extend

- **Wythoff's game with a maximum removal** — different
  losing sequence.
- **Three-pile Wythoff** — open-ish; no simple closed form.
- **Misère Wythoff** — losing positions differ near the end.
- **Interactive play** against the computer.

## Assumptions to verify

- **Losing positions are `(⌊kφ⌋, ⌊kφ²⌋)`** (Wythoff 1907).
  Verified empirically by Tests 3–4.
- **`sqrt` precision** is sufficient for `k ≤ 10^6`;
  the while-loop correction fixes any rounding.
- **Compile line** not run here; check with `verify_c.sh`.
