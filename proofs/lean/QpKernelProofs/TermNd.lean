import QpKernelProofs.Transitions

/-!
# 10b. TERM-ND-r5: the r5 machine and its runs (T-R2 r5 §§3–4; PO-TERM)

The abstract machine of T-R2 r5 §4 without SWAP (rules X1–X3 of §3), exact arithmetic:

* abstract state `(W, T, x, carried, blocker)` (X1: the basic/superbasic partition is not state);
* transitions MOVE-to-blocker, MOVE-to-minimizer, ADD (the basis exchange of X2 is internal to it),
  THAW-APPEND, APPEND, and the two merged departures THAW-MOVE and DELETE-MOVE; START is not a step
  (a run starts from any state satisfying the invariant), temporaries are only removed;
* control rule C as guards with its priorities (THAW-APPEND before THAW before DELETE, all only at a
  stationary point in state P; APPEND only at the line minimizer in K; ADD whenever a blocker is
  held). Within a priority class the choice is free, so every deterministic tie rule (pricing,
  temporary selection, simultaneous blockers) is a refinement and inherits every theorem here
  (`deterministic_run_finite`);
* Facts A, B, C and T3 enter as conditions on the steps / the model: A — `q` does not increase on a
  MOVE, B — a blocker is outside `W ∪ T` and `|W ∪ T| + 1 ≤ n`, T3 — a merged departure strictly
  decreases `q`, C — a stationary point in P lies in the finite set `Σ` (`TermModel.factC`);
* the carried direction: created only by a departure, never by ADD (ADD may keep it or drop it,
  Lemma ADD-K), destroyed by APPEND, untouched by the other steps.

Results (proved, statements under review): every step strictly decreases the lexicographic measure
`μ = (v, |T|, 2(n − |W ∪ T|) − b, c, s) ∈ ℕ⁵` (`step_measure_lt`); no infinite run exists (route 2,
`no_infinite_run`); every window of `B + 1` steps of a run contains a departure with
`B = 2n + 2|T₀| + 3` (`run_window`), from which `term_nd_core` gives route 1 (`no_infinite_run_core`);
with re-basis steps (X3, at most one between two abstract steps) every window of `2B + 2` concrete
steps contains a departure (`concrete_window`); and from any state a terminal state is reached, whose
description is the negation of rule C (`reaches_terminal`, `terminal_no_step`).
-/

namespace QpKernelProofs

open Classical

set_option linter.unusedSectionVars false

/-- The abstract state (X1). `car` = a direction is carried (state K); `blk` = the iterate stands at a
blocker not yet added. -/
structure MState (ι V : Type*) where
  W : Finset ι
  T : Finset ι
  x : V
  car : Bool
  blk : Option ι

/-- The model data of TERM-ND-r5. `done σ` is `s = 0`: stationary on `R` in P, at the line minimizer
in K. `thawAppOk σ j`: temporary `j` has zero multiplier and positive appended curvature; `thawOk σ j`:
temporary `j` has a nonzero multiplier; `delOk σ j`: regular `j` is eligible for DELETE (negative
multiplier). `factC` is Fact C. -/
structure TermModel (ι V : Type*) where
  n : ℕ
  q : V → ℝ
  Sig : Finset V
  done : MState ι V → Prop
  thawAppOk : MState ι V → ι → Prop
  thawOk : MState ι V → ι → Prop
  delOk : MState ι V → ι → Prop
  factC : ∀ σ : MState ι V, σ.car = false → σ.blk = none → done σ → σ.x ∈ Sig

namespace TermModel

variable {ι V : Type*} [DecidableEq ι] (M : TermModel ι V)

/-- The guarded transition relation of T-R2 r5 §4 (rule C), SWAP removed. -/
inductive Step : MState ι V → MState ι V → Prop
  /-- MOVE to the first blocker `a` (Facts A, B). -/
  | moveBlk {σ : MState ι V} {a : ι} {x' : V} :
      σ.blk = none → ¬ M.done σ → M.q x' ≤ M.q σ.x → a ∉ σ.W ∪ σ.T →
      (σ.W ∪ σ.T).card + 1 ≤ M.n → Step σ { σ with x := x', blk := some a }
  /-- MOVE to the minimizer on `R` (P) / along `d` (K) (Fact A). -/
  | moveMin {σ : MState ι V} {x' : V} :
      σ.blk = none → ¬ M.done σ → M.q x' ≤ M.q σ.x → M.done { σ with x := x' } →
      Step σ { σ with x := x' }
  /-- ADD the held blocker (X2: the exchange is internal); a carried direction may be kept or
  dropped, never created. -/
  | add {σ : MState ι V} {a : ι} {car' : Bool} :
      σ.blk = some a → (car' = true → σ.car = true) →
      Step σ { σ with W := insert a σ.W, blk := none, car := car' }
  /-- THAW-APPEND at a stationary point in P. -/
  | thawAppend {σ : MState ι V} {j : ι} :
      σ.blk = none → σ.car = false → M.done σ → j ∈ σ.T → M.thawAppOk σ j →
      Step σ { σ with T := σ.T.erase j }
  /-- APPEND at the line minimizer in K. -/
  | append {σ : MState ι V} :
      σ.blk = none → σ.car = true → M.done σ → Step σ { σ with car := false }
  /-- THAW-MOVE (merged; T3, Fact B for the blocker it may end at; may create a carried
  direction). -/
  | thawMove {σ : MState ι V} {j : ι} {x' : V} {car' : Bool} {blk' : Option ι} :
      σ.blk = none → σ.car = false → M.done σ → (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) →
      j ∈ σ.T → M.thawOk σ j → M.q x' < M.q σ.x →
      (∀ a, blk' = some a → a ∉ σ.W ∪ σ.T.erase j ∧ (σ.W ∪ σ.T.erase j).card + 1 ≤ M.n) →
      Step σ ⟨σ.W, σ.T.erase j, x', car', blk'⟩
  /-- DELETE-MOVE (merged; T3, Fact B; may create a carried direction). -/
  | deleteMove {σ : MState ι V} {j : ι} {x' : V} {car' : Bool} {blk' : Option ι} :
      σ.blk = none → σ.car = false → M.done σ → (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) →
      (∀ i ∈ σ.T, ¬ M.thawOk σ i) → j ∈ σ.W → M.delOk σ j → M.q x' < M.q σ.x →
      (∀ a, blk' = some a → a ∉ σ.W.erase j ∪ σ.T ∧ (σ.W.erase j ∪ σ.T).card + 1 ≤ M.n) →
      Step σ ⟨σ.W.erase j, σ.T, x', car', blk'⟩

/-- The invariant (independence counted by Fact B): `|W ∪ T| ≤ n`, and a held blocker is new and
fits. -/
def Inv (σ : MState ι V) : Prop :=
  (σ.W ∪ σ.T).card ≤ M.n ∧
    ∀ a, σ.blk = some a → a ∉ σ.W ∪ σ.T ∧ (σ.W ∪ σ.T).card + 1 ≤ M.n

/-- A departure: a step out of a stationary point in P that strictly decreases `q`. Exactly the
THAW-MOVE and DELETE-MOVE steps (`dep_iff`). -/
def Dep (σ σ' : MState ι V) : Prop :=
  σ.car = false ∧ σ.blk = none ∧ M.done σ ∧ M.q σ'.x < M.q σ.x

/-- Terminal: the negation of rule C's cases. -/
def Terminal (σ : MState ι V) : Prop :=
  σ.blk = none ∧ σ.car = false ∧ M.done σ ∧ (∀ j ∈ σ.T, ¬ M.thawAppOk σ j) ∧
    (∀ j ∈ σ.T, ¬ M.thawOk σ j) ∧ (∀ j ∈ σ.W, ¬ M.delOk σ j)

/-- `b`, `c`, `s` as numbers. -/
def bN (σ : MState ι V) : ℕ := if σ.blk = none then 0 else 1
def cN (σ : MState ι V) : ℕ := if σ.car then 1 else 0
noncomputable def sN (σ : MState ι V) : ℕ := if M.done σ then 0 else 1

/-- `v = |{σ ∈ Σ : q(σ) ≤ q(x)}|`. -/
noncomputable def vN (σ : MState ι V) : ℕ := (M.Sig.filter fun y => M.q y ≤ M.q σ.x).card

/-- The measure `μ ∈ ℕ⁵` of T-R2 r5 §4. -/
noncomputable def mu (σ : MState ι V) : ℕ × ℕ × ℕ × ℕ × ℕ :=
  (M.vN σ, σ.T.card, 2 * (M.n - (σ.W ∪ σ.T).card) - bN σ, cN σ, M.sN σ)

/-- The lexicographic order on `ℕ⁵`. -/
def Lex5 : (ℕ × ℕ × ℕ × ℕ × ℕ) → (ℕ × ℕ × ℕ × ℕ × ℕ) → Prop :=
  Prod.Lex (· < ·) (Prod.Lex (· < ·) (Prod.Lex (· < ·) (Prod.Lex (· < ·) (· < ·))))

theorem lex5_wf : WellFounded Lex5 :=
  WellFounded.prod_lex wellFounded_lt
    (WellFounded.prod_lex wellFounded_lt
      (WellFounded.prod_lex wellFounded_lt (WellFounded.prod_lex wellFounded_lt wellFounded_lt)))

variable {M}

theorem vN_le {σ σ' : MState ι V} (h : M.q σ'.x ≤ M.q σ.x) : M.vN σ' ≤ M.vN σ :=
  Finset.card_le_card (Finset.monotone_filter_right _ fun _ _ hy => le_trans hy h)

theorem vN_lt {σ σ' : MState ι V} (hx : σ.x ∈ M.Sig) (h : M.q σ'.x < M.q σ.x) :
    M.vN σ' < M.vN σ := by
  apply Finset.card_lt_card
  refine Finset.ssubset_iff_of_subset
    (Finset.monotone_filter_right _ fun _ _ hy => le_trans hy h.le) |>.2 ⟨σ.x, ?_, ?_⟩
  · simp [hx]
  · simp [h]

theorem step_q_le {σ σ' : MState ι V} (h : M.Step σ σ') : M.q σ'.x ≤ M.q σ.x := by
  cases h <;> first | assumption | exact le_rfl | (apply le_of_lt; assumption)

theorem union_erase_left_sub (W T : Finset ι) (j : ι) : W.erase j ∪ T ⊆ W ∪ T :=
  Finset.union_subset_union (Finset.erase_subset _ _) le_rfl

theorem union_erase_right_sub (W T : Finset ι) (j : ι) : W ∪ T.erase j ⊆ W ∪ T :=
  Finset.union_subset_union le_rfl (Finset.erase_subset _ _)

/-- The invariant is preserved by every step. -/
theorem step_inv {σ σ' : MState ι V} (h : M.Step σ σ') (hI : M.Inv σ) : M.Inv σ' := by
  obtain ⟨hn, hb⟩ := hI
  cases h with
  | moveBlk _ _ _ ha hc => exact ⟨hn, fun a' h' => by cases h'; exact ⟨ha, hc⟩⟩
  | moveMin => exact ⟨hn, hb⟩
  | add hblk _ =>
    obtain ⟨ha, hc⟩ := hb _ hblk
    refine ⟨?_, fun a' h' => by cases h'⟩
    simp only [Finset.insert_union]
    rw [Finset.card_insert_of_notMem ha]; exact hc
  | thawAppend =>
    refine ⟨(Finset.card_le_card (union_erase_right_sub _ _ _)).trans hn, fun a h' => ?_⟩
    simp_all
  | append => exact ⟨hn, fun a h' => by simp_all⟩
  | thawMove _ _ _ _ _ _ _ hblk =>
    exact ⟨(Finset.card_le_card (union_erase_right_sub _ _ _)).trans hn, hblk⟩
  | deleteMove _ _ _ _ _ _ _ _ hblk =>
    exact ⟨(Finset.card_le_card (union_erase_left_sub _ _ _)).trans hn, hblk⟩

/-- A departure starts in `Σ` (Fact C) and strictly decreases `q`; among steps, departures are exactly
THAW-MOVE / DELETE-MOVE (the other steps either keep `x` or start from a non-stationary point or K). -/
theorem dep_of_step {σ σ' : MState ι V} (hd : M.Dep σ σ') :
    σ.x ∈ M.Sig ∧ M.q σ'.x < M.q σ.x :=
  ⟨M.factC σ hd.1 hd.2.1 hd.2.2.1, hd.2.2.2⟩

theorem lex5_iff (a b : ℕ × ℕ × ℕ × ℕ × ℕ) :
    Lex5 a b ↔ a.1 < b.1 ∨ a.1 = b.1 ∧ (a.2.1 < b.2.1 ∨ a.2.1 = b.2.1 ∧
      (a.2.2.1 < b.2.2.1 ∨ a.2.2.1 = b.2.2.1 ∧ (a.2.2.2.1 < b.2.2.2.1 ∨
        a.2.2.2.1 = b.2.2.2.1 ∧ a.2.2.2.2 < b.2.2.2.2))) := by
  simp only [Lex5, Prod.lex_def]

/-- **TERM-ND-r5, the measure** (T-R2 r5 §4 "Statement"): every step strictly decreases `μ`
lexicographically. Proved (statement under review). -/
theorem step_measure_lt {σ σ' : MState ι V} (h : M.Step σ σ') (hI : M.Inv σ) :
    Lex5 (M.mu σ') (M.mu σ) := by
  obtain ⟨hn, hb⟩ := hI
  rw [lex5_iff]
  simp only [mu]
  cases h with
  | @moveBlk a x' h0 hs hq ha hc =>
    have hv := vN_le (M := M) (σ := σ) (σ' := { σ with x := x', blk := some a }) hq
    rcases hv.lt_or_eq with hv | hv
    · exact Or.inl hv
    · refine Or.inr ⟨hv, Or.inr ⟨rfl, Or.inl ?_⟩⟩
      simp only [bN, h0, reduceCtorEq, ↓reduceIte]
      omega
  | @moveMin x' h0 hs hq hd =>
    have hv := vN_le (M := M) (σ := σ) (σ' := { σ with x := x' }) hq
    rcases hv.lt_or_eq with hv | hv
    · exact Or.inl hv
    · refine Or.inr ⟨hv, Or.inr ⟨rfl, Or.inr ⟨?_, Or.inr ⟨rfl, ?_⟩⟩⟩⟩
      · simp [bN, h0]
      · simp [sN, hd, hs]
  | @add a car' h0 hc =>
    obtain ⟨ha, hk⟩ := hb a h0
    refine Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inl ?_⟩⟩
    simp only [bN, h0, reduceCtorEq, ↓reduceIte, Finset.insert_union]
    rw [Finset.card_insert_of_notMem ha]
    omega
  | @thawAppend j h0 hc hd hj _ =>
    refine Or.inr ⟨rfl, Or.inl ?_⟩
    exact Finset.card_erase_lt_of_mem hj
  | append h0 hc hd =>
    refine Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inl ?_⟩⟩⟩
    simp [cN, hc]
  | thawMove h0 hc hd _ _ _ hq _ =>
    exact Or.inl (vN_lt (M.factC σ hc h0 hd) hq)
  | deleteMove h0 hc hd _ _ _ _ hq _ =>
    exact Or.inl (vN_lt (M.factC σ hc h0 hd) hq)

/-- **The r4 SWAP cycle is not a run** (T-R2 r5 §3): a step never leaves the abstract state unchanged,
so the counterexample `term_nd_swap_counterexample` (exchanges at a fixed `(W, T, x)`) has no abstract
step; under X3 such an exchange is a re-basis, at most one between two abstract steps. -/
theorem no_self_step {σ : MState ι V} (hI : M.Inv σ) : ¬ M.Step σ σ := by
  intro h
  have := step_measure_lt h hI
  rw [lex5_iff] at this
  omega

/-- A run: an infinite sequence of steps from a state satisfying the invariant. -/
def IsRun (f : ℕ → MState ι V) : Prop := M.Inv (f 0) ∧ ∀ k, M.Step (f k) (f (k + 1))

theorem run_inv {f : ℕ → MState ι V} (hf : M.IsRun f) (k : ℕ) : M.Inv (f k) := by
  induction k with
  | zero => exact hf.1
  | succ k ih => exact step_inv (hf.2 k) ih

/-- **TERM-ND-r5, route 2** (PO-TERM (2)): no infinite run exists. Proved (statement under
review). -/
theorem no_infinite_run (f : ℕ → MState ι V) : ¬ M.IsRun f := by
  intro hf
  have hwf : WellFounded (InvImage Lex5 M.mu) := InvImage.wf _ lex5_wf
  obtain ⟨k, hk⟩ := hwf.not_rel_apply_succ f
  exact hk (step_measure_lt (hf.2 k) (run_inv hf k))

/-! ### The window form (route 1) -/

/-- `1 − [s = 0 ∧ b = 0]`. -/
noncomputable def iN (σ : MState ι V) : ℕ := if M.done σ ∧ σ.blk = none then 0 else 1

/-- The window potential `Φ = (2(n − |W ∪ T|) − b) + 4|T| + 2c + (1 − [s = 0 ∧ b = 0])`: it drops by
at least one on every non-departure step and is at most `2n + 2|T| + 3`. -/
noncomputable def Phi (σ : MState ι V) : ℕ :=
  (2 * (M.n - (σ.W ∪ σ.T).card) - bN σ) + 4 * σ.T.card + 2 * cN σ + M.iN σ

theorem cN_le (σ : MState ι V) : cN σ ≤ 1 := by unfold cN; split_ifs <;> omega
theorem iN_le (σ : MState ι V) : M.iN σ ≤ 1 := by unfold iN; split_ifs <;> omega

theorem Phi_le {σ : MState ι V} (hI : M.Inv σ) : M.Phi σ ≤ 2 * M.n + 2 * σ.T.card + 3 := by
  have hT : σ.T.card ≤ (σ.W ∪ σ.T).card := Finset.card_le_card Finset.subset_union_right
  have h1 := hI.1
  have := cN_le σ
  have := M.iN_le σ
  unfold Phi
  omega

/-- Every step that is not a departure decreases `Φ`. -/
theorem Phi_lt {σ σ' : MState ι V} (h : M.Step σ σ') (hI : M.Inv σ) (hd : ¬ M.Dep σ σ') :
    M.Phi σ' < M.Phi σ := by
  obtain ⟨hn, hb⟩ := hI
  unfold Phi
  cases h with
  | @moveBlk a x' h0 hs hq ha hc =>
    have e1 : bN σ = 0 := by simp [bN, h0]
    have e2 : bN { σ with x := x', blk := some a } = 1 := by simp [bN]
    have e3 : cN { σ with x := x', blk := some a } = cN σ := rfl
    have e4 : M.iN σ = 1 := by simp [iN, hs]
    have e5 : M.iN { σ with x := x', blk := some a } = 1 := by simp [iN]
    simp only [e1, e2, e3, e4, e5]
    omega
  | @moveMin x' h0 hs hq hd' =>
    have e2 : bN { σ with x := x' } = bN σ := rfl
    have e3 : cN { σ with x := x' } = cN σ := rfl
    have e4 : M.iN σ = 1 := by simp [iN, hs]
    have e5 : M.iN { σ with x := x' } = 0 := by rw [h0] at hd'; simp [iN, hd', h0]
    simp only [e2, e3, e4, e5]
    omega
  | @add a car' h0 hc =>
    obtain ⟨ha, hk⟩ := hb a h0
    have e1 : bN σ = 1 := by simp [bN, h0]
    have e2 : bN { σ with W := insert a σ.W, blk := none, car := car' } = 0 := by simp [bN]
    have e3 : cN { σ with W := insert a σ.W, blk := none, car := car' } ≤ cN σ := by
      by_cases h' : car' = true
      · simp [cN, h', hc h']
      · simp [cN, h']
    have e4 : M.iN σ = 1 := by simp [iN, h0]
    have e5 := M.iN_le { σ with W := insert a σ.W, blk := none, car := car' }
    have e6 : (insert a σ.W ∪ σ.T).card = (σ.W ∪ σ.T).card + 1 := by
      rw [Finset.insert_union, Finset.card_insert_of_notMem ha]
    simp only [e1, e2, e4, e6] at e5 ⊢
    omega
  | @thawAppend j h0 hc hd' hj _ =>
    have hT := Finset.card_erase_of_mem hj
    have hT1 : 1 ≤ σ.T.card := Finset.card_pos.mpr ⟨j, hj⟩
    have hU2 : (σ.W ∪ σ.T).card ≤ (σ.W ∪ σ.T.erase j).card + 1 := by
      calc (σ.W ∪ σ.T).card ≤ (insert j (σ.W ∪ σ.T.erase j)).card := by
            apply Finset.card_le_card
            intro y hy
            by_cases hyj : y = j
            · simp [hyj]
            · simp only [Finset.mem_union] at hy
              simp only [Finset.mem_insert, Finset.mem_union, Finset.mem_erase]
              tauto
        _ ≤ _ := Finset.card_insert_le _ _
    have e1 : bN σ = 0 := by simp [bN, h0]
    have e2 : bN { σ with T := σ.T.erase j } = 0 := by simp [bN, h0]
    have e3 : cN { σ with T := σ.T.erase j } = cN σ := rfl
    have e4 : M.iN σ = 0 := by simp [iN, hd', h0]
    have e5 := M.iN_le { σ with T := σ.T.erase j }
    simp only [e1, e2, e3, e4] at e5 ⊢
    omega
  | append h0 hc hd' =>
    have e1 : bN σ = 0 := by simp [bN, h0]
    have e2 : bN { σ with car := false } = 0 := by simp [bN, h0]
    have e3 : cN σ = 1 := by simp [cN, hc]
    have e3' : cN { σ with car := false } = 0 := by simp [cN]
    have e4 : M.iN σ = 0 := by simp [iN, hd', h0]
    have e5 := M.iN_le { σ with car := false }
    simp only [e1, e2, e3, e3', e4] at e5 ⊢
    omega
  | thawMove h0 hc hd' _ _ _ hq _ => exact absurd ⟨hc, h0, hd', hq⟩ hd
  | deleteMove h0 hc hd' _ _ _ _ hq _ => exact absurd ⟨hc, h0, hd', hq⟩ hd

theorem step_T_sub {σ σ' : MState ι V} (h : M.Step σ σ') : σ'.T ⊆ σ.T := by
  cases h <;> first | exact le_rfl | exact Finset.erase_subset _ _

theorem run_T_sub {f : ℕ → MState ι V} (hf : M.IsRun f) (k : ℕ) : (f k).T ⊆ (f 0).T := by
  induction k with
  | zero => exact le_rfl
  | succ k ih => exact (step_T_sub (hf.2 k)).trans ih

/-- A potential that drops on every non-departure step bounds the departure-free stretches. -/
theorem window_of_potential (P : ℕ → ℕ) (D : ℕ → Prop) (C : ℕ) (hle : ∀ k, P k ≤ C)
    (hlt : ∀ k, ¬ D k → P (k + 1) < P k) (k : ℕ) : ∃ k' , k ≤ k' ∧ k' ≤ k + C ∧ D k' := by
  by_contra hno
  push Not at hno
  have : ∀ i ≤ C + 1, P (k + i) + i ≤ P k := by
    intro i
    induction i with
    | zero => simp
    | succ i ih =>
      intro hi
      have h1 := hlt (k + i) (hno (k + i) (by omega) (by omega))
      have := ih (by omega)
      rw [show k + (i + 1) = k + i + 1 by omega]; omega
  have := this (C + 1) le_rfl
  have := hle k
  omega

/-- **TERM-ND-r5, the window** (T-R2 r5 §4 Corollary, (w1)): in every run, every window of `B + 1`
consecutive steps contains a departure, with `B = 2n + 2|T₀| + 3` (`T₀` = the temporaries at the
start of the run). Proved (statement under review). -/
theorem run_window {f : ℕ → MState ι V} (hf : M.IsRun f) (k : ℕ) :
    ∃ k', k ≤ k' ∧ k' ≤ k + (2 * M.n + 2 * (f 0).T.card + 3) ∧ M.Dep (f k') (f (k' + 1)) := by
  refine window_of_potential (fun k => M.Phi (f k)) (fun k => M.Dep (f k) (f (k + 1))) _
    (fun k => ?_) (fun k hk => Phi_lt (hf.2 k) (run_inv hf k) hk) k
  have := Phi_le (run_inv hf k)
  have := Finset.card_le_card (run_T_sub hf k)
  omega

/-- **TERM-ND-r5, route 1** (PO-TERM (1)): the window, Fact C and T3 discharge `term_nd_core`'s
hypotheses for every run of the machine, which therefore cannot be infinite. Proved (statement
under review). -/
theorem no_infinite_run_core (f : ℕ → MState ι V) : ¬ M.IsRun f := by
  intro hf
  have hmono : ∀ k i, M.q (f (k + i)).x ≤ M.q (f k).x := by
    intro k i
    induction i with
    | zero => exact le_rfl
    | succ i ih => exact (step_q_le (hf.2 (k + i))).trans ih
  refine term_nd_core (fun k => M.q (f k).x) {k | M.Dep (f k) (f (k + 1))} (M.Sig.image M.q)
    (2 * M.n + 2 * (f 0).T.card + 3) (fun k hk => ?_) (fun k hk k' _ hlt => ?_) (fun k => ?_)
  · exact Finset.mem_image_of_mem _ (dep_of_step hk).1
  · have h1 := (dep_of_step hk).2
    obtain ⟨i, rfl⟩ := Nat.exists_eq_add_of_lt hlt
    have := hmono (k + 1) i
    show M.q (f (k + i + 1)).x < M.q (f k).x
    rw [show k + i + 1 = k + 1 + i by omega]
    linarith
  · obtain ⟨k', h1, h2, h3⟩ := run_window hf k
    exact ⟨k', h3, h1, h2⟩

/-- Every deterministic control rule whose choices are steps of the machine (any pricing, temporary
selection and blocker tie rule) has no infinite run. -/
theorem deterministic_run_finite (ctrl : MState ι V → MState ι V)
    (hctrl : ∀ σ, M.Inv σ → M.Step σ (ctrl σ)) (σ₀ : MState ι V) (h₀ : M.Inv σ₀) : False := by
  have hrun : M.IsRun fun k => ctrl^[k] σ₀ := by
    refine ⟨h₀, fun k => ?_⟩
    have hI : M.Inv (ctrl^[k] σ₀) := by
      induction k with
      | zero => exact h₀
      | succ k ih =>
        rw [Function.iterate_succ_apply']
        exact step_inv (hctrl _ ih) ih
    show M.Step (ctrl^[k] σ₀) (ctrl^[k + 1] σ₀)
    rw [Function.iterate_succ_apply']
    exact hctrl _ hI
  exact no_infinite_run _ hrun

/-! ### Concrete runs with re-basis (X3) -/

/-- A concrete step (X3): an abstract step, or a re-basis that leaves the abstract state unchanged and
is not preceded by another re-basis. The flag records "the last step was a re-basis". -/
inductive CStep : MState ι V × Bool → MState ι V × Bool → Prop
  | abs {σ σ' : MState ι V} {r : Bool} : M.Step σ σ' → CStep (σ, r) (σ', false)
  | rebasis {σ : MState ι V} : CStep (σ, false) (σ, true)

/-- **X3 window** (T-R2 r5 §3 "Consequence", §4 Corollary): in every concrete run every window of
`2B + 2` concrete steps contains a departure, `B = 2n + 2|T₀| + 3` (so at most `2B + 1` concrete steps
lie between two departures). Proved (statement under review). -/
theorem concrete_window (g : ℕ → MState ι V × Bool) (h₀ : M.Inv (g 0).1)
    (hg : ∀ k, M.CStep (g k) (g (k + 1))) (k : ℕ) :
    ∃ k', k ≤ k' ∧ k' ≤ k + (2 * (2 * M.n + 2 * (g 0).1.T.card + 3) + 1) ∧
      M.Dep (g k').1 (g (k' + 1)).1 := by
  have hinv : ∀ k, M.Inv (g k).1 ∧ (g k).1.T ⊆ (g 0).1.T := by
    intro k
    induction k with
    | zero => exact ⟨h₀, le_rfl⟩
    | succ k ih =>
      have := hg k
      generalize hgk : g k = a at this ih
      generalize hgk1 : g (k + 1) = b at this
      cases this with
      | abs h => exact ⟨step_inv h ih.1, (step_T_sub h).trans ih.2⟩
      | rebasis => exact ih
  refine window_of_potential
    (fun k => 2 * M.Phi (g k).1 + (if (g k).2 then 0 else 1))
    (fun k => M.Dep (g k).1 (g (k + 1)).1) _ (fun k => ?_) (fun k hk => ?_) k
  · have := Phi_le (hinv k).1
    have := Finset.card_le_card (hinv k).2
    have : (if (g k).2 = true then 0 else 1) ≤ 1 := by split_ifs <;> omega
    omega
  · have hI := (hinv k).1
    have := hg k
    show 2 * M.Phi (g (k + 1)).1 + (if (g (k + 1)).2 then 0 else 1) <
      2 * M.Phi (g k).1 + (if (g k).2 then 0 else 1)
    generalize hgk : g k = a at this hI hk ⊢
    generalize hgk1 : g (k + 1) = b at this hk ⊢
    cases this with
    | abs h =>
      have := Phi_lt h hI hk
      simp only [Bool.false_eq_true, ↓reduceIte]
      split_ifs <;> omega
    | rebasis => simp

/-! ### Terminal states -/

/-- A terminal state has no step. -/
theorem terminal_no_step {σ σ' : MState ι V} (ht : M.Terminal σ) : ¬ M.Step σ σ' := by
  obtain ⟨h0, hc, hd, hta, ht, hdel⟩ := ht
  intro h
  cases h with
  | moveBlk _ hs => exact hs hd
  | moveMin _ hs => exact hs hd
  | add hb => rw [h0] at hb; cases hb
  | thawAppend _ _ _ hj hok => exact hta _ hj hok
  | append _ hc' => rw [hc] at hc'; cases hc'
  | thawMove _ _ _ _ hj hok => exact ht _ hj hok
  | deleteMove _ _ _ _ _ hj hok => exact hdel _ hj hok

/-- **Enabledness** (T2, T3, Fact B as existence statements): from a non-stationary state a MOVE to a
minimizer or to a blocker exists; from a departure candidate a merged departure exists. -/
structure Enabled : Prop where
  move : ∀ σ : MState ι V, M.Inv σ → σ.blk = none → ¬ M.done σ →
    ∃ x', M.q x' ≤ M.q σ.x ∧ (M.done { σ with x := x' } ∨
      ∃ a, a ∉ σ.W ∪ σ.T ∧ (σ.W ∪ σ.T).card + 1 ≤ M.n)
  thaw : ∀ σ : MState ι V, ∀ j ∈ σ.T, M.thawOk σ j → ∃ (x' : V) (blk' : Option ι), M.q x' < M.q σ.x ∧
    ∀ a, blk' = some a → a ∉ σ.W ∪ σ.T.erase j ∧ (σ.W ∪ σ.T.erase j).card + 1 ≤ M.n
  del : ∀ σ : MState ι V, ∀ j ∈ σ.W, M.delOk σ j → ∃ (x' : V) (blk' : Option ι), M.q x' < M.q σ.x ∧
    ∀ a, blk' = some a → a ∉ σ.W.erase j ∪ σ.T ∧ (σ.W.erase j ∪ σ.T).card + 1 ≤ M.n

/-- Under enabledness, a non-terminal state has a step (rule C has no gap). -/
theorem progress (hE : M.Enabled) {σ : MState ι V} (hI : M.Inv σ) (ht : ¬ M.Terminal σ) :
    ∃ σ', M.Step σ σ' := by
  rcases hb : σ.blk with _ | a
  · by_cases hd : M.done σ
    · cases hc : σ.car
      · by_cases hta : ∃ j ∈ σ.T, M.thawAppOk σ j
        · obtain ⟨j, hj, hok⟩ := hta
          exact ⟨_, Step.thawAppend hb hc hd hj hok⟩
        push Not at hta
        by_cases hth : ∃ j ∈ σ.T, M.thawOk σ j
        · obtain ⟨j, hj, hok⟩ := hth
          obtain ⟨x', blk', hq, hblk⟩ := hE.thaw σ j hj hok
          exact ⟨_, Step.thawMove (car' := false) hb hc hd hta hj hok hq hblk⟩
        push Not at hth
        by_cases hdl : ∃ j ∈ σ.W, M.delOk σ j
        · obtain ⟨j, hj, hok⟩ := hdl
          obtain ⟨x', blk', hq, hblk⟩ := hE.del σ j hj hok
          exact ⟨_, Step.deleteMove (car' := false) hb hc hd hta hth hj hok hq hblk⟩
        push Not at hdl
        exact absurd ⟨hb, hc, hd, hta, hth, hdl⟩ ht
      · exact ⟨_, Step.append hb hc hd⟩
    · obtain ⟨x', hq, hmin | ⟨a, ha, hk⟩⟩ := hE.move σ hI hb hd
      · exact ⟨_, Step.moveMin hb hd hq hmin⟩
      · exact ⟨_, Step.moveBlk hb hd hq ha hk⟩
  · exact ⟨_, Step.add (car' := false) hb (fun h => by cases h)⟩

/-- **TERM-ND-r5, the statement about runs** (T-R2 r5 §4 "Statement"): under enabledness, from every
state satisfying the invariant the machine reaches, by finitely many steps, a terminal state —
stationary on `R` in P with no THAW-APPEND, THAW or DELETE candidate (rule C negated) — and no step
leaves it. Proved (statement under review). -/
theorem reaches_terminal (hE : M.Enabled) (σ₀ : MState ι V) (h₀ : M.Inv σ₀) :
    ∃ σ, Relation.ReflTransGen M.Step σ₀ σ ∧ M.Terminal σ := by
  have hwf : WellFounded (InvImage Lex5 M.mu) := InvImage.wf _ lex5_wf
  induction σ₀ using hwf.induction with
  | _ σ ih =>
    by_cases ht : M.Terminal σ
    · exact ⟨σ, Relation.ReflTransGen.refl, ht⟩
    · obtain ⟨σ', hs⟩ := progress hE h₀ ht
      obtain ⟨τ, hr, hτ⟩ := ih σ' (step_measure_lt hs h₀) (step_inv hs h₀)
      exact ⟨τ, Relation.ReflTransGen.head hs hr, hτ⟩

end TermModel

end QpKernelProofs
