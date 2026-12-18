import GlobalizationProofs.SqpDriverStay

/-!
# The SQP driver transition model, P2-R2, P2-S3 and P2-hs (pin f6d11276a)

Status: **P2. REVIEWED 2026-12-16 (GlobalizationProofs/README.md, SQP driver P2 sign-off)**. Code pin `f6d11276a` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35). The
statements are those of `proofs/lean/notes/sqp-driver-p1p2-statements.md` §4, as approved.

## P2-R2 (`SqpRetraction` code hypothesis R2: the driver retracts before any `judge()` of the
new major)

`cont_rollback`, `rollback_armed_only_by_commit`, `rollback_some_started`,
`toF_retract`, `preludeState_funnel_or_disarmed`, `rollback_retracts_first`. The rollback is armed
only by a commit (C1, S:12292-12333); every other continuing leaf leaves it disarmed (S:10412,
the rollback itself S:9588, the watchdog revert S:9794), so the snapshot always belongs to the
immediately preceding commit. At a rollback leaf the funnel written is `retract` of the
major-start funnel: no `judge` ran before it in that major. That is the `retract ∘ judge` shape
`SqpRetraction.judge_after_retract` consumes. Consumes QP-9 [R] (census: `rollback.valid` is
written only at S:9568, 9588, 9794, 10412 and 12333) and the FH:444-449 transcription.

## P2-S3 (`SqpSignature` code hypothesis S3, the `Ctx.rej` reset)

`rej_reset_commit_resume` (S:12392; RS-8 S:8617) and `rollback_rej` (S:9585), the refinement
design §5 records: a rollback sets `rej := r.rej + 1`, not `0`, so "reset whenever `x` moves" is
false (and B2 moves `x` with no reset, finding 4). Consumes RS-8 [R] and QP-9 [R] (census:
`rejections_at_iterate` is written only at S:8617, 9585, 9841, 11203, 11456, 11964 and 12392).

## P2-hs (`SqpZeroStep.unjudged_zero_commit_preserves`'s `hs : st'.s = st.s`)

`pipe_zero`, `zero_commit_width_untouched`. A zero-step commit leaves the width untouched and
clears the judgement: the zero step bypasses `judge` (S:11616-11618), `note_unjudged_commit` runs
(S:11664-11668), and neither the SOC nor the slack reset can run, because both need a reject.
`hst` and `hfs` exclude the prelude's own width writes (the first-major seed, the watchdog
revert). `hx` (Z2, the exact-zero idealization) stays a hypothesis of `SqpZeroStep`: the code
commits `x + p`. Consumes FP-7 [R] and the FC/FH transcription.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-! ## 1. The restoration requesters' continuing outcome -/

/-- A continuing restoration leaf resumed: the routing counters are reset (RS-8) and the
rollback is the requester's (the shell never arms it, `restoStep_frame`). -/
theorem resto_cont {q s' : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm : FinishArm} (hR : Resto cfg O q cand res) (he : restoOutcome a arm res = .cont s') :
    s'.rej = 0 ∧ s'.counted = 0 ∧ s'.rollback = q.rollback := by
  obtain ⟨q', rfl, rfl⟩ := restoOutcome_cont he
  obtain ⟨o₁, o₂, hres, -⟩ := hR
  obtain ⟨-, -, -, h4, h5, -, -, -, -, -, h11⟩ := restoStep_resumed hres
  exact ⟨h4, h5, h11⟩

/-! ## 2. P2-R2 -/

/-- **The rollback snapshot after a continuing major** (QP-9 [R] census of `rollback.valid`:
S:9568, 9588, 9794, 10412, 12333): it is disarmed, unless the leaf commits, and then the funnel
has started. MODEL statement; tolerance gaps as in the module header. -/
theorem cont_rollback {c : Leaf} {s' : DState σ} (h : Major cfg O c s (.cont s')) :
    s'.rollback = none ∨ (c.commits = true ∧ s'.started = true) := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | rollbackMeasure _ a r b =>
    cases ho; exact Or.inl rfl
  | rollbackSubproblem _ a r b =>
    cases ho; exact Or.inl rfl
  | ladderRung _ a r =>
    cases ho
    left
    exact (takeRung_fields (cfg := cfg) r a.qs a.eqbRung _).2.2.2.2.1
  | ladderRestoration _ a res _ _ _ _ _ _ _ hR =>
    exact Or.inl ((resto_cont hR ho.symm).2.2.trans rfl)
  | failureStep _ a v sfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho
      rename_i hsfx
      have hc : sfx = .commit := by cases sfx <;> simp_all
      subst hc
      exact Or.inr ⟨rfl, dispS_started⟩
  | routedRestoration _ a nr res _ _ _ _ _ _ hR =>
    exact Or.inl ((resto_cont hR ho.symm).2.2.trans rfl)
  | routedRung _ a r =>
    cases ho
    left
    exact (takeRung_fields (cfg := cfg) r a.qs a.eqbRung _).2.2.2.2.1
  | eqbHandoffZero _ a =>
    cases ho; exact Or.inl rfl
  | rejectShrink _ a =>
    cases ho; exact Or.inl rfl
  | floorRestoration _ a res _ _ _ _ _ hR =>
    exact Or.inl ((resto_cont hR ho.symm).2.2.trans rfl)
  | restoreVerdict _ a why res _ _ _ _ hR =>
    exact Or.inl ((resto_cont hR ho.symm).2.2.trans rfl)
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · cases ho
      rename_i hsfx
      have hc : sfx = .commit := by cases sfx <;> simp_all
      subst hc
      exact Or.inr ⟨rfl, optS_started⟩
  | _ => cases ho

/-- **P2-R2: only a commit arms the rollback** (C1, S:12292-12333; QP-9 [R] census). A continuing
major that leaves a snapshot armed ended in a committing leaf. MODEL statement; tolerance gaps as
in the module header. -/
theorem rollback_armed_only_by_commit {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) (hr : s'.rollback.isSome = true) : c.commits = true := by
  rcases cont_rollback h with e | ⟨hc, -⟩
  · rw [e] at hr; cases hr
  · exact hc

/-- **P2-R2: an armed snapshot implies a started funnel** on every reachable state; this
supplies `rollback_retracts_first`'s `hst`. MODEL statement; tolerance gaps as in the module
header. -/
theorem rollback_some_started {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ}
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) (hrb : s.rollback.isSome = true) :
    s.started = true := by
  induction hr with
  | refl => rw [h0.2.2.2.2.2.2.2.1] at hrb; cases hrb
  | tail _ hst _ =>
    obtain ⟨c, hc⟩ := hst
    rcases cont_rollback hc with e | ⟨-, hs⟩
    · rw [e] at hrb; cases hrb
    · exact hs

/-- The model's `retract` is `SqpRetraction.retract` on the projection (FH:444-449). -/
theorem toF_retract (F : FunnelSt) : (FunnelSt.retract F).toF = SqpRetraction.retract F.toF := by
  obtain ⟨τ, τl, j, i, f⟩ := F
  cases j <;> rfl

/-- At a started state, the prelude keeps the funnel unless the watchdog revert ran, and the
revert disarms the rollback (S:9789-9842). -/
theorem preludeState_funnel_or_disarmed (hst : s.started = true) :
    (preludeState cfg s a).funnel = s.funnel ∨ (preludeState cfg s a).rollback = none := by
  have hs : seedState cfg s = s := by unfold seedState; rw [ite_eq_left hst]
  have hw : (watchState cfg a.resid s).funnel = s.funnel ∨
      (watchState cfg a.resid s).rollback = none := by
    unfold watchState; split
    · exact Or.inl rfl
    · dsimp only; split_ifs <;> first | exact Or.inr rfl | exact Or.inl rfl
  unfold preludeState; dsimp only; rw [hs]
  split <;> exact hw

/-- **P2-R2: a rollback retracts the major-start funnel, before any `judge`** (S:9579-9604,
FH:444-449). At a started state, a rollback major continues, and the funnel it writes is
`retract` of the major-start funnel, projected to `SqpRetraction.FState`: the shape
`SqpRetraction.judge_after_retract` consumes. At `/SUBPROBLEM` the prelude ran first; it could
change the funnel only through the watchdog revert, which disarms the rollback, and then no
rollback leaf is reachable. MODEL statement; tolerance gaps as in the module header. -/
theorem rollback_retracts_first {cfg : Cfg} {O : Oracles σ} {site : RollbackSite}
    {s : DState σ} {r : Outcome σ} (hst : s.started = true)
    (h : Major cfg O (.rollback site) s r) :
    ∃ s', r = .cont s' ∧ s'.funnel.toF = SqpRetraction.retract s.funnel.toF := by
  cases site
  · obtain ⟨a, rb, b, -, -, -, -, rfl⟩ := major_rollbackMeasure_iff.mp h
    exact ⟨_, rfl, toF_retract _⟩
  · obtain ⟨a, rb, b, -, -, -, -, hr, -, rfl⟩ := major_rollbackSubproblem_iff.mp h
    refine ⟨_, rfl, ?_⟩
    show (FunnelSt.retract (buildState (preludeState cfg s a) a).funnel).toF = _
    rw [(buildState_rej _).2.2.2, toF_retract]
    rw [buildState_rollback] at hr
    rcases preludeState_funnel_or_disarmed (cfg := cfg) (a := a) hst with e | e
    · rw [e]
    · rw [e] at hr; cases hr

/-! ## 3. P2-S3 -/

/-- **P2-S3: `rej` and `counted` are reset on every commit and every resume** (S:12392; RS-8
S:8617-8618). Discharges `SqpSignature`'s S3 "reset on every commit and resume". MODEL
statement; tolerance gaps as in the module header. -/
theorem rej_reset_commit_resume {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) (hc : c.commits = true ∨ c.resumes = true) :
    s'.rej = 0 ∧ s'.counted = 0 := by
  generalize ho : Outcome.cont s' = o at h
  cases h with
  | ladderRestoration _ a res _ _ _ _ _ _ _ hR =>
    exact ⟨(resto_cont hR ho.symm).1, (resto_cont hR ho.symm).2.1⟩
  | routedRestoration _ a nr res _ _ _ _ _ _ hR =>
    exact ⟨(resto_cont hR ho.symm).1, (resto_cont hR ho.symm).2.1⟩
  | floorRestoration _ a res _ _ _ _ _ hR =>
    exact ⟨(resto_cont hR ho.symm).1, (resto_cont hR ho.symm).2.1⟩
  | restoreVerdict _ a why res _ _ _ _ hR =>
    exact ⟨(resto_cont hR ho.symm).1, (resto_cont hR ho.symm).2.1⟩
  | failureStep _ a v sfx =>
    dsimp only at ho
    split at ho
    · cases ho
    · cases ho; exact ⟨rfl, rfl⟩
  | accept _ a xC sfx =>
    split at ho
    · cases ho
    · cases ho; exact ⟨rfl, rfl⟩
  | _ => simp [Leaf.commits, Leaf.resumes] at hc

/-- **P2-S3, the rollback refinement** (S:9585-9586; design §5): a rollback restores the
snapshot's counters with `rej := r.rej + 1`, not `0`. At `/SUBPROBLEM` the snapshot is the
major-start one (the prelude can only disarm it). MODEL statement; tolerance gaps as in the module
header. -/
theorem rollback_rej {cfg : Cfg} {O : Oracles σ} {site : RollbackSite} {s s' : DState σ}
    (h : Major cfg O (.rollback site) s (.cont s')) :
    ∃ r, s.rollback = some r ∧ s'.rej = r.rej + 1 ∧ s'.counted = r.counted := by
  cases site
  · obtain ⟨a, r, b, -, -, hr, -, ho⟩ := major_rollbackMeasure_iff.mp h
    simp only [Outcome.cont.injEq] at ho
    subst ho
    exact ⟨r, hr, rfl, rfl⟩
  · obtain ⟨a, r, b, -, -, -, -, hr, -, ho⟩ := major_rollbackSubproblem_iff.mp h
    simp only [Outcome.cont.injEq] at ho
    subst ho
    rw [buildState_rollback] at hr
    refine ⟨r, ?_, rfl, rfl⟩
    rcases preludeState_rollback (cfg := cfg) (s := s) (a := a) with e | e
    · rw [← e, hr]
    · rw [e] at hr; cases hr

/-! ## 4. P2-hs -/

/-- **The verdict pipeline at a zero-step acceptance** (S:11616-11668, FP-7): an accepted verdict
whose accept kind is `zero` leaves the funnel `note_unjudged_commit` of the post-optimal funnel:
no `judge` ran (the zero step bypasses it), and neither the SOC nor the slack reset ran (both
need a reject). MODEL statement; tolerance gaps as in the module header. -/
theorem pipe_zero {s₁ sO : DState σ}
    (hk : acceptKind cfg sO a (verdictPipe cfg s₁ sO a) = .zero)
    (hacc : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (verdictPipe cfg s₁ sO a).F = FunnelSt.noteUnjudged sO.funnel := by
  unfold acceptKind at hk
  split_ifs at hk with hS hR hZ
  have hA : ¬ socAppP cfg s₁ sO a := fun h => hS (by rw [pipe_soc]; exact decide_eq_true h)
  have hD : ¬ srAdmP cfg s₁ sO a := fun h => hR (by rw [pipe_sr]; exact decide_eq_true h)
  have hv : (verdictPipe cfg s₁ sO a).v = v1 cfg s₁ sO a := by
    rw [pipe_v, ite_eq_right hD, v2Of, ite_eq_right hA]
  by_cases hE : elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol
  · -- zero-elastic exhaustion: the verdict is `restore`, never accepted
    have hf : (firstV cfg s₁ sO a).1 = .restore := by
      rw [firstV, ite_eq_left ⟨hZ, hE⟩]
    rw [hv, v1, ite_eq_right (by rw [hf]; simp), hf] at hacc
    cases hacc
  · have hf : firstV cfg s₁ sO a = (.acceptF, .none, sO.funnel) := by
      rw [firstV, ite_eq_right (fun h => hE h.2), ite_eq_left hZ]
    have hv1 : v1 cfg s₁ sO a = .acceptF := by
      rw [v1, hf]; rfl
    have hF1 : F1v cfg s₁ sO a = FunnelSt.noteUnjudged sO.funnel := by
      rw [F1v, ite_eq_left ⟨hZ, hE⟩, hf]
    have hG : ¬ srGateP cfg s₁ sO a := fun h => by
      have := h.1
      rw [v2Of, ite_eq_right hA, hv1] at this
      cases this
    have hAc : ¬ srAccP cfg s₁ sO a := fun h => hG h.1
    have hRan : ¬ socRanP cfg s₁ sO a := fun h => by
      have := h.1.1
      rw [hv1] at this
      cases this
    rw [pipe_F, ite_eq_right hD, ite_eq_right hAc, ite_eq_right hG, F2Of, ite_eq_right hRan, hF1]

/-- **P2-hs: a zero-step commit leaves the width untouched and clears the judgement**
(S:11616-11618, 11664-11668; FP-7 [R]). Discharges `SqpZeroStep.unjudged_zero_commit_preserves`'s
`hs : st'.s = st.s` on the model, at a started state with no watch armed (`hst`, `hfs` exclude
the prelude's own width writes: the first-major seed and the watchdog revert; the general form,
relative to the post-prelude funnel, has the same proof). `hx` (Z2, the exact-zero idealization)
stays a hypothesis of `SqpZeroStep`: the code commits `x + p` with `‖p‖ ≤ qpFeasTol·max(1,‖p‖)`,
not `p = 0` (FP-7). MODEL statement; tolerance gaps as in the module header. -/
theorem zero_commit_width_untouched {cfg : Cfg} {O : Oracles σ} {s s' : DState σ}
    (hst : s.started = true) (hfs : s.fs = none)
    (h : Major cfg O (.accept .zero .commit) s (.cont s')) :
    s'.funnel.τ = s.funnel.τ ∧ s'.funnel.judged = false := by
  obtain ⟨a, xC, -, -, hacc, -, -, hk, ho⟩ := major_accept_iff.mp h
  rw [ite_eq_right (by decide : ¬ (Suffix.commit = .stopped))] at ho
  simp only [Outcome.cont.injEq] at ho
  subst ho
  have hF := pipe_zero (cfg := cfg) (s₁ := preludeState cfg s a) (sO := optS cfg s a) (a := a)
    hk.symm hacc
  have hO : (optS cfg s a).funnel = s.funnel := by
    show (buildState (preludeState cfg s a) a).funnel = s.funnel
    rw [(buildState_rej _).2.2.2]
    exact (preludeState_started_id hst hfs).1
  show (vOut cfg s a).F.τ = s.funnel.τ ∧ (vOut cfg s a).F.judged = false
  rw [vOut, hF, hO]
  exact ⟨rfl, rfl⟩

end

end SqpDriver

end GlobalizationProofs
