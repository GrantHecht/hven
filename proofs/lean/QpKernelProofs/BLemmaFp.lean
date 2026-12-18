import QpKernelProofs.FpSigma
import QpKernelProofs.FpEta

/-!
# Group 14i. B-FP (rev8 §5.2): `pivot_body`'s `d_lo_B` is a valid distance lower bound

The shipped `pivot_body` (`rank_certificate.cpp` at `61aad73a5`, lines 379–416) computes, for a
candidate `a` and a face vector `p` against the certified columns `A`:

* `π̂ := fl(aᵀp)` (plain loop), `ν_a := nrm2_hi(a)`, `ν_p := nrm2_hi(p)`;
* `piv_lo := max(0, |π̂| −dn E_dot(n, ν_a ×up ν_p))`;
* `H_hi := nrm2_hi(ĥ) +up (Γ(n) ×up α_F ×up ν_p) +up ((nη) ×up sqrt_up(m))` (`ĥ = fl(Aᵀp)`);
* `c_hi_B := ν_a /up σ_lo`; `d_lo_B := (piv_lo −dn (c_hi_B ×up H_hi)) /dn ν_p`.

`dLoB_sound` proves `d_lo_B ≤ ‖a − Ac‖` for EVERY `c` — Lemma B's executable form — under the
rank hypotheses (`σ_lo` a positive valid lower bound on `σ_min(A)`, `α_F ≥ ‖A‖_F`, entries finite
doubles, `n, m ≤ 2²⁶`), the least-squares normal equation `Aᵀ(a − Ac*) = 0` for some `c*` (as in
`certify_rank_sound`), and the adopted hypothesis `ν_p > 0` (decided 2026-12-14). On `ν_p`: `p = 0` DOES reach
the division (`rank_certificate.cpp:411`) but `ν_p = nrm2_hi(p) > 0` by construction
(`fp_outward.cpp:140`), and with `p = 0` the numerator is negative, so the bound is trivially
valid — accordingly the proof takes `ν_p > 0` as a hypothesis and assumes nothing else about `p`
(`p = 0` lands in the nonpositive-numerator case, where `d_lo_B ≤ 0 ≤ ‖a − Ac‖`).

No accuracy of `p` is assumed. As everywhere in groups 9–14, the theorem covers executions in
which no floating-point operation overflows.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-- Pythagoras' inequality: adding an orthogonal vector cannot shorten. -/
theorem vn_le_of_orth {ι : Type*} [Fintype ι] {u v : ι → ℝ} (h : u ⬝ᵥ v = 0) :
    vn u ≤ vn (u + v) := by
  have hexp : (u + v) ⬝ᵥ (u + v) = u ⬝ᵥ u + 2 * (u ⬝ᵥ v) + v ⬝ᵥ v := by
    rw [add_dotProduct, dotProduct_add, dotProduct_add, dotProduct_comm v u]
    ring
  have hdot : u ⬝ᵥ u ≤ (u + v) ⬝ᵥ (u + v) := by
    rw [hexp, h]
    have := dot_self_nonneg v
    linarith
  show √(u ⬝ᵥ u) ≤ √((u + v) ⬝ᵥ (u + v))
  exact Real.sqrt_le_sqrt hdot

namespace FPModel

variable (M : FPModel) {n m : ℕ}

/-- `piv_lo := max(0, |π̂| −dn E_dot(n, ν_a ×up ν_p))` (`RC.cpp:404`). -/
noncomputable def pivLo (a p : Fin n → ℝ) : ℝ :=
  max 0 (M.subDn |M.dotFl a p| (M.eDot n (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p))))

/-- `H_hi` as `pivot_body` computes it (`RC.cpp:406-408`): `gNoEta` plus the `(nη)·√m` term. -/
noncomputable def hHiB (A : Matrix (Fin n) (Fin m) ℝ) (αF : ℝ) (p : Fin n → ℝ) : ℝ :=
  M.addUp (M.gNoEta A αF p (M.nrm2HiV p)) (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m))

/-- `c_hi_B := ν_a /up σ_lo` (`RC.cpp:410`). -/
noncomputable def cHiB (a : Fin n → ℝ) (σ : ℝ) : ℝ := M.divUp (M.nrm2HiV a) σ

/-- `d_lo_B := (piv_lo −dn (c_hi_B ×up H_hi)) /dn ν_p` (`RC.cpp:411`). -/
noncomputable def dLoB (A : Matrix (Fin n) (Fin m) ℝ) (αF σ : ℝ) (a p : Fin n → ℝ) : ℝ :=
  M.divDn (M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p))) (M.nrm2HiV p)

/-- **B-FP is sound** (rev8 §5.2, `pivot_body` at `61aad73a5`): `d_lo_B ≤ ‖a − Ac‖` for every
`c` — through Lemma B's argument at `σ := σ_lo` with the supplied least-squares solution `c*`
(normal equation `Aᵀ(a − Ac*) = 0`, as in `certify_rank_sound`), BK-DOT for `piv_lo ≤ |aᵀp|`, and
the group 13a `H_hi` bound `‖Aᵀp‖ ≤ H_hi`. The adopted hypothesis `ν_p > 0` holds by construction
in the shipped code (`fp_outward.cpp:140`); nothing else is assumed of `p`, and `p = 0` lands in
the nonpositive-numerator case. Proved (statement under review). -/
theorem dLoB_sound (A : Matrix (Fin n) (Fin m) ℝ) (a p : Fin n → ℝ)
    (ha : ∀ i, M.rep (a i)) (hp : ∀ i, M.rep (p i))
    (hn : n ≤ 2 ^ 26) (hm : m ≤ 2 ^ 26) {σ αF : ℝ} (hσ : 0 < σ)
    (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (hαF : frob A ≤ αF)
    (hνp : 0 < M.nrm2HiV p)
    (cs : Fin m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) :
    ∀ c, M.dLoB A αF σ a p ≤ vn (a - A *ᵥ c) := by
  intro c
  -- ### the computed pieces against their exact targets
  have hνa := M.nrm2HiV_ge a ha hn
  have hνpv := M.nrm2HiV_ge p hp hn
  -- H_hi ≥ ‖Aᵀp‖ ≥ 0
  have hH : vn (Aᵀ *ᵥ p) ≤ M.hHiB A αF p := by
    have h0 := M.hHi_noEta_sound A p hp hn hm hαF
    have hfl : M.fl (n * M.η) = n * M.η :=
      M.fl_nat_eta (lt_of_le_of_lt hn (by norm_num))
    have h1 : 0 ≤ M.mulUp (M.fl (n * M.η)) (M.sqrtUp m) := by
      have h2 := M.mulUp_ge (M.fl (n * M.η)) (M.sqrtUp m)
      have h3 := M.sqrtUp_ge (m : ℝ)
      have h4 : (0 : ℝ) ≤ √(m : ℝ) := Real.sqrt_nonneg _
      have h5 : (0 : ℝ) ≤ (n : ℝ) * M.η :=
        mul_nonneg (Nat.cast_nonneg n) M.η_pos.le
      nlinarith [hfl]
    have h6 := M.addUp_ge (M.gNoEta A αF p (M.nrm2HiV p))
      (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m))
    simp only [hHiB]
    linarith
  have hH0 : 0 ≤ M.hHiB A αF p := (vn_nonneg _).trans hH
  -- c_hi_B ≥ ‖a‖/σ ≥ 0
  have hc : vn a / σ ≤ M.cHiB a σ := by
    have h1 : vn a / σ ≤ M.nrm2HiV a / σ := div_le_div_of_nonneg_right hνa hσ.le
    have h2 := M.divUp_ge (M.nrm2HiV a) σ
    simp only [cHiB]
    linarith
  have hc0 : 0 ≤ M.cHiB a σ := (div_nonneg (vn_nonneg a) hσ.le).trans hc
  -- piv_lo ≤ |aᵀp| (BK-DOT)
  have hdp : a ⬝ᵥ p = ∑ k, a k * p k := rfl
  have herr := M.dotFl_err a p le_rfl hn
  have hT : ∑ k, |a k * p k| ≤ M.mulUp (M.nrm2HiV a) (M.nrm2HiV p) := by
    have h1 : ∑ k, |a k * p k| = (fun k => |a k|) ⬝ᵥ fun k => |p k| := by
      simp [dotProduct, abs_mul]
    have h2 : (fun k => |a k|) ⬝ᵥ (fun k : Fin n => |p k|) ≤ vn a * vn p := by
      have h3 := abs_dot_le (fun k => |a k|) fun k : Fin n => |p k|
      rw [vn_abs, vn_abs] at h3
      exact (le_abs_self _).trans h3
    have h7 : vn a * vn p ≤ M.nrm2HiV a * M.nrm2HiV p :=
      mul_le_mul hνa hνpv (vn_nonneg p) ((vn_nonneg a).trans hνa)
    have h6 := M.mulUp_ge (M.nrm2HiV a) (M.nrm2HiV p)
    rw [h1]
    linarith
  have hΓ0 := M.gammaUp_nonneg hn
  have hSum0 : 0 ≤ ∑ k, |a k * p k| := Finset.sum_nonneg fun _ _ => abs_nonneg _
  have heDot : M.gammaUp n * (∑ k, |a k * p k|) + n * M.η ≤
      M.eDot n (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p)) := by
    have hfl : M.fl (n * M.η) = n * M.η :=
      M.fl_nat_eta (lt_of_le_of_lt hn (by norm_num))
    have h8 := M.mulUp_ge (M.gammaUp n) (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p))
    have h9 := M.addUp_ge (M.mulUp (M.gammaUp n) (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p)))
      (M.fl (n * M.η))
    have h10 : M.gammaUp n * (∑ k, |a k * p k|) ≤
        M.gammaUp n * M.mulUp (M.nrm2HiV a) (M.nrm2HiV p) :=
      mul_le_mul_of_nonneg_left hT hΓ0
    simp only [eDot]
    linarith [hfl, h8, h9, h10]
  have heD0 : 0 ≤ M.eDot n (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p)) := by
    have h5 : (0 : ℝ) ≤ (n : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg n) M.η_pos.le
    nlinarith [heDot, mul_nonneg hΓ0 hSum0]
  have hpiv : M.pivLo a p ≤ |a ⬝ᵥ p| := by
    have h11 : |M.dotFl a p| - |∑ k, a k * p k| ≤ |M.dotFl a p - ∑ k, a k * p k| :=
      abs_sub_abs_le_abs_sub _ _
    have h12 := M.subDn_le |M.dotFl a p| (M.eDot n (M.mulUp (M.nrm2HiV a) (M.nrm2HiV p)))
    simp only [pivLo]
    rw [max_le_iff, hdp]
    exact ⟨abs_nonneg _, by linarith⟩
  -- the FP numerator against the exact Lemma B numerator
  have hprod : vn a / σ * vn (Aᵀ *ᵥ p) ≤ M.mulUp (M.cHiB a σ) (M.hHiB A αF p) := by
    have h1 : vn a / σ * vn (Aᵀ *ᵥ p) ≤ M.cHiB a σ * M.hHiB A αF p :=
      mul_le_mul hc hH (vn_nonneg _) hc0
    exact h1.trans (M.mulUp_ge _ _)
  have hprod0 : 0 ≤ M.mulUp (M.cHiB a σ) (M.hHiB A αF p) :=
    (mul_nonneg (div_nonneg (vn_nonneg a) hσ.le) (vn_nonneg _)).trans hprod
  have hnum := M.subDn_le (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p))
  -- ### Lemma B's exact argument with the supplied least-squares solution
  have horth : ∀ x : Fin m → ℝ, (a - A *ᵥ cs) ⬝ᵥ (A *ᵥ x) = 0 := fun x => by
    rw [dotProduct_mulVec, ← mulVec_transpose, hcs, zero_dotProduct]
  -- ‖Acs‖ ≤ ‖a‖, hence ‖cs‖ ≤ ‖a‖/σ
  have hAcs : vn (A *ᵥ cs) ≤ vn a := by
    have h1 : (A *ᵥ cs) ⬝ᵥ (a - A *ᵥ cs) = 0 := by
      rw [dotProduct_comm]
      exact horth cs
    have h2 := vn_le_of_orth h1
    rw [show A *ᵥ cs + (a - A *ᵥ cs) = a by abel] at h2
    exact h2
  have hcsn : vn cs ≤ vn a / σ := by
    rw [le_div_iff₀ hσ]
    have h1 := hσA cs
    calc vn cs * σ = σ * vn cs := mul_comm _ _
      _ ≤ vn (A *ᵥ cs) := h1
      _ ≤ vn a := hAcs
  -- the minimizer property: ‖a − Acs‖ ≤ ‖a − Ac‖
  have hmin : vn (a - A *ᵥ cs) ≤ vn (a - A *ᵥ c) := by
    have h1 := vn_le_of_orth (horth (cs - c))
    rw [show a - A *ᵥ cs + A *ᵥ (cs - c) = a - A *ᵥ c by rw [mulVec_sub]; abel] at h1
    exact h1
  -- Lemma B's numerator bound: |aᵀp| ≤ ‖a − Acs‖‖p‖ + (‖a‖/σ)‖Aᵀp‖
  have hkey : |a ⬝ᵥ p| ≤ vn (a - A *ᵥ cs) * vn p + vn a / σ * vn (Aᵀ *ᵥ p) := by
    have hsplit : a ⬝ᵥ p = (a - A *ᵥ cs) ⬝ᵥ p + cs ⬝ᵥ (Aᵀ *ᵥ p) := by
      rw [dotProduct_mulVec, vecMul_transpose, sub_dotProduct]
      ring
    have h1 : |(a - A *ᵥ cs) ⬝ᵥ p| ≤ vn (a - A *ᵥ cs) * vn p := abs_dot_le _ _
    have h2 : |cs ⬝ᵥ (Aᵀ *ᵥ p)| ≤ vn cs * vn (Aᵀ *ᵥ p) := abs_dot_le _ _
    have h3 : vn cs * vn (Aᵀ *ᵥ p) ≤ vn a / σ * vn (Aᵀ *ᵥ p) :=
      mul_le_mul_of_nonneg_right hcsn (vn_nonneg _)
    calc |a ⬝ᵥ p| = |(a - A *ᵥ cs) ⬝ᵥ p + cs ⬝ᵥ (Aᵀ *ᵥ p)| := by rw [← hsplit]
      _ ≤ |(a - A *ᵥ cs) ⬝ᵥ p| + |cs ⬝ᵥ (Aᵀ *ᵥ p)| := abs_add_le _ _
      _ ≤ vn (a - A *ᵥ cs) * vn p + vn a / σ * vn (Aᵀ *ᵥ p) := by linarith
  -- ### combine, splitting on the sign of the FP numerator
  have hdiv := M.divDn_le (M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)))
    (M.nrm2HiV p)
  rcases le_or_gt (M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p))) 0 with
    hle | hgt
  · -- nonpositive numerator: the bound is ≤ 0, trivially below any distance
    have h1 : M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)) / M.nrm2HiV p ≤
        0 / M.nrm2HiV p := div_le_div_of_nonneg_right hle hνp.le
    rw [zero_div] at h1
    simp only [dLoB]
    exact le_trans (by linarith) (vn_nonneg _)
  · -- positive numerator: it forces |aᵀp| > 0, hence p ≠ 0, and the full chain applies
    have hpl : 0 < M.pivLo a p := by linarith
    have hvp : 0 < vn p := by
      rcases (vn_nonneg p).lt_or_eq with h | h
      · exact h
      · exfalso
        have hp0 : p = 0 := vn_eq_zero.mp h.symm
        have hap0 : |a ⬝ᵥ p| = 0 := by rw [hp0, dotProduct_zero, abs_zero]
        linarith
    have hnum_ex : M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)) ≤
        |a ⬝ᵥ p| - vn a / σ * vn (Aᵀ *ᵥ p) := by linarith
    have h1 : M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)) / M.nrm2HiV p ≤
        M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)) / vn p :=
      div_le_div_of_nonneg_left hgt.le hvp hνpv
    have h2 : M.subDn (M.pivLo a p) (M.mulUp (M.cHiB a σ) (M.hHiB A αF p)) / vn p ≤
        (|a ⬝ᵥ p| - vn a / σ * vn (Aᵀ *ᵥ p)) / vn p :=
      div_le_div_of_nonneg_right hnum_ex hvp.le
    have h3 : (|a ⬝ᵥ p| - vn a / σ * vn (Aᵀ *ᵥ p)) / vn p ≤ vn (a - A *ᵥ cs) := by
      rw [div_le_iff₀ hvp]
      linarith
    simp only [dLoB]
    linarith

end FPModel

end QpKernelProofs
