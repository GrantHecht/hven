import Mathlib

/-!
# Inertia-free descent for the IPM step: the curvature test, read hven's way

**(b) of `notes/ipm-v021-statements.md`. Status: PROVED; REVIEWED 2026-12-16** (lead review @
`eaedfd930`, signed off subject to riders 1–4; none of the riders touches this module). Reviewed
means the statements and prose are faithful as scoped, nothing more. Kind (B):
statements about a rule (a curvature test on the computed step) and pure linear algebra. Nothing
here is a claim about v0.2.1 code: the guard is not in this tree, and no v0.2.1 line is cited.

Source: **CZ16** = Chiang & Zavala 2016 (preprint), cited by section and equation number only
(§2 (3a), (4); §4.1 (28)-(32)). The lead's resolution of the six source checks (ruling of
2026-12-16) is recorded in the statements note; in short:
1. `σ = +1`: the Lagrangian is `φ_μ + λᵀc`, the stationarity row is CZ16 (3a), and the step
   solves CZ16 (4), `[W Jᵀ; J 0][d; λ⁺] = −[g; c]`.
2. `λ⁺` is the FULL multiplier from (4), unscaled: here `λ⁺ = lam + dlam`.
3. `W = H + Σ`, and CZ16 §4.1 applies the test to the regularized `W(δ)`; here `H` is ONE matrix
   standing for `W + Σ + δ_w I`.
4. CZ16 has NO `−δ_c` block and (28) reads `c_k`. hven's reading on `J d` is hven's DOCUMENTED
   DEPARTURE, forced by `δ_c` (`inertiaFree_descent_Jd`, `deltaC_test_admits_ascent`).
5. `dᵀd` is Euclidean over the full primal, which in hven's terms is `(x, s)`.
6. CZ16's conclusion (32) is on the barrier slope `gᵀd`; `inertiaFree_descent_cz32` and
   `inertiaFree_descent_Jd_cz32` are that form.

hven's convention at `ef0cc6796` (the anchors are in the statements note): the solve gives
`K·DXSL = −RHS`, the RHS primal block is `∇φ_μ + Jᵀλ` in `(x, s)`, the slack column coefficient
is `+1`, and the `(2,2)` block is `0` or `−δ_c I` once engaged.

**Nothing below needs symmetry, definiteness or inertia of `H`.** Every theorem is a statement
about vectors satisfying the stated equations. Rule 7 (tolerance gaps): every quantity is an
exact real; the shipped solve satisfies its equations only up to the solve residual, which is
what `e₁`, `e₂` carry where they appear; where they do not appear the solve is assumed EXACT.
Rule 8 (same quantity): the test must read the raw solve output, the assembled `H`, and the
same constraint block the solve used, with `d` over `(x, s)`; the `θ` of the (32)-style
corollaries is `‖c‖₁` (`l1`), the measure the shipped line search reads
(`src/ipm/ipm_solver_globalization.cpp:1036` @ ef0cc6796), and the multiplier bound `Λ` is on
the Hölder-dual norm, Mathlib's sup norm `‖·‖` on `Fin m → ℝ`.

Not covered (unexercised regimes): the bound-multiplier condensation and the nested l1
restoration's condensed rows; SOC directions; far-slack rows (assembled diagonal not `λ/s`);
how often the test passes; any inertia statement; floating point beyond `e₁`, `e₂`.
-/

namespace GlobalizationProofs

namespace IpmInertiaFree

open Matrix

variable {n m : ℕ}

/-- The scalar core of every bound below: if `gd = −a + t` and the test
`κ·dd ≤ a + max(−t, 0)` holds, then `gd ≤ −κ·dd + max(t, 0)`. Pure arithmetic. -/
theorem inertiaFree_scalar {a gd t κ dd : ℝ} (hgd : gd = -a + t)
    (htest : κ * dd ≤ a + max (-t) 0) : gd ≤ -κ * dd + max t 0 := by
  rcases le_total t 0 with h | h
  · rw [max_eq_left (neg_nonneg.mpr h)] at htest; rw [max_eq_right h]; linarith
  · rw [max_eq_right (neg_nonpos.mpr h)] at htest; rw [max_eq_left h]; linarith

/-- `(Jᵀ v)ᵀ d = vᵀ (J d)`. -/
theorem transpose_mulVec_dot (J : Matrix (Fin m) (Fin n) ℝ) (v : Fin m → ℝ) (d : Fin n → ℝ) :
    (Jᵀ *ᵥ v) ⬝ᵥ d = v ⬝ᵥ (J *ᵥ d) := by
  rw [Matrix.mulVec_transpose, ← Matrix.dotProduct_mulVec]

/-- **The slope identity.** For the stationarity row `H d + σJᵀΔλ = −(g + σJᵀλ) + e₁` and the
feasibility row `J d − σδ_c Δλ = −c + e₂` (with `σ² = 1`):
`gᵀd = −dᵀHd + σ(λ⁺)ᵀc − δ_c(λ⁺)ᵀΔλ + e₁ᵀd − σ(λ⁺)ᵀe₂`, `λ⁺ = λ + Δλ`. With `σ = 1`,
`δ_c = 0` and `e₁ = e₂ = 0` this is the first line of CZ16 (32). Pure linear algebra; `H` is any
square matrix. -/
theorem slope_identity (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d e₁ : Fin n → ℝ) (c lam dlam e₂ : Fin m → ℝ) {σ δc : ℝ} (hσ : σ * σ = 1)
    (hstat : H *ᵥ d + σ • (Jᵀ *ᵥ dlam) = -(g + σ • (Jᵀ *ᵥ lam)) + e₁)
    (hfeas : J *ᵥ d - (σ * δc) • dlam = -c + e₂) :
    g ⬝ᵥ d = -(d ⬝ᵥ (H *ᵥ d)) + σ * ((lam + dlam) ⬝ᵥ c) - δc * ((lam + dlam) ⬝ᵥ dlam)
      + e₁ ⬝ᵥ d - σ * ((lam + dlam) ⬝ᵥ e₂) := by
  have h1 := congrArg (fun v => v ⬝ᵥ d) hstat
  simp only [add_dotProduct, smul_dotProduct, neg_dotProduct, transpose_mulVec_dot,
    smul_eq_mul] at h1
  have hJd : J *ᵥ d = -c + e₂ + (σ * δc) • dlam := by rw [← hfeas]; abel
  rw [hJd] at h1
  simp only [dotProduct_add, dotProduct_neg, dotProduct_smul, smul_eq_mul] at h1
  rw [dotProduct_comm (H *ᵥ d) d] at h1
  simp only [add_dotProduct]
  linear_combination h1 + (-(δc * (lam ⬝ᵥ dlam + dlam ⬝ᵥ dlam))) * hσ

/-- **Inertia-free descent, CZ16's system** (`σ = +1`, no `δ_c` block, exact solve). If the
step solves CZ16 (4) and passes the CZ16 (28) test
`κ·dᵀd ≤ dᵀHd + max(−(λ⁺)ᵀc, 0)`, then `gᵀd ≤ −κ·dᵀd + max((λ⁺)ᵀc, 0)`. Exact solve assumed
(rule 7): `inertiaFree_bound_general` carries the residuals. -/
theorem inertiaFree_descent (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d : Fin n → ℝ) (c lam dlam : Fin m → ℝ) {κ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = -c)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max ((lam + dlam) ⬝ᵥ c) 0 := by
  have hid := slope_identity H J g d 0 c lam dlam 0 (σ := 1) (δc := 0) (by norm_num)
    (by simpa using hstat) (by simpa using hfeas)
  simp only [one_mul, zero_mul, sub_zero, zero_dotProduct, dotProduct_zero, add_zero,
    mul_zero] at hid
  exact inertiaFree_scalar (by rw [hid]) htest

/-- The feasible case (`J d = 0`, i.e. `c = 0`): the test `κ·dᵀd ≤ dᵀHd` gives
`gᵀd ≤ −κ·dᵀd`. Exact solve assumed (rule 7). -/
theorem inertiaFree_descent_feasible (H : Matrix (Fin n) (Fin n) ℝ)
    (J : Matrix (Fin m) (Fin n) ℝ) (g d : Fin n → ℝ) (lam dlam : Fin m → ℝ) {κ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = 0)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d)) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) := by
  have h := inertiaFree_descent H J g d 0 lam dlam hstat (by rw [hfeas, neg_zero])
    (by simpa using htest)
  simpa using h

/-- Strict descent in the feasible case: `κ > 0` and `d ≠ 0` give `gᵀd < 0`. Exact solve
assumed (rule 7). -/
theorem inertiaFree_strict (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d : Fin n → ℝ) (lam dlam : Fin m → ℝ) {κ : ℝ} (hκ : 0 < κ) (hd : d ≠ 0)
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = 0)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d)) : g ⬝ᵥ d < 0 := by
  have h := inertiaFree_descent_feasible H J g d lam dlam hstat hfeas htest
  have hpos : 0 < d ⬝ᵥ d := by
    rcases (Finset.sum_nonneg (fun i (_ : i ∈ Finset.univ) => mul_self_nonneg (d i))).lt_or_eq
      with hlt | heq
    · exact hlt
    · exfalso; apply hd
      exact dotProduct_self_eq_zero.mp heq.symm
  nlinarith

/-- Descent whenever `(λ⁺)ᵀc ≤ 0`: the `max` term vanishes and `gᵀd ≤ −κ·dᵀd`. Exact solve
assumed (rule 7). -/
theorem inertiaFree_descent_of_nonpos (H : Matrix (Fin n) (Fin n) ℝ)
    (J : Matrix (Fin m) (Fin n) ℝ) (g d : Fin n → ℝ) (c lam dlam : Fin m → ℝ) {κ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = -c)
    (hsign : (lam + dlam) ⬝ᵥ c ≤ 0)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) := by
  have h := inertiaFree_descent H J g d c lam dlam hstat hfeas htest
  rwa [max_eq_right hsign, add_zero] at h

/-- The sign variant: with the stationarity row written for `σ ∈ {+1, −1}` and the test as
CZ16 (28) prints it, `gᵀd ≤ −κ·dᵀd + max(−t, 0) + σt` with `t = (λ⁺)ᵀc`. For `σ = +1` this is
`inertiaFree_descent`; for `σ = −1` the `max` term no longer compensates. CZ16 (3a) fixes
`σ = +1` (lead's resolution 1), which is hven's convention. Exact solve assumed (rule 7). -/
theorem inertiaFree_bound_sigma (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d : Fin n → ℝ) (c lam dlam : Fin m → ℝ) {σ κ : ℝ} (hσ : σ = 1 ∨ σ = -1)
    (hstat : H *ᵥ d + σ • (Jᵀ *ᵥ dlam) = -(g + σ • (Jᵀ *ᵥ lam))) (hfeas : J *ᵥ d = -c)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0 + σ * ((lam + dlam) ⬝ᵥ c) := by
  have hσσ : σ * σ = 1 := by rcases hσ with rfl | rfl <;> norm_num
  have hid := slope_identity H J g d 0 c lam dlam 0 (σ := σ) (δc := 0) hσσ
    (by simpa using hstat) (by simpa using hfeas)
  simp only [mul_zero, zero_mul, sub_zero, zero_dotProduct, dotProduct_zero, add_zero] at hid
  rw [hid]; linarith

/-- **The general bound, test read on `c`** (`σ = +1`, `δ_c ≥ 0`, residuals `e₁`, `e₂`). With
the feasibility row `J d − δ_c Δλ = −c + e₂` and the test of CZ16 (28) read on `c`:
`gᵀd ≤ −κ·dᵀd + max((λ⁺)ᵀc, 0) + (δ_c/4)‖λ‖₂² + e₁ᵀd − (λ⁺)ᵀe₂`. The `δ_c` term comes from
`−δ_c(λ⁺)ᵀΔλ ≤ (δ_c/4)λᵀλ` and does NOT vanish at `c = 0` (`deltaC_test_admits_ascent`). This is
the honest form under Pardiso's pivot perturbation: `e₁`, `e₂` are the solve residuals, which are
measurable (rule 7). -/
theorem inertiaFree_bound_general (H : Matrix (Fin n) (Fin n) ℝ)
    (J : Matrix (Fin m) (Fin n) ℝ) (g d e₁ : Fin n → ℝ) (c lam dlam e₂ : Fin m → ℝ)
    {δc κ : ℝ} (hδc : 0 ≤ δc)
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (hfeas : J *ᵥ d - δc • dlam = -c + e₂)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max ((lam + dlam) ⬝ᵥ c) 0 + δc / 4 * (lam ⬝ᵥ lam)
      + e₁ ⬝ᵥ d - (lam + dlam) ⬝ᵥ e₂ := by
  have hid := slope_identity H J g d e₁ c lam dlam e₂ (σ := 1) (δc := δc) (by norm_num)
    (by simpa using hstat) (by simpa using hfeas)
  have hsq : 0 ≤ (dlam + (1/2 : ℝ) • lam) ⬝ᵥ (dlam + (1/2 : ℝ) • lam) :=
    Finset.sum_nonneg (fun i _ => mul_self_nonneg _)
  simp only [add_dotProduct, dotProduct_add, smul_dotProduct, dotProduct_smul, smul_eq_mul]
    at hsq hid ⊢
  rw [dotProduct_comm dlam lam] at hsq
  have ht := inertiaFree_scalar (a := d ⬝ᵥ (H *ᵥ d)) (t := lam ⬝ᵥ c + dlam ⬝ᵥ c)
    (gd := -(d ⬝ᵥ (H *ᵥ d)) + (lam ⬝ᵥ c + dlam ⬝ᵥ c)) rfl
    (by simpa [add_dotProduct] using htest)
  have hp : 0 ≤ δc * (dlam ⬝ᵥ dlam + lam ⬝ᵥ dlam + 1/4 * (lam ⬝ᵥ lam)) :=
    mul_nonneg hδc (by nlinarith [hsq])
  nlinarith [hp, ht]

/-- **The test read on `J d`: hven's DOCUMENTED DEPARTURE from CZ16, forced by `δ_c`.** CZ16 (4)
has NO `−δ_c` block and CZ16 (28) reads `c_k`. hven's KKT matrix carries `−δ_c I` in its
`(2,2)` block once engaged, so `J d = −c` fails and the test read on `c` loses descent
(`deltaC_test_admits_ascent`). Reading the test on `c̃ := −J d` instead, only the stationarity
row is used: `δ_c` and the feasibility residual drop out, and
`gᵀd ≤ −κ·dᵀd + max(−(λ⁺)ᵀ(J d), 0) + e₁ᵀd`. When `δ_c = 0` and the solve is exact, `c̃ = c` and
this is `inertiaFree_descent`. `e₁` is the stationarity-row solve residual (rule 7). -/
theorem inertiaFree_descent_Jd (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d e₁ : Fin n → ℝ) (lam dlam : Fin m → ℝ) {κ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max ((lam + dlam) ⬝ᵥ (J *ᵥ d)) 0) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + max (-((lam + dlam) ⬝ᵥ (J *ᵥ d))) 0 + e₁ ⬝ᵥ d := by
  have hid := slope_identity H J g d e₁ (-(J *ᵥ d)) lam dlam 0 (σ := 1) (δc := 0)
    (by norm_num) (by simpa using hstat) (by simp)
  simp only [one_mul, zero_mul, sub_zero, dotProduct_zero, mul_zero, dotProduct_neg] at hid
  have ht := inertiaFree_scalar (a := d ⬝ᵥ (H *ᵥ d)) (t := -((lam + dlam) ⬝ᵥ (J *ᵥ d)))
    (gd := g ⬝ᵥ d - e₁ ⬝ᵥ d) (by rw [hid]; ring) (by rwa [neg_neg])
  linarith

/-- **RULE-LEVEL countermodel: with `δ_c > 0` the test read on `c` admits ascent, even at
`c = 0`.** This is why hven's reading of the test on `J d` (`inertiaFree_descent_Jd`) is hven's
DOCUMENTED DEPARTURE from CZ16, forced by `δ_c`: CZ16 (4) has no `−δ_c` block and CZ16 (28) reads
`c_k`, which is sound there and unsound once `−δ_c I` is engaged. Witness (`n = m = 1`):
`H = J = δ_c = κ = 1`, `λ = 10`, `g = −1`, `c = 0`; the system gives `d = Δλ = −9/2`, the test
holds (`81/4 ≤ 81/4`), and `gᵀd = 9/2 > 0`. Class: RULE-LEVEL (about the test and the system
only; no shipped code path, no shipped constants). Per the lead's ruling (2026-12-16) it found
a real defect in the PLANNED guard, whose plan was repaired to read `J d`; no v0.2.1 code is
cited or claimed here. -/
theorem deltaC_test_admits_ascent :
    ∃ (H J : Matrix (Fin 1) (Fin 1) ℝ) (g d : Fin 1 → ℝ) (lam dlam : Fin 1 → ℝ) (δc κ : ℝ),
      0 < δc ∧ 0 < κ ∧
      H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) ∧
      J *ᵥ d - δc • dlam = -(0 : Fin 1 → ℝ) ∧
      κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ (0 : Fin 1 → ℝ))) 0 ∧
      0 < g ⬝ᵥ d := by
  refine ⟨!![1], !![1], ![-1], ![-9/2], ![10], ![-9/2], 1, 1, by norm_num, by norm_num,
    ?_, ?_, ?_, ?_⟩
  · ext i; fin_cases i; simp [Matrix.vecHead, Function.swap]; norm_num
  · ext i; fin_cases i; simp
  · simp [Matrix.mulVec, dotProduct]
  · simp [dotProduct]; norm_num

/-- The shipped `dirderiv` reads `(∇φ_μ + Jᵀλ)ᵀd`; it equals `∇φ_μᵀd + λᵀ(J d)`. So it equals
the barrier slope exactly when `λᵀ(J d) = 0` (e.g. `c = 0`, `δ_c = 0`, exact solve); otherwise it
differs by `λᵀJd` (IC-2's misfit). Pure linear algebra. -/
theorem shipped_slope_identity (J : Matrix (Fin m) (Fin n) ℝ) (g d : Fin n → ℝ)
    (lam : Fin m → ℝ) : (g + Jᵀ *ᵥ lam) ⬝ᵥ d = g ⬝ᵥ d + lam ⬝ᵥ (J *ᵥ d) := by
  rw [add_dotProduct, transpose_mulVec_dot]

/-! ## The CZ16 (32) form: a bounded multiplier turns the `max` term into `Λ·θ` -/

/-- The constraint violation `θ = ‖c‖₁ = Σᵢ |cᵢ|`: the measure the shipped line search reads
(`current.infeasibility = v_rhs.all_cons().lpNorm<1>()`,
`src/ipm/ipm_solver_globalization.cpp:1036` @ ef0cc6796), on the same constraint block the solve
uses. Its Hölder dual is the sup norm, Mathlib's default `‖·‖` on `Fin m → ℝ` (rule 8: one norm
pair throughout). Exact reals (rule 7). -/
def l1 (c : Fin m → ℝ) : ℝ := ∑ i, |c i|

theorem l1_nonneg (c : Fin m → ℝ) : 0 ≤ l1 c := Finset.sum_nonneg (fun i _ => abs_nonneg (c i))

theorem l1_neg (c : Fin m → ℝ) : l1 (-c) = l1 c := by simp [l1]

theorem l1_add_le (c r : Fin m → ℝ) : l1 (c + r) ≤ l1 c + l1 r := by
  unfold l1; rw [← Finset.sum_add_distrib]
  exact Finset.sum_le_sum (fun i _ => abs_add_le (c i) (r i))

/-- Hölder, `ℓ∞`/`ℓ1`: `vᵀc ≤ ‖v‖∞·‖c‖₁`, with `‖·‖` Mathlib's sup norm on `Fin m → ℝ`. -/
theorem dot_le_norm_mul_l1 (v c : Fin m → ℝ) : v ⬝ᵥ c ≤ ‖v‖ * l1 c := by
  unfold l1 dotProduct
  rw [Finset.mul_sum]
  refine Finset.sum_le_sum (fun i _ => ?_)
  calc v i * c i ≤ |v i * c i| := le_abs_self _
    _ = |v i| * |c i| := abs_mul _ _
    _ ≤ ‖v‖ * |c i| := by
      apply mul_le_mul_of_nonneg_right _ (abs_nonneg _)
      have := norm_le_pi_norm v i
      rwa [Real.norm_eq_abs] at this

/-- `max(t, 0) ≤ Λ·θ` from `t ≤ ‖v‖·θ`, `‖v‖ ≤ Λ`, `θ ≥ 0`. -/
theorem max_le_bound {t θ Λ : ℝ} (v : Fin m → ℝ) (ht : t ≤ ‖v‖ * θ) (hθ : 0 ≤ θ)
    (hΛ : ‖v‖ ≤ Λ) : max t 0 ≤ Λ * θ := by
  have h1 : ‖v‖ * θ ≤ Λ * θ := mul_le_mul_of_nonneg_right hΛ hθ
  have h2 : 0 ≤ Λ * θ := mul_nonneg ((norm_nonneg v).trans hΛ) hθ
  exact max_le (ht.trans h1) h2

/-- **The CZ16 (32) form on CZ16's system.** With the multiplier bounded in the sup norm,
`‖λ⁺‖∞ ≤ Λ`, the `max` term of `inertiaFree_descent` is at most `Λ·‖c‖₁` (Hölder), so
`∇φ_μᵀd ≤ −κ·dᵀd + Λ·θ` with `θ = ‖c‖₁` (`l1`, the shipped line search's θ) and `dᵀd` Euclidean
over `(x, s)`. `κ` is the test constant of CZ16 (28); `Λ` plays the role of the constant CZ16
(32) obtains from bounded `λ⁺`, which is a HYPOTHESIS here (`hΛ`), not derived. Exact solve
and exact reals assumed (rule 7). -/
theorem inertiaFree_descent_cz32 (H : Matrix (Fin n) (Fin n) ℝ) (J : Matrix (Fin m) (Fin n) ℝ)
    (g d : Fin n → ℝ) (c lam dlam : Fin m → ℝ) {κ Λ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) (hfeas : J *ᵥ d = -c)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0)
    (hΛ : ‖lam + dlam‖ ≤ Λ) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * l1 c := by
  have h := inertiaFree_descent H J g d c lam dlam hstat hfeas htest
  have hm := max_le_bound (lam + dlam) (dot_le_norm_mul_l1 (lam + dlam) c) (l1_nonneg c) hΛ
  linarith

/-- **The CZ16 (32) form for hven's reading on `J d`** (the documented departure, forced by
`δ_c`). With `‖λ⁺‖∞ ≤ Λ`: `∇φ_μᵀd ≤ −κ·dᵀd + Λ·‖J d‖₁ + e₁ᵀd`. `e₁` is the stationarity-row
solve residual (rule 7). The violation here is the LINEARIZED one, `‖J d‖₁`;
`inertiaFree_descent_Jd_cz32_feas` relates it to `θ = ‖c‖₁`. -/
theorem inertiaFree_descent_Jd_cz32 (H : Matrix (Fin n) (Fin n) ℝ)
    (J : Matrix (Fin m) (Fin n) ℝ) (g d e₁ : Fin n → ℝ) (lam dlam : Fin m → ℝ) {κ Λ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max ((lam + dlam) ⬝ᵥ (J *ᵥ d)) 0)
    (hΛ : ‖lam + dlam‖ ≤ Λ) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * l1 (J *ᵥ d) + e₁ ⬝ᵥ d := by
  have h := inertiaFree_descent_Jd H J g d e₁ lam dlam hstat htest
  have hdot : -((lam + dlam) ⬝ᵥ (J *ᵥ d)) ≤ ‖lam + dlam‖ * l1 (J *ᵥ d) := by
    have := dot_le_norm_mul_l1 (lam + dlam) (-(J *ᵥ d))
    rwa [dotProduct_neg, l1_neg] at this
  have hm := max_le_bound (lam + dlam) hdot (l1_nonneg _) hΛ
  linarith

/-- The `J d` form against `θ = ‖c‖₁`: if the feasibility row reads `J d = −c + r` — `r`
collecting `δ_c Δλ` and the feasibility-row solve residual `e₂`, so `r = e₂ + δ_c Δλ` for hven's
system — then `∇φ_μᵀd ≤ −κ·dᵀd + Λ·(‖c‖₁ + ‖r‖₁) + e₁ᵀd`. With `δ_c = 0` and an exact solve,
`r = 0` and the bound is `inertiaFree_descent_cz32`'s plus `e₁ᵀd`. Exact reals (rule 7). -/
theorem inertiaFree_descent_Jd_cz32_feas (H : Matrix (Fin n) (Fin n) ℝ)
    (J : Matrix (Fin m) (Fin n) ℝ) (g d e₁ : Fin n → ℝ) (c r lam dlam : Fin m → ℝ) {κ Λ : ℝ}
    (hstat : H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam) + e₁)
    (hfeas : J *ᵥ d = -c + r)
    (htest : κ * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max ((lam + dlam) ⬝ᵥ (J *ᵥ d)) 0)
    (hΛ : ‖lam + dlam‖ ≤ Λ) :
    g ⬝ᵥ d ≤ -κ * (d ⬝ᵥ d) + Λ * (l1 c + l1 r) + e₁ ⬝ᵥ d := by
  have h := inertiaFree_descent_Jd_cz32 H J g d e₁ lam dlam hstat htest hΛ
  have hl : l1 (J *ᵥ d) ≤ l1 c + l1 r := by
    rw [hfeas]; have := l1_add_le (-c) r; rwa [l1_neg] at this
  have hΛ0 : 0 ≤ Λ := (norm_nonneg _).trans hΛ
  nlinarith [mul_le_mul_of_nonneg_left hl hΛ0]

/-! ## Consistency witnesses (rule 5) -/

/-- **Consistency witness for `inertiaFree_descent` / `inertiaFree_descent_cz32`** (`n = m = 1`):
`H = 2`, `J = 1`, `λ = 0`, `g = −1`, `c = −1`, `d = 1`, `Δλ = −1`, `κ = 1`, `Λ = 1`. Every
hypothesis holds; the conclusion reads `−1 ≤ 0` (`max` form) and `−1 ≤ 0` (`Λ·θ` form, `θ = 1`).
Not degenerate in the test (the `max` term is active: `−(λ⁺)ᵀc = −1 < 0`), but it does NOT
exercise: `δ_c > 0`, residuals, `n, m > 1`, an indefinite `H`. -/
theorem inertiaFree_consistent :
    let H : Matrix (Fin 1) (Fin 1) ℝ := !![2]
    let J : Matrix (Fin 1) (Fin 1) ℝ := !![1]
    let g : Fin 1 → ℝ := ![-1]
    let d : Fin 1 → ℝ := ![1]
    let c : Fin 1 → ℝ := ![-1]
    let lam : Fin 1 → ℝ := ![0]
    let dlam : Fin 1 → ℝ := ![-1]
    (H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) ∧ (J *ᵥ d = -c) ∧
      ((1 : ℝ) * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d) + max (-((lam + dlam) ⬝ᵥ c)) 0) ∧
      ‖lam + dlam‖ ≤ 1 ∧ g ⬝ᵥ d = -1 ∧ (-(1 : ℝ)) * (d ⬝ᵥ d) + 1 * l1 c = 0 := by
  intro H J g d c lam dlam
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_⟩
  · ext i; fin_cases i; simp [H, J, g, d, lam, dlam]; norm_num
  · ext i; fin_cases i; simp [J, d, c, Matrix.mulVec, dotProduct]
  · simp [H, d, c, lam, dlam, Matrix.mulVec, dotProduct]
  · simp [lam, dlam, pi_norm_le_iff_of_nonneg]
  · simp [g, d, dotProduct]
  · simp [d, c, l1, dotProduct]

/-- **Consistency witness, the feasible case** (`n = 2`, `m = 1`):
`J = [1 0]`, `H = I`, `d = (0, 1)`, `Δλ = 0`, `λ = 0`, `g = (0, −1)`, `κ = 1`. `J d = 0`, the
test holds with equality, and `gᵀd = −1 < 0` (`inertiaFree_strict` fires). Does not exercise
`c ≠ 0`, `δ_c`, residuals or an indefinite `H`. -/
theorem inertiaFree_feasible_consistent :
    let H : Matrix (Fin 2) (Fin 2) ℝ := 1
    let J : Matrix (Fin 1) (Fin 2) ℝ := !![1, 0]
    let g : Fin 2 → ℝ := ![0, -1]
    let d : Fin 2 → ℝ := ![0, 1]
    let lam : Fin 1 → ℝ := ![0]
    let dlam : Fin 1 → ℝ := ![0]
    (H *ᵥ d + Jᵀ *ᵥ dlam = -(g + Jᵀ *ᵥ lam)) ∧ (J *ᵥ d = 0) ∧
      ((1 : ℝ) * (d ⬝ᵥ d) ≤ d ⬝ᵥ (H *ᵥ d)) ∧ d ≠ 0 ∧ g ⬝ᵥ d < 0 := by
  intro H J g d lam dlam
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · ext i; fin_cases i <;> simp [H, J, g, d, lam, dlam]
  · ext i; fin_cases i; simp [J, d, Matrix.mulVec, dotProduct]
  · simp [H, d, dotProduct]
  · intro h; have := congrFun h 1; simp [d] at this
  · simp [g, d, dotProduct]

end IpmInertiaFree

end GlobalizationProofs
