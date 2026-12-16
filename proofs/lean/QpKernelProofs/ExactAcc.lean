import Mathlib

/-!
# 11a–11b. Binary64 decoding and the integer `ExactAccumulator` (T6(b))

Code: `origin/m8-integration` @ `8b9280332` (read in the docs worktree at the same code state),
`include/hven/detail/qp/walk/exact_sum.h` (`ES.h:L`) and `src/qp/walk/exact_sum.cpp` (`ES.cpp:L`).
Everything here is integer arithmetic on `ℕ`/`ℤ`; each lemma that models a C++ integer operation
also proves that the operation's operands stay inside the C++ type's range (`uint32_t`, `uint64_t`,
`int64_t`), so the unbounded `ℕ`/`ℤ` semantics coincide with the machine semantics (no wrap, no
signed overflow, no out-of-range array index).

* 11a `decode` (`ES.cpp:101-117`): the bit-level decoding of a 64-bit word; `decode_val` (the decoded
  `±m·2^e` is the IEEE 754 binary64 value), `decode_bounds` (`m < 2⁵³`, `−1074 ≤ e ≤ 971`),
  `decode_none_iff` (inf/NaN refused), `decode_m_eq_zero_iff` and `decode_negZero` (`±0` give `m = 0`).
* 11b (i) the product of `1..3` decoded factors is placed EXACTLY (`carry_spec`, `mulDigits_spec`,
  `prodDigits_spec`, `shift_spec`, `place_index_le`, `mkContrib_value`): products have `P < 2¹⁵⁹`,
  `−3222 ≤ e ≤ 2913`; every nonzero placed digit lands at index `≤ 196 < 204 = kDigits`; the digit of
  weight `2^kMinExp = 2^−3232` is digit 0, the lowest bit a product can set is bit 10 of digit 0.
* 11b (ii) the value `Σ d_k·2^(32k − 3232)` is preserved by `step` and `normalize()` (`step_val`,
  `normalize_spec`) and moved by exactly the product by `add_product` (`addD_val`).
* 11b (iii) no `int64_t` overflow: with `kNormalizeEvery = 2³⁰` adds of `< 2³²` per digit between
  normalizations every digit below the top stays `≤ 2⁶² + 2³²` (`Inv`, `Pre`, `inv_add`), and every
  `normalize()` operation stays in range (`step_safe`, `forLoop_spec`, `normalize_spec`; the while
  loop runs at most once).
* 11b (iv) the top digit `d_203` (only ever reached by carries): `|d_203| < N·2⁻¹⁹² + 1` after `N`
  products (`top_digit_bound`), so it stays `≤ 2⁶² + 1` for every `N ≤ 2²⁵⁴` (`top_digit_safe`).
* 11b (v) `sign()` returns the exact sign (`scan_sign`, `sign_exact`), and over any run of
  `≤ 2²⁵⁴` valid calls the result is the sign of the exact real sum of the products
  (`run_sign`, `accSign_exact`).
-/

namespace QpKernelProofs

namespace ExactAcc

/-! ## 11a. Decoding (`ES.cpp:93-117`) -/

/-- `(bits >> 52) & 0x7FF` (`ES.cpp:103`). -/
def biasedOf (b : ℕ) : ℕ := (b >>> 52) &&& 0x7FF

/-- `bits & ((1 << 52) − 1)` (`ES.cpp:104`). -/
def fracOf (b : ℕ) : ℕ := b &&& ((1 <<< 52) - 1)

/-- `(bits >> 63) != 0` (`ES.cpp:108`). -/
def negOf (b : ℕ) : Bool := (b >>> 63) != 0

theorem biasedOf_eq (b : ℕ) : biasedOf b = b / 2 ^ 52 % 2 ^ 11 := by
  rw [biasedOf, Nat.shiftRight_eq_div_pow, show (0x7FF : ℕ) = 2 ^ 11 - 1 by norm_num,
    Nat.and_two_pow_sub_one_eq_mod]

theorem fracOf_eq (b : ℕ) : fracOf b = b % 2 ^ 52 := by
  rw [fracOf, Nat.shiftLeft_eq, one_mul, Nat.and_two_pow_sub_one_eq_mod]

theorem biasedOf_lt (b : ℕ) : biasedOf b < 2048 := by
  rw [biasedOf_eq]; exact Nat.mod_lt _ (by norm_num)

theorem fracOf_lt (b : ℕ) : fracOf b < 2 ^ 52 := by
  rw [fracOf_eq]; exact Nat.mod_lt _ (by norm_num)

/-- `Decoded` (`ES.cpp:94-97`): `value = (neg ? −1 : 1)·m·2^e`. -/
structure Dec where
  neg : Bool
  m : ℕ
  e : ℤ

/-- `decode` (`ES.cpp:101-117`): `none` for inf/NaN (`biased = 0x7FF`); subnormal/zero `m = frac`,
`e = −1074`; normal `m = frac | 2⁵²`, `e = biased − 1075`. -/
def decode (b : ℕ) : Option Dec :=
  if biasedOf b = 0x7FF then none
  else if biasedOf b = 0 then some ⟨negOf b, fracOf b, -1074⟩
  else some ⟨negOf b, fracOf b ||| (1 <<< 52), (biasedOf b : ℤ) - 1075⟩

/-- The real value of a decoded double. -/
noncomputable def Dec.val (d : Dec) : ℝ := (if d.neg then -1 else 1) * d.m * (2 : ℝ) ^ d.e

/-- The IEEE 754 binary64 value of a finite word: `(−1)^s · 0.f · 2^−1022` (subnormal) or
`(−1)^s · 1.f · 2^(biased − 1023)` (normal). -/
noncomputable def ieeeVal (b : ℕ) : ℝ :=
  (if negOf b then -1 else 1) *
    (if biasedOf b = 0 then (fracOf b : ℝ) * (2 : ℝ) ^ (-1074 : ℤ)
     else (1 + (fracOf b : ℝ) / 2 ^ 52) * (2 : ℝ) ^ ((biasedOf b : ℤ) - 1023))

theorem frac_or (b : ℕ) : fracOf b ||| (1 <<< 52) = fracOf b + 2 ^ 52 := by
  rw [Nat.lor_comm, ← Nat.shiftLeft_add_eq_or_of_lt (fracOf_lt b), Nat.shiftLeft_eq, one_mul,
    add_comm]

theorem decode_none_iff (b : ℕ) : decode b = none ↔ biasedOf b = 0x7FF := by
  unfold decode; split_ifs <;> simp_all

theorem normal_val_aux (s : ℝ) (f : ℕ) (B : ℤ) :
    s * ((f + 2 ^ 52 : ℕ) : ℝ) * (2 : ℝ) ^ (B - 1075) =
      s * ((1 + (f : ℝ) / 2 ^ 52) * (2 : ℝ) ^ (B - 1023)) := by
  have hz : (2 : ℝ) ^ (B - 1023) = (2 : ℝ) ^ (52 : ℤ) * 2 ^ (B - 1075) := by
    rw [← zpow_add₀ (by norm_num : (2 : ℝ) ≠ 0)]; congr 1; ring
  rw [hz]
  have h52 : (2 : ℝ) ^ (52 : ℤ) = 2 ^ (52 : ℕ) := by norm_cast
  rw [h52]
  push_cast
  field_simp
  ring

/-- **11a, the decoded value is the IEEE value.** -/
theorem decode_val {b : ℕ} {d : Dec} (h : decode b = some d) : d.val = ieeeVal b := by
  unfold decode at h
  split_ifs at h with h1 h2
  · cases h
    simp only [Dec.val, ieeeVal, h2, ↓reduceIte]
    exact mul_assoc _ _ _
  · cases h
    simp only [Dec.val, ieeeVal, h2, ↓reduceIte, frac_or]
    exact normal_val_aux _ _ _

/-- **11a, ranges**: `m < 2⁵³`, `−1074 ≤ e ≤ 971` (`ES.h:56-57`). -/
theorem decode_bounds {b : ℕ} {d : Dec} (h : decode b = some d) :
    d.m < 2 ^ 53 ∧ -1074 ≤ d.e ∧ d.e ≤ 971 := by
  have hb := biasedOf_lt b
  have hf : fracOf b < 4503599627370496 := by have := fracOf_lt b; norm_num at this; exact this
  unfold decode at h
  split_ifs at h with h1 h2
  · cases h; refine ⟨by norm_num; omega, le_rfl, by norm_num⟩
  · cases h
    refine ⟨by rw [frac_or]; norm_num; omega, by dsimp only; omega, by dsimp only; omega⟩

/-- **11a, zero**: the decoded `m` is `0` iff the value is `0` (both `+0` and `−0`). -/
theorem decode_m_eq_zero_iff {b : ℕ} {d : Dec} (h : decode b = some d) :
    d.m = 0 ↔ ieeeVal b = 0 := by
  rw [← decode_val h]
  simp only [Dec.val]
  have h2 : (2 : ℝ) ^ d.e ≠ 0 := zpow_ne_zero _ (by norm_num)
  constructor
  · intro hm; simp [hm]
  · intro hv
    have hs : (if d.neg then (-1 : ℝ) else 1) ≠ 0 := by split_ifs <;> norm_num
    have := mul_eq_zero.mp hv
    rcases this with h' | h'
    · rcases mul_eq_zero.mp h' with h'' | h''
      · exact absurd h'' hs
      · exact_mod_cast h''
    · exact absurd h' h2

/-- `−0` (the word `2⁶³`) decodes to `neg = true, m = 0`. -/
theorem decode_negZero : decode 9223372036854775808 = some ⟨true, 0, -1074⟩ := by
  have hb : biasedOf 9223372036854775808 = 0 := by rw [biasedOf_eq]; norm_num
  have hf : fracOf 9223372036854775808 = 0 := by rw [fracOf_eq]; norm_num
  have hn : negOf 9223372036854775808 = true := by
    simp only [negOf, Nat.shiftRight_eq_div_pow]; norm_num
  simp only [decode, hb, hf, hn]
  norm_num

/-! ## Base-2³² digit arrays -/

/-- The value of the little-endian base-2³² digits `f 0, …, f (L−1)`. -/
def val (L : ℕ) (f : ℕ → ℕ) : ℕ := ∑ i ∈ Finset.range L, f i * 2 ^ (32 * i)

theorem val_succ (L : ℕ) (f : ℕ → ℕ) : val (L + 1) f = val L f + f L * 2 ^ (32 * L) := by
  simp [val, Finset.sum_range_succ]

theorem val_lt {L : ℕ} {f : ℕ → ℕ} (hf : ∀ i, f i < 2 ^ 32) : val L f < 2 ^ (32 * L) := by
  induction L with
  | zero => simp [val]
  | succ L ih =>
    rw [val_succ]
    have h1 := hf L
    have : f L * 2 ^ (32 * L) ≤ (2 ^ 32 - 1) * 2 ^ (32 * L) :=
      Nat.mul_le_mul_right _ (by omega)
    have e : 2 ^ (32 * (L + 1)) = 2 ^ 32 * 2 ^ (32 * L) := by rw [← pow_add]; ring_nf
    rw [e]
    have : (2 ^ 32 - 1) * 2 ^ (32 * L) + 2 ^ (32 * L) = 2 ^ 32 * 2 ^ (32 * L) := by
      rw [Nat.sub_mul, one_mul]; have := Nat.one_le_two_pow (n := 32 * L)
      have : 2 ^ (32 * L) ≤ 2 ^ 32 * 2 ^ (32 * L) := Nat.le_mul_of_pos_left _ (by norm_num)
      omega
    omega

theorem term_le_val {L i : ℕ} (hi : i < L) (f : ℕ → ℕ) : f i * 2 ^ (32 * i) ≤ val L f :=
  Finset.single_le_sum (f := fun j => f j * 2 ^ (32 * j)) (fun _ _ => Nat.zero_le _)
    (Finset.mem_range.mpr hi)

/-- A digit array whose value is below `2^(32j)` has zero digits from `j` on. -/
theorem digit_zero_of_val_lt {L j i : ℕ} {f : ℕ → ℕ} (hv : val L f < 2 ^ (32 * j)) (hji : j ≤ i)
    (hi : i < L) : f i = 0 := by
  by_contra h
  have h1 := term_le_val hi f
  have : 2 ^ (32 * j) ≤ f i * 2 ^ (32 * i) :=
    (Nat.pow_le_pow_right (by norm_num) (by omega)).trans (Nat.le_mul_of_pos_left _ (by omega))
  omega

theorem val_extend {L j : ℕ} {f : ℕ → ℕ} (h : ∀ i, j ≤ i → i < L → f i = 0) (hj : j ≤ L) :
    val L f = val j f := by
  induction L with
  | zero => rw [show j = 0 by omega]
  | succ L ih =>
    rcases eq_or_lt_of_le hj with rfl | hj'
    · rfl
    · rw [val_succ, ih (fun i hi hiL => h i hi (by omega)) (by omega), h L (by omega) (by omega)]
      simp

theorem val_congr {L : ℕ} {f g : ℕ → ℕ} (h : ∀ i < L, f i = g i) : val L f = val L g :=
  Finset.sum_congr rfl fun i hi => by rw [h i (Finset.mem_range.mp hi)]

theorem val_update {L k : ℕ} (hk : k < L) (f : ℕ → ℕ) (x : ℕ) :
    val L (Function.update f k x) + f k * 2 ^ (32 * k) = val L f + x * 2 ^ (32 * k) := by
  unfold val
  rw [← Finset.add_sum_erase _ _ (Finset.mem_range.mpr hk),
    ← Finset.add_sum_erase (Finset.range L) (fun j => f j * 2 ^ (32 * j)) (Finset.mem_range.mpr hk)]
  have : ∑ j ∈ (Finset.range L).erase k, Function.update f k x j * 2 ^ (32 * j) =
      ∑ j ∈ (Finset.range L).erase k, f j * 2 ^ (32 * j) :=
    Finset.sum_congr rfl fun j hj => by rw [Function.update_of_ne (Finset.ne_of_mem_erase hj)]
  rw [this, Function.update_self]
  ring

/-! ## 11b (i). The carry loop and `mul_digits` (`ES.cpp:118-142`) -/

/-- The carry loop `for (k = i; c != 0; ++k) { s = out[k] + (c & 0xFFFFFFFF); out[k] = (uint32)s;
c = (c >> 32) + (s >> 32); }` (`ES.cpp:126-130`, `132-136`), with fuel. -/
def carry : ℕ → (ℕ → ℕ) → ℕ → ℕ → (ℕ → ℕ)
  | 0, out, _, _ => out
  | fuel + 1, out, k, c =>
    if c = 0 then out
    else carry fuel (Function.update out k ((out k + c % 2 ^ 32) % 2 ^ 32)) (k + 1)
      (c / 2 ^ 32 + (out k + c % 2 ^ 32) / 2 ^ 32)

/-- **The carry loop is exact and stays in range**: with digits `< 2³²`, digits from `L` on zero, a
`uint64_t` carry, and a total below `2^(32L)`, the loop writes only indices `< L`, keeps digits
`< 2³²`, every `uint64_t` intermediate (`s`, the new carry) stays `< 2⁶⁴`, and adds `c·2^(32k)` to
the value. -/
theorem carry_spec (L : ℕ) : ∀ (fuel : ℕ) (out : ℕ → ℕ) (k c : ℕ), (∀ i, out i < 2 ^ 32) →
    (∀ i, L ≤ i → out i = 0) → c < 2 ^ 64 → val L out + c * 2 ^ (32 * k) < 2 ^ (32 * L) →
    L ≤ k + fuel →
    (∀ i, carry fuel out k c i < 2 ^ 32) ∧ (∀ i, L ≤ i → carry fuel out k c i = 0) ∧
      val L (carry fuel out k c) = val L out + c * 2 ^ (32 * k) := by
  intro fuel
  induction fuel with
  | zero =>
    intro out k c hd hz hc hfit hfuel
    by_cases hc0 : c = 0
    · subst hc0; exact ⟨hd, hz, by simp [carry]⟩
    · exfalso
      have : 2 ^ (32 * L) ≤ c * 2 ^ (32 * k) :=
        (Nat.pow_le_pow_right (by norm_num) (by omega)).trans (Nat.le_mul_of_pos_left _ (by omega))
      omega
  | succ fuel ih =>
    intro out k c hd hz hc hfit hfuel
    by_cases hc0 : c = 0
    · subst hc0
      have e : carry (fuel + 1) out k 0 = out := by simp [carry]
      rw [e]; exact ⟨hd, hz, by simp⟩
    have hkL : k < L := by
      by_contra hk
      have : 2 ^ (32 * L) ≤ c * 2 ^ (32 * k) :=
        (Nat.pow_le_pow_right (by norm_num) (by omega)).trans (Nat.le_mul_of_pos_left _ (by omega))
      omega
    set s := out k + c % 2 ^ 32
    set c' := c / 2 ^ 32 + s / 2 ^ 32
    have hs : s < 2 ^ 33 := by
      have := hd k; have := Nat.mod_lt c (show 0 < 2 ^ 32 by norm_num); simp only [s]; omega
    have hc' : c' < 2 ^ 64 := by
      have : c / 2 ^ 32 < 2 ^ 32 := Nat.div_lt_of_lt_mul (by simpa using hc)
      have : s / 2 ^ 32 < 2 := Nat.div_lt_of_lt_mul (by simpa using hs)
      simp only [c']; omega
    have hid : s % 2 ^ 32 + c' * 2 ^ 32 = out k + c := by
      have h1 := Nat.mod_add_div s (2 ^ 32)
      have h2 := Nat.mod_add_div c (2 ^ 32)
      simp only [c', s] at *; nlinarith
    have hup := val_update hkL out (s % 2 ^ 32)
    have hpow : 2 ^ (32 * (k + 1)) = 2 ^ (32 * k) * 2 ^ 32 := by rw [← pow_add]; ring_nf
    have hval : val L (Function.update out k (s % 2 ^ 32)) + c' * 2 ^ (32 * (k + 1)) =
        val L out + c * 2 ^ (32 * k) := by
      rw [hpow]
      have : (s % 2 ^ 32 + c' * 2 ^ 32) * 2 ^ (32 * k) = (out k + c) * 2 ^ (32 * k) := by rw [hid]
      nlinarith
    have := ih (Function.update out k (s % 2 ^ 32)) (k + 1) c'
      (fun i => by
        rcases eq_or_ne i k with rfl | h
        · rw [Function.update_self]; exact Nat.mod_lt _ (by norm_num)
        · rw [Function.update_of_ne h]; exact hd i)
      (fun i hi => by rw [Function.update_of_ne (by omega)]; exact hz i hi) hc'
      (by rw [hval]; exact hfit) (by omega)
    simp only [carry, hc0, ↓reduceIte]
    exact ⟨this.1, this.2.1, by rw [this.2.2, hval]⟩

/-- The per-limb body of `mul_digits` (`ES.cpp:123-137`): `out += p[i]·lo·2^(32i)` then
`out += p[i]·hi·2^(32(i+1))`, each by the carry loop over the 8-limb buffer. -/
def mulBody (p : ℕ → ℕ) (m : ℕ) (out : ℕ → ℕ) (i : ℕ) : ℕ → ℕ :=
  carry 8 (carry 8 out i (p i * (m % 2 ^ 32))) (i + 1) (p i * (m / 2 ^ 32))

/-- `out` after the loop over `i < n` (`ES.cpp:122-137`), from `out = 0`. -/
def mulOut (p : ℕ → ℕ) (m : ℕ) : ℕ → ℕ → ℕ
  | 0 => fun _ => 0
  | n + 1 => mulBody p m (mulOut p m n) n

/-- `mul_digits` (`ES.cpp:119-142`): `p[i] := out[i]` for `i < n32 + 2`, then `n32 += 2`. -/
def mulDigits (p : ℕ → ℕ) (n32 m : ℕ) : ℕ → ℕ :=
  fun i => if i < n32 + 2 then mulOut p m n32 i else p i

theorem mulOut_spec (p : ℕ → ℕ) (m : ℕ) (hp : ∀ i, p i < 2 ^ 32) (hm : m < 2 ^ 64) (n : ℕ)
    (hfit : val n p * m < 2 ^ 256) :
    (∀ i, mulOut p m n i < 2 ^ 32) ∧ (∀ i, 8 ≤ i → mulOut p m n i = 0) ∧
      val 8 (mulOut p m n) = val n p * m := by
  induction n with
  | zero => simp [mulOut, val]
  | succ n ih =>
    have hle : val n p * m ≤ val (n + 1) p * m := Nat.mul_le_mul_right _ (by rw [val_succ]; omega)
    obtain ⟨h1, h2, h3⟩ := ih (lt_of_le_of_lt hle hfit)
    have hlo : p n * (m % 2 ^ 32) < 2 ^ 64 := by
      have := hp n; have := Nat.mod_lt m (show 0 < 2 ^ 32 by norm_num)
      calc p n * (m % 2 ^ 32) < 2 ^ 32 * 2 ^ 32 := Nat.mul_lt_mul'' (hp n) this
        _ = 2 ^ 64 := by norm_num
    have hhi : p n * (m / 2 ^ 32) < 2 ^ 64 := by
      have : m / 2 ^ 32 < 2 ^ 32 := Nat.div_lt_of_lt_mul (by simpa using hm)
      calc p n * (m / 2 ^ 32) < 2 ^ 32 * 2 ^ 32 := Nat.mul_lt_mul'' (hp n) this
        _ = 2 ^ 64 := by norm_num
    have hm' : m % 2 ^ 32 + (m / 2 ^ 32) * 2 ^ 32 = m := Nat.mod_add_div' m _
    have hpow : 2 ^ (32 * (n + 1)) = 2 ^ (32 * n) * 2 ^ 32 := by rw [← pow_add]; ring_nf
    have htot : val (n + 1) p * m = val n p * m + p n * (m % 2 ^ 32) * 2 ^ (32 * n) +
        p n * (m / 2 ^ 32) * 2 ^ (32 * (n + 1)) := by
      rw [val_succ, hpow]
      have : p n * m = p n * (m % 2 ^ 32) + p n * (m / 2 ^ 32) * 2 ^ 32 := by
        conv_lhs => rw [← hm']
        ring
      calc (val n p + p n * 2 ^ (32 * n)) * m = val n p * m + (p n * m) * 2 ^ (32 * n) := by ring
        _ = _ := by rw [this]; ring
    obtain ⟨g1, g2, g3⟩ := carry_spec 8 8 (mulOut p m n) n (p n * (m % 2 ^ 32)) h1 h2 hlo
      (by rw [h3]; have := hfit; rw [htot] at this; norm_num at this ⊢; omega) (by omega)
    obtain ⟨k1, k2, k3⟩ := carry_spec 8 8 _ (n + 1) (p n * (m / 2 ^ 32)) g1 g2 hhi
      (by rw [g3, h3]; have := hfit; rw [htot] at this; norm_num at this ⊢; omega) (by omega)
    refine ⟨k1, k2, ?_⟩
    simp only [mulOut, mulBody]
    rw [k3, g3, h3, htot]

/-- **`mul_digits` is exact** (`ES.cpp:118-142`): for a digit array `p` of `n32 ≤ 6` limbs (zero
above) and `m < 2⁵³` with `P·m < 2^(32(n32+2))` and `P·m < 2²⁵⁶` (the 8-limb `out` buffer), the new
array has `n32 + 2` limbs, digits `< 2³²`, zero above, and value `P·m`; no write leaves `out[0..8)`. -/
theorem mulDigits_spec (p : ℕ → ℕ) (n32 m : ℕ) (hp : ∀ i, p i < 2 ^ 32)
    (hz : ∀ i, n32 ≤ i → p i = 0) (hn : n32 ≤ 6) (hm : m < 2 ^ 64)
    (hfit : val n32 p * m < 2 ^ (32 * (n32 + 2))) :
    (∀ i, mulDigits p n32 m i < 2 ^ 32) ∧ (∀ i, n32 + 2 ≤ i → mulDigits p n32 m i = 0) ∧
      val (n32 + 2) (mulDigits p n32 m) = val n32 p * m := by
  have hfit' : val n32 p * m < 2 ^ 256 :=
    lt_of_lt_of_le hfit (Nat.pow_le_pow_right (by norm_num) (by omega))
  obtain ⟨h1, h2, h3⟩ := mulOut_spec p m hp hm n32 hfit'
  have hzero : ∀ i, n32 + 2 ≤ i → mulOut p m n32 i = 0 := by
    intro i hi
    by_cases h8 : i < 8
    · exact digit_zero_of_val_lt (L := 8) (j := n32 + 2) (by rw [h3]; exact hfit) hi h8
    · exact h2 i (by omega)
  refine ⟨fun i => ?_, fun i hi => ?_, ?_⟩
  · unfold mulDigits; split_ifs; exacts [h1 i, hp i]
  · unfold mulDigits; simp only [show ¬ i < n32 + 2 by omega, ↓reduceIte]; exact hz i (by omega)
  · rw [← h3, val_extend (j := n32 + 2) (L := 8) (fun i hi _ => hzero i hi) (by omega)]
    exact val_congr fun i hi => by simp [mulDigits, hi]

/-! ## 11b (i). Shift and placement (`ES.cpp:185-204`) -/

/-- `sh[i]` after the shift loop (`ES.cpp:189-194`): `(uint32)(p[i] << r) | (uint32)((p[i−1] << r)
>> 32)` (the second term absent for `i = 0`). -/
def sh (p : ℕ → ℕ) (r i : ℕ) : ℕ :=
  (p i * 2 ^ r) % 2 ^ 32 ||| (if i = 0 then 0 else (p (i - 1) * 2 ^ r) / 2 ^ 32)

theorem sh_eq (p : ℕ → ℕ) (hp : ∀ i, p i < 2 ^ 32) {r : ℕ} (hr : r < 32) (i : ℕ) :
    sh p r i = (p i * 2 ^ r) % 2 ^ 32 + (if i = 0 then 0 else (p (i - 1) * 2 ^ r) / 2 ^ 32) := by
  unfold sh
  set hi := (if i = 0 then 0 else (p (i - 1) * 2 ^ r) / 2 ^ 32)
  have hhi : hi < 2 ^ r := by
    simp only [hi]; split_ifs
    · positivity
    · apply Nat.div_lt_of_lt_mul
      calc p (i - 1) * 2 ^ r < 2 ^ 32 * 2 ^ r := Nat.mul_lt_mul_of_pos_right (hp _) (by positivity)
        _ = 2 ^ 32 * 2 ^ r := rfl
  have hlow : (p i * 2 ^ r) % 2 ^ 32 = (p i % 2 ^ (32 - r)) <<< r := by
    rw [Nat.shiftLeft_eq, show (2 : ℕ) ^ 32 = 2 ^ (32 - r) * 2 ^ r by
      rw [← pow_add]; congr 1; omega]
    exact Nat.mul_mod_mul_right _ _ _
  rw [hlow, ← Nat.shiftLeft_add_eq_or_of_lt hhi]

/-- The `uint64_t` shift `p[i] << r` does not wrap (`ES.cpp:191`). -/
theorem shift_no_wrap {x r : ℕ} (hx : x < 2 ^ 32) (hr : r < 32) : x * 2 ^ r < 2 ^ 64 :=
  calc x * 2 ^ r < 2 ^ 32 * 2 ^ 32 :=
        Nat.mul_lt_mul'' hx (Nat.pow_lt_pow_right (by norm_num) hr)
    _ = 2 ^ 64 := by norm_num

theorem sh_lt (p : ℕ → ℕ) (hp : ∀ i, p i < 2 ^ 32) {r : ℕ} (hr : r < 32) (i : ℕ) :
    sh p r i < 2 ^ 32 := by
  rw [sh_eq p hp hr]
  have hlow : (p i * 2 ^ r) % 2 ^ 32 = (p i % 2 ^ (32 - r)) * 2 ^ r := by
    rw [show (2 : ℕ) ^ 32 = 2 ^ (32 - r) * 2 ^ r by rw [← pow_add]; congr 1; omega]
    exact Nat.mul_mod_mul_right _ _ _
  have h1 : p i % 2 ^ (32 - r) < 2 ^ (32 - r) := Nat.mod_lt _ (by positivity)
  have hhi : (if i = 0 then 0 else (p (i - 1) * 2 ^ r) / 2 ^ 32) < 2 ^ r := by
    split_ifs
    · positivity
    · exact Nat.div_lt_of_lt_mul (Nat.mul_lt_mul_of_pos_right (hp _) (by positivity))
  rw [hlow]
  have : (p i % 2 ^ (32 - r)) * 2 ^ r ≤ (2 ^ (32 - r) - 1) * 2 ^ r :=
    Nat.mul_le_mul_right _ (by omega)
  have e : (2 ^ (32 - r) - 1) * 2 ^ r + 2 ^ r = 2 ^ 32 := by
    rw [Nat.sub_mul, one_mul, ← pow_add, show 32 - r + r = 32 by omega]
    have : 2 ^ r ≤ 2 ^ 32 := Nat.pow_le_pow_right (by norm_num) hr.le
    omega
  omega

/-- **The shift is exact**: `Σ_{i ≤ n} sh[i]·2^(32i) = P·2^r` for `P = val n p` (`ES.cpp:189-194`;
`sh` has `n + 1 ≤ 9` entries). -/
theorem shift_spec (p : ℕ → ℕ) (hp : ∀ i, p i < 2 ^ 32) {r : ℕ} (hr : r < 32) (n : ℕ)
    (hz : ∀ i, n ≤ i → p i = 0) :
    val (n + 1) (sh p r) = val n p * 2 ^ r := by
  have key : ∀ j, val (j + 1) (sh p r) + (p j * 2 ^ r) / 2 ^ 32 * 2 ^ (32 * (j + 1)) =
      val (j + 1) p * 2 ^ r := by
    intro j
    induction j with
    | zero =>
      have e0 : sh p r 0 = (p 0 * 2 ^ r) % 2 ^ 32 := by
        rw [sh_eq p hp hr]; simp
      simp only [val, Finset.sum_range_one, e0, mul_zero, pow_zero, mul_one, zero_add]
      have := Nat.mod_add_div (p 0 * 2 ^ r) (2 ^ 32)
      nlinarith
    | succ j ih =>
      have e1 : sh p r (j + 1) = (p (j + 1) * 2 ^ r) % 2 ^ 32 + (p j * 2 ^ r) / 2 ^ 32 := by
        rw [sh_eq p hp hr]; simp
      rw [val_succ (j + 1) (sh p r), val_succ (j + 1) p, e1]
      have hpow : 2 ^ (32 * (j + 1 + 1)) = 2 ^ (32 * (j + 1)) * 2 ^ 32 := by
        rw [← pow_add]; ring_nf
      have := Nat.mod_add_div (p (j + 1) * 2 ^ r) (2 ^ 32)
      rw [hpow]
      have h2 : (p (j + 1) * 2 ^ r % 2 ^ 32 + 2 ^ 32 * (p (j + 1) * 2 ^ r / 2 ^ 32)) *
          2 ^ (32 * (j + 1)) = p (j + 1) * 2 ^ r * 2 ^ (32 * (j + 1)) := by rw [this]
      nlinarith [h2, ih]
  have h1 := key n
  have e : val (n + 1) p = val n p := by rw [val_succ, hz n le_rfl]; simp
  rw [e, hz n le_rfl] at h1
  simpa using h1

set_option exponentiation.threshold 6400 in
/-- **11b (i), the digit range of a product**: a product of `≤ 3` decoded factors has `P < 2¹⁵⁹`
and `−3222 ≤ e ≤ 2913`; with `s = e + 3232` (`ES.cpp:186`, `kMinExp = −3232`, `ES.h:85`) we have
`10 ≤ s ≤ 6145`, so `q = s / 32`, `r = s % 32` are the true quotient and remainder (`s ≥ 0`: C++
truncation agrees), and every nonzero `sh[i]` lands at digit `q + i ≤ 196 < 204 = kDigits`. -/
theorem place_index_le {P : ℕ} {e : ℤ} (hP : P < 2 ^ 159) (he1 : -3222 ≤ e) (he2 : e ≤ 2913)
    (p : ℕ → ℕ) (hp : ∀ i, p i < 2 ^ 32) (n : ℕ) (hz : ∀ i, n ≤ i → p i = 0)
    (hval : val n p = P) (i : ℕ) (hi : i ≤ n) (hne : sh p ((e + 3232).toNat % 32) i ≠ 0) :
    10 ≤ e + 3232 ∧ (e + 3232).toNat / 32 + i ≤ 196 := by
  refine ⟨by omega, ?_⟩
  set s := (e + 3232).toNat
  have hs : s ≤ 6145 := by omega
  have hr : s % 32 < 32 := Nat.mod_lt _ (by norm_num)
  have hsv := shift_spec p hp hr n hz
  have h1 : sh p (s % 32) i * 2 ^ (32 * i) ≤ P * 2 ^ (s % 32) := by
    rw [← hval, ← hsv]; exact term_le_val (by omega) _
  have h2 : 2 ^ (32 * i) ≤ P * 2 ^ (s % 32) :=
    (Nat.le_mul_of_pos_left _ (Nat.pos_of_ne_zero hne)).trans h1
  have h3 : 2 ^ (32 * i) * 2 ^ (32 * (s / 32)) ≤ P * 2 ^ s := by
    calc 2 ^ (32 * i) * 2 ^ (32 * (s / 32)) ≤ P * 2 ^ (s % 32) * 2 ^ (32 * (s / 32)) :=
          Nat.mul_le_mul_right _ h2
      _ = P * 2 ^ s := by rw [mul_assoc, ← pow_add, Nat.mod_add_div s 32]
  have h4 : P * 2 ^ s < 2 ^ (159 + 6145) :=
    calc P * 2 ^ s < 2 ^ 159 * 2 ^ s := Nat.mul_lt_mul_of_pos_right hP (by positivity)
      _ ≤ 2 ^ 159 * 2 ^ 6145 := Nat.mul_le_mul_left _ (Nat.pow_le_pow_right (by norm_num) hs)
      _ = 2 ^ (159 + 6145) := by rw [← pow_add]
  have h5 : 2 ^ (32 * i + 32 * (s / 32)) < 2 ^ (159 + 6145) := by
    rw [pow_add]; exact lt_of_le_of_lt h3 h4
  have := (Nat.pow_lt_pow_iff_right (by norm_num : 1 < 2)).mp h5
  omega

theorem ite_t {α : Type*} {c : Prop} [Decidable c] (h : c) (a b : α) :
    (if c then a else b) = a := by simp [h]

theorem ite_f {α : Type*} {c : Prop} [Decidable c] (h : ¬ c) (a b : α) :
    (if c then a else b) = b := by simp [h]

/-! ## 11b (ii)–(v). The digit array `d_[204]` of `int64_t` (`ES.h:84-90`, `ES.cpp:195-247`) -/

/-- The accumulator's value in units of `2^kMinExp = 2^−3232`: `Σ_{k<204} d_k·2^(32k)` (`ES.h:89`). -/
def Vz (d : ℕ → ℤ) : ℤ := ∑ k ∈ Finset.range 204, d k * 2 ^ (32 * k)

/-- One carry step `step(k)` (`ES.cpp:216-221`): `c = v >> 32` (C++20 arithmetic shift = floor
division, `step_shift_eq`), `d_k := v − c·2³²`, `d_{k+1} += c`. -/
def step (d : ℕ → ℤ) (k : ℕ) : ℕ → ℤ := fun j =>
  if j = k then d k - d k / 4294967296 * 4294967296
  else if j = k + 1 then d (k + 1) + d k / 4294967296 else d j

/-- The code's `v >> 32` on `int64_t` is floor division by `2³²` (C++20 [expr.shift]). -/
theorem step_shift_eq (v : ℤ) : v >>> (32 : ℕ) = v / 4294967296 := by
  rw [Int.shiftRight_eq_div_pow]; norm_num

theorem step_val (d : ℕ → ℤ) {k : ℕ} (hk : k + 1 < 204) : Vz (step d k) = Vz d := by
  have hdiff : Vz (step d k) - Vz d = ∑ j ∈ Finset.range 204, (step d k j - d j) * 2 ^ (32 * j) := by
    simp only [Vz, ← Finset.sum_sub_distrib, sub_mul]
  have h := Finset.sum_eq_add_of_mem (s := Finset.range 204)
    (f := fun j => (step d k j - d j) * 2 ^ (32 * j)) k (k + 1) (Finset.mem_range.mpr (by omega))
    (Finset.mem_range.mpr hk) (by omega) (fun c _ hc => by
      simp [step, hc.1, hc.2])
  rw [h] at hdiff
  simp only [step, show k + 1 ≠ k by omega, ↓reduceIte] at hdiff
  have hp : (2 : ℤ) ^ (32 * (k + 1)) = 2 ^ (32 * k) * 4294967296 := by
    rw [show 32 * (k + 1) = 32 * k + 32 by ring, pow_add]; norm_num
  rw [hp] at hdiff
  linarith [hdiff]

/-- **Int64 safety of one step**: for `|v| ≤ 2⁶³ − 2³²` the carry `c = ⌊v/2³²⌋` has
`|c| ≤ |v|/2³² + 1`, `c·2³²` and `v − c·2³²` are `int64_t` values and the new digit is in
`[0, 2³²)`. -/
theorem step_safe {v : ℤ} (hv : |v| ≤ 9223372036854775808 - 4294967296) :
    let c := v / 4294967296
    0 ≤ v - c * 4294967296 ∧ v - c * 4294967296 < 4294967296 ∧
      -9223372036854775808 ≤ c * 4294967296 ∧ c * 4294967296 ≤ 9223372036854775807 ∧
      |c| * 4294967296 ≤ |v| + 4294967296 := by
  intro c
  have h1 := Int.ediv_mul_le v (show (4294967296 : ℤ) ≠ 0 by norm_num)
  have h2 := Int.lt_ediv_add_one_mul_self v (show (0 : ℤ) < 4294967296 by norm_num)
  have ha := abs_le.mp hv
  refine ⟨by omega, by linarith, by nlinarith, by omega, ?_⟩
  rcases abs_cases c with ⟨hc, _⟩ | ⟨hc, _⟩ <;> rcases abs_cases v with ⟨hv', _⟩ | ⟨hv', _⟩ <;>
    rw [hc, hv'] <;> nlinarith

/-- Normal form after `normalize()` (`ES.cpp:210-231`): nonzero digits only in `[lo, hi]`, digits
below `hi` in `[0, 2³²)`, the top digit in `[−2³¹, 2³¹)` unless `hi = 203 = kDigits − 1`. -/
def NF (d : ℕ → ℤ) (lo hi : ℕ) : Prop :=
  (∀ k, (k < lo ∨ hi < k) → d k = 0) ∧ (∀ k, lo ≤ k → k < hi → 0 ≤ d k ∧ d k < 4294967296) ∧
    (hi < 203 → -2147483648 ≤ d hi ∧ d hi < 2147483648)

/-- The `for (k = lo_; k < hi_; ++k) step(k)` loop (`ES.cpp:222-224`), as `n = hi − lo` steps. -/
def forLoop (d : ℕ → ℤ) (lo : ℕ) : ℕ → ℕ → ℤ
  | 0 => d
  | n + 1 => step (forLoop d lo n) (lo + n)

/-- The `while (hi_ < kDigits − 1 && (d_[hi_] >= 2³¹ || d_[hi_] < −2³¹)) { step(hi_); ++hi_; }`
loop (`ES.cpp:226-230`), with fuel. -/
def whileLoop : ℕ → (ℕ → ℤ) → ℕ → (ℕ → ℤ) × ℕ
  | 0, d, hi => (d, hi)
  | f + 1, d, hi =>
    if hi < 203 ∧ (2147483648 ≤ d hi ∨ d hi < -2147483648) then whileLoop f (step d hi) (hi + 1)
    else (d, hi)

theorem whileLoop_succ (f : ℕ) (d : ℕ → ℤ) (hi : ℕ) : whileLoop (f + 1) d hi =
    if hi < 203 ∧ (2147483648 ≤ d hi ∨ d hi < -2147483648) then whileLoop f (step d hi) (hi + 1)
    else (d, hi) := rfl

/-- The pre-normalization digit bound `B_d = 2⁶² + 2³²` (`2^30` adds of `< 2³²` on a normal form). -/
def Bd : ℤ := 4611686018427387904 + 4294967296

theorem forLoop_spec (d : ℕ → ℤ) (lo hi : ℕ) (hlh : lo ≤ hi) (hhi : hi ≤ 203)
    (hb : ∀ k, lo ≤ k → k ≤ hi → |d k| ≤ Bd) :
    ∀ n ≤ hi - lo,
      Vz (forLoop d lo n) = Vz d ∧
      (∀ k, lo ≤ k → k < lo + n → 0 ≤ forLoop d lo n k ∧ forLoop d lo n k < 4294967296) ∧
      |forLoop d lo n (lo + n)| ≤ Bd + 2147483648 ∧
      (∀ k, (k < lo ∨ lo + n < k) → forLoop d lo n k = d k) := by
  intro n
  induction n with
  | zero =>
    intro _
    refine ⟨rfl, fun k h1 h2 => by omega, ?_, fun k _ => rfl⟩
    have := hb lo le_rfl hlh
    simp only [forLoop, add_zero]; unfold Bd at *; linarith
  | succ n ih =>
    intro hn
    obtain ⟨h1, h2, h3, h4⟩ := ih (by omega)
    set e := forLoop d lo n
    have hv : |e (lo + n)| ≤ 9223372036854775808 - 4294967296 := by unfold Bd at h3; linarith
    obtain ⟨s1, s2, -, -, s5⟩ := step_safe hv
    have hnext : |e (lo + n + 1)| ≤ Bd := by
      rw [h4 _ (Or.inr (by omega))]; exact hb _ (by omega) (by omega)
    have hc : |e (lo + n) / 4294967296| ≤ 2147483648 := by
      unfold Bd at h3; nlinarith [abs_nonneg (e (lo + n) / 4294967296)]
    refine ⟨?_, fun k hk1 hk2 => ?_, ?_, fun k hk => ?_⟩
    · simp only [forLoop]; rw [step_val _ (by omega), h1]
    · simp only [forLoop, step]
      by_cases hk : k = lo + n
      · subst hk; simp only [↓reduceIte]; exact ⟨s1, s2⟩
      · rw [ite_f hk, ite_f (by omega)]; exact h2 k hk1 (by omega)
    · have hval : forLoop d lo (n + 1) (lo + (n + 1)) = e (lo + n + 1) + e (lo + n) / 4294967296 := by
        simp only [forLoop, step]
        rw [ite_f (by omega), ite_t (by omega)]
      rw [hval]
      calc |e (lo + n + 1) + e (lo + n) / 4294967296|
          ≤ |e (lo + n + 1)| + |e (lo + n) / 4294967296| := abs_add_le _ _
        _ ≤ Bd + 2147483648 := by linarith
    · simp only [forLoop, step]
      rw [ite_f (by omega), ite_f (by omega)]
      exact h4 k (by omega)

/-- `normalize()` on a touched accumulator (`ES.cpp:210-231`): the for loop, then the while loop. -/
def normalizeD (d : ℕ → ℤ) (lo hi : ℕ) : (ℕ → ℤ) × ℕ :=
  whileLoop 204 (forLoop d lo (hi - lo)) hi

/-- **11b (ii)/(iii)/(iv), `normalize()`**: on a touched range `lo ≤ hi ≤ 203` with digits outside
it zero, every digit `≤ 202` bounded by `B_d = 2⁶² + 2³²` and the top digit `d_203` by `2⁶²`, every
`int64_t` operation of `normalize()` stays in range, the value is preserved, and the result is in
normal form `NF`; the while loop runs at most once. -/
theorem normalize_spec (d : ℕ → ℤ) (lo hi : ℕ) (hlh : lo ≤ hi) (hhi : hi ≤ 203)
    (hz : ∀ k, (k < lo ∨ hi < k) → d k = 0) (hb : ∀ k, k ≤ 202 → |d k| ≤ Bd)
    (htop : |d 203| ≤ 4611686018427387905) :
    Vz (normalizeD d lo hi).1 = Vz d ∧ NF (normalizeD d lo hi).1 lo (normalizeD d lo hi).2 ∧
      lo ≤ (normalizeD d lo hi).2 ∧ (normalizeD d lo hi).2 ≤ 203 ∧
      (normalizeD d lo hi).2 ≤ hi + 1 := by
  have hb' : ∀ k, lo ≤ k → k ≤ hi → |d k| ≤ Bd := by
    intro k _ hk
    rcases Nat.lt_or_ge k 203 with h | h
    · exact hb k (by omega)
    · rw [show k = 203 by omega]; unfold Bd; linarith
  obtain ⟨h1, h2, h3, h4⟩ := forLoop_spec d lo hi hlh hhi hb' (hi - lo) le_rfl
  set e := forLoop d lo (hi - lo)
  rw [show lo + (hi - lo) = hi by omega] at h2 h3 h4
  have hez : ∀ k, (k < lo ∨ hi < k) → e k = 0 := fun k hk => by rw [h4 k hk]; exact hz k hk
  unfold normalizeD
  by_cases hw : hi < 203 ∧ (2147483648 ≤ e hi ∨ e hi < -2147483648)
  · -- one step, then the loop stops
    have hv : |e hi| ≤ 9223372036854775808 - 4294967296 := by unfold Bd at h3; linarith
    obtain ⟨s1, s2, -, -, s5⟩ := step_safe hv
    have hc : |e hi / 4294967296| < 2147483648 := by
      unfold Bd at h3; nlinarith [abs_nonneg (e hi / 4294967296)]
    set e' := step e hi
    have hnew : e' (hi + 1) = e hi / 4294967296 := by
      simp only [e', step, show hi + 1 ≠ hi by omega, ↓reduceIte]
      rw [hez (hi + 1) (Or.inr (by omega)), zero_add]
    have hstop : ¬ (hi + 1 < 203 ∧ (2147483648 ≤ e' (hi + 1) ∨ e' (hi + 1) < -2147483648)) := by
      rw [hnew]; have := abs_lt.mp hc; omega
    have hres : whileLoop 204 e hi = (e', hi + 1) := by
      rw [show whileLoop 204 e hi = whileLoop (203 + 1) e hi from rfl, whileLoop_succ, ite_t hw,
        show whileLoop 203 e' (hi + 1) = whileLoop (202 + 1) e' (hi + 1) from rfl, whileLoop_succ,
        ite_f hstop]
    rw [hres]; dsimp only
    refine ⟨by rw [step_val _ (by omega), h1], ⟨fun k hk => ?_, fun k hk1 hk2 => ?_, fun _ => ?_⟩,
      by omega, by omega, le_rfl⟩
    · simp only [e', step]
      rw [ite_f (by omega), ite_f (by omega)]; exact hez k (by omega)
    · simp only [e', step]
      by_cases hk : k = hi
      · subst hk; simp only [↓reduceIte]; exact ⟨s1, s2⟩
      · rw [ite_f hk, ite_f (by omega)]; exact h2 k hk1 (by omega)
    · rw [hnew]; have := abs_lt.mp hc; constructor <;> linarith
  · have hres : whileLoop 204 e hi = (e, hi) := by
      rw [show whileLoop 204 e hi = whileLoop (203 + 1) e hi from rfl, whileLoop_succ, ite_f hw]
    rw [hres]; dsimp only
    refine ⟨h1, ⟨hez, h2, fun hlt => ?_⟩, hlh, hhi, by omega⟩
    push Not at hw
    have := hw hlt
    constructor <;> omega

/-- The scan of `sign()` (`ES.cpp:240-246`) over `k = lo + n, …, lo`: the sign of the first
nonzero digit from the top, `0` if none. -/
def scan (d : ℕ → ℤ) (lo : ℕ) : ℕ → ℤ
  | 0 => Int.sign (d lo)
  | n + 1 => if d (lo + n + 1) ≠ 0 then Int.sign (d (lo + n + 1)) else scan d lo n

theorem partial_bounds (d : ℕ → ℤ) (lo : ℕ) (hd : ∀ k, 0 ≤ d k ∧ d k < 4294967296) :
    ∀ n, 0 ≤ ∑ k ∈ Finset.range (n + 1), d (lo + k) * 2 ^ (32 * (lo + k)) ∧
      ∑ k ∈ Finset.range (n + 1), d (lo + k) * 2 ^ (32 * (lo + k)) < 2 ^ (32 * (lo + n + 1)) := by
  intro n
  induction n with
  | zero =>
    simp only [zero_add, Finset.sum_range_one, add_zero]
    obtain ⟨a, b⟩ := hd lo
    have hp : (2 : ℤ) ^ (32 * (lo + 1)) = 4294967296 * 2 ^ (32 * lo) := by
      rw [show 32 * (lo + 1) = 32 + 32 * lo by ring, pow_add]; norm_num
    rw [hp]
    constructor
    · positivity
    · exact mul_lt_mul_of_pos_right b (by positivity)
  | succ n ih =>
    rw [Finset.sum_range_succ]
    obtain ⟨a, b⟩ := hd (lo + (n + 1))
    have hp : (2 : ℤ) ^ (32 * (lo + (n + 1) + 1)) = 4294967296 * 2 ^ (32 * (lo + (n + 1))) := by
      rw [show 32 * (lo + (n + 1) + 1) = 32 + 32 * (lo + (n + 1)) by ring, pow_add]; norm_num
    have he : lo + n + 1 = lo + (n + 1) := by omega
    rw [he] at ih
    constructor
    · nlinarith [ih.1, pow_pos (show (0 : ℤ) < 2 by norm_num) (32 * (lo + (n + 1)))]
    · rw [hp]
      have : d (lo + (n + 1)) ≤ 4294967295 := by omega
      nlinarith [ih.2, pow_pos (show (0 : ℤ) < 2 by norm_num) (32 * (lo + (n + 1)))]

/-- **11b (v), `sign()` is exact**: on a normal form (`NF`, which `normalize()` produces), the scan
from `hi` down to `lo` returns the sign of the value. -/
theorem scan_sign (d : ℕ → ℤ) (lo hi : ℕ) (hlh : lo ≤ hi) (hhi : hi < 204) (hnf : NF d lo hi) :
    scan d lo (hi - lo) = Int.sign (Vz d) := by
  obtain ⟨hz, hlow, -⟩ := hnf
  -- the value is the sum over [lo, hi]
  have hV : Vz d = ∑ k ∈ Finset.range (hi - lo + 1), d (lo + k) * 2 ^ (32 * (lo + k)) := by
    unfold Vz
    rw [show (204 : ℕ) = lo + ((hi - lo + 1) + (204 - (hi + 1))) by omega, Finset.sum_range_add,
      Finset.sum_range_add]
    have e1 : ∑ k ∈ Finset.range lo, d k * 2 ^ (32 * k) = 0 :=
      Finset.sum_eq_zero fun k hk => by rw [hz k (Or.inl (Finset.mem_range.mp hk)), zero_mul]
    have e2 : ∑ k ∈ Finset.range (204 - (hi + 1)), d (lo + (hi - lo + 1 + k)) *
        2 ^ (32 * (lo + (hi - lo + 1 + k))) = 0 :=
      Finset.sum_eq_zero fun k _ => by rw [hz _ (Or.inr (by omega)), zero_mul]
    rw [e1, e2]; simp only [zero_add, add_zero]
  rw [hV]
  -- induction on the scanned length with lower digits in [0, 2³²)
  have key : ∀ n, n ≤ hi - lo → (∀ k, lo ≤ k → k < lo + n → 0 ≤ d k ∧ d k < 4294967296) →
      scan d lo n = Int.sign (∑ k ∈ Finset.range (n + 1), d (lo + k) * 2 ^ (32 * (lo + k))) := by
    intro n
    induction n with
    | zero =>
      intro _ _
      simp [scan, Int.sign_mul, Int.sign_eq_one_of_pos (pow_pos (show (0 : ℤ) < 2 by norm_num) _)]
    | succ n ih =>
      intro hn hlow'
      rw [Finset.sum_range_succ]
      set R := ∑ k ∈ Finset.range (n + 1), d (lo + k) * 2 ^ (32 * (lo + k))
      have hR := partial_bounds (fun k => if lo ≤ k ∧ k < lo + (n + 1) then d k else 0) lo
        (fun k => by split_ifs with h; exacts [hlow' k h.1 h.2, ⟨le_rfl, by norm_num⟩]) n
      have hRe : ∑ k ∈ Finset.range (n + 1),
          (fun k => if lo ≤ k ∧ k < lo + (n + 1) then d k else 0) (lo + k) * 2 ^ (32 * (lo + k)) =
          R := Finset.sum_congr rfl fun k hk => by
            have := Finset.mem_range.mp hk
            simp only [show lo ≤ lo + k ∧ lo + k < lo + (n + 1) by omega, and_self, ↓reduceIte]
      rw [hRe] at hR
      obtain ⟨hR0, hR1⟩ := hR
      have hpos : (0 : ℤ) < 2 ^ (32 * (lo + (n + 1))) := by positivity
      have he : lo + n + 1 = lo + (n + 1) := by omega
      rw [he] at hR1
      simp only [scan, he]
      by_cases hd0 : d (lo + (n + 1)) = 0
      · rw [ite_f (not_not.mpr hd0), hd0, zero_mul, add_zero]
        exact ih (by omega) (fun k h1 h2 => hlow' k h1 (by omega))
      · rw [ite_t hd0]
        rcases lt_or_gt_of_ne hd0 with hneg | hpos'
        · have : R + d (lo + (n + 1)) * 2 ^ (32 * (lo + (n + 1))) < 0 := by nlinarith
          rw [Int.sign_eq_neg_one_of_neg hneg, Int.sign_eq_neg_one_of_neg this]
        · have : 0 < R + d (lo + (n + 1)) * 2 ^ (32 * (lo + (n + 1))) := by nlinarith
          rw [Int.sign_eq_one_of_pos hpos', Int.sign_eq_one_of_pos this]
  exact key (hi - lo) le_rfl (fun k h1 h2 => hlow k h1 (by omega))

set_option exponentiation.threshold 7000 in
/-- **11b (iv), the top digit**: on a normal form with `hi = 203`,
`|d_203|·2^(32·203) ≤ |V| + 2^(32·203)`. With `N` products, each of magnitude `< 2^6304` units,
`|V| < N·2^6304`, so `|d_203| < N·2^−192 + 1`: the top digit stays below `2⁶²` (and every carry into
it in `int64_t`) for every `N ≤ 2²⁵⁴` (`top_digit_safe`). -/
theorem top_digit_bound (d : ℕ → ℤ) (lo : ℕ) (hnf : NF d lo 203) :
    |d 203| * 2 ^ (32 * 203) ≤ |Vz d| + 2 ^ (32 * 203) := by
  obtain ⟨hz, hlow, -⟩ := hnf
  have hV : Vz d = d 203 * 2 ^ (32 * 203) +
      ∑ k ∈ Finset.range 203, d k * 2 ^ (32 * k) := by
    unfold Vz; rw [Finset.sum_range_succ]; ring
  set R := ∑ k ∈ Finset.range 203, d k * 2 ^ (32 * k)
  have hR : 0 ≤ R ∧ R < 2 ^ (32 * 203) := by
    have := partial_bounds (fun k => if k < 203 then d k else 0) 0 (fun k => by
      split_ifs with h
      · by_cases hk : lo ≤ k
        · exact hlow k hk h
        · rw [hz k (Or.inl (by omega))]; norm_num
      · exact ⟨le_rfl, by norm_num⟩) 202
    simp only [zero_add] at this
    have e : ∑ k ∈ Finset.range 203, (if k < 203 then d k else 0) * 2 ^ (32 * k) = R :=
      Finset.sum_congr rfl fun k hk => by simp [Finset.mem_range.mp hk]
    rw [e] at this
    exact this
  rw [hV]
  have hp : (0 : ℤ) < 2 ^ (32 * 203) := by positivity
  rcases abs_cases (d 203) with ⟨h1, _⟩ | ⟨h1, _⟩ <;> rw [h1] <;>
    rcases abs_cases (d 203 * 2 ^ (32 * 203) + R) with ⟨h2, _⟩ | ⟨h2, _⟩ <;> rw [h2] <;> nlinarith

set_option exponentiation.threshold 7000 in
theorem top_digit_safe (d : ℕ → ℤ) (lo : ℕ) (hnf : NF d lo 203) {N : ℕ}
    (hV : |Vz d| ≤ N * 2 ^ 6304) (hN : N ≤ 2 ^ 254) : |d 203| ≤ 4611686018427387905 := by
  have h := top_digit_bound d lo hnf
  have hP : (0 : ℤ) < 2 ^ (32 * 203) := by positivity
  have hN' : (N : ℤ) * 2 ^ 6304 ≤ 2 ^ 254 * 2 ^ 6304 :=
    mul_le_mul_of_nonneg_right (by exact_mod_cast hN) (by positivity)
  have e1 : (2 : ℤ) ^ 254 * 2 ^ 6304 = 2 ^ 62 * 2 ^ (32 * 203) := by
    rw [← pow_add, ← pow_add]
  have h2 : |d 203| * 2 ^ (32 * 203) ≤ (2 ^ 62 + 1) * 2 ^ (32 * 203) := by
    rw [add_mul, one_mul, ← e1]; linarith
  have := le_of_mul_le_mul_right h2 hP
  norm_num at this
  exact this

/-! ## 11b. The product loop (`ES.cpp:163-181`) and a product's contribution -/

/-- The digits `p` and limb count `n32` after multiplying in the factors `ms` (the nonzero decoded
mantissas, in order) from `p = {1}`, `n32 = 1` (`ES.cpp:163-164, 180`). -/
def prodDigits : List ℕ → (ℕ → ℕ) × ℕ
  | [] => (fun i => if i = 0 then 1 else 0, 1)
  | m :: ms => let pn := prodDigits ms; (mulDigits pn.1 pn.2 m, pn.2 + 2)

theorem prodDigits_spec : ∀ ms : List ℕ, ms.length ≤ 3 → (∀ m ∈ ms, m < 2 ^ 53) →
    (∀ i, (prodDigits ms).1 i < 2 ^ 32) ∧ (∀ i, (prodDigits ms).2 ≤ i → (prodDigits ms).1 i = 0) ∧
      (prodDigits ms).2 = 1 + 2 * ms.length ∧ val (prodDigits ms).2 (prodDigits ms).1 = ms.prod ∧
      ms.prod ≤ 2 ^ (53 * ms.length)
  | [], _, _ => by
    refine ⟨fun i => by simp only [prodDigits]; split_ifs <;> norm_num, fun i hi => ?_, rfl,
      by simp [prodDigits, val], by simp⟩
    simp only [prodDigits] at hi ⊢; rw [ite_f (by omega)]
  | m :: ms, hlen, hm => by
    have hlen' : ms.length ≤ 2 := by simp at hlen; omega
    obtain ⟨h1, h2, h3, h4, h5⟩ := prodDigits_spec ms (by omega) (fun x hx => hm x (by simp [hx]))
    have hm0 : m < 2 ^ 53 := hm m (by simp)
    have hfit : val (prodDigits ms).2 (prodDigits ms).1 * m < 2 ^ (32 * ((prodDigits ms).2 + 2)) := by
      rw [h4, h3]
      calc ms.prod * m ≤ 2 ^ (53 * ms.length) * m := Nat.mul_le_mul_right _ h5
        _ < 2 ^ (53 * ms.length) * 2 ^ 53 := Nat.mul_lt_mul_of_pos_left hm0 (by positivity)
        _ = 2 ^ (53 * ms.length + 53) := by rw [← pow_add]
        _ ≤ 2 ^ (32 * (1 + 2 * ms.length + 2)) := Nat.pow_le_pow_right (by norm_num) (by omega)
    obtain ⟨k1, k2, k3⟩ := mulDigits_spec (prodDigits ms).1 (prodDigits ms).2 m h1 h2
      (by rw [h3]; omega) (lt_of_lt_of_le hm0 (Nat.pow_le_pow_right (by norm_num) (by norm_num))) hfit
    refine ⟨k1, k2, by simp only [prodDigits, h3, List.length_cons]; ring, ?_, ?_⟩
    · simp only [prodDigits]; rw [k3, h4, List.prod_cons, mul_comm]
    · simp only [List.prod_cons, List.length_cons]
      calc m * ms.prod ≤ 2 ^ 53 * 2 ^ (53 * ms.length) := Nat.mul_le_mul hm0.le h5
        _ = 2 ^ (53 * (ms.length + 1)) := by rw [← pow_add]; ring_nf

/-- A placed product (what `ES.cpp:185-204` adds): sign, digits `sh i` for `i ≤ n`, base digit `q`;
its contribution to `Vz` is `value`. -/
structure Contrib where
  neg : Bool
  sh : ℕ → ℕ
  q : ℕ
  n : ℕ
  sh_lt : ∀ i, sh i < 2 ^ 32
  idx : ∀ i, i ≤ n → sh i ≠ 0 → q + i ≤ 196
  ne : ∃ i ≤ n, sh i ≠ 0
  value : ℤ
  hval : value = (if neg then -1 else 1) * ∑ i ∈ Finset.range (n + 1), (sh i : ℤ) * 2 ^ (32 * (q + i))
  hbound : |value| < 2 ^ 6304

/-- The digit update `d_[q + i] += neg ? −sh[i] : sh[i]` (`ES.cpp:195-201`; zero `sh[i]` skipped,
which changes nothing). -/
def addD (d : ℕ → ℤ) (c : Contrib) : ℕ → ℤ := fun k =>
  if c.q ≤ k ∧ k ≤ c.q + c.n then d k + (if c.neg then -1 else 1) * (c.sh (k - c.q) : ℤ) else d k

theorem addD_val (d : ℕ → ℤ) (c : Contrib) : Vz (addD d c) = Vz d + c.value := by
  -- only digits with sh ≠ 0 change, all at index ≤ 196
  have hdiff : Vz (addD d c) - Vz d = ∑ k ∈ Finset.range 204,
      (if c.q ≤ k ∧ k ≤ c.q + c.n then (if c.neg then -1 else 1) * (c.sh (k - c.q) : ℤ) else 0) *
        2 ^ (32 * k) := by
    simp only [Vz, ← Finset.sum_sub_distrib, ← sub_mul]
    refine Finset.sum_congr rfl fun k _ => ?_
    simp only [addD]; split_ifs <;> ring
  have hsum : ∑ k ∈ Finset.range 204,
      (if c.q ≤ k ∧ k ≤ c.q + c.n then (if c.neg then -1 else 1) * (c.sh (k - c.q) : ℤ) else 0) *
        2 ^ (32 * k) = c.value := by
    rw [c.hval, Finset.mul_sum]
    -- reindex the right side to k = q + i, dropping zero digits beyond 203
    have hR : ∑ i ∈ Finset.range (c.n + 1), (if c.neg then -1 else 1) *
        ((c.sh i : ℤ) * 2 ^ (32 * (c.q + i))) =
        ∑ i ∈ Finset.range (c.n + 1), (if c.q + i < 204 then (if c.neg then -1 else 1) *
          ((c.sh i : ℤ) * 2 ^ (32 * (c.q + i))) else 0) :=
      Finset.sum_congr rfl fun i hi => by
        by_cases h : c.q + i < 204
        · rw [ite_t h]
        · rw [ite_f h]
          have : c.sh i = 0 := by
            by_contra hne; have := c.idx i (by have := Finset.mem_range.mp hi; omega) hne; omega
          simp [this]
    rw [hR]
    simp only [ite_mul, zero_mul]
    rw [← Finset.sum_filter, ← Finset.sum_filter]
    apply Finset.sum_nbij' (fun k => k - c.q) (fun i => c.q + i)
    · intro k hk; simp only [Finset.mem_filter, Finset.mem_range] at hk ⊢; omega
    · intro i hi; simp only [Finset.mem_filter, Finset.mem_range] at hi ⊢; omega
    · intro k hk; simp only [Finset.mem_filter, Finset.mem_range] at hk; omega
    · intro i _; omega
    · intro k hk
      simp only [Finset.mem_filter, Finset.mem_range] at hk
      rw [show c.q + (k - c.q) = k by omega]; ring
  linarith

theorem addD_digit (d : ℕ → ℤ) (c : Contrib) (k : ℕ) :
    |addD d c k - d k| < 4294967296 ∧ (addD d c k ≠ d k → k ≤ 196 ∧ c.q ≤ k ∧ k ≤ c.q + c.n ∧
      c.sh (k - c.q) ≠ 0) := by
  by_cases h : c.q ≤ k ∧ k ≤ c.q + c.n
  · have e : addD d c k - d k = (if c.neg then -1 else 1) * (c.sh (k - c.q) : ℤ) := by
      simp only [addD, ite_t h]; ring
    have h1 : (c.sh (k - c.q) : ℤ) < 4294967296 := by exact_mod_cast c.sh_lt _
    have h0 : (0 : ℤ) ≤ c.sh (k - c.q) := Int.natCast_nonneg _
    refine ⟨?_, fun hne => ?_⟩
    · rw [e, abs_mul]
      have : |(if c.neg then (-1 : ℤ) else 1)| = 1 := by split_ifs <;> simp
      rw [this, one_mul, abs_of_nonneg h0]; exact h1
    · have hs : c.sh (k - c.q) ≠ 0 := by
        intro h0'; apply hne; rw [← sub_eq_zero, e, h0']; simp
      exact ⟨by have := c.idx (k - c.q) (by omega) hs; omega, h.1, h.2, hs⟩
  · have e : addD d c k = d k := by simp only [addD, ite_f h]
    rw [e]; exact ⟨by simp, fun h' => absurd rfl h'⟩

/-! ## 11b. The accumulator object (`ES.h:66-93`, `ES.cpp:145-247`) -/

/-- The object's state: digits, `lo_`/`hi_` (meaningful when `touched`, i.e. `hi_ ≥ 0`), and
`pending_`. -/
structure St where
  d : ℕ → ℤ
  touched : Bool
  lo : ℕ
  hi : ℕ
  pending : ℕ

/-- `clear()` (`ES.cpp:145-153`). -/
def St.clear : St := ⟨fun _ => 0, false, 204, 0, 0⟩

/-- `normalize()` (`ES.cpp:210-231`). -/
def St.normalize (st : St) : St :=
  if st.touched then
    let r := normalizeD st.d st.lo st.hi
    ⟨r.1, true, st.lo, r.2, 0⟩
  else { st with pending := 0 }

/-- The touched range after placing `c`: lowest and highest index with a nonzero `sh` (`ES.cpp:
202-203`). -/
def cIdx (c : Contrib) : Finset ℕ :=
  ((Finset.range (c.n + 1)).filter fun i => c.sh i ≠ 0).image (c.q + ·)

theorem cIdx_nonempty (c : Contrib) : (cIdx c).Nonempty := by
  obtain ⟨i, hi, hne⟩ := c.ne
  exact ⟨c.q + i, Finset.mem_image.mpr ⟨i, by simp [Finset.mem_filter, hne]; omega, rfl⟩⟩

/-- `add_product` for an exact nonzero product (`ES.cpp:195-207`): place, update `lo_`/`hi_`,
`++pending_`, and normalize at `2³⁰` (`kNormalizeEvery`, `ES.h:87`). -/
def St.add (st : St) (c : Contrib) : St :=
  let lo' := (cIdx c).min' (cIdx_nonempty c)
  let hi' := (cIdx c).max' (cIdx_nonempty c)
  let st1 : St := ⟨addD st.d c, true, if st.touched then min st.lo lo' else lo',
    if st.touched then max st.hi hi' else hi', st.pending + 1⟩
  if 1073741824 ≤ st1.pending then st1.normalize else st1

/-- `sign()` (`ES.cpp:233-247`) as an integer `−1/0/1`: normalize, then scan from `hi_` to `lo_`. -/
def St.sign (st : St) : ℤ :=
  let s := st.normalize
  if s.touched then scan s.d s.lo (s.hi - s.lo) else 0

/-- The invariant: value `acc`, at most `N ≤ 2²⁵⁴` products, digit bounds `2³²·(pending+1)` below
the top, the top digit `≤ 2⁶² + 1`, zeros outside `[lo, hi]`. -/
def Inv (st : St) (acc : ℤ) (N : ℕ) : Prop :=
  Vz st.d = acc ∧ |acc| ≤ N * 2 ^ 6304 ∧ N ≤ 2 ^ 254 ∧ st.pending < 1073741824 ∧
    (st.touched = false → ∀ k, st.d k = 0) ∧
    (st.touched = true → st.lo ≤ st.hi ∧ st.hi ≤ 203 ∧ (∀ k, (k < st.lo ∨ st.hi < k) → st.d k = 0) ∧
      (∀ k, k ≤ 202 → |st.d k| ≤ 4294967296 * (st.pending + 1)) ∧ |st.d 203| ≤ 4611686018427387905)

theorem inv_clear : Inv St.clear 0 0 := by
  refine ⟨by simp [St.clear, Vz], by simp only [abs_zero, Nat.cast_zero, zero_mul, le_refl],
    by norm_num, by simp [St.clear], fun _ k => rfl, fun h => by simp [St.clear] at h⟩

/-- The pre-normalization condition: as `Inv`, with the digit bound `B_d` instead of the pending
count. -/
def Pre (st : St) (acc : ℤ) (N : ℕ) : Prop :=
  Vz st.d = acc ∧ |acc| ≤ N * 2 ^ 6304 ∧ N ≤ 2 ^ 254 ∧
    (st.touched = false → ∀ k, st.d k = 0) ∧
    (st.touched = true → st.lo ≤ st.hi ∧ st.hi ≤ 203 ∧ (∀ k, (k < st.lo ∨ st.hi < k) → st.d k = 0) ∧
      (∀ k, k ≤ 202 → |st.d k| ≤ Bd) ∧ |st.d 203| ≤ 4611686018427387905)

theorem pre_of_inv {st : St} {acc : ℤ} {N : ℕ} (hI : Inv st acc N) : Pre st acc N := by
  obtain ⟨a, b, c, hp, e, f⟩ := hI
  refine ⟨a, b, c, e, fun h => ?_⟩
  obtain ⟨f1, f2, f3, f4, f5⟩ := f h
  refine ⟨f1, f2, f3, fun k hk => (f4 k hk).trans ?_, f5⟩
  have hp' : (st.pending : ℤ) + 1 ≤ 1073741824 := by have : st.pending + 1 ≤ 1073741824 := hp; exact_mod_cast this
  calc (4294967296 : ℤ) * (st.pending + 1) ≤ 4294967296 * 1073741824 :=
        mul_le_mul_of_nonneg_left hp' (by norm_num)
    _ ≤ Bd := by unfold Bd; norm_num

/-- `normalize()` re-establishes the invariant with `pending = 0`, in normal form. -/
theorem inv_normalize {st : St} {acc : ℤ} {N : ℕ} (hI : Pre st acc N) :
    Inv st.normalize acc N ∧ (st.normalize.touched = true →
      NF st.normalize.d st.normalize.lo st.normalize.hi ∧ st.normalize.lo ≤ st.normalize.hi ∧
        st.normalize.hi < 204) ∧ st.normalize.touched = st.touched := by
  obtain ⟨hV, hacc, hN, hz, ht⟩ := hI
  unfold St.normalize
  cases htc : st.touched
  · simp only [Bool.false_eq_true, ↓reduceIte]
    exact ⟨⟨hV, hacc, hN, by norm_num, fun _ => hz htc, fun h => by simp at h⟩,
      fun h => by simp at h, by simp⟩
  · simp only [↓reduceIte]
    obtain ⟨hlh, hhi, hzz, hb, htop⟩ := ht htc
    obtain ⟨n1, n2, n3, n4, n5⟩ := normalize_spec st.d st.lo st.hi hlh hhi hzz hb
      (htop.trans (by norm_num))
    set r := normalizeD st.d st.lo st.hi
    have hnf := n2
    obtain ⟨nz, nlow, ntop⟩ := n2
    refine ⟨⟨by rw [n1, hV], hacc, hN, by norm_num, fun h => by simp at h, fun _ =>
      ⟨n3, n4, nz, fun k hk => ?_, ?_⟩⟩, fun _ => ⟨hnf, n3, by omega⟩, by simp⟩
    · show |r.1 k| ≤ 4294967296 * (((0 : ℕ) : ℤ) + 1)
      norm_num
      rcases lt_or_ge k st.lo with h1 | h1
      · rw [nz k (Or.inl h1)]; norm_num
      rcases lt_or_ge k r.2 with h2 | h2
      · obtain ⟨a, b⟩ := nlow k h1 h2; rw [abs_of_nonneg a]; omega
      rcases eq_or_lt_of_le h2 with h3 | h3
      · subst h3; obtain ⟨a, b⟩ := ntop (by omega); rw [abs_le]; constructor <;> omega
      · rw [nz k (Or.inr h3)]; norm_num
    · show |r.1 203| ≤ 4611686018427387905
      by_cases h203 : r.2 = 203
      · have hnf' : NF r.1 st.lo 203 := h203 ▸ hnf
        exact top_digit_safe r.1 st.lo hnf' (by rw [n1, hV]; exact hacc) hN
      · rw [nz 203 (Or.inr (by omega))]; norm_num

set_option exponentiation.threshold 7000 in
/-- `add_product` preserves the invariant and adds the product's value (`acc + value`, one more
product), provided the total count stays `≤ 2²⁵⁴`. -/
theorem inv_add {st : St} {acc : ℤ} {N : ℕ} (hI : Inv st acc N) (c : Contrib)
    (hN : N + 1 ≤ 2 ^ 254) : Inv (st.add c) (acc + c.value) (N + 1) := by
  obtain ⟨hV, hacc, -, hpend, hz, ht⟩ := hI
  set lo' := (cIdx c).min' (cIdx_nonempty c)
  set hi' := (cIdx c).max' (cIdx_nonempty c)
  have hlohi : lo' ≤ hi' := Finset.min'_le_max' _ (cIdx_nonempty c)
  have hhi' : hi' ≤ 196 := by
    obtain ⟨i, hi, hieq⟩ := Finset.mem_image.mp (Finset.max'_mem (cIdx c) (cIdx_nonempty c))
    simp only [Finset.mem_filter, Finset.mem_range] at hi
    have e : hi' = c.q + i := hieq.symm
    rw [e]
    exact c.idx i (by omega) hi.2
  have hmem : ∀ k, addD st.d c k ≠ st.d k → lo' ≤ k ∧ k ≤ hi' := by
    intro k hk
    obtain ⟨-, h1, h2, h4⟩ := (addD_digit st.d c k).2 hk
    have hk' : k ∈ cIdx c := Finset.mem_image.mpr ⟨k - c.q, by
      simp only [Finset.mem_filter, Finset.mem_range]; exact ⟨by omega, h4⟩, by omega⟩
    exact ⟨Finset.min'_le _ _ hk', Finset.le_max' _ _ hk'⟩
  set st1 : St := ⟨addD st.d c, true, if st.touched then min st.lo lo' else lo',
    if st.touched then max st.hi hi' else hi', st.pending + 1⟩
  have hacc' : |acc + c.value| ≤ ((N + 1 : ℕ) : ℤ) * 2 ^ 6304 := by
    push_cast
    have := c.hbound
    calc |acc + c.value| ≤ |acc| + |c.value| := abs_add_le _ _
      _ ≤ N * 2 ^ 6304 + 2 ^ 6304 := by linarith
      _ = (N + 1) * 2 ^ 6304 := by ring
  have hI1 : Vz st1.d = acc + c.value ∧ st1.touched = true ∧ st1.lo ≤ st1.hi ∧ st1.hi ≤ 203 ∧
      (∀ k, (k < st1.lo ∨ st1.hi < k) → st1.d k = 0) ∧
      (∀ k, k ≤ 202 → |st1.d k| ≤ 4294967296 * (st1.pending + 1)) ∧
      |st1.d 203| ≤ 4611686018427387905 := by
    refine ⟨by simp only [st1]; rw [addD_val, hV], rfl, ?_, ?_, fun k hk => ?_, fun k hk => ?_, ?_⟩
    · cases htc : st.touched
      · simp [st1, htc, hlohi]
      · obtain ⟨hlh, -⟩ := ht htc; simp [st1, htc]; omega
    · cases htc : st.touched
      · simp [st1, htc]; omega
      · obtain ⟨-, hhi, -⟩ := ht htc; simp [st1, htc]; omega
    · by_contra hne
      have hne' : addD st.d c k ≠ 0 := hne
      by_cases hch : addD st.d c k = st.d k
      · cases htc : st.touched
        · exact hne' (by rw [hch]; exact hz htc k)
        · obtain ⟨-, -, hzz, -⟩ := ht htc
          simp only [st1, htc, ↓reduceIte] at hk
          exact hne' (by rw [hch]; exact hzz k (by omega))
      · have := hmem k hch
        cases htc : st.touched <;> simp only [st1, htc, ↓reduceIte, Bool.false_eq_true] at hk <;>
          omega
    · have h1 := (addD_digit st.d c k).1
      have h0 : |st.d k| ≤ 4294967296 * (st.pending + 1) := by
        cases htc : st.touched
        · rw [hz htc k, abs_zero]; positivity
        · exact (ht htc).2.2.2.1 k hk
      simp only [st1]
      have : |addD st.d c k| ≤ |st.d k| + |addD st.d c k - st.d k| := by
        have := abs_add_le (st.d k) (addD st.d c k - st.d k); simpa using this
      push_cast; linarith
    · have h203 : addD st.d c 203 = st.d 203 := by
        by_contra h; have := (addD_digit st.d c 203).2 h; omega
      simp only [st1, h203]
      cases htc : st.touched
      · rw [hz htc 203]; norm_num
      · exact (ht htc).2.2.2.2
  obtain ⟨a1, a2, a3, a4, a5, a6, a7⟩ := hI1
  have hpre : Pre st1 (acc + c.value) (N + 1) := by
    refine ⟨a1, hacc', hN, (fun h => by rw [a2] at h; cases h), fun _ =>
      ⟨a3, a4, a5, fun k hk => (a6 k hk).trans ?_, a7⟩⟩
    have hp1 : st1.pending ≤ 1073741824 := by simp only [st1]; omega
    have hp' : ((st1.pending : ℕ) : ℤ) + 1 ≤ 1073741825 := by
      have : st1.pending + 1 ≤ 1073741825 := by omega
      exact_mod_cast this
    calc (4294967296 : ℤ) * (st1.pending + 1) ≤ 4294967296 * 1073741825 :=
          mul_le_mul_of_nonneg_left hp' (by norm_num)
      _ = Bd := by unfold Bd; norm_num
  have hadd : st.add c = if 1073741824 ≤ st1.pending then st1.normalize else st1 := rfl
  rw [hadd]
  split_ifs with hge
  · exact (inv_normalize hpre).1
  · exact ⟨a1, hacc', hN, by omega, (fun h => by rw [a2] at h; cases h),
      fun _ => ⟨a3, a4, a5, a6, a7⟩⟩

/-- **11b (v), `sign()` returns the exact sign** of the accumulated value. -/
theorem sign_exact {st : St} {acc : ℤ} {N : ℕ} (hI : Inv st acc N) : st.sign = Int.sign acc := by
  obtain ⟨h1, h2, h3⟩ := inv_normalize (pre_of_inv hI)
  have hV : Vz st.normalize.d = acc := h1.1
  unfold St.sign
  simp only
  cases ht : st.normalize.touched
  · have := h1.2.2.2.2.1 ht
    simp only [Bool.false_eq_true, ↓reduceIte]
    rw [← hV]; simp [Vz, this]
  · simp only [↓reduceIte]
    obtain ⟨hnf, hlh, hhi⟩ := h2 ht
    rw [scan_sign _ _ _ hlh hhi hnf, hV]

/-- **11b, the accumulator over a run**: from `clear()`, after `add_product` of the placed products
`cs` (at most `2²⁵⁴` of them), `sign()` returns the sign of the exact sum of their values. -/
theorem run_sign (cs : List Contrib) (hN : cs.length ≤ 2 ^ 254) :
    (cs.foldl St.add St.clear).sign = Int.sign (cs.map Contrib.value).sum := by
  have key : ∀ (cs : List Contrib) (st : St) (acc : ℤ) (N : ℕ), Inv st acc N →
      N + cs.length ≤ 2 ^ 254 →
      Inv (cs.foldl St.add st) (acc + (cs.map Contrib.value).sum) (N + cs.length) := by
    intro cs
    induction cs with
    | nil => intro st acc N h _; simpa using h
    | cons c cs ih =>
      intro st acc N h hN'
      simp only [List.length_cons] at hN'
      simp only [List.foldl_cons, List.map_cons, List.sum_cons, List.length_cons]
      have := ih (st.add c) (acc + c.value) (N + 1) (inv_add h c (by omega)) (by omega)
      rw [show acc + (c.value + (cs.map Contrib.value).sum) =
        acc + c.value + (cs.map Contrib.value).sum by ring,
        show N + (cs.length + 1) = N + 1 + cs.length by ring]
      exact this
  have := key cs St.clear 0 0 inv_clear (by omega)
  rw [sign_exact this, zero_add]

/-! ## 11b. From words to placed products (`ES.cpp:155-208`) -/

theorem prod_lt_of_ne : ∀ ms : List ℕ, ms ≠ [] → (∀ m ∈ ms, m < 2 ^ 53) →
    ms.prod < 2 ^ (53 * ms.length)
  | [], h, _ => absurd rfl h
  | [m], _, hm => by simpa using hm m (by simp)
  | m :: m' :: ms, _, hm => by
    have ih := prod_lt_of_ne (m' :: ms) (by simp) (fun x hx => hm x (by simp_all))
    simp only [List.prod_cons, List.length_cons] at ih ⊢
    calc m * (m' * ms.prod) < 2 ^ 53 * 2 ^ (53 * (ms.length + 1)) :=
          Nat.mul_lt_mul'' (hm m (by simp)) ih
      _ = 2 ^ (53 * (ms.length + 1 + 1)) := by rw [← pow_add]; ring_nf

theorem prod_pos : ∀ ms : List ℕ, (∀ m ∈ ms, 0 < m) → 0 < ms.prod
  | [], _ => by simp
  | m :: ms, h => by
    simp only [List.prod_cons]
    exact Nat.mul_pos (h m (by simp)) (prod_pos ms (fun x hx => h x (by simp [hx])))

/-- The decoded factors of one exact nonzero product. -/
def GoodFactors (ds : List Dec) : Prop :=
  1 ≤ ds.length ∧ ds.length ≤ 3 ∧ ∀ d ∈ ds, 0 < d.m ∧ d.m < 2 ^ 53 ∧ -1074 ≤ d.e ∧ d.e ≤ 971

/-- The sign `neg = negate != d.neg != …` (`ES.cpp:166, 178`). -/
def negOfList (neg0 : Bool) (ds : List Dec) : Bool := ds.foldl (fun b d => b != d.neg) neg0

/-- `e = Σ e_j` (`ES.cpp:165, 179`). -/
def expOf (ds : List Dec) : ℤ := (ds.map Dec.e).sum

theorem expOf_bounds (ds : List Dec) (h : GoodFactors ds) :
    -3222 ≤ expOf ds ∧ expOf ds ≤ 2913 := by
  obtain ⟨h1, h3, hd⟩ := h
  have key : ∀ ds : List Dec, (∀ d ∈ ds, -1074 ≤ d.e ∧ d.e ≤ 971) →
      -1074 * (ds.length : ℤ) ≤ expOf ds ∧ expOf ds ≤ 971 * ds.length := by
    intro ds hds
    induction ds with
    | nil => simp [expOf]
    | cons d ds ih =>
      have := ih (fun x hx => hds x (by simp [hx]))
      have hd' := hds d (by simp)
      simp only [expOf, List.map_cons, List.sum_cons, List.length_cons] at this ⊢
      push_cast; constructor <;> linarith [this.1, this.2, hd'.1, hd'.2]
  have := key ds (fun d hd' => ⟨(hd d hd').2.2.1, (hd d hd').2.2.2⟩)
  have hl : (ds.length : ℤ) ≤ 3 := by exact_mod_cast h3
  have hl1 : (1 : ℤ) ≤ ds.length := by exact_mod_cast h1
  constructor <;> nlinarith [this.1, this.2]

/-- The placed product of good factors (`ES.cpp:163-204`). -/
noncomputable def mkContrib (neg0 : Bool) (ds : List Dec) (h : GoodFactors ds) : Contrib :=
  let ms := ds.map Dec.m
  let pn := prodDigits ms
  let s := (expOf ds + 3232).toNat
  have hms : ms.length ≤ 3 := by simpa [ms] using h.2.1
  have hm53 : ∀ m ∈ ms, m < 2 ^ 53 := by
    intro m hm; obtain ⟨d, hd, rfl⟩ := List.mem_map.mp hm; exact (h.2.2 d hd).2.1
  have hspec := prodDigits_spec ms hms hm53
  have hP : ms.prod < 2 ^ 159 := by
    have := prod_lt_of_ne ms (by simp [ms]; have := h.1; intro h0; simp [h0] at this) hm53
    exact lt_of_lt_of_le this (Nat.pow_le_pow_right (by norm_num) (by omega))
  have he := expOf_bounds ds h
  have hr : s % 32 < 32 := Nat.mod_lt _ (by norm_num)
  have hsh := shift_spec pn.1 hspec.1 hr pn.2 hspec.2.1
  { neg := negOfList neg0 ds
    sh := sh pn.1 (s % 32)
    q := s / 32
    n := pn.2
    sh_lt := sh_lt pn.1 hspec.1 hr
    idx := fun i hi hne =>
      (place_index_le hP he.1 he.2 pn.1 hspec.1 pn.2 hspec.2.1 hspec.2.2.2.1 i hi hne).2
    ne := by
      by_contra hno
      push Not at hno
      have h0 : val (pn.2 + 1) (sh pn.1 (s % 32)) = 0 :=
        Finset.sum_eq_zero fun i hi => by rw [hno i (by have := Finset.mem_range.mp hi; omega),
          zero_mul]
      rw [hsh, hspec.2.2.2.1] at h0
      have : 0 < ms.prod := prod_pos ms (by
        intro m hm; obtain ⟨d, hd, rfl⟩ := List.mem_map.mp hm; exact (h.2.2 d hd).1)
      have : 0 < ms.prod * 2 ^ (s % 32) := Nat.mul_pos this (by positivity)
      omega
    value := (if negOfList neg0 ds then -1 else 1) * ((ms.prod : ℤ) * 2 ^ s)
    hval := by
      congr 1
      have : ((val (pn.2 + 1) (sh pn.1 (s % 32)) : ℕ) : ℤ) * 2 ^ (32 * (s / 32)) =
          (ms.prod : ℤ) * 2 ^ s := by
        rw [hsh, hspec.2.2.2.1]; push_cast
        rw [mul_assoc, ← pow_add, Nat.mod_add_div s 32]
      rw [← this, val]; push_cast
      rw [Finset.sum_mul]
      exact Finset.sum_congr rfl fun i _ => by rw [mul_assoc, ← pow_add]; ring_nf
    hbound := by
      have hs : s ≤ 6145 := by have := he.2; omega
      rw [abs_mul]
      have : |(if negOfList neg0 ds then (-1 : ℤ) else 1)| = 1 := by split_ifs <;> simp
      rw [this, one_mul, abs_of_nonneg (by positivity)]
      have h1 : (ms.prod : ℤ) < 2 ^ 159 := by exact_mod_cast hP
      have h2 : (2 : ℤ) ^ s ≤ 2 ^ 6145 := pow_le_pow_right₀ (by norm_num) hs
      calc (ms.prod : ℤ) * 2 ^ s < 2 ^ 159 * 2 ^ s := by
            exact mul_lt_mul_of_pos_right h1 (by positivity)
        _ ≤ 2 ^ 159 * 2 ^ 6145 := by gcongr
        _ = 2 ^ 6304 := by rw [← pow_add] }

/-- The real value of a product of decoded factors, negated if `neg0`. -/
noncomputable def realProd (neg0 : Bool) (ds : List Dec) : ℝ :=
  (if neg0 then -1 else 1) * (ds.map Dec.val).prod

/-- `±1` from a sign bit. -/
def bs (b : Bool) : ℝ := bif b then -1 else 1

theorem negOfList_sign (neg0 : Bool) (ds : List Dec) :
    bs (negOfList neg0 ds) = bs neg0 * (ds.map fun d => bs d.neg).prod := by
  induction ds generalizing neg0 with
  | nil => simp [negOfList]
  | cons d ds ih =>
    have e : negOfList neg0 (d :: ds) = negOfList (neg0 != d.neg) ds := rfl
    rw [e, ih, List.map_cons, List.prod_cons]
    cases neg0 <;> cases d.neg <;> simp [bs]

theorem cast_sgn (b : Bool) : (((if b then -1 else 1 : ℤ)) : ℝ) = bs b := by
  cases b <;> simp [bs]

set_option exponentiation.threshold 4000 in
/-- **Exactness of one product**: the placed value is the real product scaled by `2³²³²`. -/
theorem mkContrib_value (neg0 : Bool) (ds : List Dec) (h : GoodFactors ds) :
    ((mkContrib neg0 ds h).value : ℝ) = realProd neg0 ds * 2 ^ (3232 : ℕ) := by
  have he := expOf_bounds ds h
  have hs : (((expOf ds + 3232).toNat : ℕ) : ℤ) = expOf ds + 3232 := Int.toNat_of_nonneg (by omega)
  have hv : (ds.map Dec.val).prod = (ds.map fun d => bs d.neg).prod *
      ((ds.map Dec.m).prod : ℝ) * (2 : ℝ) ^ expOf ds := by
    clear h he hs
    induction ds with
    | nil => simp [expOf]
    | cons d ds ih =>
      simp only [List.map_cons, List.prod_cons, expOf, List.sum_cons] at ih ⊢
      rw [ih, zpow_add₀ (by norm_num : (2 : ℝ) ≠ 0)]
      simp only [Dec.val, Nat.cast_mul]
      have : (if d.neg = true then (-1 : ℝ) else 1) = bs d.neg := by cases d.neg <;> simp [bs]
      rw [this]; ring
  have h2 : (2 : ℝ) ^ ((expOf ds + 3232).toNat) = (2 : ℝ) ^ expOf ds * 2 ^ (3232 : ℕ) := by
    rw [← zpow_natCast, hs, zpow_add₀ (by norm_num : (2 : ℝ) ≠ 0)]; norm_num
  have hval : (mkContrib neg0 ds h).value = (if negOfList neg0 ds then -1 else 1) *
      (((ds.map Dec.m).prod : ℤ) * 2 ^ ((expOf ds + 3232).toNat)) := rfl
  rw [hval, Int.cast_mul, cast_sgn, Int.cast_mul, Int.cast_pow, Int.cast_natCast, Int.cast_ofNat,
    negOfList_sign, h2, realProd]
  have : (if neg0 = true then (-1 : ℝ) else 1) = bs neg0 := by cases neg0 <;> simp [bs]
  rw [this, hv]; ring

/-- Decode every factor (`ES.cpp:168-173`); `none` if any is non-finite. -/
def decodeAll : List ℕ → Option (List Dec)
  | [] => some []
  | w :: ws => match decode w, decodeAll ws with
    | some d, some ds => some (d :: ds)
    | _, _ => none

theorem decodeAll_some : ∀ ws : List ℕ, (∀ w ∈ ws, biasedOf w ≠ 0x7FF) →
    ∃ ds, decodeAll ws = some ds ∧ ds.length = ws.length ∧ ∀ d ∈ ds, ∃ w, decode w = some d
  | [], _ => ⟨[], rfl, rfl, by simp⟩
  | w :: ws, h => by
    obtain ⟨ds, h1, h2, h3⟩ := decodeAll_some ws (fun x hx => h x (by simp [hx]))
    obtain ⟨d, hd⟩ : ∃ d, decode w = some d := by
      cases hdw : decode w with
      | none => exact absurd ((decode_none_iff w).mp hdw) (h w (by simp))
      | some d => exact ⟨d, rfl⟩
    refine ⟨d :: ds, by simp [decodeAll, hd, h1], by simp [h2], ?_⟩
    intro x hx
    rcases List.mem_cons.mp hx with rfl | hx
    · exact ⟨w, hd⟩
    · exact h3 x hx

open Classical in
/-- `add_product(factors, negate)` on 64-bit words (`ES.cpp:155-208`): `none` = refused (a
non-finite factor, or a factor count outside `1..3`); `some none` = an exact zero product (a zero
factor; nothing added, `ES.cpp:174-184`); `some (some c)` = the placed product `c`. -/
noncomputable def place (neg0 : Bool) (ws : List ℕ) : Option (Option Contrib) :=
  if ws.length = 0 ∨ 3 < ws.length then none
  else match decodeAll ws with
    | none => none
    | some ds =>
      if ∃ d ∈ ds, d.m = 0 then some none
      else if hg : GoodFactors ds then some (some (mkContrib neg0 ds hg)) else none

/-- The real value of one call (`0` if a factor does not decode). -/
noncomputable def callVal (c : Bool × List ℕ) : ℝ :=
  match decodeAll c.2 with
  | some ds => realProd c.1 ds
  | none => 0

/-- The calls from `clear()` (`none` once refused: refusal is sticky, `ES.cpp:156-158`). -/
noncomputable def runCalls : List (Bool × List ℕ) → St → Option St
  | [], st => some st
  | c :: cs, st => match place c.1 c.2 with
    | none => none
    | some none => runCalls cs st
    | some (some k) => runCalls cs (st.add k)

/-- The sign of a real number as `−1/0/1`. -/
noncomputable def realSign (x : ℝ) : ℤ := if 0 < x then 1 else if x < 0 then -1 else 0

/-- A valid call: `1..3` finite factors. -/
def ValidCall (c : Bool × List ℕ) : Prop :=
  1 ≤ c.2.length ∧ c.2.length ≤ 3 ∧ ∀ w ∈ c.2, biasedOf w ≠ 0x7FF

theorem place_valid (c : Bool × List ℕ) (hc : ValidCall c) :
    (place c.1 c.2 = some none ∧ callVal c = 0) ∨
      ∃ k, place c.1 c.2 = some (some k) ∧ (k.value : ℝ) = callVal c * 2 ^ (3232 : ℕ) := by
  obtain ⟨h1, h3, hf⟩ := hc
  obtain ⟨ds, hds, hlen, hdec⟩ := decodeAll_some c.2 hf
  have hnot : ¬ (c.2.length = 0 ∨ 3 < c.2.length) := by omega
  by_cases hz : ∃ d ∈ ds, d.m = 0
  · left
    refine ⟨by simp only [place, hnot, hds, hz, ↓reduceIte], ?_⟩
    obtain ⟨d, hd, hm⟩ := hz
    simp only [callVal, hds, realProd]
    have : d.val = 0 := by simp [Dec.val, hm]
    rw [List.prod_eq_zero (List.mem_map.mpr ⟨d, hd, this⟩), mul_zero]
  · right
    have hg : GoodFactors ds := by
      refine ⟨by omega, by omega, fun d hd => ?_⟩
      obtain ⟨w, hw⟩ := hdec d hd
      have := decode_bounds hw
      push Not at hz
      exact ⟨Nat.pos_of_ne_zero (hz d hd), this⟩
    refine ⟨mkContrib c.1 ds hg, by simp only [place, hnot, hds, hz, hg, ↓reduceIte, dite_true], ?_⟩
    rw [mkContrib_value]
    simp [callVal, hds]

theorem realSign_cast_mul (z : ℤ) {t : ℝ} (ht : 0 < t) : realSign (z / t) = Int.sign z := by
  unfold realSign
  rcases lt_trichotomy z 0 with h | h | h
  · have : (z : ℝ) / t < 0 := div_neg_of_neg_of_pos (by exact_mod_cast h) ht
    rw [Int.sign_eq_neg_one_of_neg h, ite_f (by linarith), ite_t this]
  · subst h; simp
  · have : 0 < (z : ℝ) / t := div_pos (by exact_mod_cast h) ht
    rw [Int.sign_eq_one_of_pos h, ite_t this]

set_option exponentiation.threshold 4000 in
set_option linter.constructorNameAsVariable false in
/-- **11b, the accumulator is exact on words**: for at most `2²⁵⁴` valid calls (each `1..3` finite
factors), `clear()`, the `add_product` calls and `sign()` return the exact sign of the real sum of
the products. -/
theorem accSign_exact (calls : List (Bool × List ℕ)) (hlen : calls.length ≤ 2 ^ 254)
    (hv : ∀ c ∈ calls, ValidCall c) :
    ∃ st, runCalls calls St.clear = some st ∧ st.sign = realSign (calls.map callVal).sum := by
  have key : ∀ (calls : List (Bool × List ℕ)) (st : St) (acc : ℤ) (N : ℕ), Inv st acc N →
      N + calls.length ≤ 2 ^ 254 → (∀ c ∈ calls, ValidCall c) →
      ∃ st' acc' N', runCalls calls st = some st' ∧ Inv st' acc' N' ∧
        (acc' : ℝ) = acc + (calls.map callVal).sum * 2 ^ (3232 : ℕ) := by
    intro calls
    induction calls with
    | nil => intro st acc N h _ _; exact ⟨st, acc, N, rfl, h, by simp⟩
    | cons c cs ih =>
      intro st acc N h hN hv'
      simp only [List.length_cons] at hN
      rcases place_valid c (hv' c (by simp)) with ⟨hp, h0⟩ | ⟨k, hp, hk⟩
      · obtain ⟨st', acc', N', h1, h2, h3⟩ := ih st acc N h (by omega)
          (fun x hx => hv' x (by simp [hx]))
        refine ⟨st', acc', N', by simp only [runCalls, hp]; exact h1, h2, ?_⟩
        rw [h3]; simp [h0]
      · obtain ⟨st', acc', N', h1, h2, h3⟩ := ih (st.add k) (acc + k.value) (N + 1)
          (inv_add h k (by omega)) (by omega) (fun x hx => hv' x (by simp [hx]))
        refine ⟨st', acc', N', by simp only [runCalls, hp]; exact h1, h2, ?_⟩
        rw [h3]; push_cast; rw [hk]; simp only [List.map_cons, List.sum_cons]; ring
  obtain ⟨st', acc', N', h1, h2, h3⟩ := key calls St.clear 0 0 inv_clear (by omega) hv
  refine ⟨st', h1, ?_⟩
  rw [sign_exact h2]
  have ht : (0 : ℝ) < 2 ^ (3232 : ℕ) := by positivity
  generalize (2 : ℝ) ^ (3232 : ℕ) = T at h3 ht
  have : (calls.map callVal).sum = (acc' : ℝ) / T := by
    rw [h3, Int.cast_zero, zero_add, mul_div_assoc, div_self ht.ne', mul_one]
  rw [this, realSign_cast_mul _ ht]

end ExactAcc

end QpKernelProofs
