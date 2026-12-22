import GlobalizationProofs.SqpDriverRun

/-!
# The SQP driver transition model, P1 long push: `runMajor_cases` (pin 907091f84)

Status: **P1 long push. REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c;
checked @ 0c1ffb925)** (PROCESS rule 2). Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).

`Major` is the graph of `runMajor` on admitted answers (`runMajor_cases`), in both directions:

* `runMajor_sound`: on answers admitted by `AnsOk` and restoration answers admitted by
  `RestoAnsOk`, `runMajor`'s leaf and outcome satisfy `Major`. It assumes nothing beyond the
  admissions: `accept_has_step` reads BX-8 (an `AnsOk` clause: the recorded `predT` is not finite
  when the routed answer has no step). Until the bounds re-pin it read contract row QP-14 instead;
  `hq : QP_14 O` was dropped as unused from this module's statements (2026-12-18, Part B).
* `runMajor_complete`: every `Major` instance is `runMajor` on some admitted answers. It assumes
  nothing: the 26 constructors' guards are pairwise exclusive and select the cascade's branch.

Both directions are statements about the MODEL. Model↔code completeness, for normal returns
(exception unwinding is out of scope, `SqpDriver.lean` "Exclusions"), is not a Lean theorem:
it rests on the push-site census (`Label.pushSite`, 22 sites) and the Linux conformance replay
(`contracts/LINUX-WORKLIST.md` LBL-0). Tolerance gaps (PROCESS rule 7): ℝ arithmetic for the
funnel width (FP-11) and `h` (FP-9); NaN collapses to "every comparison fails" (FP-15); the
strategy is fixed to `FunnelStrategy`; the production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig} {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ} {ra : RestoAns σ}

/-! ## 1. The accepted trial point (BX-8) -/

/-- `judge` accepts only a context whose `pred` is finite (FC:51-55: the finite guard comes
first). -/
theorem judge_accepts_fin {K : FunnelK} {F : FunnelSt} {c : JCtx}
    (h : accepts (judge K F c).1 = true) : c.pred.fin.isSome = true := by
  unfold judge at h
  split at h
  · rename_i hp
    simp [hp]
  · simp [accepts] at h

/-- The first verdict, after the override, accepts only with a step: a zero step has one, and a
judged acceptance has a finite `pred` (the recorded `predT`), hence (BX-8, as `hq`) a step. -/
theorem v1_accepts_step {s₁ sO : DState σ} (hq : (qsE a).p = none → a.predT.fin = none)
    (h : accepts (v1 cfg s₁ sO a) = true) : (qsE a).p.isSome = true := by
  simp only [v1] at h
  split_ifs at h with h1
  · simp [accepts] at h
  · unfold firstV at h
    split_ifs at h with h2 h3
    · simp [accepts] at h
    · obtain ⟨-, v, hv, -⟩ := h3
      simp [hv]
    · have hf := judge_accepts_fin h
      cases hp : (qsE a).p with
      | some v => rfl
      | none => simp [mainCtx, hq hp] at hf

/-- The verdict pipeline accepts only with a trial point (generic over the two states). -/
theorem verdictPipe_xT {s₁ sO : DState σ} (hq : (qsE a).p = none → a.predT.fin = none)
    (hv : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (verdictPipe cfg s₁ sO a).xT.isSome = true := by
  by_cases hA : (verdictPipe cfg s₁ sO a).srAdmitted = true
  · simp only [verdictPipe, decide_eq_true_eq] at hA
    simp only [verdictPipe]
    rw [ite_eq_left hA, Option.isSome_some]
  · simp only [verdictPipe, decide_eq_true_eq] at hA
    by_cases hS : (verdictPipe cfg s₁ sO a).socApplied = true
    · simp only [verdictPipe, decide_eq_true_eq] at hS
      simp only [verdictPipe]
      rw [ite_eq_right hA, ite_eq_left hS, Option.isSome_map]
      exact hS.1.2.2
    · simp only [verdictPipe, decide_eq_true_eq] at hS
      simp only [verdictPipe] at hv ⊢
      rw [ite_eq_right hA, ite_eq_right hS] at hv
      rw [ite_eq_right hA, ite_eq_right hS, Option.isSome_map]
      exact v1_accepts_step hq hv

/-- BX-8 at the routed answer (restated at the bounds re-pin, Part B, 2026-12-18): on the optimal
branch, when the routed answer has no step the recorded `predT` is not finite. It is `AnsOk`'s
last clause (BX-8 [R]: `pred_df` is computed only on a sized finite step, S:11871-11895 at
`af040ad00`); it replaces QP-14 (the raw `pred`), and `hq : QP_14 O` is dropped. -/
theorem qsE_pred_none (hok : AnsOk cfg O s a) (hP : Popt0 cfg s a) :
    (qsV cfg s a).p = none → a.predT.fin = none :=
  hok.2.2.2.2.2.2 hP

/-- BX-8 holds of an answer whose routed answer has a step (the witnesses' route to `AnsOk`'s last
clause; bounds re-pin, Part B). -/
theorem bx8_of_isSome (h : (qsE a).p.isSome = true) :
    Popt0 cfg s a → (qsV cfg s a).p = none → a.predT.fin = none := fun _ hn => by
  rw [show (qsE a).p = none from hn] at h
  cases h

/-- **`accept_has_step` (the QP-14 obligation of notes §3).** On admitted answers, an accepted
verdict on the optimal branch has a trial point: `(vOut cfg s a).xT = some xC`. The SOC and the
slack reset carry their own point; the first verdict's acceptance is a zero step (which has a
step) or a judged one (finite `pred`, the recorded `predT`, hence a step by BX-8). Model
statement; BX-8 is [R] (bounds re-pin, Part B). Its QP-14 hypothesis (`hq : QP_14 O`) was
dropped as unused (2026-12-18): BX-8 replaced QP-14 as its premise. The code never takes a non-finite
optimal step to an accept: QP-15 is enforced by code since 69dd2182c (the answer guard S:10893
demotes such an answer to `numError` before the zero-step test), so the model's `p = none`
reading of it is never exercised. [reviewed 2026-12-16: review fix 3; QP-15 status updated at the
907091f84 re-pin] Tolerance gaps: FP-11, FP-9, FP-15 as in the module
docstring. -/
theorem accept_has_step (hok : AnsOk cfg O s a) (hP : Popt0 cfg s a)
    (hv : accepts (vOut cfg s a).v = true) : ∃ xC, (vOut cfg s a).xT = some xC :=
  Option.isSome_iff_exists.mp (verdictPipe_xT (qsE_pred_none hok hP) hv)

/-! ## 2. The cascade's prefixes -/

theorem branch_qp (hP : Pqp cfg (preludeState cfg s a) a) : branch cfg a s = brQp cfg s a := by
  obtain ⟨⟨hkf, hT⟩, hqf, hs1, hs2⟩ := hP
  rw [branch, ite_eq_left hkf, ite_eq_right hT, ite_eq_left hqf, ite_eq_right (by simp [hs1]),
    ite_eq_right (by simp [hs2])]

theorem brQp_past (hE : PastElastic a) : brQp cfg s a = brPast cfg s a := by
  unfold brQp
  rcases hE with h | ⟨h3, hu⟩
  · rw [ite_eq_right (by simp [h])]
  · split_ifs <;> simp_all

theorem branch_popt0 (hP : Popt0 cfg s a) : branch cfg a s = brOpt cfg s a := by
  rw [branch_qp hP.1, brQp_past hP.2.1, brPast, ite_eq_left hP.2.2]

theorem branch_popt (hP : Popt cfg s a) : branch cfg a s = brVerdict cfg s a := by
  rw [branch_popt0 hP.1, brOpt, ite_eq_right hP.2]

theorem branch_pfail (hP : Pfail cfg s a) : branch cfg a s = brFail cfg s a := by
  rw [branch_qp hP.1, brQp_past hP.2.1, brPast, ite_eq_right hP.2.2]

theorem branch_route (hP : RouteP cfg s a) : branch cfg a s = brRoute cfg s a := by
  rw [branch_pfail hP.1, brFail, ite_eq_right hP.2.1, dite_eq_right hP.2.2]

theorem branch_lad (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true)
    (hs3 : a.s3 = false) (hU : a.lad.usable = false) : branch cfg a s = brLad cfg s a := by
  rw [branch_qp hP, brQp, ite_eq_left heg, ite_eq_right (by simp [hs3]), ite_eq_right (by simp [hU])]

theorem branch_sub (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = false) :
    branch cfg a s = brSub cfg s a := by
  rw [branch, ite_eq_left hP.1, ite_eq_right hP.2, ite_eq_right (by simp [hqf])]

/-- The rung `E1g` names is unique. -/
theorem E1g_unique {sD : DState σ} {r r' : Rung} (h : E1g cfg sD a r) (h' : E1g cfg sD a r') :
    r = r' := by
  have := h.2.2.2.2.2.1.symm.trans h'.2.2.2.2.2.1
  simpa using this

/-- A restoration admitted at the request is a `Resto` instance. -/
theorem resto_of_ok {q : DState σ} {c : Option (Vec σ.n)} (h : RestoOk cfg O q c ra) :
    Resto cfg O q c (restoStep cfg q ra.sub1 ra.sub2) :=
  ⟨ra.sub1, ra.sub2, rfl, h.1, h.2⟩

/-! ## 3. Soundness: `runMajor` lands in `Major` -/

section Sound

variable (hok : AnsOk cfg O s a) (hra : RestoAnsOk cfg O s a ra)
include hok hra

theorem sound_nf {nr : NoRung} (hR : RouteP cfg s a) (hRO : RO cfg s a) (hNF : NFat cfg s a nr)
    (hb : branch cfg a s = brNF cfg s a nr) :
    Major cfg O (finish cfg a ra s (brNF cfg s a nr)).1 s
      (finish cfg a ra s (brNF cfg s a nr)).2 := by
  by_cases hfe : FloorExit cfg a.within (dispS cfg s a).ev.f
      (if a.qs.p.isSome then a.predFl else .nan)
  · rw [show brNF cfg s a nr = .t10 nr by rw [brNF, ite_eq_left hfe]]
    exact Major.floorExitRouted s a nr hok hR hRO hNF hfe
  · by_cases hff : FF cfg a.qs a.within
    · rw [show brNF cfg s a nr = .t11 nr by rw [brNF, ite_eq_right hfe, ite_eq_left hff]]
      exact Major.feasibleFailureExit s a nr hok hR hRO hNF hfe hff
    · have e : brNF cfg s a nr = .f3 nr := by rw [brNF, ite_eq_right hfe, ite_eq_right hff]
      rw [e]
      exact Major.routedRestoration s a nr _ hok hR hRO hNF hfe hff
        (resto_of_ok (hra (routedState cfg s a) none (by simp only [restoReq, hb, e])))

theorem sound_route (hR : RouteP cfg s a) :
    Major cfg O (finish cfg a ra s (brRoute cfg s a)).1 s
      (finish cfg a ra s (brRoute cfg s a)).2 := by
  have hb := branch_route hR
  by_cases hRO : RO cfg s a
  · cases hn : nextRung (dispS cfg s a) a.qs a with
    | none =>
      have e : brRoute cfg s a = brNF cfg s a .noRung := by
        rw [brRoute, ite_eq_left hRO]; simp only [hn]
      rw [e]
      exact sound_nf hok hra hR hRO (Or.inl ⟨rfl, hn⟩) (hb.trans e)
    | some r =>
      by_cases hfl : r = .shrink ∧ shrinkHitsFloor cfg.Δmin (dispS cfg s a).Δ
      · have e : brRoute cfg s a = brNF cfg s a .floor := by
          rw [brRoute, ite_eq_left hRO]; simp only [hn, ite_eq_left hfl]
        rw [e]
        obtain ⟨rfl, hfl'⟩ := hfl
        exact sound_nf hok hra hR hRO (Or.inr ⟨rfl, hn, hfl'⟩) (hb.trans e)
      · have e : brRoute cfg s a = .f2 r := by
          rw [brRoute, ite_eq_left hRO]; simp only [hn, ite_eq_right hfl]
        rw [e]
        exact Major.routedRung s a r hok hR hRO hn hfl
  · rw [show brRoute cfg s a = .t12 by rw [brRoute, ite_eq_right hRO]]
    exact Major.failureExit s a hok hR hRO

theorem sound_fail (hP : Pfail cfg s a) :
    Major cfg O (finish cfg a ra s (brFail cfg s a)).1 s
      (finish cfg a ra s (brFail cfg s a)).2 := by
  by_cases hcs : cfg.stopPhase = true ∧ a.qs.walkOwns = true
  · rw [show brFail cfg s a = .t9 by rw [brFail, ite_eq_left hcs]]
    exact Major.curvatureSwitch s a hok hP hcs
  · by_cases hF : F1g cfg s a
    · obtain ⟨v, hv⟩ := Option.isSome_iff_exists.mp (F1g_isSome hF)
      rw [show brFail cfg s a = .f1 v by
        rw [brFail, ite_eq_right hcs, dite_eq_left hF, Option.get_of_eq_some _ hv]]
      exact Major.failureStep s a v _ hok hP hcs hF hv rfl
    · rw [show brFail cfg s a = brRoute cfg s a by rw [brFail, ite_eq_right hcs, dite_eq_right hF]]
      exact sound_route hok hra ⟨hP, hcs, hF⟩

theorem sound_verdict (hP : Popt cfg s a) :
    Major cfg O (finish cfg a ra s (brVerdict cfg s a)).1 s
      (finish cfg a ra s (brVerdict cfg s a)).2 := by
  have hb := branch_popt hP
  by_cases hv : (vOut cfg s a).v = .reject
  · by_cases hfl : shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ
    · by_cases hfe : FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred
      · rw [show brVerdict cfg s a = .t13 by rw [brVerdict, ite_eq_left hv, ite_eq_left hfl, ite_eq_left hfe]]
        exact Major.floorExitReject s a hok hP hv hfl hfe
      · have e : brVerdict cfg s a = .x2 := by rw [brVerdict, ite_eq_left hv, ite_eq_left hfl, ite_eq_right hfe]
        rw [e]
        exact Major.floorRestoration s a _ hok hP hv hfl hfe
          (resto_of_ok (hra (rejS cfg s a) (vOut cfg s a).xT (by simp only [restoReq, hb, e])))
    · rw [show brVerdict cfg s a = .x1 by rw [brVerdict, ite_eq_left hv, ite_eq_right hfl]]
      exact Major.rejectShrink s a hok hP hv hfl
  · by_cases hr : (vOut cfg s a).v = .restore
    · have e : brVerdict cfg s a = .x3 := by rw [brVerdict, ite_eq_right hv, ite_eq_left hr]
      rw [e]
      exact Major.restoreVerdict s a (whyOf cfg s a) _ hok hP hr rfl
        (resto_of_ok (hra (x3State cfg s a)
          (if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT)
          (by simp only [restoReq, hb, e])))
    · have hacc : accepts (vOut cfg s a).v = true := by
        cases h : (vOut cfg s a).v <;> simp_all [accepts]
      obtain ⟨xC, hx⟩ := accept_has_step hok hP.1 hacc
      rw [show brVerdict cfg s a = .acc xC by
        rw [brVerdict, ite_eq_right hv, ite_eq_right hr]; simp only [hx]]
      exact Major.accept s a xC _ hok hP hacc hx rfl

theorem sound_past (hP : Pqp cfg (preludeState cfg s a) a) (hE : PastElastic a) :
    Major cfg O (finish cfg a ra s (brPast cfg s a)).1 s
      (finish cfg a ra s (brPast cfg s a)).2 := by
  by_cases hst : (qsE a).status = .optimal
  · have hP0 : Popt0 cfg s a := ⟨hP, hE, hst⟩
    rw [brPast, ite_eq_left hst, brOpt]
    by_cases hz : ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true
    · rw [ite_eq_left hz]
      exact Major.eqbHandoffZero s a hok hP0 hz.1 hz.2.1 hz.2.2
    · rw [ite_eq_right hz]
      exact sound_verdict hok hra ⟨hP0, hz⟩
  · rw [brPast, ite_eq_right hst]
    exact sound_fail hok hra ⟨hP, hE, hst⟩

theorem sound_lad (hP : Pqp cfg (preludeState cfg s a) a) (heg : a.eg = true)
    (hs3 : a.s3 = false) (hU : a.lad.usable = false) :
    Major cfg O (finish cfg a ra s (brLad cfg s a)).1 s
      (finish cfg a ra s (brLad cfg s a)).2 := by
  have hb := branch_lad hP heg hs3 hU
  by_cases hE : ∃ r, E1g cfg (dispS cfg s a) a r
  · rw [show brLad cfg s a = .e1 (Classical.choose hE) by rw [brLad, dite_eq_left hE]]
    exact Major.ladderRung s a _ hok hP heg hs3 hU (Classical.choose_spec hE)
  · have hE' : ∀ r, ¬ E1g cfg (dispS cfg s a) a r := fun r h => hE ⟨r, h⟩
    by_cases hff : FF cfg a.qs a.within ∧ a.qs.fallback = false
    · rw [show brLad cfg s a = .t8 by rw [brLad, dite_eq_right hE, ite_eq_left hff]]
      exact Major.ladderFeasibleExit s a hok hP heg hs3 hU hE' hff.1 hff.2
    · have e : brLad cfg s a = .e2 := by rw [brLad, dite_eq_right hE, ite_eq_right hff]
      rw [e]
      exact Major.ladderRestoration s a _ hok hP heg hs3 hU hE' hff
        (resto_of_ok (hra (dispS cfg s a) (candE cfg s a) (by simp only [restoReq, hb, e])))

theorem sound_qp (hP : Pqp cfg (preludeState cfg s a) a) :
    Major cfg O (finish cfg a ra s (brQp cfg s a)).1 s
      (finish cfg a ra s (brQp cfg s a)).2 := by
  by_cases heg : a.eg = true
  · by_cases hs3 : a.s3 = true
    · rw [show brQp cfg s a = .t7l by rw [brQp, ite_eq_left heg, ite_eq_left hs3]]
      exact Major.stopLadder s a hok hP heg hs3
    · have hs3' : a.s3 = false := by simpa using hs3
      by_cases hU : a.lad.usable = true
      · rw [brQp_past (Or.inr ⟨hs3', hU⟩)]
        exact sound_past hok hra hP (Or.inr ⟨hs3', hU⟩)
      · rw [show brQp cfg s a = brLad cfg s a by rw [brQp, ite_eq_left heg, ite_eq_right hs3, ite_eq_right hU]]
        exact sound_lad hok hra hP heg hs3' (by simpa using hU)
  · have hE : PastElastic a := Or.inl (by simpa using heg)
    rw [brQp_past hE]
    exact sound_past hok hra hP hE

omit hra in
theorem sound_sub (hP : Ptest cfg (preludeState cfg s a) a) (hqf : a.qf = false) :
    Major cfg O (finish cfg a ra s (brSub cfg s a)).1 s
      (finish cfg a ra s (brSub cfg s a)).2 := by
  cases hhf : a.hf with
  | some lam =>
    rw [show brSub cfg s a = .t5 lam by rw [brSub]; simp only [hhf]]
    exact Major.hfCert s a lam hok hP hqf hhf
  | none =>
    cases hr : (buildState (preludeState cfg s a) a).rollback with
    | none =>
      rw [show brSub cfg s a = .t6 by rw [brSub]; simp only [hhf, hr]]
      exact Major.nonfiniteSubproblem s a hok hP hqf hhf (by rintro ⟨r, h, -⟩; simp [hr] at h)
    | some r =>
      by_cases hc : (buildState (preludeState cfg s a) a).fs = none ∧
          ¬ shrinkHitsFloor cfg.Δmin r.Δ
      · rw [show brSub cfg s a = .n2 r by rw [brSub]; simp only [hhf, hr, ite_eq_left hc]]
        exact Major.rollbackSubproblem s a r a.rbBest hok hP hqf hhf hr ⟨r, hr, hc⟩
      · rw [show brSub cfg s a = .t6 by rw [brSub]; simp only [hhf, hr, ite_eq_right hc]]
        exact Major.nonfiniteSubproblem s a hok hP hqf hhf (by
          rintro ⟨r', h, h'⟩
          rw [hr] at h
          cases h
          exact hc h')

end Sound

/-- **`runMajor_sound`.** On answers admitted by `AnsOk` and restoration answers admitted at the
path's request (`RestoAnsOk`), `runMajor`'s leaf and outcome are a `Major` instance. Assumes
nothing more (`hq : QP_14 O` dropped as unused, 2026-12-18: `accept_has_step` reads BX-8). MODEL statement: it says the cascade and the 26 constructors
agree, nothing about the code; model↔code completeness, for normal returns, is the push-site
census plus the Linux replay (LBL-0). Tolerance gaps: FP-11 (width over ℝ), FP-9 (`h` over
ℝ), FP-15 (NaN fails every comparison); `FunnelStrategy` only; production build only. -/
theorem runMajor_sound (hok : AnsOk cfg O s a) (hra : RestoAnsOk cfg O s a ra) :
    Major cfg O (runMajor cfg a ra s).1 s (runMajor cfg a ra s).2 := by
  show Major cfg O (finish cfg a ra s (branch cfg a s)).1 s (finish cfg a ra s (branch cfg a s)).2
  by_cases hkf : a.kf = true
  · by_cases hT : ExitT cfg (preludeState cfg s a) a
    · by_cases hst : StopT (preludeState cfg s a) a
      · rw [show branch cfg a s = .t3 by rw [branch, ite_eq_left hkf, ite_eq_left hT, ite_eq_left hst]]
        exact Major.stopExitTest s a hok hkf hst
      · rw [show branch cfg a s = .t24 by rw [branch, ite_eq_left hkf, ite_eq_left hT, ite_eq_right hst]]
        exact Major.finishTest s a _ hok hkf hT hst rfl
    · have hPt : Ptest cfg (preludeState cfg s a) a := ⟨hkf, hT⟩
      by_cases hqf : a.qf = true
      · by_cases hs1 : a.s1 = true
        · rw [show branch cfg a s = .t7b by rw [branch, ite_eq_left hkf, ite_eq_right hT, ite_eq_left hqf, ite_eq_left hs1]]
          exact Major.stopBuild s a hok hPt hqf hs1
        · by_cases hs2 : a.s2 = true
          · rw [show branch cfg a s = .t7d by
              rw [branch, ite_eq_left hkf, ite_eq_right hT, ite_eq_left hqf, ite_eq_right hs1, ite_eq_left hs2]]
            exact Major.stopDispatch s a hok hPt hqf (by simpa using hs1) hs2
          · have hP : Pqp cfg (preludeState cfg s a) a :=
              ⟨hPt, hqf, by simpa using hs1, by simpa using hs2⟩
            rw [branch_qp hP]
            exact sound_qp hok hra hP
      · have hqf' : a.qf = false := by simpa using hqf
        rw [branch_sub hPt hqf']
        exact sound_sub hok hPt hqf'
  · have hkf' : a.kf = false := by simpa using hkf
    cases hr : s.rollback with
    | none =>
      rw [show branch cfg a s = .t1 by rw [branch, ite_eq_right hkf]; simp only [hr]]
      exact Major.nonfiniteIterate s a hok hkf' (by rintro ⟨r, h, -⟩; simp [hr] at h)
    | some r =>
      by_cases hc : s.fs = none ∧ ¬ shrinkHitsFloor cfg.Δmin r.Δ
      · rw [show branch cfg a s = .n1 r by rw [branch, ite_eq_right hkf]; simp only [hr, ite_eq_left hc]]
        exact Major.rollbackMeasure s a r a.rbBest hok hkf' hr ⟨r, hr, hc⟩
      · rw [show branch cfg a s = .t1 by rw [branch, ite_eq_right hkf]; simp only [hr, ite_eq_right hc]]
        exact Major.nonfiniteIterate s a hok hkf' (by
          rintro ⟨r', h, h'⟩
          rw [hr] at h
          cases h
          exact hc h')

/-! ## 4. Completeness: every `Major` instance is `runMajor` -/

/-- Restoration answers built from the state alone, for the leaves that request no restoration
(`RestoAnsOk` is vacuous there). -/
def RestoAns.dummy (s : DState σ) : RestoAns σ :=
  let o : SubOut σ :=
    { status := .other, xr := none, evr := s.ev,
      rowsFin := false, objFin := false, feasR := .nan, boxR := .nan,
      hR := .nan, pricedFeas := .nan, stalled := false, certified := false, stopped := false,
      r3 := false, noWorse := false, spent := 0, lamE := s.lamE, lamI := s.lamI,
      latch := s.latch }
  ⟨o, o⟩

/-- A leaf that requests no restoration admits any restoration answers. -/
theorem restoAnsOk_of_none (h : restoReq cfg a s = none) : RestoAnsOk cfg O s a ra := by
  intro q c hq
  rw [h] at hq
  cases hq

/-- `branch` does not read `rbBest`. -/
theorem branch_rbBest (b : σ.Best) : branch cfg { a with rbBest := b } s = branch cfg a s := rfl

/-- `restoReq` does not read `rbBest`. -/
theorem restoReq_rbBest (b : σ.Best) :
    restoReq cfg { a with rbBest := b } s = restoReq cfg a s := rfl

/-- Packaging: a branch equation, its writes and the admissions give the existential. -/
theorem complete_of {b : Br σ} {c : Leaf} {r : Outcome σ} (hok : AnsOk cfg O s a)
    (hra : RestoAnsOk cfg O s a ra) (hb : branch cfg a s = b) (hf : finish cfg a ra s b = (c, r)) :
    ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) :=
  ⟨a, ra, hok, hra, by show finish cfg a ra s (branch cfg a s) = _; rw [hb, hf]⟩

/-- The non-restoration packaging. -/
theorem complete_nr {b : Br σ} {c : Leaf} {r : Outcome σ} (hok : AnsOk cfg O s a)
    (hb : branch cfg a s = b) (hn : restoReq cfg a s = none)
    (hf : finish cfg a (RestoAns.dummy s) s b = (c, r)) :
    ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) :=
  complete_of hok (restoAnsOk_of_none hn) hb hf

/-- `NF` with its sub-label selects `brNF`. -/
theorem brRoute_nf {nr : NoRung} (hRO : RO cfg s a) (hNF : NFat cfg s a nr) :
    brRoute cfg s a = brNF cfg s a nr := by
  rcases hNF with ⟨rfl, hn⟩ | ⟨rfl, hn, hfl⟩
  · rw [brRoute, ite_eq_left hRO]; simp only [hn]
  · rw [brRoute, ite_eq_left hRO]; simp only [hn, true_and]; exact ite_eq_left hfl

/-- The accepting verdicts are neither `reject` nor `restore`. -/
theorem not_reject_restore {v : Verdict} (h : accepts v = true) :
    v ≠ .reject ∧ v ≠ .restore := by
  cases v <;> simp_all [accepts]

/-- **`runMajor_complete`.** Every `Major` instance is `runMajor` on admitted answers: the 26
constructors' guards are pairwise exclusive and each selects its own branch of the cascade. The
two rollback leaves take their free best `b` as the answer `rbBest`, which nothing else reads;
the four requesters take their sub-solve answers from the `Resto` witness. Assumes nothing.
MODEL statement (see `runMajor_sound` for what it does not claim and the tolerance gaps). -/
theorem runMajor_complete {c : Leaf} {r : Outcome σ} (h : Major cfg O c s r) :
    ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) := by
  cases h with
  | rollbackMeasure s a r b hok hkf hr hrb =>
    obtain ⟨r', hr', hc⟩ := hrb
    rw [hr] at hr'
    cases hr'
    have hb : branch cfg a s = .n1 r := by
      rw [branch, ite_eq_right (by simp [hkf])]; simp only [hr, ite_eq_left hc]
    exact complete_nr (a := { a with rbBest := b }) hok ((branch_rbBest b).trans hb)
      (by rw [restoReq_rbBest]; simp only [restoReq, hb]) rfl
  | nonfiniteIterate s a hok hkf hrb =>
    have hb : branch cfg a s = .t1 := by
      rw [branch, ite_eq_right (by simp [hkf])]
      cases hr : s.rollback with
      | none => rfl
      | some r => simp only [ite_eq_right (fun hc => hrb ⟨r, hr, hc⟩)]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | stopExitTest s a hok hkf hT =>
    have hb : branch cfg a s = .t3 := by
      rw [branch, ite_eq_left hkf,
        ite_eq_left (show ExitT cfg (preludeState cfg s a) a from Or.inr (Or.inl hT)), ite_eq_left hT]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | finishTest s a k hok hkf hT hst hk =>
    subst hk
    have hb : branch cfg a s = .t24 := by
      rw [branch, ite_eq_left hkf, ite_eq_left hT, ite_eq_right hst]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | hfCert s a lam hok hP hqf hhf =>
    have hb : branch cfg a s = .t5 lam := by rw [branch_sub hP hqf, brSub]; simp only [hhf]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | rollbackSubproblem s a r b hok hP hqf hhf hr hrb =>
    obtain ⟨r', hr', hc⟩ := hrb
    rw [hr] at hr'
    cases hr'
    have hb : branch cfg a s = .n2 r := by
      rw [branch_sub hP hqf, brSub]; simp only [hhf, hr, ite_eq_left hc]
    exact complete_nr (a := { a with rbBest := b }) hok ((branch_rbBest b).trans hb)
      (by rw [restoReq_rbBest]; simp only [restoReq, hb]) rfl
  | nonfiniteSubproblem s a hok hP hqf hhf hrb =>
    have hb : branch cfg a s = .t6 := by
      rw [branch_sub hP hqf, brSub]
      simp only [hhf]
      cases hr : (buildState (preludeState cfg s a) a).rollback with
      | none => rfl
      | some r => simp only [ite_eq_right (fun hc => hrb ⟨r, hr, hc⟩)]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | stopBuild s a hok hP hqf hs =>
    have hb : branch cfg a s = .t7b := by
      rw [branch, ite_eq_left hP.1, ite_eq_right hP.2, ite_eq_left hqf, ite_eq_left hs]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | stopDispatch s a hok hP hqf hs1 hs =>
    have hb : branch cfg a s = .t7d := by
      rw [branch, ite_eq_left hP.1, ite_eq_right hP.2, ite_eq_left hqf,
        ite_eq_right (by simp [hs1]), ite_eq_left hs]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | stopLadder s a hok hP heg hs =>
    have hb : branch cfg a s = .t7l := by
      rw [branch_qp hP, brQp, ite_eq_left heg, ite_eq_left hs]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | ladderRung s a r hok hP heg hs3 hU hE1 =>
    have hE : ∃ r, E1g cfg (dispS cfg s a) a r := ⟨r, hE1⟩
    have hb : branch cfg a s = .e1 r := by
      rw [branch_lad hP heg hs3 hU, brLad, dite_eq_left hE, E1g_unique (Classical.choose_spec hE) hE1]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | ladderFeasibleExit s a hok hP heg hs3 hU hE1 hff hfb =>
    have hb : branch cfg a s = .t8 := by
      rw [branch_lad hP heg hs3 hU, brLad, dite_eq_right (fun ⟨r, h⟩ => hE1 r h),
        ite_eq_left (And.intro hff hfb)]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | ladderRestoration s a res hok hP heg hs3 hU hE1 hff hR =>
    obtain ⟨o₁, o₂, rfl, h₁, h₂⟩ := hR
    have hb : branch cfg a s = .e2 := by
      rw [branch_lad hP heg hs3 hU, brLad, dite_eq_right (fun ⟨r, h⟩ => hE1 r h), ite_eq_right hff]
    refine complete_of (ra := ⟨o₁, o₂⟩) hok ?_ hb rfl
    intro q c hq
    simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
    obtain ⟨rfl, rfl⟩ := hq
    exact ⟨h₁, h₂⟩
  | curvatureSwitch s a hok hP hcs =>
    have hb : branch cfg a s = .t9 := by rw [branch_pfail hP, brFail, ite_eq_left hcs]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | failureStep s a v sfx hok hP hcs hF1 hp hsfx =>
    subst hsfx
    have hb : branch cfg a s = .f1 v := by
      rw [branch_pfail hP, brFail, ite_eq_right hcs, dite_eq_left hF1, Option.get_of_eq_some _ hp]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | floorExitRouted s a nr hok hP hRO hNF hfe =>
    have hb : branch cfg a s = .t10 nr := by
      rw [branch_route hP, brRoute_nf hRO hNF, brNF, ite_eq_left hfe]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | feasibleFailureExit s a nr hok hP hRO hNF hfe hff =>
    have hb : branch cfg a s = .t11 nr := by
      rw [branch_route hP, brRoute_nf hRO hNF, brNF, ite_eq_right hfe, ite_eq_left hff]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | routedRestoration s a nr res hok hP hRO hNF hfe hff hR =>
    obtain ⟨o₁, o₂, rfl, h₁, h₂⟩ := hR
    have hb : branch cfg a s = .f3 nr := by
      rw [branch_route hP, brRoute_nf hRO hNF, brNF, ite_eq_right hfe, ite_eq_right hff]
    refine complete_of (ra := ⟨o₁, o₂⟩) hok ?_ hb rfl
    intro q c hq
    simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
    obtain ⟨rfl, rfl⟩ := hq
    exact ⟨h₁, h₂⟩
  | routedRung s a r hok hP hRO hr hfl =>
    have hb : branch cfg a s = .f2 r := by
      rw [branch_route hP, brRoute, ite_eq_left hRO]; simp only [hr, ite_eq_right hfl]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | failureExit s a hok hP hRO =>
    have hb : branch cfg a s = .t12 := by rw [branch_route hP, brRoute, ite_eq_right hRO]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | eqbHandoffZero s a hok hP hZ hon hsus =>
    have hb : branch cfg a s = .z0 := by
      rw [branch_popt0 hP, brOpt, ite_eq_left (And.intro hZ (And.intro hon hsus))]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | rejectShrink s a hok hP hv hfl =>
    have hb : branch cfg a s = .x1 := by
      rw [branch_popt hP, brVerdict, ite_eq_left hv, ite_eq_right hfl]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | floorExitReject s a hok hP hv hfl hfe =>
    have hb : branch cfg a s = .t13 := by
      rw [branch_popt hP, brVerdict, ite_eq_left hv, ite_eq_left hfl, ite_eq_left hfe]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl
  | floorRestoration s a res hok hP hv hfl hfe hR =>
    obtain ⟨o₁, o₂, rfl, h₁, h₂⟩ := hR
    have hb : branch cfg a s = .x2 := by
      rw [branch_popt hP, brVerdict, ite_eq_left hv, ite_eq_left hfl, ite_eq_right hfe]
    refine complete_of (ra := ⟨o₁, o₂⟩) hok ?_ hb rfl
    intro q c hq
    simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
    obtain ⟨rfl, rfl⟩ := hq
    exact ⟨h₁, h₂⟩
  | restoreVerdict s a why res hok hP hv hwhy hR =>
    subst hwhy
    obtain ⟨o₁, o₂, rfl, h₁, h₂⟩ := hR
    have hb : branch cfg a s = .x3 := by
      rw [branch_popt hP, brVerdict, ite_eq_right (by rw [hv]; decide), ite_eq_left hv]
    refine complete_of (ra := ⟨o₁, o₂⟩) hok ?_ hb rfl
    intro q c hq
    simp only [restoReq, hb, Option.some.injEq, Prod.mk.injEq] at hq
    obtain ⟨rfl, rfl⟩ := hq
    exact ⟨h₁, h₂⟩
  | accept s a xC sfx hok hP hv hx hsfx =>
    subst hsfx
    obtain ⟨hnr, hns⟩ := not_reject_restore hv
    have hb : branch cfg a s = .acc xC := by
      rw [branch_popt hP, brVerdict, ite_eq_right hnr, ite_eq_right hns]; simp only [hx]
    exact complete_nr hok hb (by simp only [restoReq, hb]) rfl

/-- **`runMajor_cases` (the graph lemma, both directions).** `Major` is
exactly the graph of `runMajor` on admitted answers: `Major cfg O c s r` iff some answers
admitted by `AnsOk` and restoration answers admitted at the path's request give
`runMajor cfg a ra s = (c, r)`. MODEL statement: it proves that the cascade and the 26
constructors agree and that every model path ends in exactly one leaf (match-completeness of a
total function). It does NOT prove model↔code completeness; that, for normal returns
(exception unwinding is out of scope, `SqpDriver.lean` "Exclusions"), rests on the push-site
census (`Label.pushSite`) and the Linux conformance replay (worklist LBL-0). `hq : QP_14 O` was
dropped as unused (2026-12-18, bounds re-pin Part B: the sound direction reads BX-8). Tolerance gaps: FP-11, FP-9, FP-15; `FunnelStrategy`
only; production build only. -/
theorem runMajor_cases {c : Leaf} {r : Outcome σ} :
    Major cfg O c s r ↔
      ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) := by
  constructor
  · exact runMajor_complete
  · rintro ⟨a, ra, hok, hra, he⟩
    have h := runMajor_sound hok hra
    rw [he] at h
    exact h

end

end SqpDriver

end GlobalizationProofs
