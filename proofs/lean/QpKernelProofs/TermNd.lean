import QpKernelProofs.Descent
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
  held). Within a priority class the choice is free, so the runs of every deterministic tie rule
  (pricing, temporary selection, simultaneous blockers) are runs of this machine; a rule that
  depends only on the abstract state stops after finitely many steps (`deterministic_run_finite`);
* Facts A, B, C and T3 enter as conditions on the steps / the model: A — `q` does not increase on a
  MOVE, B — a blocker is outside `W ∪ T` and `|W ∪ T| + 1 ≤ n`, T3 — a merged departure strictly
  decreases `q`, C — the VALUE of `q` at a stationary point in P lies in the finite set `Σ` of real
  numbers (`TermModel.factC`);
* the carried direction: created only by a departure, never by ADD (ADD may keep it or drop it,
  Lemma ADD-K), destroyed by APPEND, untouched by the other steps.

Results (proved): every step strictly decreases the lexicographic measure
`μ = (v, |T|, 2(n − |W ∪ T|) − b, c, s) ∈ ℕ⁵` (`step_measure_lt`); no infinite run exists (route 2,
`no_infinite_run`); every window of `B + 1` steps inside a finite run contains a departure with
`B = 2n + 2|T₀| + 3` (`run_window`), from which `term_nd_core` gives route 1
(`no_infinite_run_core`); with re-basis steps (X3, at most one between two abstract steps) every
window of `2B + 2` concrete steps inside a finite concrete run contains a departure
(`concrete_window`); and if the moves that rule C asks for exist at the states with a condition `P`
and keep `P` (`Enabled`, assumed), then from every such state that satisfies the invariant some
finite run leads to a terminal state with `P`, whose description is the negation of rule C
(`reaches_terminal`, `terminal_no_step`).

## Scope

* **One epoch**: a stretch of the method without a basis repair that removes a column. The model
  data (`n`, `q`, `Σ`, the predicates of rule C) are fixed for the whole run. They carry the
  right-hand sides of the rows, the set of shifts the epoch may use, and the values at which
  temporaries are frozen. These may change only at a repair, which starts a new epoch; new
  temporaries appear only at the start of an epoch. `TermRep` treats runs across repairs.
* **Assumed**: Facts A, B, C and T3. T3 excludes every run with a departure of zero length, also one
  that ends; degenerate cycling is not covered. `TermZero` adds departures of zero length, and
  `TermQp` proves Facts A and B for a quadratic program, in exact arithmetic with fixed sides and an
  exact ratio test. Fact C asks for finitely many stationary VALUES; the
  stationary points of one working set may form a line. For a quadratic `q` and finitely many rows
  there are finitely many such values if the shifts assigned during the epoch come from a finite set
  fixed at its start, for example all zero (`stationary_values_finite`); `qpTermModel` is a model in
  which Fact C is proved this way. A run in which an ADD takes a computed residual as the shift of
  its row is NOT covered: only a limit on the number of steps is known to end it.
* **Not modelled**: feasibility (a condition `P` in `Enabled` can carry it); how a direction, a step
  length or a blocker is found; linear independence, except as the count in Fact B;
  inertia-controlling directions and the condition that `H` is positive definite on `R`, so nothing
  is said about it at a terminal state; START, phase 1, repairs, resets, release moves, and exits
  with a status. The predicates of rule C are arbitrary, so "terminal" is not a claim of optimality.
* **Events that keep the abstract state**: only the re-basis of X3 appears (`CStep`), never two in a
  row. For other such events see `TermRep.stutter_bound`: a bound is needed on EVERY stretch of
  them, also before the first step and after the last.
* **Rounding**: none. Every comparison is exact, and nothing is said about a computed run.
-/

namespace QpKernelProofs

open Classical

set_option linter.unusedSectionVars false

/-- The abstract state (X1). `car` = a direction is carried (state K); `blk` = the iterate stands at
a blocker not yet added. -/
structure MState (ι V : Type*) where
  W : Finset ι
  T : Finset ι
  x : V
  car : Bool
  blk : Option ι

/-- The model data of TERM-ND-r5, fixed for one epoch. The predicates are arbitrary; their intended
meaning is: `done σ` is `s = 0`: stationary on `R` in P, at the line minimizer in K.
`thawAppOk σ j`: temporary `j` has zero multiplier and positive appended curvature; `thawOk σ j`:
temporary `j` has a nonzero multiplier; `delOk σ j`: regular `j` is eligible for DELETE (negative
multiplier). For a quadratic program `done` in P must also say that `x` lies on the face of `W` and
`T`; without that `factC` fails in general. `factC` is Fact C in value form: the finite set `Sig`
contains the value of `q` at every stationary state in P with no blocker held. It does not bound the
number of stationary points. -/
structure TermModel (ι V : Type*) where
  n : ℕ
  q : V → ℝ
  Sig : Finset ℝ
  done : MState ι V → Prop
  thawAppOk : MState ι V → ι → Prop
  thawOk : MState ι V → ι → Prop
  delOk : MState ι V → ι → Prop
  factC : ∀ σ : MState ι V, σ.car = false → σ.blk = none → done σ → q σ.x ∈ Sig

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

/-- A departure: a step out of a stationary point in P that strictly decreases `q`. Among the steps
of the machine these are the THAW-MOVE and DELETE-MOVE steps: every other step keeps `x`, or starts
at a state that is not stationary (this remark is not stated as a theorem). -/
def Dep (σ σ' : MState ι V) : Prop :=
  σ.car = false ∧ σ.blk = none ∧ M.done σ ∧ M.q σ'.x < M.q σ.x

/-- Terminal: the negation of rule C's cases. Not a claim of optimality, nor that `H` is positive
definite on `R`. -/
def Terminal (σ : MState ι V) : Prop :=
  σ.blk = none ∧ σ.car = false ∧ M.done σ ∧ (∀ j ∈ σ.T, ¬ M.thawAppOk σ j) ∧
    (∀ j ∈ σ.T, ¬ M.thawOk σ j) ∧ (∀ j ∈ σ.W, ¬ M.delOk σ j)

/-- `b`, `c`, `s` as numbers. -/
def bN (σ : MState ι V) : ℕ := if σ.blk = none then 0 else 1
def cN (σ : MState ι V) : ℕ := if σ.car then 1 else 0
noncomputable def sN (σ : MState ι V) : ℕ := if M.done σ then 0 else 1

/-- `v = |{y ∈ Σ : y ≤ q(x)}|`: the number of listed stationary values not above `q(x)`. -/
noncomputable def vN (σ : MState ι V) : ℕ := (M.Sig.filter fun y => y ≤ M.q σ.x).card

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

theorem vN_lt {σ σ' : MState ι V} (hx : M.q σ.x ∈ M.Sig) (h : M.q σ'.x < M.q σ.x) :
    M.vN σ' < M.vN σ := by
  apply Finset.card_lt_card
  refine Finset.ssubset_iff_of_subset
    (Finset.monotone_filter_right _ fun _ _ hy => le_trans hy h.le) |>.2 ⟨M.q σ.x, ?_, ?_⟩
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

/-- A departure starts at a point whose value is in `Σ` (Fact C) and strictly decreases `q`. -/
theorem dep_of_step {σ σ' : MState ι V} (hd : M.Dep σ σ') :
    M.q σ.x ∈ M.Sig ∧ M.q σ'.x < M.q σ.x :=
  ⟨M.factC σ hd.1 hd.2.1 hd.2.2.1, hd.2.2.2⟩

theorem lex5_iff (a b : ℕ × ℕ × ℕ × ℕ × ℕ) :
    Lex5 a b ↔ a.1 < b.1 ∨ a.1 = b.1 ∧ (a.2.1 < b.2.1 ∨ a.2.1 = b.2.1 ∧
      (a.2.2.1 < b.2.2.1 ∨ a.2.2.1 = b.2.2.1 ∧ (a.2.2.2.1 < b.2.2.2.1 ∨
        a.2.2.2.1 = b.2.2.2.1 ∧ a.2.2.2.2 < b.2.2.2.2))) := by
  simp only [Lex5, Prod.lex_def]

/-- **TERM-ND-r5, the measure** (T-R2 r5 §4 "Statement"): every step from a state that satisfies the
invariant strictly decreases `μ` lexicographically. Proved. -/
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

/-- **The r4 SWAP cycle is not a run** (T-R2 r5 §3): a step never leaves the abstract state
unchanged, so the counterexample `term_nd_swap_counterexample` (exchanges at a fixed `(W, T, x)`)
has no abstract step; under X3 such an exchange is a re-basis, at most one between two abstract
steps. -/
theorem no_self_step {σ : MState ι V} (hI : M.Inv σ) : ¬ M.Step σ σ := by
  intro h
  have := step_measure_lt h hI
  rw [lex5_iff] at this
  omega

/-- An infinite run: an infinite sequence of steps from a state satisfying the invariant. -/
def IsRun (f : ℕ → MState ι V) : Prop := M.Inv (f 0) ∧ ∀ k, M.Step (f k) (f (k + 1))

/-- A finite run: `N` steps from a state satisfying the invariant. The values `f k` with `k > N`
mean nothing. -/
def IsRunTo (f : ℕ → MState ι V) (N : ℕ) : Prop :=
  M.Inv (f 0) ∧ ∀ k < N, M.Step (f k) (f (k + 1))

theorem IsRun.upTo {f : ℕ → MState ι V} (hf : M.IsRun f) (N : ℕ) : M.IsRunTo f N :=
  ⟨hf.1, fun k _ => hf.2 k⟩

theorem run_inv {f : ℕ → MState ι V} {N : ℕ} (hf : M.IsRunTo f N) : ∀ k ≤ N, M.Inv (f k) := by
  intro k
  induction k with
  | zero => exact fun _ => hf.1
  | succ k ih => exact fun h => step_inv (hf.2 k h) (ih (by omega))

/-- **TERM-ND-r5, route 2** (PO-TERM (2)): no infinite run exists, within one epoch and under Facts
A, B, C and T3 (see the scope at the top of this file). It gives no bound on the length of a run.
Proved. -/
theorem no_infinite_run (f : ℕ → MState ι V) : ¬ M.IsRun f := by
  intro hf
  have hwf : WellFounded (InvImage Lex5 M.mu) := InvImage.wf _ lex5_wf
  obtain ⟨k, hk⟩ := hwf.not_rel_apply_succ f
  exact hk (step_measure_lt (hf.2 k) (run_inv (hf.upTo k) k le_rfl))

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

theorem run_T_sub {f : ℕ → MState ι V} {N : ℕ} (hf : M.IsRunTo f N) :
    ∀ k ≤ N, (f k).T ⊆ (f 0).T := by
  intro k
  induction k with
  | zero => exact fun _ => le_rfl
  | succ k ih => exact fun h => (step_T_sub (hf.2 k h)).trans (ih (by omega))

/-- A potential that drops on every non-departure step among the first `N` bounds the departure-free
stretches inside them. -/
theorem window_of_potential (P : ℕ → ℕ) (D : ℕ → Prop) (C N : ℕ) (hle : ∀ k ≤ N, P k ≤ C)
    (hlt : ∀ k < N, ¬ D k → P (k + 1) < P k) (k : ℕ) (hk : k + C < N) :
    ∃ k', k ≤ k' ∧ k' ≤ k + C ∧ D k' := by
  by_contra hno
  push Not at hno
  have : ∀ i ≤ C + 1, P (k + i) + i ≤ P k := by
    intro i
    induction i with
    | zero => simp
    | succ i ih =>
      intro hi
      have h1 := hlt (k + i) (by omega) (hno (k + i) (by omega) (by omega))
      have := ih (by omega)
      rw [show k + (i + 1) = k + i + 1 by omega]; omega
  have := this (C + 1) le_rfl
  have := hle k (by omega)
  omega

/-- **TERM-ND-r5, the window** (T-R2 r5 §4 Corollary, (w1)): in a run of `N` steps, every window of
`B + 1` consecutive steps that lies inside the run contains a departure, with `B = 2n + 2|T₀| + 3`
(`T₀` = the temporaries at the start of the run). Proved. Runs of every length exist for `n = 1` and
no temporaries (`stairs_rule_run`), so the statement is not empty. -/
theorem run_window {f : ℕ → MState ι V} {N : ℕ} (hf : M.IsRunTo f N) (k : ℕ)
    (hk : k + (2 * M.n + 2 * (f 0).T.card + 3) < N) :
    ∃ k', k ≤ k' ∧ k' ≤ k + (2 * M.n + 2 * (f 0).T.card + 3) ∧ M.Dep (f k') (f (k' + 1)) := by
  refine window_of_potential (fun k => M.Phi (f k)) (fun k => M.Dep (f k) (f (k + 1))) _ N
    (fun k h => ?_) (fun k h hd => Phi_lt (hf.2 k h) (run_inv hf k h.le) hd) k hk
  have := Phi_le (run_inv hf k h)
  have := Finset.card_le_card (run_T_sub hf k h)
  omega

/-- **TERM-ND-r5, route 1** (PO-TERM (1)): the window, Fact C and T3 discharge `term_nd_core`'s
hypotheses for every run of the machine, which therefore cannot be infinite. Proved. -/
theorem no_infinite_run_core (f : ℕ → MState ι V) : ¬ M.IsRun f := by
  intro hf
  have hmono : ∀ k i, M.q (f (k + i)).x ≤ M.q (f k).x := by
    intro k i
    induction i with
    | zero => exact le_rfl
    | succ i ih => exact (step_q_le (hf.2 (k + i))).trans ih
  refine term_nd_core (fun k => M.q (f k).x) {k | M.Dep (f k) (f (k + 1))} M.Sig
    (2 * M.n + 2 * (f 0).T.card + 3) (fun k hk => ?_) (fun k hk k' _ hlt => ?_) (fun k => ?_)
  · exact (dep_of_step hk).1
  · have h1 := (dep_of_step hk).2
    obtain ⟨i, rfl⟩ := Nat.exists_eq_add_of_lt hlt
    have := hmono (k + 1) i
    show M.q (f (k + i + 1)).x < M.q (f k).x
    rw [show k + i + 1 = k + 1 + i by omega]
    linarith
  · obtain ⟨k', h1, h2, h3⟩ := run_window (hf.upTo _) k (Nat.lt_succ_self _)
    exact ⟨k', h3, h1, h2⟩

/-- **A deterministic control rule stops.** `ctrl σ = some σ'` means that the rule makes the step to
`σ'`; `ctrl σ = none` means that it stops. If all its choices at states satisfying the invariant are
steps of the machine (any pricing, temporary selection and blocker tie rule that depends only on the
abstract state), then from every such state its run arrives, after finitely many steps, at a state
where the rule stops. That this state is terminal is not claimed: a rule may stop earlier. An
instance is `stairs_rule_run`. -/
theorem deterministic_run_finite (ctrl : MState ι V → Option (MState ι V))
    (hctrl : ∀ σ, M.Inv σ → ∀ σ', ctrl σ = some σ' → M.Step σ σ') (σ₀ : MState ι V)
    (h₀ : M.Inv σ₀) :
    ∃ (f : ℕ → MState ι V) (N : ℕ), f 0 = σ₀ ∧ M.IsRunTo f N ∧
      (∀ k < N, ctrl (f k) = some (f (k + 1))) ∧ ctrl (f N) = none := by
  have hwf : WellFounded (InvImage Lex5 M.mu) := InvImage.wf _ lex5_wf
  induction σ₀ using hwf.induction with
  | _ σ ih =>
    rcases hc : ctrl σ with _ | σ'
    · exact ⟨fun _ => σ, 0, rfl, ⟨h₀, fun k hk => absurd hk (Nat.not_lt_zero k)⟩,
        fun k hk => absurd hk (Nat.not_lt_zero k), hc⟩
    · have hs := hctrl σ h₀ σ' hc
      obtain ⟨f, N, hf0, hf, hfc, hfN⟩ := ih σ' (step_measure_lt hs h₀) (step_inv hs h₀)
      refine ⟨fun k => k.casesOn σ f, N + 1, rfl, ⟨h₀, fun k hk => ?_⟩, fun k hk => ?_, hfN⟩
      · cases k with
        | zero => simpa [hf0] using hs
        | succ k => exact hf.2 k (by omega)
      · cases k with
        | zero => simpa [hf0] using hc
        | succ k => exact hfc k (by omega)

/-! ### Concrete runs with re-basis (X3) -/

/-- A concrete step (X3): an abstract step, or a re-basis that leaves the abstract state unchanged
and is not preceded by another re-basis. The flag records "the last step was a re-basis". -/
inductive CStep : MState ι V × Bool → MState ι V × Bool → Prop
  | abs {σ σ' : MState ι V} {r : Bool} : M.Step σ σ' → CStep (σ, r) (σ', false)
  | rebasis {σ : MState ι V} : CStep (σ, false) (σ, true)

/-- **X3 window** (T-R2 r5 §3 "Consequence", §4 Corollary): in a concrete run of `N` steps every
window of `2B + 2` concrete steps that lies inside the run contains a departure,
`B = 2n + 2|T₀| + 3` (so at most `2B + 1` concrete steps lie between two departures). Proved. -/
theorem concrete_window (g : ℕ → MState ι V × Bool) {N : ℕ} (h₀ : M.Inv (g 0).1)
    (hg : ∀ k < N, M.CStep (g k) (g (k + 1))) (k : ℕ)
    (hk : k + (2 * (2 * M.n + 2 * (g 0).1.T.card + 3) + 1) < N) :
    ∃ k', k ≤ k' ∧ k' ≤ k + (2 * (2 * M.n + 2 * (g 0).1.T.card + 3) + 1) ∧
      M.Dep (g k').1 (g (k' + 1)).1 := by
  have hinv : ∀ k ≤ N, M.Inv (g k).1 ∧ (g k).1.T ⊆ (g 0).1.T := by
    intro k
    induction k with
    | zero => exact fun _ => ⟨h₀, le_rfl⟩
    | succ k ih =>
      intro hkN
      have ih := ih (by omega)
      have := hg k hkN
      generalize hgk : g k = a at this ih
      generalize hgk1 : g (k + 1) = b at this
      cases this with
      | abs h => exact ⟨step_inv h ih.1, (step_T_sub h).trans ih.2⟩
      | rebasis => exact ih
  refine window_of_potential
    (fun k => 2 * M.Phi (g k).1 + (if (g k).2 then 0 else 1))
    (fun k => M.Dep (g k).1 (g (k + 1)).1) _ N (fun k h => ?_) (fun k h hk => ?_) k hk
  · have := Phi_le (hinv k h).1
    have := Finset.card_le_card (hinv k h).2
    have : (if (g k).2 = true then 0 else 1) ≤ 1 := by split_ifs <;> omega
    omega
  · have hI := (hinv k h.le).1
    have := hg k h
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

/-- **Enabledness on the states with `P`** (T2, T3, Fact B as existence statements). `P` is a
condition on states that the chosen steps keep. For a quadratic program it should say all of this:
the point is feasible and lies on the face of its working set; the rows of `W` and `T` are linearly
independent; and a held blocker is active at the point and independent of them. Without the last two
parts `Enabled` can be false (for dependent rows see `dependent_rows_not_enabled`).
`P := fun _ => True` asks for the moves everywhere. At a state with `P` and the invariant: if it is
not stationary, a MOVE to a minimizer or to a blocker exists; if rule C calls for a departure, a
merged departure exists; and each of these, ADD, THAW-APPEND and APPEND can be made so that the new
state has `P`.

For a quadratic program with fixed sides `QpData.enabled_of_licq` in `TermQpReach` proves this for
`P := QpData.Good`, which says all of the above, if the objective is bounded below on the feasible
set, at every feasible point all rows at a side together with the frozen rows are independent, and
every temporary is strictly between its sides. The directions are chosen in that proof; they are not
those of the method. Without independent active rows it can fail (`fan_stuck`), because `thaw` and
`del` say in addition that the departure has positive length (T3). All say that a blocker is
independent of the working set (Fact B), as a count: a new label, and room for it. -/
structure Enabled (P : MState ι V → Prop) : Prop where
  move : ∀ σ : MState ι V, M.Inv σ → P σ → σ.blk = none → ¬ M.done σ →
    ∃ x', M.q x' ≤ M.q σ.x ∧ ((M.done { σ with x := x' } ∧ P { σ with x := x' }) ∨
      ∃ a, a ∉ σ.W ∪ σ.T ∧ (σ.W ∪ σ.T).card + 1 ≤ M.n ∧ P { σ with x := x', blk := some a })
  add : ∀ σ : MState ι V, M.Inv σ → P σ → ∀ a, σ.blk = some a →
    ∃ car' : Bool, (car' = true → σ.car = true) ∧
      P { σ with W := insert a σ.W, blk := none, car := car' }
  thawAppend : ∀ σ : MState ι V, M.Inv σ → P σ → σ.blk = none → σ.car = false → M.done σ →
    ∀ j ∈ σ.T, M.thawAppOk σ j → P { σ with T := σ.T.erase j }
  append : ∀ σ : MState ι V, M.Inv σ → P σ → σ.blk = none → σ.car = true → M.done σ →
    P { σ with car := false }
  thaw : ∀ σ : MState ι V, M.Inv σ → P σ → σ.blk = none → σ.car = false → M.done σ →
    (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) → ∀ j ∈ σ.T, M.thawOk σ j →
    ∃ (x' : V) (car' : Bool) (blk' : Option ι), M.q x' < M.q σ.x ∧
      (∀ a, blk' = some a → a ∉ σ.W ∪ σ.T.erase j ∧ (σ.W ∪ σ.T.erase j).card + 1 ≤ M.n) ∧
      P ⟨σ.W, σ.T.erase j, x', car', blk'⟩
  del : ∀ σ : MState ι V, M.Inv σ → P σ → σ.blk = none → σ.car = false → M.done σ →
    (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) → (∀ i ∈ σ.T, ¬ M.thawOk σ i) → ∀ j ∈ σ.W, M.delOk σ j →
    ∃ (x' : V) (car' : Bool) (blk' : Option ι), M.q x' < M.q σ.x ∧
      (∀ a, blk' = some a → a ∉ σ.W.erase j ∪ σ.T ∧ (σ.W.erase j ∪ σ.T).card + 1 ≤ M.n) ∧
      P ⟨σ.W.erase j, σ.T, x', car', blk'⟩

/-- Under enabledness on the states with `P`, a non-terminal state with `P` that satisfies the
invariant has a step (rule C has no gap), and the step can be chosen to keep `P`. -/
theorem progress {P : MState ι V → Prop} (hE : M.Enabled P) {σ : MState ι V} (hI : M.Inv σ)
    (hP : P σ) (ht : ¬ M.Terminal σ) : ∃ σ', M.Step σ σ' ∧ P σ' := by
  rcases hb : σ.blk with _ | a
  · by_cases hd : M.done σ
    · cases hc : σ.car
      · by_cases hta : ∃ j ∈ σ.T, M.thawAppOk σ j
        · obtain ⟨j, hj, hok⟩ := hta
          exact ⟨_, Step.thawAppend hb hc hd hj hok, hE.thawAppend σ hI hP hb hc hd j hj hok⟩
        push Not at hta
        by_cases hth : ∃ j ∈ σ.T, M.thawOk σ j
        · obtain ⟨j, hj, hok⟩ := hth
          obtain ⟨x', car', blk', hq, hblk, hP'⟩ := hE.thaw σ hI hP hb hc hd hta j hj hok
          exact ⟨_, Step.thawMove hb hc hd hta hj hok hq hblk, hP'⟩
        push Not at hth
        by_cases hdl : ∃ j ∈ σ.W, M.delOk σ j
        · obtain ⟨j, hj, hok⟩ := hdl
          obtain ⟨x', car', blk', hq, hblk, hP'⟩ := hE.del σ hI hP hb hc hd hta hth j hj hok
          exact ⟨_, Step.deleteMove hb hc hd hta hth hj hok hq hblk, hP'⟩
        push Not at hdl
        exact absurd ⟨hb, hc, hd, hta, hth, hdl⟩ ht
      · exact ⟨_, Step.append hb hc hd, hE.append σ hI hP hb hc hd⟩
    · obtain ⟨x', hq, ⟨hmin, hP'⟩ | ⟨a, ha, hk, hP'⟩⟩ := hE.move σ hI hP hb hd
      · exact ⟨_, Step.moveMin hb hd hq hmin, hP'⟩
      · exact ⟨_, Step.moveBlk hb hd hq ha hk, hP'⟩
  · obtain ⟨car', hc, hP'⟩ := hE.add σ hI hP a hb
    exact ⟨_, Step.add hb hc, hP'⟩

/-- **TERM-ND-r5, the statement about runs** (T-R2 r5 §4 "Statement"): under enabledness on the
states with `P`, from every state with `P` that satisfies the invariant some finite run of the
machine leads to a terminal state with `P` — stationary on `R` in P with no THAW-APPEND, THAW or
DELETE candidate (rule C negated). No step leaves such a state (`terminal_no_step`). Proved.
Instances for two quadratic programs: `TermRep.Witness.lineQP_reaches`,
`TermRep.Witness.model_reaches`. -/
theorem reaches_terminal {P : MState ι V → Prop} (hE : M.Enabled P) (σ₀ : MState ι V)
    (h₀ : M.Inv σ₀) (hP : P σ₀) :
    ∃ σ, Relation.ReflTransGen M.Step σ₀ σ ∧ M.Terminal σ ∧ P σ := by
  have hwf : WellFounded (InvImage Lex5 M.mu) := InvImage.wf _ lex5_wf
  induction σ₀ using hwf.induction with
  | _ σ ih =>
    by_cases ht : M.Terminal σ
    · exact ⟨σ, Relation.ReflTransGen.refl, ht, hP⟩
    · obtain ⟨σ', hs, hP'⟩ := progress hE h₀ hP ht
      obtain ⟨τ, hr, hτ⟩ := ih σ' (step_measure_lt hs h₀) (step_inv hs h₀) hP'
      exact ⟨τ, Relation.ReflTransGen.head hs hr, hτ⟩

/-! ### An instance with runs of every length -/

/-- One label, points `0, 1, 2, …`, objective `max(m − x, 0)`; every state is stationary, and the
label may be deleted while `x < m`. An abstract model, not a quadratic program: a DEGENERATE
consistency instance. NOT exercised: a state that is not stationary, a MOVE other than DELETE-MOVE,
a temporary, a carried direction. -/
noncomputable def stairs (m : ℕ) : TermModel Unit ℕ where
  n := 1
  q x := ((m - x : ℕ) : ℝ)
  Sig := (Finset.range (m + 1)).image Nat.cast
  done _ := True
  thawAppOk _ _ := False
  thawOk _ _ := False
  delOk σ _ := σ.x < m
  factC _ _ _ _ := Finset.mem_image_of_mem _ (Finset.mem_range.mpr (by omega))

/-- A rule that stops: ADD a held blocker; else, with the label working and `x < m`, DELETE-MOVE to
`x + 1`, where the label blocks again; else stop. -/
def stairsRule (m : ℕ) (σ : MState Unit ℕ) : Option (MState Unit ℕ) :=
  match σ.blk with
  | some a => some ⟨insert a σ.W, σ.T, σ.x, false, none⟩
  | none =>
    if σ.T = ∅ ∧ σ.car = false ∧ σ.W = {()} ∧ σ.x < m then some ⟨∅, ∅, σ.x + 1, false, some ()⟩
    else none

/-- The run of `stairsRule` from `x = 0` with the label working. -/
def stairsRun (k : ℕ) : MState Unit ℕ :=
  if k % 2 = 0 then ⟨{()}, ∅, k / 2, false, none⟩ else ⟨∅, ∅, k / 2 + 1, false, some ()⟩

/-- **The hypotheses can be met.** All choices of `stairsRule` are steps, its run from `x = 0` has
exactly `2m` steps, and it stops at a terminal state. For `m ≥ 3` this run is at least as long as
the window of `run_window` (`B + 1 = 6` here). A degenerate instance, see `stairs`. -/
theorem stairs_rule_run (m : ℕ) :
    (∀ σ, (stairs m).Inv σ → ∀ σ', stairsRule m σ = some σ' → (stairs m).Step σ σ') ∧
    (stairs m).IsRunTo stairsRun (2 * m) ∧
    (∀ k < 2 * m, stairsRule m (stairsRun k) = some (stairsRun (k + 1))) ∧
    stairsRule m (stairsRun (2 * m)) = none ∧ (stairs m).Terminal (stairsRun (2 * m)) := by
  have hrule : ∀ σ, (stairs m).Inv σ → ∀ σ', stairsRule m σ = some σ' →
      (stairs m).Step σ σ' := by
    rintro ⟨W, T, x, car, blk⟩ _ σ' h
    rcases blk with _ | a
    · simp only [stairsRule, Option.ite_none_right_eq_some, Option.some.injEq] at h
      obtain ⟨⟨rfl, rfl, rfl, hx⟩, rfl⟩ := h
      have := Step.deleteMove (M := stairs m) (σ := ⟨{()}, ∅, x, false, none⟩) (j := ())
        (x' := x + 1) (car' := false) (blk' := some ()) rfl rfl trivial (by simp) (by simp)
        (by simp) hx (Nat.cast_lt.mpr (show m - (x + 1) < m - x by omega))
        (by simp [stairs])
      simpa using this
    · simp only [stairsRule, Option.some.injEq] at h
      subst h
      exact Step.add (M := stairs m) (σ := ⟨W, T, x, car, some a⟩) (car' := false) rfl (by simp)
  have hrun : ∀ k < 2 * m, stairsRule m (stairsRun k) = some (stairsRun (k + 1)) := by
    intro k hk
    by_cases h : k % 2 = 0
    · have h1 : (k + 1) % 2 ≠ 0 := by omega
      have h2 : (k + 1) / 2 = k / 2 := by omega
      have h3 : k / 2 < m := by omega
      simp [stairsRule, stairsRun, h, h1, h2, h3]
    · have h1 : (k + 1) % 2 = 0 := by omega
      have h2 : (k + 1) / 2 = k / 2 + 1 := by omega
      simp [stairsRule, stairsRun, h, h1, h2]
  have h0 : (stairs m).Inv (stairsRun 0) := by simp [Inv, stairsRun, stairs]
  have hinv : ∀ k ≤ 2 * m, (stairs m).Inv (stairsRun k) := by
    intro k
    induction k with
    | zero => exact fun _ => h0
    | succ k ih => exact fun h => step_inv (hrule _ (ih (by omega)) _ (hrun k h)) (ih (by omega))
  refine ⟨hrule, ⟨h0, fun k hk => hrule _ (hinv k hk.le) _ (hrun k hk)⟩, hrun, ?_, ?_⟩
  · simp [stairsRule, stairsRun]
  · simp [Terminal, stairsRun, stairs]

/-- `stairs` is enabled at all states. A DEGENERATE consistency instance: no state of `stairs` is
non-stationary, so `move` asks for nothing. -/
theorem stairs_enabled (m : ℕ) : (stairs m).Enabled fun _ => True where
  move _ _ _ _ h := absurd trivial h
  add _ _ _ _ _ := ⟨false, by simp, trivial⟩
  thawAppend _ _ _ _ _ _ _ _ _ := trivial
  append _ _ _ _ _ _ := trivial
  thaw _ _ _ _ _ _ _ _ _ h := h.elim
  del σ _ _ _ _ _ _ _ _ _ h := by
    have h : σ.x < m := h
    exact ⟨σ.x + 1, false, none, Nat.cast_lt.mpr (by omega), by simp, trivial⟩

end TermModel

/-! ### Fact C for a quadratic objective -/

section FactC

open Matrix

variable {ι κ : Type*} [Fintype κ]

/-- `x` lies on the face `{x : aᵢᵀx = bᵢ, i ∈ J}` and the gradient `Hx + g` vanishes on the
directions of the face. -/
def FaceStationary (H : Matrix κ κ ℝ) (g : κ → ℝ) (a : ι → κ → ℝ) (b : ι → ℝ) (J : Finset ι)
    (x : κ → ℝ) : Prop :=
  (∀ i ∈ J, a i ⬝ᵥ x = b i) ∧ ∀ d, (∀ i ∈ J, a i ⬝ᵥ d = 0) → qGrad H g x ⬝ᵥ d = 0

/-- **A quadratic is constant on the stationary points of a face.** `H` is symmetric; nothing is
assumed about its sign or about the rank of the rows. -/
theorem qModel_eq_of_faceStationary {H : Matrix κ κ ℝ} (hH : H.IsSymm) {g : κ → ℝ}
    {a : ι → κ → ℝ} {b : ι → ℝ} {J : Finset ι} {x y : κ → ℝ} (hx : FaceStationary H g a b J x)
    (hy : FaceStationary H g a b J y) : qModel H g x = qModel H g y := by
  have hd : ∀ i ∈ J, a i ⬝ᵥ (y - x) = 0 := fun i hi => by
    rw [dotProduct_sub, hx.1 i hi, hy.1 i hi, sub_self]
  have h1 := lemmaD_identity H hH g x (y - x) 1
  have h2 := lemmaD_identity H hH g y (y - x) (-1)
  rw [hx.2 _ hd, one_smul, add_sub_cancel] at h1
  rw [hy.2 _ hd, neg_one_smul, neg_sub, add_sub_cancel] at h2
  linarith

/-- **Finitely many stationary values.** With finitely many rows and right-hand sides from a finite
set `S` (one vector if nothing is shifted; several if an ADD may choose among finitely many shifts),
the values of the quadratic at the stationary points of all faces form a finite set. The stationary
points themselves may be infinite in number.

`qpTermModel` uses this set as its `Sig`. The finiteness of `S` cannot be dropped
(`stationary_values_infinite`). -/
theorem stationary_values_finite [Finite ι] {H : Matrix κ κ ℝ} (hH : H.IsSymm) (g : κ → ℝ)
    (a : ι → κ → ℝ) {S : Set (ι → ℝ)} (hS : S.Finite) :
    {v | ∃ b ∈ S, ∃ J x, FaceStationary H g a b J x ∧ qModel H g x = v}.Finite := by
  refine (hS.biUnion fun b _ => Set.finite_iUnion fun J : Finset ι => Set.Subsingleton.finite
    (s := {v | ∃ x, FaceStationary H g a b J x ∧ qModel H g x = v}) ?_).subset ?_
  · rintro _ ⟨x, hx, rfl⟩ _ ⟨y, hy, rfl⟩
    exact qModel_eq_of_faceStationary hH hx hy
  · rintro v ⟨b, hb, J, x, h⟩
    exact Set.mem_biUnion hb (Set.mem_iUnion.mpr ⟨J, x, h⟩)

/-- **The finiteness of the set of right-hand sides cannot be dropped.** One variable, objective
`-x`, one row `x ≤ s` that is working, and every shift `s` in `(0, δ]` allowed: the stationary
values are infinitely many. Not a run, and it does not say that a run can go on for ever. Class:
RULE-LEVEL (about the shifts that a rule may allow, in exact arithmetic; no code path). -/
theorem stationary_values_infinite {δ : ℝ} (hδ : 0 < δ) :
    {v | ∃ s ∈ Set.Ioc 0 δ, ∃ x, FaceStationary (0 : Matrix (Fin 1) (Fin 1) ℝ) (fun _ => -1)
      (fun _ : Unit => fun _ => 1) (fun _ => s) Finset.univ x ∧
      qModel (0 : Matrix (Fin 1) (Fin 1) ℝ) (fun _ => -1) x = v}.Infinite := by
  refine ((Set.Ioc_infinite hδ).image (f := fun s : ℝ => -s) neg_injective.injOn).mono ?_
  rintro _ ⟨s, hs, rfl⟩
  refine ⟨s, hs, fun _ => s, ⟨by simp [dotProduct], fun d hd => ?_⟩, by simp [qModel, dotProduct]⟩
  have := hd () (Finset.mem_univ _)
  simp [dotProduct] at this
  simp [qGrad, dotProduct, this]

variable [DecidableEq ι] [Finite ι]

/-- **The model of a quadratic program, with Fact C proved.** The objective is `½xᵀHx + gᵀx` with
symmetric `H` of any sign; the labels are finitely many rows `aᵢ`, a temporary being a row that
fixes one variable or one row activity (a frozen slack) at its frozen value; bounds are rows too;
`S` is the finite set of right-hand sides that the epoch may use; `n` is the number of variables. In
state P, `done` is DEFINED as: for some right-hand side in `S`, the point is stationary on the face
of `W ∪ T`. So `no_infinite_run` and the windows hold for this model with no assumption about
stationary points. The sense of a row (`≤` or `≥`) and feasibility are not modelled.

Left open: the meaning of `done` in K (`doneK`) and the three candidate predicates are arbitrary
parameters. Facts A, B and T3 are still conditions in `Step`. `TermQpTest` and `TermQp` prove that
the test the method makes in state P means this `done`, for a right-hand side that belongs to `S`,
in the states of the method, with `S` made of the sides and the frozen values, if the sides are
fixed during the epoch and the ratio test is exact. If no
right-hand side fits (`S` empty, say), no state in P is `done`; `S` must contain those that the
epoch uses. -/
noncomputable def qpTermModel {H : Matrix κ κ ℝ} (hH : H.IsSymm) (g : κ → ℝ) (a : ι → κ → ℝ)
    {S : Set (ι → ℝ)} (hS : S.Finite) (doneK : MState ι (κ → ℝ) → Prop)
    (thawAppOk thawOk delOk : MState ι (κ → ℝ) → ι → Prop) : TermModel ι (κ → ℝ) where
  n := Fintype.card κ
  q := qModel H g
  Sig := (stationary_values_finite hH g a hS).toFinset
  done σ := if σ.car then doneK σ else ∃ b ∈ S, FaceStationary H g a b (σ.W ∪ σ.T) σ.x
  thawAppOk := thawAppOk
  thawOk := thawOk
  delOk := delOk
  factC σ hc _ h := by
    simp only [hc, Bool.false_eq_true, ↓reduceIte] at h
    obtain ⟨b, hb, h⟩ := h
    exact (Set.Finite.mem_toFinset _).2 ⟨b, hb, _, _, h, rfl⟩

/-- **Why `Enabled` needs independent rows.** Minimize `½x² + x` over `x ≥ 0`, `y ≥ 0`, with the
second row given twice, as `y ≥ 0` and `2y ≥ 0`. The condition `P` says: feasible, on the face of
the working set, a held blocker is active at the point. At `(1, 0)` with both copies working, the
point is not stationary, no stationary point of the face is feasible, and the count
`|W ∪ T| ≤ n = 2` has no room for the blocker `x ≥ 0`. Not a run. Class: LOGICAL COUNTERMODEL (the
method keeps the working rows independent, on paper, so it does not reach this state; what is
refuted is the condition `P` without independence). -/
theorem dependent_rows_not_enabled (doneK : MState (Fin 3) (Fin 2 → ℝ) → Prop)
    (o₁ o₂ o₃ : MState (Fin 3) (Fin 2 → ℝ) → Fin 3 → Prop) :
    let a : Fin 3 → Fin 2 → ℝ := ![![0, 1], ![0, 2], ![1, 0]]
    ¬ (qpTermModel (H := !![1, 0; 0, 0]) (by ext i j; fin_cases i <;> fin_cases j <;> rfl) ![1, 0] a
        (Set.finite_singleton 0) doneK o₁ o₂ o₃).Enabled fun σ =>
      (∀ i, 0 ≤ a i ⬝ᵥ σ.x) ∧ (∀ i ∈ σ.W ∪ σ.T, a i ⬝ᵥ σ.x = 0) ∧
        ∀ i, σ.blk = some i → a i ⬝ᵥ σ.x = 0 := by
  intro a h
  have hc : (({0, 1} : Finset (Fin 3)) ∪ ∅).card = 2 := by decide
  have key : ∀ (b : Fin 3 → ℝ) (x : Fin 2 → ℝ),
      FaceStationary !![1, 0; 0, 0] ![1, 0] a b ({0, 1} ∪ ∅) x → x 0 = -1 := by
    intro b x hx
    have := hx.2 ![1, 0] (by simp [a])
    simp [qGrad, dotProduct, Fin.sum_univ_two] at this
    linarith
  obtain ⟨x, -, ⟨hd, hP⟩ | ⟨i, -, hk, -⟩⟩ := h.move ⟨{0, 1}, ∅, ![1, 0], false, none⟩
    ⟨by simp [qpTermModel], by simp⟩
    ⟨by simp [a, Fin.forall_fin_succ], by simp [a], by simp⟩ rfl (by
      simp only [qpTermModel, Bool.false_eq_true, ↓reduceIte]
      rintro ⟨b, -, hb⟩
      have := key b _ hb
      norm_num at this)
  · simp only [qpTermModel, Bool.false_eq_true, ↓reduceIte] at hd
    obtain ⟨b, -, hb⟩ := hd
    have h1 := key b x hb
    have h2 := hP.1 2
    simp [a, dotProduct, Fin.sum_univ_two] at h2
    linarith
  · change (({0, 1} : Finset (Fin 3)) ∪ ∅).card + 1 ≤ 2 at hk
    omega

end FactC

end QpKernelProofs
