import QpKernelProofs.FarkasExact

/-!
# A certificate margin for row limits that depend on the point

`certifies_infeasible_tol` excludes the points that satisfy each row within a FIXED amount. A test
of the rows at a point `x` usually allows more: the tolerance `t`, a term for the rounding of the
row sum, which grows with `|x|`, and a term for underflow,

  `rowLim = t + (g (Σ_j |a_j| |x_j| + |b|) + u)`.

Here the magnitudes `|x_j|` are replaced by bounds `X_j`, and the limits with `X` are weighted with
the multipliers. If the threshold of the exact test is at least this sum, a `true` of that test
excludes every point of the box that passes such a row test.

* `rowLim_le`: the limit at `x` is at most the limit with `X`.
* `certifies_no_accepted_weighted`: the statement, with the row test assumed for the rows of
  nonzero weight only.
* `certifies_no_accepted`: the same with the row test assumed for every row.
* `abs_le_box`: a finite box gives `X_j = max |l_j| |u_j|`.
* `rowLim_hull`: a point that passes the test of an upper side `v` passes it for a larger side `h`.
* `margin_example`: the hypotheses can be met, on one variable and one row.

**What is not proved.** The limit, the row sum and the weighted sum are exact real numbers, and the
threshold is the exact value of a double. A program that rounds has to show that its row test
accepts no point that the exact one refuses, and that its stored threshold is at least the exact
sum. A threshold below this sum is not covered: then only `certifies_infeasible` and
`certifies_infeasible_tol` speak. No code is claimed to form such a threshold.
-/

open Finset

namespace QpKernelProofs.ExactAcc

variable {n me mi : ℕ}

/-- The limit of the row test at `x`: tolerance, rounding term, underflow term. -/
def rowLim (t g u : ℝ) (a : Fin n → ℝ) (b : ℝ) (x : Fin n → ℝ) : ℝ :=
  t + (g * (∑ j, |a j| * |x j| + |b|) + u)

/-- If `|x_j| ≤ X_j` on the support of the row, the limit at `x` is at most the one with `X`. -/
theorem rowLim_le {t g u : ℝ} {a : Fin n → ℝ} {b : ℝ} {x X : Fin n → ℝ} (hg : 0 ≤ g)
    (hX : ∀ j, a j ≠ 0 → |x j| ≤ X j) :
    rowLim t g u a b x ≤ t + (g * (∑ j, |a j| * X j + |b|) + u) := by
  have h : ∑ j, |a j| * |x j| ≤ ∑ j, |a j| * X j := by
    refine sum_le_sum fun j _ => ?_
    by_cases hj : a j = 0
    · simp [hj]
    · exact mul_le_mul_of_nonneg_left (hX j hj) (abs_nonneg _)
  unfold rowLim
  have := mul_le_mul_of_nonneg_left h hg
  linarith [mul_add g (∑ j, |a j| * |x j|) |b|, mul_add g (∑ j, |a j| * X j) |b|]

/-- **No point of the box passes the row test**, the test assumed for the weighted rows only. `X_i`
bounds `|x_i|` wherever a row with a nonzero weight has an entry, and the threshold is at least the
weighted sum of the limits formed with `X`. If the exact test returns `true`, no point of the box
satisfies every row of nonzero weight within its limit `rowLim` at that point. So a row that has no
finite side may enter with weight 0 and any finite number as its side: nothing is assumed of it. -/
theorem certifies_no_accepted_weighted (I : FInput n me mi) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (X : Fin n → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j)
    (hT : ∑ j, |wv (I.yE j)| *
          (t + (gE j * (∑ i, |wv (I.AE j i)| * X i + |wv (I.bE j)|) + uE j)) +
        ∑ j, wv (I.yI j) *
          (t + (gI j * (∑ i, |wv (I.AI j i)| * X i + |wv (I.bI j)|) + uI j)) ≤ wv I.T)
    (hex : I.exceeds = true) (x : Fin n → ℝ)
    (hlo : ∀ i, I.sideOk (I.lo i) → wv (I.lo i) ≤ x i)
    (hhi : ∀ i, I.sideOk (I.hi i) → x i ≤ wv (I.hi i))
    (hXE : ∀ j i, wv (I.yE j) ≠ 0 → wv (I.AE j i) ≠ 0 → |x i| ≤ X i)
    (hXI : ∀ j i, wv (I.yI j) ≠ 0 → wv (I.AI j i) ≠ 0 → |x i| ≤ X i)
    (hE : ∀ j, wv (I.yE j) ≠ 0 → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤
      rowLim t (gE j) (uE j) (fun i => wv (I.AE j i)) (wv (I.bE j)) x)
    (hI : ∀ j, wv (I.yI j) ≠ 0 → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤
      rowLim t (gI j) (uI j) (fun i => wv (I.AI j i)) (wv (I.bI j)) x) : False := by
  -- the residual itself serves as the allowance of every row; a row of weight 0 costs nothing
  refine certifies_infeasible_tol hf hN hyI
    (fun j => |∑ i, wv (I.AE j i) * x i - wv (I.bE j)|)
    (fun j => ∑ i, wv (I.AI j i) * x i - wv (I.bI j))
    (le_trans (add_le_add ?_ ?_) hT) hex x hlo hhi (fun _ => le_rfl) (fun _ => le_rfl)
  · refine sum_le_sum fun j _ => ?_
    by_cases h : wv (I.yE j) = 0
    · simp [h]
    · exact mul_le_mul_of_nonneg_left
        ((hE j h).trans (rowLim_le (hgE j) fun i => hXE j i h)) (abs_nonneg _)
  · refine sum_le_sum fun j _ => ?_
    by_cases h : wv (I.yI j) = 0
    · simp [h]
    · exact mul_le_mul_of_nonneg_left
        ((hI j h).trans (rowLim_le (hgI j) fun i => hXI j i h)) (hyI j)

/-- **No point of the box passes the row test**, the test assumed for every row, those of weight 0
included. `X` has to bound `|x|` only where a row with a nonzero weight has an entry. This follows
from `certifies_no_accepted_weighted`, which assumes less. -/
theorem certifies_no_accepted (I : FInput n me mi) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (X : Fin n → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j)
    (hT : ∑ j, |wv (I.yE j)| *
          (t + (gE j * (∑ i, |wv (I.AE j i)| * X i + |wv (I.bE j)|) + uE j)) +
        ∑ j, wv (I.yI j) *
          (t + (gI j * (∑ i, |wv (I.AI j i)| * X i + |wv (I.bI j)|) + uI j)) ≤ wv I.T)
    (hex : I.exceeds = true) (x : Fin n → ℝ)
    (hlo : ∀ i, I.sideOk (I.lo i) → wv (I.lo i) ≤ x i)
    (hhi : ∀ i, I.sideOk (I.hi i) → x i ≤ wv (I.hi i))
    (hXE : ∀ j i, wv (I.yE j) ≠ 0 → wv (I.AE j i) ≠ 0 → |x i| ≤ X i)
    (hXI : ∀ j i, wv (I.yI j) ≠ 0 → wv (I.AI j i) ≠ 0 → |x i| ≤ X i)
    (hE : ∀ j, |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤
      rowLim t (gE j) (uE j) (fun i => wv (I.AE j i)) (wv (I.bE j)) x)
    (hI : ∀ j, ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤
      rowLim t (gI j) (uI j) (fun i => wv (I.AI j i)) (wv (I.bI j)) x) : False :=
  certifies_no_accepted_weighted I hf hN hyI t gE uE gI uI X hgE hgI hT hex x hlo hhi hXE hXI
    (fun j _ => hE j) (fun j _ => hI j)

/-- A finite box gives the bound `X_j = max |l_j| |u_j|`. -/
theorem abs_le_box {l u x : ℝ} (h1 : l ≤ x) (h2 : x ≤ u) : |x| ≤ max |l| |u| :=
  abs_le_max_abs_abs h1 h2

/-- **A larger upper side.** `s` is the exact row sum. If the test at `x` accepts the upper side `v`
and `v ≤ h`, it accepts the upper side `h`, provided `0 ≤ g ≤ 1`. The limit itself can be smaller
at `h`, because `|h|` can be smaller than `|v|`. For lower sides use it with `-s`, `-v` and `-h`. -/
theorem rowLim_hull {t g u : ℝ} {a : Fin n → ℝ} {v h s : ℝ} {x : Fin n → ℝ} (hg : 0 ≤ g)
    (hg1 : g ≤ 1) (hvh : v ≤ h) (hs : s - v ≤ rowLim t g u a v x) :
    s - h ≤ rowLim t g u a h x := by
  unfold rowLim at *
  have h1 : |v| ≤ |h| + (h - v) := by
    have := abs_sub_abs_le_abs_sub v h
    rw [abs_sub_comm, abs_of_nonneg (sub_nonneg.mpr hvh)] at this
    linarith
  nlinarith [mul_le_mul_of_nonneg_left h1 hg, mul_nonneg (sub_nonneg.mpr hg1) (sub_nonneg.mpr hvh)]

/-! ### An instance -/

/-- One variable in `[0, 1]`, the row `x ≤ -8` with weight 1, threshold 4, no infinite bound. -/
noncomputable def exInput : FInput 1 0 1 where
  AE := fun j => j.elim0
  AI := fun _ _ => 0x3FF0000000000000
  bE := fun j => j.elim0
  bI := fun _ => 0xC020000000000000
  lo := fun _ => 0
  hi := fun _ => 0x3FF0000000000000
  yE := fun j => j.elim0
  yI := fun _ => 0x3FF0000000000000
  T := 0x4010000000000000
  B := ⊤

theorem wv_one : wv 0x3FF0000000000000 = 1 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

theorem wv_zero : wv 0 = 0 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

theorem wv_four : wv 0x4010000000000000 = 4 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

theorem wv_neg_eight : wv 0xC020000000000000 = -8 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

/-- **The hypotheses can be met**: for `exInput` the exact test returns `true`, and with `t = 1`,
`g = 1/4`, `u = 0` and `X = 1` the threshold 4 is at least the weighted limit `13/4`. So no `x` in
`[0, 1]` has `x + 8 ≤ 1 + (x + 8) / 4`. A small instance: one row, no equality, no row of weight 0,
no infinite side. -/
theorem margin_example : exInput.AllFinite ∧ exInput.exceeds = true ∧
    (∑ j, wv (exInput.yI j) * (1 + (1 / 4 *
      (∑ i, |wv (exInput.AI j i)| * 1 + |wv (exInput.bI j)|) + 0)) ≤ wv exInput.T) ∧
    ∀ x : ℝ, 0 ≤ x → x ≤ 1 → ¬ (x + 8 ≤ 1 + (x + 8) / 4) := by
  have hf : exInput.AllFinite := by
    refine ⟨fun j => j.elim0, fun _ _ => ?_, fun j => j.elim0, fun _ => ?_, fun j => j.elim0,
      fun _ => ?_, ?_⟩ <;> norm_num [exInput, Fin64, biasedOf]
  have hw : ∀ i, exInput.w i = 1 := fun i => by
    simp [FInput.w, exInput, wv_one]
  have hex : exInput.exceeds = true := by
    rw [exceeds_iff hf (by norm_num)]
    refine ⟨fun i _ => ?_, ?_⟩
    · rw [FInput.cw, hw]
      simp [exInput, FInput.sideOk, Fin64, biasedOf, wv_zero]
    · simp only [FInput.S, FInput.cw, hw]
      simp [exInput, wv_one, wv_zero, wv_four, wv_neg_eight]; norm_num
  have hT : ∑ j, wv (exInput.yI j) * (1 + (1 / 4 *
      (∑ i, |wv (exInput.AI j i)| * 1 + |wv (exInput.bI j)|) + 0)) ≤ wv exInput.T := by
    simp [exInput, wv_one, wv_four, wv_neg_eight]; norm_num
  refine ⟨hf, hex, hT, fun x h0 h1 h => ?_⟩
  refine certifies_no_accepted exInput hf (by norm_num) (fun _ => by simp [exInput, wv_one]) 1
    (fun j => j.elim0) (fun j => j.elim0) (fun _ => 1 / 4) (fun _ => 0) (fun _ => 1)
    (fun j => j.elim0) (fun _ => by norm_num) (by simpa using hT) hex (fun _ => x)
    (fun _ _ => by simpa [exInput, wv_zero] using h0)
    (fun _ _ => by simpa [exInput, wv_one] using h1) (fun j => j.elim0)
    (fun _ _ _ _ => by rw [abs_of_nonneg h0]; exact h1) (fun j => j.elim0) (fun _ => ?_)
  simp [exInput, rowLim, wv_one, wv_neg_eight, abs_of_nonneg h0]
  linarith

end QpKernelProofs.ExactAcc
