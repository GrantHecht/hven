import GlobalizationProofs.SqpEndCheck

/-!
# What the first-order test says of a point that passes

A solve calls a point optimal if it passes the first-order test. The code is `measure_kkt` and
`bound_price_product` (`src/sqp/sqp_solver.cpp`, `include/hven/detail/sqp/sqp_solver_impl.h`): the
largest residual of the gradient of the Lagrangian, the violation, the product of price and slack of
each inequality row, the product of price and distance of each active bound, and the size of a price
of the wrong sign.

* `slope_one`: one variable: its part of the slope is at most what the test reads.
* `optimal_first_order`: **a point that passes has no feasible direction of descent beyond the
  limits**: along every step `d` that meets the linearized rows and the bounds the objective falls
  to first order by at most the limit of the gradient times `|d|₁`, the limit of the products times
  the number of prices, and the violation times the sum of the prices of the equality rows.
  `value_of_slope`: for a convex problem this bounds the distance to the best value.
* `cut_moves`, `priced_move`: what the prices of the wrong sign change when they are set to 0 in the
  result.
* `largest_is_not_the_sum`: RULE-LEVEL. The test bounds each product and not their sum:
  the number of prices cannot be left out.
* `move_can_be_worse`: LOGICAL COUNTERMODEL for a move without a comparison. Where only the products
  keep a point from passing, `try_move_onto_bounds` moves the variables onto their bounds. The moved
  point can pass and be worse in the objective and in the rows, both within the tolerance. The code
  compares them and drops such a point, so what it keeps is not worse in at least one of the two.

**Gaps.** Exact numbers: gradient, rows and products are formed in double precision, in the units of
the caller or of the solve (`product_scales`: a product has only the factor of the objective). The
prices are those of the result, which the test does not require to be small: with a large sum of the
prices the statement is weak. Nothing is said about curvature, for which see `SqpEndCheck.lean`, nor
about functions that are not smooth. With `relative_optimality_test` the limits grow with the
largest price up to fixed ceilings, and the statement is then the one with these limits. -/

namespace GlobalizationProofs.SqpFirstOrderTest

open Finset

/-- The distances `x - lo` and `up - x` of each variable, and which sides count as active. -/
structure Sides (n : Type*) where
  below : n → ℝ
  above : n → ℝ
  atLower : n → Prop
  atUpper : n → Prop

/-! ### One variable -/

section One

variable {n : Type*} (P : Sides n)

open Classical in
/-- What the sides leave of the gradient `G` of the Lagrangian: nothing where both are active, the
part of the wrong sign where one is. -/
noncomputable def left (G : ℝ) (j : n) : ℝ :=
  if P.atLower j ∧ P.atUpper j then 0
  else if P.atLower j then max 0 (-G) else if P.atUpper j then max 0 G else |G|

open Classical in
/-- Price and distance of one variable: the price of an active side that has the right sign for it.
-/
noncomputable def priced (G : ℝ) (j : n) : ℝ :=
  (if P.atLower j then max 0 G * max 0 (P.below j) else 0) +
    (if P.atUpper j then max 0 (-G) * max 0 (P.above j) else 0)

theorem slope_one {G d : ℝ} {j : n} (h1 : -P.below j ≤ d) (h2 : d ≤ P.above j) :
    -(G * d) ≤ left P G j * |d| + priced P G j := by
  have a := le_max_right (0 : ℝ) (P.below j)
  have b := le_max_right (0 : ℝ) (P.above j)
  have a' := le_max_left (0 : ℝ) (P.below j)
  have b' := le_max_left (0 : ℝ) (P.above j)
  have c := neg_abs_le d
  have c' := le_abs_self d
  by_cases hl : P.atLower j <;> by_cases hu : P.atUpper j <;> simp only [left, priced, hl, hu,
    and_self, and_true, and_false, ite_true, ite_false, zero_mul, zero_add, add_zero] <;>
    rcases le_total 0 G with h | h
  · rw [max_eq_right h, max_eq_left (neg_nonpos.2 h)]; nlinarith
  · rw [max_eq_left h, max_eq_right (neg_nonneg.2 h)]; nlinarith
  · rw [max_eq_right h, max_eq_left (neg_nonpos.2 h)]; nlinarith
  · rw [max_eq_left h, max_eq_right (neg_nonneg.2 h)]; nlinarith
  · rw [max_eq_right h, max_eq_left (neg_nonpos.2 h)]; nlinarith
  · rw [max_eq_left h, max_eq_right (neg_nonneg.2 h)]; nlinarith
  · rw [abs_of_nonneg h]; nlinarith
  · rw [abs_of_nonpos h]; nlinarith

theorem priced_nonneg (G : ℝ) (j : n) : 0 ≤ priced P G j := by
  unfold priced
  refine add_nonneg ?_ ?_ <;> split_ifs <;>
    first
    | exact mul_nonneg (le_max_left _ _) (le_max_left _ _)
    | exact le_rfl

/-- A price of at most `ε / δ` never fails the test, at any distance up to `δ`. -/
theorem small_price {G t ε δ : ℝ} (hδ : 0 < δ) (ht0 : 0 ≤ t) (ht : t ≤ δ)
    (hG : |G| ≤ ε / δ) : |G| * t ≤ ε :=
  (mul_le_mul hG ht ht0 ((abs_nonneg G).trans hG)).trans_eq (div_mul_cancel₀ ε hδ.ne')

open Classical in
/-- The largest in the test, the sum in the statement. -/
theorem sum_le_card [Fintype n] {p : n → ℝ} {ε : ℝ} (h : ∀ j, p j ≤ ε) :
    ∑ j, p j ≤ (univ.filter fun j => 0 < p j).card * ε := by
  rw [← nsmul_eq_mul, ← sum_const, ← sum_filter_add_sum_filter_not univ (fun j => 0 < p j)]
  have a : ∑ j ∈ univ.filter (fun j => 0 < p j), p j ≤ ∑ _j ∈ univ.filter (fun j => 0 < p j), ε :=
    sum_le_sum fun j _ => h j
  have b : ∑ j ∈ univ.filter (fun j => ¬ 0 < p j), p j ≤ 0 :=
    sum_nonpos fun j hj => not_lt.1 (mem_filter.1 hj).2
  linarith

end One

/-! ### A point that passes -/

section Slope

variable {n e i : Type*} [Fintype n] [Fintype e] [Fintype i] (P : Sides n)

open Classical in
/-- **The general form.** `R j` bounds the residual of variable `j`; it may differ from one to the
other, as in the caller's test of a scaled solve. The variables in `F` are left out of the test of
the products; of them only `|d j| ≤ δ` is known, which holds for a variable with equal sides that
is within `δ` of them. They add their own term. -/
theorem slope_from_test {g G d R : n → ℝ} {Ae : e → n → ℝ} {Ai : i → n → ℝ} {le ce : e → ℝ}
    {li ci : i → ℝ} {ε δ : ℝ} (F : n → Prop) (hε : 0 ≤ ε)
    (hstat : ∀ j, ¬ F j → left P (G j) j ≤ R j) (hbnd : ∀ j, ¬ F j → priced P (G j) j ≤ ε)
    (hfix : ∀ j, F j → |d j| ≤ δ) (hR : ∀ j, 0 ≤ R j)
    (hrow : ∀ k, li k * max 0 (-ci k) ≤ ε) (hli : ∀ k, 0 ≤ li k) (hce : ∀ k, |ce k| ≤ δ)
    (hG : ∀ j, G j = g j + ∑ k, le k * Ae k j + ∑ k, li k * Ai k j)
    (hbox : ∀ j, -P.below j ≤ d j ∧ d j ≤ P.above j)
    (he : ∀ k, ∑ j, Ae k j * d j + ce k = 0) (hi : ∀ k, ∑ j, Ai k j * d j + ci k ≤ 0) :
    -(∑ j, R j * |d j| + (univ.filter fun j => ¬ F j ∧ 0 < priced P (G j) j).card * ε
      + (univ.filter fun k => 0 < li k * max 0 (-ci k)).card * ε + δ * ∑ k, |le k|
      + δ * ∑ j ∈ univ.filter F, |G j|) ≤ ∑ j, g j * d j := by
  let p : n → ℝ := fun j => if F j then 0 else priced P (G j) j
  let q : n → ℝ := fun j => if F j then δ * |G j| else 0
  have hw : ∀ j, -(G j * d j) ≤ 0 * |d j| + (R j * |d j| + p j + q j) := by
    intro j
    by_cases h : F j
    · have a : -(G j * d j) ≤ |G j| * |d j| := by rw [← abs_mul]; exact neg_le_abs _
      have b := mul_le_mul_of_nonneg_left (hfix j h) (abs_nonneg (G j))
      have c := mul_nonneg (hR j) (abs_nonneg (d j))
      simp only [p, q, h, ite_true]
      linarith
    · have a := slope_one P (G := G j) (hbox j).1 (hbox j).2
      have b := mul_le_mul_of_nonneg_right (hstat j h) (abs_nonneg (d j))
      simp only [p, q, h, ite_false]
      linarith
  have key := SqpEndCheck.slope_allowance (g := g) (G := G) (d := d) (s := fun _ => 0)
    (w := fun j => R j * |d j| + p j + q j) (Ae := Ae) (Ai := Ai) (ce := ce) (le := le)
    (me := fun _ => 0) (ci := ci) (li := li) (mi := fun _ => 0) (A := fun k => ∑ j, |Ai k j|)
    (R := 0) hG hw (fun _ => le_rfl) (fun k => by rw [he k, abs_zero]) hi
    (fun k j => single_le_sum (f := fun j => |Ai k j|) (fun j _ => abs_nonneg _) (mem_univ j))
  have h1 : ∑ j, p j ≤ (univ.filter fun j => ¬ F j ∧ 0 < priced P (G j) j).card * ε := by
    have a : ∀ j, p j ≤ ε := by
      intro j
      by_cases h : F j
      · simpa [p, h] using hε
      · simpa [p, h] using hbnd j h
    have b : (univ.filter fun j => 0 < p j)
        = univ.filter fun j => ¬ F j ∧ 0 < priced P (G j) j := by
      ext j
      by_cases h : F j <;> simp [p, h]
    rw [← b]
    exact sum_le_card a
  have h2 : ∑ j, q j = δ * ∑ j ∈ univ.filter F, |G j| := by
    rw [mul_sum, sum_filter]
  have h3 : ∑ k, |le k| * (|ce k| + 0) ≤ δ * ∑ k, |le k| := by
    rw [mul_sum]
    refine sum_le_sum fun k _ => ?_
    rw [add_zero, mul_comm δ]
    exact mul_le_mul_of_nonneg_left (hce k) (abs_nonneg _)
  have h4 : ∑ k, max 0 (li k) * (max 0 (-ci k) + 0)
      ≤ (univ.filter fun k => 0 < li k * max 0 (-ci k)).card * ε := by
    refine le_trans (le_of_eq ?_) (sum_le_card hrow)
    exact sum_congr rfl fun k _ => by rw [add_zero, max_eq_right (hli k)]
  have h5 : ∑ k, max 0 (-li k) * ∑ j, |Ai k j| = 0 :=
    sum_eq_zero fun k _ => by rw [max_eq_left (neg_nonpos.2 (hli k)), zero_mul]
  rw [h5] at key
  simp only [sum_add_distrib] at key
  rw [h2] at key
  linarith

open Classical in
/-- **A point that passes**, with the limits `τ` of the gradient and `ε` of the products. Variables
with equal sides need no case of their own: at a distance `t` from them they are charged with `|G|
t`. -/
theorem optimal_first_order {g G d : n → ℝ} {Ae : e → n → ℝ} {Ai : i → n → ℝ} {le ce : e → ℝ}
    {li ci : i → ℝ} {τ ε δ : ℝ} (hτ : 0 ≤ τ) (hε : 0 ≤ ε)
    (hstat : ∀ j, left P (G j) j ≤ τ) (hbnd : ∀ j, priced P (G j) j ≤ ε)
    (hrow : ∀ k, li k * max 0 (-ci k) ≤ ε) (hli : ∀ k, 0 ≤ li k) (hce : ∀ k, |ce k| ≤ δ)
    (hG : ∀ j, G j = g j + ∑ k, le k * Ae k j + ∑ k, li k * Ai k j)
    (hbox : ∀ j, -P.below j ≤ d j ∧ d j ≤ P.above j)
    (he : ∀ k, ∑ j, Ae k j * d j + ce k = 0) (hi : ∀ k, ∑ j, Ai k j * d j + ci k ≤ 0) :
    -(τ * ∑ j, |d j| + (univ.filter fun j => 0 < priced P (G j) j).card * ε
      + (univ.filter fun k => 0 < li k * max 0 (-ci k)).card * ε + δ * ∑ k, |le k|)
      ≤ ∑ j, g j * d j := by
  have h := slope_from_test P (R := fun _ => τ) (fun _ => False) hε (fun j _ => hstat j)
    (fun j _ => hbnd j) (fun _ h => h.elim) (fun _ => hτ) hrow hli hce hG hbox he hi
  simpa [← mul_sum] using h

/-- For a convex problem the slope bounds the distance to the best value. -/
theorem value_of_slope {f fs s B : ℝ} (hconvex : f + s ≤ fs) (h : -B ≤ s) : f - fs ≤ B := by
  linarith

end Slope

/-! ### Inequality prices cut at 0 after the test -/

section Cut

variable {n i : Type*} [Fintype i]

open Classical in
/-- Each price of the wrong sign moves its entries by at most `ε`; the cut of all of them moves one
component of the gradient by at most `ε` for each of them. -/
theorem cut_moves {l a : i → ℝ} {ε : ℝ} (h : ∀ k, max 0 (-l k) * |a k| ≤ ε) :
    |∑ k, max 0 (l k) * a k - ∑ k, l k * a k| ≤ (univ.filter fun k => l k < 0).card * ε := by
  rw [← sum_sub_distrib, ← nsmul_eq_mul, ← sum_const, sum_filter]
  refine (abs_sum_le_sum_abs _ _).trans (sum_le_sum fun k _ => ?_)
  split_ifs with hk
  · have a1 : max 0 (l k) = 0 := max_eq_left hk.le
    have a2 : max 0 (-l k) = -l k := max_eq_right (neg_nonneg.2 hk.le)
    have := h k
    rw [a2] at this
    rw [a1, zero_mul, zero_sub, abs_neg, abs_mul, abs_of_neg hk]
    exact this
  · rw [max_eq_right (not_lt.1 hk), sub_self, abs_zero]

omit [Fintype i] in
/-- And a product by at most that move times `δ`. So after the cut it is at most
`ε + (number of cut prices) ε δ`, and no longer surely at most `ε`. -/
theorem priced_move (P : Sides n) {G G' δ : ℝ} {j : n} (hδ : 0 ≤ δ)
    (h1 : P.atLower j → P.below j ≤ δ) (h2 : P.atUpper j → P.above j ≤ δ) :
    priced P G' j ≤ priced P G j + |G' - G| * δ := by
  have hm := mul_nonneg (abs_nonneg (G' - G)) hδ
  have side : ∀ {a b t : ℝ}, 0 ≤ t → t ≤ δ → |b - a| = |G' - G| →
      max 0 b * t ≤ max 0 a * t + |G' - G| * δ := by
    intro a b t ht0 ht hab
    have h : max 0 b ≤ max 0 a + |G' - G| := by
      refine max_le (add_nonneg (le_max_left _ _) (abs_nonneg _)) ?_
      have := le_abs_self (b - a)
      have := le_max_right (0 : ℝ) a
      linarith
    nlinarith [mul_le_mul_of_nonneg_right h ht0, mul_le_mul_of_nonneg_left ht (abs_nonneg (G' - G))]
  have low : ∀ {t : ℝ}, 0 ≤ t → 0 ≤ max 0 G * t := fun ht => mul_nonneg (le_max_left _ _) ht
  have upp : ∀ {t : ℝ}, 0 ≤ t → 0 ≤ max 0 (-G) * t := fun ht => mul_nonneg (le_max_left _ _) ht
  have e2 : |-G' - -G| = |G' - G| := by rw [← abs_neg]; congr 1; ring
  unfold priced
  by_cases hl : P.atLower j <;> by_cases hu : P.atUpper j <;>
    simp only [hl, hu, ite_true, ite_false, add_zero, zero_add]
  · have b1 : max 0 (P.below j) ≤ δ := max_le hδ (h1 hl)
    have b2 : max 0 (P.above j) ≤ δ := max_le hδ (h2 hu)
    have c1 := le_max_left (0 : ℝ) (P.below j)
    have c2 := le_max_left (0 : ℝ) (P.above j)
    rcases le_total 0 G' with h | h
    · rw [max_eq_left (neg_nonpos.2 h), zero_mul, add_zero]
      linarith [side (a := G) (b := G') c1 b1 rfl, upp c2]
    · rw [max_eq_left h, zero_mul, zero_add]
      linarith [side (a := -G) (b := -G') c2 b2 e2, low c1]
  · exact side (le_max_left _ _) (max_le hδ (h1 hl)) rfl
  · exact side (le_max_left _ _) (max_le hδ (h2 hu)) e2
  · exact hm

end Cut

/-! ### Remarks -/

/-- The factor of the column cancels: `o` that of the objective, `c` that of the variable. -/
theorem product_scales {o c z t : ℝ} (hc : c ≠ 0) : (o * c * z) * (t / c) = o * (z * t) := by
  field_simp

/-- RULE-LEVEL: a limit of the test of the code, which reads the largest product. `n` variables at
the distance 1 from their bound with the price `ε` each: every product is at most `ε`, and the step
to the bounds falls by `n ε`. -/
theorem largest_is_not_the_sum (n : ℕ) (ε : ℝ) :
    ∃ G d : Fin n → ℝ, (∀ j, G j * 1 ≤ ε) ∧ (∀ j, -1 ≤ d j) ∧ -(∑ j, G j * d j) = n * ε :=
  ⟨fun _ => ε, fun _ => -1, fun _ => by rw [mul_one], fun _ => le_rfl, by simp⟩

/-- LOGICAL COUNTERMODEL. **The moved point can pass and be worse in the objective AND in the
rows.** One variable `0 ≤ x ≤ δ`, the objective `g x`, the row `-x = 0` with the price `l`. The only
feasible point is `x = 0`, and it is the solution. With `l = 2 g` the variable pays for its upper
side. There the residual and the product are 0 and the row is met within `δ`. -/
theorem move_can_be_worse {g δ ε : ℝ} (hg : 0 < g) (hδ : 0 < δ) (h : ε < g * δ) :
    ∃ l G : ℝ, G = g + l * -1 ∧ G < 0 ∧ ε < max 0 (-G) * (δ - 0) ∧
      max 0 (-G) * (δ - δ) = 0 ∧ |(-δ : ℝ)| ≤ δ ∧ g * 0 < g * δ ∧ |(-0 : ℝ)| < |(-δ : ℝ)| := by
  refine ⟨2 * g, -g, by ring, neg_lt_zero.2 hg, ?_, by simp, ?_, by simpa using mul_pos hg hδ, ?_⟩
  · rw [neg_neg, max_eq_right hg.le, sub_zero]; exact h
  · rw [abs_neg, abs_of_pos hδ]
  · rw [neg_zero, abs_zero, abs_neg, abs_of_pos hδ]; exact hδ

end GlobalizationProofs.SqpFirstOrderTest
