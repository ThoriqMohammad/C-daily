# Day 88 — battleship_ai

A Battleship AI in C that picks each shot with a **probability density**: for
every cell, count the placements of the remaining ships that could cover it,
then fire at the unexplored cell with the highest count. The count
approximates how likely the cell is to hold a ship.

It is the fifth game-AI entry and the fifth distinct technique (see
[Where this fits](#where-this-fits)).

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o battleship_ai battleship_ai.c
./battleship_ai          # self-tests and demos
./battleship_ai play     # you fire at the AI's hidden fleet
```

## The rules

Each player has a 10x10 grid and five ships:

| Ship       | Length |
|------------|--------|
| Carrier    | 5      |
| Battleship | 4      |
| Cruiser    | 3      |
| Submarine  | 3      |
| Destroyer  | 2      |

Ships are placed horizontally or vertically without overlapping. Players take
turns firing at cells on the opponent's grid; each shot is a hit or a miss.
When every cell of a ship has been hit, it sinks and the owner announces
*which* ship sank. The first player to sink all five wins.

## What the AI knows

- The board size and the fleet (5, 4, 3, 3, 2)
- The result of every shot so far: miss, hit, or sunk
- Which ships are still afloat

From this it must choose the next cell to fire at.

## The algorithm

Every cell is in one of four states: `UNKNOWN`, `MISS`, `HIT`, `SUNK`.

```text
for each remaining ship of length L:
    for each anchor cell (r, c), for each orientation:
        cells = the L cells this placement would cover
        if any cell is out of bounds, MISS or SUNK: skip
        k = number of cells in `cells` that are HIT
        weight = 1 + HIT_WEIGHT * k
        for each cell in `cells`: density[cell] += weight

fire at the UNKNOWN cell with the highest density (ties: first in row-major order)
```

- **Valid placement:** in bounds, and covering only `UNKNOWN` or `HIT` cells. A
  ship can pass through a hit, but not through a miss or a sunk ship.
- **Hit weighting:** a placement that covers hit cells is far more likely than
  one that doesn't, because those hits have to belong to *some* ship. Giving
  such placements a large weight is what makes the AI finish off a damaged
  ship. Without it, hits are just ordinary cells and the AI stops hunting
  around them.
- **When a ship sinks:** its cells become `SUNK` (no placement can use them)
  and its length is removed from the remaining fleet. Forgetting the second
  step keeps counting placements for a ship that no longer exists, which pulls
  shots toward regions that could only hold that ship.
- **Cost:** about 2 orientations x 100 anchors x 17 total ship cells, a few
  thousand steps per shot. Trivial.

## Why it works, and what it isn't

Each valid placement is a hypothesis about where a ship could be. A cell
covered by many hypotheses is likely to hold a ship, so firing there tends to
produce a hit.

This is a strong heuristic, but it is **not an exact Bayesian posterior and
not provably optimal**:

- The true posterior is uniform over *whole-fleet arrangements* that fit the
  evidence. The density counts each ship's placements **independently**, so it
  ignores the fact that ships can't overlap and that the hits must be
  explained by the fleet as a whole.
- Even with exact per-cell probabilities, always shooting the single most
  likely cell is a greedy policy, not necessarily the one that minimizes the
  expected number of shots.
- Per-cell probabilities (marginals) lose the correlations between cells, so
  the density is not a complete description of what the AI knows.

It is "near-optimal" only in the empirical sense that it beats simple
strategies by a wide margin.

## Results

`benchmark()` plays many games per strategy and reports the average number of
shots to sink the fleet:

| Strategy                          | Average shots | Notes                              |
|-----------------------------------|---------------|------------------------------------|
| **Probability density**           | **~44**       | with hit weighting                 |
| Hunt/target, checkerboard parity  | ~54           | the classic heuristic              |
| Hunt/target, no parity            | ~62           | fires at random cells while hunting|
| Random                            | ~95           | baseline                           |

(Reference simulation of each strategy as described, several hundred games
each; your `benchmark()` output may differ slightly. The standard deviation is
about 9 shots, so 100 games give an average accurate to roughly one shot.)

Random shooting needs about 95 shots because the last of the 17 ship cells
tends to be among the last cells fired at. Density roughly **halves** that, and
beats a parity hunt/target by around 15%.

## Why density beats hunt/target

Hunt/target has two modes:

- **Hunt:** fire at a checkerboard pattern (every cell with `r + c` even).
  Every ship of length 2 or more covers at least one such cell, so each ship
  is found eventually.
- **Target:** after a hit, fire at its neighbors until the ship sinks, then go
  back to hunting.

It is good, but it only reasons locally. Density uses the whole board and the
whole remaining fleet at once:

- Once the destroyer (length 2) has sunk, a checkerboard is too dense: the
  smallest remaining ship is length 3, so a sparser pattern suffices. Density
  adapts automatically.
- A cell that no remaining ship could fit through has density 0 and is never
  fired at, even if hunt mode would have chosen it.
- Cells near existing hits and cells in large unexplored areas are scored on
  the same scale, so "finish this ship" and "find a new one" compete fairly.

## Where this fits

Five game-AI entries, five techniques:

| Game                          | Technique                  | When it works                                          |
|-------------------------------|----------------------------|--------------------------------------------------------|
| `nim_solver`                  | Closed-form game theory    | The game has a clean invariant                         |
| `mastermind_solver`           | Minimax over partitions    | Information gain of a guess is the objective           |
| `minesweeper_solver`          | Constraint propagation     | Constraints are local and deductive                    |
| `mancala_solver`              | Minimax + memoization      | The search space is small enough to explore            |
| **`battleship_ai`**           | **Probability density**    | **Hidden state, and hypotheses you can enumerate**     |

The spectrum by problem size and structure:

| Game         | State space                         | Typical approach                          |
|--------------|-------------------------------------|-------------------------------------------|
| Nim          | many piles                          | Closed form (XOR of pile sizes)           |
| Mastermind   | 6^4 = 1,296 codes                   | Minimax over partitions                   |
| Minesweeper  | grid with local constraints         | Constraint propagation                    |
| Kalah        | up to ~10^12 boards                 | Alpha-beta + endgame databases, or memoized minimax |
| Battleship   | 760 single-ship placements, ~10^10 fleet arrangements, hidden | Probability density over placements |
| Chess        | ~10^44 positions                    | Alpha-beta + heuristic evaluation         |
| Go           | ~10^170 positions                   | Monte Carlo tree search + neural networks |

None is "better"; the technique follows the structure of the game.
Battleship is a hidden-information search problem, so the AI reasons about
what it *might* be facing rather than searching a game tree.

## Tests

| Test               | Verifies                                                      |
|--------------------|---------------------------------------------------------------|
| 1. Board init      | Correct number of ships, correct lengths                      |
| 2. Density sanity  | Center density > corner density                               |
| 3. Single ship     | AI finds a lone 5-ship in 20 shots or fewer                   |
| 4. Full game       | AI sinks all five ships in 30-70 shots                        |
| 5. Deterministic   | Density computation is reproducible                           |

- **Test 2** is a sanity check: with no information, more placements cover the
  center than a corner, so the center must score higher. If not, the density
  code has a bug.
- **Test 3** isolates the search: with one ship left, the AI should find it
  quickly.
- **Test 4** is the real test. The 30-70 range is generous; a typical game
  takes around 44 shots.

## Implementation notes

- **Deterministic tie-break** (row-major) keeps the benchmark reproducible. A
  real opponent would randomize ties to be less predictable.
- **`true_board_t` is separate from the AI's `board_t`.** The AI sees only its
  own marks (miss, hit, sunk), never the true ship positions. That asymmetry is
  the point of the problem.
- **Benchmark noise:** the standard error of an average over `g` games is
  about `sd / sqrt(g)`, so 100 games is enough to rank random vs hunt/target vs
  density, but not to resolve differences of a shot or two.
- **The hunt/target baseline is deliberately simple.** A stronger one would
  follow a line after two adjacent hits instead of testing all four neighbors.
- **`place_true_fleet` gives up silently** after 1000 failed attempts for a
  ship. On an empty 10x10 board that essentially never happens, but a robust
  version would assert, or restart from scratch.
- **`play` mode is one-sided:** you fire at the AI's hidden fleet and the AI
  doesn't fire back. A full game would alternate turns on two boards.

## What you can extend

- **Non-uniform prior:** weight placements by where people actually put ships
  (edges, spacing between ships), turning the count into a weighted sum.
- **Better posterior:** sample whole-fleet arrangements consistent with the
  evidence (Monte Carlo) to account for ships not overlapping.
- **Expected-information targeting:** pick the shot that most reduces
  uncertainty, not just the one most likely to hit.
- **Two-sided game:** alternate turns, including the AI's own fleet placement.
- **Smarter hunt/target baseline:** line-following after two hits.
- **Heatmap output:** print the density grid as ASCII art or ANSI color.
- **Salvo mode:** several shots per turn.
- **Alternative fleets and board sizes.**
- **Biased opponents:** measure the AI against fleets hidden near the corners
  or along the edges. A uniform-prior AI does not learn the bias, so expect it
  to do worse than against uniform placement.

## Related days

Day 44 `connect_four` (minimax with alpha-beta), Day 67 `minesweeper_solver`,
Day 74 `mastermind_solver`, Day 78 `nim_solver`, Day 83 `mancala_solver`.
