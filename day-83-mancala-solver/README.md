# Day 83 — mancala_solver

A **Kalah** (mancala) solver in C using **minimax with memoization**. Unlike
Nim (closed-form) or Mastermind (minimax over partitions), this is plain
game-tree search: try every move, assume the opponent replies optimally, and
cache positions you've already scored.

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -O2 -o mancala_solver mancala_solver.c
./mancala_solver play     # interactive game against the solver
```

## The rules

Each player has six pits and one store. Every pit starts with 4 stones
(48 total).

```text
        [12] [11] [10] [ 9] [ 8] [ 7]   ← opponent
   [13]                                [ 6]
        [ 0] [ 1] [ 2] [ 3] [ 4] [ 5]   ← you
```

Your store is on your right (index 6); the opponent's is on theirs (index 13).

On your turn:

1. Pick a non-empty pit on your side and pick up all its stones.
2. Sow them one at a time counterclockwise (advance the index, wrapping
   around), **skipping the opponent's store**.
3. Check where the last stone landed:
   - **Your store:** free turn, play again.
   - **An empty pit on your side:** capture that stone plus the stones in the
     opposite pit into your store.
   - **Anywhere else:** the turn passes.

When one side's pits are all empty the game ends, and the other player sweeps
their remaining stones into their store. The higher store wins. Ties are
possible (24-24).

Kalah has several rule variants (for example, whether an empty-pit landing
captures when the opposite pit is empty). Results from the literature depend
on the variant.

## Board representation

The board is `int pits[14]`:

| Indices | Meaning                                       |
|---------|-----------------------------------------------|
| 0..5    | your pits (left to right)                     |
| 6       | your store                                    |
| 7..12   | opponent's pits (in wrapping order)           |
| 13      | opponent's store                              |

- Sowing is `i = (i + 1) % 14`, skipping the *opponent's* store (13 when you
  move, 6 when they move).
- The pit opposite pit `i` is `12 - i`.

Other layouts exist (row-major, canonicalized by side to move), but this one
keeps the move mechanics simple.

## Minimax

The solver tries every legal move, recursively explores the opponent's best
reply, and picks the move that maximizes the final score difference:

```c
if (player == 0)   // me
    best = max over moves of solve(after_move(move));
else               // opponent
    best = min over moves of solve(after_move(move));
```

- Terminal score is `my_store - opp_store`: `+10` means "I win by 10",
  `-10` means "the opponent wins by 10". Using the margin rather than
  win/lose/draw makes the solver prefer bigger wins.
- A free turn means the same player moves again, so `player` does not simply
  alternate. That is why the player to move is part of the memo key.

## Memoization

Different move orders reach the same board, so the game tree is really a DAG.
Caching scores turns repeated work into a lookup.

- **Key:** `(board, player to move)`, hashed to 64 bits with FNV-1a over the
  14 pit values (and the player).
- **Table:** 1M-entry open-addressing hash table mapping key to score.
- **Collisions:** the table stores only the hash, not the board. A 64-bit hash
  makes collisions very unlikely at this scale, but a production solver would
  store the full board in each entry and compare.

**How big is the state space?** Distributing 48 stones over 14 pits gives an
upper bound of C(61, 13) ≈ 6.6 × 10¹² boards. The reachable set is much
smaller than that but still large: it grows roughly 5x per ply and passes
3 million states by ply 9. A 1M-entry table is therefore a *cache*, not a
complete record of the game.

## Playing against the solver

`./mancala_solver play` starts an interactive game. Things to look for:

- **The first player has the advantage.** Kalah with 6 pits and 4 stones is a
  known first-player win under perfect play (Irving, Donkers & Uiterwijk,
  2000, *Solving Kalah*). If you move first and play perfectly you win; if
  the solver moves first, you need it to make a mistake.
- **Its moves look odd.** The solver often sows stones into the opponent's
  pits to set up later captures, or avoids handing over free turns.
- **Free turns matter most.** Chaining extra turns by ending in your store is
  the main source of advantage. The solver isn't told this; it falls out of
  the search.

## Limits and extensions

- Strong Kalah solvers combine alpha-beta (MTD(f)), move ordering and
  endgame databases, which this plain version does not.
- A table smaller than the reachable space needs a replacement policy, or the
  solver must stop caching when it is full.
- Store the full board in each entry to detect hash collisions.
- Add alpha-beta pruning and move ordering (try free-turn moves first).
- Canonicalize positions to improve cache hits.

## Where this fits

Three game-AI entries, three techniques:

| Game                          | Technique                  | When it works                                  |
|-------------------------------|----------------------------|------------------------------------------------|
| `nim_solver` (Day 78)         | Closed-form game theory    | The game has a clean invariant                 |
| `mastermind_solver` (Day 74)  | Minimax over partitions    | Information gain of a guess is the objective   |
| `mancala_solver` (Day 83)     | Minimax + memoization      | The search space is small enough to explore    |

Scale of the problem decides the approach:

| Game       | State space                  | Typical approach                          |
|------------|------------------------------|-------------------------------------------|
| Nim        | many piles, huge branching   | Closed form (XOR of pile sizes)           |
| Mastermind | 6⁴ = 1,296 codes             | Minimax over partitions                   |
| Kalah      | up to ~10¹² boards           | Alpha-beta + endgame databases, or memoized minimax |
| Chess      | ~10⁴⁴ positions              | Alpha-beta + heuristic evaluation         |
| Go         | ~10¹⁷⁰ positions             | Monte Carlo tree search + neural networks |

None of these is "better"; the right technique follows the game's structure.
