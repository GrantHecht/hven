import QpKernelProofs.PhaseOneArith

/-!
# Resets of the working tolerance and re-entries to phase 1

A counter machine for the reset rule of the expanding working tolerance.
`k` counts minor iterations since the last reset; `K` is the length of the current expanding
sequence. Trigger (a) fires at the start of an iteration with `k = K`, and lengthens the next
sequence by 10. Trigger (b) fires at a tentative termination, at most twice per solve. A nontrivial
reset moves the point; if the feasibility test at the endpoint of the move fails, phase 1 is
re-entered. No other event re-enters phase 1. A move can also be abandoned because a basis repair
happens inside it: a trigger-(a) move is then run again on the repaired basis, a trigger-(b) move is
not.

Not modelled: the move itself, the point, the shifts, which phase the run is in, the switch that turns
the skipping of blockers off after it caused a re-entry, and exits with a status (they end the run). The machine allows more runs than the solver has: it does not force
trigger (a) when `k = K`, and repairs are unlimited. Every bound below therefore holds without a
count of repairs.
-/

namespace QpKernelProofs

namespace ResetModel

/-- How a started reset move ends: committed; its endpoint fails the feasibility test and phase 1 is
re-entered; or abandoned because of a repair inside the move. -/
inductive MoveEnd
  | commit | reenter | discard
  deriving DecidableEq

/-- The counters. `resetsA`: completed trigger-(a) resets, trivial ones included. `usesB`: spent
uses of trigger (b). `movesB`: trigger-(b) moves started. `reentries`: re-entries to phase 1. -/
structure St where
  k : ℕ
  K : ℕ
  minors : ℕ
  resetsA : ℕ
  usesB : ℕ
  movesB : ℕ
  reentries : ℕ
  repairs : ℕ

/-- Start of a solve. -/
def init : St := ⟨0, 5, 0, 0, 0, 0, 0, 0⟩

/-- `1` exactly at a re-entry. -/
def re (o : MoveEnd) : ℕ := if o = .reenter then 1 else 0

/-- The transitions, for a cap `M` on minor iterations.

`spend o`: whether a trigger-(b) move that ends as `o` spends one of the two uses. The rule is
`always`: a use is spent when the move STARTS, whatever `o` is.

`raise o`: whether a completed trigger-(a) move that ends as `o` lengthens the next sequence. The
rule is `always`: `K` rises by 10 when the reset COMPLETES, a re-entry to phase 1 included. An
abandoned move has not completed, so it leaves `k` and `K` alone, `k = K` is still true, and the
move is run again. `K` is never lowered.

The other values of the two parameters serve only the countermodels. -/
inductive Step (M : ℕ) (spend raise : MoveEnd → Bool) : St → St → Prop
  /-- A counted minor iteration advances `k` once. -/
  | minor {s : St} : s.minors < M →
      Step M spend raise s { s with k := s.k + 1, minors := s.minors + 1 }
  /-- Trigger (a), no shift to remove. A move of length zero is `moveA` with outcome `commit`. -/
  | trivialA {s : St} : s.k = s.K →
      Step M spend raise s { s with k := 0, K := s.K + 10, resetsA := s.resetsA + 1 }
  /-- Trigger (a), a move that completes. -/
  | moveA {s : St} {o : MoveEnd} : s.k = s.K → o ≠ .discard →
      Step M spend raise s { s with
        k := 0, K := s.K + (if raise o then 10 else 0), resetsA := s.resetsA + 1,
        reentries := s.reentries + re o }
  /-- Trigger (a), a move abandoned by a repair: `k = K` still holds, so the move is run again. -/
  | discardA {s : St} : s.k = s.K → Step M spend raise s { s with repairs := s.repairs + 1 }
  /-- Trigger (b), a move that completes, one of length zero included: `k` restarts, `K` is
  unchanged. Only trigger (a) raises `K`. -/
  | moveB {s : St} {o : MoveEnd} : s.usesB < 2 → o ≠ .discard →
      Step M spend raise s { s with
        k := 0, usesB := s.usesB + (if spend o then 1 else 0), movesB := s.movesB + 1,
        reentries := s.reentries + re o }
  /-- Trigger (b), a move abandoned by a repair: the tentative verdict is discarded, the move is not
  run again. -/
  | discardB {s : St} : s.usesB < 2 →
      Step M spend raise s { s with
        usesB := s.usesB + (if spend .discard then 1 else 0), movesB := s.movesB + 1,
        repairs := s.repairs + 1 }
  /-- A repair anywhere else. -/
  | repair {s : St} : Step M spend raise s { s with repairs := s.repairs + 1 }

/-- The rule for both parameters: every outcome counts. -/
def always : MoveEnd → Bool := fun _ => true

/-- Reachable from the start of a solve. -/
def Reach (M : ℕ) (spend raise : MoveEnd → Bool) (s : St) : Prop :=
  Relation.ReflTransGen (Step M spend raise) init s

variable {M : ℕ} {spend raise : MoveEnd → Bool} {s : St}

/-- The invariant. It needs that a trigger-(b) move ending in a re-entry spends a use, and that
every completed trigger-(a) move raises `K`. -/
theorem invariant (hsp : spend .reenter = true) (hr : ∀ o, o ≠ .discard → raise o = true)
    (h : Reach M spend raise s) :
    s.K = 5 + 10 * s.resetsA ∧ 5 * s.resetsA ^ 2 + s.k ≤ s.minors ∧ s.minors ≤ M ∧
      s.usesB ≤ 2 ∧ s.reentries ≤ s.usesB + s.resetsA := by
  induction h with
  | refl => simp [init]
  | tail _ hs ih =>
    obtain ⟨h1, h2, h3, h4, h5⟩ := ih
    cases hs with
    | minor h => exact ⟨h1, by simp only; omega, h, h4, h5⟩
    | trivialA h =>
      refine ⟨by simp only; omega, ?_, h3, h4, by simp only; omega⟩
      simp only; nlinarith
    | @moveA o h ho =>
      refine ⟨by simp only [hr o ho, ite_true]; omega, ?_, h3, h4, ?_⟩
      · simp only; nlinarith
      · simp only [re]; split_ifs <;> omega
    | discardA h => exact ⟨h1, h2, h3, h4, h5⟩
    | @moveB o h ho =>
      refine ⟨h1, by simp only; omega, h3, ?_, ?_⟩
      · simp only; split_ifs <;> omega
      · cases o
        · simp only [re, reduceCtorEq, ite_false]; omega
        · simp only [re, hsp, ite_true]; omega
        · exact absurd rfl ho
    | discardB h =>
      refine ⟨h1, h2, h3, ?_, by simp only; omega⟩
      simp only; split_ifs <;> omega
    | repair => exact ⟨h1, h2, h3, h4, h5⟩

/-- What the re-entry bound needs of the two parameters: a trigger-(b) move that ends in a re-entry
spends a use, and every completed trigger-(a) move raises `K`. It does NOT need an abandoned move to
spend a use. -/
theorem reentry_bound_of_spend (hsp : spend .reenter = true)
    (hr : ∀ o, o ≠ .discard → raise o = true) (h : Reach M spend raise s) :
    s.reentries ≤ 2 + s.resetsA ∧ (s.resetsA : ℝ) ≤ √((M : ℝ) / 5) := by
  obtain ⟨_, h2, h3, h4, h5⟩ := invariant hsp hr h
  refine ⟨by omega, reset_arith ?_⟩
  rw [sum_reset_gaps]
  have : 5 * s.resetsA ^ 2 ≤ M := by omega
  exact_mod_cast this

/-- **Re-entries to phase 1**: at most two through trigger (b), plus the completed trigger-(a)
resets, which number at most `√(M/5)`. No count of repairs appears. -/
theorem reentry_bound (h : Reach M always always s) :
    s.reentries ≤ 2 + s.resetsA ∧ (s.resetsA : ℝ) ≤ √((M : ℝ) / 5) :=
  reentry_bound_of_spend rfl (fun _ _ => rfl) h

/-- The bound as one number. -/
theorem reentry_bound_floor (h : Reach M always always s) :
    s.reentries ≤ 2 + ⌊√((M : ℝ) / 5)⌋₊ := by
  obtain ⟨h1, h2⟩ := reentry_bound h
  exact h1.trans (Nat.add_le_add_left (Nat.le_floor h2) 2)

/-- **What spending a use at the START buys**: at most two trigger-(b) moves are started, abandoned
ones included. -/
theorem movesB_le (h : Reach M always always s) : s.movesB ≤ 2 := by
  have key : s.movesB = s.usesB := by
    induction h with
    | refl => rfl
    | tail _ hs ih => cases hs <;> simp_all [always]
  rw [key]
  exact (invariant rfl (fun _ _ => rfl) h).2.2.2.1

/-- If an abandoned move spends nothing, any number of trigger-(b) moves can start. A RULE-LEVEL
counterexample: it shows what spending a use at the start of a move is for. -/
theorem movesB_unbounded (hsp : spend .discard = false) (n : ℕ) :
    ∃ s, Reach M spend raise s ∧ s.movesB = n ∧ s.usesB = 0 := by
  induction n with
  | zero => exact ⟨init, .refl, rfl, rfl⟩
  | succ n ih =>
    obtain ⟨s, h, h1, h2⟩ := ih
    exact ⟨_, h.tail (.discardB (by omega)), by simp [h1], by simp [h2, hsp]⟩

/-- If a move ending in a re-entry spends nothing, re-entries are unlimited, without a single minor
iteration. A RULE-LEVEL counterexample to the re-entry bound without that rule. -/
theorem reentries_unbounded (hsp : spend .reenter = false) (n : ℕ) :
    ∃ s, Reach M spend raise s ∧ s.reentries = n ∧ s.usesB = 0 ∧ s.minors = 0 := by
  induction n with
  | zero => exact ⟨init, .refl, rfl, rfl, rfl⟩
  | succ n ih =>
    obtain ⟨s, h, h1, h2, h3⟩ := ih
    exact ⟨_, h.tail (.moveB (o := .reenter) (by omega) (by simp)), by simp [h1, re],
      by simp [h2, hsp], h3⟩

/-- If a trigger-(a) move that ends in a re-entry does not raise `K`, then `n` re-entries fit in
`5n` minor iterations, all through trigger (a). The RULE-LEVEL run behind
`bound_fails_without_raise`. -/
theorem reentries_without_raise (hr : raise .reenter = false) (n : ℕ) :
    ∃ s, Reach (5 * n) spend raise s ∧ s.reentries = n ∧ s.usesB = 0 := by
  have key : ∀ j ≤ n, ∃ s, Reach (5 * n) spend raise s ∧ s.k = 0 ∧ s.K = 5 ∧ s.minors = 5 * j ∧
      s.reentries = j ∧ s.usesB = 0 := by
    intro j
    induction j with
    | zero => exact fun _ => ⟨init, .refl, rfl, rfl, rfl, rfl, rfl⟩
    | succ j ih =>
      intro hj
      obtain ⟨s, h, h1, h2, h3, h4, h5⟩ := ih (by omega)
      have minors : ∀ i ≤ 5, Reach (5 * n) spend raise { s with k := i, minors := 5 * j + i } := by
        intro i
        induction i with
        | zero =>
          intro _
          have e : { s with k := 0, minors := 5 * j + 0 } = s := by cases s; simp_all
          rw [e]; exact h
        | succ i ih => exact fun hi => (ih (by omega)).tail (.minor (by simp only; omega))
      exact ⟨_, (minors 5 le_rfl).tail (.moveA (o := .reenter) h2.symm (by simp)), rfl,
        by simp [h2, hr], by simp only; omega, by simp [h4, re], h5⟩
  obtain ⟨s, h, _, _, _, h4, h5⟩ := key n le_rfl
  exact ⟨s, h, h4, h5⟩

/-- **`K` must rise at a re-entry too**: otherwise the bound fails for every budget `M = 5n`, `n ≥
5` (first at `M = 25`: five re-entries against a bound of four). RULE-LEVEL counterexample. -/
theorem bound_fails_without_raise (hr : raise .reenter = false) {n : ℕ} (hn : 5 ≤ n) :
    ∃ s, Reach (5 * n) spend raise s ∧ 2 + ⌊√(((5 * n : ℕ) : ℝ) / 5)⌋₊ < s.reentries := by
  obtain ⟨s, h, h1, _⟩ := reentries_without_raise (spend := spend) hr n
  refine ⟨s, h, ?_⟩
  have e : ((5 * n : ℕ) : ℝ) / 5 = (n : ℝ) := by push_cast; ring
  rw [h1, e, Real.nat_floor_real_sqrt_eq_nat_sqrt]
  have : Nat.sqrt n < n - 2 := by
    rw [Nat.sqrt_lt]
    obtain ⟨m, rfl⟩ : ∃ m, n = m + 5 := ⟨n - 5, by omega⟩
    rw [show m + 5 - 2 = m + 3 by omega]
    nlinarith
  omega

/-- The bound is attained at `M = 5`: five minor iterations, a trigger-(a) reset that re-enters,
then two trigger-(b) moves that re-enter, for `3 = 2 + √(5/5)`. -/
theorem bound_attained : ∃ s, Reach 5 always always s ∧ s.reentries = 3 ∧ s.resetsA = 1 := by
  refine ⟨_, ((((((((Relation.ReflTransGen.refl.tail (.minor ?_)).tail (.minor ?_)).tail
    (.minor ?_)).tail (.minor ?_)).tail (.minor ?_)).tail
    (.moveA (o := .reenter) ?_ (by simp))).tail
    (.moveB (o := .reenter) ?_ (by simp))).tail
    (.moveB (o := .reenter) ?_ (by simp))), ?_, ?_⟩ <;> simp [init, re, always]

end ResetModel

end QpKernelProofs
