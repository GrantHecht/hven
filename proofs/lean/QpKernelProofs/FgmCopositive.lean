import QpKernelProofs.TerminalOptimality
import QpKernelProofs.Inertia

/-!
# Forsgren–Gill–Murray Theorem 3.6: local minimality ⇔ copositivity of `Y₀ᵀHY₀`
(design T-CC §1 "degenerate case", §3.2 O4, §3.4; §6 Lean list item 7)

Source: Forsgren, Gill & Murray, "On the identification of local minimizers in inertia-controlling
methods for quadratic programming", SIAM J. Matrix Anal. Appl. 12 (1991) (**FGM**): assumptions
A2–A5 (§2.2), the defining equations (3.1)/(3.2) of the columns `y₊ⱼ`, `y₀ⱼ`, Lemma 3.2 (the feasible
directions in the `(Z, Y₊, Y₀)` coordinates), Lemma 3.4 (`ZᵀHY = 0`), problem (3.4), Lemma 3.5 and
Theorem 3.6 (attributed there to Contesse 1980). Cited by number only.

## The matrix, precisely

Working set `W` (rows active at `x`), multipliers `μ` supported on `W`, `W₀ = {j ∈ W : j ∉ E, μⱼ = 0}`
(the `t` weakly active members). For each `j ∈ W`, `Y j` is the vector defined by FGM (3.1)/(3.2):
`a_iᵀ(Y j) = δᵢⱼ` for `i ∈ W` and `H (Y j) ∈ range(A_Wᵀ)`, i.e. `kᵀH(Y j) = 0` for every `k` with
`A_W k = 0` (this is the KKT system `[H A_Wᵀ; A_W 0][y; −π] = [0; eⱼ]`). The matrix is
`Θ = Y₀ᵀHY₀`, `Θⱼₖ = (Y j)ᵀH(Y k)` for `j, k ∈ W₀`; it is copositive if `vᵀΘv ≥ 0` for all `v ≥ 0`.

## What is proved

* `fgm_3_6_sufficient` — copositive `Θ` ⇒ `x` is a local minimizer. Hypotheses: KKT with multipliers
  supported on `W`, working rows active, the defining equations of `Y`, and `H` positive
  SEMIdefinite on `null(A_W)` (FGM A5 asks for definite; semidefinite suffices for this direction).
  **A2 is NOT used** (T-CC §3.4: a COPOSITIVE verdict needs no A2), and A3 is implied by the existence
  of `Y`. This is the direction O4 uses.
* `fgm_3_6_necessary` — under A2 (every active constraint is in `W`), a local minimizer has a
  copositive `Θ`.
* `fgm_3_6` — the equivalence (FGM Theorem 3.6) under A2.
* `exists_Y` — the vectors `Y j` exist under A3 (independent working rows) and A5 (`H` positive
  definite on `null(A_W)`), so the hypotheses are satisfiable whenever FGM's are.
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace
open Classical

set_option linter.unusedSectionVars false

namespace QProb

variable {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [Fintype ι] {P : QProb V ι}

/-- The weak working members `W₀ = {j ∈ W : j ∉ E, μⱼ = 0}` (T-CC §1; FGM §2.6 `A₀`). -/
noncomputable def weakSet (P : QProb V ι) (W : Finset ι) (μ : ι → ℝ) : Finset ι :=
  W.filter fun j => j ∉ P.E ∧ μ j = 0

/-- The defining equations FGM (3.1)/(3.2) of the columns `Y j`, `j ∈ W`. -/
def IsFgmY (P : QProb V ι) (W : Finset ι) (Y : ι → V) : Prop :=
  (∀ i ∈ W, ∀ j ∈ W, ⟪P.a i, Y j⟫ = if i = j then 1 else 0) ∧
  (∀ j ∈ W, ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → ⟪k, P.H (Y j)⟫ = 0)

/-- `Θ = Y₀ᵀHY₀` as a quadratic form in `v` (indices in `W₀`). -/
noncomputable def thetaForm (P : QProb V ι) (W : Finset ι) (μ : ι → ℝ) (Y : ι → V) (v : ι → ℝ) : ℝ :=
  ∑ j ∈ P.weakSet W μ, ∑ k ∈ P.weakSet W μ, v j * v k * ⟪Y j, P.H (Y k)⟫

/-- `Θ` is copositive: `vᵀΘv ≥ 0` for every `v ≥ 0` (on `W₀`). -/
def ThetaCopositive (P : QProb V ι) (W : Finset ι) (μ : ι → ℝ) (Y : ι → V) : Prop :=
  ∀ v : ι → ℝ, (∀ j ∈ P.weakSet W μ, 0 ≤ v j) → 0 ≤ P.thetaForm W μ Y v

theorem quad_sum (H : V →ₗ[ℝ] V) (S : Finset ι) (u : ι → ℝ) (Y : ι → V) :
    ⟪∑ j ∈ S, u j • Y j, H (∑ k ∈ S, u k • Y k)⟫ =
      ∑ j ∈ S, ∑ k ∈ S, u j * u k * ⟪Y j, H (Y k)⟫ := by
  rw [map_sum, sum_inner]
  refine Finset.sum_congr rfl fun j _ => ?_
  rw [inner_smul_left, inner_sum, Finset.mul_sum]
  refine Finset.sum_congr rfl fun k _ => ?_
  rw [map_smul, inner_smul_right]
  simp only [RCLike.conj_to_real]
  ring

theorem norm_sum_le' (S : Finset ι) (u : ι → ℝ) (Y : ι → V) :
    ‖∑ j ∈ S, u j • Y j‖ ≤ ∑ j ∈ S, |u j| * ‖Y j‖ := by
  refine (norm_sum_le _ _).trans (le_of_eq ?_)
  simp [norm_smul]

/-- **FGM Theorem 3.6, the direction T-CC O4 uses: copositive ⇒ local minimizer** (FGM Lemmas
3.2–3.5 and the second half of the proof of Theorem 3.6; T-CC §3.4: no A2). Proved (statement under
review). -/
theorem fgm_3_6_sufficient (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Finset ι) (hsupp : ∀ i, μ i ≠ 0 → i ∈ W) (hWact : ∀ i ∈ W, P.Active x i)
    {Y : ι → V} (hY : P.IsFgmY W Y)
    (hpsd : ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → 0 ≤ ⟪k, P.H k⟫)
    (hcop : P.ThetaCopositive W μ Y) : P.IsLocalMin x := by
  set W₀ := P.weakSet W μ
  set W₁ := W.filter fun j => ¬ (j ∉ P.E ∧ μ j = 0)
  set M := ‖LinearMap.toContinuousLinearMap P.H‖
  set G := ‖P.grad x‖
  set C₀ := ∑ j ∈ W₀, ‖P.a j‖ * ‖Y j‖
  set C₁ := ∑ j ∈ W₁, ‖Y j‖ / |μ j|
  have hM : 0 ≤ M := norm_nonneg _
  have hC₀ : 0 ≤ C₀ := Finset.sum_nonneg fun _ _ => by positivity
  have hC₁ : 0 ≤ C₁ := Finset.sum_nonneg fun _ _ => by positivity
  set D := M * C₀ * C₁ + 1 / 2 * M * C₁ ^ 2 * G + 1
  have hD : 0 < D := by positivity
  refine ⟨hK.1, 1 / D, by positivity, fun z hz hdist => ?_⟩
  set p := z - x
  have hfd : P.FeasDir x p := feasDir_of_feasible hz
  have hp : ‖p‖ < 1 / D := by rw [← dist_eq_norm]; exact hdist
  set u : ι → ℝ := fun i => ⟪P.a i, p⟫
  -- sign facts for the coordinates u
  have hu0 : ∀ j ∈ W₀, 0 ≤ u j := fun j hj => by
    have hj := Finset.mem_filter.mp hj
    exact (hfd j (hWact j hj.1)).2 hj.2.1
  have hu1 : ∀ j ∈ W₁, |u j| * ‖Y j‖ ≤ ‖Y j‖ / |μ j| * (μ j * u j) := fun j hj => by
    have hj := Finset.mem_filter.mp hj
    by_cases hE : j ∈ P.E
    · have : u j = 0 := (hfd j (hWact j hj.1)).1 hE
      simp [this]
    · have hμ : μ j ≠ 0 := fun h => hj.2 ⟨hE, h⟩
      have hμpos : 0 < μ j := lt_of_le_of_ne (hK.2.2.1 j hE) (Ne.symm hμ)
      have huj : 0 ≤ u j := (hfd j (hWact j hj.1)).2 hE
      rw [abs_of_nonneg huj, abs_of_pos hμpos]
      field_simp
      rfl
  -- L = gᵀp = Σ_{W₁} μ_j u_j ≥ 0
  set L := ⟪P.grad x, p⟫
  have hL : L = ∑ j ∈ W₁, μ j * u j := by
    rw [show L = ⟪P.grad x, p⟫ from rfl, grad_inner_of_KKT hK]
    symm
    apply Finset.sum_subset (Finset.subset_univ W₁)
    intro i _ hi
    by_cases hμ : μ i = 0
    · simp [hμ]
    · exfalso; apply hi
      exact Finset.mem_filter.mpr ⟨hsupp i hμ, fun h => hμ h.2⟩
  have hLnn : 0 ≤ L := grad_inner_nonneg hK hfd
  have hLG : L ≤ G * ‖p‖ := real_inner_le_norm _ _
  -- decomposition p = k + r₀ + r₁
  set r₀ := ∑ j ∈ W₀, u j • Y j
  set r₁ := ∑ j ∈ W₁, u j • Y j
  set k := p - (r₀ + r₁)
  have hWsplit : ∀ f : ι → V, ∑ j ∈ W, f j = ∑ j ∈ W₀, f j + ∑ j ∈ W₁, f j := fun f =>
    (Finset.sum_filter_add_sum_filter_not W _ f).symm
  have hk : ∀ i ∈ W, ⟪P.a i, k⟫ = 0 := by
    intro i hi
    have hr : ⟪P.a i, r₀ + r₁⟫ = u i := by
      rw [show r₀ + r₁ = ∑ j ∈ W, u j • Y j from (hWsplit _).symm, inner_sum]
      simp only [inner_smul_right]
      rw [Finset.sum_eq_single i]
      · simp [hY.1 i hi i hi]
      · intro j hj hji; simp [hY.1 i hi j hj, Ne.symm hji]
      · intro h; exact absurd hi h
    rw [inner_sub_right, hr, sub_self]
  have hkr : ∀ j ∈ W, ⟪k, P.H (Y j)⟫ = 0 := fun j hj => hY.2 j hj k hk
  have hkH : ⟪k, P.H (r₀ + r₁)⟫ = 0 := by
    rw [show r₀ + r₁ = ∑ j ∈ W, u j • Y j from (hWsplit _).symm, map_sum, inner_sum]
    refine Finset.sum_eq_zero fun j hj => ?_
    rw [map_smul, inner_smul_right, hkr j hj, mul_zero]
  have hpdec : p = k + (r₀ + r₁) := by simp [k]
  -- the quadratic form
  have hQ : ⟪p, P.H p⟫ = ⟪k, P.H k⟫ + ⟪r₀, P.H r₀⟫ + 2 * ⟪r₀, P.H r₁⟫ + ⟪r₁, P.H r₁⟫ := by
    have hs1 : ⟪r₀ + r₁, P.H k⟫ = 0 := by rw [← hH, real_inner_comm]; exact hkH
    have hs2 : ⟪r₁, P.H r₀⟫ = ⟪r₀, P.H r₁⟫ := by rw [← hH, real_inner_comm]
    have hkH' : ⟪k, P.H r₀⟫ + ⟪k, P.H r₁⟫ = 0 := by
      rw [← inner_add_right, ← map_add]; exact hkH
    have hs1' : ⟪r₀, P.H k⟫ + ⟪r₁, P.H k⟫ = 0 := by rw [← inner_add_left]; exact hs1
    conv_lhs => rw [hpdec]
    simp only [map_add, inner_add_left, inner_add_right]
    linarith
  have hQk : 0 ≤ ⟪k, P.H k⟫ := hpsd k hk
  have hQ0 : 0 ≤ ⟪r₀, P.H r₀⟫ := by
    rw [quad_sum]; exact hcop u hu0
  -- norms
  have hr₀ : ‖r₀‖ ≤ C₀ * ‖p‖ := by
    refine (norm_sum_le' _ _ _).trans ?_
    rw [Finset.sum_mul]
    refine Finset.sum_le_sum fun j _ => ?_
    have : |u j| ≤ ‖P.a j‖ * ‖p‖ := abs_real_inner_le_norm _ _
    calc |u j| * ‖Y j‖ ≤ ‖P.a j‖ * ‖p‖ * ‖Y j‖ := by gcongr
      _ = ‖P.a j‖ * ‖Y j‖ * ‖p‖ := by ring
  have hr₁ : ‖r₁‖ ≤ C₁ * L := by
    refine (norm_sum_le' _ _ _).trans ?_
    rw [hL, Finset.mul_sum]
    refine Finset.sum_le_sum fun j hj => (hu1 j hj).trans ?_
    have hterm : 0 ≤ μ j * u j := by
      have hj' := Finset.mem_filter.mp hj
      by_cases hE : j ∈ P.E
      · simp [show u j = 0 from (hfd j (hWact j hj'.1)).1 hE]
      · exact mul_nonneg (hK.2.2.1 j hE) ((hfd j (hWact j hj'.1)).2 hE)
    have hle : ‖Y j‖ / |μ j| ≤ C₁ :=
      Finset.single_le_sum (f := fun j => ‖Y j‖ / |μ j|) (fun _ _ => by positivity) hj
    exact mul_le_mul_of_nonneg_right hle hterm
  have hcross : |⟪r₀, P.H r₁⟫| ≤ M * ‖r₀‖ * ‖r₁‖ := by
    calc |⟪r₀, P.H r₁⟫| ≤ ‖r₀‖ * ‖P.H r₁‖ := abs_real_inner_le_norm _ _
      _ = ‖r₀‖ * ‖LinearMap.toContinuousLinearMap P.H r₁‖ := rfl
      _ ≤ ‖r₀‖ * (M * ‖r₁‖) := by gcongr; exact ContinuousLinearMap.le_opNorm _ _
      _ = M * ‖r₀‖ * ‖r₁‖ := by ring
  have hQ1 : |⟪r₁, P.H r₁⟫| ≤ M * ‖r₁‖ ^ 2 := abs_inner_H_le P.H r₁
  -- assemble: q z − q x = L + ½Q ≥ L (1 − D'‖p‖) ≥ 0
  have hchange := q_add_sub hH x p
  rw [show x + p = z by simp [p]] at hchange
  have hpn : 0 ≤ ‖p‖ := norm_nonneg _
  have hb1 : M * ‖r₀‖ * ‖r₁‖ ≤ M * C₀ * C₁ * ‖p‖ * L := by
    calc M * ‖r₀‖ * ‖r₁‖ ≤ M * (C₀ * ‖p‖) * (C₁ * L) := by gcongr
      _ = M * C₀ * C₁ * ‖p‖ * L := by ring
  have hb2 : M * ‖r₁‖ ^ 2 ≤ M * C₁ ^ 2 * G * ‖p‖ * L := by
    calc M * ‖r₁‖ ^ 2 ≤ M * (C₁ * L) ^ 2 := by gcongr
      _ = M * C₁ ^ 2 * L * L := by ring
      _ ≤ M * C₁ ^ 2 * (G * ‖p‖) * L := by gcongr
      _ = M * C₁ ^ 2 * G * ‖p‖ * L := by ring
  have hDp : (M * C₀ * C₁ + 1 / 2 * M * C₁ ^ 2 * G) * ‖p‖ ≤ 1 := by
    have : D * ‖p‖ < 1 := by rwa [lt_div_iff₀ hD, mul_comm] at hp
    have hDe : D * ‖p‖ = (M * C₀ * C₁ + 1 / 2 * M * C₁ ^ 2 * G) * ‖p‖ + ‖p‖ := by
      simp only [D]; ring
    linarith
  have hfin : 0 ≤ L + 1 / 2 * ⟪p, P.H p⟫ := by
    rw [hQ]
    have h1 := neg_abs_le ⟪r₀, P.H r₁⟫
    have h2 := neg_abs_le ⟪r₁, P.H r₁⟫
    nlinarith [mul_le_mul_of_nonneg_right hDp hLnn]
  linarith

/-- FGM Lemma 3.2 (the part used): under A2, `Y₀v` with `v ≥ 0` is a critical direction. -/
theorem Y0_crit {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Finset ι) (hA2 : ∀ i, P.Active x i → i ∈ W) {Y : ι → V} (hY : P.IsFgmY W Y)
    (v : ι → ℝ) (hv : ∀ j ∈ P.weakSet W μ, 0 ≤ v j) :
    P.Crit x μ (∑ j ∈ P.weakSet W μ, v j • Y j) := by
  set W₀ := P.weakSet W μ
  set p := ∑ j ∈ W₀, v j • Y j
  have hap : ∀ i ∈ W, ⟪P.a i, p⟫ = if i ∈ W₀ then v i else 0 := by
    intro i hi
    simp only [p, inner_sum, inner_smul_right]
    by_cases hi0 : i ∈ W₀
    · simp only [hi0, ↓reduceIte]
      rw [Finset.sum_eq_single i]
      · simp [hY.1 i hi i hi]
      · intro j hj hji
        simp [hY.1 i hi j (Finset.mem_filter.mp hj).1, Ne.symm hji]
      · intro h; exact absurd hi0 h
    · simp only [hi0, ↓reduceIte]
      refine Finset.sum_eq_zero fun j hj => ?_
      have hji : i ≠ j := fun h => hi0 (h ▸ hj)
      simp [hY.1 i hi j (Finset.mem_filter.mp hj).1, hji]
  refine ⟨fun i hiE => ?_, fun i hiE hact hpos => ?_, fun i hiE hact hμ0 => ?_⟩
  · have hact : P.Active x i := (hK.1 i).1 hiE
    have hn : i ∉ W₀ := fun h => (Finset.mem_filter.mp h).2.1 hiE
    simp [hap i (hA2 i hact), hn]
  · have hn : i ∉ W₀ := fun h => hpos.ne' (Finset.mem_filter.mp h).2.2
    simp [hap i (hA2 i hact), hn]
  · have hi0 : i ∈ W₀ := Finset.mem_filter.mpr ⟨hA2 i hact, hiE, hμ0⟩
    simpa [hap i (hA2 i hact), hi0] using hv i hi0

/-- **FGM Theorem 3.6, necessity**: under FGM A2 (every active constraint is in the working set), a
local minimizer has a copositive `Θ` (FGM first half of the proof of Theorem 3.6 / Lemma 3.2: `Y₀v`
with `v ≥ 0` is a critical direction). Proved (statement under review). -/
theorem fgm_3_6_necessary (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Finset ι) (hA2 : ∀ i, P.Active x i → i ∈ W) {Y : ι → V} (hY : P.IsFgmY W Y)
    (hmin : P.IsLocalMin x) : P.ThetaCopositive W μ Y := by
  intro v hv
  have := curv_nonneg_of_localMin hH hK hmin (Y0_crit hK W hA2 hY v hv)
  rwa [quad_sum] at this

/-- **FGM Theorem 3.6 (Contesse)** as an equivalence (T-CC §1 "the exact reduction"; §6 item 7
`fgm_3_6`): under A2 (every active constraint in `W`), KKT with multipliers supported on `W`, the
defining equations FGM (3.1)/(3.2) of `Y`, and `H` positive semidefinite on `null(A_W)` (implied by
FGM A5), `x` is a local minimizer iff `Θ = Y₀ᵀHY₀` is copositive. Proved (statement under review). -/
theorem fgm_3_6 (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Finset ι) (hsupp : ∀ i, μ i ≠ 0 → i ∈ W) (hWact : ∀ i ∈ W, P.Active x i)
    (hA2 : ∀ i, P.Active x i → i ∈ W) {Y : ι → V} (hY : P.IsFgmY W Y)
    (hpsd : ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → 0 ≤ ⟪k, P.H k⟫) :
    P.IsLocalMin x ↔ P.ThetaCopositive W μ Y :=
  ⟨fgm_3_6_necessary hH hK W hA2 hY, fgm_3_6_sufficient hH hK W hsupp hWact hY hpsd⟩

/-! ### The vectors `Y j` exist under FGM A3 and A5 -/

/-- The null space `null(A_W)` of the working rows. -/
def workNull (P : QProb V ι) (W : Finset ι) : Submodule ℝ V where
  carrier := {k | ∀ i ∈ W, ⟪P.a i, k⟫ = 0}
  add_mem' := fun ha hb i hi => by rw [inner_add_right, ha i hi, hb i hi, add_zero]
  zero_mem' := fun i _ => inner_zero_right _
  smul_mem' := fun c k hk i hi => by rw [inner_smul_right, hk i hi, mul_zero]

/-- **Existence of `Y`** (FGM (3.1)/(3.2) "the unique vector satisfying"): under FGM A3 (the working
rows are linearly independent) and A5 (`H` positive definite on `null(A_W)`), there are vectors
`Y j` satisfying the defining equations. So the hypotheses of `fgm_3_6` are satisfiable whenever
FGM's are. Proved (statement under review). -/
theorem exists_Y (P : QProb V ι) (W : Finset ι)
    (hA3 : LinearIndependent ℝ (fun i : W => P.a i))
    (hA5 : ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → k ≠ 0 → 0 < ⟪k, P.H k⟫) :
    ∃ Y : ι → V, P.IsFgmY W Y := by
  -- Step 1: the row map T p = (⟪a_i, p⟫)_{i ∈ W} is surjective.
  let T : V →ₗ[ℝ] (W → ℝ) :=
    { toFun := fun p i => ⟪P.a i, p⟫
      map_add' := fun p q => by ext i; simp [inner_add_right]
      map_smul' := fun c p => by ext i; simp [inner_smul_right] }
  set S : Submodule ℝ V := Submodule.span ℝ (Set.range fun i : W => P.a i)
  have hker : LinearMap.ker T = Sᗮ := by
    ext p
    simp only [LinearMap.mem_ker, Submodule.mem_orthogonal]
    constructor
    · intro hp s hs
      refine Submodule.span_induction (fun v hv => ?_) (by simp) (fun u w _ _ hu hw => ?_)
        (fun c u _ hu => ?_) hs
      · obtain ⟨i, rfl⟩ := hv
        exact congrFun hp i
      · rw [inner_add_left, hu, hw, add_zero]
      · rw [inner_smul_left, hu, mul_zero]
    · intro hp
      ext i
      exact hp _ (Submodule.subset_span ⟨i, rfl⟩)
  have hS : Module.finrank ℝ S = W.card := by
    rw [finrank_span_eq_card hA3]; simp
  have hrange : LinearMap.range T = ⊤ := by
    apply Submodule.eq_top_of_finrank_eq
    have h1 := LinearMap.finrank_range_add_finrank_ker T
    have h2 := Submodule.finrank_add_finrank_orthogonal S
    rw [hker] at h1
    rw [Module.finrank_fintype_fun_eq_card, Fintype.card_coe]
    omega
  -- Step 2: the compression of H to null(A_W) is invertible.
  set N := P.workNull W
  have hNmem : ∀ k : V, k ∈ N ↔ ∀ i ∈ W, ⟪P.a i, k⟫ = 0 := fun k => Iff.rfl
  set C := reducedHessian P.H N
  have hCinj : Function.Injective C := by
    rw [← LinearMap.ker_eq_bot, LinearMap.ker_eq_bot']
    intro k hk
    by_contra hne
    have hpos := hA5 k ((hNmem k).1 k.2) (by simpa using hne)
    have h0 : opForm C k k = 0 := by rw [opForm_apply, hk, inner_zero_right]
    rw [opForm_reducedHessian, opForm_apply] at h0
    linarith
  have hCsurj : Function.Surjective C := LinearMap.injective_iff_surjective.mp hCinj
  -- Step 3: assemble Y j = y0 + k.
  have hY : ∀ j : ι, ∃ y : V, (j ∈ W → ∀ i ∈ W, ⟪P.a i, y⟫ = if i = j then 1 else 0) ∧
      ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → ⟪k, P.H y⟫ = 0 := by
    intro j
    obtain ⟨y0, hy0⟩ : ∃ y0, T y0 = fun i : W => if (i : ι) = j then 1 else 0 := by
      have : (fun i : W => if (i : ι) = j then (1 : ℝ) else 0) ∈ LinearMap.range T := by
        rw [hrange]; trivial
      exact this
    obtain ⟨k, hk⟩ := hCsurj (-(N.orthogonalProjectionOnto (P.H y0)))
    refine ⟨y0 + k, fun _ i hi => ?_, fun k' hk' => ?_⟩
    · rw [inner_add_right, ((hNmem k).1 k.2) i hi, add_zero]
      exact congrFun hy0 ⟨i, hi⟩
    · have hCk : (C k : V) = -(N.orthogonalProjectionOnto (P.H y0) : V) := by rw [hk]; rfl
      have e1 : ⟪k', P.H k⟫ = ⟪k', (C k : V)⟫ := by
        simp only [C, reducedHessian, LinearMap.coe_comp, Function.comp_apply,
          Submodule.coe_subtype, ContinuousLinearMap.coe_coe]
        exact (Submodule.inner_orthogonalProjectionOnto_eq_of_mem_left
          (⟨k', hk'⟩ : N) (P.H k)).symm
      have e2 : ⟪k', P.H y0⟫ = ⟪k', (N.orthogonalProjectionOnto (P.H y0) : V)⟫ :=
        (Submodule.inner_orthogonalProjectionOnto_eq_of_mem_left (⟨k', hk'⟩ : N) (P.H y0)).symm
      rw [map_add, inner_add_right, e1, e2, hCk, inner_neg_right]
      ring
  choose Y hY1 hY2 using hY
  exact ⟨Y, fun i hi j hj => hY1 j hj i hi, fun j _ k hk => hY2 j k hk⟩

/-- **T0, sufficiency, under FGM A2, A3, A5** (T-CC §1 T0, ⇐): at a KKT point whose working set `W`
contains every active constraint (A2), has linearly independent rows (A3) and a positive definite
reduced Hessian (A5), and whose multipliers are supported on `W`, `pᵀHp ≥ 0` on the critical cone
implies local minimality. (Route: the cone condition makes `Θ` copositive via `Y0_crit`, then
`fgm_3_6_sufficient`.) The general T0 sufficiency WITHOUT A3/A5 is not proved here (see the README).
Proved (statement under review). -/
theorem localMin_of_curv_nonneg_fgm (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Finset ι) (hsupp : ∀ i, μ i ≠ 0 → i ∈ W) (hWact : ∀ i ∈ W, P.Active x i)
    (hA2 : ∀ i, P.Active x i → i ∈ W) (hA3 : LinearIndependent ℝ (fun i : W => P.a i))
    (hA5 : ∀ k : V, (∀ i ∈ W, ⟪P.a i, k⟫ = 0) → k ≠ 0 → 0 < ⟪k, P.H k⟫)
    (hcurv : ∀ p, P.Crit x μ p → 0 ≤ ⟪p, P.H p⟫) : P.IsLocalMin x := by
  obtain ⟨Y, hY⟩ := exists_Y P W hA3 hA5
  refine fgm_3_6_sufficient hH hK W hsupp hWact hY (fun k hk => ?_) (fun v hv => ?_)
  · by_cases hk0 : k = 0
    · simp [hk0]
    · exact (hA5 k hk hk0).le
  · have := hcurv _ (Y0_crit hK W hA2 hY v hv)
    rwa [quad_sum] at this

end QProb

end QpKernelProofs
