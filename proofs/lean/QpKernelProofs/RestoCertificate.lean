import QpKernelProofs.Farkas

/-!
# A first-order certificate for the l1 constraint violation

Exact real arithmetic. A feasibility restoration that minimises the l1 violation of the rows
`c_E = 0`, `c_I ≤ 0` stops at a point `x` with value `c`, Jacobian `J` and multipliers. This file
proves what those multipliers certify about every step `d` with `l ≤ x + d ≤ u`.

With `viol t = Σ_E |t_i| + Σ_I max(t_i, 0)`, `θ = viol c`, multipliers `|y_E| ≤ 1`, `0 ≤ y_I ≤ 1`,
`z_l, z_u ≥ 0` (zero on infinite sides), `r = Jᵀy − z_l + z_u` and
`K = yᵀc − z_lᵀ(x − l) − z_uᵀ(u − x)`:

* `linViol_ge_core`: `viol (c + J d) ≥ K − Σ_j |r_j| |d_j|`, with no radius;
* `linViol_ge_lower`: if `|d_j| ≤ D_j`, then `viol (c + J d) ≥ L`, `L = K − Σ_j D_j |r_j|`;
* `linViol_ge_of_test`: if `θ − L ≤ ε θ`, then `viol (c + J d) ≥ (1 − ε) θ`, with no division;
* `linViol_ge_ratio`: the same with `G = (θ − L) / θ` in place of `ε`, for `θ > 0`;
* `weighted_ge_*`: a certificate for the scaled rows `s_i c_i` certifies the weighted violation
  `Σ_E s_i |c_i| + Σ_I s_i max(c_i, 0)` of the unscaled rows, and no other violation;
* `nonlinear_ge_*`: for affine equality rows and convex inequality rows the same bounds hold for the
  nonlinear weighted violation;
* `not_feasible_*`: for such rows and `θ > 0`, `G < 1` excludes feasible points of the box within
  the radii (and further out under the conditions of `not_feasible_of_dist_lt` and
  `not_feasible_in_box`). These conclusions are about the rows themselves; they do not depend on
  the weights.

The radii `D_j` are arbitrary reals, one per column; a scalar radius is the constant function. No
theorem fixes a rule that chooses them.

## Which rows, which box, which violation

* **Rows.** The certificate is about the rows the engine works with. Its inequality row value is
  `g`, or `g − ε_i` when the option that relaxes the inequality rows is on (here `ε_i ≥ 0` is that
  relaxation), times the row factor; it is never the slack-completed value (`slack_countermodel`).
* **Box.** `lo` and `hi` are the bounds the engine works with, that is its relaxed bounds, which are
  not necessarily the declared ones. Every bound needs the END of the step, `x + d` or `y`, to lie
  in that box. That `x` itself lies in it is a hypothesis of `ratio_nonneg`,
  `nonlinear_ge_ratio_dilated`, `not_feasible_of_dist_lt` and `not_feasible_of_dist_lt_div` only.
* **Violation.** The certified violation is the one of the engine's scaled rows. The violation of
  the unscaled rows is information only and is not certified: it can still decrease when `G = 0`
  (`unweighted_countermodel`).

## The limit of the certificate

The words "locally infeasible" are to be read as: no step within the bounds and the radii `D_j`
reduces the linearised constraint violation by more than the fraction `G`, on the solver's scaled
rows. Without convexity that is all. It does not say that `x` is a local minimiser of the violation,
nor that the rows have no solution, near `x` or elsewhere.

* The row `1 − x² ≤ 0` at `x = 0` (`first_order_limit`): `G = 0` for every radius, yet `x = 0` is
  the strict global MAXIMUM of the violation, and `x = 1` satisfies the row.
* A small `G > 0` limits the total linearised decrease within the radii, not its slope. For the
  equality rows `10⁻³ + d = 0`, `1 = 0` the ratio is `1/1001` for every radius, but the violation
  falls with slope `−1` (`small_ratio_slope`).
* Remark on `G = 0`: with positive radii and `x` in the box, `G = 0` does show that `x` is
  first-order stationary for the violation of the scaled rows. `G > 0` does not.

## What is not modelled

Every quantity is an exact real. Not modelled:

* rounding in `c`, `J`, `r`, `L` and `θ`;
* the rule that chooses the radii and `ε`;
* the residuals and the stopping test of the engine. Its stationarity residual contains the gradient
  of a proximal term, so `r` must be recomputed from `J`, `y` and `z`. Nothing here says that a
  converged phase gives a small `G`, or that a large `G` means a point that is not stationary;
* the proximal-switch mode of the restoration. It has no penalty weight, so its multipliers do not
  map to `Mult` by a division.

The multipliers are free parameters: any values that satisfy `Mult.Valid` give a valid bound,
whether or not the method that produced them has converged.
-/

namespace QpKernelProofs.RestoCertificate

open Matrix Finset

variable {ι κE κI : Type*}

/-! ### Data -/

/-- The l1 violation of row values `t`: equality rows `t = 0`, inequality rows `t ≤ 0`. -/
def viol [Fintype κE] [Fintype κI] (tE : κE → ℝ) (tI : κI → ℝ) : ℝ :=
  ∑ i, |tE i| + ∑ i, max (tI i) 0

/-- The l1 violation with row weights `s`. -/
def wviol [Fintype κE] [Fintype κI] (sE : κE → ℝ) (sI : κI → ℝ) (tE : κE → ℝ) (tI : κI → ℝ) : ℝ :=
  ∑ i, sE i * |tE i| + ∑ i, sI i * max (tI i) 0

/-- The rows linearised at a point `x`, and the box: values `cE, cI`, Jacobians `JE, JI`, and sides
`lo j`, `hi j` (`none` = infinite). For the solver these are the engine's own rows (an inequality
row is `g − ε_i` where the engine relaxes it by `ε_i`) and the engine's own bounds (relaxed, not
necessarily the declared ones). The structure does not require `x` to lie in the box; a theorem that
needs it has it as a hypothesis. -/
structure Rows (ι κE κI : Type*) where
  cE : κE → ℝ
  cI : κI → ℝ
  JE : Matrix κE ι ℝ
  JI : Matrix κI ι ℝ
  x : ι → ℝ
  lo : ι → Option ℝ
  hi : ι → Option ℝ

/-- Multipliers: `yE, yI` for the rows (divided by the penalty weight of the violation), `zl, zu`
for the lower and upper sides of the box (divided by the same weight). -/
structure Mult (ι κE κI : Type*) where
  yE : κE → ℝ
  yI : κI → ℝ
  zl : ι → ℝ
  zu : ι → ℝ

/-- What the certificate requires of the multipliers. The last two fields say that an infinite side
has multiplier zero (`infinite_side_countermodel` shows that they are needed). -/
structure Mult.Valid (M : Mult ι κE κI) (P : Rows ι κE κI) : Prop where
  yE_abs : ∀ i, |M.yE i| ≤ 1
  yI_nonneg : ∀ i, 0 ≤ M.yI i
  yI_le_one : ∀ i, M.yI i ≤ 1
  zl_nonneg : ∀ j, 0 ≤ M.zl j
  zu_nonneg : ∀ j, 0 ≤ M.zu j
  zl_none : ∀ j, P.lo j = none → M.zl j = 0
  zu_none : ∀ j, P.hi j = none → M.zu j = 0

namespace Rows

/-- `y` lies in the box `lo`, `hi`. The theorems assume this of the end of a step; a few also assume
it of `x`. -/
def InBox (P : Rows ι κE κI) (y : ι → ℝ) : Prop := ∀ j, InLo (P.lo j) (y j) ∧ InHi (P.hi j) (y j)

/-- The violation at the linearisation point, `θ`. -/
def theta [Fintype κE] [Fintype κI] (P : Rows ι κE κI) : ℝ := viol P.cE P.cI

/-- The linearised violation after the step `d`: `viol (c + J d)`. -/
def linViol [Fintype ι] [Fintype κE] [Fintype κI] (P : Rows ι κE κI) (d : ι → ℝ) : ℝ :=
  viol (P.cE + P.JE *ᵥ d) (P.cI + P.JI *ᵥ d)

/-- The stationarity residual `r = Jᵀy − z_l + z_u`. It has no proximal or barrier term. -/
def resid [Fintype κE] [Fintype κI] (P : Rows ι κE κI) (M : Mult ι κE κI) : ι → ℝ :=
  M.yE ᵥ* P.JE + M.yI ᵥ* P.JI - M.zl + M.zu

/-- `K = yᵀc − z_lᵀ(x − l) − z_uᵀ(u − x)`. An infinite side contributes no term. The differences are
signed: they are negative when `x` lies outside the box. -/
def base [Fintype ι] [Fintype κE] [Fintype κI] (P : Rows ι κE κI) (M : Mult ι κE κI) : ℝ :=
  M.yE ⬝ᵥ P.cE + M.yI ⬝ᵥ P.cI - ∑ j, (P.lo j).elim 0 (fun a => M.zl j * (P.x j - a))
    - ∑ j, (P.hi j).elim 0 (fun b => M.zu j * (b - P.x j))

/-- The certified lower bound `L = K − Σ_j D_j |r_j|` for the radii `D`. -/
def lower [Fintype ι] [Fintype κE] [Fintype κI] (P : Rows ι κE κI) (M : Mult ι κE κI)
    (D : ι → ℝ) : ℝ :=
  P.base M - ∑ j, D j * |P.resid M j|

/-- `G = (θ − L) / θ`. Meaningful only for `θ > 0` (in Lean `t / 0 = 0`). -/
noncomputable def ratio [Fintype ι] [Fintype κE] [Fintype κI] (P : Rows ι κE κI)
    (M : Mult ι κE κI) (D : ι → ℝ) : ℝ :=
  (P.theta - P.lower M D) / P.theta

/-- The rows multiplied by the factors `s`: values `s_i c_i`, Jacobian rows `s_i J_i`. The point
and the box do not change. -/
def scale (P : Rows ι κE κI) (sE : κE → ℝ) (sI : κI → ℝ) : Rows ι κE κI where
  cE i := sE i * P.cE i
  cI i := sI i * P.cI i
  JE := Matrix.of fun i j => sE i * P.JE i j
  JI := Matrix.of fun i j => sI i * P.JI i j
  x := P.x
  lo := P.lo
  hi := P.hi

end Rows

/-! ### The linearised violation -/

section Linear

variable [Fintype ι] [Fintype κE] [Fintype κI]

/-- **Core inequality, without a radius.** For every step `d` that stays in the box,
`viol (c + J d) ≥ K − Σ_j |r_j| |d_j|`. With `r = 0` the bound holds at every distance. -/
theorem linViol_ge_core {P : Rows ι κE κI} {M : Mult ι κE κI} (hM : M.Valid P) {d : ι → ℝ}
    (hd : P.InBox (P.x + d)) : P.base M - ∑ j, |P.resid M j| * |d j| ≤ P.linViol d := by
  -- The rows: weak duality of `Farkas.lean`, with the row violations as slacks.
  let Q : FSystem ι κE κI :=
    { AE := P.JE, bE := -P.cE, AI := P.JI, bI := -P.cI
      ρE := fun i => |(P.cE + P.JE *ᵥ d) i|, ρI := fun i => max ((P.cI + P.JI *ᵥ d) i) 0
      lo := P.lo, hi := P.hi }
  have hQ : Q.RowsOk d := by
    refine ⟨fun i => le_of_eq ?_, fun i => le_trans (le_of_eq ?_) (le_max_left _ _)⟩
    · simp only [Q, Pi.neg_apply, Pi.add_apply, sub_neg_eq_add, add_comm]
    · simp only [Q, Pi.neg_apply, Pi.add_apply, sub_neg_eq_add, add_comm]
  have hrow : (M.yE ᵥ* P.JE + M.yI ᵥ* P.JI) ⬝ᵥ d ≤ M.yE ⬝ᵥ (-P.cE) + M.yI ⬝ᵥ (-P.cI)
      + ∑ i, |M.yE i| * |(P.cE + P.JE *ᵥ d) i| + ∑ i, M.yI i * max ((P.cI + P.JI *ᵥ d) i) 0 :=
    w_dot_le_rhs Q M.yE M.yI hM.yI_nonneg d hQ
  have hE : ∑ i, |M.yE i| * |(P.cE + P.JE *ᵥ d) i| ≤ ∑ i, |(P.cE + P.JE *ᵥ d) i| :=
    Finset.sum_le_sum fun i _ => mul_le_of_le_one_left (abs_nonneg _) (hM.yE_abs i)
  have hI : ∑ i, M.yI i * max ((P.cI + P.JI *ᵥ d) i) 0 ≤ ∑ i, max ((P.cI + P.JI *ᵥ d) i) 0 :=
    Finset.sum_le_sum fun i _ => mul_le_of_le_one_left (le_max_right _ _) (hM.yI_le_one i)
  -- The columns.
  have hcol : -(∑ j, |P.resid M j| * |d j|) - ∑ j, (P.lo j).elim 0 (fun a => M.zl j * (P.x j - a))
      - ∑ j, (P.hi j).elim 0 (fun b => M.zu j * (b - P.x j))
      ≤ (M.yE ᵥ* P.JE + M.yI ᵥ* P.JI) ⬝ᵥ d := by
    simp only [dotProduct, ← Finset.sum_neg_distrib, ← Finset.sum_sub_distrib]
    refine Finset.sum_le_sum fun j _ => ?_
    have hr : (M.yE ᵥ* P.JE + M.yI ᵥ* P.JI) j * d j
        = P.resid M j * d j + M.zl j * d j - M.zu j * d j := by
      simp only [Rows.resid, Pi.add_apply, Pi.sub_apply]; ring
    have habs : -(|P.resid M j| * |d j|) ≤ P.resid M j * d j := by
      rw [← abs_mul]; exact neg_abs_le _
    have hl : -(P.lo j).elim 0 (fun a => M.zl j * (P.x j - a)) ≤ M.zl j * d j := by
      cases h : P.lo j with
      | none => simp [hM.zl_none j h]
      | some a =>
        have h1 : a ≤ P.x j + d j := (hd j).1 a h
        have h2 := mul_nonneg (hM.zl_nonneg j) (by linarith : 0 ≤ P.x j + d j - a)
        simp only [Option.elim_some]; linarith
    have hu : -(P.hi j).elim 0 (fun b => M.zu j * (b - P.x j)) ≤ -(M.zu j * d j) := by
      cases h : P.hi j with
      | none => simp [hM.zu_none j h]
      | some b =>
        have h1 : P.x j + d j ≤ b := (hd j).2 b h
        have h2 := mul_nonneg (hM.zu_nonneg j) (by linarith : 0 ≤ b - (P.x j + d j))
        simp only [Option.elim_some]; linarith
    rw [hr]; linarith
  simp only [dotProduct_neg] at hrow
  simp only [Rows.base, Rows.linViol, viol]
  linarith

/-- **The bound within the radii.** If also `|d_j| ≤ D_j` for every column, then
`viol (c + J d) ≥ L`. No sign of `D` is assumed. -/
theorem linViol_ge_lower {P : Rows ι κE κI} {M : Mult ι κE κI} (hM : M.Valid P) {D d : ι → ℝ}
    (hd : P.InBox (P.x + d)) (hD : ∀ j, |d j| ≤ D j) : P.lower M D ≤ P.linViol d := by
  refine le_trans ?_ (linViol_ge_core hM hd)
  refine sub_le_sub_left (Finset.sum_le_sum fun j _ => ?_) _
  rw [mul_comm]
  exact mul_le_mul_of_nonneg_right (hD j) (abs_nonneg _)

/-- **The test, without division.** If `θ − L ≤ ε θ`, then no admissible step brings the linearised
violation below `(1 − ε) θ`. This is the form to test in code; the theorem is about exact reals, so
a floating-point test must, for `ε ≤ 1`, bound `L` from below and `θ` from above, with the
operations of the test itself rounded to the safe side. -/
theorem linViol_ge_of_test {P : Rows ι κE κI} {M : Mult ι κE κI} (hM : M.Valid P) {D d : ι → ℝ}
    {ε : ℝ} (htest : P.theta - P.lower M D ≤ ε * P.theta) (hd : P.InBox (P.x + d))
    (hD : ∀ j, |d j| ≤ D j) : (1 - ε) * P.theta ≤ P.linViol d := by
  have h := linViol_ge_lower hM hd hD
  linarith

/-- **The ratio form.** For `θ > 0`: `viol (c + J d) ≥ (1 − G) θ`. -/
theorem linViol_ge_ratio {P : Rows ι κE κI} {M : Mult ι κE κI} (hM : M.Valid P) {D d : ι → ℝ}
    (hθ : 0 < P.theta) (hd : P.InBox (P.x + d)) (hD : ∀ j, |d j| ≤ D j) :
    (1 - P.ratio M D) * P.theta ≤ P.linViol d := by
  refine linViol_ge_of_test hM (le_of_eq ?_) hd hD
  rw [Rows.ratio, div_mul_cancel₀ _ hθ.ne']

omit [Fintype ι] in
/-- `θ ≥ 0`. -/
theorem Rows.theta_nonneg (P : Rows ι κE κI) : 0 ≤ P.theta :=
  add_nonneg (Finset.sum_nonneg fun _ _ => abs_nonneg _)
    (Finset.sum_nonneg fun _ _ => le_max_right _ _)

/-- The zero step leaves the violation unchanged. -/
theorem linViol_zero (P : Rows ι κE κI) : P.linViol 0 = P.theta := by
  simp [Rows.linViol, Rows.theta]

/-- **`G ≥ 0`** when `x` lies in the box and the radii are nonnegative. Outside the box `G` can be
negative. (`θ ≥ 0` always, so `θ > 0` is not assumed; for `θ = 0` Lean's `G` is `0`.) -/
theorem ratio_nonneg {P : Rows ι κE κI} {M : Mult ι κE κI} (hM : M.Valid P) {D : ι → ℝ}
    (hx : P.InBox P.x) (hD : ∀ j, 0 ≤ D j) : 0 ≤ P.ratio M D := by
  have h := linViol_ge_lower hM (d := 0) (by simpa using hx) (by simpa using hD)
  rw [linViol_zero] at h
  exact div_nonneg (by linarith) P.theta_nonneg

/-! ### Row scaling: from the scaled rows to the weighted violation -/

/-- The violation of the scaled values is the weighted violation of the values. -/
theorem viol_scale {sE : κE → ℝ} {sI : κI → ℝ} (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (tE : κE → ℝ) (tI : κI → ℝ) :
    viol (fun i => sE i * tE i) (fun i => sI i * tI i) = wviol sE sI tE tI := by
  simp only [viol, wviol]
  congr 1
  · exact Finset.sum_congr rfl fun i _ => by rw [abs_mul, abs_of_nonneg (hsE i)]
  · exact Finset.sum_congr rfl fun i _ => by rw [mul_max_of_nonneg _ _ (hsI i), mul_zero]

omit [Fintype ι] in
/-- `θ` of the scaled rows is the weighted violation of the unscaled values. -/
theorem theta_scale {sE : κE → ℝ} {sI : κI → ℝ} (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (P : Rows ι κE κI) : (P.scale sE sI).theta = wviol sE sI P.cE P.cI := by
  exact viol_scale hsE hsI P.cE P.cI

/-- The linearised violation of the scaled rows is the weighted linearised violation of the
unscaled rows. -/
theorem linViol_scale {sE : κE → ℝ} {sI : κI → ℝ} (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (P : Rows ι κE κI) (d : ι → ℝ) :
    (P.scale sE sI).linViol d = wviol sE sI (P.cE + P.JE *ᵥ d) (P.cI + P.JI *ᵥ d) := by
  rw [← viol_scale hsE hsI, Rows.linViol]
  congr 1 <;> funext i <;>
    simp [Rows.scale, mulVec, dotProduct, mul_add, Finset.mul_sum, mul_assoc]

/-- **Transfer, bound form.** Multipliers valid for the scaled rows bound the weighted linearised
violation of the unscaled rows. They do not bound the unweighted one (`unweighted_countermodel`). -/
theorem weighted_ge_lower {P : Rows ι κE κI} {M : Mult ι κE κI} {sE : κE → ℝ} {sI : κI → ℝ}
    (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i) (hM : M.Valid (P.scale sE sI)) {D d : ι → ℝ}
    (hd : P.InBox (P.x + d)) (hD : ∀ j, |d j| ≤ D j) :
    (P.scale sE sI).lower M D ≤ wviol sE sI (P.cE + P.JE *ᵥ d) (P.cI + P.JI *ᵥ d) := by
  rw [← linViol_scale hsE hsI]
  exact linViol_ge_lower hM hd hD

/-- **Transfer, test form.** The test on the scaled rows certifies the weighted violation. -/
theorem weighted_ge_of_test {P : Rows ι κE κI} {M : Mult ι κE κI} {sE : κE → ℝ} {sI : κI → ℝ}
    (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i) (hM : M.Valid (P.scale sE sI)) {D d : ι → ℝ}
    {ε : ℝ} (htest : (P.scale sE sI).theta - (P.scale sE sI).lower M D
      ≤ ε * (P.scale sE sI).theta) (hd : P.InBox (P.x + d)) (hD : ∀ j, |d j| ≤ D j) :
    (1 - ε) * wviol sE sI P.cE P.cI
      ≤ wviol sE sI (P.cE + P.JE *ᵥ d) (P.cI + P.JI *ᵥ d) := by
  rw [← linViol_scale hsE hsI, ← theta_scale hsE hsI]
  exact linViol_ge_of_test hM htest hd hD

/-- **Transfer, ratio form.** -/
theorem weighted_ge_ratio {P : Rows ι κE κI} {M : Mult ι κE κI} {sE : κE → ℝ} {sI : κI → ℝ}
    (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i) (hM : M.Valid (P.scale sE sI)) {D d : ι → ℝ}
    (hθ : 0 < wviol sE sI P.cE P.cI) (hd : P.InBox (P.x + d)) (hD : ∀ j, |d j| ≤ D j) :
    (1 - (P.scale sE sI).ratio M D) * wviol sE sI P.cE P.cI
      ≤ wviol sE sI (P.cE + P.JE *ᵥ d) (P.cI + P.JI *ᵥ d) := by
  rw [← theta_scale hsE hsI] at hθ ⊢
  rw [← linViol_scale hsE hsI]
  exact linViol_ge_ratio hM hθ hd hD

end Linear

/-! ### Affine equality rows and convex inequality rows -/

section Nonlinear

/-- The first-order relation at the point `y` that the nonlinear theorems use: the equality rows
equal their linearisation at `x`, and the inequality rows lie on or above theirs. -/
def FirstOrder [Fintype ι] (P : Rows ι κE κI) (gE : (ι → ℝ) → κE → ℝ) (gI : (ι → ℝ) → κI → ℝ)
    (y : ι → ℝ) : Prop :=
  (∀ i, gE y i = P.cE i + (P.JE *ᵥ (y - P.x)) i) ∧
    ∀ i, P.cI i + (P.JI *ᵥ (y - P.x)) i ≤ gI y i

/-- The rows `gE = 0`, `gI ≤ 0` at the point `y`. -/
def RowsHold (gE : (ι → ℝ) → κE → ℝ) (gI : (ι → ℝ) → κI → ℝ) (y : ι → ℝ) : Prop :=
  (∀ i, gE y i = 0) ∧ ∀ i, gI y i ≤ 0

/-- Equality rows affine on the whole space, and inequality rows convex on a set `S`, with `P` their
values and Jacobians at `x`. `S` need not contain the box: a conclusion about `y` needs only
`y ∈ S`. Where the equality rows are affine on `S` only, prove `FirstOrder` directly. -/
structure ConvexRows [Fintype ι] [Fintype κI] (P : Rows ι κE κI) (gE : (ι → ℝ) → κE → ℝ)
    (gI : (ι → ℝ) → κI → ℝ) (S : Set (ι → ℝ)) : Prop where
  affine : ∃ b : κE → ℝ, ∀ y, gE y = P.JE *ᵥ y - b
  valE : gE P.x = P.cE
  valI : gI P.x = P.cI
  convex : ∀ i, ConvexOn ℝ S fun y => gI y i
  jac : HasFDerivWithinAt gI (LinearMap.toContinuousLinearMap P.JI.mulVecLin) S P.x
  mem : P.x ∈ S

/-- **The tangent inequality.** A function that is convex on `S` and differentiable at `x` within
`S` lies above its linearisation at `x` on `S`. -/
theorem tangent_le_of_convexOn {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E] {S : Set E}
    {f : E → ℝ} {f' : E →L[ℝ] ℝ} {x y : E} (hf : ConvexOn ℝ S f)
    (hf' : HasFDerivWithinAt f f' S x) (hx : x ∈ S) (hy : y ∈ S) : f x + f' (y - x) ≤ f y := by
  rcases eq_or_ne x y with rfl | hne
  · simp
  let L : ℝ →ᵃ[ℝ] E := AffineMap.lineMap x y
  have hL0 : L 0 = x := AffineMap.lineMap_apply_zero x y
  have hL1 : L 1 = y := AffineMap.lineMap_apply_one x y
  have hφ : ConvexOn ℝ (L ⁻¹' S) (f ∘ L) := hf.comp_affineMap L
  have hLd : HasDerivWithinAt L (y - x) (L ⁻¹' S) 0 := AffineMap.hasDerivWithinAt_lineMap
  have hder : HasDerivWithinAt (f ∘ L) (f' (y - x)) (L ⁻¹' S) 0 :=
    HasFDerivWithinAt.comp_hasDerivWithinAt (t := S) 0 (by rwa [hL0]) hLd fun _ h => h
  have h := hφ.le_slope_of_hasDerivWithinAt (x := 0) (y := 1) (by simpa [hL0] using hx)
    (by simpa [hL1] using hy) one_pos hder
  simp only [slope_def_field, Function.comp_apply, hL0, hL1, sub_zero, div_one] at h
  linarith

/-- Convexity and differentiability give the first-order relation at every point of `S`. -/
theorem ConvexRows.firstOrder [Fintype ι] [Fintype κI] {P : Rows ι κE κI}
    {gE : (ι → ℝ) → κE → ℝ} {gI : (ι → ℝ) → κI → ℝ} {S : Set (ι → ℝ)}
    (h : ConvexRows P gE gI S) {y : ι → ℝ} (hy : y ∈ S) : FirstOrder P gE gI y := by
  obtain ⟨b, hb⟩ := h.affine
  refine ⟨fun i => ?_, fun i => ?_⟩
  · rw [← h.valE, hb y, hb P.x, mulVec_sub]
    simp only [Pi.sub_apply]; ring
  · have hi := tangent_le_of_convexOn (h.convex i) (hasFDerivWithinAt_pi'.1 h.jac i) h.mem hy
    rw [← h.valI]
    simpa using hi

variable [Fintype ι] [Fintype κE] [Fintype κI] {P : Rows ι κE κI} {M : Mult ι κE κI}
  {gE : (ι → ℝ) → κE → ℝ} {gI : (ι → ℝ) → κI → ℝ} {sE : κE → ℝ} {sI : κI → ℝ} {y : ι → ℝ}

omit [Fintype ι] [Fintype κE] [Fintype κI] in
/-- A point of the box is a step that stays in the box. -/
theorem inBox_step (hy : P.InBox y) : P.InBox (P.x + (y - P.x)) := by
  rwa [add_sub_cancel]

omit [Fintype ι] in
/-- The weighted violation vanishes where the rows hold. -/
theorem wviol_eq_zero (hy : RowsHold gE gI y) : wviol sE sI (gE y) (gI y) = 0 := by
  simp [wviol, hy.1, hy.2]

/-- Under the first-order relation the weighted nonlinear violation at `y` is at least the
linearised violation of the scaled rows for the step `y − x`. -/
theorem linViol_le_nonlinear (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hF : FirstOrder P gE gI y) :
    (P.scale sE sI).linViol (y - P.x) ≤ wviol sE sI (gE y) (gI y) := by
  rw [linViol_scale hsE hsI]
  refine add_le_add (le_of_eq ?_) (Finset.sum_le_sum fun i _ => ?_)
  · exact Finset.sum_congr rfl fun i _ => by rw [hF.1 i, Pi.add_apply]
  · exact mul_le_mul_of_nonneg_left (max_le_max_right 0 (hF.2 i)) (hsI i)

/-- **Nonlinear core inequality.** `linViol_ge_core` for the nonlinear weighted violation. -/
theorem nonlinear_ge_core (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) :
    (P.scale sE sI).base M - ∑ j, |(P.scale sE sI).resid M j| * |y j - P.x j|
      ≤ wviol sE sI (gE y) (gI y) := by
  have h := linViol_ge_core hM (d := y - P.x) (inBox_step hy)
  exact h.trans (linViol_le_nonlinear hsE hsI hF)

/-- **Nonlinear bound within the radii.** -/
theorem nonlinear_ge_lower (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) {D : ι → ℝ}
    (hD : ∀ j, |y j - P.x j| ≤ D j) :
    (P.scale sE sI).lower M D ≤ wviol sE sI (gE y) (gI y) := by
  have h := linViol_ge_lower hM (d := y - P.x) (inBox_step hy) hD
  exact h.trans (linViol_le_nonlinear hsE hsI hF)

/-- **Nonlinear test form.** -/
theorem nonlinear_ge_of_test (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) {D : ι → ℝ}
    (hD : ∀ j, |y j - P.x j| ≤ D j) {ε : ℝ}
    (htest : (P.scale sE sI).theta - (P.scale sE sI).lower M D ≤ ε * (P.scale sE sI).theta) :
    (1 - ε) * wviol sE sI P.cE P.cI ≤ wviol sE sI (gE y) (gI y) := by
  rw [← theta_scale hsE hsI]
  have h := linViol_ge_of_test hM htest (d := y - P.x) (inBox_step hy) hD
  exact h.trans (linViol_le_nonlinear hsE hsI hF)

/-- **Nonlinear ratio form.** -/
theorem nonlinear_ge_ratio (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) {D : ι → ℝ}
    (hD : ∀ j, |y j - P.x j| ≤ D j) (hθ : 0 < wviol sE sI P.cE P.cI) :
    (1 - (P.scale sE sI).ratio M D) * wviol sE sI P.cE P.cI ≤ wviol sE sI (gE y) (gI y) := by
  rw [← theta_scale hsE hsI] at hθ ⊢
  have h := linViol_ge_ratio hM hθ (d := y - P.x) (inBox_step hy) hD
  exact h.trans (linViol_le_nonlinear hsE hsI hF)

/-- **Beyond the radii.** If `x` lies in the box, then for `t ≥ 1` and `|y_j − x_j| ≤ t D_j` the
weighted nonlinear violation at `y` is at least `(1 − t G) θ`. -/
theorem nonlinear_ge_ratio_dilated (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hx : P.InBox P.x)
    (hy : P.InBox y) {D : ι → ℝ} {t : ℝ} (ht : 1 ≤ t) (hD : ∀ j, |y j - P.x j| ≤ t * D j)
    (hθ : 0 < wviol sE sI P.cE P.cI) :
    (1 - t * (P.scale sE sI).ratio M D) * wviol sE sI P.cE P.cI
      ≤ wviol sE sI (gE y) (gI y) := by
  have h1 := nonlinear_ge_lower hsE hsI hM hF hy hD
  have h0 := linViol_ge_core hM (d := 0) (by rw [add_zero]; exact hx)
  rw [linViol_zero] at h0
  rw [← theta_scale hsE hsI] at hθ ⊢
  set Q := P.scale sE sI
  have hG : Q.ratio M D * Q.theta = Q.theta - Q.lower M D := by
    rw [Rows.ratio, div_mul_cancel₀ _ hθ.ne']
  have hS : ∑ j, t * D j * |Q.resid M j| = t * ∑ j, D j * |Q.resid M j| := by
    rw [Finset.mul_sum]; exact Finset.sum_congr rfl fun j _ => mul_assoc _ _ _
  simp only [Rows.lower, hS] at h1 hG
  simp only [Pi.zero_apply, abs_zero, mul_zero, Finset.sum_const_zero, sub_zero] at h0
  have h2 := mul_nonneg (sub_nonneg.2 ht) (sub_nonneg.2 h0)
  calc (1 - t * Q.ratio M D) * Q.theta = Q.theta - t * (Q.ratio M D * Q.theta) := by ring
    _ ≤ Q.base M - t * ∑ j, D j * |Q.resid M j| := by rw [hG]; linarith
    _ ≤ _ := h1

/-- **No feasible point within the radii**: `θ > 0` and `G < 1`. -/
theorem not_feasible_within (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) {D : ι → ℝ}
    (hD : ∀ j, |y j - P.x j| ≤ D j) (hθ : 0 < wviol sE sI P.cE P.cI)
    (hG : (P.scale sE sI).ratio M D < 1) : ¬ RowsHold gE gI y := by
  intro hy0
  have h := nonlinear_ge_ratio hsE hsI hM hF hy hD hθ
  rw [wviol_eq_zero hy0] at h
  exact absurd h (not_le.2 (mul_pos (sub_pos.2 hG) hθ))

/-- **No feasible point at sup-norm distance below `D / G`**, for a scalar radius `D > 0` and `x` in
the box. The hypothesis is written `G ‖y − x‖ < D`, so that `G = 0` excludes every point of the
box. -/
theorem not_feasible_of_dist_lt (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hx : P.InBox P.x)
    (hy : P.InBox y) {D : ℝ} (hD : 0 < D) (hθ : 0 < wviol sE sI P.cE P.cI)
    (hG : (P.scale sE sI).ratio M (fun _ => D) < 1)
    (hdist : (P.scale sE sI).ratio M (fun _ => D) * ‖y - P.x‖ < D) : ¬ RowsHold gE gI y := by
  intro hy0
  have hxy : ∀ j, |y j - P.x j| ≤ ‖y - P.x‖ := fun j => norm_le_pi_norm (y - P.x) j
  have hle : ∀ j, |y j - P.x j| ≤ max 1 (‖y - P.x‖ / D) * D := fun j => by
    refine (hxy j).trans ?_
    calc ‖y - P.x‖ = ‖y - P.x‖ / D * D := (div_mul_cancel₀ _ hD.ne').symm
      _ ≤ _ := mul_le_mul_of_nonneg_right (le_max_right _ _) hD.le
  have h := nonlinear_ge_ratio_dilated hsE hsI hM hF hx hy (le_max_left _ _) hle hθ
  rw [wviol_eq_zero hy0] at h
  refine absurd h (not_le.2 (mul_pos (sub_pos.2 ?_) hθ))
  rcases max_cases 1 (‖y - P.x‖ / D) with ⟨h1, _⟩ | ⟨h1, _⟩ <;> rw [h1]
  · rwa [one_mul]
  · rwa [div_mul_eq_mul_div, div_lt_one hD, mul_comm]

/-- The same with the distance written as `D / G`. For `G = 0` Lean's `D / G` is `0` and the
statement is empty; use `not_feasible_of_dist_lt` there. -/
theorem not_feasible_of_dist_lt_div (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hx : P.InBox P.x)
    (hy : P.InBox y) {D : ℝ} (hD : 0 < D) (hθ : 0 < wviol sE sI P.cE P.cI)
    (hG : (P.scale sE sI).ratio M (fun _ => D) < 1)
    (hdist : ‖y - P.x‖ < D / (P.scale sE sI).ratio M (fun _ => D)) : ¬ RowsHold gE gI y := by
  refine not_feasible_of_dist_lt hsE hsI hM hF hx hy hD hθ hG ?_
  have hG0 : 0 ≤ (P.scale sE sI).ratio M (fun _ => D) := ratio_nonneg hM hx fun _ => hD.le
  rcases hG0.eq_or_lt with h0 | hpos
  · rwa [← h0, zero_mul]
  · rwa [mul_comm, ← lt_div_iff₀ hpos]

/-- **No feasible point in the box.** Every column has residual zero, or a radius that covers its
side interval; then `θ > 0` and `G < 1` exclude every `y` in the box. The two pure cases are `r = 0`
and radii that cover the box. `x` may lie outside the box. -/
theorem not_feasible_in_box (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i)
    (hM : M.Valid (P.scale sE sI)) (hF : FirstOrder P gE gI y) (hy : P.InBox y) {D : ι → ℝ}
    (hcover : ∀ j, (P.scale sE sI).resid M j = 0 ∨
      ∀ t, InLo (P.lo j) t → InHi (P.hi j) t → |t - P.x j| ≤ D j)
    (hθ : 0 < wviol sE sI P.cE P.cI) (hG : (P.scale sE sI).ratio M D < 1) :
    ¬ RowsHold gE gI y := by
  intro hy0
  have h := nonlinear_ge_core hsE hsI hM hF hy
  rw [wviol_eq_zero hy0] at h
  rw [← theta_scale hsE hsI] at hθ
  have hsum : ∑ j, |(P.scale sE sI).resid M j| * |y j - P.x j|
      ≤ ∑ j, D j * |(P.scale sE sI).resid M j| := by
    refine Finset.sum_le_sum fun j _ => ?_
    rcases hcover j with hr | hc
    · simp [hr]
    · rw [mul_comm]
      exact mul_le_mul_of_nonneg_right (hc _ (hy j).1 (hy j).2) (abs_nonneg _)
  rw [Rows.ratio, div_lt_one hθ, Rows.lower] at hG
  linarith

end Nonlinear

/-! ### The limit: `G = 0` at a maximum of the violation -/

/-- The row `1 − y²` of one variable, with no equality row. -/
def limitRow (y : Fin 1 → ℝ) (_ : Fin 1) : ℝ := 1 - y 0 ^ 2

/-- `limitRow` linearised at `0`, without bounds: value `1`, Jacobian `0`. -/
def limitRows : Rows (Fin 1) (Fin 0) (Fin 1) :=
  { cE := 0, cI := 1, JE := 0, JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- The multiplier `1` for `limitRows`. -/
def limitMult : Mult (Fin 1) (Fin 0) (Fin 1) := { yE := 0, yI := 1, zl := 0, zu := 0 }

/-- **The certificate is only first-order** (RULE-LEVEL: about the certificate, with no claim about
a run of the solver). It refutes "a certified point is a local minimiser of the violation" and "a
certified point has no feasible point within the radii" (take `D ≥ 1`). For the row `1 − y² ≤ 0` at
`0`: the data are the true value and Jacobian, the multipliers are valid, `θ = 1`, and `G = 0` for
every choice of radii; but every other point has a smaller violation, and `y = 1` satisfies the
row. -/
theorem first_order_limit :
    limitRow limitRows.x = limitRows.cI ∧
    HasFDerivAt limitRow (LinearMap.toContinuousLinearMap limitRows.JI.mulVecLin) limitRows.x ∧
    limitMult.Valid limitRows ∧ limitRows.theta = 1 ∧ (∀ D, limitRows.ratio limitMult D = 0) ∧
    (∀ y, y ≠ limitRows.x →
      viol (0 : Fin 0 → ℝ) (limitRow y) < viol (0 : Fin 0 → ℝ) (limitRow limitRows.x)) ∧
    limitRow 1 0 ≤ 0 := by
  refine ⟨?_, ?_, ?_, ?_, fun D => ?_, fun y hy => ?_, ?_⟩
  · funext i; simp [limitRow, limitRows]
  · rw [hasFDerivAt_pi']
    intro i
    have h := ((hasFDerivAt_apply (𝕜 := ℝ) (0 : Fin 1) (0 : Fin 1 → ℝ)).pow 2).const_sub 1
    refine h.congr_fderiv ?_
    ext v
    simp [limitRows]
  · constructor <;> simp [limitMult]
  · simp [Rows.theta, viol, limitRows]
  · simp [Rows.ratio, Rows.lower, Rows.base, Rows.resid, Rows.theta, viol, limitRows, limitMult]
  · have h0 : y 0 ≠ 0 := fun h => hy (by funext j; rw [Subsingleton.elim j 0]; exact h)
    have hpos : 0 < y 0 ^ 2 := by positivity
    simp only [viol, limitRow, limitRows, Finset.univ_eq_empty, Finset.sum_empty, zero_add,
      Finset.univ_unique, Finset.sum_singleton, Pi.zero_apply]
    rw [max_lt_iff]
    norm_num
    exact hpos
  · simp [limitRow]

/-- One free column and the equality rows `10⁻³ + d = 0`, `1 = 0`. -/
noncomputable def slopeRows : Rows (Fin 1) (Fin 2) (Fin 0) :=
  { cE := ![1 / 1000, 1], cI := 0, JE := !![1; 0], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- Multiplier `1` on the second row only. -/
def slopeMult : Mult (Fin 1) (Fin 2) (Fin 0) := { yE := ![0, 1], yI := 0, zl := 0, zu := 0 }

/-- **A small `G > 0` does not limit the slope** (RULE-LEVEL: about the certificate, with no claim
about a run of the solver). `G = 1/1001` for every choice of radii, but the linearised violation
falls with slope `−1` from `x`, along the step `−t` for `0 ≤ t ≤ 10⁻³`. -/
theorem small_ratio_slope :
    slopeMult.Valid slopeRows ∧ (∀ D, slopeRows.ratio slopeMult D = 1 / 1001) ∧
    ∀ t : ℝ, 0 ≤ t → t ≤ 1 / 1000 →
      slopeRows.linViol (fun _ => -t) = slopeRows.theta - t := by
  refine ⟨?_, fun D => ?_, fun t _ h1 => ?_⟩
  · constructor <;> intro j <;> fin_cases j <;> simp [slopeMult]
  · simp [Rows.ratio, Rows.lower, Rows.base, Rows.resid, Rows.theta, viol, slopeRows, slopeMult]
    norm_num
  · simp [Rows.linViol, Rows.theta, viol, slopeRows]
    rw [abs_of_nonneg (by linarith)]; norm_num; ring

/-! ### Countermodels: each excluded case makes the bound false

They are about the certificate and its hypotheses. None is a statement about shipped behaviour.
-/

/-- One column, one equality row and one inequality row, `c = (1, 1)`, `J = 0`, no bounds. -/
def orientRows : Rows (Fin 1) (Fin 1) (Fin 1) :=
  { cE := 1, cI := 1, JE := 0, JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- Row multipliers `1`, bound multipliers `0`. -/
def orientMult : Mult (Fin 1) (Fin 1) (Fin 1) := { yE := 1, yI := 1, zl := 0, zu := 0 }

/-- **Wrong orientation** (LOGICAL COUNTERMODEL: the engine holds its inequality rows as
`c_I ≤ 0`). If the inequality rows are read as `c_I ≥ 0`, with
violation `max(−c_I, 0)`, and the multipliers are kept in `[0, 1]`, the bound is false: `L = 2` for
all radii, but that violation is `1` for every step. -/
theorem orientation_countermodel :
    orientMult.Valid orientRows ∧ (∀ d, orientRows.InBox (orientRows.x + d)) ∧
    (∀ D, orientRows.lower orientMult D = 2) ∧
    ∀ d, viol (orientRows.cE + orientRows.JE *ᵥ d) (-(orientRows.cI + orientRows.JI *ᵥ d)) = 1 := by
  refine ⟨?_, fun d j => ⟨inLo_none _, inHi_none _⟩, fun D => ?_, fun d => ?_⟩
  · constructor <;> simp [orientMult]
  · simp [Rows.lower, Rows.base, Rows.resid, orientRows, orientMult]; norm_num
  · simp [viol, orientRows]

/-- One free column, one equality row `1 + d`. -/
def freeRows : Rows (Fin 1) (Fin 1) (Fin 0) :=
  { cE := 1, cI := 0, JE := 1, JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- Row multiplier `1`, and multiplier `1` on the infinite lower side. -/
def freeMult : Mult (Fin 1) (Fin 1) (Fin 0) := { yE := 1, yI := 0, zl := 1, zu := 0 }

/-- **A nonzero multiplier on an infinite side** (LOGICAL COUNTERMODEL: the engine keeps
bound multipliers for finite sides only). Every other requirement on
the multipliers holds and `r = 0`, so `L = 1` for all radii; but the step `−1` has linearised
violation `0`. -/
theorem infinite_side_countermodel :
    (∀ i, |freeMult.yE i| ≤ 1) ∧ (∀ i, 0 ≤ freeMult.yI i) ∧ (∀ i, freeMult.yI i ≤ 1) ∧
    (∀ j, 0 ≤ freeMult.zl j) ∧ (∀ j, 0 ≤ freeMult.zu j) ∧
    (∀ j, freeRows.hi j = none → freeMult.zu j = 0) ∧ freeRows.lo 0 = none ∧
    freeMult.zl 0 = 1 ∧ (∀ D, freeRows.lower freeMult D = 1) ∧
    freeRows.InBox (freeRows.x + -1) ∧ freeRows.linViol (-1) = 0 := by
  refine ⟨by simp [freeMult], by simp [freeMult], by simp [freeMult], by simp [freeMult],
    by simp [freeMult], by simp [freeMult], rfl, rfl, fun D => ?_,
    fun j => ⟨inLo_none _, inHi_none _⟩, ?_⟩
  · simp [Rows.lower, Rows.base, Rows.resid, freeRows, freeMult]
  · simp [Rows.linViol, viol, freeRows]

/-- One column, one inequality row with value `v` and Jacobian `0`, no bounds. -/
def slackRows (v : ℝ) : Rows (Fin 1) (Fin 0) (Fin 1) :=
  { cE := 0, cI := fun _ => v, JE := 0, JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- **The slack-completed value `g + s` in place of `g`** (RULE-LEVEL: about the certificate
formula fed with the wrong row value; the engine does store its inequality residual as `g + s`, so
the mistake is easy to make). For `g = −1` and
the slack `s = 2`, the bound computed from `g + s` is `1` for all radii, but the linearised
violation of the row `g ≤ 0` is `0` for every step. -/
theorem slack_countermodel :
    limitMult.Valid (slackRows (-1 + 2)) ∧
    (∀ D, (slackRows (-1 + 2)).lower limitMult D = 1) ∧
    (∀ d, (slackRows (-1)).InBox ((slackRows (-1)).x + d)) ∧
    ∀ d, (slackRows (-1)).linViol d = 0 := by
  refine ⟨?_, fun D => ?_, fun d j => ⟨inLo_none _, inHi_none _⟩, fun d => ?_⟩
  · constructor <;> simp [limitMult]
  · simp [Rows.lower, Rows.base, Rows.resid, slackRows, limitMult, dotProduct]; norm_num
  · simp [Rows.linViol, viol, slackRows]

/-- One free column and the equality rows `1000 (1 + d) = 0`, `100 d = 0`. -/
def weightRows : Rows (Fin 1) (Fin 2) (Fin 0) :=
  { cE := ![1000, 0], cI := 0, JE := !![1000; 100], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- Multipliers for `weightRows` with the row factors `(1/10, 1)`; the residual is `0`. -/
def weightMult : Mult (Fin 1) (Fin 2) (Fin 0) := { yE := ![1, -1], yI := 0, zl := 0, zu := 0 }

/-- **The violation of the unscaled rows is not certified** (RULE-LEVEL: about the certificate, with
no claim about a run of the solver). The row factors `(1/10, 1)` are those of the solver's
gradient-based scaling rule, `min(1, 100 / ‖row of J‖_∞)`, for these rows. `G = 0` for every choice
of radii, but the step `−1` takes the unweighted violation from `1000` to `100`. -/
theorem unweighted_countermodel :
    weightMult.Valid (weightRows.scale ![1 / 10, 1] 0) ∧
    (∀ D, (weightRows.scale ![1 / 10, 1] 0).ratio weightMult D = 0) ∧
    weightRows.theta = 1000 ∧ weightRows.linViol (fun _ => -1) = 100 := by
  refine ⟨?_, fun D => ?_, ?_, ?_⟩
  · constructor <;> intro j <;> fin_cases j <;> norm_num [weightMult]
  · have hr : (weightRows.scale ![1 / 10, 1] 0).resid weightMult = 0 := by
      funext j; fin_cases j
      simp [Rows.resid, weightRows, weightMult, Rows.scale, vecHead, vecTail]
      norm_num
    rw [Rows.ratio, Rows.lower, hr]
    simp [Rows.base, Rows.theta, viol, weightRows, weightMult, Rows.scale, dotProduct]
  · simp [Rows.theta, viol, weightRows]
  · simp [Rows.linViol, viol, weightRows]

/-! ### Instances -/

/-- Three columns, one equality row `1 + d₀` and one inequality row
`1 − d₀/2 + d₁/4 − d₂/4 ≤ 0`; `x = 0`, `d₀ ≥ −1/2`, `d₂ ≤ 1`, all other sides infinite. -/
noncomputable def exRows : Rows (Fin 3) (Fin 1) (Fin 1) where
  cE := ![1]
  cI := ![1]
  JE := !![1, 0, 0]
  JI := !![-1 / 2, 1 / 4, -1 / 4]
  x := 0
  lo := ![some (-1 / 2), none, none]
  hi := ![none, none, some 1]

/-- Multipliers for `exRows` with residual `r = (0, 1/4, 0)`. -/
noncomputable def exMult : Mult (Fin 3) (Fin 1) (Fin 1) where
  yE := ![1]
  yI := ![1]
  zl := ![1 / 2, 0, 0]
  zu := ![0, 0, 1 / 4]

/-- **The hypotheses are satisfiable with `θ > 0` and `0 < G < 1`**: both kinds of rows, both bound
multipliers and the residual are nonzero, the radii are `1`; `θ = 2`, `L = 5/4`, `G = 3/8`. Not
covered here, but in `outside_valid`: `x` outside the box, row multipliers strictly inside their
limits, and row factors other than `1`. -/
theorem example_valid :
    exMult.Valid exRows ∧ exRows.InBox exRows.x ∧ exRows.theta = 2 ∧
    exRows.lower exMult 1 = 5 / 4 ∧ exRows.ratio exMult 1 = 3 / 8 := by
  have hθ : exRows.theta = 2 := by simp [Rows.theta, viol, exRows]; norm_num
  have hL : exRows.lower exMult 1 = 5 / 4 := by
    simp [Rows.lower, Rows.base, Rows.resid, exRows, exMult, Fin.sum_univ_three]
    norm_num
  refine ⟨?_, ?_, hθ, hL, by rw [Rows.ratio, hθ, hL]; norm_num⟩
  · constructor <;> intro j <;> fin_cases j <;> simp [exRows, exMult]
  · intro j
    constructor <;> intro a ha <;> fin_cases j <;> simp [exRows] at ha ⊢ <;> linarith

/-- **The bound is attained** in the same instance: the step `(−1/2, −1, 1)` is admissible and its
linearised violation equals `L`. The constant cannot be improved. -/
theorem example_attained :
    exRows.InBox (exRows.x + ![-1 / 2, -1, 1]) ∧
    (∀ j, |(![-1 / 2, -1, 1] : Fin 3 → ℝ) j| ≤ (1 : Fin 3 → ℝ) j) ∧
    exRows.linViol ![-1 / 2, -1, 1] = exRows.lower exMult 1 := by
  refine ⟨?_, ?_, ?_⟩
  · intro j
    constructor <;> intro a ha <;> fin_cases j <;> simp [exRows] at ha ⊢ <;> linarith
  · intro j
    fin_cases j <;> norm_num [abs_le]
  · rw [example_valid.2.2.2.1]
    simp [Rows.linViol, viol, exRows]
    norm_num

/-- The convex row `y² + 1` of one variable. -/
def convexRow (y : Fin 1 → ℝ) (_ : Fin 1) : ℝ := y 0 ^ 2 + 1

/-- `convexRow` linearised at `1`, without bounds: value `2`, Jacobian `2`. -/
def convexRowsAtOne : Rows (Fin 1) (Fin 0) (Fin 1) :=
  { cE := 0, cI := 2, JE := 0, JI := !![2], x := 1, lo := fun _ => none, hi := fun _ => none }

/-- The convexity hypotheses hold for a function that is not affine. DEGENERATE as an instance: no
equality row and no bound; `outside_convexRows` has both. -/
theorem convexRow_convexRows :
    ConvexRows convexRowsAtOne (fun _ => 0) convexRow Set.univ := by
  refine ⟨⟨0, fun y => Subsingleton.elim _ _⟩, Subsingleton.elim _ _, ?_, fun i => ?_, ?_, trivial⟩
  · funext i; simp [convexRow, convexRowsAtOne]; norm_num
  · have h := (even_two.convexOn_pow (𝕜 := ℝ)).comp_linearMap
      (LinearMap.proj (R := ℝ) (φ := fun _ : Fin 1 => ℝ) 0)
    exact h.add_const 1
  · rw [hasFDerivWithinAt_pi']
    intro i
    have h := ((hasFDerivAt_apply (𝕜 := ℝ) (0 : Fin 1) (1 : Fin 1 → ℝ)).pow 2).add_const 1
    refine (h.congr_fderiv ?_).hasFDerivWithinAt
    ext v
    simp [convexRowsAtOne, Subsingleton.elim i 0, vecHead]

/-- **The nonlinear theorems apply to it**: with multiplier `1` and radius `1/4`, `θ = 2` and
`G = 1/4`, so `y² + 1 ≤ 0` has no solution at distance less than `D / G = 1` from `1`.
DEGENERATE as an instance: no equality row, no bound, and row factors `1`. -/
theorem convexRow_not_feasible {y : Fin 1 → ℝ} (hy : ‖y - 1‖ < 1) :
    ¬ RowsHold (fun _ => (0 : Fin 0 → ℝ)) convexRow y := by
  have hM : (Mult.mk (0 : Fin 0 → ℝ) (1 : Fin 1 → ℝ) (0 : Fin 1 → ℝ) 0).Valid
      (convexRowsAtOne.scale 1 1) := by constructor <;> simp
  have hG : (convexRowsAtOne.scale 1 1).ratio (Mult.mk 0 1 0 0) (fun _ => 1 / 4) = 1 / 4 := by
    simp [Rows.ratio, Rows.lower, Rows.base, Rows.resid, Rows.theta, viol, convexRowsAtOne,
      Rows.scale, dotProduct, vecMul]
  refine not_feasible_of_dist_lt (sE := 1) (sI := 1) (D := 1 / 4) (by simp) (by simp) hM
    (convexRow_convexRows.firstOrder (Set.mem_univ y)) (fun j => ⟨inLo_none _, inHi_none _⟩)
    (fun j => ⟨inLo_none _, inHi_none _⟩) (by norm_num) ?_ (by rw [hG]; norm_num) ?_
  · simp [wviol, convexRowsAtOne]
  · rw [hG]
    have : ‖y - convexRowsAtOne.x‖ < 1 := hy
    linarith

/-- The affine row `y − 1/2` of one variable. -/
noncomputable def affineRow (y : Fin 1 → ℝ) (_ : Fin 1) : ℝ := y 0 - 1 / 2

/-- `affineRow` and `convexRow` linearised at `x = 1`, with the bound `y ≥ 5/4`, which `x` violates:
values `1/2` and `2`, Jacobians `1` and `2`. -/
noncomputable def outsideRows : Rows (Fin 1) (Fin 1) (Fin 1) :=
  { cE := fun _ => 1 / 2, cI := fun _ => 2, JE := !![1], JI := !![2], x := 1
    lo := fun _ => some (5 / 4), hi := fun _ => none }

/-- Multipliers for `outsideRows` with the row factors `2` and `1/2`. -/
noncomputable def outsideMult : Mult (Fin 1) (Fin 1) (Fin 1) :=
  { yE := fun _ => 1 / 4, yI := fun _ => 1 / 2, zl := fun _ => 3 / 4, zu := 0 }

/-- The convexity hypotheses hold with both kinds of rows. -/
theorem outside_convexRows : ConvexRows outsideRows affineRow convexRow Set.univ where
  affine := ⟨fun _ => 1 / 2, fun y => by
    funext i; simp [affineRow, outsideRows, Subsingleton.elim i 0, dotProduct]⟩
  valE := by funext i; simp [affineRow, outsideRows]; norm_num
  valI := by funext i; simp [convexRow, outsideRows]; norm_num
  convex := convexRow_convexRows.convex
  jac := convexRow_convexRows.jac
  mem := trivial

/-- **An instance with `x` outside the box**, row multipliers strictly inside their limits, row
factors `2` and `1/2`, and a nonzero residual: `θ = 2`, `r = 1/4`, and `G = 19/32` for the radius
`1/2`. The instance is about the hypotheses of the theorems, which allow every nonnegative factor;
the solver only scales rows down, so it does not produce the factor `2`. Not covered: a nonzero
`z_u` (see `example_valid`). -/
theorem outside_valid :
    outsideMult.Valid (outsideRows.scale (fun _ => 2) fun _ => 1 / 2) ∧
    ¬ outsideRows.InBox outsideRows.x ∧
    (outsideRows.scale (fun _ => 2) fun _ => 1 / 2).theta = 2 ∧
    (outsideRows.scale (fun _ => 2) fun _ => 1 / 2).resid outsideMult = (fun _ => 1 / 4) ∧
    (outsideRows.scale (fun _ => 2) fun _ => 1 / 2).ratio outsideMult (fun _ => 1 / 2)
      = 19 / 32 := by
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · constructor <;> intro j <;> simp [outsideMult, outsideRows, Rows.scale] <;> norm_num [abs_le]
  · intro h; have := (h 0).1 (5 / 4) rfl; norm_num [outsideRows] at this
  · norm_num [Rows.theta, viol, outsideRows, Rows.scale]
  · funext j; fin_cases j
    norm_num [Rows.resid, outsideRows, outsideMult, Rows.scale, vecMul, dotProduct]
  · norm_num [Rows.ratio, Rows.lower, Rows.base, Rows.resid, Rows.theta, viol, outsideRows,
      outsideMult, Rows.scale, vecMul, dotProduct, abs_of_pos]

/-- **`not_feasible_within` applies to it**: the rows `y − 1/2 = 0`, `y² + 1 ≤ 0` have no solution
with `5/4 ≤ y ≤ 3/2`, the part of the box within the radius `1/2` of `x = 1`. The conclusion alone
is trivial, because `y² + 1 ≤ 0` has no solution anywhere; the theorem shows that the hypotheses of
`not_feasible_within` can be met together. -/
theorem outside_not_feasible {y : Fin 1 → ℝ} (h1 : 5 / 4 ≤ y 0) (h2 : y 0 ≤ 3 / 2) :
    ¬ RowsHold affineRow convexRow y := by
  refine not_feasible_within (P := outsideRows) (sE := fun _ => 2) (sI := fun _ => 1 / 2)
    (D := fun _ => 1 / 2) (by norm_num) (by norm_num) outside_valid.1
    (outside_convexRows.firstOrder (Set.mem_univ y)) ?_ ?_ ?_
    (by rw [outside_valid.2.2.2.2]; norm_num)
  · intro j; fin_cases j
    exact ⟨fun a ha => by cases ha; simpa using h1, inHi_none _⟩
  · intro j; fin_cases j; simp only [outsideRows, Pi.one_apply]; rw [abs_le]
    constructor <;> simp <;> linarith
  · norm_num [wviol, outsideRows]

end QpKernelProofs.RestoCertificate
