import GlobalizationProofs.SqpDriverP5

/-!
# The SQP driver transition model, P5'c: the zero-step dichotomy (pin 907091f84)

Status: **P5'c. PROVED 2026-12-18; REVIEWED 2026-12-18** (PROCESS rule 2). Statements D1-D4 of
`proofs/lean/notes/sqp-driver-p3p5-statements.md` §2.12 (P5'c of §3.10), with the dated
corrections below (recorded in §3.13). Code pin `907091f84`; scope: both experimental radius keys
off; **caller step limit off** (`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152).

## What is proved

* `zero_step_leaf` (D1): where the zero-step test fires on a `P_opt` major (S:11590-11592), the
  leaf is `EQB_HANDOFF_ZERO` (S:11602-11608), `RESTORE_VERDICT/ZERO_ELASTIC` (S:11614-11618), or
  `ACCEPT/ZERO` (S:11616-11617, S:11664-11668), with their writes. Helpers: `branch_opt`,
  `vOut_zeroStep`.
* `finish_of_converged` (D2): the terminal test reads the RECORDED `converged`.
* `plain_commit_step_floor` (D3) with its core `plain_commit_step_floor_core` and
  `plain_commit_step`: an f- or h-type commit moves by at least `min(Δmin, qpFeasTol)`.
* `sr2_zero_dichotomy` (D4): on the budget-lifted run in the regime minus Rg-Z, a zero-step leaf
  on the tail, or every plain tail commit moves by that floor and `h → 0` along the erased run.
* **Non-convergence** (2026-12-18): `optS_x_eq` (at a measured major with no B2 answer, started,
  no revert, the post-optimal point is the major-start point), `plain_commit_move` (so a plain
  commit moves the iterate itself by the floor), `lifted_run_facts` (on the lifted run: `HNN`,
  started from index 1, at most one watchdog revert), `zero_dichotomy_not_converge` (in the regime
  minus Rg-Z with `HonestRL` on the tail, at `0 < qpFeasTol`, if plain commits recur the iterates
  do not converge), `regime5_plain_recur` (in `Regime5`, plain commits recur) and
  `regime5_not_converge` (so a run in `Regime5` with `HonestRL` on its tail does not converge at
  `0 < qpFeasTol`). Both non-convergence theorems also carry, in the Part B tree of the bounds
  re-pin, the interim [Hyp] `PlainProj` on the tail's plain commits (Part C replaces it by QP-17).

**The readings.** `HonestRL` (the floor reading of `region_limited`) and the residual
readings at an `ACCEPT/ZERO·COMMIT` (what the next major's convergence test sees) are
**[I], pending `P4-ZS-READ`**. D2 says only that the leaf follows the recorded `converged`.
Observed by code reading, [I], pending `P4-ZS-READ`, and registered as a solver item: after a zero
step that does not pass the convergence test, the driver keeps committing in place until a limit
leaf (`FINISH_TEST/LIMIT`), a zero step that neither terminates nor makes progress.

## Correction of 2026-12-17 (approved; SUPERSEDED by the correction of 2026-12-18)

D3 and D4 gained `hΔinit : cfg.Δinit < ⊤`. Counterexample to the first form: `Cfg.Valid` admits
`Δinit = ⊤` (no trust region); `Init` then gives `Δ = ⊤` on a reachable state, and `Δ` stays `⊤`
until the first shrink (`grow ⊤ = ⊤`, even under D4's `Δmax < ⊤`). The first `HonestRL` read only
a finite radius, so it held vacuously there, and a region-limited commit with `0 < ‖v‖ < min(Δmin,
qpFeasTol)` violated the floor. `trust_region_initial = 1.0` is the shipped default
(`include/hven/sqp/sqp_options.h:687`); the validation `r_gt(0.0, false)`
(`include/hven/detail/sqp/sqp_options_fields.h:514`) admits `+inf` ("+inf is legal and means no
trust region", `include/hven/detail/sqp/sqp_solver_impl.h:1134-1135`).

## Correction of 2026-12-18 (review rider; supersedes the correction of 2026-12-17)

`HonestRL` is weakened to what D3 reads, and `hΔinit` is dropped from D3 and D4.
* `HonestRL`. Old: `regionLimited → ∀ v, p = some v → ∀ r : ℝ, Δ_opt = r → r ≤ ‖v‖`. New:
  `regionLimited → ∀ v, p = some v → min(Δmin, qpFeasTol) ≤ ‖v‖`. Reason: the old reading is
  refutable on the engines while the floor holds. The IPQP window is centred at `clamp(0, lo, up)`
  (`src/qp/ipqp/ipqp_engine.cpp:465-468`; the SSN tier is handed the same centre, S:12855-12859)
  and the walk's at the clamped warm seed (`src/qp/walk/walk_engine.cpp:779-780`, `start_center`
  `:4347-4362`), so a pin can sit at `lo + Δ`, or anywhere a seed puts the centre; and SSN and
  IPQP flag a trust-region row active with a positive slack (SSN: `λ > slack`,
  `src/qp/ssn/ssn_engine.cpp:1366-1380`; IPQP: `slack < κ·dual ∧ dual > μ`,
  `ipqp_engine.cpp:3086-3089, 3135-3138`), so a flagged step's inf-norm can sit a slack below `Δ`.
  The new reading reads no radius: it is the trace check
  `region_limited → ‖p‖∞ ≥ min(trust_region_min, qp.feasibility_tol)`. It does not follow from the
  code either (a seed-centred pin can sit near `0`); it is the weaker reading, D3's own, and stays
  [I], pending `P4-ZS-READ`.
* `hΔinit` is dropped from D3 and D4, and `hΔ : RadOK cfg s.Δ` from `plain_commit_step_floor_core`.
  The counterexample above is excluded by the new `HonestRL` itself. At `Δ = +inf` the code builds
  no window when `qp.trust_region_radius = +inf` (its default,
  `include/hven/detail/qp/qp_options_fields.h:89`): an override of `+inf` resolves to the QP option
  (`ipqp_engine.cpp:579-583`), a non-finite radius builds no window (`ipqp_engine.cpp:451-454,
  467-468`; `walk_engine.cpp:759, 768-780`; `ssn_engine.cpp:1123-1140`), so `tr_active` is all
  false, `region_limited` is false (S:11291-11292), and `HonestRL` holds vacuously. With a finite
  `qp.trust_region_radius` and `Δ = +inf` the pins sit at the QP option's radius, and `HonestRL` is
  the trace check. So the legal configuration `trust_region_initial = +inf` is back in scope.

## Bounds re-pin, Part B (2026-12-18; `proofs/lean/notes/sqp-bounds-repin-statements.md` §B.4)

At `af040ad00` the main trial is `xTrialB` (the clamp of `x + v`, or `x` on a zeroing; the
RECORDED bit `Ans.zeroed`). `vOut_zeroStep`, `plain_commit_step` and `zero_step_leaf` (its interim
Part B form) state the commit point as `xTrialB`; `HonestRL` reads the projected step `stepP`. A
plain commit with `zeroed = true`, or one whose projection shrank a raw step above the zero-step
tolerance to one at or below it, moves by less than the floor, and the pin's raw `ZeroStep`
excludes neither; so D3 (`plain_commit_step_floor_core`, `plain_commit_step_floor`), its consumer
`plain_commit_move` and D4's family (`sr2_zero_dichotomy`, `zero_dichotomy_not_converge`,
`regime5_not_converge`) carry the INTERIM [Hyp] `PlainProj` in the Part B tree; Part C replaces it
by QP-17. `hq : QP_14 O` is dropped as unused from D4's family and `regime5_plain_recur`
(2026-12-18).

## Not covered

* The caller step limit (a later model extension): with it on, `release_step_limit_pins`
  (S:7128-7146) folds the step-limit pins into `tr_active`, so `region_limited` can be true with
  the step at the column-scaled limit (S:7148-7160), below the radius. Covering it needs a `Cfg`
  step-limit field and the column-factor scaling.

## Tolerance gaps (PROCESS rule 7)

The zero-step test reads `‖p‖∞ ≤ qpFeasTol·max(1, ‖p‖∞)` exactly (FP-7; the code's
`lpNorm<Infinity>` is faithful on `optimal` only under QP-15); `converged` is recorded, not
computed; ℝ radius (FP-1); `FunnelStrategy` only; production build only. D4 is about the
IDEALIZED budget-lifted run (`UMajorRef`): no shipped solve is an infinite run.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Filter Topology Classical

variable {σ : Sig}

/-- The three leaves a zero-step test that fires on a `P_opt` major can end in (S:11590-11668). -/
def ZeroLeaf : Leaf → Prop
  | .eqbHandoffZero => True
  | .restoreVerdict .zeroElastic _ => True
  | .accept .zero _ => True
  | _ => False

/-- `RegimeU` minus Rg-Z: no bound-projection answer on a measured major, no commit with the
full-step mode armed. -/
def RegimeNZ (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  ¬ (a.kf = true ∧ a.b2.isSome = true) ∧ ¬ ExcAt cfg c s a .fullStep

/-- The honest `regionLimited` reading (S:11285-11292), as D3 reads it (corrected 2026-12-18): a
step flagged region-limited has inf-norm at least `min(Δmin, qpFeasTol)`. The reading reads no
radius: the engines centre the window at `clamp(0, lo, up)` or at a clamped warm seed, and flag a
trust-region row active with a positive slack (the 2026-12-18 correction in the module header), so
the earlier form "the inf-norm is at least the radius" is not what the code gives. At `Δ = +inf`
with the default `qp.trust_region_radius = +inf` no window is built and the reading is vacuous.
Scope: caller step limit off (`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152), so
`release_step_limit_pins` (S:7128-7146) folds no pin into `tr_active`. The state argument is kept
for the call sites; the reading does not read it. [I], pending `P4-ZS-READ`. CHANGED at the
bounds re-pin, Part B (2026-12-18): the committed displacement is the PROJECTED step, so the
reading is on `stepP` of the post-dispatch point (it now reads the state). For the walk from an
in-box `x` the projection never clamps a trust-region-pinned coordinate (pinned at the window
bound, strictly inside the variable box, `src/qp/walk/walk_engine.cpp:4237-4239`), so `stepP = v`
there; SSN and IPQP stay [I], pending `P4-ZS-READ`, which reads the projected `row.step_norm`
(S:11877 at `af040ad00`). -/
def HonestRL (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  (qsV cfg s a).regionLimited = true → ∀ v, (qsV cfg s a).p = some v →
    min cfg.Δmin cfg.qpFeasTol ≤ ‖stepP σ (dispS cfg s a).x v‖

/-- **INTERIM [Hyp] of the Part B landing only** (bounds re-pin, 2026-12-18; §B.4): at a plain
commit the main trial was not zeroed, and a projection that changed the step left it above the
zero-step tolerance. Not a code fact and not a contract row; Part C discharges it from QP-17 and
its restated `ZeroStep` (`plainProj_of_qp17`) and removes it from every statement. -/
def PlainProj (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.zeroed = false ∧ ∀ v, (qsV cfg s a).p = some v → (qsV cfg s a).regionLimited = false →
    Chg σ (dispS cfg s a).x v →
      cfg.qpFeasTol * max 1 ‖stepP σ (dispS cfg s a).x v‖ < ‖stepP σ (dispS cfg s a).x v‖

section One

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- On the optimal branch the cascade reaches `brOpt` (S:8965-11380). MODEL statement. -/
theorem branch_opt (hP : Popt0 cfg s a) : branch cfg a s = brOpt cfg s a := by
  obtain ⟨⟨⟨hkf, hT⟩, hqf, hs1, hs2⟩, hE, hst⟩ := hP
  unfold branch
  simp only [hkf, hT, hqf, hs1, hs2, ↓reduceIte, Bool.false_eq_true]
  unfold brQp
  rcases hE with he | ⟨hs3, hu⟩
  · simp only [he, Bool.false_eq_true, ↓reduceIte]
    unfold brPast; rw [ite_eq_left hst]
  · cases heg : a.eg
    · simp only [Bool.false_eq_true, ↓reduceIte]
      unfold brPast; rw [ite_eq_left hst]
    · simp only [hs3, hu, Bool.false_eq_true, ↓reduceIte]
      unfold brPast; rw [ite_eq_left hst]

/-- The verdict pipeline when the zero-step test fires. CHANGED at the bounds re-pin, Part B
(2026-12-18; review B4): the trial point is `xTrialB`; `hZ` is the pin's `ZeroStep`. -/
theorem vOut_zeroStep (hZ : ZeroStep cfg (qsE a)) :
    (vOut cfg s a).v = (if elasticApplied a = true ∧ (preludeState cfg s a).ev.h.gtR cfg.feasTol
      then .restore else .acceptF) ∧
    (vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x) ∧
    (vOut cfg s a).socApplied = false ∧ (vOut cfg s a).srAdmitted = false := by
  set s₁ := preludeState cfg s a
  set sO := optS cfg s a
  have hf : (firstV cfg s₁ sO a).1 = if elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol
      then .restore else .acceptF := by
    unfold firstV
    by_cases hE : elasticApplied a = true ∧ s₁.ev.h.gtR cfg.feasTol
    · rw [ite_eq_left ⟨hZ, hE⟩, ite_eq_left hE]
    · rw [ite_eq_right (fun h => hE h.2), ite_eq_left hZ, ite_eq_right hE]
  have hnr : (firstV cfg s₁ sO a).1 ≠ .reject := by rw [hf]; split_ifs <;> decide
  have hv1 : v1 cfg s₁ sO a = (firstV cfg s₁ sO a).1 := by
    unfold v1; dsimp only; rw [ite_eq_right (fun h => hnr h.1)]
  have hsocA : ¬ socAppP cfg s₁ sO a := fun h => hnr (by rw [← hv1]; exact h.1.1.1)
  have hv2 : v2Of cfg s₁ sO a = v1 cfg s₁ sO a := ite_eq_right hsocA
  have hsrA : ¬ srAdmP cfg s₁ sO a := fun h => hnr (by rw [← hv1, ← hv2]; exact h.1.1.1)
  refine ⟨?_, ?_, ?_, ?_⟩
  · show (verdictPipe cfg s₁ sO a).v = _
    rw [pipe_v, ite_eq_right hsrA, hv2, hv1, hf]
  · show (if srAdmP cfg s₁ sO a then some a.srX else if socAppP cfg s₁ sO a then
        a.socA.p.map (fun v => σ.clamp (sO.x + v)) else (qsE a).p.map (xTrialB σ a.zeroed sO.x)) = _
    rw [ite_eq_right hsrA, ite_eq_right hsocA]
  · show decide (socAppP cfg s₁ sO a) = false
    exact decide_eq_false hsocA
  · show decide (srAdmP cfg s₁ sO a) = false
    exact decide_eq_false hsrA

/-- (D1) **One major**: where the zero-step test fires on a `P_opt` major, the leaf is the
hand-off, the zero-elastic restoration, or the unjudged zero-step accept, with their writes.
INTERIM Part B form (bounds re-pin, 2026-12-18): the zero-step accept commits the main trial point
`xTrialB` (Part C restates it with `zeroPt` and QP-17). -/
theorem zero_step_leaf {c : Leaf} {r : Outcome σ} (h : MajorAns cfg O c s r a)
    (hP : Popt0 cfg s a) (hZ : ZeroStep cfg (qsE a)) :
    (c = .eqbHandoffZero ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
        ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x ∧ s'.Δ = (optS cfg s a).Δ) ∨
      (∃ o, c = .restoreVerdict .zeroElastic o ∧ elasticApplied a = true ∧
        (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∨
      (∃ v sfx, (qsE a).p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖ ∧ c = .accept .zero sfx ∧
        (sfx = .commit → ∃ s', r = .cont s' ∧ s'.x = xTrialB σ a.zeroed (optS cfg s a).x v ∧
          s'.Δ = (optS cfg s a).Δ ∧ s'.lamE = a.lamC.1 ∧ s'.lamI = a.lamC.2)) := by
  obtain ⟨ra, -, -, hrun⟩ := h
  unfold runMajor at hrun
  rw [branch_opt hP] at hrun
  unfold brOpt at hrun
  obtain ⟨hv, hx, hsoc, hsr⟩ := vOut_zeroStep (cfg := cfg) (s := s) hZ
  have hZ' := hZ
  obtain ⟨hRL, v, hpv, hvn⟩ := hZ'
  split_ifs at hrun with hz0
  · simp only [finish, Prod.mk.injEq] at hrun
    obtain ⟨rfl, rfl⟩ := hrun
    exact Or.inl ⟨rfl, hz0.2.1, hz0.2.2, _, rfl, rfl, rfl⟩
  · unfold brVerdict at hrun
    by_cases hE : elasticApplied a = true ∧ (preludeState cfg s a).ev.h.gtR cfg.feasTol
    · rw [ite_eq_left hE] at hv
      simp only [hv, reduceCtorEq, ↓reduceIte, finish, Prod.mk.injEq] at hrun
      obtain ⟨rfl, -⟩ := hrun
      have hw : whyOf cfg s a = .zeroElastic := by
        unfold whyOf; rw [ite_eq_left ⟨hZ, hE⟩]
      exact Or.inr (Or.inl ⟨_, by rw [hw], hE.1, hE.2⟩)
    · rw [ite_eq_right hE] at hv
      rw [hpv] at hx
      have hk : acceptKind cfg (optS cfg s a) a (vOut cfg s a) = .zero := by
        unfold acceptKind; rw [hsoc, hsr]; simp only [Bool.false_eq_true, ↓reduceIte, hZ]
      simp only [hv, reduceCtorEq, ↓reduceIte, hx, Option.map_some, finish, hk,
        Prod.mk.injEq] at hrun
      obtain ⟨rfl, rfl⟩ := hrun
      refine Or.inr (Or.inr ⟨v, _, hpv, hvn, rfl, fun hsfx => ?_⟩)
      have hC : ¬ C0 (optS cfg s a) a := fun hC => by rw [ite_eq_left hC] at hsfx; cases hsfx
      rw [ite_eq_right hC]
      simp only [reduceCtorEq, ↓reduceIte]
      refine ⟨_, rfl, rfl, ?_, rfl, rfl⟩
      simp only [commitState]
      rw [ite_eq_right]
      rintro ⟨-, hb, -⟩
      rw [hRL] at hb; cases hb

/-- (D2) **The terminal test reads the RECORDED `converged`**: on a measured major with
`converged = true`, the leaf is `FINISH_TEST/CONVERGED` at the current point (S:10017-10020,
S:10171-10233). -/
theorem finish_of_converged {c : Leaf} {r : Outcome σ} (h : MajorAns cfg O c s r a)
    (hkf : a.kf = true) (hc : a.converged = true) :
    c = .finishTest .converged ∧ r = .term .current (contState (preludeState cfg s a) a) := by
  obtain ⟨ra, -, -, hrun⟩ := h
  have hT : ExitT cfg (preludeState cfg s a) a := Or.inl hc
  have hS : ¬ StopT (preludeState cfg s a) a := fun h' => by
    have e := h'.1; rw [hc] at e; cases e
  unfold runMajor branch at hrun
  simp only [hkf, ↓reduceIte, hT, hS, finish, hc, Prod.mk.injEq] at hrun
  obtain ⟨rfl, rfl⟩ := hrun
  exact ⟨rfl, by simp⟩

/-- The step of a plain commit: an f- or h-type `ACCEPT·COMMIT` commits the main trial point of
the routed QP step, which is not a zero step. CHANGED at the bounds re-pin, Part B (2026-12-18;
review B4): the commit point is `xTrialB` (the clamp, or `x` on a zeroing). -/
theorem plain_commit_step {k : AcceptKind} {s' : DState σ}
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h) :
    ∃ v, (qsV cfg s a).p = some v ∧ s'.x = xTrialB σ a.zeroed (optS cfg s a).x v ∧
      ¬ ZeroStep cfg (qsE a) := by
  obtain ⟨ra, -, -, hrun⟩ := h
  obtain ⟨-, -, -, hkk, xC, hx, rfl⟩ := acc_shape hrun
  have hsoc : (vOut cfg s a).socApplied = false := by
    cases hc : (vOut cfg s a).socApplied
    · rfl
    · unfold acceptKind at hkk; rw [hc] at hkk; rcases hk with rfl | rfl <;> cases hkk
  have hsr : (vOut cfg s a).srAdmitted = false := by
    cases hc : (vOut cfg s a).srAdmitted
    · rfl
    · unfold acceptKind at hkk; rw [hsoc, hc] at hkk
      rcases hk with rfl | rfl <;> simp at hkk
  have hZ : ¬ ZeroStep cfg (qsE a) := by
    intro hZ
    unfold acceptKind at hkk; rw [hsoc, hsr] at hkk
    simp only [Bool.false_eq_true, ↓reduceIte, hZ] at hkk
    rcases hk with rfl | rfl <;> cases hkk
  have hsocP : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := by
    intro hP; have e : (vOut cfg s a).socApplied = decide (socAppP cfg (preludeState cfg s a)
      (optS cfg s a) a) := rfl
    rw [e, decide_eq_false_iff_not] at hsoc; exact hsoc hP
  have hsrP : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := by
    intro hP; have e : (vOut cfg s a).srAdmitted = decide (srAdmP cfg (preludeState cfg s a)
      (optS cfg s a) a) := rfl
    rw [e, decide_eq_false_iff_not] at hsr; exact hsr hP
  have hxT : (vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x) := by
    show (if srAdmP cfg (preludeState cfg s a) (optS cfg s a) a then some a.srX
      else if socAppP cfg (preludeState cfg s a) (optS cfg s a) a then
        a.socA.p.map (fun v => σ.clamp ((optS cfg s a).x + v))
      else (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x)) = _
    rw [ite_eq_right hsrP, ite_eq_right hsocP]
  rw [hxT] at hx
  rcases hp : (qsE a).p with _ | v
  · rw [hp] at hx; cases hx
  · rw [hp] at hx
    simp only [Option.map_some, Option.some.injEq] at hx
    exact ⟨v, hp, by simp only [commitState]; rw [hx], hZ⟩

/-- (D3, core) The step floor at a plain commit (corrected 2026-12-18: no radius hypothesis; the
reading `HonestRL` gives the region-limited case). In the Part B tree of the bounds re-pin
(2026-12-18) it carries the INTERIM [Hyp] `PlainProj` (undischarged until Part C replaces it by
QP-17): the commit point is `xTrialB`, and a zeroed or projection-shrunk plain commit would move by
less than the floor. -/
theorem plain_commit_step_floor_core {k : AcceptKind} {s' : DState σ}
    (hqf : cfg.qpFeasTol < 1)
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
    (hon : HonestRL cfg s a) (hpp : PlainProj cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖ := by
  obtain ⟨v, hpv, hx, hZ⟩ := plain_commit_step h hk
  have hstep : s'.x - (optS cfg s a).x = stepP σ (dispS cfg s a).x v := by
    rw [hx]
    simp only [xTrialB, hpp.1, Bool.false_eq_true, ↓reduceIte]
    rfl
  have hfl : ∀ w : Vec σ.n, cfg.qpFeasTol * max 1 ‖w‖ < ‖w‖ → min cfg.Δmin cfg.qpFeasTol ≤ ‖w‖ :=
    fun w hn => by
      refine le_trans (min_le_right _ _) ?_
      rcases le_or_gt ‖w‖ 1 with h1 | h1
      · rw [max_eq_left h1] at hn; linarith
      · linarith
  rw [hstep]
  cases hRL : (qsE a).regionLimited
  · -- not region-limited: the projection changed the step (`PlainProj`), or it did not and the
    -- zero-step test failed on the norm
    by_cases hc : Chg σ (dispS cfg s a).x v
    · exact hfl _ (hpp.2 v hpv hRL hc)
    · rw [stepP_of_not_chg hc]
      refine hfl v ?_
      by_contra hle; push Not at hle; exact hZ ⟨hRL, v, hpv, hle⟩
  · -- region-limited: the reading
    exact hon hRL v hpv

end One

/-- (D3) **The step floor at a plain commit**: an f- or h-type commit moves the post-optimal point
by the QP's step, and with an honest `regionLimited` that step is at least `min(Δmin, qpFeasTol)`
(`1e-10` at the shipped defaults). Scope: caller step limit off (`caller_step_limit ≤ 0`;
`limit_subproblem_step`, S:7148-7152). Correction of 2026-12-18 (supersedes that of 2026-12-17):
`hΔinit` is dropped; `HonestRL` reads the floor and no radius, so the legal option value
`trust_region_initial = +inf` (`sqp_options_fields.h:514`) is in scope. Dropped 2026-12-18
(a statement carries only what it needs): the validity, the initial state and the reachability
(`hv`, `h0`, `hreach`), which no step of the proof reads. Its region-limited case is exactly the
`HonestRL` assumption, so only the not-region-limited case is derived (from the failed zero-step
test). MODEL statement; `HonestRL` is [I], pending `P4-ZS-READ`. In the Part B tree of the bounds re-pin
(2026-12-18) it carries the INTERIM [Hyp] `PlainProj` (undischarged until Part C replaces it by
QP-17), and "the QP's step" is the projected step `stepP`. -/
theorem plain_commit_step_floor {cfg : Cfg} {O : Oracles σ} {s s' : DState σ} {a : Ans σ}
    {k : AcceptKind} (hqf : cfg.qpFeasTol < 1)
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
    (hon : HonestRL cfg s a) (hpp : PlainProj cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖ :=
  plain_commit_step_floor_core hqf h hk hon hpp

/-- (D4) **The convergent-tail dichotomy** on the budget-lifted run in the regime minus Rg-Z:
either a tail major ends in a zero-step leaf (D1; then, at the next measured major, D2 reads the
recorded `converged`), or no tail major does, every plain tail commit moves by at least
`min(Δmin, qpFeasTol)`, and `h → 0` along the erased run. Non-convergence is NOT a conclusion
here: the floor is relative to the post-optimal point, and `RegimeNZ` admits runs whose tail
commits are not plain (SOC, slack-reset and failure-step commits, resumes). It is PROVED where
plain commits recur (`zero_dichotomy_not_converge`: at `0 < qpFeasTol` the iterates do not
converge), and they recur in `Regime5` (`regime5_plain_recur`, `regime5_not_converge`). The
zero-step leaves' terminal readings are [I], pending `P4-ZS-READ`. Scope: caller step limit off
(`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152). Correction of 2026-12-18
(supersedes that of 2026-12-17): `hΔinit` is dropped, as in D3. CONDITIONAL SCHEMA on P4's
hypotheses (`sr2_h_tendsto`) and `HonestRL`. The run is the IDEALIZED budget-lifted run
(`UMajorRef`): every major may carry its own iteration budget, and no shipped solve is an infinite
run. In the Part B tree of the bounds re-pin (2026-12-18) it carries the INTERIM [Hyp] `PlainProj`
on the tail's plain commits (Part C replaces it by QP-17 along the run); `hq : QP_14 O` dropped as
unused. -/
theorem sr2_zero_dichotomy {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (hPK : PK P cfg.K) (hσA : 0 < cfg.K.σA)
    (hr : RS_22 O) (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeNZ cfg (leaf k) (seq k) (ans k))
    (hon : ∀ k, K₀ ≤ k → HonestRL cfg (seq k) (ans k))
    (hpp : ∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
      PlainProj cfg (seq k) (ans k)) (hqf : cfg.qpFeasTol < 1)
    (hL1 : ∃ L, ∀ k, L ≤ (measV (seq k).ev).φ) :
    (∃ k, K₀ ≤ k ∧ ZeroLeaf (leaf k)) ∨
      ((∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
          min cfg.Δmin cfg.qpFeasTol ≤ ‖(seq (k + 1)).x - (optS cfg (seq k) (ans k)).x‖) ∧
        ∃ ι : ℕ → ℕ, StrictMono ι ∧
          Tendsto (fun j => (measV (seq (ι j)).ev).θ) atTop (𝓝 0)) := by
  by_cases hz : ∃ k, K₀ ≤ k ∧ ZeroLeaf (leaf k)
  · exact Or.inl hz
  right
  push Not at hz
  have hregU : ∀ k, K₀ ≤ k → RegimeU cfg (leaf k) (seq k) (ans k) := fun k hk =>
    ⟨(hreg k hk).1, fun he => hz k hk (by
      have e : leaf k = .accept .zero .commit := he
      rw [e]; trivial), (hreg k hk).2⟩
  refine ⟨fun k hk hc => ?_, sr2_h_tendsto hv hΔmax hPK hσA hr on h0 hnn0 hrun heqb hregU hL1⟩
  choose Mb hMb using hrun
  have hMA := (hMb k).1
  rcases hc with hc | hc
  · have hp := hpp k hk (Or.inl hc)
    rw [hc] at hMA
    exact plain_commit_step_floor_core (cfg := { cfg with maxIter := Mb k }) hqf hMA
      (Or.inl rfl) (hon k hk) hp
  · have hp := hpp k hk (Or.inr hc)
    rw [hc] at hMA
    exact plain_commit_step_floor_core (cfg := { cfg with maxIter := Mb k }) hqf hMA
      (Or.inr rfl) (hon k hk) hp

/-! ## Non-convergence (review rider of 2026-12-18) -/

/-- At a measured major with no B2 answer, from a started state with no watchdog revert, the
post-optimal point is the major-start point: the prelude keeps the projection (`prelude_proj`),
the dispatch moves no `x` without a B2 answer (`disp_clean`), and `optState` writes no `x`. MODEL
statement under `PK` and `HNN`. -/
theorem optS_x_eq {P : FunnelParams} {cfg : Cfg} {s : DState σ} {a : Ans σ} (hPK : PK P cfg.K)
    (hs : HNN s) (hkf : a.kf = true) (hb : a.b2 = none) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) : (optS cfg s a).x = s.x := by
  have hpp := (prelude_proj hPK hs hkf).1 hst hW
  have hx : (preludeState cfg s a).x = s.x := congrArg (fun t => t.x.1) hpp
  show (dispS cfg s a).x = s.x
  rw [(disp_clean (cfg := cfg) (s := s) hb).1, hx]

/-- **The move at a plain commit** (D3 read at the major-start point): from a started state with
no watchdog revert and no B2 answer, an f- or h-type commit moves the iterate itself by at least
`min(Δmin, qpFeasTol)`. MODEL statement; `HonestRL` is [I], pending `P4-ZS-READ`. Scope: caller
step limit off. In the Part B tree of the bounds re-pin (2026-12-18) it carries the INTERIM [Hyp]
`PlainProj` (undischarged until Part C replaces it by QP-17). -/
theorem plain_commit_move {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {s s' : DState σ}
    {a : Ans σ} {k : AcceptKind} (hPK : PK P cfg.K) (hs : HNN s) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) (hb2 : ¬ (a.kf = true ∧ a.b2.isSome = true))
    (hqf : cfg.qpFeasTol < 1) (h : MajorAns cfg O (.accept k .commit) s (.cont s') a)
    (hk : k = .f ∨ k = .h) (hon : HonestRL cfg s a) (hpp : PlainProj cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - s.x‖ := by
  have hkf : a.kf = true := by
    obtain ⟨ra, -, -, hrun⟩ := h
    exact (acc_shape hrun).1
  have hb : a.b2 = none := by
    rcases hb : a.b2 with _ | p
    · rfl
    · exact absurd ⟨hkf, by simp [hb]⟩ hb2
  have := plain_commit_step_floor_core hqf h hk hon hpp
  rwa [optS_x_eq hPK hs hkf hb hst hW] at this

/-- The budget-lifted run's bookkeeping facts: `HNN` at every index, started from index `1` on (the
seed is the first major only), and at most one watchdog revert (started and disarmed is absorbing,
`absorbing`, `wd_disarms`). MODEL statement under RS-22 and `RefConform`. -/
theorem lifted_run_facts {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ} {leaf : ℕ → Leaf}
    {ans : ℕ → Ans σ} (hr : RS_22 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k)) :
    (∀ k, HNN (seq k)) ∧ (∀ k, 1 ≤ k → (seq k).started = true) ∧
      ∃ Kw, ∀ k, Kw ≤ k → ¬ WdRev cfg (seq k) (ans k) := by
  choose Mb hMb using hrun
  have hMA : ∀ k, MajorAns { cfg with maxIter := Mb k } O (leaf k) (seq k)
      (.cont (seq (k + 1))) (ans k) := fun k => (hMb k).1
  have hnn : ∀ k, HNN (seq k) := by
    intro k
    induction k with
    | zero => exact hnn0
    | succ k ih => exact hnn_step hr ih (hMb k)
  have hstart : ∀ k, 1 ≤ k → (seq k).started = true := by
    intro k hk
    induction k with
    | zero => omega
    | succ k ih =>
      obtain ⟨ra, -, hra, hrun'⟩ := hMA k
      rcases cont_fs hra hrun' with ⟨-, hrb, -, h2, -⟩ | ⟨-, h2, -⟩
      · rcases Nat.eq_zero_or_pos k with rfl | hpos
        · rw [h0.2.2.2.2.2.2.2.1] at hrb; cases hrb
        · rw [h2]; exact ih hpos
      · exact h2
  refine ⟨hnn, hstart, ?_⟩
  by_cases hex : ∃ j, WdRev cfg (seq j) (ans j)
  · obtain ⟨j, hj⟩ := hex
    have hab : ∀ i, j + 1 ≤ i → (seq i).started = true ∧ (seq i).fs = none := by
      intro i hi
      induction i, hi using Nat.le_induction with
      | base =>
        obtain ⟨ra, -, hra, hrun'⟩ := hMA j
        exact wd_disarms (cfg := { cfg with maxIter := Mb j }) hra hrun' hj
      | succ i _ ih =>
        obtain ⟨ra, -, hra, hrun'⟩ := hMA i
        exact absorbing hra hrun' ih.1 ih.2
    refine ⟨j + 1, fun k hk hw => ?_⟩
    obtain ⟨hst, hfs⟩ := hab k hk
    have := hw.2.1
    rw [show seedState cfg (seq k) = seq k by simp only [seedState, hst, ↓reduceIte], hfs] at this
    cases this
  · push Not at hex
    exact ⟨0, fun k _ => hex k⟩

/-- **Non-convergence where plain commits recur** (review rider of 2026-12-18: D4's earlier
parenthetical "the iterates do not converge", now PROVED under its condition). On the
budget-lifted run in the regime minus Rg-Z (`RegimeNZ`) with `HonestRL` on the tail, at
`0 < qpFeasTol < 1`: if `ACCEPT/F·COMMIT` or `ACCEPT/H·COMMIT` leaves recur, the iterates do not
converge, because past the last watchdog revert every such commit moves the iterate itself by at
least `min(Δmin, qpFeasTol) > 0` (`plain_commit_move`). `RegimeNZ` alone does not force the
recurrence (it admits SOC, slack-reset and failure-step commits and resumes); `Regime5` does
(`regime5_plain_recur`). CONDITIONAL SCHEMA on the IDEALIZATION `UMajorRef`, `PK`, RS-22,
`RefConform`, `RegimeNZ` and `HonestRL` ([I], pending `P4-ZS-READ`). Scope: caller step limit off.
In the Part B tree of the bounds re-pin (2026-12-18) it carries the INTERIM [Hyp] `PlainProj` on
the tail's plain commits (Part C replaces it by QP-17 along the run). Tolerance gaps: the
zero-step test read exactly (FP-7); ℝ radius (FP-1); production build only. -/
theorem zero_dichotomy_not_converge {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid)
    (hPK : PK P cfg.K) (hr : RS_22 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeNZ cfg (leaf k) (seq k) (ans k))
    (hon : ∀ k, K₀ ≤ k → HonestRL cfg (seq k) (ans k))
    (hpp : ∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
      PlainProj cfg (seq k) (ans k)) (hqf0 : 0 < cfg.qpFeasTol)
    (hqf : cfg.qpFeasTol < 1)
    (hplain : ∀ p, ∃ k, p ≤ k ∧ (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit)) :
    ∀ xs : Vec σ.n, ¬ Tendsto (fun k => (seq k).x) atTop (𝓝 xs) := by
  obtain ⟨hnn, hstart, Kw, hKw⟩ := lifted_run_facts hr h0 hnn0 hrun
  choose Mb hMb using hrun
  have hδ : 0 < min cfg.Δmin cfg.qpFeasTol := lt_min hv.1 hqf0
  have hmove : ∀ k, max (max K₀ Kw) 1 ≤ k →
      (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
      min cfg.Δmin cfg.qpFeasTol ≤ ‖(seq (k + 1)).x - (seq k).x‖ := by
    intro k hk hc
    have hK0 : K₀ ≤ k := le_trans (le_trans (le_max_left _ _) (le_max_left _ _)) hk
    have hKw' : Kw ≤ k := le_trans (le_trans (le_max_right _ _) (le_max_left _ _)) hk
    have h1 : 1 ≤ k := le_trans (le_max_right _ _) hk
    have hMA := (hMb k).1
    have hp := hpp k hK0 hc
    rcases hc with hc | hc <;> rw [hc] at hMA
    · exact plain_commit_move (cfg := { cfg with maxIter := Mb k }) hPK (hnn k) (hstart k h1)
        (hKw k hKw') (hreg k hK0).1 hqf hMA (Or.inl rfl) (hon k hK0) hp
    · exact plain_commit_move (cfg := { cfg with maxIter := Mb k }) hPK (hnn k) (hstart k h1)
        (hKw k hKw') (hreg k hK0).1 hqf hMA (Or.inr rfl) (hon k hK0) hp
  intro xs hT
  have h1 : Tendsto (fun k => (seq (k + 1)).x) atTop (𝓝 xs) :=
    hT.comp (tendsto_add_atTop_nat 1)
  have hd : Tendsto (fun k => (seq (k + 1)).x - (seq k).x) atTop (𝓝 0) := by
    simpa using h1.sub hT
  obtain ⟨N, hN⟩ := (Metric.tendsto_atTop.mp hd) _ hδ
  obtain ⟨k, hk, hc⟩ := hplain (max N (max (max K₀ Kw) 1))
  have h2 := hN k (le_trans (le_max_left _ _) hk)
  rw [dist_zero_right] at h2
  exact absurd (hmove k (le_trans (le_max_right _ _) hk) hc) (not_le.mpr h2)

/-- **Plain commits recur in `Regime5`** (review rider of 2026-12-18). On the budget-lifted run in
`Regime5` from `K₀`, `ACCEPT/F·COMMIT` or `ACCEPT/H·COMMIT` leaves occur past every index: every
stretch of stays ends (the stays lower P4's potential, `phi_stay_lt`, EQ-9, `Δmax < ⊤`) in a commit
or a resume; resumes occur at most `maxEntries` times; and a commit in `Regime5` past the last
watchdog revert is plain (`p5_commit`). CONDITIONAL SCHEMA on the IDEALIZATION `UMajorRef`, `PK`,
RS-22 (`hq : QP_14 O` dropped as unused, 2026-12-18), `RefConform`, EQ-9 (`EqbConform`) and `Regime5` ([I], pending `P5-RG5-CENSUS`). -/
theorem regime5_plain_recur {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (hPK : PK P cfg.K) (hr : RS_22 O)
    (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime5 cfg (leaf k) (seq k) (ans k)) :
    ∀ p, ∃ k, p ≤ k ∧ (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) := by
  obtain ⟨hnn, hstart, Kw, hKw⟩ := lifted_run_facts hr h0 hnn0 hrun
  choose Mb hMb using hrun
  let C : ℕ → Cfg := fun k => { cfg with maxIter := Mb k }
  have hMA : ∀ k, MajorAns (C k) O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k) :=
    fun k => (hMb k).1
  have hm : ∀ k, Mirror (seq k) := by
    intro k
    induction k with
    | zero =>
      have hfs := h0.2.2.2.2.2.2.2.2.1
      have hfull := h0.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2
      simp [Mirror, hfs, hfull]
    | succ k ih => exact mirror_step ih ((hMA k).major)
  set Kc := max (max K₀ Kw) 1 with hKc
  have hKc0 : ∀ k, Kc ≤ k → K₀ ≤ k := fun k hk => le_trans (le_trans (le_max_left _ _)
    (le_max_left _ _)) hk
  have hKcw : ∀ k, Kc ≤ k → Kw ≤ k := fun k hk => le_trans (le_trans (le_max_right _ _)
    (le_max_left _ _)) hk
  have hKc1 : ∀ k, Kc ≤ k → 1 ≤ k := fun k hk => le_trans (le_max_right _ _) hk
  -- a commit on the tail is plain
  have hplainC : ∀ k, Kc ≤ k → (leaf k).commits = true →
      (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) := fun k hk hc =>
    (p5_commit (cfg := C k) hPK (hnn k) (hm k) (hMb k) (hstart k (hKc1 k hk))
      (hKw k (hKcw k hk)) (hreg k (hKc0 k hk)) hc).1
  -- every stretch of stays ends
  have heqbC : ∀ k, EqbConform on (C k) (seq k) (ans k) := fun k =>
    ⟨(heqb k).rebuild, (heqb k).rung, (heqb k).view, (heqb k).handOff⟩
  let isE : ℕ → Prop := fun k => (leaf k).commits = true ∨ (leaf k).resumes = true
  have hstayL : ∀ k, Kc ≤ k → ¬ isE k → StayL (leaf k) := by
    intro k hk hne
    simp only [isE, not_or, Bool.not_eq_true] at hne
    obtain ⟨ra, -, hra, hrun'⟩ := hMA k
    rcases cont_shape hra hrun' with ⟨-, hl, -⟩ | ⟨-, -, ⟨hl, -⟩ | ⟨hs, -⟩ | ⟨h', -⟩ | ⟨h', -⟩⟩
    · exact absurd (by rw [hl]; rfl) (hreg k (hKc0 k hk)).2.1
    · exact absurd (by rw [hl]; rfl) (hreg k (hKc0 k hk)).2.1
    · exact hs
    · rw [hne.2] at h'; cases h'
    · rw [hne.1] at h'; cases h'
  have hexE : ∀ p, Kc ≤ p → ∃ k, p ≤ k ∧ isE k := by
    intro p hp
    by_contra hno
    push Not at hno
    have hdesc : ∀ n, phi cfg on (seq (p + n)) + n ≤ phi cfg on (seq p) := by
      intro n
      induction n with
      | zero => simp
      | succ n ih =>
        have hlt := phi_stay_lt (cfg := C (p + n)) hv hΔmax (hMA (p + n)) (heqbC (p + n))
          (hstayL (p + n) (by omega) (hno (p + n) (by omega)))
        have : phi cfg on (seq (p + (n + 1))) < phi cfg on (seq (p + n)) := hlt
        omega
    have := hdesc (phi cfg on (seq p) + 1)
    omega
  -- resumes occur finitely often
  have hcount : ∀ n, ((Finset.range n).filter (fun k => (leaf k).resumes = true)).card =
      (seq n).resto.entries ∧ (seq n).resto.entries ≤ cfg.maxEntries := by
    intro n
    induction n with
    | zero => simp [h0.2.2.1]
    | succ n ih =>
      rw [Finset.card_filter, Finset.sum_range_succ, ← Finset.card_filter, ih.1]
      rcases book_step ((hMA n).major) with ⟨e, hadm, hc⟩ | ⟨e, hc⟩ | ⟨e, hc, -⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_left hc]
        exact ⟨rfl, hadm.1⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_right (by rw [Leaf.resumes_of_commits hc]; simp)]
        exact ⟨rfl, ih.2⟩
      · have := congrArg SqpRestorationGuards.Book.entries e
        simp only [DState.book] at this
        rw [this, ite_eq_right (by rw [hc]; simp)]
        exact ⟨rfl, ih.2⟩
  obtain ⟨Kr, hKr⟩ := SqpResume.eventually_of_count_le (R := fun k => (leaf k).resumes = true)
    cfg.maxEntries fun n => le_trans (hcount n).1.le (hcount n).2
  intro p
  obtain ⟨k, hk, hE⟩ := hexE (max p (max Kc Kr)) (le_trans (le_max_left _ _) (le_max_right _ _))
  refine ⟨k, le_trans (le_max_left _ _) hk, ?_⟩
  rcases hE with hc | hs
  · exact hplainC k (le_trans (le_trans (le_max_left _ _) (le_max_right _ _)) hk) hc
  · exact absurd hs (hKr k (le_trans (le_trans (le_max_right _ _) (le_max_right _ _)) hk))

/-- **A run in `Regime5` does not converge at a positive `qpFeasTol`** (review rider of
2026-12-18; the claim of `SqpDriverP5Inf`'s P5'd docstrings, now PROVED): on the budget-lifted run
in `Regime5` from `K₀` with `HonestRL` on the tail, at `0 < qpFeasTol < 1`, the iterates converge
to no point. So at the shipped tolerances (`qp.feasibility_tol = 1e-9`) P5'd speaks only of
non-convergent runs; its convergent reading is the tolerance-zero one. CONDITIONAL SCHEMA on the
IDEALIZATION `UMajorRef`, `PK`, RS-22, `RefConform`, EQ-9, `Regime5` ([I], pending
`P5-RG5-CENSUS`) and `HonestRL` ([I], pending `P4-ZS-READ`). Scope: caller step limit off. In the
Part B tree of the bounds re-pin (2026-12-18) it carries the INTERIM [Hyp] `PlainProj` on the
tail's plain commits (Part C replaces it by QP-17 along the run); `hq : QP_14 O` dropped as unused.
Tolerance gaps: the zero-step test read exactly (FP-7); ℝ radius (FP-1); production build only. -/
theorem regime5_not_converge {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (hPK : PK P cfg.K) (hr : RS_22 O)
    (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime5 cfg (leaf k) (seq k) (ans k))
    (hon : ∀ k, K₀ ≤ k → HonestRL cfg (seq k) (ans k))
    (hpp : ∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
      PlainProj cfg (seq k) (ans k)) (hqf0 : 0 < cfg.qpFeasTol)
    (hqf : cfg.qpFeasTol < 1) :
    ∀ xs : Vec σ.n, ¬ Tendsto (fun k => (seq k).x) atTop (𝓝 xs) :=
  zero_dichotomy_not_converge hv hPK hr h0 hnn0 hrun
    (fun k hk => ⟨(hreg k hk).1.1, (hreg k hk).1.2.2⟩) hon hpp hqf0 hqf
    (regime5_plain_recur hv hΔmax hPK hr on h0 hnn0 hrun heqb hreg)

end

end SqpDriver

end GlobalizationProofs
