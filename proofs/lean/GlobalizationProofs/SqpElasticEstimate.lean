import Mathlib

/-!
# A refused rung of the elastic ladder that is taken

When a subproblem has no feasible point, the driver solves a relaxed one: the rows get slacks with
the weight `ρ` in the objective. An answer of the active-set kernel that is too inexact is refused,
and it is taken all the same if by an estimate its step is lower. The code is
`KernelQpAdapter::Impl::decrease_of` and `read`, and `read_against_zero`
(`src/sqp/kernel_qp_adapter.cpp`). The step is handed on only if it closes the rows or lowers their
violation (`run_elastic_ladder` in `src/sqp/sqp_solver.cpp`).

* `estimate_is_right`: if no multiplier of a row that the zero step misses is larger than the
  weight, the taken step has a lower value of the relaxed problem than the zero step with the slacks
  that it needs.
* `taken_lowers_merit`: in the words of the subproblem: the model and `ρ` times the violation
  together fall.
* `large_multiplier_shows_a_gain`: RULE-LEVEL. **With a multiplier above the weight the estimate can
  show a gain where there is none.** The comment of `decrease_of` says so. The multipliers of a
  refused answer are not tested for this.
* `handed_on`: whatever the estimate, a step that is handed on closes the rows or lowers their
  violation. This test, and then the one of the globalization, is what the driver relies on.

**Gaps.** Exact numbers; the code rounds the value up and the prices down. The slack variables of
the code are scaled and their weight with them, so in units of the violation the weight is `ρ` for
each row. **The bound on the multipliers is asked of every row that the zero step misses**, and it
does not follow from the relaxed problem alone: a row that is missed by less than the tolerance gets
no slack, a slack can stand at its ceiling, and the multipliers of a refused answer can be wrong.
Nothing is said about the distance to a minimizer, and nothing can be: the answer was refused
because it is not known to be near one. The violation is read with the factor `1 - 1e-12`, so a
smaller fall is not counted as one. -/

namespace GlobalizationProofs.SqpElasticEstimate

open Finset

variable {ι : Type*} [Fintype ι]

/-- `ZeroStepReading::allowance`: a row that the zero step misses by `b i` is priced with its
multiplier, if closing it costs something: `y i * b i < 0`. -/
noncomputable def allowance (y b : ι → ℝ) : ℝ := ∑ i, max 0 (-(y i * b i))

/-- The prices are at most the cost of the slacks that close the rows at the zero step. -/
theorem allowance_le {y b : ι → ℝ} {ρ : ℝ} (hy : ∀ i, |y i| ≤ ρ) :
    allowance y b ≤ ρ * ∑ i, |b i| := by
  unfold allowance
  rw [mul_sum]
  refine sum_le_sum fun i _ => max_le
    (mul_nonneg ((abs_nonneg _).trans (hy i)) (abs_nonneg _)) ?_
  calc -(y i * b i) ≤ |y i * b i| := neg_le_abs _
    _ = |y i| * |b i| := abs_mul _ _
    _ ≤ ρ * |b i| := mul_le_mul_of_nonneg_right (hy i) (abs_nonneg _)

/-- **The estimate is right** where no multiplier is above the weight. `value` is the objective of
the relaxed problem at the step, slacks included. -/
theorem estimate_is_right {y b : ι → ℝ} {ρ value : ℝ} (hy : ∀ i, |y i| ≤ ρ)
    (h : 0 < allowance y b - value) : value < ρ * ∑ i, |b i| := by
  linarith [allowance_le (b := b) hy]

/-- The model `q` at the step and `ρ` times the violation `v` that it leaves, against the zero step
with the value 0 and the violation `∑ |b i|`. The slacks `s` of the answer are at least `v`. -/
theorem taken_lowers_merit {y b : ι → ℝ} {ρ q s v : ℝ} (hρ : 0 ≤ ρ) (hy : ∀ i, |y i| ≤ ρ)
    (hv : v ≤ s) (h : 0 < allowance y b - (q + ρ * s)) : q + ρ * v < 0 + ρ * ∑ i, |b i| := by
  have := estimate_is_right hy h
  have := mul_le_mul_of_nonneg_left hv hρ
  linarith

/-- RULE-LEVEL. One row that the zero step misses by 1, the weight 1 and the multiplier 3. The step
has the value 2, the zero step with its slack has 1, and the estimate shows a gain of 1. -/
theorem large_multiplier_shows_a_gain : ∃ (y b : Fin 1 → ℝ) (ρ value : ℝ), 0 < ρ ∧
    0 < allowance y b - value ∧ ρ * ∑ i, |b i| < value := by
  refine ⟨fun _ => 3, fun _ => -1, 1, 2, one_pos, ?_, ?_⟩
  · simp only [allowance, univ_unique, sum_singleton]
    norm_num
  · simp

/-- What is handed on: `user` is the violation in the units of the caller after the step, `after`
and `before` those in the units of the solve, `κ = 1e-12`. -/
theorem handed_on {user tol after before κ : ℝ} (hb : 0 ≤ before) (hκ : 0 ≤ κ)
    (h : user ≤ tol ∨ after < before * (1 - κ)) : user ≤ tol ∨ after < before := by
  refine h.imp id fun h => h.trans_le ?_
  nlinarith [mul_nonneg hb hκ]

end GlobalizationProofs.SqpElasticEstimate
