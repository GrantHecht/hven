import GlobalizationProofs.SqpDriverBookPrefix

/-!
# The SQP driver transition model, P2: the rule-5 witnesses (pin 907091f84)

Status: **P2. REVIEWED 2026-12-16 (GlobalizationProofs/README.md, SQP driver P2 sign-off)**. Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35). PROCESS rule 5.
Sections 6-8 and the restated `p2_stay`, `p2_se1` were added in the P2 review fix round
(`contracts/README.md` corrections 27-29), covered by the same sign-off.

Extends the CONTRACT-LEVEL consistency model of `SqpDriverModel` (one variable, ONE equality
row, `f(x) = (1 - 2x)²`, `c(x) = 1 - x`, every evaluation at its own point, `h = |c(x)|`) and
applies the P2 theorems to witnesses (non-vacuity by application). As there, the QP and
restoration answers satisfy the oracle contract and are NOT claimed to be what the real QP engine
or sub-solve returns (`pred` is a recorded reading).

**Coverage (corrected in review fix 2, correction 28).** Every theorem NAMED in the P2 rows of
`GlobalizationProofs/README.md` is applied to a witness here, with one exception:
`isLeafRun_impossible`, a refutation whose hypothesis (an infinite run) is unsatisfiable by
design (correction 24). The helper lemmas the named theorems rest on (the frame lemmas of
`SqpDriverFrames`, `stay_step`, `rung_step`, `halvingBudget_shrunk`, `cont_iter`,
`cont_budget`, `resto_exited_entries`, the EQ-9 helpers behind `eqb_on_step`, and the like) are
exercised only through them. (Before review fix 2 this
header claimed every non-vacuous P2 theorem was applied while `accept_between_resumes_prefix` and
`entries_counts_admissions` were not; both now are, in sections 7 and 8.)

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
  budget (RS-2: `max_iter = 2 ≤ iter + 1 = 2`). DEGENERATE in its QP answer (review finding 6):
  the linearised row `c(0) - p = 1 - p = 0` requires `p = 1`, which the radius `1/64` excludes, so
  the real QP has no optimal answer here; `p = -1/64` is a contract-level answer that `cmO.qp`
  admits, and `cmAF` records it. The non-degenerate request is section 7.
These give: `stay_run_bounded_count` on the two-major stay run T0, T1 from `Δ₀ = +∞` (an X1, a
rung, the floor, the `[Δ₀ = ⊤]` term, no Z0; `p2_stay`); `rung_fresh`, `rung_at_floor` on T1
(`p2_rung`); `rejectShrink_frame` on T0, `reject_floor_split` on T0 and on the degenerate T1'
(`p2_reject`).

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
These give `se1_request_or_floorExit` with its floor-exit conclusion (`p2_se1_floorExit`: the
route ends in the floor exit at `k = 1`; `hroute` holds BY CONSTRUCTION of this two-major route,
which says nothing about the code, where `hroute` is EMPIRICAL and ORACLE-DEPENDENT, the EL
NOT-promised list), and `reject_floor_split` at T13 (`p2_floorExit`). DEGENERATE in the QP
readings: at `x = 1` the linearised row `c(1) - p = 0` forces `p = 0`, so the steps `p = 1` and
`p = 1/64` are contract-level answers that `cmO.qp` admits and the real linearised QP would not
return (it returns the zero step, as at `cm_majorZ`), and `pred = 0` is a recorded reading. The
state, the evaluations (each at its own point), the radius and the `within` reading are the
run's own.

**Z0 and EQ-9** (section 6; review fix 1, correction 27). `cmSig`'s equality basis is `Bool`
and `on = id`. From `cmZE` (`cmZ` with the basis ON, standalone like `cmZ`): Z0,
`EQB_HANDOFF_ZERO`, on the zero step (`p = 0`, GENUINE at `x = 1`) with the readings
`eqb.on = eqb.suspect = true` (`cm_eqbZ0`); then, from the state it leaves (basis off, stale),
the same zero step is an `ACCEPT/ZERO·COMMIT` (`cm_eqbZ1`). Both are conforming majors
(`MajorEqb id`, `EqbConform`). These give `z0_at_most_once` and `eqb_on_step` on the two-major
run and `eqbHandoffZero_frame` at the Z0 (`p2_z0_once`), and `stay_run_bounded_count`, `stay_run_bounded_sharp`, `stay_run_bounded` on
the one-major stay run [Z0] (`p2_stay_z0`). `eqb.suspect = true` is a RECORDED reading (EQ-8: a
permission; this smooth problem never makes the two-iterate evidence).

**A non-degenerate floor request with an EXITED restoration** (section 7; review fixes 2 and 6,
corrections 28-29) on a third configuration `cmCfgS` (`cmCfg` with `Δinit = +∞`, `Δmax = 1`,
`Δmin = ¾`), from `cmT0`:
* major S0, `REJECT_SHRINK/ARMIJO` (X1) at `Δ = +∞`: `Δ := Δmax = 1`, at the floor (`½ < ¾`);
* major S1, `FLOOR_RESTORATION/EXITED` (X2) at `Δ = 1`: the linearised QP's OWN step `p = 1`
  (`c(0) - p = 0`, inside the radius; NOT degenerate), the trial `x = 1`, `f = 1`, `h = 0`, an
  Armijo reject (`pred = 1` recorded, as in `SqpDriverModel`); no floor exit; restoration is
  admitted and the sub-solve stops at its iteration limit at `x_r = ½` (`f = 0`, `h = ½`, at its
  own point; `iterLimit` is not a resume status, RS-7), so the shell EXITS.
These give `se1_request_or_floorExit` with its request conclusion (`p2_se1`, restated from the
degenerate route T0, T1'; `hroute` holds by construction, as above), `entries_counts_admissions`
(`p2_entries_exited`), `rejectShrink_frame`, `rejectShrink_rungs`, `reject_floor_split`
(`p2_reject_nondeg`), and `radius_ge_min_init/step/term`, `shrunk_ge_of_not_floor`,
`major_radius`, `subCfg_valid` (`p2_radius_parts`). The sub-solve's `iterLimit` answer is an admissible `Sub`
answer, not what a real sub-solve on this problem returns (it would reach `x = 1` and resume).

**A second resume** (section 8; review fix 2, correction 28): the `SqpDriverModel` run extended
by two majors from `cmS3` (`x = ¾`, the restart radius `1/10`): major 3, `ACCEPT/H·COMMIT` (A2)
with the step `p = 1/10` toward the row (CONTRACT-LEVEL: the row asks for `p = ¼`, beyond the
radius, as at major 1 of `SqpDriverModel`) and `pred = 1/100` recorded, an h-type acceptance at
`x = 17/20`; major 4, `LADDER_RESTORATION/RESUMED` (E2): an infeasible QP (GENUINE: the row asks
for `p = 3/20 > 1/10`), the unusable ladder, an admitted restoration (an accept since the last
resume) that resumes at `x_r = 19/20` by RS-7's reduction. These give
`accept_between_resumes_prefix` and `resume_count_le_max_prefix` on the five-major run
(`p2_accept_between`).

**NOT exercised** (rule 5), with the reason:
* A shrink rung (R1), `LADDER_RUNG` (E1), an X1 run longer than one major, a stay run that halves
  more than once: the count the stay bounds bound is exercised only at lengths 1 and 2. On
  `cmCfgT` and `cmCfgS` the first halving lands at `Δmax`, already at the floor, so no run there
  halves twice or takes a shrink rung after an X1; that needs another configuration.
* A stay run mixing Z0 with X1 / F2 / E1, and a Z0 reached from `Init` (`cmZE` is standalone);
  the conformance form `MajorEqb` is exercised only on the Z0 run of section 6.
* The sharp cases of `cont_run_length_le` (the `+1` of a `ROLLBACK/MEASURE` at
  `iter = maxIter`) and of `stay_run_bounded_sharp` (`N = 4·A + 7` is not reached).
* `FLOOR_EXIT_REJECT` off the degenerate QP readings above.
* `rollback_retracts_first` at `/SUBPROBLEM`, and at a state whose funnel is judged at the
  rollback (`cmS2`'s funnel is the committed one); `zero_commit_width_untouched` reached by a run.
* An exited restoration from a resumable sub-solve read-back, and a refused one off the budget
  refusal; the all-rows continuation (R3).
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
      (vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x) := by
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
    fun h => absurd h.1.1.1 hP, fun h => absurd h.1.1 hP, fun h => absurd h.1.1.1.1 hP,
    fun h => absurd h.1.1 hP⟩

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
      fun _ => evT_of cmCfg cmZ cmAZ 1 0 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg]),
      bx8_of_isSome rfl⟩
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
  simp [judge, mainCtx, cmT0, cmS0, cmA0, cmVals, cmQsOpt, cmCfgT, cmCfg, cmK]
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
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg]),
      bx8_of_isSome rfl⟩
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
      fun h => absurd h.2.2 hnot, fun h => absurd h.1.1.2.2 hnot, fun h => absurd h.2.2 hnot⟩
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
`f = (33/32)²`, `h = 65/64`. DEGENERATE (review finding 6): the linearised row `1 - p = 0` needs
`p = 1`, outside the radius `1/64`, so the real QP has no optimal answer here; `p = -1/64` is a
contract-level answer only. -/
def cmAF : Ans cmSig :=
  { cmA0 with qs := cmQsOpt (-1 / 64), evT := cmVals (1089 / 1024) (65 / 64) }

theorem cmT_judgeF :
    judge cmCfgT.K (optS cmCfgT cmT1 cmAF).funnel
        (mainCtx (preludeState cmCfgT cmT1 cmAF) (optS cmCfgT cmT1 cmAF) cmAF) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfgT cmT1 cmAF (cmT_prelude1 _ rfl) rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cmT_S1
  simp only [mainCtx, hF, hE, cmT_prelude1 cmAF rfl, hfun, hev]
  simp [judge, cmAF, cmA0, cmVals, cmQsOpt, cmCfgT, cmCfg, cmK]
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
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg]),
      bx8_of_isSome rfl⟩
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
      (cmTLeaf k).label = .LADDER_RUNG ∨ (cmTLeaf k).label = .EQB_HANDOFF_ZERO) := by
  intro k hk
  interval_cases k
  · exact ⟨cmT_major0, Or.inl rfl⟩
  · exact ⟨cmT_major1, Or.inr (Or.inl rfl)⟩

/-- **P2-ST2 on a stay run from `Δ₀ = +∞`** (an X1, then a rung at the floor; no Z0):
`stay_run_bounded_count` at `N = 2`, with `Z = 0`. (Before review fix 1 this applied the
three-leaf `stay_run_bounded_sharp` / `stay_run_bounded`; their restated forms are applied in
`p2_stay_z0`.) -/
theorem p2_stay :
    2 ≤ 4 * (⌊Real.logb 2 (effRadius cmCfgT (cmTSeq 0).Δ / cmCfgT.Δmin)⌋₊ +
        (if (cmTSeq 0).Δ = ⊤ then 1 else 0) +
        ((Finset.range 2).filter (fun k => (cmTLeaf k).label = .EQB_HANDOFF_ZERO)).card) + 3 ∧
      (cmTSeq 0).Δ = ⊤ :=
  ⟨stay_run_bounded_count cmT_valid cmT_Δmax cmTSeq cmTLeaf 2 cmT_stayRun, rfl⟩

/-- **P2-ST2 on the rung at the floor** (`rung_fresh`, `rung_at_floor`). -/
theorem p2_rung : (Rung.cold ∉ cmT1.rungs ∧ cmT2.rungs = insert .cold cmT1.rungs) ∧
    (Rung.cold ≠ .shrink ∧ cmT2.Δ = cmT1.Δ) :=
  ⟨rung_fresh cmT_major1 (Or.inr ⟨false, rfl⟩),
    rung_at_floor cmT_major1 (Or.inr ⟨false, rfl⟩) cmT_floor⟩

/-- **P2-SE1 on the reject branch** (`rejectShrink_frame` at `Δ = +∞`; `reject_floor_split` off
and at the floor). The at-the-floor instance is T1', DEGENERATE in its QP answer (`cmAF`); the
non-degenerate one is `p2_reject_nondeg`. -/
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
  simp [judge, mainCtx, cmU0, cmS0, cmAU0, cmA0, cmVals, cmQsOpt, cmCfgT, cmCfg, cmK]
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
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg]),
      bx8_of_isSome rfl⟩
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
  { cmA0 with qs := { cmQsOpt (1 / 64) with pred := rv 0 }, predT := rv 0, predF1 := rv 0,
               predFl := rv 0, within := true,
               evT := cmVals (1089 / 1024) (1 / 64) }

theorem cmU_judgeX :
    judge cmCfgT.K (optS cmCfgT cmU1 cmAX).funnel
        (mainCtx (preludeState cmCfgT cmU1 cmAX) (optS cmCfgT cmU1 cmAX) cmAX) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfgT cmU1 cmAX (cmU_prelude1 _ rfl) rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cmU_S1
  simp only [mainCtx, hF, hE, cmU_prelude1 cmAX rfl, hfun, hev]
  simp [judge, cmAX, cmA0, cmVals, cmQsOpt, cmCfgT, cmCfg, cmK]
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
      fun h => absurd h.2.2.1 (by simp [cmCfgT, cmCfg]),
      bx8_of_isSome rfl⟩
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

/-! ## 6. Z0 and EQ-9 (review fix 1) -/

/-- QP-14 for the model's oracles (`cm_contract`). -/
theorem cm_qp14 : QP_14 cmO := cm_contract.2.2.2.2.2

/-- Packaging a conforming major from its branch equation. -/
theorem majorEqb_of {σ : Sig} {on : σ.Eqb → Bool} {cfg : Cfg} {O : Oracles σ} {s : DState σ}
    {a : Ans σ} {ra : RestoAns σ} {b : Br σ} {c : Leaf} {r : Outcome σ} (hok : AnsOk cfg O s a)
    (hra : RestoAnsOk cfg O s a ra) (hb : branch cfg a s = b) (hf : finish cfg a ra s b = (c, r))
    (hc : EqbConform on cfg s a) : MajorEqb on cfg O c s r :=
  ⟨a, ra, hok, hra, by show finish cfg a ra s (branch cfg a s) = _; rw [hb, hf], hc⟩

theorem cmS1_stale : cmS1.stale = false := by
  simp only [cmS1, contState, shrinkState, rejS]
  rw [cm_optS0]

/-- The Z0 state: the zero-step state `cmZ` (`x = 1`, the feasible set's only point, where the
linearised QP's step is `p = 0`) with the equality basis ON (`eqb = true`). Standalone, as `cmZ`:
the main run's basis is off throughout. -/
def cmZE : DState cmSig := { cmZ with eqb := true }

/-- Z0's answers: `cmAZ` (the zero step, its trial and bundle at `x = 1`) with the Z0 readings
`eqb.on = eqb.suspect = true`; the hand-off basis is `eqbZ = false` (`cmA0`). -/
def cmAZE : Ans cmSig := { cmAZ with eqbOn := true, eqbSuspect := true }

/-- The state after Z0: the basis off, the subproblem stale, the carries dropped; `x`, the
radius and the funnel are `cmZE`'s. -/
def cmZE1 : DState cmSig :=
  contState { optS cmCfg cmZE cmAZE with eqb := cmAZE.eqbZ, haveSeed := false, stale := true }
    cmAZE

theorem cm_preludeZE : preludeState cmCfg cmZE cmAZE = cmZE :=
  prelude_id_of _ _ _ cmZ_fields.1 cmZ_fields.2.1 rfl

theorem cm_popt0ZE : Popt0 cmCfg cmZE cmAZE := by
  obtain ⟨-, -, hl, hi, hs⟩ := cmZ_fields
  refine ⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
  · rw [cm_preludeZE]; exact hl
  · rw [cm_preludeZE]; show cmZ.iter + cmZ.spentResto < _; rw [hi, hs]; norm_num [cmCfg]

theorem cm_ansOkZE : AnsOk cmCfg cmO cmZE cmAZE := by
  obtain ⟨-, -, -, -, -, -, -, -, -, -, -, hdx, -⟩ :=
    optS_fields_of cmCfg cmZE cmAZE cm_preludeZE rfl
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAZE, cmAZ, cmQsZero, cmQsOpt], by
    simp [cmAZE, cmAZ, cmQsZero, cmQsOpt]⟩,
    fun h => absurd h.2.1 (by simp [cmAZE, cmAZ, cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    fun _ => evT_of cmCfg cmZE cmAZE 1 0 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg]),
      bx8_of_isSome rfl⟩
  · rw [hdx]; rfl
  · rw [cmEval_pt]; norm_num [cmAZE, cmAZ, cmF, cmC]

/-- EQ-9 at the Z0 major, with `on = id`: the basis is on before the hand-off (no rebuild:
`cmZE` is not stale), the reading `eqb.on = true` is the basis's bit, the hand-off basis is off. -/
theorem cm_confZE : EqbConform id cmCfg cmZE cmAZE := by
  have hb : (buildState (preludeState cmCfg cmZE cmAZE) cmAZE).eqb = true := by
    rw [buildState_eqb, cm_preludeZE, ite_eq_right (by
      rw [show cmZE.stale = cmZ.stale from rfl, show cmZ.stale = false from cmS1_stale]
      decide)]
    rfl
  exact ⟨fun _ _ => rfl, fun b hb' => by simp [cmAZE, cmAZ, cmA0] at hb',
    fun _ _ => by rw [dispS_eqb]; exact hb, fun _ => rfl⟩

theorem cm_branchZE : branch cmCfg cmAZE cmZE = .z0 := by
  rw [branch_popt0 cm_popt0ZE, brOpt, ite_eq_left (show ZeroStep cmCfg (qsE cmAZE) ∧
    cmAZE.eqbOn = true ∧ cmAZE.eqbSuspect = true from ⟨cm_zero, rfl, rfl⟩)]

/-- **Z0, `EQB_HANDOFF_ZERO`, as a conforming major** (EQ-9, `on = id`) at `cmZE`: the zero step
at a suspected inconsistency, with the basis on, hands off. -/
theorem cm_eqbZ0 : MajorEqb id cmCfg cmO .eqbHandoffZero cmZE (.cont cmZE1) :=
  majorEqb_of (ra := RestoAns.dummy cmZE) cm_ansOkZE
    (restoAnsOk_of_none (by simp only [restoReq, cm_branchZE])) cm_branchZE rfl cm_confZE

theorem cm_majorZ0 : Major cmCfg cmO .eqbHandoffZero cmZE (.cont cmZE1) := cm_eqbZ0.major

theorem cmZE1_fields : cmZE1.started = true ∧ cmZE1.fs = none ∧ cmZE1.latch.intr = false ∧
    cmZE1.iter = 2 ∧ cmZE1.spentResto = 0 ∧ cmZE1.x = pt 1 ∧ cmZE1.eqb = false ∧
    cmZE1.stale = true := by
  obtain ⟨-, -, hfs, hlat, hx, hit, hsp, -, -, hst, -⟩ :=
    optS_fields_of cmCfg cmZE cmAZE cm_preludeZE rfl
  obtain ⟨hst0, hfs0, hl0, hi0, hs0⟩ := cmZ_fields
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, rfl, rfl⟩
  · show (optS cmCfg cmZE cmAZE).started = true
    rw [hst]; exact hst0
  · show (optS cmCfg cmZE cmAZE).fs = none
    rw [hfs]; exact hfs0
  · show (pushLatch (optS cmCfg cmZE cmAZE).latch cmAZE.cb).intr = false
    rw [hlat]
    have : cmZE.latch.intr = false := hl0
    simp [pushLatch, this, cmAZE, cmAZ, cmA0]
  · show (optS cmCfg cmZE cmAZE).iter + 1 = 2
    rw [hit]; show cmZ.iter + 1 = 2; rw [hi0]
  · show (optS cmCfg cmZE cmAZE).spentResto = 0
    rw [hsp]; exact hs0
  · show (optS cmCfg cmZE cmAZE).x = pt 1
    rw [hx]; rfl

theorem cm_preludeZE1 : preludeState cmCfg cmZE1 cmAZ = cmZE1 :=
  prelude_id_of _ _ _ cmZE1_fields.1 cmZE1_fields.2.1 rfl

theorem cm_poptZE1 : Popt cmCfg cmZE1 cmAZ := by
  obtain ⟨-, -, hl, hi, hs, -⟩ := cmZE1_fields
  refine ⟨⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩,
    fun h => by simp [cmAZ, cmA0] at h⟩
  · rw [cm_preludeZE1]; exact hl
  · rw [cm_preludeZE1, hi, hs]; norm_num [cmCfg]

theorem cm_ansOkZE1 : AnsOk cmCfg cmO cmZE1 cmAZ := by
  obtain ⟨-, -, -, -, -, -, -, -, -, -, -, hdx, -⟩ :=
    optS_fields_of cmCfg cmZE1 cmAZ cm_preludeZE1 rfl
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmAZ, cmQsZero, cmQsOpt], by
    simp [cmAZ, cmQsZero, cmQsOpt]⟩,
    fun h => absurd h.2.1 (by simp [cmAZ, cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
    fun _ => evT_of cmCfg cmZE1 cmAZ 1 0 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg]),
      bx8_of_isSome rfl⟩
  · rw [hdx]; exact cmZE1_fields.2.2.2.2.2.1
  · rw [cmEval_pt]; norm_num [cmAZ, cmF, cmC]

/-- EQ-9 at the zero-step commit after Z0: the reading is off, the stale rebuild's basis
(`eqbB = false`) is off, nothing else is written. -/
theorem cm_confZE1 : EqbConform id cmCfg cmZE1 cmAZ :=
  ⟨fun _ h => by simp [cmAZ, cmA0, id] at h, fun b hb => by simp [cmAZ, cmA0] at hb,
    fun _ h => by simp [cmAZ, cmA0] at h, fun _ => rfl⟩

/-- The state after the zero-step commit at `cmZE1`. -/
def cmZE2 : DState cmSig :=
  commitState cmCfg (optS cmCfg cmZE1 cmAZ) cmAZ ((optS cmCfg cmZE1 cmAZ).x + pt 0)
    (if (vOut cmCfg cmZE1 cmAZ).socApplied then cmAZ.socA.seed else (qsE cmAZ).seed) false
    (qsE cmAZ).regionLimited (vOut cmCfg cmZE1 cmAZ).ctx
    (decide ((vOut cmCfg cmZE1 cmAZ).v = .acceptH)) (vOut cmCfg cmZE1 cmAZ).F

/-- **The zero-step commit after Z0, `ACCEPT/ZERO·COMMIT`, as a conforming major** at `cmZE1`:
the same zero step, now with the basis off, is not a hand-off; it is an unjudged f-accept
(the code's "the existing ladder decides from this same iterate", S:11592-11597). -/
theorem cm_eqbZ1 : MajorEqb id cmCfg cmO (.accept .zero .commit) cmZE1 (.cont cmZE2) := by
  obtain ⟨-, -, hfs, hlat, -⟩ := optS_fields_of cmCfg cmZE1 cmAZ cm_preludeZE1 rfl
  obtain ⟨hv, hsoc, hsr, hxT⟩ := vOut_zero (cfg := cmCfg) (s := cmZE1) (a := cmAZ) rfl rfl
    cm_zero rfl
  have hC0 : ¬ C0 (optS cmCfg cmZE1 cmAZ) cmAZ := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, cmZE1_fields.2.2.1, cmAZ, cmA0] at h
    · simp [cmAZ, cmA0] at h
  have hk : acceptKind cmCfg (optS cmCfg cmZE1 cmAZ) cmAZ (vOut cmCfg cmZE1 cmAZ) = .zero := by
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp), ite_eq_left cm_zero]
  have hx : (vOut cmCfg cmZE1 cmAZ).xT = some ((optS cmCfg cmZE1 cmAZ).x + pt 0) := by
    rw [hxT]; rfl
  have hb : branch cmCfg cmAZ cmZE1 = .acc ((optS cmCfg cmZE1 cmAZ).x + pt 0) := by
    rw [branch_popt cm_poptZE1, brVerdict, ite_eq_right (by rw [hv]; decide),
      ite_eq_right (by rw [hv]; decide)]
    simp only [hx]
  refine majorEqb_of (ra := RestoAns.dummy cmZE1) cm_ansOkZE1
    (restoAnsOk_of_none (by simp only [restoReq, hb])) hb ?_ cm_confZE1
  simp only [finish, hC0, ite_false, hk]
  rfl

/-- The Z0 run: Z0 at `cmZE`, then the zero-step commit at the same iterate. -/
def cmZSeq : ℕ → DState cmSig
  | 0 => cmZE
  | 1 => cmZE1
  | _ => cmZE2

def cmZLeaf : ℕ → Leaf
  | 0 => .eqbHandoffZero
  | _ => .accept .zero .commit

theorem cm_z0Run : ∀ k < 2, MajorEqb id cmCfg cmO (cmZLeaf k) (cmZSeq k) (.cont (cmZSeq (k + 1))) := by
  intro k hk
  interval_cases k
  exacts [cm_eqbZ0, cm_eqbZ1]

/-- **EQ-9 along the Z0 run** (`z0_at_most_once`, `eqb_on_step`): one Z0, and the basis it
leaves is off, so the zero step at the same iterate is not a second hand-off. -/
theorem p2_z0_once :
    ((Finset.range 2).filter (fun k => (cmZLeaf k).label = .EQB_HANDOFF_ZERO)).card ≤ 1 ∧
      (id cmZE.eqb = true ∧ id cmZE1.eqb = false) ∧
      (cmZE1.Δ = cmZE.Δ ∧ cmZE1.rungs = ∅ ∧ cmZE1.book = cmZE.book) := by
  obtain ⟨a, ra, -, -, he, hc⟩ := cm_eqbZ0
  exact ⟨z0_at_most_once id cmZSeq cmZLeaf 2 cm_z0Run, (eqb_on_step hc he).2 rfl,
    eqbHandoffZero_frame cm_majorZ0⟩

/-- **P2-ST2 with Z0 on a one-major stay run** (the Z0 at `cmZE`, `Δ₀ = ½`):
`stay_run_bounded_count` (`Z = 1`), the restated `stay_run_bounded_sharp` and
`stay_run_bounded` (conforming majors; their `hq : QP_14 O` was dropped as unused at the bounds
re-pin, 2026-12-18, so QP-14 is not read here). -/
theorem p2_stay_z0 :
    1 ≤ 4 * (⌊Real.logb 2 (effRadius cmCfg (cmZSeq 0).Δ / cmCfg.Δmin)⌋₊ +
        (if (cmZSeq 0).Δ = ⊤ then 1 else 0) +
        ((Finset.range 1).filter (fun k => (cmZLeaf k).label = .EQB_HANDOFF_ZERO)).card) + 3 ∧
      1 ≤ 4 * (⌊Real.logb 2 (effRadius cmCfg (cmZSeq 0).Δ / cmCfg.Δmin)⌋₊ +
        (if (cmZSeq 0).Δ = ⊤ then 1 else 0)) + 7 ∧
      1 ≤ 5 * (⌈Real.logb 2 (effRadius cmCfg (cmZSeq 0).Δ / cmCfg.Δmin)⌉₊ + 3) := by
  have hrun : ∀ k < 1, MajorEqb id cmCfg cmO (cmZLeaf k) (cmZSeq k) (.cont (cmZSeq (k + 1))) ∧
      ((cmZLeaf k).label = .REJECT_SHRINK ∨ (cmZLeaf k).label = .ROUTED_RUNG ∨
        (cmZLeaf k).label = .LADDER_RUNG ∨ (cmZLeaf k).label = .EQB_HANDOFF_ZERO) := by
    intro k hk
    interval_cases k
    exact ⟨cm_eqbZ0, Or.inr (Or.inr (Or.inr rfl))⟩
  exact ⟨stay_run_bounded_count cm_valid cm_Δmax cmZSeq cmZLeaf 1
      (fun k hk => ⟨(hrun k hk).1.major, (hrun k hk).2⟩),
    stay_run_bounded_sharp cm_valid cm_Δmax id cmZSeq cmZLeaf 1 hrun,
    stay_run_bounded cm_valid cm_Δmax id cmZSeq cmZLeaf 1 hrun⟩

/-! ## 7. A non-degenerate floor request with an EXITED restoration (review fixes 2 and 6) -/

/-- `cmCfg` with an infinite initial radius, `Δmax = 1` and `Δmin = ¾`, so `Δ = 1` is at the
floor (`1·½ < ¾`) and still holds the linearised QP's step `p = 1` at `x = 0`. -/
def cmCfgS : Cfg :=
  { cmCfg with Δinit := ⊤, Δmax := ((1 : ℝ) : Radius), Δmin := 3 / 4 }

theorem cmS_valid : cmCfgS.Valid :=
  ⟨by norm_num [cmCfgS], le_top, WithTop.coe_le_coe.mpr (by norm_num [cmCfgS]),
    fun h => absurd h (lt_irrefl _)⟩

theorem cmS_Δmax : cmCfgS.Δmax < ⊤ := WithTop.coe_lt_top _

theorem cmS_init : Init cmCfgS cmT0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem cmS_optS0 : optS cmCfgS cmT0 cmA0 =
    { cmT0 with funnel := ⟨100, 100, false, true, false⟩, started := true, stale := false,
                qpFail := 0, rungs := ∅, pending := none, fp := none, rollback := none } := by
  simp [optS, optState, dispS, preDispS, dispatchState, qpState, buildState, preludeState,
    watchState, seedState, cmT0, cmS0, cmA0, cmCfgS, cmCfg, cmK, FunnelSt.reset, cmVals, Rd.toR]
  norm_num

theorem cmS_prelude0 : preludeState cmCfgS cmT0 cmA0 =
    { cmT0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
  simp [preludeState, watchState, seedState, cmT0, cmS0, cmA0, cmCfgS, cmCfg, cmK,
    FunnelSt.reset, cmVals, Rd.toR]
  norm_num

theorem cmS_judge0 :
    judge cmCfgS.K (optS cmCfgS cmT0 cmA0).funnel
        (mainCtx (preludeState cmCfgS cmT0 cmA0) (optS cmCfgS cmT0 cmA0) cmA0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  rw [cmS_optS0, cmS_prelude0]
  simp [judge, mainCtx, cmT0, cmS0, cmA0, cmVals, cmQsOpt, cmCfgS, cmCfg, cmK]
  norm_num

theorem cmS_vOut0 : (vOut cmCfgS cmT0 cmA0).v = .reject ∧ (vOut cmCfgS cmT0 cmA0).rc = .armijo ∧
    (vOut cmCfgS cmT0 cmA0).F = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨h1, h2, h3, -⟩ := vOut_plain (cfg := cmCfgS) (s := cmT0) (a := cmA0) rfl rfl
    (fun hz => by have := hz.1; simp [qsE, cmA0, cmQsOpt] at this) rfl
  rw [h1, h2, h3, cmS_judge0]
  exact ⟨rfl, rfl, rfl⟩

/-- **Major S0: `REJECT_SHRINK/ARMIJO` at `Δ = +∞`** (X1; `Δ := shrunk(+∞) = Δmax = 1`): the
step `p = 1` (the linearised row `1 - p = 0`), the trial `x = 1`, `f = 1`, `h = 0`. -/
def cmSS1 : DState cmSig := contState (shrinkState cmCfgS cmT0 cmA0) cmA0

theorem cmS_major0 : Major cmCfgS cmO (.rejectShrink .armijo false) cmT0 (.cont cmSS1) := by
  obtain ⟨hv, hrc, -⟩ := cmS_vOut0
  have hok : AnsOk cmCfgS cmO cmT0 cmA0 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA0, cmQsOpt], by simp [cmA0, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmA0]), fun h => absurd h.2.1 (by simp [cmCfgS, cmCfg]),
      fun _ => evT_of cmCfgS cmT0 cmA0 0 1 ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgS, cmCfg]),
      bx8_of_isSome rfl⟩
    · show (optS cmCfgS cmT0 cmA0).x = pt 0
      rw [cmS_optS0]; rfl
    · rw [cmEval_pt]; norm_num [cmA0, cmF, cmC]
  have hP : Popt cmCfgS cmT0 cmA0 := by
    refine ⟨⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
    · rw [cmS_prelude0]; rfl
    · rw [cmS_prelude0]; simp [cmT0, cmS0, cmCfgS, cmCfg]
    · rintro ⟨-, h, -⟩; cases h
  refine major_rejectShrink_iff.mpr ⟨cmA0, hok, hP, hv, ?_, hrc.symm, rfl, rfl⟩
  rw [cmS_optS0]
  rintro ⟨r, hr, -⟩
  exact WithTop.top_ne_coe hr

theorem cmS_S1 : cmSS1.started = true ∧ cmSS1.fs = none ∧
    cmSS1.funnel = ⟨100, 100, true, true, false⟩ ∧ cmSS1.iter = 1 ∧ cmSS1.spentResto = 0 ∧
    cmSS1.latch.intr = false ∧ cmSS1.ev = cmVals 1 1 ∧ cmSS1.x = pt 0 ∧
    cmSS1.Δ = ((1 : ℝ) : Radius) ∧ cmSS1.resto = ⟨0, 0, false⟩ ∧ cmSS1.stepsAccepted = 0 := by
  have h3 := cmS_vOut0.2.2
  simp only [cmSS1, contState, shrinkState, rejS, h3]
  rw [cmS_optS0]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;> trivial

/-- `Δ = Δmax = 1` is at the floor of `cmCfgS` (`1·½ < ¾`). -/
theorem cmS_floor : shrinkHitsFloor cmCfgS.Δmin cmSS1.Δ :=
  ⟨1, cmS_S1.2.2.2.2.2.2.2.2.1, by norm_num [cmCfgS]⟩

theorem cmS_prelude1 (a : Ans cmSig) (hp : a.polish = none) : preludeState cmCfgS cmSS1 a = cmSS1 :=
  prelude_id_of _ _ _ cmS_S1.1 cmS_S1.2.1 hp

theorem cmS_judge1 :
    judge cmCfgS.K (optS cmCfgS cmSS1 cmA0).funnel
        (mainCtx (preludeState cmCfgS cmSS1 cmA0) (optS cmCfgS cmSS1 cmA0) cmA0) =
      (.reject, .armijo, ⟨100, 100, true, true, false⟩) := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfgS cmSS1 cmA0 (cmS_prelude1 _ rfl) rfl
  obtain ⟨-, -, hfun, -, -, -, hev, -⟩ := cmS_S1
  simp only [mainCtx, hF, hE, cmS_prelude1 cmA0 rfl, hfun, hev]
  simp [judge, cmA0, cmVals, cmQsOpt, cmCfgS, cmCfg, cmK]
  norm_num

/-- The sub-solve's answer at the floor request: it stops at its iteration limit (status
`iterLimit`) at `x_r = ½` (`f = 0`, `h = ½`, evaluated at its own point), with a finite KKT
read-back, no worse than the entry. `iterLimit` is not a resume status (RS-7), so the shell
EXITS, keeping the restored point (RS-11). An admissible `Sub` answer, not claimed to be what the
real sub-solve returns. -/
def cmSubIL : SubOut cmSig :=
  { cmSub with status := .iterLimit, xr := some (pt (1 / 2)), evr := cmVals 0 (1 / 2),
               feasR := rv (1 / 2), hR := rv (1 / 2) }

theorem cmSubIL_ok (i : SubIn cmSig) : cmO.sub i cmSubIL := by
  intro x hx
  simp only [cmSubIL, Option.some.injEq] at hx
  subst hx
  refine ⟨?_, ?_⟩ <;> simp [cmSubIL, cmEval_pt, cmVals, cmF, cmC] <;> norm_num [rv]

theorem cmSubIL_gate (h : Rd) : ¬ ResumeGate cmCfgS h cmSubIL := by
  rintro ⟨-, -, -, h1 | ⟨-, -, -, -, h2⟩⟩
  · obtain ⟨r, hr, hle⟩ := h1
    simp only [cmSubIL, rv, Rd.val.injEq] at hr
    subst hr
    have := EReal.coe_le_coe_iff.mp hle
    norm_num [cmCfgS, cmCfg] at this
  · rcases h2 with h | h | ⟨h, -⟩ | ⟨h, -⟩ <;> simp [cmSubIL, cmSub] at h

/-- **Major S1: `FLOOR_RESTORATION/EXITED`** (X2) at `Δ = 1`, the floor: the linearised QP's own
step `p = 1` (NON-DEGENERATE: `c(0) - p = 0`, inside the radius), the trial `x = 1`, `f = 1`,
`h = 0`, an Armijo reject; `within = false`, so no floor exit; restoration is admitted (entries
`0 < 10`, budget left) and the sub-solve's `iterLimit` answer exits. -/
theorem cmS_majorX : ∃ s', Major cmCfgS cmO (.floorRestoration .exited) cmSS1 (.term .restorationQp s') := by
  obtain ⟨h1, -, -, -, -, -, -⟩ := vOut_plain (cfg := cmCfgS) (s := cmSS1) (a := cmA0) rfl rfl
    (fun hz => by have := hz.1; simp [qsE, cmA0, cmQsOpt] at this) rfl
  rw [cmS_judge1] at h1
  obtain ⟨-, -, -, -, -, hit, hsp, hres, hsa, -, hΔ, hdx, -⟩ :=
    optS_fields_of cmCfgS cmSS1 cmA0 (cmS_prelude1 _ rfl) rfl
  obtain ⟨-, -, -, hi, hs, hl, -, hx1, -, hr1, -⟩ := cmS_S1
  have hP0 : Popt0 cmCfgS cmSS1 cmA0 := by
    refine ⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
    · rw [cmS_prelude1 _ rfl]; exact hl
    · rw [cmS_prelude1 _ rfl, hi, hs]; norm_num [cmCfgS, cmCfg]
  have hP : Popt cmCfgS cmSS1 cmA0 := ⟨hP0, fun h => by simp [cmA0] at h⟩
  have hok : AnsOk cmCfgS cmO cmSS1 cmA0 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA0, cmQsOpt], by simp [cmA0, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmA0]), fun h => absurd h.2.1 (by simp [cmCfgS, cmCfg]),
      fun _ => evT_of cmCfgS cmSS1 cmA0 0 1 ?_ rfl ?_,
      fun h => absurd h.2.2.1 (by simp [cmCfgS, cmCfg]),
      bx8_of_isSome rfl⟩
    · rw [hdx, hx1]
    · rw [cmEval_pt]; norm_num [cmA0, cmF, cmC]
  have hE : ¬ RefuseEntry cmCfgS (rejS cmCfgS cmSS1 cmA0) false := by
    rintro ⟨-, h | h⟩
    · cases h
    · apply h
      show SqpRestorationGuards.EntryAdmissible (optS cmCfgS cmSS1 cmA0).resto.entries 10
        (optS cmCfgS cmSS1 cmA0).stepsAccepted (optS cmCfgS cmSS1 cmA0).resto.accAtResume
      rw [hres, hr1]
      exact ⟨by norm_num, Or.inl rfl⟩
  have hB : ¬ RefuseBudget cmCfgS (rejS cmCfgS cmSS1 cmA0) := by
    show ¬ (100 ≤ (optS cmCfgS cmSS1 cmA0).iter + 1 + (optS cmCfgS cmSS1 cmA0).spentResto)
    rw [hit, hsp, hi, hs]; norm_num
  have hres' : restoStep cmCfgS (rejS cmCfgS cmSS1 cmA0) cmSubIL cmSubIL =
      .exited (exitState cmCfgS (admitState (rejS cmCfgS cmSS1 cmA0) false cmSubIL) cmSubIL) := by
    have h3 : ¬ (cmSubIL.rowsFin = true ∧ cmSubIL.r3 = true) := by simp [cmSubIL, cmSub]
    unfold restoStep
    rw [ite_eq_right hE, ite_eq_right hB]
    simp only [show cmSubIL.xr = some (pt (1 / 2)) from rfl]
    rw [ite_eq_right h3, ite_eq_right (cmSubIL_gate _)]
  refine ⟨_, major_floorRestoration_iff.mpr ⟨cmA0, _, hok, hP, h1, ?_, ?_,
    ⟨cmSubIL, cmSubIL, hres', fun _ => cmSubIL_ok _, fun h => by simp [cmSubIL, cmSub] at h⟩,
    rfl, rfl⟩⟩
  · rw [hΔ]; exact cmS_floor
  · rintro ⟨h, -⟩; simp [cmA0] at h

/-- **P2-B, finding 5, applied** (`entries_counts_admissions`): the exited restoration at
`cmSS1` counted one entry and resumed nothing. -/
theorem p2_entries_exited : ∃ s', Major cmCfgS cmO (.floorRestoration .exited) cmSS1
    (.term .restorationQp s') ∧ s'.resto.entries = cmSS1.resto.entries + 1 := by
  obtain ⟨s', h⟩ := cmS_majorX
  exact ⟨s', h, entries_counts_admissions h (Or.inr (Or.inr (Or.inl rfl)))⟩

/-- The non-degenerate route of P2-SE1: an X1 at `+∞`, then the floor request. -/
def cmSRouteSeq : ℕ → DState cmSig
  | 0 => cmT0
  | _ => cmSS1

def cmSRouteLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | _ => .floorRestoration .exited

/-- **P2-SE1 applied, the request conclusion** (`se1_request_or_floorExit`, a CONDITIONAL
SCHEMA) on the NON-DEGENERATE route of `cmCfgS` (review fix 6): an X1 at `+∞`, then the
`FLOOR_RESTORATION` request at `k = 1`, both with the linearised QP's own step `p = 1`. On this
route its `hroute` holds by construction (a fact about this two-major witness only; in the code
`hroute` is EMPIRICAL and ORACLE-DEPENDENT). (Before review fix 6 this was applied to the `cmCfgT`
route T0, T1', whose QP answer at T1' is degenerate.) -/
theorem p2_se1 : ∃ k, ((cmSRouteLeaf k).label = .FLOOR_EXIT_REJECT ∨
    (cmSRouteLeaf k).label = .FLOOR_RESTORATION) ∧
    (∀ j < k, (cmSRouteLeaf j).label = .REJECT_SHRINK) ∧
    (cmSRouteSeq k).book = (cmSRouteSeq 0).book := by
  obtain ⟨q, hq⟩ := cmS_majorX
  refine se1_request_or_floorExit (O := cmO) cmS_valid cmS_Δmax cmSRouteSeq cmSRouteLeaf ?_ ?_
  · intro k hpre
    match k, hpre with
    | 0, _ => exact ⟨Or.inl rfl, _, cmS_major0⟩
    | 1, _ => exact ⟨Or.inr (Or.inr rfl), _, hq⟩
    | k + 2, hpre => exact absurd (hpre 1 (by omega)) (by simp [cmSRouteLeaf, Leaf.label])
  · intro k hk
    match k, hk with
    | 0, _ => exact cmS_major0
    | k + 1, hk => exact absurd hk (by simp [cmSRouteLeaf, Leaf.label])

/-- **P2-SE1 on the non-degenerate reject branch** (`rejectShrink_frame` at `+∞`;
`reject_floor_split` at the X2 of `cmCfgS`). -/
theorem p2_reject_nondeg :
    (cmSS1.book = cmT0.book ∧ cmSS1.Δ = shrunk cmCfgS.Δmax cmT0.Δ ∧
        ¬ shrinkHitsFloor cmCfgS.Δmin cmT0.Δ) ∧ cmSS1.rungs = ∅ ∧
      ((Leaf.floorRestoration .exited).label = .REJECT_SHRINK ↔
        ¬ shrinkHitsFloor cmCfgS.Δmin cmSS1.Δ) := by
  obtain ⟨q, hq⟩ := cmS_majorX
  exact ⟨rejectShrink_frame cmS_major0, rejectShrink_rungs cmS_major0,
    reject_floor_split hq (Or.inr (Or.inr rfl))⟩

/-- **P2-R's parts applied** (review fix 2): `radius_ge_min_init` at `cmT0` (`Δ = +∞`),
`shrunk_ge_of_not_floor` and `radius_ge_min_step` at the X1 from `+∞` (to `Δmax = 1 ≥ ¾`),
`radius_ge_min_term` at the exited floor request, `subCfg_valid` for the sub-driver of `cmCfgS`
at `Δ = 1`, the census `major_radius` at the X1. -/
theorem p2_radius_parts :
    ((cmCfgS.Δmin : ℝ) : Radius) ≤ cmT0.Δ ∧
      ((cmCfgS.Δmin : ℝ) : Radius) ≤ shrunk cmCfgS.Δmax cmT0.Δ ∧
      ((cmCfgS.Δmin : ℝ) : Radius) ≤ cmSS1.Δ ∧
      (∃ s', Major cmCfgS cmO (.floorRestoration .exited) cmSS1 (.term .restorationQp s') ∧
        ((cmCfgS.Δmin : ℝ) : Radius) ≤ s'.Δ) ∧
      ((subCfg cmCfgS ((1 : ℝ) : Radius) false).Valid ∧
        (subCfg cmCfgS ((1 : ℝ) : Radius) false).Δmin = cmCfgS.Δmin) ∧
      RadiusW cmCfgS cmT0.Δ (Outcome.cont cmSS1).st.Δ := by
  have h0 := radius_ge_min_init cmS_valid cmS_init
  have h1 := radius_ge_min_step cmS_valid h0 cmS_major0
  obtain ⟨s', hX⟩ := cmS_majorX
  exact ⟨h0, shrunk_ge_of_not_floor cmS_valid (rejectShrink_frame cmS_major0).2.2, h1,
    ⟨s', hX, radius_ge_min_term cmS_valid h1 hX⟩, subCfg_valid cmS_valid _ _,
    major_radius cmS_major0⟩

/-! ## 8. A second resume after a commit: the run extended by two majors (review fix 2) -/

theorem cm_S2_funnel : cmS2.funnel = ⟨100, 100, true, true, false⟩ := by
  obtain ⟨-, -, h3, -⟩ := vOut_plain (cfg := cmCfg) (s := cmS1) (a := cmA1) rfl rfl
    (cm_notZero _ rfl) rfl
  show (vOut cmCfg cmS1 cmA1).F = _
  rw [h3, cm_judge1]

theorem cm_Q2 : cmQ.funnel = ⟨100, 100, true, true, false⟩ ∧ cmQ.started = true ∧
    cmQ.fs = none ∧ cmQ.latch.intr = false := by
  obtain ⟨-, hl, -, -, -, hst, hfs, -⟩ := cm_S2
  simp only [cmQ, dispS, preDispS, cm_prelude2, dispatchState, qpState, buildState,
    show cmA2.b2 = none from rfl]
  split_ifs <;> simp [cm_S2_funnel, hl, hst, hfs]

/-- The state after the resume at major 2 (`cmS3`): `x = ¾`, `f = h = ¼`, the restart radius
`max(Δmin, Δinit/10) = 1/10`, the funnel re-based to `½·¼ + ½·100 = 401/8` (the floor of
`af040ad00`, `max(401/8, ¼)`, is inactive: `h_r = ¼ ≤ 100`; the proof unfolds `admit` since
2026-12-18). -/
theorem cm_S3 : cmS3.started = true ∧ cmS3.fs = none ∧ cmS3.iter = 3 ∧ cmS3.spentResto = 3 ∧
    cmS3.latch.intr = false ∧ cmS3.ev = cmVals (1 / 4) (1 / 4) ∧ cmS3.x = pt (3 / 4) ∧
    cmS3.funnel = ⟨401 / 8, 401 / 8, false, true, false⟩ ∧ cmS3.resto = ⟨1, 1, true⟩ ∧
    cmS3.stepsAccepted = 1 := by
  obtain ⟨hr, hi, hsp, hsa, -⟩ := cm_Q
  obtain ⟨hF, -, -, hl⟩ := cm_Q2
  simp only [cmS3, contState, resumeState, admitState, hr, hi, hsp, hsa, hF]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  all_goals first
    | trivial
    | (simp [FunnelSt.admit, FunnelSt.resume, cmCfg, cmK, cmSub, Rd.toR]; norm_num)

theorem cm_prelude3 (a : Ans cmSig) (hp : a.polish = none) : preludeState cmCfg cmS3 a = cmS3 :=
  prelude_id_of _ _ _ cm_S3.1 cm_S3.2.1 hp

/-- Major 3's answers: the step `p = 1/10` toward the row, with the recorded `pred = 1/100`; the
trial and the refreshed bundle at `x = 17/20`: `f = 49/100`, `h = 3/20`. CONTRACT-LEVEL: the
linearised row asks for `p = ¼`, beyond the radius `1/10`, so the real QP would go elastic; as at
major 1 of `SqpDriverModel`, the radius-limited step is an admissible `Qp` answer only. -/
def cmA3 : Ans cmSig :=
  { cmA0 with qs := { cmQsOpt (1 / 10) with pred := rv (1 / 100) }, predT := rv (1 / 100),
              predF1 := rv (1 / 100), predFl := rv (1 / 100),
              evT := cmVals (49 / 100) (3 / 20), evC := cmVals (49 / 100) (3 / 20) }

theorem cm_judge3 :
    (judge cmCfg.K (optS cmCfg cmS3 cmA3).funnel
        (mainCtx (preludeState cmCfg cmS3 cmA3) (optS cmCfg cmS3 cmA3) cmA3)).1 = .acceptH := by
  obtain ⟨hF, hE, -⟩ := optS_fields_of cmCfg cmS3 cmA3 (cm_prelude3 _ rfl) rfl
  obtain ⟨-, -, -, -, -, hev, -, hfun, -⟩ := cm_S3
  simp only [mainCtx, hF, hE, cm_prelude3 cmA3 rfl, hfun, hev]
  simp [judge, cmA3, cmA0, cmVals, cmQsOpt, cmCfg, cmK]
  norm_num

/-- The committed point `x = ¾ + 1/10`. -/
def cmX4 : Vec cmSig.n := (optS cmCfg cmS3 cmA3).x + pt (1 / 10)

def cmS4 : DState cmSig :=
  commitState cmCfg (optS cmCfg cmS3 cmA3) cmA3 cmX4
    (if (vOut cmCfg cmS3 cmA3).socApplied then cmA3.socA.seed else (qsE cmA3).seed) false
    (qsE cmA3).regionLimited (vOut cmCfg cmS3 cmA3).ctx
    (decide ((vOut cmCfg cmS3 cmA3).v = .acceptH)) (vOut cmCfg cmS3 cmA3).F

/-- **Major 3: `ACCEPT/H·COMMIT`** (A2) at `cmS3`: `h` falls from `¼` to `3/20` under the width,
the switching test fails (`δ·h² ≈ 0.062 > pred = 0.01`), an h-type acceptance; C1 commits. -/
theorem cm_major3 : Major cmCfg cmO (.accept .h .commit) cmS3 (.cont cmS4) := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfg) (s := cmS3) (a := cmA3) rfl rfl
    (cm_notZero _ rfl) rfl
  rw [cm_judge3] at h1
  obtain ⟨-, -, hfs, hlat, hdx, -⟩ := optS_fields_of cmCfg cmS3 cmA3 (cm_prelude3 _ rfl) rfl
  obtain ⟨hst, hfs3, hi, hsp, hl, -, hx3, -⟩ := cm_S3
  have hok : AnsOk cmCfg cmO cmS3 cmA3 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA3, cmQsOpt], by simp [cmA3, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [cmA3, cmA0]), fun h => absurd h.2.1 (by simp [cmCfg]),
      fun _ => cm_evT cmS3 cmA3 (3 / 4) (1 / 10) ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [cmCfg]),
      bx8_of_isSome rfl⟩
    · show (optS cmCfg cmS3 cmA3).x = _
      rw [hdx, hx3]
    · rw [cmEval_pt]; norm_num [cmA3, cmF, cmC]
  have hP : Popt cmCfg cmS3 cmA3 := by
    refine ⟨⟨⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
    · rw [cm_prelude3 _ rfl]; exact hl
    · rw [cm_prelude3 _ rfl, hi, hsp]; norm_num
    · rintro ⟨-, h, -⟩; cases h
  have hC0 : ¬ C0 (optS cmCfg cmS3 cmA3) cmA3 := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, hl, cmA3, cmA0] at h
    · simp [cmA3, cmA0] at h
  refine major_accept_iff.mpr ⟨cmA3, cmX4, hok, hP, by rw [h1]; rfl, ?_,
    by rw [ite_eq_right hC0], ?_, ?_⟩
  · rw [hx]; rfl
  · have hfs' : ¬ ((optS cmCfg cmS3 cmA3).fs.isSome = true ∧ (vOut cmCfg cmS3 cmA3).rc = .none) :=
      fun h => by rw [hfs, hfs3] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (cm_notZero _ rfl), ite_eq_right hfs', h1]
    rfl
  · rfl

theorem cm_S4 : cmS4.started = true ∧ cmS4.fs = none ∧ cmS4.iter = 4 ∧ cmS4.spentResto = 3 ∧
    cmS4.latch.intr = false ∧ cmS4.ev = cmVals (49 / 100) (3 / 20) ∧ cmS4.resto = ⟨1, 1, true⟩ ∧
    cmS4.stepsAccepted = 2 := by
  obtain ⟨-, -, hfs, hlat, -, hit, hsp, hres, hsa, hst, -⟩ :=
    optS_fields_of cmCfg cmS3 cmA3 (cm_prelude3 _ rfl) rfl
  obtain ⟨hst3, hfs3, hi3, hsp3, hl3, -, -, -, hr3, hsa3⟩ := cm_S3
  simp only [cmS4, commitState, hit, hsp, hres, hsa, hst, hfs, hlat, hi3, hsp3, hr3, hsa3, hst3,
    hfs3]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  all_goals trivial

theorem cm_prelude4 : preludeState cmCfg cmS4 cmA2 = cmS4 :=
  prelude_id_of _ _ _ cm_S4.1 cm_S4.2.1 rfl

/-- The requester state at major 4. -/
def cmQ4 : DState cmSig := dispS cmCfg cmS4 cmA2

theorem cm_Q4 : cmQ4.resto = ⟨1, 1, true⟩ ∧ cmQ4.iter = 4 ∧ cmQ4.spentResto = 3 ∧
    cmQ4.stepsAccepted = 2 ∧ cmQ4.ev = cmVals (49 / 100) (3 / 20) := by
  obtain ⟨-, -, hi, hsp, -, hev, hr, hsa⟩ := cm_S4
  simp only [cmQ4, dispS, preDispS, cm_prelude4, dispatchState, qpState, buildState,
    show cmA2.b2 = none from rfl]
  split_ifs <;> simp [hi, hsp, hr, hsa, hev]

/-- The sub-solve's answer at major 4: the read-back `x_r = 19/20` (`f = 81/100`, `h = 1/20`,
at its own point), status `stalled`; RS-7's reduction resume (`1/20 ≤ ½·3/20`). An admissible
`Sub` answer. -/
def cmSub4 : SubOut cmSig :=
  { cmSub with xr := some (pt (19 / 20)), evr := cmVals (81 / 100) (1 / 20),
               feasR := rv (1 / 20), hR := rv (1 / 20) }

theorem cmSub4_ok (i : SubIn cmSig) : cmO.sub i cmSub4 := by
  intro x hx
  simp only [cmSub4, Option.some.injEq] at hx
  subst hx
  refine ⟨?_, ?_⟩ <;> simp [cmSub4, cmEval_pt, cmVals, cmF, cmC] <;> norm_num [rv]

theorem cm_resumeGate4 : ResumeGate cmCfg cmQ4.ev.h cmSub4 := by
  have hev := cm_Q4.2.2.2.2
  refine ⟨rfl, ⟨rfl, rfl⟩, rfl, Or.inr ⟨by norm_num [cmCfg], ?_, ⟨0, rfl, ?_⟩,
    ⟨1 / 20, 3 / 20, rv_fin _, by rw [hev]; exact rv_fin _, by norm_num [cmCfg]⟩,
    Or.inr (Or.inl rfl)⟩⟩
  · rintro ⟨r, hr, hle⟩
    simp only [cmSub4, rv, Rd.val.injEq] at hr
    subst hr
    have := EReal.coe_le_coe_iff.mp hle
    norm_num [cmCfg] at this
  · exact EReal.coe_le_coe_iff.mpr (by norm_num [cmCfg])

theorem cm_resto4 : restoStep cmCfg cmQ4 cmSub4 cmSub4 =
    .resumed (resumeState cmCfg (admitState cmQ4 false cmSub4) cmSub4 (pt (19 / 20))) := by
  obtain ⟨hr, hi, hsp, hsa, -⟩ := cm_Q4
  have hE : ¬ RefuseEntry cmCfg cmQ4 false := by
    rintro ⟨-, h | h⟩
    · cases h
    · apply h
      show SqpRestorationGuards.EntryAdmissible cmQ4.resto.entries 10 cmQ4.stepsAccepted
        cmQ4.resto.accAtResume
      rw [hr, hsa]
      exact ⟨by norm_num, Or.inr (by norm_num)⟩
  have hB : ¬ RefuseBudget cmCfg cmQ4 := by
    simp only [RefuseBudget, hi, hsp, cmCfg]; omega
  have h3 : ¬ (cmSub4.rowsFin = true ∧ cmSub4.r3 = true) := by simp [cmSub4, cmSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [show cmSub4.xr = some (pt (19 / 20)) from rfl]
  rw [ite_eq_right h3, ite_eq_left cm_resumeGate4]

def cmS5 : DState cmSig :=
  contState (resumeState cmCfg (admitState cmQ4 false cmSub4) cmSub4 (pt (19 / 20))) cmA2

/-- **Major 4: `LADDER_RESTORATION/RESUMED`** (E2) at `cmS4` (`x = 17/20`, `h = 3/20`,
`Δ = 1/10`): an infeasible QP (GENUINE here: the row asks for `p = 3/20`, beyond the radius)
routes to the unusable ladder, which offers no rung; restoration is admitted (one entry so far,
and an accept since the resume: `1 < 2`) and resumes by RS-7's reduction. -/
theorem cm_major4 : Major cmCfg cmO (.ladderRestoration .resumed false) cmS4 (.cont cmS5) := by
  obtain ⟨-, -, hi, hsp, hl, -⟩ := cm_S4
  have hok : AnsOk cmCfg cmO cmS4 cmA2 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA2, cmQsInf], fun _ => rfl⟩,
      fun _ => ⟨by simp [cmA2, cmA0], by simp [cmA2, cmA0], fun _ => rfl⟩,
      fun h => absurd h.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
      fun h => absurd h.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
      fun h => absurd h.1.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
      fun h => absurd h.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h)⟩
  have hP : Pqp cmCfg (preludeState cmCfg cmS4 cmA2) cmA2 := by
    refine ⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩
    · rw [cm_prelude4]; exact hl
    · rw [cm_prelude4, hi, hsp]; norm_num
  refine major_ladderRestoration_iff.mpr ⟨cmA2, _, hok, hP, rfl, rfl, rfl,
    fun r h => ?_, ?_, ⟨cmSub4, cmSub4, cm_resto4, fun _ => cmSub4_ok _, fun _ => cmSub4_ok _⟩,
    rfl, ?_, rfl⟩
  · have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this
  · rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h
  · simp [cmCfg]

/-- The run extended: X1, a commit, a resume, a commit, a resume. -/
def cmSeq5 : ℕ → DState cmSig
  | 0 => cmS0
  | 1 => cmS1
  | 2 => cmS2
  | 3 => cmS3
  | 4 => cmS4
  | _ => cmS5

def cmLeaf5 : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | 1 => .accept .f .commit
  | 2 => .ladderRestoration .resumed false
  | 3 => .accept .h .commit
  | _ => .ladderRestoration .resumed false

theorem cm_run5 : ∀ k < 5, Major cmCfg cmO (cmLeaf5 k) (cmSeq5 k) (.cont (cmSeq5 (k + 1))) := by
  intro k hk
  interval_cases k
  exacts [cm_major0, cm_major1, cm_major2, cm_major3, cm_major4]

/-- **P2-B on two resumes** (`accept_between_resumes_prefix`, RS-1's accept-between-resumes, at
the resumes of majors 2 and 4; `resume_count_le_max_prefix` on the five-major run). -/
theorem p2_accept_between : (cmSeq5 2).stepsAccepted < (cmSeq5 4).stepsAccepted ∧
    ((Finset.range 5).filter (fun k => (cmLeaf5 k).resumes = true)).card ≤ cmCfg.maxEntries :=
  ⟨accept_between_resumes_prefix (fun k hk => cm_run5 k (by omega)) (by norm_num : 2 < 4) rfl rfl,
    resume_count_le_max_prefix cm_run5 rfl⟩

end

end SqpDriver

end GlobalizationProofs
