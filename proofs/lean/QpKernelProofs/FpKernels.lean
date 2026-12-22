import QpKernelProofs.FpBulk

/-!
# The floating-point layer: two-sided sums, BK-DOT, BK-NRM, BK-ABS as the code writes them

Code: `origin/qp-kernel` @ `a4a67e874`, `src/qp/kernel/fp_outward.cpp` (`FO.cpp:L`).
-/

namespace QpKernelProofs

namespace FPModel

variable (M : FPModel)

/-- `θ_j = (1 + u)^j − 1`: the exact accumulated relative error of `j` roundings. -/
noncomputable def θ (j : ℕ) : ℝ := (1 + M.u) ^ j - 1

theorem θ_nonneg (j : ℕ) : 0 ≤ M.θ j := by
  have : 1 ≤ (1 + M.u) ^ j := one_le_pow₀ (by linarith [M.u_pos])
  simp only [θ]; linarith

theorem θ_succ (j : ℕ) : M.θ (j + 1) = (1 + M.u) * M.θ j + M.u := by
  simp only [θ, pow_succ]; ring

theorem θ_mono {i j : ℕ} (h : i ≤ j) : M.θ i ≤ M.θ j := by
  simp only [θ]
  have := pow_le_pow_right₀ (by linarith [M.u_pos] : (1 : ℝ) ≤ 1 + M.u) h
  linarith

theorem θ_two_le {j : ℕ} (hj : 1 ≤ j) : 2 * M.u + M.u ^ 2 ≤ M.θ (j + 1) := by
  have := M.θ_mono (show 2 ≤ j + 1 by omega)
  have e : M.θ 2 = 2 * M.u + M.u ^ 2 := by simp only [θ]; ring
  linarith

/-- `θ_K ≤ γ_K` (`(1 + u)^K ≤ 1/(1 − Ku)`, Bernoulli). -/
theorem θ_le_gam {K : ℕ} (hK : (K : ℝ) * M.u < 1) : M.θ K ≤ M.gam K := by
  have hu := M.u_pos
  have hu1 : M.u ≤ 1 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
  have hb : 1 - (K : ℝ) * M.u ≤ (1 - M.u) ^ K := by
    have := one_add_mul_le_pow (show (-2 : ℝ) ≤ -M.u by linarith) K
    simpa [sub_eq_add_neg, mul_neg] using this
  have hprod : (1 + M.u) ^ K * (1 - M.u) ^ K ≤ 1 := by
    rw [← mul_pow]
    exact pow_le_one₀ (by nlinarith) (by nlinarith)
  have hpos : 0 < 1 - (K : ℝ) * M.u := by linarith
  have h1 : (1 + M.u) ^ K * (1 - K * M.u) ≤ 1 :=
    (mul_le_mul_of_nonneg_left hb (pow_nonneg (by linarith) _)).trans hprod
  simp only [θ, gam]
  rw [le_div_iff₀ hpos]
  nlinarith

theorem gam_ge_mul {K : ℕ} (hK : (K : ℝ) * M.u < 1) : (K : ℝ) * M.u ≤ M.gam K := by
  have hpos : 0 < 1 - (K : ℝ) * M.u := by linarith
  have h0 : 0 ≤ (K : ℝ) * M.u := mul_nonneg (Nat.cast_nonneg K) M.u_pos.le
  simp only [gam]; rw [le_div_iff₀ hpos]; nlinarith

theorem nat_mul_u_lt_one {K : ℕ} (hK : K ≤ 2 ^ 26) : (K : ℝ) * M.u < 1 :=
  (M.ku_le hK).trans_lt (by norm_num)

/-! ### Two-sided bound for signed sums -/

/-- A signed term `(p, q, e)`: computed double `q`, `|q − p| ≤ u|p| + e`. -/
def AbsTerm (t : ℝ × ℝ × ℝ) : Prop := M.rep t.2.1 ∧ |t.2.1 - t.1| ≤ M.u * |t.1| + t.2.2 ∧ 0 ≤ t.2.2

theorem flSum_abs_aux : ∀ (L : List (ℝ × ℝ × ℝ)) (j : ℕ) (s S T Eh : ℝ),
    1 ≤ j → M.rep s → |S| ≤ T → 0 ≤ Eh → |s - S| ≤ M.θ j * T + (1 + M.θ j) * Eh →
    (∀ t ∈ L, M.AbsTerm t) →
    |M.flSumFrom s (L.map fun t => t.2.1) - (S + (L.map fun t => t.1).sum)| ≤
      M.θ (j + L.length) * (T + (L.map fun t => |t.1|).sum) +
        (1 + M.θ (j + L.length)) * (Eh + (L.map fun t => t.2.2).sum) := by
  intro L
  induction L with
  | nil => intro j s S T Eh _ _ _ _ h _; simpa using h
  | cons t L ih =>
    intro j s S T Eh hj hrep hT hEh hs hL
    obtain ⟨hqr, hq, he0⟩ := hL t (List.mem_cons_self ..)
    set p := t.1
    set q := t.2.1
    set e := t.2.2
    set θj := M.θ j
    set θ' := M.θ (j + 1)
    have hu := M.u_pos
    have hθj := M.θ_nonneg j
    have hθ' : θ' = (1 + M.u) * θj + M.u := M.θ_succ j
    have h2u : 2 * M.u + M.u ^ 2 ≤ θ' := M.θ_two_le hj
    set E := θj * T + (1 + θj) * Eh
    have hfl := M.fl_add_err s q hrep hqr
    have abs3 : ∀ a b c : ℝ, |a + b + c| ≤ |a| + |b| + |c| := fun a b c => by
      have := abs_add_le a b; have := abs_add_le (a + b) c; linarith
    have hsq : |s + q| ≤ T + |p| + E + (M.u * |p| + e) := by
      have e1 : s + q = (s - S) + S + (p + (q - p)) := by ring
      have h1 : |s + q| ≤ |s - S| + |S| + (|p| + |q - p|) := by
        rw [e1]; have := abs3 (s - S) S (p + (q - p)); have := abs_add_le p (q - p); linarith
      linarith
    have hnew : |M.fl (s + q) - (S + p)| ≤ θ' * (T + |p|) + (1 + θ') * (Eh + e) := by
      have hsplit : |M.fl (s + q) - (S + p)| ≤
          |M.fl (s + q) - (s + q)| + |s - S| + |q - p| := by
        have e2 : M.fl (s + q) - (S + p) = (M.fl (s + q) - (s + q)) + (s - S) + (q - p) := by ring
        rw [e2]; exact abs3 _ _ _
      have hp0 := abs_nonneg p
      have hT0 : 0 ≤ T := (abs_nonneg S).trans hT
      -- the algebra of the invariant
      have key : M.u * (T + |p| + E + (M.u * |p| + e)) + E + (M.u * |p| + e) ≤
          θ' * (T + |p|) + (1 + θ') * (Eh + e) := by
        have hE : (1 + M.u) * E = (θ' - M.u) * T + (1 + θ') * Eh := by
          simp only [E]; rw [hθ']; ring
        have h1 : (2 * M.u + M.u ^ 2) * |p| ≤ θ' * |p| := mul_le_mul_of_nonneg_right h2u hp0
        have h2 : (1 + M.u) * e ≤ (1 + θ') * e := by
          apply mul_le_mul_of_nonneg_right _ he0; nlinarith
        nlinarith
      calc |M.fl (s + q) - (S + p)| ≤ M.u * |s + q| + E + (M.u * |p| + e) := by linarith
        _ ≤ M.u * (T + |p| + E + (M.u * |p| + e)) + E + (M.u * |p| + e) := by gcongr
        _ ≤ _ := key
    have := ih (j + 1) (M.fl (s + q)) (S + p) (T + |p|) (Eh + e) (by omega) (M.fl_rep _)
      ((abs_add_le _ _).trans (by linarith)) (by linarith) hnew
      (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.map_cons, List.sum_cons, List.length_cons, flSumFrom_cons] at this ⊢
    rw [show j + (L.length + 1) = j + 1 + L.length by omega]
    have e1 : S + p + (L.map fun t => t.1).sum = S + (p + (L.map fun t => t.1).sum) := by ring
    have e2 : T + |p| + (L.map fun t => |t.1|).sum = T + (|p| + (L.map fun t => |t.1|).sum) := by
      ring
    have e3 : Eh + e + (L.map fun t => t.2.2).sum = Eh + (e + (L.map fun t => t.2.2).sum) := by
      ring
    rw [e1, e2, e3] at this
    exact this

/-- **The two-sided bound for a signed sum** started at `0.0`: with `K` terms,
`|ŝ − Σp| ≤ θ_K Σ|p| + (1 + θ_K) Σe`. -/
theorem flSum_abs (L : List (ℝ × ℝ × ℝ)) (hL : ∀ t ∈ L, M.AbsTerm t) :
    |M.flSumFrom 0 (L.map fun t => t.2.1) - (L.map fun t => t.1).sum| ≤
      M.θ L.length * (L.map fun t => |t.1|).sum +
        (1 + M.θ L.length) * (L.map fun t => t.2.2).sum := by
  cases L with
  | nil => simp
  | cons t L =>
    obtain ⟨hqr, hq, he0⟩ := hL t (List.mem_cons_self ..)
    simp only [List.map_cons]
    rw [M.flSumFrom_zero_cons _ hqr]
    have hθ1 : M.θ 1 = M.u := by simp [θ]
    have := M.flSum_abs_aux L 1 t.2.1 t.1 |t.1| t.2.2 le_rfl hqr le_rfl he0
      (by rw [hθ1]; nlinarith [M.u_pos]) (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.sum_cons, List.length_cons] at this ⊢
    rw [show L.length + 1 = 1 + L.length by omega]
    exact this


/-! ### List bookkeeping -/

theorem map4_snd (xs : List ℝ) (f g : ℝ → ℝ) (c e : ℝ) :
    ((xs.map fun v => (f v, g v, c, e)).map fun t => t.2.1) = xs.map g := by
  induction xs with
  | nil => simp
  | cons v vs ih => simp only [List.map_cons] at ih ⊢; rw [ih]

theorem map4_sum_c (xs : List ℝ) (f g : ℝ → ℝ) (c e : ℝ) :
    ((xs.map fun v => (f v, g v, c, e)).map fun t => t.2.2.1 * t.1).sum = c * (xs.map f).sum := by
  induction xs with
  | nil => simp
  | cons v vs ih => simp only [List.map_cons, List.sum_cons] at ih ⊢; rw [ih]; ring

theorem map4_sum_e (xs : List ℝ) (f g : ℝ → ℝ) (c e : ℝ) :
    ((xs.map fun v => (f v, g v, c, e)).map fun t => t.2.2.2).sum = xs.length * e := by
  induction xs with
  | nil => simp
  | cons v vs ih => simp only [List.map_cons, List.sum_cons, List.length_cons] at ih ⊢; rw [ih]; push_cast; ring

theorem map4_sum_ce (xs : List ℝ) (f g : ℝ → ℝ) (c e : ℝ) :
    ((xs.map fun v => (f v, g v, c, e)).map fun t => t.2.2.1 * t.1 + t.2.2.2).sum =
      c * (xs.map f).sum + xs.length * e := by
  induction xs with
  | nil => simp
  | cons v vs ih =>
    simp only [List.map_cons, List.sum_cons, List.length_cons] at ih ⊢; rw [ih]; push_cast; ring

/-! ### `eta_times`, `e_dot`, BK-NRM, BK-ABS as the code writes them -/

theorem fl_nat_eta {N : ℕ} (hN : N < 2 ^ 53) : M.fl (N * M.η) = N * M.η :=
  M.fl_exact _ (M.rep_nat_eta N hN)

/-- `e_dot(N, P) = add_up(mul_up(gamma_up(N), P), eta_times(N))` (`FO.cpp:129-131`). -/
noncomputable def eDot (N : ℕ) (P : ℝ) : ℝ := M.addUp (M.mulUp (M.gammaUp N) P) (M.fl (N * M.η))

/-- `nrm2_hi_from_sumsq(s, N) = sqrt_up(div_up(add_up(s, eta_times(N)), sub_dn(1.0, gamma_up(N))))`
(`FO.cpp:133-141`; the `s = NaN/+inf` branches are outside the no-overflow model). -/
noncomputable def nrm2Hi (s : ℝ) (N : ℕ) : ℝ :=
  M.sqrtUp (M.divUp (M.addUp s (M.fl (N * M.η))) (M.subDn 1 (M.gammaUp N)))

/-- `nrm2_lo_from_sumsq(s, N)`: `t = max(0, sub_dn(s, eta_times(N)))`,
`q = max(0, div_dn(t, add_up(1.0, gamma_up(N))))`, `sqrt_dn(q)` (`FO.cpp:143-163`, including the
declared clamp of the quotient at 0). -/
noncomputable def nrm2Lo (s : ℝ) (N : ℕ) : ℝ :=
  M.sqrtDn (max 0 (M.divDn (max 0 (M.subDn s (M.fl (N * M.η)))) (M.addUp 1 (M.gammaUp N))))

/-- `sum_squares(x)`: `s = 0; s += v*v` (`FO.cpp:165-172`). -/
noncomputable def sumSquares (xs : List ℝ) : ℝ := M.flSumFrom 0 (xs.map fun v => M.fl (v * v))

/-- `sum_abs_hi(x) = mul_up(fl(Σ|x_i|), add_up(1.0, gamma_up(n)))` (`FO.cpp:182-188`). -/
noncomputable def sumAbsHi (xs : List ℝ) : ℝ :=
  M.mulUp (M.flSumFrom 0 (xs.map fun v => |v|)) (M.addUp 1 (M.gammaUp xs.length))

/-- **BK-DOT through `e_dot`** (`FO.h:81-83`): `θ_N T + (1 + θ_N)·N·η/2 ≤ E_dot(N, P)` whenever
`0 ≤ T ≤ P` — the right-hand side of `flSum_abs` for `N` products, each with absolute error `η/2`. -/
theorem eDot_ge {N : ℕ} (hN : N ≤ 2 ^ 26) {T P : ℝ} (hT : 0 ≤ T) (hTP : T ≤ P) :
    M.θ N * T + (1 + M.θ N) * (N * (M.η / 2)) ≤ M.eDot N P := by
  have hK := M.nat_mul_u_lt_one hN
  have hθ := M.θ_le_gam hK
  obtain ⟨hg, hg20⟩ := M.gammaUp_bounds hN
  have hθ1 : M.θ N ≤ 1 := hθ.trans (hg.trans (hg20.trans (by norm_num)))
  have hθ0 := M.θ_nonneg N
  have hN53 : N < 2 ^ 53 := lt_of_le_of_lt hN (by norm_num)
  have h1 : M.θ N * T ≤ M.gammaUp N * P := mul_le_mul (hθ.trans hg) hTP hT (by linarith)
  have h2 : (1 + M.θ N) * (N * (M.η / 2)) ≤ N * M.η := by
    have : 0 ≤ (N : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg N) M.η_pos.le
    nlinarith
  have h3 := M.mulUp_ge (M.gammaUp N) P
  have h4 := M.addUp_ge (M.mulUp (M.gammaUp N) P) (M.fl (N * M.η))
  have hfe := M.fl_nat_eta hN53
  simp only [eDot]
  linarith

/-- The positive denominators of BK-NRM: `0 < sub_dn(1, Γ(N)) ≤ 1 − Γ(N)`. -/
theorem denom_hi {N : ℕ} (hN : N ≤ 2 ^ 26) :
    0 < M.subDn 1 (M.gammaUp N) ∧ M.subDn 1 (M.gammaUp N) ≤ 1 - M.gammaUp N := by
  obtain ⟨_, hg20⟩ := M.gammaUp_bounds hN
  have hu16 : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hη16 : M.η ≤ 1 / 16 := M.η_le_u.trans hu16
  have hg : M.gammaUp N ≤ 1 / 16 := hg20.trans (by norm_num)
  refine ⟨?_, M.subDn_le _ _⟩
  set x := 1 - M.gammaUp N
  have hx : 15 / 16 ≤ x := by simp only [x]; linarith
  have hfl := M.fl_err x
  rw [abs_of_nonneg (show (0 : ℝ) ≤ x by linarith)] at hfl
  have hflx : 1 / 2 ≤ M.fl x := by
    have h1 := (abs_le.mp hfl).1
    have h2 : M.u * x ≤ 1 / 16 * x := mul_le_mul_of_nonneg_right hu16 (by linarith)
    nlinarith
  have hp := M.pred_ge (M.fl x) (M.fl_rep x) (by linarith)
  have h3 : M.fl x * (1 - 2 * M.u) ≥ M.fl x * (7 / 8) :=
    mul_le_mul_of_nonneg_left (by linarith) (by linarith)
  show 0 < M.pred (M.fl x)
  nlinarith

/-- **BK-NRM, upper** (`FO.h:85-86`): if the computed sum of squares satisfies the lower bound
`(1 − N u)·S − N·η/2 ≤ ŝ` of `N` rounded squares, then `√S ≤ nrm2_hi(ŝ, N)`. -/
theorem nrm2Hi_ge {N : ℕ} (hN : N ≤ 2 ^ 26) {S s : ℝ} (hS : 0 ≤ S)
    (hs : (1 - N * M.u) * S - N * (M.η / 2) ≤ s) : √S ≤ M.nrm2Hi s N := by
  have hK := M.nat_mul_u_lt_one hN
  obtain ⟨hg, hg20⟩ := M.gammaUp_bounds hN
  have hgN : (N : ℝ) * M.u ≤ M.gammaUp N := (M.gam_ge_mul hK).trans hg
  have hg1 : M.gammaUp N < 1 := hg20.trans_lt (by norm_num)
  obtain ⟨hD0, hD⟩ := M.denom_hi hN
  have hN53 : N < 2 ^ 53 := lt_of_le_of_lt hN (by norm_num)
  set D := M.subDn 1 (M.gammaUp N)
  set A := M.addUp s (M.fl (N * M.η))
  have hA : (1 - M.gammaUp N) * S ≤ A := by
    have h1 : s + M.fl (N * M.η) ≤ A := M.addUp_ge s (M.fl (N * M.η))
    have hfe := M.fl_nat_eta hN53
    have : (1 - M.gammaUp N) * S ≤ (1 - N * M.u) * S := mul_le_mul_of_nonneg_right (by linarith) hS
    have : 0 ≤ (N : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg N) M.η_pos.le
    linarith
  have hAD : S ≤ A / D := by
    rw [le_div_iff₀ hD0]
    calc S * D ≤ S * (1 - M.gammaUp N) := mul_le_mul_of_nonneg_left hD hS
      _ ≤ A := by linarith
  have h2 := M.divUp_ge A D
  have h3 := M.sqrtUp_ge (M.divUp A D)
  calc √S ≤ √(M.divUp A D) := Real.sqrt_le_sqrt (hAD.trans h2)
    _ ≤ _ := h3

/-- **BK-NRM, lower** (`FO.h:87-89`): if `ŝ ≤ (1 + γ_N)·S + N·η` then `nrm2_lo(ŝ, N) ≤ √S`, for
`nrm2Lo` WITH both of the code's clamps — the only form this theorem covers. That the clamps are
not needed for the inequality is argued here, not proved: no clamp-free form is stated, and the real
model cannot state one faithfully (in Lean `√` of a negative is `0`; in binary64 `sqrt(−η)` is NaN,
which is what the clamps prevent). -/
theorem nrm2Lo_le {N : ℕ} (hN : N ≤ 2 ^ 26) {S s : ℝ} (hS : 0 ≤ S)
    (hs : s ≤ (1 + M.gam N) * S + N * M.η) : M.nrm2Lo s N ≤ √S := by
  obtain ⟨hg, _⟩ := M.gammaUp_bounds hN
  have hK := M.nat_mul_u_lt_one hN
  have hgam0 : 0 ≤ M.gam N := (M.gam_ge_mul hK).trans' (mul_nonneg (Nat.cast_nonneg N) M.u_pos.le)
  have hN53 : N < 2 ^ 53 := lt_of_le_of_lt hN (by norm_num)
  set D := M.addUp 1 (M.gammaUp N)
  have hD : 1 + M.gam N ≤ D := (M.addUp_ge 1 _).trans' (by linarith)
  have hD0 : 0 < D := by linarith
  set t := max 0 (M.subDn s (M.fl (N * M.η)))
  have ht : t ≤ max 0 (s - N * M.η) := by
    have h1 := M.subDn_le s (M.fl (N * M.η))
    have hfe := M.fl_nat_eta hN53
    exact max_le_max le_rfl (by linarith)
  have ht0 : 0 ≤ t := le_max_left _ _
  have hq : max 0 (M.divDn t D) ≤ S := by
    apply max_le hS
    refine (M.divDn_le t D).trans ?_
    rw [div_le_iff₀ hD0]
    rcases le_total (s - N * M.η) 0 with h | h
    · have : t ≤ 0 := ht.trans (by simp [h])
      nlinarith
    · have : t ≤ s - N * M.η := ht.trans (by simp [h])
      have : (1 + M.gam N) * S ≤ D * S := mul_le_mul_of_nonneg_right hD hS
      nlinarith
  calc M.nrm2Lo s N ≤ √(max 0 (M.divDn t D)) := M.sqrtDn_le _
    _ ≤ √S := Real.sqrt_le_sqrt hq

/-- The computed sum of squares of `N ≤ 2²⁶` numbers satisfies both BK-NRM premises. That the
numbers are stored doubles is not needed: the square of any real is rounded within the error of
`fl_err`. -/
theorem sumSquares_bounds_any (xs : List ℝ) (hN : xs.length ≤ 2 ^ 26) :
    (1 - xs.length * M.u) * (xs.map fun v => v * v).sum - xs.length * (M.η / 2) ≤
        M.sumSquares xs ∧
      M.sumSquares xs ≤ (1 + M.gam xs.length) * (xs.map fun v => v * v).sum +
        xs.length * M.η := by
  have hu := M.u_pos
  have hu1 : M.u ≤ 1 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
  set S := (xs.map fun v => v * v).sum
  have hS0 : 0 ≤ S := by
    apply List.sum_nonneg
    simp only [List.mem_map]
    rintro _ ⟨v, _, rfl⟩
    exact mul_self_nonneg v
  have hflsq : ∀ v, |M.fl (v * v) - v * v| ≤ M.u * (v * v) + M.η / 2 := fun v => by
    have := M.fl_err (v * v); rwa [abs_of_nonneg (mul_self_nonneg v)] at this
  constructor
  · let L := xs.map fun v => (v * v, M.fl (v * v), 1 - M.u, M.η / 2)
    have hL : ∀ t ∈ L, M.LowTerm t := by
      intro t ht
      obtain ⟨v, -, rfl⟩ := List.mem_map.mp ht
      refine ⟨M.fl_rep _, mul_self_nonneg v, M.fl_nonneg_of_nonneg _ (mul_self_nonneg v),
        by linarith, by linarith [M.η_pos], ?_⟩
      have := (abs_le.mp (hflsq v)).1; simp only; linarith
    have h := M.flSum_lower L hL
    have e1 : (L.map fun t => t.2.1) = xs.map fun v => M.fl (v * v) := map4_snd _ _ _ _ _
    have e2 : (L.map fun t => t.2.2.1 * t.1).sum = (1 - M.u) * S := map4_sum_c _ _ _ _ _
    have e3 : (L.map fun t => t.2.2.2).sum = xs.length * (M.η / 2) := map4_sum_e _ _ _ _ _
    have hlen : L.length = xs.length := by simp [L]
    rw [e1, e2, e3, hlen] at h
    have hb : 1 - xs.length * M.u ≤ (1 - M.u) ^ xs.length := by
      have := one_add_mul_le_pow (show (-2 : ℝ) ≤ -M.u by linarith) xs.length
      simpa [sub_eq_add_neg, mul_neg] using this
    have hpow : (1 - M.u) ^ (xs.length - 1) * ((1 - M.u) * S) = (1 - M.u) ^ xs.length * S := by
      rcases Nat.eq_zero_or_pos xs.length with h0 | h0
      · have : xs = [] := List.length_eq_zero_iff.mp h0
        simp [S, this]
      · rw [← mul_assoc, ← pow_succ, Nat.sub_add_cancel h0]
    simp only [sumSquares]
    rw [hpow] at h
    nlinarith [mul_le_mul_of_nonneg_right hb hS0]
  · rcases Nat.eq_zero_or_pos xs.length with hx0 | hxpos
    · have : xs = [] := List.length_eq_zero_iff.mp hx0
      subst this; simp [sumSquares, S, gam]
    let L := xs.map fun v => (v * v, M.fl (v * v), 1 + M.u, M.η / 2)
    have hL : ∀ t ∈ L, M.UpTerm t := by
      intro t ht
      obtain ⟨v, -, rfl⟩ := List.mem_map.mp ht
      refine ⟨M.fl_rep _, mul_self_nonneg v, M.fl_nonneg_of_nonneg _ (mul_self_nonneg v),
        by linarith, by linarith [M.η_pos], ?_⟩
      have := (abs_le.mp (hflsq v)).2; simp only; linarith
    have h := M.flSum_upper L hL
    have e1 : (L.map fun t => t.2.1) = xs.map fun v => M.fl (v * v) := map4_snd _ _ _ _ _
    have e2 : (L.map fun t => t.2.2.1 * t.1 + t.2.2.2).sum =
        (1 + M.u) * S + xs.length * (M.η / 2) := map4_sum_ce _ _ _ _ _
    have hlen : L.length = xs.length := by simp [L]
    rw [e1, e2, hlen] at h
    have hK := M.nat_mul_u_lt_one hN
    have hθ := M.θ_le_gam hK
    have hθ1 : M.θ xs.length ≤ 1 := by
      obtain ⟨hg, hg20⟩ := M.gammaUp_bounds hN
      exact hθ.trans (hg.trans (hg20.trans (by norm_num)))
    have hp1 : (1 + M.u) ^ (xs.length - 1) * (1 + M.u) ≤ 1 + M.θ xs.length := by
      rw [← pow_succ, Nat.sub_add_cancel hxpos]; simp [θ]
    have hp0 : (1 + M.u) ^ (xs.length - 1) ≤ 1 + M.θ xs.length := by
      have := pow_le_pow_right₀ (by linarith : (1 : ℝ) ≤ 1 + M.u) (Nat.sub_le xs.length 1)
      simp only [θ]; linarith
    have hη0 : 0 ≤ (xs.length : ℝ) * (M.η / 2) :=
      mul_nonneg (Nat.cast_nonneg _) (by linarith [M.η_pos])
    simp only [sumSquares]
    have : (1 + M.u) ^ (xs.length - 1) * ((1 + M.u) * S + xs.length * (M.η / 2)) ≤
        (1 + M.θ xs.length) * S + 2 * (xs.length * (M.η / 2)) := by
      have h1 : (1 + M.u) ^ (xs.length - 1) * ((1 + M.u) * S) ≤ (1 + M.θ xs.length) * S := by
        rw [← mul_assoc]; exact mul_le_mul_of_nonneg_right hp1 hS0
      have h2 : (1 + M.u) ^ (xs.length - 1) * (xs.length * (M.η / 2)) ≤
          2 * (xs.length * (M.η / 2)) :=
        mul_le_mul_of_nonneg_right (hp0.trans (by linarith)) hη0
      linarith
    have : (1 + M.θ xs.length) * S ≤ (1 + M.gam xs.length) * S :=
      mul_le_mul_of_nonneg_right (by linarith) hS0
    nlinarith

/-- The computed sum of squares of `N ≤ 2²⁶` doubles satisfies both BK-NRM premises. -/
theorem sumSquares_bounds (xs : List ℝ) (hrep : ∀ x ∈ xs, M.rep x) (hN : xs.length ≤ 2 ^ 26) :
    (1 - xs.length * M.u) * (xs.map fun v => v * v).sum - xs.length * (M.η / 2) ≤
        M.sumSquares xs ∧
      M.sumSquares xs ≤ (1 + M.gam xs.length) * (xs.map fun v => v * v).sum +
        xs.length * M.η := by
  have _ := hrep
  exact M.sumSquares_bounds_any xs hN

/-- **`nrm2_hi`, `nrm2_lo` of a stored vector** (`FO.cpp:174-180`): for `N ≤ 2²⁶` doubles,
`nrm2_lo(x) ≤ ‖x‖₂ ≤ nrm2_hi(x)`. Proved. -/
theorem nrm2_sound (xs : List ℝ) (hrep : ∀ x ∈ xs, M.rep x) (hN : xs.length ≤ 2 ^ 26) :
    M.nrm2Lo (M.sumSquares xs) xs.length ≤ √((xs.map fun v => v * v).sum) ∧
      √((xs.map fun v => v * v).sum) ≤ M.nrm2Hi (M.sumSquares xs) xs.length := by
  obtain ⟨h1, h2⟩ := M.sumSquares_bounds xs hrep hN
  have hS0 : 0 ≤ (xs.map fun v => v * v).sum := List.sum_nonneg (by
    simp only [List.mem_map]; rintro _ ⟨v, _, rfl⟩; exact mul_self_nonneg v)
  exact ⟨M.nrm2Lo_le hN hS0 h2, M.nrm2Hi_ge hN hS0 h1⟩

/-- **The upper bound of a computed norm holds for any list of at most `2²⁶` reals.** `nrm2_sound`
asks for stored doubles; the laws of the model do not say that `succ` returns one. This form also
covers entries that were rounded outward. -/
theorem nrm2Hi_any (xs : List ℝ) (hN : xs.length ≤ 2 ^ 26) :
    √((xs.map fun v => v * v).sum) ≤ M.nrm2Hi (M.sumSquares xs) xs.length :=
  M.nrm2Hi_ge hN (List.sum_nonneg (by
    simp only [List.mem_map]; rintro _ ⟨v, _, rfl⟩; exact mul_self_nonneg v))
    (M.sumSquares_bounds_any xs hN).1

/-- A computed difference, its size stepped up (`succ(|fl(x − y)|)`), bounds the size of the exact
difference. -/
theorem abs_sub_le_succ (x y : ℝ) : |x - y| ≤ M.succ |M.fl (x - y)| := by
  rcases le_total 0 (x - y) with h | h
  · rw [abs_of_nonneg h, abs_of_nonneg (M.fl_nonneg_of_nonneg _ h)]
    exact M.out_up _
  · have h' : 0 ≤ -(x - y) := by linarith
    have e : |M.fl (x - y)| = M.fl (-(x - y)) := by
      rw [M.fl_neg, ← abs_neg, ← M.fl_neg, abs_of_nonneg (M.fl_nonneg_of_nonneg _ h')]
    rw [abs_of_nonpos h, e]
    exact M.out_up _

/-- **BK-ABS, `sum_abs_hi`** (`FO.h:98-99`): for `N ≤ 2²⁶` doubles, `Σ|x_i| ≤ sum_abs_hi(x)`.
Proved. -/
theorem sumAbsHi_ge (xs : List ℝ) (hrep : ∀ x ∈ xs, M.rep x) (hN : xs.length ≤ 2 ^ 26) :
    (xs.map fun v => |v|).sum ≤ M.sumAbsHi xs := by
  have hu := M.u_pos
  have hu1 : M.u ≤ 1 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
  set S := (xs.map fun v => |v|).sum
  have hS0 : 0 ≤ S := by
    apply List.sum_nonneg
    simp only [List.mem_map]
    rintro _ ⟨v, _, rfl⟩
    exact abs_nonneg v
  let L := xs.map fun v => (|v|, |v|, (1 : ℝ), (0 : ℝ))
  have hL : ∀ t ∈ L, M.LowTerm t := by
    intro t ht
    obtain ⟨v, hv, rfl⟩ := List.mem_map.mp ht
    exact ⟨M.rep_abs v (hrep v hv), abs_nonneg v, abs_nonneg v, by norm_num, le_rfl, by simp⟩
  have h := M.flSum_lower L hL
  have e1 : (L.map fun t => t.2.1) = xs.map fun v => |v| := map4_snd _ _ _ _ _
  have e2 : (L.map fun t => t.2.2.1 * t.1).sum = S := by
    rw [map4_sum_c]; simp [S]
  have e3 : (L.map fun t => t.2.2.2).sum = 0 := by rw [map4_sum_e]; simp
  have hlen : L.length = xs.length := by simp [L]
  rw [e1, e2, e3, hlen, sub_zero] at h
  set sh := M.flSumFrom 0 (xs.map fun v => |v|)
  have hK := M.nat_mul_u_lt_one hN
  obtain ⟨hg, _⟩ := M.gammaUp_bounds hN
  -- (1 − u)^{N−1}(1 + γ_N) ≥ 1
  have hb : 1 - (xs.length - 1 : ℕ) * M.u ≤ (1 - M.u) ^ (xs.length - 1) := by
    have := one_add_mul_le_pow (show (-2 : ℝ) ≤ -M.u by linarith) (xs.length - 1)
    simpa [sub_eq_add_neg, mul_neg] using this
  have hkey : 1 ≤ (1 - M.u) ^ (xs.length - 1) * (1 + M.gam xs.length) := by
    have hpos : 0 < 1 - (xs.length : ℝ) * M.u := by linarith
    have hg' : 1 + M.gam xs.length = 1 / (1 - xs.length * M.u) := by
      simp only [gam]; field_simp; ring
    rw [hg', mul_one_div, le_div_iff₀ hpos, one_mul]
    rcases Nat.eq_zero_or_pos xs.length with h0 | h0
    · simp [h0]
    · have : ((xs.length - 1 : ℕ) : ℝ) = xs.length - 1 := by
        rw [Nat.cast_sub h0]; simp
      rw [this] at hb
      nlinarith
  have hsh0 : 0 ≤ sh := M.flSumFrom_nonneg_of _ (by
    simp only [List.mem_map]; rintro _ ⟨v, _, rfl⟩; exact abs_nonneg v)
  have h1 : S ≤ sh * (1 + M.gam xs.length) := by
    calc S ≤ (1 - M.u) ^ (xs.length - 1) * (1 + M.gam xs.length) * S := by nlinarith
      _ ≤ sh * (1 + M.gam xs.length) := by
        have : 0 ≤ 1 + M.gam xs.length := by
          have := (M.gam_ge_mul hK).trans' (mul_nonneg (Nat.cast_nonneg _) hu.le); linarith
        nlinarith [mul_le_mul_of_nonneg_right h this]
  have h2 : sh * (1 + M.gam xs.length) ≤ sh * M.addUp 1 (M.gammaUp xs.length) :=
    mul_le_mul_of_nonneg_left ((M.addUp_ge 1 _).trans' (by linarith)) hsh0
  exact h1.trans (h2.trans (M.mulUp_ge _ _))

end FPModel

end QpKernelProofs
