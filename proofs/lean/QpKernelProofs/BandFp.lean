import QpKernelProofs.R1Fp
import QpKernelProofs.FrobTrackFp

/-!
# Group 14e. Theorem BAND-FP (T-LU r5 §3.4), parts (i) and (ii)

rF (INV-FP on the nucleus, streamed; T-LU r5 §3.2) returns `ρ_hi ≥ ‖E‖_F` (`E = X̂B − I`),
`ξ_hi ≥ ‖X̂‖_F`, and per row `‖ẑ_j‖_lo`, `(1 + ‖r_j‖)_hi`; then
`σ_lo := (1 −dn ρ_hi) /dn ξ_hi` (when `ρ_hi < 1`) and
`σ_up := min_j (1 + ‖r_j‖)_hi /up ‖ẑ_j‖_lo` over rows with `‖ẑ_j‖_lo > 0`, with verdict BAND iff
`ρ_hi < ½` and `σ_lo < τ_B ≤ σ_up < ∞`, and `K := σ_up /up σ_lo`.

Formalized here:

* **Part (i)**: `σ_lo ≤ σ_min(B) ≤ σ_up` — `band_sigma_lo_sound` (through Theorem INV; also
  certifies `B` nonsingular) and `band_sigma_up_sound` / `band_sigma_up_min` (through Corollary
  COL and Claim OUT; stated as "every valid lower bound is `≤ σ_up`").
* **Part (ii)**: the BAND window `τ_B/K ≤ σ_min(B) < K·τ_B` — `band_window`, WITH THE ADDED
  HYPOTHESIS `σ_lo > 0`. The hypothesis is necessary: as the design writes it, `σ_lo` can round
  down to a NEGATIVE value on valid readings (`pred` of an underflowing quotient — the same
  `pred(0) = −η` family as the group 13d refutation), `K` is then negative, and the window's
  upper claim is FALSE. `band_untied_refuted` exhibits this on valid, untied readings in
  `trivialModel`: the verdict is BAND, part (i) still holds (`σ_lo < 0 ≤ σ_min`), and
  `σ_min(B) < K·τ_B` fails because `K·τ_B < 0`. The design's own "`σ_lo ≥ σ_up/K` by Claim OUT"
  step silently assumes the sign.
* NOT formalized here: part (iii), the a-priori size of `K` (BK-NRM two-formula ratio under
  `ŝ_* ≥ 2⁻⁹⁰⁰`, `m, N ≤ 2²⁶`); SLACK-RED (§3.6), which the design combines with `σ_lo` — the
  `σ_lo` proved here is the uncombined nucleus reading; the design's finiteness refusals
  (`σ_up < ∞`, "any denominator zero or non-finite → UNRESOLVED"), outside the no-overflow model —
  except the `ξ_hi > 0` divisor test, which IS taken as a hypothesis per the general transcription
  rule (every computed divisor is tested `> 0` before use).

As everywhere in groups 9–14, the theorems cover executions in which no floating-point operation
overflows.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false
-- `trivialModel` carries `η = (1/2)^1074`; unfolding it exceeds the default recursion depth
set_option maxRecDepth 20000

section Frob

variable {n : Type*} [Fintype n] [DecidableEq n]

/-- A matrix with vanishing Frobenius norm is zero. -/
theorem eq_zero_of_frob_eq_zero {M : Matrix n n ℝ} (h : frob M = 0) : M = 0 := by
  have h0 : frobSq M = 0 := by
    have hnn := frobSq_nonneg M
    have hs := Real.sq_sqrt hnn
    rw [frob] at h
    rw [← hs, h]
    norm_num
  ext i j
  have h1 : ∀ k ∈ Finset.univ, (0 : ℝ) ≤ ∑ l, M k l ^ 2 := fun k _ =>
    Finset.sum_nonneg fun l _ => sq_nonneg _
  have h2 := (Finset.sum_eq_zero_iff_of_nonneg h1).mp h0 i (Finset.mem_univ i)
  have h3 : ∀ l ∈ Finset.univ, (0 : ℝ) ≤ M i l ^ 2 := fun l _ => sq_nonneg _
  have h4 := (Finset.sum_eq_zero_iff_of_nonneg h3).mp h2 j (Finset.mem_univ j)
  have h5 : M i j = 0 := (pow_eq_zero_iff (by norm_num : (2 : ℕ) ≠ 0)).mp h4
  simpa using h5

/-- An approximate inverse with residual `< 1` cannot be the zero matrix: `‖X̂‖_F > 0`. -/
theorem frob_pos_of_inv_residual [Nonempty n] {B Xh : Matrix n n ℝ} {ρ : ℝ}
    (hρ : frob (Xh * B - 1) ≤ ρ) (hρ1 : ρ < 1) : 0 < frob Xh := by
  rcases (frob_nonneg Xh).lt_or_eq with h | h
  · exact h
  · exfalso
    have hXh : Xh = 0 := eq_zero_of_frob_eq_zero h.symm
    rw [hXh, Matrix.zero_mul, zero_sub] at hρ
    have hfs : frobSq (-1 : Matrix n n ℝ) = (Fintype.card n : ℝ) := by
      simp only [frobSq, neg_apply, one_apply, neg_neg]
      have : ∀ i : n, ∑ j, ((if i = j then (1 : ℝ) else 0)) ^ 2 = 1 := by
        intro i
        rw [Finset.sum_eq_single i]
        · simp
        · intro b _ hb; simp [Ne.symm hb]
        · intro hi; exact absurd (Finset.mem_univ i) hi
      calc ∑ i, ∑ j, (-(if i = j then (1 : ℝ) else 0)) ^ 2
          = ∑ i, ∑ j, ((if i = j then (1 : ℝ) else 0)) ^ 2 := by
            refine Finset.sum_congr rfl fun i _ => Finset.sum_congr rfl fun j _ => by ring
        _ = ∑ _i : n, (1 : ℝ) := Finset.sum_congr rfl fun i _ => this i
        _ = (Fintype.card n : ℝ) := by simp [Finset.card_univ]
    have hone : (1 : ℝ) ≤ frob (-1 : Matrix n n ℝ) := by
      rw [frob, hfs]
      have hcard : (1 : ℝ) ≤ (Fintype.card n : ℝ) := by
        exact_mod_cast Nat.one_le_iff_ne_zero.mpr Fintype.card_ne_zero
      nlinarith [Real.sq_sqrt (by positivity : (0 : ℝ) ≤ (Fintype.card n : ℝ)),
        Real.sqrt_nonneg ((Fintype.card n : ℝ))]
    linarith

end Frob

namespace FPModel

variable (M : FPModel)

/-- rF's computed lower reading, `σ_lo := (1 −dn ρ_hi) /dn ξ_hi` (T-LU r5 §3.2), uncombined with
SLACK-RED. -/
noncomputable def bandSigmaLo (ρhi ξhi : ℝ) : ℝ := M.divDn (M.subDn 1 ρhi) ξhi

/-- **BAND-FP part (i), lower reading**: on valid rF readings (`ρ_hi ≥ ‖X̂B − I‖_F` with
`ρ_hi < 1`, `ξ_hi ≥ ‖X̂‖_F` with the ruled divisor test `ξ_hi > 0`), `B` is nonsingular and the
computed `σ_lo` is a valid lower bound on its singular values (`σ_lo ≤ σ_min(B)`), through Theorem
INV and Claim OUT. No sign assumption on `σ_lo` itself: if it rounds below zero the bound is
trivially valid. Proved (statement under review). -/
theorem band_sigma_lo_sound {n : Type*} [Fintype n] [DecidableEq n] [Nonempty n]
    (B Xh : Matrix n n ℝ) {ρhi ξhi : ℝ}
    (hρ : frob (Xh * B - 1) ≤ ρhi) (hρ1 : ρhi < 1) (hξ : frob Xh ≤ ξhi) (hξ0 : 0 < ξhi) :
    IsUnit B.det ∧ ∀ v, M.bandSigmaLo ρhi ξhi * vn v ≤ vn (B *ᵥ v) := by
  obtain ⟨hB, _, hlow, _⟩ := theoremINV B Xh hρ hρ1
  refine ⟨hB, fun v => ?_⟩
  have hρ0 : 0 ≤ ρhi := (frob_nonneg _).trans hρ
  have hXh0 : 0 < frob Xh := frob_pos_of_inv_residual hρ hρ1
  -- σ_lo ≤ (1 − ρ_hi)/ξ_hi ≤ (1 − ρ_hi)/‖X̂‖_F
  have h1 := M.divDn_le (M.subDn 1 ρhi) ξhi
  have h2 := M.subDn_le 1 ρhi
  have h3 : M.subDn 1 ρhi / ξhi ≤ (1 - ρhi) / ξhi := div_le_div_of_nonneg_right h2 hξ0.le
  have h4 : (1 - ρhi) / ξhi ≤ (1 - ρhi) / frob Xh :=
    div_le_div_of_nonneg_left (by linarith) hXh0 hξ
  have h5 : M.bandSigmaLo ρhi ξhi ≤ (1 - ρhi) / frob Xh := by
    simp only [bandSigmaLo]; linarith
  calc M.bandSigmaLo ρhi ξhi * vn v ≤ (1 - ρhi) / frob Xh * vn v :=
        mul_le_mul_of_nonneg_right h5 (vn_nonneg v)
    _ ≤ vn (B *ᵥ v) := hlow v

/-- **BAND-FP part (i), upper reading, one row**: on a valid row reading
(`0 < ‖ẑ_j‖_lo ≤ ‖ẑ_j‖`, `(1 + ‖r_j‖)_hi ≥ 1 + ‖Bᵀẑ_j − e_j‖`), every valid lower bound `σ` on
the singular values of `B` satisfies `σ ≤ (1 + ‖r_j‖)_hi /up ‖ẑ_j‖_lo` — Corollary COL plus Claim
OUT. Proved (statement under review). -/
theorem band_sigma_up_sound {n : Type*} [Fintype n] [DecidableEq n] {B : Matrix n n ℝ} (j : n)
    {zh : n → ℝ} {zlo num σ : ℝ} (hzlo : zlo ≤ vn zh) (hzlo0 : 0 < zlo)
    (hnum : 1 + vn (Bᵀ *ᵥ zh - Pi.single j 1) ≤ num)
    (hσ : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    σ ≤ M.divUp num zlo := by
  have hvz : 0 < vn zh := lt_of_lt_of_le hzlo0 hzlo
  have hz : zh ≠ 0 := by
    intro h
    rw [h, show vn (0 : n → ℝ) = 0 by simp [vn]] at hvz
    exact lt_irrefl 0 hvz
  have hcol := corollary_col j hz hσ
  have hr0 : 0 ≤ vn (Bᵀ *ᵥ zh - Pi.single j 1) := vn_nonneg _
  have hnum0 : 0 < num := by linarith
  have h1 : (1 + vn (Bᵀ *ᵥ zh - Pi.single j 1)) / vn zh ≤ num / vn zh :=
    div_le_div_of_nonneg_right hnum hvz.le
  have h2 : num / vn zh ≤ num / zlo := div_le_div_of_nonneg_left hnum0.le hzlo0 hzlo
  have h3 := M.divUp_ge num zlo
  linarith

/-- **BAND-FP part (i), upper reading, the min over rows**: `σ_up := min_j` of the per-row bounds,
over any nonempty admissible row set (rows with `‖ẑ_j‖_lo > 0`), is a valid upper bound. Proved
(statement under review). -/
theorem band_sigma_up_min {n : Type*} [Fintype n] [DecidableEq n] {B : Matrix n n ℝ}
    {s : Finset n} (hs : s.Nonempty) (zh : n → n → ℝ) (zlo num : n → ℝ) {σ : ℝ}
    (hzlo : ∀ j ∈ s, zlo j ≤ vn (zh j)) (hzlo0 : ∀ j ∈ s, 0 < zlo j)
    (hnum : ∀ j ∈ s, 1 + vn (Bᵀ *ᵥ zh j - Pi.single j 1) ≤ num j)
    (hσ : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    σ ≤ s.inf' hs fun j => M.divUp (num j) (zlo j) :=
  Finset.le_inf' hs _ fun j hj =>
    band_sigma_up_sound M j (hzlo j hj) (hzlo0 j hj) (hnum j hj) hσ

/-- **BAND-FP part (ii)**: on a BAND verdict (`σ_lo < τ ≤ σ_up`) with `σ_lo` a valid lower bound,
`σ_up` a valid upper bound, and the ADDED HYPOTHESIS `0 < σ_lo`, the computed `K := σ_up /up σ_lo`
windows the singular values: `τ/K` is a valid lower bound (`τ/K ≤ σ_min(B)`) and every valid lower
bound is `< K·τ` (`σ_min(B) < K·τ`). The hypothesis `0 < σ_lo` is NOT in the design and is
necessary: see `band_untied_refuted`. Proved (statement under review). -/
theorem band_window {n : Type*} [Fintype n] [DecidableEq n] {B : Matrix n n ℝ} {σlo σup τ : ℝ}
    (hlo_pos : 0 < σlo) (hτ : 0 < τ) (hb1 : σlo < τ) (hb2 : τ ≤ σup)
    (hσlo : ∀ v, σlo * vn v ≤ vn (B *ᵥ v))
    (hσup : ∀ σ, (∀ v, σ * vn v ≤ vn (B *ᵥ v)) → σ ≤ σup) :
    (∀ v, τ / M.divUp σup σlo * vn v ≤ vn (B *ᵥ v)) ∧
      ∀ σ, (∀ v, σ * vn v ≤ vn (B *ᵥ v)) → σ < M.divUp σup σlo * τ := by
  have hup0 : 0 < σup := lt_of_lt_of_le hτ hb2
  have hKge : σup / σlo ≤ M.divUp σup σlo := M.divUp_ge σup σlo
  have hK0 : 0 < M.divUp σup σlo := lt_of_lt_of_le (div_pos hup0 hlo_pos) hKge
  have hKσ : σup ≤ M.divUp σup σlo * σlo := (div_le_iff₀ hlo_pos).mp hKge
  constructor
  · intro v
    have h1 : τ / M.divUp σup σlo ≤ σlo := by
      rw [div_le_iff₀ hK0, mul_comm]
      linarith
    calc τ / M.divUp σup σlo * vn v ≤ σlo * vn v :=
          mul_le_mul_of_nonneg_right h1 (vn_nonneg v)
      _ ≤ vn (B *ᵥ v) := hσlo v
  · intro σ hσ
    have h1 : σ ≤ σup := hσup σ hσ
    have h3 : M.divUp σup σlo * σlo < M.divUp σup σlo * τ := mul_lt_mul_of_pos_left hb1 hK0
    linarith

/-! ### Group 14g. PO-L2a: the streamed `σ_lo` from accumulated squares

rF streams the squares: it accumulates `ρ_acc ≥ ‖X̂B − I‖_F²` and `ξ_acc ≥ ‖X̂‖_F²` upward and
reads `σ_lo := (1 −dn sqrt_up(ρ_acc)) /dn sqrt_up(ξ_acc)`, under the lead's ruled guards
(2026-12-14): `ξ_acc > 0` (divisor test) and numerator `1 −dn sqrt_up(ρ_acc) > 0` (else no
reading, liveness only). Patterned on `certify_sigma_min_sound` (`FpSigma.lean`); soundness is
through Theorem INV at `ρ := √ρ_acc`, with the numerator guard supplying `ρ < 1`. -/

noncomputable def streamSigmaLo (ρacc ξacc : ℝ) : Option ℝ :=
  if ξacc ≤ 0 then none
  else if M.subDn 1 (M.sqrtUp ρacc) ≤ 0 then none
  else some (M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc))

/-- **PO-L2a is sound**: on valid accumulated squares (`ρ_acc ≥ ‖X̂B − I‖_F²`,
`ξ_acc ≥ ‖X̂‖_F²`), a non-refused streamed `σ_lo` certifies `B` nonsingular and is a valid lower
bound on its singular values. `ρ_acc < 1` is NOT assumed — the numerator guard implies
`√ρ_acc < 1`. Proved (statement under review). -/
theorem streamSigmaLo_sound {n : Type*} [Fintype n] [DecidableEq n] [Nonempty n]
    (B Xh : Matrix n n ℝ) {ρacc ξacc σ : ℝ}
    (hρ : frobSq (Xh * B - 1) ≤ ρacc) (hξ : frobSq Xh ≤ ξacc)
    (hs : M.streamSigmaLo ρacc ξacc = some σ) :
    IsUnit B.det ∧ ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  simp only [streamSigmaLo] at hs
  split_ifs at hs with hg1 hg2
  obtain rfl := Option.some.inj hs
  have hξ0 : 0 < ξacc := not_le.mp hg1
  have hnum0 : 0 < M.subDn 1 (M.sqrtUp ρacc) := not_le.mp hg2
  -- the numerator guard forces √ρ_acc < 1
  have hsub := M.subDn_le 1 (M.sqrtUp ρacc)
  have hsup := M.sqrtUp_ge ρacc
  have hρ1 : √ρacc < 1 := by linarith
  -- Theorem INV at ρ := √ρ_acc
  have hfrob : frob (Xh * B - 1) ≤ √ρacc := Real.sqrt_le_sqrt hρ
  obtain ⟨hB, _, hlow, _⟩ := theoremINV B Xh hfrob hρ1
  refine ⟨hB, fun v => ?_⟩
  have hXh0 : 0 < frob Xh := frob_pos_of_inv_residual hfrob hρ1
  have hfX : frob Xh ≤ M.sqrtUp ξacc := (Real.sqrt_le_sqrt hξ).trans (M.sqrtUp_ge ξacc)
  have hd0 : 0 < M.sqrtUp ξacc := lt_of_lt_of_le hXh0 hfX
  -- σ_lo ≤ (1 − √ρ_acc)/‖X̂‖_F
  have h1 := M.divDn_le (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc)
  have h2 : M.subDn 1 (M.sqrtUp ρacc) / M.sqrtUp ξacc ≤ (1 - √ρacc) / M.sqrtUp ξacc :=
    div_le_div_of_nonneg_right (by linarith) hd0.le
  have h3 : (1 - √ρacc) / M.sqrtUp ξacc ≤ (1 - √ρacc) / frob Xh :=
    div_le_div_of_nonneg_left (by linarith) hXh0 hfX
  have h4 : M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc) ≤ (1 - √ρacc) / frob Xh := by
    linarith
  calc M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc) * vn v
      ≤ (1 - √ρacc) / frob Xh * vn v := mul_le_mul_of_nonneg_right h4 (vn_nonneg v)
    _ ≤ vn (B *ᵥ v) := hlow v

end FPModel

/-- **BAND-FP part (ii) as the design writes it (without `σ_lo > 0`) is FALSE**: valid, untied rF
readings in `trivialModel` on the nonsingular `1×1` basis `B = [η]` with exact inverse
`X̂ = [η⁻¹]` — `ρ_hi = 0`, `ξ_hi = η⁻¹`, `ẑ = [η⁻¹]`, `‖ẑ‖_lo = 1`, `(1 + ‖r‖)_hi = 1`, and the
design's `τ_B = 1.85·10⁻¹¹` — give verdict BAND (`ρ_hi < ½`, `σ_lo < τ_B ≤ σ_up`), part (i)
intact, yet `σ_lo = (1 −dn 0) /dn η⁻¹ = −η² < 0` (the quotient `η(1−η)` rounds DOWN by a whole
`η`), `K = σ_up /up σ_lo < 0`, and the window's upper claim `σ_min(B) < K·τ_B` fails: `0` is a
valid lower bound on the singular values and `K·τ_B < 0`. Proved (statement under review). -/
theorem band_untied_refuted :
    ∃ (B Xh : Matrix (Fin 1) (Fin 1) ℝ) (zh : Fin 1 → ℝ) (ρhi ξhi zlo num τ : ℝ),
      -- valid rF readings:
      frob (Xh * B - 1) ≤ ρhi ∧ ρhi < 1 / 2 ∧ frob Xh ≤ ξhi ∧ 0 < ξhi ∧
      zlo ≤ vn zh ∧ 0 < zlo ∧ 1 + vn (Bᵀ *ᵥ zh - Pi.single 0 1) ≤ num ∧
      -- the design's τ_B, and the BAND verdict fires:
      τ = 185 / 10 ^ 13 ∧
      trivialModel.bandSigmaLo ρhi ξhi < τ ∧ τ ≤ trivialModel.divUp num zlo ∧
      -- part (i) still holds for the negative σ_lo trivially, but the upper window is FALSE:
      (∀ v, (0 : ℝ) * vn v ≤ vn (B *ᵥ v)) ∧
      ¬ (0 : ℝ) <
        trivialModel.divUp (trivialModel.divUp num zlo) (trivialModel.bandSigmaLo ρhi ξhi) * τ := by
  set η := trivialModel.η with hη_def
  have hη0 : 0 < η := triv_η_pos
  have hη1 : η ≤ 1 / 1024 := triv_η_small
  have hηne : η ≠ 0 := hη0.ne'
  refine ⟨Matrix.of fun _ _ => η, Matrix.of fun _ _ => η⁻¹, fun _ => η⁻¹,
    0, η⁻¹, 1, 1, 185 / 10 ^ 13, ?_, by norm_num, ?_, by positivity, ?_, one_pos, ?_, rfl,
    ?_, ?_, ?_, ?_⟩
  -- frob (X̂B − 1) ≤ 0: the product is exactly I
  · have hXB : (Matrix.of fun _ _ => η⁻¹) * (Matrix.of fun _ _ => η) = (1 : Matrix (Fin 1) (Fin 1) ℝ) := by
      ext i j
      rw [Matrix.mul_apply, Fin.sum_univ_one]
      simp only [Matrix.of_apply, Matrix.one_apply, Subsingleton.elim i j, if_pos rfl]
      exact inv_mul_cancel₀ hηne
    rw [hXB, sub_self]
    simp [frob, frobSq]
  -- frob X̂ ≤ η⁻¹
  · have : frob (Matrix.of fun _ _ => η⁻¹ : Matrix (Fin 1) (Fin 1) ℝ) = η⁻¹ := by
      rw [frob]
      simp only [frobSq, Matrix.of_apply, Fin.sum_univ_one]
      rw [Real.sqrt_sq (by positivity)]
    rw [this]
  -- ‖ẑ‖_lo = 1 ≤ ‖ẑ‖ = η⁻¹
  · have : vn (fun _ => η⁻¹ : Fin 1 → ℝ) = η⁻¹ := by
      rw [vn]
      simp only [dotProduct, Fin.sum_univ_one]
      exact Real.sqrt_mul_self (by positivity)
    rw [this]
    rw [show (1 : ℝ) = η * η⁻¹ by rw [mul_inv_cancel₀ hηne]]
    have hinv0 : 0 ≤ η⁻¹ := by positivity
    nlinarith
  -- (1 + ‖r‖)_hi: r = Bᵀẑ − e_0 = 0
  · have hr : (Matrix.of fun _ _ => η : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ (fun _ => η⁻¹) -
        Pi.single 0 1 = 0 := by
      funext i
      simp only [Pi.sub_apply, Matrix.mulVec, dotProduct, Fin.sum_univ_one,
        Matrix.transpose_apply, Matrix.of_apply, Pi.zero_apply]
      rw [mul_inv_cancel₀ hηne, Subsingleton.elim i 0, Pi.single_eq_same]
      ring
    rw [hr, show vn (0 : Fin 1 → ℝ) = 0 by simp [vn]]
    norm_num
  -- σ_lo = −η² < τ_B
  · have hσlo : trivialModel.bandSigmaLo 0 η⁻¹ = -(η * η) := by
      simp only [FPModel.bandSigmaLo, FPModel.divDn, FPModel.subDn, triv_fl, triv_pred]
      rw [← hη_def]
      field_simp
      ring
    rw [hσlo]
    nlinarith
  -- τ_B ≤ σ_up = 1 +up η = 1 + η
  · have hσup : trivialModel.divUp 1 1 = 1 + η := by
      simp only [FPModel.divUp, triv_fl, triv_succ]
      rw [← hη_def]
      norm_num
    rw [hσup]
    nlinarith
  -- 0 is a valid lower bound
  · intro v
    rw [zero_mul]
    exact vn_nonneg _
  -- but K·τ_B < 0: K = (1 + η)/(−η²) + η ≤ 0
  · have hσlo : trivialModel.bandSigmaLo 0 η⁻¹ = -(η * η) := by
      simp only [FPModel.bandSigmaLo, FPModel.divDn, FPModel.subDn, triv_fl, triv_pred]
      rw [← hη_def]
      field_simp
      ring
    have hσup : trivialModel.divUp 1 1 = 1 + η := by
      simp only [FPModel.divUp, triv_fl, triv_succ]
      rw [← hη_def]
      norm_num
    have hK : trivialModel.divUp (trivialModel.divUp 1 1) (trivialModel.bandSigmaLo 0 η⁻¹) =
        (1 + η) / (-(η * η)) + η := by
      rw [hσlo, hσup]
      simp only [FPModel.divUp, triv_fl, triv_succ]
      rw [← hη_def]
    rw [hK]
    have hd : (1 + η) / (-(η * η)) = -((1 + η) / (η * η)) := by
      rw [div_neg]
    have hq : η ≤ (1 + η) / (η * η) := by
      rw [le_div_iff₀ (by positivity)]
      nlinarith
    intro hpos
    have hKle : (1 + η) / (-(η * η)) + η ≤ 0 := by rw [hd]; linarith
    nlinarith

end QpKernelProofs
