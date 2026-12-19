import GlobalizationProofs.SqpDriverBox
import GlobalizationProofs.SqpDriverStay
import GlobalizationProofs.SqpDriverBookPrefix
import GlobalizationProofs.SqpDriverRollback
import GlobalizationProofs.SqpResumeClamped

/-!
# The SQP driver transition model, P4 (SR-2): reference steps, the watchdog at most once, the
regime hypotheses (pin 907091f84)

Status: **P4. PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rule 2). `sr2_unbounded` and `sr2_h_tendsto` are COMPLETE since 2026-12-18: the convergent witness at tolerance zero exists and applies them (`SqpDriverZeroTolWitness.p4_zero_tol`; the witness added and REVIEWED 2026-12-18 by check; the statements stay REVIEWED 2026-12-17). The statements were approved to
prove on 2026-12-17 (`proofs/lean/notes/sqp-driver-p3p5-statements.md` §2); each is proved as
written there, apart from the dated corrections and drops below. Code pin **`907091f84`** (its SQP
and QP code is byte-identical to `69dd2182c`, the pin of the statements). **Scope: both
experimental radius keys off** (`sqp.trust_region_shrink_to_step`, `sqp.trust_region_reset`); the
P1 model transcribes them off. Abbreviations as in `proofs/lean/contracts/README.md`:
S = `src/sqp/sqp_solver.cpp`, FC = `src/sqp/globalization/funnel.cpp`.

## What is proved

* **P4a, one major.** `sr2_major`: outside the six exceptional classes (`Exc`), a continuing
  major's projection `proj s → proj s'` is a reference step of the published funnel at the
  one-step data (a commit), a resume (`ResumeStep`), or a stay. `sr2_major_post`: the same from the
  post-prelude state (the seed and the watchdog revert are pre-moves). `prelude_proj`: the two
  pre-moves on the projection; the revert re-bases CLAMPED. `hnn_step`: every stored `h` stays
  nonnegative. `resumeStep_reductionArmF` (2026-12-18; it replaces the retired
  `resumeStep_reductionArm`, false at `af040ad00`), `MajorAns.major`. **Bounds re-pin, Part A
  (2026-12-18, pin `af040ad00`)**: the resume re-bases by `floorRebase` (Eq. (13) floored at the
  resumed point, S:8756 then S:8761-8763); `resumeState_tau` (the resumed width) and
  `resumeState_member` (membership after every restoration resume, RS-22).
* **P4b, the counts.** `started_after_first` (the seed is the first major only),
  `wd_restore_le_one` (at most one watchdog restore per solve), `wd_needs_arming` (none without the
  warm full-step regime), `fs_disarm_absorbing`, `rollback_undo` (a rollback undoes the commit just
  before it).
* **P4c, runs.** `sr2_prefix` (one solve, prefix form), `erase_run` (erasing stays and undone
  pairs), `sr2_unbounded` and `sr2_h_tendsto` (the budget-lifted run: the `hstep` of the merged
  capped theorems, and `h → 0` along the erased run), `capped_outcome_eventual_gen` (the merged
  capped theorem with the resume relation generalized; the merged proof, verbatim). **At positive
  tolerances (`qpFeasTol > 0`, the shipped configuration) no run whose iterates converge to a
  point satisfies the hypotheses of `sr2_unbounded` and `sr2_h_tendsto`**: the zero-step test is
  absolute below step norm 1 (S:11590-11592) and the radius never falls below its floor, so the
  test eventually fires, which the regime excludes. Their conclusion is then informative only on
  tails whose steps do not vanish, as in the divergent witness (`x → ∞`). At tolerance zero
  (`qpFeasTol = optTol = feasTol = 0`, the mathematical algorithm) the model admits the
  configuration (`Cfg.Valid` reads only `Δmin > 0` and the radius order; `ZeroStep` becomes
  exactly `p = 0`), convergent runs are not excluded, and the theorems describe the idealized
  algorithm: the zero-step test reads an exact zero step and the convergence test an exact KKT
  point; floating-point arithmetic is outside the model. Convergent witness at tolerance zero:
  EXISTS and applies them (`SqpDriverZeroTolWitness.p4_zero_tol`: `f = x`, `c = x + x²`,
  `x₀ = 1/4`, every accept f-type; added and REVIEWED 2026-12-18 by check), so the infinite-run theorems are
  COMPLETE.
* **Review fix (2026-12-17), section 10.** `regimeU_regime` (`RegimeU` implies `Regime` at every
  budget), `resumeStep_widens` (the K3 list completed; restated 2026-12-18: the resumed point now
  sits on the re-based boundary), `resumeStep_reductionArmF_runLS` (2026-12-18, in place of the
  retired `resumeStep_reductionArm_runLS`),
  `sr2_tail_never_widens`, `sr2_tail_never_widens_of_ref`, `sr2_tail_theorem1`,
  `sr2_last_resume` (the discharges composed).

The case split follows the cascade, as in `SqpDriverBox`: `cont_shape` records, for every
continuing leaf of `runMajor` (the 26 constructors and the caller arm S:12069-12226), the writes
P4 reads (N1, N2, a stay, a resume, a commit), and every P4 theorem reads it.

**CONDITIONAL SCHEMAS** (PROCESS rule 3). `sr2_major`, `sr2_major_post` and `sr2_prefix` rest on
`PK`, RS-22, the EV-4/EV-8 conformance `RefConform` and `HNN`; `sr2_prefix`, `sr2_unbounded` and
`sr2_h_tendsto` also on the regime hypotheses **Rg-B2** and **Rg-Z** ([I], pending `P4-RG-B2` /
`P4-RG-Z`, code facts, trace checks in `contracts/LINUX-WORKLIST.md`) and, in the warm full-step
regime, **Rg-FS** ([Hyp]). `sr2_unbounded` and `sr2_h_tendsto` are about the IDEALIZED driver: the
budget-lifted relation `UMajorRef` lets every major carry its own iteration budget; no shipped
solve is an infinite run. At positive tolerances no run whose iterates converge to a point
satisfies their hypotheses (Rg-Z fails on every such tail), so they say nothing about convergent
runs of the shipped configuration; at tolerance zero they describe the idealized algorithm, and
they are complete: the convergent witness at tolerance zero exists and applies them
(`SqpDriverZeroTolWitness.p4_zero_tol`; added and REVIEWED 2026-12-18 by check). None of
these is "proved for the solver".

## Corrections of 2026-12-17 (each statement false or unprovable as first written; approved)

1. `sr2_major`, `sr2_major_post` gain `hm : Mirror s`. Counterexample to the first form: a started
   state with `fs = none` and `funnel.full = true` satisfies `hclean` (the `fullStep` class reads
   `fs`), and `judge` then accepts any finite trial by the bypass (FC:58-60), which is not a
   reference step. `Mirror` holds on every reachable state (`mirror_step`); the run-level
   theorems derive it.
2. `sr2_major_post`'s `hmain` gains `¬ ExcAt … .rollback`. Counterexample: a measured major ending
   in `ROLLBACK/SUBPROBLEM` (N2) continues, neither commits nor resumes, and restores the snapshot,
   so `proj s' = proj m` fails.
3. `prelude_proj` gains `hkf : a.kf = true`. Counterexample: `preludeState` does not read `kf`, and
   `WdRev` contains `kf = true`; with `kf = false`, `¬ WdRev` holds while the watchdog can still
   revert in `preludeState`. The code runs the prelude only on measured majors: the non-finite
   KKT test S:9625 returns (a rollback, S:9626-9627, or `kFinishManual`, S:9693) before the seed
   (S:9700-9746) and the watchdog (S:9756-9874).
4. `sr2_unbounded`, `sr2_h_tendsto`: the regime hypothesis is `RegimeU`, read WITHOUT the
   iteration budget. The first form `Regime cfg` was unprovable: `ExcAt .boxProject` contains
   `Ptest cfg`, whose `iterLimit` reads `cfg.maxIter`; on the infinite lifted run `iter` rises at
   every continuing major, so `Ptest cfg` is eventually false and the B2 clause vacuous, which
   admits a B2 at every later major (a B2 commit is a reference step from neither point). In plain
   words `RegimeU` says: **no bound-projection (B2) answer at this major at any iteration budget**,
   no zero-step commit, no commit with the full-step mode armed. It implies `Regime` at every
   budget (PROVED: `regimeU_regime`); the converse on a continuing measured major (the build is
   reached there, so the dropped `Ptest` conjunct holds) is ARGUED, not proved. It is checkable
   against a trace without a budget. The infinite witness satisfies it
   (`SqpDriverSr2Model.lf_reg`).

**Dropped hypotheses** (2026-12-17; a statement carries only what its proof uses):
`wd_restore_le_one` drops `h0` and `hlast` (after a revert, "started and disarmed" is absorbing,
whatever the run's start and its last major); `sr2_major` and `sr2_major_post` drop `hq` (QP-14 is
not read).

## The merged theorems discharged (notes §2.6)

* `SqpResume.sqp_capped_resume_outcome_of_eventual_reference_steps`: its `hstep` on the erased
  idealized run is `sr2_unbounded` (`D := runLS …`, `η := σA`, `R := Rs`, `Mcap := maxEntries`),
  read through `capped_outcome_eventual_gen` (the merged statement names `HvenResume`, whose
  `ResumeObs` is not a function of the point here); the composition is `sr2_h_tendsto`.
* `FunnelConvergence.resume_finite_theorem1`: its `hstep` holds on the erased run past the last
  resume (the cap). COMPOSED: `sr2_last_resume`.
* `SqpResume.reduction_theorem1_floor`, `SqpResumeClamped.reduction_run_never_widens_floor` (the
  floored forms, re-routed 2026-12-18; the Eq. (13) forms `reduction_theorem1`,
  `reduction_run_never_widens` describe the 0.2.1 resume): on the erased run
  under ONE more hypothesis, **Rg-RA** (every resume on the tail is a reduction-arm resume; [I],
  pending `P4-RG-RA`). COMPOSED on the erased run: `resumeStep_reductionArmF_runLS` (the
  `ReductionArmF` step at the run-built data `runLS`), `sr2_tail_never_widens`,
  `sr2_tail_theorem1`; `h0` after a reference step, `sr2_tail_never_widens_of_ref`
  (`klv_refStep_member`). ARGUED, NOT COMPOSED: the transfer of Rg-RA from the driver's resumes
  to the erased run's (the correspondence is inside `sr2_unbounded`'s proof, not its statement).
* `SqpResumeClamped` K3, RESTATED (review fix, 2026-12-17). Old: the transitions outside the
  reference set are exactly the classes `Exc` (seed, watchdog revert, B2, full-step commits,
  zero-step commits) plus undone commits. New: **the transitions outside {reference steps,
  reduction-arm resumes} are exactly the classes `Exc` (seed, watchdog revert, B2, full-step
  commits, zero-step commits), undone commits (`sr2_major`, `rollback_undo`), AND feasibility-arm
  resumes that fail the reduction inequality.** The feasibility arm's gate is the inf-norm
  `kkt_r.feasibility <= feasibility_tol` (S:8567), its re-base reads the l1 `h_r` (S:8516, S:8611,
  FC:133), so `h_r > τ` is possible; the resume then widens (`resumeStep_widens`; at `907091f84`
  it also left the resumed point outside; at `af040ad00` the floor puts it on the boundary), and a
  later reduction-arm resume can widen again (`gate_widen_iff_floor`). On
  a tail where Rg-RA holds the added member is empty. The revert re-bases CLAMPED
  (`prelude_proj`), so it never widens. No Lean statement changes. **K2 is not discharged**: it
  concerns the clamped-resume candidate (`ClampedResume`), a candidate code change that is not
  shipped.

## Tolerance gaps (PROCESS rule 7)

* ℝ width (FP-11) and ℝ `h` (FP-9); `measV` reads `Rd.toR`, so a NaN reads `0`. No judged path
  reads a NaN (FC:51-52); a resume's `h_r` is finite by the resume gate, not by KM-2 (corrected
  2026-12-18, `contracts/README.md` correction 38: an l1 sum of finite entries can overflow,
  S:678-692): the feasible arm bounds every `|cE_i|` and every positive `cI_j` by `feasTol`
  (S:8567), and the reduction arm bounds `h_r` by `rrr · h_in` (S:8576).
* **The trial-family reading** (`runLS`): `α` indexes the trials of one run, it is not a step size.
  The KLV switching test (10) does not read `α`, so the reading is sound for the funnel; it would
  not be for a W&B05 (9) switching test, so the filter strategy does not inherit SR-2.
* `σA` is the Armijo constant `η` (H1). The run is in engine units (column scaling).
* QP-15 (enforced since `69dd2182c`) is what makes "an optimal answer has a step" hold.
* **The idealization** (`UMajorRef`): every major may carry its own budget; the restoration
  sub-solve's budget input differs between a solve and its lift, so the lift is not "the same
  solve, longer".
* `FunnelStrategy` only; production build only; exception unwinding out of scope.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open SqpResume Classical

variable {σ : Sig}

/-! ## 1. P4 objects (§2.2, verbatim) -/

/-- An evaluated iterate, as the acceptance core sees it. -/
abbrev Pt (σ : Sig) := Vec σ.n × Vals σ

/-- The measures of an evaluation: `θ = h` (EV-4; `max 0` only to carry `θ ≥ 0`), `φ = f`. -/
def measV (v : Vals σ) : Meas := ⟨max 0 v.h.toR, v.f.toR, le_max_left _ _⟩

/-- The projection onto the acceptance core's state: the point with its evaluation, the width. -/
def proj (s : DState σ) : St (Pt σ) ℝ := ⟨(s.x, s.ev), s.funnel.τ⟩

/-- Membership of a driver state in its funnel (new 2026-12-18, Part A of the bounds re-pin). -/
def Member (s : DState σ) : Prop := (measV s.ev).θ ≤ s.funnel.τ

/-- The funnel constants of `FunnelParams` are the driver's. -/
def PK (P : FunnelParams) (K : FunnelK) : Prop :=
  P.τbar = K.τbar ∧ P.κbar = K.κbar ∧ P.β = K.β ∧ P.κ = K.κ ∧ P.δ = K.δ

/-- One-step line-search data: every trial is `e'`, the model value is `-pred`. -/
def stepLS (e' : Pt σ) (pred : ℝ) : LSData (Pt σ) :=
  ⟨fun e => measV e.2, fun _ _ => e', fun _ _ => -pred⟩

/-- Run-built line-search data: the trial at parameter `α = k + 1` is `E (k + 1)`, its model
value is `-pr k` (the trial-family reading). -/
def runLS (E : ℕ → Pt σ) (pr : ℕ → ℝ) : LSData (Pt σ) :=
  ⟨fun e => measV e.2, fun _ α => E ⌈α⌉₊, fun _ α => -(pr (⌈α⌉₊ - 1))⟩

/-- The resume as the projection sees it (FC:121-136 via S:8596-8633 at `907091f84`; re-pinned
2026-12-18 to `af040ad00`: the re-base S:8756 → FC:133, then the floor S:8761-8763 → FC:152, so
both arms re-base by `floorRebase`, Eq. (13) floored at the resumed point). -/
inductive ResumeStep (P : FunnelParams) (κr : ℝ) : St (Pt σ) ℝ → St (Pt σ) ℝ → Prop
  | feasibility (st : St (Pt σ) ℝ) (y : Pt σ) :
      ResumeStep P κr st ⟨y, P.floorRebase st.s (measV y.2).θ⟩
  | reduction (st : St (Pt σ) ℝ) (y : Pt σ) (hκ : 0 < κr)
      (hred : (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
      ResumeStep P κr st ⟨y, P.floorRebase st.s (measV y.2).θ⟩

/-- The exceptional classes. -/
inductive Exc
  | seed
  | wdRestore
  | boxProject
  | fullStep
  | zeroStep
  | rollback

def WdRev (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.kf = true ∧ (seedState cfg s).fs.isSome = true ∧
    (watchState cfg a.resid (seedState cfg s)).fs = none

def ExcAt (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Exc → Prop
  | .seed => a.kf = true ∧ s.started = false
  | .wdRestore => WdRev cfg s a
  | .boxProject => a.kf = true ∧ Ptest cfg (preludeState cfg s a) a ∧ a.b2.isSome = true
  | .fullStep => a.kf = true ∧ (preludeState cfg s a).fs.isSome = true ∧ c.commits = true
  | .zeroStep => c = .accept .zero .commit
  | .rollback => c.label = .ROLLBACK

/-- EV-4/EV-8 conformance of one major's answers. -/
structure RefConform (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  commitEv : Popt cfg s a →
    a.evC.f = (vOut cfg s a).ctx.fNew ∧ a.evC.h = (vOut cfg s a).ctx.hNew
  failEv : Pfail cfg s a → F1g cfg s a → a.evC.f = a.evF1.f ∧ a.evC.h = a.evF1.h
  hnn : ∀ v : Vals σ, (v = a.evT ∨ v = a.evF1 ∨ v = a.socA.ev ∨ v = a.srEv ∨ v = a.evC ∨
      ∃ x, a.b2 = some (x, v)) → ∀ h, v.h.fin = some h → 0 ≤ h

def RS_22 (O : Oracles σ) : Prop :=
  ∀ i o, O.sub i o → o.evr.h = o.hR ∧ ∀ h, o.hR.fin = some h → 0 ≤ h

def HNN (s : DState σ) : Prop :=
  (∀ h, s.ev.h.fin = some h → 0 ≤ h) ∧
    (∀ r, s.rollback = some r → ∀ h, r.ev.h.fin = some h → 0 ≤ h) ∧
    (∀ w, s.fs = some w → ∀ h, w.bev.h.fin = some h → 0 ≤ h)

def MajorAns (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ) (r : Outcome σ) (a : Ans σ) :
    Prop :=
  ∃ ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r)

def MajorRef (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ) (r : Outcome σ) (a : Ans σ) :
    Prop :=
  MajorAns cfg O c s r a ∧ RefConform cfg s a

def Regime (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  ¬ ExcAt cfg c s a .boxProject ∧ ¬ ExcAt cfg c s a .zeroStep ∧ ¬ ExcAt cfg c s a .fullStep

/-- The regime of the budget-lifted run, read without the iteration budget: no bound-projection
(B2) answer on a measured major, no zero-step commit, no commit with the full-step mode armed. On a
continuing measured major the build is always reached, so the B2 clause is `ExcAt .boxProject`
without its `Ptest` conjunct, the only conjunct that reads `maxIter`. `RegimeU` implies `Regime` at
every budget: PROVED (`regimeU_regime`, section 10). The converse on a continuing measured major
(the dropped `Ptest` conjunct holds there) is ARGUED, not proved. -/
def RegimeU (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  ¬ (a.kf = true ∧ a.b2.isSome = true) ∧ ¬ ExcAt cfg c s a .zeroStep ∧ ¬ ExcAt cfg c s a .fullStep

inductive StepCls
  | ref
  | stay
  | undo
  deriving DecidableEq

/-- The budget-lifted major (the unbounded-budget idealization). -/
def UMajorRef (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ) (r : Outcome σ)
    (a : Ans σ) : Prop :=
  ∃ M : ℕ, MajorRef { cfg with maxIter := M } O c s r a


/-! ## 2. Helpers: the judge, the pipeline, the cascade -/

section Helpers

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- An accepting `judge` call outside the full-step bypass (FC:47-110): every reading finite, the
trial inside the funnel, and either the f-type tests with the width kept or the h-type tests with
the KLV update. -/
theorem judge_accept_cases {K : FunnelK} {G : FunnelSt} {c : JCtx} {v : Verdict} {rc : Cause}
    {F : FunnelSt} (h : judge K G c = (v, rc, F)) (hv : accepts v = true)
    (hfull : G.full = false) :
    ∃ fo fn ho hn p, c.fOld.fin = some fo ∧ c.fNew.fin = some fn ∧ c.hOld.fin = some ho ∧
      c.hNew.fin = some hn ∧ c.pred.fin = some p ∧ hn ≤ G.τ ∧
      ((v = .acceptF ∧ K.δ * ho * ho ≤ p ∧ K.σA * p ≤ fo - fn ∧ F.τ = G.τ) ∨
       (v = .acceptH ∧ ¬ K.δ * ho * ho ≤ p ∧ hn ≤ K.β * G.τ ∧
         F.τ = (1 - K.κ) * hn + K.κ * G.τ)) := by
  rcases h1 : c.fOld.fin with _ | fo <;> rcases h2 : c.fNew.fin with _ | fn <;>
    rcases h3 : c.hOld.fin with _ | ho <;> rcases h4 : c.hNew.fin with _ | hn <;>
    rcases h5 : c.pred.fin with _ | p <;>
    simp only [judge, h1, h2, h3, h4, h5, hfull, Bool.false_eq_true, ↓reduceIte] at h <;>
    (try (simp only [Prod.mk.injEq] at h; obtain ⟨rfl, -, -⟩ := h; simp [accepts] at hv))
  refine ⟨fo, fn, ho, hn, p, rfl, rfl, rfl, rfl, rfl, ?_⟩
  split_ifs at h <;> simp only [Prod.mk.injEq] at h <;> obtain ⟨rfl, -, rfl⟩ := h <;>
    simp only [accepts, Bool.false_eq_true] at hv
  · exact ⟨by assumption, Or.inl ⟨rfl, by assumption, by assumption, rfl⟩⟩
  · exact ⟨by assumption, Or.inr ⟨rfl, by assumption, by assumption, rfl⟩⟩

/-- **The verdict pipeline's accepting outcomes** (S:11465-11773): either the unjudged zero-step
accept, whose funnel is `note_unjudged_commit` of the post-optimal funnel, or ONE `judge` call on a
funnel with the post-optimal width and mode, by the context handed to the commit, whose verdict
and funnel are the pipeline's. -/
theorem pipe_accept {s₁ sO : DState σ} (hacc : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (acceptKind cfg sO a (verdictPipe cfg s₁ sO a) = .zero ∧
      (verdictPipe cfg s₁ sO a).F = FunnelSt.noteUnjudged sO.funnel) ∨
    ∃ G rc, G.τ = sO.funnel.τ ∧ G.full = sO.funnel.full ∧
      judge cfg.K G (verdictPipe cfg s₁ sO a).ctx =
        ((verdictPipe cfg s₁ sO a).v, rc, (verdictPipe cfg s₁ sO a).F) := by
  have hF1full : (F1v cfg s₁ sO a).full = sO.funnel.full := F1v_full
  have hF2full : (F2Of cfg s₁ sO a).full = sO.funnel.full := by
    unfold F2Of; split_ifs <;> simp [hF1full]
  by_cases hA : srAdmP cfg s₁ sO a
  · right
    refine ⟨F2Of cfg s₁ sO a, (jrOf cfg s₁ sO a).2.1, F2_tau_of_reject hA.1.1.1, hF2full, ?_⟩
    rw [pipe_ctx, pipe_v, pipe_F, ite_eq_left hA, ite_eq_left hA, ite_eq_left hA]
  · have hv : (verdictPipe cfg s₁ sO a).v = v2Of cfg s₁ sO a := by rw [pipe_v, ite_eq_right hA]
    by_cases hB : srAccP cfg s₁ sO a
    · exfalso; rw [hv, hB.1.1] at hacc; cases hacc
    · by_cases hC : srGateP cfg s₁ sO a
      · exfalso; rw [hv, hC.1] at hacc; cases hacc
      · have hF : (verdictPipe cfg s₁ sO a).F = F2Of cfg s₁ sO a := by
          rw [pipe_F, ite_eq_right hA, ite_eq_right hB, ite_eq_right hC]
        by_cases hS : socAppP cfg s₁ sO a
        · right
          refine ⟨F1v cfg s₁ sO a, (jsOf cfg s₁ sO a).2.1,
            F1v_tau_of_ne (by rw [firstV_of_v1_reject hS.1.1.1]; decide), hF1full, ?_⟩
          rw [pipe_ctx, ite_eq_right hA, ite_eq_left hS, hv, hF, v2Of, F2Of, ite_eq_left hS,
            ite_eq_left hS.1]
        · have hR : ¬ socRanP cfg s₁ sO a := fun hR => by
            have : v2Of cfg s₁ sO a = .reject := by rw [v2Of, ite_eq_right hS]; exact hR.1.1
            rw [hv, this] at hacc; cases hacc
          have hv1 : (verdictPipe cfg s₁ sO a).v = v1 cfg s₁ sO a := by
            rw [hv, v2Of, ite_eq_right hS]
          have hF' : (verdictPipe cfg s₁ sO a).F = F1v cfg s₁ sO a := by
            rw [hF, F2Of, ite_eq_right hR]
          have hctx : (verdictPipe cfg s₁ sO a).ctx = mainCtx s₁ sO a := by
            rw [pipe_ctx, ite_eq_right hA, ite_eq_right hS]
          have hv1f : v1 cfg s₁ sO a = (firstV cfg s₁ sO a).1 := by
            unfold v1
            dsimp only
            split_ifs with ho
            · exfalso; rw [hv1, v1] at hacc; simp only [ho] at hacc
              cases hacc
            · rfl
          by_cases hZ : ZeroStep cfg (qsE a)
          · by_cases hE : elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol
            · exfalso
              have : (firstV cfg s₁ sO a).1 = .restore := by rw [firstV, ite_eq_left ⟨hZ, hE⟩]
              rw [hv1, hv1f, this] at hacc; cases hacc
            · left
              refine ⟨?_, ?_⟩
              · unfold acceptKind
                rw [pipe_soc, pipe_sr, decide_eq_false hS, decide_eq_false hA]
                simp only [Bool.false_eq_true, ↓reduceIte, ite_eq_left_iff]
                exact fun h => absurd hZ h
              · rw [hF', F1v, ite_eq_left ⟨hZ, hE⟩, firstV, ite_eq_right (fun h => hE h.2), ite_eq_left hZ]
          · right
            have hfv : firstV cfg s₁ sO a = judge cfg.K sO.funnel (mainCtx s₁ sO a) := by
              rw [firstV, ite_eq_right (fun h => hZ h.1), ite_eq_right hZ]
            refine ⟨sO.funnel, (firstV cfg s₁ sO a).2.1, rfl, rfl, ?_⟩
            rw [hctx, hv1, hv1f, hF', F1v, ite_eq_right (fun h => hZ h.1), ← hfv]

/-- The width a committed funnel retracts to: the post-optimal width (FH:441-446). -/
theorem pipe_retract {s₁ sO : DState σ} (hacc : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (FunnelSt.retract (verdictPipe cfg s₁ sO a).F).τ = sO.funnel.τ := by
  rcases pipe_accept hacc with ⟨-, hF⟩ | ⟨G, rc, hG, -, hj⟩
  · rw [hF]; rfl
  · have := retract_judge_tau cfg.K G (verdictPipe cfg s₁ sO a).ctx
    rw [hj] at this; rw [this, hG]

/-- The commit's context reads `f_old` at the post-optimal state and `h_old` at the post-prelude
state (S:11562-11569; corrected 2026-12-18 from S:11411-11418, the `ef0cc6796` lines; the SOC and
slack-reset contexts keep both). -/
theorem pipe_ctx_old {s₁ sO : DState σ} :
    (verdictPipe cfg s₁ sO a).ctx.fOld = sO.ev.f ∧ (verdictPipe cfg s₁ sO a).ctx.hOld = s₁.ev.h := by
  rw [pipe_ctx]; split_ifs <;> exact ⟨rfl, rfl⟩

/-- A non-`acceptH` verdict leaves the post-optimal width (`vOut_width`). -/
theorem pipe_tau_of_ne {s₁ sO : DState σ} (h : (verdictPipe cfg s₁ sO a).v ≠ .acceptH) :
    (verdictPipe cfg s₁ sO a).F.τ = sO.funnel.τ :=
  (vOut_width (cfg := cfg) (s₁ := s₁) (sO := sO) (a := a)).resolve_right (fun h' => h h'.1)

/-- The failure-step funnel keeps the width on a routed (not accepted) path. -/
theorem failFunnel_tau (h : ¬ F1g cfg s a) : (failFunnel cfg s a).τ = (dispS cfg s a).funnel.τ := by
  unfold failFunnel
  split_ifs with hj
  · exact judge_tau_of_ne (fun he => h ⟨hj, by rw [f1J, he]; rfl⟩)
  · rfl

end Helpers

/-! ## 3. The cascade's path facts for P4 -/

section Path

variable {cfg : Cfg} {s : DState σ} {a : Ans σ}

/-- What the cascade knows at the leaves P4 reads (past the build). -/
def BrQ (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ → Prop
  | .n2 r => (buildState (preludeState cfg s a) a).rollback = some r ∧
      RB cfg (buildState (preludeState cfg s a) a)
  | .f1 v => Pfail cfg s a ∧ F1g cfg s a ∧ a.qs.p = some v
  | .f2 _ => RouteP cfg s a
  | .f3 _ => RouteP cfg s a
  | .x1 => Popt cfg s a ∧ (vOut cfg s a).v = .reject
  | .x2 => Popt cfg s a ∧ (vOut cfg s a).v = .reject
  | .x3 => Popt cfg s a ∧ (vOut cfg s a).v = .restore
  | .acc xC => Popt cfg s a ∧ accepts (vOut cfg s a).v = true ∧ (vOut cfg s a).xT = some xC
  | .n1 _ => False
  | .t1 => False
  | .t3 => False
  | .t24 => False
  | _ => True

/-- What the cascade knows at every leaf: the measurement leaves, the exit test, and past the
build `kf ∧ Ptest` with `BrQ`. -/
def BrP4 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ → Prop
  | .n1 r => a.kf = false ∧ s.rollback = some r ∧ RB cfg s
  | .t1 => a.kf = false
  | .t3 => True
  | .t24 => True
  | b => a.kf = true ∧ Ptest cfg (preludeState cfg s a) a ∧ BrQ cfg s a b

theorem q_verdict (hP : Popt cfg s a) : BrQ cfg s a (brVerdict cfg s a) := by
  unfold brVerdict
  split_ifs with h1 h2 h3 h4
  · exact trivial
  · exact ⟨hP, h1⟩
  · exact ⟨hP, h1⟩
  · exact ⟨hP, h4⟩
  · split
    · rename_i xC hx
      refine ⟨hP, ?_, hx⟩
      cases hv : (vOut cfg s a).v <;> simp_all [accepts]
    · exact trivial

theorem q_nf (hR : RouteP cfg s a) (nr : NoRung) : BrQ cfg s a (brNF cfg s a nr) := by
  unfold brNF; split_ifs <;> first | exact trivial | exact hR

theorem q_route (hR : RouteP cfg s a) : BrQ cfg s a (brRoute cfg s a) := by
  unfold brRoute
  split_ifs
  · split
    · exact q_nf hR _
    · split_ifs
      · exact q_nf hR _
      · exact hR
  · exact trivial

theorem q_fail (hP : Pfail cfg s a) : BrQ cfg s a (brFail cfg s a) := by
  unfold brFail
  split_ifs with hcs hF
  · exact trivial
  · exact ⟨hP, hF, (Option.some_get _).symm⟩
  · exact q_route ⟨hP, hcs, hF⟩

theorem q_lad : BrQ cfg s a (brLad cfg s a) := by
  unfold brLad; split_ifs <;> exact trivial

theorem q_past (hP : Pqp cfg (preludeState cfg s a) a) (hE : PastElastic a) :
    BrQ cfg s a (brPast cfg s a) := by
  unfold brPast
  split_ifs with hst
  · unfold brOpt
    split_ifs with hz
    · exact trivial
    · exact q_verdict ⟨⟨hP, hE, hst⟩, hz⟩
  · exact q_fail ⟨hP, hE, hst⟩

theorem q_qp (hP : Pqp cfg (preludeState cfg s a) a) : BrQ cfg s a (brQp cfg s a) := by
  unfold brQp
  split_ifs with heg hs3 hu
  · exact trivial
  · exact q_past hP (Or.inr ⟨by simpa using hs3, hu⟩)
  · exact q_lad
  · exact q_past hP (Or.inl (by simpa using heg))

theorem q_sub : BrQ cfg s a (brSub cfg s a) := by
  unfold brSub
  split
  · exact trivial
  · split
    · rename_i r hr
      split_ifs with hc
      · exact ⟨hr, r, hr, hc⟩
      · exact trivial
    · exact trivial

/-- **The cascade's P4 path facts** at the leaf it selects (S:8965-11909). MODEL statement. -/
theorem branch_p4 : BrP4 cfg s a (branch cfg a s) := by
  by_cases hkf : a.kf = true
  · by_cases hT : ExitT cfg (preludeState cfg s a) a
    · unfold branch
      simp only [hkf, hT, ↓reduceIte]
      split_ifs <;> exact trivial
    · have hPt : Ptest cfg (preludeState cfg s a) a := ⟨hkf, hT⟩
      have key : BrQ cfg s a (branch cfg a s) := by
        unfold branch
        simp only [hkf, hT, ↓reduceIte]
        split_ifs with hqf hs1 hs2
        · exact trivial
        · exact trivial
        · exact q_qp ⟨hPt, hqf, by simpa using hs1, by simpa using hs2⟩
        · exact q_sub
      generalize branch cfg a s = b at key
      cases b <;> first | exact key.elim | exact ⟨hkf, hPt, key⟩
  · have hkf' : a.kf = false := by simpa using hkf
    unfold branch
    simp only [hkf', Bool.false_eq_true, ↓reduceIte]
    split
    · rename_i r hr
      split_ifs with hc
      · exact ⟨hkf', hr, r, hr, hc⟩
      · exact hkf'
    · exact hkf'

end Path

/-! ## 4. The shape of a continuing major -/

section Shape

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- The stay leaves (X1, F2, E1, Z0; `SqpDriverStay`). -/
def StayL (c : Leaf) : Prop :=
  c.label = .REJECT_SHRINK ∨ c.label = .ROUTED_RUNG ∨ c.label = .LADDER_RUNG ∨
    c.label = .EQB_HANDOFF_ZERO

/-- A stay's writes, relative to the state at the elastic test `d`. -/
structure StayW (d s' : DState σ) : Prop where
  x : s'.x = d.x
  ev : s'.ev = d.ev
  tau : s'.funnel.τ = d.funnel.τ
  fs : s'.fs = d.fs
  started : s'.started = d.started
  rb : s'.rollback = none

/-- A resume's writes (RS-8; the width floored at the resumed point, `af040ad00`), relative to
the state at the elastic test `d`: the requester `q` has
`d`'s point, evaluation and width; the sub-solve answer `o` passed RS-7 and is admitted by `Sub`. -/
def ResW (cfg : Cfg) (O : Oracles σ) (d s' : DState σ) : Prop :=
  ∃ (q : DState σ) (o : SubOut σ) (xr : Vec σ.n), q.x = d.x ∧ q.ev = d.ev ∧
    q.funnel.τ = d.funnel.τ ∧ ResumeGate cfg q.ev.h o ∧ o.xr = some xr ∧ (∃ i, O.sub i o) ∧
    s'.x = xr ∧ s'.ev = o.evr ∧
    s'.funnel.τ = max ((1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ) o.hR.toR ∧
    s'.fs = none ∧ s'.rollback = none ∧ s'.started = d.started

/-- A commit's writes (C1, S:12121-12225): `commitState` from a pre-commit state with the elastic
test state's point, evaluation, radius, watch and basis, the rung set cleared; the committed
funnel is the zero-step note or one accepting `judge` call by the committed context. -/
def ComW (cfg : Cfg) (s : DState σ) (a : Ans σ) (c : Leaf) (s' : DState σ) : Prop :=
  ∃ (sPre : DState σ) (xC : Vec σ.n) (seedC : σ.Seed) (fail binding : Bool) (ctx : JCtx)
    (feas : Bool) (F : FunnelSt),
    s' = commitState cfg sPre a xC seedC fail binding ctx feas F ∧
    sPre.x = (dispS cfg s a).x ∧ sPre.ev = (dispS cfg s a).ev ∧ sPre.Δ = (dispS cfg s a).Δ ∧
    sPre.fs = (dispS cfg s a).fs ∧ sPre.started = (dispS cfg s a).started ∧ sPre.rungs = ∅ ∧
    sPre.eqb = (dispS cfg s a).eqb ∧
    ctx.fOld = (dispS cfg s a).ev.f ∧ ctx.hOld = (preludeState cfg s a).ev.h ∧
    (FunnelSt.retract F).τ = (dispS cfg s a).funnel.τ ∧
    (c = .accept .zero .commit ∨ ∃ G v rc, accepts v = true ∧ G.τ = (dispS cfg s a).funnel.τ ∧
      G.full = (dispS cfg s a).funnel.full ∧ judge cfg.K G ctx = (v, rc, F)) ∧
    ((Popt cfg s a ∧ ctx = (vOut cfg s a).ctx) ∨
      (Pfail cfg s a ∧ F1g cfg s a ∧ ctx = f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a))

theorem takeRung_frame4 (r : Rung) (q : QpOut σ) (e : Option σ.Eqb) (X : DState σ) :
    (takeRung cfg r q e X).x = X.x ∧ (takeRung cfg r q e X).ev = X.ev ∧
      (takeRung cfg r q e X).funnel = X.funnel ∧ (takeRung cfg r q e X).fs = X.fs ∧
      (takeRung cfg r q e X).started = X.started ∧
      (takeRung cfg r q e X).rollback = X.rollback := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- A requester's continuing outcome is a resume (RS-8), with the answer admitted by `Sub`. -/
theorem resto_shape {q s' : DState σ} {cand : Option (Vec σ.n)} {ra : RestoAns σ}
    {arm : FinishArm} (hok : RestoOk cfg O q cand ra)
    (h : restoOutcome a arm (restoStep cfg q ra.sub1 ra.sub2) = .cont s') :
    (restoStep cfg q ra.sub1 ra.sub2).kind = .resumed ∧
      ∃ (o : SubOut σ) (xr : Vec σ.n), ResumeGate cfg q.ev.h o ∧ o.xr = some xr ∧
        (∃ i, O.sub i o) ∧ s'.x = xr ∧ s'.ev = o.evr ∧
        s'.funnel.τ = max ((1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ) o.hR.toR ∧
        s'.fs = none ∧
        s'.rollback = q.rollback ∧ s'.started = q.started := by
  obtain ⟨q', hq', rfl⟩ := restoOutcome_cont h
  by_cases hrf : RefuseEntry cfg q false ∨ RefuseBudget cfg q
  · rw [restoStep_refuse hrf] at hq'; cases hq'
  · rw [not_or] at hrf
    obtain ⟨q'', o, x, hq'', he⟩ := restoStep_cases (o₁ := ra.sub1) (o₂ := ra.sub2) hrf.1 hrf.2
    rcases he with ⟨hg, hxr, he⟩ | he <;> rw [he] at hq'
    · cases hq'
      have hsub : ∃ i, O.sub i o := by
        rcases hq'' with ⟨-, rfl⟩ | ⟨-, rfl, h3⟩
        · exact ⟨_, hok.1 ⟨hrf.1, hrf.2⟩⟩
        · exact ⟨_, hok.2 h3⟩
      have hf : q''.funnel = q.funnel ∧ q''.rollback = q.rollback ∧ q''.started = q.started := by
        rcases hq'' with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> exact ⟨rfl, rfl, rfl⟩
      refine ⟨by rw [he]; rfl, o, x, hg, hxr, hsub, rfl, rfl, ?_, rfl, ?_, ?_⟩
      · simp only [contState, resumeState, FunnelSt.admit, FunnelSt.resume, hf.1]
      · simp only [contState, resumeState, hf.2.1]
      · simp only [contState, resumeState, hf.2.2]
    · cases hq'

/-- **The shape of a continuing major** (the 26 leaves through the cascade, S:8965-11909, and the
caller arm S:12069-12226): N1, or, past the build, N2, a stay, a resume or a commit, each with the
writes P4 reads. MODEL statement. -/
theorem cont_shape {ra : RestoAns σ} {c : Leaf} {s' : DState σ} (hra : RestoAnsOk cfg O s a ra)
    (h : runMajor cfg a ra s = (c, .cont s')) :
    (a.kf = false ∧ c = .rollback .measure ∧ ∃ r, s.rollback = some r ∧ RB cfg s ∧
        s' = contState (rollbackState cfg r a.rbBest s) a) ∨
    (a.kf = true ∧ Ptest cfg (preludeState cfg s a) a ∧
      ((c = .rollback .subproblem ∧ ∃ r, (buildState (preludeState cfg s a) a).rollback = some r ∧
          RB cfg (buildState (preludeState cfg s a) a) ∧
          s' = contState (rollbackState cfg r a.rbBest (buildState (preludeState cfg s a) a)) a) ∨
        (StayL c ∧ StayW (dispS cfg s a) s') ∨
        (c.resumes = true ∧ ResW cfg O (dispS cfg s a) s') ∨
        (c.commits = true ∧ ComW cfg s a c s'))) := by
  have hp := branch_p4 (cfg := cfg) (s := s) (a := a)
  have hD : (dispS cfg s a).funnel = (preludeState cfg s a).funnel := dispS_mir.2.1
  unfold runMajor at h
  generalize hbr : branch cfg a s = br at h hp
  cases br <;> simp only [finish, Prod.mk.injEq] at h <;> obtain ⟨rfl, h⟩ := h
  case n1 r =>
    obtain ⟨hkf, hr, hrb⟩ := hp
    simp only [Outcome.cont.injEq] at h
    exact Or.inl ⟨hkf, rfl, r, hr, hrb, h.symm⟩
  case n2 r =>
    obtain ⟨hkf, hPt, hr, hrb⟩ := hp
    simp only [Outcome.cont.injEq] at h
    exact Or.inr ⟨hkf, hPt, Or.inl ⟨rfl, r, hr, hrb, h.symm⟩⟩
  case e1 r =>
    obtain ⟨hkf, hPt, -⟩ := hp
    simp only [Outcome.cont.injEq] at h
    subst h
    obtain ⟨e1, e2, e3, e4, e5, e6⟩ := takeRung_frame4 (cfg := cfg) r a.qs a.eqbRung
      { dispS cfg s a with qpFail := (dispS cfg s a).qpFail + 1, rej := (dispS cfg s a).rej + 1,
                           counted := (dispS cfg s a).counted + 1 }
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inl ⟨Or.inr (Or.inr (Or.inl rfl)), ?_⟩)⟩
    exact ⟨by simp only [contState, e1], by simp only [contState, e2],
      by simp only [contState, e3], by simp only [contState, e4], by simp only [contState, e5],
      by simp only [contState, e6]; rfl⟩
  case f2 r =>
    obtain ⟨hkf, hPt, hR⟩ := hp
    simp only [Outcome.cont.injEq] at h
    subst h
    obtain ⟨e1, e2, e3, e4, e5, e6⟩ := takeRung_frame4 (cfg := cfg) r a.qs a.eqbRung
      (routedState cfg s a)
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inl ⟨Or.inr (Or.inl rfl), ?_⟩)⟩
    exact ⟨by simp only [contState, e1]; rfl, by simp only [contState, e2]; rfl,
      by simp only [contState, e3]; exact failFunnel_tau hR.2.2, by simp only [contState, e4]; rfl,
      by simp only [contState, e5]; rfl, by simp only [contState, e6]; rfl⟩
  case z0 =>
    obtain ⟨hkf, hPt, -⟩ := hp
    simp only [Outcome.cont.injEq] at h
    subst h
    exact Or.inr ⟨hkf, hPt, Or.inr (Or.inl ⟨Or.inr (Or.inr (Or.inr rfl)),
      ⟨rfl, rfl, rfl, rfl, rfl, rfl⟩⟩)⟩
  case x1 =>
    obtain ⟨hkf, hPt, -, hv⟩ := hp
    simp only [Outcome.cont.injEq] at h
    subst h
    have hτ : (vOut cfg s a).F.τ = (optS cfg s a).funnel.τ :=
      pipe_tau_of_ne (s₁ := preludeState cfg s a) (sO := optS cfg s a) (by
        unfold vOut at hv; rw [hv]; decide)
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inl ⟨Or.inl rfl, ?_⟩)⟩
    constructor <;> simp only [contState, shrinkState, rejS, optS, optState, hτ]
    rfl
  case e2 =>
    obtain ⟨hkf, hPt, -⟩ := hp
    obtain ⟨hk, o, xr, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩ :=
      resto_shape (hra (dispS cfg s a) (candE cfg s a) (by simp only [restoReq, hbr])) h
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inl ⟨by simp [Leaf.resumes, hk], ?_⟩))⟩
    exact ⟨dispS cfg s a, o, xr, rfl, rfl, rfl, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩
  case f3 nr =>
    obtain ⟨hkf, hPt, hR⟩ := hp
    obtain ⟨hk, o, xr, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩ :=
      resto_shape (hra (routedState cfg s a) none (by simp only [restoReq, hbr])) h
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inl ⟨by simp [Leaf.resumes, hk], ?_⟩))⟩
    exact ⟨routedState cfg s a, o, xr, rfl, rfl, failFunnel_tau hR.2.2, hg, hxr, hsub, h1, h2,
      h3, h4, h5, h6⟩
  case x2 =>
    obtain ⟨hkf, hPt, -, hv⟩ := hp
    obtain ⟨hk, o, xr, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩ :=
      resto_shape (hra (rejS cfg s a) (vOut cfg s a).xT (by simp only [restoReq, hbr])) h
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inl ⟨by simp [Leaf.resumes, hk], ?_⟩))⟩
    have hτ : (vOut cfg s a).F.τ = (optS cfg s a).funnel.τ :=
      pipe_tau_of_ne (s₁ := preludeState cfg s a) (sO := optS cfg s a) (by
        unfold vOut at hv; rw [hv]; decide)
    exact ⟨rejS cfg s a, o, xr, rfl, rfl, hτ, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩
  case x3 =>
    obtain ⟨hkf, hPt, -, hv⟩ := hp
    obtain ⟨hk, o, xr, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩ :=
      resto_shape (hra (x3State cfg s a)
        (if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT)
        (by simp only [restoReq, hbr])) h
    refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inl ⟨by simp [Leaf.resumes, hk], ?_⟩))⟩
    have hτ : (vOut cfg s a).F.τ = (optS cfg s a).funnel.τ :=
      pipe_tau_of_ne (s₁ := preludeState cfg s a) (sO := optS cfg s a) (by
        unfold vOut at hv; rw [hv]; decide)
    exact ⟨x3State cfg s a, o, xr, rfl, rfl, hτ, hg, hxr, hsub, h1, h2, h3, h4, h5, h6⟩
  case f1 v =>
    obtain ⟨hkf, hPt, hPf, hF, hpv⟩ := hp
    by_cases hC : C0 (dispS cfg s a) a
    · simp only [hC, ↓reduceIte, reduceCtorEq] at h
    · simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at h ⊢
      subst h
      refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inr ⟨rfl, ?_⟩))⟩
      refine ⟨_, _, _, _, _, _, _, _, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl,
        retract_judge_tau _ _ _, Or.inr ⟨(dispS cfg s a).funnel, (f1J cfg s a).1,
          (f1J cfg s a).2.1, hF.2, rfl, rfl, rfl⟩, Or.inr ⟨hPf, hF, rfl⟩⟩
  case acc xC =>
    obtain ⟨hkf, hPt, hPo, hacc, hx⟩ := hp
    by_cases hC : C0 (optS cfg s a) a
    · simp only [hC, ↓reduceIte, reduceCtorEq] at h
    · simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at h ⊢
      subst h
      refine Or.inr ⟨hkf, hPt, Or.inr (Or.inr (Or.inr ⟨rfl, ?_⟩))⟩
      have hold := pipe_ctx_old (cfg := cfg) (s₁ := preludeState cfg s a) (sO := optS cfg s a)
        (a := a)
      refine ⟨_, _, _, _, _, _, _, _, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, hold.1, hold.2,
        pipe_retract hacc, ?_, Or.inl ⟨hPo, rfl⟩⟩
      rcases pipe_accept hacc with ⟨hk, -⟩ | ⟨G, rc, hG, hGf, hj⟩
      · left; rw [← hk]; rfl
      · exact Or.inr ⟨G, (vOut cfg s a).v, rc, hacc, hG, hGf, hj⟩
  all_goals exact absurd h (by simp)

end Shape

/-! ## 5. Measures, `HNN` through the micro-steps, the watchdog -/

section Meas

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

theorem measV_θ_of {v : Vals σ} {h : ℝ} (hf : v.h.fin = some h) (h0 : 0 ≤ h) :
    (measV v).θ = h := by
  simp only [measV, Rd.toR, hf, Option.getD_some]; exact max_eq_right h0

theorem measV_φ_of {v : Vals σ} {f : ℝ} (hf : v.f.fin = some f) : (measV v).φ = f := by
  simp only [measV, Rd.toR, hf, Option.getD_some]

theorem measV_θ_toR {v : Vals σ} (hn : ∀ h, v.h.fin = some h → 0 ≤ h) :
    (measV v).θ = v.h.toR := by
  rcases hf : v.h.fin with _ | h
  · simp [measV, Rd.toR, hf]
  · rw [measV_θ_of hf (hn h hf)]; simp [Rd.toR, hf]

/-- **An accepting judge call is a reference step of the published funnel** at the one-step data
(FC:51-110 against KLV24 (8), (10)-(13); `η = σA`, H1). The current point carries the judged
`f_old`, `h_old` and the width the judge read; the trial carries the judged `f_new`, `h_new`;
both `h` are nonnegative (EV-4). MODEL statement (ℝ width FP-11, ℝ `h` FP-9). -/
theorem refStep_of_judge {P : FunnelParams} {K : FunnelK} (hPK : PK P K) {G : FunnelSt}
    {ctx : JCtx} {v : Verdict} {rc : Cause} {F : FunnelSt} (hj : judge K G ctx = (v, rc, F))
    (hv : accepts v = true) (hfull : G.full = false) {st : St (Pt σ) ℝ} {e' : Pt σ}
    (hst : st.s = G.τ) (hfo : st.x.2.f = ctx.fOld) (hho : st.x.2.h = ctx.hOld)
    (hfn : e'.2.f = ctx.fNew) (hhn : e'.2.h = ctx.hNew)
    (hn0 : ∀ h, st.x.2.h.fin = some h → 0 ≤ h) (hn1 : ∀ h, e'.2.h.fin = some h → 0 ≤ h) :
    ∃ pr : ℝ, RefStep (P.strategy P.klvUpdate) K.σA (stepLS e' pr) st ⟨e', F.τ⟩ := by
  obtain ⟨hτb, hκb, hβ, hκ, hδ⟩ := hPK
  obtain ⟨fo, fn, ho, hn, p, h1, h2, h3, h4, h5, hle, hcase⟩ := judge_accept_cases hj hv hfull
  rw [← hfo] at h1; rw [← hfn] at h2; rw [← hho] at h3; rw [← hhn] at h4
  have ecθ : (measV st.x.2).θ = ho := measV_θ_of h3 (hn0 ho h3)
  have ecφ : (measV st.x.2).φ = fo := measV_φ_of h1
  have etθ : (measV e'.2).θ = hn := measV_θ_of h4 (hn1 hn h4)
  have etφ : (measV e'.2).φ = fn := measV_φ_of h2
  refine ⟨p, ?_⟩
  rcases hcase with ⟨rfl, hsw, harm, hF⟩ | ⟨rfl, hsw, hpr, hF⟩
  · rw [hF, ← hst]
    refine RefStep.f st 1 one_pos ⟨?_, ?_, ?_⟩
    · show (measV e'.2).θ ≤ st.s; rw [etθ, hst]; exact hle
    · show P.δ * (measV st.x.2).θ ^ 2 ≤ -(-p); rw [ecθ, hδ]; nlinarith
    · show (measV e'.2).φ ≤ (measV st.x.2).φ + K.σA * (-p); rw [etφ, ecφ]; linarith
  · have hU : F.τ = (P.strategy P.klvUpdate).hUpdate st.s (measV st.x.2) (measV e'.2) := by
      show F.τ = (1 - P.κ) * (measV e'.2).θ + P.κ * st.s
      rw [hF, etθ, hst, hκ]
    rw [hU]
    refine RefStep.h st 1 one_pos ⟨?_, ?_, ?_⟩
    · show (measV e'.2).θ ≤ st.s; rw [etθ, hst]; exact hle
    · show ¬ P.δ * (measV st.x.2).θ ^ 2 ≤ -(-p); rw [ecθ, hδ]; intro h; apply hsw; nlinarith
    · show (measV e'.2).θ ≤ P.β * st.s; rw [etθ, hst, hβ]; exact hpr

theorem seed_fields :
    (seedState cfg s).ev = s.ev ∧ (seedState cfg s).rollback = s.rollback ∧
      ∀ w, (seedState cfg s).fs = some w → s.fs = some w ∨ w.bev = s.ev := by
  unfold seedState
  split_ifs <;> (try split) <;> refine ⟨rfl, rfl, fun w hw => ?_⟩ <;>
    first | exact Or.inl hw | (right; simp only [Option.some.injEq] at hw; rw [← hw])

theorem hnn_seed (hs : HNN s) : HNN (seedState cfg s) := by
  obtain ⟨e1, e2, e3⟩ := seed_fields (cfg := cfg) (s := s)
  refine ⟨by rw [e1]; exact hs.1, by rw [e2]; exact hs.2.1, fun w hw => ?_⟩
  rcases e3 w hw with h | h
  · exact hs.2.2 w h
  · rw [h]; exact hs.1

/-- The prelude as the projection sees it is the watchdog's state. -/
theorem proj_prelude : proj (preludeState cfg s a) = proj (watchState cfg a.resid (seedState cfg s)) := by
  unfold preludeState; dsimp only; split <;> rfl

/-- The watchdog's three outcomes (S:9624-9748): no watch, a kept watch, or the revert to the best
point (whose best point is the one held before this observation: a new best resets the window). -/
theorem watch_cases (r : Rd) (q : DState σ) :
    (q.fs = none ∧ watchState cfg r q = q) ∨
    (∃ w w₁, q.fs = some w ∧ watchState cfg r q = { q with fs := some w₁ } ∧
      (w₁.bev = w.bev ∨ w₁.bev = q.ev)) ∨
    (∃ w, q.fs = some w ∧ (watchState cfg r q).x = w.bx ∧ (watchState cfg r q).ev = w.bev ∧
      (watchState cfg r q).funnel = FunnelSt.resume cfg.K (min w.bev.h.toR q.funnel.τ) q.funnel ∧
      (watchState cfg r q).fs = none ∧ (watchState cfg r q).rollback = none ∧
      (watchState cfg r q).started = q.started) := by
  unfold watchState
  split
  · rename_i h; exact Or.inl ⟨h, rfl⟩
  · rename_i w hw
    dsimp only
    split_ifs <;> first
      | exact Or.inr (Or.inl ⟨w, _, hw, rfl, Or.inr rfl⟩)
      | exact Or.inr (Or.inl ⟨w, _, hw, rfl, Or.inl rfl⟩)
      | exact Or.inr (Or.inr ⟨w, hw, rfl, rfl, rfl, rfl, rfl, rfl⟩)
      | (exfalso; rename_i h; simp at h)

theorem hnn_watch (r : Rd) (hs : HNN s) : HNN (watchState cfg r s) := by
  rcases watch_cases (cfg := cfg) r s with ⟨-, he⟩ | ⟨w, w₁, hw, he, hb⟩ |
      ⟨w, hw, -, hev, -, hfs, hrb, -⟩
  · rw [he]; exact hs
  · rw [he]
    refine ⟨hs.1, hs.2.1, fun w' hw' => ?_⟩
    simp only [Option.some.injEq] at hw'; subst hw'
    rcases hb with hb | hb <;> rw [hb]
    · exact hs.2.2 w hw
    · exact hs.1
  · refine ⟨by rw [hev]; exact hs.2.2 w hw, fun r' h => ?_, fun w' h => ?_⟩
    · rw [hrb] at h; cases h
    · rw [hfs] at h; cases h

theorem hnn_prelude (hs : HNN s) : HNN (preludeState cfg s a) := by
  have h := hnn_watch (cfg := cfg) a.resid (hnn_seed (cfg := cfg) hs)
  unfold preludeState; dsimp only
  split <;> exact h

/-- `HNN` at the state at the elastic test, from a conforming major's answers (the B2 point's
evaluation is an answer, EV-4). -/
theorem hnn_disp (hs : HNN s) (hc : RefConform cfg s a) : HNN (dispS cfg s a) := by
  have hp := hnn_prelude (cfg := cfg) (a := a) hs
  refine ⟨?_, fun r' h => ?_, ?_⟩
  · show ∀ h, (buildState (preludeState cfg s a) a).ev.h.fin = some h → 0 ≤ h
    unfold buildState; dsimp only
    split
    · rename_i x ev hb
      exact hc.hnn ev (Or.inr (Or.inr (Or.inr (Or.inr (Or.inr ⟨x, hb⟩)))))
    · split_ifs <;> exact hp.1
  · cases h
  · rw [dispS_mir.1]; exact hp.2.2

end Meas

/-! ## 6. P4a: one major -/

section P4a

variable {cfg : Cfg} {O : Oracles σ}

theorem StayL.flags {c : Leaf} (h : StayL c) : c.commits = false ∧ c.resumes = false := by
  rcases h with h | h | h | h <;> cases c <;> simp_all [Leaf.label, Leaf.commits, Leaf.resumes]

theorem disp_clean {s : DState σ} {a : Ans σ} (hb : a.b2 = none) :
    (dispS cfg s a).x = (preludeState cfg s a).x ∧ (dispS cfg s a).ev = (preludeState cfg s a).ev ∧
      (dispS cfg s a).funnel = (preludeState cfg s a).funnel ∧
      (dispS cfg s a).fs = (preludeState cfg s a).fs := by
  simp only [dispS, preDispS, dispatchState, qpState, buildState, hb]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl⟩


end P4a

/-! ## 7. P4b helpers: `started`, the watch, the rollback -/

section P4bH

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

theorem prelude_fs : (preludeState cfg s a).fs = (watchState cfg a.resid (seedState cfg s)).fs := by
  unfold preludeState; dsimp only; split <;> rfl

/-- **The started flag and the watch after a continuing major** (S:9700-9746, S:8615, S:9840):
N1 keeps both; every other continuing leaf passed the prelude, so the funnel is started, and the
watch is cleared (resume) or the post-prelude one. MODEL statement. -/
theorem cont_fs {ra : RestoAns σ} {c : Leaf} {s' : DState σ} (hra : RestoAnsOk cfg O s a ra)
    (h : runMajor cfg a ra s = (c, .cont s')) :
    (a.kf = false ∧ s.rollback.isSome = true ∧ s'.fs = s.fs ∧ s'.started = s.started ∧
        s'.rollback = none) ∨
      (a.kf = true ∧ s'.started = true ∧ (s'.fs = none ∨ s'.fs = (preludeState cfg s a).fs)) := by
  have hd : (dispS cfg s a).fs = (preludeState cfg s a).fs := dispS_mir.1
  have hds : (dispS cfg s a).started = true := dispS_started
  rcases cont_shape hra h with ⟨hk, -, r, hr, -, rfl⟩ |
      ⟨hk, -, ⟨-, r, -, -, rfl⟩ | ⟨-, hw⟩ |
        ⟨-, q, o, xr, -, -, -, -, -, -, -, -, -, h4, -, h6⟩ | ⟨-, hw⟩⟩
  · exact Or.inl ⟨hk, by simp [hr], rfl, rfl, rfl⟩
  · refine Or.inr ⟨hk, ?_, Or.inr (buildState_mir _).1⟩
    exact (buildState_mir _).2.2.trans preludeState_started
  · exact Or.inr ⟨hk, hw.started.trans hds, Or.inr (hw.fs.trans hd)⟩
  · exact Or.inr ⟨hk, h6.trans hds, Or.inl h4⟩
  · obtain ⟨sPre, -, -, -, -, -, -, -, rfl, -, -, -, hfs, hst, -⟩ := hw
    exact Or.inr ⟨hk, hst.trans hds, Or.inr (hfs.trans hd)⟩

/-- **Started and disarmed is absorbing** (S:9742 is the only arming site, under
`¬funnel_started`, S:9700). MODEL statement. -/
theorem absorbing {ra : RestoAns σ} {c : Leaf} {s' : DState σ} (hra : RestoAnsOk cfg O s a ra)
    (h : runMajor cfg a ra s = (c, .cont s')) (hst : s.started = true) (hfs : s.fs = none) :
    s'.started = true ∧ s'.fs = none := by
  have hp : (preludeState cfg s a).fs = none := by
    rw [prelude_fs, show seedState cfg s = s by simp only [seedState, hst, ↓reduceIte],
      watchState_none _ hfs, hfs]
  rcases cont_fs hra h with ⟨-, -, h1, h2, -⟩ | ⟨-, h2, h1 | h1⟩
  · exact ⟨h2.trans hst, h1.trans hfs⟩
  · exact ⟨h2, h1⟩
  · exact ⟨h2, h1.trans hp⟩

/-- A revert leaves the watch cleared after its major. -/
theorem wd_disarms {ra : RestoAns σ} {c : Leaf} {s' : DState σ} (hra : RestoAnsOk cfg O s a ra)
    (h : runMajor cfg a ra s = (c, .cont s')) (hw : WdRev cfg s a) :
    s'.started = true ∧ s'.fs = none := by
  have hp : (preludeState cfg s a).fs = none := by rw [prelude_fs]; exact hw.2.2
  rcases cont_fs hra h with ⟨hk, -⟩ | ⟨-, h2, h1 | h1⟩
  · rw [hw.1] at hk; cases hk
  · exact ⟨h2, h1⟩
  · exact ⟨h2, h1.trans hp⟩

/-- With the warm full-step regime off, the seed never arms the watch (S:9739). -/
theorem seed_fs_cold (hc : ¬ (cfg.warmIngest = true ∧ cfg.warmFullStep = true)) :
    (seedState cfg s).fs = s.fs := by
  unfold seedState
  split_ifs <;> rfl

theorem Leaf.rollback_flags {c : Leaf} (h : c.label = .ROLLBACK) :
    ¬ StayL c ∧ c.resumes = false ∧ c.commits = false := by
  refine ⟨fun hs => ?_, ?_, ?_⟩
  · rcases hs with hs | hs | hs | hs <;> rw [h] at hs <;> cases hs
  · cases c <;> simp_all [Leaf.label, Leaf.resumes]
  · cases c <;> simp_all [Leaf.label, Leaf.commits]

end P4bH


/-! ## 10. The P4 statements (§2.2-§2.5) -/

/-- A major on exposed answers is a `Major` instance (`runMajor_sound`). MODEL statement.
`hq : QP_14 O` dropped as unused (2026-12-18, bounds re-pin Part B). -/
theorem MajorAns.major {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s : DState σ} {r : Outcome σ}
    {a : Ans σ} (h : MajorAns cfg O c s r a) : Major cfg O c s r := by
  obtain ⟨ra, hok, hra, he⟩ := h
  have := runMajor_sound hok hra
  rw [he] at this
  exact this

/-- **Every continuing commit installs one of four points** (bounds re-pin, Part B; a transcription
lemma, the only fact about the commit arm the Part B proofs read): the main or E3 trial
`xTrialB` (A1, A2, A4, A5), the SOC point, a clamp (A3), the slack reset (A6), the failure step, a
clamp (F1). Anchors at `af040ad00`: S:11871-11888, 12147-12148, 12218-12252, 11656-11658, the
commit S:12663-12712. PROVED (transcription). -/
theorem commitPoint_shape {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {a : Ans σ}
    (h : MajorAns cfg O c s (.cont s') a) (hc : c.commits = true) :
    (∃ v, (qsV cfg s a).p = some v ∧ s'.x = xTrialB σ a.zeroed (dispS cfg s a).x v) ∨
      (∃ v, a.socA.p = some v ∧ s'.x = σ.clamp ((dispS cfg s a).x + v)) ∨
      s'.x = a.srX ∨
      (∃ v, a.qs.p = some v ∧ s'.x = σ.clamp ((dispS cfg s a).x + v)) := by
  obtain ⟨ra, -, -, hrun⟩ := h
  have hpath := branch_path (cfg := cfg) (s := s) (a := a)
  unfold runMajor at hrun
  generalize hbr : branch cfg a s = br at hrun hpath
  cases br <;> simp only [finish, Prod.mk.injEq] at hrun <;> obtain ⟨rfl, ho⟩ := hrun
  case f1 v =>
    obtain ⟨-, hp⟩ := hpath
    by_cases hC : C0 (dispS cfg s a) a
    · simp [hC, Leaf.commits] at hc
    · simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at ho
      subst ho
      exact Or.inr (Or.inr (Or.inr ⟨v, hp, rfl⟩))
  case acc xC =>
    obtain ⟨-, hx⟩ := hpath
    by_cases hC : C0 (optS cfg s a) a
    · simp [hC, Leaf.commits] at hc
    · simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at ho
      subst ho
      show (∃ v, (qsV cfg s a).p = some v ∧ xC = xTrialB σ a.zeroed (dispS cfg s a).x v) ∨
        (∃ v, a.socA.p = some v ∧ xC = σ.clamp ((dispS cfg s a).x + v)) ∨ xC = a.srX ∨
        (∃ v, a.qs.p = some v ∧ xC = σ.clamp ((dispS cfg s a).x + v))
      rw [vOut, pipe_xT] at hx
      split_ifs at hx with hA hS
      · cases hx
        exact Or.inr (Or.inr (Or.inl rfl))
      · cases hp : a.socA.p with
        | none => rw [hp] at hx; cases hx
        | some w =>
          rw [hp, Option.map_some] at hx
          cases hx
          exact Or.inr (Or.inl ⟨w, rfl, rfl⟩)
      · cases hp : (qsE a).p with
        | none => rw [hp] at hx; cases hx
        | some w =>
          rw [hp, Option.map_some] at hx
          cases hx
          exact Or.inl ⟨w, hp, rfl⟩
  all_goals simp [Leaf.commits] at hc

/-- **The two pre-moves on the projection** (S:9700-9874). On a measured major (`hkf`; the code
runs the prelude only past the non-finite KKT exit S:9625-9693): at a started state with no revert
the prelude keeps the projection (P6 best tracking and P7 polish move neither `x`, `ev` nor `τ`);
a revert moves to the watch's best point and re-bases CLAMPED, `τ⁺ = (1-κ)·min(h_best, τ) + κτ`
(S:9838-9839), the form of `SqpResumeClamped`, so it never widens. MODEL statement under `PK` and
`HNN`. Correction 3 of 2026-12-17 (`hkf`). Tolerance gaps: ℝ width (FP-11), ℝ `h` (FP-9), `measV`
reads `Rd.toR`; `FunnelStrategy` only; production build only. -/
theorem prelude_proj {P : FunnelParams} {cfg : Cfg} {s : DState σ} {a : Ans σ}
    (hPK : PK P cfg.K) (hs : HNN s) (hkf : a.kf = true) :
    (s.started = true → ¬ WdRev cfg s a → proj (preludeState cfg s a) = proj s) ∧
      (WdRev cfg s a → ∃ w, (seedState cfg s).fs = some w ∧
        proj (preludeState cfg s a) =
          ⟨(w.bx, w.bev), P.clampRebase (seedState cfg s).funnel.τ (measV w.bev).θ⟩) := by
  obtain ⟨-, -, -, hκ, -⟩ := hPK
  rw [proj_prelude]
  constructor
  · intro hst hW
    have hseed : seedState cfg s = s := by simp only [seedState, hst, ↓reduceIte]
    rw [hseed]
    rcases watch_cases (cfg := cfg) a.resid s with ⟨-, he⟩ | ⟨w, w₁, -, he, -⟩ |
        ⟨w, hw, -, -, -, hfs, -, -⟩
    · rw [he]
    · rw [he]; rfl
    · exfalso; apply hW
      exact ⟨hkf, by rw [hseed, hw]; rfl, by rw [hseed]; exact hfs⟩
  · intro hW
    obtain ⟨-, hsome, hnone⟩ := hW
    have hnn := hnn_seed (cfg := cfg) hs
    rcases watch_cases (cfg := cfg) a.resid (seedState cfg s) with ⟨hf, -⟩ | ⟨w, w₁, -, he, -⟩ |
        ⟨w, hw, hx, hev, hF, -, -, -⟩
    · rw [hf] at hsome; cases hsome
    · rw [he] at hnone; cases hnone
    · refine ⟨w, hw, ?_⟩
      simp only [proj, hx, hev, hF, FunnelSt.resume, FunnelParams.clampRebase, hκ,
        measV_θ_toR (hnn.2.2 w hw)]

/-- **SR-2 for one major, from the post-prelude state** (the seed and the watchdog revert are
pre-moves, `prelude_proj`). A measured continuing major with no B2, no armed commit, no zero-step
commit and no rollback is, on the projection from `m := preludeState …`: a reference step of the
published funnel at the one-step data `stepLS` (a commit: the judge's tests FC:51-110 with
`η = σA`, the committed evaluation the judged one, EV-8), a resume (`ResumeStep`, the floored
re-base at `af040ad00`, RS-8 and RS-22), or a stay. CONDITIONAL SCHEMA on `PK`, RS-22, `RefConform` (EV-4/EV-8),
`HNN` and the mirror. Corrections 1 and 2 of 2026-12-17 (`hm`, the rollback conjunct); `hq`
dropped. Tolerance gaps: ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`; the trial-family
reading of `α`; `FunnelStrategy` only; production build only. -/
theorem sr2_major_post {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {c : Leaf}
    {s s' : DState σ} {a : Ans σ} (hPK : PK P cfg.K) (hr : RS_22 O) (hs : HNN s)
    (hm : Mirror s) (h : MajorRef cfg O c s (.cont s') a) (hkf : a.kf = true)
    (hmain : ¬ ExcAt cfg c s a .boxProject ∧ ¬ ExcAt cfg c s a .fullStep ∧
      ¬ ExcAt cfg c s a .zeroStep ∧ ¬ ExcAt cfg c s a .rollback) :
    let m := preludeState cfg s a
    (c.commits = true → ∃ pr : ℝ,
        RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj s').x pr) (proj m) (proj s')) ∧
      (c.resumes = true → ResumeStep P cfg.rrr (proj m) (proj s')) ∧
      (c.commits = false → c.resumes = false → proj s' = proj m) := by
  intro m
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  obtain ⟨hbox, hfull, hzero, hrbk⟩ := hmain
  rcases cont_shape hra hrun with ⟨hk, -⟩ | ⟨-, hPt, hcase⟩
  · rw [hk] at hkf; cases hkf
  have hb2 : a.b2 = none := by
    rcases hb : a.b2 with _ | p
    · rfl
    · exact absurd ⟨hkf, hPt, by simp [hb]⟩ hbox
  obtain ⟨dx, dev, dF, -⟩ := disp_clean (cfg := cfg) (s := s) hb2
  have hnm : HNN m := hnn_prelude hs
  rcases hcase with ⟨hc, -⟩ | ⟨hst, hw⟩ |
      ⟨hres, q, o, xr, -, -, hqτ, -, -, ⟨i, hi⟩, h1, h2, h3, -, -, -⟩ | ⟨hcom, hw⟩
  · exact absurd (by rw [hc]; rfl) hrbk
  · obtain ⟨hc1, hc2⟩ := hst.flags
    refine ⟨fun h => (by rw [hc1] at h; cases h), fun h => (by rw [hc2] at h; cases h), fun _ _ => ?_⟩
    show (⟨(s'.x, s'.ev), s'.funnel.τ⟩ : St (Pt σ) ℝ) = ⟨(m.x, m.ev), m.funnel.τ⟩
    rw [hw.x, hw.ev, hw.tau, dx, dev, dF]
  · have hc1 : c.commits = false := by
      cases hcc : c.commits
      · rfl
      · rw [Leaf.resumes_of_commits hcc] at hres; cases hres
    refine ⟨fun h => (by rw [hc1] at h; cases h), fun _ => ?_, fun _ h => by rw [hres] at h; cases h⟩
    obtain ⟨hev, hnn'⟩ := hr i o hi
    have hθ : (measV o.evr).θ = o.hR.toR := by
      rw [measV_θ_toR (by rw [hev]; exact hnn'), hev]
    have he : proj s' = ⟨(xr, o.evr), P.floorRebase (proj m).s (measV (xr, o.evr).2).θ⟩ := by
      show (⟨(s'.x, s'.ev), s'.funnel.τ⟩ : St (Pt σ) ℝ) = _
      rw [h1, h2, h3, hqτ, dF]
      simp only [FunnelParams.floorRebase, FunnelParams.rebase, proj, hθ, hPK.2.2.2.1]
      rfl
    rw [he]; exact ResumeStep.feasibility _ _
  · obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F, rfl, -, -, -, -, -, -, -, hfo, hho, -,
      hjudge, hconf⟩ := hw
    refine ⟨fun _ => ?_, fun h => (by rw [Leaf.resumes_of_commits hcom] at h; cases h),
      fun h => by rw [hcom] at h; cases h⟩
    rcases hjudge with hz | ⟨G, v, rc, hv, hG, hGf, hj⟩
    · exact absurd hz hzero
    · have hmfs : m.fs = none := by
        rcases hfs : m.fs with _ | w
        · rfl
        · exact absurd ⟨hkf, by simp [m, hfs], hcom⟩ hfull
      have hGfull : G.full = false := by
        rw [hGf, dF]
        have := (mirror_prelude (cfg := cfg) (a := a) hm).1
        rw [show (preludeState cfg s a).fs = none from hmfs] at this
        simpa using this
      have hnew : a.evC.f = ctx.fNew ∧ a.evC.h = ctx.hNew := by
        rcases hconf with ⟨hP, rfl⟩ | ⟨hP, hF, rfl⟩
        · exact hrc.commitEv hP
        · exact hrc.failEv hP hF
      exact refStep_of_judge hPK hj hv hGfull (st := proj m)
        (e' := (proj (commitState cfg sPre a xC seedC fail binding ctx feas F)).x)
        (by rw [hG]; exact congrArg FunnelSt.τ dF.symm) (by rw [hfo, dev]; rfl) hho.symm
        hnew.1 hnew.2 hnm.1
        (hrc.hnn a.evC (Or.inr (Or.inr (Or.inr (Or.inr (Or.inl rfl))))))

/-- **SR-2 for one major** (the classification table, notes §2.3). Outside the six exceptional
classes, a continuing major's projection is a reference step of the published funnel at the
one-step data (A1/A2 and the SOC, slack-reset and failure-step commits, each judged with one
`pred_df`, H1), a resume from the requester (E2, F3, X2, X3), or a stay (X1, F2, E1, Z0).
CONDITIONAL SCHEMA on `PK`, RS-22, `RefConform` (EV-4/EV-8), `HNN` and the mirror. Correction 1
of 2026-12-17 (`hm`); `hq` dropped. Tolerance gaps: ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads
`Rd.toR` (no judged path reads a NaN, FC:51-52); the trial-family reading of `α`; `σA = η` (H1);
`FunnelStrategy` only; production build only. -/
theorem sr2_major {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {a : Ans σ} (hPK : PK P cfg.K) (hr : RS_22 O) (hs : HNN s) (hm : Mirror s)
    (h : MajorRef cfg O c s (.cont s') a) (hclean : ∀ e, ¬ ExcAt cfg c s a e) :
    (c.commits = true → ∃ pr : ℝ,
        RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj s').x pr) (proj s) (proj s')) ∧
      (c.resumes = true → ResumeStep P cfg.rrr (proj s) (proj s')) ∧
      (c.commits = false → c.resumes = false → proj s' = proj s) := by
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  have hkf : a.kf = true := by
    rcases cont_shape hra hrun with ⟨-, hc, -⟩ | ⟨hk, -⟩
    · exact absurd (by rw [hc]; rfl) (hclean .rollback)
    · exact hk
  have hst : s.started = true := by
    cases h' : s.started
    · exact absurd ⟨hkf, h'⟩ (hclean .seed)
    · rfl
  have hp := (prelude_proj hPK hs hkf).1 hst (hclean .wdRestore)
  have key := sr2_major_post hPK hr hs hm ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ hkf
    ⟨hclean .boxProject, hclean .fullStep, hclean .zeroStep, hclean .rollback⟩
  dsimp only at key
  rw [hp] at key
  exact key

/-- **Every stored `h` stays nonnegative** (the write census of `ev`: a commit installs `evC`,
EV-4; a resume installs `ev_r`, RS-22; B2 installs its answer, EV-4; the rollback and the revert
restore snapshots). MODEL statement under RS-22 and `RefConform`. Tolerance gaps: ℝ `h` (FP-9);
production build only. -/
theorem hnn_step {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {a : Ans σ}
    (hr : RS_22 O) (hs : HNN s) (h : MajorRef cfg O c s (.cont s') a) : HNN s' := by
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  have hd := hnn_disp hs hrc
  have hp := hnn_prelude (cfg := cfg) (a := a) hs
  rcases cont_shape hra hrun with ⟨-, -, r, hr', -, rfl⟩ |
      ⟨-, -, ⟨-, r, hr', -, rfl⟩ | ⟨-, hw⟩ |
        ⟨-, q, o, xr, -, -, -, -, -, ⟨i, hi⟩, h1, h2, h3, h4, h5, h6⟩ | ⟨-, hw⟩⟩
  · exact ⟨fun h hh => hs.2.1 r hr' h hh, fun r' h => (by cases h), fun w h => hs.2.2 w h⟩
  · rw [buildState_rollback] at hr'
    refine ⟨fun h hh => hp.2.1 r hr' h hh, fun r' h => (by cases h), fun w h => ?_⟩
    have e : (contState (rollbackState cfg r a.rbBest (buildState (preludeState cfg s a) a)) a).fs =
        (preludeState cfg s a).fs := (buildState_mir _).1
    rw [e] at h; exact hp.2.2 w h
  · refine ⟨by rw [hw.ev]; exact hd.1, fun r' h => (by rw [hw.rb] at h; cases h), fun w h => ?_⟩
    rw [hw.fs] at h; exact hd.2.2 w h
  · obtain ⟨hev, hnn'⟩ := hr i o hi
    refine ⟨by rw [h2, hev]; exact hnn', fun r' h => (by rw [h5] at h; cases h),
      fun w h => by rw [h4] at h; cases h⟩
  · obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F, rfl, -, hev, -, hfs, -⟩ := hw
    refine ⟨hrc.hnn a.evC (Or.inr (Or.inr (Or.inr (Or.inr (Or.inl rfl))))), fun r' h => ?_,
      fun w h => ?_⟩
    · simp only [commitState, Option.some.injEq] at h
      rw [← h]; show ∀ h, sPre.ev.h.fin = some h → 0 ≤ h
      rw [hev]; exact hd.1
    · simp only [commitState] at h; rw [hfs] at h; exact hd.2.2 w h

/-- **The resumed width is the floored re-base** (a transcription identity; RS-8 at `af040ad00`:
`admit h_r ∘ resume h_r`, S:8756 then S:8761-8763). MODEL statement under `PK`. Tolerance gaps:
ℝ width (FP-11); `FunnelStrategy` only. -/
theorem resumeState_tau {P : FunnelParams} {cfg : Cfg} {s : DState σ} {o : SubOut σ}
    {xr : Vec σ.n} (hPK : PK P cfg.K) :
    (resumeState cfg s o xr).funnel.τ = P.floorRebase s.funnel.τ o.hR.toR := by
  simp only [resumeState, FunnelSt.admit, FunnelSt.resume, FunnelParams.floorRebase,
    FunnelParams.rebase, hPK.2.2.2.1]

/-- **Membership after every restoration resume** (both arms and the all-rows continuation reach
S:8756-8763 at `af040ad00`). `measV` reads `max 0 h.toR`; RS-22 gives `evr.h = hR` and `hR ≥ 0`
when finite, and `toR` of a non-finite reading is `0`, so `θ = hR.toR ≤ max _ hR.toR`. Not after
the watchdog revert or the warm ingest, which keep the bare `resume` (F26). MODEL statement under
RS-22. Tolerance gaps: ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`; `FunnelStrategy`
only. -/
theorem resumeState_member {cfg : Cfg} {O : Oracles σ} {s : DState σ} {i : SubIn σ}
    {o : SubOut σ} {xr : Vec σ.n} (hr22 : RS_22 O) (hsub : O.sub i o) :
    Member (resumeState cfg s o xr) := by
  obtain ⟨hev, hnn⟩ := hr22 i o hsub
  show (measV o.evr).θ ≤ max ((1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * s.funnel.τ) o.hR.toR
  rw [measV_θ_toR (by rw [hev]; exact hnn), hev]
  exact le_max_right _ _

/-- A projected resume whose returned point meets the reduction gate is a `ReductionArmF` step
of `SqpResume` (definitional; added 2026-12-18 in place of the retired `resumeStep_reductionArm`,
which concluded the Eq. (13) arm `ReductionArm` and is false at `af040ad00`). RULE-LEVEL. -/
theorem resumeStep_reductionArmF {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hred : ∃ y, st'.x = y ∧ (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArmF P κr (stepLS st'.x 0) st st' := by
  obtain ⟨y, hy, hred⟩ := hred
  cases h with
  | feasibility y' =>
    simp only at hy; subst hy; exact ⟨_, hred, rfl⟩
  | reduction y' _ _ =>
    simp only at hy; subst hy; exact ⟨_, hred, rfl⟩

/-- **The seed is the first major only** (S:9700-9746: `funnel_started` is written only there,
to `true`, S:9745). MODEL statement. Tolerance gaps: production build only. -/
theorem started_after_first {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N : ℕ} (h0 : Init cfg (seq 0))
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k)) :
    ∀ k, 1 ≤ k → k ≤ N → (seq k).started = true := by
  intro k hk1 hkN
  induction k with
  | zero => omega
  | succ k ih =>
    obtain ⟨ra, -, hra, hrun⟩ := hrun k (by omega)
    rcases cont_fs hra hrun with ⟨-, hrb, -, h2, -⟩ | ⟨-, h2, -⟩
    · rcases Nat.eq_zero_or_pos k with rfl | hpos
      · rw [h0.2.2.2.2.2.2.2.1] at hrb; cases hrb
      · rw [h2]; exact ih hpos (by omega)
    · exact h2

/-- **At most one watchdog restore per solve** (S:9742 is the one arming site, under
`¬funnel_started`; the revert S:9840 and the resume S:8615 disarm; nothing re-arms). The count
includes the run's last major `N`, which may be terminal. MODEL statement. `h0` and `hlast`
dropped 2026-12-17. ATTAINED (count exactly one) by `SqpDriverSr2Model.wd_count_eq_one`.
Tolerance gaps: production build only; the counter `watchdog_restores` (S:9873) is the assert
channel. -/
theorem wd_restore_le_one {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N : ℕ}
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k)) :
    ((Finset.range (N + 1)).filter (fun k => WdRev cfg (seq k) (ans k))).card ≤ 1 := by
  have hab : ∀ j, j < N → WdRev cfg (seq j) (ans j) →
      ∀ i, j + 1 ≤ i → i ≤ N → (seq i).started = true ∧ (seq i).fs = none := by
    intro j hj hw i hi hiN
    induction i, hi using Nat.le_induction with
    | base =>
      obtain ⟨ra, -, hra, hrun⟩ := hrun j hj
      exact wd_disarms hra hrun hw
    | succ i hi ih =>
      obtain ⟨hst, hfs⟩ := ih (by omega)
      obtain ⟨ra, -, hra, hrun⟩ := hrun i (by omega)
      exact absorbing hra hrun hst hfs
  refine Finset.card_le_one.mpr fun j hj k hk => ?_
  simp only [Finset.mem_filter, Finset.mem_range] at hj hk
  have key : ∀ j k, j < k → k < N + 1 → WdRev cfg (seq j) (ans j) →
      ¬ WdRev cfg (seq k) (ans k) := by
    intro j k hjk hkN hwj hwk
    obtain ⟨hst, hfs⟩ := hab j (by omega) hwj k (by omega) (by omega)
    have := hwk.2.1
    rw [show seedState cfg (seq k) = seq k by simp only [seedState, hst, ↓reduceIte], hfs] at this
    cases this
  by_contra hne
  rcases Nat.lt_or_gt_of_ne hne with hlt | hlt
  · exact key j k hlt hk.1 hj.2 hk.2
  · exact key k j hlt hj.1 hk.2 hj.2

/-- **No restore without the warm full-step regime** (the arming needs
`warm_state_ingest ∧ warm_full_step`, S:9739). MODEL statement. -/
theorem wd_needs_arming {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ} {a : Ans σ}
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) (hw : WdRev cfg s a) :
    cfg.warmIngest = true ∧ cfg.warmFullStep = true := by
  by_contra hc
  have hnone : ∀ t, Reach cfg O s₀ t → t.fs = none := by
    intro t ht
    induction ht with
    | refl => exact h0.2.2.2.2.2.2.2.2.1
    | tail _ hst ih =>
      obtain ⟨c, hc'⟩ := hst
      obtain ⟨a', ra, -, hra, hrun⟩ := runMajor_complete hc'
      rcases cont_fs hra hrun with ⟨-, -, h1, -, -⟩ | ⟨-, -, h1 | h1⟩
      · exact h1.trans ih
      · exact h1
      · rw [h1, prelude_fs, watchState_none _ (by rw [seed_fs_cold hc]; exact ih), seed_fs_cold hc,
          ih]
  have := hw.2.1
  rw [seed_fs_cold hc, hnone s hr] at this
  cases this

/-- **Once started and disarmed, the mode never comes back** (S:9700, S:9742). MODEL
statement. -/
theorem fs_disarm_absorbing {cfg : Cfg} {O : Oracles σ} {s s' : DState σ} {c : Leaf}
    (hst : s.started = true) (hfs : s.fs = none) (h : Major cfg O c s (.cont s')) :
    s'.started = true ∧ s'.fs = none := by
  obtain ⟨a, ra, -, hra, hrun⟩ := runMajor_complete h
  exact absorbing hra hrun hst hfs

/-- **The rollback is an undo** (C1 arms the snapshot, S:12121-12158; N1/N2 restore it,
S:9447-9472): a rollback major follows a commit and returns the projection to that commit's
pre-commit (post-prelude, post-build) projection; the committed funnel retracts to the post-prelude
width (FH:441-446). MODEL statement. Tolerance gaps: ℝ width (FP-11); production build only. -/
theorem rollback_undo {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ} {leaf : ℕ → Leaf}
    {ans : ℕ → Ans σ} {N k : ℕ} (h0 : Init cfg (seq 0))
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hk : k < N) (hl : (leaf k).label = .ROLLBACK) :
    ∃ j, k = j + 1 ∧ (leaf j).commits = true ∧
      proj (seq (k + 1)) = proj (buildState (preludeState cfg (seq j) (ans j)) (ans j)) := by
  obtain ⟨ra, -, hra, hrun'⟩ := hrun k hk
  obtain ⟨hnS, hnR, hnC⟩ := Leaf.rollback_flags hl
  -- the rollback restores the snapshot `r` armed at the major-start state
  have hrb : ∃ r F, (seq k).rollback = some r ∧ (seq k).funnel = F ∧
      proj (seq (k + 1)) = ⟨(r.x, r.ev), (FunnelSt.retract F).τ⟩ := by
    rcases cont_shape hra hrun' with ⟨-, -, r, hr, -, he⟩ |
        ⟨-, -, ⟨-, r, hr, -, he⟩ | ⟨hs, -⟩ | ⟨hres, -⟩ | ⟨hcom, -⟩⟩
    · exact ⟨r, _, hr, rfl, by rw [he]; rfl⟩
    · rw [buildState_rollback] at hr
      have hr0 : (seq k).rollback = some r := by
        rcases preludeState_rollback (cfg := cfg) (s := seq k) (a := ans k) with e | e
        · rw [← e]; exact hr
        · rw [e] at hr; cases hr
      have hst : (seq k).started = true := by
        rcases Nat.eq_zero_or_pos k with rfl | hpos
        · rw [h0.2.2.2.2.2.2.2.1] at hr0; cases hr0
        · exact started_after_first h0 hrun k hpos hk.le
      refine ⟨r, _, hr0, rfl, ?_⟩
      rw [he]
      show (⟨(r.x, r.ev), (FunnelSt.retract (buildState (preludeState cfg (seq k) (ans k))
        (ans k)).funnel).τ⟩ : St (Pt σ) ℝ) = _
      rw [(buildState_rej _).2.2.2]
      rcases preludeState_funnel_or_disarmed (cfg := cfg) (a := ans k) hst with e | e
      · rw [e]
      · rw [e] at hr; cases hr
    · exact absurd hs hnS
    · rw [hnR] at hres; cases hres
    · rw [hnC] at hcom; cases hcom
  obtain ⟨r, F, hr, hF, hp⟩ := hrb
  rcases Nat.eq_zero_or_pos k with rfl | hpos
  · rw [h0.2.2.2.2.2.2.2.1] at hr; cases hr
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  obtain ⟨ra', -, hra', hrunj⟩ := hrun j (by omega)
  rcases cont_shape hra' hrunj with ⟨-, -, r₁, -, -, he⟩ |
      ⟨-, -, ⟨-, r₁, -, -, he⟩ | ⟨-, hw⟩ | ⟨-, q, o, xr, -, -, -, -, -, -, -, -, -, -, h5, -⟩ |
        ⟨hcom, hw⟩⟩
  · rw [he] at hr; cases hr
  · rw [he] at hr; cases hr
  · rw [hw.rb] at hr; cases hr
  · rw [h5] at hr; cases hr
  · refine ⟨j, rfl, hcom, ?_⟩
    obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F', he, hx, hev, -, -, -, -, -, -, -, hret,
      -⟩ := hw
    rw [he] at hr hF
    simp only [commitState, Option.some.injEq] at hr hF
    rw [hp, ← hr, ← hF, hret]
    show (⟨(sPre.x, sPre.ev), _⟩ : St (Pt σ) ℝ) = _
    rw [hx, hev]; rfl

/-! ## 8. P4c helpers: the undone pair, the clean build, the conversion to run-built data -/

section P4cH

variable {O : Oracles σ}

/-- **A rollback undoes the commit just before it** (two majors, any two configurations: the
budget-lifted run reads each major at its own budget). The rollback major restores the snapshot
the commit armed (C1, S:12121-12158; N1/N2, S:9447-9472): the commit's pre-commit point and
evaluation, and `retract` of the committed funnel, which is the post-prelude width. It also halves
the pre-commit radius off the floor and leaves the rung set cleared. MODEL statement. -/
theorem undo_pair {cfg₁ cfg₂ : Cfg} {sj sk sk' : DState σ} {aj ak : Ans σ} {raj rak : RestoAns σ}
    {cj ck : Leaf} (hraj : RestoAnsOk cfg₁ O sj aj raj)
    (hj : runMajor cfg₁ aj raj sj = (cj, .cont sk)) (hrak : RestoAnsOk cfg₂ O sk ak rak)
    (hk : runMajor cfg₂ ak rak sk = (ck, .cont sk')) (hl : ck.label = .ROLLBACK) :
    cj.commits = true ∧ aj.kf = true ∧ Ptest cfg₁ (preludeState cfg₁ sj aj) aj ∧
      proj sk' = proj (buildState (preludeState cfg₁ sj aj) aj) ∧
      sk'.Δ = shrunk cfg₂.Δmax sj.Δ ∧ ¬ shrinkHitsFloor cfg₂.Δmin sj.Δ ∧ sk'.rungs = ∅ := by
  obtain ⟨hnS, hnR, hnC⟩ := Leaf.rollback_flags hl
  -- the rollback major: the snapshot `r`, the state `X` it rolls back
  have hrb : ∃ r X, sk.rollback = some r ∧ X.rollback = some r ∧ RB cfg₂ X ∧
      (X = sk ∨ X = buildState (preludeState cfg₂ sk ak) ak) ∧
      sk' = contState (rollbackState cfg₂ r ak.rbBest X) ak := by
    rcases cont_shape hrak hk with ⟨-, -, r, hr, hRB, he⟩ |
        ⟨-, -, ⟨-, r, hr, hRB, he⟩ | ⟨hs, -⟩ | ⟨hres, -⟩ | ⟨hcom, -⟩⟩
    · exact ⟨r, sk, hr, hr, hRB, Or.inl rfl, he⟩
    · have hr0 : sk.rollback = some r := by
        rw [buildState_rollback] at hr
        rcases preludeState_rollback (cfg := cfg₂) (s := sk) (a := ak) with e | e
        · rw [← e]; exact hr
        · rw [e] at hr; cases hr
      exact ⟨r, _, hr0, hr, hRB, Or.inr rfl, he⟩
    · exact absurd hs hnS
    · rw [hnR] at hres; cases hres
    · rw [hnC] at hcom; cases hcom
  obtain ⟨r, X, hr, hXr, hRB, hX, rfl⟩ := hrb
  -- the major before: only a commit arms the snapshot
  rcases cont_shape hraj hj with ⟨-, -, r₁, -, -, he⟩ |
      ⟨hkf, hPt, ⟨-, r₁, -, -, he⟩ | ⟨-, hw⟩ | ⟨-, q, o, xr, -, -, -, -, -, -, -, -, -, -, h5, -⟩ |
        ⟨hcom, hw⟩⟩
  · rw [he] at hr; cases hr
  · rw [he] at hr; cases hr
  · rw [hw.rb] at hr; cases hr
  · rw [h5] at hr; cases hr
  obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F, rfl, hx, hev, hΔ, -, hst, hrg, -, -, -,
    hret, -⟩ := hw
  simp only [commitState, Option.some.injEq] at hr
  subst hr
  have hst' : (commitState cfg₁ sPre aj xC seedC fail binding ctx feas F).started = true := by
    simp only [commitState]; rw [hst]; exact dispS_started
  -- the rolled-back state's funnel, rungs and snapshot
  have hXf : X.funnel = F ∧ X.rungs = ∅ := by
    rcases hX with rfl | rfl
    · exact ⟨rfl, hrg⟩
    · refine ⟨?_, ?_⟩
      · rw [(buildState_rej _).2.2.2]
        rcases preludeState_funnel_or_disarmed (cfg := cfg₂) (a := ak) hst' with e | e
        · rw [e]; rfl
        · rw [buildState_rollback, e] at hXr; cases hXr
      · rw [buildState_rungs, preludeState_rungs]; exact hrg
  obtain ⟨r', hr', -, hfl⟩ := hRB
  rw [hXr, Option.some.injEq] at hr'
  subst hr'
  have hΔj : sPre.Δ = sj.Δ := hΔ.trans dispS_frame.Δ
  refine ⟨hcom, hkf, hPt, ?_, ?_, ?_, ?_⟩
  · show (⟨(sPre.x, sPre.ev), (FunnelSt.retract X.funnel).τ⟩ : St (Pt σ) ℝ) = _
    rw [hXf.1, hret, hx, hev]; rfl
  · simp only [contState, rollbackState, hΔj]
  · rw [← hΔj]; exact hfl
  · simp only [contState, rollbackState, hXf.2]

/-- The clean build: started, measured, no revert, no B2, the build keeps the projection. -/
theorem proj_build_clean {P : FunnelParams} {cfg : Cfg} {s : DState σ} {a : Ans σ}
    (hPK : PK P cfg.K) (hs : HNN s) (hkf : a.kf = true) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) (hb : a.b2 = none) :
    proj (buildState (preludeState cfg s a) a) = proj s := by
  rw [← (prelude_proj hPK hs hkf).1 hst hW]
  simp only [proj, buildState, hb]
  split_ifs <;> rfl

/-- One-step data to run-built data (the trial-family reading, `runLS`): a reference step whose
trial is the run's `(j+1)`-th point and whose model value is `-pr j` is a reference step at
`α = j + 1` of the run-built data. The KLV switching test (10) does not read `α`. -/
theorem refStep_runLS {P : FunnelParams} {η : ℝ} {E : ℕ → Pt σ} {pr : ℕ → ℝ} {j : ℕ}
    {st st' : St (Pt σ) ℝ} {e' : Pt σ} {p : ℝ} (he : E (j + 1) = e') (hp : pr j = p)
    (h : RefStep (P.strategy P.klvUpdate) η (stepLS e' p) st st') :
    RefStep (P.strategy P.klvUpdate) η (runLS E pr) st st' := by
  have hα : (0 : ℝ) < ((j + 1 : ℕ) : ℝ) := by positivity
  have key : (runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ) = e' := by
    simp only [runLS, Nat.ceil_natCast, he]
  have km : (runLS E pr).model st.x ((j + 1 : ℕ) : ℝ) = -p := by
    simp only [runLS, Nat.ceil_natCast, Nat.add_sub_cancel, hp]
  cases h with
  | f α _ hF =>
    have hs : (⟨e', st.s⟩ : St (Pt σ) ℝ) = ⟨(runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ), st.s⟩ := by
      rw [key]
    show RefStep _ _ _ st ⟨e', st.s⟩
    rw [hs]
    refine RefStep.f st _ hα ⟨?_, ?_, ?_⟩
    · show (measV ((runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ)).2).θ ≤ st.s
      rw [key]; exact hF.1
    · show P.switching (measV st.x.2) ((runLS E pr).model st.x ((j + 1 : ℕ) : ℝ))
        ((j + 1 : ℕ) : ℝ)
      rw [km]; exact hF.2.1
    · show (measV ((runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ)).2).φ ≤
        (measV st.x.2).φ + η * (runLS E pr).model st.x ((j + 1 : ℕ) : ℝ)
      rw [key, km]; exact hF.2.2
  | h α _ hH =>
    have hs : (⟨e', P.klvUpdate st.s (measV st.x.2) (measV e'.2)⟩ : St (Pt σ) ℝ) =
        ⟨(runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ),
          P.klvUpdate st.s (measV st.x.2) (measV ((runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ)).2)⟩ := by
      rw [key]
    show RefStep _ _ _ st ⟨e', P.klvUpdate st.s (measV st.x.2) (measV e'.2)⟩
    rw [hs]
    refine RefStep.h st _ hα ⟨?_, ?_, ?_⟩
    · show (measV ((runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ)).2).θ ≤ st.s
      rw [key]; exact hH.1
    · show ¬ P.switching (measV st.x.2) ((runLS E pr).model st.x ((j + 1 : ℕ) : ℝ))
        ((j + 1 : ℕ) : ℝ)
      rw [km]; exact hH.2.1
    · show (measV ((runLS E pr).trial st.x ((j + 1 : ℕ) : ℝ)).2).θ ≤ P.β * st.s
      rw [key]; exact hH.2.2
  | restore y hθ hm hpr => exact RefStep.restore st y hθ hm hpr

end P4cH

/-- **SR-2 on one solve (prefix form).** From `K₀` on (past the seed and the one revert, in the
regime), every major is a reference step, a resume, a stay, or an undo of the step before it.
CONDITIONAL SCHEMA on `PK`, RS-22, `RefConform` and the regime (Rg-B2, Rg-Z [I], pending
P4-RG-B2 / P4-RG-Z; Rg-FS [Hyp] in the warm regime). Tolerance gaps: ℝ width (FP-11), ℝ `h`
(FP-9), `measV` reads `Rd.toR`; the trial-family reading of `α`; `FunnelStrategy` only; production build only. -/
theorem sr2_prefix {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N K₀ : ℕ} (hPK : PK P cfg.K)
    (hr : RS_22 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k < N, MajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hK : 1 ≤ K₀) (hwd : ∀ k, K₀ ≤ k → k < N → ¬ WdRev cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → k < N → Regime cfg (leaf k) (seq k) (ans k))
    (hK0 : K₀ < N → (leaf K₀).label ≠ .ROLLBACK) :
    ∃ (cls : ℕ → StepCls) (pr : ℕ → ℝ), ∀ k, K₀ ≤ k → k < N →
      (cls k = .ref →
        RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x (pr k))
          (proj (seq k)) (proj (seq (k + 1))) ∨
        ((leaf k).resumes = true ∧ ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1))))) ∧
      (cls k = .stay → proj (seq (k + 1)) = proj (seq k)) ∧
      (cls k = .undo → K₀ < k ∧ cls (k - 1) = .ref ∧ proj (seq (k + 1)) = proj (seq (k - 1))) := by
  -- the invariants along the run: the mirror (`mirror_step`) and `HNN` (`hnn_step`)
  have hinv : ∀ k ≤ N, Mirror (seq k) ∧ HNN (seq k) := by
    intro k hk
    induction k with
    | zero =>
      refine ⟨?_, hnn0⟩
      have hfs := h0.2.2.2.2.2.2.2.2.1
      have hfull := h0.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2
      simp [Mirror, hfs, hfull]
    | succ k ih =>
      obtain ⟨hm, hn⟩ := ih (by omega)
      exact ⟨mirror_step hm ((hrun k (by omega)).1.major), hnn_step hr hn (hrun k (by omega))⟩
  have hstart : ∀ k, 1 ≤ k → k ≤ N → (seq k).started = true :=
    started_after_first h0 (fun k hk => (hrun k hk).1)
  -- the classification
  let cls : ℕ → StepCls := fun k =>
    if (leaf k).label = .ROLLBACK then .undo
    else if (leaf k).commits = true ∨ (leaf k).resumes = true then .ref else .stay
  -- one major in the regime, not a rollback: `sr2_major`
  have hclean : ∀ k, K₀ ≤ k → k < N → (leaf k).label ≠ .ROLLBACK →
      ((leaf k).commits = true → ∃ pr : ℝ,
          RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x pr)
            (proj (seq k)) (proj (seq (k + 1)))) ∧
        ((leaf k).resumes = true → ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1)))) ∧
        ((leaf k).commits = false → (leaf k).resumes = false →
          proj (seq (k + 1)) = proj (seq k)) := by
    intro k hk hkN hnr
    obtain ⟨hm, hn⟩ := hinv k hkN.le
    refine sr2_major hPK hr hn hm (hrun k hkN) fun e => ?_
    cases e
    · rintro ⟨-, h⟩; rw [hstart k (by omega) hkN.le] at h; cases h
    · exact hwd k hk hkN
    · exact (hreg k hk hkN).1
    · exact (hreg k hk hkN).2.2
    · exact (hreg k hk hkN).2.1
    · exact hnr
  have hpr : ∀ k, ∃ p : ℝ, K₀ ≤ k → k < N → (leaf k).label ≠ .ROLLBACK →
      (leaf k).commits = true →
      RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x p)
        (proj (seq k)) (proj (seq (k + 1))) := by
    intro k
    by_cases h : K₀ ≤ k ∧ k < N ∧ (leaf k).label ≠ .ROLLBACK ∧ (leaf k).commits = true
    · obtain ⟨p, hp⟩ := (hclean k h.1 h.2.1 h.2.2.1).1 h.2.2.2
      exact ⟨p, fun _ _ _ _ => hp⟩
    · exact ⟨0, fun h1 h2 h3 h4 => absurd ⟨h1, h2, h3, h4⟩ h⟩
  choose pr hpr using hpr
  refine ⟨cls, pr, fun k hk hkN => ⟨fun hc => ?_, fun hc => ?_, fun hc => ?_⟩⟩
  · have hnr : (leaf k).label ≠ .ROLLBACK := fun h => by simp [cls, h] at hc
    have hcr : (leaf k).commits = true ∨ (leaf k).resumes = true := by
      by_contra hn; simp [cls, hnr, hn] at hc
    rcases hcr with hcm | hrs
    · exact Or.inl (hpr k hk hkN hnr hcm)
    · exact Or.inr ⟨hrs, (hclean k hk hkN hnr).2.1 hrs⟩
  · have hnr : (leaf k).label ≠ .ROLLBACK := fun h => by simp [cls, h] at hc
    have hcr : ¬ ((leaf k).commits = true ∨ (leaf k).resumes = true) := by
      intro hn; simp [cls, hnr, hn] at hc
    push Not at hcr
    exact (hclean k hk hkN hnr).2.2 (by simpa using hcr.1) (by simpa using hcr.2)
  · have hl : (leaf k).label = .ROLLBACK := by
      by_contra hn; simp only [cls, hn, ↓reduceIte] at hc; split_ifs at hc
    obtain ⟨j, rfl, hcom, hp⟩ := rollback_undo h0 (fun k hk => (hrun k hk).1) hkN hl
    have hjK : K₀ ≤ j := by
      rcases Nat.lt_or_ge j K₀ with h | h
      · have : K₀ = j + 1 := by omega
        exact absurd (this ▸ hl) (hK0 (by omega))
      · exact h
    have hjnr : (leaf j).label ≠ .ROLLBACK := fun h => by
      rw [(Leaf.rollback_flags h).2.2] at hcom; cases hcom
    refine ⟨by omega, by simp [cls, hjnr, hcom], ?_⟩
    obtain ⟨⟨ra, -, hra, hrunj⟩, -⟩ := hrun j (by omega)
    obtain ⟨⟨ra', -, hra', hrunk⟩, -⟩ := hrun (j + 1) hkN
    obtain ⟨-, hkf, hPt, -⟩ := undo_pair hra hrunj hra' hrunk hl
    have hb : (ans j).b2 = none := by
      rcases hb : (ans j).b2 with _ | p
      · rfl
      · exact absurd ⟨hkf, hPt, by simp [hb]⟩ (hreg j hjK (by omega)).1
    rw [hp, proj_build_clean hPK (hinv j (by omega)).2 hkf (hstart j (by omega) (by omega))
      (hwd j hjK (by omega)) hb]
    rfl

/-- **Erasing stays and undone pairs** from a classified sequence leaves a run of `R`
(combinatorics on a stack). -/
theorem erase_run {T : Type} (R : T → T → Prop) (E : ℕ → T) (cls : ℕ → StepCls) (N : ℕ)
    (href : ∀ k < N, cls k = .ref → R (E k) (E (k + 1)))
    (hstay : ∀ k < N, cls k = .stay → E (k + 1) = E k)
    (hundo : ∀ k < N, cls k = .undo → ∃ j, k = j + 1 ∧ cls j = .ref ∧ E (k + 1) = E j) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 0 ∧ ι M ≤ N ∧ E (ι M) = E N ∧
      (∀ j < M, ι j < ι (j + 1)) ∧ ∀ j < M, R (E (ι j)) (E (ι (j + 1))) := by
  revert href hstay hundo
  induction N using Nat.strong_induction_on with
  | _ N ih =>
    intro href hstay hundo
    rcases N with _ | N
    · exact ⟨0, fun _ => 0, rfl, le_rfl, rfl, fun j hj => absurd hj (by omega),
        fun j hj => absurd hj (by omega)⟩
    · obtain ⟨M, ι, h0, hM, hE, hmono, hR⟩ := ih N (by omega)
        (fun k hk => href k (by omega)) (fun k hk => hstay k (by omega))
        (fun k hk => hundo k (by omega))
      cases hc : cls N
      · refine ⟨M + 1, fun i => if i = M + 1 then N + 1 else ι i, by simp [h0], by simp,
          by simp, fun j hj => ?_, fun j hj => ?_⟩
        · rcases Nat.lt_or_ge j M with h | h
          · simp only [show j ≠ M + 1 by omega, show j + 1 ≠ M + 1 by omega, ↓reduceIte]
            exact hmono j h
          · have : j = M := by omega
            subst this
            simp only [show j ≠ j + 1 by omega, ↓reduceIte]
            omega
        · rcases Nat.lt_or_ge j M with h | h
          · simp only [show j ≠ M + 1 by omega, show j + 1 ≠ M + 1 by omega, ↓reduceIte]
            exact hR j h
          · have : j = M := by omega
            subst this
            simp only [show j ≠ j + 1 by omega, ↓reduceIte]
            rw [hE]; exact href N (by omega) hc
      · exact ⟨M, ι, h0, by omega, by rw [hE, hstay N (by omega) hc], hmono, hR⟩
      · obtain ⟨j, hj, -, hEj⟩ := hundo N (by omega) hc
        obtain ⟨M', ι', h0', hM', hE', hmono', hR'⟩ := ih j (by omega)
          (fun k hk => href k (by omega)) (fun k hk => hstay k (by omega))
          (fun k hk => hundo k (by omega))
        exact ⟨M', ι', h0', by omega, by rw [hE', hEj], hmono', hR'⟩

/-! ## 9. The budget-lifted run: erasure leaves infinitely many steps -/

section Lifted

/-- **Erasure on an infinite classified sequence.** From `K` on, every stay and every undone pair
keeps the point and strictly lowers a natural potential `Φ`, every undo follows a reference step,
and `K` is not an undo. Then infinitely many steps are KEPT (a reference step not undone), and the
point before each kept step is the point after the previous one. -/
theorem kept_seq {T : Type} (cls : ℕ → StepCls) (E : ℕ → T) (Φ : ℕ → ℕ) (K : ℕ)
    (hstay : ∀ k, K ≤ k → cls k = .stay → E (k + 1) = E k ∧ Φ (k + 1) < Φ k)
    (hpair : ∀ k, K ≤ k → cls k = .ref → cls (k + 1) = .undo → E (k + 2) = E k ∧ Φ (k + 2) < Φ k)
    (hundo : ∀ k, K < k → cls k = .undo → cls (k - 1) = .ref) (hK : cls K ≠ .undo) :
    ∃ κ : ℕ → ℕ, StrictMono κ ∧ K ≤ κ 0 ∧ (∀ j, cls (κ j) = .ref ∧ cls (κ j + 1) ≠ .undo) ∧
      E (κ 0) = E K ∧ ∀ j, E (κ (j + 1)) = E (κ j + 1) := by
  -- from a parse point `p`, the parse reaches a kept step with the same point
  have ex : ∀ n p, K ≤ p → cls p ≠ .undo → Φ p ≤ n →
      ∃ k, p ≤ k ∧ cls k = .ref ∧ cls (k + 1) ≠ .undo ∧ E k = E p := by
    intro n
    induction n with
    | zero =>
      intro p hp hu hΦ
      cases hc : cls p
      · by_cases hn : cls (p + 1) = .undo
        · have := (hpair p hp hc hn).2; omega
        · exact ⟨p, le_rfl, hc, hn, rfl⟩
      · have := (hstay p hp hc).2; omega
      · exact absurd hc hu
    | succ n ih =>
      intro p hp hu hΦ
      cases hc : cls p
      · by_cases hn : cls (p + 1) = .undo
        · obtain ⟨hE, hlt⟩ := hpair p hp hc hn
          have hu2 : cls (p + 2) ≠ .undo := fun h => by
            have := hundo (p + 2) (by omega) h
            rw [show p + 2 - 1 = p + 1 by omega, hn] at this; cases this
          obtain ⟨k, hk, h1, h2, h3⟩ := ih (p + 2) (by omega) hu2 (by omega)
          exact ⟨k, by omega, h1, h2, h3.trans hE⟩
        · exact ⟨p, le_rfl, hc, hn, rfl⟩
      · obtain ⟨hE, hlt⟩ := hstay p hp hc
        have hu1 : cls (p + 1) ≠ .undo := fun h => by
          have := hundo (p + 1) (by omega) h
          rw [Nat.add_sub_cancel, hc] at this; cases this
        obtain ⟨k, hk, h1, h2, h3⟩ := ih (p + 1) (by omega) hu1 (by omega)
        exact ⟨k, by omega, h1, h2, h3.trans hE⟩
      · exact absurd hc hu
  let nxt : ℕ → ℕ := fun p =>
    if h : K ≤ p ∧ cls p ≠ .undo then Classical.choose (ex (Φ p) p h.1 h.2 le_rfl) else p
  have hnxt : ∀ p, K ≤ p → cls p ≠ .undo →
      p ≤ nxt p ∧ cls (nxt p) = .ref ∧ cls (nxt p + 1) ≠ .undo ∧ E (nxt p) = E p := by
    intro p hp hu
    have h : K ≤ p ∧ cls p ≠ .undo := ⟨hp, hu⟩
    simp only [nxt, dite_eq_left h]
    exact Classical.choose_spec (ex (Φ p) p h.1 h.2 le_rfl)
  let κ : ℕ → ℕ := fun j => Nat.rec (nxt K) (fun _ prev => nxt (prev + 1)) j
  have hκ0 : κ 0 = nxt K := rfl
  have hκs : ∀ j, κ (j + 1) = nxt (κ j + 1) := fun _ => rfl
  have hall : ∀ j, K ≤ κ j ∧ cls (κ j) = .ref ∧ cls (κ j + 1) ≠ .undo := by
    intro j
    induction j with
    | zero =>
      obtain ⟨h1, h2, h3, -⟩ := hnxt K le_rfl hK
      exact ⟨by rw [hκ0]; exact h1, by rw [hκ0]; exact h2, by rw [hκ0]; exact h3⟩
    | succ j ih =>
      obtain ⟨h1, h2, h3, -⟩ := hnxt (κ j + 1) (by omega) ih.2.2
      exact ⟨by rw [hκs]; omega, by rw [hκs]; exact h2, by rw [hκs]; exact h3⟩
  refine ⟨κ, strictMono_nat_of_lt_succ fun j => ?_, (hall 0).1, fun j => (hall j).2,
    by rw [hκ0]; exact (hnxt K le_rfl hK).2.2.2, fun j => ?_⟩
  · rw [hκs]; have := (hnxt (κ j + 1) (by have := (hall j).1; omega) (hall j).2.2).1; omega
  · rw [hκs]; exact (hnxt (κ j + 1) (by have := (hall j).1; omega) (hall j).2.2).2.2.2

variable {O : Oracles σ}

/-- The potential of the erased blocks: the equality basis's `on` bit (EQ-9: it never turns back
on, Z0 turns it off), the halving budget of the radius, and the unused non-shrink rungs. -/
def phi (cfg : Cfg) (on : σ.Eqb → Bool) (s : DState σ) : ℕ :=
  8 * (if on s.eqb = true then 1 else 0) + 4 * halvingBudget cfg s.Δ +
    (3 - (s.rungs.erase .shrink).card)

/-- A stay lowers the potential (X1, F2, E1 through `stay_step`; Z0 through EQ-9). -/
theorem phi_stay_lt {cfg : Cfg} {on : σ.Eqb → Bool} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    {c : Leaf} {s s' : DState σ} {a : Ans σ}
    (h : MajorAns cfg O c s (.cont s') a) (hc : EqbConform on cfg s a) (hst : StayL c) :
    phi cfg on s' < phi cfg on s := by
  have hM := h.major
  obtain ⟨ra, -, -, hrun⟩ := h
  obtain ⟨hon, hz⟩ := eqb_on_step hc hrun
  have hc0 := card_erase_shrink_le s.rungs
  have hc1 := card_erase_shrink_le s'.rungs
  have hono : (if on s'.eqb = true then 1 else 0) ≤ (if on s.eqb = true then 1 else 0) := by
    by_cases h1 : on s'.eqb = true
    · rw [ite_eq_left h1, ite_eq_left (hon h1)]
    · rw [ite_eq_right h1]; exact Nat.zero_le _
  unfold phi
  rcases hst with h | h | h | h
  · rcases stay_step hM (Or.inl h) with ⟨hfl, hΔ, hR⟩ | ⟨hfl, hΔ, hR⟩ | ⟨hΔ, hR⟩
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; simp only [Finset.erase_empty, Finset.card_empty]; omega
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; omega
    · rw [hΔ]; omega
  · rcases stay_step hM (Or.inr (Or.inl h)) with ⟨hfl, hΔ, hR⟩ | ⟨hfl, hΔ, hR⟩ | ⟨hΔ, hR⟩
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; simp only [Finset.erase_empty, Finset.card_empty]; omega
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; omega
    · rw [hΔ]; omega
  · rcases stay_step hM (Or.inr (Or.inr h)) with ⟨hfl, hΔ, hR⟩ | ⟨hfl, hΔ, hR⟩ | ⟨hΔ, hR⟩
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; simp only [Finset.erase_empty, Finset.card_empty]; omega
    · have hb := halvingBudget_shrunk hv hΔmax hfl
      rw [hΔ, hR]; omega
    · rw [hΔ]; omega
  · rw [Leaf.eq_eqbHandoffZero h] at hM hz
    obtain ⟨hΔ, hR, -⟩ := eqbHandoffZero_frame hM
    obtain ⟨h1, h2⟩ := hz rfl
    rw [hΔ, hR, ite_eq_left h1, h2]
    simp only [Bool.false_eq_true, ↓reduceIte, Finset.erase_empty, Finset.card_empty]
    omega

/-- An undone pair lowers the potential: the snapshot's radius halves off the floor, the rung
set is cleared, and the `on` bit does not come back. -/
theorem phi_pair_lt {cfg : Cfg} {on : σ.Eqb → Bool} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    {sj sk' : DState σ} (hΔ : sk'.Δ = shrunk cfg.Δmax sj.Δ)
    (hfl : ¬ shrinkHitsFloor cfg.Δmin sj.Δ) (hR : sk'.rungs = ∅)
    (hon : on sk'.eqb = true → on sj.eqb = true) : phi cfg on sk' < phi cfg on sj := by
  have hb := halvingBudget_shrunk hv hΔmax hfl
  have hc0 := card_erase_shrink_le sj.rungs
  have hono : (if on sk'.eqb = true then 1 else 0) ≤ (if on sj.eqb = true then 1 else 0) := by
    by_cases h1 : on sk'.eqb = true
    · rw [ite_eq_left h1, ite_eq_left (hon h1)]
    · rw [ite_eq_right h1]; exact Nat.zero_le _
  unfold phi
  rw [hΔ, hR]; simp only [Finset.erase_empty, Finset.card_empty]; omega

end Lifted

/-- **SR-2, the `hstep` of the merged capped theorems, on the idealized infinite run.** After
erasing stays and undone pairs, infinitely many steps remain, each a reference step of the
published funnel at the run-built data (`runLS`) or a capped resume. The erasure is infinite
because every stay and every undone pair lowers a natural potential (the EQ-9 `on` bit, the
halving budget of the radius, the unused rungs; `kept_seq`), which needs `Δmax < ⊤` and EQ-9; the
cap is the restoration-entry count (`book_step`). CONDITIONAL SCHEMA over the IDEALIZATION
`UMajorRef` (no shipped solve is an infinite run) and the regime `RegimeU`: **no bound-projection
(B2) answer at this major at any iteration budget**, no zero-step commit, no commit with the
full-step mode armed (Rg-B2, Rg-Z [I], pending P4-RG-B2 / P4-RG-Z; Rg-FS [Hyp] in the warm
regime). Correction 4 of 2026-12-17 (`RegimeU`).

**Convergent runs and the tolerances.** At positive tolerances (`qpFeasTol > 0`, the shipped
configuration) NO RUN WHOSE ITERATES CONVERGE TO A POINT SATISFIES THESE HYPOTHESES: the zero-step
test is absolute below step norm 1 (`‖p‖ ≤ qpFeasTol·max(1, ‖p‖)`, S:11590-11592) and the radius
never falls below its floor `Δmin`, so once the steps vanish they lie strictly inside the radius
and the test eventually fires, which `RegimeU` excludes (argued, not a Lean theorem; related and
PROVED since 2026-12-18, under `RegimeNZ` or `Regime5` with `HonestRL` on the tail and, in the
Part B tree of the bounds re-pin, the interim [Hyp] `PlainProj` on the tail's plain commits:
`SqpDriverP5Zero.zero_dichotomy_not_converge` and `SqpDriverP5Zero.regime5_not_converge`). The
conclusion is then informative only on tails whose steps do not vanish, as in the divergent
witness (`x → ∞`). At tolerance zero (`qpFeasTol = optTol = feasTol = 0`, the mathematical
algorithm) the model admits the configuration: no hypothesis or definition needs those tolerances
positive (`Cfg.Valid` reads only `Δmin > 0` and the radius order), and `ZeroStep` becomes exactly
`p = 0`, so convergent runs are not excluded and the theorem describes the idealized algorithm:
the zero-step test reads an exact zero step and the convergence test an exact KKT point;
floating-point arithmetic is outside the model. Convergent witness at tolerance zero: EXISTS and
applies this theorem (`SqpDriverZeroTolWitness.p4_zero_tol`; `f = x`, `c(x) = x + x²`,
`x_{k+1} = x_k²/(1 + 2x_k)`, LICQ at the limit, `λ* = −1`; added and REVIEWED 2026-12-18 by check), so the
theorem is COMPLETE.

WITNESSED by two infinite runs whose QP readings are honest in exact arithmetic: a divergent tail
(`SqpDriverSr2Model.p4_lifted`) and a convergent tail at tolerance zero
(`SqpDriverZeroTolWitness.p4_zero_tol`). Tolerance gaps: ℝ width (FP-11), ℝ `h` (FP-9), exact ℝ
halving (FP-1); the trial-family reading of `α`; `FunnelStrategy` only; production build only. -/
theorem sr2_unbounded {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (hPK : PK P cfg.K) (hr : RS_22 O) (on : σ.Eqb → Bool)
    (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeU cfg (leaf k) (seq k) (ans k)) :
    ∃ (ι : ℕ → ℕ) (pr : ℕ → ℝ) (Rs : ℕ → Prop) (K₁ : ℕ), StrictMono ι ∧
      (∀ j ≥ K₁,
        RefStep (P.strategy P.klvUpdate) cfg.K.σA
            (runLS (fun i => (proj (seq (ι i))).x) pr) (proj (seq (ι j))) (proj (seq (ι (j + 1)))) ∨
          (Rs j ∧ ResumeStep P cfg.rrr (proj (seq (ι j))) (proj (seq (ι (j + 1)))))) ∧
      (∀ n, ((Finset.range n).filter Rs).card ≤ cfg.maxEntries) ∧
      (∀ k, ∃ j, k ≤ ι j) := by
  choose M hM using hrun
  let C : ℕ → Cfg := fun k => { cfg with maxIter := M k }
  have hMA : ∀ k, MajorAns (C k) O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k) :=
    fun k => (hM k).1
  -- the invariants along the lifted run
  have hinv : ∀ k, Mirror (seq k) ∧ HNN (seq k) := by
    intro k
    induction k with
    | zero =>
      refine ⟨?_, hnn0⟩
      have hfs := h0.2.2.2.2.2.2.2.2.1
      have hfull := h0.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2
      simp [Mirror, hfs, hfull]
    | succ k ih => exact ⟨mirror_step ih.1 ((hMA k).major), hnn_step hr ih.2 (hM k)⟩
  have hstart : ∀ k, 1 ≤ k → (seq k).started = true := by
    intro k hk
    induction k with
    | zero => omega
    | succ k ih =>
      obtain ⟨ra, -, hra, hrun'⟩ := hMA k
      rcases cont_fs hra hrun' with ⟨-, hrb, -, h2, -⟩ | ⟨-, h2, -⟩
      · rcases Nat.eq_zero_or_pos k with rfl | hpos
        · rw [h0.2.2.2.2.2.2.2.1] at hrb; cases hrb
        · rw [h2]; exact ih hpos
      · exact h2
  -- at most one watchdog revert
  obtain ⟨Kw, hKw⟩ : ∃ Kw, ∀ k, Kw ≤ k → ¬ WdRev cfg (seq k) (ans k) := by
    by_cases hex : ∃ j, WdRev cfg (seq j) (ans j)
    · obtain ⟨j, hj⟩ := hex
      have hab : ∀ i, j + 1 ≤ i → (seq i).started = true ∧ (seq i).fs = none := by
        intro i hi
        induction i, hi using Nat.le_induction with
        | base =>
          obtain ⟨ra, -, hra, hrun'⟩ := hMA j
          exact wd_disarms (cfg := C j) hra hrun' hj
        | succ i _ ih =>
          obtain ⟨ra, -, hra, hrun'⟩ := hMA i
          exact absorbing hra hrun' ih.1 ih.2
      refine ⟨j + 1, fun k hk hw => ?_⟩
      obtain ⟨hst, hfs⟩ := hab k hk
      have := hw.2.1
      rw [show seedState cfg (seq k) = seq k by simp only [seedState, hst, ↓reduceIte], hfs] at this
      cases this
    · push Not at hex
      exact ⟨0, fun k _ => hex k⟩
  -- one major in the regime, not a rollback: `sr2_major` at its own budget
  let Kc := max (max K₀ Kw) 1
  have hclean : ∀ k, Kc ≤ k → (leaf k).label ≠ .ROLLBACK →
      ((leaf k).commits = true → ∃ pr : ℝ,
          RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x pr)
            (proj (seq k)) (proj (seq (k + 1)))) ∧
        ((leaf k).resumes = true → ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1)))) ∧
        ((leaf k).commits = false → (leaf k).resumes = false →
          proj (seq (k + 1)) = proj (seq k)) := by
    intro k hk hnr
    have hk0 : K₀ ≤ k := le_trans (le_trans (le_max_left _ _) (le_max_left _ _)) hk
    have hkw : Kw ≤ k := le_trans (le_trans (le_max_right _ _) (le_max_left _ _)) hk
    have hk1 : 1 ≤ k := le_trans (le_max_right _ _) hk
    obtain ⟨hm, hn⟩ := hinv k
    have hg := hreg k hk0
    refine sr2_major (cfg := C k) hPK hr hn hm (hM k) fun e => ?_
    cases e
    · rintro ⟨-, h⟩; rw [hstart k hk1] at h; cases h
    · exact hKw k hkw
    · rintro ⟨hkf, -, hb⟩; exact hg.1 ⟨hkf, hb⟩
    · exact hg.2.2
    · exact hg.2.1
    · exact hnr
  have hprK : ∀ k, ∃ p : ℝ, Kc ≤ k → (leaf k).label ≠ .ROLLBACK → (leaf k).commits = true →
      RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x p)
        (proj (seq k)) (proj (seq (k + 1))) := by
    intro k
    by_cases h : Kc ≤ k ∧ (leaf k).label ≠ .ROLLBACK ∧ (leaf k).commits = true
    · obtain ⟨p, hp⟩ := (hclean k h.1 h.2.1).1 h.2.2
      exact ⟨p, fun _ _ _ => hp⟩
    · exact ⟨0, fun h1 h2 h3 => absurd ⟨h1, h2, h3⟩ h⟩
  choose prK hprK using hprK
  -- the classification
  let cls : ℕ → StepCls := fun k =>
    if (leaf k).label = .ROLLBACK then .undo
    else if (leaf k).commits = true ∨ (leaf k).resumes = true then .ref else .stay
  have cls_undo : ∀ k, cls k = .undo ↔ (leaf k).label = .ROLLBACK := by
    intro k
    cases hc : (leaf k).commits <;> cases hr : (leaf k).resumes <;>
      by_cases h1 : (leaf k).label = .ROLLBACK <;> simp [cls, h1, hc, hr]
  have cls_ref : ∀ k, cls k = .ref ↔ (leaf k).label ≠ .ROLLBACK ∧
      ((leaf k).commits = true ∨ (leaf k).resumes = true) := by
    intro k
    cases hc : (leaf k).commits <;> cases hr : (leaf k).resumes <;>
      by_cases h1 : (leaf k).label = .ROLLBACK <;> simp [cls, h1, hc, hr]
  have cls_stay : ∀ k, cls k = .stay ↔ (leaf k).label ≠ .ROLLBACK ∧
      (leaf k).commits = false ∧ (leaf k).resumes = false := by
    intro k
    cases hc : (leaf k).commits <;> cases hr : (leaf k).resumes <;>
      by_cases h1 : (leaf k).label = .ROLLBACK <;> simp [cls, h1, hc, hr]
  -- an undo follows a commit (`undo_pair`)
  have hundo : ∀ k, 0 < k → (leaf k).label = .ROLLBACK →
      (leaf (k - 1)).commits = true ∧ (ans (k - 1)).kf = true ∧
        Ptest (C (k - 1)) (preludeState (C (k - 1)) (seq (k - 1)) (ans (k - 1))) (ans (k - 1)) ∧
        proj (seq (k + 1)) = proj (buildState (preludeState (C (k - 1)) (seq (k - 1))
          (ans (k - 1))) (ans (k - 1))) ∧
        (seq (k + 1)).Δ = shrunk cfg.Δmax (seq (k - 1)).Δ ∧
        ¬ shrinkHitsFloor cfg.Δmin (seq (k - 1)).Δ ∧ (seq (k + 1)).rungs = ∅ := by
    intro k hk hl
    obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
    obtain ⟨ra, -, hra, hrunj⟩ := hMA j
    obtain ⟨ra', -, hra', hrunk⟩ := hMA (j + 1)
    exact undo_pair (cfg₁ := C j) (cfg₂ := C (j + 1)) hra hrunj hra' hrunk hl
  -- the start of the erased run
  have hnorb : ∀ k, (leaf k).label = .ROLLBACK → (leaf (k + 1)).label ≠ .ROLLBACK := by
    intro k hl hl'
    have := (hundo (k + 1) (by omega) hl').1
    rw [Nat.add_sub_cancel, (Leaf.rollback_flags hl).2.2] at this; cases this
  let K₂ := if (leaf Kc).label = .ROLLBACK then Kc + 1 else Kc
  have hK₂ : Kc ≤ K₂ := by simp only [K₂]; split_ifs <;> omega
  have hK₂u : cls K₂ ≠ .undo := by
    rw [Ne, cls_undo]; simp only [K₂]; split_ifs with h
    · exact hnorb Kc h
    · exact h
  -- the clean build at a commit of the region
  have hbuild : ∀ k, Kc ≤ k → (ans k).kf = true →
      Ptest (C k) (preludeState (C k) (seq k) (ans k)) (ans k) →
      proj (buildState (preludeState (C k) (seq k) (ans k)) (ans k)) = proj (seq k) := by
    intro k hk hkf hPt
    have hk0 : K₀ ≤ k := le_trans (le_trans (le_max_left _ _) (le_max_left _ _)) hk
    have hkw : Kw ≤ k := le_trans (le_trans (le_max_right _ _) (le_max_left _ _)) hk
    have hb : (ans k).b2 = none := by
      rcases hb : (ans k).b2 with _ | p
      · rfl
      · exact absurd ⟨hkf, by simp [hb]⟩ (hreg k hk0).1
    exact proj_build_clean (cfg := C k) hPK (hinv k).2 hkf
      (hstart k (le_trans (le_max_right _ _) hk)) (hKw k hkw) hb
  have heqbC : ∀ k, EqbConform on (C k) (seq k) (ans k) := fun k =>
    ⟨(heqb k).rebuild, (heqb k).rung, (heqb k).view, (heqb k).handOff⟩
  -- the on bit never comes back
  have hon : ∀ k, on (seq (k + 1)).eqb = true → on (seq k).eqb = true := by
    intro k
    obtain ⟨ra, -, -, hrun'⟩ := hMA k
    exact (eqb_on_step (cfg := C k) (heqbC k) hrun').1
  obtain ⟨κ, hκm, hκ0, hκc, hE0, hEs⟩ := kept_seq cls (fun k => proj (seq k))
    (fun k => phi cfg on (seq k)) K₂
    (fun k hk hc => by
      obtain ⟨hnr, hc1, hc2⟩ := (cls_stay k).mp hc
      refine ⟨(hclean k (le_trans hK₂ hk) hnr).2.2 hc1 hc2, ?_⟩
      have hst : StayL (leaf k) := by
        obtain ⟨ra, -, hra, hrun'⟩ := hMA k
        rcases cont_shape hra hrun' with ⟨-, hl, -⟩ | ⟨-, -, ⟨hl, -⟩ | ⟨hs, -⟩ | ⟨hres, -⟩ |
            ⟨hcom, -⟩⟩
        · exact absurd (by rw [hl]; rfl) hnr
        · exact absurd (by rw [hl]; rfl) hnr
        · exact hs
        · rw [hc2] at hres; cases hres
        · rw [hc1] at hcom; cases hcom
      exact phi_stay_lt (cfg := C k) hv hΔmax (hMA k) (heqbC k) hst)
    (fun k hk hc hu => by
      have hl := (cls_undo (k + 1)).mp hu
      obtain ⟨-, hkf, hPt, hp, hΔ, hfl, hR⟩ := hundo (k + 1) (by omega) hl
      simp only [Nat.add_sub_cancel] at hkf hPt hp hΔ hfl
      refine ⟨?_, phi_pair_lt hv hΔmax hΔ hfl hR fun h => hon k (hon (k + 1) h)⟩
      rw [hp, hbuild k (le_trans hK₂ hk) hkf hPt])
    (fun k hk hu => by
      have hl := (cls_undo k).mp hu
      obtain ⟨hcom, -⟩ := hundo k (by omega) hl
      rw [cls_ref]
      exact ⟨fun h => (by rw [(Leaf.rollback_flags h).2.2] at hcom; cases hcom), Or.inl hcom⟩)
    hK₂u
  -- the kept run
  let ι : ℕ → ℕ := fun j => Nat.rec K₂ (fun i _ => κ i + 1) j
  have hι0 : ι 0 = K₂ := rfl
  have hιs : ∀ j, ι (j + 1) = κ j + 1 := fun _ => rfl
  have hEι : ∀ j, proj (seq (κ j)) = proj (seq (ι j)) := by
    intro j; cases j with
    | zero => rw [hι0]; exact hE0
    | succ j => rw [hιs]; exact hEs j
  have hικ : ∀ j, ι j ≤ κ j := by
    intro j; cases j with
    | zero => rw [hι0]; exact hκ0
    | succ j => rw [hιs]; exact hκm (Nat.lt_succ_self j)
  have hιm : StrictMono ι := strictMono_nat_of_lt_succ fun j => by
    rw [hιs]; have := hικ j; omega
  have hreg2 : ∀ j, Kc ≤ κ j := fun j => le_trans hK₂ (le_trans (by
    cases j with
    | zero => rw [hι0]
    | succ j => rw [hιs]; have := hικ j; have := hκ0; have := hκm.monotone (Nat.zero_le j); omega)
    (hικ j))
  -- the resume count of the lifted run
  have hcount : ∀ n, ((Finset.range n).filter (fun k => (leaf k).resumes = true)).card =
      (seq n).resto.entries ∧ (seq n).resto.entries ≤ cfg.maxEntries := by
    intro n
    induction n with
    | zero => simp [h0.2.2.1]
    | succ n ih =>
      rw [Finset.card_filter, Finset.sum_range_succ, ← Finset.card_filter, ih.1]
      rcases book_step ((hMA n).major) with ⟨e, hadm, hc⟩ | ⟨e, hc⟩ | ⟨e, hc, -⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_left hc]
        exact ⟨rfl, hadm.1⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_right (by rw [Leaf.resumes_of_commits hc]; simp)]
        exact ⟨rfl, ih.2⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_right (by rw [hc]; simp)]
        exact ⟨rfl, ih.2⟩
  refine ⟨ι, fun j => prK (κ j), fun j => (leaf (κ j)).resumes = true, 0, hιm, fun j _ => ?_,
    fun n => ?_, fun k => ⟨k, hιm.id_le k⟩⟩
  · obtain ⟨hnr, hcr⟩ := (cls_ref (κ j)).mp (hκc j).1
    have hst := hclean (κ j) (hreg2 j) hnr
    rw [← hEι j]
    rcases hcr with hcm | hrs
    · left
      refine refStep_runLS (e' := (proj (seq (κ j + 1))).x) (p := prK (κ j)) ?_ rfl
        (by rw [← hιs]; exact hprK (κ j) (hreg2 j) hnr hcm)
      show (proj (seq (ι (j + 1)))).x = _
      rw [hιs]
    · right
      refine ⟨hrs, ?_⟩
      rw [hιs]
      exact hst.2.1 hrs
  · refine le_trans (Finset.card_le_card_of_injOn (t :=
      (Finset.range (κ n)).filter (fun k => (leaf k).resumes = true)) κ ?_
      hκm.injective.injOn) ?_
    · intro j hj
      simp only [Finset.coe_filter, Finset.mem_range, Set.mem_ofPred_eq] at hj ⊢
      exact ⟨hκm hj.1, hj.2⟩
    · rw [(hcount (κ n)).1]; exact (hcount (κ n)).2

/-- **The merged capped theorem with the resume relation generalized**: its proof
(`eventually_of_count_le`, then `resume_finite_theorem1`) never reads the resume clause, so any
relation `Q` works. RULE-LEVEL. -/
theorem capped_outcome_eventual_gen {X : Type} (P : FunnelParams) (η : ℝ) (D : LSData X)
    (hη : 0 < η) {Q : St X ℝ → St X ℝ → Prop} {R : ℕ → Prop} [DecidablePred R] (Mcap : ℕ)
    {seq : ℕ → St X ℝ} {K₀ : ℕ}
    (hstep : ∀ k ≥ K₀, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ Q (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Filter.Tendsto (hSeq D seq) Filter.atTop (nhds 0) := by
  obtain ⟨K, hK⟩ := eventually_of_count_le Mcap hcap
  exact resume_finite_theorem1 P η D hη (K := max K K₀)
    (fun k hk => (hstep k (le_trans (le_max_right K K₀) hk)).resolve_right
      (fun h => hK k (le_trans (le_max_left K K₀) hk) h.1)) hbdd

/-- **The composition**: on the idealized run, in the regime, with `f` bounded below, `h → 0`
along the erased run (`sr2_unbounded`, then `capped_outcome_eventual_gen`). CONDITIONAL SCHEMA as
`sr2_unbounded` (the idealization, Rg-B2, Rg-Z, warm Rg-FS); correction 4 of 2026-12-17. The
undone commits' own points are skipped. At positive tolerances (`qpFeasTol > 0`, shipped) NO RUN
WHOSE ITERATES CONVERGE TO A POINT SATISFIES THESE HYPOTHESES (the zero-step test eventually
fires; see `sr2_unbounded`), so `h → 0` here is informative only on tails whose steps do not
vanish, as in the divergent witness (`x → ∞`). At tolerance zero the model admits the
configuration and the theorem describes the idealized algorithm (the zero-step test reads an exact
zero step and the convergence test an exact KKT point; floating-point arithmetic is outside the
model). Convergent witness at tolerance zero: EXISTS and applies this theorem, so it is COMPLETE
(`SqpDriverZeroTolWitness.p4_zero_tol`, where `h_k → 0` along a run with `x_k → 0`; added and
REVIEWED 2026-12-18 by check). WITNESSED by a divergent tail (`SqpDriverSr2Model.p4_lifted`) and a
convergent tail at tolerance zero (`SqpDriverZeroTolWitness.p4_zero_tol`). Tolerance gaps:
ℝ width (FP-11), ℝ `h` (FP-9), exact ℝ halving (FP-1); the trial-family reading of `α`;
`FunnelStrategy` only; production build only. -/
theorem sr2_h_tendsto {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (hPK : PK P cfg.K) (hσA : 0 < cfg.K.σA) (hr : RS_22 O)
    (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeU cfg (leaf k) (seq k) (ans k))
    (hL1 : ∃ L, ∀ k, L ≤ (measV (seq k).ev).φ) :
    ∃ ι : ℕ → ℕ, StrictMono ι ∧
      Filter.Tendsto (fun j => (measV (seq (ι j)).ev).θ) Filter.atTop (nhds 0) := by
  obtain ⟨ι, pr, Rs, K₁, hmono, hstep, hcap, -⟩ :=
    sr2_unbounded hv hΔmax hPK hr on h0 hnn0 hrun heqb hreg
  obtain ⟨L, hL⟩ := hL1
  exact ⟨ι, hmono, capped_outcome_eventual_gen P cfg.K.σA
    (runLS (fun i => (proj (seq (ι i))).x) pr) hσA (Q := ResumeStep P cfg.rrr) (R := Rs)
    cfg.maxEntries (seq := fun j => proj (seq (ι j))) (K₀ := K₁) hstep hcap
    ⟨L, fun k => hL (ι k)⟩⟩

/-! ## 10. Review fix (2026-12-17): `regimeU_regime`, the K3 list, the discharges composed -/

/-- **`RegimeU` implies `Regime` at every iteration budget.** The B2 clause of `RegimeU` is the
B2 clause of `Regime` with the `Ptest` conjunct dropped, and the zero-step and full-step clauses
do not read `maxIter` (`preludeState` reads the funnel constants and the warm keys only). The
converse on a continuing measured major is ARGUED, not proved here. RULE-LEVEL. -/
theorem regimeU_regime {cfg : Cfg} {c : Leaf} {s : DState σ} {a : Ans σ}
    (h : RegimeU cfg c s a) : ∀ M : ℕ, Regime { cfg with maxIter := M } c s a :=
  fun _ => ⟨fun hb => h.1 ⟨hb.1, hb.2.2⟩, h.2.1, h.2.2⟩

/-- **A resume with `h_r > τ` widens, and the floor puts the resumed point ON the re-based
boundary** (either arm; the floored re-base `τ⁺ = max((1−κ)h_r + κτ, h_r)`, FC:133 then FC:152 at
`af040ad00`, through `floorRebase_of_gt`): `τ < τ⁺ = h_r`. Changed 2026-12-18: at `907091f84` the
bare Eq. (13) re-base left the resumed point OUTSIDE (`τ⁺ < h_r`); that conjunct is false at
`af040ad00`. On the driver a widening resume is reachable by the FEASIBILITY arm: its gate is the
inf-norm `kkt_r.feasibility <= feasibility_tol` over rows and box, while the re-base reads the
rows' l1 violation `h_r`, which can exceed a small `τ`; and by a reduction-arm resume from a
requester outside its funnel (`p4_floor_active`). This is why the K3 list of transitions outside
{reference steps, reduction-arm resumes from inside} includes feasibility-arm resumes (review fix,
2026-12-17). RULE-LEVEL. -/
theorem resumeStep_widens {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hgt : st.s < (measV st'.x.2).θ) :
    st.s < st'.s ∧ st'.s = (measV st'.x.2).θ := by
  cases h with
  | feasibility y =>
    rw [P.floorRebase_of_gt hgt]; exact ⟨hgt, rfl⟩
  | reduction y _ _ =>
    rw [P.floorRebase_of_gt hgt]; exact ⟨hgt, rfl⟩

/-- **A resume meeting the reduction inequality is a `ReductionArmF` step at the RUN-BUILT data**
(`runLS`, the data of `sr2_unbounded`'s conclusion; `resumeStep_reductionArmF` gives it at
`stepLS st'.x 0` only). `ReductionArmF` reads only `D.meas`, which `runLS` and `stepLS` share.
Added 2026-12-18 in place of the retired `resumeStep_reductionArm_runLS` (Eq. (13) arm, false at
`af040ad00`). RULE-LEVEL. -/
theorem resumeStep_reductionArmF_runLS {P : FunnelParams} {κr : ℝ} {E : ℕ → Pt σ} {pr : ℕ → ℝ}
    {st st' : St (Pt σ) ℝ} (h : ResumeStep P κr st st')
    (hred : (measV st'.x.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArmF P κr (runLS E pr) st st' := by
  cases h with
  | feasibility y => exact ⟨y, hred, rfl⟩
  | reduction y _ _ => exact ⟨y, hred, rfl⟩

/-- **`reduction_run_never_widens_floor`, composed on an erased run of the `sr2_unbounded` shape**
(re-routed 2026-12-18 through `resumeStep_reductionArmF_runLS`; the resumes are floored at
`af040ad00`). From
`K` on every step is a reference step at the run-built data or a resume, and every resume meets
the reduction inequality (Rg-RA on the erased run); from membership at `K`, every later point keeps
membership and no step widens. The transfer of Rg-RA from the driver's resumes (what the trace
check `P4-RG-RA` reads) to the erased run's resumes is ARGUED, NOT COMPOSED: the correspondence
lives inside `sr2_unbounded`'s proof, not its statement. RULE-LEVEL. -/
theorem sr2_tail_never_widens {P : FunnelParams} {η κr : ℝ} {E : ℕ → St (Pt σ) ℝ}
    {pr : ℕ → ℝ} {Rs : ℕ → Prop} {K : ℕ} (hκr0 : 0 ≤ κr) (hκr1 : κr < 1)
    (hstep : ∀ j ≥ K, RefStep (P.strategy P.klvUpdate) η (runLS (fun i => (E i).x) pr)
        (E j) (E (j + 1)) ∨ (Rs j ∧ ResumeStep P κr (E j) (E (j + 1))))
    (hRA : ∀ j ≥ K, Rs j → (measV (E (j + 1)).x.2).θ ≤ κr * (measV (E j).x.2).θ)
    (h0 : (measV (E K).x.2).θ ≤ (E K).s) :
    ∀ j ≥ K, (measV (E j).x.2).θ ≤ (E j).s ∧ (E (j + 1)).s ≤ (E j).s := by
  have key := reduction_run_never_widens_floor P η (runLS (fun i => (E i).x) pr) hκr0 hκr1
    (seq := fun k => E (K + k))
    (fun k => by
      rcases hstep (K + k) (by omega) with hR | ⟨hr, hs⟩
      · exact Or.inl hR
      · exact Or.inr (resumeStep_reductionArmF_runLS hs (hRA (K + k) (by omega) hr)))
    h0
  intro j hj
  obtain ⟨k, rfl⟩ : ∃ k, j = K + k := ⟨j - K, by omega⟩
  exact key k

/-- **The `h0` of `sr2_tail_never_widens` discharged after a reference step**
(`klv_refStep_member`): a tail that starts right after a reference step starts inside the funnel.
RULE-LEVEL. -/
theorem sr2_tail_never_widens_of_ref {P : FunnelParams} {η κr : ℝ} {E : ℕ → St (Pt σ) ℝ}
    {pr : ℕ → ℝ} {Rs : ℕ → Prop} {K j₀ : ℕ} (hκr0 : 0 ≤ κr) (hκr1 : κr < 1)
    (hstep : ∀ j ≥ K, RefStep (P.strategy P.klvUpdate) η (runLS (fun i => (E i).x) pr)
        (E j) (E (j + 1)) ∨ (Rs j ∧ ResumeStep P κr (E j) (E (j + 1))))
    (hRA : ∀ j ≥ K, Rs j → (measV (E (j + 1)).x.2).θ ≤ κr * (measV (E j).x.2).θ)
    (hj₀ : K ≤ j₀)
    (href : RefStep (P.strategy P.klvUpdate) η (runLS (fun i => (E i).x) pr) (E j₀) (E (j₀ + 1))) :
    ∀ j ≥ j₀ + 1, (measV (E j).x.2).θ ≤ (E j).s ∧ (E (j + 1)).s ≤ (E j).s :=
  sr2_tail_never_widens hκr0 hκr1 (fun j hj => hstep j (by omega)) (fun j hj => hRA j (by omega))
    (klv_refStep_member P η _ href)

/-- **`reduction_theorem1_floor`, composed on an erased run of the `sr2_unbounded` shape**
(re-routed 2026-12-18 through `resumeStep_reductionArmF_runLS`; the resumes are floored at
`af040ad00`): under the hypotheses of `sr2_tail_never_widens` and `f` bounded below, `h → 0` along
the tail. Same ARGUED transfer of Rg-RA. RULE-LEVEL. -/
theorem sr2_tail_theorem1 {P : FunnelParams} {η κr : ℝ} {E : ℕ → St (Pt σ) ℝ}
    {pr : ℕ → ℝ} {Rs : ℕ → Prop} {K : ℕ} (hη : 0 < η) (hκr0 : 0 ≤ κr) (hκr1 : κr < 1)
    (hstep : ∀ j ≥ K, RefStep (P.strategy P.klvUpdate) η (runLS (fun i => (E i).x) pr)
        (E j) (E (j + 1)) ∨ (Rs j ∧ ResumeStep P κr (E j) (E (j + 1))))
    (hRA : ∀ j ≥ K, Rs j → (measV (E (j + 1)).x.2).θ ≤ κr * (measV (E j).x.2).θ)
    (h0 : (measV (E K).x.2).θ ≤ (E K).s) (hL : ∃ L, ∀ j, L ≤ (measV (E j).x.2).φ) :
    Filter.Tendsto (hSeq (runLS (fun i => (E i).x) pr) (fun k => E (K + k))) Filter.atTop
      (nhds 0) := by
  obtain ⟨L, hL⟩ := hL
  exact reduction_theorem1_floor P η (runLS (fun i => (E i).x) pr) hη hκr0 hκr1
    (seq := fun k => E (K + k))
    (fun k => by
      rcases hstep (K + k) (by omega) with hR | ⟨hr, hs⟩
      · exact Or.inl hR
      · exact Or.inr (resumeStep_reductionArmF_runLS hs (hRA (K + k) (by omega) hr)))
    h0 ⟨L, fun k => hL (K + k)⟩

/-- **The `hstep` of `resume_finite_theorem1` past the last resume, composed**: under the
hypotheses of `sr2_unbounded`, the erased run is, from some `K` on, a run of reference steps of
the published funnel at the run-built data (`sr2_unbounded`, then `eventually_of_count_le` on the
capped resume count). Same CONDITIONAL SCHEMA and the same reading as `sr2_unbounded`: at
positive tolerances no run whose iterates converge to a point satisfies the hypotheses. -/
theorem sr2_last_resume {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (hPK : PK P cfg.K) (hr : RS_22 O) (on : σ.Eqb → Bool)
    (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeU cfg (leaf k) (seq k) (ans k)) :
    ∃ (ι : ℕ → ℕ) (pr : ℕ → ℝ) (K : ℕ), StrictMono ι ∧ (∀ k, ∃ j, k ≤ ι j) ∧
      ∀ j ≥ K, RefStep (P.strategy P.klvUpdate) cfg.K.σA
        (runLS (fun i => (proj (seq (ι i))).x) pr) (proj (seq (ι j))) (proj (seq (ι (j + 1)))) := by
  obtain ⟨ι, pr, Rs, K₁, hmono, hstep, hcap, hcof⟩ :=
    sr2_unbounded hv hΔmax hPK hr on h0 hnn0 hrun heqb hreg
  obtain ⟨K, hK⟩ := eventually_of_count_le cfg.maxEntries hcap
  exact ⟨ι, pr, max K K₁, hmono, hcof, fun j hj =>
    (hstep j (le_trans (le_max_right K K₁) hj)).resolve_right
      (fun h => hK j (le_trans (le_max_left K K₁) hj) h.1)⟩

end

end SqpDriver

end GlobalizationProofs
