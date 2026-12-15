import Mathlib

/-!
# T2 (exact part): Lemma D and the phase-2 step rule (design rev8 §5.5; §11 item T2)

Exact (real-arithmetic) model of rev8 §5.5's certified-descent lemma and of "the one step rule"
that every phase-2 step uses.

* `q x = ½ xᵀHx + gᵀx`, `H` symmetric, no definiteness assumed (rev8 §5.5, "Model").
* Lemma D: the line identity `q(x+αd) − q(x) = αγ + ½α²κ`, the upper model
  `Δ_hi(α) = αγ_hi + ½α²κ_hi` from upper bounds `γ ≤ γ_hi`, `κ ≤ κ_hi`, and its four cases.
* The step rule, with the floating-point quantities it reads (`α_D = (−2γ_hi) /↓ κ_hi`,
  `α_s = (−γ_hi) /↓ κ_hi`, `α_c = fl(−γ̂/κ̂)`, the branch-(c) threshold `(2γ_hi) /↑ (−κ_hi)`) taken as
  ARBITRARY REALS constrained only by the one-sided inequalities their rounding direction gives
  (`StepInputs.Admissible`). No floating-point arithmetic is modelled; the statements say exactly
  which rounding-direction facts the rule's properties rest on.

Not modelled here: `CERT`, AXPY, Claim AX and Theorem D-FP (the floating-point layer of T2).
-/

namespace QpKernelProofs

open Matrix

/-! ### The model and the line identity -/

variable {ι : Type*} [Fintype ι]

/-- The QP model `q(x) = ½ xᵀHx + gᵀx` (rev8 §5.5). -/
noncomputable def qModel (H : Matrix ι ι ℝ) (g x : ι → ℝ) : ℝ := (1 / 2) * (x ⬝ᵥ (H *ᵥ x)) + g ⬝ᵥ x

/-- `∇q(x) = Hx + g` (for symmetric `H`). -/
def qGrad (H : Matrix ι ι ℝ) (g x : ι → ℝ) : ι → ℝ := H *ᵥ x + g

/-- **Lemma D, identity** (rev8 §5.5): for symmetric `H` (no definiteness),
`q(x+αd) − q(x) = αγ + ½α²κ` with `γ = ∇q(x)ᵀd`, `κ = dᵀHd`. Proved (statement under review). -/
theorem lemmaD_identity (H : Matrix ι ι ℝ) (hH : H.IsSymm) (g x d : ι → ℝ) (α : ℝ) :
    qModel H g (x + α • d) - qModel H g x =
      α * (qGrad H g x ⬝ᵥ d) + 1 / 2 * α ^ 2 * (d ⬝ᵥ (H *ᵥ d)) := by
  have hsym : x ⬝ᵥ (H *ᵥ d) = (H *ᵥ x) ⬝ᵥ d := by
    rw [dotProduct_mulVec, ← mulVec_transpose, hH.eq]
  simp only [qModel, qGrad, mulVec_add, mulVec_smul, dotProduct_add, add_dotProduct,
    dotProduct_smul, smul_dotProduct, smul_eq_mul, hsym]
  rw [dotProduct_comm d (H *ᵥ x)]
  ring

/-- The upper line model `Δ_hi(α) = αγ_hi + ½α²κ_hi` (rev8 §5.5, Lemma D). -/
noncomputable def deltaHi (γhi κhi α : ℝ) : ℝ := α * γhi + 1 / 2 * α ^ 2 * κhi

/-- **Lemma D, bound** (rev8 §5.5): with `γ ≤ γ_hi`, `κ ≤ κ_hi` and `α ≥ 0`,
`q(x+αd) − q(x) ≤ Δ_hi(α)`. Proved (statement under review). -/
theorem lemmaD_bound (H : Matrix ι ι ℝ) (hH : H.IsSymm) (g x d : ι → ℝ) {α γhi κhi : ℝ}
    (hα : 0 ≤ α) (hγ : qGrad H g x ⬝ᵥ d ≤ γhi) (hκ : d ⬝ᵥ (H *ᵥ d) ≤ κhi) :
    qModel H g (x + α • d) - qModel H g x ≤ deltaHi γhi κhi α := by
  rw [lemmaD_identity H hH, deltaHi]
  have h1 : α * (qGrad H g x ⬝ᵥ d) ≤ α * γhi := mul_le_mul_of_nonneg_left hγ hα
  have h2 : 1 / 2 * α ^ 2 * (d ⬝ᵥ (H *ᵥ d)) ≤ 1 / 2 * α ^ 2 * κhi :=
    mul_le_mul_of_nonneg_left hκ (by positivity)
  linarith

/-! ### Lemma D, the four cases (rev8 §5.5 (a)-(d)) -/

/-- **Lemma D(a)**: `γ_hi < 0`, `κ_hi ≤ 0` ⇒ `Δ_hi(α) < 0` for all `α > 0`. -/
theorem lemmaD_a_neg {γhi κhi : ℝ} (hγ : γhi < 0) (hκ : κhi ≤ 0) {α : ℝ} (hα : 0 < α) :
    deltaHi γhi κhi α < 0 := by
  unfold deltaHi
  have h1 : α * γhi < 0 := mul_neg_of_pos_of_neg hα hγ
  have h2 : 1 / 2 * α ^ 2 * κhi ≤ 0 := mul_nonpos_of_nonneg_of_nonpos (by positivity) hκ
  linarith

/-- **Lemma D(a)**, "decreasing in `α`" (on `α ≥ 0`). -/
theorem lemmaD_a_strictAnti {γhi κhi : ℝ} (hγ : γhi < 0) (hκ : κhi ≤ 0) :
    StrictAntiOn (deltaHi γhi κhi) (Set.Ici 0) := by
  intro a ha b hb hab
  simp only [Set.mem_Ici] at ha hb
  unfold deltaHi
  have hba : 0 < b - a := sub_pos.mpr hab
  have hs : 0 ≤ a + b := by linarith
  -- Δ(b) − Δ(a) = (b − a)(γ + ½(a+b)κ) < 0
  have hk : (a + b) * κhi ≤ 0 := mul_nonpos_of_nonneg_of_nonpos hs hκ
  have : (b - a) * (γhi + 1 / 2 * ((a + b) * κhi)) < 0 :=
    mul_neg_of_pos_of_neg hba (by linarith)
  nlinarith

/-- **Lemma D(b)**: `γ_hi < 0`, `κ_hi > 0` ⇒ (`Δ_hi(α) < 0` ⇔ `0 < α < −2γ_hi/κ_hi`), for every real
`α`. -/
theorem lemmaD_b_iff {γhi κhi : ℝ} (hγ : γhi < 0) (hκ : 0 < κhi) (α : ℝ) :
    deltaHi γhi κhi α < 0 ↔ 0 < α ∧ α < -2 * γhi / κhi := by
  have hfac : deltaHi γhi κhi α = α * (γhi + 1 / 2 * α * κhi) := by unfold deltaHi; ring
  rw [hfac, lt_div_iff₀ hκ]
  constructor
  · intro h
    rcases mul_neg_iff.mp h with ⟨hα, hq⟩ | ⟨hα, hq⟩
    · exact ⟨hα, by linarith⟩
    · exfalso
      have : α * κhi < 0 := mul_neg_of_neg_of_pos hα hκ
      linarith
  · rintro ⟨hα, hlt⟩
    exact mul_neg_of_pos_of_neg hα (by linarith)

/-- **Lemma D(b)**, second clause: for `0 ≤ α ≤ −γ_hi/κ_hi`, `Δ_hi(α) ≤ ½αγ_hi`. The `α ≥ 0` is the
lemma's standing domain ("for `α ≥ 0`"); without it the clause is false
(`lemmaD_b_tail_needs_nonneg`). -/
theorem lemmaD_b_tail {γhi κhi : ℝ} (hκ : 0 < κhi) {α : ℝ} (hα0 : 0 ≤ α)
    (hα : α ≤ -γhi / κhi) : deltaHi γhi κhi α ≤ 1 / 2 * α * γhi := by
  rw [le_div_iff₀ hκ] at hα
  unfold deltaHi
  have : α * (α * κhi) ≤ α * (-γhi) := mul_le_mul_of_nonneg_left hα hα0
  nlinarith

/-- Scoping note for Lemma D(b)'s second clause: read over ALL real `α ≤ −γ_hi/κ_hi` it fails
(`γ_hi = −1`, `κ_hi = 1`, `α = −1 ≤ 1 = −γ_hi/κ_hi`: `Δ_hi(−1) = 3/2 > 1/2 = ½αγ_hi`). -/
theorem lemmaD_b_tail_needs_nonneg :
    (-1 : ℝ) ≤ -(-1) / 1 ∧ ¬ deltaHi (-1) 1 (-1) ≤ 1 / 2 * (-1) * (-1) := by
  unfold deltaHi; norm_num

/-- **Lemma D(c)**: `γ_hi ≥ 0`, `κ_hi < 0` ⇒ for `α ≥ 0`, (`Δ_hi(α) < 0` ⇔ `α > 2γ_hi/|κ_hi|`). -/
theorem lemmaD_c_iff {γhi κhi : ℝ} (hγ : 0 ≤ γhi) (hκ : κhi < 0) {α : ℝ} (hα : 0 ≤ α) :
    deltaHi γhi κhi α < 0 ↔ 2 * γhi / |κhi| < α := by
  have habs : |κhi| = -κhi := abs_of_neg hκ
  have hpos : 0 < -κhi := neg_pos.mpr hκ
  have hfac : deltaHi γhi κhi α = α * (γhi + 1 / 2 * α * κhi) := by unfold deltaHi; ring
  rw [hfac, habs, div_lt_iff₀ hpos]
  constructor
  · intro h
    rcases mul_neg_iff.mp h with ⟨_, hq⟩ | ⟨hα', _⟩
    · linarith
    · linarith
  · intro h
    have hαpos : 0 < α := by
      by_contra hn
      have : α = 0 := le_antisymm (not_lt.mp hn) hα
      subst this; linarith
    exact mul_neg_of_pos_of_neg hαpos (by linarith)

/-- Scoping note for Lemma D(c): read over ALL real `α` the equivalence fails (`γ_hi = 0`,
`κ_hi = −1`, `α = −1`: `Δ_hi = −1/2 < 0` but `α > 0` is false). Lemma D's domain is `α ≥ 0`. -/
theorem lemmaD_c_needs_nonneg : deltaHi 0 (-1) (-1) < 0 ∧ ¬ (2 * 0 / |(-1 : ℝ)| < -1) := by
  unfold deltaHi; norm_num

/-- **Lemma D(d)**: `γ_hi ≥ 0`, `κ_hi ≥ 0` ⇒ no `α > 0` is certified (`Δ_hi(α) ≥ 0`). -/
theorem lemmaD_d {γhi κhi : ℝ} (hγ : 0 ≤ γhi) (hκ : 0 ≤ κhi) {α : ℝ} (hα : 0 < α) :
    ¬ deltaHi γhi κhi α < 0 := by
  unfold deltaHi
  have h1 : 0 ≤ α * γhi := mul_nonneg hα.le hγ
  have h2 : 0 ≤ 1 / 2 * α ^ 2 * κhi := by positivity
  linarith

/-- **Lemma D(d), sharpness**: in case (d) the bounds alone cannot certify descent for ANY `α > 0`,
because they allow a model with `γ = γ_hi`, `κ = κ_hi` (one variable, `H = κ_hi`, `g = γ_hi`,
`x = 0`, `d = 1`) along which `q` does not decrease. -/
theorem lemmaD_d_sharp {γhi κhi : ℝ} (hγ : 0 ≤ γhi) (hκ : 0 ≤ κhi) :
    let H : Matrix (Fin 1) (Fin 1) ℝ := !![κhi]
    let g : Fin 1 → ℝ := ![γhi]
    H.IsSymm ∧ qGrad H g 0 ⬝ᵥ ![1] = γhi ∧ ![1] ⬝ᵥ (H *ᵥ ![1]) = κhi ∧
      ∀ α : ℝ, 0 < α → qModel H g 0 ≤ qModel H g (0 + α • ![1]) := by
  intro H g
  refine ⟨?_, ?_, ?_, fun α hα => ?_⟩
  · ext i j; fin_cases i; fin_cases j; rfl
  · simp [qGrad, H, g]
  · simp [H, vecHead]
  · simp only [qModel, H, g]
    simp [vecHead]
    have h1 : (0 : ℝ) ≤ α * γhi := mul_nonneg hα.le hγ
    have h2 : (0 : ℝ) ≤ α * α * κhi := mul_nonneg (mul_nonneg hα.le hα.le) hκ
    nlinarith

/-- Why rev7's branch-(d) fallback was wrong (rev8 §5.5 table, (d)): with `γ_hi ≥ 0`, `κ_hi > 0`,
`α_N = −γ_hi/κ_hi ≤ 0`. -/
theorem rev7_fallback_nonpos {γhi κhi : ℝ} (hγ : 0 ≤ γhi) (hκ : 0 < κhi) :
    -γhi / κhi ≤ 0 :=
  div_nonpos_of_nonpos_of_nonneg (neg_nonpos.mpr hγ) hκ.le

/-! ### The step rule (rev8 §5.5, "The one step rule") -/

/-- The kind of a moving step. -/
inductive MoveKind
  | toBlocker
  | lineMinimizer
  | safeUndecided
  deriving DecidableEq

/-- The rule's result. -/
inductive StepResult
  | unbounded
  | noCertifiedStep
  | step (k : MoveKind) (α : ℝ)

/-- The quantities the rule reads. `αmax = none` is `α_max = +∞`. The four "rounded" fields are
arbitrary reals; `Admissible` states what their rounding direction guarantees. -/
structure StepInputs where
  γhi : ℝ
  κhi : ℝ
  κlo : ℝ
  /-- `α_D = (−2γ_hi) /↓ κ_hi` (branch (b)). -/
  αD : ℝ
  /-- `α_s = (−γ_hi) /↓ κ_hi` (branch (b)). -/
  αs : ℝ
  /-- `α_c = fl(−γ̂/κ̂)` (branch (b)). -/
  αc : ℝ
  /-- `(2γ_hi) /↑ (−κ_hi)` (branch (c)). -/
  τc : ℝ
  αmax : Option ℝ

/-- What directed rounding (and the orientation `γ̂ ≤ 0`) guarantee about the rule's inputs:
* `α_D` rounded down: `α_D ≤ −2γ_hi/κ_hi` (in branch (b));
* `α_s` rounded down from a non-negative quotient: `0 ≤ α_s ≤ −γ_hi/κ_hi` (in branch (b));
* `α_c = fl(−γ̂/κ̂)` with `γ̂ ≤ 0` (orientation) and `κ̂ ≥ κ_lo > 0`, rounding being sign-preserving:
  `α_c ≥ 0` whenever `κ_lo > 0`;
* the branch-(c) threshold rounded up: `≥ 2γ_hi/(−κ_hi)`;
* the ratio test returns `α_max ∈ [0, +∞]`. -/
structure StepInputs.Admissible (r : StepInputs) : Prop where
  hαD : r.γhi < 0 → 0 < r.κhi → r.αD ≤ -2 * r.γhi / r.κhi
  hαs : r.γhi < 0 → 0 < r.κhi → 0 ≤ r.αs ∧ r.αs ≤ -r.γhi / r.κhi
  hαc : 0 < r.κlo → 0 ≤ r.αc
  hτc : 0 ≤ r.γhi → r.κhi < 0 → 2 * r.γhi / (-r.κhi) ≤ r.τc
  hαmax : ∀ a, r.αmax = some a → 0 ≤ a

open Classical in
/-- Branch (b)'s candidate `(α_N, kind)` (rev8 §5.5 table, row (b)). -/
noncomputable def StepInputs.newton (r : StepInputs) : ℝ × MoveKind :=
  if 0 < r.κlo ∧ r.αc < r.αD then (r.αc, .lineMinimizer)
  else if 0 < r.κlo then (r.αs, .lineMinimizer)
  else (r.αs, .safeUndecided)

open Classical in
/-- **The one step rule** (rev8 §5.5 table, branches (a)-(d), verbatim conditions):
* (a) `γ_hi < 0`, `κ_hi ≤ 0`: `α_max = +∞` → Unbounded; else ToBlocker `α_max`.
* (b) `γ_hi < 0`, `κ_hi > 0`: `α_N` from `newton`; if `α_max ≤ α_N` ToBlocker `α_max`; else the
  kind of `newton` with `α_N`, except NoCertifiedStep when that `α` is `0` (not ToBlocker).
* (c) `γ_hi ≥ 0`, `κ_hi < 0`: `α_max = +∞` → Unbounded; else ToBlocker `α_max` if
  `α_max > (2γ_hi) /↑ (−κ_hi)`, else NoCertifiedStep.
* (d) `γ_hi ≥ 0`, `κ_hi ≥ 0`: NoCertifiedStep. -/
noncomputable def stepRule (r : StepInputs) : StepResult :=
  if r.γhi < 0 then
    if r.κhi ≤ 0 then
      match r.αmax with
      | none => .unbounded
      | some a => .step .toBlocker a
    else
      let αN := r.newton.1
      let k := r.newton.2
      let moving : StepResult := if αN = 0 then .noCertifiedStep else .step k αN
      match r.αmax with
      | some a => if a ≤ αN then .step .toBlocker a else moving
      | none => moving
  else
    if r.κhi < 0 then
      match r.αmax with
      | none => .unbounded
      | some a => if r.τc < a then .step .toBlocker a else .noCertifiedStep
    else .noCertifiedStep

/-- In branch (b), `α_N` lies in `[0, −2γ_hi/κ_hi)`. -/
theorem newton_bounds {r : StepInputs} (hr : r.Admissible) (hγ : r.γhi < 0) (hκ : 0 < r.κhi) :
    0 ≤ r.newton.1 ∧ r.newton.1 < -2 * r.γhi / r.κhi := by
  have hs := hr.hαs hγ hκ
  have hD := hr.hαD hγ hκ
  have hlt : -r.γhi / r.κhi < -2 * r.γhi / r.κhi :=
    div_lt_div_of_pos_right (by linarith) hκ
  unfold StepInputs.newton
  split_ifs with h1 h2
  · exact ⟨hr.hαc h1.1, lt_of_lt_of_le h1.2 hD⟩
  · exact ⟨hs.1, lt_of_le_of_lt hs.2 hlt⟩
  · exact ⟨hs.1, lt_of_le_of_lt hs.2 hlt⟩

/-- **Step-rule property 1** (rev8 §5.5, "Properties"): the rule never returns a negative `α`. -/
theorem stepRule_nonneg {r : StepInputs} (hr : r.Admissible) {k : MoveKind} {α : ℝ}
    (h : stepRule r = .step k α) : 0 ≤ α := by
  unfold stepRule at h
  split_ifs at h with hγ hκ hκ'
  · cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a => rw [hm] at h; cases h; exact hr.hαmax _ hm
  · have hκ0 : 0 < r.κhi := lt_of_not_ge hκ
    have hN := newton_bounds hr hγ hκ0
    cases hm : r.αmax with
    | none =>
      simp only [hm] at h
      split_ifs at h; cases h; exact hN.1
    | some a =>
      simp only [hm] at h
      split_ifs at h
      · cases h; exact hr.hαmax _ hm
      · cases h; exact hN.1
  · cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a =>
      simp only [hm] at h
      split_ifs at h; cases h; exact hr.hαmax _ hm

/-- **Step-rule property 2**: `α = 0` is returned only with kind ToBlocker. -/
theorem stepRule_zero_toBlocker {r : StepInputs} {k : MoveKind}
    (h : stepRule r = .step k 0) : k = .toBlocker := by
  unfold stepRule at h
  split_ifs at h with hγ hκ hκ'
  · cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a => rw [hm] at h; cases h; rfl
  · cases hm : r.αmax with
    | none =>
      simp only [hm] at h
      split_ifs at h with h0
      injection h with hk ha; exact absurd ha h0
    | some a =>
      simp only [hm] at h
      split_ifs at h with h1 h0
      · cases h; rfl
      · injection h with hk ha; exact absurd ha h0
  · cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a =>
      simp only [hm] at h
      split_ifs at h; cases h; rfl

/-- **Step-rule property 3**: every returned `α > 0` has `Δ_hi(α) < 0`. Proved (statement under
review). -/
theorem stepRule_certified {r : StepInputs} (hr : r.Admissible) {k : MoveKind} {α : ℝ}
    (h : stepRule r = .step k α) (hα : 0 < α) : deltaHi r.γhi r.κhi α < 0 := by
  unfold stepRule at h
  split_ifs at h with hγ hκ hκ'
  · -- branch (a)
    cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a => rw [hm] at h; cases h; exact lemmaD_a_neg hγ hκ hα
  · -- branch (b)
    have hκ0 : 0 < r.κhi := lt_of_not_ge hκ
    have hN := newton_bounds hr hγ hκ0
    have key : ∀ β, 0 < β → β ≤ r.newton.1 → deltaHi r.γhi r.κhi β < 0 := fun β hβ hle =>
      (lemmaD_b_iff hγ hκ0 β).2 ⟨hβ, lt_of_le_of_lt hle hN.2⟩
    cases hm : r.αmax with
    | none =>
      simp only [hm] at h
      split_ifs at h; cases h; exact key _ hα le_rfl
    | some a =>
      simp only [hm] at h
      split_ifs at h with h1
      · cases h; exact key _ hα h1
      · cases h; exact key _ hα le_rfl
  · -- branch (c)
    have hγ0 : 0 ≤ r.γhi := le_of_not_gt hγ
    cases hm : r.αmax with
    | none => rw [hm] at h; cases h
    | some a =>
      simp only [hm] at h
      split_ifs at h with h1
      cases h
      have habs : |r.κhi| = -r.κhi := abs_of_neg hκ'
      refine (lemmaD_c_iff hγ0 hκ' hα.le).2 ?_
      rw [habs]
      exact lt_of_le_of_lt (hr.hτc hγ0 hκ') h1

/-- **Branch (d) as rev8 states it**: `γ_hi ≥ 0`, `κ_hi ≥ 0` ⇒ NoCertifiedStep. -/
theorem stepRule_branch_d {r : StepInputs} (hγ : 0 ≤ r.γhi) (hκ : 0 ≤ r.κhi) :
    stepRule r = .noCertifiedStep := by
  unfold stepRule
  simp [not_lt.mpr hγ, not_lt.mpr hκ]

/-- Unbounded is returned only in branches (a) and (c), with `α_max = +∞`. -/
theorem stepRule_unbounded {r : StepInputs} (h : stepRule r = .unbounded) :
    r.αmax = none ∧ ((r.γhi < 0 ∧ r.κhi ≤ 0) ∨ (0 ≤ r.γhi ∧ r.κhi < 0)) := by
  unfold stepRule at h
  split_ifs at h with hγ hκ hκ'
  · cases hm : r.αmax with
    | none => exact ⟨rfl, Or.inl ⟨hγ, hκ⟩⟩
    | some a => rw [hm] at h; cases h
  · cases hm : r.αmax with
    | none =>
      simp only [hm] at h
      split_ifs at h
    | some a =>
      simp only [hm] at h
      split_ifs at h
  · cases hm : r.αmax with
    | none => exact ⟨rfl, Or.inr ⟨le_of_not_gt hγ, hκ'⟩⟩
    | some a =>
      simp only [hm] at h
      split_ifs at h

/-- **Certified descent of the chosen step** (rev8 §5.5 + Lemma D, exact): if the true slope and
curvature are bounded by the rule's `γ_hi`, `κ_hi` and the rule returns a moving step with `α > 0`
(branches (a), (b), (c)), then `q(x + αd) < q(x)`. This is descent of the IDEAL real point
`x + αd`, not of the stored AXPY iterate (Claim AX, `CERT`, D-FP are not modelled), and the bounds
`γ_hi`, `κ_hi` are hypotheses, not derived from the floating-point formulas. Nothing here relates
`κ_lo` to the true curvature, so the `LineMinimizer` label and the later positive-curvature append
are not justified by this theorem. Proved (statement under review). -/
theorem stepRule_descent (H : Matrix ι ι ℝ) (hH : H.IsSymm) (g x d : ι → ℝ) {r : StepInputs}
    (hr : r.Admissible) (hγ : qGrad H g x ⬝ᵥ d ≤ r.γhi) (hκ : d ⬝ᵥ (H *ᵥ d) ≤ r.κhi)
    {k : MoveKind} {α : ℝ} (h : stepRule r = .step k α) (hα : 0 < α) :
    qModel H g (x + α • d) < qModel H g x := by
  have h1 := lemmaD_bound H hH g x d hα.le hγ hκ
  have h2 := stepRule_certified hr h hα
  linarith

end QpKernelProofs
