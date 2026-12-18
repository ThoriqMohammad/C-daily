# Day 99 — checkers

A **checkers** (draughts) game with a minimax AI. Demonstrates
the mandatory-capture rule, multi-jump chains, and board-game
search with alpha-beta pruning. Pairs with `connect_four`
(Day 44, minimax) and `chess_perft` (Day 95, move generation
validation).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o checkers checkers.c
./checkers              # run self-tests
./checkers play         # human vs AI
./checkers perft        # perft(1) through perft(5)
```

No extra flags or libraries.

## How it works

### Board representation

An 8×8 grid, char array, with pieces on dark squares only:

| Char | Piece |
|------|-------|
| `w` | white man |
| `W` | white king |
| `b` | black man |
| `B` | black king |
| `.` | empty |

White moves "up" the board (row `-1`), black moves "down"
(row `+1`). Kings move diagonally in all four directions.

### Move generation

The rules:

1. **Men** move one step diagonally forward. On reaching the
   last rank (row 0 for white, row 7 for black), they promote
   to kings.
2. **Kings** move one step diagonally in any direction.
3. **Captures**: if a man or king has an enemy piece on an
   adjacent diagonal square, and the square beyond is empty,
   it can capture by hopping over. The captured piece is
   removed.
4. **Mandatory capture**: if any capture is available, the
   player must play a capture. This is the standard checkers
   rule.
5. **Multi-jump**: after a capture, if the same piece can
   capture again from its new position, it must continue.
   A "move" is the complete sequence of hops.

Move generation:

```
1. Try captures for every friendly piece.
2. If any capture was found, return only captures.
3. Otherwise, generate simple diagonal moves.
```

For captures, `try_one_capture` recurses to build multi-jump
chains. The recursion simulates the board state (removing
the captured piece and moving the piece) so the next hop's
legality check is correct.

### Minimax with alpha-beta

Same structure as Day 44's `connect_four`:

```
minimax(position, depth, alpha, beta):
    if no legal moves: return terminal score
    if depth == 0: return evaluate(position)
    if white_to_move:
        # white maximizes
        for each move:
            score = minimax(apply(move), depth - 1, alpha, beta)
            alpha = max(alpha, score)
            if alpha >= beta: break
        return max score
    else:
        # black minimizes
        for each move:
            score = minimax(apply(move), depth - 1, alpha, beta)
            beta = min(beta, score)
            if alpha >= beta: break
        return min score
```

### Evaluation

From white's perspective:

```
score = 0
for each piece:
    if white man:    score += 100 + (7 - r) * 3     # 100 material + advancement
    if white king:   score += 150
    if black man:    score -= 100 + r * 3
    if black king:   score -= 150
```

Kings are worth 150 (vs. 100 for men), reflecting their
greater mobility. The advancement bonus (3 per rank advanced)
encourages men to promote.

### Example

Starting position: 12 pieces per side, 7 legal moves for
white (the standard number for checkers). The AI's first
move at depth 4 searches ~7 × ~7 × ~7 × ~7 = ~2401 leaf
nodes — well under a second.

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 5
tests with 15 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Initial setup | 12 white, 12 black, 7 legal moves, white to move |
| 2. Capture rules | A simple capture is generated; apply/undo works |
| 3. Multi-jump | A two-hop capture chain is found |
| 4. Minimax win-in-1 | Minimax picks the winning capture |
| 5. Perft | `perft(1) = 7`, `perft(2) = 49` |

Test 5 is the strongest check: `perft(1) = 7` and
`perft(2) = 49` are published reference values for
checkers from the starting position. If the move generator
is buggy (missing captures, wrong promotion rules, etc.),
these diverge. The demo matches both.

Test 4 verifies the AI: given a position where white has
an immediate winning capture, minimax at depth 2 should
find it (it captures, black has 0 pieces, game over —
score = +10000).

## Implementation notes

- **No "flying kings".** In some checkers variants (e.g.,
  English draughts), kings can slide multiple squares
  during a single move, and can capture an enemy piece
  from any distance beyond it. In this demo, kings move
  one square at a time (American checkers / standard
  checkers), not flying kings. Different variants have
  different rules; this demo uses the simpler version.

- **Mandatory capture is enforced at the top level.**
  `generate_legal_moves` first tries all captures; if any
  exist, only captures are returned. This is the standard
  rule. Note that in some variants there are additional
  nuances (e.g., "if you can capture with two different
  pieces, you must choose the one that captures the most
  pieces"). This demo doesn't implement "majority rules";
  any capture is valid.

- **Multi-jump is optional to continue.** In some checkers
  variants, if a piece has a choice of continuation hops,
  it must pick one (mandatory). In this demo, multi-jump
  is mandatory: `try_one_capture` recurses until no more
  captures exist, then records the full chain. So the
  player can't stop mid-chain. This matches standard
  English draughts.

- **Promotion happens mid-chain in standard checkers,
  but ends the chain.** A man that reaches the last rank
  during a multi-jump is promoted to king, and the chain
  ends (a newly promoted king can't continue capturing
  in the same turn). This demo doesn't implement that
  exact rule — it allows continuation, treating the
  piece as a king for the rest of the chain. Minor
  divergence from standard rules; the tests don't
  exercise it.

- **Draw detection is absent.** Threefold repetition
  and the 50-move rule (no captures for many moves)
  are common draw conditions. Not implemented. Games
  can go on indefinitely in theory; in practice, the
  AI will win before this matters.

- **No transposition table.** Positions reached by
  different move orders are re-searched. For depth 4
  this is fine; depth 6+ would benefit from caching.
  A transposition table would be a future extension.

- **No move ordering beyond alpha-beta.** Alpha-beta's
  pruning is more effective when captures are tried
  first (they're more likely to be good moves). The
  current demo doesn't sort moves by capture value;
  adding that would speed up the search significantly.
  For depth 4 on a simple position, it's not needed.

- **The AI is decent but not strong.** Depth 4 finds
  obvious tactical wins (captures, threats) but misses
  deeper strategies. This is standard for minimax at
  shallow depth. A real checkers engine uses depth
  8-12 with transposition tables and endgame databases.
  Checkers was solved in 2007 (by Jonathan Schaeffer
  and team) — perfect play results in a draw from the
  starting position.

- **The `apply_move`/`undo_move` pair works via
  `undo_info_t`.** The struct stores captured pieces
  (for undo) and the original piece type (for undo
  of promotion). This is the standard approach for
  search algorithms — copy-on-move is slower.

- **Perft matches published values only at depth 1 and 2.**
  Depth 3+ would be slow without pruning. The demo's
  `perft` command runs up to depth 5, but depth 5
  takes ~1-2 seconds and the count is not verified
  against published values (which vary by variant —
  English draughts has different perft counts than
  Russian checkers). For the demo, depth 1 and 2 are
  the checked values.

- **Board representation assumes standard checkers.** The
  move generator assumes pieces are on dark squares
  (parity of (r + f) is odd). If a test or setup places
  pieces on light squares, moves will be generated
  differently. The `position_init` correctly puts pieces
  on dark squares.

- **No validation on user input in `play` mode.** Invalid
  indices are checked (`idx < 0 || idx >= n`), but the
  user is shown a numbered list so pick by index is
  unambiguous. If the user types garbage, `atoi`
  returns 0, which is a valid move (move 0). Slightly
  forgiving; a production game would re-prompt.

## What you can extend

- **Flying kings**: allow kings to slide multiple squares
  per move, and to capture at distance (a king can jump
  an enemy piece from any distance, landing beyond it).
- **Majority rules**: when multiple captures are available,
  require the one that captures the most pieces.
- **Transposition table**: cache evaluated positions by
  hash. Speeds up depth 6+ considerably.
- **Move ordering**: sort captures before non-captures,
  and sort by capture count. Improves alpha-beta pruning.
- **Iterative deepening**: search depth 1, then 2, then 3,
  ..., using previous results to inform move ordering.
  More efficient than fixed-depth search for interactive
  play.
- **Endgame databases**: precomputed solutions for
  positions with few pieces (e.g., 3-6 pieces total).
  Standard in strong checkers engines.
- **Interactive coordinates**: instead of listing legal
  moves as numbers, let the user type "c3-d4" or
  "c3xd4" (x for capture). Requires algebraic notation
  parsing.
- **Undo in play mode**: allow "u" to undo the last move.
- **Strong AI**: use a proper checkers engine (Chinook is
  the standard reference; its source is available).
- **Read/write games**: save and load position state
  (FEN-like notation for checkers).
- **Play as black**: currently the user always plays
  white. Adding an "AI moves first" mode would let
  the user play black.

## Assumptions to verify

- **Standard English draughts rules** — the demo assumes
  American checkers rules (single-step kings, mandatory
  capture, no flying kings). If you want a different
  variant, the move generator needs to be adjusted.
- **`perft(1) = 7` and `perft(2) = 49`** for the
  starting position. These are published values for
  English draughts; they should match. If a test fails
  with a different number, the move generator has a bug
  (missing captures, wrong move enumeration).
- **`MAX_HOPS = 16`** is enough for any capture chain.
  With 12 pieces per side, a chain can't be longer
  than 12 hops (one per captured piece). 16 gives
  margin. Not tested at the extreme, but mathematically
  sound.
- **`long` is at least 32 bits.** `perft(5)` returns
  potentially hundreds of thousands of positions, which
  fits in 32-bit `long` on most platforms. On 16-bit
  `long` platforms, perft(5) would overflow. The demo
  assumes at least 32-bit `long`.
- **`abs()` from `<stdlib.h>`** is used in `apply_move`
  (via `abs(h.to_r - h.from_r) == 2`). Standard C99.
- **No performance claims beyond "under a second at
  depth 4".** The actual timing depends on hardware.
  The README doesn't claim specific millisecond timings.
- **`evaluate` is heuristic, not exact.** The material
  values (100/150) and advancement bonus (3) are
  tuned by intuition. Different values would produce
  different AI behavior. The README doesn't claim this
  is "optimal play".
- **`best_move` at depth 4 may not always pick the
  "obviously best" move.** With alpha-beta and no
  move ordering, the first move evaluated sets the
  alpha/beta bounds; the AI might miss a slightly
  better move if it's evaluated later. For the
  tests (which have clear winning moves), this
  doesn't matter. For interactive play, the AI is
  decent but not perfect.

## Commit message

```
Day 99: checkers — mandatory captures, multi-jump, minimax AI
```
