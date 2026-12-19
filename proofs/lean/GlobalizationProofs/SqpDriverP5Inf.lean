import GlobalizationProofs.SqpDriverP5
import GlobalizationProofs.FunnelConvergence

/-!
# The SQP driver transition model, P5'd: the infinite extraction and the tail trichotomy
(pin 907091f84)

Status: **P5'd. PROVED 2026-12-18; REVIEWED 2026-12-18; content witness: the two-variable run (below; the witness itself REVIEWED 2026-12-18)** (PROCESS rule 2). Statements:
`proofs/lean/notes/sqp-driver-p3p5-statements.md` §3.3 as restated in §3.10, with the dated
corrections in §3.13. Code pin `907091f84`; scope: both experimental radius keys off.

Content witness: `SqpDriverP5Witness2DApply` (`p5_w2_zero_tol`: `extract_hvenCritRun`,
`HvenCritRun.tail`, `HvenCritRun.tail_seq` and `sq1_trichotomy_tail` on a tolerance-zero
convergent run with `χ > 0`, `χ → 0`, the rows at `K = 0`), added and REVIEWED 2026-12-18.

> Stated for the tolerance-zero algorithm (`qpFeasTol = optTol = feasTol = 0`): the zero-step
> test reads an exact zero step and the convergence test an exact KKT point; floating-point
> arithmetic is outside the model.

The tolerance-zero algorithm is a MATHEMATICAL idealization, not a configuration the solver
accepts: the shipped option validation rejects every zero tolerance (`common.optimality_tol` and
`common.feasibility_tol` are `r_gt(0.0)`, `include/hven/detail/solver/common_options_fields.h:22,
:34`; `qp.feasibility_tol` and `qp.optimality_tol` likewise,
`include/hven/detail/qp/qp_options_fields.h:57, :64`). The statements here read no tolerance and
hold at every configuration. At a positive `qpFeasTol` they hold too, but a run in `Regime5` with
`HonestRL` on its tail, and the interim [Hyp] `PlainProj` on its tail's plain commits (the Part B
tree of the bounds re-pin; Part C replaces it by QP-17), does not converge to a point
(`regime5_not_converge`, PROVED in `SqpDriverP5Zero`, 2026-12-18), so there they speak only of
non-convergent runs.

## What is proved

* `prefix_core`: the extraction core, shared with `extract_prefix`'s construction (the run's own
  conforming map `confMap`, and the explicit data `erasedSt`, `kindOf ∘ endLeaf`, `radR`).
* `extract_hvenCritRun`: the budget-lifted run in `Regime5` is an `HvenCritRun` for every
  conforming map, with L5, the ungated L6, `hcf` and the restore cap discharged. Every stretch
  ends because the stays lower P4's potential (`phi_stay_lt`, EQ-9, `Δmax < ⊤`).
* `HvenCritRun.tail`, `HvenCritRun.tail_seq`: the tail past the last restore is a
  `CriticalityRun`.
* `sq1_trichotomy_tail`: the merged trichotomy with `FunnelInit` replaced by `0 < τ₀`.

**CONDITIONAL SCHEMAS** (PROCESS rule 3): the IDEALIZATION `UMajorRef` (no shipped solve is an
infinite run), `Regime5` ([I], pending `P5-RG5-CENSUS`), and the merged L-rows. The L-rows
quantify over every radius in their premise range, but the trichotomy's f-branch reads them only
at TRIED radii (the rejected rungs and the committed rung, `sq1_ladder_floor`); the trial map at
an untried radius is free (`TrialConform` fixes it only at the tried ones, and `Vals` realizes
every finite reading, `vals_realize`). So the family is equivalent to the rows at the tried radii
in the premise range, read at the run's recorded values: checkable on a trace given the constants
(`P5-LROWS`, `contracts/LINUX-WORKLIST.md`). [Argued; the realizability step is proved.]

**Corrections and drops (2026-12-17/18).** `extract_hvenCritRun` gains `h15 : QP_15 O`
(correction 2 of §3.13: conformance needs the step). `sq1_trichotomy_tail` drops `hmem0`: part (a)
is `resume_finite_theorem1` at `K = 0`, which reads no initial membership, and the f-branch reads
only the width's positivity. `HvenCritRun` drops its parameter `κr` (2026-12-18, review rider): no
field read it (the shipped resume's shape `r_coh'` replaced §3.2's reduction-arm `r_coh`), so
`HvenCritRun P η κr D` is now `HvenCritRun P η D`, and `extract_hvenCritRun`'s witness type
`HvenCritRun P cfg.K.σA cfg.rrr T.toCrit` is now `HvenCritRun P cfg.K.σA T.toCrit`.

## Bounds re-pin, Part A (2026-12-18, pin `af040ad00`)

The restoration resume re-bases by `floorRebase` (Eq. (13) floored at the resumed point,
`admit_restored_point`, S:8761-8763), so the resume field `r_coh'` reads `floorRebase` in place of
the Eq. (13) `rebase` (statement text of the structure changed; every theorem here that reads it
changes in meaning only, and its proof only where a helper unfolded the resume).

## Tolerance gaps (PROCESS rule 7)

ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`, exact ℝ halving (FP-1); the trial-family
reading of the radius; `σA = η` (H1); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open SqpCriticality Filter Topology Classical

variable {σ : Sig}

/-- **The infinite classified run of the driver** (§3.2): the fields of `CriticalityRun` with the
shipped resume's shape (the floored re-base at the resumed point, `floorRebase`; re-pinned
2026-12-18 to `af040ad00`, it was the Eq. (13) re-base at `907091f84`) in place of `r_coh`.
Stated for the tolerance-zero algorithm (`qpFeasTol = optTol = feasTol = 0`): the zero-step
test reads an exact zero step and the convergence test an exact KKT point; floating-point
arithmetic is outside the model. (2026-12-18: the unread parameter `κr` is dropped.) -/
structure HvenCritRun (P : FunnelParams) (η : ℝ) (D : CritData (CX σ)) where
  seq : ℕ → St (CX σ) ℝ
  kind : ℕ → StepKind
  Δ : ℕ → ℝ
  Δstart : ℕ → ℝ
  Δ_pos : ∀ k, 0 < Δ k
  f_coh : ∀ k, kind k = .fStep →
    FStep (P.strategy P.klvUpdate) η D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k), (seq k).s⟩
  h_coh : ∀ k, kind k = .hStep →
    HStep (P.strategy P.klvUpdate) D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k),
        P.klvUpdate (seq k).s (curM D.toLS (seq k)) (trialM D.toLS (seq k) (Δ k))⟩
  r_coh' : ∀ k, kind k = .restore → ∃ y : Pt σ,
    seq (k + 1) = ⟨((seq k).x.1 + 1, y), P.floorRebase (seq k).s (measV y.2).θ⟩

/-- **The tail past the last restore is a `CriticalityRun`** (`r_coh` is vacuous on it).
Tolerance-independent; used for the tolerance-zero reading. -/
def HvenCritRun.tail {P : FunnelParams} {η : ℝ} {D : CritData (CX σ)}
    (R : HvenCritRun P η D) (Kr : ℕ) (hcap : ∀ k, Kr ≤ k → R.kind k ≠ .restore) :
    CriticalityRun (P.strategy P.klvUpdate) η D where
  seq k := R.seq (Kr + k)
  kind k := R.kind (Kr + k)
  Δ k := R.Δ (Kr + k)
  Δ_pos k := R.Δ_pos (Kr + k)
  f_coh k hk := by
    obtain ⟨h1, h2⟩ := R.f_coh (Kr + k) hk
    exact ⟨h1, by rw [show Kr + (k + 1) = Kr + k + 1 by omega]; exact h2⟩
  h_coh k hk := by
    obtain ⟨h1, h2⟩ := R.h_coh (Kr + k) hk
    exact ⟨h1, by rw [show Kr + (k + 1) = Kr + k + 1 by omega]; exact h2⟩
  r_coh k hk := absurd hk (hcap (Kr + k) (by omega))

/-- The tail's fields are the run's, shifted by `Kr`. Tolerance-independent; used for the
tolerance-zero reading. -/
theorem HvenCritRun.tail_seq {P : FunnelParams} {η : ℝ} {D : CritData (CX σ)}
    (R : HvenCritRun P η D) (Kr : ℕ) (hcap : ∀ k, Kr ≤ k → R.kind k ≠ .restore) :
    ∀ k, (R.tail Kr hcap).seq k = R.seq (Kr + k) ∧ (R.tail Kr hcap).kind k = R.kind (Kr + k) ∧
      (R.tail Kr hcap).Δ k = R.Δ (Kr + k) := fun _ => ⟨rfl, rfl, rfl⟩

/-! ## The extraction core (shared by the finite and the infinite extraction) -/

section Core

/-- The real radius of a state (`0` at `+∞`, never read there under `RadOK`). -/
def radR (seq : ℕ → DState σ) (k : ℕ) : ℝ := WithTop.untopD 0 (seq k).Δ

/-- The erased point `j` as a state of the criticality run. -/
def erasedSt (seq : ℕ → DState σ) (ι : ℕ → ℕ) (j : ℕ) : St (CX σ) ℝ :=
  ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩

/-- The constrained majors of a stretch: the rejected trials and the commit. -/
def consK (leaf : ℕ → Leaf) (k : ℕ) : Prop :=
  (leaf k).label = .REJECT_SHRINK ∨ (leaf k).commits = true

/-- A default point. -/
def dfltPt (seq : ℕ → DState σ) : Pt σ := ((seq 0).x, (seq 0).ev)

/-- The trial a constrained major tried. CHANGED at the bounds re-pin, Part B (2026-12-18; review
B3): a rejected trial is the main trial point `xTrialB` as recorded; `cfg` added for `qsV`. -/
def trialVal (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) :
    Pt σ :=
  if (leaf k).label = .REJECT_SHRINK then
    (xTrialB σ (ans k).zeroed (seq k).x ((qsV cfg (seq k) (ans k)).p.getD 0), (ans k).evT)
  else (proj (seq (k + 1))).x

/-- The `pred_df` a constrained major judged. CHANGED at the bounds re-pin, Part B (2026-12-18;
review B3): a rejected trial's is the recorded `predT` of the projected step (BX-7). -/
def predVal (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) : ℝ :=
  if (leaf k).label = .REJECT_SHRINK then (ans k).predT.toR
  else (vOut cfg (seq k) (ans k)).ctx.pred.toR

/-- The constrained major of stretch `j` that tried radius `r`, if any. -/
def pickK (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ι : ℕ → ℕ) (j : ℕ) (r : ℝ) : Option ℕ :=
  if h : ∃ k, ι j ≤ k ∧ k < ι (j + 1) ∧ (seq k).Δ = (r : Radius) ∧ consK leaf k then
    some (Classical.choose h) else none

/-- **The conforming map read off the run**: at each tried radius, the trial and `pred_df` the
run judged there; arbitrary elsewhere. -/
def confMap (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ)
    (ι : ℕ → ℕ) : TrialMap σ :=
  ⟨fun j r => (pickK seq leaf ι j r).elim (dfltPt seq) (trialVal cfg seq leaf ans),
    fun j r => (pickK seq leaf ι j r).elim 0 (predVal cfg seq leaf ans), fun _ => 0,
    fun _ => le_rfl⟩

/-- **The extraction core**: given the per-major facts on `[K₀, N)` and a stretch structure `ι`
on its first `M` erased points, the run's own map conforms, and every conforming map gives a
`CritPrefix` with the explicit data (`erasedSt`, `kindOf ∘ endLeaf`, `radR`) and the radius rows.
The finite extraction (`extract_prefix`) and the infinite one (`extract_hvenCritRun`) are both
this core. MODEL statement. CHANGED at the bounds re-pin, Part B (2026-12-18; review B3): the
hypothesis `hrej` reads the routed answer `qsV` and the recorded `predT` (the judge's `pred`). -/
theorem prefix_core {P : FunnelParams} {cfg : Cfg} {seq : ℕ → DState σ} {leaf : ℕ → Leaf}
    {ans : ℕ → Ans σ} {N K₀ M : ℕ} {ι : ℕ → ℕ} (hv : cfg.Valid)
    (hcom : ∀ k, K₀ ≤ k → k < N → (leaf k).commits = true →
      (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) ∧
      (measV (seq (k + 1)).ev).θ ≤ (seq k).funnel.τ ∧
      ((leaf k = .accept .f .commit ∧
          P.δ * (measV (seq k).ev).θ ^ 2 ≤ (vOut cfg (seq k) (ans k)).ctx.pred.toR ∧
          (measV (seq (k + 1)).ev).φ ≤
            (measV (seq k).ev).φ + cfg.K.σA * -(vOut cfg (seq k) (ans k)).ctx.pred.toR ∧
          (seq (k + 1)).funnel.τ = (seq k).funnel.τ) ∨
        (leaf k = .accept .h .commit ∧
          ¬ P.δ * (measV (seq k).ev).θ ^ 2 ≤ (vOut cfg (seq k) (ans k)).ctx.pred.toR ∧
          (measV (seq (k + 1)).ev).θ ≤ P.β * (seq k).funnel.τ ∧
          (seq (k + 1)).funnel.τ = (1 - P.κ) * (measV (seq (k + 1)).ev).θ +
            P.κ * (seq k).funnel.τ)) ∧
      ((seq (k + 1)).Δ = (seq k).Δ ∨ (seq (k + 1)).Δ = grow cfg.Δmax (seq k).Δ))
    (hsty : ∀ k, K₀ ≤ k → k < N → (leaf k).commits = false → (leaf k).resumes = false →
      proj (seq (k + 1)) = proj (seq k) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (seq (k + 1)).Δ = (seq k).Δ))
    (hres : ∀ k, K₀ ≤ k → k < N → (leaf k).resumes = true →
      ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1))))
    (hrej : ∀ k, K₀ ≤ k → k < N → (leaf k).label = .REJECT_SHRINK →
      (∃ v, (qsV cfg (seq k) (ans k)).p = some v) ∧
      ¬ ((measV (ans k).evT).θ ≤ (seq k).funnel.τ ∧
        ((P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).φ ≤ (measV (seq k).ev).φ + cfg.K.σA * -(ans k).predT.toR) ∨
          (¬ P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).θ ≤ P.β * (seq k).funnel.τ))) ∧
      (seq (k + 1)).Δ = shrunk cfg.Δmax (seq k).Δ ∧ ¬ shrinkHitsFloor cfg.Δmin (seq k).Δ)
    (hradOK : ∀ k ≤ N, RadOK cfg (seq k).Δ)
    (hcount : ((Finset.range N).filter (fun k => (leaf k).resumes = true)).card ≤ cfg.maxEntries)
    (hι0 : K₀ ≤ ι 0) (hιM : ι M ≤ N) (hmono : ∀ j < M, ι j < ι (j + 1))
    (hend : ∀ j < M, (fun k => (leaf k).commits = true ∨ (leaf k).resumes = true) (ι (j + 1) - 1))
    (hmid : ∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) →
      ¬ (fun k => (leaf k).commits = true ∨ (leaf k).resumes = true) k) :
    (∀ j < M, ConformAt cfg seq leaf ans ι (confMap cfg seq leaf ans ι) j) ∧
    ∀ T : TrialMap σ, (∀ j < M, ConformAt cfg seq leaf ans ι T j) →
      ∃ R : CritPrefix P cfg.K.σA T.toCrit M,
        (∀ j, R.seq j = erasedSt seq ι j) ∧ (∀ j, R.kind j = kindOf (endLeaf leaf ι j)) ∧
        (∀ j, R.Δ j = radR seq (ι (j + 1) - 1)) ∧ (∀ j, R.Δstart j = radR seq (ι j)) ∧
        (∀ j < M, (R.kind j = .fStep ↔ endLeaf leaf ι j = .accept .f .commit) ∧
          (R.kind j = .hStep ↔ endLeaf leaf ι j = .accept .h .commit) ∧
          (R.kind j = .restore ↔ (endLeaf leaf ι j).resumes = true)) ∧
        (∀ j < M, cfg.Δmin ≤ R.Δstart j) ∧
        (∀ j < M, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,
          ¬ Acceptable (P.strategy P.klvUpdate) cfg.K.σA T.toCrit.toLS (R.seq j)
            (R.Δstart j * (1 / 2) ^ i)) ∧
        (∀ j, j + 1 < M → R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧
        ((Finset.range M).filter (fun j => R.kind j = .restore)).card ≤ cfg.maxEntries := by
  have hιle : ∀ i j, i ≤ j → j ≤ M → ι i ≤ ι j := by
    intro i j hij hjM
    induction j, hij using Nat.le_induction with
    | base => exact le_rfl
    | succ j hij ih => exact le_trans (ih (by omega)) (hmono j (by omega)).le
  have hιK : ∀ j ≤ M, K₀ ≤ ι j := fun j hj => le_trans hι0 (hιle 0 j (Nat.zero_le _) hj)
  have hιN : ∀ j ≤ M, ι j ≤ N := fun j hj => le_trans (hιle j M hj le_rfl) hιM
  have hst_in : ∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) →
      (leaf k).commits = false ∧ (leaf k).resumes = false := by
    intro j hj k h1 h2
    have := hmid j hj k h1 h2
    simp only [not_or, Bool.not_eq_true] at this; exact this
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
  have he1 : ∀ j < M, ι (j + 1) - 1 + 1 = ι (j + 1) := fun j hj => by
    have := hmono j hj; omega
  have heK : ∀ j < M, ι j ≤ ι (j + 1) - 1 := fun j hj => by have := hmono j hj; omega
  let rad : ℕ → ℝ := fun k => WithTop.untopD 0 (seq k).Δ
  have hrad : ∀ k ≤ N, (seq k).Δ = ((rad k : ℝ) : Radius) ∧ cfg.Δmin ≤ rad k ∧
      ((rad k : ℝ) : Radius) ≤ cfg.Δmax := by
    intro k hk
    obtain ⟨x, hx, h1, h2⟩ := hradOK k hk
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
  have huniq : ∀ j < M, ∀ k k', ι j ≤ k → k < ι (j + 1) → ι j ≤ k' → k' < ι (j + 1) →
      consK leaf k → consK leaf k' → rad k = rad k' → k = k' := by
    have key : ∀ j < M, ∀ k k', ι j ≤ k → k < k' → k' < ι (j + 1) → consK leaf k → rad k' < rad k := by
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
  let T₀ : TrialMap σ := confMap cfg seq leaf ans ι
  have hpick : ∀ j < M, ∀ k, ι j ≤ k → k < ι (j + 1) → consK leaf k → pickK seq leaf ι j (rad k) = some k := by
    intro j hj k h1 h2 hc
    have hex : ∃ k', ι j ≤ k' ∧ k' < ι (j + 1) ∧ (seq k').Δ = ((rad k : ℝ) : Radius) ∧ consK leaf k' :=
      ⟨k, h1, h2, (hrad k (hkN j hj k h2).le).1, hc⟩
    simp only [pickK, hex, ↓reduceDIte, Option.some.injEq]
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
      · show (pickK seq leaf ι j (rad k)).elim (dfltPt seq) (trialVal cfg seq leaf ans) = _
        rw [hpick j hj k h1 h2 (Or.inl hl)]
        simp only [Option.elim, trialVal, hl, ↓reduceIte, hv, Option.getD_some]
      · show (pickK seq leaf ι j (rad k)).elim 0 (predVal cfg seq leaf ans) = _
        rw [hpick j hj k h1 h2 (Or.inl hl)]
        simp only [Option.elim, predVal, hl, ↓reduceIte]
    · have hl := hcomL k hc
      refine ⟨?_, ?_⟩
      · show (pickK seq leaf ι j (rad k)).elim (dfltPt seq) (trialVal cfg seq leaf ans) = _
        rw [hpick j hj k h1 h2 (Or.inr hc)]
        simp only [Option.elim, trialVal, hl, ↓reduceIte]
      · show (pickK seq leaf ι j (rad k)).elim 0 (predVal cfg seq leaf ans) = _
        rw [hpick j hj k h1 h2 (Or.inr hc)]
        simp only [Option.elim, predVal, hl, ↓reduceIte]
  refine ⟨hconf₀, fun T hT => ?_⟩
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
    fun j hj hk => ?_⟩, fun j => rfl, fun j => rfl, fun j => rfl, fun j => rfl, fun j hj => ⟨hkf j, hkh j, hkr j hj⟩,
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
      hcount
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

end Core

/-! ## P5'd: the infinite extraction -/

/-- **P5'd: the infinite extraction (keys off).** An idealized run (P4's `UMajorRef`) in the P5
regime from `K₀`, read on the erased indices `ι` (each the start of a stretch of stays ended by a
commit or a resume), is an `HvenCritRun` for every conforming trial map, and a conforming map
exists. Its radius rows are discharged: `hL5` at `Δfl = Δmin`, `hL6` UNGATED with `γ = ½` at the
tried radii, `hcf` on non-restore steps, and the restore cap.

Stated for the tolerance-zero algorithm (`qpFeasTol = optTol = feasTol = 0`): the zero-step test
reads an exact zero step and the convergence test an exact KKT point; floating-point arithmetic is
outside the model. The idealization is mathematical: the shipped option validation rejects zero
tolerances (`common_options_fields.h:22, :34`; `qp_options_fields.h:57, :64`). At a positive
`qpFeasTol` it holds too, but a run in its regime with `HonestRL` on its tail, and the interim
[Hyp] `PlainProj` on its tail's plain commits (the Part B tree of the bounds re-pin; Part C
replaces it by QP-17), does not converge to a point (`regime5_not_converge`, PROVED 2026-12-18),
so there it speaks only of non-convergent runs.

CONDITIONAL SCHEMA (PROCESS rule 3) on the IDEALIZATION `UMajorRef` (no shipped solve is an
infinite run), `PK`, QP-15, RS-22, `RefConform`, EQ-9 (`EqbConform`) and `Regime5`
([I], pending `P5-RG5-CENSUS`). The trial map is fixed only at the tried radii; the L-rows a
consumer adds are read only there (module header). Correction of 2026-12-17: `h15` (QP-15);
2026-12-18: `HvenCritRun` without `κr`. `J₀ = 0` in the construction. Tolerance gaps: ℝ width
(FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`, exact ℝ halving (FP-1); the trial-family reading of
the radius; `σA = η` (H1); `FunnelStrategy` only; production build only. -/
theorem extract_hvenCritRun {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {K₀ : ℕ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (hΔinit : cfg.Δinit < ⊤) (hPK : PK P cfg.K)
    (hr : RS_22 O) (h15 : QP_15 O) (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0))
    (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime5 cfg (leaf k) (seq k) (ans k)) :
    ∃ (ι : ℕ → ℕ) (J₀ : ℕ), StrictMono ι ∧ (∃ T, TrialConform cfg seq leaf ans ι T) ∧
    ∀ T : TrialMap σ, TrialConform cfg seq leaf ans ι T →
    ∃ R : HvenCritRun P cfg.K.σA T.toCrit,
      (∀ j, R.seq j = ⟨(J₀ + j, (proj (seq (ι (J₀ + j)))).x), (proj (seq (ι (J₀ + j)))).s⟩) ∧
      (∀ j, cfg.Δmin ≤ R.Δstart j) ∧
      (∀ j, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,
        ¬ Acceptable (P.strategy P.klvUpdate) cfg.K.σA T.toCrit.toLS (R.seq j)
          (R.Δstart j * (1 / 2) ^ i)) ∧
      (∀ j, R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧
      (∃ Kr, ∀ j, Kr ≤ j → R.kind j ≠ .restore) := by
  choose Mb hMb using hrun
  let C : ℕ → Cfg := fun k => { cfg with maxIter := Mb k }
  have hMA : ∀ k, MajorAns (C k) O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k) :=
    fun k => (hMb k).1
  -- the invariants along the lifted run
  have hinv : ∀ k, Mirror (seq k) ∧ HNN (seq k) ∧ RadInv cfg (seq k) := by
    intro k
    induction k with
    | zero =>
      refine ⟨?_, hnn0, radInv_init hv hΔinit h0⟩
      have hfs := h0.2.2.2.2.2.2.2.2.1
      have hfull := h0.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2.2
      simp [Mirror, hfs, hfull]
    | succ k ih =>
      exact ⟨mirror_step ih.1 ((hMA k).major), hnn_step hr ih.2.1 (hMb k),
        radInv_step (cfg := C k) hv hΔinit ih.2.2 (hMA k)⟩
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
  -- at most one watchdog revert
  obtain ⟨Kw, hKw⟩ : ∃ Kw, ∀ k, Kw ≤ k → ¬ WdRev cfg (seq k) (ans k) := by
    by_cases hex : ∃ j, WdRev cfg (seq j) (ans j)
    · obtain ⟨j, hj⟩ := hex
      have hab : ∀ i, j + 1 ≤ i → (seq i).started = true ∧ (seq i).fs = none := by
        intro i hi
        induction i, hi using Nat.le_induction with
        | base =>
          obtain ⟨ra, -, hra, hrun'⟩ := hMA j
          exact wd_disarms (cfg := C j) hra hrun' hj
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
  set Kc := max (max K₀ Kw) 1 with hKc
  have hKc0 : ∀ k, Kc ≤ k → K₀ ≤ k := fun k hk => le_trans (le_trans (le_max_left _ _)
    (le_max_left _ _)) hk
  have hKcw : ∀ k, Kc ≤ k → Kw ≤ k := fun k hk => le_trans (le_trans (le_max_right _ _)
    (le_max_left _ _)) hk
  have hKc1 : ∀ k, Kc ≤ k → 1 ≤ k := fun k hk => le_trans (le_max_right _ _) hk
  -- the per-major facts from `Kc` on, each at its own budget
  have hcom := fun k (hk : Kc ≤ k) (_ : k < k + 1) (hc : (leaf k).commits = true) =>
    p5_commit (cfg := C k) hPK (hinv k).2.1 (hinv k).1 (hMb k) (hstart k (hKc1 k hk))
      (hKw k (hKcw k hk)) (hreg k (hKc0 k hk)) hc
  have hsty := fun k (hk : Kc ≤ k) (_ : k < k + 1) (hc : (leaf k).commits = false)
      (hs : (leaf k).resumes = false) =>
    p5_stay (cfg := C k) hPK hr (hinv k).2.1 (hinv k).1 (hMb k) (hstart k (hKc1 k hk))
      (hKw k (hKcw k hk)) (hreg k (hKc0 k hk)) hc hs
  have hres := fun k (hk : Kc ≤ k) (_ : k < k + 1) (hs : (leaf k).resumes = true) =>
    (sr2_major (cfg := C k) hPK hr (hinv k).2.1 (hinv k).1 (hMb k)
      (regime5_clean (cfg := C k) (hreg k (hKc0 k hk)) (hstart k (hKc1 k hk))
        (hKw k (hKcw k hk)))).2.1 hs
  have hrej : ∀ k, Kc ≤ k → (leaf k).label = .REJECT_SHRINK →
      (∃ v, (qsV cfg (seq k) (ans k)).p = some v) ∧
      ¬ ((measV (ans k).evT).θ ≤ (seq k).funnel.τ ∧
        ((P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).φ ≤ (measV (seq k).ev).φ + cfg.K.σA * -(ans k).predT.toR) ∨
          (¬ P.δ * (measV (seq k).ev).θ ^ 2 ≤ (ans k).predT.toR ∧
            (measV (ans k).evT).θ ≤ P.β * (seq k).funnel.τ))) ∧
      (seq (k + 1)).Δ = shrunk cfg.Δmax (seq k).Δ ∧ ¬ shrinkHitsFloor cfg.Δmin (seq k).Δ := by
    intro k hk hl
    obtain ⟨rc, el, he⟩ := Leaf.eq_rejectShrink hl
    have hrk := hMb k
    have hrg := hreg k (hKc0 k hk)
    rw [he] at hrk hrg
    obtain ⟨h1, h2, -, h4, h5⟩ := p5_reject (cfg := C k) hPK (hinv k).2.1 h15 hrk
      (hstart k (hKc1 k hk)) (hKw k (hKcw k hk)) hrg
    exact ⟨h1, h2, h4, h5⟩
  -- every stretch ends: the stays lower P4's potential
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
  let nxt : ℕ → ℕ := fun p => if h : ∃ k, p ≤ k ∧ isE k then Nat.find h else p
  have hnxt : ∀ p, Kc ≤ p → p ≤ nxt p ∧ isE (nxt p) ∧ ∀ k, p ≤ k → k < nxt p → ¬ isE k := by
    intro p hp
    have h := hexE p hp
    simp only [nxt, h, ↓reduceDIte]
    exact ⟨(Nat.find_spec h).1, (Nat.find_spec h).2,
      fun k h1 h2 hk => Nat.find_min h h2 ⟨h1, hk⟩⟩
  let ι : ℕ → ℕ := fun j => Nat.rec Kc (fun _ prev => nxt prev + 1) j
  have hι0 : ι 0 = Kc := rfl
  have hιs : ∀ j, ι (j + 1) = nxt (ι j) + 1 := fun _ => rfl
  have hιK : ∀ j, Kc ≤ ι j := by
    intro j
    induction j with
    | zero => exact le_rfl
    | succ j ih => rw [hιs]; have := (hnxt _ ih).1; omega
  have hmono : StrictMono ι := strictMono_nat_of_lt_succ fun j => by
    rw [hιs]; have := (hnxt _ (hιK j)).1; omega
  have hend : ∀ j, isE (ι (j + 1) - 1) := fun j => by
    rw [hιs, Nat.add_sub_cancel]; exact (hnxt _ (hιK j)).2.1
  have hmid : ∀ j, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → ¬ isE k := fun j k h1 h2 =>
    (hnxt _ (hιK j)).2.2 k h1 (by rw [hιs] at h2; omega)
  -- the resume count of the lifted run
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
  -- the core on the first `M` erased points
  have core := fun M => prefix_core (P := P) (cfg := cfg) (seq := seq) (leaf := leaf) (ans := ans)
    (N := ι M) (K₀ := Kc) (M := M) (ι := ι) hv
    (fun k hk _ hc => hcom k hk (Nat.lt_succ_self k) hc)
    (fun k hk _ hc hs => hsty k hk (Nat.lt_succ_self k) hc hs)
    (fun k hk _ hs => hres k hk (Nat.lt_succ_self k) hs)
    (fun k hk _ hl => hrej k hk hl)
    (fun k _ => (hinv k).2.2.1) (le_trans (hcount (ι M)).1.le (hcount (ι M)).2) hι0.ge le_rfl
    (fun j _ => hmono (Nat.lt_succ_self j)) (fun j _ => hend j) (fun j _ => hmid j)
  refine ⟨ι, 0, hmono, ⟨confMap cfg seq leaf ans ι, fun j => (core (j + 1)).1 j (Nat.lt_succ_self j)⟩,
    fun T hT => ?_⟩
  have hT' : ∀ M, ∀ j < M, ConformAt cfg seq leaf ans ι T j := fun _ j _ => hT j
  refine ⟨⟨erasedSt seq ι, fun j => kindOf (endLeaf leaf ι j), fun j => radR seq (ι (j + 1) - 1),
    fun j => radR seq (ι j), fun k => ?_, fun k hk => ?_, fun k hk => ?_, fun k hk => ?_⟩,
    fun j => by simp only [zero_add]; rfl, fun j => ?_, fun j => ?_, fun j hk => ?_, ?_⟩
  · obtain ⟨Rk, -, -, hΔ, -⟩ := (core (k + 1)).2 T (hT' _)
    have := Rk.Δ_pos k (Nat.lt_succ_self k); rwa [hΔ] at this
  · obtain ⟨Rk, hs, hkd, hΔ, -⟩ := (core (k + 1)).2 T (hT' _)
    have := Rk.f_coh k (Nat.lt_succ_self k) (by rw [hkd]; exact hk)
    rw [hs k, hs (k + 1), hΔ k] at this; exact this
  · obtain ⟨Rk, hs, hkd, hΔ, -⟩ := (core (k + 1)).2 T (hT' _)
    have := Rk.h_coh k (Nat.lt_succ_self k) (by rw [hkd]; exact hk)
    rw [hs k, hs (k + 1), hΔ k] at this; exact this
  · obtain ⟨Rk, hs, hkd, -⟩ := (core (k + 1)).2 T (hT' _)
    obtain ⟨⟨n, pt⟩, hy⟩ := Rk.r_coh' k (Nat.lt_succ_self k) (by rw [hkd]; exact hk)
    rw [hs k, hs (k + 1)] at hy
    have hn : n = k + 1 := by
      have := congrArg (fun t : St (CX σ) ℝ => t.x.1) hy
      exact this.symm
    subst hn
    exact ⟨pt, hy⟩
  · obtain ⟨Rj, -, -, -, hΔs, -, h5, -⟩ := (core (j + 1)).2 T (hT' _)
    have := h5 j (Nat.lt_succ_self j); rwa [hΔs] at this
  · obtain ⟨Rj, hs, -, hΔ, hΔs, -, -, h6, -⟩ := (core (j + 1)).2 T (hT' _)
    obtain ⟨m, hm, hrj⟩ := h6 j (Nat.lt_succ_self j)
    refine ⟨m, by show radR seq (ι (j + 1) - 1) = radR seq (ι j) * _; rw [← hΔ j, ← hΔs j]; exact hm,
      fun i hi => ?_⟩
    have := hrj i hi; rw [hs j, hΔs j] at this; exact this
  · obtain ⟨Rj, -, hkd, hΔ, hΔs, -, -, -, hcf, -⟩ := (core (j + 2)).2 T (hT' _)
    have := hcf j (by omega) (by rw [hkd]; exact hk); rwa [hΔ, hΔs] at this
  · refine SqpResume.eventually_of_count_le cfg.maxEntries fun n => ?_
    obtain ⟨Rn, -, hkd, -, -, -, -, -, -, hcard⟩ := (core n).2 T (hT' _)
    refine le_trans (le_of_eq ?_) hcard
    congr 1
    exact Finset.filter_congr fun j _ => by rw [hkd]

section Tail

variable {X : Type}

/-- Width positivity along a classified funnel run from a positive width (the merged
`crit_run_width_pos` with `FunnelInit` replaced by `0 < τ₀`). -/
theorem tail_width_pos (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D) (hτ0 : 0 < (R.seq 0).s) :
    ∀ k, 0 < (R.seq k).s := by
  intro k
  induction k with
  | zero => exact hτ0
  | succ n ih =>
    cases hn : R.kind n with
    | fStep =>
      obtain ⟨_, heq⟩ := R.f_coh n hn
      rw [heq]
      exact ih
    | hStep =>
      obtain ⟨_, heq⟩ := R.h_coh n hn
      rw [heq]
      show 0 < P.klvUpdate (R.seq n).s (curM D.toLS (R.seq n)) (trialM D.toLS (R.seq n) (R.Δ n))
      unfold FunnelParams.klvUpdate
      have hθ := (trialM D.toLS (R.seq n) (R.Δ n)).θ_nonneg
      have h1 : 0 ≤ (1 - P.κ) * (trialM D.toLS (R.seq n) (R.Δ n)).θ :=
        mul_nonneg (by linarith [P.hκ1]) hθ
      have h2 : 0 < P.κ * (R.seq n).s := mul_pos P.hκ0 ih
      linarith
    | restore =>
      obtain ⟨y, _, _, _, heq⟩ := R.r_coh n hn
      rw [heq]
      show 0 < P.klvUpdate (R.seq n).s (curM D.toLS (R.seq n)) (D.toLS.meas y)
      unfold FunnelParams.klvUpdate
      have hθ := (D.toLS.meas y).θ_nonneg
      have h1 : 0 ≤ (1 - P.κ) * (D.toLS.meas y).θ := mul_nonneg (by linarith [P.hκ1]) hθ
      have h2 : 0 < P.κ * (R.seq n).s := mul_pos P.hκ0 ih
      linarith

/-- **The trichotomy on a tail** (P5'd): the merged `sq1_trichotomy` with `h0 : FunnelInit`
replaced by `hτ0 : 0 < τ₀`; every other hypothesis and the conclusion verbatim. Part (a)
(`h → 0`) is the merged `resume_finite_theorem1` at `K = 0`, which needs no initial width.
`hmem0` of §3.3 is dropped (2026-12-18; not read). CONDITIONAL SCHEMA: the L-rows are hypotheses
about the run; the f-branch reads them only at the tried radii (the rejected rungs and the
committed rung). Tolerance-independent; used for the tolerance-zero reading. -/
theorem sq1_trichotomy_tail {X : Type}
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (hτ0 : 0 < (R.seq 0).s)
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {κH : ℝ} (hκH : 0 ≤ κH)
    (hL3 : ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁ μc ν : ℝ), 0 < c₁ ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    {μ₆ : ℝ} (hμ₆ : 0 < μ₆)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε →
          ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε) := by
  have hfeas : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) :=
    resume_finite_theorem1 P η D.toLS hη0 (K := 0) (fun k _ => R.isRun k) ⟨L, hL1⟩
  refine ⟨hfeas, ?_⟩
  rcases R.kind_dichotomy with hfreq | ⟨K, hK⟩
  · exact Or.inl hfreq
  right
  intro ε hε
  by_contra hcon
  rw [Filter.not_frequently, Filter.eventually_atTop] at hcon
  obtain ⟨a, ha⟩ := hcon
  -- unpack the ε-packages and merge their constants (gates only weaken upward)
  obtain ⟨K₃, c₁, μ₃, ν₃, hc₁, hμ₃, hν₃, h3, h3hi⟩ := hL3 ε hε
  obtain ⟨Kf, nf, Mf, μf, νf, hnf, hMf, hμf, hνf, h7f⟩ := hL7f ε hε
  obtain ⟨Kh, nh, mh, Mh, μh, νh, hnh, hmh, hMh, hμh, hνh, h7h⟩ := hL7h ε hε
  -- [CHANGED 2026-12-14, P-3] the rows' ceilings merge to the least one
  set νA := min ν₃ (min νf νh) with hνAdef
  have hνA : 0 < νA := lt_min hν₃ (lt_min hνf hνh)
  set KL := max K₃ (max Kf Kh) with hKLdef
  set μA := max μ₆ (max μ₃ (max μf μh)) with hμAdef
  have hμ₃A : μ₃ ≤ μA := le_trans (le_max_left _ _) (le_max_right _ _)
  have hμfA : μf ≤ μA :=
    le_trans (le_trans (le_max_left _ _) (le_max_right _ _)) (le_max_right _ _)
  have hμhA : μh ≤ μA :=
    le_trans (le_trans (le_max_right _ _) (le_max_right _ _)) (le_max_right _ _)
  have hμ₆A : μ₆ ≤ μA := le_max_left _ _
  have hμA : 0 < μA := lt_of_lt_of_le hμ₆ hμ₆A
  have hn' : 0 < max nf nh := lt_of_lt_of_le hnf (le_max_left _ _)
  have hM' : 0 < max Mf Mh := lt_of_lt_of_le hMf (le_max_left _ _)
  have h3' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ) := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    exact h3 k (le_trans (le_max_left _ _) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμ₃A (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (min_le_left _ _))
  have h7f' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      D.pred (R.seq k).x Δ - max nf nh * max Mf Mh * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    have h1 := h7f k (le_trans (le_trans (le_max_left _ _) (le_max_right _ _)) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμfA (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (le_trans (min_le_right _ _) (min_le_left _ _)))
    have h2 : nf * Mf * Δ ^ 2 ≤ max nf nh * max Mf Mh * Δ ^ 2 :=
      mul_le_mul_of_nonneg_right
        (mul_le_mul (le_max_left _ _) (le_max_left _ _) hMf.le hn'.le) (sq_nonneg Δ)
    linarith
  have h7h' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * max nf nh * mh * max Mf Mh * Δ ^ 2 := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    have h1 := h7h k (le_trans (le_trans (le_max_right _ _) (le_max_right _ _)) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμhA (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (le_trans (min_le_right _ _) (min_le_right _ _)))
    have hA : nh * Mh ≤ max nf nh * max Mf Mh :=
      mul_le_mul (le_max_right _ _) (le_max_right _ _) hMh.le hn'.le
    nlinarith [mul_le_mul_of_nonneg_right hA (mul_nonneg hmh.le (sq_nonneg Δ))]
  -- the all-f, χ-bounded-away tail from K₁ := max K (max a (max K₀ KL))
  have hfK₁ : ∀ k, max K (max a (max K₀ KL)) ≤ k → R.kind k = .fStep := fun k hk =>
    hK k (le_trans (le_max_left _ _) hk)
  have hχK₁ : ∀ k, max K (max a (max K₀ KL)) ≤ k → ε ≤ D.crit (R.seq k).x := by
    intro k hk
    have hak : a ≤ k := le_trans (le_trans (le_max_left a _) (le_max_right K _)) hk
    rcases not_and_or.mp (ha k hak) with h | h
    · exact absurd (hfK₁ k hk) h
    · exact not_lt.mp h
  have hKLk : ∀ k, max K (max a (max K₀ KL)) ≤ k → KL ≤ k := fun k hk =>
    le_trans (le_trans (le_trans (le_max_right K₀ KL) (le_max_right a _))
      (le_max_right K _)) hk
  -- constant positive width on that tail (SQ1-T2c)
  have hwconst := R.fTail_width_const hfK₁
  have hwpos := tail_width_pos P D R hτ0 (max K (max a (max K₀ KL)))
  have hτ : ∀ k, max K (max a (max K₀ KL)) ≤ k →
      (R.seq (max K (max a (max K₀ KL)))).s ≤ (R.seq k).s := fun k hk => (hwconst k hk).ge
  -- SQ1-T2: the acceptance interval
  obtain ⟨μ, Δacc, hμμA, haccpos, haccν, hacc⟩ :=
    sq1_accept_radius P D hη0 hη1 R hε hc₁ hκH hμA hνA h3' hn' hmh hM' h7f' h7h' hwpos
  have hμpos : 0 < μ := lt_of_lt_of_le hμA hμμA
  -- h → 0 puts μ·h below min(γ·Δacc, Δfl) from K₂ on
  have hcpos : 0 < min (γ * Δacc) Δfl / μ :=
    div_pos (lt_min (mul_pos hγ0 haccpos) hΔfl) hμpos
  obtain ⟨K₂, hK₂⟩ := (Metric.tendsto_atTop.mp hfeas) _ hcpos
  have hsmall : ∀ k, max (max K (max a (max K₀ KL))) K₂ ≤ k →
      μ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl := by
    intro k hk
    have h1 := hK₂ k (le_trans (le_max_right _ _) hk)
    rw [Real.dist_eq, sub_zero] at h1
    have h2 : (curM D.toLS (R.seq k)).θ < min (γ * Δacc) Δfl / μ :=
      lt_of_le_of_lt (le_abs_self _) h1
    exact ((lt_div_iff₀' hμpos).mp h2).le
  -- SQ1-T2b + L5 + L6: the committed-radius floor on the joint tail
  have hΔstarpos : 0 < min Δfl (γ * Δacc) := lt_min hΔfl (mul_pos hγ0 haccpos)
  have hfloor : ∀ k, max (max K (max a (max K₀ KL))) K₂ ≤ k →
      min Δfl (γ * Δacc) ≤ R.Δ k := by
    intro k hk
    have hk₁ : max K (max a (max K₀ KL)) ≤ k := le_trans (le_max_left _ _) hk
    have hk₀ : K₀ ≤ k := le_trans (le_trans (le_trans (le_max_left K₀ KL)
      (le_max_right a _)) (le_trans (le_max_right K _) (le_max_left _ _))) hk
    have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
    obtain ⟨j, hjeq, hjleast⟩ := hL6 k
    have hsm := hsmall k hk
    have hΔspos : 0 < Δstart k := lt_of_lt_of_le hΔfl (hL5 k hk₀)
    have hlocal := sq1_ladder_floor hγ0 hγ1 hΔspos haccpos hμpos.le hθ0
      (le_trans hsm (min_le_left _ _))
      (le_trans hsm (le_trans (min_le_right _ _) (hL5 k hk₀)))
      (Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k))
      (fun Δ hΔ0 hμΔ hΔle =>
        Or.inl (hacc k (hKLk k hk₁) (hχK₁ k hk₁) (hτ k hk₁) Δ hΔ0 hμΔ hΔle))
      (fun i hij hgi => hjleast i hij
        (le_trans (mul_le_mul_of_nonneg_right (le_trans hμ₆A hμμA) hθ0) hgi))
    rw [hjeq]
    calc min Δfl (γ * Δacc) ≤ min (Δstart k) (γ * Δacc) := min_le_min (hL5 k hk₀) le_rfl
      _ ≤ Δstart k * γ ^ j := hlocal
  -- the pred floor at the committed radius, and the all-f-tail contradiction
  refine R.fTail_pred_floor_false hη0 (K := max (max K (max a (max K₀ KL))) K₂)
    (fun k hk => hfK₁ k (le_trans (le_max_left _ _) hk))
    (pstar := c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))))
    (SqpCauchy.contract_threshold_pos hc₁ hε hκH hΔstarpos)
    (fun k hk => ?_) hL1
  have hk₁ : max K (max a (max K₀ KL)) ≤ k := le_trans (le_max_left _ _) hk
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  have hμ₃small : μ₃ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl :=
    le_trans (mul_le_mul_of_nonneg_right (le_trans hμ₃A hμμA) hθ0) (hsmall k hk)
  have hgate : μ₃ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k := by
    calc μ₃ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl := hμ₃small
      _ = min Δfl (γ * Δacc) := min_comm _ _
      _ ≤ R.Δ k := hfloor k hk
  have hK3 : K₃ ≤ k := le_trans (le_max_left _ _) (hKLk k hk₁)
  -- [CHANGED 2026-12-14, P-3] the floor value sits under the L3 ceiling ν₃
  have hγacc : γ * Δacc ≤ ν₃ :=
    le_trans (mul_le_of_le_one_left haccpos.le hγ1.le) (le_trans haccν (min_le_left _ _))
  rcases le_or_gt (R.Δ k) ν₃ with hle | hgt
  · -- the committed radius is inside the rows' range [μc·h, ν]: the band row
    exact cauchy_pred_floor hc₁.le hκH hε.le (hχK₁ k hk₁) hΔstarpos.le (hfloor k hk)
      (h3 k hK3 (hχK₁ k hk₁) (R.Δ k) (R.Δ_pos k) hgate hle)
  · -- above the ceiling: the separate above-ν row, anchored at ν₃
    have hgateν : μ₃ * (curM D.toLS (R.seq k)).θ ≤ ν₃ :=
      le_trans hμ₃small (le_trans (min_le_left _ _) hγacc)
    exact cauchy_pred_floor hc₁.le hκH hε.le (hχK₁ k hk₁) hΔstarpos.le
      (le_trans (min_le_right _ _) hγacc)
      (h3hi k hK3 (hχK₁ k hk₁) hgateν (R.Δ k) hgt)

end Tail

end

end SqpDriver

end GlobalizationProofs
