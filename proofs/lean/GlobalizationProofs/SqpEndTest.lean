import Mathlib

/-!
# The relative test behind the word "infeasible"

The code is `relative_end_test` (`src/sqp/globalization/relative_end_test.cpp`), asked by
`infeasible_exit_fault` and, with the rows' second derivatives, by the last test before the word
(`src/sqp/sqp_solver.cpp`). A restoration phase minimizes the sum of the row violations over the
bounds and stops at `x` with row prices `y`. With `g = Jᵀy`, `M = ∑ (y c - tol |y|)` and
`F = ∑ |g| r`, where `r` is a length `R` cut at the bound to which the violation falls, the test is
`0 < M` and `F ≤ θ M`, `θ = 1e-6`.

* `no_point_near`: if the priced inequality rows are convex and the priced equality rows affine, no
  point of the box that meets every row to the tolerance is nearer to `x` than `R / θ` in every
  component. The code takes `R j = max (1 / d j) |x j|` in the units of the solve, `d j` the factor
  of the column: that is `max 1 |x j|` in the units of the CALLER. Every `R ≥ 0` is allowed here.
* `end_test`: the form with bound prices, which the code does not use; `wrong_sign` and
  `near_bound` show what it would have to know about them.
* `end_test_total`, `end_test_rounded`: what a rounded test has to allow for. Errors of the rows'
  values are taken off `M`, errors of the slope are added to `F`.
* `reach_le_codeReach`: the length of the code, which asks the rounded slope and lets it fall to
  either side within its error, is at least the one that the theorem needs.
* `curvature_le_diagonal`, `quad_terms_le`, `priced_rounding_le`: the allowance for a square that is
  written out. For priced rows that are convex and at most quadratic and evaluated with an error of
  at most `ε` times the sum of the sizes of their terms, `3 ε` times the sums that the code forms
  covers the error of `M`. The code has `2^-43 = 1024 u`, so `ε = 341 u` is covered.
* `no_point_near_code`: all of it together.
* `miss_nonpos_of_meets`: the test never passes at a point that meets the rows.
* The last section shows by examples that these hypotheses are needed: `0 ≤ y` on the inequality
  rows, the convexity of the priced inequality rows, `θ < 1`; for the form with bound prices also
  their sign and that `x` stands on a priced bound; and for the rounded test that the allowance of
  the slope is added and not taken off. There is no example for `0 ≤ R`, for the priced equality
  rows being affine, or for `v` within the bounds.

**Gaps.** The sums `M`, `F` and the allowances are formed in double precision; here they are exact
sums of rounded values, and the rounding of the summation itself is not bounded. The allowances are
formed with the rounded `c` and `J`: that is a relative error of order `u` in terms that are
themselves of order `u`, and `1024 > 3 · 341` leaves room for it. That a row is convex, or
quadratic, is not tested by the code; for other rows the statement is about the linearized rows, and
the allowance is an estimate. The test is not asked with the second derivatives if the Hessian is a
quasi-Newton matrix. -/

namespace GlobalizationProofs.SqpEndTest

open Finset

variable {ι κ : Type*} [Fintype ι] [Fintype κ]

/-- `v` lies within the bounds; `none` is an absent side. -/
def InBox (lo up : κ → Option ℝ) (v : κ → ℝ) : Prop :=
  ∀ j, (∀ l ∈ lo j, l ≤ v j) ∧ ∀ u ∈ up j, v j ≤ u

/-- Every row holds to the tolerance: `|c| ≤ tol` on equality rows, `c ≤ tol` on the others. -/
def Meets (isEq : ι → Prop) (tol : ℝ) (c : ι → ℝ) : Prop :=
  ∀ i, (isEq i → |c i| ≤ tol) ∧ (¬isEq i → c i ≤ tol)

/-- `M`: the priced violation, with the tolerance taken off each row. -/
def miss (tol : ℝ) (y c : ι → ℝ) : ℝ := ∑ i, (y i * c i - tol * |y i|)

/-- The slope of the priced rows less the bound prices. -/
def slope (J : ι → κ → ℝ) (y : ι → ℝ) (z : κ → ℝ) (j : κ) : ℝ := ∑ i, y i * J i j - z j

/-- The length `R`, cut at a bound that stands at distance `d`; no bound, no cut. -/
def cut (R : ℝ) : Option ℝ → ℝ
  | none => R
  | some d => min R (max 0 d)

/-- The length for a component with slope `g`: the violation falls against the sign of `g`. -/
noncomputable def reach (R x g : ℝ) (lo up : Option ℝ) : ℝ :=
  if 0 < g then cut R (lo.map (x - ·)) else cut R (up.map (· - x))

/-- `F`: what the slope can win within the lengths. -/
noncomputable def fall (R x g : κ → ℝ) (lo up : κ → Option ℝ) : ℝ :=
  ∑ j, |g j| * reach (R j) (x j) (g j) (lo j) (up j)

theorem cut_nonneg {R : ℝ} (hR : 0 ≤ R) (d : Option ℝ) : 0 ≤ cut R d := by
  cases d <;> simp [cut, hR]

theorem reach_nonneg {R : ℝ} (hR : 0 ≤ R) (x g : ℝ) (lo up : Option ℝ) :
    0 ≤ reach R x g lo up := by
  unfold reach
  split_ifs <;> exact cut_nonneg hR _

/-- A length that was cut is at least the way to the bound. -/
theorem le_cut {R t : ℝ} {d : Option ℝ} (h : cut R d ≠ R) (ht : ∀ e ∈ d, t ≤ e) :
    t ≤ cut R d := by
  cases d with
  | none => exact absurd rfl h
  | some e =>
    have h1 : ¬R ≤ max 0 e := fun h2 => h (min_eq_left h2)
    have h2 : cut R (some e) = max 0 e := min_eq_right (not_le.1 h1).le
    rw [h2]
    exact (ht e rfl).trans (le_max_right _ _)

/-- Where the length was cut, a point within the bounds wins at most `|g| r`. -/
theorem win_le_of_cut {R x g w : ℝ} {lo up : Option ℝ} (hlo : ∀ l ∈ lo, l ≤ w)
    (hup : ∀ u ∈ up, w ≤ u) (h : reach R x g lo up ≠ R) :
    -(g * (w - x)) ≤ |g| * reach R x g lo up := by
  unfold reach at h ⊢
  split_ifs at h ⊢ with hg
  · have h1 : x - w ≤ cut R (lo.map (x - ·)) := by
      refine le_cut h fun e he => ?_
      obtain ⟨l, hl, rfl⟩ := Option.mem_map.1 he
      linarith [hlo l hl]
    rw [abs_of_pos hg]
    nlinarith [mul_le_mul_of_nonneg_left h1 hg.le]
  · have h1 : w - x ≤ cut R (up.map (· - x)) := by
      refine le_cut h fun e he => ?_
      obtain ⟨u, hu, rfl⟩ := Option.mem_map.1 he
      linarith [hup u hu]
    rw [abs_of_nonpos (not_lt.1 hg)]
    nlinarith [mul_le_mul_of_nonneg_left h1 (neg_nonneg.2 (not_lt.1 hg))]

/-- **The distance bound, without rows.** If going from `x` to `v` in the box wins at least `M`
against the slope `g`, and the test holds, then some component of `v` whose length was not cut is
at least `R / θ` away from `x`, on the side to which the violation falls. -/
theorem far_of_win {R x g v : κ → ℝ} {lo up : κ → Option ℝ} {M θ : ℝ} (hR : ∀ j, 0 ≤ R j)
    (hθ : 0 < θ) (hθ1 : θ < 1) (hv : InBox lo up v) (hM : 0 < M)
    (hF : fall R x g lo up ≤ θ * M) (hwin : M ≤ -∑ j, g j * (v j - x j)) :
    ∃ j, reach (R j) (x j) (g j) (lo j) (up j) = R j ∧ g j * (v j - x j) < 0 ∧
      R j / θ ≤ |v j - x j| := by
  by_contra hno
  push Not at hno
  have key : ∀ j, -(g j * (v j - x j)) ≤
      |g j| * reach (R j) (x j) (g j) (lo j) (up j) / θ ∧ (0 < -(g j * (v j - x j)) →
        -(g j * (v j - x j)) < |g j| * reach (R j) (x j) (g j) (lo j) (up j) / θ) := by
    intro j
    have h0 : 0 ≤ |g j| * reach (R j) (x j) (g j) (lo j) (up j) :=
      mul_nonneg (abs_nonneg _) (reach_nonneg (hR j) _ _ _ _)
    have hs : 0 < -(g j * (v j - x j)) →
        -(g j * (v j - x j)) < |g j| * reach (R j) (x j) (g j) (lo j) (up j) / θ := by
      intro hp
      by_cases hr : reach (R j) (x j) (g j) (lo j) (up j) = R j
      · have h1 := hno j hr (by linarith)
        have hg : 0 < |g j| := abs_pos.2 fun h => by simp [h] at hp
        calc -(g j * (v j - x j)) ≤ |g j * (v j - x j)| := neg_le_abs _
          _ = |g j| * |v j - x j| := abs_mul _ _
          _ < |g j| * (R j / θ) := mul_lt_mul_of_pos_left h1 hg
          _ = _ := by rw [hr, mul_div_assoc]
      · have h1 := win_le_of_cut (x := x j) (hv j).1 (hv j).2 hr
        rw [lt_div_iff₀ hθ]
        nlinarith
    refine ⟨?_, hs⟩
    rcases le_or_gt (-(g j * (v j - x j))) 0 with h | h
    · exact h.trans (div_nonneg h0 hθ.le)
    · exact (hs h).le
  have h1 : ∑ j, -(g j * (v j - x j)) = -∑ j, g j * (v j - x j) := by rw [sum_neg_distrib]
  obtain ⟨j, -, hj⟩ : ∃ j ∈ univ, 0 < -(g j * (v j - x j)) := by
    by_contra h
    push Not at h
    linarith [sum_nonpos h]
  have h2 := sum_lt_sum (fun j _ => (key j).1) ⟨j, mem_univ j, (key j).2 hj⟩
  rw [h1, ← sum_div, lt_div_iff₀ hθ] at h2
  unfold fall at hF
  nlinarith

/-- The first-order relation of the priced rows between `x` and `v`: an inequality row lies above
its tangent, an equality row is its tangent. Rows without a price are free. -/
def Tangent (isEq : ι → Prop) (J : ι → κ → ℝ) (y cx cv : ι → ℝ) (x v : κ → ℝ) : Prop :=
  ∀ i, y i ≠ 0 → (isEq i → cv i = cx i + ∑ j, J i j * (v j - x j)) ∧
    (¬isEq i → cx i + ∑ j, J i j * (v j - x j) ≤ cv i)

/-- A point that meets the rows wins at least `M` against the slope of the priced rows. -/
theorem miss_le_win {isEq : ι → Prop} {J : ι → κ → ℝ} {y cx cv : ι → ℝ} {x v : κ → ℝ} {tol : ℝ}
    (hy : ∀ i, ¬isEq i → 0 ≤ y i) (ht : Tangent isEq J y cx cv x v) (hv : Meets isEq tol cv) :
    miss tol y cx ≤ -∑ j, (∑ i, y i * J i j) * (v j - x j) := by
  have h1 : ∑ j, (∑ i, y i * J i j) * (v j - x j) =
      ∑ i, y i * ∑ j, J i j * (v j - x j) := by
    simp only [sum_mul, mul_sum]
    rw [sum_comm]
    simp only [mul_assoc]
  rw [h1, miss, ← sum_neg_distrib]
  refine sum_le_sum fun i _ => ?_
  by_cases h0 : y i = 0
  · simp [h0]
  by_cases hi : isEq i
  · have h2 := (ht i h0).1 hi
    have h3 : y i * cv i ≤ |y i| * tol :=
      (le_abs_self _).trans ((abs_mul _ _).le.trans
        (mul_le_mul_of_nonneg_left ((hv i).1 hi) (abs_nonneg _)))
    rw [h2] at h3
    linarith
  · have h2 := mul_le_mul_of_nonneg_left ((ht i h0).2 hi) (hy i hi)
    have h3 := mul_le_mul_of_nonneg_left ((hv i).2 hi) (hy i hi)
    rw [abs_of_nonneg (hy i hi)]
    linarith

/-- **The end test with bound prices.** A lower bound is priced only where `x` stands on it, an
upper bound likewise (`hlo`, `hup`: position AND sign). Then every point within the bounds that
meets the rows to the tolerance has a component at least `R / θ` away from `x`. No bound on the
size of `y` is needed, nor that `x` lies in the box. -/
theorem end_test {isEq : ι → Prop} {J : ι → κ → ℝ} {y cx cv : ι → ℝ} {R x v z : κ → ℝ}
    {lo up : κ → Option ℝ} {tol θ : ℝ} (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ) (hθ1 : θ < 1)
    (hy : ∀ i, ¬isEq i → 0 ≤ y i) (hlo : ∀ j, 0 < z j → lo j = some (x j))
    (hup : ∀ j, z j < 0 → up j = some (x j)) (hM : 0 < miss tol y cx)
    (hF : fall R x (slope J y z) lo up ≤ θ * miss tol y cx) (hv : InBox lo up v)
    (ht : Tangent isEq J y cx cv x v) (hm : Meets isEq tol cv) :
    ∃ j, reach (R j) (x j) (slope J y z j) (lo j) (up j) = R j ∧
      slope J y z j * (v j - x j) < 0 ∧ R j / θ ≤ |v j - x j| := by
  refine far_of_win hR hθ hθ1 hv hM hF ((miss_le_win hy ht hm).trans (neg_le_neg ?_))
  refine sum_le_sum fun j _ => ?_
  have h1 : 0 ≤ z j * (v j - x j) := by
    rcases lt_trichotomy (z j) 0 with h | h | h
    · have := (hv j).2 (x j) (hup j h)
      nlinarith
    · simp [h]
    · have := (hv j).1 (x j) (hlo j h)
      exact mul_nonneg h.le (by linarith)
  unfold slope
  linarith

/-- **The end test without bound prices** (`z = 0`): the cut at the bound does their work, and
nothing has to be known about where `x` stands or about a sign. -/
theorem end_test_no_bound_prices {isEq : ι → Prop} {J : ι → κ → ℝ} {y cx cv : ι → ℝ}
    {R x v : κ → ℝ} {lo up : κ → Option ℝ} {tol θ : ℝ} (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ)
    (hθ1 : θ < 1) (hy : ∀ i, ¬isEq i → 0 ≤ y i) (hM : 0 < miss tol y cx)
    (hF : fall R x (slope J y 0) lo up ≤ θ * miss tol y cx) (hv : InBox lo up v)
    (ht : Tangent isEq J y cx cv x v) (hm : Meets isEq tol cv) :
    ∃ j, reach (R j) (x j) (slope J y 0 j) (lo j) (up j) = R j ∧
      slope J y 0 j * (v j - x j) < 0 ∧ R j / θ ≤ |v j - x j| :=
  end_test hR hθ hθ1 hy (fun _ h => absurd h (lt_irrefl _)) (fun _ h => absurd h (lt_irrefl _))
    hM hF hv ht hm

/-- Dropping a correct bound price costs nothing: `x` stands on the bound that the slope presses
against, so the length there is zero. -/
theorem reach_eq_zero {R x g : ℝ} {lo up : Option ℝ} (hR : 0 ≤ R)
    (h : (0 < g ∧ lo = some x) ∨ (g ≤ 0 ∧ up = some x)) : reach R x g lo up = 0 := by
  rcases h with ⟨h, rfl⟩ | ⟨h, rfl⟩
  · simp [reach, h, cut, hR]
  · simp [reach, not_lt.2 h, cut, hR]

/-- No word at a point that the convergence test calls feasible: there `M ≤ 0`. -/
theorem miss_nonpos_of_meets {isEq : ι → Prop} {y c : ι → ℝ} {tol : ℝ}
    (hy : ∀ i, ¬isEq i → 0 ≤ y i) (h : Meets isEq tol c) : miss tol y c ≤ 0 := by
  have h1 := miss_le_win (κ := Fin 0) (J := fun _ j => j.elim0) (cx := c) (cv := c) (x := 0)
    (v := 0) hy (fun i _ => ⟨fun _ => by simp, fun _ => by simp⟩) h
  simpa using h1

/-- **The rounded test.** `cr`, `gr` are the computed row values and slopes. The errors of the row
values, each times the size of its price, are together at most `∑ e |y| + K`. `d` bounds the errors
of the slopes, and `r` is any length that is at least the cut one for the exact slope. The errors of
the rows are taken off `M`, the error of a slope is ADDED to its size. -/
theorem end_test_total {isEq : ι → Prop} {J : ι → κ → ℝ} {y cx cr e cv : ι → ℝ}
    {R r x v gr d : κ → ℝ} {lo up : κ → Option ℝ} {tol θ K : ℝ} (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ)
    (hθ1 : θ < 1) (hy : ∀ i, ¬isEq i → 0 ≤ y i)
    (hc : ∑ i, |y i| * |cr i - cx i| ≤ ∑ i, |y i| * e i + K)
    (hg : ∀ j, |gr j - slope J y 0 j| ≤ d j)
    (hr : ∀ j, reach (R j) (x j) (slope J y 0 j) (lo j) (up j) ≤ r j)
    (hM : 0 < ∑ i, (y i * cr i - (tol + e i) * |y i|) - K)
    (hF : ∑ j, (|gr j| + d j) * r j ≤ θ * (∑ i, (y i * cr i - (tol + e i) * |y i|) - K))
    (hv : InBox lo up v) (ht : Tangent isEq J y cx cv x v) (hm : Meets isEq tol cv) :
    ∃ j, R j / θ ≤ |v j - x j| := by
  have h1 : ∑ i, (y i * cr i - (tol + e i) * |y i|) - K ≤ miss tol y cx := by
    have h2 : ∑ i, y i * (cr i - cx i) ≤ ∑ i, |y i| * |cr i - cx i| :=
      sum_le_sum fun i _ => (le_abs_self _).trans (abs_mul _ _).le
    have h3 : ∑ i, (y i * cr i - (tol + e i) * |y i|) - miss tol y cx =
        ∑ i, y i * (cr i - cx i) - ∑ i, |y i| * e i := by
      rw [miss, ← sum_sub_distrib, ← sum_sub_distrib]
      exact sum_congr rfl fun i _ => by ring
    linarith
  have h2 : fall R x (slope J y 0) lo up ≤ ∑ j, (|gr j| + d j) * r j := by
    refine sum_le_sum fun j _ => ?_
    have h3 : |slope J y 0 j| ≤ |gr j| + d j := by
      have h4 := abs_sub_abs_le_abs_sub (slope J y 0 j) (gr j)
      rw [abs_sub_comm] at h4
      linarith [hg j]
    exact mul_le_mul h3 (hr j) (reach_nonneg (hR j) _ _ _ _) ((abs_nonneg _).trans h3)
  obtain ⟨j, -, -, hj⟩ := end_test_no_bound_prices hR hθ hθ1 hy (hM.trans_le h1)
    (h2.trans (hF.trans (mul_le_mul_of_nonneg_left h1 hθ.le))) hv ht hm
  exact ⟨j, hj⟩

/-- The same with a bound `e i` on the error of each row. -/
theorem end_test_rounded {isEq : ι → Prop} {J : ι → κ → ℝ} {y cx cr e cv : ι → ℝ}
    {R r x v gr d : κ → ℝ} {lo up : κ → Option ℝ} {tol θ : ℝ} (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ)
    (hθ1 : θ < 1) (hy : ∀ i, ¬isEq i → 0 ≤ y i) (hc : ∀ i, |cr i - cx i| ≤ e i)
    (hg : ∀ j, |gr j - slope J y 0 j| ≤ d j)
    (hr : ∀ j, reach (R j) (x j) (slope J y 0 j) (lo j) (up j) ≤ r j)
    (hM : 0 < ∑ i, (y i * cr i - (tol + e i) * |y i|))
    (hF : ∑ j, (|gr j| + d j) * r j ≤ θ * ∑ i, (y i * cr i - (tol + e i) * |y i|))
    (hv : InBox lo up v) (ht : Tangent isEq J y cx cv x v) (hm : Meets isEq tol cv) :
    ∃ j, R j / θ ≤ |v j - x j| :=
  end_test_total (K := 0) hR hθ hθ1 hy
    (by simpa using sum_le_sum fun i _ => mul_le_mul_of_nonneg_left (hc i) (abs_nonneg (y i)))
    hg hr (by simpa using hM) (by simpa using hF) hv ht hm

/-- The length of the code: `gr` is the rounded slope and `e` its error. The way down counts if the
slope may be positive, the way up if it may be negative, and the longer one is taken. An absent
bound is an infinite distance there and leaves the length whole. -/
noncomputable def codeReach (R x gr e : ℝ) (lo up : Option ℝ) : ℝ :=
  max (if -e ≤ gr then cut R (lo.map (x - ·)) else 0)
    (if gr ≤ e then cut R (up.map (· - x)) else 0)

/-- It is at least the length for the exact slope. -/
theorem reach_le_codeReach {R x g gr e : ℝ} {lo up : Option ℝ} (h : |gr - g| ≤ e) :
    reach R x g lo up ≤ codeReach R x gr e lo up := by
  obtain ⟨h1, h2⟩ := abs_le.1 h
  unfold reach codeReach
  by_cases hg : 0 < g
  · have h3 : -e ≤ gr := by linarith
    simp only [hg, h3, ite_true]; exact le_max_left _ _
  · have h3 : gr ≤ e := by linarith [not_lt.1 hg]
    simp only [hg, h3, ite_true, ite_false]; exact le_max_right _ _

/-- The code writes that length with one minimum: `min R (max 0 down rise)`. -/
theorem codeReach_eq {R x gr e l u : ℝ} (hR : 0 ≤ R) : codeReach R x gr e (some l) (some u) =
    min R (max 0 (max (if -e ≤ gr then x - l else 0) (if gr ≤ e then u - x else 0))) := by
  have h : ∀ a b : ℝ, max (min R (max 0 a)) (min R (max 0 b)) = min R (max 0 (max a b)) :=
    fun a b => by rw [← min_max_distrib_left, max_max_max_comm, max_self]
  have h0 : min R (max 0 (0 : ℝ)) = 0 := by simp [hR]
  unfold codeReach
  simp only [Option.map_some, cut]
  split_ifs
  · exact h _ _
  · rw [← h, h0]
  · rw [← h, h0]
  · simp [hR]

/-! ### The rounding of a quadratic row -/

/-- `|x|ᵀ |H| |x| ≤ ∑ p_j H_jj x_j²` for a positive semidefinite `H` whose entries are zero outside
the pattern `P`; `p_j` counts the pattern in row `j`. -/
theorem curvature_le_diagonal {H : κ → κ → ℝ} {P : κ → κ → Prop} [∀ j k, Decidable (P j k)]
    (hP : ∀ j k, P j k → P k j) (h0 : ∀ j k, ¬P j k → H j k = 0) (hd : ∀ j, 0 ≤ H j j)
    (hc : ∀ j k, H j k ^ 2 ≤ H j j * H k k) (x : κ → ℝ) :
    ∑ j, ∑ k, |x j| * |H j k| * |x k| ≤
      ∑ j, ((univ.filter (P j)).card : ℝ) * H j j * x j ^ 2 := by
  have term : ∀ j k, |x j| * |H j k| * |x k| ≤
      if P j k then H j j * x j ^ 2 / 2 + H k k * x k ^ 2 / 2 else 0 := by
    intro j k
    split_ifs with h
    · have h1 : (|x j| * |H j k| * |x k|) ^ 2 ≤ (H j j * x j ^ 2) * (H k k * x k ^ 2) := by
        have h2 := mul_le_mul_of_nonneg_right (hc j k) (mul_nonneg (sq_nonneg (x j))
          (sq_nonneg (x k)))
        calc (|x j| * |H j k| * |x k|) ^ 2 = H j k ^ 2 * (x j ^ 2 * x k ^ 2) := by
              rw [mul_pow, mul_pow, sq_abs, sq_abs, sq_abs]; ring
          _ ≤ _ := h2
          _ = _ := by ring
      have ha := mul_nonneg (hd j) (sq_nonneg (x j))
      have hb := mul_nonneg (hd k) (sq_nonneg (x k))
      refine abs_le_of_sq_le_sq' (a := |x j| * |H j k| * |x k|) ?_ (by positivity) |>.2
      nlinarith [sq_nonneg (H j j * x j ^ 2 - H k k * x k ^ 2)]
    · simp [h0 j k h]
  refine (sum_le_sum fun j _ => sum_le_sum fun k _ => term j k).trans (le_of_eq ?_)
  have e1 : ∑ j, ∑ k, (if P j k then H j j * x j ^ 2 / 2 + H k k * x k ^ 2 / 2 else 0) =
      ∑ j, ∑ k, (if P j k then H j j * x j ^ 2 / 2 else 0) +
        ∑ j, ∑ k, (if P j k then H k k * x k ^ 2 / 2 else 0) := by
    rw [← sum_add_distrib]
    refine sum_congr rfl fun j _ => ?_
    rw [← sum_add_distrib]
    exact sum_congr rfl fun k _ => by split_ifs <;> simp
  have e2 : ∑ j, ∑ k, (if P j k then H k k * x k ^ 2 / 2 else 0) =
      ∑ j, ∑ k, (if P j k then H j j * x j ^ 2 / 2 else 0) := by
    rw [sum_comm]
    refine sum_congr rfl fun j _ => sum_congr rfl fun k _ => ?_
    by_cases h : P k j
    · rw [ite_eq_left h, ite_eq_left (hP _ _ h)]
    · rw [ite_eq_right h, ite_eq_right fun h' => h (hP _ _ h')]
  rw [e1, e2, ← sum_add_distrib]
  refine sum_congr rfl fun j _ => ?_
  rw [← sum_filter, sum_const, nsmul_eq_mul]
  ring

/-- A quadratic row `c = x'Hx/2 + a'x + b` with the gradient `J = Hx + a`: the sizes of its terms,
summed, are at most `|c| + 2 ∑ |J_j x_j| + 3 |x|'|H||x|`. -/
theorem quad_terms_le {H : κ → κ → ℝ} {a J x : κ → ℝ} {b c : ℝ}
    (hJ : ∀ j, J j = ∑ k, H j k * x k + a j)
    (hc : c = (∑ j, ∑ k, x j * H j k * x k) / 2 + ∑ j, a j * x j + b) :
    (∑ j, ∑ k, |x j| * |H j k| * |x k|) / 2 + ∑ j, |a j * x j| + |b| ≤
      |c| + 2 * ∑ j, |J j * x j| + 3 * ∑ j, ∑ k, |x j| * |H j k| * |x k| := by
  set S := ∑ j, ∑ k, |x j| * |H j k| * |x k| with hS
  have h1 : |∑ j, ∑ k, x j * H j k * x k| ≤ S := by
    refine (abs_sum_le_sum_abs _ _).trans (sum_le_sum fun j _ => ?_)
    refine (abs_sum_le_sum_abs _ _).trans (sum_le_sum fun k _ => ?_)
    rw [abs_mul, abs_mul]
  have h2 : ∑ j, |a j * x j| ≤ ∑ j, |J j * x j| + S := by
    rw [hS, ← sum_add_distrib]
    refine sum_le_sum fun j _ => ?_
    have h3 : a j * x j = J j * x j - ∑ k, x j * H j k * x k := by
      rw [hJ j, add_mul, sum_mul]
      have : ∑ k, H j k * x k * x j = ∑ k, x j * H j k * x k :=
        sum_congr rfl fun k _ => by ring
      linarith
    rw [h3]
    refine (abs_sub _ _).trans (add_le_add le_rfl ?_)
    refine (abs_sum_le_sum_abs _ _).trans (le_of_eq (sum_congr rfl fun k _ => ?_))
    rw [abs_mul, abs_mul]
  have h4 : |b| ≤ |c| + S / 2 + ∑ j, |a j * x j| := by
    have h5 : b = c - (∑ j, ∑ k, x j * H j k * x k) / 2 - ∑ j, a j * x j := by linarith
    have h6 := abs_sum_le_sum_abs (fun j => a j * x j) univ
    have h7 := abs_sub (c - (∑ j, ∑ k, x j * H j k * x k) / 2) (∑ j, a j * x j)
    have h8 := abs_sub c ((∑ j, ∑ k, x j * H j k * x k) / 2)
    rw [abs_div, abs_two] at h8
    rw [← h5] at h7
    linarith
  linarith

/-- **The two allowances cover the rounding of `M`.** Each priced row is `c_i = x'H_i x/2 + a_i'x +
b_i`, convex after the sign of its price, and its computed value is off by at most `ε` times the sum
of the sizes of its terms. `W = ∑ y_i H_i`, and the pattern `P` of `W` holds that of every priced
row. Then the errors of the values, times the sizes of the prices, are at most the row allowance
`3 ε ∑ |y_i| (|c_i| + ∑ |J_ij x_j|)` plus the diagonal one `3 ε ∑ p_j W_jj x_j²`. -/
theorem priced_rounding_le {H : ι → κ → κ → ℝ} {a J : ι → κ → ℝ} {x : κ → ℝ} {b c cr y : ι → ℝ}
    {P : κ → κ → Prop} [∀ j k, Decidable (P j k)] {ε : ℝ} (hε : 0 ≤ ε)
    (hP : ∀ j k, P j k → P k j) (h0 : ∀ i, y i ≠ 0 → ∀ j k, ¬P j k → H i j k = 0)
    (hd : ∀ i j, 0 ≤ y i * H i j j)
    (hq : ∀ i, y i ≠ 0 → ∀ j k, H i j k ^ 2 ≤ H i j j * H i k k)
    (hJ : ∀ i, y i ≠ 0 → ∀ j, J i j = ∑ k, H i j k * x k + a i j)
    (hc : ∀ i, y i ≠ 0 → c i = (∑ j, ∑ k, x j * H i j k * x k) / 2 + ∑ j, a i j * x j + b i)
    (he : ∀ i, y i ≠ 0 → |cr i - c i| ≤ ε * ((∑ j, ∑ k, |x j| * |H i j k| * |x k|) / 2 +
      ∑ j, |a i j * x j| + |b i|)) :
    ∑ i, |y i| * |cr i - c i| ≤ ∑ i, |y i| * (3 * ε * (|c i| + ∑ j, |J i j * x j|)) +
      3 * ε * ∑ j, ((univ.filter (P j)).card : ℝ) * (∑ i, y i * H i j j) * x j ^ 2 := by
  have row : ∀ i, |y i| * |cr i - c i| ≤ |y i| * (3 * ε * (|c i| + ∑ j, |J i j * x j|)) +
      3 * ε * ∑ j, ((univ.filter (P j)).card : ℝ) * (y i * H i j j) * x j ^ 2 := by
    intro i
    by_cases hy : y i = 0
    · simp [hy]
    have h1 := (he i hy).trans (mul_le_mul_of_nonneg_left (quad_terms_le (hJ i hy) (hc i hy)) hε)
    have h2 := curvature_le_diagonal (H := fun j k => y i * H i j k) hP
      (fun j k h => by simp [h0 i hy j k h]) (hd i)
      (fun j k => by
        have := mul_le_mul_of_nonneg_left (hq i hy j k) (sq_nonneg (y i))
        calc (y i * H i j k) ^ 2 = y i ^ 2 * H i j k ^ 2 := by ring
          _ ≤ _ := this
          _ = _ := by ring) x
    have h3 : ∑ j, ∑ k, |x j| * |y i * H i j k| * |x k| =
        |y i| * ∑ j, ∑ k, |x j| * |H i j k| * |x k| := by
      simp only [mul_sum, abs_mul]
      exact sum_congr rfl fun j _ => sum_congr rfl fun k _ => by ring
    rw [h3] at h2
    have h4 : 0 ≤ ∑ j, |J i j * x j| := sum_nonneg fun j _ => abs_nonneg _
    have h5 := mul_le_mul_of_nonneg_left h1 (abs_nonneg (y i))
    have h6 := mul_le_mul_of_nonneg_left h2 (by linarith : 0 ≤ 3 * ε)
    have h7 : 0 ≤ |y i| * (ε * (2 * |c i| + ∑ j, |J i j * x j|)) := by positivity
    calc |y i| * |cr i - c i| ≤ _ := h5
      _ = |y i| * (3 * ε * (|c i| + ∑ j, |J i j * x j|)) - |y i| * (ε * (2 * |c i| +
          ∑ j, |J i j * x j|)) + 3 * ε * (|y i| * ∑ j, ∑ k, |x j| * |H i j k| * |x k|) := by ring
      _ ≤ _ := by linarith
  refine (sum_le_sum fun i _ => row i).trans (le_of_eq ?_)
  rw [sum_add_distrib, ← mul_sum, sum_comm]
  congr 2
  exact sum_congr rfl fun j _ => by rw [mul_sum, sum_mul]

/-! ### Convex rows -/

/-- A function convex on `S` lies above its tangent at a point of `S`. -/
theorem tangent_le {S : Set (κ → ℝ)} {f : (κ → ℝ) → ℝ} {f' : (κ → ℝ) →L[ℝ] ℝ} {x v : κ → ℝ}
    (hf : ConvexOn ℝ S f) (hd : HasFDerivWithinAt f f' S x) (hx : x ∈ S) (hv : v ∈ S) :
    f x + f' (v - x) ≤ f v := by
  let L : ℝ →ᵃ[ℝ] (κ → ℝ) := AffineMap.lineMap x v
  have h0 : L 0 = x := AffineMap.lineMap_apply_zero x v
  have h1 : L 1 = v := AffineMap.lineMap_apply_one x v
  have hL : HasDerivWithinAt L (v - x) (L ⁻¹' S) 0 := AffineMap.hasDerivWithinAt_lineMap
  have h2 : HasDerivWithinAt (f ∘ L) (f' (v - x)) (L ⁻¹' S) 0 :=
    HasFDerivWithinAt.comp_hasDerivWithinAt (t := S) 0 (by rwa [h0]) hL fun _ h => h
  have h3 := (hf.comp_affineMap L).le_slope_of_hasDerivWithinAt (x := 0) (y := 1)
    (by simpa [h0] using hx) (by simpa [h1] using hv) one_pos h2
  simp only [slope_def_field, Function.comp_apply, h0, h1, sub_zero, div_one] at h3
  linarith

/-- Convex priced inequality rows and affine priced equality rows, with Jacobian `J` at `x`. -/
structure ConvexRows (isEq : ι → Prop) (C : ι → (κ → ℝ) → ℝ) (J : ι → κ → ℝ) (y : ι → ℝ)
    (S : Set (κ → ℝ)) (x : κ → ℝ) : Prop where
  mem : x ∈ S
  affine : ∀ i, y i ≠ 0 → isEq i → ∃ b, ∀ v ∈ S, C i v = ∑ j, J i j * v j + b
  convex : ∀ i, y i ≠ 0 → ¬isEq i → ConvexOn ℝ S (C i)
  jac : ∀ i, y i ≠ 0 → ¬isEq i → ∃ f' : (κ → ℝ) →L[ℝ] ℝ,
    HasFDerivWithinAt (C i) f' S x ∧ ∀ d, f' d = ∑ j, J i j * d j

omit [Fintype ι] in
theorem ConvexRows.tangent {isEq : ι → Prop} {C : ι → (κ → ℝ) → ℝ} {J : ι → κ → ℝ} {y : ι → ℝ}
    {S : Set (κ → ℝ)} {x v : κ → ℝ} (h : ConvexRows isEq C J y S x) (hv : v ∈ S) :
    Tangent isEq J y (fun i => C i x) (fun i => C i v) x v := by
  refine fun i h0 => ⟨fun hi => ?_, fun hi => ?_⟩
  · obtain ⟨b, hb⟩ := h.affine i h0 hi
    simp only [hb v hv, hb x h.mem, mul_sub, sum_sub_distrib]
    ring
  · obtain ⟨f', h1, h2⟩ := h.jac i h0 hi
    simpa [h2] using tangent_le (h.convex i h0 hi) h1 h.mem hv

/-- **The statement for the word "infeasible".** Convex rows, the test without bound prices: no
point of the box that meets the rows to the tolerance lies within `R / θ` of `x`. -/
theorem no_point_near {isEq : ι → Prop} {C : ι → (κ → ℝ) → ℝ} {J : ι → κ → ℝ} {y : ι → ℝ}
    {S : Set (κ → ℝ)} {R x v : κ → ℝ} {lo up : κ → Option ℝ} {tol θ : ℝ}
    (h : ConvexRows isEq C J y S x) (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ) (hθ1 : θ < 1)
    (hy : ∀ i, ¬isEq i → 0 ≤ y i) (hM : 0 < miss tol y fun i => C i x)
    (hF : fall R x (slope J y 0) lo up ≤ θ * miss tol y fun i => C i x) (hS : v ∈ S)
    (hv : InBox lo up v) (hnear : ∀ j, |v j - x j| < R j / θ) :
    ¬Meets isEq tol fun i => C i v := fun hm => by
  obtain ⟨j, -, -, hj⟩ := end_test_no_bound_prices hR hθ hθ1 hy hM hF hv (h.tangent hS) hm
  exact absurd (hnear j) (not_lt.2 hj)

/-- **The test as the code forms it**, up to the rounding of its own sums: rounded row values `cr`
with allowances `e` and `K`, rounded slopes `gr` with allowances `d`, and the length of the code. No
point of the box that meets the rows to the tolerance is nearer to `x` than `R / θ` in every
component. `priced_rounding_le` gives `hc` for quadratic rows. -/
theorem no_point_near_code {isEq : ι → Prop} {C : ι → (κ → ℝ) → ℝ} {J : ι → κ → ℝ} {y cr e : ι → ℝ}
    {S : Set (κ → ℝ)} {R x v gr d : κ → ℝ} {lo up : κ → Option ℝ} {tol θ K : ℝ}
    (h : ConvexRows isEq C J y S x) (hR : ∀ j, 0 ≤ R j) (hθ : 0 < θ) (hθ1 : θ < 1)
    (hy : ∀ i, ¬isEq i → 0 ≤ y i)
    (hc : ∑ i, |y i| * |cr i - C i x| ≤ ∑ i, |y i| * e i + K)
    (hg : ∀ j, |gr j - slope J y 0 j| ≤ d j)
    (hM : 0 < ∑ i, (y i * cr i - (tol + e i) * |y i|) - K)
    (hF : ∑ j, (|gr j| + d j) * codeReach (R j) (x j) (gr j) (d j) (lo j) (up j) ≤
      θ * (∑ i, (y i * cr i - (tol + e i) * |y i|) - K))
    (hS : v ∈ S) (hv : InBox lo up v) (hnear : ∀ j, |v j - x j| < R j / θ) :
    ¬Meets isEq tol fun i => C i v := fun hm => by
  obtain ⟨j, hj⟩ := end_test_total hR hθ hθ1 hy hc hg (fun j => reach_le_codeReach (hg j)) hM hF hv
    (h.tangent hS) hm
  exact absurd (hnear j) (not_lt.2 hj)

/-! ### Hypotheses that are needed

One row, one variable unless said otherwise. `v` meets the rows, lies in the box and is nearer than
`R / θ`; the test holds; one hypothesis is missing. Not shown here: `0 ≤ R`, the priced equality
rows affine, `v` in the box.

RULE-LEVEL: the test of the code passes there. LOGICAL COUNTERMODEL: it shows only what a changed
test would allow; the code asks another one. -/

/-- LOGICAL COUNTERMODEL (the code uses no bound prices): the SIGN of a bound price. The row
`3e-6 - 5e-7 x ≤ 0` at `x = 0`, bound `x ≥ 0`, and the price set to the slope, `z = -5e-7`. The test
sees no slope at all; `x = 6` is feasible. -/
theorem wrong_sign :
    let J : Fin 1 → Fin 1 → ℝ := fun _ _ => -(5 / 10 ^ 7)
    let z : Fin 1 → ℝ := fun _ => -(5 / 10 ^ 7)
    let lo : Fin 1 → Option ℝ := fun _ => some 0
    fall (fun _ => 1) 0 (slope J 1 z) lo (fun _ => none) = 0 ∧
      0 < miss (1 / 10 ^ 6) 1 (fun _ : Fin 1 => (3 / 10 ^ 6 : ℝ)) ∧
      InBox lo (fun _ => none) (fun _ => 6) ∧ (3 / 10 ^ 6 : ℝ) + -(5 / 10 ^ 7) * (6 - 0) = 0 := by
  refine ⟨?_, ?_, ?_, ?_⟩
  · simp [fall, slope]
  · simp only [miss, Pi.one_apply, univ_unique, sum_const, card_singleton]; norm_num
  · intro j; simp
  · norm_num

/-- LOGICAL COUNTERMODEL (the code uses no bound prices): the POSITION of a priced bound. The row
`1e6 x ≤ 0` at `x = 5e-7`, bound `x ≥ 0`, inside an activity tolerance of 1e-6, price `z = 1e6` of
the right sign. `x = 0` is feasible. -/
theorem near_bound :
    let J : Fin 1 → Fin 1 → ℝ := fun _ _ => 10 ^ 6
    let z : Fin 1 → ℝ := fun _ => 10 ^ 6
    let x : Fin 1 → ℝ := fun _ => 5 / 10 ^ 7
    let lo : Fin 1 → Option ℝ := fun _ => some 0
    fall (fun _ => 1) x (slope J 1 z) lo (fun _ => none) = 0 ∧ 0 < z 0 ∧
      0 < miss (1 / 10 ^ 6) 1 (fun _ : Fin 1 => (10 ^ 6 * (5 / 10 ^ 7) : ℝ)) ∧
      InBox lo (fun _ => none) (fun _ => 0) ∧ (10 ^ 6 * 0 : ℝ) ≤ 0 := by
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · simp [fall, slope]
  · norm_num
  · simp only [miss, Pi.one_apply, univ_unique, sum_const, card_singleton]; norm_num
  · intro j; simp
  · norm_num

/-- LOGICAL COUNTERMODEL (the code adds it): the slope allowance. Rows `K (x₀ - x₁) ≤ 0`
and `1e-4 - (K - s) x₀ + K x₁ ≤ 0` with `K = 1e7`, `s = 5e-7`, at `x = 0`, prices 1: the slope is
`(s, 0)`, and `2⁻⁴³ |J|ᵀ|y|` is larger than `s`. A test that takes that allowance OFF the slope sees
none; `(-200, -200)` is feasible. -/
theorem allowance_off :
    let K : ℝ := 10 ^ 7
    let s : ℝ := 5 / 10 ^ 7
    K * 1 + -(K - s) * 1 = s ∧ -K * 1 + K * 1 = 0 ∧ s ≤ (1 / 2) ^ 43 * (|K| + |-(K - s)|) ∧
      0 < miss (1 / 10 ^ 6) 1 ![0, 1 / 10 ^ 4] ∧ K * (-200 - -200) ≤ 0 ∧
      1 / 10 ^ 4 - (K - s) * -200 + K * -200 ≤ 0 := by
  refine ⟨by ring, by ring, ?_, ?_, by norm_num, by norm_num⟩
  · norm_num [abs_of_pos, abs_of_neg]
  · norm_num [miss, Fin.sum_univ_two]

/-- LOGICAL COUNTERMODEL (the code sets a negative one to 0): the SIGN of an inequality price. Rows
`3e-6 - 5e-7 x ≤ 0` and `-10 ≤ 0` with prices 1 and -1: the satisfied row makes `M` large; `x = 6`
is feasible. -/
theorem negative_price :
    let J : Fin 2 → Fin 1 → ℝ := fun i _ => ![-(5 / 10 ^ 7), 0] i
    let M := miss (1 / 10 ^ 6) ![1, -1] ![3 / 10 ^ 6, -10]
    0 < M ∧ fall (fun _ => 1) 0 (slope J ![1, -1] 0) (fun _ => none) (fun _ => none) ≤
      1 / 10 ^ 6 * M ∧ (3 / 10 ^ 6 : ℝ) + -(5 / 10 ^ 7) * 6 ≤ 0 := by
  refine ⟨?_, ?_, by norm_num⟩
  · norm_num [miss, Fin.sum_univ_two]
  · norm_num [miss, fall, slope, reach, cut, Fin.sum_univ_two, abs_of_neg]

/-- RULE-LEVEL (the code does not ask for it): convexity. The row `1 - x² ≤ 0` at `x = 0`: no slope;
`x = 1` is feasible. This is about the relative test alone: the second-order check is asked too
before a solve says "infeasible". -/
theorem not_convex :
    HasDerivAt (fun t : ℝ => 1 - t ^ 2) 0 0 ∧ 0 < (1 - 0 ^ 2 : ℝ) - 1 / 10 ^ 6 ∧
      (1 - 1 ^ 2 : ℝ) ≤ 0 := by
  refine ⟨?_, by norm_num, by norm_num⟩
  simpa using ((hasDerivAt_pow 2 (0 : ℝ)).const_sub 1)

/-- LOGICAL COUNTERMODEL (the code has `θ = 1e-6`): `θ < 1`. The row `x ≤ 0` at `x = 1 + tol` with
the bound `x ≥ tol`, `R = 1 + tol`: at `θ = 1` the test holds, `x = tol` meets the row to the
tolerance, and no uncut component exists. -/
theorem theta_one :
    let t : ℝ := 1 / 10 ^ 6
    let lo : Fin 1 → Option ℝ := fun _ => some t
    let M := miss t 1 (fun _ : Fin 1 => 1 + t)
    0 < M ∧ fall (fun _ => 1 + t) (fun _ => 1 + t) (slope (fun _ _ : Fin 1 => 1) 1 0) lo
      (fun _ => none) ≤ 1 * M ∧ InBox lo (fun _ => none) (fun _ => t) ∧
      |t - (1 + t)| < (1 + t) / 1 := by
  refine ⟨?_, ?_, ?_, ?_⟩
  · simp only [miss, Pi.one_apply, univ_unique, sum_const, card_singleton]; norm_num
  · norm_num [miss, fall, slope, reach, cut]
  · intro j; simp
  · norm_num

end GlobalizationProofs.SqpEndTest
