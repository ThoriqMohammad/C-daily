/* julia_set.c
 *
 * Step order (what this program does):
 *
 *   1. Explain Julia sets: same iteration as the Mandelbrot
 *      set (z = z^2 + c), but with the roles swapped — c is
 *      a fixed complex constant, and z_0 (the starting value)
 *      varies across the plane.
 *   2. Implement the escape-time iteration (same as Day 97):
 *      iterate z = z^2 + c from z_0 = pixel coordinate;
 *      escape count is how many iterations before |z| > 2.
 *   3. Implement two classic Julia constants:
 *      a. c = -0.7 + 0.27015i  (the "Douady Rabbit" — a
 *         famous connected Julia set with three lobes).
 *      b. c = -0.8 + 0.156i    (a "Dendrite" — connected
 *         but with no interior).
 *      c. c = 0.285 + 0.01i    (a "Siegel disk" — contains
 *         a smooth region).
 *   4. Render ASCII by mapping escape count to characters
 *      (same gradient as Day 97).
 *   5. Verify:
 *      a. Points that are fixed points of the iteration
 *         are in the Julia set (escape_count = MAX_ITER).
 *      b. Points outside the escape radius escape quickly.
 *      c. Different c values produce different Julia sets
 *         (test on a known point).
 *   6. Bonus: show that for c = 0, the Julia set is the
 *      unit disk (|z| <= 1) — a clean testable case.
 *
 * The Mandelbrot vs Julia distinction:
 *
 *   Mandelbrot: for each c in the plane, iterate z = z^2 + c
 *   starting from z_0 = 0. If bounded, c is in the set.
 *   Fixed z_0, variable c.
 *
 *   Julia: for a fixed c, iterate z = z^2 + c from each z_0
 *   in the plane. If the orbit from z_0 is bounded, z_0 is
 *   in the Julia set for that c.
 *   Variable z_0, fixed c.
 *
 *   The Julia set is the boundary of the set of z_0 whose
 *   orbit stays bounded. It's a fractal, and its shape
 *   depends on c. For c on the Mandelbrot set boundary,
 *   the Julia set is connected; for c outside, it's a
 *   Cantor set (totally disconnected).
 *
 *   For c = 0: z = z^2. Any |z_0| < 1 converges to 0
 *   (bounded). |z_0| > 1 diverges. So the Julia set is
 *   the unit circle. This is a clean test case.
 *
 * What this implementation does NOT do:
 *   - Color (ASCII only)
 *   - Interactive c selection (hardcoded three constants)
 *   - Multi-iteration smoothing (just the raw escape count)
 *   - Arbitrary precision (double, ~15 digits)
 *   Each is a real extension; the core is the iteration
 *   and the escape check.
 *
 * Usage:
 *   ./julia_set                  default c = Douady Rabbit, 80x40
 *   ./julia_set 0                c = -0.7 + 0.27015i (Rabbit)
 *   ./julia_set 1                c = -0.8 + 0.156i (Dendrite)
 *   ./julia_set 2                c = 0.285 + 0.01i (Siegel disk)
 *   ./julia_set 3                c = 0 (unit disk)
 *   ./julia_set 0 120 40         size
 *
 * Skills practiced:
 *   - Complex iteration (z = z^2 + c)
 *   - Role-swap between Mandelbrot and Julia
 *   - Multiple test cases with different constants
 *   - Fixed-point analysis (c = 0 gives a clean Julia set)
 *   - ASCII rendering with gradient
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_ITER 256

/* Iterate z = z^2 + c starting from z_0 = (zr0 + zi0*i),
 * until |z|^2 > 4 or MAX_ITER iterations. Returns escape
 * count (or MAX_ITER if never escaped). */
static int julia_escape_count(double zr0, double zi0,
                              double cr, double ci)
{
    double zr = zr0, zi = zi0;

    for (int i = 0; i < MAX_ITER; i++)
    {
        double zr_sq = zr * zr;
        double zi_sq = zi * zi;
        if (zr_sq + zi_sq > 4.0)
            return i;

        double new_zr = zr_sq - zi_sq + cr;
        double new_zi = 2.0 * zr * zi + ci;
        zr = new_zr;
        zi = new_zi;
    }
    return MAX_ITER;
}

/* Map escape count to ASCII character. Same gradient as Day 97. */
static char escape_char(int count)
{
    if (count == MAX_ITER) return '#';
    int bucket = count * 5 / MAX_ITER;
    static const char gradient[] = " .:+*";
    if (bucket >= 5) bucket = 4;
    return gradient[bucket];
}

/* Render the Julia set for a given c over [-2, 2] x [-2, 2].
 * The Julia set for most c values is contained within |z| <= 2,
 * so this region covers the interesting part. */
static void render(double cr, double ci, int width, int height)
{
    double x_min = -2.0, x_max = 2.0;
    double y_min = -2.0, y_max = 2.0;
    double x_range = x_max - x_min;
    double y_range = y_max - y_min;

    for (int py = 0; py < height; py++)
    {
        double im = y_max - (double)py / height * y_range;
        for (int px = 0; px < width; px++)
        {
            double re = x_min + (double)px / width * x_range;
            int count = julia_escape_count(re, im, cr, ci);
            putchar(escape_char(count));
        }
        putchar('\n');
    }
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_unit_disk(void)
{
    printf("Test 1: c = 0 gives the unit disk\n");

    /* For c = 0, the iteration is z = z^2. Any |z_0| < 1 converges
     * to 0 (stays bounded). Any |z_0| > 1 diverges. So the
     * Julia set is the unit circle: points inside are in the
     * set, outside are not. */
    double cr = 0.0, ci = 0.0;

    /* Origin: z stays at 0. In set. */
    check("z_0 = 0 is in the Julia set for c = 0",
          julia_escape_count(0.0, 0.0, cr, ci) == MAX_ITER);

    /* z_0 = 0.5: z = 0.5, 0.25, 0.0625, ... converges to 0.
     * Wait: z_0 = 0.5, z_1 = 0.25, z_2 = 0.0625, ... yes,
     * all |z|^2 < 4. In set. */
    check("z_0 = 0.5 is in the Julia set for c = 0",
          julia_escape_count(0.5, 0.0, cr, ci) == MAX_ITER);

    /* z_0 = 0.9: z = 0.9, 0.81, 0.6561, ... -> 0 (in set). */
    check("z_0 = 0.9 is in the Julia set for c = 0",
          julia_escape_count(0.9, 0.0, cr, ci) == MAX_ITER);

    /* z_0 = 1.1: z = 1.1, 1.21, 1.4641, ... diverges. */
    check("z_0 = 1.1 escapes for c = 0",
          julia_escape_count(1.1, 0.0, cr, ci) < MAX_ITER);

    /* z_0 = 2.0: z = 2, 4, 16, ... escapes fast. */
    check("z_0 = 2.0 escapes for c = 0",
          julia_escape_count(2.0, 0.0, cr, ci) < MAX_ITER);

    /* z_0 = i (0, 1): z = i, -1, 1, 1, 1, ... Wait:
     *   z_0 = i, z_1 = i^2 = -1, z_2 = (-1)^2 = 1,
     *   z_3 = 1^2 = 1, z_4 = 1, ...
     * |z|^2 never exceeds 4 (max |z| = 1). In set. */
    check("z_0 = i is in the Julia set for c = 0",
          julia_escape_count(0.0, 1.0, cr, ci) == MAX_ITER);

    printf("\n");
}

static void test_rabbit(void)
{
    printf("Test 2: Douady Rabbit (c = -0.7 + 0.27015i)\n");

    double cr = -0.7, ci = 0.27015;

    /* The Rabbit is a connected Julia set. Points inside
     * (the "interior") don't escape; points outside escape. */

    /* z_0 = 0: iterate. For the Rabbit, 0 is a "preimage"
     * of the attracting cycle, so it stays bounded.
     *
     * Let's trace: z_0 = 0, z_1 = c = -0.7 + 0.27015i,
     * |z_1|^2 = 0.49 + 0.073 = 0.563 < 4. Continue. The
     * orbit eventually enters a 3-cycle (the Rabbit's
     * attracting cycle). It stays bounded. */
    check("z_0 = 0 is in the Rabbit",
          julia_escape_count(0.0, 0.0, cr, ci) == MAX_ITER);

    /* Far outside: z_0 = 3 escapes quickly. */
    check("z_0 = 3 escapes the Rabbit",
          julia_escape_count(3.0, 0.0, cr, ci) < MAX_ITER);

    /* z_0 = -3 (near the edge): should escape too. */
    check("z_0 = -3 escapes the Rabbit",
          julia_escape_count(-3.0, 0.0, cr, ci) < MAX_ITER);

    printf("\n");
}

static void test_different_c(void)
{
    printf("Test 3: different c values produce different Julia sets\n");

    /* For c = 0, z_0 = 0.9 is in the set (|z| < 1).
     * For c = -0.7 + 0.27015i, z_0 = 0.9 might be outside.
     * Test that the two c values give different results on at
     * least one point. This verifies the c parameter matters. */

    int r_c0 = julia_escape_count(0.9, 0.0, 0.0, 0.0);
    int r_rabbit = julia_escape_count(0.9, 0.0, -0.7, 0.27015);

    printf("  c = 0:       z_0 = 0.9 escape count = %d\n", r_c0);
    printf("  c = rabbit:  z_0 = 0.9 escape count = %d\n", r_rabbit);

    check("c = 0 and c = Rabbit give different results on z_0 = 0.9",
          r_c0 != r_rabbit);

    printf("\n");
}

static void test_escape_radius(void)
{
    printf("Test 4: escape radius check\n");

    /* With |z_0| > 2, the orbit must escape regardless of c
     * (for |c| within the set's range). Test a few. */
    check("z_0 = 3 escapes",
          julia_escape_count(3.0, 0.0, -0.7, 0.27015) < MAX_ITER);
    check("z_0 = -3 escapes",
          julia_escape_count(-3.0, 0.0, -0.7, 0.27015) < MAX_ITER);
    check("z_0 = 3i escapes",
          julia_escape_count(0.0, 3.0, -0.7, 0.27015) < MAX_ITER);

    printf("\n");
}

int main(int argc, char *argv[])
{
    /* Which Julia set to render. */
    static const struct {
        const char *name;
        double cr, ci;
    } sets[] = {
        { "-0.7 + 0.27015i (Douady Rabbit)", -0.7, 0.27015 },
        { "-0.8 + 0.156i   (Dendrite)",      -0.8, 0.156   },
        { "0.285 + 0.01i  (Siegel disk)",     0.285, 0.01 },
        { "0              (unit disk)",       0.0, 0.0     },
    };
    int num_sets = (int)(sizeof(sets) / sizeof(sets[0]));

    int which = 0;
    int width = 80, height = 40;

    if (argc >= 2) which = atoi(argv[1]);
    if (which < 0 || which >= num_sets) which = 0;
    if (argc >= 4)
    {
        width = atoi(argv[2]);
        height = atoi(argv[3]);
        if (width < 10 || width > 300) width = 80;
        if (height < 10 || height > 100) height = 40;
    }

    printf("====================================\n");
    printf("             JULIA SET              \n");
    printf("====================================\n\n");

    test_unit_disk();
    test_rabbit();
    test_different_c();
    test_escape_radius();

    printf("Rendering c = %s (%dx%d):\n\n", sets[which].name, width, height);
    render(sets[which].cr, sets[which].ci, width, height);

    printf("\nAll tests complete.\n");
    return 0;
}
