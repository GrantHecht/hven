import QpKernelProofs.PhaseOneArith

/-!
# TwoSum is exact: rounding to nearest on the 53-bit binary grid with gradual underflow

The exact decision of `l − u ≤ t` reads a rounded difference `g` and its rounding error `e`, computed
by Knuth's six-operation TwoSum. `FPModel.twosum_exact_decision` takes `g + e = l − u` as a
hypothesis. Here it is a conclusion.

**The model.** `IsDyad x`: `x = m·2^e` with integers `|m| < 2⁵³` and `e ≥ −1074`: the finite doubles
with the upper limit on the exponent removed. `IsNearest fl`: `fl x` is such a number and no such
number is nearer to `x`. Nothing else is assumed of `fl`: ties may be broken in any way, differently
at different points, and no symmetry `fl (−x) = −fl x` is used.

**The abstract model is too weak.** `twosum_not_from_FPModel` gives an `FPModel` (every field holds)
in which TwoSum on two representable numbers is NOT exact. So exactness needs the grid, not only the
error bounds. `FPModel.twosum_decision` states the bridge: an `FPModel` whose representable numbers
are the grid and whose `fl` is nearest has the exact decision.

**Not modelled.** Overflow: the statements describe an execution in which none of the six operations
overflows. Flush-to-zero and denormals-are-zero: exactness is false under either. The six operations
must be performed as written: no reassociation, no contraction, no extended precision.
-/

namespace QpKernelProofs

/-! ### The integer core

In units of `2⁻¹⁰⁷⁴` every number of the grid is an integer `m·2^k`, `k ≥ 0`, `|m| < 2^p`. Sums and
differences of grid numbers are integers, so the whole argument is about integers. -/

namespace TwoSumInt

/-- `x = m·2^k` with `|m| < 2^p`. -/
def Rep (p : ℕ) (x : ℤ) : Prop := ∃ (m : ℤ) (k : ℕ), |m| < 2 ^ p ∧ x = m * 2 ^ k

/-- `y` is a nearest representable integer to `x`. -/
def Near (p : ℕ) (x y : ℤ) : Prop := Rep p y ∧ ∀ z, Rep p z → |y - x| ≤ |z - x|

variable {p : ℕ}

theorem Rep.neg {x : ℤ} (h : Rep p x) : Rep p (-x) := by
  obtain ⟨m, k, hm, rfl⟩ := h
  exact ⟨-m, k, by rwa [abs_neg], by ring⟩

theorem rep_zero : Rep p 0 := ⟨0, 0, by simp, by simp⟩

theorem Near.eq_of_rep {x y : ℤ} (h : Near p x y) (hx : Rep p x) : y = x := by
  have := h.2 x hx
  simp only [sub_self, abs_zero, abs_nonpos_iff] at this
  linarith

/-- A multiple of `2^k` of size at most `2^p·2^k` is representable. -/
theorem rep_of_dvd (hp : 1 ≤ p) {x : ℤ} {k : ℕ} (hd : (2 : ℤ) ^ k ∣ x) (hx : |x| ≤ 2 ^ p * 2 ^ k) :
    Rep p x := by
  obtain ⟨c, rfl⟩ := hd
  have hk : (0 : ℤ) < 2 ^ k := by positivity
  rw [abs_mul, abs_of_pos hk, mul_comm] at hx
  have hc : |c| ≤ 2 ^ p := le_of_mul_le_mul_right hx hk
  rcases hc.lt_or_eq with h | h
  · exact ⟨c, k, h, by ring⟩
  · obtain ⟨q, rfl⟩ : ∃ q, p = q + 1 := ⟨p - 1, by omega⟩
    have hlt : |(2 : ℤ) ^ q| < 2 ^ (q + 1) := by
      rw [abs_of_pos (by positivity), pow_succ]
      have : (0 : ℤ) < 2 ^ q := by positivity
      omega
    rcases abs_eq (by positivity) |>.mp h with h | h
    · exact ⟨2 ^ q, k + 1, hlt, by rw [h]; ring⟩
    · exact ⟨-2 ^ q, k + 1, by rwa [abs_neg], by rw [h]; ring⟩

/-- If a multiple `x` of `2^k` is NOT representable, then `|x| > 2^p·2^k`, so a nearest value `m·2^j`
to it has `j > k`. -/
theorem exp_lt_of_not_rep (hp : 1 ≤ p) {x m : ℤ} {k j : ℕ} (hd : (2 : ℤ) ^ k ∣ x) (hx : ¬ Rep p x)
    (hm : |m| < 2 ^ p) (hy : Near p x (m * 2 ^ j)) : k < j := by
  have hbig : (2 : ℤ) ^ p * 2 ^ k < |x| := by
    by_contra h
    exact hx (rep_of_dvd hp hd (not_lt.mp h))
  have hB : Rep p (2 ^ p * 2 ^ k) := rep_of_dvd hp (Dvd.intro_left _ rfl) (by
    rw [abs_of_pos (by positivity)])
  have hyb : (2 : ℤ) ^ p * 2 ^ k ≤ |m * 2 ^ j| := by
    rcases abs_cases x with ⟨h1, _⟩ | ⟨h1, _⟩
    · have h := hy.2 _ hB
      rw [abs_of_neg (by linarith : (2 : ℤ) ^ p * 2 ^ k - x < 0)] at h
      have := (abs_le.mp h).1
      exact (by linarith : (2 : ℤ) ^ p * 2 ^ k ≤ m * 2 ^ j).trans (le_abs_self _)
    · have h := hy.2 _ hB.neg
      rw [abs_of_pos (by linarith : (0 : ℤ) < -(2 ^ p * 2 ^ k) - x)] at h
      have := (abs_le.mp h).2
      exact (by linarith : (2 : ℤ) ^ p * 2 ^ k ≤ -(m * 2 ^ j)).trans (neg_le_abs _)
  by_contra hjk
  have h1 : (2 : ℤ) ^ j ≤ 2 ^ k := pow_le_pow_right₀ (by norm_num) (not_lt.mp hjk)
  rw [abs_mul, abs_of_pos (by positivity : (0 : ℤ) < 2 ^ j)] at hyb
  have h2 : |m| * 2 ^ j < 2 ^ p * 2 ^ j := mul_lt_mul_of_pos_right hm (by positivity)
  have h3 : (2 : ℤ) ^ p * 2 ^ j ≤ 2 ^ p * 2 ^ k := mul_le_mul_of_nonneg_left h1 (by positivity)
  linarith

/-- Hence that nearest value is a multiple of `2^(k+1)`. -/
theorem dvd_of_not_rep (hp : 1 ≤ p) {x y : ℤ} {k : ℕ} (hd : (2 : ℤ) ^ k ∣ x) (hx : ¬ Rep p x)
    (hy : Near p x y) : (2 : ℤ) ^ (k + 1) ∣ y := by
  have hy' := hy
  obtain ⟨m, j, hm, rfl⟩ := hy.1
  exact (pow_dvd_pow 2 (exp_lt_of_not_rep hp hd hx hm hy')).mul_left m

/-- **The rounding error of a sum is representable.** -/
theorem err_rep (hp : 1 ≤ p) {a b s : ℤ} (ha : Rep p a) (hb : Rep p b) (hs : Near p (a + b) s) :
    Rep p (a + b - s) := by
  by_cases hab : Rep p (a + b)
  · rw [hs.eq_of_rep hab, sub_self]; exact rep_zero
  · have ha' := ha
    have hb' := hb
    obtain ⟨ma, ka, hma, rfl⟩ := ha
    obtain ⟨mb, kb, hmb, rfl⟩ := hb
    have h1 : |ma * 2 ^ ka + mb * 2 ^ kb - s| ≤ |mb| * 2 ^ kb := by
      have := hs.2 _ ha'
      rw [abs_sub_comm] at this
      refine this.trans (le_of_eq ?_)
      rw [show ma * 2 ^ ka - (ma * 2 ^ ka + mb * 2 ^ kb) = -(mb * 2 ^ kb) by ring, abs_neg, abs_mul,
        abs_of_pos (by positivity : (0 : ℤ) < 2 ^ kb)]
    have h2 : |ma * 2 ^ ka + mb * 2 ^ kb - s| ≤ |ma| * 2 ^ ka := by
      have := hs.2 _ hb'
      rw [abs_sub_comm] at this
      refine this.trans (le_of_eq ?_)
      rw [show mb * 2 ^ kb - (ma * 2 ^ ka + mb * 2 ^ kb) = -(ma * 2 ^ ka) by ring, abs_neg, abs_mul,
        abs_of_pos (by positivity : (0 : ℤ) < 2 ^ ka)]
    rcases le_total ka kb with hk | hk
    · have hd : (2 : ℤ) ^ ka ∣ ma * 2 ^ ka + mb * 2 ^ kb :=
        dvd_add (Dvd.intro_left _ rfl) ((pow_dvd_pow 2 hk).mul_left mb)
      have hds := dvd_of_not_rep hp hd hab hs
      refine rep_of_dvd hp (dvd_sub hd ((pow_dvd_pow 2 (Nat.le_succ ka)).trans hds)) ?_
      exact h2.trans (mul_le_mul_of_nonneg_right hma.le (by positivity))
    · have hd : (2 : ℤ) ^ kb ∣ ma * 2 ^ ka + mb * 2 ^ kb :=
        dvd_add ((pow_dvd_pow 2 hk).mul_left ma) (Dvd.intro_left _ rfl)
      have hds := dvd_of_not_rep hp hd hab hs
      refine rep_of_dvd hp (dvd_sub hd ((pow_dvd_pow 2 (Nat.le_succ kb)).trans hds)) ?_
      exact h1.trans (mul_le_mul_of_nonneg_right hmb.le (by positivity))

/-- **The larger-exponent operand subtracts exactly**: if `a = m·2^ka` and `b = m'·2^kb` with
`kb ≤ ka`, then `s − a` is representable for `s` nearest to `a + b`. -/
theorem sub_rep (hp : 1 ≤ p) {ma mb s : ℤ} {ka kb : ℕ} (hma : |ma| < 2 ^ p) (hmb : |mb| < 2 ^ p)
    (hk : kb ≤ ka) (hs : Near p (ma * 2 ^ ka + mb * 2 ^ kb) s) : Rep p (s - ma * 2 ^ ka) := by
  have ha : Rep p (ma * 2 ^ ka) := ⟨ma, ka, hma, rfl⟩
  have hb : Rep p (mb * 2 ^ kb) := ⟨mb, kb, hmb, rfl⟩
  by_cases hab : Rep p (ma * 2 ^ ka + mb * 2 ^ kb)
  · rw [hs.eq_of_rep hab, add_sub_cancel_left]; exact hb
  have hg : (0 : ℤ) < 2 ^ kb := by positivity
  have hd : (2 : ℤ) ^ kb ∣ ma * 2 ^ ka + mb * 2 ^ kb :=
    dvd_add ((pow_dvd_pow 2 hk).mul_left ma) (Dvd.intro_left _ rfl)
  have hds := dvd_of_not_rep hp hd hab hs
  have hB : |mb * 2 ^ kb| ≤ (2 ^ p - 1) * 2 ^ kb := by
    rw [abs_mul, abs_of_pos hg]
    exact mul_le_mul_of_nonneg_right (by omega) hg.le
  -- the distance from `s` to the sum is at most `|b|`
  have ht : |s - (ma * 2 ^ ka + mb * 2 ^ kb)| ≤ |mb * 2 ^ kb| := by
    refine (hs.2 _ ha).trans (le_of_eq ?_)
    rw [show ma * 2 ^ ka - (ma * 2 ^ ka + mb * 2 ^ kb) = -(mb * 2 ^ kb) by ring, abs_neg]
  rcases hk.eq_or_lt with rfl | hlt
  · -- equal exponents: the sum is an odd multiple of `2^kb` below `2^(p+1)·2^kb`
    have hodd : ¬ (2 : ℤ) ∣ ma + mb := by
      rintro ⟨c, hc⟩
      refine hab (rep_of_dvd hp (k := kb + 1) ⟨c, ?_⟩ ?_)
      · rw [← add_mul, hc]; ring
      · rw [← add_mul, abs_mul, abs_of_pos hg, pow_succ]
        have := abs_add_le ma mb
        nlinarith
    have hnear : |s - (ma * 2 ^ kb + mb * 2 ^ kb)| ≤ 2 ^ kb := by
      -- one of the two even neighbours is representable
      obtain ⟨c, hc⟩ : ∃ c, ma + mb = 2 * c + 1 := by
        rcases Int.even_or_odd (ma + mb) with h | h
        · exact absurd h.two_dvd hodd
        · exact h
      have habs := abs_add_le ma mb
      have hc1 : |c| ≤ 2 ^ p := by
        rw [hc] at habs
        rw [abs_le]
        have := abs_le.mp (habs.trans (by linarith : |ma| + |mb| ≤ 2 * 2 ^ p))
        constructor <;> omega
      have hr : Rep p (c * 2 ^ (kb + 1)) :=
        rep_of_dvd hp (Dvd.intro_left _ rfl) (by
          rw [abs_mul, abs_of_pos (by positivity : (0 : ℤ) < 2 ^ (kb + 1))]
          exact mul_le_mul_of_nonneg_right hc1 (by positivity))
      refine (hs.2 _ hr).trans (le_of_eq ?_)
      rw [show c * 2 ^ (kb + 1) - (ma * 2 ^ kb + mb * 2 ^ kb) = -((ma + mb - 2 * c) * 2 ^ kb) by
        ring, abs_neg, hc, show (2 * c + 1 - 2 * c : ℤ) = 1 by ring, one_mul, abs_of_pos hg]
    refine rep_of_dvd hp (k := kb)
      (dvd_sub ((pow_dvd_pow 2 (Nat.le_succ kb)).trans hds) (Dvd.intro_left _ rfl)) ?_
    have := abs_add_le (s - (ma * 2 ^ kb + mb * 2 ^ kb)) (mb * 2 ^ kb)
    rw [show s - (ma * 2 ^ kb + mb * 2 ^ kb) + mb * 2 ^ kb = s - ma * 2 ^ kb by ring] at this
    linarith
  · refine rep_of_dvd hp (k := kb + 1) (dvd_sub hds ((pow_dvd_pow 2 hlt).mul_left ma)) ?_
    have := abs_add_le (s - (ma * 2 ^ ka + mb * 2 ^ kb)) (mb * 2 ^ kb)
    rw [show s - (ma * 2 ^ ka + mb * 2 ^ kb) + mb * 2 ^ kb = s - ma * 2 ^ ka by ring] at this
    rw [pow_succ]
    linarith

/-- **TwoSum on integers**: every operation rounded to a nearest representable value (any choice at
ties) gives `s + err = a + b`. -/
theorem twoSum (hp : 1 ≤ p) {a b s bb a1 da db err : ℤ} (ha : Rep p a) (hb : Rep p b)
    (hs : Near p (a + b) s) (hbb : Near p (s - a) bb) (ha1 : Near p (s - bb) a1)
    (hda : Near p (a - a1) da) (hdb : Near p (b - bb) db) (herr : Near p (da + db) err) :
    s + err = a + b := by
  have hE := err_rep hp ha hb hs
  -- once `da + db = a + b − s` the last operation is exact
  have key : da + db = a + b - s → s + err = a + b := fun h => by
    rw [h] at herr; rw [herr.eq_of_rep hE]; ring
  have ha' := ha
  have hb' := hb
  -- if `s − a` is representable everything is exact
  have easy : Rep p (s - a) → s + err = a + b := fun h => by
    have e1 : bb = s - a := hbb.eq_of_rep h
    have e2 : a1 = a := by
      have : s - bb = a := by rw [e1]; ring
      rw [this] at ha1; exact ha1.eq_of_rep ha'
    have e3 : da = 0 := by
      rw [e2, sub_self] at hda; exact hda.eq_of_rep rep_zero
    have e4 : b - bb = a + b - s := by rw [e1]; ring
    rw [e4] at hdb
    exact key (by rw [e3, hdb.eq_of_rep hE, zero_add])
  obtain ⟨ma, ka, hma, rfl⟩ := ha
  obtain ⟨mb, kb, hmb, rfl⟩ := hb
  rcases le_or_gt kb ka with hk | hk
  · exact easy (sub_rep hp hma hmb hk hs)
  by_cases hsa : Rep p (s - ma * 2 ^ ka)
  · exact easy hsa
  -- now `ka < kb` and neither the sum nor `s − a` is representable
  have hab : ¬ Rep p (ma * 2 ^ ka + mb * 2 ^ kb) := fun h => hsa (by
    rw [hs.eq_of_rep h, add_sub_cancel_left]; exact hb')
  have hdab : (2 : ℤ) ^ ka ∣ ma * 2 ^ ka + mb * 2 ^ kb :=
    dvd_add (Dvd.intro_left _ rfl) ((pow_dvd_pow 2 hk.le).mul_left mb)
  have hds := dvd_of_not_rep hp hdab hab hs
  have hdsa : (2 : ℤ) ^ ka ∣ s - ma * 2 ^ ka :=
    dvd_sub ((pow_dvd_pow 2 (Nat.le_succ ka)).trans hds) (Dvd.intro_left _ rfl)
  have hdbb := dvd_of_not_rep hp hdsa hsa hbb
  -- `s − bb` is exact: `bb` is the rounded sum of `s` (larger exponent) and `−a`
  have hsbb : Rep p (s - bb) := by
    obtain ⟨ms, ks, hms, hseq⟩ := hs.1
    have hks : ka ≤ ks := (exp_lt_of_not_rep hp hdab hab hms (hseq ▸ hs)).le
    have hn : Near p (ms * 2 ^ ks + (-ma) * 2 ^ ka) bb := by
      rw [← hseq, neg_mul, ← sub_eq_add_neg]; exact hbb
    have := (sub_rep hp hms (by rwa [abs_neg]) hks hn).neg
    rw [← hseq] at this
    convert this using 1; ring
  have e1 : a1 = s - bb := ha1.eq_of_rep hsbb
  have e2 : da = ma * 2 ^ ka - (s - bb) := by
    rw [e1] at hda
    refine hda.eq_of_rep ?_
    have hn : Near p (s + -(ma * 2 ^ ka)) bb := by rw [← sub_eq_add_neg]; exact hbb
    have := (err_rep hp hs.1 ha'.neg hn).neg
    convert this using 1; ring
  -- `b − bb` is exact: a multiple of `2^(ka+1)` of size at most `2|a|`
  have e3 : db = mb * 2 ^ kb - bb := by
    refine hdb.eq_of_rep (rep_of_dvd hp (k := ka + 1)
      (dvd_sub ((pow_dvd_pow 2 hk).mul_left mb) hdbb) ?_)
    have h1 : |s - (ma * 2 ^ ka + mb * 2 ^ kb)| ≤ |ma| * 2 ^ ka := by
      refine (hs.2 _ hb').trans (le_of_eq ?_)
      rw [show mb * 2 ^ kb - (ma * 2 ^ ka + mb * 2 ^ kb) = -(ma * 2 ^ ka) by ring, abs_neg, abs_mul,
        abs_of_pos (by positivity : (0 : ℤ) < 2 ^ ka)]
    have h2 : |bb - (s - ma * 2 ^ ka)| ≤ |s - (ma * 2 ^ ka + mb * 2 ^ kb)| := by
      refine (hbb.2 _ hb').trans (le_of_eq ?_)
      rw [← abs_neg]; congr 1; ring
    have h3 := abs_add_le (-(bb - (s - ma * 2 ^ ka))) (-(s - (ma * 2 ^ ka + mb * 2 ^ kb)))
    rw [abs_neg, abs_neg] at h3
    rw [show -(bb - (s - ma * 2 ^ ka)) + -(s - (ma * 2 ^ ka + mb * 2 ^ kb)) = mb * 2 ^ kb - bb by
      ring] at h3
    have h4 : |ma| * 2 ^ ka ≤ 2 ^ p * 2 ^ ka := mul_le_mul_of_nonneg_right hma.le (by positivity)
    rw [pow_succ]
    linarith
  exact key (by rw [e2, e3]; ring)

end TwoSumInt

/-! ### The grid of the finite doubles, exponent unbounded above -/

/-- `x = m·2^e` with integers `|m| < 2⁵³`, `e ≥ −1074`: a finite double, but for the missing upper
limit on `e`. -/
def IsDyad (x : ℝ) : Prop := ∃ m e : ℤ, |m| < 2 ^ 53 ∧ -1074 ≤ e ∧ x = m * (2 : ℝ) ^ e

/-- `fl` rounds every real to a nearest number of the grid. Ties are not specified. -/
def IsNearest (fl : ℝ → ℝ) : Prop :=
  ∀ x, IsDyad (fl x) ∧ ∀ z, IsDyad z → |fl x - x| ≤ |z - x|

/-- The unit of the grid, `2⁻¹⁰⁷⁴`: the smallest positive double. -/
@[irreducible] noncomputable def dUnit : ℝ := (2 : ℝ) ^ (-1074 : ℤ)

theorem dUnit_pos : 0 < dUnit := by unfold dUnit; positivity

theorem zpow_neg_eq (n : ℕ) : (2 : ℝ) ^ (-(n : ℤ)) = (1 / 2) ^ n := by
  rw [zpow_neg, zpow_natCast, one_div, inv_pow]

theorem dUnit_eq : dUnit = (1 / 2) ^ 1074 := by
  unfold dUnit
  rw [show (-1074 : ℤ) = -((1074 : ℕ) : ℤ) by norm_num]
  exact zpow_neg_eq 1074

theorem zpow_shift (c : ℤ) {e : ℤ} (he : -c ≤ e) :
    (2 : ℝ) ^ e = 2 ^ (e + c).toNat * (2 : ℝ) ^ (-c) := by
  have ht : (((e + c).toNat : ℕ) : ℤ) = e + c := Int.toNat_of_nonneg (by omega)
  rw [← zpow_natCast, ← zpow_add₀ two_ne_zero, ht, add_neg_cancel_right]

theorem pow_mul_zpow (c : ℤ) (k : ℕ) : 2 ^ k * (2 : ℝ) ^ c = (2 : ℝ) ^ ((k : ℤ) + c) := by
  rw [zpow_add₀ two_ne_zero, zpow_natCast]

theorem zpow_eq_dUnit {e : ℤ} (he : -1074 ≤ e) :
    (2 : ℝ) ^ e = 2 ^ (e + 1074).toNat * dUnit := by
  unfold dUnit; exact zpow_shift 1074 he

theorem pow_mul_dUnit (k : ℕ) : 2 ^ k * dUnit = (2 : ℝ) ^ ((k : ℤ) + -1074) := by
  unfold dUnit; exact pow_mul_zpow (-1074) k

/-- The grid is the integers of `TwoSumInt.Rep 53` in units of `2⁻¹⁰⁷⁴`. -/
theorem isDyad_iff {x : ℝ} :
    IsDyad x ↔ ∃ n : ℤ, TwoSumInt.Rep 53 n ∧ x = n * dUnit := by
  constructor
  · intro h
    obtain ⟨m, e, hm, he, hx⟩ := h
    refine ⟨m * 2 ^ (e + 1074).toNat, ⟨m, _, hm, rfl⟩, ?_⟩
    rw [hx, zpow_eq_dUnit he]; push_cast; ring
  · intro h
    obtain ⟨n, ⟨m, k, hm, hn⟩, hx⟩ := h
    refine ⟨m, k + -1074, hm, by omega, ?_⟩
    rw [hx, hn, ← pow_mul_dUnit]; push_cast; ring

theorem IsDyad.neg {x : ℝ} (h : IsDyad x) : IsDyad (-x) := by
  obtain ⟨m, e, hm, he, rfl⟩ := h
  exact ⟨-m, e, by rwa [abs_neg], he, by push_cast; ring⟩

/-- Rounding an integer multiple of the unit is nearest rounding of the integer. -/
theorem IsNearest.int {fl : ℝ → ℝ} (h : IsNearest fl) (n : ℤ) :
    ∃ y : ℤ, TwoSumInt.Near 53 n y ∧
      fl (n * dUnit) = y * dUnit := by
  obtain ⟨y, hy, he⟩ := isDyad_iff.mp (h (n * dUnit)).1
  refine ⟨y, ⟨hy, fun z hz => ?_⟩, he⟩
  have := (h (n * dUnit)).2 _ (isDyad_iff.mpr ⟨z, hz, rfl⟩)
  have hd := dUnit_pos
  rw [he, ← sub_mul, ← sub_mul, abs_mul, abs_mul, abs_of_pos hd] at this
  exact_mod_cast le_of_mul_le_mul_right this hd

theorem IsNearest.exact {fl : ℝ → ℝ} (h : IsNearest fl) {x : ℝ} (hx : IsDyad x) : fl x = x := by
  have := (h x).2 x hx
  rw [sub_self, abs_zero, abs_nonpos_iff] at this
  linarith

/-- Nearest rounding is monotone, however ties are broken. -/
theorem IsNearest.mono {fl : ℝ → ℝ} (h : IsNearest fl) : Monotone fl := by
  intro x y hxy
  rcases hxy.eq_or_lt with rfl | hlt
  · exact le_rfl
  by_contra hc
  have hc := not_le.mp hc
  have h1 := (h x).2 _ (h y).1
  have h2 := (h y).2 _ (h x).1
  rcases abs_cases (fl x - x) with ⟨e1, _⟩ | ⟨e1, _⟩ <;>
    rcases abs_cases (fl y - x) with ⟨e2, _⟩ | ⟨e2, _⟩ <;>
    rcases abs_cases (fl y - y) with ⟨e3, _⟩ | ⟨e3, _⟩ <;>
    rcases abs_cases (fl x - y) with ⟨e4, _⟩ | ⟨e4, _⟩ <;> linarith

/-- A nearest number of the grid exists for every real. -/
theorem exists_nearest (x : ℝ) : ∃ y, IsDyad y ∧ ∀ z, IsDyad z → |y - x| ≤ |z - x| := by
  have hd := dUnit_pos
  let S : Set ℤ := {n | TwoSumInt.Rep 53 n ∧ |(n : ℝ) * dUnit - x| ≤ |x|}
  have hfin : S.Finite := by
    refine (Set.finite_Icc (-⌈2 * |x| / dUnit⌉) ⌈2 * |x| / dUnit⌉).subset fun n hn => ?_
    have h1 : |(n : ℝ)| ≤ 2 * |x| / dUnit := by
      rw [le_div_iff₀ hd]
      nth_rewrite 1 [← abs_of_pos hd]
      rw [← abs_mul]
      have := abs_add_le ((n : ℝ) * dUnit - x) x
      rw [sub_add_cancel] at this
      linarith [hn.2]
    have h2 := abs_le.mp (h1.trans (Int.le_ceil _))
    exact ⟨by exact_mod_cast h2.1, by exact_mod_cast h2.2⟩
  have h0 : (0 : ℤ) ∈ S := ⟨TwoSumInt.rep_zero, by simp⟩
  obtain ⟨n, hn, hmin⟩ := Set.exists_min_image S (fun n => |(n : ℝ) * dUnit - x|) hfin ⟨0, h0⟩
  refine ⟨n * dUnit, isDyad_iff.mpr ⟨n, hn.1, rfl⟩, fun z hz => ?_⟩
  obtain ⟨k, hk, rfl⟩ := isDyad_iff.mp hz
  by_cases hkS : |(k : ℝ) * dUnit - x| ≤ |x|
  · exact hmin k ⟨hk, hkS⟩
  · exact hn.2.trans (not_le.mp hkS).le

/-- A nearest rounding exists (non-vacuity of `IsNearest`). -/
theorem exists_isNearest : ∃ fl, IsNearest fl :=
  ⟨fun x => (exists_nearest x).choose, fun x => (exists_nearest x).choose_spec⟩

/-! ### The algorithm -/

/-- The rounded sum. -/
def twoSumS (fl : ℝ → ℝ) (a b : ℝ) : ℝ := fl (a + b)

/-- The error term, by the six operations of the algorithm in the written order:
`s = fl(a + b)`, `b' = fl(s − a)`, `e = fl(fl(a − fl(s − b')) + fl(b − b'))`. -/
def twoSumE (fl : ℝ → ℝ) (a b : ℝ) : ℝ :=
  let s := fl (a + b)
  let b' := fl (s - a)
  fl (fl (a - fl (s - b')) + fl (b - b'))

/-- **TwoSum is exact**: for two numbers of the grid and any nearest rounding, `s + e = a + b`. -/
theorem twoSum_exact {fl : ℝ → ℝ} (h : IsNearest fl) {a b : ℝ} (ha : IsDyad a) (hb : IsDyad b) :
    twoSumS fl a b + twoSumE fl a b = a + b := by
  obtain ⟨a, ha', rfl⟩ := isDyad_iff.mp ha
  obtain ⟨b, hb', rfl⟩ := isDyad_iff.mp hb
  simp only [twoSumS, twoSumE]
  rw [← add_mul, ← Int.cast_add]
  obtain ⟨s, hs, e⟩ := h.int (a + b)
  rw [e, ← sub_mul, ← Int.cast_sub]
  obtain ⟨bb, hbb, e⟩ := h.int (s - a)
  rw [e, ← sub_mul, ← sub_mul, ← Int.cast_sub, ← Int.cast_sub]
  obtain ⟨a1, ha1, e⟩ := h.int (s - bb)
  obtain ⟨db, hdb, e'⟩ := h.int (b - bb)
  rw [e, e', ← sub_mul, ← Int.cast_sub]
  obtain ⟨da, hda, e⟩ := h.int (a - a1)
  rw [e, ← add_mul, ← Int.cast_add]
  obtain ⟨err, herr, e⟩ := h.int (da + db)
  rw [e, ← add_mul, ← Int.cast_add,
    TwoSumInt.twoSum (by norm_num) ha' hb' hs hbb ha1 hda hdb herr]

/-- **The exact decision, with nothing assumed of the error term**: with `(g, e) = TwoSum(l, −u)` for
grid numbers `l`, `u` and a grid threshold `t`, the test `g < t`, or `g = t` and `e ≤ 0`, holds iff
`l − u ≤ t` in the reals. No sign or order of `l`, `u`, `t` is assumed. -/
theorem twosum_decision {fl : ℝ → ℝ} (h : IsNearest fl) {l u t : ℝ} (hl : IsDyad l) (hu : IsDyad u)
    (ht : IsDyad t) :
    (twoSumS fl l (-u) < t ∨ (twoSumS fl l (-u) = t ∧ twoSumE fl l (-u) ≤ 0)) ↔ l - u ≤ t := by
  have hex := twoSum_exact h hl hu.neg
  have hg : twoSumS fl l (-u) = fl (l - u) := by rw [twoSumS, sub_eq_add_neg]
  constructor
  · rintro (h1 | ⟨h1, h2⟩)
    · by_contra hc
      have h3 := h.mono (not_le.mp hc).le
      rw [h.exact ht, ← hg] at h3
      linarith
    · linarith
  · intro h1
    have h3 := h.mono h1
    rw [h.exact ht, ← hg] at h3
    rcases h3.lt_or_eq with h4 | h4
    · exact Or.inl h4
    · exact Or.inr ⟨h4, by linarith⟩

/-- **The bridge to the abstract model**: an `FPModel` whose representable numbers are the grid and
whose `fl` is nearest satisfies the exactness hypothesis of `FPModel.twosum_exact_decision`. -/
theorem FPModel.twosum_hexact (M : FPModel) (hrep : ∀ x, M.rep x ↔ IsDyad x)
    (hnear : ∀ x z, M.rep z → |M.fl x - x| ≤ |z - x|) {l u : ℝ} (hl : M.rep l) (hu : M.rep u) :
    M.fl (l - u) + twoSumE M.fl l (-u) = l - u := by
  have h : IsNearest M.fl := fun x =>
    ⟨(hrep _).mp (M.fl_rep x), fun z hz => hnear x z ((hrep z).mpr hz)⟩
  have := twoSum_exact h ((hrep l).mp hl) ((hrep u).mp hu).neg
  rwa [twoSumS, ← sub_eq_add_neg] at this

theorem FPModel.twosum_decision (M : FPModel) (hrep : ∀ x, M.rep x ↔ IsDyad x)
    (hnear : ∀ x z, M.rep z → |M.fl x - x| ≤ |z - x|) {l u t : ℝ} (hl : M.rep l) (hu : M.rep u)
    (ht : M.rep t) :
    (M.fl (l - u) < t ∨ (M.fl (l - u) = t ∧ twoSumE M.fl l (-u) ≤ 0)) ↔ l - u ≤ t :=
  M.twosum_exact_decision rfl (M.twosum_hexact hrep hnear hl hu) ht

/-! ### The abstract model alone does not give exactness -/

namespace HoleModel

/-- The unit roundoff `2⁻⁵³`. -/
@[irreducible] noncomputable def U : ℝ := (1 / 2) ^ 53

/-- The place of the upper gap, `2⁶⁰`. -/
@[irreducible] noncomputable def A : ℝ := 2 ^ 60

theorem U_eq : U = (1 / 2) ^ 53 := by unfold U; rfl
theorem dUnit_le_U : dUnit ≤ U := by
  rw [dUnit_eq, U_eq]
  exact pow_le_pow_of_le_one (by norm_num) (by norm_num) (by norm_num)
theorem U_pos : 0 < U := by unfold U; positivity
theorem U_le : U ≤ 1 / 1000 := by unfold U; norm_num
theorem A_mul_U : A * U = 128 := by unfold A U; norm_num
theorem A_ge : 1000 ≤ A := by unfold A; norm_num
theorem nat_lt_A {k : ℕ} (hk : k < 2 ^ 53) : (k : ℝ) < A := by
  have hk' : (k : ℝ) < 2 ^ 53 := by exact_mod_cast hk
  refine hk'.trans ?_
  unfold A; norm_num
theorem nat_mul_U {k : ℕ} (hk : k ≤ 2 ^ 53) : (k : ℝ) * U ≤ 1 := by
  have hk' : (k : ℝ) ≤ 2 ^ 53 := by exact_mod_cast hk
  refine (mul_le_mul_of_nonneg_right hk' U_pos.le).trans ?_
  unfold U; norm_num

/-- Rounding with two gaps in the representable numbers, above `A = 2⁶⁰` and above `3/2`, each
narrower than half a relative unit. -/
noncomputable def r (x : ℝ) : ℝ :=
  if A < x ∧ x < A + 64 then A
  else if 3 / 2 < x ∧ x < 3 / 2 + U / 2 then 3 / 2 else x

/-- The odd extension. -/
noncomputable def fl (x : ℝ) : ℝ := if 0 ≤ x then r x else -r (-x)

theorem r_upper {x : ℝ} (h1 : A < x) (h2 : x < A + 64) : r x = A := by
  rw [r, ite_eq_left ⟨h1, h2⟩]

theorem r_lower {x : ℝ} (h1 : 3 / 2 < x) (h2 : x < 3 / 2 + U / 2) : r x = 3 / 2 := by
  have := A_ge
  have := U_le
  rw [r, ite_eq_right (fun h => by linarith [h.1]), ite_eq_left ⟨h1, h2⟩]

theorem r_eq {x : ℝ} (h1 : ¬ (A < x ∧ x < A + 64)) (h2 : ¬ (3 / 2 < x ∧ x < 3 / 2 + U / 2)) :
    r x = x := by
  rw [r, ite_eq_right h1, ite_eq_right h2]

theorem r_eq_of_le {x : ℝ} (h : x ≤ 3 / 2) : r x = x := by
  have := A_ge
  exact r_eq (fun h' => by linarith [h'.1]) (fun h' => by linarith [h'.1])

theorem r_eq_of_mid {x : ℝ} (h : 2 ≤ x) (h' : x ≤ A) : r x = x := by
  have := U_le
  exact r_eq (fun h' => by linarith [h'.1]) (fun h' => by linarith [h'.2])

/-- The three cases of `r`. -/
theorem r_cases (x : ℝ) :
    (A < x ∧ x < A + 64 ∧ r x = A) ∨ (3 / 2 < x ∧ x < 3 / 2 + U / 2 ∧ r x = 3 / 2) ∨ r x = x := by
  by_cases h1 : A < x ∧ x < A + 64
  · exact Or.inl ⟨h1.1, h1.2, r_upper h1.1 h1.2⟩
  · by_cases h2 : 3 / 2 < x ∧ x < 3 / 2 + U / 2
    · exact Or.inr (Or.inl ⟨h2.1, h2.2, r_lower h2.1 h2.2⟩)
    · exact Or.inr (Or.inr (r_eq h1 h2))

theorem r_bounds {x : ℝ} (hx : 0 ≤ x) : 0 ≤ r x ∧ r x ≤ x ∧ x ≤ r x + U * r x := by
  have hA := A_ge
  have hU := U_pos
  have hAU := A_mul_U
  rcases r_cases x with ⟨h1, h2, e⟩ | ⟨h1, h2, e⟩ | e <;> rw [e]
  · exact ⟨by linarith, h1.le, by linarith⟩
  · exact ⟨by norm_num, h1.le, by linarith⟩
  · exact ⟨hx, le_rfl, le_add_of_nonneg_right (mul_nonneg hU.le hx)⟩

theorem r_idem (x : ℝ) : r (r x) = r x := by
  have hA := A_ge
  rcases r_cases x with ⟨_, _, e⟩ | ⟨_, _, e⟩ | e
  · rw [e, r_eq_of_mid (by linarith) le_rfl]
  · rw [e, r_eq_of_le le_rfl]
  · rw [e, e]

theorem r_mono {x y : ℝ} (hxy : x ≤ y) : r x ≤ r y := by
  have hA := A_ge
  have hU := U_le
  rcases r_cases y with ⟨h1, h2, e⟩ | ⟨h1, h2, e⟩ | e
  · rw [e]
    rcases r_cases x with ⟨_, _, e'⟩ | ⟨_, _, e'⟩ | e'
    · rw [e']
    · rw [e']; linarith
    · rcases le_or_gt x A with h | h
      · rw [e']; exact h
      · rw [r_upper h (by linarith)]
  · rw [e]
    rcases le_or_gt x (3 / 2) with h | h
    · rw [r_eq_of_le h]; exact h
    · rw [r_lower h (by linarith)]
  · rw [e]
    rcases r_cases x with ⟨_, _, e'⟩ | ⟨_, _, e'⟩ | e' <;> rw [e'] <;> linarith

theorem fl_of_nonneg {x : ℝ} (hx : 0 ≤ x) : fl x = r x := ite_eq_left hx

theorem fl_neg (x : ℝ) : fl (-x) = -fl x := by
  rcases lt_trichotomy x 0 with h | rfl | h
  · rw [fl, fl, ite_eq_left (by linarith), ite_eq_right (by linarith), neg_neg]
  · simp [fl, r_eq_of_le (show (0 : ℝ) ≤ 3 / 2 by norm_num)]
  · rw [fl, fl, ite_eq_right (by linarith), ite_eq_left h.le, neg_neg]

theorem fl_of_nonpos {x : ℝ} (hx : x ≤ 0) : fl x = -r (-x) := by
  rw [← fl_of_nonneg (neg_nonneg.mpr hx), fl_neg, neg_neg]

theorem fl_bounds (x : ℝ) : |fl x - x| ≤ U * |fl x| ∧ |fl x| ≤ |x| := by
  rcases le_total 0 x with h | h
  · obtain ⟨h1, h2, h3⟩ := r_bounds h
    rw [fl_of_nonneg h, abs_of_nonneg h1, abs_of_nonneg h, abs_of_nonpos (by linarith)]
    exact ⟨by linarith, h2⟩
  · obtain ⟨h1, h2, h3⟩ := r_bounds (neg_nonneg.mpr h)
    rw [fl_of_nonpos h, abs_neg, abs_of_nonneg h1, abs_of_nonpos h, abs_of_nonneg (by linarith)]
    exact ⟨by linarith, h2⟩

theorem fl_err (x : ℝ) : |fl x - x| ≤ U * |x| :=
  (fl_bounds x).1.trans (mul_le_mul_of_nonneg_left (fl_bounds x).2 U_pos.le)

theorem fl_mono : Monotone fl := by
  intro x y hxy
  rcases le_total 0 x with h | h
  · rw [fl_of_nonneg h, fl_of_nonneg (h.trans hxy)]; exact r_mono hxy
  · rcases le_total 0 y with h' | h'
    · rw [fl_of_nonpos h, fl_of_nonneg h']
      linarith [(r_bounds h').1, (r_bounds (neg_nonneg.mpr h)).1]
    · rw [fl_of_nonpos h, fl_of_nonpos h']
      exact neg_le_neg (r_mono (neg_le_neg hxy))

theorem fl_idem (x : ℝ) : fl (fl x) = fl x := by
  rcases le_total 0 x with h | h
  · rw [fl_of_nonneg h, fl_of_nonneg (r_bounds h).1, r_idem]
  · rw [fl_of_nonpos h, fl_neg, fl_of_nonneg (r_bounds (neg_nonneg.mpr h)).1, r_idem]

theorem fl_small {x : ℝ} (h0 : 0 ≤ x) (h : x ≤ 1) : fl x = x := by
  rw [fl_of_nonneg h0, r_eq_of_le (by linarith)]

theorem fl_nat {k : ℕ} (hk : k < 2 ^ 53) : fl k = k := by
  rw [fl_of_nonneg (Nat.cast_nonneg k)]
  rcases Nat.lt_or_ge k 2 with h2 | h2
  · have : (k : ℝ) ≤ 1 := by exact_mod_cast Nat.lt_succ_iff.mp h2
    exact r_eq_of_le (by linarith)
  · exact r_eq_of_mid (by exact_mod_cast h2) (nat_lt_A hk).le

/-- The neighbour function of the model: any upper bound of the rounding error will do. -/
noncomputable def up (η x : ℝ) : ℝ := x + U * |x| + η

theorem le_up {η : ℝ} (hη : 0 < η) (x : ℝ) : x ≤ up η (fl x) := by
  have := (abs_le.mp (fl_bounds x).1).1
  unfold up; linarith

theorem up_neg {η x : ℝ} (hx : 0 ≤ x) : -up η (-x) = x - U * x - η := by
  rw [up, abs_neg, abs_of_nonneg hx]; ring

/-- The abstract model, with the two result-relative laws as well, with the gaps. -/
noncomputable def model : FPModelR where
  u := U
  η := dUnit
  hu := U_eq
  hη := dUnit_eq
  rep := fun x => fl x = x
  fl := fl
  succ := up dUnit
  pred := fun x => -up dUnit (-x)
  rep_zero := fl_small le_rfl zero_le_one
  rep_one := fl_small zero_le_one le_rfl
  rep_neg := fun x h => by rw [fl_neg, h]
  rep_abs := fun x h => by
    rcases abs_choice x with e | e <;> rw [e]
    · exact h
    · rw [fl_neg, h]
  fl_rep := fl_idem
  fl_exact := fun _ h => h
  fl_err := fun x => by linarith [fl_err x, dUnit_pos]
  fl_add_err := fun a b _ _ => fl_err (a + b)
  fl_mono := fl_mono
  out_up := le_up dUnit_pos
  out_dn := fun x => by
    have := le_up dUnit_pos (-x)
    rw [fl_neg] at this
    linarith
  succ_le := fun x _ hx => by
    have := mul_nonneg U_pos.le hx
    rw [up, abs_of_nonneg hx]; linarith
  pred_ge := fun x _ hx => by
    have := mul_nonneg U_pos.le hx
    rw [up_neg hx]; linarith
  rep_nat_u := fun k hk => fl_small (mul_nonneg (Nat.cast_nonneg k) U_pos.le)
    (nat_mul_U (hk.trans (by norm_num)))
  rep_one_sub_nat_u := fun k hk =>
    fl_small (by linarith [nat_mul_U (hk.trans (by norm_num : 2 ^ 26 ≤ 2 ^ 53))])
      (by linarith [mul_nonneg (Nat.cast_nonneg (α := ℝ) k) U_pos.le])
  rep_nat_eta := fun k hk => fl_small (mul_nonneg (Nat.cast_nonneg k) dUnit_pos.le)
    ((mul_le_mul_of_nonneg_left dUnit_le_U
      (Nat.cast_nonneg k)).trans (nat_mul_U hk.le))
  rep_nat := fun k hk => fl_nat hk
  succ_zero := by simp [up]
  pred_eq := fun x => rfl
  fl_neg := fl_neg
  fl_err_res := fun x => by linarith [(fl_bounds x).1, dUnit_pos]
  fl_add_err_res := fun a b _ _ => (fl_bounds (a + b)).1

end HoleModel

/-- **The laws of the abstract model do not give TwoSum's exactness** (LOGICAL COUNTERMODEL, not
reachable in binary64): a model satisfying every law of `FPModel` and of its extension `FPModelR`,
and two numbers representable in it, on which `s + e ≠ a + b`. The rounding error of the sum falls in
a gap of the representable numbers, which no law of the model excludes. -/
theorem twosum_not_from_FPModel : ∃ (M : FPModelR) (a b : ℝ), M.rep a ∧ M.rep b ∧
    twoSumS M.fl a b + twoSumE M.fl a b ≠ a + b := by
  open HoleModel in
  have hA := A_ge
  have hU := U_le
  have hU0 := U_pos
  have ha : fl (A - 1) = A - 1 := by
    rw [fl_of_nonneg (by linarith), r_eq_of_mid (by linarith) (by linarith)]
  have hb : fl (5 / 2 + U / 4) = 5 / 2 + U / 4 := by
    rw [fl_of_nonneg (by linarith), r_eq_of_mid (by linarith) (by linarith)]
  have hs : fl (A - 1 + (5 / 2 + U / 4)) = A := by
    rw [fl_of_nonneg (by linarith), r_upper (by linarith) (by linarith)]
  have h1 : fl (A - (A - 1)) = 1 := by rw [sub_sub_cancel]; exact fl_small zero_le_one le_rfl
  have h0 : fl 0 = 0 := fl_small le_rfl zero_le_one
  have hd : fl (5 / 2 + U / 4 - 1) = 3 / 2 := by
    rw [fl_of_nonneg (by linarith), r_lower (by linarith) (by linarith)]
  have he : fl (0 + 3 / 2) = 3 / 2 := by
    rw [zero_add, fl_of_nonneg (by norm_num), r_eq_of_le le_rfl]
  refine ⟨model, A - 1, 5 / 2 + U / 4, ha, hb, ?_⟩
  change twoSumS fl _ _ + twoSumE fl _ _ ≠ _
  simp only [twoSumS, twoSumE]
  rw [hs, h1, ha, sub_self, h0, hd, he]
  intro h
  linarith

/-! ### A model with the grid: the abstract model and nearest rounding together

`gridModel` satisfies every law of `FPModel` and `FPModelR`, its representable numbers are exactly the
grid and its `fl` is nearest, so the hypotheses of `FPModel.twosum_decision` can be met. It is
binary64 with the exponent unbounded above, rounding ties in a fixed but unspecified symmetric way;
its `succ` is an upper bound of the neighbour, not the neighbour itself. -/

namespace GridModel

open HoleModel (U U_eq U_pos)

theorem U_mul_pow : U * 2 ^ 53 = 1 := by unfold U; norm_num
theorem U_mul_pow' : U * 2 ^ 52 = 1 / 2 := by unfold U; norm_num

theorem isDyad_int {n : ℤ} {k : ℕ} (hn : |n| ≤ 2 ^ 53) : IsDyad (((n * 2 ^ k : ℤ) : ℝ) * dUnit) :=
  isDyad_iff.mpr ⟨n * 2 ^ k, TwoSumInt.rep_of_dvd (by norm_num) (Dvd.intro_left _ rfl) (by
    rw [abs_mul, abs_of_pos (by positivity : (0 : ℤ) < 2 ^ k)]
    exact mul_le_mul_of_nonneg_right hn (by positivity)), rfl⟩

/-- A real of size at most `2⁵³·q`, `q = 2^k·2⁻¹⁰⁷⁴`, has a grid number within `q/2`. -/
theorem exists_close (x : ℝ) (k : ℕ) (hx : |x| ≤ 2 ^ 53 * (2 ^ k * dUnit)) :
    ∃ y, IsDyad y ∧ |y - x| ≤ 2 ^ k * dUnit / 2 := by
  have hq : 0 < 2 ^ k * dUnit := mul_pos (by positivity) dUnit_pos
  set q := 2 ^ k * dUnit with hqdef
  refine ⟨((round (x / q) * 2 ^ k : ℤ) : ℝ) * dUnit, isDyad_int ?_, ?_⟩
  · have h1 := abs_sub_round (x / q)
    have h2 : |x / q| ≤ 2 ^ 53 := by rw [abs_div, abs_of_pos hq, div_le_iff₀ hq]; exact hx
    have h3 : |(round (x / q) : ℝ)| < 2 ^ 53 + 1 := by
      have := abs_add_le (-(x / q - round (x / q))) (x / q)
      rw [abs_neg, show -(x / q - round (x / q)) + x / q = round (x / q) by ring] at this
      linarith
    have h4 : |round (x / q)| < 2 ^ 53 + 1 := by exact_mod_cast h3
    omega
  · have h1 := abs_sub_round (x / q)
    have e : ((round (x / q) * 2 ^ k : ℤ) : ℝ) * dUnit - x = -(x / q - round (x / q)) * q := by
      rw [neg_mul, sub_mul, div_mul_cancel₀ _ hq.ne']; push_cast; rw [hqdef]; ring
    rw [e, abs_mul, abs_neg, abs_of_pos hq]
    linarith [mul_le_mul_of_nonneg_right h1 hq.le]

variable {fl : ℝ → ℝ} (h : IsNearest fl)
include h

theorem err_small {x : ℝ} (hx : |x| ≤ 2 ^ 53 * dUnit) : |fl x - x| ≤ dUnit / 2 := by
  obtain ⟨y, hy, he⟩ := exists_close x 0 (by simpa using hx)
  exact ((h x).2 y hy).trans (by simpa using he)

/-- Above `2⁵³` units the error is at most half a relative unit, of `x` and of the result. -/
theorem err_large {x : ℝ} (hx : 2 ^ 53 * dUnit ≤ |x|) :
    |fl x - x| ≤ U * |x| ∧ |fl x - x| ≤ U * |fl x| := by
  have hd := dUnit_pos
  have h1 : 1 ≤ |x| / (2 ^ 52 * dUnit) := by
    rw [le_div_iff₀ (by positivity)]
    have : (0 : ℝ) ≤ 2 ^ 52 * dUnit := by positivity
    linarith
  obtain ⟨k, hk1, hk2⟩ := exists_nat_pow_near h1 (by norm_num : (1 : ℝ) < 2)
  rw [le_div_iff₀ (by positivity)] at hk1
  rw [div_lt_iff₀ (by positivity)] at hk2
  have hP : IsDyad (2 ^ 52 * (2 ^ k * dUnit)) := by
    have := isDyad_int (n := 2 ^ 52) (k := k) (by norm_num)
    have e : (((2 ^ 52 * 2 ^ k : ℤ) : ℝ)) * dUnit = 2 ^ 52 * (2 ^ k * dUnit) := by push_cast; ring
    rw [e] at this
    exact this
  obtain ⟨y, hy, he⟩ := exists_close x k (by rw [pow_succ] at hk2; linarith)
  have he := ((h x).2 y hy).trans he
  have hflx : 2 ^ 52 * (2 ^ k * dUnit) ≤ |fl x| := by
    rcases abs_cases x with ⟨e, _⟩ | ⟨e, _⟩
    · have := h.mono (show 2 ^ 52 * (2 ^ k * dUnit) ≤ x by linarith)
      rw [h.exact hP] at this
      exact this.trans (le_abs_self _)
    · have := h.mono (show x ≤ -(2 ^ 52 * (2 ^ k * dUnit)) by linarith)
      rw [h.exact hP.neg] at this
      exact (le_neg.mp this).trans (neg_le_abs _)
  have hU := U_mul_pow'
  have key : ∀ z : ℝ, 2 ^ 52 * (2 ^ k * dUnit) ≤ z → 2 ^ k * dUnit / 2 ≤ U * z := fun z hz => by
    have := mul_le_mul_of_nonneg_left hz U_pos.le
    rw [← mul_assoc, hU] at this
    linarith
  exact ⟨he.trans (key _ (by linarith)), he.trans (key _ hflx)⟩

theorem err (x : ℝ) : |fl x - x| ≤ U * |x| + dUnit / 2 ∧ |fl x - x| ≤ U * |fl x| + dUnit / 2 := by
  have h1 := mul_nonneg U_pos.le (abs_nonneg x)
  have h2 := mul_nonneg U_pos.le (abs_nonneg (fl x))
  have h3 := dUnit_pos
  rcases le_total |x| (2 ^ 53 * dUnit) with hx | hx
  · have := err_small h hx
    constructor <;> linarith
  · have := err_large h hx
    constructor <;> linarith [this.1, this.2]

/-- The sum of two grid numbers has no absolute error term. -/
theorem add_err {a b : ℝ} (ha : IsDyad a) (hb : IsDyad b) :
    |fl (a + b) - (a + b)| ≤ U * |a + b| ∧ |fl (a + b) - (a + b)| ≤ U * |fl (a + b)| := by
  rcases le_total |a + b| (2 ^ 53 * dUnit) with hx | hx
  · obtain ⟨m, _, rfl⟩ := isDyad_iff.mp ha
    obtain ⟨n, _, rfl⟩ := isDyad_iff.mp hb
    have hm : |m + n| ≤ 2 ^ 53 := by
      rw [← add_mul, abs_mul, abs_of_pos dUnit_pos] at hx
      exact_mod_cast le_of_mul_le_mul_right hx dUnit_pos
    have := isDyad_int (k := 0) hm
    rw [pow_zero, mul_one, Int.cast_add, add_mul] at this
    rw [h.exact this, sub_self, abs_zero]
    have := mul_nonneg U_pos.le (abs_nonneg (m * dUnit + n * dUnit))
    exact ⟨this, this⟩
  · exact err_large h hx

omit h

/-- A nearest rounding. -/
noncomputable def pick (x : ℝ) : ℝ := (exists_nearest x).choose

theorem pick_nearest : IsNearest pick := fun x => (exists_nearest x).choose_spec

/-- A nearest rounding, made symmetric. -/
noncomputable def gridFl (x : ℝ) : ℝ := if 0 ≤ x then pick x else -pick (-x)

theorem gridFl_nearest : IsNearest gridFl := by
  intro x
  unfold gridFl
  split_ifs with hx
  · exact pick_nearest x
  · obtain ⟨h1, h2⟩ := pick_nearest (-x)
    refine ⟨h1.neg, fun z hz => ?_⟩
    have := h2 (-z) hz.neg
    rw [← abs_neg] at this
    rw [← abs_neg (z - x)]
    convert this using 2 <;> ring

theorem gridFl_neg (x : ℝ) : gridFl (-x) = -gridFl x := by
  rcases lt_trichotomy x 0 with hx | rfl | hx
  · rw [gridFl, gridFl, ite_eq_left (by linarith), ite_eq_right (by linarith), neg_neg]
  · have h0 : IsDyad 0 := isDyad_iff.mpr ⟨0, TwoSumInt.rep_zero, by simp⟩
    rw [neg_zero, gridFl_nearest.exact h0, neg_zero]
  · rw [gridFl, gridFl, ite_eq_right (by linarith), ite_eq_left hx.le, neg_neg]

theorem isDyad_nat {k : ℕ} (hk : k < 2 ^ 53) : IsDyad k :=
  ⟨k, 0, by rw [abs_of_nonneg (by positivity)]; exact_mod_cast hk, by norm_num, by simp⟩

theorem isDyad_mul_U {m : ℤ} (hm : |m| < 2 ^ 53) : IsDyad (m * U) :=
  ⟨m, -53, hm, by norm_num, by
    rw [U_eq, ← zpow_neg_eq 53]; norm_num⟩

/-- `x + u|x| + η`: an upper bound of the next grid number. -/
noncomputable def up (x : ℝ) : ℝ := x + U * |x| + dUnit

theorem le_up (x : ℝ) : x ≤ up (gridFl x) := by
  have := (abs_le.mp (err gridFl_nearest x).2).1
  have := dUnit_pos
  unfold up; linarith

/-- The model. -/
noncomputable def gridModel : FPModelR where
  u := U
  η := dUnit
  hu := U_eq
  hη := dUnit_eq
  rep := IsDyad
  fl := gridFl
  succ := up
  pred := fun x => -up (-x)
  rep_zero := by simpa using isDyad_nat (k := 0) (by norm_num)
  rep_one := by simpa using isDyad_nat (k := 1) (by norm_num)
  rep_neg := fun _ hx => hx.neg
  rep_abs := fun x hx => by
    rcases abs_choice x with e | e <;> rw [e]
    · exact hx
    · exact hx.neg
  fl_rep := fun x => (gridFl_nearest x).1
  fl_exact := fun _ hx => gridFl_nearest.exact hx
  fl_err := fun x => (err gridFl_nearest x).1
  fl_add_err := fun _ _ ha hb => (add_err gridFl_nearest ha hb).1
  fl_mono := gridFl_nearest.mono
  out_up := le_up
  out_dn := fun x => by
    have := le_up (-x)
    rw [gridFl_neg] at this
    linarith
  succ_le := fun x _ hx => by
    have := mul_nonneg U_pos.le hx
    rw [up, abs_of_nonneg hx]; linarith
  pred_ge := fun x _ hx => by
    have := mul_nonneg U_pos.le hx
    rw [up, abs_neg, abs_of_nonneg hx]; linarith
  rep_nat_u := fun k hk => by
    have := isDyad_mul_U (m := k) (by
      rw [abs_of_nonneg (by positivity)]
      exact_mod_cast hk.trans_lt (by norm_num))
    exact_mod_cast this
  rep_one_sub_nat_u := fun k hk => by
    rcases Nat.eq_zero_or_pos k with rfl | h0
    · simpa using isDyad_nat (k := 1) (by norm_num)
    · have hk' : (k : ℤ) ≤ 2 ^ 26 := by exact_mod_cast hk
      have := isDyad_mul_U (m := 2 ^ 53 - k) (by rw [abs_of_nonneg] <;> omega)
      convert this using 1
      push_cast
      have := U_mul_pow
      linarith
  rep_nat_eta := fun k hk => isDyad_iff.mpr ⟨k, ⟨k, 0, by
    rw [abs_of_nonneg (by positivity)]; exact_mod_cast hk, by simp⟩, by simp⟩
  rep_nat := fun _ hk => isDyad_nat hk
  succ_zero := by simp [up]
  pred_eq := fun x => rfl
  fl_neg := gridFl_neg
  fl_err_res := fun x => (err gridFl_nearest x).2
  fl_add_err_res := fun _ _ ha hb => (add_err gridFl_nearest ha hb).2

end GridModel

/-- The hypotheses of `FPModel.twosum_decision` hold in `gridModel`. -/
theorem gridModel_hyps :
    (∀ x, GridModel.gridModel.rep x ↔ IsDyad x) ∧
      ∀ x z, GridModel.gridModel.rep z →
        |GridModel.gridModel.fl x - x| ≤ |z - x| :=
  ⟨fun _ => Iff.rfl, fun x z hz => (GridModel.gridFl_nearest x).2 z hz⟩

/-! ### A window rounded to nearest can exclude points of the exact one -/

/-- The only grid number in `[1, 1 + 2⁻⁵³]` is `1`. -/
theorem isDyad_eq_one {z : ℝ} (hz : IsDyad z) (h1 : 1 ≤ z) (h2 : z ≤ 1 + HoleModel.U) : z = 1 := by
  obtain ⟨m, e, hm, _, rfl⟩ := hz
  have hU := GridModel.U_mul_pow'
  have hm' : (m : ℝ) < 2 ^ 53 := by exact_mod_cast (le_abs_self m).trans_lt hm
  have he : -52 ≤ e := by
    by_contra hlt
    have h3 : (2 : ℝ) ^ e ≤ 2 ^ (-53 : ℤ) := zpow_le_zpow_right₀ (by norm_num) (by omega)
    have h4 : (2 : ℝ) ^ (-53 : ℤ) = 1 / 2 ^ 53 := by norm_num
    have h5 : (0 : ℝ) < 2 ^ e := by positivity
    have h6 : (m : ℝ) * 2 ^ e < 2 ^ 53 * 2 ^ e := mul_lt_mul_of_pos_right hm' h5
    have h7 : (2 : ℝ) ^ 53 * 2 ^ e ≤ 2 ^ 53 * (1 / 2 ^ 53) := by
      rw [← h4]; exact mul_le_mul_of_nonneg_left h3 (by positivity)
    have h8 : (2 : ℝ) ^ 53 * (1 / 2 ^ 53) = 1 := by norm_num
    linarith
  obtain ⟨k, hk⟩ := Int.eq_ofNat_of_zero_le (show 0 ≤ e + 52 by omega)
  have hz : (m : ℝ) * 2 ^ e * 2 ^ 52 = ((m * 2 ^ k : ℤ) : ℝ) := by
    have h3 : (2 : ℝ) ^ e * 2 ^ 52 = 2 ^ k := by
      rw [← zpow_natCast (2 : ℝ) 52, ← zpow_add₀ (by norm_num), ← zpow_natCast (2 : ℝ) k]
      congr 1
    rw [mul_assoc, h3]; push_cast; ring
  have h3 : ((2 ^ 52 : ℤ) : ℝ) ≤ ((m * 2 ^ k : ℤ) : ℝ) := by
    rw [← hz]; push_cast
    linarith [mul_le_mul_of_nonneg_right h1 (by positivity : (0 : ℝ) ≤ 2 ^ 52)]
  have h4 : ((m * 2 ^ k : ℤ) : ℝ) < ((2 ^ 52 + 1 : ℤ) : ℝ) := by
    rw [← hz]
    have := mul_le_mul_of_nonneg_right h2 (by positivity : (0 : ℝ) ≤ 2 ^ 52)
    rw [add_mul, hU] at this
    push_cast; linarith
  have h5 : m * 2 ^ k = 2 ^ 52 := by
    have a1 : (2 ^ 52 : ℤ) ≤ m * 2 ^ k := by exact_mod_cast h3
    have a2 : m * 2 ^ k < 2 ^ 52 + 1 := by exact_mod_cast h4
    omega
  rw [h5] at hz
  push_cast at hz
  exact mul_right_cancel₀ (by positivity : (2 : ℝ) ^ 52 ≠ 0) (by rw [hz]; norm_num)

/-- **An example in which the stored window is smaller than the exact one, and infeasibility does
not carry over** (RULE-LEVEL counterexample, for every nearest rounding on the grid; no code path
is claimed). Centre `1`, half-width `Δ = 2⁻⁵⁴`, a second variable fixed at `y = Δ`, the row
`x − y ≥ 1`. All data are doubles. The exact window `x ≤ 1 + Δ` contains a feasible point; the stored
window `x ≤ fl (1 + Δ)` contains none. Only this example is claimed: rounding to nearest can also
move a side outward (`nearest_side_outside`), and `WindowInward` has the window whose sides are
always rounded inward. -/
theorem window_rounds_inward {fl : ℝ → ℝ} (h : IsNearest fl) :
    let Δ := HoleModel.U / 2
    IsDyad Δ ∧ (∃ x y : ℝ, x ≤ 1 + Δ ∧ y = Δ ∧ 1 ≤ x - y) ∧
      ¬ ∃ x y : ℝ, x ≤ fl (1 + Δ) ∧ y = Δ ∧ 1 ≤ x - y := by
  intro Δ
  have hU := HoleModel.U_pos
  have hone : IsDyad 1 := by simpa using GridModel.isDyad_nat (k := 1) (by norm_num)
  have hfl : fl (1 + Δ) = 1 := by
    refine isDyad_eq_one (h _).1 ?_ ?_
    · have := h.mono (show (1 : ℝ) ≤ 1 + Δ by simp only [Δ]; linarith)
      rwa [h.exact hone] at this
    · have h1 := (h (1 + Δ)).2 1 hone
      rw [show (1 : ℝ) - (1 + Δ) = -Δ by ring, abs_neg,
        abs_of_pos (show 0 < Δ by simp only [Δ]; linarith)] at h1
      have := (abs_le.mp h1).2
      simp only [Δ] at this ⊢; linarith
  refine ⟨?_, ⟨1 + Δ, Δ, le_rfl, rfl, by linarith⟩, ?_⟩
  · refine ⟨1, -54, by norm_num, by norm_num, ?_⟩
    simp only [Δ, HoleModel.U_eq]
    norm_num
  · rintro ⟨x, y, h1, rfl, h2⟩
    rw [hfl] at h1
    simp only [Δ] at h2
    linarith

end QpKernelProofs
