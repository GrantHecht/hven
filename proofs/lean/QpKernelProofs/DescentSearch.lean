import Mathlib

/-!
# The search for a way down at a finished point

The code is `Solve::leave_point`, `ask_label`, `own_way`, `step_down`, `keep_end` and
`give_kept_end` (`src/qp/kernel/second_order_release.cpp`). A solve has reached a point that passes
its four tests, and the second order is not verified. Each label that the first order does not hold
is asked, alone, for a direction along which the objective falls by its curvature. A step is made
only if everything was read before; the point is kept meanwhile.

* `fall_of_step`: what the numbers of `step_down` promise. The step is made only if the exact change
  of the stored points is negative as well, and `kept_end` needs that alone.
* `activity_end`, `own_way_bound`: no feasible step along the direction is longer than the way that
  `own_way` computes.
* `none_found`: **what `kNoneFound` says of one label**: along every such step the curvature takes
  away at most the limit for each unit that the label moves. `upper_end_is_wrong`,
  `rate_is_needed`: LOGICAL COUNTERMODELS to a weaker test.
* `singles_miss`: RULE-LEVEL. **`kNoneFound` is no proof of a minimizer**: two labels together can
  have a way down where neither has one alone, as `DescentSearch` says.
  `singles_complete`: when the single labels do suffice.
* `kept_end`: the end that is returned is an answer, a proved ray or a defect, or its stored value
  is at most that of the first end that was kept. `optimal_can_be_higher`: RULE-LEVEL, the value of
  an answer is not compared.

**Gaps.** Exact numbers for `fall_of_step`, `activity_end` and `none_found`; the code rounds each of
their terms to the safe side (`mul_up`, `div_up`, `mul_dn`) and encloses the curvature
(`exact_line_model`), and the direction itself is a computed one: the statements hold for the stored
direction, whatever its errors. That the slope is at most 0 is known only to the tolerance of the
tests. The comparisons of the kept end are exact (`exact_change`). The search stops at a share of
the work of the solve, and then its word is `kStopped`. That the releases end is the matter of the
ledger (`ReleaseLedger.lean`): each writes its line. -/

namespace QpKernelProofs.DescentSearch

open Finset Matrix

/-! ### The step -/

/-- The change along the line is `γ α + κ α² / 2`. With `κ ≤ κhi < 0` and half of `|κhi| α` above
the limit `L`, the fall is above `(L - γhi) α`; with a slope of at most 0 it is above `L α`. -/
theorem fall_of_step {γ γhi κ κhi α L : ℝ} (hγ : γ ≤ γhi) (hκ : κ ≤ κhi) (h2 : 0 < α)
    (h3 : L < 1 / 2 * -κhi * α) : (L - γhi) * α < -(γ * α + κ * α ^ 2 / 2) := by
  have h4 := mul_lt_mul_of_pos_right h3 h2
  have h5 := mul_le_mul_of_nonneg_right hγ h2.le
  have h6 := mul_le_mul_of_nonneg_right hκ (sq_nonneg α)
  nlinarith

/-- LOGICAL COUNTERMODEL: with a slope above 0 the numbers of the curvature give no fall, so the end
point is compared as well. -/
theorem no_fall_with_slope : ∃ γ κ α L : ℝ, κ < 0 ∧ 0 < α ∧ 0 < L ∧ L < 1 / 2 * -κ * α ∧
    0 < γ * α + κ * α ^ 2 / 2 :=
  ⟨2, -1, 1, 1 / 4, by norm_num, by norm_num, by norm_num, by norm_num, by norm_num⟩

/-! ### The way of a label -/

/-- A row without a side goes as far as its activity over the box: `room` of `own_way`. -/
theorem activity_end {κ : Type*} [Fintype κ] {a x z l u : κ → ℝ}
    (hz : ∀ j, l j ≤ z j ∧ z j ≤ u j) :
    ∑ j, a j * z j ≤
      ∑ j, a j * x j + ∑ j, |a j| * (if 0 < a j then u j - x j else x j - l j) := by
  rw [← sum_add_distrib]
  refine sum_le_sum fun j _ => ?_
  obtain ⟨h1, h2⟩ := hz j
  split_ifs with h
  · rw [abs_of_pos h]; nlinarith
  · rw [abs_of_nonpos (not_lt.1 h)]; nlinarith [not_lt.1 h]

/-- The label stands at `s` and moves by at least `r > 0` for each unit of the step. If its value
can rise by at most `w`, the step is at most `w / r`. -/
theorem own_way_bound {s s' r w t : ℝ} (hr : 0 < r) (hd : s + r * t ≤ s') (hw : s' ≤ s + w) :
    t ≤ w / r := by
  rw [le_div_iff₀ hr]; linarith

/-- **A label that was asked and has no way down.** `κlo` is a lower end of the curvature, `W` at
least the way of the label and the step to the first side, `r` the least rate. Along a step `t`
that is feasible, or no longer than to the first side, the curvature takes away at most `L` for each
unit that the label moves. -/
theorem none_found {κlo κ r t W L : ℝ} (hκ : κlo ≤ κ) (hr : 0 < r) (ht : 0 ≤ t) (hL : 0 ≤ L)
    (hW : t ≤ W) (hN : κlo < 0 → 1 / 2 * -κlo * W ≤ L * min 1 r) :
    -(κ * t ^ 2 / 2) ≤ L * (r * t) := by
  have h2 := mul_le_mul_of_nonneg_right hκ (sq_nonneg t)
  rcases lt_or_ge κlo 0 with h3 | h3
  · have h4 := hN h3
    have h5 : L * min 1 r ≤ L * r := mul_le_mul_of_nonneg_left (min_le_right _ _) hL
    have h6 : -κlo * t ≤ -κlo * W := mul_le_mul_of_nonneg_left hW (by linarith)
    have h7 : -κlo * t / 2 * t ≤ L * r * t := mul_le_mul_of_nonneg_right (by linarith) ht
    nlinarith
  · have h4 : 0 ≤ κlo * t ^ 2 := mul_nonneg h3 (sq_nonneg t)
    have h5 : 0 ≤ L * (r * t) := by positivity
    linarith

/-- LOGICAL COUNTERMODEL. With the upper end of the curvature in the test the bound is false: `κ`
in `[-3, -1]`, `W = 1`, `L = 1`. -/
theorem upper_end_is_wrong : ∃ κlo κ κhi W L : ℝ, κlo ≤ κ ∧ κ ≤ κhi ∧ κhi < 0 ∧
    1 / 2 * -κhi * W ≤ L ∧ L * W < -(κ * W ^ 2 / 2) :=
  ⟨-3, -3, -1, 1, 1, by norm_num, by norm_num, by norm_num, by norm_num, by norm_num⟩

/-- LOGICAL COUNTERMODEL. And with `L` in place of `L min 1 r`. -/
theorem rate_is_needed : ∃ κ r W L : ℝ, κ < 0 ∧ 0 < r ∧ r < 1 ∧ 1 / 2 * -κ * W ≤ L ∧
    L * (r * W) < -(κ * W ^ 2 / 2) :=
  ⟨-(3 / 2), 1 / 2, 2, 2, by norm_num, by norm_num, by norm_num, by norm_num, by norm_num⟩

/-! ### What single labels find -/

section Singles

variable {ι : Type*} [Fintype ι] [DecidableEq ι]

/-- `W i`: the label stands at a side and can only go inward. The others are temporaries. -/
def InCone (W : ι → Prop) (v : ι → ℝ) : Prop := ∀ i, W i → 0 ≤ v i

/-- `P i j` is the curvature between the directions of two labels. If no temporary is coupled with
another label and no two sides have a negative entry, then some direction of the cone has negative
curvature if and only if a single label has. Curvature only: nothing is said about the fall. -/
theorem singles_complete {P : Matrix ι ι ℝ} {W : ι → Prop} (hs : P.IsSymm)
    (h1 : ∀ t j, ¬W t → j ≠ t → P t j = 0) (h2 : ∀ i j, W i → W j → i ≠ j → 0 ≤ P i j) :
    (∃ v, InCone W v ∧ v ⬝ᵥ P *ᵥ v < 0) ↔ ∃ i, P i i < 0 := by
  constructor
  · rintro ⟨v, hv, hn⟩
    by_contra hc
    simp only [not_exists, not_lt] at hc
    refine absurd hn (not_lt.mpr ?_)
    simp only [dotProduct, mulVec, mul_sum]
    refine sum_nonneg fun i _ => sum_nonneg fun j _ => ?_
    by_cases hij : i = j
    · subst hij
      nlinarith [mul_nonneg (hc i) (mul_self_nonneg (v i))]
    · by_cases hi : W i
      · by_cases hj : W j
        · exact mul_nonneg (hv i hi) (mul_nonneg (h2 i j hi hj hij) (hv j hj))
        · rw [← hs.apply i j, h1 j i hj hij]
          simp
      · rw [h1 i j hi (Ne.symm hij)]
        simp
  · rintro ⟨i, hi⟩
    refine ⟨Pi.single i 1, fun j _ => ?_, ?_⟩
    · by_cases hj : j = i
      · subst hj; simp
      · simp [Pi.single_eq_of_ne hj]
    · simpa using hi

/-- RULE-LEVEL: a limit of the search of the code, which asks one label at a time. Two temporaries
with the curvatures 0 and an entry 1 between them: no single label has a way down, and both together
have one. -/
theorem singles_miss : ∃ P : Matrix (Fin 2) (Fin 2) ℝ, P.IsSymm ∧
    (∃ v, InCone (fun _ => False) v ∧ v ⬝ᵥ P *ᵥ v < 0) ∧ ¬∃ i, P i i < 0 := by
  refine ⟨!![0, 1; 1, 0], ?_, ⟨![1, -1], fun _ h => h.elim, ?_⟩, ?_⟩
  · ext i j
    fin_cases i <;> fin_cases j <;> rfl
  · simp [dotProduct, mulVec, Fin.sum_univ_two]
  · rintro ⟨i, hi⟩
    fin_cases i <;> simp at hi

end Singles

/-! ### The kept end -/

section KeptEnd

variable {X : Type*}

/-- `falls a b` is the answer of `exact_change` from `a` to `b`: false also if nothing could be
decided. -/
def Sound (q : X → ℝ) (falls : X → X → Bool) : Prop := ∀ a b, falls a b = true → q b < q a

/-- `keep_end`: a later end replaces the kept one only on a strict fall. -/
def keep (falls : X → X → Bool) (k e : X) : X := if falls k e then e else k

/-- How a solve ends that has kept a point. `stands`: an answer, a ray with a proof, or a defect
(`stands_beside_a_kept_end`). `same`: the word of the kept end again. `worse`: everything else. -/
inductive Final | stands | same | worse

/-- `give_kept_end`: `e₀` is the first end that was left, `es` the later ones, `f` the last. -/
def result (falls : X → X → Bool) (e₀ : X) (es : List X) (f : X) : Final → X
  | .stands => f
  | .same => keep falls (es.foldl (keep falls) e₀) f
  | .worse => es.foldl (keep falls) e₀

theorem keep_le {q : X → ℝ} {falls : X → X → Bool} (hf : Sound q falls) (k e : X) :
    q (keep falls k e) ≤ q k := by
  unfold keep
  split_ifs with h
  · exact (hf k e h).le
  · exact le_rfl

theorem slot_le {q : X → ℝ} {falls : X → X → Bool} (hf : Sound q falls) (es : List X) (k : X) :
    q (es.foldl (keep falls) k) ≤ q k := by
  induction es generalizing k with
  | nil => exact le_rfl
  | cons a es ih => exact (ih (keep falls k a)).trans (keep_le hf k a)

/-- **The end that is returned**, unless the last one stands of itself, is no higher than the first
end that was left. -/
theorem kept_end {q : X → ℝ} {falls : X → X → Bool} (hf : Sound q falls) (e₀ : X) (es : List X)
    (f : X) {kind : Final} (hk : kind ≠ .stands) : q (result falls e₀ es f kind) ≤ q e₀ := by
  cases kind with
  | stands => exact absurd rfl hk
  | same => exact (keep_le hf _ f).trans (slot_le hf es e₀)
  | worse => exact slot_le hf es e₀

/-- And it is one of the ends of the solve. -/
theorem kept_end_mem {falls : X → X → Bool} (e₀ : X) (es : List X) (f : X) (kind : Final) :
    result falls e₀ es f kind ∈ f :: e₀ :: es := by
  have key : ∀ (es : List X) (k : X), es.foldl (keep falls) k ∈ k :: es := by
    intro es
    induction es with
    | nil => simp
    | cons a es ih =>
      intro k
      have h := ih (keep falls k a)
      rw [List.foldl_cons]
      rcases List.mem_cons.1 h with h | h
      · rw [h]; unfold keep; split_ifs <;> simp
      · simp [h]
  cases kind with
  | stands => simp [result]
  | same =>
    simp only [result]
    unfold keep
    split_ifs
    · simp
    · exact List.mem_cons_of_mem _ (key es e₀)
  | worse => exact List.mem_cons_of_mem _ (key es e₀)

/-- RULE-LEVEL: a limit of the code, which does not compare the value of such an end. Not claimed,
and false: that a last end which stands of itself is no higher. -/
theorem optimal_can_be_higher : ∃ (q : Bool → ℝ) (falls : Bool → Bool → Bool) (e₀ f : Bool),
    Sound q falls ∧ q e₀ < q (result falls e₀ [] f .stands) :=
  ⟨fun b => if b then 1 else 0, fun _ _ => false, false, true, fun _ _ h => by simp at h,
    by simp [result]⟩

end KeptEnd

end QpKernelProofs.DescentSearch
