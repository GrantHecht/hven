import Mathlib

/-!
# SF-4: non-finite rollback and width retraction — retraction soundness (sqp-rep #22)

Menu entry SF-4, code pinned at `m8-api-round` @ f651ed1f8:
`FunnelStrategy::retract_last_judgement` (`include/hven/detail/sqp/globalization/funnel.h:441-447`),
`note_unjudged_commit` (`:451`), the bookkeeping written by `judge`
(`src/sqp/globalization/funnel.cpp:38-39`: `width_at_last_judge_ = width_; judged_since_ = true`
before any test) and by `reset`/`resume_from_restoration` (`funnel.cpp:28-29`, `:130-131`:
both leave `judged_since_ = false`). The rollback drivers (the non-finite commit region of
`sqp_solver.cpp`, pinned by the `SqpSolverNonfiniteRollback.*` tests) retract in the first
major after the commit, before any trial — the guarantee the state machine's statements encode.

Published reference: none (compensates sqp-rep #1's values-only trial economics: the class
evaluates derivatives before the final accept; hven evaluates them after, so an accepted commit
can turn out non-finite and must be rejected after the fact).

The strategy-state machine is transcribed below (`FState`, `judgeStep`, `retract`,
`noteUnjudged`) with the width update abstracted (`upd`: identity on reject/f-type, Eq. (13) on
h-type — the statements hold for every update). Proved:
* `retract_judge_width_id` — retraction restores exactly the pre-judge width, whatever the
  judgement did to it (the "a rejected step never moves the width" contract);
* `retract_noop_unjudged` / `retract_idempotent` — retraction without a standing judgement is a
  no-op (after reset, resume, a prior retraction, or an unjudged commit): a double rollback
  cannot undo the PREVIOUS major's judgement;
* `unjudged_commit_shields` — `note_unjudged_commit` makes the following retraction a no-op (the
  zero-step accept has no judgement to undo, and must not undo an older one);
* `judge_after_retract` — the state any later judgement produces from the retracted state is
  IDENTICAL to the one it would produce had the rolled-back judgement never happened: at the
  strategy-state level, the rollback-equipped driver and a driver that never committed the
  non-finite point are indistinguishable from the next judge call on.

## Code hypotheses

R1. The transcription: `judge` stores `width_at_last_judge_` and sets `judged_since_` BEFORE
    every test (`funnel.cpp:38-39`), so the stored pair is the pre-judge width for every
    verdict; `retract_last_judgement` and `note_unjudged_commit` are as `funnel.h:441-451`.
R2. The driver retracts before any judge() of the new major runs (the validity window the
    header documents); the ITERATE's restoration (x rolled back too) is the driver's half,
    pinned by `SqpSolverNonfiniteRollback.*` — the theorems here cover the strategy state.
R3. The interface gap — retraction is `FunnelStrategy`-only via `dynamic_cast`
    (sqp-rep App C.2) — is a CONFORM finding for the day a second strategy ships, not Lean
    work (menu SF-4 disposition).
-/

namespace GlobalizationProofs

namespace SqpRetraction

/-- The strategy's retraction-relevant state (`funnel.h`): the width, the width as of the last
judge call, and whether a judgement stands since the last reset/resume/retraction/unjudged
commit. -/
structure FState where
  width : ℝ
  widthAtLastJudge : ℝ
  judgedSince : Bool

/-- One `judge` call (`funnel.cpp:38-39` + whatever the verdict does to the width): stores the
pre-judge width, raises the flag, applies the verdict's width update `upd` (identity for
reject/f-type, Eq. (13) for h-type — abstract here). -/
def judgeStep (upd : ℝ → ℝ) (s : FState) : FState :=
  ⟨upd s.width, s.width, true⟩

/-- `retract_last_judgement` (`funnel.h:441-447`). -/
def retract (s : FState) : FState :=
  if s.judgedSince then ⟨s.widthAtLastJudge, s.widthAtLastJudge, false⟩ else s

/-- `note_unjudged_commit` (`funnel.h:451`). -/
def noteUnjudged (s : FState) : FState :=
  { s with judgedSince := false }

/-- **Retraction soundness (width)**: `retract ∘ judge` restores exactly the pre-judge width,
for EVERY width update the judgement performed, and leaves no standing judgement. -/
theorem retract_judge_width_id (upd : ℝ → ℝ) (s : FState) :
    (retract (judgeStep upd s)).width = s.width ∧
      (retract (judgeStep upd s)).judgedSince = false := by
  unfold retract judgeStep
  simp

/-- Retraction without a standing judgement is a no-op — so a retraction arriving after a
reset, a resume, an unjudged commit, or a previous retraction cannot undo an older major's
judgement. -/
theorem retract_noop_unjudged (s : FState) (h : s.judgedSince = false) : retract s = s := by
  unfold retract
  simp [h]

/-- Double retraction is a no-op. -/
theorem retract_idempotent (s : FState) : retract (retract s) = retract s := by
  unfold retract
  by_cases h : s.judgedSince <;> simp [h]

/-- **The unjudged-commit shield**: after `note_unjudged_commit`, retraction is a no-op — the
zero-step accept's commit has no judgement to undo, and the one before it is protected. -/
theorem unjudged_commit_shields (upd : ℝ → ℝ) (s : FState) :
    retract (noteUnjudged (judgeStep upd s)) = noteUnjudged (judgeStep upd s) :=
  retract_noop_unjudged _ rfl

/-- **The rollback is invisible to the future**: any later judgement from the retracted state
produces EXACTLY the state it would have produced had the rolled-back judgement never happened.
At the strategy-state level, the rollback-equipped driver equals a driver that never committed
the non-finite point. -/
theorem judge_after_retract (u1 u2 : ℝ → ℝ) (s : FState) :
    judgeStep u2 (retract (judgeStep u1 s)) = judgeStep u2 s := by
  unfold retract judgeStep
  simp

end SqpRetraction

end GlobalizationProofs
