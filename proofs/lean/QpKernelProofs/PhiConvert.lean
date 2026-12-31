import QpKernelProofs.BandFp
import QpKernelProofs.G16Models

/-!
# From the lower bound of a reading by approximate inverse rows to a bound of `‖B⁻¹‖_F²`

The reading returns `σ` with `σ·‖B⁻¹‖_F ≤ 1`. That is more than `σ ≤ σ_min(B)`, and it is what makes
`(1 /up σ) /up σ` a bound of `‖B⁻¹‖_F²` without the dimension as a factor.

* `frobConvert_sound`, `streamSigmaLoGuarded_frob`, `po_l2a_phi_rows`, `po_l2a_phi`: the conversion,
  the guarded lower bound, and the two together. `po_l2a_phi_ordered` is the form for columns that
  store their entries in any order.
* `RowReading`, `RowReading.sound`: that reading as one predicate, for the refresh rule.
* `sigmaOfPhi_sound`: the way back, a lower bound `σ` from a bound `Φ`, again with `σ·‖B⁻¹‖_F ≤ 1`.
* `frobConvert_needs_frob`: `σ ≤ σ_min(B)` alone is not enough.
* `third_trigger_implied`: a trigger on `σ` that the trigger "`Φ` more than twice its estimate"
  makes superfluous. `one_le_sq_mul_rowPhi` and `half_le_sq_mul_sigmaOfPhi` give its hypothesis on
  `σ²·Φ`, and `trigger_computed` carries its conclusion over to the computed comparison.
* `rowReading_consistent`: a reading exists. A degenerate instance.

As in the other files on the floating-point model, only executions without overflow are covered.
-/

namespace QpKernelProofs

open Matrix

namespace FPModel

variable (M : FPModel)

/-- The conversion of a reading by rows: one divided twice by `σ`, rounded upward each time. -/
noncomputable def rowPhi (σ : ℝ) : ℝ := M.divUp (M.divUp 1 σ) σ

/-- Two outward divisions of one by `σ` bound `‖B⁻¹‖_F²` if `σ·‖B⁻¹‖_F ≤ 1`. -/
theorem frobConvert_sound {n : Type*} [Fintype n] [DecidableEq n] (B : Matrix n n ℝ) {σ : ℝ}
    (hσ : 0 < σ) (h : σ * frob B⁻¹ ≤ 1) :
    frobSq B⁻¹ ≤ M.divUp (M.divUp 1 σ) σ := by
  have h0 := frob_nonneg B⁻¹
  have h1 : frob B⁻¹ ≤ 1 / σ := by rw [le_div_iff₀ hσ]; linarith
  have h2 : frobSq B⁻¹ ≤ 1 / σ / σ := by
    rw [← frob_sq, le_div_iff₀ hσ]
    calc frob B⁻¹ ^ 2 * σ = frob B⁻¹ * (σ * frob B⁻¹) := by ring
      _ ≤ frob B⁻¹ * 1 := mul_le_mul_of_nonneg_left h h0
      _ ≤ 1 / σ := by linarith
  have h3 : 1 / σ / σ ≤ M.divUp 1 σ / σ := div_le_div_of_nonneg_right (M.divUp_ge 1 σ) hσ.le
  linarith [M.divUp_ge (M.divUp 1 σ) σ]

/-- The guarded conversion of the accumulated squares returns `σ` with `σ·‖B⁻¹‖_F ≤ 1`. -/
theorem streamSigmaLoGuarded_frob {n : Type*} [Fintype n] [DecidableEq n]
    (B Xh : Matrix n n ℝ) {ρacc ξacc σ : ℝ} (hρ : frobSq (Xh * B - 1) ≤ ρacc)
    (hξ : frobSq Xh ≤ ξacc) (hs : M.streamSigmaLoGuarded ρacc ξacc = some σ) :
    0 < σ ∧ IsUnit B.det ∧ σ * frob B⁻¹ ≤ 1 := by
  simp only [streamSigmaLoGuarded] at hs
  split_ifs at hs with g1 g2 g3 g4
  obtain rfl := Option.some.inj hs
  have hnum := M.subDn_le 1 (M.sqrtUp ρacc)
  have hden : 0 < M.sqrtUp ξacc := not_le.mp g3
  have hr : frob (Xh * B - 1) ≤ M.sqrtUp ρacc :=
    (Real.sqrt_le_sqrt hρ).trans (M.sqrtUp_ge _)
  have hx : frob Xh ≤ M.sqrtUp ξacc := (Real.sqrt_le_sqrt hξ).trans (M.sqrtUp_ge _)
  have hr1 : 0 < 1 - M.sqrtUp ρacc := by linarith [not_le.mp g2]
  obtain ⟨hB, hinv, -, -⟩ := theoremINV B Xh hr (by linarith)
  refine ⟨not_le.mp g4, hB, ?_⟩
  have h0 := frob_nonneg B⁻¹
  have hq : M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc) ≤
      (1 - M.sqrtUp ρacc) / M.sqrtUp ξacc :=
    (M.divDn_le _ _).trans (div_le_div_of_nonneg_right hnum hden.le)
  have hb : frob B⁻¹ * (1 - M.sqrtUp ρacc) ≤ M.sqrtUp ξacc := by
    rw [le_div_iff₀ hr1] at hinv; linarith
  calc _ ≤ (1 - M.sqrtUp ρacc) / M.sqrtUp ξacc * frob B⁻¹ := mul_le_mul_of_nonneg_right hq h0
    _ = frob B⁻¹ * (1 - M.sqrtUp ρacc) / M.sqrtUp ξacc := by ring
    _ ≤ 1 := by rw [div_le_one hden]; exact hb

/-- The bound of `‖B⁻¹‖_F²` from the reading by rows, for computed residual rows `r̂_j` with any
entrywise error bounds `ê_j`. -/
theorem po_l2a_phi_rows {m : ℕ} (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (rh eh : Fin m → Fin m → ℝ) (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (herr : ∀ j k, |rh j k - (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k| ≤ eh j k)
    (ha : ∀ j, vn (rh j) ≤ aρ j) (hb : ∀ j, vn (eh j) ≤ bρ j) (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    0 < σ ∧ IsUnit B.det ∧ σ * frob B⁻¹ ≤ 1 ∧ frobSq B⁻¹ ≤ M.divUp (M.divUp 1 σ) σ := by
  have hρacc : frobSq (Xh * B - 1) ≤ M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)) := by
    rw [frobSq_rows]
    refine M.sqStream_ge_sum_sq _ (fun j => vn ((Xh * B - 1) j)) (fun j => vn_nonneg _) fun j => ?_
    rw [row_residual_eq]
    exact M.rowReading_ge (herr j) (ha j) (hb j)
  have hξacc : frobSq Xh ≤ M.sqStream (List.ofFn ξr) := by
    rw [frobSq_rows]
    exact M.sqStream_ge_sum_sq ξr (fun j => vn (Xh j)) (fun j => vn_nonneg _) hξ
  obtain ⟨h1, h2, h3⟩ := M.streamSigmaLoGuarded_frob B Xh hρacc hξacc hσ
  exact ⟨h1, h2, h3, M.frobConvert_sound B h1 h3⟩

/-- **The bound of `‖B⁻¹‖_F²` from the reading by approximate inverse rows**, under the hypotheses
of `po_l2a_guarded_concrete`: the products of a column are added in the order of the rows. -/
theorem po_l2a_phi {m : ℕ} (hm : m + 1 ≤ 2 ^ 26) (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (P : Fin m → Fin m → ℝ)
    (hP : ∀ j k, ∑ l, |B l k * Xh j l| + (if k = j then 1 else 0) ≤ P j k)
    (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (ha : ∀ j, vn (fun k => M.rowResidFl B (Xh j) j k) ≤ aρ j)
    (hb : ∀ j, vn (fun k => M.rowResidErr m (P j k) j k) ≤ bρ j)
    (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    0 < σ ∧ IsUnit B.det ∧ σ * frob B⁻¹ ≤ 1 ∧ frobSq B⁻¹ ≤ M.divUp (M.divUp 1 σ) σ :=
  M.po_l2a_phi_rows B Xh _ _ aρ bρ ξr (M.rowResidFl_err hm B Xh P hP) ha hb hξ hσ

/-- The residual entry with the products of column `k` added in the order `π k`, the order in which
the column stores its entries. Entries that are not stored are zero, and to add a zero changes
nothing in the model, so they may stand anywhere in the order. -/
noncomputable def rowResidOrd {m : ℕ} (B : Matrix (Fin m) (Fin m) ℝ)
    (π : Fin m → Equiv.Perm (Fin m)) (z : Fin m → ℝ) (j k : Fin m) : ℝ :=
  M.rowResidFl (B.submatrix (π k) id) (z ∘ π k) j k

/-- The error bound of a residual entry does not depend on the order of its sum. -/
theorem rowResidOrd_err {m : ℕ} (hm : m + 1 ≤ 2 ^ 26) (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (π : Fin m → Equiv.Perm (Fin m)) (P : Fin m → Fin m → ℝ)
    (hP : ∀ j k, ∑ l, |B l k * Xh j l| + (if k = j then 1 else 0) ≤ P j k) (j k : Fin m) :
    |M.rowResidOrd B π (Xh j) j k - (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k| ≤
      M.rowResidErr m (P j k) j k := by
  have h := M.rowResidFl_err hm (B.submatrix (π k) id) (fun i => Xh i ∘ π k) P (fun i c => by
    refine le_of_eq_of_le ?_ (hP i c)
    congr 1
    exact Equiv.sum_comp (π k) fun l => |B l c * Xh i l|) j k
  have e : ((B.submatrix (π k) id)ᵀ *ᵥ (Xh j ∘ π k) - Pi.single j 1 : Fin m → ℝ) k =
      (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k := by
    simp only [Pi.sub_apply, mulVec, dotProduct, transpose_apply, submatrix_apply, id_eq,
      Function.comp]
    rw [Equiv.sum_comp (π k) fun l => B l k * Xh j l]
  rwa [e] at h

/-- `po_l2a_phi` for columns that store their entries in any order. -/
theorem po_l2a_phi_ordered {m : ℕ} (hm : m + 1 ≤ 2 ^ 26) (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (π : Fin m → Equiv.Perm (Fin m)) (P : Fin m → Fin m → ℝ)
    (hP : ∀ j k, ∑ l, |B l k * Xh j l| + (if k = j then 1 else 0) ≤ P j k)
    (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (ha : ∀ j, vn (fun k => M.rowResidOrd B π (Xh j) j k) ≤ aρ j)
    (hb : ∀ j, vn (fun k => M.rowResidErr m (P j k) j k) ≤ bρ j)
    (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    0 < σ ∧ IsUnit B.det ∧ σ * frob B⁻¹ ≤ 1 ∧ frobSq B⁻¹ ≤ M.divUp (M.divUp 1 σ) σ :=
  M.po_l2a_phi_rows B Xh _ _ aρ bρ ξr (M.rowResidOrd_err hm B Xh π P hP) ha hb hξ hσ

/-- **The reading by approximate inverse rows as a predicate**: the rows `Xh j` were read for `B`,
and the guarded conversion returned `σ`. The fields are the hypotheses of `po_l2a_phi_ordered`;
nothing is assumed about the truth of `σ`. -/
inductive RowReading {k : ℕ} (B : Matrix (Fin k) (Fin k) ℝ) (σ : ℝ) : Prop
  | intro (hk : k + 1 ≤ 2 ^ 26) (Xh : Matrix (Fin k) (Fin k) ℝ) (π : Fin k → Equiv.Perm (Fin k))
      (P : Fin k → Fin k → ℝ) (aρ bρ ξr : Fin k → ℝ)
      (hP : ∀ j i, ∑ l, |B l i * Xh j l| + (if i = j then 1 else 0) ≤ P j i)
      (ha : ∀ j, vn (fun i => M.rowResidOrd B π (Xh j) j i) ≤ aρ j)
      (hb : ∀ j, vn (fun i => M.rowResidErr k (P j i) j i) ≤ bρ j)
      (hξ : ∀ j, vn (Xh j) ≤ ξr j)
      (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) : RowReading B σ

variable {M} in
/-- What a reading by rows proves. -/
theorem RowReading.sound {k : ℕ} {B : Matrix (Fin k) (Fin k) ℝ} {σ : ℝ} (h : M.RowReading B σ) :
    0 < σ ∧ IsUnit B.det ∧ σ * frob B⁻¹ ≤ 1 ∧ frobSq B⁻¹ ≤ M.rowPhi σ := by
  obtain ⟨hk, Xh, π, P, aρ, bρ, ξr, hP, ha, hb, hξ, hσ⟩ := h
  exact M.po_l2a_phi_ordered hk B Xh π P hP aρ bρ ξr ha hb hξ hσ

/-- The way back: `σ := 1 /dn sqrt_up(Φ)` from a bound `Φ` of `‖B⁻¹‖_F²`. No sign of `σ` is claimed;
a positive `σ` is again a bound of the kind `frobConvert_sound` needs. -/
theorem sigmaOfPhi_sound {n : Type*} [Fintype n] [DecidableEq n] {B : Matrix n n ℝ}
    (hB : IsUnit B.det) {Φ : ℝ} (h : frobSq B⁻¹ ≤ Φ) :
    M.divDn 1 (M.sqrtUp Φ) * frob B⁻¹ ≤ 1 ∧
      ∀ v, M.divDn 1 (M.sqrtUp Φ) * vn v ≤ vn (B *ᵥ v) := by
  have h0 := frob_nonneg B⁻¹
  have hf : frob B⁻¹ ≤ M.sqrtUp Φ := (Real.sqrt_le_sqrt h).trans (M.sqrtUp_ge Φ)
  have h1 : M.divDn 1 (M.sqrtUp Φ) * frob B⁻¹ ≤ 1 := by
    refine (mul_le_mul_of_nonneg_right (M.divDn_le 1 (M.sqrtUp Φ)) h0).trans ?_
    rw [div_mul_eq_mul_div, one_mul]
    exact div_le_one_of_le₀ hf (h0.trans hf)
  refine ⟨h1, fun v => ?_⟩
  rcases le_or_gt (M.divDn 1 (M.sqrtUp Φ)) 0 with hs | hs
  · exact (mul_nonpos_of_nonpos_of_nonneg hs (vn_nonneg v)).trans (vn_nonneg _)
  · calc _ ≤ M.divDn 1 (M.sqrtUp Φ) * (frob B⁻¹ * vn (B *ᵥ v)) :=
          mul_le_mul_of_nonneg_left (vn_le_frob_inv hB v) hs.le
      _ = M.divDn 1 (M.sqrtUp Φ) * frob B⁻¹ * vn (B *ᵥ v) := by ring
      _ ≤ 1 * vn (B *ᵥ v) := mul_le_mul_of_nonneg_right h1 (vn_nonneg _)
      _ = _ := one_mul _

/-- For a reading by rows `σ²·Φ` is at least one. -/
theorem one_le_sq_mul_rowPhi {σ : ℝ} (hσ : 0 < σ) : 1 ≤ σ ^ 2 * M.rowPhi σ := by
  have h1 : 1 / σ / σ ≤ M.divUp 1 σ / σ := div_le_div_of_nonneg_right (M.divUp_ge 1 σ) hσ.le
  have h2 : 1 / σ / σ ≤ M.rowPhi σ := h1.trans (M.divUp_ge _ σ)
  rw [div_div, div_le_iff₀ (by positivity)] at h2
  linarith

/-- For a pair with `σ := 1 /dn sqrt_up(Φ)` the product `σ²·Φ` is at least one half. The range of
`Φ` contains every positive finite binary64 number. -/
theorem half_le_sq_mul_sigmaOfPhi {Φ : ℝ} (h1 : M.η ≤ Φ) (h2 : Φ ≤ 2 ^ 1024) :
    0 < M.divDn 1 (M.sqrtUp Φ) ∧ 1 / 2 ≤ M.divDn 1 (M.sqrtUp Φ) ^ 2 * Φ := by
  have hu0 := M.u_pos
  have hη0 := M.η_pos
  have hu : M.u ≤ 1 / 1024 := (M.u_le_pow (j := 10) (by norm_num)).trans (by norm_num)
  have hΦ : 0 < Φ := hη0.trans_le h1
  have hs0 : 0 < √Φ := Real.sqrt_pos.mpr hΦ
  have hss : √Φ * √Φ = Φ := Real.mul_self_sqrt hΦ.le
  -- the underflow unit is small against the square root, and against its reciprocal
  have hη1 : M.η ≤ 1 / 1024 * √Φ := by
    have hr0 := Real.sqrt_nonneg M.η
    have hrr : √M.η * √M.η = M.η := Real.mul_self_sqrt hη0.le
    have hr : √M.η ≤ 1 / 1024 := by
      rw [Real.sqrt_le_left (by norm_num), M.hη]
      calc (1 / 2 : ℝ) ^ 1074 ≤ (1 / 2) ^ 20 :=
            pow_le_pow_of_le_one (by norm_num) (by norm_num) (by norm_num)
        _ ≤ _ := by norm_num
    have : √M.η * √M.η ≤ 1 / 1024 * √Φ := mul_le_mul hr (Real.sqrt_le_sqrt h1) hr0 (by norm_num)
    linarith
  have hη2 : M.η * √Φ ≤ 1 / 1024 := by
    have hs : √Φ ≤ 2 ^ 512 := by
      rw [Real.sqrt_le_left (by positivity), ← pow_mul]; exact h2
    have e : M.η = (1 / 2) ^ 562 * (1 / 2) ^ 512 := by rw [M.hη, ← pow_add]
    have e2 : (1 / 2 : ℝ) ^ 512 * 2 ^ 512 = 1 := by
      rw [← mul_pow, show (1 / 2 : ℝ) * 2 = 1 by norm_num, one_pow]
    calc M.η * √Φ ≤ M.η * 2 ^ 512 := mul_le_mul_of_nonneg_left hs hη0.le
      _ = (1 / 2) ^ 562 := by rw [e, mul_assoc, e2, mul_one]
      _ ≤ (1 / 2) ^ 10 := pow_le_pow_of_le_one (by norm_num) (by norm_num) (by norm_num)
      _ ≤ _ := by norm_num
  -- the computed root is at most 101/100 of the root
  have hS1 : √Φ ≤ M.sqrtUp Φ := M.sqrtUp_ge Φ
  have hS2 : M.sqrtUp Φ ≤ 101 / 100 * √Φ := by
    have a1 := (abs_le.mp (M.fl_err √Φ)).2
    rw [abs_of_pos hs0] at a1
    have a2 := M.succ_le _ (M.fl_rep √Φ) (M.fl_nonneg_of_nonneg _ hs0.le)
    have a3 : M.u * √Φ ≤ 1 / 1024 * √Φ := mul_le_mul_of_nonneg_right hu hs0.le
    have a4 : M.fl √Φ ≤ 1026 / 1024 * √Φ := by linarith
    have a5 : M.fl √Φ * (1 + 2 * M.u) ≤ 1026 / 1024 * √Φ * (1026 / 1024) :=
      mul_le_mul a4 (by linarith) (by linarith) (by positivity)
    unfold sqrtUp
    linarith
  have hS0 : 0 < M.sqrtUp Φ := hs0.trans_le hS1
  -- the computed quotient is at least 9/10 of the reciprocal of the root
  have hq : 100 / 101 ≤ 1 / M.sqrtUp Φ * √Φ := by
    rw [div_mul_eq_mul_div, one_mul, div_le_div_iff₀ (by norm_num) hS0]; linarith
  have hσ : 9 / 10 ≤ M.divDn 1 (M.sqrtUp Φ) * √Φ := by
    have hq0 : 0 < 1 / M.sqrtUp Φ := by positivity
    have b1 := (abs_le.mp (M.fl_err (1 / M.sqrtUp Φ))).1
    rw [abs_of_pos hq0] at b1
    have b2 := M.pred_ge _ (M.fl_rep (1 / M.sqrtUp Φ)) (M.fl_nonneg_of_nonneg _ hq0.le)
    have b3 : M.u * (1 / M.sqrtUp Φ) ≤ 1 / 1024 * (1 / M.sqrtUp Φ) :=
      mul_le_mul_of_nonneg_right hu hq0.le
    have b4 : 1023 / 1024 * (1 / M.sqrtUp Φ) - M.η ≤ M.fl (1 / M.sqrtUp Φ) := by linarith
    have b5 : M.fl (1 / M.sqrtUp Φ) * (1022 / 1024) ≤ M.fl (1 / M.sqrtUp Φ) * (1 - 2 * M.u) :=
      mul_le_mul_of_nonneg_left (by linarith) (M.fl_nonneg_of_nonneg _ hq0.le)
    have b6 : 99 / 100 * (1 / M.sqrtUp Φ) - 2 * M.η ≤ M.divDn 1 (M.sqrtUp Φ) := by
      unfold divDn; linarith
    have b7 := mul_le_mul_of_nonneg_right b6 hs0.le
    linarith
  refine ⟨pos_of_mul_pos_left (lt_of_lt_of_le (by norm_num) hσ) hs0.le, ?_⟩
  calc (1 / 2 : ℝ) ≤ (M.divDn 1 (M.sqrtUp Φ) * √Φ) ^ 2 := by nlinarith
    _ = M.divDn 1 (M.sqrtUp Φ) ^ 2 * (√Φ * √Φ) := by ring
    _ = _ := by rw [hss]

/-- The comparison `Φ − est > est` with a rounded difference is true if `Φ > 32·est`. -/
theorem trigger_computed {Φ est : ℝ} (hΦ : M.rep Φ) (he : M.rep est) (he0 : 0 < est)
    (h : 32 * est < Φ) : est < M.fl (Φ - est) := by
  have h1 := (abs_le.mp (M.fl_add_err Φ (-est) hΦ (M.rep_neg _ he))).1
  have hu : M.u ≤ 1 / 1024 := (M.u_le_pow (j := 10) (by norm_num)).trans (by norm_num)
  rw [← sub_eq_add_neg, abs_of_pos (by linarith)] at h1
  have h2 : M.u * (Φ - est) ≤ 1 / 1024 * (Φ - est) :=
    mul_le_mul_of_nonneg_right hu (by linarith)
  linarith

end FPModel

/-- `σ ≤ σ_min(B)` is not enough (LOGICAL COUNTERMODEL): for the all-slack basis `−I` of dimension
two, `σ = 1` is the smallest singular value, and `1/σ² = 1 < 2 = ‖B⁻¹‖_F²`. -/
theorem frobConvert_needs_frob :
    (∀ v : Fin 2 → ℝ, 1 * vn v ≤ vn ((-1 : Matrix (Fin 2) (Fin 2) ℝ) *ᵥ v)) ∧
      ¬ frobSq (-1 : Matrix (Fin 2) (Fin 2) ℝ)⁻¹ ≤ 1 / 1 ^ 2 := by
  refine ⟨fun v => ?_, ?_⟩
  · rw [neg_mulVec, one_mulVec, vn_neg, one_mul]
  · rw [all_slack_certificate]; norm_num

/-- The trigger "`σ` below `8τ` while `1/√est` is above `64τ`" implies `Φ > 32·est`, so
"`Φ` more than twice `est`" with room for rounding. `Φ` need only be half of `1/σ²`. -/
theorem third_trigger_implied {τ σ Φ est : ℝ} (hτ : 0 < τ) (hσ : 0 < σ) (hσ8 : σ < 8 * τ)
    (hΦ : 1 / 2 ≤ σ ^ 2 * Φ) (he : 0 < est) (he64 : 64 * τ < 1 / √est) : 32 * est < Φ := by
  have hs : 0 < √est := Real.sqrt_pos.mpr he
  have h1 : 64 * τ * √est < 1 := by rwa [lt_div_iff₀ hs] at he64
  have h2 : (64 * τ * √est) ^ 2 < 1 := by
    have h0 : 0 ≤ 64 * τ * √est := by positivity
    nlinarith
  rw [mul_pow, Real.sq_sqrt he.le] at h2
  have h3 : σ ^ 2 < (8 * τ) ^ 2 := by nlinarith
  have hΦ0 : 0 < Φ := by
    by_contra h
    nlinarith [mul_nonneg (sq_nonneg σ) (neg_nonneg.mpr (not_lt.mp h))]
  have h4 : 1 / 2 < (8 * τ) ^ 2 * Φ := lt_of_le_of_lt hΦ (mul_lt_mul_of_pos_right h3 hΦ0)
  have h5 : 0 < τ ^ 2 := by positivity
  by_contra h
  have h6 : Φ ≤ 32 * est := not_lt.mp h
  nlinarith [mul_le_mul_of_nonneg_left h6 h5.le]

/-- The step of `rowReading_consistent`, for any model without rounding. -/
theorem rowReading_one {M : FPModel} (hfl : ∀ x, M.fl x = x) (hsucc : ∀ x, M.succ x = x + M.η)
    (hone : ∀ a, 0 ≤ a → a ≤ 1 / 8 →
      ∃ σ, M.streamSigmaLoGuarded (M.sqStream [a]) (M.sqStream [1]) = some σ) :
    ∃ σ, M.RowReading (1 : Matrix (Fin 1) (Fin 1) ℝ) σ := by
  have hη := M.η_pos
  have hηs : M.η ≤ 1 / 1024 :=
    M.η_le_u.trans ((M.u_le_pow (j := 10) (by norm_num)).trans (by norm_num))
  set e := M.eDot (1 + 1) 2 with he
  have he0 : 0 ≤ e := by
    have h := M.eDot_ge (N := 1 + 1) (by norm_num) (T := 0) (P := 2) le_rfl (by norm_num)
    have hθ := M.θ_nonneg 2
    have : (0 : ℝ) ≤ (1 + M.θ 2) * (2 * (M.η / 2)) := by positivity
    rw [he]
    refine le_trans ?_ h
    norm_num
    linarith
  have he1 : e ≤ 1 / 16 := by
    have hg := (M.gammaUp_bounds (k := 2) (by norm_num)).2
    have hg0 : M.gammaUp 2 ≤ 1 / 1024 := hg.trans (by norm_num)
    simp only [he, FPModel.eDot, FPModel.addUp, FPModel.mulUp, hfl, hsucc]
    push_cast
    nlinarith
  have ha : M.addUp 0 e = e + M.η := by
    simp only [FPModel.addUp, hfl, hsucc, zero_add]
  obtain ⟨σ, hσ⟩ := hone (M.addUp 0 e) (by rw [ha]; linarith)
    (by rw [ha]; linarith)
  refine ⟨σ, .intro (by norm_num) 1 1 (fun _ _ => 2) (fun _ => 0) (fun _ => e) (fun _ => 1)
    ?_ ?_ ?_ ?_ (by simpa using hσ)⟩
  · intro j k
    obtain rfl := Subsingleton.elim j 0
    obtain rfl := Subsingleton.elim k 0
    norm_num
  · intro j
    obtain rfl := Subsingleton.elim j 0
    refine (vn_eq_zero.mpr ?_).le
    funext k
    obtain rfl := Subsingleton.elim k 0
    simp [FPModel.rowResidOrd, FPModel.rowResidFl, FPModel.dotFl, FPModel.flSumFrom, hfl]
    exact sub_self (1 : ℝ)
  · intro j
    obtain rfl := Subsingleton.elim j 0
    have h : (fun k : Fin 1 => M.rowResidErr 1 (2 : ℝ) (0 : Fin 1) k) = fun _ => e := by
      funext k
      obtain rfl := Subsingleton.elim k 0
      simp [FPModel.rowResidErr, he]
    rw [h]
    simp only [vn, dotProduct, Finset.univ_unique, Finset.sum_singleton]
    rw [Real.sqrt_mul_self he0]
  · intro j
    obtain rfl := Subsingleton.elim j 0
    simp [vn, dotProduct]

/-- A reading by rows of `B = [1]` with the exact inverse. A degenerate instance: dimension one,
no residual, and a model that rounds nothing. Not exercised: genuine rounding, underflow, several
rows, a residual that is not zero, an order of the sum that is not trivial. -/
theorem rowReading_consistent :
    ∃ σ, trivialModel.RowReading (1 : Matrix (Fin 1) (Fin 1) ℝ) σ :=
  rowReading_one triv_fl triv_succ fun _ h0 h1 => triv_guarded_one_row h0 h1

end QpKernelProofs
