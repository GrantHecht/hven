import QpKernelProofs.FpModel
import QpKernelProofs.FpSigma
import QpKernelProofs.Transitions

/-!
# Group 14k. CONG-FP (PO-1(a)): the executable mode-A swap curvature bound

PO-1(a) (r5 proof obligations): given computed `π̂_p`, `ŷ = fl(Sᵀπ̂_p)`, residual bound
`ρ_π ≥ ‖Bᵀπ̂_p − e_p‖`, `β ≥ ‖B⁻¹‖₂`, `ν_S ≥ ‖S‖₂`, with `e_y := ν_S·β·ρ_π + E_dot`, a computed
`λ′_lo` from `λ_lo` and the readings is a lower bound of Theorem CONG/MS78(22)'s
`λ′ = λ/(1 + ‖y + e_q‖)²` (exact core `swap_lambda`, `Transitions.lean`).

The transcription follows the general transcription rules (2026-12-14), which are binding on every FP
procedure: the design text's single division by the up-rounded square `(·)²up` is replaced by
SEQUENTIAL down-rounded division by the up-rounded denominator `D := 1 +up (‖ŷ + e_q‖_hi +up e_y)`
(rule (i): no bound is ever divided by a rounded product of bounds), so
`λ′_lo := (λ_lo /dn D) /dn D`.

Split as elsewhere: `cong_err` proves the `ν_S·β·ρ_π` propagation piece of `e_y` exactly
(`‖Sᵀπ_p − Sᵀπ̂_p‖ ≤ ν_S·β·ρ_π`); the main theorem takes the TOTAL error `‖y − ŷ‖ ≤ e_y`
(propagation plus the `fl`-dot `E_dot` term) as one hypothesis — the per-component BK-DOT
aggregation is the same `dotFl_err`/`eDot` pattern proved in groups 9, 14b and 14i and is not
repeated here. ADDED HYPOTHESIS `0 ≤ λ_lo`: the exact core requires `0 ≤ λ`, and a negative
computed `λ_lo` divided by a LARGER denominator would move the quotient the wrong way — a
`λ_lo < 0` reading must be refused, not converted. As everywhere in groups 9–14, the theorems
cover executions in which no floating-point operation overflows.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-- The `ν_S·β·ρ_π` propagation piece of `e_y`: with `π_p := B⁻ᵀe_p` the true dual direction and
`π̂_p` any computed one, `‖Sᵀπ_p − Sᵀπ̂_p‖ ≤ ν_S·(β·ρ_π)`. Proved (statement under review). -/
theorem cong_err {m' k : Type*} [Fintype m'] [Fintype k] [DecidableEq m']
    (S : Matrix m' k ℝ) (B : Matrix m' m' ℝ) (hB : IsUnit B.det) (p : m') (πh : m' → ℝ)
    {νS β ρπ : ℝ} (hνS0 : 0 ≤ νS) (hβ0 : 0 ≤ β)
    (hνS : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v)
    (hβ : ∀ v, vn (B⁻¹ᵀ *ᵥ v) ≤ β * vn v)
    (hρ : vn (Bᵀ *ᵥ πh - Pi.single p 1) ≤ ρπ) :
    vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh) ≤ νS * (β * ρπ) := by
  have hBt : IsUnit Bᵀ.det := by rwa [Matrix.det_transpose]
  have hπ : B⁻¹ᵀ *ᵥ Pi.single p 1 - πh = B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh) := by
    rw [mulVec_sub]
    congr 1
    rw [Matrix.transpose_nonsing_inv, mulVec_mulVec, nonsing_inv_mul _ hBt, one_mulVec]
  have h1 : Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh =
      Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)) := by
    rw [← mulVec_sub, hπ]
  rw [h1]
  have h2 := hνS (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh))
  have h3 := hβ (Pi.single p 1 - Bᵀ *ᵥ πh)
  have h4 : vn (Pi.single p 1 - Bᵀ *ᵥ πh) ≤ ρπ := by
    rw [← vn_neg, neg_sub]
    exact hρ
  calc vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)))
      ≤ νS * vn (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)) := h2
    _ ≤ νS * (β * vn (Pi.single p 1 - Bᵀ *ᵥ πh)) :=
        mul_le_mul_of_nonneg_left h3 hνS0
    _ ≤ νS * (β * ρπ) := by
        have h5 : β * vn (Pi.single p 1 - Bᵀ *ᵥ πh) ≤ β * ρπ :=
          mul_le_mul_of_nonneg_left h4 hβ0
        exact mul_le_mul_of_nonneg_left h5 hνS0

namespace FPModel

variable (M : FPModel)

/-- The adopted CONG-FP denominator `D := 1 +up (‖ŷ + e_q‖_hi +up e_y)` and value
`λ′_lo := (λ_lo /dn D) /dn D` (sequential division, rule (i)). [CHANGED 2026-12-14, G16 review:
docstring only] `congLam` is TOTAL: it does not model the binding `λ_lo < 0 ⇒ UNDEFINED`
refusal (errata G17). The refusal is the CALLER's guard — every theorem consuming `congLam`
takes `0 ≤ λ_lo` as a hypothesis, and C++ must reject a negative or non-finite `λ_lo` before
either division. -/
noncomputable def congLam (lamlo zhi ey : ℝ) : ℝ :=
  M.divDn (M.divDn lamlo (M.addUp 1 (M.addUp zhi ey))) (M.addUp 1 (M.addUp zhi ey))

/-- **CONG-FP, the scalar bound**: on valid readings (`λ_lo ≤ λ` with the ADDED `0 ≤ λ_lo`,
`‖y − ŷ‖ ≤ e_y`, `‖ŷ + e_q‖ ≤ z_hi`), the computed `λ′_lo` is a lower bound of the exact
`λ/(1 + ‖y + e_q‖)²`. Proved (statement under review). -/
theorem congLam_le {k : Type*} [Fintype k] [DecidableEq k] {lam lamlo : ℝ}
    (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam) (y yh : k → ℝ) (q : k)
    {ey zhi : ℝ} (hey : vn (y - yh) ≤ ey) (hz : vn (yh + Pi.single q 1) ≤ zhi) :
    M.congLam lamlo zhi ey ≤ lam / (1 + vn (y + Pi.single q 1)) ^ 2 := by
  set D := M.addUp 1 (M.addUp zhi ey) with hD_def
  set Dex := 1 + vn (y + Pi.single q 1) with hDex_def
  have hDex0 : 0 < Dex := by
    rw [hDex_def]
    linarith [vn_nonneg (y + Pi.single q 1)]
  have hDexD : Dex ≤ D := by
    have h1 : y + Pi.single q 1 = (yh + Pi.single q 1) + (y - yh) := by abel
    have h2 : vn (y + Pi.single q 1) ≤ vn (yh + Pi.single q 1) + vn (y - yh) := by
      rw [h1]
      exact vn_add_le _ _
    have h3 := M.addUp_ge zhi ey
    have h4 := M.addUp_ge 1 (M.addUp zhi ey)
    rw [hDex_def, hD_def]
    linarith
  have hD0 : 0 < D := lt_of_lt_of_le hDex0 hDexD
  have h5 := M.divDn_le lamlo D
  have h6 := M.divDn_le (M.divDn lamlo D) D
  have h7 : M.divDn lamlo D / D ≤ lamlo / D / D := div_le_div_of_nonneg_right h5 hD0.le
  have s1 : lamlo / D ≤ lamlo / Dex := div_le_div_of_nonneg_left hlam0 hDex0 hDexD
  have s2 : lamlo / D / D ≤ lamlo / D / Dex :=
    div_le_div_of_nonneg_left (div_nonneg hlam0 hD0.le) hDex0 hDexD
  have s3 : lamlo / D / Dex ≤ lamlo / Dex / Dex := div_le_div_of_nonneg_right s1 hDex0.le
  have s4 : lamlo / Dex / Dex ≤ lam / Dex / Dex :=
    div_le_div_of_nonneg_right (div_le_div_of_nonneg_right hlamle hDex0.le) hDex0.le
  have hsq : lam / Dex / Dex = lam / Dex ^ 2 := by rw [pow_two, ← div_div]
  simp only [congLam, ← hD_def]
  linarith

/-- **CONG-FP against the exact core** (`swap_lambda`, MS78 (22)): under Theorem CONG's exact
hypotheses (`λ ≥ 0` a valid curvature bound for `M_s`, pivot `y_q ≠ 0`) and the FP readings, the
computed `λ′_lo` is a valid curvature bound for the swapped reduced Hessian
`(G⁻¹)ᵀM_sG⁻¹`-form `GᵀM_sG` with `G = msG y q`. Proved (statement under review). -/
theorem cong_fp_sound {k : Type*} [Fintype k] [DecidableEq k] (Ms : Matrix k k ℝ)
    {lam lamlo : ℝ} (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam)
    (hM : ∀ v, lam * (v ⬝ᵥ v) ≤ v ⬝ᵥ (Ms *ᵥ v)) (y yh : k → ℝ) (q : k) (hq : y q ≠ 0)
    {ey zhi : ℝ} (hey : vn (y - yh) ≤ ey) (hz : vn (yh + Pi.single q 1) ≤ zhi) (x : k → ℝ) :
    M.congLam lamlo zhi ey * (x ⬝ᵥ x) ≤ x ⬝ᵥ (((msG y q)ᵀ * Ms * msG y q) *ᵥ x) := by
  have h1 := M.congLam_le hlam0 hlamle y yh q hey hz
  have h2 := swap_lambda Ms (hlam0.trans hlamle) hM y q hq x
  have h3 : M.congLam lamlo zhi ey * (x ⬝ᵥ x) ≤
      lam / (1 + vn (y + Pi.single q 1)) ^ 2 * (x ⬝ᵥ x) :=
    mul_le_mul_of_nonneg_right h1 (dot_self_nonneg x)
  linarith

/-! ### Group 16b. CONG-FP: the constructed `e_y`

PO-1(a)'s "Given computed `π̂_p`, `ŷ = fl(Sᵀπ̂_p)`, residual bound `ρ_π ≥ ‖Bᵀπ̂_p − e_p‖`,
`β ≥ ‖B⁻¹‖₂`, `ν_S ≥ ‖S‖₂: with `e_y := ν_S·β·ρ_π + E_dot` …". Group 14k took the TOTAL error
`‖y − ŷ‖ ≤ e_y` as one hypothesis; here `e_y` is CONSTRUCTED from the design's two stated
pieces, in outward arithmetic per the general transcription rules (only up-rounded multiplies and
adds of non-negative readings — no division, no down-rounding, so none of the refuted shapes can
arise):

* the propagation piece `ν_S·β·ρ_π` (exact content: `cong_err`), transcribed as
  `(ν_S ×up β) ×up ρ_π`;
* the `E_dot` piece: `ŷ_i = fl((Sᵀπ̂_p)_i)` is the plain serial dot (`dotFl`), whose per-entry
  error BK-DOT bounds by `ê_i := E_dot(m, P_i)` for any `P_i ≥ Σ_l |S_li·π̂_l|`
  (`dotFl_err_le_eDot`, the groups 9/14i pattern packaged over `FPModel`); the entries are
  aggregated by the up-rounded ℓ1 dominance `Σup_i ê_i ≥ ‖ê‖₂ ≥ ‖Sᵀπ̂_p − ŷ‖`
  (`vn_le_sum_abs`, `sumUpList_ge`).

HONEST BOUNDARY (what the design text does not state): PO-1(a) writes the `E_dot` piece as one
scalar without saying how the componentwise values are aggregated; the construction here uses
the ℓ1 dominance above, which is sound and slightly loose (an ℓ2 aggregation through `nrm2_hi`
of the computed `ê` would be tighter but needs the representability of those computed entries,
which the design does not state). The `P_i` inputs and the `z_hi` reading
(`‖ŷ + e_q‖ ≤ z_hi`, the design's `nrm2_hi(ŷ + e_q)`) remain reading hypotheses exactly as in
groups 14k/15b. [CHANGED 2026-12-14, G16 review] `hz` bounds the EXACT `ŷ + e_q`; the concrete
`nrm2_hi` of the STORED vector (entry `q` = `fl(ŷ_q + 1)`) does NOT qualify by itself — the
rounding of `ŷ_q + 1` needs an enclosure (`cong_fp_constructed_stored`, group 16c, with the
proposed `congZhi`).

`cong_fp_constructed` composes the constructed `e_y` with `cong_fp_sound`: the executable CONG
obligation is then conditional on the `λ_lo ≥ 0` guard, the model scope (no overflow,
`FpEnvGuard`), the dimension cap `m ≤ 2²⁶`, and the design's stated input readings
(`B` nonsingular with `β`, `ν_S`, `ρ_π`, `P_i`, `z_hi` valid, `λ_lo ≤ λ` valid for `M_s`, pivot
`y_q ≠ 0`) — no residual `e_y` hypothesis remains. -/

/-- `ℓ2 ≤ ℓ1`: the Euclidean norm is dominated by the sum of absolute values. -/
theorem vn_le_sum_abs {ι : Type*} [Fintype ι] (v : ι → ℝ) : vn v ≤ ∑ i, |v i| := by
  have hS : ∀ j : ι, |v j| ≤ ∑ i, |v i| := fun j =>
    Finset.single_le_sum (fun i _ => abs_nonneg (v i)) (Finset.mem_univ j)
  have h1 : v ⬝ᵥ v ≤ (∑ i, |v i|) ^ 2 := by
    calc v ⬝ᵥ v = ∑ i, v i * v i := rfl
      _ ≤ ∑ i, |v i| * ∑ j, |v j| := by
          refine Finset.sum_le_sum fun i _ => ?_
          have h2 : v i * v i = |v i| * |v i| := (abs_mul_abs_self (v i)).symm
          rw [h2]
          exact mul_le_mul_of_nonneg_left (hS i) (abs_nonneg _)
      _ = (∑ i, |v i|) ^ 2 := by rw [← Finset.sum_mul]; ring
  have h0 : 0 ≤ ∑ i, |v i| := Finset.sum_nonneg fun i _ => abs_nonneg _
  calc vn v = √(v ⬝ᵥ v) := rfl
    _ ≤ √((∑ i, |v i|) ^ 2) := Real.sqrt_le_sqrt h1
    _ = ∑ i, |v i| := Real.sqrt_sq h0

/-- The up-rounded serial accumulation `s = 0; s = add_up(s, x_i)`. -/
noncomputable def sumUpList (L : List ℝ) : ℝ := L.foldl M.addUp 0

theorem sumUpList_from_ge (L : List ℝ) : ∀ s : ℝ, s + L.sum ≤ L.foldl M.addUp s := by
  induction L with
  | nil => intro s; simp
  | cons x xs ih =>
    intro s
    have h1 := M.addUp_ge s x
    have h2 := ih (M.addUp s x)
    simp only [List.foldl_cons, List.sum_cons] at h2 ⊢
    linarith

theorem sumUpList_ge (L : List ℝ) : L.sum ≤ M.sumUpList L := by
  have := M.sumUpList_from_ge L 0
  simpa [sumUpList] using this

/-- BK-DOT packaged over `FPModel`: a plain serial `K`-term dot (`dotFl`) errs by at most
`E_dot(K, P)` for any `P ≥ Σ|a_k·b_k|`, `K ≤ 2²⁶` (`dotFl_err` + the `eDot` formula; the
`FPModelR` packaging of group 15b is the same statement over the extended model). Proved
(statement under review). -/
theorem dotFl_err_le_eDot {K : ℕ} (hK : K ≤ 2 ^ 26) (a b : Fin K → ℝ) {P : ℝ}
    (hP : ∑ k, |a k * b k| ≤ P) :
    |M.dotFl a b - ∑ k, a k * b k| ≤ M.eDot K P := by
  have h1 := M.dotFl_err a b le_rfl hK
  have hγ0 : 0 ≤ M.gammaUp K := by
    have hg := (M.gammaUp_bounds hK).1
    have hku := M.nat_mul_u_lt_one hK
    have hku0 : 0 ≤ (K : ℝ) * M.u := mul_nonneg (Nat.cast_nonneg K) M.u_pos.le
    have : 0 ≤ M.gam K := div_nonneg hku0 (by linarith)
    linarith
  have h2 : M.gammaUp K * ∑ k, |a k * b k| ≤ M.gammaUp K * P :=
    mul_le_mul_of_nonneg_left hP hγ0
  have h3 := M.mulUp_ge (M.gammaUp K) P
  have h4 := M.addUp_ge (M.mulUp (M.gammaUp K) P) (M.fl (K * M.η))
  have h5 : M.fl ((K : ℝ) * M.η) = (K : ℝ) * M.η :=
    M.fl_nat_eta (lt_of_le_of_lt hK (by norm_num))
  simp only [eDot]
  linarith

/-- The constructed executable `e_y`: the propagation piece `(ν_S ×up β) ×up ρ_π` plus the
up-accumulated componentwise `E_dot` readings, added upward. Only up-rounded operations on
non-negative readings — rule-(i)-clean (no division by any rounded product). -/
noncomputable def congEy {kN : ℕ} (νS β ρπ : ℝ) (eh : Fin kN → ℝ) : ℝ :=
  M.addUp (M.mulUp (M.mulUp νS β) ρπ) (M.sumUpList (List.ofFn eh))

/-- **The constructed `e_y` is a valid total error bound**: `‖y − ŷ‖ ≤ e_y` for the true
`y = Sᵀπ_p` (`π_p = B⁻ᵀe_p`) and ANY computed `ŷ` whose componentwise distance to `Sᵀπ̂_p` is
bounded by `ê` — the design's two pieces, propagation (`cong_err`) plus `E_dot`, composed.
Proved (statement under review). -/
theorem congEy_ge {mN kN : ℕ} (S : Matrix (Fin mN) (Fin kN) ℝ) (B : Matrix (Fin mN) (Fin mN) ℝ)
    (hB : IsUnit B.det) (p : Fin mN) (πh : Fin mN → ℝ) (yh eh : Fin kN → ℝ)
    {νS β ρπ : ℝ} (hνS0 : 0 ≤ νS) (hβ0 : 0 ≤ β)
    (hνS : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v) (hβ : ∀ v, vn (B⁻¹ᵀ *ᵥ v) ≤ β * vn v)
    (hρ : vn (Bᵀ *ᵥ πh - Pi.single p 1) ≤ ρπ)
    (herr : ∀ i, |yh i - (Sᵀ *ᵥ πh) i| ≤ eh i) :
    vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - yh) ≤ M.congEy νS β ρπ eh := by
  have hprop := cong_err S B hB p πh hνS0 hβ0 hνS hβ hρ
  -- the E_dot piece, aggregated by ℓ1 dominance
  have hdot : vn (Sᵀ *ᵥ πh - yh) ≤ M.sumUpList (List.ofFn eh) := by
    have h1 : vn (Sᵀ *ᵥ πh - yh) ≤ ∑ i, |(Sᵀ *ᵥ πh - yh) i| := vn_le_sum_abs _
    have h2 : ∑ i, |(Sᵀ *ᵥ πh - yh) i| ≤ ∑ i, eh i := by
      refine Finset.sum_le_sum fun i _ => ?_
      rw [Pi.sub_apply, abs_sub_comm]
      exact herr i
    have h3 : (List.ofFn eh).sum = ∑ i, eh i := List.sum_ofFn
    have h4 := M.sumUpList_ge (List.ofFn eh)
    rw [h3] at h4
    linarith
  -- triangle, then outward arithmetic
  have htri : vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - yh) ≤
      vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh) + vn (Sᵀ *ᵥ πh - yh) := by
    have h0 : (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh) + (Sᵀ *ᵥ πh - yh) =
        Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - yh := sub_add_sub_cancel _ _ _
    calc vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - yh)
        = vn ((Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh) + (Sᵀ *ᵥ πh - yh)) := by rw [h0]
      _ ≤ _ := vn_add_le _ _
  have hρ0 : 0 ≤ ρπ := (vn_nonneg _).trans hρ
  have hm1 := M.mulUp_ge νS β
  have hm2 := M.mulUp_ge (M.mulUp νS β) ρπ
  have hm3 : νS * β * ρπ ≤ M.mulUp νS β * ρπ := mul_le_mul_of_nonneg_right hm1 hρ0
  have ha := M.addUp_ge (M.mulUp (M.mulUp νS β) ρπ) (M.sumUpList (List.ofFn eh))
  have hassoc : νS * (β * ρπ) = νS * β * ρπ := by ring
  simp only [congEy]
  linarith

/-- **CONG-FP, the constructed executable obligation** (PO-1(a) with `e_y` built, group 16b):
with `ŷ_i := fl((Sᵀπ̂_p)_i)` the plain serial dots and
`e_y := (ν_S ×up β) ×up ρ_π +up Σup_i E_dot(m, P_i)`, the computed `λ′_lo` (group 14k's adopted
sequential form) is a valid curvature bound for the swapped `GᵀM_sG`, `G = msG y q`,
`y = Sᵀ(B⁻ᵀe_p)`. No residual `e_y` hypothesis remains.

[CHANGED 2026-12-14, G16 review] CONDITIONAL SCHEMA (PROCESS rule 3): no C++ CONG procedure is
covered (none exists at the pin `61aad73a5`), and no implementation-to-exact-object mapping is
proved. `congLam` is TOTAL: the `λ_lo ≥ 0` refusal is the CALLER's guard (`hlam0`). Every
remaining hypothesis (the review's table):
* `M : FPModel` — MODEL AXIOM package: RNE binary64, gradual underflow, unbounded exponent; code
  transfer only for no-overflow executions under `FpEnvGuard`.
* `hm : m ≤ 2²⁶` — CODE-CHECKABLE GUARD (Γ / BK-DOT).
* `hB : IsUnit B.det` — ANALYTIC ASSUMPTION: exact basis nonsingularity, to come from certified
  rank evidence.
* `hP` — ANALYTIC READING INVARIANT: `P_i ≥ Σ_l |S_li π̂_l|`; discharged only if the outward
  absolute-product sum is implemented as specified.
* `hlam0 : 0 ≤ λ_lo` — CODE-CHECKABLE GUARD (binding G17 refusal; the caller's).
* `hlamle : λ_lo ≤ λ` — ANALYTIC ASSUMPTION: validity of the tracked curvature lower reading.
* `hM` — ANALYTIC ASSUMPTION: `λ` is a true curvature bound for the exact `M_s`.
* `hq : y_q ≠ 0` — ANALYTIC ASSUMPTION: the EXACT pivot is nonzero; not checkable from a rounded
  pivot, needs certified basis/rank reasoning.
* `hνS0 : 0 ≤ ν_S`, `hβ0 : 0 ≤ β` — CODE-CHECKABLE GUARDS (signs of the readings).
* `hνS`, `hβ` — ANALYTIC ASSUMPTIONS: `ν_S ≥ ‖Sᵀ‖₂`, `β ≥ ‖B⁻ᵀ‖₂` (operator encodings).
* `hρ` — ANALYTIC READING INVARIANT: `ρ_π ≥ ‖Bᵀπ̂_p − e_p‖` (exact solve residual).
* `hz` — ANALYTIC READING INVARIANT: `z_hi ≥ ‖ŷ + e_q‖` for the EXACT unrounded `ŷ + e_q`; a
  concrete implementation stores `fl(ŷ_q + 1)` — `cong_fp_constructed_stored` (group 16c)
  replaces `hz` by a reading of the STORED vector with the proposed enclosure `congZhi`.
* `x` — the universal test vector, not a premise.
Consistency model: `cong_fp_constructed_consistent` (`G16Models.lean`). Proved (statement under
review). -/
theorem cong_fp_constructed {mN kN : ℕ} (hm : mN ≤ 2 ^ 26)
    (S : Matrix (Fin mN) (Fin kN) ℝ) (B : Matrix (Fin mN) (Fin mN) ℝ) (hB : IsUnit B.det)
    (p : Fin mN) (πh : Fin mN → ℝ) (P : Fin kN → ℝ)
    (hP : ∀ i, ∑ l, |S l i * πh l| ≤ P i)
    (Ms : Matrix (Fin kN) (Fin kN) ℝ) {lam lamlo : ℝ}
    (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam)
    (hM : ∀ v, lam * (v ⬝ᵥ v) ≤ v ⬝ᵥ (Ms *ᵥ v)) (q : Fin kN)
    (hq : (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q ≠ 0)
    {νS β ρπ zhi : ℝ} (hνS0 : 0 ≤ νS) (hβ0 : 0 ≤ β)
    (hνS : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v) (hβ : ∀ v, vn (B⁻¹ᵀ *ᵥ v) ≤ β * vn v)
    (hρ : vn (Bᵀ *ᵥ πh - Pi.single p 1) ≤ ρπ)
    (hz : vn ((fun i => M.dotFl (fun l => S l i) πh) + Pi.single q 1) ≤ zhi)
    (x : Fin kN → ℝ) :
    M.congLam lamlo zhi (M.congEy νS β ρπ fun i => M.eDot mN (P i)) * (x ⬝ᵥ x) ≤
      x ⬝ᵥ (((msG (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q)ᵀ * Ms *
        msG (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q) *ᵥ x) := by
  have herr : ∀ i, |(fun i => M.dotFl (fun l => S l i) πh) i - (Sᵀ *ᵥ πh) i| ≤
      M.eDot mN (P i) := fun i => by
    have h := M.dotFl_err_le_eDot hm (fun l => S l i) πh (hP i)
    have he : (Sᵀ *ᵥ πh) i = ∑ l, S l i * πh l := by
      simp [Matrix.mulVec, dotProduct, Matrix.transpose_apply]
    rw [he]
    exact h
  have hey := M.congEy_ge S B hB p πh (fun i => M.dotFl (fun l => S l i) πh)
    (fun i => M.eDot mN (P i)) hνS0 hβ0 hνS hβ hρ herr
  exact M.cong_fp_sound Ms hlam0 hlamle hM _ _ q hq hey hz x

/-! ### Group 16c (item 4). [CHANGED 2026-12-14, G16 review] The `fl(ŷ_q + 1)` formation in `z_hi`

`cong_fp_constructed`'s `hz` bounds the EXACT vector `ŷ + e_q`, while a concrete implementation
stores `w := ŷ` with entry `q` replaced by `fl(ŷ_q + 1)` and reads `nrm2_hi(w)`. The review
requires either an explicit addition-error enclosure or a separate proof. Proved here: ONE sound
enclosure, from the model's `fl_err` alone (no representability needed),
`|fl(x) − x| ≤ 2u·|fl(x)| + η`, so
`z_hi := z_w +up ((2u ×up |w_q|) +up η)` with `z_w ≥ ‖w‖` encloses `‖ŷ + e_q‖`
(`congZhi`, `congZhi_ge`). [CHANGED 2026-12-14] The formula is adopted as design erratum G20 (2026-12-14): `z_hi := z_w +up ((2u ×up |w_q|) +up η)` on the STORED vector, `w_q = fl(ŷ_q + 1)`; a tighter addition-specific enclosure via `fl_add_err` exists and is a possible later tightening, not implemented. `2u = 2⁻⁵²` and
`η = 2⁻¹⁰⁷⁴` are exact binary64 constants. -/

/-- One rounding, enclosed relative to the COMPUTED value: `|fl(x) − x| ≤ 2u·|fl(x)| + η`, from
`fl_err` (`u ≤ ½`). Proved (statement under review). -/
theorem fl_err_computed (x : ℝ) : |M.fl x - x| ≤ 2 * M.u * |M.fl x| + M.η := by
  have h1 := M.fl_err x
  have hx : |x| ≤ |M.fl x| + |M.fl x - x| := by
    have := abs_sub (M.fl x) (M.fl x - x)
    simp only [sub_sub_cancel] at this
    linarith
  have hu : M.u ≤ 1 / 2 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
  have hu0 := M.u_pos
  have he0 : 0 ≤ |M.fl x - x| := abs_nonneg _
  have h2 : M.u * |x| ≤ M.u * (|M.fl x| + |M.fl x - x|) := mul_le_mul_of_nonneg_left hx hu0.le
  have h3 : 0 ≤ |M.fl x - x| * (1 / 2 - M.u) := mul_nonneg he0 (by linarith)
  nlinarith

/-- The stored vector `w` (`ŷ` with entry `q` replaced by `fl(ŷ_q + 1)`) differs from the exact
`ŷ + e_q` only at `q`: `‖ŷ + e_q‖ ≤ ‖w‖ + 2u·|w_q| + η`. Proved (statement under review). -/
theorem vn_add_single_le_stored {k : Type*} [Fintype k] [DecidableEq k] (yh : k → ℝ) (q : k) :
    vn (yh + Pi.single q 1) ≤
      vn (Function.update yh q (M.fl (yh q + 1))) + (2 * M.u * |M.fl (yh q + 1)| + M.η) := by
  set c := (yh q + 1) - M.fl (yh q + 1) with hc
  have hsplit : yh + Pi.single q 1 = Function.update yh q (M.fl (yh q + 1)) + Pi.single q c := by
    funext i
    by_cases hi : i = q
    · subst hi
      simp [hc]
    · simp [hi, Function.update_of_ne hi]
  have hsingle : vn (Pi.single q c : k → ℝ) ≤ |c| := by
    refine (vn_le_sum_abs _).trans (le_of_eq ?_)
    have : ∀ i, |(Pi.single q c : k → ℝ) i| = if i = q then |c| else 0 := by
      intro i
      by_cases hi : i = q
      · subst hi; simp
      · simp [hi]
    simp only [this, Finset.sum_ite_eq', Finset.mem_univ, ite_true]
  have hc' : |c| ≤ 2 * M.u * |M.fl (yh q + 1)| + M.η := by
    rw [hc, abs_sub_comm]
    exact M.fl_err_computed _
  rw [hsplit]
  linarith [vn_add_le (Function.update yh q (M.fl (yh q + 1))) (Pi.single q c)]

/-- [CHANGED 2026-12-14, G16 review, item 4] The enclosing `z_hi` (errata G20, adopted 2026-12-14) from a reading
`z_w ≥ ‖w‖` of the stored vector and its stored entry `w_q = fl(ŷ_q + 1)`:
`z_hi := z_w +up ((2u ×up |w_q|) +up η)`. -/
noncomputable def congZhi (zw wq : ℝ) : ℝ := M.addUp zw (M.addUp (M.mulUp (2 * M.u) |wq|) M.η)

/-- `congZhi` encloses the exact `‖ŷ + e_q‖`. Proved (statement under review). -/
theorem congZhi_ge {k : Type*} [Fintype k] [DecidableEq k] (yh : k → ℝ) (q : k) {zw : ℝ}
    (hzw : vn (Function.update yh q (M.fl (yh q + 1))) ≤ zw) :
    vn (yh + Pi.single q 1) ≤ M.congZhi zw (M.fl (yh q + 1)) := by
  have h1 := M.vn_add_single_le_stored yh q
  have h2 := M.mulUp_ge (2 * M.u) |M.fl (yh q + 1)|
  have h3 := M.addUp_ge (M.mulUp (2 * M.u) |M.fl (yh q + 1)|) M.η
  have h4 := M.addUp_ge zw (M.addUp (M.mulUp (2 * M.u) |M.fl (yh q + 1)|) M.η)
  simp only [congZhi]
  linarith

/-- [CHANGED 2026-12-14, G16 review, item 4] **CONG-FP with the stored `fl(ŷ_q + 1)`**: as
`cong_fp_constructed`, with `hz` on the exact `ŷ + e_q` REPLACED by the reading `z_w ≥ ‖w‖` of the
STORED vector `w` (`ŷ_q` replaced by `fl(ŷ_q + 1)`), and `z_hi := congZhi z_w w_q`. The concrete
`nrm2_hi(w)` qualifies as `z_w` by `nrm2_sound`. Hypotheses otherwise exactly
`cong_fp_constructed`'s (see the table there; `hzw` is an ANALYTIC READING INVARIANT). CONDITIONAL
SCHEMA: no C++ procedure is covered. Consistency model: `cong_fp_constructed_stored_consistent`
(`G16Models.lean`). Proved (statement under review). -/
theorem cong_fp_constructed_stored {mN kN : ℕ} (hm : mN ≤ 2 ^ 26)
    (S : Matrix (Fin mN) (Fin kN) ℝ) (B : Matrix (Fin mN) (Fin mN) ℝ) (hB : IsUnit B.det)
    (p : Fin mN) (πh : Fin mN → ℝ) (P : Fin kN → ℝ)
    (hP : ∀ i, ∑ l, |S l i * πh l| ≤ P i)
    (Ms : Matrix (Fin kN) (Fin kN) ℝ) {lam lamlo : ℝ}
    (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam)
    (hM : ∀ v, lam * (v ⬝ᵥ v) ≤ v ⬝ᵥ (Ms *ᵥ v)) (q : Fin kN)
    (hq : (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q ≠ 0)
    {νS β ρπ zw : ℝ} (hνS0 : 0 ≤ νS) (hβ0 : 0 ≤ β)
    (hνS : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v) (hβ : ∀ v, vn (B⁻¹ᵀ *ᵥ v) ≤ β * vn v)
    (hρ : vn (Bᵀ *ᵥ πh - Pi.single p 1) ≤ ρπ)
    (hzw : vn (Function.update (fun i => M.dotFl (fun l => S l i) πh) q
        (M.fl (M.dotFl (fun l => S l q) πh + 1))) ≤ zw)
    (x : Fin kN → ℝ) :
    M.congLam lamlo (M.congZhi zw (M.fl (M.dotFl (fun l => S l q) πh + 1)))
        (M.congEy νS β ρπ fun i => M.eDot mN (P i)) * (x ⬝ᵥ x) ≤
      x ⬝ᵥ (((msG (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q)ᵀ * Ms *
        msG (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) q) *ᵥ x) :=
  M.cong_fp_constructed hm S B hB p πh P hP Ms hlam0 hlamle hM q hq hνS0 hβ0 hνS hβ hρ
    (M.congZhi_ge (fun i => M.dotFl (fun l => S l i) πh) q hzw) x

end FPModel

end QpKernelProofs
