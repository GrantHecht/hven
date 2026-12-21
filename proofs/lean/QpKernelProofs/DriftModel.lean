import Mathlib.Basic.Real.Basic
import Mathlib.Data.Fintype.BigOperators
import Mathlib.Tactic

/-!
# Drift control: one machine for the protocol, the checks and the exit

An abstract machine of how a two-phase active-set kernel keeps the drift of its
working rows small, and three groups of theorems about its runs.

The kernel stores the iterate `x`. A working row should sit at its target; the computed distance
from the target is the row's DRIFT. Drift is read by CHECKS and reduced by a PROTOCOL of at most two
correction moves. The two thresholds are `tauR` (a check that follows a factorization, a count or an
exit answer) and the larger `etaF` (every other check, and the protocol's own success test).

**The protocol** (locations `prot site pc`): refactorize if the factors are updated (`refactor`); a
first correction (`first`); read the drift (`read`); if it is above `etaF`, one ladder pass, i.e.
refactorizations of the same basis with ever stricter options (`ladder`), unless the first
correction's own solve already used that pass; a second correction (`second`); a last reading
(`last`). A repair (the basis loses some structural columns) restarts it at `first`. A protocol that
could not correct ends a phase-2 solve; in phase 1 it sets a record for this basis matrix and phase
1 goes on, both at the last reading and when the ladder pass finds no acceptable factorization. A
correction whose own SOLVE stays inaccurate ends the solve in both phases.

**The checks.** A check is RAISED by an event and stays pending until a quiescent point: the start
of an iteration (`start`), the start of phase 2 (`hand`), or an exit answer (`answered`). All
pending checks run there as one.

**The exit.** After an exit answer: the check; if the labels changed the answer is discarded; if the
protocol moved `x` or refactorized, the exit tests are evaluated once more; then the answer is final
and is acted on, possibly after a reset move. A reset move that commits a point, or whose solve
refactorized, is followed by a fresh evaluation of the exit tests, i.e. by a new answer or none.

**Two earlier rules** are kept beside the current ones and selected by `Model.rule`, to show by a
run what each change removes (`former_phase_one_ends_blocked`, `former_stale_answer`). Every theorem
that does not name the rule holds under both.

The machine is nondeterministic: the outcome of every numerical operation is a free choice, so each
theorem holds for every deterministic implementation of the rules. Every bound is derived from the
rules. The second block of the state (work, counts and what happened since the last exit answer) is
history that no rule reads; the ladder entry, the removal counts of the labels and the uses of the
reset move at an exit are read by rules.

**Taken as given.** The drift is a FUNCTION of `x` and the working data, so two readings at one
stamp agree: this needs a deterministic row pass in the code. The drift is zero after a committed
reset. An evaluation of the exit tests answers with the standing factors, because a pricing pass
that refactorizes starts again from its multiplier solve. The remake of a factorization checks only
its status.

**Not modelled.**
* The entry of the solve: its first factorization, a repair there and the completion of the basis.
  Only the result is a start (`Init`); the labels removed at the entry are on record in `rep` and
  `repEntry`. Every solve starts in phase 1.
* How a drift value, a solve or a factorization is computed. Tolerances enter only through the two
  thresholds; the per-row scaling is folded into `drift`.
* The content of a correction or a reset move (only: committed at a new `x`, nothing committed,
  infeasible, repaired or, for a correction, a failed solve), and the refinement of a solve.
* What pricing and the ratio test choose: which rows leave or join the working set, which labels are
  exchanged, the set of candidates pricing has ruled out, and the objective.
* How often a pricing pass starts again after a refactorization.
* The counter that triggers a reset move at an iteration start, and its limit of one move there: the
  machine may make a reset move at any iteration start and at the start of phase 2, any number of
  times, which only adds runs.
* The factorizations inside a repair event, and all solves except those the ladder pass repeats.
* The iteration budget and other limits: the machine may stop at any time, and does not say why.
* Temporary columns, superbasic columns and the reduced Hessian. Only structural labels are counted.
* What happens after the final answer, except that phase 2 starts.
-/

namespace QpKernelProofs

namespace DriftModel

/-! ### Vocabulary -/

inductive Phase | one | two
  deriving DecidableEq

/-- The two drift thresholds, `tau` the smaller. -/
inductive Thr | tau | eta
  deriving DecidableEq

/-- What raised a check: accepted fresh factors, the periodic count, a phase-2 step that left drift
above `etaF`, or the start of phase 2. -/
inductive Kind | fresh | count | step | hand
  deriving DecidableEq

/-- Where a check runs: an iteration start, the start of phase 2, an exit answer. -/
inductive Site | start | hand | exit
  deriving DecidableEq

/-- The protocol's program counter. -/
inductive Pc | refactor | first | read | ladder | second | last
  deriving DecidableEq

/-- Why a solve ended inside this machine. -/
inductive Reason | residual | terminalResidual | solveResidual | other
  deriving DecidableEq

/-- Control locations. `body` is the work of an iteration after its check; `handDone` is the phase-2
start after its check; `checked`, `reeval`, `final`, `resetB` follow an exit answer. -/
inductive Loc
  | start | hand | handDone | body
  | prot (site : Site) (pc : Pc)
  | answered | checked | reeval | final | resetB
  | ended (r : Reason)
  deriving DecidableEq

/-- How a pending check is settled: a reading within the threshold; an earlier protocol at the same
stamp; the phase-1 record; or a protocol run. -/
inductive Settle | pass | stamp | skip | run
  deriving DecidableEq

/-- Event labels: one for each rule of `Step`, in the same order. -/
inductive Ev
  | drop | refresh | count | reach | move | commit | commitFresh | commitRepair | repair | answer
  | noCheck | check (o : Settle)
  | resetA | resetAHold | resetAReenter | resetARepair | begin
  | refactorOk | attempt | attemptPass | attemptFail | exhaustedSolve
  | done | readLadder | readSecond | ladderOk | exhaustedRecord | remakeFail
  | exhaustedEnd | formerExhausted
  | unfixable | residual | restart | protExit
  | discard | reeval | stands | reevalRefresh | reevalExit | reevalGoOn | lateRepair
  | resetB | resetBCommit | resetBHold | resetBFresh | formerHold | resetBReenter | resetBRepair
  | act (hand : Bool) | stop
  deriving DecidableEq

/-- Work of one protocol run: refactorizations of the opening step, protocol ladder passes, steps of
those passes (each repeats the correction's solve at most once), correction attempts, factorizations
of the working object, rank-revealing factorizations, and remakes: factorizations that restore the
last accepted one after a rejected ladder pass. -/
structure Run where
  refactors : ℕ := 0
  passes : ℕ := 0
  redone : ℕ := 0
  corrections : ℕ := 0
  factorizations : ℕ := 0
  rankReveals : ℕ := 0
  remakes : ℕ := 0

/-- The rules in force, or the former ones: a rejected ladder pass ended the solve in phase 1 too,
and a reset move that refactorized but committed nothing left the exit answer standing. -/
inductive Rule | current | former
  deriving DecidableEq

/-- The numerical data, and which rules are in force. `drift x w` is the largest drift of a working
row relative to that row's scale, at the iterate `x` and working data `w` (working rows with their
active sides, and their shifts). -/
structure Model (X L : Type*) where
  drift : X → L → ℝ
  tauR : ℝ
  etaF : ℝ
  tauR_nonneg : 0 ≤ tauR
  tauR_le : tauR ≤ etaF
  rule : Rule := .current

/-- The machine's state. The first block is read by the rules; the second is history only. -/
structure State (ι X L : Type*) where
  loc : Loc
  phase : Phase
  /-- the stored iterate; with `w` it is the stamp of a drift reading -/
  x : X
  /-- working rows with active sides, and shifts -/
  w : L
  /-- the working factors carry updates -/
  updated : Bool
  /-- ladder entry of the standing factorization, `1` to `21` -/
  entry : ℕ
  /-- a rank-revealing factorization was already made for this basis matrix -/
  latch : Bool
  /-- structural labels in the basis -/
  basic : Finset ι
  /-- how often repair removed each label in this solve, its entry included -/
  rep : ι → ℕ
  /-- the phase-1 record "the protocol could not correct on this basis matrix" -/
  unfix : Bool
  /-- an exchange is in progress -/
  blk : Bool
  pend : Finset Kind
  /-- stamp and threshold of the last protocol that ended with drift at most `etaF` -/
  kept : Option (X × L × Thr)
  /-- threshold of the running protocol -/
  thr : Thr
  /-- the protocol's ladder pass has run in this run -/
  passSpent : Bool
  /-- since the exit answer: a correction was committed / the protocol refactorized / labels
  changed -/
  moved : Bool
  refac : Bool
  relab : Bool
  /-- starts of the reset move at an exit, per solve -/
  usesB : ℕ
  -- history only
  /-- the part of `rep` that the entry of the solve had already used at the start -/
  repEntry : ι → ℕ
  run : Run
  /-- the run that the last restart cut short -/
  prev : Run
  /-- opening refactorizations since the protocol started, restarts included -/
  protRefactors : ℕ
  /-- protocols started, restarts, non-accepting repairs, discarded answers -/
  nStart : ℕ
  nRestart : ℕ
  nRepair : ℕ
  nDiscard : ℕ
  /-- quiescent points reached; those where a protocol started, i.e. whose check read a drift above
  its threshold and was settled neither by an earlier protocol at the same stamp nor by the phase-1
  record; and whether this one is such a point -/
  nQuiet : ℕ
  nFail : ℕ
  failedHere : Bool
  /-- runs that ended with the record set, since the basis matrix last changed -/
  visitUnfix : ℕ
  /-- fresh evaluations of the exit tests that a reset move made necessary, per solve -/
  nFresh : ℕ
  /-- since the exit answer: its `x`, checks, protocols, evaluations repeated, repairs -/
  xAns : Option X
  xChecks : ℕ
  xProts : ℕ
  xEvals : ℕ
  xRepairs : ℕ
  /-- the factors changed after the exit tests were last evaluated -/
  stale : Bool

variable {ι X L : Type*} [DecidableEq ι]

def Thr.val (M : Model X L) : Thr → ℝ
  | .tau => M.tauR
  | .eta => M.etaF

def Site.loc : Site → Loc
  | .start => .start
  | .hand => .hand
  | .exit => .answered

@[simp] theorem Site.loc_ne_prot (k k' : Site) (pc : Pc) : k.loc ≠ .prot k' pc := by
  cases k <;> simp [Site.loc]

@[simp] theorem Site.loc_ne_checked (k : Site) : k.loc ≠ .checked := by
  cases k <;> simp [Site.loc]

/-- Where control goes when a check at the site is settled. -/
def Site.next : Site → Loc
  | .start => .body
  | .hand => .handDone
  | .exit => .checked

/-- The status when the ladder pass is exhausted or, in phase 2, the last reading fails. -/
def Site.residual : Site → Reason
  | .exit => .terminalResidual
  | _ => .residual

def Pc.IsAttempt (pc : Pc) : Prop := pc = .first ∨ pc = .second

/-- After a correction attempt comes the reading that follows it. -/
def Pc.afterAttempt : Pc → Pc
  | .first => .read
  | _ => .last

def Pc.rank : Pc → ℕ
  | .refactor => 0
  | .first => 1
  | .read => 2
  | .ladder => 3
  | .second => 4
  | .last => 5

namespace State

/-- The threshold of the check at the current quiescent point. -/
def due (s : State ι X L) : Thr :=
  if s.loc = .answered ∨ .fresh ∈ s.pend ∨ .count ∈ s.pend then .tau else .eta

/-- Arrival at a new quiescent point. -/
def arrive (s : State ι X L) (l : Loc) : State ι X L :=
  { s with loc := l, nQuiet := s.nQuiet + 1, failedHere := false }

/-- Accepted fresh factors of the same basis matrix, at ladder entry `e`. -/
def refresh (s : State ι X L) : Option (ℕ × Bool) → State ι X L
  | none => s
  | some (e, l) =>
      { s with updated := false, entry := e, latch := s.latch || l, stale := true }

/-- A non-accepting repair that removes the structural labels `R`: `x` is unchanged, the working
data may change, the factors are fresh, the basis matrix is new. -/
def repaired (s : State ι X L) (R : Finset ι) (w' : L) (e : ℕ) (l : Bool) : State ι X L :=
  { s with
    basic := s.basic \ R
    rep := fun j => s.rep j + if j ∈ R then 1 else 0
    w := w', updated := false, entry := e, latch := l
    unfix := false, visitUnfix := 0, blk := false
    relab := true, nRepair := s.nRepair + 1, xRepairs := s.xRepairs + 1 }

/-- A committed exchange: a new basis matrix. -/
def exchanged (s : State ι X L) (B' : Finset ι) (w' : L) : State ι X L :=
  { s with
    basic := B', w := w', updated := true, latch := false
    unfix := false, visitUnfix := 0, blk := false }

/-- The result of a correction: committed at a new point, or nothing committed (blocked at length
zero, or rolled back). -/
def corrected (s : State ι X L) : Option X → State ι X L
  | none => s
  | some x' => { s with x := x', moved := true }

/-- The check a phase-2 step raises when it leaves drift above `etaF`. -/
noncomputable def stepRaise (M : Model X L) (s : State ι X L) (x' : X) (w' : L) : Finset Kind :=
  open Classical in if s.phase = .two ∧ M.etaF < M.drift x' w' then insert .step s.pend else s.pend

/-- Ladder steps still available to the current protocol step. -/
def room (s : State ι X L) (pc : Pc) : ℕ :=
  if pc = .refactor then 21 else if s.passSpent then 0 else 21 - s.entry

/-- The run's work once a protocol step that made `k` factorizations is broken off. -/
def cut (s : State ι X L) (pc : Pc) (k : ℕ) (b : Bool) : Run :=
  { refactors := s.run.refactors + if pc = .refactor then 1 else 0
    passes := s.run.passes + if pc ≠ .refactor ∧ 0 < k then 1 else 0
    redone := s.run.redone + if pc ≠ .refactor then k else 0
    corrections := s.run.corrections + if pc = .first ∨ pc = .second then 1 else 0
    factorizations := s.run.factorizations + k
    rankReveals := s.run.rankReveals + b.toNat
    remakes := s.run.remakes }

end State

open State

/-- What a repair may remove: a nonempty set of structural labels of the basis `B`. That a label can
be removed at most twice is NOT assumed here; it follows from the exchange rule, which never lets a
twice-removed label enter the basis. -/
def RepairOk (B R : Finset ι) (e : ℕ) : Prop := R ⊆ B ∧ R.Nonempty ∧ 1 ≤ e ∧ e ≤ 21

/-- The entry rule of an exchange: every new basic label was removed by repair less than twice. -/
def EntryOk (s : State ι X L) (B' : Finset ι) : Prop := ∀ j ∈ B', j ∈ s.basic ∨ s.rep j < 2

def FreshOk (f : Option (ℕ × Bool)) : Prop := ∀ p ∈ f, 1 ≤ p.1 ∧ p.1 ≤ 21

/-- A rank-revealing factorization runs only when the basis matrix has had none. -/
def RevealOk (s : State ι X L) (b : Bool) : Prop := b = true → s.latch = false

variable (M : Model X L)

/-- An earlier protocol at the current stamp discharges a check at threshold `t`. -/
def StampOk (s : State ι X L) (t : Thr) : Prop :=
  ∃ t', s.kept = some (s.x, s.w, t') ∧ (t' = .tau ∨ t = .eta)

/-- The phase-1 record discharges the check: never the check of the phase-2 start. -/
def SkipOk (s : State ι X L) : Prop := s.phase = .one ∧ s.unfix = true ∧ .hand ∉ s.pend

/-- One step of the kernel, as far as drift control sees it. -/
inductive Step : State ι X L → Ev → State ι X L → Prop
  -- the body of an iteration
  /-- The working rows change within an iteration, with no step and no exchange: a row is deleted or
  released. So an iteration can give a second exit answer, at the same `x` but a new stamp. -/
  | drop {s} (w' : L) : s.loc = .body → s.blk = false → Step s .drop { s with w := w' }
  /-- Accepted fresh factors outside a protocol and a correction move, also during an exchange. -/
  | refresh {s} {e : ℕ} {l : Bool} : s.loc = .body → 1 ≤ e → e ≤ 21 →
      Step s .refresh { s.refresh (some (e, l)) with pend := insert .fresh s.pend }
  /-- The periodic count point. -/
  | count {s} : s.loc = .body → Step s .count { s with pend := insert .count s.pend }
  /-- A step that ends at a basic blocker, of any length, zero included: an exchange begins. -/
  | reach {s} (x' : X) (w' : L) : s.loc = .body → s.blk = false →
      Step s .reach { s with x := x', w := w', blk := true, pend := s.stepRaise M x' w' }
  /-- A step that needs no exchange. -/
  | move {s} (x' : X) (w' : L) : s.loc = .body → s.blk = false →
      Step s .move (arrive { s with x := x', w := w', pend := s.stepRaise M x' w' } .start)
  /-- The exchange commits by an update. -/
  | commit {s} {B' : Finset ι} (w' : L) : s.loc = .body → s.blk = true → EntryOk s B' →
      Step s .commit (arrive (s.exchanged B' w') .start)
  /-- The exchange commits and the new basis is factorized afresh. -/
  | commitFresh {s} {B' : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → s.blk = true →
      EntryOk s B' → 1 ≤ e → e ≤ 21 →
      Step s .commitFresh (arrive { (s.exchanged B' w').refresh (some (e, l)) with
        pend := insert .fresh s.pend } .start)
  /-- The exchange commits and the new basis is repaired. -/
  | commitRepair {s} {B' R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → s.blk = true →
      EntryOk s B' → RepairOk B' R e →
      Step s .commitRepair (arrive { (s.exchanged B' w').repaired R w' e l with
        pend := insert .fresh s.pend } .start)
  /-- A repair of the current basis; an exchange in progress is abandoned. -/
  | repair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → RepairOk s.basic R e →
      Step s .repair (arrive { s.repaired R w' e l with pend := insert .fresh s.pend } .start)
  /-- The exit tests answer "exit". They are evaluated only when no exchange is in progress. The
  answer reads the standing factors (`stale := false`): an accepted refactorization during the
  pricing pass (`refresh`) starts the pass again from the multiplier solve. -/
  | answer {s} : s.loc = .body → s.blk = false →
      Step s .answer (arrive { s with
        moved := false, refac := false, relab := false, stale := false, xAns := some s.x,
        xChecks := 0, xProts := 0, xEvals := 0, xRepairs := 0 } .answered)
  -- the check at a quiescent point
  /-- An iteration start with nothing pending. -/
  | noCheck {s} : s.loc = .start → s.pend = ∅ → Step s .noCheck { s with loc := .body }
  | checkPass {s} (k : Site) : s.loc = k.loc → (k = .start → s.pend ≠ ∅) →
      M.drift s.x s.w ≤ s.due.val M →
      Step s (.check .pass) { s with loc := k.next, pend := ∅, xChecks := s.xChecks + 1 }
  | checkStamp {s} (k : Site) : s.loc = k.loc → (k = .start → s.pend ≠ ∅) → StampOk s s.due →
      Step s (.check .stamp) { s with loc := k.next, pend := ∅, xChecks := s.xChecks + 1 }
  | checkSkip {s} (k : Site) : s.loc = k.loc → (k = .start → s.pend ≠ ∅) → SkipOk s →
      Step s (.check .skip) { s with loc := k.next, pend := ∅, xChecks := s.xChecks + 1 }
  /-- The check fails: a protocol starts, at its refactorization only if the factors are updated. -/
  | checkRun {s} (k : Site) : s.loc = k.loc → (k = .start → s.pend ≠ ∅) →
      ¬ M.drift s.x s.w ≤ s.due.val M → ¬ StampOk s s.due → ¬ SkipOk s →
      Step s (.check .run) { s with
        loc := .prot k (if s.updated then .refactor else .first), pend := ∅, thr := s.due,
        passSpent := false, run := {}, protRefactors := 0, nStart := s.nStart + 1,
        nFail := s.nFail + (if s.failedHere then 0 else 1), failedHere := true,
        xChecks := s.xChecks + 1, xProts := s.xProts + 1 }
  -- a reset move at an iteration start or at the start of phase 2, before the check
  /-- The reset commits; the shifts are re-read, so the drift is zero. -/
  | resetA {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : (s.loc = .start ∨ s.loc = .hand) →
      FreshOk f → M.drift x' w' = 0 → Step s .resetA { s.refresh f with x := x', w := w' }
  /-- Nothing is committed (a trivial reset, or a correction blocked at length zero). -/
  | resetAHold {s} {f : Option (ℕ × Bool)} : (s.loc = .start ∨ s.loc = .hand) → FreshOk f →
      Step s .resetAHold (s.refresh f)
  /-- The candidate is infeasible: phase 1 is entered again there. A pending phase-2-start check is
  dropped; the next phase-2 start raises its own. -/
  | resetAReenter {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : (s.loc = .start ∨ s.loc = .hand) →
      FreshOk f → M.drift x' w' = 0 →
      Step s .resetAReenter (arrive { s.refresh f with
        x := x', w := w', phase := .one, pend := s.pend.erase .hand } .start)
  /-- A repair inside the reset move: the move is re-run at the same quiescent point. No check is
  raised, because the factorization was made inside a correction move. -/
  | resetARepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : (s.loc = .start ∨ s.loc = .hand) →
      RepairOk s.basic R e → Step s .resetARepair (s.repaired R w' e l)
  /-- Phase 2 begins its work. -/
  | begin {s} : s.loc = .handDone → Step s .begin { s with loc := .body }
  -- the protocol
  /-- The opening refactorization is accepted at ladder entry `e`: `e` factorizations. -/
  | refactorOk {s} {k : Site} {e : ℕ} {b : Bool} : s.loc = .prot k .refactor → 1 ≤ e → e ≤ 21 →
      RevealOk s b →
      Step s .refactorOk { s with
        loc := .prot k .first, updated := false, entry := e, latch := s.latch || b, refac := true,
        stale := true, protRefactors := s.protRefactors + 1, run := s.cut .refactor e b }
  /-- A correction whose solve is accurate. -/
  | attempt {s} {k : Site} {pc : Pc} (c : Option X) : s.loc = .prot k pc → pc.IsAttempt →
      Step s .attempt { s.corrected c with loc := .prot k pc.afterAttempt, run := s.cut pc 0 false }
  /-- The solve stays inaccurate after refinement and the pass has not run: the pass runs now, is
  accepted after `n` steps, and the correction uses the accepted step's solve. -/
  | attemptPass {s} {k : Site} {pc : Pc} (c : Option X) {n : ℕ} {b : Bool} : s.loc = .prot k pc →
      pc.IsAttempt → s.passSpent = false → 0 < n → s.entry + n ≤ 21 → RevealOk s b →
      Step s .attemptPass { s.corrected c with
        loc := .prot k pc.afterAttempt, passSpent := true, entry := s.entry + n,
        latch := s.latch || b, refac := true, stale := true, run := s.cut pc n b }
  /-- The solve stays inaccurate and the pass has already run. -/
  | attemptFail {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → pc.IsAttempt → s.passSpent = true →
      Step s .attemptFail { s with loc := .ended .solveResidual, run := s.cut pc 0 false }
  /-- The solve stays inaccurate and the pass runs out of ladder entries: the solve ends, in both
  phases. If the standing factorization is the ladder's last entry the pass has no step at all. -/
  | exhaustedSolve {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → pc.IsAttempt →
      s.passSpent = false →
      Step s .exhaustedSolve { s with
        loc := .ended k.residual, passSpent := true, run := s.cut pc (21 - s.entry) false }
  /-- A reading at most `etaF`: the protocol is done (below `tauR`) or partial. -/
  | done {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → (pc = .read ∨ pc = .last) →
      M.drift s.x s.w ≤ M.etaF →
      Step s .done { s with loc := k.next, kept := some (s.x, s.w, s.thr) }
  | readLadder {s} {k : Site} : s.loc = .prot k .read → M.etaF < M.drift s.x s.w →
      s.passSpent = false → Step s .readLadder { s with loc := .prot k .ladder }
  | readSecond {s} {k : Site} : s.loc = .prot k .read → M.etaF < M.drift s.x s.w →
      s.passSpent = true → Step s .readSecond { s with loc := .prot k .second }
  | ladderOk {s} {k : Site} {n : ℕ} {b : Bool} : s.loc = .prot k .ladder → 0 < n →
      s.entry + n ≤ 21 → RevealOk s b →
      Step s .ladderOk { s with
        loc := .prot k .second, passSpent := true, entry := s.entry + n, latch := s.latch || b,
        refac := true, stale := true, run := s.cut .ladder n b }
  /-- The pass after an accurate first correction runs out of ladder entries in phase 1, whether
  that correction moved `x` or not: the record is set and phase 1 goes on. For passes started here,
  in phase 1 only, this replaces the earlier rule that an exhausted pass ends the solve in both
  phases. Every step of the pass overwrites the working factors, so if there was one, the last
  accepted factorization is made again, at the entry recorded before the pass, before anything else
  uses the factors. The remake checks only the status of the factorization: here it is "ok", and no
  further evaluation runs, so neither a ladder pass nor a repair can come out of it. It counts as a
  refactorization by the protocol: at an exit the exit tests are evaluated again. -/
  | exhaustedRecord {s} {k : Site} : s.loc = .prot k .ladder → s.phase = .one →
      M.rule = .current →
      Step s .exhaustedRecord { s with
        loc := k.next, passSpent := true, unfix := true, visitUnfix := s.visitUnfix + 1,
        refac := s.refac || decide (s.entry < 21), stale := s.stale || decide (s.entry < 21),
        run := { s.cut .ladder (21 - s.entry) false with
          remakes := s.run.remakes + if s.entry < 21 then 1 else 0 } }
  /-- The status of that remake is not "ok", whatever it is: the solve ends with it. -/
  | remakeFail {s} {k : Site} : s.loc = .prot k .ladder → s.phase = .one → M.rule = .current →
      s.entry < 21 →
      Step s .remakeFail { s with
        loc := .ended .other, passSpent := true,
        run := { s.cut .ladder (21 - s.entry) false with remakes := s.run.remakes + 1 } }
  /-- An exhausted pass in phase 2: the solve ends. -/
  | exhaustedEnd {s} {k : Site} : s.loc = .prot k .ladder → s.phase = .two →
      Step s .exhaustedEnd { s with
        loc := .ended k.residual, passSpent := true, run := s.cut .ladder (21 - s.entry) false }
  /-- The former rule: the solve ended in phase 1 too. -/
  | formerExhausted {s} {k : Site} : s.loc = .prot k .ladder → s.phase = .one →
      M.rule = .former →
      Step s .formerExhausted { s with
        loc := .ended k.residual, passSpent := true, run := s.cut .ladder (21 - s.entry) false }
  /-- The last reading fails in phase 1: the record is set and phase 1 goes on. -/
  | unfixable {s} {k : Site} : s.loc = .prot k .last → M.etaF < M.drift s.x s.w → s.phase = .one →
      Step s .unfixable { s with loc := k.next, unfix := true, visitUnfix := s.visitUnfix + 1 }
  /-- The last reading fails in phase 2. -/
  | residual {s} {k : Site} : s.loc = .prot k .last → M.etaF < M.drift s.x s.w → s.phase = .two →
      Step s .residual { s with loc := .ended k.residual }
  /-- A repair at any step that factorizes or solves, the second correction included, after `n`
  factorizations of that step: the attempt is abandoned and the protocol restarts on the repaired
  basis with its flags cleared. -/
  | restart {s} {k : Site} {pc : Pc} {R : Finset ι} (w' : L) {n e : ℕ} {l : Bool} :
      s.loc = .prot k pc → pc ≠ .read → pc ≠ .last → n ≤ s.room pc → RepairOk s.basic R e →
      Step s .restart { s.repaired R w' e l with
        loc := .prot k .first, passSpent := false, run := {}, prev := s.cut pc n false,
        protRefactors := s.protRefactors + if pc = .refactor then 1 else 0,
        nRestart := s.nRestart + 1 }
  /-- Any other status inside the protocol. -/
  | protExit {s} {k : Site} {pc : Pc} {n : ℕ} {b : Bool} : s.loc = .prot k pc → pc ≠ .read →
      pc ≠ .last → n ≤ s.room pc → RevealOk s b →
      Step s .protExit { s with loc := .ended .other, run := s.cut pc n b }
  -- after an exit answer
  /-- The labels changed: the answer is discarded and the iteration starts again. -/
  | discard {s} : s.loc = .checked → s.relab = true →
      Step s .discard (arrive { s with nDiscard := s.nDiscard + 1 } .start)
  /-- The protocol moved `x` or refactorized: the exit tests are evaluated once more. -/
  | reeval {s} : s.loc = .checked → s.relab = false → (s.moved = true ∨ s.refac = true) →
      Step s .reeval { s with loc := .reeval, xEvals := s.xEvals + 1 }
  /-- Neither happened: the first answer stands. -/
  | stands {s} : s.loc = .checked → s.relab = false → s.moved = false → s.refac = false →
      Step s .stands { s with loc := .final }
  /-- Accepted fresh factors during the re-evaluation raise a check, and the evaluation starts again
  from its multiplier solve, so its answer reads the standing factors. -/
  | reevalRefresh {s} {e : ℕ} {l : Bool} : s.loc = .reeval → 1 ≤ e → e ≤ 21 →
      Step s .reevalRefresh { s.refresh (some (e, l)) with pend := insert .fresh s.pend }
  /-- The re-evaluation answers "exit"; checks raised during it are discharged. -/
  | reevalExit {s} : s.loc = .reeval →
      Step s .reevalExit { s with loc := .final, pend := ∅, stale := false }
  /-- The re-evaluation answers "no exit": an ordinary iteration goes on. -/
  | reevalGoOn {s} : s.loc = .reeval → Step s .reevalGoOn { s with loc := .body, pend := ∅ }
  /-- A repair during the re-evaluation, or before the final answer is acted on. -/
  | lateRepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : (s.loc = .reeval ∨ s.loc = .final) →
      RepairOk s.basic R e →
      Step s .lateRepair { s.repaired R w' e l with loc := .checked, pend := insert .fresh s.pend }
  /-- A reset move at a final answer, at most twice per solve; the use is spent at the start. -/
  | resetB {s} : s.loc = .final → s.usesB < 2 →
      Step s .resetB { s with loc := .resetB, usesB := s.usesB + 1 }
  /-- It commits: the exit tests are evaluated afresh. This closes the exit; a new answer opens the
  next one. -/
  | resetBCommit {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : s.loc = .resetB → FreshOk f →
      M.drift x' w' = 0 → Step s .resetBCommit { s.refresh f with
        x := x', w := w', loc := .body, nFresh := s.nFresh + 1 }
  /-- Nothing is committed (blocked at length zero) and nothing was refactorized: the answer stands.
  -/
  | resetBHold {s} : s.loc = .resetB → Step s .resetBHold { s with loc := .final }
  /-- Nothing is committed but the move's solve refactorized: the exit tests are evaluated afresh.
  -/
  | resetBFresh {s} {p : ℕ × Bool} : s.loc = .resetB → FreshOk (some p) → M.rule = .current →
      Step s .resetBFresh { s.refresh (some p) with loc := .body, nFresh := s.nFresh + 1 }
  /-- The former rule: the answer stood. -/
  | formerHold {s} {p : ℕ × Bool} : s.loc = .resetB → FreshOk (some p) → M.rule = .former →
      Step s .formerHold { s.refresh (some p) with loc := .final }
  /-- Its candidate is infeasible: phase 1 is entered again there. -/
  | resetBReenter {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : s.loc = .resetB → FreshOk f →
      M.drift x' w' = 0 →
      Step s .resetBReenter (arrive { s.refresh f with x := x', w := w', phase := .one } .start)
  /-- A repair inside it. The move is not re-run. -/
  | resetBRepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .resetB →
      RepairOk s.basic R e → Step s .resetBRepair { s.repaired R w' e l with loc := .checked }
  /-- The final answer is acted on: the solve ends. -/
  | act {s} (r : Reason) : s.loc = .final → Step s (.act false) { s with loc := .ended r }
  /-- The final answer is acted on: phase 2 starts, and its start always raises a check. -/
  | actHand {s} : s.loc = .final → s.phase = .one →
      Step s (.act true) (arrive { s with phase := .two, pend := insert .hand s.pend } .hand)
  /-- Any other status or limit, outside the protocol. -/
  | stop {s} (r : Reason) : (∀ r', s.loc ≠ .ended r') → (∀ k pc, s.loc ≠ .prot k pc) →
      Step s .stop { s with loc := .ended r }

/-- Start of a solve, after its entry: phase 1, nothing in progress. A repair at the entry may have
removed labels; they are on record in `rep`, no label more than twice, and a label removed twice is
not in the basis. Checks may be pending. The other counts start here. -/
structure Init (s : State ι X L) : Prop where
  loc : s.loc = .start
  phase : s.phase = .one
  entry : 1 ≤ s.entry ∧ s.entry ≤ 21
  rep : (∀ j ∈ s.basic, s.rep j < 2) ∧ (∀ j, s.rep j ≤ 2) ∧ s.repEntry = s.rep
  flags : s.unfix = false ∧ s.blk = false ∧ s.kept = none ∧ .hand ∉ s.pend ∧ s.usesB = 0
  run : s.run = {} ∧ s.prev = {} ∧ s.protRefactors = 0
  counts : s.nStart = 0 ∧ s.nRestart = 0 ∧ s.nRepair = 0 ∧ s.nDiscard = 0 ∧ s.nQuiet = 1 ∧
    s.nFail = 0 ∧ s.failedHere = false ∧ s.visitUnfix = 0 ∧ s.nFresh = 0

/-- States a run can reach. -/
inductive Reachable : State ι X L → Prop
  | init {s} : Init s → Reachable s
  | step {s e s'} : Reachable s → Step M s e s' → Reachable s'

/-! ### Invariants -/

section Invariants

variable {M}

/-- Repair counts: no basic label was removed twice, so no label is ever removed a third time. Each
repair after the start adds at least one removal to those of the entry. -/
def InvRep [Fintype ι] (s : State ι X L) : Prop :=
  (∀ j ∈ s.basic, s.rep j < 2) ∧ (∀ j, s.rep j ≤ 2) ∧
    s.nRepair + ∑ j, s.repEntry j ≤ ∑ j, s.rep j

theorem repaired_inv [Fintype ι] {s : State ι X L} {R : Finset ι} (w' : L) {e : ℕ} (l : Bool)
    (h : InvRep s) (hR : RepairOk s.basic R e) : InvRep (s.repaired R w' e l) := by
  obtain ⟨hsub, ⟨r, hr⟩, -, -⟩ := hR
  obtain ⟨h1, h2, h3⟩ := h
  refine ⟨fun j hj => ?_, fun j => ?_, ?_⟩
  · simp only [State.repaired, Finset.mem_sdiff] at hj ⊢
    simpa [hj.2] using h1 j hj.1
  · simp only [State.repaired]
    by_cases hj : j ∈ R
    · have := h1 j (hsub hj); simp [hj]; omega
    · simpa [hj] using h2 j
  · simp only [State.repaired, Finset.sum_add_distrib]
    have h4 : 1 ≤ ∑ j, (if j ∈ R then 1 else 0) := by
      simpa using Finset.card_pos.mpr ⟨r, hr⟩
    omega

omit [DecidableEq ι] in
theorem exchanged_inv [Fintype ι] {s : State ι X L} {B' : Finset ι} (w' : L)
    (h : InvRep s) (hB : EntryOk s B') : InvRep (s.exchanged B' w') :=
  ⟨fun j hj => (hB j hj).elim (h.1 j) id, h.2⟩

theorem invRep_step [Fintype ι] {s s' : State ι X L} {e : Ev} (h : InvRep s) (hs : Step M s e s') :
    InvRep s' := by
  cases hs
  case commit w' _ _ hB => have h' := exchanged_inv w' h hB; exact h'
  case commitFresh w' _ _ _ _ hB _ _ => have h' := exchanged_inv w' h hB; exact h'
  case commitRepair w' _ l _ _ hB hR => exact repaired_inv w' l (exchanged_inv w' h hB) hR
  case repair w' _ l _ hR => exact repaired_inv w' l h hR
  case resetARepair w' _ l _ hR => exact repaired_inv w' l h hR
  case restart w' _ _ l _ _ _ _ hR => exact repaired_inv w' l h hR
  case lateRepair w' _ l _ hR => exact repaired_inv w' l h hR
  case resetBRepair w' _ l _ hR => exact repaired_inv w' l h hR
  case attempt c _ _ => cases c <;> exact h
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> exact h
  case resetA f _ _ _ => cases f <;> exact h
  case resetAHold f _ _ => cases f <;> exact h
  case resetAReenter f _ _ _ => cases f <;> exact h
  case resetBCommit f _ _ _ => cases f <;> exact h
  case resetBReenter f _ _ _ => cases f <;> exact h
  all_goals exact h

/-- Control: which flags can be set where. -/
def InvLoc (s : State ι X L) : Prop :=
  (s.blk = true → s.loc = .body ∨ ∃ r, s.loc = .ended r) ∧
  (.hand ∈ s.pend → s.loc = .hand ∨ ∃ r, s.loc = .ended r) ∧
  (s.loc = .hand → .hand ∈ s.pend) ∧
  (s.loc = .hand ∨ s.loc = .handDone ∨ (∃ pc, s.loc = .prot .hand pc) → s.phase = .two) ∧
  (s.loc = .handDone ∨ s.loc = .final ∨ s.loc = .resetB ∨ (∃ k pc, s.loc = .prot k pc) →
    s.pend = ∅) ∧
  (s.loc = .checked → s.relab = false → s.pend = ∅)

/-- All factorizations of a run. -/
def Run.work (r : Run) : ℕ := r.factorizations + r.rankReveals + r.remakes

/-- The bound on one run's work. A run with a remake makes only one correction. -/
def Run.Ok (r : Run) : Prop :=
  r.refactors ≤ 1 ∧ r.passes ≤ 1 ∧ r.redone ≤ 20 ∧ r.corrections + r.remakes ≤ 2 ∧
    r.factorizations ≤ 21 ∧ r.rankReveals ≤ 1 ∧ r.remakes ≤ 1

/-- The run's work at each protocol step, as far as the flags determine it. -/
def InvRun (s : State ι X L) : Prop :=
  1 ≤ s.entry ∧ s.entry ≤ 21 ∧ s.run.Ok ∧ s.prev.Ok ∧ s.protRefactors ≤ 1 ∧
  ∀ k pc, s.loc = .prot k pc →
    s.run.remakes = 0 ∧
    (s.run.rankReveals ≤ 1 ∧ (s.latch = false → s.run.rankReveals = 0)) ∧
    (s.run.passes = (if s.passSpent then 1 else 0) ∧ (s.passSpent = false → s.run.redone = 0)) ∧
    (pc = .refactor → s.run.refactors = 0 ∧ s.run.factorizations = 0 ∧ s.protRefactors = 0 ∧
      s.passSpent = false) ∧
    (pc ≠ .refactor → s.updated = false ∧ s.run.factorizations ≤ s.entry) ∧
    (pc = .refactor ∨ pc = .first → s.run.corrections = 0 ∧ s.passSpent = false) ∧
    (pc = .read ∨ pc = .ladder ∨ pc = .second → s.run.corrections = 1) ∧
    (pc = .ladder → s.passSpent = false) ∧
    (pc = .second → s.passSpent = true)

/-- The phase-1 record. -/
def InvVisit (s : State ι X L) : Prop :=
  s.visitUnfix ≤ 1 ∧ (s.unfix = false → s.visitUnfix = 0) ∧
  (∀ k pc, s.loc = .prot k pc → s.phase = .one → s.unfix = false)

/-- What a kept stamp, and the phase-2 start, say about the drift. -/
def InvKept (M : Model X L) (s : State ι X L) : Prop :=
  (∀ x w t, s.kept = some (x, w, t) → M.drift x w ≤ M.etaF) ∧
  (s.loc = .handDone → M.drift s.x s.w ≤ M.etaF)

/-- Counting of quiescent points, protocols, restarts and discards. -/
def InvCount (s : State ι X L) : Prop :=
  s.nStart ≤ s.nFail ∧ s.nFail + (if s.failedHere then 0 else 1) ≤ s.nQuiet ∧
  (s.loc = .start ∨ s.loc = .hand ∨ s.loc = .answered → s.failedHere = false) ∧
  s.nRestart ≤ s.nRepair ∧
  s.nDiscard ≤ s.nRepair ∧
  (s.loc = .answered → s.relab = false) ∧
  ((s.loc = .checked ∨ ∃ pc, s.loc = .prot .exit pc) → s.relab = true → s.nDiscard < s.nRepair)

/-- What happened since the exit answer. -/
def InvExit (M : Model X L) (s : State ι X L) : Prop :=
  match s.loc with
  | .answered => s.xChecks = 0 ∧ s.xProts = 0 ∧ s.xEvals = 0 ∧ s.xRepairs = 0 ∧
      s.moved = false ∧ s.refac = false ∧ s.relab = false ∧ s.stale = false ∧ s.xAns = some s.x
  | .prot .exit _ => s.xChecks = 1 ∧ s.xProts = 1 ∧ s.xEvals = 0 ∧
      (s.relab = false → s.xRepairs = 0) ∧ (s.relab = true → 0 < s.xRepairs) ∧
      (s.refac = false → s.stale = false) ∧ (s.moved = false → s.xAns = some s.x)
  | .checked => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xEvals ≤ 1 ∧
      (s.relab = false → s.xRepairs = 0 ∧ s.xEvals = 0) ∧
      (s.relab = true → 0 < s.xRepairs) ∧
      (s.relab = false → s.refac = false → s.stale = false) ∧
      (s.relab = false → s.moved = false → s.xAns = some s.x)
  | .reeval => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xEvals = 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      (s.moved = true ∨ s.refac = true) ∧ (s.moved = false → s.xAns = some s.x)
  | .final => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.moved = false → s.xAns = some s.x) ∧ (M.rule = .current → s.stale = false)
  | .resetB => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.moved = false → s.xAns = some s.x) ∧ (M.rule = .current → s.stale = false)
  | _ => True

/-- Use of the reset move at an exit, and the fresh evaluations it made necessary. -/
def InvUse (s : State ι X L) : Prop :=
  s.usesB ≤ 2 ∧ s.nFresh + (if s.loc = .resetB then 1 else 0) ≤ s.usesB

omit [DecidableEq ι] in
theorem hand_mem_stepRaise {s : State ι X L} {x' : X} {w' : L} :
    .hand ∈ s.stepRaise M x' w' ↔ .hand ∈ s.pend := by
  unfold State.stepRaise; split_ifs <;> simp

theorem invLoc_step {s s' : State ι X L} {e : Ev} (h : InvLoc s) (hs : Step M s e s') :
    InvLoc s' := by
  obtain ⟨h1, h2, h3, h4, h5, h6⟩ := h
  cases hs
  case attempt c _ _ => cases c <;> simp_all [InvLoc, State.corrected]
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp_all [InvLoc, State.corrected]
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvLoc, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvLoc, State.refresh]
  case resetAReenter f hl _ _ =>
    cases f <;> rcases hl with hl | hl <;> simp_all [InvLoc, State.refresh, State.arrive]
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvLoc, State.repaired]
  case lateRepair hl _ => rcases hl with hl | hl <;> simp_all [InvLoc, State.repaired]
  case resetBCommit f _ _ _ => cases f <;> simp_all [InvLoc, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvLoc, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvLoc, Site.loc]
  case done k _ _ _ _ => cases k <;> simp_all [InvLoc, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvLoc, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvLoc, Site.next]
  case reach => simp_all [InvLoc, hand_mem_stepRaise]
  case move => simp_all [InvLoc, State.arrive, hand_mem_stepRaise]
  all_goals simp_all [InvLoc, State.refresh, State.arrive, State.repaired, State.exchanged]

omit [DecidableEq ι] in
theorem refresh_entry {s : State ι X L} {f : Option (ℕ × Bool)} (hf : FreshOk f)
    (h1 : 1 ≤ s.entry) (h2 : s.entry ≤ 21) :
    1 ≤ (s.refresh f).entry ∧ (s.refresh f).entry ≤ 21 ∧ s.run = (s.refresh f).run ∧
      s.prev = (s.refresh f).prev ∧ s.protRefactors = (s.refresh f).protRefactors ∧
      (s.refresh f).loc = s.loc := by
  cases f with
  | none => exact ⟨h1, h2, rfl, rfl, rfl, rfl⟩
  | some p => exact ⟨(hf p rfl).1, (hf p rfl).2, rfl, rfl, rfl, rfl⟩

omit [DecidableEq ι] in
/-- Breaking off a protocol step after any of its factorizations keeps the run within its bounds. -/
theorem cut_ok {s : State ι X L} {k : Site} {pc : Pc} {n : ℕ} {b : Bool} (h : InvRun s)
    (hl : s.loc = .prot k pc) (hp1 : pc ≠ .read) (hp2 : pc ≠ .last) (hn : n ≤ s.room pc)
    (hb : RevealOk s b) : (s.cut pc n b).Ok := by
  obtain ⟨h1, h2, ⟨a1, a2, a3, a4, a5, a6, a7⟩, -, -, h6⟩ := h
  obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
  have hb' : s.run.rankReveals + b.toNat ≤ 1 := by
    cases b with
    | false => simpa using g0
    | true => simp [g1 (hb rfl)]
  clear h6 hb
  cases pc <;> cases hs : s.passSpent <;>
    simp_all [State.cut, Run.Ok, State.room] <;> split_ifs <;> omega

theorem invRun_step {s s' : State ι X L} {e : Ev} (h : InvRun s) (hs : Step M s e s') :
    InvRun s' := by
  obtain ⟨h1, h2, h3, h4, h5, h6⟩ := h
  have ho : Run.Ok {} := by simp [Run.Ok]
  cases hs
  case attempt k pc c hl hp =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> cases c <;>
      simp_all [InvRun, State.corrected, State.cut, Run.Ok, Pc.afterAttempt]
  case attemptPass k pc c n b hl hp hs hn hen hb =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> cases c <;> cases b <;>
      simp_all [InvRun, State.corrected, State.cut, Run.Ok, Pc.afterAttempt, RevealOk] <;>
      omega
  case attemptFail k pc hl hp hs =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> simp_all [InvRun, State.cut, Run.Ok]
  case exhaustedSolve k pc hl hp hs =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> simp_all [InvRun, State.cut, Run.Ok]
    split_ifs <;> omega
  case exhaustedRecord k hl hp hr =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    refine ⟨h1, h2, ?_, h4, h5, by cases k <;> simp [Site.next]⟩
    simp_all [State.cut, Run.Ok]; split_ifs <;> omega
  case remakeFail k hl hp hr he =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    refine ⟨h1, h2, ?_, h4, h5, by simp⟩
    simp_all [State.cut, Run.Ok]; omega
  case exhaustedEnd k hl hp =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    refine ⟨h1, h2, ?_, h4, h5, by simp⟩
    simp_all [State.cut, Run.Ok]; split_ifs <;> omega
  case formerExhausted k hl hp hr =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    refine ⟨h1, h2, ?_, h4, h5, by simp⟩
    simp_all [State.cut, Run.Ok]; split_ifs <;> omega
  case refactorOk k e b hl h7 h8 hb =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    cases b <;> simp_all [InvRun, State.cut, Run.Ok, RevealOk]
  case ladderOk k n b hl hn hen hb =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    cases b <;> simp_all [InvRun, State.cut, Run.Ok, RevealOk] <;> omega
  case readLadder k hl _ hs =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    simp_all [InvRun]
  case readSecond k hl _ hs =>
    obtain ⟨gr, ⟨g0, g1⟩, ⟨g2, gz⟩, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    simp_all [InvRun]
  case restart k pc R w' n e l hl hp1 hp2 hn hR =>
    have hc := cut_ok ⟨h1, h2, h3, h4, h5, h6⟩ hl hp1 hp2 hn (b := false) (by simp [RevealOk])
    have h7 : s.protRefactors + (if pc = .refactor then 1 else 0) ≤ 1 := by
      split_ifs with hp
      · rw [((h6 _ _ hl).2.2.2.1 hp).2.2.1]
      · exact h5
    refine ⟨hR.2.2.1, hR.2.2.2, ho, hc, h7, fun k' pc' hk => ?_⟩
    obtain ⟨-, rfl⟩ : k = k' ∧ .first = pc' := by simpa using hk
    simp [State.repaired]
  case protExit k pc n b hl hp1 hp2 hn hb =>
    exact ⟨h1, h2, cut_ok ⟨h1, h2, h3, h4, h5, h6⟩ hl hp1 hp2 hn hb, h4, h5, by simp⟩
  case done k pc hl _ _ => exact ⟨h1, h2, h3, h4, h5, by cases k <;> simp [Site.next]⟩
  case unfixable k hl _ _ => exact ⟨h1, h2, h3, h4, h5, by cases k <;> simp [Site.next]⟩
  case checkRun k _ _ _ _ _ => cases hu : s.updated <;> simp_all [InvRun]
  case checkPass k _ _ _ => exact ⟨h1, h2, h3, h4, h5, by cases k <;> simp [Site.next]⟩
  case checkStamp k _ _ _ => exact ⟨h1, h2, h3, h4, h5, by cases k <;> simp [Site.next]⟩
  case checkSkip k _ _ _ => exact ⟨h1, h2, h3, h4, h5, by cases k <;> simp [Site.next]⟩
  case resetA f hl hf _ =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, fun k pc hk => by
      rw [he.2.2.2.2.2] at hk; simp_all⟩
  case resetAHold f hl hf =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, fun k pc hk => by
      rw [he.2.2.2.2.2] at hk; simp_all⟩
  case resetAReenter f hl hf _ =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, by simp [State.arrive]⟩
  case resetBCommit f hl hf _ =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, by simp⟩
  case resetBFresh hl hf _ => exact ⟨(hf _ rfl).1, (hf _ rfl).2, h3, h4, h5, by simp⟩
  case formerHold hl hf _ => exact ⟨(hf _ rfl).1, (hf _ rfl).2, h3, h4, h5, by simp⟩
  case resetBReenter f hl hf _ =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, by simp [State.arrive]⟩
  case resetARepair hl hR =>
    exact ⟨hR.2.2.1, hR.2.2.2, h3, h4, h5, fun k pc hk => by simp_all [State.repaired]⟩
  case lateRepair hl hR => exact ⟨hR.2.2.1, hR.2.2.2, h3, h4, h5, by simp⟩
  case resetBRepair hl hR => exact ⟨hR.2.2.1, hR.2.2.2, h3, h4, h5, by simp⟩
  case repair hl hR => exact ⟨hR.2.2.1, hR.2.2.2, h3, h4, h5, by simp [State.arrive]⟩
  case commitRepair hR => exact ⟨hR.2.2.1, hR.2.2.2, h3, h4, h5, by simp [State.arrive]⟩
  case commitFresh he1 he2 => exact ⟨he1, he2, h3, h4, h5, by simp [State.arrive]⟩
  case refresh hl he1 he2 => exact ⟨he1, he2, h3, h4, h5, by simp [State.refresh, hl]⟩
  case reevalRefresh hl he1 he2 => exact ⟨he1, he2, h3, h4, h5, by simp [State.refresh, hl]⟩
  case drop hl _ => exact ⟨h1, h2, h3, h4, h5, by simp [hl]⟩
  case count hl => exact ⟨h1, h2, h3, h4, h5, by simp [hl]⟩
  case reach hl _ => exact ⟨h1, h2, h3, h4, h5, by simp [hl]⟩
  all_goals exact ⟨h1, h2, h3, h4, h5, by simp [State.arrive]⟩

theorem invVisit_step {s s' : State ι X L} {e : Ev} (h0 : InvLoc s) (h : InvVisit s)
    (hs : Step M s e s') : InvVisit s' := by
  obtain ⟨-, h0, -, h4, -⟩ := h0
  obtain ⟨h1, h2, h3⟩ := h
  cases hs
  case attempt c _ _ => cases c <;> simp_all [InvVisit, State.corrected]
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp_all [InvVisit, State.corrected]
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvVisit, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvVisit,
    State.refresh]
  case resetAReenter f hl _ _ =>
    cases f <;> rcases hl with hl | hl <;> simp_all [InvVisit, State.refresh, State.arrive]
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvVisit, State.repaired]
  case lateRepair hl _ => rcases hl with hl | hl <;> simp_all [InvVisit, State.repaired]
  case resetBCommit f _ _ _ => cases f <;> simp_all [InvVisit, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvVisit, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, SkipOk]
  case done k _ _ _ _ => cases k <;> simp_all [InvVisit, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvVisit, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvVisit, Site.next]
  all_goals simp_all [InvVisit, State.refresh, State.arrive, State.repaired, State.exchanged]

omit [DecidableEq ι] in
theorem due_val_le (s : State ι X L) : s.due.val M ≤ M.etaF := by
  unfold State.due; split_ifs
  · exact M.tauR_le
  · exact le_rfl

theorem invKept_step {s s' : State ι X L} {e : Ev} (h : InvKept M s) (h0 : InvLoc s)
    (hs : Step M s e s') : InvKept M s' := by
  obtain ⟨-, h0, h3, h4, -⟩ := h0
  obtain ⟨h1, h2⟩ := h
  have hd := due_val_le (M := M) s
  cases hs
  case attempt c _ _ => cases c <;> simp_all [InvKept, State.corrected]
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp_all [InvKept, State.corrected]
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvKept, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvKept, State.refresh]
  case resetAReenter f hl _ _ =>
    cases f <;> rcases hl with hl | hl <;> simp_all [InvKept, State.refresh, State.arrive]
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvKept, State.repaired]
  case lateRepair hl _ => rcases hl with hl | hl <;> simp_all [InvKept, State.repaired]
  case resetBCommit f _ _ _ => cases f <;> simp_all [InvKept, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvKept, State.refresh, State.arrive]
  case checkPass k _ _ hp => exact ⟨h1, fun _ => hp.trans hd⟩
  case checkStamp k _ _ hp => exact ⟨h1, fun _ => h1 _ _ _ hp.choose_spec.1⟩
  case checkSkip k _ _ _ => cases k <;> simp_all [InvKept, Site.loc, Site.next, SkipOk]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvKept, Site.loc]
  case done k _ _ _ hp =>
    refine ⟨fun x w t ht => ?_, fun _ => hp⟩
    simp only [Option.some.injEq, Prod.mk.injEq] at ht
    obtain ⟨rfl, rfl, -⟩ := ht; exact hp
  case unfixable k _ _ _ => cases k <;> simp_all [InvKept, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvKept, Site.next]
  all_goals simp_all [InvKept, State.refresh, State.arrive, State.repaired, State.exchanged]

theorem invCount_step {s s' : State ι X L} {e : Ev} (h : InvCount s) (hs : Step M s e s') :
    InvCount s' := by
  obtain ⟨h1, h2, h3, h4, h5, h6, h7⟩ := h
  cases hs
  case attempt c _ _ => cases c <;>
    first | (simp_all [InvCount, State.corrected]; done) |
      (simp_all [InvCount, State.corrected]; grind)
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;>
    first | (simp_all [InvCount, State.corrected]; done) |
      (simp_all [InvCount, State.corrected]; grind)
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvCount, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvCount,
    State.refresh]
  case resetAReenter f hl _ _ =>
    cases f <;> rcases hl with hl | hl <;> simp_all [InvCount, State.refresh, State.arrive] <;>
      omega
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvCount, State.repaired] <;> omega
  case lateRepair hl _ => rcases hl with hl | hl <;> simp_all [InvCount, State.repaired] <;> omega
  case resetBCommit f _ _ _ => cases f <;>
    first | (simp_all [InvCount, State.refresh]; done) |
      (simp_all [InvCount, State.refresh]; exact h2)
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvCount, State.refresh, State.arrive] <;>
    grind
  case checkPass k _ _ _ => cases k <;> simp_all [InvCount, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvCount, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvCount, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvCount, Site.loc]
  case done k _ _ _ _ => cases k <;> simp_all [InvCount, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvCount, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvCount, Site.next]
  all_goals simp_all [InvCount, State.refresh, State.arrive, State.repaired, State.exchanged]
  all_goals grind

theorem invExit_step {s s' : State ι X L} {e : Ev} (h : InvExit M s) (hs : Step M s e s') :
    InvExit M s' := by
  cases hs
  case attempt c hl _ => cases c <;> simp_all [InvExit, State.corrected] <;> grind
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp_all [InvExit, State.corrected] <;> grind
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvExit, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvExit, State.refresh]
  case resetAReenter f hl _ _ => cases f <;> simp_all [InvExit, State.refresh, State.arrive]
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvExit, State.repaired]
  case lateRepair hl _ => rcases hl with hl | hl <;>
    first | (simp_all [InvExit, State.repaired]; done) | (simp_all [InvExit, State.repaired]; grind)
  case resetBCommit f _ _ _ => cases f <;> simp_all [InvExit]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvExit, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvExit, Site.loc]
  case done k _ _ _ _ => cases k <;> simp_all [InvExit, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvExit, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvExit, Site.next]
  all_goals simp_all [InvExit, State.refresh, State.arrive, State.repaired, State.exchanged]
  all_goals grind

theorem invUse_step {s s' : State ι X L} {e : Ev} (h : InvUse s) (hs : Step M s e s') :
    InvUse s' := by
  obtain ⟨h1, h2⟩ := h
  have h3 : s.nFresh ≤ s.usesB := by omega
  cases hs
  case attempt c hl _ => cases c <;> simp_all [InvUse, State.corrected]
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp_all [InvUse, State.corrected]
  case resetA f hl _ _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvUse, State.refresh]
  case resetAHold f hl _ => cases f <;> rcases hl with hl | hl <;> simp_all [InvUse, State.refresh]
  case resetAReenter f _ _ _ => cases f <;> simp_all [InvUse, State.refresh, State.arrive]
  case resetBCommit f _ _ _ => cases f <;> simp_all [InvUse, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvUse, State.refresh, State.arrive]
  case resetB hl hu => simp_all [InvUse]
  case resetARepair hl _ => rcases hl with hl | hl <;> simp_all [InvUse, State.repaired]
  case checkPass k _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  case done k _ _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  case exhaustedRecord k _ _ _ => cases k <;> simp_all [InvUse, Site.next]
  all_goals simp_all [InvUse, State.refresh, State.arrive, State.repaired, State.exchanged]

end Invariants

/-! ### The theorems -/

section Theorems

variable {M}

theorem inv_of_reachable {s : State ι X L} (h : Reachable M s) :
    InvLoc s ∧ InvRun s ∧ InvVisit s ∧ InvKept M s ∧ InvCount s ∧ InvExit M s ∧ InvUse s := by
  induction h with
  | init h =>
    obtain ⟨h1, h2, ⟨h3, h3'⟩, h4, ⟨f1, f2, f3, f4, f5⟩, ⟨r1, r2, r3⟩,
      ⟨c1, c2, c3, c4, c5, c6, c7, c8, c9⟩⟩ := h
    refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · simp [InvLoc, h1, f2, f4]
    · simp [InvRun, h1, h3, h3', r1, r2, r3, Run.Ok]
    · simp [InvVisit, h1, c8]
    · simp [InvKept, h1, f3]
    · simp [InvCount, h1, c1, c2, c3, c4, c5, c6, c7]
    · simp [InvExit, h1]
    · simp [InvUse, h1, f5, c9]
  | step _ hs ih =>
    obtain ⟨i1, i2, i3, i4, i5, i6, i7⟩ := ih
    exact ⟨invLoc_step i1 hs, invRun_step i2 hs, invVisit_step i1 i3 hs, invKept_step i4 i1 hs,
      invCount_step i5 hs, invExit_step i6 hs, invUse_step i7 hs⟩

theorem invRep_of_reachable [Fintype ι] {s : State ι X L} (h : Reachable M s) : InvRep s := by
  induction h with
  | init h => exact ⟨h.rep.1, h.rep.2.1, by simp [h.counts, h.rep.2.2]⟩
  | step _ hs ih => exact invRep_step ih hs

/-- **Repairs per solve, its entry included.** Every non-accepting repair removes a structural label
from the basis, and a label removed twice never enters it again. So no label is removed more than
twice in the whole solve, and the repairs after the start (`nRepair`) together with the labels
removed at the entry number at most `2|ι|`. A repair at the entry removes at least one label too, so
the whole solve has at most `2|ι|` repairs. The cap on the counts is derived from the entry rule. -/
theorem repairs_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    (∀ j, s.rep j ≤ 2) ∧ s.nRepair + ∑ j, s.repEntry j ≤ 2 * Fintype.card ι := by
  obtain ⟨-, h2, h3⟩ := invRep_of_reachable h
  refine ⟨h2, ?_⟩
  calc s.nRepair + ∑ j, s.repEntry j ≤ ∑ j, s.rep j := h3
    _ ≤ ∑ _j : ι, 2 := Finset.sum_le_sum fun j _ => h2 j
    _ = 2 * Fintype.card ι := by simp [mul_comm]

/-! #### One protocol run -/

/-- The ladder pass of a protocol has at most 20 steps: it starts above the standing entry. -/
theorem ladder_steps_le {s : State ι X L} (h : Reachable M s) {pc : Pc} (hp : pc ≠ .refactor) :
    s.room pc ≤ 20 := by
  obtain ⟨-, ⟨h1, -⟩, -⟩ := inv_of_reachable h
  unfold State.room; split_ifs <;> first | contradiction | omega

/-- **Work of one protocol run.** The current (or last) run, and the run that the last restart cut
short, each make at most one opening refactorization, one protocol ladder pass, two correction
attempts, 20 repeated solves (one for each step of the ladder pass, whose test repeats the
correction's solve), and 23 factorizations: 21 at the ladder's entries, one rank-revealing one, and
one remake of the last accepted factorization. Without a remake the bound is 22; a remake happens
only in phase 1, when the ladder pass after a single correction rejects all its factorizations. Over
a whole protocol, restarts included, there is at most one opening refactorization. Not counted: the
factorizations of a repair event itself, and the refinement of a solve. -/
theorem protocol_bound {s : State ι X L} (h : Reachable M s) :
    s.run.Ok ∧ s.prev.Ok ∧ s.protRefactors ≤ 1 ∧
      ∀ r, r = s.run ∨ r = s.prev → r.work ≤ 23 ∧ (r.remakes = 0 → r.work ≤ 22) := by
  obtain ⟨-, ⟨-, -, h3, h4, h5, -⟩, -⟩ := inv_of_reachable h
  refine ⟨h3, h4, h5, fun r hr => ?_⟩
  have hk : r.Ok := by rcases hr with rfl | rfl <;> assumption
  obtain ⟨-, -, -, -, a4, a5, a6⟩ := hk
  unfold Run.work; omega

/-- **When a remake happens**: only in phase 1, when the ladder pass after an accurate first
correction has rejected every remaining entry. -/
theorem remake_only_when_rejected {s s' : State ι X L} {e : Ev} (hs : Step M s e s')
    (hr : s.run.remakes < s'.run.remakes) : s.phase = .one ∧ s.entry < 21 ∧
      (∃ k, s.loc = .prot k .ladder) ∧ (e = .exhaustedRecord ∨ e = .remakeFail) := by
  cases hs
  case exhaustedRecord k hl hp hM =>
    by_cases he : s.entry < 21
    · exact ⟨hp, he, ⟨k, hl⟩, .inl rfl⟩
    · simp [he] at hr
  case remakeFail k hl hp hM he => exact ⟨hp, he, ⟨k, hl⟩, .inr rfl⟩
  case attempt c _ _ => cases c <;> simp [State.cut] at hr
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> simp [State.cut] at hr
  case resetA f _ _ _ => cases f <;> simp [State.refresh] at hr
  case resetAHold f _ _ => cases f <;> simp [State.refresh] at hr
  case resetAReenter f _ _ _ => cases f <;> simp [State.refresh, State.arrive] at hr
  case resetBCommit f _ _ _ => cases f <;> simp [State.refresh] at hr
  case resetBReenter f _ _ _ => cases f <;> simp [State.refresh, State.arrive] at hr
  all_goals
    simp [State.refresh, State.arrive, State.repaired, State.exchanged, State.cut] at hr

/-- **How a protocol goes on.** Every step from inside a protocol moves strictly forward in the
program, or restarts after a repair, or leaves with the drift at most `etaF`, or (phase 1 only)
leaves with the record set, or ends the solve. So a run has at most six steps. -/
theorem protocol_progress {s s' : State ι X L} {e : Ev} {k : Site} {pc : Pc}
    (hl : s.loc = .prot k pc) (hs : Step M s e s') :
    (∃ pc', s'.loc = .prot k pc' ∧ pc.rank < pc'.rank ∧ s'.nRestart = s.nRestart) ∨
    (e = .restart ∧ s'.loc = .prot k .first ∧ s'.nRestart = s.nRestart + 1 ∧
      s'.nRepair = s.nRepair + 1) ∨
    (s'.loc = k.next ∧ M.drift s'.x s'.w ≤ M.etaF) ∨
    (s'.loc = k.next ∧ s'.phase = .one ∧ s'.unfix = true) ∨ ∃ r, s'.loc = .ended r := by
  cases hs
  case attempt c hl' hp =>
    obtain ⟨rfl, rfl⟩ : _ = k ∧ _ = pc := by simpa [hl'] using hl
    left; rcases hp with rfl | rfl <;> cases c <;> exact ⟨_, rfl, by decide, rfl⟩
  case attemptPass c _ _ hl' hp _ _ _ _ =>
    obtain ⟨rfl, rfl⟩ : _ = k ∧ _ = pc := by simpa [hl'] using hl
    left; rcases hp with rfl | rfl <;> cases c <;> exact ⟨_, rfl, by decide, rfl⟩
  all_goals simp_all [State.repaired]
  all_goals (obtain ⟨-, rfl⟩ := hl; simp [Pc.rank])

/-- **Statuses of a protocol.** The solve ends inside a protocol for the residual reason of its
site, for a failed solve only at the SECOND correction, or for a status of the factorization
itself. -/
theorem protocol_status {s s' : State ι X L} {e : Ev} {k : Site} {pc : Pc} {r : Reason}
    (h : Reachable M s) (hl : s.loc = .prot k pc) (hs : Step M s e s') (hr : s'.loc = .ended r) :
    r = k.residual ∨ r = .other ∨ (r = .solveResidual ∧ pc = .second) := by
  obtain ⟨-, ⟨-, -, -, -, -, h6⟩, -⟩ := inv_of_reachable h
  have h7 := h6 _ _ hl
  cases hs
  case attempt c hl' hp => cases c <;> simp at hr
  case attemptPass c _ _ hl' hp _ _ _ _ => cases c <;> simp at hr
  case done k' _ _ _ _ => cases k' <;> simp [Site.next] at hr
  case unfixable k' _ _ _ => cases k' <;> simp [Site.next] at hr
  case exhaustedRecord k' _ _ _ => cases k' <;> simp [Site.next] at hr
  case attemptFail hl' hp hq =>
    obtain ⟨rfl, rfl⟩ : _ = k ∧ _ = pc := by simpa [hl'] using hl
    rcases hp with rfl | rfl <;> simp_all
  all_goals simp_all

/-- **Phase 1 records and goes on.** In phase 1 a protocol ends the solve for the residual reason
only at the first correction, and only because that correction's own solve stayed inaccurate through
the whole ladder pass. A correction that is merely blocked never does. -/
theorem phase_one_residual {s s' : State ι X L} {e : Ev} {k : Site} {pc : Pc} (h : Reachable M s)
    (hM : M.rule = .current) (hl : s.loc = .prot k pc) (hp : s.phase = .one) (hs : Step M s e s')
    (hr : s'.loc = .ended k.residual) : pc = .first ∧ e = .exhaustedSolve := by
  obtain ⟨-, ⟨-, -, -, -, -, h6⟩, -⟩ := inv_of_reachable h
  have h7 := h6 _ _ hl
  cases hs
  case attempt c hl' _ => cases c <;> simp at hr
  case attemptPass c _ _ hl' _ _ _ _ _ => cases c <;> simp at hr
  case done k' _ _ _ _ => cases k' <;> simp [Site.next] at hr
  case unfixable k' _ _ _ => cases k' <;> simp [Site.next] at hr
  case exhaustedRecord k' _ _ _ => cases k' <;> simp [Site.next] at hr
  case exhaustedSolve hl' hp hq =>
    obtain ⟨rfl, rfl⟩ : _ = k ∧ _ = pc := by simpa [hl'] using hl
    rcases hp with rfl | rfl <;> simp_all
  case attemptFail => cases k <;> simp [Site.residual] at hr
  case protExit => cases k <;> simp [Site.residual] at hr
  case remakeFail => cases k <;> simp [Site.residual] at hr
  all_goals simp_all

/-- The last reading never ends a phase-1 solve. -/
theorem last_reading_phase_one {s s' : State ι X L} {e : Ev} {k : Site}
    (hl : s.loc = .prot k .last) (hp : s.phase = .one) (hs : Step M s e s') : s'.loc = k.next := by
  cases hs <;> simp_all [Pc.IsAttempt]

/-- **Restarts per solve.** Counted from the start; the entry of a solve runs no protocol. -/
theorem restarts_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nRestart ≤ 2 * Fintype.card ι := by
  obtain ⟨-, -, -, -, ⟨-, -, -, h4, -⟩, -⟩ := inv_of_reachable h
  have := (repairs_le h).2
  omega

/-- **The phase-1 record.** In phase 1 a protocol, restarted or not, never runs on a basis matrix
whose record is set, so at most one run per visit of a basis matrix ends by setting it. -/
theorem unfixable_once {s : State ι X L} (h : Reachable M s) :
    s.visitUnfix ≤ 1 ∧ (∀ k pc, s.loc = .prot k pc → s.phase = .one → s.unfix = false) := by
  obtain ⟨-, -, ⟨h1, -, h3⟩, -⟩ := inv_of_reachable h
  exact ⟨h1, h3⟩

/-! #### Checks only at quiescent points -/

/-- **Checks run only at quiescent points**: no exchange is in progress and no protocol, correction
move or re-evaluation is running. -/
theorem check_quiescent {s s' : State ι X L} {o : Settle} (h : Reachable M s)
    (hs : Step M s (.check o) s') : s.blk = false ∧ ∃ k : Site, s.loc = k.loc := by
  obtain ⟨⟨h1, -⟩, -⟩ := inv_of_reachable h
  have hk : ∃ k : Site, s.loc = k.loc := by cases hs <;> exact ⟨_, ‹_›⟩
  refine ⟨?_, hk⟩
  obtain ⟨k, hk⟩ := hk
  by_contra hb
  rcases h1 (by simpa using hb) with h | ⟨r, h⟩ <;> cases k <;> simp_all [Site.loc]

/-- **No raised check is lost.** A pending check stops being pending only when a check runs (which
settles all of them), at the end of a re-evaluation of the exit tests, or, for the check of the
phase-2 start, when a reset move there enters phase 1 again. -/
theorem pending_settled {s s' : State ι X L} {e : Ev} {j : Kind} (h : Reachable M s)
    (hs : Step M s e s') (hj : j ∈ s.pend) (hj' : j ∉ s'.pend) :
    ((∃ o, e = .check o) ∧ s'.pend = ∅) ∨ s.loc = .reeval ∨
      (j = .hand ∧ s.loc = .hand ∧ s'.loc = .start ∧ s'.phase = .one) := by
  obtain ⟨⟨-, h2, -⟩, -⟩ := inv_of_reachable h
  cases hs
  case attempt c _ _ => cases c <;> exact absurd hj hj'
  case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> exact absurd hj hj'
  case resetA f _ _ _ => cases f <;> exact absurd hj hj'
  case resetAHold f _ _ => cases f <;> exact absurd hj hj'
  case resetAReenter f hl _ _ =>
    have hjh : j = .hand := by
      by_contra hne
      exact hj' (by simpa [State.arrive, hne] using hj)
    subst hjh
    rcases h2 hj with h | ⟨r, h⟩
    · exact .inr (.inr ⟨rfl, h, rfl, rfl⟩)
    · simp [h] at hl
  case resetBCommit f _ _ _ => cases f <;> exact absurd hj hj'
  case resetBReenter f _ _ _ => cases f <;> exact absurd hj hj'
  case reach =>
    refine absurd ?_ hj'; simp only [State.stepRaise]; split_ifs <;> simp [hj]
  case move =>
    refine absurd ?_ hj'; simp only [State.stepRaise, State.arrive]; split_ifs <;> simp [hj]
  case checkPass => exact .inl ⟨⟨_, rfl⟩, rfl⟩
  case checkStamp => exact .inl ⟨⟨_, rfl⟩, rfl⟩
  case checkSkip => exact .inl ⟨⟨_, rfl⟩, rfl⟩
  case checkRun => exact .inl ⟨⟨_, rfl⟩, rfl⟩
  case reevalExit hl => exact .inr (.inl hl)
  case reevalGoOn hl => exact .inr (.inl hl)
  all_goals
    simp_all [State.refresh, State.arrive, State.repaired, State.exchanged]

/-- An iteration's work begins only when nothing is pending. -/
theorem work_starts_clear {s s' : State ι X L} {e : Ev} (hs : Step M s e s') (hl : s.loc = .start)
    (hl' : s'.loc = .body) : s'.pend = ∅ := by
  cases hs
  case resetA f _ _ _ => cases f <;> simp_all [State.refresh]
  case resetAHold f _ _ => cases f <;> simp_all [State.refresh]
  all_goals simp_all [State.arrive, State.repaired]

/-- **The start of phase 2.** Its check is always pending there and the phase-1 record never settles
it. When phase 2 begins its work, the drift of every working row is at most `etaF`: by a reading at
the current stamp, or by a phase-2 protocol that ended within `etaF`. A solve that ends there, or a
reset move that enters phase 1 again, does not reach this point. -/
theorem phase_two_start {s : State ι X L} (h : Reachable M s) :
    (s.loc = .hand → .hand ∈ s.pend ∧ s.phase = .two ∧ ∀ s', ¬ Step M s (.check .skip) s') ∧
    (s.loc = .handDone → s.phase = .two ∧ M.drift s.x s.w ≤ M.etaF) := by
  obtain ⟨⟨-, -, h3, h4, -⟩, -, -, ⟨-, h7⟩, -⟩ := inv_of_reachable h
  refine ⟨fun hl => ⟨h3 hl, h4 (.inl hl), fun s' hs => ?_⟩, fun hl => ⟨h4 (.inr (.inl hl)), h7 hl⟩⟩
  cases hs with
  | checkSkip k _ _ hk => exact hk.2.2 (h3 hl)

/-- **Protocols started.** Each quiescent point with a failing check starts at most one protocol;
the other runs are restarts, each after a non-accepting repair. Quiescent points are bounded only
by the iteration budget, which is not modelled. -/
theorem runs_started_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nStart + s.nRestart ≤ s.nFail + s.nRestart ∧ s.nFail ≤ s.nQuiet ∧
      s.nRestart ≤ 2 * Fintype.card ι := by
  obtain ⟨-, -, -, -, ⟨h1, h2, -⟩, -⟩ := inv_of_reachable h
  exact ⟨by omega, by omega, restarts_le h⟩

/-! #### The exit -/

/-- **An answer that is acted on.** Since that answer no label changed (so no protocol restarted),
one check ran, at most one protocol ran, and the exit tests were evaluated once more exactly when a
correction was committed or the protocol refactorized; if `x` differs from the point the tests
answered at, they were evaluated again. No check is pending. -/
theorem answer_acted_on {s s' : State ι X L} {b : Bool} (h : Reachable M s)
    (hs : Step M s (.act b) s') :
    s.xRepairs = 0 ∧ s.xChecks = 1 ∧ s.xProts ≤ 1 ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.xAns ≠ some s.x → s.xEvals = 1) ∧ s.pend = ∅ := by
  obtain ⟨⟨-, -, -, -, h5, -⟩, -, -, -, -, h6, -⟩ := inv_of_reachable h
  have hl : s.loc = .final := by cases hs <;> assumption
  simp only [InvExit, hl] at h6
  obtain ⟨a1, a2, a3, -, a5, a6, -⟩ := h6
  refine ⟨a3, a1, a2, a5, fun hx => ?_, h5 (.inr (.inl hl))⟩
  have : s.moved = true := by by_contra hm; exact hx (a6 (by simpa using hm))
  simp [a5, this]

/-- **The answer that is acted on was computed with the standing factors**, with or without a reset
move before it. That the exit tests themselves answer with the standing factors is part of the rules
here. (Under the former rule this fails: `former_stale_answer`.) -/
theorem answer_not_stale {s s' : State ι X L} {b : Bool} (h : Reachable M s)
    (hM : M.rule = .current) (hs : Step M s (.act b) s') : s.stale = false := by
  obtain ⟨-, -, -, -, -, h6, -⟩ := inv_of_reachable h
  have hl : s.loc = .final := by cases hs <;> assumption
  simp only [InvExit, hl] at h6
  exact h6.2.2.2.2.2.2 hM

/-- **A label change discards the answer.** Once a repair happened after the answer, the only steps
from `checked` are the discard, which goes to an iteration start, and the end of the solve. -/
theorem label_change_discards {s s' : State ι X L} {e : Ev} (h : Reachable M s)
    (hl : s.loc = .checked) (hr : 0 < s.xRepairs) (hs : Step M s e s') :
    (e = .discard ∧ s'.loc = .start) ∨ ∃ r, s'.loc = .ended r := by
  obtain ⟨-, -, -, -, -, h6, -⟩ := inv_of_reachable h
  simp only [InvExit, hl] at h6
  have hrel : s.relab = true := by
    by_contra hc
    have := (h6.2.2.2.1 (by simpa using hc)).1
    omega
  clear h6 h
  cases hs <;> simp_all [State.arrive]

/-- **Discards per solve**, starts of the reset move at an exit, and fresh evaluations of the exit
tests that such a move made necessary (it committed a point, or it refactorized). A reset move that
enters phase 1 again, or is broken off by a repair, starts an iteration instead. -/
theorem discards_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nDiscard ≤ 2 * Fintype.card ι ∧ s.nFresh ≤ s.usesB ∧ s.usesB ≤ 2 := by
  obtain ⟨-, -, -, -, ⟨-, -, -, -, h5, -⟩, -, ⟨h7, h8⟩⟩ := inv_of_reachable h
  exact ⟨by have := (repairs_le h).2; omega, by omega, h7⟩

/-! #### The two groups in one statement each -/

/-- **Checks, in one statement**: when a check runs, how a raised check is settled, what holds when
phase 2 begins, and how many protocols start. -/
theorem quiescent_only [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    (∀ o s', Step M s (.check o) s' → s.blk = false ∧ ∃ k : Site, s.loc = k.loc) ∧
    (∀ e s' j, Step M s e s' → j ∈ s.pend → j ∉ s'.pend →
      ((∃ o, e = .check o) ∧ s'.pend = ∅) ∨ s.loc = .reeval ∨
        (j = .hand ∧ s.loc = .hand ∧ s'.loc = .start ∧ s'.phase = .one)) ∧
    (s.loc = .hand → .hand ∈ s.pend ∧ ∀ s', ¬ Step M s (.check .skip) s') ∧
    (s.loc = .handDone → s.phase = .two ∧ M.drift s.x s.w ≤ M.etaF) ∧
    s.nStart ≤ s.nFail ∧ s.nFail ≤ s.nQuiet ∧ s.nRestart ≤ 2 * Fintype.card ι := by
  obtain ⟨h1, h2, h3⟩ := runs_started_le h
  have h4 := phase_two_start h
  exact ⟨fun _ _ hs => check_quiescent h hs, fun _ _ _ hs hj hj' => pending_settled h hs hj hj',
    fun hl => ⟨(h4.1 hl).1, (h4.1 hl).2.2⟩, h4.2, by omega, h2, h3⟩

/-- **The exit, in one statement**: an answer is either discarded after a label change, at most
`2|ι|` times per solve, or acted on after one check, at most one protocol and at most one
re-evaluation, counted from the last exit answer, and with the standing factors. A reset move that
commits or refactorizes closes the exit; the evaluation it forces opens the next one, at most twice
per solve. The bounds are per exit answer, not per iteration. -/
theorem exit_rerun_bound [Fintype ι] {s : State ι X L} (h : Reachable M s)
    (hM : M.rule = .current) :
    (∀ b s', Step M s (.act b) s' → s.xRepairs = 0 ∧ s.xChecks = 1 ∧ s.xProts ≤ 1 ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.xAns ≠ some s.x → s.xEvals = 1) ∧ s.pend = ∅ ∧ s.stale = false) ∧
    (s.loc = .checked → 0 < s.xRepairs → ∀ e s', Step M s e s' →
      (e = .discard ∧ s'.loc = .start) ∨ ∃ r, s'.loc = .ended r) ∧
    s.nDiscard ≤ 2 * Fintype.card ι ∧ s.nFresh ≤ s.usesB ∧ s.usesB ≤ 2 := by
  refine ⟨fun _ _ hs => ?_, fun hl hr _ _ hs => label_change_discards h hl hr hs, discards_le h⟩
  obtain ⟨h1, h2, h3, h4, h5, h6⟩ := answer_acted_on h hs
  exact ⟨h1, h2, h3, h4, h5, h6, answer_not_stale h hM hs⟩

end Theorems

/-! ### Runs: the hypotheses can be met, the bounds are reached, and what is NOT true

Each of the following runs starts at a legal start of a solve. In all of them the drift is just the
value of `x`, with `tauR = 1` and `etaF = 2`, and there is one structural label. They are runs of
the RULES: whether shipped arithmetic can produce each numerical outcome is not claimed. The names
that begin with `former` are runs of the former rules. -/

section Runs

/-- The drift is the iterate itself; the current rules unless stated. A degenerate model: the
working data have one value, so the drift does not depend on them. -/
noncomputable def toy (r : Rule := .current) : Model ℕ Unit where
  drift x _ := x
  tauR := 1
  etaF := 2
  tauR_nonneg := by norm_num
  tauR_le := by norm_num
  rule := r

/-- A start with iterate `x`, factors updated or not, and ladder entry `e`; one count check
pending. Degenerate in size: one structural label, and it is basic. -/
def toyStart (x : ℕ) (upd : Bool) (e : ℕ) : State (Fin 1) ℕ Unit where
  loc := .start
  phase := .one
  x := x
  w := ()
  updated := upd
  entry := e
  latch := false
  basic := {0}
  rep := fun _ => 0
  repEntry := fun _ => 0
  unfix := false
  blk := false
  pend := {.count}
  kept := none
  thr := .tau
  passSpent := false
  moved := false
  refac := false
  relab := false
  usesB := 0
  run := {}
  prev := {}
  protRefactors := 0
  nStart := 0
  nRestart := 0
  nRepair := 0
  nDiscard := 0
  nQuiet := 1
  nFail := 0
  failedHere := false
  visitUnfix := 0
  nFresh := 0
  xAns := none
  xChecks := 0
  xProts := 0
  xEvals := 0
  xRepairs := 0
  stale := false

theorem toyStart_reachable {M : Model ℕ Unit} (x : ℕ) (upd : Bool) {e : ℕ} (h1 : 1 ≤ e)
    (h2 : e ≤ 21) : Reachable M (toyStart x upd e) :=
  .init ⟨rfl, rfl, ⟨h1, h2⟩, ⟨by simp [toyStart], by simp [toyStart], rfl⟩,
    ⟨rfl, rfl, rfl, by simp [toyStart], rfl⟩,
    ⟨rfl, rfl, rfl⟩, ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩⟩

/-- **A solve may start with labels already removed**: repairs at its entry removed the one label
twice, so the per-label limit is used up and no repair is left for the solve. A degenerate instance:
one structural label, and none is basic. -/
theorem entry_repair_start : ∃ s : State (Fin 1) ℕ Unit, Init s ∧ s.rep 0 = 2 ∧ s.basic = ∅ ∧
    s.nRepair = 0 ∧ ∑ j, s.repEntry j = 2 * Fintype.card (Fin 1) :=
  ⟨{ toyStart 0 false 1 with basic := ∅, rep := fun _ => 2, repEntry := fun _ => 2 },
    ⟨rfl, rfl, ⟨le_rfl, by simp [toyStart]⟩, ⟨by simp, by simp, rfl⟩,
      ⟨rfl, rfl, rfl, by simp [toyStart], rfl⟩, ⟨rfl, rfl, rfl⟩,
      ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩⟩, rfl, rfl, rfl, by simp⟩

/-- A run segment with its events. -/
inductive Steps {ι X L : Type*} [DecidableEq ι] (M : Model X L) :
    State ι X L → List Ev → State ι X L → Prop
  | nil {s} : Steps M s [] s
  | cons {s e s' es s''} : Step M s e s' → Steps M s' es s'' → Steps M s (e :: es) s''

theorem Steps.reachable {ι X L : Type*} [DecidableEq ι] {M : Model X L} {s s' : State ι X L}
    {es : List Ev} (h : Steps M s es s') (hs : Reachable M s) : Reachable M s' := by
  induction h with
  | nil => exact hs
  | cons h _ ih => exact ih (hs.step h)

/-- **The bounds of a run without a remake are reached together**: one opening refactorization, one
ladder pass of 20 steps, two corrections, 21 factorizations and one rank-revealing one, with nothing
corrected; phase 1 sets its record and goes on. -/
theorem protocol_bound_sharp : ∃ s : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.loc = .body ∧
    s.unfix = true ∧ s.visitUnfix = 1 ∧
    s.run = {
      refactors := 1, passes := 1, redone := 20, corrections := 2
      factorizations := 21, rankReveals := 1 } := by
  have r0 : Reachable toy _ := toyStart_reachable 3 true (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkRun .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]) (by simp [StampOk, toyStart])
    (by simp [SkipOk, toyStart]))
  have r2 := r1.step (.refactorOk (e := 1) (b := true) rfl le_rfl (by norm_num)
    (by simp [RevealOk, toyStart]))
  have r3 := r2.step (.attempt none rfl (.inl rfl))
  have r4 := r3.step (.readLadder rfl (by norm_num [toy, toyStart, State.corrected]) rfl)
  have r5 := r4.step (.ladderOk (n := 20) (b := false) rfl (by norm_num)
    (by norm_num [State.corrected]) (by simp [RevealOk]))
  have r6 := r5.step (.attempt none rfl (.inr rfl))
  have r7 := r6.step (.unfixable rfl (by norm_num [toy, toyStart, State.corrected]) rfl)
  exact ⟨_, r7, rfl, rfl, rfl, rfl⟩

/-- **23 factorizations are reached**: the opening refactorization is accepted at entry 1 with a
rank-revealing factorization, the correction is blocked, the ladder pass rejects all 20 further
entries, and the last accepted factorization is made again. Phase 1 sets its record and goes on. -/
theorem remake_reached : ∃ s : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.loc = .body ∧
    s.unfix = true ∧ s.entry = 1 ∧ s.run.work = 23 ∧
    s.run = {
      refactors := 1, passes := 1, redone := 20, corrections := 1
      factorizations := 21, rankReveals := 1, remakes := 1 } := by
  have r0 : Reachable toy _ := toyStart_reachable 3 true (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkRun .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]) (by simp [StampOk, toyStart])
    (by simp [SkipOk, toyStart]))
  have r2 := r1.step (.refactorOk (e := 1) (b := true) rfl le_rfl (by norm_num)
    (by simp [RevealOk, toyStart]))
  have r3 := r2.step (.attempt none rfl (.inl rfl))
  have r4 := r3.step (.readLadder rfl (by norm_num [toy, toyStart, State.corrected]) rfl)
  have r5 := r4.step (.exhaustedRecord rfl rfl rfl)
  exact ⟨_, r5, rfl, rfl, rfl, rfl, rfl⟩

/-- **The former rule let a blocked correction end a phase-1 solve** (RULE-LEVEL). The factors are
fresh, the first correction's solve is accurate and is merely blocked, and the standing
factorization is the ladder's last entry: the ladder pass has no step left, so it is exhausted
without one factorization, and the solve ends. Now excluded by `phase_one_residual`. -/
theorem former_phase_one_ends_blocked : ∃ s s' : State (Fin 1) ℕ Unit,
    Reachable (toy .former) s ∧ s.phase = .one ∧ Step (toy .former) s .formerExhausted s' ∧
    s'.loc = .ended .residual ∧ s'.run.factorizations = 0 ∧ s'.run.corrections = 1 := by
  have r0 : Reachable (toy .former) _ :=
    toyStart_reachable 3 false (e := 21) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkRun .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]) (by simp [StampOk, toyStart])
    (by simp [SkipOk, toyStart]))
  have r2 := r1.step (.attempt none rfl (.inl rfl))
  have r3 := r2.step (.readLadder rfl (by norm_num [toy, toyStart, State.corrected]) rfl)
  exact ⟨_, _, r3, rfl, .formerExhausted rfl rfl rfl, rfl, rfl, rfl⟩

/-- **A raised check need not wait for an iteration start** (RULE-LEVEL). A check raised while the
multipliers are computed is settled at the exit answer of the same iteration. -/
theorem raised_check_settled_at_exit : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧
    s.loc = .body ∧ .fresh ∈ s.pend ∧ Steps toy s [.answer, .check .pass] s' ∧ s'.pend = ∅ := by
  have r0 : Reachable toy _ := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.refresh (e := 1) (l := false) rfl le_rfl (by norm_num))
  exact ⟨_, _, r2, rfl, by simp, .cons (.answer rfl rfl) (.cons (.checkPass .exit rfl (by simp)
    (by norm_num [toy, toyStart, State.due, Thr.val, State.arrive, State.refresh])) .nil), rfl⟩

/-- **The start of phase 2 may be left without any check** (RULE-LEVEL). A reset move that comes
first there can enter phase 1 again. -/
theorem hand_left_without_check : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.loc = .hand ∧
    Step toy s .resetAReenter s' ∧ s'.loc = .start ∧ s'.phase = .one := by
  have r0 : Reachable toy _ := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.answer rfl rfl)
  have r3 := r2.step (.checkPass .exit rfl (by simp)
    (by norm_num [toy, toyStart, State.due, Thr.val, State.arrive]))
  have r4 := r3.step (.stands rfl rfl rfl rfl)
  have r5 := r4.step (.actHand rfl rfl)
  exact ⟨_, _, r5, rfl, .resetAReenter 0 () (f := none) (.inr rfl) (by simp [FreshOk])
    (by norm_num [toy]), rfl, rfl⟩

/-- **"No second drift check before the answer is acted on" fails if a committed reset move counts
as part of the same exit** (RULE-LEVEL). From one exit answer, with no label change, no discard and
no new iteration, the run makes a protocol, a re-evaluation, a reset move, a fresh evaluation and a
SECOND drift check before anything is acted on. The bounds of `answer_acted_on` therefore count from
the LAST exit answer; a committed reset move closes one exit and opens the next, at most twice per
solve. -/
theorem second_check_after_reset : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧
    s.loc = .answered ∧ s'.nRepair = s.nRepair ∧
    Steps toy s [.check .run, .attempt, .done, .reeval, .reevalExit, .resetB, .resetBCommit,
      .answer, .check .pass, .stands, .act false] s' := by
  have r0 : Reachable toy _ := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.move 3 () rfl rfl)
  have r3 := r2.step (.noCheck rfl (by simp [State.arrive, State.stepRaise, toyStart]))
  have r4 := r3.step (.answer rfl rfl)
  refine ⟨_, _, r4, rfl, ?_, .cons (.checkRun .exit rfl (by simp)
    (by norm_num [toy, State.due, Thr.val, State.arrive])
    (by simp [StampOk, toyStart, State.arrive]) (by simp [SkipOk, toyStart, State.arrive]))
    (.cons (.attempt (some 0) rfl (.inl rfl))
    (.cons (.done rfl (.inl rfl) (by norm_num [toy, State.corrected]))
    (.cons (.reeval rfl rfl (.inl rfl))
    (.cons (.reevalExit rfl)
    (.cons (.resetB rfl (by norm_num [toyStart, State.arrive, State.corrected]))
    (.cons (.resetBCommit 0 () (f := none) rfl (by simp [FreshOk]) (by norm_num [toy]))
    (.cons (.answer rfl rfl)
    (.cons (.checkPass .exit rfl (by simp)
      (by norm_num [toy, State.due, Thr.val, State.arrive, State.refresh]))
    (.cons (.stands rfl rfl rfl rfl)
    (.cons (.act .other rfl) .nil))))))))))⟩
  rfl

/-- **The former rule let an answer be acted on with the wrong factors** (RULE-LEVEL). A reset move
whose correction solve refactorized (accepted, labels unchanged) and which then commits nothing left
the exit answer standing, although the multipliers it rests on were computed with the previous
factors. Now excluded by `answer_not_stale`. -/
theorem former_stale_answer : ∃ s s' : State (Fin 1) ℕ Unit, Reachable (toy .former) s ∧
    Step (toy .former) s (.act false) s' ∧ s.stale = true ∧ s.xEvals = 0 ∧ s.moved = false ∧
    s.refac = false := by
  have r0 : Reachable (toy .former) _ :=
    toyStart_reachable 0 true (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.answer rfl rfl)
  have r3 := r2.step (.checkPass .exit rfl (by simp)
    (by norm_num [toy, toyStart, State.due, Thr.val, State.arrive]))
  have r4 := r3.step (.stands rfl rfl rfl rfl)
  have r5 := r4.step (.resetB rfl (by norm_num [toyStart, State.arrive]))
  have r6 := r5.step (.formerHold (p := (1, false)) rfl (by simp [FreshOk]) rfl)
  exact ⟨_, _, r6, .act .other rfl, rfl, rfl, rfl, rfl⟩

/-- **The discard branch is reached**: a repair inside the exit's protocol, a restart, and the
answer is discarded; the drifting row left with the repair, so the restarted run ends at once. -/
theorem discard_reached : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ Step toy s .discard s' ∧
    s'.nRestart = 1 ∧ s'.nDiscard = 1 ∧ s'.rep 0 = 1 ∧ s'.basic = ∅ := by
  have r0 : Reachable toy _ := toyStart_reachable 0 true (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.move 2 () rfl rfl)
  have r3 := r2.step (.noCheck rfl (by simp [State.arrive, State.stepRaise, toyStart]))
  have r4 := r3.step (.answer rfl rfl)
  have r5 := r4.step (.checkRun .exit rfl (by simp)
    (by norm_num [toy, State.due, Thr.val, State.arrive])
    (by simp [StampOk, toyStart, State.arrive]) (by simp [SkipOk, toyStart, State.arrive]))
  have r6 := r5.step (.restart (pc := .refactor) (R := {0}) (w' := ()) (n := 1) (e := 1) (l := true)
    rfl (by simp) (by simp) (by simp [State.room])
    ⟨by simp [toyStart, State.arrive], by simp, le_rfl, by norm_num⟩)
  have r7 := r6.step (.attempt none rfl (.inl rfl))
  have r8 := r7.step (.done rfl (.inl rfl)
    (by norm_num [toy, State.corrected, State.repaired, State.arrive]))
  exact ⟨_, _, r8, .discard rfl rfl, rfl, rfl, rfl, by
    simp [State.arrive, State.corrected, State.repaired, toyStart]⟩

section Coverage

attribute [local simp] toy toyStart State.arrive State.refresh State.repaired State.corrected
  State.exchanged State.stepRaise State.due Thr.val StampOk SkipOk RevealOk FreshOk RepairOk EntryOk

/-- **Every current rule is used by some run.** The labels name the rules of `Step` one by one, so
no theorem above holds only because a rule can never fire. The runs are those of the degenerate
model `toy`. The two former rules are used by the two runs of the former rules above. -/
theorem every_rule_used (e : Ev) (h1 : e ≠ .formerExhausted) (h2 : e ≠ .formerHold) :
    ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ Step toy s e s' := by
  -- an iteration in phase 1, and an exchange
  have a0 : Reachable toy _ := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
  have a1 := a0.step (.checkPass .start rfl (by simp) (by simp))
  have a2 := a1.step (.reach 0 () rfl rfl)
  have a3 := a1.step (.move 0 () rfl rfl)
  -- an exit without a protocol, the reset move there, and the start of phase 2
  have b1 := a1.step (.answer rfl rfl)
  have b2 := b1.step (.checkPass .exit rfl (by simp) (by simp))
  have b3 := b2.step (.stands rfl rfl rfl rfl)
  have b4 := b3.step (.resetB rfl (by simp))
  have b5 := b3.step (.lateRepair (R := {0}) (e := 1) (l := false) () (.inr rfl) (by simp))
  have b6 := b3.step (.actHand rfl rfl)
  have b7 := b6.step (.checkPass .hand rfl (by simp) (by simp))
  -- a protocol in phase 1 that corrects nothing
  have c0 : Reachable toy _ := toyStart_reachable 3 true (e := 1) (by norm_num) (by norm_num)
  have c1 := c0.step (.checkRun .start rfl (by simp) (by norm_num) (by simp) (by simp))
  have c2 := c1.step (.refactorOk (e := 1) (b := false) rfl le_rfl (by norm_num) (by simp))
  have c3 := c2.step (.attempt none rfl (.inl rfl))
  have c4 := c3.step (.readLadder rfl (by norm_num) rfl)
  have c5 := c4.step (.ladderOk (n := 1) (b := false) rfl (by norm_num) (by norm_num) (by simp))
  have c6 := c5.step (.attempt none rfl (.inr rfl))
  -- the record then settles a check
  have c7 := c4.step (.exhaustedRecord rfl rfl rfl)
  have c8 := (c7.step (.count rfl)).step (.move 3 () rfl rfl)
  -- the first correction's own solve uses the ladder pass
  have d1 := c2.step (.attemptPass none (n := 1) (b := false) rfl (.inl rfl) rfl (by norm_num)
    (by norm_num) (by simp))
  have d2 := d1.step (.readSecond rfl (by norm_num) rfl)
  -- a protocol that corrects, and a later check at the same stamp
  have e1 := c2.step (.attempt (some 2) rfl (.inl rfl))
  have e2 := e1.step (.done rfl (.inl rfl) (by simp))
  have e3 := (e2.step (.count rfl)).step (.move 2 () rfl rfl)
  -- a protocol in phase 2
  have f1 := (b7.step (.begin rfl)).step (.move 3 () rfl rfl)
  have f2 := f1.step (.checkRun .start rfl (by norm_num) (by norm_num) (by simp) (by simp))
  have f3 := f2.step (.attempt none rfl (.inl rfl))
  have f4 := f3.step (.readLadder rfl (by norm_num) rfl)
  have f5 := f4.step (.ladderOk (n := 1) (b := false) rfl (by norm_num) (by norm_num) (by simp))
  have f6 := f5.step (.attempt none rfl (.inr rfl))
  -- a protocol at an exit
  have g1 := (a1.step (.move 3 () rfl rfl)).step (.noCheck rfl (by simp))
  have g2 := g1.step (.answer rfl rfl)
  have g3 := g2.step (.checkRun .exit rfl (by simp) (by norm_num) (by simp) (by simp))
  have g4 := g3.step (.attempt (some 0) rfl (.inl rfl))
  have g5 := g4.step (.done rfl (.inl rfl) (by simp))
  have g6 := g5.step (.reeval rfl rfl (.inl rfl))
  cases e
  case drop => exact ⟨_, _, a1, .drop () rfl rfl⟩
  case refresh => exact ⟨_, _, a1, .refresh (e := 1) (l := false) rfl le_rfl (by norm_num)⟩
  case count => exact ⟨_, _, a1, .count rfl⟩
  case reach => exact ⟨_, _, a1, .reach 0 () rfl rfl⟩
  case move => exact ⟨_, _, a1, .move 0 () rfl rfl⟩
  case commit => exact ⟨_, _, a2, .commit (B' := {0}) () rfl rfl (by simp)⟩
  case commitFresh =>
    exact ⟨_, _, a2, .commitFresh (B' := {0}) () (e := 1) (l := false) rfl rfl (by simp) le_rfl
      (by norm_num)⟩
  case commitRepair =>
    exact ⟨_, _, a2, .commitRepair (B' := {0}) (R := {0}) () (e := 1) (l := false) rfl rfl (by simp)
      (by simp)⟩
  case repair => exact ⟨_, _, a1, .repair (R := {0}) () (e := 1) (l := false) rfl (by simp)⟩
  case answer => exact ⟨_, _, a1, .answer rfl rfl⟩
  case noCheck => exact ⟨_, _, a3, .noCheck rfl (by simp)⟩
  case check o =>
    cases o
    · exact ⟨_, _, a0, .checkPass .start rfl (by simp) (by simp)⟩
    · exact ⟨_, _, e3, .checkStamp .start rfl (by simp) (by simp)⟩
    · exact ⟨_, _, c8, .checkSkip .start rfl (by simp) (by simp)⟩
    · exact ⟨_, _, c0, .checkRun .start rfl (by simp) (by norm_num) (by simp) (by simp)⟩
  case resetA => exact ⟨_, _, a0, .resetA 0 () (f := none) (.inl rfl) (by simp) (by simp)⟩
  case resetAHold => exact ⟨_, _, a0, .resetAHold (f := none) (.inl rfl) (by simp)⟩
  case resetAReenter =>
    exact ⟨_, _, b6, .resetAReenter 0 () (f := none) (.inr rfl) (by simp) (by simp)⟩
  case resetARepair =>
    exact ⟨_, _, a0, .resetARepair (R := {0}) () (e := 1) (l := false) (.inl rfl) (by simp)⟩
  case begin => exact ⟨_, _, b7, .begin rfl⟩
  case refactorOk =>
    exact ⟨_, _, c1, .refactorOk (e := 1) (b := false) rfl le_rfl (by norm_num) (by simp)⟩
  case attempt => exact ⟨_, _, c2, .attempt none rfl (.inl rfl)⟩
  case attemptPass =>
    exact ⟨_, _, c2, .attemptPass none (n := 1) (b := false) rfl (.inl rfl) rfl (by norm_num)
      (by norm_num) (by simp)⟩
  case attemptFail => exact ⟨_, _, d2, .attemptFail rfl (.inr rfl) rfl⟩
  case exhaustedSolve => exact ⟨_, _, c2, .exhaustedSolve rfl (.inl rfl) rfl⟩
  case done => exact ⟨_, _, e1, .done rfl (.inl rfl) (by simp)⟩
  case readLadder => exact ⟨_, _, c3, .readLadder rfl (by norm_num) rfl⟩
  case readSecond => exact ⟨_, _, d1, .readSecond rfl (by norm_num) rfl⟩
  case ladderOk =>
    exact ⟨_, _, c4, .ladderOk (n := 1) (b := false) rfl (by norm_num) (by norm_num) (by simp)⟩
  case exhaustedRecord => exact ⟨_, _, c4, .exhaustedRecord rfl rfl rfl⟩
  case remakeFail => exact ⟨_, _, c4, .remakeFail rfl rfl rfl (by norm_num)⟩
  case exhaustedEnd => exact ⟨_, _, f4, .exhaustedEnd rfl rfl⟩
  case formerExhausted => exact absurd rfl h1
  case unfixable => exact ⟨_, _, c6, .unfixable rfl (by norm_num) rfl⟩
  case residual => exact ⟨_, _, f6, .residual rfl (by norm_num) rfl⟩
  case restart =>
    exact ⟨_, _, c2, .restart (pc := .first) (R := {0}) () (n := 0) (e := 1) (l := false) rfl
      (by simp) (by simp) (Nat.zero_le _) (by simp)⟩
  case protExit =>
    exact ⟨_, _, c2, .protExit (pc := .first) (n := 0) (b := false) rfl (by simp) (by simp)
      (Nat.zero_le _) (by simp)⟩
  case discard => exact ⟨_, _, b5, .discard rfl rfl⟩
  case reeval => exact ⟨_, _, g5, .reeval rfl rfl (.inl rfl)⟩
  case stands => exact ⟨_, _, b2, .stands rfl rfl rfl rfl⟩
  case reevalRefresh =>
    exact ⟨_, _, g6, .reevalRefresh (e := 1) (l := false) rfl le_rfl (by norm_num)⟩
  case reevalExit => exact ⟨_, _, g6, .reevalExit rfl⟩
  case reevalGoOn => exact ⟨_, _, g6, .reevalGoOn rfl⟩
  case lateRepair =>
    exact ⟨_, _, g6, .lateRepair (R := {0}) () (e := 1) (l := false) (.inl rfl) (by simp)⟩
  case resetB => exact ⟨_, _, b3, .resetB rfl (by simp)⟩
  case resetBCommit => exact ⟨_, _, b4, .resetBCommit 0 () (f := none) rfl (by simp) (by simp)⟩
  case resetBHold => exact ⟨_, _, b4, .resetBHold rfl⟩
  case resetBFresh => exact ⟨_, _, b4, .resetBFresh (p := (1, false)) rfl (by simp) rfl⟩
  case formerHold => exact absurd rfl h2
  case resetBReenter => exact ⟨_, _, b4, .resetBReenter 0 () (f := none) rfl (by simp) (by simp)⟩
  case resetBRepair =>
    exact ⟨_, _, b4, .resetBRepair (R := {0}) () (e := 1) (l := false) rfl (by simp)⟩
  case act b =>
    cases b
    · exact ⟨_, _, b3, .act .other rfl⟩
    · exact ⟨_, _, b3, .actHand rfl rfl⟩
  case stop => exact ⟨_, _, a1, .stop .other (by simp [Site.next]) (by simp [Site.next])⟩

end Coverage

end Runs

end DriftModel

end QpKernelProofs
