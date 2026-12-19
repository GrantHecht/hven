import GlobalizationProofs.SqpDriverSr2
import GlobalizationProofs.SqpCriticality

/-!
# The SQP driver transition model, P5: the extraction to the criticality run (pin 907091f84)

Status: **P5. PROVED 2026-12-18; REVIEWED 2026-12-18** (PROCESS rule 2). The statements are those of
`proofs/lean/notes/sqp-driver-p3p5-statements.md` §3.10 (approved to prove 2026-12-17), with the
dated corrections below. Code pin `907091f84` (SQP and QP code byte-identical to `69dd2182c`);
scope: both experimental radius keys off. Abbreviations as in `proofs/lean/contracts/README.md`:
S = `src/sqp/sqp_solver.cpp`, FC = `src/sqp/globalization/funnel.cpp`.

Witnesses of `extract_prefix`: `SqpDriverZeroTolWitness` (non-vacuity, criticality measure
identically zero); content witness: `SqpDriverP5Witness2DApply` (`d2Sh_extract`, a
shipped-tolerance prefix, `M = 3`), added and REVIEWED 2026-12-18. Neither has a rejected trial.

## What is proved

* **P5'a, the finite-run extraction.** `extract_prefix`: on one solve, from `K₀` on, in the regime
  `Regime5`, the erased points (one per stretch of stays ended by a commit or a resume) form a
  finite classified run `CritPrefix` of the published funnel at every conforming trial map, with
  the start-radius floor (L5 at `Δmin`), the UNGATED first-accepted-rung ladder (L6 at `γ = ½`),
  the carry-forward of the committed radius into the next start radius, and the entry cap. A
  conforming map exists. Per major: `p5_commit` (A1/A2), `p5_reject` (X1), `p5_stay` (X1, F2, E1,
  Z0); the run invariants `p5_run_inv` (the mirror, `HNN`, the radius invariant `RadInv`);
  the combinatorics `stretch_split`.

**CONDITIONAL SCHEMAS** (PROCESS rule 3). Every run-level theorem here rests on `PK`,
QP-15, RS-22, `RefConform` (EV-4/EV-8), and on the regime hypothesis `Regime5`, which is
**[I], pending `P5-RG5-CENSUS`** (`contracts/LINUX-WORKLIST.md`): whether its exclusions stop
recurring on a run is a trace question. `TrialConformN` fixes the trial map only at the tried
radii; the map at an untried radius is free, and the L-rows a consumer adds are read only at the
tried radii (`SqpDriverP5Count`, module header, 2026-12-18), so they are checkable on a trace
given the constants (`P5-LROWS`). None of these is "proved for the solver".

## Corrections of 2026-12-17 (approved; each statement unprovable as first written)

1. `Regime5`'s last conjunct `c.label = .REJECT_SHRINK → a.evT.finite = true` is now
   `c.label = .REJECT_SHRINK → JudgedFin cfg s a`: the five readings the judge reads (`f_old`,
   `f_new`, `h_old`, `h_new`, `pred_df`) are finite. Reason: the measure `measV` reads a
   non-finite reading as `0` (`Rd.toR`), so a reject verdict through the judge's non-finite arm
   (FC:47-51) does not give "not Acceptable" at the recorded values; and `Vals.finite` is a
   separate recorded flag (EV-2 gives only `finite = false → f = NaN`). `JudgedFin` is
   **[I], pending `P5-RG5-CENSUS`**.
2. Conformance at a rejected trial needs the step `p`: QP-15 (`SqpDriverBox.QP_15`, [R], enforced
   by code at S:10893) is a hypothesis of `extract_prefix` (`h15`).
3. `extract_prefix` gains `hKN : K₀ ≤ N`. Countermodel without it: `N = 0`, `K₀ = 1`, every run
   hypothesis vacuous, while the conclusion `ι 0 = K₀ ∧ ι M ≤ N` forces `K₀ ≤ N`.

## Correction of 2026-12-18 (REVIEWED 2026-12-18 by check; rider of the 2026-12-18 witness review)

4. `extract_prefix` exports what its erased points are (a strengthening, name kept). Old:
   `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧ proj (seq (ι M)) = proj (seq N) ∧
   (∃ T, …) ∧ ∀ T, …`. New: the same with, after `proj (seq (ι M)) = proj (seq N)`, the conjunct
   `(∀ j < M, (endLeaf leaf ι j).commits = true ∨ (endLeaf leaf ι j).resumes = true) ∧
   (∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → (leaf k).commits = false ∧ (leaf k).resumes = false ∧
   proj (seq (k + 1)) = proj (seq k)) ∧ (∀ k, ι M ≤ k → k < N → (leaf k).commits = false ∧
   (leaf k).resumes = false ∧ proj (seq (k + 1)) = proj (seq k))`. Reason: the endpoint equation
   alone does not say that the erased steps are the run's commits and resumes. With the new
   conjunct, the last major of each stretch commits or resumes, and every other major of
   `[K₀, N)` (the non-final majors of each stretch and the majors of `[ι M, N)`) is a stay that
   moves neither the point nor the width; so the majors of `[K₀, N)` that commit or resume are
   exactly the `M` majors `ι (j + 1) - 1`. These facts were already proved inside the proof
   (`stretch_split`, `p5_stay`); the proof now passes them through.

## Bounds re-pin, Part A (2026-12-18, pin `af040ad00`)

The restoration resume re-bases by `floorRebase` (Eq. (13) floored at the resumed point,
`admit_restored_point`, S:8761-8763), so the resume field `r_coh'` reads `floorRebase` in place of
the Eq. (13) `rebase` (statement text of the structure changed; every theorem here that reads it
changes in meaning only, and its proof only where a helper unfolded the resume).

## Tolerance gaps (PROCESS rule 7)

ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR` (a NaN reads `0`; `JudgedFin` is what keeps
the rejected trials off that reading); exact ℝ halving (FP-1); the trial-family reading of the
radius (the KLV switching test (10) does not read it); `σA` is the Armijo constant `η` (H1);
`FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open SqpCriticality Filter Topology Classical

variable {σ : Sig}

/-! ## 1. Type extensions -/

/-- The erased run's point: its index and the evaluated iterate. -/
abbrev CX (σ : Sig) := ℕ × Pt σ

/-- A trial map: per erased point `j`, the trial and its `pred_df` at each radius, and the
criticality oracle's value. Fixed by the run only at the radii it tried (`ConformAt`). -/
structure TrialMap (σ : Sig) where
  trial : ℕ → ℝ → Pt σ
  pred : ℕ → ℝ → ℝ
  crit : ℕ → ℝ
  crit_nonneg : ∀ j, 0 ≤ crit j

/-- The criticality data a trial map induces on the erased run. -/
def TrialMap.toCrit (T : TrialMap σ) : CritData (CX σ) where
  meas e := measV e.2.2
  trial e Δ := (e.1 + 1, T.trial e.1 Δ)
  pred e Δ := T.pred e.1 Δ
  crit e := T.crit e.1
  crit_nonneg e := T.crit_nonneg e.1

/-- **Every reading the judge reads is finite** (correction 1 of 2026-12-17): `f_old`, `f_new`,
`h_old`, `h_new` and `pred_df` of the judged context (S:11562-11569, judged at S:11618; corrected
2026-12-18 from S:11411-11418, the `ef0cc6796` lines). [I], pending
`P5-RG5-CENSUS`. -/
def JudgedFin (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  (vOut cfg s a).ctx.fOld.IsFin ∧ (vOut cfg s a).ctx.fNew.IsFin ∧
    (vOut cfg s a).ctx.hOld.IsFin ∧ (vOut cfg s a).ctx.hNew.IsFin ∧
    (vOut cfg s a).ctx.pred.IsFin

/-- **The P5 regime** (corrected 2026-12-17: built on `RegimeU`; the reject clause reads
`JudgedFin`). It excludes rollbacks, failure steps, elastic-applied majors, SOC and slack-reset
commits, shrink rungs, and rejected trials with a non-finite judged reading; with `RegimeU`, B2
answers, zero-step commits and commits with the full-step mode armed. [I], pending
`P5-RG5-CENSUS`. -/
def Regime5 (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  RegimeU cfg c s a ∧ c.label ≠ .ROLLBACK ∧ c.label ≠ .FAILURE_STEP ∧
    elasticApplied a = false ∧ (vOut cfg s a).socApplied = false ∧
    (vOut cfg s a).srAdmitted = false ∧
    (∀ r, c ≠ .ladderRung .shrink ∧ c ≠ .routedRung .shrink r) ∧
    (c.label = .REJECT_SHRINK → JudgedFin cfg s a)

/-- The conformance of a trial map at erased point `j`: at every tried radius of the stretch, a
rejected trial (with its step) and a committed trial are the map's values. Bounds re-pin, Part B
(2026-12-18; review B4): a rejected trial is the main trial point `xTrialB` as recorded and its
`pred` the recorded `predT`, the predicted decrease of the PROJECTED step (BX-7); the map is the
projected radius-Δ step. -/
def ConformAt (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ)
    (ι : ℕ → ℕ) (T : TrialMap σ) (j : ℕ) : Prop :=
  ∀ k, ι j ≤ k → k < ι (j + 1) → ∀ r : ℝ, (seq k).Δ = (r : Radius) →
    ((leaf k).label = .REJECT_SHRINK → ∃ v, (qsV cfg (seq k) (ans k)).p = some v ∧
        T.trial j r = (xTrialB σ (ans k).zeroed (seq k).x v, (ans k).evT) ∧
        T.pred j r = (ans k).predT.toR) ∧
    ((leaf k).commits = true → T.trial j r = (proj (seq (k + 1))).x ∧
        T.pred j r = (vOut cfg (seq k) (ans k)).ctx.pred.toR)

/-- Conformance at every erased point. -/
def TrialConform (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ)
    (ι : ℕ → ℕ) (T : TrialMap σ) : Prop :=
  ∀ j, ConformAt cfg seq leaf ans ι T j

/-- Conformance on the first `M` erased points (the finite run). -/
def TrialConformN (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ)
    (ι : ℕ → ℕ) (M : ℕ) (T : TrialMap σ) : Prop :=
  ∀ j < M, ConformAt cfg seq leaf ans ι T j

/-- **A finite classified run** of length `N`: the fields of `CriticalityRun` on `k < N`, with the
shipped resume's shape (the floored re-base at the resumed point, `floorRebase`; re-pinned
2026-12-18 to `af040ad00`, it was the Eq. (13) re-base at `907091f84`) in place of `r_coh`. -/
structure CritPrefix {X : Type} (P : FunnelParams) (η : ℝ) (D : CritData X) (N : ℕ) where
  seq : ℕ → St X ℝ
  kind : ℕ → StepKind
  Δ : ℕ → ℝ
  Δstart : ℕ → ℝ
  Δ_pos : ∀ k < N, 0 < Δ k
  f_coh : ∀ k < N, kind k = .fStep →
    FStep (P.strategy P.klvUpdate) η D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k), (seq k).s⟩
  h_coh : ∀ k < N, kind k = .hStep →
    HStep (P.strategy P.klvUpdate) D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k),
        P.klvUpdate (seq k).s (curM D.toLS (seq k)) (trialM D.toLS (seq k) (Δ k))⟩
  r_coh' : ∀ k < N, kind k = .restore → ∃ y : X,
    seq (k + 1) = ⟨y, P.floorRebase (seq k).s (D.toLS.meas y).θ⟩

/-- The leaf of the major that ends the stretch of erased point `j`. -/
def endLeaf (leaf : ℕ → Leaf) (ι : ℕ → ℕ) (j : ℕ) : Leaf := leaf (ι (j + 1) - 1)

/-! ## 2. The radius invariant -/

/-- A finite radius in `[Δmin, Δmax]`. -/
def RadOK (cfg : Cfg) (Δ : Radius) : Prop :=
  ∃ x : ℝ, Δ = (x : Radius) ∧ cfg.Δmin ≤ x ∧ (x : Radius) ≤ cfg.Δmax

/-- The radius invariant: the radius and the rollback snapshot's radius are finite, in
`[Δmin, Δmax]`. -/
def RadInv (cfg : Cfg) (s : DState σ) : Prop :=
  RadOK cfg s.Δ ∧ ∀ r, s.rollback = some r → RadOK cfg r.Δ

/-- A shrink off the floor keeps the radius invariant. -/
theorem radOK_shrunk {cfg : Cfg} (hv : cfg.Valid) {Δ : Radius} (h : RadOK cfg Δ)
    (hfl : ¬ shrinkHitsFloor cfg.Δmin Δ) : RadOK cfg (shrunk cfg.Δmax Δ) := by
  obtain ⟨x, rfl, h1, h2⟩ := h
  have hx : cfg.Δmin ≤ x * (1 / 2) := not_lt.mp fun hl => hfl ⟨x, rfl, hl⟩
  have hx0 : 0 < x := lt_of_lt_of_le hv.1 h1
  refine ⟨x * (1 / 2), shrunk_coe _ _, hx, le_trans (WithTop.coe_le_coe.mpr ?_) h2⟩
  linarith

/-- The commit growth keeps the radius invariant and does not lower a radius `≤ Δmax`. -/
theorem radOK_grow {cfg : Cfg} (hv : cfg.Valid) {Δ : Radius} (h : RadOK cfg Δ) :
    RadOK cfg (grow cfg.Δmax Δ) ∧ ∀ x y : ℝ, Δ = (x : Radius) → grow cfg.Δmax Δ = (y : Radius) →
      x ≤ y := by
  obtain ⟨x, rfl, h1, h2⟩ := h
  have hx0 : 0 < x := lt_of_lt_of_le hv.1 h1
  rw [grow_coe]
  by_cases hm : cfg.Δmax = ⊤
  · rw [hm]
    refine ⟨⟨2 * x, by simp, by linarith, by rw [hm]; exact le_top⟩, fun x' y hx hy => ?_⟩
    simp only [le_top, min_eq_left] at hy
    have e1 := WithTop.coe_injective hx
    have e2 := WithTop.coe_injective hy
    subst e1; linarith
  · obtain ⟨m, hm⟩ := WithTop.ne_top_iff_exists.mp hm
    rw [← hm] at h2 ⊢
    have hxm : x ≤ m := WithTop.coe_le_coe.mp h2
    have he : min ((2 * x : ℝ) : Radius) (m : Radius) = ((min (2 * x) m : ℝ) : Radius) := by
      rw [WithTop.coe_min]
    rw [he]
    refine ⟨⟨min (2 * x) m, rfl, le_min (by linarith) (le_trans h1 hxm),
      by rw [← hm]; exact WithTop.coe_le_coe.mpr (min_le_right _ _)⟩, fun x' y hx hy => ?_⟩
    have e1 := WithTop.coe_injective hx
    have e2 := WithTop.coe_injective hy
    subst e1; subst e2
    exact le_min (by linarith) hxm

/-- The restart radius `max(Δmin, 0.1·Δinit)` is in `[Δmin, Δmax]` when `Δinit` is finite. -/
theorem radOK_restart {cfg : Cfg} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤) :
    RadOK cfg (restartRadius cfg) := by
  obtain ⟨b, hb⟩ := WithTop.ne_top_iff_exists.mp hΔinit.ne
  have hbm : (b : Radius) ≤ cfg.Δmax := by rw [hb]; exact hv.2.2.2 hΔinit
  have hb1 : cfg.Δmin ≤ b := WithTop.coe_le_coe.mp (by rw [hb]; exact hv.2.1)
  have hb0 : 0 < b := lt_of_lt_of_le hv.1 hb1
  unfold restartRadius
  simp only [hΔinit, ↓reduceIte]
  rw [← hb]
  refine ⟨max cfg.Δmin (b / 10), rfl, le_max_left _ _, ?_⟩
  rw [WithTop.coe_max]
  exact max_le hv.2.2.1 (le_trans (WithTop.coe_le_coe.mpr (by linarith)) hbm)

/-- An initial state satisfies the radius invariant when `Δinit` is finite (W1/W2). -/
theorem radInv_init {cfg : Cfg} {s : DState σ} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤)
    (h0 : Init cfg s) : RadInv cfg s := by
  obtain ⟨b, hb⟩ := WithTop.ne_top_iff_exists.mp hΔinit.ne
  have hbm : (b : Radius) ≤ cfg.Δmax := by rw [hb]; exact hv.2.2.2 hΔinit
  have hb1 : cfg.Δmin ≤ b := WithTop.coe_le_coe.mp (by rw [hb]; exact hv.2.1)
  refine ⟨?_, fun r h => by rw [h0.2.2.2.2.2.2.2.1] at h; cases h⟩
  rcases h0.2.1 with h | ⟨-, w, h⟩
  · exact ⟨b, by rw [h, hb], hb1, hbm⟩
  · rw [h, ← hb]
    induction w using WithTop.recTopCoe with
    | top => exact ⟨max cfg.Δmin b, by simp, le_max_left _ _,
        by rw [WithTop.coe_max]; exact max_le hv.2.2.1 hbm⟩
    | coe w =>
      refine ⟨max cfg.Δmin (min w b), by simp,
        le_max_left _ _, ?_⟩
      rw [WithTop.coe_max]
      exact max_le hv.2.2.1 (le_trans (WithTop.coe_le_coe.mpr (min_le_right _ _)) hbm)

/-! ## 3. One major in the P5 regime -/

section Major5

variable {cfg : Cfg} {O : Oracles σ} {s : DState σ} {a : Ans σ}

/-- An `ACCEPT` leaf's path facts and writes, read off `runMajor` at the major's own answers. -/
theorem acc_shape {ra : RestoAns σ} {k : AcceptKind} {sfx : Suffix} {s' : DState σ}
    (h : runMajor cfg a ra s = (.accept k sfx, .cont s')) :
    a.kf = true ∧ Popt cfg s a ∧ accepts (vOut cfg s a).v = true ∧
      k = acceptKind cfg (optS cfg s a) a (vOut cfg s a) ∧ ∃ xC, (vOut cfg s a).xT = some xC ∧
      s' = commitState cfg (optS cfg s a) a xC
        (if (vOut cfg s a).socApplied then a.socA.seed else (qsE a).seed) false
        (qsE a).regionLimited (vOut cfg s a).ctx (decide ((vOut cfg s a).v = .acceptH))
        (vOut cfg s a).F := by
  have hp := branch_p4 (cfg := cfg) (s := s) (a := a)
  unfold runMajor at h
  generalize hbr : branch cfg a s = br at h hp
  cases br <;> simp only [finish, Prod.mk.injEq, reduceCtorEq, false_and] at h
  case acc xC =>
    obtain ⟨hkf, -, hPo, hacc, hx⟩ := hp
    obtain ⟨hl, ho⟩ := h
    simp only [Leaf.accept.injEq] at hl
    obtain ⟨hk, -⟩ := hl
    refine ⟨hkf, hPo, hacc, hk.symm, xC, hx, ?_⟩
    by_cases hC : C0 (optS cfg s a) a
    · simp only [hC, ↓reduceIte, reduceCtorEq] at ho
    · simp only [hC, ↓reduceIte, reduceCtorEq, Outcome.cont.injEq] at ho
      exact ho.symm

/-- A `REJECT_SHRINK` leaf's path facts and writes, read off `runMajor`. -/
theorem rej_shape {ra : RestoAns σ} {rc : Cause} {el : Bool} {s' : DState σ}
    (h : runMajor cfg a ra s = (.rejectShrink rc el, .cont s')) :
    a.kf = true ∧ Popt cfg s a ∧ (vOut cfg s a).v = .reject ∧
      s' = contState (shrinkState cfg s a) a := by
  have hp := branch_p4 (cfg := cfg) (s := s) (a := a)
  unfold runMajor at h
  generalize hbr : branch cfg a s = br at h hp
  cases br <;> simp only [finish, Prod.mk.injEq, reduceCtorEq, false_and] at h
  case x1 =>
    obtain ⟨hkf, -, hPo, hv⟩ := hp
    obtain ⟨-, ho⟩ := h
    simp only [Outcome.cont.injEq] at ho
    exact ⟨hkf, hPo, hv, ho.symm⟩

/-- **One commit in the P5 regime** (A1/A2, S:11465-11773 → C1 S:12121-12225): the leaf is
`ACCEPT/F·COMMIT` or `ACCEPT/H·COMMIT`, and the major-start point, the committed point and the
recorded `pred_df` of the judged context pass the published funnel's tests of that type, with the
width kept (f) or updated by Eq. (13) (h); the radius is kept or grown. MODEL statement. -/
theorem p5_commit {P : FunnelParams} (hPK : PK P cfg.K) (hs : HNN s) (hm : Mirror s) {c : Leaf}
    {s' : DState σ} (h : MajorRef cfg O c s (.cont s') a) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) (hreg : Regime5 cfg c s a) (hcom : c.commits = true) :
    (c = .accept .f .commit ∨ c = .accept .h .commit) ∧
    (measV s'.ev).θ ≤ s.funnel.τ ∧
    ((c = .accept .f .commit ∧ P.δ * (measV s.ev).θ ^ 2 ≤ (vOut cfg s a).ctx.pred.toR ∧
        (measV s'.ev).φ ≤ (measV s.ev).φ + cfg.K.σA * -(vOut cfg s a).ctx.pred.toR ∧
        s'.funnel.τ = s.funnel.τ) ∨
      (c = .accept .h .commit ∧ ¬ P.δ * (measV s.ev).θ ^ 2 ≤ (vOut cfg s a).ctx.pred.toR ∧
        (measV s'.ev).θ ≤ P.β * s.funnel.τ ∧
        s'.funnel.τ = (1 - P.κ) * (measV s'.ev).θ + P.κ * s.funnel.τ)) ∧
    (s'.Δ = s.Δ ∨ s'.Δ = grow cfg.Δmax s.Δ) := by
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  obtain ⟨⟨hb2, hz, hfs⟩, -, hnf, -, hsoc, hsr, -, -⟩ := hreg
  obtain ⟨k, rfl⟩ : ∃ k, c = .accept k .commit := by
    cases c with
    | accept k sfx => cases sfx; exact ⟨k, rfl⟩; simp [Leaf.commits] at hcom
    | failureStep v sfx => exact absurd rfl hnf
    | _ => simp [Leaf.commits] at hcom
  obtain ⟨hkf, hPo, hacc, hk, xC, hx, rfl⟩ := acc_shape hrun
  have hb : a.b2 = none := by
    rcases hb : a.b2 with _ | p
    · rfl
    · exact absurd ⟨hkf, by simp [hb]⟩ hb2
  have hpp := (prelude_proj hPK hs hkf).1 hst hW
  have hev : (preludeState cfg s a).ev = s.ev := congrArg (fun t => t.x.2) hpp
  have hτ : (preludeState cfg s a).funnel.τ = s.funnel.τ := congrArg St.s hpp
  obtain ⟨-, dev, dF, dfs⟩ := disp_clean (cfg := cfg) (s := s) hb
  have hpfs : (preludeState cfg s a).fs = none := by
    rcases hf : (preludeState cfg s a).fs with _ | w
    · rfl
    · exact absurd ⟨hkf, by simp [hf], rfl⟩ hfs
  have hofs : (optS cfg s a).fs = none := by
    show (dispS cfg s a).fs = none; rw [dfs, hpfs]
  have hsocP : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := by
    intro hP; have e : (vOut cfg s a).socApplied = decide (socAppP cfg (preludeState cfg s a)
      (optS cfg s a) a) := rfl
    rw [e, decide_eq_false_iff_not] at hsoc; exact hsoc hP
  have hsrP : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := by
    intro hP; have e : (vOut cfg s a).srAdmitted = decide (srAdmP cfg (preludeState cfg s a)
      (optS cfg s a) a) := rfl
    rw [e, decide_eq_false_iff_not] at hsr; exact hsr hP
  have hkind : acceptKind cfg (optS cfg s a) a (vOut cfg s a) =
      if ZeroStep cfg (qsE a) then .zero
      else if (vOut cfg s a).v = .acceptF then .f else .h := by
    unfold acceptKind; rw [hsoc, hsr, hofs]; simp
  have hZ : ¬ ZeroStep cfg (qsE a) := by
    intro hZ'
    rw [hkind, ite_eq_left hZ'] at hk
    exact hz (by rw [hk]; rfl)
  rw [ite_eq_right hZ] at hkind
  rcases pipe_accept (cfg := cfg) (s₁ := preludeState cfg s a) (sO := optS cfg s a) (a := a) hacc
    with ⟨hk0, -⟩ | ⟨G, rc, hG, hGf, hj⟩
  · exfalso; unfold vOut at hkind; rw [hk0] at hkind; split_ifs at hkind
  have hGfull : G.full = false := by
    have hm' := (mirror_prelude (cfg := cfg) (a := a) hm).1
    rw [hpfs] at hm'
    rw [hGf]; show (dispS cfg s a).funnel.full = false; rw [dF]
    cases hfl : (preludeState cfg s a).funnel.full
    · rfl
    · rw [hfl] at hm'; simp at hm'
  change judge cfg.K G (vOut cfg s a).ctx = ((vOut cfg s a).v, rc, (vOut cfg s a).F) at hj
  obtain ⟨fo, fn, ho, hn, p, h1, h2, h3, h4, h5, hle, hcase⟩ :=
    judge_accept_cases hj hacc hGfull
  have hold := pipe_ctx_old (cfg := cfg) (s₁ := preludeState cfg s a) (sO := optS cfg s a) (a := a)
  have hnew := hrc.commitEv hPo
  change (vOut cfg s a).ctx.fOld.fin = some fo at h1
  change (vOut cfg s a).ctx.fNew.fin = some fn at h2
  change (vOut cfg s a).ctx.hOld.fin = some ho at h3
  change (vOut cfg s a).ctx.hNew.fin = some hn at h4
  change (vOut cfg s a).ctx.pred.fin = some p at h5
  have hfo : s.ev.f.fin = some fo := by
    have e : (vOut cfg s a).ctx.fOld = (optS cfg s a).ev.f := hold.1
    rw [e] at h1; rw [← hev, ← dev]; exact h1
  have hho : s.ev.h.fin = some ho := by
    have e : (vOut cfg s a).ctx.hOld = (preludeState cfg s a).ev.h := hold.2
    rw [e, hev] at h3; exact h3
  have eθ : (measV s.ev).θ = ho := measV_θ_of hho (hs.1 ho hho)
  have eφ : (measV s.ev).φ = fo := measV_φ_of hfo
  have hCev : ∀ h, a.evC.h.fin = some h → 0 ≤ h :=
    hrc.hnn a.evC (Or.inr (Or.inr (Or.inr (Or.inr (Or.inl rfl)))))
  have hfn : a.evC.f.fin = some fn := by rw [hnew.1]; exact h2
  have hhn : a.evC.h.fin = some hn := by rw [hnew.2]; exact h4
  have eθ' : (measV a.evC).θ = hn := measV_θ_of hhn (hCev hn hhn)
  have eφ' : (measV a.evC).φ = fn := measV_φ_of hfn
  have ep : (vOut cfg s a).ctx.pred.toR = p := by simp [Rd.toR, h5]
  have eG : G.τ = s.funnel.τ := by
    rw [hG]; show (dispS cfg s a).funnel.τ = _; rw [dF, hτ]
  obtain ⟨-, -, hβ, hκ, hδ⟩ := hPK
  have hΔo : (optS cfg s a).Δ = s.Δ := optS_frame.Δ
  simp only [commitState]
  rw [eθ, eφ, eθ', eφ', ep, hβ, hκ, hδ]
  refine ⟨?_, by rw [← eG]; exact hle, ?_, ?_⟩
  · rcases hcase with ⟨hv, -⟩ | ⟨hv, -⟩
    · left; rw [hk, hkind, ite_eq_left hv]
    · right; rw [hk, hkind, ite_eq_right (by rw [hv]; decide)]
  · rcases hcase with ⟨hv, hsw, harm, hF⟩ | ⟨hv, hsw, hpr, hF⟩
    · left
      refine ⟨by rw [hk, hkind, ite_eq_left hv], by nlinarith, by linarith, by rw [hF, eG]⟩
    · right
      refine ⟨by rw [hk, hkind, ite_eq_right (by rw [hv]; decide)], fun h' => hsw (by nlinarith),
        by rw [← eG]; exact hpr, by rw [hF, eG]⟩
  · rw [hΔo]; split_ifs
    · exact Or.inr rfl
    · exact Or.inl rfl

/-- A `judge` call that rejects with every reading finite: the published tests fail. -/
theorem judge_reject_tests {K : FunnelK} {F : FunnelSt} {c : JCtx} {fo fn ho hn p : ℝ}
    (h : (judge K F c).1 = .reject) (h1 : c.fOld.fin = some fo) (h2 : c.fNew.fin = some fn)
    (h3 : c.hOld.fin = some ho) (h4 : c.hNew.fin = some hn) (h5 : c.pred.fin = some p) :
    ¬ (hn ≤ F.τ ∧ ((K.δ * ho * ho ≤ p ∧ K.σA * p ≤ fo - fn) ∨
      (¬ K.δ * ho * ho ≤ p ∧ hn ≤ K.β * F.τ))) := by
  rintro ⟨hle, hc⟩
  unfold judge at h
  rw [h1, h2, h3, h4, h5] at h
  dsimp only at h
  split_ifs at h <;> simp at h <;> rcases hc with ⟨ha, hb⟩ | ⟨ha, hb⟩ <;> simp_all

/-- **One `REJECT_SHRINK` in the P5 regime** (X1, S:11790-11870): the routed answer has a step
(QP-15), the judged trial with its recorded readings fails the published funnel's tests (every
judged reading finite: `JudgedFin`), the projection is kept, and the radius halves off the floor.
CHANGED at the bounds re-pin, Part B (2026-12-18; review B3): the judge reads `mainCtx`'s `pred`,
the recorded `predT` (BX-7), so the conclusion reads `predT` and the routed answer `qsV`; `hq :
QP_14 O` dropped as unused.
MODEL statement. -/
theorem p5_reject {P : FunnelParams} (hPK : PK P cfg.K) (hs : HNN s)
    (h15 : QP_15 O) {rc : Cause} {el : Bool} {s' : DState σ}
    (h : MajorRef cfg O (.rejectShrink rc el) s (.cont s') a) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) (hreg : Regime5 cfg (.rejectShrink rc el) s a) :
    (∃ v, (qsV cfg s a).p = some v) ∧
    ¬ ((measV a.evT).θ ≤ s.funnel.τ ∧
      ((P.δ * (measV s.ev).θ ^ 2 ≤ a.predT.toR ∧
          (measV a.evT).φ ≤ (measV s.ev).φ + cfg.K.σA * -a.predT.toR) ∨
        (¬ P.δ * (measV s.ev).θ ^ 2 ≤ a.predT.toR ∧
          (measV a.evT).θ ≤ P.β * s.funnel.τ))) ∧
    proj s' = proj s ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ ¬ shrinkHitsFloor cfg.Δmin s.Δ := by
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  have hM := MajorAns.major ⟨ra, hok, hra, hrun⟩
  obtain ⟨-, hΔ, hfl⟩ := rejectShrink_frame hM
  obtain ⟨⟨hb2, -, -⟩, -, -, -, hsoc, hsr, -, hjf⟩ := hreg
  obtain ⟨hkf, hPo, hv, rfl⟩ := rej_shape hrun
  have hb : a.b2 = none := by
    rcases hb : a.b2 with _ | p
    · rfl
    · exact absurd ⟨hkf, by simp [hb]⟩ hb2
  have hpp := (prelude_proj hPK hs hkf).1 hst hW
  have hx : (preludeState cfg s a).x = s.x := congrArg (fun t => t.x.1) hpp
  have hev : (preludeState cfg s a).ev = s.ev := congrArg (fun t => t.x.2) hpp
  have hτ : (preludeState cfg s a).funnel.τ = s.funnel.τ := congrArg St.s hpp
  obtain ⟨dx, dev, dF, -⟩ := disp_clean (cfg := cfg) (s := s) hb
  -- the step (QP-15)
  have hstep : ∃ v, (qsE a).p = some v := by
    obtain ⟨⟨hPqp, hE, hstat⟩, -⟩ := hPo
    obtain ⟨-, hqp, hlad, -⟩ := hok
    unfold qsE at hstat ⊢
    split_ifs at hstat ⊢ with hh
    · have hs3 : a.s3 = false := by
        rcases hE with h' | h'
        · simp [h'] at hh
        · exact h'.1
      exact Option.isSome_iff_exists.mp (h15.2 _ _ _ (hlad ⟨hPqp, hh.1, hs3⟩) hh.2)
    · exact Option.isSome_iff_exists.mp (h15.1 _ _ (hqp hPqp) hstat)
  refine ⟨hstep, ?_, ?_, hΔ, hfl⟩
  · -- the rejection through the judge
    have hsocP : ¬ socAppP cfg (preludeState cfg s a) (optS cfg s a) a := by
      intro hP; have e : (vOut cfg s a).socApplied = decide (socAppP cfg (preludeState cfg s a)
        (optS cfg s a) a) := rfl
      rw [e, decide_eq_false_iff_not] at hsoc; exact hsoc hP
    have hsrP : ¬ srAdmP cfg (preludeState cfg s a) (optS cfg s a) a := by
      intro hP; have e : (vOut cfg s a).srAdmitted = decide (srAdmP cfg (preludeState cfg s a)
        (optS cfg s a) a) := rfl
      rw [e, decide_eq_false_iff_not] at hsr; exact hsr hP
    have hctx : (vOut cfg s a).ctx = mainCtx (preludeState cfg s a) (optS cfg s a) a := by
      show (verdictPipe cfg _ _ a).ctx = _
      rw [pipe_ctx, ite_eq_right hsrP, ite_eq_right hsocP]
    have hv1 : v1 cfg (preludeState cfg s a) (optS cfg s a) a = .reject := by
      have e : (vOut cfg s a).v = v1 cfg (preludeState cfg s a) (optS cfg s a) a := by
        show (verdictPipe cfg _ _ a).v = _
        rw [pipe_v, ite_eq_right hsrP]; exact ite_eq_right hsocP
      rw [← e]; exact hv
    have hf := firstV_of_v1_reject hv1
    have hZ : ¬ ZeroStep cfg (qsE a) := by
      intro hZ'
      unfold firstV at hf
      split_ifs at hf
    have hj : (judge cfg.K (optS cfg s a).funnel
        (mainCtx (preludeState cfg s a) (optS cfg s a) a)).1 = .reject := by
      unfold firstV at hf
      rw [ite_eq_right (fun h' => hZ h'.1), ite_eq_right hZ] at hf
      exact hf
    obtain ⟨f1, f2, f3, f4, f5⟩ := hjf rfl
    rw [hctx] at f1 f2 f3 f4 f5
    obtain ⟨fo, h1⟩ := Option.isSome_iff_exists.mp f1
    obtain ⟨fn, h2⟩ := Option.isSome_iff_exists.mp f2
    obtain ⟨ho, h3⟩ := Option.isSome_iff_exists.mp f3
    obtain ⟨hn, h4⟩ := Option.isSome_iff_exists.mp f4
    obtain ⟨p, h5⟩ := Option.isSome_iff_exists.mp f5
    have hrej := judge_reject_tests hj h1 h2 h3 h4 h5
    have hfo : s.ev.f.fin = some fo := by
      have e : (mainCtx (preludeState cfg s a) (optS cfg s a) a).fOld = (optS cfg s a).ev.f := rfl
      rw [e] at h1; rw [← hev, ← dev]; exact h1
    have hho : s.ev.h.fin = some ho := by
      have e : (mainCtx (preludeState cfg s a) (optS cfg s a) a).hOld =
        (preludeState cfg s a).ev.h := rfl
      rw [e, hev] at h3; exact h3
    have hfn : a.evT.f.fin = some fn := h2
    have hhn : a.evT.h.fin = some hn := h4
    have hp : a.predT.fin = some p := h5
    have hTn : ∀ h, a.evT.h.fin = some h → 0 ≤ h := hrc.hnn a.evT (Or.inl rfl)
    have eθ : (measV s.ev).θ = ho := measV_θ_of hho (hs.1 ho hho)
    have eφ : (measV s.ev).φ = fo := measV_φ_of hfo
    have eθ' : (measV a.evT).θ = hn := measV_θ_of hhn (hTn hn hhn)
    have eφ' : (measV a.evT).φ = fn := measV_φ_of hfn
    have ep : a.predT.toR = p := by simp [Rd.toR, hp]
    have eτ : (optS cfg s a).funnel.τ = s.funnel.τ := by
      show (dispS cfg s a).funnel.τ = _; rw [dF, hτ]
    obtain ⟨-, -, hβ, -, hδ⟩ := hPK
    rw [eθ, eφ, eθ', eφ', ep, hβ, hδ, ← eτ]
    rintro ⟨hle, hc⟩
    refine hrej ⟨hle, ?_⟩
    rcases hc with ⟨h1', h2'⟩ | ⟨h1', h2'⟩
    · exact Or.inl ⟨by nlinarith, by linarith⟩
    · exact Or.inr ⟨fun h' => h1' (by nlinarith), h2'⟩
  · -- the projection is kept
    have hFτ : (vOut cfg s a).F.τ = (optS cfg s a).funnel.τ :=
      pipe_tau_of_ne (s₁ := preludeState cfg s a) (sO := optS cfg s a) (by
        show (vOut cfg s a).v ≠ _; rw [hv]; decide)
    show (⟨((contState (shrinkState cfg s a) a).x, (contState (shrinkState cfg s a) a).ev),
      (contState (shrinkState cfg s a) a).funnel.τ⟩ : St (Pt σ) ℝ) = ⟨(s.x, s.ev), s.funnel.τ⟩
    simp only [contState, shrinkState, rejS, hFτ]
    show (⟨((dispS cfg s a).x, (dispS cfg s a).ev), (dispS cfg s a).funnel.τ⟩ : St (Pt σ) ℝ) = _
    rw [dx, dev, dF, hx, hev, hτ]

/-- A requester's continuing outcome keeps the requester's radius or restarts it (RS-8). -/
theorem resto_cont_Δ {q : DState σ} {cand : Option (Vec σ.n)} {res : RestoResult σ}
    {arm : FinishArm} {s' : DState σ} (hR : Resto cfg O q cand res)
    (ho : restoOutcome a arm res = .cont s') : s'.Δ = q.Δ ∨ s'.Δ = restartRadius cfg := by
  obtain ⟨o₁, o₂, he, -⟩ := hR
  obtain ⟨q', rfl, rfl⟩ := restoOutcome_cont ho
  have := restoStep_Δ (cfg := cfg) (q := q) (o₁ := o₁) (o₂ := o₂)
  rw [he] at this
  exact this

/-- A resumed major keeps the radius or restarts it (RS-8, S:8484). -/
theorem resume_radius {c : Leaf} {s' : DState σ} (hM : Major cfg O c s (.cont s'))
    (hc : c.resumes = true) : s'.Δ = s.Δ ∨ s'.Δ = restartRadius cfg := by
  generalize ho : Outcome.cont s' = o at hM
  cases hM with
  | ladderRestoration _ a res hok hP heg hs3 hU hE1 hff hR =>
    rw [← (dispS_frame (cfg := cfg) (s := s) (a := a)).Δ]; exact resto_cont_Δ hR ho.symm
  | routedRestoration _ a nr res hok hP hRO hNF hfe hff hR =>
    rw [← (routedState_frame (cfg := cfg) (s := s) (a := a)).Δ]; exact resto_cont_Δ hR ho.symm
  | floorRestoration _ a res hok hP hv hfl hfe hR =>
    rw [← (rejS_frame (cfg := cfg) (s := s) (a := a)).Δ]; exact resto_cont_Δ hR ho.symm
  | restoreVerdict _ a why res hok hP hv hwhy hR =>
    rw [← (optS_frame (cfg := cfg) (s := s) (a := a)).Δ]; exact resto_cont_Δ (q := { optS cfg s a with funnel := (vOut cfg s a).F }) hR ho.symm
  | _ => simp [Leaf.resumes] at hc

/-- **The radius invariant is preserved by every continuing major** (the FP-18 [R] write census
with the snapshot tracked): the radius and the armed snapshot's radius stay finite and in
`[Δmin, Δmax]` when `Δinit` is finite. MODEL statement. -/
theorem radInv_major (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤) {c : Leaf}
    {s' : DState σ} (hs : RadInv cfg s) (hM : Major cfg O c s (.cont s')) : RadInv cfg s' := by
  obtain ⟨a, ra, -, hra, hrun⟩ := runMajor_complete hM
  rcases cont_shape hra hrun with ⟨-, -, r, hr, hRB, rfl⟩ |
      ⟨-, -, ⟨-, r, hr, hRB, rfl⟩ | ⟨hst, hw⟩ | ⟨hres, -, -, -, -, -, -, -, -, -, -, -, -, -, h5, -⟩ |
        ⟨-, hw⟩⟩
  · obtain ⟨r', hr', -, hfl⟩ := hRB
    rw [hr] at hr'; cases hr'
    exact ⟨radOK_shrunk hv (hs.2 r hr) hfl, fun r' h => by cases h⟩
  · obtain ⟨r', hr', -, hfl⟩ := hRB
    rw [hr] at hr'; cases hr'
    have hr0 : s.rollback = some r := by
      rw [buildState_rollback] at hr
      rcases preludeState_rollback (cfg := cfg) (s := s) (a := a) with e | e
      · rw [← e]; exact hr
      · rw [e] at hr; cases hr
    exact ⟨radOK_shrunk hv (hs.2 r hr0) hfl, fun r' h => by cases h⟩
  · refine ⟨?_, fun r' h => by rw [hw.rb] at h; cases h⟩
    rcases hst with hl | hl | hl | hl
    · rcases stay_step hM (Or.inl hl) with ⟨hfl, hΔ, -⟩ | ⟨hfl, hΔ, -⟩ | ⟨hΔ, -⟩
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact hs.1
    · rcases stay_step hM (Or.inr (Or.inl hl)) with ⟨hfl, hΔ, -⟩ | ⟨hfl, hΔ, -⟩ | ⟨hΔ, -⟩
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact hs.1
    · rcases stay_step hM (Or.inr (Or.inr hl)) with ⟨hfl, hΔ, -⟩ | ⟨hfl, hΔ, -⟩ | ⟨hΔ, -⟩
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact radOK_shrunk hv hs.1 hfl
      · rw [hΔ]; exact hs.1
    · rw [Leaf.eq_eqbHandoffZero hl] at hM
      rw [(eqbHandoffZero_frame hM).1]; exact hs.1
  · refine ⟨?_, fun r' h => by rw [h5] at h; cases h⟩
    rcases resume_radius hM hres with e | e
    · rw [e]; exact hs.1
    · rw [e]; exact radOK_restart hv hΔinit
  · obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F, rfl, -, -, hΔ, -⟩ := hw
    have hΔs : sPre.Δ = s.Δ := hΔ.trans dispS_frame.Δ
    refine ⟨?_, fun r' h => ?_⟩
    · simp only [commitState]
      split_ifs
      · rw [hΔs]; exact (radOK_grow hv hs.1).1
      · rw [hΔs]; exact hs.1
    · simp only [commitState, Option.some.injEq] at h
      rw [← h]; show RadOK cfg sPre.Δ; rw [hΔs]; exact hs.1

/-- The radius invariant through a continuing major given by its answers. -/
theorem radInv_step (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤) {c : Leaf}
    {s' : DState σ} (hs : RadInv cfg s) (h : MajorAns cfg O c s (.cont s') a) : RadInv cfg s' :=
  radInv_major hv hΔinit hs (h.major)

/-- **The radius invariant on every reachable state** when `Δinit` is finite. MODEL statement. -/
theorem radInv_reach {s₀ s : DState σ} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤)
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) : RadInv cfg s := by
  induction hr with
  | refl => exact radInv_init hv hΔinit h0
  | tail _ hst ih =>
    obtain ⟨c, hc⟩ := hst
    exact radInv_major hv hΔinit ih hc

/-- In the P5 regime, at a started major with no revert, no exceptional class fires. -/
theorem regime5_clean {c : Leaf} (hreg : Regime5 cfg c s a) (hst : s.started = true)
    (hW : ¬ WdRev cfg s a) : ∀ e, ¬ ExcAt cfg c s a e := by
  intro e
  cases e
  · rintro ⟨-, h⟩; rw [hst] at h; cases h
  · exact hW
  · rintro ⟨hkf, -, hb⟩; exact hreg.1.1 ⟨hkf, hb⟩
  · exact hreg.1.2.2
  · exact hreg.1.2.1
  · exact hreg.2.1

/-- **One stay in the P5 regime** (X1, F2, E1, Z0): the projection is kept, and the radius is
kept unless the leaf is `REJECT_SHRINK` (the shrink rungs are outside the regime). MODEL
statement. -/
theorem p5_stay {P : FunnelParams} (hPK : PK P cfg.K) (hr : RS_22 O)
    (hs : HNN s) (hm : Mirror s) {c : Leaf} {s' : DState σ} (h : MajorRef cfg O c s (.cont s') a)
    (hst : s.started = true) (hW : ¬ WdRev cfg s a) (hreg : Regime5 cfg c s a)
    (hc : c.commits = false) (hres : c.resumes = false) :
    proj s' = proj s ∧ (c.label = .REJECT_SHRINK ∨ s'.Δ = s.Δ) := by
  refine ⟨(sr2_major hPK hr hs hm h (regime5_clean hreg hst hW)).2.2 hc hres, ?_⟩
  have hM := h.1.major
  obtain ⟨⟨ra, -, hra, hrun⟩, -⟩ := h
  rcases cont_shape hra hrun with ⟨-, hl, -⟩ | ⟨-, -, ⟨hl, -⟩ | ⟨hl, -⟩ | ⟨h', -⟩ | ⟨h', -⟩⟩
  · exact absurd (by rw [hl]; rfl) hreg.2.1
  · exact absurd (by rw [hl]; rfl) hreg.2.1
  · rcases hl with hl | hl | hl | hl
    · exact Or.inl hl
    · obtain ⟨r, rp, rfl⟩ := Leaf.eq_routedRung hl
      have hr' : r ≠ .shrink := fun he => (hreg.2.2.2.2.2.2.1 rp).2 (by rw [he])
      right; rw [(rung_step hM (Or.inr ⟨rp, rfl⟩)).2.2.1, ite_eq_right hr']
    · obtain ⟨r, rfl⟩ := Leaf.eq_ladderRung hl
      have hr' : r ≠ .shrink := fun he => (hreg.2.2.2.2.2.2.1 false).1 (by rw [he])
      right; rw [(rung_step hM (Or.inl rfl)).2.2.1, ite_eq_right hr']
    · rw [Leaf.eq_eqbHandoffZero hl] at hM
      exact Or.inr (eqbHandoffZero_frame hM).1
  · rw [hres] at h'; cases h'
  · rw [hc] at h'; cases h'

end Major5

/-! ## 4. Run-level facts -/

/-- **The stretch split** (combinatorics): the indices `[K₀, N)` split into consecutive stretches,
each ending at the first `isEnd` index, followed by a tail with no `isEnd` index. -/
theorem stretch_split (isEnd : ℕ → Prop) (K₀ N : ℕ) (hKN : K₀ ≤ N) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      (∀ j < M, isEnd (ι (j + 1) - 1)) ∧
      (∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → ¬ isEnd k) ∧
      (∀ k, ι M ≤ k → k < N → ¬ isEnd k) := by
  induction N, hKN using Nat.le_induction with
  | base =>
    exact ⟨0, fun _ => K₀, rfl, le_rfl, fun j hj => absurd hj (by omega),
      fun j hj => absurd hj (by omega), fun j hj => absurd hj (by omega),
      fun k h1 h2 => by simp only at h1; omega⟩
  | succ n hn ih =>
    obtain ⟨M, ι, h0, hM, hmono, hend, hmid, htail⟩ := ih
    by_cases he : isEnd n
    · refine ⟨M + 1, fun j => if j = M + 1 then n + 1 else ι j, by simp [h0], by simp,
        fun j hj => ?_, fun j hj => ?_, fun j hj k h1 h2 => ?_, fun k h1 h2 => ?_⟩
      · rcases Nat.lt_or_ge j M with h | h
        · simp only [show j ≠ M + 1 by omega, show j + 1 ≠ M + 1 by omega, ↓reduceIte]
          exact hmono j h
        · have : j = M := by omega
          subst this; simp only [show j ≠ j + 1 by omega, ↓reduceIte]; omega
      · rcases Nat.lt_or_ge j M with h | h
        · simp only [show j + 1 ≠ M + 1 by omega, ↓reduceIte]; exact hend j h
        · have : j = M := by omega
          subst this; simpa using he
      · rcases Nat.lt_or_ge j M with h | h
        · simp only [show j ≠ M + 1 by omega, show j + 1 ≠ M + 1 by omega, ↓reduceIte] at h1 h2
          exact hmid j h k h1 h2
        · have : j = M := by omega
          subst this
          simp only [show j ≠ j + 1 by omega, ↓reduceIte] at h1 h2
          exact htail k h1 (by omega)
      · simp only [↓reduceIte] at h1; omega
    · refine ⟨M, ι, h0, by omega, hmono, hend, hmid, fun k h1 h2 => ?_⟩
      rcases Nat.lt_or_ge k n with h | h
      · exact htail k h1 h
      · have : k = n := by omega
        subst this; exact he

/-- The invariants along a one-solve run: the mirror, `HNN`, the radius invariant. -/
theorem p5_run_inv {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ} {leaf : ℕ → Leaf}
    {ans : ℕ → Ans σ} {N : ℕ} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤)
    (hr : RS_22 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k < N, MajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k)) :
    ∀ k ≤ N, Mirror (seq k) ∧ HNN (seq k) ∧ RadInv cfg (seq k) := by
  intro k hk
  induction k with
  | zero =>
    refine ⟨?_, hnn0, radInv_init hv hΔinit h0⟩
    have hfs := h0.2.2.2.2.2.2.2.2.1
    have hfull := h0.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2
    simp [Mirror, hfs, hfull]
  | succ k ih =>
    obtain ⟨hm, hn, hR⟩ := ih (by omega)
    exact ⟨mirror_step hm ((hrun k (by omega)).1.major), hnn_step hr hn (hrun k (by omega)),
      radInv_step hv hΔinit hR (hrun k (by omega)).1⟩

/-- The funnel's f-type test, unfolded. -/
theorem fStep_unfold (P : FunnelParams) {X : Type} (η : ℝ) (D : LSData X) (st : St X ℝ)
    (α : ℝ) : FStep (P.strategy P.klvUpdate) η D st α ↔
      (trialM D st α).θ ≤ st.s ∧ P.δ * (curM D st).θ ^ 2 ≤ -D.model st.x α ∧
        (trialM D st α).φ ≤ (curM D st).φ + η * D.model st.x α := Iff.rfl

/-- The funnel's h-type test, unfolded. -/
theorem hStep_unfold (P : FunnelParams) {X : Type} (D : LSData X) (st : St X ℝ) (α : ℝ) :
    HStep (P.strategy P.klvUpdate) D st α ↔
      (trialM D st α).θ ≤ st.s ∧ ¬ P.δ * (curM D st).θ ^ 2 ≤ -D.model st.x α ∧
        (trialM D st α).θ ≤ P.β * st.s := Iff.rfl

/-- The classification of an end leaf. -/
def kindOf (c : Leaf) : StepKind :=
  if c = .accept .f .commit then .fStep else if c = .accept .h .commit then .hStep else .restore

/-- `kindOf` is `fStep` exactly at `ACCEPT/F·COMMIT`. -/
theorem kindOf_f (c : Leaf) : kindOf c = .fStep ↔ c = .accept .f .commit := by
  unfold kindOf; split_ifs with h1 h2 <;> simp_all

/-- `kindOf` is `hStep` exactly at `ACCEPT/H·COMMIT`. -/
theorem kindOf_h (c : Leaf) : kindOf c = .hStep ↔ c = .accept .h .commit := by
  unfold kindOf; split_ifs with h1 h2 <;> simp_all

/-- `kindOf` is `restore` off the two plain commits. -/
theorem kindOf_r (c : Leaf) :
    kindOf c = .restore ↔ c ≠ .accept .f .commit ∧ c ≠ .accept .h .commit := by
  unfold kindOf; split_ifs with h1 h2 <;> simp_all

/-! ## 5. P5'a: the finite-run extraction -/

/-- **P5'a: the finite-run extraction** (no budget lift). On one solve of `N` continuing majors,
from `K₀ ≥ 1` on, with no watchdog revert and in the regime `Regime5`, the stays split the run into
stretches ended by a commit or a resume; the erased points `ι j` form a finite classified run of
the published funnel at every conforming trial map, classified by the end leaf, with: the
start-radius floor `Δmin ≤ Δstart` (L5), the UNGATED ladder (every rung below the committed one
was judged and rejected; it implies the gated L6 at every `μ₆ > 0`), the carry-forward
`Δ_j ≤ Δstart_{j+1}` after a commit, and at most `maxEntries` resumes. A conforming map exists.
This is `sr2_prefix` (one solve, a fixed budget) with the ladder bookkeeping; under `Regime5`
there is no undo, so the erasure removes stays only.

**What the erased points are** (exported since correction 4 of 2026-12-18): the last major
`ι (j + 1) - 1` of each stretch commits or resumes; every other major of `[K₀, N)` (the non-final
majors of each stretch, and the majors of `[ι M, N)`) is a stay, commits and resumes neither, and
keeps `proj` (the point and the width); and `proj (seq (ι M)) = proj (seq N)`. So the majors of
`[K₀, N)` that commit or resume are exactly the `M` end majors.

CONDITIONAL SCHEMA (PROCESS rule 3) on `PK`, QP-15, RS-22, `RefConform` and `Regime5`
([I], pending `P5-RG5-CENSUS`). The theorem fixes the trial map only at the tried radii; a
consumer's L-rows are read only there (`SqpDriverP5Count`). Corrections 1-3 of 2026-12-17
(`JudgedFin` in `Regime5`, `h15`, `hKN`); correction 4 of 2026-12-18 (the exported stays and
stretch ends; REVIEWED 2026-12-18 by check; rider of the 2026-12-18 witness review). Tolerance gaps: ℝ width
(FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`, exact ℝ halving (FP-1); the trial-family reading of the radius; `σA = η` (H1); `FunnelStrategy` only;
production build only. -/
theorem extract_prefix {P : FunnelParams} {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N K₀ : ℕ} (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤)
    (hPK : PK P cfg.K) (hr : RS_22 O) (h15 : QP_15 O) (h0 : Init cfg (seq 0))
    (hnn0 : HNN (seq 0))
    (hrun : ∀ k < N, MajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hK : 1 ≤ K₀) (hKN : K₀ ≤ N) (hwd : ∀ k, K₀ ≤ k → k < N → ¬ WdRev cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → k < N → Regime5 cfg (leaf k) (seq k) (ans k)) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      proj (seq (ι M)) = proj (seq N) ∧
      ((∀ j < M, (endLeaf leaf ι j).commits = true ∨ (endLeaf leaf ι j).resumes = true) ∧
        (∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → (leaf k).commits = false ∧
          (leaf k).resumes = false ∧ proj (seq (k + 1)) = proj (seq k)) ∧
        (∀ k, ι M ≤ k → k < N → (leaf k).commits = false ∧ (leaf k).resumes = false ∧
          proj (seq (k + 1)) = proj (seq k))) ∧
      (∃ T, TrialConformN cfg seq leaf ans ι M T) ∧
      ∀ T : TrialMap σ, TrialConformN cfg seq leaf ans ι M T →
      ∃ R : CritPrefix P cfg.K.σA T.toCrit M,
        (∀ j ≤ M, R.seq j = ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩) ∧
        (∀ j < M, (R.kind j = .fStep ↔ endLeaf leaf ι j = .accept .f .commit) ∧
          (R.kind j = .hStep ↔ endLeaf leaf ι j = .accept .h .commit) ∧
          (R.kind j = .restore ↔ (endLeaf leaf ι j).resumes = true)) ∧
        (∀ j < M, cfg.Δmin ≤ R.Δstart j) ∧
        (∀ j < M, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,
          ¬ Acceptable (P.strategy P.klvUpdate) cfg.K.σA T.toCrit.toLS (R.seq j)
            (R.Δstart j * (1 / 2) ^ i)) ∧
        (∀ j, j + 1 < M → R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧
        ((Finset.range M).filter (fun j => R.kind j = .restore)).card ≤ cfg.maxEntries := by
  have hinv := p5_run_inv hv hΔinit hr h0 hnn0 hrun
  have hstart : ∀ k, 1 ≤ k → k ≤ N → (seq k).started = true :=
    started_after_first h0 (fun k hk => (hrun k hk).1)
  -- the per-major facts on the regime
  have hcom : ∀ k, K₀ ≤ k → k < N → (leaf k).commits = true → _ := fun k hk hkN hc =>
    p5_commit hPK (hinv k hkN.le).2.1 (hinv k hkN.le).1 (hrun k hkN)
      (hstart k (by omega) hkN.le) (hwd k hk hkN) (hreg k hk hkN) hc
  have hsty : ∀ k, K₀ ≤ k → k < N → (leaf k).commits = false → (leaf k).resumes = false →
      proj (seq (k + 1)) = proj (seq k) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (seq (k + 1)).Δ = (seq k).Δ) := fun k hk hkN hc hs =>
    p5_stay hPK hr (hinv k hkN.le).2.1 (hinv k hkN.le).1 (hrun k hkN)
      (hstart k (by omega) hkN.le) (hwd k hk hkN) (hreg k hk hkN) hc hs
  have hres : ∀ k, K₀ ≤ k → k < N → (leaf k).resumes = true →
      ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1))) := fun k hk hkN hs =>
    (sr2_major hPK hr (hinv k hkN.le).2.1 (hinv k hkN.le).1 (hrun k hkN)
      (regime5_clean (hreg k hk hkN) (hstart k (by omega) hkN.le) (hwd k hk hkN))).2.1 hs
  have hrej : ∀ k, K₀ ≤ k → k < N → (leaf k).label = .REJECT_SHRINK →
      (∃ v, (qsV cfg (seq k) (ans k)).p = some v) ∧
      ¬ ((measV (ans k).evT).θ ≤ (seq k).funnel.τ ∧
        ((P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).φ ≤ (measV (seq k).ev).φ + cfg.K.σA * -(ans k).predT.toR) ∨
          (¬ P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).θ ≤ P.β * (seq k).funnel.τ))) ∧
      (seq (k + 1)).Δ = shrunk cfg.Δmax (seq k).Δ ∧ ¬ shrinkHitsFloor cfg.Δmin (seq k).Δ := by
    intro k hk hkN hl
    obtain ⟨rc, el, he⟩ := Leaf.eq_rejectShrink hl
    have hrk := hrun k hkN
    have hrg := hreg k hk hkN
    rw [he] at hrk hrg
    obtain ⟨h1, h2, -, h4, h5⟩ := p5_reject hPK (hinv k hkN.le).2.1 h15 hrk
      (hstart k (by omega) hkN.le) (hwd k hk hkN) hrg
    exact ⟨h1, h2, h4, h5⟩
  let isEnd : ℕ → Prop := fun k => (leaf k).commits = true ∨ (leaf k).resumes = true
  obtain ⟨M, ι, hι0, hιM, hmono, hend, hmid, htail⟩ := stretch_split isEnd K₀ N hKN
  have hιle : ∀ i j, i ≤ j → j ≤ M → ι i ≤ ι j := by
    intro i j hij hjM
    induction j, hij using Nat.le_induction with
    | base => exact le_rfl
    | succ j hij ih => exact le_trans (ih (by omega)) (hmono j (by omega)).le
  have hιK : ∀ j ≤ M, K₀ ≤ ι j := fun j hj => hι0 ▸ hιle 0 j (Nat.zero_le _) hj
  have hιN : ∀ j ≤ M, ι j ≤ N := fun j hj => le_trans (hιle j M hj le_rfl) hιM
  have hst_in : ∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) →
      (leaf k).commits = false ∧ (leaf k).resumes = false := by
    intro j hj k h1 h2
    have := hmid j hj k h1 h2
    simp only [isEnd, not_or, Bool.not_eq_true] at this; exact this
  have hkN : ∀ j < M, ∀ k, k < ι (j + 1) → k < N := fun j hj k hk =>
    lt_of_lt_of_le hk (hιN (j + 1) hj)
  have hconst : ∀ j < M, ∀ k, ι j ≤ k → k < ι (j + 1) → proj (seq k) = proj (seq (ι j)) := by
    intro j hj k h1 h2
    induction k, h1 using Nat.le_induction with
    | base => rfl
    | succ k hk ih =>
      obtain ⟨hc, hs⟩ := hst_in j hj k hk h2
      rw [(hsty k (le_trans (hιK j hj.le) hk) (hkN j hj k (by omega)) hc hs).1]
      exact ih (by omega)
  have htailc : ∀ k, ι M ≤ k → k ≤ N → proj (seq k) = proj (seq (ι M)) := by
    intro k h1 h2
    induction k, h1 using Nat.le_induction with
    | base => rfl
    | succ k hk ih =>
      have hne := htail k hk (by omega)
      simp only [isEnd, not_or, Bool.not_eq_true] at hne
      rw [(hsty k (le_trans (hιK M le_rfl) hk) (by omega) hne.1 hne.2).1]
      exact ih (by omega)
  have he1 : ∀ j < M, ι (j + 1) - 1 + 1 = ι (j + 1) := fun j hj => by
    have := hmono j hj; omega
  have heK : ∀ j < M, ι j ≤ ι (j + 1) - 1 := fun j hj => by have := hmono j hj; omega
  let rad : ℕ → ℝ := fun k => WithTop.untopD 0 (seq k).Δ
  have hrad : ∀ k ≤ N, (seq k).Δ = ((rad k : ℝ) : Radius) ∧ cfg.Δmin ≤ rad k ∧
      ((rad k : ℝ) : Radius) ≤ cfg.Δmax := by
    intro k hk
    obtain ⟨x, hx, h1, h2⟩ := (hinv k hk).2.2.1
    have : rad k = x := by simp only [rad, hx, WithTop.untopD_coe]
    rw [this]; exact ⟨hx, h1, h2⟩
  have hrad_stay : ∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) →
      ((leaf k).label = .REJECT_SHRINK ∧ rad (k + 1) = rad k * (1 / 2)) ∨
        ((leaf k).label ≠ .REJECT_SHRINK ∧ rad (k + 1) = rad k) := by
    intro j hj k h1 h2
    have hk0 := le_trans (hιK j hj.le) h1
    have hkN' := hkN j hj k (by omega)
    obtain ⟨hc, hs⟩ := hst_in j hj k h1 h2
    by_cases hl : (leaf k).label = .REJECT_SHRINK
    · left; refine ⟨hl, ?_⟩
      have e := (hrej k hk0 hkN' hl).2.2.1
      rw [(hrad k hkN'.le).1, shrunk_coe, (hrad (k + 1) hkN').1] at e
      exact WithTop.coe_injective e
    · right; refine ⟨hl, ?_⟩
      have e := ((hsty k hk0 hkN' hc hs).2.resolve_left hl)
      rw [(hrad k hkN'.le).1, (hrad (k + 1) hkN').1] at e; exact WithTop.coe_injective e
  have hrad_pos : ∀ k ≤ N, 0 < rad k := fun k hk => lt_of_lt_of_le hv.1 (hrad k hk).2.1
  have hrad_anti : ∀ j < M, ∀ k₁ k₂, ι j ≤ k₁ → k₁ ≤ k₂ → k₂ < ι (j + 1) → rad k₂ ≤ rad k₁ := by
    intro j hj k₁ k₂ h1 h12 h2
    induction k₂, h12 using Nat.le_induction with
    | base => exact le_rfl
    | succ k hk ih =>
      have := ih (by omega)
      have hp := hrad_pos k (by have := hkN j hj k (by omega); omega)
      rcases hrad_stay j hj k (le_trans h1 hk) h2 with ⟨-, e⟩ | ⟨-, e⟩ <;> rw [e] <;> nlinarith
  let Cons : ℕ → Prop := fun k => (leaf k).label = .REJECT_SHRINK ∨ (leaf k).commits = true
  have huniq : ∀ j < M, ∀ k k', ι j ≤ k → k < ι (j + 1) → ι j ≤ k' → k' < ι (j + 1) →
      Cons k → Cons k' → rad k = rad k' → k = k' := by
    have key : ∀ j < M, ∀ k k', ι j ≤ k → k < k' → k' < ι (j + 1) → Cons k → rad k' < rad k := by
      intro j hj k k' h1 hlt h2 hc
      have hstay := hst_in j hj k h1 (by omega)
      have hl : (leaf k).label = .REJECT_SHRINK := hc.resolve_right (by rw [hstay.1]; simp)
      rcases hrad_stay j hj k h1 (by omega) with ⟨-, e⟩ | ⟨hn, -⟩
      · have h3 := hrad_anti j hj (k + 1) k' (by omega) hlt h2
        have hp := hrad_pos k (by have := hkN j hj k (by omega); omega)
        rw [e] at h3; linarith
      · exact absurd hl hn
    intro j hj k k' h1 h2 h1' h2' hc hc' he
    rcases lt_trichotomy k k' with hlt | heq | hgt
    · exact absurd he (key j hj k k' h1 hlt h2' hc).ne'
    · exact heq
    · exact absurd he (key j hj k' k h1' hgt h2 hc').ne
  have hcomL : ∀ k, (leaf k).commits = true → (leaf k).label ≠ .REJECT_SHRINK := by
    intro k hc hl
    obtain ⟨rc, el, he⟩ := Leaf.eq_rejectShrink hl
    rw [he] at hc; simp [Leaf.commits] at hc
  -- the conforming map built from the run
  let dflt : Pt σ := ((seq 0).x, (seq 0).ev)
  let trialVal : ℕ → Pt σ := fun k =>
    if (leaf k).label = .REJECT_SHRINK then
      (xTrialB σ (ans k).zeroed (seq k).x ((qsV cfg (seq k) (ans k)).p.getD 0), (ans k).evT)
    else (proj (seq (k + 1))).x
  let predVal : ℕ → ℝ := fun k =>
    if (leaf k).label = .REJECT_SHRINK then (ans k).predT.toR
    else (vOut cfg (seq k) (ans k)).ctx.pred.toR
  let pick : ℕ → ℝ → Option ℕ := fun j r =>
    if h : ∃ k, ι j ≤ k ∧ k < ι (j + 1) ∧ (seq k).Δ = (r : Radius) ∧ Cons k then
      some (Classical.choose h) else none
  let T₀ : TrialMap σ :=
    ⟨fun j r => (pick j r).elim dflt trialVal, fun j r => (pick j r).elim 0 predVal,
      fun _ => 0, fun _ => le_rfl⟩
  have hpick : ∀ j < M, ∀ k, ι j ≤ k → k < ι (j + 1) → Cons k → pick j (rad k) = some k := by
    intro j hj k h1 h2 hc
    have hex : ∃ k', ι j ≤ k' ∧ k' < ι (j + 1) ∧ (seq k').Δ = ((rad k : ℝ) : Radius) ∧ Cons k' :=
      ⟨k, h1, h2, (hrad k (hkN j hj k h2).le).1, hc⟩
    simp only [pick, hex, ↓reduceDIte, Option.some.injEq]
    obtain ⟨a1, a2, a3, a4⟩ := Classical.choose_spec hex
    have e : rad (Classical.choose hex) = rad k := by
      rw [(hrad _ (hkN j hj _ a2).le).1] at a3; exact WithTop.coe_injective a3
    exact huniq j hj _ k a1 a2 h1 h2 a4 hc e
  have hconf₀ : ∀ j < M, ConformAt cfg seq leaf ans ι T₀ j := by
    intro j hj k h1 h2 r hr
    have hk0 : K₀ ≤ k := le_trans (hιK j hj.le) h1
    have hkN' := hkN j hj k h2
    have hrk : r = rad k := by rw [(hrad k hkN'.le).1] at hr; exact (WithTop.coe_injective hr).symm
    subst hrk
    refine ⟨fun hl => ?_, fun hc => ?_⟩
    · obtain ⟨v, hv⟩ := (hrej k hk0 hkN' hl).1
      refine ⟨v, hv, ?_, ?_⟩
      · show (pick j (rad k)).elim dflt trialVal = _
        rw [hpick j hj k h1 h2 (Or.inl hl)]
        simp only [Option.elim, trialVal, hl, ↓reduceIte, hv, Option.getD_some]
      · show (pick j (rad k)).elim 0 predVal = _
        rw [hpick j hj k h1 h2 (Or.inl hl)]
        simp only [Option.elim, predVal, hl, ↓reduceIte]
    · have hl := hcomL k hc
      refine ⟨?_, ?_⟩
      · show (pick j (rad k)).elim dflt trialVal = _
        rw [hpick j hj k h1 h2 (Or.inr hc)]
        simp only [Option.elim, trialVal, hl, ↓reduceIte]
      · show (pick j (rad k)).elim 0 predVal = _
        rw [hpick j hj k h1 h2 (Or.inr hc)]
        simp only [Option.elim, predVal, hl, ↓reduceIte]
  have hstays : (∀ j < M, (endLeaf leaf ι j).commits = true ∨ (endLeaf leaf ι j).resumes = true) ∧
      (∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → (leaf k).commits = false ∧
        (leaf k).resumes = false ∧ proj (seq (k + 1)) = proj (seq k)) ∧
      (∀ k, ι M ≤ k → k < N → (leaf k).commits = false ∧ (leaf k).resumes = false ∧
        proj (seq (k + 1)) = proj (seq k)) := by
    refine ⟨fun j hj => hend j hj, fun j hj k h1 h2 => ?_, fun k h1 h2 => ?_⟩
    · obtain ⟨hc, hs⟩ := hst_in j hj k h1 h2
      exact ⟨hc, hs, (hsty k (le_trans (hιK j hj.le) h1) (hkN j hj k (by omega)) hc hs).1⟩
    · have hne := htail k h1 h2
      simp only [isEnd, not_or, Bool.not_eq_true] at hne
      exact ⟨hne.1, hne.2, (hsty k (le_trans (hιK M le_rfl) h1) h2 hne.1 hne.2).1⟩
  refine ⟨M, ι, hι0, hιM, hmono, (htailc N hιM le_rfl).symm, hstays, ⟨T₀, hconf₀⟩,
    fun T hT => ?_⟩
  -- the end major of each stretch
  have hE : ∀ j < M, K₀ ≤ ι (j + 1) - 1 ∧ ι (j + 1) - 1 < N ∧ ι (j + 1) - 1 + 1 = ι (j + 1) ∧
      proj (seq (ι (j + 1) - 1)) = proj (seq (ι j)) ∧
      ((leaf (ι (j + 1) - 1)).commits = true ∨ (leaf (ι (j + 1) - 1)).resumes = true) := by
    intro j hj
    have h1 := heK j hj
    have h2 := he1 j hj
    exact ⟨le_trans (hιK j hj.le) h1, hkN j hj _ (by omega), h2,
      hconst j hj _ h1 (by omega), hend j hj⟩
  have hconfE : ∀ j < M, (leaf (ι (j + 1) - 1)).commits = true →
      T.trial j (rad (ι (j + 1) - 1)) = (proj (seq (ι (j + 1)))).x ∧
        T.pred j (rad (ι (j + 1) - 1)) =
          (vOut cfg (seq (ι (j + 1) - 1)) (ans (ι (j + 1) - 1))).ctx.pred.toR := by
    intro j hj hc
    obtain ⟨-, hN', h2, -, -⟩ := hE j hj
    have := (hT j hj (ι (j + 1) - 1) (heK j hj) (by omega) _ (hrad _ hN'.le).1).2 hc
    rw [h2] at this; exact this
  let kindF : ℕ → StepKind := fun j => kindOf (endLeaf leaf ι j)
  have hkf : ∀ j, kindF j = .fStep ↔ endLeaf leaf ι j = .accept .f .commit := fun j => kindOf_f _
  have hkh : ∀ j, kindF j = .hStep ↔ endLeaf leaf ι j = .accept .h .commit := fun j => kindOf_h _
  have hkr : ∀ j < M, kindF j = .restore ↔ (endLeaf leaf ι j).resumes = true := by
    intro j hj
    obtain ⟨hK', hN', -, -, hend'⟩ := hE j hj
    refine (kindOf_r _).trans ⟨fun ⟨h1, h2⟩ => ?_, fun hs => ⟨fun h => ?_, fun h => ?_⟩⟩
    · rcases hend' with hc | hs
      · rcases (hcom _ hK' hN' hc).1 with e | e
        · exact absurd e h1
        · exact absurd e h2
      · exact hs
    · rw [h] at hs; simp [Leaf.resumes] at hs
    · rw [h] at hs; simp [Leaf.resumes] at hs
  let seqR : ℕ → St (CX σ) ℝ := fun j => ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩
  have hseqN : ∀ j < M, seqR (j + 1) = ⟨(j + 1, (proj (seq (ι (j + 1) - 1 + 1))).x),
      (proj (seq (ι (j + 1) - 1 + 1))).s⟩ := by
    intro j hj; rw [he1 j hj]
  have hRS : ∀ {st t : St (Pt σ) ℝ}, ResumeStep P cfg.rrr st t →
      ∃ y, t = ⟨y, P.floorRebase st.s (measV y.2).θ⟩ := by
    intro st t h; cases h <;> exact ⟨_, rfl⟩
  -- the commit at the end of stretch `j`, on the erased point `j`
  have hfh : ∀ j < M, (leaf (ι (j + 1) - 1)).commits = true →
      (measV (T.trial j (rad (ι (j + 1) - 1))).2).θ ≤ (seqR j).s ∧
      ((leaf (ι (j + 1) - 1) = .accept .f .commit ∧
          P.δ * (measV (seqR j).x.2.2).θ ^ 2 ≤ T.pred j (rad (ι (j + 1) - 1)) ∧
          (measV (T.trial j (rad (ι (j + 1) - 1))).2).φ ≤
            (measV (seqR j).x.2.2).φ + cfg.K.σA * -T.pred j (rad (ι (j + 1) - 1)) ∧
          (seqR (j + 1)).s = (seqR j).s) ∨
        (leaf (ι (j + 1) - 1) = .accept .h .commit ∧
          ¬ P.δ * (measV (seqR j).x.2.2).θ ^ 2 ≤ T.pred j (rad (ι (j + 1) - 1)) ∧
          (measV (T.trial j (rad (ι (j + 1) - 1))).2).θ ≤ P.β * (seqR j).s ∧
          (seqR (j + 1)).s = (1 - P.κ) * (measV (T.trial j (rad (ι (j + 1) - 1))).2).θ +
            P.κ * (seqR j).s)) ∧
      (seqR (j + 1)).x = (j + 1, T.trial j (rad (ι (j + 1) - 1))) := by
    intro j hj hc
    obtain ⟨hK', hN', h2, hp, -⟩ := hE j hj
    obtain ⟨ht, hpr⟩ := hconfE j hj hc
    obtain ⟨-, hle, hcase, -⟩ := hcom _ hK' hN' hc
    have hev : (seq (ι (j + 1) - 1)).ev = (seq (ι j)).ev := congrArg (fun t => t.x.2) hp
    have hτ : (seq (ι (j + 1) - 1)).funnel.τ = (seq (ι j)).funnel.τ := congrArg St.s hp
    have hx2 : (T.trial j (rad (ι (j + 1) - 1))).2 = (seq (ι (j + 1) - 1 + 1)).ev := by
      rw [ht, h2]; rfl
    have hsx : (seqR j).x.2.2 = (seq (ι j)).ev := rfl
    have hss : (seqR j).s = (seq (ι j)).funnel.τ := rfl
    have hss' : (seqR (j + 1)).s = (seq (ι (j + 1) - 1 + 1)).funnel.τ := by
      show (seq (ι (j + 1))).funnel.τ = _; rw [h2]
    rw [hx2, hsx, hss, hss', hpr, ← hev, ← hτ]
    refine ⟨hle, ?_, ?_⟩
    · rcases hcase with ⟨e, h1, h3, h4⟩ | ⟨e, h1, h3, h4⟩
      · exact Or.inl ⟨e, h1, h3, h4⟩
      · exact Or.inr ⟨e, h1, h3, h4⟩
    · show (j + 1, (proj (seq (ι (j + 1)))).x) = _
      rw [ht]
  -- the ungated ladder along a stretch
  have hladder : ∀ j < M, ∀ k, ι j ≤ k → k ≤ ι (j + 1) - 1 → ∃ m,
      rad k = rad (ι j) * (1 / 2) ^ m ∧ ∀ i < m, ¬ Acceptable (P.strategy P.klvUpdate)
        cfg.K.σA T.toCrit.toLS (seqR j) (rad (ι j) * (1 / 2) ^ i) := by
    intro j hj k h1 h2
    induction k, h1 using Nat.le_induction with
    | base => exact ⟨0, by simp, fun i hi => absurd hi (Nat.not_lt_zero _)⟩
    | succ k hk ih =>
      obtain ⟨m, hm, hacc⟩ := ih (by omega)
      have hlt : k + 1 < ι (j + 1) := by have := he1 j hj; omega
      rcases hrad_stay j hj k hk hlt with ⟨hl, e⟩ | ⟨-, e⟩
      · refine ⟨m + 1, by rw [e, hm, pow_succ]; ring, fun i hi => ?_⟩
        rcases Nat.lt_succ_iff_lt_or_eq.mp hi with hi | rfl
        · exact hacc i hi
        · rw [← hm]
          have hK' : K₀ ≤ k := le_trans (hιK j hj.le) hk
          have hN' : k < N := hkN j hj k (by omega)
          obtain ⟨v, hv, ht, hp⟩ :=
            (hT j hj k hk (by omega) (rad k) (hrad k hN'.le).1).1 hl
          have hn := (hrej k hK' hN' hl).2.1
          have hpk := hconst j hj k hk (by omega)
          have hev : (seq k).ev = (seq (ι j)).ev := congrArg (fun t => t.x.2) hpk
          have hτ : (seq k).funnel.τ = (seq (ι j)).funnel.τ := congrArg St.s hpk
          rw [hev, hτ] at hn
          intro hA
          apply hn
          rcases hA with hF | hH
          · obtain ⟨a1, a2, a3⟩ := (fStep_unfold _ _ _ _ _).mp hF
            change (measV (T.trial j (rad k)).2).θ ≤ (seq (ι j)).funnel.τ at a1
            change P.δ * (measV (seq (ι j)).ev).θ ^ 2 ≤ -(-(T.pred j (rad k))) at a2
            change (measV (T.trial j (rad k)).2).φ ≤
              (measV (seq (ι j)).ev).φ + cfg.K.σA * -(T.pred j (rad k)) at a3
            rw [ht] at a1; rw [ht, hp] at a3; rw [hp, neg_neg] at a2
            exact ⟨a1, Or.inl ⟨a2, a3⟩⟩
          · obtain ⟨a1, a2, a3⟩ := (hStep_unfold _ _ _ _).mp hH
            change (measV (T.trial j (rad k)).2).θ ≤ (seq (ι j)).funnel.τ at a1
            change ¬ P.δ * (measV (seq (ι j)).ev).θ ^ 2 ≤ -(-(T.pred j (rad k))) at a2
            change (measV (T.trial j (rad k)).2).θ ≤ P.β * (seq (ι j)).funnel.τ at a3
            rw [ht] at a1 a3; rw [hp, neg_neg] at a2
            exact ⟨a1, Or.inr ⟨a2, a3⟩⟩
      · exact ⟨m, by rw [e, hm], hacc⟩
  have hιsm : ∀ i j, i < j → j ≤ M → ι i < ι j := by
    intro i j hij hjM
    induction j, hij using Nat.le_induction with
    | base => exact hmono i (by omega)
    | succ j hij ih => exact lt_trans (ih (by omega)) (hmono j (by omega))
  refine ⟨⟨seqR, kindF, fun j => rad (ι (j + 1) - 1), fun j => rad (ι j),
    fun j hj => hrad_pos _ (hE j hj).2.1.le, fun j hj hk => ?_, fun j hj hk => ?_,
    fun j hj hk => ?_⟩, fun j _ => rfl, fun j hj => ⟨hkf j, hkh j, hkr j hj⟩,
    fun j hj => (hrad _ (hιN j hj.le)).2.1,
    fun j hj => hladder j hj _ (heK j hj) le_rfl, fun j hj1 hk => ?_, ?_⟩
  · -- f-type
    have he := (hkf j).mp hk
    have hc : (leaf (ι (j + 1) - 1)).commits = true := by
      show (endLeaf leaf ι j).commits = true; rw [he]; rfl
    obtain ⟨h1, h2, h3⟩ := hfh j hj hc
    rcases h2 with ⟨-, a, b, c⟩ | ⟨e', -⟩
    · refine ⟨(fStep_unfold _ _ _ _ _).mpr ⟨h1, ?_, b⟩, ?_⟩
      · show _ ≤ -(-_); rw [neg_neg]; exact a
      · show seqR (j + 1) = ⟨(j + 1, T.trial j (rad (ι (j + 1) - 1))), (seqR j).s⟩
        rw [← h3, ← c]
    · exact absurd (e'.symm.trans he) (by simp)
  · -- h-type
    have he := (hkh j).mp hk
    have hc : (leaf (ι (j + 1) - 1)).commits = true := by
      show (endLeaf leaf ι j).commits = true; rw [he]; rfl
    obtain ⟨h1, h2, h3⟩ := hfh j hj hc
    rcases h2 with ⟨e', -⟩ | ⟨-, a, b, c⟩
    · exact absurd (e'.symm.trans he) (by simp)
    · refine ⟨(hStep_unfold _ _ _ _).mpr ⟨h1, ?_, b⟩, ?_⟩
      · show ¬ _ ≤ -(-_); rw [neg_neg]; exact a
      · show seqR (j + 1) = ⟨(j + 1, T.trial j (rad (ι (j + 1) - 1))),
          (1 - P.κ) * (measV (T.trial j (rad (ι (j + 1) - 1))).2).θ + P.κ * (seqR j).s⟩
        rw [← h3, ← c]
  · -- restore
    obtain ⟨hK', hN', h2, hp, -⟩ := hE j hj
    have hs := (hkr j hj).mp hk
    obtain ⟨y, hy⟩ := hRS (hres _ hK' hN' hs)
    refine ⟨(j + 1, y), ?_⟩
    rw [hseqN j hj, hy, hp]
    rfl
  · -- carry-forward
    obtain ⟨hK', hN', h2, -, -⟩ := hE j (by omega)
    have hc : (leaf (ι (j + 1) - 1)).commits = true := by
      have hnr := fun h => hk ((kindOf_r _).mpr h)
      by_cases h1 : endLeaf leaf ι j = .accept .f .commit
      · show (endLeaf leaf ι j).commits = true; rw [h1]; rfl
      · by_cases h2' : endLeaf leaf ι j = .accept .h .commit
        · show (endLeaf leaf ι j).commits = true; rw [h2']; rfl
        · exact absurd ⟨h1, h2'⟩ hnr
    have hΔ := (hcom _ hK' hN' hc).2.2.2
    have hx := (hrad _ hN'.le).1
    have hy := (hrad _ (show ι (j + 1) - 1 + 1 ≤ N by omega)).1
    show rad (ι (j + 1) - 1) ≤ rad (ι (j + 1))
    rw [← h2]
    rcases hΔ with e | e
    · rw [e, hx] at hy; exact (WithTop.coe_injective hy).le
    · rw [hx] at e
      refine (radOK_grow hv ⟨_, rfl, (hrad _ hN'.le).2.1, (hrad _ hN'.le).2.2⟩).2 _ _ rfl ?_
      rw [← e, hy]
  · -- the entry cap
    refine le_trans (Finset.card_le_card_of_injOn (fun j => ι (j + 1) - 1)
      (t := (Finset.range N).filter (fun k => (leaf k).resumes = true)) ?_ ?_)
      (resume_count_le_max_prefix (fun k hk => (hrun k hk).1.major) h0.2.2.1)
    · intro j hj
      simp only [Finset.coe_filter, Finset.mem_range, Set.mem_ofPred_eq] at hj ⊢
      exact ⟨(hE j hj.1).2.1, (hkr j hj.1).mp hj.2⟩
    · intro i hi j hj hij
      simp only [Finset.coe_filter, Finset.mem_range, Set.mem_ofPred_eq] at hi hj
      have e1 := he1 i hi.1
      have e2 := he1 j hj.1
      have hij' : ι (i + 1) = ι (j + 1) := by
        have : ι (i + 1) - 1 = ι (j + 1) - 1 := hij
        omega
      by_contra hne
      rcases Nat.lt_or_gt_of_ne hne with h | h
      · exact (hιsm (i + 1) (j + 1) (by omega) (by omega)).ne hij'
      · exact (hιsm (j + 1) (i + 1) (by omega) (by omega)).ne hij'.symm

end

end SqpDriver

end GlobalizationProofs
