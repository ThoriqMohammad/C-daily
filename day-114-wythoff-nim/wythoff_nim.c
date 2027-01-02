/* wythoff_nim.c
 *
 * Wythoff's game: two piles. A move removes any positive
 * number from one pile, or the same positive number from
 * both. Last move wins.
 *
 * Step order:
 *   1. Losing positions are (floor(k*phi), floor(k*phi^2))
 *      and swapped, where phi = (1+sqrt(5))/2.
 *   2. Compute floor(k*phi) without floating point error
 *      using the complementary Beatty sequences.
 *   3. From a winning position, find the move to a losing one.
 *   4. Self-tests verify the closed form and the move rule.
 *
 * Skills: game theory, Beatty sequences, integer sqrt,
 *        move search, self-tests.
 */

#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* floor(k * phi) using integer arithmetic:
 * phi = (1 + sqrt(5))/2, so floor(k*phi) = (k + floor(k*sqrt(5)))/2
 * only when k + floor(k*sqrt(5)) is even; otherwise adjust. */
static long beatty_phi(long k)
{
    if (k <= 0) return 0;
    long s = (long)sqrt(5.0 * (double)k * (double)k);
    while ((s + 1) * (s + 1) <= 5 * k * k) s++;
    while (s * s > 5 * k * k) s--;
    long v = k + s;
    if (v % 2 == 0) return v / 2;
    return (v - 1) / 2;
}

static long beatty_phi2(long k)
{
    return beatty_phi(k) + k;
}

static int is_losing(long a, long b)
{
    if (a > b) { long t = a; a = b; b = t; }
    long d = b - a;
    if (d == 0) return a == 0;
    return beatty_phi(d) == a;
}

/* Find a move from (a,b) to a losing position.
 * Returns 1 if found (na, nb set), 0 if already losing. */
static int winning_move(long a, long b, long *na, long *nb)
{
    if (is_losing(a, b)) return 0;
    long x = a < b ? a : b;
    long y = a < b ? b : a;

    /* Try removing from the larger pile to reach a losing pair. */
    long d = y - x;
    if (d > 0) {
        long lx = beatty_phi(d), ly = beatty_phi2(d);
        if (ly < y && (lx == x || ly == x)) {
            if (lx == x) { *na = x; *nb = ly; return 1; }
            if (ly == x) { *na = x; *nb = lx; return 1; }
        }
    }
    /* Try removing from both by same amount. */
    for (long k = 1; k <= x; k++) {
        long p = x - k, q = y - k;
        if (is_losing(p, q)) { *na = p; *nb = q; return 1; }
    }
    /* Try reducing the smaller pile (keep larger fixed). */
    for (long k = x; k >= 0; k--) {
        if (is_losing(k, y)) { *na = k; *nb = y; return 1; }
    }
    /* Try reducing the larger pile (keep smaller fixed). */
    for (long k = y - 1; k >= 0; k--) {
        if (is_losing(x, k)) { *na = x; *nb = k; return 1; }
    }
    return 0;
}

static int tests_run = 0, tests_failed = 0;
static void check(int cond, const char *name)
{
    tests_run++;
    if (cond) printf("ok   %s\n", name);
    else { printf("FAIL %s\n", name); tests_failed++; }
}

static void self_tests(void)
{
    /* 1. phi floor values: k=1..5 */
    check(beatty_phi(1) == 1, "floor(1*phi)=1");
    check(beatty_phi(2) == 3, "floor(2*phi)=3");
    check(beatty_phi(3) == 4, "floor(3*phi)=4");
    check(beatty_phi(4) == 6, "floor(4*phi)=6");
    check(beatty_phi(5) == 8, "floor(5*phi)=8");

    /* 2. phi^2 values */
    check(beatty_phi2(1) == 2, "floor(1*phi^2)=2");
    check(beatty_phi2(2) == 5, "floor(2*phi^2)=5");
    check(beatty_phi2(3) == 7, "floor(3*phi^2)=7");

    /* 3. known losing pairs */
    check(is_losing(1, 2), "(1,2) losing");
    check(is_losing(3, 5), "(3,5) losing");
    check(is_losing(4, 7), "(4,7) losing");
    check(is_losing(6, 10), "(6,10) losing");
    check(is_losing(2, 1), "(2,1) swapped losing");
    check(!is_losing(1, 1), "(1,1) winning");
    check(!is_losing(2, 2), "(2,2) winning");
    check(!is_losing(1, 3), "(1,3) winning");

    /* 4. winning move from (1,3) reaches losing */
    long na, nb;
    check(winning_move(1, 3, &na, &nb) == 1, "winning move from (1,3)");
    check(is_losing(na, nb), "move from (1,3) lands on losing");

    /* 5. winning move from (2,2): equal removal to (0,0) */
    check(winning_move(2, 2, &na, &nb) == 1, "winning move from (2,2)");
    check(na == 0 && nb == 0, "(2,2) -> (0,0)");

    /* 6. (0,0) is losing, no move */
    check(is_losing(0, 0), "(0,0) losing");
    check(winning_move(0, 0, &na, &nb) == 0, "no move from (0,0)");
}

static int parse_long(const char *s, long *out)
{
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v < 0 || v > 1000000) return 0;
    *out = v;
    return 1;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s            (run self-tests)\n"
            "       %s a b        (find winning move from piles a,b)\n",
            prog, prog);
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        self_tests();
        printf("%d tests, %d failed\n", tests_run, tests_failed);
        return tests_failed ? 1 : 0;
    }
    if (argc != 3) { usage(argv[0]); return 1; }
    long a, b;
    if (!parse_long(argv[1], &a) || !parse_long(argv[2], &b)) {
        usage(argv[0]); return 1;
    }
    if (is_losing(a, b)) {
        printf("(%ld,%ld) is a losing position\n", a, b);
        return 0;
    }
    long na, nb;
    if (winning_move(a, b, &na, &nb)) {
        printf("(%ld,%ld) -> (%ld,%ld)\n", a, b, na, nb);
    } else {
        printf("no winning move found (bug)\n");
        return 1;
    }
    return 0;
}
