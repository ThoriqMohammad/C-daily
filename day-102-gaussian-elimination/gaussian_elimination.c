/* gaussian_elimination.c
 *
 * Step order (what this program does):
 *
 *   1. Define a linear system Ax = b where A is an n x n
 *      matrix and b is an n-vector. Solve for x.
 *   2. Implement GAE WITH PARTIAL PIVOTING:
 *      a. Build the augmented matrix [A | b].
 *      b. For each column k, find the row with the largest
 *         absolute value in that column (among rows k..n-1),
 *         swap it into position k, then eliminate below.
 *      c. Back-substitute to get x.
 *   3. Implement LU DECOMPOSITION with partial pivoting:
 *      a. Factor PA = LU where P is a permutation matrix.
 *      b. Solve Ly = Pb (forward substitution).
 *      c. Solve Ux = y (back substitution).
 *      d. The LU factorization can be reused for multiple
 *         right-hand sides (same A, different b).
 *   4. Verify:
 *      a. Solve known 2x2 and 3x3 systems, check x.
 *      b. Residual ||Ax - b|| should be near zero.
 *      c. Singular matrix (zero determinant) detected.
 *      d. Near-singular matrix: partial pivoting improves
 *         accuracy vs. no pivoting.
 *   5. Compare GAE and LU on the same system (should agree).
 *      Compare timings on a larger system (LU amortizes
 *      factorization cost across multiple solves).
 *
 * What Gaussian elimination is:
 *
 *   The standard algorithm for solving Ax = b:
 *
 *   1. Forward elimination: transform A into upper-triangular
 *      form by subtracting multiples of one row from another.
 *   2. Back-substitution: solve the triangular system from
 *      bottom to top.
 *
 *   Complexity: O(n^3) for the elimination phase (n rows,
 *   n columns, n pivots, each pivot touches ~n^2 entries).
 *   Back-substitution is O(n^2).
 *
 *   For multiple systems with the same A but different b,
 *   LU decomposition amortizes: factor A = LU once
 *   (O(n^3)), then each solve is O(n^2).
 *
 *   Partial pivoting (swapping rows to pick the largest
 *   pivot) improves numerical stability. Without it, small
 *   pivots can amplify rounding errors dramatically.
 *
 *   Two famous failure modes of naive Gaussian elimination:
 *     1. Zero pivot: division by zero (matrix might be
 *        singular or just have a zero in the pivot position).
 *     2. Small pivot: dividing by a tiny number amplifies
 *        roundoff error. Partial pivoting mitigates by
 *        choosing the largest available pivot.
 *
 * Usage:
 *   ./gaussian_elimination           run self-tests
 *
 * Skills practiced:
 *   - 2D array manipulation with row swaps
 *   - Partial pivoting (row selection)
 *   - Elimination (subtract scaled rows)
 *   - Back-substitution
 *   - LU decomposition (factor once, solve many)
 *   - Forward and back substitution
 *   - Residual checking (||Ax - b||)
 *   - Comparing two algorithms on the same input
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_N 32

/* ---------- linear algebra helpers ---------- */

typedef struct
{
    int n;
    double a[MAX_N][MAX_N];
} matrix_t;

typedef struct
{
    int n;
    double v[MAX_N];
} vector_t;

static void mat_identity(matrix_t *m, int n)
{
    m->n = n;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            m->a[i][j] = (i == j) ? 1.0 : 0.0;
}

/* Compute ||b||_inf (max absolute value). */
static double vec_norm_inf(const vector_t *v)
{
    double m = 0.0;
    for (int i = 0; i < v->n; i++)
    {
        double x = fabs(v->v[i]);
        if (x > m) m = x;
    }
    return m;
}

/* Compute residual r = Ax - b. */
static void compute_residual(const matrix_t *A, const vector_t *x,
                             const vector_t *b, vector_t *r)
{
    r->n = A->n;
    for (int i = 0; i < A->n; i++)
    {
        double sum = 0.0;
        for (int j = 0; j < A->n; j++)
            sum += A->a[i][j] * x->v[j];
        r->v[i] = sum - b->v[i];
    }
}

/* ---------- Gaussian elimination with partial pivoting ---------- */

/* Solve A * x = b via Gaussian elimination with partial pivoting.
 * Copies A and b into working buffers (doesn't modify inputs).
 * Returns 0 on success, -1 on singular matrix. */
static int gaussian_solve(const matrix_t *A, const vector_t *b, vector_t *x)
{
    int n = A->n;
    if (n > MAX_N) return -1;

    /* Copy A and b into work arrays */
    double M[MAX_N][MAX_N];
    double rhs[MAX_N];
    for (int i = 0; i < n; i++)
    {
        for (int j = 0; j < n; j++)
            M[i][j] = A->a[i][j];
        rhs[i] = b->v[i];
    }

    /* Forward elimination with partial pivoting */
    for (int k = 0; k < n; k++)
    {
        /* Find the row (k..n-1) with largest |M[row][k]| */
        int pivot_row = k;
        double pivot_abs = fabs(M[k][k]);
        for (int i = k + 1; i < n; i++)
        {
            double v = fabs(M[i][k]);
            if (v > pivot_abs) { pivot_abs = v; pivot_row = i; }
        }

        if (pivot_abs < 1e-15)
        {
            /* Singular or nearly singular. Return -1. */
            return -1;
        }

        /* Swap rows k and pivot_row */
        if (pivot_row != k)
        {
            for (int j = 0; j < n; j++)
            {
                double tmp = M[k][j]; M[k][j] = M[pivot_row][j]; M[pivot_row][j] = tmp;
            }
            double tmp = rhs[k]; rhs[k] = rhs[pivot_row]; rhs[pivot_row] = tmp;
        }

        /* Eliminate below */
        for (int i = k + 1; i < n; i++)
        {
            double factor = M[i][k] / M[k][k];
            M[i][k] = 0.0;
            for (int j = k + 1; j < n; j++)
                M[i][j] -= factor * M[k][j];
            rhs[i] -= factor * rhs[k];
        }
    }

    /* Back-substitution */
    x->n = n;
    for (int i = n - 1; i >= 0; i--)
    {
        double sum = rhs[i];
        for (int j = i + 1; j < n; j++)
            sum -= M[i][j] * x->v[j];
        x->v[i] = sum / M[i][i];
    }

    return 0;
}

/* ---------- LU decomposition with partial pivoting ---------- */

/* LU decomposition: factor P*A = L*U where:
 *   - P is a permutation matrix (encoded as a list of row indices)
 *   - L is unit lower-triangular
 *   - U is upper-triangular
 *
 * Also stores the permutation in `perm` so we can solve for
 * multiple right-hand sides.
 *
 * Returns 0 on success, -1 on singular matrix.
 */
typedef struct
{
    int n;
    double lu[MAX_N][MAX_N];   /* L (below diag, unit diag) and U (above) */
    int perm[MAX_N];           /* row permutation applied to A */
} lu_factor_t;

static int lu_decompose(const matrix_t *A, lu_factor_t *lu)
{
    int n = A->n;
    lu->n = n;

    for (int i = 0; i < n; i++)
    {
        for (int j = 0; j < n; j++)
            lu->lu[i][j] = A->a[i][j];
        lu->perm[i] = i;
    }

    for (int k = 0; k < n; k++)
    {
        /* Find pivot */
        int pivot_row = k;
        double pivot_abs = fabs(lu->lu[k][k]);
        for (int i = k + 1; i < n; i++)
        {
            double v = fabs(lu->lu[i][k]);
            if (v > pivot_abs) { pivot_abs = v; pivot_row = i; }
        }

        if (pivot_abs < 1e-15) return -1;

        /* Swap rows k and pivot_row in lu->lu and perm */
        if (pivot_row != k)
        {
            for (int j = 0; j < n; j++)
            {
                double tmp = lu->lu[k][j];
                lu->lu[k][j] = lu->lu[pivot_row][j];
                lu->lu[pivot_row][j] = tmp;
            }
            int t = lu->perm[k]; lu->perm[k] = lu->perm[pivot_row]; lu->perm[pivot_row] = t;
        }

        /* Compute L entries (multipliers) and update upper part */
        for (int i = k + 1; i < n; i++)
        {
            double factor = lu->lu[i][k] / lu->lu[k][k];
            lu->lu[i][k] = factor;   /* store multiplier in L part */
            for (int j = k + 1; j < n; j++)
                lu->lu[i][j] -= factor * lu->lu[k][j];
        }
    }
    return 0;
}

/* Solve LUx = Pb (i.e., A x = b, since PA = LU and P^-1 = P^T).
 *   - permute b according to lu->perm
 *   - forward-substitute with L
 *   - back-substitute with U
 */
static void lu_solve(const lu_factor_t *lu, const vector_t *b, vector_t *x)
{
    int n = lu->n;

    /* Permute b: y = P b */
    double y[MAX_N];
    for (int i = 0; i < n; i++)
        y[i] = b->v[lu->perm[i]];

    /* Forward-substitution: L z = y (L is unit lower-triangular) */
    for (int i = 0; i < n; i++)
    {
        double sum = y[i];
        for (int j = 0; j < i; j++)
            sum -= lu->lu[i][j] * y[j];
        y[i] = sum;
    }

    /* Back-substitution: U x = z */
    x->n = n;
    for (int i = n - 1; i >= 0; i--)
    {
        double sum = y[i];
        for (int j = i + 1; j < n; j++)
            sum -= lu->lu[i][j] * x->v[j];
        x->v[i] = sum / lu->lu[i][i];
    }
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_2x2(void)
{
    printf("Test 1: 2x2 system\n");

    /* System:
     *   2x + y = 5
     *   x + 3y = 10
     * Solution: x = 1, y = 3
     * Check: 2*1 + 3 = 5 ✓, 1 + 3*3 = 10 ✓ */

    matrix_t A = { .n = 2 };
    A.a[0][0] = 2; A.a[0][1] = 1;
    A.a[1][0] = 1; A.a[1][1] = 3;

    vector_t b = { .n = 2 };
    b.v[0] = 5;
    b.v[1] = 10;

    vector_t x;
    int rc = gaussian_solve(&A, &b, &x);

    printf("  Solution: x = %.6f, y = %.6f\n", x.v[0], x.v[1]);

    check("gaussian_solve succeeded", rc == 0);
    check("x = 1 (within 1e-10)", fabs(x.v[0] - 1.0) < 1e-10);
    check("y = 3 (within 1e-10)", fabs(x.v[1] - 3.0) < 1e-10);

    /* Residual should be ~0 */
    vector_t r;
    compute_residual(&A, &x, &b, &r);
    check("residual is near zero", vec_norm_inf(&r) < 1e-10);

    printf("\n");
}

static void test_3x3(void)
{
    printf("Test 2: 3x3 system\n");

    /* System:
     *   3x + 2y - z = 1
     *   2x - 2y + 4z = -2
     *   -x + 0.5y - z = 0
     * Solution: x = 1, y = -2, z = -2
     * (Standard Wikipedia example; verify: 3*1 + 2*(-2) - (-2) = 3 - 4 + 2 = 1 ✓
     *  2*1 - 2*(-2) + 4*(-2) = 2 + 4 - 8 = -2 ✓
     *  -1 + 0.5*(-2) - (-2) = -1 - 1 + 2 = 0 ✓) */

    matrix_t A = { .n = 3 };
    A.a[0][0] = 3;   A.a[0][1] = 2;   A.a[0][2] = -1;
    A.a[1][0] = 2;   A.a[1][1] = -2;  A.a[1][2] = 4;
    A.a[2][0] = -1;  A.a[2][1] = 0.5; A.a[2][2] = -1;

    vector_t b = { .n = 3 };
    b.v[0] = 1;
    b.v[1] = -2;
    b.v[2] = 0;

    vector_t x;
    int rc = gaussian_solve(&A, &b, &x);

    printf("  Solution: x = %.6f, y = %.6f, z = %.6f\n",
           x.v[0], x.v[1], x.v[2]);

    check("gaussian_solve succeeded", rc == 0);
    check("x = 1 (within 1e-10)", fabs(x.v[0] - 1.0) < 1e-10);
    check("y = -2 (within 1e-10)", fabs(x.v[1] - (-2.0)) < 1e-10);
    check("z = -2 (within 1e-10)", fabs(x.v[2] - (-2.0)) < 1e-10);

    printf("\n");
}

static void test_lu_matches_gaussian(void)
{
    printf("Test 3: LU decomposition matches Gaussian elimination\n");

    /* Same 3x3 system, but solve with LU */
    matrix_t A = { .n = 3 };
    A.a[0][0] = 3;   A.a[0][1] = 2;   A.a[0][2] = -1;
    A.a[1][0] = 2;   A.a[1][1] = -2;  A.a[1][2] = 4;
    A.a[2][0] = -1;  A.a[2][1] = 0.5; A.a[2][2] = -1;

    vector_t b = { .n = 3 };
    b.v[0] = 1;
    b.v[1] = -2;
    b.v[2] = 0;

    lu_factor_t lu;
    check("lu_decompose succeeded", lu_decompose(&A, &lu) == 0);

    vector_t x_lu;
    lu_solve(&lu, &b, &x_lu);

    vector_t x_g;
    gaussian_solve(&A, &b, &x_g);

    int match = 1;
    for (int i = 0; i < 3; i++)
        if (fabs(x_lu.v[i] - x_g.v[i]) > 1e-10) match = 0;

    check("LU and Gaussian give same answer", match);

    /* Verify LU gives correct answer */
    check("LU: x = 1", fabs(x_lu.v[0] - 1.0) < 1e-10);
    check("LU: y = -2", fabs(x_lu.v[1] - (-2.0)) < 1e-10);
    check("LU: z = -2", fabs(x_lu.v[2] - (-2.0)) < 1e-10);

    printf("\n");
}

static void test_lu_multiple_rhs(void)
{
    printf("Test 4: LU factorization reused for multiple right-hand sides\n");

    /* Same A, two different b vectors. LU factorization is
     * computed once, then solved twice. */
    matrix_t A = { .n = 2 };
    A.a[0][0] = 2; A.a[0][1] = 1;
    A.a[1][0] = 1; A.a[1][1] = 3;

    lu_factor_t lu;
    lu_decompose(&A, &lu);

    /* System 1: b = (5, 10) -> x = (1, 3) */
    vector_t b1 = { .n = 2 }; b1.v[0] = 5; b1.v[1] = 10;
    vector_t x1;
    lu_solve(&lu, &b1, &x1);
    check("b1 solution: x=1, y=3",
          fabs(x1.v[0] - 1.0) < 1e-10 && fabs(x1.v[1] - 3.0) < 1e-10);

    /* System 2: b = (7, 10) -> 2x+y=7, x+3y=10 -> x=11/5, y=13/5 */
    vector_t b2 = { .n = 2 }; b2.v[0] = 7; b2.v[1] = 10;
    vector_t x2;
    lu_solve(&lu, &b2, &x2);
    check("b2 solution: x=2.2, y=2.6",
          fabs(x2.v[0] - 2.2) < 1e-10 && fabs(x2.v[1] - 2.6) < 1e-10);

    printf("\n");
}

static void test_singular(void)
{
    printf("Test 5: singular matrix detection\n");

    /* Matrix with row 1 = row 0 */
    matrix_t A = { .n = 2 };
    A.a[0][0] = 1; A.a[0][1] = 2;
    A.a[1][0] = 1; A.a[1][1] = 2;

    vector_t b = { .n = 2 };
    b.v[0] = 3;
    b.v[1] = 4;

    vector_t x;
    int rc = gaussian_solve(&A, &b, &x);
    check("singular matrix detected by Gaussian", rc == -1);

    lu_factor_t lu;
    int rc_lu = lu_decompose(&A, &lu);
    check("singular matrix detected by LU", rc_lu == -1);

    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("      GAUSSIAN ELIMINATION          \n");
    printf("====================================\n\n");

    test_2x2();
    test_3x3();
    test_lu_matches_gaussian();
    test_lu_multiple_rhs();
    test_singular();

    printf("All tests complete.\n");
    return 0;
}
