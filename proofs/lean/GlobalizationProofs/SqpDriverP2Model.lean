import GlobalizationProofs.SqpDriverBookPrefix

/-!
# The SQP driver transition model, P2: the rule-5 witnesses (pin ef0cc6796)

Status: **P2. UNREVIEWED** (PROCESS rule 2). Code pin `ef0cc6796` (tag `v0.2.0`). PROCESS rule 5.

Extends the CONTRACT-LEVEL consistency model of `SqpDriverModel` (one variable, ONE equality
row, `f(x) = (1 - 2x)²`, `c(x) = 1 - x`, every evaluation at its own point, `h = |c(x)|`) so that
the hypotheses of every non-vacuous P2 theorem hold on a witness, and applies each theorem to it
(non-vacuity by application). As there, the QP and restoration answers satisfy the oracle contract
and are NOT claimed to be what the real QP engine or sub-solve returns (`pred` is a recorded
reading).

**Witnesses on the `SqpDriverModel` run** (`cmCfg`, `Δmin = 1/100`, `Δinit = 1`, `Δmax = 10`):
* P2-R: `radius_ge_min_reach` on `cm_reach` (`p2_radius`).
* P2-B: `book_step` on the three majors (`p2_book_step`, a non-commit non-resume, a commit, a
  resume); `entries_le_max_reach` (`p2_entries`); the approved prefix forms (correction 26)
  `book_isSolveRun_prefix` and `resume_count_le_max_prefix` on the three-major run
  (`p2_book_prefix`).
* The run-length bound `cont_run_length_le` (correction 24) on the three-major run and on the
  `cmCfgT` stay run below (`p2_run_length`).
* P2-R2: `rollback_armed_only_by_commit` on the commit major 1, `rollback_some_started` on
  `Reach cmS0 cmS2` (`p2_rollback_armed`); `rollback_retracts_first` and `rollback_rej` on a
  fourth major from `cmS2`: `ROLLBACK/MEASURE` (`cm_majorRb`, `p2_rollback`). DEGENERATE in one
  reading: its `kf = false` (a non-finite KKT measurement) is a RECORDED reading that this smooth
  problem at `x = ½` would not produce; everything else (the armed snapshot of the commit, its
  radius `½` off the floor, no watch) is the run's own state.
* P2-S3: `rej_reset_commit_resume` on the commit and the resume (`p2_rej_reset`).
* P2-hs: `zero_commit_width_untouched` on a standalone zero-step commit (`cm_majorZ`,
  `p2_zero`) at `x = 1`, the feasible set's only point (`c(1) = 0`), where the linearised QP's
  step is `p = 0`: a started state with no watch (`cmZ`, the funnel of `cmS1`). Standalone: `cmZ`
  is not shown reachable from `cmS0`.

**Witnesses on a second configuration** `cmCfgT` (`cmCfg` with `Δinit = +∞`, `Δmax = 1/64`,
`max_iter = 2`), from its initial state `cmT0` (`x = 0`, `Δ = +∞`, `Init`):
* major T0, `REJECT_SHRINK/ARMIJO` (X1) at `Δ = +∞` (the step `p = 1` fits an infinite radius;
  the same trial as major 0 of `SqpDriverModel`): `Δ := shrunk(+∞) = Δmax = 1/64`, AT THE FLOOR
  (`(1/64)·½ = 1/128 < 1/100`);
* from `cmT1`, major T1, `ROUTED_RUNG/COLD` (F2): a failed QP (`numError` with a step, `p = 1/64`
  inside the radius, retryable), no shrink (`cuts = false`), warm data, so the fresh rung is
  `cold`; the radius is kept at the floor;
* from `cmT1` with other answers, major T1', `FLOOR_RESTORATION/REFUSED` (X2): the step
  `p = -1/64` (inside the radius) gives the trial `x = -1/64`, `f = (33/32)²`, `h = 65/64`, an
  Armijo reject at the floor; `within = false`, so no floor exit; restoration is refused by the
  budget (RS-2: `max_iter = 2 ≤ iter + 1 = 2`).
These give: `stay_run_bounded_sharp` / `stay_run_bounded` on the two-major stay run T0, T1 from
`Δ₀ = +∞` (an X1 run, a rung, the floor, the `[Δ₀ = ⊤]` term; `p2_stay`); `rung_fresh`,
`rung_at_floor` on T1 (`p2_rung`); `rejectShrink_frame` on T0, `reject_floor_split` on T0 and
T1' (`p2_reject`); `se1_request_or_floorExit` on the route T0, T1' (`p2_se1`: the route ends in
the REQUEST at `k = 1`). For `se1` the hypothesis `hroute` holds here BY CONSTRUCTION of this
two-major route; that says nothing about the code, where `hroute` is EMPIRICAL and
ORACLE-DEPENDENT (the EL NOT-promised list).

**A `FLOOR_EXIT_REJECT` route on `cmCfgT`** (correction 26), from a second initial state `cmU0`
(`x = 1`, the feasible set's only point: `f = 1`, `h = |c(1)| = 0`; `Δ = +∞`; `Init`, which fixes
the counters and flags, not the point):
* major U0, `REJECT_SHRINK/ARMIJO` (X1) at `Δ = +∞`: the step `p = 1` (`pred = 1`), the trial
  `x = 2`, `f = 9`, `h = 1`, an Armijo reject; `Δ := Δmax = 1/64`, at the floor;
* from `cmU1`, major U1, `FLOOR_EXIT_REJECT` (T13): the step `p = 1/64` (on the radius),
  `pred = 0`, the trial `x = 65/64`, `f = (33/32)²`, `h = 1/64`: an Armijo reject (`h = 0` at
  the iterate, so `δ·h² = 0 ≤ pred` puts the step on the Armijo test, which `f` rising fails);
  `within = true` (the gates' reading at `h = 0`) and `pred = 0 ≤ 100·ε·max(1, |f|)`, so the
  floor exit fires.
These give `se1_request_or_floorExit` with its OTHER conclusion (`p2_se1_floorExit`: the route
ends in the floor exit at `k = 1`; `hroute` holds by construction, as for `p2_se1`), and
`reject_floor_split` at T13 (`p2_floorExit`). DEGENERATE in the QP readings: at `x = 1` the
linearised row `c(1) - p = 0` forces `p = 0`, so the steps `p = 1` and `p = 1/64` are
contract-level answers that `cmO.qp` admits and the real linearised QP would not return (it
returns the zero step, as at `cm_majorZ`), and `pred = 0` is a recorded reading. The state, the
evaluations (each at its own point), the radius and the `within` reading are the run's own.

**NOT exercised** (rule 5), with the reason:
* `accept_between_resumes_prefix`: needs two resumes in one run (the run has one).
* `entries_counts_admissions`: needs an EXITED restoration (none in the witnesses: the
  restorations are one resume and one refusal).
* A shrink rung (R1), `LADDER_RUNG` (E1), an X1 run longer than one major, a stay run that halves
  more than once: the count `stay_run_bounded_sharp` bounds is exercised only at length 2. On
  `cmCfgT` the first halving lands at `Δmax = 1/64`, already at the floor, so no run there halves
  twice or takes a shrink rung after an X1; that needs another configuration.
* The sharp case of `cont_run_length_le`: neither run reaches `iter = maxIter` and then takes a
  `ROLLBACK/MEASURE` (the `+1`).
* `FLOOR_EXIT_REJECT` off the degenerate QP readings above.
* `rollback_retracts_first` at `/SUBPROBLEM`, and at a state whose funnel is judged at the
  rollback (`cmS2`'s funnel is the committed one); `zero_commit_width_untouched` reached by a run.
* Everything `SqpDriverModel` lists, apart from the items above.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); exact ℝ halving (FP-1); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

/-! ## 1. Helpers over any configuration of the model's signature -/

theorem prelude_id_of (cfg : Cfg) (q : DState cmSig) (a : Ans cmSig) (hst : q.started = true)
    (hfs : q.fs = none) (hp : a.polish = none) : preludeState cfg q a = q := by
  cases q
  simp only at hst hfs
  subst hst hfs
  simp only [preludeState, seedState, watchState, hp, ite_true]
  rfl

theorem optS_fields_of (cfg : Cfg) (q : DState cmSig) (a : Ans cmSig)
    (hpre : preludeState cfg q a = q) (hb : a.b2 = none) :
    (optS cfg q a).funnel = q.funnel ∧ (optS cfg q a).ev = q.ev ∧
      (optS cfg q a).fs = q.fs ∧ (optS cfg q a).latch = q.latch ∧
      (optS cfg q a).x = q.x ∧ (optS cfg q a).iter = q.iter ∧
      (optS cfg q a).spentResto = q.spentResto ∧ (optS cfg q a).resto = q.resto ∧
      (optS cfg q a).stepsAccepted = q.stepsAccepted ∧ (optS cfg q a).started = q.started ∧
      (optS cfg q a).Δ = q.Δ ∧ (dispS cfg q a).x = q.x ∧ (dispS cfg q a).fp = q.fp ∧
      (dispS cfg q a).qpFail = q.qpFail ∧ (dispS cfg q a).Δ = q.Δ := by
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, hpre, buildState, hb]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem ptest_of (cfg : Cfg) (s : DState cmSig) (a : Ans cmSig) (hkf : a.kf = true)
    (hc : a.converged = false) (hl : (preludeState cfg s a).latch.intr = false)
    (ht : a.token = false) (hlim : a.limit = none)
    (hit : (preludeState cfg s a).iter + (preludeState cfg s a).spentResto < cfg.maxIter) :
    Ptest cfg (preludeState cfg s a) a := by
  refine ⟨hkf, ?_⟩
  rintro (h | ⟨-, h | h⟩ | h | h)
  · rw [hc] at h; cases h
  · rw [hl] at h; cases h
  · rw [ht] at h; cases h
  · rw [hlim] at h; cases h
  · exact absurd h (Nat.not_le.mpr hit)

theorem evT_of (cfg : Cfg) (q : DState cmSig) (a : Ans cmSig) (r r' : ℝ)
    (hx : (dispS cfg q a).x = pt r) (hq : (qsE a).p = some (pt r'))
    (he : a.evT = cmEval (pt (r + r'))) :
    ∀ v, (qsE a).p = some v → cmO.ev .values ((dispS cfg q a).x + v) a.evT := by
  intro v hv
  rw [hq, Option.some.injEq] at hv
  subst hv
  show a.evT = cmEval ((dispS cfg q a).x + pt r')
  rw [hx, pt_add]; exact he

/-- With the SOC off and the main role, a zero step that is not an elastic exhaustion is an
unjudged f-accept. -/
theorem vOut_zero {σ : Sig} {cfg : Cfg} {s : DState σ} {a : Ans σ} (hsoc : cfg.soc = false)
    (hrole : cfg.role = .main) (hZ : ZeroStep cfg (qsE a)) (hel : elasticApplied a = false) :
    (vOut cfg s a).v = .acceptF ∧ (vOut cfg s a).socApplied = false ∧
      (vOut cfg s a).srAdmitted = false ∧
      (vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v) := by
  have hR : ¬ socRanP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.1.2.1; rw [hsoc] at this; cases this
  have hA : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hR h.1
  have hG : ¬ srGateP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.2.2.2.1; rw [hrole] at this; cases this
  have hAd : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hG h.1.1
  have hF : (firstV cfg (preludeState cfg s a) (optS cfg s a) a).1 = .acceptF := by
    rw [firstV, ite_eq_right (fun h => by rw [hel] at h; exact absurd h.2.1 (by simp)),
      ite_eq_left hZ]
  refine ⟨?_, ?_, ?_, ?_⟩
  · rw [vOut, pipe_v, ite_eq_right hAd, v2Of, ite_eq_right hA, v1, ite_eq_right (by rw [hF]; simp),
      hF]
  · rw [vOut, pipe_soc, decide_eq_false hA]
  · rw [vOut, pipe_sr, decide_eq_false hAd]
  · rw [vOut, pipe_xT, ite_eq_right hAd, ite_eq_right hA]

/-- An `AnsOk` with `kf = false`: no oracle is read. -/
theorem ansOk_of_kf {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}
    (hkf : a.kf = false) : AnsOk cfg O s a := by
  have hP : ¬ Ptest cfg (preludeState cfg s a) a := fun h => by have := h.1; rw [hkf] at this; cases this
  exact ⟨fun h => absurd h hP, fun h => absurd h.1 hP, fun h => absurd h.1.1 hP,
    fun h => absurd h.1.1.1 hP, fun h => absurd h.1.1 hP, fun h => absurd h.1.1.1.1 hP⟩

/-! ## 2. Witnesses on the `SqpDriverModel` run -/

theorem cm_reach2 : Reach cmCfg cmO cmS0 cmS2 :=
  (Relation.ReflTransGen.single ⟨_, cm_major0⟩).tail ⟨_, cm_major1⟩

theorem cm_rb_some : cmS2.rollback.isSome = true := rfl

/-- **P2-R on the run** (`radius_ge_min_reach`). -/
theorem p2_radius : ((cmCfg.Δmin : ℝ) : Radius) ≤ cmS3.Δ :=
  radius_ge_min_reach cm_valid cm_init cm_reach

/-- **P2-B on the run** (`book_step` at a reject, a commit and a resume; `entries_le_max_reach`). -/
theorem p2_book_step :
    cmS1.book = cmS0.book ∧ cmS2.book = ⟨cmS1.book.entries, cmS1.book.accepted + 1,
      cmS1.book.acceptedAtResume⟩ ∧
    cmS3.book = ⟨cmS2.book.entries + 1, cmS2.book.accepted, cmS2.book.accepted⟩ := by
  refine ⟨?_, ?_, ?_⟩
  · rcases book_step cm_major0 with ⟨-, -, h⟩ | ⟨-, h⟩ | ⟨e, -⟩
    · cases h
    · cases h
    · exact e
  · rcases book_step cm_major1 with ⟨-, -, h⟩ | ⟨e, -⟩ | ⟨-, -, h⟩
    · cases h
    · exact e
    · cases h
  · rcases book_step cm_major2 with ⟨e, -⟩ | ⟨-, h⟩ | ⟨-, h, -⟩
    · exact e
    · cases h
    · cases h

theorem p2_entries : cmS3.resto.entries ≤ cmCfg.maxEntries := entries_le_max_reach cm_init cm_reach

/-- The run as a sequence. -/
def cmSeq : ℕ → DState cmSig
  | 0 => cmS0
  | 1 => cmS1
  | 2 => cmS2
  | _ => cmS3

def cmLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | 1 => .accept .f .commit
  | _ => .ladderRestoration .resumed false

theorem cm_run3 : ∀ k < 3, Major cmCfg cmO (cmLeaf k) (cmSeq k) (.cont (cmSeq (k + 1))) := by
  intro k hk
  interval_cases k
  exacts [cm_major0, cm_major1, cm_major2]

/-- **P2-B prefix forms on the run** (correction 24). -/
theorem p2_book_prefix :
    SqpRestorationGuards.IsSolveRun cmCfg.maxEntries (fun k => (cmSeq (min k 3)).book) ∧
      ((Finset.range 3).filter (fun k => (cmLeaf k).resumes = true)).card ≤ cmCfg.maxEntries :=
  ⟨book_isSolveRun_prefix cm_run3, resume_count_le_max_prefix cm_run3 rfl⟩

/-- **P2-S3 on the run** (`rej_reset_commit_resume` at the commit and the resume). -/
theorem p2_rej_reset : (cmS2.rej = 0 ∧ cmS2.counted = 0) ∧ (cmS3.rej = 0 ∧ cmS3.counted = 0) :=
  ⟨rej_reset_commit_resume cm_major1 (Or.inl rfl), rej_reset_commit_resume cm_major2 (Or.inr rfl)⟩

/-- **P2-R2 on the run** (`rollback_armed_only_by_commit` at the commit, `rollback_some_started`
on `Reach cmS0 cmS2`). -/
theorem p2_rollback_armed :
    (Leaf.accept .f .commit).commits = true ∧ cmS2.started = true :=
  ⟨rollback_armed_only_by_commit cm_major1 cm_rb_some,
    rollback_some_started cm_init cm_reach2 cm_rb_some⟩

/-- The answers of the rollback major: `kf = false` (a RECORDED reading; degenerate, see the
module header). -/
def cmArb : Ans cmSig := { cmA0 with kf := false }

/-- The snapshot the commit at major 1 armed. -/
def cmSnap : Snap cmSig := (cmS2.rollback).get cm_rb_some

theorem cmS2_rollback : cmS2.rollback = some cmSnap := rfl

theorem cmSnap_Δ : cmSnap.Δ = ((1 / 2 : ℝ) : Radius) := by
  show (optS cmCfg cmS1 cmA1).Δ = _
  rw [(cm_optS_fields cmS1 cmA1 cm_prelude1 rfl).2.2.2.2.2.2.2.2.2.2]
  exact cm_S1.2.2.2.2.2.2.2.2.2.2

/-- **A fourth major from `cmS2`: `ROLLBACK/MEASURE`** (N1). -/
theorem cm_majorRb : Major cmCfg cmO (.rollback .measure) cmS2
    (.cont (contState (rollbackState cmCfg cmSnap () cmS2) cmArb)) := by
  refine major_rollbackMeasure_iff.mpr ⟨cmArb, cmSnap, (), ansOk_of_kf rfl, rfl, rfl,
    ⟨cmSnap, rfl, cm_S2.2.2.2.2.2.2.1, ?_⟩, rfl⟩
  rintro ⟨r, hr, hlt⟩
  rw [cmSnap_Δ] at hr
  have : r = 1 / 2 := (WithTop.coe_inj.mp hr).symm
  subst this; norm_num [cmCfg] at hlt

/-- **P2-R2 and P2-S3 at the rollback** (`rollback_retracts_first`, `rollback_rej`). -/
theorem p2_rollback :
    (∃ s', Outcome.cont (contState (rollbackState cmCfg cmSnap () cmS2) cmArb) = .cont s' ∧
      s'.funnel.toF = SqpRetraction.retract cmS2.funnel.toF) ∧
    ∃ r, cmS2.rollback = some r ∧
      (contState (rollbackState cmCfg cmSnap () cmS2) cmArb).rej = r.rej + 1 ∧
      (contState (rollbackState cmCfg cmSnap () cmS2) cmArb).counted = r.counted :=
  ⟨rollback_retracts_first cm_S2.2.2.2.2.2.1 cm_majorRb, rollback_rej cm_majorRb⟩

/-- The zero-step state: `x = 1` (`f = 1`, `h = |c(1)| = 0`), the funnel and counters of `cmS1`. -/
def cmZ : DState cmSig := { cmS1 with x := pt 1, ev := cmVals 1 0 }

/-- The zero QP step (optimal, not region-limited). -/
def cmQsZero : QpOut cmSig := { cmQsOpt 0 with regionLimited := false }

/-- The answers at `cmZ`: the zero step, the trial and the refreshed bundle at `x = 1 + 0`. -/
def cmAZ : Ans cmSig := { cmA0 with qs := cmQsZero, evT := cmVals 1 0, evC := cmVals 1 0 }

theorem cmZ_fields : cmZ.started = true ∧ cmZ.fs = none ∧ cmZ.latch.intr = false ∧
    cmZ.iter = 1 ∧ cmZ.spentResto = 0 := by
  obtain ⟨h1, h2, -, h4, h5, h6, -⟩ := cm_S1
  exact ⟨h1, h2, h6, h4, h5⟩

theorem cm_zero : ZeroStep cmCfg (qsE cmAZ) := by
  refine ⟨rfl, pt 0, rfl, ?_⟩
  have h0 : ‖(pt 0 : Vec cmSig.n)‖ = 0 := by
    show ‖(0 : Fin 1 → ℝ)‖ = 0
    exact norm_zero
  rw [h0]; norm_num [cmCfg]

theorem cm_preludeZ : preludeState cmCfg cmZ cmAZ = cmZ :=
  prelude_id_of _ _ _ cmZ_fields.1 cmZ_fields.2.1 rfl

/-- **A standalone zero-step commit: `ACCEPT/ZERO·COMMIT`** (A4) at `cmZ`. -/
theorem cm_majorZ : ∃ s', Major cmCfg cmO (.accept .zero .commit) cmZ (.cont s') := by
  obtain ⟨-, -, hfs, hlat, hx, hit, hsp, -⟩ := optS_fields_of cmCfg cmZ cmAZ cm_preludeZ rfl
  obtain ⟨-, -, -, -, -, -, -, -, -, -, -, hdx, -⟩ :=
    optS_fields_of cmCfg cmZ cmAZ cm_preludeZ rfl
  obtain ⟨hv, hsoc, hsr, hxT⟩ := vOut_zero (cfg := cmCfg) (s := cmZ) (a := cmAZ) rfl rfl cm_zero rfl
  obtain ⟨hst, hfsZ, hl, hi, hs⟩ := cmZ_fields
  have hP0 : Popt0 cmCfg cmZ cmAZ := by
    refine ⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
    · rw [cm_preludeZ]; exact hl
    · rw [cm_preludeZ, hi, hs]; norm_num [cmCfg]
  have hP : Popt cmCfg cmZ cmAZ := ⟨hP0, fun h => by simp [cmAZ, cmA0] at h⟩
  have hok : AnsOk cmCfg cmO cmZ cmAZ := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAZ, cmQsZero, cmQsOpt], by
      simp [cmAZ, cmQsZero, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmAZ, cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
      fun _ => evT_of cmCfg cmZ cmAZ 1 0 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg])⟩
    · rw [hdx]; rfl
    · rw [cmEval_pt]; norm_num [cmAZ, cmF, cmC]
  have hC0 : ¬ C0 (optS cmCfg cmZ cmAZ) cmAZ := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, hl, cmAZ, cmA0] at h
    · simp [cmAZ, cmA0] at h
  have hk : acceptKind cmCfg (optS cmCfg cmZ cmAZ) cmAZ (vOut cmCfg cmZ cmAZ) = .zero := by
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp), ite_eq_left cm_zero]
  exact ⟨_, major_accept_iff.mpr ⟨cmAZ, _, hok, hP, by rw [hv]; rfl, hxT.trans rfl,
    by rw [ite_eq_right hC0], hk.symm, rfl⟩⟩

/-- **P2-hs on the zero-step commit** (`zero_commit_width_untouched`). -/
theorem p2_zero : ∃ s', Major cmCfg cmO (.accept .zero .commit) cmZ (.cont s') ∧
    s'.funnel.τ = cmZ.funnel.τ ∧ s'.funnel.judged = false := by
  obtain ⟨s', h⟩ := cm_majorZ
  exact ⟨s', h, zero_commit_width_untouched cmZ_fields.1 cmZ_fields.2.1 h⟩

/-! ## 3. Witnesses on `cmCfgT` (`Δinit = +∞`, `Δmax = 1/64`, `max_iter = 2`) -/

/-- `cmCfg` with an infinite initial radius, `Δmax = 1/64` (so `Δmax` is at the floor:
`(1/64)·½ < 1/100`), and `max_iter = 2`. -/
def cmCfgT : Cfg := { cmCfg with Δinit := ⊤, Δmax := ((1 / 64 : ℝ) : Radius), maxIter := 2 }

theorem cmT_valid : cmCfgT.Valid :=
  ⟨by norm_num [cmCfgT, cmCfg], le_top, WithTop.coe_le_coe.mpr (by norm_num [cmCfgT, cmCfg]),
    fun h => absurd h (lt_irrefl _)⟩

theorem cmT_Δmax : cmCfgT.Δmax < ⊤ := WithTop.coe_lt_top _

/-- The initial state at `Δ = +∞` (`Δinit`). -/
def cmT0 : DState cmSig := { cmS0 with Δ := ⊤ }

theorem cmT_init : Init cmCfgT cmT0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem cmT_optS0 : optS cmCfgT cmT0 cmA0 =
    { cmT0 with funnel := ⟨100, 100, false, true, false⟩, started := true, stale := false,
                qpFail := 0, rungs := ∅, pending := none, fp := none, rollback := none } := by
  simp [optS, optState, dispS, preDispS, dispatchState, qpState, buildState, preludeState,
    watchState, seedState, cmT0, cmS0, cmA0, cmCfgT, cmCfg, cmK, FunnelSt.reset, cmVals, Rd.toR]
  norm_num

theorem cmT_prelude0 : preludeState cmCfgT cmT0 cmA0 =
    { cmT0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, cmT0, cmS0, cmA0, cmCfgT, cmCfg, cmK,
    FunnelSt.reset, cmVals, Rd.toR]
  norm_num

theorem cmT_judge0 :
    judge cmCfgT.K (optS cmCfgT cmT0 cmA0).funnel
        (mainCtx (preludeState cmCfgT cmT0 cmA0) (optS cmCfgT cmT0 cmA0) cmA0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  rw [cmT_optS0, cmT_prelude0]
  simp [judge, mainCtx, cmT0, cmS0, cmA0, cmVals, qsE, cmQsOpt, cmCfgT, cmCfg, cmK]
  norm_num

theorem cmT_vOut0 : (vOut cmCfgT cmT0 cmA0).v = .reject ∧ (vOut cmCfgT cmT0 cmA0).rc = .armijo ∧
    (vOut cmCfgT cmT0 cmA0).F = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨h1, h2, h3, -⟩ := vOut_plain (cfg := cmCfgT) (s := cmT0) (a := cmA0) rfl rfl
    (fun hz => by have := hz.1; simp [qsE, cmA0, cmQsOpt] at this) rfl
  rw [h1, h2, h3, cmT_judge0]
  exact ⟨rfl, rfl, rfl⟩

/-- **Major T0: `REJECT_SHRINK/ARMIJO` at `Δ = +∞`** (X1; `Δ := shrunk(+∞) = Δmax`). -/
def cmT1 : DState cmSig := contState (shrinkState cmCfgT cmT0 cmA0) cmA0

theorem cmT_major0 : Major cmCfgT cmO (.rejectShrink .armijo false) cmT0 (.cont cmT1) := by
  obtain ⟨hv, hrc, -⟩ := cmT_vOut0
  have hok : AnsOk cmCfgT cmO cmT0 cmA0 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA0, cmQsOpt], by simp [cmA0, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmA0]), fun h => absurd h.2.1 (by simp [cmCfgT, cmCfg]),
      fun _ => evT_of cmCfgT cmT0 cmA0 0 1 ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg])⟩
    · show (optS cmCfgT cmT0 cmA0).x = pt 0
      rw [cmT_optS0]; rfl
    · rw [cmEval_pt]; norm_num [cmA0, cmF, cmC]
  have hP : Popt cmCfgT cmT0 cmA0 := by
    refine ⟨⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
    · rw [cmT_prelude0]; rfl
    · rw [cmT_prelude0]; simp [cmT0, cmS0, cmCfgT]
    · rintro ⟨-, h, -⟩; cases h
  refine major_rejectShrink_iff.mpr ⟨cmA0, hok, hP, hv, ?_, hrc.symm, rfl, rfl⟩
  rw [cmT_optS0]
  rintro ⟨r, hr, -⟩
  exact WithTop.top_ne_coe hr

theorem cmT_S1 : cmT1.started = true ∧ cmT1.fs = none ∧
    cmT1.funnel = ⟨100, 100, true, true, false⟩ ∧ cmT1.iter = 1 ∧ cmT1.spentResto = 0 ∧
    cmT1.latch.intr = false ∧ cmT1.ev = cmVals 1 1 ∧ cmT1.x = pt 0 ∧
    cmT1.Δ = ((1 / 64 : ℝ) : Radius) ∧ cmT1.rungs = ∅ ∧ cmT1.fp = none ∧ cmT1.qpFail = 0 := by
  have h3 := cmT_vOut0.2.2
  simp only [cmT1, contState, shrinkState, rejS, h3]
  rw [cmT_optS0]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> trivial

/-- `Δ = Δmax = 1/64` is at the floor. -/
theorem cmT_floor : shrinkHitsFloor cmCfgT.Δmin cmT1.Δ :=
  ⟨1 / 64, cmT_S1.2.2.2.2.2.2.2.2.1, by norm_num [cmCfgT, cmCfg]⟩

theorem cmT_prelude1 (a : Ans cmSig) (hp : a.polish = none) : preludeState cmCfgT cmT1 a = cmT1 :=
  prelude_id_of _ _ _ cmT_S1.1 cmT_S1.2.1 hp

/-- The failed QP at `cmT1`: `numError` with the step `p = 1/64` (inside the radius). -/
def cmQsR : QpOut cmSig := { cmQsOpt (1 / 64) with status := .numError }

/-- Major T1's answers: the failed QP, inside the feasibility box (retryable), warm data. -/
def cmAR : Ans cmSig := { cmA0 with qs := cmQsR, inBoxTol := true, warmNonempty := true }

def cmT2 : DState cmSig :=
  contState (takeRung cmCfgT .cold cmQsR none (routedState cmCfgT cmT1 cmAR)) cmAR

/-- **Major T1: `ROUTED_RUNG/COLD`** (F2) at the floor. -/
theorem cmT_major1 : Major cmCfgT cmO (.routedRung .cold false) cmT1 (.cont cmT2) := by
  obtain ⟨-, -, -, -, -, hit, hsp, -, -, -, -, -, hfp, hqf, -⟩ :=
    optS_fields_of cmCfgT cmT1 cmAR (cmT_prelude1 _ rfl) rfl
  obtain ⟨-, -, -, hi, hs, hl, -, -, -, hR, hfp1, hq1⟩ := cmT_S1
  have hpqp : Pqp cmCfgT (preludeState cmCfgT cmT1 cmAR) cmAR := by
    refine ⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩
    · rw [cmT_prelude1 _ rfl]; exact hl
    · rw [cmT_prelude1 _ rfl, hi, hs]; norm_num [cmCfgT]
  have hnot : (qsE cmAR).status ≠ .optimal := by simp [qsE, cmAR, cmA0, cmQsR]
  have hok : AnsOk cmCfgT cmO cmT1 cmAR := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAR, cmQsR], by simp [cmAR, cmQsR, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmAR, cmA0]),
      fun h => absurd h.2.1 (by simp [cmCfgT, cmCfg]),
      fun h => absurd h.2.2 hnot, fun h => absurd h.1.1.2.2 hnot⟩
  have hF1 : ¬ F1g cmCfgT cmT1 cmAR := fun h => by
    have := h.1.1.1; simp [cmCfgT, cmCfg] at this
  have hRO : RO cmCfgT cmT1 cmAR := by
    refine ⟨?_, ⟨Or.inl rfl, rfl, rfl⟩⟩
    rw [hqf, hq1]; norm_num [cmCfgT, cmCfg]
  have hr : nextRung (dispS cmCfgT cmT1 cmAR) cmAR.qs cmAR = some .cold := by
    simp [nextRung, chooseRung, dispS_rungs, hR, cmAR, cmQsR, cmQsOpt]
  refine major_routedRung_iff.mpr ⟨cmAR, hok, ⟨⟨hpqp, Or.inl rfl, hnot⟩, by simp [cmCfgT, cmCfg],
    hF1⟩, hRO, hr, by simp, ?_, rfl⟩
  rw [hfp, hfp1]; simp

/-- Major T1' answers: the step `p = -1/64` (inside the radius); the trial at `x = -1/64`:
`f = (33/32)²`, `h = 65/64`. -/
def cmAF : Ans cmSig :=
  { cmA0 with qs := cmQsOpt (-1 / 64), evT := cmVals (1089 / 1024) (65 / 64) }

theorem cmT_judgeF :
    judge cmCfgT.K (optS cmCfgT cmT1 cmAF).funnel
        (mainCtx (preludeState cmCfgT cmT1 cmAF) (optS cmCfgT cmT1 cmAF) cmAF) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfgT cmT1 cmAF (cmT_prelude1 _ rfl) rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cmT_S1
  simp only [mainCtx, hF, hE, cmT_prelude1 cmAF rfl, hfun, hev]
  simp [judge, cmAF, cmA0, cmVals, qsE, cmQsOpt, cmCfgT, cmCfg, cmK]
  norm_num

/-- **Major T1': `FLOOR_RESTORATION/REFUSED`** (X2) at the floor: an Armijo reject, no floor exit
(`within = false`), restoration refused by the budget (RS-2). -/
theorem cmT_majorF : ∃ q, Major cmCfgT cmO (.floorRestoration .refused) cmT1
    (restoOutcome cmAF .restorationQp (.refused q)) := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfgT) (s := cmT1) (a := cmAF) rfl rfl
    (fun hz => by have := hz.1; simp [qsE, cmAF, cmA0, cmQsOpt] at this) rfl
  rw [cmT_judgeF] at h1
  obtain ⟨-, -, -, -, -, hit, hsp, -, -, -, hΔ, hdx, -⟩ :=
    optS_fields_of cmCfgT cmT1 cmAF (cmT_prelude1 _ rfl) rfl
  obtain ⟨-, -, -, hi, hs, hl, -, hx1, -⟩ := cmT_S1
  have hP0 : Popt0 cmCfgT cmT1 cmAF := by
    refine ⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
    · rw [cmT_prelude1 _ rfl]; exact hl
    · rw [cmT_prelude1 _ rfl, hi, hs]; norm_num [cmCfgT]
  have hP : Popt cmCfgT cmT1 cmAF := ⟨hP0, fun h => by simp [cmAF, cmA0] at h⟩
  have hok : AnsOk cmCfgT cmO cmT1 cmAF := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAF, cmQsOpt], by simp [cmAF, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmAF, cmA0]), fun h => absurd h.2.1 (by simp [cmCfgT, cmCfg]),
      fun _ => evT_of cmCfgT cmT1 cmAF 0 (-1 / 64) ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg])⟩
    · rw [hdx, hx1]
    · rw [cmEval_pt]; norm_num [cmAF, cmF, cmC, cmVals]
  have hB : RefuseBudget cmCfgT (rejS cmCfgT cmT1 cmAF) := by
    show cmCfgT.maxIter ≤ (optS cmCfgT cmT1 cmAF).iter + 1 + (optS cmCfgT cmT1 cmAF).spentResto
    rw [hit, hsp, hi, hs]; norm_num [cmCfgT]
  refine ⟨_, major_floorRestoration_iff.mpr ⟨cmAF, _, hok, hP, h1, ?_, ?_,
    ⟨cmSub, cmSub, restoStep_refuse (Or.inr hB), fun h => absurd hB h.2, fun _ => cm_subOk _⟩,
    rfl, rfl⟩⟩
  · rw [hΔ]; exact cmT_floor
  · rintro ⟨h, -⟩; simp [cmAF, cmA0] at h

/-! ## 4. The P2-ST2 / P2-SE1 theorems applied -/

def cmTSeq : ℕ → DState cmSig
  | 0 => cmT0
  | 1 => cmT1
  | _ => cmT2

def cmTLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | _ => .routedRung .cold false

theorem cmT_stayRun : ∀ k < 2, Major cmCfgT cmO (cmTLeaf k) (cmTSeq k) (.cont (cmTSeq (k + 1))) ∧
    ((cmTLeaf k).label = .REJECT_SHRINK ∨ (cmTLeaf k).label = .ROUTED_RUNG ∨
      (cmTLeaf k).label = .LADDER_RUNG) := by
  intro k hk
  interval_cases k
  · exact ⟨cmT_major0, Or.inl rfl⟩
  · exact ⟨cmT_major1, Or.inr (Or.inl rfl)⟩

/-- **P2-ST2 on a stay run from `Δ₀ = +∞`** (an X1, then a rung at the floor):
`stay_run_bounded_sharp` and `stay_run_bounded` at `N = 2`. -/
theorem p2_stay :
    2 ≤ 4 * (⌊Real.logb 2 (effRadius cmCfgT (cmTSeq 0).Δ / cmCfgT.Δmin)⌋₊ +
        (if (cmTSeq 0).Δ = ⊤ then 1 else 0)) + 3 ∧
      2 ≤ 5 * (⌈Real.logb 2 (effRadius cmCfgT (cmTSeq 0).Δ / cmCfgT.Δmin)⌉₊ + 2) ∧
      (cmTSeq 0).Δ = ⊤ :=
  ⟨stay_run_bounded_sharp cmT_valid cmT_Δmax cmTSeq cmTLeaf 2 cmT_stayRun,
    stay_run_bounded cmT_valid cmT_Δmax cmTSeq cmTLeaf 2 cmT_stayRun, rfl⟩

/-- **P2-ST2 on the rung at the floor** (`rung_fresh`, `rung_at_floor`). -/
theorem p2_rung : (Rung.cold ∉ cmT1.rungs ∧ cmT2.rungs = insert .cold cmT1.rungs) ∧
    (Rung.cold ≠ .shrink ∧ cmT2.Δ = cmT1.Δ) :=
  ⟨rung_fresh cmT_major1 (Or.inr ⟨false, rfl⟩),
    rung_at_floor cmT_major1 (Or.inr ⟨false, rfl⟩) cmT_floor⟩

/-- **P2-SE1 on the reject branch** (`rejectShrink_frame` at `Δ = +∞`; `reject_floor_split` off
and at the floor). -/
theorem p2_reject :
    (cmT1.book = cmT0.book ∧ cmT1.Δ = shrunk cmCfgT.Δmax cmT0.Δ ∧
        ¬ shrinkHitsFloor cmCfgT.Δmin cmT0.Δ) ∧
      ((Leaf.rejectShrink .armijo false).label = .REJECT_SHRINK ↔
        ¬ shrinkHitsFloor cmCfgT.Δmin cmT0.Δ) ∧
      ((Leaf.floorRestoration .refused).label = .REJECT_SHRINK ↔
        ¬ shrinkHitsFloor cmCfgT.Δmin cmT1.Δ) := by
  obtain ⟨q, hq⟩ := cmT_majorF
  exact ⟨rejectShrink_frame cmT_major0, reject_floor_split cmT_major0 (Or.inl rfl),
    reject_floor_split hq (Or.inr (Or.inr rfl))⟩

/-- The route of P2-SE1: an X1 at `+∞`, then the floor request. -/
def cmTRouteLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | _ => .floorRestoration .refused

def cmTRouteSeq : ℕ → DState cmSig
  | 0 => cmT0
  | _ => cmT1

/-- **P2-SE1 applied** (`se1_request_or_floorExit`, a CONDITIONAL SCHEMA): on this route its
`hroute` holds by construction (a fact about this two-major witness only; in the code `hroute`
is EMPIRICAL and ORACLE-DEPENDENT). -/
theorem p2_se1 : ∃ k, ((cmTRouteLeaf k).label = .FLOOR_EXIT_REJECT ∨
    (cmTRouteLeaf k).label = .FLOOR_RESTORATION) ∧
    (∀ j < k, (cmTRouteLeaf j).label = .REJECT_SHRINK) ∧
    (cmTRouteSeq k).book = (cmTRouteSeq 0).book := by
  obtain ⟨q, hq⟩ := cmT_majorF
  refine se1_request_or_floorExit (O := cmO) cmT_valid cmT_Δmax cmTRouteSeq cmTRouteLeaf ?_ ?_
  · intro k hpre
    match k, hpre with
    | 0, _ => exact ⟨Or.inl rfl, _, cmT_major0⟩
    | 1, _ => exact ⟨Or.inr (Or.inr rfl), _, hq⟩
    | k + 2, hpre => exact absurd (hpre 1 (by omega)) (by simp [cmTRouteLeaf, Leaf.label])
  · intro k hk
    match k, hk with
    | 0, _ => exact cmT_major0
    | k + 1, hk => exact absurd hk (by simp [cmTRouteLeaf, Leaf.label])

/-! ## 5. The run-length bound and a `FLOOR_EXIT_REJECT` route (correction 26) -/

/-- **The run-length bound on the two runs** (`cont_run_length_le`): `3 ≤ 100 - 0 + 1` on the
`SqpDriverModel` run, `2 ≤ 2 - 0 + 1` on the `cmCfgT` stay run (whose end state `cmT2` has
`iter = maxIter = 2`). Not the sharp case (see the module header). -/
theorem p2_run_length : 3 ≤ cmCfg.maxIter - (cmSeq 0).iter + 1 ∧
    2 ≤ cmCfgT.maxIter - (cmTSeq 0).iter + 1 :=
  ⟨cont_run_length_le cm_run3, cont_run_length_le (fun k hk => (cmT_stayRun k hk).1)⟩

/-- The second initial state of `cmCfgT`: `x = 1`, the feasible set's only point (`f = 1`,
`h = |c(1)| = 0`), `Δ = Δinit = +∞`. -/
def cmU0 : DState cmSig := { cmS0 with x := pt 1, ev := cmVals 1 0, Δ := ⊤ }

theorem cmU_init : Init cmCfgT cmU0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- Major U0's answers: the step `p = 1` (`pred = 1`; DEGENERATE, see the module header), the
trial at `x = 2`: `f = 9`, `h = 1`; `within = true` (`h = 0` at the iterate). -/
def cmAU0 : Ans cmSig := { cmA0 with within := true, evT := cmVals 9 1 }

theorem cmU_optS0 : optS cmCfgT cmU0 cmAU0 =
    { cmU0 with funnel := ⟨100, 100, false, true, false⟩, started := true, stale := false,
                qpFail := 0, rungs := ∅, pending := none, fp := none, rollback := none } := by
  simp [optS, optState, dispS, preDispS, dispatchState, qpState, buildState, preludeState,
    watchState, seedState, cmU0, cmS0, cmAU0, cmA0, cmCfgT, cmCfg, cmK, FunnelSt.reset, cmVals,
    Rd.toR]

theorem cmU_prelude0 : preludeState cmCfgT cmU0 cmAU0 =
    { cmU0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, cmU0, cmS0, cmAU0, cmA0, cmCfgT, cmCfg, cmK,
    FunnelSt.reset, cmVals, Rd.toR]

theorem cmU_judge0 :
    judge cmCfgT.K (optS cmCfgT cmU0 cmAU0).funnel
        (mainCtx (preludeState cmCfgT cmU0 cmAU0) (optS cmCfgT cmU0 cmAU0) cmAU0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  rw [cmU_optS0, cmU_prelude0]
  simp [judge, mainCtx, cmU0, cmS0, cmAU0, cmA0, cmVals, qsE, cmQsOpt, cmCfgT, cmCfg, cmK]
  norm_num

theorem cmU_vOut0 : (vOut cmCfgT cmU0 cmAU0).v = .reject ∧ (vOut cmCfgT cmU0 cmAU0).rc = .armijo ∧
    (vOut cmCfgT cmU0 cmAU0).F = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨h1, h2, h3, -⟩ := vOut_plain (cfg := cmCfgT) (s := cmU0) (a := cmAU0) rfl rfl
    (fun hz => by have := hz.1; simp [qsE, cmAU0, cmA0, cmQsOpt] at this) rfl
  rw [h1, h2, h3, cmU_judge0]
  exact ⟨rfl, rfl, rfl⟩

/-- **Major U0: `REJECT_SHRINK/ARMIJO` at `x = 1`, `Δ = +∞`** (X1;
`Δ := shrunk(+∞) = Δmax`). -/
def cmU1 : DState cmSig := contState (shrinkState cmCfgT cmU0 cmAU0) cmAU0

theorem cmU_major0 : Major cmCfgT cmO (.rejectShrink .armijo false) cmU0 (.cont cmU1) := by
  obtain ⟨hv, hrc, -⟩ := cmU_vOut0
  have hok : AnsOk cmCfgT cmO cmU0 cmAU0 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAU0, cmA0, cmQsOpt], by
      simp [cmAU0, cmA0, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmAU0, cmA0]), fun h => absurd h.2.1 (by simp [cmCfgT, cmCfg]),
      fun _ => evT_of cmCfgT cmU0 cmAU0 1 1 ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg])⟩
    · show (optS cmCfgT cmU0 cmAU0).x = pt 1
      rw [cmU_optS0]; rfl
    · rw [cmEval_pt]; norm_num [cmAU0, cmF, cmC, cmVals]
  have hP : Popt cmCfgT cmU0 cmAU0 := by
    refine ⟨⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
    · rw [cmU_prelude0]; rfl
    · rw [cmU_prelude0]; simp [cmU0, cmS0, cmCfgT]
    · rintro ⟨-, h, -⟩; cases h
  refine major_rejectShrink_iff.mpr ⟨cmAU0, hok, hP, hv, ?_, hrc.symm, rfl, rfl⟩
  rw [cmU_optS0]
  rintro ⟨r, hr, -⟩
  exact WithTop.top_ne_coe hr

theorem cmU_S1 : cmU1.started = true ∧ cmU1.fs = none ∧
    cmU1.funnel = ⟨100, 100, true, true, false⟩ ∧ cmU1.iter = 1 ∧ cmU1.spentResto = 0 ∧
    cmU1.latch.intr = false ∧ cmU1.ev = cmVals 1 0 ∧ cmU1.x = pt 1 ∧
    cmU1.Δ = ((1 / 64 : ℝ) : Radius) := by
  have h3 := cmU_vOut0.2.2
  simp only [cmU1, contState, shrinkState, rejS, h3]
  rw [cmU_optS0]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> trivial

/-- `Δ = Δmax = 1/64` is at the floor. -/
theorem cmU_floor : shrinkHitsFloor cmCfgT.Δmin cmU1.Δ :=
  ⟨1 / 64, cmU_S1.2.2.2.2.2.2.2.2, by norm_num [cmCfgT, cmCfg]⟩

theorem cmU_prelude1 (a : Ans cmSig) (hp : a.polish = none) : preludeState cmCfgT cmU1 a = cmU1 :=
  prelude_id_of _ _ _ cmU_S1.1 cmU_S1.2.1 hp

/-- Major U1's answers: the step `p = 1/64` (on the radius) with `pred = 0` (DEGENERATE, see the
module header), `within = true`; the trial at `x = 65/64`: `f = (33/32)²`, `h = 1/64`. -/
def cmAX : Ans cmSig :=
  { cmA0 with qs := { cmQsOpt (1 / 64) with pred := rv 0 }, within := true,
               evT := cmVals (1089 / 1024) (1 / 64) }

theorem cmU_judgeX :
    judge cmCfgT.K (optS cmCfgT cmU1 cmAX).funnel
        (mainCtx (preludeState cmCfgT cmU1 cmAX) (optS cmCfgT cmU1 cmAX) cmAX) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfgT cmU1 cmAX (cmU_prelude1 _ rfl) rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cmU_S1
  simp only [mainCtx, hF, hE, cmU_prelude1 cmAX rfl, hfun, hev]
  simp [judge, cmAX, cmA0, cmVals, qsE, cmQsOpt, cmCfgT, cmCfg, cmK]
  norm_num

/-- **Major U1: `FLOOR_EXIT_REJECT`** (T13) at the floor: an Armijo reject, `within`, and
`pred = 0` under the noise floor. -/
theorem cmU_majorX : ∃ s', Major cmCfgT cmO .floorExitReject cmU1 (.term .qpFailure s') := by
  obtain ⟨h1, -, -, -, -, -, hctx⟩ := vOut_plain (cfg := cmCfgT) (s := cmU1) (a := cmAX)
    rfl rfl (fun hz => by have := hz.1; simp [qsE, cmAX, cmA0, cmQsOpt] at this) rfl
  rw [cmU_judgeX] at h1
  obtain ⟨-, hE, -, -, -, -, -, -, -, -, hΔ, hdx, -⟩ :=
    optS_fields_of cmCfgT cmU1 cmAX (cmU_prelude1 _ rfl) rfl
  obtain ⟨-, -, -, hi, hs, hl, hev, hx1, -⟩ := cmU_S1
  have hP0 : Popt0 cmCfgT cmU1 cmAX := by
    refine ⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
    · rw [cmU_prelude1 _ rfl]; exact hl
    · rw [cmU_prelude1 _ rfl, hi, hs]; norm_num [cmCfgT]
  have hP : Popt cmCfgT cmU1 cmAX := ⟨hP0, fun h => by simp [cmAX, cmA0] at h⟩
  have hok : AnsOk cmCfgT cmO cmU1 cmAX := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAX, cmQsOpt], by simp [cmAX, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmAX, cmA0]), fun h => absurd h.2.1 (by simp [cmCfgT, cmCfg]),
      fun _ => evT_of cmCfgT cmU1 cmAX 1 (1 / 64) ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg])⟩
    · rw [hdx, hx1]
    · rw [cmEval_pt]; norm_num [cmAX, cmF, cmC, cmVals]
  refine ⟨_, major_floorExitReject_iff.mpr ⟨cmAX, hok, hP, h1, ?_, ?_, rfl⟩⟩
  · rw [hΔ]; exact cmU_floor
  · rw [hctx, hE, hev]
    refine ⟨rfl, ((0 : ℝ) : EReal), rfl, ?_⟩
    simp only [noiseOK, cmVals, rv_fin]
    exact EReal.coe_le_coe_iff.mpr (by norm_num [cmCfgT, cmCfg])

/-- **P2-SE1 at the floor exit** (`reject_floor_split` at T13). -/
theorem p2_floorExit : (∃ s', Major cmCfgT cmO .floorExitReject cmU1 (.term .qpFailure s')) ∧
    (Leaf.floorExitReject.label = .REJECT_SHRINK ↔ ¬ shrinkHitsFloor cmCfgT.Δmin cmU1.Δ) := by
  obtain ⟨s', hX⟩ := cmU_majorX
  exact ⟨⟨s', hX⟩, reject_floor_split hX (Or.inr (Or.inl rfl))⟩

/-- The floor-exit route of P2-SE1: an X1 at `+∞`, then the floor exit. -/
def cmURouteLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | _ => .floorExitReject

def cmURouteSeq : ℕ → DState cmSig
  | 0 => cmU0
  | _ => cmU1

/-- **P2-SE1 applied, the floor-exit conclusion** (`se1_request_or_floorExit`, a CONDITIONAL
SCHEMA): the route ends in `FLOOR_EXIT_REJECT` at `k = 1`. On this route its `hroute` holds by
construction (a fact about this two-major witness only; in the code `hroute` is EMPIRICAL and
ORACLE-DEPENDENT). -/
theorem p2_se1_floorExit : ∃ k, ((cmURouteLeaf k).label = .FLOOR_EXIT_REJECT ∨
    (cmURouteLeaf k).label = .FLOOR_RESTORATION) ∧
    (∀ j < k, (cmURouteLeaf j).label = .REJECT_SHRINK) ∧
    (cmURouteSeq k).book = (cmURouteSeq 0).book := by
  obtain ⟨s', hX⟩ := cmU_majorX
  refine se1_request_or_floorExit (O := cmO) cmT_valid cmT_Δmax cmURouteSeq cmURouteLeaf ?_ ?_
  · intro k hpre
    match k, hpre with
    | 0, _ => exact ⟨Or.inl rfl, _, cmU_major0⟩
    | 1, _ => exact ⟨Or.inr (Or.inl rfl), _, hX⟩
    | k + 2, hpre => exact absurd (hpre 1 (by omega)) (by simp [cmURouteLeaf, Leaf.label])
  · intro k hk
    match k, hk with
    | 0, _ => exact cmU_major0
    | k + 1, hk => exact absurd hk (by simp [cmURouteLeaf, Leaf.label])

end

end SqpDriver

end GlobalizationProofs
