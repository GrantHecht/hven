import QpKernelProofs.VecNorm

/-!
# The floating-point layer: binary64 with UNBOUNDED exponent, and the outward-rounded primitives

Formalized against the CODE: `origin/qp-kernel` @ `a4a67e874`,
`include/hven/detail/qp/kernel/fp_outward.h` (cited `FO.h:L`) and `src/qp/kernel/fp_outward.cpp`
(cited `FO.cpp:L`). The code's formulas are authoritative; each primitive below transcribes the code
in its docstring with the line it comes from.

## 9a. The abstract model `FPModel`

Mathlib (this pin) has no usable IEEE-754 layer (`Mathlib.Data.FP` is an experimental, deprecated
stub), so the arithmetic is abstracted to the facts these proofs use, as structure fields. **What the
fields model is binary64 round-to-nearest-even with gradual underflow and an UNBOUNDED exponent
range** (Higham's model (2.8) with an absolute underflow term): every field holds there, but four of
them (`fl_err`, `fl_add_err`, `out_up`, `out_dn`) are FALSE for real binary64 once overflow exists.
The theorems therefore apply to the code **only for executions in which no floating-point operation
overflows**; on such an execution every binary64 operation equals the unbounded-exponent one
(`fl64`, `fl64_eq_of_finite`). The model is inhabited (`trivialModel`), so no theorem is vacuous.

* `rep` — the finite doubles; `fl` — rounding of an exact real result; `succ`/`pred` — the
  neighbouring doubles (`FO.cpp:89-102`).
* **Preconditions established by `FpEnvGuard` (`FO.cpp:58-71`): round-to-nearest-even, flush-to-zero
  and denormals-are-zero CLEARED, no traps.** Under them, the standard model with an absolute
  underflow term holds: `|fl(x) − x| ≤ u|x| + η/2` (`fl_err`, `u = 2⁻⁵³`, `η = 2⁻¹⁰⁷⁴`), and the sum
  of two doubles underflows exactly: `|fl(a + b) − (a + b)| ≤ u|a + b|` (`fl_add_err`). With FTZ/DAZ
  set, neither holds (a subnormal input read as 0, or a subnormal result flushed).
* **Result-relative forms (added for group 15, Claim AX):** round-to-nearest's error is at most half
  an ulp of the ROUNDED RESULT, so `|fl(x) − x| ≤ u|fl(x)| + η/2` (`fl_err_res`: for a normal
  result, `ulp(fl x)/2 ≤ u|fl x|`; for a subnormal or zero result the error is ≤ `η/2`), and for the
  sum of two doubles `|fl(a + b) − (a + b)| ≤ u|fl(a + b)|` (`fl_add_err_res`) with NO absolute
  term — a double sum whose rounded value is subnormal is exact ("addition is exact when
  subnormal", Hauser's lemma), and a normal sum's error is ≤ half an ulp of the result. Neither is
  derivable from `fl_err`/`fl_add_err` (relative-to-exact leaves a `u²|fl x|/(1−u)` second-order
  deficit that `η` cannot absorb), and both are false under FTZ/DAZ.
* **No overflow (a precondition on the EXECUTION, not a property of binary64):** `fl` is total with
  the bound above. The code's final `isfinite` checks reject most readings in which a result
  overflowed; the places where an overflowed (+∞) intermediate can still reach a finite, defined
  result are listed as caveats where they occur (`certify_sigma_min_sound`).
* Rounding is monotone (`fl_mono`), as round-to-nearest is.
* `succ(0) = η` and `pred(v) = −succ(−v)` (`FO.cpp:93-95, 102`); rounding to nearest is symmetric,
  `fl(−x) = −fl(x)` (`fl_neg`). These three are used only by the refutation lemmas.
* Claim OUT (`FO.h:21-22`): `pred(fl x) ≤ x ≤ succ(fl x)` (`out_dn`, `out_up`).
* One-ulp sizes: `succ x ≤ x(1 + 2u) + η`, `pred x ≥ x(1 − 2u) − η` for `x ≥ 0` (`succ_le`,
  `pred_ge`); and the representability of the exact constants the code relies on
  (`k·u`, `1 − k·u` for `k ≤ 2²⁶`; `k·η` and `k` for `k < 2⁵³`; `FO.cpp:119, 123-127`).
-/

namespace QpKernelProofs

/-- The arithmetic model: binary64 with unbounded exponent (see the module docstring). -/
structure FPModel where
  u : ℝ
  η : ℝ
  hu : u = (1 / 2 : ℝ) ^ 53
  hη : η = (1 / 2 : ℝ) ^ 1074
  rep : ℝ → Prop
  fl : ℝ → ℝ
  succ : ℝ → ℝ
  pred : ℝ → ℝ
  rep_zero : rep 0
  rep_one : rep 1
  rep_neg : ∀ x, rep x → rep (-x)
  rep_abs : ∀ x, rep x → rep |x|
  fl_rep : ∀ x, rep (fl x)
  fl_exact : ∀ x, rep x → fl x = x
  fl_err : ∀ x, |fl x - x| ≤ u * |x| + η / 2
  fl_add_err : ∀ a b, rep a → rep b → |fl (a + b) - (a + b)| ≤ u * |a + b|
  fl_err_res : ∀ x, |fl x - x| ≤ u * |fl x| + η / 2
  fl_add_err_res : ∀ a b, rep a → rep b → |fl (a + b) - (a + b)| ≤ u * |fl (a + b)|
  fl_mono : Monotone fl
  out_up : ∀ x, x ≤ succ (fl x)
  out_dn : ∀ x, pred (fl x) ≤ x
  succ_le : ∀ x, rep x → 0 ≤ x → succ x ≤ x * (1 + 2 * u) + η
  pred_ge : ∀ x, rep x → 0 ≤ x → x * (1 - 2 * u) - η ≤ pred x
  rep_nat_u : ∀ k : ℕ, k ≤ 2 ^ 26 → rep (k * u)
  rep_one_sub_nat_u : ∀ k : ℕ, k ≤ 2 ^ 26 → rep (1 - k * u)
  rep_nat_eta : ∀ k : ℕ, k < 2 ^ 53 → rep (k * η)
  rep_nat : ∀ k : ℕ, k < 2 ^ 53 → rep k
  succ_zero : succ 0 = η
  pred_eq : ∀ x, pred x = -succ (-x)
  fl_neg : ∀ x, fl (-x) = -fl x

namespace FPModel

variable (M : FPModel)

theorem u_pos : 0 < M.u := by rw [M.hu]; positivity
theorem η_pos : 0 < M.η := by rw [M.hη]; positivity
theorem u_le : M.u ≤ (1 / 2) ^ 53 := le_of_eq M.hu

theorem fl_zero : M.fl 0 = 0 := M.fl_exact 0 M.rep_zero

theorem fl_nonneg_of_nonneg (x : ℝ) (hx : 0 ≤ x) : 0 ≤ M.fl x := by
  have := M.fl_mono hx; rwa [M.fl_zero] at this

/-! ### 9b. The outward-rounded scalar primitives (`FO.cpp:104-113`) -/

/-- `add_up(a,b) = succ(a + b)` (`FO.cpp:104`). -/
noncomputable def addUp (a b : ℝ) : ℝ := M.succ (M.fl (a + b))
/-- `add_dn(a,b) = pred(a + b)` (`FO.cpp:105`). -/
noncomputable def addDn (a b : ℝ) : ℝ := M.pred (M.fl (a + b))
/-- `sub_up(a,b) = succ(a − b)` (`FO.cpp:106`). -/
noncomputable def subUp (a b : ℝ) : ℝ := M.succ (M.fl (a - b))
/-- `sub_dn(a,b) = pred(a − b)` (`FO.cpp:107`). -/
noncomputable def subDn (a b : ℝ) : ℝ := M.pred (M.fl (a - b))
/-- `mul_up(a,b) = succ(a * b)` (`FO.cpp:108`). -/
noncomputable def mulUp (a b : ℝ) : ℝ := M.succ (M.fl (a * b))
/-- `mul_dn(a,b) = pred(a * b)` (`FO.cpp:109`). -/
noncomputable def mulDn (a b : ℝ) : ℝ := M.pred (M.fl (a * b))
/-- `div_up(a,b) = succ(a / b)` (`FO.cpp:110`). -/
noncomputable def divUp (a b : ℝ) : ℝ := M.succ (M.fl (a / b))
/-- `div_dn(a,b) = pred(a / b)` (`FO.cpp:111`). -/
noncomputable def divDn (a b : ℝ) : ℝ := M.pred (M.fl (a / b))
/-- `sqrt_up(a) = succ(std::sqrt(a))` (`FO.cpp:112`); for `a ≥ 0`. -/
noncomputable def sqrtUp (a : ℝ) : ℝ := M.succ (M.fl (√a))
/-- `sqrt_dn(a) = pred(std::sqrt(a))` (`FO.cpp:113`); for `a ≥ 0`. -/
noncomputable def sqrtDn (a : ℝ) : ℝ := M.pred (M.fl (√a))

theorem addUp_ge (a b : ℝ) : a + b ≤ M.addUp a b := M.out_up _
theorem addDn_le (a b : ℝ) : M.addDn a b ≤ a + b := M.out_dn _
theorem subUp_ge (a b : ℝ) : a - b ≤ M.subUp a b := M.out_up _
theorem subDn_le (a b : ℝ) : M.subDn a b ≤ a - b := M.out_dn _
theorem mulUp_ge (a b : ℝ) : a * b ≤ M.mulUp a b := M.out_up _
theorem mulDn_le (a b : ℝ) : M.mulDn a b ≤ a * b := M.out_dn _
theorem divUp_ge (a b : ℝ) : a / b ≤ M.divUp a b := M.out_up _
theorem divDn_le (a b : ℝ) : M.divDn a b ≤ a / b := M.out_dn _
/-- For `a ≥ 0` (C++ `std::sqrt` of a negative is NaN; `Real.sqrt` of a negative is 0). -/
theorem sqrtUp_ge (a : ℝ) : √a ≤ M.sqrtUp a := M.out_up _
theorem sqrtDn_le (a : ℝ) : M.sqrtDn a ≤ √a := M.out_dn _

/-! ### `Γ(k)`, `k·η` (`FO.cpp:115-127`) -/

/-- `gamma_up(k) = div_up(ku, sub_dn(1.0, ku))`, `ku = k * u` (exact) (`FO.cpp:115-121`). -/
noncomputable def gammaUp (k : ℕ) : ℝ := M.divUp (M.fl (k * M.u)) (M.subDn 1 (M.fl (k * M.u)))

/-- `γ_k = ku/(1 − ku)`. -/
noncomputable def gam (k : ℕ) : ℝ := k * M.u / (1 - k * M.u)

theorem u_le_pow {j : ℕ} (hj : j ≤ 53) : M.u ≤ (1 / 2 : ℝ) ^ j := by
  rw [M.hu]; exact pow_le_pow_of_le_one (by norm_num) (by norm_num) hj

theorem η_le_u : M.η ≤ M.u := by
  rw [M.hη, M.hu]; exact pow_le_pow_of_le_one (by norm_num) (by norm_num) (by norm_num)

theorem ku_le {k : ℕ} (hk : k ≤ 2 ^ 26) : (k : ℝ) * M.u ≤ (1 / 2) ^ 27 := by
  have hk' : (k : ℝ) ≤ 2 ^ 26 := by exact_mod_cast hk
  have hu := M.u_le_pow (j := 53) le_rfl
  calc (k : ℝ) * M.u ≤ 2 ^ 26 * (1 / 2) ^ 53 :=
        mul_le_mul hk' hu M.u_pos.le (by positivity)
    _ = (1 / 2) ^ 27 := by norm_num

theorem gammaUp_eq {k : ℕ} (hk : k ≤ 2 ^ 26) :
    M.gammaUp k = M.divUp (k * M.u) (M.subDn 1 (k * M.u)) := by
  simp [gammaUp, M.fl_exact _ (M.rep_nat_u k hk)]

/-- `Γ(k) ≥ γ_k = ku/(1 − ku)` and `Γ(k) ≤ 2⁻²⁰` for `k ≤ 2²⁶` (`FO.h:74-76`). -/
theorem gammaUp_bounds {k : ℕ} (hk : k ≤ 2 ^ 26) :
    M.gam k ≤ M.gammaUp k ∧ M.gammaUp k ≤ (1 / 2) ^ 20 := by
  have hku := M.ku_le hk
  have hku0 : 0 ≤ (k : ℝ) * M.u := mul_nonneg (Nat.cast_nonneg k) M.u_pos.le
  have hku8 : (k : ℝ) * M.u ≤ 1 / 8 := hku.trans (by norm_num)
  have hu16 : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hη16 : M.η ≤ 1 / 16 := M.η_le_u.trans hu16
  have hfl1 : M.fl (1 - k * M.u) = 1 - k * M.u := M.fl_exact _ (M.rep_one_sub_nat_u k hk)
  rw [M.gammaUp_eq hk]
  set d := M.subDn 1 (k * M.u)
  have hd_le : d ≤ 1 - k * M.u := M.subDn_le 1 _
  have hd_ge : (1 - k * M.u) * (1 - 2 * M.u) - M.η ≤ d := by
    simp only [d, subDn, hfl1]
    exact M.pred_ge _ (M.rep_one_sub_nat_u k hk) (by linarith)
  have hd_pos : (1 / 2 : ℝ) ≤ d := by nlinarith [M.u_pos, M.η_pos]
  have hgam : M.gam k ≤ k * M.u / d :=
    div_le_div_of_nonneg_left hku0 (by linarith) hd_le
  refine ⟨hgam.trans (M.divUp_ge _ _), ?_⟩
  set b : ℝ := (1 / 2) ^ 26
  have hb : (1 / 2 : ℝ) ^ 20 = 64 * b := by simp only [b]; norm_num
  have hb27 : (1 / 2 : ℝ) ^ 27 = b / 2 := by simp only [b]; norm_num
  have hb0 : 0 ≤ b := by positivity
  have hub : M.u ≤ b := M.u_le_pow (j := 26) (by norm_num)
  have hηb : M.η ≤ b := M.η_le_u.trans hub
  clear_value b d
  have hq : (k : ℝ) * M.u / d ≤ b := by
    rw [div_le_iff₀ (by linarith)]
    have : (k : ℝ) * M.u ≤ b / 2 := hb27 ▸ hku
    nlinarith [mul_le_mul_of_nonneg_left hd_pos hb0]
  have hq0 : 0 ≤ (k : ℝ) * M.u / d := div_nonneg hku0 (by linarith)
  have hfq := M.fl_err ((k : ℝ) * M.u / d)
  rw [abs_of_nonneg hq0] at hfq
  have hfl_le : M.fl ((k : ℝ) * M.u / d) ≤ 3 * b := by
    have h1 := (abs_le.mp hfq).2
    have h2 : M.u * ((k : ℝ) * M.u / d) ≤ 1 * b := mul_le_mul (by linarith) hq hq0 (by norm_num)
    linarith
  have h0 : 0 ≤ M.fl ((k : ℝ) * M.u / d) := M.fl_nonneg_of_nonneg _ hq0
  have hs := M.succ_le _ (M.fl_rep _) h0
  simp only [divUp]
  have : M.fl ((k : ℝ) * M.u / d) * (1 + 2 * M.u) ≤ 3 * b * 3 :=
    mul_le_mul hfl_le (by linarith) (by linarith [M.u_pos]) (by linarith)
  rw [hb]
  linarith

/-! ### Non-vacuity and the overflow boundary -/

/-- The binary64 result WITH overflow, read from the model: `none` (an infinity) when the
unbounded-exponent result exceeds `Ω = DBL_MAX` in magnitude, else that result. -/
noncomputable def fl64 (Ω x : ℝ) : Option ℝ := if |M.fl x| ≤ Ω then some (M.fl x) else none

/-- On an execution in which an operation does not overflow, the binary64 operation equals the
unbounded-exponent one: the assumption under which every code-soundness theorem applies. -/
theorem fl64_eq_of_finite {Ω x : ℝ} (h : |M.fl x| ≤ Ω) : M.fl64 Ω x = some (M.fl x) := by
  simp [fl64, h]

end FPModel

set_option exponentiation.threshold 1100 in
/-- **An inhabitant** (non-vacuity of `FPModel`): exact arithmetic, every real representable,
`succ x = x + η`, `pred x = x − η`. -/
noncomputable def trivialModel : FPModel where
  u := (1 / 2 : ℝ) ^ 53
  η := (1 / 2 : ℝ) ^ 1074
  hu := rfl
  hη := rfl
  rep := fun _ => True
  fl := id
  succ := fun x => x + (1 / 2 : ℝ) ^ 1074
  pred := fun x => x - (1 / 2 : ℝ) ^ 1074
  rep_zero := trivial
  rep_one := trivial
  rep_neg := fun _ _ => trivial
  rep_abs := fun _ _ => trivial
  fl_rep := fun _ => trivial
  fl_exact := fun _ _ => rfl
  fl_err := fun x => by simp only [id, sub_self, abs_zero]; positivity
  fl_add_err := fun a b _ _ => by simp only [id, sub_self, abs_zero]; positivity
  fl_err_res := fun x => by simp only [id, sub_self, abs_zero]; positivity
  fl_add_err_res := fun a b _ _ => by simp only [id, sub_self, abs_zero]; positivity
  fl_mono := monotone_id
  out_up := fun x => le_add_of_nonneg_right (pow_nonneg (by norm_num) _)
  out_dn := fun x => sub_le_self _ (pow_nonneg (by norm_num) _)
  succ_le := fun x _ hx => by
    have := mul_nonneg hx (mul_nonneg (show (0 : ℝ) ≤ 2 by norm_num)
      (pow_nonneg (show (0 : ℝ) ≤ 1 / 2 by norm_num) 53))
    show x + _ ≤ _
    rw [mul_add, mul_one]; linarith
  pred_ge := fun x _ hx => by
    have := mul_nonneg hx (mul_nonneg (show (0 : ℝ) ≤ 2 by norm_num)
      (pow_nonneg (show (0 : ℝ) ≤ 1 / 2 by norm_num) 53))
    show _ ≤ x - _
    rw [mul_sub, mul_one]; linarith
  rep_nat_u := fun _ _ => trivial
  rep_one_sub_nat_u := fun _ _ => trivial
  rep_nat_eta := fun _ _ => trivial
  rep_nat := fun _ _ => trivial
  succ_zero := zero_add _
  pred_eq := fun x => by show x - _ = -(-x + _); rw [neg_add, neg_neg, sub_eq_add_neg]
  fl_neg := fun _ => rfl

end QpKernelProofs
