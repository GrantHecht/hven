import GlobalizationProofs.SqpDriverTranscription

/-!
# The SQP driver transition model, P1 long push: exhaustiveness and invariants (pin 907091f84)

Status: **P1 long push. REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c;
checked @ 0c1ffb925)** (PROCESS rule 2). Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).

* **Exhaustiveness (model level).** `Label.mem_all`, `Label.all_nodup`, `Label.all_length` (the
  22 labels); `Label.pushSite_sorted` and `Label.pushSite_injective` (the census: 22 distinct push
  lines of S, in push-site order); `Leaf.label_surjective`; the outcome-arm table
  `Leaf.ArmOk`/`Leaf.ContOk` with `major_term_arm`, `major_cont_leaf` and `arm_coverage` (every
  finishing arm has a leaf, every leaf's outcome is in the table). With `runMajor_cases` and
  `accept_has_step` (BX-8; QP-14 before the bounds re-pin) in `SqpDriverCases`, this is MODEL match-completeness. Model↔code
  completeness, for normal returns (exception unwinding is out of scope, `SqpDriver.lean`
  "Exclusions"), is the push-site census plus the Linux replay (worklist LBL-0), not a theorem.
* **The mirror invariant** `fs.isSome ↔ funnel.full` (design §1.2, S:5510-5517), carried with
  its companion `fs.isSome → started`: `mirror_step` (every continuing major preserves it) and
  `mirror_reach` (it holds on every state reachable from an initial state; `Init` states
  `funnel.full = false` since the decision on notes §7 correction 8, option (A), 2026-12-16).
* **At most one mutating verdict commits** (FH:227-235): `judge_tau`, `vOut_width`,
  `f1J_width`: across the up to four `judge` calls of a major, the width the major leaves is the
  major-start width or ONE h-type update of it, by the committed context with an `acceptH`
  verdict. The slack-reset retraction (S:11929) is what keeps it on the refused-parent path.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 1. Labels and the push-site census -/

theorem Label.mem_all (l : Label) : l ∈ Label.all := by cases l <;> simp [Label.all]

theorem Label.all_nodup : Label.all.Nodup := by decide

theorem Label.all_length : Label.all.length = 22 := rfl

/-- The census lines are strictly increasing in push-site order (S at the pin). -/
theorem Label.pushSite_sorted : (Label.all.map Label.pushSite).Pairwise (· < ·) := by decide

/-- **Push-site injectivity**: distinct labels push at distinct lines of S. -/
theorem Label.pushSite_injective : Function.Injective Label.pushSite := by
  intro l₁ l₂ h
  cases l₁ <;> cases l₂ <;> first | rfl | (simp [Label.pushSite] at h)

/-- Every label is the label of some leaf. -/
theorem Leaf.label_surjective : Function.Surjective Leaf.label := by
  intro l
  cases l
  exacts [⟨.rollback .measure, rfl⟩, ⟨.nonfiniteIterate false, rfl⟩, ⟨.stop .exitTest, rfl⟩,
    ⟨.finishTest .converged, rfl⟩, ⟨.hfCert, rfl⟩, ⟨.nonfiniteSubproblem false, rfl⟩,
    ⟨.ladderRung .shrink, rfl⟩, ⟨.ladderFeasibleExit, rfl⟩,
    ⟨.ladderRestoration .refused false, rfl⟩, ⟨.curvatureSwitch, rfl⟩,
    ⟨.failureStep .acceptF .commit, rfl⟩, ⟨.floorExitRouted .noRung, rfl⟩,
    ⟨.feasibleFailureExit .noRung, rfl⟩, ⟨.routedRestoration .refused .noRung, rfl⟩,
    ⟨.routedRung .shrink false, rfl⟩, ⟨.failureExit, rfl⟩, ⟨.eqbHandoffZero, rfl⟩,
    ⟨.floorExitReject, rfl⟩, ⟨.floorRestoration .refused, rfl⟩, ⟨.rejectShrink .none false, rfl⟩,
    ⟨.restoreVerdict .signature .refused, rfl⟩, ⟨.accept .f .commit, rfl⟩]

/-! ## 2. Outcome-arm coverage (the caller's switch, S:12238-12595) -/

/-- The finishing arm a terminal leaf takes (labels table, "arm" column). -/
def Leaf.ArmOk : Leaf → FinishArm → Prop
  | .nonfiniteIterate _, a => a = .manual
  | .stop _, a => a = .current
  | .finishTest .converged, a => a = .current
  | .finishTest (.limit _ b), a => a = if b = true then .budgetBest else .current
  | .hfCert, a => a = .current
  | .nonfiniteSubproblem _, a => a = .qpFailure
  | .ladderFeasibleExit, a => a = .qpFailure
  | .ladderRestoration k _, a => k ≠ .resumed ∧ a = .restorationSeed
  | .curvatureSwitch, a => a = .qpFailure
  | .failureStep _ sfx, a => sfx = .stopped ∧ a = .commitStopped
  | .floorExitRouted _, a => a = .qpFailure
  | .feasibleFailureExit _, a => a = .qpFailure
  | .routedRestoration k _, a => k ≠ .resumed ∧ a = .restorationQp
  | .failureExit, a => a = .qpFailure
  | .floorExitReject, a => a = .qpFailure
  | .floorRestoration k, a => k ≠ .resumed ∧ a = .restorationQp
  | .restoreVerdict _ k, a => k ≠ .resumed ∧ a = .restorationQp
  | .accept _ sfx, a => sfx = .stopped ∧ a = .commitStopped
  | _, _ => False

/-- The continuing leaves: the rollbacks, the rungs, the hand-off, the shrink, a resumed
restoration, and a committed failure step or accept. -/
def Leaf.ContOk : Leaf → Prop
  | .rollback _ => True
  | .ladderRung _ => True
  | .routedRung _ _ => True
  | .eqbHandoffZero => True
  | .rejectShrink _ _ => True
  | .ladderRestoration k _ => k = .resumed
  | .routedRestoration k _ => k = .resumed
  | .floorRestoration k => k = .resumed
  | .restoreVerdict _ k => k = .resumed
  | .failureStep _ sfx => sfx = .commit
  | .accept _ sfx => sfx = .commit
  | _ => False

theorem restoOutcome_term {arm arm' : FinishArm} {res : RestoResult σ} {s' : DState σ}
    (h : restoOutcome a arm res = .term arm' s') : res.kind ≠ .resumed ∧ arm' = arm := by
  cases res <;> simp_all [restoOutcome, RestoResult.kind]

theorem restoOutcome_cont {arm : FinishArm} {res : RestoResult σ} {s' : DState σ}
    (h : restoOutcome a arm res = .cont s') :
    ∃ q, res = .resumed q ∧ s' = contState q a := by
  cases res <;> simp_all [restoOutcome]

/-- Every terminal major's arm is the one its leaf's row of the table names. -/
theorem major_term_arm {c : Leaf} {arm : FinishArm} {s' : DState σ}
    (h : Major cfg O c s (.term arm s')) : c.ArmOk arm := by
  generalize ho : Outcome.term arm s' = o at h
  cases h with
  | nonfiniteIterate => cases ho; rfl
  | stopExitTest => cases ho; rfl
  | finishTest _ a k _ _ _ _ hk =>
    cases ho
    subst hk
    by_cases hc : a.converged = true
    · simp [hc, Leaf.ArmOk]
    · have hc' : a.converged = false := by simpa using hc
      cases hl : a.limit <;> cases hb : a.budgetBest <;> simp_all [Leaf.ArmOk]
  | hfCert => cases ho; rfl
  | nonfiniteSubproblem => cases ho; rfl
  | stopBuild => cases ho; rfl
  | stopDispatch => cases ho; rfl
  | stopLadder => cases ho; rfl
  | ladderFeasibleExit => cases ho; rfl
  | ladderRestoration => exact restoOutcome_term ho.symm
  | curvatureSwitch => cases ho; rfl
  | failureStep _ a v sfx _ _ _ _ _ hsfx =>
    dsimp only at ho
    split at ho
    · cases ho; exact ⟨‹_›, rfl⟩
    · cases ho
  | floorExitRouted => cases ho; rfl
  | feasibleFailureExit => cases ho; rfl
  | routedRestoration => exact restoOutcome_term ho.symm
  | failureExit => cases ho; rfl
  | floorExitReject => cases ho; rfl
  | floorRestoration => exact restoOutcome_term ho.symm
  | restoreVerdict => exact restoOutcome_term ho.symm
  | accept _ a xC sfx =>
    split at ho
    · cases ho; exact ⟨‹_›, rfl⟩
    · cases ho
  | _ => cases ho

/-- Every continuing major ends at a continuing leaf. -/
theorem major_cont_leaf {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s')) :
    c.ContOk := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | ladderRestoration _ a res =>
    obtain ⟨q, rfl, -⟩ := restoOutcome_cont ho.symm; rfl
  | routedRestoration _ a nr res =>
    obtain ⟨q, rfl, -⟩ := restoOutcome_cont ho.symm; rfl
  | floorRestoration _ a res =>
    obtain ⟨q, rfl, -⟩ := restoOutcome_cont ho.symm; rfl
  | restoreVerdict _ a why res =>
    obtain ⟨q, rfl, -⟩ := restoOutcome_cont ho.symm; rfl
  | failureStep _ a v sfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · show sfx = .commit
      cases sfx <;> simp_all
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · show sfx = .commit
      cases sfx <;> simp_all
  | rollbackMeasure => trivial
  | rollbackSubproblem => trivial
  | ladderRung => trivial
  | routedRung => trivial
  | eqbHandoffZero => trivial
  | rejectShrink => trivial
  | _ => cases ho

/-- **Outcome-arm coverage**: each of the seven finishing arms is the arm of some leaf in the
table (the caller's `switch` has no orphan arm in the model). -/
theorem arm_coverage (arm : FinishArm) : ∃ c : Leaf, c.ArmOk arm := by
  cases arm
  exacts [⟨.nonfiniteIterate false, rfl⟩, ⟨.hfCert, rfl⟩, ⟨.finishTest (.limit .iter true), rfl⟩,
    ⟨.failureExit, rfl⟩, ⟨.ladderRestoration .exited false, by decide, rfl⟩,
    ⟨.floorRestoration .exited, by decide, rfl⟩, ⟨.accept .f .stopped, rfl, rfl⟩]

/-! ## 3. The funnel's `full` flag and width under `judge` -/

@[simp] theorem judge_full (K : FunnelK) (F : FunnelSt) (c : JCtx) :
    (judge K F c).2.2.full = F.full := by
  unfold judge; split <;> (try split_ifs) <;> rfl

@[simp] theorem retract_full (F : FunnelSt) : (FunnelSt.retract F).full = F.full := by
  unfold FunnelSt.retract; split_ifs <;> rfl

@[simp] theorem noteUnjudged_full (F : FunnelSt) : (FunnelSt.noteUnjudged F).full = F.full := rfl

/-- `judge` stores the pre-judge width and raises `judged` (FC:42-44). -/
theorem judge_tauLast (K : FunnelK) (F : FunnelSt) (c : JCtx) :
    (judge K F c).2.2.τLast = F.τ ∧ (judge K F c).2.2.judged = true := by
  unfold judge; split <;> (try split_ifs) <;> exact ⟨rfl, rfl⟩

/-- **Only `acceptH` mutates the width** (FC:102-114): one `judge` call leaves the width, or
returns `acceptH` with the h-type update by its own context's `h_new`. -/
theorem judge_tau (K : FunnelK) (F : FunnelSt) (c : JCtx) :
    (judge K F c).2.2.τ = F.τ ∨
      ((judge K F c).1 = .acceptH ∧
        (judge K F c).2.2.τ = (1 - K.κ) * c.hNew.toR + K.κ * F.τ) := by
  unfold judge
  split
  · rename_i hn _ _ _ _ _ hhn _
    split_ifs <;> first | exact Or.inl rfl | exact Or.inr ⟨rfl, by simp [Rd.toR, hhn]⟩
  · exact Or.inl rfl

theorem judge_tau_of_ne {K : FunnelK} {F : FunnelSt} {c : JCtx}
    (h : (judge K F c).1 ≠ .acceptH) : (judge K F c).2.2.τ = F.τ :=
  (judge_tau K F c).resolve_right (fun h' => h h'.1)

theorem retract_judge_tau (K : FunnelK) (F : FunnelSt) (c : JCtx) :
    (FunnelSt.retract (judge K F c).2.2).τ = F.τ := by
  obtain ⟨h1, h2⟩ := judge_tauLast K F c
  simp [FunnelSt.retract, h2, h1]

/-! ## 4. The verdict pipeline: `full` and the width -/

section Pipe

variable {s₁ sO : DState σ}

theorem F1v_full : (F1v cfg s₁ sO a).full = sO.funnel.full := by
  unfold F1v firstV; split_ifs <;> simp

theorem verdictPipe_full : (verdictPipe cfg s₁ sO a).F.full = sO.funnel.full := by
  simp only [verdictPipe]
  split_ifs <;> simp [F1v_full]

/-- The update a width takes on an h-type acceptance by context `c`. -/
def upd (K : FunnelK) (c : JCtx) (τ : ℝ) : ℝ := (1 - K.κ) * c.hNew.toR + K.κ * τ

theorem F1v_tau :
    (F1v cfg s₁ sO a).τ = sO.funnel.τ ∨
      ((firstV cfg s₁ sO a).1 = .acceptH ∧
        (F1v cfg s₁ sO a).τ = upd cfg.K (mainCtx s₁ sO a) sO.funnel.τ) := by
  unfold F1v
  split_ifs with h1
  · left; unfold firstV; rw [ite_eq_right (fun h => h1.2 h.2), ite_eq_left h1.1]; rfl
  · unfold firstV
    split_ifs with h2 h3
    · exact Or.inl rfl
    · exact absurd ⟨h3, fun h => h2 ⟨h3, h⟩⟩ h1
    · exact judge_tau _ _ _

theorem F1v_tau_of_ne (h : (firstV cfg s₁ sO a).1 ≠ .acceptH) :
    (F1v cfg s₁ sO a).τ = sO.funnel.τ :=
  F1v_tau.resolve_right (fun h' => h h'.1)

theorem v1_of_acceptH (h : (firstV cfg s₁ sO a).1 = .acceptH) : v1 cfg s₁ sO a = .acceptH := by
  simp only [v1]; rw [ite_eq_right (by rw [h]; simp)]; exact h

theorem firstV_of_v1_reject (h : v1 cfg s₁ sO a = .reject) : (firstV cfg s₁ sO a).1 = .reject := by
  simp only [v1] at h; split_ifs at h with h1
  exact h

/-- The SOC context (S:11831: the original `pred_df`). -/
abbrev socCtxOf (s₁ sO : DState σ) (a : Ans σ) : JCtx :=
  { mainCtx s₁ sO a with fNew := a.socA.ev.f, hNew := a.socA.ev.h }

/-- The slack-reset context (S:11901). -/
abbrev srCtxOf (s₁ sO : DState σ) (a : Ans σ) : JCtx :=
  { mainCtx s₁ sO a with fNew := a.srEv.f, hNew := a.srEv.h }

/-- The pipeline's intermediate quantities, named as in `verdictPipe`. -/
abbrev jsOf (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Verdict × Cause × FunnelSt :=
  judge cfg.K (F1v cfg s₁ sO a) (socCtxOf s₁ sO a)

abbrev socRanP (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  SocGate cfg s₁ sO a ∧ a.socA.status = .optimal ∧ a.socA.p.isSome

abbrev socAppP (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  socRanP cfg s₁ sO a ∧ accepts (jsOf cfg s₁ sO a).1 = true

abbrev v2Of (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Verdict :=
  if socAppP cfg s₁ sO a then (jsOf cfg s₁ sO a).1 else v1 cfg s₁ sO a

abbrev F2Of (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : FunnelSt :=
  if socRanP cfg s₁ sO a then (jsOf cfg s₁ sO a).2.2 else F1v cfg s₁ sO a

abbrev srGateP (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  v2Of cfg s₁ sO a = .reject ∧ (firstV cfg s₁ sO a).2.1 = .ceiling ∧ ¬ socAppP cfg s₁ sO a ∧
    cfg.role = .sub ∧ cfg.slackReset = true ∧ a.evT.finite = true ∧ a.srEv.finite = true

abbrev jrOf (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Verdict × Cause × FunnelSt :=
  judge cfg.K (F2Of cfg s₁ sO a) (srCtxOf s₁ sO a)

abbrev srAccP (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  srGateP cfg s₁ sO a ∧ accepts (jrOf cfg s₁ sO a).1 = true

abbrev srAdmP (cfg : Cfg) (s₁ sO : DState σ) (a : Ans σ) : Prop :=
  srAccP cfg s₁ sO a ∧ a.srParentOk = true

theorem pipe_F : (verdictPipe cfg s₁ sO a).F =
    if srAdmP cfg s₁ sO a then (jrOf cfg s₁ sO a).2.2
    else if srAccP cfg s₁ sO a then FunnelSt.retract (jrOf cfg s₁ sO a).2.2
    else if srGateP cfg s₁ sO a then (jrOf cfg s₁ sO a).2.2 else F2Of cfg s₁ sO a := rfl

theorem pipe_v : (verdictPipe cfg s₁ sO a).v =
    if srAdmP cfg s₁ sO a then (jrOf cfg s₁ sO a).1 else v2Of cfg s₁ sO a := rfl

theorem pipe_ctx : (verdictPipe cfg s₁ sO a).ctx =
    if srAdmP cfg s₁ sO a then srCtxOf s₁ sO a
    else if socAppP cfg s₁ sO a then socCtxOf s₁ sO a else mainCtx s₁ sO a := rfl

/-- A rejected `v₂` leaves the major-start width in `F₂`. -/
theorem F2_tau_of_reject (h : v2Of cfg s₁ sO a = .reject) :
    (F2Of cfg s₁ sO a).τ = sO.funnel.τ := by
  have hsoc : SocGate cfg s₁ sO a → (F1v cfg s₁ sO a).τ = sO.funnel.τ := fun hg =>
    F1v_tau_of_ne (by rw [firstV_of_v1_reject hg.1]; decide)
  by_cases hR : socRanP cfg s₁ sO a
  · rw [F2Of, ite_eq_left hR, judge_tau_of_ne, hsoc hR.1]
    by_cases hA : socAppP cfg s₁ sO a
    · rw [v2Of, ite_eq_left hA] at h; rw [h]; decide
    · intro he
      exact hA ⟨hR, by rw [he]; rfl⟩
  · have hA : ¬ socAppP cfg s₁ sO a := fun h' => hR h'.1
    rw [v2Of, ite_eq_right hA] at h
    rw [F2Of, ite_eq_right hR]
    exact F1v_tau_of_ne (by rw [firstV_of_v1_reject h]; decide)

/-- **At most one mutating verdict commits (FH:227-235), the pipeline form.** Across the main
`judge` (S:11618), the SOC `judge` (S:11835) and the slack-reset `judge` with its retraction
(S:11901, 11929), the width the pipeline leaves is the major-start width `sO.funnel.τ`, or ONE
h-type update of it by the context the pipeline hands to the commit, with an `acceptH` verdict.
The SOC runs only after a reject, which leaves the width; the slack reset runs only after a reject
and, when its parent test refuses, retracts its own judgement. MODEL statement (ℝ width, FP-11). -/
theorem vOut_width :
    (verdictPipe cfg s₁ sO a).F.τ = sO.funnel.τ ∨
      ((verdictPipe cfg s₁ sO a).v = .acceptH ∧
        (verdictPipe cfg s₁ sO a).F.τ = upd cfg.K (verdictPipe cfg s₁ sO a).ctx sO.funnel.τ) := by
  rw [pipe_F, pipe_v, pipe_ctx]
  by_cases hA : srAdmP cfg s₁ sO a
  · rw [ite_eq_left hA, ite_eq_left hA, ite_eq_left hA]
    rw [← F2_tau_of_reject hA.1.1.1]
    exact judge_tau _ _ _
  · rw [ite_eq_right hA, ite_eq_right hA, ite_eq_right hA]
    by_cases hB : srAccP cfg s₁ sO a
    · rw [ite_eq_left hB]; left
      rw [retract_judge_tau]; exact F2_tau_of_reject hB.1.1
    · rw [ite_eq_right hB]
      by_cases hC : srGateP cfg s₁ sO a
      · rw [ite_eq_left hC]; left
        rw [judge_tau_of_ne (fun he => hB ⟨hC, by rw [he]; rfl⟩)]
        exact F2_tau_of_reject hC.1
      · rw [ite_eq_right hC]
        by_cases hS : socAppP cfg s₁ sO a
        · have hsoc : (F1v cfg s₁ sO a).τ = sO.funnel.τ :=
            F1v_tau_of_ne (by rw [firstV_of_v1_reject hS.1.1.1]; decide)
          rw [F2Of, v2Of, ite_eq_left hS.1, ite_eq_left hS, ite_eq_left hS, ← hsoc]
          exact judge_tau _ _ _
        · rw [v2Of, ite_eq_right hS, ite_eq_right hS]
          by_cases hR : socRanP cfg s₁ sO a
          · left
            have hsoc : (F1v cfg s₁ sO a).τ = sO.funnel.τ :=
              F1v_tau_of_ne (by rw [firstV_of_v1_reject hR.1.1]; decide)
            rw [F2Of, ite_eq_left hR, judge_tau_of_ne (fun he => hS ⟨hR, by rw [he]; rfl⟩), hsoc]
          · rw [F2Of, ite_eq_right hR]
            rcases F1v_tau (cfg := cfg) (s₁ := s₁) (sO := sO) (a := a) with h | h
            · exact Or.inl h
            · exact Or.inr ⟨v1_of_acceptH h.1, h.2⟩

/-- The failure-step form: its single `judge` call (S:11397) leaves the width or makes one
h-type update by the failure-step context. -/
theorem f1J_width :
    (f1J cfg s a).2.2.τ = (dispS cfg s a).funnel.τ ∨
      ((f1J cfg s a).1 = .acceptH ∧
        (f1J cfg s a).2.2.τ =
          upd cfg.K (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)
            (dispS cfg s a).funnel.τ) :=
  judge_tau _ _ _

end Pipe

/-- **At most one mutating verdict commits, the major form.** A committing leaf (a failure step
or an accept with `·COMMIT`) is reached on answers `a` admitted by `AnsOk` (the answers the
`Major` witness used), with that leaf's guard, its label computed from `a`, and the funnel the
commit installs; and the width it leaves is the major-start width as the commit reads it
(`(dispS cfg s a).funnel.τ`, the post-prelude width), or ONE h-type update of it AT THAT LEAF'S
CONTEXT with an `acceptH` verdict: the failure-step context `f1Ctx …` and `f1J`'s verdict for
`FAILURE_STEP` (S:11390-11397), the context the verdict pipeline hands to the commit
`(vOut …).ctx` and its verdict for `ACCEPT` (S:11616-11937). Never two updates in one major, and
never an update by a context other than the committed one. The answers are tied to the leaf, not
chosen freely: the leaf equation and `s'.funnel` both read the same `a`. P1 review fix round
2026-12-16, finding 5 (the earlier form had `a` and `ctx` as free existentials). MODEL statement
(ℝ width, FP-11; ℝ `h`, FP-9; NaN fails every comparison, FP-15). -/
theorem commit_width {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s'))
    (hc : c.commits = true) :
    ∃ a : Ans σ, AnsOk cfg O s a ∧
      ((Pfail cfg s a ∧ F1g cfg s a ∧ c = .failureStep (f1J cfg s a).1 .commit ∧
          s'.funnel = (f1J cfg s a).2.2 ∧
          (s'.funnel.τ = (dispS cfg s a).funnel.τ ∨
            ((f1J cfg s a).1 = .acceptH ∧
              s'.funnel.τ = upd cfg.K (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)
                (dispS cfg s a).funnel.τ))) ∨
        (Popt cfg s a ∧ accepts (vOut cfg s a).v = true ∧
          c = .accept (acceptKind cfg (optS cfg s a) a (vOut cfg s a)) .commit ∧
          s'.funnel = (vOut cfg s a).F ∧
          (s'.funnel.τ = (dispS cfg s a).funnel.τ ∨
            ((vOut cfg s a).v = .acceptH ∧
              s'.funnel.τ = upd cfg.K (vOut cfg s a).ctx (dispS cfg s a).funnel.τ)))) := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | failureStep _ a v sfx hok hP hcs hF1 hp hsfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho
      have e : sfx = .commit := by cases sfx <;> simp_all
      subst e
      refine ⟨a, hok, Or.inl ⟨hP, hF1, rfl, rfl, ?_⟩⟩
      rcases f1J_width (cfg := cfg) (s := s) (a := a) with e | e
      · exact Or.inl e
      · exact Or.inr e
  | accept _ a xC sfx hok hP hv hx hsfx =>
    split at ho
    · cases ho
    · cases ho
      have e : sfx = .commit := by cases sfx <;> simp_all
      subst e
      refine ⟨a, hok, Or.inr ⟨hP, hv, rfl, rfl, ?_⟩⟩
      rcases vOut_width (cfg := cfg) (s₁ := preludeState cfg s a) (sO := optS cfg s a) (a := a)
        with e | e
      · exact Or.inl e
      · exact Or.inr e
  | _ => simp [Leaf.commits] at hc

/-! ## 5. The mirror invariant `fs.isSome ↔ funnel.full` -/

/-- The mirror with its companion: the watch is set only after the funnel started. -/
def Mirror (s : DState σ) : Prop :=
  (s.fs.isSome = true ↔ s.funnel.full = true) ∧ (s.fs.isSome = true → s.started = true)

theorem mirror_congr {q s' : DState σ} (h1 : s'.fs = q.fs) (h2 : s'.funnel.full = q.funnel.full)
    (h3 : s'.started = q.started) (hm : Mirror q) : Mirror s' := by
  unfold Mirror; rw [h1, h2, h3]; exact hm

theorem mirror_seed (hm : Mirror s) : Mirror (seedState cfg s) := by
  by_cases hst : s.started = true
  · unfold seedState; rw [ite_eq_left hst]; exact hm
  · have hfs : s.fs = none := by
      cases h : s.fs with
      | none => rfl
      | some w => exact absurd (hm.2 (by simp [h])) hst
    have hfull : s.funnel.full = false := by
      have := hm.1; rw [hfs] at this; simpa using this
    unfold seedState; rw [ite_eq_right hst]; dsimp only
    split_ifs <;> (repeat' split) <;>
      simp [Mirror, FunnelSt.beginFull, FunnelSt.resume, FunnelSt.reset, hfs, hfull]

theorem mirror_watch (r : Rd) (hm : Mirror s) : Mirror (watchState cfg r s) := by
  unfold watchState
  split
  · exact hm
  · rename_i w hw
    have h1 : s.funnel.full = true := hm.1.mp (by simp [hw])
    have h2 : s.started = true := hm.2 (by simp [hw])
    dsimp only
    split_ifs <;> simp [Mirror, FunnelSt.resume, h1, h2]

theorem mirror_prelude (hm : Mirror s) : Mirror (preludeState cfg s a) := by
  have h := mirror_watch (cfg := cfg) a.resid (mirror_seed (cfg := cfg) hm)
  unfold preludeState
  split <;> exact mirror_congr rfl rfl rfl h

/-- The post-prelude states keep the three mirror fields. -/
theorem buildState_mir (q : DState σ) :
    (buildState q a).fs = q.fs ∧ (buildState q a).funnel = q.funnel ∧
      (buildState q a).started = q.started := by
  unfold buildState; dsimp only; split <;> split_ifs <;> exact ⟨rfl, rfl, rfl⟩

theorem takeRung_mir (r : Rung) (qo : QpOut σ) (e : Option σ.Eqb) (q : DState σ) :
    (takeRung cfg r qo e q).fs = q.fs ∧ (takeRung cfg r qo e q).funnel = q.funnel ∧
      (takeRung cfg r qo e q).started = q.started := by
  unfold takeRung; dsimp only; cases r <;> cases e <;> simp

theorem dispS_mir :
    (dispS cfg s a).fs = (preludeState cfg s a).fs ∧
      (dispS cfg s a).funnel = (preludeState cfg s a).funnel ∧
      (dispS cfg s a).started = (preludeState cfg s a).started :=
  buildState_mir _

theorem failFunnel_full : (failFunnel cfg s a).full = (preludeState cfg s a).funnel.full := by
  unfold failFunnel f1J; split_ifs <;> simp [dispS_mir.2.1]

theorem vOut_full : (vOut cfg s a).F.full = (preludeState cfg s a).funnel.full := by
  unfold vOut; rw [verdictPipe_full]; exact congrArg FunnelSt.full dispS_mir.2.1

theorem f1J_full : (f1J cfg s a).2.2.full = (preludeState cfg s a).funnel.full := by
  unfold f1J; rw [judge_full]; exact congrArg FunnelSt.full dispS_mir.2.1

/-- **The mirror is preserved by every continuing major** (design §1.2: `fs` fuses the watch
with `full_step_funnel`, S:5510-5517; the only arming site is the first-major seed, S:9698-9746,
and both disarming sites, the watchdog revert S:9789-9842 and the resume S:8596-8633, clear
both). MODEL statement. -/
theorem mirror_step {c : Leaf} {s' : DState σ} (hm : Mirror s)
    (h : Major cfg O c s (.cont s')) : Mirror s' := by
  generalize ho : Outcome.cont s' = o at h
  have hp : ∀ a : Ans σ, Mirror (preludeState cfg s a) := fun a => mirror_prelude hm
  have hd : ∀ a : Ans σ, Mirror (dispS cfg s a) := fun a =>
    mirror_congr dispS_mir.1 (congrArg FunnelSt.full dispS_mir.2.1) dispS_mir.2.2 (hp a)
  have hres : ∀ (a : Ans σ) arm (res : RestoResult σ) (q : DState σ),
      restoOutcome a arm res = .cont s' → (∃ o₁ o₂, res = restoStep cfg q o₁ o₂) → Mirror s' := by
    rintro a arm res q he ⟨o₁, o₂, rfl⟩
    obtain ⟨q', hq', rfl⟩ := restoOutcome_cont he
    obtain ⟨-, -, -, -, -, -, -, -, h9, h10, -⟩ := restoStep_resumed hq'
    simp [Mirror, contState, h9, h10]
  cases h with
  | rollbackMeasure _ a r b =>
    cases ho
    exact mirror_congr (q := s) rfl (by simp [contState, rollbackState]) rfl hm
  | rollbackSubproblem _ a r b =>
    cases ho
    obtain ⟨e1, e2, e3⟩ := buildState_mir (a := a) (preludeState cfg s a)
    exact mirror_congr (q := preludeState cfg s a) (by simp [contState, rollbackState, e1])
      (by simp [contState, rollbackState, e2]) (by simp [contState, rollbackState, e3]) (hp a)
  | ladderRung _ a r =>
    cases ho
    obtain ⟨e1, e2, e3⟩ := takeRung_mir (cfg := cfg) r a.qs a.eqbRung
      (let sD := dispS cfg s a
       { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 })
    exact mirror_congr (q := dispS cfg s a) (by simp only [contState]; exact e1)
      (by simp only [contState]; rw [e2]) (by simp only [contState]; exact e3) (hd a)
  | ladderRestoration _ a res _ _ _ _ _ _ _ hR =>
    obtain ⟨o₁, o₂, he, -⟩ := hR
    exact hres a _ res (dispS cfg s a) ho.symm ⟨o₁, o₂, he.symm⟩
  | failureStep _ a v sfx _ _ _ _ _ _ =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho
      exact mirror_congr (q := dispS cfg s a) (by simp [commitState])
        (by simp [commitState, f1J_full, dispS_mir.2.1])
        (by simp [commitState]) (hd a)
  | routedRestoration _ a nr res _ _ _ _ _ _ hR =>
    obtain ⟨o₁, o₂, he, -⟩ := hR
    exact hres a _ res (routedState cfg s a) ho.symm ⟨o₁, o₂, he.symm⟩
  | routedRung _ a r =>
    cases ho
    obtain ⟨e1, e2, e3⟩ := takeRung_mir (cfg := cfg) r a.qs a.eqbRung (routedState cfg s a)
    exact mirror_congr (q := dispS cfg s a) (by simp only [contState]; rw [e1]; rfl)
      (by simp only [contState]; rw [e2]; simp [routedState, failFunnel_full, dispS_mir.2.1])
      (by simp only [contState]; rw [e3]; rfl) (hd a)
  | eqbHandoffZero _ a =>
    cases ho
    exact mirror_congr (q := dispS cfg s a) rfl rfl rfl (hd a)
  | rejectShrink _ a =>
    cases ho
    exact mirror_congr (q := dispS cfg s a) (by simp [contState, shrinkState, rejS, optS, optState])
      (by simp [contState, shrinkState, rejS, vOut_full, dispS_mir.2.1, optS, optState])
      (by simp [contState, shrinkState, rejS, optS, optState]) (hd a)
  | floorRestoration _ a res _ _ _ _ _ hR =>
    obtain ⟨o₁, o₂, he, -⟩ := hR
    exact hres a _ res (rejS cfg s a) ho.symm ⟨o₁, o₂, he.symm⟩
  | restoreVerdict _ a why res _ _ _ _ hR =>
    obtain ⟨o₁, o₂, he, -⟩ := hR
    exact hres a _ res _ ho.symm ⟨o₁, o₂, he.symm⟩
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · cases ho
      exact mirror_congr (q := dispS cfg s a) (by simp [commitState, optS, optState])
        (by simp [commitState, vOut_full, dispS_mir.2.1])
        (by simp [commitState, optS, optState]) (hd a)
  | _ => cases ho

/-- **The mirror on reachable states.** From an initial state (whose funnel is not in full-step
mode: `Init`'s last conjunct, notes §7 correction 8 resolved by (A)), every reachable state
satisfies `fs.isSome ↔ funnel.full` (and `fs.isSome → started`). MODEL statement. -/
theorem mirror_reach {s₀ s : DState σ} (h0 : Init cfg s₀)
    (hr : Reach cfg O s₀ s) : (s.fs.isSome = true ↔ s.funnel.full = true) := by
  have hm₀ : Mirror s₀ := by
    obtain ⟨-, -, -, -, -, -, -, -, hfs, -, -, -, -, -, -, -, -, hfull⟩ := h0
    simp [Mirror, hfs, hfull]
  have : Mirror s := by
    induction hr with
    | refl => exact hm₀
    | tail _ hst ih =>
      obtain ⟨c, hc⟩ := hst
      exact mirror_step ih hc
  exact this.1

end

end SqpDriver

end GlobalizationProofs
