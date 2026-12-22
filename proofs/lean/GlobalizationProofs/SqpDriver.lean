import GlobalizationProofs.SqpElastic
import GlobalizationProofs.SqpRetraction

/-!
# The SQP driver transition model, P1 top-level definitions (pin 907091f84, v0.2.1 release candidate)

Status: **P1. REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @
0c1ffb925).** This module holds the top-level DEFINITIONS of the
formal model of hven's SQP driver: the state record, the configuration, the oracle relations
(named after the contract sheets in `proofs/lean/contracts/`), the conformance label inductive,
and the per-major transition relation `Major` with one constructor per path-ending push site.
It proves nothing. The transcription lemmas, the exhaustiveness lemma `runMajor_cases` and the
P2 discharges come after a review of these definitions and of the P2 signatures in
`proofs/lean/notes/sqp-driver-p1p2-statements.md`.

Code pin: `907091f84` (the v0.2.1 release candidate). Re-pinned from `ef0cc6796` (tag `v0.2.0`)
on 2026-12-17 by a scripted comparison of every cited range (`contracts/README.md` correction 35):
most anchors shifted with byte-identical content; the ranges that changed are listed there. At the
shipped defaults no definition or statement of this module changed meaning: the answer guard sits
inside the QP oracle (QP-15 is now [R]), and the two new radius rules are experimental keys that
are off by default and modelled at their defaults only. Earlier re-pin: `f651ed1f8` → `ef0cc6796`
on 2026-12-16 (correction 15).

**Bounds re-pin, Part B (the exact box), at `af040ad00` (2026-12-18;
`proofs/lean/notes/sqp-bounds-repin-statements.md` §B).** Every trial is formed on the variable
box: the main trial is `xTrialB` (the clamp of `x + v`, or `x` itself when the projection block
zeroed the step; the RECORDED bit `Ans.zeroed`), the SOC trial and the failure-step commit are
clamps (S:11871-11885, 12147-12148, 11657-11658), and the judges read the RECORDED predicted
decreases of the projected step (`Ans.predT`, `predF1`, `predFl`; BX-7, S:11894-11895,
11660-11661, 11766-11767). `qsV` is the interface name of the routed answer (`qsE a` in Part B).
Anchors elsewhere in this module stay those of `907091f84` unless marked `af040ad00`.
Abbreviations as in `proofs/lean/contracts/README.md`:
S = `src/sqp/sqp_solver.cpp`, SI = `include/hven/detail/sqp/sqp_solver_impl.h`,
FH/FC = `funnel.h`/`funnel.cpp`, TRH = `trust_region.h`, RH = `restoration.h`.

## Shape

* One major is a function of the major-start state `s` and the **answers** `a : Ans σ` that the
  oracles and the environment gave during that major. All nondeterminism lives in `a`;
  `AnsOk cfg O s a` says that every answer the major actually consumed is admitted by its
  oracle relation (path-aware: an answer the path never reads is unconstrained).
* The intermediate states are functions: `preludeState` (P2–P7), `buildState` (B1/B2),
  `qpState` (the S:10412 disarm), `dispatchState` (the S:10537 clear of the pending rung),
  `optState` (S:11531-11534). The QP dispatch and the elastic ladder read the state BEFORE the
  S:10537 clear (`preDispS`: the dispatch reads the pending rung at S:10424-10427 and S:7059);
  routing past the dispatch reads the state after it (`dispS`).
* `Major cfg O c s r` is the per-major relation: `c : Leaf` is the conformance label with its
  sub-labels, `r : Outcome` is `cont s'` or `term arm s'`. Each constructor is one leaf; its
  hypotheses are the label table's guard (`contracts/sqp-driver-conformance-labels.md`) and its
  result is the state the code holds after the push and the leaf's writes.
* `RunMajorSig` is the TYPE of the total function `runMajor` (design §2.1). Its body is the
  if-cascade of S:9097-12080 plus the caller arm S:12240-12401; it is deferred to the long push,
  and `Major` is meant to be its graph (`runMajor_cases`, P1 long push).

## Over-approximations (every normal-return behaviour of the code is a model behaviour, not conversely)

The claim covers the majors that RETURN normally: each ends at one of the 22 push sites and the
caller's arm (S:12240-12595). Exception unwinding is excluded (below).

* The QP dispatch, the elastic ladder, the SOC re-solve, the restoration sub-solve, the model
  evaluations, the multiplier proposals, the equality basis and the environment are oracles.
* Readings that the label table names but that the model does not transcribe at this stage are
  RECORDED answers (`Ans` fields): `kf`, `converged`, `within`, `qf`, `eg`, `ovr`, the stop
  polls, the limit flags. The Linux conformance replay records each of them per major
  (`contracts/LINUX-WORKLIST.md`), so a recorded reading is checked against the trace rather
  than re-derived.
* The model is over ℝ, with `WithTop ℝ` for the radius and `Rd` (an `EReal` or NaN) for every
  NaN-capable reading (`contracts/floating-point.md`, FP-15). Tolerance gaps are those listed in
  that sheet; every theorem that cites this model repeats the ones it touches (PROCESS rule 7).
* `strategy = FunnelStrategy` is fixed (design §2.2): a caller-supplied `make_strategy` is out of
  scope.
* Production build only (`HVEN_TESTING` undefined): the `disable_hand_off` seam is excluded.

## Exclusions

* **Exception unwinding is OUT OF SCOPE** (decided in the P1 review fix round 2026-12-16,
  finding 3): a throwing iteration callback (rethrown at S:9038-9041, ENV-9); a model-evaluation
  throw the driver does not catch (EV-5 at the start point, EV-6); the restoration sub-solve's
  fold-and-rethrow (S:8121-8133, RS-14); a QP engine or tier throw (QP-11); a mis-sized step's
  `invalid_argument` (QP-14); the probe's malformed-call throw (SO-9). Each unwinds through
  `InterruptedSolveRecorder` (S:12113-12123), whose destructor calls `record_interrupted_solve`
  (S:13480). No `FinishArm` and no `Major` constructor models them; the sheets' "exception
  leaf" / "exception terminal" names no model object. No statement here is about a solve that
  throws.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

/-! ## 0. Sorts -/

/-- The trust radius: `⊤` is `+inf` ("no trust region"). NaN is excluded by FP-5. -/
abbrev Radius := WithTop ℝ

/-- A real vector of the given dimension (`Vec`). The `Pi` norm is the inf-norm the driver
reads (`lpNorm<Infinity>`). -/
abbrev Vec (n : ℕ) := Fin n → ℝ

/-- A NaN-capable reading (FP-15): an extended real, or NaN. Every comparison on NaN is false,
which is the negation-safe form every driver gate uses (SI:628-629). -/
inductive Rd where
  | val (r : EReal)
  | nan

namespace Rd

/-- `a ≤ t` for a real threshold, false on NaN. -/
def leR (a : Rd) (t : ℝ) : Prop := ∃ r : EReal, a = .val r ∧ r ≤ (t : EReal)

/-- `a > t` for a real threshold, false on NaN. -/
def gtR (a : Rd) (t : ℝ) : Prop := ∃ r : EReal, a = .val r ∧ (t : EReal) < r

/-- `a ≤ b`, false when either side is NaN. -/
def le (a b : Rd) : Prop := ∃ x y : EReal, a = .val x ∧ b = .val y ∧ x ≤ y

/-- The finite value, if the reading is finite (`std::isfinite`). -/
def fin : Rd → Option ℝ
  | .val r => if r = ⊤ ∨ r = ⊥ then none else some r.toReal
  | .nan => none

/-- `std::isfinite`. -/
def IsFin (a : Rd) : Prop := a.fin.isSome

/-- The real value at a call site that the code reaches only with a finite reading (the funnel
`reset`/`resume_from_restoration` throw otherwise, FC:20-25, FC:124-132). `0` elsewhere; every use
names the finiteness fact it rests on. -/
def toR (a : Rd) : ℝ := a.fin.getD 0

/-- Subtraction, finite case only. The model needs it for `actual_df = f_old - f_new` in the
growth test (S:12313). Non-finite operands give NaN. The IEEE infinite cases differ, but they are
unreachable at the one consumer: a judged commit passed the judge's finite guard (FC:51-55), and
the unjudged zero-step commit has `region_limited = false`, so growth is refused before the
ratio is read (TRH:38-42). -/
def sub (a b : Rd) : Rd :=
  match a.fin, b.fin with
  | some x, some y => .val ((x - y : ℝ) : EReal)
  | _, _ => .nan

end Rd

/-- The opaque carriers and the problem dimensions of one solve. The opaque types are the
design's "opaque" fields (§1.2): they feed oracles only and are never read by routing. -/
structure Sig where
  /-- primal dimension `n`, equality rows `me`, inequality rows `mi` -/
  n : ℕ
  me : ℕ
  mi : ℕ
  /-- the derivative bundle of an evaluation (`NlpEval` minus `f`, `h`, finiteness) -/
  Bundle : Type
  /-- the built subproblem (`st.qp`, QN state, engine hidden state): `QpCtx` of `qp-subproblem.md` -/
  QpCtx : Type
  /-- the equality basis `st.eqb` (`equality-basis.md`) -/
  Eqb : Type
  /-- the warm seed `st.seed` -/
  Seed : Type
  /-- the replay fingerprint `RetryFingerprint` (S:11438) -/
  FP : Type
  [fpDec : DecidableEq FP]
  /-- best-iterate tracking `st.mb`/`st.mb_before`/guard window (never steers, S:9894-9895) -/
  Best : Type
  /-- the clamp of a point onto the variable box `[l, u]` (`cwiseMax(lower).cwiseMin(upper)`) -/
  clamp : Vec n → Vec n

attribute [instance] Sig.fpDec

/-! ## 1. Constants and configuration -/

/-- The funnel constants (FH:90-152). Shipped values: `τbar = 100` (FH:90), `κbar = 1.25`
(FH:93), `δ = 0.999` (FH:95), `σA = 1e-4` (FH:98), `β = 0.99` (FH:110), `κ = 0.5` (FH:113),
`ε = 1e-6` (FH:118), `minRej = 4` (FH:152). Kept symbolic; a theorem that needs a value states
it as a hypothesis. -/
structure FunnelK where
  τbar : ℝ
  κbar : ℝ
  δ : ℝ
  σA : ℝ
  β : ℝ
  κ : ℝ
  ε : ℝ
  minRej : ℕ

/-- The solve's role (S:3317-3323): `main` has `allow_restoration_ = true`; `sub` is the
restoration sub-driver (`allow_restoration_ = false`, `is_restoration_sub_driver_ = true`). -/
inductive Role
  | main
  | sub
  deriving DecidableEq

/-- Static configuration (design §1.1): fixed per solve, not state. -/
structure Cfg where
  role : Role
  /-- `trust_region_min`, `trust_region_initial`, `trust_region_max` (OC:164-215) -/
  Δmin : ℝ
  Δinit : Radius
  Δmax : Radius
  /-- `common.feasibility_tol`, `common.optimality_tol`, `qp.feasibility_tol` (FP-7) -/
  feasTol : ℝ
  optTol : ℝ
  qpFeasTol : ℝ
  /-- `max_restoration_entries`, `max_consecutive_qp_failures`, `eff_max_iter` (S:12125-12127),
  `max_restoration_escapes` -/
  maxEntries : ℕ
  maxFail : ℕ
  maxIter : ℕ
  maxEsc : ℕ
  /-- `restoration_resume_reduction` (RS-7) -/
  rrr : ℝ
  /-- feature flags (design §1.1) -/
  qpFailureStep : Bool
  soc : Bool
  slackReset : Bool
  elasticSeed : Bool
  warmIngest : Bool
  warmFullStep : Bool
  /-- `stop_phase_on_qp_failure_` (set only on a sub-driver, S:7943) -/
  stopPhase : Bool
  /-- the warm-start funnel width, if ingested and `≥ 0` (S:9722) -/
  warmWidth : Option ℝ
  /-- `trust_region_growth` (TRH:37-53) -/
  growth : SqpTrustRegion.GrowthRule
  /-- the double-precision machine epsilon in the noise floor (S:1371-1375) -/
  machEps : ℝ
  K : FunnelK

/-- Option validation for the radius (OC:164-215, design §1.1 `hvalid`). -/
def Cfg.Valid (c : Cfg) : Prop :=
  0 < c.Δmin ∧ ((c.Δmin : ℝ) : Radius) ≤ c.Δinit ∧ ((c.Δmin : ℝ) : Radius) ≤ c.Δmax ∧
    (c.Δinit < ⊤ → c.Δinit ≤ c.Δmax)

/-! ## 2. The radius arithmetic (S:12623-12629, 12655-12659, TRH:37-53) -/

/-- `shrink_hits_floor(Δ) = isfinite(Δ) ∧ Δ·0.5 < Δmin` (S:12623-12625; FP-1). -/
def shrinkHitsFloor (Δmin : ℝ) (Δ : Radius) : Prop := ∃ r : ℝ, Δ = (r : Radius) ∧ r * (1 / 2) < Δmin

/-- `shrunk_radius(Δ) = isfinite(Δ) ? Δ·0.5 : Δmax` (S:12627-12629; FP-1). -/
def shrunk (Δmax : Radius) (Δ : Radius) : Radius :=
  WithTop.recTopCoe (C := fun _ => Radius) Δmax (fun r => ((r * (1 / 2) : ℝ) : Radius)) Δ

/-- The commit growth `min(2Δ, Δmax)`, applied only to a finite radius (S:12318; TRH:40). -/
def grow (Δmax : Radius) (Δ : Radius) : Radius :=
  WithTop.recTopCoe (C := fun _ => Radius) ⊤ (fun r => min ((2 * r : ℝ) : Radius) Δmax) Δ

/-- `restoration_restart_radius() = max(Δmin, 0.1·base)`, `base = isfinite(Δinit) ? Δinit : Δmax`
(S:12655-12659; RH:38; FP-3). With `base = +inf` the IEEE value is `+inf`. -/
def restartRadius (c : Cfg) : Radius :=
  let base : Radius := if c.Δinit < ⊤ then c.Δinit else c.Δmax
  WithTop.recTopCoe (C := fun _ => Radius) ⊤ (fun b => ((max c.Δmin (b / 10) : ℝ) : Radius)) base

/-- `trust_region_grows(rule, failure, binding, isfinite(Δ), pred, actual, feasStep)` (TRH:37-53;
FP-17), negation-safe: the ratio test is false on a non-finite reading. -/
def GrowsP (rule : SqpTrustRegion.GrowthRule) (failure binding : Bool) (Δ : Radius)
    (pred actual : Rd) (feasStep : Bool) : Prop :=
  let ratio : Prop := ∃ p q : ℝ, pred.fin = some p ∧ actual.fin = some q ∧ 0 < p ∧ 3 / 4 * p ≤ q
  failure = false ∧ binding = true ∧ Δ < ⊤ ∧
    match rule with
    | .ratio => ratio
    | .ratioOrFeasibilityStep => ratio ∨ feasStep = true
    | .anyAccepted => True

/-! ## 3. The funnel strategy state and `judge` (FC:20-137, FH:417-473) -/

/-- `StepVerdict` (FH), reused from `SqpSignature`. -/
abbrev Verdict := SqpSignature.Verdict

/-- `RejectCause` (FH): `none` for every non-reject verdict and for the judge's `kRestore`. -/
inductive Cause
  | none
  | nonFinite
  | ceiling
  | armijo
  | decrease
  deriving DecidableEq

/-- `FunnelStrategy`'s state (FH:463-472): `width_`, `width_at_last_judge_`, `judged_since_`,
`initialized_`, `full_step_`. Lifts `SqpRetraction.FState` (`toF`). Before `reset` the width is
`+inf` in the code and is never read (`judge` throws, FC:38-41); the model leaves it unconstrained. -/
structure FunnelSt where
  τ : ℝ
  τLast : ℝ
  judged : Bool
  init : Bool
  full : Bool

namespace FunnelSt

/-- The retraction-relevant projection, the state of `SqpRetraction`. -/
def toF (F : FunnelSt) : SqpRetraction.FState := ⟨F.τ, F.τLast, F.judged⟩

/-- `reset(h0)` (FC:20-35). It clears the full-step mode, as the code does since `5b7da3e57`
(`full_step_ = false`, FC:33). The code also clears the last reject cause (FC:34), which
`FunnelSt` does not carry (`judge` returns it). -/
def reset (K : FunnelK) (h0 : ℝ) (F : FunnelSt) : FunnelSt :=
  { F with τ := max K.τbar (K.κbar * h0), τLast := max K.τbar (K.κbar * h0), judged := false,
           init := true, full := false }

/-- `resume_from_restoration(h)` (FC:121-137): unclamped re-base, clears the judgement and the
full-step mode. -/
def resume (K : FunnelK) (h : ℝ) (F : FunnelSt) : FunnelSt :=
  { F with τ := (1 - K.κ) * h + K.κ * F.τ, τLast := (1 - K.κ) * h + K.κ * F.τ, judged := false,
           full := false }

/-- `admit_restored_point(h)` (FC:139-154, pin `af040ad00`): `width := max(width, h)`,
`width_at_last_judge := width`; `judged`/`full` untouched (`resume` cleared them, FC:135-136).
The throws (FC:140-149) are unreachable at the resume: `h_r` is finite by the resume gate and
`≥ 0` by RS-22, and the funnel was reset at the first measured major. -/
def admit (h : ℝ) (F : FunnelSt) : FunnelSt := { F with τ := max F.τ h, τLast := max F.τ h }

/-- `begin_full_step()` (FH:421-428). -/
def beginFull (F : FunnelSt) : FunnelSt := { F with full := true }

/-- `retract_last_judgement()` (FH:444-449). -/
def retract (F : FunnelSt) : FunnelSt :=
  if F.judged then { F with τ := F.τLast, judged := false } else F

/-- `note_unjudged_commit()` (FH:454). -/
def noteUnjudged (F : FunnelSt) : FunnelSt := { F with judged := false }

end FunnelSt

/-- `StepContext` as `judge` reads it (FH:168-202). -/
structure JCtx where
  fOld : Rd
  fNew : Rd
  hOld : Rd
  hNew : Rd
  pred : Rd
  rej : ℕ

/-- `FunnelStrategy::judge` (FC:37-119), transcribed with its state: it stores the pre-judge
width and raises `judged` before any test (FC:42-44), rejects every non-finite context
(FC:51-55), accepts every finite trial in full-step mode (FC:62-64), then Eq. (8)/the restoration
signature (FC:67-79), switching (FC:90), Armijo (FC:94) and the h-type test with the width
update (FC:102-114). Returns the verdict, `last_reject_cause()`, and the new state. -/
def judge (K : FunnelK) (F : FunnelSt) (c : JCtx) : Verdict × Cause × FunnelSt :=
  let F0 : FunnelSt := { F with τLast := F.τ, judged := true }
  match c.fOld.fin, c.fNew.fin, c.hOld.fin, c.hNew.fin, c.pred.fin with
  | some fo, some fn, some ho, some hn, some p =>
    if F.full then (.acceptF, .none, F0)
    else if ¬ hn ≤ F.τ then
      (if K.ε < ho ∧ p ≤ 0 ∧ ho ≤ hn ∧ K.minRej ≤ c.rej then (.restore, .none, F0)
       else (.reject, .ceiling, F0))
    else if K.δ * ho * ho ≤ p then
      (if K.σA * p ≤ fo - fn then (.acceptF, .none, F0) else (.reject, .armijo, F0))
    else if hn ≤ K.β * F.τ then
      (.acceptH, .none, { F0 with τ := (1 - K.κ) * hn + K.κ * F.τ })
    else (.reject, .decrease, F0)
  | _, _, _, _, _ => (.reject, .nonFinite, F0)

/-- An accepting verdict. -/
def accepts (v : Verdict) : Bool :=
  match v with
  | .acceptF => true
  | .acceptH => true
  | _ => false

/-! ## 4. The retry ladder (S:1339-1364, S:10948-11007) -/

/-- `RetryRung` minus `kNone` (S:1339-1364): R1 shrink, R2 cold, R3 algebra, R4 regularization. -/
inductive Rung
  | shrink
  | cold
  | algebra
  | reg
  deriving DecidableEq

/-- The four rungs. -/
instance : Fintype Rung :=
  Fintype.ofList [.shrink, .cold, .algebra, .reg] (by intro x; cases x <;> simp)

/-- The inputs `next_rung()` reads (S:10948-10963). -/
structure RungIn where
  used : Finset Rung
  /-- `window_active ∨ step_inf > shrunk_radius(Δ)` (S:1343) -/
  cuts : Bool
  warmNonempty : Bool
  walkOwned : Bool
  depOrZero : Bool
  /-- `retry_regularization(ρ) ≠ ρ` (S:1360) -/
  regDiffers : Bool

/-- `choose_retry_rung` (S:1339-1364), transcribed. Returns only an UNUSED rung. -/
def chooseRung (i : RungIn) : Option Rung :=
  if Rung.shrink ∉ i.used ∧ i.cuts then some .shrink
  else if Rung.cold ∉ i.used ∧ i.warmNonempty then some .cold
  else if ¬ i.walkOwned then none
  else if Rung.algebra ∉ i.used then some .algebra
  else if Rung.reg ∉ i.used ∧ i.depOrZero ∧ i.regDiffers then some .reg
  else none

/-! ## 5. Driver state (design §1.2) -/

/-- One evaluation as routing reads it (`model-evaluation.md`): `f`, `h` (EV-4: the NaN-
propagating l1 row measure), `all_finite`, and the opaque derivative bundle. -/
structure Vals (σ : Sig) where
  f : Rd
  h : Rd
  finite : Bool
  bundle : σ.Bundle

/-- The non-finite rollback snapshot `st.rollback` (S:5452-5464; armed S:12292-12333). The code's
field `step_inf` (S:5456-5458, armed S:12293) is read only under `sqp.trust_region_shrink_to_step`
(experimental, default off) and is not modelled. -/
structure Snap (σ : Sig) where
  x : Vec σ.n
  lamE : Vec σ.me
  lamI : Vec σ.mi
  ev : Vals σ
  Δ : Radius
  rej : ℕ
  counted : ℕ

/-- The full-step watch `st.fs` (S:5190-5205). The model fuses it with `full_step_funnel`
(S:5518): `fs = some _` iff the pointer is set. -/
structure FsWatch (σ : Sig) where
  bx : Vec σ.n
  bE : Vec σ.me
  bI : Vec σ.mi
  bev : Vals σ
  bres : Rd
  prevRes : Rd
  growth : ℕ
  since : ℕ

/-- The stop latch (S:5527, 5535, 5539): `st.interrupted`, `st.token_interrupt`,
`st.stop_return_best`. Not monotone (ENV-8). -/
structure Latch where
  intr : Bool
  tok : Bool
  retBest : Bool

/-- The restoration book `st.resto` (S:5131-5141). -/
structure RestoBook where
  entries : ℕ
  accAtResume : ℕ
  used : Bool

/-- The driver state that persists across majors (design §1.2). -/
structure DState (σ : Sig) where
  /-- the loop counter `iter` (S:12150) -/
  iter : ℕ
  x : Vec σ.n
  lamE : Vec σ.me
  lamI : Vec σ.mi
  ev : Vals σ
  /-- `st.delta` (S:5363) -/
  Δ : Radius
  funnel : FunnelSt
  /-- `rejections_at_iterate`, `counted_run_at_iterate` (S:5405, 5410) -/
  rej : ℕ
  counted : ℕ
  /-- `qp_failures_in_a_row`, `retry_rungs_used`, `pending_rung`, `retry_fp` (S:5415-5423) -/
  qpFail : ℕ
  rungs : Finset Rung
  pending : Option Rung
  fp : Option σ.FP
  /-- `subproblem_is_stale`, `have_seed`, `at_start`, `funnel_started` -/
  stale : Bool
  haveSeed : Bool
  atStart : Bool
  started : Bool
  seed : σ.Seed
  /-- the built subproblem (opaque) -/
  qp : σ.QpCtx
  resto : RestoBook
  /-- `out.counters.steps_accepted`, `out.counters.restoration_iters` -/
  stepsAccepted : ℕ
  spentResto : ℕ
  rollback : Option (Snap σ)
  fs : Option (FsWatch σ)
  eqb : σ.Eqb
  latch : Latch
  best : σ.Best

/-- The restoration counters as `SqpRestorationGuards.Book` reads them. -/
def DState.book {σ : Sig} (s : DState σ) : SqpRestorationGuards.Book :=
  ⟨s.resto.entries, s.stepsAccepted, s.resto.accAtResume⟩

/-- `restoration_entry_admissible` (RH:129-132; RS-1). -/
def admissible {σ : Sig} (cfg : Cfg) (s : DState σ) : Prop :=
  SqpRestorationGuards.EntryAdmissible s.resto.entries cfg.maxEntries s.stepsAccepted
    s.resto.accAtResume

/-! ## 6. Oracles (contract sheets in `proofs/lean/contracts/`) -/

/-- `QpStatus` (SST:54-60). -/
inductive QpStatus
  | optimal
  | iterLimit
  | infeasible
  | numError
  | inexact
  deriving DecidableEq

/-- One answer of the QP dispatch (`qp-subproblem.md`), after the cap retry and the stagnation
projection (QP-7). `p = none` collapses "mis-sized" and "not finite" (QP-2, QP-5). On a failure answer
the code treats both alike (not retryable, `allFinite` fails, S:1324). On an `optimal` answer
`p = none` does not occur in the code: QP-15 is enforced by code since 69dd2182c (the answer guard
`demote_unusable_optimal_answer`, S:10893, demotes a mis-sized or non-finite optimal answer to
`numError` before `step_norm` S:11285 and the zero-step test S:11590-11592 read it; [R]). At
ef0cc6796 this was an assumption with an open code defect (review fix 3, 2026-12-16). `pred` is the driver's
`predicted_decrease(qp, p)` (S:1241-1249), recorded with the answer. -/
structure QpOut (σ : Sig) where
  status : QpStatus
  p : Option (Vec σ.n)
  /-- `any(tr_active)` after `release_step_limit_pins` (QP-10; S:11290-11292) -/
  regionLimited : Bool
  walkOwns : Bool
  /-- the IPQP certified fallback produced a ladder report (S:10790) -/
  fallback : Bool
  /-- `certificate_bound_refusals + certificate_row_refusals > 0` (S:11376-11377; QP-6) -/
  certRefusals : Bool
  /-- `dep_blocker_terminations > 0 ∨ zero_motion_cap_hits > 0` (S:10959-10960) -/
  depOrZero : Bool
  /-- `window_active ∨ step_inf > shrunk_radius(Δ)` (S:1343) -/
  cuts : Bool
  pred : Rd
  fp : σ.FP
  seed : σ.Seed
  lamE : Vec σ.me
  lamI : Vec σ.mi

/-- The QP's input as the model passes it: the built subproblem, the radius and the seed. The
step box and window live inside `QpCtx` (QP-3/QP-4 are HELD for P3/P5). -/
structure QpIn (σ : Sig) where
  ctx : σ.QpCtx
  Δ : Radius
  seed : σ.Seed
  haveSeed : Bool
  pending : Option Rung

/-- `qp_failure_is_retryable` (S:1314-1333; QP-5) as far as routing needs it: status in
`{numError, iterLimit, inexact}` and a finite sized step. The box-with-`feasTol` conjunct is a
recorded bit `inBoxTol` of the answer's step (QP-5's last conjunct; P3 opens it). -/
def retryable {σ : Sig} (q : QpOut σ) (inBoxTol : Bool) : Prop :=
  (q.status = .numError ∨ q.status = .iterLimit ∨ q.status = .inexact) ∧ q.p.isSome ∧
    inBoxTol = true

/-- The elastic ladder's report (`elastic-ladder.md`). `proj` is `elastic_project(…)`, the answer
routed on when usable (E3). -/
structure LadReport (σ : Sig) where
  usable : Bool
  weightExh : Bool
  pE : Option (Vec σ.n)
  proj : QpOut σ

/-- The SOC re-solve's answer (`soc-subproblem.md`), and the trial values at `σ.clamp (x + p_soc)`
(SOC-5; S:12147-12152 at `af040ad00`). -/
structure SocAns (σ : Sig) where
  status : QpStatus
  p : Option (Vec σ.n)
  ev : Vals σ
  seed : σ.Seed
  lamE : Vec σ.me
  lamI : Vec σ.mi

/-- `SolveStatus` (SST:164-182), as the restoration read-back sees it. -/
inductive SolveStatus
  | optimal
  | infeasible
  | numError
  | iterLimit
  | stalled
  | workLimit
  | timeLimit
  | interrupted
  | other
  deriving DecidableEq

/-- The restoration sub-solve's answer (`restoration-subsolve.md`, `SubOut`). -/
structure SubOut (σ : Sig) where
  /-- `rs.status`, the sub-solve's own status, not the one the parent reports -/
  status : SolveStatus
  xr : Option (Vec σ.n)
  evr : Vals σ
  /-- `finite` of the measurement at the restored point in which a missing `f` or gradient of `f`
  is replaced by `0`: the constraints, their Jacobians, the row multipliers and the gradient of the
  Lagrangian formed there are finite. So an overflow of that sum counts here, not in `objFin`. After
  a change that is decided and not merged yet it replaces, with `objFin`, one flag, `kkt_r.finite`,
  which is the conjunction of the two (see `NonFinExit`). -/
  rowsFin : Bool
  /-- `f` and its gradient are finite at the restored point -/
  objFin : Bool
  feasR : Rd
  boxR : Rd
  hR : Rd
  pricedFeas : Rd
  stalled : Bool
  /-- The flag as the claiming arm writes it (S:8791-8799): the phase ended optimal with a claim,
  the second-order check did not refute the point, and `feasibility_subsolve_certifies(…)` holds;
  false on every other answer. RECORDED: the model does not tie the bit to a claim. -/
  certified : Bool
  /-- `stopped_in_recovery` (S:8460-8482) -/
  stopped : Bool
  /-- R3's continuation predicate at S:8538-8543 (reduced rows, not stopped, no phase-terminal
  latch, no limit, neither feasible nor improving, budget left: `iter + 1 + restoration_iters <
  eff_max_iter` at S:8543, after the first call's spend is folded). RECORDED (RS-13); the budget
  conjunct is why the continuation has no budget-refusal branch in `restoStep`. -/
  r3 : Bool
  /-- `gates_r.no_worse_than(entry_gates)` (S:8877-8888) -/
  noWorse : Bool
  spent : ℕ
  lamE : Vec σ.me
  lamI : Vec σ.mi
  latch : Latch

/-- The sub-solve's input. `cand` is the requester's offered start (S:11154-11163, 12006,
12044); `allRows` the continuation flag (RS-13). -/
structure SubIn (σ : Sig) where
  x : Vec σ.n
  ev : Vals σ
  cand : Option (Vec σ.n)
  allRows : Bool
  budget : ℕ

/-- The model-evaluation call kinds (`model-evaluation.md`). -/
inductive EvKind
  | values
  | refresh
  | full
  deriving DecidableEq

/-- The oracle relations of one solve (design §1.4, condition 4). Each field is a
nondeterministic relation; `Oracles.Contract` is the conjunction of the sheet rows the model may
assume, and nothing else. -/
structure Oracles (σ : Sig) where
  /-- `Qp`: the whole dispatch (`qp-subproblem.md`). Its input is `qpIn (preDispS …)`, the
  post-build state BEFORE the S:10537 clear, so it carries the pending rung the dispatch reads:
  R4's raised regularization (S:10424-10427) and R3's algebra engine (S:7059, in
  `solve_with_walk`, called at S:10535). -/
  qp : QpIn σ → QpOut σ → Prop
  /-- `Lad`: the elastic ladder (`elastic-ladder.md`). Its input is the PRE-dispatch one, as
  `qp`'s: on the IPQP certified fallback the report is produced inside the dispatch
  (S:10523 → S:2483-2558, `fallback_report` S:2558), before the S:10537 clear; otherwise it is
  `run_elastic_ladder` at S:11092-11099, after the clear, on `*engine_` with a fresh
  `rung_accuracy` override (it reads no rung). One relation covers both, so it takes the input
  that carries the rung. -/
  lad : QpIn σ → QpOut σ → LadReport σ → Prop
  /-- `Soc`: the SOC re-solve and its trial evaluation (`soc-subproblem.md`). Its input is the
  POST-dispatch one (`qpIn (dispS …)`): the re-solve (S:11706-11722) runs after the S:10537 clear
  and after S:11533, on `*engine_` with a fresh `soc_overrides`; it reads no rung. -/
  soc : QpIn σ → SocAns σ → Prop
  /-- `Sub`: the restoration sub-solve (`restoration-subsolve.md`) -/
  sub : SubIn σ → SubOut σ → Prop
  /-- `Ev`: one model evaluation at a point (`model-evaluation.md`) -/
  ev : EvKind → Vec σ.n → Vals σ → Prop
  /-- the subproblem build (B1): opaque context, `subproblem_data_finite` (S:10262-10304) -/
  build : DState σ → σ.QpCtx → Bool → Prop
  /-- the equality-basis steps (`equality-basis.md`): new basis and whether carries drop -/
  eqb : σ.Eqb → σ.Eqb → Bool → Prop

/-- QP-1 (S:7082, 10699): after the cap retry no answer is `inexact`. [R walk, cap retry;
I SSN/IPQP tier mappings] -/
def QP_1 {σ : Sig} (O : Oracles σ) : Prop := ∀ i q, O.qp i q → q.status ≠ .inexact

/-- EL-4 (SER:225): a usable report is routed as an optimal answer. [R] -/
def EL_4 {σ : Sig} (O : Oracles σ) : Prop :=
  ∀ i q r, O.lad i q r → r.usable = true → r.proj.status = .optimal

/-- EL-6 (SI:922-933): weight exhaustion implies an optimal final rung. [R] -/
def EL_6 {σ : Sig} (O : Oracles σ) : Prop :=
  ∀ i q r, O.lad i q r → r.weightExh = true → r.proj.status = .optimal

/-- SOC-4 (S:11727-11728): the SOC status is never `inexact`. [R] -/
def SOC_4 {σ : Sig} (O : Oracles σ) : Prop := ∀ i a, O.soc i a → a.status ≠ .inexact

/-- EV-2 (S:2968-2977; the catch S:2980-2982): a non-finite VALUES evaluation has NaN `f`. [R]

Corrected 2026-12-18 (independent review of the base sheets; README correction 37): the row is
restricted to `k = .values`. Only `trial_values` forces `f := NaN` (S:2968-2977, and
`unevaluable_bundle` on a throw, S:2980-2982). A refresh with a non-finite gradient leaves a
finite `f` (AES:772); a refresh that throws sets `grad := NaN` and `all_finite := false` and
leaves `f` (S:3008-3009); `trial_full` (S:2988-2996) forces nothing. The earlier form quantified
over every `EvKind` and was false for `.refresh` and `.full`. This weakens an assumption. No
theorem is affected: `AnsOk` invokes `O.ev` only at `.values` (§14), and the one instance
(`cm_contract`) re-checks unchanged. The hypothesis `k = .values` follows `v.finite = false` so
that the binder order of the earlier form is kept. -/
def EV_2 {σ : Sig} (O : Oracles σ) : Prop :=
  ∀ k x v, O.ev k x v → v.finite = false → k = .values → v.f = .nan

/-- QP-14 (S:1241-1249; `qn_lift_bridge.cpp:135-145`; added at the re-pin): the driver's
`pred = predicted_decrease(qp, p)` is not finite when `p` is not a finite vector. It holds for
the dispatch answer and for the ladder's projected answer, since the driver computes `pred` from
whichever answer it routes on (S:11566-11567). [R] arithmetic (the dense linear term `g·p` is
already non-finite); the size half rests on QP-2 ([R] at 907091f84). On `optimal`, `p = none`
is excluded by QP-15, enforced by code since 69dd2182c (the answer guard S:10893 demotes such an
answer to `numError`, so it never reaches the zero-step test S:11590-11592 or the unjudged ZERO
accept S:11615-11617). The row holds with or without QP-15. [reviewed 2026-12-16: review fix 3;
QP-15 status updated at the 907091f84 re-pin] -/
def QP_14 {σ : Sig} (O : Oracles σ) : Prop :=
  (∀ i q, O.qp i q → q.p = none → q.pred.fin = none) ∧
    (∀ i q r, O.lad i q r → r.proj.p = none → r.proj.pred.fin = none)

/-- RS-10 (S:8487-8515) read with RS-7: a read-back in which anything is not finite never resumes
(`resumed_finite`). Which exit it takes is `NonFinExit`. Encoded in the transcribed `restoStep`,
listed here for completeness; no oracle constraint. -/
def RS_10 {σ : Sig} (_O : Oracles σ) : Prop := True

/-- The contract: the conjunction of the rows the P1 model encodes (QP-14 added in the P1 long
push; `runMajor_sound` assumed QP-14 alone of it until the bounds re-pin, Part B, 2026-12-18,
where BX-8 replaced it and `hq : QP_14 O` was dropped as unused: no theorem assumes QP-14 now, and
it stays a conjunct as a row of the sheet). Rows of the sheets that only HELD phases consume
(QP-3, QP-4, EL-5, SOC-6, SO-*, RS-17 for the depth-1 recursion) are not encoded here; they are
added when P3/P5 re-open. Permission rows (QP-11, EV-9, EQ-8, ENV-9,
RS-18) are the absence of constraints. -/
def Oracles.Contract {σ : Sig} (O : Oracles σ) : Prop :=
  QP_1 O ∧ EL_4 O ∧ EL_6 O ∧ SOC_4 O ∧ EV_2 O ∧ QP_14 O

/-! ## 7. Conformance labels (condition 1; `contracts/sqp-driver-conformance-labels.md`) -/

/-- The 22 path-ending push sites of `run_major` at 907091f84, one label each. -/
inductive Label
  | ROLLBACK
  | NONFINITE_ITERATE
  | STOP
  | FINISH_TEST
  | HF_CERT
  | NONFINITE_SUBPROBLEM
  | LADDER_RUNG
  | LADDER_FEASIBLE_EXIT
  | LADDER_RESTORATION
  | CURVATURE_SWITCH
  | FAILURE_STEP
  | FLOOR_EXIT_ROUTED
  | FEASIBLE_FAILURE_EXIT
  | ROUTED_RESTORATION
  | ROUTED_RUNG
  | FAILURE_EXIT
  | EQB_HANDOFF_ZERO
  | FLOOR_EXIT_REJECT
  | FLOOR_RESTORATION
  | REJECT_SHRINK
  | RESTORE_VERDICT
  | ACCEPT
  deriving DecidableEq

/-- The 22 labels, in push-site order. -/
def Label.all : List Label :=
  [.ROLLBACK, .NONFINITE_ITERATE, .STOP, .FINISH_TEST, .HF_CERT, .NONFINITE_SUBPROBLEM,
   .LADDER_RUNG, .LADDER_FEASIBLE_EXIT, .LADDER_RESTORATION, .CURVATURE_SWITCH, .FAILURE_STEP,
   .FLOOR_EXIT_ROUTED, .FEASIBLE_FAILURE_EXIT, .ROUTED_RESTORATION, .ROUTED_RUNG, .FAILURE_EXIT,
   .EQB_HANDOFF_ZERO, .FLOOR_EXIT_REJECT, .FLOOR_RESTORATION, .REJECT_SHRINK, .RESTORE_VERDICT,
   .ACCEPT]

instance : Fintype Label :=
  Fintype.ofList Label.all (by intro x; cases x <;> simp [Label.all])

/-- The push site (line of S at 907091f84) of each label: the census of design §2.1. Re-pinned on
2026-12-17 from the `ef0cc6796` lines (9447, 9503, 10033, 10047, 10238, 10276, 11058, 11073,
11102, 11192, 11257, 11331, 11339, 11353, 11365, 11372, 11455, 11836, 11853, 11863, 11894,
11903); every site moved with its line byte-identical, and the order is unchanged. -/
def Label.pushSite : Label → ℕ
  | .ROLLBACK => 9579
  | .NONFINITE_ITERATE => 9635
  | .STOP => 10165
  | .FINISH_TEST => 10179
  | .HF_CERT => 10370
  | .NONFINITE_SUBPROBLEM => 10408
  | .LADDER_RUNG => 11209
  | .LADDER_FEASIBLE_EXIT => 11224
  | .LADDER_RESTORATION => 11253
  | .CURVATURE_SWITCH => 11343
  | .FAILURE_STEP => 11408
  | .FLOOR_EXIT_ROUTED => 11482
  | .FEASIBLE_FAILURE_EXIT => 11490
  | .ROUTED_RESTORATION => 11504
  | .ROUTED_RUNG => 11516
  | .FAILURE_EXIT => 11523
  | .EQB_HANDOFF_ZERO => 11606
  | .FLOOR_EXIT_REJECT => 12003
  | .FLOOR_RESTORATION => 12020
  | .REJECT_SHRINK => 12030
  | .RESTORE_VERDICT => 12065
  | .ACCEPT => 12074

/-- Sub-label `/MEASURE` (N1, S:9626) or `/SUBPROBLEM` (N2, S:10374). -/
inductive RollbackSite
  | measure
  | subproblem
  deriving DecidableEq

/-- The caller of `stop_exit` (label 3): the exit test (T3) or one of the three engine-flag
polls (T7). Not visible inside `stop_exit`; it must be passed in (worklist LBL-2). -/
inductive StopSite
  | exitTest
  | build
  | dispatch
  | ladder
  deriving DecidableEq

/-- The limit flags of the exit test, in code order (S:10189-10200). -/
inductive LimitKind
  | probe
  | work
  | stall
  | time
  | guard
  | iter
  deriving DecidableEq

/-- Label 4's sub-label: `/CONVERGED` or `/LIMIT/<kind>` then `/BEST` or `/CURRENT`. -/
inductive FinishKind
  | converged
  | limit (k : LimitKind) (best : Bool)
  deriving DecidableEq

/-- A restoration requester's outcome sub-label (RS-5). -/
inductive RestoKind
  | refused
  | resumed
  | exited
  deriving DecidableEq

/-- Labels 12–14's `/NO_RUNG` (no rung left) or `/FLOOR` (a shrink rung at the floor). -/
inductive NoRung
  | noRung
  | floor
  deriving DecidableEq

/-- Label 21's `/ZERO_ELASTIC`, `/OVERRIDE` or `/SIGNATURE`. -/
inductive RestoreWhy
  | zeroElastic
  | override
  | signature
  deriving DecidableEq

/-- Label 22's sub-label (A1–A6). -/
inductive AcceptKind
  | f
  | h
  | soc
  | zero
  | fullStep
  | slackReset
  deriving DecidableEq

/-- The caller-arm suffix of labels 11 and 22: `·COMMIT` (C1) or `·STOPPED` (C0). Decided
inside the branch at S:12255 (worklist LBL-4). -/
inductive Suffix
  | commit
  | stopped
  deriving DecidableEq

/-- A LEAF: a label with its sub-labels. This is the natural key the Linux replay emits once
per major; `Major` is indexed by it. -/
inductive Leaf
  | rollback (site : RollbackSite)
  | nonfiniteIterate (start : Bool)
  | stop (site : StopSite)
  | finishTest (k : FinishKind)
  | hfCert
  | nonfiniteSubproblem (start : Bool)
  | ladderRung (r : Rung)
  | ladderFeasibleExit
  | ladderRestoration (o : RestoKind) (seeded : Bool)
  | curvatureSwitch
  | failureStep (v : Verdict) (sfx : Suffix)
  | floorExitRouted (nr : NoRung)
  | feasibleFailureExit (nr : NoRung)
  | routedRestoration (o : RestoKind) (nr : NoRung)
  | routedRung (r : Rung) (replay : Bool)
  | failureExit
  | eqbHandoffZero
  | floorExitReject
  | floorRestoration (o : RestoKind)
  | rejectShrink (c : Cause) (elastic : Bool)
  | restoreVerdict (why : RestoreWhy) (o : RestoKind)
  | accept (k : AcceptKind) (sfx : Suffix)

/-- The label of a leaf. -/
def Leaf.label : Leaf → Label
  | .rollback _ => .ROLLBACK
  | .nonfiniteIterate _ => .NONFINITE_ITERATE
  | .stop _ => .STOP
  | .finishTest _ => .FINISH_TEST
  | .hfCert => .HF_CERT
  | .nonfiniteSubproblem _ => .NONFINITE_SUBPROBLEM
  | .ladderRung _ => .LADDER_RUNG
  | .ladderFeasibleExit => .LADDER_FEASIBLE_EXIT
  | .ladderRestoration _ _ => .LADDER_RESTORATION
  | .curvatureSwitch => .CURVATURE_SWITCH
  | .failureStep _ _ => .FAILURE_STEP
  | .floorExitRouted _ => .FLOOR_EXIT_ROUTED
  | .feasibleFailureExit _ => .FEASIBLE_FAILURE_EXIT
  | .routedRestoration _ _ => .ROUTED_RESTORATION
  | .routedRung _ _ => .ROUTED_RUNG
  | .failureExit => .FAILURE_EXIT
  | .eqbHandoffZero => .EQB_HANDOFF_ZERO
  | .floorExitReject => .FLOOR_EXIT_REJECT
  | .floorRestoration _ => .FLOOR_RESTORATION
  | .rejectShrink _ _ => .REJECT_SHRINK
  | .restoreVerdict _ _ => .RESTORE_VERDICT
  | .accept _ _ => .ACCEPT

/-- The leaves that end in a resumed restoration (RS-5 `kResumed`): the four requesters. -/
def Leaf.resumes : Leaf → Bool
  | .ladderRestoration .resumed _ => true
  | .routedRestoration .resumed _ => true
  | .floorRestoration .resumed => true
  | .restoreVerdict _ .resumed => true
  | _ => false

/-- The leaves that commit (C1): a failure step or an accept, with the `·COMMIT` suffix. -/
def Leaf.commits : Leaf → Bool
  | .failureStep _ .commit => true
  | .accept _ .commit => true
  | _ => false

open Classical

/-! ## 8. Outcomes -/

/-- The finishing `MajorOutcome` tags (SI:1922-1947) plus the C0 stop. `kContinue` and
`kCommitAccepted` are not terminal: they are `Outcome.cont`. A normal return only: exception
unwinding (callback and evaluation throws, `record_interrupted_solve`, S:12113-12123) is out of
scope and has no arm (module header, "Exclusions"). -/
inductive FinishArm
  | manual
  | current
  | budgetBest
  | qpFailure
  | restorationSeed
  | restorationQp
  /-- C0: the post-push stop poll retracts an accepted step (S:12255-12286) -/
  | commitStopped
  deriving DecidableEq

/-- The result of one major: continue with a state, or finish through an arm with the state the
arm reads (its returned point is decided by the arm, S:12402-12595). -/
inductive Outcome (σ : Sig)
  | cont (s : DState σ)
  | term (arm : FinishArm) (s : DState σ)

/-! ## 9. The per-major answers -/

/-- Everything the oracles and the environment answered during one major (design §2.1
`OracleAnswers`). A path reads a subset; `AnsOk` constrains only what the path reads. The
RECORDED fields are named readings of the label table that the P1 model does not transcribe; the
replay records each of them (`contracts/LINUX-WORKLIST.md`). -/
structure Ans (σ : Sig) where
  /-- RECORDED `kf`: `mj.kkt.finite` at the S:9606 measurement, tested at S:9625 -/
  kf : Bool
  /-- RECORDED `max(kkt.residual(), complementarity)` for the watchdog (S:9757) -/
  resid : Rd
  /-- RECORDED `converged`, after the P5 re-measure and the P7 polish (S:10017-10118; KM-4) -/
  converged : Bool
  /-- RECORDED `feasibility_gates().within(feasTol)` at the iterate (KM-3) -/
  within : Bool
  /-- the P7 adoption: `some λ` iff a polish proposal was adopted (POL-2) -/
  polish : Option (Vec σ.me × Vec σ.mi)
  /-- P6: the tracked best after this major's measurement (opaque) -/
  best : σ.Best
  /-- the tracked best a non-finite rollback leaves (S:9593-9596: `mb_before` swapped back when
  this pass improved it; opaque). Read only by the two rollback leaves. Added in the P1 long push
  so that `runMajor` is a function of its answers (the `Major` rollback constructors keep it
  free as `b`). -/
  rbBest : σ.Best
  /-- RECORDED first true limit flag among probe/work/stall/time/guard (S:10126-10142) and
  whether the arm is `kFinishBudgetBest` (S:10218-10228) -/
  limit : Option LimitKind
  budgetBest : Bool
  /-- ENV: the token poll at the exit test (S:10157; polled only when `¬converged ∧ ¬intr`) -/
  token : Bool
  /-- B1/B2: the built context, RECORDED `subproblem_data_finite` after any B2 (S:10352), and
  the B2 projection, if it fired (S:10314-10340): the clamped point and its evaluation -/
  qctx : σ.QpCtx
  qf : Bool
  b2 : Option (Vec σ.n × Vals σ)
  /-- The build's equality-basis steps, read on a stale major: the basis after the build and
  whether the build dropped the carries (EQ-1, EQ-2). The reading is the NET effect of every
  build-time step: the B1 refuse, refresh and hand-off (S:10263-10284), the B1 reduce refusal
  (S:10296-10301) and the B2 reduce refusal (S:10334-10339). The last is in the stale branch
  too: B2 fires only on a stale major (P1 model correction, correction 34, reviewed 2026-12-16; see
  `buildState`). -/
  eqbB : σ.Eqb
  dropB : Bool
  /-- T5: the Hessian-free certificate's adopted multipliers, if it fired (POL-4) -/
  hf : Option (Vec σ.me × Vec σ.mi)
  /-- ENV-3: the engine stop flag at the build, dispatch and ladder polls -/
  s1 : Bool
  s2 : Bool
  s3 : Bool
  /-- the dispatch answer (post cap retry and stagnation projection) -/
  qs : QpOut σ
  /-- RECORDED `qp_failure_is_retryable`'s box-with-`feasTol` conjunct (QP-5) -/
  inBoxTol : Bool
  /-- RECORDED `Eg` (EL-1, S:11079-11080) -/
  eg : Bool
  lad : LadReport σ
  /-- `last_solve_warm_nonempty` (S:10957), read by `next_rung` -/
  warmNonempty : Bool
  /-- RECORDED `retry_regularization(ρ) ≠ ρ` (S:1360) -/
  regDiffers : Bool
  /-- the failure-step trial values at `σ.clamp (x + p)` (S:11662 at `af040ad00`) -/
  evF1 : Vals σ
  /-- the main trial values at `xTrialB σ zeroed x p` (S:11888 at `af040ad00`) -/
  evT : Vals σ
  /-- RECORDED: the projection block zeroed the main step (S:11878-11885 at `af040ad00`; QP-17 in
  Part C of the bounds re-pin ties it to the code's guard) -/
  zeroed : Bool
  /-- RECORDED predicted decreases (BX-7, at `af040ad00`): the main or E3 trial (S:11894-11895),
  the failure-step offer (S:11660-11661), the routed floor exit (S:11766-11767), each of the
  PROJECTED (or zeroed) step -/
  predT : Rd
  predF1 : Rd
  predFl : Rd
  /-- the equality-basis view at Z0 (S:11602) and the basis after the hand-off -/
  eqbOn : Bool
  eqbSuspect : Bool
  eqbZ : σ.Eqb
  /-- RECORDED `elastic_step_requests_restoration(…)` (S:11647-11661; FH:475-497) -/
  ovr : Bool
  socA : SocAns σ
  /-- the experimental slack reset (S:11880-11937): the reset point, its values, and
  `slack_reset_admits`'s parent-violation test -/
  srX : Vec σ.n
  srEv : Vals σ
  srParentOk : Bool
  /-- `take_rung`'s `recompute_after_qp_failure` (EQ-4): `some b` iff it returned true -/
  eqbRung : Option σ.Eqb
  /-- C0/C1: the token at the post-push poll (S:12255), the refreshed commit bundle (EV-8) and
  the lifted multipliers (EQ-5) -/
  tokC : Bool
  evC : Vals σ
  lamC : Vec σ.me × Vec σ.mi
  /-- ENV-1: the callback's stop answer at this major's path-ending push -/
  cb : Bool

/-! ## 10. Intermediate states (the micro-steps) -/

section States

variable {σ : Sig}

/-- The latch after a push whose callback answered `cb` (ENV-1; S:9011-9015). -/
def pushLatch (L : Latch) (cb : Bool) : Latch := { L with intr := L.intr || cb }

/-- P2/P3: the funnel seed on the first measured major (S:9698-9746): `reset(h_old)`, the warm
re-base, and the only arming site of the full-step mode (design P3). -/
def seedState (cfg : Cfg) (s : DState σ) : DState σ :=
  if s.started then s
  else
    let F₁ := FunnelSt.reset cfg.K s.ev.h.toR s.funnel
    let F₂ := match (if cfg.warmIngest then cfg.warmWidth else none) with
      | some w => FunnelSt.resume cfg.K (max w (cfg.K.κbar * s.ev.h.toR)) F₁
      | none => F₁
    if cfg.warmIngest ∧ cfg.warmFullStep then
      { s with funnel := FunnelSt.beginFull F₂, started := true,
               fs := some ⟨s.x, s.lamE, s.lamI, s.ev, .val ⊤, .val ⊤, 0, 0⟩ }
    else { s with funnel := F₂, started := true }

/-- The `Rd` strict comparison `a < b` (false on NaN). -/
def rdLt (a b : Rd) : Prop := ∃ x y : EReal, a = .val x ∧ b = .val y ∧ x < y

/-- P4/P5: the watchdog observation and revert (S:9756-9880), constants
`kWarmResidualGrowthMax = 2`, `kWarmFullStepWindow = 5` (`sqp_solver_types.h:49,54`). The revert
moves `x, λ, ev` to the best snapshot, disarms the rollback, re-bases the funnel to
`min(h_best, τ)`, leaves the mode, resets `rej, counted` and marks the subproblem stale; `Δ` is
unchanged. -/
def watchState (cfg : Cfg) (r : Rd) (s : DState σ) : DState σ :=
  match s.fs with
  | none => s
  | some w =>
    let w₁ : FsWatch σ :=
      if rdLt r w.bres then { w with bres := r, bx := s.x, bE := s.lamE, bI := s.lamI,
                                     bev := s.ev, since := 0, growth := 0, prevRes := r }
      else { w with since := w.since + 1,
                    growth := if rdLt w.prevRes r then w.growth + 1 else 0, prevRes := r }
    if 2 ≤ w₁.growth ∨ 5 ≤ w₁.since then
      { s with x := w₁.bx, lamE := w₁.bE, lamI := w₁.bI, ev := w₁.bev, rollback := none,
               funnel := FunnelSt.resume cfg.K (min w₁.bev.h.toR s.funnel.τ) s.funnel,
               fs := none, rej := 0, counted := 0, stale := true }
    else { s with fs := some w₁ }

/-- The post-prelude state (P2–P7), on a major with `kf`: seed, watchdog, best tracking (P6,
opaque), and the polish adoption (P7: `λ := proposal`, `x` unchanged, POL-2). -/
def preludeState (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  let s₁ := watchState cfg a.resid (seedState cfg s)
  let s₂ := { s₁ with best := a.best }
  match a.polish with
  | some (le, li) => { s₂ with lamE := le, lamI := li }
  | none => s₂

/-- B1/B2: the stale rebuild (S:10262-10304) and the B2 box projection (S:10314-10340). B2 moves
`x` and `ev` with no `rej` reset and no funnel change (design finding 4).

B2's reduce refusal (S:10334-10339: `refuse_equality_basis`, `drop_row_coordinate_carries`, so
`have_seed := false`) is covered by the stale branch's `a.eqbB` / `a.dropB`, read as the build's
net equality-basis effect (P1 model correction, correction 34, reviewed 2026-12-16). That is sound
because B2 fires only on a stale major. B2 needs `¬subproblem_data_finite(st.qp)` (S:10314). On
a non-stale major `st.qp` is the subproblem an earlier major built and then let through the
S:10352 guard, since:
* `subproblem_is_stale := false` is written only at S:10302, and S:10352 follows it in the same
  major;
* a non-finite subproblem there ends the major terminally (S:10359-10372 HF certificate, S:10377
  onward exit) or rolls back with `subproblem_is_stale := true` (S:10374 → S:9587);
* every move of `x` sets `stale` (S:8623, 9587, 9847, 12394) or ends the solve (the restoration
  exits);
* the fields `subproblem_data_finite` reads (`g`, `be`, `bi`, `H`, `Ae`, `Ai`, S:3047-3050) are
  written only by the builders and `eqb.basis.reduce` inside the build (S:10290-10296,
  S:10328-10334). The tier bodies and `limit_subproblem_step` write only `lower`/`upper`
  (S:7115-7116).
The model leaves `a.b2` unconstrained, so it also admits a B2 on a non-stale major with no carry
drop. The code never takes that path, so the model only over-approximates there. -/
def buildState (s : DState σ) (a : Ans σ) : DState σ :=
  let s₁ : DState σ :=
    if s.stale then { s with stale := false, eqb := a.eqbB, qp := a.qctx,
                             haveSeed := s.haveSeed && !a.dropB }
    else { s with qp := a.qctx }
  match a.b2 with
  | some (x, ev) => { s₁ with x := x, ev := ev }
  | none => s₁

/-- S:10412: a finite subproblem disarms the rollback. -/
def qpState (s : DState σ) : DState σ := { s with rollback := none }

/-- S:10537: AFTER the dispatch has read it (R4 at S:10424-10427, R3 at S:7059), the pending
rung is cleared. The dispatch's input is the state BEFORE this clear (`preDispS`, `AnsOk`).
INVALIDATED BY: a read of `pending_rung` moved after S:10537, or the clear moved before a read. -/
def dispatchState (s : DState σ) : DState σ := { s with pending := none }

/-- S:11531-11534: an optimal answer clears the failure bookkeeping. -/
def optState (s : DState σ) : DState σ :=
  { s with qpFail := 0, rungs := ∅, pending := none, fp := none }

/-- The QP's input at a state: the built subproblem, the radius, the seed and the pending rung.
The dispatch and the ladder read it at the post-build, PRE-dispatch state (`preDispS`), so
`pending` is the rung `take_rung` left (`qpIn_pending`); the SOC reads it at `dispS`. -/
def qpIn (s : DState σ) : QpIn σ := ⟨s.qp, s.Δ, s.seed, s.haveSeed, s.pending⟩

/-- `take_rung(r)` (S:10966-11007): records the rung; R1 shrinks the radius; R3/R4 set the
pending rung; R2 drops the seed, every other rung seeds from the failed answer; an equality-basis
recompute marks the subproblem stale and drops the carries (EQ-4). -/
def takeRung (cfg : Cfg) (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (s : DState σ) :
    DState σ :=
  let s₁ : DState σ := { s with rungs := insert r s.rungs }
  let s₂ : DState σ :=
    match r with
    | .shrink => { s₁ with Δ := shrunk cfg.Δmax s.Δ }
    | .algebra => { s₁ with pending := some .algebra }
    | .reg => { s₁ with pending := some .reg }
    | .cold => s₁
  let s₃ : DState σ :=
    if r = .cold then { s₂ with haveSeed := false } else { s₂ with seed := q.seed, haveSeed := true }
  match e with
  | some b => { s₃ with eqb := b, stale := true, haveSeed := false }
  | none => s₃

/-- The non-finite rollback's writes (S:9579-9604), from the snapshot `r`: restores `x, ev, λ`,
shrinks the snapshot's radius, `rej := r.rej + 1`, `counted := r.counted`, marks stale, disarms,
swaps the best back (opaque) and retracts the funnel's last judgement. -/
def rollbackState (cfg : Cfg) (r : Snap σ) (b : σ.Best) (s : DState σ) : DState σ :=
  { s with x := r.x, ev := r.ev, lamE := r.lamE, lamI := r.lamI, Δ := shrunk cfg.Δmax r.Δ,
           rej := r.rej + 1, counted := r.counted, stale := true, rollback := none, best := b,
           funnel := FunnelSt.retract s.funnel }

end States

/-! ## 11. Named guard quantities (the label table's "Named quantities") -/

section Guards

variable {σ : Sig}

/-- `rb`: the rollback admission at S:9566-9567. The code reads
`rejection_hits_floor(rollback.delta, rollback.step_inf)`, which is `shrink_hits_floor(rollback.delta)`
with `sqp.trust_region_shrink_to_step` off (its default, the only value modelled; S:12631-12644). -/
def RB (cfg : Cfg) (s : DState σ) : Prop :=
  ∃ r, s.rollback = some r ∧ s.fs = none ∧ ¬ shrinkHitsFloor cfg.Δmin r.Δ

/-- `T`, without the stop terms: `converged ∨ limit ∨ iter + restoration_iters ≥ eff_max_iter`
(S:10126-10173). -/
def iterLimit (cfg : Cfg) (s : DState σ) : Prop := cfg.maxIter ≤ s.iter + s.spentResto

/-- `stopT := (st.interrupted ∨ token_stop) ∧ ¬converged` (S:10174). -/
def StopT (s : DState σ) (a : Ans σ) : Prop :=
  a.converged = false ∧ (s.latch.intr = true ∨ a.token = true)

/-- `T` (S:10126-10173). -/
def ExitT (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.converged = true ∨ StopT s a ∨ a.limit.isSome ∨ iterLimit cfg s

/-- `pred ≤ 100·ε·max(1, |f|)` for a non-NaN `pred` (S:1373-1374). `std::max(1.0, NaN)` is `1.0`;
an infinite `f` makes the right side `+inf`. -/
def noiseOK (eps : ℝ) (f : Rd) (p : EReal) : Prop :=
  match f.fin, f with
  | some fr, _ => p ≤ ((100 * eps * max 1 |fr| : ℝ) : EReal)
  | none, .nan => p ≤ ((100 * eps : ℝ) : EReal)
  | none, .val _ => True

/-- The trust-region floor exit `within(feasTol) ∧ pred ≤ 100·ε·max(1, |f|)` (S:1371-1375;
FP-8), negation-safe. `std::max(1.0, NaN) = 1.0`; an infinite `f` gives an infinite floor. -/
def FloorExit (cfg : Cfg) (within : Bool) (f pred : Rd) : Prop :=
  within = true ∧ ∃ p : EReal, pred = .val p ∧ noiseOK cfg.machEps f p

/-- `subproblem_failure_at_feasible_point` (S:12612-12616, 1366-1369). -/
def FF (cfg : Cfg) (q : QpOut σ) (within : Bool) : Prop :=
  cfg.role = .main ∧ (q.status = .numError ∨ q.status = .iterLimit) ∧ within = true

/-- `next_rung()` at a state (S:10948-10963). -/
def nextRung (s : DState σ) (q : QpOut σ) (a : Ans σ) : Option Rung :=
  chooseRung ⟨s.rungs, q.cuts, a.warmNonempty, q.walkOwns, q.depOrZero, a.regDiffers⟩

/-- `NF`: no rung, or a shrink rung at the floor (S:11461-11470). -/
def NF (cfg : Cfg) (s : DState σ) (r : Option Rung) : Prop :=
  r = none ∨ (r = some .shrink ∧ shrinkHitsFloor cfg.Δmin s.Δ)

/-- `LT`: `ladder_exit_is_terminal` (S:11182-11187). -/
def LT (cfg : Cfg) (s : DState σ) (q : QpOut σ) (within : Bool) : Prop :=
  cfg.role = .sub ∨ (FF cfg q within ∧ q.fallback = false) ∨ ¬ admissible cfg s

/-- `E1g` (S:11188-11193). -/
def E1g (cfg : Cfg) (s : DState σ) (a : Ans σ) (r : Rung) : Prop :=
  LT cfg s a.qs a.within ∧ cfg.stopPhase = false ∧ a.qs.walkOwns = true ∧
    s.qpFail < cfg.maxFail ∧ a.qs.p.isSome ∧ nextRung s a.qs a = some r ∧
    ¬ (r = .shrink ∧ shrinkHitsFloor cfg.Δmin s.Δ)

/-- The answer routed on after the elastic test: the projected ladder answer when the route was
entered and the ladder was usable (E3, S:11265-11268), else the dispatch answer. -/
def qsE (a : Ans σ) : QpOut σ := if a.eg = true ∧ a.lad.usable = true then a.lad.proj else a.qs

/-- INTERFACE (bounds re-pin, Part B; Part C instantiates it). The answer the verdict pipeline
routes on. In Part B it is `qsE a`, the 0.2.1 routed answer; Part C re-points it. Part B reads only
its `p`, `regionLimited` and `seed`. -/
def qsV (_cfg : Cfg) (_s : DState σ) (a : Ans σ) : QpOut σ := qsE a

/-- NEW (BX-6, F1 of the bounds re-pin). The step the driver judges: the clamp of the trial, minus
`x`. Over ℝ, `x + stepP σ x v = σ.clamp (x + v)`. In IEEE the code's `p'_i = fl(bound − x_i)` on a
clamped coordinate, so `x_trial − x = p'` holds only up to half an ulp of `bound − x_i` (gap
B-G1). -/
def stepP (σ : Sig) (x v : Vec σ.n) : Vec σ.n := σ.clamp (x + v) - x

/-- NEW. `step_changed` (S:1436-1437 at `af040ad00`) over ℝ: the clamp moved the trial. In IEEE a
snap of an unclamped coordinate sets `point_changed`, not `step_changed` (gap B-G2). -/
def Chg (σ : Sig) (x v : Vec σ.n) : Prop := σ.clamp (x + v) ≠ x + v

/-- NEW. The main trial point: `x` itself when the projection block zeroed the step, else the
clamp (S:11871-11885 at `af040ad00`). `z` is the RECORDED bit `Ans.zeroed`; Part C ties it to the
code's guard (QP-17). -/
def xTrialB (σ : Sig) (z : Bool) (x v : Vec σ.n) : Vec σ.n := if z then x else σ.clamp (x + v)

/-- `elastic_applied` (S:10790, 11267): a fallback report, or E3. -/
def elasticApplied (a : Ans σ) : Bool := a.qs.fallback || (a.eg && a.lad.usable)

/-- `elastic_weight_exhausted` (S:10794, 11268): only this major's own usable ladder. -/
def weightExh (a : Ans σ) : Bool := a.eg && a.lad.usable && a.lad.weightExh

/-- The failure-step pre-gate (S:11374-11379). -/
def F1pre (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  cfg.qpFailureStep = true ∧ a.qs.walkOwns = true ∧ s.fs = none ∧ a.qs.certRefusals = false ∧
    retryable a.qs a.inBoxTol ∧ ∃ v, a.qs.p = some v ∧ 0 < ‖v‖

/-- The failure-step gate `pred > 0 ∨ (h_old > feasTol ∧ h_trial ≤ 0.5·h_old)` (S:11387-11388;
FP-13), with `h_old = row.violation_l1`. `pred` is the RECORDED `predF1`, the predicted decrease
of the PROJECTED step (BX-7; S:11660-11667 at `af040ad00`). -/
def F1gate (cfg : Cfg) (hOld : Rd) (a : Ans σ) : Prop :=
  a.predF1.gtR 0 ∨
    (hOld.gtR cfg.feasTol ∧ ∃ x y : ℝ, hOld.fin = some x ∧ a.evF1.h.fin = some y ∧ y ≤ x / 2)

/-- The failure-step judge context (S:11390-11396); `pred` is the RECORDED `predF1` (BX-7). -/
def f1Ctx (s₂ : DState σ) (hOld : Rd) (a : Ans σ) : JCtx :=
  ⟨s₂.ev.f, a.evF1.f, hOld, a.evF1.h, a.predF1, s₂.rej⟩

/-- The zero-step test (S:11590-11592; FP-7). It needs `p = some v`, so the model never
zero-accepts a non-finite step. The code's test reads `step_norm = lpNorm<Infinity>` (S:11285),
whose `PropagateFast` `maxCoeff` has undefined NaN semantics. That read is safe on `optimal`
because QP-15 is enforced by code since 69dd2182c: the answer guard (S:10893) demotes a mis-sized or
non-finite optimal answer to `numError` before S:11285, so the model's reading is faithful.
[reviewed 2026-12-16: review fix 3; QP-15 status updated at the 907091f84 re-pin] -/
def ZeroStep (cfg : Cfg) (q : QpOut σ) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖

/-- The main judge context (S:11562-11569): `f_old` is `st.ev.f` after any B2 move, `h_old` is
the measured `row.violation_l1` (before B2: design §2.2's B2 hazard, kept as the code has it).
`pred` is the RECORDED `predT`, the predicted decrease of the projected (or zeroed) step (BX-7;
S:11894-11895 at `af040ad00`). -/
def mainCtx (s₁ s₂ : DState σ) (a : Ans σ) : JCtx :=
  ⟨s₂.ev.f, a.evT.f, s₁.ev.h, a.evT.h, a.predT, s₂.rej⟩

/-- The verdict micro-steps of S:11616-11937, as one function of the post-optimal state. Output:
the final verdict, the first verdict's reject cause, the funnel state after every judge call,
whether the SOC (A3) or the slack reset (A6) was applied, and the trial point, values and
context the commit reads. -/
structure VOut (σ : Sig) where
  v : Verdict
  rc : Cause
  F : FunnelSt
  socApplied : Bool
  srAdmitted : Bool
  xT : Option (Vec σ.n)
  evT : Vals σ
  ctx : JCtx

/-- The first verdict (S:11616-11622): zero-elastic exhaustion → restore; zero step → an
unjudged f-accept; otherwise `judge`. With the reject cause and the funnel after the call. -/
def firstV (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Verdict × Cause × FunnelSt :=
  if ZeroStep cfg (qsE a) ∧ elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol then
    (.restore, .none, sO.funnel)
  else if ZeroStep cfg (qsE a) then (.acceptF, .none, sO.funnel)
  else judge cfg.K sO.funnel (mainCtx s₁ sO a)

/-- The verdict after the elastic restoration override (S:11647-11661). -/
def v1 (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Verdict :=
  let f := firstV cfg s₁ sO a
  if f.1 = .reject ∧ f.2.1 = .decrease ∧ a.ovr = true then .restore else f.1

/-- The funnel after the unjudged-commit note (S:11664-11668). -/
def F1v (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : FunnelSt :=
  if ZeroStep cfg (qsE a) ∧ ¬ (elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol) then
    FunnelSt.noteUnjudged (firstV cfg s₁ sO a).2.2
  else (firstV cfg s₁ sO a).2.2

/-- The SOC gate (S:11680-11681; SOC-1). -/
def SocGate (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  v1 cfg s₁ sO a = .reject ∧ cfg.soc = true ∧ elasticApplied a = false ∧
    rdLt (mainCtx s₁ sO a).hOld (mainCtx s₁ sO a).hNew ∧ a.evT.finite = true

/-- The verdict pipeline: the first verdict, the override, the unjudged note, the SOC judged with
the ORIGINAL `pred_df` (S:11680-11866, S:11831), and the sub-driver slack reset with its
retraction (S:11880-11937). -/
def verdictPipe (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : VOut σ :=
  let ctx := mainCtx s₁ sO a
  let rc := (firstV cfg s₁ sO a).2.1
  let F₁ := F1v cfg s₁ sO a
  let socCtx : JCtx := { ctx with fNew := a.socA.ev.f, hNew := a.socA.ev.h }
  let js := judge cfg.K F₁ socCtx
  let socRan : Prop := SocGate cfg s₁ sO a ∧ a.socA.status = .optimal ∧ a.socA.p.isSome
  let socApplied : Prop := socRan ∧ accepts js.1 = true
  let v₂ : Verdict := if socApplied then js.1 else v1 cfg s₁ sO a
  let F₂ : FunnelSt := if socRan then js.2.2 else F₁
  let srCtx : JCtx := { ctx with fNew := a.srEv.f, hNew := a.srEv.h }
  let srGate : Prop := v₂ = .reject ∧ rc = .ceiling ∧ ¬ socApplied ∧ cfg.role = .sub ∧
    cfg.slackReset = true ∧ a.evT.finite = true ∧ a.srEv.finite = true
  let jr := judge cfg.K F₂ srCtx
  let srAcc : Prop := srGate ∧ accepts jr.1 = true
  let srAdm : Prop := srAcc ∧ a.srParentOk = true
  { v := if srAdm then jr.1 else v₂
    rc := rc
    F := if srAdm then jr.2.2 else if srAcc then FunnelSt.retract jr.2.2
         else if srGate then jr.2.2 else F₂
    socApplied := decide socApplied
    srAdmitted := decide srAdm
    xT := if srAdm then some a.srX else if socApplied then a.socA.p.map (fun v => σ.clamp (sO.x + v))
          else (qsE a).p.map (xTrialB σ a.zeroed sO.x)
    evT := if srAdm then a.srEv else if socApplied then a.socA.ev else a.evT
    ctx := if srAdm then srCtx else if socApplied then socCtx else ctx }

/-- Label 22's sub-label decision (labels table, row 22). -/
def acceptKind (cfg : Cfg) (sO : DState σ) (a : Ans σ) (o : VOut σ) : AcceptKind :=
  if o.socApplied then .soc
  else if o.srAdmitted then .slackReset
  else if ZeroStep cfg (qsE a) then .zero
  else if sO.fs.isSome ∧ o.rc = .none then .fullStep
  else if o.v = .acceptF then .f else .h

/-- C1, the commit (S:12292-12400): arms the rollback with the pre-growth radius and the current
counters, grows the radius under `trust_region_grows`, moves to the trial, installs the refreshed
bundle (EV-8), sets `λ` unless a failure step, seeds, counts the accept, resets `rej, counted`,
marks stale, leaves the start point. `xC` is the committed point, `seedC` the seed it leaves,
`fail` the failure-step flag, `ctx` the judged context, `feas` "the verdict is h-type".
SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
modelled at their defaults (off); the code also arms `rollback.step_inf` (S:12293), read only
under `shrink_to_step`, and writes `start_of_iteration_radius(Δ)` after the growth (S:12322), the
identity off `trust_region_reset`. -/
def commitState (cfg : Cfg) (s : DState σ) (a : Ans σ) (xC : Vec σ.n) (seedC : σ.Seed)
    (fail : Bool) (binding : Bool) (ctx : JCtx) (feas : Bool) (F : FunnelSt) : DState σ :=
  let grows : Prop := GrowsP cfg.growth fail binding s.Δ ctx.pred (Rd.sub s.ev.f ctx.fNew) feas
  { s with rollback := some ⟨s.x, s.lamE, s.lamI, s.ev, s.Δ, s.rej, s.counted⟩
           Δ := if grows then grow cfg.Δmax s.Δ else s.Δ
           x := xC
           ev := a.evC
           lamE := if fail then s.lamE else a.lamC.1
           lamI := if fail then s.lamI else a.lamC.2
           seed := seedC
           haveSeed := true
           stepsAccepted := s.stepsAccepted + 1
           rej := 0
           counted := 0
           stale := true
           atStart := false
           funnel := F
           latch := pushLatch s.latch a.cb
           iter := s.iter + 1 }

/-- C0, the post-push stop poll (S:12255): the callback latch after this push, or the token. -/
def C0 (s : DState σ) (a : Ans σ) : Prop := (pushLatch s.latch a.cb).intr = true ∨ a.tokC = true

/-- The state at a C0 stop: the judgement retracted, nothing moved (S:12255-12286). -/
def stoppedState (s : DState σ) (a : Ans σ) (F : FunnelSt) : DState σ :=
  { s with funnel := FunnelSt.retract F, latch := pushLatch s.latch a.cb }

/-- A continuing major's loop increment and push latch. -/
def contState (s : DState σ) (a : Ans σ) : DState σ :=
  { s with iter := s.iter + 1, latch := pushLatch s.latch a.cb }

end Guards

/-! ## 12. Restoration as a sub-solve oracle (`restoration-subsolve.md`) -/

section Resto

variable {σ : Sig}

/-- A requester's view of `enter_restoration` (SI:1953-1962; RS-5). -/
inductive RestoResult (σ : Sig)
  | refused (s : DState σ)
  | resumed (s : DState σ)
  | exited (s : DState σ)

/-- RS-1: the entry refusal (S:7339-7369), skipped by the continuation. -/
def RefuseEntry (cfg : Cfg) (s : DState σ) (allRows : Bool) : Prop :=
  allRows = false ∧ (cfg.role = .sub ∨ ¬ admissible cfg s)

/-- RS-2: the budget refusal (S:7370-7386). -/
def RefuseBudget (cfg : Cfg) (s : DState σ) : Prop := cfg.maxIter ≤ s.iter + 1 + s.spentResto

/-- RS-4: the admission writes (S:7387-7402), plus the sub-solve's spend (RS-6, S:7711). -/
def admitState (s : DState σ) (allRows : Bool) (o : SubOut σ) : DState σ :=
  { s with resto := { s.resto with used := true,
                                   entries := if allRows then s.resto.entries
                                              else s.resto.entries + 1 },
           spentResto := s.spentResto + o.spent }

/-- **The restoration claims infeasibility**: the sub-solve ended `optimal`, the violation that it
priced is above twice the feasibility tolerance, and the restored point is not feasible
(S:8570-8583, 8778-8784). A NaN in `pricedFeas` is no claim. The objective at the
restored point has no part in it. -/
def Claims (cfg : Cfg) (o : SubOut σ) : Prop :=
  o.status = .optimal ∧ o.pricedFeas.gtR (2 * cfg.feasTol) ∧ ¬ o.feasR.leR cfg.feasTol

/-- **RS-10: when an answer takes the non-finite exit.** The restored point or its constraint data
(`rowsFin`) are not finite; or only `f` or its gradient is not finite, and the restoration does not
claim infeasibility.

**This is the code AFTER a change that is decided and not merged yet** (2026-12-22). At the code
pins of this module one flag, `kkt_r.finite`, covers both parts, and every answer that is not
finite takes this exit (S:8487). `contracts/restoration-subsolve.md`, row RS-10. -/
def NonFinExit (cfg : Cfg) (o : SubOut σ) : Prop :=
  o.xr = none ∨ o.rowsFin = false ∨ (o.objFin = false ∧ ¬ Claims cfg o)

/-- RS-7: the resume gate (S:8566-8583), with `h_in = constraint_violation_l1(st.ev)` at entry
(S:7489). A resume needs both flags (today one flag, see `NonFinExit`). -/
def ResumeGate (cfg : Cfg) (hIn : Rd) (o : SubOut σ) : Prop :=
  o.xr.isSome ∧ (o.rowsFin = true ∧ o.objFin = true) ∧ o.stopped = false ∧
    (o.feasR.leR cfg.feasTol ∨
      (0 < cfg.rrr ∧ ¬ o.feasR.leR cfg.feasTol ∧ o.boxR.leR cfg.feasTol ∧
        (∃ h hi : ℝ, o.hR.fin = some h ∧ hIn.fin = some hi ∧ h ≤ cfg.rrr * hi) ∧
        (o.status = .numError ∨ o.status = .stalled ∨ (o.status = .workLimit ∧ o.stalled = true) ∨
          (o.status = .optimal ∧ ¬ o.pricedFeas.gtR (2 * cfg.feasTol)))))

/-- RS-8: the resume writes (S:8596-8633; the funnel write re-pinned to `af040ad00`: the re-base
S:8756 → FC:121-137, then, under `dynamic_cast<FunnelStrategy*>`, the floor
`admit_restored_point(h_r)` S:8761-8763 → FC:139-154, so `funnel := admit h_r ∘ resume h_r`). The restored point's `h` is finite here, so `toR`
reads the real value. That is not KM-2 (corrected 2026-12-18, `contracts/README.md` correction
38): a finite bundle does not give a finite `h`, since an l1 sum of finite entries can overflow
(S:678-692). It is the resume gate: the feasible arm bounds every `|cE_i|` and every positive
`cI_j` by `feasTol` (S:8567), and the reduction arm bounds `h_r` by `rrr · h_in` (S:8576).

The latch is the sub's, as on both exits (RS-15; P1 model correction, correction 31,
reviewed 2026-12-16). The phase writes the requester's own `st` in place: a nested callback stop sets
`st.interrupted` and `st.stop_return_best` (S:8088-8091; the forwarder captures `&st`, S:8031), and an
`Interrupted` sub-solve sets `st.interrupted` and `st.token_interrupt` (S:8460-8463). Only the
two exits clear a phase-terminal latch (S:8510-8513, S:8896-8900); the resume path S:8583-8635
writes none of the three fields. So the code resumes with the latch the phase left, and a set
stop ends the solve at the next C0 poll (S:8452-8453, comment: "on a resume the latch ends the
solve at the restored point at the next boundary"). `o.latch` is `st.{interrupted,
token_interrupt, stop_return_best}` at the call's return (`SubOut.latch`), which already
includes whatever the requester held at entry, so it is written as is, not merged. -/
def resumeState (cfg : Cfg) (s : DState σ) (o : SubOut σ) (xr : Vec σ.n) : DState σ :=
  { s with x := xr, ev := o.evr, atStart := false, lamE := 0, lamI := 0,
           funnel := FunnelSt.admit o.hR.toR (FunnelSt.resume cfg.K o.hR.toR s.funnel),
           resto := { s.resto with accAtResume := s.stepsAccepted },
           fs := none, Δ := restartRadius cfg, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
           pending := none, fp := none, stale := true, haveSeed := false, latch := o.latch }

/-- RS-10/RS-11/RS-15: the exit writes (S:8487-8515, 8654-8902). What moves, by branch:
* **kept restored point** (not the non-finite exit, not stopped, and a certified infeasible
  verdict or no worse than the entry): `x := xr` (S:8661), `atStart := false` (S:8663), `λ` from
  the sub's selectors (S:8668-8669); the latch from the sub.
* **no-worse revert** (S:8877-8888: no certified infeasible verdict, not stopped, worse than the
  entry): `x`, `λ` and `atStart` go back to the entry values stashed at S:8657-8660
  (`st.at_start = entry_at_start`, S:8886). The model writes that as "unchanged": the state
  `exitState` receives is the requester's, whose `x`, `λ`, `atStart` the admission writes do
  not touch. Only the latch moves.
* **stopped phase** (`stopped_in_recovery`, S:8465): the revert test is skipped (S:8878), and
  `return_entry_point` (S:8468-8481) puts back `x`, `λ` and `at_start` from the restoration-entry
  stash (S:7446-7452) on both exits (S:8508-8509, S:8894-8895). Also "unchanged"; only the latch
  moves. This holds on the non-finite exit too: its `λ := 0` (S:8494-8495) is undone by the
  stash restore.
* **non-finite exit, not stopped** (S:8487-8515): `λ := 0`, `x` and `atStart` kept. Which answers
  take it is `NonFinExit`, which describes the code after a change that is decided and not merged
  yet: with a missing `f` a claiming restoration takes the general exit above.
`ev` is never updated on an exit (S:8662 sets `ev_lags_x` instead).

**The certified verdict is `status = optimal` and `certified`** (corrected 2026-12-22,
`contracts/README.md` correction 41). `o.status` is the status of the SUB-SOLVE. The code tests the
status that the parent reports, `st.resto.status == kInfeasible` (S:8877), and the only place that
writes it is the arm of a sub-solve that ended `kOptimal` (S:8716-8800), where the certified flag
is set too. The model had `o.status = .infeasible`, which no certified answer has. -/
def exitState (cfg : Cfg) (s : DState σ) (o : SubOut σ) : DState σ :=
  let keep : Prop := o.stopped = false ∧
    (o.status = .optimal ∧ o.certified = true ∨ o.noWorse = true)
  let nonFin : DState σ :=
    if o.stopped = true then { s with latch := o.latch }
    else { s with lamE := 0, lamI := 0, latch := o.latch }
  match o.xr with
  | some xr =>
    if NonFinExit cfg o then nonFin
    else if keep then
      { s with x := xr, lamE := o.lamE, lamI := o.lamI, atStart := false, latch := o.latch }
    else { s with latch := o.latch }
  | none => nonFin

/-- RS-17: the sub-driver's radius options (S:7667-7670): `Δinit := isfinite(Δ) ? max(Δ, restart)
: Δmax`, `Δmax := max(Δmax, Δinit)`, `Δmin` inherited; the role is `sub` and
`stop_phase_on_qp_failure_` is the requester's choice (S:7943). The other option overrides of
RS-17 (`equality_basis`, `qp_mode`, scaling, `return_best`) are not fields of `Cfg`. The
sub-driver re-validates (S:3317-3318). Consumed only by the radius invariant for the sub-driver;
the depth-1 recursion that would run `Major (subCfg …)` is HELD. -/
def subCfg (cfg : Cfg) (Δ : Radius) (stopPhase : Bool) : Cfg :=
  let Δi : Radius := if Δ < ⊤ then max Δ (restartRadius cfg) else cfg.Δmax
  { cfg with role := .sub, stopPhase := stopPhase, Δinit := Δi, Δmax := max cfg.Δmax Δi }

/-- `enter_restoration` (S:7318-8903) as a function of the two sub-solve answers: the first
phase `o₁` and, if R3 fires, the all-rows continuation `o₂` (depth ≤ 1 by construction, RS-13:
the continuation is entered with `allRows = true` and never recurses).

The continuation has no refusal branch (P1 model correction, correction 33, reviewed 2026-12-16). It
skips the entry refusal (S:7344-7345), and its budget refusal (S:7370) is unreachable in the
code: R3's guard (S:8543) requires `iter + 1 + restoration_iters < eff_max_iter`, and the
recursive call tests `iter + 1 + restoration_iters ≥ eff_max_iter` (S:7331, 7370) with the same
`iter` (passed at S:8546) and the same `restoration_iters` (every `fold_phase` of the first call,
S:8142, 8174, 8442, precedes S:8543; nothing between S:8543 and S:7370 writes it). That conjunct
is part of the RECORDED bit `o₁.r3` (`SubOut.r3`, RS-13); in the model's terms it is
`¬ RefuseBudget cfg (admitState s false o₁)`, since `admitState` adds the first call's folded
spend `o₁.spent` and leaves `iter`. -/
def restoStep (cfg : Cfg) (s : DState σ) (o₁ o₂ : SubOut σ) : RestoResult σ :=
  if RefuseEntry cfg s false then .refused s
  else if RefuseBudget cfg s then .refused s
  else
    let s₁ := admitState s false o₁
    match o₁.xr with
    | none => .exited (exitState cfg s₁ o₁)
    | some x₁ =>
      if o₁.rowsFin = true ∧ o₁.r3 = true then
        -- R3: the all-rows continuation (S:8538-8549): no entry refusal, no entry count; its
        -- budget refusal is unreachable (R3's guard has the budget conjunct, recorded in `r3`).
        -- `rowsFin` alone is the rule after the change described at `NonFinExit`; today the code
        -- asks for `kkt_r.finite`, and a missing objective exits before this test
        let s₂ := admitState s₁ true o₂
        match o₂.xr with
        | some x₂ => if ResumeGate cfg s.ev.h o₂ then .resumed (resumeState cfg s₂ o₂ x₂)
                     else .exited (exitState cfg s₂ o₂)
        | none => .exited (exitState cfg s₂ o₂)
      else if ResumeGate cfg s.ev.h o₁ then .resumed (resumeState cfg s₁ o₁ x₁)
      else .exited (exitState cfg s₁ o₁)

/-- The sub-solve's input at the requester. -/
def subIn (cfg : Cfg) (s : DState σ) (cand : Option (Vec σ.n)) (allRows : Bool) : SubIn σ :=
  ⟨s.x, s.ev, cand, allRows, cfg.maxIter - (s.iter + 1 + s.spentResto)⟩

/-- `Resto cfg O s cand r`: restoration from requester state `s` returns `r`, for sub-solve
answers admitted by the `Sub` oracle. The oracle is consulted only past the refusals. The first
phase gets the requester's candidate `cand`; the all-rows continuation gets none: it passes
`RestorationCandidate{nullptr, nullptr}` (S:8546, "a measured candidate's bundle was consumed
above"; P1 model correction, correction 32, reviewed 2026-12-16). -/
def Resto (cfg : Cfg) (O : Oracles σ) (s : DState σ) (cand : Option (Vec σ.n))
    (r : RestoResult σ) : Prop :=
  ∃ o₁ o₂ : SubOut σ, restoStep cfg s o₁ o₂ = r ∧
    (¬ RefuseEntry cfg s false ∧ ¬ RefuseBudget cfg s → O.sub (subIn cfg s cand false) o₁) ∧
    (o₁.r3 = true → O.sub (subIn cfg (admitState s false o₁) none true) o₂)

/-- The requester's outcome sub-label. -/
def RestoResult.kind : RestoResult σ → RestoKind
  | .refused _ => .refused
  | .resumed _ => .resumed
  | .exited _ => .exited

/-- A requester's major outcome (RS-16): resumed continues with the restored state; refused and
exited finish through the requester's arm. -/
def restoOutcome (a : Ans σ) (arm : FinishArm) : RestoResult σ → Outcome σ
  | .refused s' => .term arm (contState s' a)
  | .resumed s' => .cont (contState s' a)
  | .exited s' => .term arm (contState s' a)

end Resto

/-! ## 13. Path states and prefixes of the routing branches -/

section Paths

variable {σ : Sig}

/-- Path prefixes of the label table. `Ptest`: reached the build. -/
def Ptest (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop := a.kf = true ∧ ¬ ExitT cfg s a

/-- `P_qp`: reached the elastic test. -/
def Pqp (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  Ptest cfg s a ∧ a.qf = true ∧ a.s1 = false ∧ a.s2 = false

/-- The state the QP dispatch reads (S:10418-10535): prelude, build and the S:10412 disarm, BEFORE
the S:10537 clear. It still holds the pending rung (R4 read at S:10424-10427, R3 at S:7059).
INVALIDATED BY: a write between S:10412 and the dispatch, or a change to the clear (S:10537). -/
def preDispS (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  qpState (buildState (preludeState cfg s a) a)

/-- The state at the elastic test: `preDispS` followed by the S:10537 clear of the pending
rung. -/
def dispS (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  dispatchState (preDispS cfg s a)

/-- The routing branch is taken (past the elastic route): `¬Eg`, or `Eg` with a usable ladder. -/
def PastElastic (a : Ans σ) : Prop := a.eg = false ∨ (a.s3 = false ∧ a.lad.usable = true)

/-- `P_fail`: the failed-QP routing branch (S:11309). -/
def Pfail (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  Pqp cfg (preludeState cfg s a) a ∧ PastElastic a ∧ (qsE a).status ≠ .optimal

/-- `P_opt` (S:11531). -/
def Popt0 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  Pqp cfg (preludeState cfg s a) a ∧ PastElastic a ∧ (qsE a).status = .optimal

/-- The failure-step judge call (S:11397), if the gate admits it. -/
def f1J (cfg : Cfg) (s : DState σ) (a : Ans σ) : Verdict × Cause × FunnelSt :=
  judge cfg.K (dispS cfg s a).funnel (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)

/-- The failure-step trial was judged (pre-gate and gate passed). -/
def F1judged (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  F1pre cfg (dispS cfg s a) a ∧ F1gate cfg (preludeState cfg s a).ev.h a

/-- `F1g`: judged and accepted (S:11398-11399). -/
def F1g (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  F1judged cfg s a ∧ accepts (f1J cfg s a).1 = true

/-- The funnel after the failure-step attempt: a judged, rejected trial leaves `judge`'s
bookkeeping (`τLast`, `judged`) and an unchanged width. -/
def failFunnel (cfg : Cfg) (s : DState σ) (a : Ans σ) : FunnelSt :=
  if F1judged cfg s a then (f1J cfg s a).2.2 else (dispS cfg s a).funnel

/-- `P_route := P_fail ∧ ¬cs ∧ ¬F1g`. -/
def RouteP (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  Pfail cfg s a ∧ ¬ (cfg.stopPhase = true ∧ a.qs.walkOwns = true) ∧ ¬ F1g cfg s a

/-- `RO` (S:11434-11435). -/
def RO (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  (dispS cfg s a).qpFail < cfg.maxFail ∧ retryable a.qs a.inBoxTol

/-- `NF` with its sub-label (S:11461-11470). -/
def NFat (cfg : Cfg) (s : DState σ) (a : Ans σ) (nr : NoRung) : Prop :=
  let r := nextRung (dispS cfg s a) a.qs a
  (nr = .noRung ∧ r = none) ∨
    (nr = .floor ∧ r = some .shrink ∧ shrinkHitsFloor cfg.Δmin (dispS cfg s a).Δ)

/-- The state after the routed-failure bookkeeping (S:11438-11457): the replay check, `fp`,
`rej+1`, `counted+1`, on the funnel the failure-step attempt left. -/
def routedState (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  let sD := dispS cfg s a
  let replay : Prop := sD.fp = some a.qs.fp
  let rejected : Prop := F1judged cfg s a ∧ ¬ F1g cfg s a
  { sD with qpFail := if ¬ rejected ∧ ¬ replay then sD.qpFail + 1 else sD.qpFail,
            fp := some a.qs.fp, rej := sD.rej + 1, counted := sD.counted + 1,
            funnel := failFunnel cfg s a }

/-- T12's state: no routing bookkeeping (S:11522-11529). -/
def failState (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  { dispS cfg s a with funnel := failFunnel cfg s a }

/-- The post-optimal state (S:11531-11534). -/
def optS (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ := optState (dispS cfg s a)

/-- The verdict pipeline's output at this major. -/
def vOut (cfg : Cfg) (s : DState σ) (a : Ans σ) : VOut σ :=
  verdictPipe cfg (preludeState cfg s a) (optS cfg s a) a

/-- `P_v := P_opt ∧ ¬Z0g` (production: `hand_off_enabled = true`). -/
def Popt (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  Popt0 cfg s a ∧ ¬ (ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true)

/-- The reject branch's bookkeeping before the floor test (S:11964-11965). -/
def rejS (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  { optS cfg s a with rej := (optS cfg s a).rej + 1, counted := (optS cfg s a).counted + 1,
                      funnel := (vOut cfg s a).F }

/-- X1's writes (S:11964-11965, 12030-12038): the reject bookkeeping, then the shrink and the
seed from this major's answer. -/
def shrinkState (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  { rejS cfg s a with Δ := shrunk cfg.Δmax (rejS cfg s a).Δ, seed := (qsE a).seed,
                      haveSeed := true }

end Paths

/-! ## 14. Answer admissibility (path-aware) -/

section AnsOk

variable {σ : Sig}

/-- `AnsOk cfg O s a`: every answer the major's path reads is admitted by its oracle. The build
and the dispatch are read on every path past the exit test; the ladder past `Eg`; the failure-
step trial values under its pre-gate; the main trial values on the optimal branch; the SOC under
its gate. The dispatch and the ladder take the PRE-dispatch input `qpIn (preDispS …)`, which
carries the pending rung (S:10424-10427, S:7059; the clear is S:10537); the SOC takes the
post-dispatch input (S:11706-11722 runs after the clear). Recorded readings carry no constraint
here, except BX-8, a recording convention for `predT` when the routed answer has no step; the
replay checks them. The evaluation points are those of `af040ad00` (bounds re-pin, Part B): the
failure-step trial at `σ.clamp (x + v)` (S:11662), the main trial at `xTrialB` (S:11888). -/
def AnsOk (cfg : Cfg) (O : Oracles σ) (s : DState σ) (a : Ans σ) : Prop :=
  let s₁ := preludeState cfg s a
  let sP := preDispS cfg s a
  let sD := dispS cfg s a
  (Ptest cfg s₁ a → O.build s₁ a.qctx a.qf) ∧
  (Pqp cfg s₁ a → O.qp (qpIn sP) a.qs) ∧
  (Pqp cfg s₁ a ∧ a.eg = true ∧ a.s3 = false → O.lad (qpIn sP) a.qs a.lad) ∧
  (Pfail cfg s a ∧ F1pre cfg sD a → ∀ v, a.qs.p = some v →
    O.ev .values (σ.clamp (sD.x + v)) a.evF1) ∧
  (Popt0 cfg s a → ∀ v, (qsV cfg s a).p = some v →
    O.ev .values (xTrialB σ a.zeroed sD.x v) a.evT) ∧
  (Popt cfg s a ∧ SocGate cfg s₁ (optS cfg s a) a → O.soc (qpIn sD) a.socA) ∧
  (Popt0 cfg s a → (qsV cfg s a).p = none → a.predT.fin = none)

end AnsOk

/-! ## 15. The per-major relation `Major` (one constructor per leaf) -/

section Major

variable {σ : Sig}

/-- `Major cfg O c s r`: one major from state `s` ends in leaf `c` with outcome `r`. Every
constructor: (i) names its label and push site, (ii) carries its anchor range, (iii) says in one
line what code change invalidates it (condition 2). The guard is the label table's guard, over
the answers `a` (admitted by `AnsOk`) and the intermediate states. -/
inductive Major (cfg : Cfg) (O : Oracles σ) : Leaf → DState σ → Outcome σ → Prop
  /-- **N1, label `ROLLBACK/MEASURE`** (push S:9579; caller S:9626; lambda S:9565-9605).
  Guard `¬kf ∧ rb`. INVALIDATED BY: a change to the rollback admission (S:9566-9567) or to the
  restored fields (S:9580-9604). SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes the admission and the written radius. -/
  | rollbackMeasure (s : DState σ) (a : Ans σ) (r : Snap σ) (b : σ.Best)
      (hok : AnsOk cfg O s a) (hkf : a.kf = false) (hr : s.rollback = some r)
      (hrb : RB cfg s) :
      Major cfg O (.rollback .measure) s (.cont (contState (rollbackState cfg r b s) a))
  /-- **T1, label `NONFINITE_ITERATE`** (push S:9635; S:9629-9693 → arm S:12402-12412).
  Guard `¬kf ∧ ¬rb`. Sub-label `/START` iff `at_start_point(st)`, which reads `st.at_start`
  (S:13389) at S:9632: the major-start state's `atStart` (nothing before S:9632 writes it).
  INVALIDATED BY: a new recovery for a non-finite iterate before S:9629, or a write of
  `at_start` before S:9632. SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes `rb` (S:9567). -/
  | nonfiniteIterate (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a) (hkf : a.kf = false)
      (hrb : ¬ RB cfg s) :
      Major cfg O (.nonfiniteIterate s.atStart) s (.term .manual (contState s a))
  /-- **T3, label `STOP/EXIT_TEST`** (push S:10165 in `stop_exit` S:10162-10167; caller S:10175).
  Guard `kf ∧ T ∧ stopT`. INVALIDATED BY: a change to the exit-test order (S:10171-10175). -/
  | stopExitTest (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a) (hkf : a.kf = true)
      (hT : StopT (preludeState cfg s a) a) :
      Major cfg O (.stop .exitTest) s (.term .current (contState (preludeState cfg s a) a))
  /-- **T2/T4, label `FINISH_TEST`** (push S:10179; S:10171-10232 → arms S:12413-12454).
  Guard `kf ∧ T ∧ ¬stopT`; sub-label `/CONVERGED` or the first limit. INVALIDATED BY: a new limit
  flag or a re-ordering of S:10189-10200. -/
  | finishTest (s : DState σ) (a : Ans σ) (k : FinishKind) (hok : AnsOk cfg O s a)
      (hkf : a.kf = true) (hT : ExitT cfg (preludeState cfg s a) a)
      (hst : ¬ StopT (preludeState cfg s a) a)
      (hk : k = if a.converged = true then .converged
                else match a.limit with
                  | some l => .limit l a.budgetBest
                  | none => .limit .iter a.budgetBest) :
      Major cfg O (.finishTest k) s
        (.term (if a.converged = false ∧ a.budgetBest = true then .budgetBest else .current)
          (contState (preludeState cfg s a) a))
  /-- **T5, label `HF_CERT`** (push S:10370; S:10352-10372, 13406-13462). Guard
  `P_test ∧ ¬qf ∧ hf`. INVALIDATED BY: a change to the certificate's gates (S:13409-13426). -/
  | hfCert (s : DState σ) (a : Ans σ) (lam : Vec σ.me × Vec σ.mi) (hok : AnsOk cfg O s a)
      (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = false) (hhf : a.hf = some lam) :
      Major cfg O .hfCert s
        (.term .current (contState { buildState (preludeState cfg s a) a with
                                       lamE := lam.1, lamI := lam.2 } a))
  /-- **N2, label `ROLLBACK/SUBPROBLEM`** (push S:9579; caller S:10374). Guard
  `P_test ∧ ¬qf ∧ ¬hf ∧ rb`, at the post-build state (B2 may have moved `x` first). INVALIDATED
  BY: as N1, or a change to the subproblem guard order (S:10352-10375). SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes the admission and the written radius. -/
  | rollbackSubproblem (s : DState σ) (a : Ans σ) (r : Snap σ) (b : σ.Best)
      (hok : AnsOk cfg O s a) (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = false)
      (hhf : a.hf = none) (hr : (buildState (preludeState cfg s a) a).rollback = some r)
      (hrb : RB cfg (buildState (preludeState cfg s a) a)) :
      Major cfg O (.rollback .subproblem) s
        (.cont (contState (rollbackState cfg r b (buildState (preludeState cfg s a) a)) a))
  /-- **T6, label `NONFINITE_SUBPROBLEM`** (push S:10408; S:10377-10409 → S:12488-12493).
  Guard `P_test ∧ ¬qf ∧ ¬hf ∧ ¬rb`. Sub-label `/START` iff `at_start_point(st)` = `st.at_start`
  (S:13389) read at S:10378, at the post-build state. INVALIDATED BY: as N2, or a write of
  `at_start` before S:10378. SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes `rb` (S:9567). -/
  | nonfiniteSubproblem (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = false) (hhf : a.hf = none)
      (hrb : ¬ RB cfg (buildState (preludeState cfg s a) a)) :
      Major cfg O (.nonfiniteSubproblem (buildState (preludeState cfg s a) a).atStart) s
        (.term .qpFailure (contState (buildState (preludeState cfg s a) a) a))
  /-- **T7, label `STOP/BUILD`** (push S:10165; caller S:10415 → S:10244-10252). Guard
  `P_test ∧ qf ∧ s1`. INVALIDATED BY: moving the engine-flag poll (S:10414). -/
  | stopBuild (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = true) (hs : a.s1 = true) :
      Major cfg O (.stop .build) s
        (.term .current (contState (qpState (buildState (preludeState cfg s a) a)) a))
  /-- **T7, label `STOP/DISPATCH`** (push S:10165; caller S:10628). Guard
  `P_test ∧ qf ∧ ¬s1 ∧ s2`. INVALIDATED BY: moving the poll at S:10627. -/
  | stopDispatch (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = true) (hs1 : a.s1 = false)
      (hs : a.s2 = true) :
      Major cfg O (.stop .dispatch) s
        (.term .current
          (contState (dispS cfg s a) a))
  /-- **T7, label `STOP/LADDER`** (push S:10165; caller S:11107). Guard `P_qp ∧ Eg ∧ s3`.
  INVALIDATED BY: moving the poll at S:11106. -/
  | stopLadder (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true) (hs : a.s3 = true) :
      Major cfg O (.stop .ladder) s
        (.term .current
          (contState (dispS cfg s a) a))
  /-- **E1, label `LADDER_RUNG/<r>`** (push S:11209; S:11182-11212, `take_rung` S:10966-11007).
  Guard `P_el ∧ ¬U ∧ E1g`. Writes `qpFail+1, rej+1, counted+1` (no replay check), then
  `take_rung`. INVALIDATED BY: a change to `ladder_exit_is_terminal` (S:11182-11187) or the
  rung gate (S:11188-11193). -/
  | ladderRung (s : DState σ) (a : Ans σ) (r : Rung) (hok : AnsOk cfg O s a)
      (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true) (hs3 : a.s3 = false)
      (hU : a.lad.usable = false)
      (hE1 : E1g cfg (dispS cfg s a) a r) :
      Major cfg O (.ladderRung r) s
        (.cont (contState
          (takeRung cfg r a.qs a.eqbRung
            (let sD := dispS cfg s a
             { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 }))
          a))
  /-- **T8, label `LADDER_FEASIBLE_EXIT`** (push S:11224; S:11221-11226). Guard
  `P_el ∧ ¬U ∧ ¬E1g ∧ ff ∧ ¬fallback`. INVALIDATED BY: the feasible-point rule (S:12612-12616). -/
  | ladderFeasibleExit (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true) (hs3 : a.s3 = false)
      (hU : a.lad.usable = false)
      (hE1 : ∀ r, ¬ E1g cfg (dispS cfg s a) a r)
      (hff : FF cfg a.qs a.within) (hfb : a.qs.fallback = false) :
      Major cfg O .ladderFeasibleExit s
        (.term .qpFailure
          (contState (dispS cfg s a) a))
  /-- **E2, label `LADDER_RESTORATION/<o>`** (push S:11253; S:11227-11262). Guard
  `P_el ∧ ¬U ∧ ¬E1g ∧ ¬(ff ∧ ¬fallback)`. The candidate is `clamp(x + p_elastic)` when
  `restoration_elastic_seed` and `p_elastic ≠ 0` (S:11148-11163). INVALIDATED BY: a change to the
  requester's candidate or to `enter_restoration`'s outcome split (RS-5). -/
  | ladderRestoration (s : DState σ) (a : Ans σ) (res : RestoResult σ) (hok : AnsOk cfg O s a)
      (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true) (hs3 : a.s3 = false)
      (hU : a.lad.usable = false)
      (hE1 : ∀ r, ¬ E1g cfg (dispS cfg s a) a r)
      (hff : ¬ (FF cfg a.qs a.within ∧ a.qs.fallback = false))
      (hR : Resto cfg O (dispS cfg s a)
              (if cfg.elasticSeed = true then
                 a.lad.pE.bind (fun v => if ‖v‖ = 0 then none else some (σ.clamp
                   ((dispS cfg s a).x + v)))
               else none) res) :
      Major cfg O (.ladderRestoration res.kind (decide (cfg.elasticSeed = true ∧
          ∃ v, a.lad.pE = some v ∧ ‖v‖ ≠ 0))) s
        (restoOutcome a .restorationSeed res)
  /-- **T9, label `CURVATURE_SWITCH`** (push S:11343; S:11337-11345). Guard `P_fail ∧ cs`.
  INVALIDATED BY: a change to `stop_phase_on_qp_failure_`'s use (S:11337). -/
  | curvatureSwitch (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Pfail cfg s a) (hcs : cfg.stopPhase = true ∧ a.qs.walkOwns = true) :
      Major cfg O .curvatureSwitch s
        (.term .qpFailure
          (contState (dispS cfg s a) a))
  /-- **F1, label `FAILURE_STEP/<v>·<sfx>`** (push S:11408; S:11373-11410 → commit S:12243-12401).
  Guard `P_fail ∧ ¬cs ∧ F1g`. On `·COMMIT`: C1 with `failureStep` (λ kept, no growth, TRH:41).
  On `·STOPPED`: C0. The committed point is the clamp `σ.clamp (x + v)` (S:11656-11658 at
  `af040ad00`). INVALIDATED BY: any change to the failure-step commit (the gate
  S:11374-11388 or the commit's failure-step branches S:12313, 12367). -/
  | failureStep (s : DState σ) (a : Ans σ) (v : Vec σ.n) (sfx : Suffix)
      (hok : AnsOk cfg O s a) (hP : Pfail cfg s a)
      (hcs : ¬ (cfg.stopPhase = true ∧ a.qs.walkOwns = true))
      (hF1 : F1g cfg s a) (hp : a.qs.p = some v)
      (hsfx : sfx = if C0 (dispS cfg s a) a then .stopped else .commit) :
      Major cfg O (.failureStep (f1J cfg s a).1 sfx) s
        (let sF := { dispS cfg s a with qpFail := 0, rungs := ∅, pending := none, fp := none }
         if sfx = .stopped then .term .commitStopped (stoppedState sF a (f1J cfg s a).2.2)
         else .cont (commitState cfg sF a (σ.clamp ((dispS cfg s a).x + v)) a.qs.seed true
                      a.qs.regionLimited (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)
                      (decide ((f1J cfg s a).1 = .acceptH)) (f1J cfg s a).2.2))
  /-- **T10, label `FLOOR_EXIT_ROUTED/<nr>`** (push S:11482; S:11469-11484 → kStalled
  S:12471-12473). Guard `P_route ∧ RO ∧ NF ∧ fe(πr)`. INVALIDATED BY: a change to the floor-exit
  predicate (S:1371-1375) or to the routed-failure gate (S:11434-11470). -/
  | floorExitRouted (s : DState σ) (a : Ans σ) (nr : NoRung) (hok : AnsOk cfg O s a)
      (hP : RouteP cfg s a) (hRO : RO cfg s a)
      (hNF : NFat cfg s a nr)
      (hfe : FloorExit cfg a.within (dispS cfg s a).ev.f
               (if a.qs.p.isSome then a.predFl else .nan)) :
      Major cfg O (.floorExitRouted nr) s (.term .qpFailure (contState (routedState cfg s a) a))
  /-- **T11, label `FEASIBLE_FAILURE_EXIT/<nr>`** (push S:11490; S:11488-11492). Guard
  `P_route ∧ RO ∧ NF ∧ ¬fe ∧ ff`. INVALIDATED BY: as T10, or the feasible-point rule. -/
  | feasibleFailureExit (s : DState σ) (a : Ans σ) (nr : NoRung) (hok : AnsOk cfg O s a)
      (hP : RouteP cfg s a) (hRO : RO cfg s a) (hNF : NFat cfg s a nr)
      (hfe : ¬ FloorExit cfg a.within
               (dispS cfg s a).ev.f
               (if a.qs.p.isSome then a.predFl else .nan))
      (hff : FF cfg a.qs a.within) :
      Major cfg O (.feasibleFailureExit nr) s
        (.term .qpFailure (contState (routedState cfg s a) a))
  /-- **F3, label `ROUTED_RESTORATION/<o>/<nr>`** (push S:11504; S:11493-11514). Guard
  `P_route ∧ RO ∧ NF ∧ ¬fe ∧ ¬ff`; no candidate. INVALIDATED BY: as T10, or a change to
  `enter_restoration` (v0.2.1 hand-back gates). -/
  | routedRestoration (s : DState σ) (a : Ans σ) (nr : NoRung) (res : RestoResult σ)
      (hok : AnsOk cfg O s a) (hP : RouteP cfg s a) (hRO : RO cfg s a) (hNF : NFat cfg s a nr)
      (hfe : ¬ FloorExit cfg a.within
               (dispS cfg s a).ev.f
               (if a.qs.p.isSome then a.predFl else .nan))
      (hff : ¬ FF cfg a.qs a.within)
      (hR : Resto cfg O (routedState cfg s a) none res) :
      Major cfg O (.routedRestoration res.kind nr) s
        (restoOutcome a .restorationQp res)
  /-- **F2, label `ROUTED_RUNG/<r>[/REPLAY]`** (push S:11516; S:11434-11461, 11516-11520). Guard
  `P_route ∧ RO ∧ ¬NF`. Writes the replay check (`qpFail+1` unless a replay or a rejected failure
  step), `rej+1, counted+1`, `fp`, then `take_rung`. INVALIDATED BY: a change to the replay
  guard (S:11438-11447) or `take_rung`. -/
  | routedRung (s : DState σ) (a : Ans σ) (r : Rung) (hok : AnsOk cfg O s a)
      (hP : RouteP cfg s a) (hRO : RO cfg s a)
      (hr : nextRung (dispS cfg s a) a.qs a
              = some r)
      (hfl : ¬ (r = .shrink ∧ shrinkHitsFloor cfg.Δmin
               (dispS cfg s a).Δ)) :
      Major cfg O (.routedRung r (decide ((dispatchState (qpState
          (buildState (preludeState cfg s a) a))).fp = some a.qs.fp))) s
        (.cont (contState (takeRung cfg r a.qs a.eqbRung (routedState cfg s a)) a))
  /-- **T12, label `FAILURE_EXIT`** (push S:11523; S:11522-11529 → S:12455-12514). Guard
  `P_route ∧ ¬RO`. INVALIDATED BY: a change to the routed-failure gate (S:11434-11435). -/
  | failureExit (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a) (hP : RouteP cfg s a)
      (hRO : ¬ RO cfg s a) :
      Major cfg O .failureExit s
        (.term .qpFailure
          (contState (failState cfg s a) a))
  /-- **Z0, label `EQB_HANDOFF_ZERO`** (push S:11606; S:11598-11608). Guard `P_opt ∧ Z0g`: hands
  off, drops carries, marks stale; no move, no radius, funnel, `rej` change (EQ-3). INVALIDATED BY:
  any change to the hand-off condition or a move added to it. -/
  | eqbHandoffZero (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a)
      (hP : Popt0 cfg s a) (hZ : ZeroStep cfg (qsE a)) (hon : a.eqbOn = true) (hsus : a.eqbSuspect = true) :
      Major cfg O .eqbHandoffZero s
        (.cont (contState { optS cfg s a with eqb := a.eqbZ, haveSeed := false, stale := true } a))
  /-- **X1, label `REJECT_SHRINK/<cause>[/ELASTIC]`** (push S:12030; S:11954-12041). Guard
  `P_v ∧ v = reject ∧ ¬fl`. Writes `rej+1, counted+1`, then `Δ := shrunk(Δ)`, the seed. The QN
  pair (S:11973-11990) is engine state. INVALIDATED BY: a change to the reject branch's order
  (S:11964-12035) or the shrink. SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes the floor test (S:11997) and the
  shrink (S:12035). -/
  | rejectShrink (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a) (hP : Popt cfg s a)
      (hv : (vOut cfg s a).v = .reject) (hfl : ¬ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ) :
      Major cfg O (.rejectShrink (vOut cfg s a).rc (elasticApplied a)) s
        (.cont (contState (shrinkState cfg s a) a))
  /-- **T13, label `FLOOR_EXIT_REJECT`** (push S:12003; S:11997-12005). Guard
  `P_v ∧ v = reject ∧ fl ∧ fe(pred_df)`. INVALIDATED BY: the floor-exit predicate or the floor
  test (S:11997). SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes the floor test (S:11997). -/
  | floorExitReject (s : DState σ) (a : Ans σ) (hok : AnsOk cfg O s a) (hP : Popt cfg s a)
      (hv : (vOut cfg s a).v = .reject) (hfl : shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ)
      (hfe : FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred) :
      Major cfg O .floorExitReject s (.term .qpFailure (contState (rejS cfg s a) a))
  /-- **X2, label `FLOOR_RESTORATION/<o>`** (push S:12020; S:12006-12028). Guard
  `P_v ∧ v = reject ∧ fl ∧ ¬fe`; candidate `x_trial`. INVALIDATED BY: as T13, or the v0.2.1
  restoration hand-back. SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
  modelled at their defaults (off); `shrink_to_step` changes the floor test (S:11997). -/
  | floorRestoration (s : DState σ) (a : Ans σ) (res : RestoResult σ) (hok : AnsOk cfg O s a)
      (hP : Popt cfg s a) (hv : (vOut cfg s a).v = .reject)
      (hfl : shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ)
      (hfe : ¬ FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred)
      (hR : Resto cfg O (rejS cfg s a) (vOut cfg s a).xT res) :
      Major cfg O (.floorRestoration res.kind) s
        (restoOutcome a .restorationQp res)
  /-- **X3, label `RESTORE_VERDICT/<why>/<o>`** (push S:12065; S:12044-12072). Guard
  `P_v ∧ v = restore`; candidate `x_trial` unless zero-elastic exhaustion. INVALIDATED BY: a
  change to the verdict rewrites (S:11616-11661) or the restoration hand-back. -/
  | restoreVerdict (s : DState σ) (a : Ans σ) (why : RestoreWhy) (res : RestoResult σ)
      (hok : AnsOk cfg O s a) (hP : Popt cfg s a) (hv : (vOut cfg s a).v = .restore)
      (hwhy : why = if ZeroStep cfg (qsE a) ∧ elasticApplied a = true ∧
                        (preludeState cfg s a).ev.h.gtR cfg.feasTol then .zeroElastic
                    else if (vOut cfg s a).rc = .decrease then .override else .signature)
      (hR : Resto cfg O { optS cfg s a with funnel := (vOut cfg s a).F }
              (if why = .zeroElastic then none else (vOut cfg s a).xT) res) :
      Major cfg O (.restoreVerdict why res.kind) s
        (restoOutcome a .restorationQp res)
  /-- **A1–A6, label `ACCEPT/<k>·<sfx>`** (push S:12074 → commit S:12243-12401). Guard
  `P_v ∧ v ∈ {AccF, AccH}`; `·STOPPED` iff C0. INVALIDATED BY: a change to the commit
  (S:12292-12400), the C0 poll (S:12255), or the verdict pipeline (S:11616-11937). -/
  | accept (s : DState σ) (a : Ans σ) (xC : Vec σ.n) (sfx : Suffix) (hok : AnsOk cfg O s a)
      (hP : Popt cfg s a) (hv : accepts (vOut cfg s a).v = true)
      (hx : (vOut cfg s a).xT = some xC)
      (hsfx : sfx = if C0 (optS cfg s a) a then .stopped else .commit) :
      Major cfg O (.accept (acceptKind cfg (optS cfg s a) a (vOut cfg s a)) sfx) s
        (if sfx = .stopped then .term .commitStopped (stoppedState (optS cfg s a) a (vOut cfg s a).F)
         else .cont (commitState cfg (optS cfg s a) a xC
                      (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
                      (qsE a).regionLimited (vOut cfg s a).ctx
                      (decide ((vOut cfg s a).v = .acceptH)) (vOut cfg s a).F))

end Major

/-! ## 16. Runs, the initial state, and the type of `runMajor` -/

section Runs

variable {σ : Sig}

/-- One continuing major, whatever its leaf. -/
def Step (cfg : Cfg) (O : Oracles σ) (s s' : DState σ) : Prop := ∃ c, Major cfg O c s (.cont s')

/-- Reachability through continuing majors. -/
def Reach (cfg : Cfg) (O : Oracles σ) : DState σ → DState σ → Prop :=
  Relation.ReflTransGen (Step cfg O)

/-- The initial radius (W1/W2, S:6190-6193): `Δinit`, or on a warm ingest with
`warm.tr_radius ≥ 0` the clamp `std::clamp(w, Δmin, Δinit) = max Δmin (min w Δinit)`.
SCOPE: the experimental keys `sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset` are
modelled at their defaults (off); S:6194 then writes `start_of_iteration_radius(Δ)`, the
identity off `trust_region_reset`. -/
def InitRadius (cfg : Cfg) (Δ : Radius) : Prop :=
  Δ = cfg.Δinit ∨ (cfg.warmIngest = true ∧ ∃ w : Radius, Δ = max ((cfg.Δmin : ℝ) : Radius) (min w cfg.Δinit))

/-- The state `prepare_solve` hands the first major (S:5122-5577 defaults; W1/W2): no major run,
no restoration, nothing accepted, no snapshot, no full-step mode, the funnel not started.

The last conjunct, `funnel.full = false`, was added by the decision on notes §7 correction 8,
option (A), 2026-12-16. It rests on CONSTRUCTION, not on `reset`: S:4473-4477 builds one fresh
strategy per `solve()` call (`make_strategy()` if supplied, else `std::make_unique<FunnelStrategy>()`),
and FH:472 initialises `full_step_ = false`. Since `5b7da3e57` `FunnelStrategy::reset()` also
clears `full_step_` (FC:31-34), which closes the code item recorded on 2026-12-16 (notes §7 item 8).
The conjunct still rests on construction: the first `reset` runs in the first major, after the
state `Init` describes. SCOPE: the conjunct holds for the default
strategy, and for a caller-supplied `make_strategy` only if the factory returns a fresh
`FunnelStrategy` (the model fixes `strategy = FunnelStrategy` anyway, design §2.2). -/
def Init (cfg : Cfg) (s : DState σ) : Prop :=
  s.iter = 0 ∧ InitRadius cfg s.Δ ∧ s.resto.entries = 0 ∧ s.resto.accAtResume = 0 ∧
    s.resto.used = false ∧ s.stepsAccepted = 0 ∧ s.spentResto = 0 ∧ s.rollback = none ∧
    s.fs = none ∧ s.started = false ∧ s.rej = 0 ∧ s.counted = 0 ∧ s.qpFail = 0 ∧ s.rungs = ∅ ∧
    s.pending = none ∧ s.fp = none ∧ s.atStart = true ∧ s.funnel.full = false

/-- The TYPE of `runMajor` (design §2.1): a total function of the configuration, the major's
answers and the state, returning the leaf and the outcome. Its body (the if-cascade of
S:9097-12080 and the caller arm S:12240-12401, with `restoStep` inside) is the first item of the
long push; `runMajor_cases` will then state that `Major` is its graph on admitted answers:
`AnsOk cfg O s a → Major cfg O (runMajor cfg a s).1 s (runMajor cfg a s).2` and conversely every
`Major` instance arises so. Restoration answers enter through `RestoAns`. -/
structure RestoAns (σ : Sig) where
  sub1 : SubOut σ
  sub2 : SubOut σ

/-- `runMajor`'s type. The body is `SqpDriverRun.runMajor` (P1 long push), and
`runMajor_cases` there states the graph property. -/
abbrev RunMajorSig (σ : Sig) := Cfg → Ans σ → RestoAns σ → DState σ → Leaf × Outcome σ

end Runs

end

end SqpDriver

end GlobalizationProofs
