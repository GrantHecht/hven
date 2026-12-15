import Mathlib

/-!
# T6: the box-Farkas infeasibility certificate (design rev8 §5.4.3, Theorem F; §11 item T6)

Exact (real-arithmetic) model of the QP kernel's infeasibility verifier, "Form A" of design rev8
§5.4.3. The data are a system

  `|A_E x − b_E| ≤ ρ_E`,   `A_I x − b_I ≤ ρ_I`,   `x ∈ Box'`        (componentwise)

and a candidate multiplier `y = (y_E, y_I)`. The verifier forms `y_I⁺ = max(y_I, 0)` (V2), the column
weights `w = A_Eᵀ y_E + A_Iᵀ y_I⁺` (V3), takes for every column the endpoint of the box that minimises
`w_j x_j` (V3; it returns "not certified" when that endpoint is infinite), and certifies
infeasibility iff the gap `S = Σ_j m_j − y_Eᵀ b_E − (y_I⁺)ᵀ b_I − Σ|y_E|ρ_E − Σ y_I⁺ ρ_I` is positive
(V4-V5).

What is NOT modelled: the double-precision decoding and the fixed-width integer accumulators of V3-V4
(Theorem F's "the accumulators are wide enough", T6(b)). Every quantity here is an exact real, which
is what T6(b) is meant to guarantee the routine computes. The validity screen V0 is modelled only by
the shape of the types (no NaN, finite matrix/rhs/multiplier entries are just reals).

## Encoding of the box (why `Option ℝ` sides, and `EReal` only for the raw bounds)

The raw bounds `l, u` of the QP may be `−∞`/`+∞`, so they are `EReal` (`rawLo`/`rawHi`, used only in
`theoremF_i_posed`). V1 then classifies every side as *finite* (`|l_j| < B_∞`) or *infinite* BEFORE any
arithmetic, and the routine never multiplies by an infinite side: a needed infinite side is an exit
("not certified"), not a value. The processed sides are therefore `Option ℝ` (`none` = infinite):
- membership `x_j ∈ [l'_j, u'_j]` is two plain real inequalities, guarded by the `Option`;
- no `EReal` arithmetic appears, so none of its conventions (`⊥ + ⊤ = ⊥`, `0 · ⊥ = 0`) can leak into
  a statement — a column with `w_j = 0` and an infinite side contributes exactly `0`, as in V3;
- "every needed side is finite" is literally `Option.isSome` of the column minimum.
-/

namespace QpKernelProofs

open Matrix Finset

/-! ### The system and the box -/

/-- `t` satisfies a lower side (`none` = `−∞`, no constraint). -/
def InLo (s : Option ℝ) (t : ℝ) : Prop := ∀ a, s = some a → a ≤ t

/-- `t` satisfies an upper side (`none` = `+∞`, no constraint). -/
def InHi (s : Option ℝ) (t : ℝ) : Prop := ∀ a, s = some a → t ≤ a

theorem inLo_none (t : ℝ) : InLo none t := fun _ h => by cases h
theorem inHi_none (t : ℝ) : InHi none t := fun _ h => by cases h
theorem inLo_some_self (a : ℝ) : InLo (some a) a := fun _ h => by cases h; rfl
theorem inHi_some_self (a : ℝ) : InHi (some a) a := fun _ h => by cases h; rfl

/-- The verifier's input (rev8 §5.4.3 "Inputs"), with the box already processed by V1:
rows `A_E` (equalities) and `A_I` (inequalities `A_I x ≤ b_I`), slacks `ρ_E, ρ_I`, and box sides
`lo j`/`hi j` (`none` = infinite). -/
structure FSystem (ι κE κI : Type*) where
  AE : Matrix κE ι ℝ
  bE : κE → ℝ
  AI : Matrix κI ι ℝ
  bI : κI → ℝ
  ρE : κE → ℝ
  ρI : κI → ℝ
  lo : ι → Option ℝ
  hi : ι → Option ℝ

variable {ι κE κI : Type*} [Fintype ι] [Fintype κE] [Fintype κI]

/-- `x` lies in the (V1-processed) box `Box'`. -/
def FSystem.InBox (P : FSystem ι κE κI) (x : ι → ℝ) : Prop :=
  ∀ j, InLo (P.lo j) (x j) ∧ InHi (P.hi j) (x j)

/-- `x` satisfies the slackened rows of Theorem F(i): `|A_E x − b_E| ≤ ρ_E`, `A_I x − b_I ≤ ρ_I`. -/
def FSystem.RowsOk (P : FSystem ι κE κI) (x : ι → ℝ) : Prop :=
  (∀ i, |(P.AE *ᵥ x) i - P.bE i| ≤ P.ρE i) ∧ (∀ i, (P.AI *ᵥ x) i - P.bI i ≤ P.ρI i)

/-- `x` is a point of the set Theorem F(i) asserts to be empty. -/
def FSystem.Feasible (P : FSystem ι κE κI) (x : ι → ℝ) : Prop := P.InBox x ∧ P.RowsOk x

/-! ### The verifier, Form A (rev8 §5.4.3, V2-V5), in exact arithmetic -/

/-- V2: `y_I⁺ := max(y_I, 0)`. -/
def yPlus (yI : κI → ℝ) : κI → ℝ := fun i => max (yI i) 0

/-- V3: the column weights `w = A_Eᵀ y_E + A_Iᵀ μ` (with `μ = y_I⁺` in the routine). -/
def FSystem.w (P : FSystem ι κE κI) (yE : κE → ℝ) (μ : κI → ℝ) : ι → ℝ :=
  yE ᵥ* P.AE + μ ᵥ* P.AI

/-- V3: the column minimum by the endpoint rule. `0` if `w_j = 0`; `w_j l_j` if `w_j > 0` (needs the
lower side); `w_j u_j` if `w_j < 0` (needs the upper side); `none` = "the needed side is infinite",
on which the routine returns `kNotCertified`. -/
noncomputable def colMin (wj : ℝ) (lo hi : Option ℝ) : Option ℝ :=
  if wj = 0 then some 0 else if 0 < wj then lo.map (wj * ·) else hi.map (wj * ·)

/-- The right-hand side `y_Eᵀ b_E + μᵀ b_I + Σ|y_E|ρ_E + Σ μ ρ_I` (V4 with `μ = y_I⁺`). -/
def FSystem.rhs (P : FSystem ι κE κI) (yE : κE → ℝ) (μ : κI → ℝ) : ℝ :=
  yE ⬝ᵥ P.bE + μ ⬝ᵥ P.bI + ∑ i, |yE i| * P.ρE i + ∑ i, μ i * P.ρI i

/-- The verdict of Form A. -/
inductive Verdict
  | certified
  | notCertified
  deriving DecidableEq

open Classical in
/-- Form A (rev8 §5.4.3 V2-V5) in exact arithmetic: `kCertified` iff every needed side is finite
and `S = Σ_j m_j − rhs > 0`. -/
noncomputable def formA (P : FSystem ι κE κI) (yE : κE → ℝ) (yI : κI → ℝ) : Verdict :=
  if (∀ j, (colMin (P.w yE (yPlus yI) j) (P.lo j) (P.hi j)).isSome) ∧
      P.rhs yE (yPlus yI) < ∑ j, (colMin (P.w yE (yPlus yI) j) (P.lo j) (P.hi j)).getD 0 then
    .certified
  else .notCertified

/-- Form A's verdict, unfolded: `kCertified` iff every needed side is finite and `S > 0`. -/
theorem formA_eq_certified_iff (P : FSystem ι κE κI) (yE : κE → ℝ) (yI : κI → ℝ) :
    formA P yE yI = .certified ↔
      (∀ j, (colMin (P.w yE (yPlus yI) j) (P.lo j) (P.hi j)).isSome) ∧
        P.rhs yE (yPlus yI) < ∑ j, (colMin (P.w yE (yPlus yI) j) (P.lo j) (P.hi j)).getD 0 := by
  unfold formA
  split_ifs with h <;> simp [h]

theorem formA_eq_notCertified_iff (P : FSystem ι κE κI) (yE : κE → ℝ) (yI : κI → ℝ) :
    formA P yE yI = .notCertified ↔ ¬ (formA P yE yI = .certified) := by
  cases formA P yE yI <;> simp

/-! ### The core inequality -/

/-- The row half of Theorem F's proof: for `μ ≥ 0` and `x` satisfying the slackened rows,
`wᵀx ≤ y_Eᵀ b_E + μᵀ b_I + Σ|y_E|ρ_E + Σ μ ρ_I` (no sign condition on `y_E`). -/
theorem w_dot_le_rhs (P : FSystem ι κE κI) (yE : κE → ℝ) (μ : κI → ℝ) (hμ : ∀ i, 0 ≤ μ i)
    (x : ι → ℝ) (hx : P.RowsOk x) : P.w yE μ ⬝ᵥ x ≤ P.rhs yE μ := by
  obtain ⟨hE, hI⟩ := hx
  have h1 : yE ⬝ᵥ (P.AE *ᵥ x) ≤ yE ⬝ᵥ P.bE + ∑ i, |yE i| * P.ρE i := by
    simp only [dotProduct, ← Finset.sum_add_distrib]
    refine Finset.sum_le_sum fun i _ => ?_
    have h := hE i
    have : yE i * ((P.AE *ᵥ x) i - P.bE i) ≤ |yE i| * P.ρE i := by
      calc yE i * ((P.AE *ᵥ x) i - P.bE i) ≤ |yE i * ((P.AE *ᵥ x) i - P.bE i)| := le_abs_self _
        _ = |yE i| * |(P.AE *ᵥ x) i - P.bE i| := abs_mul _ _
        _ ≤ |yE i| * P.ρE i := mul_le_mul_of_nonneg_left h (abs_nonneg _)
    nlinarith
  have h2 : μ ⬝ᵥ (P.AI *ᵥ x) ≤ μ ⬝ᵥ P.bI + ∑ i, μ i * P.ρI i := by
    simp only [dotProduct, ← Finset.sum_add_distrib]
    refine Finset.sum_le_sum fun i _ => ?_
    have := mul_le_mul_of_nonneg_left (hI i) (hμ i)
    nlinarith
  have hw : P.w yE μ ⬝ᵥ x = yE ⬝ᵥ (P.AE *ᵥ x) + μ ⬝ᵥ (P.AI *ᵥ x) := by
    simp only [FSystem.w, add_dotProduct, dotProduct_mulVec]
  rw [hw, FSystem.rhs]
  linarith

omit [Fintype κE] [Fintype κI] in
/-- The box half: any per-column lower bounds `c_j ≤ w_j t` valid on the column's interval sum to a
lower bound of `wᵀx` on the box. -/
theorem sum_le_w_dot (P : FSystem ι κE κI) (w : ι → ℝ) (c : ι → ℝ)
    (hc : ∀ j t, InLo (P.lo j) t → InHi (P.hi j) t → c j ≤ w j * t)
    (x : ι → ℝ) (hx : P.InBox x) : ∑ j, c j ≤ w ⬝ᵥ x :=
  Finset.sum_le_sum fun j _ => hc j (x j) (hx j).1 (hx j).2

/-- **Box-Farkas core.** If `μ ≥ 0` and per-column lower bounds `c` of `w_j x_j` on the box sum to
more than the right-hand side, the system is empty. Both the routine's endpoint rule (`formA`) and
§11 T6(a)'s `min(w_j l_j, w_j u_j)` are instances. -/
theorem farkas_core (P : FSystem ι κE κI) (yE : κE → ℝ) (μ : κI → ℝ) (hμ : ∀ i, 0 ≤ μ i)
    (c : ι → ℝ)
    (hc : ∀ j t, InLo (P.lo j) t → InHi (P.hi j) t → c j ≤ P.w yE μ j * t)
    (hgap : P.rhs yE μ < ∑ j, c j) : ¬ ∃ x, P.Feasible x := by
  rintro ⟨x, hbox, hrows⟩
  have h1 := w_dot_le_rhs P yE μ hμ x hrows
  have h2 := sum_le_w_dot P (P.w yE μ) c hc x hbox
  linarith

/-- The endpoint rule of V3 gives a valid lower bound on the column's interval. -/
theorem colMin_le {wj : ℝ} {lo hi : Option ℝ} {c t : ℝ} (h : colMin wj lo hi = some c)
    (hl : InLo lo t) (hh : InHi hi t) : c ≤ wj * t := by
  unfold colMin at h
  split_ifs at h with h0 hp
  · cases h; simp [h0]
  · cases lo with
    | none => cases h
    | some a =>
      simp only [Option.map_some, Option.some.injEq] at h
      subst h
      exact mul_le_mul_of_nonneg_left (hl a rfl) hp.le
  · cases hi with
    | none => cases h
    | some b =>
      simp only [Option.map_some, Option.some.injEq] at h
      subst h
      have hn : wj ≤ 0 := not_lt.mp hp
      exact mul_le_mul_of_nonpos_left (hh b rfl) hn

/-! ### Theorem F(i): soundness -/

/-- **Theorem F(i)** (rev8 §5.4.3): if Form A returns `kCertified` for ANY candidate `y` (no sign
condition: the routine uses `y_I⁺`), there is no `x ∈ Box'` with `|A_E x − b_E| ≤ ρ_E` and
`A_I x − b_I ≤ ρ_I`. Proved (statement under review). -/
theorem theoremF_i (P : FSystem ι κE κI) (yE : κE → ℝ) (yI : κI → ℝ)
    (h : formA P yE yI = .certified) : ¬ ∃ x, P.Feasible x := by
  obtain ⟨hsome, hgap⟩ := (formA_eq_certified_iff P yE yI).1 h
  refine farkas_core P yE (yPlus yI) (fun i => le_max_right _ _) _ ?_ hgap
  intro j t hl hh
  obtain ⟨c, hcj⟩ := Option.isSome_iff_exists.mp (hsome j)
  rw [hcj, Option.getD_some]
  exact colMin_le hcj hl hh

/-- §11 T6(a)'s column minimum `min(w_j l_j, w_j u_j)`, with the "needed side" convention: an
infinite side is needed exactly when `w_j` has the sign that makes `w_j x_j` unbounded below on it.
`none` = a needed side is infinite. -/
noncomputable def t6Min (wj : ℝ) (lo hi : Option ℝ) : Option ℝ :=
  match lo, hi with
  | some l, some u => some (min (wj * l) (wj * u))
  | some l, none => if 0 ≤ wj then some (wj * l) else none
  | none, some u => if wj ≤ 0 then some (wj * u) else none
  | none, none => if wj = 0 then some 0 else none

theorem t6Min_le {wj : ℝ} {lo hi : Option ℝ} {c t : ℝ} (h : t6Min wj lo hi = some c)
    (hl : InLo lo t) (hh : InHi hi t) : c ≤ wj * t := by
  cases lo with
  | none =>
    cases hi with
    | none =>
      simp only [t6Min] at h
      split_ifs at h with h0
      cases h; simp [h0]
    | some u =>
      simp only [t6Min] at h
      split_ifs at h with h0
      cases h; exact mul_le_mul_of_nonpos_left (hh u rfl) h0
  | some l =>
    cases hi with
    | none =>
      simp only [t6Min] at h
      split_ifs at h with h0
      cases h; exact mul_le_mul_of_nonneg_left (hl l rfl) h0
    | some u =>
      simp only [t6Min, Option.some.injEq] at h
      subst h
      rcases le_total 0 wj with h0 | h0
      · exact (min_le_left _ _).trans (mul_le_mul_of_nonneg_left (hl l rfl) h0)
      · exact (min_le_right _ _).trans (mul_le_mul_of_nonpos_left (hh u rfl) h0)

/-- **§11 T6(a)** as written: for `y_I ≥ 0`, if every needed side is finite and
`Σ_j min(w_j l_j, w_j u_j) > yᵀb + Σ|y_i|ρ_i`, no `x` in the box satisfies the slackened rows.
(The slack sign `ρ ≥ 0` is not needed for this direction. §11 T6(a) is stated over an ordered field;
this is its specialisation to `ℝ`, the field the design computes in.) Proved (statement under
review). -/
theorem T6a (P : FSystem ι κE κI) (yE : κE → ℝ) (yI : κI → ℝ) (hyI : ∀ i, 0 ≤ yI i)
    (hsome : ∀ j, (t6Min (P.w yE yI j) (P.lo j) (P.hi j)).isSome)
    (hgap : P.rhs yE yI < ∑ j, (t6Min (P.w yE yI j) (P.lo j) (P.hi j)).getD 0) :
    ¬ ∃ x, P.Feasible x := by
  refine farkas_core P yE yI hyI _ ?_ hgap
  intro j t hl hh
  obtain ⟨c, hcj⟩ := Option.isSome_iff_exists.mp (hsome j)
  rw [hcj, Option.getD_some]
  exact t6Min_le hcj hl hh

/-! ### V1 and "the QP as posed" -/

/-- V1 (rev8 §5.4.3): a raw lower bound `l ∈ [−∞, +∞)` is a finite side iff `|l| < B_∞`. -/
noncomputable def v1Side (B : ℝ) (l : EReal) : Option ℝ :=
  open Classical in if (-(B : EReal) < l ∧ l < (B : EReal)) then some l.toReal else none

theorem v1Side_lo {B : ℝ} {l : EReal} {t : ℝ} (h : l ≤ (t : EReal)) : InLo (v1Side B l) t := by
  intro a ha
  unfold v1Side at ha
  split_ifs at ha with hf
  cases ha
  have hne_top : l ≠ ⊤ := ne_top_of_lt hf.2
  have hne_bot : l ≠ ⊥ := ne_bot_of_gt hf.1
  rw [← EReal.coe_toReal hne_top hne_bot] at h
  exact EReal.coe_le_coe_iff.mp h

theorem v1Side_hi {B : ℝ} {u : EReal} {t : ℝ} (h : (t : EReal) ≤ u) : InHi (v1Side B u) t := by
  intro a ha
  unfold v1Side at ha
  split_ifs at ha with hf
  cases ha
  have hne_top : u ≠ ⊤ := ne_top_of_lt hf.2
  have hne_bot : u ≠ ⊥ := ne_bot_of_gt hf.1
  rw [← EReal.coe_toReal hne_top hne_bot] at h
  exact EReal.coe_le_coe_iff.mp h

/-- **Theorem F(i), "in particular the QP as posed has no feasible point"** (rev8 §5.4.3): with the
sides produced by V1 from raw bounds `l, u : EReal` (so `Box' ⊇` the QP's box) and slacks `ρ ≥ 0`, a
`kCertified` verdict excludes every `x` with `l ≤ x ≤ u`, `A_E x = b_E`, `A_I x ≤ b_I`.
Proved (statement under review). -/
theorem theoremF_i_posed (P : FSystem ι κE κI) (B : ℝ) (l u : ι → EReal)
    (hlo : ∀ j, P.lo j = v1Side B (l j)) (hhi : ∀ j, P.hi j = v1Side B (u j))
    (hρE : ∀ i, 0 ≤ P.ρE i) (hρI : ∀ i, 0 ≤ P.ρI i)
    (yE : κE → ℝ) (yI : κI → ℝ) (h : formA P yE yI = .certified) :
    ¬ ∃ x : ι → ℝ, (∀ j, l j ≤ (x j : EReal) ∧ (x j : EReal) ≤ u j) ∧
      P.AE *ᵥ x = P.bE ∧ (∀ i, (P.AI *ᵥ x) i ≤ P.bI i) := by
  rintro ⟨x, hx, hE, hI⟩
  refine theoremF_i P yE yI h ⟨x, fun j => ?_, fun i => ?_, fun i => ?_⟩
  · rw [hlo j, hhi j]; exact ⟨v1Side_lo (hx j).1, v1Side_hi (hx j).2⟩
  · rw [hE, sub_self, abs_zero]; exact hρE i
  · linarith [hI i, hρI i]

/-! ### Theorem F(ii): what is true, and a counterexample to the statement as written -/

/-- The set `{w_j t : t ∈ [l'_j, u'_j]}` whose minimum Theorem F(ii) writes
`min_{x_j ∈ [l'_j, u'_j]} w_j x_j`. -/
def colImage (wj : ℝ) (lo hi : Option ℝ) : Set ℝ :=
  {v | ∃ t, InLo lo t ∧ InHi hi t ∧ v = wj * t}

/-- The side intervals are non-empty (`l'_j ≤ u'_j` when both are finite). Theorem F(ii) needs
this hypothesis; V0 does not enforce it (see `theoremF_ii_counterexample_*`). -/
def SidesOrdered (lo hi : Option ℝ) : Prop := ∀ a b, lo = some a → hi = some b → a ≤ b

theorem exists_in_interval {lo hi : Option ℝ} (hord : SidesOrdered lo hi) :
    ∃ t, InLo lo t ∧ InHi hi t := by
  cases lo with
  | some a =>
    exact ⟨a, inLo_some_self a, fun b h => hord a b rfl h⟩
  | none =>
    cases hi with
    | some b => exact ⟨b, inLo_none b, inHi_some_self b⟩
    | none => exact ⟨0, inLo_none 0, inHi_none 0⟩

/-- On a non-empty interval, a value returned by the endpoint rule is the attained minimum. -/
theorem colMin_isLeast {wj : ℝ} {lo hi : Option ℝ} (hord : SidesOrdered lo hi) {c : ℝ}
    (h : colMin wj lo hi = some c) : IsLeast (colImage wj lo hi) c := by
  refine ⟨?_, fun v ⟨t, hl, hh, hv⟩ => hv ▸ colMin_le h hl hh⟩
  unfold colMin at h
  split_ifs at h with h0 hp
  · cases h
    obtain ⟨t, hl, hh⟩ := exists_in_interval hord
    exact ⟨t, hl, hh, by simp [h0]⟩
  · cases lo with
    | none => cases h
    | some a =>
      simp only [Option.map_some, Option.some.injEq] at h
      exact ⟨a, inLo_some_self a, fun b h' => hord a b rfl h', h.symm⟩
  · cases hi with
    | none => cases h
    | some b =>
      simp only [Option.map_some, Option.some.injEq] at h
      exact ⟨b, fun a h' => hord a b h' rfl, inHi_some_self b, h.symm⟩

/-- When the needed side is infinite (`colMin = none`), `w_j t` is unbounded below on the interval:
it has no minimum. -/
theorem colMin_none_no_least {wj : ℝ} {lo hi : Option ℝ} (h : colMin wj lo hi = none) (c : ℝ) :
    ¬ IsLeast (colImage wj lo hi) c := by
  intro hleast
  unfold colMin at h
  split_ifs at h with h0 hp
  · cases lo with
    | some a => cases h
    | none =>
      -- t := min (u or 0) (c / w − 1) lies in (−∞, u] and w t < c.
      set t : ℝ := min (hi.getD 0) (c / wj - 1) with ht
      have hhT : InHi hi t := fun b hb => by
        rw [ht, hb, Option.getD_some]; exact min_le_left _ _
      have hmem := hleast.2 ⟨t, inLo_none t, hhT, rfl⟩
      have h1 : wj * t ≤ wj * (c / wj - 1) := mul_le_mul_of_nonneg_left (min_le_right _ _) hp.le
      have hc : wj * (c / wj - 1) = c - wj := by field_simp
      linarith
  · cases hi with
    | some b => cases h
    | none =>
      have hn : wj < 0 := lt_of_le_of_ne (not_lt.mp hp) h0
      set t : ℝ := max (lo.getD 0) (c / wj + 1) with ht
      have hlT : InLo lo t := fun a ha => by
        rw [ht, ha, Option.getD_some]; exact le_max_left _ _
      have hmem := hleast.2 ⟨t, hlT, inHi_none t, rfl⟩
      have h1 : wj * t ≤ wj * (c / wj + 1) := mul_le_mul_of_nonpos_left (le_max_right _ _) hn.le
      have hc : wj * (c / wj + 1) = c + wj := by field_simp
      linarith

/-- On a non-empty interval the endpoint rule returns `some c` iff `c` is the attained minimum of
`w_j t` over the interval (and `none` iff there is no minimum). -/
theorem colMin_eq_some_iff {wj : ℝ} {lo hi : Option ℝ} (hord : SidesOrdered lo hi) (c : ℝ) :
    colMin wj lo hi = some c ↔ IsLeast (colImage wj lo hi) c := by
  refine ⟨colMin_isLeast hord, fun hleast => ?_⟩
  cases hcm : colMin wj lo hi with
  | none => exact absurd hleast (colMin_none_no_least hcm c)
  | some c' => rw [IsLeast.unique (colMin_isLeast hord hcm) hleast]

/-- **Theorem F(ii), corrected** (rev8 §5.4.3 (ii) plus the hypothesis that every side interval is
non-empty, `l'_j ≤ u'_j`): Form A returns `kCertified` iff every column has an (attained) minimum
`c_j = min_{x_j ∈ [l'_j, u'_j]} w_j x_j` — which is "every needed side is finite" — and
`Σ_j c_j > yᵀb + Σ|y_i|ρ_i` with `y_I` replaced by `y_I⁺`. Proved (statement under review); the
hypothesis `hord` is a CORRECTION, see `theoremF_ii_counterexample_certified`. It is on the
PROCESSED sides (after V1): a raw `l_j > u_j` whose offending side V1 discards as infinite still gives
a non-empty processed interval, so "V0 rejects raw `l > u`" would be stronger than needed. -/
theorem theoremF_ii_corrected (P : FSystem ι κE κI) (hord : ∀ j, SidesOrdered (P.lo j) (P.hi j))
    (yE : κE → ℝ) (yI : κI → ℝ) :
    formA P yE yI = .certified ↔
      ∃ c : ι → ℝ, (∀ j, IsLeast (colImage (P.w yE (yPlus yI) j) (P.lo j) (P.hi j)) (c j)) ∧
        P.rhs yE (yPlus yI) < ∑ j, c j := by
  rw [formA_eq_certified_iff]
  constructor
  · intro h
    obtain ⟨hsome, hgap⟩ := h
    choose c hcj using fun j => Option.isSome_iff_exists.mp (hsome j)
    refine ⟨c, fun j => colMin_isLeast (hord j) (hcj j), ?_⟩
    simpa [hcj] using hgap
  · rintro ⟨c, hleast, hgap⟩
    have hcj : ∀ j, colMin (P.w yE (yPlus yI) j) (P.lo j) (P.hi j) = some (c j) :=
      fun j => (colMin_eq_some_iff (hord j) (c j)).2 (hleast j)
    exact ⟨fun j => by simp [hcj j], by simpa [hcj] using hgap⟩

/-! #### Counterexample to Theorem F(ii) as written: an empty side interval (`l'_j > u'_j`)

V0 rejects NaN, infinite matrix/rhs/multiplier/slack entries, negative slacks, a bad `B_∞`,
`l_j = +∞` and `u_j = −∞`, but NOT `l_j > u_j`. One column, one equality, no inequality:

  `x = b`,   box `[1, 0]` (both sides finite for any `B_∞ > 1`),   `y_E = 1`,   `ρ = 0`.

`w = 1 > 0`, so V3 takes the lower side: `m = 1`, `S = 1 − b`.
* `b = 0`: the routine CERTIFIES (`S = 1 > 0`), but `min_{x ∈ [1,0]} x` does not exist and T6(a)'s
  formula gives `min(1·1, 1·0) = 0`, which is not `> 0`. The right side of (ii) is false under both
  readings. (Soundness (i) is unaffected: the box is empty.)
* `b = 1`: the routine does NOT certify (`S = 0`), while the infimum over the empty interval is
  `+∞ > 1`: the right side of (ii) is true under the infimum reading.
So (ii) is false as written under every reading of "min"; `theoremF_ii_corrected` adds `l'_j ≤ u'_j`.
-/

/-- The counterexample system, parameterised by the right-hand side `b`. -/
noncomputable def cexSys (b : ℝ) : FSystem (Fin 1) (Fin 1) (Fin 0) where
  AE := !![1]
  bE := ![b]
  AI := 0
  bI := 0
  ρE := 0
  ρI := 0
  lo := fun _ => some 1
  hi := fun _ => some 0

theorem cexSys_w (b : ℝ) : (cexSys b).w ![1] (yPlus 0) = fun _ => 1 := by
  funext j
  fin_cases j
  simp [FSystem.w, cexSys]

theorem cexSys_colMin (b : ℝ) (j : Fin 1) :
    colMin ((cexSys b).w ![1] (yPlus 0) j) ((cexSys b).lo j) ((cexSys b).hi j) = some 1 := by
  rw [cexSys_w]; simp [colMin, cexSys]

theorem cexSys_rhs (b : ℝ) : (cexSys b).rhs ![1] (yPlus 0) = b := by
  simp [FSystem.rhs, cexSys, dotProduct]

/-- **Counterexample to Theorem F(ii) as written, direction "only if"** (`b = 0`): Form A returns
`kCertified`, yet no column minimum exists (the right side of (ii) under the "min" reading is
false) and §11 T6(a)'s `Σ min(w l, w u) > rhs` is false. Valid input under V0. -/
theorem theoremF_ii_counterexample_certified :
    formA (cexSys 0) ![1] 0 = .certified ∧
    (¬ ∃ c : Fin 1 → ℝ,
        (∀ j, IsLeast (colImage ((cexSys 0).w ![1] (yPlus 0) j) ((cexSys 0).lo j)
          ((cexSys 0).hi j)) (c j)) ∧ (cexSys 0).rhs ![1] (yPlus 0) < ∑ j, c j) ∧
    ¬ ((cexSys 0).rhs ![1] 0 <
        ∑ j, (t6Min ((cexSys 0).w ![1] 0 j) ((cexSys 0).lo j) ((cexSys 0).hi j)).getD 0) := by
  have hy0 : (yPlus (0 : Fin 0 → ℝ)) = 0 := funext fun i => i.elim0
  refine ⟨?_, ?_, ?_⟩
  · rw [formA_eq_certified_iff]
    refine ⟨fun j => by rw [cexSys_colMin]; rfl, ?_⟩
    simp only [cexSys_colMin, cexSys_rhs, Option.getD_some]
    simp
  · rintro ⟨c, hc, -⟩
    obtain ⟨⟨t, hl, hh, -⟩, -⟩ := hc 0
    have h1 := hl 1 rfl
    have h2 := hh 0 rfl
    linarith
  · rw [← hy0, cexSys_rhs, cexSys_w]
    simp [t6Min, cexSys]

/-- **Counterexample to Theorem F(ii) as written, direction "if"** (`b = 1`): Form A returns
`kNotCertified`, while the infimum of `w x` over the empty interval `[1, 0]` is `+∞ > 1` (the right
side of (ii) under the infimum reading holds), and the system is in fact empty. -/
theorem theoremF_ii_counterexample_not_certified :
    formA (cexSys 1) ![1] 0 = .notCertified ∧
    sInf (((fun t : ℝ => ((1 * t : ℝ) : EReal))) '' {t | 1 ≤ t ∧ t ≤ 0}) = ⊤ ∧
    (¬ ∃ x, (cexSys 1).Feasible x) := by
  refine ⟨?_, ?_, ?_⟩
  · rw [formA_eq_notCertified_iff, formA_eq_certified_iff]
    rintro ⟨-, hgap⟩
    simp only [cexSys_colMin, cexSys_rhs, Option.getD_some] at hgap
    simp at hgap
  · have : {t : ℝ | 1 ≤ t ∧ t ≤ 0} = ∅ := by
      ext t
      simp only [Set.mem_empty_iff_false, iff_false]
      rintro ⟨h1, h2⟩
      linarith
    rw [this, Set.image_empty, sInf_empty]
  · rintro ⟨x, hbox, -⟩
    have h1 := (hbox 0).1 1 rfl
    have h2 := (hbox 0).2 0 rfl
    linarith

/-! #### Farkas completeness is NOT claimed by rev8 — and needs `l ≤ u` too

Theorem F(ii) is an equivalence between the ROUTINE and the real inequality; it does not claim that
every infeasible system has a certifying `y` (that would be LP Farkas duality for box-constrained
systems, not formalized here). Even that stronger claim would need non-empty side intervals: -/

/-- With no rows at all and the empty box `[1, 0]`, the system is empty but no multiplier
certifies it (`w = 0`, `S = 0`). -/
theorem farkas_completeness_needs_nonempty_box :
    let P : FSystem (Fin 1) (Fin 0) (Fin 0) :=
      { AE := 0, bE := 0, AI := 0, bI := 0, ρE := 0, ρI := 0,
        lo := fun _ => some 1, hi := fun _ => some 0 }
    (¬ ∃ x, P.Feasible x) ∧ ∀ yE yI, formA P yE yI = .notCertified := by
  intro P
  refine ⟨?_, ?_⟩
  · rintro ⟨x, hbox, -⟩
    have h1 := (hbox 0).1 1 rfl
    have h2 := (hbox 0).2 0 rfl
    linarith
  · intro yE yI
    rw [formA_eq_notCertified_iff, formA_eq_certified_iff]
    rintro ⟨-, hgap⟩
    have hw : P.w yE (yPlus yI) 0 = 0 := by simp [FSystem.w, P]
    have hr : P.rhs yE (yPlus yI) = 0 := by simp [FSystem.rhs, P]
    rw [hr, Fin.sum_univ_one, hw] at hgap
    simp [colMin] at hgap

end QpKernelProofs
