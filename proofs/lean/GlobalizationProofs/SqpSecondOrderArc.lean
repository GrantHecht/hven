import Mathlib

/-!
# The arc of the second-order check

The code is `Checker::follow_arcs`, `arc_displacement`, `least_displacement` and `confirm_arc`
(`src/sqp/globalization/second_order_certificate.cpp`). The violation `h` is the sum of `|c|` over
the equality rows and of `max 0 c` over the inequality rows, over a box. At a point `x` where the
check has found a direction `d` along which the slope of `h` is zero, and no answer along the
straight line, `h` is followed along the arc `x + t d + t²/2 w`.

* `fall_along_arc`, `fall_along_arc_inactive`: the fall that `confirm_arc` promises, for a length
  that passes its test `fits`. `quad_arc_error`: the error term `D_k` holds for a quadratic row.
* `measured_fall`: a fall of the computed values above their errors proves a lower violation, and
  **that evaluation is all a refutation rests on**. `measured_fall_of_model`: when it must succeed.
* `price_excludes`, `no_arc_of_price`: a stationary price without negative curvature along `d`
  leaves no arc along `d` that falls to second order. `straight_line`: the same for the line, which
  is what a pass of the check uses.
* `raise_price`: the remainder of the least squares raises the curvature of the prices.
* `not_least_of_arc`, `quad_not_least_of_arc`: where such an arc exists, `x` is no local minimizer.
* Refutations of stronger readings: `per_direction_is_no_pass`, `zero_curvature_is_no_pass`,
  `least_violation_refuted`, `positive_promise_not_enough` and two on hypotheses.

**Gaps.** Exact numbers but for `measured_fall`. For a row that is not quadratic the error terms of
the code are estimates, so a refutation there means what the code says: a lower value was computed.
Rows that are inactive by more than the tolerance add nothing to the stated rounding. A price that
is stationary only to a tolerance excludes arcs up to `∑ |g| |w|` (`price_excludes`), not all; the
code ends without an answer there. The number of rounds of `arc_displacement` is a fixed limit, and
nothing here says that it finds the best `w`: a wrong `w` costs an answer and gives no wrong one.
-/

namespace GlobalizationProofs.SqpSecondOrderArc

open Finset Filter Topology Asymptotics

variable {ι κ : Type*} [Fintype ι] [Fintype κ]

/-! ### Rows -/

/-- What a row adds to the violation: `true` is an equality row, `false` an inequality row. -/
def term : Bool → ℝ → ℝ
  | true, u => |u|
  | false, u => max 0 u

/-- How a row is counted along the arc: violated, inactive, held on its kink, or leaving the kink
upwards or downwards to first order. -/
inductive Side
  | viol
  | inact
  | held
  | up
  | down

/-- The sign of a violated row. -/
noncomputable def sg (c : ℝ) : ℝ := if 0 ≤ c then 1 else -1

/-- The part of a row in the slope `S` (with `z = s`) and in the arc curvature `A` (`z = v`). -/
noncomputable def part : Bool → Side → ℝ → ℝ → ℝ
  | _, .viol, c, z => sg c * z
  | _, .inact, _, _ => 0
  | b, .held, _, z => term b z
  | _, .up, _, z => z
  | true, .down, _, z => -z
  | false, .down, _, _ => 0

/-- What the length must respect: `c` is the row at `x`, `u` the change in the model. For a row
that leaves its kink either the change or the value has the right sign. -/
def Fits : Bool → Side → ℝ → ℝ → Prop
  | b, .viol, c, u => (b = false → 0 < c) ∧ 0 ≤ sg c * (c + u)
  | b, .inact, c, u => b = false ∧ c + u ≤ 0
  | _, .held, _, _ => True
  | _, .up, c, u => 0 ≤ u ∨ 0 ≤ c + u
  | _, .down, c, u => u ≤ 0 ∨ c + u ≤ 0

theorem sg_of_nonneg {c : ℝ} (h : 0 ≤ c) : sg c = 1 := by simp [sg, h]

theorem sg_of_neg {c : ℝ} (h : c < 0) : sg c = -1 := by simp [sg, not_le.2 h]

theorem sg_mul_self (c : ℝ) : sg c * c = |c| := by
  unfold sg
  split_ifs with h
  · rw [one_mul, abs_of_nonneg h]
  · rw [abs_of_neg (not_le.1 h)]
    ring

theorem abs_eq_of_sg {c m : ℝ} (h : 0 ≤ sg c * m) : |m| = sg c * m := by
  unfold sg at h ⊢
  split_ifs at h ⊢ with h0
  · rw [one_mul] at h ⊢
    exact abs_of_nonneg h
  · rw [abs_of_nonpos (by linarith)]
    ring

theorem term_nonneg (b : Bool) (u : ℝ) : 0 ≤ term b u := by
  cases b
  · exact le_max_left _ _
  · exact abs_nonneg _

theorem term_add (b : Bool) (u v : ℝ) : term b (u + v) ≤ term b u + term b v := by
  cases b
  · exact max_le (add_nonneg (le_max_left _ _) (le_max_left _ _))
      (add_le_add (le_max_right _ _) (le_max_right _ _))
  · exact abs_add_le _ _

theorem term_le_abs (b : Bool) (u : ℝ) : term b u ≤ |u| := by
  cases b
  · exact max_le (abs_nonneg _) (le_abs_self _)
  · exact le_rfl

theorem term_mul (b : Bool) {t : ℝ} (ht : 0 ≤ t) (u : ℝ) : term b (t * u) = t * term b u := by
  cases b
  · simp only [term]
    rw [mul_max_of_nonneg _ _ ht, mul_zero]
  · simp only [term]
    rw [abs_mul, abs_of_nonneg ht]

theorem part_mul (b : Bool) (σ : Side) (c : ℝ) {t : ℝ} (ht : 0 ≤ t) (z : ℝ) :
    part b σ c (t * z) = t * part b σ c z := by
  cases σ <;> cases b <;> simp only [part, term_mul _ ht] <;> ring

/-- One row along the arc, `C` its true value. -/
theorem row_fall {b : Bool} {σ : Side} {c a e C D : ℝ} (hC : |C - (c + (a + e))| ≤ D)
    (hf : Fits b σ c (a + e)) :
    term b C ≤ term b c + part b σ c a + part b σ c e + D := by
  have h1 : term b C ≤ term b (c + (a + e)) + D := by
    have h2 := term_add b (c + (a + e)) (C - (c + (a + e)))
    rw [add_sub_cancel] at h2
    linarith [term_le_abs b (C - (c + (a + e)))]
  have hc := le_abs_self c
  have hc' := neg_abs_le c
  have hm : c ≤ max 0 c := le_max_right _ _
  have hm' : (0 : ℝ) ≤ max 0 c := le_max_left _ _
  refine h1.trans (add_le_add_left ?_ D)
  cases σ
  case viol =>
    obtain ⟨hpos, h⟩ := hf
    have h3 := abs_eq_of_sg h
    have h4 := sg_mul_self c
    cases b
    · have h5 : sg c = 1 := sg_of_nonneg (hpos rfl).le
      rw [h5, one_mul] at h
      simp only [term, part, h5]
      rw [max_eq_right h]
      linarith
    · simp only [term, part]
      rw [h3]
      linarith [mul_add (sg c) c (a + e), mul_add (sg c) a e]
  case inact =>
    obtain ⟨rfl, h⟩ := hf
    simp only [term, part]
    rw [max_eq_left h]
    linarith
  case held =>
    simp only [part]
    linarith [term_add b c (a + e), term_add b a e]
  case up =>
    cases b
    · simp only [term, part]
      rcases hf with h | h
      · exact max_le (by linarith) (by linarith)
      · rw [max_eq_right h]
        linarith
    · simp only [term, part]
      rcases hf with h | h
      · exact abs_le.2 ⟨by linarith, by linarith⟩
      · rw [abs_of_nonneg h]
        linarith
  case down =>
    cases b
    · simp only [term, part]
      rcases hf with h | h
      · exact max_le (by linarith) (by linarith)
      · exact max_le (by linarith) (by linarith)
    · simp only [term, part]
      rcases hf with h | h
      · exact abs_le.2 ⟨by linarith, by linarith⟩
      · rw [abs_of_nonpos h]
        linarith

/-! ### The fall along the arc -/

/-- `h(arc) ≤ h(x) + t S + t²/2 A + ∑ D`. The rows on their kink need not be exactly zero. -/
theorem fall_along_arc (b : κ → Bool) (σ : κ → Side) (c C s v D : κ → ℝ) {t : ℝ} (ht : 0 ≤ t)
    (h1 : ∀ k, |C k - (c k + (t * s k + t ^ 2 / 2 * v k))| ≤ D k)
    (hf : ∀ k, Fits (b k) (σ k) (c k) (t * s k + t ^ 2 / 2 * v k)) :
    ∑ k, term (b k) (C k) ≤ ∑ k, term (b k) (c k) + t * ∑ k, part (b k) (σ k) (c k) (s k)
      + t ^ 2 / 2 * ∑ k, part (b k) (σ k) (c k) (v k) + ∑ k, D k := by
  rw [mul_sum, mul_sum, ← sum_add_distrib, ← sum_add_distrib, ← sum_add_distrib]
  refine sum_le_sum fun k _ => ?_
  have h := row_fall (h1 k) (hf k)
  rwa [part_mul _ _ _ ht, part_mul _ _ _ (by positivity)] at h

/-- The same when `D` is left out for the inactive rows that stay inactive with their own `D`
added: `D'` is `D` on the other rows and 0 on these. -/
theorem fall_along_arc_inactive (b : κ → Bool) (σ : κ → Side) (c C s v D D' : κ → ℝ) {t : ℝ}
    (ht : 0 ≤ t) (h1 : ∀ k, |C k - (c k + (t * s k + t ^ 2 / 2 * v k))| ≤ D k)
    (hf : ∀ k, Fits (b k) (σ k) (c k) (t * s k + t ^ 2 / 2 * v k) ∧ D' k = D k
      ∨ b k = false ∧ σ k = .inact ∧ c k + (t * s k + t ^ 2 / 2 * v k) + D k ≤ 0 ∧ D' k = 0) :
    ∑ k, term (b k) (C k) ≤ ∑ k, term (b k) (c k) + t * ∑ k, part (b k) (σ k) (c k) (s k)
      + t ^ 2 / 2 * ∑ k, part (b k) (σ k) (c k) (v k) + ∑ k, D' k := by
  rw [mul_sum, mul_sum, ← sum_add_distrib, ← sum_add_distrib, ← sum_add_distrib]
  refine sum_le_sum fun k _ => ?_
  rcases hf k with ⟨h2, h3⟩ | ⟨h2, h3, h4, h5⟩
  · have h := row_fall (h1 k) h2
    rwa [part_mul _ _ _ ht, part_mul _ _ _ (by positivity), ← h3] at h
  · have h6 : C k ≤ 0 := by linarith [(abs_le.1 (h1 k)).2]
    have h7 : term (b k) (C k) = 0 := by
      rw [h2]
      exact max_eq_left h6
    rw [h7, h3, h5]
    simp only [part]
    linarith [term_nonneg (b k) (c k)]

/-- The test `fits` of `confirm_arc`, row by row, gives `Fits`. That of an inactive row is stronger
than needed: with `D` in the sum the model value may reach zero. -/
theorem fits_of_code (b : Bool) (c u D : ℝ) (hD : 0 ≤ D) :
    ((b = false → 0 < c) → 0 ≤ sg c * (c + u) → Fits b .viol c u)
    ∧ (b = false → c + u + D ≤ 0 → Fits b .inact c u)
    ∧ (0 ≤ c + u → Fits b .up c u)
    ∧ (b = true → c + u ≤ 0 → Fits b .down c u)
    ∧ (b = false → u ≤ 0 → Fits b .down c u) := by
  refine ⟨fun h h' => ⟨h, h'⟩, fun h h' => ⟨h, by linarith⟩, Or.inr, ?_, ?_⟩
  · rintro rfl h
    exact Or.inr h
  · rintro rfl h
    exact Or.inl h

/-- The slope of the code: `|s|` or `max 0 s` on every kink row, when `up` and `down` follow the
sign. -/
theorem part_slope_kink (b : Bool) (c s : ℝ) :
    (0 ≤ s → part b .up c s = term b s) ∧ (s ≤ 0 → part b .down c s = term b s) := by
  cases b
  · exact ⟨fun h => (max_eq_right h).symm, fun h => (max_eq_left h).symm⟩
  · exact ⟨fun h => (abs_of_nonneg h).symm, fun h => (abs_of_nonpos h).symm⟩

/-! ### The measured fall -/

/-- Computed values that differ by more than their errors prove a lower violation. -/
theorem measured_fall {h1 h2 m1 m2 e1 e2 : ℝ} (a1 : |m1 - h1| ≤ e1) (a2 : |m2 - h2| ≤ e2)
    (h : e1 + e2 < m1 - m2) : h2 < h1 := by
  have := abs_le.1 a1
  have := abs_le.1 a2
  linarith

/-- A true fall of at least `P + e1 + e2` is measured as at least `P`. -/
theorem measured_fall_at_least {h1 h2 m1 m2 e1 e2 P : ℝ} (a1 : |m1 - h1| ≤ e1)
    (a2 : |m2 - h2| ≤ e2) (hP : h2 ≤ h1 - (P + (e1 + e2))) : P ≤ m1 - m2 := by
  have := abs_le.1 a1
  have := abs_le.1 a2
  linarith

/-- When the test must succeed: the fall of the model less its errors has to exceed `e1 + e2`
twice, once for the true fall and once for the measured one. -/
theorem measured_fall_of_model {h1 h2 m1 m2 e1 e2 P : ℝ} (a1 : |m1 - h1| ≤ e1)
    (a2 : |m2 - h2| ≤ e2) (hP : h2 ≤ h1 - (P + (e1 + e2))) (h : e1 + e2 < P) :
    e1 + e2 < m1 - m2 := by
  have := abs_le.1 a1
  have := abs_le.1 a2
  linarith

/-! ### The box -/

/-- `p` lies within the bounds; `none` is an absent side. -/
def InBox (lo up : ι → Option ℝ) (p : ι → ℝ) : Prop :=
  ∀ j, (∀ l ∈ lo j, l ≤ p j) ∧ ∀ u ∈ up j, p j ≤ u

/-- The arc starts into the box: at a bound on which `x` stands, `d` leaves it inwards, or `d` is
zero there and `w` points inwards (or is zero). -/
def IntoBox (lo up : ι → Option ℝ) (x d w : ι → ℝ) : Prop :=
  ∀ j, (x j ∈ lo j → 0 < d j ∨ d j = 0 ∧ 0 ≤ w j) ∧ (x j ∈ up j → d j < 0 ∨ d j = 0 ∧ w j ≤ 0)

/-- `z` is a price of the bounds for the direction `d`: positive only on a lower bound, negative
only on an upper bound, on which `x` stands and which `d` does not leave. -/
def BoundPrice (lo up : ι → Option ℝ) (x d z : ι → ℝ) : Prop :=
  ∀ j, (0 < z j → x j ∈ lo j ∧ d j = 0) ∧ (z j < 0 → x j ∈ up j ∧ d j = 0)

omit [Fintype ι] in
/-- A bound price times an arc that starts into the box is nonnegative. -/
theorem bound_price_mul_nonneg {lo up : ι → Option ℝ} {x d w z : ι → ℝ}
    (hz : BoundPrice lo up x d z) (hw : IntoBox lo up x d w) (j : ι) : 0 ≤ z j * w j := by
  rcases lt_trichotomy (z j) 0 with h | h | h
  · obtain ⟨h1, h2⟩ := (hz j).2 h
    rcases (hw j).2 h1 with h3 | h3
    · exact absurd h2 h3.ne
    · exact mul_nonneg_of_nonpos_of_nonpos h.le h3.2
  · rw [h, zero_mul]
  · obtain ⟨h1, h2⟩ := (hz j).1 h
    rcases (hw j).1 h1 with h3 | h3
    · exact absurd h2 h3.ne'
    · exact mul_nonneg h.le h3.2

/-- The arc `x + t d + t²/2 w`. -/
noncomputable def arc (x d w : ι → ℝ) (t : ℝ) : ι → ℝ :=
  fun j => x j + t * d j + t ^ 2 / 2 * w j

omit [Fintype ι] in
theorem arc_tendsto (x d w : ι → ℝ) : Tendsto (arc x d w) (𝓝[>] 0) (𝓝 x) := by
  have h : Continuous (arc x d w) := by
    unfold arc
    fun_prop
  have h1 := h.tendsto 0
  have h2 : arc x d w 0 = x := by
    funext j
    simp [arc]
  rw [h2] at h1
  exact h1.mono_left nhdsWithin_le_nhds

/-- A first-order change that is not zero, or a second-order one, keeps its sign for small `t`. -/
theorem small_nonneg {a e : ℝ} (h : 0 < a ∨ a = 0 ∧ 0 ≤ e) :
    ∀ᶠ t : ℝ in 𝓝[>] 0, 0 ≤ t * a + t ^ 2 / 2 * e := by
  rcases h with h | ⟨rfl, h⟩
  · have h1 : Tendsto (fun t : ℝ => a + t / 2 * e) (𝓝[>] 0) (𝓝 a) := by
      have h2 : Continuous fun t : ℝ => a + t / 2 * e := by fun_prop
      have h3 := h2.tendsto 0
      simp only [zero_div, zero_mul, add_zero] at h3
      exact h3.mono_left nhdsWithin_le_nhds
    filter_upwards [h1.eventually (lt_mem_nhds h), self_mem_nhdsWithin] with t h2 h3
    have h4 := mul_nonneg (le_of_lt h3) h2.le
    linarith [h4, show t * (a + t / 2 * e) = t * a + t ^ 2 / 2 * e by ring]
  · exact Eventually.of_forall fun t => by
      rw [mul_zero, zero_add]
      positivity

/-- An arc that starts into the box stays in it for small `t`. -/
theorem arc_in_box {lo up : ι → Option ℝ} {x d w : ι → ℝ} (hx : InBox lo up x)
    (hw : IntoBox lo up x d w) : ∀ᶠ t : ℝ in 𝓝[>] 0, InBox lo up (arc x d w t) := by
  refine eventually_all.2 fun j => ?_
  have hj : Tendsto (fun t => arc x d w t j) (𝓝[>] 0) (𝓝 (x j)) :=
    (tendsto_pi_nhds.1 (arc_tendsto x d w)) j
  refine Eventually.and ?_ ?_
  · cases hl : lo j with
    | none => exact Eventually.of_forall fun t l h => by simp at h
    | some l =>
      rcases ((hx j).1 l hl).lt_or_eq with h | h
      · filter_upwards [hj.eventually (lt_mem_nhds h)] with t h1 l' h2
        rw [Option.mem_some_iff] at h2
        exact h2 ▸ h1.le
      · have h0 : x j ∈ lo j := by rw [hl, h]; rfl
        filter_upwards [small_nonneg ((hw j).1 h0)] with t h1 l' h2
        rw [Option.mem_some_iff] at h2
        have h3 : arc x d w t j = x j + t * d j + t ^ 2 / 2 * w j := rfl
        rw [h3, ← h2]
        linarith
  · cases hl : up j with
    | none => exact Eventually.of_forall fun t l h => by simp at h
    | some l =>
      rcases ((hx j).2 l hl).lt_or_eq with h | h
      · filter_upwards [hj.eventually (gt_mem_nhds h)] with t h1 l' h2
        rw [Option.mem_some_iff] at h2
        exact h2 ▸ h1.le
      · have h0 : x j ∈ up j := by rw [hl, ← h]; rfl
        have h1 : 0 < -d j ∨ -d j = 0 ∧ 0 ≤ -w j := by
          rcases (hw j).2 h0 with h2 | h2
          · exact Or.inl (by linarith)
          · exact Or.inr ⟨by linarith [h2.1], by linarith [h2.2]⟩
        filter_upwards [small_nonneg h1] with t h1 l' h2
        rw [Option.mem_some_iff] at h2
        have h3 : arc x d w t j = x j + t * d j + t ^ 2 / 2 * w j := rfl
        rw [h3, ← h2]
        linarith

/-! ### A price excludes a fall of second order -/

/-- `y` is a price of the row: the sign on a violated row, zero on an inactive one, inside its
interval on a held row, and the matching end on a row that leaves its kink. -/
def RowPrice : Bool → Side → ℝ → ℝ → Prop
  | _, .viol, c, y => y = sg c
  | _, .inact, _, y => y = 0
  | true, .held, _, y => -1 ≤ y ∧ y ≤ 1
  | false, .held, _, y => 0 ≤ y ∧ y ≤ 1
  | _, .up, _, y => y = 1
  | true, .down, _, y => y = -1
  | false, .down, _, y => y = 0

theorem price_mul_le {b : Bool} {σ : Side} {c y : ℝ} (h : RowPrice b σ c y) (v : ℝ) :
    y * v ≤ part b σ c v := by
  cases σ
  case held =>
    cases b
    · obtain ⟨h0, h1⟩ := h
      simp only [part, term]
      have h2 := mul_le_mul_of_nonneg_left (le_max_right 0 v) h0
      have h3 := mul_le_mul_of_nonneg_right h1 (le_max_left 0 v)
      linarith
    · simp only [part, term]
      calc y * v ≤ |y * v| := le_abs_self _
        _ = |y| * |v| := abs_mul _ _
        _ ≤ 1 * |v| := mul_le_mul_of_nonneg_right (abs_le.2 h) (abs_nonneg v)
        _ = |v| := one_mul _
  all_goals cases b <;> simp only [RowPrice] at h <;> subst h <;> simp [part]

/-- Along the straight line: the curvature of the prices is at most the second derivative of `h`. -/
theorem straight_line {b : κ → Bool} {σ : κ → Side} {c q y : κ → ℝ}
    (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k)) :
    ∑ k, y k * q k ≤ ∑ k, part (b k) (σ k) (c k) (q k) :=
  sum_le_sum fun k _ => price_mul_le (hy k) (q k)

/-- The arc curvature `A(w)`, with `v = q + J w`. -/
noncomputable def curv (b : κ → Bool) (σ : κ → Side) (c q : κ → ℝ) (J : κ → ι → ℝ) (w : ι → ℝ) :
    ℝ := ∑ k, part (b k) (σ k) (c k) (q k + ∑ j, J k j * w j)

theorem swap_sum (y : κ → ℝ) (J : κ → ι → ℝ) (w : ι → ℝ) :
    ∑ k, y k * ∑ j, J k j * w j = ∑ j, (∑ k, y k * J k j) * w j := by
  simp only [mul_sum, sum_mul]
  rw [sum_comm]
  exact sum_congr rfl fun _ _ => sum_congr rfl fun _ _ => by ring

/-- With `Jᵀy = z + g`, `z` right on the bounds and `g` the slope that is left over:
`A(w) ≥ ∑ y q - ∑ |g| |w|`. -/
theorem price_excludes {b : κ → Bool} {σ : κ → Side} {c q y : κ → ℝ} {J : κ → ι → ℝ}
    {z g w : ι → ℝ} (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k))
    (hs : ∀ j, ∑ k, y k * J k j = z j + g j) (hz : ∀ j, 0 ≤ z j * w j) :
    ∑ k, y k * q k - ∑ j, |g j| * |w j| ≤ curv b σ c q J w := by
  have h1 : ∑ k, y k * (q k + ∑ j, J k j * w j) ≤ curv b σ c q J w :=
    sum_le_sum fun k _ => price_mul_le (hy k) _
  have h2 : ∑ k, y k * (q k + ∑ j, J k j * w j)
      = ∑ k, y k * q k + ∑ j, (z j + g j) * w j := by
    simp only [mul_add, sum_add_distrib]
    rw [swap_sum]
    simp only [hs]
  have h3 : -∑ j, |g j| * |w j| ≤ ∑ j, (z j + g j) * w j := by
    rw [← sum_neg_distrib]
    refine sum_le_sum fun j _ => ?_
    have := neg_abs_le (g j * w j)
    rw [abs_mul] at this
    linarith [hz j, add_mul (z j) (g j) (w j)]
  linarith

/-- The same per unit of the point's own displacement: no bound on `w` is needed to say what the
left-over slope can hide. -/
theorem price_excludes_displacement {b : κ → Bool} {σ : κ → Side} {c q y : κ → ℝ}
    {J : κ → ι → ℝ} {z g w : ι → ℝ} {t : ℝ} (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k))
    (hs : ∀ j, ∑ k, y k * J k j = z j + g j) (hz : ∀ j, 0 ≤ z j * w j) :
    t ^ 2 / 2 * ∑ k, y k * q k - ∑ j, |g j| * |t ^ 2 / 2 * w j|
      ≤ t ^ 2 / 2 * curv b σ c q J w := by
  have ht : (0 : ℝ) ≤ t ^ 2 / 2 := by positivity
  have h := mul_le_mul_of_nonneg_left (price_excludes (q := q) hy hs hz) ht
  have h2 : ∑ j, |g j| * |t ^ 2 / 2 * w j| = t ^ 2 / 2 * ∑ j, |g j| * |w j| := by
    rw [mul_sum]
    exact sum_congr rfl fun j _ => by rw [abs_mul, abs_of_nonneg ht]; ring
  rw [h2]
  linarith

/-- With exact prices, bounds included: a price with curvature at least 0 leaves no `w` with
`A(w) < 0`. -/
theorem no_arc_of_price {lo up : ι → Option ℝ} {x d w z : ι → ℝ} {b : κ → Bool} {σ : κ → Side}
    {c q y : κ → ℝ} {J : κ → ι → ℝ} (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k))
    (hs : ∀ j, ∑ k, y k * J k j = z j) (hz : BoundPrice lo up x d z)
    (hw : IntoBox lo up x d w) (hq : 0 ≤ ∑ k, y k * q k) : 0 ≤ curv b σ c q J w := by
  have h := price_excludes (g := 0) (q := q) hy (by simpa using hs)
    (bound_price_mul_nonneg hz hw)
  simp only [Pi.zero_apply, abs_zero, zero_mul, sum_const_zero, sub_zero] at h
  exact hq.trans h

/-- The answer of `arc_displacement`: when every row pays exactly its price and every bound price
meets `w = 0`, the arc value is the curvature of the price, and no other arc is lower. -/
theorem arc_value_eq_price {b : κ → Bool} {σ : κ → Side} {c q y : κ → ℝ} {J : κ → ι → ℝ}
    {z w : ι → ℝ} (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k))
    (hs : ∀ j, ∑ k, y k * J k j = z j)
    (hk : ∀ k, part (b k) (σ k) (c k) (q k + ∑ j, J k j * w j)
      = y k * (q k + ∑ j, J k j * w j)) (hj : ∀ j, z j * w j = 0) :
    curv b σ c q J w = ∑ k, y k * q k
      ∧ ∀ w' : ι → ℝ, (∀ j, 0 ≤ z j * w' j) → curv b σ c q J w ≤ curv b σ c q J w' := by
  have h1 : curv b σ c q J w = ∑ k, y k * q k := by
    unfold curv
    rw [sum_congr rfl fun k _ => hk k]
    simp only [mul_add, sum_add_distrib]
    rw [swap_sum]
    simp only [hs, hj, sum_const_zero, add_zero]
  refine ⟨h1, fun w' hw' => ?_⟩
  have h := price_excludes (g := 0) (q := q) hy (by simpa using hs) hw'
  simp only [Pi.zero_apply, abs_zero, zero_mul, sum_const_zero, sub_zero] at h
  rw [h1]
  exact h

/-! ### Raising the price -/

/-- `r` is the remainder on the rows in `F`, `ρ` the one on the bounds in `B` (their `w j`), both
zero elsewhere. The normal equations are `hn`. Then the curvature rises by the squared length of
the whole remainder per unit, and the prices stay stationary. -/
theorem raise_price {F : κ → Prop} {B : ι → Prop} {q r y : κ → ℝ} {J : κ → ι → ℝ}
    {w ρ z : ι → ℝ} (hr : ∀ k, F k → r k = q k + ∑ j, J k j * w j) (hr0 : ∀ k, ¬F k → r k = 0)
    (hρ : ∀ j, B j → ρ j = w j) (hρ0 : ∀ j, ¬B j → ρ j = 0)
    (hn : ∀ j, ∑ k, r k * J k j + ρ j = 0) (hs : ∀ j, ∑ k, y k * J k j = z j) (a : ℝ) :
    ∑ k, (y k + a * r k) * q k = ∑ k, y k * q k + a * (∑ k, r k ^ 2 + ∑ j, ρ j ^ 2)
      ∧ ∀ j, ∑ k, (y k + a * r k) * J k j = z j - a * ρ j := by
  constructor
  · have h1 : ∑ k, r k * q k = ∑ k, r k ^ 2 - ∑ k, r k * ∑ j, J k j * w j := by
      rw [← sum_sub_distrib]
      refine sum_congr rfl fun k _ => ?_
      by_cases hk : F k
      · have := hr k hk
        rw [show q k = r k - ∑ j, J k j * w j by linarith]
        ring
      · rw [hr0 k hk]
        ring
    have h2 : ∑ k, r k * ∑ j, J k j * w j = -∑ j, ρ j ^ 2 := by
      rw [swap_sum, ← sum_neg_distrib]
      refine sum_congr rfl fun j _ => ?_
      rw [show ∑ k, r k * J k j = -ρ j by linarith [hn j]]
      by_cases hj : B j
      · rw [hρ j hj]
        ring
      · rw [hρ0 j hj]
        ring
    have h3 : ∑ k, (y k + a * r k) * q k = ∑ k, y k * q k + a * ∑ k, r k * q k := by
      rw [mul_sum, ← sum_add_distrib]
      exact sum_congr rfl fun k _ => by ring
    rw [h3, h1, h2]
    ring
  · intro j
    have h3 : ∑ k, (y k + a * r k) * J k j = ∑ k, y k * J k j + a * ∑ k, r k * J k j := by
      rw [mul_sum, ← sum_add_distrib]
      exact sum_congr rfl fun k _ => by ring
    rw [h3, hs j, show ∑ k, r k * J k j = -ρ j by linarith [hn j]]
    ring

/-! ### No local least violation -/

/-- The violation of the rows `c` at `p`. -/
noncomputable def viol (b : κ → Bool) (c : κ → (ι → ℝ) → ℝ) (p : ι → ℝ) : ℝ :=
  ∑ k, term (b k) (c k p)

/-- How the row stands at `x`. A row counted as `held`, `up` or `down` need not be zero. -/
def Starts : Bool → Side → ℝ → ℝ → Prop
  | b, .viol, c, _ => c ≠ 0 ∧ (b = false → 0 < c)
  | b, .inact, c, _ => b = false ∧ c < 0
  | _, .held, _, _ => True
  | _, .up, _, s => 0 < s
  | _, .down, _, s => s < 0

theorem model_tendsto (s v : ℝ) :
    Tendsto (fun t : ℝ => t * s + t ^ 2 / 2 * v) (𝓝[>] 0) (𝓝 0) := by
  have h : Continuous fun t : ℝ => t * s + t ^ 2 / 2 * v := by fun_prop
  have h1 := h.tendsto 0
  simp only [zero_mul, ne_eq, OfNat.ofNat_ne_zero, not_false_eq_true, zero_pow, zero_div,
    add_zero] at h1
  exact h1.mono_left nhdsWithin_le_nhds

/-- The conditions on the length hold for all small `t`. -/
theorem fits_of_starts {b : Bool} {σ : Side} {c s v : ℝ} (h : Starts b σ c s) :
    ∀ᶠ t : ℝ in 𝓝[>] 0, Fits b σ c (t * s + t ^ 2 / 2 * v) := by
  have hm : Tendsto (fun t : ℝ => c + (t * s + t ^ 2 / 2 * v)) (𝓝[>] 0) (𝓝 c) := by
    have := (model_tendsto s v).const_add c
    rwa [add_zero] at this
  cases σ
  case viol =>
    obtain ⟨h0, hp⟩ := h
    rcases lt_or_gt_of_ne h0 with h1 | h1
    · filter_upwards [hm.eventually (gt_mem_nhds h1)] with t ht
      refine ⟨hp, ?_⟩
      rw [sg_of_neg h1]
      linarith
    · filter_upwards [hm.eventually (lt_mem_nhds h1)] with t ht
      refine ⟨hp, ?_⟩
      rw [sg_of_nonneg h1.le, one_mul]
      exact ht.le
  case inact =>
    filter_upwards [hm.eventually (gt_mem_nhds h.2)] with t ht
    exact ⟨h.1, ht.le⟩
  case held => exact Eventually.of_forall fun _ => trivial
  case up => exact (small_nonneg (Or.inl h)).mono fun _ ht => Or.inl ht
  case down =>
    have h1 : 0 < -s := neg_pos.2 h
    filter_upwards [small_nonneg (e := -v) (Or.inl h1)] with t ht
    exact Or.inl (by linarith)

/-- The core: errors `D k t` whose sum is beaten by `t²/2 A`. -/
theorem lower_point_near {lo up : ι → Option ℝ} {x d w : ι → ℝ} {b : κ → Bool} {σ : κ → Side}
    {c : κ → (ι → ℝ) → ℝ} {s v : κ → ℝ} {D : κ → ℝ → ℝ} (hx : InBox lo up x)
    (hw : IntoBox lo up x d w) (hS : ∑ k, part (b k) (σ k) (c k x) (s k) = 0)
    (h1 : ∀ᶠ t : ℝ in 𝓝[>] 0, ∀ k,
      |c k (arc x d w t) - (c k x + (t * s k + t ^ 2 / 2 * v k))| ≤ D k t)
    (hf : ∀ᶠ t : ℝ in 𝓝[>] 0, ∀ k, Fits (b k) (σ k) (c k x) (t * s k + t ^ 2 / 2 * v k))
    (hD : ∀ᶠ t : ℝ in 𝓝[>] 0,
      t ^ 2 / 2 * ∑ k, part (b k) (σ k) (c k x) (v k) + ∑ k, D k t < 0) :
    ∀ U ∈ 𝓝 x, ∃ p ∈ U, InBox lo up p ∧ viol b c p < viol b c x := by
  intro U hU
  have hU' : ∀ᶠ t in 𝓝[>] (0 : ℝ), arc x d w t ∈ U := (arc_tendsto x d w).eventually hU
  obtain ⟨t, hU, h1, hf, hD, hb, ht⟩ :=
    (hU'.and (h1.and (hf.and (hD.and ((arc_in_box hx hw).and self_mem_nhdsWithin))))).exists
  refine ⟨arc x d w t, hU, hb, ?_⟩
  have h := fall_along_arc b σ (fun k => c k x) (fun k => c k (arc x d w t)) s v
    (fun k => D k t) (le_of_lt ht) h1 hf
  rw [hS] at h
  unfold viol
  linarith

/-- Rows with a second-order model along the arc (every twice differentiable row): a critical
direction with an arc of negative curvature into the box refutes the point. -/
theorem not_least_of_arc {lo up : ι → Option ℝ} {x d w : ι → ℝ} {b : κ → Bool} {σ : κ → Side}
    {c : κ → (ι → ℝ) → ℝ} {s v : κ → ℝ} (hx : InBox lo up x) (hw : IntoBox lo up x d w)
    (hσ : ∀ k, Starts (b k) (σ k) (c k x) (s k))
    (hc : ∀ k, (fun t => c k (arc x d w t) - (c k x + (t * s k + t ^ 2 / 2 * v k)))
      =o[𝓝[>] 0] fun t : ℝ => t ^ 2)
    (hS : ∑ k, part (b k) (σ k) (c k x) (s k) = 0)
    (hA : ∑ k, part (b k) (σ k) (c k x) (v k) < 0) :
    ∀ U ∈ 𝓝 x, ∃ p ∈ U, InBox lo up p ∧ viol b c p < viol b c x := by
  set A := ∑ k, part (b k) (σ k) (c k x) (v k) with hAdef
  set N : ℝ := (Fintype.card κ : ℝ) with hN
  have hN0 : 0 ≤ N := Nat.cast_nonneg _
  have hε : 0 < -A / (4 * (N + 1)) := div_pos (neg_pos.2 hA) (by positivity)
  refine lower_point_near (v := v) (D := fun _ t => -A / (4 * (N + 1)) * t ^ 2) hx hw hS ?_
    (eventually_all.2 fun k => fits_of_starts (hσ k)) ?_
  · refine eventually_all.2 fun k => ?_
    filter_upwards [(hc k).bound hε] with t ht
    rwa [Real.norm_eq_abs, Real.norm_eq_abs, abs_of_nonneg (sq_nonneg t)] at ht
  · filter_upwards [self_mem_nhdsWithin] with t ht
    have ht2 : (0 : ℝ) < t ^ 2 := pow_pos ht 2
    rw [sum_const, card_univ, nsmul_eq_mul, ← hN, ← hAdef]
    have h1 : N * (-A / (4 * (N + 1)) * t ^ 2) ≤ -A / 4 * t ^ 2 := by
      have h2 : N * (-A / (4 * (N + 1))) ≤ -A / 4 := by
        rw [mul_div_assoc', div_le_div_iff₀ (by positivity) (by norm_num)]
        nlinarith
      calc N * (-A / (4 * (N + 1)) * t ^ 2) = N * (-A / (4 * (N + 1))) * t ^ 2 := by ring
        _ ≤ _ := mul_le_mul_of_nonneg_right h2 ht2.le
    nlinarith

/-- The same with cubic error terms. -/
theorem not_least_of_arc_cubic {lo up : ι → Option ℝ} {x d w : ι → ℝ} {b : κ → Bool}
    {σ : κ → Side} {c : κ → (ι → ℝ) → ℝ} {s v : κ → ℝ} {D : κ → ℝ → ℝ} {K : ℝ}
    (hx : InBox lo up x) (hw : IntoBox lo up x d w)
    (h1 : ∀ᶠ t : ℝ in 𝓝[>] 0, ∀ k,
      |c k (arc x d w t) - (c k x + (t * s k + t ^ 2 / 2 * v k))| ≤ D k t)
    (hf : ∀ᶠ t : ℝ in 𝓝[>] 0, ∀ k, Fits (b k) (σ k) (c k x) (t * s k + t ^ 2 / 2 * v k))
    (hD : ∀ᶠ t : ℝ in 𝓝[>] 0, ∑ k, D k t ≤ K * t ^ 3)
    (hS : ∑ k, part (b k) (σ k) (c k x) (s k) = 0)
    (hA : ∑ k, part (b k) (σ k) (c k x) (v k) < 0) :
    ∀ U ∈ 𝓝 x, ∃ p ∈ U, InBox lo up p ∧ viol b c p < viol b c x := by
  refine lower_point_near hx hw hS h1 hf ?_
  have h2 : Tendsto (fun t : ℝ => (∑ k, part (b k) (σ k) (c k x) (v k)) / 2 + K * t) (𝓝[>] 0)
      (𝓝 ((∑ k, part (b k) (σ k) (c k x) (v k)) / 2)) := by
    have h3 : Continuous fun t : ℝ =>
        (∑ k, part (b k) (σ k) (c k x) (v k)) / 2 + K * t := by fun_prop
    have h4 := h3.tendsto 0
    rw [mul_zero, add_zero] at h4
    exact h4.mono_left nhdsWithin_le_nhds
  filter_upwards [hD, h2.eventually (gt_mem_nhds (by linarith : _ / 2 < (0 : ℝ))),
    self_mem_nhdsWithin] with t h3 h4 ht
  have h5 := mul_neg_of_pos_of_neg (pow_pos (Set.mem_Ioi.1 ht) 2) h4
  nlinarith

/-! ### Quadratic rows -/

open Matrix in
/-- A quadratic row. -/
noncomputable def quad (H : Matrix ι ι ℝ) (a : ι → ℝ) (e : ℝ) (p : ι → ℝ) : ℝ :=
  1 / 2 * (p ⬝ᵥ H *ᵥ p) + a ⬝ᵥ p + e

open Matrix in
/-- The value along the arc, exact: the terms after `t²` are `t³/2 d'Hw + t⁴/8 w'Hw`. -/
theorem quad_arc {H : Matrix ι ι ℝ} (hH : H.IsSymm) (a : ι → ℝ) (e : ℝ) (x d w : ι → ℝ) (t : ℝ) :
    quad H a e (arc x d w t) - (quad H a e x + (t * ((H *ᵥ x + a) ⬝ᵥ d)
      + t ^ 2 / 2 * (d ⬝ᵥ H *ᵥ d + (H *ᵥ x + a) ⬝ᵥ w)))
      = t ^ 3 / 2 * (d ⬝ᵥ H *ᵥ w) + t ^ 4 / 8 * (w ⬝ᵥ H *ᵥ w) := by
  have hsym : ∀ p r : ι → ℝ, p ⬝ᵥ H *ᵥ r = r ⬝ᵥ H *ᵥ p := fun p r => by
    rw [dotProduct_mulVec, ← mulVec_transpose, hH.eq, dotProduct_comm]
  have harc : arc x d w t = x + t • d + (t ^ 2 / 2) • w := by
    funext j
    simp [arc]
  rw [harc]
  unfold quad
  simp only [mulVec_add, mulVec_smul, dotProduct_add, add_dotProduct, dotProduct_smul,
    smul_dotProduct, smul_eq_mul]
  rw [hsym d x, hsym w x, hsym w d, dotProduct_comm (H *ᵥ x) d, dotProduct_comm (H *ᵥ x) w,
    hsym d x, hsym w x]
  ring

open Matrix in
/-- The error term `D_k` of the code. -/
theorem quad_arc_error {H : Matrix ι ι ℝ} (hH : H.IsSymm) (a : ι → ℝ) (e : ℝ) (x d w : ι → ℝ)
    {t : ℝ} (ht : 0 ≤ t) :
    |quad H a e (arc x d w t) - (quad H a e x + (t * ((H *ᵥ x + a) ⬝ᵥ d)
      + t ^ 2 / 2 * (d ⬝ᵥ H *ᵥ d + (H *ᵥ x + a) ⬝ᵥ w)))|
      ≤ t ^ 3 / 2 * |d ⬝ᵥ H *ᵥ w| + t ^ 4 / 8 * |w ⬝ᵥ H *ᵥ w| := by
  rw [quad_arc hH]
  refine (abs_add_le _ _).trans (le_of_eq ?_)
  rw [abs_mul, abs_mul, abs_of_nonneg (by positivity : 0 ≤ t ^ 3 / 2),
    abs_of_nonneg (by positivity : 0 ≤ t ^ 4 / 8)]

open Matrix in
/-- Quadratic rows over a box: only data at `x` is asked for. -/
theorem quad_not_least_of_arc {lo up : ι → Option ℝ} {x d w : ι → ℝ} {b : κ → Bool}
    {σ : κ → Side} {H : κ → Matrix ι ι ℝ} {a : κ → ι → ℝ} {e : κ → ℝ}
    (hH : ∀ k, (H k).IsSymm) (hx : InBox lo up x) (hw : IntoBox lo up x d w)
    (hσ : ∀ k, Starts (b k) (σ k) (quad (H k) (a k) (e k) x) ((H k *ᵥ x + a k) ⬝ᵥ d))
    (hS : ∑ k, part (b k) (σ k) (quad (H k) (a k) (e k) x) ((H k *ᵥ x + a k) ⬝ᵥ d) = 0)
    (hA : curv b σ (fun k => quad (H k) (a k) (e k) x) (fun k => d ⬝ᵥ H k *ᵥ d)
      (fun k => H k *ᵥ x + a k) w < 0) :
    ¬IsLocalMinOn (viol b fun k => quad (H k) (a k) (e k)) {p | InBox lo up p} x := by
  intro hmin
  have h := not_least_of_arc (c := fun k => quad (H k) (a k) (e k))
    (v := fun k => d ⬝ᵥ H k *ᵥ d + (H k *ᵥ x + a k) ⬝ᵥ w) hx hw hσ (fun k => ?_) hS hA
  · obtain ⟨U, hU, h1⟩ := mem_nhdsWithin_iff_exists_mem_nhds_inter.1 hmin
    obtain ⟨p, hp, hb, hlt⟩ := h U hU
    exact absurd (h1 ⟨hp, hb⟩) (not_le.2 hlt)
  · simp only [quad_arc (hH k)]
    have h3 : (fun t : ℝ => t ^ 3) =o[𝓝[>] 0] fun t => t ^ 2 :=
      (isLittleO_pow_pow (by norm_num : 2 < 3)).mono nhdsWithin_le_nhds
    have h4 : (fun t : ℝ => t ^ 4) =o[𝓝[>] 0] fun t => t ^ 2 :=
      (isLittleO_pow_pow (by norm_num : 2 < 4)).mono nhdsWithin_le_nhds
    have h5 := (h3.const_mul_left (d ⬝ᵥ H k *ᵥ w / 2)).add
      (h4.const_mul_left (w ⬝ᵥ H k *ᵥ w / 8))
    refine h5.congr_left fun t => ?_
    ring

/-! ### Countermodels -/

/-- RULE-LEVEL. One answer per direction is no pass. `h = |1 + (y² - x²)/2| + |(x² - 2xy)/2|` at
0: both gradients vanish, every price `η ∈ [-1, 1]` of the second row is stationary. The price 0
has the eigenvectors (1, 0) and (0, 1); along the first the price 1 has curvature 0, along the
second the price 0 has curvature 1. Still `h` falls along the straight line (2, 1). -/
theorem per_direction_is_no_pass :
    let q1 : ℝ → ℝ → ℝ := fun x y => y ^ 2 - x ^ 2
    let q2 : ℝ → ℝ → ℝ := fun x y => x ^ 2 - 2 * x * y
    let h : ℝ → ℝ → ℝ := fun x y => |1 + q1 x y / 2| + |q2 x y / 2|
    q1 1 0 + 1 * q2 1 0 = 0 ∧ 0 < q1 0 1 + 0 * q2 0 1
      ∧ (∀ t : ℝ, 0 < t → t ≤ 1 / 2 → h (2 * t) t < h 0 0)
      ∧ h (2 * √(2 / 3)) √(2 / 3) = 0 := by
  intro q1 q2 h
  refine ⟨by simp [q1, q2], by simp [q1, q2], fun t h0 h1 => ?_, ?_⟩
  · have e1 : 1 + q1 (2 * t) t / 2 = 1 - 3 / 2 * t ^ 2 := by simp only [q1]; ring
    have e2 : q2 (2 * t) t / 2 = 0 := by simp only [q2]; ring
    have e3 : h 0 0 = 1 := by simp [h, q1, q2]
    have h2 : 0 < t ^ 2 := by positivity
    have h3 : t ^ 2 ≤ 1 / 4 := by nlinarith
    simp only [h] at e3 ⊢
    rw [e3, e1, e2, abs_zero, add_zero, abs_of_nonneg (by linarith)]
    linarith
  · have h2 : √(2 / 3 : ℝ) ^ 2 = 2 / 3 := Real.sq_sqrt (by norm_num)
    have e1 : 1 + q1 (2 * √(2 / 3)) √(2 / 3) / 2 = 0 := by
      simp only [q1]
      linear_combination (-3 / 2) * h2
    have e2 : q2 (2 * √(2 / 3)) √(2 / 3) / 2 = 0 := by simp only [q2]; ring
    simp only [h]
    rw [e1, e2, abs_zero, add_zero]

/-- SHIPPED-BEHAVIOUR (read from the code, not run) and RULE-LEVEL. A pass does not exclude an arc.
The row `y - x²` with price 0 is held, so the span of the cone is the first axis, the reduced matrix
is 0 there and `run_dense` ends in `kPassed`; its header says that a pass excludes no curve.
`h = |1 + x y| + |y - x²|` at 0: the prices are (1, 0) and unique, the critical directions are
(±1, 0), the curvature there is 0, and `h = 1 - t³` on `(-t, t²)`; (-1, 1) is feasible. -/
theorem zero_curvature_is_no_pass :
    let h : ℝ → ℝ → ℝ := fun x y => |1 + x * y| + |y - x ^ 2|
    (∀ t : ℝ, 0 < t → t ≤ 1 → h (-t) (t ^ 2) = 1 - t ^ 3) ∧ h 0 0 = 1 ∧ h (-1) 1 = 0 := by
  intro h
  refine ⟨fun t h0 h1 => ?_, by simp [h], by simp [h]⟩
  have e1 : 1 + -t * t ^ 2 = 1 - t ^ 3 := by ring
  have e2 : t ^ 2 - (-t) ^ 2 = 0 := by ring
  have h3 : t ^ 3 ≤ 1 := pow_le_one₀ h0.le h1
  simp only [h]
  rw [e1, e2, abs_zero, add_zero, abs_of_nonneg (by linarith)]

/-- SHIPPED-BEHAVIOUR (read from the code, not run) and RULE-LEVEL. A strict local least violation
is refuted when its slope is below the phase's tolerance, as the header of the check says. The point
that is taken instead has a lower violation, so no wrong word comes of it. The example: one row, one
bound `0 ≤ x`, slope 5e-7. -/
theorem least_violation_refuted :
    let h : ℝ → ℝ := fun x => |1 + x / 2000000 - x ^ 2 / 2|
    (∀ x : ℝ, 0 < x → x < 1 / 1000000 → h 0 < h x) ∧ h (1 / 10) < h 0 - 1 / 250 := by
  intro h
  have e0 : h 0 = 1 := by simp [h]
  refine ⟨fun x h0 h1 => ?_, ?_⟩
  · rw [e0]
    refine lt_of_lt_of_le ?_ (le_abs_self _)
    nlinarith
  · rw [e0]
    simp only [h]
    rw [abs_of_nonneg (by norm_num)]
    norm_num

/-- LOGICAL COUNTERMODEL, degenerate box. `not_least_of_arc` without a hypothesis on the arc and the
box: the row `1 - x²/2` with `x` fixed at 0. -/
theorem box_hypothesis_needed :
    (∀ t : ℝ, (1 : ℝ) - t ^ 2 / 2 = 1 + (t * 0 + t ^ 2 / 2 * (-1)))
      ∧ ∀ p : ℝ, 0 ≤ p → p ≤ 0 → ¬|1 - p ^ 2 / 2| < |1 - (0 : ℝ) ^ 2 / 2| := by
  refine ⟨fun t => by ring, fun p h0 h1 => ?_⟩
  rw [le_antisymm h1 h0]
  exact lt_irrefl _

/-- LOGICAL COUNTERMODEL. A test on the value alone fails for all small `t` on an equality row that
is a little below zero, although the row is counted as on its kink; `Fits` holds. -/
theorem value_sign_is_too_strong :
    (∀ t : ℝ, 0 < t → t < 1 / 10000000 → ¬0 ≤ -(1 / 10000000 : ℝ) + (t * 1 + t ^ 2 / 2 * 0))
      ∧ ∀ t : ℝ, 0 < t → Fits true .up (-(1 / 10000000)) (t * 1 + t ^ 2 / 2 * 0) :=
  ⟨fun t _ h1 h => by linarith, fun t h0 => Or.inl (by linarith)⟩

/-- RULE-LEVEL. `P > 0` does not force a measured fall above `E`: here `E = 1`, `P = 1/2`, the
true fall is `P + E`, each value is wrong by `E/2`, and the measured fall is `1/2`. -/
theorem positive_promise_not_enough :
    ∃ h1 h2 m1 m2 E P : ℝ, 0 < P ∧ h2 ≤ h1 - (P + E) ∧ |m1 - h1| ≤ E / 2 ∧ |m2 - h2| ≤ E / 2
      ∧ ¬E < m1 - m2 :=
  ⟨3 / 2, 0, 1, 1 / 2, 1, 1 / 2, by norm_num, by norm_num, by norm_num [abs_le],
    by norm_num [abs_le], by norm_num⟩

end GlobalizationProofs.SqpSecondOrderArc
