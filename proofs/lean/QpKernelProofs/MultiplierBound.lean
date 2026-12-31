import QpKernelProofs.DescentFp

/-!
# An error bound for a computed multiplier

A pricing pass solves `Bᵀπ = g_B` with the stored basis matrix `B` and reads the multiplier
`d_j = g_j − a_jᵀπ` of a label outside the basis. The computed `π̂` and the computed `d̂_j` carry
errors, so the sign of a small `d̂_j` says nothing. This file bounds `|d̂_j − d_j|`, where `d_j`
belongs to the **exact** solve with the stored `B`, from quantities that a program can compute:
the residual `ρ = Bᵀπ̂ − g_B`, a lower bound `σ` of the smallest singular value of `B`, the norm of
the column, and the rounding error of one dot product. A sign read beyond the bound is the sign of
the exact multiplier.

* `ztw_eq`, `zt_defect`, `zt_defect_norm`: `Zᵀw = (w_S − Sᵀŷ) + SᵀB⁻ᵀρ` for `Z = [−B⁻¹S; I]`.
* `mult_defect`, `mult_err_exact`: the same for one column, and with an error of the gradient.
* `dHat_err_eDot`, `absSum_ge`, `residual_ge`, `residual_prog`: the residual of a computed solution
  of a system.
* `dHat_err_raw`, `rhoHi_ge`, `mult_err`, `mult_err_cheap`: the bound in the rounding model.
* `neg_certified`, `pos_certified`, `certified_iff`: what may be concluded from it.
* `slack_*`, `mult_scaled`: the multiplier of a row, and scaling of rows.
* `slope_err_exact`: the same number read from the direction solve.
* `sigma_needed`: with a `σ` that is too large the conclusion is false.

Scope. `σ` enters as a hypothesis, `σ‖v‖ ≤ ‖Bv‖` for all `v`; an estimate of a condition number does
not provide it. The other readings are hypotheses too: upper readings of the norm of the column, of
`Σ|v π̂_i|` and of `‖π̂‖`, and the error of the gradient. `rhoHi_ge` proves the reading of the
residual from such readings. The loop is the one of `dHat`: it starts from the gradient entry and
takes the stored entries in their order, with every product and every subtraction rounded; other
orders and fused operations are not covered. The model is binary64 rounding with gradual underflow
and an unbounded exponent (`FPModelR`): executions with an overflow are outside. A column is the
list of its stored entries. Nothing is said about how many signs are decided, or about the
termination of an active-set method.
-/

namespace QpKernelProofs

/-- The upper bound of `nrm2Hi_any` for a vector. -/
theorem FPModel.nrm2HiV_any (M : FPModel) {N : ℕ} (hN : N ≤ 2 ^ 26) (x : Fin N → ℝ) :
    vn x ≤ M.nrm2Hi (M.sumSquares (List.ofFn x)) N := by
  have h := M.nrm2Hi_any (List.ofFn x) (by simpa using hN)
  rw [List.length_ofFn] at h
  refine le_trans (le_of_eq ?_) h
  simp [vn, dotProduct, List.map_ofFn, List.sum_ofFn, Function.comp_def]

end QpKernelProofs

namespace QpKernelProofs.MultiplierBound

open Matrix QpKernelProofs

variable {m : Type*} [Fintype m] [DecidableEq m]

/-! ### The defect identity -/

/-- The exact multiplier `g_j − aᵀB⁻ᵀg_B` of a column `a` with gradient entry `gj`. -/
noncomputable def mult (B : Matrix m m ℝ) (gB : m → ℝ) (gj : ℝ) (a : m → ℝ) : ℝ :=
  gj - a ⬝ᵥ (B⁻¹ᵀ *ᵥ gB)

/-- `π̂ − B⁻ᵀg_B = B⁻ᵀρ` with `ρ = Bᵀπ̂ − g_B`, for every `π̂`. -/
theorem sub_solve (B : Matrix m m ℝ) (hB : IsUnit B.det) (gB πh : m → ℝ) :
    πh - B⁻¹ᵀ *ᵥ gB = B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB) := by
  have hBt : IsUnit Bᵀ.det := by rwa [Matrix.det_transpose]
  rw [mulVec_sub]
  congr 1
  rw [Matrix.transpose_nonsing_inv, mulVec_mulVec, nonsing_inv_mul _ hBt, one_mulVec]

/-- `Zᵀw = w_S − SᵀB⁻ᵀw_B` for the null-space basis `Z = [−B⁻¹S; I]` of `[B S]`. -/
theorem ztw_eq {k : Type*} [Fintype k] [DecidableEq k] (B : Matrix m m ℝ) (S : Matrix m k ℝ)
    (wB : m → ℝ) (wS : k → ℝ) :
    (Matrix.fromRows (-(B⁻¹ * S)) (1 : Matrix k k ℝ))ᵀ *ᵥ Sum.elim wB wS =
      wS - Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ wB) := by
  rw [Matrix.transpose_fromRows, Matrix.fromCols_mulVec]
  simp only [Sum.elim_comp_inl, Sum.elim_comp_inr, transpose_neg, transpose_mul, transpose_one,
    one_mulVec, neg_mulVec, mulVec_mulVec]
  abel

/-- **The defect identity.** For every `ŷ`, with `ρ = Bᵀŷ − w_B`:
`Zᵀw = (w_S − Sᵀŷ) + SᵀB⁻ᵀρ`. -/
theorem zt_defect {k : Type*} [Fintype k] [DecidableEq k] (B : Matrix m m ℝ) (hB : IsUnit B.det)
    (S : Matrix m k ℝ) (wB yh : m → ℝ) (wS : k → ℝ) :
    (Matrix.fromRows (-(B⁻¹ * S)) (1 : Matrix k k ℝ))ᵀ *ᵥ Sum.elim wB wS =
      (wS - Sᵀ *ᵥ yh) + Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ yh - wB)) := by
  rw [ztw_eq, ← sub_solve B hB wB yh, mulVec_sub]
  abel

/-- A lower bound of the smallest singular value, `σ‖v‖ ≤ ‖Bv‖`, gives `‖B⁻ᵀv‖ ≤ ‖v‖/σ`. -/
theorem vn_inv_transpose_le {B : Matrix m m ℝ} (hB : IsUnit B.det) {σ : ℝ} (hσ : 0 < σ)
    (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) (v : m → ℝ) : vn (B⁻¹ᵀ *ᵥ v) ≤ vn v / σ := by
  obtain ⟨w, hw⟩ : ∃ w, w = B⁻¹ᵀ *ᵥ v := ⟨_, rfl⟩
  rw [← hw]
  have h1 : vn w ^ 2 = (B⁻¹ *ᵥ w) ⬝ᵥ v := by
    have h0 : (B⁻¹ᵀ *ᵥ v) ⬝ᵥ w = (B⁻¹ *ᵥ w) ⬝ᵥ v := by
      rw [Matrix.mulVec_transpose, ← Matrix.dotProduct_mulVec, dotProduct_comm]
    rw [vn_sq, ← h0, ← hw]
  have h2 : σ * vn (B⁻¹ *ᵥ w) ≤ vn w := by
    have := hlb (B⁻¹ *ᵥ w)
    rwa [mulVec_mulVec, mul_nonsing_inv _ hB, one_mulVec] at this
  have h3 : vn w ^ 2 ≤ vn (B⁻¹ *ᵥ w) * vn v := by
    rw [h1]; exact (le_abs_self _).trans (abs_dot_le _ _)
  rw [le_div_iff₀ hσ]
  rcases (vn_nonneg w).eq_or_lt with h0 | h0
  · rw [← h0, zero_mul]; exact vn_nonneg v
  · have h4 : σ * vn w ^ 2 ≤ vn w * vn v := by
      calc σ * vn w ^ 2 ≤ σ * (vn (B⁻¹ *ᵥ w) * vn v) := mul_le_mul_of_nonneg_left h3 hσ.le
        _ = σ * vn (B⁻¹ *ᵥ w) * vn v := by ring
        _ ≤ vn w * vn v := mul_le_mul_of_nonneg_right h2 (vn_nonneg v)
    nlinarith

/-- **The norm form of the defect identity**: the computed `w_S − Sᵀŷ` is within `ν_S‖ρ‖/σ` of
`Zᵀw`, for `ν_S ≥ ‖Sᵀ‖₂`. -/
theorem zt_defect_norm {k : Type*} [Fintype k] [DecidableEq k] (B : Matrix m m ℝ)
    (hB : IsUnit B.det) (S : Matrix m k ℝ) (wB yh : m → ℝ) (wS : k → ℝ) {σ νS : ℝ} (hσ : 0 < σ)
    (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) (hν0 : 0 ≤ νS) (hν : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v) :
    vn ((Matrix.fromRows (-(B⁻¹ * S)) (1 : Matrix k k ℝ))ᵀ *ᵥ Sum.elim wB wS - (wS - Sᵀ *ᵥ yh)) ≤
      νS * (vn (Bᵀ *ᵥ yh - wB) / σ) := by
  rw [zt_defect B hB S wB yh wS, add_sub_cancel_left]
  exact (hν _).trans (mul_le_mul_of_nonneg_left (vn_inv_transpose_le hB hσ hlb _) hν0)

/-- The defect identity for one column:
`(g_j − aᵀπ̂) − (g_j − aᵀB⁻ᵀg_B) = −aᵀB⁻ᵀ(Bᵀπ̂ − g_B)`. -/
theorem mult_defect (B : Matrix m m ℝ) (hB : IsUnit B.det) (gB πh a : m → ℝ) (gj : ℝ) :
    (gj - a ⬝ᵥ πh) - mult B gB gj a = -(a ⬝ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB))) := by
  rw [← sub_solve B hB gB πh, dotProduct_sub, mult]
  ring

/-- **The bound without rounding of the dot product, with an error of the gradient.** `gB`, `gj` are
the exact gradient entries, `gBh`, `gjh` the stored ones. The error of the basic entries passes
through `B⁻ᵀ`, that of `g_j` does not. -/
theorem mult_err_exact (B : Matrix m m ℝ) (hB : IsUnit B.det) (gB gBh πh a : m → ℝ) (gj gjh : ℝ)
    {σ : ℝ} (hσ : 0 < σ) (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    |(gjh - a ⬝ᵥ πh) - mult B gB gj a| ≤
      vn a * ((vn (Bᵀ *ᵥ πh - gBh) + vn (gBh - gB)) / σ) + |gjh - gj| := by
  have h0 : (gjh - a ⬝ᵥ πh) - mult B gB gj a =
      -(a ⬝ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB))) + (gjh - gj) := by
    rw [← mult_defect B hB gB πh a gj]; ring
  have h1 : vn (Bᵀ *ᵥ πh - gB) ≤ vn (Bᵀ *ᵥ πh - gBh) + vn (gBh - gB) := by
    have := vn_add_le (Bᵀ *ᵥ πh - gBh) (gBh - gB)
    rwa [sub_add_sub_cancel] at this
  have h2 : |a ⬝ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB))| ≤
      vn a * ((vn (Bᵀ *ᵥ πh - gBh) + vn (gBh - gB)) / σ) :=
    (abs_dot_le _ _).trans (mul_le_mul_of_nonneg_left
      ((vn_inv_transpose_le hB hσ hlb _).trans (div_le_div_of_nonneg_right h1 hσ.le))
      (vn_nonneg a))
  rw [h0]
  calc _ ≤ |-(a ⬝ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB)))| + |gjh - gj| := abs_add_le _ _
    _ ≤ _ := by rw [abs_neg]; linarith

/-- **The same number from the direction solve.** With any `ŷ` for `By = a`, `g_j − g_Bᵀŷ` is within
`‖g_B‖·‖Bŷ − a‖/σ` of the exact multiplier. Here `g_Bᵀŷ` is exact; the rounding of a computed sum of
rates, and rates that are left out of it, are not part of the statement. -/
theorem slope_err_exact (B : Matrix m m ℝ) (hB : IsUnit B.det) (gB yh a : m → ℝ) (gj : ℝ)
    {σ : ℝ} (hσ : 0 < σ) (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    |(gj - gB ⬝ᵥ yh) - mult B gB gj a| ≤ vn gB * (vn (B *ᵥ yh - a) / σ) := by
  have h0 : (gj - gB ⬝ᵥ yh) - mult B gB gj a = -((B⁻¹ᵀ *ᵥ gB) ⬝ᵥ (B *ᵥ yh - a)) := by
    have h1 : (B⁻¹ᵀ *ᵥ gB) ⬝ᵥ (B *ᵥ yh) = gB ⬝ᵥ yh := by
      rw [Matrix.mulVec_transpose, ← Matrix.dotProduct_mulVec, mulVec_mulVec,
        nonsing_inv_mul _ hB, one_mulVec]
    rw [dotProduct_sub, h1, mult, dotProduct_comm a]; ring
  rw [h0, abs_neg]
  calc _ ≤ vn (B⁻¹ᵀ *ᵥ gB) * vn (B *ᵥ yh - a) := abs_dot_le _ _
    _ ≤ vn gB / σ * vn (B *ᵥ yh - a) :=
        mul_le_mul_of_nonneg_right (vn_inv_transpose_le hB hσ hlb _) (vn_nonneg _)
    _ = _ := by ring

/-! ### A column as the list of its stored entries -/

/-- The vector of a list of (row, value) entries. -/
def vec : List (m × ℝ) → m → ℝ
  | [] => 0
  | q :: L => Pi.single q.1 q.2 + vec L

theorem vec_dot (L : List (m × ℝ)) (v : m → ℝ) :
    vec L ⬝ᵥ v = (L.map fun q => q.2 * v q.1).sum := by
  induction L with
  | nil => simp [vec]
  | cons q L ih => simp [vec, add_dotProduct, ih]

omit [Fintype m] in
theorem vec_notin (L : List (m × ℝ)) (i : m) (h : i ∉ L.map Prod.fst) : vec L i = 0 := by
  induction L with
  | nil => rfl
  | cons q L ih =>
    simp only [List.map_cons, List.mem_cons, not_or] at h
    simp [vec, ih h.2, Pi.single_eq_of_ne h.1]

/-- No row stored twice: `Σ|v·π_i|` over the entries is `|a|ᵀ|π|`. -/
theorem vec_abs_dot (L : List (m × ℝ)) (hL : (L.map Prod.fst).Nodup) (v : m → ℝ) :
    (L.map fun q => |q.2 * v q.1|).sum = ∑ i, |vec L i| * |v i| := by
  induction L with
  | nil => simp [vec]
  | cons q L ih =>
    simp only [List.map_cons, List.nodup_cons] at hL
    have h0 := vec_notin L q.1 hL.1
    rw [List.map_cons, List.sum_cons, ih hL.2, ← Finset.add_sum_erase _ _ (Finset.mem_univ q.1),
      ← Finset.add_sum_erase _ (fun i => |vec (q :: L) i| * |v i|) (Finset.mem_univ q.1)]
    have h1 : ∑ i ∈ Finset.univ.erase q.1, |vec (q :: L) i| * |v i| =
        ∑ i ∈ Finset.univ.erase q.1, |vec L i| * |v i| := by
      refine Finset.sum_congr rfl fun i hi => ?_
      simp [vec, Pi.single_eq_of_ne (Finset.ne_of_mem_erase hi)]
    rw [h1]
    simp [vec, h0, abs_mul]

omit [DecidableEq m] in
theorem abs_dot_vn (a v : m → ℝ) : ∑ i, |a i| * |v i| ≤ vn a * vn v := by
  have h := (le_abs_self _).trans (abs_dot_le (fun i => |a i|) (fun i => |v i|))
  have e : ∀ w : m → ℝ, vn (fun i => |w i|) = vn w := fun w => by
    simp [vn, dotProduct, abs_mul_abs_self]
  rwa [e, e] at h

theorem sum_neg_map (L : List (m × ℝ)) (v : m → ℝ) :
    (L.map fun q => -(q.2 * v q.1)).sum = -(vec L ⬝ᵥ v) := by
  rw [vec_dot]
  induction L with
  | nil => simp
  | cons q L ih => simp only [List.map_cons, List.sum_cons, ih]; ring

/-! ### The computed multiplier and its rounding error -/

section Fp

variable (M : FPModelR)

/-- `d̂ = g; d̂ −= fl(v·π̂_i)` over the stored entries of the column, in the stored order. -/
noncomputable def dHat (g : ℝ) (L : List (m × ℝ)) (πh : m → ℝ) : ℝ :=
  M.rowGHat g (L.map fun q => (-q.2, πh q.1))

/-- One step of that loop: adding the rounded product of `−v` is subtracting that of `v`. -/
theorem dHat_step (s v p : ℝ) : M.fl (s + M.fl (-v * p)) = M.fl (s - M.fl (v * p)) := by
  rw [neg_mul, M.fl_neg, sub_eq_add_neg]

/-- **Rounding of one multiplier**: `r` products and `r` subtractions give `γ_{r+1}` on
`|g| + Σ|v π̂_i|`, and the products `r·η` for underflow. Any count `R ≥ r` may be used. -/
theorem dHat_err_raw (g : ℝ) (hg : M.rep g) (L : List (m × ℝ)) (πh : m → ℝ) {R : ℕ}
    (hr : L.length ≤ R) (hR : R + 1 ≤ 2 ^ 26) :
    |dHat M g L πh - (g - vec L ⬝ᵥ πh)| ≤
      M.gammaUp (R + 1) * (|g| + (L.map fun q => |q.2 * πh q.1|).sum) + R * M.η := by
  let L' := (g, g, (0 : ℝ)) ::
    L.map fun q => (-q.2 * πh q.1, M.fl (-q.2 * πh q.1), M.η / 2)
  have hL' : ∀ t ∈ L', M.AbsTerm t := by
    intro t ht
    rcases List.mem_cons.mp ht with rfl | ht
    · exact ⟨hg, by simpa using mul_nonneg M.u_pos.le (abs_nonneg g), le_rfl⟩
    · obtain ⟨p, -, rfl⟩ := List.mem_map.mp ht
      exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have h := M.flSum_abs L' hL'
  have e1 : M.flSumFrom 0 (L'.map fun t => t.2.1) = dHat M g L πh := by
    simp [L', dHat, FPModelR.rowGHat, List.map_map, Function.comp_def]
  have e2 : (L'.map fun t => t.1).sum = g - vec L ⬝ᵥ πh := by
    simp only [L', List.map_cons, List.map_map, List.sum_cons, Function.comp_def, neg_mul]
    rw [sum_neg_map]; ring
  have e3 : (L'.map fun t => |t.1|).sum = |g| + (L.map fun q => |q.2 * πh q.1|).sum := by
    simp [L', List.map_map, Function.comp_def]
  have e4 : (L'.map fun t => t.2.2).sum = L.length * (M.η / 2) := by
    simp only [L', List.map_cons, List.map_map, List.sum_cons, Function.comp_def]
    rw [FPModelR.list_sum_map_const]; ring
  have hlen : L'.length = L.length + 1 := by simp [L']
  rw [e1, e2, e3, e4, hlen] at h
  have hθ : M.θ (L.length + 1) ≤ M.gammaUp (R + 1) :=
    (M.θ_mono (Nat.succ_le_succ hr)).trans
      ((M.θ_le_gam (M.nat_mul_u_lt_one hR)).trans (M.gammaUp_bounds hR).1)
  have hθ1 : M.θ (L.length + 1) ≤ 1 :=
    hθ.trans ((M.gammaUp_bounds hR).2.trans (by norm_num))
  have hS : 0 ≤ (L.map fun q => |q.2 * πh q.1|).sum := List.sum_nonneg (by
    simp only [List.mem_map]; rintro _ ⟨q, -, rfl⟩; exact abs_nonneg _)
  have hrR : (L.length : ℝ) * M.η ≤ R * M.η :=
    mul_le_mul_of_nonneg_right (Nat.cast_le.mpr hr) M.η_pos.le
  have h0 : 0 ≤ (L.length : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg _) M.η_pos.le
  nlinarith [mul_le_mul_of_nonneg_right hθ (add_nonneg (abs_nonneg g) hS),
    M.θ_nonneg (L.length + 1)]

/-- The same as an executable bound (`epsG` of `DescentFp`): `P` is any upper reading of
`Σ|v π̂_i|`. -/
theorem dHat_err (g : ℝ) (hg : M.rep g) (L : List (m × ℝ)) (πh : m → ℝ)
    (hr : L.length + 1 ≤ 2 ^ 26) {P : ℝ} (hP : (L.map fun q => |q.2 * πh q.1|).sum ≤ P) :
    |dHat M g L πh - (g - vec L ⬝ᵥ πh)| ≤ M.epsG g L.length P := by
  have h := M.rowGHat_err g hg (L.map fun q => (-q.2, πh q.1)) (by simpa using hr) (a := P)
    (by simpa [List.map_map, Function.comp_def] using hP)
  simpa [dHat, List.map_map, Function.comp_def, sum_neg_map, ← sub_eq_add_neg] using h

/-- **The same with the bound `E_dot`** (`eDot` of `FpKernels`): `P` is any upper reading of
`|g| + Σ|v π̂_i|`, and the count is that of the products and of `g`, as the loop has them. It rests
on `dHat_err_raw`, whose absolute part `R·η` is at most the `(R + 1)·η` of `eDot`. `eDot_ge` is not
used: it bounds an expression that can be smaller than the bound of `dHat_err_raw`. -/
theorem dHat_err_eDot (g : ℝ) (hg : M.rep g) (L : List (m × ℝ)) (πh : m → ℝ) {R : ℕ}
    (hr : L.length ≤ R) (hR : R + 1 ≤ 2 ^ 26) {P : ℝ}
    (hP : |g| + (L.map fun q => |q.2 * πh q.1|).sum ≤ P) :
    |dHat M g L πh - (g - vec L ⬝ᵥ πh)| ≤ M.eDot (R + 1) P := by
  have h := dHat_err_raw M g hg L πh hr hR
  have hΓ : 0 ≤ M.gammaUp (R + 1) :=
    (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le).trans
      ((M.gam_ge_mul (M.nat_mul_u_lt_one hR)).trans (M.gammaUp_bounds hR).1)
  have h1 := mul_le_mul_of_nonneg_left hP hΓ
  have h2 := M.mulUp_ge (M.gammaUp (R + 1)) P
  have h3 := M.addUp_ge (M.mulUp (M.gammaUp (R + 1)) P) (M.fl ((R + 1 : ℕ) * M.η))
  rw [M.fl_nat_eta (lt_of_le_of_lt hR (by norm_num))] at h3
  push_cast at h3
  simp only [FPModel.eDot]
  rw [M.fl_nat_eta (lt_of_le_of_lt hR (by norm_num))]
  push_cast
  linarith [M.η_pos]

omit [Fintype m] [DecidableEq m] in
/-- The upper reading `P` of `dHat_err_eDot` by the loop
`e = |g|; e = add_up(e, mul_up(|v|, |π̂_i|))` over the stored entries. -/
theorem absSum_ge (g : ℝ) (L : List (m × ℝ)) (πh : m → ℝ) :
    |g| + (L.map fun q => |q.2 * πh q.1|).sum ≤
      (L.map fun q => M.mulUp |q.2| |πh q.1|).foldl M.addUp |g| := by
  refine le_trans (add_le_add le_rfl ?_) (M.sumUp_foldl_ge _ _)
  refine List.sum_le_sum fun q _ => ?_
  rw [abs_mul]
  exact M.mulUp_ge _ _

omit [Fintype m] [DecidableEq m] in
/-- The computed multiplier is a representable number. -/
theorem dHat_rep (g : ℝ) (L : List (m × ℝ)) (πh : m → ℝ) : M.rep (dHat M g L πh) := by
  have h : ∀ (K : List ℝ) (s : ℝ), M.rep s → M.rep (M.flSumFrom s K) := by
    intro K
    induction K with
    | nil => intro s hs; exact hs
    | cons x K ih => intro s _; exact ih _ (M.fl_rep _)
  exact h _ _ M.rep_zero

/-! ### The residual of the solve -/

/-- An upper reading of `‖v‖₂` from stored entries (`nrm2_hi`). -/
noncomputable def nrmHi {N : ℕ} (v : Fin N → ℝ) : ℝ :=
  M.nrm2Hi (M.sumSquares (List.ofFn v)) (List.ofFn v).length

theorem nrmHi_ge {N : ℕ} (v : Fin N → ℝ) (hv : ∀ i, M.rep (v i)) (hN : N ≤ 2 ^ 26) :
    vn v ≤ nrmHi M v := by
  have h := (M.nrm2_sound (List.ofFn v) (by
    intro x hx; obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hx; exact hv i) (by simpa using hN)).2
  have e : ((List.ofFn v).map fun x => x * x).sum = v ⬝ᵥ v := by
    simp [List.map_ofFn, List.sum_ofFn, dotProduct, Function.comp_def]
  rw [e] at h
  exact h

omit [DecidableEq m] in
theorem vn_mono {v w : m → ℝ} (h : ∀ i, |v i| ≤ w i) : vn v ≤ vn w := by
  refine Real.sqrt_le_sqrt (Finset.sum_le_sum fun i _ => ?_)
  rw [← abs_mul_abs_self (v i)]
  exact mul_self_le_mul_self (abs_nonneg _) (h i)

/-- **The residual of a computed solution of a linear system**, with an exact right side of stored
numbers: `‖Ax − g‖ ≤ a +up b`, where `a` bounds the norm of the residual computed by the loop of
`dHat` (its sign is opposite) and `b` the norm of its error bounds `E_dot`. `rows i` is the list of
the stored entries of row `i` of `A`. For a system with `B` they are the rows of `B`, for one with
`Bᵀ` its columns; so these are the residual hypotheses of an exchange (`Refresh.Step.exchange`).
`absSum_ge` gives `P`. The readings `a`, `b` are hypotheses. -/
theorem residual_ge (A : Matrix m m ℝ) (rows : m → List (m × ℝ)) (hrows : ∀ i, vec (rows i) = A i)
    (hlen : ∀ i, (rows i).length + 1 ≤ 2 ^ 26) (g x P : m → ℝ) (hg : ∀ i, M.rep (g i))
    (hP : ∀ i, |g i| + ((rows i).map fun q => |q.2 * x q.1|).sum ≤ P i) {a b : ℝ}
    (ha : vn (fun i => dHat M (g i) (rows i) x) ≤ a)
    (hb : vn (fun i => M.eDot ((rows i).length + 1) (P i)) ≤ b) :
    vn (A *ᵥ x - g) ≤ M.addUp a b := by
  set ρh := fun i => dHat M (g i) (rows i) x
  have hsplit : A *ᵥ x - g = -ρh + (ρh - (g - A *ᵥ x)) := by abel
  have h1 : vn (ρh - (g - A *ᵥ x)) ≤ vn fun i => M.eDot ((rows i).length + 1) (P i) := by
    refine vn_mono fun i => ?_
    have h := dHat_err_eDot M (g i) (hg i) (rows i) x le_rfl (hlen i) (hP i)
    rw [hrows] at h
    exact h
  have t := vn_add_le (-ρh) (ρh - (g - A *ᵥ x))
  rw [vn_neg] at t
  rw [hsplit]
  linarith [M.addUp_ge a b]

/-- **The residual of a computed solution as a program forms it**: `residual_ge` with the loop of
`absSum_ge` for each `P i` and with the computed norms `nrm2_hi` of the two vectors, so no reading
is left as a hypothesis. The order is at most `2²⁶`, every row has fewer than `2²⁶` stored entries,
and the right side `g` consists of stored numbers. -/
theorem residual_prog {k : ℕ} (hk : k ≤ 2 ^ 26) (A : Matrix (Fin k) (Fin k) ℝ)
    (rows : Fin k → List (Fin k × ℝ)) (hrows : ∀ i, vec (rows i) = A i)
    (hlen : ∀ i, (rows i).length + 1 ≤ 2 ^ 26) (g x : Fin k → ℝ) (hg : ∀ i, M.rep (g i)) :
    vn (A *ᵥ x - g) ≤ M.addUp
      (M.nrm2Hi (M.sumSquares (List.ofFn fun i => dHat M (g i) (rows i) x)) k)
      (M.nrm2Hi (M.sumSquares (List.ofFn fun i => M.eDot ((rows i).length + 1)
        (((rows i).map fun q => M.mulUp |q.2| |x q.1|).foldl M.addUp |g i|))) k) :=
  residual_ge M A rows hrows hlen g x _ hg (fun i => absSum_ge M (g i) (rows i) x)
    (M.nrm2HiV_any hk _) (M.nrm2HiV_any hk _)

/-- `‖ρ‖^hi`: the norm of the computed residual, of its rounding bounds `E`, and of the bounds `eB`
of the stored gradient on the basis, each rounded up and added upward. -/
noncomputable def rhoHi {N : ℕ} (ρh E eB : Fin N → ℝ) : ℝ :=
  M.addUp (M.addUp (nrmHi M ρh) (nrmHi M E)) (nrmHi M eB)

/-- `rhoHi` bounds the residual of `π̂` against the **exact** gradient `gB`. `cB k` is the list of
the stored entries of the basic column `k`; the residual is computed by the loop of `dHat` (its
sign is opposite), with an upper reading `P k` of `Σ|v π̂_i|`. `heBr`, `hEr`: the bounds are stored
numbers (the abstract model does not say that `succ` returns one). -/
theorem rhoHi_ge {N : ℕ} (hN : N + 1 ≤ 2 ^ 26) (B : Matrix (Fin N) (Fin N) ℝ)
    (cB : Fin N → List (Fin N × ℝ)) (hcB : ∀ k, vec (cB k) = fun i => B i k)
    (hlen : ∀ k, (cB k).length + 1 ≤ 2 ^ 26) (gB gBh πh P eB : Fin N → ℝ)
    (hg : ∀ k, M.rep (gBh k)) (hP : ∀ k, ((cB k).map fun q => |q.2 * πh q.1|).sum ≤ P k)
    (heB : ∀ k, |gBh k - gB k| ≤ eB k) (heBr : ∀ k, M.rep (eB k))
    (hEr : ∀ k, M.rep (M.epsG (gBh k) (cB k).length (P k))) :
    vn (Bᵀ *ᵥ πh - gB) ≤ rhoHi M (fun k => dHat M (gBh k) (cB k) πh)
      (fun k => M.epsG (gBh k) (cB k).length (P k)) eB := by
  have hN' : N ≤ 2 ^ 26 := by omega
  set ρh := fun k => dHat M (gBh k) (cB k) πh
  set E := fun k => M.epsG (gBh k) (cB k).length (P k)
  have hsplit : Bᵀ *ᵥ πh - gB = (-ρh + (ρh - (gBh - Bᵀ *ᵥ πh))) + (gBh - gB) := by abel
  have h1 : vn (ρh - (gBh - Bᵀ *ᵥ πh)) ≤ vn E := by
    refine vn_mono fun k => ?_
    have h := dHat_err M (gBh k) (hg k) (cB k) πh (hlen k) (hP k)
    have e : (Bᵀ *ᵥ πh) k = vec (cB k) ⬝ᵥ πh := by rw [hcB]; rfl
    simp only [Pi.sub_apply, e]
    exact h
  have h2 : vn (gBh - gB) ≤ vn eB := vn_mono heB
  have t1 := vn_add_le (-ρh + (ρh - (gBh - Bᵀ *ᵥ πh))) (gBh - gB)
  have t2 := vn_add_le (-ρh) (ρh - (gBh - Bᵀ *ᵥ πh))
  rw [vn_neg] at t2
  have n1 := nrmHi_ge M ρh (fun k => dHat_rep M _ _ _) hN'
  have n2 := nrmHi_ge M E hEr hN'
  have n3 := nrmHi_ge M eB heBr hN'
  have a1 := M.addUp_ge (nrmHi M ρh) (nrmHi M E)
  have a2 := M.addUp_ge (M.addUp (nrmHi M ρh) (nrmHi M E)) (nrmHi M eB)
  rw [hsplit]
  simp only [rhoHi]
  linarith

/-! ### The bound -/

/-- `e = (ν ×up (ρ /up σ)) +up ((Γ(r+1) ×up (|g| +up P)) +up r·η) +up e_g`, for a column with `r`
stored entries. -/
noncomputable def eBound (ν ρhi σ g : ℝ) (r : ℕ) (P eg : ℝ) : ℝ :=
  M.addUp (M.addUp (M.mulUp ν (M.divUp ρhi σ)) (M.epsG g r P)) eg

/-- The defect term, rounded up. -/
theorem defect_up {N : ℕ} (B : Matrix (Fin N) (Fin N) ℝ) (hB : IsUnit B.det)
    (gB πh a : Fin N → ℝ) {σ ν ρhi : ℝ} (hσ : 0 < σ) (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v))
    (hν : vn a ≤ ν) (hρ : vn (Bᵀ *ᵥ πh - gB) ≤ ρhi) :
    |a ⬝ᵥ (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB))| ≤ ν * M.divUp ρhi σ := by
  have h1 : vn (B⁻¹ᵀ *ᵥ (Bᵀ *ᵥ πh - gB)) ≤ M.divUp ρhi σ :=
    ((vn_inv_transpose_le hB hσ hlb _).trans (div_le_div_of_nonneg_right hρ hσ.le)).trans
      (M.divUp_ge _ _)
  exact (abs_dot_le _ _).trans
    (mul_le_mul hν h1 (vn_nonneg _) ((vn_nonneg a).trans hν))

/-- **The error bound of a computed multiplier.** The computed `d̂` differs from the exact
multiplier `g_j − aᵀB⁻ᵀg_B` of the stored `B` and the exact gradient by at most `eBound`. The
hypotheses ask for a `σ` not above the smallest singular value of `B`, and for upper readings of the
norm of the column, of the residual, of `Σ|v π̂_i|` and of the error of `g_j`. -/
theorem mult_err {N : ℕ} (B : Matrix (Fin N) (Fin N) ℝ) (hB : IsUnit B.det)
    (gB πh : Fin N → ℝ) (gj gjh : ℝ) (hg : M.rep gjh) (L : List (Fin N × ℝ))
    (hr : L.length + 1 ≤ 2 ^ 26) {σ ν ρhi P eg : ℝ} (hσ : 0 < σ)
    (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) (hν : vn (vec L) ≤ ν)
    (hρ : vn (Bᵀ *ᵥ πh - gB) ≤ ρhi) (hP : (L.map fun q => |q.2 * πh q.1|).sum ≤ P)
    (heg : |gjh - gj| ≤ eg) :
    |dHat M gjh L πh - mult B gB gj (vec L)| ≤ eBound M ν ρhi σ gjh L.length P eg := by
  have h1 := abs_le.mp (dHat_err M gjh hg L πh hr hP)
  have h2 := abs_le.mp (defect_up M B hB gB πh (vec L) hσ hlb hν hρ)
  have h3 := mult_defect B hB gB πh (vec L) gj
  have h4 := abs_le.mp heg
  have o1 := M.mulUp_ge ν (M.divUp ρhi σ)
  have o2 := M.addUp_ge (M.mulUp ν (M.divUp ρhi σ)) (M.epsG gjh L.length P)
  have o3 := M.addUp_ge (M.addUp (M.mulUp ν (M.divUp ρhi σ)) (M.epsG gjh L.length P)) eg
  simp only [eBound]
  rw [abs_le]
  constructor <;> linarith [h1.1, h1.2, h2.1, h2.2, h4.1, h4.2]

/-- The part of the cheaper bound that is the same for all columns:
`c = (ρ /up σ) +up (Γ(R+1) ×up π_hi)`, `R` at least the length of every priced column. -/
noncomputable def cPass (ρhi σ πhi : ℝ) (R : ℕ) : ℝ :=
  M.addUp (M.divUp ρhi σ) (M.mulUp (M.gammaUp (R + 1)) πhi)

/-- `e' = ((ν ×up c) +up ((Γ(R+1) ×up |g|) +up R·η)) +up e_g`: no second sum per column. -/
noncomputable def eCheap (ν c g : ℝ) (R : ℕ) (eg : ℝ) : ℝ :=
  M.addUp (M.addUp (M.mulUp ν c)
    (M.addUp (M.mulUp (M.gammaUp (R + 1)) |g|) (M.fl (R * M.η)))) eg

/-- **The cheaper bound.** `Σ|v π̂_i| ≤ ‖a‖₂‖π̂‖₂` replaces the second sum; `ν` can be computed once
per matrix, `cPass` once per solve. No row may be stored twice in the column. -/
theorem mult_err_cheap {N : ℕ} (B : Matrix (Fin N) (Fin N) ℝ) (hB : IsUnit B.det)
    (gB πh : Fin N → ℝ) (gj gjh : ℝ) (hg : M.rep gjh) (L : List (Fin N × ℝ))
    (hL : (L.map Prod.fst).Nodup) {R : ℕ} (hr : L.length ≤ R) (hR : R + 1 ≤ 2 ^ 26)
    {σ ν ρhi πhi eg : ℝ} (hσ : 0 < σ) (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) (hν : vn (vec L) ≤ ν)
    (hρ : vn (Bᵀ *ᵥ πh - gB) ≤ ρhi) (hπ : vn πh ≤ πhi) (heg : |gjh - gj| ≤ eg) :
    |dHat M gjh L πh - mult B gB gj (vec L)| ≤ eCheap M ν (cPass M ρhi σ πhi R) gjh R eg := by
  have h1 := abs_le.mp (dHat_err_raw M gjh hg L πh hr hR)
  have h2 := abs_le.mp (defect_up M B hB gB πh (vec L) hσ hlb hν hρ)
  have h3 := mult_defect B hB gB πh (vec L) gj
  have h4 := abs_le.mp heg
  have hν0 : 0 ≤ ν := (vn_nonneg _).trans hν
  have hΓ : 0 ≤ M.gammaUp (R + 1) :=
    (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le).trans
      ((M.gam_ge_mul (M.nat_mul_u_lt_one hR)).trans (M.gammaUp_bounds hR).1)
  have hS : (L.map fun q => |q.2 * πh q.1|).sum ≤ ν * πhi := by
    rw [vec_abs_dot L hL]
    exact (abs_dot_vn _ _).trans (mul_le_mul hν hπ (vn_nonneg _) hν0)
  have hS' := mul_le_mul_of_nonneg_left hS hΓ
  have o1 := M.mulUp_ge (M.gammaUp (R + 1)) πhi
  have o2 := M.addUp_ge (M.divUp ρhi σ) (M.mulUp (M.gammaUp (R + 1)) πhi)
  have o3 : ν * (M.divUp ρhi σ + M.gammaUp (R + 1) * πhi) ≤ ν * cPass M ρhi σ πhi R :=
    mul_le_mul_of_nonneg_left (by simp only [cPass]; linarith) hν0
  have o4 := M.mulUp_ge ν (cPass M ρhi σ πhi R)
  have o5 := M.mulUp_ge (M.gammaUp (R + 1)) |gjh|
  have hη : M.fl (R * M.η) = R * M.η :=
    M.fl_nat_eta (lt_of_lt_of_le (Nat.lt_of_succ_le hR) (by norm_num))
  have o6 := M.addUp_ge (M.mulUp (M.gammaUp (R + 1)) |gjh|) (M.fl (R * M.η))
  have o7 := M.addUp_ge (M.mulUp ν (cPass M ρhi σ πhi R))
    (M.addUp (M.mulUp (M.gammaUp (R + 1)) |gjh|) (M.fl (R * M.η)))
  have o8 := M.addUp_ge (M.addUp (M.mulUp ν (cPass M ρhi σ πhi R))
    (M.addUp (M.mulUp (M.gammaUp (R + 1)) |gjh|) (M.fl (R * M.η)))) eg
  have hB' : |dHat M gjh L πh - mult B gB gj (vec L)| ≤
      ν * M.divUp ρhi σ + (M.gammaUp (R + 1) * (|gjh| + ν * πhi) + R * M.η) + eg := by
    rw [abs_le]
    constructor <;> nlinarith [h1.1, h1.2, h2.1, h2.2, h4.1, h4.2]
  refine hB'.trans ?_
  simp only [eCheap]
  nlinarith

end Fp

/-! ### What the bound says about signs -/

/-- `d̂ < −e` with `|d̂ − d| ≤ e`: the exact multiplier is negative. -/
theorem neg_certified {dh d e : ℝ} (h : |dh - d| ≤ e) (hs : e < -dh) : d < 0 := by
  have := (abs_le.mp h).1; linarith

/-- `d̂ > e` with `|d̂ − d| ≤ e`: the exact multiplier is positive. -/
theorem pos_certified {dh d e : ℝ} (h : |dh - d| ≤ e) (hs : e < dh) : 0 < d := by
  have := (abs_le.mp h).2; linarith

/-- If no exact multiplier lies in `[−2e, 0)`, the certified set is exactly the set of the labels
with a negative multiplier, so that a least label chosen from one is the least label of the
other. The hypothesis is about the exact multipliers of all labels. The computed ones do not show
it in general, and smaller residuals alone do not give it, because `e` also bounds rounding. -/
theorem certified_iff {ι : Type*} (dh d e : ι → ℝ) (h : ∀ j, |dh j - d j| ≤ e j)
    (hgap : ∀ j, d j < 0 → d j < -(2 * e j)) (j : ι) : e j < -dh j ↔ d j < 0 := by
  refine ⟨neg_certified (h j), fun hd => ?_⟩
  have h1 := (abs_le.mp (h j)).2
  have h2 := hgap j hd
  linarith

/-! ### Rows and scaling -/

/-- The slack column of row `i` is `−e_i`. -/
def slack (i : m) : List (m × ℝ) := [(i, -1)]

theorem slack_vn (i : m) : vn (vec (slack i)) = 1 := by
  have : vec (slack i) = -Pi.single i (1 : ℝ) := by simp [vec, slack, Pi.single_neg]
  rw [this, vn_neg, vn_single]

/-- The exact multiplier of the slack of row `i` with gradient 0 is `π_i`. -/
theorem slack_mult (B : Matrix m m ℝ) (gB : m → ℝ) (i : m) :
    mult B gB 0 (vec (slack i)) = (B⁻¹ᵀ *ᵥ gB) i := by
  simp [mult, vec_dot, slack]

omit [Fintype m] [DecidableEq m] in
/-- With gradient 0 the computed one is `π̂_i`, without rounding. -/
theorem slack_dHat (M : FPModelR) (πh : m → ℝ) (i : m) (h : M.rep (πh i)) :
    dHat M 0 (slack i) πh = πh i := by
  simp [dHat, slack, FPModelR.rowGHat, FPModel.flSumFrom, M.fl_zero, M.fl_exact _ h]

/-- So its error is the defect alone: `ρ_hi /up σ`. -/
theorem slack_err (M : FPModelR) {N : ℕ} (B : Matrix (Fin N) (Fin N) ℝ) (hB : IsUnit B.det)
    (gB πh : Fin N → ℝ) (i : Fin N) (h : M.rep (πh i)) {σ ρhi : ℝ} (hσ : 0 < σ)
    (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) (hρ : vn (Bᵀ *ᵥ πh - gB) ≤ ρhi) :
    |dHat M 0 (slack i) πh - mult B gB 0 (vec (slack i))| ≤ M.divUp ρhi σ := by
  have h1 := defect_up M B hB gB πh (vec (slack i)) hσ hlb (slack_vn i).le hρ
  have h2 := mult_defect B hB gB πh (vec (slack i)) 0
  have h3 : (0 : ℝ) - vec (slack i) ⬝ᵥ πh = πh i := by simp [vec_dot, slack]
  rw [slack_dHat M πh i h, ← h3, h2, abs_neg]
  linarith

/-- **Scaling.** Rows multiplied by `s` and the basic column `k` by `c k` (`1` for a structural
column, `1/s_i` for the slack column of row `i`, which stays `−e_i`), the column `a` by `t`: the
exact multiplier is multiplied by `t`. The gradient entries are multiplied with their columns: a
cost 1 on the slack of the scaled row `i` is a cost `s_i` on the slack of the unscaled one. -/
theorem mult_scaled (B : Matrix m m ℝ) (hB : IsUnit B.det) (gB a s c : m → ℝ) (gj t : ℝ)
    (hs : ∀ i, s i ≠ 0) (hc : ∀ i, c i ≠ 0) :
    mult (diagonal s * B * diagonal c) (fun k => c k * gB k) (t * gj) (fun i => t * (s i * a i)) =
      t * mult B gB gj a := by
  have hds : IsUnit (diagonal s).det := by
    rw [det_diagonal]; exact (Finset.prod_ne_zero_iff.mpr fun i _ => hs i).isUnit
  have hdc : IsUnit (diagonal c).det := by
    rw [det_diagonal]; exact (Finset.prod_ne_zero_iff.mpr fun i _ => hc i).isUnit
  have hdet : IsUnit (diagonal s * B * diagonal c).det := by
    rw [det_mul, det_mul]; exact (hds.mul hB).mul hdc
  set π := B⁻¹ᵀ *ᵥ gB with hπ
  have hsolve : Bᵀ *ᵥ π = gB := by
    rw [hπ, mulVec_mulVec, ← transpose_mul, nonsing_inv_mul _ hB, transpose_one, one_mulVec]
  have key : (diagonal s * B * diagonal c)⁻¹ᵀ *ᵥ (fun k => c k * gB k) = fun i => π i / s i := by
    have h := sub_solve _ hdet (fun k => c k * gB k) (fun i => π i / s i)
    have hz : (diagonal s * B * diagonal c)ᵀ *ᵥ (fun i => π i / s i) = fun k => c k * gB k := by
      have h1 : diagonal s *ᵥ (fun i => π i / s i) = π := by
        ext i; rw [mulVec_diagonal]; field_simp [hs i]
      rw [transpose_mul, transpose_mul, diagonal_transpose, diagonal_transpose, ← mulVec_mulVec,
        ← mulVec_mulVec, h1, hsolve]
      ext k; rw [mulVec_diagonal]
    rw [hz, sub_self, mulVec_zero] at h
    exact (sub_eq_zero.mp h).symm
  have hd : (fun i => t * (s i * a i)) ⬝ᵥ (fun i => π i / s i) = t * (a ⬝ᵥ π) := by
    simp only [dotProduct, Finset.mul_sum]
    refine Finset.sum_congr rfl fun i _ => ?_
    field_simp [hs i]
  rw [mult, key, hd, mult, ← hπ]
  ring

/-! ### The lower bound of the singular value is needed -/

/-- **LOGICAL COUNTERMODEL** (for the hypothesis on `σ`). `B = [½ −½; 0 ½]`, whose smallest singular
value is about 0.309, and `σ = ½/√2 ≈ 0.354`, the value that the smallest pivot `½` gives after
division by `√m`. The residual of `π̂` is below `10⁻⁹`, the bound with this `σ` is below the
wrong-signed amount of `g_j − aᵀπ̂` (no rounding), and the exact multiplier is **positive**. That a
solve returns this `π̂` is not claimed. -/
theorem sigma_needed :
    let B : Matrix (Fin 2) (Fin 2) ℝ := !![1 / 2, -1 / 2; 0, 1 / 2]
    let gB : Fin 2 → ℝ := ![0, 1]
    let a : Fin 2 → ℝ := ![1 / 4, 1 / 2 - (1 / 2) ^ 36]
    let πh : Fin 2 → ℝ := ![6 * (1 / 2) ^ 33, 2 + 10 * (1 / 2) ^ 33]
    let σ : ℝ := 1 / 2 / √2
    IsUnit B.det ∧ (∀ i, |(Bᵀ *ᵥ πh - gB) i| ≤ 1 / 10 ^ 9) ∧
      vn a * (vn (Bᵀ *ᵥ πh - gB) / σ) < -(1 - a ⬝ᵥ πh) ∧ 0 < mult B gB 1 a ∧
      ¬ ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  intro B gB a πh σ
  have hB : IsUnit B.det := by simp [B, det_fin_two]
  have hρ : Bᵀ *ᵥ πh - gB = ![3 * (1 / 2) ^ 33, 2 * (1 / 2) ^ 33] := by
    ext i; fin_cases i <;> simp [B, πh, gB] <;> norm_num
  have hπ : B⁻¹ᵀ *ᵥ gB = ![0, 2] := by
    have h := sub_solve B hB gB ![0, 2]
    have hz : Bᵀ *ᵥ ![0, 2] - gB = 0 := by
      ext i; fin_cases i <;> simp [B, gB]
    rw [hz, mulVec_zero] at h
    exact (sub_eq_zero.mp h).symm
  have hm : 0 < mult B gB 1 a := by
    rw [mult, hπ]; simp [a, dotProduct, Fin.sum_univ_two]; norm_num
  have hs2 : (0 : ℝ) < √2 := Real.sqrt_pos.mpr (by norm_num)
  have hσ : 0 < σ := by positivity
  have hlt : vn a * (vn (Bᵀ *ᵥ πh - gB) / σ) < -(1 - a ⬝ᵥ πh) := by
    have e : vn a * (vn (Bᵀ *ᵥ πh - gB) / σ) = 2 * (vn a * vn (Bᵀ *ᵥ πh - gB) * √2) := by
      simp only [σ]; field_simp
    have hR : 0 < -(1 - a ⬝ᵥ πh) := by
      simp [a, πh, dotProduct, Fin.sum_univ_two]; norm_num
    rw [e]
    refine lt_of_pow_lt_pow_left₀ 2 hR.le ?_
    rw [mul_pow, mul_pow, mul_pow, vn_sq, vn_sq, Real.sq_sqrt (by norm_num), hρ]
    simp [a, πh, dotProduct, Fin.sum_univ_two]
    norm_num
  refine ⟨hB, ?_, hlt, hm, fun hall => ?_⟩
  · intro i; rw [hρ]; fin_cases i <;> simp <;> norm_num [abs_of_pos]
  · have h := mult_err_exact B hB gB gB πh a 1 1 hσ hall
    have h0 : vn (0 : Fin 2 → ℝ) = 0 := vn_eq_zero.mpr rfl
    simp only [sub_self, h0, add_zero, abs_zero] at h
    exact absurd (neg_certified h hlt) (not_lt.mpr hm.le)

/-- One operation rounded up at most doubles a non-negative number, up to `2η`. -/
theorem up_le (M : FPModelR) {x : ℝ} (hx : 0 ≤ x) : M.succ (M.fl x) ≤ 2 * x + 2 * M.η := by
  have h1 := M.succ_le _ (M.fl_rep x) (M.fl_nonneg_of_nonneg x hx)
  have h2 := (abs_le.mp (M.fl_err x)).2
  have hu : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hu0 := M.u_pos
  have hη := M.η_pos
  rw [abs_of_nonneg hx] at h2
  have h3 : M.fl x ≤ 17 / 16 * x + M.η / 2 := by nlinarith
  have h4 : M.fl x * (1 + 2 * M.u) ≤ (17 / 16 * x + M.η / 2) * (9 / 8) :=
    mul_le_mul h3 (by linarith) (by linarith) (by positivity)
  linarith

/-- **The hypotheses of `mult_err` hold together, and its conclusion decides a sign**, in every
model. One row, `B = [1]`, `g_B = 1`, `a = 1`, `g_j = 0`. Degenerate: the residual is 0 and no
operation of `d̂` rounds. Not exercised by any instance here: a nonzero residual, an error of the
gradient, more than one row or entry, a rounded product, underflow, the hypotheses of `rhoHi_ge` and
of `mult_err_cheap`, and a positive multiplier (`pos_certified`). -/
theorem certified_example (M : FPModelR) :
    eBound M 1 0 1 0 1 1 0 < -dHat M 0 [((0 : Fin 1), (1 : ℝ))] 1 ∧
      mult (1 : Matrix (Fin 1) (Fin 1) ℝ) 1 0 (vec [(0, 1)]) < 0 := by
  have hη1 : M.η ≤ 1 / 1024 :=
    M.η_le_u.trans ((M.u_le_pow (j := 10) (by norm_num)).trans (by norm_num))
  have hΓ : M.gammaUp (1 + 1) ≤ 1 / 1024 :=
    (M.gammaUp_bounds (k := 1 + 1) (by norm_num)).2.trans (by norm_num)
  have hΓ0 : 0 ≤ M.gammaUp (1 + 1) := (mul_nonneg (Nat.cast_nonneg _) M.u_pos.le).trans
    ((M.gam_ge_mul (M.nat_mul_u_lt_one (by norm_num))).trans
      (M.gammaUp_bounds (k := 1 + 1) (by norm_num)).1)
  have hη := M.η_pos
  have hneg : M.fl (-1) = -1 := M.fl_exact _ (M.rep_neg 1 M.rep_one)
  have h1 : dHat M 0 [((0 : Fin 1), (1 : ℝ))] 1 = -1 := by
    simp [dHat, FPModelR.rowGHat, FPModel.flSumFrom, M.fl_zero, hneg]
  have hup : ∀ {x c : ℝ}, 0 ≤ x → 2 * x + 2 * M.η ≤ c → M.succ (M.fl x) ≤ c :=
    fun hx h => (up_le M hx).trans h
  have a1 : 0 ≤ M.divUp 0 1 := by have := M.divUp_ge 0 1; linarith
  have b1 : M.divUp 0 1 ≤ 2 * M.η := hup (by norm_num) (by norm_num)
  have a2 : 0 ≤ M.mulUp 1 (M.divUp 0 1) := by have := M.mulUp_ge 1 (M.divUp 0 1); linarith
  have b2 : M.mulUp 1 (M.divUp 0 1) ≤ 6 * M.η := hup (by linarith) (by linarith)
  have a3 : 0 ≤ M.addUp |0| 1 := by
    have := M.addUp_ge |0| 1; rw [abs_zero] at this ⊢; linarith
  have b3 : M.addUp |0| 1 ≤ 3 := hup (by simp) (by simp; linarith)
  have a4 : 0 ≤ M.mulUp (M.gammaUp (1 + 1)) (M.addUp |0| 1) :=
    (mul_nonneg hΓ0 a3).trans (M.mulUp_ge _ _)
  have b4 : M.mulUp (M.gammaUp (1 + 1)) (M.addUp |0| 1) ≤ 6 / 1024 + 2 * M.η := by
    have := mul_le_mul hΓ b3 a3 (by norm_num)
    exact hup (mul_nonneg hΓ0 a3) (by linarith)
  have e5 : M.fl ((1 : ℕ) * M.η) = M.η := by rw [M.fl_nat_eta (by norm_num)]; simp
  have a5 : 0 ≤ M.epsG 0 1 1 := by
    have := M.addUp_ge (M.mulUp (M.gammaUp (1 + 1)) (M.addUp |0| 1)) (M.fl ((1 : ℕ) * M.η))
    rw [e5] at this
    simp only [FPModelR.epsG]; rw [e5]; linarith
  have b5 : M.epsG 0 1 1 ≤ 12 / 1024 + 8 * M.η := by
    simp only [FPModelR.epsG]
    rw [e5]
    exact hup (by linarith) (by linarith)
  have a6 : 0 ≤ M.addUp (M.mulUp 1 (M.divUp 0 1)) (M.epsG 0 1 1) := by
    have := M.addUp_ge (M.mulUp 1 (M.divUp 0 1)) (M.epsG 0 1 1); linarith
  have b6 : M.addUp (M.mulUp 1 (M.divUp 0 1)) (M.epsG 0 1 1) ≤ 24 / 1024 + 30 * M.η :=
    hup (by linarith) (by linarith)
  have b7 : eBound M 1 0 1 0 1 1 0 ≤ 48 / 1024 + 62 * M.η :=
    hup (by linarith) (by linarith)
  have hlt : eBound M 1 0 1 0 1 1 0 < -dHat M 0 [((0 : Fin 1), (1 : ℝ))] 1 := by
    rw [h1]; linarith
  refine ⟨hlt, neg_certified ?_ hlt⟩
  exact mult_err M (1 : Matrix (Fin 1) (Fin 1) ℝ) (by simp) 1 1 0 0 M.rep_zero
    [(0, 1)] (by norm_num) (σ := 1) (ν := 1) (ρhi := 0) (P := 1) (eg := 0) one_pos
    (by simp) (by simp [vec, vn_single]) (by simp [vn]) (by simp) (by simp)

end QpKernelProofs.MultiplierBound
