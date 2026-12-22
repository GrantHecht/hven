import GlobalizationProofs.SqpDriverCases

/-!
# The SQP driver transition model, P1 long push: transcription lemmas (pin 907091f84)

Status: **P1 long push. REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c;
checked @ 0c1ffb925)** (PROCESS rule 2). Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).

One lemma per `Major` constructor (26) and a group for the restoration shell (`restoStep`).

* `major_<leaf>_iff` states, for one leaf, exactly when a major ends there and what it writes:
  the label table's guard over admitted answers, the sub-labels, and the outcome. Each docstring
  repeats its constructor's anchor and its "INVALIDATED BY" line (condition 2): the lemma is
  invalid exactly when the constructor is. These are the guards P2 reads. For example the
  failure step's guard (`major_failureStep_iff`) has no floor conjunct and the rung guards
  (`major_ladderRung_iff`, `major_routedRung_iff`) exclude only a shrink rung at the floor: the
  permissive half of the corrected ST-2 set (notes §4, P2-ST2) is a fact about these guards.
* `restoStep_*` transcribe the restoration shell (RS-1, RS-2, RS-4, RS-7, RS-8, RS-10/11/15,
  RS-13): when it refuses, what an admission writes, and the resume writes.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {o : Outcome σ}

/-! ## 1. The 26 leaves -/

/-- **N1, `ROLLBACK/MEASURE`** (push S:9579; caller S:9626; lambda S:9565-9605). Guard
`¬kf ∧ rb`. INVALIDATED BY: a change to the rollback admission (S:9566-9567) or to the restored
fields (S:9580-9604). -/
theorem major_rollbackMeasure_iff :
    Major cfg O (.rollback .measure) s o ↔ ∃ a r b, AnsOk cfg O s a ∧ a.kf = false ∧
      s.rollback = some r ∧ RB cfg s ∧ o = .cont (contState (rollbackState cfg r b s) a) := by
  constructor
  · intro h; cases h with
    | rollbackMeasure _ a r b hok hkf hr hrb => exact ⟨a, r, b, hok, hkf, hr, hrb, rfl⟩
  · rintro ⟨a, r, b, hok, hkf, hr, hrb, rfl⟩; exact .rollbackMeasure s a r b hok hkf hr hrb

/-- **T1, `NONFINITE_ITERATE`** (push S:9635; S:9629-9693 → arm S:12402-12412). Guard
`¬kf ∧ ¬rb`; the `/START` sub-label is the state's `at_start` (S:13389, read at S:9632).
INVALIDATED BY: a new recovery for a non-finite iterate before S:9629, or a write of `at_start`
before S:9632. -/
theorem major_nonfiniteIterate_iff {st : Bool} :
    Major cfg O (.nonfiniteIterate st) s o ↔ ∃ a, AnsOk cfg O s a ∧ a.kf = false ∧ ¬ RB cfg s ∧
      st = s.atStart ∧ o = .term .manual (contState s a) := by
  constructor
  · intro h; cases h with
    | nonfiniteIterate _ a hok hkf hrb => exact ⟨a, hok, hkf, hrb, rfl, rfl⟩
  · rintro ⟨a, hok, hkf, hrb, rfl, rfl⟩; exact .nonfiniteIterate s a hok hkf hrb

/-- **T3, `STOP/EXIT_TEST`** (push S:10165 in `stop_exit` S:10162-10167; caller S:10175). Guard
`kf ∧ T ∧ stopT`. INVALIDATED BY: a change to the exit-test order (S:10171-10175). -/
theorem major_stopExitTest_iff :
    Major cfg O (.stop .exitTest) s o ↔ ∃ a, AnsOk cfg O s a ∧ a.kf = true ∧
      StopT (preludeState cfg s a) a ∧
      o = .term .current (contState (preludeState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | stopExitTest _ a hok hkf hT => exact ⟨a, hok, hkf, hT, rfl⟩
  · rintro ⟨a, hok, hkf, hT, rfl⟩; exact .stopExitTest s a hok hkf hT

/-- **T2/T4, `FINISH_TEST`** (push S:10179; S:10171-10232 → arms S:12413-12454). Guard
`kf ∧ T ∧ ¬stopT`. INVALIDATED BY: a new limit flag or a re-ordering of S:10189-10200. -/
theorem major_finishTest_iff {k : FinishKind} :
    Major cfg O (.finishTest k) s o ↔ ∃ a, AnsOk cfg O s a ∧ a.kf = true ∧
      ExitT cfg (preludeState cfg s a) a ∧ ¬ StopT (preludeState cfg s a) a ∧
      k = (if a.converged = true then .converged
           else match a.limit with
             | some l => .limit l a.budgetBest
             | none => .limit .iter a.budgetBest) ∧
      o = .term (if a.converged = false ∧ a.budgetBest = true then .budgetBest else .current)
        (contState (preludeState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | finishTest _ a k hok hkf hT hst hk => exact ⟨a, hok, hkf, hT, hst, hk, rfl⟩
  · rintro ⟨a, hok, hkf, hT, hst, hk, rfl⟩; exact .finishTest s a k hok hkf hT hst hk

/-- **T5, `HF_CERT`** (push S:10370; S:10352-10372, 13406-13462). Guard `P_test ∧ ¬qf ∧ hf`.
INVALIDATED BY: a change to the certificate's gates (S:13409-13426). -/
theorem major_hfCert_iff :
    Major cfg O .hfCert s o ↔ ∃ a lam, AnsOk cfg O s a ∧ Ptest cfg (preludeState cfg s a) a ∧
      a.qf = false ∧ a.hf = some lam ∧
      o = .term .current (contState { buildState (preludeState cfg s a) a with
                                        lamE := lam.1, lamI := lam.2 } a) := by
  constructor
  · intro h; cases h with
    | hfCert _ a lam hok hP hqf hhf => exact ⟨a, lam, hok, hP, hqf, hhf, rfl⟩
  · rintro ⟨a, lam, hok, hP, hqf, hhf, rfl⟩; exact .hfCert s a lam hok hP hqf hhf

/-- **N2, `ROLLBACK/SUBPROBLEM`** (push S:9579; caller S:10374). Guard
`P_test ∧ ¬qf ∧ ¬hf ∧ rb` at the post-build state. INVALIDATED BY: as N1, or a change to the
subproblem guard order (S:10352-10375). -/
theorem major_rollbackSubproblem_iff :
    Major cfg O (.rollback .subproblem) s o ↔ ∃ a r b, AnsOk cfg O s a ∧
      Ptest cfg (preludeState cfg s a) a ∧ a.qf = false ∧ a.hf = none ∧
      (buildState (preludeState cfg s a) a).rollback = some r ∧
      RB cfg (buildState (preludeState cfg s a) a) ∧
      o = .cont (contState (rollbackState cfg r b (buildState (preludeState cfg s a) a)) a) := by
  constructor
  · intro h; cases h with
    | rollbackSubproblem _ a r b hok hP hqf hhf hr hrb =>
      exact ⟨a, r, b, hok, hP, hqf, hhf, hr, hrb, rfl⟩
  · rintro ⟨a, r, b, hok, hP, hqf, hhf, hr, hrb, rfl⟩
    exact .rollbackSubproblem s a r b hok hP hqf hhf hr hrb

/-- **T6, `NONFINITE_SUBPROBLEM`** (push S:10408; S:10377-10409 → S:12488-12493). Guard
`P_test ∧ ¬qf ∧ ¬hf ∧ ¬rb`; the `/START` sub-label is the post-build state's `at_start`
(S:13389, read at S:10378). INVALIDATED BY: as N2, or a write of `at_start` before S:10378. -/
theorem major_nonfiniteSubproblem_iff {st : Bool} :
    Major cfg O (.nonfiniteSubproblem st) s o ↔ ∃ a, AnsOk cfg O s a ∧
      Ptest cfg (preludeState cfg s a) a ∧ a.qf = false ∧ a.hf = none ∧
      ¬ RB cfg (buildState (preludeState cfg s a) a) ∧
      st = (buildState (preludeState cfg s a) a).atStart ∧
      o = .term .qpFailure (contState (buildState (preludeState cfg s a) a) a) := by
  constructor
  · intro h; cases h with
    | nonfiniteSubproblem _ a hok hP hqf hhf hrb => exact ⟨a, hok, hP, hqf, hhf, hrb, rfl, rfl⟩
  · rintro ⟨a, hok, hP, hqf, hhf, hrb, rfl, rfl⟩
    exact .nonfiniteSubproblem s a hok hP hqf hhf hrb

/-- **T7, `STOP/BUILD`** (push S:10165; caller S:10415 → S:10244-10252). Guard
`P_test ∧ qf ∧ s1`. INVALIDATED BY: moving the engine-flag poll (S:10414). -/
theorem major_stopBuild_iff :
    Major cfg O (.stop .build) s o ↔ ∃ a, AnsOk cfg O s a ∧ Ptest cfg (preludeState cfg s a) a ∧
      a.qf = true ∧ a.s1 = true ∧
      o = .term .current (contState (qpState (buildState (preludeState cfg s a) a)) a) := by
  constructor
  · intro h; cases h with
    | stopBuild _ a hok hP hqf hs => exact ⟨a, hok, hP, hqf, hs, rfl⟩
  · rintro ⟨a, hok, hP, hqf, hs, rfl⟩; exact .stopBuild s a hok hP hqf hs

/-- **T7, `STOP/DISPATCH`** (push S:10165; caller S:10628). Guard `P_test ∧ qf ∧ ¬s1 ∧ s2`.
INVALIDATED BY: moving the poll at S:10627. -/
theorem major_stopDispatch_iff :
    Major cfg O (.stop .dispatch) s o ↔ ∃ a, AnsOk cfg O s a ∧
      Ptest cfg (preludeState cfg s a) a ∧ a.qf = true ∧ a.s1 = false ∧ a.s2 = true ∧
      o = .term .current (contState (dispS cfg s a) a) := by
  constructor
  · intro h; cases h with
    | stopDispatch _ a hok hP hqf hs1 hs => exact ⟨a, hok, hP, hqf, hs1, hs, rfl⟩
  · rintro ⟨a, hok, hP, hqf, hs1, hs, rfl⟩; exact .stopDispatch s a hok hP hqf hs1 hs

/-- **T7, `STOP/LADDER`** (push S:10165; caller S:11107). Guard `P_qp ∧ Eg ∧ s3`.
INVALIDATED BY: moving the poll at S:11106. -/
theorem major_stopLadder_iff :
    Major cfg O (.stop .ladder) s o ↔ ∃ a, AnsOk cfg O s a ∧ Pqp cfg (preludeState cfg s a) a ∧
      a.eg = true ∧ a.s3 = true ∧ o = .term .current (contState (dispS cfg s a) a) := by
  constructor
  · intro h; cases h with
    | stopLadder _ a hok hP heg hs => exact ⟨a, hok, hP, heg, hs, rfl⟩
  · rintro ⟨a, hok, hP, heg, hs, rfl⟩; exact .stopLadder s a hok hP heg hs

/-- **E1, `LADDER_RUNG/<r>`** (push S:11209; S:11182-11212, `take_rung` S:10966-11007). Guard
`P_el ∧ ¬U ∧ E1g`; `E1g` excludes only a shrink rung at the floor. INVALIDATED BY: a change to
`ladder_exit_is_terminal` (S:11182-11187) or the rung gate (S:11188-11193). -/
theorem major_ladderRung_iff {r : Rung} :
    Major cfg O (.ladderRung r) s o ↔ ∃ a, AnsOk cfg O s a ∧ Pqp cfg (preludeState cfg s a) a ∧
      a.eg = true ∧ a.s3 = false ∧ a.lad.usable = false ∧ E1g cfg (dispS cfg s a) a r ∧
      o = .cont (contState
        (takeRung cfg r a.qs a.eqbRung
          (let sD := dispS cfg s a
           { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 }))
        a) := by
  constructor
  · intro h; cases h with
    | ladderRung _ a r hok hP heg hs3 hU hE1 => exact ⟨a, hok, hP, heg, hs3, hU, hE1, rfl⟩
  · rintro ⟨a, hok, hP, heg, hs3, hU, hE1, rfl⟩; exact .ladderRung s a r hok hP heg hs3 hU hE1

/-- **T8, `LADDER_FEASIBLE_EXIT`** (push S:11224; S:11221-11226). Guard
`P_el ∧ ¬U ∧ ¬E1g ∧ ff ∧ ¬fallback`. INVALIDATED BY: the feasible-point rule (S:12612-12616). -/
theorem major_ladderFeasibleExit_iff :
    Major cfg O .ladderFeasibleExit s o ↔ ∃ a, AnsOk cfg O s a ∧
      Pqp cfg (preludeState cfg s a) a ∧ a.eg = true ∧ a.s3 = false ∧ a.lad.usable = false ∧
      (∀ r, ¬ E1g cfg (dispS cfg s a) a r) ∧ FF cfg a.qs a.within ∧ a.qs.fallback = false ∧
      o = .term .qpFailure (contState (dispS cfg s a) a) := by
  constructor
  · intro h; cases h with
    | ladderFeasibleExit _ a hok hP heg hs3 hU hE1 hff hfb =>
      exact ⟨a, hok, hP, heg, hs3, hU, hE1, hff, hfb, rfl⟩
  · rintro ⟨a, hok, hP, heg, hs3, hU, hE1, hff, hfb, rfl⟩
    exact .ladderFeasibleExit s a hok hP heg hs3 hU hE1 hff hfb

/-- **E2, `LADDER_RESTORATION/<o>`** (push S:11253; S:11227-11262). Guard
`P_el ∧ ¬U ∧ ¬E1g ∧ ¬(ff ∧ ¬fallback)`; candidate `candE` (S:11148-11163). INVALIDATED BY: a
change to the requester's candidate or to `enter_restoration`'s outcome split (RS-5). -/
theorem major_ladderRestoration_iff {k : RestoKind} {sd : Bool} :
    Major cfg O (.ladderRestoration k sd) s o ↔ ∃ a res, AnsOk cfg O s a ∧
      Pqp cfg (preludeState cfg s a) a ∧ a.eg = true ∧ a.s3 = false ∧ a.lad.usable = false ∧
      (∀ r, ¬ E1g cfg (dispS cfg s a) a r) ∧ ¬ (FF cfg a.qs a.within ∧ a.qs.fallback = false) ∧
      Resto cfg O (dispS cfg s a) (candE cfg s a) res ∧ k = res.kind ∧
      sd = decide (cfg.elasticSeed = true ∧ ∃ v, a.lad.pE = some v ∧ ‖v‖ ≠ 0) ∧
      o = restoOutcome a .restorationSeed res := by
  constructor
  · intro h; cases h with
    | ladderRestoration _ a res hok hP heg hs3 hU hE1 hff hR =>
      exact ⟨a, res, hok, hP, heg, hs3, hU, hE1, hff, hR, rfl, rfl, rfl⟩
  · rintro ⟨a, res, hok, hP, heg, hs3, hU, hE1, hff, hR, rfl, rfl, rfl⟩
    exact .ladderRestoration s a res hok hP heg hs3 hU hE1 hff hR

/-- **T9, `CURVATURE_SWITCH`** (push S:11343; S:11337-11345). Guard `P_fail ∧ cs`. INVALIDATED
BY: a change to `stop_phase_on_qp_failure_`'s use (S:11337). -/
theorem major_curvatureSwitch_iff :
    Major cfg O .curvatureSwitch s o ↔ ∃ a, AnsOk cfg O s a ∧ Pfail cfg s a ∧
      (cfg.stopPhase = true ∧ a.qs.walkOwns = true) ∧
      o = .term .qpFailure (contState (dispS cfg s a) a) := by
  constructor
  · intro h; cases h with
    | curvatureSwitch _ a hok hP hcs => exact ⟨a, hok, hP, hcs, rfl⟩
  · rintro ⟨a, hok, hP, hcs, rfl⟩; exact .curvatureSwitch s a hok hP hcs

/-- **F1, `FAILURE_STEP/<v>·<sfx>`** (push S:11408; S:11373-11410 → commit S:12243-12401). Guard
`P_fail ∧ ¬cs ∧ F1g`: no floor conjunct (the failure step is legal at the floor). On `·COMMIT`: C1
with `failureStep` (λ kept, no growth, TRH:41), at the clamp `σ.clamp (x + w)` (S:11656-11658 at
`af040ad00`). On `·STOPPED`: C0. INVALIDATED BY: any change to the failure-step commit (the gate S:11374-11388 or the commit's failure-step branches
S:12313, 12367). -/
theorem major_failureStep_iff {v : Verdict} {sfx : Suffix} :
    Major cfg O (.failureStep v sfx) s o ↔ ∃ a w, AnsOk cfg O s a ∧ Pfail cfg s a ∧
      ¬ (cfg.stopPhase = true ∧ a.qs.walkOwns = true) ∧ F1g cfg s a ∧ a.qs.p = some w ∧
      sfx = (if C0 (dispS cfg s a) a then .stopped else .commit) ∧ v = (f1J cfg s a).1 ∧
      o = (let sF := { dispS cfg s a with qpFail := 0, rungs := ∅, pending := none, fp := none }
           if sfx = .stopped then .term .commitStopped (stoppedState sF a (f1J cfg s a).2.2)
           else .cont (commitState cfg sF a (σ.clamp ((dispS cfg s a).x + w)) a.qs.seed true
                        a.qs.regionLimited (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)
                        (decide ((f1J cfg s a).1 = .acceptH)) (f1J cfg s a).2.2)) := by
  constructor
  · intro h; cases h with
    | failureStep _ a w sfx hok hP hcs hF1 hp hsfx =>
      exact ⟨a, w, hok, hP, hcs, hF1, hp, hsfx, rfl, rfl⟩
  · rintro ⟨a, w, hok, hP, hcs, hF1, hp, hsfx, rfl, rfl⟩
    exact .failureStep s a w sfx hok hP hcs hF1 hp hsfx

/-- **T10, `FLOOR_EXIT_ROUTED/<nr>`** (push S:11482; S:11469-11484 → kStalled S:12471-12473).
Guard `P_route ∧ RO ∧ NF ∧ fe(πr)`. INVALIDATED BY: a change to the floor-exit predicate
(S:1371-1375) or to the routed-failure gate (S:11434-11470). -/
theorem major_floorExitRouted_iff {nr : NoRung} :
    Major cfg O (.floorExitRouted nr) s o ↔ ∃ a, AnsOk cfg O s a ∧ RouteP cfg s a ∧ RO cfg s a ∧
      NFat cfg s a nr ∧
      FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan) ∧
      o = .term .qpFailure (contState (routedState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | floorExitRouted _ a nr hok hP hRO hNF hfe => exact ⟨a, hok, hP, hRO, hNF, hfe, rfl⟩
  · rintro ⟨a, hok, hP, hRO, hNF, hfe, rfl⟩; exact .floorExitRouted s a nr hok hP hRO hNF hfe

/-- **T11, `FEASIBLE_FAILURE_EXIT/<nr>`** (push S:11490; S:11488-11492). Guard
`P_route ∧ RO ∧ NF ∧ ¬fe ∧ ff`. INVALIDATED BY: as T10, or the feasible-point rule. -/
theorem major_feasibleFailureExit_iff {nr : NoRung} :
    Major cfg O (.feasibleFailureExit nr) s o ↔ ∃ a, AnsOk cfg O s a ∧ RouteP cfg s a ∧
      RO cfg s a ∧ NFat cfg s a nr ∧
      ¬ FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan) ∧
      FF cfg a.qs a.within ∧ o = .term .qpFailure (contState (routedState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | feasibleFailureExit _ a nr hok hP hRO hNF hfe hff =>
      exact ⟨a, hok, hP, hRO, hNF, hfe, hff, rfl⟩
  · rintro ⟨a, hok, hP, hRO, hNF, hfe, hff, rfl⟩
    exact .feasibleFailureExit s a nr hok hP hRO hNF hfe hff

/-- **F3, `ROUTED_RESTORATION/<o>/<nr>`** (push S:11504; S:11493-11514). Guard
`P_route ∧ RO ∧ NF ∧ ¬fe ∧ ¬ff`; no candidate. INVALIDATED BY: as T10, or a change to
`enter_restoration` (v0.2.1 hand-back gates). -/
theorem major_routedRestoration_iff {k : RestoKind} {nr : NoRung} :
    Major cfg O (.routedRestoration k nr) s o ↔ ∃ a res, AnsOk cfg O s a ∧ RouteP cfg s a ∧
      RO cfg s a ∧ NFat cfg s a nr ∧
      ¬ FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan) ∧
      ¬ FF cfg a.qs a.within ∧ Resto cfg O (routedState cfg s a) none res ∧ k = res.kind ∧
      o = restoOutcome a .restorationQp res := by
  constructor
  · intro h; cases h with
    | routedRestoration _ a nr res hok hP hRO hNF hfe hff hR =>
      exact ⟨a, res, hok, hP, hRO, hNF, hfe, hff, hR, rfl, rfl⟩
  · rintro ⟨a, res, hok, hP, hRO, hNF, hfe, hff, hR, rfl, rfl⟩
    exact .routedRestoration s a nr res hok hP hRO hNF hfe hff hR

/-- **F2, `ROUTED_RUNG/<r>[/REPLAY]`** (push S:11516; S:11434-11461, 11516-11520). Guard
`P_route ∧ RO ∧ ¬NF`: any rung but a shrink rung at the floor. INVALIDATED BY: a change to the
replay guard (S:11438-11447) or `take_rung`. -/
theorem major_routedRung_iff {r : Rung} {rp : Bool} :
    Major cfg O (.routedRung r rp) s o ↔ ∃ a, AnsOk cfg O s a ∧ RouteP cfg s a ∧ RO cfg s a ∧
      nextRung (dispS cfg s a) a.qs a = some r ∧
      ¬ (r = .shrink ∧ shrinkHitsFloor cfg.Δmin (dispS cfg s a).Δ) ∧
      rp = decide ((dispS cfg s a).fp = some a.qs.fp) ∧
      o = .cont (contState (takeRung cfg r a.qs a.eqbRung (routedState cfg s a)) a) := by
  constructor
  · intro h; cases h with
    | routedRung _ a r hok hP hRO hr hfl => exact ⟨a, hok, hP, hRO, hr, hfl, rfl, rfl⟩
  · rintro ⟨a, hok, hP, hRO, hr, hfl, rfl, rfl⟩; exact .routedRung s a r hok hP hRO hr hfl

/-- **T12, `FAILURE_EXIT`** (push S:11523; S:11522-11529 → S:12455-12514). Guard
`P_route ∧ ¬RO`. INVALIDATED BY: a change to the routed-failure gate (S:11434-11435). -/
theorem major_failureExit_iff :
    Major cfg O .failureExit s o ↔ ∃ a, AnsOk cfg O s a ∧ RouteP cfg s a ∧ ¬ RO cfg s a ∧
      o = .term .qpFailure (contState (failState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | failureExit _ a hok hP hRO => exact ⟨a, hok, hP, hRO, rfl⟩
  · rintro ⟨a, hok, hP, hRO, rfl⟩; exact .failureExit s a hok hP hRO

/-- **Z0, `EQB_HANDOFF_ZERO`** (push S:11606; S:11598-11608). Guard `P_opt ∧ Z0g`: hands off,
drops carries, marks stale; no move, no radius, funnel or `rej` change (EQ-3). INVALIDATED BY:
any change to the hand-off condition or a move added to it. -/
theorem major_eqbHandoffZero_iff :
    Major cfg O .eqbHandoffZero s o ↔ ∃ a, AnsOk cfg O s a ∧ Popt0 cfg s a ∧
      ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
      o = .cont (contState { optS cfg s a with eqb := a.eqbZ, haveSeed := false,
                                               stale := true } a) := by
  constructor
  · intro h; cases h with
    | eqbHandoffZero _ a hok hP hZ hon hsus => exact ⟨a, hok, hP, hZ, hon, hsus, rfl⟩
  · rintro ⟨a, hok, hP, hZ, hon, hsus, rfl⟩; exact .eqbHandoffZero s a hok hP hZ hon hsus

/-- **X1, `REJECT_SHRINK/<cause>[/ELASTIC]`** (push S:12030; S:11954-12041). Guard
`P_v ∧ v = reject ∧ ¬fl`. INVALIDATED BY: a change to the reject branch's order (S:11964-12035)
or the shrink. -/
theorem major_rejectShrink_iff {rc : Cause} {el : Bool} :
    Major cfg O (.rejectShrink rc el) s o ↔ ∃ a, AnsOk cfg O s a ∧ Popt cfg s a ∧
      (vOut cfg s a).v = .reject ∧ ¬ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ ∧
      rc = (vOut cfg s a).rc ∧ el = elasticApplied a ∧
      o = .cont (contState (shrinkState cfg s a) a) := by
  constructor
  · intro h; cases h with
    | rejectShrink _ a hok hP hv hfl => exact ⟨a, hok, hP, hv, hfl, rfl, rfl, rfl⟩
  · rintro ⟨a, hok, hP, hv, hfl, rfl, rfl, rfl⟩; exact .rejectShrink s a hok hP hv hfl

/-- **T13, `FLOOR_EXIT_REJECT`** (push S:12003; S:11997-12005). Guard
`P_v ∧ v = reject ∧ fl ∧ fe(pred_df)`. INVALIDATED BY: the floor-exit predicate or the floor test
(S:11997). -/
theorem major_floorExitReject_iff :
    Major cfg O .floorExitReject s o ↔ ∃ a, AnsOk cfg O s a ∧ Popt cfg s a ∧
      (vOut cfg s a).v = .reject ∧ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ ∧
      FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred ∧
      o = .term .qpFailure (contState (rejS cfg s a) a) := by
  constructor
  · intro h; cases h with
    | floorExitReject _ a hok hP hv hfl hfe => exact ⟨a, hok, hP, hv, hfl, hfe, rfl⟩
  · rintro ⟨a, hok, hP, hv, hfl, hfe, rfl⟩; exact .floorExitReject s a hok hP hv hfl hfe

/-- **X2, `FLOOR_RESTORATION/<o>`** (push S:12020; S:12006-12028). Guard
`P_v ∧ v = reject ∧ fl ∧ ¬fe`; candidate `x_trial`. INVALIDATED BY: as T13, or the v0.2.1
restoration hand-back. -/
theorem major_floorRestoration_iff {k : RestoKind} :
    Major cfg O (.floorRestoration k) s o ↔ ∃ a res, AnsOk cfg O s a ∧ Popt cfg s a ∧
      (vOut cfg s a).v = .reject ∧ shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ ∧
      ¬ FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred ∧
      Resto cfg O (rejS cfg s a) (vOut cfg s a).xT res ∧ k = res.kind ∧
      o = restoOutcome a .restorationQp res := by
  constructor
  · intro h; cases h with
    | floorRestoration _ a res hok hP hv hfl hfe hR =>
      exact ⟨a, res, hok, hP, hv, hfl, hfe, hR, rfl, rfl⟩
  · rintro ⟨a, res, hok, hP, hv, hfl, hfe, hR, rfl, rfl⟩
    exact .floorRestoration s a res hok hP hv hfl hfe hR

/-- **X3, `RESTORE_VERDICT/<why>/<o>`** (push S:12065; S:12044-12072). Guard `P_v ∧ v = restore`;
candidate `x_trial` unless zero-elastic exhaustion. INVALIDATED BY: a change to the verdict
rewrites (S:11616-11661) or the restoration hand-back. -/
theorem major_restoreVerdict_iff {why : RestoreWhy} {k : RestoKind} :
    Major cfg O (.restoreVerdict why k) s o ↔ ∃ a res, AnsOk cfg O s a ∧ Popt cfg s a ∧
      (vOut cfg s a).v = .restore ∧ why = whyOf cfg s a ∧
      Resto cfg O (x3State cfg s a)
        (if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT) res ∧
      k = res.kind ∧ o = restoOutcome a .restorationQp res := by
  constructor
  · intro h; cases h with
    | restoreVerdict _ a why res hok hP hv hwhy hR =>
      subst hwhy
      exact ⟨a, res, hok, hP, hv, rfl, hR, rfl, rfl⟩
  · rintro ⟨a, res, hok, hP, hv, rfl, hR, rfl, rfl⟩
    exact .restoreVerdict s a _ res hok hP hv rfl hR

/-- **A1–A6, `ACCEPT/<k>·<sfx>`** (push S:12074 → commit S:12243-12401). Guard
`P_v ∧ v ∈ {AccF, AccH}`; `·STOPPED` iff C0. INVALIDATED BY: a change to the commit
(S:12292-12400), the C0 poll (S:12255), or the verdict pipeline (S:11616-11937). -/
theorem major_accept_iff {k : AcceptKind} {sfx : Suffix} :
    Major cfg O (.accept k sfx) s o ↔ ∃ a xC, AnsOk cfg O s a ∧ Popt cfg s a ∧
      accepts (vOut cfg s a).v = true ∧ (vOut cfg s a).xT = some xC ∧
      sfx = (if C0 (optS cfg s a) a then .stopped else .commit) ∧
      k = acceptKind cfg (optS cfg s a) a (vOut cfg s a) ∧
      o = (if sfx = .stopped then
             .term .commitStopped (stoppedState (optS cfg s a) a (vOut cfg s a).F)
           else .cont (commitState cfg (optS cfg s a) a xC
                        (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
                        (qsE a).regionLimited (vOut cfg s a).ctx
                        (decide ((vOut cfg s a).v = .acceptH)) (vOut cfg s a).F)) := by
  constructor
  · intro h; cases h with
    | accept _ a xC sfx hok hP hv hx hsfx => exact ⟨a, xC, hok, hP, hv, hx, hsfx, rfl, rfl⟩
  · rintro ⟨a, xC, hok, hP, hv, hx, hsfx, rfl, rfl⟩; exact .accept s a xC sfx hok hP hv hx hsfx

/-! ## 2. The restoration shell (`restoStep`, S:7318-8903) -/

/-- The state a requester holds after `enter_restoration`, whatever the outcome. -/
def RestoResult.st : RestoResult σ → DState σ
  | .refused s => s
  | .resumed s => s
  | .exited s => s

/-- **RS-1/RS-2: the refusals are frames** (S:7339-7386). An entry or budget refusal returns the
requester's state unchanged. INVALIDATED BY: a write added before S:7387. -/
theorem restoStep_refuse {o₁ o₂ : SubOut σ} (h : RefuseEntry cfg s false ∨ RefuseBudget cfg s) :
    restoStep cfg s o₁ o₂ = .refused s := by
  unfold restoStep
  rcases h with h | h
  · rw [ite_eq_left h]
  · by_cases he : RefuseEntry cfg s false
    · rw [ite_eq_left he]
    · rw [ite_eq_right he, ite_eq_left h]

/-- **RS-4/RS-13: past the refusals, the first phase is admitted** (S:7387-7402): the result's
state descends from `admitState s false o₁` (one entry counted, `used`, the spend), and the
all-rows continuation is entered only with `allRows = true` (no second count; depth ≤ 1). The
outcomes: a resume writes RS-8 at the phase's state; an exit writes RS-10/11/15. There is no
refusal outcome: the continuation's budget refusal (`.refused (admitState s false o₁)`) cannot
occur since the P1 model correction (correction 33), because `restoStep` has no such branch (R3's
guard implies the budget, S:8543 vs S:7370). INVALIDATED BY: a change to the admission writes or
to R3's continuation (S:8538-8549). -/
theorem restoStep_admitted {o₁ o₂ : SubOut σ} (h₁ : ¬ RefuseEntry cfg s false)
    (h₂ : ¬ RefuseBudget cfg s) :
    ∃ q o x, (q = admitState s false o₁ ∧ o = o₁ ∨
               q = admitState (admitState s false o₁) true o₂ ∧ o = o₂) ∧
      ((ResumeGate cfg s.ev.h o ∧ o.xr = some x ∧
          restoStep cfg s o₁ o₂ = .resumed (resumeState cfg q o x)) ∨
        restoStep cfg s o₁ o₂ = .exited (exitState cfg q o)) := by
  unfold restoStep
  rw [ite_eq_right h₁, ite_eq_right h₂]
  cases hx₁ : o₁.xr with
  | none =>
    exact ⟨_, o₁, s.x, Or.inl ⟨rfl, rfl⟩, Or.inr rfl⟩
  | some x₁ =>
    dsimp only
    by_cases h3 : o₁.rowsFin = true ∧ o₁.r3 = true
    · rw [ite_eq_left h3]
      cases hx₂ : o₂.xr with
      | none => exact ⟨_, o₂, s.x, Or.inr ⟨rfl, rfl⟩, Or.inr rfl⟩
      | some x₂ =>
        dsimp only
        by_cases hg : ResumeGate cfg s.ev.h o₂
        · rw [ite_eq_left hg]
          exact ⟨_, o₂, x₂, Or.inr ⟨rfl, rfl⟩, Or.inl ⟨hg, hx₂, rfl⟩⟩
        · rw [ite_eq_right hg]
          exact ⟨_, o₂, x₂, Or.inr ⟨rfl, rfl⟩, Or.inr rfl⟩
    · rw [ite_eq_right h3]
      by_cases hg : ResumeGate cfg s.ev.h o₁
      · rw [ite_eq_left hg]
        exact ⟨_, o₁, x₁, Or.inl ⟨rfl, rfl⟩, Or.inl ⟨hg, hx₁, rfl⟩⟩
      · rw [ite_eq_right hg]
        exact ⟨_, o₁, x₁, Or.inl ⟨rfl, rfl⟩, Or.inr rfl⟩

/-- **RS-4 entries count admissions** (S:7389). The result counts one entry exactly when the
first phase was admitted, whatever the outcome; the continuation adds none (RS-13). -/
theorem restoStep_entries {o₁ o₂ : SubOut σ} :
    (restoStep cfg s o₁ o₂).st.resto.entries =
      if RefuseEntry cfg s false ∨ RefuseBudget cfg s then s.resto.entries
      else s.resto.entries + 1 := by
  by_cases h : RefuseEntry cfg s false ∨ RefuseBudget cfg s
  · rw [restoStep_refuse h, ite_eq_left h]; rfl
  · rw [ite_eq_right h]
    rw [not_or] at h
    obtain ⟨q, o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] <;>
    simp [RestoResult.st, resumeState, exitState, admitState] <;> split <;>
    (try split_ifs) <;> rfl

/-- **The shell never commits and never arms the rollback** (RS-8, RS-10/11/15 write neither
`steps_accepted` nor `rollback`; S:7318-8903). -/
theorem restoStep_frame {o₁ o₂ : SubOut σ} :
    (restoStep cfg s o₁ o₂).st.stepsAccepted = s.stepsAccepted ∧
      (restoStep cfg s o₁ o₂).st.rollback = s.rollback := by
  by_cases h : RefuseEntry cfg s false ∨ RefuseBudget cfg s
  · rw [restoStep_refuse h]; exact ⟨rfl, rfl⟩
  · rw [not_or] at h
    obtain ⟨q, o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) h.1 h.2
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] <;>
    simp [RestoResult.st, resumeState, exitState, admitState] <;> split <;>
    (try split_ifs) <;> simp

/-- **RS-8: the resume writes** (S:8596-8633): the accepted count is marked, `rej`, `counted`,
`qpFail` and the rungs are cleared, the radius restarts, the full-step watch and mode end, the
funnel re-bases unclamped with the restored `h` (RS-7's `h_r`), and one entry was counted.
INVALIDATED BY: a change to the resume writes or to the v0.2.1 hand-back gates. -/
theorem restoStep_resumed {o₁ o₂ : SubOut σ} {s' : DState σ}
    (h : restoStep cfg s o₁ o₂ = .resumed s') :
    s'.resto.accAtResume = s.stepsAccepted ∧ s'.stepsAccepted = s.stepsAccepted ∧
      s'.resto.entries = s.resto.entries + 1 ∧ s'.rej = 0 ∧ s'.counted = 0 ∧ s'.qpFail = 0 ∧
      s'.rungs = ∅ ∧ s'.Δ = restartRadius cfg ∧ s'.fs = none ∧ s'.funnel.full = false ∧
      s'.rollback = s.rollback := by
  by_cases hr : RefuseEntry cfg s false ∨ RefuseBudget cfg s
  · rw [restoStep_refuse hr] at h; cases h
  · rw [not_or] at hr
    obtain ⟨q, o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) hr.1 hr.2
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] at h <;> cases h
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;>
      exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- The exit writes touch only `x`, `λ`, `atStart` and the latch. -/
theorem exitState_frame (q : DState σ) (o : SubOut σ) :
    (exitState cfg q o).resto = q.resto ∧ (exitState cfg q o).stepsAccepted = q.stepsAccepted ∧
      (exitState cfg q o).Δ = q.Δ ∧ (exitState cfg q o).funnel = q.funnel ∧
      (exitState cfg q o).fs = q.fs ∧
      (exitState cfg q o).rej = q.rej ∧ (exitState cfg q o).counted = q.counted ∧
      (exitState cfg q o).rollback = q.rollback := by
  unfold exitState
  dsimp only
  split <;> (try split_ifs) <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-- **RS-10/11/15: an exit keeps the radius, the funnel, the watch and the routing counters**
(S:8487-8515, 8654-8902): only `x`, `λ`, `atStart`, the latch and the restoration book move,
and one entry was counted. INVALIDATED BY: a write added to the exit paths. -/
theorem restoStep_exited {o₁ o₂ : SubOut σ} {s' : DState σ}
    (h : restoStep cfg s o₁ o₂ = .exited s') :
    s'.resto.entries = s.resto.entries + 1 ∧ s'.resto.accAtResume = s.resto.accAtResume ∧
      s'.stepsAccepted = s.stepsAccepted ∧ s'.Δ = s.Δ ∧ s'.funnel = s.funnel ∧ s'.fs = s.fs ∧
      s'.rej = s.rej ∧ s'.counted = s.counted ∧ s'.rollback = s.rollback := by
  by_cases hr : RefuseEntry cfg s false ∨ RefuseBudget cfg s
  · rw [restoStep_refuse hr] at h; cases h
  · rw [not_or] at hr
    obtain ⟨q, o, x, hq, he⟩ := restoStep_admitted (o₁ := o₁) (o₂ := o₂) hr.1 hr.2
    rcases he with ⟨-, -, he⟩ | he <;> rw [he] at h <;> cases h
    obtain ⟨e1, e2, e3, e4, e5, e6, e7, e8⟩ := exitState_frame q o
    rw [e1, e2, e3, e4, e5, e6, e7, e8]
    rcases hq with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> exact ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

/-! ## 3. The dispatch input carries the pending rung (decided 2026-12-16, P1 review finding 1) -/

/-- **The pending rung reaches the QP input** (S:10424-10427 reads R4, S:7059 reads R3, both
before the S:10537 clear). The dispatch's input `qpIn (preDispS …)` carries the pending rung of
the major-start state: the prelude (P2-P7), the build (B1/B2) and the S:10412 disarm do not
write it. The state past the dispatch has it cleared. INVALIDATED BY: a write of `pending_rung`
between the major's start and S:10535, or a read moved after S:10537. MODEL statement. -/
theorem qpIn_pending {a : Ans σ} :
    (qpIn (preDispS cfg s a)).pending = s.pending ∧ (dispS cfg s a).pending = none := by
  refine ⟨?_, rfl⟩
  have hs : (seedState cfg s).pending = s.pending := by
    unfold seedState; split_ifs <;> (try split) <;> rfl
  have hw : (watchState cfg a.resid (seedState cfg s)).pending = (seedState cfg s).pending := by
    unfold watchState; split
    · rfl
    · dsimp only; split_ifs <;> rfl
  have hp : (preludeState cfg s a).pending = s.pending := by
    unfold preludeState; dsimp only; split <;> exact hw.trans hs
  have hb : (buildState (preludeState cfg s a) a).pending = (preludeState cfg s a).pending := by
    unfold buildState; dsimp only; split <;> split_ifs <;> rfl
  exact hb.trans hp

/-- **The QP oracle sees the pending rung** (the useful form of `qpIn_pending`): on admitted
answers, at a major that reaches the dispatch, the dispatch answer `a.qs` is admitted by `O.qp`
at an input whose pending rung is the major-start state's (`some .algebra`/`some .reg` after a
major that took R3/R4, `take_rung` S:10978-10982). MODEL statement. -/
theorem ansOk_qp_pending {a : Ans σ} (hok : AnsOk cfg O s a)
    (hP : Pqp cfg (preludeState cfg s a) a) :
    ∃ i : QpIn σ, O.qp i a.qs ∧ i.pending = s.pending :=
  ⟨_, hok.2.1 hP, qpIn_pending.1⟩

end

end SqpDriver

end GlobalizationProofs
