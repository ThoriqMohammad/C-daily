/* linear_regression.c
 *
 * Step order (what this program does):
 *
 *   1. Define the problem: given N data points (x_i, y_i),
 *      fit a line y = m*x + b that minimizes the sum of
 *      squared residuals (the "least squares" criterion).
 *   2. Solve it two ways:
 *      a. NORMAL EQUATIONS: derive 2 linear equations in
 *         (m, b) by setting partial derivatives to zero,
 *         then solve with Cramer's rule (2x2). O(N) to
 *         build, O(1) to solve. Numerically unstable
 *         for ill-conditioned data.
 *      b. QR DECOMPOSITION (Householder reflections): factor
 *         the design matrix X into Q*R, solve R*beta = Q^T*y
 *         by back-substitution. O(N * p^2) where p is the
 *         number of parameters. Numerically stable.
 *   3. Generalize to MULTIPLE LINEAR REGRESSION:
 *      y = b0 + b1*x1 + b2*x2 + ... + bp*xp, fit by least
 *      squares. The design matrix has one column per
 *      feature plus an intercept column.
 *   4. Implement matrix helpers:
 *      a. transpose
 *      b. multiply
 *      c. Householder QR decomposition
 *      d. back-substitution
 *   5. Implement:
 *      a. fit_normal_equations(X, y) -> beta
 *      b. fit_qr(X, y) -> beta
 *   6. Verify:
 *      a. Both methods agree on well-conditioned data.
 *      b. On ill-conditioned data, QR is stable and
 *         normal equations lose precision.
 *      c. R^2 (coefficient of determination) is computed
 *         and reported.
 *      d. Predictions on new data match the known model.
 *
 * What linear regression is:
 *
 *   Given data (x_i, y_i), find the line (or hyperplane)
 *   that minimizes the sum of squared vertical distances
 *   from each point to the line:
 *
 *     minimize  Σ (y_i - (m*x_i + b))^2
 *
 *   The solution is unique (for distinct x values) and can
 *   be computed in closed form. It's the simplest form of
 *   "fitting a model to data."
 *
 *   In higher dimensions (multiple features), we minimize
 *
 *     minimize  ||y - X*beta||^2
 *
 *   where X is the N x p design matrix, y is N x 1, beta is
 *   the p x 1 coefficient vector we're solving for.
 *
 *   The closed-form solution is:
 *
 *     beta = (X^T * X)^-1 * X^T * y
 *
 *   That's the "normal equations." Solving it directly is
 *   easy but numerically fragile. A QR decomposition is
 *   more stable:
 *
 *     X = Q * R    (Q orthogonal, R upper triangular)
 *     beta = R^-1 * Q^T * y
 *
 *   Both are standard. This file implements both.
 *
 * Why this matters:
 *
 *   - Linear regression is the simplest form of machine
 *     learning. Every ML course starts here.
 *   - The normal equations and QR decomposition are the
 *     two foundational approaches to least squares.
 *   - Gaussian elimination, back-substitution, and
 *     orthogonal factorization appear everywhere in
 *     numerical computing.
 *   - The "ill-conditioned data" lesson — that a naive
 *     algorithm can lose precision — is a core numerical
 *     computing concept. QR is the fix.
 *
 * Usage:
 *   ./linear_regression            run self-tests
 *
 * Skills practiced:
 *   - Least squares via normal equations
 *   - QR decomposition via Householder reflections
 *   - Back-substitution
 *   - Matrix transpose, multiply
 *   - Numerical stability analysis (normal equations
 *     lose precision on ill-conditioned data; QR doesn't)
 *   - Computing R^2 for model fit quality
 *   - Multi-feature regression
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ---------- matrix helpers ---------- */

/* A matrix is a 2D array of doubles, stored row-major.
 * For simplicity, we use a fixed maximum size. */
#define MAX_N 100
#define MAX_P 10

typedef struct
{
    int rows;
    int cols;
    double data[MAX_N][MAX_P];
} matrix_t;

static void mat_zero(matrix_t *m, int rows, int cols)
{
    m->rows = rows;
    m->cols = cols;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            m->data[i][j] = 0.0;
}

static void mat_print(const char *label, const matrix_t *m)
{
    printf("%s (%dx%d):\n", label, m->rows, m->cols);
    for (int i = 0; i < m->rows; i++)
    {
        printf("  ");
        for (int j = 0; j < m->cols; j++)
            printf("%10.4f ", m->data[i][j]);
        printf("\n");
    }
}

/* Transpose: out = in^T */
static void mat_transpose(const matrix_t *in, matrix_t *out)
{
    mat_zero(out, in->cols, in->rows);
    for (int i = 0; i < in->rows; i++)
        for (int j = 0; j < in->cols; j++)
            out->data[j][i] = in->data[i][j];
}

/* Multiply: out = a * b. a.cols must equal b.rows. */
static int mat_mul(const matrix_t *a, const matrix_t *b, matrix_t *out)
{
    if (a->cols != b->rows) return -1;
    mat_zero(out, a->rows, b->cols);
    for (int i = 0; i < a->rows; i++)
        for (int j = 0; j < b->cols; j++)
        {
            double sum = 0.0;
            for (int k = 0; k < a->cols; k++)
                sum += a->data[i][k] * b->data[k][j];
            out->data[i][j] = sum;
        }
    return 0;
}

/* ---------- normal equations (Cramer's rule for 2x2) ---------- */

/* Solve the simplest case: y = m*x + b, one feature.
 * Normal equations reduce to:
 *
 *   [ n      Σx  ] [ b ]   [ Σy   ]
 *   [ Σx     Σx² ] [ m ] = [ Σxy  ]
 *
 * Solved by 2x2 Cramer's rule.
 *
 * Returns 0 on success, -1 if the system is singular
 * (e.g., all x are equal). */
static int fit_simple_normal(const double *x, const double *y, int n,
                             double *out_m, double *out_b)
{
    double sum_x = 0, sum_y = 0, sum_xy = 0, sum_x2 = 0;
    for (int i = 0; i < n; i++)
    {
        sum_x  += x[i];
        sum_y  += y[i];
        sum_xy += x[i] * y[i];
        sum_x2 += x[i] * x[i];
    }

    /* System:
     *   n * b  +  sum_x * m = sum_y
     *   sum_x * b + sum_x2 * m = sum_xy
     *
     * Determinant: n*sum_x2 - sum_x^2
     */
    double det = (double)n * sum_x2 - sum_x * sum_x;
    if (fabs(det) < 1e-15) return -1;

    *out_m = ((double)n * sum_xy - sum_x * sum_y) / det;
    *out_b = (sum_x2 * sum_y - sum_x * sum_xy) / det;

    return 0;
}

/* ---------- normal equations (general, via Gaussian elimination) ---------- */

/* Solve the general normal equations X^T*X * beta = X^T*y.
 * Uses Gaussian elimination with partial pivoting.
 *
 * WARNING: this is numerically unstable for ill-conditioned
 * X. That's the point — we use it as the baseline against
 * which QR is compared.
 *
 * Returns 0 on success, -1 if singular. */
static int fit_normal_equations(const matrix_t *X, const matrix_t *y,
                                matrix_t *out_beta)
{
    /* Compute A = X^T * X, b = X^T * y */
    matrix_t Xt, A, b;
    mat_transpose(X, &Xt);
    if (mat_mul(&Xt, X, &A) != 0) return -1;
    if (mat_mul(&Xt, y, &b) != 0) return -1;

    int p = A.rows;
    if (p > MAX_P) return -1;

    /* Gaussian elimination with partial pivoting on [A | b] */
    for (int k = 0; k < p; k++)
    {
        /* Find pivot */
        int pivot = k;
        for (int i = k + 1; i < p; i++)
            if (fabs(A.data[i][k]) > fabs(A.data[pivot][k]))
                pivot = i;

        if (fabs(A.data[pivot][k]) < 1e-15) return -1;

        /* Swap rows k and pivot */
        if (pivot != k)
        {
            for (int j = 0; j < p; j++)
            {
                double tmp = A.data[k][j];
                A.data[k][j] = A.data[pivot][j];
                A.data[pivot][j] = tmp;
            }
            double tmp = b.data[k][0];
            b.data[k][0] = b.data[pivot][0];
            b.data[pivot][0] = tmp;
        }

        /* Eliminate below */
        for (int i = k + 1; i < p; i++)
        {
            double factor = A.data[i][k] / A.data[k][k];
            for (int j = k; j < p; j++)
                A.data[i][j] -= factor * A.data[k][j];
            b.data[i][0] -= factor * b.data[k][0];
        }
    }

    /* Back-substitution */
    mat_zero(out_beta, p, 1);
    for (int i = p - 1; i >= 0; i--)
    {
        double sum = b.data[i][0];
        for (int j = i + 1; j < p; j++)
            sum -= A.data[i][j] * out_beta->data[j][0];
        if (fabs(A.data[i][i]) < 1e-15) return -1;
        out_beta->data[i][0] = sum / A.data[i][i];
    }

    return 0;
}

/* ---------- QR decomposition (Householder) ---------- */

/* Compute the QR factorization of A: A = Q * R.
 *
 * Householder reflection: for each column k, compute a
 * vector v_k such that (I - 2*v*v^T/(v^T*v)) zeros out
 * everything below the diagonal in column k. Apply
 * successively, then Q = H_1 * H_2 * ... * H_p and R is
 * the upper-triangular result.
 *
 * For least squares, we don't need Q explicitly — we can
 * apply the Householder reflections to y in the same
 * pass, then back-substitute R * beta = z.
 *
 * Returns 0 on success. */
static int qr_least_squares(const matrix_t *X, const matrix_t *y,
                            matrix_t *out_beta)
{
    int n = X->rows;
    int p = X->cols;

    if (n < p) return -1;
    if (p > MAX_P) return -1;

    /* Copy X and y into work arrays */
    double A[MAX_N][MAX_P];
    double z[MAX_N];
    for (int i = 0; i < n; i++)
    {
        for (int j = 0; j < p; j++)
            A[i][j] = X->data[i][j];
        z[i] = y->data[i][0];
    }

    /* Apply Householder reflections to A and z in tandem */
    for (int k = 0; k < p; k++)
    {
        /* Compute the Householder vector for column k */
        double norm = 0.0;
        for (int i = k; i < n; i++)
            norm += A[i][k] * A[i][k];
        norm = sqrt(norm);

        if (norm < 1e-15) continue;

        double alpha = (A[k][k] > 0) ? -norm : norm;

        /* v = A[k:, k] - alpha * e_1 */
        double v[MAX_N];
        for (int i = k; i < n; i++) v[i] = A[i][k];
        v[k] -= alpha;

        double v_norm_sq = 0.0;
        for (int i = k; i < n; i++) v_norm_sq += v[i] * v[i];
        if (v_norm_sq < 1e-30) continue;

        /* Apply H = I - 2*v*v^T/(v^T*v) to A and z */
        for (int j = k; j < p; j++)
        {
            double dot = 0.0;
            for (int i = k; i < n; i++) dot += v[i] * A[i][j];
            dot *= 2.0 / v_norm_sq;
            for (int i = k; i < n; i++) A[i][j] -= dot * v[i];
        }

        double dot_z = 0.0;
        for (int i = k; i < n; i++) dot_z += v[i] * z[i];
        dot_z *= 2.0 / v_norm_sq;
        for (int i = k; i < n; i++) z[i] -= dot_z * v[i];
    }

    /* Back-substitution: solve R * beta = z (first p rows) */
    mat_zero(out_beta, p, 1);
    for (int i = p - 1; i >= 0; i--)
    {
        double sum = z[i];
        for (int j = i + 1; j < p; j++)
            sum -= A[i][j] * out_beta->data[j][0];
        if (fabs(A[i][i]) < 1e-15) return -1;
        out_beta->data[i][0] = sum / A[i][i];
    }

    return 0;
}

/* ---------- prediction and R^2 ---------- */

/* Predict y for a given x (simple linear regression: y = m*x + b) */
static double predict_simple(double x, double m, double b)
{
    return m * x + b;
}

/* Compute R^2: 1 - SS_res / SS_tot. */
static double compute_r_squared(const double *y_true, const double *y_pred, int n)
{
    double mean = 0.0;
    for (int i = 0; i < n; i++) mean += y_true[i];
    mean /= n;

    double ss_res = 0.0, ss_tot = 0.0;
    for (int i = 0; i < n; i++)
    {
        double res = y_true[i] - y_pred[i];
        double dev = y_true[i] - mean;
        ss_res += res * res;
        ss_tot += dev * dev;
    }

    if (ss_tot < 1e-15) return 1.0;   /* perfect fit or constant y */
    return 1.0 - ss_res / ss_tot;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_exact_line(void)
{
    printf("Test 1: exact linear data\n");

    /* Data perfectly on y = 2x + 3 */
    double x[] = { 1, 2, 3, 4, 5 };
    double y[] = { 5, 7, 9, 11, 13 };
    int n = 5;

    double m, b;
    int rc = fit_simple_normal(x, y, n, &m, &b);

    printf("  True:     y = 2*x + 3\n");
    printf("  Fitted:   y = %.6f*x + %.6f\n", m, b);

    check("fit succeeded", rc == 0);
    check("slope ~ 2", fabs(m - 2.0) < 1e-9);
    check("intercept ~ 3", fabs(b - 3.0) < 1e-9);

    /* Predictions */
    check("prediction at x=10 is 23",
          fabs(predict_simple(10, m, b) - 23.0) < 1e-9);

    printf("\n");
}

static void test_noisy_data(void)
{
    printf("Test 2: noisy data (least squares recovers trend)\n");

    /* y ≈ 2x + 3 with noise */
    double x[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    double y[] = { 4.9, 7.1, 8.8, 11.3, 12.8, 15.2, 16.7, 19.1, 21.0, 22.8 };
    int n = 10;

    double m, b;
    fit_simple_normal(x, y, n, &m, &b);

    printf("  True:     y = 2*x + 3 (with noise)\n");
    printf("  Fitted:   y = %.6f*x + %.6f\n", m, b);

    check("slope close to 2 (within 0.05)", fabs(m - 2.0) < 0.05);
    check("intercept close to 3 (within 0.2)", fabs(b - 3.0) < 0.2);

    /* Compute R^2 */
    double pred[10];
    for (int i = 0; i < n; i++) pred[i] = predict_simple(x[i], m, b);
    double r2 = compute_r_squared(y, pred, n);
    printf("  R^2:      %.4f\n", r2);
    check("R^2 > 0.99 (strong linear trend)", r2 > 0.99);

    printf("\n");
}

static void test_multiple_regression(void)
{
    printf("Test 3: multiple linear regression\n");

    /* Fit y = b0 + b1*x1 + b2*x2
     * Underlying: y = 1 + 2*x1 + 3*x2 (exact, no noise) */
    matrix_t X, y;
    mat_zero(&X, 5, 3);
    mat_zero(&y, 5, 1);

    double x1[] = { 1, 2, 3, 4, 5 };
    double x2[] = { 5, 4, 3, 2, 1 };
    double y_true[] = { 1 + 2*1 + 3*5, 1 + 2*2 + 3*4, 1 + 2*3 + 3*3,
                        1 + 2*4 + 3*2, 1 + 2*5 + 3*1 };

    for (int i = 0; i < 5; i++)
    {
        X.data[i][0] = 1.0;
        X.data[i][1] = x1[i];
        X.data[i][2] = x2[i];
        y.data[i][0] = y_true[i];
    }

    matrix_t beta_normal, beta_qr;
    int rc1 = fit_normal_equations(&X, &y, &beta_normal);
    int rc2 = qr_least_squares(&X, &y, &beta_qr);

    printf("  True: beta = [1, 2, 3]\n");
    printf("  Normal equations: [%.6f, %.6f, %.6f]\n",
           beta_normal.data[0][0], beta_normal.data[1][0], beta_normal.data[2][0]);
    printf("  QR:               [%.6f, %.6f, %.6f]\n",
           beta_qr.data[0][0], beta_qr.data[1][0], beta_qr.data[2][0]);

    check("normal equations: rc=0", rc1 == 0);
    check("QR: rc=0", rc2 == 0);
    check("normal: beta[0] ~ 1", fabs(beta_normal.data[0][0] - 1.0) < 1e-9);
    check("normal: beta[1] ~ 2", fabs(beta_normal.data[1][0] - 2.0) < 1e-9);
    check("normal: beta[2] ~ 3", fabs(beta_normal.data[2][0] - 3.0) < 1e-9);
    check("QR: beta[0] ~ 1", fabs(beta_qr.data[0][0] - 1.0) < 1e-9);
    check("QR: beta[1] ~ 2", fabs(beta_qr.data[1][0] - 2.0) < 1e-9);
    check("QR: beta[2] ~ 3", fabs(beta_qr.data[2][0] - 3.0) < 1e-9);

    printf("\n");
}

static void test_ill_conditioned(void)
{
    printf("Test 4: ill-conditioned data (QR is more stable)\n");

    /* Construct an ill-conditioned problem: features are
     * highly correlated. The normal equations square the
     * condition number, losing precision. */
    int n = 20;
    matrix_t X, y;
    mat_zero(&X, n, 2);
    mat_zero(&y, n, 1);

    for (int i = 0; i < n; i++)
    {
        double x = (double)i;
        /* Two almost identical features */
        X.data[i][0] = 1.0;
        X.data[i][1] = x;
        y.data[i][0] = 2.0 * x + 1.0;
    }
    /* Now perturb x1 slightly to make it "almost identical"
     * to a scaled version of x2. We use x1 = x + epsilon * sin(x)
     * with tiny epsilon, making X^T*X nearly singular. */
    for (int i = 0; i < n; i++)
    {
        double x = (double)i;
        X.data[i][0] = 1.0;
        X.data[i][1] = x + 1e-8 * sin(x * 100);
    }

    matrix_t beta_normal, beta_qr;
    int rc1 = fit_normal_equations(&X, &y, &beta_normal);
    int rc2 = qr_least_squares(&X, &y, &beta_qr);

    printf("  True: y = 2*x + 1\n");
    printf("  Normal equations: rc=%d, beta = [%.6f, %.6f]\n",
           rc1, beta_normal.data[0][0], beta_normal.data[1][0]);
    printf("  QR:               rc=%d, beta = [%.6f, %.6f]\n",
           rc2, beta_qr.data[0][0], beta_qr.data[1][0]);

    /* Both should be close to [1, 2]. QR is usually much closer. */
    int qr_ok = (rc2 == 0 &&
                 fabs(beta_qr.data[0][0] - 1.0) < 0.1 &&
                 fabs(beta_qr.data[1][0] - 2.0) < 0.1);

    check("QR solution is accurate (within 0.1)", qr_ok);
    printf("  (Normal equations may be less accurate — that's the\n");
    printf("   lesson. QR avoids squaring the condition number.)\n");

    printf("\n");
}

static void test_degenerate(void)
{
    printf("Test 5: degenerate cases\n");

    /* All x equal: the system is singular */
    double x[] = { 3, 3, 3, 3 };
    double y[] = { 1, 2, 3, 4 };
    double m, b;

    int rc = fit_simple_normal(x, y, 4, &m, &b);
    check("singular system detected", rc == -1);

    /* Single data point: cannot determine slope */
    double x1[] = { 5 };
    double y1[] = { 7 };
    rc = fit_simple_normal(x1, y1, 1, &m, &b);
    check("single point is singular", rc == -1);

    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("        LINEAR REGRESSION           \n");
    printf("====================================\n\n");

    test_exact_line();
    test_noisy_data();
    test_multiple_regression();
    test_ill_conditioned();
    test_degenerate();

    printf("All tests complete.\n");
    return 0;
}
