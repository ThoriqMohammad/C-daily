# Day 104 — simplex_method

The **simplex algorithm** for linear programming: maximize a
linear objective subject to linear constraints. Walks the
vertices of a polytope, improving the objective at each step,
until optimal.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o simplex simplex.c -lm
./simplex
```

The `-lm` is for `fabs`.

## How it works

### Linear programming

An LP has three parts:

- **Variables** `x_1, ..., x_n`, all `>= 0`.
- **Constraints** `A x <= b` — linear inequalities.
- **Objective** `c^T x` — maximize (or minimize; minimize is
  equivalent to maximize `-c^T x`).

The **feasible region** (all points satisfying the constraints
and nonnegativity) is a **convex polytope**. Because the
objective is linear, its maximum is attained at a **vertex**
of the polytope.

The simplex algorithm walks from vertex to vertex:

1. Start at a feasible vertex (usually the origin `x = 0`,
   if all `b >= 0`).
2. Move to an **adjacent vertex** that improves the objective
   (a "pivot").
3. Repeat until no adjacent vertex improves.
4. That vertex is optimal.

### Standard form

To apply simplex, convert `Ax <= b` into equality form by
adding **slack variables**:

```
A x + s = b,   x >= 0,   s >= 0
```

The slack `s_i` is the "unused capacity" in constraint `i`.
The LP now has `n + m` variables (n original, m slack).

### The tableau

The tableau is the `(m + 1) × (n + m + 1)` matrix:

```
[ A  | I | b ]     (constraint rows, m rows)
[ -c | 0 | 0 ]     (objective row)
```

- Left block (`m × n`): original coefficient matrix `A`.
- Middle block (`m × m`): identity `I` for slack variables.
- Right column: RHS `b`.
- Bottom row: negated objective coefficients `-c`.

The current **basis** is the set of variables that can be
nonzero. Initially, the slack variables are basic (the
origin is the initial vertex).

### A pivot

The pivot step:

1. **Entering variable**: find the most negative entry
   in the objective row (excluding the RHS). This column
   represents a variable whose increase improves the
   objective. If no entry is negative, we're optimal.
2. **Leaving variable**: for each row with a positive
   entry in the entering column, compute ratio = RHS /
   entry. The row with the minimum ratio leaves the basis.
   If no row has positive entry, the LP is unbounded.
3. **Row operations**: divide the leaving row by the pivot
   element (make it 1), then subtract multiples from all
   other rows to zero out the entering column.

The pivot is the same operation as Gaussian elimination's
row reduction (Day 102), applied to the tableau.

### Bland's rule

In degenerate cases (multiple constraints tight at the same
vertex), naive tie-breaking can cycle. Bland's rule says:
break ties by smallest index (for both entering and leaving
variables). This guarantees termination.

### Example: a 2-variable LP

Maximize `3x + 2y` subject to `x + y <= 4`, `2x + y <= 5`,
`x, y >= 0`.

Initial tableau:

```
[ 1  1  1  0 | 4 ]    row 0: x + y + s1 = 4
[ 2  1  0  1 | 5 ]    row 1: 2x + y + s2 = 5
[-3 -2  0  0 | 0 ]    objective row
```

Initial basis: `s1, s2`. Objective = 0 at `(0, 0)`.

Iteration 1:
- Entering: column 0 (x), since `-3 < -2 < 0`.
- Leaving: ratios 4/1 = 4 (row 0), 5/2 = 2.5 (row 1). Min = 2.5 → row 1 leaves.
- Pivot on (row 1, col 0).

After pivot:

```
[ 0   0.5  1  -0.5 | 1.5 ]   row 0
[ 1   0.5  0   0.5 | 2.5 ]   row 1 (x basic)
[ 0  -0.5  0   1.5 | 7.5 ]   objective
```

Now `x = 2.5`, `s1 = 1.5`, `y = 0`. Objective = 7.5.

Iteration 2:
- Entering: column 1 (y), since `-0.5 < 0`.
- Leaving: row 0 has `0.5`, ratio `1.5/0.5 = 3`. Row 1 has `0.5`, ratio `2.5/0.5 = 5`. Min = 3 → row 0 leaves.
- Pivot on (row 0, col 1).

After pivot:

```
[ 0   1   2  -1   | 3 ]     row 0 (y basic)
[ 1   0  -1   1   | 1 ]     row 1 (x basic)
[ 0   0   1   1   | 9 ]     objective
```

Now `x = 1`, `y = 3`, `s1 = 0`, `s2 = 0`. Objective = 9.

Objective row has no negative entries → optimal.

Check: `x=1, y=3` gives `x+y = 4 <= 4` ✓, `2x+y = 5 <= 5` ✓.
Objective `3*1 + 2*3 = 9` ✓.

## Tests

The self-tests print `ok`/`FAIL`. There are 5 tests with ~25
assertions.

| Test | What it verifies |
|------|------------------|
| 1. Simple LP | 2-variable LP: max 3x+2y s.t. x+y≤4, 2x+y≤5 → x=1, y=3, obj=9 |
| 2. Production | 2 products, 2 resources: max 3A+2B s.t. 2A+B≤8, A+2B≤8 → A=B=8/3, obj=40/3 |
| 3. Three variables | 3-variable LP: max x+y+z s.t. x+y≤4, y+z≤4, x+z≤4 → x=y=z=2, obj=6 |
| 4. Unbounded | LP with no upper bound → detected as unbounded |
| 5. Degenerate | LP with zero RHS → still optimal at (0, 0) |

Test 4 verifies unbounded detection: when no row has a
positive entry in the entering column, `find_leaving`
returns -1, and `simplex_solve` returns 1 (unbounded).

Test 5 is a degenerate case: `x + y <= 0` forces `x = y = 0`
at the optimum. The constraint is tight (slack = 0), and
the initial basis has a zero in the RHS. Bland's rule ensures
the algorithm terminates even in this case.

## Implementation notes

- **Standard form only.** This demo assumes `b >= 0`, so
  `x = 0` is feasible (the "primal feasible" case). For
  infeasible problems (some `b < 0`), you'd need
  **two-phase simplex**: add artificial variables, minimize
  their sum, then switch to the real objective. Not
  implemented.

- **Full tableau, not revised simplex.** The demo keeps the
  full `(m+1) × (n+m+1)` tableau and does row operations on
  all entries. **Revised simplex** stores only the basis
  inverse and recomputes columns on demand — faster for
  large LPs, more complex to implement. For small demos,
  the full tableau is simpler.

- **Bland's rule for tie-breaking.** When multiple columns
  have the most negative objective entry, or multiple rows
  have the same minimum ratio, the demo picks the smallest
  index. This prevents cycling on degenerate problems.
  Without Bland's rule, some LPs can cycle forever
  (though such examples are carefully constructed and rare).

- **Objective row convention.** The demo stores `-c` in the
  objective row (not `c`). When optimal, the objective row
  has all non-negative entries. The current objective value
  is `-T[m][n+m]` (the negative of the RHS). This matches the
  standard convention in most LP textbooks.

- **Float tolerance `1e-12`.** Comparisons like
  `T[m][j] < -1e-12` (for entering variable) and
  `T[i][entering] > 1e-12` (for leaving) use a small
  epsilon to handle floating-point noise. Without
  tolerance, tiny numerical errors could cause spurious
  pivots.

- **The unbounded check.** If the entering variable's
  column has no positive entry in any constraint row,
  the variable can increase indefinitely without violating
  constraints → the objective is unbounded. This is
  correct: adding more of the variable always improves the
  objective (because its objective coefficient is negative
  in our convention), and no constraint limits it.

- **No phase 1 for infeasibility.** If the LP is infeasible
  (no point satisfies all constraints), the demo would not
  detect it properly (it assumes `b >= 0` so `x = 0` is
  feasible). A full simplex implementation checks
  feasibility first (phase 1), and if infeasible, reports
  that. Not implemented.

- **The production problem is a classic textbook example.**
  "Two products, two resources, linear profit" is the
  canonical LP intro. The solution (`A = B = 8/3`,
  profit `40/3`) is exact and easy to verify. The
  demo uses it as Test 2.

- **Test 3 is a 3-variable LP with a symmetric optimum.**
  The constraints are cyclic (`x+y`, `y+z`, `x+z`), so
  by symmetry the optimum is at `x = y = z`. This makes
  the test easy to verify (all three variables equal).
  The simplex algorithm finds it without knowing about
  symmetry.

- **`simplex_solve` returns an int** (0 for optimal, 1 for
  unbounded, -1 for iteration limit exceeded). This is a
  common pattern for solver functions: return value encodes
  status, output via pointer arguments. The demo's callers
  check the return value before using the solution.

- **`extract_solution` reads the basic variable values from
  the RHS column.** For each row `i`, `basis[i]` is the
  variable that's basic in row `i`. Its value is `T[i][n+m]`.
  Non-basic variables are 0. This is the standard way to
  read a simplex tableau's solution.

- **The objective value is `-T[m][n+m]`.** Because the
  objective row stores `-c` initially (not `c`), and each
  pivot maintains the relation `(current objective) +
  (entries) = (RHS)`, the RHS of the objective row equals
  the negative of the current objective. Negating gives
  the current objective value.

## What you can extend

- **Two-phase simplex**: handle `b < 0` by adding artificial
  variables, solving phase 1 (minimize artificial sum), then
  phase 2 (real objective). Necessary for general LPs.
- **Revised simplex**: store basis inverse (LU factorization,
  Day 102), recompute columns on demand. Faster for large LPs.
- **Dual simplex**: when constraints change (add or remove a
  row), re-optimize from the existing basis rather than
  starting over. Used in dynamic programming and
  sensitivity analysis.
- **Sensitivity analysis**: how does the optimum change when
  the RHS or objective coefficients change? Compute the
  "shadow prices" (dual values) from the final tableau.
- **Integer programming**: add constraints that some
  variables must be integers. Use branch-and-bound:
  solve LP relaxation, if fractional, branch on a
  variable's value, recurse. NP-hard in general.
- **Interior-point methods**: Karmarkar's algorithm (1984).
  Polynomial worst-case complexity, different path to
  the optimum (through the interior, not along vertices).
  Often faster than simplex for large LPs.
- **LP file format**: parse `.lp` files (CPLEX format)
  or `.mps` files (standard LP format) instead of
  hardcoded inputs. Makes the tool more useful.
- **Visualization**: for 2D LPs, draw the feasible region
  and simplex path (vertices visited in order). Shows
  the algorithm in action.
- **Compare with `scipy.optimize.linprog`**: verify
  the same LPs give the same optima. The scipy version
  uses different underlying solvers (HiGHS), so slight
  numerical differences are expected but optima should
  match to ~1e-6.

## Assumptions to verify

- **All `b >= 0`.** The demo assumes the origin is feasible
  (initial basis = slack variables). If some `b < 0`, the
  initial basis is infeasible and the simplex algorithm
  would need phase 1. The test LPs all have `b >= 0`.
- **The LP is bounded above.** For unbounded LPs, the
  algorithm detects unboundedness (returns 1). Test 4
  verifies this.
- **No degenerate cycling.** Bland's rule prevents cycling
  on degenerate vertices. The demo implements Bland's
  rule (smallest-index tie-breaking for both entering and
  leaving). Test 5 has a degenerate optimum and passes.
- **Float tolerance is sufficient.** The `1e-12` tolerance
  handles rounding errors for small LPs (coefficients
  around 1-10). For badly-scaled LPs (huge or tiny
  coefficients), relative tolerance would be better.
  The test LPs are well-scaled.
- **The tableau is `(MAX_M+1) × (MAX_N+MAX_M+1)`.** For
  `MAX_M = MAX_N = 16`, that's a 17 × 33 array of doubles.
  Memory is ~4.5 KB per tableau. Fine for small LPs.
  Larger problems need dynamic allocation.
- **`m >= 1` and `n >= 1`.** The demo assumes at least one
  constraint and one variable. Edge cases (n=0 or m=0)
  are not handled.
- **`m + n <= 32`.** Because the tableau has
  `n + m + 1` columns and `MAX_N + MAX_M = 32`. Larger
  LPs would overflow the fixed arrays.
- **No exact arithmetic.** Coefficients are `double`-precision.
  For integer LPs with large coefficients, this can lose
  accuracy. Exact simplex (using rationals, Day 43-like)
  exists but is slower.
- **The objective is maximization.** Minimization is
  handled by negating the objective (`-c`), then
  maximizing. The demo doesn't have a `minimize` mode.
- **`simplex_solve` iterates until optimal** (or unbounded,
  or max_iter). If the LP is feasible but the simplex
  algorithm can't converge (rare with Bland's rule),
  it returns -1 after `max_iter` iterations. Tests use
  `max_iter = 100`, which is plenty for the test LPs.

## Commit message

```
Day 104: simplex_method — linear programming via tableau pivot
```
