import GlobalizationProofs.SqpDriverBoxModel

/-!
# The SQP driver transition model, P3b: the rule-6 witnesses of the depth-1 recursion (pin 907091f84)

Status: **P3b witnesses. PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rules 2, 5, 6). Code pin
`907091f84` (SQP and QP code byte-identical to `69dd2182c`). Scope: both experimental radius keys
off.

## The witnesses

* **The wrapper.** A sub-signature `wSig` with `n' = 2`: the original variable `x` and ONE slack
  `t` (the plan's slack pair collapsed to one), the box `[0, 1] × [0, +∞)` (SER:352-355: the
  model box on the x-block, `[0, kRestorationSlackBound = +∞)` on the slacks), the step box
  `[lb - c, ub - c]` at the build point `c`. The wrapper problem: minimize `f'(x, t) = t` subject to
  the row `c'(x, t) = (1 - x) - t = 0`, so `h' = |1 - x - t|`. The map is `orig = head`
  (SER:430-432); the start relation is `HeadWrap`'s (2026-12-17): the x-block clamped or not, the
  slack `≥ 0`, possibly clamped again; the solves start at the clamped `x` with the slack
  `max(0, c(x))` (SER:357-408, `σ = 1`). `WrapBox` is `wrapBox_head wH`.
* **One sub-major** (`wMajor`, `ACCEPT/F·COMMIT` on `subRunCfg cmCfg 1 false 97`, a sub-driver):
  from `(½, ½)` (feasible for the wrapper, `f' = ½`) the linearised LP's OWN step `(½, -½)` (the
  minimizer of `t` over the box and the row, inside the radius 1; `pred = -g·p = ½`) to `(1, 0)`
  (`f' = 0`, `h' = 0`); an f-type acceptance, at its own points. NON-DEGENERATE.
* **The sub-solve chain** `wChain` (`SubChain.solve`) from the parent's point `x = ½` to `x_r = 1`,
  the feasible point; and **an escape chain** `wEscChain` (`SubChain.escape`) with `Esc` admitting
  one in-box point (`x = 1`), re-solved by a zero-major sub-solve (DEGENERATE: the escape starts at
  an already optimal point, so SO-3 is exercised but the re-solve takes no step).
* **The parent run** with the `Sub` oracle that admits exactly that answer at that request
  (`subD`): majors 0 and 1 of the P2 run in the box, then major 2 as a FEASIBLE resume (RS-7's
  first disjunct, `feasR = 0`) at `x_r = 1`: the resume the P2 model notes a real sub-solve would
  give. `SubRefines` holds for it BY CONSTRUCTION (`d_subRefines`); in the code it is [I],
  pending the test item P3-SUB.
* **The tolerance** (2026-12-17): the chains, `SubRefines`, SO-3 and the sub-run are at
  `ε = εW = 10⁻⁴ > 0`, the sub-driver's rows relative at `εQP = εW`, scale `S = 1`.
* Applied: `subRunCfg_fields`, `sub_no_resume`, `sub_box_reach`, `returned_inBox`,
  `subChain_inBox` (both chains), `rs19_of_subRefines`, `box_reach_depth1`, `wrapBox_head`,
  `box_reach_depth1_head`.

## NOT exercised (PROCESS rule 5)

* a regularized restart (`SubChain.restart`) and an all-rows continuation (RS-13);
* a scaled parent: the wrapper's box agreement (`HeadWrap`) is exercised on an unscaled solve
  only (on a column-scaled parent it is read at the scaled model: the scaled bridge, S:4226-4232,
  handed to `solve_impl` at S:4265);
* a sub-driver step off its step box within `εQP` (its steps are exact);
* a sub-run longer than one major, a sub-run's terminal or best-snapshot return (RS-21's second and
  third branches): both sub-solves return the final state's point;
* a candidate start (`cand = some`): the parent's request is E2 with `restoration_elastic_seed`
  off;
* the slack reset (BX-5) on the sub-driver, and the sub-driver's restoration refusals (the sub-run
  makes no request);
* the sub-driver's radius as the requester's: the sub-run configuration takes `Δ = 1` directly;
* everything `SqpDriverBoxModel` lists.

MODEL statements. Tolerance gaps (PROCESS rule 7): FP-6 (the ℝ model is exact; `fl(x + v)` may
sit ulps outside, not bounded by the model); SO-3's ε-form over ℝ; ℝ width (FP-11), ℝ `h` (FP-9),
NaN fails every comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

/-! ## 1. The verdict pipeline on a sub-driver with the slack reset off -/

/-- `vOut_plain` for a sub-driver: the slack reset off instead of the main role. -/
theorem vOut_plainS {σ : Sig} {cfg : Cfg} {s : DState σ} {a : Ans σ} (hsoc : cfg.soc = false)
    (hsr0 : cfg.slackReset = false) (hZ : ¬ ZeroStep cfg (qsE a)) (hovr : a.ovr = false) :
    (vOut cfg s a).v =
        (judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a)).1 ∧
      (vOut cfg s a).socApplied = false ∧ (vOut cfg s a).srAdmitted = false ∧
      (vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x) ∧
      (vOut cfg s a).rc =
        (judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a)).2.1 := by
  have hR : ¬ socRanP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.1.2.1; rw [hsoc] at this; cases this
  have hA : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hR h.1
  have hG : ¬ srGateP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.2.2.2.2.1; rw [hsr0] at this; cases this
  have hAd : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hG h.1.1
  have hF : firstV cfg (preludeState cfg s a) (optS cfg s a) a =
      judge cfg.K (optS cfg s a).funnel (mainCtx (preludeState cfg s a) (optS cfg s a) a) := by
    rw [firstV, ite_eq_right (fun h => hZ h.1), ite_eq_right hZ]
  have hv1 : v1 cfg (preludeState cfg s a) (optS cfg s a) a =
      (firstV cfg (preludeState cfg s a) (optS cfg s a) a).1 := by
    simp only [v1]; rw [ite_eq_right (by rw [hovr]; simp)]
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · rw [vOut, pipe_v, ite_eq_right hAd, v2Of, ite_eq_right hA, hv1, hF]
  · rw [vOut, pipe_soc, decide_eq_false hA]
  · rw [vOut, pipe_sr, decide_eq_false hAd]
  · rw [vOut, pipe_xT, ite_eq_right hAd, ite_eq_right hA]
  · rw [vOut, pipe_rc, hF]

/-! ## 2. The wrapper signature, box and oracles -/

/-- The wrapper's signature: `x` and one slack `t`; the subproblem context is the build point;
`clamp` is the clamp onto `[0, 1] × [0, +∞)`. -/
abbrev wSig : Sig where
  n := 2
  me := 1
  mi := 0
  Bundle := Unit
  QpCtx := Fin 2 → ℝ
  Eqb := Bool
  Seed := Unit
  FP := Unit
  Best := Unit
  clamp := fun y i => if (i : ℕ) = 0 then min (max (y i) 0) 1 else max (y i) 0

/-- The wrapper box `[0, 1] × [0, +∞)` (SER:352-355) and its step box at the build point. -/
def wB : BoxSig wSig where
  lb := fun _ => ((0 : ℝ) : EReal)
  ub := fun i => if (i : ℕ) = 0 then ((1 : ℝ) : EReal) else ⊤
  hlu := fun i => by
    split_ifs
    · exact EReal.coe_le_coe_iff.mpr zero_le_one
    · exact le_top
  lo := fun (c : Fin 2 → ℝ) i => ((-(c i) : ℝ) : EReal)
  up := fun (c : Fin 2 → ℝ) i => if (i : ℕ) = 0 then ((1 - c i : ℝ) : EReal) else ⊤

theorem w_inBox {ε : ℝ} {y : Vec wSig.n} :
    InBoxε wB ε y ↔ (0 - ε ≤ y 0 ∧ y 0 ≤ 1 + ε) ∧ 0 - ε ≤ y 1 := by
  have hl : ∀ i, wB.lb i - (ε : EReal) = ((0 - ε : ℝ) : EReal) := fun _ => (EReal.coe_sub 0 ε).symm
  have hu0 : wB.ub 0 + (ε : EReal) = ((1 + ε : ℝ) : EReal) := (EReal.coe_add 1 ε).symm
  have hu1 : wB.ub 1 + (ε : EReal) = ⊤ := EReal.top_add_coe ε
  unfold InBoxε
  rw [Fin.forall_fin_two, hl, hl, hu0, hu1]
  simp only [EReal.coe_le_coe_iff, le_top, and_true]

theorem w_inStep {c : Fin 2 → ℝ} {ε : ℝ} {v : Vec wSig.n} :
    InStep wB c ε v ↔ (-(c 0) - ε ≤ v 0 ∧ v 0 ≤ 1 - c 0 + ε) ∧ -(c 1) - ε ≤ v 1 := by
  have hl : ∀ i, wB.lo c i - (ε : EReal) = ((-(c i) - ε : ℝ) : EReal) :=
    fun i => (EReal.coe_sub (-(c i)) ε).symm
  have hu0 : wB.up c 0 + (ε : EReal) = ((1 - c 0 + ε : ℝ) : EReal) :=
    (EReal.coe_add (1 - c 0) ε).symm
  have hu1 : wB.up c 1 + (ε : EReal) = ⊤ := EReal.top_add_coe ε
  unfold InStep
  rw [Fin.forall_fin_two, hl, hl, hu0, hu1]
  simp only [EReal.coe_le_coe_iff, le_top, and_true]

/-- BX-1 at the build point. -/
theorem w_build (c : Fin 2 → ℝ) : BuildBox wB c c := by
  have hl : ∀ i : Fin wSig.n, wB.lb i ≤ (c i : EReal) + wB.lo c i := fun i => by
    show ((0 : ℝ) : EReal) ≤ (c i : EReal) + ((-(c i) : ℝ) : EReal)
    rw [← EReal.coe_add, EReal.coe_le_coe_iff]; linarith
  intro i
  refine ⟨hl i, ?_⟩
  fin_cases i
  · show (c 0 : EReal) + ((1 - c 0 : ℝ) : EReal) ≤ ((1 : ℝ) : EReal)
    rw [← EReal.coe_add, EReal.coe_le_coe_iff]; linarith
  · exact le_top

/-- BX-3 for the wrapper box. -/
theorem w_clamp : ClampSpec wB := fun y => by
  refine w_inBox.mpr ⟨⟨?_, ?_⟩, ?_⟩ <;> simp

/-- BX-3′ for the wrapper box (bounds re-pin, Part B): the clamp is coordinatewise. -/
theorem w_clampExact : ClampExact wB := fun y i => by
  fin_cases i
  · show ((min (max (y 0) 0) 1 : ℝ) : EReal) =
      max ((0 : ℝ) : EReal) (min ((y 0 : ℝ) : EReal) ((1 : ℝ) : EReal))
    rw [ereal_min_coe, ereal_max_coe, EReal.coe_eq_coe_iff]
    simp only [max_def, min_def]
    split_ifs <;> linarith
  · show ((max (y 1) 0 : ℝ) : EReal) = max ((0 : ℝ) : EReal) (min ((y 1 : ℝ) : EReal) ⊤)
    rw [min_top_right, ereal_max_coe, max_comm]

/-- The wrapper problem's evaluation: `f' = t`, `h' = |1 - x - t|`. -/
def wEval (y : Vec wSig.n) : Vals wSig := ⟨rv (y 1), rv |cmC (y 0) - y 1|, true, ()⟩

/-- The wrapper's oracles: `Ev` the evaluation; `Qp`, `Lad`, `Soc` the weakest relations
satisfying QP-1, QP-14 and the P3 rows on the wrapper box (steps in the exact step box, the
certificate's scale at most `1`, 2026-12-17); the sub-driver's own `Sub` admits nothing (its
requests are refused, RS-1). -/
def wO : Oracles wSig where
  qp i q := q.status ≠ .inexact ∧ (q.p = none → q.pred.fin = none) ∧
    (q.status = .optimal → q.p.isSome) ∧
    ∀ v, q.status = .optimal → q.p = some v → InStep wB i.ctx 0 v ∧ ScaleLe wB i.ctx ‖v‖ 1
  lad i _ r := (r.usable = true → r.proj.status = .optimal) ∧
    (r.weightExh = true → r.proj.status = .optimal) ∧ (r.proj.p = none → r.proj.pred.fin = none) ∧
    (r.usable = true → r.proj.p.isSome) ∧
    ∀ v, r.usable = true → r.proj.p = some v → InStep wB i.ctx 0 v ∧ ScaleLe wB i.ctx ‖v‖ 1
  soc i a := a.status ≠ .inexact ∧
    ∀ v, a.status = .optimal → a.p = some v → InStep wB i.ctx 0 v ∧ ScaleLe wB i.ctx ‖v‖ 1
  sub _ _ := False
  ev _ y v := v = wEval y
  build _ _ _ := True
  eqb _ _ _ := True

/-- The P3 rows of the wrapper's oracles at every `εQP ≥ 0`, scale bound `S = 1` (RESTATED
2026-12-17: the relative rows). -/
theorem w_qpBox {εQP : ℝ} (hε : 0 ≤ εQP) : QpBox wB εQP 1 wO :=
  qpBox_of_exact
    ⟨fun _ _ _ h hst hp => (h.2.2.2 _ hst hp).1, fun _ _ _ _ h hu hp => (h.2.2.2.2 _ hu hp).1,
      fun _ _ _ h hst hp => (h.2 _ hst hp).1⟩
    ⟨fun _ _ h hst => h.2.2.1 hst, fun _ _ _ h hu => h.2.2.2.1 hu⟩
    ⟨le_rfl, fun _ _ _ h hst hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2.2.2 _ hst hp).1,
        (h.2.2.2 _ hst hp).2⟩,
      fun _ _ _ _ h hu hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2.2.2.2 _ hu hp).1,
        (h.2.2.2.2 _ hu hp).2⟩,
      fun _ _ _ h hst hp => ⟨_, le_rfl, inStepRel_of_inStep le_rfl hε (h.2 _ hst hp).1,
        (h.2 _ hst hp).2⟩⟩ hε

theorem w_qp14 : QP_14 wO := ⟨fun _ _ h => h.2.1, fun _ _ _ h => h.2.2.1⟩

/-- The wrapper's shape (RS-20, `HeadWrap`, 2026-12-17): the x-block is coordinate `0`, the slack
coordinate `1`; the box agrees on the x-block (`[0, 1]`), the slack's is `[0, +∞)`. -/
def wH : HeadWrap bxB wB where
  emb := fun _ => 0
  lb_x := fun _ => rfl
  ub_x := fun _ => rfl
  lb_s := fun _ _ => rfl
  ub_s := fun j hj => by
    fin_cases j
    · exact absurd rfl (hj ⟨0, Nat.one_pos⟩)
    · rfl

/-- The wrapper (RS-20): the `HeadWrap` wrapper, `orig = head`, the start's x-block clamped or not,
its slack `≥ 0`, possibly clamped again (RESTATED 2026-12-17: was a hand-built `Wrap` whose start
was the clamped `x` and the slack `max(0, c(x))`, one instance of this start relation). -/
def wW : Wrap bxB wB := wH.wrap

/-- **`WrapBox` holds for this wrapper**, now by `wrapBox_head` (2026-12-17). -/
theorem w_wrapBox : WrapBox wW := wrapBox_head wH bx_clamp w_clamp

/-! ## 3. One sub-major -/

/-- The sub-run configuration: `subRunCfg cmCfg 1 false 97` (`Δ = 1`; budget `97 = maxIter −
(iter + 1 + spent)` at the parent's request). -/
def wCfg : Cfg := subRunCfg cmCfg ((1 : ℝ) : Radius) false 97

/-- The sub-run's initial state at the wrapper start `(½, ½)` (`f' = ½`, `h' = 0`). -/
def w0 : DState wSig :=
  { iter := 0, x := ![1 / 2, 1 / 2], lamE := 0, lamI := 0, ev := wEval ![1 / 2, 1 / 2],
    Δ := wCfg.Δinit, funnel := ⟨0, 0, false, false, false⟩, rej := 0, counted := 0, qpFail := 0,
    rungs := ∅, pending := none, fp := none, stale := true, haveSeed := false, atStart := true,
    started := false, seed := (), qp := ![1 / 2, 1 / 2], resto := ⟨0, 0, false⟩,
    stepsAccepted := 0, spentResto := 0, rollback := none, fs := none, eqb := false,
    latch := ⟨false, false, false⟩, best := () }

/-- The LP step `(½, -½)`: optimal, not radius-limited, `pred = ½`. -/
def wQs : QpOut wSig :=
  { status := .optimal, p := some ![1 / 2, -1 / 2], regionLimited := false, walkOwns := false,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false,
    pred := rv (1 / 2), fp := (), seed := (), lamE := 0, lamI := 0 }

/-- The sub-major's answers, the subproblem built at `(½, ½)`; the trial and the refreshed bundle
at `(1, 0)`. -/
def wA : Ans wSig :=
  { kf := true, resid := .nan, converged := false, within := false,
    polish := none, best := (), rbBest := (), limit := none, budgetBest := false, token := false,
    qctx := ![1 / 2, 1 / 2], qf := true, b2 := none, eqbB := false, dropB := false, hf := none,
    s1 := false, s2 := false, s3 := false, qs := wQs, inBoxTol := false, eg := false,
    lad := ⟨false, false, none, wQs⟩, warmNonempty := false, regDiffers := false,
    evF1 := wEval ![1, 0], evT := wEval ![1, 0], zeroed := false, predT := rv (1 / 2),
    predF1 := rv (1 / 2), predFl := rv (1 / 2), eqbOn := false, eqbSuspect := false,
    eqbZ := false, ovr := false, socA := ⟨.optimal, none, wEval ![1 / 2, 1 / 2], (), 0, 0⟩,
    srX := ![1, 0], srEv := wEval ![1, 0], srParentOk := false, eqbRung := none, tokC := false,
    evC := wEval ![1, 0], lamC := (0, 0), cb := false }

theorem w_init : Init wCfg w0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem w_prelude : preludeState wCfg w0 wA =
    { w0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, w0, wA, wCfg, subRunCfg, subCfg, cmCfg, cmK,
    FunnelSt.reset, wEval, cmC, Rd.toR]
  norm_num

theorem w_optS : (optS wCfg w0 wA).x = ![1 / 2, 1 / 2] ∧
    (optS wCfg w0 wA).funnel = ⟨100, 100, false, true, false⟩ ∧
    (optS wCfg w0 wA).ev = wEval ![1 / 2, 1 / 2] ∧ (optS wCfg w0 wA).latch = w0.latch ∧
    (optS wCfg w0 wA).fs = none ∧ (dispS wCfg w0 wA).x = ![1 / 2, 1 / 2] := by
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, w_prelude, buildState,
    show wA.b2 = none from rfl]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem w_notZero : ¬ ZeroStep wCfg (qsE wA) := by
  rintro ⟨-, v, hv, hle⟩
  simp only [qsE, wA, wQs, Bool.false_eq_true, false_and, ↓reduceIte, Option.some.injEq] at hv
  subst hv
  have h0 : ‖(![1 / 2, -1 / 2] : Vec wSig.n) 0‖ ≤ ‖(![1 / 2, -1 / 2] : Vec wSig.n)‖ :=
    norm_le_pi_norm _ 0
  have hq : wCfg.qpFeasTol = 1 / 1000000000 := rfl
  rw [hq] at hle
  simp only [Matrix.cons_val_zero, Real.norm_eq_abs] at h0
  norm_num at h0
  rcases le_total 1 ‖(![1 / 2, -1 / 2] : Vec wSig.n)‖ with h | h
  · rw [max_eq_right h] at hle; nlinarith
  · rw [max_eq_left h] at hle; linarith

theorem w_judge :
    judge wCfg.K (optS wCfg w0 wA).funnel (mainCtx (preludeState wCfg w0 wA) (optS wCfg w0 wA) wA) =
      (.acceptF, .none, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨-, hF, hE, -⟩ := w_optS
  simp only [mainCtx, hF, hE, w_prelude]
  simp [judge, wA, w0, wEval, wQs, wCfg, subRunCfg, subCfg, cmCfg, cmK, cmC]
  norm_num

theorem w_popt : Popt wCfg w0 wA := by
  refine ⟨⟨⟨ptest_gen _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [w_prelude]; rfl
  · rw [w_prelude]; simp [w0, wCfg, subRunCfg]
  · exact fun h => w_notZero h.1

theorem w_add : (![1 / 2, 1 / 2] : Vec wSig.n) + ![1 / 2, -1 / 2] = ![1, 0] := by
  ext i
  fin_cases i <;> simp <;> norm_num

/-- The sub-major's trial is in the wrapper box, so its clamp is itself (bounds re-pin, Part B;
`clamp_of_inBox` with `w_clampExact`). -/
theorem w_clamp_trial : wSig.clamp (![1, 0] : Vec wSig.n) = ![1, 0] :=
  clamp_of_inBox w_clampExact (w_inBox.mpr ⟨⟨by simp, by simp⟩, by simp⟩)

/-- The certificate's scale of the sub-major's step is at most `1` (2026-12-17). -/
theorem w_scale : ScaleLe wB ![1 / 2, 1 / 2] ‖(![1 / 2, -1 / 2] : Vec wSig.n)‖ 1 := by
  refine ⟨(pi_norm_le_iff_of_nonneg zero_le_one).mpr fun i => ?_, fun j => ?_⟩
  · fin_cases i <;> simp <;> norm_num
  · fin_cases j
    · refine ⟨?_, ?_⟩
      · show |(((-((![1 / 2, 1 / 2] : Fin 2 → ℝ) 0)) : ℝ) : EReal).toReal| ≤ 1
        rw [EReal.toReal_coe]; norm_num
      · show |(((1 - (![1 / 2, 1 / 2] : Fin 2 → ℝ) 0 : ℝ)) : EReal).toReal| ≤ 1
        rw [EReal.toReal_coe]; norm_num
    · refine ⟨?_, ?_⟩
      · show |(((-((![1 / 2, 1 / 2] : Fin 2 → ℝ) 1)) : ℝ) : EReal).toReal| ≤ 1
        rw [EReal.toReal_coe]; norm_num
      · show |(⊤ : EReal).toReal| ≤ 1
        rw [EReal.toReal_top]; norm_num

theorem w_ansOk : AnsOk wCfg wO w0 wA := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [wA, wQs], by simp [wA, wQs], by simp [wA, wQs],
      fun v _ hv => ?_⟩, fun h => absurd h.2.1 (by simp [wA]),
    fun h => absurd h.2.1 (by simp [wCfg, subRunCfg, subCfg, cmCfg]), fun _ v hv => ?_,
    fun h => absurd h.2.2.1 (by simp [wCfg, subRunCfg, subCfg, cmCfg]), bx8_of_isSome rfl⟩
  · simp only [wA, wQs, Option.some.injEq] at hv
    subst hv
    rw [show (qpIn (preDispS wCfg w0 wA)).ctx = ![1 / 2, 1 / 2] from buildState_qp _]
    refine ⟨w_inStep.mpr ⟨⟨?_, ?_⟩, ?_⟩, w_scale⟩ <;> simp <;> norm_num
  · simp only [qsV, qsE, wA, wQs, Bool.false_eq_true, false_and, ↓reduceIte,
      Option.some.injEq] at hv
    subst hv
    show wA.evT = wEval (wSig.clamp ((dispS wCfg w0 wA).x + ![1 / 2, -1 / 2]))
    rw [w_optS.2.2.2.2.2, w_add, w_clamp_trial]
    rfl

/-- The sub-major's committed point `(½, ½) + (½, -½) = (1, 0)`. -/
def wX1 : Vec wSig.n := (optS wCfg w0 wA).x + ![1 / 2, -1 / 2]

def w1 : DState wSig :=
  commitState wCfg (optS wCfg w0 wA) wA wX1
    (if (vOut wCfg w0 wA).socApplied then wA.socA.seed else (qsE wA).seed) false
    (qsE wA).regionLimited (vOut wCfg w0 wA).ctx (decide ((vOut wCfg w0 wA).v = .acceptH))
    (vOut wCfg w0 wA).F

theorem w_X1 : wX1 = ![1, 0] := by
  rw [wX1, w_optS.1, w_add]

/-- **The sub-major, `ACCEPT/F·COMMIT`, box-conforming** on the sub-driver: the LP's own step to
the wrapper's minimizer `(1, 0)`. -/
theorem wMajor : MajorBox wB wCfg wO (.accept .f .commit) w0 (.cont w1) := by
  obtain ⟨h1, hsoc, hsr, hx, hrc⟩ := vOut_plainS (cfg := wCfg) (s := w0) (a := wA) rfl rfl
    w_notZero rfl
  rw [w_judge] at h1 hrc
  have hC0 : ¬ C0 (optS wCfg w0 wA) wA := by
    rw [C0, w_optS.2.2.2.1]
    rintro (h | h) <;> simp [pushLatch, w0, wA] at h
  have hk : acceptKind wCfg (optS wCfg w0 wA) wA (vOut wCfg w0 wA) = .f := by
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right w_notZero, ite_eq_right (by rw [w_optS.2.2.2.2.1]; simp), h1]
    rfl
  have h := majorBox_acc (B := wB) (O := wO) (xC := wX1) w_ansOk w_popt (by rw [h1]; rfl)
    (by
      rw [hx]
      show Option.map (fun v => wSig.clamp ((optS wCfg w0 wA).x + v)) (some ![1 / 2, -1 / 2]) =
        some wX1
      rw [Option.map_some, w_optS.1, w_add, w_clamp_trial, ← w_X1]) hC0
    ⟨by
      rw [show (buildState (preludeState wCfg w0 wA) wA).x = ![1 / 2, 1 / 2] from w_optS.2.2.2.2.2]
      exact w_build _,
     fun h => (by cases h), fun x ev h => (by cases h), fun x ev h => (by cases h),
     fun ε _ hε _ _ => by
      refine w_inBox.mpr ⟨⟨?_, ?_⟩, ?_⟩ <;> simp [wA] <;> linarith⟩
  rw [hk] at h
  exact h

theorem w1_x : w1.x = ![1, 0] := w_X1

/-! ## 4. The sub-solve chain -/

/-- The sub-solve's rows at `ε = εW` (RESTATED 2026-12-17; was at `ε = 0`). -/
theorem w_subOk : SubOk wB εW wCfg wO :=
  ⟨rfl, by norm_num [wCfg, subRunCfg, subCfg, cmCfg],
    by simp only [boxTol, wCfg, subRunCfg, subCfg, cmCfg]; exact εW_pos.le,
    ⟨εW, 1, w_qpBox εW_pos.le, (mul_one εW).le⟩, w_clamp⟩

theorem w_reach : ReachBox wB wCfg wO w0 w1 := Relation.ReflTransGen.single ⟨_, wMajor⟩

/-- **One sub-solve** from the parent's point `x = ½`, returning `x_r = 1`. -/
theorem w_solve : SubSolve wW wCfg wO (bpt (1 / 2)) (bpt 1) := by
  refine ⟨w0, w1, w1.x, w_init, ⟨w0.x, Or.inl ?_, fun j hj => ?_, Or.inl rfl⟩, w_reach,
    Or.inl rfl, ?_⟩
  · funext i
    show (1 / 2 : ℝ) = min (max (1 / 2) 0) 1
    norm_num
  · fin_cases j
    · exact absurd rfl (hj ⟨0, Nat.one_pos⟩)
    · show (0 : ℝ) ≤ 1 / 2
      norm_num
  · funext _
    show (1 : ℝ) = w1.x 0
    rw [w1_x]; rfl

/-- The escape relation: the probe's escape point is `x = 1`. -/
def escD (_x xe : Vec bxSig.n) : Prop := xe = bpt 1

theorem escD_so3 : SO_3 bxB εW escD := fun _ _ h _ => h ▸ bpt_inBox εW_pos.le zero_le_one le_rfl

/-- The first chain: one sub-solve (at `ε = εW`, RESTATED 2026-12-17). -/
theorem wChain : SubChain wW εW escD (bpt (1 / 2)) (bpt 1) := .solve wCfg wO w_subOk w_solve

/-- The re-solve after the escape: a zero-major sub-solve at the start `(1, 0)`. -/
def wE0 : DState wSig := { w0 with x := ![1, 0], ev := wEval ![1, 0], qp := ![1, 0] }

theorem w_solveE : SubSolve wW wCfg wO (bpt 1) (bpt 1) := by
  refine ⟨wE0, wE0, wE0.x, ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl,
    rfl, rfl, rfl, rfl, rfl⟩, ⟨wE0.x, Or.inl ?_, fun j hj => ?_, Or.inl rfl⟩,
    Relation.ReflTransGen.refl, Or.inl rfl, ?_⟩
  · funext i
    show (1 : ℝ) = min (max 1 0) 1
    norm_num
  · fin_cases j
    · exact absurd rfl (hj ⟨0, Nat.one_pos⟩)
    · show (0 : ℝ) ≤ 0
      exact le_rfl
  · funext _
    rfl

/-- The escape chain: the first solve, the escape to `x = 1`, the re-solve. -/
theorem wEscChain : SubChain wW εW escD (bpt (1 / 2)) (bpt 1) :=
  .escape wChain rfl wCfg wO w_subOk w_solveE

/-! ## 5. The parent run with the recursion -/

/-- The sub-solve's answer as the parent reads it: `x_r = 1` (`f = 1`, `h = 0`, at its own point),
`optimal`, feasibility `0`: RS-7's FEASIBLE resume. One sub-major spent. -/
def dSub : SubOut bxSig :=
  { status := .optimal, xr := some (bpt 1), evr := bxEval (bpt 1), rowsFin := true, objFin := true,
    feasR := rv 0, boxR := rv 0, hR := (bxEval (bpt 1)).h, pricedFeas := rv 0, stalled := false,
    certified := false, stopped := false, r3 := false, noWorse := true, spent := 1, lamE := 0,
    lamI := 0, latch := ⟨false, false, false⟩ }

/-- The parent's `Sub` relation: exactly that answer, at the request from `x = ½` with no
candidate. -/
def subD (i : SubIn bxSig) (o : SubOut bxSig) : Prop :=
  i.x = bpt (1 / 2) ∧ i.cand = none ∧ o = dSub

def dO : Oracles bxSig := bxO bxEval subD

/-- **`SubRefines` holds for the parent's oracle** (by construction: its one answer ends the chain
`wChain`). -/
theorem d_subRefines : SubRefines wW εW escD dO := by
  rintro i o xr ⟨hix, -, rfl⟩ - hxr
  simp only [dSub, Option.some.injEq] at hxr
  subst hxr
  exact ⟨i.x, Or.inl rfl, hix ▸ wChain⟩

theorem d_resumeGate : ResumeGate cmCfg bxQ.ev.h dSub :=
  ⟨rfl, ⟨rfl, rfl⟩, rfl, Or.inl ⟨0, rfl, EReal.coe_le_coe_iff.mpr (by norm_num [cmCfg])⟩⟩

theorem d_resto : restoStep cmCfg bxQ dSub dSub =
    .resumed (resumeState cmCfg (admitState bxQ false dSub) dSub (bpt 1)) := by
  obtain ⟨hr, hi, hsp, -⟩ := bx_Q
  obtain ⟨hE, hB⟩ := bx_notRefused (q := bxQ) (by refine ⟨?_, Or.inl ?_⟩ <;> simp [hr, cmCfg])
    (by rw [hi, hsp]; norm_num [cmCfg])
  have h3 : ¬ (dSub.rowsFin = true ∧ dSub.r3 = true) := by simp [dSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [show dSub.xr = some (bpt 1) from rfl]
  rw [ite_eq_right h3, ite_eq_left d_resumeGate]

def dS3 : DState bxSig :=
  contState (resumeState cmCfg (admitState bxQ false dSub) dSub (bpt 1)) bxA2

/-- **Major 2 of the parent, `LADDER_RESTORATION/RESUMED`**, a feasible resume at `x_r = 1`. -/
theorem d_major2 : MajorBox bxB cmCfg dO (.ladderRestoration .resumed false) bxS2 (.cont dS3) :=
  bx_e2 (bx_ansOkE _ _ _ rfl rfl rfl) bx_pqp2 rfl rfl rfl (bx_noE1 _ _ rfl) (bx_noFF _ rfl)
    ⟨bx_Q.2.2.2.2.2, rfl, rfl⟩ rfl d_resto bx_conform2

theorem d_reach : ReachBox bxB cmCfg dO bxS0 dS3 :=
  ((Relation.ReflTransGen.single ⟨_, bx_major0 subD⟩).tail ⟨_, bx_major1 subD⟩).tail ⟨_, d_major2⟩

/-! ## 6. The P3b theorems applied -/

/-- **Non-vacuity of `subRunCfg_fields`, `sub_no_resume`, `sub_box_reach` and `returned_inBox`**
on the sub-run (RESTATED 2026-12-17, at `ε = εW`). -/
theorem p3b_sub : wCfg.Valid ∧ wCfg.role = .sub ∧ (Leaf.accept .f .commit).resumes = false ∧
    BoxInv wB εW w1 ∧ InBoxε wB εW w1.x := by
  obtain ⟨hv, hrole, -, -⟩ := subRunCfg_fields cm_valid ((1 : ℝ) : Radius) false 97
  have hx0 : InBoxε wB εW w0.x := w_inBox.mpr ⟨⟨by norm_num [w0]; linarith [εW_pos],
    by norm_num [w0]; linarith [εW_pos]⟩, by norm_num [w0]; linarith [εW_pos]⟩
  have hs := sub_box_reach hrole εW_pos.le w_subOk.2.2.1 w_clamp (w_qpBox εW_pos.le)
    w_init hx0 w_reach
  exact ⟨hv, hrole, sub_no_resume hrole (MajorBox.major wMajor), hs,
    returned_inBox hrole εW_pos.le w_clamp (w_qpBox εW_pos.le) hs (Or.inl rfl)⟩

/-- **Non-vacuity of `subChain_inBox`** on both chains, and of `rs19_of_subRefines` (RESTATED
2026-12-17, at `ε = εW`). -/
theorem p3b_chain : InBoxε bxB εW (bpt 1) ∧ InBoxε bxB εW (bpt 1) ∧ RS_19 bxB εW dO := by
  have hx : InBoxε bxB εW (bpt (1 / 2)) := bpt_inBox εW_pos.le (by norm_num) (by norm_num)
  exact ⟨subChain_inBox εW_pos.le w_wrapBox escD_so3 wChain hx,
    subChain_inBox εW_pos.le w_wrapBox escD_so3 wEscChain hx,
    rs19_of_subRefines εW_pos.le w_wrapBox escD_so3 d_subRefines⟩

/-- **Non-vacuity of `box_reach_depth1`**: the parent run with the `Sub` oracle replaced by the
sub-solve chain keeps the invariant at `ε = runTol cmCfg εW 1 = εW` (RESTATED 2026-12-17). -/
theorem p3b_depth1 : BoxInv bxB (runTol cmCfg εW 1) dS3 :=
  box_reach_depth1 (by norm_num [cmCfg]) bx_clamp (bx_qpBox bxEval subD εW_pos.le) w_wrapBox
    (by rw [bx_runTol]; exact escD_so3) (by rw [bx_runTol]; exact d_subRefines) bx_init
    (by rw [bx_runTol]; exact bpt_inBox εW_pos.le le_rfl zero_le_one) d_reach

/-- **Non-vacuity of `wrapBox_head` and `box_reach_depth1_head`** (new, 2026-12-17): the same run
with `WrapBox` discharged from the wrapper's shape `wH`. -/
theorem p3b_depth1_head : WrapBox wH.wrap ∧ BoxInv bxB (runTol cmCfg εW 1) dS3 :=
  ⟨wrapBox_head wH bx_clamp w_clamp,
    box_reach_depth1_head wH (by norm_num [cmCfg]) bx_clamp w_clamp (bx_qpBox bxEval subD εW_pos.le)
      (by rw [bx_runTol]; exact escD_so3) (by rw [bx_runTol]; exact d_subRefines) bx_init
      (by rw [bx_runTol]; exact bpt_inBox εW_pos.le le_rfl zero_le_one) d_reach⟩

end

end SqpDriver

end GlobalizationProofs
