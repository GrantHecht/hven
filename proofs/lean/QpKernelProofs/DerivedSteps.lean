import QpKernelProofs.DerivedBox

/-!
# Derived sides: the steps between the inequalities and the certificate

`DerivedBox` has the inequalities for one row and for one block, and the certificate over a derived
box. Here are the steps from the first to the second. Here is also the certificate for a threshold
that covers the tolerance only, for an input in which rows of weight 0 stand for absent sides.

* `term_le`, `quot_le`, `row_side`: from finite sides of the other columns, and a quotient with the
  divisor `1 - g` or `1 + g`, to the bound of one column.
* `block_row`: from a row with two accepted sides to the hypothesis `hrow` of `block_bound`.
* `derived_excludes_of`: `derived_excludes_weighted` for ANY acceptance that includes the one of the
  weighted rows. So the rows that the derivation reads need not be rows of the verifier's input.
* `derived_excludes_tol_of`, `derived_excludes_tol_weighted`: the same for a margin that covers `t`.
* `derived_example`: the hypotheses can be met, with a side derived from a row of weight 0; and
  acceptance by the weighted rows alone does not suffice.

**What is not proved.** As in `DerivedBox`: all numbers are exact, and the choice of the rows, the
order and the blocks are outside. No code is claimed to derive such sides.
-/

open Finset

namespace QpKernelProofs.ExactAcc

/-- `p ↦ p - g |p|` is monotone: with a side `s` for which `a s ≤ a x` (the lower side for `a > 0`,
the upper for `a < 0`, any number for `a = 0`) the term at `s` is at most the term at `x`. -/
theorem term_le {a g s x : ℝ} (hg : 0 ≤ g) (hg1 : g ≤ 1) (h : a * s ≤ a * x) :
    a * s - g * (|a| * |s|) ≤ a * x - g * (|a| * |x|) := by
  rw [← abs_mul, ← abs_mul]
  have h1 := abs_sub_abs_le_abs_sub (a * x) (a * s)
  rw [abs_of_nonneg (sub_nonneg.mpr h)] at h1
  nlinarith [mul_le_mul_of_nonneg_left h1 hg, mul_nonneg (sub_nonneg.mpr hg1) (sub_nonneg.mpr h)]

/-- The quotient with its two divisors: `1 - g` for `r ≥ 0`, `1 + g` for `r < 0`. -/
theorem quot_le {a g q r : ℝ} (ha : 0 < a) (hg1 : g < 1)
    (h0 : 0 ≤ r → r ≤ a * (1 - g) * q) (h1 : r < 0 → r ≤ a * (1 + g) * q) :
    r ≤ a * q - g * (a * |q|) := by
  rcases le_or_gt 0 q with hq | hq
  · rw [abs_of_nonneg hq]
    rcases le_or_gt 0 r with hr | hr
    · linarith [h0 hr]
    · nlinarith [mul_nonneg (mul_nonneg ha.le (sub_pos.mpr hg1).le) hq]
  · rw [abs_of_neg hq]
    rcases le_or_gt 0 r with hr | hr
    · nlinarith [h0 hr, mul_pos (mul_pos ha (sub_pos.mpr hg1)) (neg_pos.mpr hq)]
    · linarith [h1 hr]

/-- **One read of a row**: `s j` is a needed side of every other column with an entry, `r` is at
least the right side, and `q` at least the quotient. Then `x_k ≤ q`. For `a_k < 0` use it with `-a`
and `-x`; for the lower side of a row with `-a` and `-b`. -/
theorem row_side {n : ℕ} {t g w b q r : ℝ} {a x s : Fin n → ℝ} (k : Fin n) (hg : 0 ≤ g)
    (hg1 : g < 1) (hk : 0 < a k) (hacc : ∑ j, a j * x j - b ≤ rowLim t g w a b x)
    (hs : ∀ j, j ≠ k → a j ≠ 0 → a j * s j ≤ a j * x j)
    (hr : b + t + g * |b| + w - ∑ j ∈ univ.erase k, (a j * s j - g * (|a j| * |s j|)) ≤ r)
    (h0 : 0 ≤ r → r ≤ a k * (1 - g) * q) (h1 : r < 0 → r ≤ a k * (1 + g) * q) : x k ≤ q := by
  refine row_bound k hg hg1 hk hacc (fun j hj => ?_) (hr.trans (quot_le hk hg1 h0 h1))
  by_cases ha : a j = 0
  · simp [ha]
  · exact term_le hg hg1.le (hs j hj ha)

/-- **A row of a block.** `c` lists the columns of the block. Both sides `l` and `u` of the row are
accepted; `mU` and `mL` are lower bounds of the terms of the other columns, for the upper and for
the lower side. If `cen ± rad` contains what is left, the row meets `hrow` of `block_bound`. -/
theorem block_row {κ : Type*} [Fintype κ] [DecidableEq κ] {n : ℕ} {t g w l u cen rad : ℝ}
    {a x mU mL : Fin n → ℝ} {c : κ → Fin n} (hc : Function.Injective c)
    (hu : ∑ j, a j * x j - u ≤ rowLim t g w a u x) (hl : l - ∑ j, a j * x j ≤ rowLim t g w a l x)
    (hU : ∀ j, j ∉ univ.image c → mU j ≤ a j * x j - g * (|a j| * |x j|))
    (hL : ∀ j, j ∉ univ.image c → mL j ≤ -(a j * x j) - g * (|a j| * |x j|))
    (h1 : u + t + g * |u| + w - ∑ j ∈ (univ.image c)ᶜ, mU j ≤ cen + rad)
    (h2 : cen - rad ≤ l - t - g * |l| - w + ∑ j ∈ (univ.image c)ᶜ, mL j) :
    |∑ i, a (c i) * x (c i) - cen| ≤ rad + g * ∑ i, |a (c i)| * |x (c i)| := by
  have split : ∀ f : Fin n → ℝ, ∑ j, f j = ∑ i, f (c i) + ∑ j ∈ (univ.image c)ᶜ, f j := fun f => by
    rw [← sum_add_sum_compl (univ.image c) f, sum_image fun i _ j _ h => hc h]
  have e1 := split fun j => a j * x j
  have e2 := split fun j => |a j| * |x j|
  have s1 := sum_le_sum fun j (hj : j ∈ (univ.image c)ᶜ) => hU j (mem_compl.mp hj)
  have s2 := sum_le_sum fun j (hj : j ∈ (univ.image c)ᶜ) => hL j (mem_compl.mp hj)
  rw [sum_sub_distrib, ← mul_sum] at s1 s2
  rw [sum_neg_distrib] at s2
  have e3 := congrArg (g * ·) e2
  simp only [mul_add] at e3
  unfold rowLim at hu hl
  rw [mul_add] at hu hl
  rw [abs_le]
  constructor <;> linarith

variable {n me mi : ℕ}

/-- **The certificate over the derived box, for any acceptance `Acc`** that includes the row test of
the weighted rows (`hWE`, `hWI`) and keeps the point in the derived box (`hD`). The rows that the
derivation read need not be rows of `I`: a side that the verifier does not get can be read too. -/
theorem derived_excludes_of (I : FInput n me mi) (Box Acc : (Fin n → ℝ) → Prop) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ) (X : Fin n → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j)
    (hT : ∑ j, |wv (I.yE j)| *
          (t + (gE j * (∑ i, |wv (I.AE j i)| * X i + |wv (I.bE j)|) + uE j)) +
        ∑ j, wv (I.yI j) *
          (t + (gI j * (∑ i, |wv (I.AI j i)| * X i + |wv (I.bI j)|) + uI j)) ≤ wv I.T)
    (hex : I.exceeds = true)
    (hWE : ∀ x, Acc x → ∀ j, wv (I.yE j) ≠ 0 → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤
      rowLim t (gE j) (uE j) (fun i => wv (I.AE j i)) (wv (I.bE j)) x)
    (hWI : ∀ x, Acc x → ∀ j, wv (I.yI j) ≠ 0 → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤
      rowLim t (gI j) (uI j) (fun i => wv (I.AI j i)) (wv (I.bI j)) x)
    (hD : ∀ x, Box x → Acc x → InBox I x)
    (hXE : ∀ x, InBox I x → ∀ j i, wv (I.yE j) ≠ 0 → wv (I.AE j i) ≠ 0 → |x i| ≤ X i)
    (hXI : ∀ x, InBox I x → ∀ j i, wv (I.yI j) ≠ 0 → wv (I.AI j i) ≠ 0 → |x i| ≤ X i)
    (x : Fin n → ℝ) (hx : Box x) : ¬ Acc x := fun ha =>
  certifies_no_accepted_weighted I hf hN hyI t gE uE gI uI X hgE hgI hT hex x (hD x hx ha).1
    (hD x hx ha).2 (hXE x (hD x hx ha)) (hXI x (hD x hx ha)) (hWE x ha) (hWI x ha)

/-- **The margin that only covers `t`, for any `Acc`** under which the weighted rows hold within
`t`. No bound on the size of `x` is needed. -/
theorem derived_excludes_tol_of (I : FInput n me mi) (Box Acc : (Fin n → ℝ) → Prop)
    (hf : I.AllFinite) (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (hT : (∑ j, |wv (I.yE j)| + ∑ j, wv (I.yI j)) * t ≤ wv I.T) (hex : I.exceeds = true)
    (hWE : ∀ x, Acc x → ∀ j, wv (I.yE j) ≠ 0 → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤ t)
    (hWI : ∀ x, Acc x → ∀ j, wv (I.yI j) ≠ 0 → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤ t)
    (hD : ∀ x, Box x → Acc x → InBox I x) (x : Fin n → ℝ) (hx : Box x) : ¬ Acc x := by
  intro ha
  refine certifies_no_accepted_weighted I hf hN hyI t 0 0 0 0 (fun i => |x i|) (by simp) (by simp)
    ?_ hex x (hD x hx ha).1 (hD x hx ha).2 (fun _ _ _ _ => le_rfl) (fun _ _ _ _ => le_rfl)
    (fun j h => ?_) (fun j h => ?_)
  · simpa [← sum_mul, ← add_mul] using hT
  · simpa [rowLim] using hWE x ha j h
  · simpa [rowLim] using hWI x ha j h

/-- **The margin that only covers `t`, for the rows in `SE` and `SI`**, as in
`derived_excludes_weighted`: they hold every row of nonzero weight and every row that the derivation
read. No point of the box `Box` meets these rows within `t`. Nothing is assumed of the other rows,
so an absent side may stand in `I` as any finite number with weight 0. -/
theorem derived_excludes_tol_weighted (I : FInput n me mi) (Box : (Fin n → ℝ) → Prop)
    (SE : Fin me → Prop) (SI : Fin mi → Prop) (hf : I.AllFinite)
    (hN : n * (me + mi) + me + mi + 1 ≤ 2 ^ 254) (hyI : ∀ j, 0 ≤ wv (I.yI j))
    (t : ℝ) (gE uE : Fin me → ℝ) (gI uI : Fin mi → ℝ)
    (hgE : ∀ j, 0 ≤ gE j) (hgI : ∀ j, 0 ≤ gI j) (huE : ∀ j, 0 ≤ uE j) (huI : ∀ j, 0 ≤ uI j)
    (hT : (∑ j, |wv (I.yE j)| + ∑ j, wv (I.yI j)) * t ≤ wv I.T) (hex : I.exceeds = true)
    (hSE : ∀ j, wv (I.yE j) ≠ 0 → SE j) (hSI : ∀ j, wv (I.yI j) ≠ 0 → SI j)
    (hD : ∀ x, Box x → AcceptsOn I SE SI t gE uE gI uI x → InBox I x)
    (x : Fin n → ℝ) (hx : Box x) :
    ¬ ((∀ j, SE j → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤ t) ∧
      ∀ j, SI j → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤ t) := by
  have hl : ∀ {g u b : ℝ} {a x : Fin n → ℝ}, 0 ≤ g → 0 ≤ u → t ≤ rowLim t g u a b x := by
    intro g u b a x hg hu
    have : 0 ≤ g * (∑ j, |a j| * |x j| + |b|) := by positivity
    unfold rowLim; linarith
  exact derived_excludes_tol_of I Box
    (fun x => (∀ j, SE j → |∑ i, wv (I.AE j i) * x i - wv (I.bE j)| ≤ t) ∧
      ∀ j, SI j → ∑ i, wv (I.AI j i) * x i - wv (I.bI j) ≤ t)
    hf hN hyI t hT hex (fun _ ha j h => ha.1 j (hSE j h)) (fun _ ha j h => ha.2 j (hSI j h))
    (fun x hx ha => hD x hx ⟨fun j h => (ha.1 j h).trans (hl (hgE j) (huE j)),
      fun j h => (ha.2 j h).trans (hl (hgI j) (huI j))⟩) x hx

/-! ### An instance -/

/-- One variable with the DERIVED box `[0, 3]`, the rows `x ≤ 1` (weight 0) and `-x ≤ -8`
(weight 1), threshold 4. -/
noncomputable def exDerived : FInput 1 0 2 where
  AE := fun j => j.elim0
  AI := fun j _ => if j = 0 then 0x3FF0000000000000 else 0xBFF0000000000000
  bE := fun j => j.elim0
  bI := fun j => if j = 0 then 0x3FF0000000000000 else 0xC020000000000000
  lo := fun _ => 0
  hi := fun _ => 0x4008000000000000
  yE := fun j => j.elim0
  yI := fun j => if j = 0 then 0 else 0x3FF0000000000000
  T := 0x4010000000000000
  B := ⊤

theorem wv_three : wv 0x4008000000000000 = 3 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

theorem wv_neg_one : wv 0xBFF0000000000000 = -1 := by
  norm_num [wv, decode, biasedOf, fracOf, negOf, Dec.val]

/-- **The hypotheses of `derived_excludes_weighted` can be met.** The variable is only known to be
`≥ 0`. With `t = 1`, `g = 1/4`, `u = 0` the row `x ≤ 1`, which has weight 0, gives `x ≤ 3` for every
accepted point, and over `[0, 3]` the certificate holds with the threshold 4: no `x ≥ 0` is accepted
by both rows. LOGICAL COUNTERMODEL: the point 100 is accepted by the only row of nonzero weight, so
the acceptance of the rows that the derivation read cannot be left out. A small instance; `t` and
`g` are not those of a program. Not exercised: several variables, a block, an equality row, an
absent row side, a side that was read and is not a row of the input. -/
theorem derived_example :
    let Acc := fun S => AcceptsOn exDerived (fun _ => True) S 1 (fun _ => 0) (fun _ => 0)
      (fun _ => 1 / 4) (fun _ => 0)
    exDerived.exceeds = true ∧ (∀ x, 0 ≤ x 0 → Acc (fun _ => True) x → InBox exDerived x) ∧
      (∀ x, 0 ≤ x 0 → ¬ Acc (fun _ => True) x) ∧
      Acc (fun j => wv (exDerived.yI j) ≠ 0) (fun _ => 100) := by
  intro Acc
  have hf : exDerived.AllFinite := by
    refine ⟨fun j => j.elim0, fun j _ => ?_, fun j => j.elim0, fun j => ?_, fun j => j.elim0,
      fun j => ?_, ?_⟩
    · fin_cases j <;> norm_num [exDerived, Fin64, biasedOf]
    · fin_cases j <;> norm_num [exDerived, Fin64, biasedOf]
    · fin_cases j <;> norm_num [exDerived, Fin64, biasedOf]
    · norm_num [exDerived, Fin64, biasedOf]
  have hw : ∀ i, exDerived.w i = -1 := fun i => by
    simp [FInput.w, exDerived, wv_one, wv_zero, wv_neg_one, Fin.sum_univ_two]
  have hex : exDerived.exceeds = true := by
    rw [exceeds_iff hf (by norm_num)]
    refine ⟨fun i _ => ?_, ?_⟩
    · rw [FInput.cw, hw]
      norm_num [exDerived, FInput.sideOk, Fin64, biasedOf]
    · simp only [FInput.S, FInput.cw, hw]
      norm_num [exDerived, wv_one, wv_zero, wv_four, wv_neg_eight, wv_three, Fin.sum_univ_two]
  have hD : ∀ x, 0 ≤ x 0 → Acc (fun _ => True) x → InBox exDerived x := by
    intro x h0 ha
    have h := ha.2 0 trivial
    simp [exDerived, rowLim, wv_one, abs_of_nonneg h0] at h
    refine ⟨fun i _ => ?_, fun i _ => ?_⟩
    · obtain rfl := Subsingleton.elim i 0
      simpa [exDerived, wv_zero] using h0
    · obtain rfl := Subsingleton.elim i 0
      simp only [exDerived, wv_three]; linarith
  have hX : ∀ x, InBox exDerived x → ∀ i, |x i| ≤ 3 := by
    intro x hx i
    have h1 := hx.1 i (by norm_num [exDerived, FInput.sideOk, Fin64, biasedOf])
    have h2 := hx.2 i (by norm_num [exDerived, FInput.sideOk, Fin64, biasedOf])
    simp only [exDerived, wv_zero, wv_three] at h1 h2
    rwa [abs_of_nonneg h1]
  refine ⟨hex, hD, fun x h0 => ?_, fun j => j.elim0, fun j hj => ?_⟩
  · refine derived_excludes_weighted exDerived (fun x => 0 ≤ x 0) _ _ hf (by norm_num)
      (fun j => ?_) 1 _ _ _ _ (fun _ => 3) (fun j => j.elim0) (fun _ => by norm_num) ?_ hex
      (fun _ _ => trivial) (fun _ _ => trivial) hD (fun x hx _ i _ _ => hX x hx i)
      (fun x hx _ i _ _ => hX x hx i) x h0
    · fin_cases j <;> simp [exDerived, wv_one, wv_zero]
    · norm_num [exDerived, wv_one, wv_zero, wv_four, wv_neg_one, wv_neg_eight, Fin.sum_univ_two]
  · fin_cases j
    · simp [exDerived, wv_zero] at hj
    · norm_num [exDerived, rowLim, wv_neg_one, wv_neg_eight]

end QpKernelProofs.ExactAcc
