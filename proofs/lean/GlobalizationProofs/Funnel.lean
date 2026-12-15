import GlobalizationProofs.Core

/-!
# The funnel instance (Kiessling, Leyffer & Vanaret 2024, section 2.4.2)

Citations are to KLV24 (arXiv:2409.09208v1; see `Core`). The funnel's state is one scalar, the
width `τ`; a point is admissible iff `h ≤ τ` (KLV24 (8)). General: no interior-point or hven
constant is built in, so the same definitions serve a line-search SQP driver (KLV24 Algorithm 4).
-/

namespace GlobalizationProofs

/-- Funnel constants (KLV24 (9)–(13)): `τ̄ > 0`, `κ̄ > 1` (initial width (9)), `β ∈ (0,1)`
(sufficient reduction (12)), `κ ∈ (0,1)` (width update (13)), `δ > 0` (switching (10); KLV24 take
`δ ∈ (0,1)`, only positivity is used). Simplified: the Armijo constant σ is the shared `η`. -/
structure FunnelParams where
  τbar : ℝ
  κbar : ℝ
  β : ℝ
  κ : ℝ
  δ : ℝ
  hτbar : 0 < τbar
  hκbar : 1 < κbar
  hβ0 : 0 < β
  hβ1 : β < 1
  hκ0 : 0 < κ
  hκ1 : κ < 1
  hδ : 0 < δ

namespace FunnelParams

variable (P : FunnelParams)

/-- The initial width KLV24 (9): `τ_0 = max(τ̄, κ̄ h_0)`. -/
def initWidth (h0 : ℝ) : ℝ := max P.τbar (P.κbar * h0)

/-- The switching condition KLV24 (10): `Δm_f ≥ δ (h_k)²`, with the predicted reduction
`Δm_f = −m` for the model value `m` the step supplies (`LSData.model`: KLV24's quadratic (5b)/(6b)
for the trial step, or any other model; the predicate itself is model-agnostic). Unlike W&B05 (9)
it has no separate `m < 0` clause and the exponents are fixed (`s_θ = 2`, `s_f = 1`). -/
def switching (cur : Meas) (m _α : ℝ) : Prop := P.δ * cur.θ ^ 2 ≤ -m

/-- KLV24's width update (13), the published rule: `τ⁺ = (1 − κ) h(x̂) + κ τ`. -/
def klvUpdate (τ : ℝ) (_cur t : Meas) : ℝ := (1 - P.κ) * t.θ + P.κ * τ

/-- The alternative update (KLV24 (14), the rule of the first funnel paper), in the form hven's
`FunnelAcceptance` documents as its shipped rule (funnel_acceptance.h, "update strategy 1"): if
`h(x̂) ≤ h_k` then `τ⁺ = max(βτ, κ h_k + (1−κ) h(x̂))`, otherwise `τ⁺ = βτ`. -/
noncomputable def maxUpdate (τ : ℝ) (cur t : Meas) : ℝ :=
  if t.θ ≤ cur.θ then max (P.β * τ) (P.κ * cur.θ + (1 - P.κ) * t.θ) else P.β * τ

/-- The funnel as an acceptance strategy, parameterized by its width update `upd`. Admissible:
`h ≤ τ` (KLV24 (8)); h-type progress: `h(x̂) ≤ βτ` (KLV24 (12)); order: width decrease. -/
def strategy (upd : ℝ → Meas → Meas → ℝ) : Strategy ℝ where
  member τ m := m.θ ≤ τ
  switching := P.switching
  hProgress τ _ t := t.θ ≤ P.β * τ
  hUpdate := upd
  le τ τ' := τ' ≤ τ

/-- The published funnel (update (13)) is lawful: an accepted h-type step keeps the trial inside
the new funnel and does not widen it (KLV24 section 2.4.2, "all iterates stay within the funnel
whose width is monotonically non-increasing"). -/
theorem klv_lawful : (P.strategy P.klvUpdate).Lawful where
  le_refl _ := le_rfl
  le_trans _ _ _ h1 h2 := le_trans h2 h1
  member_anti _ _ _ hle hm := le_trans hm hle
  update_le τ _ t _ ht _ := by
    show (1 - P.κ) * t.θ + P.κ * τ ≤ τ
    have : t.θ ≤ τ := ht
    nlinarith [P.hκ1]
  update_member τ _ t _ ht _ := by
    show t.θ ≤ (1 - P.κ) * t.θ + P.κ * τ
    have : t.θ ≤ τ := ht
    nlinarith [P.hκ0]

/-- The max-form funnel (update (14) / hven's strategy 1) is lawful too — but its width bound
`update_le` uses that the CURRENT point is inside the funnel (`h_k ≤ τ`), unlike (13); see
`klv_update_le_any` and `FunnelCounterexample`. -/
theorem max_lawful : (P.strategy P.maxUpdate).Lawful where
  le_refl _ := le_rfl
  le_trans _ _ _ h1 h2 := le_trans h2 h1
  member_anti _ _ _ hle hm := le_trans hm hle
  update_le τ cur t hc ht _ := by
    show P.maxUpdate τ cur t ≤ τ
    have hc' : cur.θ ≤ τ := hc
    have ht' : t.θ ≤ τ := ht
    have hτ : 0 ≤ τ := le_trans cur.θ_nonneg hc'
    have hβτ : P.β * τ ≤ τ := by nlinarith [P.hβ1]
    unfold maxUpdate
    split_ifs
    · exact max_le hβτ (by nlinarith [P.hκ0, P.hκ1])
    · exact hβτ
  update_member τ cur t _ _ hp := by
    show t.θ ≤ P.maxUpdate τ cur t
    have hp' : t.θ ≤ P.β * τ := hp
    unfold maxUpdate
    split_ifs with h
    · exact le_max_of_le_right (by nlinarith [P.hκ0])
    · exact hp'

/-- Under the published update (13) the width cannot grow on an accepted h-type step even when the
current point lies OUTSIDE the funnel: `h(x̂) ≤ βτ` alone gives `τ⁺ ≤ τ`. -/
theorem klv_update_le_any (τ : ℝ) (cur t : Meas) (hp : t.θ ≤ P.β * τ) :
    P.klvUpdate τ cur t ≤ τ := by
  have hτ : 0 ≤ τ := by
    by_contra h
    have : P.β * τ < 0 := mul_neg_of_pos_of_neg P.hβ0 (not_le.mp h)
    linarith [t.θ_nonneg]
  have hβτ : P.β * τ ≤ τ := by nlinarith [P.hβ1]
  unfold klvUpdate
  nlinarith [mul_le_mul_of_nonneg_left (le_trans hp hβτ) (le_of_lt (sub_pos.mpr P.hκ1))]

end FunnelParams

section FunnelRuns

variable {X : Type} (P : FunnelParams) (η : ℝ) (D : LSData X)

/-- An initial state of KLV24 Algorithm 4: width `τ_0 = max(τ̄, κ̄ h_0)` (9). -/
def FunnelInit (st : St X ℝ) : Prop := st.s = P.initWidth (curM D st).θ

/-- The initial point is inside its funnel (KLV24 after (9): "to ensure that the initial point is
acceptable"). -/
theorem funnel_init_member {st : St X ℝ} (h : FunnelInit P D st) : (curM D st).θ ≤ st.s := by
  rw [h]
  refine le_max_of_le_right ?_
  have := (curM D st).θ_nonneg
  nlinarith [P.hκbar]

/-- **F1 (funnel invariant).** Along every run of the reference funnel relation (KLV24 Algorithm 4
with Algorithm 2, over-approximated per `RefStep`; either width update), every iterate lies inside
the current funnel, `h_k ≤ τ_k`, and the width is non-increasing, `τ_k ≤ τ_j` for `j ≤ k`. -/
theorem F1_funnel_invariant (upd : ℝ → Meas → Meas → ℝ) (hL : (P.strategy upd).Lawful)
    {seq : ℕ → St X ℝ} (hrun : IsRun (RefStep (P.strategy upd) η D) seq)
    (h0 : FunnelInit P D (seq 0)) (k : ℕ) :
    (curM D (seq k)).θ ≤ (seq k).s ∧ ∀ j ≤ k, (seq k).s ≤ (seq j).s :=
  refRun_invariant hL hrun (funnel_init_member P D h0) k

end FunnelRuns

end GlobalizationProofs
