import Mathlib

/-!
# The record of feasible points

A solve that keeps the record does not say "infeasible" once the record shows a point that meets
every row and bound to the tolerance. The record can miss such a point (`record_can_miss`), and a
problem in assembled form has none (Gaps). The code is `FeasiblePointJudge` and
`FeasiblePointWitness` (`src/model/feasible_point.cpp`); `enter_restoration`
(`src/sqp/sqp_solver.cpp`) reads the record before the word (`NoFeasiblePointSeen` in
`SqpRules.lean`). A model shows its two blocks of rows in separate calls. The record keeps for each
block the last point at which the block held, and a point counts when the other block holds at the
same one.

* `record_is_right`: if the record says so, there was a point at which each block was read and held,
  and which lies within the bounds. So a solve never gives up a word for nothing.
* `record_stays`: once such a point is held, it stays held.
* `record_sees`: a point at which both blocks were read and held is seen, if between the two reads
  the block that was read first did not hold at another point. This covers every reading of both
  blocks one after the other, in either order.
* `record_sees_whole`: with one reading of all rows (`FeasiblePointJudge::read`) each such point is
  seen.
* `record_can_miss`: RULE-LEVEL. The condition is needed: the first block read at `x` and at `y`,
  and then the second one at `x`, both holding, is not seen. The class says so ("a point of which
  only one block was read does not count") for a point read by halves; this is one that was read in
  full. The independent reader of 2026-12-30 found no place in the driver that reads the blocks so:
  each reads both, one after the other, at one point.

**Gaps.** The model has two blocks that are both read. In the code a block WITHOUT rows counts as
read and held at every point (`model_.mi() == 0` in `note_e`, `model_.me() == 0` in `note_i`), so
for such a problem one reading of the other block is enough: `record_sees_whole` is then the
statement, and `record_can_miss` does not apply. "Holds" is the comparison of the code on the
computed values: a value that is not a number does not hold, and an inequality row of `-∞` does not
either, so a point with such a row is not seen. Points are compared entry by entry as stored. A
point that is evaluated after the word, or whose rows are never read, is not in the record. A
problem that is given in assembled form shows its rows to no record, and there nothing of this file
applies.
-/

namespace GlobalizationProofs.FeasiblePointRecord

variable {X : Type*} [DecidableEq X]

/-- One reading of a block: which one, where, and whether it held. -/
inductive Reading (X : Type*)
  | eq (x : X) (held : Bool)
  | ineq (x : X) (held : Bool)

/-- `e_at_`, `i_at_` and `held_`. -/
structure Rec (X : Type*) where
  e : Option X := none
  i : Option X := none
  held : Bool := false

/-- `note_e` and `note_i`; `B` is whether a point lies within the bounds. -/
def note (B : X → Bool) (s : Rec X) : Reading X → Rec X
  | .eq x ok => if s.held || !ok then s else
      { s with e := some x, held := decide (s.i = some x) && B x }
  | .ineq x ok => if s.held || !ok then s else
      { s with i := some x, held := decide (s.e = some x) && B x }

/-- The record after the readings, the first one first. -/
def after (B : X → Bool) (l : List (Reading X)) : Rec X := l.foldl (note B) {}

theorem after_append (B : X → Bool) (l l' : List (Reading X)) :
    after B (l ++ l') = l'.foldl (note B) (after B l) := by
  simp [after, List.foldl_append]

/-- What the record holds comes from readings that held. -/
theorem record_inv (B : X → Bool) (l : List (Reading X)) :
    (∀ x, (after B l).e = some x → .eq x true ∈ l) ∧
      (∀ x, (after B l).i = some x → .ineq x true ∈ l) ∧
      ((after B l).held = true → ∃ x, .eq x true ∈ l ∧ .ineq x true ∈ l ∧ B x = true) := by
  induction l using List.reverseRecOn with
  | nil => simp [after]
  | append_singleton l r ih =>
    obtain ⟨h1, h2, h3⟩ := ih
    rw [after_append]
    simp only [List.foldl_cons, List.foldl_nil]
    have weak : ∀ s : Rec X, s = after B l →
        (∀ x, s.e = some x → .eq x true ∈ l ++ [r]) ∧
          (∀ x, s.i = some x → .ineq x true ∈ l ++ [r]) ∧
          (s.held = true → ∃ x, .eq x true ∈ l ++ [r] ∧ .ineq x true ∈ l ++ [r] ∧ B x = true) := by
      rintro s rfl
      refine ⟨fun x h => List.mem_append_left _ (h1 x h),
        fun x h => List.mem_append_left _ (h2 x h), fun h => ?_⟩
      obtain ⟨x, a, b, c⟩ := h3 h
      exact ⟨x, List.mem_append_left _ a, List.mem_append_left _ b, c⟩
    cases r with
    | eq x ok =>
      by_cases hs : ((after B l).held || !ok) = true
      · simp only [note, hs, ite_true]; exact weak _ rfl
      · have hok : ok = true := by
          cases ok
          · simp at hs
          · rfl
        subst hok
        simp only [note, hs]
        refine ⟨fun y hy => ?_, (weak _ rfl).2.1, fun hh => ?_⟩
        · rw [← Option.some.inj hy]; simp
        · have hh' : (decide ((after B l).i = some x) && B x) = true := hh
          rw [Bool.and_eq_true, decide_eq_true_eq] at hh'
          exact ⟨x, by simp, List.mem_append_left _ (h2 x hh'.1), hh'.2⟩
    | ineq x ok =>
      by_cases hs : ((after B l).held || !ok) = true
      · simp only [note, hs, ite_true]; exact weak _ rfl
      · have hok : ok = true := by
          cases ok
          · simp at hs
          · rfl
        subst hok
        simp only [note, hs]
        refine ⟨(weak _ rfl).1, fun y hy => ?_, fun hh => ?_⟩
        · rw [← Option.some.inj hy]; simp
        · have hh' : (decide ((after B l).e = some x) && B x) = true := hh
          rw [Bool.and_eq_true, decide_eq_true_eq] at hh'
          exact ⟨x, List.mem_append_left _ (h1 x hh'.1), by simp, hh'.2⟩

/-- **The record is right.** -/
theorem record_is_right {B : X → Bool} {l : List (Reading X)} (h : (after B l).held = true) :
    ∃ x, .eq x true ∈ l ∧ .ineq x true ∈ l ∧ B x = true := (record_inv B l).2.2 h

/-- Once held, held. -/
theorem foldl_held {B : X → Bool} {s : Rec X} (h : s.held = true) (l : List (Reading X)) :
    (l.foldl (note B) s).held = true := by
  induction l generalizing s with
  | nil => exact h
  | cons r l ih =>
    refine ih ?_
    cases r <;> simp [note, h]

theorem record_stays {B : X → Bool} {l : List (Reading X)} (h : (after B l).held = true)
    (l' : List (Reading X)) : (after B (l ++ l')).held = true := by
  rw [after_append]; exact foldl_held h l'

/-- Between two readings the first block keeps its point, if it holds at no other one. -/
theorem keeps_e {B : X → Bool} {x : X} {s : Rec X} (hs : s.e = some x) {l : List (Reading X)}
    (hl : ∀ y, .eq y true ∈ l → y = x) : (l.foldl (note B) s).e = some x := by
  induction l generalizing s with
  | nil => exact hs
  | cons r l ih =>
    refine ih ?_ fun y hy => hl y (List.mem_cons_of_mem _ hy)
    cases r with
    | eq y ok =>
      simp only [note]
      split_ifs with h
      · exact hs
      · have hok : ok = true := by
          cases ok
          · simp at h
          · rfl
        subst hok
        simp [hl y (by simp)]
    | ineq y ok =>
      simp only [note]
      split_ifs <;> exact hs

theorem keeps_i {B : X → Bool} {x : X} {s : Rec X} (hs : s.i = some x) {l : List (Reading X)}
    (hl : ∀ y, .ineq y true ∈ l → y = x) : (l.foldl (note B) s).i = some x := by
  induction l generalizing s with
  | nil => exact hs
  | cons r l ih =>
    refine ih ?_ fun y hy => hl y (List.mem_cons_of_mem _ hy)
    cases r with
    | ineq y ok =>
      simp only [note]
      split_ifs with h
      · exact hs
      · have hok : ok = true := by
          cases ok
          · simp at h
          · rfl
        subst hok
        simp [hl y (by simp)]
    | eq y ok =>
      simp only [note]
      split_ifs <;> exact hs

theorem note_held {B : X → Bool} {s : Rec X} (h : s.held = true) (r : Reading X) :
    (note B s r).held = true := by cases r <;> simp [note, h]

/-- The second block is read at the point of the first. -/
theorem note_closes {B : X → Bool} {x : X} (hB : B x = true) {s : Rec X} :
    (s.e = some x → (note B s (.ineq x true)).held = true) ∧
      (s.i = some x → (note B s (.eq x true)).held = true) := by
  constructor <;> intro h <;> by_cases h3 : s.held = true
  · exact note_held h3 _
  · simp [note, h3, h, hB]
  · exact note_held h3 _
  · simp [note, h3, h, hB]

/-- **A point whose blocks were read one after the other, and held, is seen.** `m` are the readings
between the two. -/
theorem record_sees {B : X → Bool} {x : X} (hB : B x = true) (l m k : List (Reading X)) :
    ((∀ y, .eq y true ∈ m → y = x) →
        (after B (l ++ .eq x true :: m ++ .ineq x true :: k)).held = true) ∧
      ((∀ y, .ineq y true ∈ m → y = x) →
        (after B (l ++ .ineq x true :: m ++ .eq x true :: k)).held = true) := by
  constructor <;> intro hm <;>
    rw [after_append, after_append, List.foldl_cons, List.foldl_cons] <;> refine foldl_held ?_ k
  · by_cases h : (after B l).held = true
    · have h1 : (note B (after B l) (.eq x true)).held = true := by simp [note, h]
      exact note_held (foldl_held h1 m) _
    · have h1 : (note B (after B l) (.eq x true)).e = some x := by simp [note, h]
      exact (note_closes hB).1 (keeps_e h1 hm)
  · by_cases h : (after B l).held = true
    · have h1 : (note B (after B l) (.ineq x true)).held = true := by simp [note, h]
      exact note_held (foldl_held h1 m) _
    · have h1 : (note B (after B l) (.ineq x true)).i = some x := by simp [note, h]
      exact (note_closes hB).2 (keeps_i h1 hm)

omit [DecidableEq X] in
/-- One reading of all rows: what is held is that some point read so far holds. -/
theorem record_sees_whole (ok : X → Bool) (l : List X) :
    (l.foldl (fun held x => held || ok x) false) = true ↔ ∃ x ∈ l, ok x = true := by
  have h : ∀ b, (l.foldl (fun held x => held || ok x) b) = true ↔
      b = true ∨ ∃ x ∈ l, ok x = true := by
    induction l with
    | nil => simp
    | cons a l ih => intro b; rw [List.foldl_cons, ih]; simp [or_assoc]
  simpa using h false

/-- RULE-LEVEL. The points are 0 (`x`) and 1 (`y`); both blocks were read at 0 and held, and the
record does not see it. -/
theorem record_can_miss :
    (after (fun _ => true) [.eq (0 : ℕ) true, .eq 1 true, .ineq 0 true]).held = false := by
  decide

end GlobalizationProofs.FeasiblePointRecord
