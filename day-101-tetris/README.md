# Day 101 — tetris

A **Tetris** game in the terminal: 7 tetrominoes falling onto
a 10×20 board, with rotation, line clearing, and scoring.
Completes the real-time game arc alongside `snake` (Day 49)
and `asteroids` (Day 54).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o tetris tetris.c
./tetris              # run self-tests
./tetris play         # play interactively
```

No extra flags or libraries. `play` mode requires a terminal
(uses raw mode, non-blocking input).

## How it works

### Board and pieces

The board is a 10×20 char array: `.` for empty, or one of
`I O T S Z J L` for placed pieces.

Each of the 7 tetrominoes is defined as a 4×4 grid in
`PIECE_SHAPES`. A `#` marks a filled cell:

```
I:  ....      O:  ....      T:  ....
    ####          .##.          ###.
    ....          .##.          .#..
    ....          ....          ....
```

Rotation is a 90° clockwise transform of the 4×4 grid. Four
rotations return to the original shape (this is tested).

### Game state

A `game_t` holds:

- `board[20][10]` — placed cells
- `current` — the active piece (type, rotation, row, col)
- `next_type` — the upcoming piece (for the preview)
- `score`, `lines` — running totals
- `game_over`, `running` — termination flags

### The game loop

`play_mode` runs a loop that:

1. Reads input (non-blocking, one key at a time).
2. Applies the input (move, rotate, drop).
3. Renders the board and current piece.
4. Every `TICK_MS` (500ms), calls `step_down` to advance
   the current piece one row.

`step_down`:
- If the piece can move down, move it.
- Otherwise, **lock** it into the board, **clear** any
  completed lines, and **spawn** the next piece.
- If the spawn position is blocked, set `game_over`.

### Line clearing

`clear_lines` scans from bottom to top:

```
for each row from bottom to top:
    if row is full (no '.' cells):
        remove the row (shift everything above down)
        increment cleared count
        re-check the same row index (it now has the row above)
```

The `r++` after clearing is the subtle bit: after shifting
rows down, the row at index `r` now contains what was at
`r - 1`. Re-checking ensures consecutive full rows are
all cleared.

### Scoring

Standard Tetris scoring (at level 1):

| Lines cleared | Score |
|---------------|-------|
| 1 | 100 |
| 2 | 300 |
| 3 | 500 |
| 4 (Tetris) | 800 |

The demo has a fixed level (no progression).

### Rendering

Uses ANSI escape codes (from Day 49's snake):

- `\033[H` — move cursor to top-left (for flicker-free redraw)
- `\033[?25l` — hide cursor
- `\033[?25h` — show cursor (on exit)

The board is drawn as `|X X X X X X X X X X|` with 2 chars
per cell. A header shows score, lines, next piece, and the
key legend.

## Tests

The self-tests print `ok`/`FAIL`. There are 5 tests with 14
assertions.

| Test | What it verifies |
|------|------------------|
| 1. Pieces | All 7 pieces have exactly 4 cells |
| 2. Rotation | 4 rotations return to the original |
| 3. Collision | Off-edge and overlap detection; free placement |
| 4. Line clearing | 1-line and 2-line clear; rows above shift correctly |
| 5. Scoring | 1/2/3/4 lines → 100/300/500/800 |

Test 2 is the critical rotation check: if the rotate
function is wrong, pieces rotate into wrong shapes, and
collision detection against those shapes is wrong too.

Test 4 verifies the subtle `r++` logic: after clearing a
row, the row above shifts into it, and the loop re-checks
that row index. Without `r++`, consecutive full rows would
be missed (the loop would skip them).

## Implementation notes

- **No 7-bag randomizer.** The demo uses `rand() %
  NUM_PIECES` for each piece. Real Tetris (and most
  modern implementations) uses a "bag" of the 7 pieces,
  shuffled, refilled when empty. This ensures each piece
  appears at most once per 7-piece cycle, preventing
  long droughts (e.g., 20 S-pieces in a row). The demo
  doesn't do this — pure random, which can be streaky.
  Adding a 7-bag is a small extension (an array of 7
  types, shuffled with Fisher-Yates, popped in order).

- **No wall kicks.** Standard Tetris (SRS — Super Rotation
  System) tries several offset positions when a rotation
  collides, allowing rotation against walls or other
  pieces. The demo rejects the rotation if it collides —
  no kick attempts. This means some rotations that would
  be possible in modern Tetris are rejected here. The
  game is still playable; it's just slightly harder to
  fit pieces in tight spaces.

- **No lock delay.** Real Tetris gives a short window
  (usually 500ms) after a piece lands to move or rotate
  it before locking. The demo locks immediately on the
  next `step_down` when the piece can't move down. This
  makes the game feel faster/tighter; no "slide into
  position" at the last moment.

- **No hold piece.** Real Tetris lets you "hold" a
  piece in a buffer and swap it with the current piece
  (once per piece). Not implemented.

- **No ghost piece.** Many implementations show a
  translucent "ghost" of the current piece at its
  landing position. Not implemented. Adding it would
  require computing "drop position" (move the piece
  down until it can't) and rendering an overlay.

- **Fixed level / fixed tick rate.** The demo drops at
  500ms per row regardless of score. Real Tetris speeds
  up with level (fewer ms per drop). Not implemented.

- **No T-spins, combos, back-to-back.** Standard
  scoring has bonuses for T-spin clears (using the
  T-piece's unusual rotation to clear lines in
  creative ways) and consecutive Tetrises. Not
  implemented.

- **No high-score persistence.** The score exists only
  for the duration of the game. Not saved to disk.

- **The `tick_counter` static variable** in `play_mode`
  is a bit hacky. It's a function-local static used to
  count 10ms iterations and call `step_down` every
  500ms (i.e., every 50 iterations). A cleaner
  design would use `clock_gettime(CLOCK_MONOTONIC)` to
  measure actual elapsed time and call `step_down`
  when 500ms have passed. The static counter assumes
  each iteration is exactly 10ms, which is
  approximately true but drifts. For a demo, fine.

- **The first `render` call happens after input.** If
  the user presses `q` immediately, the game exits
  before rendering. If the user presses something else
  immediately (like `a`), the move is applied and the
  render shows the moved piece. This is intentional:
  the render shows the state *after* the input was
  applied.

- **No game-over detection in tests.** The test suite
  doesn't test the `game_over` flag. `spawn_piece`
  sets it if the spawn position is blocked, but no
  test exercises that path. A fuller test suite would
  fill the top of the board and verify that
  `spawn_piece` sets `game_over = 1`.

- **Board indexing.** Row 0 is the top, row 19 is the
  bottom. Pieces move "down" by increasing `row`.
  This matches the display direction (top-to-bottom).

- **Piece spawn column.** `col = (BOARD_W - 4) / 2 = 3`.
  This centers the 4×4 grid on the 10-wide board. For
  most pieces (which occupy columns 1-3 of the 4×4
  grid), this puts them at board columns 4-6 (roughly
  centered). For the I-piece (which occupies column
  1-4 when horizontal), it occupies board columns
  3-6 — slightly left of center, but that's how the
  4×4 grid works.

## What you can extend

- **7-bag randomizer**: maintain a bag of the 7 types,
  shuffle when empty, pop in order. Ensures fair
  piece distribution.
- **Wall kicks (SRS)**: try a list of offsets when a
  rotation collides. Standard SRS has 5 offsets per
  rotation (depending on the piece type and rotation
  direction). Complex but well-documented.
- **Lock delay**: after a piece can't move down,
  count down a short timer (e.g., 500ms). If the piece
  moves down again (e.g., after a rotate changes its
  shape), reset the timer. If the timer expires, lock.
- **Ghost piece**: compute the drop position (move the
  piece down until it can't), render a translucent
  overlay. Simple extension.
- **Hold piece**: buffer for a "held" piece, swap with
  the current piece. Standard feature.
- **Level progression**: increase drop speed as score
  or lines increase. E.g., level = lines / 10, tick
  rate = 500ms - level * 30ms (min 100ms).
- **Scoring bonuses**: T-spins, back-to-back, combos.
  Standard Tetris scoring has many rules.
- **High score**: persist to a file (e.g.,
  `~/.tetris_highscore`). Read on start, write on
  game over.
- **Color**: use ANSI color codes to make each piece
  type visually distinct (I=cyan, O=yellow, T=purple,
  S=green, Z=red, J=blue, L=orange).
- **Better UI**: draw a proper border, use box-drawing
  characters (`┌─┐│└┘`), show stats in a side panel.
- **Pause**: a `p` key toggles pause (freezes the tick
  counter).
- **Two-player mode**: two boards side by side, each
  with its own player. Send "garbage" rows to opponents
  on line clears. More complex.

## Assumptions to verify

- **Standard Tetris scoring (1/2/3/4 lines → 100/300/500/800)**.
  This is the classic Nintendo Tetris scoring. Other
  Tetris versions have different formulas (e.g., T-spins,
  combos). The demo uses the simple version.
- **No wall kicks.** Rotations that collide are rejected.
  If you try to rotate a piece against a wall and it
  doesn't fit, the rotation doesn't happen. Real Tetris
  (SRS) would try alternative positions.
- **`TICK_MS = 500`** — 2 rows per second. This is a
  moderate pace. Real Tetris at level 1 drops 1 row per
  second (600ms-1000ms); at higher levels, faster.
- **`rand()` for piece selection.** Not cryptographically
  secure, not evenly distributed (the C `rand()` has
  known weaknesses). Fine for a demo. For a serious game,
  use a better PRNG or a 7-bag randomizer.
- **Terminal requirements.** `play` mode requires:
  - A real terminal (isatty check)
  - The ability to enter raw mode (terminal settings)
  - ANSI escape code support (most modern terminals)
  - A terminal at least 34 rows tall (board is 20 rows +
    5 rows of header + 4 rows of borders) and 24 columns
    wide (board is 10 columns × 2 chars + borders)
  
  If the terminal is too small, the display will scroll
  and the game won't render properly.
- **`MAX_HOPS`-like constant for piece shapes.** The 4×4
  grid is hardcoded. Some pieces (I) are 4×1, which fits
  in 4×4. If you added a piece with a 5-cell span (like
  a 5-tetromino), the 4×4 grid wouldn't fit it. Not
  relevant for standard Tetris.
- **No unicode.** The board uses ASCII (`#` for shape
  definition, `.` for empty, letters for piece types).
  Unicode box-drawing characters would look nicer but
  require UTF-8 terminals and careful width handling.
- **The `render` function redraws the entire screen**
  every frame. For 60 fps rendering, this would be
  inefficient; for 2-3 redraws per second (input or
  tick), it's fine. Real terminal games often use
  partial redraws (only changed cells).
- **`argv[0]` is used in the usage message.** If the
  binary is renamed, the usage message reflects the new
  name. Standard practice.

## Commit message

```
Day 101: tetris — falling tetrominoes, rotation, line clearing, scoring
```
