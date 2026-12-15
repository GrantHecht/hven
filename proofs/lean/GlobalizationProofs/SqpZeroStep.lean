import GlobalizationProofs.Funnel

/-!
# SF-6: the zero-step short-circuit and its TR-inactive conjunct (sqp-rep #20)

Menu entry SF-6, code pinned at `m8-api-round` @ f651ed1f8: the driver's zero-step short-circuit
(`src/sqp/sqp_solver.cpp`, `:11290` region at the menu's pin: kernel no-motion ∧ TR inactive →
accept unjudged + adopt multipliers), `note_unjudged_commit`
(`include/hven/detail/sqp/globalization/funnel.h:451`). Published reference: KLV26 Alg. 2's
"‖d‖ = 0 → acceptable" [held]; the TR-INACTIVE conjunct is hven's refinement.

Proved, in the ONE-DIMENSIONAL UNCONSTRAINED model (the quadratic QP `q(d) = g·d + (d²/2)·h`
on `|d| ≤ Δ`, no rows, no bounds, no multipliers):
* `zero_step_inactive_kkt` — the accept half, in this model: if `d = 0` solves the QP with the
  radius INACTIVE (`Δ > 0`), then `g = 0`. Real constrained QP stationarity involves rows,
  bounds and multipliers and is NOT generally `g = 0`; the constrained KKT statement is not
  modelled here (Z3).
* `zero_step_active_not_kkt` — **a model artifact (logical countermodel), NOT a
  shipped-reachable witness**: at radius `Δ = 0` exactly, `d = 0` "solves" the QP at `g = −1`.
  Shipped options EXCLUDE `Δ = 0`: `trust_region_min > 0` is validated
  (`src/sqp/sqp_options.cpp:202-215`, default `1e-10`, `include/hven/sqp/sqp_options.h:708`)
  and the driver exits at the floor before the radius reaches 0 (`sqp_solver.cpp:11826-11864`).
  The theorem shows the TR-inactive conjunct is not vacuous in the model; the earlier claim
  that it is "strictly necessary" for the shipped gate is WITHDRAWN — a positive-radius,
  shipped-reachable active-radius counterexample is not provided.
* `unjudged_zero_commit_preserves` — the funnel half of the EXACT-ZERO IDEALIZATION only: a
  commit whose trial point has the CURRENT measures preserves membership with the width
  untouched (`note_unjudged_commit` only clears the retraction flag). The code commits a step
  satisfying a numerical no-motion TOLERANCE, not exact zero (`sqp_solver.cpp:11431-11467`), so
  `h` and `f` may move within the tolerance; the measure perturbation is NOT quantified here
  (Z2, model–code item 16).

## Code hypotheses

Z1. The gate is exactly (kernel no-motion test passed) ∧ (radius inactive at the step); the
    no-motion test reads `qp_no_motion_tol` (`include/hven/detail/qp/qp_problem.h:212-214`;
    applied `sqp_solver.cpp:11431-11442`).
Z2. The EXACT-zero idealization: the code installs `x + p` with `‖p‖∞` at most the no-motion
    tolerance, not `x` itself — so `h` and `f` may move within the tolerance. That gap is
    README model–code item 16's (no stay constructor is modelled for it); the theorem here is
    the idealization's half, as the menu's SF-6 states it; the tolerance-sized perturbation of
    the measures is unquantified.
Z3. One-dimensional UNCONSTRAINED model: the first-order content along one feasible direction
    only. The constrained QP's stationarity (rows, bounds, multipliers) is not modelled; the
    1-D statement is the witness dimension (consistent with F12's and the class's other
    instances), not a componentwise carry-over claim.
Z4. Exact arithmetic.
-/

namespace GlobalizationProofs

namespace SqpZeroStep

/-- **The accept half, 1-D unconstrained model** (Z3): `d = 0` solves the QP with the radius
INACTIVE (`Δ > 0`) ⟹ `g = 0`. In this model the unjudged zero-step accept commits a
model-stationary point; the constrained KKT statement (rows, bounds, multipliers) is not
modelled. -/
theorem zero_step_inactive_kkt {g h Δ : ℝ} (hΔ : 0 < Δ)
    (hmin : ∀ d, |d| ≤ Δ → (0 : ℝ) ≤ g * d + d ^ 2 / 2 * h) : g = 0 := by
  by_contra hg
  -- step along −sign(g) with length t = min(Δ, |g|/(|h|+1)) decreases the model
  set t := min Δ (|g| / (|h| + 1)) with ht
  have hgpos : 0 < |g| := abs_pos.mpr hg
  have hh1 : (0 : ℝ) < |h| + 1 := by positivity
  have ht0 : 0 < t := lt_min hΔ (div_pos hgpos hh1)
  have htle : t ≤ |g| / (|h| + 1) := min_le_right _ _
  have hkey : t * (|h| + 1) ≤ |g| := (le_div_iff₀ hh1).mp htle
  obtain ⟨d, hdball, hgd, hd2⟩ : ∃ d, |d| ≤ Δ ∧ g * d = -(|g| * t) ∧ d ^ 2 = t ^ 2 := by
    rcases le_or_gt 0 g with hgs | hgs
    · exact ⟨-t, by rw [abs_neg, abs_of_pos ht0]; exact min_le_left _ _,
        by rw [abs_of_nonneg hgs]; ring, by rw [neg_pow]; norm_num⟩
    · exact ⟨t, by rw [abs_of_pos ht0]; exact min_le_left _ _,
        by rw [abs_of_neg hgs]; ring, rfl⟩
  have := hmin d hdball
  rw [hgd, hd2] at this
  -- 0 ≤ −|g|t + t²h/2 ≤ −|g|t + t²(|h|+1)/2 ≤ −|g|t + t|g|/2 = −|g|t/2 < 0
  have hhb : h ≤ |h| + 1 := by nlinarith [le_abs_self h]
  nlinarith [mul_le_mul_of_nonneg_left hkey ht0.le, sq_nonneg t, mul_pos hgpos ht0]

/-- **A model artifact (logical countermodel), not a shipped-reachable witness**: with the
radius `Δ = 0` exactly, `d = 0` solves the QP at a NON-stationary iterate — `g = −1 ≠ 0` and
the zero step is "optimal" (the only feasible step). It shows the TR-inactive conjunct is not
vacuous IN THE MODEL. Shipped code excludes the witness (`trust_region_min > 0`,
`sqp_options.cpp:202-215`; the floor exit fires first, `sqp_solver.cpp:11826-11864`), so no
necessity claim for the shipped gate is made. -/
theorem zero_step_active_not_kkt :
    (∀ d : ℝ, |d| ≤ 0 → (0 : ℝ) ≤ (-1) * d + d ^ 2 / 2 * 0) ∧ (-1 : ℝ) ≠ 0 := by
  constructor
  · intro d hd
    have : d = 0 := abs_nonpos_iff.mp hd
    rw [this]; norm_num
  · norm_num

/-- **The funnel half, exact-zero idealization only** (Z2): an unjudged commit whose installed
point carries the CURRENT measures, with the width untouched (`note_unjudged_commit` clears
only the retraction flag, `funnel.h:451`), preserves funnel membership and never widens — a
modelled STAY, the shape `FallbackSound`'s stay case and the convergence layer absorb
(`stayFb_sound`, `capRun_invariant`). The code's commit is to the no-motion TOLERANCE
(`sqp_solver.cpp:11431-11467`), not exact zero, so the identical-measures hypothesis is the
idealization's, not the code's (model–code item 16). -/
theorem unjudged_zero_commit_preserves {X : Type} (D : LSData X) (st st' : St X ℝ)
    (hx : D.meas st'.x = D.meas st.x) (hs : st'.s = st.s)
    (hmem : (curM D st).θ ≤ st.s) : (curM D st').θ ≤ st'.s ∧ st'.s ≤ st.s := by
  unfold curM at *
  rw [hx, hs]
  exact ⟨hmem, le_rfl⟩

end SqpZeroStep

end GlobalizationProofs
