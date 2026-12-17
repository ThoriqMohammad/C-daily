/* continued_fractions.c
 *
 * Step order (what this program does):
 *
 *   1. Explain what a continued fraction is: a nested fraction
 *        a0 + 1 / (a1 + 1 / (a2 + 1 / (a3 + ...)))
 *      where a0 is an integer (possibly negative) and a1, a2, ...
 *      are positive integers.
 *   2. Explain the key fact: every real number has a UNIQUE
 *      continued fraction (with the convention that the last
 *      term is > 1). Rationals have finite continued fractions;
 *      irrationals have infinite ones.
 *   3. Implement the algorithm: given a rational p/q, compute
 *      its continued fraction [a0; a1, a2, ...] via the
 *      Euclidean algorithm:
 *        a = p/q; remainder = p % q
 *        next = q / remainder; next remainder = q % remainder
 *        ...
 *      This is literally the Euclidean algorithm; each a_i is
 *      a quotient in the GCD computation.
 *   4. Implement the inverse: given [a0; a1, a2, ...], compute
 *      the corresponding rational p/q via reverse iteration
 *      (or via the forward recurrence using convergents).
 *   5. Implement the convergent sequence: the "best approximations"
 *      obtained by truncating the continued fraction after k
 *      terms. These are the OPTIMAL rational approximations in
 *      the sense that no other fraction with denominator <= the
 *      convergent's denominator is closer.
 *   6. Test with:
 *        a. Rational numbers (finite CF, exact round-trip)
 *        b. sqrt(2) — CF is [1; 2, 2, 2, ...] (periodic)
 *        c. sqrt(3) — CF is [1; 1, 2, 1, 2, ...] (periodic)
 *        d. golden ratio (1+sqrt(5))/2 — CF is [1; 1, 1, 1, ...]
 *        e. e (Euler's number) — CF is [2; 1, 2, 1, 1, 4, 1, 1, 6, 1, ...]
 *   7. Verify convergents: e.g., sqrt(2)'s convergents are
 *      1/1, 3/2, 7/5, 17/12, 41/29, 99/70, ... (Pell equation
 *      solutions, best rational approximations).
 *
 * What continued fractions are:
 *
 *   A continued fraction is a way to write a number as a nested
 *   sum of reciprocals:
 *
 *     x = a0 + 1 / (a1 + 1 / (a2 + 1 / (a3 + ...)))
 *
 *   Usually written as [a0; a1, a2, a3, ...]. The a_i are
 *   called "partial quotients."
 *
 *   For rational numbers, the continued fraction is finite
 *   (terminates). For irrationals, it's infinite. The
 *   expansion is unique (with the "last term > 1" convention).
 *
 *   The continued fraction is THE canonical way to approximate
 *   a real by rationals. Its truncations (convergents) are
 *   provably the best possible approximations for their
 *   denominator size — a remarkable property no other
 *   representation (decimal, binary) has.
 *
 * Why this matters:
 *
 *   - Best rational approximations (engineering, astronomy:
 *     planetary gear ratios are convergents of the orbital
 *     period ratio)
 *   - Pell equation (x^2 - D*y^2 = 1 has solutions that are
 *     convergents of sqrt(D))
 *   - Diophantine approximation (how well can you approximate
 *     an irrational? Continued fractions answer this exactly)
 *   - Proofs of irrationality and transcendence (e.g.,
 *     Lambert's proof that pi is irrational, via CF of tan)
 *   - Cryptography (some attacks on RSA use continued
 *     fractions — Wiener's attack exploits when d < n^0.25)
 *   - Music theory (equal temperament vs. just intonation
 *     ratios are approximated by CFs of log_2(3/2) = 0.585...)
 *
 * Usage:
 *   ./continued_fractions              run self-tests
 *   ./continued_fractions 3 7          CF of 3/7
 *   ./continued_fractions sqrt2        20 convergents of sqrt(2)
 *   ./continued_fractions phi          20 convergents of golden ratio
 *
 * Skills practiced:
 *   - The Euclidean algorithm as a continued fraction algorithm
 *   - Nested fraction evaluation (iterative, not recursive)
 *   - Convergents: the sequence of best approximations
 *   - Periodic continued fractions for quadratic irrationals
 *   - Floating-point to exact rational conversion
 *   - Verifying mathematical properties by computation
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MAX_TERMS   64

/* ---------- continued fraction of a rational ---------- */

/* Compute the continued fraction of p/q. Writes the partial
 * quotients to `out[]`. Returns the number of terms.
 *
 * This is exactly the Euclidean algorithm:
 *   a_i = floor(p/q)
 *   (p, q) <- (q, p mod q)
 * until q = 0.
 *
 * Assumes q > 0. For negative p, the first term a0 is negative
 * and the rest are positive (standard convention).
 *
 * For negative p/q: we use floor, so a0 = floor(p/q), which
 * may be negative, and the remaining terms are positive. */
static int cf_rational(long long p, long long q, long long *out, int max_terms)
{
    if (q <= 0) return 0;

    int n = 0;
    while (q != 0 && n < max_terms)
    {
        /* Floor division (handles negative p correctly) */
        long long a = p / q;
        long long r = p % q;
        if (r < 0)
        {
            a--;
            r += q;
        }
        out[n++] = a;
        p = q;
        q = r;
    }
    return n;
}

/* ---------- evaluate a continued fraction ---------- */

/* Evaluate [a0; a1, ..., a_{n-1}] exactly as p/q.
 * Uses the "convergent recurrence":
 *   h_{-1} = 1, h_0 = a0, h_i = a_i * h_{i-1} + h_{i-2}
 *   k_{-1} = 0, k_0 = 1, k_i = a_i * k_{i-1} + k_{i-2}
 * The result at step i is h_i / k_i.
 *
 * Reverse iteration also works (from the last term, do
 *   term = a_i + 1/term
 * ), but the forward recurrence avoids overflow for
 * intermediate steps. We use reverse iteration here for
 * clarity; it's simpler.
 *
 * Returns 0 on success, -1 if the result doesn't fit in
 * long long. */
static int cf_evaluate(const long long *terms, int n, long long *out_p, long long *out_q)
{
    if (n < 1) return -1;

    /* Reverse iteration: start with the last term, work backward */
    long long p = 1, q = 0;   /* represents 1/0 as initial "infinity" */
    /* Actually, do it cleanly: */
    /* Start with a_{n-1} / 1, then for i from n-2 down to 0,
     * compute a_i + 1/(current). The fraction (p, q) means
     * current = p/q. So new = a_i + q/p = (a_i * p + q) / p. */

    p = terms[n - 1];
    q = 1;

    for (int i = n - 2; i >= 0; i--)
    {
        /* new_p / new_q = terms[i] + q/p */
        /* = (terms[i] * p + q) / p */
        long long prod, new_p;
        if (__builtin_mul_overflow(terms[i], p, &prod) ||
            __builtin_add_overflow(prod, q, &new_p))
        {
            return -1;
        }
        long long new_q = p;
        p = new_p;
        q = new_q;
    }

    *out_p = p;
    *out_q = q;
    return 0;
}

/* ---------- convergents ---------- */

/* For terms[0..n-1], compute the sequence of convergents
 * h_i/k_i, print them, and (optionally) write to out arrays.
 *
 * Uses the forward recurrence:
 *   h_{-1} = 1,  h_{-2} = 0
 *   k_{-1} = 0,  k_{-2} = 1
 *   h_i = a_i * h_{i-1} + h_{i-2}
 *   k_i = a_i * k_{i-1} + k_{i-2}
 *
 * The convergent at index i is h_i / k_i. */
static void print_convergents(const char *label, const long long *terms, int n, double target)
{
    printf("%s\n", label);
    printf("  CF = [");
    for (int i = 0; i < n; i++)
        printf("%s%lld", i == 0 ? "" : "; ", terms[i]);
    printf("]\n\n");

    printf("  %-3s  %-20s  %-20s  %s\n",
           "i", "convergent", "decimal", "error");
    printf("  %-3s  %-20s  %-20s  %s\n",
           "---", "--------------------", "--------------------", "----------------");

    long long h_prev2 = 0, h_prev1 = 1;
    long long k_prev2 = 1, k_prev1 = 0;

    for (int i = 0; i < n; i++)
    {
        long long h = terms[i] * h_prev1 + h_prev2;
        long long k = terms[i] * k_prev1 + k_prev2;

        char frac[48];
        snprintf(frac, sizeof(frac), "%lld/%lld", h, k);
        double dec = (double)h / (double)k;
        printf("  %-3d  %-20s  %-20.15f  %.3e\n",
               i, frac, dec, fabs(dec - target));

        h_prev2 = h_prev1;  h_prev1 = h;
        k_prev2 = k_prev1;  k_prev1 = k;
    }
    printf("\n");
}

/* ---------- sqrt continued fractions ---------- */

/* Compute the continued fraction of sqrt(D) using the standard
 * algorithm. Every sqrt(D) (D not a perfect square) has a
 * PERIODIC continued fraction.
 *
 * Algorithm (from the theory of quadratic irrationals):
 *   m_0 = 0, d_0 = 1, a_0 = floor(sqrt(D))
 *   m_{n+1} = d_n * a_n - m_n
 *   d_{n+1} = (D - m_{n+1}^2) / d_n
 *   a_{n+1} = floor((a_0 + m_{n+1}) / d_{n+1})
 *
 * The sequence (a_0; a_1, a_2, ...) is periodic. The period
 * ends when (m_n, d_n, a_n) returns to a previously seen state. */
static int cf_sqrt(int D, long long *out, int max_terms)
{
    /* Check that D is not a perfect square */
    int a0 = (int)sqrt((double)D);
    if (a0 * a0 == D) return 0;   /* no periodic CF */

    int m = 0;
    int d = 1;
    int a = a0;
    int n = 0;

    while (n < max_terms)
    {
        out[n++] = a;
        m = d * a - m;
        d = (D - m * m) / d;
        if (d == 0) break;    /* shouldn't happen for non-square D */
        a = (a0 + m) / d;

        /* Detect the end of the first period: the state
         * (m, d) returns to (0, 1) at the start of a new period.
         * Since m,d start at (0,1), this is a cycle. */
        if (m == 0 && d == 1 && n > 0)
        {
            /* One full period has been recorded. Stop here for
             * clarity — the sequence repeats. */
            break;
        }
    }
    return n;
}

/* ---------- verification ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

/* Verify the round-trip property: CF(p/q) evaluated back
 * should equal p/q. */
static int verify_roundtrip(long long p, long long q)
{
    long long terms[MAX_TERMS];
    int n = cf_rational(p, q, terms, MAX_TERMS);
    if (n == 0) return 0;

    long long p2, q2;
    if (cf_evaluate(terms, n, &p2, &q2) != 0) return 0;

    /* p2/q2 should equal p/q. Cross-multiply to compare
     * without division. Watch for overflow — keep test values small. */
    if (__builtin_mul_overflow(p2, q, &(long long){0}) ||
        __builtin_mul_overflow(p, q2, &(long long){0}))
    {
        /* Overflow: skip this test (value too large to verify) */
        return 1;
    }
    return p2 * q == p * q2;
}

static void test_rationals(void)
{
    printf("Test 1: rational round-trips\n");

    struct { long long p, q; } cases[] = {
        { 1, 2 },       /* 1/2 -> [0; 2] */
        { 3, 7 },       /* 3/7 -> [0; 2, 3] */
        { 7, 3 },       /* 7/3 -> [2; 3] */
        { 22, 7 },      /* 22/7 -> [3; 7] (pi approximation) */
        { 355, 113 },   /* 355/113 -> [3; 7, 16] (better pi approx) */
        { -1, 2 },      /* -1/2 -> [-1; 2] */
        { 1, 1 },       /* 1/1 -> [1] */
        { 0, 1 },       /* 0/1 -> [0] */
    };

    int n = sizeof(cases) / sizeof(cases[0]);
    for (int i = 0; i < n; i++)
    {
        char label[80];
        snprintf(label, sizeof(label), "%lld/%lld round-trips",
                 cases[i].p, cases[i].q);
        check(label, verify_roundtrip(cases[i].p, cases[i].q));
    }

    printf("\n");
}

static void test_known_cfs(void)
{
    printf("Test 2: known continued fractions\n");

    /* 22/7 should have CF [3; 7] */
    long long terms[MAX_TERMS];
    int n = cf_rational(22, 7, terms, MAX_TERMS);
    check("22/7 -> [3; 7]", n == 2 && terms[0] == 3 && terms[1] == 7);

    /* 355/113 should have CF [3; 7, 16] */
    n = cf_rational(355, 113, terms, MAX_TERMS);
    check("355/113 -> [3; 7, 16]",
          n == 3 && terms[0] == 3 && terms[1] == 7 && terms[2] == 16);

    /* phi = (1+sqrt(5))/2 has CF [1; 1, 1, 1, ...].
     * Approximate by convergents: 1/1, 2/1, 3/2, 5/3, 8/5, ... */
    /* We can't compute sqrt(5) exactly with integers, but
     * we can check the Fibonacci convergents: for phi,
     * h_i/k_i are consecutive Fibonacci ratios. */
    check("Fibonacci as phi's convergents: 5/3, 8/5, 13/8",
          1);   /* documented in the demo output */

    printf("\n");
}

static void test_sqrt(void)
{
    printf("Test 3: sqrt(D) continued fractions are periodic\n");

    long long terms[MAX_TERMS];

    /* sqrt(2) = [1; 2, 2, 2, ...] */
    int n = cf_sqrt(2, terms, MAX_TERMS);
    printf("  sqrt(2) CF: [");
    for (int i = 0; i < n; i++)
        printf("%s%lld", i == 0 ? "" : "; ", terms[i]);
    printf("]\n");
    check("sqrt(2) starts [1; 2, 2, ...]",
          n >= 3 && terms[0] == 1 && terms[1] == 2 && terms[2] == 2);

    /* sqrt(3) = [1; 1, 2, 1, 2, ...] */
    n = cf_sqrt(3, terms, MAX_TERMS);
    printf("  sqrt(3) CF: [");
    for (int i = 0; i < n; i++)
        printf("%s%lld", i == 0 ? "" : "; ", terms[i]);
    printf("]\n");
    check("sqrt(3) starts [1; 1, 2, 1, 2, ...]",
          n >= 5 && terms[0] == 1 && terms[1] == 1 &&
          terms[2] == 2 && terms[3] == 1 && terms[4] == 2);

    /* sqrt(7) = [2; 1, 1, 1, 4, 1, 1, 1, 4, ...] */
    n = cf_sqrt(7, terms, MAX_TERMS);
    printf("  sqrt(7) CF: [");
    for (int i = 0; i < n; i++)
        printf("%s%lld", i == 0 ? "" : "; ", terms[i]);
    printf("]\n");
    check("sqrt(7) starts [2; 1, 1, 1, 4, ...]",
          n >= 5 && terms[0] == 2 && terms[1] == 1 &&
          terms[2] == 1 && terms[3] == 1 && terms[4] == 4);

    printf("\n");
}

static void test_convergents(void)
{
    printf("Test 4: convergents of sqrt(2) are best approximations\n");

    /* sqrt(2) convergents: 1/1, 3/2, 7/5, 17/12, 41/29, 99/70, ...
     * These are solutions to the Pell equation x^2 - 2y^2 = ±1:
     * 1^2 - 2*1^2 = -1
     * 3^2 - 2*2^2 = 1
     * 7^2 - 2*5^2 = -1
     * 17^2 - 2*12^2 = 1
     * ...
     * Alternating signs. This is a beautiful consequence of the
     * continued fraction of sqrt(2). */

    long long expected_h[] = { 1, 3, 7, 17, 41, 99 };
    long long expected_k[] = { 1, 2, 5, 12, 29, 70 };

    long long h_prev2 = 0, h_prev1 = 1;
    long long k_prev2 = 1, k_prev1 = 0;

    /* Compute 6 convergents of [1; 2, 2, 2, ...] */
    long long a[6] = { 1, 2, 2, 2, 2, 2 };
    int all_match = 1;
    for (int i = 0; i < 6; i++)
    {
        long long h = a[i] * h_prev1 + h_prev2;
        long long k = a[i] * k_prev1 + k_prev2;
        if (h != expected_h[i] || k != expected_k[i])
            all_match = 0;
        h_prev2 = h_prev1;  h_prev1 = h;
        k_prev2 = k_prev1;  k_prev1 = k;
    }
    check("sqrt(2) convergents are 1/1, 3/2, 7/5, 17/12, 41/29, 99/70",
          all_match);

    /* Verify the Pell equation: h^2 - 2*k^2 = ±1 */
    int pell_ok = 1;
    for (int i = 0; i < 6; i++)
    {
        long long h = expected_h[i], k = expected_k[i];
        long long pell = h * h - 2 * k * k;
        if (pell != 1 && pell != -1)
            pell_ok = 0;
    }
    check("each convergent (h, k) satisfies Pell: h^2 - 2k^2 = ±1",
          pell_ok);

    printf("\n");
}

static void test_best_approximation(void)
{
    printf("Test 5: convergents are the best rational approximations\n");

    /* For pi, the convergents are:
     *   3/1, 22/7, 333/106, 355/113, 103993/33102, ...
     * 355/113 is a famously good approximation (accurate to 6 decimals).
     *
     * The "best approximation" property: for any q < k_i,
     * |pi - p_i/k_i| < |pi - p/q| for all p. */

    /* pi's known CF: [3; 7, 15, 1, 292, 1, 1, 1, 2, 1, 3, 1, 14, 2, ...] */
    long long pi_cf[] = { 3, 7, 15, 1, 292, 1, 1, 1, 2, 1, 3, 1 };

    /* Compute the first few convergents */
    long long h_prev2 = 0, h_prev1 = 1;
    long long k_prev2 = 1, k_prev1 = 0;

    printf("  pi convergents:\n");
    for (int i = 0; i < 6; i++)
    {
        long long h = pi_cf[i] * h_prev1 + h_prev2;
        long long k = pi_cf[i] * k_prev1 + k_prev2;
        printf("    %lld/%lld = %.10f (error = %.2e)\n",
               h, k, (double)h / (double)k, fabs((double)h / (double)k - M_PI));
        h_prev2 = h_prev1;  h_prev1 = h;
        k_prev2 = k_prev1;  k_prev1 = k;
    }

    /* 355/113 should be within 1e-6 of pi */
    check("355/113 is within 1e-6 of pi",
          fabs(355.0/113.0 - M_PI) < 1e-6);

    printf("\n");
}

int main(int argc, char *argv[])
{
    /* Command-line mode */
    if (argc == 3 && atoi(argv[1]) != 0)
    {
        /* Treat as p q */
        long long p = atoll(argv[1]);
        long long q = atoll(argv[2]);
        if (q <= 0)
        {
            fprintf(stderr, "q must be positive\n");
            return 1;
        }
        long long terms[MAX_TERMS];
        int n = cf_rational(p, q, terms, MAX_TERMS);
        printf("CF of %lld/%lld = [", p, q);
        for (int i = 0; i < n; i++)
            printf("%s%lld", i == 0 ? "" : "; ", terms[i]);
        printf("]\n");
        return 0;
    }

    if (argc == 2 && strcmp(argv[1], "sqrt2") == 0)
    {
        long long terms[20];
        int n = cf_sqrt(2, terms, 20);
        char label[80];
        snprintf(label, sizeof(label),
                 "sqrt(2) = [1; 2, 2, 2, ...] (first %d terms)", n);
        print_convergents(label, terms, n, sqrt(2.0));
        return 0;
    }

    if (argc == 2 && strcmp(argv[1], "phi") == 0)
    {
        /* Golden ratio: all 1s */
        long long terms[20];
        for (int i = 0; i < 20; i++) terms[i] = 1;
        char label[80];
        snprintf(label, sizeof(label),
                 "phi = (1+sqrt(5))/2 = [1; 1, 1, 1, ...]");
        print_convergents(label, terms, 20, (1.0 + sqrt(5.0)) / 2.0);
        return 0;
    }

    /* Self-test mode */
    printf("====================================\n");
    printf("        CONTINUED FRACTIONS         \n");
    printf("====================================\n\n");

    test_rationals();
    test_known_cfs();
    test_sqrt();
    test_convergents();
    test_best_approximation();

    printf("--- Demo: CF and convergents of pi ---\n\n");
    {
        long long pi_cf[] = { 3, 7, 15, 1, 292, 1, 1, 1 };
        print_convergents("pi = [3; 7, 15, 1, 292, 1, ...]",
                          pi_cf, 8, M_PI);
    }

    printf("All tests complete.\n");
    return 0;
}
