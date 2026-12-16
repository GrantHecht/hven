import QpKernelProofs.FpRank

/-!
# Group 13a. The five dropped-`η` verdicts: which absolute underflow terms soundness needs

Code: `origin/qp-kernel` @ `61aad73a5`, `src/qp/kernel/rank_certificate.cpp` (`RC.cpp:L`).
Five underflow terms survive every oracle test when dropped (mutants `R-er-eta`, `R-G-eta`,
`B-H-eta`, `S-eB-eta`, `S-eG-eta`). Each mutant is modelled as the code with that term AND the
`add_up` that adds it deleted, every other operation unchanged. For each, this file proves the
soundness statement of the module without the term (REMOVABLE), or for `S-eB-eta` for DEFINED
certificates only.

The tools:
1. the gap lemma `k(k+1)u²/4 ≤ Γ(k) − θ_k` (`gap`), from the second-order bound
   `(1 + u)^k ≤ 1 + ku + k(k−1)/2·u²(1 + u)^k` (`pow_quad`);
2. the floor `√(s + Nη) ≤ nrm2_hi(s, N)` for `s ≥ 0` (`nrm2Hi_floor`);
3. per-entry errors in `θ` rather than `Γ` (`dotFl_err_θ`, `dotFl_sub_one_err_θ`, `rhatF_err_θ`):
   `|ŝ − s| ≤ θ_K·Σ|p| + (1 + θ_K)·Kη/2`, the form `flSum_abs` proves before it is loosened to
   `Γ(K)·Σ|p| + Kη`;
4. for `S-eB-eta`: if `α_F·ξ_F` is tiny then `B̂` is tiny, `Ĝ_kk = fl(dot − 1)` has magnitude
   `≥ (1 − δ)(1 − u)`, and `g_F + e_G ≥ 1 + nu − δ ≥ 1`: the certificate is undefined.

Numbers: `u = 2⁻⁵³`, `η = 2⁻¹⁰⁷⁴ = u²·2⁻⁹⁶⁸`, `√η = 2⁻⁵³⁷`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

namespace FPModel

variable (M : FPModel)

/-! ### Numbers -/

theorem η_eq_u_sq : M.η = M.u ^ 2 * (1 / 2) ^ 968 := by
  rw [M.hη, M.hu, ← pow_mul, ← pow_add]

theorem sqrt_η : √M.η = (1 / 2) ^ 537 := by
  rw [M.hη, show (1074 : ℕ) = 537 * 2 by norm_num, pow_mul, Real.sqrt_sq (by positivity)]

theorem u_sq_eq : M.u ^ 2 = (1 / 2) ^ 106 := by rw [M.hu, ← pow_mul]

/-! ### 1. The gap lemma -/

/-- `(1 + u)^k ≤ 1 + ku + k(k−1)/2·u²·(1 + u)^k`. -/
theorem pow_quad (k : ℕ) :
    (1 + M.u) ^ k ≤ 1 + k * M.u + (k * (k - 1) / 2) * M.u ^ 2 * (1 + M.u) ^ k := by
  have hu := M.u_pos
  induction k with
  | zero => simp
  | succ k ih =>
    set P := (1 + M.u) ^ k
    have hP : 1 ≤ P := one_le_pow₀ (by linarith)
    have h1 := mul_le_mul_of_nonneg_right ih (by linarith : (0 : ℝ) ≤ 1 + M.u)
    have hk0 : (0 : ℝ) ≤ k := Nat.cast_nonneg k
    have key : (1 + ((k + 1 : ℕ) : ℝ) * M.u +
        (((k + 1 : ℕ) : ℝ) * (((k + 1 : ℕ) : ℝ) - 1) / 2) * M.u ^ 2 * (P * (1 + M.u))) -
        (1 + k * M.u + (k * (k - 1) / 2) * M.u ^ 2 * P) * (1 + M.u) =
        k * M.u ^ 2 * (P * (1 + M.u) - 1) := by push_cast; ring
    have hnn : 0 ≤ (k : ℝ) * M.u ^ 2 * (P * (1 + M.u) - 1) :=
      mul_nonneg (mul_nonneg hk0 (sq_nonneg _)) (by nlinarith)
    rw [pow_succ]
    linarith

/-- **The gap lemma**: `k(k+1)u²/4 ≤ Γ(k) − θ_k` for `1 ≤ k ≤ 2²⁶`. Proved (statement under
review). -/
theorem gap {k : ℕ} (hk1 : 1 ≤ k) (hk : k ≤ 2 ^ 26) :
    (k : ℝ) * (k + 1) * M.u ^ 2 / 4 ≤ M.gammaUp k - M.θ k := by
  have hu := M.u_pos
  have hK := M.nat_mul_u_lt_one hk
  have hku := M.ku_le hk
  obtain ⟨hg, hg20⟩ := M.gammaUp_bounds hk
  have hθ := M.θ_le_gam hK
  have hθ1 : M.θ k ≤ 1 / 2 := hθ.trans (hg.trans (hg20.trans (by norm_num)))
  have hk0 : (1 : ℝ) ≤ k := by exact_mod_cast hk1
  have hku0 : 0 ≤ (k : ℝ) * M.u := by positivity
  have hgam : (k : ℝ) * M.u + ((k : ℝ) * M.u) ^ 2 ≤ M.gam k := by
    simp only [gam]; rw [le_div_iff₀ (by linarith)]
    nlinarith [pow_nonneg hku0 3]
  have hq := M.pow_quad k
  have hθq : M.θ k ≤ k * M.u + (k * (k - 1) / 2) * M.u ^ 2 * (1 + M.θ k) := by
    have e : 1 + M.θ k = (1 + M.u) ^ k := by simp only [θ]; ring
    rw [e]; simp only [θ]; linarith
  have hc : 0 ≤ (k : ℝ) * (k - 1) / 2 * M.u ^ 2 := by
    have : 0 ≤ (k : ℝ) - 1 := by linarith
    positivity
  have h3 := mul_le_mul_of_nonneg_left (show 1 + M.θ k ≤ 3 / 2 by linarith) hc
  nlinarith

theorem gap_nonneg {k : ℕ} (hk : k ≤ 2 ^ 26) : M.θ k ≤ M.gammaUp k :=
  (M.θ_le_gam (M.nat_mul_u_lt_one hk)).trans (M.gammaUp_bounds hk).1

theorem θ_le_half {k : ℕ} (hk : k ≤ 2 ^ 26) : M.θ k ≤ 1 / 2 :=
  (M.gap_nonneg hk).trans ((M.gammaUp_bounds hk).2.trans (by norm_num))

/-! ### 2. The `nrm2_hi` floor -/

/-- **The floor**: `√(s + Nη) ≤ nrm2_hi(s, N)` for `s ≥ 0` and `N ≤ 2²⁶`. Proved (statement under
review). -/
theorem nrm2Hi_floor {N : ℕ} (hN : N ≤ 2 ^ 26) {s : ℝ} (hs : 0 ≤ s) :
    √(s + N * M.η) ≤ M.nrm2Hi s N := by
  obtain ⟨hD0, hD⟩ := M.denom_hi hN
  have hΓ0 := M.gammaUp_nonneg hN
  have hN53 : N < 2 ^ 53 := lt_of_le_of_lt hN (by norm_num)
  have hA : s + N * M.η ≤ M.addUp s (M.fl (N * M.η)) := by
    rw [M.fl_nat_eta hN53]; exact M.addUp_ge _ _
  have hA0 : 0 ≤ s + N * M.η := by have := M.η_pos; positivity
  have hAD : M.addUp s (M.fl (N * M.η)) ≤
      M.addUp s (M.fl (N * M.η)) / M.subDn 1 (M.gammaUp N) := by
    rw [le_div_iff₀ hD0]; nlinarith
  simp only [nrm2Hi]
  exact (Real.sqrt_le_sqrt (hA.trans (hAD.trans (M.divUp_ge _ _)))).trans (M.sqrtUp_ge _)

theorem sumSquares_nonneg (xs : List ℝ) : 0 ≤ M.sumSquares xs :=
  M.flSumFrom_nonneg_of _ (by
    intro q hq; obtain ⟨v, _, rfl⟩ := List.mem_map.mp hq
    exact M.fl_nonneg_of_nonneg _ (mul_self_nonneg v))

/-- The floor of a stored vector's `nrm2_hi`: `√(Nη) ≤ nrm2_hi(x)`. -/
theorem nrm2HiV_floor {N : ℕ} (x : Fin N → ℝ) (hN : N ≤ 2 ^ 26) : √(N * M.η) ≤ M.nrm2HiV x := by
  have h := M.nrm2Hi_floor hN (M.sumSquares_nonneg (List.ofFn x))
  exact (Real.sqrt_le_sqrt (by linarith [M.sumSquares_nonneg (List.ofFn x)])).trans h

/-! ### 3. Per-entry errors in `θ` -/

theorem dotFl_err_θ {K : ℕ} (a b : Fin K → ℝ) :
    |M.dotFl a b - ∑ k, a k * b k| ≤
      M.θ K * ∑ k, |a k * b k| + (1 + M.θ K) * (K * (M.η / 2)) := by
  let L := List.ofFn fun k : Fin K => (a k * b k, M.fl (a k * b k), M.η / 2)
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    obtain ⟨k, rfl⟩ := List.mem_ofFn.mp ht
    exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have h := M.flSum_abs L hL
  have e1 : (L.map fun t => t.2.1) = List.ofFn fun k => M.fl (a k * b k) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have e2 : (L.map fun t => t.1).sum = ∑ k, a k * b k := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e3 : (L.map fun t => |t.1|).sum = ∑ k, |a k * b k| := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e4 : (L.map fun t => t.2.2).sum = K * (M.η / 2) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = K := by simp [L]
  rw [e1, e2, e3, e4, hlen] at h
  exact h

theorem dotFl_sub_one_err_θ {K : ℕ} (a b : Fin K → ℝ) :
    |M.fl (M.dotFl a b - 1) - (∑ k, a k * b k - 1)| ≤
      M.θ (K + 1) * (∑ k, |a k * b k| + 1) + (1 + M.θ (K + 1)) * (K * (M.η / 2)) := by
  let L := (List.ofFn fun k : Fin K => (a k * b k, M.fl (a k * b k), M.η / 2)) ++
    [((-1 : ℝ), (-1 : ℝ), (0 : ℝ))]
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    rcases List.mem_append.mp ht with ht | ht
    · obtain ⟨k, rfl⟩ := List.mem_ofFn.mp ht
      exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
    · simp only [List.mem_singleton] at ht; subst ht
      exact ⟨M.rep_neg 1 M.rep_one, by simp [M.u_pos.le], le_rfl⟩
  have h := M.flSum_abs L hL
  have e1 : M.flSumFrom 0 (L.map fun t => t.2.1) = M.fl (M.dotFl a b - 1) := by
    simp only [L, List.map_append, flSumFrom_append, dotFl, List.map_ofFn, Function.comp_def]
    simp [sub_eq_add_neg]
  have e2 : (L.map fun t => t.1).sum = ∑ k, a k * b k - 1 := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn, sub_eq_add_neg]
  have e3 : (L.map fun t => |t.1|).sum = ∑ k, |a k * b k| + 1 := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e4 : (L.map fun t => t.2.2).sum = K * (M.η / 2) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = K + 1 := by simp [L]
  rw [e1, e2, e3, e4, hlen] at h
  exact h

theorem rhatF_err_θ {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (i : Fin n) :
    |M.rhatF A a c i - (a - A *ᵥ c) i| ≤
      M.θ (m + 1) * (|a i| + ∑ k, |A i k * c k|) + (1 + M.θ (m + 1)) * (m * (M.η / 2)) := by
  let L := (a i, a i, (0 : ℝ)) ::
    List.ofFn fun k : Fin m => (-(A i k * c k), -M.fl (A i k * c k), M.η / 2)
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    rcases List.mem_cons.mp ht with rfl | ht
    · exact ⟨ha i, by simpa using mul_nonneg M.u_pos.le (abs_nonneg (a i)), le_rfl⟩
    · obtain ⟨k, rfl⟩ := List.mem_ofFn.mp ht
      refine ⟨M.rep_neg _ (M.fl_rep _), ?_, by linarith [M.η_pos]⟩
      have := M.fl_err (A i k * c k)
      simp only [abs_neg]
      rw [show -M.fl (A i k * c k) - -(A i k * c k) = -(M.fl (A i k * c k) - A i k * c k) by ring,
        abs_neg]
      exact this
  have h := M.flSum_abs L hL
  have e1 : M.flSumFrom 0 (L.map fun t => t.2.1) = M.rhatF A a c i := by
    simp only [L, List.map_cons, rhatF, List.map_ofFn, Function.comp_def]
    exact M.flSumFrom_zero_cons _ (ha i) _
  have e2 : (L.map fun t => t.1).sum = (a - A *ᵥ c) i := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn, mulVec, dotProduct, sub_eq_add_neg,
      Finset.sum_neg_distrib]
  have e3 : (L.map fun t => |t.1|).sum = |a i| + ∑ k, |A i k * c k| := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e4 : (L.map fun t => t.2.2).sum = m * (M.η / 2) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = m + 1 := by simp [L]
  rw [e1, e2, e3, e4, hlen] at h
  exact h


/-! ### Small-number facts -/

set_option linter.constructorNameAsVariable false in
theorem sqrt_η_le_u_sq : 2 * √M.η ≤ M.u ^ 2 := by
  have e : (1 / 2 : ℝ) ^ 537 = (1 / 2) ^ 106 * (1 / 2) ^ 431 := by rw [← pow_add]
  rw [M.sqrt_η, M.u_sq_eq, e]
  have h1 : (1 / 2 : ℝ) ^ 431 ≤ 1 / 2 := pow_le_of_le_one (by norm_num) (by norm_num) (by norm_num)
  have h2 : (0 : ℝ) < (1 / 2) ^ 106 := by positivity
  have h3 := mul_le_mul_of_nonneg_left h1 h2.le
  generalize (1 / 2 : ℝ) ^ 106 = a at *
  generalize (1 / 2 : ℝ) ^ 431 = b at *
  linarith

theorem η_eq_sqrt_mul : M.η = √M.η * √M.η := (Real.mul_self_sqrt M.η_pos.le).symm

/-! ### 4a. `R-er-eta`: `e_r` without `(mη)·sqrt_up(n)` (`RC.cpp:317-318`) -/

section Rank

variable {n m : ℕ}

/-- The mutant `e_r`: `Γ(m+1) ×up (ν_a +up κ_A ×up c₁)`, the `+up ((mη) ×up sqrt_up(n))` deleted. -/
noncomputable def eRNoEta (κ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.mulUp (M.gammaUp (m + 1)) (M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn c))))

/-- **`R-er-eta` is REMOVABLE**: `‖(a − Aĉ) − r̂‖ ≤ e_r` holds without the `mη√n` term, for every
input (no case split: `ν_a ≥ √(nη)` and the gap `Γ(m+1) − θ_{m+1}` cover it). Hypotheses as
`certify_rank_sound`. Proved (statement under review). -/
theorem rhat_err_le_eRNoEta (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hc : ∀ k, M.rep (c k)) (hn : n ≤ 2 ^ 26) (hm : m + 1 ≤ 2 ^ 26)
    {κ : ℝ} (hκ0 : 0 ≤ κ) (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ) :
    vn ((a - A *ᵥ c) - M.rhatF A a c) ≤ M.eRNoEta κ a c := by
  have hm' : m ≤ 2 ^ 26 := by omega
  set θ := M.θ (m + 1)
  set Γ := M.gammaUp (m + 1)
  have hθ0 : 0 ≤ θ := M.θ_nonneg _
  have hθ1 : θ ≤ 1 / 2 := M.θ_le_half hm
  have hgap : ((m + 1 : ℕ) : ℝ) * ((m + 1 : ℕ) + 1) * M.u ^ 2 / 4 ≤ Γ - θ :=
    M.gap (k := m + 1) (by omega) hm
  have hη := M.η_pos
  set e : ℝ := (1 + θ) * (m * (M.η / 2))
  have he : 0 ≤ e := by positivity
  set U : Fin n → ℝ := fun i => |a i| + ∑ k, |A i k * c k|
  have h1 : vn ((a - A *ᵥ c) - M.rhatF A a c) ≤ vn (θ • U + fun _ => e) := by
    apply vn_le_of_abs_le
    intro i
    have := M.rhatF_err_θ A a c ha i
    rw [abs_sub_comm] at this
    simpa [U, e] using this
  have h2 : vn (θ • U + fun _ => e) ≤ θ * vn U + e * √n := by
    refine (vn_add_le _ _).trans ?_
    rw [vn_smul, abs_of_nonneg hθ0, vn_const _ he, Fintype.card_fin]
  have hU : U = (fun i => |a i|) + ∑ k, |c k| • fun i => |A i k| := by
    funext i
    simp [U, Finset.sum_apply, abs_mul, mul_comm]
  have h3 : vn U ≤ vn a + κ * ∑ k, |c k| := by
    rw [hU]
    refine (vn_add_le _ _).trans ?_
    rw [vn_abs]
    have : vn (∑ k, |c k| • fun i => |A i k|) ≤ ∑ k, |c k| * κ := by
      refine (vn_sum_le _ _).trans (Finset.sum_le_sum fun k _ => ?_)
      rw [vn_smul, abs_abs, vn_abs]
      exact mul_le_mul_of_nonneg_left (by simpa [vn, dotProduct] using hκ k) (abs_nonneg _)
    rw [Finset.mul_sum]
    have e' : ∑ k, |c k| * κ = ∑ k, κ * |c k| := Finset.sum_congr rfl fun _ _ => mul_comm _ _
    linarith
  -- the computed factor Q
  set Q := M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn c)))
  have hc1 := M.sumAbsHi_ge' c hc hm'
  have hc10 : 0 ≤ ∑ k, |c k| := Finset.sum_nonneg fun _ _ => abs_nonneg _
  have hmul := M.mulUp_ge κ (M.sumAbsHi (List.ofFn c))
  have hQ1 : M.nrm2HiV a + κ * ∑ k, |c k| ≤ Q := by
    have := M.addUp_ge (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn c)))
    nlinarith [mul_le_mul_of_nonneg_left hc1 hκ0]
  have hνa := M.nrm2HiV_ge a ha hn
  have hfloor := M.nrm2HiV_floor a hn
  have hκc : 0 ≤ κ * ∑ k, |c k| := mul_nonneg hκ0 hc10
  have hQU : vn U ≤ Q := by linarith
  have hQf : √(n * M.η) ≤ Q := by linarith
  have hΓθ : θ ≤ Γ := M.gap_nonneg hm
  have hout : Γ * Q ≤ M.eRNoEta κ a c := M.mulUp_ge _ _
  -- (Γ − θ)·√(nη) ≥ e·√n
  have hsq : √(n * M.η) = √n * √M.η := Real.sqrt_mul (Nat.cast_nonneg n) _
  have hsη := M.sqrt_η_le_u_sq
  have hsη0 : 0 ≤ √M.η := Real.sqrt_nonneg _
  have hkey : e ≤ (Γ - θ) * √M.η := by
    have hm0 : (0 : ℝ) ≤ m := Nat.cast_nonneg m
    have h3m : 3 * (m : ℝ) * √M.η ≤ ((m + 1 : ℕ) : ℝ) * ((m + 1 : ℕ) + 1) * M.u ^ 2 := by
      push_cast
      nlinarith [mul_le_mul_of_nonneg_left hsη hm0, mul_nonneg (sq_nonneg (m : ℝ)) (sq_nonneg M.u),
        mul_nonneg hm0 (sq_nonneg M.u), sq_nonneg M.u]
    have he1 : e ≤ 3 / 4 * m * M.η := by
      simp only [e]
      nlinarith [mul_le_mul_of_nonneg_right (show 1 + θ ≤ 3 / 2 by linarith)
        (show 0 ≤ (m : ℝ) * (M.η / 2) by positivity)]
    have he2 : 3 / 4 * m * M.η ≤ (Γ - θ) * √M.η := by
      have hηs := M.η_eq_sqrt_mul
      set s := √M.η
      rw [hηs]
      nlinarith [mul_le_mul_of_nonneg_right hgap hsη0, mul_le_mul_of_nonneg_right h3m hsη0]
    linarith
  have hn0 : 0 ≤ √(n : ℝ) := Real.sqrt_nonneg _
  have hfin : e * √n ≤ (Γ - θ) * Q := by
    calc e * √n ≤ (Γ - θ) * √M.η * √n := mul_le_mul_of_nonneg_right hkey hn0
      _ = (Γ - θ) * √(n * M.η) := by rw [hsq]; ring
      _ ≤ (Γ - θ) * Q := mul_le_mul_of_nonneg_left hQf (by linarith)
  have hθU : θ * vn U ≤ θ * Q := mul_le_mul_of_nonneg_left hQU hθ0
  nlinarith

/-! ### 4b. `R-G-eta`, `B-H-eta`: `G_hi`, `H_hi` without `(nη)·sqrt_up(m)` -/

/-- `ĥ_k = fl(Σ_i A_ik p_i)` (`RC.cpp:300-305` with `p = r̂`; `RC.cpp:394-399` with `p` the
direction). -/
noncomputable def hhatF (A : Matrix (Fin n) (Fin m) ℝ) (p : Fin n → ℝ) : Fin m → ℝ :=
  fun k => M.dotFl (fun i => A i k) p

/-- The mutant `G_hi`/`H_hi`: `nrm2_hi(ĥ) +up (Γ(n) ×up α_F ×up ρ)`, the
`+up ((nη) ×up sqrt_up(m))` deleted (`RC.cpp:320-322`, `RC.cpp:406-408`). -/
noncomputable def gNoEta (A : Matrix (Fin n) (Fin m) ℝ) (αF : ℝ) (p : Fin n → ℝ) (ρ : ℝ) : ℝ :=
  M.addUp (M.nrm2HiV (M.hhatF A p)) (M.mulUp (M.mulUp (M.gammaUp n) αF) ρ)

theorem hhatF_vn_err_θ (A : Matrix (Fin n) (Fin m) ℝ) (p : Fin n → ℝ) {αF : ℝ}
    (hαF : frob A ≤ αF) :
    vn (Aᵀ *ᵥ p - M.hhatF A p) ≤ M.θ n * αF * vn p + (1 + M.θ n) * (n * (M.η / 2)) * √m := by
  set θ := M.θ n
  have hθ : 0 ≤ θ := M.θ_nonneg n
  set e : ℝ := (1 + θ) * (n * (M.η / 2))
  have he : 0 ≤ e := by have := M.η_pos; positivity
  set Ab : Matrix (Fin m) (Fin n) ℝ := Matrix.of fun k i => |A i k|
  set pb : Fin n → ℝ := fun i => |p i|
  have h1 : vn (Aᵀ *ᵥ p - M.hhatF A p) ≤ vn (θ • (Ab *ᵥ pb) + fun _ => e) := by
    apply vn_le_of_abs_le
    intro k
    have := M.dotFl_err_θ (fun i => A i k) p
    have e2 : (Aᵀ *ᵥ p) k = ∑ i, A i k * p i := by simp [mulVec, dotProduct]
    have e3 : (θ • (Ab *ᵥ pb) + (fun _ => e : Fin m → ℝ)) k = θ * ∑ i, |A i k * p i| + e := by
      simp only [Pi.add_apply, Pi.smul_apply, smul_eq_mul, Ab, pb, mulVec, dotProduct,
        Matrix.of_apply, abs_mul]
    have e4 : M.hhatF A p k = M.dotFl (fun i => A i k) p := rfl
    rw [Pi.sub_apply, abs_sub_comm, e2, e3, e4]
    exact this
  have hfrob : frob Ab = frob A := by
    simp only [frob, frobSq, Ab, Matrix.of_apply, sq_abs]
    rw [Finset.sum_comm]
  have h2 : vn (Ab *ᵥ pb) ≤ αF * vn p := by
    have := vn_mulVec_le Ab pb
    rw [hfrob, show pb = fun i => |p i| from rfl, vn_abs] at this
    exact this.trans (mul_le_mul_of_nonneg_right hαF (vn_nonneg _))
  refine h1.trans ((vn_add_le _ _).trans ?_)
  rw [vn_smul, abs_of_nonneg hθ, vn_const _ he, Fintype.card_fin]
  nlinarith [mul_le_mul_of_nonneg_left h2 hθ]

/-- **The `G_hi`/`H_hi` bound without the `nη√m` term**: for any vector `p` with `‖p‖ ≤ ρ` and
`α_F ≥ ‖A‖_F`, `‖Aᵀp‖ ≤ nrm2_hi(ĥ) +up Γ(n) ×up α_F ×up ρ`. Case split: either the gap
`(Γ(n) − θ_n)·α_F·ρ` covers the underflow term, or `α_F·ρ < 2η√m/u² ≤ √(mη) ≤ nrm2_hi(ĥ)` (the
floor). Proved (statement under review). -/
theorem vn_AT_le_gNoEta (A : Matrix (Fin n) (Fin m) ℝ) (p : Fin n → ℝ) (hn : n ≤ 2 ^ 26)
    (hm : m ≤ 2 ^ 26) {αF ρ : ℝ} (hαF : frob A ≤ αF) (hρ : vn p ≤ ρ) :
    vn (Aᵀ *ᵥ p) ≤ M.gNoEta A αF p ρ := by
  set θ := M.θ n
  set Γ := M.gammaUp n
  set h := M.hhatF A p
  have hθ0 : 0 ≤ θ := M.θ_nonneg n
  have hθ1 : θ ≤ 1 / 2 := M.θ_le_half hn
  have hΓθ : θ ≤ Γ := M.gap_nonneg hn
  have hη := M.η_pos
  have hα0 : 0 ≤ αF := (frob_nonneg A).trans hαF
  have hρ0 : 0 ≤ ρ := (vn_nonneg p).trans hρ
  set e : ℝ := (1 + θ) * (n * (M.η / 2)) * √m
  have herr : vn (Aᵀ *ᵥ p - h) ≤ θ * αF * vn p + e := M.hhatF_vn_err_θ A p hαF
  have htri : vn (Aᵀ *ᵥ p) ≤ vn h + vn (Aᵀ *ᵥ p - h) := by
    have := vn_add_le h (Aᵀ *ᵥ p - h); rwa [add_sub_cancel] at this
  have hhrep : ∀ k, M.rep (h k) := fun k => M.flSumFrom_rep _ _ M.rep_zero
  have hhv := M.nrm2HiV_ge h hhrep hm
  have hm1 := M.mulUp_ge (M.gammaUp n) αF
  have hm1' : 0 ≤ M.mulUp (M.gammaUp n) αF := (mul_nonneg (M.gammaUp_nonneg hn) hα0).trans hm1
  have hm2 := M.mulUp_ge (M.mulUp (M.gammaUp n) αF) ρ
  have hm3 : Γ * αF * ρ ≤ M.mulUp (M.mulUp (M.gammaUp n) αF) ρ :=
    (mul_le_mul_of_nonneg_right hm1 hρ0).trans hm2
  have hadd := M.addUp_ge (M.nrm2HiV h) (M.mulUp (M.mulUp (M.gammaUp n) αF) ρ)
  have hG : M.nrm2HiV h + Γ * αF * ρ ≤ M.gNoEta A αF p ρ := by
    simp only [gNoEta]; linarith
  have hθαp : θ * αF * vn p ≤ θ * αF * ρ := mul_le_mul_of_nonneg_left hρ (mul_nonneg hθ0 hα0)
  by_cases hcase : e ≤ (Γ - θ) * (αF * ρ)
  · -- the gap covers the underflow term
    nlinarith
  · -- tiny product: the floor covers everything
    push Not at hcase
    have hn1 : 1 ≤ n := by
      rcases Nat.eq_zero_or_pos n with h0 | h0
      · exfalso; simp only [e, h0, Nat.cast_zero, zero_mul, mul_zero] at hcase
        nlinarith [mul_nonneg (sub_nonneg.mpr hΓθ) (mul_nonneg hα0 hρ0)]
      · exact h0
    have hgap : (n : ℝ) * (n + 1) * M.u ^ 2 / 4 ≤ Γ - θ := M.gap hn1 hn
    have hn0 : (1 : ℝ) ≤ n := by exact_mod_cast hn1
    have hsm : 0 ≤ √(m : ℝ) := Real.sqrt_nonneg _
    have hsη := M.sqrt_η_le_u_sq
    have hsη0 : 0 ≤ √M.η := Real.sqrt_nonneg _
    have hu := M.u_pos
    set X := αF * ρ
    have hX0 : 0 ≤ X := mul_nonneg hα0 hρ0
    -- n u²/2 · X < (3/4) n η √m
    have h1 : (n : ℝ) * M.u ^ 2 / 2 * X ≤ (Γ - θ) * X := by
      apply mul_le_mul_of_nonneg_right _ hX0
      have : (n : ℝ) * M.u ^ 2 / 2 ≤ n * (n + 1) * M.u ^ 2 / 4 := by
        nlinarith [mul_nonneg (mul_nonneg (by linarith : (0 : ℝ) ≤ n) (by linarith : (0 : ℝ) ≤ n - 1))
          (sq_nonneg M.u)]
      linarith
    have h2 : e ≤ 3 / 4 * n * M.η * √m := by
      simp only [e]
      have : (1 + θ) * (n * (M.η / 2)) ≤ 3 / 4 * n * M.η := by
        nlinarith [mul_le_mul_of_nonneg_right (show 1 + θ ≤ 3 / 2 by linarith)
          (show 0 ≤ (n : ℝ) * (M.η / 2) by positivity)]
      exact mul_le_mul_of_nonneg_right this hsm
    have h3 : M.u ^ 2 * X < 3 / 2 * M.η * √m := by
      have h7 : (n : ℝ) * (M.u ^ 2 * X / 2) < (n : ℝ) * (3 / 4 * M.η * √m) := by linarith
      have := lt_of_mul_lt_mul_left h7 (by linarith)
      linarith
    -- X < √η √m = √(mη)
    have h4 : X < √M.η * √m := by
      rw [M.η_eq_sqrt_mul] at h3
      have h5 : 3 / 2 * (√M.η * √M.η) * √m ≤ M.u ^ 2 * (√M.η * √m) := by
        nlinarith [mul_nonneg hsη0 hsm]
      have h6 : M.u ^ 2 * X < M.u ^ 2 * (√M.η * √m) := lt_of_lt_of_le h3 h5
      exact lt_of_mul_lt_mul_left h6 (by positivity)
    have hfl := M.nrm2HiV_floor h hm
    have hsq : √(m * M.η) = √M.η * √m := by rw [Real.sqrt_mul (Nat.cast_nonneg m)]; ring
    have hAp : vn (Aᵀ *ᵥ p) ≤ X := by
      have := vn_mulVec_le Aᵀ p
      rw [frob_transpose] at this
      exact this.trans (mul_le_mul hαF hρ (vn_nonneg p) hα0)
    have hΓX : 0 ≤ Γ * αF * ρ := by
      have := M.gammaUp_nonneg hn; rw [mul_assoc]; positivity
    linarith

/-- **`R-G-eta` is REMOVABLE**: `‖Aᵀr̂‖ ≤ G_hi` without the `nη√m` term. Proved (statement under
review). -/
theorem gHi_noEta_sound (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hn : n ≤ 2 ^ 26) (hm : m ≤ 2 ^ 26) {αF : ℝ} (hαF : frob A ≤ αF) :
    vn (Aᵀ *ᵥ M.rhatF A a c) ≤ M.gNoEta A αF (M.rhatF A a c) (M.rhoHi A a c) :=
  M.vn_AT_le_gNoEta A _ hn hm hαF (M.nrm2HiV_ge _ (M.rhatF_rep A a c ha) hn)

/-- **`B-H-eta` is REMOVABLE** for the bound `H_hi` exists to give: `‖Aᵀp‖ ≤ H_hi` without the
`nη√m` term, `H_hi` as `pivot_body` computes it (`RC.cpp:393-408`: `ĥ = fl(Aᵀp)` by plain loops,
`ν_p = nrm2_hi(p)`). The rest of B-FP (`piv_lo`, `d_lo_B`) is not formalized. Proved (statement
under review). -/
theorem hHi_noEta_sound (A : Matrix (Fin n) (Fin m) ℝ) (p : Fin n → ℝ) (hp : ∀ i, M.rep (p i))
    (hn : n ≤ 2 ^ 26) (hm : m ≤ 2 ^ 26) {αF : ℝ} (hαF : frob A ≤ αF) :
    vn (Aᵀ *ᵥ p) ≤ M.gNoEta A αF p (M.nrm2HiV p) :=
  M.vn_AT_le_gNoEta A p hn hm hαF (M.nrm2HiV_ge p hp hn)

end Rank

/-! ### 4c. The rank reading from the component bounds; the `R-er-eta` and `R-G-eta` readings -/

section RankReading

variable {n m : ℕ}

/-- `d_lo := (ρ_lo −dn e_r) −dn (G_hi /up σ)` from the VALUES of `e_r`, `G_hi` (`RC.cpp:324`). -/
noncomputable def dLoV (ρlo er G σ : ℝ) : ℝ := M.subDn (M.subDn ρlo er) (M.divUp G σ)
/-- `d_hi := ρ_hi +up e_r` (`RC.cpp:325`). -/
noncomputable def dHiV (ρhi er : ℝ) : ℝ := M.addUp ρhi er
/-- `c_hi := c₂ +up ((G_hi /up σ) /up σ) +up (e_r /up σ)` (`RC.cpp:333-335`). -/
noncomputable def cHiV (c2 G er σ : ℝ) : ℝ :=
  M.addUp (M.addUp c2 (M.divUp (M.divUp G σ) σ)) (M.divUp er σ)

theorem dLo_eq (A : Matrix (Fin n) (Fin m) ℝ) (κ αF σ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) :
    M.dLo A κ αF σ a c = M.dLoV (M.rhoLo A a c) (M.eR κ a c) (M.gHi A αF a c) σ := rfl

/-- The R-FP reading is sound given ANY values `e_r`, `G_hi` bounding `‖(a − Aĉ) − r̂‖` and
`‖Aᵀr̂‖` (the last step of `certify_rank_sound`, factored out). -/
theorem rank_core (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (ch : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hch : ∀ k, M.rep (ch k)) (hn : n ≤ 2 ^ 26) (hm : m ≤ 2 ^ 26)
    {σ : ℝ} (hσ : 0 < σ) (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (cs : Fin m → ℝ)
    (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) {er G : ℝ}
    (hE' : vn ((a - A *ᵥ ch) - M.rhatF A a ch) ≤ er) (hg : vn (Aᵀ *ᵥ M.rhatF A a ch) ≤ G) :
    (∀ c, M.dLoV (M.rhoLo A a ch) er G σ ≤ vn (a - A *ᵥ c)) ∧
      vn (a - A *ᵥ cs) ≤ M.dHiV (M.rhoHi A a ch) er ∧
      vn cs ≤ M.cHiV (M.nrm2HiV ch) G er σ := by
  set r := M.rhatF A a ch
  have hr : ∀ i, M.rep (r i) := M.rhatF_rep A a ch ha
  set g := vn (Aᵀ *ᵥ r)
  refine ⟨fun c => ?_, ?_, ?_⟩
  · have hR1 := coordR1 A hσ hσA a ch r er hE' c
    have h1 := M.subDn_le (M.subDn (M.rhoLo A a ch) er) (M.divUp G σ)
    have h2 := M.subDn_le (M.rhoLo A a ch) er
    have h3 := M.divUp_ge G σ
    have h4 : M.rhoLo A a ch ≤ vn r := M.nrm2Lo_le_vn r hr hn
    have h5 : g / σ ≤ G / σ := div_le_div_of_nonneg_right hg hσ.le
    simp only [dLoV]
    linarith
  · have h1 := coordR2 A a ch r _ hE'
    have h2 := ls_min A a cs hcs ch
    have h3 := M.addUp_ge (M.rhoHi A a ch) er
    have h4 : vn r ≤ M.rhoHi A a ch := M.nrm2HiV_ge r hr hn
    simp only [dHiV]
    linarith
  · have hR3 := coordR3 A hσ hσA a ch cs hcs r _ hE'
    have h1 : vn cs ≤ vn ch + vn (cs - ch) := by
      have := vn_add_le ch (cs - ch); rwa [add_sub_cancel] at this
    have h2 := M.nrm2HiV_ge ch hch hm
    have h3 := M.divUp_ge G σ
    have h4 := M.divUp_ge (M.divUp G σ) σ
    have h5 := M.divUp_ge er σ
    have h6 : g / σ ^ 2 ≤ M.divUp G σ / σ := by
      rw [sq, ← div_div]
      exact div_le_div_of_nonneg_right (h3.trans' (div_le_div_of_nonneg_right hg hσ.le)) hσ.le
    have h7 := M.addUp_ge (M.nrm2HiV ch) (M.divUp (M.divUp G σ) σ)
    have h8 := M.addUp_ge (M.addUp (M.nrm2HiV ch) (M.divUp (M.divUp G σ) σ)) (M.divUp er σ)
    simp only [cHiV]
    linarith

theorem sqrtUp_nonneg (x : ℝ) : 0 ≤ M.sqrtUp x := (Real.sqrt_nonneg x).trans (M.sqrtUp_ge x)

/-- The shipped `e_r` dominates the mutant (the deleted term is `≥ 0`). -/
theorem eRNoEta_le (κ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) (hm : m < 2 ^ 53) :
    M.eRNoEta κ a c ≤ M.eR κ a c := by
  have h1 := M.addUp_ge (M.eRNoEta κ a c) (M.mulUp (M.fl (m * M.η)) (M.sqrtUp n))
  have h2 := M.mulUp_ge (M.fl (m * M.η)) (M.sqrtUp n)
  have h3 : 0 ≤ M.fl (m * M.η) * M.sqrtUp n := by
    rw [M.fl_nat_eta hm]; have := M.η_pos; have := M.sqrtUp_nonneg n; positivity
  have e : M.eR κ a c = M.addUp (M.eRNoEta κ a c) (M.mulUp (M.fl (m * M.η)) (M.sqrtUp n)) := rfl
  rw [e]; linarith

/-- The mutant `G_hi` of `certify_rank`. -/
noncomputable def gHiNoEta (A : Matrix (Fin n) (Fin m) ℝ) (αF : ℝ) (a : Fin n → ℝ)
    (c : Fin m → ℝ) : ℝ := M.gNoEta A αF (M.rhatF A a c) (M.rhoHi A a c)

theorem gHiNoEta_le (A : Matrix (Fin n) (Fin m) ℝ) (αF : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (hn : n < 2 ^ 53) : M.gHiNoEta A αF a c ≤ M.gHi A αF a c := by
  have h1 := M.addUp_ge (M.gHiNoEta A αF a c) (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m))
  have h2 := M.mulUp_ge (M.fl (n * M.η)) (M.sqrtUp m)
  have h3 : 0 ≤ M.fl (n * M.η) * M.sqrtUp m := by
    rw [M.fl_nat_eta hn]; have := M.η_pos; have := M.sqrtUp_nonneg m; positivity
  have e : M.gHi A αF a c =
      M.addUp (M.gHiNoEta A αF a c) (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m)) := rfl
  rw [e]; linarith

/-- **`R-er-eta` REMOVABLE, the whole reading**: `certify_rank` with `e_r` replaced by the mutant
`e_r` in `d_lo`, `d_hi`, `c_hi` is still sound — hypotheses and conclusions of
`certify_rank_sound`. Proved (statement under review). -/
theorem certify_rank_sound_eRNoEta (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ)
    (ch : Fin m → ℝ) (ha : ∀ i, M.rep (a i)) (hch : ∀ k, M.rep (ch k))
    (hn : n ≤ 2 ^ 26) (hm : m + 1 ≤ 2 ^ 26) {σ κ αF : ℝ} (hσ : 0 < σ)
    (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (hκ0 : 0 ≤ κ) (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ)
    (hαF : frob A ≤ αF) (cs : Fin m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) :
    (∀ c, M.dLoV (M.rhoLo A a ch) (M.eRNoEta κ a ch) (M.gHi A αF a ch) σ ≤ vn (a - A *ᵥ c)) ∧
      vn (a - A *ᵥ cs) ≤ M.dHiV (M.rhoHi A a ch) (M.eRNoEta κ a ch) ∧
      vn cs ≤ M.cHiV (M.nrm2HiV ch) (M.gHi A αF a ch) (M.eRNoEta κ a ch) σ :=
  M.rank_core A a ch ha hch hn (by omega) hσ hσA cs hcs
    (M.rhat_err_le_eRNoEta A a ch ha hch hn hm hκ0 hκ)
    ((M.gHi_noEta_sound A a ch ha hn (by omega) hαF).trans
      (M.gHiNoEta_le A αF a ch (by omega)))

/-- **`R-G-eta` REMOVABLE, the whole reading**: `certify_rank` with `G_hi` replaced by the mutant
`G_hi` in `d_lo` and `c_hi` is still sound. Proved (statement under review). -/
theorem certify_rank_sound_gHiNoEta (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ)
    (ch : Fin m → ℝ) (ha : ∀ i, M.rep (a i)) (hch : ∀ k, M.rep (ch k))
    (hn : n ≤ 2 ^ 26) (hm : m + 1 ≤ 2 ^ 26) {σ κ αF : ℝ} (hσ : 0 < σ)
    (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (hκ0 : 0 ≤ κ) (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ)
    (hαF : frob A ≤ αF) (cs : Fin m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) :
    (∀ c, M.dLoV (M.rhoLo A a ch) (M.eR κ a ch) (M.gHiNoEta A αF a ch) σ ≤ vn (a - A *ᵥ c)) ∧
      vn (a - A *ᵥ cs) ≤ M.dHiV (M.rhoHi A a ch) (M.eR κ a ch) ∧
      vn cs ≤ M.cHiV (M.nrm2HiV ch) (M.gHiNoEta A αF a ch) (M.eR κ a ch) σ :=
  M.rank_core A a ch ha hch hn (by omega) hσ hσA cs hcs
    ((M.rhat_err_le_eRNoEta A a ch ha hch hn hm hκ0 hκ).trans (M.eRNoEta_le κ a ch (by omega)))
    (M.gHi_noEta_sound A a ch ha hn (by omega) hαF)

end RankReading

/-! ### 4d. S-FP: `S-eG-eta` and `S-eB-eta` (`RC.cpp:234-239`) -/

section SigmaEta

variable {n m : ℕ}

/-- `eta_hi` from the values of its four inputs (`RC.cpp:240-242`). -/
noncomputable def etaHiOf (gF eG β eB : ℝ) : ℝ :=
  M.addUp (M.addUp (M.addUp gF eG) (M.mulUp (M.mulUp 2 β) eB)) (M.mulUp eB eB)

/-- `sigma_lo` from the value of `eta_hi` (`RC.cpp:248`). -/
noncomputable def sigmaLoOf (ηv ξ : ℝ) : ℝ := M.divDn (M.sqrtDn (M.subDn 1 ηv)) ξ

theorem etaHi_eq (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) :
    M.etaHi A X αF = M.etaHiOf (M.gF A X) (M.eG A X) (M.betaF A X) (M.eB X n αF) := rfl

theorem etaHiOf_ge {gF eG β eB : ℝ} (hE : 0 ≤ eB) :
    gF + eG + 2 * β * eB + eB * eB ≤ M.etaHiOf gF eG β eB := by
  have h1 := M.addUp_ge gF eG
  have h2 := M.mulUp_ge 2 β
  have h3 := M.mulUp_ge (M.mulUp 2 β) eB
  have h4 := M.addUp_ge (M.addUp gF eG) (M.mulUp (M.mulUp 2 β) eB)
  have h5 := M.mulUp_ge eB eB
  have h6 := M.addUp_ge (M.addUp (M.addUp gF eG) (M.mulUp (M.mulUp 2 β) eB)) (M.mulUp eB eB)
  have h7 : 2 * β * eB ≤ M.mulUp 2 β * eB := mul_le_mul_of_nonneg_right h2 hE
  simp only [etaHiOf]
  nlinarith

theorem abs_entry_le_frob {ι κ : Type*} [Fintype ι] [Fintype κ] (D : Matrix ι κ ℝ) (i : ι)
    (j : κ) : |D i j| ≤ frob D := by
  rw [frob, ← Real.sqrt_sq_eq_abs]
  apply Real.sqrt_le_sqrt
  simp only [frobSq]
  calc D i j ^ 2 ≤ ∑ k, D i k ^ 2 :=
        Finset.single_le_sum (f := fun k => D i k ^ 2) (fun k _ => sq_nonneg _) (Finset.mem_univ j)
    _ ≤ ∑ i, ∑ k, D i k ^ 2 :=
        Finset.single_le_sum (f := fun i => ∑ k, D i k ^ 2)
          (fun i _ => Finset.sum_nonneg fun k _ => sq_nonneg _) (Finset.mem_univ i)

/-- The mutant `e_G`: `Γ(n+1) ×up (β_F ×up β_F +up sqrt_up(m))`, the `+up eta_times(2nm)`
deleted. -/
noncomputable def eGNoEta (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  M.mulUp (M.gammaUp (n + 1))
    (M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ))))

theorem η_le_u_sq_mul : 2 ^ 28 * M.η ≤ M.u ^ 2 / 2 := by
  rw [M.η_eq_u_sq]
  have h : (1 / 2 : ℝ) ^ 968 ≤ (1 / 2) ^ 30 :=
    pow_le_pow_of_le_one (by norm_num) (by norm_num) (by norm_num)
  have hu2 : 0 ≤ M.u ^ 2 := sq_nonneg _
  have := mul_le_mul_of_nonneg_left h hu2
  generalize (1 / 2 : ℝ) ^ 968 = a at *
  norm_num at this ⊢
  nlinarith

/-- **`S-eG-eta` is REMOVABLE (unconditionally)**: `‖(B̂ᵀB̂ − I) − Ĝ‖_F ≤ e_G` without the
`2nmη` term: the identity term of `T' = |B̂|ᵀ|B̂| + I` gives `(Γ(n+1) − θ_{n+1})·√m ≥ nmη`.
Hypotheses as `frob_D_le_eG`. Proved (statement under review). -/
theorem frob_D_le_eGNoEta (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ)
    (hmm : m * m ≤ 2 ^ 26) (hnm : n * m ≤ 2 ^ 26) (hn1 : n + 1 ≤ 2 ^ 26) :
    frob ((M.bhat A X)ᵀ * M.bhat A X - 1 - M.ghat A X) ≤ M.eGNoEta A X := by
  have hη := M.η_pos
  set Bh := M.bhat A X
  have hBrep : ∀ i l, M.rep (Bh i l) := fun i l => M.flSumFrom_rep _ _ M.rep_zero
  set T0 : Matrix (Fin m) (Fin m) ℝ := Matrix.of fun k l => ∑ i, |Bh i k * Bh i l|
  set T' : Matrix (Fin m) (Fin m) ℝ := T0 + 1
  have hθ0 := M.θ_nonneg (n + 1)
  have hθ1 := M.θ_le_half hn1
  have hΓθ := M.gap_nonneg hn1
  have he : 0 ≤ (1 + M.θ (n + 1)) * (n * (M.η / 2)) := by positivity
  have hentry : ∀ k l, |(Bhᵀ * Bh - 1 - M.ghat A X : Matrix (Fin m) (Fin m) ℝ) k l| ≤
      M.θ (n + 1) * T' k l + (1 + M.θ (n + 1)) * (n * (M.η / 2)) := by
    intro k l
    have hprod : (Bhᵀ * Bh) k l = ∑ i, Bh i k * Bh i l := by simp [Matrix.mul_apply]
    by_cases hkl : k = l
    · subst hkl
      have := M.dotFl_sub_one_err_θ (fun i => Bh i k) (fun i => Bh i k)
      rw [abs_sub_comm] at this
      simpa [T', T0, ghat, hprod, Matrix.one_apply, Bh, sub_sub] using this
    · have := M.dotFl_err_θ (fun i => Bh i k) (fun i => Bh i l)
      rw [abs_sub_comm] at this
      have hmono := M.θ_mono (Nat.le_succ n)
      have hS : 0 ≤ ∑ i, |Bh i k * Bh i l| := Finset.sum_nonneg fun _ _ => abs_nonneg _
      have hnη : 0 ≤ (n : ℝ) * (M.η / 2) := by positivity
      have h2 : M.θ n * ∑ i, |Bh i k * Bh i l| + (1 + M.θ n) * (n * (M.η / 2)) ≤
          M.θ (n + 1) * ∑ i, |Bh i k * Bh i l| + (1 + M.θ (n + 1)) * (n * (M.η / 2)) := by
        nlinarith [mul_le_mul_of_nonneg_right hmono hS, mul_le_mul_of_nonneg_right hmono hnη]
      have e1 : (Bhᵀ * Bh - 1 - M.ghat A X : Matrix (Fin m) (Fin m) ℝ) k l =
          ∑ i, Bh i k * Bh i l - M.dotFl (fun i => Bh i k) (fun i => Bh i l) := by
        simp [ghat, hprod, Matrix.one_apply, hkl, Bh]
      have e2 : T' k l = ∑ i, |Bh i k * Bh i l| := by simp [T', T0, Matrix.one_apply, hkl]
      rw [e1, e2]; linarith
  have h1 := frob_le_of_entry _ T' hθ0 he hentry
  have hcard : √((Fintype.card (Fin m) : ℝ) * Fintype.card (Fin m)) = m := by
    simp [Real.sqrt_mul_self (Nat.cast_nonneg m)]
  rw [hcard] at h1
  have hT0 : frob T0 ≤ frob Bh * frob Bh := by
    have := frob_absmul_le Bhᵀ Bh
    rw [frob_transpose] at this
    simpa [T0, Matrix.transpose_apply] using this
  have hβ : frob Bh ≤ M.betaF A X := M.frob_le_nrm2Hi Bh hBrep hnm
  have hT' : frob T' ≤ M.betaF A X * M.betaF A X + √m := by
    have := frob_add_le T0 1
    rw [frob_one] at this
    have : frob Bh * frob Bh ≤ M.betaF A X * M.betaF A X :=
      mul_le_mul hβ hβ (frob_nonneg _) ((frob_nonneg _).trans hβ)
    linarith
  have hm53 : m < 2 ^ 53 := lt_of_le_of_lt ((Nat.le_mul_self m).trans hmm) (by norm_num)
  have hflm : M.fl (m : ℝ) = m := M.fl_exact _ (M.rep_nat _ hm53)
  set Q := M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))
  have hs : √(m : ℝ) ≤ M.sqrtUp (M.fl (m : ℝ)) := by
    have h := M.sqrtUp_ge (M.fl (m : ℝ))
    rwa [hflm] at h ⊢
  have hin : M.betaF A X * M.betaF A X + √m ≤ Q := by
    have := M.addUp_ge (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))
    have := M.mulUp_ge (M.betaF A X) (M.betaF A X)
    linarith
  have hβ0 : 0 ≤ M.betaF A X := (frob_nonneg _).trans hβ
  have hQm : √(m : ℝ) ≤ Q := by nlinarith [mul_nonneg hβ0 hβ0]
  have hout : M.gammaUp (n + 1) * Q ≤ M.eGNoEta A X := M.mulUp_ge _ _
  -- e·m ≤ (Γ − θ)·Q
  have hsm0 : 0 ≤ √(m : ℝ) := Real.sqrt_nonneg _
  have hkey : (1 + M.θ (n + 1)) * (n * (M.η / 2)) * m ≤ (M.gammaUp (n + 1) - M.θ (n + 1)) * Q := by
    rcases Nat.eq_zero_or_pos m with hm0 | hm0
    · subst hm0; simp only [Nat.cast_zero, mul_zero]
      exact mul_nonneg (by linarith) (hsm0.trans hQm)
    · have hm1 : (1 : ℝ) ≤ m := by exact_mod_cast hm0
      have hsm : √(m : ℝ) ≤ m := by
        calc √(m : ℝ) ≤ √((m : ℝ) * m) := Real.sqrt_le_sqrt (by nlinarith)
          _ = m := Real.sqrt_mul_self (by linarith)
      have hnmR : (n : ℝ) * m ≤ 2 ^ 26 := by exact_mod_cast hnm
      have hgap := M.gap (k := n + 1) (by omega) hn1
      have hgap2 : M.u ^ 2 / 2 ≤ M.gammaUp (n + 1) - M.θ (n + 1) := by
        have : (1 : ℝ) ≤ ((n + 1 : ℕ) : ℝ) := by exact_mod_cast (show 1 ≤ n + 1 by omega)
        nlinarith [sq_nonneg M.u, mul_nonneg (sub_nonneg.mpr this) (sq_nonneg M.u)]
      have hη28 := M.η_le_u_sq_mul
      have hem : (1 + M.θ (n + 1)) * (n * (M.η / 2)) * m ≤ 3 / 4 * ((n : ℝ) * m) * M.η := by
        nlinarith [mul_le_mul_of_nonneg_right (show 1 + M.θ (n + 1) ≤ 3 / 2 by linarith)
          (show 0 ≤ (n : ℝ) * (M.η / 2) * m by positivity)]
      have hesm : (1 + M.θ (n + 1)) * (n * (M.η / 2)) * √m ≤
          M.gammaUp (n + 1) - M.θ (n + 1) := by
        have h0 := mul_le_mul_of_nonneg_left hsm he
        have : 3 / 4 * ((n : ℝ) * m) * M.η ≤ 3 / 4 * 2 ^ 26 * M.η :=
          mul_le_mul_of_nonneg_right (by linarith) hη.le
        nlinarith
      have hmsq : (m : ℝ) = √m * √m := (Real.mul_self_sqrt (Nat.cast_nonneg m)).symm
      calc (1 + M.θ (n + 1)) * (n * (M.η / 2)) * m
          = (1 + M.θ (n + 1)) * (n * (M.η / 2)) * √m * √m := by rw [mul_assoc _ (√(m : ℝ)), ← hmsq]
        _ ≤ (M.gammaUp (n + 1) - M.θ (n + 1)) * √m := mul_le_mul_of_nonneg_right hesm hsm0
        _ ≤ _ := mul_le_mul_of_nonneg_left hQm (by linarith)
  have hθT : M.θ (n + 1) * frob T' ≤ M.θ (n + 1) * Q :=
    mul_le_mul_of_nonneg_left (hT'.trans hin) hθ0
  nlinarith

end SigmaEta

section SigmaEta2

variable {n m : ℕ}

/-- **`S-eG-eta` REMOVABLE, the whole certificate**: `certify_sigma_min` with the mutant `e_G` in
`eta_hi` returns a true lower bound whenever it is defined — hypotheses of
`certify_sigma_min_sound`. Proved (statement under review). -/
theorem certify_sigma_min_sound_eGNoEta (A : Matrix (Fin n) (Fin m) ℝ)
    (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26)
    (hnm : n * m ≤ 2 ^ 26) (hn1 : n + 1 ≤ 2 ^ 26) (hαF : frob A ≤ αF)
    (hdef1 : M.etaHiOf (M.gF A X) (M.eGNoEta A X) (M.betaF A X) (M.eB X n αF) < 1)
    (hdef2 : 0 < M.sigmaLoOf (M.etaHiOf (M.gF A X) (M.eGNoEta A X) (M.betaF A X) (M.eB X n αF))
      (M.xiHi X)) (w : Fin m → ℝ) :
    M.sigmaLoOf (M.etaHiOf (M.gF A X) (M.eGNoEta A X) (M.betaF A X) (M.eB X n αF)) (M.xiHi X) *
      vn w ≤ vn (A *ᵥ w) := by
  have hE := M.frob_E_le_eB A X αF hX hmm hnm hαF
  have hβ : frob (M.bhat A X) ≤ M.betaF A X :=
    M.frob_le_nrm2Hi _ (fun i l => M.flSumFrom_rep _ _ M.rep_zero) hnm
  exact M.sigma_core A X hX hmm hnm hE (M.frob_D_le_eGNoEta A X hmm hnm hn1)
    (M.etaHiOf_ge ((frob_nonneg _).trans hE)) hdef1 hdef2 w

/-- The mutant `e_B`: `(Γ(m) ×up α_F) ×up ξ_F`, the `+up (eta_times(m) ×up sqrt_up(nm))`
deleted (`RC.cpp:234-236`). -/
noncomputable def eBNoEta (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) : ℝ :=
  M.mulUp (M.mulUp (M.gammaUp m) αF) (M.xiF X)

set_option exponentiation.threshold 2000 in
theorem eB_numbers :
    2 ^ 27 * M.η ≤ M.u ^ 2 * (1 / 2) ^ 900 ∧ 2 * (1 / 2 : ℝ) ^ 900 + 2 ^ 13 * M.η ≤ (1 / 2) ^ 898 ∧
      ((1 / 2 : ℝ) ^ 898) * (1 / 2) ^ 898 ≤ M.η ∧ 2 ^ 28 * M.η ≤ M.u := by
  rw [M.hη, M.hu]; norm_num

set_option maxHeartbeats 2000000 in
/-- **`S-eB-eta`, the dichotomy**: either `‖AX̂ − B̂‖_F ≤ e_B` without the `mη√(nm)` term, or
`g_F + e_G ≥ 1` (so `eta_hi ≥ 1` and the certificate is UNDEFINED, `RC.cpp:245`). In the second
case `α_F ξ_F < 2⁻⁹⁰⁰`, every `|B̂_il| ≤ 2⁻⁸⁹⁸`, every `|B̂ᵀB̂|_kk ≤ δ = 2²⁸η`, so
`|Ĝ_kk| = |fl(dot − 1)| ≥ (1 − u)(1 − δ)` and `e_G ≥ Γ(n+1) ≥ 2u`. Proved (statement under
review). -/
theorem frob_E_le_eBNoEta_or (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ)
    (αF : ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26) (hnm : n * m ≤ 2 ^ 26)
    (hn1 : n + 1 ≤ 2 ^ 26) (hαF : frob A ≤ αF) :
    frob (A * X - M.bhat A X) ≤ M.eBNoEta X αF ∨ 1 ≤ M.gF A X + M.eG A X := by
  have hη := M.η_pos
  have hu := M.u_pos
  have hm26 : m ≤ 2 ^ 26 := (Nat.le_mul_self m).trans hmm
  set Bh := M.bhat A X
  set T : Matrix (Fin n) (Fin m) ℝ := Matrix.of fun i l => ∑ k, |A i k * X k l|
  have hθ0 := M.θ_nonneg m
  have hθ1 := M.θ_le_half hm26
  have hΓθ := M.gap_nonneg hm26
  have hentry : ∀ i l, |(A * X - Bh) i l| ≤ M.θ m * T i l + (1 + M.θ m) * (m * (M.η / 2)) := by
    intro i l
    have := M.dotFl_err_θ (fun k => A i k) (fun k => X k l)
    rw [abs_sub_comm] at this
    simpa [Bh, bhat, T, Matrix.mul_apply] using this
  have he : 0 ≤ (1 + M.θ m) * (m * (M.η / 2)) := by positivity
  have h1 := frob_le_of_entry (A * X - Bh) T hθ0 he hentry
  have hcard : √((Fintype.card (Fin n) : ℝ) * Fintype.card (Fin m)) = √((n : ℝ) * m) := by simp
  rw [hcard] at h1
  have hxiF := M.frob_le_xiF X hX hmm
  have hα0 : 0 ≤ αF := (frob_nonneg A).trans hαF
  have hxi0 : 0 ≤ M.xiF X := (frob_nonneg X).trans hxiF
  have hT : frob T ≤ αF * M.xiF X :=
    (frob_absmul_le A X).trans (mul_le_mul hαF hxiF (frob_nonneg X) hα0)
  have hb1 : M.gammaUp m * αF * M.xiF X ≤ M.eBNoEta X αF :=
    (mul_le_mul_of_nonneg_right (M.mulUp_ge _ _) hxi0).trans (M.mulUp_ge _ _)
  set P := αF * M.xiF X
  have hP0 : 0 ≤ P := mul_nonneg hα0 hxi0
  set et := (1 + M.θ m) * (m * (M.η / 2)) * √((n : ℝ) * m)
  by_cases hcase : et ≤ (M.gammaUp m - M.θ m) * P
  · left
    have := mul_le_mul_of_nonneg_left hT hθ0
    have e : M.gammaUp m * αF * M.xiF X = M.gammaUp m * P := by simp only [P]; ring
    nlinarith
  · right
    push Not at hcase
    have hsnm : 0 ≤ √((n : ℝ) * m) := Real.sqrt_nonneg _
    -- n, m ≥ 1
    have hnm1 : 1 ≤ n * m := by
      rcases Nat.eq_zero_or_pos (n * m) with h0 | h0
      · exfalso
        have : ((n : ℝ) * m) = 0 := by exact_mod_cast h0
        simp only [et, this, Real.sqrt_zero, mul_zero] at hcase
        nlinarith [mul_nonneg (sub_nonneg.mpr hΓθ) hP0]
      · exact h0
    have hm1 : 1 ≤ m := Nat.pos_of_ne_zero (by rintro rfl; simp at hnm1)
    have hn1' : 1 ≤ n := Nat.pos_of_ne_zero (by rintro rfl; simp at hnm1)
    obtain ⟨N1, N2, N3, N4⟩ := M.eB_numbers
    have hb0 : (0 : ℝ) ≤ (1 / 2) ^ 898 := by positivity
    generalize (1 / 2 : ℝ) ^ 900 = τ at N1 N2
    generalize (1 / 2 : ℝ) ^ 898 = b at N2 N3 hb0
    -- m ≤ 2¹³, √(nm) ≤ 2¹³
    have hm13 : m ≤ 2 ^ 13 := Nat.mul_self_le_mul_self_iff.mp (by simpa using hmm)
    have hm13R : (m : ℝ) ≤ 2 ^ 13 := by exact_mod_cast hm13
    have hsnm13 : √((n : ℝ) * m) ≤ 2 ^ 13 := by
      have : ((n : ℝ) * m) ≤ 2 ^ 13 * 2 ^ 13 := by
        have : ((n * m : ℕ) : ℝ) ≤ 2 ^ 26 := by exact_mod_cast hnm
        push_cast at this; linarith
      calc √((n : ℝ) * m) ≤ √(2 ^ 13 * 2 ^ 13) := Real.sqrt_le_sqrt this
        _ = 2 ^ 13 := Real.sqrt_mul_self (by norm_num)
    -- P < 2⁻⁹⁰⁰
    have hgap := M.gap hm1 hm26
    have hm1R : (1 : ℝ) ≤ m := by exact_mod_cast hm1
    have hgap2 : M.u ^ 2 / 2 ≤ M.gammaUp m - M.θ m := by
      nlinarith [sq_nonneg M.u, mul_nonneg (sub_nonneg.mpr hm1R) (sq_nonneg M.u)]
    have het : et ≤ 2 ^ 26 * M.η := by
      have h1' : (1 + M.θ m) * (m * (M.η / 2)) ≤ 3 / 4 * 2 ^ 13 * M.η := by
        nlinarith [mul_le_mul_of_nonneg_right (show 1 + M.θ m ≤ 3 / 2 by linarith)
          (show 0 ≤ (m : ℝ) * (M.η / 2) by positivity)]
      have := mul_le_mul h1' hsnm13 hsnm (by positivity)
      simp only [et]; nlinarith
    have hPτ : P < τ := by
      have h2 : M.u ^ 2 / 2 * P < 2 ^ 26 * M.η := by
        nlinarith [mul_le_mul_of_nonneg_right hgap2 hP0]
      have h3 : M.u ^ 2 * P < M.u ^ 2 * τ := by linarith
      exact lt_of_mul_lt_mul_left h3 (sq_nonneg _)
    -- every |B̂_il| ≤ b = 2⁻⁸⁹⁸
    have hTle : ∀ i l, T i l ≤ P := fun i l => by
      have := abs_entry_le_frob T i l
      rw [abs_of_nonneg (by simp only [T, Matrix.of_apply]; exact Finset.sum_nonneg fun _ _ => abs_nonneg _)] at this
      linarith
    have hAX : ∀ i l, |(A * X) i l| ≤ T i l := fun i l => by
      simp only [T, Matrix.of_apply, Matrix.mul_apply]
      exact Finset.abs_sum_le_sum_abs _ _
    have hBb : ∀ i l, |Bh i l| ≤ b := by
      intro i l
      have h1' := hentry i l
      have h2 : |Bh i l| ≤ |(A * X) i l| + |(A * X - Bh) i l| := by
        have := abs_sub_abs_le_abs_sub ((A * X) i l) (Bh i l)
        have e : (A * X - Bh) i l = (A * X) i l - Bh i l := rfl
        have := abs_sub_comm (Bh i l) ((A * X) i l)
        have := abs_sub_abs_le_abs_sub (Bh i l) ((A * X) i l)
        rw [e]; linarith
      have hT0 : 0 ≤ T i l := by
        simp only [T, Matrix.of_apply]; exact Finset.sum_nonneg fun _ _ => abs_nonneg _
      have h3 : M.θ m * T i l ≤ T i l := mul_le_of_le_one_left hT0 (by linarith)
      have h4 : (1 + M.θ m) * (m * (M.η / 2)) ≤ 2 ^ 13 * M.η := by
        have h4a := mul_le_mul_of_nonneg_right (show 1 + M.θ m ≤ 3 / 2 by linarith)
          (show 0 ≤ (m : ℝ) * (M.η / 2) by positivity)
        have h4b : (m : ℝ) * (M.η / 2) ≤ 2 ^ 13 * (M.η / 2) :=
          mul_le_mul_of_nonneg_right hm13R (by positivity)
        linarith
      have := hAX i l; have := hTle i l
      linarith
    -- every diagonal dot |B̂ᵀB̂|_kk ≤ δ = 2²⁸η
    have hnR : (n : ℝ) ≤ 2 ^ 26 := by
      have : n ≤ 2 ^ 26 := (Nat.le_mul_of_pos_right n hm1).trans hnm
      exact_mod_cast this
    have hn26 : n ≤ 2 ^ 26 := by omega
    have hθn := M.θ_le_half hn26
    have hθn0 := M.θ_nonneg n
    have hdot : ∀ k, |M.dotFl (fun i => Bh i k) (fun i => Bh i k)| ≤ 2 ^ 28 * M.η := by
      intro k
      have herr := M.dotFl_err_θ (fun i => Bh i k) (fun i => Bh i k)
      have hsq : ∀ i, |Bh i k * Bh i k| ≤ M.η := fun i => by
        rw [abs_mul]
        exact (mul_le_mul (hBb i k) (hBb i k) (abs_nonneg _) hb0).trans N3
      have hS : ∑ i, |Bh i k * Bh i k| ≤ n * M.η := by
        have := Finset.sum_le_sum fun i (_ : i ∈ Finset.univ) => hsq i
        simpa using this
      have hS0 : 0 ≤ ∑ i, |Bh i k * Bh i k| := Finset.sum_nonneg fun _ _ => abs_nonneg _
      have hsum : |∑ i, Bh i k * Bh i k| ≤ ∑ i, |Bh i k * Bh i k| := Finset.abs_sum_le_sum_abs _ _
      have h2 := abs_sub_abs_le_abs_sub (M.dotFl (fun i => Bh i k) (fun i => Bh i k))
        (∑ i, Bh i k * Bh i k)
      have h3 : M.θ n * ∑ i, |Bh i k * Bh i k| ≤ 1 / 2 * (n * M.η) :=
        mul_le_mul hθn hS hS0 (by norm_num)
      have h4 : (1 + M.θ n) * (n * (M.η / 2)) ≤ 3 / 4 * (n * M.η) := by
        have := mul_le_mul_of_nonneg_right (show 1 + M.θ n ≤ 3 / 2 by linarith)
          (show 0 ≤ (n : ℝ) * (M.η / 2) by positivity)
        linarith
      have h5 : (n : ℝ) * M.η ≤ 2 ^ 26 * M.η := mul_le_mul_of_nonneg_right hnR hη.le
      linarith
    -- |Ĝ_kk| ≥ (1 − u)(1 − δ)
    have k0 : Fin m := ⟨0, hm1⟩
    have hG : (1 - M.u) * (1 - 2 ^ 28 * M.η) ≤ |M.ghat A X k0 k0| := by
      have hd := hdot k0
      set d := M.dotFl (fun i => Bh i k0) (fun i => Bh i k0)
      have hu1 : M.u ≤ 1 / 2 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
      have hdrep : M.rep d := M.flSumFrom_rep _ _ M.rep_zero
      have hgk : M.ghat A X k0 k0 = M.fl (d + -1) := by
        simp [ghat, d, Bh, sub_eq_add_neg]
      have hfl := M.fl_add_err d (-1) hdrep (M.rep_neg 1 M.rep_one)
      have hd1 : d + -1 < 0 := by have := (abs_le.mp hd).2; linarith
      rw [abs_of_neg hd1] at hfl
      rw [hgk]
      have h2 := (abs_le.mp hfl).2
      have h3 : M.fl (d + -1) < 0 := by
        have := mul_le_mul_of_nonneg_right hu1 (show 0 ≤ -(d + -1) by linarith)
        linarith
      rw [abs_of_neg h3]
      have := (abs_le.mp hd).2
      nlinarith
    -- g_F ≥ |Ĝ_00|
    have hGrep : ∀ k l, M.rep (M.ghat A X k l) := by
      intro k l; simp only [ghat, Matrix.of_apply]
      split_ifs
      · exact M.fl_rep _
      · exact M.flSumFrom_rep _ _ M.rep_zero
    have hgF : |M.ghat A X k0 k0| ≤ M.gF A X :=
      (abs_entry_le_frob _ k0 k0).trans (M.frob_le_nrm2Hi _ hGrep hmm)
    -- e_G ≥ Γ(n+1) ≥ 2u
    have hm53 : m < 2 ^ 53 := lt_of_le_of_lt hm26 (by norm_num)
    have hflm : M.fl (m : ℝ) = m := M.fl_exact _ (M.rep_nat _ hm53)
    have hβ : frob Bh ≤ M.betaF A X :=
      M.frob_le_nrm2Hi Bh (fun i l => M.flSumFrom_rep _ _ M.rep_zero) hnm
    have hβ0 : 0 ≤ M.betaF A X := (frob_nonneg _).trans hβ
    set Q := M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))
    have hQ1 : 1 ≤ Q := by
      have h1' : M.mulUp (M.betaF A X) (M.betaF A X) + M.sqrtUp (M.fl (m : ℝ)) ≤ Q :=
        M.addUp_ge _ _
      have h2 := M.mulUp_ge (M.betaF A X) (M.betaF A X)
      have h3 := M.sqrtUp_ge (M.fl (m : ℝ))
      have h4 : 1 ≤ √(M.fl (m : ℝ)) := by
        rw [hflm, show (1 : ℝ) = √1 by simp]; exact Real.sqrt_le_sqrt hm1R
      have := mul_nonneg hβ0 hβ0
      linarith
    have hΓ0 := M.gammaUp_nonneg hn1
    have hΓ2 : 2 * M.u ≤ M.gammaUp (n + 1) := by
      have h1' := M.gam_ge_mul (M.nat_mul_u_lt_one hn1)
      have h2 := (M.gammaUp_bounds hn1).1
      have : (2 : ℝ) ≤ ((n + 1 : ℕ) : ℝ) := by exact_mod_cast (show 2 ≤ n + 1 by omega)
      nlinarith
    have heG : M.gammaUp (n + 1) ≤ M.eG A X := by
      have h1' := M.mulUp_ge (M.gammaUp (n + 1)) Q
      have h2 := M.addUp_ge (M.mulUp (M.gammaUp (n + 1)) Q)
        (M.fl (((2 * (n * m) : ℕ) : ℝ) * M.η))
      have h3 : 0 ≤ M.fl (((2 * (n * m) : ℕ) : ℝ) * M.η) :=
        M.fl_nonneg_of_nonneg _ (by positivity)
      have h4 : M.gammaUp (n + 1) ≤ M.gammaUp (n + 1) * Q := by nlinarith
      show M.gammaUp (n + 1) ≤ M.addUp (M.mulUp (M.gammaUp (n + 1)) Q) _
      linarith
    nlinarith

/-- **`S-eB-eta` REMOVABLE for DEFINED certificates**: `certify_sigma_min` with the mutant `e_B` in
`eta_hi` returns a true lower bound whenever it is defined (`eta_hi < 1`, `sigma_lo > 0`) —
hypotheses of `certify_sigma_min_sound`. Where the dropped term would have mattered the mutant's
`eta_hi ≥ 1`. Proved (statement under review). -/
theorem certify_sigma_min_sound_eBNoEta (A : Matrix (Fin n) (Fin m) ℝ)
    (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26)
    (hnm : n * m ≤ 2 ^ 26) (hn1 : n + 1 ≤ 2 ^ 26) (hαF : frob A ≤ αF)
    (hdef1 : M.etaHiOf (M.gF A X) (M.eG A X) (M.betaF A X) (M.eBNoEta X αF) < 1)
    (hdef2 : 0 < M.sigmaLoOf (M.etaHiOf (M.gF A X) (M.eG A X) (M.betaF A X) (M.eBNoEta X αF))
      (M.xiHi X)) (w : Fin m → ℝ) :
    M.sigmaLoOf (M.etaHiOf (M.gF A X) (M.eG A X) (M.betaF A X) (M.eBNoEta X αF)) (M.xiHi X) *
      vn w ≤ vn (A *ᵥ w) := by
  have hm26 : m ≤ 2 ^ 26 := (Nat.le_mul_self m).trans hmm
  have hβ : frob (M.bhat A X) ≤ M.betaF A X :=
    M.frob_le_nrm2Hi _ (fun i l => M.flSumFrom_rep _ _ M.rep_zero) hnm
  have hβ0 : 0 ≤ M.betaF A X := (frob_nonneg _).trans hβ
  have hα0 : 0 ≤ αF := (frob_nonneg A).trans hαF
  have hxi0 : 0 ≤ M.xiF X := (frob_nonneg X).trans (M.frob_le_xiF X hX hmm)
  have hE0 : 0 ≤ M.eBNoEta X αF := by
    have h1 := M.mulUp_ge (M.gammaUp m) αF
    have h2 := M.mulUp_ge (M.mulUp (M.gammaUp m) αF) (M.xiF X)
    have h0 : 0 ≤ M.mulUp (M.gammaUp m) αF := (mul_nonneg (M.gammaUp_nonneg hm26) hα0).trans h1
    exact (mul_nonneg h0 hxi0).trans h2
  have hsum := M.etaHiOf_ge (gF := M.gF A X) (eG := M.eG A X) (β := M.betaF A X) hE0
  rcases M.frob_E_le_eBNoEta_or A X αF hX hmm hnm hn1 hαF with hE | hbig
  · exact M.sigma_core A X hX hmm hnm hE (M.frob_D_le_eG A X hmm hnm hn1) hsum hdef1 hdef2 w
  · exfalso
    nlinarith [mul_nonneg hβ0 hE0, mul_nonneg hE0 hE0]

end SigmaEta2

end FPModel

end QpKernelProofs
