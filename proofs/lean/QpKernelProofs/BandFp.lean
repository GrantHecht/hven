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

/-! ### Group 16a. PO-L2a-INV: the streaming invariant, and the complete PO-L2a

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
  as in groups 9 and 14i).
* `po_l2a_sound`: the COMPLETE executable PO-L2a — stream + conversion in ONE theorem —
  composing the invariant with `streamSigmaLo_sound` (group 14g's final conversion).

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

/-- **PO-L2a, COMPLETE (stream + conversion)**: per accepted row `j`, the code computes the
residual `r̂_j` (componentwise `fl` dots, BK-DOT error `≤ ê_j`), reads `a_j ≥ ‖r̂_j‖`,
`b_j ≥ ‖ê_j‖` and `ξ_j ≥ ‖ẑ_j‖` (the concrete `nrm2_hi` values qualify by `nrm2_sound`;
`dotFl_err`/`eDot_ge` give the componentwise error for the concrete dots), streams
`ρ_acc := Σup_j (a_j +up b_j)²up` and `ξ_acc := Σup_j ξ_j²up`, and converts by group 14g's
guarded `σ_lo`. A non-refused `σ_lo` certifies `B` nonsingular and `σ_lo ≤ σ_min(B)`. Nothing is
assumed about how the accepted rows were produced (the refinement loop is invisible), and no
sign or size is assumed of any reading. Proved (statement under review). -/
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
