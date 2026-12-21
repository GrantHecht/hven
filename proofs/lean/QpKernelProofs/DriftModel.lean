import Mathlib.Basic.Real.Basic
import Mathlib.Data.Fintype.BigOperators
import Mathlib.Tactic

/-!
# Drift control: one machine for the protocol, the checks and the exit

UNREVIEWED. An abstract machine of how a two-phase active-set kernel keeps the drift of its
working rows small, and three groups of theorems about its runs.

The kernel stores the iterate `x`. A working row should sit at its target; the computed distance
from the target is the row's DRIFT. Drift is read by CHECKS and reduced by a PROTOCOL of at most two
correction moves. The two thresholds are `tauR` (a check that follows a factorization, a count or an
exit answer) and the larger `etaF` (every other check, and the protocol's own success test).

**The protocol** (locations `prot site pc`): refactorize if the factors are updated (`refactor`); a
first correction (`first`); read the drift (`read`); if it is above `etaF`, one ladder pass, i.e.
refactorizations of the same basis with ever stricter options (`ladder`), unless the first
correction's own solve already used that pass; a second correction (`second`); a last reading
(`last`). A repair (the basis loses some structural columns) restarts it at `first`.

**The checks.** A check is RAISED by an event and stays pending until a quiescent point: the start
of an iteration (`start`), the start of phase 2 (`hand`), or an exit answer (`answered`). All
pending checks run there as one.

**The exit.** After an exit answer: the check; if the labels changed the answer is discarded; if the
protocol moved `x` or refactorized, the exit tests are evaluated once more; then the answer is final
and is acted on, possibly after a reset move.

The machine is nondeterministic: the outcome of every numerical operation is a free choice, so each
theorem holds for every deterministic implementation of the rules. Every bound is derived from the
rules; the counters in the state are history variables that no guard reads.

**Not modelled.** How a drift value, a solve or a factorization is computed; the content of a
correction (only: committed at a new `x`, or nothing committed); the objective; the iteration budget
(the machine may stop at any time); the reset trigger's own counter (a reset move may start at any
iteration start, which only adds runs); temporaries and the reduced Hessian. The drift is a FUNCTION
of `x` and the working data, so two readings at one stamp agree: this needs a deterministic row pass
in the code. Tolerances enter only through the two thresholds; the per-row scaling of the thresholds
is folded into `drift`.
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

/-- Event labels, used to state theorems about particular steps. -/
inductive Ev
  | check (o : Settle) | raise | arrive | restart | runEnd | discard | evaluate | act | resetB |
    other
  deriving DecidableEq

/-- Work of one protocol run: refactorizations of the opening step, protocol ladder passes,
correction attempts, factorizations of the working object, and rank-revealing factorizations. -/
structure Run where
  refactors : ℕ := 0
  passes : ℕ := 0
  corrections : ℕ := 0
  factorizations : ℕ := 0
  rankReveals : ℕ := 0

/-- The numerical data. `drift x w` is the largest drift of a working row relative to that row's
scale, at the iterate `x` and working data `w` (working rows with their active sides, and their
shifts). -/
structure Model (X L : Type*) where
  drift : X → L → ℝ
  tauR : ℝ
  etaF : ℝ
  tauR_nonneg : 0 ≤ tauR
  tauR_le : tauR ≤ etaF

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
  /-- how often repair removed each label in this solve -/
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
  /-- quiescent points reached, those whose check failed and was not skipped, and whether this one's
  did -/
  nQuiet : ℕ
  nFail : ℕ
  failedHere : Bool
  /-- runs that ended with the record set, since the basis matrix last changed -/
  visitUnfix : ℕ
  /-- since the exit answer: its `x`, checks, protocols, evaluations repeated, repairs, reset moves
  -/
  xAns : Option X
  xChecks : ℕ
  xProts : ℕ
  xEvals : ℕ
  xRepairs : ℕ
  xResets : ℕ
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
    corrections := s.run.corrections + if pc = .first ∨ pc = .second then 1 else 0
    factorizations := s.run.factorizations + k
    rankReveals := s.run.rankReveals + b.toNat }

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
  /-- Accepted fresh factors outside a protocol and a correction move, also during an exchange. -/
  | refresh {s} {e : ℕ} {l : Bool} : s.loc = .body → 1 ≤ e → e ≤ 21 →
      Step s .raise { s.refresh (some (e, l)) with pend := insert .fresh s.pend }
  /-- The periodic count point. -/
  | count {s} : s.loc = .body → Step s .raise { s with pend := insert .count s.pend }
  /-- A step that ends at a basic blocker, of any length, zero included: an exchange begins. -/
  | reach {s} (x' : X) (w' : L) : s.loc = .body → s.blk = false →
      Step s .other { s with x := x', w := w', blk := true, pend := s.stepRaise M x' w' }
  /-- A step that needs no exchange. -/
  | move {s} (x' : X) (w' : L) : s.loc = .body → s.blk = false →
      Step s .arrive (arrive { s with x := x', w := w', pend := s.stepRaise M x' w' } .start)
  /-- The exchange commits by an update. -/
  | commit {s} {B' : Finset ι} (w' : L) : s.loc = .body → s.blk = true → EntryOk s B' →
      Step s .arrive (arrive (s.exchanged B' w') .start)
  /-- The exchange commits and the new basis is factorized afresh. -/
  | commitFresh {s} {B' : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → s.blk = true →
      EntryOk s B' → 1 ≤ e → e ≤ 21 →
      Step s .arrive (arrive { (s.exchanged B' w').refresh (some (e, l)) with
        pend := insert .fresh s.pend } .start)
  /-- The exchange commits and the new basis is repaired. -/
  | commitRepair {s} {B' R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → s.blk = true →
      EntryOk s B' → RepairOk B' R e →
      Step s .arrive (arrive { (s.exchanged B' w').repaired R w' e l with
        pend := insert .fresh s.pend } .start)
  /-- A repair of the current basis; an exchange in progress is abandoned. -/
  | repair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .body → RepairOk s.basic R e →
      Step s .arrive (arrive { s.repaired R w' e l with pend := insert .fresh s.pend } .start)
  /-- The exit tests answer "exit". They are evaluated only when no exchange is in progress. -/
  | answer {s} : s.loc = .body → s.blk = false →
      Step s .arrive (arrive { s with
        moved := false, refac := false, relab := false, stale := false, xAns := some s.x,
        xChecks := 0, xProts := 0, xEvals := 0, xRepairs := 0, xResets := 0 } .answered)
  -- the check at a quiescent point
  /-- An iteration start with nothing pending. -/
  | noCheck {s} : s.loc = .start → s.pend = ∅ → Step s .other { s with loc := .body }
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
      FreshOk f → M.drift x' w' = 0 → Step s .other { s.refresh f with x := x', w := w' }
  /-- Nothing is committed (a trivial reset, or a correction blocked at length zero). -/
  | resetAHold {s} {f : Option (ℕ × Bool)} : (s.loc = .start ∨ s.loc = .hand) → FreshOk f →
      Step s .other (s.refresh f)
  /-- The candidate is infeasible: phase 1 is entered again there. A pending phase-2-start check is
  dropped; the next phase-2 start raises its own. -/
  | resetAReenter {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : (s.loc = .start ∨ s.loc = .hand) →
      FreshOk f → M.drift x' w' = 0 →
      Step s .arrive (arrive { s.refresh f with
        x := x', w := w', phase := .one, pend := s.pend.erase .hand } .start)
  /-- A repair inside the reset move: the move is re-run at the same quiescent point. No check is
  raised, because the factorization was made inside a correction move. -/
  | resetARepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : (s.loc = .start ∨ s.loc = .hand) →
      RepairOk s.basic R e → Step s .other (s.repaired R w' e l)
  /-- Phase 2 begins its work. -/
  | begin {s} : s.loc = .handDone → Step s .other { s with loc := .body }
  -- the protocol
  /-- The opening refactorization is accepted at ladder entry `e`: `e` factorizations. -/
  | refactorOk {s} {k : Site} {e : ℕ} {b : Bool} : s.loc = .prot k .refactor → 1 ≤ e → e ≤ 21 →
      RevealOk s b →
      Step s .other { s with
        loc := .prot k .first, updated := false, entry := e, latch := s.latch || b, refac := true,
        stale := true, protRefactors := s.protRefactors + 1, run := s.cut .refactor e b }
  /-- A correction whose solve is accurate. -/
  | attempt {s} {k : Site} {pc : Pc} (c : Option X) : s.loc = .prot k pc → pc.IsAttempt →
      Step s .other { s.corrected c with loc := .prot k pc.afterAttempt, run := s.cut pc 0 false }
  /-- The solve stays inaccurate after refinement and the pass has not run: the pass runs now, is
  accepted after `n` steps, and the correction uses the accepted step's solve. -/
  | attemptPass {s} {k : Site} {pc : Pc} (c : Option X) {n : ℕ} {b : Bool} : s.loc = .prot k pc →
      pc.IsAttempt → s.passSpent = false → 0 < n → s.entry + n ≤ 21 → RevealOk s b →
      Step s .other { s.corrected c with
        loc := .prot k pc.afterAttempt, passSpent := true, entry := s.entry + n,
        latch := s.latch || b, refac := true, stale := true, run := s.cut pc n b }
  /-- The solve stays inaccurate and the pass has already run. -/
  | attemptFail {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → pc.IsAttempt → s.passSpent = true →
      Step s .runEnd { s with loc := .ended .solveResidual, run := s.cut pc 0 false }
  /-- The pass runs out of ladder entries, wherever it was started. If the standing factorization is
  the ladder's last entry the pass has no step at all. -/
  | exhausted {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → (pc.IsAttempt ∨ pc = .ladder) →
      s.passSpent = false →
      Step s .runEnd { s with
        loc := .ended k.residual, passSpent := true, run := s.cut pc (21 - s.entry) false }
  /-- A reading at most `etaF`: the protocol is done (below `tauR`) or partial. -/
  | done {s} {k : Site} {pc : Pc} : s.loc = .prot k pc → (pc = .read ∨ pc = .last) →
      M.drift s.x s.w ≤ M.etaF →
      Step s .runEnd { s with loc := k.next, kept := some (s.x, s.w, s.thr) }
  | readLadder {s} {k : Site} : s.loc = .prot k .read → M.etaF < M.drift s.x s.w →
      s.passSpent = false → Step s .other { s with loc := .prot k .ladder }
  | readSecond {s} {k : Site} : s.loc = .prot k .read → M.etaF < M.drift s.x s.w →
      s.passSpent = true → Step s .other { s with loc := .prot k .second }
  | ladderOk {s} {k : Site} {n : ℕ} {b : Bool} : s.loc = .prot k .ladder → 0 < n →
      s.entry + n ≤ 21 → RevealOk s b →
      Step s .other { s with
        loc := .prot k .second, passSpent := true, entry := s.entry + n, latch := s.latch || b,
        refac := true, stale := true, run := s.cut .ladder n b }
  /-- The last reading fails in phase 1: the record is set and phase 1 goes on. -/
  | unfixable {s} {k : Site} : s.loc = .prot k .last → M.etaF < M.drift s.x s.w → s.phase = .one →
      Step s .runEnd { s with loc := k.next, unfix := true, visitUnfix := s.visitUnfix + 1 }
  /-- The last reading fails in phase 2. -/
  | residual {s} {k : Site} : s.loc = .prot k .last → M.etaF < M.drift s.x s.w → s.phase = .two →
      Step s .runEnd { s with loc := .ended k.residual }
  /-- A repair at any step that factorizes or solves, after `n` factorizations of that step: the
  attempt is abandoned and the protocol restarts on the repaired basis with its flags cleared. -/
  | restart {s} {k : Site} {pc : Pc} {R : Finset ι} (w' : L) {n e : ℕ} {l : Bool} :
      s.loc = .prot k pc → pc ≠ .read → pc ≠ .last → n ≤ s.room pc → RepairOk s.basic R e →
      Step s .restart { s.repaired R w' e l with
        loc := .prot k .first, passSpent := false, run := {}, prev := s.cut pc n false,
        protRefactors := s.protRefactors + if pc = .refactor then 1 else 0,
        nRestart := s.nRestart + 1 }
  /-- Any other status inside the protocol. -/
  | protExit {s} {k : Site} {pc : Pc} {n : ℕ} {b : Bool} : s.loc = .prot k pc → pc ≠ .read →
      pc ≠ .last → n ≤ s.room pc → RevealOk s b →
      Step s .runEnd { s with loc := .ended .other, run := s.cut pc n b }
  -- after an exit answer
  /-- The labels changed: the answer is discarded and the iteration starts again. -/
  | discard {s} : s.loc = .checked → s.relab = true →
      Step s .discard (arrive { s with nDiscard := s.nDiscard + 1 } .start)
  /-- The protocol moved `x` or refactorized: the exit tests are evaluated once more. -/
  | reeval {s} : s.loc = .checked → s.relab = false → (s.moved = true ∨ s.refac = true) →
      Step s .evaluate { s with loc := .reeval, xEvals := s.xEvals + 1 }
  /-- Neither happened: the first answer stands. -/
  | stands {s} : s.loc = .checked → s.relab = false → s.moved = false → s.refac = false →
      Step s .other { s with loc := .final }
  /-- Accepted fresh factors during the re-evaluation raise a check. -/
  | reevalRefresh {s} {e : ℕ} {l : Bool} : s.loc = .reeval → 1 ≤ e → e ≤ 21 →
      Step s .raise { s.refresh (some (e, l)) with pend := insert .fresh s.pend }
  /-- The re-evaluation answers "exit"; checks raised during it are discharged. -/
  | reevalExit {s} : s.loc = .reeval → Step s .other { s with loc := .final, pend := ∅, stale :=
    false }
  /-- The re-evaluation answers "no exit": an ordinary iteration goes on. -/
  | reevalGoOn {s} : s.loc = .reeval → Step s .other { s with loc := .body, pend := ∅ }
  /-- A repair during the re-evaluation, or before the final answer is acted on. -/
  | lateRepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : (s.loc = .reeval ∨ s.loc = .final) →
      RepairOk s.basic R e →
      Step s .raise { s.repaired R w' e l with loc := .checked, pend := insert .fresh s.pend }
  /-- A reset move at a final answer, at most twice per solve; the use is spent at the start. -/
  | resetB {s} : s.loc = .final → s.usesB < 2 →
      Step s .resetB { s with loc := .resetB, usesB := s.usesB + 1, xResets := s.xResets + 1 }
  /-- It commits: the exit tests are evaluated afresh. -/
  | resetBCommit {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : s.loc = .resetB → FreshOk f →
      M.drift x' w' = 0 → Step s .other { s.refresh f with x := x', w := w', loc := .body }
  /-- Nothing is committed (blocked at length zero). The answer is taken to stand. -/
  | resetBHold {s} {f : Option (ℕ × Bool)} : s.loc = .resetB → FreshOk f →
      Step s .other { s.refresh f with loc := .final }
  /-- Its candidate is infeasible: phase 1 is entered again there. -/
  | resetBReenter {s} (x' : X) (w' : L) {f : Option (ℕ × Bool)} : s.loc = .resetB → FreshOk f →
      M.drift x' w' = 0 →
      Step s .arrive (arrive { s.refresh f with x := x', w := w', phase := .one } .start)
  /-- A repair inside it. The move is not re-run. -/
  | resetBRepair {s} {R : Finset ι} (w' : L) {e : ℕ} {l : Bool} : s.loc = .resetB →
      RepairOk s.basic R e → Step s .other { s.repaired R w' e l with loc := .checked }
  /-- The final answer is acted on: the solve ends. -/
  | act {s} (r : Reason) : s.loc = .final → Step s .act { s with loc := .ended r }
  /-- The final answer is acted on: phase 2 starts, and its start always raises a check. -/
  | actHand {s} : s.loc = .final → s.phase = .one →
      Step s .act (arrive { s with phase := .two, pend := insert .hand s.pend } .hand)
  /-- Any other status or limit, outside the protocol. -/
  | stop {s} (r : Reason) : (∀ r', s.loc ≠ .ended r') → (∀ k pc, s.loc ≠ .prot k pc) →
      Step s .other { s with loc := .ended r }

/-- Start of a solve: phase 1, nothing in progress, no label removed yet. Checks may be pending. -/
structure Init (s : State ι X L) : Prop where
  loc : s.loc = .start
  phase : s.phase = .one
  entry : 1 ≤ s.entry ∧ s.entry ≤ 21
  rep : ∀ j, s.rep j = 0
  flags : s.unfix = false ∧ s.blk = false ∧ s.kept = none ∧ .hand ∉ s.pend ∧ s.usesB = 0
  run : s.run = {} ∧ s.prev = {} ∧ s.protRefactors = 0
  counts : s.nStart = 0 ∧ s.nRestart = 0 ∧ s.nRepair = 0 ∧ s.nDiscard = 0 ∧ s.nQuiet = 1 ∧
    s.nFail = 0 ∧ s.failedHere = false ∧ s.visitUnfix = 0

/-- States a run can reach. -/
inductive Reachable : State ι X L → Prop
  | init {s} : Init s → Reachable s
  | step {s e s'} : Reachable s → Step M s e s' → Reachable s'

/-! ### Invariants -/

section Invariants

variable {M}

/-- Repair counts: no basic label was removed twice, so no label is ever removed a third time. -/
def InvRep [Fintype ι] (s : State ι X L) : Prop :=
  (∀ j ∈ s.basic, s.rep j < 2) ∧ (∀ j, s.rep j ≤ 2) ∧ s.nRepair ≤ ∑ j, s.rep j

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
  case resetBHold f _ _ => cases f <;> exact h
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

/-- The bound on one run's work. -/
def Run.Ok (r : Run) : Prop :=
  r.refactors ≤ 1 ∧ r.passes ≤ 1 ∧ r.corrections ≤ 2 ∧ r.factorizations + r.rankReveals ≤ 22

/-- The run's work at each protocol step, as far as the flags determine it. -/
def InvRun (s : State ι X L) : Prop :=
  1 ≤ s.entry ∧ s.entry ≤ 21 ∧ s.run.Ok ∧ s.prev.Ok ∧ s.protRefactors ≤ 1 ∧
  ∀ k pc, s.loc = .prot k pc →
    (s.run.rankReveals ≤ 1 ∧ (s.latch = false → s.run.rankReveals = 0)) ∧
    s.run.passes = (if s.passSpent then 1 else 0) ∧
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
def InvExit (s : State ι X L) : Prop :=
  match s.loc with
  | .answered => s.xChecks = 0 ∧ s.xProts = 0 ∧ s.xEvals = 0 ∧ s.xRepairs = 0 ∧ s.xResets = 0 ∧
      s.moved = false ∧ s.refac = false ∧ s.relab = false ∧ s.stale = false ∧ s.xAns = some s.x
  | .prot .exit _ => s.xChecks = 1 ∧ s.xProts = 1 ∧ s.xEvals = 0 ∧ s.xResets = 0 ∧
      (s.relab = false → s.xRepairs = 0) ∧ (s.relab = true → 0 < s.xRepairs) ∧
      (s.refac = false → s.stale = false) ∧ (s.moved = false → s.xAns = some s.x)
  | .checked => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xEvals ≤ 1 ∧
      (s.relab = false → s.xRepairs = 0 ∧ s.xEvals = 0 ∧ s.xResets = 0) ∧
      (s.relab = true → 0 < s.xRepairs) ∧
      (s.relab = false → s.refac = false → s.stale = false) ∧
      (s.relab = false → s.moved = false → s.xAns = some s.x)
  | .reeval => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xEvals = 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      s.xResets = 0 ∧ (s.moved = true ∨ s.refac = true) ∧ (s.moved = false → s.xAns = some s.x)
  | .final => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.moved = false → s.xAns = some s.x) ∧ (s.xResets = 0 → s.stale = false)
  | .resetB => s.xChecks = 1 ∧ s.xProts ≤ 1 ∧ s.xRepairs = 0 ∧ s.relab = false ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.moved = false → s.xAns = some s.x) ∧ 0 < s.xResets
  | _ => True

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
  case resetBHold f _ _ => cases f <;> simp_all [InvLoc, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvLoc, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvLoc, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvLoc, Site.loc]
  case done k _ _ _ _ => cases k <;> simp_all [InvLoc, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvLoc, Site.next]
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
  obtain ⟨h1, h2, ⟨a1, a2, a3, a4⟩, -, -, h6⟩ := h
  obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
  have hb' : s.run.rankReveals + b.toNat ≤ 1 := by
    cases b with
    | false => simpa using g0
    | true => simp [g1 (hb rfl)]
  clear h6 hb
  cases pc <;> cases hs : s.passSpent <;>
    simp_all [State.cut, Run.Ok, State.room] <;> (try split_ifs) <;> omega

theorem invRun_step {s s' : State ι X L} {e : Ev} (h : InvRun s) (hs : Step M s e s') :
    InvRun s' := by
  obtain ⟨h1, h2, h3, h4, h5, h6⟩ := h
  have ho : Run.Ok {} := by simp [Run.Ok]
  cases hs
  case attempt k pc c hl hp =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> cases c <;>
      simp_all [InvRun, State.corrected, State.cut, Run.Ok, Pc.afterAttempt]
  case attemptPass k pc c n b hl hp hs hn hen hb =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> cases c <;> cases b <;>
      simp_all [InvRun, State.corrected, State.cut, Run.Ok, Pc.afterAttempt, RevealOk] <;> omega
  case attemptFail k pc hl hp hs =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with rfl | rfl <;> simp_all [InvRun, State.cut, Run.Ok]
  case exhausted k pc hl hp hs =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    rcases hp with (rfl | rfl) | rfl <;> simp_all [InvRun, State.cut, Run.Ok] <;>
      split_ifs <;> omega
  case refactorOk k e b hl h7 h8 hb =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    cases b <;> simp_all [InvRun, State.cut, Run.Ok, RevealOk] <;> omega
  case ladderOk k n b hl hn hen hb =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    cases b <;> simp_all [InvRun, State.cut, Run.Ok, RevealOk] <;> omega
  case readLadder k hl _ hs =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    simp_all [InvRun]
  case readSecond k hl _ hs =>
    obtain ⟨⟨g0, g1⟩, g2, g3, g4, g5, g6, g7, g8⟩ := h6 _ _ hl
    simp_all [InvRun]
  case restart k pc R w' n e l hl hp1 hp2 hn hR =>
    have hc := cut_ok ⟨h1, h2, h3, h4, h5, h6⟩ hl hp1 hp2 hn (b := false) (by simp [RevealOk])
    have h7 : s.protRefactors + (if pc = .refactor then 1 else 0) ≤ 1 := by
      split_ifs with hp
      · rw [((h6 _ _ hl).2.2.1 hp).2.2.1]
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
  case resetBHold f hl hf =>
    have he := refresh_entry hf h1 h2
    exact ⟨he.1, he.2.1, he.2.2.1 ▸ h3, he.2.2.2.1 ▸ h4, he.2.2.2.2.1 ▸ h5, by simp⟩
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
  case resetBHold f _ _ => cases f <;> simp_all [InvVisit, State.refresh]
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvVisit, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvVisit, Site.loc, SkipOk]
  case done k _ _ _ _ => cases k <;> simp_all [InvVisit, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvVisit, Site.next]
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
  case resetBHold f _ _ => cases f <;> simp_all [InvKept, State.refresh]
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
  case resetBHold f _ _ => cases f <;>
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
  all_goals simp_all [InvCount, State.refresh, State.arrive, State.repaired, State.exchanged]
  all_goals grind

theorem invExit_step {s s' : State ι X L} {e : Ev} (h : InvExit s) (hs : Step M s e s') :
    InvExit s' := by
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
  case resetBHold f _ _ => cases f <;> simp_all [InvExit, State.refresh] <;> grind
  case resetBReenter f _ _ _ => cases f <;> simp_all [InvExit, State.refresh, State.arrive]
  case checkPass k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkStamp k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkSkip k _ _ _ => cases k <;> simp_all [InvExit, Site.loc, Site.next]
  case checkRun k _ _ _ _ _ => cases k <;> simp_all [InvExit, Site.loc]
  case done k _ _ _ _ => cases k <;> simp_all [InvExit, Site.next]
  case unfixable k _ _ _ => cases k <;> simp_all [InvExit, Site.next]
  all_goals simp_all [InvExit, State.refresh, State.arrive, State.repaired, State.exchanged]
  all_goals grind

end Invariants

/-! ### The theorems -/

section Theorems

variable {M}

theorem inv_of_reachable {s : State ι X L} (h : Reachable M s) :
    InvLoc s ∧ InvRun s ∧ InvVisit s ∧ InvKept M s ∧ InvCount s ∧ InvExit s ∧ s.usesB ≤ 2 := by
  induction h with
  | init h =>
    obtain ⟨h1, h2, ⟨h3, h3'⟩, h4, ⟨f1, f2, f3, f4, f5⟩, ⟨r1, r2, r3⟩,
      ⟨c1, c2, c3, c4, c5, c6, c7, c8⟩⟩ := h
    refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
    · simp [InvLoc, h1, f2, f4]
    · simp [InvRun, h1, h3, h3', r1, r2, r3, Run.Ok]
    · simp [InvVisit, h1, c8]
    · simp [InvKept, h1, f3]
    · simp [InvCount, h1, c1, c2, c3, c4, c5, c6, c7]
    · simp [InvExit, h1]
    · simp [f5]
  | step _ hs ih =>
    obtain ⟨i1, i2, i3, i4, i5, i6, i7⟩ := ih
    refine ⟨invLoc_step i1 hs, invRun_step i2 hs, invVisit_step i1 i3 hs, invKept_step i4 i1 hs,
      invCount_step i5 hs, invExit_step i6 hs, ?_⟩
    cases hs
    case attempt c _ _ => cases c <;> exact i7
    case attemptPass c _ _ _ _ _ _ _ _ => cases c <;> exact i7
    case resetA f _ _ _ => cases f <;> exact i7
    case resetAHold f _ _ => cases f <;> exact i7
    case resetAReenter f _ _ _ => cases f <;> exact i7
    case resetBCommit f _ _ _ => cases f <;> exact i7
    case resetBHold f _ _ => cases f <;> exact i7
    case resetBReenter f _ _ _ => cases f <;> exact i7
    case resetB hu => exact hu
    all_goals exact i7

theorem invRep_of_reachable [Fintype ι] {s : State ι X L} (h : Reachable M s) : InvRep s := by
  induction h with
  | init h => exact ⟨fun j _ => by simp [h.rep], fun j => by simp [h.rep], by simp [h.counts]⟩
  | step _ hs ih => exact invRep_step ih hs

/-- **Repairs per solve.** Every non-accepting repair removes a structural label from the basis,
and a label removed twice never enters it again, so at most `2|ι|` of them occur. The cap on the
counts is derived from the entry rule. -/
theorem repairs_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nRepair ≤ 2 * Fintype.card ι := by
  obtain ⟨-, h2, h3⟩ := invRep_of_reachable h
  calc s.nRepair ≤ ∑ j, s.rep j := h3
    _ ≤ ∑ _j : ι, 2 := Finset.sum_le_sum fun j _ => h2 j
    _ = 2 * Fintype.card ι := by simp [mul_comm]

/-! #### One protocol run -/

/-- **Work of one protocol run.** The current (or last) run, and the run that the last restart cut
short, each make at most one opening refactorization, one protocol ladder pass, two correction
attempts, and 22 factorizations (21 of the working object and one rank-revealing one). Over a whole
protocol, restarts included, there is at most one opening refactorization. Not counted: the
factorizations of a repair event itself, and the solves of the ladder pass's own stopping test. -/
theorem protocol_bound {s : State ι X L} (h : Reachable M s) :
    s.run.Ok ∧ s.prev.Ok ∧ s.protRefactors ≤ 1 := by
  obtain ⟨-, ⟨-, -, h3, h4, h5, -⟩, -⟩ := inv_of_reachable h
  exact ⟨h3, h4, h5⟩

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
itself. In particular an exhausted ladder pass gives the same status wherever it was started, in
both phases.
-/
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
  case attemptFail hl' hp hq =>
    obtain ⟨rfl, rfl⟩ : _ = k ∧ _ = pc := by simpa [hl'] using hl
    rcases hp with rfl | rfl <;> simp_all
  all_goals simp_all

/-- The last reading never ends a phase-1 solve. -/
theorem last_reading_phase_one {s s' : State ι X L} {e : Ev} {k : Site}
    (hl : s.loc = .prot k .last) (hp : s.phase = .one) (hs : Step M s e s') : s'.loc = k.next := by
  cases hs <;> simp_all [Pc.IsAttempt]

/-- **Restarts per solve.** -/
theorem restarts_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nRestart ≤ 2 * Fintype.card ι := by
  obtain ⟨-, -, -, -, ⟨-, -, -, h4, -⟩, -⟩ := inv_of_reachable h
  exact h4.trans (repairs_le h)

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
  case resetBHold f _ _ => cases f <;> exact absurd hj hj'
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
theorem answer_acted_on {s s' : State ι X L} (h : Reachable M s) (hs : Step M s .act s') :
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

/-- With no reset move since the answer, the answer that is acted on was computed with the standing
factors. (With a reset move this fails: `stale_answer`.) -/
theorem answer_not_stale {s s' : State ι X L} (h : Reachable M s) (hs : Step M s .act s')
    (hx : s.xResets = 0) : s.stale = false := by
  obtain ⟨-, -, -, -, -, h6, -⟩ := inv_of_reachable h
  have hl : s.loc = .final := by cases hs <;> assumption
  simp only [InvExit, hl] at h6
  exact h6.2.2.2.2.2.2 hx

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

/-- **Discards per solve**, and starts of the reset move at an exit. -/
theorem discards_le [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    s.nDiscard ≤ 2 * Fintype.card ι ∧ s.usesB ≤ 2 := by
  obtain ⟨-, -, -, -, ⟨-, -, -, -, h5, -⟩, -, h7⟩ := inv_of_reachable h
  exact ⟨h5.trans (repairs_le h), h7⟩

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
re-evaluation, counted from the last exit answer. -/
theorem exit_rerun_bound [Fintype ι] {s : State ι X L} (h : Reachable M s) :
    (∀ s', Step M s .act s' → s.xRepairs = 0 ∧ s.xChecks = 1 ∧ s.xProts ≤ 1 ∧
      s.xEvals = (if s.moved = true ∨ s.refac = true then 1 else 0) ∧
      (s.xAns ≠ some s.x → s.xEvals = 1) ∧ s.pend = ∅) ∧
    (s.loc = .checked → 0 < s.xRepairs → ∀ e s', Step M s e s' →
      (e = .discard ∧ s'.loc = .start) ∨ ∃ r, s'.loc = .ended r) ∧
    s.nDiscard ≤ 2 * Fintype.card ι ∧ s.usesB ≤ 2 :=
  ⟨fun _ hs => answer_acted_on h hs, fun hl hr _ _ hs => label_change_discards h hl hr hs,
    discards_le h⟩

end Theorems

/-! ### Runs: the hypotheses can be met, the bounds are reached, and what is NOT true

Each of the following runs starts at a legal start of a solve. In all of them the drift is just the
value of `x`, with `tauR = 1` and `etaF = 2`, and there is one structural label. They are runs of
the RULES: whether shipped arithmetic can produce each numerical outcome is not claimed. -/

section Runs

/-- The drift is the iterate itself. -/
noncomputable def toy : Model ℕ Unit where
  drift x _ := x
  tauR := 1
  etaF := 2
  tauR_nonneg := by norm_num
  tauR_le := by norm_num

/-- A start with iterate `x`, factors updated or not, and ladder entry `e`; one count check
pending. -/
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
  xAns := none
  xChecks := 0
  xProts := 0
  xEvals := 0
  xRepairs := 0
  xResets := 0
  stale := false

theorem toyStart_reachable (x : ℕ) (upd : Bool) {e : ℕ} (h1 : 1 ≤ e) (h2 : e ≤ 21) :
    Reachable toy (toyStart x upd e) :=
  .init ⟨rfl, rfl, ⟨h1, h2⟩, fun _ => rfl, ⟨rfl, rfl, rfl, by simp [toyStart], rfl⟩,
    ⟨rfl, rfl, rfl⟩, ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩⟩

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

/-- **The bounds of one run are reached together**: one opening refactorization, one ladder pass,
two corrections, 21 factorizations and one rank-revealing one, with nothing corrected; phase 1 sets
its record and goes on. -/
theorem protocol_bound_sharp : ∃ s : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.loc = .body ∧
    s.unfix = true ∧ s.visitUnfix = 1 ∧
    s.run = { refactors := 1, passes := 1, corrections := 2, factorizations := 21, rankReveals := 1
      }
    := by
  have r0 := toyStart_reachable 3 true (e := 1) (by norm_num) (by norm_num)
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

/-- **A blocked correction can end a phase-1 solve** (rule level). The factors are fresh, the first
correction's solve is accurate and is merely blocked, and the standing factorization is the ladder's
last entry: the ladder pass has no step left, so it is exhausted without one factorization, and the
solve ends. "Phase 1 records and goes on" covers only the LAST reading. -/
theorem phase_one_ends_blocked : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.phase = .one ∧
    Step toy s .runEnd s' ∧ s'.loc = .ended .residual ∧ s'.run.factorizations = 0 ∧
    s'.run.corrections = 1 := by
  have r0 := toyStart_reachable 3 false (e := 21) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkRun .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]) (by simp [StampOk, toyStart])
    (by simp [SkipOk, toyStart]))
  have r2 := r1.step (.attempt none rfl (.inl rfl))
  have r3 := r2.step (.readLadder rfl (by norm_num [toy, toyStart, State.corrected]) rfl)
  exact ⟨_, _, r3, rfl, .exhausted rfl (.inr rfl) rfl, rfl, rfl, rfl⟩

/-- **A raised check need not wait for an iteration start** (rule level). A check raised while the
multipliers are computed is settled at the exit answer of the same iteration. -/
theorem raised_check_settled_at_exit : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧
    s.loc = .body ∧ .fresh ∈ s.pend ∧ Steps toy s [.arrive, .check .pass] s' ∧ s'.pend = ∅ := by
  have r0 := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.refresh (e := 1) (l := false) rfl le_rfl (by norm_num))
  exact ⟨_, _, r2, rfl, by simp, .cons (.answer rfl rfl) (.cons (.checkPass .exit rfl (by simp)
    (by norm_num [toy, toyStart, State.due, Thr.val, State.arrive, State.refresh])) .nil), rfl⟩

/-- **The start of phase 2 may be left without any check** (rule level). A reset move that comes
first there can enter phase 1 again. -/
theorem hand_left_without_check : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ s.loc = .hand ∧
    Step toy s .arrive s' ∧ s'.loc = .start ∧ s'.phase = .one := by
  have r0 := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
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
as part of the same exit** (rule level). From one exit answer, with no label change, no discard and
no new iteration, the run makes a protocol, a re-evaluation, a reset move, a fresh evaluation and a
SECOND drift check before anything is acted on. The bounds of `answer_acted_on` therefore count from
the LAST exit answer; a committed reset move closes one exit and opens the next, at most twice per
solve. -/
theorem second_check_after_reset : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧
    s.loc = .answered ∧ s'.nRepair = s.nRepair ∧
    Steps toy s [.check .run, .other, .runEnd, .evaluate, .other, .resetB, .other, .arrive,
      .check .pass, .other, .act] s' := by
  have r0 := toyStart_reachable 0 false (e := 1) (by norm_num) (by norm_num)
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

/-- **An answer can be acted on with the wrong factors** (rule level). A reset move whose correction
solve refactorized (accepted, labels unchanged) and which then commits nothing leaves the exit
answer standing, although the multipliers it rests on were computed with the previous factors. No
rule evaluates the exit tests again: neither did `x` change nor did the PROTOCOL refactorize. -/
theorem stale_answer : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ Step toy s .act s' ∧
    s.stale = true ∧ s.xEvals = 0 ∧ s.moved = false ∧ s.refac = false := by
  have r0 := toyStart_reachable 0 true (e := 1) (by norm_num) (by norm_num)
  have r1 := r0.step (.checkPass .start rfl (by simp [toyStart])
    (by norm_num [toy, toyStart, State.due, Thr.val]))
  have r2 := r1.step (.answer rfl rfl)
  have r3 := r2.step (.checkPass .exit rfl (by simp)
    (by norm_num [toy, toyStart, State.due, Thr.val, State.arrive]))
  have r4 := r3.step (.stands rfl rfl rfl rfl)
  have r5 := r4.step (.resetB rfl (by norm_num [toyStart, State.arrive]))
  have r6 := r5.step (.resetBHold (f := some (1, false)) rfl (by simp [FreshOk]))
  exact ⟨_, _, r6, .act .other rfl, rfl, rfl, rfl, rfl⟩

/-- **The discard branch is reached**: a repair inside the exit's protocol, a restart, and the
answer is discarded; the drifting row left with the repair, so the restarted run ends at once. -/
theorem discard_reached : ∃ s s' : State (Fin 1) ℕ Unit, Reachable toy s ∧ Step toy s .discard s' ∧
    s'.nRestart = 1 ∧ s'.nDiscard = 1 ∧ s'.rep 0 = 1 ∧ s'.basic = ∅ := by
  have r0 := toyStart_reachable 0 true (e := 1) (by norm_num) (by norm_num)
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

end Runs

end DriftModel

end QpKernelProofs
