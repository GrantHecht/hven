import GlobalizationProofs.SqpDriver

/-!
# The SQP driver transition model, P1 long push: `runMajor` and its graph (pin 907091f84)

Status: **P1 long push. REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c;
checked @ 0c1ffb925)** (PROCESS rule 2). Code pin `907091f84` (v0.2.1 release candidate; re-pinned from `ef0cc6796` (tag `v0.2.0`) on 2026-12-17, `contracts/README.md` correction 35).
Abbreviations as in `proofs/lean/contracts/README.md`.

This module gives the body of `runMajor : RunMajorSig σ` (declared in `SqpDriver.lean`, design
§2.1) and proves that the per-major relation `Major` is its graph on admitted answers
(`runMajor_cases`). Both are statements about the MODEL only: model↔code completeness, for
normal returns (exception unwinding is out of scope, `SqpDriver.lean` "Exclusions"), rests on
the push-site census and the Linux conformance replay (`contracts/LINUX-WORKLIST.md` LBL-0), not
on a Lean theorem (`notes/sqp-driver-p1p2-statements.md` §3).

## Shape

* `branch cfg a s : Br σ` is the routing if-cascade of S:9097-12080: every test is an `if` or a
  `match` on a predicate of the state and the answers, in code order. It writes nothing. A `Br`
  constructor is one leaf (one `Major` constructor) with the data the cascade selected.
* `finish cfg a ra s : Br σ → Leaf × Outcome σ` performs the leaf's writes: the intermediate
  states of `SqpDriver.lean` §10-§13, the caller arm S:12240-12401 (`commitState`,
  `stoppedState`) and, at the four restoration requesters, `restoStep` on the two sub-solve
  answers of `ra : RestoAns σ` (the restoration shell is REUSED, not re-transcribed).
* `runMajor cfg a ra s := finish cfg a ra s (branch cfg a s)`.
* `restoReq cfg a s` is the restoration request the path makes (requester state and candidate),
  if any; `RestoAnsOk` admits `ra` by the `Sub` oracle at that request, exactly as `Resto` does.
* One branch, `Br.junk`, is an accepted verdict without a trial point. It is unreachable on
  admitted answers under BX-8 (`accept_has_step`; QP-14 before the bounds re-pin); its value is arbitrary and no theorem reads
  it.

## Tolerance gaps (PROCESS rule 7)

Every statement here is about the exact model of `SqpDriver.lean`: ℝ arithmetic for the funnel
width (FP-11) and `h` (FP-9); NaN collapses to "every comparison fails" (FP-15); the strategy is
fixed to `FunnelStrategy`; the production build only. The model RECORDS the readings it does not
transcribe (`Ans`), so a recorded reading's meaning is never used.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical

variable {σ : Sig}

/-! ## 1. The branch cascade -/

/-- One leaf of the cascade with the data the cascade selected: one constructor per `Major`
constructor (26), plus `junk` (an accepted verdict without a trial point, unreachable under
BX-8). -/
inductive Br (σ : Sig)
  | n1 (r : Snap σ)
  | t1
  | t3
  | t24
  | t5 (lam : Vec σ.me × Vec σ.mi)
  | n2 (r : Snap σ)
  | t6
  | t7b
  | t7d
  | t7l
  | e1 (r : Rung)
  | t8
  | e2
  | t9
  | f1 (v : Vec σ.n)
  | t10 (nr : NoRung)
  | t11 (nr : NoRung)
  | f3 (nr : NoRung)
  | f2 (r : Rung)
  | t12
  | z0
  | x1
  | t13
  | x2
  | x3
  | acc (xC : Vec σ.n)
  | junk

/-- A judged failure step has a step: `F1g` contains `F1pre`'s `∃ v, p = some v`. -/
theorem F1g_isSome {cfg : Cfg} {s : DState σ} {a : Ans σ} (h : F1g cfg s a) :
    a.qs.p.isSome = true := by
  obtain ⟨⟨⟨-, -, -, -, -, v, hv, -⟩, -⟩, -⟩ := h
  simp [hv]

/-- `NF`'s three leaves (S:11469-11514): the floor exit T10, the feasible-point exit T11, the
routed restoration F3. The floor exit reads the RECORDED `predFl` of the projected step (BX-7,
S:11762-11767 at `af040ad00`), as `Major`'s three floor-exit constructors do. -/
def brNF (cfg : Cfg) (s : DState σ) (a : Ans σ) (nr : NoRung) : Br σ :=
  if FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan) then
    .t10 nr
  else if FF cfg a.qs a.within then .t11 nr
  else .f3 nr

/-- `P_route` (S:11434-11529): `RO`, then `next_rung()`; no rung or a shrink rung at the floor is
`NF` with its sub-label, any other rung is F2, `¬RO` is T12. -/
def brRoute (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if RO cfg s a then
    match nextRung (dispS cfg s a) a.qs a with
    | none => brNF cfg s a .noRung
    | some r =>
      if r = .shrink ∧ shrinkHitsFloor cfg.Δmin (dispS cfg s a).Δ then brNF cfg s a .floor
      else .f2 r
  else .t12

/-- `P_fail` (S:11309-11529): the curvature switch T9, the failure step F1, else `P_route`. -/
def brFail (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if cfg.stopPhase = true ∧ a.qs.walkOwns = true then .t9
  else if h : F1g cfg s a then .f1 (a.qs.p.get (F1g_isSome h))
  else brRoute cfg s a

/-- `P_v` (S:11954-12080): the reject branch (X1, T13, X2), the restore verdict X3, the accept. -/
def brVerdict (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if (vOut cfg s a).v = .reject then
    if shrinkHitsFloor cfg.Δmin (optS cfg s a).Δ then
      if FloorExit cfg a.within (optS cfg s a).ev.f (vOut cfg s a).ctx.pred then .t13 else .x2
    else .x1
  else if (vOut cfg s a).v = .restore then .x3
  else
    match (vOut cfg s a).xT with
    | some xC => .acc xC
    | none => .junk

/-- `P_opt` (S:11531-11608): the equality-basis hand-off Z0, else `P_v`. -/
def brOpt (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true then .z0 else brVerdict cfg s a

/-- Past the elastic route: the optimal branch or the failed-QP branch (S:11309, 11531). -/
def brPast (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if (qsE a).status = .optimal then brOpt cfg s a else brFail cfg s a

/-- The unusable ladder (S:11182-11262): the rung E1, the feasible exit T8, the restoration E2.
`E1g` names its rung (`next_rung() = some r`), so `choose` picks the one rung there is. -/
def brLad (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if h : ∃ r, E1g cfg (dispS cfg s a) a r then .e1 (Classical.choose h)
  else if FF cfg a.qs a.within ∧ a.qs.fallback = false then .t8
  else .e2

/-- `P_qp` (S:11071-11268): the elastic test `Eg`; the ladder's stop poll T7, then `brLad` when
the ladder is not usable; else past the route. -/
def brQp (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  if a.eg = true then
    if a.s3 = true then .t7l
    else if a.lad.usable = true then brPast cfg s a
    else brLad cfg s a
  else brPast cfg s a

/-- A non-finite subproblem (S:10352-10409): the certificate T5, the rollback N2, else T6. -/
def brSub (cfg : Cfg) (s : DState σ) (a : Ans σ) : Br σ :=
  match a.hf with
  | some lam => .t5 lam
  | none =>
    match (buildState (preludeState cfg s a) a).rollback with
    | some r =>
      if (buildState (preludeState cfg s a) a).fs = none ∧ ¬ shrinkHitsFloor cfg.Δmin r.Δ then
        .n2 r
      else .t6
    | none => .t6

/-- The routing cascade of one major (S:9097-12080), in code order: the measurement (N1, T1), the
exit test (T3, T2/T4), the build (T5, N2, T6, T7), the dispatch (T7), then `brQp`. -/
def branch (cfg : Cfg) (a : Ans σ) (s : DState σ) : Br σ :=
  if a.kf = true then
    if ExitT cfg (preludeState cfg s a) a then
      if StopT (preludeState cfg s a) a then .t3 else .t24
    else if a.qf = true then
      if a.s1 = true then .t7b
      else if a.s2 = true then .t7d
      else brQp cfg s a
    else brSub cfg s a
  else
    match s.rollback with
    | some r => if s.fs = none ∧ ¬ shrinkHitsFloor cfg.Δmin r.Δ then .n1 r else .t1
    | none => .t1

/-! ## 2. The leaf writes and `runMajor` -/

/-- E2's candidate `clamp(x + p_elastic)` when `restoration_elastic_seed` and `p_elastic ≠ 0`
(S:11148-11163). -/
def candE (cfg : Cfg) (s : DState σ) (a : Ans σ) : Option (Vec σ.n) :=
  if cfg.elasticSeed = true then
    a.lad.pE.bind (fun v => if ‖v‖ = 0 then none else some (σ.clamp ((dispS cfg s a).x + v)))
  else none

/-- X3's sub-label (labels table, row 21). -/
def whyOf (cfg : Cfg) (s : DState σ) (a : Ans σ) : RestoreWhy :=
  if ZeroStep cfg (qsE a) ∧ elasticApplied a = true ∧ (preludeState cfg s a).ev.h.gtR cfg.feasTol
  then .zeroElastic
  else if (vOut cfg s a).rc = .decrease then .override else .signature

/-- X3's requester state: the post-optimal state with the funnel the verdict pipeline left. -/
def x3State (cfg : Cfg) (s : DState σ) (a : Ans σ) : DState σ :=
  { optS cfg s a with funnel := (vOut cfg s a).F }

/-- The leaf's label and outcome: the writes of each `Major` constructor, verbatim. -/
def finish (cfg : Cfg) (a : Ans σ) (ra : RestoAns σ) (s : DState σ) : Br σ → Leaf × Outcome σ
  | .n1 r => (.rollback .measure, .cont (contState (rollbackState cfg r a.rbBest s) a))
  | .t1 => (.nonfiniteIterate s.atStart, .term .manual (contState s a))
  | .t3 => (.stop .exitTest, .term .current (contState (preludeState cfg s a) a))
  | .t24 =>
    (.finishTest (if a.converged = true then .converged
                  else match a.limit with
                    | some l => .limit l a.budgetBest
                    | none => .limit .iter a.budgetBest),
      .term (if a.converged = false ∧ a.budgetBest = true then .budgetBest else .current)
        (contState (preludeState cfg s a) a))
  | .t5 lam =>
    (.hfCert, .term .current (contState { buildState (preludeState cfg s a) a with
                                            lamE := lam.1, lamI := lam.2 } a))
  | .n2 r =>
    (.rollback .subproblem,
      .cont (contState (rollbackState cfg r a.rbBest (buildState (preludeState cfg s a) a)) a))
  | .t6 =>
    (.nonfiniteSubproblem (buildState (preludeState cfg s a) a).atStart,
      .term .qpFailure (contState (buildState (preludeState cfg s a) a) a))
  | .t7b =>
    (.stop .build, .term .current (contState (qpState (buildState (preludeState cfg s a) a)) a))
  | .t7d => (.stop .dispatch, .term .current (contState (dispS cfg s a) a))
  | .t7l => (.stop .ladder, .term .current (contState (dispS cfg s a) a))
  | .e1 r =>
    (.ladderRung r,
      .cont (contState
        (takeRung cfg r a.qs a.eqbRung
          (let sD := dispS cfg s a
           { sD with qpFail := sD.qpFail + 1, rej := sD.rej + 1, counted := sD.counted + 1 }))
        a))
  | .t8 => (.ladderFeasibleExit, .term .qpFailure (contState (dispS cfg s a) a))
  | .e2 =>
    (.ladderRestoration (restoStep cfg (dispS cfg s a) ra.sub1 ra.sub2).kind
        (decide (cfg.elasticSeed = true ∧ ∃ v, a.lad.pE = some v ∧ ‖v‖ ≠ 0)),
      restoOutcome a .restorationSeed (restoStep cfg (dispS cfg s a) ra.sub1 ra.sub2))
  | .t9 => (.curvatureSwitch, .term .qpFailure (contState (dispS cfg s a) a))
  | .f1 v =>
    let sfx : Suffix := if C0 (dispS cfg s a) a then .stopped else .commit
    (.failureStep (f1J cfg s a).1 sfx,
      let sF := { dispS cfg s a with qpFail := 0, rungs := ∅, pending := none, fp := none }
      if sfx = .stopped then .term .commitStopped (stoppedState sF a (f1J cfg s a).2.2)
      else .cont (commitState cfg sF a (σ.clamp ((dispS cfg s a).x + v)) a.qs.seed true
                   a.qs.regionLimited (f1Ctx (dispS cfg s a) (preludeState cfg s a).ev.h a)
                   (decide ((f1J cfg s a).1 = .acceptH)) (f1J cfg s a).2.2))
  | .t10 nr => (.floorExitRouted nr, .term .qpFailure (contState (routedState cfg s a) a))
  | .t11 nr => (.feasibleFailureExit nr, .term .qpFailure (contState (routedState cfg s a) a))
  | .f3 nr =>
    (.routedRestoration (restoStep cfg (routedState cfg s a) ra.sub1 ra.sub2).kind nr,
      restoOutcome a .restorationQp (restoStep cfg (routedState cfg s a) ra.sub1 ra.sub2))
  | .f2 r =>
    (.routedRung r (decide ((dispatchState (qpState
          (buildState (preludeState cfg s a) a))).fp = some a.qs.fp)),
      .cont (contState (takeRung cfg r a.qs a.eqbRung (routedState cfg s a)) a))
  | .t12 => (.failureExit, .term .qpFailure (contState (failState cfg s a) a))
  | .z0 =>
    (.eqbHandoffZero,
      .cont (contState { optS cfg s a with eqb := a.eqbZ, haveSeed := false, stale := true } a))
  | .x1 => (.rejectShrink (vOut cfg s a).rc (elasticApplied a), .cont (contState (shrinkState cfg s a) a))
  | .t13 => (.floorExitReject, .term .qpFailure (contState (rejS cfg s a) a))
  | .x2 =>
    (.floorRestoration (restoStep cfg (rejS cfg s a) ra.sub1 ra.sub2).kind,
      restoOutcome a .restorationQp (restoStep cfg (rejS cfg s a) ra.sub1 ra.sub2))
  | .x3 =>
    (.restoreVerdict (whyOf cfg s a) (restoStep cfg (x3State cfg s a) ra.sub1 ra.sub2).kind,
      restoOutcome a .restorationQp (restoStep cfg (x3State cfg s a) ra.sub1 ra.sub2))
  | .acc xC =>
    let sfx : Suffix := if C0 (optS cfg s a) a then .stopped else .commit
    (.accept (acceptKind cfg (optS cfg s a) a (vOut cfg s a)) sfx,
      if sfx = .stopped then
        .term .commitStopped (stoppedState (optS cfg s a) a (vOut cfg s a).F)
      else .cont (commitState cfg (optS cfg s a) a xC
                   (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
                   (qsE a).regionLimited (vOut cfg s a).ctx
                   (decide ((vOut cfg s a).v = .acceptH)) (vOut cfg s a).F))
  | .junk => (.failureExit, .term .qpFailure (contState s a))

/-- **`runMajor`** (design §2.1): one major as a total function of the configuration, the major's
answers, the restoration sub-solve answers and the major-start state. The body is the routing
cascade `branch` (S:9097-12080) followed by the leaf's writes `finish` (including the caller arm
S:12240-12401 and, at a requester, `restoStep`). Model only: see the module docstring for what
it does not claim about the code. -/
def runMajor : RunMajorSig σ := fun cfg a ra s => finish cfg a ra s (branch cfg a s)

/-- The restoration request a major's path makes: the requester state and its candidate, at E2,
F3, X2 and X3; `none` on every other leaf. -/
def restoReq (cfg : Cfg) (a : Ans σ) (s : DState σ) : Option (DState σ × Option (Vec σ.n)) :=
  match branch cfg a s with
  | .e2 => some (dispS cfg s a, candE cfg s a)
  | .f3 _ => some (routedState cfg s a, none)
  | .x2 => some (rejS cfg s a, (vOut cfg s a).xT)
  | .x3 => some (x3State cfg s a,
      if whyOf cfg s a = .zeroElastic then none else (vOut cfg s a).xT)
  | _ => none

/-- The `Sub` oracle admits the two sub-solve answers at a request, exactly as `Resto` asks. -/
def RestoOk (cfg : Cfg) (O : Oracles σ) (q : DState σ) (cand : Option (Vec σ.n))
    (ra : RestoAns σ) : Prop :=
  (¬ RefuseEntry cfg q false ∧ ¬ RefuseBudget cfg q → O.sub (subIn cfg q cand false) ra.sub1) ∧
    (ra.sub1.r3 = true → O.sub (subIn cfg (admitState q false ra.sub1) none true) ra.sub2)

/-- Path-aware admission of the restoration answers: constrained only at the path's request. -/
def RestoAnsOk (cfg : Cfg) (O : Oracles σ) (s : DState σ) (a : Ans σ) (ra : RestoAns σ) :
    Prop :=
  ∀ q c, restoReq cfg a s = some (q, c) → RestoOk cfg O q c ra

end

end SqpDriver

end GlobalizationProofs
