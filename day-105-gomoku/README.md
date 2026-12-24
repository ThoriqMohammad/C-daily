# Day 105 — gomoku

**Gomoku** (five in a row) with a minimax AI. A 15×15 board,
players alternate placing stones, first to get five in a row
wins. Completes the "connect-N" family alongside tic-tac-toe
(Day 06) and connect-four (Day 44).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o gomoku gomoku.c
./gomoku              # run self-tests
./gomoku play         # play interactively
```

No extra flags or libraries.

## How it works

### Board and pieces

A 15×15 grid. `'X'` and `'O'` for the two players, `'.'` for
empty. X moves first.

### Win detection

A player wins if they have 5 consecutive stones in any of 4
directions: horizontal, vertical, diagonal-down-right,
diagonal-down-left.

`count_line(g, r, c, dr, dc, player)` counts consecutive
same-player stones starting from `(r, c)` in direction
`(dr, dc)`, including both forward and backward from `(r, c)`.
If the count reaches 5, that's a win.

### Move generation

Every empty cell is a legal move. But 225 empty cells is a
huge branching factor for minimax — full-depth search would
explode exponentially.

**Move ordering** reduces this:
- If the board is empty, play center (a good opening).
- Otherwise, only consider cells with a **neighbor stone**
  within radius 2 (chess-king + one extra). This is the
  standard "only play near existing stones" heuristic in
  Gomoku engines. It reduces the branching factor from
  ~225 to ~20-40 cells.
- Within that, the order is by row-major scan — the actual
  ordering (by move value) would be better for alpha-beta
  but requires evaluating moves before searching them.

### Minimax with alpha-beta

Same structure as Day 44's connect_four (and Day 99's checkers):

```
minimax(g, depth, alpha, beta):
    if has_won(g, 'X'): return WIN_SCORE
    if has_won(g, 'O'): return -WIN_SCORE
    if depth == 0: return evaluate(g)
    for each legal move:
        apply move
        score = minimax(g, depth - 1, alpha, beta)
        undo move
        update alpha/beta
        if beta <= alpha: break
    return best score
```

`best_move` tries each legal move, calls `minimax` on the
resulting position, and picks the best. Default depth for
interactive play is 3 (a 3-ply lookahead).

### Evaluation

For each player, sum "threat" scores from all their stones:

| Run length | Open ends | Score |
|-----------|-----------|-------|
| 5+ | any | 1,000,000 (win) |
| 4 | 2 | 50,000 |
| 4 | 1 | 10,000 |
| 3 | 2 | 1,000 |
| 3 | 1 | 100 |
| 2 | 2 | 50 |
| 2 | 1 | 5 |
| 1 | any | 1 |

X's total minus O's total is the evaluation score. Positive
means X is better, negative means O.

The "open ends" count is the key: a 4 in a row with both ends
open is "unblockable" (the opponent can only block one end,
so you win next move). A 4 with one end open is blockable
(opponent blocks, you don't win). So open-ended 4s are worth
much more than closed 4s.

To avoid counting each stone's run multiple times (once per
stone in the run), the evaluation only scores from the
"start" of each run: if the cell before (in direction `(dr,
dc)`) is the same player's stone, skip. This gives a clean
total with no double-counting.

### Example

Middle-game position, X to move:

```
X has: [7][3..6] = XXXX (4 in a row, one open end at [7][7])
O has: [0][0..1] = OO (scattered)
```

- X's run: length 4, one open end → 10,000 points.
- O's runs: length 2, open ends → 5 each, total 10.
- Eval: 10,000 - 10 = 9,990.

`best_move` at depth 1 evaluates each legal move. Placing at
`(7, 7)` completes the 4 to a 5, triggering `has_won` → score
+1,000,000. Placing elsewhere (e.g., `(0, 0)`) gives
eval ≈ 9,990 (X still has 4 open, but one less cell).

So `best_move` picks `(7, 7)`. ✓

## Tests

The self-tests print `ok`/`FAIL`. There are 5 tests with
~20 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Empty board | No winner, eval = 0, X to move |
| 2. Five in a row | Horizontal, vertical, 2 diagonals detected; 4 in a row not a win; 6+ is a win |
| 3. Win in 1 | With 4-in-a-row, minimax finds the winning move |
| 4. Block opponent | With opponent's 4-in-a-row, minimax blocks |
| 5. Evaluation | Single X positive, single O negative, mixed non-zero |

Test 2 is the structural check: all four directions must be
checked correctly. A bug in one direction (e.g., forgetting
the anti-diagonal) would fail exactly one of these assertions.

Test 4 is the interesting tactical test: minimax at depth 2
must block the opponent's win-in-1. If it doesn't, the AI is
too shallow (or the evaluation isn't weighting the threat
enough). With the current evaluation (4-in-a-row = 10,000
or 50,000), blocking is clearly the highest-scoring move.

## Implementation notes

- **Depth 3 for interactive play.** A 3-ply lookahead finds
  wins and blocks, but doesn't plan multi-move tactics.
  Depth 4 is more tactical but slower (many more nodes to
  search). For a demo, depth 3 is a reasonable tradeoff.

- **Move ordering is critical for alpha-beta.** Without
  "near existing stones" filtering, each minimax node has
  ~225 children. With filtering, ~20-40. The pruning
  effectiveness of alpha-beta is hugely improved by both
  fewer children and (ideally) good ordering.

- **Move ordering is row-major, not heuristic.** The current
  ordering doesn't sort by "likely good move" — it just
  filters to near-stone cells. A more sophisticated ordering
  would try moves that create threats (near the center,
  near existing threats) first, giving alpha-beta better
  pruning. Not implemented.

- **The evaluation double-counts at intersections.** A run
  of 3 in horizontal direction and a run of 3 in vertical
  direction (crossing at one cell) would count both. That's
  correct (each is a separate threat), but adjacent
  directions (e.g., 3 horizontal plus 3 diagonal crossing)
  get summed, which is also correct (each is a viable
  win path).

- **Evaluation "open ends" uses the cells adjacent to the
  run, not the cells adjacent to the stone.** For a run of
  length L starting at `(r, c)` and going in direction
  `(dr, dc)`:
  - End 1: cell before `(r, c)`, i.e., `(r - dr, c - dc)`
  - End 2: cell after the last stone, i.e., `(r + L*dr, c + L*dc)`
  
  These are the "next" cells the player could play to extend
  the run. If empty, the end is "open" (the run can be
  extended in that direction).

- **No transposition table.** Different move orders that
  reach the same board are re-searched. For depth 3, this
  is fine. Depth 5+ would benefit from caching (state as a
  hash, memoize evaluation).

- **The empty-board case returns center immediately.** This
  bypasses the "search" and picks `(7, 7)` (the center of
  a 15×15 board). Gomoku engines overwhelmingly play center
  as the first move.

- **No "double threat" evaluation.** A "double threat" is
  when a player has TWO separate 4-in-a-row threats (e.g., two
  open 4s in different directions from the same stone).
  The opponent can only block one, so the player wins. The
  evaluation doesn't detect double threats explicitly, but
  the score sum (10,000 + 10,000 = 20,000) is high enough
  that the AI prefers creating them. A more sophisticated
  evaluation would give a huge bonus for double threats.

- **No opening book.** Real Gomoku engines have opening
  books (precomputed winning lines for the first few moves).
  The demo plays center-then-adjacent, which is reasonable
  but not optimal.

- **Symmetry is not exploited.** The board is 4-fold
  symmetric (rotations + reflections). Two positions that
  are mirror images have the same value. A symmetry-aware
  search would cache results across equivalent positions,
  saving ~4x on search. Not implemented.

- **The `count_line` function counts from both directions
  around `(r, c)`.** It starts at count = 1 (the stone at
  `(r, c)`), then adds forward extensions and backward
  extensions. For a stone in the middle of a 5-in-a-row,
  this gives 5 (correct). For a stone at one end, forward
  gives 4, backward gives 0, total 5 (correct). The
  counting handles all positions in a run.

- **Win detection scans every cell.** `has_won` iterates
  every cell and, for each occupied cell, checks 4
  directions. Worst case O(n² × 4) = 900 checks. Fast
  enough for depth-3 search (~10^5 nodes × 900 = 10^8
  operations, under a second).

## What you can extend

- **Depth 5 search**: for stronger AI. Would need
  transposition table (memory) and better move ordering
  (threat detection) to stay under a second per move.
- **Transposition table**: hash the board state, cache
  `minimax` results. Large speedup for deep searches.
- **Opening book**: precomputed first-move responses.
  The classic Gomoku opening is center, then adjacent
  in a specific pattern.
- **Threat-space search**: specialized search that only
  considers "forcing moves" (moves that create or block
  threats). Much faster than full minimax for Gomoku.
- **Pattern database**: precompute scores for common
  patterns (e.g., "X has 3 in a row with 2 open ends"
  = winning threat). Faster evaluation.
- **Alpha-beta move ordering by threat value**: sort moves
  by their immediate evaluation gain. Better pruning.
- **Renju rules** (forbidden moves): Gomoku's professional
  variant has extra rules (no overlines, no double-fours
  for black) to balance the first-player advantage. Not
  implemented.
- **Multi-board**: 19×19 or 21×21 boards. The algorithm
  is the same; just change `BOARD_SIZE`.
- **Undo/redo**: allow the user to undo moves in play
  mode. Requires keeping a move history.
- **Save/load**: persist the board state to a file for
  resuming games. Simple: write 15 lines of 15 chars.
- **AI vs AI mode**: watch two AIs play. Useful for
  testing the AI's behavior.

## Assumptions to verify

- **Board size 15.** Standard Gomoku is 15×15. The demo
  uses `BOARD_SIZE = 15`. Larger boards would work (just
  change the constant), but the search space grows.
- **Win length 5.** Standard Gomoku is "5 in a row". Some
  variants use 4 (connect-4) or 6+. The demo uses 5.
  Change `WIN_LEN` to vary.
- **No rule variations.** The demo uses standard (free-style)
  Gomoku: 5 or more in a row wins (an "overline" of 6+
  counts as a win). Professional Renju has more complex
  rules (no overlines for black, etc.). Not implemented.
- **Move ordering reduces branching factor.** This is a
  heuristic, not a correctness requirement. If the AI
  misses a winning move that's "far from existing stones",
  it's because the move generator didn't consider it.
  For standard Gomoku, this is a safe heuristic (threats
  always involve proximity to existing stones).
- **The AI's tactical level is limited by depth.** Depth 3
  finds wins and blocks in 1 move, but doesn't see
  multi-move combinations (e.g., "I'll create a double
  threat in 2 moves"). Depth 5+ would be stronger but
  slower. The demo is depth 3 for interactive play
  (responsive); depth 2 for the tests (fast).
- **The evaluation's weights are heuristic.** `1,000,000`
  for 5-in-a-row, `50,000` for open 4, etc. Different
  weights would produce different AI behavior. The demo's
  weights are "reasonable" but not tuned for optimal play.
- **Python 3.9+ is not relevant here** — this is C.
- **No performance claims.** Depth 3 with move ordering
  might take 0.1-2 seconds per move, depending on the
  position (early game has more moves to consider).
  The README doesn't claim specific times.

## Commit message

```
Day 105: gomoku — 15x15 five-in-a-row with minimax AI
```
