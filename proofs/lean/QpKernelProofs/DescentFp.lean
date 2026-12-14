import QpKernelProofs.FpKernels
import QpKernelProofs.Descent

/-!
# T2, floating-point part: AXPY (Claim AX), the line-model bounds, CERT / Theorem D-FP, and the
# computed step-rule inputs

Formalized against the LEAD'S TRANSCRIPTION of the dense design §5.5 (errata G5, G6 applied; ruling
2026-12-14). The kernel module these theorems gate does not exist yet, so there are no file:line
citations; each definition transcribes the lead's formula verbatim. Same model and no-overflow
scope as groups 9–14 (`FpModel.lean`): binary64 round-to-nearest with gradual underflow and an
UNBOUNDED exponent; every theorem applies to a real execution only when no operation overflows, and
the design's non-finiteness refusals have no counterpart here (they only narrow the defined cases).

## 15a. AXPY and Claim AX

The only operation that moves `x`; two separate operations, no fma. Per coordinate:
`t_j := fl(α·d_j)`, `s_j := fl(x_j + t_j)`, and `x⁺_j` is `b` if `(j, b)` is a snap, else
`min(max(s_j, l_j), u_j)`; a coordinate with `d_j = 0` and no snap is copied. The deviation bound is
`δ_hi,j := (u ×up (|s_j| +up |t_j|)) +up η +up c_j` with `c_j := 0` if `x⁺_j = s_j`, else
`succ(|fl(x⁺_j − s_j)|)`; `δ_hi,j := 0` for a copied coordinate.

* `axpyC_ge` answers the lead's first check item: `c_j` as defined bounds `|x⁺_j − s_j|` for EVERY
  real `x⁺_j` — the snap value `b` included, with nothing assumed of `b` — by Claim OUT and the
  symmetry `pred(v) = −succ(−v)`, `fl(−x) = −fl(x)`.
* `axpy_coord_sound` is Claim AX. The proof needs the rounding error measured against the ROUNDED
  RESULT: `|t − αd| ≤ u|t| + η/2` (`fl_err_res`) and `|s − (x + t)| ≤ u|s|` (`fl_add_err_res`, the
  lead's second check item — "addition is exact when subnormal" is used exactly in the form "the sum
  of two doubles has no absolute error term relative to its rounded value"). Both laws were added to
  `FPModel` for this group; they hold for binary64 round-to-nearest (half an ulp of the result) and
  are NOT derivable from the exact-relative `fl_err`/`fl_add_err`, whose second-order deficit
  `u²(|s| + |t|)/(1 − u)` the `η` term cannot absorb. As proved, the real content consumed is
  `u(|s| + |t|) + η/2 + c`, so the `+up η` coefficient carries a factor-2 slack GIVEN
  subnormal-exact addition; with `fl_err_res` alone on both operations (`η/2` each) the `η` is
  consumed exactly.
* `axpy_copied`: the copied coordinate deviates by `0 = δ_hi,j`.
-/

namespace QpKernelProofs

namespace FPModel

variable (M : FPModel)

/-! ### 15a. AXPY (Claim AX) -/

/-- The clamp/snap deviation term `c_j` (design §5.5 AXPY): `0` if `x⁺_j = s_j`, else
`succ(|fl(x⁺_j − s_j)|)`. -/
noncomputable def axpyC (xp s : ℝ) : ℝ := if xp = s then 0 else M.succ |M.fl (xp - s)|

/-- `c_j ≥ |x⁺_j − s_j|` for EVERY real `x⁺_j` — in particular for a snap value `b`, with nothing
assumed of `b` (the lead's first check item: PROVED). Claim OUT plus `pred(v) = −succ(−v)` and
`fl(−x) = −fl(x)`; no representability is needed. -/
theorem axpyC_ge (xp s : ℝ) : |xp - s| ≤ M.axpyC xp s := by
  unfold axpyC
  split_ifs with h
  · simp [h]
  · rcases le_total s xp with hle | hge
    · have h0 : 0 ≤ M.fl (xp - s) := M.fl_nonneg_of_nonneg _ (by linarith)
      rw [abs_of_nonneg (by linarith : (0:ℝ) ≤ xp - s), abs_of_nonneg h0]
      exact M.out_up _
    · have h0 : M.fl (xp - s) ≤ 0 := by
        have := M.fl_mono (show xp - s ≤ 0 by linarith)
        rwa [M.fl_zero] at this
      rw [abs_of_nonpos (by linarith : xp - s ≤ 0), abs_of_nonpos h0]
      have hd := M.out_dn (xp - s)
      rw [M.pred_eq] at hd
      linarith

/-- The AXPY deviation bound `δ_hi,j := (u ×up (|s_j| +up |t_j|)) +up η +up c_j` (design §5.5). -/
noncomputable def axpyDeltaHi (xp s t : ℝ) : ℝ :=
  M.addUp (M.addUp (M.mulUp M.u (M.addUp |s| |t|)) M.η) (M.axpyC xp s)

/-- **Claim AX, per coordinate** (design §5.5): with `t = fl(α·d)`, `s = fl(x + t)` and `x⁺` ANY
real — the stored result after snap or clamp; every branch is covered because `c` accounts for
`|x⁺ − s|` — the stored coordinate deviates from the ideal `y = x + αd` by at most `δ_hi`.
Hypothesis: `x` is a stored double. Proved (statement under review). -/
theorem axpy_coord_sound (x α d xp : ℝ) (hx : M.rep x) :
    |xp - (x + α * d)| ≤ M.axpyDeltaHi xp (M.fl (x + M.fl (α * d))) (M.fl (α * d)) := by
  set t := M.fl (α * d) with ht
  set s := M.fl (x + t) with hs
  have hA : |t - α * d| ≤ M.u * |t| + M.η / 2 := M.fl_err_res _
  have hB : |s - (x + t)| ≤ M.u * |s| := M.fl_add_err_res x t hx (M.fl_rep _)
  have hC : |xp - s| ≤ M.axpyC xp s := M.axpyC_ge xp s
  have hsum : |xp - (x + α * d)| ≤ M.u * (|s| + |t|) + M.η + M.axpyC xp s := by
    have e : xp - (x + α * d) = (xp - s) + (s - (x + t)) + (t - α * d) := by ring
    have h3 : |xp - (x + α * d)| ≤ |xp - s| + |s - (x + t)| + |t - α * d| := by
      rw [e]
      have := abs_add_le (xp - s) (s - (x + t))
      have := abs_add_le ((xp - s) + (s - (x + t))) (t - α * d)
      linarith
    have hη := M.η_pos
    linarith
  have h1 : |s| + |t| ≤ M.addUp |s| |t| := M.addUp_ge _ _
  have h2 : M.u * (|s| + |t|) ≤ M.mulUp M.u (M.addUp |s| |t|) :=
    (mul_le_mul_of_nonneg_left h1 M.u_pos.le).trans (M.mulUp_ge _ _)
  have h3 := M.addUp_ge (M.mulUp M.u (M.addUp |s| |t|)) M.η
  have h4 := M.addUp_ge (M.addUp (M.mulUp M.u (M.addUp |s| |t|)) M.η) (M.axpyC xp s)
  unfold axpyDeltaHi
  linarith

/-- The copied coordinate (`d_j = 0`, no snap): `x⁺_j = x_j` deviates from `y_j = x_j + α·0` by
exactly `0 = δ_hi,j`. -/
theorem axpy_copied (x α : ℝ) : |x - (x + α * 0)| ≤ 0 := by simp

end FPModel

end QpKernelProofs
