# Day 98 — julia_set

**Julia sets** rendered in ASCII: the same iteration as Day 97
(`z = z² + c`), but with `c` fixed and the starting value `z_0`
varying across the plane. This role-swap produces a different
family of fractals. For `c` on the Mandelbrot boundary, the
Julia set is connected; for `c` outside, it's a Cantor set.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o julia_set julia_set.c -lm
./julia_set                  # Douady Rabbit, 80x40
./julia_set 1                # Dendrite
./julia_set 2                # Siegel disk
./julia_set 3                # Unit disk (c = 0)
./julia_set 0 120 40         # Rabbit at custom size
```

`-lm` is for `fabs` (not currently called, but standard).

## How it works

### The Mandelbrot vs Julia role-swap

Day 97 (`mandelbrot`) iterated `z = z² + c` with `z_0 = 0`
fixed and `c` varying over the plane. The result: the set of
`c` values whose orbit stays bounded.

Julia sets iterate the *same* recurrence with `c` fixed (a
parameter) and `z_0` varying over the plane. The result: for
a given `c`, the set of starting points whose orbit stays
bounded.

| | Mandelbrot | Julia |
|---|-----------|-------|
| `z_0` | fixed at 0 | varies over plane |
| `c` | varies over plane | fixed parameter |
| The set is | a region of `c` values | a region of `z_0` values |

The pairing is the interesting thing: for a given `c`, the
Julia set is connected iff `c` is in the Mandelbrot set (plus
some boundary subtleties). This is a deep theorem by Douady
and Hubbard. The demo doesn't prove it, but it renders Julia
sets for three known `c` values — two connected (Rabbit,
Dendrite) and one that's a "filled" set with a smooth interior
(Siegel disk).

### The iteration

Same as Day 97:

```
z = z_0
for n = 0 to MAX_ITER:
    z = z² + c
    if |z|² > 4:  # equivalent to |z| > 2
        escape at iteration n
        break
if never escaped:
    z_0 is in the Julia set
```

The escape threshold `|z|² > 4` is the standard one. Points
with `|z| > 2` are guaranteed to escape (for any `c` in the
Mandelbrot set, and for many `c` outside it).

### The three classic Julia sets

**Douady Rabbit** (`c ≈ -0.7 + 0.27015i`): connected, with
three "lobes" around the central body. Named after Adrien
Douady, who studied it with John Hubbard.

**Dendrite** (`c ≈ -0.8 + 0.156i`): connected but has no
interior — every point in the set is on the boundary. Visually
it looks like a branching tree.

**Siegel disk** (`c ≈ 0.285 + 0.01i`): contains a smooth
"disk" region (a Siegel disk) that's carried through by an
irrational rotation. The set is connected and looks like a
central blobby shape.

**Unit disk** (`c = 0`): the special case where `z = z²`,
which converges for `|z_0| < 1` and diverges for `|z_0| > 1`.
The Julia set is the unit circle `|z| = 1`. This is the clean
test case: known behavior for every point.

### Example

At `c = 0`, the render is a disk of `#` (points inside `|z| < 1`)
surrounded by the gradient (points outside, with escape counts
varying by distance from the unit circle). The unit circle is
the boundary between `#` and the gradient.

At `c = -0.7 + 0.27015i` (Rabbit), the render shows three
lobes radiating from a central body. The "interior" (the
attracting basin) is `#`, the boundary is the gradient,
and outside is ` ` (fast escape).

At `c = -0.8 + 0.156i` (Dendrite), the render is a thin
tree-like structure with no `#` interior. Every point in
the set escapes at some iteration, but slowly near the
boundary.

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 4
tests with 13 total assertions.

| Test | What it verifies |
|------|------------------|
| 1. Unit disk | `c = 0`: `|z_0| < 1` in set, `|z_0| > 1` escapes |
| 2. Rabbit | `c = -0.7 + 0.27015i`: `z_0 = 0` in set, `z_0 = ±3` escape |
| 3. Different c | `c = 0` and `c = Rabbit` give different results on `z_0 = 0.9` |
| 4. Escape radius | `|z_0| > 2` escapes regardless of `c` |

Test 1 is the most rigorous check: `c = 0` has a known,
exactly computable Julia set (the unit circle), so we can
verify specific points in or out of the set. If the
iteration or escape check is wrong, these fail.

Test 3 verifies that `c` actually participates in the
iteration — if the code ignored `c`, the Rabbit would
produce the same output as `c = 0`.

Test 4 verifies the escape radius: any starting point
with `|z_0| > 2` should escape, regardless of `c`. This is
a property of the recurrence: for `|z| > 2` and `|c| <= 2`,
`|z² + c| >= |z|² - |c| >= |z|² - 2 > |z|` (for `|z| > 2`),
so `|z|` grows without bound.

## Implementation notes

- **`MAX_ITER = 256`** — same as Day 97. Higher values give
  more detail near the boundary, at the cost of more work.

- **The region `[-2, 2] x [-2, 2]`** is slightly larger than
  the standard `[-2, 2]` needed for most Julia sets. Points
  with `|z_0| > 2` escape quickly (verified by Test 4), so
  the region includes a "fast escape" border around the
  interesting part.

- **The `julia_escape_count` function** is nearly identical
  to Day 97's `escape_count` — the only difference is the
  parameter order (`z_0` first, then `c`). This makes the
  semantic difference explicit: in Julia, `z_0` varies and
  `c` is fixed.

- **`c = 0` gives the unit disk** — this is a clean test case.
  For `c = 0`, the iteration is `z = z²`, which converges to
  0 if `|z_0| < 1` and diverges if `|z_0| > 1`. The boundary
  is the unit circle. Tests 1 verifies this on both sides.

- **Pre-release versions in the tests.** (Same note as Day 97's
  README? No, Julia sets don't have version numbers. Ignore.)

- **The `test_different_c` test** compares escape counts for
  `z_0 = 0.9` with `c = 0` versus `c = Rabbit`. Since
  `0.9 < 1`, it's in the `c = 0` unit disk (escape count
  MAX_ITER). For the Rabbit, the same `z_0` might escape
  quickly or not. The test verifies the two differ, proving
  `c` participates in the iteration.

- **The `test_unit_disk` test's `z_0 = i` check** traces:
  `z_0 = i`, `z_1 = i² = -1`, `z_2 = (-1)² = 1`,
  `z_3 = 1² = 1`, ... The orbit stays in `{-1, 1}` (or
  `{-1, 0, 1}` depending on the initial index), all within
  `|z| = 1`. So `i` is in the Julia set. This tests that
  complex arithmetic works correctly (purely real `z_0`
  would pass even with broken complex arithmetic).

- **No color, no zoom, no smoothing.** Same as Day 97.
  ASCII rendering with discrete escape-count bands.

- **The three render presets** (`which = 0..3`) are chosen
  for visual interest and pedagogical value. The Rabbit
  and Dendrite are classic; the Siegel disk shows a
  different qualitative shape (smooth interior); the unit
  disk is the test case.

## What you can extend

- **Interactive c selection**: let the user type complex
  values for `c` (e.g., `-0.7 0.27015` as two numbers).
- **Color output**: ANSI escapes mapping escape counts to
  a color gradient (the classic Mandelbrot/Julia palette).
- **Smooth coloring**: `n + 1 - log2(log2(|z|))` for
  continuous gradients.
- **Zoom**: accept `z_center_re`, `z_center_im`, `scale`
  to zoom into a specific point of a Julia set.
- **Animation**: iterate a parameter `c` along a path
  (e.g., the boundary of the Mandelbrot set) and render
  frames. Produces an animation of the Julia set morphing
  as `c` moves.
- **Higher precision**: `long double` or arbitrary
  precision for deep zooms.
- **Compare with the Mandelbrot set**: render a
  Mandelbrot set with a Julia set for each `c` on the
  boundary overlaid. A common "which Julia set does this
  point on the Mandelbrot set correspond to?" visualization.
- **The Douady-Hubbard theorem**: verify empirically
  that `c` inside the Mandelbrot set gives connected
  Julia sets, and `c` outside gives Cantor sets.
  Measure connectivity by counting the number of
  connected components in the rendered `#` region.

## Assumptions to verify

- **`double` is IEEE 754 64-bit.** Standard on
  Linux/macOS/modern Windows. Embedded platforms may
  use 32-bit `double`, limiting precision.

- **The region `[-2, 2] x [-2, 2]`** covers the interesting
  part of most Julia sets. For `|c| <= 2` (all the
  presets satisfy this), the Julia set is contained in
  `|z_0| <= 2`. Larger `c` values could have larger
  Julia sets, but the demo's presets are all within
  the region.

- **`MAX_ITER = 256`** is enough for the visible detail.
  Higher values give sharper boundaries. For low-resolution
  ASCII, 256 is plenty.

- **`c = 0` gives the unit disk.** This is mathematically
  exact. If a test fails for `c = 0`, either the
  iteration is wrong or the escape threshold is wrong.

- **The Douady-Hubbard theorem** (Julia set connected iff
  `c` in Mandelbrot set) is stated in the README as
  background context. The demo doesn't prove it or
  directly test it (connectivity is hard to test from
  an ASCII render). The presets are known connected
  examples.

- **No performance claims.** Rendering 80×40 with
  MAX_ITER=256 is ~800K iterations, sub-second on any
  modern CPU. The README doesn't claim "fast" or
  "optimized".

- **The `-lm` flag** is linked but not strictly needed
  (`fabs` is unused). Harmless. If you remove `-lm`,
  the code should still compile.

## Commit message

```
Day 98: julia_set — fixed-c fractal iteration with role-swap from Mandelbrot
```
