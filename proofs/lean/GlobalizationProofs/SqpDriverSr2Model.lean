import GlobalizationProofs.SqpDriverSr2
import GlobalizationProofs.SqpDriverP2Model
import GlobalizationProofs.SqpDriverP5Count

/-!
# The SQP driver transition model, P4 (SR-2): the rule-5/6 witnesses (pin 907091f84)

Status: **P4. PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rule 2). Code pin `907091f84`; scope: both
experimental radius keys off. PROCESS rules 5 and 6: every P4 theorem of `SqpDriverSr2` is
applied below to a model on which its hypotheses hold BY CONSTRUCTION (non-vacuity by
application). As in `SqpDriverModel`, the QP and restoration answers of witnesses 1-3 satisfy the
oracle contract and are NOT claimed to be what the real QP engine or sub-solve returns, except
where a reading is called GENUINE. Witness 4 is held to a stricter standard: every recorded QP
reading is the one the QP on its problem returns, in exact arithmetic (in IEEE double its
multiplier `λ_k` overflows near `k = 709` and `h_k = e^{-k}` underflows near `k = 745`).

**The oracle family `rfO`**: `cmO` with RS-22 added to `Sub` (`h_r = h(ev_r) ≥ 0`). Every `Sub`
answer of the P2 runs satisfies it (`rf_subOk`); `RS_22 rfO` and `QP_14 rfO` are proved.

**Witness 1 (the five-major P2 run, `cmSeq5`)**, re-derived as conforming majors (`rf_run5`:
`MajorAns` on the run's own answers, `RefConform` on each). Applied:
* `sr2_major_post` at major 0 (the seed major: a pre-move, then the X1 stay);
* `sr2_major` at majors 1-4: the f-type commit `0 → ½` (A1), the reduction resume at
  `x_r = ¾` (E2), the h-type commit `¾ → 17/20` (A2), the reduction resume at `x_r = 19/20`
  (E2) (`p4_sr2_major_run`); and at a clean STAY, the F2 rung of `cmT_major1` (`p4_stay`);
* `hnn_step` (`rf_hnn`, along the run), `started_after_first`, `sr2_prefix` (`K₀ = 1`, `N = 5`),
  `MajorAns.major`, `prelude_proj` (first conjunct, at major 1), `resumeStep_reductionArmF`
  then `reductionArm_of_memberF` (major 2: `h_r = ¼ ≤ ½·½`, the requester inside its funnel, so
  the floor is inactive; re-routed 2026-12-18, the retired `resumeStep_reductionArm` was applied
  here before) (`p4_prefix_run`);
* `rollback_undo` on the run 0, 1 followed by the `ROLLBACK/MEASURE` of `cm_majorRb`, and
  `fs_disarm_absorbing` at major 1 (`p4_rollback_undo`).
DEGENERATE readings (as recorded in `SqpDriverModel`/`SqpDriverP2Model`): `pred = 1` at majors
0 and 1 and `pred = 1/100` at major 3 are recorded, not computed; the radius-limited step of
major 3 and the failed `numError` answer of the F2 stay are contract-level (the linearised row
asks for a step beyond the radius); the rollback's `kf = false` is a recorded reading this smooth
problem would not produce.

**Bounds re-pin, Part A (2026-12-18, pin `af040ad00`).** The restoration resume is floored at the
resumed point (`floorRebase`). Both resumes of witness 1 have `h_r ≤ τ` (`h_r = ¼` against
`τ = 100`, `h_r = 1/20` against a width above `25`), so the floor is inactive there and every recorded width is unchanged
(`floorRebase_of_le`). **W-A1 (section 3c, `p4_floor_active`, `p4_floor_active_apply`)** replays
major 2 from a pre-state with the width lowered to `1/100`: Eq. (13) gives `13/100 < h_r = ¼`, the
floor acts, `τ⁺ = ¼`, and the conclusion of the retired `resumeStep_reductionArm` fails there
(the statement review's A1 counterexample on the driver; RULE-LEVEL, the pre-state is not claimed
reachable).

**Witness 2 (`p4_erase`)**: `erase_run` on five classified steps over ℕ (a reference step, a
stay, a reference step undone by the next step, a reference step).

**Witness 3 (the watchdog, `p4_watchdog`)**: on `wdCfg` (`warm_state_ingest` and
`warm_full_step` on), from `Init`: major 0 seeds and arms the watch, the bypass accepts the QP's
own step `p = 1` (A5, `.fullStep`); major 1 at `x = 1` commits the GENUINE zero step (A4); major
2's prelude reverts (two consecutive residual growths). The count is EXACTLY one
(`wd_count_eq_one`), which ATTAINS `wd_restore_le_one`. Also applied: `wd_needs_arming` (on
`Reach cmS0 wdS2`) and `prelude_proj`'s second conjunct (the revert's clamped re-base). The cold
corollary `p4_cold_no_revert`: on `cmCfg` no reachable state reverts. DEGENERATE in the residual
readings `1, 2, 3`: RECORDED and chosen to grow; and DEGENERATE in major 2's `converged = true`
(`wdA2`): at the restored point `x = 0`, where `h = 1`, that reading is false, and it is recorded
only to end the run.

**Witness 4 (an INFINITE budget-lifted run, `p4_lifted`)**: see section 7. Every hypothesis of
`sr2_unbounded` and `sr2_h_tendsto` holds (`K₀ = 0`, `on = id`), the run is infinite
(`lf_infinite`) and `h_k = e^{-k} → 0` along it (`lf_h_tendsto`). Honest in exact arithmetic
only (IEEE double: `λ_k` overflows near `k = 709`, `h_k` underflows near `k = 745`). A DIVERGENT
tail (`x → ∞`): it does not witness a convergent run, which at positive tolerances cannot satisfy
the regime; the convergent witness at tolerance zero is `SqpDriverZeroTolWitness.p4_zero_tol`
(added and REVIEWED 2026-12-18 by check).

**NOT exercised** (rule 5):
* The classes and leaves: a B2 move inside a run; an SOC, slack-reset or failure-step commit as a
  reference step; a feasibility-arm resume (both resumes take RS-7's reduction disjunct); the
  all-rows continuation; a resume with the stop latch set; an E1 rung or a shrink rung as a stay
  (the stays exercised are X1 at the seed major and F2 at the floor); Z0 inside a run.
* `sr2_prefix`'s `undo` class (the five-major run has no rollback; `rollback_undo` is applied on
  its own run, and erasure of an undone pair only on the toy sequence); `sr2_prefix` from a
  `K₀` that is not the first post-seed major.
* A warm full-step run whose mode stays armed (Rg-FS failing), and a revert followed by further
  continuing majors (major 2 of witness 3 is terminal).
* On the lifted run: a resume (`Rs` is empty), a stay or an undo (every major commits), the
  restoration cap, the radius floor (`Δ = 2` throughout).
* An `sr2_unbounded`/`sr2_h_tendsto` witness on the P2 problem itself: see section 7 for why an
  honest one does not exist there.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only. The lift (each major carries
its own `maxIter`) is an IDEALIZATION: no shipped solve is an infinite run.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

/-! ## 1. Generic introduction lemmas for `MajorAns` (one per constructor used here) -/

section Intro

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- An accepting major on the answers `a` (the `accept` constructor, with `a` exposed). -/
theorem majorAns_accept {xC : Vec σ.n} {k : AcceptKind} {sfx : Suffix} {o : Outcome σ}
    (hok : AnsOk cfg O s a) (hP : Popt cfg s a) (hv : accepts (vOut cfg s a).v = true)
    (hx : (vOut cfg s a).xT = some xC)
    (hsfx : sfx = if C0 (optS cfg s a) a then .stopped else .commit)
    (hk : k = acceptKind cfg (optS cfg s a) a (vOut cfg s a))
    (ho : o = if sfx = .stopped then
             .term .commitStopped (stoppedState (optS cfg s a) a (vOut cfg s a).F)
           else .cont (commitState cfg (optS cfg s a) a xC
                        (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
                        (qsE a).regionLimited (vOut cfg s a).ctx
                        (decide ((vOut cfg s a).v = .acceptH)) (vOut cfg s a).F)) :
    MajorAns cfg O (.accept k sfx) s o a := by
  subst hsfx hk ho
  obtain ⟨hnr, hns⟩ := not_reject_restore hv
  have hb : branch cfg a s = .acc xC := by
    rw [branch_popt hP, brVerdict, ite_eq_right hnr, ite_eq_right hns]; simp only [hx]
  exact ⟨RestoAns.dummy s, hok, restoAnsOk_of_none (by simp only [restoReq, hb]),
    by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩

/-- A reject-and-shrink major on the answers `a`. -/
theorem majorAns_rejectShrink {rc : Cause} {el : Bool} {o : Outcome σ}
    (hok : AnsOk cfg O s a) (hP : Popt cfg s a) (hv : (vOut cfg s a).v = .reject)
    (hfl : ¬ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ) (hrc : rc = (vOut cfg s a).rc)
    (hel : el = elasticApplied a) (ho : o = .cont (contState (shrinkState cfg s a) a)) :
    MajorAns cfg O (.rejectShrink rc el) s o a := by
  subst hrc hel ho
  have hb : branch cfg a s = .x1 := by
    rw [branch_popt hP, brVerdict, ite_eq_left hv, ite_eq_right hfl]
  exact ⟨RestoAns.dummy s, hok, restoAnsOk_of_none (by simp only [restoReq, hb]),
    by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩

/-- A ladder restoration major on the answers `a`, with the two sub-solve answers. -/
theorem majorAns_ladderRestoration {o₁ o₂ : SubOut σ} (hok : AnsOk cfg O s a)
    (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true) (hs3 : a.s3 = false)
    (hU : a.lad.usable = false) (hE1 : ∀ r, ¬ E1g cfg (dispS cfg s a) a r)
    (hff : ¬ (FF cfg a.qs a.within ∧ a.qs.fallback = false))
    (h₁ : ¬ RefuseEntry cfg (dispS cfg s a) false ∧ ¬ RefuseBudget cfg (dispS cfg s a) →
      O.sub (subIn cfg (dispS cfg s a) (candE cfg s a) false) o₁)
    (h₂ : o₁.r3 = true → O.sub (subIn cfg (admitState (dispS cfg s a) false o₁) none true) o₂) :
    MajorAns cfg O (.ladderRestoration (restoStep cfg (dispS cfg s a) o₁ o₂).kind
        (decide (cfg.elasticSeed = true ∧ ∃ v, a.lad.pE = some v ∧ ‖v‖ ≠ 0))) s
      (restoOutcome a .restorationSeed (restoStep cfg (dispS cfg s a) o₁ o₂)) a := by
  have hb : branch cfg a s = .e2 := by
    rw [branch_lad hP heg hs3 hU, brLad, dite_eq_right (fun ⟨r, h⟩ => hE1 r h), ite_eq_right hff]
  refine ⟨⟨o₁, o₂⟩, hok, ?_, by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩
  intro q c hq
  simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
  obtain ⟨rfl, rfl⟩ := hq
  exact ⟨h₁, h₂⟩

/-- A non-finite rollback (N1) on the answers `a`; the restored best is `a.rbBest`. -/
theorem majorAns_rollbackMeasure {r : Snap σ} (hok : AnsOk cfg O s a) (hkf : a.kf = false)
    (hr : s.rollback = some r) (hc : s.fs = none ∧ ¬ shrinkHitsFloor cfg.Δmin r.Δ) :
    MajorAns cfg O (.rollback .measure) s
      (.cont (contState (rollbackState cfg r a.rbBest s) a)) a := by
  have hb : branch cfg a s = .n1 r := by
    rw [branch, ite_eq_right (by simp [hkf])]; simp only [hr, ite_eq_left hc]
  exact ⟨RestoAns.dummy s, hok, restoAnsOk_of_none (by simp only [restoReq, hb]),
    by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩

/-- A finishing exit test (T2/T4) on the answers `a`. -/
theorem majorAns_finishTest (hok : AnsOk cfg O s a) (hkf : a.kf = true)
    (hT : ExitT cfg (preludeState cfg s a) a) (hst : ¬ StopT (preludeState cfg s a) a) :
    MajorAns cfg O (.finishTest (if a.converged = true then .converged
                  else match a.limit with
                    | some l => .limit l a.budgetBest
                    | none => .limit .iter a.budgetBest)) s
      (.term (if a.converged = false ∧ a.budgetBest = true then .budgetBest else .current)
        (contState (preludeState cfg s a) a)) a := by
  have hb : branch cfg a s = .t24 := by
    rw [branch, ite_eq_left hkf, ite_eq_left hT, ite_eq_right hst]
  exact ⟨RestoAns.dummy s, hok, restoAnsOk_of_none (by simp only [restoReq, hb]),
    by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩

/-- A routed retry rung (F2) on the answers `a`. -/
theorem majorAns_routedRung {r : Rung} (hok : AnsOk cfg O s a) (hP : RouteP cfg s a)
    (hRO : RO cfg s a) (hr : nextRung (dispS cfg s a) a.qs a = some r)
    (hfl : ¬ (r = .shrink ∧ shrinkHitsFloor cfg.Δmin (dispS cfg s a).Δ)) :
    MajorAns cfg O (.routedRung r (decide ((dispS cfg s a).fp = some a.qs.fp))) s
      (.cont (contState (takeRung cfg r a.qs a.eqbRung (routedState cfg s a)) a)) a := by
  have hb : branch cfg a s = .f2 r := by
    rw [branch_route hP, brRoute, ite_eq_left hRO]; simp only [hr, ite_eq_right hfl]
  exact ⟨RestoAns.dummy s, hok, restoAnsOk_of_none (by simp only [restoReq, hb]),
    by show finish cfg a _ s (branch cfg a s) = _; rw [hb]; rfl⟩

/-- No exceptional class fires at a started state with no watch, no B2, a leaf that is not a
zero-step commit and not a rollback. -/
theorem clean_of {c : Leaf} (hst : s.started = true) (hfs : s.fs = none) (hb2 : a.b2 = none)
    (hz : c ≠ .accept .zero .commit) (hrb : c.label ≠ .ROLLBACK) : ∀ e, ¬ ExcAt cfg c s a e := by
  have hseed : seedState cfg s = s := by unfold seedState; rw [ite_eq_left hst]
  intro e he
  cases e <;> simp only [ExcAt] at he
  case seed => rw [hst] at he; exact absurd he.2 (by simp)
  case wdRestore => have := he.2.1; rw [hseed, hfs] at this; cases this
  case boxProject => have := he.2.2; rw [hb2] at this; cases this
  case fullStep =>
    have := he.2.1
    rw [(preludeState_started_id (cfg := cfg) (a := a) hst hfs).2.2] at this; cases this
  case zeroStep => exact hz he
  case rollback => exact hrb he

/-- The mirror at a state with no watch and the bypass off. -/
theorem mirror_of (hfs : s.fs = none) (hfull : s.funnel.full = false) : Mirror s := by
  simp [Mirror, hfs, hfull]

/-- The pipeline's context with the SOC off and the main role: the main judge's. -/
theorem vOut_ctx_plain (hsoc : cfg.soc = false) (hrole : cfg.role = .main) :
    (vOut cfg s a).ctx = mainCtx (preludeState cfg s a) (optS cfg s a) a := by
  have hR : ¬ socRanP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.1.2.1; rw [hsoc] at this; cases this
  have hA : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hR h.1
  have hG : ¬ srGateP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => by
    have := h.2.2.2.1; rw [hrole] at this; cases this
  have hAd : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := fun h => hG h.1.1
  rw [vOut, pipe_ctx, ite_eq_right hAd, ite_eq_right hA]

end Intro

/-! ## 2. The constants, and the oracle family with RS-22 -/

/-- The shipped funnel constants as `FunnelParams` (FH:90-113). -/
def cmP : FunnelParams where
  τbar := 100
  κbar := 5 / 4
  β := 99 / 100
  κ := 1 / 2
  δ := 999 / 1000
  hτbar := by norm_num
  hκbar := by norm_num
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := by norm_num

theorem cm_PK : PK cmP cmK := ⟨rfl, rfl, rfl, rfl, rfl⟩

/-- `cmO` with RS-22 added to `Sub`: the read-back `h_r` is `h` of the returned evaluation and
nonnegative. Every `Sub` answer of the P2 runs satisfies it. -/
def rfO : Oracles cmSig :=
  { cmO with sub := fun i o => cmO.sub i o ∧ o.evr.h = o.hR ∧ ∀ h, o.hR.fin = some h → 0 ≤ h }

theorem rf_rs22 : RS_22 rfO := fun _ _ h => h.2

theorem rf_qp14 : QP_14 rfO := cm_qp14

/-- `h` of `cmVals f r` is nonnegative when `r` is. -/
theorem cmVals_hnn {f r h : ℝ} (hr : 0 ≤ r) (hh : (cmVals f r).h.fin = some h) : 0 ≤ h := by
  simp only [cmVals, rv_fin, Option.some.injEq] at hh
  rw [← hh]; exact hr

@[simp] theorem rv_toR (x : ℝ) : (rv x).toR = x := by simp [Rd.toR]

/-- `RefConform` for answers whose pipeline is the plain one (SOC off, main role), whose commit
bundle is the judged trial's, and whose recorded evaluations have `h ≥ 0`. -/
theorem refConform_of {σ : Sig} {cfg : Cfg} {s : DState σ} {a : Ans σ} (hsoc : cfg.soc = false)
    (hrole : cfg.role = .main) (hC : a.evC = a.evT)
    (hF : Pfail cfg s a → F1g cfg s a → a.evC = a.evF1)
    (hnn : ∀ v : Vals σ, (v = a.evT ∨ v = a.evF1 ∨ v = a.socA.ev ∨ v = a.srEv ∨ v = a.evC ∨
      ∃ x, a.b2 = some (x, v)) → ∀ h, v.h.fin = some h → 0 ≤ h) : RefConform cfg s a where
  commitEv _ := by rw [vOut_ctx_plain hsoc hrole, hC]; exact ⟨rfl, rfl⟩
  failEv hP hF1 := by rw [hF hP hF1]; exact ⟨rfl, rfl⟩
  hnn := hnn

/-! ## 3. Witness 1: the five-major P2 run as conforming majors (`sr2_major`, `sr2_prefix`) -/

/-- The answers of the five majors. -/
def cmAns5 : ℕ → Ans cmSig
  | 0 => cmA0
  | 1 => cmA1
  | 2 => cmA2
  | 3 => cmA3
  | _ => cmA2

/-- Every answer of the run: commit bundle = judged trial, RS-22-free evaluations with `h ≥ 0`. -/
theorem cm_refConform (k : ℕ) : RefConform cmCfg (cmSeq5 k) (cmAns5 k) := by
  have hA : ∀ (a : Ans cmSig), a.evC = a.evT → a.evC = a.evF1 → a.b2 = none →
      (∃ f r, 0 ≤ r ∧ a.evT = cmVals f r) → (∃ f r, 0 ≤ r ∧ a.socA.ev = cmVals f r) →
      (∃ f r, 0 ≤ r ∧ a.srEv = cmVals f r) → ∀ s, RefConform cmCfg s a := by
    intro a hCT hCF hb ⟨fT, rT, hrT, hT⟩ ⟨fS, rS, hrS, hS⟩ ⟨fR, rR, hrR, hR⟩ s
    refine refConform_of rfl rfl hCT (fun _ _ => hCF) ?_
    rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
    · rw [hT] at hh; exact cmVals_hnn hrT hh
    · rw [← hCF, hCT, hT] at hh; exact cmVals_hnn hrT hh
    · rw [hS] at hh; exact cmVals_hnn hrS hh
    · rw [hR] at hh; exact cmVals_hnn hrR hh
    · rw [hCT, hT] at hh; exact cmVals_hnn hrT hh
    · rw [hb] at hx; cases hx
  have h0 := hA cmA0 rfl rfl rfl ⟨1, 0, le_rfl, rfl⟩ ⟨1, 1, zero_le_one, rfl⟩
    ⟨1, 1, zero_le_one, rfl⟩
  have h2 := hA cmA2 rfl rfl rfl ⟨1, 0, le_rfl, rfl⟩ ⟨1, 1, zero_le_one, rfl⟩
    ⟨1, 1, zero_le_one, rfl⟩
  match k with
  | 0 => exact h0 _
  | 1 =>
    exact hA cmA1 rfl rfl rfl ⟨0, 1 / 2, by norm_num, rfl⟩ ⟨1, 1, zero_le_one, rfl⟩
      ⟨1, 1, zero_le_one, rfl⟩ _
  | 2 => exact h2 _
  | 3 =>
    show RefConform cmCfg (cmSeq5 3) cmA3
    refine refConform_of rfl rfl rfl (fun hP _ => absurd hP.2.2 (by simp [qsE, cmA3, cmA0, cmQsOpt]))
      ?_
    rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
    · exact cmVals_hnn (f := 49 / 100) (r := 3 / 20) (by norm_num) hh
    · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
    · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
    · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
    · exact cmVals_hnn (f := 49 / 100) (r := 3 / 20) (by norm_num) hh
    · simp [cmA3, cmA0] at hx
  | _ + 4 => exact h2 _

/-- RS-22 holds of the two sub-solve answers of the run. -/
theorem rf_subOk (i : SubIn cmSig) : rfO.sub i cmSub ∧ rfO.sub i cmSub4 := by
  refine ⟨⟨cm_subOk i, rfl, fun h hh => ?_⟩, ⟨cmSub4_ok i, rfl, fun h hh => ?_⟩⟩
  · simp only [cmSub, rv_fin, Option.some.injEq] at hh; rw [← hh]; norm_num
  · simp only [cmSub4, rv_fin, Option.some.injEq] at hh; rw [← hh]; norm_num

theorem rf_ans0 : MajorAns cmCfg rfO (.rejectShrink .armijo false) cmS0 (.cont cmS1) cmA0 := by
  obtain ⟨hv, hrc, -⟩ := cm_vOut0
  refine majorAns_rejectShrink cm_ansOk0 cm_popt0 hv ?_ hrc.symm rfl rfl
  have hΔ : (optS cmCfg cmS0 cmA0).Δ = ((1 : ℝ) : Radius) := by rw [cm_optS0]; rfl
  rintro ⟨r, hr, hlt⟩
  rw [hΔ] at hr
  have : r = 1 := (WithTop.coe_inj.mp hr).symm
  subst this; norm_num [cmCfg] at hlt

theorem rf_ans1 : MajorAns cmCfg rfO (.accept .f .commit) cmS1 (.cont cmS2) cmA1 := by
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
  refine majorAns_accept (xC := cmX2) cm_ansOk1 cm_popt1 (by rw [h1]; rfl) ?_
    (by rw [ite_eq_right hC0]) ?_ rfl
  · rw [hx]; rfl
  · have hfs' : ¬ ((optS cmCfg cmS1 cmA1).fs.isSome = true ∧ (vOut cmCfg cmS1 cmA1).rc = .none) :=
      fun h => by rw [hfs, cm_S1.2.1] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (cm_notZero _ rfl), ite_eq_right hfs', h1]
    rfl

theorem rf_ans2 :
    MajorAns cmCfg rfO (.ladderRestoration .resumed false) cmS2 (.cont cmS3) cmA2 := by
  have h := majorAns_ladderRestoration (O := rfO) (o₁ := cmSub) (o₂ := cmSub) cm_ansOk2 cm_pqp2
    rfl rfl rfl (fun r h => by have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this)
    (by rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h)
    (fun _ => (rf_subOk _).1) (fun _ => (rf_subOk _).1)
  have hd : decide (cmCfg.elasticSeed = true ∧ ∃ v, cmA2.lad.pE = some v ∧ ‖v‖ ≠ 0) = false := by
    simp [cmCfg]
  rw [show dispS cmCfg cmS2 cmA2 = cmQ from rfl, cm_resto, hd] at h
  exact h

theorem rf_ans3 : MajorAns cmCfg rfO (.accept .h .commit) cmS3 (.cont cmS4) cmA3 := by
  obtain ⟨h1, -, -, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := cmCfg) (s := cmS3) (a := cmA3) rfl rfl
    (cm_notZero _ rfl) rfl
  rw [cm_judge3] at h1
  obtain ⟨-, -, hfs, hlat, hdx, -⟩ := optS_fields_of cmCfg cmS3 cmA3 (cm_prelude3 _ rfl) rfl
  obtain ⟨hst, hfs3, hi, hsp, hl, -, hx3, -⟩ := cm_S3
  have hok : AnsOk cmCfg rfO cmS3 cmA3 := by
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
  refine majorAns_accept (xC := cmX4) hok hP (by rw [h1]; rfl) ?_ (by rw [ite_eq_right hC0]) ?_ rfl
  · rw [hx]; rfl
  · have hfs' : ¬ ((optS cmCfg cmS3 cmA3).fs.isSome = true ∧ (vOut cmCfg cmS3 cmA3).rc = .none) :=
      fun h => by rw [hfs, hfs3] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (cm_notZero _ rfl), ite_eq_right hfs', h1]
    rfl

theorem rf_ans4 :
    MajorAns cmCfg rfO (.ladderRestoration .resumed false) cmS4 (.cont cmS5) cmA2 := by
  obtain ⟨-, -, hi, hsp, hl, -⟩ := cm_S4
  have hok : AnsOk cmCfg rfO cmS4 cmA2 := by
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
  have h := majorAns_ladderRestoration (O := rfO) (o₁ := cmSub4) (o₂ := cmSub4) hok hP
    rfl rfl rfl (fun r h => by have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this)
    (by rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h)
    (fun _ => (rf_subOk _).2) (fun _ => (rf_subOk _).2)
  have hd : decide (cmCfg.elasticSeed = true ∧ ∃ v, cmA2.lad.pE = some v ∧ ‖v‖ ≠ 0) = false := by
    simp [cmCfg]
  rw [show dispS cmCfg cmS4 cmA2 = cmQ4 from rfl, cm_resto4, hd] at h
  exact h

/-- **The five-major P2 run as conforming majors** (`MajorRef`) for the oracle family `rfO`. -/
theorem rf_run5 : ∀ k < 5,
    MajorRef cmCfg rfO (cmLeaf5 k) (cmSeq5 k) (.cont (cmSeq5 (k + 1))) (cmAns5 k) := by
  intro k hk
  interval_cases k
  exacts [⟨rf_ans0, cm_refConform 0⟩, ⟨rf_ans1, cm_refConform 1⟩, ⟨rf_ans2, cm_refConform 2⟩,
    ⟨rf_ans3, cm_refConform 3⟩, ⟨rf_ans4, cm_refConform 4⟩]

/-- No watchdog revert at a started state with no watch armed. -/
theorem noWd_of {σ : Sig} {cfg : Cfg} {s : DState σ} {a : Ans σ} (hst : s.started = true)
    (hfs : s.fs = none) : ¬ WdRev cfg s a := by
  rintro ⟨-, h, -⟩
  have hs : seedState cfg s = s := by unfold seedState; rw [ite_eq_left hst]
  rw [hs, hfs] at h; cases h

/-- `HNN` along the five-major run (`hnn_step` at every major from the initial state). -/
theorem rf_hnn : ∀ k ≤ 5, HNN (cmSeq5 k) := by
  intro k hk
  induction k with
  | zero =>
    refine ⟨fun h hh => cmVals_hnn (f := 1) (r := 1) zero_le_one hh, fun r hr => ?_,
      fun w hw => ?_⟩
    · cases hr
    · cases hw
  | succ k ih => exact hnn_step rf_rs22 (ih (by omega)) (rf_run5 k (by omega))

/-- The states after the first major: started, no watch, the bypass off. -/
theorem cm_state5 : ∀ k, 1 ≤ k → k < 5 →
    (cmSeq5 k).started = true ∧ (cmSeq5 k).fs = none ∧ (cmSeq5 k).funnel.full = false := by
  intro k h1 h5
  interval_cases k
  · obtain ⟨h1, h2, h3, -⟩ := cm_S1; exact ⟨h1, h2, by show cmS1.funnel.full = false; rw [h3]⟩
  · obtain ⟨-, -, -, -, -, h1, h2, -⟩ := cm_S2
    exact ⟨h1, h2, by show cmS2.funnel.full = false; rw [cm_S2_funnel]⟩
  · obtain ⟨h1, h2, -, -, -, -, -, h3, -⟩ := cm_S3
    exact ⟨h1, h2, by show cmS3.funnel.full = false; rw [h3]⟩
  · obtain ⟨h1, h2, -⟩ := cm_S4
    refine ⟨h1, h2, ?_⟩
    show (vOut cmCfg cmS3 cmA3).F.full = false
    rw [vOut_full, cm_prelude3 _ rfl, cm_S3.2.2.2.2.2.2.2.1]

/-- No exceptional class fires at majors 1-4 of the run. -/
theorem cm_clean5 : ∀ k, 1 ≤ k → k < 5 → ∀ e, ¬ ExcAt cmCfg (cmLeaf5 k) (cmSeq5 k) (cmAns5 k) e := by
  intro k h1 h5
  obtain ⟨hst, hfs, -⟩ := cm_state5 k h1 h5
  have hb : (cmAns5 k).b2 = none := by interval_cases k <;> rfl
  have hl : cmLeaf5 k ≠ .accept .zero .commit ∧ (cmLeaf5 k).label ≠ .ROLLBACK := by
    interval_cases k <;> exact ⟨by simp [cmLeaf5], by simp [cmLeaf5, Leaf.label]⟩
  exact clean_of hst hfs hb hl.1 hl.2

/-- **`sr2_major_post` and `sr2_major` on the P2 run** (rule 6, witness 1). Major 0 is the seed
major (a pre-move) with an X1 stay; majors 1-4 are clean: the f-type commit `0 → ½` (A1), the
reduction resume at `x_r = ¾` (E2), the h-type commit `¾ → 17/20` (A2), the reduction resume at
`x_r = 19/20` (E2). -/
theorem p4_sr2_major_run :
    proj (cmSeq5 1) = proj (preludeState cmCfg (cmSeq5 0) (cmAns5 0)) ∧
    (∃ pr : ℝ, RefStep (cmP.strategy cmP.klvUpdate) cmCfg.K.σA
        (stepLS (proj (cmSeq5 2)).x pr) (proj (cmSeq5 1)) (proj (cmSeq5 2))) ∧
    ResumeStep cmP cmCfg.rrr (proj (cmSeq5 2)) (proj (cmSeq5 3)) ∧
    (∃ pr : ℝ, RefStep (cmP.strategy cmP.klvUpdate) cmCfg.K.σA
        (stepLS (proj (cmSeq5 4)).x pr) (proj (cmSeq5 3)) (proj (cmSeq5 4))) ∧
    ResumeStep cmP cmCfg.rrr (proj (cmSeq5 4)) (proj (cmSeq5 5)) := by
  have hmain : ¬ ExcAt cmCfg (cmLeaf5 0) (cmSeq5 0) (cmAns5 0) .boxProject ∧
      ¬ ExcAt cmCfg (cmLeaf5 0) (cmSeq5 0) (cmAns5 0) .fullStep ∧
      ¬ ExcAt cmCfg (cmLeaf5 0) (cmSeq5 0) (cmAns5 0) .zeroStep ∧
      ¬ ExcAt cmCfg (cmLeaf5 0) (cmSeq5 0) (cmAns5 0) .rollback :=
    ⟨fun h => by simp [ExcAt, cmAns5, cmA0] at h, fun h => by simp [ExcAt, cmLeaf5, Leaf.commits] at h,
      fun h => by simp [ExcAt, cmLeaf5] at h, fun h => by simp [ExcAt, cmLeaf5, Leaf.label] at h⟩
  have h0 := sr2_major_post cm_PK rf_rs22 (rf_hnn 0 (by omega)) (mirror_of rfl rfl)
    (rf_run5 0 (by omega)) rfl hmain
  have hm : ∀ k, 1 ≤ k → k < 5 → Mirror (cmSeq5 k) := fun k h1 h5 =>
    mirror_of (cm_state5 k h1 h5).2.1 (cm_state5 k h1 h5).2.2
  refine ⟨h0.2.2 rfl rfl, ?_, ?_, ?_, ?_⟩
  · exact (sr2_major cm_PK rf_rs22 (rf_hnn 1 (by omega)) (hm 1 le_rfl (by omega))
      (rf_run5 1 (by omega)) (cm_clean5 1 le_rfl (by omega))).1 rfl
  · exact (sr2_major cm_PK rf_rs22 (rf_hnn 2 (by omega)) (hm 2 (by omega) (by omega))
      (rf_run5 2 (by omega)) (cm_clean5 2 (by omega) (by omega))).2.1 rfl
  · exact (sr2_major cm_PK rf_rs22 (rf_hnn 3 (by omega)) (hm 3 (by omega) (by omega))
      (rf_run5 3 (by omega)) (cm_clean5 3 (by omega) (by omega))).1 rfl
  · exact (sr2_major cm_PK rf_rs22 (rf_hnn 4 (by omega)) (hm 4 (by omega) (by omega))
      (rf_run5 4 (by omega)) (cm_clean5 4 (by omega) (by omega))).2.1 rfl

/-- **`started_after_first`, `sr2_prefix` (`K₀ = 1`, `N = 5`), `MajorAns.major`,
`prelude_proj` (first conjunct, at major 1), `resumeStep_reductionArmF` (major 2's reduction
resume: `h_r = ¼ ≤ ½·½`), then `reductionArm_of_memberF` (the requester is inside its funnel,
`θ = ½ ≤ 100`, so the floor is inactive and the floored step is an Eq. (13) step), and `hnn_step`
(through `rf_hnn`) on the P2 run.** Re-routed 2026-12-18 (bounds re-pin Part A): the statement is
kept; its proof applied the retired `resumeStep_reductionArm`. -/
theorem p4_prefix_run :
    (∀ k, 1 ≤ k → k ≤ 5 → (cmSeq5 k).started = true) ∧
    (∃ (cls : ℕ → StepCls) (pr : ℕ → ℝ), ∀ k, 1 ≤ k → k < 5 →
      (cls k = .ref →
        RefStep (cmP.strategy cmP.klvUpdate) cmCfg.K.σA (stepLS (proj (cmSeq5 (k + 1))).x (pr k))
          (proj (cmSeq5 k)) (proj (cmSeq5 (k + 1))) ∨
        ((cmLeaf5 k).resumes = true ∧
          ResumeStep cmP cmCfg.rrr (proj (cmSeq5 k)) (proj (cmSeq5 (k + 1))))) ∧
      (cls k = .stay → proj (cmSeq5 (k + 1)) = proj (cmSeq5 k)) ∧
      (cls k = .undo → 1 < k ∧ cls (k - 1) = .ref ∧
        proj (cmSeq5 (k + 1)) = proj (cmSeq5 (k - 1)))) ∧
    Major cmCfg rfO (.accept .f .commit) cmS1 (.cont cmS2) ∧
    proj (preludeState cmCfg cmS1 cmA1) = proj cmS1 ∧
    SqpResume.ReductionArm cmP cmCfg.rrr (stepLS (proj cmS3).x 0) (proj cmS2) (proj cmS3) := by
  refine ⟨started_after_first cm_init (fun k hk => (rf_run5 k hk).1), ?_, rf_ans1.major,
    (prelude_proj cm_PK (rf_hnn 1 (by omega)) rfl).1 cm_S1.1 (noWd_of cm_S1.1 cm_S1.2.1), ?_⟩
  · refine sr2_prefix cm_PK rf_rs22 cm_init (rf_hnn 0 (by omega)) rf_run5 le_rfl
      (fun k h1 h5 => noWd_of (cm_state5 k h1 h5).1 (cm_state5 k h1 h5).2.1)
      (fun k h1 h5 => ⟨cm_clean5 k h1 h5 .boxProject, cm_clean5 k h1 h5 .zeroStep,
        cm_clean5 k h1 h5 .fullStep⟩)
      (fun _ => by simp [cmLeaf5, Leaf.label])
  · have h3 : cmS3.ev = cmVals (1 / 4) (1 / 4) := cm_S3.2.2.2.2.2.1
    have h2 : cmS2.ev = cmVals 0 (1 / 2) := cm_S2.2.2.2.2.2.2.2.1
    have hF := resumeStep_reductionArmF p4_sr2_major_run.2.2.1 ⟨_, rfl, by
      show (measV cmS3.ev).θ ≤ cmCfg.rrr * (measV cmS2.ev).θ
      rw [h3, h2]
      simp only [measV, cmVals, rv_toR, cmCfg]
      norm_num⟩
    -- the requester is inside its funnel (`θ = ½ ≤ 100`), so the floor is inactive
    refine SqpResume.reductionArm_of_memberF cmP _ (by norm_num [cmCfg]) ?_ hF
    show (measV cmS2.ev).θ ≤ cmS2.funnel.τ
    rw [h2, cm_S2_funnel]
    simp only [measV, cmVals, rv_toR]
    norm_num

/-! ## 3b. `sr2_major` on a clean stay (F2) -/

/-- **`sr2_major` on a clean stay**: the `ROUTED_RUNG/COLD` major (F2) of `SqpDriverP2Model`
(`cmT_major1`, at `cmT1` on `cmCfgT`, the radius at the floor) as a conforming major for `rfO`;
its projection does not move. DEGENERATE in its QP answer, as recorded there: the failed
`numError` answer with the step `p = 1/64` is contract-level (the linearised row asks for
`p = 1`, beyond the radius). -/
theorem p4_stay : proj cmT2 = proj cmT1 := by
  obtain ⟨-, -, -, -, -, hit, hsp, -, -, -, -, -, hfp, hqf, -⟩ :=
    optS_fields_of cmCfgT cmT1 cmAR (cmT_prelude1 _ rfl) rfl
  obtain ⟨hst, hfs, hF, hi, hs, hl, hev, -, -, hR, hfp1, hq1⟩ := cmT_S1
  have hpqp : Pqp cmCfgT (preludeState cmCfgT cmT1 cmAR) cmAR := by
    refine ⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩
    · rw [cmT_prelude1 _ rfl]; exact hl
    · rw [cmT_prelude1 _ rfl, hi, hs]; norm_num [cmCfgT]
  have hnot : (qsE cmAR).status ≠ .optimal := by simp [qsE, cmAR, cmA0, cmQsR]
  have hok : AnsOk cmCfgT rfO cmT1 cmAR := by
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
  have h := majorAns_routedRung (O := rfO) hok ⟨⟨hpqp, Or.inl rfl, hnot⟩,
    by simp [cmCfgT, cmCfg], hF1⟩ hRO hr (by simp)
  have hd : decide ((dispS cmCfgT cmT1 cmAR).fp = some cmAR.qs.fp) = false := by
    rw [hfp, hfp1]; simp
  rw [hd] at h
  have hconf : RefConform cmCfgT cmT1 cmAR := by
    refine ⟨fun hP => absurd hP.1.2.2 hnot, fun _ hF => absurd hF hF1, ?_⟩
    rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
    · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
    · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
    · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
    · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
    · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
    · simp [cmAR, cmA0] at hx
  have hnn : HNN cmT1 := by
    refine ⟨fun h hh => ?_, fun r hr => ?_, fun w hw => ?_⟩
    · rw [hev] at hh; exact cmVals_hnn zero_le_one hh
    · have : cmT1.rollback = none := rfl
      rw [this] at hr; cases hr
    · rw [hfs] at hw; cases hw
  exact (sr2_major cm_PK rf_rs22 hnn (mirror_of hfs (by rw [hF]))
    ⟨h, hconf⟩ (clean_of hst hfs rfl (by simp) (by simp [Leaf.label]))).2.2 rfl rfl

/-! ## 3c. W-A1: the funnel floor ACTIVE on the driver (bounds re-pin Part A, 2026-12-18)

The P2 run's major 2 (`LADDER_RESTORATION/RESUMED`, the reduction-arm resume to `x_r = ¾`)
replayed from a hand-built pre-state with the width lowered to `1/100`. -/

/-- W-A1's pre-state: the P2 run's requester at major 2 (`x = ½`, `f = 0`, `h_e = ½`, started,
no watch) with the width lowered to `τ = 1/100` (the requester OUTSIDE its funnel). RULE-LEVEL:
not claimed reachable from `Init`. -/
def cmS2F : DState cmSig := { cmS2 with funnel := ⟨1 / 100, 1 / 100, false, true, false⟩ }
/-- W-A1's resumed state: `cmS3` (`x_r = ¾`, `f = h_r = ¼`) with the floored width `¼`. -/
def cmS3F : DState cmSig := { cmS3 with funnel := ⟨1 / 4, 1 / 4, false, true, false⟩ }

theorem cmF_prelude2 : preludeState cmCfg cmS2F cmA2 = cmS2F := by
  obtain ⟨-, -, -, -, -, hst, hfs, -⟩ := cm_S2
  simp only [cmS2F, preludeState, seedState, hst, ite_true, watchState, hfs]
  rfl

/-- The requester state of W-A1 is major 2's with the lowered width. -/
theorem cmF_Q : dispS cmCfg cmS2F cmA2 = { cmQ with funnel := cmS2F.funnel } := by
  simp only [cmQ, dispS, preDispS, cmF_prelude2, cm_prelude2, dispatchState, qpState, buildState,
    show cmA2.b2 = none from rfl]
  simp only [show cmS2F.stale = cmS2.stale from rfl]
  split_ifs <;> rfl

/-- The resume writes of W-A1: Eq. (13) gives `½·¼ + ½·(1/100) = 13/100 < ¼`, and the floor
`admit_restored_point(¼)` lifts the width to `¼`. -/
theorem cmF_S3 : contState (resumeState cmCfg (admitState (dispS cmCfg cmS2F cmA2) false cmSub) cmSub
    (pt (3 / 4))) cmA2 = cmS3F := by
  rw [cmF_Q]
  have e : contState (resumeState cmCfg (admitState { cmQ with funnel := cmS2F.funnel } false cmSub)
      cmSub (pt (3 / 4))) cmA2 = { cmS3 with
        funnel := (FunnelSt.admit cmSub.hR.toR (FunnelSt.resume cmCfg.K cmSub.hR.toR cmS2F.funnel)) } :=
    rfl
  rw [e, cmS3F]
  simp only [FunnelSt.admit, FunnelSt.resume, cmS2F, cmCfg, cmK, cmSub, Rd.toR]
  norm_num

theorem cmF_ansOk2 : AnsOk cmCfg cmO cmS2F cmA2 := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [cmA2, cmQsInf], fun _ => rfl⟩,
    fun _ => ⟨by simp [cmA2, cmA0], by simp [cmA2, cmA0], fun _ => rfl⟩,
    fun h => absurd h.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
    fun h => absurd h.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
    fun h => absurd h.1.1.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h),
      fun h => absurd h.2.1 (by rintro (h | ⟨-, h⟩) <;> simp [cmA2, cmA0] at h)⟩

theorem cmF_pqp2 : Pqp cmCfg (preludeState cmCfg cmS2F cmA2) cmA2 := by
  obtain ⟨hi, hl, hsp, -⟩ := cm_S2
  refine ⟨cm_ptest _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩
  · rw [cmF_prelude2]; exact hl
  · rw [cmF_prelude2]; show cmS2.iter + cmS2.spentResto < 100
    rw [hi, hsp]; norm_num

theorem cmF_resto : restoStep cmCfg (dispS cmCfg cmS2F cmA2) cmSub cmSub =
    .resumed (resumeState cmCfg (admitState (dispS cmCfg cmS2F cmA2) false cmSub) cmSub
      (pt (3 / 4))) := by
  rw [cmF_Q]
  obtain ⟨hr, hi, hsp, -⟩ := cm_Q
  have hE : ¬ RefuseEntry cmCfg { cmQ with funnel := cmS2F.funnel } false := by
    rintro ⟨-, h | h⟩
    · cases h
    · exact h cm_admissible
  have hB : ¬ RefuseBudget cmCfg { cmQ with funnel := cmS2F.funnel } := by
    simp only [RefuseBudget]; rw [show ({ cmQ with funnel := cmS2F.funnel } : DState cmSig).iter = cmQ.iter from rfl,
      show ({ cmQ with funnel := cmS2F.funnel } : DState cmSig).spentResto = cmQ.spentResto from rfl, hi, hsp]
    simp [cmCfg]
  have hx : cmSub.xr = some (pt (3 / 4)) := rfl
  have h3 : ¬ (cmSub.rowsFin = true ∧ cmSub.r3 = true) := by simp [cmSub]
  unfold restoStep
  rw [ite_eq_right hE, ite_eq_right hB]
  simp only [hx]
  rw [ite_eq_right h3, ite_eq_left cm_resumeGate]

/-- W-A1 as a `Major` instance on `cmO` (the route of major 2, which reads no width). -/
theorem cmF_major2 : Major cmCfg cmO (.ladderRestoration .resumed false) cmS2F (.cont cmS3F) := by
  rw [← cmF_S3]
  refine major_ladderRestoration_iff.mpr ⟨cmA2, _, cmF_ansOk2, cmF_pqp2, rfl, rfl, rfl,
    fun r h => ?_, ?_, ⟨cmSub, cmSub, cmF_resto, fun _ => cm_subOk _, fun _ => cm_subOk _⟩, rfl,
    ?_, rfl⟩
  · have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this
  · rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h
  · simp [cmCfg]

/-- W-A1 as a conforming major for `rfO` (RS-22 added). -/
theorem rfF_ans2 :
    MajorAns cmCfg rfO (.ladderRestoration .resumed false) cmS2F (.cont cmS3F) cmA2 := by
  have h := majorAns_ladderRestoration (O := rfO) (o₁ := cmSub) (o₂ := cmSub) cmF_ansOk2 cmF_pqp2
    rfl rfl rfl (fun r h => by have := h.2.2.1; simp [cmA2, cmQsInf, cmQsOpt] at this)
    (by rintro ⟨⟨-, h, -⟩, -⟩; rcases h with h | h <;> simp [cmA2, cmQsInf] at h)
    (fun _ => (rf_subOk _).1) (fun _ => (rf_subOk _).1)
  have hd : decide (cmCfg.elasticSeed = true ∧ ∃ v, cmA2.lad.pE = some v ∧ ‖v‖ ≠ 0) = false := by
    simp [cmCfg]
  rw [cmF_resto, hd] at h
  rw [← cmF_S3]
  exact h

theorem rfF_conf : RefConform cmCfg cmS2F cmA2 := by
  refine refConform_of rfl rfl rfl (fun _ _ => rfl) ?_
  rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
  · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
  · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact cmVals_hnn (f := 1) (r := 0) le_rfl hh
  · simp [cmA2, cmA0] at hx

theorem rfF_hnn : HNN cmS2F := rf_hnn 2 (by omega)

theorem rfF_mirror : Mirror cmS2F := mirror_of cm_S2.2.2.2.2.2.2.1 rfl

theorem cmF_S3_ev : cmS3F.ev = cmVals (1 / 4) (1 / 4) := cm_S3.2.2.2.2.2.1

theorem cmF_θ3 : (measV cmS3F.ev).θ = 1 / 4 := by
  rw [cmF_S3_ev]; simp only [measV, cmVals, rv_toR]; norm_num

theorem cmF_θ2 : (measV cmS2F.ev).θ = 1 / 2 := by
  show (measV cmS2.ev).θ = 1 / 2
  rw [cm_S2.2.2.2.2.2.2.2.1]; simp only [measV, cmVals, rv_toR]; norm_num

open SqpResume in
/-- **The floor acting on the driver** (W-A1, bounds re-pin Part A, 2026-12-18, pin `af040ad00`).
RULE-LEVEL in its pre-state: `τ = 1/100` with the requester at `h = ½` is not claimed reachable
from `Init` here (it needs a transition that leaves the point outside its funnel). The route of
major 2 reads no width before the restoration shell (no judge call on the E2 route; the entry rule
reads counters, the resume gate reads `h_e` and the answer), so the leaf and every recorded reading
are `cm_major2`'s. The reduction gate holds with equality (`h_r = ¼ = κr·h_e`, `κr = ½`); Eq. (13)
gives `13/100 < ¼`, so the floor acts and `τ⁺ = ¼`: the resumed point sits ON the boundary. Proved
through `resumeState_tau`, `resumeState_member`, `sr2_major_post` (its resume conjunct),
`resumeStep_widens` (new form) and `resumeStep_reductionArmF`. The last conjunct is the A1
counterexample of the statement review on the driver: the conclusion of the retired
`resumeStep_reductionArm` (the Eq. (13) arm) is false here (RULE-LEVEL). -/
theorem p4_floor_active :
    Major cmCfg cmO (.ladderRestoration .resumed false) cmS2F (.cont cmS3F) ∧
      cmS2F.funnel.τ < (measV cmS3F.ev).θ ∧ cmS3F.funnel.τ = 1 / 4 ∧
      cmS3F.funnel.τ = cmP.floorRebase cmS2F.funnel.τ (measV cmS3F.ev).θ ∧
      Member cmS3F ∧ (measV cmS3F.ev).θ = cmS3F.funnel.τ ∧
      ResumeStep cmP cmCfg.rrr (proj cmS2F) (proj cmS3F) ∧
      ReductionArmF cmP cmCfg.rrr (stepLS (proj cmS3F).x 0) (proj cmS2F) (proj cmS3F) ∧
      ¬ SqpResume.ReductionArm cmP cmCfg.rrr (stepLS (proj cmS3F).x 0) (proj cmS2F)
        (proj cmS3F) := by
  have hτ2 : cmS2F.funnel.τ = 1 / 100 := rfl
  have hτ3 : cmS3F.funnel.τ = 1 / 4 := rfl
  -- the resumed width through `resumeState_tau` (the floor ACTIVE)
  have htau : cmS3F.funnel.τ = cmP.floorRebase cmS2F.funnel.τ (measV cmS3F.ev).θ := by
    rw [← cmF_S3]
    show (resumeState cmCfg (admitState (dispS cmCfg cmS2F cmA2) false cmSub) cmSub
      (pt (3 / 4))).funnel.τ = _
    rw [resumeState_tau cm_PK, cmF_S3, cmF_θ3]
    rfl
  -- membership through `resumeState_member` (RS-22 of `rfO`)
  have hmem : Member cmS3F := by
    rw [← cmF_S3]
    exact resumeState_member (O := rfO) (xr := pt (3 / 4))
      (i := subIn cmCfg (dispS cmCfg cmS2F cmA2) (candE cmCfg cmS2F cmA2) false)
      rf_rs22 (rf_subOk _).1
  -- the resume conjunct of `sr2_major_post`
  have hmain : ¬ ExcAt cmCfg (.ladderRestoration .resumed false) cmS2F cmA2 .boxProject ∧
      ¬ ExcAt cmCfg (.ladderRestoration .resumed false) cmS2F cmA2 .fullStep ∧
      ¬ ExcAt cmCfg (.ladderRestoration .resumed false) cmS2F cmA2 .zeroStep ∧
      ¬ ExcAt cmCfg (.ladderRestoration .resumed false) cmS2F cmA2 .rollback :=
    ⟨fun h => by simp [ExcAt, cmA2, cmA0] at h, fun h => by simp [ExcAt, Leaf.commits] at h,
      fun h => by simp [ExcAt] at h, fun h => by simp [ExcAt, Leaf.label] at h⟩
  have hRS : ResumeStep cmP cmCfg.rrr (proj cmS2F) (proj cmS3F) := by
    have := (sr2_major_post cm_PK rf_rs22 rfF_hnn rfF_mirror ⟨rfF_ans2, rfF_conf⟩ rfl hmain).2.1 rfl
    rwa [cmF_prelude2] at this
  have hgt : (proj cmS2F).s < (measV (proj cmS3F).x.2).θ := by
    show cmS2F.funnel.τ < (measV cmS3F.ev).θ
    rw [hτ2, cmF_θ3]; norm_num
  have hw := resumeStep_widens hRS hgt
  refine ⟨cmF_major2, hgt, hτ3, htau, hmem, (hw.2).symm, hRS, ?_, ?_⟩
  · refine resumeStep_reductionArmF hRS ⟨_, rfl, ?_⟩
    show (measV cmS3F.ev).θ ≤ cmCfg.rrr * (measV cmS2F.ev).θ
    rw [cmF_θ3, cmF_θ2]; norm_num [cmCfg]
  · rintro ⟨y, -, he⟩
    have e := congrArg St.s he
    have hy := congrArg St.x he
    simp only at e hy
    rw [← hy] at e
    change cmS3F.funnel.τ = cmP.rebase cmS2F.funnel.τ (measV cmS3F.ev).θ at e
    rw [hτ3, hτ2, cmF_θ3] at e
    norm_num [FunnelParams.rebase, cmP] at e

/-- **W-A1's numbers through the Part A arithmetic** (rule 6): `floorRebase_of_gt`
(`τ⁺ = h_r = ¼`), Eq. (13)'s `13/100`, all three conjuncts of `floorRebase_widens` (the widening
`6/25 = h_r − τ`, the floor's extra `3/25 = κ(h_r − τ)`, and the ratio to Eq. (13)'s widening),
`floorRebase_widen_iff`, the `∃` direction of `gate_widen_iff_floor` (`τ = 1/100 < κr·h_e = ¼`),
`gate_floorRebase_bound` ATTAINED (`max(13/100, ¼) = ¼ = τ⁺`), and the resume half of
`member_of_commit_or_resume` (with equality, `θ = τ⁺ = ¼`). W-A1 does not exercise
`gate_floor_inactive` or `reductionArm_of_memberF` (the requester is outside): those are exercised
on the P2 run's own resumes (`p4_prefix_run`, the inactive branch). -/
theorem p4_floor_active_apply :
    cmP.floorRebase (1 / 100) (1 / 4) = 1 / 4 ∧ cmP.rebase (1 / 100) (1 / 4) = 13 / 100 ∧
      cmP.floorRebase (1 / 100) (1 / 4) - 1 / 100 = 6 / 25 ∧
      cmP.floorRebase (1 / 100) (1 / 4) - cmP.rebase (1 / 100) (1 / 4) = 3 / 25 ∧
      cmP.floorRebase (1 / 100) (1 / 4) - 1 / 100 =
        (cmP.rebase (1 / 100) (1 / 4) - 1 / 100) / (1 - cmP.κ) ∧
      (1 / 100 : ℝ) < cmP.floorRebase (1 / 100) (1 / 4) ∧
      (∃ hr, 0 ≤ hr ∧ hr ≤ cmCfg.rrr * (1 / 2) ∧ (1 / 100 : ℝ) < cmP.floorRebase (1 / 100) hr) ∧
      cmP.floorRebase (1 / 100) (1 / 4) =
        max ((1 - cmP.κ) * (cmCfg.rrr * (1 / 2)) + cmP.κ * (1 / 100)) (cmCfg.rrr * (1 / 2)) ∧
      Member cmS3F := by
  have hlt : (1 / 100 : ℝ) < 1 / 4 := by norm_num
  have hw := cmP.floorRebase_widens hlt
  have hof := cmP.floorRebase_of_gt hlt
  have hreb : cmP.rebase (1 / 100) (1 / 4) = 13 / 100 := by
    norm_num [FunnelParams.rebase, cmP]
  have hg : (1 / 4 : ℝ) ≤ cmCfg.rrr * (1 / 2) := by norm_num [cmCfg]
  have hb := (SqpResume.gate_floorRebase_bound cmP (1 / 100) (1 / 2) (1 / 4) cmCfg.rrr hg).1
  refine ⟨hof, hreb, by rw [hw.1]; norm_num, by rw [hw.2.1]; norm_num [cmP], hw.2.2,
    (cmP.floorRebase_widen_iff _ _).mpr hlt,
    (SqpResume.gate_widen_iff_floor cmP (1 / 100) (1 / 2) cmCfg.rrr (by norm_num [cmCfg])
      (by norm_num)).mpr (by norm_num [cmCfg]), ?_, ?_⟩
  · refine le_antisymm hb ?_
    rw [hof]; norm_num [cmP, cmCfg]
  · -- the resume half of `member_of_commit_or_resume`
    have hmaj : MajorRef cmCfg rfO (.ladderRestoration .resumed false) cmS2F (.cont cmS3F) cmA2 :=
      ⟨rfF_ans2, rfF_conf⟩
    exact member_of_commit_or_resume (by norm_num [cmCfg, cmK]) rf_rs22 rfF_mirror hmaj
      (Or.inr rfl) (fun h => by simp [Leaf.commits] at h) (hnn_step rf_rs22 rfF_hnn hmaj)

/-! ## 4. `rollback_undo` and `fs_disarm_absorbing` -/

/-- The run 0, 1 of the P2 run followed by the `ROLLBACK/MEASURE` of `cm_majorRb`. -/
def rbSeq : ℕ → DState cmSig
  | 0 => cmS0
  | 1 => cmS1
  | 2 => cmS2
  | _ => contState (rollbackState cmCfg cmSnap () cmS2) cmArb

def rbLeaf : ℕ → Leaf
  | 0 => .rejectShrink .armijo false
  | 1 => .accept .f .commit
  | _ => .rollback .measure

def rbAns : ℕ → Ans cmSig
  | 0 => cmA0
  | 1 => cmA1
  | _ => cmArb

theorem rb_run : ∀ k < 3, MajorAns cmCfg rfO (rbLeaf k) (rbSeq k) (.cont (rbSeq (k + 1))) (rbAns k) := by
  intro k hk
  interval_cases k
  · exact rf_ans0
  · exact rf_ans1
  · refine majorAns_rollbackMeasure (ansOk_of_kf rfl) rfl cmS2_rollback
      ⟨cm_S2.2.2.2.2.2.2.1, ?_⟩
    rintro ⟨r, hr, hlt⟩
    rw [cmSnap_Δ] at hr
    have : r = 1 / 2 := (WithTop.coe_inj.mp hr).symm
    subst this; norm_num [cmCfg] at hlt

/-- **`rollback_undo` on a rollback after the commit of major 1** (DEGENERATE in its recorded
`kf = false`, as `cm_majorRb`), and **`fs_disarm_absorbing`** on major 1. -/
theorem p4_rollback_undo :
    (∃ j, 2 = j + 1 ∧ (rbLeaf j).commits = true ∧
      proj (rbSeq 3) = proj (buildState (preludeState cmCfg (rbSeq j) (rbAns j)) (rbAns j))) ∧
    (cmS2.started = true ∧ cmS2.fs = none) :=
  ⟨rollback_undo cm_init rb_run (by omega) rfl,
    fs_disarm_absorbing cm_S1.1 cm_S1.2.1 cm_major1⟩

/-! ## 5. Witness 2: `erase_run` on a toy classified sequence -/

def toyE : ℕ → ℕ
  | 0 => 0
  | 1 => 1
  | 2 => 1
  | 3 => 2
  | 4 => 1
  | _ => 3

def toyCls : ℕ → StepCls
  | 0 => .ref
  | 1 => .stay
  | 2 => .ref
  | 3 => .undo
  | _ => .ref

/-- **`erase_run` on five steps: a reference step, a stay, a reference step undone by the next
step, and a last reference step** (`R = (· < ·)` on ℕ). The erased run is `0 → 1 → 3`. -/
theorem p4_erase : ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 0 ∧ ι M ≤ 5 ∧ toyE (ι M) = toyE 5 ∧
    (∀ j < M, ι j < ι (j + 1)) ∧ ∀ j < M, toyE (ι j) < toyE (ι (j + 1)) := by
  refine erase_run (· < ·) toyE toyCls 5 (fun k hk hc => ?_) (fun k hk hc => ?_)
    (fun k hk hc => ?_)
  · interval_cases k <;> simp_all [toyCls, toyE]
  · interval_cases k <;> simp_all [toyCls, toyE]
  · interval_cases k <;> simp_all [toyCls, toyE]

/-! ## 6. Witness 3: the watchdog restore, attained exactly once -/

/-- The warm full-step configuration: `cmCfg` with `warm_state_ingest` and `warm_full_step` on
(no warm width). -/
def wdCfg : Cfg := { cmCfg with warmIngest := true, warmFullStep := true }

/-- Major 0's answers: `cmA0` with the residual reading `1`. -/
def wdA0 : Ans cmSig := { cmA0 with resid := rv 1 }

/-- Major 1's answers: the zero step of `cmAZ` with the residual reading `2`. -/
def wdA1 : Ans cmSig := { cmAZ with resid := rv 2 }

/-- Major 2's answers: the residual reading `3`, and the exit test's convergence reading.
DEGENERATE: `converged = true` is FALSE at the restored point `x = 0`, where `h = 1`; it is
recorded only to end the run (the exit test then finishes it). -/
def wdA2 : Ans cmSig := { cmAZ with resid := rv 3, converged := true }

theorem rdLt_rv (x y : ℝ) : rdLt (rv x) (rv y) ↔ x < y := by
  constructor
  · rintro ⟨x', y', hx, hy, h⟩
    simp only [rv, Rd.val.injEq] at hx hy
    subst hx hy
    exact EReal.coe_lt_coe_iff.mp h
  · intro h; exact ⟨x, y, rfl, rfl, EReal.coe_lt_coe_iff.mpr h⟩

theorem rdLt_rv_top (x : ℝ) : rdLt (rv x) (.val ⊤) := ⟨x, ⊤, rfl, rfl, EReal.coe_lt_top x⟩

/-- The watch armed by the seed. -/
def wdW0 : FsWatch cmSig := ⟨pt 0, 0, 0, cmVals 1 1, .val ⊤, .val ⊤, 0, 0⟩

/-- The watch after major 0's observation (residual `1`, a new best at `x = 0`). -/
def wdW1 : FsWatch cmSig := ⟨pt 0, 0, 0, cmVals 1 1, rv 1, rv 1, 0, 0⟩

/-- The watch after major 1's observation (residual `2`: one growth, one major since the best). -/
def wdW2 : FsWatch cmSig := ⟨pt 0, 0, 0, cmVals 1 1, rv 1, rv 2, 1, 1⟩

theorem wd_seed0 : seedState wdCfg cmS0 =
    { cmS0 with funnel := ⟨100, 100, false, true, true⟩, started := true, fs := some wdW0 } := by
  simp [seedState, cmS0, wdCfg, cmCfg, cmK, FunnelSt.reset, FunnelSt.beginFull, cmVals, wdW0]
  norm_num

theorem wd_watch0 : watchState wdCfg wdA0.resid (seedState wdCfg cmS0) =
    { cmS0 with funnel := ⟨100, 100, false, true, true⟩, started := true, fs := some wdW1 } := by
  rw [wd_seed0]
  unfold watchState
  simp only [show rdLt wdA0.resid wdW0.bres from rdLt_rv_top 1, ite_true]
  rfl

theorem wd_prelude0 : preludeState wdCfg cmS0 wdA0 =
    { cmS0 with funnel := ⟨100, 100, false, true, true⟩, started := true, fs := some wdW1 } := by
  unfold preludeState
  simp only
  rw [wd_watch0]
  rfl

theorem wd_optS0_fields : (optS wdCfg cmS0 wdA0).funnel = ⟨100, 100, false, true, true⟩ ∧
    (optS wdCfg cmS0 wdA0).ev = cmVals 1 1 ∧ (optS wdCfg cmS0 wdA0).fs = some wdW1 ∧
    (optS wdCfg cmS0 wdA0).x = pt 0 ∧ (optS wdCfg cmS0 wdA0).latch = ⟨false, false, false⟩ ∧
    (optS wdCfg cmS0 wdA0).iter = 0 ∧ (optS wdCfg cmS0 wdA0).spentResto = 0 ∧
    (optS wdCfg cmS0 wdA0).started = true := by
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, wd_prelude0, buildState,
    show wdA0.b2 = none from rfl]
  split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem notZero_of {σ : Sig} {cfg : Cfg} {a : Ans σ} (h : (qsE a).regionLimited = true) :
    ¬ ZeroStep cfg (qsE a) := fun hz => by rw [hz.1] at h; cases h

theorem wd_judge0 :
    judge wdCfg.K (optS wdCfg cmS0 wdA0).funnel
        (mainCtx (preludeState wdCfg cmS0 wdA0) (optS wdCfg cmS0 wdA0) wdA0) =
      (.acceptF, .none, ⟨100, 100, true, true, true⟩) := by
  obtain ⟨hF, hE, -⟩ := wd_optS0_fields
  simp only [mainCtx, hF, hE, wd_prelude0]
  simp [judge, wdA0, cmA0, cmVals, cmQsOpt, cmS0]

/-- The committed point of major 0, `x = 0 + 1`. -/
def wdX1 : Vec cmSig.n := (optS wdCfg cmS0 wdA0).x + pt 1

def wdS1 : DState cmSig :=
  commitState wdCfg (optS wdCfg cmS0 wdA0) wdA0 wdX1
    (if (vOut wdCfg cmS0 wdA0).socApplied then wdA0.socA.seed else (qsE wdA0).seed) false
    (qsE wdA0).regionLimited (vOut wdCfg cmS0 wdA0).ctx
    (decide ((vOut wdCfg cmS0 wdA0).v = .acceptH)) (vOut wdCfg cmS0 wdA0).F

theorem wd_ansOk0 : AnsOk wdCfg rfO cmS0 wdA0 := by
  refine ⟨fun _ => trivial, fun _ => ⟨by simp [wdA0, cmA0, cmQsOpt], by simp [wdA0, cmA0, cmQsOpt]⟩,
    fun h => absurd h.2.1 (by simp [wdA0, cmA0]), fun h => absurd h.2.1 (by simp [wdCfg, cmCfg]),
    fun _ => evT_of wdCfg cmS0 wdA0 0 1 ?_ rfl ?_, fun h => absurd h.2.2.1 (by simp [wdCfg, cmCfg]),
      bx8_of_isSome rfl⟩
  · exact wd_optS0_fields.2.2.2.1
  · rw [cmEval_pt]; norm_num [wdA0, cmA0, cmF, cmC]

theorem wd_popt0 : Popt wdCfg cmS0 wdA0 := by
  refine ⟨⟨⟨ptest_of _ _ _ rfl rfl ?_ rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩, ?_⟩
  · rw [wd_prelude0]; rfl
  · rw [wd_prelude0]; simp [cmS0, wdCfg, cmCfg]
  · rintro ⟨-, h, -⟩; cases h

/-- **Major 0 of the warm run: `ACCEPT/FULL_STEP·COMMIT`** (A5): the seed arms the watch and the
bypass; the QP step `p = 1` (the linearised row's own step, binding at `Δ = 1`) is accepted
untested and committed at `x = 1`. -/
theorem wd_ans0 : MajorAns wdCfg rfO (.accept .fullStep .commit) cmS0 (.cont wdS1) wdA0 := by
  obtain ⟨h1, h2, h3, hsoc, hsr, hx, -⟩ := vOut_plain (cfg := wdCfg) (s := cmS0) (a := wdA0) rfl rfl
    (notZero_of rfl) rfl
  rw [wd_judge0] at h1 h2
  obtain ⟨-, -, hfs, -, hlat, -⟩ := wd_optS0_fields
  have hC0 : ¬ C0 (optS wdCfg cmS0 wdA0) wdA0 := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, wdA0, cmA0] at h
    · simp [wdA0, cmA0] at h
  refine majorAns_accept (xC := wdX1) wd_ansOk0 wd_popt0 (by rw [h1]; rfl) ?_
    (by rw [ite_eq_right hC0]) ?_ rfl
  · rw [hx]; rfl
  · rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (notZero_of rfl),
      ite_eq_left ⟨by rw [hfs]; rfl, by show (vOut wdCfg cmS0 wdA0).rc = .none; rw [h2]⟩]

theorem wd_S1 : wdS1.started = true ∧ wdS1.fs = some wdW1 ∧ wdS1.x = pt 1 ∧
    wdS1.ev = cmVals 1 0 ∧ wdS1.latch = ⟨false, false, false⟩ ∧ wdS1.iter = 1 ∧
    wdS1.spentResto = 0 ∧ wdS1.stale = true := by
  obtain ⟨-, -, hfs, hx, hlat, hit, hsp, hst⟩ := wd_optS0_fields
  simp only [wdS1, commitState, wdX1, hfs, hx, hlat, hit, hsp, hst]
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩ <;>
    first | trivial | (rw [pt_add, zero_add])

/-- An `AnsOk` at a major whose exit test fires: no oracle is read. -/
theorem ansOk_of_exit {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}
    (hT : ExitT cfg (preludeState cfg s a) a) : AnsOk cfg O s a := by
  have hP : ¬ Ptest cfg (preludeState cfg s a) a := fun h => h.2 hT
  exact ⟨fun h => absurd h hP, fun h => absurd h.1 hP, fun h => absurd h.1.1 hP,
    fun h => absurd h.1.1.1 hP, fun h => absurd h.1.1 hP, fun h => absurd h.1.1.1.1 hP,
    fun h => absurd h.1.1 hP⟩

theorem wd_watch1 : watchState wdCfg wdA1.resid wdS1 = { wdS1 with fs := some wdW2 } := by
  unfold watchState
  rw [wd_S1.2.1]
  have h1 : ¬ rdLt wdA1.resid wdW1.bres := fun h => by
    have := (rdLt_rv 2 1).mp h; norm_num at this
  have h2 : rdLt wdW1.prevRes wdA1.resid := (rdLt_rv 1 2).mpr (by norm_num)
  simp only [h1, h2, ite_false, ite_true]
  rfl

theorem wd_seed1 : seedState wdCfg wdS1 = wdS1 := by
  unfold seedState; rw [ite_eq_left wd_S1.1]

theorem wd_prelude1 : preludeState wdCfg wdS1 wdA1 = { wdS1 with fs := some wdW2 } := by
  unfold preludeState
  simp only
  rw [wd_seed1, wd_watch1]
  rfl

theorem wd_optS1_fields : (optS wdCfg wdS1 wdA1).fs = some wdW2 ∧ (optS wdCfg wdS1 wdA1).x = pt 1 ∧
    (optS wdCfg wdS1 wdA1).latch = ⟨false, false, false⟩ ∧ (optS wdCfg wdS1 wdA1).iter = 1 ∧
    (optS wdCfg wdS1 wdA1).spentResto = 0 ∧ (optS wdCfg wdS1 wdA1).started = true ∧
    (dispS wdCfg wdS1 wdA1).x = pt 1 := by
  obtain ⟨hst, -, hx, -, hlat, hit, hsp, -⟩ := wd_S1
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState, wd_prelude1, buildState,
    show wdA1.b2 = none from rfl]
  split_ifs <;> exact ⟨rfl, hx, hlat, hit, hsp, hst, hx⟩

theorem wd_zero1 : ZeroStep wdCfg (qsE wdA1) := cm_zero

/-- The committed point of major 1, `x = 1 + 0`. -/
def wdX2 : Vec cmSig.n := (optS wdCfg wdS1 wdA1).x + pt 0

def wdS2 : DState cmSig :=
  commitState wdCfg (optS wdCfg wdS1 wdA1) wdA1 wdX2
    (if (vOut wdCfg wdS1 wdA1).socApplied then wdA1.socA.seed else (qsE wdA1).seed) false
    (qsE wdA1).regionLimited (vOut wdCfg wdS1 wdA1).ctx
    (decide ((vOut wdCfg wdS1 wdA1).v = .acceptH)) (vOut wdCfg wdS1 wdA1).F

/-- **Major 1 of the warm run: `ACCEPT/ZERO·COMMIT`** (A4) at `x = 1`, the feasible set's only
point, where the linearised row's own step is `p = 0` (GENUINE). The watch observes the residual
`2 > 1`: one growth. -/
theorem wd_ans1 : MajorAns wdCfg rfO (.accept .zero .commit) wdS1 (.cont wdS2) wdA1 := by
  obtain ⟨hv, hsoc, hsr, hxT⟩ := vOut_zero (cfg := wdCfg) (s := wdS1) (a := wdA1) rfl rfl
    wd_zero1 rfl
  obtain ⟨-, -, hlat, hit, hsp, -, hdx⟩ := wd_optS1_fields
  have hpl : (preludeState wdCfg wdS1 wdA1).latch.intr = false := by
    rw [wd_prelude1]; show wdS1.latch.intr = false; rw [wd_S1.2.2.2.2.1]
  have hP0 : Popt0 wdCfg wdS1 wdA1 := by
    refine ⟨⟨ptest_of _ _ _ rfl rfl hpl rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl, rfl⟩
    rw [wd_prelude1]
    show wdS1.iter + wdS1.spentResto < 100
    rw [wd_S1.2.2.2.2.2.1, wd_S1.2.2.2.2.2.2.1]; norm_num
  have hP : Popt wdCfg wdS1 wdA1 := ⟨hP0, fun h => by simp [wdA1, cmAZ, cmA0] at h⟩
  have hok : AnsOk wdCfg rfO wdS1 wdA1 := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [wdA1, cmAZ, cmQsZero, cmQsOpt], by
      simp [wdA1, cmAZ, cmQsZero, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [wdA1, cmAZ, cmA0]),
      fun h => absurd h.2.1 (by simp [wdCfg, cmCfg]),
      fun _ => evT_of wdCfg wdS1 wdA1 1 0 hdx rfl ?_, fun h => absurd h.2.2.1 (by simp [wdCfg, cmCfg]),
      bx8_of_isSome rfl⟩
    rw [cmEval_pt]; norm_num [wdA1, cmAZ, cmF, cmC]
  have hC0 : ¬ C0 (optS wdCfg wdS1 wdA1) wdA1 := by
    rw [C0, hlat]
    rintro (h | h)
    · simp [pushLatch, wdA1, cmAZ, cmA0] at h
    · simp [wdA1, cmAZ, cmA0] at h
  refine majorAns_accept (xC := wdX2) hok hP (by rw [hv]; rfl) ?_ (by rw [ite_eq_right hC0]) ?_ rfl
  · rw [hxT]; rfl
  · rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp), ite_eq_left wd_zero1]

theorem wd_S2 : wdS2.started = true ∧ wdS2.fs = some wdW2 ∧ wdS2.ev = cmVals 1 0 := by
  obtain ⟨hfs, -, -, -, -, hst, -⟩ := wd_optS1_fields
  simp only [wdS2, commitState, hfs, hst]
  exact ⟨trivial, trivial, rfl⟩

theorem wd_seed2 : seedState wdCfg wdS2 = wdS2 := by
  unfold seedState; rw [ite_eq_left wd_S2.1]

/-- **The watchdog revert at major 2**: the residual `3 > 2` is the second consecutive growth
(`kWarmResidualGrowthMax = 2`), so the prelude restores the best point `x = 0` and disarms. -/
theorem wd_rev2 : WdRev wdCfg wdS2 wdA2 := by
  refine ⟨rfl, by rw [wd_seed2, wd_S2.2.1]; rfl, ?_⟩
  rw [wd_seed2]
  unfold watchState
  rw [wd_S2.2.1]
  have h1 : ¬ rdLt wdA2.resid wdW2.bres := fun h => by
    have := (rdLt_rv 3 1).mp h; norm_num at this
  have h2 : rdLt wdW2.prevRes wdA2.resid := (rdLt_rv 2 3).mpr (by norm_num)
  simp only [h1, h2, ite_false, ite_true]
  rw [ite_eq_left (by decide)]

/-- **Major 2 of the warm run: `FINISH_TEST/CONVERGED`**, after the revert. -/
theorem wd_ans2 : ∃ c r, MajorAns wdCfg rfO c wdS2 r wdA2 := by
  have hT : ExitT wdCfg (preludeState wdCfg wdS2 wdA2) wdA2 := Or.inl rfl
  exact ⟨_, _, majorAns_finishTest (ansOk_of_exit hT) rfl hT (fun h => by
    have := h.1; simp [wdA2] at this)⟩

def wdSeq : ℕ → DState cmSig
  | 0 => cmS0
  | 1 => wdS1
  | _ => wdS2

def wdLeaf : ℕ → Leaf
  | 0 => .accept .fullStep .commit
  | _ => .accept .zero .commit

def wdAns : ℕ → Ans cmSig
  | 0 => wdA0
  | 1 => wdA1
  | _ => wdA2

theorem wd_run : ∀ k < 2, MajorAns wdCfg rfO (wdLeaf k) (wdSeq k) (.cont (wdSeq (k + 1))) (wdAns k) := by
  intro k hk
  interval_cases k
  · exact wd_ans0
  · exact wd_ans1

theorem wd_init : Init wdCfg cmS0 :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- The watchdog count of the warm run is EXACTLY one (at major 2). -/
theorem wd_count_eq_one :
    ((Finset.range 3).filter (fun k => WdRev wdCfg (wdSeq k) (wdAns k))).card = 1 := by
  rw [Finset.card_eq_one]
  refine ⟨2, ?_⟩
  ext k
  simp only [Finset.mem_filter, Finset.mem_range, Finset.mem_singleton]
  constructor
  · rintro ⟨hk, hw⟩
    interval_cases k
    · exfalso
      have := hw.2.2
      rw [show wdSeq 0 = cmS0 from rfl, show wdAns 0 = wdA0 from rfl, wd_watch0] at this
      cases this
    · exfalso
      have := hw.2.2
      rw [show wdSeq 1 = wdS1 from rfl, show wdAns 1 = wdA1 from rfl, wd_seed1, wd_watch1] at this
      cases this
    · rfl
  · rintro rfl
    exact ⟨by norm_num, wd_rev2⟩

/-- `HNN` along the warm run (`hnn_step` at majors 0 and 1). -/
theorem wd_hnn : HNN wdS2 := by
  have h0 : HNN cmS0 := rf_hnn 0 (by omega)
  have hc : ∀ (a : Ans cmSig) (s : DState cmSig), a.evC = cmVals 1 0 → a.evT = cmVals 1 0 →
      a.evF1 = cmVals 1 0 → a.b2 = none → a.socA.ev = cmVals 1 1 → a.srEv = cmVals 1 1 →
      RefConform wdCfg s a := by
    intro a s hC hT hF hb hS hR
    refine refConform_of rfl rfl (hC.trans hT.symm) (fun _ _ => hC.trans hF.symm) ?_
    rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
    · rw [hT] at hh; exact cmVals_hnn le_rfl hh
    · rw [hF] at hh; exact cmVals_hnn le_rfl hh
    · rw [hS] at hh; exact cmVals_hnn zero_le_one hh
    · rw [hR] at hh; exact cmVals_hnn zero_le_one hh
    · rw [hC] at hh; exact cmVals_hnn le_rfl hh
    · rw [hb] at hx; cases hx
  have h1 := hnn_step rf_rs22 h0 ⟨wd_ans0, hc wdA0 cmS0 rfl rfl rfl rfl rfl rfl⟩
  exact hnn_step rf_rs22 h1 ⟨wd_ans1, hc wdA1 wdS1 rfl rfl rfl rfl rfl rfl⟩

/-- **The watchdog witness** (rule 6, witness 3; `wd_restore_le_one` ATTAINED). On the warm
full-step configuration `wdCfg`, from `Init`: the seed arms the watch (major 0), the residual
grows twice (`1 → 2 → 3`), and major 2's prelude reverts to the best point. Applied:
`wd_restore_le_one` (`N = 2`, count EXACTLY 1, `wd_count_eq_one`), `wd_needs_arming` (on
`Reach cmS0 wdS2`), `prelude_proj` (second conjunct: the revert's projection is the clamped
re-base at the best point). DEGENERATE in the residual readings `1, 2, 3`: RECORDED, chosen to
grow; the KKT residual of this problem at `x = 0, 1, 1` (with `λ = 0`) is not that sequence. Also
DEGENERATE in major 2's `converged = true` (`wdA2`): false at the restored point `x = 0`, where
`h = 1`, and recorded only to end the run. -/
theorem p4_watchdog :
    ((Finset.range 3).filter (fun k => WdRev wdCfg (wdSeq k) (wdAns k))).card ≤ 1 ∧
    ((Finset.range 3).filter (fun k => WdRev wdCfg (wdSeq k) (wdAns k))).card = 1 ∧
    (wdCfg.warmIngest = true ∧ wdCfg.warmFullStep = true) ∧
    ∃ w, (seedState wdCfg wdS2).fs = some w ∧
      proj (preludeState wdCfg wdS2 wdA2) =
        ⟨(w.bx, w.bev), cmP.clampRebase (seedState wdCfg wdS2).funnel.τ (measV w.bev).θ⟩ := by
  have hreach : Reach wdCfg rfO cmS0 wdS2 :=
    (Relation.ReflTransGen.single ⟨_, wd_ans0.major⟩).tail ⟨_, wd_ans1.major⟩
  exact ⟨wd_restore_le_one wd_run, wd_count_eq_one, wd_needs_arming wd_init hreach wd_rev2,
    (prelude_proj cm_PK wd_hnn rfl).2 wd_rev2⟩

/-- **The cold corollary**: with the warm keys off (`cmCfg`), no reachable state has a watchdog
revert, whatever the oracles and the answers (`wd_needs_arming`, contrapositive). -/
theorem p4_cold_no_revert {O : Oracles cmSig} {s : DState cmSig} (hr : Reach cmCfg O cmS0 s)
    (a : Ans cmSig) : ¬ WdRev cmCfg s a := fun h => by
  have := (wd_needs_arming cm_init hr h).1
  simp [cmCfg] at this

/-! ## 7. Witness 4: an INFINITE budget-lifted run with QP readings honest in exact arithmetic

**Exact arithmetic only.** The readings below are the QP's own over ℝ. In IEEE double the run is
not followed for long: the multiplier `λ_k` (below) overflows near `k = 709` and `h_k = e^{-k}`
underflows near `k = 745`. The witness shows the hypotheses satisfiable in the exact model, not
on a floating-point solve. It is a DIVERGENT tail (`x_k = k → ∞`): at positive tolerances no
convergent tail can satisfy the regime (`SqpDriverSr2.sr2_unbounded`); the convergent witness at
tolerance zero is `SqpDriverZeroTolWitness.p4_zero_tol` (added and REVIEWED 2026-12-18 by check).

**The problem.** One variable, ONE equality row: `f(x) = x`, `c(x) = e^{-x}`, `h = e^{-x}`
(EV-4), every evaluation at its own point (`lfO.ev`). Configuration `lfCfg`: `cmCfg` with
`Δinit = 2` (`Δmin = 1/100`, `Δmax = 10`; valid, `lf_valid`). Start `x_0 = 0` (`f = 0`, `h = 1`).

**The QP readings are the QP's own (GENUINE).** At `x_k = k` the linearised row
`c(x_k) + c'(x_k)·p = e^{-k}(1 - p) = 0` has exactly one solution, `p = 1`: the QP's feasible set
is `{1}` whatever its objective, so the answer is `optimal` with `p = 1`. The step is strictly
inside the radius (`|p| = 1 < Δ = 2`), so `regionLimited = false`; the zero-step test fails
because `‖p‖ = 1 > qpFeasTol` (`lf_notZero`). The commit's growth test needs a binding step
(`GrowsP`), so the radius stays `2` at every major: it neither grows without bound nor reaches the
floor. `pred = -(g·p + ½ H p²) = -(1 + μ_k/2)` with `g = f' = 1` and the exact Lagrangian Hessian
`H = λ_k c''(x_k) = λ_k e^{-k} = μ_k` at the QP's own multipliers (`λ_0 = 0`,
`λ_{k+1} = e^{k}(1 + μ_k)`, so `μ_{k+1} = (1 + μ_k)e^{-1}`; the value of `μ` does not depend on
the sign convention of `λ`). Under a positive semidefinite quasi-Newton Hessian the recorded value
would differ and stay negative; nothing below uses more than `pred < 0`.

**The acceptances are h-type.** `pred < 0 < δ·h²`, so the switching test fails; the trial's
`h_{k+1} = e^{-1} h_k ≤ β τ_k` because `τ_k ≥ h_k` (`lfTau_ge`, `lf_hn_le`); `judge` returns
`acceptH` with the (13) update (`lf_judge`). Every major is `ACCEPT/H·COMMIT` (`lf_major`).

**The driver readings.** `kf = true` and `qf = true` (all values finite), no B2, no elastic
route (the QP is optimal), no stop, no limit flag, no polish. `converged = false`: with the QP's
multipliers the stationarity residual is `1 - μ_k > 2/5` (`lf_stationarity`), far above
`optTol`. A multiplier re-estimate or a polish proposal (P7) would make the residual `0` (one
row, nonzero gradient), and the convergence test would then fire once `h ≤ feasTol`; the model
RECORDS `converged`, and this witness records the reading with the QP's multipliers.
`within = [h_k ≤ feasTol]` (read by no branch on this path). `resid` (read by no branch: no watch
is armed) records `max(1 - μ_k, h_k)`.

**The idealization.** Major `k` carries its own budget `maxIter = k + 1` (`lfC k`), the lift
`UMajorRef` allows. Under one fixed budget the run would end (`cont_run_length_le`).

**Why not the P2 problem** (`f = (1 - 2x)²`, `c = 1 - x`). There the linearised row's own step
`p = 1 - x` reaches the feasible optimum `x = 1` in one major whenever it fits the radius, and
from then on every QP step is `p = 0`, a zero-step commit: Rg-Z fails. Keeping the steps
nonzero with `x → 1` needs steps shorter than the QP's, i.e. a binding radius; but commits never
shrink the radius and `Δ ≥ Δmin` (`radius_ge_min_reach`), so the steps eventually lie strictly
inside the radius, the honest `regionLimited` is `false`, and the zero-step test fires once
`‖p‖ ≤ qpFeasTol`. So an infinite run in the regime on the P2 problem needs a false
`regionLimited = true` reading. Here `h → 0` with `x → ∞`, and the step keeps the length `1`. -/

section Lifted

/-- The evaluation of the lifted witness's problem: `f(x) = x`, ONE equality row
`c(x) = e^{-x}`, `h = |c(x)| = e^{-x}` (EV-4), finite. -/
def lfEval (x : Vec cmSig.n) : Vals cmSig := ⟨rv (coord x), rv (Real.exp (-(coord x))), true, ()⟩

/-- The configuration: `cmCfg` with the initial radius `Δinit = 2` (`Δmax = 10`). -/
def lfCfg : Cfg := { cmCfg with Δinit := ((2 : ℝ) : Radius) }

/-- Major `k`'s own budget (the lift): `maxIter := k + 1`. -/
def lfC (k : ℕ) : Cfg := { lfCfg with maxIter := k + 1 }

/-- The oracles: `rfO`, with `Ev` the evaluation of this problem. -/
def lfO : Oracles cmSig := { rfO with ev := fun _ x v => v = lfEval x }

/-- `μ_k = λ_k e^{-x_k}`, the exact Lagrangian Hessian `λ c''(x) = λ e^{-x}` at the iterate, with
the QP's own multipliers: `μ_0 = 0`, `μ_{k+1} = (1 + μ_k) e^{-1}`. -/
def lfMu : ℕ → ℝ
  | 0 => 0
  | k + 1 => (1 + lfMu k) * Real.exp (-1)

/-- The QP's multiplier `λ_k = μ_k e^{x_k}`. -/
def lfLam (k : ℕ) : ℝ := lfMu k * Real.exp k

/-- The width after major `k - 1` (after the seed for `k = 0`): `τ_0 = max(100, 1.25·1) = 100`,
`τ_{k+1} = (1-κ) h_{k+1} + κ τ_k` (FC:113). -/
def lfTau : ℕ → ℝ
  | 0 => 100
  | k + 1 => (1 - 1 / 2) * Real.exp (-((k : ℝ) + 1)) + 1 / 2 * lfTau k

/-- Major `k`'s QP answer at `x_k = k`: the linearised row `e^{-x}(1 - p) = 0` has the ONE
solution `p = 1`, inside the radius `2` (so `regionLimited = false`); `pred = -(g p + ½ H p²)`
with `g = f' = 1` and `H = μ_k`. -/
def lfQs (k : ℕ) : QpOut cmSig :=
  { cmQsOpt 1 with regionLimited := false, pred := rv (-(1 + lfMu k / 2)),
                   lamE := fun _ => lfLam (k + 1) }

/-- Major `k`'s answers. -/
def lfA (k : ℕ) : Ans cmSig :=
  { cmA0 with resid := rv (max (1 - lfMu k) (Real.exp (-(k : ℝ)))),
              within := decide (Real.exp (-(k : ℝ)) ≤ 1 / 1000), qs := lfQs k,
              evF1 := lfEval (pt ((k : ℝ) + 1)), evT := lfEval (pt ((k : ℝ) + 1)),
              evC := lfEval (pt ((k : ℝ) + 1)), lamC := (fun _ => lfLam (k + 1), 0),
              predT := rv (-(1 + lfMu k / 2)), predF1 := rv (-(1 + lfMu k / 2)),
              predFl := rv (-(1 + lfMu k / 2)) }

/-- The initial state: `x = 0`, `f = 0`, `h = 1`, `Δ = 2`. -/
def lfS0 : DState cmSig := { cmS0 with ev := lfEval (pt 0), Δ := ((2 : ℝ) : Radius) }

/-- The run: major `k` commits the QP step from `lfS k` (the `accept` constructor's writes). -/
def lfS : ℕ → DState cmSig
  | 0 => lfS0
  | k + 1 =>
    commitState (lfC k) (optS (lfC k) (lfS k) (lfA k)) (lfA k)
      ((optS (lfC k) (lfS k) (lfA k)).x + pt 1)
      (if (vOut (lfC k) (lfS k) (lfA k)).socApplied then (lfA k).socA.seed else (qsE (lfA k)).seed)
      false (qsE (lfA k)).regionLimited (vOut (lfC k) (lfS k) (lfA k)).ctx
      (decide ((vOut (lfC k) (lfS k) (lfA k)).v = .acceptH)) (vOut (lfC k) (lfS k) (lfA k)).F

theorem lf_qsE (k : ℕ) : qsE (lfA k) = lfQs k := by simp [qsE, lfA, cmA0]

theorem norm_pt (r : ℝ) : ‖pt r‖ = |r| := by
  have : Nonempty (Fin cmSig.n) := ⟨⟨0, Nat.one_pos⟩⟩
  exact (pi_norm_const (ι := Fin cmSig.n) r).trans (Real.norm_eq_abs r)

theorem lf_notZero (cfg : Cfg) (hq : cfg.qpFeasTol = 1 / 1000000000) (k : ℕ) :
    ¬ ZeroStep cfg (qsE (lfA k)) := by
  rintro ⟨-, v, hv, hle⟩
  rw [lf_qsE] at hv
  simp only [lfQs, cmQsOpt, Option.some.injEq] at hv
  subst hv
  rw [norm_pt, hq] at hle
  norm_num at hle

theorem lfMu_nonneg : ∀ k, 0 ≤ lfMu k
  | 0 => le_rfl
  | k + 1 => mul_nonneg (by linarith [lfMu_nonneg k]) (Real.exp_pos _).le

theorem lfTau_ge : ∀ k : ℕ, Real.exp (-(k : ℝ)) ≤ lfTau k
  | 0 => by simp [lfTau]
  | k + 1 => by
    have ih := lfTau_ge k
    have hle : Real.exp (-((k : ℝ) + 1)) ≤ Real.exp (-(k : ℝ)) :=
      Real.exp_le_exp.mpr (by linarith)
    simp only [lfTau, Nat.cast_succ]
    linarith

theorem lf_hn_le (k : ℕ) : Real.exp (-((k : ℝ) + 1)) ≤ 99 / 100 * lfTau k := by
  have h1 : Real.exp (-((k : ℝ) + 1)) = Real.exp (-(k : ℝ)) * Real.exp (-1) := by
    rw [← Real.exp_add]; ring_nf
  have h2 := Real.exp_neg_one_lt_d9
  have h3 := lfTau_ge k
  have h4 := Real.exp_pos (-(k : ℝ))
  rw [h1]
  nlinarith

/-- `judge` on a finite context, not in full-step mode, with the ceiling passed, switching failed
and the h-type test passed: `acceptH` with the (13) update (FC:98-110). -/
theorem judge_acceptH {K : FunnelK} {F : FunnelSt} {c : JCtx} {fo fn ho hn p : ℝ}
    (hfo : c.fOld.fin = some fo) (hfn : c.fNew.fin = some fn) (hho : c.hOld.fin = some ho)
    (hhn : c.hNew.fin = some hn) (hp : c.pred.fin = some p) (hfull : F.full = false)
    (h1 : hn ≤ F.τ) (h2 : ¬ K.δ * ho * ho ≤ p) (h3 : hn ≤ K.β * F.τ) :
    judge K F c =
      (.acceptH, .none, { F with τLast := F.τ, judged := true, τ := (1 - K.κ) * hn + K.κ * F.τ }) := by
  unfold judge
  rw [hfo, hfn, hho, hhn, hp]
  simp only [hfull, Bool.false_eq_true, ite_false, h1, not_true, h2, h3, ite_true]

/-- The build with no B2 keeps the fields the witness reads. -/
theorem build_fields {σ : Sig} {a : Ans σ} (hb : a.b2 = none) (q : DState σ) :
    (buildState q a).x = q.x ∧ (buildState q a).ev = q.ev ∧ (buildState q a).funnel = q.funnel ∧
      (buildState q a).fs = q.fs ∧ (buildState q a).latch = q.latch ∧
      (buildState q a).iter = q.iter ∧ (buildState q a).spentResto = q.spentResto ∧
      (buildState q a).started = q.started ∧ (buildState q a).Δ = q.Δ := by
  unfold buildState; simp only [hb]; split_ifs <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- The fields of the lifted run's state at major `k` that the next major reads. -/
def LfInv (k : ℕ) (s : DState cmSig) : Prop :=
  s.x = pt (k : ℝ) ∧ s.ev = lfEval (pt (k : ℝ)) ∧ s.fs = none ∧ s.iter = k ∧ s.spentResto = 0 ∧
    s.latch = ⟨false, false, false⟩ ∧ s.funnel.full = false ∧ s.Δ = ((2 : ℝ) : Radius) ∧
    s.eqb = false

/-- The post-prelude state at major `k`: `LfInv`, started, the width `τ_k`. -/
def LfPre (k : ℕ) (Q : DState cmSig) : Prop :=
  LfInv k Q ∧ Q.started = true ∧ Q.funnel.τ = lfTau k ∧ Q.funnel.init = true

theorem lf_inv0 : LfInv 0 (lfS 0) := by
  refine ⟨?_, ?_, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩
  · show pt 0 = pt ((0 : ℕ) : ℝ); simp
  · show lfEval (pt 0) = lfEval (pt ((0 : ℕ) : ℝ)); simp

theorem lf_pre0 (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) :
    LfPre 0 (preludeState cfg (lfS 0) (lfA 0)) := by
  have hseed : seedState cfg (lfS 0) =
      { lfS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    have hr : FunnelSt.reset cfg.K (lfS0.ev.h.toR) lfS0.funnel = ⟨100, 100, false, true, false⟩ := by
      rw [hK]
      simp [FunnelSt.reset, lfS0, lfEval, cmK, cmS0]
      norm_num
    unfold seedState
    simp only [show (lfS 0).started = false from rfl, Bool.false_eq_true, ite_false, hw]
    show { lfS0 with funnel := FunnelSt.reset cfg.K (lfS0.ev.h.toR) lfS0.funnel, started := true } = _
    rw [hr]
  have hpre : preludeState cfg (lfS 0) (lfA 0) =
      { lfS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    unfold preludeState
    simp only
    rw [hseed, watchState_none _ rfl]
    rfl
  rw [hpre]
  obtain ⟨h1, h2, -⟩ := lf_inv0
  exact ⟨⟨h1, h2, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩, rfl, rfl, rfl⟩

theorem lf_pre_succ (cfg : Cfg) (k : ℕ) (hI : LfPre (k + 1) (lfS (k + 1))) :
    LfPre (k + 1) (preludeState cfg (lfS (k + 1)) (lfA (k + 1))) := by
  rw [prelude_id_of cfg _ _ hI.2.1 hI.1.2.2.1 rfl]; exact hI

/-- The post-optimal state keeps the post-prelude fields (no B2). -/
theorem lf_optS (cfg : Cfg) (k : ℕ) :
    (optS cfg (lfS k) (lfA k)).x = (preludeState cfg (lfS k) (lfA k)).x ∧
    (optS cfg (lfS k) (lfA k)).ev = (preludeState cfg (lfS k) (lfA k)).ev ∧
    (optS cfg (lfS k) (lfA k)).funnel = (preludeState cfg (lfS k) (lfA k)).funnel ∧
    (optS cfg (lfS k) (lfA k)).fs = (preludeState cfg (lfS k) (lfA k)).fs ∧
    (optS cfg (lfS k) (lfA k)).latch = (preludeState cfg (lfS k) (lfA k)).latch ∧
    (optS cfg (lfS k) (lfA k)).iter = (preludeState cfg (lfS k) (lfA k)).iter ∧
    (optS cfg (lfS k) (lfA k)).spentResto = (preludeState cfg (lfS k) (lfA k)).spentResto ∧
    (optS cfg (lfS k) (lfA k)).started = (preludeState cfg (lfS k) (lfA k)).started ∧
    (optS cfg (lfS k) (lfA k)).Δ = (preludeState cfg (lfS k) (lfA k)).Δ ∧
    (dispS cfg (lfS k) (lfA k)).x = (preludeState cfg (lfS k) (lfA k)).x ∧
    ((preludeState cfg (lfS k) (lfA k)).eqb = false → (optS cfg (lfS k) (lfA k)).eqb = false) := by
  obtain ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9⟩ :=
    build_fields (a := lfA k) rfl (preludeState cfg (lfS k) (lfA k))
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState]
  refine ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9, h1, fun he => ?_⟩
  unfold buildState
  simp only [show (lfA k).b2 = none from rfl]
  split_ifs
  · rfl
  · exact he

/-- Major `k`'s judge: an h-type acceptance with the (13) update. -/
theorem lf_judge (cfg : Cfg) (hK : cfg.K = cmK) (k : ℕ)
    (hP : LfPre k (preludeState cfg (lfS k) (lfA k))) :
    judge cfg.K (optS cfg (lfS k) (lfA k)).funnel
        (mainCtx (preludeState cfg (lfS k) (lfA k)) (optS cfg (lfS k) (lfA k)) (lfA k)) =
      (.acceptH, .none, { (optS cfg (lfS k) (lfA k)).funnel with
          τLast := (optS cfg (lfS k) (lfA k)).funnel.τ, judged := true,
          τ := (1 - cfg.K.κ) * Real.exp (-((k : ℝ) + 1)) +
            cfg.K.κ * (optS cfg (lfS k) (lfA k)).funnel.τ }) := by
  obtain ⟨⟨-, hev, -, -, -, -, hfull, -⟩, -, hτ, -⟩ := hP
  obtain ⟨-, hE, hF, -⟩ := lf_optS cfg k
  have hτ' : (optS cfg (lfS k) (lfA k)).funnel.τ = lfTau k := by rw [hF, hτ]
  rw [hK]
  refine judge_acceptH (fo := k) (fn := (k : ℝ) + 1) (ho := Real.exp (-(k : ℝ)))
    (p := -(1 + lfMu k / 2)) ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_
  · show (optS cfg (lfS k) (lfA k)).ev.f.fin = _; rw [hE, hev]; exact rv_fin _
  · exact rv_fin _
  · show (preludeState cfg (lfS k) (lfA k)).ev.h.fin = _; rw [hev]; exact rv_fin _
  · exact rv_fin _
  · exact rv_fin _
  · rw [hF]; exact hfull
  · rw [hτ']; have := lf_hn_le k; have := lfTau_ge k
    have : 0 ≤ lfTau k := le_trans (Real.exp_pos _).le (lfTau_ge k)
    linarith
  · have := lfMu_nonneg k
    have : 0 ≤ 999 / 1000 * Real.exp (-(k : ℝ)) * Real.exp (-(k : ℝ)) := by positivity
    show ¬ 999 / 1000 * Real.exp (-(k : ℝ)) * Real.exp (-(k : ℝ)) ≤ -(1 + lfMu k / 2)
    linarith
  · rw [hτ']; exact lf_hn_le k

/-- After major `k` the next state is the next iterate, with the (13) width. -/
theorem lf_next (k : ℕ) (hP : LfPre k (preludeState (lfC k) (lfS k) (lfA k))) :
    LfPre (k + 1) (lfS (k + 1)) := by
  have hJ := lf_judge (lfC k) rfl k hP
  obtain ⟨⟨hx, hev, hfs, hit, hsp, hlat, hfull, hΔ, heqb⟩, hst, hτ, hinit⟩ := hP
  obtain ⟨ox, oev, oF, ofs, olat, oit, osp, ost, oΔ, -, oeqb⟩ := lf_optS (lfC k) k
  obtain ⟨-, -, h3, -⟩ := vOut_plain (cfg := lfC k) (s := lfS k) (a := lfA k) rfl rfl
    (lf_notZero _ rfl k) rfl
  rw [hJ] at h3
  have hng : ¬ GrowsP (lfC k).growth false (qsE (lfA k)).regionLimited
      (optS (lfC k) (lfS k) (lfA k)).Δ (vOut (lfC k) (lfS k) (lfA k)).ctx.pred
      (Rd.sub (optS (lfC k) (lfS k) (lfA k)).ev.f (vOut (lfC k) (lfS k) (lfA k)).ctx.fNew)
      (decide ((vOut (lfC k) (lfS k) (lfA k)).v = .acceptH)) := fun hg => by
    have := hg.2.1; rw [lf_qsE] at this; simp [lfQs] at this
  rw [lfS]
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩, ?_, ?_, ?_⟩ <;> simp only [commitState]
  · rw [ox, hx, pt_add]; push_cast; rfl
  · show lfEval (pt ((k : ℝ) + 1)) = _; push_cast; rfl
  · rw [ofs, hfs]
  · rw [oit, hit]
  · rw [osp, hsp]
  · rw [olat, hlat]; rfl
  · rw [h3]; show (optS (lfC k) (lfS k) (lfA k)).funnel.full = false; rw [oF, hfull]
  · rw [ite_eq_right hng, oΔ, hΔ]
  · exact oeqb heqb
  · rw [ost, hst]
  · rw [h3]
    show (1 - cmK.κ) * Real.exp (-((k : ℝ) + 1)) + cmK.κ * (optS (lfC k) (lfS k) (lfA k)).funnel.τ =
      lfTau (k + 1)
    rw [oF, hτ]; rfl
  · rw [h3]; show (optS (lfC k) (lfS k) (lfA k)).funnel.init = true; rw [oF, hinit]

/-- The invariant at every state after the first major. -/
theorem lf_inv_all : ∀ k, LfPre (k + 1) (lfS (k + 1))
  | 0 => lf_next 0 (lf_pre0 (lfC 0) rfl rfl)
  | k + 1 => lf_next (k + 1) (lf_pre_succ (lfC (k + 1)) k (lf_inv_all k))

/-- The post-prelude state at every major, for any configuration with the funnel constants and
no warm ingest (`lfC k`, `lfCfg`). -/
theorem lf_pre_all (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) :
    ∀ k, LfPre k (preludeState cfg (lfS k) (lfA k))
  | 0 => lf_pre0 cfg hK hw
  | k + 1 => lf_pre_succ cfg k (lf_inv_all k)

/-- **Major `k` of the lifted run, at its own budget `maxIter = k + 1`: `ACCEPT/H·COMMIT`.** -/
theorem lf_major (k : ℕ) :
    MajorAns (lfC k) lfO (.accept .h .commit) (lfS k) (.cont (lfS (k + 1))) (lfA k) := by
  have hP := lf_pre_all (lfC k) rfl rfl k
  have hJ := lf_judge (lfC k) rfl k hP
  obtain ⟨⟨hx, -, hfs, hit, hsp, hlat, -⟩, -⟩ := hP
  obtain ⟨-, -, -, ofs, olat, -, -, -, -, dx, -⟩ := lf_optS (lfC k) k
  obtain ⟨h1, -, -, hsoc, hsr, hxT, -⟩ := vOut_plain (cfg := lfC k) (s := lfS k) (a := lfA k) rfl
    rfl (lf_notZero _ rfl k) rfl
  rw [hJ] at h1
  have hok : AnsOk (lfC k) lfO (lfS k) (lfA k) := by
    refine ⟨fun _ => trivial, fun _ => ⟨by simp [lfA, lfQs, cmQsOpt], by simp [lfA, lfQs, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [lfA, cmA0]), fun h => absurd h.2.1 (by simp [lfC, lfCfg, cmCfg]),
      fun _ v hv => ?_, fun h => absurd h.2.2.1 (by simp [lfC, lfCfg, cmCfg]),
      bx8_of_isSome (by rw [lf_qsE]; rfl)⟩
    rw [show (qsV (lfC k) (lfS k) (lfA k)).p = (qsE (lfA k)).p from rfl, lf_qsE] at hv
    simp only [lfQs, cmQsOpt, Option.some.injEq] at hv
    subst hv
    show (lfA k).evT = lfEval ((dispS (lfC k) (lfS k) (lfA k)).x + pt 1)
    rw [dx, hx, pt_add]; rfl
  have hPo : Popt (lfC k) (lfS k) (lfA k) := by
    refine ⟨⟨⟨ptest_of _ _ _ rfl rfl (by rw [hlat]) rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl,
      by rw [lf_qsE]; rfl⟩, fun h => lf_notZero _ rfl k h.1⟩
    rw [hit, hsp]; show k + 0 < k + 1; omega
  have hC0 : ¬ C0 (optS (lfC k) (lfS k) (lfA k)) (lfA k) := by
    rw [C0, olat, hlat]
    rintro (h | h)
    · simp [pushLatch, lfA, cmA0] at h
    · simp [lfA, cmA0] at h
  refine majorAns_accept (xC := (optS (lfC k) (lfS k) (lfA k)).x + pt 1) hok hPo (by rw [h1]; rfl)
    ?_ (by rw [ite_eq_right hC0]) ?_ rfl
  · rw [hxT, lf_qsE]; rfl
  · have hfs' : ¬ ((optS (lfC k) (lfS k) (lfA k)).fs.isSome = true ∧
        (vOut (lfC k) (lfS k) (lfA k)).rc = .none) := fun h => by rw [ofs, hfs] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (lf_notZero _ rfl k), ite_eq_right hfs', h1]
    rfl

/-- The lifted run's answers conform (EV-4, EV-8). -/
theorem lf_refConform (cfg : Cfg) (hsoc : cfg.soc = false) (hrole : cfg.role = .main) (k : ℕ) :
    RefConform cfg (lfS k) (lfA k) := by
  refine refConform_of hsoc hrole rfl (fun h => absurd h.2.2 (by rw [lf_qsE]; simp [lfQs, cmQsOpt]))
    ?_
  have he : ∀ r : ℝ, ∀ h, (lfEval (pt r)).h.fin = some h → 0 ≤ h := fun r h hh => by
    simp only [lfEval, coord_pt, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact (Real.exp_pos _).le
  rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
  · exact he _ h hh
  · exact he _ h hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact he _ h hh
  · simp [lfA, cmA0] at hx

theorem lf_valid : lfCfg.Valid :=
  ⟨by norm_num [lfCfg, cmCfg], WithTop.coe_le_coe.mpr (by norm_num [lfCfg, cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [lfCfg, cmCfg]),
    fun _ => WithTop.coe_le_coe.mpr (by norm_num [lfCfg, cmCfg])⟩

theorem lf_Δmax : lfCfg.Δmax < ⊤ := WithTop.coe_lt_top _

theorem lf_qp14 : QP_14 lfO := cm_qp14

theorem lf_rs22 : RS_22 lfO := fun _ _ h => h.2

theorem lf_init : Init lfCfg (lfS 0) :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem lf_hnn0 : HNN (lfS 0) := by
  refine ⟨fun h hh => ?_, fun r hr => ?_, fun w hw => ?_⟩
  · simp only [lfS, lfS0, lfEval, coord_pt, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact (Real.exp_pos _).le
  · cases hr
  · cases hw

/-- `hrun`: every major is a budget-lifted conforming major (`M = k + 1`). -/
theorem lf_run : ∀ k, UMajorRef lfCfg lfO (.accept .h .commit) (lfS k) (.cont (lfS (k + 1))) (lfA k) :=
  fun k => ⟨k + 1, lf_major k, lf_refConform (lfC k) rfl rfl k⟩

/-- `heqb`: EQ-9 conformance with `on = id` (every basis is off). -/
theorem lf_eqb (k : ℕ) : EqbConform id lfCfg (lfS k) (lfA k) where
  rebuild _ h := absurd h (by show ¬ (false = true); decide)
  rung b h _ := by simp [lfA, cmA0] at h
  view hz _ := absurd hz (lf_notZero _ rfl k)
  handOff h := absurd h.1 (lf_notZero _ rfl k)

/-- `hreg` (`RegimeU`, read without the budget): no B2 answer, no zero-step commit, no armed
commit, at every major. -/
theorem lf_reg (k : ℕ) : RegimeU lfCfg (.accept .h .commit) (lfS k) (lfA k) := by
  refine ⟨fun h => by simp [lfA, cmA0] at h, fun h => by simp [ExcAt] at h, fun h => ?_⟩
  have := h.2.1
  rw [(lf_pre_all lfCfg rfl rfl k).1.2.2.1] at this
  cases this

/-- `hL1`: `f(x_k) = k ≥ 0`. -/
theorem lf_fbdd : ∃ L, ∀ k, L ≤ (measV (lfS k).ev).φ := by
  refine ⟨0, fun k => ?_⟩
  rcases k with _ | k
  · simp [measV, lfS, lfS0, lfEval]
  · rw [(lf_inv_all k).1.2.1]
    simp only [measV, lfEval, coord_pt, rv_toR]
    positivity

/-- **The run is infinite**: every major continues (honesty check, not a hypothesis). -/
theorem lf_infinite : ∀ k, Major (lfC k) lfO (.accept .h .commit) (lfS k) (.cont (lfS (k + 1))) :=
  fun k => (lf_major k).major

/-- **`h_k = e^{-k} → 0` along the whole run** (honesty check, computed directly). -/
theorem lf_h_tendsto :
    Filter.Tendsto (fun k => (measV (lfS k).ev).θ) Filter.atTop (nhds 0) := by
  have he : ∀ k, (measV (lfS k).ev).θ = Real.exp (-(k : ℝ)) := by
    intro k
    rcases k with _ | k
    · simp [measV, lfS, lfS0, lfEval]
    · rw [(lf_inv_all k).1.2.1]
      simp only [measV, lfEval, coord_pt, rv_toR]
      exact max_eq_right (Real.exp_pos _).le
  simp only [he]
  exact Real.tendsto_exp_neg_atTop_nhds_zero.comp tendsto_natCast_atTop_atTop

/-- **The infinite budget-lifted witness, applied** (rule 6, witness 4): every hypothesis of
`sr2_unbounded` and `sr2_h_tendsto` holds on the lifted run (`K₀ = 0`, `on = id`), and their
conclusions follow. The QP readings are honest in exact arithmetic (in IEEE double `λ_k` overflows
near `k = 709` and `h_k` underflows near `k = 745`). The tail diverges (`x_k = k`); it does not
witness a convergent run. -/
theorem p4_lifted :
    (∃ (ι : ℕ → ℕ) (pr : ℕ → ℝ) (Rs : ℕ → Prop) (K₁ : ℕ), StrictMono ι ∧
      (∀ j ≥ K₁,
        RefStep (cmP.strategy cmP.klvUpdate) lfCfg.K.σA
            (runLS (fun i => (proj (lfS (ι i))).x) pr) (proj (lfS (ι j))) (proj (lfS (ι (j + 1)))) ∨
          (Rs j ∧ ResumeStep cmP lfCfg.rrr (proj (lfS (ι j))) (proj (lfS (ι (j + 1)))))) ∧
      (∀ n, ((Finset.range n).filter Rs).card ≤ lfCfg.maxEntries) ∧
      (∀ k, ∃ j, k ≤ ι j)) ∧
    (∃ ι : ℕ → ℕ, StrictMono ι ∧
      Filter.Tendsto (fun j => (measV (lfS (ι j)).ev).θ) Filter.atTop (nhds 0)) :=
  ⟨sr2_unbounded (K₀ := 0) lf_valid lf_Δmax cm_PK lf_rs22 id lf_init lf_hnn0 lf_run lf_eqb
      (fun k _ => lf_reg k),
    sr2_h_tendsto (K₀ := 0) lf_valid lf_Δmax cm_PK (by norm_num [lfCfg, cmCfg, cmK])
      lf_rs22 id lf_init lf_hnn0 lf_run lf_eqb (fun k _ => lf_reg k) lf_fbdd⟩

/-- `μ_k < 3/5` at every major, so the stationarity residual `1 - μ_k` with the QP's own
multipliers stays above `2/5` (the support of the recorded `converged = false`). -/
theorem lfMu_lt : ∀ k, lfMu k < 3 / 5
  | 0 => by norm_num [lfMu]
  | k + 1 => by
    have ih := lfMu_lt k
    have h0 := lfMu_nonneg k
    have he := Real.exp_neg_one_lt_d9
    have hp := Real.exp_pos (-1)
    show (1 + lfMu k) * Real.exp (-1) < 3 / 5
    nlinarith

theorem lf_stationarity (k : ℕ) : 2 / 5 < 1 - lfMu k := by linarith [lfMu_lt k]

end Lifted

end

end SqpDriver

end GlobalizationProofs
