import Mathlib

/-!
# Prices divided by column norms: a common row factor and the unit of one variable

A rule for the entering variable orders the candidates by `|d_l| / ω_l`: the reduced cost `d_l`,
divided by the 2-norm `ω_l` of the stored column, or by 1 for a slack. The slack of row `i` has the
column `-e_i`, and it keeps this column when the rows are scaled. These statements say which
changes of units the order does not see.

* `mult_rows`, `score_rows`: the general form. All rows times `r > 0`, the costs of the structurals
  times `θ r`, those of the slacks times `θ`: the multipliers and every score are multiplied by `θ`,
  and every reduced cost keeps its sign.
* `score_rows_phase1`: with unchanged costs, and cost 0 for every structural, no score changes. In
  phase 1 the cost of a variable is `±1` if it violates a bound and else 0, so this is the case in
  which NO STRUCTURAL IS OUTSIDE ITS BOX.
* `score_rows_phase2`: with unchanged costs, and cost 0 for every slack, every score is divided by
  `r`.
* `score_column`, `price_column`: the column of one structural and its cost times `s > 0`: the
  multipliers and all scores stay the same, and every reduced cost keeps its sign. In phase 1 the
  cost has no unit, so there this covers only a variable that is inside its box.
* `same_best`: a common positive factor keeps the set of labels of largest score, so also the
  choice of the smallest label in it.
* `violated_needed`: without the condition of `score_rows_phase1` the order can change.

**Scope.** Exact arithmetic, a nonsingular basis, and no empty column among those that are scaled;
an empty column has weight 1 whatever the units are. The set of candidates is given. Nothing is said
about the ratio test, the number of iterations, or tolerances, which do not scale with the rows. No
code is claimed to order its candidates in this way.
-/

namespace QpKernelProofs

namespace PriceScale

open Matrix

variable {m n : Type*} [Fintype m] [DecidableEq m] [DecidableEq n]

/-- The stored column of a label: structural `inl j`, or slack `inr i` with the column `-e_i`. -/
def col (A : Matrix m n ℝ) : n ⊕ m → m → ℝ
  | .inl j => fun i => A i j
  | .inr i => Pi.single i (-1)

/-- The weight: the 2-norm of a structural column, 1 for a slack and for an empty column. -/
noncomputable def weight (A : Matrix m n ℝ) : n ⊕ m → ℝ
  | .inl j => if ∀ i, A i j = 0 then 1 else √(∑ i, A i j ^ 2)
  | .inr _ => 1

/-- `π` solves `Bᵀ π = c_B`; `b` lists the basic labels. -/
def IsMult (A : Matrix m n ℝ) (b : m → n ⊕ m) (c : n ⊕ m → ℝ) (π : m → ℝ) : Prop :=
  ∀ k, col A (b k) ⬝ᵥ π = c (b k)

/-- The basic columns are independent. -/
def Regular (A : Matrix m n ℝ) (b : m → n ⊕ m) : Prop :=
  ∀ v : m → ℝ, (∀ k, col A (b k) ⬝ᵥ v = 0) → v = 0

/-- The reduced cost `d_l = c_l - col_lᵀ π`. -/
def price (A : Matrix m n ℝ) (c : n ⊕ m → ℝ) (π : m → ℝ) (l : n ⊕ m) : ℝ :=
  c l - col A l ⬝ᵥ π

/-- The number that orders the candidates. -/
noncomputable def score (A : Matrix m n ℝ) (c : n ⊕ m → ℝ) (π : m → ℝ) (l : n ⊕ m) : ℝ :=
  |price A c π l| / weight A l

variable {A : Matrix m n ℝ} {b : m → n ⊕ m} {c c' : n ⊕ m → ℝ} {π π' : m → ℝ} {r s θ : ℝ}

omit [Fintype m] [DecidableEq n] in
/-- Scaling the rows scales a structural column. -/
theorem col_smul_inl (j : n) : col (r • A) (.inl j) = r • col A (.inl j) := by
  ext i; simp [col]

omit [DecidableEq n] in
/-- With an independent basis the multipliers are unique. -/
theorem Regular.unique (h : Regular A b) (h1 : IsMult A b c π) (h2 : IsMult A b c π') :
    π = π' := by
  have := h (π - π') fun k => by rw [dotProduct_sub, h1 k, h2 k, sub_self]
  exact sub_eq_zero.mp this

omit [DecidableEq m] [DecidableEq n] in
/-- The weight of a nonempty column scales with the rows. -/
theorem weight_smul [DecidableEq m] (hr : 0 < r) {j : n} (hj : ∃ i, A i j ≠ 0) :
    weight (r • A) (.inl j) = r * weight A (.inl j) := by
  have h1 : ¬ ∀ i, A i j = 0 := by push Not; exact hj
  have h2 : ¬ ∀ i, (r • A) i j = 0 := by
    obtain ⟨i, hi⟩ := hj
    exact fun h => (mul_ne_zero hr.ne' hi) (by simpa using h i)
  simp only [weight, h1, h2, ite_false]
  have : ∑ i, (r • A) i j ^ 2 = r ^ 2 * ∑ i, A i j ^ 2 := by
    rw [Finset.mul_sum]; exact Finset.sum_congr rfl fun i _ => by simp [mul_pow]
  rw [this, Real.sqrt_mul (sq_nonneg r), Real.sqrt_sq hr.le]

omit [DecidableEq n] in
/-- All rows times `r`, the costs of the structurals times `θ r`, those of the slacks times `θ`: the
multipliers are multiplied by `θ`. So they are unchanged for `θ = 1` and divided by `r` for
`θ = 1 / r`. -/
theorem mult_rows (hr : 0 < r) (hB : Regular A b)
    (hπ : IsMult A b c π) (hπ' : IsMult (r • A) b c' π')
    (hx : ∀ j, c' (.inl j) = θ * r * c (.inl j)) (hs : ∀ i, c' (.inr i) = θ * c (.inr i)) :
    π' = θ • π := by
  have hθπ : IsMult (r • A) b c' (θ • π) := fun k => by
    have h := hπ k
    rcases hk : b k with j | i
    · rw [hk] at h; rw [col_smul_inl, smul_dotProduct, dotProduct_smul, h, hx, smul_eq_mul,
        smul_eq_mul]; ring
    · rw [hk] at h; rw [hs, ← h, dotProduct_smul, smul_eq_mul]; rfl
  have hB' : Regular (r • A) b := fun v hv => hB v fun k => by
    have h := hv k
    rcases hk : b k with j | i
    · rw [hk, col_smul_inl, smul_dotProduct, smul_eq_mul] at h
      exact (mul_eq_zero.mp h).resolve_left hr.ne'
    · rw [hk] at h; exact h
  exact hB'.unique hπ' hθπ

omit [DecidableEq n] in
/-- **All rows times `r`, general form**: with costs as in `mult_rows` every score is multiplied by
`θ`, and every reduced cost keeps its sign. No structural column is empty. -/
theorem score_rows (hr : 0 < r) (hθ : 0 < θ) (hA : ∀ j, ∃ i, A i j ≠ 0) (hB : Regular A b)
    (hπ : IsMult A b c π) (hπ' : IsMult (r • A) b c' π')
    (hx : ∀ j, c' (.inl j) = θ * r * c (.inl j)) (hs : ∀ i, c' (.inr i) = θ * c (.inr i))
    (l : n ⊕ m) :
    score (r • A) c' π' l = θ * score A c π l ∧
      SignType.sign (price (r • A) c' π' l) = SignType.sign (price A c π l) := by
  obtain rfl := mult_rows hr hB hπ hπ' hx hs
  rcases l with j | i
  · have hp : price (r • A) c' (θ • π) (.inl j) = θ * r * price A c π (.inl j) := by
      rw [price, price, hx, col_smul_inl, smul_dotProduct, dotProduct_smul, smul_eq_mul,
        smul_eq_mul]; ring
    refine ⟨?_, by rw [hp, sign_mul, sign_pos (mul_pos hθ hr), one_mul]⟩
    rw [score, score, hp, weight_smul hr (hA j), abs_mul, abs_of_pos (mul_pos hθ hr)]
    field_simp
  · have hp : price (r • A) c' (θ • π) (.inr i) = θ * price A c π (.inr i) := by
      rw [price, price, hs, dotProduct_smul, smul_eq_mul, mul_sub]; rfl
    refine ⟨?_, by rw [hp, sign_mul, sign_pos hθ, one_mul]⟩
    rw [score, score, hp, abs_mul, abs_of_pos hθ]; simp [weight]

omit [DecidableEq n] in
/-- **All rows times `r`, phase 1**: the costs are unchanged, and the cost of every structural is 0,
that is, no structural is outside its box. Then no score changes. `violated_needed` shows that the
condition is needed. -/
theorem score_rows_phase1 (hr : 0 < r) (hA : ∀ j, ∃ i, A i j ≠ 0) (hB : Regular A b)
    (hπ : IsMult A b c π) (hπ' : IsMult (r • A) b c π') (hc : ∀ j, c (.inl j) = 0)
    (l : n ⊕ m) : score (r • A) c π' l = score A c π l := by
  simpa using (score_rows hr one_pos hA hB hπ hπ' (by simp [hc]) (by simp) l).1

omit [DecidableEq n] in
/-- **All rows times `r`, phase 2**: the costs are unchanged, and the cost of every slack is 0. Then
every score is divided by `r`. -/
theorem score_rows_phase2 (hr : 0 < r) (hA : ∀ j, ∃ i, A i j ≠ 0) (hB : Regular A b)
    (hπ : IsMult A b c π) (hπ' : IsMult (r • A) b c π') (hc : ∀ i, c (.inr i) = 0)
    (l : n ⊕ m) : score (r • A) c π' l = score A c π l / r := by
  rw [(score_rows hr (inv_pos.mpr hr) hA hB hπ hπ' (by simp [hr.ne']) (by simp [hc]) l).1]
  rw [div_eq_inv_mul]

/-- **The unit of one variable**: the column of the structural `j` and its cost are multiplied by
`s > 0`, everything else is unchanged. Then the multipliers and all scores are unchanged. In phase 1
the cost is `±1` or 0 and is not scaled, so there the statement applies (for `s ≠ 1`) only if the
cost of `j` is 0, that is, if `j` is inside its box. -/
theorem score_column (hs : 0 < s) (j : n) (hj : ∃ i, A i j ≠ 0) (hB : Regular A b)
    (hπ : IsMult A b c π)
    (hπ' : IsMult (A.updateCol j (s • A.col j)) b (Function.update c (.inl j) (s * c (.inl j))) π')
    (l : n ⊕ m) :
    π' = π ∧ score (A.updateCol j (s • A.col j)) (Function.update c (.inl j) (s * c (.inl j))) π' l
      = score A c π l := by
  set A' := A.updateCol j (s • A.col j) with hA'
  set c' := Function.update c (.inl j) (s * c (.inl j)) with hc'
  have h1 : col A' (.inl j) = s • col A (.inl j) := by ext i; simp [col, hA']
  have h2 : ∀ l, l ≠ .inl j → col A' l = col A l := by
    rintro (k | i) h
    · have : k ≠ j := fun e => h (by rw [e])
      ext i; simp [col, hA', this]
    · rfl
  have h3 : c' (.inl j) = s * c (.inl j) := by simp [hc']
  have h4 : ∀ l, l ≠ .inl j → c' l = c l := fun l h => by simp [hc', h]
  have hp : IsMult A' b c' π := fun k => by
    by_cases h : b k = .inl j
    · have := hπ k; rw [h] at this ⊢; rw [h1, h3, smul_dotProduct, this, smul_eq_mul]
    · rw [h2 _ h, h4 _ h]; exact hπ k
  have hB' : Regular A' b := fun v hv => hB v fun k => by
    have := hv k
    by_cases h : b k = .inl j
    · rw [h] at this ⊢; rw [h1, smul_dotProduct, smul_eq_mul] at this
      exact (mul_eq_zero.mp this).resolve_left hs.ne'
    · rwa [h2 _ h] at this
  obtain rfl := hB'.unique hπ' hp
  refine ⟨rfl, ?_⟩
  by_cases h : l = .inl j
  · subst h
    have hw : weight A' (.inl j) = s * weight A (.inl j) := by
      have := weight_smul (A := A) hs hj
      simpa [weight, hA'] using this
    rw [score, score, price, h1, h3, smul_dotProduct, smul_eq_mul, ← mul_sub, abs_mul,
      abs_of_pos hs, hw, mul_div_mul_left _ _ hs.ne']; rfl
  · have hw : weight A' l = weight A l := by
      rcases l with k | i
      · have hk : k ≠ j := fun e => h (by rw [e])
        simp [weight, hA', hk]
      · rfl
    rw [score, score, price, h2 _ h, h4 _ h, hw]; rfl

/-- **The unit of one variable, the signs**: under the change of `score_column` the reduced cost of
`j` is multiplied by `s`, and every other one is unchanged; so every reduced cost keeps its sign.
The hypothesis on the multipliers is `π' = π`, which `score_column` gives. -/
theorem price_column (hs : 0 < s) (j : n) (l : n ⊕ m) :
    price (A.updateCol j (s • A.col j)) (Function.update c (.inl j) (s * c (.inl j))) π l =
        (if l = .inl j then s else 1) * price A c π l ∧
      SignType.sign (price (A.updateCol j (s • A.col j))
        (Function.update c (.inl j) (s * c (.inl j))) π l) = SignType.sign (price A c π l) := by
  have h : price (A.updateCol j (s • A.col j)) (Function.update c (.inl j) (s * c (.inl j))) π l =
      (if l = .inl j then s else 1) * price A c π l := by
    by_cases hl : l = .inl j
    · subst hl
      have h1 : col (A.updateCol j (s • A.col j)) (.inl j) = s • col A (.inl j) := by
        ext i; simp [col]
      simp [price, h1, smul_dotProduct, mul_sub]
    · have h2 : col (A.updateCol j (s • A.col j)) l = col A l := by
        rcases l with k | i
        · have : k ≠ j := fun e => hl (by rw [e])
          ext i; simp [col, this]
        · rfl
      simp [price, h2, hl]
  refine ⟨h, ?_⟩
  rw [h, sign_mul]
  split_ifs <;> simp [sign_pos hs]

omit [Fintype m] [DecidableEq m] [DecidableEq n] in
/-- **The choice**: a common positive factor keeps the labels of largest score in any set. The two
sets of best labels are equal, so a tie that is broken by the smallest label is broken in the same
way. -/
theorem same_best {f g : n ⊕ m → ℝ} (hθ : 0 < θ) (h : ∀ l, g l = θ * f l) (K : Set (n ⊕ m))
    (l : n ⊕ m) : (∀ k ∈ K, g k ≤ g l) ↔ ∀ k ∈ K, f k ≤ f l := by
  simp only [h, mul_le_mul_iff_right₀ hθ]

/-- **The condition of `score_rows_phase1` is needed** (RULE-LEVEL, exact arithmetic). Two basic
variables have a phase-1 cost: a structural outside its box (cost 1) and a slack outside its box
(cost -1). Of the two nonbasic labels, the slack of row 0 has the larger score; after both rows are
multiplied by 4, the structural 1 has it. All other hypotheses hold. That the two labels are
candidates, which depends on the bounds, is not part of the statement. -/
theorem violated_needed :
    ∃ (A : Matrix (Fin 2) (Fin 2) ℝ) (b : Fin 2 → Fin 2 ⊕ Fin 2) (c : Fin 2 ⊕ Fin 2 → ℝ)
      (π π' : Fin 2 → ℝ), IsMult A b c π ∧ IsMult ((4 : ℝ) • A) b c π' ∧ Regular A b ∧
      (∀ j, ∃ i, A i j ≠ 0) ∧
      score A c π (.inl 1) < score A c π (.inr 0) ∧
      score ((4 : ℝ) • A) c π' (.inr 0) < score ((4 : ℝ) • A) c π' (.inl 1) := by
  refine ⟨!![1/2, 0; 0, 1], ![.inl 0, .inr 1], Sum.elim ![1, 0] ![0, -1], ![2, 1], ![1/2, 1],
    ?_, ?_, ?_, ?_, ?_, ?_⟩
  · intro k; fin_cases k <;> simp [col, dotProduct, Fin.sum_univ_two, Pi.single_apply]
  · intro k; fin_cases k <;> simp [col, dotProduct, Fin.sum_univ_two, Pi.single_apply]; norm_num
  · intro v hv
    have h0 := hv 0; have h1 := hv 1
    simp [col, dotProduct, Fin.sum_univ_two, Pi.single_apply] at h0 h1
    ext i; fin_cases i <;> simp [h0, h1]
  · intro j; fin_cases j
    · exact ⟨0, by norm_num⟩
    · exact ⟨1, by norm_num⟩
  · simp [score, price, weight, col, dotProduct, Fin.sum_univ_two, Pi.single_apply,
      Fin.forall_fin_two]
  · simp [score, price, weight, col, dotProduct, Fin.sum_univ_two, Pi.single_apply,
      Fin.forall_fin_two]
    norm_num

end PriceScale

end QpKernelProofs
