# Day 89 — linear_regression

**Linear regression** in C: fit a line (or hyperplane) to data by minimizing
the sum of squared residuals. It is the simplest machine-learning model and the
starting point for most regression methods.

The program implements two solvers, the **normal equations** (fast but
numerically fragile) and **QR decomposition** with Householder reflections
(slower but stable), and compares them on ill-conditioned data.

## Build and run

```sh
gcc -Wall -Wextra -std=c99 -o linear_regression linear_regression.c -lm
./linear_regression
```

Runs five self-tests and prints `ok` / `FAIL` for each.

## What linear regression is

Given `N` points `(x_i, y_i)`, find the slope `m` and intercept `b` that
minimize the squared vertical distances to the line `y = m*x + b`:

```text
minimize  sum_i (y_i - (m*x_i + b))^2
```

Setting the partial derivatives with respect to `m` and `b` to zero gives a
2x2 linear system with a closed-form solution.

In higher dimensions:

```text
minimize  ||y - X*beta||^2
```

- `X` is the `N x p` **design matrix**: one row per data point, one column per
  feature plus an intercept column of ones
- `y` is the `N x 1` vector of targets
- `beta` is the `p x 1` vector of coefficients to solve for

The closed-form solution is the **normal equations**:

```text
(X^T X) beta = X^T y        i.e.   beta = (X^T X)^-1 X^T y
```

It is mathematically clean but numerically dangerous. Forming `X^T X`
**squares the condition number** of `X`: `kappa(X^T X) = kappa(X)^2`. For
correlated features or badly scaled data, that can destroy most of the
precision.

## Two solvers

### Normal equations

Build `A = X^T X` and `c = X^T y`, then solve `A beta = c` by Gaussian
elimination with partial pivoting.

- **Cost:** about `N*p^2` to build, `p^3` to solve
- **Weakness:** the error scales like `eps * kappa(X)^2`
- **Use when:** `p` is small and the data is well-conditioned

### QR decomposition

Factor `X = Q R` (`Q` orthogonal, `R` upper triangular). Because `Q` preserves
lengths, minimizing `||y - X beta||` is the same as minimizing
`||Q^T y - R beta||`, which reduces to the triangular system
`R beta = Q^T y` solved by back-substitution.

- **Cost:** about `2*N*p^2`, roughly twice the normal equations
- **Strength:** the error scales like `eps * kappa(X)`
- **Use when:** the data might be ill-conditioned, or you aren't sure

Householder reflections are the standard way to compute the factorization.
Classical Gram-Schmidt is less stable; Givens rotations are stable but need
more operations.

## Householder QR

A **Householder reflection** is an orthogonal matrix that maps a given vector
to a multiple of `e_1` (zeros everywhere except the first entry). For the part
of column `k` on and below the diagonal, `x = A[k..N-1][k]`:

```text
alpha = -sign(x_1) * ||x||
u     = x - alpha * e_1
H     = I - 2 * u u^T / (u^T u)          then   H x = alpha * e_1
```

Choosing `alpha` with the sign opposite to `x_1` avoids cancellation when
computing `u_1`.

The code never forms `H`. It applies it as `A <- A - 2u (u^T A) / (u^T u)` to
the remaining columns, and to `y` in the same pass.

After `p` reflections:

```text
R = the top p x p upper-triangular block of A
Q^T = H_p ... H_2 H_1
z = Q^T y
```

Then solve `R beta = z[0..p-1]` by back-substitution. The remaining entries of
`z` give the residual: `||y - X beta||^2 = sum of z[p..N-1]^2`.

Applying the reflections to `X` and `y` together means `Q` is never built
explicitly, which saves a matrix multiply.

## Normal equations vs. QR

Both solve the same problem and agree in exact arithmetic. In floating point
they do not. As a rule of thumb, with machine epsilon `eps` (about `1e-16` for
doubles):

| Aspect                | Normal equations           | QR                     |
|-----------------------|----------------------------|------------------------|
| Relative error        | about `eps * kappa(X)^2`   | about `eps * kappa(X)` |
| Digits lost           | about `2 * log10(kappa)`   | about `log10(kappa)`   |
| Cost                  | about `N*p^2 + p^3/3`      | about `2*N*p^2`        |
| Memory                | `O(p^2)` if accumulated row by row, `O(N*p)` if `X` is stored | `O(N*p)` |

In practice:

| `kappa(X)` | Normal equations lose | QR loses | Verdict                          |
|------------|-----------------------|----------|----------------------------------|
| 10^2       | ~4 digits             | ~2       | both fine                        |
| 10^4       | ~8 digits             | ~4       | normal equations getting shaky   |
| 10^8       | all ~16               | ~8       | only QR gives a usable answer    |
| ~10^16     | all                   | all      | even QR fails; regularize or use SVD |

`kappa(X)` measures how sensitive the solution is to perturbations. The rule of
thumb: **use QR unless you know the data is well-conditioned.**

### Reference experiment

Noise-free data `y = X beta` with `beta = (1, 2, 3)`; features `1`, `x` and
`x + delta * sin(100x)` for 50 points on `[0, 1]`, solved in double precision
(numpy, Gaussian elimination with partial pivoting vs. Householder QR):

| `delta` | `kappa(X)` | Max coefficient error, normal equations | Max coefficient error, QR |
|---------|------------|------------------------------------------|---------------------------|
| 1e-2    | 2.5e2      | 8e-13                                    | 9e-15                     |
| 1e-4    | 2.5e4      | 8e-8                                     | 2e-12                     |
| 1e-6    | 2.5e6      | 5e-4                                     | 4e-11                     |
| 1e-8    | 2.5e8      | **6** (wrong)                            | 2e-8                      |

The errors track `eps * kappa^2` and `eps * kappa`. A perturbation of size
`delta` on a copied feature gives `kappa(X)` of roughly `1 / delta` (up to a
modest constant), so `delta = 1e-8` is already enough to wreck the normal
equations.

## R² (coefficient of determination)

`R²` is the fraction of the variance in `y` explained by the model:

```text
R^2 = 1 - SS_res / SS_tot
SS_res = sum (y_true - y_pred)^2        (residual sum of squares)
SS_tot = sum (y_true - mean(y_true))^2  (total variance)
```

- `R² = 1`: perfect fit
- `R² = 0`: no better than always predicting the mean
- `R² < 0`: worse than predicting the mean. This cannot happen for a
  least-squares fit *with an intercept* on its own training data, but it can
  happen on new data or in a model without an intercept.

For the noisy test data (linear trend, small noise), `R² ≈ 0.999`.

`R²` has the same form for multiple regression, but it never decreases when you
add features, even irrelevant ones. **Adjusted R²** penalizes extra features;
it is not implemented here.

## Tests

| Test                    | Verifies                                           |
|-------------------------|----------------------------------------------------|
| 1. Exact line           | Recovers `y = 2x + 3` to machine precision         |
| 2. Noisy data           | Recovers the trend within tolerance, `R² > 0.99`   |
| 3. Multiple regression  | Both solvers agree on the coefficients (intercept, `x1`, `x2`) |
| 4. Ill-conditioned      | QR is at least as accurate as the normal equations |
| 5. Degenerate           | Singular systems are detected                      |

- **Test 1:** five points exactly on a line; the fit should recover it to
  machine precision.
- **Test 2:** adds noise; `R²` quantifies the fit.
- **Test 4** is the interesting one: two features that are nearly identical,
  differing by a small sinusoidal perturbation. The normal equations square
  the condition number, QR does not.
- **Test 5:** all `x` equal (the columns are dependent) and a single data point
  (fewer equations than unknowns). Both should be reported as singular.

## Implementation notes

- **Fixed-size matrices.** `MAX_N = 100` and `MAX_P = 10` keep the demo simple;
  real libraries allocate dynamically.
- **Partial pivoting** in Gaussian elimination is essential: a zero or tiny
  pivot causes catastrophic precision loss, so the code swaps in the largest
  available pivot. Since `X^T X` is symmetric positive definite, Cholesky is
  the usual solver and needs no pivoting.
- **Reflections are applied in place.** `A[][]` ends as the upper-triangular
  `R` and `z[]` as `Q^T y`.
- **`if (fabs(A[k][k]) < 1e-15) continue;`** in the QR loop skips a column that
  is already zero. For a full-rank `X` it shouldn't trigger, but note that an
  absolute threshold doesn't scale with the data. A relative test (compared to
  the largest diagonal entry of `R`) is more robust, and rank deficiency should
  be reported rather than silently skipped.
- **Test 4's strength depends on the perturbation size.** As the reference
  experiment above shows, a perturbation of `1e-8` on a duplicated feature
  already breaks the normal equations (`kappa(X)` near `10^8`), while QR keeps
  about 8 digits. If your test passes for both solvers, check how large the
  perturbation really is and how loose the tolerance is; to show the failure
  clearly, the normal-equations error should exceed the tolerance while QR's
  stays well below it.
- **`predict_simple` is linear-only.** Multiple-regression prediction is
  `y_new = beta_0 + beta_1*x_1 + ... + beta_p*x_p`; the demo only uses multiple
  regression for fitting.

## Where it shows up

- **Numerical libraries:** least-squares routines in LAPACK-based libraries,
  `numpy.linalg.lstsq` (SVD), and R's `lm` (Householder QR) avoid forming the
  normal equations for exactly the reason above.
- **Algorithms built from the same pieces:** Gaussian elimination underlies
  linear-system solving, determinants and inversion; Householder reflections
  are used in QR, tridiagonalization for eigenvalue algorithms, and SVD.
- **Security:** regression-based profiling in power-analysis side-channel
  attacks, baseline models for anomaly detection, and poisoning attacks that
  target regression training data.

## What you can extend

- **Polynomial regression:** add `x^2, x^3, ...` as columns. The Vandermonde
  matrix is a natural ill-conditioned test: for 50 points on `[0, 1]` a
  degree-10 fit has `kappa(X)` near `2e7`, and the normal equations lose about
  3 digits of the coefficients (error 2e-3) versus 1e-9 for QR.
- **Ridge regression:** minimize `||y - X beta||^2 + lambda ||beta||^2`. The
  normal equations become `(X^T X + lambda I) beta = X^T y`. QR still works if
  you stack `sqrt(lambda) * I` under `X` and zeros under `y`. Leave the
  intercept unpenalized.
- **Lasso (L1) regression:** sparse solutions; needs coordinate descent or
  LARS, no closed form.
- **Weighted least squares:** `(X^T W X) beta = X^T W y`, or scale each row of
  `X` and `y` by `sqrt(w_i)` and reuse the same solver.
- **Multiple outputs:** `y` is `N x k`; solve for all `k` columns against the
  same `Q` and `R`.
- **Singular value decomposition:** the most robust approach, and it reveals
  the rank of `X`.
- **Iterative methods** such as CGLS or LSQR for very large `X`; they never
  form `X^T X`.
- **Adjusted R²** and prediction for multiple regression.
- **Verify against a reference:** compare with `numpy.linalg.lstsq` or
  `scipy.linalg.lstsq`. Agreement is to about `eps * kappa`, not always to
  machine precision.

## Related days and skills

- **Related days:** Day 38 `polynomial` (a degree-1 polynomial is the model
  here), Day 77 `numerical_integration` (another numerical-methods entry)
- **Skills practiced:** normal equations, Gaussian elimination with partial
  pivoting, Householder QR, back-substitution, matrix transpose and multiply,
  condition numbers and numerical stability, R², degenerate-case detection
