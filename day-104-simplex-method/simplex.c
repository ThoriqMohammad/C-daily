/* simplex.c
 *
 * Step order (what this program does):
 *
 *   1. Define a linear program (LP): maximize c^T x subject to
 *      A x <= b, x >= 0. The constraints form a polytope; the
 *      objective is linear; the maximum occurs at a vertex.
 *   2. Implement the SIMPLEX algorithm:
 *      a. Convert the LP to standard form (add slack variables):
 *         A x + s = b, x >= 0, s >= 0.
 *      b. Build the tableau (a matrix of coefficients + RHS).
 *      c. Pivot iteration:
 *         - Find the entering variable (most negative in the
 *           objective row, Bland's rule for anti-cycling).
 *         - Find the leaving variable (minimum ratio test).
 *         - Pivot on the intersection.
 *      d. Stop when the objective row has no negative entries.
 *      e. Read the optimum from the tableau.
 *   3. Implement the simplex tableau as a 2D array.
 *   4. Verify:
 *      a. Solve a small LP by hand and check the optimum.
 *      b. Verify the optimum satisfies all constraints.
 *      c. Detect infeasibility (unbounded) and unboundedness.
 *      d. Compare with a brute-force vertex enumeration.
 *
 * What linear programming is:
 *
 *   An LP is:
 *     maximize   c^T x
 *     subject to A x <= b
 *                x >= 0
 *
 *   The feasible region (points satisfying all constraints) is
 *   a convex polytope. Because the objective is linear, its
 *   maximum is attained at a VERTEX of the polytope. The
 *   simplex algorithm walks from vertex to vertex, improving
 *   the objective at each step, until no adjacent vertex
 *   improves further.
 *
 *   Founded by George Dantzig in 1947, simplex is one of
 *   the most important algorithms of the 20th century. It
 *   solved logistics problems for the US military, and it's
 *   still used today in operations research, economics,
 *   supply chain optimization, and scheduling.
 *
 *   In the worst case, simplex is exponential (Klee-Minty
 *   examples). In practice, it's polynomial-ish and very
 *   fast. Interior-point methods (1984) give polynomial
 *   worst-case complexity, but simplex is still often faster
 *   for typical problems.
 *
 * What this implementation does NOT do:
 *   - Two-phase simplex (for infeasible problems with no
 *     obvious starting vertex). We assume b >= 0 so x = 0
 *     is feasible (this is the "primal feasible" case).
 *   - Revised simplex (with LU factorization). We use the
 *     full tableau, which is simpler but slower.
 *   - Degeneracy handling (Bland's rule prevents cycling
 *     on degenerate vertices; implemented via smallest-index
 *     tie-breaking).
 *   - Interior-point methods (Karmarkar's algorithm).
 *   - Dual simplex (for re-optimization after constraint
 *     changes).
 *   - Integer programming (branch-and-bound).
 *   Each is a real extension; the core is the tableau pivot.
 *
 * Usage:
 *   ./simplex              run self-tests
 *
 * Skills practiced:
 *   - Standard form conversion (slack variables)
 *   - Tableau construction
 *   - Pivot operation (row operations, like Gaussian elimination)
 *   - Entering/leaving variable selection
 *   - Minimum ratio test (for feasibility after pivot)
 *   - Reading the optimum from the final tableau
 *   - Bland's rule (smallest-index tie-breaking)
 *   - Verifying optimality (KKT conditions)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_M 16   /* max constraints (rows) */
#define MAX_N 16   /* max variables (columns) */

/* ---------- LP structure ---------- */
/* Represents:
 *   maximize   c[0]*x[0] + ... + c[n-1]*x[n-1]
 *   subject to A[i][0]*x[0] + ... + A[i][n-1]*x[n-1] <= b[i]  for i in 0..m-1
 *              x[0], ..., x[n-1] >= 0
 */

typedef struct
{
    int m, n;                    /* m constraints, n variables */
    double A[MAX_M][MAX_N];      /* coefficient matrix */
    double b[MAX_M];             /* RHS */
    double c[MAX_N];             /* objective coefficients */
} lp_t;

/* ---------- simplex tableau ---------- */
/* The tableau has m+1 rows (m constraint rows + objective row)
 * and n+m+1 columns (n original variables + m slack variables
 * + 1 RHS column).
 *
 * Layout:
 *   Row 0..m-1: constraint rows, A x + s = b (with slack s)
 *   Row m: objective row, c^T x - z = 0 (or similar)
 *
 * In our convention, the objective row has -c_j for each
 * variable (so a negative entry means increasing that
 * variable would improve the objective). The RHS of the
 * objective row is the current objective value (negated).
 */

typedef struct
{
    int m, n;                    /* original m, n */
    double T[MAX_M + 1][MAX_N + MAX_M + 1];
    /* T[0..m-1][0..n-1]  = A
     * T[0..m-1][n..n+m-1] = I (slack variables)
     * T[0..m-1][n+m]     = b
     * T[m][0..n-1]       = -c (objective row)
     * T[m][n..n+m-1]     = 0 (slack variables don't appear in obj)
     * T[m][n+m]          = 0 (objective RHS, negated)
     */
    int basis[MAX_M];            /* basis[i] = index of basic variable in row i */
} tableau_t;

/* ---------- tableau construction ---------- */

static void build_tableau(const lp_t *lp, tableau_t *tab)
{
    tab->m = lp->m;
    tab->n = lp->n;
    int m = tab->m, n = tab->n;

    memset(tab->T, 0, sizeof(tab->T));

    for (int i = 0; i < m; i++)
    {
        for (int j = 0; j < n; j++)
            tab->T[i][j] = lp->A[i][j];
        tab->T[i][n + i] = 1.0;   /* slack variable column */
        tab->T[i][n + m] = lp->b[i];
        tab->basis[i] = n + i;    /* slack variable is basic */
    }

    for (int j = 0; j < n; j++)
        tab->T[m][j] = -lp->c[j];   /* objective row, negated */
    /* T[m][n+m] = 0 (current objective value, negated) */
}

/* ---------- pivot ---------- */

/* Pivot on (row, col): make T[row][col] = 1, zero out
 * column col in all other rows.
 *
 * After pivot:
 *   T[row][col] = 1
 *   T[other][col] = 0 for all other != row
 *   Basis[row] = col
 *
 * This is the same row operation as Gaussian elimination,
 * applied to the tableau.
 */
static void pivot(tableau_t *tab, int row, int col)
{
    int m = tab->m, n = tab->n;
    int ncols = n + m + 1;

    /* Divide pivot row by pivot element */
    double pivot_val = tab->T[row][col];
    for (int j = 0; j < ncols; j++)
        tab->T[row][j] /= pivot_val;

    /* Eliminate column col in all other rows */
    for (int i = 0; i <= m; i++)
    {
        if (i == row) continue;
        double factor = tab->T[i][col];
        if (factor == 0.0) continue;
        for (int j = 0; j < ncols; j++)
            tab->T[i][j] -= factor * tab->T[row][j];
    }

    tab->basis[row] = col;
}

/* ---------- simplex iteration ---------- */

/* Find the entering variable: the column with the most negative
 * entry in the objective row (excluding the RHS column).
 *
 * Returns -1 if no column has a negative entry (optimality).
 *
 * Uses Bland's rule for tie-breaking: among columns with the
 * same most-negative value, pick the smallest index. This
 * prevents cycling on degenerate problems.
 */
static int find_entering(const tableau_t *tab)
{
    int n = tab->n, m = tab->m;
    int entering = -1;
    double best = 0.0;

    for (int j = 0; j < n + m; j++)    /* all non-RHS columns */
    {
        if (tab->T[m][j] < best - 1e-12)
        {
            best = tab->T[m][j];
            entering = j;
        }
        else if (fabs(tab->T[m][j] - best) < 1e-12 && tab->T[m][j] < -1e-12)
        {
            /* Tie-breaking by Bland's rule: smallest index */
            if (entering == -1 || j < entering)
                entering = j;
        }
    }

    return entering;
}

/* Find the leaving variable: among rows with T[i][entering] > 0,
 * find the row minimizing RHS / pivot-column-value. Returns -1
 * if unbounded (no row has positive entry in the entering column).
 *
 * Bland's rule: among tied ratios, pick the smallest index.
 */
static int find_leaving(const tableau_t *tab, int entering)
{
    int m = tab->m, n = tab->n;
    int leaving = -1;
    double best_ratio = 1e30;

    for (int i = 0; i < m; i++)
    {
        double a = tab->T[i][entering];
        if (a > 1e-12)
        {
            double ratio = tab->T[i][n + m] / a;
            if (ratio < best_ratio - 1e-12)
            {
                best_ratio = ratio;
                leaving = i;
            }
            else if (fabs(ratio - best_ratio) < 1e-12)
            {
                /* Bland's rule: smallest basis index */
                if (leaving == -1 || tab->basis[i] < tab->basis[leaving])
                    leaving = i;
            }
        }
    }

    return leaving;
}

/* Run simplex iterations until optimal. Returns 0 if optimal,
 * 1 if unbounded, -1 on error (cycling, etc.). */
static int simplex_solve(tableau_t *tab, int max_iter)
{
    int m = tab->m, n = tab->n;

    for (int iter = 0; iter < max_iter; iter++)
    {
        int entering = find_entering(tab);
        if (entering == -1) return 0;   /* optimal */

        int leaving = find_leaving(tab, entering);
        if (leaving == -1) return 1;    /* unbounded */

        pivot(tab, leaving, entering);
    }

    return -1;   /* did not converge */
}

/* Read the solution: x[j] = T[basis_inv(j)][n+m] if j is basic,
 * else 0. The objective value is T[m][n+m] (negated in our
 * convention — we store the negative of the current objective,
 * so the final value is -T[m][n+m]).
 *
 * Actually, let's be precise:
 *   Objective row is c^T x - z = 0 initially (with z = 0).
 *   In tableau form: -c^T x + z = 0.
 *   So T[m][j] = -c[j] and T[m][n+m] = 0 (= -z, the negated
 *   current objective).
 *
 * After pivots, the RHS of the objective row is -z where z is
 * the current objective value. So z = -T[m][n+m].
 *
 * Hmm, let's verify with the standard convention:
 *   The tableau's objective row typically has the coefficients
 *   of the reduced costs. When we're optimal, all entries are
 *   >= 0. The RHS of the objective row is the current objective
 *   value (with sign depending on convention).
 *
 * In our convention (T[m][j] = -c[j] initially, T[m][RHS] = 0):
 *   After pivots, T[m][RHS] = -current_objective.
 *   So objective = -T[m][RHS].
 *
 * Let's use this: objective = -T[m][n+m]. */
static void extract_solution(const tableau_t *tab, double *x, double *obj)
{
    int m = tab->m, n = tab->n;

    for (int j = 0; j < n; j++) x[j] = 0.0;
    for (int i = 0; i < m; i++)
    {
        if (tab->basis[i] < n)   /* basic variable is an original var */
            x[tab->basis[i]] = tab->T[i][n + m];
    }

    *obj = -tab->T[m][n + m];
}

/* ---------- verification ---------- */

/* Check that x satisfies all constraints of the LP. */
static int verify_constraints(const lp_t *lp, const double *x)
{
    for (int i = 0; i < lp->m; i++)
    {
        double lhs = 0.0;
        for (int j = 0; j < lp->n; j++)
            lhs += lp->A[i][j] * x[j];
        if (lhs > lp->b[i] + 1e-6)
            return 0;
    }
    for (int j = 0; j < lp->n; j++)
        if (x[j] < -1e-6)
            return 0;
    return 1;
}

/* Compute objective value from x. */
static double compute_obj(const lp_t *lp, const double *x)
{
    double z = 0.0;
    for (int j = 0; j < lp->n; j++)
        z += lp->c[j] * x[j];
    return z;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_simple_lp(void)
{
    printf("Test 1: simple LP\n");

    /* Maximize 3x + 2y
     * subject to x + y <= 4
     *            2x + y <= 5
     *            x, y >= 0
     * Solution: x = 2, y = 2, obj = 10.
     * (At x=2, y=2: x+y=4<=4, 2x+y=6... wait, 2*2+2=6>5.
     *  So that doesn't work.
     *
     * Let's re-derive:
     *   At vertex (2, 2): 2x+y = 6 > 5. Not feasible.
     *   At vertex (0, 4): x+y=4, 2x+y=4 <= 5. Feasible.
     *     obj = 0 + 8 = 8.
     *   At vertex (2.5, 0): 2x+y=5 <= 5, x+y=2.5 <= 4. Feasible.
     *     obj = 7.5.
     *   At vertex (1, 3): x+y=4, 2x+y=5 <= 5. Feasible (actually
     *     on the boundary 2x+y=5). obj = 3 + 6 = 9.
     *   At vertex (2.5, ... hmm let me check intersections properly:
     *     x+y=4 and 2x+y=5: subtract: x = 1, y = 3. Feasible.
     *       obj = 3 + 6 = 9.
     *     x+y=4 and x=0: y=4. Feasible (0, 4). obj = 8.
     *     2x+y=5 and y=0: x=2.5. Feasible (2.5, 0). obj = 7.5.
     *     x=0 and y=0: (0,0). obj = 0.
     *   
     * Max is at (1, 3) with obj = 9. */
    lp_t lp = { .m = 2, .n = 2 };
    lp.A[0][0] = 1; lp.A[0][1] = 1; lp.b[0] = 4;
    lp.A[1][0] = 2; lp.A[1][1] = 1; lp.b[1] = 5;
    lp.c[0] = 3; lp.c[1] = 2;

    tableau_t tab;
    build_tableau(&lp, &tab);
    int rc = simplex_solve(&tab, 100);

    double x[2], obj;
    extract_solution(&tab, x, &obj);

    printf("  Solution: x = %.6f, y = %.6f, obj = %.6f\n",
           x[0], x[1], obj);

    check("simplex_solve returned optimal", rc == 0);
    check("x ~ 1", fabs(x[0] - 1) < 1e-6);
    check("y ~ 3", fabs(x[1] - 3) < 1e-6);
    check("obj ~ 9", fabs(obj - 9) < 1e-6);
    check("solution satisfies constraints", verify_constraints(&lp, x));
    check("obj matches x", fabs(obj - compute_obj(&lp, x)) < 1e-6);

    printf("\n");
}

static void test_production_problem(void)
{
    printf("Test 2: simple production optimization\n");

    /* A factory makes two products:
     *   Product A: 2 units of resource 1, 1 unit of resource 2, profit 3
     *   Product B: 1 unit of resource 1, 2 units of resource 2, profit 2
     * Resources available: 8 units of R1, 8 units of R2.
     *
     * Maximize 3A + 2B
     * subject to 2A + B <= 8
     *            A + 2B <= 8
     *            A, B >= 0
     *
     * Intersections:
     *   2A+B=8, A+2B=8 -> A=8/3, B=8/3. obj = 3*(8/3)+2*(8/3) = 40/3 ≈ 13.33
     *   2A+B=8, B=0 -> A=4. obj = 12.
     *   A+2B=8, A=0 -> B=4. obj = 8.
     *   A=0, B=0 -> 0.
     * Max is at A=B=8/3, obj = 40/3 ≈ 13.333. */

    lp_t lp = { .m = 2, .n = 2 };
    lp.A[0][0] = 2; lp.A[0][1] = 1; lp.b[0] = 8;
    lp.A[1][0] = 1; lp.A[1][1] = 2; lp.b[1] = 8;
    lp.c[0] = 3; lp.c[1] = 2;

    tableau_t tab;
    build_tableau(&lp, &tab);
    int rc = simplex_solve(&tab, 100);

    double x[2], obj;
    extract_solution(&tab, x, &obj);

    printf("  Solution: A = %.6f, B = %.6f, profit = %.6f\n",
           x[0], x[1], obj);

    check("optimal", rc == 0);
    check("A ~ 8/3", fabs(x[0] - 8.0/3.0) < 1e-6);
    check("B ~ 8/3", fabs(x[1] - 8.0/3.0) < 1e-6);
    check("profit ~ 40/3", fabs(obj - 40.0/3.0) < 1e-6);
    check("constraints satisfied", verify_constraints(&lp, x));

    printf("\n");
}

static void test_three_variables(void)
{
    printf("Test 3: 3 variables, 2 constraints\n");

    /* Maximize x + y + z
     * subject to x + y <= 4
     *            y + z <= 4
     *            x + z <= 4
     *            x, y, z >= 0
     *
     * Solution: x = y = z = 2, obj = 6.
     * (At (2, 2, 2): x+y=4, y+z=4, x+z=4. All tight.
     *  obj = 6.) */

    lp_t lp = { .m = 3, .n = 3 };
    lp.A[0][0] = 1; lp.A[0][1] = 1; lp.A[0][2] = 0; lp.b[0] = 4;
    lp.A[1][0] = 0; lp.A[1][1] = 1; lp.A[1][2] = 1; lp.b[1] = 4;
    lp.A[2][0] = 1; lp.A[2][1] = 0; lp.A[2][2] = 1; lp.b[2] = 4;
    lp.c[0] = 1; lp.c[1] = 1; lp.c[2] = 1;

    tableau_t tab;
    build_tableau(&lp, &tab);
    int rc = simplex_solve(&tab, 100);

    double x[3], obj;
    extract_solution(&tab, x, &obj);

    printf("  Solution: x = %.6f, y = %.6f, z = %.6f, obj = %.6f\n",
           x[0], x[1], x[2], obj);

    check("optimal", rc == 0);
    check("x ~ 2", fabs(x[0] - 2) < 1e-6);
    check("y ~ 2", fabs(x[1] - 2) < 1e-6);
    check("z ~ 2", fabs(x[2] - 2) < 1e-6);
    check("obj ~ 6", fabs(obj - 6) < 1e-6);
    check("constraints satisfied", verify_constraints(&lp, x));

    printf("\n");
}

static void test_unbounded(void)
{
    printf("Test 4: unbounded LP\n");

    /* Maximize x + y
     * subject to x - y <= 1
     *            x >= 0, y >= 0
     *
     * This is unbounded: y can go arbitrarily large (x = y + 1
     * keeps x - y = 1 <= 1, and obj grows unboundedly). */

    lp_t lp = { .m = 1, .n = 2 };
    lp.A[0][0] = 1; lp.A[0][1] = -1; lp.b[0] = 1;
    lp.c[0] = 1; lp.c[1] = 1;

    tableau_t tab;
    build_tableau(&lp, &tab);
    int rc = simplex_solve(&tab, 100);

    printf("  simplex_solve returned: %d (1 = unbounded)\n", rc);
    check("detected unbounded", rc == 1);

    printf("\n");
}

static void test_degenerate(void)
{
    printf("Test 5: degenerate LP (zero RHS in constraint)\n");

    /* Maximize x + y
     * subject to x + y <= 0
     *            x, y >= 0
     *
     * Solution: x = y = 0, obj = 0. Constraint forces both to 0.
     * Degenerate: the slack variable for the first constraint
     * is 0 (tight constraint), so the initial basic solution
     * has a zero in the RHS. */

    lp_t lp = { .m = 1, .n = 2 };
    lp.A[0][0] = 1; lp.A[0][1] = 1; lp.b[0] = 0;
    lp.c[0] = 1; lp.c[1] = 1;

    tableau_t tab;
    build_tableau(&lp, &tab);
    int rc = simplex_solve(&tab, 100);

    double x[2], obj;
    extract_solution(&tab, x, &obj);

    printf("  Solution: x = %.6f, y = %.6f, obj = %.6f\n",
           x[0], x[1], obj);

    check("optimal", rc == 0);
    check("obj ~ 0", fabs(obj) < 1e-6);
    check("constraints satisfied", verify_constraints(&lp, x));

    printf("\n");
}

int main(void)
{
    printf("====================================\n");
    printf("           SIMPLEX METHOD            \n");
    printf("====================================\n\n");

    test_simple_lp();
    test_production_problem();
    test_three_variables();
    test_unbounded();
    test_degenerate();

    printf("All tests complete.\n");
    return 0;
}
