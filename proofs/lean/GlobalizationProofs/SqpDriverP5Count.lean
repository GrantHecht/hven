import GlobalizationProofs.SqpDriverP5

/-!
# The SQP driver transition model, P5'b: finite-horizon counting (pin 907091f84)

Status: **P5'b. PROVED 2026-12-18; REVIEWED 2026-12-18** (PROCESS rule 2). Statements:
`proofs/lean/notes/sqp-driver-p3p5-statements.md` §3.10 (P5'b items 1-4) and §3.13 (the combined
count, a further statement approved to prove on 2026-12-17). Code pin `907091f84`; scope: both
experimental radius keys off.

Witnesses: non-vacuity `SqpDriverZeroTolWitness` (criticality measure identically zero, counts
vacuous); content witness: `SqpDriverP5Witness2DApply` (`p5_w2_shipped_combined`,
`p5_w2_shipped_fStretch`, `p5_w2_regime5_combined`, `p5_w2_regime5_fStretch`: the counts on a
shipped-tolerance prefix with `χ ≥ 1/200`), added and REVIEWED 2026-12-18. The gap it exposed is
CLOSED (first correction of 2026-12-18, REVIEWED 2026-12-18): `regime5_fStretch_count` and
`regime5_combined_count` did not export `extract_prefix`'s `proj (seq (ι M)) = proj (seq N)`, so
their `M` was bounded only from above; both now export it (strengthenings, names kept), and the
witness reads `M = 3` from the driver forms alone (`p5_w2_regime5_combined_reach`,
`p5_w2_regime5_fStretch_reach`). Second correction of 2026-12-18 (REVIEWED 2026-12-18 by check; rider of
the 2026-12-18 witness review): both, and `extract_prefix`, also export that every major of `[K₀, N)`
other than the stretch ends is a stay that keeps the point and the width, and that each stretch
end commits or resumes; so the `M` erased steps are the run's commits and resumes in `[K₀, N)`.

## What is proved

* The analysis layer, on any finite classified run `CritPrefix`:
  - `accept_pt`, `ladder_pt`: the per-major content of the merged `sq1_accept_radius` and of the
    trichotomy's ladder floor, at one point, with the ceiling given by its properties;
  - `sq1_fStretch_count` (item 1): `(b − a)·fDec ≤ φ_a − L` on one f-stretch under the gate;
  - `hStretch_width` (item 2), `hStretch_count` (item 3, the weaker companion: it needs a floor
    on `h`);
  - **`sq1_combined_count`** and its closed form `sq1_combined_bound`: on a restore-free stretch
    with `χ ≥ ε`, the h-type commits are at most `H̄ = ⌊log_ρ(hGate/τ_a)⌋₊ + 1` with NO floor on
    `h`, and all commits at most `N(ε) = H̄ + (H̄ + 1)·(U − L)/fDecC`.
* On the driver: `regime5_fStretch_count` (item 4) and the HEADLINE **`regime5_combined_count`**.
  Both export that the erased range reaches `N` (`proj (seq (ι M)) = proj (seq N)`, correction of
  2026-12-18), so their bounds are bounds on the run's actual commits in `[K₀, N)`.

**Why a second ceiling.** The merged `sq1_accept_radius` builds its acceptance ceiling with the
LINEAR membership term `2τ/(nmM)`. Then the f-gate is linear in the width, `c(ε)·τ`, and an h-type
commit (`h_old > c·τ`, `h_old ≤ τ`) is consistent at every scale when `c < 1`: the h-count is not
bounded. L7h itself gives the SQUARE-ROOT term `√(2τ/(nmM))` (`½nmMΔ² ≤ τ`); with it the f-gate is
of order `√τ`, so an h-type commit forces `τ > hGate` (`gate_width`), a width floor with no
assumption on `h`. `accCeilS`, `slopeS`, `fGate`, `hGate`, `fDecC` are new definitions; no merged
statement changes.

**CONDITIONAL SCHEMAS** (PROCESS rule 3): the L-rows (L3, L7), the gate `hsmall` (items 1 and 4),
the upper bound `hU` (L1⁺) and `hmem` (the combined count) are hypotheses; on the driver also
`extract_prefix`'s, with `Regime5` [I], pending `P5-RG5-CENSUS`.

**The L-rows bind only at TRIED radii** (2026-12-18, review rider; it replaces "unassertable").
The rows quantify over every radius in their premise range, but every proof here reads them only
at the rungs of a stretch's ladder: the rejected rungs (`sq1_ladder_floor` evaluates the
acceptance interval only at `Δstart·γ^i`, `i < j`) and the committed rung (`ladder_pt`). On the
driver those are the radii the run tried, where `TrialConformN` fixes the map to the run's
recorded values; at an untried radius the map is free, and `Vals` realizes every finite reading
(`vals_realize`), so the map can be given values that meet the rows there (a large enough
`pred`, a trial with `θ = 0` and `φ = φ_cur − pred`). The counts' bounds do not read the map. So
the hypothesis family is equivalent to the rows at the tried radii in the premise range, read at
the recorded `pred_df`, `f` and `h`: checkable on a trace given the constants (`P5-LROWS`,
`contracts/LINUX-WORKLIST.md`). [Argued; the realizability step `vals_realize` is proved.]

**Dropped hypotheses** (2026-12-18): `sq1_fStretch_count` drops `hμc : 0 < μc` and
`hμ₆ : 0 < μ₆`; `regime5_fStretch_count` drops the premise `0 < μc`; the combined count's draft
`hμc`, `hμ₆` are not taken. None is read by a proof.

## Tolerance gaps (PROCESS rule 7)

As `SqpDriverP5`: ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads `Rd.toR`, exact ℝ halving (FP-1);
the trial-family reading of the radius; `σA = η` (H1); `FunnelStrategy` only; production build
only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open SqpCriticality Filter Topology Classical

/-! ## 1. Constants -/

/-- The acceptance ceiling `Δacc` of `sq1_accept_radius`, written out. -/
def accCeil (η ε c₁ κH n m M ν τlo : ℝ) : ℝ :=
  min ν (min 1 (min (2 * τlo / (n * m * M)) (min (ε / (1 + κH)) ((1 - η) * c₁ * ε / (n * M)))))

/-- The compatibility slope `μ` of `sq1_accept_radius`, written out. -/
def accSlope (P : FunnelParams) (μA ε c₁ Δacc : ℝ) : ℝ := max μA (max 1 (P.δ * Δacc / (c₁ * ε)))

/-- The guaranteed decrease of `f` per f-type commit: `η·c₁·ε·min(ε/(1+κH), min(Δfl, γ·Δacc))`. -/
def fDec (η ε c₁ κH Δfl γ Δacc : ℝ) : ℝ :=
  η * (c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))))

/-- The width contraction factor of one h-type step: `ρ = κ + (1 − κ)·β < 1`. -/
def hRho (P : FunnelParams) : ℝ := P.κ + (1 - P.κ) * P.β

/-! ## 1b. The combined count's constants (the square-root membership ceiling) -/

/-- The width-free part of the acceptance ceiling. -/
def accK (η ε c₁ κH n M ν : ℝ) : ℝ :=
  min ν (min 1 (min (ε / (1 + κH)) ((1 - η) * c₁ * ε / (n * M))))

/-- The acceptance ceiling with the membership term in square-root form:
`½·n·m·M·Δ² ≤ τ ⇔ Δ ≤ √(2τ/(nmM))` (L7h's own bound). `accCeil` uses the linear form
`2τ/(nmM)`, which suffices for one stretch but makes the f-gate linear in the width. -/
def accCeilS (η ε c₁ κH n m M ν τ : ℝ) : ℝ :=
  min (accK η ε c₁ κH n M ν) (Real.sqrt (2 * τ / (n * m * M)))

/-- The width-free compatibility slope: it dominates `accSlope` at every width. -/
def slopeS (P : FunnelParams) (μA η ε c₁ κH n M ν : ℝ) : ℝ :=
  max μA (max 1 (P.δ * accK η ε c₁ κH n M ν / (c₁ * ε)))

/-- The f-gate at width `τ`: at `h ≤ fGate τ` the committed step is f-type. -/
def fGate (P : FunnelParams) (μA η ε c₁ κH n m M ν Δfl γ τ : ℝ) : ℝ :=
  min (γ * accCeilS η ε c₁ κH n m M ν τ) Δfl / slopeS P μA η ε c₁ κH n M ν

/-- The width floor at an h-type commit (no floor on `h` assumed). -/
def hGate (P : FunnelParams) (μA η ε c₁ κH n m M ν Δfl γ : ℝ) : ℝ :=
  min (Δfl / slopeS P μA η ε c₁ κH n M ν)
    (min (γ * accK η ε c₁ κH n M ν / slopeS P μA η ε c₁ κH n M ν)
      (2 * γ ^ 2 / (n * m * M * slopeS P μA η ε c₁ κH n M ν ^ 2)))

/-- The guaranteed decrease of `f` per f-type commit with `χ ≥ ε` on a restore-free stretch whose
width stays at least `τlo`: below the f-gate through the certificate, above it through the
switching test. -/
def fDecC (P : FunnelParams) (μA η ε c₁ κH n m M ν Δfl γ τlo : ℝ) : ℝ :=
  η * min (c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * accCeilS η ε c₁ κH n m M ν τlo))))
    (P.δ * fGate P μA η ε c₁ κH n m M ν Δfl γ τlo ^ 2)

section ConstS

variable (P : FunnelParams) {μA η ε c₁ κH n m M ν Δfl γ : ℝ}

/-- The properties of `accK`. -/
theorem accK_props (hη1 : η < 1) (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hn : 0 < n)
    (hM : 0 < M) (hν : 0 < ν) :
    0 < accK η ε c₁ κH n M ν ∧ accK η ε c₁ κH n M ν ≤ ν ∧ accK η ε c₁ κH n M ν ≤ 1 ∧
      accK η ε c₁ κH n M ν ≤ ε / (1 + κH) ∧
      accK η ε c₁ κH n M ν ≤ (1 - η) * c₁ * ε / (n * M) := by
  have h1η : (0 : ℝ) < 1 - η := by linarith
  refine ⟨lt_min hν (lt_min one_pos (lt_min (by positivity) ?_)), min_le_left _ _,
    le_trans (min_le_right _ _) (min_le_left _ _),
    le_trans (min_le_right _ _) (le_trans (min_le_right _ _) (min_le_left _ _)),
    le_trans (min_le_right _ _) (le_trans (min_le_right _ _) (min_le_right _ _))⟩
  exact div_pos (mul_pos (mul_pos h1η hc₁) hε) (by positivity)

/-- The properties of `accCeilS` the acceptance interval reads (at a positive width). -/
theorem accCeilS_props (hη1 : η < 1) (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hn : 0 < n)
    (hm : 0 < m) (hM : 0 < M) (hν : 0 < ν) {τ : ℝ} (hτ : 0 < τ) :
    0 < accCeilS η ε c₁ κH n m M ν τ ∧ accCeilS η ε c₁ κH n m M ν τ ≤ accK η ε c₁ κH n M ν ∧
      1 / 2 * n * m * M * accCeilS η ε c₁ κH n m M ν τ ^ 2 ≤ τ := by
  obtain ⟨hK0, -⟩ := accK_props hη1 hε hc₁ hκH hn hM hν
  have hnmM : (0 : ℝ) < n * m * M := by positivity
  refine ⟨lt_min hK0 (Real.sqrt_pos.mpr (by positivity)), min_le_left _ _, ?_⟩
  have hA0 : 0 ≤ accCeilS η ε c₁ κH n m M ν τ := le_min hK0.le (Real.sqrt_nonneg _)
  have h1 : accCeilS η ε c₁ κH n m M ν τ ^ 2 ≤ 2 * τ / (n * m * M) := by
    calc accCeilS η ε c₁ κH n m M ν τ ^ 2 ≤ Real.sqrt (2 * τ / (n * m * M)) ^ 2 :=
          pow_le_pow_left₀ hA0 (min_le_right _ _) 2
      _ = 2 * τ / (n * m * M) := Real.sq_sqrt (by positivity)
  rw [le_div_iff₀ hnmM] at h1
  nlinarith

/-- `accCeilS` is monotone in the width. -/
theorem accCeilS_mono (hn : 0 < n) (hm : 0 < m) (hM : 0 < M) {τ τ' : ℝ} (h : τ ≤ τ') :
    accCeilS η ε c₁ κH n m M ν τ ≤ accCeilS η ε c₁ κH n m M ν τ' := by
  unfold accCeilS
  exact min_le_min le_rfl (Real.sqrt_le_sqrt (div_le_div_of_nonneg_right (by linarith)
    (by positivity)))

/-- The properties of `slopeS`: it dominates `μA`, `1` and the switching budget at every ceiling `≤ accK`. -/
theorem slopeS_props (hε : 0 < ε) (hc₁ : 0 < c₁) :
    μA ≤ slopeS P μA η ε c₁ κH n M ν ∧ 1 ≤ slopeS P μA η ε c₁ κH n M ν ∧
      ∀ A, A ≤ accK η ε c₁ κH n M ν → P.δ * A ≤ c₁ * ε * slopeS P μA η ε c₁ κH n M ν := by
  have hc : 0 < c₁ * ε := mul_pos hc₁ hε
  refine ⟨le_max_left _ _, le_trans (le_max_left 1 _) (le_max_right _ _), fun A hA => ?_⟩
  have h : P.δ * accK η ε c₁ κH n M ν / (c₁ * ε) ≤ slopeS P μA η ε c₁ κH n M ν :=
    le_trans (le_max_right 1 _) (le_max_right _ _)
  rw [div_le_iff₀ hc] at h
  nlinarith [mul_le_mul_of_nonneg_left hA P.hδ.le]

/-- `fGate` is monotone in the width. -/
theorem fGate_mono (hn : 0 < n) (hm : 0 < m) (hM : 0 < M) (hγ : 0 ≤ γ) {τ τ' : ℝ} (h : τ ≤ τ') :
    fGate P μA η ε c₁ κH n m M ν Δfl γ τ ≤ fGate P μA η ε c₁ κH n m M ν Δfl γ τ' := by
  unfold fGate
  rcases le_or_gt 0 (slopeS P μA η ε c₁ κH n M ν) with h0 | h0
  · exact div_le_div_of_nonneg_right
      (min_le_min (mul_le_mul_of_nonneg_left (accCeilS_mono hn hm hM h) hγ) le_rfl) h0
  · have := (max_lt_iff.mp h0).2
    have := lt_of_le_of_lt (le_max_left 1 _) this
    linarith

/-- **The width at an h-type commit**: at a width `τ ≤ hGate` the f-gate is at least `τ`. So an
h-type commit, whose `h_old` is above the gate and at most the width, has width `> hGate`. -/
theorem gate_width (hε : 0 < ε) (hc₁ : 0 < c₁) (hn : 0 < n)
    (hm : 0 < m) (hM : 0 < M) (hγ : 0 < γ) {τ : ℝ} (hτ : 0 < τ)
    (h : τ ≤ hGate P μA η ε c₁ κH n m M ν Δfl γ) : τ ≤ fGate P μA η ε c₁ κH n m M ν Δfl γ τ := by
  obtain ⟨-, hμ1, -⟩ := slopeS_props P (μA := μA) (η := η) (κH := κH) (n := n) (M := M) (ν := ν)
    hε hc₁
  set μ := slopeS P μA η ε c₁ κH n M ν with hμ
  have hμ0 : 0 < μ := by linarith
  have hnmM : (0 : ℝ) < n * m * M := by positivity
  have h1 : τ ≤ Δfl / μ := le_trans h (min_le_left _ _)
  have h2 : τ ≤ γ * accK η ε c₁ κH n M ν / μ :=
    le_trans h (le_trans (min_le_right _ _) (min_le_left _ _))
  have h3 : τ ≤ 2 * γ ^ 2 / (n * m * M * μ ^ 2) :=
    le_trans h (le_trans (min_le_right _ _) (min_le_right _ _))
  unfold fGate
  rw [le_div_iff₀ hμ0]
  rw [le_div_iff₀ hμ0] at h1 h2
  refine le_min ?_ h1
  unfold accCeilS
  rw [mul_min_of_nonneg _ _ hγ.le]
  refine le_min h2 ?_
  -- τ·μ ≤ γ·√(2τ/(nmM)) ⇐ (τμ/γ)² ≤ 2τ/(nmM)
  have hx : 0 ≤ 2 * τ / (n * m * M) := by positivity
  rw [← div_le_iff₀' hγ, Real.le_sqrt (by positivity) hx]
  rw [le_div_iff₀ (by positivity)] at h3
  rw [le_div_iff₀ hnmM, div_pow]
  rw [div_mul_eq_mul_div, div_le_iff₀ (by positivity)]
  nlinarith [mul_le_mul_of_nonneg_left h3 (le_of_lt hτ)]

/-- `hGate` is positive. -/
theorem hGate_pos (hη1 : η < 1) (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hn : 0 < n)
    (hm : 0 < m) (hM : 0 < M) (hν : 0 < ν) (hγ : 0 < γ) (hΔfl : 0 < Δfl) :
    0 < hGate P μA η ε c₁ κH n m M ν Δfl γ := by
  obtain ⟨-, hμ1, -⟩ := slopeS_props P (μA := μA) (η := η) (κH := κH) (n := n) (M := M) (ν := ν)
    hε hc₁
  obtain ⟨hK, -⟩ := accK_props hη1 hε hc₁ hκH hn hM hν
  have hμ0 : 0 < slopeS P μA η ε c₁ κH n M ν := by linarith
  unfold hGate
  exact lt_min (div_pos hΔfl hμ0) (lt_min (div_pos (mul_pos hγ hK) hμ0) (by positivity))

end ConstS

/-- The h-commit bound of the combined count: `⌊log_ρ(hGate/τ_a)⌋₊ + 1`, i.e.
`1 + log(τ_a/hGate)/log(1/ρ)` rounded down. -/
def hMax (P : FunnelParams) (g τ : ℝ) : ℕ := ⌊Real.logb (hRho P) (g / τ)⌋₊ + 1

/-- The combined count `N(ε) = H̄ + (H̄ + 1)·(U − L)/fDecC` with `H̄ = hMax`. -/
def nEps (P : FunnelParams) (g τ U L d : ℝ) : ℝ := hMax P g τ + (hMax P g τ + 1) * (U - L) / d

/-! ## 2. One point: the acceptance interval, the ladder floor, the pred floor -/

section Point

variable {X : Type} (P : FunnelParams) (D : CritData X)

/-- **The acceptance interval at one point** (the per-major content of `sq1_accept_radius`, with
the ceiling `Δacc` given by its properties): at criticality `ε ≤ χ`, width `τlo ≤ τ`, every
compatible radius in `[μ·h, Δacc]` is an f-type acceptance. Membership from L7h against `τlo`,
switching from the certificate against `δ·h²`, Armijo from L7f. -/
theorem accept_pt {η : ℝ} (hη1 : η < 1) (st : St X ℝ)
    {ε c₁ κH μc ν n m M τlo Δacc μ : ℝ} (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH)
    (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hχ : ε ≤ D.crit st.x)
    (hL3 : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit st.x) Δ (D.pred st.x Δ))
    (hL7f : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      D.pred st.x Δ - n * M * Δ ^ 2 ≤ (curM D.toLS st).φ - (trialM D.toLS st Δ).φ)
    (hL7h : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS st Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hτ : τlo ≤ st.s) (hmemC : 1 / 2 * n * m * M * Δacc ^ 2 ≤ τlo)
    (hΔν : Δacc ≤ ν) (hΔB : Δacc ≤ ε / (1 + κH)) (hΔC : Δacc ≤ (1 - η) * c₁ * ε / (n * M))
    (hμc : μc ≤ μ) (hμ1 : 1 ≤ μ) (hμδ : P.δ * Δacc ≤ c₁ * ε * μ) :
    ∀ Δ, 0 < Δ → μ * (curM D.toLS st).θ ≤ Δ → Δ ≤ Δacc →
      FStep (P.strategy P.klvUpdate) η D.toLS st Δ := by
  intro Δ hΔ0 hμΔ hΔle
  have hnM : (0 : ℝ) < n * M := mul_pos hn hM
  have h1κ : (0 : ℝ) < 1 + κH := by linarith
  have h1η : (0 : ℝ) < 1 - η := by linarith
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS st).θ := (curM D.toLS st).θ_nonneg
  have hμpos : (0 : ℝ) < μ := by linarith
  have hgate : μc * (curM D.toLS st).θ ≤ Δ :=
    le_trans (mul_le_mul_of_nonneg_right hμc hθ0) hμΔ
  have hΔν' : Δ ≤ ν := le_trans hΔle hΔν
  have hΔB' : Δ ≤ ε / (1 + κH) := le_trans hΔle hΔB
  have hpred : c₁ * (ε * Δ) ≤ D.pred st.x Δ := by
    have hfloor := cauchy_pred_floor hc₁.le hκH hε.le hχ hΔ0.le le_rfl (hL3 Δ hΔ0 hgate hΔν')
    rwa [min_eq_right hΔB'] at hfloor
  refine (SqpQuadratic.fStep_iff_code P P.klvUpdate η D.toPredData st Δ).mpr ⟨?_, ?_, ?_⟩
  · -- membership: θ(trial) ≤ ½nmMΔ² ≤ ½nmMΔacc² ≤ τlo ≤ τ
    have h7h := hL7h Δ hΔ0 hgate hΔν'
    have hsq : Δ ^ 2 ≤ Δacc ^ 2 := pow_le_pow_left₀ hΔ0.le hΔle 2
    have hnmM : 0 ≤ 1 / 2 * n * m * M := by positivity
    show (D.meas (D.trial st.x Δ)).θ ≤ st.s
    calc (D.meas (D.trial st.x Δ)).θ ≤ 1 / 2 * n * m * M * Δ ^ 2 := h7h
      _ ≤ 1 / 2 * n * m * M * Δacc ^ 2 := mul_le_mul_of_nonneg_left hsq hnmM
      _ ≤ τlo := hmemC
      _ ≤ st.s := hτ
  · -- switching: δ·h² ≤ c₁·ε·Δ ≤ pred
    show P.δ * (D.meas st.x).θ ^ 2 ≤ D.pred st.x Δ
    have hθ : (curM D.toLS st).θ = (D.meas st.x).θ := rfl
    rw [← hθ]
    have hθΔ : (curM D.toLS st).θ ≤ Δ / μ := by rw [le_div_iff₀ hμpos]; linarith
    have hθ2 : (curM D.toLS st).θ ^ 2 ≤ (Δ / μ) ^ 2 := pow_le_pow_left₀ hθ0 hθΔ 2
    have e1 : P.δ * (Δ / μ) ^ 2 ≤ c₁ * ε * Δ / μ := by
      rw [div_pow, mul_div_assoc', div_le_div_iff₀ (by positivity) hμpos]
      have : P.δ * Δ ^ 2 * μ ≤ c₁ * ε * Δ * μ ^ 2 := by
        have h2 : P.δ * Δ ≤ c₁ * ε * μ := le_trans (mul_le_mul_of_nonneg_left hΔle P.hδ.le) hμδ
        nlinarith [mul_le_mul_of_nonneg_right h2 (mul_nonneg hΔ0.le hμpos.le)]
      linarith
    have e2 : c₁ * ε * Δ / μ ≤ c₁ * ε * Δ := div_le_self (by positivity) hμ1
    nlinarith [mul_le_mul_of_nonneg_left hθ2 P.hδ.le]
  · -- Armijo
    show η * D.pred st.x Δ ≤ (D.meas st.x).φ - (D.meas (D.trial st.x Δ)).φ
    have h7f := hL7f Δ hΔ0 hgate hΔν'
    have hΔC' : Δ ≤ (1 - η) * c₁ * ε / (n * M) := le_trans hΔle hΔC
    have h8 : Δ * (n * M) ≤ (1 - η) * c₁ * ε := (le_div_iff₀ hnM).mp hΔC'
    have h7 : n * M * Δ ^ 2 ≤ (1 - η) * (c₁ * (ε * Δ)) := by
      have := mul_le_mul_of_nonneg_right h8 hΔ0.le
      nlinarith
    have h9 : (1 - η) * (c₁ * (ε * Δ)) ≤ (1 - η) * D.pred st.x Δ :=
      mul_le_mul_of_nonneg_left hpred h1η.le
    change D.pred st.x Δ - n * M * Δ ^ 2 ≤ (D.meas st.x).φ - (D.meas (D.trial st.x Δ)).φ at h7f
    linarith

/-- **The ladder floor and the pred floor at one point** (SQ1-T2b with the acceptance interval and
the certificate, as in the merged trichotomy's f-branch, at one major): under the gate
`μ·h ≤ min(γ·Δacc, Δfl)`, the committed rung is at least `Δ⋆ = min(Δfl, γ·Δacc)`, its `pred_df`
is at least `c₁·ε·min(ε/(1+κH), Dst)`, and the switching test holds there. -/
theorem ladder_pt {η : ℝ} (hη1 : η < 1) (st : St X ℝ)
    {ε c₁ κH μc ν n m M τlo Δacc μ : ℝ} (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH)
    (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hχ : ε ≤ D.crit st.x)
    (hL3 : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit st.x) Δ (D.pred st.x Δ))
    (hL3hi : μc * (curM D.toLS st).θ ≤ ν → ∀ Δ, ν < Δ →
      Sq1Cert c₁ κH (D.crit st.x) ν (D.pred st.x Δ))
    (hL7f : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      D.pred st.x Δ - n * M * Δ ^ 2 ≤ (curM D.toLS st).φ - (trialM D.toLS st Δ).φ)
    (hL7h : ∀ Δ, 0 < Δ → μc * (curM D.toLS st).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS st Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hτ : τlo ≤ st.s) (hmemC : 1 / 2 * n * m * M * Δacc ^ 2 ≤ τlo) (hacc : 0 < Δacc)
    (hΔν : Δacc ≤ ν) (hΔB : Δacc ≤ ε / (1 + κH)) (hΔC : Δacc ≤ (1 - η) * c₁ * ε / (n * M))
    (hμc : μc ≤ μ) (hμ1 : 1 ≤ μ) (hμδ : P.δ * Δacc ≤ c₁ * ε * μ)
    {Δfl γ μ₆ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) (hμ₆ : μ₆ ≤ μ)
    {Δs Δk : ℝ} {j : ℕ} (hΔk : Δk = Δs * γ ^ j)
    (hleast : ∀ i < j, μ₆ * (curM D.toLS st).θ ≤ Δs * γ ^ i →
      ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS st (Δs * γ ^ i))
    (hL5 : Δfl ≤ Δs) (hsmall : μ * (curM D.toLS st).θ ≤ min (γ * Δacc) Δfl) :
    min Δfl (γ * Δacc) ≤ Δk ∧
      c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))) ≤ D.pred st.x Δk ∧
      P.δ * (curM D.toLS st).θ ^ 2 ≤ D.pred st.x Δk := by
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS st).θ := (curM D.toLS st).θ_nonneg
  have hμpos : (0 : ℝ) < μ := by linarith
  have hΔs : 0 < Δs := lt_of_lt_of_le hΔfl hL5
  have hacc' := accept_pt P D hη1 st hε hc₁ hκH hn hm hM hχ hL3 hL7f hL7h hτ hmemC hΔν hΔB hΔC
    hμc hμ1 hμδ
  have hlocal := sq1_ladder_floor hγ0 hγ1 hΔs hacc hμpos.le hθ0
    (le_trans hsmall (min_le_left _ _)) (le_trans hsmall (le_trans (min_le_right _ _) hL5))
    (Acceptable (P.strategy P.klvUpdate) η D.toLS st)
    (fun Δ hΔ0 hμΔ hΔle => Or.inl (hacc' Δ hΔ0 hμΔ hΔle))
    (fun i hij hgi => hleast i hij (le_trans (mul_le_mul_of_nonneg_right hμ₆ hθ0) hgi))
  have hfloor : min Δfl (γ * Δacc) ≤ Δk := by
    rw [hΔk]
    exact le_trans (min_le_min hL5 le_rfl) hlocal
  have hstar : 0 < min Δfl (γ * Δacc) := lt_min hΔfl (mul_pos hγ0 hacc)
  have hγacc : γ * Δacc ≤ Δacc := mul_le_of_le_one_left hacc.le hγ1.le
  have hstarν : min Δfl (γ * Δacc) ≤ ν := le_trans (min_le_right _ _) (le_trans hγacc hΔν)
  have hμcsmall : μc * (curM D.toLS st).θ ≤ min Δfl (γ * Δacc) := by
    rw [min_comm]
    exact le_trans (mul_le_mul_of_nonneg_right hμc hθ0) hsmall
  have hΔk0 : 0 < Δk := lt_of_lt_of_le hstar hfloor
  have hpred : c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))) ≤ D.pred st.x Δk := by
    rcases le_or_gt Δk ν with hle | hgt
    · exact cauchy_pred_floor hc₁.le hκH hε.le hχ hstar.le hfloor
        (hL3 Δk hΔk0 (le_trans hμcsmall hfloor) hle)
    · exact cauchy_pred_floor hc₁.le hκH hε.le hχ hstar.le hstarν
        (hL3hi (le_trans hμcsmall hstarν) Δk hgt)
  refine ⟨hfloor, hpred, ?_⟩
  -- switching: δ·h² ≤ c₁·ε·Dst ≤ pred
  have hstarB : min Δfl (γ * Δacc) ≤ ε / (1 + κH) :=
    le_trans (min_le_right _ _) (le_trans hγacc hΔB)
  rw [min_eq_right hstarB] at hpred
  have hθΔ : (curM D.toLS st).θ ≤ min Δfl (γ * Δacc) / μ := by
    rw [le_div_iff₀ hμpos, min_comm]; linarith
  have hθ2 : (curM D.toLS st).θ ^ 2 ≤ (min Δfl (γ * Δacc) / μ) ^ 2 := pow_le_pow_left₀ hθ0 hθΔ 2
  set Dst := min Δfl (γ * Δacc) with hDst
  have hstarA : Dst ≤ Δacc := le_trans (min_le_right _ _) hγacc
  have e1 : P.δ * (Dst / μ) ^ 2 ≤ c₁ * ε * Dst := by
    rw [div_pow, mul_div_assoc', div_le_iff₀ (by positivity)]
    have h2 : P.δ * Dst ≤ c₁ * ε * μ := le_trans (mul_le_mul_of_nonneg_left hstarA P.hδ.le) hμδ
    have h3 : c₁ * ε * μ * Dst ≤ c₁ * ε * Dst * μ ^ 2 := by
      have h0 : 0 ≤ c₁ * ε * Dst := by positivity
      have hμμ : μ ≤ μ ^ 2 := by nlinarith
      calc c₁ * ε * μ * Dst = (c₁ * ε * Dst) * μ := by ring
        _ ≤ (c₁ * ε * Dst) * μ ^ 2 := mul_le_mul_of_nonneg_left hμμ h0
    nlinarith [mul_le_mul_of_nonneg_right h2 hstar.le]
  nlinarith [mul_le_mul_of_nonneg_left hθ2 P.hδ.le]

/-- The properties of `accCeil` the acceptance interval reads. -/
theorem accCeil_props {η ε c₁ κH n m M ν τ : ℝ} (hη1 : η < 1) (hε : 0 < ε) (hc₁ : 0 < c₁)
    (hκH : 0 ≤ κH) (hn : 0 < n) (hm : 0 < m) (hM : 0 < M) (hν : 0 < ν) (hτ : 0 < τ) :
    0 < accCeil η ε c₁ κH n m M ν τ ∧ accCeil η ε c₁ κH n m M ν τ ≤ ν ∧
      accCeil η ε c₁ κH n m M ν τ ≤ ε / (1 + κH) ∧
      accCeil η ε c₁ κH n m M ν τ ≤ (1 - η) * c₁ * ε / (n * M) ∧
      1 / 2 * n * m * M * accCeil η ε c₁ κH n m M ν τ ^ 2 ≤ τ := by
  have h1η : (0 : ℝ) < 1 - η := by linarith
  have hnmM : (0 : ℝ) < n * m * M := by positivity
  set A := accCeil η ε c₁ κH n m M ν τ with hA
  have hA0 : 0 < A := by
    refine lt_min hν (lt_min one_pos (lt_min (by positivity) (lt_min (by positivity) ?_)))
    exact div_pos (mul_pos (mul_pos h1η hc₁) hε) (by positivity)
  have hA1 : A ≤ 1 := le_trans (min_le_right _ _) (min_le_left _ _)
  have hAT : A ≤ 2 * τ / (n * m * M) :=
    le_trans (min_le_right _ _) (le_trans (min_le_right _ _) (min_le_left _ _))
  refine ⟨hA0, min_le_left _ _, ?_, ?_, ?_⟩
  · exact le_trans (min_le_right _ _) (le_trans (min_le_right _ _)
      (le_trans (min_le_right _ _) (min_le_left _ _)))
  · exact le_trans (min_le_right _ _) (le_trans (min_le_right _ _)
      (le_trans (min_le_right _ _) (min_le_right _ _)))
  · have h2 : A * (n * m * M) ≤ 2 * τ := (le_div_iff₀ hnmM).mp hAT
    have h3 : A ^ 2 ≤ A := by nlinarith
    nlinarith [mul_le_mul_of_nonneg_left h3 hnmM.le]

/-- The properties of `accSlope` the acceptance interval reads. -/
theorem accSlope_props (P : FunnelParams) {μA ε c₁ Δacc : ℝ} (hε : 0 < ε) (hc₁ : 0 < c₁) :
    μA ≤ accSlope P μA ε c₁ Δacc ∧ 1 ≤ accSlope P μA ε c₁ Δacc ∧
      P.δ * Δacc ≤ c₁ * ε * accSlope P μA ε c₁ Δacc := by
  have hc : 0 < c₁ * ε := mul_pos hc₁ hε
  refine ⟨le_max_left _ _, le_trans (le_max_left 1 _) (le_max_right _ _), ?_⟩
  have h : P.δ * Δacc / (c₁ * ε) ≤ accSlope P μA ε c₁ Δacc :=
    le_trans (le_max_right 1 _) (le_max_right _ _)
  rw [div_le_iff₀ hc] at h; linarith

end Point

/-! ## 3. P5'b: the counts -/

section Counts

variable {X : Type} (P : FunnelParams) (D : CritData X)

/-- On consecutive f-type steps the width is kept. -/
theorem fStretch_width {η : ℝ} {N : ℕ} (R : CritPrefix P η D N) {a b : ℕ} (hbN : b ≤ N)
    (hf : ∀ k, a ≤ k → k < b → R.kind k = .fStep) :
    ∀ k, a ≤ k → k ≤ b → (R.seq k).s = (R.seq a).s := by
  intro k hk hkb
  induction k, hk using Nat.le_induction with
  | base => rfl
  | succ k hk ih =>
    obtain ⟨-, he⟩ := R.f_coh k (by omega) (hf k hk (by omega))
    rw [he]; exact ih (by omega)

/-- (P5'b-1) **The f-stretch count.** On consecutive f-type steps `[a, b)` of a finite
classified run with `χ ≥ ε`, at the explicit constants, `(b − a)·fDec ≤ φ_a − L`: at most
`N_f(ε) = (φ_a − L)/fDec` f-type steps with `χ ≥ ε` in a row. The width stays at `τ_a` on the
stretch, which is why `Δacc` is built at `τ_a`. **What it does not rule out:** f-stretches
alternating with h-type commits (each h-type commit shrinks the width, so `Δacc` and `fDec` shrink
from stretch to stretch); the bound on the whole alternation is `sq1_combined_count`.
CONDITIONAL SCHEMA (PROCESS rule 3): the L-rows and the gate `hsmall` are hypotheses. -/
theorem sq1_fStretch_count {η : ℝ} {N : ℕ}
    (R : CritPrefix P η D N) (hη0 : 0 < η) (hη1 : η < 1) {a b : ℕ} (hab : a ≤ b) (hbN : b ≤ N)
    (hf : ∀ k, a ≤ k → k < b → R.kind k = .fStep)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, a ≤ k → k < b → ε ≤ D.crit (R.seq k).x)
    {L : ℝ} (hL1 : L ≤ (curM D.toLS (R.seq b)).φ)
    {κH c₁ μc ν n m M : ℝ} (hκH : 0 ≤ κH) (hc₁ : 0 < c₁) (hν : 0 < ν)
    (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL3 : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    (hL3hi : ∀ k, a ≤ k → k < b → μc * (curM D.toLS (R.seq k)).θ ≤ ν → ∀ Δ, ν < Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ))
    (hL7f : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {Δfl γ μ₆ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1)
    (hL5 : ∀ k, a ≤ k → k < b → Δfl ≤ R.Δstart k)
    (hL6 : ∀ k, a ≤ k → k < b → ∃ j, R.Δ k = R.Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ R.Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (R.Δstart k * γ ^ i))
    (hτ : 0 < (R.seq a).s)
    (hsmall : ∀ k, a ≤ k → k < b →
      accSlope P (max μ₆ μc) ε c₁ (accCeil η ε c₁ κH n m M ν (R.seq a).s) *
          (curM D.toLS (R.seq k)).θ ≤
        min (γ * accCeil η ε c₁ κH n m M ν (R.seq a).s) Δfl) :
    ((b - a : ℕ) : ℝ) * fDec η ε c₁ κH Δfl γ (accCeil η ε c₁ κH n m M ν (R.seq a).s) ≤
      (curM D.toLS (R.seq a)).φ - L := by
  set Δacc := accCeil η ε c₁ κH n m M ν (R.seq a).s with hΔacc
  set μ := accSlope P (max μ₆ μc) ε c₁ Δacc with hμ
  obtain ⟨hA0, hAν, hAB, hAC, hAm⟩ := accCeil_props hη1 hε hc₁ hκH hn hm hM hν hτ
  obtain ⟨hμA, hμ1, hμδ⟩ := accSlope_props P (μA := max μ₆ μc) (Δacc := Δacc) hε hc₁
  have hwidth := fStretch_width P D R hbN hf
  have hstep : ∀ k, a ≤ k → k < b → fDec η ε c₁ κH Δfl γ Δacc ≤
      (curM D.toLS (R.seq k)).φ - (curM D.toLS (R.seq (k + 1))).φ := by
    intro k hk hkb
    obtain ⟨j, hj, hleast⟩ := hL6 k hk hkb
    have hlp := ladder_pt P D hη1 (R.seq k) hε hc₁ hκH hn hm hM (hχ k hk hkb) (hL3 k hk hkb)
      (hL3hi k hk hkb) (hL7f k hk hkb) (hL7h k hk hkb) (τlo := (R.seq a).s)
      (by rw [hwidth k hk hkb.le]) hAm hA0 hAν hAB hAC
      (le_trans (le_max_right _ _) hμA) hμ1 hμδ hΔfl hγ0 hγ1
      (le_trans (le_max_left _ _) hμA) hj hleast (hL5 k hk hkb) (hsmall k hk hkb)
    obtain ⟨hF, he⟩ := R.f_coh k (by omega) (hf k hk hkb)
    have harm := hF.2.2
    have hcur : curM D.toLS (R.seq (k + 1)) = trialM D.toLS (R.seq k) (R.Δ k) := by
      rw [he]; rfl
    rw [hcur]
    change (trialM D.toLS (R.seq k) (R.Δ k)).φ ≤
      (curM D.toLS (R.seq k)).φ + η * -(D.pred (R.seq k).x (R.Δ k)) at harm
    have := mul_le_mul_of_nonneg_left hlp.2.1 hη0.le
    unfold fDec; linarith
  have htel : ∀ k, a ≤ k → k ≤ b → ((k - a : ℕ) : ℝ) * fDec η ε c₁ κH Δfl γ Δacc ≤
      (curM D.toLS (R.seq a)).φ - (curM D.toLS (R.seq k)).φ := by
    intro k hk hkb
    induction k, hk using Nat.le_induction with
    | base => simp
    | succ k hk ih =>
      have h1 := ih (by omega)
      have h2 := hstep k hk (by omega)
      have e : ((k + 1 - a : ℕ) : ℝ) = ((k - a : ℕ) : ℝ) + 1 := by
        rw [show k + 1 - a = (k - a) + 1 by omega]; push_cast; ring
      rw [e]; linarith
  have := htel b hab le_rfl
  linarith

/-- The width after an h-type step: `τ' ≤ ρ·τ`, and `τ' ≥ κ·τ`. -/
theorem hStep_width {η : ℝ} {N : ℕ} (R : CritPrefix P η D N) {k : ℕ} (hk : k < N)
    (hh : R.kind k = .hStep) :
    (R.seq (k + 1)).s ≤ hRho P * (R.seq k).s ∧ P.κ * (R.seq k).s ≤ (R.seq (k + 1)).s ∧
      (curM D.toLS (R.seq (k + 1))).θ ≤ (R.seq (k + 1)).s := by
  obtain ⟨⟨hmem, -, hpr⟩, he⟩ := R.h_coh k hk hh
  have ht : (trialM D.toLS (R.seq k) (R.Δ k)).θ ≤ P.β * (R.seq k).s := hpr
  have hm' : (trialM D.toLS (R.seq k) (R.Δ k)).θ ≤ (R.seq k).s := hmem
  have h0 := (trialM D.toLS (R.seq k) (R.Δ k)).θ_nonneg
  have hs : (R.seq (k + 1)).s =
      (1 - P.κ) * (trialM D.toLS (R.seq k) (R.Δ k)).θ + P.κ * (R.seq k).s := by
    rw [he]; rfl
  have hcur : curM D.toLS (R.seq (k + 1)) = trialM D.toLS (R.seq k) (R.Δ k) := by rw [he]; rfl
  have hκ1 : 0 < 1 - P.κ := by linarith [P.hκ1]
  refine ⟨?_, ?_, ?_⟩
  · rw [hs]; unfold hRho
    nlinarith [mul_le_mul_of_nonneg_left ht hκ1.le]
  · rw [hs]; nlinarith [mul_nonneg hκ1.le h0]
  · rw [hs, hcur]; nlinarith [mul_le_mul_of_nonneg_left hm' P.hκ0.le]

/-- After an f-type step the point is in the funnel. -/
theorem fStep_mem {η : ℝ} {N : ℕ} (R : CritPrefix P η D N) {k : ℕ} (hk : k < N)
    (hf : R.kind k = .fStep) : (curM D.toLS (R.seq (k + 1))).θ ≤ (R.seq (k + 1)).s := by
  obtain ⟨⟨hmem, -, -⟩, he⟩ := R.f_coh k hk hf
  have hcur : curM D.toLS (R.seq (k + 1)) = trialM D.toLS (R.seq k) (R.Δ k) := by rw [he]; rfl
  rw [hcur, he]; exact hmem

/-- `0 ≤ ρ < 1`. -/
theorem hRho_props : 0 ≤ hRho P ∧ hRho P < 1 := by
  unfold hRho
  have := P.hκ0; have := P.hκ1; have := P.hβ0; have := P.hβ1
  constructor <;> nlinarith

/-- (P5'b-2) **The h-type companion.** On a restore-free stretch, every h-type step contracts the
width by `ρ = κ + (1 − κ)·β` and every f-type step keeps it: `τ_b ≤ ρ^{#h}·τ_a`. -/
theorem hStretch_width {η : ℝ} {N : ℕ}
    (R : CritPrefix P η D N) {a b : ℕ} (hab : a ≤ b) (hbN : b ≤ N)
    (hnr : ∀ k, a ≤ k → k < b → R.kind k ≠ .restore) :
    (R.seq b).s ≤ hRho P ^ ((Finset.Ico a b).filter (fun k => R.kind k = .hStep)).card *
      (R.seq a).s := by
  induction b, hab using Nat.le_induction with
  | base => simp
  | succ b hab ih =>
    have ih' := ih (by omega) (fun k h1 h2 => hnr k h1 (by omega))
    have hsplit : (Finset.Ico a (b + 1)).filter (fun k => R.kind k = .hStep) =
        if R.kind b = .hStep then insert b ((Finset.Ico a b).filter (fun k => R.kind k = .hStep))
        else (Finset.Ico a b).filter (fun k => R.kind k = .hStep) := by
      rw [show b + 1 = b.succ from rfl, Nat.Ico_succ_right_eq_insert_Ico hab, Finset.filter_insert]
    have hρ := hRho_props P
    cases hk : R.kind b with
    | fStep =>
      obtain ⟨-, he⟩ := R.f_coh b (by omega) hk
      rw [hsplit, ite_eq_right (by rw [hk]; simp), he]; exact ih'
    | hStep =>
      rw [hsplit, ite_eq_left hk, Finset.card_insert_of_notMem (by simp), pow_succ]
      have h1 := (hStep_width P D R (by omega) hk).1
      have hs0 : 0 ≤ (R.seq b).s := by
        have := (hStep_width P D R (by omega) hk)
        obtain ⟨⟨hmem, -, -⟩, -⟩ := R.h_coh b (by omega) hk
        exact le_trans (trialM D.toLS (R.seq b) (R.Δ b)).θ_nonneg hmem
      calc (R.seq (b + 1)).s ≤ hRho P * (R.seq b).s := h1
        _ ≤ hRho P * (hRho P ^ _ * (R.seq a).s) := mul_le_mul_of_nonneg_left ih' hρ.1
        _ = _ := by ring
    | restore => exact absurd hk (hnr b hab (by omega))

/-- (P5'b-3) **The h-count is finite under an h floor**: if `h ≥ hlo` at the end of a non-empty
restore-free stretch, then `hlo ≤ ρ^{#h}·τ_a`, i.e. `#h ≤ log(τ_a/hlo)/log(1/ρ)` (`h_b ≤ τ_b`,
membership after an accept). With `hlo = feasTol`, in contrapositive form: after more than
`log(τ_a/feasTol)/log(1/ρ)` h-type steps, `h < feasTol`, the FEASIBILITY conjunct of the
convergence test only. The weaker companion of `sq1_combined_count`, which needs no floor on
`h`. -/
theorem hStretch_count {η : ℝ} {N : ℕ}
    (R : CritPrefix P η D N) {a b : ℕ} (hab : a < b) (hbN : b ≤ N)
    (hnr : ∀ k, a ≤ k → k < b → R.kind k ≠ .restore) {hlo : ℝ}
    (hh : hlo ≤ (curM D.toLS (R.seq b)).θ) :
    hlo ≤ hRho P ^ ((Finset.Ico a b).filter (fun k => R.kind k = .hStep)).card * (R.seq a).s := by
  have hw := hStretch_width P D R hab.le hbN hnr
  have hmem : (curM D.toLS (R.seq b)).θ ≤ (R.seq b).s := by
    obtain ⟨b', rfl⟩ : ∃ b', b = b' + 1 := ⟨b - 1, by omega⟩
    cases hk : R.kind b' with
    | fStep => exact fStep_mem P D R (by omega) hk
    | hStep => exact (hStep_width P D R (by omega) hk).2.2
    | restore => exact absurd hk (hnr b' (by omega) (by omega))
  linarith

/-- The h-count of a stretch, one step longer. -/
theorem hcount_succ {η : ℝ} {N : ℕ} (R : CritPrefix P η D N) {a k : ℕ} (hk : a ≤ k) :
    ((Finset.Ico a (k + 1)).filter (fun i => R.kind i = .hStep)).card =
      ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card +
        (if R.kind k = .hStep then 1 else 0) := by
  rw [show k + 1 = k.succ from rfl, Nat.Ico_succ_right_eq_insert_Ico hk, Finset.filter_insert]
  split_ifs with h
  · rw [Finset.card_insert_of_notMem (by simp)]
  · rfl

/-- **The combined count** (P5'b, the further statement of 2026-12-17; approved to prove). On a
restore-free stretch `[a, b)` of a finite classified run with `χ ≥ ε` at every point:
(i) every h-type commit happens at a width `> hGate` (NO floor on `h` is assumed: the f-gate
`fGate τ` of the square-root ceiling is at least `τ` below `hGate`, and `h_old ≤ τ`), so the
number `H` of h-type commits satisfies `H = 0 ∨ hGate < ρ^(H-1)·τ_a`, i.e.
`H ≤ 1 + log(τ_a/hGate)/log(1/ρ)`; (ii) the width stays at least `τlo = min(τ_a, κ·hGate)`, and
every f-type commit pays at least `fDecC` at `τlo` (below the gate through the certificate,
above it through the switching test), so `#f·fDecC ≤ (H + 1)·(U − L)`.

Named hypotheses beyond the f-stretch count's: **`hU`**, f is bounded ABOVE along the stretch
(L1⁺; an h-type commit may raise `f`, so the f-decrease of one f-run cannot be carried over an
h-type commit without it; supplied e.g. by bounded iterates with `f` continuous, KLV26
Assumption 1's compactness), and **`hmem`**, the stretch starts inside its funnel (`h_a ≤ τ_a`).
`hmem` holds after every restoration resume at `af040ad00` (`resumeState_member`); it can fail
after a watchdog revert (warm full-step only, at most once), a B2 move, a full-step commit, a
zero-step commit from a point outside its funnel (the unjudged commit keeps `τ` and moves to `x`
or `x + v`), or a rollback (N1, N2: the restored snapshot's membership is not re-established).
(Re-pinned 2026-12-18: at `907091f84` `hmem` FAILED after a feasibility-arm resume that landed
outside its funnel; the shipped resume at `af040ad00` is floored at the resumed point.)
CONDITIONAL SCHEMA (PROCESS rule 3): the L-rows, `hU` and `hmem` are hypotheses. -/
theorem sq1_combined_count {η : ℝ} {N : ℕ}
    (R : CritPrefix P η D N) (hη0 : 0 < η) (hη1 : η < 1) {a b : ℕ} (hab : a ≤ b) (hbN : b ≤ N)
    (hnr : ∀ k, a ≤ k → k < b → R.kind k ≠ .restore)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, a ≤ k → k < b → ε ≤ D.crit (R.seq k).x)
    {L U : ℝ} (hL1 : ∀ k, a ≤ k → k ≤ b → L ≤ (curM D.toLS (R.seq k)).φ)
    (hU : ∀ k, a ≤ k → k ≤ b → (curM D.toLS (R.seq k)).φ ≤ U)
    {κH c₁ μc ν n m M : ℝ} (hκH : 0 ≤ κH) (hc₁ : 0 < c₁) (hν : 0 < ν)
    (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL3 : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    (hL3hi : ∀ k, a ≤ k → k < b → μc * (curM D.toLS (R.seq k)).θ ≤ ν → ∀ Δ, ν < Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ))
    (hL7f : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {Δfl γ μ₆ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1)
    (hL5 : ∀ k, a ≤ k → k < b → Δfl ≤ R.Δstart k)
    (hL6 : ∀ k, a ≤ k → k < b → ∃ j, R.Δ k = R.Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ R.Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (R.Δstart k * γ ^ i))
    (hτ : 0 < (R.seq a).s) (hmem : (curM D.toLS (R.seq a)).θ ≤ (R.seq a).s) :
    let H := ((Finset.Ico a b).filter (fun k => R.kind k = .hStep)).card
    let g := hGate P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ
    (H = 0 ∨ g < hRho P ^ (H - 1) * (R.seq a).s) ∧
      (((b - a - H : ℕ) : ℝ) *
          fDecC P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ (min (R.seq a).s (P.κ * g)) ≤
        (H + 1) * (U - L)) := by
  intro H g
  set μA := max μ₆ μc with hμAdef
  set μ := slopeS P μA η ε c₁ κH n M ν with hμdef
  set τlo := min (R.seq a).s (P.κ * g) with hτlodef
  obtain ⟨hμA, hμ1, hμδ⟩ := slopeS_props P (μA := μA) (η := η) (κH := κH) (n := n) (M := M)
    (ν := ν) hε hc₁
  obtain ⟨hK0, hKν, -, hKB, hKC⟩ := accK_props hη1 hε hc₁ hκH hn hM hν
  have hg : 0 < g := hGate_pos P hη1 hε hc₁ hκH hn hm hM hν hγ0 hΔfl
  have hτlo : 0 < τlo := lt_min hτ (mul_pos P.hκ0 hg)
  have hμ0 : 0 < μ := by linarith
  -- below the gate the commit is f-type and pays through the certificate
  have below : ∀ k, a ≤ k → k < b → 0 < (R.seq k).s →
      (curM D.toLS (R.seq k)).θ ≤ fGate P μA η ε c₁ κH n m M ν Δfl γ (R.seq k).s →
      c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * accCeilS η ε c₁ κH n m M ν (R.seq k).s))) ≤
          D.pred (R.seq k).x (R.Δ k) ∧
        P.δ * (curM D.toLS (R.seq k)).θ ^ 2 ≤ D.pred (R.seq k).x (R.Δ k) := by
    intro k hk hkb hτk hθ
    obtain ⟨hA0, hAK, hAm⟩ := accCeilS_props hη1 hε hc₁ hκH hn hm hM hν hτk
    obtain ⟨j, hj, hleast⟩ := hL6 k hk hkb
    have hsm : μ * (curM D.toLS (R.seq k)).θ ≤
        min (γ * accCeilS η ε c₁ κH n m M ν (R.seq k).s) Δfl := by
      unfold fGate at hθ; rw [le_div_iff₀ hμ0] at hθ; linarith
    obtain ⟨-, h2, h3⟩ := ladder_pt P D hη1 (R.seq k) hε hc₁ hκH hn hm hM (hχ k hk hkb)
      (hL3 k hk hkb) (hL3hi k hk hkb) (hL7f k hk hkb) (hL7h k hk hkb) le_rfl hAm hA0
      (le_trans hAK hKν) (le_trans hAK hKB) (le_trans hAK hKC)
      (le_trans (le_max_right _ _) hμA) hμ1 (hμδ _ hAK) hΔfl hγ0 hγ1
      (le_trans (le_max_left _ _) hμA) hj hleast (hL5 k hk hkb) hsm
    exact ⟨h2, h3⟩
  have hnoH : ∀ k, a ≤ k → k < b → 0 < (R.seq k).s → R.kind k = .hStep →
      fGate P μA η ε c₁ κH n m M ν Δfl γ (R.seq k).s < (curM D.toLS (R.seq k)).θ := by
    intro k hk hkb hτk hh
    by_contra hle
    push Not at hle
    obtain ⟨⟨-, hsw, -⟩, -⟩ := R.h_coh k (by omega) hh
    apply hsw
    show P.δ * (curM D.toLS (R.seq k)).θ ^ 2 ≤ -(-(D.pred (R.seq k).x (R.Δ k)))
    rw [neg_neg]; exact (below k hk hkb hτk hle).2
  -- the width and membership invariant
  have hinv : ∀ k, a ≤ k → k ≤ b →
      τlo ≤ (R.seq k).s ∧ (curM D.toLS (R.seq k)).θ ≤ (R.seq k).s := by
    intro k hk hkb
    induction k, hk using Nat.le_induction with
    | base => exact ⟨min_le_left _ _, hmem⟩
    | succ k hk ih =>
      obtain ⟨h1, h2⟩ := ih (by omega)
      cases hkk : R.kind k with
      | fStep =>
        obtain ⟨-, he⟩ := R.f_coh k (by omega) hkk
        refine ⟨by rw [he]; exact h1, fStep_mem P D R (by omega) hkk⟩
      | hStep =>
        have hgt := hnoH k hk (by omega) (lt_of_lt_of_le hτlo h1) hkk
        have hkg : g < (R.seq k).s := by
          by_contra hle; push Not at hle
          have := gate_width P (μA := μA) (η := η) (κH := κH) (ν := ν) (Δfl := Δfl) hε hc₁ hn
            hm hM hγ0 (lt_of_lt_of_le hτlo h1) hle
          linarith
        obtain ⟨-, hκ, hm'⟩ := hStep_width P D R (by omega) hkk
        refine ⟨le_trans (min_le_right _ _) (le_trans ?_ hκ), hm'⟩
        exact mul_le_mul_of_nonneg_left hkg.le P.hκ0.le
      | restore => exact absurd hkk (hnr k hk (by omega))
  -- (i) the h-count
  have hH : ∀ k, a ≤ k → k ≤ b →
      ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card = 0 ∨
        g < hRho P ^ (((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card - 1) *
          (R.seq a).s := by
    intro k hk hkb
    induction k, hk using Nat.le_induction with
    | base => left; simp
    | succ k hk ih =>
      rw [hcount_succ P D R hk]
      split_ifs with hkk
      · right
        rw [Nat.add_sub_cancel]
        have hτk := (hinv k hk (by omega)).1
        have hkg : g < (R.seq k).s := by
          by_contra hle; push Not at hle
          have := gate_width P (μA := μA) (η := η) (κH := κH) (ν := ν) (Δfl := Δfl) hε hc₁ hn
            hm hM hγ0 (lt_of_lt_of_le hτlo hτk) hle
          have := hnoH k hk (by omega) (lt_of_lt_of_le hτlo hτk) hkk
          have := (hinv k hk (by omega)).2
          linarith
        exact lt_of_lt_of_le hkg (hStretch_width P D R hk (by omega)
          (fun i h1 h2 => hnr i h1 (by omega)))
      · rw [add_zero]; exact ih (by omega)
  -- (ii) the potential
  set d := fDecC P μA η ε c₁ κH n m M ν Δfl γ τlo with hd
  have hfG0 : 0 ≤ fGate P μA η ε c₁ κH n m M ν Δfl γ τlo := by
    unfold fGate
    exact div_nonneg (le_min (mul_nonneg hγ0.le
      (accCeilS_props hη1 hε hc₁ hκH hn hm hM hν hτlo).1.le) hΔfl.le) hμ0.le
  have hfdec : ∀ k, a ≤ k → k < b → R.kind k = .fStep →
      d ≤ (curM D.toLS (R.seq k)).φ - (curM D.toLS (R.seq (k + 1))).φ := by
    intro k hk hkb hkk
    obtain ⟨hτk, -⟩ := hinv k hk hkb.le
    have hτk0 : 0 < (R.seq k).s := lt_of_lt_of_le hτlo hτk
    obtain ⟨⟨-, hsw, harm⟩, he⟩ := R.f_coh k (by omega) hkk
    change P.δ * (curM D.toLS (R.seq k)).θ ^ 2 ≤ -(-(D.pred (R.seq k).x (R.Δ k))) at hsw
    rw [neg_neg] at hsw
    change (trialM D.toLS (R.seq k) (R.Δ k)).φ ≤
      (curM D.toLS (R.seq k)).φ + η * -(D.pred (R.seq k).x (R.Δ k)) at harm
    have hcur : curM D.toLS (R.seq (k + 1)) = trialM D.toLS (R.seq k) (R.Δ k) := by
      rw [he]; rfl
    rw [hcur]
    have hp : min (c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * accCeilS η ε c₁ κH n m M ν τlo))))
        (P.δ * fGate P μA η ε c₁ κH n m M ν Δfl γ τlo ^ 2) ≤ D.pred (R.seq k).x (R.Δ k) := by
      by_cases hθ : (curM D.toLS (R.seq k)).θ ≤ fGate P μA η ε c₁ κH n m M ν Δfl γ (R.seq k).s
      · refine le_trans (min_le_left _ _) (le_trans ?_ (below k hk hkb hτk0 hθ).1)
        have hA := accCeilS_mono (η := η) (ε := ε) (c₁ := c₁) (κH := κH) (ν := ν) hn hm hM hτk
        have h1κ : (0 : ℝ) < 1 + κH := by linarith
        refine mul_le_mul_of_nonneg_left (mul_le_mul_of_nonneg_left
          (min_le_min le_rfl (min_le_min le_rfl (mul_le_mul_of_nonneg_left hA hγ0.le))) hε.le)
          hc₁.le
      · push Not at hθ
        refine le_trans (min_le_right _ _) (le_trans ?_ hsw)
        have hG := fGate_mono P (μA := μA) (η := η) (ε := ε) (c₁ := c₁) (κH := κH) (ν := ν)
          (Δfl := Δfl) hn hm hM hγ0.le hτk
        have hsq : fGate P μA η ε c₁ κH n m M ν Δfl γ τlo ^ 2 ≤ (curM D.toLS (R.seq k)).θ ^ 2 :=
          pow_le_pow_left₀ hfG0 (le_trans hG hθ.le) 2
        exact mul_le_mul_of_nonneg_left hsq P.hδ.le
    have := mul_le_mul_of_nonneg_left hp hη0.le
    rw [hd]; unfold fDecC; linarith
  have hpot : ∀ k, a ≤ k → k ≤ b →
      ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card ≤ k - a ∧
      (((k - a - ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card : ℕ) : ℝ) * d ≤
        (((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card : ℝ) * (U - L) +
          ((curM D.toLS (R.seq a)).φ - (curM D.toLS (R.seq k)).φ)) := by
    intro k hk hkb
    induction k, hk using Nat.le_induction with
    | base => simp
    | succ k hk ih =>
      obtain ⟨hle, hp⟩ := ih (by omega)
      rw [hcount_succ P D R hk]
      split_ifs with hkk
      · refine ⟨by omega, ?_⟩
        have e : k + 1 - a - (((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card + 1) =
            k - a - ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card := by omega
        rw [e]; push_cast
        have h1 := hL1 k hk (by omega)
        have h2 := hU (k + 1) (by omega) (by omega)
        linarith
      · have hf : R.kind k = .fStep := by
          cases h : R.kind k with
          | fStep => rfl
          | hStep => exact absurd h hkk
          | restore => exact absurd h (hnr k hk (by omega))
        refine ⟨by omega, ?_⟩
        have e : k + 1 - a - (((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card + 0) =
            (k - a - ((Finset.Ico a k).filter (fun i => R.kind i = .hStep)).card) + 1 := by omega
        rw [e]; push_cast
        have := hfdec k hk (by omega) hf
        linarith
  refine ⟨hH b hab le_rfl, ?_⟩
  obtain ⟨-, hp⟩ := hpot b hab le_rfl
  have h1 := hU a le_rfl hab
  have h2 := hL1 b hab le_rfl
  change ((b - a - H : ℕ) : ℝ) * d ≤ (H + 1) * (U - L)
  linarith

/-- `0 < ρ`. -/
theorem hRho_pos : 0 < hRho P := by
  unfold hRho; have := P.hκ0; have := P.hκ1; have := P.hβ0; nlinarith

/-- The h-count bound in closed form: `g < ρ^(H-1)·τ` gives `H ≤ hMax`. -/
theorem le_hMax {g τ : ℝ} (hg : 0 < g) (hτ : 0 < τ) {H : ℕ}
    (h : H = 0 ∨ g < hRho P ^ (H - 1) * τ) : H ≤ hMax P g τ := by
  rcases h with rfl | h
  · exact Nat.zero_le _
  · have hρ := hRho_props P
    have hρ0 := hRho_pos P
    have h1 : g / τ < hRho P ^ ((H - 1 : ℕ) : ℝ) := by
      rw [Real.rpow_natCast, div_lt_iff₀ hτ]; exact h
    have h2 := (Real.lt_logb_iff_rpow_lt_of_base_lt_one hρ0 hρ.2 (div_pos hg hτ)).mpr h1
    have h3 : H - 1 ≤ ⌊Real.logb (hRho P) (g / τ)⌋₊ := Nat.le_floor h2.le
    unfold hMax; omega

/-- `fDecC` is positive. -/
theorem fDecC_pos {μA η ε c₁ κH n m M ν Δfl γ τlo : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (hε : 0 < ε) (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hν : 0 < ν) (hΔfl : 0 < Δfl) (hγ : 0 < γ) (hτ : 0 < τlo) :
    0 < fDecC P μA η ε c₁ κH n m M ν Δfl γ τlo := by
  obtain ⟨hA, -⟩ := accCeilS_props hη1 hε hc₁ hκH hn hm hM hν hτ
  obtain ⟨-, hμ1, -⟩ := slopeS_props P (μA := μA) (η := η) (κH := κH) (n := n) (M := M)
    (ν := ν) hε hc₁
  have hG : 0 < fGate P μA η ε c₁ κH n m M ν Δfl γ τlo :=
    div_pos (lt_min (mul_pos hγ hA) hΔfl) (by linarith)
  unfold fDecC
  refine mul_pos hη0 (lt_min ?_ (mul_pos P.hδ (by positivity)))
  have h1κ : (0 : ℝ) < 1 + κH := by linarith
  exact mul_pos hc₁ (mul_pos hε (lt_min (div_pos hε h1κ) (lt_min hΔfl (mul_pos hγ hA))))

/-- **The combined count, closed form** (on `sq1_combined_count`'s hypotheses): a restore-free
stretch with `χ ≥ ε` at every point has at most `N(ε) = H̄ + (H̄ + 1)·(U − L)/fDecC` commits,
`H̄ = ⌊log_ρ(hGate/τ_a)⌋₊ + 1`. Same hypotheses and the same NOT-covered case as
`sq1_combined_count` (`hU`, f bounded above; `hmem`, the stretch starts inside its funnel, which
holds after every restoration resume at `af040ad00`, `resumeState_member`, and can fail after a
watchdog revert, a B2 move, a full-step commit, a zero-step commit from a point outside its funnel,
or a rollback).

**The order** (2026-12-18, review rider): `N(ε) = O(ε⁻² log(1/ε))·(U − L)` PER STRETCH, as
`ε → 0` with the other constants fixed. From the definitions: `accK = Θ(ε)` and `slopeS = Θ(1)`,
so `hGate = Θ(ε)`; `τlo = min(τ_a, κ·hGate) = Θ(ε)`, so `accCeilS(τlo) = Θ(ε)`,
`fGate(τlo) = Θ(ε)` and `fDecC = Θ(ε²)`; and `H̄ = O(log(τ_a/ε)/log(1/ρ))`. That is a log factor
above the classical `O(ε⁻²)`. `N` is per stretch (a resume starts a new one) and depends on
`τ_a`, through `H̄` and through `τlo`. The constant is large at the defaults: `ρ = κ + (1 − κ)·β =
0.995` (`κ = ½`, `β = 0.99`), so `1/log(1/ρ) ≈ 199.5` and `H̄ ≈ 200·ln(τ_a/hGate)`. -/
theorem sq1_combined_bound {η : ℝ} {N : ℕ}
    (R : CritPrefix P η D N) (hη0 : 0 < η) (hη1 : η < 1) {a b : ℕ} (hab : a ≤ b) (hbN : b ≤ N)
    (hnr : ∀ k, a ≤ k → k < b → R.kind k ≠ .restore)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, a ≤ k → k < b → ε ≤ D.crit (R.seq k).x)
    {L U : ℝ} (hL1 : ∀ k, a ≤ k → k ≤ b → L ≤ (curM D.toLS (R.seq k)).φ)
    (hU : ∀ k, a ≤ k → k ≤ b → (curM D.toLS (R.seq k)).φ ≤ U)
    {κH c₁ μc ν n m M : ℝ} (hκH : 0 ≤ κH) (hc₁ : 0 < c₁) (hν : 0 < ν)
    (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL3 : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    (hL3hi : ∀ k, a ≤ k → k < b → μc * (curM D.toLS (R.seq k)).θ ≤ ν → ∀ Δ, ν < Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ))
    (hL7f : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k, a ≤ k → k < b → ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {Δfl γ μ₆ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1)
    (hL5 : ∀ k, a ≤ k → k < b → Δfl ≤ R.Δstart k)
    (hL6 : ∀ k, a ≤ k → k < b → ∃ j, R.Δ k = R.Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ R.Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (R.Δstart k * γ ^ i))
    (hτ : 0 < (R.seq a).s) (hmem : (curM D.toLS (R.seq a)).θ ≤ (R.seq a).s) :
    ((b - a : ℕ) : ℝ) ≤ nEps P (hGate P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ) (R.seq a).s U L
      (fDecC P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ
        (min (R.seq a).s (P.κ * hGate P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ))) := by
  have key := sq1_combined_count P D R hη0 hη1 hab hbN hnr hε hχ hL1 hU hκH hc₁ hν hn hm hM hL3
    hL3hi hL7f hL7h hΔfl hγ0 hγ1 hL5 hL6 hτ hmem
  simp only at key
  obtain ⟨hHb, hfc⟩ := key
  set g := hGate P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ
  set H := ((Finset.Ico a b).filter (fun k => R.kind k = .hStep)).card
  have hg : 0 < g := hGate_pos P hη1 hε hc₁ hκH hn hm hM hν hγ0 hΔfl
  have hHle := le_hMax P hg hτ hHb
  set d := fDecC P (max μ₆ μc) η ε c₁ κH n m M ν Δfl γ (min (R.seq a).s (P.κ * g))
  have hd : 0 < d := fDecC_pos P hη0 hη1 hε hc₁ hκH hn hm hM hν hΔfl hγ0
    (lt_min hτ (mul_pos P.hκ0 hg))
  have hUL : 0 ≤ U - L := by linarith [hL1 a le_rfl hab, hU a le_rfl hab]
  have hHba : H ≤ b - a := by
    calc H ≤ (Finset.Ico a b).card := Finset.card_filter_le _ _
      _ = b - a := Nat.card_Ico a b
  have e : ((b - a : ℕ) : ℝ) = ((b - a - H : ℕ) : ℝ) + H := by
    rw [← Nat.cast_add, Nat.sub_add_cancel hHba]
  have hf : ((b - a - H : ℕ) : ℝ) ≤ (H + 1) * (U - L) / d := by rw [le_div_iff₀ hd]; exact hfc
  have hH' : (H : ℝ) ≤ hMax P g (R.seq a).s := by exact_mod_cast hHle
  have hf' : (H + 1) * (U - L) / d ≤ (hMax P g (R.seq a).s + 1) * (U - L) / d :=
    div_le_div_of_nonneg_right (mul_le_mul_of_nonneg_right (by linarith) hUL) hd.le
  unfold nEps
  rw [e]
  linarith

end Counts

/-! ## 4. P5'b on the driver -/

variable {σ : Sig}

/-- **Membership after a commit in `Regime5`, or after a resume** (new 2026-12-18, bounds re-pin
Part A, pin `af040ad00`). A commit that `Regime5` admits is a judged `ACCEPT·COMMIT` outside
full-step mode (it excludes zero-step commits; full-step mode is excluded through the watch, and
`hm : Mirror s` ties the watch to the funnel's mode); its committed `h` is the judged `ctx.hNew`
(`RefConform.commitEv`/`failEv`, EV-8 opened); the judge tests Eq. (8), `hNew ≤ τ`, before either
acceptance (FC:51-110, L:324-337), so an f-accept leaves `τ` unchanged above `hNew`, and an
h-accept has `τ' = (1−κ)hNew + κτ = hNew + κ(τ − hNew) ≥ hNew` for `κ ≥ 0`. A restoration resume
lands inside by the floor (`resumeState_member`'s argument on `ResW`, RS-22). No pre-state
membership is needed.

**Changed after statement review (2026-12-18): `hm : Mirror s` added.** Without it the statement
is false. Counterexample, RULE-LEVEL, unreachable pre-state: the P2 run's major 1 (the f-type
commit `0 → ½`) replayed from a started pre-state with `τ = 1/100`, `funnel.full = true` and
`fs = none`. `Regime5` holds (`ExcAt .fullStep` reads `fs`, not `full`), the judge accepts by the
full-step bypass with `τ` unchanged, the leaf is `.accept .f .commit` (`acceptKind` reads `fs`),
and the committed point has `h = ½ > 1/100`. `Mirror` holds on every reachable state
(`mirror_step`; along a run, `p5_run_inv`). MODEL statement. Tolerance gaps: ℝ width (FP-11),
ℝ `h` (FP-9), `measV` reads `Rd.toR`; `FunnelStrategy` only; production build only. -/
theorem member_of_commit_or_resume {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {a : Ans σ} (hκ : 0 ≤ cfg.K.κ) (hr22 : RS_22 O) (hm : Mirror s)
    (h : MajorRef cfg O c s (.cont s') a) (hcr : c.commits = true ∨ c.resumes = true)
    (hreg : c.commits = true → Regime5 cfg c s a) (hnn : HNN s') : Member s' := by
  obtain ⟨⟨ra, hok, hra, hrun⟩, hrc⟩ := h
  rcases cont_shape hra hrun with ⟨-, hc, -⟩ | ⟨hkf, -, hcase⟩
  · rw [hc] at hcr; simp [Leaf.commits, Leaf.resumes] at hcr
  rcases hcase with ⟨hc, -⟩ | ⟨hst, -⟩ |
      ⟨-, q, o, xr, -, -, -, -, -, ⟨i, hi⟩, -, h2, h3, -, -, -⟩ | ⟨hcom, hw⟩
  · rw [hc] at hcr; simp [Leaf.commits, Leaf.resumes] at hcr
  · obtain ⟨hc1, hc2⟩ := hst.flags; rw [hc1, hc2] at hcr; simp at hcr
  · obtain ⟨hev, hnn'⟩ := hr22 i o hi
    show (measV s'.ev).θ ≤ s'.funnel.τ
    rw [h2, h3, measV_θ_toR (by rw [hev]; exact hnn'), hev]
    exact le_max_right _ _
  · have hR5 := hreg hcom
    obtain ⟨sPre, xC, seedC, fail, binding, ctx, feas, F, rfl, -, -, -, -, -, -, -, -, -, -,
      hjudge, hconf⟩ := hw
    rcases hjudge with hz | ⟨G, v, rc, hv, -, hGf, hj⟩
    · exact absurd hz hR5.1.2.1
    have hpfs : (preludeState cfg s a).fs = none := by
      rcases hfs : (preludeState cfg s a).fs with _ | w
      · rfl
      · exact absurd ⟨hkf, by simp [hfs], hcom⟩ hR5.1.2.2
    have hGfull : G.full = false := by
      rw [hGf, dispS_mir.2.1]
      have := (mirror_prelude (cfg := cfg) (a := a) hm).1
      rw [hpfs] at this
      simpa using this
    have hnew : a.evC.h = ctx.hNew := by
      rcases hconf with ⟨hP, rfl⟩ | ⟨hP, hF, rfl⟩
      · exact (hrc.commitEv hP).2
      · exact (hrc.failEv hP hF).2
    obtain ⟨_, _, _, hn, _, -, -, -, h4, -, hle, hcs⟩ := judge_accept_cases hj hv hGfull
    rw [← hnew] at h4
    have hθ : (measV a.evC).θ = hn := measV_θ_of h4 (hnn.1 hn h4)
    show (measV a.evC).θ ≤ F.τ
    rw [hθ]
    rcases hcs with ⟨-, -, -, hF⟩ | ⟨-, -, -, hF⟩
    · rw [hF]; exact hle
    · rw [hF]; nlinarith [mul_le_mul_of_nonneg_left hle hκ]

/-- (P5'b-4) **The plain-terms corollary on the driver.** On a one-solve run in `Regime5` from
`K₀` (`extract_prefix`'s hypotheses), for every conforming trial map, every run of consecutive
`ACCEPT/F·COMMIT` erased points `[a, b)` with `χ ≥ ε`, under the analytic rows at the erased
points and the gate (`γ = ½`, `Δfl = Δmin`, `μ₆ = μc`), has `(b − a)·fDec ≤ f_a − L`: the driver
reaches `χ < ε`, or the stretch ends, within `N_f(ε) = (f_a − L)/fDec` f-type commits. **What it
does not rule out:** stretches alternating with h-type commits; see `regime5_combined_count`.

**What `M` counts** (exported; second correction of 2026-12-18). The erased points
`K₀ = ι 0 < ι 1 < … < ι M ≤ N` are `extract_prefix`'s, and the statement exports, after
`proj (seq (ι M)) = proj (seq N)`: the last major `ι (j + 1) - 1` of each stretch commits or
resumes; every non-final major of a stretch, and every major of `[ι M, N)`, commits and resumes
neither and keeps `proj` (the point and the width). So the majors of `[K₀, N)` that commit or
resume are exactly the `M` stretch ends: the `M` erased steps are the run's commits and resumes
in `[K₀, N)`, and the bound is a bound on those commits, not on a possibly empty range. (Before
the second correction only the endpoint equation was exported; the rest was a property of
`extract_prefix`'s construction.)

**Single-stretch versus combined** (2026-12-18, from the two-variable witness
`SqpDriverP5Witness2DApply`, shipped tolerances, the three f-type commits of majors `1..3`,
erased points `0..2`, `χ ≥ 1/200`): this count applied only on `[2, 3)`, because its gate
`hsmall` fails earlier, at erased points `0` and `1` (`h ≈ 0.043` and `0.0016` against the gate
`1/2000`, `d2Sh_gate`); the combined count `regime5_combined_count` covers `[0, 3)`, with no gate.
The gate asks `h` to be small against the acceptance ceiling at every point of the stretch, which
the early majors of a run need not meet; that is the practical argument for the combined form.

**First correction of 2026-12-18** (a strengthening; the two-variable witness exposed it). Old
conclusion: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧ (∃ T, TrialConformN …) ∧
∀ T, …`. New: the same with `proj (seq (ι M)) = proj (seq N)` after the monotonicity, as
`extract_prefix` gives it. Reason: without it `M` was bounded only from above (`ι M ≤ N`), the
statement did not exclude `M = 0`, and a bound read from the statement alone could be about an
empty range of commits; on the witness's prefix the old form pinned only `M ≤ 3`, the new one pins
`M = 3` (`p5_w2_regime5_fStretch_reach`). The proof passes `extract_prefix`'s conjunct through.
REVIEWED 2026-12-18.

**Second correction of 2026-12-18** (a strengthening; REVIEWED 2026-12-18 by check; rider of the
2026-12-18 witness review). Old conclusion: as the new form of the first correction. New: the same
with,
after `proj (seq (ι M)) = proj (seq N)`, `extract_prefix`'s conjunct
`(∀ j < M, (endLeaf leaf ι j).commits = true ∨ (endLeaf leaf ι j).resumes = true) ∧
(∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → (leaf k).commits = false ∧ (leaf k).resumes = false ∧
proj (seq (k + 1)) = proj (seq k)) ∧ (∀ k, ι M ≤ k → k < N → (leaf k).commits = false ∧
(leaf k).resumes = false ∧ proj (seq (k + 1)) = proj (seq k))`. Reason: the endpoint equation
alone does not make the bound a bound on commits; this conjunct does (above, "What `M` counts").
The proof passes `extract_prefix`'s conjunct through.

CONDITIONAL SCHEMA (PROCESS rule 3) on `extract_prefix`'s hypotheses ([I], pending
`P5-RG5-CENSUS` for `Regime5`), the L-rows of `T` and the gate. The rows are read only at the
tried radii (the module header): equivalent to the rows there, read at the recorded values,
checkable on a trace given the constants (`P5-LROWS`). Corrections of 2026-12-17: `h15`, `hKN`;
of 2026-12-18: the exported `proj (seq (ι M)) = proj (seq N)` (REVIEWED 2026-12-18), and the
exported stays and stretch ends (REVIEWED 2026-12-18 by check; rider of the 2026-12-18 witness review). Tolerance
gaps as `extract_prefix`. -/
theorem regime5_fStretch_count {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N K₀ : ℕ} (hv : cfg.Valid)
    (hΔinit : cfg.Δinit < ⊤) (hPK : PK P cfg.K) (hσA0 : 0 < cfg.K.σA) (hσA1 : cfg.K.σA < 1)
    (hq : QP_14 O) (hr : RS_22 O) (h15 : QP_15 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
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
      ∀ (a b : ℕ) (ε L κH c₁ μc ν n m M' : ℝ), a ≤ b → b ≤ M →
        (∀ j, a ≤ j → j < b → endLeaf leaf ι j = .accept .f .commit) →
        0 < ε → (∀ j, a ≤ j → j < b → ε ≤ T.crit j) →
        L ≤ (measV (seq (ι b)).ev).φ →
        0 ≤ κH → 0 < c₁ → 0 < ν → 0 < n → 0 < m → 0 < M' →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (T.crit j) Δ (T.pred j Δ)) →
        (∀ j, a ≤ j → j < b → μc * (measV (seq (ι j)).ev).θ ≤ ν → ∀ Δ, ν < Δ →
          Sq1Cert c₁ κH (T.crit j) ν (T.pred j Δ)) →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          T.pred j Δ - n * M' * Δ ^ 2 ≤ (measV (seq (ι j)).ev).φ - (measV (T.trial j Δ).2).φ) →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          (measV (T.trial j Δ).2).θ ≤ 1 / 2 * n * m * M' * Δ ^ 2) →
        0 < (seq (ι a)).funnel.τ →
        (∀ j, a ≤ j → j < b →
          accSlope P μc ε c₁ (accCeil cfg.K.σA ε c₁ κH n m M' ν (seq (ι a)).funnel.τ) *
              (measV (seq (ι j)).ev).θ ≤
            min (1 / 2 * accCeil cfg.K.σA ε c₁ κH n m M' ν (seq (ι a)).funnel.τ) cfg.Δmin) →
        ((b - a : ℕ) : ℝ) *
            fDec cfg.K.σA ε c₁ κH cfg.Δmin (1 / 2)
              (accCeil cfg.K.σA ε c₁ κH n m M' ν (seq (ι a)).funnel.τ) ≤
          (measV (seq (ι a)).ev).φ - L := by
  obtain ⟨M, ι, hι0, hιM, hmono, hproj, hstays, hex, hall⟩ :=
    extract_prefix hv hΔinit hPK hq hr h15 h0 hnn0 hrun hK hKN hwd hreg
  refine ⟨M, ι, hι0, hιM, hmono, hproj, hstays, hex, fun T hT a b ε L κH c₁ μc ν n m M' hab hbM
    hfa hε hχ hL hκH hc₁ hν hn hm hM' h3 h3hi h7f h7h hτ hsm => ?_⟩
  obtain ⟨R, hseq, hcls, hL5, hL6, -, -⟩ := hall T hT
  have hs : ∀ j ≤ M, R.seq j = ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩ := hseq
  have key := sq1_fStretch_count P T.toCrit R hσA0 hσA1 hab hbM
    (fun k hk hkb => (hcls k (by omega)).1.mpr (hfa k hk hkb)) hε
    (fun k hk hkb => by rw [hs k (by omega)]; exact hχ k hk hkb)
    (L := L) (by rw [hs b hbM]; exact hL) hκH hc₁ hν hn hm hM' (μc := μc)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h3 k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h3hi k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h7f k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h7h k hk hkb)
    hv.1 (by norm_num : (0 : ℝ) < 1 / 2) (by norm_num : (1 / 2 : ℝ) < 1)
    (fun k hk hkb => hL5 k (by omega)) (μ₆ := μc)
    (fun k hk hkb => by
      obtain ⟨m', hm', hrej⟩ := hL6 k (by omega)
      exact ⟨m', hm', fun i hi _ => hrej i hi⟩)
    (by rw [hs a (by omega)]; exact hτ)
    (fun k hk hkb => by rw [hs a (by omega), hs k (by omega), max_self]; exact hsm k hk hkb)
  rw [hs a (by omega)] at key
  exact key

/-- (P5'b, the HEADLINE) **The combined count on the driver.** On a one-solve run in `Regime5`
from `K₀` (`extract_prefix`'s hypotheses), the erased run has at most `maxEntries` resumes, and for
EVERY conforming trial map, every restore-free stretch of erased points `[a, b)` with `χ ≥ ε` at
every point has at most

  `N(ε) = H̄ + (H̄ + 1)·(U − L)/fDecC`,  `H̄ = ⌊log_ρ(hGate/τ_a)⌋₊ + 1`,

commits: within `N(ε)` regime commits after a stretch start the run reaches `χ < ε`, resumes, or
leaves the regime by a named exit (a zero-step leaf, a terminal leaf, a major outside `Regime5`).
**The order** (2026-12-18): `N(ε) = O(ε⁻² log(1/ε))·(U − L)` per stretch, from `hGate = Θ(ε)`,
`fDecC = Θ(ε²)` and `H̄ = O(log(τ_a/ε)/log(1/ρ))` (`sq1_combined_bound`): a log factor above the
classical `O(ε⁻²)`. `N` is per stretch and depends on `τ_a`; the constant is large at the defaults
(`ρ = 0.995`, `1/log(1/ρ) ≈ 199.5`).
The constants:
* ASSUMED: `L`, `U` (L1 and **L1⁺**: f bounded below and above at the erased points, `hL`,
  `hU`); `c₁`, `μc`, `ν` and the above-`ν` clause (L3); `n`, `m`, `M'` (L7f, L7h); `κH` (L2);
  **`hmem` at `a = 0` only** (the first stretch starts inside its funnel; changed 2026-12-18: for
  `a ≥ 1` it is derived, `member_of_commit_or_resume`); `0 < τ_a`.
* DERIVED: `Δfl = Δmin` (L5), `γ = ½` (L6, ungated; `μ₆ = μc`), the classification, the width,
  the entry cap; `ρ = hRho` (`κ`, `β`), `hGate`, `fDecC`, `accCeilS`, `slopeS` from the above.
* NO gate `hsmall` and NO floor on `h`: the f-gate is derived per commit.
**Membership at the stretch starts** (changed 2026-12-18, bounds re-pin Part A, pin
`af040ad00`). For `a ≥ 1`, `seq (ι a)` is the state right after the major that ends stretch
`a − 1`, which commits or resumes; that major is in `Regime5`, so membership there is DERIVED
(`member_of_commit_or_resume`: a judged f- or h-type commit outside full-step mode, or a
restoration resume, which the shipped code floors at the resumed point, `admit_restored_point`).
For `a = 0` the stretch starts at `K₀`, and membership there stays the hypothesis `hmem`: before
`K₀` the run is unrestricted (a watchdog revert, a B2 move, a full-step commit, or a zero commit
with a nondeterministic re-evaluation can leave the point outside its funnel). At `907091f84` a
stretch starting at a feasibility-arm resume landing outside its funnel was not covered; at
`af040ad00` every restoration resume lands inside (`resumeState_member`).

**What `M` counts** (exported; second correction of 2026-12-18). As in `regime5_fStretch_count`:
the erased points `K₀ = ι 0 < … < ι M ≤ N` are `extract_prefix`'s; the statement exports
`proj (seq (ι M)) = proj (seq N)` and that the last major of each stretch commits or resumes
while every other major of `[K₀, N)` is a stay that keeps the point and the width. So the `M`
erased steps are the run's commits and resumes in `[K₀, N)`, and the bound is a bound on those
commits. (Before the second correction only the endpoint equation was exported.)

`N(ε)` is a worst-case termination guarantee, not a rate estimate: on the two-variable witness's
prefix it is about `9.8·10¹³` commits against 3 actual ones (`SqpDriverP5Witness2DApply`).

**Why the combined form** (2026-12-18, the two-variable witness `SqpDriverP5Witness2DApply`,
shipped tolerances): on the three f-type commits of majors `1..3` (erased points `0..2`) this
count covers `[0, 3)` (`p5_w2_regime5_combined_reach`, `M = 3` read from this statement), while
the single-stretch count `regime5_fStretch_count` applied only on `[2, 3)`: its gate `hsmall`
fails at erased points `0` and `1` (`h ≈ 0.043` and `0.0016`, `d2Sh_gate`). This count needs no
gate.

**First correction of 2026-12-18** (a strengthening; the two-variable witness exposed it). Old
conclusion: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧ (∃ T, TrialConformN …) ∧
(resumes ≤ maxEntries) ∧ ∀ T, …`. New: the same with `proj (seq (ι M)) = proj (seq N)` after the
monotonicity, as `extract_prefix` gives it. Reason: without it `M` was bounded only from above
(`ι M ≤ N`), the statement did not exclude `M = 0`, and a bound read from the statement alone
could be about an empty range of commits; on the witness's prefix the old form pinned only
`M ≤ 3`, the new one pins `M = 3`. The proof passes `extract_prefix`'s conjunct through.
REVIEWED 2026-12-18.

**Second correction of 2026-12-18** (a strengthening; REVIEWED 2026-12-18 by check; rider of the
2026-12-18 witness review). Old conclusion: as the new form of the first correction. New: the same
with `extract_prefix`'s stays-and-ends conjunct (as in `regime5_fStretch_count`'s second correction)
after `proj (seq (ι M)) = proj (seq N)`. Reason: as there. The proof passes the conjunct through.

CONDITIONAL SCHEMA (PROCESS rule 3) on `extract_prefix`'s hypotheses ([I], pending
`P5-RG5-CENSUS` for `Regime5`), the L-rows of `T`, `hU` and `hmem` (at `a = 0`). The rows are read only at the
tried radii (the module header): equivalent to the rows there, read at the recorded values,
checkable on a trace given the constants (`P5-LROWS`). Corrections of 2026-12-18 (above): the
first REVIEWED 2026-12-18; the second REVIEWED 2026-12-18 by check (rider of the 2026-12-18 witness review).
Tolerance gaps as `extract_prefix`. -/
theorem regime5_combined_count {P : FunnelParams} {cfg : Cfg} {O : Oracles σ}
    {seq : ℕ → DState σ} {leaf : ℕ → Leaf} {ans : ℕ → Ans σ} {N K₀ : ℕ} (hv : cfg.Valid)
    (hΔinit : cfg.Δinit < ⊤) (hPK : PK P cfg.K) (hσA0 : 0 < cfg.K.σA) (hσA1 : cfg.K.σA < 1)
    (hq : QP_14 O) (hr : RS_22 O) (h15 : QP_15 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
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
      ((Finset.range M).filter (fun j => (endLeaf leaf ι j).resumes = true)).card ≤
        cfg.maxEntries ∧
      ∀ T : TrialMap σ, TrialConformN cfg seq leaf ans ι M T →
      ∀ (a b : ℕ) (ε L U κH c₁ μc ν n m M' : ℝ), a ≤ b → b ≤ M →
        (∀ j, a ≤ j → j < b → (endLeaf leaf ι j).resumes = false) →
        0 < ε → (∀ j, a ≤ j → j < b → ε ≤ T.crit j) →
        (∀ j, a ≤ j → j ≤ b → L ≤ (measV (seq (ι j)).ev).φ) →
        (∀ j, a ≤ j → j ≤ b → (measV (seq (ι j)).ev).φ ≤ U) →
        0 ≤ κH → 0 < c₁ → 0 < ν → 0 < n → 0 < m → 0 < M' →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (T.crit j) Δ (T.pred j Δ)) →
        (∀ j, a ≤ j → j < b → μc * (measV (seq (ι j)).ev).θ ≤ ν → ∀ Δ, ν < Δ →
          Sq1Cert c₁ κH (T.crit j) ν (T.pred j Δ)) →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          T.pred j Δ - n * M' * Δ ^ 2 ≤ (measV (seq (ι j)).ev).φ - (measV (T.trial j Δ).2).φ) →
        (∀ j, a ≤ j → j < b → ∀ Δ, 0 < Δ → μc * (measV (seq (ι j)).ev).θ ≤ Δ → Δ ≤ ν →
          (measV (T.trial j Δ).2).θ ≤ 1 / 2 * n * m * M' * Δ ^ 2) →
        0 < (seq (ι a)).funnel.τ →
        (a = 0 → (measV (seq (ι 0)).ev).θ ≤ (seq (ι 0)).funnel.τ) →
        ((b - a : ℕ) : ℝ) ≤
          nEps P (hGate P μc cfg.K.σA ε c₁ κH n m M' ν cfg.Δmin (1 / 2)) (seq (ι a)).funnel.τ U L
            (fDecC P μc cfg.K.σA ε c₁ κH n m M' ν cfg.Δmin (1 / 2)
              (min (seq (ι a)).funnel.τ
                (P.κ * hGate P μc cfg.K.σA ε c₁ κH n m M' ν cfg.Δmin (1 / 2)))) := by
  obtain ⟨M, ι, hι0, hιM, hmono, hproj, hstays, hex, hall⟩ :=
    extract_prefix hv hΔinit hPK hq hr h15 h0 hnn0 hrun hK hKN hwd hreg
  have hinv := p5_run_inv hv hΔinit hq hr h0 hnn0 hrun
  -- the erased points lie in `[K₀, N]` and the stretches are increasing
  have hιmono : ∀ i j, i ≤ j → j ≤ M → ι i ≤ ι j := by
    intro i j hij hjM
    induction j, hij using Nat.le_induction with
    | base => exact le_rfl
    | succ j hij ih => exact le_trans (ih (by omega)) (hmono j (by omega)).le
  have hιge : ∀ j ≤ M, K₀ ≤ ι j := fun j hj => hι0 ▸ hιmono 0 j (Nat.zero_le j) hj
  have hιle : ∀ j ≤ M, ι j ≤ ι M := fun j hj => hιmono j M hj le_rfl
  -- membership at every stretch start after the first (`member_of_commit_or_resume`)
  have hmemS : ∀ a, 1 ≤ a → a ≤ M → (measV (seq (ι a)).ev).θ ≤ (seq (ι a)).funnel.τ := by
    intro a ha haM
    have hlt := hmono (a - 1) (by omega)
    rw [show a - 1 + 1 = a by omega] at hlt
    have hk0 : K₀ ≤ ι a - 1 := le_trans (hιge (a - 1) (by omega)) (by omega)
    have hkN : ι a - 1 < N := by have := hιle a haM; omega
    have he : ι a - 1 + 1 = ι a := by omega
    have hmaj := hrun (ι a - 1) hkN
    rw [he] at hmaj
    have hcr := hstays.1 (a - 1) (by omega)
    simp only [endLeaf, show a - 1 + 1 = a by omega] at hcr
    have := member_of_commit_or_resume (P.hκ0.le.trans_eq hPK.2.2.2.1) hr
      (hinv (ι a - 1) hkN.le).1 hmaj hcr (fun _ => hreg (ι a - 1) hk0 hkN)
      (by have := (hinv (ι a) (le_trans (hιle a haM) hιM)).2.1; exact this)
    exact this
  have hcap : ((Finset.range M).filter (fun j => (endLeaf leaf ι j).resumes = true)).card ≤
      cfg.maxEntries := by
    obtain ⟨T₀, hT₀⟩ := hex
    obtain ⟨R₀, -, hcls₀, -, -, -, hcard⟩ := hall T₀ hT₀
    refine le_trans (le_of_eq ?_) hcard
    congr 1
    refine Finset.filter_congr fun j hj => ?_
    exact ((hcls₀ j (Finset.mem_range.mp hj)).2.2).symm
  refine ⟨M, ι, hι0, hιM, hmono, hproj, hstays, hex, hcap, fun T hT a b ε L U κH c₁ μc ν n m M'
    hab hbM hnres hε hχ hL hU hκH hc₁ hν hn hm hM' h3 h3hi h7f h7h hτ hmem0 => ?_⟩
  have hmem : (measV (seq (ι a)).ev).θ ≤ (seq (ι a)).funnel.τ := by
    rcases Nat.eq_zero_or_pos a with rfl | ha
    · exact hmem0 rfl
    · exact hmemS a ha (le_trans hab hbM)
  obtain ⟨R, hseq, hcls, hL5, hL6, -, -⟩ := hall T hT
  have hs : ∀ j ≤ M, R.seq j = ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩ := hseq
  have key := sq1_combined_bound P T.toCrit R hσA0 hσA1 hab hbM
    (fun k hk hkb hre => by
      have := (hcls k (by omega)).2.2.mp hre
      rw [hnres k hk hkb] at this; cases this) hε
    (fun k hk hkb => by rw [hs k (by omega)]; exact hχ k hk hkb)
    (L := L) (U := U) (fun k hk hkb => by rw [hs k (by omega)]; exact hL k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact hU k hk hkb)
    hκH hc₁ hν hn hm hM' (μc := μc)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h3 k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h3hi k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h7f k hk hkb)
    (fun k hk hkb => by rw [hs k (by omega)]; exact h7h k hk hkb)
    hv.1 (by norm_num : (0 : ℝ) < 1 / 2) (by norm_num : (1 / 2 : ℝ) < 1)
    (fun k hk hkb => hL5 k (by omega)) (μ₆ := μc)
    (fun k hk hkb => by
      obtain ⟨m', hm', hrej⟩ := hL6 k (by omega)
      exact ⟨m', hm', fun i hi _ => hrej i hi⟩)
    (by rw [hs a (by omega)]; exact hτ) (by rw [hs a (by omega)]; exact hmem)
  rw [hs a (by omega), max_self] at key
  exact key

/-- **`Vals` realizes every finite reading** (2026-12-18, review rider: the check behind "the
L-rows bind only at tried radii"). For every `θ ≥ 0`, every `φ` and any bundle, there is a finite
evaluation whose recorded `f` and `h` are `φ` and `θ` and whose measure `measV` reads exactly
`(θ, φ)`. So a trial map's value at an untried radius can be given any finite measure the L-rows
ask for. (`θ ≥ 0` is no restriction: `measV` carries `θ ≥ 0`.) -/
theorem vals_realize (b : σ.Bundle) {θ φ : ℝ} (hθ : 0 ≤ θ) :
    ∃ v : Vals σ, v.finite = true ∧ v.f.fin = some φ ∧ v.h.fin = some θ ∧
      (measV v).θ = θ ∧ (measV v).φ = φ := by
  have e : ∀ x : ℝ, (Rd.val (x : EReal)).fin = some x := fun x => by simp [Rd.fin]
  exact ⟨⟨.val (φ : EReal), .val (θ : EReal), true, b⟩, rfl, e φ, e θ, measV_θ_of (e θ) hθ,
    measV_φ_of (e φ)⟩

end

end SqpDriver

end GlobalizationProofs
