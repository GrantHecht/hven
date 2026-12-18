import GlobalizationProofs.SqpDriverDepth1
import GlobalizationProofs.SqpDriverP2Model

/-!
# The SQP driver transition model, P3a: the rule-6 witnesses and the F1 refutation (pin 907091f84)

Status: **P3a witnesses. PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rules 2, 4, 5, 6). Code pin
`907091f84` (SQP and QP code byte-identical to `69dd2182c`). Scope: both experimental radius keys
off.

## The signature (a deviation from the §1.5 plan, forced; dated 2026-12-17)

The plan put the box on `cmSig`. That is not expressible: `cmSig.QpCtx = Unit`, so a step box
`lo ctx`, `up ctx` cannot depend on the build point, and `cmSig.clamp = id`, so `ClampSpec` fails
for any bounded box. The witnesses use **`bxSig`**: `cmSig` with the subproblem context the build
point's coordinate (`QpCtx := ℝ`) and `clamp` the componentwise clamp onto `[0, 1]`
(`min(max(x, 0), 1)`, the code's `cwiseMax(lower).cwiseMin(upper)`, S:10317). Every other carrier,
the problem (`f(x) = (1 - 2x)²`, `c(x) = 1 - x`, `h = |c|`), the configuration `cmCfg` and the
answers are the P2 model's. The box is `[0, 1]` with the step box `[-x, 1 - x]` at the build
point `x` (BX-1 holds at every build point, `bx_conform`).

## Witnesses

1. **The P2 run in the box** (`bxSeq5`, the five majors of `p2_accept_between`: an X1 reject, an
   f-accept, a resume, an h-accept, a resume; `x = 0, 0, ½, ¾, 17/20, 19/20`). Every major is a
   box-conforming major (`MajorBox`) for the oracle family `bxO` (the weakest relations satisfying
   QP-1, QP-14 and the P3 rows QP-3, EL-5, SOC-6, QP-15, with the certificate's scale at most
   `S = 1`, at the magnitude `m = ‖v‖∞`), with the `Sub` answers in the box (`bxSubOk`). NON-DEGENERATE in its box readings:
   every QP step is inside its radius (`cm_step_fit`) and its step box. **The run tolerance is
   positive** (2026-12-17, review fix round): the relative rows are instantiated at `εQP = εW =
   epsQP cmCfg.qpFeasTol cmCfg.feasTol = 10⁻⁴`, RS-19 at `ε = εW`, and `box_reach_boxTol`,
   `box_run_prefix`, `box_step`, `accept_inBox` (A1, A2), `resume_inBox` (both resumes),
   `build_inv`, `box_init`, `hFull_le_reach`, `box_term` and `MajorBox.major` are applied at that
   tolerance. The family's engines are also exact (`bx_exact`), so `box_reach_exact`,
   `accept_inBox_exact` (`p3_exact`) and `rollback_inBox` (at `ε = 0`) are applied too.
2. **A rollback and a terminal major** from states of the run: `ROLLBACK/MEASURE` from `bxS2`
   (DEGENERATE in its recorded `kf = false`, as `cm_majorRb`) for `rollback_inBox`, and
   `FINISH_TEST/LIMIT/TIME` at the end of the run (a time limit is an environment reading, GENUINE)
   for `box_term`.
3. **The F1 refutation** (`exact_box_refuted_at_F1`): one failure-step commit from `x = 1` with the
   step `feasTol/2` outside the step box, judged as an h-accept. Its own problem: `f(x) = -x`,
   `c(x) = 2 - x` (the row's root `x = 2` lies outside the box, so the linearised QP is infeasible
   in the box). RULE-LEVEL refutation, **not reproduced on an engine**; DEGENERATE in its QP
   reading: the `iterLimit` answer with that step is admitted by the relation, not produced by an
   engine. `failureStep_inBoxTol` is applied to it.

The P3b witnesses (the recursion, the escape) are `SqpDriverDepth1Model`.

## NOT exercised (PROCESS rule 5)

* `fs` armed (the warm full-step mode): `BoxInv`'s third conjunct and the watchdog revert's move to
  `w.bx` are exercised by no run (`fs = none` throughout);
* a B2 move (`BoxConform.b2`, BX-3/BX-4): `b2 = none` in every answer;
* an E3 (elastic) commit and an SOC commit: EL-5 and SOC-6 hold of the oracle family but are
  consumed by no witness;
* the off-box tolerance itself is unexercised (witnesses run at ε > 0 on exact-engine oracles):
  no engine answer sits OFF the step box within `εQP`, since the family's steps are exact and the
  relative rows hold by `inStepRel_of_inStep`, not by a step the exact rows would refuse; and no
  scale `S > 1`;
* a certificate magnitude `m > ‖v‖∞` (second review fix, 2026-12-17): every witness reads QP-3,
  EL-5 and SOC-6 at `m = ‖v‖∞`; the quasi-Newton lift's auxiliaries and the elastic slacks, which
  make the magnitude larger on the code, are not modelled;
* the X2/X3/F3 restoration requesters (both resumes are E2), and RS-19's second installer, the kept
  restoration exit (both sub-solves resume);
* the N2 rollback (the rollback witness is N1, `ROLLBACK/MEASURE` before the build);
* a step box strictly tighter than `box − x` (the caller step limit, S:7101-7120): every build
  here has `lo = lb − x`, `up = ub − x` exactly;
* `hessian_mode = kLbfgsDamped`: its builder (`build_subproblem_without_hessian`, AES:886-887 via
  S:7212) and its lift (`QnLiftBridge::solve`, the engine solving the lifted problem): the model
  does not distinguish the builders or the modes, and no witness names one;
* `qp_mode = kSsn` and `kIpqp`: the oracle family is mode-agnostic, and no witness reads a face
  refinement or the SSN tier's own answer;
* the slack reset (BX-5), a sub-driver-only path;
* an F1 commit that stays INSIDE the exact box, and a failure step on the main run (witness 3 is a
  one-major refutation, not a run);
* a box with an infinite bound, and the effective-box rule (a declared bound beyond
  `common.infinite_bound`);
* everything `SqpDriverModel` and `SqpDriverP2Model` list for the P2 run.

MODEL statements. Tolerance gaps (PROCESS rule 7): the engine tolerance `εQP` (QP-3, carried by
the model); FP-6 (the ℝ model is exact; `fl(x + v)` may sit ulps beyond, not bounded by the
model); ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

/-! ## 1. Generic packaging -/

section Generic

variable {σ : Sig} {B : BoxSig σ} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- Packaging a box-conforming major from its branch equation. -/
theorem majorBox_of {ra : RestoAns σ} {b : Br σ} {c : Leaf} {r : Outcome σ}
    (hok : AnsOk cfg O s a) (hra : RestoAnsOk cfg O s a ra) (hb : branch cfg a s = b)
    (hf : finish cfg a ra s b = (c, r)) (hc : BoxConform B cfg s a) : MajorBox B cfg O c s r :=
  ⟨a, ra, hok, hra, by show finish cfg a ra s (branch cfg a s) = _; rw [hb, hf], hc⟩

/-- At a started state with no watch and no polish, the prelude is the identity. -/
theorem prelude_id_gen (q : DState σ) (a : Ans σ) (hst : q.started = true) (hfs : q.fs = none)
    (hp : a.polish = none) (hbest : a.best = q.best) : preludeState cfg q a = q := by
  cases q
  simp only at hst hfs hbest
  subst hst hfs
  simp only [preludeState, seedState, watchState, hp, hbest, ↓reduceIte]

/-- The post-optimal state's fields, at a state the prelude fixes, with no B2. -/
theorem optS_fields_gen (q : DState σ) (a : Ans σ) (hpre : preludeState cfg q a = q)
    (hb : a.b2 = none) :
    (optS cfg q a).funnel = q.funnel ∧ (optS cfg q a).ev = q.ev ∧
      (optS cfg q a).fs = q.fs ∧ (optS cfg q a).latch = q.latch ∧
      (optS cfg q a).x = q.x ∧ (optS cfg q a).iter = q.iter ∧
      (optS cfg q a).spentResto = q.spentResto ∧ (optS cfg q a).resto = q.resto ∧
      (optS cfg q a).stepsAccepted = q.stepsAccepted ∧ (optS cfg q a).started = q.started ∧
      (optS cfg q a).Δ = q.Δ ∧ (dispS cfg q a).x = q.x ∧ (dispS cfg q a).ev = q.ev := by
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, hpre, buildState, hb]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem ptest_gen (q : DState σ) (a : Ans σ) (hkf : a.kf = true)
    (hc : a.converged = false) (hl : (preludeState cfg q a).latch.intr = false)
    (ht : a.token = false) (hlim : a.limit = none)
    (hit : (preludeState cfg q a).iter + (preludeState cfg q a).spentResto < cfg.maxIter) :
    Ptest cfg (preludeState cfg q a) a := by
  refine ⟨hkf, ?_⟩
  rintro (h | ⟨-, h | h⟩ | h | h)
  · rw [hc] at h; cases h
  · rw [hl] at h; cases h
  · rw [ht] at h; cases h
  · rw [hlim] at h; cases h
  · exact absurd h (Nat.not_le.mpr hit)

/-- An `AnsOk` at a major that ends at the exit test: no oracle is read. -/
theorem ansOk_of_exit (h : ExitT cfg (preludeState cfg s a) a) : AnsOk cfg O s a := by
  have hP : ¬ Ptest cfg (preludeState cfg s a) a := fun hp => hp.2 h
  exact ⟨fun h => absurd h hP, fun h => absurd h.1 hP, fun h => absurd h.1.1 hP,
    fun h => absurd h.1.1.1 hP, fun h => absurd h.1.1 hP, fun h => absurd h.1.1.1.1 hP⟩

/-- **An X1 major** (`REJECT_SHRINK`) as a box-conforming major. -/
theorem majorBox_x1 (hok : AnsOk cfg O s a) (hP : Popt cfg s a) (hv : (vOut cfg s a).v = .reject)
    (hfl : ¬ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ) (hc : BoxConform B cfg s a) :
    MajorBox B cfg O (.rejectShrink (vOut cfg s a).rc (elasticApplied a)) s
      (.cont (contState (shrinkState cfg s a) a)) := by
  have hb : branch cfg a s = .x1 := by
    rw [branch_popt hP, brVerdict, ite_eq_left hv, ite_eq_right hfl]
  exact majorBox_of (ra := RestoAns.dummy s) hok (restoAnsOk_of_none (by simp only [restoReq, hb]))
    hb rfl hc

/-- **An accept-commit major** (`ACCEPT/<k>·COMMIT`) as a box-conforming major. -/
theorem majorBox_acc {xC : Vec σ.n} (hok : AnsOk cfg O s a) (hP : Popt cfg s a)
    (hv : accepts (vOut cfg s a).v = true) (hx : (vOut cfg s a).xT = some xC)
    (hC0 : ¬ C0 (optS cfg s a) a) (hc : BoxConform B cfg s a) :
    MajorBox B cfg O (.accept (acceptKind cfg (optS cfg s a) a (vOut cfg s a)) .commit) s
      (.cont (commitState cfg (optS cfg s a) a xC
        (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
        (qsE a).regionLimited (vOut cfg s a).ctx (decide ((vOut cfg s a).v = .acceptH))
        (vOut cfg s a).F)) := by
  obtain ⟨hnr, hns⟩ := not_reject_restore hv
  have hb : branch cfg a s = .acc xC := by
    rw [branch_popt hP, brVerdict, ite_eq_right hnr, ite_eq_right hns]; simp only [hx]
  refine majorBox_of (ra := RestoAns.dummy s) hok (restoAnsOk_of_none (by simp only [restoReq, hb]))
    hb ?_ hc
  simp only [finish, hC0, ↓reduceIte, reduceCtorEq]

/-- **A non-finite rollback** (`ROLLBACK/MEASURE`) as a box-conforming major. -/
theorem majorBox_n1 {r : Snap σ} (hkf : a.kf = false) (hr : s.rollback = some r)
    (hfs : s.fs = none) (hfl : ¬ shrinkHitsFloor cfg.Δmin r.Δ) (hc : BoxConform B cfg s a) :
    MajorBox B cfg O (.rollback .measure) s
      (.cont (contState (rollbackState cfg r a.rbBest s) a)) := by
  have hb : branch cfg a s = .n1 r := by
    rw [branch, ite_eq_right (by simp [hkf])]; simp only [hr, ite_eq_left (And.intro hfs hfl)]
  exact majorBox_of (ra := RestoAns.dummy s) (ansOk_of_kf hkf)
    (restoAnsOk_of_none (by simp only [restoReq, hb])) hb rfl hc

/-- **A finish-test major** (`FINISH_TEST`, not converged, a limit flag) as a box-conforming
major. -/
theorem majorBox_t24 {l : LimitKind} (hkf : a.kf = true) (hc0 : a.converged = false)
    (hl : a.limit = some l) (hbb : a.budgetBest = false)
    (hst : ¬ StopT (preludeState cfg s a) a) (hc : BoxConform B cfg s a) :
    MajorBox B cfg O (.finishTest (.limit l false)) s
      (.term .current (contState (preludeState cfg s a) a)) := by
  have hT : ExitT cfg (preludeState cfg s a) a := Or.inr (Or.inr (Or.inl (by simp [hl])))
  have hb : branch cfg a s = .t24 := by
    rw [branch, ite_eq_left hkf, ite_eq_left hT, ite_eq_right hst]
  refine majorBox_of (ra := RestoAns.dummy s) (ansOk_of_exit hT)
    (restoAnsOk_of_none (by simp only [restoReq, hb])) hb ?_ hc
  simp only [finish, hc0, hl, hbb]
  rfl

end Generic

/-! ## 2. The signature, the box, the oracles -/

/-- `cmSig` with the box carried: the subproblem context is the build point's coordinate
(`QpCtx := ℝ`), and `clamp` is the componentwise clamp onto `[0, 1]` (S:10317). -/
def bxSig : Sig where
  n := 1
  me := 1
  mi := 0
  Bundle := Unit
  QpCtx := ℝ
  Eqb := Bool
  Seed := Unit
  FP := Unit
  Best := Unit
  clamp := fun x i => min (max (x i) 0) 1

/-- The box `[0, 1]`, with the step box `[-c, 1 - c]` of a subproblem built at `x = c`
(`qp.lower = lower_ - x`, `qp.upper = upper_ - x`, AES:837-838, 886-887). -/
def bxB : BoxSig bxSig where
  lb := fun _ => ((0 : ℝ) : EReal)
  ub := fun _ => ((1 : ℝ) : EReal)
  hlu := fun _ => EReal.coe_le_coe_iff.mpr zero_le_one
  lo := fun (c : ℝ) _ => ((-c : ℝ) : EReal)
  up := fun (c : ℝ) _ => ((1 - c : ℝ) : EReal)

/-- The point `x = r`. -/
def bpt (r : ℝ) : Vec bxSig.n := fun _ => r

/-- The coordinate. -/
def bco (x : Vec bxSig.n) : ℝ := x ⟨0, Nat.one_pos⟩

@[simp] theorem bco_bpt (r : ℝ) : bco (bpt r) = r := rfl

@[simp] theorem bpt_add (r q : ℝ) : bpt r + bpt q = bpt (r + q) := rfl

theorem bx_inBox {ε : ℝ} {x : Vec bxSig.n} :
    InBoxε bxB ε x ↔ ∀ i, 0 - ε ≤ x i ∧ x i ≤ 1 + ε := by
  unfold InBoxε
  simp only [bxB, ← EReal.coe_sub, ← EReal.coe_add, EReal.coe_le_coe_iff]

theorem bx_inStep {c ε : ℝ} {v : Vec bxSig.n} :
    InStep bxB c ε v ↔ ∀ i, -c - ε ≤ v i ∧ v i ≤ 1 - c + ε := by
  unfold InStep
  simp only [bxB, ← EReal.coe_sub, ← EReal.coe_add, EReal.coe_le_coe_iff]

/-- BX-1 at the build point: the step box `[-c, 1 - c]` shifted by `c` is the box. -/
theorem bx_build (c : ℝ) : BuildBox bxB c (bpt c) := by
  intro i
  simp only [bxB, bpt, ← EReal.coe_add, EReal.coe_le_coe_iff]
  constructor <;> linarith

theorem bpt_inBox {ε r : ℝ} (hε : 0 ≤ ε) (h0 : 0 ≤ r) (h1 : r ≤ 1) : InBoxε bxB ε (bpt r) :=
  bx_inBox.mpr fun _ => ⟨by simp only [bpt]; linarith, by simp only [bpt]; linarith⟩

/-- BX-3: the clamp lands in the box. -/
theorem bx_clamp : ClampSpec bxB := fun x =>
  bx_inBox.mpr fun i => ⟨by
    show 0 - 0 ≤ min (max (x i) 0) 1
    exact (sub_zero (0 : ℝ)).symm ▸ le_min (le_max_right _ _) zero_le_one, by
    show min (max (x i) 0) 1 ≤ 1 + 0
    rw [add_zero]; exact min_le_right _ _⟩

/-- A finite evaluation with the given `f` and `h`. -/
def bxVals (f h : ℝ) : Vals bxSig := ⟨rv f, rv h, true, ()⟩

/-- The P2 problem's evaluation: `f(x) = (1 - 2x)²`, `h = |1 - x|`. -/
def bxEval (x : Vec bxSig.n) : Vals bxSig := bxVals (cmF (bco x)) |cmC (bco x)|

theorem bxEval_pt (r : ℝ) : bxEval (bpt r) = bxVals (cmF r) |cmC r| := rfl

/-- The oracle family: `Ev` is the evaluation `E`, `Sub` is `S`; `Qp`, `Lad`, `Soc` are the
weakest relations satisfying their rows of `Oracles.Contract` and the P3 rows (the steps in the
exact step box, so QP-3, EL-5 and SOC-6 hold at every `εQP ≥ 0`, and `EngineExactBox`; QP-15; the
certificate's scale at most `1`, `StepScale` with `S = 1`, added 2026-12-17); `build` and `eqb`
admit everything. -/
def bxO (E : Vec bxSig.n → Vals bxSig) (S : SubIn bxSig → SubOut bxSig → Prop) :
    Oracles bxSig where
  qp i q := q.status ≠ .inexact ∧ (q.p = none → q.pred.fin = none) ∧
    (q.status = .optimal → q.p.isSome) ∧
    ∀ v, q.status = .optimal → q.p = some v → InStep bxB i.ctx 0 v ∧ ScaleLe bxB i.ctx ‖v‖ 1
  lad i _ r := (r.usable = true → r.proj.status = .optimal) ∧
    (r.weightExh = true → r.proj.status = .optimal) ∧ (r.proj.p = none → r.proj.pred.fin = none) ∧
    (r.usable = true → r.proj.p.isSome) ∧
    ∀ v, r.usable = true → r.proj.p = some v → InStep bxB i.ctx 0 v ∧ ScaleLe bxB i.ctx ‖v‖ 1
  soc i a := a.status ≠ .inexact ∧
    ∀ v, a.status = .optimal → a.p = some v → InStep bxB i.ctx 0 v ∧ ScaleLe bxB i.ctx ‖v‖ 1
  sub := S
  ev _ x v := v = E x
  build _ _ _ := True
  eqb _ _ _ := True

/-- The family's engines are exact (`EngineExactBox`, the named hypothesis; 2026-12-17). -/
theorem bx_exact (E : Vec bxSig.n → Vals bxSig) (S : SubIn bxSig → SubOut bxSig → Prop) :
    EngineExactBox bxB (bxO E S) :=
  ⟨fun _ _ _ h hst hp => (h.2.2.2 _ hst hp).1, fun _ _ _ _ h hu hp => (h.2.2.2.2 _ hu hp).1,
    fun _ _ _ h hst hp => (h.2 _ hst hp).1⟩

/-- QP-15 holds of the family. -/
theorem bx_qp15 (E : Vec bxSig.n → Vals bxSig) (S : SubIn bxSig → SubOut bxSig → Prop) :
    QP_15 (bxO E S) :=
  ⟨fun _ _ h hst => h.2.2.1 hst, fun _ _ _ h hu => h.2.2.2.1 hu⟩

/-- **The P3 rows hold of the family at every `εQP ≥ 0`, with the scale bound `S = 1`**
(RESTATED 2026-12-17: the relative rows; instantiated by the witnesses at `εQP = εW > 0`). -/
theorem bx_qpBox (E : Vec bxSig.n → Vals bxSig) (S : SubIn bxSig → SubOut bxSig → Prop)
    {εQP : ℝ} (hε : 0 ≤ εQP) : QpBox bxB εQP 1 (bxO E S) :=
  qpBox_of_exact (bx_exact E S) (bx_qp15 E S)
    ⟨le_rfl, fun _ _ _ h hst hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2.2.2 _ hst hp).1,
        (h.2.2.2 _ hst hp).2⟩,
      fun _ _ _ _ h hu hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2.2.2.2 _ hu hp).1,
        (h.2.2.2.2 _ hu hp).2⟩,
      fun _ _ _ h hst hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2 _ hst hp).1,
        (h.2 _ hst hp).2⟩⟩ hε

/-- QP-14 holds of the family. -/
theorem bx_qp14 (E : Vec bxSig.n → Vals bxSig) (S : SubIn bxSig → SubOut bxSig → Prop) :
    QP_14 (bxO E S) :=
  ⟨fun _ _ h => h.2.1, fun _ _ _ h => h.2.2.1⟩

/-- The conformance of an answer with no B2, no recorded `inBoxTol`, a slack-reset point in the
box, built at the post-prelude point (BX-1 holds at every build point). -/
theorem bx_conform (cfg : Cfg) (s : DState bxSig) (a : Ans bxSig)
    (hx : (preludeState cfg s a).x = bpt a.qctx) (hin : a.inBoxTol = false) (hb2 : a.b2 = none)
    (hsr : InBoxε bxB 0 a.srX) : BoxConform bxB cfg s a := by
  refine ⟨?_, fun h => (by rw [hin] at h; cases h), fun x ev h => (by rw [hb2] at h; cases h),
    fun _ _ hε _ _ => inBoxε_mono hε hsr⟩
  have : (buildState (preludeState cfg s a) a).x = (preludeState cfg s a).x := by
    simp only [buildState, hb2]; split_ifs <;> rfl
  rw [this, hx]
  exact bx_build _

/-! ## 3. The F1 refutation (RULE-LEVEL; not reproduced on an engine) -/

/-- The F1 witness's problem: `f(x) = -x`, `h = |2 - x|` (the row `c(x) = 2 - x`, whose root
lies outside the box). -/
def f1Eval (x : Vec bxSig.n) : Vals bxSig := bxVals (-(bco x)) |2 - bco x|

/-- `cmCfg` with the failure step on. -/
def cfgF : Cfg := { cmCfg with qpFailureStep := true }

/-- The initial state at `x = 1` (`f = -1`, `h = 1`). -/
def f1S0 : DState bxSig :=
  { iter := 0, x := bpt 1, lamE := 0, lamI := 0, ev := f1Eval (bpt 1), Δ := ((1 : ℝ) : Radius),
    funnel := ⟨0, 0, false, false, false⟩, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
    pending := none, fp := none, stale := true, haveSeed := false, atStart := true,
    started := false, seed := (), qp := (1 : ℝ), resto := ⟨0, 0, false⟩, stepsAccepted := 0,
    spentResto := 0, rollback := none, fs := none, eqb := false, latch := ⟨false, false, false⟩,
    best := () }

/-- The failed QP answer: `iterLimit` with the step `p = feasTol/2 = 1/2000` (outside the step box
`[-1, 0]` by `1/2000`, inside it widened by `feasTol`), owned by the walk, with the recorded
`pred = 1/2000` (`-g·p` for `g = -1`). -/
def f1Qs : QpOut bxSig :=
  { status := .iterLimit, p := some (bpt (1 / 2000)), regionLimited := false, walkOwns := true,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false,
    pred := rv (1 / 2000), fp := (), seed := (), lamE := 0, lamI := 0 }

/-- The F1 major's answers: the recorded `inBoxTol` true, the trial at `x = 1 + 1/2000`. -/
def f1A : Ans bxSig :=
  { kf := true, resid := .nan, converged := false, within := false,
    polish := none, best := (), rbBest := (), limit := none, budgetBest := false, token := false,
    qctx := (1 : ℝ), qf := true, b2 := none, eqbB := false, dropB := false, hf := none, s1 := false,
    s2 := false, s3 := false, qs := f1Qs, inBoxTol := true, eg := false,
    lad := ⟨false, false, none, f1Qs⟩, warmNonempty := false, regDiffers := false,
    evF1 := f1Eval (bpt (1 + 1 / 2000)), evT := f1Eval (bpt 1), eqbOn := false,
    eqbSuspect := false, eqbZ := false, ovr := false, socA := ⟨.optimal, none, f1Eval (bpt 1), (), 0, 0⟩,
    srX := bpt 0, srEv := f1Eval (bpt 0), srParentOk := false, eqbRung := none, tokC := false,
    evC := f1Eval (bpt (1 + 1 / 2000)), lamC := (0, 0), cb := false }

/-- The F1 witness's oracles: the family with its evaluation and no `Sub` answer. -/
def f1O : Oracles bxSig := bxO f1Eval (fun _ _ => False)

theorem f1_prelude : preludeState cfgF f1S0 f1A =
    { f1S0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, f1S0, f1A, cfgF, cmCfg, cmK, FunnelSt.reset,
    f1Eval, bxVals, Rd.toR]
  norm_num

theorem f1_disp : (dispS cfgF f1S0 f1A).x = bpt 1 ∧ (dispS cfgF f1S0 f1A).fs = none ∧
    (dispS cfgF f1S0 f1A).ev = f1Eval (bpt 1) ∧
    (dispS cfgF f1S0 f1A).funnel = ⟨100, 100, false, true, false⟩ ∧
    (dispS cfgF f1S0 f1A).latch = ⟨false, false, false⟩ := by
  simp only [dispS, preDispS, dispatchState, qpState, f1_prelude, buildState,
    show f1A.b2 = none from rfl]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl⟩

/-- The failure-step judgement: an h-type acceptance (`h` falls from `1` to `1999/2000` under the
width `100`; the switching test fails, `δ·1² > pred = 1/2000`). -/
theorem f1_judge : (f1J cfgF f1S0 f1A).1 = .acceptH := by
  obtain ⟨-, -, hev, hF, -⟩ := f1_disp
  simp only [f1J, f1Ctx, hev, hF, f1_prelude]
  simp [judge, f1A, f1S0, f1Eval, bxVals, f1Qs, cfgF, cmCfg, cmK]
  norm_num

theorem f1_pfail : Pfail cfgF f1S0 f1A := by
  refine ⟨⟨ptest_gen _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, by simp [qsE, f1A, f1Qs]⟩
  · rw [f1_prelude]; rfl
  · rw [f1_prelude]; simp [f1S0, cfgF, cmCfg]

theorem f1_g : F1g cfgF f1S0 f1A := by
  obtain ⟨-, hfs, -⟩ := f1_disp
  refine ⟨⟨⟨rfl, rfl, hfs, rfl, ⟨Or.inr (Or.inl rfl), rfl, rfl⟩, bpt (1 / 2000), rfl, ?_⟩,
    Or.inl ⟨((1 / 2000 : ℝ) : EReal), rfl, EReal.coe_lt_coe_iff.mpr (by norm_num)⟩⟩, ?_⟩
  · have : Nonempty (Fin bxSig.n) := ⟨⟨0, Nat.one_pos⟩⟩
    rw [show ‖bpt (1 / 2000)‖ = |(1 / 2000 : ℝ)| from
      (pi_norm_const (ι := Fin bxSig.n) (1 / 2000 : ℝ)).trans (Real.norm_eq_abs _)]
    norm_num
  · rw [f1_judge]; rfl

theorem f1_ansOk : AnsOk cfgF f1O f1S0 f1A := by
  obtain ⟨hdx, -⟩ := f1_disp
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [f1A, f1Qs], by simp [f1A, f1Qs],
      by simp [f1A, f1Qs], fun v h => by simp [f1A, f1Qs] at h⟩,
    fun h => absurd h.2.1 (by simp [f1A]), fun _ v hv => ?_,
    fun h => absurd h.2.2 (by simp [qsE, f1A, f1Qs]), fun h => absurd h.1.1.2.2 (by simp [qsE, f1A, f1Qs])⟩
  simp only [f1A, f1Qs, Option.some.injEq] at hv
  subst hv
  show f1A.evF1 = f1Eval ((dispS cfgF f1S0 f1A).x + bpt (1 / 2000))
  rw [hdx, bpt_add]
  rfl

/-- The state after the failure-step commit: `x = 1 + 1/2000`. -/
def f1S1 : DState bxSig :=
  let sF := { dispS cfgF f1S0 f1A with qpFail := 0, rungs := ∅, pending := none, fp := none }
  commitState cfgF sF f1A ((dispS cfgF f1S0 f1A).x + bpt (1 / 2000)) f1A.qs.seed true
    f1A.qs.regionLimited (f1Ctx (dispS cfgF f1S0 f1A) (preludeState cfgF f1S0 f1A).ev.h f1A)
    (decide ((f1J cfgF f1S0 f1A).1 = .acceptH)) (f1J cfgF f1S0 f1A).2.2

/-- **The F1 commit as a box-conforming major** (`FAILURE_STEP/ACCEPT_H·COMMIT`). -/
theorem f1_major : MajorBox bxB cfgF f1O (.failureStep (f1J cfgF f1S0 f1A).1 .commit) f1S0
    (.cont f1S1) := by
  obtain ⟨-, -, -, -, hlat⟩ := f1_disp
  have hC0 : ¬ C0 (dispS cfgF f1S0 f1A) f1A := by
    rw [C0, hlat]; simp [pushLatch, f1A]
  have hb : branch cfgF f1A f1S0 = .f1 (bpt (1 / 2000)) := by
    rw [branch_pfail f1_pfail, brFail, ite_eq_right (by simp [cfgF, cmCfg]), dite_eq_left f1_g,
      Option.get_of_eq_some _ (show f1A.qs.p = some (bpt (1 / 2000)) from rfl)]
  refine majorBox_of (ra := RestoAns.dummy f1S0) f1_ansOk
    (restoAnsOk_of_none (by simp only [restoReq, hb])) hb ?_ ?_
  · simp only [finish, hC0, ↓reduceIte]
    rfl
  · refine ⟨?_, fun _ v hv => ?_, fun x ev h => (by cases h), fun _ _ hε _ _ => bpt_inBox hε le_rfl
      zero_le_one⟩
    · rw [show (buildState (preludeState cfgF f1S0 f1A) f1A).x = bpt 1 from f1_disp.1]
      exact bx_build 1
    · simp only [f1A, f1Qs, Option.some.injEq] at hv
      subst hv
      refine bx_inStep.mpr fun _ => ⟨?_, ?_⟩ <;> simp only [bpt, f1A, cfgF, cmCfg] <;> norm_num

/-- **`exact_box_refuted_at_F1`: the exact box is NOT invariant at the failure-step commit,
even with exact engines.** A model run satisfying every P3 row in its strongest form
(`ClampSpec`, `EngineExactBox` with QP-15, RS-19 at `ε = 0`, `BoxInv` at `ε = 0` before the major)
in which the failure step commits `x + v` with `v` outside the step box by `feasTol/2`: the gate
S:1327-1331 (`retryable`'s box conjunct with `common.feasibility_tol`, S:11378) admits it.
Refutation class **RULE-LEVEL** (PROCESS rule 4): about the failure-step rule and the acceptance
relation. **Not reproduced on an engine**: the gate admits any step within `feasTol` of the step
box, and no run in which an engine returns such a step has been recorded. Not
SHIPPED-BEHAVIOUR. DEGENERATE in its QP reading (the answer is admitted, not produced). The
`feasTol` form holds (`failureStep_inBoxTol`). RESTATED 2026-12-17: `EngineExactBox B O ∧ QP_15 O`
replaces `QpBox B O`, whose old content it is. Gaps: `feasTol` absolute per coordinate; FP-6. -/
theorem exact_box_refuted_at_F1 :
    ∃ (σ : Sig) (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (v : Verdict) (s s' : DState σ),
      0 ≤ cfg.feasTol ∧ ClampSpec B ∧ (EngineExactBox B O ∧ QP_15 O) ∧ RS_19 B 0 O ∧
      BoxInv B 0 s ∧ MajorBox B cfg O (.failureStep v .commit) s (.cont s') ∧
      ¬ InBoxε B 0 s'.x := by
  refine ⟨bxSig, bxB, cfgF, f1O, _, f1S0, f1S1, by norm_num [cfgF, cmCfg], bx_clamp,
    ⟨bx_exact f1Eval (fun _ _ => False), bx_qp15 f1Eval (fun _ _ => False)⟩,
    fun _ _ _ h => h.elim, ⟨bpt_inBox le_rfl zero_le_one le_rfl,
      fun _ h => (by cases h), fun _ h => (by cases h)⟩, f1_major, fun h => ?_⟩
  have hx : f1S1.x = bpt (1 + 1 / 2000) := by
    show (dispS cfgF f1S0 f1A).x + bpt (1 / 2000) = _
    rw [f1_disp.1, bpt_add]
  rw [hx] at h
  have := (bx_inBox.mp h ⟨0, Nat.one_pos⟩).2
  simp only [bpt] at this
  norm_num at this

/-- **Non-vacuity of `failureStep_inBoxTol`**: the refuting commit is in the `feasTol` box. -/
theorem f1_inBoxTol_witness : InBoxε bxB cfgF.feasTol f1S1.x :=
  failureStep_inBoxTol f1_major

/-! ## 4. The P2 run in the box -/

/-- An optimal QP answer with the step `p = r`, a binding radius, `pred = 1` (as `cmQsOpt`). -/
def bxQsOpt (r : ℝ) : QpOut bxSig :=
  { status := .optimal, p := some (bpt r), regionLimited := true, walkOwns := false,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false, pred := rv 1,
    fp := (), seed := (), lamE := 0, lamI := 0 }

/-- An infeasible QP answer with no step (as `cmQsInf`). -/
def bxQsInf : QpOut bxSig :=
  { bxQsOpt 1 with status := .infeasible, p := none, regionLimited := false, pred := .nan }

/-- The initial state (as `cmS0`): `x = 0`, `f = 1`, `h = 1`, `Δ = 1`. -/
def bxS0 : DState bxSig :=
  { iter := 0, x := bpt 0, lamE := 0, lamI := 0, ev := bxVals 1 1, Δ := ((1 : ℝ) : Radius),
    funnel := ⟨0, 0, false, false, false⟩, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
    pending := none, fp := none, stale := true, haveSeed := false, atStart := true,
    started := false, seed := (), qp := (0 : ℝ), resto := ⟨0, 0, false⟩, stepsAccepted := 0,
    spentResto := 0, rollback := none, fs := none, eqb := false, latch := ⟨false, false, false⟩,
    best := () }

/-- Major 0's answers (as `cmA0`), the subproblem built at `x = 0`. -/
def bxA0 : Ans bxSig :=
  { kf := true, resid := .nan, converged := false, within := false,
    polish := none, best := (), rbBest := (), limit := none, budgetBest := false, token := false,
    qctx := (0 : ℝ), qf := true, b2 := none, eqbB := false, dropB := false, hf := none, s1 := false,
    s2 := false, s3 := false, qs := bxQsOpt 1, inBoxTol := false, eg := false,
    lad := ⟨false, false, none, bxQsInf⟩, warmNonempty := false, regDiffers := false,
    evF1 := bxVals 1 0, evT := bxVals 1 0, eqbOn := false, eqbSuspect := false, eqbZ := false,
    ovr := false, socA := ⟨.optimal, none, bxVals 1 1, (), 0, 0⟩, srX := bpt 0,
    srEv := bxVals 1 1, srParentOk := false, eqbRung := none, tokC := false, evC := bxVals 1 0,
    lamC := (0, 0), cb := false }

/-- Major 1's answers (as `cmA1`), built at `x = 0`. -/
def bxA1 : Ans bxSig :=
  { bxA0 with qs := bxQsOpt (1 / 2), evF1 := bxVals 0 (1 / 2), evT := bxVals 0 (1 / 2),
              evC := bxVals 0 (1 / 2) }

/-- Major 2's answers (as `cmA2`), built at `x = ½`. -/
def bxA2 : Ans bxSig := { bxA0 with qs := bxQsInf, eg := true, qctx := (1 / 2 : ℝ) }

/-- The sub-solve's answer at major 2 (as `cmSub`): `x_r = ¾`. -/
def bxSub : SubOut bxSig :=
  { status := .stalled, xr := some (bpt (3 / 4)), evr := bxVals (1 / 4) (1 / 4), kktFin := true,
    feasR := rv (1 / 4), boxR := rv 0, hR := rv (1 / 4), pricedFeas := rv 0, stalled := false,
    certified := false, stopped := false, r3 := false, noWorse := true, spent := 3, lamE := 0,
    lamI := 0, latch := ⟨false, false, false⟩ }

/-- The run's `Sub` relation: a read-back evaluated at its own point, in the box (RS-19 at
`ε = 0`). -/
def bxSubOk (_i : SubIn bxSig) (o : SubOut bxSig) : Prop :=
  ∀ x, o.xr = some x → o.evr = bxEval x ∧ o.hR = (bxEval x).h ∧ InBoxε bxB 0 x

/-- The run's oracles. -/
def bxOm : Oracles bxSig := bxO bxEval bxSubOk

/-- The witnesses' engine tolerance (2026-12-17): `εW = epsQP cmCfg.qpFeasTol cmCfg.feasTol =
max(10 · 10⁻⁹, 10⁻¹ · 10⁻³) = 10⁻⁴ > 0`, so the run witnesses instantiate the relative rows at a
positive tolerance. -/
def εW : ℝ := epsQP cmCfg.qpFeasTol cmCfg.feasTol

theorem εW_eq : εW = 1 / 10000 := by
  simp only [εW, epsQP, kCertificateRowFactor, kInexactAcceptanceFraction, cmCfg]
  norm_num

theorem εW_pos : 0 < εW := by
  rw [εW_eq]
  norm_num

/-- RS-19 at `ε = εW` (RESTATED 2026-12-17; the form at `ε = 0` is `bx_rs19_exact`). -/
theorem bx_rs19 : RS_19 bxB εW bxOm := fun _ _ xr h _ hx _ _ =>
  inBoxε_mono εW_pos.le (h xr hx).2.2

/-- RS-19 at `ε = 0`, for the exact-engine witnesses (2026-12-17). -/
theorem bx_rs19_exact : RS_19 bxB 0 bxOm := fun _ _ xr h _ hx _ _ => (h xr hx).2.2

theorem bx_boxTol : boxTol cmCfg = 0 := by simp [boxTol, cmCfg]

theorem bx_boxTol_le : boxTol cmCfg ≤ εW := by
  rw [bx_boxTol]
  exact εW_pos.le

theorem bx_runTol : runTol cmCfg εW 1 = εW := by
  rw [runTol, bx_boxTol, mul_one]
  exact max_eq_right εW_pos.le

theorem bx_notZero (a : Ans bxSig) (h : (qsE a).regionLimited = true) :
    ¬ ZeroStep cmCfg (qsE a) :=
  fun hz => by rw [hz.1] at h; cases h

/-- The certificate's scale of a step `r` built at `c ∈ [0, 1]` inside its step box is at most
`1` (2026-12-17). -/
theorem bx_scale {r c : ℝ} (hc0 : 0 ≤ c) (hc1 : c ≤ 1) (h1 : -c ≤ r) (h2 : r ≤ 1 - c) :
    ScaleLe bxB c ‖bpt r‖ 1 := by
  have : Nonempty (Fin bxSig.n) := ⟨⟨0, Nat.one_pos⟩⟩
  rw [show ‖bpt r‖ = |r| from (pi_norm_const (ι := Fin bxSig.n) r).trans (Real.norm_eq_abs _)]
  refine ⟨abs_le.mpr ⟨by linarith, by linarith⟩, fun _ => ⟨?_, ?_⟩⟩
  · show |(((-c : ℝ)) : EReal).toReal| ≤ 1
    rw [EReal.toReal_coe]
    exact abs_le.mpr ⟨by linarith, by linarith⟩
  · show |(((1 - c : ℝ)) : EReal).toReal| ≤ 1
    rw [EReal.toReal_coe]
    exact abs_le.mpr ⟨by linarith, by linarith⟩

/-- The dispatch admits an optimal answer whose step lies in the step box at a build point in the
box (RESTATED 2026-12-17: `0 ≤ c ≤ 1`, for the scale). -/
theorem bx_qp_ok (S : SubIn bxSig → SubOut bxSig → Prop) (s : DState bxSig) (a : Ans bxSig)
    (r c : ℝ) (hst : a.qs.status = .optimal) (hp : a.qs.p = some (bpt r)) (hc : a.qctx = c)
    (hc0 : 0 ≤ c) (hc1 : c ≤ 1) (h1 : -c ≤ r) (h2 : r ≤ 1 - c) :
    (bxO bxEval S).qp (qpIn (preDispS cmCfg s a)) a.qs := by
  refine ⟨(by rw [hst]; decide), fun h => (by rw [hp] at h; cases h), fun _ => (by rw [hp]; rfl),
    fun v _ hv => ?_⟩
  rw [hp, Option.some.injEq] at hv
  subst hv
  rw [show (qpIn (preDispS cmCfg s a)).ctx = c from (buildState_qp _).trans hc]
  exact ⟨bx_inStep.mpr fun _ => ⟨by simp only [bpt]; linarith, by simp only [bpt]; linarith⟩,
    bx_scale hc0 hc1 h1 h2⟩

/-- The trial evaluation on the optimal branch is the evaluation at the trial point. -/
theorem bx_evT (S : SubIn bxSig → SubOut bxSig → Prop) (q : DState bxSig) (a : Ans bxSig)
    (r r' : ℝ) (hx : (dispS cmCfg q a).x = bpt r) (hq : (qsE a).p = some (bpt r'))
    (he : a.evT = bxEval (bpt (r + r'))) :
    ∀ v, (qsE a).p = some v → (bxO bxEval S).ev .values ((dispS cmCfg q a).x + v) a.evT := by
  intro v hv
  rw [hq, Option.some.injEq] at hv
  subst hv
  show a.evT = bxEval ((dispS cmCfg q a).x + bpt r')
  rw [hx, bpt_add]; exact he

/-- **An E2 resume** (`LADDER_RESTORATION/RESUMED`, unseeded) as a box-conforming major. -/
theorem bx_e2 {S : SubIn bxSig → SubOut bxSig → Prop} {s s' : DState bxSig} {a : Ans bxSig}
    {o : SubOut bxSig} (hok : AnsOk cmCfg (bxO bxEval S) s a)
    (hP : Pqp cmCfg (preludeState cmCfg s a) a) (heg : a.eg = true) (hs3 : a.s3 = false)
    (hU : a.lad.usable = false) (hE1 : ∀ r, ¬ E1g cmCfg (dispS cmCfg s a) a r)
    (hff : ¬ (FF cmCfg a.qs a.within ∧ a.qs.fallback = false))
    (hS : S (subIn cmCfg (dispS cmCfg s a) none false) o) (hr3 : o.r3 = false)
    (hres : restoStep cmCfg (dispS cmCfg s a) o o = .resumed s')
    (hbc : BoxConform bxB cmCfg s a) :
    MajorBox bxB cmCfg (bxO bxEval S) (.ladderRestoration .resumed false) s
      (.cont (contState s' a)) := by
  have hb : branch cmCfg a s = .e2 := by
    rw [branch_lad hP heg hs3 hU, brLad, dite_eq_right (fun ⟨r, h⟩ => hE1 r h), ite_eq_right hff]
  have hc : candE cmCfg s a = none := by simp [candE, cmCfg]
  refine majorBox_of (ra := ⟨o, o⟩) hok ?_ hb ?_ hbc
  · intro q c hq
    simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
    obtain ⟨rfl, rfl⟩ := hq
    refine ⟨fun _ => ?_, fun h => absurd h (by simp [hr3])⟩
    show S (subIn cmCfg (dispS cmCfg s a) (candE cmCfg s a) false) o
    rw [hc]; exact hS
  · simp only [finish, hres]
    simp [cmCfg, RestoResult.kind, restoOutcome]

/-! Major 0 -/

theorem bx_optS0 : optS cmCfg bxS0 bxA0 =
    { bxS0 with funnel := ⟨100, 100, false, true, false⟩, started := true, stale := false,
                qpFail := 0, rungs := ∅, pending := none, fp := none, rollback := none } := by
  simp [optS, optState, dispS, preDispS, dispatchState, qpState, buildState, preludeState,
    watchState, seedState, bxS0, bxA0, cmCfg, cmK, FunnelSt.reset, bxVals, Rd.toR]
  norm_num

theorem bx_prelude0 : preludeState cmCfg bxS0 bxA0 =
    { bxS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, bxS0, bxA0, cmCfg, cmK, FunnelSt.reset, bxVals,
    Rd.toR]
  norm_num

theorem bx_judge0 :
    judge cmCfg.K (optS cmCfg bxS0 bxA0).funnel
        (mainCtx (preludeState cmCfg bxS0 bxA0) (optS cmCfg bxS0 bxA0) bxA0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  rw [bx_optS0, bx_prelude0]
  simp [judge, mainCtx, bxS0, bxA0, bxVals, qsE, bxQsOpt, cmCfg, cmK]
  norm_num

theorem bx_vOut0 : (vOut cmCfg bxS0 bxA0).v = .reject ∧ (vOut cmCfg bxS0 bxA0).rc = .armijo ∧
    (vOut cmCfg bxS0 bxA0).F = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨h1, h2, h3, -⟩ := vOut_plain (cfg := cmCfg) (s := bxS0) (a := bxA0) rfl rfl
    (bx_notZero _ rfl) rfl
  rw [h1, h2, h3, bx_judge0]
  exact ⟨rfl, rfl, rfl⟩

theorem bx_ansOk0 (S : SubIn bxSig → SubOut bxSig → Prop) : AnsOk cmCfg (bxO bxEval S) bxS0 bxA0 := by
  refine ⟨fun _ => trivial, fun _ => bx_qp_ok S _ _ 1 0 rfl rfl rfl le_rfl zero_le_one (by norm_num)
      (by norm_num),
    fun h => absurd h.2.1 (by simp [bxA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    fun _ => bx_evT S bxS0 bxA0 0 1 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg])⟩
  · show (optS cmCfg bxS0 bxA0).x = bpt 0
    rw [bx_optS0]; rfl
  · rw [bxEval_pt]; norm_num [bxA0, cmF, cmC]

theorem bx_popt0 : Popt cmCfg bxS0 bxA0 := by
  refine ⟨⟨⟨ptest_gen _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [bx_prelude0]; rfl
  · rw [bx_prelude0]; simp [bxS0, cmCfg]
  · rintro ⟨-, h, -⟩; cases h

def bxS1 : DState bxSig := contState (shrinkState cmCfg bxS0 bxA0) bxA0

/-- **Major 0: `REJECT_SHRINK/ARMIJO`**, box-conforming. -/
theorem bx_major0 (S : SubIn bxSig → SubOut bxSig → Prop) :
    MajorBox bxB cmCfg (bxO bxEval S) (.rejectShrink .armijo false) bxS0 (.cont bxS1) := by
  obtain ⟨hv, hrc, -⟩ := bx_vOut0
  have hfl : ¬ shrinkHitsFloor cmCfg.Δmin (optS cmCfg bxS0 bxA0).Δ := by
    rw [bx_optS0]
    rintro ⟨r, hr, hlt⟩
    have : r = 1 := (WithTop.coe_inj.mp hr).symm
    subst this; norm_num [cmCfg] at hlt
  have h := majorBox_x1 (B := bxB) (bx_ansOk0 S) bx_popt0 hv hfl
    (bx_conform cmCfg bxS0 bxA0 (by rw [bx_prelude0]; rfl) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one))
  rw [hrc] at h
  exact h

/-! Major 1 -/

theorem bx_S1 : bxS1.started = true ∧ bxS1.fs = none ∧
    bxS1.funnel = ⟨100, 100, true, true, false⟩ ∧ bxS1.iter = 1 ∧ bxS1.spentResto = 0 ∧
    bxS1.latch.intr = false ∧ bxS1.ev = bxVals 1 1 ∧ bxS1.resto = ⟨0, 0, false⟩ ∧
    bxS1.stepsAccepted = 0 ∧ bxS1.x = bpt 0 ∧ bxS1.Δ = ((1 / 2 : ℝ) : Radius) := by
  have h3 := bx_vOut0.2.2
  simp only [bxS1, contState, shrinkState, rejS, h3]
  rw [bx_optS0]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> try trivial
  show shrunk cmCfg.Δmax ((1 : ℝ) : Radius) = _
  rw [shrunk]; norm_num [WithTop.recTopCoe]

theorem bx_prelude1 : preludeState cmCfg bxS1 bxA1 = bxS1 :=
  prelude_id_gen _ _ bx_S1.1 bx_S1.2.1 rfl rfl

theorem bx_judge1 :
    judge cmCfg.K (optS cmCfg bxS1 bxA1).funnel
        (mainCtx (preludeState cmCfg bxS1 bxA1) (optS cmCfg bxS1 bxA1) bxA1) =
      (.acceptF, .none, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_gen (cfg := cmCfg) bxS1 bxA1 bx_prelude1 rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := bx_S1
  simp only [mainCtx, hF, hE, bx_prelude1, hfun, hev]
  simp [judge, bxA1, bxA0, bxVals, qsE, bxQsOpt, cmCfg, cmK]
  norm_num

theorem bx_ansOk1 (S : SubIn bxSig → SubOut bxSig → Prop) : AnsOk cmCfg (bxO bxEval S) bxS1 bxA1 := by
  refine ⟨fun _ => trivial, fun _ => bx_qp_ok S _ _ (1 / 2) 0 rfl rfl rfl le_rfl zero_le_one (by norm_num)
      (by norm_num),
    fun h => absurd h.2.1 (by simp [bxA1, bxA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    fun _ => bx_evT S bxS1 bxA1 0 (1 / 2) ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg])⟩
  · rw [(optS_fields_gen (cfg := cmCfg) bxS1 bxA1 bx_prelude1 rfl).2.2.2.2.2.2.2.2.2.2.2.1]
    exact bx_S1.2.2.2.2.2.2.2.2.2.1
  · rw [bxEval_pt]; norm_num [bxA1, cmF, cmC]

theorem bx_popt1 : Popt cmCfg bxS1 bxA1 := by
  obtain ⟨-, -, -, hi, hsp, hl, -⟩ := bx_S1
  refine ⟨⟨⟨ptest_gen _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [bx_prelude1]; exact hl
  · rw [bx_prelude1, hi, hsp]; norm_num [cmCfg]
  · rintro ⟨-, h, -⟩; cases h

/-- The committed point `x = 0 + ½`. -/
def bxX2 : Vec bxSig.n := (optS cmCfg bxS1 bxA1).x + bpt (1 / 2)

def bxS2 : DState bxSig :=
  commitState cmCfg (optS cmCfg bxS1 bxA1) bxA1 bxX2
    (if (vOut cmCfg bxS1 bxA1).socApplied then bxA1.socA.seed else (qsE bxA1).seed) false
    (qsE bxA1).regionLimited (vOut cmCfg bxS1 bxA1).ctx
    (decide ((vOut cmCfg bxS1 bxA1).v = .acceptH)) (vOut cmCfg bxS1 bxA1).F

/-- **Major 1: `ACCEPT/F·COMMIT`** (A1), box-conforming. -/
theorem bx_major1 (S : SubIn bxSig → SubOut bxSig → Prop) :
    MajorBox bxB cmCfg (bxO bxEval S) (.accept .f .commit) bxS1 (.cont bxS2) := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfg) (s := bxS1) (a := bxA1) rfl rfl
    (bx_notZero _ rfl) rfl
  rw [bx_judge1] at h1
  obtain ⟨-, -, hfs, hlat, -⟩ := optS_fields_gen (cfg := cmCfg) bxS1 bxA1 bx_prelude1 rfl
  have hC0 : ¬ C0 (optS cmCfg bxS1 bxA1) bxA1 := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, bx_S1.2.2.2.2.2.1, bxA1, bxA0] at h
    · simp [bxA1, bxA0] at h
  have hk : acceptKind cmCfg (optS cmCfg bxS1 bxA1) bxA1 (vOut cmCfg bxS1 bxA1) = .f := by
    have hfs' : ¬ ((optS cmCfg bxS1 bxA1).fs.isSome = true ∧ (vOut cmCfg bxS1 bxA1).rc = .none) :=
      fun h => by rw [hfs, bx_S1.2.1] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (bx_notZero _ rfl), ite_eq_right hfs', h1]
    rfl
  have h := majorBox_acc (B := bxB) (xC := bxX2) (bx_ansOk1 S) bx_popt1 (by rw [h1]; rfl)
    (by rw [hx]; rfl) hC0
    (bx_conform cmCfg bxS1 bxA1 (by rw [bx_prelude1]; exact bx_S1.2.2.2.2.2.2.2.2.2.1) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one))
  rw [hk] at h
  exact h

/-! Major 2 -/

theorem bx_S2 : bxS2.iter = 2 ∧ bxS2.latch.intr = false ∧ bxS2.spentResto = 0 ∧
    bxS2.resto = ⟨0, 0, false⟩ ∧ bxS2.stepsAccepted = 1 ∧ bxS2.started = true ∧
    bxS2.fs = none ∧ bxS2.ev = bxVals 0 (1 / 2) ∧ bxS2.x = bpt (1 / 2) := by
  obtain ⟨-, -, hfs, hlat, hx, hit, hsp, hres, hsa, hst, -⟩ :=
    optS_fields_gen (cfg := cmCfg) bxS1 bxA1 bx_prelude1 rfl
  obtain ⟨hst1, hfs1, -, hi1, hsp1, hl1, -, hr1, hsa1, hx1, -⟩ := bx_S1
  simp only [bxS2, commitState, hit, hsp, hres, hsa, hst, hfs, hlat, hi1, hsp1, hr1, hsa1, hst1,
    hfs1]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> try trivial
  show (optS cmCfg bxS1 bxA1).x + bpt (1 / 2) = bpt (1 / 2)
  rw [hx, hx1, bpt_add, zero_add]

theorem bx_prelude2 (a : Ans bxSig) (hp : a.polish = none) : preludeState cmCfg bxS2 a = bxS2 :=
  prelude_id_gen _ _ bx_S2.2.2.2.2.2.1 bx_S2.2.2.2.2.2.2.1 hp rfl

/-- The requester state at major 2. -/
def bxQ : DState bxSig := dispS cmCfg bxS2 bxA2

theorem bx_Q : bxQ.resto = ⟨0, 0, false⟩ ∧ bxQ.iter = 2 ∧ bxQ.spentResto = 0 ∧
    bxQ.stepsAccepted = 1 ∧ bxQ.ev = bxVals 0 (1 / 2) ∧ bxQ.x = bpt (1 / 2) := by
  obtain ⟨hi, -, hsp, hr, hsa, -, -, hev, hx⟩ := bx_S2
  simp only [bxQ, dispS, preDispS, bx_prelude2 bxA2 rfl, dispatchState, qpState, buildState,
    show bxA2.b2 = none from rfl]
  split_ifs <;> simp [hi, hsp, hr, hsa, hev, hx]

theorem bx_ansOkE (S : SubIn bxSig → SubOut bxSig → Prop) (s : DState bxSig) (a : Ans bxSig)
    (hq : a.qs = bxQsInf) (heg : a.eg = true) (hl : a.lad = ⟨false, false, none, bxQsInf⟩) :
    AnsOk cmCfg (bxO bxEval S) s a := by
  have hP : PastElastic a → False := by
    rintro (h | ⟨-, h⟩)
    · rw [heg] at h; cases h
    · rw [hl] at h; cases h
  refine ⟨fun _ => trivial, fun _ => ⟨(by rw [hq]; decide), fun _ => (by rw [hq]; rfl),
      fun h => (by rw [hq] at h; cases h), fun _ h => (by rw [hq] at h; cases h)⟩,
    fun _ => ?_, fun h => absurd h.1.2.1 hP, fun h => absurd h.2.1 hP,
    fun h => absurd h.1.1.2.1 hP⟩
  rw [hl]
  exact ⟨fun h => (by cases h), fun h => (by cases h), fun _ => rfl, fun h => (by cases h),
    fun _ h => (by cases h)⟩

theorem bx_pqp (s : DState bxSig) (a : Ans bxSig) (hpre : preludeState cmCfg s a = s)
    (hkf : a.kf = true) (hc : a.converged = false) (ht : a.token = false) (hlim : a.limit = none)
    (hqf : a.qf = true) (h1 : a.s1 = false) (h2 : a.s2 = false) (hl : s.latch.intr = false)
    (hit : s.iter + s.spentResto < cmCfg.maxIter) : Pqp cmCfg (preludeState cmCfg s a) a :=
  ⟨ptest_gen _ _ hkf hc (by rw [hpre]; exact hl) ht hlim (by rw [hpre]; exact hit), hqf, h1, h2⟩

theorem bx_noE1 (s : DState bxSig) (a : Ans bxSig) (hw : a.qs.walkOwns = false) :
    ∀ r, ¬ E1g cmCfg (dispS cmCfg s a) a r := fun _ h => by
  have := h.2.2.1; rw [hw] at this; cases this

theorem bx_noFF (a : Ans bxSig) (hq : a.qs = bxQsInf) :
    ¬ (FF cmCfg a.qs a.within ∧ a.qs.fallback = false) := by
  rintro ⟨⟨-, h, -⟩, -⟩
  rw [hq] at h
  rcases h with h | h <;> cases h

theorem bx_subOk : bxSubOk (subIn cmCfg bxQ none false) bxSub := by
  intro x hx
  simp only [bxSub, Option.some.injEq] at hx
  subst hx
  refine ⟨?_, ?_, bpt_inBox le_rfl (by norm_num) (by norm_num)⟩ <;>
    simp [bxSub, bxEval_pt, bxVals, cmF, cmC] <;> norm_num [rv]

theorem bx_resumeGate : ResumeGate cmCfg bxQ.ev.h bxSub := by
  have hev := bx_Q.2.2.2.2.1
  refine ⟨rfl, rfl, rfl, Or.inr ⟨by norm_num [cmCfg], ?_, ⟨0, rfl, ?_⟩,
    ⟨1 / 4, 1 / 2, rv_fin _, by rw [hev]; exact rv_fin _, by norm_num [cmCfg]⟩,
    Or.inr (Or.inl rfl)⟩⟩
  · rintro ⟨r, hr, hle⟩
    simp only [bxSub, rv, Rd.val.injEq] at hr
    subst hr
    have := EReal.coe_le_coe_iff.mp hle
    norm_num [cmCfg] at this
  · exact EReal.coe_le_coe_iff.mpr (by norm_num [cmCfg])

theorem bx_notRefused {q : DState bxSig} (hadm : admissible cmCfg q) (hB : q.iter + 1 + q.spentResto < cmCfg.maxIter) :
    ¬ RefuseEntry cmCfg q false ∧ ¬ RefuseBudget cmCfg q :=
  ⟨by rintro ⟨-, h | h⟩; · cases h
      · exact h hadm, fun h => absurd h (Nat.not_le.mpr hB)⟩

theorem bx_resto : restoStep cmCfg bxQ bxSub bxSub =
    .resumed (resumeState cmCfg (admitState bxQ false bxSub) bxSub (bpt (3 / 4))) := by
  obtain ⟨hr, hi, hsp, -⟩ := bx_Q
  obtain ⟨hE, hB⟩ := bx_notRefused (q := bxQ) (by refine ⟨?_, Or.inl ?_⟩ <;> simp [hr, cmCfg])
    (by rw [hi, hsp]; norm_num [cmCfg])
  have h3 : ¬ (bxSub.kktFin = true ∧ bxSub.r3 = true) := by simp [bxSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [show bxSub.xr = some (bpt (3 / 4)) from rfl]
  rw [ite_eq_right h3, ite_eq_left bx_resumeGate]

def bxS3 : DState bxSig :=
  contState (resumeState cmCfg (admitState bxQ false bxSub) bxSub (bpt (3 / 4))) bxA2

theorem bx_conform2 : BoxConform bxB cmCfg bxS2 bxA2 :=
  bx_conform cmCfg bxS2 bxA2 (by rw [bx_prelude2 _ rfl]; exact bx_S2.2.2.2.2.2.2.2.2) rfl rfl
    (bpt_inBox le_rfl le_rfl zero_le_one)

theorem bx_pqp2 : Pqp cmCfg (preludeState cmCfg bxS2 bxA2) bxA2 := by
  obtain ⟨hi, hl, hsp, -⟩ := bx_S2
  exact bx_pqp _ _ (bx_prelude2 _ rfl) rfl rfl rfl rfl rfl rfl rfl hl
    (by rw [hi, hsp]; norm_num [cmCfg])

/-- **Major 2: `LADDER_RESTORATION/RESUMED`** (E2), box-conforming, at `x_r = ¾`. -/
theorem bx_major2 : MajorBox bxB cmCfg bxOm (.ladderRestoration .resumed false) bxS2 (.cont bxS3) :=
  bx_e2 (bx_ansOkE _ _ _ rfl rfl rfl) bx_pqp2 rfl rfl rfl (bx_noE1 _ _ rfl) (bx_noFF _ rfl)
    bx_subOk rfl bx_resto bx_conform2

/-! Major 3 -/

theorem bx_S3 : bxS3.started = true ∧ bxS3.fs = none ∧ bxS3.iter = 3 ∧ bxS3.spentResto = 3 ∧
    bxS3.latch.intr = false ∧ bxS3.ev = bxVals (1 / 4) (1 / 4) ∧ bxS3.x = bpt (3 / 4) ∧
    bxS3.funnel = ⟨401 / 8, 401 / 8, false, true, false⟩ ∧ bxS3.resto = ⟨1, 1, true⟩ ∧
    bxS3.stepsAccepted = 1 := by
  obtain ⟨hr, hi, hsp, hsa, -⟩ := bx_Q
  have hF : bxQ.funnel = ⟨100, 100, true, true, false⟩ ∧ bxQ.started = true := by
    obtain ⟨-, -, -, -, -, hst, hfs, -⟩ := bx_S2
    have hf2 : bxS2.funnel = ⟨100, 100, true, true, false⟩ := by
      show (vOut cmCfg bxS1 bxA1).F = _
      rw [(vOut_plain (cfg := cmCfg) (s := bxS1) (a := bxA1) rfl rfl (bx_notZero _ rfl) rfl).2.2.1,
        bx_judge1]
    simp only [bxQ, dispS, preDispS, bx_prelude2 bxA2 rfl, dispatchState, qpState, buildState,
      show bxA2.b2 = none from rfl]
    split_ifs <;> exact ⟨hf2, hst⟩
  simp only [bxS3, contState, resumeState, admitState, hr, hi, hsp, hsa, hF.1]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  all_goals first
    | trivial
    | (simp [FunnelSt.admit, FunnelSt.resume, cmCfg, cmK, bxSub, Rd.toR]; norm_num)

theorem bx_prelude3 (a : Ans bxSig) (hp : a.polish = none) : preludeState cmCfg bxS3 a = bxS3 :=
  prelude_id_gen _ _ bx_S3.1 bx_S3.2.1 hp rfl

/-- Major 3's answers (as `cmA3`), built at `x = ¾`: the step `p = 1/10`, `pred = 1/100`. -/
def bxA3 : Ans bxSig :=
  { bxA0 with qs := { bxQsOpt (1 / 10) with pred := rv (1 / 100) },
              evT := bxVals (49 / 100) (3 / 20), evC := bxVals (49 / 100) (3 / 20),
              qctx := (3 / 4 : ℝ) }

theorem bx_judge3 :
    (judge cmCfg.K (optS cmCfg bxS3 bxA3).funnel
        (mainCtx (preludeState cmCfg bxS3 bxA3) (optS cmCfg bxS3 bxA3) bxA3)).1 = .acceptH := by
  obtain ⟨hF, hE, -⟩ := optS_fields_gen (cfg := cmCfg) bxS3 bxA3 (bx_prelude3 _ rfl) rfl
  obtain ⟨-, -, -, -, -, hev, -, hfun, -⟩ := bx_S3
  simp only [mainCtx, hF, hE, bx_prelude3 bxA3 rfl, hfun, hev]
  simp [judge, bxA3, bxA0, bxVals, qsE, bxQsOpt, cmCfg, cmK]
  norm_num

def bxX4 : Vec bxSig.n := (optS cmCfg bxS3 bxA3).x + bpt (1 / 10)

def bxS4 : DState bxSig :=
  commitState cmCfg (optS cmCfg bxS3 bxA3) bxA3 bxX4
    (if (vOut cmCfg bxS3 bxA3).socApplied then bxA3.socA.seed else (qsE bxA3).seed) false
    (qsE bxA3).regionLimited (vOut cmCfg bxS3 bxA3).ctx
    (decide ((vOut cmCfg bxS3 bxA3).v = .acceptH)) (vOut cmCfg bxS3 bxA3).F

/-- **Major 3: `ACCEPT/H·COMMIT`** (A2), box-conforming. -/
theorem bx_major3 (S : SubIn bxSig → SubOut bxSig → Prop) :
    MajorBox bxB cmCfg (bxO bxEval S) (.accept .h .commit) bxS3 (.cont bxS4) := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfg) (s := bxS3) (a := bxA3) rfl rfl
    (bx_notZero _ rfl) rfl
  rw [bx_judge3] at h1
  obtain ⟨-, -, hfs, hlat, hdx, -⟩ := optS_fields_gen (cfg := cmCfg) bxS3 bxA3 (bx_prelude3 _ rfl) rfl
  obtain ⟨hst, hfs3, hi, hsp, hl, -, hx3, -⟩ := bx_S3
  have hok : AnsOk cmCfg (bxO bxEval S) bxS3 bxA3 := by
    refine ⟨fun _ => trivial, fun _ => bx_qp_ok S _ _ (1 / 10) (3 / 4) rfl rfl rfl (by norm_num)
        (by norm_num) (by norm_num) (by norm_num),
      fun h => absurd h.2.1 (by simp [bxA3, bxA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
      fun _ => bx_evT S bxS3 bxA3 (3 / 4) (1 / 10) ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfg])⟩
    · show (optS cmCfg bxS3 bxA3).x = _
      rw [hdx, hx3]
    · rw [bxEval_pt]; norm_num [bxA3, cmF, cmC]
  have hP : Popt cmCfg bxS3 bxA3 := by
    refine ⟨⟨⟨ptest_gen _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
    · rw [bx_prelude3 _ rfl]; exact hl
    · rw [bx_prelude3 _ rfl, hi, hsp]; norm_num [cmCfg]
    · rintro ⟨-, h, -⟩; cases h
  have hC0 : ¬ C0 (optS cmCfg bxS3 bxA3) bxA3 := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, hl, bxA3, bxA0] at h
    · simp [bxA3, bxA0] at h
  have hk : acceptKind cmCfg (optS cmCfg bxS3 bxA3) bxA3 (vOut cmCfg bxS3 bxA3) = .h := by
    have hfs' : ¬ ((optS cmCfg bxS3 bxA3).fs.isSome = true ∧ (vOut cmCfg bxS3 bxA3).rc = .none) :=
      fun h => by rw [hfs, hfs3] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (bx_notZero _ rfl), ite_eq_right hfs', h1]
    rfl
  have h := majorBox_acc (B := bxB) (xC := bxX4) hok hP (by rw [h1]; rfl) (by rw [hx]; rfl) hC0
    (bx_conform cmCfg bxS3 bxA3 (by rw [bx_prelude3 _ rfl]; exact hx3) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one))
  rw [hk] at h
  exact h

/-! Major 4 -/

theorem bx_S4 : bxS4.started = true ∧ bxS4.fs = none ∧ bxS4.iter = 4 ∧ bxS4.spentResto = 3 ∧
    bxS4.latch.intr = false ∧ bxS4.ev = bxVals (49 / 100) (3 / 20) ∧ bxS4.resto = ⟨1, 1, true⟩ ∧
    bxS4.stepsAccepted = 2 ∧ bxS4.x = bpt (17 / 20) := by
  obtain ⟨-, -, hfs, hlat, hx, hit, hsp, hres, hsa, hst, -⟩ :=
    optS_fields_gen (cfg := cmCfg) bxS3 bxA3 (bx_prelude3 _ rfl) rfl
  obtain ⟨hst3, hfs3, hi3, hsp3, hl3, -, hx3, -, hr3, hsa3⟩ := bx_S3
  simp only [bxS4, commitState, hit, hsp, hres, hsa, hst, hfs, hlat, hi3, hsp3, hr3, hsa3, hst3,
    hfs3]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> try trivial
  show (optS cmCfg bxS3 bxA3).x + bpt (1 / 10) = bpt (17 / 20)
  rw [hx, hx3, bpt_add]; norm_num

/-- Major 4's answers: as major 2's, built at `x = 17/20`. -/
def bxA4 : Ans bxSig := { bxA2 with qctx := (17 / 20 : ℝ) }

theorem bx_prelude4 : preludeState cmCfg bxS4 bxA4 = bxS4 :=
  prelude_id_gen _ _ bx_S4.1 bx_S4.2.1 rfl rfl

def bxQ4 : DState bxSig := dispS cmCfg bxS4 bxA4

theorem bx_Q4 : bxQ4.resto = ⟨1, 1, true⟩ ∧ bxQ4.iter = 4 ∧ bxQ4.spentResto = 3 ∧
    bxQ4.stepsAccepted = 2 ∧ bxQ4.ev = bxVals (49 / 100) (3 / 20) := by
  obtain ⟨-, -, hi, hsp, -, hev, hr, hsa, -⟩ := bx_S4
  simp only [bxQ4, dispS, preDispS, bx_prelude4, dispatchState, qpState, buildState,
    show bxA4.b2 = none from rfl]
  split_ifs <;> simp [hi, hsp, hr, hsa, hev]

/-- The sub-solve's answer at major 4 (as `cmSub4`): `x_r = 19/20`. -/
def bxSub4 : SubOut bxSig :=
  { bxSub with xr := some (bpt (19 / 20)), evr := bxVals (81 / 100) (1 / 20),
               feasR := rv (1 / 20), hR := rv (1 / 20) }

theorem bx_subOk4 : bxSubOk (subIn cmCfg bxQ4 none false) bxSub4 := by
  intro x hx
  simp only [bxSub4, Option.some.injEq] at hx
  subst hx
  refine ⟨?_, ?_, bpt_inBox le_rfl (by norm_num) (by norm_num)⟩ <;>
    simp [bxSub4, bxEval_pt, bxVals, cmF, cmC] <;> norm_num [rv]

theorem bx_resumeGate4 : ResumeGate cmCfg bxQ4.ev.h bxSub4 := by
  have hev := bx_Q4.2.2.2.2
  refine ⟨rfl, rfl, rfl, Or.inr ⟨by norm_num [cmCfg], ?_, ⟨0, rfl, ?_⟩,
    ⟨1 / 20, 3 / 20, rv_fin _, by rw [hev]; exact rv_fin _, by norm_num [cmCfg]⟩,
    Or.inr (Or.inl rfl)⟩⟩
  · rintro ⟨r, hr, hle⟩
    simp only [bxSub4, rv, Rd.val.injEq] at hr
    subst hr
    have := EReal.coe_le_coe_iff.mp hle
    norm_num [cmCfg] at this
  · exact EReal.coe_le_coe_iff.mpr (by norm_num [cmCfg])

theorem bx_resto4 : restoStep cmCfg bxQ4 bxSub4 bxSub4 =
    .resumed (resumeState cmCfg (admitState bxQ4 false bxSub4) bxSub4 (bpt (19 / 20))) := by
  obtain ⟨hr, hi, hsp, hsa, -⟩ := bx_Q4
  obtain ⟨hE, hB⟩ := bx_notRefused (q := bxQ4)
    (by
      show SqpRestorationGuards.EntryAdmissible bxQ4.resto.entries 10 bxQ4.stepsAccepted
        bxQ4.resto.accAtResume
      rw [hr, hsa]
      exact ⟨by norm_num, Or.inr (by norm_num)⟩)
    (by rw [hi, hsp]; norm_num [cmCfg])
  have h3 : ¬ (bxSub4.kktFin = true ∧ bxSub4.r3 = true) := by simp [bxSub4, bxSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [show bxSub4.xr = some (bpt (19 / 20)) from rfl]
  rw [ite_eq_right h3, ite_eq_left bx_resumeGate4]

def bxS5 : DState bxSig :=
  contState (resumeState cmCfg (admitState bxQ4 false bxSub4) bxSub4 (bpt (19 / 20))) bxA4

/-- **Major 4: `LADDER_RESTORATION/RESUMED`** (E2), box-conforming, at `x_r = 19/20`. -/
theorem bx_major4 : MajorBox bxB cmCfg bxOm (.ladderRestoration .resumed false) bxS4 (.cont bxS5) := by
  obtain ⟨-, -, hi, hsp, hl, -⟩ := bx_S4
  exact bx_e2 (bx_ansOkE _ _ _ rfl rfl rfl)
    (bx_pqp _ _ bx_prelude4 rfl rfl rfl rfl rfl rfl rfl hl (by rw [hi, hsp]; norm_num [cmCfg]))
    rfl rfl rfl (bx_noE1 _ _ rfl) (bx_noFF _ rfl) bx_subOk4 rfl bx_resto4
    (bx_conform cmCfg bxS4 bxA4 (by rw [bx_prelude4]; exact bx_S4.2.2.2.2.2.2.2.2) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one))

/-! ## 5. The run, and the P3a theorems applied -/

def bxSeq5 : ℕ → DState bxSig
  | 0 => bxS0
  | 1 => bxS1
  | 2 => bxS2
  | 3 => bxS3
  | 4 => bxS4
  | _ => bxS5

def bxLeaf5 : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | 1 => .accept .f .commit
  | 2 => .ladderRestoration .resumed false
  | 3 => .accept .h .commit
  | _ => .ladderRestoration .resumed false

theorem bx_run5 : ∀ k < 5, MajorBox bxB cmCfg bxOm (bxLeaf5 k) (bxSeq5 k) (.cont (bxSeq5 (k + 1))) := by
  intro k hk
  interval_cases k
  exacts [bx_major0 _, bx_major1 _, bx_major2, bx_major3 _, bx_major4]

theorem bx_init : Init cmCfg bxS0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem bx_reach_k : ∀ k ≤ 5, ReachBox bxB cmCfg bxOm bxS0 (bxSeq5 k) := by
  intro k hk
  induction k with
  | zero => exact Relation.ReflTransGen.refl
  | succ n ih => exact (ih (by omega)).tail ⟨_, bx_run5 n (by omega)⟩

theorem bx_reach : ReachBox bxB cmCfg bxOm bxS0 bxS5 := bx_reach_k 5 le_rfl

/-- **Non-vacuity of `box_reach_boxTol`, `box_init` and `box_run_prefix`** on the five-major run,
at the relative rows' positive tolerance (RESTATED 2026-12-17): every state of the run is in the
`εW`-box, and `runTol cmCfg εW 1 = εW` (`boxTol cmCfg = 0`, the scale bound `S = 1`). -/
theorem p3_box_run : BoxInv bxB (runTol cmCfg εW 1) bxS5 ∧ BoxInv bxB εW bxS0 ∧
    ∀ k ≤ 5, BoxInv bxB εW (bxSeq5 k) := by
  have hx : InBoxε bxB εW bxS0.x := bpt_inBox εW_pos.le le_rfl zero_le_one
  refine ⟨box_reach_boxTol (by norm_num [cmCfg]) bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le)
      (by rw [bx_runTol]; exact bx_rs19) bx_init (by rw [bx_runTol]; exact hx) bx_reach,
    box_init bx_init hx, ?_⟩
  exact box_run_prefix εW_pos.le bx_boxTol_le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le)
    (mul_one εW).le bx_rs19 bxSeq5 5 (fun k hk => ⟨_, bx_run5 k hk⟩) (box_init bx_init hx)

theorem bx_inv (k : ℕ) (hk : k ≤ 5) : BoxInv bxB εW (bxSeq5 k) := p3_box_run.2.2 k hk

/-- **Non-vacuity of the commit-site theorems** (RESTATED 2026-12-17, at `εW`): `accept_inBox` at
the f-accept (major 1) and the h-accept (major 3), within `εW · 1` of the box; `resume_inBox` at
both resumes (majors 2 and 4), `box_step` at the X1 (major 0), `build_inv` at major 0's build,
`MajorBox.major` (QP-14). -/
theorem p3_commit_sites :
    InBoxε bxB (εW * 1) bxS2.x ∧ InBoxε bxB (εW * 1) bxS4.x ∧ InBoxε bxB εW bxS3.x ∧
      InBoxε bxB εW bxS5.x ∧ BoxInv bxB εW bxS1 ∧
      BoxInv bxB εW (buildState (preludeState cmCfg bxS0 bxA0) bxA0) ∧
      Major cmCfg bxOm (.rejectShrink .armijo false) bxS0 (.cont bxS1) :=
  ⟨accept_inBox (bx_qpBox bxEval bxSubOk εW_pos.le) (bx_major1 _),
    accept_inBox (bx_qpBox bxEval bxSubOk εW_pos.le) (bx_major3 _),
    resume_inBox εW_pos.le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le) (mul_one εW).le bx_rs19
      (bx_inv 2 (by norm_num)) bx_major2 rfl,
    resume_inBox εW_pos.le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le) (mul_one εW).le bx_rs19
      (bx_inv 4 (by norm_num)) bx_major4 rfl,
    box_step εW_pos.le bx_boxTol_le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le) (mul_one εW).le
      bx_rs19 (bx_inv 0 (by norm_num)) (bx_major0 _),
    build_inv εW_pos.le bx_clamp (bx_conform cmCfg bxS0 bxA0 (by rw [bx_prelude0]; rfl) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one)) (bx_inv 0 (by norm_num)),
    MajorBox.major (bx_qp14 _ _) (bx_major0 _)⟩

/-- **Non-vacuity of `hFull_le_reach`** at the end of the run (the box `[0, 1]`, `ε = εW`;
RESTATED 2026-12-17). `hval` is the free real that cancels. -/
theorem p3_hFull (hval : ℝ) :
    hval ≤ hval + ∑ j, SqpBoxInvariance.boxViol1 ((fun _ => 0) j) ((fun _ => 1) j) (bxS5.x j) ∧
      hval + ∑ j, SqpBoxInvariance.boxViol1 ((fun _ => 0) j) ((fun _ => 1) j) (bxS5.x j) ≤
        hval + bxSig.n * εW :=
  hFull_le_reach (O := bxOm) εW_pos.le bx_boxTol_le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le)
    (mul_one εW).le bx_rs19 bx_init (bpt_inBox εW_pos.le le_rfl zero_le_one) bx_reach (fun _ => 0)
    (fun _ => 1) (fun _ => rfl) (fun _ => rfl) hval

/-- **Non-vacuity of `box_reach_exact` and `accept_inBox_exact`** (new, 2026-12-17): the family's
engines are exact (`bx_exact`, the named hypothesis `EngineExactBox` holds of it by construction),
so with the failure step off every state of the run is in the EXACT box, and so are the two accept
commits. -/
theorem p3_exact : (∀ k ≤ 5, BoxInv bxB 0 (bxSeq5 k)) ∧ InBoxε bxB 0 bxS2.x ∧
    InBoxε bxB 0 bxS4.x :=
  ⟨fun k hk => box_reach_exact le_rfl (le_of_eq bx_boxTol) bx_clamp (bx_exact bxEval bxSubOk)
      (bx_qp15 bxEval bxSubOk) bx_rs19_exact bx_init (bpt_inBox le_rfl le_rfl zero_le_one)
      (bx_reach_k k hk),
    accept_inBox_exact (bx_exact bxEval bxSubOk) (bx_qp15 bxEval bxSubOk) (bx_major1 _),
    accept_inBox_exact (bx_exact bxEval bxSubOk) (bx_qp15 bxEval bxSubOk) (bx_major3 _)⟩

/-- **Non-vacuity of the engine-tolerance arithmetic** (new, 2026-12-17): `epsQP` at the shipped
defaults is `10⁻⁷`; the face refinement's absolute gate is within it; the walk's window and the
effective box's reading imply the step box's (a step `v = -1.0000001` against the effective lower
end `-1`, the step-box lower end `-2`). -/
theorem p3_tol : epsQP (1 / 10 ^ 9) (1 / 10 ^ 6) = 1 / 10 ^ 7 ∧
    (1 / 10 ^ 9 : ℝ) ≤ epsQP (1 / 10 ^ 9) (1 / 10 ^ 6) ∧
    (max (-2 : ℝ) (min (max 0 (-2)) 3 - 1) = -2 ∨ max (-2 : ℝ) (min (max 0 (-2)) 3 - 1) ≤ 0) ∧
    (-2 : ℝ) - 1 / 10 ^ 7 * max 1 (max |(-2 : ℝ)| 1) ≤ -1 - 1 / 10 ^ 7 :=
  ⟨epsQP_default, qpFeasTol_le_epsQP (by norm_num), window_lower (lo := -2) (up := 3) (w := 1) (by norm_num) zero_le_one,
    rel_lower_of_tighter (le := -1) (by norm_num) (by norm_num) (Or.inr (by norm_num))
      (by norm_num [abs_of_neg])⟩

theorem bx_inv0 (k : ℕ) (hk : k ≤ 5) : BoxInv bxB 0 (bxSeq5 k) := p3_exact.1 k hk

/-- **Non-vacuity of the box arithmetic**: `step_lands` (major 1's step from its build point),
`inBoxε_mono`, `boxTol_nonneg`, `boxViol1_le_of_inBox`. -/
theorem p3_arith : InBoxε bxB 0 (bpt 0 + bpt (1 / 2)) ∧ InBoxε bxB (1 / 1000) (bpt 1) ∧
    0 ≤ boxTol cfgF ∧ SqpBoxInvariance.boxViol1 0 1 (1 + 1 / 2000) ≤ 1 / 1000 :=
  ⟨step_lands (bx_build 0) (bx_inStep.mpr fun _ => ⟨by simp only [bpt]; norm_num,
      by simp only [bpt]; norm_num⟩),
    inBoxε_mono (by norm_num) (bpt_inBox le_rfl zero_le_one le_rfl),
    boxTol_nonneg (by norm_num [cfgF, cmCfg]),
    boxViol1_le_of_inBox zero_le_one (by norm_num) ⟨by norm_num, by norm_num⟩⟩

/-! ## 6. A rollback and a terminal major -/

theorem bx_rb : ∃ r, bxS2.rollback = some r ∧ r.x = bpt 0 ∧ r.Δ = ((1 / 2 : ℝ) : Radius) := by
  obtain ⟨-, -, -, -, hx, -, -, -, -, -, hΔ, -⟩ :=
    optS_fields_gen (cfg := cmCfg) bxS1 bxA1 bx_prelude1 rfl
  refine ⟨_, rfl, ?_, ?_⟩
  · show (optS cmCfg bxS1 bxA1).x = _
    rw [hx]; exact bx_S1.2.2.2.2.2.2.2.2.2.1
  · show (optS cmCfg bxS1 bxA1).Δ = _
    rw [hΔ]; exact bx_S1.2.2.2.2.2.2.2.2.2.2

/-- The rollback answers at `bxS2`: a non-finite KKT measurement (RECORDED; DEGENERATE: this
smooth problem at `x = ½` would not produce it, as `cm_majorRb`). -/
def bxArb : Ans bxSig := { bxA0 with kf := false, qctx := (1 / 2 : ℝ) }

/-- **Non-vacuity of `rollback_inBox`**: `ROLLBACK/MEASURE` from `bxS2` restores the committed
snapshot `x = 0`, in the box. -/
theorem p3_rollback : ∃ s', MajorBox bxB cmCfg bxOm (.rollback .measure) bxS2 (.cont s') ∧
    InBoxε bxB 0 s'.x := by
  obtain ⟨r, hr, -, hΔ⟩ := bx_rb
  have hfl : ¬ shrinkHitsFloor cmCfg.Δmin r.Δ := by
    rw [hΔ]
    rintro ⟨q, hq, hlt⟩
    have : q = 1 / 2 := (WithTop.coe_inj.mp hq).symm
    subst this; norm_num [cmCfg] at hlt
  have hb := majorBox_n1 (O := bxOm) (a := bxArb) rfl hr bx_S2.2.2.2.2.2.2.1 hfl
    (bx_conform cmCfg bxS2 bxArb (by rw [bx_prelude2 _ rfl]; exact bx_S2.2.2.2.2.2.2.2.2) rfl rfl
      (bpt_inBox le_rfl le_rfl zero_le_one))
  exact ⟨_, hb, rollback_inBox (bx_inv0 2 (by norm_num)) hb⟩

theorem bx_S5 : bxS5.started = true ∧ bxS5.fs = none ∧ bxS5.latch.intr = false ∧
    bxS5.x = bpt (19 / 20) := ⟨rfl, rfl, rfl, rfl⟩

/-- The terminal answers at `bxS5`: the time limit (an environment reading, GENUINE). -/
def bxAT : Ans bxSig := { bxA0 with limit := some .time, qctx := (19 / 20 : ℝ) }

/-- **Non-vacuity of `box_term`**: `FINISH_TEST/LIMIT/TIME` at the end of the run; the state the
arm reads is in the `εW`-box (RESTATED 2026-12-17, at `εW`). -/
theorem p3_term : ∃ s', MajorBox bxB cmCfg bxOm (.finishTest (.limit .time false)) bxS5
    (.term .current s') ∧ InBoxε bxB εW s'.x := by
  have hpre : preludeState cmCfg bxS5 bxAT = bxS5 := prelude_id_gen _ _ rfl rfl rfl rfl
  have hb := majorBox_t24 (B := bxB) (O := bxOm) (a := bxAT) (s := bxS5) (cfg := cmCfg) rfl rfl
    rfl rfl (by rw [hpre]; rintro ⟨-, h | h⟩ <;> cases h)
    (bx_conform cmCfg bxS5 bxAT (by rw [hpre]; rfl) rfl rfl (bpt_inBox le_rfl le_rfl zero_le_one))
  exact ⟨_, hb, box_term εW_pos.le bx_clamp (bx_qpBox bxEval bxSubOk εW_pos.le) (mul_one εW).le
    bx_rs19 (bx_inv 5 le_rfl) hb⟩

end

end SqpDriver

end GlobalizationProofs
