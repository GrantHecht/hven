import Mathlib

/-!
# A subproblem that comes up again

The code is `AskedSubproblems` (`src/sqp/asked_subproblems.cpp`) with
`SqpSolverImpl::repeats_asked_subproblem` and `remember_unjudged_subproblem`
(`src/sqp/sqp_solver.cpp`). The driver keeps a list of the subproblems whose step was not judged.
One that is on the list is asked once more, with nothing kept from earlier ones; the next one that
is on the list ends the solve. The list is emptied by a judged step, after a restoration that hands
a point back (`enter_restoration`), and at the end of the full-step mode after a warm start.

* `asks_le`: with `N` possible subproblems at most `N + 1` that are compared are asked between two
  emptyings of the list. So a run in which the list is not emptied any more ends, or it has
  infinitely many majors that are not compared.
* `second_repeat_ends`: after one repetition no subproblem on the list is asked.
* `clears_do_not_bound`: RULE-LEVEL. With an emptying between them, such as a judged step, the same
  two subproblems can be asked for ever. A step that is judged and refused leaves `x` where it is,
  and then only the shrinking region ends the solve, or a limit: see `stays_for_ever_as_coded` in
  `SqpRules.lean` for a run in which the region stays too.

**Gaps.** A subproblem here is everything that the key holds: the point, the multipliers, the
region, the limits, the start and the options of the call. The problem data themselves are compared
by a 64-bit checksum in the code; two that differ and have the same key and checksum would be taken
for one, which can end a solve early (`kStalled`) and gives no wrong word. Not compared in the code,
and not counted here: a retry after a failed subproblem, the check at an optimal end, a major that a
test in the user's units refused, and every major with another QP engine than the default. Before
the solve ends, the prices are fitted once for each `x`; a solve that goes on from that is a new run
here. `N` is finite because the numbers are doubles; it is no useful bound. -/

namespace GlobalizationProofs.SqpAskedSubproblems

variable {Q : Type*} [DecidableEq Q]

/-- The list as a set, and whether a subproblem was already asked afresh (`ask_afresh`). -/
structure State (Q : Type*) where
  asked : Finset Q
  afresh : Bool

/-- `clear`: the list after each emptying. -/
def State.empty : State Q := ⟨∅, false⟩

/-- A major that is compared asks `q` and leaves it unjudged: `q` is new, or it is the first
repetition. No step is possible for a second one: the solve ends. -/
inductive Ask (q : Q) : State Q → State Q → Prop
  | new {s : State Q} (h : q ∉ s.asked) : Ask q s ⟨insert q s.asked, s.afresh⟩
  | again {s : State Q} (h : q ∈ s.asked) (h' : s.afresh = false) : Ask q s ⟨s.asked, true⟩

/-- `n` such majors one after the other. -/
inductive Asks : ℕ → State Q → State Q → Prop
  | nil {s : State Q} : Asks 0 s s
  | cons {n : ℕ} {q : Q} {s t u : State Q} (h : Asks n s t) (g : Ask q t u) : Asks (n + 1) s u

theorem asks_count {n : ℕ} {s t : State Q} (h : Asks n s t) :
    n + s.asked.card + (if s.afresh then 1 else 0) =
      t.asked.card + if t.afresh then 1 else 0 := by
  induction h with
  | nil => simp
  | @cons n q s t u _ g ih =>
    cases g with
    | new h => simp only [Finset.card_insert_of_notMem h]; omega
    | again h h' => simp only [h', Bool.false_eq_true, ite_false, ite_true] at ih ⊢; omega

/-- **Between two emptyings of the list** at most `N + 1` subproblems that are compared are asked.
-/
theorem asks_le [Fintype Q] {n : ℕ} {t : State Q} (h : Asks n State.empty t) :
    n ≤ Fintype.card Q + 1 := by
  have h1 := asks_count h
  have h2 := t.asked.card_le_univ
  simp only [State.empty, Finset.card_empty, Bool.false_eq_true, ite_false] at h1
  split_ifs at h1 <;> omega

/-- After a repetition no subproblem on the list is asked. -/
theorem second_repeat_ends {q : Q} {s : State Q} (h : q ∈ s.asked) (h' : s.afresh = true) :
    ¬∃ t, Ask q s t := by
  rintro ⟨t, g⟩
  cases g with
  | new h1 => exact h1 h
  | again _ h1 => rw [h'] at h1; exact Bool.noConfusion h1

/-- The list never loses a subproblem but by being emptied. -/
theorem asked_mono {n : ℕ} {s t : State Q} (h : Asks n s t) : s.asked ⊆ t.asked := by
  induction h with
  | nil => exact subset_rfl
  | cons _ g ih =>
    cases g with
    | new _ => exact ih.trans (Finset.subset_insert _ _)
    | again _ _ => exact ih

/-- RULE-LEVEL: with an emptying after each pair, two subproblems are asked for ever. -/
theorem clears_do_not_bound : ∃ (q : ℕ → Bool) (s : ℕ → State Bool),
    ∀ i, Ask (q i) (s i) (s (i + 1)) ∨ s (i + 1) = State.empty := by
  refine ⟨fun i => decide (i % 3 = 1), fun i => if i % 3 = 0 then ⟨∅, false⟩ else
    if i % 3 = 1 then ⟨{false}, false⟩ else ⟨{true, false}, false⟩, fun i => ?_⟩
  have h : i % 3 = 0 ∨ i % 3 = 1 ∨ i % 3 = 2 := by omega
  rcases h with h | h | h
  · have h' : (i + 1) % 3 = 1 := by omega
    left
    simp only [h, h', ite_true, one_ne_zero, ite_false, zero_ne_one, decide_false]
    exact .new (by simp)
  · have h' : (i + 1) % 3 = 2 := by omega
    left
    simp only [h, h', ite_true, one_ne_zero, ite_false, decide_true, OfNat.ofNat_ne_zero,
      OfNat.ofNat_ne_one]
    exact .new (by simp)
  · have h' : (i + 1) % 3 = 0 := by omega
    right
    simp only [h', ite_true, State.empty]

end GlobalizationProofs.SqpAskedSubproblems
