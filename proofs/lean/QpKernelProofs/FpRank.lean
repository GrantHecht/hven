import QpKernelProofs.FpSigma
import QpKernelProofs.RankCert

/-!
# 10a. R-FP and G-FP as implemented: `certify_rank` and `grow_sigma` are sound

Code: **re-pinned to `origin/qp-kernel` @ `61aad73a5`** (fix `5aa47d959`),
`src/qp/kernel/rank_certificate.cpp` (`RC.cpp:L` at `61aad73a5`): `rank_body` (`RC.cpp:279-347`) and
`grow_body` (`RC.cpp:355-375`). Preconditions as in `FpSigma` (`FpEnvGuard` active, no overflow,
finite double inputs, term counts within `Γ`'s range); `σ_lo` is a finite positive double
(`sigma_usable`; the `m = 0`, `σ_lo = +∞` branch is outside the real model).

**`c_hi` is the code's formula at `61aad73a5`**: `c_hi = c₂ +up ((G_hi /up σ) /up σ) +up (e_r /up σ)`
(`RC.cpp:333-335`), transcribed operation by operation by `cHi`. The fix also refuses a reading
unless every reported upper bound and every up-rounded term is finite and `> 0` (`RC.cpp:336-337`,
`positive_finite_all`); refusals only narrow the set of valid outputs, so they do not affect these
soundness theorems (and with the formulas as written they never fire). History: the code at
`a4a67e874` computed `G_hi /up (σ ×dn σ)`, which has the WRONG SIGN when `σ ×dn σ` underflows to
`−η` (`FpNecessity.chi_term_wrong_sign`); the defect was reachable (reproduced bit for bit on the
C++: `c_hi = −0x1.bb67ae8584caap+537` before the fix, `+0x1.b6fb671752a8cp+540` after, on the
review's input) and is FIXED at `61aad73a5`. `d_lo`, `d_hi`, `s_lo`, `σ_new` are unchanged from
`a4a67e874`.

Arithmetic: `FPModel` is binary64 with UNBOUNDED exponent. Scope: these theorems take no
no-overflow argument; they apply to the code only for executions in which no floating-point
operation overflows, under the modelling premise stated in `FpModel` (that a finite binary64 result
equals the unbounded-exponent one — IEEE 754's definition of overflow, not a Lean theorem).
`FPModel.fl64_eq_of_finite` holds by unfolding `fl64` and does not discharge that premise.

Exact cores in coordinates (`Matrix`, `vn`), with `c*` any least-squares solution — the normal
equations `Aᵀ(a − Ac*) = 0` (equivalently `Ac* = Pa`) — and `d* = ‖a − Ac*‖ = min_c ‖a − Ac‖`
(`ls_min`): `coordR1`, `coordR2`, `coordR3`, `coordG`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-! ### Exact cores in coordinates -/

section Exact

variable {n m : Type*} [Fintype n] [Fintype m]

theorem dot_mulVec_eq (A : Matrix n m ℝ) (r : n → ℝ) (w : m → ℝ) :
    r ⬝ᵥ (A *ᵥ w) = (Aᵀ *ᵥ r) ⬝ᵥ w := by
  rw [dotProduct_mulVec, mulVec_transpose]

theorem vn_sq_eq (v : n → ℝ) : vn v * vn v = v ⬝ᵥ v := by
  rw [← sq, vn_sq]

/-- Least squares: a solution of the normal equations minimizes `‖a − Ac‖`. -/
theorem ls_min (A : Matrix n m ℝ) (a : n → ℝ) (cs : m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0)
    (c : m → ℝ) : vn (a - A *ᵥ cs) ≤ vn (a - A *ᵥ c) := by
  apply Real.sqrt_le_sqrt
  have e : a - A *ᵥ c = (a - A *ᵥ cs) + A *ᵥ (cs - c) := by
    rw [mulVec_sub]; abel
  have h0 : (a - A *ᵥ cs) ⬝ᵥ (A *ᵥ (cs - c)) = 0 := by
    rw [dot_mulVec_eq, hcs, zero_dotProduct]
  rw [e]
  simp only [add_dotProduct, dotProduct_add, h0, dotProduct_comm (A *ᵥ (cs - c)) (a - A *ᵥ cs)]
  linarith [dot_self_nonneg (A *ᵥ (cs - c))]

/-- **Theorem R (R1), coordinates**: `0 < σ ≤ σ_min(A)`, any `ĉ`, `‖(a − Aĉ) − r̂‖ ≤ e_r` ⇒ for every
`c`, `‖r̂‖ − ‖Aᵀr̂‖/σ − e_r ≤ ‖a − Ac‖`; in particular `≤ d*`. -/
theorem coordR1 (A : Matrix n m ℝ) {σ : ℝ} (hσ : 0 < σ) (hA : ∀ v, σ * vn v ≤ vn (A *ᵥ v))
    (a : n → ℝ) (ch : m → ℝ) (rh : n → ℝ) (er : ℝ) (her : vn ((a - A *ᵥ ch) - rh) ≤ er)
    (c : m → ℝ) : vn rh - vn (Aᵀ *ᵥ rh) / σ - er ≤ vn (a - A *ᵥ c) := by
  set w := ch - c
  set g := vn (Aᵀ *ᵥ rh)
  set x := g / σ
  set t := vn (A *ᵥ w)
  have e : a - A *ᵥ c = (rh + A *ᵥ w) + ((a - A *ᵥ ch) - rh) := by
    simp only [w, mulVec_sub]; abel
  have h1 : vn (a - A *ᵥ c) ≥ vn (rh + A *ᵥ w) - er := by
    have := vn_sub_le (a - A *ᵥ c) ((a - A *ᵥ ch) - rh)
    rw [show a - A *ᵥ c - (a - A *ᵥ ch - rh) = rh + A *ᵥ w by rw [e]; abel] at this
    linarith
  have hx0 : 0 ≤ x := div_nonneg (vn_nonneg _) hσ.le
  have hw : vn w ≤ t / σ := by rw [le_div_iff₀ hσ, mul_comm]; exact hA w
  have hdot : |rh ⬝ᵥ (A *ᵥ w)| ≤ x * t := by
    rw [dot_mulVec_eq]
    calc |(Aᵀ *ᵥ rh) ⬝ᵥ w| ≤ g * vn w := abs_dot_le _ _
      _ ≤ g * (t / σ) := mul_le_mul_of_nonneg_left hw (vn_nonneg _)
      _ = x * t := by ring
  have hsq : vn (rh + A *ᵥ w) ^ 2 = vn rh ^ 2 + 2 * (rh ⬝ᵥ (A *ᵥ w)) + t ^ 2 := by
    simp only [vn_sq, t, add_dotProduct, dotProduct_add, dotProduct_comm (A *ᵥ w) rh]; ring
  have h2 : vn rh - x ≤ vn (rh + A *ᵥ w) := by
    rcases le_or_gt (vn rh - x) 0 with h | h
    · exact h.trans (vn_nonneg _)
    · apply le_of_sq_le_sq' (vn_nonneg _)
      rw [hsq]
      have := neg_abs_le (rh ⬝ᵥ (A *ᵥ w))
      nlinarith [sq_nonneg (t - x), vn_nonneg (A *ᵥ w)]
  linarith

/-- **Theorem R (R2), coordinates**: `‖a − Aĉ‖ ≤ ‖r̂‖ + e_r` (so `d* ≤ ‖r̂‖ + e_r`). -/
theorem coordR2 (A : Matrix n m ℝ) (a : n → ℝ) (ch : m → ℝ) (rh : n → ℝ) (er : ℝ)
    (her : vn ((a - A *ᵥ ch) - rh) ≤ er) : vn (a - A *ᵥ ch) ≤ vn rh + er := by
  have := vn_add_le rh ((a - A *ᵥ ch) - rh)
  rw [add_sub_cancel] at this
  linarith

/-- **Theorem R (R3), coordinates**: for `c*` with `Aᵀ(a − Ac*) = 0`,
`‖c* − ĉ‖ ≤ ‖Aᵀr̂‖/σ² + e_r/σ`. -/
theorem coordR3 (A : Matrix n m ℝ) {σ : ℝ} (hσ : 0 < σ) (hA : ∀ v, σ * vn v ≤ vn (A *ᵥ v))
    (a : n → ℝ) (ch cs : m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) (rh : n → ℝ) (er : ℝ)
    (her : vn ((a - A *ᵥ ch) - rh) ≤ er) :
    vn (cs - ch) ≤ vn (Aᵀ *ᵥ rh) / σ ^ 2 + er / σ := by
  set w := cs - ch
  set g := vn (Aᵀ *ᵥ rh)
  set t := vn (A *ᵥ w)
  have hAw : A *ᵥ w = rh + ((a - A *ᵥ ch) - rh) - (a - A *ᵥ cs) := by
    simp only [w, mulVec_sub]; abel
  have hw : vn w ≤ t / σ := by rw [le_div_iff₀ hσ, mul_comm]; exact hA w
  have hcross : (A *ᵥ w) ⬝ᵥ (a - A *ᵥ cs) = 0 := by
    rw [dotProduct_comm, dot_mulVec_eq, hcs, zero_dotProduct]
  have h1 : (A *ᵥ w) ⬝ᵥ rh ≤ g * (t / σ) := by
    rw [dotProduct_comm, dot_mulVec_eq]
    calc (Aᵀ *ᵥ rh) ⬝ᵥ w ≤ |(Aᵀ *ᵥ rh) ⬝ᵥ w| := le_abs_self _
      _ ≤ g * vn w := abs_dot_le _ _
      _ ≤ g * (t / σ) := mul_le_mul_of_nonneg_left hw (vn_nonneg _)
  have h2 : (A *ᵥ w) ⬝ᵥ ((a - A *ᵥ ch) - rh) ≤ t * er := by
    calc _ ≤ |(A *ᵥ w) ⬝ᵥ ((a - A *ᵥ ch) - rh)| := le_abs_self _
      _ ≤ t * vn ((a - A *ᵥ ch) - rh) := abs_dot_le _ _
      _ ≤ t * er := mul_le_mul_of_nonneg_left her (vn_nonneg _)
  have ht2 : t ^ 2 ≤ (g / σ + er) * t := by
    have e1 : t ^ 2 = (A *ᵥ w) ⬝ᵥ (A *ᵥ w) := vn_sq _
    have e2 : (A *ᵥ w) ⬝ᵥ (A *ᵥ w) = (A *ᵥ w) ⬝ᵥ rh + (A *ᵥ w) ⬝ᵥ ((a - A *ᵥ ch) - rh) -
        (A *ᵥ w) ⬝ᵥ (a - A *ᵥ cs) := by
      nth_rewrite 2 [hAw]
      simp only [dotProduct_sub, dotProduct_add]
    have : g * (t / σ) = g / σ * t := by ring
    rw [e1, e2, hcross]
    nlinarith
  have ht : t ≤ g / σ + er := by
    have ht0 : 0 ≤ t := vn_nonneg _
    rcases ht0.eq_or_lt with h0 | h0
    · rw [← h0]
      have : 0 ≤ er := (vn_nonneg _).trans her
      have : 0 ≤ g / σ := div_nonneg (vn_nonneg _) hσ.le
      linarith
    · nlinarith
  have : vn w ≤ (g / σ + er) / σ := hw.trans (div_le_div_of_nonneg_right ht hσ.le)
  calc vn w ≤ (g / σ + er) / σ := this
    _ = g / σ ^ 2 + er / σ := by field_simp

/-- The pencil function `σ s/√(σ² + s²)` is nondecreasing in `s ≥ 0` (for `σ ≥ 0`). -/
theorem pencil_mono {σ s' s : ℝ} (hσ : 0 ≤ σ) (h0 : 0 ≤ s') (h : s' ≤ s) :
    σ * s' / √(σ ^ 2 + s' ^ 2) ≤ σ * s / √(σ ^ 2 + s ^ 2) := by
  rcases hσ.eq_or_lt with h' | hσ'
  · rw [← h']; simp
  have hD' : 0 < √(σ ^ 2 + s' ^ 2) := Real.sqrt_pos.mpr (by positivity)
  have hD : 0 < √(σ ^ 2 + s ^ 2) := Real.sqrt_pos.mpr (by positivity)
  rw [div_le_div_iff₀ hD' hD]
  have hs : 0 ≤ s := h0.trans h
  have lhs : σ * s' * √(σ ^ 2 + s ^ 2) = √((σ * s') ^ 2 * (σ ^ 2 + s ^ 2)) := by
    rw [Real.sqrt_mul (sq_nonneg _), Real.sqrt_sq (by positivity)]
  have rhs : σ * s * √(σ ^ 2 + s' ^ 2) = √((σ * s) ^ 2 * (σ ^ 2 + s' ^ 2)) := by
    rw [Real.sqrt_mul (sq_nonneg _), Real.sqrt_sq (by positivity)]
  rw [lhs, rhs]
  apply Real.sqrt_le_sqrt
  have : s' ^ 2 ≤ s ^ 2 := pow_le_pow_left₀ h0 h 2
  nlinarith [sq_nonneg σ, mul_le_mul_of_nonneg_left this (sq_nonneg σ),
    mul_le_mul_of_nonneg_left this (pow_nonneg (sq_nonneg σ) 2)]

/-- **Theorem G, coordinates** (rev8 §5.2): `σ ≤ σ_min(A)`, `c*` with `Aᵀ(a − Ac*) = 0`,
`d* = ‖a − Ac*‖`, `s = d*/√(1 + ‖c*‖²)`: `σs/√(σ² + s²)·√(‖v‖² + t²) ≤ ‖Av + ta‖`. -/
theorem coordG (A : Matrix n m ℝ) {σ : ℝ} (hσ : 0 ≤ σ) (hA : ∀ v, σ * vn v ≤ vn (A *ᵥ v))
    (a : n → ℝ) (cs : m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) (v : m → ℝ) (t : ℝ) :
    let s := vn (a - A *ᵥ cs) / √(1 + vn cs ^ 2)
    σ * s / √(σ ^ 2 + s ^ 2) * √(vn v ^ 2 + t ^ 2) ≤ vn (A *ᵥ v + t • a) := by
  intro s
  set d := vn (a - A *ᵥ cs)
  set w := v + t • cs
  set rs := a - A *ᵥ cs
  have hsplit : A *ᵥ v + t • a = A *ᵥ w + t • rs := by
    simp only [w, rs, mulVec_add, mulVec_smul, smul_sub]; abel
  have horth : (A *ᵥ w) ⬝ᵥ rs = 0 := by
    rw [dotProduct_comm, dot_mulVec_eq, hcs, zero_dotProduct]
  have hpyth : vn (A *ᵥ w + t • rs) ^ 2 = vn (A *ᵥ w) ^ 2 + t ^ 2 * d ^ 2 := by
    simp only [vn_sq, d, add_dotProduct, dotProduct_add, dotProduct_smul, smul_dotProduct, horth,
      dotProduct_comm rs (A *ᵥ w), smul_eq_mul]
    ring
  have hAw : σ ^ 2 * vn w ^ 2 ≤ vn (A *ᵥ w) ^ 2 := by
    rw [← mul_pow]; exact pow_le_pow_left₀ (mul_nonneg hσ (vn_nonneg _)) (hA w) 2
  have hv : vn v ≤ vn w + vn cs * |t| := by
    have : v = w - t • cs := by simp [w]
    rw [this]
    calc vn (w - t • cs) ≤ vn w + vn (t • cs) := vn_sub_le _ _
      _ = vn w + vn cs * |t| := by rw [vn_smul, mul_comm]
  have hb := pencil_bound σ d (vn cs) (vn w) |t| (vn v) (vn_nonneg _) hv
  rw [sq_abs] at hb
  have hG : σ ^ 2 * d ^ 2 / ((1 + vn cs ^ 2) * σ ^ 2 + d ^ 2) * (vn v ^ 2 + t ^ 2) ≤
      vn (A *ᵥ v + t • a) ^ 2 := by
    rw [hsplit, hpyth]; nlinarith
  have hd : 0 ≤ d := vn_nonneg _
  have h1 : 0 < 1 + vn cs ^ 2 := by positivity
  have hs : 0 ≤ s := by positivity
  have hsq : s ^ 2 = d ^ 2 / (1 + vn cs ^ 2) := by
    rw [div_pow, Real.sq_sqrt h1.le]
  have hlam : (σ * s / √(σ ^ 2 + s ^ 2)) ^ 2 =
      σ ^ 2 * d ^ 2 / ((1 + vn cs ^ 2) * σ ^ 2 + d ^ 2) := by
    rw [div_pow, Real.sq_sqrt (by positivity), mul_pow, hsq]
    rcases (sq_nonneg σ).eq_or_lt with h0 | h0
    · rw [← h0]; simp
    · field_simp
  apply le_of_sq_le_sq' (vn_nonneg _)
  rw [mul_pow, hlam, Real.sq_sqrt (by positivity)]
  exact hG

end Exact

/-! ### The floating-point computation -/

namespace FPModel

variable (M : FPModel) {n m : ℕ}

/-- `r̂_i`: `s = a_i; s -= A_ik ĉ_k` (`RC.cpp:292-298`); `fl(s − fl(p)) = fl(s + (−fl(p)))`. -/
noncomputable def rhatF (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) :
    Fin n → ℝ :=
  fun i => M.flSumFrom (a i) (List.ofFn fun k => -M.fl (A i k * c k))

/-- `ĝ_k = fl(Σ_i A_ik r̂_i)` (`RC.cpp:299-306`). -/
noncomputable def ghatF (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) :
    Fin m → ℝ :=
  fun k => M.dotFl (fun i => A i k) (M.rhatF A a c)

noncomputable def nrm2HiV {N : ℕ} (x : Fin N → ℝ) : ℝ := M.nrm2Hi (M.sumSquares (List.ofFn x)) N

/-- `e_r := (Γ(m+1) ×up (ν_a +up κ_A ×up c₁)) +up ((mη) ×up sqrt_up(n))` (`RC.cpp:317-318`). -/
noncomputable def eR (κ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.addUp (M.mulUp (M.gammaUp (m + 1)) (M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn c)))))
    (M.mulUp (M.fl (m * M.η)) (M.sqrtUp n))

noncomputable def rhoHi (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.nrm2HiV (M.rhatF A a c)

noncomputable def rhoLo (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.nrm2Lo (M.sumSquares (List.ofFn (M.rhatF A a c))) n

/-- `G_hi := nrm2_hi(ĝ) +up (Γ(n) ×up α_F ×up ρ_hi) +up ((nη) ×up sqrt_up(m))` (`RC.cpp:320-322`). -/
noncomputable def gHi (A : Matrix (Fin n) (Fin m) ℝ) (αF : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.addUp (M.addUp (M.nrm2HiV (M.ghatF A a c))
      (M.mulUp (M.mulUp (M.gammaUp n) αF) (M.rhoHi A a c)))
    (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m))

/-- `d_lo := (ρ_lo −dn e_r) −dn (G_hi /up σ)` (`RC.cpp:324`). -/
noncomputable def dLo (A : Matrix (Fin n) (Fin m) ℝ) (κ αF σ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) :
    ℝ :=
  M.subDn (M.subDn (M.rhoLo A a c) (M.eR κ a c)) (M.divUp (M.gHi A αF a c) σ)

/-- `d_hi := ρ_hi +up e_r` (`RC.cpp:325`). -/
noncomputable def dHi (A : Matrix (Fin n) (Fin m) ℝ) (κ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) : ℝ :=
  M.addUp (M.rhoHi A a c) (M.eR κ a c)

/-- `c_hi := c₂ +up ((G_hi /up σ) /up σ) +up (e_r /up σ)` (`RC.cpp:333-335` at `61aad73a5`; the code
at `a4a67e874` divided by `σ ×dn σ` instead: wrong sign on underflow, fixed). -/
noncomputable def cHi (A : Matrix (Fin n) (Fin m) ℝ) (κ αF σ : ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) :
    ℝ :=
  M.addUp (M.addUp (M.nrm2HiV c) (M.divUp (M.divUp (M.gHi A αF a c) σ) σ))
    (M.divUp (M.eR κ a c) σ)

/-- `s_lo := d_lo /dn sqrt_up(1 +up c_hi ×up c_hi)` (`RC.cpp:361`). -/
noncomputable def sLo (dlo chi : ℝ) : ℝ := M.divDn dlo (M.sqrtUp (M.addUp 1 (M.mulUp chi chi)))

/-- `σ_new := (σ ×dn s_lo) /dn sqrt_up(σ ×up σ +up s_lo ×up s_lo)` (`RC.cpp:368-369`). -/
noncomputable def sigNew (σ s : ℝ) : ℝ :=
  M.divDn (M.mulDn σ s) (M.sqrtUp (M.addUp (M.mulUp σ σ) (M.mulUp s s)))

/-! #### Bulk lemmas -/

theorem vn_sum_le {ι κ : Type*} [Fintype ι] (s : Finset κ) (f : κ → ι → ℝ) :
    vn (∑ k ∈ s, f k) ≤ ∑ k ∈ s, vn (f k) := by
  classical
  induction s using Finset.induction_on with
  | empty => simp [vn, dotProduct]
  | insert k s hk ih =>
    rw [Finset.sum_insert hk, Finset.sum_insert hk]
    exact (vn_add_le _ _).trans (by linarith)

theorem vn_abs {ι : Type*} [Fintype ι] (v : ι → ℝ) : vn (fun i => |v i|) = vn v := by
  simp [vn, dotProduct, abs_mul_abs_self]

theorem nrm2HiV_ge {N : ℕ} (x : Fin N → ℝ) (hx : ∀ i, M.rep (x i)) (hN : N ≤ 2 ^ 26) :
    vn x ≤ M.nrm2HiV x := by
  have := (M.nrm2_sound (List.ofFn x) (fun y hy => by
    obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hy; exact hx i) (by simpa using hN)).2
  simpa [vn, dotProduct, List.map_ofFn, Function.comp_def, List.sum_ofFn, nrm2HiV] using this

theorem nrm2Lo_le_vn {N : ℕ} (x : Fin N → ℝ) (hx : ∀ i, M.rep (x i)) (hN : N ≤ 2 ^ 26) :
    M.nrm2Lo (M.sumSquares (List.ofFn x)) N ≤ vn x := by
  have := (M.nrm2_sound (List.ofFn x) (fun y hy => by
    obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hy; exact hx i) (by simpa using hN)).1
  simpa [vn, dotProduct, List.map_ofFn, Function.comp_def, List.sum_ofFn] using this

theorem sumAbsHi_ge' {N : ℕ} (x : Fin N → ℝ) (hx : ∀ i, M.rep (x i)) (hN : N ≤ 2 ^ 26) :
    ∑ i, |x i| ≤ M.sumAbsHi (List.ofFn x) := by
  have := M.sumAbsHi_ge (List.ofFn x) (fun y hy => by
    obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hy; exact hx i) (by simpa using hN)
  simpa [List.map_ofFn, Function.comp_def, List.sum_ofFn] using this

theorem gammaUp_nonneg {k : ℕ} (hk : k ≤ 2 ^ 26) : 0 ≤ M.gammaUp k :=
  le_trans ((mul_nonneg (Nat.cast_nonneg k) M.u_pos.le).trans
    (M.gam_ge_mul (M.nat_mul_u_lt_one hk))) (M.gammaUp_bounds hk).1

theorem rhatF_rep (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (i : Fin n) : M.rep (M.rhatF A a c i) :=
  M.flSumFrom_rep _ _ (ha i)

theorem ghatF_rep (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ) (k : Fin m) :
    M.rep (M.ghatF A a c k) :=
  M.flSumFrom_rep _ _ M.rep_zero

/-- One entry of `r̂` (`m + 1` terms, the first exact): `|r̂_i − (a − Aĉ)_i| ≤ Γ(m+1)(|a_i| +
Σ_k |A_ik ĉ_k|) + mη`. -/
theorem rhatF_err (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hm : m + 1 ≤ 2 ^ 26) (i : Fin n) :
    |M.rhatF A a c i - (a - A *ᵥ c) i| ≤
      M.gammaUp (m + 1) * (|a i| + ∑ k, |A i k * c k|) + m * M.η := by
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
  have hθ := (M.θ_le_gam (M.nat_mul_u_lt_one hm)).trans (M.gammaUp_bounds hm).1
  have hθ1 : M.θ (m + 1) ≤ 1 := hθ.trans ((M.gammaUp_bounds hm).2.trans (by norm_num))
  have hT : 0 ≤ |a i| + ∑ k, |A i k * c k| := by
    have := Finset.sum_nonneg fun k (_ : k ∈ Finset.univ) => abs_nonneg (A i k * c k)
    have := abs_nonneg (a i); linarith
  have hK0 : 0 ≤ (m : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg m) M.η_pos.le
  nlinarith [mul_le_mul_of_nonneg_right hθ hT, M.θ_nonneg (m + 1)]

/-- The residual error bound: `‖(a − Aĉ) − r̂‖ ≤ Γ(m+1)(‖a‖ + κ Σ|ĉ_k|) + mη√n` for `κ ≥` every
column norm. -/
theorem rhatF_vn_err (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hm : m + 1 ≤ 2 ^ 26) {κ : ℝ}
    (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ) :
    vn ((a - A *ᵥ c) - M.rhatF A a c) ≤
      M.gammaUp (m + 1) * (vn a + κ * ∑ k, |c k|) + m * M.η * √n := by
  set Γ := M.gammaUp (m + 1)
  have hΓ : 0 ≤ Γ := M.gammaUp_nonneg hm
  have hmη : 0 ≤ (m : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg m) M.η_pos.le
  set U : Fin n → ℝ := fun i => |a i| + ∑ k, |A i k * c k|
  have h1 : vn ((a - A *ᵥ c) - M.rhatF A a c) ≤ vn (Γ • U + fun _ => (m : ℝ) * M.η) := by
    apply vn_le_of_abs_le
    intro i
    have := M.rhatF_err A a c ha hm i
    rw [abs_sub_comm] at this
    simpa [U] using this
  have h2 : vn (Γ • U + fun _ => (m : ℝ) * M.η) ≤ Γ * vn U + m * M.η * √n := by
    refine (vn_add_le _ _).trans ?_
    rw [vn_smul, abs_of_nonneg hΓ, vn_const _ hmη, Fintype.card_fin]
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
    have e : ∑ k, |c k| * κ = ∑ k, κ * |c k| := Finset.sum_congr rfl fun _ _ => mul_comm _ _
    linarith
  nlinarith [mul_le_mul_of_nonneg_left h3 hΓ]

/-- The transposed product error: `‖Aᵀr̂ − ĝ‖ ≤ Γ(n) α_F ‖r̂‖ + nη√m`. -/
theorem ghatF_vn_err (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (c : Fin m → ℝ)
    (hn : n ≤ 2 ^ 26) {αF : ℝ} (hαF : frob A ≤ αF) :
    vn (Aᵀ *ᵥ M.rhatF A a c - M.ghatF A a c) ≤
      M.gammaUp n * αF * vn (M.rhatF A a c) + n * M.η * √m := by
  set r := M.rhatF A a c
  set Γ := M.gammaUp n
  have hΓ : 0 ≤ Γ := M.gammaUp_nonneg hn
  have hnη : 0 ≤ (n : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg n) M.η_pos.le
  set Ab : Matrix (Fin m) (Fin n) ℝ := Matrix.of fun k i => |A i k|
  set rb : Fin n → ℝ := fun i => |r i|
  have h1 : vn (Aᵀ *ᵥ r - M.ghatF A a c) ≤ vn (Γ • (Ab *ᵥ rb) + fun _ => (n : ℝ) * M.η) := by
    apply vn_le_of_abs_le
    intro k
    have := M.dotFl_err (fun i => A i k) r le_rfl hn
    have e2 : (Aᵀ *ᵥ r) k = ∑ i, A i k * r i := by simp [mulVec, dotProduct]
    have e3 : (Γ • (Ab *ᵥ rb) + (fun _ => (n : ℝ) * M.η : Fin m → ℝ)) k =
        Γ * ∑ i, |A i k * r i| + n * M.η := by
      simp only [Pi.add_apply, Pi.smul_apply, smul_eq_mul, Ab, rb, mulVec, dotProduct,
        Matrix.of_apply, abs_mul]
    have e4 : M.ghatF A a c k = M.dotFl (fun i => A i k) r := rfl
    rw [Pi.sub_apply, abs_sub_comm, e2, e3, e4]
    exact this
  have hfrob : frob Ab = frob A := by
    simp only [frob, frobSq, Ab, Matrix.of_apply, sq_abs]
    rw [Finset.sum_comm]
  have h2 : vn (Ab *ᵥ rb) ≤ αF * vn r := by
    have := vn_mulVec_le Ab rb
    rw [hfrob, show rb = fun i => |r i| from rfl, vn_abs] at this
    exact this.trans (mul_le_mul_of_nonneg_right hαF (vn_nonneg _))
  refine h1.trans ((vn_add_le _ _).trans ?_)
  rw [vn_smul, abs_of_nonneg hΓ, vn_const _ hnη, Fintype.card_fin]
  nlinarith [mul_le_mul_of_nonneg_left h2 hΓ]

/-- **10a. R-FP as implemented is sound** (`certify_rank`, `rank_body`, `RC.cpp:279-347` at
`61aad73a5`, where `c_hi` is the corrected formula — the defect of `a4a67e874` is fixed there, see the
module docstring; for executions with no floating-point overflow): with `a`, `ĉ` finite
doubles (the entries of `A` need not be: every product is rounded once, which `fl_err` covers for
any real), `m + 1, n ≤ 2²⁶` (`dims_ok`), `0 < σ ≤ σ_min(A)`, `κ ≥ 0` bounding every column norm and
`α_F ≥ ‖A‖_F` (`column_norms`' contract), and any `c*` solving the normal equations
(`d* = ‖a − Ac*‖ = dist(a, range A)`):
* `d_lo ≤ ‖a − Ac‖` for EVERY `c` (so `d_lo ≤ d*`), and `d* ≤ d_hi`;
* `‖c*‖ ≤ c_hi`.
Proved. -/
theorem certify_rank_sound (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (ch : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hch : ∀ k, M.rep (ch k))
    (hn : n ≤ 2 ^ 26) (hm : m + 1 ≤ 2 ^ 26) {σ κ αF : ℝ} (hσ : 0 < σ)
    (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (hκ0 : 0 ≤ κ) (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ)
    (hαF : frob A ≤ αF) (cs : Fin m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) :
    (∀ c, M.dLo A κ αF σ a ch ≤ vn (a - A *ᵥ c)) ∧
      vn (a - A *ᵥ cs) ≤ M.dHi A κ a ch ∧ vn cs ≤ M.cHi A κ αF σ a ch := by
  have hm' : m ≤ 2 ^ 26 := by omega
  set r := M.rhatF A a ch
  have hr : ∀ i, M.rep (r i) := M.rhatF_rep A a ch ha
  -- e_r
  set E := M.gammaUp (m + 1) * (vn a + κ * ∑ k, |ch k|) + m * M.η * √n
  have hE := M.rhatF_vn_err A a ch ha hm hκ
  have hEr : E ≤ M.eR κ a ch := by
    have hΓ := M.gammaUp_nonneg hm
    have h1 := M.nrm2HiV_ge a ha hn
    have h2 := M.sumAbsHi_ge' ch hch hm'
    have h3 := M.mulUp_ge κ (M.sumAbsHi (List.ofFn ch))
    have h4 := M.addUp_ge (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn ch)))
    have hP : vn a + κ * ∑ k, |ch k| ≤
        M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn ch))) := by
      nlinarith [mul_le_mul_of_nonneg_left h2 hκ0]
    have h5 := M.mulUp_ge (M.gammaUp (m + 1))
      (M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn ch))))
    have hfe : M.fl (m * M.η) = m * M.η := M.fl_nat_eta (by omega)
    have h6 : (m : ℝ) * M.η * M.sqrtUp n ≤ M.mulUp (M.fl (m * M.η)) (M.sqrtUp n) := by
      calc (m : ℝ) * M.η * M.sqrtUp n = M.fl (m * M.η) * M.sqrtUp n := by rw [hfe]
        _ ≤ _ := M.mulUp_ge _ _
    have h7 := M.sqrtUp_ge (n : ℝ)
    have hmη : 0 ≤ (m : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg m) M.η_pos.le
    have h8 := M.addUp_ge (M.mulUp (M.gammaUp (m + 1))
      (M.addUp (M.nrm2HiV a) (M.mulUp κ (M.sumAbsHi (List.ofFn ch)))))
      (M.mulUp (M.fl (m * M.η)) (M.sqrtUp n))
    have h9 := mul_le_mul_of_nonneg_left hP hΓ
    have h10 := mul_le_mul_of_nonneg_left h7 hmη
    show M.gammaUp (m + 1) * (vn a + κ * ∑ k, |ch k|) + m * M.η * √n ≤ _
    unfold eR
    linarith
  have hE' : vn ((a - A *ᵥ ch) - r) ≤ M.eR κ a ch := hE.trans hEr
  -- G_hi
  set g := vn (Aᵀ *ᵥ r)
  have hg : g ≤ M.gHi A αF a ch := by
    have h1 := M.ghatF_vn_err A a ch hn hαF
    have h2 : g ≤ vn (M.ghatF A a ch) + vn (Aᵀ *ᵥ r - M.ghatF A a ch) := by
      have := vn_add_le (M.ghatF A a ch) (Aᵀ *ᵥ r - M.ghatF A a ch)
      rwa [add_sub_cancel] at this
    have h3 := M.nrm2HiV_ge (M.ghatF A a ch) (M.ghatF_rep A a ch) hm'
    have h4 := M.nrm2HiV_ge r hr hn
    have hΓ := M.gammaUp_nonneg hn
    have hαF0 : 0 ≤ αF := (frob_nonneg A).trans hαF
    have h5 := M.mulUp_ge (M.gammaUp n) αF
    have h5' : 0 ≤ M.mulUp (M.gammaUp n) αF := (mul_nonneg hΓ hαF0).trans h5
    have h6 := M.mulUp_ge (M.mulUp (M.gammaUp n) αF) (M.rhoHi A a ch)
    have hfe : M.fl (n * M.η) = n * M.η := M.fl_nat_eta (by omega)
    have h7 : (n : ℝ) * M.η * M.sqrtUp m ≤ M.mulUp (M.fl (n * M.η)) (M.sqrtUp m) := by
      calc (n : ℝ) * M.η * M.sqrtUp m = M.fl (n * M.η) * M.sqrtUp m := by rw [hfe]
        _ ≤ _ := M.mulUp_ge _ _
    have h8 := M.sqrtUp_ge (m : ℝ)
    have hnη : 0 ≤ (n : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg n) M.η_pos.le
    have h9 := M.addUp_ge (M.nrm2HiV (M.ghatF A a ch))
      (M.mulUp (M.mulUp (M.gammaUp n) αF) (M.rhoHi A a ch))
    have h10 := M.addUp_ge (M.addUp (M.nrm2HiV (M.ghatF A a ch))
      (M.mulUp (M.mulUp (M.gammaUp n) αF) (M.rhoHi A a ch)))
      (M.mulUp (M.fl (n * M.η)) (M.sqrtUp m))
    have hr0 := vn_nonneg r
    have hrho : vn r ≤ M.rhoHi A a ch := h4
    have h11 := mul_le_mul_of_nonneg_left hrho h5'
    have h12 := mul_le_mul_of_nonneg_right h5 hr0
    have h13 := mul_le_mul_of_nonneg_left h8 hnη
    unfold gHi
    nlinarith
  have hg0 : 0 ≤ g := vn_nonneg _
  refine ⟨fun c => ?_, ?_, ?_⟩
  · -- d_lo
    have hR1 := coordR1 A hσ hσA a ch r (M.eR κ a ch) hE' c
    have h1 := M.subDn_le (M.subDn (M.rhoLo A a ch) (M.eR κ a ch)) (M.divUp (M.gHi A αF a ch) σ)
    have h2 := M.subDn_le (M.rhoLo A a ch) (M.eR κ a ch)
    have h3 := M.divUp_ge (M.gHi A αF a ch) σ
    have h4 : M.rhoLo A a ch ≤ vn r := M.nrm2Lo_le_vn r hr hn
    have h5 : g / σ ≤ M.gHi A αF a ch / σ := div_le_div_of_nonneg_right hg hσ.le
    simp only [dLo]
    linarith
  · -- d_hi
    have h1 := coordR2 A a ch r _ hE'
    have h2 := ls_min A a cs hcs ch
    have h3 := M.addUp_ge (M.rhoHi A a ch) (M.eR κ a ch)
    have h4 : vn r ≤ M.rhoHi A a ch := M.nrm2HiV_ge r hr hn
    simp only [dHi]
    linarith
  · -- c_hi
    have hR3 := coordR3 A hσ hσA a ch cs hcs r _ hE'
    have h1 : vn cs ≤ vn ch + vn (cs - ch) := by
      have := vn_add_le ch (cs - ch); rwa [add_sub_cancel] at this
    have h2 := M.nrm2HiV_ge ch hch hm'
    have h3 := M.divUp_ge (M.gHi A αF a ch) σ
    have h4 := M.divUp_ge (M.divUp (M.gHi A αF a ch) σ) σ
    have h5 := M.divUp_ge (M.eR κ a ch) σ
    have h6 : g / σ ^ 2 ≤ M.divUp (M.gHi A αF a ch) σ / σ := by
      rw [sq, ← div_div]
      exact div_le_div_of_nonneg_right (h3.trans' (div_le_div_of_nonneg_right hg hσ.le)) hσ.le
    have h7 := M.addUp_ge (M.nrm2HiV ch) (M.divUp (M.divUp (M.gHi A αF a ch) σ) σ)
    have h8 := M.addUp_ge (M.addUp (M.nrm2HiV ch) (M.divUp (M.divUp (M.gHi A αF a ch) σ) σ))
      (M.divUp (M.eR κ a ch) σ)
    simp only [cHi]
    linarith

/-- **10a. G-FP as implemented is sound** (`grow_sigma`, `grow_body`, `RC.cpp:355-375` at `61aad73a5`, finite-`σ`
branch): with `0 < σ ≤ σ_min(A)`, `c*` solving the normal equations, and inputs with
`d_lo ≤ d* = ‖a − Ac*‖` and `‖c*‖ ≤ c_hi` (what `certify_rank_sound` delivers), the computed
`σ_new` satisfies `σ_new·√(‖v‖² + t²) ≤ ‖Av + ta‖` for all `(v, t)`, i.e. `σ_new ≤ σ_min([A a])`.
For INPUTS SATISFYING `‖c*‖ ≤ c_hi` — which the corrected `c_hi` of `61aad73a5` delivers — the code's
checks `d_lo > 0`, `c_hi ≥ 0` and `σ_new > 0` are not needed for this inequality (a non-positive
`s_lo` or `σ_new` is trivially a lower bound): liveness filters and defence in depth. Under the
`a4a67e874` formula, whose value could be negative, the `c_hi ≥ 0` check was LOAD-BEARING. For
executions with no floating-point overflow.
Proved. -/
theorem grow_sigma_sound {n' m' : Type*} [Fintype n'] [Fintype m'] (A : Matrix n' m' ℝ) (a : n' → ℝ)
    {σ : ℝ} (hσ : 0 < σ) (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (cs : m' → ℝ)
    (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) {dlo chi : ℝ} (hd : dlo ≤ vn (a - A *ᵥ cs))
    (hc : vn cs ≤ chi) (v : m' → ℝ) (t : ℝ) :
    M.sigNew σ (M.sLo dlo chi) * √(vn v ^ 2 + t ^ 2) ≤ vn (A *ᵥ v + t • a) := by
  set d := vn (a - A *ᵥ cs)
  set s := d / √(1 + vn cs ^ 2)
  have hG := coordG A hσ.le hσA a cs hcs v t
  simp only at hG
  set sl := M.sLo dlo chi
  -- s_lo ≤ s
  have hsl : sl ≤ s := by
    set D := M.sqrtUp (M.addUp 1 (M.mulUp chi chi))
    have hc0 : 0 ≤ chi := (vn_nonneg _).trans hc
    have hD1 : √(1 + chi ^ 2) ≤ D := by
      have h1 := M.mulUp_ge chi chi
      have h2 := M.addUp_ge 1 (M.mulUp chi chi)
      exact (Real.sqrt_le_sqrt (by nlinarith)).trans (M.sqrtUp_ge _)
    have hDc : √(1 + vn cs ^ 2) ≤ √(1 + chi ^ 2) :=
      Real.sqrt_le_sqrt (by nlinarith [pow_le_pow_left₀ (vn_nonneg cs) hc 2])
    have hD0 : 0 < √(1 + vn cs ^ 2) := Real.sqrt_pos.mpr (by positivity)
    have hD : 0 < D := hD0.trans_le (hDc.trans hD1)
    have h1 : sl ≤ dlo / D := M.divDn_le dlo D
    have hs0 : 0 ≤ s := div_nonneg (vn_nonneg _) hD0.le
    rcases le_or_gt dlo 0 with h | h
    · exact h1.trans ((div_nonpos_of_nonpos_of_nonneg h hD.le).trans hs0)
    · calc sl ≤ dlo / D := h1
        _ ≤ dlo / √(1 + vn cs ^ 2) := div_le_div_of_nonneg_left h.le hD0 (hDc.trans hD1)
        _ ≤ s := div_le_div_of_nonneg_right hd hD0.le
  -- σ_new ≤ σ s / √(σ² + s²)
  have hnew : M.sigNew σ sl ≤ σ * s / √(σ ^ 2 + s ^ 2) := by
    set D := M.sqrtUp (M.addUp (M.mulUp σ σ) (M.mulUp sl sl))
    have hD1 : √(σ ^ 2 + sl ^ 2) ≤ D := by
      have h1 := M.mulUp_ge σ σ
      have h2 := M.mulUp_ge sl sl
      have h3 := M.addUp_ge (M.mulUp σ σ) (M.mulUp sl sl)
      exact (Real.sqrt_le_sqrt (by nlinarith)).trans (M.sqrtUp_ge _)
    have hD0 : 0 < √(σ ^ 2 + sl ^ 2) := Real.sqrt_pos.mpr (by positivity)
    have hD : 0 < D := hD0.trans_le hD1
    have h1 : M.sigNew σ sl ≤ M.mulDn σ sl / D := M.divDn_le _ D
    have h2 : M.mulDn σ sl / D ≤ σ * sl / D := div_le_div_of_nonneg_right (M.mulDn_le σ sl) hD.le
    have hs0 : 0 ≤ s := div_nonneg (vn_nonneg _) (Real.sqrt_nonneg _)
    have hf0 : 0 ≤ σ * s / √(σ ^ 2 + s ^ 2) := by positivity
    rcases le_or_gt sl 0 with h | h
    · have : σ * sl / D ≤ 0 := div_nonpos_of_nonpos_of_nonneg (by nlinarith) hD.le
      linarith
    · calc M.sigNew σ sl ≤ σ * sl / D := h1.trans h2
        _ ≤ σ * sl / √(σ ^ 2 + sl ^ 2) := div_le_div_of_nonneg_left (by positivity) hD0 hD1
        _ ≤ σ * s / √(σ ^ 2 + s ^ 2) := pencil_mono hσ.le h.le hsl
  exact (mul_le_mul_of_nonneg_right hnew (Real.sqrt_nonneg _)).trans hG

/-- **R-FP ∘ G-FP**: the grown certificate computed from `certify_rank`'s outputs (`cHi`, the
`c_hi` formula shipped at `61aad73a5`) is a true lower bound on `σ_min([A a])`.
Proved. -/
theorem certify_rank_grow_sound (A : Matrix (Fin n) (Fin m) ℝ) (a : Fin n → ℝ) (ch : Fin m → ℝ)
    (ha : ∀ i, M.rep (a i)) (hch : ∀ k, M.rep (ch k))
    (hn : n ≤ 2 ^ 26) (hm : m + 1 ≤ 2 ^ 26) {σ κ αF : ℝ} (hσ : 0 < σ)
    (hσA : ∀ v, σ * vn v ≤ vn (A *ᵥ v)) (hκ0 : 0 ≤ κ) (hκ : ∀ k, √(∑ i, A i k * A i k) ≤ κ)
    (hαF : frob A ≤ αF) (cs : Fin m → ℝ) (hcs : Aᵀ *ᵥ (a - A *ᵥ cs) = 0) (v : Fin m → ℝ) (t : ℝ) :
    M.sigNew σ (M.sLo (M.dLo A κ αF σ a ch) (M.cHi A κ αF σ a ch)) * √(vn v ^ 2 + t ^ 2) ≤
      vn (A *ᵥ v + t • a) := by
  obtain ⟨h1, -, h3⟩ := M.certify_rank_sound A a ch ha hch hn hm hσ hσA hκ0 hκ hαF cs hcs
  exact M.grow_sigma_sound A a hσ hσA cs hcs (h1 cs) h3 v t

end FPModel

end QpKernelProofs
