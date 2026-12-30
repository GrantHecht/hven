import Mathlib

/-!
# The check at an optimal end

The code is `SqpSolverImpl::ask_at_end`, `keep_end` and `put_back_end`, `may_leave_again` and
`new_end_is_returned` (`src/sqp/sqp_solver.cpp`), and `curvature_excess`
(`src/sqp/curvature_excess.cpp`). Where the first-order test passes, the subproblem at the point is
solved once more. A step whose fall comes from curvature is tried, and the point before it is kept.
The check exists only with exact second derivatives, in the main driver and not in a restoration
phase, and with the active-set kernel alone (`end_is_checked`).

* `slope_allowance`, `curvature_of_fall`: a fall above what the residuals of the first-order test
  can give is one of negative curvature. This is the inequality in the header of `curvature_excess`,
  for any prices of the bounds (`box_any`) and any step.
* `window_ends`, `halvings`: at an unchanged point the region reaches its floor after finitely many
  rejections.
* `falls`, `no_return`, `releases_le_card`: by `may_leave_again` the values of the ends that are
  left fall strictly, so none comes back. `rounded_share_can_stall`: RULE-LEVEL, the share of the
  promised fall alone does not do this in rounded numbers, which is why the code asks for both.
* `no_infinite_run`: the solve with its releases ends, if each way from an end does.
  `loops_without_comparison`: LOGICAL COUNTERMODEL, without the comparison of the values it need
  not.
* `returned_le`: the end that is returned is the lower one, or higher by at most the smaller of the
  two amounts by which the feasibility tolerance moves the objective.

**Gaps.** `curvature_excess` adds with exact sums and rounds its result down, so `slope_allowance`
holds for it as it stands; the step, the prices and the matrix are the stored ones. The fall is that
of the subproblem and not of the problem: what the word on the end claims is about the subproblem.
The statements on values hold for the stored numbers as they are compared. **Assumed of the
solver**: between two ends it makes finitely many majors (`Phase.moving`), which rests on its
limits, and at a rejected step the region shrinks by a fixed factor. `releases_le` asks for a lower
limit of the promised falls, which is not known of a solve. A failed or refused subproblem ends the
check (`kNotVerified`, `kWayDownLeft`), and that says nothing about the point. -/

namespace GlobalizationProofs.SqpEndCheck

open Finset

/-! ### 1. The slope

`g` is the gradient of the subproblem, `G = g + Ae' le + Ai' li` that of the Lagrangian, `d` a step
that the subproblem allows. The window has no term: its sides have no price at the point. -/

section Slope

/-- One variable with both sides active: `a = lo - x`, `b = up - x`. -/
theorem box_fixed {G d a b : ℝ} (ha : a ≤ d) (hb : d ≤ b) :
    -(G * d) ≤ max 0 G * max 0 (-a) + max 0 (-G) * max 0 b := by
  rcases le_total 0 G with h | h
  · rw [max_eq_right h, max_eq_left (neg_nonpos.2 h), zero_mul, add_zero]
    nlinarith [le_max_right (0 : ℝ) (-a)]
  · rw [max_eq_left h, max_eq_right (neg_nonneg.2 h), zero_mul, zero_add]
    nlinarith [le_max_right (0 : ℝ) b]

/-- One variable with the lower side active: a price of the wrong sign is the residual, one of the
right sign is charged with the distance to the side. If the point is beyond the side, nothing is
charged. -/
theorem box_lower {G d a : ℝ} (ha : a ≤ d) :
    -(G * d) ≤ max 0 (-G) * |d| + max 0 G * max 0 (-a) := by
  rcases le_total 0 G with h | h
  · rw [max_eq_right h, max_eq_left (neg_nonpos.2 h), zero_mul, zero_add]
    nlinarith [le_max_right (0 : ℝ) (-a)]
  · rw [max_eq_left h, max_eq_right (neg_nonneg.2 h), zero_mul, add_zero]
    nlinarith [le_abs_self d]

theorem box_upper {G d b : ℝ} (hb : d ≤ b) :
    -(G * d) ≤ max 0 G * |d| + max 0 (-G) * max 0 b := by
  have := box_lower (G := -G) (d := -d) (a := -b) (neg_le_neg hb)
  simpa using this

theorem box_free (G d : ℝ) : -(G * d) ≤ |G| * |d| := by
  rw [← abs_mul]; exact neg_le_abs _

/-- One variable as the code counts it: ANY number `p` may stand for the price of a side. What is
left of `G` is residual, and `p` is charged with the step toward its side, or with the distance to
it if that is larger. Nothing is asked of the step or of the bounds. -/
theorem box_any (G p d dist : ℝ) :
    -(G * d) ≤ |G - p| * |d| + |p| * max 0 (max dist (if 0 ≤ p then -d else d)) := by
  have h1 := box_free (G - p) d
  have h2 : -(p * d) ≤ |p| * max 0 (max dist (if 0 ≤ p then -d else d)) := by
    split_ifs with h
    · rw [abs_of_nonneg h]
      have := mul_le_mul_of_nonneg_left ((le_max_right dist (-d)).trans (le_max_right 0 _)) h
      linarith
    · rw [abs_of_neg (not_le.1 h)]
      have := mul_le_mul_of_nonneg_left ((le_max_right dist d).trans (le_max_right 0 _))
        (neg_nonneg.2 (not_le.1 h).le)
      linarith
  linarith

/-- One inequality row `t + c ≤ 0`, `t = a'd`, with the miss `m` of the step. A price of the right
sign is charged with the distance to the side and the miss, a violated row (`c > 0`) with the miss
alone. One of the wrong sign is charged with `B`, all that the row can move. -/
theorem row_term {l t c m B : ℝ} (h : t + c ≤ m) (hB : |t| ≤ B) :
    l * t ≤ max 0 l * (max 0 (-c) + m) + max 0 (-l) * B := by
  have h1 := le_max_right (0 : ℝ) (-c)
  rcases le_total 0 l with hl | hl
  · rw [max_eq_right hl, max_eq_left (neg_nonpos.2 hl), zero_mul, add_zero]
    exact mul_le_mul_of_nonneg_left (by linarith) hl
  · rw [max_eq_left hl, max_eq_right (neg_nonneg.2 hl), zero_mul, zero_add]
    nlinarith [neg_abs_le t]

variable {n e i : Type*} [Fintype n] [Fintype e] [Fintype i]

theorem row_size {a d : n → ℝ} {A : ℝ} (h : ∀ j, |a j| ≤ A) :
    |∑ j, a j * d j| ≤ A * ∑ j, |d j| := by
  rw [mul_sum]
  refine (abs_sum_le_sum_abs _ _).trans (sum_le_sum fun j _ => ?_)
  rw [abs_mul]
  exact mul_le_mul_of_nonneg_right (h j) (abs_nonneg _)

/-- **What the slope can give, from numbers measured at the point.** `s`, `w`: the residual and the
product of price and distance of each variable, from the four statements above. `A k`: the largest
entry of row `k`. `me`, `mi`: the misses of the rows by the step, measured at the step. -/
theorem slope_allowance {g G d s w : n → ℝ} {Ae : e → n → ℝ} {Ai : i → n → ℝ} {ce le me : e → ℝ}
    {ci li mi A : i → ℝ} {R : ℝ}
    (hG : ∀ j, G j = g j + ∑ k, le k * Ae k j + ∑ k, li k * Ai k j)
    (hbox : ∀ j, -(G j * d j) ≤ s j * |d j| + w j) (hs : ∀ j, s j ≤ R)
    (he : ∀ k, |(∑ j, Ae k j * d j) + ce k| ≤ me k)
    (hi : ∀ k, (∑ j, Ai k j * d j) + ci k ≤ mi k)
    (hA : ∀ k j, |Ai k j| ≤ A k) :
    -(∑ j, g j * d j) ≤ R * ∑ j, |d j| + ∑ j, w j + ∑ k, |le k| * (|ce k| + me k)
      + ∑ k, max 0 (li k) * (max 0 (-ci k) + mi k)
      + (∑ k, max 0 (-li k) * A k) * ∑ j, |d j| := by
  have h1 : -(∑ j, g j * d j) = ∑ j, -(G j * d j) + ∑ k, le k * ∑ j, Ae k j * d j
      + ∑ k, li k * ∑ j, Ai k j * d j := by
    have a : ∑ k, le k * ∑ j, Ae k j * d j = ∑ j, (∑ k, le k * Ae k j) * d j := by
      simp_rw [mul_sum, sum_mul]
      rw [sum_comm]
      exact sum_congr rfl fun _ _ => sum_congr rfl fun _ _ => by ring
    have b : ∑ k, li k * ∑ j, Ai k j * d j = ∑ j, (∑ k, li k * Ai k j) * d j := by
      simp_rw [mul_sum, sum_mul]
      rw [sum_comm]
      exact sum_congr rfl fun _ _ => sum_congr rfl fun _ _ => by ring
    rw [a, b, ← sum_neg_distrib, ← sum_add_distrib, ← sum_add_distrib]
    exact sum_congr rfl fun j _ => by rw [hG j]; ring
  have h2 : ∑ j, -(G j * d j) ≤ R * ∑ j, |d j| + ∑ j, w j := by
    rw [mul_sum, ← sum_add_distrib]
    refine sum_le_sum fun j _ => (hbox j).trans ?_
    linarith [mul_le_mul_of_nonneg_right (hs j) (abs_nonneg (d j))]
  have h3 : ∑ k, le k * ∑ j, Ae k j * d j ≤ ∑ k, |le k| * (|ce k| + me k) := by
    refine sum_le_sum fun k _ => (le_abs_self _).trans ?_
    rw [abs_mul]
    refine mul_le_mul_of_nonneg_left ?_ (abs_nonneg _)
    have := abs_sub ((∑ j, Ae k j * d j) + ce k) (ce k)
    rw [add_sub_cancel_right] at this
    linarith [he k]
  have h4 : ∑ k, li k * ∑ j, Ai k j * d j ≤ ∑ k, max 0 (li k) * (max 0 (-ci k) + mi k)
      + (∑ k, max 0 (-li k) * A k) * ∑ j, |d j| := by
    rw [sum_mul, ← sum_add_distrib]
    refine sum_le_sum fun k _ => ?_
    have := row_term (l := li k) (hi k) (row_size (d := d) (hA k))
    rwa [← mul_assoc] at this
  linarith

/-- A fall above the allowance is one of curvature, by at least what is above it. `s = g'd`,
`c = d'Hd`. -/
theorem curvature_of_fall {s c A : ℝ} (hs : -s ≤ A) (h : A < -(s + c / 2)) :
    c < 0 ∧ -(s + c / 2) - A ≤ -c / 2 := by
  constructor <;> linarith

/-- RULE-LEVEL. The product of price and distance cannot be left out, however small the distance: a
variable with the bound `x ≥ 0` at `x = t` and the price `1 / t`, no curvature, no residual, no row.
The step to the bound falls by 1. -/
theorem distance_counts {t : ℝ} (ht : 0 < t) : ∃ g d : ℝ, 0 ≤ g ∧ 0 ≤ t + d ∧ |d| = t ∧
    -(g * d) = 1 :=
  ⟨1 / t, -t, by positivity, by linarith, by rw [abs_neg, abs_of_pos ht], by field_simp⟩

end Slope

/-! ### 2. At an unchanged point -/

section Window

/-- `N` checks at the windows `Δ 0, Δ 1, ...`. Assumed of the driver: a rejection leaves at most the
share `θ` of the window, and nothing else changes it there; no check below the floor `m`. -/
theorem window_ends {Δ : ℕ → ℝ} {θ m : ℝ} {N K : ℕ} (h0 : 0 ≤ θ)
    (hs : ∀ k, k + 1 < N → Δ (k + 1) ≤ θ * Δ k) (hm : ∀ k < N, m ≤ Δ k)
    (hK : θ ^ K * Δ 0 < m) : N ≤ K := by
  have h : ∀ k < N, Δ k ≤ θ ^ k * Δ 0 := by
    intro k
    induction k with
    | zero => simp
    | succ k ih =>
      intro hk
      calc Δ (k + 1) ≤ θ * Δ k := hs k hk
        _ ≤ θ * (θ ^ k * Δ 0) := mul_le_mul_of_nonneg_left (ih (by omega)) h0
        _ = _ := by ring
  by_contra hN
  have hN : K < N := not_le.1 hN
  linarith [h K hN, hm K hN]

theorem floor_reached {θ m : ℝ} (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) (Δ : ℝ) :
    ∃ K : ℕ, θ ^ K * Δ < m := by
  have h := (tendsto_pow_atTop_nhds_zero_of_lt_one h0 h1).mul_const Δ
  rw [zero_mul] at h
  exact (h.eventually (gt_mem_nhds hm)).exists

/-- Halving from 1 to the floor 1e-10: at most 34 checks. From 1e10, the largest window: 67. -/
theorem halvings : (1 / 2 : ℝ) ^ 34 * 1 < 1 / 10 ^ 10 ∧
    (1 / 2 : ℝ) ^ 67 * 10 ^ 10 < 1 / 10 ^ 10 := by
  constructor <;> norm_num

end Window

/-! ### 3. The released ends -/

section Ends

/-- `may_leave_again`, `σ = 1e-4`. When a second release is allowed: the value is lower as a stored
number, and by the share `σ` of the fall `D` that was promised to the step with which the solve left
the end before. -/
def Lower (σ D v v' : ℝ) : Prop := v' < v ∧ v' ≤ v - σ * D

/-- RULE-LEVEL. With `D > 0` the second half gives the first in exact numbers, not in rounded ones:
`rnd` is rounding to an integer. The end has the same value and passes the rounded half alone. -/
theorem rounded_share_can_stall : ∃ (rnd : ℝ → ℝ) (σ D v v' : ℝ), Monotone rnd ∧ 0 < σ ∧ 0 < D ∧
    v' ≤ rnd (v - σ * D) ∧ ¬ v' < v := by
  have h : ⌈(1 : ℝ) - 1 / 10 * 1⌉ = 1 := by rw [Int.ceil_eq_iff]; norm_num
  refine ⟨fun x => (⌈x⌉ : ℝ), 1 / 10, 1, 1, 1, fun a b h => Int.cast_le.2 (Int.ceil_mono h),
    by norm_num, by norm_num, ?_, lt_irrefl _⟩
  show (1 : ℝ) ≤ (⌈(1 : ℝ) - 1 / 10 * 1⌉ : ℝ)
  rw [h, Int.cast_one]

variable {X : Type*} {x : ℕ → X} {f : X → ℝ} {D : ℕ → ℝ} {σ : ℝ} {N : ℕ}

theorem falls (h : ∀ k, k + 1 < N → Lower σ (D k) (f (x k)) (f (x (k + 1)))) {a b : ℕ}
    (hab : a < b) (hb : b < N) : f (x b) < f (x a) := by
  induction b, hab using Nat.le_induction with
  | base => exact (h a hb).1
  | succ b _ ih => exact (h b hb).1.trans (ih (by omega))

/-- No released end comes back. -/
theorem no_return (h : ∀ k, k + 1 < N → Lower σ (D k) (f (x k)) (f (x (k + 1)))) {a b : ℕ}
    (hab : a < b) (hb : b < N) : x a ≠ x b := fun he => by
  have := falls h hab hb
  rw [he] at this
  exact lt_irrefl _ this

/-- At most as many releases as there are stored numbers. -/
theorem releases_le_card {S : Finset ℝ} (hS : ∀ k < N, f (x k) ∈ S)
    (h : ∀ k, k + 1 < N → Lower σ (D k) (f (x k)) (f (x (k + 1)))) : N ≤ S.card := by
  have := card_le_card_of_injOn (s := range N) (t := S) (fun k => f (x k))
    (fun k hk => hS k (by simpa using hk)) (fun a ha b hb hab => by
      have ha : a < N := by simpa using ha
      have hb : b < N := by simpa using hb
      rcases lt_trichotomy a b with c | c | c
      · exact absurd hab (falls h c hb).ne'
      · exact c
      · exact absurd hab (falls h c ha).ne)
  simpa using this

/-- A number that says something, if the promised falls have a lower limit `D₀` and the values of
the ends have one too. Neither is known of a solve. -/
theorem releases_le {D₀ low : ℝ} (hσ : 0 < σ) (hD₀ : 0 < D₀) (hD : ∀ k, D₀ ≤ D k)
    (hlow : ∀ k < N, low ≤ f (x k)) (hN : 0 < N)
    (h : ∀ k, k + 1 < N → Lower σ (D k) (f (x k)) (f (x (k + 1)))) :
    ((N - 1 : ℕ) : ℝ) ≤ (f (x 0) - low) / (σ * D₀) := by
  have a : ∀ k < N, f (x k) ≤ f (x 0) - k * (σ * D₀) := by
    intro k
    induction k with
    | zero => simp
    | succ k ih =>
      intro hk
      have := (h k hk).2
      have := ih (by omega)
      have := mul_le_mul_of_nonneg_left (hD k) hσ.le
      push_cast
      linarith
  rw [le_div_iff₀ (mul_pos hσ hD₀)]
  linarith [a (N - 1) (by omega), hlow (N - 1) (by omega)]

end Ends

/-! ### 4. The whole solve -/

section Solve

/-- `still`: the solve stands at a released end, with its window. `moving b`: a step was accepted,
and the driver makes at most `b` more majors before the first-order test passes again or it ends.
-/
inductive Phase
  | still (Δ : ℝ)
  | moving (b : ℕ)

/-- The value of the last released end, and the phase. An end of the solve is the absence of a
step. Assumed of the driver: see `window_ends`; `leave` gives a finite number of majors (its own
limits). Of the check: a release needs a lower stored number. -/
inductive Step (S : Finset ℝ) (θ m : ℝ) : ℝ × Phase → ℝ × Phase → Prop
  | reject {v Δ Δ'} (hm : m ≤ Δ) (hs : Δ' ≤ θ * Δ) : Step S θ m (v, .still Δ) (v, .still Δ')
  | leave {v Δ} (b : ℕ) : Step S θ m (v, .still Δ) (v, .moving b)
  | major {v b} : Step S θ m (v, .moving (b + 1)) (v, .moving b)
  | release {v v' b Δ} (hS : v' ∈ S) (hv : v' < v) : Step S θ m (v, .moving b) (v', .still Δ)

variable {S : Finset ℝ} {θ m : ℝ}

/-- How many checks fit between a window and the floor. -/
noncomputable def room (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) (Δ : ℝ) : ℕ :=
  open Classical in Nat.find (floor_reached h0 h1 hm Δ)

theorem room_lt (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) {Δ Δ' : ℝ} (h : m ≤ Δ) (hs : Δ' ≤ θ * Δ) :
    room h0 h1 hm Δ' < room h0 h1 hm Δ := by
  classical
  have a : θ ^ room h0 h1 hm Δ * Δ < m := by
    unfold room; exact Nat.find_spec (floor_reached h0 h1 hm Δ)
  obtain ⟨k, hk⟩ : ∃ k, room h0 h1 hm Δ = k + 1 := by
    refine Nat.exists_eq_succ_of_ne_zero fun h' => ?_
    rw [h', pow_zero, one_mul] at a
    linarith
  rw [hk] at a ⊢
  refine Nat.lt_succ_of_le ?_
  unfold room
  refine Nat.find_min' _ ?_
  calc θ ^ k * Δ' ≤ θ ^ k * (θ * Δ) := mul_le_mul_of_nonneg_left hs (pow_nonneg h0 k)
    _ = θ ^ (k + 1) * Δ := by ring
    _ < m := a

/-- The measure: the stored numbers below the value, then the phase, then what is left in it. -/
noncomputable def rank (S : Finset ℝ) (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) :
    ℝ × Phase → ℕ × ℕ × ℕ
  | (v, .still Δ) => ((S.filter (· < v)).card, 1, room h0 h1 hm Δ)
  | (v, .moving b) => ((S.filter (· < v)).card, 0, b)

/-- Every step lowers the measure, so the solve with its releases ends. -/
theorem step_wf (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) :
    WellFounded fun t s => Step S θ m s t := by
  have wf : WellFounded (Prod.Lex (· < ·) (Prod.Lex (· < ·) (· < ·)) : ℕ × ℕ × ℕ → _ → Prop) :=
    WellFounded.prod_lex Nat.lt_wfRel.wf (WellFounded.prod_lex Nat.lt_wfRel.wf Nat.lt_wfRel.wf)
  refine Subrelation.wf ?_ (InvImage.wf (rank S h0 h1 hm) wf)
  intro t s h
  cases h with
  | reject hΔ hs => exact Prod.Lex.right _ (Prod.Lex.right _ (room_lt h0 h1 hm hΔ hs))
  | leave b => exact Prod.Lex.right _ (Prod.Lex.left _ _ Nat.zero_lt_one)
  | major => exact Prod.Lex.right _ (Prod.Lex.right _ (Nat.lt_succ_self _))
  | @release v v' b Δ hS hv =>
    refine Prod.Lex.left _ _ (card_lt_card ?_)
    refine (Finset.ssubset_iff_of_subset fun a ha => ?_).2
      ⟨v', mem_filter.2 ⟨hS, hv⟩, fun h => lt_irrefl _ (mem_filter.1 h).2⟩
    rw [mem_filter] at ha ⊢
    exact ⟨ha.1, ha.2.trans hv⟩

theorem no_infinite_run (h0 : 0 ≤ θ) (h1 : θ < 1) (hm : 0 < m) :
    ¬ ∃ s : ℕ → ℝ × Phase, ∀ k, Step S θ m (s k) (s (k + 1)) := by
  rintro ⟨s, hs⟩
  exact (wellFounded_iff_isEmpty_descending_chain.1 (step_wf (S := S) h0 h1 hm)).false ⟨s, hs⟩

/-- LOGICAL COUNTERMODEL. Without the comparison of the values: the same end is left and released
again and again. Every step but that release is one of `Step`. -/
theorem loops_without_comparison : ∃ s : ℕ → ℝ × Phase, ∀ k,
    Step {0} (1 / 2) (1 / 10) (s k) (s (k + 1)) ∨
      ((s k).1 = (s (k + 1)).1 ∧ s k = (0, .moving 0) ∧ s (k + 1) = (0, .still 1)) := by
  refine ⟨fun k => if k % 2 = 0 then (0, .still 1) else (0, .moving 0), fun k => ?_⟩
  rcases Nat.mod_two_eq_zero_or_one k with h | h
  · have h' : (k + 1) % 2 = 1 := by omega
    left; simp only [h, h', ite_true, one_ne_zero, ite_false]
    exact Step.leave 0
  · have h' : (k + 1) % 2 = 0 := by omega
    right; simp [h, h']

end Solve

/-! ### 5. What is returned -/

section Returned

/-- `new_end_is_returned`: the kept end `k` against the last first-order end `l`. `cert`: the check
has found nothing at the last one, and the two amounts are finite.
`a`, `b`: what the feasibility tolerance can move the value at each. -/
noncomputable def returned (cert : Prop) [Decidable cert] (k l a b : ℝ) : ℝ :=
  if l < k then l else if cert ∧ l - k ≤ min a b then l else k

/-- The price of preferring the end where nothing was found: at most the smaller of the two. Where
the check has found something, none. -/
theorem returned_le (cert : Prop) [Decidable cert] {k l a b : ℝ} (ha : 0 ≤ a) (hb : 0 ≤ b) :
    returned cert k l a b ≤ min k l + min a b ∧ (¬ cert → returned cert k l a b = min k l) := by
  have hab : 0 ≤ min a b := le_min ha hb
  unfold returned
  constructor
  · split_ifs with h h'
    · rw [min_eq_right h.le]; linarith
    · rw [min_eq_left (not_lt.1 h)]; linarith [h'.2]
    · rw [min_eq_left (not_lt.1 h)]; linarith
  · intro hc
    split_ifs with h h'
    · exact (min_eq_right h.le).symm
    · exact absurd h'.1 hc
    · exact (min_eq_left (not_lt.1 h)).symm

/-- RULE-LEVEL. With the larger of the two a large multiplier at one end hides a real difference. -/
theorem larger_hides : ∃ k l a b : ℝ, 0 ≤ a ∧ 0 ≤ b ∧ a ≤ 1 / 1000 ∧ l ≤ k + max a b ∧
    k + min a b < l ∧ l - k = 1 :=
  ⟨0, 1, 1 / 1000, 1, by norm_num, by norm_num, le_refl _, by norm_num, by norm_num, by norm_num⟩

end Returned

end GlobalizationProofs.SqpEndCheck
