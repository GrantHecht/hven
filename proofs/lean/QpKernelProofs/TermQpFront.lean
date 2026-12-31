import QpKernelProofs.TermQpPhaseOne

/-!
# The least-label rule with an order that changes when a stall begins

Exact arithmetic, the setting of `TermQpRepeat` and `TermQpPhaseOne`. There the order of the labels
is fixed during an epoch. Here it may be a different one at every index; it only has to stay the
same within a stall.

* `QpData.budget_repeat_rank_iter`: every run that follows the repeat rule is finite, with an order
  for each index that does not change from an index in a stall to the next one, unless the point or
  the epoch changes. `P1.phase1_finite_iter`: the same for a stay in phase 1.
* `moveFront`: a set of labels is moved to the front of the order; inside the set and outside it the
  order is kept. To move one label to the end is to move all others to the front
  (`moveFront_erase`).
* `FrontRule`: when a stall begins, a set of labels is moved to the front; within the stall the
  order stays. `FrontRule.finite`, `FrontRule.finite_phase1`: a run with this rule is finite.
  `moveFront_last`: labels that come last and are not moved still come last.

The rule is meant for the labels that left or entered the working set since the point last changed,
so that a stall works on the labels of the cycle first. The proofs do not use which labels are
moved: the set is arbitrary, and labels that were put at the end earlier may be moved or not.

The stalls of a method may be longer than those of the repeat rule. In phase 1 pricing a superbasic
label is a change of the epoch here, but a method may keep its list and its stall. This is covered:
the theorems ask only that the method is in a stall whenever the repeat rule is.

The limits are those of the two modules above; in particular, that a budget exists is a hypothesis.
Nothing is said about the number of steps, which is the reason for moving labels to the front, and
no example shows that the order has to stay the same within a stall.
-/

namespace QpKernelProofs

open TermModel

namespace QpLink

section Order

variable {ι : Type*} [Fintype ι] [DecidableEq ι]

/-- The labels of `S` are moved to the front of the order `rk`. -/
def moveFront (S : Finset ι) (rk : ι → ℕ) (i : ι) : ℕ :=
  if i ∈ S then rk i else rk i + ∑ j, rk j + 1

variable {S : Finset ι} {rk : ι → ℕ} {i j : ι}

theorem moveFront_lt (hi : i ∈ S) (hj : j ∉ S) : moveFront S rk i < moveFront S rk j := by
  have := Finset.single_le_sum (f := rk) (fun _ _ => Nat.zero_le _) (Finset.mem_univ i)
  simp only [moveFront, hi, hj, ite_true, ite_false]
  omega

/-- Inside the moved set, and outside it, the order is kept. -/
theorem moveFront_lt_iff (h : i ∈ S ↔ j ∈ S) :
    moveFront S rk i < moveFront S rk j ↔ rk i < rk j := by
  by_cases hi : i ∈ S
  · simp [moveFront, hi, h.mp hi]
  · have hj : j ∉ S := fun hj => hi (h.mpr hj)
    simp [moveFront, hi, hj]

theorem moveFront_injective (h : Function.Injective rk) : Function.Injective (moveFront S rk) := by
  intro i j hij
  by_cases hS : i ∈ S ↔ j ∈ S
  · refine h (le_antisymm (not_lt.mp fun h' => ?_) (not_lt.mp fun h' => ?_))
    · exact absurd hij ((moveFront_lt_iff hS.symm).mpr h').ne'
    · exact absurd hij ((moveFront_lt_iff hS).mpr h').ne
  · by_cases hi : i ∈ S
    · exact absurd hij (moveFront_lt hi fun hj => hS (iff_of_true hi hj)).ne
    · have hj : j ∈ S := by_contra fun hj => hS (iff_of_false hi hj)
      exact absurd hij (moveFront_lt hj hi).ne'

/-- One label is moved to the end by moving all others to the front. -/
theorem moveFront_erase {r : ι} (h : i ≠ r) :
    moveFront (Finset.univ.erase r) rk i < moveFront (Finset.univ.erase r) rk r :=
  moveFront_lt (by simp [h]) (by simp)

/-- Labels that come last and are not moved still come last. -/
theorem moveFront_last {L : Finset ι} (hL : ∀ i ∉ L, ∀ j ∈ L, rk i < rk j) (hS : Disjoint S L) :
    ∀ i ∉ L, ∀ j ∈ L, moveFront S rk i < moveFront S rk j := by
  intro i hi j hj
  have hjS : j ∉ S := fun h => Finset.disjoint_left.mp hS h hj
  by_cases hiS : i ∈ S
  · exact moveFront_lt hiS hjS
  · exact (moveFront_lt_iff (iff_of_false hiS hjS)).mpr (hL i hi j hj)

end Order

section Rule

variable {ι V : Type*}

/-- A stall lasts until the point or the budget changes. -/
theorem InStall.succ {K : Type*} {f : ℕ → MState ι V} {β : ℕ → ℕ} {key : ℕ → K} {k : ℕ}
    (h : InStall f β key k) (hq : Quiet f β k) : InStall f β key (k + 1) := by
  obtain ⟨i, j, h1, h2, h3, h4, h5, h6⟩ := h
  refine ⟨i, j, h1, by omega, h3, h4, h5, fun l hl hl' => ?_⟩
  rcases Nat.lt_succ_iff_lt_or_eq.mp hl' with h | rfl
  · exact h6 l hl h
  · exact hq

variable [Fintype ι] [DecidableEq ι] (f : ℕ → MState ι V) (β : ℕ → ℕ)

/-- **The front rule.** `On k` says that a stall is on at index `k`; `rk k` is the order at `k`. If
the step at `k` keeps the point and the budget, the order changes only if a stall begins at `k + 1`;
then the labels of the set `Mv (k + 1)` are moved to the front. If the point or the budget changes,
the new order is arbitrary: the old one, or one with a label moved to the end. For every run, every
`On` and every `Mv` there are orders with these properties: they are built step by step (an
argument, not a theorem). -/
structure FrontRule (On : ℕ → Prop) (Mv : ℕ → Finset ι) (rk : ℕ → ι → ℕ) : Prop where
  init : Function.Injective (rk 0)
  change : ∀ k, ¬ Quiet f β k → Function.Injective (rk (k + 1))
  start : ∀ k, Quiet f β k → ¬ On k → On (k + 1) → rk (k + 1) = moveFront (Mv (k + 1)) (rk k)
  keep : ∀ k, Quiet f β k → (On k ∨ ¬ On (k + 1)) → rk (k + 1) = rk k

variable {f β}

theorem FrontRule.injective {On : ℕ → Prop} {Mv : ℕ → Finset ι} {rk : ℕ → ι → ℕ}
    (h : FrontRule f β On Mv rk) (k : ℕ) : Function.Injective (rk k) := by
  induction k with
  | zero => exact h.init
  | succ k ih =>
    by_cases hq : Quiet f β k
    · by_cases hk : On k ∨ ¬ On (k + 1)
      · rw [h.keep k hq hk]; exact ih
      · push Not at hk
        rw [h.start k hq hk.1 hk.2]; exact moveFront_injective ih
    · exact h.change k hq

end Rule

section Runs

variable {κ ι E K : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι]

/-- **The repeat rule with an order for each index.** As `budget_repeat_rank`, but the order `rk k`
belongs to the index. It is the same at `k` and at `k + 1` if `k` is in a stall and the step at `k`
keeps the point and the budget; then `k + 1` is in the same stall (`InStall.succ`). Otherwise it may
change in any way, also within an epoch. -/
theorem QpData.budget_repeat_rank_iter [Finite K] (D : E → QpData κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : ℕ → ι → ℕ)
    (hrk : ∀ k, Function.Injective (rk k)) (X : E → Set ι) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (key : ℕ → K) (hc : ∀ k, InStall f β key k → Quiet f β k → rk (k + 1) = rk k)
    (hr : ∀ k, InStall f β key k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk k) (X (ep k)) (f k) (f (k + 1))) : False := by
  -- from some index on the run rests and is in one stall
  obtain ⟨M, hM⟩ : ∃ M, ∀ k ≥ M, InStall f β key k ∧ Quiet f β k := by
    by_contra hno
    refine budget_trigger D app (fun _ => rk 0) (fun _ => hrk 0) X ep β f hI hs (fun _ => False)
      (fun N hq hd => ?_) fun _ h => h.elim
    obtain ⟨M, hM⟩ := repeatNow_eventually key hq hd
    exact absurd ⟨N + M, fun k hk => ⟨(hM k (by omega)).inStall, hq k (by omega)⟩⟩ hno
  have hconst : ∀ k ≥ M, rk k = rk M := fun k hk => by
    induction k, hk using Nat.le_induction with
    | base => rfl
    | succ k hk ih => rw [hc k (hM k hk).1 (hM k hk).2, ih]
  refine budget_rank D app (fun _ => rk M) (fun _ => hrk M) X ep β f hI hs ⟨M, fun k hk _ _ => ?_⟩
  rw [← hconst k hk]
  exact hr k (hM k hk).1 (hM k hk).2

/-- **A run that follows the front rule is finite.** The stalls `On` of the method contain those of
the repeat rule (`hOn`); they may begin earlier and end later. -/
theorem FrontRule.finite [Finite K] (D : E → QpData κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (X : E → Set ι) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (key : ℕ → K) {On : ℕ → Prop} {Mv : ℕ → Finset ι} {rk : ℕ → ι → ℕ}
    (h : FrontRule f β On Mv rk) (hOn : ∀ k, InStall f β key k → On k)
    (hr : ∀ k, On k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk k) (X (ep k)) (f k) (f (k + 1))) : False :=
  QpData.budget_repeat_rank_iter D app rk h.injective X ep β f hI hs key
    (fun k hk hq => h.keep k hq (Or.inl (hOn k hk))) fun k hk hq => hr k (hOn k hk) hq

namespace P1

/-- The budget of a stay in phase 1: `c` other changes left, and the violated and superbasic labels
of the present epoch. -/
def stayBudget (P : E → P1 κ ι) (ep : ℕ → E) (c : ℕ → ℕ) (k : ℕ) : ℕ :=
  c k * (3 * Fintype.card ι + 1) + (P (ep k)).size

omit [Fintype κ] [DecidableEq ι] in
theorem stayBudget_lt (P : E → P1 κ ι) {ep : ℕ → E} {c : ℕ → ℕ} {k : ℕ}
    (h : (c (k + 1) = c k ∧ (P (ep (k + 1))).size < (P (ep k)).size) ∨ c (k + 1) < c k) :
    stayBudget P ep c (k + 1) < stayBudget P ep c k := by
  have h1 := (P (ep (k + 1))).Vu.card_le_univ
  have h2 := (P (ep (k + 1))).Vl.card_le_univ
  have h3 := (P (ep (k + 1))).S.card_le_univ
  simp only [stayBudget]
  rcases h with ⟨h4, h5⟩ | h4
  · rw [h4]; omega
  · have h5 := Nat.mul_le_mul_right (3 * Fintype.card ι + 1) (Nat.succ_le_of_lt h4)
    rw [Nat.succ_mul] at h5
    simp only [size] at *
    omega

/-- **A stay in phase 1 is finite, with an order for each index.** As `phase1_finite`, but the order
only has to stay the same within a stall. The budget is `stayBudget`, the one of `phase1_finite`. -/
theorem phase1_finite_iter [Finite K] (P : E → P1 κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : ℕ → ι → ℕ)
    (hrk : ∀ k, Function.Injective (rk k)) (X : E → Set ι) (ep : ℕ → E) (c : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((P (ep k)).qp.model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ c (k + 1) = c k ∧
        ((P (ep k)).qp.model (app (ep k))).StepZ (f k) (f (k + 1))) ∨
      (c (k + 1) = c k ∧ (P (ep (k + 1))).size < (P (ep k)).size) ∨ c (k + 1) < c k)
    (key : ℕ → K)
    (hc : ∀ k, InStall f (stayBudget P ep c) key k → Quiet f (stayBudget P ep c) k →
      rk (k + 1) = rk k)
    (hr : ∀ k, InStall f (stayBudget P ep c) key k → Quiet f (stayBudget P ep c) k →
      (P (ep k)).qp.LeastRank (app (ep k)) (rk k) (X (ep k)) (f k) (f (k + 1))) : False :=
  QpData.budget_repeat_rank_iter (fun e => (P e).qp) app rk hrk X ep (stayBudget P ep c) f hI
    (fun k => (hs k).imp (fun h => ⟨h.1, by simp only [stayBudget, h.1, h.2.1], h.2.2⟩)
      (stayBudget_lt P)) key hc hr

end P1

/-- **A stay in phase 1 that follows the front rule is finite.** -/
theorem FrontRule.finite_phase1 [Finite K] (P : E → P1 κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (X : E → Set ι) (ep : ℕ → E) (c : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((P (ep k)).qp.model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ c (k + 1) = c k ∧
        ((P (ep k)).qp.model (app (ep k))).StepZ (f k) (f (k + 1))) ∨
      (c (k + 1) = c k ∧ (P (ep (k + 1))).size < (P (ep k)).size) ∨ c (k + 1) < c k)
    (key : ℕ → K) {On : ℕ → Prop} {Mv : ℕ → Finset ι} {rk : ℕ → ι → ℕ}
    (h : FrontRule f (P1.stayBudget P ep c) On Mv rk)
    (hOn : ∀ k, InStall f (P1.stayBudget P ep c) key k → On k)
    (hr : ∀ k, On k → Quiet f (P1.stayBudget P ep c) k →
      (P (ep k)).qp.LeastRank (app (ep k)) (rk k) (X (ep k)) (f k) (f (k + 1))) : False :=
  P1.phase1_finite_iter P app rk h.injective X ep c f hI hs key
    (fun k hk hq => h.keep k hq (Or.inl (hOn k hk))) fun k hk hq => hr k (hOn k hk) hq

end Runs

end QpLink

end QpKernelProofs
