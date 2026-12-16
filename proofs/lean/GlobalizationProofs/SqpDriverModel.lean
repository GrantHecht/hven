import GlobalizationProofs.SqpDriverInvariants

/-!
# The SQP driver transition model, P1 long push: the rule-5 consistency model (pin ef0cc6796)

Status: **P1 long push. UNREVIEWED** (PROCESS rule 2). Code pin `ef0cc6796` (tag `v0.2.0`).
Lead condition 4 / PROCESS rule 5.

A concrete solve on which every hypothesis of the P1 statements holds BY CONSTRUCTION, with a
three-major run at `h > 0` that rejects and shrinks, commits, and resumes from restoration:

| major | state | leaf | what happens |
|---|---|---|---|
| 0 | `cmS0` (`Init`, `h = 1`) | `REJECT_SHRINK/ARMIJO` (X1) | the first-major seed `reset(1)` gives `τ = 100`; the trial (`f 1 → 2`, `h 1 → ½`, `pred = 1`) passes the ceiling and switching and fails Armijo; X1 writes `Δ := shrunk(1) = ½` |
| 1 | `cmS1` (`h = 1`) | `ACCEPT/F·COMMIT` (A1) | the trial (`f 1 → 0`, `h 1 → ½`, `pred = 1`) is an f-type acceptance; C1 commits (`h = ½` at the refreshed bundle) |
| 2 | `cmS2` (`h = ½`) | `LADDER_RESTORATION/RESUMED` (E2) | the elastic route with an unusable ladder and no rung requests restoration; admitted (entries 0 < 10, budget left), the sub-solve returns a feasible point, RS-7 resumes (`h = ¼`) |

Witnessed hypotheses (each a theorem below, proved, nothing assumed): `Cfg.Valid` and
`Δmax < ⊤` (`cm_valid`, `cm_Δmax`); `Oracles.Contract`, which includes QP-14 (`cm_contract`);
`Init`, which states `funnel.full = false` since correction 8 (A) (`cm_init`; `cm_full` is that
conjunct alone); per major `AnsOk` and the
`Major` instance (`cm_major0/1/2`), with `Resto` admitted by the `Sub` oracle at the request;
`Reach` (`cm_reach`); `h > 0` at every state (`cm_h_pos`); the restoration book admissible at
the request (`cm_admissible`). Non-vacuity of the P1 theorems is shown by applying them:
`cm_graph` (`runMajor_complete` on the three majors), `cm_mirror` (`mirror_reach`).

The oracles are the WEAKEST relations satisfying `Oracles.Contract` (QP-1, EL-4, EL-6, SOC-4,
EV-2, QP-14) and nothing else: `Sub`, `build` and `eqb` admit everything. The model is small
(`n = 1`, no constraint rows, every opaque carrier `Unit`) but NOT degenerate in what it
exercises: `h > 0` throughout, a genuine Armijo rejection with a radius shrink, a judged
f-type commit, and an admitted restoration that resumes. Shipped funnel constants (FH:90-152); radius `Δmin = 1/100`, `Δinit = 1`,
`Δmax = 10` (not the shipped defaults; validated by `Cfg.Valid`).

**NOT exercised** (rule 5):
* Labels never hit: `ROLLBACK` (N1, N2), `NONFINITE_ITERATE`, `STOP` (all four sites),
  `FINISH_TEST`, `HF_CERT`, `NONFINITE_SUBPROBLEM`, `LADDER_RUNG`, `LADDER_FEASIBLE_EXIT`,
  `CURVATURE_SWITCH`, `FAILURE_STEP`, `FLOOR_EXIT_ROUTED`, `FEASIBLE_FAILURE_EXIT`,
  `ROUTED_RESTORATION`, `ROUTED_RUNG`, `FAILURE_EXIT`, `EQB_HANDOFF_ZERO`, `FLOOR_EXIT_REJECT`,
  `FLOOR_RESTORATION`, `RESTORE_VERDICT`. Constructors hit: 3 of 26 (`rejectShrink`, `accept`,
  `ladderRestoration`); the other 23 are not.
* Sub-labels and verdicts never hit: `acceptH` (no width update: `vOut_width` holds in its first
  disjunct only), the reject causes other than `armijo`, `restore`, the `·STOPPED` suffix (C0),
  the accept kinds other than `f`, restoration `refused` and `exited`, `/SEEDED`.
* Regimes never hit: the radius floor (`Δ` stays ≥ 1/2 ≫ `Δmin`), `Δ = +∞`, a failed QP
  (`P_fail`), the SOC, the slack reset, the elastic override, the zero step, the full-step mode
  and the watchdog (`fs = none` throughout), a warm start, the R3 all-rows continuation, a
  restoration refusal, the sub-driver role, the polish and B2, any non-finite reading (NaN),
  the stop latch, the limit flags. (Exception unwinding is out of the model's scope altogether,
  `SqpDriver.lean` "Exclusions".) No theorem here evaluates the commit's
  growth test. The restoration sub-solve is the oracle (depth-1 recursion HELD).
* Not witnessed: the P2 statements (not yet proved). In particular the conditional P2 theorem
  `se1_request_or_floorExit` takes `hroute` as a hypothesis, which is EMPIRICAL and
  ORACLE-DEPENDENT (the EL NOT-promised list); this model neither witnesses nor uses it.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

/-! ## 1. The model -/

/-- A finite reading. -/
def rv (x : ℝ) : Rd := .val (x : EReal)

@[simp] theorem rv_fin (x : ℝ) : (rv x).fin = some x := by
  simp [rv, Rd.fin, EReal.coe_ne_top, EReal.coe_ne_bot]

/-- One primal variable, no constraint rows, every opaque carrier `Unit`. -/
def cmSig : Sig where
  n := 1
  me := 0
  mi := 0
  Bundle := Unit
  QpCtx := Unit
  Eqb := Unit
  Seed := Unit
  FP := Unit
  Best := Unit
  clamp := id

/-- The shipped funnel constants (FH:90-152). -/
def cmK : FunnelK := ⟨100, 5 / 4, 999 / 1000, 1 / 10000, 99 / 100, 1 / 2, 1 / 1000000, 4⟩

/-- The configuration: main driver, every experimental flag off, `ratio` growth. -/
def cmCfg : Cfg where
  role := .main
  Δmin := 1 / 100
  Δinit := ((1 : ℝ) : Radius)
  Δmax := ((10 : ℝ) : Radius)
  feasTol := 1 / 1000
  optTol := 1 / 1000000
  qpFeasTol := 1 / 1000000000
  maxEntries := 10
  maxFail := 5
  maxIter := 100
  maxEsc := 1
  rrr := 0
  qpFailureStep := false
  soc := false
  slackReset := false
  elasticSeed := false
  warmIngest := false
  warmFullStep := false
  stopPhase := false
  warmWidth := none
  growth := .ratio
  machEps := 1 / 1000000
  K := cmK

/-- The weakest oracles satisfying `Oracles.Contract`. -/
def cmO : Oracles cmSig where
  qp _ q := q.status ≠ .inexact ∧ (q.p = none → q.pred.fin = none)
  lad _ _ r := (r.usable = true → r.proj.status = .optimal) ∧
    (r.weightExh = true → r.proj.status = .optimal) ∧ (r.proj.p = none → r.proj.pred.fin = none)
  soc _ a := a.status ≠ .inexact
  sub _ _ := True
  ev _ _ v := v.finite = false → v.f = .nan
  build _ _ _ := True
  eqb _ _ _ := True

/-- A finite evaluation. -/
def cmVals (f h : ℝ) : Vals cmSig := ⟨rv f, rv h, true, ()⟩

/-- The unit step. -/
def cmStep : Vec cmSig.n := fun _ => 1

/-- An optimal QP answer with the unit step, a binding radius and `pred = 1`. -/
def cmQsOpt : QpOut cmSig :=
  { status := .optimal, p := some cmStep, regionLimited := true, walkOwns := false,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false, pred := rv 1,
    fp := (), seed := (), lamE := 0, lamI := 0 }

/-- An infeasible QP answer with no step. -/
def cmQsInf : QpOut cmSig :=
  { cmQsOpt with status := .infeasible, p := none, regionLimited := false, pred := .nan }

/-- The initial state (`prepare_solve`): `x = 0`, `f = 1`, `h = 1`, radius `Δinit = 1`. -/
def cmS0 : DState cmSig :=
  { iter := 0, x := 0, lamE := 0, lamI := 0, ev := cmVals 1 1, Δ := ((1 : ℝ) : Radius),
    funnel := ⟨0, 0, false, false, false⟩, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
    pending := none, fp := none, stale := true, haveSeed := false, atStart := true,
    started := false, seed := (), qp := (), resto := ⟨0, 0, false⟩, stepsAccepted := 0,
    spentResto := 0, rollback := none, fs := none, eqb := (), latch := ⟨false, false, false⟩,
    best := () }

/-- Major 0's answers: a measured, untested iterate; an optimal QP; the trial `f = 2, h = ½`. -/
def cmA0 : Ans cmSig :=
  { kf := true, atStartPt := true, resid := .nan, converged := false, within := false,
    polish := none, best := (), rbBest := (), limit := none, budgetBest := false, token := false,
    qctx := (), qf := true, b2 := none, eqbB := (), dropB := false, hf := none, s1 := false,
    s2 := false, s3 := false, qs := cmQsOpt, inBoxTol := false, eg := false,
    lad := ⟨false, false, none, cmQsInf⟩, warmNonempty := false, regDiffers := false,
    evF1 := cmVals 1 1, evT := cmVals 2 (1 / 2), eqbOn := false, eqbSuspect := false, eqbZ := (),
    ovr := false, socA := ⟨.optimal, none, cmVals 1 1, (), 0, 0⟩, srX := 0, srEv := cmVals 1 1,
    srParentOk := false, eqbRung := none, tokC := false, evC := cmVals 1 1, lamC := (0, 0),
    cb := false }

/-- Major 1's answers: the trial `f = 0, h = ½`; the refreshed commit bundle `f = 0, h = ½`. -/
def cmA1 : Ans cmSig := { cmA0 with evT := cmVals 0 (1 / 2), evC := cmVals 0 (1 / 2) }

/-- Major 2's answers: an infeasible QP routes to the elastic ladder (`Eg`), which is unusable
and offers no rung (the walk does not own the answer). -/
def cmA2 : Ans cmSig := { cmA0 with qs := cmQsInf, eg := true }

/-- The sub-solve's answer at major 2: a feasible point (`feasR = 0`) with `h = ¼`. -/
def cmSub : SubOut cmSig :=
  { status := .optimal, xr := some 0, evr := cmVals 1 (1 / 4), kktFin := true, feasR := rv 0,
    boxR := rv 0, hR := rv (1 / 4), pricedFeas := rv 0, stalled := false, certified := false,
    stopped := false, r3 := false, noWorse := true, spent := 3, lamE := 0, lamI := 0,
    latch := ⟨false, false, false⟩ }

def cmS1 : DState cmSig := contState (shrinkState cmCfg cmS0 cmA0) cmA0

/-- The committed point. -/
def cmX2 : Vec cmSig.n := (optS cmCfg cmS1 cmA1).x + cmStep

def cmS2 : DState cmSig :=
  commitState cmCfg (optS cmCfg cmS1 cmA1) cmA1 cmX2
    (if (vOut cmCfg cmS1 cmA1).socApplied then cmA1.socA.seed else (qsE cmA1).seed) false
    (qsE cmA1).regionLimited (vOut cmCfg cmS1 cmA1).ctx
    (decide ((vOut cmCfg cmS1 cmA1).v = .acceptH)) (vOut cmCfg cmS1 cmA1).F

/-- The requester state at major 2. -/
def cmQ : DState cmSig := dispS cmCfg cmS2 cmA2

def cmS3 : DState cmSig :=
  contState (resumeState cmCfg (admitState cmQ false cmSub) cmSub 0) cmA2

/-! ## 2. The hypotheses, by construction -/

theorem cm_valid : cmCfg.Valid :=
  ⟨by norm_num [cmCfg], WithTop.coe_le_coe.mpr (by norm_num [cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [cmCfg]), fun _ => WithTop.coe_le_coe.mpr (by norm_num)⟩

theorem cm_Δmax : cmCfg.Δmax < ⊤ := WithTop.coe_lt_top _

theorem cm_contract : cmO.Contract :=
  ⟨fun _ _ h => h.1, fun _ _ _ h hu => h.1 hu, fun _ _ _ h hw => h.2.1 hw, fun _ _ h => h,
    fun _ _ _ h hf => h hf, fun _ _ h => h.2, fun _ _ _ h => h.2.2⟩

theorem cm_init : Init cmCfg cmS0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- `Init`'s last conjunct (correction 8 (A)), kept as its own entry. -/
theorem cm_full : cmS0.funnel.full = false := rfl

/-! ## 3. The verdict pipeline with every experimental branch off -/

section Plain

variable {σ : Sig} {cfg : Cfg} {s : DState σ} {a : Ans σ}

theorem pipe_rc {s₁ sO : DState σ} : (verdictPipe cfg s₁ sO a).rc = (firstV cfg s₁ sO a).2.1 := rfl

theorem pipe_soc {s₁ sO : DState σ} :
    (verdictPipe cfg s₁ sO a).socApplied = decide (socAppP cfg s₁ sO a) := rfl

theorem pipe_sr {s₁ sO : DState σ} :
    (verdictPipe cfg s₁ sO a).srAdmitted = decide (srAdmP cfg s₁ sO a) := rfl

theorem pipe_xT {s₁ sO : DState σ} : (verdictPipe cfg s₁ sO a).xT =
    if srAdmP cfg s₁ sO a then some a.srX
    else if socAppP cfg s₁ sO a then a.socA.p.map (fun v => sO.x + v)
    else (qsE a).p.map (fun v => sO.x + v) := rfl

/-- With the SOC off, the main driver (no slack reset), no zero step and no override, the
pipeline is one `judge` call. -/
theorem vOut_plain (hsoc : cfg.soc = false) (hrole : cfg.role = .main)
    (hZ : ¬ ZeroStep cfg (qsE a)) (hovr : a.ovr = false) :
    (vOut cfg s a).v =
        (judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a)).1 ∧
      (vOut cfg s a).rc =
        (judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a)).2.1 ∧
      (vOut cfg s a).F =
        (judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a)).2.2 ∧
      (vOut cfg s a).socApplied = false ∧ (vOut cfg s a).srAdmitted = false ∧
      (vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v) ∧
      (vOut cfg s a).ctx = mainCtx (preludeState cfg s a) (optS cfg s a) a := by
  have hR : ¬ socRanP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.1.2.1; rw [hsoc] at this; cases this
  have hA : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hR h.1
  have hG : ¬ srGateP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.2.2.2.1; rw [hrole] at this; cases this
  have hAc : ¬ srAccP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hG h.1
  have hAd : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hAc h.1
  have hF : firstV cfg (preludeState cfg s a) (optS cfg s a) a =
      judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a) := by
    rw [firstV, ite_eq_right (fun h => hZ h.1), ite_eq_right hZ]
  have hv1 : v1 cfg (preludeState cfg s a) (optS cfg s a) a =
      (firstV cfg (preludeState cfg s a) (optS cfg s a) a).1 := by
    simp only [v1]; rw [ite_eq_right (by rw [hovr]; simp)]
  have hF1 : F1v cfg (preludeState cfg s a) (optS cfg s a) a =
      (firstV cfg (preludeState cfg s a) (optS cfg s a) a).2.2 := by
    rw [F1v, ite_eq_right (fun h => hZ h.1)]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · rw [vOut, pipe_v, ite_eq_right hAd, v2Of, ite_eq_right hA, hv1, hF]
  · rw [vOut, pipe_rc, hF]
  · rw [vOut, pipe_F, ite_eq_right hAd, ite_eq_right hAc, ite_eq_right hG, F2Of,
      ite_eq_right hR, hF1, hF]
  · rw [vOut, pipe_soc, decide_eq_false hA]
  · rw [vOut, pipe_sr, decide_eq_false hAd]
  · rw [vOut, pipe_xT, ite_eq_right hAd, ite_eq_right hA]
  · rw [vOut, pipe_ctx, ite_eq_right hAd, ite_eq_right hA]

end Plain

/-! ## 4. The three majors -/

theorem cm_notZero (a : Ans cmSig) (h : (qsE a).regionLimited = true) : ¬ ZeroStep cmCfg (qsE a) :=
  fun hz => by rw [hz.1] at h; cases h

/-- Major 0's post-prelude and post-optimal states: the seed `reset(1)` (`τ = 100`). -/
theorem cm_optS0 : optS cmCfg cmS0 cmA0 =
    { cmS0 with funnel := ⟨100, 100, false, true, false⟩, started := true, stale := false,
                qpFail := 0, rungs := ∅, pending := none, fp := none, rollback := none } := by
  simp [optS, optState, dispS, preDispS, dispatchState, qpState, buildState, preludeState, watchState,
    seedState, cmS0, cmA0, cmCfg, cmK, FunnelSt.reset, cmVals, Rd.toR]
  norm_num

theorem cm_prelude0 : preludeState cmCfg cmS0 cmA0 =
    { cmS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, cmS0, cmA0, cmCfg, cmK, FunnelSt.reset, cmVals,
    Rd.toR]
  norm_num

theorem cm_judge0 :
    judge cmCfg.K (optS cmCfg cmS0 cmA0).funnel
        (mainCtx (preludeState cmCfg cmS0 cmA0) (optS cmCfg cmS0 cmA0) cmA0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  rw [cm_optS0, cm_prelude0]
  simp [judge, mainCtx, cmS0, cmA0, cmVals, qsE, cmQsOpt, cmCfg, cmK]
  norm_num

theorem cm_vOut0 : (vOut cmCfg cmS0 cmA0).v = .reject ∧ (vOut cmCfg cmS0 cmA0).rc = .armijo ∧
    (vOut cmCfg cmS0 cmA0).F = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨h1, h2, h3, -⟩ := vOut_plain (cfg := cmCfg) (s := cmS0) (a := cmA0) rfl rfl
    (cm_notZero _ rfl) rfl
  rw [h1, h2, h3, cm_judge0]
  exact ⟨rfl, rfl, rfl⟩

theorem cm_ptest (s : DState cmSig) (a : Ans cmSig) (hkf : a.kf = true)
    (hc : a.converged = false) (hl : (preludeState cmCfg s a).latch.intr = false)
    (ht : a.token = false) (hlim : a.limit = none)
    (hit : (preludeState cmCfg s a).iter + (preludeState cmCfg s a).spentResto < 100) :
    Ptest cmCfg (preludeState cmCfg s a) a := by
  refine ⟨hkf, ?_⟩
  rintro (h | ⟨-, h | h⟩ | h | h)
  · rw [hc] at h; cases h
  · rw [hl] at h; cases h
  · rw [ht] at h; cases h
  · rw [hlim] at h; cases h
  · exact absurd h (Nat.not_le.mpr hit)

theorem cm_ansOk0 : AnsOk cmCfg cmO cmS0 cmA0 := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA0, cmQsOpt], by simp [cmA0, cmQsOpt]⟩,
    fun h => absurd h.2.1 (by simp [cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    (fun _ _ _ => by intro hf; cases hf), fun h => absurd h.2.2.1 (by simp [cmCfg])⟩

theorem cm_popt0 : Popt cmCfg cmS0 cmA0 := by
  refine ⟨⟨⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [cm_prelude0]; rfl
  · rw [cm_prelude0]; simp [cmS0]
  · rintro ⟨-, h, -⟩; cases h

/-- **Major 0: `REJECT_SHRINK/ARMIJO`.** -/
theorem cm_major0 : Major cmCfg cmO (.rejectShrink .armijo false) cmS0 (.cont cmS1) := by
  obtain ⟨hv, hrc, -⟩ := cm_vOut0
  refine major_rejectShrink_iff.mpr ⟨cmA0, cm_ansOk0, cm_popt0, hv, ?_, hrc.symm, rfl, rfl⟩
  have hΔ : (optS cmCfg cmS0 cmA0).Δ = ((1 : ℝ) : Radius) := by rw [cm_optS0]; rfl
  rintro ⟨r, hr, hlt⟩
  rw [hΔ] at hr
  have : r = 1 := (WithTop.coe_inj.mp hr).symm
  subst this; norm_num [cmCfg] at hlt

/-! Major 1 -/

/-- At a started state with no watch and no polish, the prelude is the identity. -/
theorem cm_prelude_id (q : DState cmSig) (a : Ans cmSig) (hst : q.started = true)
    (hfs : q.fs = none) (hp : a.polish = none) : preludeState cmCfg q a = q := by
  cases q
  simp only at hst hfs
  subst hst hfs
  simp only [preludeState, seedState, watchState, hp, ite_true]
  rfl

/-- The post-optimal state's fields routing reads, at a state the prelude fixes. -/
theorem cm_optS_fields (q : DState cmSig) (a : Ans cmSig) (hpre : preludeState cmCfg q a = q)
    (hb : a.b2 = none) :
    (optS cmCfg q a).funnel = q.funnel ∧ (optS cmCfg q a).ev = q.ev ∧
      (optS cmCfg q a).fs = q.fs ∧ (optS cmCfg q a).latch = q.latch ∧
      (optS cmCfg q a).x = q.x ∧ (optS cmCfg q a).iter = q.iter ∧
      (optS cmCfg q a).spentResto = q.spentResto ∧ (optS cmCfg q a).resto = q.resto ∧
      (optS cmCfg q a).stepsAccepted = q.stepsAccepted ∧ (optS cmCfg q a).started = q.started := by
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, hpre, buildState, hb]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem cm_S1 : cmS1.started = true ∧ cmS1.fs = none ∧
    cmS1.funnel = ⟨100, 100, true, true, false⟩ ∧ cmS1.iter = 1 ∧ cmS1.spentResto = 0 ∧
    cmS1.latch.intr = false ∧ cmS1.ev = cmVals 1 1 ∧ cmS1.resto = ⟨0, 0, false⟩ ∧
    cmS1.stepsAccepted = 0 := by
  have h3 := cm_vOut0.2.2
  simp only [cmS1, contState, shrinkState, rejS, h3]
  rw [cm_optS0]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> trivial

theorem cm_prelude1 : preludeState cmCfg cmS1 cmA1 = cmS1 :=
  cm_prelude_id _ _ cm_S1.1 cm_S1.2.1 rfl

theorem cm_judge1 :
    judge cmCfg.K (optS cmCfg cmS1 cmA1).funnel
        (mainCtx (preludeState cmCfg cmS1 cmA1) (optS cmCfg cmS1 cmA1) cmA1) =
      (.acceptF, .none, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := cm_optS_fields cmS1 cmA1 cm_prelude1 rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cm_S1
  simp only [mainCtx, hF, hE, cm_prelude1, hfun, hev]
  simp [judge, cmA1, cmA0, cmVals, qsE, cmQsOpt, cmCfg, cmK]
  norm_num

theorem cm_ansOk1 : AnsOk cmCfg cmO cmS1 cmA1 := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA1, cmA0, cmQsOpt], by simp [cmA1, cmA0, cmQsOpt]⟩,
    fun h => absurd h.2.1 (by simp [cmA1, cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    (fun _ _ _ => by intro hf; cases hf), fun h => absurd h.2.2.1 (by simp [cmCfg])⟩

theorem cm_popt1 : Popt cmCfg cmS1 cmA1 := by
  obtain ⟨-, -, -, hi, hsp, hl, -⟩ := cm_S1
  refine ⟨⟨⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [cm_prelude1]; exact hl
  · rw [cm_prelude1, hi, hsp]; norm_num
  · rintro ⟨-, h, -⟩; cases h

/-- **Major 1: `ACCEPT/F·COMMIT`.** -/
theorem cm_major1 : Major cmCfg cmO (.accept .f .commit) cmS1 (.cont cmS2) := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfg) (s := cmS1) (a := cmA1) rfl rfl
    (cm_notZero _ rfl) rfl
  rw [cm_judge1] at h1
  obtain ⟨-, -, hfs, hlat, -⟩ := cm_optS_fields cmS1 cmA1 cm_prelude1 rfl
  have hC0 : ¬ C0 (optS cmCfg cmS1 cmA1) cmA1 := by
    rw [C0, hlat]
    rintro (h | h)
    · have := cm_S1.2.2.2.2.2.1
      simp [pushLatch, this, cmA1, cmA0] at h
    · simp [cmA1, cmA0] at h
  refine major_accept_iff.mpr ⟨cmA1, cmX2, cm_ansOk1, cm_popt1, by rw [h1]; rfl, ?_,
    by rw [ite_eq_right hC0], ?_, ?_⟩
  · rw [hx]; rfl
  · have hfs' : ¬ ((optS cmCfg cmS1 cmA1).fs.isSome = true ∧ (vOut cmCfg cmS1 cmA1).rc = .none) :=
      fun h => by rw [hfs, cm_S1.2.1] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (cm_notZero _ rfl), ite_eq_right hfs', h1]
    rfl
  · rfl

/-! Major 2 -/

theorem cm_S2 : cmS2.iter = 2 ∧ cmS2.latch.intr = false ∧ cmS2.spentResto = 0 ∧
    cmS2.resto = ⟨0, 0, false⟩ ∧ cmS2.stepsAccepted = 1 ∧ cmS2.started = true ∧
    cmS2.fs = none ∧ cmS2.ev = cmVals 0 (1 / 2) := by
  obtain ⟨-, -, hfs, hlat, -, hit, hsp, hres, hsa, hst⟩ :=
    cm_optS_fields cmS1 cmA1 cm_prelude1 rfl
  obtain ⟨hst1, hfs1, -, hi1, hsp1, hl1, -, hr1, hsa1⟩ := cm_S1
  simp only [cmS2, commitState, hit, hsp, hres, hsa, hst, hfs, hlat, hi1, hsp1, hr1, hsa1, hst1,
    hfs1]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> trivial

theorem cm_prelude2 : preludeState cmCfg cmS2 cmA2 = cmS2 := by
  obtain ⟨-, -, -, -, -, hst, hfs, -⟩ := cm_S2
  simp only [preludeState, seedState, hst, ite_true, watchState, hfs]
  rfl

theorem cm_ansOk2 : AnsOk cmCfg cmO cmS2 cmA2 := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA2, cmQsInf], fun _ => rfl⟩,
    fun _ => ⟨by simp [cmA2, cmA0], by simp [cmA2, cmA0], fun _ => rfl⟩,
    fun h => absurd h.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
    fun h => absurd h.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
    fun h => absurd h.1.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h)⟩

theorem cm_pqp2 : Pqp cmCfg (preludeState cmCfg cmS2 cmA2) cmA2 := by
  obtain ⟨hi, hl, hsp, -⟩ := cm_S2
  refine ⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩
  · rw [cm_prelude2]; exact hl
  · rw [cm_prelude2, hi, hsp]; norm_num

theorem cm_Q : cmQ.resto = ⟨0, 0, false⟩ ∧ cmQ.iter = 2 ∧ cmQ.spentResto = 0 ∧
    cmQ.stepsAccepted = 1 := by
  obtain ⟨hi, -, hsp, hr, hsa, -⟩ := cm_S2
  simp only [cmQ, dispS, preDispS, cm_prelude2, dispatchState, qpState, buildState]
  split <;> split_ifs <;> simp [hi, hsp, hr, hsa]

/-- **The restoration book is admissible at the request** (RS-1). -/
theorem cm_admissible : admissible cmCfg cmQ := by
  obtain ⟨hr, -⟩ := cm_Q
  refine ⟨?_, Or.inl ?_⟩ <;> simp [hr, cmCfg]

theorem cm_resto : restoStep cmCfg cmQ cmSub cmSub =
    .resumed (resumeState cmCfg (admitState cmQ false cmSub) cmSub 0) := by
  obtain ⟨hr, hi, hsp, -⟩ := cm_Q
  have hE : ¬ RefuseEntry cmCfg cmQ false := by
    rintro ⟨-, h | h⟩
    · cases h
    · exact h cm_admissible
  have hB : ¬ RefuseBudget cmCfg cmQ := by
    simp only [RefuseBudget, hi, hsp, cmCfg]; omega
  have hG : ResumeGate cmCfg cmQ.ev.h cmSub :=
    ⟨rfl, rfl, rfl, Or.inl ⟨0, rfl, by norm_num [cmCfg]⟩⟩
  have hx : cmSub.xr = some 0 := rfl
  have h3 : ¬ (cmSub.kktFin = true ∧ cmSub.r3 = true) := by simp [cmSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [hx]
  rw [ite_eq_right h3, ite_eq_left hG]

/-- **Major 2: `LADDER_RESTORATION/RESUMED`.** -/
theorem cm_major2 : Major cmCfg cmO (.ladderRestoration .resumed false) cmS2 (.cont cmS3) := by
  refine major_ladderRestoration_iff.mpr ⟨cmA2, _, cm_ansOk2, cm_pqp2, rfl, rfl, rfl,
    fun r h => ?_, ?_, ⟨cmSub, cmSub, cm_resto, fun _ => trivial, fun _ => trivial⟩, rfl, ?_, rfl⟩
  · have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this
  · rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h
  · simp [cmCfg]

/-! ## 5. The run and its consequences -/

theorem cm_reach : Reach cmCfg cmO cmS0 cmS3 :=
  ((Relation.ReflTransGen.single ⟨_, cm_major0⟩).tail ⟨_, cm_major1⟩).tail ⟨_, cm_major2⟩

/-- `h > 0` at every state of the run (`1, 1, ½, ¼`). -/
theorem cm_h_pos : cmS0.ev.h.gtR 0 ∧ cmS1.ev.h.gtR 0 ∧ cmS2.ev.h.gtR 0 ∧ cmS3.ev.h.gtR 0 := by
  have h2 := cm_S2.2.2.2.2.2.2.2
  have h1 := cm_S1.2.2.2.2.2.2.1
  refine ⟨⟨((1 : ℝ) : EReal), rfl, by exact_mod_cast (by norm_num : (0 : ℝ) < 1)⟩, ?_, ?_, ?_⟩
  · rw [h1]; exact ⟨((1 : ℝ) : EReal), rfl, by exact_mod_cast (by norm_num : (0 : ℝ) < 1)⟩
  · rw [h2]; exact ⟨((1 / 2 : ℝ) : EReal), rfl, by exact_mod_cast (by norm_num : (0 : ℝ) < 1 / 2)⟩
  · exact ⟨((1 / 4 : ℝ) : EReal), rfl, by exact_mod_cast (by norm_num : (0 : ℝ) < 1 / 4)⟩

/-- The three leaves: a reject-and-shrink, a commit, a resumed restoration. -/
theorem cm_leaves : (Leaf.rejectShrink .armijo false).label = .REJECT_SHRINK ∧
    (Leaf.accept .f .commit).commits = true ∧
    (Leaf.ladderRestoration .resumed false).resumes = true := ⟨rfl, rfl, rfl⟩

/-- **Non-vacuity of `runMajor_cases`**: each major of the run is `runMajor` on admitted
answers (`runMajor_complete`). -/
theorem cm_graph :
    (∃ a ra, AnsOk cmCfg cmO cmS0 a ∧ RestoAnsOk cmCfg cmO cmS0 a ra ∧
      runMajor cmCfg a ra cmS0 = (.rejectShrink .armijo false, .cont cmS1)) ∧
    (∃ a ra, AnsOk cmCfg cmO cmS1 a ∧ RestoAnsOk cmCfg cmO cmS1 a ra ∧
      runMajor cmCfg a ra cmS1 = (.accept .f .commit, .cont cmS2)) ∧
    (∃ a ra, AnsOk cmCfg cmO cmS2 a ∧ RestoAnsOk cmCfg cmO cmS2 a ra ∧
      runMajor cmCfg a ra cmS2 = (.ladderRestoration .resumed false, .cont cmS3)) :=
  ⟨runMajor_complete cm_major0, runMajor_complete cm_major1, runMajor_complete cm_major2⟩

/-- **Non-vacuity of `mirror_reach`**: its hypotheses hold on the run. -/
theorem cm_mirror : (cmS3.fs.isSome = true ↔ cmS3.funnel.full = true) :=
  mirror_reach cm_init cm_reach

end

end SqpDriver

end GlobalizationProofs
