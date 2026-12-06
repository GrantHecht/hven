/-
QPD amendments A0-A2: termination of the walk's band accounting, as a small state machine.

This is NOT a model of the walk engine. It models only the per-pass accounting that the design's
termination argument (QPD-AMEND-DESIGN section 2.3, restated by rider R2) rests on: the band's
lifetime budget, R's descent potential, the per-solve memory-clearing allowances, the per-solve
rank-repair budget, R's other per-solve one-shot allowances, the footprint-ride refusal latch, and
the per-point memory (its event count and its released set).

A `Step` is one accounting event. A pass of the walk is one step or a short composition of steps
(a moving ride then its admit; a moved stagnation refine then its drop; a repair miss then the
refused-blocker exchange's release and admit). That every pass that does not end the solve is
covered by the constructors below is a code-reading premise (design section 2.3).

Every link from this model to the code is a constructor precondition or effect, NAMED in the
docstring of the constructor (h_...). Each docstring says how the link is backed in the repository
-- a fixture, a mutant or a Debug assert -- or says UNBACKED (the design's section 2.3 table lists
them all). The theorems assume nothing else.

NO R1 REMEDY. The walk carries no remedy for a free re-pick's re-entry of a member the repair
released, and the model has no free-re-pick constructor: a free re-pick of a released member is a
`reentry` (one point event), a free re-pick of any other member a `firstEntry`. The no-remedy
ruling rests on a decision-level proxy (design section 4.4), not on a fixture; the R1 fixture
(QpdWalkSeam.R1RepairLoopCharacterization) characterizes the repair loop and the L1 failure below.

THE FALSE L1 PREMISE. Design v3.1 / A2-draft L1 said "each member is released at most once per
point". That holds for the drop releases (a re-entered member is drop-exempt) but NOT for the
dead-end rank repair, which may release a member that already was released and re-entered at the
same point (nor for the zero-multiplier probe's drops and the dependency re-check's removals, which
do not read the point memory). The model does NOT assume it: `repair` and `otherRelease` have no
"not already released" precondition, and `l1_premise_fails` exhibits a run that releases the same
member twice at one point. Termination does not need L1: every release counts a point event.

SCOPE: ONE WALK (walk-degen, docs/notes/2026-12-walk-degenerate-faces.md sections 16-17). The
statement is per walk -- one `QpEngine::run`. Under the EXPERIMENTAL QpOptions::converged_refinement
(default off) a public solve may run a SECOND, complete walk: THE ONE-STEP FALLBACK
(`QpEngine::run_with_fallback`) redoes a failed exact-step solve once with that option off, and the
fallback walk never falls back. The model's premises hold for each walk verbatim, so such a solve
is bounded by two walks' caps; the model does not state the composite. With the option off (the
default) a solve is exactly one walk. walk-degen's other mechanisms add no constructor: the
dead-end row certificate, the ascent refusal and the rounding check are terminal exits; the
verified probe only restores (as the probe's kOk branch); the ascent saddle ride is a ride (the
saddle exit's premises); the refinement's rate rule shortens a loop already capped.
-/
import Mathlib.Tactic

namespace QpdProofs

/-- The accounting state. -/
structure St where
  /-- band lifetime units left (kBandBudget = 2 (n + mi) at solve start) -/
  B : ℕ
  /-- memory-clearing allowances left (the `restart` constructor lists them and their budgets) -/
  S : ℕ
  /-- R's descent potential (abstract; strictly decreased by an unflagged moving pass) -/
  Φ : ℕ
  /-- rank repairs left (rank_repairs_left; kRankRepairBudget = 8 per solve) -/
  R : ℕ
  /-- R's other zero-motion allowances left: the passes that make no point event, clear no memory
  and spend a per-solve allowance. The `oneShot` constructor enumerates them with their code-named
  budgets; at solve start O = 1 + kMaxSuspectEscalations + 1 + 1 + kMaxFootprintRungs + 1 = 8. -/
  O : ℕ
  /-- pt_events at this point -/
  E : ℕ
  /-- members not yet entered at this point -/
  N : ℕ
  /-- members released at this point (kPtReleased) -/
  rel : Finset ℕ
  /-- the closing flag -/
  flag : Bool
  /-- 1 when this pass may take a footprint ride (`!footprint_ride_refused_in`), 0 when the
  previous pass was a refused footprint ride. -/
  mayRide : ℕ

/-- The kind of a step, for counting along a run. -/
inductive Kind
  | billed
  | move
  | restart
  | zm
  deriving DecidableEq

/-- One accounting step of the walk. `Nmax` = n + mi. `Ecap` is the code's zero-motion cap
(walk_engine.cpp, THE ZERO-MOTION CAP), kept a PARAMETER: every constructor needs E <= Ecap at its
start and the cap fires (ends the solve) when E > Ecap, so the model and its theorems hold for ANY
finite cap value. The code's cap (design section 2.5, rider N4) is per point, 2 (n + mi + Q) with Q
the rank repair's re-releases at the point; Q is at most the solve's repair releases, so the code's
cap never exceeds a finite constant, which is the Ecap the model takes. That the cap fires and ends
the solve is backed by QpdWalkSeam.ZeroMotionCapEndsTheSolve (mutant M-N4-4); its repair term by
QpdWalkSeam.ZeroMotionCapCountsRepairReReleases (mutants M-N4-1, M-N4-2). -/
inductive Step (Ecap Nmax : ℕ) : Kind → St → St → Prop
  /-- h_billed: a CLOSING commit (rho > phi + E) or a flagged pass after the first spends one
  band unit (band_commit / band_pass_top). Whatever else the pass does -- including an ascent
  step, a move that clears the point memory, a restart, or a re-pick -- is unconstrained below the
  budget in the measure (N and mayRide stay in range: N counts a subset of the n + mi members).
  Code: band_commit, band_exchange_commit, band_pass_top. Backed by fixtures
  RatioBand.EngineBudgetExhaustion, QpdWalkSeam.BudgetExhaustsOnTheLedger (mutants M1a-11, M1a-19,
  M1a-20). -/
  | billed (s t : St) (hB : 0 < s.B) (hBt : t.B = s.B - 1) (hR : t.R ≤ s.R) (hO : t.O ≤ s.O)
      (hN : t.N ≤ Nmax) (hm : t.mayRide ≤ 1) :
      s.E ≤ Ecap → Step Ecap Nmax .billed s t
  /-- h_descent: an UNFLAGGED pass that MOVES strictly decreases R's potential and clears the
  point memory (A2: whether or not a flag was held at its top, the memory clears; an unflagged
  pass is never billed). Covers the ordinary moving step and the moving rides (their admit is a
  following `reentry`/`firstEntry`). The CLEAR is code (the pt_clear on a moving step, A2), backed
  by QpdWalkSeam.ClosingFlagLifetime (mutant M-A2-1). The DESCENT is R's premise in R's
  idealization (exact-arithmetic descent; sub-tolerance residuals, including the post-exhaustion
  open residuals of design risk 3, are treated as R treats its own): UNBACKED by any test. -/
  | move (s t : St) (hΦ : t.Φ < s.Φ) (hB : t.B = s.B) (hS : t.S = s.S) (hR : t.R ≤ s.R)
      (hO : t.O ≤ s.O) (hE : t.E = 0) (hN : t.N = Nmax) (hrel : t.rel = ∅)
      (hf : s.flag = false) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .move s t
  /-- h_restart: a pass that CLEARS the point memory (pt_clear) without being a descent pass
  spends one memory-clearing allowance; R's potential is unconstrained (it may rise). The
  mechanisms and their budgets, per solve:
  * THE START REPAIR (QpWalkAction::kStartRepair): gated on `first_pass` (the `start_pass`
    latch), at most 1.
  * THE POST-PROBE RESTART (kPostProbeRestart): `post_probe_restart_spent`, at most 1 (exercised
    by QpEngineIndefinite.PostProbeRestartIsOneShotPerSolve).
  * QPD-P's RESTORATION (perturb_restore at the KKT point and at the add-site refusal;
    counters.perturb_resets): it needs `perturb.active > 0`, which needs an activation, which
    needs `!perturb.disabled`; the restoration sets `perturb.disabled` for the rest of the
    solve: at most 1.
  * THE GRAY RETURN (KOPT-1X R2; zero motion): `gray_returns_left`, kGrayReturnBudget = 16.
  * THE STAGNATION REFINE THAT MOVED (pt_clear "the iterate moved" before the stagnation drop):
    each is followed in the same pass by a stagnation drop (stagnation_drops_left,
    kStagnationDropBudget = 4; that drop is the following `dropRelease`), the resume
    (`stagnation_resume_spent`, 1) or the stop: at most 4 + 1.
  So S = 1 + 1 + 1 + 16 + 5 = 24 at solve start. Code reading of the pt_clear sites
  (walk_engine.cpp); only the post-probe budget has a fixture. -/
  | restart (s t : St) (hS : 0 < s.S) (hSt : t.S = s.S - 1) (hB : t.B = s.B) (hR : t.R ≤ s.R)
      (hO : t.O ≤ s.O) (hE : t.E = 0) (hN : t.N = Nmax) (hrel : t.rel = ∅) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .restart s t
  /-- h_repair_budget: THE DEAD-END RANK REPAIR spends one of the per-solve repairs
  (`--rank_repairs_left` before the analysis, whatever its outcome) and releases ZERO OR MORE
  members in one pass: the set `rs` (rr.release), each with one pt_release (one point event), all
  inserted into the released set. rs = ∅ is a repair spent on a miss (counters.rank_repair_misses,
  nothing released). NO precondition that a member was not released here before: this is where L1
  fails. Code: rank_repairs_left (kRankRepairBudget = 8 per solve), rr.release, pt_release at the
  repair. Backed by the R1 fixture (QpdWalkSeam.R1RepairLoopCharacterization: rank_repairs = 8,
  then the dead end) and mutant M-R1-1 (a budget of 9). -/
  | repair (s t : St) (rs : Finset ℕ) (hR : 0 < s.R) (hRt : t.R = s.R - 1) (hB : t.B = s.B)
      (hS : t.S = s.S) (hΦ : t.Φ = s.Φ) (hO : t.O = s.O) (hE : t.E = s.E + rs.card)
      (hN : t.N = s.N) (hrel : t.rel = s.rel ∪ rs) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_drop_once: a drop (drop_worst, or the exchange's leaver, including the refused-blocker
  exchange's) releases a member not released at this point and counts one point event. Code: the
  re-entry drop exemption -- pt_admit marks a re-entered member kPtExempt (reentry_exemptions),
  drop_worst skips kPtExempt members, and select_exchange's `removable` admits an entered-at-point
  leaver only when neither kPtReleased nor kPtExempt; a member released here and not re-entered is
  not in W. Tests: QpdWalkSeam.NoStaleExhaustion asserts zero_motion_exhausted == 0 where mutant
  M-A2-1 (stale point memory) ends in a zero-motion exhaustion -- an exit reached only through
  drop_worst's kPtExempt filter -- so it asserts the exemption's per-point scope. No test asserts
  directly that drop_worst skips a kPtExempt member: that half is code reading. -/
  | dropRelease (s t : St) (i : ℕ) (hi : i ∉ s.rel) (hB : t.B = s.B) (hS : t.S = s.S)
      (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = insert i s.rel) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_other_release: a release that does not read the point memory's exemption and counts one
  point event: the zero-multiplier probe's drop (kDropZeroProbe; its own probe exemption set) and
  the dependency re-check's removal (entry_dependency_removals / dep_recheck_removals). NO "not
  released here" precondition. Code: the pt_release beside each. Code reading. -/
  | otherRelease (s t : St) (i : ℕ) (hB : t.B = s.B) (hS : t.S = s.S) (hΦ : t.Φ = s.Φ)
      (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = insert i s.rel) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_reentry_billed: an add of a member released at this point -- in particular the band's
  free re-pick (an exact tie or a demoted rho <= phi + E) of a member the rank repair just
  released, the declined ride's undo (kRideUndone), and the refused-blocker exchange's blocker
  (known-dependent marks are set only beside a pt_release) -- is a re-entry and counts one point
  event. Code: pt_admit (reentry_exemptions). Backed by the R1 fixture
  (QpdWalkSeam.R1RepairLoopCharacterization: the zero-step re-adds of row 4 between repairs). -/
  | reentry (s t : St) (i : ℕ) (hi : i ∈ s.rel) (hB : t.B = s.B) (hS : t.S = s.S)
      (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = s.rel) (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_first_entry: an add of a member not entered at this point (every exit from W at a point
  is a release, so a member entered here and not released is still in W and cannot be added).
  Backed by the Debug assert in QpEngine::pt_admit
  (`(flags & kPtEntered) == 0 || (flags & kPtReleased) != 0`), exercised by the Debug qp/seam
  suites. -/
  | firstEntry (s t : St) (hN : 0 < s.N) (hNt : t.N = s.N - 1) (hB : t.B = s.B) (hS : t.S = s.S)
      (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E) (hrel : t.rel = s.rel)
      (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_one_shot: a zero-motion pass that makes no point event and clears no memory spends one of
  R's other allowances. The mechanisms (QpWalkAction) and their budgets, all per solve:
  * kStartRepairRefused (dep_repair_restarts): the start repair undid itself and the pass is
    spent; gated on `first_pass` (the `start_pass` latch): at most 1.
  * kSuspectEscalation (both sites: the EQP residual / row-drift refusal and the suspect-stall
    gate): the shared counter `counters.suspect_escalations < kMaxSuspectEscalations` (= 3).
  * kEliminatedRetreat (THE BORDER RETREAT, dep_border_retreats, including D3(a)'s undecidable
    retreat; THE STANDSTILL RETREAT, standstill_retreats): the `eliminated_only` latch, set and
    never cleared; each retreat needs the border path (`!eliminated_only`, resp.
    `pass_view.schur != nullptr`, which an eliminated-path pass does not hold -- code reading):
    at most 1.
  * kStagnationRefine without motion: `stagnation_resume_spent`, at most 1.
  * kFootprintRung, the rung (QpWalkFootprint::kRung):
    `counters.ascent_footprint_rungs < kMaxFootprintRungs` (= 1).
  * kFootprintRung, the revert (kRungReverted, ascent_footprint_rung_reverts): needs
    `footprint_rung_from > 0`, set only by a rung and cleared when read: at most 1.
  So O = 1 + 3 + 1 + 1 + 1 + 1 = 8 at solve start. NOT here: the refused footprint ride
  (kFootprintRung / kRideRefused) is NOT bounded per solve -- it is `rideRefused` below; the
  declined ride's undo (kRideUndone) and the refused-blocker exchange (dep_refused_exchanges)
  make point events (`reentry`; `dropRelease` + `reentry`); kRankRepair is `repair`; kStartRepair
  and kPostProbeRestart clear the memory (`restart`). UNBACKED by a QPD test (code reading of the
  guards; R's own suites). -/
  | oneShot (s t : St) (hO : 0 < s.O) (hOt : t.O = s.O - 1) (hB : t.B = s.B) (hS : t.S = s.S)
      (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hE : t.E = s.E) (hN : t.N = s.N) (hrel : t.rel = s.rel)
      (hm : t.mayRide = 1) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t
  /-- h_ride_refused: THE REGULARIZATION FOOTPRINT's refused ride (kFootprintRung /
  QpWalkFootprint::kRideRefused, ascent_footprint_ride_refusals): the ride's add site landed
  outside the row budget and the pass is solved again (resolve_pass_again), no point event, no
  allowance spent. Its bound is NOT per solve: it needs `!footprint_ride_refused_in` and sets
  `footprint_ride_refused`, which every pass top resets -- so no two refusals are consecutive,
  and a stretch holds at most one more refusal than other passes. Code reading. -/
  | rideRefused (s t : St) (h1 : s.mayRide = 1) (h0 : t.mayRide = 0) (hB : t.B = s.B)
      (hS : t.S = s.S) (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E)
      (hN : t.N = s.N) (hrel : t.rel = s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax .zm s t

/-- The explicit measure, lexicographic: (B, S, Φ, R, O, Ecap + 1 - E, N, mayRide). -/
def μ (Ecap : ℕ) (s : St) : ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ :=
  toLex (s.B, toLex (s.S, toLex (s.Φ, toLex (s.R, toLex (s.O,
    toLex (Ecap + 1 - s.E, toLex (s.N, s.mayRide)))))))

/-- Every step strictly decreases the measure. -/
theorem step_decreases {Ecap Nmax : ℕ} {k : Kind} {s t : St} (h : Step Ecap Nmax k s t) :
    μ Ecap t < μ Ecap s := by
  cases h <;> simp only [μ, Prod.Lex.toLex_lt_toLex] <;> omega

/-- TERMINATION, UNDER THE PREMISES. There is no infinite run: the reversed step relation is
well-founded. A run therefore stops, and it stops only where no constructor applies -- a natural
exit of the walk, or the zero-motion cap (every constructor needs E <= Ecap). This holds under the
constructors' premises, in particular h_descent: R's exact-arithmetic descent idealization, which
is UNBACKED. Where that premise fails in floating point the walk need not reach either exit: the
observed exit is then the minor cap (kIterationLimit at the minor-iteration limit), as seen on a
random in-sample QP (generator seed 31317). -/
theorem step_wf (Ecap Nmax : ℕ) : WellFounded (fun t s => ∃ k, Step Ecap Nmax k s t) :=
  Subrelation.wf (fun ⟨_, h⟩ => step_decreases h) (InvImage.wf (μ Ecap) wellFounded_lt)

/-- Per step, the band budget never increases (run-level: `billed_count`). -/
theorem B_monotone {Ecap Nmax : ℕ} {k : Kind} {s t : St} (h : Step Ecap Nmax k s t) :
    t.B ≤ s.B := by
  cases h <;> omega

/-- A finite run s →* t, with the kinds of its steps in order. -/
inductive Run (Ecap Nmax : ℕ) : St → St → List Kind → Prop
  | refl (s : St) : Run Ecap Nmax s s []
  | cons {s u t : St} {k : Kind} {ks : List Kind} :
      Step Ecap Nmax k s u → Run Ecap Nmax u t ks → Run Ecap Nmax s t (k :: ks)

/-- RUN LEVEL: along any finite run, the billed steps plus the budget left equal the starting
budget -- only a billed step changes B, by exactly one. -/
theorem billed_count {Ecap Nmax : ℕ} {s t : St} {ks : List Kind} (h : Run Ecap Nmax s t ks) :
    ks.count .billed + t.B = s.B := by
  induction h with
  | refl => simp
  | cons hs _ ih => cases hs <;> simp at ih ⊢ <;> omega

/-- RUN LEVEL: the billed steps (closing commits + flagged passes after the first) of any finite
run number at most the starting budget. -/
theorem billed_le_budget {Ecap Nmax : ℕ} {s t : St} {ks : List Kind}
    (h : Run Ecap Nmax s t ks) : ks.count .billed ≤ s.B := by
  have := billed_count h
  omega

/-- The state invariant: N ≤ Nmax (and the ride latch is a bit). -/
def Inv (Nmax : ℕ) (s : St) : Prop := s.N ≤ Nmax ∧ s.mayRide ≤ 1

/-- Every constructor preserves the invariant (`move` and `restart` reset N to Nmax). -/
theorem inv_step {Ecap Nmax : ℕ} {k : Kind} {s t : St} (h : Step Ecap Nmax k s t)
    (hs : Inv Nmax s) : Inv Nmax t := by
  unfold Inv at *
  cases h <;> omega

/-- The invariant holds along every finite run from a state that satisfies it. -/
theorem inv_run {Ecap Nmax : ℕ} {s t : St} {ks : List Kind} (h : Run Ecap Nmax s t ks)
    (hs : Inv Nmax s) : Inv Nmax t := by
  induction h with
  | refl => exact hs
  | cons hst _ ih => exact ih (inv_step hst hs)

/-- The zero-motion potential: nu = 2 (R + O + (Ecap + 1 - E) + N) + mayRide. -/
def ν (Ecap : ℕ) (s : St) : ℕ := 2 * (s.R + s.O + (Ecap + 1 - s.E) + s.N) + s.mayRide

/-- Per step: a zero-motion step (`.zm`: neither billed, moving nor memory-clearing) strictly
decreases nu and does not touch S; R and O never increase. -/
theorem zero_motion_decreases {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax .zm s t) :
    ν Ecap t < ν Ecap s ∧ t.S = s.S ∧ t.R ≤ s.R ∧ t.O ≤ s.O := by
  unfold ν
  cases h <;> omega

/-- RUN LEVEL: a zero-motion stretch -- a finite run with no billed, no moving and no
memory-clearing step -- from a state satisfying `Inv` has at most 2 (R + O + Ecap + 1 + Nmax) + 1
steps. The factor 2 is the refused footprint ride, which spends nothing but cannot repeat on
consecutive passes. -/
theorem zero_motion_stretch {Ecap Nmax : ℕ} {s t : St} {ks : List Kind}
    (h : Run Ecap Nmax s t ks) (hb : Kind.billed ∉ ks) (hm : Kind.move ∉ ks)
    (hr : Kind.restart ∉ ks) (hs : Inv Nmax s) :
    ks.length ≤ 2 * (s.R + s.O + Ecap + 1 + Nmax) + 1 := by
  have key : ks.length + ν Ecap t ≤ ν Ecap s := by
    clear hs
    induction h with
    | refl => simp
    | @cons s u t k ks hst _ ih =>
      simp only [List.mem_cons, not_or] at hb hm hr
      have hk : k = .zm := by cases k <;> simp_all
      subst hk
      have := (zero_motion_decreases hst).1
      have := ih hb.2 hm.2 hr.2
      simp only [List.length_cons]
      omega
  unfold ν Inv at *
  omega

/-- The per-allowance weight: one more than the largest nu at a state with `Inv`. -/
def C (Ecap Nmax : ℕ) (s : St) : ℕ := 2 * (s.R + s.O + Ecap + 1 + Nmax) + 2

/-- The stretch potential with memory clears: P = S * C + nu. -/
def P (Ecap Nmax : ℕ) (s : St) : ℕ := s.S * C Ecap Nmax s + ν Ecap s

theorem zm_P_decreases {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax .zm s t) :
    P Ecap Nmax t < P Ecap Nmax s := by
  obtain ⟨hν, hS, hR, hO⟩ := zero_motion_decreases h
  have hC : C Ecap Nmax t ≤ C Ecap Nmax s := by unfold C; omega
  have := Nat.mul_le_mul_left s.S hC
  unfold P
  rw [hS]
  omega

theorem restart_P_decreases {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax .restart s t) :
    P Ecap Nmax t < P Ecap Nmax s := by
  cases h with
  | restart _ _ hS hSt _ hR hO hE hN _ hm _ =>
    have hC : C Ecap Nmax t ≤ C Ecap Nmax s := by unfold C; omega
    have hν : ν Ecap t + 1 = C Ecap Nmax t := by unfold ν C; omega
    obtain ⟨k, hk⟩ : ∃ k, s.S = k + 1 := ⟨s.S - 1, by omega⟩
    have := Nat.mul_le_mul_left k hC
    unfold P
    rw [hSt, hk, Nat.add_sub_cancel, add_one_mul]
    omega

/-- RUN LEVEL: a run with no billed and no moving step (memory-clearing restarts allowed, e.g.
the zero-motion gray return) from a state satisfying `Inv` has at most
(S + 1) * (2 (R + O + Ecap + 1 + Nmax) + 2) steps. -/
theorem zero_motion_stretch_restarts {Ecap Nmax : ℕ} {s t : St} {ks : List Kind}
    (h : Run Ecap Nmax s t ks) (hb : Kind.billed ∉ ks) (hm : Kind.move ∉ ks)
    (hs : Inv Nmax s) :
    ks.length ≤ (s.S + 1) * (2 * (s.R + s.O + Ecap + 1 + Nmax) + 2) := by
  have key : ks.length + P Ecap Nmax t ≤ P Ecap Nmax s := by
    clear hs
    induction h with
    | refl => simp
    | @cons s u t k ks hst _ ih =>
      simp only [List.mem_cons, not_or] at hb hm
      have := ih hb.2 hm.2
      have hd : P Ecap Nmax u < P Ecap Nmax s := by
        cases k with
        | billed => exact absurd rfl hb.1
        | move => exact absurd rfl hm.1
        | restart => exact restart_P_decreases hst
        | zm => exact zm_P_decreases hst
      simp only [List.length_cons]
      omega
  have hν : ν Ecap s < C Ecap Nmax s := by unfold ν C Inv at *; omega
  unfold P at key
  rw [add_one_mul]
  change ks.length ≤ s.S * C Ecap Nmax s + C Ecap Nmax s
  omega

/-- THE FALSE L1 PREMISE ("each member is released at most once per point"), refuted in the
model. A run the model admits: repair-release member 4, re-enter it (the free re-pick), repair-release
it again -- all at one point, with no band unit spent. Member 4 is released twice at one point.
This is the walk the R1 fixture exhibits (row 4 of qpd_exhaustion_scenario). -/
theorem l1_premise_fails :
    let s0 : St := ⟨0, 0, 0, 2, 0, 0, 0, ∅, false, 1⟩
    let s1 : St := ⟨0, 0, 0, 1, 0, 1, 0, {4}, false, 1⟩
    let s2 : St := ⟨0, 0, 0, 1, 0, 2, 0, {4}, false, 1⟩
    let s3 : St := ⟨0, 0, 0, 0, 0, 3, 0, {4}, false, 1⟩
    Step 24 12 .zm s0 s1 ∧ Step 24 12 .zm s1 s2 ∧ Step 24 12 .zm s2 s3 ∧ 4 ∈ s2.rel := by
  refine ⟨?_, ?_, ?_, by simp⟩
  · exact Step.repair _ _ {4} (by decide) rfl rfl rfl rfl rfl (by simp) rfl (by simp) rfl
      (by decide)
  · exact Step.reentry _ _ 4 (by simp) rfl rfl rfl rfl rfl rfl rfl rfl rfl (by decide)
  · exact Step.repair _ _ {4} (by decide) rfl rfl rfl rfl rfl (by simp) rfl (by simp) rfl
      (by decide)

end QpdProofs
