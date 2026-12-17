/* mandelbrot.c
 *
 * Step order (what this program does):
 *
 *   1. Define the Mandelbrot set: the set of complex numbers c
 *      for which the iteration z_{n+1} = z_n^2 + c (starting
 *      from z_0 = 0) stays bounded. For |c| beyond the
 *      escape radius (typically 2), the sequence diverges.
 *   2. For each pixel (px, py) in a grid:
 *      a. Map pixel coordinates to the complex plane:
 *         re = x_min + (px / width) * (x_max - x_min)
 *         im = y_max - (py / height) * (y_max - y_min)
 *         (im is inverted so larger y is "up" in math space.)
 *      b. Iterate z_{n+1} = z_n^2 + c up to MAX_ITER times.
 *      c. If |z|^2 > 4 at any point, the point escapes.
 *         Record the iteration count where it escaped (or
 *         MAX_ITER if it never did).
 *      d. If |z|^2 stays <= 4 for MAX_ITER iterations, the
 *         point is (very likely) in the Mandelbrot set.
 *   3. Map each point's escape count to an ASCII character.
 *      Points in the set get a "full" character (e.g., '#');
 *      points outside get lighter characters depending on how
 *      fast they escaped.
 *   4. Print the grid.
 *   5. Self-tests verify:
 *      a. Known points are inside the set (c = 0, c = -1).
 *      b. Known points are outside (c = 2, c = 1+i).
 *      c. The escape-radius check is correct (|c| > 2 escapes
 *         at iteration 1).
 *      d. The iteration count is deterministic and matches a
 *         hand-computed value for a specific point.
 *
 * What the Mandelbrot set is:
 *
 *   A set of complex numbers defined by a simple recurrence.
 *   For each c, iterate z = z^2 + c from z = 0. If the
 *   sequence stays bounded forever (|z| <= 2 always), then
 *   c is in the set. Otherwise, c is outside.
 *
 *   The boundary of the set is a fractal — infinitely
 *   detailed at every scale. The "escape time" (how many
 *   iterations before |z| exceeds 2) creates the familiar
 *   colorful images; the color represents how fast the
 *   sequence diverged.
 *
 *   The demo renders this in ASCII, which makes the structure
 *   visible without a graphics library.
 *
 * What this implementation does NOT do:
 *   - Color (ASCII only)
 *   - Arbitrary precision (uses double, so ~15-digit precision)
 *   - Zoom (fixed region [-2.5, 1.0] x [-1.0, 1.0])
 *   - Smooth coloring (the classic "escape time smoothing"
 *     algorithm)
 *   - Vectorized/SIMD computation
 *   Each is a real extension; the core algorithm is the
 *   iteration and the escape check.
 *
 * Usage:
 *   ./mandelbrot                render at default resolution (80x40)
 *   ./mandelbrot 120 40         render at 120x40
 *
 * Skills practiced:
 *   - Complex number arithmetic (from Day 29)
 *   - Iterative convergence detection
 *   - ASCII rendering of numeric data
 *   - Floating-point precision limits (deep zoom becomes
 *     inaccurate; the escape check uses |z|^2 to avoid sqrt)
 *   - The difference between "in the set" and "outside"
 *     (test cases distinguish them)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_ITER 256

/* Iterate z = z^2 + c, starting from z = 0, until |z|^2 > 4
 * or MAX_ITER iterations. Return the escape count (number of
 * iterations before escape), or MAX_ITER if it never escaped.
 *
 * |z|^2 > 4 is equivalent to |z| > 2 (the standard escape
 * radius). We compare squared magnitudes to avoid sqrt. */
static int escape_count(double cr, double ci)
{
    double zr = 0.0, zi = 0.0;
    for (int i = 0; i < MAX_ITER; i++)
    {
        double zr_sq = zr * zr;
        double zi_sq = zi * zi;
        if (zr_sq + zi_sq > 4.0)
            return i;

        /* z = z^2 + c: (zr + i*zi)^2 = (zr^2 - zi^2) + 2*zr*zi*i */
        double new_zr = zr_sq - zi_sq + cr;
        double new_zi = 2.0 * zr * zi + ci;
        zr = new_zr;
        zi = new_zi;
    }
    return MAX_ITER;
}

/* Map an escape count to an ASCII character. Points in the
 * set (MAX_ITER) get '#'. Points that escape quickly get
 * light characters; points that escape slowly get dense ones.
 *
 * The gradient: ' ' (fast escape) -> '.' -> ':' -> '*' -> '#'
 * (in the set). */
static char escape_char(int count)
{
    if (count == MAX_ITER) return '#';
    /* Escape counts cluster at the low end, so a linear
     * scale maps almost everything outside to ' '. A sqrt
     * scale spreads the low counts across the gradient. */
    int bucket = (int)(sqrt((double)count / MAX_ITER) * 5);
    static const char gradient[] = " .:+*";
    if (bucket >= 5) bucket = 4;
    return gradient[bucket];
}

/* Render the Mandelbrot set as ASCII.
 *
 * Region: x in [-2.5, 1.0], y in [-1.0, 1.0]. Larger y is
 * "up" in mathematical coordinates, so we invert the pixel
 * y-axis when mapping to complex coordinates. */
static void render(int width, int height)
{
    double x_min = -2.5, x_max = 1.0;
    double y_min = -1.0, y_max = 1.0;
    /* We need to account for aspect ratio: the region is 3.5
     * wide by 2.0 tall, so if the terminal is not ~1.75:1
     * aspect, characters get stretched. We use a "char cell
     * is half as tall as wide" correction so the rendering
     * looks roughly square. */
    
    double x_range = x_max - x_min;
    double y_range = y_max - y_min;
    
    
    /* If pixels are wider than tall, we skip drawing some
     * to keep the image proportional. Alternatively, we can
     * just accept the stretch. For a demo, accept the
     * stretch — simple is better. */

    for (int py = 0; py < height; py++)
    {
        double im = y_max - (double)py / height * y_range;
        for (int px = 0; px < width; px++)
        {
            double re = x_min + (double)px / width * x_range;
            int count = escape_count(re, im);
            putchar(escape_char(count));
        }
        putchar('\n');
    }
}    

/* ---------- self-tests ---------- */

static int failures = 0;

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
    if (!condition) failures++;
}

static void test_known_points(void)
{
    printf("Test 1: known points inside and outside the set\n");

    /* c = 0: z stays 0 forever. In the set. */
    check("c = 0 is in the set",
          escape_count(0.0, 0.0) == MAX_ITER);

    /* c = -1: z cycles 0 -> -1 -> 0 -> -1 -> ... In the set. */
    check("c = -1 is in the set",
          escape_count(-1.0, 0.0) == MAX_ITER);

    /* c = -0.5: z stays bounded. In the set. */
    check("c = -0.5 is in the set",
          escape_count(-0.5, 0.0) == MAX_ITER);

    /* c = 2: z = 2, 6, 38, ... escapes at iteration 2. */
    check("c = 2 escapes (outside set)",
          escape_count(2.0, 0.0) < MAX_ITER);

    /* c = 1 + i: z = 0, 1+i, 1+3i, ... escapes. */
    check("c = 1+i escapes",
          escape_count(1.0, 1.0) < MAX_ITER);

    /* c = 3: escapes. */
    check("c = 3 escapes",
          escape_count(3.0, 0.0) < MAX_ITER);

    printf("\n");
}

static void test_escape_radius(void)
{
    printf("Test 2: escape radius check\n");

    /* |c| > 2 implies escape. |3| = 3 > 2. */
      check("c = 3 (|c| > 2) escapes at iteration 1",
          escape_count(3.0, 0.0) == 1);

    /* |c| = 2: the boundary. Some points on the boundary
     * are in the set, some aren't (they're on the edge of
     * the period-2 bulb). c = -2: z = 0, -2, 2, 2, 2, ...
     * - wait, z = (-2)^2 - 2 = 2, then 2^2 - 2 = 2, then
     * it cycles at 2. |2|^2 = 4, not > 4. So -2 is IN
     * the set (at the boundary).
     *
     * Hmm, actually 2^2 - 2 = 2, so z stays at 2 forever.
     * |z| = 2, which is not > 2. So -2 doesn't escape. */
    check("c = -2 (|c| = 2, boundary) does not escape",
          escape_count(-2.0, 0.0) == MAX_ITER);

    /* c = 2: z = 0, 2, 2, 2, ... wait: z_1 = 0^2 + 2 = 2.
     * z_2 = 2^2 + 2 = 6. So it escapes on iteration 2. */
    check("c = 2 escapes at iteration 2",
          escape_count(2.0, 0.0) == 2);

    printf("\n");
}

static void test_iteration_count(void)
{
    printf("Test 3: specific iteration counts\n");

    /* c = 2: z = 0, 2, 6, 38, ... -- escapes at i=2 when z=6.
     * Wait, let's trace:
     *   i=0: z = 0, |z|^2 = 0 <= 4, no escape
     *   i=1: z = 0^2 + 2 = 2, |z|^2 = 4 <= 4, no escape
     *   i=2: z = 2^2 + 2 = 6, |z|^2 = 36 > 4, ESCAPE
     * So escape_count(2, 0) returns 2.
     */
    check("c = 2 escapes at iteration 2",
          escape_count(2.0, 0.0) == 2);

    /* c = 2.5: z = 0, 2.5, 8.75, ...
     *   i=0: z=0, |z|^2=0, no escape
     *   i=1: z=2.5, |z|^2=6.25 > 4, ESCAPE
     * escape_count(2.5, 0) returns 1. */
    check("c = 2.5 escapes at iteration 1",
          escape_count(2.5, 0.0) == 1);

    /* c = 3: z = 0, 3, 12, ...
     *   i=0: z=0, |z|^2=0, no escape
     *   i=1: z=3, |z|^2=9 > 4, ESCAPE
     * escape_count(3, 0) returns 1.
     * Wait, the README said 3 escapes "immediately" — that
     * was imprecise. Actually it escapes at iteration 1,
     * not 0, because we check AFTER computing z. */
    check("c = 3 escapes at iteration 1",
          escape_count(3.0, 0.0) == 1);

    printf("\n");
}

static void test_ascii_gradient(void)
{
    printf("Test 4: ASCII gradient mapping\n");

    check("count = MAX_ITER maps to '#'",
          escape_char(MAX_ITER) == '#');
    check("count = 0 maps to ' '",
          escape_char(0) == ' ');
    check("count = MAX_ITER/2 maps to '+' (sqrt scale)",
          escape_char(MAX_ITER / 2) == '+');

    printf("\n");
}

static int parse_dim(const char *arg, int lo, int hi, int *out)
{
    char *end;
    long v = strtol(arg, &end, 10);
    if (*end != '\0' || end == arg || v < lo || v > hi)
        return 0;
    *out = (int)v;
    return 1;
}

int main(int argc, char *argv[])
{
    int width = 80, height = 40;
    if (argc == 3)
    {
        if (!parse_dim(argv[1], 10, 300, &width) ||
            !parse_dim(argv[2], 10, 100, &height))
        {
            fprintf(stderr,
                "usage: %s [width 10-300 height 10-100]\n",
                argv[0]);
            return 1;
        }
    }
    else if (argc != 1)
    {
        fprintf(stderr,
            "usage: %s [width 10-300 height 10-100]\n",
            argv[0]);
        return 1;
    }



    printf("====================================\n");
    printf("            MANDELBROT              \n");
    printf("====================================\n\n");

    test_known_points();
    test_escape_radius();
    test_iteration_count();
    test_ascii_gradient();

    printf("Render (%dx%d):\n\n", width, height);
    render(width, height);

    if (failures > 0)
    {
        printf("\n%d test(s) FAILED.\n", failures);
        return 1;
    }
    printf("\nAll tests passed.\n");
    return 0;
}