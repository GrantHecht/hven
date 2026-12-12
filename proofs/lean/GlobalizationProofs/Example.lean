import GlobalizationProofs.Core

/-!
# A concrete one-dimensional problem for the counterexamples T2 and F2

The problem: find `x ∈ ℝ` with `c(x) = 0`, where `c(x) = 1 − x + (3/8)x² + (1/8)x³`, with a zero
objective (so the merit objective is `φ ≡ 0`, and the model slope `g(x)ᵀd(x)` is `0`).
* It is feasible: `c` has a root in `[−5, −3]` (`c_has_root`).
* The search direction is the Newton step for the constraint, `d(x) = −c(x)/c'(x)`. With one
  variable and one equality constraint, the constraint row of the KKT system W&B05 (3),
  `c'(x) d = −c(x)`, determines `d` whatever the Hessian block (`newton_row`), so `d` is exactly
  the direction W&B05 (3) produces.
* Infeasibility is `θ(x) = |c(x)|` (the ℓ1 norm hven uses in one dimension).

Simplified: the problem has no inequality constraints and no barrier term; it is a legitimate
instance of W&B05's equality-constrained setting (section 1, problem (1)).
-/

namespace GlobalizationProofs.Example

noncomputable section

/-- The constraint function `c(x) = 1 − x + (3/8)x² + (1/8)x³`. -/
def c (x : ℝ) : ℝ := 1 - x + 3 / 8 * x ^ 2 + 1 / 8 * x ^ 3

/-- Its derivative `c'(x) = −1 + (3/4)x + (3/8)x²`. -/
def c' (x : ℝ) : ℝ := -1 + 3 / 4 * x + 3 / 8 * x ^ 2

theorem c_hasDerivAt (x : ℝ) : HasDerivAt c (c' x) x := by
  have h := ((((hasDerivAt_const x (1 : ℝ)).sub (hasDerivAt_id x)).add
    ((hasDerivAt_pow 2 x).const_mul (3 / 8 : ℝ))).add ((hasDerivAt_pow 3 x).const_mul (1 / 8 : ℝ)))
  convert h using 1
  · funext y; simp [c]
  · simp [c']; ring

/-- The problem is feasible: `c` has a root in `[−5, −3]` (intermediate value theorem). -/
theorem c_has_root : ∃ z ∈ Set.Icc (-5 : ℝ) (-3), c z = 0 := by
  have hcont : ContinuousOn c (Set.Icc (-5) (-3)) := by
    unfold c; fun_prop
  have h := intermediate_value_Icc (by norm_num : (-5 : ℝ) ≤ -3) hcont
  exact h ⟨by norm_num [c], by norm_num [c]⟩

/-- The Newton direction for the constraint. -/
def dir (x : ℝ) : ℝ := -c x / c' x

/-- `d` satisfies the constraint row of W&B05 (3): `c'(x) d(x) = −c(x)` where `c'(x) ≠ 0`. -/
theorem newton_row (x : ℝ) (h : c' x ≠ 0) : c' x * dir x = -c x := by
  unfold dir; field_simp

/-- Measures of a point: `θ = |c(x)|`, `φ = 0`. -/
def meas (x : ℝ) : Meas := ⟨|c x|, 0, abs_nonneg _⟩

/-- The line-search data: trial point `x + α d(x)`, linear model with slope `g(x)ᵀd(x) = 0`
(so the model value is `m(α) = 0`). -/
def D : LSData ℝ := ⟨meas, fun x α => x + α * dir x, fun _ α => α * 0⟩

theorem D_trial (x α : ℝ) : D.trial x α = x + α * dir x := rfl
theorem D_meas (x : ℝ) : D.meas x = meas x := rfl
theorem D_model (x α : ℝ) : D.model x α = 0 := mul_zero α
theorem D_linear : D.Linear (fun _ => 0) := fun _ _ => rfl

theorem dir_zero : dir 0 = 1 := by norm_num [dir, c, c']
theorem dir_one : dir 1 = -4 := by norm_num [dir, c, c']

theorem meas_θ (x : ℝ) : (meas x).θ = |c x| := rfl
theorem meas_φ (x : ℝ) : (meas x).φ = 0 := rfl

theorem c_zero : c 0 = 1 := by norm_num [c]
theorem c_one : c 1 = 1 / 2 := by norm_num [c]
theorem c_m1 : c (-1) = 9 / 4 := by norm_num [c]
theorem c_m3 : c (-3) = 4 := by norm_num [c]

end

end GlobalizationProofs.Example
