import GlobalizationProofs.SqpDriverP5

/-!
# The SQP driver transition model, P5'c: the zero-step dichotomy (pin 907091f84)

Status: **P5'c. PROVED 2026-12-18; UNREVIEWED** (PROCESS rule 2). Statements D1-D4 of
`proofs/lean/notes/sqp-driver-p3p5-statements.md` §2.12 (P5'c of §3.10), with the dated
correction below (recorded in §3.13). Code pin `907091f84`; scope: both experimental radius keys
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

**The readings.** `HonestRL` (the trust-region reading of `region_limited`) and the residual
readings at an `ACCEPT/ZERO·COMMIT` (what the next major's convergence test sees) are
**[I], pending `P4-ZS-READ`**. D2 says only that the leaf follows the recorded `converged`.
Observed by code reading, [I], pending `P4-ZS-READ`, and registered as a solver item: after a zero
step that does not pass the convergence test, the driver keeps committing in place until a limit
leaf (`FINISH_TEST/LIMIT`), a zero step that neither terminates nor makes progress.

## Correction of 2026-12-17 (approved)

D3 and D4 gain `hΔinit : cfg.Δinit < ⊤`. Counterexample to the first form: `Cfg.Valid` admits
`Δinit = ⊤` (no trust region); `Init` then gives `Δ = ⊤` on a reachable state, and `Δ` stays `⊤`
until the first shrink (`grow ⊤ = ⊤`, even under D4's `Δmax < ⊤`). `HonestRL` reads only a finite
radius, so it holds vacuously there, and a region-limited commit with `0 < ‖v‖ < min(Δmin,
qpFeasTol)` violates the floor. With `hΔinit` the radius stays finite (`radInv_reach`, the P5
radius invariant). **At the shipped defaults the hypothesis holds**: `trust_region_initial = 1.0`
(`include/hven/sqp/sqp_options.h:687`); the validation is `r_gt(0.0, false)`
(`include/hven/detail/sqp/sqp_options_fields.h:514`), which admits `+inf` ("+inf is legal and
means no trust region", `include/hven/detail/sqp/sqp_solver_impl.h:1134-1135`), so a caller that
sets `+inf` is outside D3/D4.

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

/-- The honest `regionLimited` reading (S:11285-11292), a reading about the TRUST REGION only:
a step flagged region-limited has a pin at the (finite) radius, so its inf-norm is the radius.
Scope: caller step limit off (`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152),
so `release_step_limit_pins` (S:7128-7146) folds no pin into `tr_active`.
[I], pending `P4-ZS-READ`. -/
def HonestRL (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  (qsE a).regionLimited = true → ∀ v, (qsE a).p = some v →
    ∀ r : ℝ, (optS cfg s a).Δ = (r : Radius) → r ≤ ‖v‖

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

/-- The verdict pipeline when the zero-step test fires. -/
theorem vOut_zeroStep (hZ : ZeroStep cfg (qsE a)) :
    (vOut cfg s a).v = (if elasticApplied a = true ∧ (preludeState cfg s a).ev.h.gtR cfg.feasTol
      then .restore else .acceptF) ∧
    (vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v) ∧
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
        a.socA.p.map (fun v => sO.x + v) else (qsE a).p.map (fun v => sO.x + v)) = _
    rw [ite_eq_right hsrA, ite_eq_right hsocA]
  · show decide (socAppP cfg s₁ sO a) = false
    exact decide_eq_false hsocA
  · show decide (srAdmP cfg s₁ sO a) = false
    exact decide_eq_false hsrA

/-- (D1) **One major**: where the zero-step test fires on a `P_opt` major, the leaf is the
hand-off, the zero-elastic restoration, or the unjudged zero-step accept, with their writes. -/
theorem zero_step_leaf {c : Leaf} {r : Outcome σ} (h : MajorAns cfg O c s r a)
    (hP : Popt0 cfg s a) (hZ : ZeroStep cfg (qsE a)) :
    (c = .eqbHandoffZero ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
        ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x ∧ s'.Δ = (optS cfg s a).Δ) ∨
      (∃ o, c = .restoreVerdict .zeroElastic o ∧ elasticApplied a = true ∧
        (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∨
      (∃ v sfx, (qsE a).p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖ ∧ c = .accept .zero sfx ∧
        (sfx = .commit → ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x + v ∧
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

/-- The step of a plain commit: an f- or h-type `ACCEPT·COMMIT` moves the post-optimal point by
the routed QP step, which is not a zero step. -/
theorem plain_commit_step {k : AcceptKind} {s' : DState σ}
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h) :
    ∃ v, (qsE a).p = some v ∧ s'.x = (optS cfg s a).x + v ∧ ¬ ZeroStep cfg (qsE a) := by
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
  have hxT : (vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v) := by
    show (if srAdmP cfg (preludeState cfg s a) (optS cfg s a) a then some a.srX
      else if socAppP cfg (preludeState cfg s a) (optS cfg s a) a then
        a.socA.p.map (fun v => (optS cfg s a).x + v)
      else (qsE a).p.map (fun v => (optS cfg s a).x + v)) = _
    rw [ite_eq_right hsrP, ite_eq_right hsocP]
  rw [hxT] at hx
  rcases hp : (qsE a).p with _ | v
  · rw [hp] at hx; cases hx
  · rw [hp] at hx
    simp only [Option.map_some, Option.some.injEq] at hx
    exact ⟨v, rfl, by simp only [commitState]; rw [hx], hZ⟩

/-- (D3, core) The step floor at a plain commit from a state whose radius is finite and at least
`Δmin`. -/
theorem plain_commit_step_floor_core {k : AcceptKind} {s' : DState σ}
    (hΔ : RadOK cfg s.Δ) (hqf : cfg.qpFeasTol < 1)
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
    (hon : HonestRL cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖ := by
  obtain ⟨v, hpv, hx, hZ⟩ := plain_commit_step h hk
  rw [hx, add_sub_cancel_left]
  cases hRL : (qsE a).regionLimited
  · -- not region-limited: the zero-step test failed on the norm
    have hn : cfg.qpFeasTol * max 1 ‖v‖ < ‖v‖ := by
      by_contra hle; push Not at hle; exact hZ ⟨hRL, v, hpv, hle⟩
    refine le_trans (min_le_right _ _) ?_
    rcases le_or_gt ‖v‖ 1 with h1 | h1
    · rw [max_eq_left h1] at hn; linarith
    · linarith
  · -- region-limited: a pin at the (finite) radius
    have hΔo : (optS cfg s a).Δ = s.Δ := optS_frame.Δ
    obtain ⟨r, hr, h2, -⟩ := hΔ
    have h1 := hon hRL v hpv r (by rw [hΔo, hr])
    exact le_trans (min_le_left _ _) (le_trans h2 h1)

end One

/-- (D3) **The step floor at a plain commit**: an f- or h-type commit moves the post-optimal point
by the QP's step, and with an honest `regionLimited` that step is at least `min(Δmin, qpFeasTol)`
(`1e-10` at the shipped defaults). Scope: caller step limit off (`caller_step_limit ≤ 0`;
`limit_subproblem_step`, S:7148-7152). Correction of 2026-12-17: `hΔinit` (with `Δinit = ⊤` the
radius is `⊤` on a reachable state and `HonestRL` is vacuous); the shipped default
`trust_region_initial = 1.0` (`include/hven/sqp/sqp_options.h:687`) is finite, and `+inf` is a
legal option value (`sqp_options_fields.h:514`), outside this statement. MODEL statement;
`HonestRL` is [I], pending `P4-ZS-READ`. -/
theorem plain_commit_step_floor {cfg : Cfg} {O : Oracles σ} {s₀ s s' : DState σ} {a : Ans σ}
    {k : AcceptKind} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤) (h0 : Init cfg s₀)
    (hreach : Reach cfg O s₀ s)
    (hqf : cfg.qpFeasTol < 1)
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
    (hon : HonestRL cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖ :=
  plain_commit_step_floor_core (radInv_reach hv hΔinit h0 hreach).1 hqf h hk hon

/-- (D4) **The convergent-tail dichotomy** on the budget-lifted run in the regime minus Rg-Z:
either a tail major ends in a zero-step leaf (D1; then, at the next measured major, D2 reads the
recorded `converged`), or no tail major does, every plain tail commit moves by at least
`min(Δmin, qpFeasTol)` (so at a positive `qpFeasTol` the iterates do not converge), and `h → 0`
along the erased run. The zero-step leaves' terminal readings are [I], pending `P4-ZS-READ`.
Scope: caller step limit off (`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152).
Correction of 2026-12-17: `hΔinit` (as D3; the shipped default `trust_region_initial = 1.0`,
`include/hven/sqp/sqp_options.h:687`, is finite; `+inf` is legal and outside this statement).
CONDITIONAL SCHEMA on P4's hypotheses (`sr2_h_tendsto`) and `HonestRL`. The run is the IDEALIZED
budget-lifted run (`UMajorRef`): every major may carry its own iteration budget, and no shipped
solve is an infinite run. -/
theorem sr2_zero_dichotomy {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (hΔinit : cfg.Δinit < ⊤) (hPK : PK P cfg.K) (hσA : 0 < cfg.K.σA) (hq : QP_14 O)
    (hr : RS_22 O) (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeNZ cfg (leaf k) (seq k) (ans k))
    (hon : ∀ k, K₀ ≤ k → HonestRL cfg (seq k) (ans k)) (hqf : cfg.qpFeasTol < 1)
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
  refine ⟨fun k hk hc => ?_, sr2_h_tendsto hv hΔmax hPK hσA hq hr on h0 hnn0 hrun heqb hregU hL1⟩
  choose Mb hMb using hrun
  have hrad : ∀ k, RadInv cfg (seq k) := by
    intro k
    induction k with
    | zero => exact radInv_init hv hΔinit h0
    | succ k ih =>
      exact radInv_step (cfg := { cfg with maxIter := Mb k }) hv hΔinit hq ih (hMb k).1
  have hMA := (hMb k).1
  rcases hc with hc | hc <;> rw [hc] at hMA
  · exact plain_commit_step_floor_core (cfg := { cfg with maxIter := Mb k }) (hrad k).1 hqf hMA
      (Or.inl rfl) (hon k hk)
  · exact plain_commit_step_floor_core (cfg := { cfg with maxIter := Mb k }) (hrad k).1 hqf hMA
      (Or.inr rfl) (hon k hk)

end

end SqpDriver

end GlobalizationProofs
