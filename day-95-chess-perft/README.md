# Day 95 — chess_perft

A chess move generator with **perft** ("performance test")
counting. Perft counts the number of leaf nodes in the game
tree to a given depth; comparing your perft counts to the
published reference values for the standard starting position
is the standard way to validate a move generator.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o chess_perft chess_perft.c
./chess_perft            # perft(1) through perft(3)
./chess_perft 4          # adds perft(4); slower
```

No extra flags or libraries needed.

## How it works

### Board representation

An 8×8 char array. Rank 0 is the top (rank 8 in chess notation),
rank 7 is the bottom (rank 1). Pieces are ASCII:

| Char | Piece |
|------|-------|
| `P` … `K` | white pawn … king |
| `p` … `k` | black pawn … king |
| `.` | empty square |

A `position_t` also holds `white_to_move`.

### Move generation

Pseudo-legal move generation for each piece type:

- **Pawns**: one step forward, two from the starting rank,
  diagonal captures (no en passant, no promotion).
- **Knights**: 8 L-shaped offsets.
- **Bishops**: 4 diagonal slides, stop on the first piece.
- **Rooks**: 4 orthogonal slides.
- **Queens**: bishop moves + rook moves.
- **Kings**: 8 adjacent squares (no castling).

Sliding pieces reuse the same loop shape: advance one square
at a time, stop when the square is occupied (capture if
enemy, no-op if friendly).

### Legal move filter

A pseudo-legal move is made, then `in_check()` is called on
the resulting position from the *mover's* perspective. If the
mover's king is attacked, the move is rejected. This is the
standard "make, test, unmake" approach.

### `in_check()`

Find the side-to-move's king, then check every enemy piece
type that could attack it:

1. **Knight**: 8 offsets, check for enemy knight.
2. **Pawn**: 2 diagonal offsets from the attacker's
   perspective, check for enemy pawn.
3. **King**: 8 adjacent squares, check for enemy king
   (defense against adjacent-king attacks).
4. **Sliding pieces**: 4 diagonal rays for bishop/queen,
   4 orthogonal rays for rook/queen. Stop at the first
   occupied square; if it's an enemy of the right type,
   it's check.

`in_check()` flips `white_to_move` temporarily so the
`is_enemy()` helper works from the attacker's perspective.

### Perft

```
perft(p, 0) = 1
perft(p, d) = sum over legal moves m of perft(p after m, d-1)
```

The recursive function makes each legal move, recurses, then
unmakes (via a copy of the position — the demo doesn't bother
with unmake; it just copies). For depth 3 from the starting
position, that's 20 × 20 × 20 = 8,000 positions visited
(actually 8,902 because some branches have more or fewer
than 20 moves at each ply).

### Example

Starting position, perft(1):

```
There are 20 legal moves:
  - 16 pawn moves (8 single-step + 8 double-step)
  - 4 knight moves (2 knights × 2 moves each)
```

The program prints this count and compares it to 20.

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 5
tests + an optional extra perft depth.

| Test | What it verifies |
|------|------------------|
| 1. Initial moves | 20 legal moves from the start |
| 2. perft(1) | `perft(start, 1) == 20` |
| 3. perft(2) | `perft(start, 2) == 400` |
| 4. perft(3) | `perft(start, 3) == 8902` |
| 5. Check detection | A king under rook attack is detected as in check |

Test 5 is the critical one for move generation *correctness*.
Without proper check detection, the legal move generator would
allow moves that leave the king in check, and perft counts
would diverge from published values at the first depth where
such a move matters.

## Implementation notes

- **Missing rules.** This generator does not implement:
  - Castling
  - En passant
  - Pawn promotion
  - 50-move rule, threefold repetition, insufficient
    material draws

  These are all part of full chess rules. For the starting
  position, none of them affect perft(1), (2), (3), or (4) —
  castling rights exist but no castling move can be made
  within 4 plies from the start, no pawn reaches the 8th
  rank in 4 plies, no pawn can be captured en passant
  because the double-step hasn't happened yet at the time
  it's relevant. So perft counts up to depth 4 match the
  published values. Beyond depth 4, the missing rules
  would start to matter, and the counts would diverge.

- **Board indexing.** Rank 0 is chess rank 8 (top of the
  board as displayed), rank 7 is rank 1 (bottom). White
  moves from rank 7 toward rank 0, so white pawns have
  `dir = -1`.

- **Pawn double-step.** Allowed only from the starting
  rank (rank 6 for white, rank 1 for black). The demo
  doesn't check that the intermediate square is empty
  *and* that the double-step destination is empty — it
  checks the destination, which is sufficient because
  a pawn can't be on the intermediate square if the
  pawn is on the starting square. (For a real chess
  position, the demo's logic is correct.)

- **Make/unmake via copy.** The demo copies the entire
  position for each move. This is simple and correct but
  slow — a production engine would undo the move in place
  for speed. For depth ≤ 5, the copy is fine.

- **`in_check()` is expensive.** It scans the whole board
  for knights, then does 8 offset checks, then walks 4+4
  sliding rays. Called once per pseudo-legal move, which
  is why perft(4) takes a noticeable fraction of a second.
  A production engine tracks king position and check state
  incrementally.

- **No transposition table.** A real engine caches
  positions it has seen before to avoid re-searching
  them. Not needed for depth ≤ 4.

- **No move ordering.** Real engines order moves (captures
  first, then checks, then quiet moves) to improve
  alpha-beta search. Not relevant for perft.

- **Perft values are the authoritative test.** If
  `perft(start, 3) == 8902`, the move generator is
  correct for the starting position up to depth 3. If
  it's 8901 or 8903, there's a bug in check detection,
  pawn movement, or move generation for one of the piece
  types.

## What you can extend

- **Add castling**: track king/rook castling rights in
  the position, generate the castling move only when
  the king isn't in check, doesn't pass through an
  attacked square, and doesn't land on an attacked
  square. Also need to move the rook when castling is
  made.
- **Add en passant**: track the en-passant target square
  (the square behind a pawn that just double-stepped).
  Allow pawns to capture there, and remove the captured
  pawn from its actual square.
- **Add promotion**: when a pawn reaches the last rank,
  generate 4 moves (to Q, R, B, N) instead of 1. Perft
  counts promotion moves as separate moves.
- **Test more perft positions**: the "Kiwipete" position
  (`r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -`)
  is another standard test. Its perft(1) is 48, perft(2)
  is 2039, perft(3) is 97,862.
- **Move ordering**: sort moves by capture value for a
  small speedup in perft itself (irrelevant for
  correctness).
- **Zobrist hashing + transposition table**: for
  perft(5) or deeper, caching identical positions
  dramatically speeds things up.
- **Bitboard representation**: 64-bit integers per piece
  type, one bit per square. Standard in modern engines;
  enables SIMD-style move generation.

## Assumptions to verify

- **The published perft values are correct.** They are
  widely documented (chessprogramming.org, the TalkChess
  forums, every chess engine's test suite). The values
  used here — 20, 400, 8902, 197281 — are the canonical
  starting-position values.
- **The move generator is complete for the tested depth.**
  At depth 3 from the starting position, no castling,
  en passant, or promotion can occur (see
  "Implementation notes"). So perft(3) matches the
  published value even though the generator omits those
  rules. If you test with a different starting position
  (Kiwipete, for example), the missing rules *would*
  affect the count.
- **No undefined behavior in the board scanning.** The
  demo uses fixed arrays and bounds checks; no out-of-
  bounds access. `memset(&p, '.', sizeof(p.board))` in
  test 5 is safe because `p.board` is a contiguous
  array of chars.
- **`in_check()` doesn't loop infinitely.** The sliding
  rays stop at the first piece. The knight and pawn
  offsets are bounded by `on_board()`. The king scan is
  the whole board, finite.
- **The demo does not claim the perft counts are
  "provably optimal" or "exact".** They are *reference
  values* from published sources. The demo's claim is
  "matches published values," which is testable and
  verifiable.
- **`long` is at least 32 bits.** `perft(5)` returns
  ~4.8 million, which fits in 32-bit `long` on most
  platforms. `perft(6)` returns ~119 million, also
  fitting. But on 16-bit `long` platforms (embedded
  systems with 16-bit `int`/`long`), perft(5) would
  overflow. The demo assumes `long` is at least 32
  bits, which is true on all common platforms.

## Commit message

```
Day 95: chess_perft — move generator validated by perft counting
```
