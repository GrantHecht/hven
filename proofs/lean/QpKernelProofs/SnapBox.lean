import QpKernelProofs.PhaseOneArith

/-!
# Entry box: a crossed pair within tolerance is snapped, and the window around the centre is ordered

A caller's pair of bounds with the lower bound above the upper one by at most a tolerance is replaced
by the single point `v = min (max (fl (fl (½·lo) + fl (½·up))) up) lo`. After that the box is `[l', u']`
with `l' ≤ u'`, and a window of half-width `Δ` around a centre `c ∈ [l', u']` is intersected with it.

**Names.** In a crossed pair the caller's UPPER bound `up` is the smaller number and the caller's LOWER
bound `lo` the larger one: the snapped value lies in `[up, lo]`.

* `snapValue_mem`, `snapValue_viol`: `up ≤ v ≤ lo`, and each original side is violated by at most
  `lo − up`. This is a fact of `min` and `max`: it holds for ANY number in place of the rounded midpoint,
  so nothing about halving or rounding is needed. `snapValue_rep`: `v` is a double.
* `snapValue_near_mid`: how close `v` is to the exact midpoint. The rounded midpoint is not always the
  best double (`½·lo` can underflow), so "no choice has a smaller larger-violation" holds only up to
  the stated rounding error.
* `window_ordered`: the finite window, with bounds that may be infinite. The rounded `c − Δ` and `c + Δ`
  stay on their sides of `c` because rounding is monotone and `c` is a double.
* `window_inf`: the infinite window is the box itself.
* `window_of_sides`: the general form over the extended reals, which also covers a finite `c ∓ Δ` that
  overflows to an infinity.
* `window_snapped`: a point box stays that point.

The abstract arithmetic model has no overflow; `min` and `max` of doubles are exact.
-/

namespace QpKernelProofs

namespace FPModel

variable (M : FPModel)

/-- The snapped value of a crossed pair: caller's lower bound `lo`, caller's upper bound `up`. -/
noncomputable def snapValue (lo up : ℝ) : ℝ :=
  min (max (M.fl (M.fl (1 / 2 * lo) + M.fl (1 / 2 * up))) up) lo

/-- **The snapped value lies between the crossed bounds.** -/
theorem snapValue_mem {lo up : ℝ} (h : up ≤ lo) :
    up ≤ M.snapValue lo up ∧ M.snapValue lo up ≤ lo :=
  ⟨le_min (le_max_right _ _) h, min_le_right _ _⟩

/-- Each original side is violated by at most the crossing. -/
theorem snapValue_viol {lo up tol : ℝ} (h : up ≤ lo) (htol : lo - up ≤ tol) :
    (0 ≤ lo - M.snapValue lo up ∧ lo - M.snapValue lo up ≤ tol) ∧
      0 ≤ M.snapValue lo up - up ∧ M.snapValue lo up - up ≤ tol := by
  obtain ⟨h1, h2⟩ := M.snapValue_mem h
  refine ⟨⟨?_, ?_⟩, ?_, ?_⟩ <;> linarith

/-- The snapped value is a double. -/
theorem snapValue_rep {lo up : ℝ} (hlo : M.rep lo) (hup : M.rep up) : M.rep (M.snapValue lo up) := by
  unfold snapValue
  rcases min_choice (max (M.fl (M.fl (1 / 2 * lo) + M.fl (1 / 2 * up))) up) lo with e | e <;> rw [e]
  · rcases max_choice (M.fl (M.fl (1 / 2 * lo) + M.fl (1 / 2 * up))) up with e | e <;> rw [e]
    · exact M.fl_rep _
    · exact hup
  · exact hlo

/-- The snapped value is within rounding of the exact midpoint: the two halvings and the sum. -/
theorem snapValue_near_mid {lo up : ℝ} (h : up ≤ lo) :
    |M.snapValue lo up - (lo + up) / 2| ≤
      M.u * |M.fl (1 / 2 * lo) + M.fl (1 / 2 * up)| + M.u * (|lo| + |up|) / 2 + M.η := by
  set a := M.fl (1 / 2 * lo)
  set b := M.fl (1 / 2 * up)
  have ha := M.fl_err (1 / 2 * lo)
  have hb := M.fl_err (1 / 2 * up)
  have hs := M.fl_add_err a b (M.fl_rep _) (M.fl_rep _)
  rw [abs_mul, abs_of_pos (by norm_num : (0 : ℝ) < 1 / 2)] at ha hb
  have hm : |M.fl (a + b) - (lo + up) / 2| ≤
      M.u * |a + b| + M.u * (|lo| + |up|) / 2 + M.η := by
    have e : M.fl (a + b) - (lo + up) / 2 =
        (M.fl (a + b) - (a + b)) + (a - 1 / 2 * lo) + (b - 1 / 2 * up) := by ring
    have h1 := abs_add_le (M.fl (a + b) - (a + b) + (a - 1 / 2 * lo)) (b - 1 / 2 * up)
    have h2 := abs_add_le (M.fl (a + b) - (a + b)) (a - 1 / 2 * lo)
    rw [e]; linarith
  -- clamping to an interval that contains the midpoint does not increase the distance to it
  refine le_trans ?_ hm
  have h1 : up ≤ (lo + up) / 2 := by linarith
  have h2 : (lo + up) / 2 ≤ lo := by linarith
  unfold snapValue
  rcases min_cases (max (M.fl (a + b)) up) lo with ⟨e, _⟩ | ⟨e, h3⟩ <;> rw [e]
  · rcases max_cases (M.fl (a + b)) up with ⟨e, _⟩ | ⟨e, h3⟩ <;> rw [e]
    rw [abs_of_nonpos (by linarith), abs_of_nonpos (by linarith)]
    linarith
  · have h4 : lo < M.fl (a + b) := by
      rcases max_cases (M.fl (a + b)) up with ⟨e, _⟩ | ⟨e, _⟩ <;> rw [e] at h3
      · exact h3
      · linarith
    rw [abs_of_nonneg (by linarith), abs_of_nonneg (by linarith)]
    linarith

end FPModel

/-! ### The window -/

/-- **The window is ordered and contains its centre**, over the extended reals: `dn` and `up'` are the
computed `c − Δ` and `c + Δ`, of which only `dn ≤ c ≤ up'` is used. A side that overflowed to an infinity
is covered. -/
theorem window_of_sides {l' u' c dn up' : EReal} (hl : l' ≤ c) (hu : c ≤ u') (hdn : dn ≤ c)
    (hup : c ≤ up') : max l' dn ≤ c ∧ c ≤ min u' up' :=
  ⟨max_le hl hdn, le_min hu hup⟩

/-- The rounded sides of a finite window stay on their sides of a representable centre. -/
theorem FPModel.window_sides (M : FPModel) {c Δ : ℝ} (hc : M.rep c) (hΔ : 0 ≤ Δ) :
    M.fl (c - Δ) ≤ c ∧ c ≤ M.fl (c + Δ) := by
  constructor
  · have := M.fl_mono (show c - Δ ≤ c by linarith)
    rwa [M.fl_exact c hc] at this
  · have := M.fl_mono (show c ≤ c + Δ by linarith)
    rwa [M.fl_exact c hc] at this

/-- **The finite window cannot cross.** The box sides `l'`, `u'` may be infinite; the centre is a double
and the half-width is finite and non-negative. -/
theorem FPModel.window_ordered (M : FPModel) {l' u' : EReal} {c Δ : ℝ} (hl : l' ≤ c)
    (hu : (c : EReal) ≤ u') (hc : M.rep c) (hΔ : 0 ≤ Δ) :
    max l' (M.fl (c - Δ) : EReal) ≤ min u' (M.fl (c + Δ) : EReal) := by
  obtain ⟨h1, h2⟩ := M.window_sides hc hΔ
  obtain ⟨h3, h4⟩ := window_of_sides hl hu (EReal.coe_le_coe_iff.mpr h1)
    (EReal.coe_le_coe_iff.mpr h2)
  exact h3.trans h4

/-- The same with finite sides, in the reals. -/
theorem FPModel.window_ordered_real (M : FPModel) {l' u' c Δ : ℝ} (hl : l' ≤ c) (hu : c ≤ u')
    (hc : M.rep c) (hΔ : 0 ≤ Δ) : max l' (M.fl (c - Δ)) ≤ min u' (M.fl (c + Δ)) := by
  obtain ⟨h1, h2⟩ := M.window_sides hc hΔ
  exact (max_le hl h1).trans (le_min hu h2)

/-- **The infinite window is the box**: `c ∓ ∞` drops out of the `max` and the `min`. -/
theorem window_inf (l' u' : EReal) (c : ℝ) :
    max l' ((c : EReal) - ⊤) = l' ∧ min u' ((c : EReal) + ⊤) = u' := by
  simp

/-- The centre: `0` clamped to the box. For an ordered box whose lower side is not `+∞` and whose upper
side is not `−∞` it is a finite number in the box. `centre_rep`: it is a double when the sides are. -/
theorem centre_mem {l' u' : EReal} (h : l' ≤ u') (hl : l' ≠ ⊤) (hu : u' ≠ ⊥) :
    ∃ c : ℝ, min (max 0 l') u' = (c : EReal) ∧ l' ≤ c ∧ (c : EReal) ≤ u' := by
  have h1 : min (max 0 l') u' ≠ ⊤ :=
    ((min_le_left _ _).trans_lt (max_lt EReal.zero_lt_top (lt_top_iff_ne_top.mpr hl))).ne
  have h2 : min (max 0 l') u' ≠ ⊥ :=
    (lt_min (EReal.bot_lt_zero.trans_le (le_max_left _ _)) (bot_lt_iff_ne_bot.mpr hu)).ne'
  refine ⟨(min (max 0 l') u').toReal, (EReal.coe_toReal h1 h2).symm, ?_, ?_⟩ <;>
    rw [EReal.coe_toReal h1 h2]
  · exact le_min (le_max_right _ _) h
  · exact min_le_right _ _

/-- The centre is a double when every finite side of the box is one, as `window_ordered` needs. -/
theorem FPModel.centre_rep (M : FPModel) {l' u' : EReal} (hl : ∀ r : ℝ, l' = r → M.rep r)
    (hu : ∀ r : ℝ, u' = r → M.rep r) {c : ℝ} (hc : min (max 0 l') u' = (c : EReal)) : M.rep c := by
  rcases min_choice (max 0 l') u' with e | e <;> rw [e] at hc
  · rcases max_choice 0 l' with e' | e' <;> rw [e'] at hc
    · rw [← EReal.coe_zero, EReal.coe_eq_coe_iff] at hc
      exact hc ▸ M.rep_zero
    · exact hl c hc
  · exact hu c hc

/-- A snapped (or fixed) variable keeps its single value under any window. -/
theorem FPModel.window_snapped (M : FPModel) {v Δ : ℝ} (hv : M.rep v) (hΔ : 0 ≤ Δ) :
    max v (M.fl (v - Δ)) = v ∧ min v (M.fl (v + Δ)) = v :=
  ⟨max_eq_left (M.window_sides hv hΔ).1, min_eq_left (M.window_sides hv hΔ).2⟩

/-- **Entry, end to end** (finite window): for a pair crossed by at most `tol`, the box the solver works
on is `[v, v]` with `v` in `[up, lo]`, within `tol` of both caller's bounds. -/
theorem FPModel.snap_box_consistent (M : FPModel) {lo up tol Δ : ℝ} (hlo : M.rep lo) (hup : M.rep up)
    (h : up ≤ lo) (htol : lo - up ≤ tol) (hΔ : 0 ≤ Δ) :
    let v := M.snapValue lo up
    max v (M.fl (v - Δ)) = v ∧ min v (M.fl (v + Δ)) = v ∧ up ≤ v ∧ v ≤ lo ∧
      lo - v ≤ tol ∧ v - up ≤ tol := by
  intro v
  obtain ⟨h1, h2⟩ := M.window_snapped (M.snapValue_rep hlo hup) hΔ
  obtain ⟨h3, h4⟩ := M.snapValue_mem h
  obtain ⟨h5, h6⟩ := M.snapValue_viol h htol
  exact ⟨h1, h2, h3, h4, h5.2, h6.2⟩

/-- RULE-LEVEL counterexample: without `Δ ≥ 0` the window crosses, in every model: centre `0`,
half-width `−1`, box `[−2, 2]`. -/
theorem FPModel.window_needs_nonneg (M : FPModel) :
    ¬ max (-2 : ℝ) (M.fl (0 - -1)) ≤ min 2 (M.fl (0 + -1)) := by
  have h1 : M.fl (0 - -1) = 1 := by
    rw [sub_neg_eq_add, zero_add]; exact M.fl_exact 1 M.rep_one
  have h2 : M.fl (0 + -1) = -1 := by
    rw [zero_add]; exact M.fl_exact _ (M.rep_neg 1 M.rep_one)
  rw [h1, h2]; norm_num

end QpKernelProofs
