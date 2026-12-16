# Day 97 — mandelbrot

The **Mandelbrot set**, rendered in ASCII. For each complex
number `c`, iterate `z = z² + c` from `z = 0`; if the sequence
stays bounded (never exceeds |z| = 2), `c` is in the set. Points
outside the set get an "escape count" (how fast they diverge),
which creates the familiar fractal structure.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o mandelbrot mandelbrot.c -lm
./mandelbrot                # default 80x40
./mandelbrot 120 40         # custom size
```

`-lm` is required for `fabs` (not actually used in the current
code, but standard for math demos — see notes).

## How it works

### The Mandelbrot iteration

For each point `c = cr + ci·i` on the complex plane:

```
z = 0
for n = 0 to MAX_ITER:
    z = z² + c
    if |z|² > 4:  # equivalent to |z| > 2
        escape at iteration n
        break
if never escaped:
    c is in the Mandelbrot set
```

The escape threshold `|z|² > 4` is the standard one. The
`|z| > 2` condition is equivalent because `|z|² > 4 ⇔ |z| > 2`.

The iteration `z = z² + c` uses complex arithmetic:

```
(zr + zi·i)² + (cr + ci·i)
  = (zr² - zi² + cr) + (2·zr·zi + ci)·i
```

so per iteration, two real multiplications (`zr²`, `zi²`) and
two multiplications for the imaginary part (`2·zr·zi`).

### Rendering

The demo renders the region `x ∈ [-2.5, 1.0]`, `y ∈ [-1.0, 1.0]`
of the complex plane. Each pixel `(px, py)` maps to:

```
re = x_min + (px / width) * (x_max - x_min)
im = y_max - (py / height) * (y_max - y_min)
```

The `y` axis is inverted: pixel `py = 0` (top of the terminal)
is `y_max` (mathematical "up"). This matches how we read
mathematical plots (top of the plot = larger y).

Escape counts map to ASCII characters:

| Escape count | Character | Meaning |
|--------------|-----------|---------|
| `MAX_ITER` | `#` | in the set (never escaped) |
| high (close to MAX_ITER) | `*` | escapes slowly (near the boundary) |
| medium | `+` | medium escape |
| low | `:` | fast escape |
| very low | `.` | escapes immediately |
| 0–1 | ` ` | trivially escapes |

### Example

The default 80×40 render shows the characteristic shape:
the main cardioid in the center, the period-2 bulb on the
left, the period-4 bulbs branching off, and the antenna lines
extending upward and downward.

The `#` region is the interior (the actual Mandelbrot set).
The gradient of `.`, `:`, `+`, `*` is the boundary region
where points escape slowly, creating the visual detail.

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 4
tests with 14 total assertions.

| Test | What it verifies |
|------|------------------|
| 1. Known points | c=0, c=-1, c=-0.5 are in the set; c=2, c=1+i, c=3 are outside |
| 2. Escape radius | c=3 escapes immediately; c=-2 stays bounded (boundary case); c=2 escapes at iteration 2 |
| 3. Iteration counts | Specific points escape at specific iteration numbers |
| 4. ASCII gradient | MAX_ITER → `#`, 0 → ` `, MAX_ITER/2 → `:` |

Test 1 is the core correctness check: points known (mathematically)
to be in the set must return `MAX_ITER` (indicating no escape),
and points known to be outside must return a smaller count.

Test 3 checks exact iteration counts for specific points.
These are derived by hand-tracing the first few iterations:

- `c = 2`: z goes `0 → 2 → 6 → 38 → ...`. At iteration 2,
  `|z|² = 36 > 4`, so escape_count returns 2.
- `c = 2.5`: z goes `0 → 2.5 → 8.75 → ...`. At iteration 1,
  `|z|² = 6.25 > 4`, so escape_count returns 1.
- `c = 3`: z goes `0 → 3 → 12 → ...`. At iteration 1,
  `|z|² = 9 > 4`, so escape_count returns 1.

Test 2 verifies the escape-radius boundary: `c = -2` has
`|c| = 2`, which is on the boundary. Points on the boundary
are typically in the set (their orbit stays at |z| = 2,
which is not strictly greater than 2). This is a subtle point
and the demo handles it correctly (comparison uses `>` not
`>=`).

## Implementation notes

- **`MAX_ITER = 256`** is a common choice. Higher values give
  more detail at the boundary (fewer false "in set" points)
  but cost more time. Lower values are faster but blurrier.

- **`double` precision** limits the depth of meaningful zoom.
  At around `10^-13` magnification, the iteration starts
  to lose accuracy (points that should escape don't, or
  vice versa). For deep zooms, `long double` or arbitrary
  precision is needed.

- **The escape count is not the "escape time"** in the
  smoothed version. The classic smooth coloring formula is
  `n + 1 - log2(log2(|z|))`, which produces continuous color
  gradients instead of the discrete bands in this demo.
  We use the raw count for simplicity.

- **`|z|² > 4` avoids `sqrt`.** Computing `|z|²` is two
  multiplications plus an addition; `|z|` would require
  `sqrt`, which is slower and less precise. The squared
  comparison is equivalent and standard.

- **The `char_aspect` variable is unused.** In a real
  implementation, terminal characters are typically
  twice as tall as they are wide, so a mathematically
  square image appears stretched. The demo accepts the
  stretch (simple) rather than compensating. The unused
  variable is a leftover from an earlier draft; it can
  be removed.

- **`-lm` is linked but not strictly needed.** The current
  code doesn't call any `libm` functions (`fabs` is unused).
  `-lm` is a defensive habit for math demos; harmless
  but technically redundant here. If you remove `-lm`,
  the code should still compile.

- **`height` rendering direction:** pixel `py = 0` is the
  top of the terminal. In mathematical coordinates, we want
  the top of the plot to be `y_max` (positive imaginary),
  not `y_min`. The formula `im = y_max - (py / height) * y_range`
  achieves this: at `py = 0`, `im = y_max`; at `py = height - 1`,
  `im = y_min + y_range/height` (approximately `y_min`).

- **Pixel aspect ratio:** the region is 3.5 wide by 2.0 tall
  (ratio 1.75:1). A terminal of 80×40 has a 2:1 ratio
  (each char is 2× as tall as wide, so 80×40 chars looks
  like 80×80 pixels approximately). The image will appear
  slightly squished vertically. Accepting the stretch is
  the simplest choice; correcting it means picking
  `width` and `height` to match the aspect ratio (e.g.,
  70×40 for a 3.5:2.0 region).

- **No symmetry optimization.** The Mandelbrot set is
  symmetric about the real axis (`c` and `conj(c)` have
  the same escape count). Rendering only the upper half
  and mirroring would halve the work. Not needed for
  ASCII rendering at these sizes.

- **No parallelization.** Rendering 80×40 with MAX_ITER=256
  is 819,200 iterations, which runs in well under a second.
  A production renderer would parallelize across rows or
  use SIMD. Not needed for the demo.

## What you can extend

- **Color output** with ANSI escapes, mapping escape
  counts to a color gradient (the classic Mandelbrot
  palette: dark blue interior, cyan-yellow-red exterior).
- **Zoom**: accept `cx, cy, scale` arguments to zoom into
  a specific point of interest.
- **Smooth coloring**: `n + 1 - log2(log2(|z|))` produces
  continuous gradients. Much prettier than discrete bands.
- **Higher precision**: use `long double` or arbitrary
  precision (Day 43's `big_integer` + scaled arithmetic)
  for deep zooms beyond the `double` limit.
- **Julia sets**: same iteration, different setup. Julia
  sets have the form `z = z² + c` with a *fixed* `c` and
  *variable* `z_0`. Try `c = -0.7 + 0.27015i` (the
  classic Julia) for a beautiful fractal.
- **Burning Ship fractal**: same shape, different iteration
  (`z = |z|² + c` with absolute values). Produces a
  different fractal.
- **Multi-threading**: split rows across `pthreads` for
  parallel rendering.
- **Compare with known images**: the classic Mandelbrot
  reference image at `[-2.5, 1.0] x [-1.0, 1.0]` is
  well-documented. Your ASCII render should match the
  general shape (cardioid, period-2 bulb, antennae).
- **Animation**: iterate a parameter (e.g., `c` sweeping
  across a range for Julia sets) and render frames.

## Assumptions to verify

- **`double` is IEEE 754 64-bit.** Standard on Linux/macOS
  and modern Windows. On some embedded platforms, `double`
  is 32-bit, which would limit precision significantly.
  The `escape_count` comparisons would still work but
  with lower accuracy.
- **The region `[-2.5, 1.0] x [-1.0, 1.0]` covers the set.**
  The Mandelbrot set fits within `[-2, 1] x [-1, 1]`
  approximately. The demo uses slightly wider bounds to
  show the boundary region (which is where the interesting
  detail is).
- **`MAX_ITER = 256` is enough for the visible boundary.**
  For high-resolution detail at the boundary, more
  iterations give sharper results. For low-resolution
  ASCII, 256 is more than enough.
- **`im` calculation:** using `y_max - (py / height) * y_range`
  rather than `y_min + (py / height) * y_range` reflects
  the coordinate flip. If you wanted "y increases downward"
  (screen coordinates), use `+`. The demo uses mathematical
  convention (y up).
- **The Mandelbrot set boundary is fractal.** The ASCII
  render at 80×40 will show this — the "edge" between `#`
  and the gradient is not smooth. This is a property of
  the set, not a rendering artifact.
- **No performance claims.** Rendering 80×40 with MAX_ITER=256
  is ~800K iterations, sub-second on any modern CPU. The
  README doesn't claim "fast" or "optimized" — it's
  a correctness demo.

## Commit message

```
Day 97: mandelbrot — complex iteration and escape-time rendering in ASCII
```
