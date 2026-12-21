import QpKernelProofs.TermNd

/-!
# Termination of the active-set core across basis repairs

UNREVIEWED. Exact arithmetic, abstract states. The machine `TermModel.Step` is one epoch of
the active-set method: a maximal stretch without a basis repair that removes a column. A repair
keeps the point, may drop working rows, may freeze new temporaries, and starts a new epoch whose
model data (the finite set of stationary points, the predicates of the control rule, the dimension)
are derived again. It may raise the epoch's measure arbitrarily.

The repair/re-entry rule: each structural label carries a count of its removals by repair in this
solve; a label may ENTER the basis only while its count is below 2; nothing else changes a count.
The state therefore contains the basic structural labels and the counts, and the bound "at most two
removals per label" is DERIVED (`step_inv_rep`), not assumed.

Not modelled: how a repair chooses the columns, its (finite) inner factorizations, every exit with a
status (such an event ends the run), nontrivial reset moves, phase-1 visits, release moves, and
every effect of rounding. Excluded by hypothesis: a departure of zero length (a departure strictly
decreases `q`); an ADD that gives its row a shift outside a finite set fixed at the epoch's start;
and a working set with infinitely many stationary points, such as a line of minimizers of a singular
convex problem on a face. The theorems speak only of runs that satisfy the exact control rule.
-/

namespace QpKernelProofs

namespace TermRep

variable {ι V κ E : Type*} [DecidableEq ι] [DecidableEq κ]

/-- The state across epochs: the abstract state, the epoch's data index, the basic structural
labels, and the number of times repair has removed each structural label in this solve. -/
structure RState (ι V κ E : Type*) where
  ab : MState ι V
  ep : E
  bas : Finset κ
  cnt : κ → ℕ

/-- Every structural label that enters the basis has been removed by repair fewer than two times.
Leaving the basis by an ordinary exchange is unrestricted and is not counted. -/
def EntryOk (cnt : κ → ℕ) (B B' : Finset κ) : Prop := ∀ l ∈ B', l ∉ B → cnt l < 2

/-- A repair that removes the nonempty set `J` of basic structural labels: the point is kept,
working rows may only be dropped, no direction is carried and no blocker is held, each removed
label's count rises by one, and no structural label enters. The new temporaries are not constrained
beyond the count of working labels: "new temporaries are old ones or newly created ones" restricts
nothing. That no more rows are dropped than columns removed is left out as well, which only allows
more runs. The new epoch `s'.ep` is arbitrary. Only the count of `W ∪ T`, `blk = none`, and the
clauses about `J` are used by the termination proof. -/
structure Repair (M : E → TermModel ι V) (s s' : RState ι V κ E) (J : Finset κ) : Prop where
  removed : J.Nonempty
  basic : J ⊆ s.bas
  point : s'.ab.x = s.ab.x
  rows : s'.ab.W ⊆ s.ab.W
  fits : (s'.ab.W ∪ s'.ab.T).card ≤ (M s'.ep).n
  car : s'.ab.car = false
  blk : s'.ab.blk = none
  bas : s'.bas = s.bas \ J
  cnt : ∀ l, s'.cnt l = s.cnt l + if l ∈ J then 1 else 0

/-- A decreasing step: an abstract step inside the epoch (with whatever basis exchange it needs), or
a repair that removes a column. -/
inductive Step (M : E → TermModel ι V) : RState ι V κ E → RState ι V κ E → Prop
  | abs {s : RState ι V κ E} {a' : MState ι V} {B' : Finset κ} :
      (M s.ep).Step s.ab a' → EntryOk s.cnt s.bas B' → Step M s ⟨a', s.ep, B', s.cnt⟩
  | repair {s s' : RState ι V κ E} {J : Finset κ} : Repair M s s' J → Step M s s'

/-- An identity event: an accepted factorization, a trivial reset, a certified reading, a change of
basis for the same abstract state. Abstract state, epoch and counts are unchanged. -/
structure Ident (s s' : RState ι V κ E) : Prop where
  ab : s'.ab = s.ab
  ep : s'.ep = s.ep
  cnt : s'.cnt = s.cnt
  entry : EntryOk s.cnt s.bas s'.bas

/-- The invariant: the epoch's own invariant, and no basic label has used up its two removals. -/
structure Inv (M : E → TermModel ι V) (s : RState ι V κ E) : Prop where
  core : (M s.ep).Inv s.ab
  open_ : ∀ l ∈ s.bas, s.cnt l < 2
  cap : ∀ l, s.cnt l ≤ 2

variable {M : E → TermModel ι V} {s s' : RState ι V κ E}

/-- The epoch invariant survives a repair whatever the old state was: the count of working labels is
the repair's own guarantee and no blocker is held. -/
theorem repair_core_inv {J : Finset κ} (h : Repair M s s' J) : (M s'.ep).Inv s'.ab :=
  ⟨h.fits, fun a ha => by rw [h.blk] at ha; cases ha⟩

/-- Why a repaired basis satisfies `Repair.fits`: with `n + m` labels in all and `m` basic ones, any
set of nonbasic labels has at most `n` members. -/
theorem card_le_of_basis {L : Type*} [Fintype L] [DecidableEq L] {B N : Finset L} {n m : ℕ}
    (hL : Fintype.card L = n + m) (hB : B.card = m) (hN : Disjoint N B) : N.card ≤ n := by
  have h1 : (N ∪ B).card = N.card + B.card := Finset.card_union_of_disjoint hN
  have h2 := Finset.card_le_univ (N ∪ B)
  omega

/-- The invariant is preserved. The bound "at most two removals" comes out of the entry rule. -/
theorem step_inv_rep (h : Step M s s') (hI : Inv M s) : Inv M s' := by
  cases h with
  | abs hs hB =>
    refine ⟨TermModel.step_inv hs hI.core, fun l hl => ?_, hI.cap⟩
    by_cases hb : l ∈ s.bas
    · exact hI.open_ l hb
    · exact hB l hl hb
  | @repair _ J hr =>
    refine ⟨repair_core_inv hr, fun l hl => ?_, fun l => ?_⟩
    · rw [hr.bas, Finset.mem_sdiff] at hl
      rw [hr.cnt, ite_eq_right hl.2]
      exact hI.open_ l hl.1
    · rw [hr.cnt]
      split_ifs with hj
      · have := hI.open_ l (hr.basic hj); omega
      · exact hI.cap l

theorem ident_inv (h : Ident s s') (hI : Inv M s) : Inv M s' := by
  refine ⟨by rw [h.ab, h.ep]; exact hI.core, fun l hl => ?_, by rw [h.cnt]; exact hI.cap⟩
  rw [h.cnt]
  by_cases hb : l ∈ s.bas
  · exact hI.open_ l hb
  · exact h.entry l hl hb

section Measure

variable [Fintype κ]

/-- Repairs so far, weighted by the number of labels each removed. -/
def total (s : RState ι V κ E) : ℕ := ∑ l, s.cnt l

/-- What is left of the `2·|κ|` removals. -/
def rho (s : RState ι V κ E) : ℕ := 2 * Fintype.card κ - total s

omit [DecidableEq ι] [DecidableEq κ] in
theorem total_le (h : ∀ l, s.cnt l ≤ 2) : total s ≤ 2 * Fintype.card κ := by
  calc total s ≤ ∑ _l : κ, 2 := Finset.sum_le_sum fun l _ => h l
    _ = 2 * Fintype.card κ := by simp [mul_comm]

theorem repair_total {J : Finset κ} (h : Repair M s s' J) : total s' = total s + J.card := by
  simp only [total, h.cnt, Finset.sum_add_distrib]
  simp

/-- The measure across epochs: removals left, then the CURRENT epoch's measure. Nothing relates the
second component before and after a repair. -/
noncomputable def muRep (M : E → TermModel ι V) (s : RState ι V κ E) :
    ℕ × (ℕ × ℕ × ℕ × ℕ × ℕ) :=
  (rho s, (M s.ep).mu s.ab)

/-- Lexicographic order on the measure across epochs. -/
def LexRep : ℕ × (ℕ × ℕ × ℕ × ℕ × ℕ) → ℕ × (ℕ × ℕ × ℕ × ℕ × ℕ) → Prop :=
  Prod.Lex (· < ·) TermModel.Lex5

theorem lexRep_wf : WellFounded LexRep := WellFounded.prod_lex wellFounded_lt TermModel.lex5_wf

/-- **Every step across epochs decreases the measure**: an abstract step keeps the removals left and
decreases the epoch's measure; a repair uses up at least one removal. -/
theorem step_measure_lt_rep (h : Step M s s') (hI : Inv M s) :
    LexRep (muRep M s') (muRep M s) := by
  have hI' := step_inv_rep h hI
  cases h with
  | abs hs _ => exact Prod.Lex.right _ (TermModel.step_measure_lt hs hI.core)
  | repair hr =>
    refine Prod.Lex.left _ _ ?_
    have h1 := repair_total hr
    have h2 := total_le hI'.cap
    have h3 := hr.removed.card_pos
    simp only [rho]
    omega

omit [DecidableEq κ] in
theorem ident_measure (h : Ident s s') : muRep M s' = muRep M s := by
  simp only [muRep, rho, total, h.ab, h.ep, h.cnt]

/-- **No infinite run across epochs**, for ANY family of epoch data: nothing is assumed to relate
one epoch's data to the next. What each epoch must supply is contained in `TermModel`: a FINITE set
of points containing every point at which that epoch's control rule finds the state stationary. The
data may change only at a repair (`data_change_diverges`). -/
theorem no_infinite_run_rep (f : ℕ → RState ι V κ E) (h0 : Inv M (f 0))
    (hf : ∀ k, Step M (f k) (f (k + 1))) : False := by
  have hinv : ∀ k, Inv M (f k) := fun k => by
    induction k with
    | zero => exact h0
    | succ k ih => exact step_inv_rep (hf k) ih
  obtain ⟨k, hk⟩ := (InvImage.wf (muRep M) lexRep_wf).not_rel_apply_succ f
  exact hk (step_measure_lt_rep (hf k) (hinv k))

/-! ### Runs with identity events -/

/-- `N` events, each a decreasing step or an identity event. -/
def IsRun (M : E → TermModel ι V) (f : ℕ → RState ι V κ E) (N : ℕ) : Prop :=
  Inv M (f 0) ∧ ∀ t < N, Step M (f t) (f (t + 1)) ∨ Ident (f t) (f (t + 1))

omit [Fintype κ] in
theorem run_inv {f : ℕ → RState ι V κ E} {N : ℕ} (hf : IsRun M f N) :
    ∀ t ≤ N, Inv M (f t) := by
  intro t
  induction t with
  | zero => exact fun _ => hf.1
  | succ t ih =>
    intro ht
    rcases hf.2 t ht with h | h
    · exact step_inv_rep h (ih (by omega))
    · exact ident_inv h (ih (by omega))

/-- No event is both. -/
theorem not_step_and_ident (hI : Inv M s) (h : Step M s s') : ¬ Ident s s' := fun hi => by
  have h1 := step_measure_lt_rep h hI
  rw [ident_measure hi] at h1
  exact lexRep_wf.irrefl.irrefl _ h1

open Classical in
/-- **Number of epochs**: at most `2·|κ|` repairs in any run, hence at most `2·|κ| + 1` epochs. -/
theorem repairs_le {f : ℕ → RState ι V κ E} {N : ℕ} (hf : IsRun M f N) :
    ((Finset.range N).filter fun t => ∃ J, Repair M (f t) (f (t + 1)) J).card
      ≤ 2 * Fintype.card κ := by
  have key : ∀ t ≤ N,
      ((Finset.range t).filter fun t => ∃ J, Repair M (f t) (f (t + 1)) J).card
        ≤ total (f t) := by
    intro t
    induction t with
    | zero => intro _; simp
    | succ t ih =>
      intro ht
      have ih := ih (by omega)
      rw [Finset.range_add_one, Finset.filter_insert]
      split_ifs with hr
      · obtain ⟨J, hr⟩ := hr
        have h1 := Finset.card_insert_le t
          ((Finset.range t).filter fun t => ∃ J, Repair M (f t) (f (t + 1)) J)
        have h2 := repair_total hr
        have h3 := hr.removed.card_pos
        omega
      · refine ih.trans (le_of_eq ?_)
        rcases hf.2 t ht with h | h
        · generalize f (t + 1) = b at h hr
          cases h with
          | abs _ _ => rfl
          | repair h => exact absurd ⟨_, h⟩ hr
        · simp only [total, h.cnt]
  exact (key N le_rfl).trans (total_le (run_inv hf N le_rfl).cap)

open Classical in
/-- Counting: if every window of `C + 1` positions below `N` contains a marked one, the unmarked
positions number at most `C·(marked + 1)`. -/
theorem unmarked_le (P : ℕ → Prop) (C : ℕ) (N : ℕ)
    (h : ∀ a, a + (C + 1) ≤ N → ∃ t, a ≤ t ∧ t < a + (C + 1) ∧ P t) :
    ((Finset.range N).filter fun t => ¬ P t).card
      ≤ C * (((Finset.range N).filter P).card + 1) := by
  simp only [← Nat.count_eq_card_filter_range]
  induction N using Nat.strong_induction_on with
  | _ N ih =>
    by_cases hN : N ≤ C
    · have h1 := Nat.count_le (p := fun t => ¬ P t) (n := N)
      nlinarith [Nat.zero_le (C * Nat.count P N)]
    · obtain ⟨t, h1, h2, h3⟩ := h (N - (C + 1)) (by omega)
      have ht : t < N := by omega
      have ih := ih t ht fun a ha => h a (by omega)
      obtain ⟨d, rfl⟩ : ∃ d, N = t + (1 + d) := ⟨N - t - 1, by omega⟩
      have e1 : Nat.count (fun t => ¬ P t) (t + (1 + d)) ≤ Nat.count (fun t => ¬ P t) t + d := by
        rw [Nat.count_add, Nat.count_add]
        have := Nat.count_le (p := fun k => ¬ P (t + (1 + k))) (n := d)
        simp only [Nat.count_succ, Nat.count_zero, add_zero, h3, not_true_eq_false, ite_false]
        omega
      have e2 : Nat.count P t + 1 ≤ Nat.count P (t + (1 + d)) := by
        rw [Nat.count_add, Nat.count_add]
        simp only [Nat.count_succ, Nat.count_zero, add_zero, h3, ite_true]
        omega
      have hd : d ≤ C := by omega
      calc _ ≤ C * (Nat.count P t + 1) + C := by omega
        _ = C * (Nat.count P t + 1 + 1) := by ring
        _ ≤ _ := Nat.mul_le_mul_left C (by omega)

open Classical in
/-- **Identity events are bounded by decreasing steps.** The hypothesis: EVERY stretch of
consecutive events without a decreasing step has length at most `C`, the stretch before the first
decreasing step and the one after the last included. "Between two decreasing steps" alone does not
give the bound (`stutter_between_only_fails`). The value of `C` is the caller's. -/
theorem stutter_bound {f : ℕ → RState ι V κ E} {N C : ℕ} (hf : IsRun M f N)
    (hC : ∀ a, a + (C + 1) ≤ N → ∃ t, a ≤ t ∧ t < a + (C + 1) ∧ Step M (f t) (f (t + 1))) :
    ((Finset.range N).filter fun t => Ident (f t) (f (t + 1))).card
      ≤ C * (((Finset.range N).filter fun t => Step M (f t) (f (t + 1))).card + 1) := by
  refine le_trans (Finset.card_le_card fun t ht => ?_)
    (unmarked_le (fun t => Step M (f t) (f (t + 1))) C N hC)
  simp only [Finset.mem_filter, Finset.mem_range] at ht ⊢
  exact ⟨ht.1, fun h => not_step_and_ident (run_inv hf t ht.1.le) h ht.2⟩

/-- **No infinite run with bounded stretches of identity events.** -/
theorem no_infinite_run_ident (f : ℕ → RState ι V κ E) (C : ℕ) (h0 : Inv M (f 0))
    (hf : ∀ t, Step M (f t) (f (t + 1)) ∨ Ident (f t) (f (t + 1)))
    (hC : ∀ a, ∃ t, a ≤ t ∧ t < a + (C + 1) ∧ Step M (f t) (f (t + 1))) : False := by
  classical
  have hinv : ∀ t, Inv M (f t) := fun t => run_inv (N := t) ⟨h0, fun t _ => hf t⟩ t le_rfl
  obtain ⟨t0, hmin⟩ : ∃ t0, ∀ t, ¬ LexRep (muRep M (f t)) (muRep M (f t0)) := by
    obtain ⟨m, ⟨t0, rfl⟩, h⟩ :=
      lexRep_wf.has_min (Set.range fun t => muRep M (f t)) ⟨_, 0, rfl⟩
    exact ⟨t0, fun t => h _ ⟨t, rfl⟩⟩
  have hex : ∃ i, Step M (f (t0 + i)) (f (t0 + i + 1)) := by
    obtain ⟨t, h1, _, h3⟩ := hC t0
    exact ⟨t - t0, by rwa [Nat.add_sub_cancel' h1]⟩
  have heq : ∀ i ≤ Nat.find hex, muRep M (f (t0 + i)) = muRep M (f t0) := by
    intro i
    induction i with
    | zero => intro _; rfl
    | succ i ih =>
      intro hi
      have h1 := Nat.find_min hex (m := i) (by omega)
      rw [← ih (by omega)]
      exact ident_measure ((hf (t0 + i)).resolve_left h1)
  have h := step_measure_lt_rep (Nat.find_spec hex) (hinv _)
  rw [heq _ le_rfl] at h
  exact hmin _ h

end Measure

/-! ### Why the hypotheses are needed (logical countermodels: about the rules, not solver runs) -/

/-- One label, `q(x) = 1/(x + 1)` on the natural numbers (positive and strictly decreasing),
dimension 1, and `e` the only stationary point. `q` does not depend on `e`. -/
noncomputable def lineModel (e : ℕ) : TermModel Unit ℕ where
  n := 1
  q x := 1 / ((x : ℝ) + 1)
  Sig := {e}
  done σ := σ.x = e
  thawAppOk _ _ := False
  thawOk _ _ := False
  delOk _ _ := True
  factC σ _ _ h := by simpa using h

/-- **The epoch's data may not change without a repair, even when `q` is bounded below.** This is a
run of the ABSTRACT machine, not of a QP and not of the solver. The finite set of stationary points
is derived again at each `ADD`. Every step is a step of the current epoch's machine, with all its
guards, from a state that satisfies its invariant; one objective serves all epochs and is bounded
below by 0; and the run is infinite. So a right-hand side that is set DURING an epoch (a row added
with a nonzero shift) is outside the theorem unless the shifts come from a finite set fixed at the
epoch's start.

Satisfied: boundedness below, strict decrease of `q` at every departure, exact decisions of the
control rule, a finite stationary set in each epoch. Not represented: a quadratic objective on a
polyhedron, the geometry that decides which row blocks, and any size or schedule of the shifts. The
decreases of `q` tend to zero here; whether they can do so in a QP with shifted rows is open. -/
theorem data_change_diverges :
    ∃ (e : ℕ → ℕ) (f : ℕ → MState Unit ℕ),
      (∀ k x, 0 ≤ (lineModel (e k)).q x) ∧
      (∀ k, (lineModel (e k)).Inv (f k)) ∧ (∀ k, (lineModel (e k)).Step (f k) (f (k + 1))) ∧
      ∀ k, e (k + 1) ≠ e k → (f k).blk ≠ none ∧ (f (k + 1)).x = (f k).x := by
  refine ⟨fun k => k / 2, fun k => if k % 2 = 0 then ⟨{()}, ∅, k / 2, false, none⟩
      else ⟨∅, ∅, k / 2 + 1, false, some ()⟩, fun k x => ?_, fun k => ?_, fun k => ?_, fun k hk => ?_⟩
  · simp only [lineModel]; positivity
  · by_cases hk : k % 2 = 0 <;> simp [hk, TermModel.Inv, lineModel]
  · by_cases hk : k % 2 = 0
    · have h1 : (k + 1) % 2 ≠ 0 := by omega
      have h2 : (k + 1) / 2 = k / 2 := by omega
      have hq : (lineModel (k / 2)).q (k / 2 + 1) < (lineModel (k / 2)).q (k / 2) := by
        simp only [lineModel]
        exact one_div_lt_one_div_of_lt (by positivity) (by push_cast; linarith)
      have := TermModel.Step.deleteMove (M := lineModel (k / 2))
        (σ := (⟨{()}, ∅, k / 2, false, none⟩ : MState Unit ℕ)) (j := ()) (x' := k / 2 + 1)
        (car' := false) (blk' := some ()) rfl rfl rfl (by simp) (by simp) (by simp) trivial
        hq (by simp [lineModel])
      simpa [hk, h1, h2] using this
    · have h1 : (k + 1) % 2 = 0 := by omega
      have h2 : (k + 1) / 2 = k / 2 + 1 := by omega
      have := TermModel.Step.add (M := lineModel (k / 2))
        (σ := (⟨∅, ∅, k / 2 + 1, false, some ()⟩ : MState Unit ℕ)) (a := ()) (car' := false)
        rfl (by simp)
      simpa [hk, h1, h2] using this
  · have h : k % 2 ≠ 0 := fun h => hk (by show (k + 1) / 2 = k / 2; omega)
    have h1 : (k + 1) % 2 = 0 := by omega
    simp [h, h1]; omega

/-- **Shifts set at ADD give infinitely many faces for ONE working set.** One variable, one row
`x ≤ s` whose shift `s` may be any value in `(0, δ]`: with the row working the face is the single
point `s`. There are infinitely many such points, so no finite set contains them. (With no free
direction left, each is stationary on its face for every objective; that is not in the statement.)
-/
theorem shifted_faces_infinite {δ : ℝ} (hδ : 0 < δ) :
    {x : ℝ | ∃ s ∈ Set.Ioc 0 δ, x = s}.Infinite := by
  have : {x : ℝ | ∃ s ∈ Set.Ioc 0 δ, x = s} = Set.Ioc 0 δ := by ext x; simp
  rw [this]
  exact Set.Ioc_infinite hδ

/-- **The entry bar is needed.** With `Repair` as it is, counts included, but abstract steps whose
new basic labels are NOT barred, there is an infinite run with infinitely many repairs: a repair
removes the only structural column and drops the row, a zero-length move holds the row as blocker,
and ADD puts row and column back. A run of the abstract machine, not of a QP. -/
theorem no_bar_diverges :
    ∃ (M : Unit → TermModel Unit ℕ) (f : ℕ → RState Unit ℕ Unit Unit), Inv M (f 0) ∧
      (∀ k, (∃ J, Repair M (f k) (f (k + 1)) J) ∨
        ((M (f k).ep).Step (f k).ab (f (k + 1)).ab ∧ (f (k + 1)).ep = (f k).ep ∧
          (f (k + 1)).cnt = (f k).cnt)) ∧
      ∀ k, ∃ j, k ≤ j ∧ ∃ J, Repair M (f j) (f (j + 1)) J := by
  let M : TermModel Unit ℕ :=
    { n := 1, q := fun _ => 0, Sig := ∅, done := fun _ => False, thawAppOk := fun _ _ => False,
      thawOk := fun _ _ => False, delOk := fun _ _ => False, factC := fun _ _ _ h => h.elim }
  let f : ℕ → RState Unit ℕ Unit Unit := fun k =>
    if k % 3 = 0 then ⟨⟨{()}, ∅, 0, false, none⟩, (), {()}, fun _ => k / 3⟩
    else if k % 3 = 1 then ⟨⟨∅, ∅, 0, false, none⟩, (), ∅, fun _ => k / 3 + 1⟩
    else ⟨⟨∅, ∅, 0, false, some ()⟩, (), ∅, fun _ => k / 3 + 1⟩
  have hrep : ∀ k, k % 3 = 0 → Repair (fun _ => M) (f k) (f (k + 1)) {()} := by
    intro k h
    have h1 : (k + 1) % 3 = 1 := by omega
    have h2 : (k + 1) / 3 = k / 3 := by omega
    constructor <;> simp [f, h, h1, h2, M]
  refine ⟨fun _ => M, f, ⟨by simp [f, TermModel.Inv, M], by simp [f], by simp [f]⟩, fun k => ?_,
    fun k => ⟨3 * k, by omega, _, hrep _ (by omega)⟩⟩
  have h3 : k % 3 = 0 ∨ k % 3 = 1 ∨ k % 3 = 2 := by omega
  rcases h3 with h | h | h
  · exact Or.inl ⟨_, hrep k h⟩
  · right
    have h1 : (k + 1) % 3 = 2 := by omega
    have h2 : (k + 1) / 3 = k / 3 := by omega
    have := TermModel.Step.moveBlk (M := M) (σ := (⟨∅, ∅, 0, false, none⟩ : MState Unit ℕ))
      (a := ()) (x' := 0) rfl (by simp [M]) le_rfl (by simp) (by simp [M])
    exact ⟨by simpa [f, h, h1] using this, by simp [f, h, h1], by simp [f, h, h1, h2]⟩
  · right
    have h1 : (k + 1) % 3 = 0 := by omega
    have h2 : (k + 1) / 3 = k / 3 + 1 := by omega
    have := TermModel.Step.add (M := M) (σ := (⟨∅, ∅, 0, false, some ()⟩ : MState Unit ℕ))
      (a := ()) (car' := false) rfl (by simp)
    exact ⟨by simpa [f, h, h1] using this, by simp [f, h, h1], by simp [f, h, h1, h2]⟩

open Classical in
/-- **"At most `C` identity events between two decreasing steps" is not enough.** A run of `C + 1`
identity events at one state has no decreasing step, so that hypothesis holds for want of a pair,
and the bound `C·(0 + 1)` fails. Every state that satisfies the invariant gives such a run. -/
theorem stutter_between_only_fails [Fintype κ] {M : E → TermModel ι V} {s : RState ι V κ E}
    (hI : Inv M s) (C : ℕ) :
    ∃ (f : ℕ → RState ι V κ E) (N : ℕ), IsRun M f N ∧
      (∀ a b, a < b → b < N → Step M (f a) (f (a + 1)) → Step M (f b) (f (b + 1)) →
        ((Finset.Ioo a b).filter fun t => Ident (f t) (f (t + 1))).card ≤ C) ∧
      ¬ ((Finset.range N).filter fun t => Ident (f t) (f (t + 1))).card
        ≤ C * (((Finset.range N).filter fun t => Step M (f t) (f (t + 1))).card + 1) := by
  have hid : Ident s s := ⟨rfl, rfl, rfl, fun l h1 h2 => absurd h1 h2⟩
  have hns : ¬ Step M s s := fun h => not_step_and_ident hI h hid
  refine ⟨fun _ => s, C + 1, ⟨hI, fun _ _ => Or.inr hid⟩, fun _ _ _ _ h _ => absurd h hns, ?_⟩
  simp [hid, hns]

/-! ### A consistency witness: a two-variable QP with a repair

Minimize `½((x₀ − 2)² + (x₁ + 1)²)` with rows `x₀ ≥ 0`, `x₁ ≥ 0`. Label `(j, false)` is the row on
`x_j`; `(j, true)` is a temporary that freezes `x_j` at its value at the epoch's start, which is the
epoch's data. The predicates of the control rule are the QP's own. Exercised: a move to a blocker,
an ADD, a repair that drops a working row and freezes a variable, a new epoch, a departure from the
temporary, and a terminal state at the QP's solution `(2, 0)`. The other transitions (a move to the
minimizer, THAW-APPEND, DELETE-MOVE into a carried direction, APPEND) are reached in the abstract
run `other_steps_reachable`. NOT exercised: a departure that ends at a blocker, an ADD that keeps a
carried direction, nonconvexity, shifted rows, a second removal of the same label. -/

namespace Witness

/-- The unconstrained minimizer. -/
def tgt : Fin 2 → ℝ := ![2, -1]

/-- Right-hand side of a label in the epoch with frozen values `e`. -/
def rhs (e : Fin 2 → ℝ) (i : Fin 2 × Bool) : ℝ := if i.2 then e i.1 else 0

/-- The epoch model of the two-variable QP. `done`: on the epoch's face, and every coordinate that
no label fixes is at its minimizer. The on-face clause is what makes the finiteness fact true. -/
noncomputable def model (e : Fin 2 → ℝ) : TermModel (Fin 2 × Bool) (Fin 2 → ℝ) where
  n := 2
  q x := ((x 0 - tgt 0) ^ 2 + (x 1 - tgt 1) ^ 2) / 2
  Sig := Fintype.piFinset fun j => {0, e j, tgt j}
  done σ := (∀ i ∈ σ.W ∪ σ.T, σ.x i.1 = rhs e i) ∧
    ∀ j, (∀ i ∈ σ.W ∪ σ.T, i.1 ≠ j) → σ.x j = tgt j
  thawAppOk σ i := σ.x i.1 = tgt i.1
  thawOk σ i := σ.x i.1 ≠ tgt i.1
  delOk σ i := σ.x i.1 < tgt i.1
  factC σ _ _ h := by
    rw [Fintype.mem_piFinset]
    intro j
    by_cases hj : ∀ i ∈ σ.W ∪ σ.T, i.1 ≠ j
    · simp [h.2 j hj]
    · push Not at hj
      obtain ⟨i, hi, rfl⟩ := hj
      rw [h.1 i hi, rhs]
      split_ifs <;> simp

/-- The five states of the run: labels, epoch data, basic structurals, counts. -/
def s0 : RState (Fin 2 × Bool) (Fin 2 → ℝ) (Fin 2) (Fin 2 → ℝ) :=
  ⟨⟨{(0, false)}, ∅, ![0, 1], false, none⟩, ![0, 1], {0}, 0⟩
def s1 : RState (Fin 2 × Bool) (Fin 2 → ℝ) (Fin 2) (Fin 2 → ℝ) :=
  ⟨⟨{(0, false)}, ∅, ![0, 0], false, some (1, false)⟩, ![0, 1], {0}, 0⟩
def s2 : RState (Fin 2 × Bool) (Fin 2 → ℝ) (Fin 2) (Fin 2 → ℝ) :=
  ⟨⟨{(1, false), (0, false)}, ∅, ![0, 0], false, none⟩, ![0, 1], {0, 1}, 0⟩
def s3 : RState (Fin 2 × Bool) (Fin 2 → ℝ) (Fin 2) (Fin 2 → ℝ) :=
  ⟨⟨{(1, false)}, {(0, true)}, ![0, 0], false, none⟩, ![0, 0], {1}, ![1, 0]⟩
def s4 : RState (Fin 2 × Bool) (Fin 2 → ℝ) (Fin 2) (Fin 2 → ℝ) :=
  ⟨⟨{(1, false)}, ∅, ![2, 0], false, none⟩, ![0, 0], {1}, ![1, 0]⟩

theorem inv0 : Inv model s0 := by
  refine ⟨⟨by simp [s0, model], by simp [s0]⟩, by simp [s0], by simp [s0]⟩

theorem step01 : Step model s0 s1 := by
  refine Step.abs (s := s0) (B' := {0}) (TermModel.Step.moveBlk (a := (1, false))
    (x' := ![0, 0]) rfl ?_ ?_ ?_ ?_) ?_
  · intro h
    have := h.2 1 (by simp [s0])
    norm_num [s0, tgt] at this
  · norm_num [s0, model, tgt]
  · simp [s0]
  · simp [s0, model]
  · simp [EntryOk, s0]

theorem step12 : Step model s1 s2 :=
  Step.abs (s := s1) (B' := {0, 1}) (TermModel.Step.add (a := (1, false)) (car' := false) rfl
    (by simp)) (by simp [EntryOk, s1])

theorem repair23 : Repair model s2 s3 {0} where
  removed := by simp
  basic := by simp [s2]
  point := rfl
  rows := by simp [s2, s3]
  fits := by simp [s3, model]
  car := rfl
  blk := rfl
  bas := by decide
  cnt l := by fin_cases l <;> simp [s2, s3]

theorem step34 : Step model s3 s4 := by
  refine Step.abs (s := s3) (B' := {1}) ?_ (by simp [EntryOk, s3])
  have := TermModel.Step.thawMove (M := model s3.ep) (σ := s3.ab) (j := (0, true)) (x' := ![2, 0])
    (car' := false) (blk' := none) rfl rfl
    ⟨by simp [s3, rhs], fun j hj => by
      fin_cases j
      · exact absurd rfl (hj (0, true) (by simp [s3]))
      · exact absurd rfl (hj (1, false) (by simp [s3]))⟩
    (by simp [s3, model, tgt]) (by simp [s3]) (by simp [s3, model, tgt])
    (by norm_num [s3, model, tgt]) (by simp)
  simpa [s3] using this

/-- The run ends at the QP's solution, with no step of the control rule left. -/
theorem terminal4 : (model s4.ep).Terminal s4.ab := by
  refine ⟨rfl, rfl, ⟨by simp [s4, rhs], fun j hj => ?_⟩, by simp [s4], by simp [s4], ?_⟩
  · fin_cases j
    · simp [s4, tgt]
    · exact absurd rfl (hj (1, false) (by simp [s4]))
  · norm_num [s4, model, tgt]

/-- An abstract model for the transitions that the run above does not exercise. -/
noncomputable def mv : TermModel Bool ℕ where
  n := 2
  q x := - (x : ℝ)
  Sig := {1, 2}
  done σ := σ.x = 1 ∨ σ.x = 2
  thawAppOk σ _ := σ.x = 1
  thawOk _ _ := False
  delOk σ _ := σ.x = 1
  factC σ _ _ h := by simpa using h

/-- MOVE to the minimizer, THAW-APPEND, DELETE-MOVE into a carried direction and APPEND, in one run
from a state that satisfies the invariant to a terminal state. -/
theorem other_steps_reachable :
    mv.Inv ⟨{true}, {false}, 0, false, none⟩ ∧
    mv.Step ⟨{true}, {false}, 0, false, none⟩ ⟨{true}, {false}, 1, false, none⟩ ∧
    mv.Step ⟨{true}, {false}, 1, false, none⟩ ⟨{true}, ∅, 1, false, none⟩ ∧
    mv.Step ⟨{true}, ∅, 1, false, none⟩ ⟨∅, ∅, 2, true, none⟩ ∧
    mv.Step ⟨∅, ∅, 2, true, none⟩ ⟨∅, ∅, 2, false, none⟩ ∧ mv.Terminal ⟨∅, ∅, 2, false, none⟩ := by
  refine ⟨by simp [TermModel.Inv, mv], ?_, ?_, ?_, ?_, by simp [TermModel.Terminal, mv]⟩
  · exact TermModel.Step.moveMin (M := mv) (σ := ⟨{true}, {false}, 0, false, none⟩) (x' := 1) rfl
      (by simp [mv]) (by simp [mv]) (by simp [mv])
  · have := TermModel.Step.thawAppend (M := mv) (σ := ⟨{true}, {false}, 1, false, none⟩)
      (j := false) rfl rfl (by simp [mv]) (by simp) (by simp [mv])
    simpa using this
  · have := TermModel.Step.deleteMove (M := mv) (σ := ⟨{true}, ∅, 1, false, none⟩) (j := true)
      (x' := 2) (car' := true) (blk' := none) rfl rfl (by simp [mv]) (by simp) (by simp) (by simp)
      (by simp [mv]) (by norm_num [mv]) (by simp)
    simpa using this
  · exact TermModel.Step.append (M := mv) (σ := ⟨∅, ∅, 2, true, none⟩) rfl rfl (by simp [mv])

end Witness

end TermRep

end QpKernelProofs
