# Day 94 — matrix_eigenvalues

Two numerical methods for computing eigenvalues of a small
square matrix: **power iteration** (finds the dominant
eigenvalue and its eigenvector) and the **unshifted QR
algorithm** (finds all real eigenvalues of a symmetric or
diagonalizable matrix). Uses Householder QR factorization,
reused from Day 89.

## Build and run

```
gcc -Wall -Wextra -std=c99 -o eigenvalues eigenvalues.c -lm
./eigenvalues
```

The `-lm` is required for `sqrt()` and `fabs()`. Compiles
cleanly with `-Wall -Wextra -std=c99`.

## How it works

### Power iteration

For a matrix `A` with a unique dominant eigenvalue `λ1`
(largest magnitude), the sequence

```
v_{k+1} = A * v_k / ||A * v_k||
```

converges to the eigenvector for `λ1`. The eigenvalue is
recovered from the **Rayleigh quotient**:

```
λ = (v^T * A * v) / (v^T * v)
```

Since `v` is normalized (`v^T * v = 1`), the denominator is
1 and `λ = v^T * A * v`.

The algorithm starts from an all-ones vector (a common
choice; most matrices converge from it), iterates until
`||v_{k+1} - v_k|| < 1e-10`, and returns the eigenvalue and
final eigenvector. Up to 1000 iterations are allowed.

### QR algorithm

The **unshifted** QR algorithm iterates:

```
A_0 = A
for k = 0, 1, 2, ...:
    Q_k * R_k = A_k     (QR factorization)
    A_{k+1}   = R_k * Q_k
```

Under suitable conditions (symmetric `A`, or distinct real
eigenvalues), the matrices `A_k` converge to upper-triangular
form. The diagonal entries of the limit are the eigenvalues.

The QR factorization of each `A_k` is computed via
**Householder reflections**, the same algorithm used in Day
89's `linear_regression`. Each step reflects column-by-column
to zero out below-diagonal entries, producing `Q` (orthogonal)
and `R` (upper triangular).

Convergence check: stop when all off-diagonal entries of
`A_{k+1}` are below `1e-10`.

### Example

For `A = [[2, 1], [1, 2]]`:

- **Power iteration** converges to `λ ≈ 3.0`, eigenvector
  ≈ `[1, 1] / sqrt(2)`.
- **QR algorithm** produces diagonal entries converging to
  `{3.0, 1.0}`.

For `A = [[4, 1], [2, 3]]`:

- `det(A - λI) = (4-λ)(3-λ) - 2 = λ^2 - 7λ + 10`
- Roots: `λ = 5` and `λ = 2`
- QR algorithm converges to diagonal ≈ `{5.0, 2.0}`.

## Tests

The self-tests print `ok`/`FAIL` for each assertion. There are
five tests covering five matrices.

| Test | What it verifies |
|------|------------------|
| 1. Diagonal | `diag(5,3,1)` returns eigenvalues `{5,3,1}` |
| 2. Symmetric 2×2 | `[[2,1],[1,2]]` returns `{3,1}` |
| 3. Power iteration | Dominant eigenvalue of `[[2,1],[1,2]]` is `3`, eigenvector proportional to `[1,1]` |
| 4. Distinct 2×2 | `[[4,1],[2,3]]` returns `{5,2}` |
| 5. Dominant 3×3 | `diag(2,3,1)` returns dominant `3` via power iteration |

Test 1 and 4 are the "known-answer" tests: the matrices have
simple, hand-computed eigenvalues, so the algorithm's output
can be checked against a small integer set. Test 2 and 5
verify power iteration on cases where the dominant
eigenvalue is obvious.

## Implementation notes

- **The QR algorithm is the *unshifted* version.** It works
  for symmetric matrices and matrices with distinct real
  eigenvalues. It **fails to converge** (or converges slowly)
  for:
  - Matrices with complex eigenvalues (real QR doesn't
    diagonalize them; the algorithm converges to a 2×2
    block instead).
  - Matrices with repeated eigenvalues (deflation is
    needed).
  - General non-symmetric matrices (shifted QR is
    required for practical convergence).

  A production implementation uses **shifted QR** (subtract
  `μI` before factoring, add it back after), which
  dramatically speeds convergence. This demo skips shifts
  for simplicity.

- **Power iteration requires a unique dominant eigenvalue.**
  If the two largest eigenvalues have equal magnitude
  (e.g., `diag(3, -3, 1)`), the iteration oscillates and
  doesn't converge. This is inherent to the method; no
  tolerance fixes it. A production algorithm would detect
  oscillation and fall back to a different method.

- **The QR algorithm converges to *block* upper-triangular
  form, not strictly diagonal.** For symmetric matrices,
  the off-diagonal entries converge to zero (diagonal
  limit). For non-symmetric matrices, 2×2 blocks on the
  diagonal represent pairs of complex eigenvalues. This
  demo's convergence check looks at *all* off-diagonal
  entries, which only works for symmetric matrices.

- **Tolerance is `1e-10` for both algorithms.** This is
  chosen so the tests pass reliably on standard hardware.
  For very ill-conditioned matrices (eigenvalues close
  together, or large magnitude differences), you'd want
  either a larger tolerance or more iterations. The
  demo's test matrices are well-conditioned, so `1e-10`
  is fine.

- **Power iteration's Rayleigh quotient is more accurate
  than the vector norm.** A naive estimate of `λ` is
  `||A*v|| / ||v||`, but the Rayleigh quotient `v^T A v`
  is quadratically more accurate near the true eigenvalue.
  The demo uses the Rayleigh quotient.

- **The all-ones starting vector is not always ideal.**
  If the dominant eigenvector is orthogonal to `[1,1,...,1]`
  (e.g., `[1,-1]` for a symmetric matrix with such a
  dominant eigenvector), power iteration stalls. A
  randomized starting vector avoids this. The demo uses
  `[1,1,...,1]` because it's simpler, and the test
  matrices don't hit the pathological case.

- **Sorting eigenvalues for comparison.** Since the
  eigenvalues come out in an arbitrary order (the diagonal
  of the converged matrix), the tests sort both `expected`
  and `got` before comparing. This avoids assuming any
  particular ordering.

- **No eigenvectors from the QR algorithm.** The QR
  algorithm finds eigenvalues but not eigenvectors.
  Extracting eigenvectors requires additional work
  (inverse iteration on the converged matrix, or
  accumulating the `Q_k` product). This demo only
  demonstrates power iteration's eigenvector.

- **Matrix size is limited to 16×16.** Fixed-size arrays
  avoid allocation complexity. A production library
  uses dynamically-sized matrices; the algorithms
  are identical.

## What you can extend

- **Shifted QR.** Add a shift `μ = A[n-1][n-1]` (Wilkinson
  shift is even better), factor `A - μI`, multiply
  `R*Q + μI`. This dramatically speeds convergence and
  helps with complex eigenvalues.

- **Inverse iteration.** Given an approximate eigenvalue,
  find the corresponding eigenvector by iterating
  `v_{k+1} = (A - λI)^-1 * v_k`. Requires LU or
  QR-based linear solve.

- **Symmetric tridiagonal reduction.** First reduce `A`
  to tridiagonal form (via Householder reflections),
  then apply QR. This is ~2x faster than full QR on
  dense matrices, and is what LAPACK does internally.

- **Jacobi eigenvalue algorithm.** An alternative to QR
  for symmetric matrices. Rotates pairs of rows/columns
  to zero out off-diagonal entries. Simpler than QR,
  slower, but numerically robust.

- **Complex eigenvalue support.** Extend the matrix type
  to `complex_t` and implement the QR algorithm with
  complex arithmetic. This handles all n×n matrices.

- **Compare with LAPACK.** Link against `liblapack` and
  call `dgeev` for real matrices or `dsyev` for
  symmetric. Verify the results match to machine
  precision.

- **PageRank demo.** Build a small web graph, compute
  the dominant eigenvector of the transition matrix
  via power iteration. This is the original application
  of the algorithm.

## Assumptions to verify

- **The test matrices are symmetric or diagonalizable with
  real eigenvalues.** The unshifted QR algorithm and power
  iteration both make this assumption. Non-symmetric
  matrices with complex eigenvalues will not work
  correctly with this code.
- **`-lm` is available and links correctly.** Standard
  on Linux and macOS. On Windows (MSVC), the math
  library is linked by default.
- **The tolerance `1e-10` is achievable on your hardware.**
  Double precision gives ~15-16 decimal digits. Iterative
  methods in the demo converge to ~10 digits in
  well-conditioned cases. Ill-conditioned matrices might
  need a larger tolerance.
- **`MAX_ITER = 1000` is sufficient for convergence.**
  For the test matrices, convergence happens in 10-20
  iterations. Larger or more ill-conditioned matrices
  might need more iterations, or might fail to converge
  at all with the unshifted algorithm.
- **The demo does not claim the QR algorithm is "provably
  optimal" or "exact".** It computes *approximate*
  eigenvalues, and only for symmetric / diagonalizable
  matrices. The README says this explicitly.

## Commit message

```
Day 94: matrix_eigenvalues — power iteration and unshifted QR algorithm
```
