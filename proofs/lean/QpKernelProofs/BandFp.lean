import QpKernelProofs.R1Fp
import QpKernelProofs.FrobTrackFp
import QpKernelProofs.CongFp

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

/-- The streamed `σ_lo` with the two ruled guards of group 14g. [CHANGED 2026-12-14, G16 review:
docstring only] UNGUARDED in errata G16's sense — no final `σ_lo > 0` test; the guarded form is
`streamSigmaLoGuarded` (group 16c). -/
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

/-! ### Group 16a. PO-L2a-INV: the streaming invariant, and its composition with the conversion

T-LU r5 §3.2 (rF, "INV-FP on the nucleus, streamed") with §7 and the PO file's PO-L2a: the loop
invariant "after processing rows `1..j` (each with up to two refinement steps, the accepted
`ẑ_j` being whatever was last computed), `ρ_acc ≥ Σ_{i≤j}‖r_i‖²` and `ξ_acc ≥ Σ_{i≤j}‖ẑ_i‖²` in
outward arithmetic, with `r_i` the *exact* residual of the accepted row (computed residual +
BK-DOT error); at the end `σ_lo := (1 −dn sqrt_up(ρ_acc)) /dn sqrt_up(ξ_acc) ≤ σ_min(B)`". The
refinement loop is invisible to the invariant — each accepted row is just another `X̂` row — so
the theorems quantify over the accepted `X̂` with nothing assumed about how its rows were
produced.

* `sqStreamFrom` / `sqStream`: the streamed accumulator, one row at a time,
  `acc := acc +up (x ×up x)` from `0`; `sqStream_append` is the row-by-row maintenance step
  (processing more rows = folding on from the current accumulator).
* `sqStreamFrom_ge`: the LOOP INVARIANT — after any prefix of rows the accumulator dominates its
  start value plus the exact sum of squares of the readings so far.
* `rowReading_ge`: the per-row reading, T-LU r5 §3.3's residual pattern — the exact residual
  norm is `≤ a +up b` when the computed residual `r̂` carries componentwise BK-DOT error `≤ ê`
  and `a ≥ ‖r̂‖`, `b ≥ ‖ê‖` (`nrm2_sound` discharges `a`, `b` for the concrete `nrm2_hi`
  readings; `dotFl_err`/`eDot_ge` discharge the componentwise error for the concrete `fl` dots,
  as in groups 9 and 14i). [CHANGED 2026-12-14, G16 review] The DIAGONAL entry is `fl(dot − 1)`,
  not a plain dot: its error needs the `m + 1`-term bound (`dotFl_sub_one_err_le_eDot`,
  `rowResidFl_err`, group 16c), and the cap `m + 1 ≤ 2²⁶`.
* `po_l2a_sound`: stream + conversion in ONE theorem, composing the invariant with
  `streamSigmaLo_sound` (group 14g's final conversion). [CHANGED 2026-12-14, G16 review] It is
  the mathematical lower-bound statement only, NOT the complete executable PO-L2a: its
  conversion lacks errata G16's final `σ_lo > 0` guard. The complete executable form is
  `po_l2a_guarded_sound` (group 16c) — and, with the concrete residual, `po_l2a_guarded_concrete`.

Soundness of the streaming form as designed: every accumulation operation is UP-rounded —
`x ×up x ≥ x²` and `+up` dominates `+` by Claim OUT, for any sign of the reading — so the
`pred`-of-an-underflowing-product trap of groups 13d/14e/15d (a DOWN-rounded square used as a
divisor or sign carrier) cannot arise; no refutation is needed. As everywhere in groups 9–14,
the theorems cover executions in which no floating-point operation overflows. -/

/-- The streamed square accumulator from a carried value: one row's reading `x` updates
`acc := acc +up (x ×up x)`. -/
noncomputable def sqStreamFrom (s : ℝ) (L : List ℝ) : ℝ :=
  L.foldl (fun acc x => M.addUp acc (M.mulUp x x)) s

/-- The full stream from `0`, rows in order. -/
noncomputable def sqStream (L : List ℝ) : ℝ := M.sqStreamFrom 0 L

/-- Row-by-row maintenance: streaming further rows folds on from the current accumulator. -/
theorem sqStream_append (L₁ L₂ : List ℝ) :
    M.sqStream (L₁ ++ L₂) = M.sqStreamFrom (M.sqStream L₁) L₂ := by
  simp [sqStream, sqStreamFrom, List.foldl_append]

/-- **PO-L2a-INV, the loop invariant**: after any prefix of rows, the up-rounded accumulator
dominates its start value plus the exact sum of squares of the per-row readings so far. Proved
(statement under review). -/
theorem sqStreamFrom_ge (L : List ℝ) :
    ∀ s : ℝ, s + (L.map fun x => x ^ 2).sum ≤ M.sqStreamFrom s L := by
  induction L with
  | nil => intro s; simp [sqStreamFrom]
  | cons x xs ih =>
    intro s
    have h1 := M.addUp_ge s (M.mulUp x x)
    have h2 := M.mulUp_ge x x
    have h3 := ih (M.addUp s (M.mulUp x x))
    have hx : x ^ 2 = x * x := sq x
    simp only [sqStreamFrom, List.foldl_cons, List.map_cons, List.sum_cons] at h3 ⊢
    linarith

/-- The invariant at the start value `0`. -/
theorem sqStream_ge (L : List ℝ) : (L.map fun x => x ^ 2).sum ≤ M.sqStream L := by
  have := M.sqStreamFrom_ge L 0
  simpa [sqStream] using this

/-- Valid per-row readings give a valid final accumulator: if each reading `f j` dominates the
true per-row quantity `g j ≥ 0`, the streamed accumulator dominates `Σ_j (g j)²`. Proved
(statement under review). -/
theorem sqStream_ge_sum_sq {m : ℕ} (f g : Fin m → ℝ) (hg : ∀ j, 0 ≤ g j)
    (hfg : ∀ j, g j ≤ f j) : ∑ j, g j ^ 2 ≤ M.sqStream (List.ofFn f) := by
  have h1 : ∑ j, g j ^ 2 ≤ ∑ j, f j ^ 2 := by
    refine Finset.sum_le_sum fun j _ => ?_
    have := hg j
    have := hfg j
    nlinarith
  have h2 : ((List.ofFn f).map fun x => x ^ 2).sum = ∑ j, f j ^ 2 := by
    rw [List.map_ofFn]
    exact List.sum_ofFn
  have h3 := M.sqStream_ge (List.ofFn f)
  rw [h2] at h3
  linarith

/-- **The per-row reading** (T-LU r5 §3.3's residual pattern, per accepted row): the EXACT
residual norm is bounded by the up-rounded sum of a bound on the computed residual's norm and a
bound on the componentwise BK-DOT error vector's norm. Proved (statement under review). -/
theorem rowReading_ge {ι : Type*} [Fintype ι] {r rh eh : ι → ℝ} {a b : ℝ}
    (herr : ∀ k, |rh k - r k| ≤ eh k) (ha : vn rh ≤ a) (hb : vn eh ≤ b) :
    vn r ≤ M.addUp a b := by
  have hsplit : vn r ≤ vn rh + vn (r - rh) := by
    have h0 : rh + (r - rh) = r := by
      funext k
      simp
    calc vn r = vn (rh + (r - rh)) := by rw [h0]
      _ ≤ vn rh + vn (r - rh) := vn_add_le _ _
  have hdiff : vn (r - rh) ≤ vn eh := by
    refine vn_le_of_abs_le fun k => ?_
    have := herr k
    have habs : |r k - rh k| = |rh k - r k| := abs_sub_comm _ _
    simpa [Pi.sub_apply, habs] using this
  have hup := M.addUp_ge a b
  linarith

/-- `frobSq` row by row: the squared Frobenius norm is the sum of the squared row norms. -/
theorem frobSq_rows {n m : Type*} [Fintype n] [Fintype m] (A : Matrix n m ℝ) :
    frobSq A = ∑ i, vn (A i) ^ 2 := by
  have h : ∀ i, vn (A i) ^ 2 = ∑ k, A i k ^ 2 := fun i => by
    rw [vn_sq]
    simp [dotProduct, pow_two]
  simp only [frobSq, h]

/-- Row `j` of `X̂B − I` is the design's row residual `Bᵀẑ_j − e_j` for `ẑ_j` = row `j` of
`X̂`. -/
theorem row_residual_eq {m : ℕ} (B Xh : Matrix (Fin m) (Fin m) ℝ) (j : Fin m) :
    (Xh * B - 1) j = Bᵀ *ᵥ Xh j - Pi.single j 1 := by
  funext k
  simp only [Matrix.sub_apply, Matrix.mul_apply, Pi.sub_apply, Matrix.mulVec, dotProduct,
    Matrix.transpose_apply, Matrix.one_apply, Pi.single_apply]
  rw [Finset.sum_congr rfl fun l _ => mul_comm (Xh j l) (B l k)]
  congr 1
  by_cases hjk : j = k
  · simp [hjk]
  · simp [hjk, Ne.symm hjk]

/-- **PO-L2a, stream + conversion (UNGUARDED conversion)**: per accepted row `j`, the code
computes the residual `r̂_j` (BK-DOT error `≤ ê_j` componentwise), reads `a_j ≥ ‖r̂_j‖`,
`b_j ≥ ‖ê_j‖` and `ξ_j ≥ ‖ẑ_j‖` (the concrete `nrm2_hi` values qualify by `nrm2_sound`), streams
`ρ_acc := Σup_j (a_j +up b_j)²up` and `ξ_acc := Σup_j ξ_j²up`, and converts by group 14g's
`streamSigmaLo`. A non-refused `σ_lo` certifies `B` nonsingular and `σ_lo ≤ σ_min(B)`. Nothing is
assumed about how the accepted rows were produced (the refinement loop is invisible), and no
sign or size is assumed of any reading.

[CHANGED 2026-12-14, G16 review] NOT "the complete executable PO-L2a": `streamSigmaLo` lacks
errata G16's final guard, so the returned `σ` may be `≤ 0` (a trivially valid lower bound, unfit
for BAND's `K`); the complete executable form is `po_l2a_guarded_sound`. CONDITIONAL SCHEMA
(PROCESS rule 3): no C++ procedure is covered (no rF at the pin `61aad73a5`); `herr`, `ha`, `hb`,
`hξ` are analytic reading invariants, `hσ` the code-checkable guard outcome — the full
classification is in `po_l2a_guarded_sound`'s docstring. The componentwise error of the DIAGONAL
residual entry `fl(dot − 1)` needs the `m + 1`-term bound (`rowResidFl_err`), not `dotFl_err`
alone. Proved (statement under review). -/
theorem po_l2a_sound {m : ℕ} (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (rh eh : Fin m → Fin m → ℝ) (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (herr : ∀ j k, |rh j k - (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k| ≤ eh j k)
    (ha : ∀ j, vn (rh j) ≤ aρ j) (hb : ∀ j, vn (eh j) ≤ bρ j)
    (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLo (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    IsUnit B.det ∧ ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  rcases Nat.eq_zero_or_pos m with hm | hm
  · -- no rows: the ξ accumulator is 0 and the conversion refuses — `hσ` is absurd
    exfalso
    subst hm
    have hnil : (List.ofFn ξr) = [] := by simp
    rw [hnil] at hσ
    have h0 : M.sqStream ([] : List ℝ) = 0 := rfl
    rw [h0] at hσ
    simp [streamSigmaLo] at hσ
  · have : Nonempty (Fin m) := Fin.pos_iff_nonempty.mp hm
    have hrow : ∀ j, vn (Bᵀ *ᵥ Xh j - Pi.single j 1) ≤ M.addUp (aρ j) (bρ j) := fun j =>
      M.rowReading_ge (herr j) (ha j) (hb j)
    have hρacc : frobSq (Xh * B - 1) ≤
        M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)) := by
      rw [frobSq_rows]
      refine M.sqStream_ge_sum_sq _ (fun j => vn ((Xh * B - 1) j))
        (fun j => vn_nonneg _) fun j => ?_
      rw [row_residual_eq]
      exact hrow j
    have hξacc : frobSq Xh ≤ M.sqStream (List.ofFn ξr) := by
      rw [frobSq_rows]
      exact M.sqStream_ge_sum_sq ξr (fun j => vn (Xh j)) (fun j => vn_nonneg _) hξ
    exact M.streamSigmaLo_sound B Xh hρacc hξacc hσ

/-! ### Group 16c. [CHANGED 2026-12-14, G16 review] The GUARDED PO-L2a conversion (errata G16)

The group-16 faithfulness review (SIGNOFF BLOCKED) found that `streamSigmaLo` omits the binding
errata-G16 final guard: the computed `σ_lo = div_dn(numerator, sqrt_up(ξ_acc))` must itself be
finite and STRICTLY POSITIVE, otherwise UNRESOLVED. A down-rounded quotient of positives can be
`pred(0) = −η`. `streamSigmaLo` (group 14g, reviewed) and `po_l2a_sound` (group 16a) are kept
UNCHANGED as the mathematical lower-bound statements (a negative `σ` is a trivially valid lower
bound, and nonsingularity follows from the residual alone), but "the complete executable PO-L2a"
refers ONLY to the guarded `streamSigmaLoGuarded` / `po_l2a_guarded_sound` below.

`streamSigmaLoGuarded` tests, in the C++ order: `ξ_acc > 0`; numerator `1 −dn sqrt_up(ρ_acc) > 0`;
divisor `sqrt_up(ξ_acc) > 0`; result `σ_lo > 0`; refusal (`none` = UNRESOLVED) otherwise. In the
model the divisor test never fires (`ξ_acc > 0` gives `sqrt_up(ξ_acc) ≥ √ξ_acc > 0`); it is kept so
the definition mirrors the contract's guard list, where in binary64 it is the FINITENESS test of
the divisor. Non-finiteness itself has no counterpart in the no-overflow model.

EDGE EXAMPLES (documented, NOT Lean theorems):

* **Binary64 one-row hand check** (the review's, reproduced 2026-12-14 by a Python binary64
  transcription of the `FO.cpp` primitives — a scratch check, not committed): `B = X̂ = [1]`, the
  computed residual `[0]` with error-vector reading `[0]`, the BK-NRM readings
  `nrm2_hi([0]) = 0x1.bb67ae8584cabp-537`, `nrm2_hi([1]) = 0x1.0000000000002p+0`; row reading
  `0x1.bb67ae8584cacp-536`; `ρ_acc = 0x0.000000000000ep-1022 = 14η` (a subnormal accumulator,
  safely positive: `mul_up(η, η) = succ(0) = η`); `ξ_acc = 0x1.0000000000006p+0`;
  `sqrt_up(ρ_acc) = 0x1.deeea11683f4ap-536`; numerator `0x1.fffffffffffffp-1`;
  `sqrt_up(ξ_acc) = 0x1.0000000000004p+0`; `σ_lo = 0x1.ffffffffffff6p-1 > 0`, below the true
  `σ_min([1]) = 1`. The final guard passes.
* **LOGICAL-MODEL case** (the review's): in the unbounded-exponent `FPModel`, valid but very large
  `ξ` readings drive the positive exact quotient below `η`, and `divDn` then returns a NEGATIVE
  value. `streamSigmaLo_unguarded_neg` (file `G16Models.lean`) exhibits it in `trivialModel`
  (`B = [η]`, `X̂ = [η⁻¹]`, `ξ_acc = η⁻²`), where the guarded form refuses. In binary64 WITHOUT
  overflow this cannot happen once the numerator guard passes (hand reasoning, not formalized:
  the numerator is then `≥ 2⁻⁵⁴` and a finite `sqrt_up(ξ_acc) < 2⁵¹³`, so the quotient is a normal
  number); the binary64 path to a negative `σ_lo` is OVERFLOW: `ξ_acc = +∞` gives
  `sqrt_up(+∞) = +∞` and `div_dn(num, +∞) = pred(0) = −η` (reproduced in the same Python check) —
  finite, negative, and caught by the divisor-finiteness and final `σ_lo > 0` guards. -/

/-- [CHANGED 2026-12-14, G16 review] The GUARDED streamed `σ_lo` (errata G16): as
`streamSigmaLo`, plus the divisor test `sqrt_up(ξ_acc) > 0` and the FINAL test `σ_lo > 0`; any
failed test is UNRESOLVED (`none`). -/
noncomputable def streamSigmaLoGuarded (ρacc ξacc : ℝ) : Option ℝ :=
  if ξacc ≤ 0 then none
  else if M.subDn 1 (M.sqrtUp ρacc) ≤ 0 then none
  else if M.sqrtUp ξacc ≤ 0 then none
  else if M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc) ≤ 0 then none
  else some (M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc))

/-- The guarded conversion is exactly the unguarded one filtered by `σ_lo > 0`. Proved (statement
under review). -/
theorem streamSigmaLoGuarded_eq_some_iff (ρacc ξacc σ : ℝ) :
    M.streamSigmaLoGuarded ρacc ξacc = some σ ↔ M.streamSigmaLo ρacc ξacc = some σ ∧ 0 < σ := by
  unfold streamSigmaLoGuarded streamSigmaLo
  by_cases h1 : ξacc ≤ 0
  · simp [h1]
  · by_cases h2 : M.subDn 1 (M.sqrtUp ρacc) ≤ 0
    · simp [h1, h2]
    · have h3 : ¬ M.sqrtUp ξacc ≤ 0 :=
        not_le.mpr (lt_of_lt_of_le (Real.sqrt_pos.mpr (not_le.mp h1)) (M.sqrtUp_ge ξacc))
      by_cases h4 : M.divDn (M.subDn 1 (M.sqrtUp ρacc)) (M.sqrtUp ξacc) ≤ 0
      · simp only [h1, h2, h3, h4, ite_false, ite_true, reduceCtorEq, false_iff, not_and, not_lt,
          Option.some.injEq]
        intro h
        rw [← h]
        exact h4
      · simp only [h1, h2, h3, h4, ite_false, Option.some.injEq]
        constructor
        · intro h
          exact ⟨h, h ▸ not_le.mp h4⟩
        · exact fun h => h.1

/-- [CHANGED 2026-12-14, G16 review] The guard is load-bearing: whenever the unguarded conversion
returns a non-positive `σ_lo`, the guarded one is UNRESOLVED. Proved (statement under review). -/
theorem streamSigmaLoGuarded_refuses {ρacc ξacc σ : ℝ}
    (hs : M.streamSigmaLo ρacc ξacc = some σ) (hσ : σ ≤ 0) :
    M.streamSigmaLoGuarded ρacc ξacc = none := by
  rcases h : M.streamSigmaLoGuarded ρacc ξacc with _ | σ'
  · rfl
  · obtain ⟨hs', hpos⟩ := (M.streamSigmaLoGuarded_eq_some_iff ρacc ξacc σ').mp h
    rw [hs] at hs'
    obtain rfl := Option.some.inj hs'
    exact absurd hσ (not_le.mpr hpos)

/-- [CHANGED 2026-12-14, G16 review] **The guarded conversion is sound**: on valid accumulated
squares, a non-refused GUARDED `σ_lo` is STRICTLY POSITIVE, certifies `B` nonsingular, and is a
valid lower bound on its singular values. Proved (statement under review). -/
theorem streamSigmaLoGuarded_sound {n : Type*} [Fintype n] [DecidableEq n] [Nonempty n]
    (B Xh : Matrix n n ℝ) {ρacc ξacc σ : ℝ}
    (hρ : frobSq (Xh * B - 1) ≤ ρacc) (hξ : frobSq Xh ≤ ξacc)
    (hs : M.streamSigmaLoGuarded ρacc ξacc = some σ) :
    0 < σ ∧ IsUnit B.det ∧ ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  obtain ⟨hs', hpos⟩ := (M.streamSigmaLoGuarded_eq_some_iff ρacc ξacc σ).mp hs
  exact ⟨hpos, M.streamSigmaLo_sound B Xh hρ hξ hs'⟩

/-- [CHANGED 2026-12-14, G16 review] **PO-L2a, the complete executable form (stream + GUARDED
conversion)**: `po_l2a_sound`'s stream, converted by the errata-G16-guarded `σ_lo`. A non-refused
`σ_lo` is strictly positive, certifies `B` nonsingular, and `σ_lo ≤ σ_min(B)` — it is therefore
fit to enter BAND's `K := σ_up /up σ_lo` (`band_window`'s `0 < σ_lo`).

CONDITIONAL SCHEMA (PROCESS rule 3): no C++ procedure is covered — there is no rF implementation
at the pin `61aad73a5` — and the per-row readings are hypotheses. Every remaining hypothesis:
* `M : FPModel` — MODEL AXIOM package: RNE binary64, gradual underflow, UNBOUNDED exponent;
  transfers to binary64 only for no-overflow executions under `FpEnvGuard` (FTZ/DAZ cleared).
* `herr` (componentwise `|r̂_jk − (Bᵀẑ_j − e_j)_k| ≤ ê_jk`) — ANALYTIC READING INVARIANT; for the
  concrete serial dots with the diagonal `fl(dot − 1)` it is discharged by `rowResidFl_err`
  (needs the code-checkable cap `m + 1 ≤ 2²⁶` and the analytic `P_jk` reading) — see
  `po_l2a_guarded_concrete`.
* `ha` (`a_j ≥ ‖r̂_j‖`), `hb` (`b_j ≥ ‖ê_j‖`), `hξ` (`ξ_j ≥ ‖ẑ_j‖`) — ANALYTIC READING
  INVARIANTS; the concrete `nrm2_hi` values qualify by `nrm2_sound` (needs finite-double entries
  and a row length `≤ 2²⁶`).
* `hσ` (the guarded conversion returned `some σ`) — CODE-CHECKABLE GUARD: it is exactly the four
  tests `ξ_acc > 0`, numerator `> 0`, `sqrt_up(ξ_acc) > 0`, `σ_lo > 0`, plus (outside the model)
  their finiteness.
* `m ≥ 1` is NOT a hypothesis: `m = 0` makes `hσ` absurd (the empty nucleus is refused, whereas
  other rank paths use the `σ = +∞` convention — the caller must handle it explicitly).
Consistency model: `po_l2a_guarded_consistent` (`G16Models.lean`; the guarded conversion returns
`some σ`, `σ > 0`). Proved (statement under review). -/
theorem po_l2a_guarded_sound {m : ℕ} (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (rh eh : Fin m → Fin m → ℝ) (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (herr : ∀ j k, |rh j k - (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k| ≤ eh j k)
    (ha : ∀ j, vn (rh j) ≤ aρ j) (hb : ∀ j, vn (eh j) ≤ bρ j)
    (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    0 < σ ∧ IsUnit B.det ∧ ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  obtain ⟨hs, hpos⟩ := (M.streamSigmaLoGuarded_eq_some_iff _ _ σ).mp hσ
  exact ⟨hpos, M.po_l2a_sound B Xh rh eh aρ bρ ξr herr ha hb hξ hs⟩

/-! ### Group 16c (item 4). The concrete row residual, diagonal `fl(dot − 1)` included

The design's computed residual row `r̂_j = Bᵀẑ_j − e_j`: off-diagonal entries are plain serial
dots `fl`-summed (`dotFl`); the diagonal entry is `fl(dot − 1)` — the `−1` is one more serial
term, so its error is BK-DOT with `m + 1` terms and absolute sum `Σ|B_lk ẑ_jl| + 1`
(`dotFl_sub_one_err`, group 9's `Ĝ` diagonal). This discharges `herr` for the concrete residual;
the analytic input is the `P_jk` reading. -/

/-- BK-DOT for `fl(dot − 1)` through `e_dot`: the `m + 1`-term bound. Proved (statement under
review). -/
theorem dotFl_sub_one_err_le_eDot {K : ℕ} (hK : K + 1 ≤ 2 ^ 26) (a b : Fin K → ℝ) {P : ℝ}
    (hP : ∑ k, |a k * b k| + 1 ≤ P) :
    |M.fl (M.dotFl a b - 1) - (∑ k, a k * b k - 1)| ≤ M.eDot (K + 1) P := by
  have h1 := M.dotFl_sub_one_err a b hK
  have hγ0 : 0 ≤ M.gammaUp (K + 1) := by
    have hg := (M.gammaUp_bounds hK).1
    have hku := M.nat_mul_u_lt_one hK
    have hku0 : 0 ≤ ((K + 1 : ℕ) : ℝ) * M.u := mul_nonneg (Nat.cast_nonneg _) M.u_pos.le
    have : 0 ≤ M.gam (K + 1) := div_nonneg hku0 (by linarith)
    linarith
  have h2 : M.gammaUp (K + 1) * (∑ k, |a k * b k| + 1) ≤ M.gammaUp (K + 1) * P :=
    mul_le_mul_of_nonneg_left hP hγ0
  have h3 := M.mulUp_ge (M.gammaUp (K + 1)) P
  have h4 := M.addUp_ge (M.mulUp (M.gammaUp (K + 1)) P) (M.fl ((K + 1 : ℕ) * M.η))
  have h5 : M.fl (((K + 1 : ℕ) : ℝ) * M.η) = ((K + 1 : ℕ) : ℝ) * M.η :=
    M.fl_nat_eta (lt_of_le_of_lt hK (by norm_num))
  have h6 : (K : ℝ) * M.η ≤ ((K + 1 : ℕ) : ℝ) * M.η := by
    push_cast
    nlinarith [M.η_pos]
  simp only [eDot]
  linarith

/-- The computed residual entry `r̂_jk` as the design forms it: `fl(dot − 1)` on the diagonal,
the plain serial dot elsewhere (`(Bᵀẑ)_k = Σ_l B_lk ẑ_l`). -/
noncomputable def rowResidFl {m : ℕ} (B : Matrix (Fin m) (Fin m) ℝ) (z : Fin m → ℝ)
    (j k : Fin m) : ℝ :=
  if k = j then M.fl (M.dotFl (fun l => B l k) z - 1) else M.dotFl (fun l => B l k) z

/-- Its componentwise error reading: `E_dot(m + 1, P)` on the diagonal, `E_dot(m, P)` elsewhere. -/
noncomputable def rowResidErr (m : ℕ) (P : ℝ) {mm : ℕ} (j k : Fin mm) : ℝ :=
  if k = j then M.eDot (m + 1) P else M.eDot m P

/-- [CHANGED 2026-12-14, G16 review, item 4] **The concrete residual's componentwise error,
diagonal `−1` rounding included**: for `P_jk ≥ Σ_l |B_lk ẑ_jl|` (`+ 1` on the diagonal) and
`m + 1 ≤ 2²⁶`, `|r̂_jk − (Bᵀẑ_j − e_j)_k| ≤ ê_jk`. Proved (statement under review). -/
theorem rowResidFl_err {m : ℕ} (hm : m + 1 ≤ 2 ^ 26) (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (P : Fin m → Fin m → ℝ)
    (hP : ∀ j k, ∑ l, |B l k * Xh j l| + (if k = j then 1 else 0) ≤ P j k) (j k : Fin m) :
    |M.rowResidFl B (Xh j) j k - (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k| ≤
      M.rowResidErr m (P j k) j k := by
  have he : (Bᵀ *ᵥ Xh j - Pi.single j 1 : Fin m → ℝ) k =
      ∑ l, B l k * Xh j l - (if k = j then 1 else 0) := by
    simp [Matrix.mulVec, dotProduct, Matrix.transpose_apply, Pi.single_apply]
  rw [he]
  by_cases hkj : k = j
  · have hP' := hP j k
    simp only [hkj, ite_true] at hP' ⊢
    simp only [rowResidFl, rowResidErr, ite_true]
    subst hkj
    exact M.dotFl_sub_one_err_le_eDot hm (fun l => B l k) (Xh k) hP'
  · have hP' := hP j k
    simp only [hkj, ite_false, add_zero] at hP' ⊢
    simp only [rowResidFl, rowResidErr, hkj, ite_false, sub_zero]
    exact M.dotFl_err_le_eDot (by omega) (fun l => B l k) (Xh j) hP'

/-- [CHANGED 2026-12-14, G16 review, item 4] **PO-L2a with the concrete residual**: as
`po_l2a_guarded_sound`, with `r̂_j` the design's computed residual row (`rowResidFl`, diagonal
`fl(dot − 1)`) and `ê_j` its BK-DOT reading (`rowResidErr`) — `herr` is DISCHARGED. Remaining
hypotheses: model axioms (`M`); the code-checkable cap `m + 1 ≤ 2²⁶` and the guard outcome `hσ`;
the analytic readings `hP` (`P_jk`, e.g. a `dot_hi`/`sum_abs_hi` value), `ha`, `hb`, `hξ` (the
concrete `nrm2_hi` values qualify by `nrm2_sound`). CONDITIONAL SCHEMA: no C++ procedure is
covered. Consistency model: `po_l2a_guarded_concrete_consistent` (`G16Models.lean`). Proved
(statement under review). -/
theorem po_l2a_guarded_concrete {m : ℕ} (hm : m + 1 ≤ 2 ^ 26) (B Xh : Matrix (Fin m) (Fin m) ℝ)
    (P : Fin m → Fin m → ℝ)
    (hP : ∀ j k, ∑ l, |B l k * Xh j l| + (if k = j then 1 else 0) ≤ P j k)
    (aρ bρ ξr : Fin m → ℝ) {σ : ℝ}
    (ha : ∀ j, vn (fun k => M.rowResidFl B (Xh j) j k) ≤ aρ j)
    (hb : ∀ j, vn (fun k => M.rowResidErr m (P j k) j k) ≤ bρ j)
    (hξ : ∀ j, vn (Xh j) ≤ ξr j)
    (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) :
    0 < σ ∧ IsUnit B.det ∧ ∀ v, σ * vn v ≤ vn (B *ᵥ v) :=
  M.po_l2a_guarded_sound B Xh (fun j k => M.rowResidFl B (Xh j) j k)
    (fun j k => M.rowResidErr m (P j k) j k) aρ bρ ξr (M.rowResidFl_err hm B Xh P hP) ha hb hξ hσ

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
