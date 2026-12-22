import QpKernelProofs.VecNorm

/-!
# Phase 1: label moves, the number of superbasics, and the ineligible set

Two discrete models of phase 1 of a two-phase active-set method.

**Labels.** Every variable (structural or slack) is basic, superbasic, nonbasic at one of its two
sides, or frozen as a temporary. A nonbasic slack at a side means that its row is a working row with
that active side; a nonbasic structural sits on that bound. So the label state determines the basis
`B` and the working set `W` with its active sides, and a change of labels is a change of `(B, W)`.

**Pricing.** A pricing pass tries candidates one by one. A candidate that is tried and cannot move
joins the ineligible set `I` and is not tried again until `I` is cleared. Two passes are separated
by a step, a re-evaluation of the exit tests, a discarded exit answer, a reset, or a restart after a
repair. A pass also starts again, with `I` cleared, when new factors of the same basis are accepted
during it. A reset always clears `I`. After an eligible pass the next pass sees different labels, or a
repair has removed a label since.

Not modelled: reduced costs, the ratio test, step lengths, which candidate is eligible, which
columns a repair picks, which labels are barred from the basis after repeated removals, a solve that
ends with an error, how the two sides of a variable are compared (`pin` is given), and
termination of phase 1. A cycle of zero-length steps is possible in the model. -/

namespace QpKernelProofs

namespace Phase1RT

/-- The label of a variable. `nonb true` is "at its upper side". -/
inductive Lab
  | basic | super | nonb (up : Bool) | temp
  deriving DecidableEq

variable {L : Type*} [DecidableEq L]

/-! ### Label moves -/

/-- A phase-1 step that moves the variable `q`, by its effect on the labels. -/
inductive LStep (q : L) : (L → Lab) → (L → Lab) → Prop
  /-- `q`, nonbasic or superbasic, enters the basis; the basic `v` leaves to one of its sides. -/
  | exchange {st : L → Lab} {v : L} {side : Bool} :
      ((∃ b, st q = .nonb b) ∨ st q = .super) → st v = .basic →
      LStep q st (Function.update (Function.update st q .basic) v (.nonb side))
  /-- A nonbasic `q` reaches its opposite side. -/
  | flip {st : L → Lab} {b : Bool} : st q = .nonb b → LStep q st (Function.update st q (.nonb !b))
  /-- A superbasic `q` reaches its own bound, or its own breakpoint. -/
  | own {st : L → Lab} {side : Bool} : st q = .super →
      LStep q st (Function.update st q (.nonb side))

/-- The labels after a repair that removes the columns `J` and inserts the slacks `S`. -/
def repaired (st : L → Lab) (J S : Finset L) : L → Lab :=
  fun l => if l ∈ J then .super else if l ∈ S then .basic else st l

/-- What a repair may do: remove a nonempty set of basic structurals and insert as many slacks, none
of them basic before. `struct l` says that `l` is a structural variable. -/
structure RepairOk (struct : L → Prop) (st : L → Lab) (J S : Finset L) : Prop where
  removed : J.Nonempty
  out : ∀ l ∈ J, struct l ∧ st l = .basic
  ins : ∀ l ∈ S, ¬ struct l ∧ st l ≠ .basic
  card : S.card = J.card

/-- The labels after an exchange is abandoned although its step was taken: the nonbasic entering
variable `q` becomes superbasic. Applied to the old labels: BEFORE the paired repair, or, when the
solve ends with a status while the exchange is in progress, to the labels it returns. In both cases
only if the step had positive length; all other old labels stand. -/
def relabel (st : L → Lab) (q : L) : L → Lab := Function.update st q .super

/-- Phase 1 is re-entered: every temporary becomes superbasic. -/
def reenter (st : L → Lab) : L → Lab := fun l => if st l = .temp then .super else st l

section Count

variable [Fintype L]

/-- Number of variables with label `c`. -/
def num (c : Lab) (st : L → Lab) : ℕ := (Finset.univ.filter fun l => st l = c).card

omit [DecidableEq L] in
theorem num_eq_sum (c : Lab) (st : L → Lab) : num c st = ∑ l, if st l = c then 1 else 0 := by
  simp [num]

/-- Relabelling one variable. -/
theorem num_update (c : Lab) (st : L → Lab) (q : L) (a : Lab) :
    num c (Function.update st q a) + (if st q = c then 1 else 0)
      = num c st + if a = c then 1 else 0 := by
  simp only [num_eq_sum]
  rw [← Finset.add_sum_erase _ _ (Finset.mem_univ q),
    ← Finset.add_sum_erase (a := q) _ (fun l => if st l = c then 1 else 0) (Finset.mem_univ q)]
  have : ∑ l ∈ Finset.univ.erase q, (if Function.update st q a l = c then 1 else 0)
      = ∑ l ∈ Finset.univ.erase q, if st l = c then 1 else 0 :=
    Finset.sum_congr rfl fun l hl => by rw [Function.update_of_ne (Finset.ne_of_mem_erase hl)]
  rw [this, Function.update_self]
  omega

/-- **Steps**: the basis keeps its size, and the number of superbasics is unchanged when `q` was
nonbasic and falls by one when `q` was superbasic. -/
theorem step_count {q : L} {st st' : L → Lab} (h : LStep q st st') :
    num .basic st' = num .basic st ∧
      num .super st' + (if st q = .super then 1 else 0) = num .super st := by
  cases h with
  | @exchange v side hq hv =>
    have hvq : v ≠ q := by rintro rfl; rcases hq with ⟨b, h⟩ | h <;> simp [h] at hv
    have a1 := num_update .basic (Function.update st q .basic) v (.nonb side)
    have a2 := num_update .basic st q .basic
    have b1 := num_update .super (Function.update st q .basic) v (.nonb side)
    have b2 := num_update .super st q .basic
    rw [Function.update_of_ne hvq, hv] at a1 b1
    rcases hq with ⟨b, h⟩ | h <;> simp [h] at a1 a2 b1 b2 ⊢ <;> omega
  | @flip b hq =>
    have a := num_update .basic st q (.nonb !b)
    have b' := num_update .super st q (.nonb !b)
    simp [hq] at a b' ⊢; omega
  | @own side hq =>
    have a := num_update .basic st q (.nonb side)
    have b := num_update .super st q (.nonb side)
    simp [hq] at a b ⊢; omega

/-- **Repair**: the basis keeps its size; the removed columns join the superbasics, and the inserted
slacks that were superbasic leave them. -/
theorem repair_count {struct : L → Prop} {st : L → Lab} {J S : Finset L}
    (h : RepairOk struct st J S) :
    num .basic (repaired st J S) = num .basic st ∧
      num .super (repaired st J S) + (S.filter fun l => st l = .super).card
        = num .super st + J.card := by
  have hd : Disjoint J S := Finset.disjoint_left.mpr fun l h1 h2 => (h.ins l h2).1 (h.out l h1).1
  have e1 : ∀ c, num c st = (J.filter fun l => st l = c).card + (S.filter fun l => st l = c).card
      + ((Finset.univ \ (J ∪ S)).filter fun l => st l = c).card := fun c => by
    rw [num, ← Finset.card_union_of_disjoint (Finset.disjoint_filter_filter hd),
      ← Finset.filter_union, ← Finset.card_union_of_disjoint
        (Finset.disjoint_filter_filter Finset.disjoint_sdiff), ← Finset.filter_union]
    simp
  have e2 : ∀ c, num c (repaired st J S) = (if c = .super then J.card else 0)
      + (if c = .basic then S.card else 0)
      + ((Finset.univ \ (J ∪ S)).filter fun l => st l = c).card := fun c => by
    have hJ : (J.filter fun l => repaired st J S l = c).card
        = if c = .super then J.card else 0 := by
      rw [Finset.filter_congr (q := fun _ => c = .super) fun l hl => by
        simp [repaired, hl, eq_comm]]
      split_ifs with hc <;> simp [hc]
    have hS : (S.filter fun l => repaired st J S l = c).card
        = if c = .basic then S.card else 0 := by
      rw [Finset.filter_congr (q := fun _ => c = .basic) fun l hl => by
        simp [repaired, hl, Finset.disjoint_right.mp hd hl, eq_comm]]
      split_ifs with hc <;> simp [hc]
    have hR : (Finset.univ \ (J ∪ S)).filter (fun l => repaired st J S l = c)
        = (Finset.univ \ (J ∪ S)).filter fun l => st l = c :=
      Finset.filter_congr fun l hl => by
        simp only [Finset.mem_sdiff, Finset.mem_union, not_or] at hl
        simp [repaired, hl.2.1, hl.2.2]
    rw [← hJ, ← hS, ← hR, num, ← Finset.card_union_of_disjoint (Finset.disjoint_filter_filter hd),
      ← Finset.filter_union, ← Finset.card_union_of_disjoint
        (Finset.disjoint_filter_filter Finset.disjoint_sdiff), ← Finset.filter_union]
    simp
  have j1 : (J.filter fun l => st l = .basic) = J :=
    Finset.filter_true_of_mem fun l hl => (h.out l hl).2
  have j2 : (J.filter fun l => st l = .super) = ∅ :=
    Finset.filter_false_of_mem fun l hl => by simp [(h.out l hl).2]
  have s1 : (S.filter fun l => st l = .basic) = ∅ :=
    Finset.filter_false_of_mem fun l hl => (h.ins l hl).2
  have h1 := e1 .basic; have h2 := e2 .basic; have h3 := e1 .super; have h4 := e2 .super
  rw [j1, s1] at h1
  rw [j2] at h3
  simp at h1 h2 h3 h4
  have := h.card
  omega

/-- **Abandonment** makes one nonbasic variable superbasic. -/
theorem relabel_count {st : L → Lab} {q : L} {b : Bool} (hq : st q = .nonb b) :
    num .basic (relabel st q) = num .basic st ∧ num .super (relabel st q) = num .super st + 1 := by
  have a := num_update .basic st q .super
  have b' := num_update .super st q .super
  simp [hq] at a b'
  exact ⟨a, b'⟩

omit [DecidableEq L] in
/-- **Re-entry** makes every temporary superbasic. -/
theorem reenter_count (st : L → Lab) :
    num .basic (reenter st) = num .basic st ∧
      num .super (reenter st) = num .super st + num .temp st := by
  constructor
  · unfold num reenter
    congr 1; ext l
    cases h : st l <;> simp [h]
  · simp only [num_eq_sum, ← Finset.sum_add_distrib]
    refine Finset.sum_congr rfl fun l _ => ?_
    unfold reenter
    cases h : st l <;> simp

/-- One event of phase 1, with what it can add to the number of superbasics. An abandonment occurs
only together with the repair that caused it, and is applied first. -/
inductive LEvent (struct : L → Prop) : (L → Lab) → ℕ → (L → Lab) → Prop
  | step {st st' : L → Lab} {q : L} : LStep q st st' → LEvent struct st 0 st'
  | repair {st : L → Lab} {J S : Finset L} : RepairOk struct st J S →
      LEvent struct st J.card (repaired st J S)
  | abandon {st : L → Lab} {q : L} {b : Bool} {J S : Finset L} : st q = .nonb b →
      RepairOk struct (relabel st q) J S →
      LEvent struct st (1 + J.card) (repaired (relabel st q) J S)
  | reentry {st : L → Lab} : LEvent struct st (num .temp st) (reenter st)

/-- **The number of superbasics** never rises at a step, and rises at a repair by at most the number
of removed columns, at an abandonment by at most one more, and at a re-entry by the number of
temporaries. The basis keeps its size at every event. -/
theorem superbasic_count {struct : L → Prop} {st st' : L → Lab} {g : ℕ}
    (h : LEvent struct st g st') :
    num .basic st' = num .basic st ∧ num .super st' ≤ num .super st + g := by
  cases h with
  | step h => have := step_count h; exact ⟨this.1, by omega⟩
  | repair h => have := repair_count h; exact ⟨this.1, by omega⟩
  | abandon hq h =>
    have h1 := relabel_count hq
    have h2 := repair_count h
    exact ⟨h2.1.trans h1.1, by omega⟩
  | reentry => have := reenter_count st; exact ⟨this.1, this.2.le⟩

/-- Over a run: the superbasics at the end number at most those at the start plus the gains. -/
theorem superbasic_run {struct : L → Prop} {st : ℕ → L → Lab} {g : ℕ → ℕ} {N : ℕ}
    (h : ∀ t < N, LEvent struct (st t) (g t) (st (t + 1))) :
    num .super (st N) ≤ num .super (st 0) + ∑ t ∈ Finset.range N, g t := by
  induction N with
  | zero => simp
  | succ N ih =>
    have h1 := ih fun t ht => h t (by omega)
    have h2 := (superbasic_count (h N (by omega))).2
    rw [Finset.sum_range_succ]
    omega

end Count

/-- **The order case, net effect** (RULE-LEVEL counterexample to "the number of superbasics ends
unchanged", counted from before the abandonment). The slack `1` of a working row is priced and
moves, the exchange is abandoned, and the paired repair removes the basic structural `0` and inserts
that same slack. Seen from before the abandonment the superbasics rise by ONE (`0 → 1`); only the
repair taken alone leaves their number unchanged (`1 → 1`). -/
theorem order_case_net :
    ∃ st : Fin 2 → Lab, st 1 = .nonb false ∧
      RepairOk (fun l => l = 0) (relabel st 1) {0} {1} ∧
      num .super st = 0 ∧ num .super (relabel st 1) = 1 ∧
      num .super (repaired (relabel st 1) {0} {1}) = 1 :=
  ⟨![.basic, .nonb false], by decide, ⟨by decide, by decide, by decide, by decide⟩, by decide,
    by decide, by decide⟩

/-- RULE-LEVEL counterexample to the other order: the relabelling takes the slack out of the basis
again, which then has one column too few. -/
theorem reverse_order_breaks_basis :
    ∃ st : Fin 2 → Lab, num .basic st = 1 ∧
      num .basic (relabel (repaired st {0} {1}) 1) = 0 :=
  ⟨![.basic, .nonb false], by decide, by decide⟩

/-! ### Pinned labels -/

/-- `st` and `st'` are the same up to the side of pinned nonbasic labels. `pin l` says that the two
sides of `l` coincide on the kernel's box (`lo = up`), whatever box a single step is clamped to.
Both kinds of variable are treated alike: for a pinned structural the two sides are one point, and
for a pinned slack (an equality row) they are one active side with one right-hand side. So
equivalent label states have the same basis, the same working set and the same values of the
nonbasic variables. -/
def LEqv (pin : L → Prop) (st st' : L → Lab) : Prop :=
  ∀ l, st l = st' l ∨ pin l ∧ (∃ b, st l = .nonb b) ∧ ∃ b, st' l = .nonb b

omit [DecidableEq L] in
theorem leqv_equivalence (pin : L → Prop) : Equivalence (LEqv pin) where
  refl _ _ := Or.inl rfl
  symm h l := (h l).imp Eq.symm fun ⟨hp, h1, h2⟩ => ⟨hp, h2, h1⟩
  trans h h' l := by
    rcases h l with e | ⟨hp, h1, h2⟩
    · rw [e]; exact h' l
    · rcases h' l with e | ⟨_, _, h3⟩
      · exact Or.inr ⟨hp, h1, e ▸ h2⟩
      · exact Or.inr ⟨hp, h1, h3⟩

/-! ### Labels with a zero-width box -/

/-- **The partition rule for pinned labels.** `pin l` says that the box of `l` has zero width: a
fixed, snapped or trust-region-pinned structural, or the slack of an equality row. No pinned label is
superbasic or temporary, and a pinned structural is not basic either, so it is nonbasic. An
equality row's slack may be basic. -/
def PartOk (pin struct : L → Prop) (st : L → Lab) : Prop :=
  ∀ l, pin l → st l ≠ .super ∧ st l ≠ .temp ∧ (struct l → st l ≠ .basic)

omit [DecidableEq L] in
/-- Under the rule a pinned structural is nonbasic. -/
theorem pinned_structural_nonbasic {pin struct : L → Prop} {st : L → Lab}
    (h : PartOk pin struct st) {l : L} (hp : pin l) (hs : struct l) : ∃ b, st l = .nonb b := by
  obtain ⟨h1, h2, h3⟩ := h l hp
  have h3 := h3 hs
  cases e : st l <;> simp_all

/-- A step of an unpinned `q` keeps the rule; a pinned label that leaves the basis becomes
nonbasic. -/
theorem step_part {pin struct : L → Prop} {q : L} {st st' : L → Lab} (h : LStep q st st')
    (hq : ¬ pin q) (hP : PartOk pin struct st) : PartOk pin struct st' := by
  intro l hl
  have hlq : l ≠ q := by rintro rfl; exact hq hl
  have h0 := hP l hl
  cases h with
  | @exchange v side _ _ =>
    by_cases hv : l = v
    · subst hv; simp
    · rwa [Function.update_of_ne hv, Function.update_of_ne hlq]
  | flip _ => rwa [Function.update_of_ne hlq]
  | own _ => rwa [Function.update_of_ne hlq]

/-- A repair keeps the rule: it removes basic structurals only, which are unpinned, and inserts
slacks as basic, which an equality row's slack may be. -/
theorem repaired_part {pin struct : L → Prop} {st : L → Lab} {J S : Finset L}
    (h : RepairOk struct st J S) (hP : PartOk pin struct st) :
    PartOk pin struct (repaired st J S) := by
  intro l hl
  have h0 := hP l hl
  have hJ : l ∉ J := fun hj => h0.2.2 (h.out l hj).1 (h.out l hj).2
  by_cases hS : l ∈ S
  · simp [repaired, hJ, hS, (h.ins l hS).1]
  · simpa [repaired, hJ, hS] using h0

/-- An abandoned exchange keeps the rule: the entering variable was a candidate, so it is
unpinned. -/
theorem relabel_part {pin struct : L → Prop} {q : L} {st : L → Lab} (hq : ¬ pin q)
    (hP : PartOk pin struct st) : PartOk pin struct (relabel st q) := by
  intro l hl
  have hlq : l ≠ q := by rintro rfl; exact hq hl
  simpa [relabel, Function.update_of_ne hlq] using hP l hl

omit [DecidableEq L] in
/-- A re-entry keeps the rule, because no temporary is pinned. That the rule, with this clause, holds
at the end of phase 2 is the hypothesis `hP`; the label moves of phase 2 are not modelled. -/
theorem reenter_part {pin struct : L → Prop} {st : L → Lab} (hP : PartOk pin struct st) :
    PartOk pin struct (reenter st) := by
  intro l hl
  have h0 := hP l hl
  simpa [reenter, h0.2.1] using h0

/-- **A re-basis that ranges over all basic and superbasic columns breaks the rule** (RULE-LEVEL
counterexample). Label `0` is
the basic slack of an equality row, label `1` a superbasic structural. Exchanging the two labels keeps
the size of the basis and every nonbasic label, and makes the equality row's slack superbasic. Such
a re-basis has to leave pinned slacks out of the columns that may become superbasic. -/
theorem rebasis_breaks_part :
    ∃ (pin struct : Fin 2 → Prop) (st st' : Fin 2 → Lab), PartOk pin struct st ∧
      num .basic st' = num .basic st ∧ num .super st' = num .super st ∧
      (∀ l b, st l = .nonb b ↔ st' l = .nonb b) ∧ ¬ PartOk pin struct st' := by
  refine ⟨fun l => l = 0, fun l => l = 1, ![.basic, .super], ![.super, .basic], ?_, by decide,
    by decide, ?_, ?_⟩
  · rintro l rfl; simp
  · intro l b; fin_cases l <;> simp
  · intro h; exact (h 0 rfl).1 rfl

/-! ### The pricing machine -/

/-- Where the control is: pricing; a candidate was found eligible and its step is due; the pass
ended with no eligible candidate and the exit route is running; the solve ended. -/
inductive Mode (L : Type*)
  | pricing | picked (q : L) | noneLeft | stopped

/-- The pricing state. `x`, `viol`: the stored point and the violated set, opaque. `solves`:
direction solves in the current pass since it last started again. `rep`: labels removed by repair so
far in this solve, removals made before phase 1 included. -/
structure PState (L X V : Type*) where
  st : L → Lab
  x : X
  viol : V
  I : Finset L
  mode : Mode L
  solves : ℕ
  rep : ℕ

/-- Event names. -/
inductive Ev (L : Type*)
  | skip (q : L) | pick (q : L) | endNone | endBarred | step | abandon | restart | refactor
  | correct | discard | reeval | reset | stop

/-- The events that finish a pricing pass. -/
def Ev.EndsPass : Ev L → Prop
  | .pick _ | .endNone | .endBarred => True
  | _ => False

/-- The transitions. A pinned label (a fixed variable, or the slack of an equality row) is never a
candidate, nonbasic or superbasic. Every event that returns to pricing clears `I`; for a reset move
on the exit route this is the rule `clr = true`. The value `clr = false` (a reset clears `I` only if
the point or the violated set changed) serves only the countermodel `reset_must_clear`. -/
inductive PStep {X V : Type*} (clr : Bool) (pin struct : L → Prop) :
    PState L X V → Ev L → PState L X V → Prop
  /-- A candidate is tried and is not eligible. -/
  | skip {s : PState L X V} {q : L} : s.mode = .pricing → q ∉ s.I →
      ¬ pin q → ((∃ b, s.st q = .nonb b) ∨ s.st q = .super) →
      PStep clr pin struct s (.skip q) { s with I := insert q s.I, solves := s.solves + 1 }
  /-- A candidate is tried and is eligible. -/
  | pick {s : PState L X V} {q : L} : s.mode = .pricing → q ∉ s.I →
      ¬ pin q → ((∃ b, s.st q = .nonb b) ∨ s.st q = .super) →
      PStep clr pin struct s (.pick q) { s with mode := .picked q, solves := s.solves + 1 }
  /-- No candidate is left, or no violation is left and no candidate is tried: the exit answer. -/
  | endNone {s : PState L X V} : s.mode = .pricing →
      PStep clr pin struct s .endNone { s with mode := .noneLeft }
  /-- No allowed candidate is left but a barred one is: the solve ends. -/
  | endBarred {s : PState L X V} : s.mode = .pricing →
      PStep clr pin struct s .endBarred { s with mode := .stopped }
  /-- The step of the eligible candidate; the point may or may not move. -/
  | step {s : PState L X V} {q : L} {st' : L → Lab} {x' : X} {v' : V} : s.mode = .picked q →
      LStep q s.st st' → PStep clr pin struct s .step ⟨st', x', v', ∅, .pricing, 0, s.rep⟩
  /-- The step was taken but the exchange is abandoned for a repair of the old basis; `st₀` is the
  old labels, with `q` made superbasic if it was nonbasic and moved. -/
  | abandon {s : PState L X V} {q : L} {st₀ : L → Lab} {x' : X} {v' : V} {J S : Finset L} :
      s.mode = .picked q → (st₀ = s.st ∨ (∃ b, s.st q = .nonb b) ∧ st₀ = relabel s.st q) →
      RepairOk struct st₀ J S →
      PStep clr pin struct s .abandon ⟨repaired st₀ J S, x', v', ∅, .pricing, 0, s.rep + J.card⟩
  /-- A repair while pricing or right after a committed step: the iteration starts again. -/
  | restart {s : PState L X V} {v' : V} {J S : Finset L} : s.mode = .pricing →
      RepairOk struct s.st J S →
      PStep clr pin struct s .restart ⟨repaired s.st J S, s.x, v', ∅, .pricing, 0, s.rep + J.card⟩
  /-- A solve of the pass fails its test and new factors of the same basis are accepted: the pass
  starts again from the multiplier solve. `solves` counts from there; how often this can happen in
  one pass is not limited here. -/
  | refactor {s : PState L X V} : s.mode = .pricing →
      PStep clr pin struct s .refactor ⟨s.st, s.x, s.viol, ∅, .pricing, 0, s.rep⟩
  /-- A move at the start of an iteration, before any candidate is tried, that changes the point
  only. -/
  | correct {s : PState L X V} {x' : X} {v' : V} : s.mode = .pricing → s.solves = 0 →
      PStep clr pin struct s .correct ⟨s.st, x', v', ∅, .pricing, 0, s.rep⟩
  /-- A repair between the exit answer and acting on it: the answer is discarded. -/
  | discard {s : PState L X V} {x' : X} {v' : V} {J S : Finset L} : s.mode = .noneLeft →
      RepairOk struct s.st J S →
      PStep clr pin struct s .discard ⟨repaired s.st J S, x', v', ∅, .pricing, 0, s.rep + J.card⟩
  /-- The exit tests are evaluated again on fresh factors, possibly at the same point. -/
  | reeval {s : PState L X V} {x' : X} {v' : V} : s.mode = .noneLeft →
      PStep clr pin struct s .reeval ⟨s.st, x', v', ∅, .pricing, 0, s.rep⟩
  /-- A reset move at the tentative termination that changes the point or the violated set. -/
  | reset {s : PState L X V} {x' : X} {v' : V} : s.mode = .noneLeft → (x' ≠ s.x ∨ v' ≠ s.viol) →
      PStep clr pin struct s .reset ⟨s.st, x', v', ∅, .pricing, 0, s.rep⟩
  /-- A reset move that changes neither: its step length was zero. -/
  | resetSame {s : PState L X V} : s.mode = .noneLeft →
      PStep clr pin struct s .reset
        ⟨s.st, s.x, s.viol, if clr then ∅ else s.I, .pricing, 0, s.rep⟩
  /-- The answer is acted on. -/
  | stop {s : PState L X V} : s.mode = .noneLeft →
      PStep clr pin struct s .stop { s with mode := .stopped }

/-- A finite sequence of events. -/
inductive Path {X V : Type*} (clr : Bool) (pin struct : L → Prop) :
    PState L X V → List (Ev L) → PState L X V → Prop
  | nil {s : PState L X V} : Path clr pin struct s [] s
  | cons {s t u : PState L X V} {e : Ev L} {es : List (Ev L)} :
      PStep clr pin struct s e t → Path clr pin struct t es u → Path clr pin struct s (e :: es) u

variable {X V : Type*} {clr : Bool} {pin struct : L → Prop} {s t u : PState L X V}

/-- The invariant of a pass: the direction solves made are at most the candidates in `I`, plus the
eligible one; all of them are nonbasic or superbasic. -/
def PInv (s : PState L X V) : Prop :=
  (∀ l ∈ s.I, s.st l ≠ .basic) ∧
    match s.mode with
    | .picked q => s.solves ≤ s.I.card + 1 ∧ q ∉ s.I ∧ s.st q ≠ .basic
    | _ => s.solves ≤ s.I.card

theorem pinv_step {e : Ev L} (h : PStep clr pin struct s e t) (hI : PInv s) : PInv t := by
  obtain ⟨h1, h2⟩ := hI
  have hnb : ∀ q, ((∃ b, s.st q = .nonb b) ∨ s.st q = .super) → s.st q ≠ .basic := by
    rintro q (⟨b, h⟩ | h) <;> simp [h]
  cases h with
  | skip hm hq _ hc =>
    simp only [hm] at h2
    refine ⟨fun l hl => ?_, ?_⟩
    · rcases Finset.mem_insert.mp hl with rfl | hl
      · exact hnb _ hc
      · exact h1 l hl
    · simp only [hm]; rw [Finset.card_insert_of_notMem hq]; omega
  | pick hm hq _ hc => simp only [hm] at h2; exact ⟨h1, by simpa using h2, hq, hnb _ hc⟩
  | endNone hm => simp only [hm] at h2; exact ⟨h1, h2⟩
  | endBarred hm => simp only [hm] at h2; exact ⟨h1, h2⟩
  | stop hm => simp only [hm] at h2; exact ⟨h1, h2⟩
  | resetSame hm => refine ⟨?_, by simp⟩; cases clr <;> simp_all
  | _ => exact ⟨by simp, by simp⟩

theorem pinv_path {es : List (Ev L)} (h : Path clr pin struct s es t) (hI : PInv s) : PInv t := by
  induction h with
  | nil => exact hI
  | cons h _ ih => exact ih (pinv_step h hI)

/-- Every event keeps the size of the basis. -/
theorem basis_step [Fintype L] {e : Ev L} (h : PStep clr pin struct s e t) :
    num .basic t.st = num .basic s.st := by
  cases h with
  | step _ h => exact (step_count h).1
  | abandon _ h0 h =>
    refine (repair_count h).1.trans ?_
    rcases h0 with rfl | ⟨⟨b, hb⟩, rfl⟩
    · rfl
    · exact (relabel_count hb).1
  | restart _ h => exact (repair_count h).1
  | discard _ h => exact (repair_count h).1
  | _ => rfl

theorem basis_path [Fintype L] {es : List (Ev L)} (h : Path clr pin struct s es t) :
    num .basic t.st = num .basic s.st := by
  induction h with
  | nil => rfl
  | cons h _ ih => exact ih.trans (basis_step h)

/-- **Work of a pass** (a): with `nx + m` variables and `m` basic ones, at most `nx` direction solves
are made between two restarts of a pass on new factors. For a whole pass see `PricingRestart`.
Not counted: repeated solves for one candidate, and a direction solve that failed its test; with
that one the bound still holds (`failed_solve_counted`). -/
theorem solves_le [Fintype L] {es : List (Ev L)} {nx m : ℕ} (h : Path clr pin struct s es t)
    (hI : PInv s) (hL : Fintype.card L = nx + m) (hB : num .basic s.st = m) : t.solves ≤ nx := by
  obtain ⟨h1, h2⟩ := pinv_path h hI
  have hb := basis_path h
  have key : ∀ N : Finset L, (∀ l ∈ N, t.st l ≠ .basic) → N.card + m ≤ nx + m := fun N hN => by
    rw [← hL, ← hB, ← hb, num, ← Finset.card_union_of_disjoint]
    · exact Finset.card_le_univ _
    · exact Finset.disjoint_left.mpr fun l hl hl' => hN l hl (Finset.mem_filter.mp hl').2
  have k1 := key t.I h1
  cases hm : t.mode with
  | picked q =>
    simp only [hm] at h2
    have k2 := key (insert q t.I) fun l hl => by
      rcases Finset.mem_insert.mp hl with rfl | hl
      · exact h2.2.2
      · exact h1 l hl
    rw [Finset.card_insert_of_notMem h2.2.1] at k2
    omega
  | _ => simp only [hm] at h2; omega

/-- A direction solve that fails its test is within the bound as well: while a candidate is left, the
solves counted so far are fewer than `nx`. -/
theorem failed_solve_counted [Fintype L] {es : List (Ev L)} {nx m : ℕ} {q : L}
    (h : Path clr pin struct s es t) (hI : PInv s) (hL : Fintype.card L = nx + m)
    (hB : num .basic s.st = m) (hm : t.mode = .pricing) (hq : q ∉ t.I) (hp : ¬ pin q)
    (hc : (∃ b, t.st q = .nonb b) ∨ t.st q = .super) : t.solves + 1 ≤ nx :=
  solves_le (.cons (.pick hm hq hp hc) .nil : Path clr pin struct t _ _) (pinv_path h hI) hL
    ((basis_path h).trans hB)

/-- The events that leave `I` as it is or enlarge it. -/
def Ev.Keeps : Ev L → Prop
  | .skip _ | .pick _ | .endNone | .endBarred | .stop => True
  | _ => False

theorem keeps_sub {es : List (Ev L)} (h : Path clr pin struct s es t) (hk : ∀ e ∈ es, e.Keeps) :
    s.I ⊆ t.I := by
  induction h with
  | nil => exact subset_rfl
  | cons h _ ih =>
    refine subset_trans ?_ (ih fun e he => hk e (List.mem_cons_of_mem _ he))
    have := hk _ List.mem_cons_self
    cases h <;> simp_all [Ev.Keeps]

/-- **No candidate is tried twice** (a) until an event that can clear `I`: after a candidate was
skipped it stays in `I`, so it can be neither skipped nor picked. -/
theorem tried_once {es : List (Ev L)} {q : L} (h : PStep clr pin struct s (.skip q) t)
    (hp : Path clr pin struct t es u) (hk : ∀ e ∈ es, e.Keeps) (w : PState L X V) :
    ¬ PStep clr pin struct u (.skip q) w ∧ ¬ PStep clr pin struct u (.pick q) w := by
  have hq : q ∈ u.I := by
    refine keeps_sub hp hk ?_
    cases h
    exact Finset.mem_insert_self _ _
  constructor <;> intro h' <;> cases h' <;> contradiction

/-- Every step of an unpinned `q` changes the labels by more than the side of a pinned label, that
is, it changes the basis, the working set or its active sides: also when its length is zero. Only
the flip needs `q` unpinned (`pinned_flip_equivalent`). -/
theorem step_changes {q : L} {st st' : L → Lab} (h : LStep q st st') (hq : ¬ pin q) :
    ¬ LEqv pin st st' := by
  intro he
  have he := (he q).resolve_right fun h => hq h.1
  cases h with
  | @exchange v side h1 h2 =>
    have hvq : q ≠ v := by rintro rfl; rcases h1 with ⟨b, h⟩ | h <;> simp [h] at h2
    rw [Function.update_of_ne hvq, Function.update_self] at he
    rcases h1 with ⟨b, h⟩ | h <;> simp [h] at he
  | flip h => simp [h] at he
  | own h => simp [h] at he

/-- **After an eligible pass** (b): when pricing next resumes, or at any later moment of that next
pass, the labels are not equivalent to those of the eligible pass, OR a repair has removed a label
since. The second case cannot be dropped (`state_recurs`). -/
theorem next_pass_differs {es : List (Ev L)} {q : L} (h : PStep clr pin struct s (.pick q) t)
    (hp : Path clr pin struct t es u) (hes : ∀ e ∈ es, ¬ e.EndsPass) (hu : u.mode = .pricing) :
    ¬ LEqv pin s.st u.st ∨ s.rep < u.rep := by
  have hpin : ¬ pin q := by cases h; assumption
  have key : ∀ {t u : PState L X V} {es : List (Ev L)}, Path clr pin struct t es u →
      (∀ e ∈ es, ¬ e.EndsPass) →
      (s.rep < t.rep ∨ s.rep = t.rep ∧
        (t.mode = .picked q ∧ t.st = s.st ∨ t.mode = .pricing ∧ ¬ LEqv pin s.st t.st)) →
      (s.rep < u.rep ∨ s.rep = u.rep ∧
        (u.mode = .picked q ∧ u.st = s.st ∨ u.mode = .pricing ∧ ¬ LEqv pin s.st u.st)) := by
    intro t u es hp
    induction hp with
    | nil => exact fun _ h => h
    | cons h _ ih =>
      intro hes h0
      refine ih (fun e he => hes e (List.mem_cons_of_mem _ he)) ?_
      have hne := hes _ List.mem_cons_self
      cases h with
      | skip hm _ _ _ =>
        rcases h0 with h0 | ⟨h0, ⟨h1, _⟩ | h1⟩
        · exact Or.inl h0
        · rw [hm] at h1; cases h1
        · exact Or.inr ⟨h0, Or.inr h1⟩
      | pick => exact absurd trivial hne
      | endNone => exact absurd trivial hne
      | endBarred => exact absurd trivial hne
      | step hm hl =>
        rcases h0 with h0 | ⟨h0, ⟨h1, h2⟩ | ⟨h1, _⟩⟩
        · exact Or.inl h0
        · rw [hm] at h1
          cases h1
          exact Or.inr ⟨h0, Or.inr ⟨rfl, h2 ▸ step_changes hl hpin⟩⟩
        · rw [hm] at h1; cases h1
      | abandon _ _ hr => left; have := hr.removed.card_pos; simp only; omega
      | restart _ hr => left; have := hr.removed.card_pos; simp only; omega
      | discard _ hr => left; have := hr.removed.card_pos; simp only; omega
      | correct hm _ =>
        rcases h0 with h0 | ⟨h0, ⟨h1, _⟩ | h1⟩
        · exact Or.inl h0
        · rw [hm] at h1; cases h1
        · exact Or.inr ⟨h0, Or.inr ⟨rfl, h1.2⟩⟩
      | refactor hm =>
        rcases h0 with h0 | ⟨h0, ⟨h1, _⟩ | h1⟩
        · exact Or.inl h0
        · rw [hm] at h1; cases h1
        · exact Or.inr ⟨h0, Or.inr ⟨rfl, h1.2⟩⟩
      | reeval hm => rcases h0 with h0 | ⟨_, ⟨h1, _⟩ | ⟨h1, _⟩⟩ <;> simp_all
      | reset hm _ => rcases h0 with h0 | ⟨_, ⟨h1, _⟩ | ⟨h1, _⟩⟩ <;> simp_all
      | resetSame hm => rcases h0 with h0 | ⟨_, ⟨h1, _⟩ | ⟨h1, _⟩⟩ <;> simp_all
      | stop hm => rcases h0 with h0 | ⟨_, ⟨h1, _⟩ | ⟨h1, _⟩⟩ <;> simp_all
  have h0 : s.rep = t.rep ∧ t.mode = .picked q ∧ t.st = s.st := by cases h; exact ⟨rfl, rfl, rfl⟩
  rcases key hp hes (Or.inr ⟨h0.1, Or.inl h0.2⟩) with h | ⟨_, ⟨h, _⟩ | h⟩
  · exact Or.inr h
  · rw [hu] at h; cases h
  · exact Or.inl h.2

/-- **Between two passes** (c), (d), under the rule that a reset always clears `I`: after a pass
that ended, the very next event, if pricing resumes at all, is a step (committed or abandoned) when
the pass found an eligible candidate, and a discard, a re-evaluation or a reset when it found none;
and that event leaves `I` empty. So between two clearings at most one pass ends with no eligible
candidate, and `I` is empty at the start of every pass that follows an ended one. -/
theorem pass_separated {e : Ev L} {es : List (Ev L)} (h : PStep true pin struct s e t)
    (he : e.EndsPass) (hp : Path true pin struct t es u) (hu : u.mode = .pricing) :
    ∃ e' es' m, es = e' :: es' ∧ PStep true pin struct t e' m ∧ Path true pin struct m es' u ∧
      m.I = ∅ ∧ m.solves = 0 ∧
      ((∃ q, e = .pick q) ∧ (e' = .step ∨ e' = .abandon) ∨
        e = .endNone ∧ (e' = .discard ∨ e' = .reeval ∨ e' = .reset)) := by
  have hstop : ∀ {a b : PState L X V} {es : List (Ev L)}, Path true pin struct a es b →
      a.mode = .stopped → b.mode = .stopped := by
    intro a b es hp ha
    cases hp with
    | nil => exact ha
    | cons h _ => cases h <;> simp_all
  cases h with
  | skip => exact he.elim
  | step => exact he.elim
  | abandon => exact he.elim
  | restart => exact he.elim
  | refactor => exact he.elim
  | correct => exact he.elim
  | discard => exact he.elim
  | reeval => exact he.elim
  | reset => exact he.elim
  | resetSame => exact he.elim
  | stop => exact he.elim
  | endBarred => have := hstop hp rfl; rw [hu] at this; cases this
  | pick =>
    cases hp with
    | nil => cases hu
    | @cons _ m _ e' es' h' hp' =>
      refine ⟨e', es', m, rfl, h', hp', ?_⟩
      cases h' <;> simp_all
  | endNone =>
    cases hp with
    | nil => cases hu
    | @cons _ m _ e' es' h' hp' =>
      refine ⟨e', es', m, rfl, h', hp', ?_⟩
      cases h' with
      | stop => have := hstop hp' rfl; rw [hu] at this; cases this
      | _ => simp_all

/-- **A pass that did not end** (c) starts again only after a repair, which adds to the count of
labels removed, or after new factors of the same basis were accepted, which changes neither the
labels nor the point. Both clear `I`. Restarts after a repair are bounded by the bound on that count;
restarts on new factors by the length of the ladder of factorizations (`PricingRestart`). A pass cut
short at its first direction solve has `solves = 0` and is not covered by the hypothesis `hs`. -/
theorem cut_short_by_restart {e : Ev L} (h : PStep clr pin struct s e t) (hm : s.mode = .pricing)
    (hs : 0 < s.solves) (ht : t.solves = 0) :
    t.I = ∅ ∧ (e = .restart ∧ s.rep < t.rep ∨
      e = .refactor ∧ t.st = s.st ∧ t.x = s.x ∧ t.viol = s.viol ∧ t.rep = s.rep) := by
  cases h with
  | restart _ hr => have := hr.removed.card_pos; exact ⟨rfl, .inl ⟨rfl, by simp only; omega⟩⟩
  | refactor => exact ⟨rfl, .inr ⟨rfl, rfl, rfl, rfl, rfl⟩⟩
  | _ => simp_all

/-- **Phase 1 keeps the partition rule**: along any sequence of phase-1 events no pinned label
becomes superbasic, and no pinned structural becomes basic. The re-basis at a warm start is not one
of these events (`rebasis_breaks_part`). -/
theorem part_path {es : List (Ev L)} (h : Path clr pin struct s es t) (hP : PartOk pin struct s.st)
    (hq : ∀ q, s.mode = .picked q → ¬ pin q) :
    PartOk pin struct t.st ∧ ∀ q, t.mode = .picked q → ¬ pin q := by
  induction h with
  | nil => exact ⟨hP, hq⟩
  | cons h _ ih =>
    have key : ∀ {s t : PState L X V} {e : Ev L}, PStep clr pin struct s e t →
        PartOk pin struct s.st → (∀ q, s.mode = .picked q → ¬ pin q) →
        PartOk pin struct t.st ∧ ∀ q, t.mode = .picked q → ¬ pin q := by
      intro s t e h hP hq
      cases h with
      | skip hm _ _ _ => exact ⟨hP, hq⟩
      | pick _ _ hp _ => exact ⟨hP, fun q h => by cases h; exact hp⟩
      | step hm hl => exact ⟨step_part hl (hq _ hm) hP, by simp⟩
      | abandon hm h0 hr =>
        refine ⟨repaired_part hr ?_, by simp⟩
        rcases h0 with rfl | ⟨_, rfl⟩
        · exact hP
        · exact relabel_part (hq _ hm) hP
      | restart _ hr => exact ⟨repaired_part hr hP, by simp⟩
      | discard _ hr => exact ⟨repaired_part hr hP, by simp⟩
      | _ => exact ⟨hP, by simp⟩
    obtain ⟨h1, h2⟩ := key h hP hq
    exact ih h1 h2

/-! ### Why the statements are worded as they are (countermodels about the rules) -/

/-- **Flipping a pinned label changes nothing** (RULE-LEVEL counterexample to pricing such a label).
The labels differ as written, but they are
equivalent: same point, same working set. A rule that priced such a label could take steps for ever
without changing the state. -/
theorem pinned_flip_equivalent :
    ∃ (pin : Fin 1 → Prop) (st st' : Fin 1 → Lab),
      pin 0 ∧ LStep 0 st st' ∧ st' ≠ st ∧ LEqv pin st st' :=
  ⟨fun _ => True, fun _ => .nonb false, _, trivial, .flip rfl, by decide,
    fun l => Or.inr ⟨trivial, ⟨false, rfl⟩, ⟨true, by fin_cases l; rfl⟩⟩⟩

/-- **The state of an eligible pass can recur in the very next pass** (RULE-LEVEL counterexample to
"the next pass starts from other labels, another point or another violated set"). Variables: a
superbasic structural `0`, the basic slack `1` of a row, a nonbasic structural `2`. The first pass
skips `2` and picks `0`; a zero-length step exchanges `0` for the slack; a repair of the new basis
removes `0` and puts the slack back. Labels, point, violated set and `I` are those the first pass
started from, with no cycle of steps: one step and one repair. Only the count of removals has
changed. The first pass also attains the bound `nx = 2` on direction solves. -/
theorem state_recurs :
    ∃ s t : PState (Fin 3) Unit Unit, PInv s ∧ s.mode = .pricing ∧ num .basic s.st = 1 ∧
      Path true (fun _ => False) (fun l => l ≠ 1) s [.skip 2, .pick 0, .step, .restart] t ∧
      t.st = s.st ∧ t.x = s.x ∧ t.viol = s.viol ∧ t.I = s.I ∧ t.mode = s.mode ∧
      t.rep = s.rep + 1 ∧
      ∃ m, Path true (fun _ => False) (fun l => l ≠ 1) s [.skip 2, .pick 0] m ∧ m.solves = 2 := by
  let st : Fin 3 → Lab := ![.super, .basic, .nonb false]
  have p1 := PStep.skip (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨st, (), (), ∅, .pricing, 0, 0⟩) (q := 2) rfl (by simp) id (Or.inl ⟨false, rfl⟩)
  have p2 := PStep.pick (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨st, (), (), {2}, .pricing, 1, 0⟩) (q := 0) rfl (by decide) id (Or.inr rfl)
  have p3 := PStep.step (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨st, (), (), {2}, .picked 0, 2, 0⟩) (x' := ()) (v' := ()) rfl
    (LStep.exchange (v := 1) (side := false) (Or.inr rfl) rfl)
  have p4 := PStep.restart (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨Function.update (Function.update st 0 .basic) 1 (.nonb false), (), (), ∅,
      .pricing, 0, 0⟩)
    (v' := ()) (J := {0}) (S := {1}) rfl ⟨by decide, by decide, by decide, by decide⟩
  refine ⟨_, _, ⟨by simp, by simp⟩, rfl, by decide, .cons p1 (.cons p2 (.cons p3 (.cons p4 .nil))),
    by decide, rfl, rfl, rfl, rfl, rfl, _, .cons p1 (.cons p2 .nil), rfl⟩

/-- **A reset must clear `I` by rule, not only through a change of the point** (RULE-LEVEL
counterexample to the weaker rule). If it clears `I`
only when the point or the violated set changed, a reset move of length zero leaves `I` as it was: a
second pass ends with no eligible candidate, without a clearing between the two and without trying
anything. -/
theorem reset_must_clear :
    ∃ s a b c : PState (Fin 3) Unit Unit, PInv s ∧ s.I = {0} ∧
      PStep false (fun _ => False) (fun l => l ≠ 1) s .endNone a ∧
      PStep false (fun _ => False) (fun l => l ≠ 1) a .reset b ∧
      PStep false (fun _ => False) (fun l => l ≠ 1) b .endNone c ∧
      a.I = {0} ∧ b.I = {0} ∧ c.I = {0} ∧ c.solves = 0 :=
  ⟨⟨![.super, .basic, .nonb false], (), (), {0}, .pricing, 1, 0⟩, _, _, _,
    ⟨by decide, by simp⟩, rfl, .endNone rfl, .resetSame rfl, .endNone rfl, rfl, rfl, rfl, rfl⟩

/-- **A pass can also be cut short** (RULE-LEVEL counterexample to "two tries of one candidate are
separated by a step, a re-evaluation, a discard or a reset"). A direction solve that fails its
residual test can cause a refactorization that ends in a repair; the iteration starts again and
tries the same candidate, with no step, re-evaluation, discard or reset in between
(`cut_short_by_restart`). -/
theorem interrupted_pass :
    ∃ s t : PState (Fin 3) Unit Unit, PInv s ∧
      Path true (fun _ => False) (fun l => l ≠ 1) s [.skip 2, .restart, .skip 2] t := by
  let st : Fin 3 → Lab := ![.basic, .nonb true, .nonb false]
  have p1 := PStep.skip (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨st, (), (), ∅, .pricing, 0, 0⟩) (q := 2) rfl (by simp) id (Or.inl ⟨false, rfl⟩)
  have p2 := PStep.restart (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨st, (), (), {2}, .pricing, 1, 0⟩) (v' := ()) (J := {0}) (S := {1}) rfl
    ⟨by decide, by decide, by decide, by decide⟩
  have p3 := PStep.skip (X := Unit) (V := Unit) (clr := true)
    (pin := fun _ => False) (struct := fun l : Fin 3 => l ≠ 1)
    (s := ⟨repaired st {0} {1}, (), (), ∅, .pricing, 0, 1⟩) (q := 2) rfl (by simp) id
    (Or.inl ⟨false, by decide⟩)
  exact ⟨_, _, ⟨by simp, by simp⟩, .cons p1 (.cons p2 (.cons p3 .nil))⟩

end Phase1RT

end QpKernelProofs
