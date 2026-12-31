import QpKernelProofs.MarginBox

/-!
# Finite sides derived from the rows, and the certificate over the derived box

The exact certificate test needs a finite side of the box in every column whose weighted sum is not
zero. If a variable has no such side, one can be derived from a row. The derived side has to hold
for every point that passes the ROW TEST, not only for the points that satisfy the rows, and the
limit of that test (`rowLim`) grows with the variable that is bounded. The argument is not circular:
the term is moved to the side of the variable (a single row) or absorbed by a contraction (a block).

* `row_bound`, `row_bound_neg`: one row bounds one variable.
* `block_bound`: a square block of rows bounds its variables, with any matrix `C`.
* `steps_keep`: if each of several steps keeps every accepted point, so do all of them.
* `derived_excludes_weighted`: with a threshold that covers the weighted limits over the derived
  box, a `true` of the exact test excludes every point of the first box that is accepted by the
  weighted rows and by the rows that the derivation read.
* `derived_excludes`, `derived_excludes_tol`: the same with the acceptance of EVERY row of the
  input; the second for a threshold that covers the tolerance `t` only.

**What is not proved.** That every derived side keeps the accepted points is the hypothesis `hD`;
the module gives the inequalities for it, not the composition. All numbers are exact: a program has
to round its sides outwards and its threshold up. Which rows are read, in which order, and how
a block is found is outside. No code is claimed to derive such sides.
-/

open Finset

namespace QpKernelProofs.ExactAcc

/-- `s ↦ a s - g a |s|` is strictly increasing for `a > 0`, `0 ≤ g < 1`. -/
theorem le_of_shrunk {a g s q : ℝ} (ha : 0 < a) (hg : 0 ≤ g) (hg1 : g < 1)
    (h : a * s - g * (a * |s|) ≤ a * q - g * (a * |q|)) : s ≤ q := by
  by_contra hc
  push Not at hc
  have h1 : |s| - |q| ≤ s - q :=
    (abs_sub_abs_le_abs_sub s q).trans (le_of_eq (abs_of_pos (sub_pos.mpr hc)))
  have h2 : 0 < a * (s - q) := mul_pos ha (sub_pos.mpr hc)
  nlinarith [mul_le_mul_of_nonneg_left h1 (mul_nonneg hg ha.le), mul_pos h2 (sub_pos.mpr hg1)]

/-- **One row, upper bound.** `x` is accepted at the upper side `b`; `m j` is a lower bound of
`a_j x_j - g |a_j x_j|` for each other column; `q` passes one test. Then `x_k ≤ q`. The lower side
`l` of a row is the upper side `-l` of the row `-a`. For `a_k < 0` see `row_bound_neg`. -/
theorem row_bound {n : ℕ} {t g w b q : ℝ} {a x m : Fin n → ℝ} (k : Fin n) (hg : 0 ≤ g)
    (hg1 : g < 1) (hk : 0 < a k) (hacc : ∑ j, a j * x j - b ≤ rowLim t g w a b x)
    (hm : ∀ j, j ≠ k → m j ≤ a j * x j - g * (|a j| * |x j|))
    (hq : b + t + g * |b| + w - ∑ j ∈ univ.erase k, m j ≤ a k * q - g * (a k * |q|)) :
    x k ≤ q := by
  refine le_of_shrunk hk hg hg1 (le_trans ?_ hq)
  have h1 : ∑ j ∈ univ.erase k, m j ≤ ∑ j ∈ univ.erase k, (a j * x j - g * (|a j| * |x j|)) :=
    sum_le_sum fun j hj => hm j (ne_of_mem_erase hj)
  have h2 := add_sum_erase univ (fun j => a j * x j - g * (|a j| * |x j|)) (mem_univ k)
  have h3 : ∑ j, (a j * x j - g * (|a j| * |x j|)) =
      ∑ j, a j * x j - g * ∑ j, |a j| * |x j| := by rw [sum_sub_distrib, mul_sum]
  simp only [abs_of_pos hk] at h2
  unfold rowLim at hacc
  linarith [mul_add g (∑ j, |a j| * |x j|) |b|]

/-- **One row, lower bound.** The same for `a_k < 0`: then `q ≤ x_k`. -/
theorem row_bound_neg {n : ℕ} {t g w b q : ℝ} {a x m : Fin n → ℝ} (k : Fin n) (hg : 0 ≤ g)
    (hg1 : g < 1) (hk : a k < 0) (hacc : ∑ j, a j * x j - b ≤ rowLim t g w a b x)
    (hm : ∀ j, j ≠ k → m j ≤ a j * x j - g * (|a j| * |x j|))
    (hq : b + t + g * |b| + w - ∑ j ∈ univ.erase k, m j ≤ a k * q - g * (|a k| * |q|)) :
    q ≤ x k := by
  have h := row_bound (a := fun j => -a j) (x := fun j => -x j) (m := m) (q := -q) (t := t)
    (w := w) (b := b) k hg hg1 (by simpa using hk) (by simpa [rowLim] using hacc)
    (fun j hj => by simpa using hm j hj) (by
      have : |a k| = -a k := abs_of_neg hk
      rw [abs_neg]; rw [this] at hq; linarith)
  linarith

/-- **A block.** `D` is the block, `C` ANY matrix (for example a rounded inverse), `x0` any vector.
The row `i` of `D x` is known up to `rad i + g i (|D||x|)_i`; that an accepted row gives this is not
part of the statement. If one number `ν < 1` bounds the row sums of `E ≥ |I - C D| + |C| g |D|`, and
`T` is at least `(|x0 a| + r0 a) / (1 - ν)` for every `a`, then `x` lies in the stated interval. -/
theorem block_bound {κ : Type*} [Fintype κ] [DecidableEq κ] {D C E : κ → κ → ℝ}
    {x x0 r0 rad cen g : κ → ℝ} {ν T : ℝ} (hg : ∀ i, 0 ≤ g i) (hν : ν < 1)
    (hrow : ∀ i, |∑ j, D i j * x j - cen i| ≤ rad i + g i * ∑ j, |D i j| * |x j|)
    (hr0 : ∀ a, |∑ i, C a i * cen i - x0 a| + ∑ i, |C a i| * rad i ≤ r0 a)
    (hE : ∀ a b, |(if a = b then 1 else 0) - ∑ i, C a i * D i b| +
      ∑ i, |C a i| * (g i * |D i b|) ≤ E a b)
    (hsum : ∀ a, ∑ b, E a b ≤ ν) (hT : ∀ a, |x0 a| + r0 a ≤ (1 - ν) * T) (a : κ) :
    |x a - x0 a| ≤ r0 a + (∑ b, E a b) * T := by
  have key : ∀ a, |x a - x0 a| ≤ r0 a + ∑ b, E a b * |x b| := by
    intro a
    have e1 : x a - x0 a = ∑ b, ((if a = b then 1 else 0) - ∑ i, C a i * D i b) * x b +
        ∑ i, C a i * (∑ j, D i j * x j - cen i) + (∑ i, C a i * cen i - x0 a) := by
      have s1 : ∑ b, ((if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b) * x b =
          x a - ∑ i, C a i * ∑ j, D i j * x j := by
        simp only [sub_mul, sum_sub_distrib, ite_mul, one_mul, zero_mul, sum_ite_eq, mem_univ,
          ite_true, sum_mul, mul_sum]
        rw [sum_comm]
        simp only [mul_assoc]
      have s2 : ∑ i, C a i * (∑ j, D i j * x j - cen i) =
          ∑ i, C a i * ∑ j, D i j * x j - ∑ i, C a i * cen i := by
        simp only [mul_sub, sum_sub_distrib]
      rw [s1, s2]; ring
    have b1 : |∑ b, ((if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b) * x b| ≤
        ∑ b, |(if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b| * |x b| :=
      (abs_sum_le_sum_abs _ _).trans (le_of_eq (by simp only [abs_mul]))
    have b2 : |∑ i, C a i * (∑ j, D i j * x j - cen i)| ≤
        ∑ i, |C a i| * rad i + ∑ b, (∑ i, |C a i| * (g i * |D i b|)) * |x b| := by
      refine (abs_sum_le_sum_abs _ _).trans ?_
      have : ∑ b, (∑ i, |C a i| * (g i * |D i b|)) * |x b| =
          ∑ i, |C a i| * (g i * ∑ j, |D i j| * |x j|) := by
        simp only [sum_mul, mul_sum]
        rw [sum_comm]
        simp only [mul_assoc]
      rw [this, ← sum_add_distrib]
      refine sum_le_sum fun i _ => ?_
      rw [abs_mul, ← mul_add]
      exact mul_le_mul_of_nonneg_left (hrow i) (abs_nonneg _)
    have b3 : ∑ b, |(if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b| * |x b| +
        ∑ b, (∑ i, |C a i| * (g i * |D i b|)) * |x b| ≤ ∑ b, E a b * |x b| := by
      rw [← sum_add_distrib]
      refine sum_le_sum fun b _ => ?_
      rw [← add_mul]
      exact mul_le_mul_of_nonneg_right (hE a b) (abs_nonneg _)
    rw [e1]
    have t1 := abs_add_le (∑ b, ((if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b) * x b +
        ∑ i, C a i * (∑ j, D i j * x j - cen i)) (∑ i, C a i * cen i - x0 a)
    have t2 := abs_add_le (∑ b, ((if a = b then (1 : ℝ) else 0) - ∑ i, C a i * D i b) * x b)
        (∑ i, C a i * (∑ j, D i j * x j - cen i))
    linarith [hr0 a]
  have hE0 : ∀ a b, 0 ≤ E a b := fun a b => le_trans (add_nonneg (abs_nonneg _)
    (sum_nonneg fun i _ => mul_nonneg (abs_nonneg _) (mul_nonneg (hg i) (abs_nonneg _)))) (hE a b)
  obtain ⟨c, -, hc⟩ := exists_max_image univ (fun b => |x b|) ⟨a, mem_univ a⟩
  have hs : ∀ d M, (∀ b, |x b| ≤ M) → ∑ b, E d b * |x b| ≤ (∑ b, E d b) * M := by
    intro d M hM
    rw [sum_mul]
    exact sum_le_sum fun b _ => mul_le_mul_of_nonneg_left (hM b) (hE0 d b)
  have hM : |x c| ≤ T := by
    have h1 := hs c |x c| fun b => hc b (mem_univ b)
    have h2 := mul_le_mul_of_nonneg_right (hsum c) (abs_nonneg (x c))
    have h3 : |x c| ≤ |x0 c| + |x c - x0 c| := by
      have := abs_add_le (x0 c) (x c - x0 c)
      rwa [add_sub_cancel] at this
    have h4 : (1 - ν) * |x c| ≤ (1 - ν) * T := by linarith [key c, hT c]
    exact le_of_mul_le_mul_left h4 (by linarith)
  linarith [key a, hs a T fun b => (hc b (mem_univ b)).trans hM]

/-- Acceptance of `x` by ALL rows of `I`, at the sides that `I` holds. Rows of weight 0 are
included, also one whose number only stands for a side that does not exist. -/
def Accepts {n me mi : ℕ} (I : FInput n me mi) (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ)
    (x : Fin n → ℝ) : Prop :=
  (∀ j, |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤
    rowLim t (gE j) (uE j) (fun i => wv (I.AE j i)) (wv (I.bE j)) x) ∧
  ∀ j, ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤
    rowLim t (gI j) (uI j) (fun i => wv (I.AI j i)) (wv (I.bI j)) x

/-- `x` lies in the box that the verifier reads. -/
def InBox {n me mi : ℕ} (I : FInput n me mi) (x : Fin n → ℝ) : Prop :=
  (∀ i, I.sideOk (I.lo i) → wv (I.lo i) ≤ x i) ∧ ∀ i, I.sideOk (I.hi i) → x i ≤ wv (I.hi i)

/-- **Several steps.** `B 0` is the first box. If every step keeps every accepted point, an accepted
point of the first box lies in each `B k`. -/
theorem steps_keep {α : Type*} {Acc : α → Prop} {B : ℕ → α → Prop}
    (h : ∀ k x, Acc x → B k x → B (k + 1) x) (k : ℕ) {x : α} (ha : Acc x) (h0 : B 0 x) : B k x := by
  induction k with
  | zero => exact h0
  | succ k ih => exact h k x ha ih

variable {n me mi : ℕ}

/-- **The certificate over the derived box, limit margin, all rows.** `I` holds the DERIVED box and
the rows; `Box` is the first box. No point of `Box` is accepted by ALL rows of `I`. If `I` has a row
of weight 0 that stands for a side that does not exist, use `derived_excludes_weighted`. -/
theorem derived_excludes (I : FInput n me mi) (Box : (Fin n → ℝ) → Prop) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (X : Fin n → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j)
    (hT : ∑ j, |wv (I.yE j)| *
          (t + (gE j * (∑ i, |wv (I.AE j i)| * X i + |wv (I.bE j)|) + uE j)) +
        ∑ j, wv (I.yI j) *
          (t + (gI j * (∑ i, |wv (I.AI j i)| * X i + |wv (I.bI j)|) + uI j)) ≤ wv I.T)
    (hex : I.exceeds = true)
    (hD : ∀ x, Box x → Accepts I t gE uE gI uI x → InBox I x)
    (hXE : ∀ x, InBox I x → ∀ j i, wv (I.yE j) ≠ 0 → wv (I.AE j i) ≠ 0 → |x i| ≤ X i)
    (hXI : ∀ x, InBox I x → ∀ j i, wv (I.yI j) ≠ 0 → wv (I.AI j i) ≠ 0 → |x i| ≤ X i)
    (x : Fin n → ℝ) (hx : Box x) : ¬ Accepts I t gE uE gI uI x := fun ha =>
  certifies_no_accepted I hf hN hyI t gE uE gI uI X hgE hgI hT hex x (hD x hx ha).1 (hD x hx ha).2
    (hXE x (hD x hx ha)) (hXI x (hD x hx ha)) ha.1 ha.2

/-- **The same with a margin that only covers `t`.** No point of `Box` meets EVERY row of `I` within
`t`. The derived box may use the full limits (`gE uE gI uI`). Rows of weight 0 are included here
too: the statement is not enough if one of them stands for a side that does not exist. -/
theorem derived_excludes_tol (I : FInput n me mi) (Box : (Fin n → ℝ) → Prop) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j) (huE : ∀ j, 0 ≤ uE j) (huI : ∀ j, 0 ≤ uI j)
    (hT : (∑ j, |wv (I.yE j)| + ∑ j, wv (I.yI j)) * t ≤ wv I.T) (hex : I.exceeds = true)
    (hD : ∀ x, Box x → Accepts I t gE uE gI uI x → InBox I x) (x : Fin n → ℝ) (hx : Box x) :
    ¬ ((∀ j, |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤ t) ∧
      ∀ j, ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤ t) := by
  rintro ⟨h1, h2⟩
  have hl : ∀ {g u b : ℝ} {a : Fin n → ℝ}, 0 ≤ g → 0 ≤ u → t ≤ rowLim t g u a b x := by
    intro g u b a hg hu
    have : 0 ≤ g * (∑ j, |a j| * |x j| + |b|) := by positivity
    unfold rowLim; linarith
  have hb := hD x hx ⟨fun j => (h1 j).trans (hl (hgE j) (huE j)),
    fun j => (h2 j).trans (hl (hgI j) (huI j))⟩
  refine certifies_no_accepted I hf hN hyI t 0 0 0 0 (fun i => |x i|) (by simp) (by simp) ?_ hex x
    hb.1 hb.2 (fun _ _ _ _ => le_rfl) (fun _ _ _ _ => le_rfl) ?_ ?_
  · simpa [← sum_mul, ← add_mul] using hT
  · simpa [rowLim] using h1
  · simpa [rowLim] using h2

/-- Acceptance of `x` by the rows in `SE` and `SI` only. -/
def AcceptsOn (I : FInput n me mi) (SE : Fin me → Prop) (SI : Fin mi → Prop) (t : ℝ)
    (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (x : Fin n → ℝ) : Prop :=
  (∀ j, SE j → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤
    rowLim t (gE j) (uE j) (fun i => wv (I.AE j i)) (wv (I.bE j)) x) ∧
  ∀ j, SI j → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤
    rowLim t (gI j) (uI j) (fun i => wv (I.AI j i)) (wv (I.bI j)) x

/-- **The certificate over the derived box, limit margin.** `I` holds the derived box and the rows,
`Box` is the first box, `SE` and `SI` hold every row of nonzero weight (`hSE`, `hSI`) and every row
that the derivation read (`hD`). No point of `Box` is accepted by these rows. Nothing is assumed of
the other rows. A row that was read has to be a row of `I`, with the side that was read. -/
theorem derived_excludes_weighted (I : FInput n me mi) (Box : (Fin n → ℝ) → Prop)
    (SE : Fin me → Prop) (SI : Fin mi → Prop) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (X : Fin n → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j)
    (hT : ∑ j, |wv (I.yE j)| *
          (t + (gE j * (∑ i, |wv (I.AE j i)| * X i + |wv (I.bE j)|) + uE j)) +
        ∑ j, wv (I.yI j) *
          (t + (gI j * (∑ i, |wv (I.AI j i)| * X i + |wv (I.bI j)|) + uI j)) ≤ wv I.T)
    (hex : I.exceeds = true) (hSE : ∀ j, wv (I.yE j) ≠ 0 → SE j)
    (hSI : ∀ j, wv (I.yI j) ≠ 0 → SI j)
    (hD : ∀ x, Box x → AcceptsOn I SE SI t gE uE gI uI x → InBox I x)
    (hXE : ∀ x, InBox I x → ∀ j i, wv (I.yE j) ≠ 0 → wv (I.AE j i) ≠ 0 → |x i| ≤ X i)
    (hXI : ∀ x, InBox I x → ∀ j i, wv (I.yI j) ≠ 0 → wv (I.AI j i) ≠ 0 → |x i| ≤ X i)
    (x : Fin n → ℝ) (hx : Box x) : ¬ AcceptsOn I SE SI t gE uE gI uI x := fun ha =>
  certifies_no_accepted_weighted I hf hN hyI t gE uE gI uI X hgE hgI hT hex x (hD x hx ha).1
    (hD x hx ha).2 (hXE x (hD x hx ha)) (hXI x (hD x hx ha)) (fun j h => ha.1 j (hSE j h))
    (fun j h => ha.2 j (hSI j h))

end QpKernelProofs.ExactAcc
