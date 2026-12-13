/* eigenvalues.c
 *
 * Step order (what this program does):
 *
 *   1. Explain eigenvalues: for a square matrix A, an eigen-
 *      vector v satisfies A*v = lambda*v for some scalar
 *      lambda (the "eigenvalue"). Finding eigenvalues is the
 *      basis of PCA, PageRank, vibration analysis, and
 *      stability analysis of dynamical systems.
 *   2. Implement POWER ITERATION: given A and a starting
 *      vector, repeatedly multiply by A and normalize. The
 *      vector converges to the dominant eigenvector; the
 *      Rayleigh quotient gives the dominant eigenvalue.
 *   3. Implement the QR ALGORITHM (basic version): iterate
 *        A_k = Q_k * R_k    (QR factorization)
 *        A_{k+1} = R_k * Q_k
 *      The matrices A_k converge to a block upper-triangular
 *      form whose diagonal entries are the eigenvalues.
 *      (This basic version doesn't shift; it works for real
 *      eigenvalues of symmetric matrices. See notes.)
 *   4. Implement matrix helpers:
 *      a. allocate / free / copy
 *      b. multiply
 *      c. transpose
 *      d. QR factorization via Householder reflections
 *      e. normalize a vector
 *      f. Rayleigh quotient
 *   5. Test with:
 *      a. A diagonal matrix (eigenvalues = diagonal).
 *      b. A symmetric matrix with known eigenvalues.
 *      c. A 2x2 matrix with distinct real eigenvalues.
 *   6. Verify:
 *      a. Power iteration finds the dominant eigenvalue.
 *      b. QR algorithm returns all eigenvalues (as a sorted
 *         list of diagonal entries).
 *
 * What eigenvalues are:
 *
 *   For an n x n matrix A, an eigenvalue is a scalar lambda
 *   and a nonzero vector v such that:
 *
 *       A * v = lambda * v
 *
 *   So v is a vector whose direction is not changed by A
 *   (only its length, by a factor of lambda).
 *
 *   Finding eigenvalues is the "eigendecomposition" of A,
 *   the foundation of linear algebra beyond solving linear
 *   systems. Applications:
 *
 *   - PCA (Principal Component Analysis): eigen-decomposition
 *     of the covariance matrix gives the principal directions.
 *   - PageRank: the dominant eigenvector of the transition
 *     matrix of a web graph.
 *   - Vibrations: eigenvalues of a stiffness matrix are the
 *     natural frequencies of a structure.
 *   - Stability: a dynamical system is stable iff all
 *     eigenvalues of its linearization have negative real
 *     part.
 *   - Quantum mechanics: eigenvalues of the Hamiltonian
 *     are the energy levels.
 *
 *   Mathematically, eigenvalues solve the characteristic
 *   equation det(A - lambda*I) = 0. For an n x n matrix,
 *   this is a degree-n polynomial, which is why naive
 *   methods don't scale (polynomial root-finding is hard
 *   for n > 3). Numerical methods iterate instead.
 *
 * Usage:
 *   ./eigenvalues              run self-tests
 *
 * Skills practiced:
 *   - Power iteration (dominant eigenvector)
 *   - Rayleigh quotient (eigenvalue estimate)
 *   - QR algorithm (all eigenvalues)
 *   - Householder QR factorization (from Day 89)
 *   - Matrix multiplication, transpose, norm
 *   - Sorting eigenvalues for comparison
 *   - Tolerance-based convergence (not exact equality)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_N 16
#define MAX_ITER 1000
#define TOL 1e-10

/* A small square matrix. Rows and columns up to MAX_N. */
typedef struct
{
    int n;
    double data[MAX_N][MAX_N];
} matrix_t;

static void mat_zero(matrix_t *m, int n)
{
    m->n = n;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            m->data[i][j] = 0.0;
}

static void mat_copy(const matrix_t *src, matrix_t *dst)
{
    dst->n = src->n;
    for (int i = 0; i < src->n; i++)
        for (int j = 0; j < src->n; j++)
            dst->data[i][j] = src->data[i][j];
}

static void mat_print(const char *label, const matrix_t *m)
{
    printf("%s (%dx%d):\n", label, m->n, m->n);
    for (int i = 0; i < m->n; i++)
    {
        printf("  ");
        for (int j = 0; j < m->n; j++)
            printf("%10.4f ", m->data[i][j]);
        printf("\n");
    }
}

/* C = A * B. Assumes same size. */
static void mat_mul(const matrix_t *a, const matrix_t *b, matrix_t *out)
{
    int n = a->n;
    mat_zero(out, n);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
        {
            double sum = 0.0;
            for (int k = 0; k < n; k++)
                sum += a->data[i][k] * b->data[k][j];
            out->data[i][j] = sum;
        }
}

/* C = A^T. */
static void mat_transpose(const matrix_t *a, matrix_t *out)
{
    int n = a->n;
    mat_zero(out, n);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            out->data[j][i] = a->data[i][j];
}

/* ---------- power iteration ---------- */

/* Find the dominant eigenvalue of A via power iteration.
 * The starting vector is all-ones, which is the simplest
 * choice and (for most matrices) converges.
 *
 * Returns the eigenvalue; writes the eigenvector into
 * out_vector (normalized to unit length).
 *
 * Convergence: stops when ||v_new - v_old|| < TOL, or after
 * MAX_ITER iterations. */
static double power_iteration(const matrix_t *a, double *out_vector)
{
    int n = a->n;
    double *v = calloc((size_t)n, sizeof(double));
    double *v_new = calloc((size_t)n, sizeof(double));
    if (!v || !v_new) { perror("calloc"); exit(EXIT_FAILURE); }

    /* Start with all ones */
    for (int i = 0; i < n; i++) v[i] = 1.0;

    /* Normalize */
    double norm = 0.0;
    for (int i = 0; i < n; i++) norm += v[i] * v[i];
    norm = sqrt(norm);
    for (int i = 0; i < n; i++) v[i] /= norm;

    double lambda = 0.0;

    for (int iter = 0; iter < MAX_ITER; iter++)
    {
        /* v_new = A * v */
        for (int i = 0; i < n; i++)
        {
            double sum = 0.0;
            for (int j = 0; j < n; j++)
                sum += a->data[i][j] * v[j];
            v_new[i] = sum;
        }

        /* Normalize v_new */
        double nrm = 0.0;
        for (int i = 0; i < n; i++) nrm += v_new[i] * v_new[i];
        nrm = sqrt(nrm);
        if (nrm < 1e-15) break;
        for (int i = 0; i < n; i++) v_new[i] /= nrm;

        /* Check convergence: ||v_new - v|| < TOL */
        double diff = 0.0;
        for (int i = 0; i < n; i++)
        {
            double d = v_new[i] - v[i];
            diff += d * d;
        }
        diff = sqrt(diff);

        /* Swap */
        double *tmp = v; v = v_new; v_new = tmp;

        /* Rayleigh quotient: lambda = v^T A v / v^T v */
        /* Since v is normalized, v^T v = 1, so lambda = v^T A v. */
        double num = 0.0;
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++)
                num += v[i] * a->data[i][j] * v[j];
        lambda = num;

        if (diff < TOL) break;
    }

    if (out_vector)
        for (int i = 0; i < n; i++) out_vector[i] = v[i];

    free(v);
    free(v_new);
    return lambda;
}

/* ---------- QR factorization (Householder) ---------- */

/* Compute the QR factorization of A: A = Q * R.
 * Q is orthogonal, R is upper triangular. Same algorithm as
 * Day 89 (linear_regression), adapted to fill both matrices. */
static void qr_factor(const matrix_t *a, matrix_t *q, matrix_t *r)
{
    int n = a->n;

    /* Start with R = A, Q = I */
    mat_copy(a, r);
    mat_zero(q, n);
    for (int i = 0; i < n; i++) q->data[i][i] = 1.0;

    for (int k = 0; k < n; k++)
    {
        /* Compute the Householder vector for column k of R */
        double norm = 0.0;
        for (int i = k; i < n; i++)
            norm += r->data[i][k] * r->data[i][k];
        norm = sqrt(norm);
        if (norm < 1e-15) continue;

        double alpha = (r->data[k][k] > 0) ? -norm : norm;

        double v[MAX_N];
        for (int i = k; i < n; i++) v[i] = r->data[i][k];
        v[k] -= alpha;

        double v_norm_sq = 0.0;
        for (int i = k; i < n; i++) v_norm_sq += v[i] * v[i];
        if (v_norm_sq < 1e-30) continue;

        /* Apply H = I - 2*v*v^T/(v^T*v) to R */
        for (int j = 0; j < n; j++)
        {
            double dot = 0.0;
            for (int i = k; i < n; i++) dot += v[i] * r->data[i][j];
            dot *= 2.0 / v_norm_sq;
            for (int i = k; i < n; i++) r->data[i][j] -= dot * v[i];
        }

        /* Apply the same reflection to Q (Q = Q * H) */
        for (int i = 0; i < n; i++)
        {
            double dot = 0.0;
            for (int j = k; j < n; j++) dot += q->data[i][j] * v[j];
            dot *= 2.0 / v_norm_sq;
            for (int j = k; j < n; j++) q->data[i][j] -= dot * v[j];
        }
    }
}

/* ---------- QR algorithm for eigenvalues ---------- */

/* Find all eigenvalues of A using the unshifted QR algorithm.
 * Iterates A_{k+1} = R_k * Q_k, where A_k = Q_k * R_k. The
 * matrices converge to upper-triangular form (for real
 * eigenvalues); the diagonal entries are the eigenvalues.
 *
 * Returns the number of iterations used. Writes eigenvalues
 * into out[] (unsorted). Works best for symmetric matrices
 * or matrices with distinct real eigenvalues. */
static int qr_algorithm(const matrix_t *a, double *out_eigenvalues)
{
    int n = a->n;
    matrix_t A;
    mat_copy(a, &A);

    int iter;
    for (iter = 0; iter < MAX_ITER; iter++)
    {
        matrix_t Q, R, next;
        qr_factor(&A, &Q, &R);
        mat_mul(&R, &Q, &next);

        /* Check convergence: off-diagonal entries of A_{k+1}
         * should be near zero. */
        double max_off = 0.0;
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++)
            {
                if (i == j) continue;
                double v = fabs(next.data[i][j]);
                if (v > max_off) max_off = v;
            }

        mat_copy(&next, &A);

        if (max_off < TOL) { iter++; break; }
    }

    for (int i = 0; i < n; i++) out_eigenvalues[i] = A.data[i][i];
    return iter;
}

/* ---------- helpers ---------- */

static void sort_desc(double *arr, int n)
{
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (arr[j] > arr[i])
            {
                double t = arr[i]; arr[i] = arr[j]; arr[j] = t;
            }
}

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static int eigenvalues_match(const double *got, const double *expected,
                             int n, double tol)
{
    double a[MAX_N], b[MAX_N];
    memcpy(a, got, (size_t)n * sizeof(double));
    memcpy(b, expected, (size_t)n * sizeof(double));
    sort_desc(a, n);
    sort_desc(b, n);

    for (int i = 0; i < n; i++)
        if (fabs(a[i] - b[i]) > tol) return 0;
    return 1;
}

/* ---------- self-tests ---------- */

static void test_diagonal(void)
{
    printf("Test 1: diagonal matrix (eigenvalues = diagonal)\n");

    matrix_t A;
    mat_zero(&A, 3);
    A.data[0][0] = 5.0;
    A.data[1][1] = 3.0;
    A.data[2][2] = 1.0;

    double expected[] = { 5.0, 3.0, 1.0 };
    double got[3];
    qr_algorithm(&A, got);

    printf("  Expected: 5, 3, 1\n");
    printf("  Got:      %.6f, %.6f, %.6f\n", got[0], got[1], got[2]);

    check("QR finds diagonal eigenvalues",
          eigenvalues_match(got, expected, 3, 1e-6));

    printf("\n");
}

static void test_symmetric(void)
{
    printf("Test 2: symmetric matrix\n");

    /* A = [[2, 1], [1, 2]]
     * Eigenvalues: 3, 1 (vectors [1,1] and [1,-1]) */
    matrix_t A;
    mat_zero(&A, 2);
    A.data[0][0] = 2.0;
    A.data[0][1] = 1.0;
    A.data[1][0] = 1.0;
    A.data[1][1] = 2.0;

    double expected[] = { 3.0, 1.0 };
    double got[2];
    qr_algorithm(&A, got);

    printf("  Expected: 3, 1\n");
    printf("  Got:      %.6f, %.6f\n", got[0], got[1]);

    check("QR finds eigenvalues of [[2,1],[1,2]]",
          eigenvalues_match(got, expected, 2, 1e-6));

    printf("\n");
}

static void test_power_iteration(void)
{
    printf("Test 3: power iteration finds dominant eigenvalue\n");

    /* A = [[2, 1], [1, 2]]: dominant eigenvalue is 3 */
    matrix_t A;
    mat_zero(&A, 2);
    A.data[0][0] = 2.0;
    A.data[0][1] = 1.0;
    A.data[1][0] = 1.0;
    A.data[1][1] = 2.0;

    double v[2];
    double lambda = power_iteration(&A, v);

    printf("  Dominant eigenvalue: %.6f\n", lambda);
    printf("  Eigenvector: [%.4f, %.4f]\n", v[0], v[1]);

    check("power iteration finds lambda = 3",
          fabs(lambda - 3.0) < 1e-6);
    check("eigenvector is (approximately) [1, 1] / sqrt(2)",
          fabs(fabs(v[0]) - fabs(v[1])) < 1e-3);

    printf("\n");
}

static void test_2x2_distinct(void)
{
    printf("Test 4: 2x2 matrix with distinct real eigenvalues\n");

    /* A = [[4, 1], [2, 3]]
     * Eigenvalues: 5, 2
     * (det(A - lambda I) = (4-l)(3-l) - 2 = l^2 - 7l + 10
     *  = (l-5)(l-2) = 0) */
    matrix_t A;
    mat_zero(&A, 2);
    A.data[0][0] = 4.0;
    A.data[0][1] = 1.0;
    A.data[1][0] = 2.0;
    A.data[1][1] = 3.0;

    double expected[] = { 5.0, 2.0 };
    double got[2];
    qr_algorithm(&A, got);

    printf("  Expected: 5, 2\n");
    printf("  Got:      %.6f, %.6f\n", got[0], got[1]);

    check("QR finds eigenvalues of [[4,1],[2,3]]",
          eigenvalues_match(got, expected, 2, 1e-6));

    printf("\n");
}

static void test_dominant_3x3(void)
{
    printf("Test 5: dominant eigenvalue of a 3x3\n");

    /* A = [[2, 0, 0], [0, 3, 0], [0, 0, 1]]
     * Dominant eigenvalue: 3 */
    matrix_t A;
    mat_zero(&A, 3);
    A.data[0][0] = 2.0;
    A.data[1][1] = 3.0;
    A.data[2][2] = 1.0;

    double v[3];
    double lambda = power_iteration(&A, v);

    printf("  Dominant eigenvalue: %.6f\n", lambda);
    check("power iteration finds dominant = 3",
          fabs(lambda - 3.0) < 1e-6);

    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("        MATRIX EIGENVALUES          \n");
    printf("====================================\n\n");

    test_diagonal();
    test_symmetric();
    test_power_iteration();
    test_2x2_distinct();
    test_dominant_3x3();

    printf("All tests complete.\n");
    return 0;
}
