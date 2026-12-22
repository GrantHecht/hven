import QpKernelProofs.TwoSum

/-!
# The trust-region window with its sides rounded inward

A window `[c − Δ, c + Δ]` around a centre `c` is intersected with the box `[l', u']` and stored in
doubles. If its sides are rounded to nearest, a stored side can lie outside the exact window
(`nearest_side_outside`) or inside it (`window_rounds_inward`). Here the lower side is rounded up
and the upper side down, each to the next number of the grid; a side that is on the grid stays as
it is.

* `gridFloor`, `gridCeil`: the largest number of the grid that is at most `t`, the smallest that
  is at least `t` (`gridFloor_isGreatest`, `gridCeil_isLeast`).
* `window_up_inward`, `window_lo_inward`: for each side separately, the centre is inside, every real
  point inside the stored side is inside the box side and the exact window side, and every grid
  number inside the exact ones is inside the stored one.
* `window_inward_ordered`: the stored window contains the centre, so it is not empty.
* `window_inward_zero`: with `Δ = 0` the window is exactly the point `c`.
* `window_inward_feasible`: a point of the stored window is a point of the exact one; if no point of
  the stored window has a property, no point of the exact one WHOSE COORDINATES ARE ON THE GRID has
  it. `inward_excludes_reals`: for real points this is false.
* `gridFloor_add`, `gridCeil_sub`: how to compute the sides, if none of the six operations of
  TwoSum overflows. With `(s, e) = TwoSum(c, Δ)`, the upper side is `s` if `0 ≤ e`, else the grid
  number before `s`; the lower side is the mirror image.
* `gridFloor_add_over`, `gridCeil_sub_over`: the sides if `s` is finite and the step `s − c` of
  TwoSum overflows: the grid number before `s`, or after it.
* `window_up_over`, `window_lo_over`: the sides if the sum itself overflows: the largest finite
  double `Ω`, or `−Ω`, in the place of the rounded sum.

**The grid** is that of `TwoSum`: the finite doubles, subnormals included, without the upper limit
on the exponent. **The model has real numbers and a rounding that never overflows, so a finite
error term `e` is an assumption of `gridFloor_add` and `gridCeil_sub`, not a result.** In a
program `e` can fail to be a number although `s` is finite. No code is claimed to compute the
window in this way.

**Which cases are covered**, for finite doubles `c` and `Δ ≥ 0` (an infinite `Δ` is `window_inf`).
`Ω` is the largest finite double. The upper side; the lower one is the mirror image.
* No operation overflows: `gridFloor_add`.
* `s` is finite and `s − c` overflows. Then `e` is not a number. `gridFloor_add_over` says that
  the side is the grid number before `s`. So a program has to write the side as "`s` if `e ≥ 0`,
  else the number before `s`"; an `e` that is not a number then takes the second branch. The form
  "the number before `s` if `e < 0`, else `s`" returns `s`, which lies outside the exact window.
  For the lower side: "`s` if `e ≤ 0`, else the number after `s`".
* `c + Δ` overflows: `window_up_over`, under the hypothesis `Ω ≤ c + Δ`. That the rounded sum
  overflows only then is not part of the model.

**No other step of TwoSum overflows if `s` and `s − c` do not.** This is an argument on paper, not
a theorem, for rounding to nearest with ties to even. There a finite result has an error of at
most `2⁹⁷⁰`, and a result overflows only from `Ω + 2⁹⁷⁰` on. Let `η₀` and `η₁` be the errors of
`s` and of `b' = fl (s − c)`. Then `s − b' = c − η₁`. If `|c| = Ω`, then `|Δ| ≤ |c|`, so `s − c`
is on the grid and `η₁ = 0`; else `|c| ≤ Ω − 2⁹⁷¹`. In both cases `|s − b'| < Ω + 2⁹⁷⁰`, and its
rounded value differs from `c` by at most `2⁹⁷¹`. The step `Δ − b' = −(η₀ + η₁)` is at most `2⁹⁷¹`
in size, and so are the two terms of the last sum. The same argument shows when `s − c = Δ + η₀`
overflows: only for `Δ = Ω`, because else `Δ ≤ Ω − 2⁹⁷¹`, and only for `c < 0`, because for `c ≥
0` a finite `s` is at most `Ω` and `s − c ≤ Ω`.
-/

namespace QpKernelProofs

/-! ### The next grid number below and above a real -/

theorem exists_gridFloor (t : ℝ) : ∃ y, IsGreatest {z | IsDyad z ∧ z ≤ t} y := by
  have hd := dUnit_pos
  obtain ⟨k, hk⟩ := pow_unbounded_of_one_lt (-t / dUnit) (one_lt_two : (1 : ℝ) < 2)
  have h0 : TwoSumInt.Rep 53 (-2 ^ k) := ⟨-1, k, by norm_num, by ring⟩
  obtain ⟨n, ⟨hn, hnt⟩, hmax⟩ := Int.exists_greatest_of_bdd
    (P := fun n : ℤ => TwoSumInt.Rep 53 n ∧ (n : ℝ) * dUnit ≤ t)
    ⟨⌊t / dUnit⌋, fun n hn => Int.le_floor.mpr ((le_div_iff₀ hd).mpr hn.2)⟩
    ⟨-2 ^ k, h0, by
      rw [div_lt_iff₀ hd] at hk
      push_cast; linarith⟩
  refine ⟨n * dUnit, ⟨isDyad_iff.mpr ⟨n, hn, rfl⟩, hnt⟩, ?_⟩
  rintro z ⟨hz, hzt⟩
  obtain ⟨m, hm, rfl⟩ := isDyad_iff.mp hz
  exact mul_le_mul_of_nonneg_right (by exact_mod_cast hmax m ⟨hm, hzt⟩) hd.le

/-- The largest number of the grid that is at most `t`. -/
noncomputable def gridFloor (t : ℝ) : ℝ := (exists_gridFloor t).choose

/-- The smallest number of the grid that is at least `t`. -/
noncomputable def gridCeil (t : ℝ) : ℝ := -gridFloor (-t)

theorem gridFloor_isGreatest (t : ℝ) : IsGreatest {z | IsDyad z ∧ z ≤ t} (gridFloor t) :=
  (exists_gridFloor t).choose_spec

theorem gridCeil_isLeast (t : ℝ) : IsLeast {z | IsDyad z ∧ t ≤ z} (gridCeil t) := by
  obtain ⟨⟨h1, h2⟩, h3⟩ := gridFloor_isGreatest (-t)
  refine ⟨⟨h1.neg, by unfold gridCeil; linarith⟩, ?_⟩
  rintro z ⟨hz, hzt⟩
  have := h3 ⟨hz.neg, neg_le_neg hzt⟩
  unfold gridCeil; linarith

/-- A number of the grid is not moved. -/
theorem gridFloor_exact {t : ℝ} (ht : IsDyad t) : gridFloor t = t :=
  (gridFloor_isGreatest t).unique ⟨⟨ht, le_rfl⟩, fun _ hz => hz.2⟩

/-- A number of the grid is not moved. -/
theorem gridCeil_exact {t : ℝ} (ht : IsDyad t) : gridCeil t = t :=
  (gridCeil_isLeast t).unique ⟨⟨ht, le_rfl⟩, fun _ hz => hz.2⟩

/-! ### The window -/

/-- **The upper side, rounded inward.** Box side `u'` (possibly infinite), centre `c` on the grid
and not above it, half-width `Δ ≥ 0`; the stored side is `min u' ⌊c + Δ⌋`. (1) The centre is not
above it. (2) Every real point not above it is above neither `u'` nor `c + Δ`. (3) Every grid
number that is above neither `u'` nor `c + Δ` is not above it. -/
theorem window_up_inward {u' : EReal} {c Δ : ℝ} (hc : IsDyad c) (hu : (c : EReal) ≤ u')
    (hΔ : 0 ≤ Δ) :
    (c : EReal) ≤ min u' (gridFloor (c + Δ) : EReal) ∧
      (∀ x : ℝ, (x : EReal) ≤ min u' (gridFloor (c + Δ) : EReal) → (x : EReal) ≤ u' ∧ x ≤ c + Δ) ∧
      ∀ z : ℝ, IsDyad z → (z : EReal) ≤ u' → z ≤ c + Δ →
        (z : EReal) ≤ min u' (gridFloor (c + Δ) : EReal) := by
  obtain ⟨⟨-, h1⟩, h2⟩ := gridFloor_isGreatest (c + Δ)
  refine ⟨le_min hu (EReal.coe_le_coe_iff.mpr (h2 ⟨hc, by linarith⟩)), fun x hx => ?_,
    fun z hz h3 h4 => le_min h3 (EReal.coe_le_coe_iff.mpr (h2 ⟨hz, h4⟩))⟩
  obtain ⟨h3, h4⟩ := le_min_iff.mp hx
  exact ⟨h3, (EReal.coe_le_coe_iff.mp h4).trans h1⟩

/-- **The lower side, rounded inward**: the mirror image of `window_up_inward`, with the stored side
`max l' ⌈c − Δ⌉`. -/
theorem window_lo_inward {l' : EReal} {c Δ : ℝ} (hc : IsDyad c) (hl : l' ≤ (c : EReal))
    (hΔ : 0 ≤ Δ) :
    max l' (gridCeil (c - Δ) : EReal) ≤ (c : EReal) ∧
      (∀ x : ℝ, max l' (gridCeil (c - Δ) : EReal) ≤ (x : EReal) → l' ≤ (x : EReal) ∧ c - Δ ≤ x) ∧
      ∀ z : ℝ, IsDyad z → l' ≤ (z : EReal) → c - Δ ≤ z →
        max l' (gridCeil (c - Δ) : EReal) ≤ (z : EReal) := by
  obtain ⟨⟨-, h1⟩, h2⟩ := gridCeil_isLeast (c - Δ)
  refine ⟨max_le hl (EReal.coe_le_coe_iff.mpr (h2 ⟨hc, by linarith⟩)), fun x hx => ?_,
    fun z hz h3 h4 => max_le h3 (EReal.coe_le_coe_iff.mpr (h2 ⟨hz, h4⟩))⟩
  obtain ⟨h3, h4⟩ := max_le_iff.mp hx
  exact ⟨h3, h1.trans (EReal.coe_le_coe_iff.mp h4)⟩

/-- **The stored window is never empty**: for a centre on the grid and in the box, it is ordered. -/
theorem window_inward_ordered {l' u' : EReal} {c Δ : ℝ} (hc : IsDyad c) (hl : l' ≤ (c : EReal))
    (hu : (c : EReal) ≤ u') (hΔ : 0 ≤ Δ) :
    max l' (gridCeil (c - Δ) : EReal) ≤ min u' (gridFloor (c + Δ) : EReal) :=
  (window_lo_inward hc hl hΔ).1.trans (window_up_inward hc hu hΔ).1

/-- **Half-width `0`**: both stored sides are exactly the centre. -/
theorem window_inward_zero {l' u' : EReal} {c : ℝ} (hc : IsDyad c) (hl : l' ≤ (c : EReal))
    (hu : (c : EReal) ≤ u') :
    max l' (gridCeil (c - 0) : EReal) = c ∧ min u' (gridFloor (c + 0) : EReal) = c := by
  rw [sub_zero, add_zero, gridCeil_exact hc, gridFloor_exact hc]
  exact ⟨max_eq_right hl, min_eq_right hu⟩

/-- **What feasibility in the stored window says about the exact one**, for any property `P` of
points (rows, for example) and a window for each coordinate. A point of the stored window with `P`
lies in the box and in the exact window. If no point of the stored window has `P`, then no point
of the exact window whose coordinates are all on the grid has it. -/
theorem window_inward_feasible {ι : Type*} (P : (ι → ℝ) → Prop) {l' u' : ι → EReal} {c Δ : ι → ℝ}
    (hc : ∀ i, IsDyad (c i)) (hl : ∀ i, l' i ≤ (c i : EReal)) (hu : ∀ i, (c i : EReal) ≤ u' i)
    (hΔ : ∀ i, 0 ≤ Δ i) :
    let Stored := fun x : ι → ℝ => ∀ i, max (l' i) (gridCeil (c i - Δ i) : EReal) ≤ (x i : EReal) ∧
      (x i : EReal) ≤ min (u' i) (gridFloor (c i + Δ i) : EReal)
    let Exact := fun x : ι → ℝ => ∀ i, (l' i ≤ (x i : EReal) ∧ (x i : EReal) ≤ u' i) ∧
      c i - Δ i ≤ x i ∧ x i ≤ c i + Δ i
    (∀ x, Stored x → P x → Exact x ∧ P x) ∧
      ((¬ ∃ x, Stored x ∧ P x) → ¬ ∃ x, (∀ i, IsDyad (x i)) ∧ Exact x ∧ P x) := by
  intro Stored Exact
  refine ⟨fun x hx hP => ⟨fun i => ?_, hP⟩, fun hno => ?_⟩
  · obtain ⟨h1, h2⟩ := (window_lo_inward (hc i) (hl i) (hΔ i)).2.1 _ (hx i).1
    obtain ⟨h3, h4⟩ := (window_up_inward (hc i) (hu i) (hΔ i)).2.1 _ (hx i).2
    exact ⟨⟨h1, h3⟩, h2, h4⟩
  · rintro ⟨x, hx, hE, hP⟩
    exact hno ⟨x, fun i => ⟨(window_lo_inward (hc i) (hl i) (hΔ i)).2.2 _ (hx i) (hE i).1.1
      (hE i).2.1, (window_up_inward (hc i) (hu i) (hΔ i)).2.2 _ (hx i) (hE i).1.2 (hE i).2.2⟩, hP⟩

/-! ### The sides if the sum overflows -/

/-- **The upper side if the sum overflows**: `Ω`, the largest finite double, in the place of the
rounded sum. If `c + Δ` is at least `Ω`, the three parts of `window_up_inward` hold for `min u' Ω`,
the last one for every number that is at most `Ω`, so for every finite double. That the rounded sum
overflows only if `c + Δ` is at least `Ω` is not part of the model. -/
theorem window_up_over {u' : EReal} {c Δ Ω : ℝ} (hc : c ≤ Ω) (hu : (c : EReal) ≤ u')
    (ho : Ω ≤ c + Δ) :
    (c : EReal) ≤ min u' (Ω : EReal) ∧
      (∀ x : ℝ, (x : EReal) ≤ min u' (Ω : EReal) → (x : EReal) ≤ u' ∧ x ≤ c + Δ) ∧
      ∀ z : ℝ, z ≤ Ω → (z : EReal) ≤ u' → (z : EReal) ≤ min u' (Ω : EReal) := by
  refine ⟨le_min hu (EReal.coe_le_coe_iff.mpr hc), fun x hx => ?_,
    fun z hz h => le_min h (EReal.coe_le_coe_iff.mpr hz)⟩
  obtain ⟨h1, h2⟩ := le_min_iff.mp hx
  exact ⟨h1, (EReal.coe_le_coe_iff.mp h2).trans ho⟩

/-- **The lower side if the sum overflows**: the mirror image of `window_up_over`, with `−Ω` in the
place of the rounded sum, if `c − Δ` is at most `−Ω`. -/
theorem window_lo_over {l' : EReal} {c Δ Ω : ℝ} (hc : -Ω ≤ c) (hl : l' ≤ (c : EReal))
    (ho : c - Δ ≤ -Ω) :
    max l' ((-Ω : ℝ) : EReal) ≤ (c : EReal) ∧
      (∀ x : ℝ, max l' ((-Ω : ℝ) : EReal) ≤ (x : EReal) → l' ≤ (x : EReal) ∧ c - Δ ≤ x) ∧
      ∀ z : ℝ, -Ω ≤ z → l' ≤ (z : EReal) → max l' ((-Ω : ℝ) : EReal) ≤ (z : EReal) := by
  refine ⟨max_le hl (EReal.coe_le_coe_iff.mpr hc), fun x hx => ?_,
    fun z hz h => max_le h (EReal.coe_le_coe_iff.mpr hz)⟩
  obtain ⟨h1, h2⟩ := max_le_iff.mp hx
  exact ⟨h1, ho.trans (EReal.coe_le_coe_iff.mp h2)⟩

/-! ### How to compute the sides -/

/-- If a nearest number to `t` is not above `t`, it is the largest one that is not above. -/
theorem gridFloor_of_nearest_le {fl : ℝ → ℝ} (h : IsNearest fl) {t : ℝ} (hle : fl t ≤ t) :
    gridFloor t = fl t := by
  refine (gridFloor_isGreatest t).unique ⟨⟨(h t).1, hle⟩, ?_⟩
  rintro z ⟨hz, hzt⟩
  have := (h t).2 z hz
  rw [abs_of_nonpos (by linarith), abs_of_nonpos (by linarith)] at this
  linarith

/-- If it is above `t`, the largest number not above `t` is the one just before it. -/
theorem gridFloor_of_nearest_gt {fl : ℝ → ℝ} (h : IsNearest fl) {t : ℝ} (hgt : t < fl t) :
    IsGreatest {z | IsDyad z ∧ z < fl t} (gridFloor t) := by
  obtain ⟨⟨h1, h2⟩, h3⟩ := gridFloor_isGreatest t
  refine ⟨⟨h1, h2.trans_lt hgt⟩, ?_⟩
  rintro z ⟨hz, hzs⟩
  refine h3 ⟨hz, ?_⟩
  by_contra hc
  have hc := not_le.mp hc
  have := (h t).2 z hz
  rw [abs_of_pos (by linarith), abs_of_pos (by linarith)] at this
  linarith

/-- **The upper side from TwoSum.** With `(s, e) = TwoSum(c, Δ)`, for any nearest rounding:
`⌊c + Δ⌋` is `s` if `0 ≤ e`, and the largest grid number below `s` if `e < 0`. -/
theorem gridFloor_add {fl : ℝ → ℝ} (h : IsNearest fl) {c Δ : ℝ} (hc : IsDyad c) (hΔ : IsDyad Δ) :
    (0 ≤ twoSumE fl c Δ → gridFloor (c + Δ) = twoSumS fl c Δ) ∧
      (twoSumE fl c Δ < 0 →
        IsGreatest {z | IsDyad z ∧ z < twoSumS fl c Δ} (gridFloor (c + Δ))) := by
  have h1 := twoSum_exact h hc hΔ
  refine ⟨fun he => gridFloor_of_nearest_le h ?_, fun he => gridFloor_of_nearest_gt h ?_⟩ <;>
    change _ + _ = _ at h1 <;> unfold twoSumS at h1 <;> linarith

/-- **The lower side from TwoSum.** With `(s, e) = TwoSum(c, −Δ)`: `⌈c − Δ⌉` is `s` if `e ≤ 0`,
and the smallest grid number above `s` if `0 < e`. -/
theorem gridCeil_sub {fl : ℝ → ℝ} (h : IsNearest fl) {c Δ : ℝ} (hc : IsDyad c) (hΔ : IsDyad Δ) :
    (twoSumE fl c (-Δ) ≤ 0 → gridCeil (c - Δ) = twoSumS fl c (-Δ)) ∧
      (0 < twoSumE fl c (-Δ) →
        IsLeast {z | IsDyad z ∧ twoSumS fl c (-Δ) < z} (gridCeil (c - Δ))) := by
  have h1 := twoSum_exact h hc hΔ.neg
  obtain ⟨⟨h2, h3⟩, h4⟩ := gridCeil_isLeast (c - Δ)
  have hn : ∀ z, IsDyad z → |twoSumS fl c (-Δ) - (c - Δ)| ≤ |z - (c - Δ)| := (h (c + -Δ)).2
  constructor
  · intro he
    refine (gridCeil_isLeast _).unique ⟨⟨(h _).1, by linarith⟩, ?_⟩
    rintro z ⟨hz, hzt⟩
    have := hn z hz
    rw [abs_of_nonneg (by linarith), abs_of_nonneg (by linarith)] at this
    linarith
  · intro he
    refine ⟨⟨h2, by linarith⟩, ?_⟩
    rintro z ⟨hz, hzs⟩
    refine h4 ⟨hz, ?_⟩
    by_contra hc'
    have hc' := not_le.mp hc'
    have := hn z hz
    rw [abs_of_neg (by linarith), abs_of_neg (by linarith)] at this
    linarith

/-- If a nearest number to `t` is below `t`, the smallest number not below `t` is the one just after
it. -/
theorem gridCeil_of_nearest_lt {fl : ℝ → ℝ} (h : IsNearest fl) {t : ℝ} (hlt : fl t < t) :
    IsLeast {z | IsDyad z ∧ fl t < z} (gridCeil t) := by
  obtain ⟨⟨h1, h2⟩, h3⟩ := gridCeil_isLeast t
  refine ⟨⟨h1, hlt.trans_le h2⟩, ?_⟩
  rintro z ⟨hz, hzs⟩
  refine h3 ⟨hz, ?_⟩
  by_contra hc
  have hc := not_le.mp hc
  have := (h t).2 z hz
  rw [abs_of_neg (by linarith), abs_of_neg (by linarith)] at this
  linarith

/-- **The upper side if the step `s − c` of TwoSum overflows.** `s = fl (c + Δ)` for any nearest
rounding, `Δ ≤ Ω` and `s − c > Ω`. Then `s` is above `c + Δ`, and `⌊c + Δ⌋` is the largest grid
number below `s`. What it stands for: `Ω` is the largest finite double, so `Δ ≤ Ω` always holds, and
in a program with a finite `s` the step `s − c` overflows upward only if `s − c > Ω`; the error term
`e` is then not a number, and "`s` if `e ≥ 0`, else the number before `s`" takes the second branch.
This theorem says that this branch is right. That `s − c` overflows only then, and what `e` becomes,
are not part of the model. -/
theorem gridFloor_add_over {fl : ℝ → ℝ} (h : IsNearest fl) {c Δ Ω : ℝ} (hΔ : Δ ≤ Ω)
    (ho : Ω < twoSumS fl c Δ - c) :
    c + Δ < twoSumS fl c Δ ∧
      IsGreatest {z | IsDyad z ∧ z < twoSumS fl c Δ} (gridFloor (c + Δ)) :=
  have hgt : c + Δ < twoSumS fl c Δ := by linarith
  ⟨hgt, gridFloor_of_nearest_gt h hgt⟩

/-- **The lower side if the step `s − c` of TwoSum overflows**: the mirror image of
`gridFloor_add_over`, with `s = fl (c − Δ)` and `s − c < −Ω`. `⌈c − Δ⌉` is the smallest grid number
above `s`, as "`s` if `e ≤ 0`, else the number after `s`" gives it when `e` is not a number. -/
theorem gridCeil_sub_over {fl : ℝ → ℝ} (h : IsNearest fl) {c Δ Ω : ℝ} (hΔ : Δ ≤ Ω)
    (ho : twoSumS fl c (-Δ) - c < -Ω) :
    twoSumS fl c (-Δ) < c - Δ ∧
      IsLeast {z | IsDyad z ∧ twoSumS fl c (-Δ) < z} (gridCeil (c - Δ)) :=
  have hlt : twoSumS fl c (-Δ) < c - Δ := by linarith
  ⟨hlt, gridCeil_of_nearest_lt h hlt⟩

/-! ### Two examples: why nearest rounding does not do, and why only grid points carry over -/

/-- There is no grid number strictly between `1` and `1 + 2⁻⁵²`. -/
theorem isDyad_gap {z : ℝ} (hz : IsDyad z) (h1 : 1 < z) : 1 + 2 * HoleModel.U ≤ z := by
  obtain ⟨m, e, hm, _, rfl⟩ := hz
  have hU := GridModel.U_mul_pow'
  have hm' : (m : ℝ) < 2 ^ 53 := by exact_mod_cast (le_abs_self m).trans_lt hm
  have h5 : (0 : ℝ) < 2 ^ e := by positivity
  have he : -52 ≤ e := by
    by_contra hlt
    have h3 : (2 : ℝ) ^ e ≤ 2 ^ (-53 : ℤ) := zpow_le_zpow_right₀ (by norm_num) (by omega)
    have h4 : (2 : ℝ) ^ (-53 : ℤ) = 1 / 2 ^ 53 := by norm_num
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
  have hp : (0 : ℝ) < 2 ^ 52 := by positivity
  have h3 : ((2 ^ 52 : ℤ) : ℝ) < ((m * 2 ^ k : ℤ) : ℝ) := by
    rw [← hz]; push_cast
    linarith [mul_lt_mul_of_pos_right h1 hp]
  have h4 : ((2 ^ 52 + 1 : ℤ) : ℝ) ≤ ((m * 2 ^ k : ℤ) : ℝ) := by
    have h3 : (2 ^ 52 : ℤ) < m * 2 ^ k := by exact_mod_cast h3
    exact_mod_cast h3
  rw [← hz] at h4
  push_cast at h4
  refine le_of_mul_le_mul_right ?_ hp
  linarith

/-- **Rounding to nearest can put the stored side outside the exact window** (RULE-LEVEL, for every
nearest rounding on the grid): centre `1`, half-width `Δ = 1.5·2⁻⁵³`. The nearest sum is `1 + 2⁻⁵²`,
above `1 + Δ`; rounded inward the side is `1`. -/
theorem nearest_side_outside {fl : ℝ → ℝ} (h : IsNearest fl) :
    let Δ := 3 / 2 * HoleModel.U
    IsDyad Δ ∧ fl (1 + Δ) = 1 + 2 * HoleModel.U ∧ 1 + Δ < fl (1 + Δ) ∧ gridFloor (1 + Δ) = 1 := by
  intro Δ
  have hU := HoleModel.U_pos
  have hone : IsDyad 1 := by simpa using GridModel.isDyad_nat (k := 1) (by norm_num)
  have h2 : IsDyad (1 + 2 * HoleModel.U) := by
    refine ⟨2 ^ 52 + 1, -52, by norm_num, by norm_num, ?_⟩
    simp only [HoleModel.U_eq]; norm_num
  have hs : fl (1 + Δ) = 1 + 2 * HoleModel.U := by
    have h3 := (h (1 + Δ)).2 _ h2
    rw [show 1 + 2 * HoleModel.U - (1 + Δ) = HoleModel.U / 2 by simp only [Δ]; ring,
      abs_of_pos (by linarith : 0 < HoleModel.U / 2)] at h3
    obtain ⟨h4, h5⟩ := abs_le.mp h3
    simp only [Δ] at h4 h5
    have h6 := isDyad_gap (h (1 + Δ)).1 (by simp only [Δ]; linarith)
    simp only [Δ] at h6 ⊢
    linarith
  refine ⟨⟨3, -54, by norm_num, by norm_num, ?_⟩, hs, ?_, ?_⟩
  · simp only [Δ, HoleModel.U_eq]; norm_num
  · rw [hs]; simp only [Δ]; linarith
  · obtain ⟨⟨h1, h3⟩, h4⟩ := gridFloor_isGreatest (1 + Δ)
    refine le_antisymm (not_lt.mp fun hc => ?_) (h4 ⟨hone, by simp only [Δ]; linarith⟩)
    have := isDyad_gap h1 hc
    simp only [Δ] at this h3
    linarith

/-- **For real points infeasibility does not carry over, also with inward rounding** (RULE-LEVEL):
the data of `window_rounds_inward`. The exact window contains a feasible point, the stored one
none. -/
theorem inward_excludes_reals :
    let Δ := HoleModel.U / 2
    IsDyad Δ ∧ (∃ x y : ℝ, x ≤ 1 + Δ ∧ y = Δ ∧ 1 ≤ x - y) ∧
      ¬ ∃ x y : ℝ, x ≤ gridFloor (1 + Δ) ∧ y = Δ ∧ 1 ≤ x - y := by
  intro Δ
  have hU := HoleModel.U_pos
  obtain ⟨hD, hE, -⟩ := window_rounds_inward GridModel.pick_nearest
  have hone : IsDyad 1 := by simpa using GridModel.isDyad_nat (k := 1) (by norm_num)
  obtain ⟨⟨h1, h2⟩, h3⟩ := gridFloor_isGreatest (1 + Δ)
  have hf : gridFloor (1 + Δ) = 1 :=
    isDyad_eq_one h1 (h3 ⟨hone, by simp only [Δ]; linarith⟩) (h2.trans (by simp only [Δ]; linarith))
  refine ⟨hD, hE, ?_⟩
  rintro ⟨x, y, h4, rfl, h5⟩
  rw [hf] at h4
  simp only [Δ] at h5
  linarith

end QpKernelProofs
