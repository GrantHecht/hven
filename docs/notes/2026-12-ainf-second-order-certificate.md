# A second-order check on certificates of local infeasibility (ainf-fix, design v3)

Ruling C783, design v2 under the orchestrator's solver rulings R1-R8 (2026-12-04), after the
adversarial review of v1 (`.superpowers/ainf-fix-codex-review-2026-12-04.txt`); design v3 under
the settler's rulings V3-1 .. V3-6 after the re-review of v2
(`.superpowers/ainf-fix-codex-rereview-2026-12-04.log`). **Section 13 states what v3 changed and
the exact claim of each mode; where an earlier section disagrees with section 13, section 13
governs.** Branch
`ainf-fix`, off `m8` at b9b6fffc8. Code: `include/hven/detail/sqp/globalization/
second_order_certificate.h` / `src/sqp/globalization/second_order_certificate.cpp` (the check),
`include/hven/detail/linear/dense_spectral.h` / `src/linear/dense_spectral.cpp` (LAPACK eigen and SVD),
the certification event in `SqpSolverImpl::enter_restoration` (`src/sqp/sqp_solver.cpp`), and
`detail::equality_row_is_negligible`. Tests: `tests/sqp/test_restoration_second_order.cpp`,
`tests/sqp/seam/test_sqp_second_order_seams.cpp`, `EqualityRowNegligible.*`.

## 0. What was wrong before ainf-fix, and what v1 got wrong

At f02e11035 the SQP engine certified FLETCHER, LOOTSMA, HS88 and HS92 locally infeasible at
points that are first-order stationary for the violation

    h(x) = ||cE(x)||_1 + sum_j max(0, cI_j(x))      over  l <= x <= u

but are saddles or maxima of h; separately the equality basis ended solves on "two-iterate
evidence" read off identically zero rows. v1 added a second-order check and stopped the basis
from ending solves. The review found the check unsound in three ways, and its accounting in
breach of the counters contract:

1. **Rank.** v1 took the face dimension as `n - #rows`, so two dependent strong rows (`c1 = x1`,
   `c2 = -x1`) left "dimension 0" and the point passed without its curvature being looked at.
2. **Locality.** v1 refuted on one probe at a step whose predicted decrease was `1e-8 h`; the step
   was not capped (141 against a nominal cap of 100 on the review's example) and a single remote
   decrease does not refute local minimality: it escaped a STRICT local minimizer of h.
3. **Exhaustiveness.** v1's "pass" was three deterministic CG starts; a curvature direction
   orthogonal to them was never seen (quasi-Newton: passed; exact: inertia said negative, verdict
   inconclusive, certified anyway). Its weak-face growth explored one of two branches.
4. **Accounting.** The check's factorizations were outside `factorizations` and
   `max_factorizations`; no time/stop polling; `common.threads` ignored; quasi-Newton Jacobian
   calls invisible; it ran before the first-order certificate gate; a refuted terminal exit used
   `StopReason::kNone`, which the public contract reserves for certified verdicts.

## 1. What the check may claim (R1)

*Changed in 0.2.3 for exact second derivatives: where (i) and (ii) below give no answer, the check
also follows curved paths, and there one evaluation of a lower h refutes. That is no proof that x is
not a local minimizer: with a slope below the stationarity tolerance the lower point can lie beyond
a strict local minimizer. The rule and its limits are in the header note of
`second_order_certificate.h`, question (iii).*

Two questions, kept separate.

**(i) Refuting** the claim "x is a local minimizer of h" must be SOUND: only a rigorously local
decrease of h refutes. (v3: only EXACT second derivatives refute in this sense; differenced mode
verifies a strictly lower point within the local radius and claims nothing more -- section 13.)

**(ii) Passing** asserts the single-multiplier second-order necessary condition on the critical
cone TO THE STATED TOLERANCE, found by an exhaustive search, and nothing stronger. (v3: exact
second derivatives only; differenced mode never passes -- section 13. Corrected by V3-7, section
13.7: a critical cone of dimension 0 passes in both modes, a first-order fact.)

The single-multiplier reduced Hessian `H = sum_k m_k grad^2 c_k` (selectors `sigma_k = sign(c_k)`
on violated rows, the phase's prices on kink rows) is a GENERATOR of candidate directions for (i)
and the object of (ii). It never decides a refutation.

## 2. The critical cone, multiplier-free

At stationarity there are prices `lambda_e in [-1, 1]`, `lambda_i in [0, 1]` (equal to the
selectors on violated rows, 0 on inactive inequalities) with `g := J' m` the bound multiplier
(`g_i >= 0` at an active lower bound, `<= 0` at an upper one, `0` on free coordinates). For a
box-feasible d (`d_i >= 0` at an active lower bound, `<= 0` at an active upper bound, `= 0` on a
fixed variable),

    h'(x; d) = sum_viol sigma_k a_k.d + sum_kinkE |a_k.d| + sum_kinkI max(0, b_k.d)
             = g.d + sum_kinkE (|a_k.d| - lambda_k a_k.d) + sum_kinkI (max(0, b_k.d) - mu_k b_k.d),

and every term on the second line is >= 0. So `h'(x; d) >= 0` (first-order stationarity) and the
critical cone `C = {d box-feasible : h'(x; d) = 0}` is the set on which every term vanishes:

| row / bound | cone constraint |
|---|---|
| kink equality, `|lambda| < 1` | STRONG `a.d = 0` |
| kink equality, `lambda = +1` / `-1` | WEAK `a.d >= 0` / `a.d <= 0` |
| kink inequality, `0 < mu < 1` | STRONG `b.d = 0` |
| kink inequality, `mu = 0` / `mu = 1` | WEAK `b.d <= 0` / `b.d >= 0` |
| active bound with `g_i` of its sign | STRONG `d_i = 0` |
| active bound with `g_i = 0`, or fixed | WEAK `d_i` into the box / STRONG |

C is defined by h alone; every stationary multiplier describes the same set. Numerically:

* **Activity** uses the phase's own measure: `|c_k| <= feas_tol` on the rows the phase priced, in
  the caller's row units the phase ran in. A row beyond it is violated; an inequality below
  `-feas_tol` inactive.
* **Near-endpoint prices** (within `kSecondOrderPriceMargin = 1e-6` of 1, -1 or 0) are read as AT
  the endpoint: WEAK. This can only ENLARGE the cone. For a pass that is conservative (the
  condition is checked on a superset). For a refutation it is harmless: a direction that is not
  truly critical has `h'(x; d) > 0`, which the composite reading measures directly (`eps1` below)
  and which pushes the confirming probes out of reach -- it can cost a refutation, never fake one.
* **Bound prices** are `g = J'm`, strong only when `g_i` has the bound's sign AND exceeds
  `kSecondOrderPriceMargin * sum_r |J_ri| |m_r| + stationarity_tol` -- the stationarity floor: a
  price the phase's own KKT test cannot tell from 0 never holds a coordinate (v1: any nonzero
  roundoff did). Again the floor can only enlarge the cone.
* **The multiplier must be stationary**: on every free coordinate `|g_i| <=
  kSecondOrderMultiplierGross (1e-3) * sum_r |J_ri| |m_r| + stationarity_tol`; otherwise the
  derivation's premise fails and the check cannot pass. Since 0.2.3 the same limit holds at a
  coordinate at one of its bounds for a `g_i` of the wrong sign, a slope that falls away from the
  bound. It was read as a bound without a price before, and the check could pass. Also since 0.2.3
  the check searches where the limit is exceeded, since a refutation is a lower violation that was
  evaluated and holds whatever the multiplier is; before, it ended there at a free coordinate. Where
  the search finds nothing the outcome is LIMITED for this reason (`kMultiplierInconsistent`).
  Between `stationarity_tol` and that limit the check does not pass either: LIMITED
  (`kSlopeAboveTolerance`). In both limits the tolerance is one in the caller's columns: under
  column scaling, with `d_i` the caller's unit of the solve's variable i, it is
  `stationarity_tol * d_i` for the `g_i` read here.
* **Rank** is revealed, never counted (v1's defect 1): an SVD of the unit-normalized strong rows
  (small tier) with singular values `<= 1e-10 s_max` dependent -- a loose rank, which again can
  only enlarge the cone. The large tier needs no rank (section 5): its counts of negative pivots
  hold for rows of any rank.

## 3. The decision quantity for a refutation: h''(x; d) along the straight line

Let d be critical. For t > 0 small, with `q_k = d' grad^2 c_k(x) d` and `s_k = a_k.d`,

    c_k(x + t d) = c_k + t s_k + (t^2 / 2) q_k + r_k(t),   |r_k(t)| <= L_k t^3 ||d||^3 / 6

(`L_k` a Lipschitz constant of `grad^2 c_k` on the segment). Row by row:

* violated (`sigma c_k > 0`, keeps its sign while `|c_k| > t|s_k| + ...`): `sigma c_k(x + td)`
  contributes `t sigma s_k + (t^2/2) sigma q_k`;
* inactive inequality: 0;
* kink equality with `s_k = 0`: `|c_k(x+td)| = (t^2/2)|q_k| + O(t^3)`;
  with `s_k != 0` (a weak row left on its allowed side): `t|s_k| + (t^2/2) sign(s_k) q_k`;
* kink inequality with `s_k = 0`: `(t^2/2) max(0, q_k)`; `s_k > 0`: `t s_k + (t^2/2) q_k`;
  `s_k < 0`: 0.

The first-order terms sum to `h'(x; d) = 0`, so

    h(x + t d) = h(x) + (t^2 / 2) h''(x; d) + R(t),
    h''(x; d) = sum_viol sigma_k q_k + sum_{kinkE, s=0} |q_k| + sum_{kinkE, s!=0} sign(s_k) q_k
                + sum_{kinkI, s=0} max(0, q_k) + sum_{kinkI, s>0} q_k,
    |R(t)| <= (t^3 / 6) ||d||^3 sum_k L_k.

(The ruling's formula is the `s = 0` part; a weak row left strictly on its allowed side is smooth
along the ray and contributes its signed `q_k` -- derived above, flagged as the one extension.)
Bound-active coordinates enter only through box feasibility: a held coordinate has `d_i = 0`, a
weak one moves into the box, and the expansion holds for `t <= t_box`, the distance to the nearest
inactive bound along d. Fixed variables are held (`d_i = 0`) and drop out.

**The statement `h''(x; d) < -tol` proves.** If d is critical and `h''(x; d) = kappa < 0`, then
`h(x + t d) <= h(x) - (|kappa| / 2) t^2 + (t^3/6) ||d||^3 sum L_k < h(x)` for every
`0 < t < min(t_box, 3 |kappa| / (||d||^3 sum L_k))`, and x is not a local minimizer: a straight-line
decrease at every sufficiently small step. It is multiplier-free. Because `lambda_k q_k <= |q_k|`,
`mu_k q_k <= max(0, q_k)` and the signed terms coincide, `d' H d <= h''(x; d)` for every critical d
and every stationary multiplier: the generator's curvature is a LOWER bound, which is exactly why it
may propose but not decide (review counterexample (b): `d'Hd = -1`, `h'' = +2`).

**One Jacobian evaluation (v2; v3 keeps it for differenced mode only -- exact mode reads q from
the model's Hessian, section 13).** q for ALL rows at once: `q ~= (J(x + eps d) d - J(x) d) / eps`, the
same call in exact and quasi-Newton modes. FORWARD, not centred: `x - eps d` leaves the box on a
weak bound's coordinate, and a model need not be defined there. `eps = sqrt(eps_mach) max(1,
||x||_inf)` in the engine's column metric (`||d||_2 = 1`), capped at `t_box / 2`. Per-row rounding
bound `err_k = 2 eps_mach (|J(x)||d| + |J(x+eps d)||d|)_k / eps + 2 eps_mach |q_k|`; truncation is
`O(eps)` times third derivatives and has no a-priori bound. The candidate is tried only when
`h'' < -(1e-6 sum_k |q_k| + sum_k err_k)` -- the relative part is cancellation-relative, hence
column-scale invariant. ~~Neither error can make a refutation unsound: the decision is confirmed on
the true h (section 4)~~ -- **withdrawn in v3**: the truncation error CAN make a differenced
refutation unsound as a statement about local minimality (re-review finding 1, section 13.1), which
is why differenced mode no longer makes that statement. (Fixture `noisy`: a Jacobian with a 1e-9
wobble reads a large spurious curvature; the probes see h flat; LIMITED.)

## 4. Confirmation: shrinking probes inside a capped local radius

The remainder actually faced at a computed point is larger than the Taylor term:

* `eps1 = |h'(x; d)| + 4 n eps_mach sum_k (|J||d|)_k` -- d is critical only to rounding and to the
  phase's stationarity tolerance;
* `e0 = 8 eps_mach sum_k (|c_k| + (|J||x|)_k) + sum_{kink rows that matter} 2|c_k|` -- the
  evaluation noise of h (row-scaled), plus the offset of kink rows that sit within `feas_tol` of
  zero rather than at it (`||c + delta| - |delta|| <= |c|`, counted twice).

So `h(x + t d) - h(x) = -(|kappa|/2) t^2 + R'(t)` with `|R'(t)| <= e0 + t eps1 + (t^3/6) sum L_k`.
Let `t1` be the smallest t with `(|kappa|/2) t^2 >= C (e0 + t eps1)`, `C = 16`:

    t1 = (C eps1 + sqrt(C^2 eps1^2 + 2 C |kappa| e0)) / |kappa|      (floored at sqrt(eps_mach) max(1, ||x||)).

The check evaluates the TRUE h at `t = 4 t1, 2 t1, t1` -- shrinking -- each inside
`min(t_box, 0.1 (1 + ||x||_inf))` (the local radius, engine column metric), and requires at EVERY
one a realised decrease between 1/2 and 2 times the prediction `(|kappa|/2) t^2`. Agreement at three
scales a factor 4 apart, with the stated remainder below 1/16 of the prediction at the smallest, is
the second-order expansion governing h there; a decrease that exists only far away (review (b):
t = 141) does not scale and is never a refutation. ~~What is claimed: x violates the second-order
necessary condition at the solver's resolution~~ -- **withdrawn in v3**: three finite scales do
not prove a decrease arbitrarily close to x (re-review finding 1). v3's claims are in section 13.2:
exact mode keeps these probes as a noise guard only (the exact h'' is the proof), differenced mode
claims exactly a strictly lower point within the local radius at three shrinking scales.

The escape point is then found by doubling from `4 t1` while h keeps an Armijo-like decrease
(`h0 - h >= 1e-4 (|kappa|/2) t^2`), box-projected, up to `100 (1 + ||x||_inf)`; it need not be local
(the refutation already is) and the restoration restarts from it.

## 5. Passing, and the two tiers (R2)

**What "passed" asserts (exact second derivatives only since v3).** `d' H d >= -tol ||d||^2` for
every d in C (in the engine's column
metric, tolerances below), for the phase's multiplier m. Since m is stationary and
`d' H_m d <= max_{y in Lambda} d' H_y d <= h''(x; d)` on C (Lambda the multiplier set; the middle
quantity is the classical second-order necessary condition under MFCQ, Ioffe / Ben-Tal 1980 -- the
restoration's elastic form satisfies MFCQ everywhere, and the outer function is polyhedral, so no
curvature term of the outer function enters), a single-multiplier pass IMPLIES the true necessary
condition max-over-multipliers on C, and with it `h''(x; d) >= 0` on C. The converse fails: a
negative single-multiplier curvature need not violate the max-over-multipliers condition (review
(b), the LEWISPOL-like fixture), which is why such a point is LIMITED, not refuted. Nothing is
claimed outside C, below the tolerance, or about a different multiplier's view.

**Small tier: n <= 105** (`kSecondOrderDenseMaxN` = `kSqpDenseSelectionThreshold`,
include/hven/detail/kkt/dense_selection.h:18 -- the SQP's dense KKT auto-selection threshold,
reused so "small" means one thing in the engine). Exhaustive:

1. The generator H, dense: one model Hessian evaluation (objective factor 0), or under quasi-Newton
   one Jacobian difference per non-held coordinate, each a single-coordinate step INTO the box
   (`H e_i ~= (J(x + h e_i)' m - J(x)' m) / h`), symmetrized; the asymmetry `||H - H'||_F` is kept
   as an error estimate.
2. `Z0` = orthonormal basis of null(S) by LAPACK `dgesvd` (MKL / Accelerate through
   `hven::linear::dense_svd_right`; never an Eigen decomposition, per the project ruling). The cone's
   span has dimension `rank`-revealed `k0`; `k0 = 0` passes (C = {0}).
3. Every FACE of C: for each subset T of the weak rows, `L_T = null([S; W_T])` (an SVD of `W_T Z0`)
   and the explicit reduced operator `Y' (Z0' H Z0) Y`, fully eigen-decomposed (LAPACK `dsyev`).
   Each eigenvector with eigenvalue below `-eps_gen` (`eps_gen = max(64 n eps_mach ||H||_F,
   ||H - H'||_F)`: the backward error of the eigen-solver, or the difference error) is mapped to
   x-space and both signs are tested against the weak rows not in T; one that satisfies them is a
   candidate (section 3-4).
   *Why the enumeration is exhaustive:* the minimum of `d'Hd` over `C cap {||d|| = 1}` is attained in
   the relative interior of some face `F_T`; there d is a local, hence global, minimizer of the
   Rayleigh quotient on `L_T`, i.e. an eigenvector of the least eigenvalue of the face's operator.
   When that eigenspace is several-dimensional, the extreme rays of (eigenspace cap F_T) lie on
   larger faces where the eigenspace intersected with `L_T'` is one-dimensional and inside C -- also
   enumerated. So "no in-cone negative eigen-direction on any face" is equivalent to the minimum over
   C being `>= -eps_gen`.
   *Pruning:* a face whose operator has no eigenvalue below `-eps_gen` prunes every superset (a
   subspace of a PSD subspace); a face whose new row is dependent on the held ones is skipped (same
   span). *Bound:* 64 faces (`kSecondOrderMaxFaces`); beyond it the outcome is LIMITED
   (`kEnumerationBound`), never passed. *Both branches* of every weak row are covered because every
   subset is.
4. Candidates (at most 8 per check; differenced: each one Jacobian evaluation; exact: the Hessians
   of section 13.1, shared by every candidate of the check) go through section 3-4. Any confirmed:
   REFUTED. Some candidate but none confirmed: LIMITED (`kUnconfirmed`). None, enumeration complete:
   PASSED under exact second derivatives; LIMITED (`kDifferencedNoProof`) under differences (v3,
   section 13.3). A cone {0} (step 1's rank is n) passes in both modes before any generator is
   built (V3-7, section 13.7).

**Large tier: n > 105.** Through `hven::linear` (MKL Pardiso / Apple Accelerate):

Rewritten for 0.2.3. `A` is the matrix of the held rows: the strong rows (under quasi-Newton also
the weak-bound coordinates, so every product is taken in the box) and, on a face, its weak rows. `A`
may have any rank. Every factorization below is taken with the solve's `common.threads`, no iparm
change, and is clean only with kOk, observed inertia `(., ., 0)` and no perturbed pivot or, where
the backend reports no perturbation evidence (Accelerate), a test solve whose residual verifies it.
None has a zero block.

1. **No direction left** (at least n strong rows): `[-1e-6 I, A'; A, -1e-4 I]`, clean with exactly
   as many negative pivots as rows, proves `A'A > 1e-10 I`: no singular value of the unit rows is
   below `1e-5`. PASS, in both modes. Not shown: the search below decides.
2. **The inertia first** (exact derivatives only, once per face):
   `K = [H / s + 1e-6 I, A'; A, -1e-4 I]` (`s = max |H_ij|`).
   `n_neg(K) - m = n_neg(H/s + 1e-6 I + A'A / 1e-4)` for rows of any rank, and a symmetric matrix
   restricted to a subspace cannot have more negative directions than the whole, so
   `n_neg(K) - m >= n_neg(Z'(H/s + 1e-6 I)Z)`: EXACTLY m negative pivots prove the reduced operator
   has no eigenvalue below `-1e-6 s` -- for any delta, without knowing `sigma_min(A)` -- and are a
   PASS (on the span of C: `d'Hd >= -1e-6 s ||d||^2` on C). Fewer than m cannot happen and show a
   wrong factorization. More may be spurious (nearly dependent rows) and are only a reason to
   search; so is a factorization that is not clean.
3. **The projector onto null(A)**, for the search alone: `[I A'; A -1e-8 I]`, A with unit rows,
   clean with exactly m negative pivots (otherwise LIMITED, `kNumerical`). The shift is above the
   backends' pivot perturbation, so the factors are clean for any rank, and the `(2,2)` block of the
   inverse is `-(A A' + 1e-8 I)^-1`. With it as preconditioner, conjugate gradients on
   `A A' s = A v` give the least-norm `w = A's`, and `p = v - w`, until
   `||A p||_inf <= 1e-10 max(1, ||v||_inf)` measured on the rows, in at most 50 solves, else
   `kNumerical`. The iterates stay in the range of A, so dependent rows cost nothing.
4. Lanczos on `P H P` with full reorthogonalization (at most 80 steps, deterministic start). It ends
   where what is left of the new vector is below `1e-8 s`. The new vector is projected a second time
   after it is scaled to length 1, which is what the projection's tolerance refers to: near the end
   of the space it is short, and scaling it would raise what is left of the rows in it. Where that
   second projection leaves at most half of it, what was left was the projection's error, and the
   search ends there with the directions it has. The least
   Ritz pair is verified: finite, held coordinates zero, curvature RECOMPUTED by a fresh product. A
   found d inside the cone is a candidate; one leaving it opens BOTH branches (the weak rows +d
   violates, those -d violates), at most 3 faces in all. The search refutes or ends LIMITED; it
   never passes.
5. Negative inertia without a verified, confirmed direction: LIMITED (`kUnconfirmed`). Quasi-Newton:
   never a pass on a search (no inertia; a Krylov search is not exhaustive): REFUTED or LIMITED
   (`kNotExhaustive`).

Known limit: with exact derivatives the decision curvature of a candidate (section 3) takes one
Hessian per held kink row, at most `kSecondOrderMaxCurvatureEvals = 106` per check. With more
than about 105 such rows the large tier can pass or end LIMITED, but does not refute.
The curved path (section 13) still solves with `[I A'; A 0]` above 105 variables: it has no step
there with Intel MKL, nor where the held rows depend on each other, so a curved way down can end
LIMITED.

## 6. Outcomes and the driver (R3, R4)

ORDER: the existing first-order certificate gate runs first -- the CERT-1 claim test
(`priced feasibility > 2 feas_tol`, no resume) AND `feasibility_subsolve_certifies` (the subgradient
residual at `restoration_proximity > 0`) -- and the check runs only at a point that passes it.

| outcome | the solve |
|---|---|
| PASSED (exact only) | `kInfeasible`, certified, `infeasibility_second_order = kPassed`, stop reason kNone |
| LIMITED | `kInfeasible`, certified (the first-order certificate, which is what IPOPT and SNOPT report), `infeasibility_second_order = kLimited`, a message that began with "certified to first order" up to 0.2.2 and begins with "locally infeasible to first order only" since 0.2.3 |
| REFUTED, budget left | escape: the phase restarts from the lower point (`max_restoration_escapes = 3` per entry, within `max_restoration_entries`) |
| REFUTED, budget spent or lower point unevaluable | `kNumericalError` since 0.2.3, before that `kInfeasible`, **uncertified**, `StopReason::kRestorationSecondOrderRefuted` (new), `infeasibility_second_order = kRefuted`; v3: the message states the mode's claim and the actual cause (escape budget spent / no iterations left / the lower point could not be evaluated), section 13.4 |
| a work / time / stop limit arriving inside the check (honoured before an operation) | `kWorkLimit` / `kTimeLimit` at the restored point, or `kInterrupted` / `kStopRequested` at the restoration-entry point -- the paths a sub-solve stopped by the same limit takes; never a verdict |
| (0.2.3) a work / time / stop limit already in force when the check is due | as a limit arriving inside it (the row above), with no work done; counted in `restoration_second_order_limit_stops` |
| (0.2.3) the check cannot evaluate the model (`kEvaluationFailed`) | `kNumericalError` with `StopReason::kEvaluationFailure`; no word |
| (0.2.3) LIMITED because the multiplier is not stationary (`kMultiplierInconsistent`) | `kNumericalError` with `StopReason::kRestorationNoClaim`: the word says that the point is stationary; no word |

`SecondOrderCheckState` (core/solver_status.h) is `{kNotRun, kPassed, kLimited, kRefuted}`: the
ruling named three states; `kRefuted` is added (flagged) because the refuted exit would otherwise
have to report "not run" or "limited", both false.

### 6.1 What the verdict and the check verify, term by term (0.2.3)

`f` is `feasibility_tol`, `t` is `optimality_tol`, `J` the constraint Jacobian at the returned point,
`a` one of its rows, `d` a direction. The verdict's test runs after the check, at the returned point
and with the returned `lambda` and `z`. The check uses the same point, with the multipliers cut to
their intervals. Both read the rows in the caller's units and judge the slope in the caller's columns.

| Term | The verdict's test | The check |
| --- | --- | --- |
| Free variable | component of `J'lambda` at most `t` in size | at most 1e-3 times the sum of the absolute terms over the counted rows, plus `t`; for "passed" at most `t` |
| Variable within `f` of one bound | the part that points away from the bound at most `t`; bound multiplier times distance at most `t` | the part that points away from the bound: as for a free variable |
| Variable within `f` of both bounds, or fixed | only bound multiplier times distance, at most `t`; the slope itself has no limit | nothing. The variable can move by at most `f` each way |
| Row violated by more than `2 f` | multiplier within `t` of 1 or -1 | multiplier 1 or -1 |
| Row violated by more than `f`, at most `2 f` | any multiplier of its interval | multiplier 1 or -1 |
| Row within `f` of its bound | any multiplier of its interval | the returned one, cut to its interval |
| Inequality satisfied by more than `f` | can carry a multiplier; multiplier times distance at most `t`, for each row alone | not counted |
| Equality set aside as dependent | multiplier 0. Violated by more than `f`, restoration first goes on over every row and gives it one; with no iteration left for that, a violation above `2 f` gives no verdict | not counted within `f`; else counted with 1 or -1 |

The interval of a multiplier is [-1, 1] for an equality and [0, 1] for an inequality.

The second-order statement:

| Term | Directions looked at | Multiplier with which its curvature enters |
| --- | --- | --- |
| Row violated by more than `f` | no condition | 1 or -1 |
| Row within `f`, multiplier more than 1e-6 inside its interval | held: `a.d = 0` | the returned one |
| Row within `f`, multiplier at an end of its interval | one side of `a.d = 0` | the returned one |
| Inequality satisfied by more than `f` | no condition | none, also where it carries a multiplier |
| Equality set aside, within `f` | no condition | none; as a held row it would only narrow the directions |
| Variable within `f` of one bound | held if its slope exceeds `t` plus 1e-6 times the size of the terms, else one side | - |
| Variable within `f` of both bounds, or fixed | held | - |
| Free variable | no condition | - |

The check says "passed" only with exact second derivatives, or where no direction but zero is left.
A satisfied inequality with a small multiplier can be far from its bound and still hold the slope,
and its curvature is then not read. That is why "passed" needs the slope over the counted
constraints: `2 (x - y) = 0`, `1 - 1.0001 x + y <= 0`, `x - v^2/10 <= 0` is feasible at `x = y = 1e4`,
and the phase can end at `x = y = -0.004`, `v = 0`, where the last constraint is satisfied by 4000
tolerances with the multiplier 1e-4, and along `v = sqrt(10 x)` the violation falls from 1 to 0.

## 7. Accounting and limits (R5)

* Every LAPACK decomposition (SVD, symmetric eigen) and every `hven::linear` factorization the check
  performs is added to `SqpCounters::factorizations` (hence `SolveResult::work.factorizations`) and
  is refused before it starts when `max_factorizations` is reached;
  `restoration_second_order_factorizations` is the breakdown.
* Model callbacks: the escape point's full evaluation -> `evals_full`; probes and the escape search
  -> `evals_values`; the Hessian -> `eval_hess_calls`; Jacobian-only differences ->
  `restoration_second_order_jacobian_evals`. Each attempted call is counted before it is made. On an
  `Nlp` problem the public `work.*` counters are taken at the callback boundary and include all of
  them (test `PublicEvaluationCountersEqualTheModelsOwnTallies`, exact and quasi-Newton).
* The time limit and the stop token are polled before every decomposition, factorization, model
  evaluation, assembled product and probe: **limits are honoured before every operation**. A limit
  that arrives DURING an operation is seen at the next poll; if that operation completed a verdict
  (the last probe, the last escape evaluation, a terminal Hessian, eigen-decomposition or inertia
  factorization), there is no next poll and the verdict is returned -- "converged beats stop"
  (ruling V3-3a, no code change; pinned by
  `SecondOrderCheck.V3_3a_ALimitArrivingDuringTheTerminalOperationKeepsTheVerdict`). v2's sentence
  "one arriving during the check cuts it" overstated this and is withdrawn.
* v3 reversed v2's entry exemption (ruling V3-3b): a stop, a deadline or an exhausted factorization
  budget already in force when the check starts made it do NO work and return LIMITED, the
  first-order certificate standing. 0.2.3 REVERSES the second half: the check still does no work,
  and the solve ends with that limit or stop. The certificate it left standing was "infeasible"
  without the second-order check, at points that can be maxima of the violation. `common.threads`
  is applied to every factorization and LAPACK call.
* Zero cost when idle: nothing in the check runs, and no counter moves, unless a certification event
  is reached (evidence: the bit-identical count in section 10).

Counters (appended last, v1's seven replaced): `restoration_second_order_checks = _passed + _limited
+ _escapes + _refuted_stops + _limit_stops` (0.2.3: a check that met a limit already in force is
in `_limit_stops`; no counter added), `_factorizations`, `_jacobian_evals`
(`kSqpCountersFieldCount` 131 -> 139, `sizeof(SqpCounters)` 1568 -> 1632).

## 8. Scaling (R6)

Everything is measured in the ENGINE's column metric: `resto_base` is the column-scaled model when
the engine's column scaling is active, so direction norms, FD steps, probe radii and the large
tier's shift follow the engine's units. Invariant, to rounding: the critical cone and h'' along a
physical direction (both defined by h); the composite threshold (cancellation-relative); the small
tier's PSD decisions down to the eigen-solver's backward error (inertia on a face is basis-invariant,
Sylvester); uniform scaling of h (every ratio). NOT invariant: the large tier's `1e-6 s` shift and the
local radius `0.1 (1 + ||x||_inf)` (any length scale must come from somewhere); the absolute
stationarity floor of bound prices; and individual ROW scaling, which changes the l1 merit itself
(`h` weighs rows by their units), so no row-scale invariance is available or claimed. Fixtures'
column-scaled copies (one column by 1e4, another by 1e-3) give the same verdict
(`ColumnScaledCopiesGiveTheSameVerdict`).

## 9. Other changes

* **R8**: `equality_row_is_negligible` gains a coordinate-scale floor -- one unit of the engine's
  column metric beside `|x_i|` and the motion -- so a row-supported coordinate standing at
  `x_i = x'_i = 0` still counts its derivative (review N11: `c = 1 + x1` at `x1 = 0` was "negligible").
  What it claims: the gradient is negligible at the engine's column scale. Row-scale invariant;
  column scale enters through the engine's metric.
* Stale docs fixed: `core/solver_status.h` no longer names the retired inconsistent-equalities exit
  among the live uncertified shapes; `docs/guides/snopt-like-configuration.md` likewise;
  `to_string(MessageKind)` / `to_string(StopReason)` counts corrected.

## 10. Evidence of v2 (2026-12-04; counters and statuses, co-run, wall informational; v3: section 13.6)

Base = m8 b9b6fffc8 (v1's base binary and its sweep outputs, reused: same binary, lane, options and
protocol); v2 = ainf-fix 55b61857c, Release lane binary from hven-bench-qpc e806548. Every TRAIN member
of hs-27 (21), cutest-nlp (23) and cutest-small-dense (97), checked against the split pins (no HOLDOUT
problem run or read), under default / sqp-qn / sqp-ssn / sqp-ipm: 564 cells, of which the 17
deadline-truncated in both v1 runs were not run (547 run). One box lane, one process per physical
core, MKL_NUM_THREADS=1. Files: `/home/ghecht/hvb-data/tmp/ainf-fix-v2/` (README.txt, movers.txt,
six.txt, states.txt, cost.txt).

* **Bit-identical: 526 of 547** (522 with every common column equal and all eight new counters 0,
  plus 4 sqp-ssn cells throwing the same pre-existing SSN start-price error in both).
* **Movers (16, all from a false certificate, none solved -> unsolved):** FLETCHER (4 labels),
  LOOTSMA (4), HS92 (default, sqp-ssn, sqp-ipm), HS88 (default, sqp-ipm), HS90 (sqp-ssn) go
  infeasible -> optimal at the known optima; HS88 sqp-ssn -> max_iter and MSS1 sqp-ssn ->
  numerical_error (both no longer falsely certified; still unsolved). The same set as v1.
* **Check outcomes:** 23 checks in 21 cells: 18 refuted-and-escaped, 5 passed (BURKEHAN x4,
  LEWISPOL sqp-qn), 0 limited, 0 refuted stops, 0 limit stops. Every certified kInfeasible cell
  (5) carries `infeasibility_second_order = passed`. 5 further cells change cost columns only (the
  passes' decompositions and Jacobian evaluations).
* **Cost where it fires:** at most 15 decompositions (FLETCHER: its face enumeration) and 6
  Jacobian evaluations per check; largest problem MSS1 (n = 90, m = 73): 1 decomposition, 1 Jacobian
  evaluation, 12 ms against a 6665-factorization solve. No sweep cell exceeds n = 105: the large
  tier is exercised by unit tests only.

## 11. What is NOT fixed

* **HS88 and MSS1 under the `sqp-ssn` label** are no longer falsely certified, but after the escape
  they still do not solve (v1: max_iter near the optimum; numerical_error at a feasible point) -- a
  semismooth-Newton tier convergence matter downstream of the escape, UNRESOLVED here.
* Genuine local infeasibility is still reported as such (LEWISPOL under `sqp-qn`), now with the
  second-order state that says what was established.
* A refutation can be missed (LIMITED): curvature beyond the enumeration or Lanczos bounds,
  confirmations out of reach of the local radius, quasi-Newton large problems, decision curvatures
  beyond the Hessian-evaluation bound (v3). v3: an exact-mode refutation rests on the model's exact
  h''(x; d) < 0 along a critical d (a proof, up to the stated rounding and the probes' noise guard);
  a differenced "refutation" asserts only a strictly lower-violation point within the local radius,
  and CAN occur at a genuine strict local minimizer (re-review finding 1, pinned as such).
* macOS / Accelerate behaviour of the large tier and of the new LAPACK calls is UNOBSERVED.

## 12. What other solvers do

Unchanged from v1, and still from memory (none of the papers is on this machine; UNVERIFIED against
the text): Byrd, Curtis & Nocedal (2010), SNOPT (Gill, Murray & Saunders 2005) and IPOPT (Waechter &
Biegler 2006) all report local infeasibility on a first-order test. hven now adds a second-order
check at certification events, and reports when that check is limited rather than presenting a
first-order certificate as more.

## 13. Design v3 (2026-12-04): what changed, and the exact claim of each mode

The scoped re-review of v2 (Codex, `.superpowers/ainf-fix-codex-rereview-2026-12-04.log`) returned
NOT READY with two numerical counterexamples and four further findings. The settler's rulings
V3-1 .. V3-6 are implemented as follows; nothing else in the design changed.

### 13.1 Exact decision curvatures (V3-1a; finding 1)

Finding 1: one free variable, `eta = 2^-26` (the difference step at x = 0), K = 4096,
`P(y) = y^2 - 33/8 y^3 + 63/16 y^4 - 3/2 y^5 + 3/16 y^6`, kink row `c1 = -K x^2` (price 1/2),
violated `c2 = 1 + K eta^2 (P(x/eta) - (x/eta)^2)`. Near 0, `h = 1 + K eta^2 P(x/eta)` and
`P(y) = y^2 + O(y^3)`: x = 0 is a STRICT local minimizer. The forward difference reads
`q1 = -2K, q2 = -3K`, so `h'' = |q1| + q2 = -K`, and since `P(1) = -1/2, P(2) = -2, P(4) = -8`
the three probes at `eta, 2 eta, 4 eta` realise exactly the predicted decrease: v2 refuted a strict
local minimizer. The forward difference's O(eps) truncation moved the curvature transition below
all three probes; three finite scales cannot repair that.

v3, EXACT mode: the decision curvatures are the model's second derivatives. The violated rows'
contribution `sum_viol sigma_k q_k = d' (sum_viol sigma_k grad^2 c_k) d` is ONE Hessian evaluation
with multipliers sigma on the violated rows, 0 elsewhere, objective weight 0 (the model contract,
`detail/model/nlp_model.h`, takes `obj_scale` and emits the objective block as structural zeros at
0, so weight 0 is expressible and no objective-only evaluation is subtracted). Each kink row that
enters h'' individually -- every kink equality (`|q_k|` on its face, `sign(a.d) q_k` off it) and
every kink inequality on its face (`max(0, q_k)`) or left on its violating side (`q_k`) -- has its
own evaluation with a unit multiplier (the contract offers no cheaper exact per-row route: no
Hessian-vector product, no per-row Hessian). The evaluations are made when the first candidate
needs them, exact zeros pruned, and shared by every later candidate of the check (the point does not
move). Each is polled before and counted when attempted (`eval_hess_calls`, the public
`work.hessian_evals`). Their number is bounded by `kSecondOrderMaxCurvatureEvals = 106` per check
(the dense bound plus one: never more curvature callbacks than the differenced dense tier spends on
generator columns); a candidate that would need more is LIMITED (`kCurvatureEvalBound`). The
threshold is `1e-6 (|q_viol| + sum_kink |q_k|) + 2 n eps_mach (sum of the quadratic forms' absolute
terms)` -- cancellation-relative plus the quadratic forms' rounding. Exact mode makes no Jacobian
difference at all (`restoration_second_order_jacobian_evals` is 0 under exact derivatives).

On finding 1, exact mode reads `|q1| + q2 = 2K + 0 > 0`: no candidate, LIMITED (the generator's
`-K` is an unconfirmed proposal), never refuted.

### 13.2 What a refutation claims, per mode (V3-1a, V3-1b)

* **EXACT:** `h''(x; d) < -thr` along a critical d proves h decreases along the line at every
  sufficiently small step (section 3): x is not a local minimizer of h. The three shrinking probes
  `4 t1, 2 t1, t1` inside the capped local radius remain, as a guard against evaluation noise ONLY:
  each must realise `h0 - h(x + t d) > e0 + t eps1`, a decrease the stated evaluation noise, kink
  offsets and first-order residual cannot produce. They no longer require agreement with the
  quadratic prediction within [1/2, 2] (an over-realised decrease is still a decrease, and the exact
  h'' is the proof). An escape still needs an evaluated lower point.
* **DIFFERENCED (quasi-Newton):** no finite sampling is a proof. The mechanism is unchanged (forward
  difference, three shrinking probes inside the capped radius, each realising between 1/2 and 2
  times the predicted decrease), and the claim is exactly what is verified: **a strictly
  lower-violation point exists within the local radius of the point, confirmed at three shrinking
  scales.** Nothing in this mode says or implies that x is not a local minimizer: on finding 1 it
  escapes from a strict local minimizer, and that is pinned as documented behaviour
  (`SecondOrderCheck.V3Finding1_AStrictMinimizerUnderDifferenceBias/Differenced`) together with the
  fact that the escape lands where the evaluated true h is strictly lower.
* **The escape point** in both modes is a point whose evaluated h is strictly below h0: the search
  starts from the 4 t1 probe point itself (h already evaluated there, the same expression) and only
  moves to a point whose evaluated h is lower; the final test `h_best < h0` refuses otherwise. This
  was already the case in v2 and is now asserted by tests.
* **(0.2.3) Where the multiplier leaves a slope** the cone made from it is not the critical one, and
  h can fall along the direction to first order already. The proof under EXACT does not apply; what
  is claimed is the evaluated lower point. The public texts therefore say "along a straight line or
  a curved path" and not "along a critical direction".

The public prose (SecondOrderCheckState, StopReason::kRestorationSecondOrderRefuted, the
`restoration_second_order` message kind, the result message, CHANGELOG, trace schema) says this per
mode. The identifiers (`kRefuted`, `kRestorationSecondOrderRefuted`, the trace values `escaped` /
`refuted`) are unchanged: renaming public enumerators is outside the rulings; their documentation
carries the per-mode claim.

### 13.3 Differenced mode never passes (V3-2; finding 2)

Finding 2: `c = 1 - x^2 + 2/(3 eta) x^3`, violated, at x = 0: `c''(0) = -2`, a strict local maximum
of h, but the dense differenced column at step eta reads `J(eta) = -2 eta + 2 eta = 0`: a zero
generator, `||H - H'|| = 0`, and v2 PASSED. A symmetric difference bias is invisible to the
asymmetry estimate. v3: differenced mode never reports PASSED in any tier. An exhaustive dense
search that finds nothing (including a cone `{0}`) is LIMITED (`kDifferencedNoProof`), and the
message says "no negative curvature was found at the differencing resolution, which under
differenced second derivatives proves nothing" (since 0.2.3 every message of a LIMITED check opens
with what was not decided, and names the linearized proof after it); the large tier was already
never a pass (`kNotExhaustive`). **Over-broad on the cone `{0}`: corrected by ruling V3-7, section 13.7.** Exact mode is unchanged on this point; on finding 2 it reads `c'' = -2` exactly,
a `+e1` candidate's probes see h rise (the cubic) and are refused by the noise guard, and `-e1`
refutes with an evaluated lower point.

### 13.4 Limits, the unevaluable lower point, the large tier's tolerance (V3-3, V3-4, V3-5)

* **V3-3a** (finding 3, limits arriving during the terminal operation): no code change; the true
  statement is "limits are honoured before every operation" (section 7, corrected).
* **V3-3b** (finding 3, limits already in force): reversed, section 7. Bucket: `_limited`; since 0.2.3
  `_limit_stops`, and the solve ends with the limit.
* **V3-4** (finding 4): the large tier's pass is a shifted-tolerance statement by design: no reduced
  eigenvalue below `-1e-6 max|H_ij|` (`kSecondOrderLargeShiftRel`); the dense tier's is "no reduced
  eigenvalue below `-max(64 n eps ||H||_F, ||H - H'||_F)`". Both are now written "passed to the
  stated tolerance" in the public enum prose. The review's in-shift case (n = 106,
  `H = diag(-5e-7, 1, ..., 1)`, no held rows) passes and is pinned as documented behaviour
  (`SecondOrderCheck.V3_4_TheLargeTierPassesToItsStatedShiftedTolerance`).
* **V3-5** (finding 5): the refuted exit's message states the actual cause: "the restoration escape
  budget was spent", "no iterations were left to restart restoration from it", or "the
  lower-violation point could not be evaluated (a model evaluation threw or was not finite)"
  (carried in the result's message detail; `SqpResult` gains no field).

### 13.5 Tests (V3-6), failing first against v2 (01160fe52)

Check level, both modes: `V3Finding1_...` (exact: not refuted; differenced: escape strictly lower
in true h, inside the radius), `V3Finding2_...` (exact: refuted along -e1; differenced: LIMITED,
never passed), `V3_3a_...` (a stop raised inside the last model callback leaves the verdict; the
review's large-tier zero-Hessian case passes), `V3_3b_...` (stop, deadline, work budget in force at
entry: LIMITED, zero callbacks, zero decompositions), `V3_4_...` (in-shift pass, exact; LIMITED
differenced). Driver level: `V3_1b_...` (the refuted message per mode), `V3_2_...` (a quasi-Newton
convex control is LIMITED with the differencing message), `V3_3b_...` (a work budget exhausted at
the check: certified, LIMITED, no work; a work limit arriving inside the check is still the
work-limit exit), `V3_5_...` (an unevaluable lower point says so), and the pinned callback test's
second-order state. The failing-first log is in the v3 evidence directory (section 13.6).

### 13.6 Evidence (v3)

Code and tests: ainf-fix f57180a21. Files: `/home/ghecht/hvb-data/tmp/ainf-fix-v3/` (README.txt,
failing_first_v2.log, ctest logs, movers.txt, v2_to_v3.txt, states.txt, cost.txt).

* **Failing first** (the new tests against v2's sources, 01160fe52): the exact half of finding 1, both
  halves of finding 2, V3-3b at check level (all three limits, both modes) and at driver level (work
  budget, and the pinned callback test's new second-order assertion), the per-mode refuted message,
  the quasi-Newton never-pass, and the unevaluable-point message all FAIL on v2; the differenced half
  of finding 1 (an escape to a strictly lower true h), V3-3a, V3-4 and the in-check work limit PASS on
  v2, as they must (behaviour v3 keeps and now pins).
* **ctest, final code**: Release 4359/4359 passed, Debug 4359/4359 passed (both complete runs at
  f57180a21). No golden or pin outside the second-order tests moved.
* **Sweep** (same 547 TRAIN cells, binary/lane/protocol as v2, counters and statuses, co-run, wall
  informational; base outputs reused): **bit-identical to base 522 of 547** (plus the same 4 sqp-ssn
  cells throwing the same pre-existing error), the same 16 status movers as v2 (FLETCHER x4, LOOTSMA
  x4, HS92 x3, HS88 x2, HS90 sqp-ssn to optimal; HS88 sqp-ssn to max_iter and MSS1 sqp-ssn to
  numerical_error, both still unsolved, neither solved at base); **no solved -> unsolved**.
* **v2 -> v3: 16 cells differ, 527 identical.** (a) The two certified quasi-Newton cells move
  `passed -> limited` and stay certified `kInfeasible`: BURKEHAN sqp-qn (cone dimension 1: the
  differenced search found nothing, V3-2) and LEWISPOL sqp-qn (cone dimension 0: v2's pass was the
  cone-{0} shortcut, which the ruling's "never passes in any tier" also removes in differenced mode).
  (b) Every exact-mode refutation cell (FLETCHER, HS88, HS92, LOOTSMA under default / sqp-ipm /
  sqp-ssn; HS90 and MSS1 under sqp-ssn) still escapes; its check now makes no Jacobian difference
  (`restoration_second_order_jacobian_evals` 1 or 2 -> 0, `eval_jac` down by the same) and evaluates
  the exact curvatures instead (`eval_hess` +1 per check where only violated rows enter; FLETCHER +2;
  MSS1 +37: the violated sum plus 36 kink rows, inside the 106 bound). The exact curvatures differ
  from v2's differences in the last digits, so kappa, the probe step and the escape point move at
  rounding level and the trajectory after the escape follows: objectives agree to 1.6e-14 relative or better
  except HS92 default / sqp-ipm (127 -> 115 iterations, the same optimum 1.36265681 to 1e-10) and
  MSS1 sqp-ssn (still numerical_error at a feasible point, objective 1.4e-4 relative apart; 6665 -> 5959 factorizations). No exact
  cell changed outcome class. No quasi-Newton refutation cell (FLETCHER, LOOTSMA sqp-qn) changed at
  all.
* **Check outcomes** (23 checks in 21 cells): 18 escaped, 3 passed (BURKEHAN under default, sqp-ipm,
  sqp-ssn), 2 limited (BURKEHAN, LEWISPOL under sqp-qn), 0 refuted stops, 0 limit stops. Every
  certified kInfeasible cell (5) carries `passed` (exact) or `limited` (quasi-Newton).
* UNOBSERVED: macOS / Accelerate behaviour of any of this; the large tier on real problems (no sweep
  cell exceeds n = 105).

### 13.7 Rulings V3-7 and V3-8 (2026-12-04)

* **V3-7 (corrects V3-2, which was over-broad).** A critical cone of dimension 0 is a FIRST-order
  fact: the strong rows are read from the exact Jacobian at x and the sub-solve's prices
  (`classify()`; bound prices `g = J'm` from the same Jacobian), and their rank from a
  rank-revealing SVD (dense tier) or a count of negative pivots that shows full column rank (large
  tier, at least n strong rows; section 5). No second derivative, exact or
  differenced, enters; the second-order necessary condition holds vacuously. The cone `{0}` is
  therefore `passed` in BOTH modes. The determination is made BEFORE the generator is built (v3
  built the differenced generator first, n Jacobian differences, and then discarded it), so the pass
  uses no differenced quantity and costs no Jacobian difference and no Hessian evaluation in either
  mode: dense, one SVD; large, one factorization (one that is not clean or has another count
  establishes nothing, and the search decides). Differenced mode still never
  passes on a curvature search: a cone of dimension > 0 whose search finds nothing stays LIMITED
  (`kDifferencedNoProof`). Pinned: `SecondOrderCheck.V3_7_ACriticalConeOfDimensionZeroPassesInBothModes`
  (dense and large, zero Hessian / Jacobian-difference / product evaluations),
  `...V3_7_ADifferencedConeOfPositiveDimensionWithoutNegativeCurvatureIsLimited` (control), and
  end to end `SqpSecondOrderCertificate.V3_7_AZeroDimensionalConePassesInBothModes`.
* **V3-8: one rule for every stop source.** v3 gated the check on `!st.interrupted`, so a callback's
  `kStop` returned on the restoration's converged terminal row skipped the check (certified,
  `not_run`) while a token requested on the same row made it LIMITED (`kLimitInForce`). The gate is
  removed and the check's poll reads the callback latch beside the token: a stop in force at entry,
  from either source (a callback's `kStop` or `kStopReturnBest`, or the token), makes the check do
  no work and return LIMITED, the first-order certificate standing. Statuses are unchanged
  ("converged beats stop"); only the second-order state (`not_run` -> `limited`), the
  `restoration_second_order_checks` / `_limited` counters, the trace's `restoration_second_order`
  message and the result message's detail ("a stop request was already in force when it started,
  so it did no work") move. Pinned: `Callback.SqpCallbackStopAndTokenStopOnTheRestorationsConvergedRowLimitTheCheckAlike`
  (the two solves agree on status, state, message and every counter) and the second-order
  assertions added to `Callback.SqpStopOnTheRestorationsConvergedRowIsANoOpAndKeepsTheCertifiedExit`.
  (Since 0.2.3 a stop in force ends the solve `kInterrupted`, from either source; section 7. The
  two tests are now `Callback.SqpCallbackStopAndTokenStopOnTheRestorationsConvergedRowStopBeforeTheCheckAlike`
  and `Callback.SqpStopOnTheRestorationsConvergedRowStopsBeforeTheSecondOrderCheck`.)

### 13.8 Evidence (V3-7, V3-8)

Code and tests: ainf-fix 019b08cdd. Files: `/home/ghecht/hvb-data/tmp/ainf-fix-v3b/` (README.txt,
failing_first_v3.log, ctest logs, movers.txt, v3_to_v3b.txt, states.txt, cost.txt).

* **Failing first** (the new tests against v3's sources, 130c77562): the dimension-0 check test fails
  in both modes (differenced dense: LIMITED `kDifferencedNoProof` after 2 Jacobian differences;
  differenced large: LIMITED `kNotExhaustive`; exact dense and large: passed, but after an unneeded
  Hessian evaluation, large also an inertia factorization), the end-to-end quasi-Newton test fails
  (LIMITED), and both callback tests fail (callback stop: `not_run`, no check, while the token stop
  is LIMITED; the messages differ). The positive-dimension differenced control and the token test
  pass on v3, as they must.
* **ctest, final code**: Release 4366/4366, Debug 4366/4366 (both complete runs at 019b08cdd; the 7
  new test instances are the only additions). No existing assertion changed; no pin moved.
* **Sweep** (the same 547 TRAIN cells, binary/lane/protocol as v3, base outputs reused):
  **bit-identical to base 522 of 547**, the same 16 status movers as v3 (identical rows), the same 4
  sqp-ssn cells throwing the same pre-existing error; **no solved -> unsolved**.
* **v3 -> v3b: 1 cell differs, 542 identical** (4 without a status row in either). LEWISPOL sqp-qn
  (cone dimension 0, trace `k = 0`): `limited -> passed`, still certified `kInfeasible`;
  `restoration_second_order_jacobian_evals` 6 -> 0 and `eval_jac` 26 -> 20 (v3 built the
  differenced generator before reading the cone); factorizations unchanged (the one SVD). BURKEHAN
  sqp-qn (cone dimension 1) stays LIMITED, unchanged. No exact-mode cell, and no cell whose check
  did not run, moved; no sweep cell hits a callback stop on a restoration terminal row (V3-8 is
  exercised by the tests only).
* **Check outcomes** (23 checks in 21 cells): 18 escaped, 4 passed (BURKEHAN under default, sqp-ipm,
  sqp-ssn; LEWISPOL under sqp-qn), 1 limited (BURKEHAN sqp-qn).
