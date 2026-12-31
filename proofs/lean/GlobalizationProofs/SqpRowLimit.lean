import Mathlib

/-!
# How close the rows of a subproblem are held

The code is `qp_row_limit` and `row_rounding` (`src/sqp/qp_row_limit.cpp`). A solve that scales its
rows gives the active-set kernel the limit

  `min(qp_tol, max(δmin / 10, floor))`, `δmin = tol · min(1, least row factor)`,

where `floor` is the largest over the rows of `(n + 2) u (∑ |J_j| size_j + |rhs|)`, `n` the number
of entries of the row, `u` the unit roundoff and `size_j = |x_j| + min(radius, max(|lo_j|,
|up_j|))`.

* `limit_in_caller_units`: where the floor does not decide, a row that is held to the limit misses
  by at most a tenth of the tolerance in the units of the caller.
* `computed_row`, `row_rounding_covers`: **`(n + 2) u` times the sum of the magnitudes covers the
  rounding of a computed row**, added up in any order, as long as `(n + 1) (n + 2) u ≤ 1`, which is
  `n ≤ 9 * 10⁷` for doubles.
* `size_covers`: `size_j` is at least the size of the variable at every point of the subproblem.
* `without_rhs`: at a point that meets the row to `ell` the right-hand side adds at most what the
  other terms have, and `ell`. The code adds it only for a relaxed subproblem, so elsewhere the
  floor can be half of the bound of `computed_row`.
* `floor_can_decide`: RULE-LEVEL. Where the floor decides, a row held to the limit can miss the
  tolerance of the caller. So an optimal subproblem does not promise a feasible point in the units
  of the caller, and the solve tests this itself (`hold_word_in_caller_units` in `SqpRules.lean`).

**Gaps.** `floor` is itself computed with rounding to nearest and can be smaller than its formula by
that. The model of the arithmetic is the relative one, so underflow is left out. A row of the
problem that is not linear has an error of the model as well, which no limit of a subproblem sees.
Without scaling the limit is `qp_tol`, and nothing of this applies. -/

namespace GlobalizationProofs.SqpRowLimit

open Finset

/-- `qp_row_limit` with scaling. -/
noncomputable def limit (qpTol tol rowMin floor : ℝ) : ℝ :=
  min qpTol (max (tol * min 1 rowMin / 10) floor)

theorem limit_le_qp (qpTol tol rowMin floor : ℝ) : limit qpTol tol rowMin floor ≤ qpTol :=
  min_le_left _ _

/-- Where the floor does not decide, the limit gives a tenth of the tolerance to every row in the
units of the caller. `r` is the factor of the row, `miss` the miss in the units of the solve. -/
theorem limit_in_caller_units {qpTol tol rowMin floor r miss : ℝ} (ht : 0 ≤ tol) (hr : 0 < r)
    (hm : rowMin ≤ r) (hf : floor ≤ tol * min 1 rowMin / 10)
    (h : miss ≤ limit qpTol tol rowMin floor) : miss / r ≤ tol / 10 := by
  rw [div_le_iff₀ hr]
  have h1 : miss ≤ tol * min 1 rowMin / 10 := by
    refine h.trans ((min_le_right _ _).trans (le_of_eq (max_eq_left hf)))
  have h2 : tol * min 1 rowMin ≤ tol * r :=
    mul_le_mul_of_nonneg_left ((min_le_right _ _).trans hm) ht
  linarith

/-- RULE-LEVEL. The tolerance 1, a row factor `1/100`, and a floor of `1/10`: the row held to the
limit misses by 10 in the units of the caller. -/
theorem floor_can_decide : ∃ qpTol tol rowMin floor miss : ℝ, 0 < tol ∧ 0 < rowMin ∧
    miss ≤ limit qpTol tol rowMin floor ∧ tol < miss / rowMin :=
  ⟨1, 1, 1 / 100, 1 / 10, 1 / 10, by norm_num, by norm_num, by norm_num [limit], by norm_num⟩

/-! ### The rounding of a row -/

/-- `v` is a computed `b + ∑ a x` over the terms `p = a x` of the list: each product has a relative
error and each addition has one. -/
inductive Computed (u b : ℝ) : List ℝ → ℝ → Prop
  | start : Computed u b [] b
  | add {l : List ℝ} {v p e e' : ℝ} (h : Computed u b l v) (h1 : |e| ≤ u) (h2 : |e'| ≤ u) :
      Computed u b (p :: l) ((v + p * (1 + e)) * (1 + e'))

/-- The sum of the magnitudes. -/
def size (b : ℝ) (l : List ℝ) : ℝ := |b| + (l.map abs).sum

theorem size_nonneg (b : ℝ) (l : List ℝ) : 0 ≤ size b l := by
  refine add_nonneg (abs_nonneg b) (List.sum_nonneg fun a ha => ?_)
  obtain ⟨c, -, rfl⟩ := List.mem_map.1 ha
  exact abs_nonneg c

theorem abs_sum_le_size (b : ℝ) (l : List ℝ) : |b + l.sum| ≤ size b l := by
  refine (abs_add_le _ _).trans (add_le_add_right ?_ |b|)
  induction l with
  | nil => simp
  | cons a l ih =>
    simp only [List.sum_cons, List.map_cons]
    exact (abs_add_le _ _).trans (add_le_add_right ih |a|)

/-- The error grows like a power. -/
theorem computed_power {u b v : ℝ} {l : List ℝ} (hu : 0 ≤ u) (h : Computed u b l v) :
    |v - (b + l.sum)| ≤ ((1 + u) ^ (l.length + 1) - 1) * size b l := by
  induction h with
  | start =>
    simp only [List.sum_nil, add_zero, sub_self, abs_zero, List.length_nil, zero_add, pow_one,
      add_sub_cancel_left]
    exact mul_nonneg hu (size_nonneg _ _)
  | @add l v p e e' _ h1 h2 ih =>
    set S := size b l with hS
    set G := (1 + u) ^ (l.length + 1) with hG
    have hS0 : 0 ≤ S := size_nonneg b l
    have hE : |b + l.sum| ≤ S := abs_sum_le_size b l
    have hG1 : 1 + u ≤ G := by
      rw [hG]; exact le_self_pow₀ (by linarith) (by omega)
    have e1 : (v + p * (1 + e)) * (1 + e') - (b + (p :: l).sum) =
        (v - (b + l.sum)) * (1 + e') + (b + l.sum) * e' + p * (e + e' + e * e') := by
      rw [List.sum_cons]; ring
    have e2 : size b (p :: l) = S + |p| := by
      simp only [hS, size, List.map_cons, List.sum_cons]; ring
    have e3 : (1 + u) ^ ((p :: l).length + 1) = G * (1 + u) := by
      rw [hG, List.length_cons, pow_succ]
    have a1 : |1 + e'| ≤ 1 + u := by
      refine (abs_add_le _ _).trans ?_
      rw [abs_one]; linarith
    have a2 : |(v - (b + l.sum)) * (1 + e')| ≤ (G - 1) * S * (1 + u) := by
      rw [abs_mul]
      exact mul_le_mul ih a1 (abs_nonneg _) (mul_nonneg (by linarith) hS0)
    have a3 : |(b + l.sum) * e'| ≤ S * u := by
      rw [abs_mul]; exact mul_le_mul hE h2 (abs_nonneg _) hS0
    have a4 : |p * (e + e' + e * e')| ≤ |p| * (G * (1 + u) - 1) := by
      rw [abs_mul]
      refine mul_le_mul_of_nonneg_left ?_ (abs_nonneg p)
      have b1 : |e * e'| ≤ u * u := by
        rw [abs_mul]; exact mul_le_mul h1 h2 (abs_nonneg _) hu
      have b2 : |e + e' + e * e'| ≤ u + u + u * u :=
        (abs_add_le _ _).trans (add_le_add ((abs_add_le _ _).trans (add_le_add h1 h2)) b1)
      nlinarith
    rw [e1, e2, e3]
    refine (abs_add_le _ _).trans ((add_le_add ((abs_add_le _ _).trans (add_le_add a2 a3)) a4).trans
      (le_of_eq ?_))
    ring

/-- A power against the factor of the code. -/
theorem power_le {u : ℝ} (hu : 0 ≤ u) (k : ℕ) (h : (k : ℝ) * (k + 1) * u ≤ 1) :
    (1 + u) ^ k - 1 ≤ (k + 1) * u := by
  have key : ∀ j : ℕ, j ≤ k → (1 + u) ^ j * (1 - j * u) ≤ 1 := by
    intro j
    induction j with
    | zero => simp
    | succ j ih =>
      intro hj
      have h1 := ih (by omega)
      have hp : 0 ≤ (1 + u) ^ j := by positivity
      rw [pow_succ]
      push_cast
      have : (1 + u) ^ j * (1 + u) * (1 - (j + 1) * u) =
          (1 + u) ^ j * (1 - j * u) - (1 + u) ^ j * ((j + 1) * u ^ 2) := by ring
      rw [this]
      have : 0 ≤ (1 + u) ^ j * ((j + 1) * u ^ 2) := by positivity
      linarith
  have h1 := key k le_rfl
  have hk : (0 : ℝ) ≤ k := Nat.cast_nonneg k
  have h2 : 0 ≤ 1 + (k + 1) * u := by positivity
  have h3 : 1 ≤ (1 + (k + 1) * u) * (1 - k * u) := by nlinarith
  rcases eq_or_lt_of_le hk with h0 | h0
  · have : k = 0 := by exact_mod_cast h0.symm
    subst this; simp; exact hu
  · have h4 : 0 < 1 - k * u := by
      by_contra hn
      have := mul_nonpos_of_nonneg_of_nonpos h2 (not_lt.1 hn)
      linarith
    have h5 : (1 + u) ^ k * (1 - k * u) ≤ (1 + (k + 1) * u) * (1 - k * u) := h1.trans h3
    linarith [le_of_mul_le_mul_right h5 h4]

/-- **The rounding of a computed row** with `n` entries is at most `(n + 2) u` times the sum of the
magnitudes. -/
theorem computed_row {u b v : ℝ} {l : List ℝ} (hu : 0 ≤ u)
    (hn : ((l.length : ℝ) + 1) * (l.length + 2) * u ≤ 1) (h : Computed u b l v) :
    |v - (b + l.sum)| ≤ (l.length + 2) * u * size b l := by
  refine (computed_power hu h).trans (mul_le_mul_of_nonneg_right ?_ (size_nonneg b l))
  have := power_le hu (l.length + 1) (by push_cast; linarith)
  push_cast at this
  linarith

/-- For doubles that is every row with at most `9 * 10⁷` entries. -/
theorem entries_allowed {n : ℝ} (h0 : 0 ≤ n) (h : n ≤ 9 * 10 ^ 7) :
    (n + 1) * (n + 2) * (1 / 2 ^ 53) ≤ 1 := by
  have : (n + 1) * (n + 2) ≤ (9 * 10 ^ 7 + 1) * (9 * 10 ^ 7 + 2) :=
    mul_le_mul (by linarith) (by linarith) (by linarith) (by norm_num)
  linarith

/-- `size_j`: the variable `x_j + p_j` at a point of the subproblem. -/
theorem size_covers {x p radius lo up : ℝ} (h1 : lo ≤ p) (h2 : p ≤ up) (h3 : |p| ≤ radius) :
    |x + p| ≤ |x| + min radius (max |lo| |up|) := by
  refine (abs_add_le _ _).trans (add_le_add_right (le_min h3 ?_) _)
  exact abs_le_max_abs_abs h1 h2

/-- `row_rounding` with the sizes of the code covers the rounding of the row at every point of the
subproblem. -/
theorem row_rounding_covers {n : ℕ} {u b v : ℝ} {a x p lo up : Fin n → ℝ} {radius : ℝ}
    (hu : 0 ≤ u) (hn : ((n : ℝ) + 1) * (n + 2) * u ≤ 1)
    (hp : ∀ j, lo j ≤ p j ∧ p j ≤ up j ∧ |p j| ≤ radius)
    (h : Computed u b (List.ofFn fun j => a j * (x j + p j)) v) :
    |v - (b + ∑ j, a j * (x j + p j))| ≤
      (n + 2) * u * (∑ j, |a j| * (|x j| + min radius (max |lo j| |up j|)) + |b|) := by
  have h1 := computed_row hu (by simpa using hn) h
  rw [List.sum_ofFn, List.length_ofFn] at h1
  refine h1.trans (mul_le_mul_of_nonneg_left ?_ (by positivity))
  unfold size
  rw [List.map_ofFn, List.sum_ofFn, add_comm]
  refine add_le_add_left (sum_le_sum fun j _ => ?_) |b|
  simp only [Function.comp_apply, abs_mul]
  exact mul_le_mul_of_nonneg_left (size_covers (hp j).1 (hp j).2.1 (hp j).2.2) (abs_nonneg _)

/-- What the right-hand side adds at a point that meets the row to `ell`. -/
theorem without_rhs {n : ℕ} {a p : Fin n → ℝ} {b ell : ℝ} (h : |∑ j, a j * p j - b| ≤ ell) :
    |b| ≤ ∑ j, |a j| * |p j| + ell := by
  have h1 : |∑ j, a j * p j| ≤ ∑ j, |a j| * |p j| := by
    refine (abs_sum_le_sum_abs _ _).trans (le_of_eq (sum_congr rfl fun j _ => abs_mul _ _))
  have h2 := abs_sub_abs_le_abs_sub b (∑ j, a j * p j)
  rw [abs_sub_comm] at h2
  linarith

end GlobalizationProofs.SqpRowLimit
