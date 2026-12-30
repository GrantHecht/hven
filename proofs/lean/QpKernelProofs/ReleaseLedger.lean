import Mathlib

/-!
# The ledger of releases: a phase releases finitely many labels

The code is `ReleaseLedger` (`src/qp/kernel/release_ledger.cpp`). Each phase of the active-set
kernel keeps one. A release that is read writes a line: the place (working sides and held labels),
the label, and the value that the phase lowers. The same line is not used again unless the value is
lower now, but for one time after a reset that moved `x`. After a milestone, a release at a value
below that of the last milestone, `F = kFreeReleases` releases are not read.

* `releases_le`: with `K` pairs of place and label and values in a finite set `D`, a solve that
  begins its ledger again `c` times (`clear`) and drops its milestone `d` times
  (`drop_milestone`) makes at most `(c + 1) * 2 * |K| * |D| + (d + 1) * F * |D|` releases,
  whatever the order of the choices and whatever happens between them.
* `no_infinite_run`: so there is no infinite run of releases.
* `lower_values`: what the comparison of the enclosures gives. So `D` can be read as the set of the
  lower ends, which are doubles, or as the set of the exact values at which labels are released.
* `renewing_loops`: LOGICAL COUNTERMODEL. A line has to keep its value when its one repeat is used.
  With the present, higher value in its place the rule allows a circle.
* `run_exists`: the hypotheses can hold together.

The model allows more than the code: the one repeat is always there and not only after a reset, a
release may become a milestone without a real step between, and a refusal does not end the
milestones.

**Gaps.** The statement is about releases and not about iterations, and the bound is far too large
to say anything about the time of a solve. The code asks `refuses` before it writes; a release that
is written against the ledger (`LedgerCounters::unpaid`) is not in the model. A line that is used
again in the same iteration is counted once here: the rounds of one iteration have their own bound
(`rounds_of_an_iteration`). A full ledger refuses nothing, and then only the iteration limit ends a
circle. The code clears a ledger at most twice in a solve (the second chance and the lift of the
bars) and drops the milestone of phase 1 at most three times (each of three events happens once at
most); that is read from the code and enters as `c` and `d`. Two places with the same 128-bit key
are one place here as there. That the enclosure holds the value is a hypothesis of `lower_values`;
values that are not finite are never lower.
-/

namespace QpKernelProofs.ReleaseLedger

open Finset

variable {K : Type*} [Fintype K] [DecidableEq K]

/-- `line k`: the value on the line of `k`, and whether its repeat is used up. `mile`: the value of
the last milestone. `free`: releases that are not read any more. -/
structure State (K : Type*) where
  line : K → Option (ℝ × Bool)
  mile : Option ℝ
  free : ℕ

/-- `ReleaseLedger::lower` for a line, a new line included. -/
def Below (v : ℝ) (o : Option ℝ) : Prop := ∀ w ∈ o, v < w

/-- `take_milestone`: what a read release at the value `v` does with the milestone. -/
inductive Mile (F : ℕ) (v : ℝ) (s : State K) (l : K → Option (ℝ × Bool)) : State K → Prop
  | stays : Mile F v s l ⟨l, s.mile, 0⟩
  | taken (h : Below v s.mile) : Mile F v s l ⟨l, some v, F⟩

/-- One event: a release that is not read, one that writes its line, one that uses the repeat of its
line, a cleared ledger, a dropped milestone. The first number counts releases, the second clears,
the third drops. -/
inductive Step (F : ℕ) (D : Finset ℝ) : ℕ × ℕ × ℕ → State K → State K → Prop
  | pass {s : State K} {f : ℕ} (h : s.free = f + 1) :
      Step F D (1, 0, 0) s ⟨s.line, s.mile, f⟩
  | write {s t : State K} (k : K) {v : ℝ} (hv : v ∈ D) (h0 : s.free = 0)
      (h : Below v ((s.line k).map Prod.fst))
      (ht : Mile F v s (Function.update s.line k (some (v, false))) t) : Step F D (1, 0, 0) s t
  | again {s t : State K} (k : K) {v w : ℝ} (hv : v ∈ D) (h0 : s.free = 0)
      (h : s.line k = some (w, false))
      (ht : Mile F v s (Function.update s.line k (some (w, true))) t) : Step F D (1, 0, 0) s t
  | clear {s : State K} : Step F D (0, 1, 0) s ⟨fun _ => none, s.mile, 0⟩
  | drop {s : State K} : Step F D (0, 0, 1) s ⟨s.line, none, 0⟩

/-- A run with its numbers of releases, clears and drops. -/
inductive Run (F : ℕ) (D : Finset ℝ) : ℕ × ℕ × ℕ → State K → State K → Prop
  | nil {s : State K} : Run F D (0, 0, 0) s s
  | cons {m n : ℕ × ℕ × ℕ} {s t u : State K} (h : Run F D m s t) (g : Step F D n t u) :
      Run F D (m + n) s u

/-- The numbers of `D` below `v`. -/
noncomputable def under (D : Finset ℝ) (v : ℝ) : ℕ := (D.filter (· < v)).card

theorem under_le (D : Finset ℝ) (v : ℝ) : under D v ≤ D.card := card_filter_le _ _

theorem under_lt_card {D : Finset ℝ} {v : ℝ} (h : v ∈ D) : under D v < D.card :=
  card_lt_card (filter_ssubset.2 ⟨v, h, lt_irrefl v⟩)

theorem under_lt {D : Finset ℝ} {v w : ℝ} (h : v ∈ D) (hv : v < w) : under D v < under D w := by
  refine card_lt_card ((ssubset_iff_of_subset fun a ha => ?_).2
    ⟨v, mem_filter.2 ⟨h, hv⟩, fun h' => lt_irrefl v (mem_filter.1 h').2⟩)
  rw [mem_filter] at ha ⊢
  exact ⟨ha.1, ha.2.trans hv⟩

/-- How often a line can still be used. -/
noncomputable def lineLeft (D : Finset ℝ) : Option (ℝ × Bool) → ℕ
  | none => 2 * D.card
  | some (v, used) => 2 * under D v + if used then 0 else 1

/-- How many milestones can still be taken. -/
noncomputable def mileLeft (D : Finset ℝ) : Option ℝ → ℕ
  | none => D.card
  | some v => under D v

/-- How many releases can still be made without a clear or a drop. -/
noncomputable def left (F : ℕ) (D : Finset ℝ) (s : State K) : ℕ :=
  ∑ k, lineLeft D (s.line k) + F * mileLeft D s.mile + s.free

theorem lineLeft_le (D : Finset ℝ) (o : Option (ℝ × Bool)) : lineLeft D o ≤ 2 * D.card + 1 := by
  cases o with
  | none => simp [lineLeft]
  | some p =>
    obtain ⟨v, used⟩ := p
    have := under_le D v
    simp only [lineLeft]
    split_ifs <;> omega

omit [Fintype K] [DecidableEq K] in
theorem mileLeft_le (D : Finset ℝ) (o : Option ℝ) : mileLeft D o ≤ D.card := by
  cases o with
  | none => exact le_rfl
  | some v => exact under_le D v

theorem line_write {D : Finset ℝ} {v : ℝ} {o : Option (ℝ × Bool)} (hv : v ∈ D)
    (h : Below v (o.map Prod.fst)) : lineLeft D (some (v, false)) + 1 ≤ lineLeft D o := by
  cases o with
  | none =>
    have := under_lt_card hv
    simp only [lineLeft, Bool.false_eq_true, ite_false]
    omega
  | some p =>
    have := under_lt hv (h p.1 rfl)
    simp only [lineLeft, Bool.false_eq_true, ite_false]
    omega

theorem mile_taken {D : Finset ℝ} {v : ℝ} {o : Option ℝ} (hv : v ∈ D) (h : Below v o) :
    mileLeft D (some v) + 1 ≤ mileLeft D o := by
  cases o with
  | none => exact under_lt_card hv
  | some w => exact under_lt hv (h w rfl)

theorem sum_update (D : Finset ℝ) (l : K → Option (ℝ × Bool)) (k : K) (o : Option (ℝ × Bool))
    (h : lineLeft D o + 1 ≤ lineLeft D (l k)) :
    ∑ i, lineLeft D (Function.update l k o i) + 1 ≤ ∑ i, lineLeft D (l i) := by
  rw [← add_sum_erase univ _ (mem_univ k), ← add_sum_erase univ (fun i => lineLeft D (l i))
    (mem_univ k), Function.update_self]
  have : ∑ i ∈ univ.erase k, lineLeft D (Function.update l k o i) =
      ∑ i ∈ univ.erase k, lineLeft D (l i) :=
    sum_congr rfl fun i hi => by rw [Function.update_of_ne (ne_of_mem_erase hi)]
  rw [this]
  omega

omit [DecidableEq K] in
/-- A read release uses up at least one. -/
theorem mile_left {F : ℕ} {D : Finset ℝ} {v : ℝ} {s t : State K} {l : K → Option (ℝ × Bool)}
    (hv : v ∈ D) (h0 : s.free = 0)
    (hl : ∑ i, lineLeft D (l i) + 1 ≤ ∑ i, lineLeft D (s.line i)) (ht : Mile F v s l t) :
    1 + left F D t ≤ left F D s := by
  cases ht with
  | stays => simp only [left, h0]; omega
  | taken h =>
    have h1 := Nat.mul_le_mul_left F (mile_taken hv h)
    rw [Nat.mul_add, Nat.mul_one] at h1
    simp only [left, h0]
    omega

theorem step_left {F : ℕ} {D : Finset ℝ} {n : ℕ × ℕ × ℕ} {s t : State K} (h : Step F D n s t) :
    n.1 + left F D t ≤
      left F D s + n.2.1 * (2 * Fintype.card K * D.card) + n.2.2 * (F * D.card) := by
  cases h with
  | pass h => simp only [left, h]; omega
  | write k hv h0 h ht =>
    have := mile_left hv h0 (sum_update D s.line k _ (line_write hv h)) ht
    simpa using this
  | @again _ _ k v w hv h0 h ht =>
    have h1 : lineLeft D (some (w, true)) + 1 ≤ lineLeft D (s.line k) := by
      rw [h]; simp [lineLeft]
    have := mile_left hv h0 (sum_update D s.line k _ h1) ht
    simpa using this
  | clear =>
    have h1 : ∑ _i : K, lineLeft D none = 2 * Fintype.card K * D.card := by
      simp only [lineLeft, sum_const, card_univ, smul_eq_mul]; ring
    simp only [left, h1]
    omega
  | drop =>
    simp only [left, mileLeft]
    omega

theorem run_left {F : ℕ} {D : Finset ℝ} {n : ℕ × ℕ × ℕ} {s t : State K} (h : Run F D n s t) :
    n.1 + left F D t ≤
      left F D s + n.2.1 * (2 * Fintype.card K * D.card) + n.2.2 * (F * D.card) := by
  induction h with
  | nil => simp
  | @cons m n s t u _ g ih =>
    have := step_left g
    simp only [Prod.fst_add, Prod.snd_add, add_mul]
    omega

/-- The ledger at the start of a solve. -/
def empty : State K := ⟨fun _ => none, none, 0⟩

/-- **The releases of a solve are bounded in number.** -/
theorem releases_le {F : ℕ} {D : Finset ℝ} {r c d : ℕ} {t : State K}
    (h : Run F D (r, c, d) empty t) :
    r ≤ (c + 1) * (2 * Fintype.card K * D.card) + (d + 1) * (F * D.card) := by
  have h1 := run_left h
  have h2 : left F D (empty : State K) = 2 * Fintype.card K * D.card + F * D.card := by
    simp only [left, empty, lineLeft, mileLeft, sum_const, card_univ, smul_eq_mul]; ring
  rw [h2] at h1
  simp only [add_mul, one_mul] at h1 ⊢
  omega

/-- There is no infinite run of releases. -/
theorem no_infinite_run {F : ℕ} {D : Finset ℝ} :
    ¬∃ s : ℕ → State K, ∀ i, Step F D (1, 0, 0) (s i) (s (i + 1)) := by
  rintro ⟨s, hs⟩
  have h : ∀ i, i + left F D (s i) ≤ left F D (s 0) := by
    intro i
    induction i with
    | zero => simp
    | succ i ih =>
      have := step_left (hs i)
      simp only [zero_mul, add_zero] at this
      omega
  have := h (left F D (s 0) + 1)
  omega

/-- **What the comparison gives.** `hi' < lo` for two enclosures: both the lower ends and the exact
values fall. A tie, an overlap and an infinite end are not lower. -/
theorem lower_values {lo lo' hi' v v' : ℝ} (h1 : lo ≤ v) (h2 : lo' ≤ v') (h3 : v' ≤ hi')
    (h : hi' < lo) : lo' < lo ∧ v' < v := ⟨by linarith, by linarith⟩

/-- The variant in which a line takes the present value when its repeat is used. -/
inductive Renewing : ℝ × Bool → ℝ × Bool → Prop
  | write {v w : ℝ} {u : Bool} (h : v < w) : Renewing (w, u) (v, false)
  | again {v w : ℝ} : Renewing (w, false) (v, true)

/-- LOGICAL COUNTERMODEL: that variant, which is not in the code, goes round between 0 and 1. -/
theorem renewing_loops : ∃ s : ℕ → ℝ × Bool, (∀ i, Renewing (s i) (s (i + 1))) ∧
    ∀ i, s (i + 2) = s i := by
  refine ⟨fun i => if i % 2 = 0 then (0, false) else (1, true), fun i => ?_, fun i => ?_⟩
  · rcases Nat.mod_two_eq_zero_or_one i with h | h
    · have h' : (i + 1) % 2 = 1 := by omega
      simp only [h, h', ite_true, one_ne_zero, ite_false]
      exact .again
    · have h' : (i + 1) % 2 = 0 := by omega
      simp only [h, h', ite_true, one_ne_zero, ite_false]
      exact .write one_pos
  · simp

/-- A run with a milestone, a release that is not read, a line that is written and one that is used
again. -/
theorem run_exists : ∃ t : State Unit, Run 1 {0, 1} (4, 0, 0) empty t := by
  have h1 : Step 1 {0, 1} (1, 0, 0) (empty : State Unit)
      ⟨Function.update (fun _ => none) () (some (1, false)), some 1, 1⟩ :=
    .write () (by simp) rfl (by simp [Below, empty]) (.taken (by simp [Below, empty]))
  have h2 := Step.pass (F := 1) (D := {0, 1})
    (s := (⟨Function.update (fun _ => none) () (some (1, false)), some 1, 1⟩ : State Unit)) rfl
  have h3 : Step 1 {0, 1} (1, 0, 0)
      (⟨Function.update (fun _ => none) () (some (1, false)), some 1, 0⟩ : State Unit) _ :=
    .write () (v := 0) (by simp) rfl (by simp [Below]) .stays
  have h4 : Step 1 {0, 1} (1, 0, 0) (⟨Function.update (Function.update (fun _ => none) ()
      (some (1, false))) () (some (0, false)), some 1, 0⟩ : State Unit) _ :=
    .again () (v := 1) (w := 0) (by simp) rfl (by simp) .stays
  exact ⟨_, (((Run.nil.cons h1).cons h2).cons h3).cons h4⟩

end QpKernelProofs.ReleaseLedger
