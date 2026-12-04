# A second-order certificate of local infeasibility (ainf-fix)

Ruling C783. Branch `ainf-fix`, off `m8` at b9b6fffc8. Code:
`include/hven/detail/sqp/globalization/second_order_certificate.h` (the argument, in its file
note), `src/sqp/globalization/second_order_certificate.cpp`, the certification event in
`SqpSolverImpl::enter_restoration` (`src/sqp/sqp_solver.cpp`), and the equality basis's
two-iterate trigger (`refresh_equality_basis`, `detail::equality_row_is_negligible`). Tests:
`tests/sqp/test_restoration_second_order.cpp`, `SqpEqualityBasis.F11*`,
`EqualityRowNegligible.*`.

## What was wrong

At f02e11035 the SQP engine declared FLETCHER, LOOTSMA, HS88 and HS92 locally infeasible at
points that are first-order stationary for the violation

    h(x) = ||cE(x)||_1 + sum_j max(0, cI_j(x))      over  l <= x <= u

but are saddles or local MAXIMA of h, reached because of the problems' structure (a zero
gradient at a symmetric start, a start projected onto a degenerate ridge). Two sites:

1. the restoration sub-solve's `kOptimal` arm certified `kInfeasible` on first-order
   stationarity alone;
2. `refresh_equality_basis` read "two-iterate evidence" of an inconsistent affine row on a
   dropped row whose Jacobian group was byte-identical at two iterates -- on FLETCHER the two
   rows are identically zero, which says nothing about affinity -- and ended the solve
   `kInfeasible` / `kInconsistentEqualities`, uncertified.

## The principle

A locally-infeasible verdict asserts that x is a local minimizer of h. First-order
stationarity is necessary, not sufficient; the verdict must also pass the second-order
NECESSARY condition of the feasibility problem before it is certified. Where it fails, take
the direction, confirm an actual decrease of h along it (never trust the model alone), and
restart restoration from the improved point. The equality basis never ends a solve: its
evidence hands the rows back, so the restoration certificate is the solver's single
infeasibility verdict.

## The condition tested, and its cone

The restoration phase solves the l1 feasibility problem in elastic form (`RestorationModel`):

    min  sum sigmaE (sp + sm) + sum sigmaI si
    s.t. cE(x) + sigmaE (sp - sm) = 0,  cI(x) - sigmaI si <= 0,  l <= x <= u,  sp, sm, si >= 0.

Its slack columns make the equality gradients linearly independent and give every active
inequality a strictly feasible direction, so MFCQ holds at every point (fixed variables
aside, which are held). Under MFCQ the second-order necessary condition is: for every d in the
critical cone C there is a multiplier in the (compact) multiplier set with d' Hess L d >= 0
(Ioffe; Ben-Tal 1980). The slacks enter linearly, so the curvature is the x-block's,
`sum_k m_k grad^2 c_k`, and C projects onto x-space as follows. With the sub-solve's prices
(lambda_e in [-1, 1], lambda_i in [0, 1], z = J' lambda, z > 0 at a lower bound):

| row / bound at x | multiplier m used for curvature | cone constraint on d |
|---|---|---|
| violated (`|cE| > tol`, `cI > tol`) | `sign(c)` (the selector) | none (smooth piece) |
| inactive inequality (`cI < -tol`) | 0 | none |
| kink (`|c| <= tol`), price strictly inside its interval | the price | STRONG: `a.d = 0` |
| kink at an interval end (`lambda = +-1`, `mu = 0` or `1`) | the price | WEAK: one-sided (`lambda = 1`: `a.d >= 0`; `-1`: `a.d <= 0`; `mu = 0`: `b.d <= 0`; `mu = 1`: `b.d >= 0`) |
| active bound with a price (`|z_i| > 1e-6 sum_r |J_ri| |m_r|`) or fixed | -- | STRONG: `d_i = 0` |
| active bound at zero price | -- | WEAK: `d_i` into the box |

That set is exactly `{d : h'(x; d) = 0, d feasible for the box}`: at stationarity
`h'(x; d) = sum_kinkE (|a.d| - lambda a.d) + sum_kinkI (max(b.d, 0) - mu b.d) + z.d`, every
term is >= 0, and each vanishes on the constraints above. The critical cone is multiplier-free
in theory; the one price used here only orients it, and a price within 1e-6 of its interval's
end is read as at the end (an over-strong classification could only shrink the cone).

**Why the test is a valid necessary condition and does not escape at genuine nonsmooth minima.**
On a kink row with `a.d = 0` the true second-order term of `|c_k|` along d is `|q_k| >=
lambda_k q_k` (`q_k = d' grad^2 c_k d`), so the single-multiplier curvature is only a LOWER
bound on h's -- negative curvature with one multiplier is evidence, not proof (the MFCQ form
quantifies over the whole multiplier set). The refutation therefore has two halves, and only
both together refuse a certificate:

1. **Negative curvature** on the cone: `d' H d <= -tau ||d||^2`, `tau = 1e-6 ||H||` (max entry
   under exact second derivatives; the largest `||Hp||/||p||` seen under differences). A zero
   or rounding-level curvature never counts.
2. **A realised local decrease of the true h**: at the step `t_s` whose predicted second-order
   decrease is `1e-8 h(x)`, the actual h must fall by at least a quarter of that (a decrease
   arbitrarily close to x is what refutes local minimality; one found only far away would
   not), and the step taken is the largest doubling of `t_s` that keeps an Armijo-like decrease
   (`h0 - h >= 1e-4 * |kappa| t^2 / 2`), projected onto the box, capped at `100 (1 + ||x||inf)`.

A LEWISPOL-like genuine minimum (fixture `NonsmoothGenuineMin`: a kink row priced 1/2 whose
single-multiplier curvature is -1 along the cone, while h grows like `t^2` along it) passes 1
and never 2: verdict `kNoDecrease`, the certificate stands. Degenerate cases: a zero-curvature
direction (the annulus fixture: `H = 0`) does not justify an escape; unclean factorization
evidence, a failed evaluation, or an inertia promise the CG cannot redeem is `kInconclusive`
and the certificate stands (fail closed toward the previous behaviour, counted).

## The algorithm (production form; no dense eigen-decomposition)

Run only at the TERMINAL CERTIFICATION EVENT -- a `kOptimal` restoration sub-solve whose
priced feasibility exceeds `2 feas_tol` (CERT-1), that does not resume, with no stop latched.

1. Evaluate rows and Jacobians at x (one each); classify as above.
2. Exact second derivatives (`hessian_mode == kExact` and the model has them): assemble
   `H = sum m_k grad^2 c_k` once. For each face (below), factor the shifted reduced KKT matrix
   `[H/s + 1e-6 I, A'; A, -1e-10 I]` (A = the face's held rows, unit-normalized; s = ||H||max)
   ONCE through `hven::linear::SymmetricFactor` (MKL Pardiso / Accelerate; default options,
   one thread, no iparm change) and read the inertia: `n_neg - |A|` is the number of reduced
   eigenvalues below `-tau` (the `-delta` block gives each dependent row one negative pivot, so
   the count stays right when A is rank deficient). Zero: no negative curvature on this face,
   and none on any smaller face (they are subspaces) -- the certificate stands.
3. A direction: projected conjugate gradients with negative-curvature detection
   (Gould-Hribar-Nocedal 2001 with the identity preconditioner on null(A)), three
   deterministic right-hand sides (splitmix64), at most `min(face dim, 50)` steps each. The
   projector is a second `hven::linear` factorization, `[I A'; A -1e-10 I]`, only when A is
   nonempty. Hessian-vector products come from the assembled H.
4. Quasi-Newton mode: the QN matrix is positive definite by construction and cannot detect
   negative curvature, so H is never assembled and no inertia is read; the projected CG itself
   is the detector, with forward differences of `J(x)' m` as the products (one Jacobian
   evaluation each). With a face of dimension <= 50 and a generic start this is exhaustive in
   exact arithmetic (a full H-conjugate basis with positive curvatures proves the reduced H
   positive definite, Sylvester); above that it is a Krylov-limited search, stated as such.
5. FACES. The first face holds the strong rows only (the cone's span). A direction that violates
   held-out weak rows on both signs adds the violated rows (the smaller of the two sets) and the
   face shrinks, at most 4 times; a direction inside the cone on one sign is taken with that
   sign (on both: the sign of smaller `h'(x; d)`).
6. The realised-decrease line search (above). Escape: evaluate the model at the lower point,
   build a fresh `RestorationModel` there, and run the phase again with the remaining budget;
   the new phase's terminal point goes through the same event.

## Limits

* `SqpAdvancedOptions::max_restoration_escapes` (default 3, >= 0): escapes per restoration
  entry. Past it, a point the check still refutes ends the solve `kInfeasible` UNCERTIFIED --
  never certified. 0 keeps the check and never escapes.
* The existing `max_restoration_entries` (default 10) bounds entries per solve; escapes per
  solve are therefore at most 30 at the defaults. (Ruling C783.1 named "10 entries per solve":
  that is this existing per-solve cap; an escape restarts the phase inside its entry and does
  not count as an entry.)
* Each check: at most 4 faces x (1 inertia + 1 projector factorization) and
  3 x 50 Hessian-vector products per face; in practice 1-2 factorizations and a handful of
  products (evidence in the report).
* Constants: curvature 1e-6 relative; probe 1e-8 h; price margin 1e-6; CG 50 steps x 3 starts;
  4 face rounds; 40 doublings.

## Bookkeeping

Counters (appended last, not folded): `restoration_second_order_checks`, `_escapes`,
`_uncertified`, `_no_decrease`, `_inconclusive`, `_factorizations`, `_hv_products`. Model
evaluations are charged to `evals_full` (rows and Jacobians at the point; the escape point's
evaluation), `evals_values` (the line search) and `eval_hess_calls`; a differenced product's
Jacobian-only evaluation (QN mode) is charged to no row-query counter and is visible as
`_hv_products`, so "every row query is counted once" still holds. Trace: one
`message` of the new kind `restoration_second_order` per check (`s` = verdict, `a` = h, `b` =
h at the lower point, `k` = face dimension). Timing (informational):
`SqpTiming::restoration_second_order_seconds`. The certified verdict remains the restoration
certificate.

## What other solvers do

From the papers, from memory -- none of the three is on this machine, so the statements below
are UNVERIFIED against the text:

* **Byrd, Curtis & Nocedal (2010)**, "Infeasibility detection and SQP methods for nonlinear
  optimization", SIAM J. Optim. 20(5):2281-2299. A penalty-SQP whose steering rules drive the
  penalty parameter to zero near an infeasible stationary point, with superlinear convergence
  to such points; the stopping test for infeasibility is FIRST-ORDER (stationarity of the
  infeasibility measure with nonzero infeasibility). No second-order test is described.
* **Gill, Murray & Saunders (2005)**, "SNOPT: an SQP algorithm for large-scale constrained
  optimization", SIAM Review 47(1):99-131. Elastic mode minimizes the composite
  objective-plus-sum-of-infeasibilities; "nonlinear infeasibilities minimized" is reported when
  the elastic problem converges with a large penalty and nonzero infeasibility -- a first-order
  verdict, and with a quasi-Newton (positive definite) Hessian the method cannot see negative
  curvature of the infeasibility at all, the blindness this change removes from hven's QN mode.
* **Waechter & Biegler (2006)**, "On the implementation of an interior-point filter
  line-search algorithm for large-scale nonlinear programming", Math. Program. 106:25-57. The
  restoration phase minimizes the l1 violation plus a proximity term; convergence of that phase
  to a point of nonzero violation is reported as local infeasibility -- first-order. Its inertia
  correction convexifies the restoration's Newton systems, which steers iterates away from
  maxima and saddles in practice but is not a terminal second-order test.

So none of the three certifies infeasibility on a second-order condition, as far as recalled;
hven now does, at the cost below, at certification events only.

## Declared contract changes (CHANGELOG)

* `StopReason::kInconsistentEqualities` is no longer produced (value and name kept); the
  equality basis's evidence hands every row back (`handed_off`) and the restoration decides.
  `MajorOutcome::kFinishInconsistentEqualities` (internal) removed.
* New `SqpEqualityBasisReport::negligible_row`.
* `kInfeasible` may now be UNCERTIFIED from the restoration arm (a refuted point past the escape
  budget).
* New option `SqpAdvancedOptions::max_restoration_escapes`; seven new `SqpCounters` fields
  (`kSqpCountersFieldCount` 131 -> 138, `sizeof(SqpCounters)` 1568 -> 1624); new
  `MessageKind::kRestorationSecondOrder` (18 kinds); new `SqpTiming::restoration_second_order_seconds`.
* Re-derived pins: listed in the commits and the CHANGELOG.

## Evidence (2026-12-04; counters and statuses, co-run, wall informational)

Base = m8 b9b6fffc8 (source identical to f02e11035), fix = ainf-fix 623aedbbf; both Release lane
binaries from hven-bench-qpc e806548; every TRAIN member of hs-27 (21), cutest-nlp (23) and
cutest-small-dense (97) under the four SQP labels (default, sqp-qn, sqp-ssn, sqp-ipm): 564 cells
per binary. Co-run protocol, binaries and tables: `/home/ghecht/hvb-data/tmp/ainf-fix/`
(README.txt, movers.txt, six.txt, cost.txt). No HOLDOUT problem was run or read.

* **Bit-identical: 526 of 564** (522 with every common output column equal and all seven new
  counters 0, plus 4 sqp-ssn cells that throw the same pre-existing SSN start-price error in
  both). 17 cells are deadline-truncated (600 s) in BOTH arms and are not compared; the check
  emitted no message in any of them.
* **The check ran in 21 cells**: 16 escapes, 5 passes (BURKEHAN under all four labels; LEWISPOL
  sqp-qn, face dimension 0). No `no_decrease`, `inconclusive` or `uncertified` on the set.
* **Movers (16, all from a false certificate):** FLETCHER (4 labels), LOOTSMA (4), HS92 (3:
  default, sqp-ssn, sqp-ipm), HS88 (default, sqp-ipm), HS90 (sqp-ssn) go infeasible -> optimal at
  the known optima (FLETCHER 11.6569, LOOTSMA 1.41421, HS88/HS90/HS92 1.36266). Two do not
  solve: HS88 sqp-ssn ends max_iter at f = 1.36185 with violation 7.6e-7, MSS1 sqp-ssn ends
  numerical_error at a feasible point (violation 2.4e-7); both were certified infeasible before,
  falsely. 5 further cells change only the cost columns (the check's Hessian evaluation,
  analysis and products on BURKEHAN; LEWISPOL sqp-qn's counter).
* **Cost where it fires:** at most 4 factorizations and 3 Hessian-vector products per check, at
  most 1 ms; the largest problem it fired on is MSS1 (n = 90, m = 73: 3 factorizations, 2
  products, 0.8 ms against a 4713-factorization solve). Wall share (informational, co-run) 0.1-8.5%
  on the 2-6 variable problems whose whole solve takes ~15 ms.

## What is NOT fixed

* **Genuine local infeasibility is still reported as such** -- correctly. LEWISPOL under
  `sqp-qn` stops at a genuine local minimizer of h (the diagnosis found no negative curvature
  there: h0 = 4.69e-5, cone 0) and stays certified; so does the old-pin CRESC100 case. These
  are local-solver limits, not false certificates.
* **LEWISPOL under the default label enters restoration at h = 8e-5 and leaves at h = 5.0.**
  Noted from the diagnosis; not chased here. It is a restoration-trajectory oddity (the phase
  ends far worse than it started), independent of the certificate.
* **HS88 and MSS1 under sqp-ssn** are no longer falsely certified but do not solve after the
  escape (max_iter near the optimum; numerical_error at a feasible point): a semismooth-Newton
  tier convergence matter downstream of the escape, not chased here.
* The check is a necessary-condition test with a realised-decrease guard. It can miss a
  refutation (a negative-curvature direction outside the faces it examines, or beyond 50 CG
  steps on a large face, or under differences in QN mode); it then certifies as before. It
  cannot refuse a genuine local minimizer: a refusal requires an observed decrease of h at a
  step whose predicted decrease is 1e-8 h, i.e. a lower point within about
  `1e-4 sqrt(h / |kappa|)` of x.
