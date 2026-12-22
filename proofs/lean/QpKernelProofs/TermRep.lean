import QpKernelProofs.TermNd

/-!
# Termination of the active-set core across basis repairs

Exact arithmetic, abstract states. The machine `TermModel.Step` is one epoch of
the active-set method: a maximal stretch without a basis repair that removes a column. A repair
keeps the point, may drop working rows, may freeze new temporaries, and starts a new epoch whose
model data (the finite set of stationary values, the predicates of the control rule, the dimension)
are derived again. It may raise the epoch's measure arbitrarily.

The repair/re-entry rule: each structural label carries a count of its removals by repair in this
solve; a label may ENTER the basis only while its count is below 2; nothing else changes a count.
The state therefore contains the basic structural labels and the counts, and the bound "at most two
removals per label" is DERIVED (`step_inv_rep`), not assumed.

Not modelled: how a repair chooses the columns, its (finite) inner factorizations, every exit with a
status (such an event ends the run), nontrivial reset moves, phase-1 visits, release moves, and
every effect of rounding. Excluded by hypothesis: a departure of zero length (a departure strictly
decreases `q`; `TermZero` adds those of zero length); and an ADD that gives its row a shift outside
a finite set fixed at the epoch's start. Only the stationary VALUES of an epoch must be finite in
number: a working set may have a
line of stationary points (`Witness.line_run`). The theorems speak only of runs that satisfy the
exact control rule.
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
of real numbers containing the value of `q` at every point at which that epoch's control rule finds
the state stationary. The data may change only at a repair (`data_change_diverges`). -/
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

/-! ### Why the hypotheses are needed (countermodels about the rules, not solver runs) -/

/-- One label, `q(x) = 1/(x + 1)` on the natural numbers (positive and strictly decreasing),
dimension 1, and `e` the only stationary point. `q` does not depend on `e`. -/
noncomputable def lineModel (e : ℕ) : TermModel Unit ℕ where
  n := 1
  q x := 1 / ((x : ℝ) + 1)
  Sig := {1 / ((e : ℝ) + 1)}
  done σ := σ.x = e
  thawAppOk _ _ := False
  thawOk _ _ := False
  delOk _ _ := True
  factC σ _ _ h := by simp [h]

/-- **The epoch's data may not change without a repair, even when `q` is bounded below.** This is a
run of the ABSTRACT machine, not of a QP and not of the solver. The finite set of stationary values
is derived again at each `ADD`. Every step is a step of the current epoch's machine, with all its
guards, from a state that satisfies its invariant; one objective serves all epochs and is bounded
below by 0; and the run is infinite. So a right-hand side that is set DURING an epoch (a row added
with a nonzero shift) is outside the theorem unless the shifts come from a finite set fixed at the
epoch's start.

Satisfied: boundedness below, strict decrease of `q` at every departure, exact decisions of the
control rule, a finite set of stationary values in each epoch. Not represented: a quadratic
objective on a polyhedron, the geometry that decides which row blocks, and any size or schedule of
the shifts. The decreases of `q` tend to zero here; whether they can do so in a QP with shifted rows
is open.

Class: RULE-LEVEL (about the rule when the data of an epoch may change; not a QP, no code path). -/
theorem data_change_diverges :
    ∃ (e : ℕ → ℕ) (f : ℕ → MState Unit ℕ),
      (∀ k x, 0 ≤ (lineModel (e k)).q x) ∧
      (∀ k, (lineModel (e k)).Inv (f k)) ∧ (∀ k, (lineModel (e k)).Step (f k) (f (k + 1))) ∧
      ∀ k, e (k + 1) ≠ e k → (f k).blk ≠ none ∧ (f (k + 1)).x = (f k).x := by
  refine ⟨fun k => k / 2, fun k => if k % 2 = 0 then ⟨{()}, ∅, k / 2, false, none⟩
      else ⟨∅, ∅, k / 2 + 1, false, some ()⟩, fun k x => ?_, fun k => ?_, fun k => ?_,
    fun k hk => ?_⟩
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

/-- **Shifts set at ADD give infinitely many faces, and values, for ONE working set.** One variable,
one row `x ≤ s` whose shift `s` may be any value in `(0, δ]`: with the row working the face is the
single point `s`. There are infinitely many such points, and every objective that is injective on
`(0, δ]`, for example `-x`, takes infinitely many values at them, so no finite set contains these
values. (With no free direction left, each point is stationary on its face for every objective; for
`-x` see `stationary_values_infinite`.) Not a run. Class: RULE-LEVEL (about a rule that lets an ADD
choose any shift in an interval, in exact arithmetic; no code path). -/
theorem shifted_faces_infinite {δ : ℝ} (hδ : 0 < δ) :
    {x : ℝ | ∃ s ∈ Set.Ioc 0 δ, x = s}.Infinite ∧
      ∀ q : ℝ → ℝ, Set.InjOn q (Set.Ioc 0 δ) →
        (q '' {x : ℝ | ∃ s ∈ Set.Ioc 0 δ, x = s}).Infinite := by
  have : {x : ℝ | ∃ s ∈ Set.Ioc 0 δ, x = s} = Set.Ioc 0 δ := by ext x; simp
  rw [this]
  exact ⟨Set.Ioc_infinite hδ, fun _ hq => (Set.Ioc_infinite hδ).image hq⟩

/-- **The entry bar is needed.** With `Repair` as it is, counts included, but abstract steps whose
new basic labels are NOT barred, there is an infinite run with infinitely many repairs: a repair
removes the only structural column and drops the row, a zero-length move holds the row as blocker,
and ADD puts row and column back. A run of the abstract machine, not of a QP; the data are
degenerate (constant objective, no stationary state). Class: RULE-LEVEL (about the repair rule
without the bar; no code path). -/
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
and the bound `C·(0 + 1)` fails. Every state that satisfies the invariant gives such a run. Class:
RULE-LEVEL (about the form of the counting hypothesis; no code path). -/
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
temporary, and a terminal state at the QP's solution `(2, 0)`. The abstract runs of
`other_steps_reachable` reach a move to the minimizer, THAW-APPEND, DELETE-MOVE into a carried
direction, a departure (DELETE-MOVE) that ends at a blocker, an ADD that keeps a carried direction,
and APPEND. A line of stationary points is in `line_run`, a separate QP. NOT exercised: a MOVE while
a direction is carried, a THAW-MOVE that ends at a blocker or creates a carried direction, an ADD
that drops one, nonconvexity, shifted rows, a second removal of the same label. -/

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
  Sig := (Fintype.piFinset fun j => {0, e j, tgt j}).image fun x =>
    ((x 0 - tgt 0) ^ 2 + (x 1 - tgt 1) ^ 2) / 2
  done σ := (∀ i ∈ σ.W ∪ σ.T, σ.x i.1 = rhs e i) ∧
    ∀ j, (∀ i ∈ σ.W ∪ σ.T, i.1 ≠ j) → σ.x j = tgt j
  thawAppOk σ i := σ.x i.1 = tgt i.1
  thawOk σ i := σ.x i.1 ≠ tgt i.1
  delOk σ i := σ.x i.1 < tgt i.1
  factC σ _ _ h := by
    refine Finset.mem_image_of_mem _ (Fintype.mem_piFinset.mpr fun j => ?_)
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

/-- An abstract model for transitions that the run above does not exercise. A DEGENERATE consistency
instance: not a QP, its predicates are set by hand. -/
noncomputable def mv : TermModel Bool ℕ where
  n := 2
  q x := - (x : ℝ)
  Sig := {-1, -2}
  done σ := σ.x = 1 ∨ σ.x = 2
  thawAppOk σ _ := σ.x = 1
  thawOk _ _ := False
  delOk σ _ := σ.x = 1
  factC σ _ _ h := by rcases h with h | h <;> simp [h]

/-- MOVE to the minimizer, THAW-APPEND, DELETE-MOVE into a carried direction and APPEND, in one run
from a state that satisfies the invariant to a terminal state. A second run branches off at the
DELETE-MOVE: it ends at a blocker, ADD keeps the carried direction, and APPEND leads to a terminal
state. -/
theorem other_steps_reachable :
    mv.Inv ⟨{true}, {false}, 0, false, none⟩ ∧
    mv.Step ⟨{true}, {false}, 0, false, none⟩ ⟨{true}, {false}, 1, false, none⟩ ∧
    mv.Step ⟨{true}, {false}, 1, false, none⟩ ⟨{true}, ∅, 1, false, none⟩ ∧
    mv.Step ⟨{true}, ∅, 1, false, none⟩ ⟨∅, ∅, 2, true, none⟩ ∧
    mv.Step ⟨∅, ∅, 2, true, none⟩ ⟨∅, ∅, 2, false, none⟩ ∧ mv.Terminal ⟨∅, ∅, 2, false, none⟩ ∧
    mv.Step ⟨{true}, ∅, 1, false, none⟩ ⟨∅, ∅, 2, true, some false⟩ ∧
    mv.Step ⟨∅, ∅, 2, true, some false⟩ ⟨{false}, ∅, 2, true, none⟩ ∧
    mv.Step ⟨{false}, ∅, 2, true, none⟩ ⟨{false}, ∅, 2, false, none⟩ ∧
    mv.Terminal ⟨{false}, ∅, 2, false, none⟩ := by
  refine ⟨by simp [TermModel.Inv, mv], ?_, ?_, ?_, ?_, by simp [TermModel.Terminal, mv], ?_, ?_, ?_,
    by simp [TermModel.Terminal, mv]⟩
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
  · have := TermModel.Step.deleteMove (M := mv) (σ := ⟨{true}, ∅, 1, false, none⟩) (j := true)
      (x' := 2) (car' := true) (blk' := some false) rfl rfl (by simp [mv]) (by simp) (by simp)
      (by simp) (by simp [mv]) (by norm_num [mv]) (by simp [mv])
    simpa using this
  · exact TermModel.Step.add (M := mv) (σ := ⟨∅, ∅, 2, true, some false⟩) (car' := true) rfl
      (by simp)
  · exact TermModel.Step.append (M := mv) (σ := ⟨{false}, ∅, 2, true, none⟩) rfl rfl (by simp [mv])

/-- A singular convex QP: minimize `½y²` over the points `(x, y)` with the one row `y ≥ −1`. The
objective does not depend on `x`, so the stationary points form a line, `y = −1` with the row
working and `y = 0` without it. The predicates of the control rule are the QP's own in state P. -/
noncomputable def lineQP : TermModel Unit (ℝ × ℝ) where
  n := 2
  q p := p.2 ^ 2 / 2
  Sig := {1 / 2, 0}
  done σ := σ.x.2 = if () ∈ σ.W ∪ σ.T then -1 else 0
  thawAppOk σ _ := σ.x.2 = 0
  thawOk σ _ := σ.x.2 ≠ 0
  delOk σ _ := σ.x.2 < 0
  factC σ _ _ h := by rw [h]; split_ifs <;> norm_num

/-- **The value form covers a line of stationary points.** With the row working, the points at which
`lineQP` is stationary are exactly the line `y = −1`; no finite set of POINTS contains them, so a
finiteness assumption on points excludes this QP. From every point of the line the machine makes a
DELETE-MOVE to `y = 0` and is then at a terminal state. Class of the refutation of the form with
points: RULE-LEVEL (about the assumption, on a concrete QP; no code path). -/
theorem line_run :
    {p | lineQP.done ⟨{()}, ∅, p, false, none⟩} = {p : ℝ × ℝ | p.2 = -1} ∧
    (∀ S : Finset (ℝ × ℝ), ∃ p ∉ S, lineQP.done ⟨{()}, ∅, p, false, none⟩) ∧
    ∀ a : ℝ, lineQP.Inv ⟨{()}, ∅, (a, -1), false, none⟩ ∧
      lineQP.Step ⟨{()}, ∅, (a, -1), false, none⟩ ⟨∅, ∅, (a, 0), false, none⟩ ∧
      lineQP.Terminal ⟨∅, ∅, (a, 0), false, none⟩ := by
  refine ⟨by ext p; simp [lineQP], fun S => ?_, fun a => ⟨by simp [TermModel.Inv, lineQP], ?_,
    by simp [TermModel.Terminal, lineQP]⟩⟩
  · obtain ⟨a, ha⟩ := Infinite.exists_notMem_finset (S.image Prod.fst)
    exact ⟨(a, -1), fun h => ha (Finset.mem_image_of_mem Prod.fst h), by simp [lineQP]⟩
  · have := TermModel.Step.deleteMove (M := lineQP) (σ := ⟨{()}, ∅, (a, -1), false, none⟩)
      (j := ()) (x' := (a, 0)) (car' := false) (blk' := none) rfl rfl (by simp [lineQP]) (by simp)
      (by simp) (by simp) (by simp [lineQP]) (by norm_num [lineQP]) (by simp)
    simpa using this

/-- Feasible and on the face: `y ≥ −1`; `y = −1` if the row is working, frozen or the held blocker;
and the label is not both working and frozen. -/
def LineFace (σ : MState Unit (ℝ × ℝ)) : Prop :=
  -1 ≤ σ.x.2 ∧ (() ∈ σ.W ∪ σ.T → σ.x.2 = -1) ∧ (σ.blk = some () → σ.x.2 = -1) ∧ Disjoint σ.W σ.T

/-- `lineQP` is enabled at the feasible states on their faces. NOT exercised: a move that ends at a
blocker; none is needed here. (`lineQP` is not enabled at all states: with the row working and
`y = 0`, no move to the face keeps `q` from rising.) -/
theorem lineQP_enabled : lineQP.Enabled LineFace where
  move σ _ hP hb hd := by
    obtain ⟨-, h2, -, h4⟩ := hP
    by_cases hm : () ∈ σ.W ∪ σ.T
    · exact absurd (show σ.x.2 = if () ∈ σ.W ∪ σ.T then -1 else 0 by rw [ite_eq_left hm, h2 hm]) hd
    · refine ⟨(σ.x.1, 0), ?_, Or.inl ⟨
        show (0 : ℝ) = if () ∈ σ.W ∪ σ.T then -1 else 0 by rw [ite_eq_right hm],
        by norm_num, fun h => absurd h hm, fun h => ?_, h4⟩⟩
      · simp only [lineQP]; nlinarith [sq_nonneg σ.x.2]
      · simp [hb] at h
  add σ hI hP a hb := by
    obtain ⟨h1, -, h3, h4⟩ := hP
    have ha := (hI.2 a hb).1
    refine ⟨false, by simp, h1, fun _ => h3 hb, fun h => by simp at h, ?_⟩
    exact Finset.disjoint_insert_left.mpr ⟨fun h => ha (Finset.mem_union_right _ h), h4⟩
  thawAppend σ _ hP _ _ _ j hj hok := by
    have h : σ.x.2 = 0 := hok
    have := hP.2.1 (Finset.mem_union_right _ hj)
    norm_num [h] at this
  append _ _ hP _ _ _ := hP
  thaw σ _ hP _ _ _ _ j hj _ := by
    obtain ⟨-, h2, -, h4⟩ := hP
    have hW : () ∉ σ.W := fun h => Finset.disjoint_left.mp h4 h hj
    refine ⟨(σ.x.1, 0), false, none, ?_, by simp, by norm_num, fun h => ?_, by simp, ?_⟩
    · norm_num [lineQP, h2 (Finset.mem_union_right _ hj)]
    · simp [hW] at h
    · exact h4.mono_right (Finset.erase_subset _ _)
  del σ _ hP _ _ _ _ _ j hj _ := by
    obtain ⟨-, h2, -, h4⟩ := hP
    have hT : () ∉ σ.T := fun h => Finset.disjoint_left.mp h4 hj h
    refine ⟨(σ.x.1, 0), false, none, ?_, by simp, by norm_num, fun h => ?_, by simp, ?_⟩
    · norm_num [lineQP, h2 (Finset.mem_union_left _ hj)]
    · simp [hT] at h
    · exact h4.mono_left (Finset.erase_subset _ _)

/-- **`reaches_terminal` for `lineQP`**: from every feasible state on its face that satisfies the
invariant some finite run leads to a terminal state, and there `y = 0`: a solution of the QP. -/
theorem lineQP_reaches (σ₀ : MState Unit (ℝ × ℝ)) (h₀ : lineQP.Inv σ₀) (hP : LineFace σ₀) :
    ∃ σ, Relation.ReflTransGen lineQP.Step σ₀ σ ∧ lineQP.Terminal σ ∧ σ.x.2 = 0 := by
  obtain ⟨σ, hr, ht, h⟩ := TermModel.reaches_terminal lineQP_enabled σ₀ h₀ hP
  refine ⟨σ, hr, ht, ?_⟩
  obtain ⟨-, -, hd, -, hth, hdl⟩ := ht
  by_cases hm : () ∈ σ.W ∪ σ.T
  · have hy := h.2.1 hm
    rcases Finset.mem_union.mp hm with hm | hm
    · exact absurd (show σ.x.2 < 0 by rw [hy]; norm_num) (hdl () hm)
    · exact absurd (show σ.x.2 ≠ 0 by rw [hy]; norm_num) (hth () hm)
  · have hd : σ.x.2 = if () ∈ σ.W ∪ σ.T then -1 else 0 := hd
    rwa [ite_eq_right hm] at hd

/-- Feasible and on the face, for the two-variable QP in the epoch with frozen values `e`. Working
labels are rows, frozen ones are temporaries, and no two of them fix the same variable. The held
blocker is a row through the point whose variable is not fixed. The last clause excludes a
degenerate departure: `x₁` frozen at its bound `0` cannot move down and stay feasible. A repair can
create such a state. -/
structure QpFace (e : Fin 2 → ℝ) (σ : MState (Fin 2 × Bool) (Fin 2 → ℝ)) : Prop where
  rows : ∀ i ∈ σ.W, i.2 = false
  temps : ∀ i ∈ σ.T, i.2 = true
  inj : ∀ i ∈ σ.W ∪ σ.T, ∀ k ∈ σ.W ∪ σ.T, i.1 = k.1 → i = k
  face : ∀ i ∈ σ.W ∪ σ.T, σ.x i.1 = rhs e i
  feas : ∀ j, 0 ≤ σ.x j
  held : ∀ a, σ.blk = some a → a.2 = false ∧ σ.x a.1 = rhs e a ∧ ∀ i ∈ σ.W ∪ σ.T, i.1 ≠ a.1
  nondeg : (1, true) ∈ σ.T → 0 < e 1

/-- Moving one variable that no remaining label fixes keeps `QpFace`; the point may end at the bound
of that variable, which is then the held blocker. -/
theorem QpFace.move {e : Fin 2 → ℝ} {σ : MState (Fin 2 × Bool) (Fin 2 → ℝ)} (h : QpFace e σ)
    {W T : Finset (Fin 2 × Bool)} (hW : W ⊆ σ.W) (hT : T ⊆ σ.T) {j : Fin 2}
    (hj : ∀ i ∈ W ∪ T, i.1 ≠ j) {v : ℝ} (hv : 0 ≤ v) (car : Bool) {blk : Option (Fin 2 × Bool)}
    (hb : ∀ a, blk = some a → a = (j, false) ∧ v = 0) :
    QpFace e ⟨W, T, Function.update σ.x j v, car, blk⟩ where
  rows i hi := h.rows i (hW hi)
  temps i hi := h.temps i (hT hi)
  inj i hi k hk := h.inj i (Finset.union_subset_union hW hT hi) k
    (Finset.union_subset_union hW hT hk)
  face i hi := by
    show Function.update σ.x j v i.1 = _
    rw [Function.update_of_ne (hj i hi)]
    exact h.face i (Finset.union_subset_union hW hT hi)
  feas k := by
    show 0 ≤ Function.update σ.x j v k
    by_cases hk : k = j
    · subst hk; simpa using hv
    · rw [Function.update_of_ne hk]; exact h.feas k
  held a ha := by
    obtain ⟨rfl, rfl⟩ := hb a ha
    exact ⟨rfl, by simp [rhs], hj⟩
  nondeg hm := h.nondeg (hT hm)

/-- With one variable fixed by no label there is room for one more label. -/
theorem QpFace.card_lt {e : Fin 2 → ℝ} {σ : MState (Fin 2 × Bool) (Fin 2 → ℝ)} (h : QpFace e σ)
    {S : Finset (Fin 2 × Bool)} (hS : S ⊆ σ.W ∪ σ.T) {j : Fin 2} (hj : ∀ i ∈ S, i.1 ≠ j) :
    S.card + 1 ≤ 2 := by
  have : S.card ≤ 1 := Finset.card_le_one.mpr fun a ha b hb =>
    h.inj a (hS ha) b (hS hb) (by have := hj a ha; have := hj b hb; omega)
  omega

/-- The two-variable QP is enabled at the states with `QpFace`, in every epoch. The moves given are
steps that the machine allows; when both variables are free, the one given moves `x₁` only, not
along the line to the minimizer. -/
theorem model_enabled (e : Fin 2 → ℝ) : (model e).Enabled (QpFace e) where
  move σ _ hP hb hd := by
    by_cases h1 : ∀ i ∈ σ.W ∪ σ.T, i.1 ≠ 1
    · refine ⟨Function.update σ.x 1 0, ?_, Or.inr ⟨(1, false), fun h => h1 _ h rfl,
        hP.card_lt subset_rfl h1, hP.move subset_rfl subset_rfl h1 le_rfl _ (by simp)⟩⟩
      have := hP.feas 1
      simp [model, tgt]
      nlinarith
    · have h0 : ∀ i ∈ σ.W ∪ σ.T, i.1 ≠ 0 := by
        intro i hi h0
        refine hd ⟨hP.face, fun j hj => ?_⟩
        push Not at h1
        obtain ⟨k, hk, hk1⟩ := h1
        fin_cases j
        · exact absurd h0 (hj i hi)
        · exact absurd hk1 (hj k hk)
      have hm := hP.move subset_rfl subset_rfl h0 (v := 2) (by norm_num) σ.car (blk := none)
        (by simp)
      refine ⟨Function.update σ.x 0 2, ?_, Or.inl ⟨⟨hm.face, fun j hj => ?_⟩, by rw [hb]; exact hm⟩⟩
      · simp [model, tgt]
        nlinarith [sq_nonneg (σ.x 0 - 2)]
      · fin_cases j
        · simp [tgt]
        · exact absurd hj h1
  add σ _ hP a hb := by
    obtain ⟨h1, h2, h3⟩ := hP.held a hb
    refine ⟨false, by simp, ?_, hP.temps, ?_, ?_, hP.feas, by simp, hP.nondeg⟩
    · intro i hi
      rcases Finset.mem_insert.mp hi with rfl | hi
      · exact h1
      · exact hP.rows i hi
    · intro i hi k hk hik
      simp only [Finset.insert_union, Finset.mem_insert] at hi hk
      rcases hi with rfl | hi <;> rcases hk with rfl | hk
      · rfl
      · exact absurd hik.symm (h3 k hk)
      · exact absurd hik (h3 i hi)
      · exact hP.inj i hi k hk hik
    · intro i hi
      simp only [Finset.insert_union, Finset.mem_insert] at hi
      rcases hi with rfl | hi
      · exact h2
      · exact hP.face i hi
  thawAppend σ _ hP hb _ _ j _ _ := by
    have hs := Finset.union_subset_union (subset_refl σ.W) (Finset.erase_subset j σ.T)
    exact ⟨hP.rows, fun i hi => hP.temps i (Finset.mem_of_mem_erase hi),
      fun i hi k hk => hP.inj i (hs hi) k (hs hk), fun i hi => hP.face i (hs hi), hP.feas,
      fun a ha => by simp [hb] at ha, fun hm => hP.nondeg (Finset.mem_of_mem_erase hm)⟩
  append σ _ hP _ _ _ :=
    ⟨hP.rows, hP.temps, hP.inj, hP.face, hP.feas, hP.held, hP.nondeg⟩
  thaw σ _ hP _ _ _ _ j hj hok := by
    have hok : σ.x j.1 ≠ tgt j.1 := hok
    have hjt := hP.temps j hj
    have hs := Finset.union_subset_union (subset_refl σ.W) (Finset.erase_subset j σ.T)
    have hfree : ∀ i ∈ σ.W ∪ σ.T.erase j, i.1 ≠ j.1 := by
      intro i hi hij
      obtain rfl := hP.inj i (hs hi) j (Finset.mem_union_right _ hj) hij
      rcases Finset.mem_union.mp hi with hi | hi
      · simp [hP.rows i hi] at hjt
      · exact Finset.notMem_erase i _ hi
    obtain ⟨j, b⟩ := j
    obtain rfl : b = true := hjt
    fin_cases j
    · refine ⟨Function.update σ.x 0 2, false, none, ?_, by simp,
        hP.move subset_rfl (Finset.erase_subset _ _) hfree (by norm_num) _ (by simp)⟩
      have : 0 < (σ.x 0 - 2) ^ 2 := sq_pos_of_ne_zero (sub_ne_zero.mpr (by simpa [tgt] using hok))
      simp [model, tgt]
      linarith
    · have hx : 0 < σ.x 1 := by
        have h1 := hP.face _ (Finset.mem_union_right _ hj)
        have h2 := hP.nondeg hj
        simp only [rhs] at h1
        simpa using h1 ▸ h2
      refine ⟨Function.update σ.x 1 0, false, some (1, false), ?_, ?_,
        hP.move subset_rfl (Finset.erase_subset _ _) hfree le_rfl _ (by simp)⟩
      · simp [model, tgt]
        nlinarith
      · rintro a ha
        cases ha
        exact ⟨fun h => hfree _ h rfl, hP.card_lt hs hfree⟩
  del σ _ hP _ _ _ _ _ j hj hok := by
    have hok : σ.x j.1 < tgt j.1 := hok
    have hjr := hP.rows j hj
    have hs := Finset.union_subset_union (Finset.erase_subset j σ.W) (subset_refl σ.T)
    have hfree : ∀ i ∈ σ.W.erase j ∪ σ.T, i.1 ≠ j.1 := by
      intro i hi hij
      obtain rfl := hP.inj i (hs hi) j (Finset.mem_union_left _ hj) hij
      rcases Finset.mem_union.mp hi with hi | hi
      · exact Finset.notMem_erase i _ hi
      · simp [hP.temps i hi] at hjr
    obtain ⟨j, b⟩ := j
    have hx := hP.feas j
    fin_cases j
    · refine ⟨Function.update σ.x 0 2, false, none, ?_, by simp,
        hP.move (Finset.erase_subset _ _) subset_rfl hfree (by norm_num) _ (by simp)⟩
      have : σ.x 0 < 2 := by simpa [tgt] using hok
      simp [model, tgt]
      nlinarith
    · have h1 : σ.x 1 < -1 := by simpa [tgt] using hok
      have h2 : 0 ≤ σ.x 1 := hx
      linarith

/-- **`reaches_terminal` for the two-variable QP**: in every epoch, from every state with `QpFace`
that satisfies the invariant, some finite run leads to a terminal state, and its point is the
solution `(2, 0)`. `QpFace` asks that the point is feasible and on its face, that the labels fix
different variables, that a held blocker is active, and that `x₁` is not frozen at its bound `0`. If
`x₁` is frozen at `0` the conclusion can fail: from the point `(2, 0)` with no working row no run
leads to a terminal state at the solution (`frozen_at_bound_no_run`). -/
theorem model_reaches (e : Fin 2 → ℝ) (σ₀ : MState (Fin 2 × Bool) (Fin 2 → ℝ))
    (h₀ : (model e).Inv σ₀) (hP : QpFace e σ₀) :
    ∃ σ, Relation.ReflTransGen (model e).Step σ₀ σ ∧ (model e).Terminal σ ∧ σ.x = ![2, 0] := by
  obtain ⟨σ, hr, ht, h⟩ := TermModel.reaches_terminal (model_enabled e) σ₀ h₀ hP
  refine ⟨σ, hr, ht, ?_⟩
  obtain ⟨-, -, hd, hta, hth, hdl⟩ := ht
  have hT : ∀ i, i ∉ σ.T := fun i hi => hth i hi (hta i hi)
  have h0 : σ.x 0 = 2 := by
    refine hd.2 0 fun i hi h0 => ?_
    obtain hi := (Finset.mem_union.mp hi).resolve_right (hT i)
    refine hdl i hi (show σ.x i.1 < tgt i.1 from ?_)
    rw [h.face i (Finset.mem_union_left _ hi), rhs, h.rows i hi, h0]
    norm_num [tgt]
  have h1 : σ.x 1 = 0 := by
    by_cases hf : ∀ i ∈ σ.W ∪ σ.T, i.1 ≠ 1
    · have h1 : σ.x 1 = -1 := hd.2 1 hf
      have := h.feas 1
      linarith
    · push Not at hf
      obtain ⟨i, hi, hi1⟩ := hf
      have hW := (Finset.mem_union.mp hi).resolve_right (hT i)
      have := h.face i hi
      rwa [rhs, h.rows i hW, hi1] at this
  ext j
  fin_cases j
  · simpa using h0
  · simpa using h1

/-- **Why the last clause of `QpFace` is needed.** The point is already the solution `(2, 0)`, but
`x₁` is a temporary frozen at its bound `0`. The state satisfies the invariant, is feasible and lies
on its face; still no run leads from it to a terminal state at `(2, 0)`. The machine must thaw `x₁`,
a departure must lower `q`, and `q` never rises again. A method needs a departure of zero length
here, which T3 excludes. Class: RULE-LEVEL (about the machine, in which a departure must lower `q`;
a concrete QP, no code path). -/
theorem frozen_at_bound_no_run (e : Fin 2 → ℝ) (he : e 1 = 0) :
    let z : MState (Fin 2 × Bool) (Fin 2 → ℝ) := ⟨∅, {(1, true)}, ![2, 0], false, none⟩
    (model e).Inv z ∧ (∀ i ∈ z.W ∪ z.T, z.x i.1 = rhs e i) ∧ (∀ j, 0 ≤ z.x j) ∧
      ¬ ∃ σ, Relation.ReflTransGen (model e).Step z σ ∧ (model e).Terminal σ ∧ σ.x = ![2, 0] := by
  intro z
  refine ⟨by simp [TermModel.Inv, model, z], by simp [z, rhs, he],
    by simp [z, Fin.forall_fin_two], ?_⟩
  rintro ⟨σ, hr, ht, hx⟩
  have hd : (model e).done z := by
    refine ⟨by simp [z, rhs, he], fun j hj => ?_⟩
    fin_cases j
    · simp [z, tgt]
    · exact absurd rfl (hj (1, true) (by simp [z]))
  have mono : ∀ a b, Relation.ReflTransGen (model e).Step a b →
      (model e).q b.x ≤ (model e).q a.x := by
    intro a b h
    induction h with
    | refl => exact le_rfl
    | tail _ h ih => exact (TermModel.step_q_le h).trans ih
  rcases Relation.ReflTransGen.cases_head hr with rfl | ⟨τ, h1, h2⟩
  · exact ht.2.2.2.2.1 (1, true) (by simp [z]) (by simp [model, z, tgt])
  · have hlt : (model e).q τ.x < (model e).q z.x := by
      cases h1 with
      | moveBlk _ h => exact absurd hd h
      | moveMin _ h => exact absurd hd h
      | add h => cases h
      | thawAppend _ _ _ hj hok =>
        simp only [z, Finset.mem_singleton] at hj; subst hj
        simp [model, z, tgt] at hok
      | append _ h => cases h
      | thawMove _ _ _ _ _ _ h => exact h
      | deleteMove _ _ _ _ _ h => simp [z] at h
    have hm := mono _ _ h2
    rw [hx] at hm
    exact absurd (hlt.trans_le' hm) (by simp [z])

/-- Both epochs of the run above start at states to which `model_reaches` applies. -/
theorem face_starts : QpFace s0.ep s0.ab ∧ QpFace s3.ep s3.ab := by
  constructor <;> constructor <;> simp [s0, s3, rhs, Fin.forall_fin_two]

end Witness

end TermRep

end QpKernelProofs
