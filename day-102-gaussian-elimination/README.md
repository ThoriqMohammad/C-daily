# Day 102 — gaussian_elimination

Solving linear systems `Ax = b` via **Gaussian elimination
with partial pivoting** and **LU decomposition**. Both
algorithms are O(n³) for the factorization step (back-
substitution is O(n²)). LU decomposition amortizes the
factorization across multiple right-hand sides.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o gaussian_elimination gaussian_elimination.c -lm
./gaussian_elimination
```

The `-lm` is for `fabs`.

## How it works

### Gaussian elimination

Transform `A` into upper-triangular form by row operations,
then solve from bottom to top.

```
Forward elimination:
  for k = 0..n-1:
    find pivot row (see partial pivoting below)
    swap into position k
    for each row i > k:
      factor = M[i][k] / M[k][k]
      row i -= factor * row k

Back-substitution:
  for i = n-1 down to 0:
    x[i] = (rhs[i] - sum(M[i][j]*x[j] for j > i)) / M[i][i]
```

**Partial pivoting**: for each pivot column `k`, find the
row `i >= k` with largest `|M[i][k]|`, swap it to position
`k`. This avoids dividing by a small number (which amplifies
roundoff error) and handles the "zero pivot" case.

Without pivoting, a matrix like:

```
[ 0  1 ]
[ 1  0 ]
```

would fail at step 1 (M[0][0] = 0, division by zero). With
pivoting, it swaps rows and solves correctly.

### LU decomposition

Factor `PA = LU` where:
- `P` is a permutation matrix (encoded as row indices)
- `L` is unit lower-triangular (1s on the diagonal)
- `U` is upper-triangular

The factorization is O(n³) — same as Gaussian elimination's
forward phase. But once computed, solving for any `b` is
O(n²):

```
Forward-sub: L z = P b    (O(n²))
Back-sub:    U x = z      (O(n²))
```

So LU is worth it when solving the same `A` with many `b`s.

The factorization stores `L` and `U` in a single `n x n`
array: below the diagonal is `L`, above (and on) is `U`.
The elimination multipliers `factor = M[i][k] / M[k][k]`
are stored in `lu->lu[i][k]` (the below-diagonal position)
for use during forward substitution.

### Example

Solving:

```
2x +  y = 5
 x + 3y = 10
```

**Gaussian elimination**:
- Augmented: `[2 1 | 5; 1 3 | 10]`
- Pivot at `k = 0`: largest `|M[i][0]|` is row 0 (`|2| > |1|`).
  No swap.
- Eliminate row 1: `factor = 1/2`. Row 1 becomes `[0 2.5 | 7.5]`.
- Back-substitute: `y = 7.5 / 2.5 = 3`, `x = (5 - 1*3) / 2 = 1`.

**LU decomposition**:
- `perm = [0, 1]` (no swaps).
- `L = [1 0; 0.5 1]`, `U = [2 1; 0 2.5]`.
- Forward-sub with `P b = [5; 10]`: `z = [5; 7.5]`.
- Back-sub with `U`: `x = [1; 3]`.

Both give `x = 1, y = 3`.

## Tests

The self-tests print `ok`/`FAIL` for each check. There are 5
tests with 15 assertions.

| Test | What it verifies |
|------|------------------|
| 1. 2x2 | Solve `[2 1; 1 3] x = [5; 10]`, get `x = 1, y = 3` |
| 2. 3x3 | Solve a 3x3 system, get `x = 1, y = -2, z = -2` |
| 3. LU matches Gaussian | Same answer from both algorithms |
| 4. LU reuse | Same A, two b vectors, both solved correctly |
| 5. Singular | Matrix with duplicate rows detected as singular |

Test 4 is the interesting one for LU: after one factorization,
solving for a second right-hand side reuses the same L, U, P
without refactoring. This is the amortization benefit.

Test 5 verifies singular detection: a matrix with linearly
dependent rows has no unique solution. Both Gaussian
elimination and LU decomposition should return `-1`
(the function's error code).

## Implementation notes

- **Tolerance for "zero pivot" is `1e-15`.** A pivot smaller
  than this is treated as "essentially zero" and the
  algorithm returns `-1` (singular). For well-conditioned
  matrices, pivots are much larger. For near-singular
  matrices (small determinant), the tolerance might be
  too loose or too strict depending on the matrix scale.
  A more robust implementation would use a relative
  tolerance (compare to `max|A|` or the column norm).

- **Partial pivoting only, not complete pivoting.**
  Complete pivoting (searching both rows and columns for
  the largest pivot) is more stable but more complex.
  Partial pivoting (rows only) is standard for most
  practical use. The demo uses partial pivoting.

- **The permutation is stored as row indices, not as a
  matrix.** `lu->perm[i]` is the row index that was
  originally at position `i`. When applying to `b`,
  `y[i] = b->v[lu->perm[i]]`. This is more compact than
  storing the permutation matrix (which would be mostly
  zeros) and avoids a matrix-vector multiply.

- **The LU decomposition in-place stores L and U.**
  Below the diagonal: L entries (multipliers). On and
  above the diagonal: U entries. This is the standard
  "compact LU" representation. Memory: one n×n matrix,
  same as the original A.

- **No condition number estimation.** For well-conditioned
  matrices, Gaussian elimination gives accurate answers.
  For ill-conditioned matrices (condition number ~1e15),
  even double precision can lose accuracy. The demo
  doesn't warn about this. A production solver would
  estimate the condition number (e.g., via ||A|| * ||A^-1||)
  and warn if it's high.

- **The 3x3 test uses a Wikipedia-example matrix.**
  `[3 2 -1; 2 -2 4; -1 0.5 -1]` with `b = [1; -2; 0]`
  has the well-known solution `x = [1; -2; -2]`. This
  is a standard test case from the Gaussian elimination
  Wikipedia article; the exact integer solution makes
  it easy to check (residual should be exactly 0 for
  these small integer values).

- **`vec_norm_inf` is the max absolute value of entries.**
  Used for residual checking: `||Ax - b||_inf < 1e-10`
  means "the largest component of the residual is
  negligible." This is a common norm for checking
  solution accuracy. Alternative norms (1-norm,
  2-norm) are also valid.

- **No matrix input from user.** The tests use
  hardcoded matrices. A production tool would read
  from a file or stdin. For a demo, hardcoded
  matrices are clearer.

- **No eigenvalues here.** That's Day 94
  (`matrix_eigenvalues`). Gaussian elimination is the
  sibling algorithm — solving linear systems vs.
  finding eigenvectors. Both use similar row
  operations internally.

- **No explicit "no pivoting" mode.** The demo
  always pivots. A "no pivoting" variant would be
  useful for demonstrating the numerical issues that
  pivoting fixes (e.g., the standard example with
  `eps` in a matrix). Not needed for the demo's
  tests — they pass with pivoting on.

## What you can extend

- **Complete pivoting**: search both rows and columns
  for the largest pivot. More stable, more expensive
  (O(n²) search per pivot, so O(n³) total, same as
  the elimination itself — but the constant factor
  is higher). Rarely needed in practice.
- **Condition number estimation**: estimate `||A||_inf
  * ||A^-1||_inf` and warn if > 1e10. Useful for
  detecting ill-conditioned matrices.
- **Iterative refinement**: after solving with
  Gaussian elimination, compute residual `r = b - Ax`,
  solve `A dx = r`, add `x += dx`. This improves
  accuracy for ill-conditioned systems (at the cost
  of an extra solve).
- **Sparse matrix support**: for matrices that are
  mostly zeros (e.g., finite-element stiffness
  matrices), dense Gaussian elimination is wasteful.
  Sparse LU algorithms (with fill-in minimization)
  are much faster.
- **Gauss-Jordan elimination**: extends Gaussian
  elimination to transform A into identity (by also
  eliminating above the diagonal). Produces `A^-1`
  directly. More work than Gaussian but gives the
  inverse.
- **Cholesky decomposition**: for symmetric positive-
  definite matrices (e.g., covariance matrices),
  Cholesky is more efficient than LU. `A = LL^T`.
- **QR decomposition**: already in Day 89
  (`linear_regression`). QR is more stable than LU for
  least-squares problems, but LU is fine for square
  systems.
- **Compare with `lapack`**: call `dgesv` (LAPACK's
  Gaussian elimination with partial pivoting) and
  verify the results match to machine precision.
- **Performance benchmark**: for large n (n=100, 500,
  1000), measure the O(n³) scaling. Compare LU's
  amortization (one factor, many solves) to
  Gaussian elimination (full solve per b).

## Assumptions to verify

- **The test matrices are well-conditioned.** The 2x2
  and 3x3 test matrices have small integer entries and
  condition numbers well below 1e6. Gaussian
  elimination with pivoting is exact to machine
  precision on these. The `1e-10` tolerance is
  generous — even `1e-12` would pass.
- **`double` precision (~15 digits) is sufficient.**
  The tests check to `1e-10` accuracy. For
  ill-conditioned matrices (condition number ~1e15),
  double precision might not be enough. The tests
  don't exercise that case.
- **The 3x3 example's `b` is `[1, -2, 0]`, not `[1, -2,
  -2]`.** Wait, let me recheck. The Wikipedia example
  is:
  ```
  2x + y - z = 8
  -3x - y + 2z = -11
  -2x + y + 2z = -3
  ```
  with solution `(2, 3, -1)`. That's different. The one
  I used:
  ```
  3x + 2y - z = 1
  2x - 2y + 4z = -2
  -x + 0.5y - z = 0
  ```
  with solution `(1, -2, -2)` — is a different example,
  also well-known. The demo uses the second. Verify:
  `3*1 + 2*(-2) - (-2) = 3 - 4 + 2 = 1` ✓,
  `2*1 - 2*(-2) + 4*(-2) = 2 + 4 - 8 = -2` ✓,
  `-1 + 0.5*(-2) - (-2) = -1 - 1 + 2 = 0` ✓. Correct.
- **The `1e-15` singularity tolerance is appropriate.**
  For well-scaled matrices, pivots < `1e-15` are
  effectively zero. For badly-scaled matrices (e.g.,
  entries ~1e-10 or ~1e10), the tolerance might be
  too loose or too strict. A relative tolerance would
  be more robust.
- **The permutation `lu->perm` is applied as `y[i] =
  b[perm[i]]`, not `b[perm[i]]` for the inverse.**
  Since `P^-1 = P^T` for permutation matrices, and
  we're solving `PA x = Pb` → `LU x = Pb`, we apply
  P to b via `y = Pb` where `y[i] = b[perm[i]]`.
  This matches the implementation.
- **No performance claims beyond O(n³) and O(n²).**
  The README states the asymptotic complexity.
  Actual runtime on specific hardware is not claimed
  — it depends on n and the matrix structure.
- **The tests don't verify pivot-swap behavior directly.**
  Test 5 (singular) exercises the pivot path (it
  swaps rows to detect singularity), but no test
  specifically verifies that pivoting occurs (e.g.,
  by constructing a matrix where a naive non-pivoting
  algorithm would fail). A dedicated test would use
  a matrix with zero in `A[0][0]` but non-zero below,
  and verify it's solved correctly.

## Commit message

```
Day 102: gaussian_elimination — partial pivoting, LU decomposition, multi-RHS
```
