import Mathlib

/-!
# The limits of the dual test, column by column

The code is `column_limit`, `column_limit_at_end`, `capped`, `price_cap` and the limits made of them
(`src/strict_fp/qp/kernel/dual_limits.cpp`), the test of a finished point (`each_column_body` in
`terminal_caps.cpp`), and the reach tests of the optimality phase (`Solve::beyond_tolerance`,
`Solve::release`). `t` is the optimality tolerance, `g j` the gradient entry of column `j`, and the
unit of the column is `m j = min (t * max 1 |g j|) (cap j)`.

**What a passed test says** (section 1, exact numbers):
* `backward_error`: the point satisfies the first-order conditions exactly for a problem whose costs
  differ by at most `L j` and whose row sides differ by at most `ell i`; an equality row stays one;
* `backward_minimizer`: if the Hessian is positive semidefinite it is a minimizer of that problem;
* `objective_bound`: what this says about the objective of the problem itself;
* `own_cost_hides`: RULE-LEVEL. The rule measures against the cost of the column itself. So a large
  given cost hides an error of order 1 in its own column, and the objective misses by 1.

**The computed test** (section 2):
* `end_test_exact`: the error bound counts against the point, and the unit is formed with
  `|g| - e`. So a column that passes in rounded numbers passes with `L j = 10 t max 1 |g j|` for the
  exact gradient entry;
* `cap_gives_caller`: a column within ten times the cap is within the driver's tolerance in
  both solver and caller units if the cap satisfies the ideal upper bound. The smallest-normal
  floor can violate that bound. The driver sets the cap (`cap_prices`) for the main subproblem
  and at an optimal end.

**The loop fits the end** (section 3). A label is left alone if its column is within the unit `m`,
the end asks for `10 m'` with the smaller unit `m'` and adds the rounding `F`:
* `takes_column`, `takes_with_dropped`, `takes_superbasic`: how large `F` may be against `m` so that
  what the loop leaves passes at the end; `unit_loss_capped` is their hypothesis on the two units;
* `eight_is_not_enough`: RULE-LEVEL, a limit of the second of them;
* `some_row`, `dropped_rows`: a column whose dropped rows are together beyond its limit has a row
  beyond its share, so there is a label to release; what dropping multipliers does to a column.

**Gaps.** `L`, `ell` and the errors are given numbers: that `F` bounds the rounding is
`multiplier_rounding_bound`, see `MultiplierBound.lean`. That a label at a side stands exactly on it
is a property of the kernel's labels and a hypothesis here. Limits are rounded down and sizes up in
the code; here both are exact. The code floors the cap at the smallest normal number.
`cap_gives_caller` requires that the returned cap still satisfy the ideal upper bound. Nothing is said about the test that the exact
reading (`exact_price`) replaces, which is stricter evidence for the same inequality. Where `F` is
too large for the theorems of section 3 the loop can leave a label that the end refuses; the solve
then ends without the word "optimal".
-/

namespace QpKernelProofs.DualLimits

open Finset

/-! ### 1. The test of a finished point -/

section EndPoint

variable {ι κ : Type*} [Fintype ι] [Fintype κ]

/-- `min c'x + x'Hx/2` with `lo ≤ Ax ≤ up` and `l ≤ x ≤ u`; `none` is an absent side. -/
structure Data (ι κ : Type*) where
  H : κ → κ → ℝ
  c : κ → ℝ
  A : ι → κ → ℝ
  lo : ι → Option ℝ
  up : ι → Option ℝ
  l : κ → Option ℝ
  u : κ → Option ℝ

variable (P : Data ι κ) (x : κ → ℝ) (y : ι → ℝ)

def Data.act (i : ι) : ℝ := ∑ j, P.A i j * x j
def Data.grad (j : κ) : ℝ := P.c j + ∑ k, P.H j k * x k
/-- The reduced gradient of column `j`. -/
def Data.red (j : κ) : ℝ := P.grad x j - ∑ i, y i * P.A i j
noncomputable def Data.obj : ℝ := ∑ j, P.c j * x j + (∑ j, ∑ k, x j * P.H j k * x k) / 2

def Data.InBox : Prop := ∀ j, (∀ b ∈ P.l j, b ≤ x j) ∧ ∀ b ∈ P.u j, x j ≤ b
def Data.Feasible : Prop :=
  P.InBox x ∧ ∀ i, (∀ b ∈ P.lo i, b ≤ P.act x i) ∧ ∀ b ∈ P.up i, P.act x i ≤ b

/-- The part of the reduced gradient that the multiplier of a bound cannot take is at most `L`. -/
def Data.Left (j : κ) (L : ℝ) : Prop :=
  (P.red x y j ≤ L ∨ P.l j = some (x j)) ∧ (-L ≤ P.red x y j ∨ P.u j = some (x j))

/-- Exact first-order conditions. -/
structure Data.KKT : Prop where
  feasible : P.Feasible x
  column : ∀ j, P.Left x y j 0
  low : ∀ i, 0 < y i → P.lo i = some (P.act x i)
  high : ∀ i, y i < 0 → P.up i = some (P.act x i)

/-- The test of a finished point in exact numbers: `L j` is the limit of column `j`, `ell i` that of
row `i`. A multiplier that is not 0 belongs to a side no further away than `ell i`. -/
structure Data.Passed (L : κ → ℝ) (ell : ι → ℝ) : Prop where
  box : P.InBox x
  row : ∀ i, (∀ b ∈ P.lo i, b ≤ P.act x i + ell i) ∧ ∀ b ∈ P.up i, P.act x i - ell i ≤ b
  low : ∀ i, 0 < y i → ∃ b, P.lo i = some b ∧ |P.act x i - b| ≤ ell i
  high : ∀ i, y i < 0 → ∃ b, P.up i = some b ∧ |P.act x i - b| ≤ ell i
  column : ∀ j, P.Left x y j (L j)

/-- The same problem with other costs and shifted row sides. -/
def Data.near (dc : κ → ℝ) (dl du : ι → ℝ) : Data ι κ :=
  { P with
    c := fun j => P.c j + dc j
    lo := fun i => (P.lo i).map (· + dl i)
    up := fun i => (P.up i).map (· + du i) }

variable {P x y}

omit [Fintype ι] in
/-- One row: how far its sides have to move. -/
theorem row_shift {r e v : ℝ} {lo up : Option ℝ} (he : 0 ≤ e)
    (hr : (∀ b ∈ lo, b ≤ r + e) ∧ ∀ b ∈ up, r - e ≤ b)
    (hl : 0 < v → ∃ b, lo = some b ∧ |r - b| ≤ e) (hu : v < 0 → ∃ b, up = some b ∧ |r - b| ≤ e) :
    ∃ dl du : ℝ, |dl| ≤ e ∧ |du| ≤ e ∧ (lo = up → dl = du) ∧
      (∀ b ∈ lo.map (· + dl), b ≤ r) ∧ (∀ b ∈ up.map (· + du), r ≤ b) ∧
      (0 < v → lo.map (· + dl) = some r) ∧ (v < 0 → up.map (· + du) = some r) := by
  by_cases h : lo = up
  · subst h
    cases lo with
    | none =>
      refine ⟨0, 0, by simpa, by simpa, fun _ => rfl, by simp, by simp, fun h => ?_, fun h => ?_⟩
      · obtain ⟨b, hb, _⟩ := hl h; cases hb
      · obtain ⟨b, hb, _⟩ := hu h; cases hb
    | some b =>
      have h1 := hr.1 b rfl
      have h2 := hr.2 b rfl
      have h3 : |r - b| ≤ e := abs_le.2 ⟨by linarith, by linarith⟩
      refine ⟨r - b, r - b, h3, h3, fun _ => rfl, ?_, ?_, fun _ => ?_, fun _ => ?_⟩ <;> simp
  · obtain ⟨dl, a1, a2, a3⟩ : ∃ dl : ℝ, |dl| ≤ e ∧ (∀ b ∈ lo.map (· + dl), b ≤ r) ∧
        (0 < v → lo.map (· + dl) = some r) := by
      cases lo with
      | none => exact ⟨0, by simpa, by simp, fun h => by obtain ⟨b, hb, _⟩ := hl h; cases hb⟩
      | some b =>
        by_cases hv : 0 < v
        · obtain ⟨b', hb, h3⟩ := hl hv
          cases hb
          exact ⟨r - b, h3, by simp, fun _ => by simp⟩
        · rcases le_total b r with hb | hb
          · exact ⟨0, by simpa, by simpa using hb, fun h => absurd h hv⟩
          · refine ⟨r - b, abs_le.2 ⟨by linarith [hr.1 b rfl], by linarith⟩, by simp,
              fun h => absurd h hv⟩
    obtain ⟨du, b1, b2, b3⟩ : ∃ du : ℝ, |du| ≤ e ∧ (∀ b ∈ up.map (· + du), r ≤ b) ∧
        (v < 0 → up.map (· + du) = some r) := by
      cases up with
      | none => exact ⟨0, by simpa, by simp, fun h => by obtain ⟨b, hb, _⟩ := hu h; cases hb⟩
      | some b =>
        by_cases hv : v < 0
        · obtain ⟨b', hb, h3⟩ := hu hv
          cases hb
          exact ⟨r - b, h3, by simp, fun _ => by simp⟩
        · rcases le_total r b with hb | hb
          · exact ⟨0, by simpa, by simpa using hb, fun h => absurd h hv⟩
          · refine ⟨r - b, abs_le.2 ⟨by linarith, by linarith [hr.2 b rfl]⟩, by simp,
              fun h => absurd h hv⟩
    exact ⟨dl, du, a1, b1, fun h' => absurd h' h, a2, b2, a3, b3⟩

omit [Fintype ι] [Fintype κ] in
/-- One column: how far its cost has to move. -/
theorem cost_shift {w L v : ℝ} {l u : Option ℝ} (hL : 0 ≤ L)
    (h : (w ≤ L ∨ l = some v) ∧ (-L ≤ w ∨ u = some v)) :
    ∃ d : ℝ, |d| ≤ L ∧ (w + d ≤ 0 ∨ l = some v) ∧ (0 ≤ w + d ∨ u = some v) := by
  obtain ⟨h1, h2⟩ := h
  rcases le_total 0 w with hw | hw
  · rcases h1 with h1 | h1
    · exact ⟨-w, by rw [abs_neg, abs_of_nonneg hw]; exact h1, .inl (by simp), .inl (by simp)⟩
    · exact ⟨0, by simpa, .inr h1, .inl (by simpa)⟩
  · rcases h2 with h2 | h2
    · exact ⟨-w, by rw [abs_neg, abs_of_nonpos hw]; linarith, .inl (by simp), .inl (by simp)⟩
    · exact ⟨0, by simpa, .inl (by simpa), .inr h2⟩

/-- **Backward error.** What passes is an exact first-order point of a problem whose costs differ by
at most `L j` and whose row sides differ by at most `ell i`; an equality row stays one. The Hessian,
the rows and the bounds of the variables are the given ones. -/
theorem backward_error {L : κ → ℝ} {ell : ι → ℝ} (hL : ∀ j, 0 ≤ L j) (hell : ∀ i, 0 ≤ ell i)
    (h : P.Passed x y L ell) :
    ∃ dc dl du, (∀ j, |dc j| ≤ L j) ∧ (∀ i, |dl i| ≤ ell i) ∧ (∀ i, |du i| ≤ ell i) ∧
      (∀ i, P.lo i = P.up i → dl i = du i) ∧ (P.near dc dl du).KKT x y := by
  choose dl du a1 a2 a3 a4 a5 a6 a7 using fun i =>
    row_shift (hell i) (h.row i) (h.low i) (h.high i)
  choose dc b1 b2 b3 using fun j => cost_shift (hL j) (h.column j)
  refine ⟨dc, dl, du, b1, a1, a2, a3, ⟨h.box, fun i => ⟨a4 i, a5 i⟩⟩, fun j => ?_, a6, a7⟩
  have e : (P.near dc dl du).red x y j = P.red x y j + dc j := by
    simp only [Data.red, Data.grad, Data.near]; ring
  constructor
  · rw [e]; exact b2 j
  · rw [e, neg_zero]; exact b3 j

omit [Fintype ι] in
/-- The change of the objective. -/
theorem obj_sub (hH : ∀ j k, P.H j k = P.H k j) (v : κ → ℝ) :
    P.obj v - P.obj x = ∑ j, P.grad x j * (v j - x j) +
      (∑ j, ∑ k, (v j - x j) * P.H j k * (v k - x k)) / 2 := by
  have h1 : ∑ j, ∑ k, x j * P.H j k * v k = ∑ j, ∑ k, v j * P.H j k * x k := by
    rw [sum_comm]
    exact sum_congr rfl fun j _ => sum_congr rfl fun k _ => by rw [hH k j]; ring
  have h2 : ∑ j, ∑ k, (v j - x j) * P.H j k * (v k - x k) =
      ∑ j, ∑ k, v j * P.H j k * v k - ∑ j, ∑ k, v j * P.H j k * x k -
        ∑ j, ∑ k, x j * P.H j k * v k + ∑ j, ∑ k, x j * P.H j k * x k := by
    simp only [← sum_sub_distrib, ← sum_add_distrib]
    exact sum_congr rfl fun j _ => sum_congr rfl fun k _ => by ring
  have h3 : ∑ j, P.grad x j * (v j - x j) = ∑ j, P.c j * v j - ∑ j, P.c j * x j +
      (∑ j, ∑ k, v j * P.H j k * x k - ∑ j, ∑ k, x j * P.H j k * x k) := by
    simp only [← sum_sub_distrib, ← sum_add_distrib, Data.grad]
    refine sum_congr rfl fun j _ => ?_
    have : (∑ k, P.H j k * x k) * (v j - x j) =
        ∑ k, (v j * P.H j k * x k - x j * P.H j k * x k) := by
      rw [sum_mul]; exact sum_congr rfl fun k _ => by ring
    rw [← this]; ring
  rw [h2, h3, h1]
  simp only [Data.obj]
  ring

/-- **What a passed test says about the problem itself.** No feasible point has an objective lower
by more than the limits times the distances and the row limits times the multipliers. -/
theorem objective_bound {L : κ → ℝ} {ell : ι → ℝ} (hH : ∀ j k, P.H j k = P.H k j)
    (hpsd : ∀ p : κ → ℝ, 0 ≤ ∑ j, ∑ k, p j * P.H j k * p k)
    (h : P.Passed x y L ell) {v : κ → ℝ} (hv : P.Feasible v) :
    P.obj x ≤ P.obj v + ∑ j, L j * |v j - x j| + ∑ i, |y i| * ell i := by
  have h1 : ∑ j, P.grad x j * (v j - x j) =
      ∑ j, P.red x y j * (v j - x j) + ∑ i, y i * (P.act v i - P.act x i) := by
    have e1 : ∑ i, y i * (P.act v i - P.act x i) = ∑ j, (∑ i, y i * P.A i j) * (v j - x j) := by
      simp only [Data.act, ← sum_sub_distrib, mul_sum, sum_mul]
      rw [sum_comm]
      exact sum_congr rfl fun j _ => sum_congr rfl fun i _ => by ring
    rw [e1, ← sum_add_distrib]
    exact sum_congr rfl fun j _ => by simp only [Data.red]; ring
  have h2 : -∑ j, L j * |v j - x j| ≤ ∑ j, P.red x y j * (v j - x j) := by
    rw [← sum_neg_distrib]
    refine sum_le_sum fun j _ => ?_
    obtain ⟨a, b⟩ := h.column j
    have c := hv.1 j
    rcases le_total 0 (v j - x j) with hp | hp
    · rw [abs_of_nonneg hp]
      rcases b with b | b
      · nlinarith
      · have : v j - x j = 0 := le_antisymm (by linarith [c.2 _ b]) hp
        simp [this]
    · rw [abs_of_nonpos hp]
      rcases a with a | a
      · nlinarith
      · have : v j - x j = 0 := le_antisymm hp (by linarith [c.1 _ a])
        simp [this]
  have h3 : -∑ i, |y i| * ell i ≤ ∑ i, y i * (P.act v i - P.act x i) := by
    rw [← sum_neg_distrib]
    refine sum_le_sum fun i _ => ?_
    rcases lt_trichotomy (y i) 0 with hy | hy | hy
    · obtain ⟨b, hb, hd⟩ := h.high i hy
      have := (hv.2 i).2 b hb
      have := abs_le.1 hd
      rw [abs_of_neg hy]
      nlinarith
    · simp [hy]
    · obtain ⟨b, hb, hd⟩ := h.low i hy
      have := (hv.2 i).1 b hb
      have := abs_le.1 hd
      rw [abs_of_pos hy]
      nlinarith
  have h4 := obj_sub (P := P) (x := x) hH v
  have h5 := hpsd fun j => v j - x j
  linarith

/-- **With a positive semidefinite Hessian** the point is a minimizer of the nearby problem. -/
theorem backward_minimizer {L : κ → ℝ} {ell : ι → ℝ} (hH : ∀ j k, P.H j k = P.H k j)
    (hpsd : ∀ p : κ → ℝ, 0 ≤ ∑ j, ∑ k, p j * P.H j k * p k) (hL : ∀ j, 0 ≤ L j)
    (hell : ∀ i, 0 ≤ ell i) (h : P.Passed x y L ell) :
    ∃ dc dl du, (∀ j, |dc j| ≤ L j) ∧ (∀ i, |dl i| ≤ ell i) ∧ (∀ i, |du i| ≤ ell i) ∧
      (∀ i, P.lo i = P.up i → dl i = du i) ∧ (P.near dc dl du).Feasible x ∧
      ∀ v, (P.near dc dl du).Feasible v → (P.near dc dl du).obj x ≤ (P.near dc dl du).obj v := by
  obtain ⟨dc, dl, du, a, b, c, d, k⟩ := backward_error hL hell h
  refine ⟨dc, dl, du, a, b, c, d, k.feasible, fun v hv => ?_⟩
  have pass : (P.near dc dl du).Passed x y (fun _ => 0) (fun _ => 0) :=
    { box := k.feasible.1
      row := fun i => ⟨fun b hb => by simpa using (k.feasible.2 i).1 b hb,
        fun b hb => by simpa using (k.feasible.2 i).2 b hb⟩
      low := fun i hi => ⟨_, k.low i hi, by simp⟩
      high := fun i hi => ⟨_, k.high i hi, by simp⟩
      column := k.column }
  simpa using objective_bound (P := P.near dc dl du) hH hpsd pass hv

/-- `min K a + (K - 1) s - K f` with `a + s = 1`, `f` fixed at 1, `s` in `[0, 1]`, `a` free. -/
noncomputable def hidden (K : ℝ) : Data (Fin 1) (Fin 3) where
  H _ _ := 0
  c := ![K, K - 1, -K]
  A _ := ![1, 1, 0]
  lo _ := some 1
  up _ := some 1
  l := ![none, some 0, some 1]
  u := ![none, some 1, some 1]

/-- RULE-LEVEL. The rule measures a column against its own cost and no more. At `a = 1`, `s = 0`,
`f = 1` with the multiplier `K` and `ε = 10 t`, `K = 1 + 1/ε`, every column is within
`ε max 1 |g j|`, the rows hold exactly, and the objective is 0 where `a = 0`, `s = 1` gives -1. The
last term only keeps the values small. The driver cap excludes this reading when the cap
satisfies `cap_gives_caller`'s upper bound and the resulting tolerance is below the error. -/
theorem own_cost_hides {ε : ℝ} (h0 : 0 < ε) :
    (hidden (1 + 1 / ε)).Passed ![1, 0, 1] (fun _ => 1 + 1 / ε)
        (fun j => ε * max 1 |(hidden (1 + 1 / ε)).grad ![1, 0, 1] j|) (fun _ => 0) ∧
      (hidden (1 + 1 / ε)).Feasible ![0, 1, 1] ∧
      (hidden (1 + 1 / ε)).obj ![1, 0, 1] = 0 ∧ (hidden (1 + 1 / ε)).obj ![0, 1, 1] = -1 := by
  have hK : 0 < 1 / ε := by positivity
  have act : ∀ i, (hidden (1 + 1 / ε)).act ![1, 0, 1] i = 1 := fun i => by
    simp [Data.act, hidden, Fin.sum_univ_three]
  refine ⟨⟨?_, ?_, ?_, ?_, ?_⟩, ⟨?_, ?_⟩, ?_, ?_⟩
  · intro j; fin_cases j <;> simp [hidden]
  · intro i; rw [act]; simp [hidden]
  · intro i _; rw [act]; exact ⟨1, rfl, by simp⟩
  · intro i h; linarith
  · intro j
    fin_cases j
    · have : 0 ≤ ε * max 1 |(hidden (1 + 1 / ε)).grad ![1, 0, 1] 0| := by positivity
      constructor <;> left <;>
        simp only [Data.red, Data.grad, hidden, Fin.sum_univ_three, Fin.sum_univ_one] at this ⊢ <;>
        simp at this ⊢ <;> linarith
    · refine ⟨.inr rfl, .inl ?_⟩
      have h1 : 1 ≤ ε * max 1 |1 / ε| := by
        rw [abs_of_pos hK]
        calc (1 : ℝ) = ε * (1 / ε) := by field_simp
          _ ≤ _ := mul_le_mul_of_nonneg_left (le_max_right _ _) h0.le
      simp only [Data.red, Data.grad, hidden, Fin.sum_univ_three, Fin.sum_univ_one]
      simp at h1 ⊢
      linarith
    · exact ⟨.inr rfl, .inr rfl⟩
  · intro j; fin_cases j <;> simp [hidden]
  · intro i; simp [Data.act, hidden, Fin.sum_univ_three]
  · simp [Data.obj, hidden, Fin.sum_univ_three]
  · simp [Data.obj, hidden, Fin.sum_univ_three]

end EndPoint

/-! ### 2. The computed test -/

/-- `r` is what is left of a reduced gradient after the multiplier of its bound, a function that
moves by no more than its argument. `wd`, `gd` are the computed reduced gradient and gradient entry
with the errors `F` and `e`. The test adds `F` to what is left and forms its unit with `|gd| - e`. A
column that passes is within `10 t max 1 |g|`, and within `10 cap`, for the exact numbers. -/
theorem end_test_exact {r : ℝ → ℝ} (hr : ∀ a b, |r a - r b| ≤ |a - b|) {w wd F t g gd e m cap : ℝ}
    (ht : 0 ≤ t) (hF : |wd - w| ≤ F) (hg : |gd - g| ≤ e)
    (hm : m ≤ min (t * max 1 (|gd| - e)) cap) (hp : r wd + F ≤ 10 * m) :
    r w ≤ 10 * (t * max 1 |g|) ∧ r w ≤ 10 * cap := by
  have h1 : r w ≤ r wd + F := by
    have h2 := (hr w wd).trans ((abs_sub_comm w wd).le.trans hF)
    linarith [(abs_le.1 h2).2]
  have h3 : |gd| - e ≤ |g| := by linarith [abs_sub_abs_le_abs_sub gd g]
  have h4 : t * max 1 (|gd| - e) ≤ t * max 1 |g| :=
    mul_le_mul_of_nonneg_left (max_le_max le_rfl h3) ht
  have h5 := le_min_iff.1 hm
  exact ⟨by linarith, by linarith⟩

/-- What is left at a free label, at a lower side and at an upper side moves so. -/
theorem left_over_lipschitz (a b : ℝ) : abs (|a| - |b|) ≤ |a - b| ∧
    |max 0 (-a) - max 0 (-b)| ≤ |a - b| ∧ |max 0 a - max 0 b| ≤ |a - b| := by
  refine ⟨abs_abs_sub_abs_le_abs_sub a b, ?_, ?_⟩
  · have := abs_max_sub_max_le_abs (-a) (-b) 0
    rw [max_comm (-a), max_comm (-b), neg_sub_neg, abs_sub_comm b a] at this
    exact this
  · have := abs_max_sub_max_le_abs a b 0
    rwa [max_comm a, max_comm b] at this

/-- **The cap.** The driver asks for `|w| ≤ t` in its scaled units and `|w| / (obj * col) ≤ t` in
the user's. A column within ten times the cap has both when `hcap` holds. The smallest-normal
floor in `price_cap` can make `hcap` fail. -/
theorem cap_gives_caller {t obj col w cap : ℝ} (ht : 0 ≤ t) (ho : 0 < obj) (hc : 0 < col)
    (hcap : cap ≤ t * min 1 (obj * col) / 10) (hw : |w| ≤ 10 * cap) :
    |w| ≤ t ∧ |w| / (obj * col) ≤ t := by
  have h1 : |w| ≤ t * min 1 (obj * col) := by linarith
  constructor
  · exact h1.trans (by simpa using mul_le_mul_of_nonneg_left (min_le_left 1 (obj * col)) ht)
  · rw [div_le_iff₀ (mul_pos ho hc)]
    exact h1.trans (mul_le_mul_of_nonneg_left (min_le_right _ _) ht)

/-! ### 3. The limits of the loop -/

/-- What the end measures with is smaller by at most `t e`. -/
theorem unit_loss {t g e : ℝ} (ht : 0 ≤ t) (he : 0 ≤ e) :
    t * max 1 |g| - t * e ≤ t * max 1 (|g| - e) := by
  have h : max 1 |g| ≤ max 1 (|g| - e) + e :=
    max_le (by linarith [le_max_left 1 (|g| - e)]) (by linarith [le_max_right 1 (|g| - e)])
  nlinarith [mul_le_mul_of_nonneg_left h ht]

/-- The same with a cap on both. -/
theorem unit_loss_capped {t g e cap : ℝ} (ht : 0 ≤ t) (he : 0 ≤ e) :
    min (t * max 1 |g|) cap - t * e ≤ min (t * max 1 (|g| - e)) cap := by
  have h := unit_loss (g := g) ht he
  have h0 := mul_nonneg ht he
  exact le_min (by linarith [min_le_left (t * max 1 |g|) cap])
    (by linarith [min_le_right (t * max 1 |g|) cap])

/-- No row dropped: a column within `m` passes with its rounding added if `F ≤ 8 m` and
`t ≤ 1/80`. This is the remark at the end of `Solve::release`. -/
theorem takes_column {t e F m m' d : ℝ} (ht : t ≤ 1 / 80) (he : 0 ≤ e) (heF : e ≤ F)
    (hm : m - t * e ≤ m') (hF : F ≤ 8 * m) (hd : |d| ≤ m) : |d| + F ≤ 10 * m' := by
  have := mul_le_mul_of_nonneg_right ht he
  linarith

/-- With rows dropped, together within `m` (`S`): `F (1 + 10 t) ≤ 8 m` is enough for the exact
number `w`. -/
theorem takes_with_dropped {t e F m m' d S w : ℝ} (ht : 0 ≤ t) (heF : e ≤ F)
    (hm : m - t * e ≤ m') (hF : F * (1 + 10 * t) ≤ 8 * m) (hd : |d| ≤ m) (hS : S ≤ m)
    (hw : |w| ≤ |d| + F + S) : |w| ≤ 10 * m' := by
  have := mul_le_mul_of_nonneg_left heF ht
  linarith

/-- A label of the factor, to which the Newton steps work, `|d| ≤ m + F` (`newton_limit`):
`F (1 + 5 t) ≤ 4 m` is enough. -/
theorem takes_superbasic {t e F m m' d S w : ℝ} (ht : 0 ≤ t) (heF : e ≤ F)
    (hm : m - t * e ≤ m') (hF : F * (1 + 5 * t) ≤ 4 * m) (hd : |d| ≤ m + F) (hS : S ≤ m)
    (hw : |w| ≤ |d| + F + S) : |w| ≤ 10 * m' := by
  have := mul_le_mul_of_nonneg_left heF ht
  linarith

/-- RULE-LEVEL, in the exact arithmetic model: for `0 < t ≤ 1/80`, with dropped rows the
condition `F ≤ 8 m` alone can leave a label that the end refuses. -/
theorem eight_is_not_enough {t : ℝ} (ht : 0 < t) (ht' : t ≤ 1 / 80) :
    ∃ g e F d S w : ℝ, 0 ≤ e ∧ e ≤ F ∧ F ≤ 8 * (t * max 1 |g|) ∧ |d| ≤ t * max 1 |g| ∧
      0 ≤ S ∧ S ≤ t * max 1 |g| ∧ |w| ≤ |d| + F + S ∧ 10 * (t * max 1 (|g| - e)) < |w| := by
  have h2 : max (1 : ℝ) |2| = 2 := by norm_num
  have h3 : max (1 : ℝ) (|2| - 16 * t) = 2 - 16 * t := by
    rw [abs_of_pos (by norm_num : (0 : ℝ) < 2)]
    exact max_eq_right (by linarith)
  refine ⟨2, 16 * t, 16 * t, 2 * t, 2 * t, 20 * t, ?_⟩
  rw [h2, h3, abs_of_pos (by linarith : 0 < 2 * t), abs_of_pos (by linarith : 0 < 20 * t)]
  refine ⟨by linarith, le_refl _, by linarith, by linarith, by linarith, by linarith,
    by linarith, by nlinarith⟩

/-- If what the dropped rows had in a column is together beyond the limit, one of the `p` rows has
more than the `p`-th part of it. -/
theorem some_row {ι : Type*} (s : Finset ι) (part : ι → ℝ) {m : ℝ} (h0 : 0 ≤ m)
    (h : m < ∑ i ∈ s, part i) : ∃ i ∈ s, m / s.card < part i := by
  by_contra hno
  push Not at hno
  have h1 := sum_le_card_nsmul s part _ hno
  rw [nsmul_eq_mul] at h1
  rcases Nat.eq_zero_or_pos s.card with h2 | h2
  · rw [h2] at h1; simp at h1; linarith
  · have h3 : (0 : ℝ) < s.card := by exact_mod_cast h2
    rw [mul_div_cancel₀ _ h3.ne'] at h1
    linarith

/-- Dropping `d i` of the row multipliers moves column `j` by at most `∑ |a_ij| |d i|`. -/
theorem dropped_rows {ι κ : Type*} [Fintype ι] [Fintype κ] (P : Data ι κ) (x : κ → ℝ)
    (y d : ι → ℝ) (j : κ) :
    |P.red x (y - d) j - P.red x y j| ≤ ∑ i, |P.A i j| * |d i| := by
  have h : P.red x (y - d) j - P.red x y j = ∑ i, d i * P.A i j := by
    simp only [Data.red, Pi.sub_apply, sub_mul, sum_sub_distrib]; ring
  rw [h]
  refine (abs_sum_le_sum_abs _ _).trans (sum_le_sum fun i _ => ?_)
  rw [abs_mul, mul_comm]

end QpKernelProofs.DualLimits
