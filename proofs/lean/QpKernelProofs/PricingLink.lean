import QpKernelProofs.PricingRestart
import QpKernelProofs.EntryLabels

/-!
# The pricing pass and the label model

`PricingRestart` describes one pricing pass (restarts, counts, which factors a result rests on) and
`Phase1Labels` all of phase 1 by its labels. This module maps the first into the second.

**The map.** `toP` maps a state of a pass, with the labels, the point and the violated set that
stand during the pass, to a state of the label model; `ev` maps an event of a pass to the events of
the label model: none for a multiplier solve that passes its test and for a solve that ends the pass
by a repair or an error, one for every other event.
* `run_iff_trace`: a run is a list of events (`Trace`), and nothing is lost.
* `trace_path`: the image of a run, event by event, is a path of the label model from the image of
  its first state to the image of its last.
* `trace_counts`, `tried_image`: the direction solves of the run are the tries of the path and the
  solves that failed; the tries are the same candidates in the same order; the restarts on new
  factors are the same.

**A sequence of passes** (`Passes`): passes joined by the label events between them, a repair that
cuts a pass included. `passes_work` and `entry_passes_work` use both models: the labels change
between passes, the label model keeps the size of the basis, so the bound of a pass holds for each
pass with the same `nx`. `passes_between`: the rules hold between two events, too.

The link goes one way. The label model has paths that are no run (`path_without_run`,
`endNone_without_run`), and its `refactor` event does not describe a restart that keeps the
ineligible set (`kept_set_no_refactor`).

Not modelled: the order in which the candidates are tried, as in `PricingRestart`: the statements
hold for every order; what makes a solve fail; refinement of a solve and solves repeated inside one
reaction to test new factors, which are not counted, as in `PricingRestart`; multiplier solves,
which are not counted either; that the factors a pass starts with are those the pass before it left;
an error, after which the label model has no event. How many steps, repairs and exit answers phase 1
makes is not bounded here, so neither is its total work.
-/

namespace QpKernelProofs

namespace PricingLink

open Phase1RT EntryLabels
open PricingRestart (PassState start restart Refac Step Run)

variable {L : Type*} [DecidableEq L]

/-! ### Runs with their events -/

/-- The events of a pass, with the candidate of every direction solve, also of one that fails. -/
inductive Op (L : Type*)
  | mult | skip (q : L) | accept (q : L) | none | refacPi | refacDir (q : L) | cutPi
  | cutDir (q : L)

/-- `PricingRestart.Step` with the name of the event (`step_iff`). -/
inductive OStep (clr : Bool) (C : ℕ → Finset L) : PassState L → Op L → PassState L → Prop
  | mult {s : PassState L} : s.mode = .needPi →
      OStep clr C s .mult { s with mode := .trying, piAt := some s.restarts }
  | skip {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      OStep clr C s (.skip q) { s with
        I := insert q s.I
        solves := s.solves + 1
        dirAt := Function.update s.dirAt q (some s.restarts) }
  | accept {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      OStep clr C s (.accept q) { s with
        mode := .accepted q
        solves := s.solves + 1
        dirAt := Function.update s.dirAt q (some s.restarts) }
  | none {s : PassState L} : s.mode = .trying → C s.restarts ⊆ s.I →
      OStep clr C s .none { s with mode := .noneLeft }
  | refacPi {s : PassState L} {e : ℕ} : s.mode = .needPi → Refac s.updated s.entry e →
      OStep clr C s .refacPi (restart clr s e 0)
  | refacDir {s : PassState L} {q : L} {e : ℕ} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      Refac s.updated s.entry e → OStep clr C s (.refacDir q) (restart clr s e 1)
  | cutPi {s : PassState L} : s.mode = .needPi → OStep clr C s .cutPi { s with mode := .cut }
  | cutDir {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      OStep clr C s (.cutDir q) { s with mode := .cut, solves := s.solves + 1 }

/-- A run with the list of its events. -/
inductive Trace (clr : Bool) (C : ℕ → Finset L) : PassState L → List (Op L) → PassState L → Prop
  | nil {s : PassState L} : Trace clr C s [] s
  | cons {s t u : PassState L} {o : Op L} {os : List (Op L)} :
      OStep clr C s o t → Trace clr C t os u → Trace clr C s (o :: os) u

variable {clr : Bool} {C : ℕ → Finset L} {s t : PassState L} {os : List (Op L)}

/-- The named events are the steps of `PricingRestart`, no more and no fewer. -/
theorem step_iff : Step clr C s t ↔ ∃ o, OStep clr C s o t := by
  constructor
  · intro h
    cases h with
    | mult a => exact ⟨_, .mult a⟩
    | skip a b c => exact ⟨_, .skip a b c⟩
    | accept a b c => exact ⟨_, .accept a b c⟩
    | none a b => exact ⟨_, .none a b⟩
    | refacPi a b => exact ⟨_, .refacPi a b⟩
    | refacDir a b c d => exact ⟨_, .refacDir a b c d⟩
    | cutPi a => exact ⟨_, .cutPi a⟩
    | cutDir a b c => exact ⟨_, .cutDir a b c⟩
  · rintro ⟨o, h⟩
    cases h with
    | mult a => exact .mult a
    | skip a b c => exact .skip a b c
    | accept a b c => exact .accept a b c
    | none a b => exact .none a b
    | refacPi a b => exact .refacPi a b
    | refacDir a b c d => exact .refacDir a b c d
    | cutPi a => exact .cutPi a
    | cutDir a b c => exact .cutDir a b c

/-- **Every run has a list of events, and every such list is a run.** -/
theorem run_iff_trace : Run clr C s t ↔ ∃ os, Trace clr C s os t := by
  constructor
  · intro h
    induction h using Relation.ReflTransGen.head_induction_on with
    | refl => exact ⟨[], .nil⟩
    | head h _ ih =>
      obtain ⟨o, ho⟩ := step_iff.mp h
      obtain ⟨os, hos⟩ := ih
      exact ⟨_, .cons ho hos⟩
  · rintro ⟨os, h⟩
    induction h with
    | nil => exact .refl
    | cons h _ ih => exact .head (step_iff.mpr ⟨_, h⟩) ih

/-! ### The map into the label model -/

section Map

variable {X V : Type*}

/-- The mode in the label model. It has no mode of its own for the multiplier solve, and a pass that
was cut is still pricing there until the repair that cut it is made. -/
def toMode : PricingRestart.Mode L → Phase1RT.Mode L
  | .needPi | .trying | .cut => .pricing
  | .accepted q => .picked q
  | .noneLeft => .noneLeft

/-- The candidate accepted, as a number. -/
def picks : PricingRestart.Mode L → ℕ
  | .accepted _ => 1
  | _ => 0

/-- **The map of states.** A pass changes neither the labels `st` nor the point, the violated set
and the record of removals, so these are parameters. The ineligible set is that of the pass. The
count is that of the label model: tries since the last restart, without a solve that failed. -/
def toP (st : L → Lab) (x : X) (v : V) (r : ℕ) (s : PassState L) : PState L X V :=
  ⟨st, x, v, s.I, toMode s.mode, s.I.card + picks s.mode, r⟩

/-- **The map of events.** -/
def ev : Op L → List (Ev L)
  | .mult | .cutPi | .cutDir _ => []
  | .skip q => [.skip q]
  | .accept q => [.pick q]
  | .none => [.endNone]
  | .refacPi | .refacDir _ => [.refactor]

/-- The image of a list of events. -/
def image (os : List (Op L)) : List (Ev L) := os.flatMap ev

/-- The candidates of a pass are labels that the rule prices: unpinned, nonbasic or superbasic. -/
def Priceable (pin : L → Prop) (st : L → Lab) (C : ℕ → Finset L) : Prop :=
  ∀ k, ∀ q ∈ C k, ¬ pin q ∧ ((∃ b, st q = .nonb b) ∨ st q = .super)

variable {pin struct : L → Prop} {st : L → Lab} {x : X} {v : V} {r : ℕ}

omit [DecidableEq L] in
/-- The start of a pass is mapped to the state in which phase 1 starts pricing. -/
theorem toP_start (u : Bool) (e : ℕ) : toP st x v r (start (L := L) u e) = startState st x v r := by
  simp [toP, start, startState, toMode, picks]

theorem path_app {a b c : PState L X V} {es fs : List (Ev L)} (h : Path clr pin struct a es b)
    (h' : Path clr pin struct b fs c) : Path clr pin struct a (es ++ fs) c := by
  induction h with
  | nil => exact h'
  | cons h1 _ ih => exact .cons h1 (ih h')

/-- One event of a pass is its image in the label model. -/
theorem step_path (hC : Priceable pin st C) {o : Op L} (h : OStep true C s o t) :
    Path true pin struct (toP st x v r s) (ev o) (toP st x v r t) := by
  cases h with
  | mult hm => simpa [toP, ev, hm, toMode, picks] using Path.nil
  | cutPi hm => simpa [toP, ev, hm, toMode, picks] using Path.nil
  | cutDir hm _ _ => simpa [toP, ev, hm, toMode, picks] using Path.nil
  | skip hm hq hn =>
    refine .cons ?_ .nil
    have := PStep.skip (clr := true) (pin := pin) (struct := struct) (s := toP st x v r s)
      (by simp [toP, hm, toMode]) hn (hC _ _ hq).1 (hC _ _ hq).2
    simpa [toP, hm, toMode, picks, Finset.card_insert_of_notMem hn] using this
  | accept hm hq hn =>
    refine .cons ?_ .nil
    have := PStep.pick (clr := true) (pin := pin) (struct := struct) (s := toP st x v r s)
      (by simp [toP, hm, toMode]) hn (hC _ _ hq).1 (hC _ _ hq).2
    simpa [toP, hm, toMode, picks] using this
  | none hm _ =>
    refine .cons ?_ .nil
    have := PStep.endNone (clr := true) (pin := pin) (struct := struct) (s := toP st x v r s)
      (by simp [toP, hm, toMode])
    simpa [toP, hm, toMode, picks] using this
  | refacPi hm _ =>
    refine .cons ?_ .nil
    have := PStep.refactor (clr := true) (pin := pin) (struct := struct) (s := toP st x v r s)
      (by simp [toP, hm, toMode])
    simpa [toP, toMode, picks, restart] using this
  | refacDir hm _ _ _ =>
    refine .cons ?_ .nil
    have := PStep.refactor (clr := true) (pin := pin) (struct := struct) (s := toP st x v r s)
      (by simp [toP, hm, toMode])
    simpa [toP, toMode, picks, restart] using this

/-- **A run of a pass is a path of the label model**, event by event: the path is the image of the
run's own events, from the image of its first state to the image of its last. So the labels stay as
they are, and the ineligible set, the accepted candidate and "none is left" are the same in both. A
run that was cut is included: its image ends in the state from which the repair is made. -/
theorem trace_path (hC : Priceable pin st C) (h : Trace true C s os t) :
    Path true pin struct (toP st x v r s) (image os) (toP st x v r t) := by
  induction h with
  | nil => exact .nil
  | cons h _ ih => exact path_app (step_path hC h) ih

/-! ### Counts -/

/-- The candidate of a direction solve that passed its test. -/
def Op.passed : Op L → Option L
  | .skip q | .accept q => some q
  | .mult | .none | .refacPi | .refacDir _ | .cutPi | .cutDir _ => Option.none

/-- The candidate of a direction solve that failed its test. -/
def Op.failed : Op L → Option L
  | .refacDir q | .cutDir q => some q
  | .mult | .skip _ | .accept _ | .none | .refacPi | .cutPi => Option.none

/-- The candidate of a try in the label model. -/
def tried : Ev L → Option L
  | .skip q | .pick q => some q
  | _ => Option.none

/-- One if the pass was cut. -/
def cuts : PricingRestart.Mode L → ℕ
  | .cut => 1
  | _ => 0

/-- The number of restarts on new factors in a list of events of the label model. -/
def refacs (es : List (Ev L)) : ℕ := es.countP fun | .refactor => true | _ => false

omit [DecidableEq L] in
/-- **The path tries the same candidates in the same order**, except those whose solve failed. -/
theorem tried_image (os : List (Op L)) :
    (image os).filterMap tried = os.filterMap Op.passed := by
  induction os with
  | nil => rfl
  | cons o os ih =>
    simp only [image, List.flatMap_cons, List.filterMap_append] at ih ⊢
    rw [ih]; cases o <;> simp [ev, tried, Op.passed, List.filterMap_cons]

omit [DecidableEq L] in
/-- The image stays inside one pass: it has no event of the exit route, no step and no repair. -/
theorem image_events (os : List (Op L)) : ∀ e ∈ image os,
    (∃ q, e = .skip q ∨ e = .pick q) ∨ e = .endNone ∨ e = .refactor := by
  intro e he
  obtain ⟨o, -, ho⟩ := List.mem_flatMap.mp he
  cases o <;> simp_all [ev]

/-- **The counts of the run are those of the path**: every restart is a `refactor` event, and the
direction solves are the tries of the path and the solves that failed. At most one solve fails for
each restart, and one more if the run was cut. -/
theorem trace_counts (h : Trace clr C s os t) :
    t.restarts = s.restarts + refacs (image os) ∧
    t.solves = s.solves + ((image os).filterMap tried).length + (os.filterMap Op.failed).length ∧
    (os.filterMap Op.failed).length ≤ refacs (image os) + cuts t.mode := by
  have cutEnd : ∀ {a b : PassState L} {os : List (Op L)}, Trace clr C a os b → a.mode = .cut →
      os = [] ∧ b = a := by
    intro a b os h ha
    cases h with
    | nil => exact ⟨rfl, rfl⟩
    | cons h _ => cases h <;> simp_all
  rw [tried_image]
  induction h with
  | nil => simp [image, refacs]
  | @cons a b c o os h h' ih =>
    obtain ⟨h1, h2, h3⟩ := ih
    have hi : refacs (image (o :: os)) = refacs (ev o) + refacs (image os) := by
      simp [image, refacs, List.countP_append]
    rw [hi]
    have hr : refacs (ev o) = match o with
        | .refacPi | .refacDir _ => 1
        | _ => 0 := by cases o <;> rfl
    rw [hr]
    simp only [List.filterMap_cons]
    cases h with
    | cutPi hm => obtain ⟨rfl, rfl⟩ := cutEnd h' rfl; simp [image, refacs, Op.passed, Op.failed]
    | cutDir hm _ _ =>
      obtain ⟨rfl, rfl⟩ := cutEnd h' rfl
      simp [image, refacs, Op.passed, Op.failed, cuts]
    | _ =>
      simp only [Op.passed, Op.failed, restart, List.length_cons] at h1 h2 h3 ⊢
      omega

/-- **The link for a whole pass**, in the form of `PricingRestart.Run`: the image of the
run's events `os` is a path, with the same restarts and the counted solves. -/
theorem run_link (hC : Priceable pin st C) {u : Bool} {e : ℕ} (h : Run true C (start u e) t) :
    ∃ os, Trace true C (start u e) os t ∧
      Path true pin struct (startState st x v r) (image os) (toP st x v r t) ∧
      t.restarts = refacs (image os) ∧
      t.solves = ((image os).filterMap tried).length + (os.filterMap Op.failed).length ∧
      (os.filterMap Op.failed).length ≤
        refacs (image os) + cuts t.mode := by
  obtain ⟨os, h⟩ := run_iff_trace.mp h
  obtain ⟨h1, h2, h3⟩ := trace_counts h
  have hp := trace_path (struct := struct) (x := x) (v := v) (r := r) hC h
  rw [toP_start] at hp
  exact ⟨os, h, hp, by simpa [start] using h1, by simpa [start] using h2, h3⟩

/-- A pass that was cut goes on, in the label model, with the repair that cut it. -/
theorem cut_then_repair (hC : Priceable pin st C) {u : Bool} {e : ℕ}
    (h : Trace true C (start u e) os t) (hm : t.mode = .cut) {J S : Finset L} {v' : V}
    (hr : RepairOk struct st J S) :
    Path true pin struct (startState st x v r) (image os ++ [.restart])
      (startState (repaired st J S) x v' (r + J.card)) := by
  rw [← toP_start u e]
  exact path_app (trace_path hC h) (.cons (.restart (by simp [toP, hm, toMode]) hr) .nil)

end Map

/-! ### A sequence of passes -/

section Sequence

variable {X V : Type*}

/-- The events of the label model that can occur outside a pass. `endNone` can occur in both ways: a
pass ends with it, and it comes without a pass if the violated set is empty at the start of an
iteration. The model does not check that the set is empty; this only allows more sequences. -/
def Between : Ev L → Prop
  | .skip _ | .pick _ | .refactor | .endBarred => False
  | _ => True

/-- **Phase 1 as a sequence of pricing passes.** `Passes s k n es w`: from `s` to `w` by the events
`es`, with `k` passes that make `n` direction solves together, failed ones included (not counted:
refinement, and solves repeated inside one reaction). Every pass is a run of `PricingRestart` from
the standing labels, on factors of any kind. -/
inductive Passes (bd : L → Bool → Prop) (pin struct : L → Prop) :
    PState L X V → ℕ → ℕ → List (Ev L) → PState L X V → Prop
  | nil {s : PState L X V} : Passes bd pin struct s 0 0 [] s
  /-- An event outside a pass. A step ends at a finite side. -/
  | event {s s' w : PState L X V} {e : Ev L} {k n : ℕ} {es : List (Ev L)} : Between e →
      PStep true pin struct s e s' → (e = .step → Lands bd s.st s'.st) →
      Passes bd pin struct s' k n es w → Passes bd pin struct s k n (e :: es) w
  /-- A pass that ends with an accepted candidate or with none left; an event follows. -/
  | pass {st : L → Lab} {x : X} {v : V} {r : ℕ} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
      {os : List (Op L)} {t : PassState L} {w : PState L X V} {k n : ℕ} {es : List (Ev L)} :
      Priceable pin st C → Trace true C (start u e) os t →
      ((∃ q, t.mode = .accepted q) ∨ t.mode = .noneLeft) →
      Passes bd pin struct (toP st x v r t) k n es w →
      Passes bd pin struct (startState st x v r) (k + 1) (t.solves + n) (image os ++ es) w
  /-- A pass that is cut by a repair. -/
  | cut {st : L → Lab} {x : X} {v v' : V} {r : ℕ} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
      {os : List (Op L)} {t : PassState L} {J S : Finset L} {w : PState L X V} {k n : ℕ}
      {es : List (Ev L)} :
      Priceable pin st C → Trace true C (start u e) os t → t.mode = .cut → RepairOk struct st J S →
      Passes bd pin struct (startState (repaired st J S) x v' (r + J.card)) k n es w →
      Passes bd pin struct (startState st x v r) (k + 1) (t.solves + n)
        (image os ++ .restart :: es) w
  /-- The last pass, stopped anywhere: by an error, or because the sequence is looked at there. -/
  | last {st : L → Lab} {x : X} {v : V} {r : ℕ} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
      {os : List (Op L)} {t : PassState L} :
      Priceable pin st C → Trace true C (start u e) os t →
      Passes bd pin struct (startState st x v r) 1 t.solves (image os) (toP st x v r t)
  /-- The last pass, when no allowed candidate is left but a barred one is: the solve ends.
  That a barred label exists is not checked. -/
  | barred {st : L → Lab} {x : X} {v : V} {r : ℕ} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
      {os : List (Op L)} {t : PassState L} :
      Priceable pin st C → Trace true C (start u e) os t → t.mode = .trying →
      C t.restarts ⊆ t.I →
      Passes bd pin struct (startState st x v r) 1 t.solves (image os ++ [.endBarred])
        { toP st x v r t with mode := .stopped }

variable {bd : L → Bool → Prop} {pin struct : L → Prop} {s w : PState L X V} {k n : ℕ}
  {es : List (Ev L)}

/-- The events counted between passes: a step, an abandoned exchange, a repair, a discarded answer,
a re-evaluation and a reset. `refactor` and `correct` also go back to pricing but are not counted:
the first stays inside a pass, the second comes before one. -/
def returns (es : List (Ev L)) : ℕ := es.countP fun
  | .step | .abandon | .restart | .discard | .reeval | .reset => true
  | _ => false

/-- A sequence of passes is a path of the label model in which every step ends at a finite side. -/
theorem passes_path (h : Passes bd pin struct s k n es w) :
    SidePath bd true pin struct s es w := by
  have app : ∀ {a b c : PState L X V} {es fs : List (Ev L)}, SidePath bd true pin struct a es b →
      SidePath bd true pin struct b fs c → SidePath bd true pin struct a (es ++ fs) c := by
    intro a b c es fs h h'
    induction h with
    | nil => exact h'
    | cons h1 h2 _ ih => exact .cons h1 h2 (ih h')
  have lift : ∀ {a b : PState L X V} {es : List (Ev L)}, Path true pin struct a es b →
      (∀ e ∈ es, e ≠ .step) → SidePath bd true pin struct a es b := by
    intro a b es h he
    induction h with
    | nil => exact .nil
    | cons h _ ih =>
      exact .cons h (fun h => absurd h (he _ List.mem_cons_self))
        (ih fun e h => he e (List.mem_cons_of_mem _ h))
  have img : ∀ {st : L → Lab} {x : X} {v : V} {r : ℕ} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
      {os : List (Op L)} {t : PassState L}, Priceable pin st C → Trace true C (start u e) os t →
      SidePath bd true pin struct (startState st x v r) (image os) (toP st x v r t) := by
    intro st x v r C u e os t hC h
    refine lift (toP_start (st := st) (x := x) (v := v) (r := r) u e ▸ trace_path hC h) ?_
    rintro e he rfl
    have := image_events os _ he
    simp at this
  induction h with
  | nil => exact .nil
  | event _ h hl _ ih => exact .cons h hl ih
  | pass hC h _ _ ih => exact app (img hC h) ih
  | cut hC h hm hr _ ih =>
    exact app (img hC h) (.cons (.restart (by simp [toP, hm, toMode]) hr) (by simp) ih)
  | last hC h => exact img hC h
  | barred hC h hm _ =>
    exact app (img hC h) (.cons (.endBarred (by simp [toP, hm, toMode])) (by simp) .nil)

omit [DecidableEq L] in
theorem returns_app (a b : List (Ev L)) : returns (a ++ b) = returns a + returns b :=
  List.countP_append

omit [DecidableEq L] in
theorem refacs_app (a b : List (Ev L)) : refacs (a ++ b) = refacs a + refacs b :=
  List.countP_append

omit [DecidableEq L] in
theorem returns_image (os : List (Op L)) : returns (image os) = 0 := by
  refine List.countP_eq_zero.mpr fun e he => ?_
  rcases image_events os e he with ⟨q, rfl | rfl⟩ | rfl | rfl <;> simp

/-- **Number of passes**: at most one more than the events counted by `returns`, and no more than
these if the sequence does not start in pricing. -/
theorem passes_le (h : Passes bd pin struct s k n es w) :
    (s.mode = .pricing → k ≤ returns es + 1) ∧ (s.mode ≠ .pricing → k ≤ returns es) := by
  induction h with
  | nil => simp
  | @event s s' w e k n es hb h _ _ ih =>
    have hc : ∀ e : Ev L, returns (e :: es) = returns [e] + returns es := fun e =>
      returns_app [e] es
    rw [hc]
    obtain ⟨h1, h2⟩ := ih
    by_cases hp : s'.mode = .pricing
    · have h1 := h1 hp
      cases h <;> simp_all [returns, Between] <;> omega
    · have h2 := h2 hp
      exact ⟨fun _ => by omega, fun _ => by omega⟩
  | pass _ _ hm _ ih =>
    refine ⟨fun _ => ?_, fun h => absurd rfl h⟩
    rw [returns_app, returns_image]
    have := ih.2 (by rcases hm with ⟨q, hm⟩ | hm <;> simp [toP, hm, toMode])
    omega
  | @cut _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ es _ _ _ _ _ ih =>
    refine ⟨fun _ => ?_, fun h => absurd rfl h⟩
    have hc : returns ((.restart : Ev L) :: es) = 1 + returns es := returns_app [.restart] es
    rw [returns_app, returns_image, hc]
    have := ih.1 rfl
    omega
  | last => exact ⟨fun _ => by omega, fun h => absurd rfl h⟩
  | barred => exact ⟨fun _ => by omega, fun h => absurd rfl h⟩

/-- The restarts and the direction solves of one pass, `nx` the number of labels not basic. -/
theorem pass_work [Fintype L] {nx m : ℕ} {st : L → Lab} {C : ℕ → Finset L} {u : Bool} {e : ℕ}
    {os : List (Op L)} {t : PassState L} (hC : Priceable pin st C) (hL : Fintype.card L = nx + m)
    (hB : num .basic st = m) (h : Trace true C (start u e) os t) :
    refacs (image os) ≤ 21 ∧ t.solves ≤ (refacs (image os) + 1) * nx := by
  have hr := run_iff_trace.mpr ⟨os, h⟩
  have h0 : t.restarts = refacs (image os) := by simpa [start] using (trace_counts h).1
  have h1 := PricingRestart.restarts_le hr
  have h2 := PricingRestart.solves_run (N := Finset.univ.filter fun l => ¬ st l = .basic)
    (fun k q hq => by rcases (hC k q hq).2 with ⟨b, h⟩ | h <;> simp [h]) hr
  have h3 : (Finset.univ.filter fun l => st l = .basic).card
      + (Finset.univ.filter fun l => ¬ st l = .basic).card = Fintype.card L := by
    rw [Finset.card_filter_add_card_filter_not]; rfl
  unfold num at hB
  rw [show (Finset.univ.filter fun l => ¬ st l = .basic).card = nx by omega, h0] at h2
  exact ⟨by rw [← h0]; split_ifs at h1 <;> omega, h2⟩

/-- **Work of phase 1, from both models.** Let the first labels satisfy the partition rule, with
every nonbasic label at a finite side, and let `m` of the `nx + m` labels be basic. Then:
* the partition rule, the finite sides and the size of the basis hold at the end `w`, which can lie
  inside a pass (`last`) (from the label model);
* there is at most one pass more than events counted by `returns`, and all passes together make at
  most `nx` direction solves for each pass and each restart on new factors (`refactor`), failed
  solves included (not counted: refinement, and solves repeated inside one reaction);
* there are at most 21 restarts on new factors for each pass (from the model of a pass), so at most
  `22 * nx` direction solves for each pass.
The label model alone counts no failed solve and does not bound the restarts on new factors. The
model of a pass has no labels that change, so alone it does not say that `nx` is the same in the
next pass. The number of events counted by `returns` is not bounded here.

The rules hold between two events as well: in one state after each beginning of the sequence by
`passes_between`, and in every such state by the theorems it uses. Inside a pass the labels do not
change. The sequence is one stay in phase 1. A return from phase 2 starts a new sequence, for whose
first labels the hypotheses have to be shown again. -/
theorem passes_work [Fintype L] {nx m : ℕ} (h : Passes bd pin struct s k n es w)
    (hs : s.mode = .pricing) (hP : PartOk pin struct s.st) (hS : SideIn bd s.st)
    (hL : Fintype.card L = nx + m) (hB : num .basic s.st = m) :
    (PartOk pin struct w.st ∧ SideIn bd w.st ∧ num .basic w.st = m) ∧
      k ≤ returns es + 1 ∧ n ≤ (k + refacs es) * nx ∧ refacs es ≤ 21 * k ∧
      n ≤ 22 * nx * (returns es + 1) := by
  have h1 := passes_path h
  have h2 := (passes_le h).1 hs
  have key : num .basic s.st = m → n ≤ (k + refacs es) * nx ∧ refacs es ≤ 21 * k := by
    clear hs hP hS hB h1 h2
    induction h with
    | nil => intro _; simp [refacs]
    | @event s s' w e k n es hb h _ _ ih =>
      intro hB
      have hc : refacs (e :: es) = refacs es := by
        have : refacs [e] = 0 := by cases e <;> simp_all [refacs, Between]
        rw [show e :: es = [e] ++ es from rfl, refacs_app, this, Nat.zero_add]
      rw [hc]
      exact ih ((basis_step h).trans hB)
    | pass hC h _ _ ih =>
      intro hB
      obtain ⟨a, b⟩ := pass_work hC hL hB h
      obtain ⟨c, d⟩ := ih hB
      rw [refacs_app]
      exact ⟨by nlinarith, by omega⟩
    | @cut _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ es hC h _ hr _ ih =>
      intro hB
      obtain ⟨a, b⟩ := pass_work hC hL hB h
      obtain ⟨c, d⟩ := ih ((repair_count hr).1.trans hB)
      have hc : refacs ((.restart : Ev L) :: es) = refacs es :=
        (refacs_app [.restart] es).trans (Nat.zero_add _)
      rw [refacs_app, hc]
      exact ⟨by nlinarith, by omega⟩
    | last hC h =>
      intro hB
      obtain ⟨a, b⟩ := pass_work hC hL hB h
      exact ⟨by rwa [Nat.add_comm], by omega⟩
    | barred hC h _ _ =>
      intro hB
      obtain ⟨a, b⟩ := pass_work hC hL hB h
      have hc : refacs [(.endBarred : Ev L)] = 0 := rfl
      rw [refacs_app, hc]
      exact ⟨by rwa [Nat.add_comm], by omega⟩
  obtain ⟨h3, h4⟩ := key hB
  refine ⟨⟨(part_path h1.path hP (by simp [hs])).1, path_sides h1 hS,
    (basis_path h1.path).trans hB⟩, h2, h3, h4, h3.trans ?_⟩
  calc (k + refacs es) * nx ≤ (22 * (returns es + 1)) * nx := Nat.mul_le_mul_right _ (by omega)
    _ = 22 * nx * (returns es + 1) := by ring

/-- **The rules at the end and the bound on the direction solves from arbitrary inherited labels**,
through the entry of a solve; `hbox` says that both sides of a pinned label are finite. The solves
are counted as in `passes_work`: failed direction solves are included; multiplier solves, refinement
and solves repeated inside one reaction are not, and neither is the work of the entry. The number of
events counted by `returns` is not bounded here. -/
theorem entry_passes_work [Fintype L] {nx m rep : ℕ} {st₀ st : L → Lab} {x : X} {v : V}
    (hbox : ∀ l b, pin l → bd l b) (h : Entry pin struct bd m st₀ st rep)
    (hp : Passes bd pin struct (startState st x v rep) k n es w) (hL : Fintype.card L = nx + m) :
    (PartOk pin struct w.st ∧ SideIn bd w.st ∧ num .basic w.st = m) ∧
      n ≤ 22 * nx * (returns es + 1) := by
  obtain ⟨h1, -, h2⟩ := entry_part hbox h
  obtain ⟨h3, -, -, -, h4⟩ := passes_work hp rfl h1 (entry_sides hbox h) hL h2
  exact ⟨h3, h4⟩

/-- A path of steps that end at finite sides can be cut after any number of events. -/
theorem side_split {a : List (Ev L)} : ∀ {s : PState L X V} {b : List (Ev L)},
    SidePath bd true pin struct s (a ++ b) w →
    ∃ u, SidePath bd true pin struct s a u ∧ SidePath bd true pin struct u b w := by
  induction a with
  | nil => exact fun h => ⟨_, .nil, h⟩
  | cons e a ih =>
    intro s b h
    cases h with
    | cons h1 h2 h3 =>
      obtain ⟨u, h4, h5⟩ := ih h3
      exact ⟨u, .cons h1 h2 h4, h5⟩

/-- **The rules hold between two events**, not only at the end: after any number of events `a` of a
sequence of passes there is a state `u`, reached from `s` by `a`, from which the other events lead
to `w`, and the rules hold in `u`. The events and the two ends do not determine the labels of `u`,
and the statement is about one such `u`; that the rules hold in every state reached by `a` follows
in the same way from `part_path`, `path_sides` and `basis_path`. Inside a pass the labels do not
change. -/
theorem passes_between [Fintype L] {m : ℕ} {a b : List (Ev L)}
    (h : Passes bd pin struct s k n (a ++ b) w) (hs : s.mode = .pricing)
    (hP : PartOk pin struct s.st) (hS : SideIn bd s.st) (hB : num .basic s.st = m) :
    ∃ u, SidePath bd true pin struct s a u ∧ SidePath bd true pin struct u b w ∧
      PartOk pin struct u.st ∧ SideIn bd u.st ∧ num .basic u.st = m := by
  obtain ⟨u, h1, h2⟩ := side_split (passes_path h)
  exact ⟨u, h1, h2, (part_path h1.path hP (by simp [hs])).1, path_sides h1 hS,
    (basis_path h1.path).trans hB⟩

end Sequence

/-! ### Instances -/

/-- The run of `PricingRestart.restarted_run`, with its image: candidate `0` is skipped, the solve
for `1` fails, the pass starts again and ends with none left. Four solves are three tries and one
failed solve. -/
theorem restarted_image :
    ∃ os t, Trace true (fun _ => ({0, 1} : Finset (Fin 2))) (start true 1) os t ∧
      image os = [.skip 0, .refactor, .skip 0, .skip 1, .endNone] ∧ t.mode = .noneLeft ∧
      t.solves = 4 ∧ (os.filterMap Op.failed) = [1] := by
  refine ⟨[.mult, .skip 0, .refacDir 1, .mult, .skip 0, .skip 1, .none], _,
    .cons (.mult rfl) (.cons (.skip rfl (by decide) (by decide)) (.cons (.refacDir (e := 1) rfl
    (by decide) (by decide) ⟨by decide, by decide, by decide⟩) (.cons (.mult rfl) (.cons (.skip rfl
    (by decide) (by decide)) (.cons (.skip rfl (by decide) (by decide)) (.cons (.none rfl
    (by decide)) .nil)))))), rfl, rfl, rfl, rfl⟩

/-- **The counts cannot be padded**: over one label, a state with no restart and two or more
direction solves is not the end of any run, so it has no events and no image. A path that goes round
by the exit route to try the label again is not an image either (`image_events`). -/
theorem no_run_many_solves {C : ℕ → Finset (Fin 1)} {u : Bool} {e : ℕ} {t : PassState (Fin 1)}
    (hr : t.restarts = 0) (hs : 2 ≤ t.solves) : ¬ ∃ os, Trace true C (start u e) os t := by
  intro h
  have := PricingRestart.solves_run (N := Finset.univ) (fun _ => Finset.subset_univ _)
    (run_iff_trace.mpr h)
  simp [hr] at this; omega

omit [DecidableEq L] in
theorem priceable_const {pin : L → Prop} {st : L → Lab} {N : Finset L}
    (h : ∀ q ∈ N, ¬ pin q ∧ ((∃ b, st q = .nonb b) ∨ st q = .super)) :
    Priceable pin st fun _ => N := fun _ => h

/-- **A sequence of four passes** that uses a failed solve, a restart, a repair that cuts a pass, a
bound flip, an exchange, a pass with none left, a re-evaluation and the end. Labels: structurals
`0`, `2`, `3`, slack `1`; `3` is pinned and `0` has no upper side. All hypotheses of `passes_work`
hold, with `nx = 3` and `m = 1`.
Pass 1 (candidates `1`, `2`): `2` is skipped, the solve for `1` fails, new factors, `2` is skipped
again, the solve for `1` fails again and a repair replaces `0` by the slack `1`. Pass 2 (`0`, `2`):
`0` is skipped, `2` flips. Pass 3: `0` enters for `1`. Pass 4: `1` is skipped, none is left. Eight
solves.
Not used: an abandoned exchange, a superbasic at its own bound, a failed multiplier solve, a barred
label, a reset, a discarded answer, a correction, an error, a change of the point, more than one
restart in a pass. -/
theorem sequence_example :
    let pin : Fin 4 → Prop := fun l => l = 3
    let struct : Fin 4 → Prop := fun l => l ≠ 1
    let bd : Fin 4 → Bool → Prop := fun l b => ¬ (l = 0 ∧ b = true)
    let st : Fin 4 → Lab := ![.basic, .nonb false, .nonb true, .nonb false]
    PartOk pin struct st ∧ SideIn bd st ∧ num .basic st = 1 ∧
      ∃ w : PState (Fin 4) Unit Unit, Passes bd pin struct (startState st () () 0) 4 8
        [.skip 2, .refactor, .skip 2, .restart, .skip 0, .pick 2, .step, .pick 0, .step, .skip 1,
          .endNone, .reeval, .endNone, .stop] w ∧
        w.st = ![.basic, .nonb false, .nonb false, .nonb false] ∧ w.mode = .stopped := by
  intro pin struct bd st
  refine ⟨by unfold PartOk; decide, by unfold SideIn; decide, by decide, ?_⟩
  -- the labels after the repair, the flip and the exchange
  let st₁ := repaired st {0} {1}
  let st₂ := Function.update st₁ 2 (.nonb !true)
  let st₃ := Function.update (Function.update st₂ 0 .basic) 1 (.nonb false)
  have t1 : ∃ t, Trace true (fun _ => ({1, 2} : Finset (Fin 4))) (start true 5)
      [.mult, .skip 2, .refacDir 1, .mult, .skip 2, .cutDir 1] t ∧ t.mode = .cut ∧ t.solves = 4 :=
    ⟨_, .cons (.mult rfl) (.cons (.skip rfl (by decide) (by decide)) (.cons (.refacDir (e := 1) rfl
      (by decide) (by decide) ⟨by decide, by decide, by decide⟩) (.cons (.mult rfl) (.cons
      (.skip rfl (by decide) (by decide)) (.cons (.cutDir rfl (by decide) (by decide)) .nil))))),
      rfl, rfl⟩
  have t2 : ∃ t, Trace true (fun _ => ({0, 2} : Finset (Fin 4))) (start false 1)
      [.mult, .skip 0, .accept 2] t ∧ t.mode = .accepted 2 ∧ t.solves = 2 :=
    ⟨_, .cons (.mult rfl) (.cons (.skip rfl (by decide) (by decide)) (.cons (.accept rfl
      (by decide) (by decide)) .nil)), rfl, rfl⟩
  have t3 : ∃ t, Trace true (fun _ => ({0} : Finset (Fin 4))) (start false 1)
      [.mult, .accept 0] t ∧ t.mode = .accepted 0 ∧ t.solves = 1 :=
    ⟨_, .cons (.mult rfl) (.cons (.accept rfl (by decide) (by decide)) .nil), rfl, rfl⟩
  have t4 : ∃ t, Trace true (fun _ => ({1} : Finset (Fin 4))) (start true 1)
      [.mult, .skip 1, .none] t ∧ t.mode = .noneLeft ∧ t.solves = 1 :=
    ⟨_, .cons (.mult rfl) (.cons (.skip rfl (by decide) (by decide)) (.cons (.none rfl
      (by decide)) .nil)), rfl, rfl⟩
  have l2 : LStep 2 st₁ st₂ := .flip (by decide)
  have l3 : LStep 0 st₂ st₃ := .exchange (.inr (by decide)) (by decide)
  have b2 : Lands bd st₁ st₂ := by unfold Lands; decide
  have b3 : Lands bd st₂ st₃ := by unfold Lands; decide
  obtain ⟨t1, r1, m1, n1⟩ := t1
  obtain ⟨t2, r2, m2, n2⟩ := t2
  obtain ⟨t3, r3, m3, n3⟩ := t3
  obtain ⟨t4, r4, m4, n4⟩ := t4
  have q5 : Passes bd pin struct (startState st₃ () () 1) 0 0 [.endNone, .stop]
      ({ startState st₃ () () 1 with mode := .stopped } : PState (Fin 4) Unit Unit) :=
    .event (e := .endNone) trivial (.endNone rfl) (by simp)
      (.event (e := .stop) trivial (.stop rfl) (by simp) .nil)
  have q4 := Passes.pass (bd := bd) (struct := struct) (st := st₃) (x := ()) (v := ()) (r := 1)
    (priceable_const (pin := pin) (by decide)) r4 (.inr m4)
    (.event (e := .reeval) trivial (.reeval (x' := ()) (v' := ())
      (by simp [toP, m4, toMode])) (by simp) q5)
  have q3 := Passes.pass (bd := bd) (struct := struct) (st := st₂) (x := ()) (v := ()) (r := 1)
    (priceable_const (pin := pin) (by decide)) r3 (.inl ⟨_, m3⟩)
    (.event (e := .step) trivial (.step (x' := ()) (v' := ()) (by simp [toP, m3, toMode])
      l3) (fun _ => b3) q4)
  have q2 := Passes.pass (bd := bd) (struct := struct) (st := st₁) (x := ()) (v := ()) (r := 1)
    (priceable_const (pin := pin) (by decide)) r2 (.inl ⟨_, m2⟩)
    (.event (e := .step) trivial (.step (x' := ()) (v' := ()) (by simp [toP, m2, toMode])
      l2) (fun _ => b2) q3)
  have q1 := Passes.cut (bd := bd) (struct := struct) (st := st) (x := ()) (v := ()) (r := 0)
    (priceable_const (pin := pin) (by decide)) r1 m1
    (J := {0}) (S := {1}) ⟨by decide, by decide, by decide, by decide⟩ q2
  rw [n1, n2, n3, n4] at q1
  exact ⟨_, q1, by decide, rfl⟩

/-! ### Where the models differ -/

/-- **If a restart keeps the ineligible set, it is not a `refactor` event** (RULE-LEVEL, about the
value `clr = false`, which serves the comparison only; the rule in force empties `I`, and the label
model follows it). With `I` kept and not empty, no `refactor` event leads to the image of the new
state, because that event empties `I`. So `ev` does not map this restart to a path between the
images of the two states. When a pass restarts, these two images are equal, so the path without
events joins them, but it does not show the restart. -/
theorem kept_set_no_refactor {X V : Type*} {b : Bool} {pin struct : L → Prop} {st : L → Lab} {x : X}
    {v : V} {r e j : ℕ} (hI : s.I.Nonempty) :
    ¬ PStep b pin struct (toP st x v r s) .refactor (toP st x v r (restart false s e j)) := by
  intro h
  generalize ht : toP st x v r (restart false s e j) = p at h
  cases h with
  | refactor _ =>
    have := congrArg PState.I ht
    simp [toP, restart] at this
    exact hI.ne_empty this

/-- **`Priceable` is needed** (LOGICAL COUNTERMODEL: the rule prices no basic label). The image
of a run that skips a basic label is no path. The instance shows the part "not basic" only. -/
theorem basic_candidate_no_path {X V : Type*} {pin struct : Fin 1 → Prop} (x : X) (v : V) :
    ∃ os t, Trace true (fun _ => ({0} : Finset (Fin 1))) (start true 1) os t ∧
      ¬ Path true pin struct (startState (fun _ => .basic) x v 0) (image os)
        (toP (fun _ => .basic) x v 0 t) := by
  refine ⟨[.mult, .skip 0], _, .cons (.mult rfl) (.cons (.skip rfl (by decide) (by decide)) .nil),
    ?_⟩
  intro h
  cases h with
  | cons h _ => cases h with | skip _ _ _ h => simp [startState] at h

/-- **The label model does not limit the restarts on new factors** (LOGICAL COUNTERMODEL to the
converse; the run model follows the rule). From every start there is a path that refactorizes 22
times inside one pass. It is not the image of a run: the ladder allows at most 21. -/
theorem path_without_run {X V : Type*} {pin struct : L → Prop} {st : L → Lab} {x : X} {v : V}
    {r : ℕ} (u : Bool) (e : ℕ) :
    Path true pin struct (startState st x v r) (List.replicate 22 .refactor)
        (startState st x v r) ∧
      ¬ ∃ os t, Trace true C (start u e) os t ∧ image os = List.replicate 22 .refactor := by
  refine ⟨?_, ?_⟩
  · suffices h : ∀ n, Path true pin struct (startState st x v r) (List.replicate n .refactor)
        (startState st x v r) from h 22
    intro n
    induction n with
    | zero => exact .nil
    | succ n ih => exact .cons (.refactor rfl) ih
  · rintro ⟨os, t, h, hi⟩
    have h1 := (trace_counts h).1
    have h2 := PricingRestart.restarts_le (run_iff_trace.mpr ⟨os, h⟩)
    rw [hi] at h1
    simp [refacs, start] at h1
    split_ifs at h2 <;> omega

/-- **A pass cannot end with none left while a candidate is untried; the label model allows it**
(LOGICAL COUNTERMODEL to the converse; here the run model follows the rule). `p` and `q` are
candidates that the rule prices; the path skips `p` and answers "none left" without trying `q`. The
label model has no set of candidates: if `p` were the only one, this path would be the image of a
run. -/
theorem endNone_without_run {X V : Type*} {pin struct : L → Prop} {st : L → Lab} {x : X} {v : V}
    {C : ℕ → Finset L} {r : ℕ} {p q : L} (hpq : p ≠ q) (hC : Priceable pin st C) (hp : p ∈ C 0)
    (hq : q ∈ C 0) (u : Bool) (e : ℕ) :
    (∃ w, Path true pin struct (startState st x v r) [.skip p, .endNone] w) ∧
      ¬ ∃ os t, Trace true C (start u e) os t ∧ image os = [.skip p, .endNone] := by
  refine ⟨⟨_, .cons (.skip rfl (by simp [startState]) (hC 0 p hp).1 (hC 0 p hp).2)
    (.cons (.endNone rfl) .nil)⟩, ?_⟩
  rintro ⟨os, t, h, hi⟩
  -- a state that ends with none left has all candidates in `I`
  have key : ∀ {a b : PassState L} {os : List (Op L)}, Trace true C a os b →
      refacs (image os) = 0 → .endNone ∈ image os →
      ∀ l ∈ C a.restarts, l ∈ a.I ∨ .skip l ∈ image os := by
    intro a b os h
    induction h with
    | nil => intro _ h; simp [image] at h
    | @cons a b c o os h _ ih =>
      intro h0 h1 l hl
      have hi : image (o :: os) = ev o ++ image os := rfl
      rw [hi] at h0 h1 ⊢
      rw [show refacs (ev o ++ image os) = refacs (ev o) + refacs (image os) from
        List.countP_append] at h0
      cases h with
      | none _ hs => exact .inl (hs hl)
      | refacPi => simp [ev, refacs] at h0
      | refacDir => simp [ev, refacs] at h0
      | mult => simpa [ev] using ih (by omega) (by simpa [ev] using h1) l hl
      | cutPi => simpa [ev] using ih (by omega) (by simpa [ev] using h1) l hl
      | cutDir => simpa [ev] using ih (by omega) (by simpa [ev] using h1) l hl
      | accept =>
        have := ih (by omega) (by simpa [ev] using h1) l hl
        simpa [ev] using this
      | @skip q' =>
        rcases ih (by omega) (by simpa [ev] using h1) l hl with h | h
        · rcases Finset.mem_insert.mp h with rfl | h
          · exact .inr (by simp [ev])
          · exact .inl h
        · exact .inr (by simp [h])
  have := key h (by rw [hi]; rfl) (by rw [hi]; simp) q hq
  rw [hi] at this
  simp [start] at this
  exact hpq this.symm

end PricingLink

end QpKernelProofs
