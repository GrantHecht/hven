import QpKernelProofs.RestoCertificate

/-!
# A rule for the radii of the l1 violation certificate

`RestoCertificate` bounds the linearised l1 violation from below within given radii, with
multipliers for the rows and for the bounds. This file is about one candidate RULE that needs row
multipliers only and chooses the radii itself. Exact real arithmetic; rows `c_E = 0`, `c_I ≤ 0` as
the solver scales them; `x` inside the box; `θ` is the violation at `x`.

For row multipliers `y` (`|y_i| ≤ 1` for equality rows, `0 ≤ y_i ≤ 1` for inequality rows):

* `t = Jᵀy` (`slope`), and `κ_j = Σ_i |y_i| B_ij` (`kappa`), where `B_ij` bounds `|J_ij|` (the
  rule takes the largest absolute entry over three points);
* `D_j = max X (θ / κ_j)` (`radius`), with a reference size `X`;
* `room_j = x_j − l_j` if `t_j > 0` and `u_j − x_j` if `t_j < 0`: the distance to the bound that a
  step which lowers `t_j d_j` meets; `none` if that side is infinite;
* `L = yᵀc − Σ_j |t_j| min(D_j, room_j)` (`lowerC`).

The rule accepts (`Verdict`) if `x` lies in the box, `θ > 0`, and `θ − L ≤ ε θ` for at least one
multiplier of a `ladder`: the given one, clamped; and, for each threshold `τ` in a list `ts`, the
same with `0` for all entries of size at most `τ`, in rows of both kinds. The list is a parameter.
The present choice is `10⁻⁸, 10⁻⁶, 10⁻⁴, 10⁻²`; no statement uses these numbers.

## Results

* `linViol_ge_lowerC`: `L` bounds the linearised violation from below after every step that ends in
  the box and satisfies `|d_j| ≤ D_j` where `t_j ≠ 0`. `lower_le_lowerC`: no bound multipliers give
  a better bound with the same `y` and the same radii.
* `ladder_valid`, `Verdict.passes`: every multiplier of the ladder is valid, for every list `ts`,
  so one that passes the test is enough. No theorem about acceptance depends on the ladder: each
  is about one accepted multiplier (`Accepts`), or assumes that some valid multiplier passes
  (`Passes`); which entries were set to `0` does not matter (`passes_of_zeroed`).
* `abs_slope_le_kappa`, `slope_eq_zero_of_kappa_eq_zero`: `κ_j = 0` gives `t_j = 0`. Such a column
  has no term in `L`, so the value of `D_j` does not matter there (`+∞` in the rule, `X` in Lean).
* `Accepts.linViol_ge_dilated`, `Accepts.weighted_ge`, `Accepts.not_feasible`: what a multiplier
  that passed certifies within `t ≥ 1` times its own radii; the last two for affine equality rows
  and convex inequality rows. `Passes.linViol_ge`: the linearised violation within the radius `X`,
  whichever multiplier passed.
* `Accepts.column`: acceptance gives `|t_j| ≤ ε κ_j`, or `|t_j| room_j ≤ ε θ`, in every column.
* `Passes.backward_error`: for the same row values and some Jacobian within `ε B`, no step in the
  box, whatever its length, brings the linearised violation below `(1 − ε) θ`.
* `Accepts.linViol_pos_of_jac`: for EVERY Jacobian within `δ B`, `δ < (1 − ε) θ / Σ_j κ_j D_j`, no
  step in the box and within the radii solves the linearised rows.
* `Accepts.of_rounded`: a pass of the test with outward rounded numbers implies `Accepts`. What the
  numbers have to satisfy is listed in `RoundedTest.Bounds`, and step by step for the code in
  `RoundedTest.Sound`; infinite radii are included. `RoundedTest.Sound.linViol_ge` is the claim for
  the radii as they are stored.

## What is not proved, and what is false

* **An accepted point can have a feasible point far away**, in the convex case too:
  `parallel_rows_accepted`, `other_point_accepted`. `Passes.backward_error` speaks about a nearby
  Jacobian, not about the given one. For affine equality rows and convex inequality rows and
  `0 < ε < 1`, `Accepts.not_feasible` leaves only feasible points of the box that lie, in some
  column with `t_j ≠ 0`, at least `D_j / ε` away, with `t` and `D` of a multiplier that passed.
* **Nothing is said about the slope along a row whose violation is small** (`slopeRows_accepted`).
* **Nothing is said about the nonlinear problem outside the convex case.** There a feasible point
  may lie within the radii: `cap_row_accepted`, the row `1 − z² = 0` at `z = 0`.
* **`x` in the box is a hypothesis.** The solver has to refuse otherwise; `Verdict` contains it.
* **No theorem justifies `ε`, `X`, the thresholds of the ladder, or the points at which `B` is
  taken.** The examples show what the radii `θ / κ_j`, the ladder and the entries at other points
  are for, not that they are sufficient.
* **Not modelled**: a separate falsification test, outside this module; what the solver does after
  a refusal; entries that are not finite; how rounded numbers with the properties in
  `RoundedTest.Sound` are computed; errors in the evaluation of the rows and the Jacobian.
-/

namespace QpKernelProofs.RestoRadius

open Matrix Finset RestoCertificate

variable {ι κE κI : Type*}

/-! ### The rule -/

/-- Multipliers of the rows, divided by the penalty weight of the violation. -/
@[ext]
structure RowMult (κE κI : Type*) where
  yE : κE → ℝ
  yI : κI → ℝ

/-- What the certificate requires of the row multipliers. -/
structure RowMult.Valid (y : RowMult κE κI) : Prop where
  yE_abs : ∀ i, |y.yE i| ≤ 1
  yI_nonneg : ∀ i, 0 ≤ y.yI i
  yI_le_one : ∀ i, y.yI i ≤ 1

section Defs

variable [Fintype κE] [Fintype κI]

/-- `t = Jᵀy`. -/
def slope (P : Rows ι κE κI) (y : RowMult κE κI) : ι → ℝ := y.yE ᵥ* P.JE + y.yI ᵥ* P.JI

/-- `yᵀc`. -/
def value (P : Rows ι κE κI) (y : RowMult κE κI) : ℝ := y.yE ⬝ᵥ P.cE + y.yI ⬝ᵥ P.cI

/-- `κ_j = Σ_i |y_i| B_ij`. -/
def kappa (BE : Matrix κE ι ℝ) (BI : Matrix κI ι ℝ) (y : RowMult κE κI) (j : ι) : ℝ :=
  ∑ i, |y.yE i| * BE i j + ∑ i, |y.yI i| * BI i j

/-- `D_j = max X (θ / κ_j)`. For `κ_j = 0` Lean's value is `max X 0`, not `+∞`. If `B` bounds the
absolute entries of the Jacobian at `x`, then `t_j = 0` (`slope_eq_zero_of_kappa_eq_zero`) and the
value is not used. Without that bound `Verdict` is not the rule. -/
noncomputable def radius (P : Rows ι κE κI) (X : ℝ) (BE : Matrix κE ι ℝ) (BI : Matrix κI ι ℝ)
    (y : RowMult κE κI) (j : ι) : ℝ :=
  max X (P.theta / kappa BE BI y j)

/-- The distance to the bound that a step against the sign of `t` meets; `none` = infinite. -/
noncomputable def room (P : Rows ι κE κI) (t : ℝ) (j : ι) : Option ℝ :=
  if 0 < t then (P.lo j).map fun a => P.x j - a else (P.hi j).map fun b => b - P.x j

/-- `min(D_j, room_j)`. -/
noncomputable def travel (P : Rows ι κE κI) (y : RowMult κE κI) (D : ι → ℝ) (j : ι) : ℝ :=
  (room P (slope P y j) j).elim (D j) (min (D j))

/-- **The closed form** `L = yᵀc − Σ_j |t_j| min(D_j, room_j)`. A column with `t_j = 0` has no
term. -/
noncomputable def lowerC [Fintype ι] (P : Rows ι κE κI) (y : RowMult κE κI) (D : ι → ℝ) : ℝ :=
  value P y - ∑ j, |slope P y j| * travel P y D j

/-- One multiplier passes the test: `θ > 0` and `θ − L ≤ ε θ` with the radii of the rule. -/
def Accepts [Fintype ι] (P : Rows ι κE κI) (X : ℝ) (BE : Matrix κE ι ℝ) (BI : Matrix κI ι ℝ)
    (ε : ℝ) (y : RowMult κE κI) : Prop :=
  0 < P.theta ∧ P.theta - lowerC P y (radius P X BE BI y) ≤ ε * P.theta

end Defs

/-- The given multipliers, clamped to their limits. -/
def clamp (y : RowMult κE κI) : RowMult κE κI :=
  { yE := fun i => max (-1) (min 1 (y.yE i)), yI := fun i => max 0 (min 1 (y.yI i)) }

/-- `0` for every entry of size at most `τ`. -/
noncomputable def dropSmall (τ : ℝ) (y : RowMult κE κI) : RowMult κE κI :=
  { yE := fun i => if |y.yE i| ≤ τ then 0 else y.yE i
    yI := fun i => if |y.yI i| ≤ τ then 0 else y.yI i }

/-- The multipliers that the rule tries, for the thresholds `ts`. The present choice of `ts` is
`10⁻⁸, 10⁻⁶, 10⁻⁴, 10⁻²`. -/
noncomputable def ladder (ts : List ℝ) (y : RowMult κE κI) : List (RowMult κE κI) :=
  y :: ts.map fun τ => dropSmall τ y

/-- **The verdict of the rule** for given multipliers `y₀`: `x` lies in the box and one multiplier
of the ladder passes the test. -/
def Verdict [Fintype ι] [Fintype κE] [Fintype κI] (ts : List ℝ) (P : Rows ι κE κI) (X : ℝ)
    (BE : Matrix κE ι ℝ) (BI : Matrix κI ι ℝ) (ε : ℝ) (y₀ : RowMult κE κI) : Prop :=
  P.InBox P.x ∧ ∃ y ∈ ladder ts (clamp y₀), Accepts P X BE BI ε y

/-- **The general form of the verdict**: `x` lies in the box and SOME valid multipliers pass the
test. It does not say how they were found, so it also holds for a ladder with other thresholds or
with other rows set to `0` (`passes_of_zeroed`). The `Accepts` theorems below apply to the
multipliers that passed. -/
def Passes [Fintype ι] [Fintype κE] [Fintype κI] (P : Rows ι κE κI) (X : ℝ) (BE : Matrix κE ι ℝ)
    (BI : Matrix κI ι ℝ) (ε : ℝ) : Prop :=
  P.InBox P.x ∧ ∃ y : RowMult κE κI, y.Valid ∧ Accepts P X BE BI ε y

/-! ### The ladder -/

section Ladder

variable {y y' : RowMult κE κI}

/-- Clamped multipliers are valid. -/
theorem clamp_valid (y : RowMult κE κI) : (clamp y).Valid :=
  ⟨fun _ => abs_le.2 ⟨le_max_left _ _, max_le (by norm_num) (min_le_left _ _)⟩,
    fun _ => le_max_left _ _, fun _ => max_le zero_le_one (min_le_left _ _)⟩

/-- Clamping leaves valid multipliers unchanged. -/
theorem clamp_eq_self (hy : y.Valid) : clamp y = y := by
  ext i
  · have h := abs_le.1 (hy.yE_abs i)
    simp only [clamp]
    rw [min_eq_right h.2, max_eq_right h.1]
  · simp only [clamp]
    rw [min_eq_right (hy.yI_le_one i), max_eq_right (hy.yI_nonneg i)]

/-- **Setting any entries of valid multipliers to `0` leaves them valid.** -/
theorem RowMult.Valid.of_zero_or_eq (hy : y.Valid) (hE : ∀ i, y'.yE i = 0 ∨ y'.yE i = y.yE i)
    (hI : ∀ i, y'.yI i = 0 ∨ y'.yI i = y.yI i) : y'.Valid := by
  refine ⟨fun i => ?_, fun i => ?_, fun i => ?_⟩
  · rcases hE i with h | h <;> rw [h]
    · simp
    · exact hy.yE_abs i
  · rcases hI i with h | h <;> rw [h]
    exact hy.yI_nonneg i
  · rcases hI i with h | h <;> rw [h]
    · exact zero_le_one
    · exact hy.yI_le_one i

theorem dropSmall_valid (hy : y.Valid) (τ : ℝ) : (dropSmall τ y).Valid :=
  hy.of_zero_or_eq (fun _ => ite_eq_or_eq _ _ _) fun _ => ite_eq_or_eq _ _ _

/-- Every multiplier of the ladder is valid, for every list of thresholds. -/
theorem ladder_valid (hy : y.Valid) (ts : List ℝ) : ∀ y' ∈ ladder ts y, y'.Valid := by
  intro y' h
  rcases List.mem_cons.1 h with rfl | h
  · exact hy
  obtain ⟨τ, _, rfl⟩ := List.mem_map.1 h
  exact dropSmall_valid hy τ

/-- A threshold below the size of every nonzero entry changes nothing. -/
theorem dropSmall_eq_self {τ : ℝ} (hE : ∀ i, y.yE i = 0 ∨ τ < |y.yE i|)
    (hI : ∀ i, y.yI i = 0 ∨ τ < |y.yI i|) : dropSmall τ y = y := by
  ext i
  · simp only [dropSmall]
    split_ifs with h
    · exact ((hE i).resolve_right (not_lt.2 h)).symm
    · rfl
  · simp only [dropSmall]
    split_ifs with h
    · exact ((hI i).resolve_right (not_lt.2 h)).symm
    · rfl

/-- A threshold of at least `1` sets every entry of valid multipliers to `0`. -/
theorem dropSmall_eq_zero {τ : ℝ} (hy : y.Valid) (hτ : 1 ≤ τ) : dropSmall τ y = ⟨0, 0⟩ := by
  ext i
  · exact ite_eq_left ((hy.yE_abs i).trans hτ)
  · exact ite_eq_left ((abs_of_nonneg (hy.yI_nonneg i)).le.trans ((hy.yI_le_one i).trans hτ))

end Ladder

/-! ### The closed form -/

section ClosedForm

variable [Fintype ι] [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {y : RowMult κE κI} {D d : ι → ℝ}

omit [Fintype ι] in
/-- Valid multipliers bound the violation of any row values: `yᵀv ≤ viol v`. -/
theorem dot_le_viol (hy : y.Valid) (vE : κE → ℝ) (vI : κI → ℝ) :
    y.yE ⬝ᵥ vE + y.yI ⬝ᵥ vI ≤ viol vE vI := by
  refine add_le_add (Finset.sum_le_sum fun i _ => ?_) (Finset.sum_le_sum fun i _ => ?_)
  · refine (le_abs_self _).trans ?_
    rw [abs_mul]
    exact mul_le_of_le_one_left (abs_nonneg _) (hy.yE_abs i)
  · exact (mul_le_mul_of_nonneg_left (le_max_left _ _) (hy.yI_nonneg i)).trans
      (mul_le_of_le_one_left (le_max_right _ _) (hy.yI_le_one i))

omit [Fintype ι] in
/-- `yᵀc ≤ θ` for valid multipliers. `x` need not lie in the box. -/
theorem value_le_theta (hy : y.Valid) : value P y ≤ P.theta := dot_le_viol hy _ _

/-- `yᵀc + tᵀd` bounds the linearised violation after any step. -/
theorem value_add_slope_le (hy : y.Valid) (d : ι → ℝ) :
    value P y + slope P y ⬝ᵥ d ≤ P.linViol d := by
  refine le_trans (le_of_eq ?_) (dot_le_viol hy _ _)
  simp only [value, slope, dotProduct_add, add_dotProduct, dotProduct_mulVec]
  ring

omit [Fintype ι] in
/-- One column: an admissible step lowers `t_j d_j` by at most `|t_j| min(D_j, room_j)`. -/
theorem neg_travel_le (hd : P.InBox (P.x + d)) (j : ι) (hD : slope P y j ≠ 0 → |d j| ≤ D j) :
    -(|slope P y j| * travel P y D j) ≤ slope P y j * d j := by
  rcases lt_trichotomy (slope P y j) 0 with ht | ht | ht
  · have hb := abs_le.1 (hD ht.ne)
    have h : d j ≤ travel P y D j := by
      rw [travel, room, ite_eq_right (not_lt.2 ht.le)]
      cases hs : P.hi j with
      | none => exact hb.2
      | some b =>
        have h1 := (hd j).2 b hs
        simp only [Pi.add_apply] at h1
        exact le_min hb.2 (by linarith)
    rw [abs_of_neg ht]
    nlinarith
  · simp [ht]
  · have hb := abs_le.1 (hD ht.ne')
    have h : -travel P y D j ≤ d j := by
      rw [travel, room, ite_eq_left ht]
      cases hs : P.lo j with
      | none => exact hb.1
      | some a =>
        have h1 := (hd j).1 a hs
        simp only [Pi.add_apply] at h1
        have h2 : -d j ≤ min (D j) (P.x j - a) := le_min (by linarith) (by linarith)
        simp only [Option.map_some, Option.elim_some]
        linarith
    rw [abs_of_pos ht]
    nlinarith

/-- **The closed form bounds the linearised violation** after every step that ends in the box and
satisfies `|d_j| ≤ D_j` where `t_j ≠ 0`. `x` need not lie in the box here. -/
theorem linViol_ge_lowerC (hy : y.Valid) (hd : P.InBox (P.x + d))
    (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ D j) : lowerC P y D ≤ P.linViol d := by
  refine le_trans ?_ (value_add_slope_le hy d)
  have h := Finset.sum_le_sum fun j (_ : j ∈ Finset.univ) => neg_travel_le (D := D) hd j (hD j)
  rw [Finset.sum_neg_distrib] at h
  rw [lowerC, dotProduct]
  linarith

omit [Fintype ι] in
/-- `min(D_j, room_j) ≥ 0` for `x` in the box and `D_j ≥ 0`. -/
theorem travel_nonneg (hx : P.InBox P.x) {j : ι} (hD : 0 ≤ D j) : 0 ≤ travel P y D j := by
  rw [travel, room]
  split_ifs
  · cases hs : P.lo j with
    | none => exact hD
    | some a => exact le_min hD (sub_nonneg.2 ((hx j).1 a hs))
  · cases hs : P.hi j with
    | none => exact hD
    | some b => exact le_min hD (sub_nonneg.2 ((hx j).2 b hs))

/-- **The closed form is attained**: some admissible step has `yᵀc + tᵀd = L`. So `L` is the best
bound that `y` gives within these radii. -/
theorem lowerC_attained (P : Rows ι κE κI) (y : RowMult κE κI) (hx : P.InBox P.x)
    (hD : ∀ j, 0 ≤ D j) :
    ∃ d, P.InBox (P.x + d) ∧ (∀ j, |d j| ≤ D j) ∧ value P y + slope P y ⬝ᵥ d = lowerC P y D := by
  classical
  have key : ∀ j, ∃ s : ℝ, (InLo (P.lo j) (P.x j + s) ∧ InHi (P.hi j) (P.x j + s)) ∧ |s| ≤ D j ∧
      slope P y j * s = -(|slope P y j| * travel P y D j) := fun j => by
    have h0 := travel_nonneg (y := y) hx (hD j)
    rcases lt_trichotomy (slope P y j) 0 with ht | ht | ht
    · refine ⟨travel P y D j, ⟨fun a ha => ?_, fun b hb => ?_⟩, ?_, ?_⟩
      · have := (hx j).1 a ha; linarith
      · rw [travel, room, ite_eq_right (not_lt.2 ht.le), hb]
        have := min_le_right (D j) (b - P.x j)
        simp only [Option.map_some, Option.elim_some]
        linarith
      · rw [abs_of_nonneg h0, travel]
        cases room P (slope P y j) j with
        | none => exact le_rfl
        | some r => exact min_le_left _ _
      · rw [abs_of_neg ht]; ring
    · exact ⟨0, by simpa using hx j, by simpa using hD j, by simp [ht]⟩
    · refine ⟨-travel P y D j, ⟨fun a ha => ?_, fun b hb => ?_⟩, ?_, ?_⟩
      · rw [travel, room, ite_eq_left ht, ha]
        have := min_le_right (D j) (P.x j - a)
        simp only [Option.map_some, Option.elim_some]
        linarith
      · have := (hx j).2 b hb; linarith
      · rw [abs_neg, abs_of_nonneg h0, travel]
        cases room P (slope P y j) j with
        | none => exact le_rfl
        | some r => exact min_le_left _ _
      · rw [abs_of_pos ht]; ring
  choose d h1 h2 h3 using key
  refine ⟨d, h1, h2, ?_⟩
  rw [lowerC, dotProduct, Finset.sum_congr rfl fun j _ => h3 j, Finset.sum_neg_distrib]
  ring

/-- **Bound multipliers never help.** For `x` in the box and radii `D ≥ 0`, the bound of
`RestoCertificate` with ANY valid bound multipliers is at most the closed form with the same row
multipliers and radii. For `x` outside the box this can fail (`outside_countermodel`). -/
theorem lower_le_lowerC {M : Mult ι κE κI} (hM : M.Valid P) (hx : P.InBox P.x)
    (hD : ∀ j, 0 ≤ D j) : P.lower M D ≤ lowerC P ⟨M.yE, M.yI⟩ D := by
  obtain ⟨d, hd, hdD, h⟩ := lowerC_attained P ⟨M.yE, M.yI⟩ hx hD
  rw [← h, Rows.lower, Rows.base, value, dotProduct, dotProduct, dotProduct]
  have hcol : -(∑ j, D j * |P.resid M j|) - ∑ j, (P.lo j).elim 0 (fun a => M.zl j * (P.x j - a))
      - ∑ j, (P.hi j).elim 0 (fun b => M.zu j * (b - P.x j))
      ≤ ∑ j, slope P ⟨M.yE, M.yI⟩ j * d j := by
    simp only [← Finset.sum_neg_distrib, ← Finset.sum_sub_distrib]
    refine Finset.sum_le_sum fun j _ => ?_
    have hr : slope P ⟨M.yE, M.yI⟩ j * d j
        = P.resid M j * d j + M.zl j * d j - M.zu j * d j := by
      simp only [slope, Rows.resid, Pi.add_apply, Pi.sub_apply]; ring
    have habs : -(D j * |P.resid M j|) ≤ P.resid M j * d j := by
      have h1 := neg_abs_le (P.resid M j * d j)
      rw [abs_mul] at h1
      have h2 := mul_le_mul_of_nonneg_left (hdD j) (abs_nonneg (P.resid M j))
      linarith
    have hl : -(P.lo j).elim 0 (fun a => M.zl j * (P.x j - a)) ≤ M.zl j * d j := by
      cases hs : P.lo j with
      | none => simp [hM.zl_none j hs]
      | some a =>
        have h1 : a ≤ P.x j + d j := (hd j).1 a hs
        have h2 := mul_nonneg (hM.zl_nonneg j) (by linarith : 0 ≤ P.x j + d j - a)
        simp only [Option.elim_some]; linarith
    have hu : -(P.hi j).elim 0 (fun b => M.zu j * (b - P.x j)) ≤ -(M.zu j * d j) := by
      cases hs : P.hi j with
      | none => simp [hM.zu_none j hs]
      | some b =>
        have h1 : P.x j + d j ≤ b := (hd j).2 b hs
        have h2 := mul_nonneg (hM.zu_nonneg j) (by linarith : 0 ≤ b - (P.x j + d j))
        simp only [Option.elim_some]; linarith
    rw [hr]; linarith
  linarith

/-- `t` times larger radii, `t ≥ 1`, cost at most `t` times as much. -/
theorem lowerC_dilated (hx : P.InBox P.x) (hD : ∀ j, 0 ≤ D j) {t : ℝ} (ht : 1 ≤ t) :
    value P y - t * (value P y - lowerC P y D) ≤ lowerC P y fun j => t * D j := by
  have h : ∑ j, |slope P y j| * travel P y (fun j => t * D j) j
      ≤ t * ∑ j, |slope P y j| * travel P y D j := by
    rw [Finset.mul_sum]
    refine Finset.sum_le_sum fun j _ => ?_
    have h1 : travel P y (fun j => t * D j) j ≤ t * travel P y D j := by
      have h0 := travel_nonneg (y := y) hx (hD j)
      rw [travel] at h0
      simp only [travel]
      cases hr : room P (slope P y j) j with
      | none => exact le_rfl
      | some r =>
        rw [hr, Option.elim_some] at h0
        simp only [Option.elim_some]
        rw [mul_min_of_nonneg _ _ (by linarith)]
        exact min_le_min_left _ (le_mul_of_one_le_left ((le_min_iff.1 h0).2) ht)
    calc _ ≤ |slope P y j| * (t * travel P y D j) :=
          mul_le_mul_of_nonneg_left h1 (abs_nonneg _)
      _ = _ := by ring
  simp only [lowerC]
  linarith

end ClosedForm

/-! ### The radii of the rule -/

section Radii

variable [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {y : RowMult κE κI} {X : ℝ} {BE : Matrix κE ι ℝ} {BI : Matrix κI ι ℝ}

/-- `κ_j ≥ 0` for `B ≥ 0`. -/
theorem kappa_nonneg (hBE : ∀ i j, 0 ≤ BE i j) (hBI : ∀ i j, 0 ≤ BI i j) (j : ι) :
    0 ≤ kappa BE BI y j :=
  add_nonneg (Finset.sum_nonneg fun i _ => mul_nonneg (abs_nonneg _) (hBE i j))
    (Finset.sum_nonneg fun i _ => mul_nonneg (abs_nonneg _) (hBI i j))

/-- The radii of the rule are not negative, for every `X`. -/
theorem radius_nonneg (hBE : ∀ i j, 0 ≤ BE i j) (hBI : ∀ i j, 0 ≤ BI i j) (j : ι) :
    0 ≤ radius P X BE BI y j :=
  le_max_of_le_right (div_nonneg P.theta_nonneg (kappa_nonneg hBE hBI j))

/-- **`|t_j| ≤ κ_j`** if `B` bounds the absolute entries of the Jacobian at `x`. -/
theorem abs_slope_le_kappa (hBE : ∀ i j, |P.JE i j| ≤ BE i j) (hBI : ∀ i j, |P.JI i j| ≤ BI i j)
    (j : ι) : |slope P y j| ≤ kappa BE BI y j := by
  refine (abs_add_le _ _).trans (add_le_add ?_ ?_)
  · refine (Finset.abs_sum_le_sum_abs _ _).trans (Finset.sum_le_sum fun i _ => ?_)
    rw [abs_mul]
    exact mul_le_mul_of_nonneg_left (hBE i j) (abs_nonneg _)
  · refine (Finset.abs_sum_le_sum_abs _ _).trans (Finset.sum_le_sum fun i _ => ?_)
    rw [abs_mul]
    exact mul_le_mul_of_nonneg_left (hBI i j) (abs_nonneg _)

/-- **`κ_j = 0` gives `t_j = 0`.** An infinite `D_j` never meets a nonzero `t_j`. -/
theorem slope_eq_zero_of_kappa_eq_zero (hBE : ∀ i j, |P.JE i j| ≤ BE i j)
    (hBI : ∀ i j, |P.JI i j| ≤ BI i j) {j : ι} (h : kappa BE BI y j = 0) : slope P y j = 0 :=
  abs_nonpos_iff.1 (h ▸ abs_slope_le_kappa hBE hBI j)

end Radii

/-! ### What acceptance certifies -/

section Certify

variable [Fintype ι] [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {y y₀ : RowMult κE κI} {X ε : ℝ} {BE : Matrix κE ι ℝ}
  {BI : Matrix κI ι ℝ} {d : ι → ℝ}

/-- **The rule as stated is a case of the general form.** -/
theorem Verdict.passes {ts : List ℝ} (h : Verdict ts P X BE BI ε y₀) : Passes P X BE BI ε :=
  let ⟨y, hy, ha⟩ := h.2
  ⟨h.1, y, ladder_valid (clamp_valid y₀) ts y hy, ha⟩

/-- **Any subset of the entries may be set to `0`.** If `y` arises from the clamped multipliers in
this way, for whatever rows and by whatever criterion, and passes the test, the general form
holds. -/
theorem passes_of_zeroed (hx : P.InBox P.x)
    (hE : ∀ i, y.yE i = 0 ∨ y.yE i = (clamp y₀).yE i)
    (hI : ∀ i, y.yI i = 0 ∨ y.yI i = (clamp y₀).yI i) (ha : Accepts P X BE BI ε y) :
    Passes P X BE BI ε :=
  ⟨hx, y, (clamp_valid y₀).of_zero_or_eq hE hI, ha⟩

/-- **What one accepted multiplier certifies**, within its radii. -/
theorem Accepts.linViol_ge (h : Accepts P X BE BI ε y) (hy : y.Valid) (hd : P.InBox (P.x + d))
    (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ radius P X BE BI y j) :
    (1 - ε) * P.theta ≤ P.linViol d := by
  have h1 := linViol_ge_lowerC hy hd hD
  have h2 := h.2
  linarith

/-- The same within `t ≥ 1` times the radii, with `t ε` in place of `ε`. -/
theorem Accepts.linViol_ge_dilated (h : Accepts P X BE BI ε y) (hy : y.Valid)
    (hBE : ∀ i j, 0 ≤ BE i j) (hBI : ∀ i j, 0 ≤ BI i j) (hx : P.InBox P.x)
    (hd : P.InBox (P.x + d)) {t : ℝ} (ht : 1 ≤ t)
    (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ t * radius P X BE BI y j) :
    (1 - t * ε) * P.theta ≤ P.linViol d := by
  have h1 := linViol_ge_lowerC (D := fun j => t * radius P X BE BI y j) hy hd hD
  have h2 := lowerC_dilated (y := y) (D := radius P X BE BI y) hx (radius_nonneg hBE hBI) ht
  have h3 := value_le_theta (P := P) hy
  have h4 := mul_le_mul_of_nonneg_left h.2 (by linarith : 0 ≤ t)
  nlinarith

/-- **The conclusion with the radius `X`**, which does not depend on the multiplier that
passed. -/
theorem Passes.linViol_ge (h : Passes P X BE BI ε) (hd : P.InBox (P.x + d))
    (hX : ∀ j, |d j| ≤ X) : (1 - ε) * P.theta ≤ P.linViol d :=
  let ⟨_, hy, ha⟩ := h.2
  ha.linViol_ge hy hd fun j _ => (hX j).trans (le_max_left _ _)

/-- **What acceptance says about one column**, sharp form: `|t_j| min(D_j, room_j)` is at most
`ε θ − (θ − yᵀc)`. -/
theorem Accepts.mul_travel_le (h : Accepts P X BE BI ε y) (hBE : ∀ i j, 0 ≤ BE i j)
    (hBI : ∀ i j, 0 ≤ BI i j) (hx : P.InBox P.x) (j : ι) :
    |slope P y j| * travel P y (radius P X BE BI y) j ≤ ε * P.theta - (P.theta - value P y) := by
  have h1 := Finset.single_le_sum (f := fun j => |slope P y j| * travel P y (radius P X BE BI y) j)
    (fun i _ => mul_nonneg (abs_nonneg _) (travel_nonneg hx (radius_nonneg hBE hBI i)))
    (Finset.mem_univ j)
  have h2 := h.2
  simp only [lowerC] at h1 h2
  linarith

/-- **What acceptance says about one column.** Either `|t_j| ≤ ε κ_j`, or the bound is nearer than
the radius and `|t_j| room_j ≤ ε θ`. `B` has to bound the entries of the Jacobian at `x`. -/
theorem Accepts.column (h : Accepts P X BE BI ε y) (hy : y.Valid)
    (hBE : ∀ i j, |P.JE i j| ≤ BE i j) (hBI : ∀ i j, |P.JI i j| ≤ BI i j) (hx : P.InBox P.x)
    (j : ι) :
    |slope P y j| ≤ ε * kappa BE BI y j ∨
      ∃ r, room P (slope P y j) j = some r ∧ r < radius P X BE BI y j ∧
        |slope P y j| * r ≤ ε * P.theta := by
  have hE0 : ∀ i j, 0 ≤ BE i j := fun i j => (abs_nonneg _).trans (hBE i j)
  have hI0 : ∀ i j, 0 ≤ BI i j := fun i j => (abs_nonneg _).trans (hBI i j)
  have h1 := h.mul_travel_le hE0 hI0 hx j
  have h2 := value_le_theta (P := P) hy
  have hθ := h.1
  have hrad : |slope P y j| * radius P X BE BI y j ≤ ε * P.theta →
      |slope P y j| ≤ ε * kappa BE BI y j := fun h3 => by
    rcases (kappa_nonneg (y := y) hE0 hI0 j).eq_or_lt with h0 | hpos
    · rw [slope_eq_zero_of_kappa_eq_zero hBE hBI h0.symm, ← h0]; simp
    · have h4 := (mul_le_mul_of_nonneg_left (le_max_right X (P.theta / kappa BE BI y j))
        (abs_nonneg (slope P y j))).trans h3
      rw [← mul_div_assoc, div_le_iff₀ hpos] at h4
      exact le_of_mul_le_mul_right (by linarith) hθ
  rw [travel] at h1
  cases hs : room P (slope P y j) j with
  | none =>
    rw [hs] at h1
    exact Or.inl (hrad (by simp only [Option.elim_none] at h1; linarith))
  | some r =>
    rw [hs] at h1
    simp only [Option.elim_some] at h1
    rcases le_or_gt (radius P X BE BI y j) r with hr | hr
    · rw [min_eq_left hr] at h1
      exact Or.inl (hrad (by linarith))
    · rw [min_eq_right hr.le] at h1
      exact Or.inr ⟨r, rfl, hr, by linarith⟩

/-- **A slope as large as `κ_j > 0` is rejected** if the side is infinite and `ε < 1`. This is so
in a column with one nonzero term and `B = |J|`, however small the term is. -/
theorem not_accepts_of_kappa_le (hy : y.Valid) (hBE : ∀ i j, |P.JE i j| ≤ BE i j)
    (hBI : ∀ i j, |P.JI i j| ≤ BI i j) (hx : P.InBox P.x) (hε : ε < 1) {j : ι}
    (hroom : room P (slope P y j) j = none) (hpos : 0 < kappa BE BI y j)
    (hle : kappa BE BI y j ≤ |slope P y j|) : ¬ Accepts P X BE BI ε y := by
  intro h
  rcases h.column hy hBE hBI hx j with h1 | ⟨r, hr, _⟩
  · exact absurd (hle.trans h1) (not_le.2 (mul_lt_of_lt_one_left hpos hε))
  · rw [hroom] at hr
    cases hr

end Certify

/-! ### Affine equality rows and convex inequality rows -/

section Nonlinear

variable [Fintype ι] [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {X ε : ℝ} {BE : Matrix κE ι ℝ}
  {BI : Matrix κI ι ℝ} {sE : κE → ℝ} {sI : κI → ℝ} {gE : (ι → ℝ) → κE → ℝ}
  {gI : (ι → ℝ) → κI → ℝ}

/-- **What one accepted multiplier certifies about the nonlinear rows**, within `t ≥ 1` times ITS
radii: the weighted violation at `z` is at least `(1 − t ε)` times the one at `x`. For a point `z`
of the box, and for affine equality rows and convex inequality rows (`FirstOrder`). -/
theorem Accepts.weighted_ge {y : RowMult κE κI} (h : Accepts (P.scale sE sI) X BE BI ε y)
    (hy : y.Valid) (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i) (hBE : ∀ i j, 0 ≤ BE i j)
    (hBI : ∀ i j, 0 ≤ BI i j) (hx : P.InBox P.x) {t : ℝ} (ht : 1 ≤ t) {z : ι → ℝ}
    (hF : FirstOrder P gE gI z) (hz : P.InBox z)
    (hD : ∀ j, slope (P.scale sE sI) y j ≠ 0 →
      |z j - P.x j| ≤ t * radius (P.scale sE sI) X BE BI y j) :
    (1 - t * ε) * wviol sE sI P.cE P.cI ≤ wviol sE sI (gE z) (gI z) := by
  rw [← theta_scale hsE hsI]
  exact (h.linViol_ge_dilated hy hBE hBI hx (inBox_step hz) ht hD).trans
    (linViol_le_nonlinear hsE hsI hF)

/-- **No feasible point of the box within `t` times the radii of an accepted multiplier**, for
`t ≥ 1` with `t ε < 1`. For affine equality rows and convex inequality rows (`FirstOrder`).
Remarks, not theorems here: `x` in the box is needed for `t > 1`; `t ≥ 1` matters only for `ε ≥ 1`
(for `ε < 1` smaller `t` follow from `t = 1`); at `t ε = 1` a feasible point is possible; `B ≥ 0`
only keeps the radii from being negative. -/
theorem Accepts.not_feasible {y : RowMult κE κI} (h : Accepts (P.scale sE sI) X BE BI ε y)
    (hy : y.Valid) (hsE : ∀ i, 0 ≤ sE i) (hsI : ∀ i, 0 ≤ sI i) (hBE : ∀ i j, 0 ≤ BE i j)
    (hBI : ∀ i j, 0 ≤ BI i j) (hx : P.InBox P.x) {t : ℝ} (ht : 1 ≤ t) (htε : t * ε < 1)
    {z : ι → ℝ} (hF : FirstOrder P gE gI z) (hz : P.InBox z)
    (hD : ∀ j, slope (P.scale sE sI) y j ≠ 0 →
      |z j - P.x j| ≤ t * radius (P.scale sE sI) X BE BI y j) : ¬ RowsHold gE gI z := fun h0 => by
  have h1 := h.weighted_ge hy hsE hsI hBE hBI hx ht hF hz hD
  have hθ : 0 < wviol sE sI P.cE P.cI := by rw [← theta_scale hsE hsI]; exact h.1
  rw [wviol_eq_zero h0] at h1
  exact absurd h1 (not_le.2 (mul_pos (by linarith) hθ))

end Nonlinear

/-! ### Backward error -/

section Backward

variable [Fintype ι] [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {y : RowMult κE κI} {X ε : ℝ} {BE : Matrix κE ι ℝ}
  {BI : Matrix κI ι ℝ}

/-- The rows with another Jacobian; values, bounds and point are kept. -/
def withJac (P : Rows ι κE κI) (JE : Matrix κE ι ℝ) (JI : Matrix κI ι ℝ) : Rows ι κE κI :=
  { P with JE := JE, JI := JI }

/-- The Jacobian changed column by column: column `j` by the amount `s_j B_ij`, with the signs of
the multipliers. -/
noncomputable def shiftJac {κ₀ : Type*} (J B : Matrix κ₀ ι ℝ) (v : κ₀ → ℝ) (s : ι → ℝ) :
    Matrix κ₀ ι ℝ :=
  Matrix.of fun i j => J i j - s j * (SignType.sign (v i) : ℝ) * B i j

omit [Fintype ι] in
/-- The change is at most `ε B`. -/
theorem abs_shiftJac_sub_le {κ₀ : Type*} {J B : Matrix κ₀ ι ℝ} (hB : ∀ i j, 0 ≤ B i j)
    (v : κ₀ → ℝ) {s : ι → ℝ} (hs : ∀ j, |s j| ≤ ε) (i : κ₀) (j : ι) :
    |shiftJac J B v s i j - J i j| ≤ ε * B i j := by
  have h1 : |(SignType.sign (v i) : ℝ)| ≤ 1 := by
    rcases lt_trichotomy (v i) 0 with h | h | h <;> simp [h]
  have h : shiftJac J B v s i j - J i j = -(s j * (SignType.sign (v i) : ℝ) * B i j) := by
    simp [shiftJac]
  rw [h, abs_neg, abs_mul, abs_mul, abs_of_nonneg (hB i j)]
  refine mul_le_mul_of_nonneg_right ?_ (hB i j)
  exact (mul_le_of_le_one_right (abs_nonneg _) h1).trans (hs j)

omit [Fintype ι] in
/-- The part of the slope that one block of rows gives, after the change. -/
theorem sum_mul_shiftJac {κ₀ : Type*} [Fintype κ₀] (J B : Matrix κ₀ ι ℝ) (v : κ₀ → ℝ) (s : ι → ℝ)
    (j : ι) : ∑ i, v i * shiftJac J B v s i j = ∑ i, v i * J i j - s j * ∑ i, |v i| * B i j := by
  rw [Finset.mul_sum, ← Finset.sum_sub_distrib]
  refine Finset.sum_congr rfl fun i _ => ?_
  have h : shiftJac J B v s i j = J i j - s j * (SignType.sign (v i) : ℝ) * B i j := by
    simp [shiftJac]
  rw [h, ← self_mul_sign (v i)]
  ring

omit [Fintype ι] in
/-- The slope after the change: `t_j − s_j κ_j`. -/
theorem slope_shiftJac (P : Rows ι κE κI) (y : RowMult κE κI) (BE : Matrix κE ι ℝ)
    (BI : Matrix κI ι ℝ) (s : ι → ℝ) (j : ι) :
    slope (withJac P (shiftJac P.JE BE y.yE s) (shiftJac P.JI BI y.yI s)) y j
      = slope P y j - s j * kappa BE BI y j := by
  simp only [slope, withJac, kappa, Pi.add_apply, vecMul, dotProduct, sum_mul_shiftJac]
  ring

omit [Fintype ι] in
/-- A change of the Jacobian by at most `ε B` changes the slope by at most `ε Σ_i |y_i| B_ij`; one
block of rows. -/
theorem abs_sum_mul_sub_le {κ₀ : Type*} [Fintype κ₀] (v : κ₀ → ℝ) {J J' B : Matrix κ₀ ι ℝ} {j : ι}
    (hJ : ∀ i, |J' i j - J i j| ≤ ε * B i j) :
    |∑ i, v i * (J i j - J' i j)| ≤ ε * ∑ i, |v i| * B i j := by
  refine (Finset.abs_sum_le_sum_abs _ _).trans ?_
  rw [Finset.mul_sum]
  refine Finset.sum_le_sum fun i _ => ?_
  rw [abs_mul, abs_sub_comm]
  exact (mul_le_mul_of_nonneg_left (hJ i) (abs_nonneg _)).trans (le_of_eq (by ring))

omit [Fintype ι] in
/-- **Componentwise backward error of the slope** (after Oettli and Prager;
UNVERIFIED-AGAINST-SOURCE). For `B ≥ 0` and `ε ≥ 0`: `|t_j| ≤ ε κ_j` in every column exactly if
some Jacobian `J'` with `|J'_ij − J_ij| ≤ ε B_ij` has `J'ᵀy = 0`. -/
theorem slope_le_iff_exists_jac (hBE : ∀ i j, 0 ≤ BE i j) (hBI : ∀ i j, 0 ≤ BI i j) (hε : 0 ≤ ε) :
    (∀ j, |slope P y j| ≤ ε * kappa BE BI y j) ↔
      ∃ JE JI, (∀ i j, |JE i j - P.JE i j| ≤ ε * BE i j) ∧
        (∀ i j, |JI i j - P.JI i j| ≤ ε * BI i j) ∧ ∀ j, slope (withJac P JE JI) y j = 0 := by
  constructor
  · intro h
    have h0 : ∀ j, 0 ≤ kappa BE BI y j := kappa_nonneg hBE hBI
    have hs : ∀ j, |slope P y j / kappa BE BI y j| ≤ ε := fun j => by
      rw [abs_div, abs_of_nonneg (h0 j)]
      exact div_le_of_le_mul₀ (h0 j) hε (h j)
    refine ⟨_, _, abs_shiftJac_sub_le hBE y.yE hs, abs_shiftJac_sub_le hBI y.yI hs, fun j => ?_⟩
    rw [slope_shiftJac]
    by_cases hw : kappa BE BI y j = 0
    · have h1 := h j
      rw [hw, mul_zero] at h1
      rw [hw, abs_nonpos_iff.1 h1]
      ring
    · rw [div_mul_cancel₀ _ hw, sub_self]
  · rintro ⟨JE, JI, hE, hI, hr⟩ j
    have hz := hr j
    simp only [slope, withJac, Pi.add_apply, vecMul, dotProduct] at hz
    have h : slope P y j =
        ∑ i, y.yE i * (P.JE i j - JE i j) + ∑ i, y.yI i * (P.JI i j - JI i j) := by
      simp only [slope, Pi.add_apply, vecMul, dotProduct, mul_sub, Finset.sum_sub_distrib]
      linarith
    rw [h, kappa, mul_add]
    exact (abs_add_le _ _).trans (add_le_add (abs_sum_mul_sub_le _ fun i => hE i j)
      (abs_sum_mul_sub_le _ fun i => hI i j))

/-- **What a passed test certifies, without radii.** There are rows with the same values and a
Jacobian within `ε B` for which NO step that ends in the box, whatever its length, brings the
linearised violation below `(1 − ε) θ`. This is about the changed rows: the GIVEN rows can have a
feasible point in the box (`parallel_rows_accepted`). -/
theorem Passes.backward_error (h : Passes P X BE BI ε) (hBE : ∀ i j, |P.JE i j| ≤ BE i j)
    (hBI : ∀ i j, |P.JI i j| ≤ BI i j) :
    ∃ JE JI, (∀ i j, |JE i j - P.JE i j| ≤ ε * BE i j) ∧
      (∀ i j, |JI i j - P.JI i j| ≤ ε * BI i j) ∧
      ∀ d, P.InBox (P.x + d) → (1 - ε) * P.theta ≤ (withJac P JE JI).linViol d := by
  classical
  obtain ⟨y, hy, ha⟩ := h.2
  have hx := h.1
  have hE0 : ∀ i j, 0 ≤ BE i j := fun i j => (abs_nonneg _).trans (hBE i j)
  have hI0 : ∀ i j, 0 ≤ BI i j := fun i j => (abs_nonneg _).trans (hBI i j)
  have hk : ∀ j, 0 ≤ kappa BE BI y j := kappa_nonneg hE0 hI0
  have htr : ∀ j, 0 ≤ travel P y (radius P X BE BI y) j := fun j =>
    travel_nonneg hx (radius_nonneg hE0 hI0 j)
  have hε : 0 ≤ ε := by
    have h1 := Finset.sum_nonneg fun j (_ : j ∈ Finset.univ) =>
      mul_nonneg (abs_nonneg (slope P y j)) (htr j)
    have h2 := value_le_theta (P := P) hy
    have h3 := ha.2
    rw [lowerC] at h3
    exact nonneg_of_mul_nonneg_left (by linarith : 0 ≤ ε * P.theta) ha.1
  let s : ι → ℝ := fun j =>
    if |slope P y j| ≤ ε * kappa BE BI y j then slope P y j / kappa BE BI y j else 0
  have hs : ∀ j, |s j| ≤ ε := fun j => by
    by_cases h1 : |slope P y j| ≤ ε * kappa BE BI y j
    · simp only [s, ite_eq_left h1]
      rw [abs_div, abs_of_nonneg (hk j)]
      exact div_le_of_le_mul₀ (hk j) hε h1
    · simpa only [s, ite_eq_right h1, abs_zero] using hε
  refine ⟨_, _, abs_shiftJac_sub_le hE0 y.yE hs, abs_shiftJac_sub_le hI0 y.yI hs, fun d hd => ?_⟩
  -- After the change a column has slope `0`, or it is unchanged and its bound is active.
  have hcase : ∀ j, slope P y j - s j * kappa BE BI y j = 0 ∨
      (s j = 0 ∧ ∃ r, room P (slope P y j) j = some r ∧ r < radius P X BE BI y j) := fun j => by
    by_cases h1 : |slope P y j| ≤ ε * kappa BE BI y j
    · left
      simp only [s, ite_eq_left h1]
      by_cases h0 : kappa BE BI y j = 0
      · rw [h0, mul_zero] at h1
        rw [h0, abs_nonpos_iff.1 h1]
        ring
      · rw [div_mul_cancel₀ _ h0, sub_self]
    · obtain ⟨r, hr, hlt, _⟩ := (ha.column hy hBE hBI hx j).resolve_left h1
      exact Or.inr ⟨by simp only [s, ite_eq_right h1], r, hr, hlt⟩
  set P' := withJac P (shiftJac P.JE BE y.yE s) (shiftJac P.JI BI y.yI s) with hP'
  have hsl : ∀ j, slope P' y j = slope P y j - s j * kappa BE BI y j := slope_shiftJac P y BE BI s
  let D' : ι → ℝ := fun j => max (radius P X BE BI y j) |d j|
  have hL : lowerC P' y D' ≤ P'.linViol d :=
    linViol_ge_lowerC (P := P') hy hd fun j _ => le_max_right _ _
  refine le_trans ?_ hL
  have hsum : ∑ j, |slope P' y j| * travel P' y D' j
      ≤ ∑ j, |slope P y j| * travel P y (radius P X BE BI y) j := by
    refine Finset.sum_le_sum fun j _ => ?_
    rcases hcase j with h1 | ⟨h1, r, hr, hlt⟩
    · rw [hsl, h1, abs_zero, zero_mul]
      exact mul_nonneg (abs_nonneg _) (htr j)
    · have h2 : slope P' y j = slope P y j := by rw [hsl, h1]; ring
      have h3 : room P' (slope P y j) j = some r := hr
      rw [travel, travel, h2, h3, hr]
      simp only [Option.elim_some, D']
      rw [min_eq_right hlt.le, min_eq_right (hlt.le.trans (le_max_left _ _))]
  have h3 := ha.2
  have hv : value P' y = value P y := rfl
  rw [lowerC] at h3 ⊢
  rw [hv]
  linarith

/-- **Another Jacobian within `δ B`.** One accepted multiplier bounds the linearised violation of
the rows with the same values and a changed Jacobian, after a step that ends in the box and stays
within its radii: each unit of `|d_j|` costs at most `δ κ_j`. -/
theorem Accepts.linViol_ge_of_jac (h : Accepts P X BE BI ε y) (hy : y.Valid) {δ : ℝ}
    {JE : Matrix κE ι ℝ} {JI : Matrix κI ι ℝ} (hE : ∀ i j, |JE i j - P.JE i j| ≤ δ * BE i j)
    (hI : ∀ i j, |JI i j - P.JI i j| ≤ δ * BI i j) {d : ι → ℝ} (hd : P.InBox (P.x + d))
    (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ radius P X BE BI y j) :
    (1 - ε) * P.theta - δ * ∑ j, kappa BE BI y j * |d j| ≤ (withJac P JE JI).linViol d := by
  have h1 := value_add_slope_le (P := withJac P JE JI) hy d
  have hv : value (withJac P JE JI) y = value P y := rfl
  have h2 : ∀ j, |slope P y j - slope (withJac P JE JI) y j| ≤ δ * kappa BE BI y j := fun j => by
    have e : slope P y j - slope (withJac P JE JI) y j =
        ∑ i, y.yE i * (P.JE i j - JE i j) + ∑ i, y.yI i * (P.JI i j - JI i j) := by
      simp only [slope, withJac, Pi.add_apply, vecMul, dotProduct, mul_sub, Finset.sum_sub_distrib]
      ring
    rw [e, kappa, mul_add]
    exact (abs_add_le _ _).trans (add_le_add (abs_sum_mul_sub_le _ fun i => hE i j)
      (abs_sum_mul_sub_le _ fun i => hI i j))
  have h3 : ∀ j, -(|slope P y j| * travel P y (radius P X BE BI y) j)
      - δ * (kappa BE BI y j * |d j|) ≤ slope (withJac P JE JI) y j * d j := fun j => by
    have a := neg_travel_le (y := y) (D := radius P X BE BI y) hd j (hD j)
    have b := mul_le_mul_of_nonneg_right (h2 j) (abs_nonneg (d j))
    rw [← abs_mul, sub_mul] at b
    have c := (le_abs_self _).trans b
    linarith
  have h4 := Finset.sum_le_sum fun j (_ : j ∈ Finset.univ) => h3 j
  rw [Finset.sum_sub_distrib, Finset.sum_neg_distrib, ← Finset.mul_sum] at h4
  have h5 := h.2
  rw [lowerC] at h5
  rw [hv, dotProduct] at h1
  linarith

/-- **A change of the Jacobian below a threshold gives no solution within the radii.** If every
entry changes by at most `δ B` with `δ < (1 − ε) θ / Σ_j κ_j D_j`, the sum over the columns with
`κ_j > 0`, no step that ends in the box and stays within the radii of an accepted multiplier solves
the changed linearised rows. The condition is written as a product, so that an empty sum allows
every `δ`. In a column with `κ_j = 0` the step is not limited. Nothing is said about steps beyond
the radii: the rows `1 + u + v = 0`, `1 − u − v = 0` have no solution, and a change of one entry by
any `q > 0` gives the rows of `parallel_rows_accepted`, which have one. -/
theorem Accepts.linViol_pos_of_jac (h : Accepts P X BE BI ε y) (hy : y.Valid)
    (hBE : ∀ i j, |P.JE i j| ≤ BE i j) (hBI : ∀ i j, |P.JI i j| ≤ BI i j) {δ : ℝ} (hδ : 0 ≤ δ)
    (hs : δ * ∑ j with 0 < kappa BE BI y j, kappa BE BI y j * radius P X BE BI y j
      < (1 - ε) * P.theta)
    {JE : Matrix κE ι ℝ} {JI : Matrix κI ι ℝ} (hE : ∀ i j, |JE i j - P.JE i j| ≤ δ * BE i j)
    (hI : ∀ i j, |JI i j - P.JI i j| ≤ δ * BI i j) {d : ι → ℝ} (hd : P.InBox (P.x + d))
    (hD : ∀ j, 0 < kappa BE BI y j → |d j| ≤ radius P X BE BI y j) :
    0 < (withJac P JE JI).linViol d := by
  have hk : ∀ j, 0 ≤ kappa BE BI y j := kappa_nonneg (fun i j => (abs_nonneg _).trans (hBE i j))
    fun i j => (abs_nonneg _).trans (hBI i j)
  have h1 := h.linViol_ge_of_jac hy hE hI hd fun j hj =>
    hD j ((hk j).lt_of_ne fun h0 => hj (slope_eq_zero_of_kappa_eq_zero hBE hBI h0.symm))
  have h2 : ∑ j, kappa BE BI y j * |d j|
      ≤ ∑ j with 0 < kappa BE BI y j, kappa BE BI y j * radius P X BE BI y j := by
    rw [Finset.sum_filter]
    refine Finset.sum_le_sum fun j _ => ?_
    split_ifs with h0
    · exact mul_le_mul_of_nonneg_left (hD j h0) h0.le
    · rw [le_antisymm (not_lt.1 h0) (hk j), zero_mul]
  have h3 := mul_le_mul_of_nonneg_left h2 hδ
  linarith

end Backward

/-! ### The test in rounded arithmetic

A solver can evaluate the test with numbers that are rounded outward. `RoundedTest` lists these
numbers. `RoundedTest.Bounds` lists the inequalities that a pass needs, and `Accepts.of_rounded`
says that a pass then implies `Accepts` for the exact quantities. `RoundedTest.Sound` goes one step
back, to what has to be true of the interval for `t_j`, the sum for `κ_j`, the radius and the
distances to the bounds, one field per obligation; `RoundedTest.Sound.bounds` derives the
inequalities. How the numbers are computed (the order of the sums, their format) is left open. -/

section Rounded

/-- The distance to the lower side of the box, `x_j − l_j`, or `⊤` if that side is infinite. -/
noncomputable def belowSide (P : Rows ι κE κI) (j : ι) : WithTop ℝ :=
  (P.lo j).elim ⊤ fun a => ((P.x j - a : ℝ) : WithTop ℝ)

/-- The distance to the upper side of the box, `u_j − x_j`, or `⊤` if that side is infinite. -/
noncomputable def aboveSide (P : Rows ι κE κI) (j : ι) : WithTop ℝ :=
  (P.hi j).elim ⊤ fun b => ((b - P.x j : ℝ) : WithTop ℝ)

/-- **The numbers of one evaluation of the test**, for one multiplier. `⊤` is `+∞`; only the radii,
the distances to the bounds and their minimum may be infinite. Every other number is real: an
evaluation in which one of them is infinite or not a number has no such record, and the code has to
refuse there. In a column that is not `used` the entries have no meaning. -/
structure RoundedTest (ι : Type*) where
  /-- how the code tests a stored number for zero -/
  isZero : ℝ → Prop
  /-- the columns that are not skipped -/
  used : Finset ι
  /-- lower and upper sum for `θ` -/
  thetaDn : ℝ
  thetaUp : ℝ
  /-- lower sum for `yᵀc` -/
  valueDn : ℝ
  /-- the interval for `t_j`, and the larger absolute value of its ends -/
  tLo : ι → ℝ
  tHi : ι → ℝ
  T : ι → ℝ
  /-- the distances to the two bounds, and the one that is used -/
  belowUp : ι → WithTop ℝ
  aboveUp : ι → WithTop ℝ
  roomUp : ι → WithTop ℝ
  /-- lower sum for `κ_j`, before it is replaced by `0` if it is not positive -/
  kappaDn : ι → ℝ
  /-- the radius `D_j`; the number that is reported -/
  D : ι → WithTop ℝ
  /-- `m_j = min(D_j, room_j)` -/
  m : ι → WithTop ℝ
  /-- upper sum of the products `T_j m_j` -/
  travelUp : ℝ
  /-- `L`, `θ − L` and `ε θ` -/
  lowerDn : ℝ
  gapUp : ℝ
  limitDn : ℝ

/-- The final comparison of the code. -/
def RoundedTest.Pass (r : RoundedTest ι) : Prop := r.gapUp ≤ r.limitDn

variable [Fintype κE] [Fintype κI]

/-- **The inequalities that a pass needs**, for radii `D'`. `Accepts.of_rounded` takes them with the
exact radii of the rule, `D' = radius P X BE BI y`. `P`, `ε` and `y` are the stored numbers, taken
as exact reals: the rows as they were evaluated, the threshold as it is stored (not `1/100`), and
the multipliers after clamping and after the step of the ladder, the same in all fields. -/
structure RoundedTest.Bounds (r : RoundedTest ι) (P : Rows ι κE κI) (D' : ι → ℝ) (ε : ℝ)
    (y : RowMult κE κI) : Prop where
  /-- both sums for `θ`, and the test that the lower one is positive -/
  theta_bounds : 0 < r.thetaDn ∧ r.thetaDn ≤ P.theta ∧ P.theta ≤ r.thetaUp
  /-- lower sum for `yᵀc` -/
  value_bound : r.valueDn ≤ value P y
  /-- `T_j` bounds `|t_j|`; a skipped column has `t_j = 0` -/
  slope_bound : (∀ j ∈ r.used, |slope P y j| ≤ r.T j) ∧ ∀ j ∉ r.used, slope P y j = 0
  /-- `m_j` is at least `min(D'_j, room_j)` where `t_j ≠ 0`, and it is never infinite -/
  travel_bound : (∀ j ∈ r.used, slope P y j ≠ 0 → (travel P y D' j : WithTop ℝ) ≤ r.m j) ∧
    ∀ j ∈ r.used, r.m j ≠ ⊤
  /-- products and their sum rounded up; `L` rounded down -/
  sum_bound : ∑ j ∈ r.used, r.T j * (r.m j).untopD 0 ≤ r.travelUp ∧
    r.lowerDn ≤ r.valueDn - r.travelUp
  /-- both sides of the comparison are rounded against a pass -/
  compare_bound : r.thetaUp - r.lowerDn ≤ r.gapUp ∧ r.limitDn ≤ ε * r.thetaDn
  /-- `m_j ≥ 0` in EVERY used column, also where `t_j = 0`: there `T_j` may be positive, and a
  negative product would make the test easier to pass -/
  m_nonneg : ∀ j ∈ r.used, 0 ≤ r.m j
  /-- the threshold is not negative -/
  eps_nonneg : 0 ≤ ε

/-- **What the code has to guarantee**, one field per obligation. As in `RoundedTest.Bounds`, `P`,
`X`, `B`, `ε` and `y` are the stored numbers. The fields for a column are asked only of the used
columns. -/
structure RoundedTest.Sound (r : RoundedTest ι) (P : Rows ι κE κI) (X : ℝ) (BE : Matrix κE ι ℝ)
    (BI : Matrix κI ι ℝ) (ε : ℝ) (y : RowMult κE κI) : Prop where
  /-- `x` was tested to lie in the box -/
  x_mem : P.InBox P.x
  /-- `X` and the threshold are not negative -/
  X_nonneg : 0 ≤ X
  eps_nonneg : 0 ≤ ε
  /-- both sums for `θ`, and the test that the lower one is positive -/
  theta_bounds : 0 < r.thetaDn ∧ r.thetaDn ≤ P.theta ∧ P.theta ≤ r.thetaUp
  /-- lower sum for `yᵀc` -/
  value_bound : r.valueDn ≤ value P y
  /-- **Assumption about the arithmetic**: a stored number that is not zero is not treated as zero.
  It fails for subnormal numbers if they are read as zero (denormals-are-zero). -/
  zero_test : ∀ a, r.isZero a → a = 0
  /-- a column is skipped only if every product `J_ij y_i` has a zero FACTOR; that a product, or
  `κ_j`, was rounded to zero is not enough -/
  skip_rule : ∀ j ∉ r.used, (∀ i, r.isZero (y.yE i) ∨ r.isZero (P.JE i j)) ∧
    ∀ i, r.isZero (y.yI i) ∨ r.isZero (P.JI i j)
  /-- the interval contains `t_j` -/
  tLo_le : ∀ j ∈ r.used, r.tLo j ≤ slope P y j
  le_tHi : ∀ j ∈ r.used, slope P y j ≤ r.tHi j
  /-- `T_j` is at least the absolute value of both ends -/
  abs_le_T : ∀ j ∈ r.used, |r.tLo j| ≤ r.T j ∧ |r.tHi j| ≤ r.T j
  /-- the distances to the bounds, rounded up; infinite if the side is infinite -/
  le_belowUp : ∀ j ∈ r.used, belowSide P j ≤ r.belowUp j
  le_aboveUp : ∀ j ∈ r.used, aboveSide P j ≤ r.aboveUp j
  /-- the lower side counts if the interval reaches `0` or above, the upper side if it reaches `0`
  or below; so the larger of the two if the interval contains `0` -/
  room_of_nonneg : ∀ j ∈ r.used, 0 ≤ r.tHi j → r.belowUp j ≤ r.roomUp j
  room_of_nonpos : ∀ j ∈ r.used, r.tLo j ≤ 0 → r.aboveUp j ≤ r.roomUp j
  /-- lower sum for `κ_j` -/
  kappaDn_le : ∀ j ∈ r.used, r.kappaDn j ≤ kappa BE BI y j
  /-- the radius if this sum is positive: at least `X`, and at least the quotient, rounded up -/
  X_le_D : ∀ j ∈ r.used, 0 < r.kappaDn j → (X : WithTop ℝ) ≤ r.D j
  quot_le_D : ∀ j ∈ r.used, 0 < r.kappaDn j →
    ((r.thetaUp / r.kappaDn j : ℝ) : WithTop ℝ) ≤ r.D j
  /-- otherwise `κ_j` counts as `0`, and the radius is infinite -/
  D_eq_top : ∀ j ∈ r.used, ¬ 0 < r.kappaDn j → r.D j = ⊤
  /-- `m_j` is the minimum of the two; a used column in which both are infinite makes the test
  fail -/
  m_eq : ∀ j ∈ r.used, r.m j = min (r.D j) (r.roomUp j)
  m_ne_top : ∀ j ∈ r.used, r.m j ≠ ⊤
  /-- products and their sum rounded up; `L` rounded down -/
  sum_bound : ∑ j ∈ r.used, r.T j * (r.m j).untopD 0 ≤ r.travelUp ∧
    r.lowerDn ≤ r.valueDn - r.travelUp
  /-- both sides of the comparison are rounded against a pass -/
  compare_bound : r.thetaUp - r.lowerDn ≤ r.gapUp ∧ r.limitDn ≤ ε * r.thetaDn

variable {P : Rows ι κE κI} {X ε : ℝ} {BE : Matrix κE ι ℝ} {BI : Matrix κI ι ℝ}
  {y : RowMult κE κI} {r : RoundedTest ι} {D' : ι → ℝ}

/-- The obligations give the inequalities, for ANY radii `D'` that are at most the stored ones where
`t_j ≠ 0`: for the exact radii of the rule, and for the length of a step. -/
theorem RoundedTest.Sound.bounds (h : r.Sound P X BE BI ε y)
    (hD : ∀ j ∈ r.used, slope P y j ≠ 0 → (D' j : WithTop ℝ) ≤ r.D j) : r.Bounds P D' ε y := by
  have hbelow : ∀ j, 0 ≤ belowSide P j := fun j => by
    rw [belowSide]
    cases ha : P.lo j with
    | none => exact le_top
    | some a => exact WithTop.coe_le_coe.2 (sub_nonneg.2 ((h.x_mem j).1 a ha))
  have habove : ∀ j, 0 ≤ aboveSide P j := fun j => by
    rw [aboveSide]
    cases hb : P.hi j with
    | none => exact le_top
    | some b => exact WithTop.coe_le_coe.2 (sub_nonneg.2 ((h.x_mem j).2 b hb))
  have hpos : ∀ j ∈ r.used, 0 ≤ slope P y j → belowSide P j ≤ r.roomUp j := fun j hj h0 =>
    (h.le_belowUp j hj).trans (h.room_of_nonneg j hj (h0.trans (h.le_tHi j hj)))
  have hneg : ∀ j ∈ r.used, slope P y j ≤ 0 → aboveSide P j ≤ r.roomUp j := fun j hj h0 =>
    (h.le_aboveUp j hj).trans (h.room_of_nonpos j hj ((h.tLo_le j hj).trans h0))
  refine ⟨h.theta_bounds, h.value_bound, ⟨fun j hj => ?_, fun j hj => ?_⟩,
    ⟨fun j hj ht => ?_, h.m_ne_top⟩, h.sum_bound, h.compare_bound, fun j hj => ?_, h.eps_nonneg⟩
  · exact (abs_le_max_abs_abs (h.tLo_le j hj) (h.le_tHi j hj)).trans
      (max_le (h.abs_le_T j hj).1 (h.abs_le_T j hj).2)
  · have h1 := h.skip_rule j hj
    simp only [slope, Pi.add_apply, vecMul, dotProduct]
    rw [Finset.sum_eq_zero fun i _ => mul_eq_zero.2 ((h1.1 i).imp (h.zero_test _) (h.zero_test _)),
      Finset.sum_eq_zero fun i _ => mul_eq_zero.2 ((h1.2 i).imp (h.zero_test _) (h.zero_test _)),
      add_zero]
  · rw [h.m_eq j hj]
    refine le_min (le_trans (WithTop.coe_le_coe.2 ?_) (hD j hj ht)) ?_
    · rw [travel]
      cases room P (slope P y j) j with
      | none => exact le_rfl
      | some a => exact min_le_left _ _
    · rcases lt_or_gt_of_ne ht with hn | hn
      · refine le_trans ?_ (hneg j hj hn.le)
        rw [travel, room, ite_eq_right hn.not_gt, aboveSide]
        cases P.hi j with
        | none => exact le_top
        | some b => exact WithTop.coe_le_coe.2 (min_le_right _ _)
      · refine le_trans ?_ (hpos j hj hn.le)
        rw [travel, room, ite_eq_left hn, belowSide]
        cases P.lo j with
        | none => exact le_top
        | some a => exact WithTop.coe_le_coe.2 (min_le_right _ _)
  · rw [h.m_eq j hj]
    refine le_min ?_ ((le_total 0 (slope P y j)).elim
      (fun h0 => (hbelow j).trans (hpos j hj h0)) fun h0 => (habove j).trans (hneg j hj h0))
    by_cases hk : 0 < r.kappaDn j
    · exact (WithTop.coe_le_coe.2 h.X_nonneg).trans (h.X_le_D j hj hk)
    · rw [h.D_eq_top j hj hk]; exact le_top

/-- The exact radius of the rule is at most the stored one. -/
theorem RoundedTest.Sound.radius_le (h : r.Sound P X BE BI ε y) {j : ι} (hj : j ∈ r.used) :
    (radius P X BE BI y j : WithTop ℝ) ≤ r.D j := by
  by_cases hk : 0 < r.kappaDn j
  · rw [radius, WithTop.coe_max]
    refine max_le (h.X_le_D j hj hk) ((WithTop.coe_le_coe.2 ?_).trans (h.quot_le_D j hj hk))
    exact div_le_div₀ (P.theta_nonneg.trans h.theta_bounds.2.2) h.theta_bounds.2.2 hk
      (h.kappaDn_le j hj)
  · rw [h.D_eq_top j hj hk]; exact le_top

variable [Fintype ι]

/-- A pass of the rounded test is a pass of the exact comparison with the radii `D'`. -/
theorem RoundedTest.Bounds.theta_sub_lowerC_le (h : r.Bounds P D' ε y) (hp : r.Pass) :
    P.theta - lowerC P y D' ≤ ε * P.theta := by
  have hterm : ∀ j ∈ r.used, |slope P y j| * travel P y D' j ≤ r.T j * (r.m j).untopD 0 :=
    fun j hj => by
      obtain ⟨m, hm⟩ := WithTop.ne_top_iff_exists.1 (h.travel_bound.2 j hj)
      have h0 := h.m_nonneg j hj
      rw [← hm] at h0 ⊢
      refine le_trans ?_ (mul_le_mul_of_nonneg_right (h.slope_bound.1 j hj)
        (WithTop.coe_le_coe.1 h0))
      rcases eq_or_ne (slope P y j) 0 with ht | ht
      · rw [ht, abs_zero, zero_mul, zero_mul]
      · have h1 := h.travel_bound.1 j hj ht
        rw [← hm] at h1
        exact mul_le_mul_of_nonneg_left (WithTop.coe_le_coe.1 h1) (abs_nonneg _)
  have h1 : ∑ j, |slope P y j| * travel P y D' j ≤ r.travelUp := by
    refine le_trans (le_of_eq ?_) ((Finset.sum_le_sum hterm).trans h.sum_bound.1)
    exact (Finset.sum_subset (Finset.subset_univ _) fun j _ hj => by
      rw [h.slope_bound.2 j hj, abs_zero, zero_mul]).symm
  have h2 := h.value_bound
  have h3 := h.theta_bounds.2.2
  have h4 := h.sum_bound.2
  have h5 := h.compare_bound
  have h6 := mul_le_mul_of_nonneg_left h.theta_bounds.2.1 h.eps_nonneg
  have h7 : r.gapUp ≤ r.limitDn := hp
  rw [lowerC]
  linarith

/-- **A pass of the rounded test implies `Accepts`** for the exact `θ`, `t`, `κ`, radii and
distances, if the numbers satisfy the inequalities of `RoundedTest.Bounds`. So every theorem about
`Accepts` applies to a pass, with the exact radii `max X (θ / κ_j)`. Infinite stored radii are
included: only `m_j` has to be finite.

Not covered: that the code computes numbers with these properties; and errors in the evaluation of
the row values and the Jacobian, which are taken as they are stored. That `x` lies in the box, that
`y` is valid and that `|J_ij| ≤ B_ij` is not needed here, but the theorems about `Accepts` need
it. -/
theorem Accepts.of_rounded (h : r.Bounds P (radius P X BE BI y) ε y) (hp : r.Pass) :
    Accepts P X BE BI ε y :=
  ⟨h.theta_bounds.1.trans_le h.theta_bounds.2.1, h.theta_sub_lowerC_le hp⟩

/-- The same from the obligations of the code. -/
theorem RoundedTest.Sound.accepts (h : r.Sound P X BE BI ε y) (hp : r.Pass) :
    Accepts P X BE BI ε y :=
  Accepts.of_rounded (h.bounds fun _ hj _ => h.radius_le hj) hp

/-- The same as the general form of the rule: `x` lies in the box, and some valid multiplier
passes. -/
theorem RoundedTest.Sound.passes (h : r.Sound P X BE BI ε y) (hp : r.Pass) (hy : y.Valid) :
    Passes P X BE BI ε :=
  ⟨h.x_mem, y, hy, h.accepts hp⟩

/-- **What a pass says for the STORED radii**, the numbers that are reported: no step that ends in
the box, with `|d_j| ≤ D_j` in the used columns with `t_j ≠ 0`, brings the linearised violation
below `(1 − ε) θ`. If `D_j = ⊤`, the step is limited in column `j` only by the box. This is more
than `Accepts` gives where the stored radius is larger than the exact one. -/
theorem RoundedTest.Sound.linViol_ge (h : r.Sound P X BE BI ε y) (hp : r.Pass) (hy : y.Valid)
    {d : ι → ℝ} (hd : P.InBox (P.x + d))
    (hD : ∀ j ∈ r.used, slope P y j ≠ 0 → ((|d j| : ℝ) : WithTop ℝ) ≤ r.D j) :
    (1 - ε) * P.theta ≤ P.linViol d := by
  have h1 := linViol_ge_lowerC (D := fun j => |d j|) hy hd fun _ _ => le_rfl
  have h2 := (h.bounds (D' := fun j => |d j|) hD).theta_sub_lowerC_le hp
  linarith

end Rounded

/-! ### Instances

`absMat` is the bound `B = |J|` from the point `x` alone. The classes say what an instance is about.
-/

/-- The absolute entries of a matrix. -/
def absMat {κ₀ : Type*} (J : Matrix κ₀ ι ℝ) : Matrix κ₀ ι ℝ := J.map abs

/-- The multipliers `0` never pass for `ε < 1`. -/
theorem not_accepts_zero [Fintype ι] [Fintype κE] [Fintype κI] {P : Rows ι κE κI} {X ε : ℝ}
    {BE : Matrix κE ι ℝ} {BI : Matrix κI ι ℝ} (hε : ε < 1) : ¬ Accepts P X BE BI ε ⟨0, 0⟩ := by
  rintro ⟨h0, h⟩
  have hs : slope P ⟨0, 0⟩ = 0 := by simp [slope]
  have hv : value P ⟨0, 0⟩ = 0 := by simp [value]
  simp only [lowerC, hs, hv, Pi.zero_apply, abs_zero, zero_mul, Finset.sum_const_zero] at h
  nlinarith

/-- Rejection of a whole ladder, for EVERY list of thresholds, through one column
(`not_accepts_of_kappa_le`). If every entry has the size `0` or `1`, each member of the ladder is
`y` or `0`. -/
theorem not_verdict_of_kappa_le [Fintype ι] [Fintype κE] [Fintype κI] {P : Rows ι κE κI}
    {y : RowMult κE κI} {ε : ℝ} (ts : List ℝ) (X : ℝ) (hy : y.Valid)
    (hE : ∀ i, y.yE i = 0 ∨ |y.yE i| = 1) (hI : ∀ i, y.yI i = 0 ∨ |y.yI i| = 1) (hε : ε < 1)
    {j : ι} (hroom : room P (slope P y j) j = none)
    (hpos : 0 < kappa (absMat P.JE) (absMat P.JI) y j)
    (hle : kappa (absMat P.JE) (absMat P.JI) y j ≤ |slope P y j|) :
    ¬ Verdict ts P X (absMat P.JE) (absMat P.JI) ε y := by
  rintro ⟨hx, y', hy', ha⟩
  have hn : ¬ Accepts P X (absMat P.JE) (absMat P.JI) ε y :=
    not_accepts_of_kappa_le hy (fun _ _ => le_rfl) (fun _ _ => le_rfl) hx hε hroom hpos hle
  rw [clamp_eq_self hy] at hy'
  rcases List.mem_cons.1 hy' with rfl | h
  · exact hn ha
  obtain ⟨τ, _, rfl⟩ := List.mem_map.1 h
  rcases lt_or_ge τ 1 with h1 | h1
  · rw [dropSmall_eq_self (fun i => (hE i).imp id fun h => h1.trans_eq h.symm)
      fun i => (hI i).imp id fun h => h1.trans_eq h.symm] at ha
    exact hn ha
  · rw [dropSmall_eq_zero hy h1] at ha
    exact not_accepts_zero hε ha

/-- The equality row `1 + d = 0` at `x = 3`, with the bound `x ≤ 1`, which `x` violates. -/
def outRows : Rows (Fin 1) (Fin 1) (Fin 0) :=
  { cE := ![1], cI := 0, JE := !![1], JI := 0, x := ![3]
    lo := fun _ => none, hi := fun _ => some 1 }

/-- Row multiplier `1` and upper bound multiplier `1`. -/
def outMult : Mult (Fin 1) (Fin 1) (Fin 0) := { yE := ![1], yI := 0, zl := 0, zu := ![1] }

/-- **`lower_le_lowerC` needs `x` in the box** (LOGICAL COUNTERMODEL: the rule refuses such a
point). With the radius `1` the bound multiplier `1` gives the bound `1`, the closed form gives
`0`. No step within the radius ends in the box, so neither number says anything. -/
theorem outside_countermodel :
    outMult.Valid outRows ∧ ¬ outRows.InBox outRows.x ∧ outRows.lower outMult (fun _ => 1) = 1 ∧
    lowerC outRows ⟨outMult.yE, outMult.yI⟩ (fun _ => 1) = 0 ∧
    ∀ d, outRows.InBox (outRows.x + d) → ¬ ∀ j, |d j| ≤ 1 := by
  have hs : slope outRows ⟨outMult.yE, outMult.yI⟩ = fun _ => 1 := by
    funext j; fin_cases j; simp [slope, outRows, outMult]
  refine ⟨?_, fun h => ?_, ?_, ?_, fun d hd h => ?_⟩
  · constructor <;> intro j <;> first | exact j.elim0 | simp [outRows, outMult]
  · have := (h 0).2 1 rfl; norm_num [outRows] at this
  · simp [Rows.lower, Rows.base, Rows.resid, outRows, outMult]; norm_num
  · simp [lowerC, travel, room, hs, value]; simp [outRows, outMult]
  · have h1 := (hd 0).2 1 rfl
    have h2 := (abs_le.1 (h 0)).1
    simp [outRows] at h1
    linarith

/-- The equality row `1 − d/1000 = 0` at `0`, without bounds. -/
noncomputable def farRows : Rows (Fin 1) (Fin 1) (Fin 0) :=
  { cE := ![1], cI := 0, JE := !![-1 / 1000], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **Why the radius is not `X` alone** (RULE-LEVEL: about the choice of the radii, with no claim
about a run of the solver). `d = 1000` satisfies the row. With the radius `X = 1` the test passes
with `ε = 1/100`. The rule rejects, for all multipliers `y₀`, every list of thresholds, every `X`
and every `ε < 1`. -/
theorem scalar_radius_too_short :
    farRows.linViol (fun _ => 1000) = 0 ∧
    farRows.theta - lowerC farRows ⟨![1], 0⟩ (fun _ => 1) ≤ 1 / 100 * farRows.theta ∧
    ∀ (ts : List ℝ) (X : ℝ) (y₀ : RowMult (Fin 1) (Fin 0)), ∀ ε < 1,
      ¬ Verdict ts farRows X (absMat farRows.JE) (absMat farRows.JI) ε y₀ := by
  have hθ : farRows.theta = 1 := by simp [Rows.theta, viol, farRows]
  have hlin : farRows.linViol (fun _ => 1000) = 0 := by simp [Rows.linViol, viol, farRows]
  refine ⟨hlin, ?_, fun ts X y₀ ε hε h => ?_⟩
  · have hs : slope farRows ⟨![1], 0⟩ = fun _ => -1 / 1000 := by
      funext j; fin_cases j; simp [slope, farRows]
    have hv : value farRows ⟨![1], 0⟩ = 1 := by simp [value, farRows]
    have ht : ∀ j, travel farRows ⟨![1], 0⟩ (fun _ => 1) j = 1 := fun j => by
      simp [travel, room, farRows]
    simp only [lowerC, hs, hv, hθ, ht]
    norm_num
  · obtain ⟨y, hy, ha⟩ := h.passes.2
    have hk : kappa (absMat farRows.JE) (absMat farRows.JI) y 0 = |y.yE 0| * (1 / 1000) := by
      norm_num [kappa, absMat, farRows, abs_div]
    have h1 := ha.linViol_ge hy (d := fun _ => 1000) (fun j => ⟨inLo_none _, inHi_none _⟩)
      fun j hj => by
        fin_cases j
        have h0 : y.yE 0 ≠ 0 := fun h0 => hj (by
          have h0' : vecHead y.yE = 0 := h0
          simp [slope, farRows, h0'])
        refine le_max_of_le_right ?_
        have h2 := abs_pos.2 h0
        have h3 := hy.yE_abs 0
        change |(1000 : ℝ)| ≤ farRows.theta / kappa _ _ y 0
        rw [hk, hθ, le_div_iff₀ (by positivity), abs_of_pos (by norm_num)]
        linarith
    rw [hlin, hθ] at h1
    linarith

/-- The rows `1 − d/1000 = 0` and `d − 2000 ≤ 0` at `0`, without bounds. -/
noncomputable def maskRows : Rows (Fin 1) (Fin 1) (Fin 1) :=
  { cE := ![1], cI := ![-2000], JE := !![-1 / 1000], JI := !![1], x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **Why `κ_j` is not the largest entry of the column** (RULE-LEVEL: about the choice of the
radii). `d = 1000` satisfies both rows. The satisfied row has the entry `1`; with `κ = 1` in place
of `Σ_i |y_i| B_ij` the radius is `1` for `X = 1`, and the test passes with `ε = 1/100`. The rule
rejects the same multipliers for every list of thresholds, every `X` and every `ε < 1`. -/
theorem largest_entry_too_short :
    maskRows.linViol (fun _ => 1000) = 0 ∧
    maskRows.theta - lowerC maskRows ⟨![1], 0⟩ (fun _ => max 1 (maskRows.theta / 1))
      ≤ 1 / 100 * maskRows.theta ∧
    ∀ (ts : List ℝ) (X : ℝ), ∀ ε < 1,
      ¬ Verdict ts maskRows X (absMat maskRows.JE) (absMat maskRows.JI) ε ⟨![1], 0⟩ := by
  have hθ : maskRows.theta = 1 := by simp [Rows.theta, viol, maskRows]
  have hs : slope maskRows ⟨![1], 0⟩ = fun _ => -1 / 1000 := by
    funext j; fin_cases j; simp [slope, maskRows]
  have hv : value maskRows ⟨![1], 0⟩ = 1 := by simp [value, maskRows]
  have hr : ∀ t j, room maskRows t j = none := fun t j => by simp [room, maskRows]
  have hk : kappa (absMat maskRows.JE) (absMat maskRows.JI) ⟨![1], 0⟩ 0 = 1 / 1000 := by
    norm_num [kappa, absMat, maskRows, abs_div]
  refine ⟨by simp [Rows.linViol, viol, maskRows]; norm_num, ?_, fun ts X ε hε => ?_⟩
  · simp only [lowerC, travel, hr, hs, hv, hθ, Option.elim_none]
    norm_num
  · refine not_verdict_of_kappa_le ts X ?_ (fun i => Or.inr ?_) (fun i => Or.inl rfl) hε
      (j := 0) (hr _ _) (by rw [hk]; norm_num) (by rw [hk, hs]; norm_num)
    · constructor <;> intro i <;> simp
    · simp

/-- The equality rows `1 − d₀/1000 = 0` and `1/1000 + d₀ − d₁ = 0` at `0`, without bounds. -/
noncomputable def violRows : Rows (Fin 2) (Fin 2) (Fin 0) :=
  { cE := ![1, 1 / 1000], cI := 0, JE := !![-1 / 1000, 0; 1, -1], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **Why `κ_j` is not the largest entry over the violated rows** (RULE-LEVEL: about the choice of
the radii). `(1000, 1000 + 1/1000)` satisfies both rows, and both are violated at `0`. With the
largest entry `κ = 1` and `X = 1` the test passes with `ε = 1/100`. The rule rejects the same
multipliers for every list of thresholds, every `X` and every `ε < 1`. -/
theorem violated_rows_too_short :
    violRows.linViol ![1000, 1000 + 1 / 1000] = 0 ∧ (∀ i, violRows.cE i ≠ 0) ∧
    violRows.theta - lowerC violRows ⟨![1, 0], 0⟩ (fun _ => max 1 (violRows.theta / 1))
      ≤ 1 / 100 * violRows.theta ∧
    ∀ (ts : List ℝ) (X : ℝ), ∀ ε < 1,
      ¬ Verdict ts violRows X (absMat violRows.JE) (absMat violRows.JI) ε ⟨![1, 0], 0⟩ := by
  have hθ : violRows.theta = 1001 / 1000 := by
    simp [Rows.theta, viol, violRows]; norm_num
  have hs : slope violRows ⟨![1, 0], 0⟩ = ![-1 / 1000, 0] := by
    funext j; fin_cases j <;> simp [slope, violRows]
  have hv : value violRows ⟨![1, 0], 0⟩ = 1 := by simp [value, violRows]
  have hr : ∀ t j, room violRows t j = none := fun t j => by simp [room, violRows]
  have hk : kappa (absMat violRows.JE) (absMat violRows.JI) ⟨![1, 0], 0⟩ 0 = 1 / 1000 := by
    norm_num [kappa, absMat, violRows, abs_div]
  refine ⟨by simp [Rows.linViol, viol, violRows]; norm_num, fun i => ?_, ?_, fun ts X ε hε => ?_⟩
  · fin_cases i <;> norm_num [violRows]
  · simp only [lowerC, travel, hr, hs, hv, hθ, Option.elim_none, Fin.sum_univ_two]
    norm_num
  · refine not_verdict_of_kappa_le ts X ?_ (fun i => ?_) (fun i => i.elim0) hε
      (j := 0) (hr _ _) (by rw [hk]; norm_num) (by rw [hk, hs]; norm_num)
    · constructor <;> intro i <;> first | exact i.elim0 | (fin_cases i <;> simp)
    · fin_cases i <;> simp

/-- The rows `1 + u² ≤ 0`, `v − 1 ≤ 0` and `w = 0` at `0`, without bounds. The first one has no
solution; the other two hold at `0`. -/
def smallRows : Rows (Fin 3) (Fin 1) (Fin 2) :=
  { cE := 0, cI := ![1, -1], JE := !![0, 0, 1], JI := !![0, 0, 0; 0, 1, 0], x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **Why the rule drops small multipliers** (RULE-LEVEL: about the choice of the multipliers).
Two satisfied rows, an inequality row and an equality row, have the multiplier `τ`, each the only
term of its column. For `0 < τ ≤ 1`, every `X` and `0 ≤ ε < 1` the rule accepts exactly if some
threshold is at least `τ` and below `1`. So it rejects if every threshold is below `τ`, however
small `τ` is, although the first row has no solution. A threshold of at least `1` does not help: it
also drops the multiplier `1` of the first row. -/
theorem small_multiplier {τ ε : ℝ} (hτ : 0 < τ) (hτ1 : τ ≤ 1) (hε : 0 ≤ ε) (hε1 : ε < 1)
    (ts : List ℝ) (X : ℝ) :
    Verdict ts smallRows X (absMat smallRows.JE) (absMat smallRows.JI) ε ⟨![τ], ![1, τ]⟩ ↔
      ∃ s ∈ ts, τ ≤ s ∧ s < 1 := by
  have ha := abs_of_pos hτ
  have hθ : smallRows.theta = 1 := by simp [Rows.theta, viol, smallRows]
  have hy : (⟨![τ], ![1, τ]⟩ : RowMult (Fin 1) (Fin 2)).Valid := by
    refine ⟨fun i => ?_, fun i => ?_, fun i => ?_⟩ <;> fin_cases i <;> simp [ha, hτ.le, hτ1]
  have hx : smallRows.InBox smallRows.x := fun j => ⟨inLo_none _, inHi_none _⟩
  have hs : slope smallRows ⟨![τ], ![1, τ]⟩ 1 = τ := by simp [slope, smallRows]
  have hk : kappa (absMat smallRows.JE) (absMat smallRows.JI) ⟨![τ], ![1, τ]⟩ 1 = τ := by
    simp [kappa, absMat, smallRows, ha]
  have hn : ¬ Accepts smallRows X (absMat smallRows.JE) (absMat smallRows.JI) ε
      ⟨![τ], ![1, τ]⟩ :=
    not_accepts_of_kappa_le hy (fun _ _ => le_rfl) (fun _ _ => le_rfl) hx hε1 (j := 1)
      (by simp [room, smallRows]) (by rw [hk]; exact hτ) (by rw [hk, hs, ha])
  constructor
  · rintro ⟨_, y', hy', h⟩
    rw [clamp_eq_self hy] at hy'
    rcases List.mem_cons.1 hy' with rfl | h'
    · exact absurd h hn
    obtain ⟨s, hs', rfl⟩ := List.mem_map.1 h'
    refine ⟨s, hs', not_lt.1 fun h1 => ?_, not_le.1 fun h1 => ?_⟩
    · rw [dropSmall_eq_self (fun i => Or.inr ?_) fun i => Or.inr ?_] at h
      · exact hn h
      · fin_cases i; simpa [ha] using h1
      · fin_cases i
        · simpa using h1.trans_le hτ1
        · simpa [ha] using h1
    · rw [dropSmall_eq_zero hy h1] at h
      exact not_accepts_zero hε1 h
  · rintro ⟨s, hs', h1, h2⟩
    refine ⟨hx, dropSmall s ⟨![τ], ![1, τ]⟩, ?_, ?_⟩
    · rw [clamp_eq_self hy]
      exact List.mem_cons_of_mem _ (List.mem_map.2 ⟨s, hs', rfl⟩)
    · have hy' : dropSmall s ⟨![τ], ![1, τ]⟩ = (⟨0, ![1, 0]⟩ : RowMult (Fin 1) (Fin 2)) := by
        ext i <;> fin_cases i <;> simp [dropSmall, ha, h1, h2]
      have hs0 : slope smallRows ⟨0, ![1, 0]⟩ = 0 := by
        funext j; fin_cases j <;> simp [slope, smallRows]
      have hv : value smallRows ⟨0, ![1, 0]⟩ = 1 := by simp [value, smallRows]
      rw [hy']
      refine ⟨by rw [hθ]; exact one_pos, ?_⟩
      simp only [lowerC, hs0, hv, hθ, Pi.zero_apply, abs_zero, zero_mul, Finset.sum_const_zero]
      linarith

/-- The rows `1 + u ≤ 0`, `−δ − u ≤ 0` and `w = 0` at `0`, without bounds. -/
def edgeRows (δ : ℝ) : Rows (Fin 2) (Fin 1) (Fin 2) :=
  { cE := 0, cI := ![1, -δ], JE := !![0, 1], JI := !![1, 0; -1, 0], x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- The FORMER ladder, for the example `satisfied_row_needed` only; it is not part of the rule: `y`;
then `y` with `0` on the inequality rows with `c_i < 0`; then the latter with `0` for all entries of
size at most `τ`, for each `τ` in `ts`. -/
noncomputable def formerLadderExample (ts : List ℝ) (P : Rows ι κE κI) (y : RowMult κE κI) :
    List (RowMult κE κI) :=
  let y' : RowMult κE κI := { yE := y.yE, yI := fun i => if P.cI i < 0 then 0 else y.yI i }
  y :: y' :: ts.map fun τ => dropSmall τ y'

/-- **Why the rule keeps the multipliers of satisfied inequality rows** (RULE-LEVEL: about the
choice of the multipliers). The second row holds at `0` with the margin `δ` and has the multiplier
`1`; the satisfied row `w = 0` has the multiplier `τ`. For `0 < δ ≤ ε < 1` the rows have no common
solution. Every valid multiplier with `0` on the second row fails, and the given ones fail because
of `τ`. So the former ladder (`formerLadderExample`), which sets `0` on the rows with `c_i < 0` in
every member except the first, refuses for every list `ts`. The rule accepts if some threshold is
at least `τ` and below `1`. -/
theorem satisfied_row_needed {δ ε τ : ℝ} (hδ : 0 < δ) (hδε : δ ≤ ε) (hε : ε < 1) (hτ : 0 < τ)
    (hτ1 : τ ≤ 1) (ts : List ℝ) (X : ℝ) :
    (edgeRows δ).cI 1 < 0 ∧ (∀ d, 0 < (edgeRows δ).linViol d) ∧
    (∀ y : RowMult (Fin 1) (Fin 2), y.Valid → y.yI 1 = 0 →
      ¬ Accepts (edgeRows δ) X (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) ε y) ∧
    (¬ ∃ y ∈ formerLadderExample ts (edgeRows δ) (clamp ⟨![τ], ![1, 1]⟩),
      Accepts (edgeRows δ) X (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) ε y) ∧
    ((∃ s ∈ ts, τ ≤ s ∧ s < 1) → Verdict ts (edgeRows δ) X (absMat (edgeRows δ).JE)
      (absMat (edgeRows δ).JI) ε ⟨![τ], ![1, 1]⟩) := by
  have ha := abs_of_pos hτ
  have hθ : (edgeRows δ).theta = 1 := by simp [Rows.theta, viol, edgeRows, hδ.le]
  have hy : (⟨![τ], ![1, 1]⟩ : RowMult (Fin 1) (Fin 2)).Valid := by
    refine ⟨fun i => ?_, fun i => ?_, fun i => ?_⟩ <;> fin_cases i <;> simp [ha, hτ1]
  have hy0 : (⟨0, ![1, 1]⟩ : RowMult (Fin 1) (Fin 2)).Valid := by
    refine ⟨fun i => ?_, fun i => ?_, fun i => ?_⟩ <;> fin_cases i <;> simp
  have hx : (edgeRows δ).InBox (edgeRows δ).x := fun j => ⟨inLo_none _, inHi_none _⟩
  have hr : ∀ t j, room (edgeRows δ) t j = none := fun t j => by simp [room, edgeRows]
  have hs : slope (edgeRows δ) ⟨0, ![1, 1]⟩ = 0 := by
    funext j; fin_cases j <;> simp [slope, edgeRows]
  have hv : value (edgeRows δ) ⟨0, ![1, 1]⟩ = 1 - δ := by simp [value, edgeRows]; ring
  have hn : ¬ Accepts (edgeRows δ) X (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) ε
      ⟨![τ], ![1, 1]⟩ := by
    have hs1 : slope (edgeRows δ) ⟨![τ], ![1, 1]⟩ 1 = τ := by simp [slope, edgeRows]
    have hk : kappa (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) ⟨![τ], ![1, 1]⟩ 1 = τ := by
      simp [kappa, absMat, edgeRows, ha]
    exact not_accepts_of_kappa_le hy (fun _ _ => le_rfl) (fun _ _ => le_rfl) hx hε (j := 1)
      (hr _ _) (by rw [hk]; exact hτ) (by rw [hk, hs1, ha])
  have hz : ∀ y : RowMult (Fin 1) (Fin 2), y.Valid → y.yI 1 = 0 →
      ¬ Accepts (edgeRows δ) X (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) ε y := by
    intro y hy' h1
    have h2 : vecHead (vecTail y.yI) = 0 := h1
    have hs' : slope (edgeRows δ) y 0 = y.yI 0 := by
      simp [slope, edgeRows, h2]
      rfl
    have hk : kappa (absMat (edgeRows δ).JE) (absMat (edgeRows δ).JI) y 0 = |y.yI 0| := by
      simp [kappa, absMat, edgeRows, Fin.sum_univ_two, h1]
    by_cases h0 : y.yI 0 = 0
    · -- the value is 0, so the bound is at most 0
      rintro ⟨-, h⟩
      have hv0 : value (edgeRows δ) y = 0 := by
        simp [value, edgeRows, dotProduct, Fin.sum_univ_two, h0, h1]
      have hn := Finset.sum_nonneg fun j (_ : j ∈ Finset.univ) =>
        mul_nonneg (abs_nonneg (slope (edgeRows δ) y j)) (travel_nonneg (y := y) hx (j := j)
          (radius_nonneg (P := edgeRows δ) (y := y) (X := X) (BE := absMat (edgeRows δ).JE)
            (BI := absMat (edgeRows δ).JI) (fun _ _ => abs_nonneg _) (fun _ _ => abs_nonneg _) j))
      rw [lowerC, hv0, hθ] at h
      linarith
    · exact not_accepts_of_kappa_le hy' (fun _ _ => le_rfl) (fun _ _ => le_rfl) hx hε (j := 0)
        (hr _ _) (by rw [hk]; exact abs_pos.2 h0) (by rw [hk, hs'])
  have hc : (edgeRows δ).cI 1 < 0 := by simpa [edgeRows] using hδ
  refine ⟨hc, fun d => ?_, hz, ?_, ?_⟩
  · have h := value_add_slope_le (P := edgeRows δ) hy0 d
    rw [hs, hv, zero_dotProduct] at h
    linarith
  · rw [clamp_eq_self hy]
    rintro ⟨y, hm, h⟩
    rcases List.mem_cons.1 hm with rfl | hm
    · exact hn h
    have h0 := hy.of_zero_or_eq
      (y' := ⟨![τ], fun i => if (edgeRows δ).cI i < 0 then 0 else (![1, 1] : Fin 2 → ℝ) i⟩)
      (fun _ => Or.inr rfl) fun _ => ite_eq_or_eq _ _ _
    rcases List.mem_cons.1 hm with rfl | hm
    · exact hz _ h0 (ite_eq_left hc) h
    obtain ⟨s, -, rfl⟩ := List.mem_map.1 hm
    exact hz _ (dropSmall_valid h0 s) (by simp [dropSmall, hc]) h
  · rintro ⟨s, hs1, h1, h2⟩
    refine ⟨hx, dropSmall s ⟨![τ], ![1, 1]⟩, ?_, ?_⟩
    · rw [clamp_eq_self hy]
      exact List.mem_cons_of_mem _ (List.mem_map.2 ⟨s, hs1, rfl⟩)
    · have hy' : dropSmall s ⟨![τ], ![1, 1]⟩ = (⟨0, ![1, 1]⟩ : RowMult (Fin 1) (Fin 2)) := by
        ext i <;> fin_cases i <;> simp [dropSmall, ha, h1, h2]
      rw [hy']
      refine ⟨by rw [hθ]; exact one_pos, ?_⟩
      simp only [lowerC, hs, hv, hθ, Pi.zero_apply, abs_zero, zero_mul, Finset.sum_const_zero]
      linarith

/-- The inequality row `1 + z² ≤ 0` at `z = s`, without bounds. -/
def squareRows (s : ℝ) : Rows (Fin 1) (Fin 0) (Fin 1) :=
  { cE := 0, cI := ![1 + s ^ 2], JE := 0, JI := !![2 * s], x := ![s]
    lo := fun _ => none, hi := fun _ => none }

/-- **Why `B` is taken at other points too** (RULE-LEVEL: about the choice of the radii). The row
has no solution. With `B = |J|` from `z = s` alone the rule rejects for every `s > 0`, however
small, and every list of thresholds. With the entry `1`, seen at another point, it accepts for
`s ≤ 1/200` with `X = 1` and `ε = 1/100`. -/
theorem square_row {s : ℝ} (hs : 0 < s) (ts : List ℝ) :
    (∀ X : ℝ, ∀ ε < 1, ¬ Verdict ts (squareRows s) X (absMat (squareRows s).JE)
      (absMat (squareRows s).JI) ε ⟨0, ![1]⟩) ∧
    (s ≤ 1 / 200 → Verdict ts (squareRows s) 1 0 !![1] (1 / 100) ⟨0, ![1]⟩) := by
  have hp : 0 < 1 + s ^ 2 := by positivity
  have hθ : (squareRows s).theta = 1 + s ^ 2 := by simp [Rows.theta, viol, squareRows, hp.le]
  have hy : (⟨0, ![1]⟩ : RowMult (Fin 0) (Fin 1)).Valid := by
    constructor <;> intro i <;> first | exact i.elim0 | simp
  have hx : (squareRows s).InBox (squareRows s).x := fun j => ⟨inLo_none _, inHi_none _⟩
  have hs' : slope (squareRows s) ⟨0, ![1]⟩ = fun _ => 2 * s := by
    funext j; fin_cases j; simp [slope, squareRows]
  have hr : ∀ t j, room (squareRows s) t j = none := fun t j => by simp [room, squareRows]
  have h2 : |2 * s| = 2 * s := abs_of_pos (by linarith)
  have hk : kappa (absMat (squareRows s).JE) (absMat (squareRows s).JI) ⟨0, ![1]⟩ 0 = 2 * s := by
    simp [kappa, absMat, squareRows, abs_of_pos hs]
  refine ⟨fun X ε hε => ?_, fun hs1 => ?_⟩
  · exact not_verdict_of_kappa_le ts X hy (fun i => i.elim0) (fun i => Or.inr (by simp)) hε
      (j := 0) (hr _ _) (by rw [hk]; linarith) (by rw [hk, hs', h2])
  · refine ⟨hx, ⟨0, ![1]⟩, by rw [clamp_eq_self hy]; exact List.mem_cons_self, ?_⟩
    have hv : value (squareRows s) ⟨0, ![1]⟩ = 1 + s ^ 2 := by simp [value, squareRows]
    have hD : radius (squareRows s) 1 0 !![1] ⟨0, ![1]⟩ = fun _ => 1 + s ^ 2 := by
      funext j; fin_cases j
      simp [radius, kappa, hθ, sq_nonneg]
    refine ⟨by rw [hθ]; exact hp, ?_⟩
    simp only [lowerC, travel, hr, hs', hv, hθ, hD, Option.elim_none, h2, Fin.sum_univ_one]
    nlinarith

/-- A convex row with slope `−1` for `z < 0` and slope `−1/1000` for `z > 0`. -/
noncomputable def kinkRow (z : ℝ) : ℝ := max (1 - z) (1 - z / 1000)

/-- `kinkRow` as an inequality row at `z = 1`, without bounds. -/
noncomputable def kinkRows : Rows (Fin 1) (Fin 0) (Fin 1) :=
  { cE := 0, cI := ![kinkRow 1], JE := 0, JI := !![-1 / 1000], x := ![1]
    lo := fun _ => none, hi := fun _ => none }

/-- **An entry seen at another point can make the radius too short** (RULE-LEVEL: about the choice
of the radii, with no claim about a run of the solver). The row is convex and differentiable at
both points used: slope `−1/1000` at `z = 1` and `−1` at `z = −1`. With the entry `1` of the
second point the rule accepts for `X = 1` and `ε = 1/100`, although `z = 1000` satisfies the
row. -/
theorem other_point_accepted (ts : List ℝ) :
    ConvexOn ℝ Set.univ kinkRow ∧ HasDerivAt kinkRow (-1 / 1000) 1 ∧ HasDerivAt kinkRow (-1) (-1) ∧
    kinkRow 1000 = 0 ∧ Verdict ts kinkRows 1 0 !![1] (1 / 100) ⟨0, ![1]⟩ := by
  have hv0 : kinkRow 1 = 999 / 1000 := by norm_num [kinkRow]
  have hθ : kinkRows.theta = 999 / 1000 := by
    simp [Rows.theta, viol, kinkRows, hv0]; norm_num
  have hy : (⟨0, ![1]⟩ : RowMult (Fin 0) (Fin 1)).Valid := by
    constructor <;> intro i <;> first | exact i.elim0 | simp
  have haff : ∀ a : ℝ, ConvexOn ℝ Set.univ fun z : ℝ => 1 - z * a := fun a =>
    ⟨convex_univ, fun x _ z _ s t _ _ hst => by
      simp only [smul_eq_mul]
      exact le_of_eq (by linear_combination -hst)⟩
  refine ⟨?_, ?_, ?_, by norm_num [kinkRow], fun j => ⟨inLo_none _, inHi_none _⟩, ⟨0, ![1]⟩,
    by rw [clamp_eq_self hy]; exact List.mem_cons_self, by rw [hθ]; norm_num, ?_⟩
  · have h := (haff 1).sup (haff (1 / 1000))
    refine h.congr fun z _ => ?_
    simp [kinkRow, div_eq_mul_inv]
  · have h : HasDerivAt (fun z : ℝ => 1 - z / 1000) (-1 / 1000) 1 := by
      simpa [neg_div] using ((hasDerivAt_id (1 : ℝ)).div_const 1000).const_sub 1
    refine h.congr_of_eventuallyEq ?_
    filter_upwards [lt_mem_nhds (zero_lt_one : (0 : ℝ) < 1)] with z hz
    exact max_eq_right (by linarith)
  · have h : HasDerivAt (fun z : ℝ => 1 - z) (-1) (-1) := by
      simpa using (hasDerivAt_id (-1 : ℝ)).const_sub 1
    refine h.congr_of_eventuallyEq ?_
    filter_upwards [gt_mem_nhds (by norm_num : (-1 : ℝ) < 0)] with z hz
    exact max_eq_left (by linarith)
  · have hs : slope kinkRows ⟨0, ![1]⟩ = fun _ => -1 / 1000 := by
      funext j; fin_cases j; simp [slope, kinkRows]
    have hv : value kinkRows ⟨0, ![1]⟩ = 999 / 1000 := by simp [value, kinkRows, hv0]
    have hr : ∀ t j, room kinkRows t j = none := fun t j => by simp [room, kinkRows]
    have hD : radius kinkRows 1 0 !![1] ⟨0, ![1]⟩ = fun _ => 1 := by
      funext j; fin_cases j
      simp [radius, kappa, hθ]; norm_num
    simp only [lowerC, travel, hr, hs, hv, hθ, hD, Option.elim_none, Fin.sum_univ_one]
    norm_num

/-- The equality rows `1 + u + v = 0` and `1 − u − (1 − q) v = 0` at `0`, without bounds. -/
def parRows (q : ℝ) : Rows (Fin 2) (Fin 2) (Fin 0) :=
  { cE := ![1, 1], cI := 0, JE := !![1, 1; -1, -(1 - q)], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **The rule accepts nearly parallel rows that have a common solution** (RULE-LEVEL: about the
choice of the radii, with no claim about a run of the solver). The terms `1` and `−(1 − q)` cancel
up to the slope `q`. For `0 < q ≤ 1/100` and `X ≤ 1` the rule accepts with `ε = 1/100`, although
`(2/q − 1, −2/q)` satisfies both rows. -/
theorem parallel_rows_accepted {q X : ℝ} (hq : 0 < q) (hq1 : q ≤ 1 / 100) (hX : X ≤ 1)
    (ts : List ℝ) :
    (parRows q).linViol ![2 / q - 1, -(2 / q)] = 0 ∧
    Verdict ts (parRows q) X (absMat (parRows q).JE) (absMat (parRows q).JI) (1 / 100)
      ⟨![1, 1], 0⟩ := by
  have hθ : (parRows q).theta = 2 := by simp [Rows.theta, viol, parRows]; norm_num
  have hy : (⟨![1, 1], 0⟩ : RowMult (Fin 2) (Fin 0)).Valid := by
    constructor <;> intro i <;> first | exact i.elim0 | (fin_cases i <;> simp)
  have hs : slope (parRows q) ⟨![1, 1], 0⟩ = ![0, q] := by
    funext j; fin_cases j <;> simp [slope, parRows]
  have hv : value (parRows q) ⟨![1, 1], 0⟩ = 2 := by simp [value, parRows]; norm_num
  have hr : ∀ t j, room (parRows q) t j = none := fun t j => by simp [room, parRows]
  have hk : kappa (absMat (parRows q).JE) (absMat (parRows q).JI) ⟨![1, 1], 0⟩ 1 = 2 - q := by
    have h : |1 - q| = 1 - q := abs_of_nonneg (by linarith)
    have h' : |q - 1| = 1 - q := by rw [abs_sub_comm, h]
    simp [kappa, absMat, parRows, Fin.sum_univ_two, h']
    ring
  refine ⟨?_, fun j => ⟨inLo_none _, inHi_none _⟩, ⟨![1, 1], 0⟩,
    by rw [clamp_eq_self hy]; exact List.mem_cons_self, by rw [hθ]; norm_num, ?_⟩
  · have h1 : 1 + (2 / q - 1 + -(2 / q)) = 0 := by ring
    have h2 : 1 + (1 - 2 / q + -(2 / q * (q - 1))) = 0 := by field_simp; ring
    simp [Rows.linViol, viol, parRows, vecHead, vecTail, h1, h2]
  · have hD : radius (parRows q) X (absMat (parRows q).JE) (absMat (parRows q).JI)
        ⟨![1, 1], 0⟩ 1 ≤ 101 / 100 := by
      rw [radius, hk, hθ]
      refine max_le (by linarith) ?_
      rw [div_le_iff₀ (by linarith)]
      linarith
    simp only [lowerC, travel, hr, hs, hv, hθ, Option.elim_none, Fin.sum_univ_two, cons_val_zero,
      cons_val_one, abs_zero, zero_mul, abs_of_pos hq]
    nlinarith

/-- **The rule does not limit the slope of the violation** (RULE-LEVEL: about the certificate). It
accepts `slopeRows` for every `X` and every `B`, although the violation falls there with slope
`−1` (`small_ratio_slope`): `t = 0`, so no radius matters. -/
theorem slopeRows_accepted (ts : List ℝ) (X : ℝ) (BE : Matrix (Fin 2) (Fin 1) ℝ)
    (BI : Matrix (Fin 0) (Fin 1) ℝ) :
    Verdict ts slopeRows X BE BI (1 / 100) ⟨slopeMult.yE, slopeMult.yI⟩ := by
  have hy : (⟨slopeMult.yE, slopeMult.yI⟩ : RowMult (Fin 2) (Fin 0)).Valid := by
    constructor <;> intro i <;> first | exact i.elim0 | (fin_cases i <;> simp [slopeMult])
  have hθ : slopeRows.theta = 1001 / 1000 := by
    simp [Rows.theta, viol, slopeRows]; norm_num
  have hs : slope slopeRows ⟨slopeMult.yE, slopeMult.yI⟩ = 0 := by
    funext j; fin_cases j; simp [slope, slopeRows, slopeMult]
  have hv : value slopeRows ⟨slopeMult.yE, slopeMult.yI⟩ = 1 := by
    simp [value, slopeRows, slopeMult]
  refine ⟨fun j => ⟨inLo_none _, inHi_none _⟩, _,
    by rw [clamp_eq_self hy]; exact List.mem_cons_self, by rw [hθ]; norm_num, ?_⟩
  simp only [lowerC, hs, hv, hθ, Pi.zero_apply, abs_zero, zero_mul, Finset.sum_const_zero]
  norm_num

/-- The row `1 − z²` of one variable. -/
def capRow (z : ℝ) : ℝ := 1 - z ^ 2

/-- `capRow` as an equality row at `z = 0`, without bounds. -/
def capRows : Rows (Fin 1) (Fin 1) (Fin 0) :=
  { cE := ![1], cI := 0, JE := !![0], JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- **A feasible point within the radius** (RULE-LEVEL: about the rule outside its convex scope,
with no claim about a run of the solver). At `z = 0` the row `1 − z² = 0` has the value `1` and
the slope `0`, so the rule accepts for every `X`, every `B` and every `ε ≥ 0`. (`z = 0` is a local
maximum of `|1 − z²|`; not proved here.) `z = 1` satisfies the row, and for `X ≥ 1` it lies within
the radius. `Accepts.not_feasible` does not apply: the row is not affine. -/
theorem cap_row_accepted (ts : List ℝ) :
    capRow 0 = capRows.cE 0 ∧ HasDerivAt capRow (capRows.JE 0 0) 0 ∧ capRow 1 = 0 ∧
    (∀ (X : ℝ) (BE : Matrix (Fin 1) (Fin 1) ℝ) (BI : Matrix (Fin 0) (Fin 1) ℝ), ∀ ε, 0 ≤ ε →
      Verdict ts capRows X BE BI ε ⟨![1], 0⟩) ∧
    ∀ (X : ℝ) (BE : Matrix (Fin 1) (Fin 1) ℝ) (BI : Matrix (Fin 0) (Fin 1) ℝ), 1 ≤ X →
      1 ≤ radius capRows X BE BI ⟨![1], 0⟩ 0 := by
  have hθ : capRows.theta = 1 := by simp [Rows.theta, viol, capRows]
  have hy : (⟨![1], 0⟩ : RowMult (Fin 1) (Fin 0)).Valid := by
    constructor <;> intro i <;> first | exact i.elim0 | simp
  have hs : slope capRows ⟨![1], 0⟩ = 0 := by
    funext j; fin_cases j; simp [slope, capRows]
  have hv : value capRows ⟨![1], 0⟩ = 1 := by simp [value, capRows]
  refine ⟨by simp [capRow, capRows], ?_, by norm_num [capRow],
    fun X BE BI ε hε => ⟨fun j => ⟨inLo_none _, inHi_none _⟩, _,
      by rw [clamp_eq_self hy]; exact List.mem_cons_self, by rw [hθ]; exact one_pos, ?_⟩,
    fun X BE BI hX => hX.trans (le_max_left _ _)⟩
  · have h := ((hasDerivAt_id (0 : ℝ)).pow 2).const_sub 1
    simp only [id_eq, Nat.cast_ofNat, Nat.add_one_sub_one, pow_one, mul_zero, zero_mul,
      neg_zero] at h
    exact h
  · simp only [lowerC, hs, hv, hθ, Pi.zero_apply, abs_zero, zero_mul, Finset.sum_const_zero]
    linarith

/-- The rows `1 + d₀ + d₂ = 0` and `1 − (199/200)(d₀ + d₂) ≤ 0` at `0`, with `−1/2 ≤ d₂ ≤ 1`.
Column `1` is empty. -/
noncomputable def okRows : Rows (Fin 3) (Fin 1) (Fin 1) :=
  { cE := ![1], cI := ![1], JE := !![1, 0, 1], JI := !![-199 / 200, 0, -199 / 200], x := 0
    lo := ![none, none, some (-1 / 2)], hi := ![none, none, some 1] }

/-- **An instance in which the rule accepts**, with both kinds of rows and three kinds of columns:
`D = θ / κ = 400/399` and no bound in column `0`, an empty column `1`, and the lower bound nearer
than the radius in column `2`. Not exercised: `t_j < 0`, `x` on a bound, a bound beyond the radius,
`D_j = X` with `t_j ≠ 0`, entries of `B` above `|J|`, and the later members of the ladder. -/
theorem rule_example (ts : List ℝ) :
    slope okRows ⟨![1], ![1]⟩ = ![1 / 200, 0, 1 / 200] ∧
    (∀ j, travel okRows ⟨![1], ![1]⟩ (radius okRows 1 (absMat okRows.JE) (absMat okRows.JI)
      ⟨![1], ![1]⟩) j = ![400 / 399, 1, 1 / 2] j) ∧
    Verdict ts okRows 1 (absMat okRows.JE) (absMat okRows.JI) (1 / 100) ⟨![1], ![1]⟩ := by
  have hθ : okRows.theta = 2 := by simp [Rows.theta, viol, okRows]; norm_num
  have hy : (⟨![1], ![1]⟩ : RowMult (Fin 1) (Fin 1)).Valid := by
    constructor <;> intro i <;> simp
  have hs : slope okRows ⟨![1], ![1]⟩ = ![1 / 200, 0, 1 / 200] := by
    funext j; fin_cases j <;> simp [slope, okRows] <;> norm_num
  have hv : value okRows ⟨![1], ![1]⟩ = 2 := by simp [value, okRows]; norm_num
  have hk : kappa (absMat okRows.JE) (absMat okRows.JI) ⟨![1], ![1]⟩
      = ![399 / 200, 0, 399 / 200] := by
    funext j; fin_cases j <;> norm_num [kappa, absMat, okRows, abs_div]
  have hD : radius okRows 1 (absMat okRows.JE) (absMat okRows.JI) ⟨![1], ![1]⟩
      = ![400 / 399, 1, 400 / 399] := by
    funext j; rw [radius, hk, hθ]
    fin_cases j <;> norm_num
  have ht : ∀ j, travel okRows ⟨![1], ![1]⟩ (radius okRows 1 (absMat okRows.JE) (absMat okRows.JI)
      ⟨![1], ![1]⟩) j = ![400 / 399, 1, 1 / 2] j := by
    intro j; rw [travel, hD, hs]
    fin_cases j <;> norm_num [room, okRows]
  refine ⟨hs, ht, fun j => ?_, _, by rw [clamp_eq_self hy]; exact List.mem_cons_self,
    by rw [hθ]; norm_num, ?_⟩
  · fin_cases j
    · exact ⟨inLo_none _, inHi_none _⟩
    · exact ⟨inLo_none _, inHi_none _⟩
    · exact ⟨fun a ha => by cases ha; norm_num [okRows], fun a ha => by cases ha; norm_num [okRows]⟩
  · rw [lowerC, hv, hθ, Finset.sum_congr rfl fun j _ => by rw [ht j], hs]
    norm_num [Fin.sum_univ_three]

/-! ### Instances for the test in rounded arithmetic -/

/-- The rows `1 + d₀ + d₁ / 10⁶ = 0` and `1 − (199/200) d₀ ≤ 0` at `0`, with `−1 ≤ d₁ ≤ 2`. Column
`2` is empty. -/
noncomputable def roundRows : Rows (Fin 3) (Fin 1) (Fin 1) :=
  { cE := ![1], cI := ![1], JE := !![1, 1 / 10 ^ 6, 0], JI := !![-199 / 200, 0, 0], x := 0
    lo := ![none, some (-1), none], hi := ![none, some 2, none] }

/-- Numbers as a rounded evaluation could produce them for `roundRows` with `y = (1, 1)`, `X = 1`,
`B = |J|` and `ε = 1/100`; the errors are made much larger than those of binary64. -/
noncomputable def roundTest : RoundedTest (Fin 3) :=
  { isZero := fun a => a = 0
    used := {0, 1}
    thetaDn := 1999 / 1000
    thetaUp := 2001 / 1000
    valueDn := 1999 / 1000
    tLo := ![4 / 1000, -1 / 1000, 0]
    tHi := ![6 / 1000, 1 / 1000, 0]
    T := ![6 / 1000, 1 / 1000, 0]
    belowUp := ![⊤, ((1001 / 1000 : ℝ) : WithTop ℝ), ⊤]
    aboveUp := ![⊤, ((2001 / 1000 : ℝ) : WithTop ℝ), ⊤]
    roomUp := ![⊤, ((2001 / 1000 : ℝ) : WithTop ℝ), ⊤]
    kappaDn := ![199 / 100, 0, 0]
    D := ![((101 / 100 : ℝ) : WithTop ℝ), ⊤, ⊤]
    m := ![((101 / 100 : ℝ) : WithTop ℝ), ((2001 / 1000 : ℝ) : WithTop ℝ), ⊤]
    travelUp := 11 / 1000
    lowerDn := 1988 / 1000
    gapUp := 13 / 1000
    limitDn := 19 / 1000 }

/-- **The obligations can be met, and the test can pass**, with a finite radius above the exact one
in column `0`, an infinite one in column `1`, and a skipped column `2` (RULE-LEVEL: about the test,
not about a run of the solver). In column `1` the exact `κ` is positive and only its lower sum is
`0`, `t` is not `0` while the interval contains `0`, and both bounds are finite. Not exercised:
`t_j < 0`, `x` on a bound, `D_j = X`, and entries of `B` above `|J|`. -/
theorem rounded_example :
    roundTest.Sound roundRows 1 (absMat roundRows.JE) (absMat roundRows.JI) (1 / 100)
      ⟨![1], ![1]⟩ ∧ roundTest.Pass ∧ roundTest.D 1 = ⊤ ∧
    0 < kappa (absMat roundRows.JE) (absMat roundRows.JI) ⟨![1], ![1]⟩ 1 ∧
    slope roundRows ⟨![1], ![1]⟩ 1 ≠ 0 ∧
    Accepts roundRows 1 (absMat roundRows.JE) (absMat roundRows.JI) (1 / 100) ⟨![1], ![1]⟩ := by
  have hθ : roundRows.theta = 2 := by simp [Rows.theta, viol, roundRows]; norm_num
  have hs0 : slope roundRows ⟨![1], ![1]⟩ 0 = 1 / 200 := by simp [slope, roundRows]; norm_num
  have hs1 : slope roundRows ⟨![1], ![1]⟩ 1 = 1 / 10 ^ 6 := by simp [slope, roundRows]
  have hv : value roundRows ⟨![1], ![1]⟩ = 2 := by simp [value, roundRows]; norm_num
  have hk0 : kappa (absMat roundRows.JE) (absMat roundRows.JI) ⟨![1], ![1]⟩ 0 = 399 / 200 := by
    norm_num [kappa, absMat, roundRows, abs_div]
  have hk1 : kappa (absMat roundRows.JE) (absMat roundRows.JI) ⟨![1], ![1]⟩ 1 = 1 / 10 ^ 6 := by
    norm_num [kappa, absMat, roundRows, abs_div]
  have hu : ∀ {p : Fin 3 → Prop}, p 0 → p 1 → ∀ j ∈ roundTest.used, p j := fun h0 h1 j hj => by
    rcases Finset.mem_insert.1 hj with rfl | hj
    · exact h0
    · rw [Finset.mem_singleton.1 hj]; exact h1
  have hS : roundTest.Sound roundRows 1 (absMat roundRows.JE) (absMat roundRows.JI) (1 / 100)
      ⟨![1], ![1]⟩ :=
    { x_mem := fun j => by
        fin_cases j
        · exact ⟨inLo_none _, inHi_none _⟩
        · exact ⟨fun a ha => by cases ha; norm_num [roundRows],
            fun a ha => by cases ha; norm_num [roundRows]⟩
        · exact ⟨inLo_none _, inHi_none _⟩
      X_nonneg := zero_le_one
      eps_nonneg := by norm_num
      theta_bounds := by rw [hθ]; norm_num [roundTest]
      value_bound := by rw [hv]; norm_num [roundTest]
      zero_test := fun _ h => h
      skip_rule := fun j hj => by
        fin_cases j
        · exact absurd (by simp [roundTest]) hj
        · exact absurd (by simp [roundTest]) hj
        · exact ⟨fun i => Or.inr (by fin_cases i; rfl), fun i => Or.inr (by fin_cases i; rfl)⟩
      tLo_le := hu (by rw [hs0]; norm_num [roundTest]) (by rw [hs1]; norm_num [roundTest])
      le_tHi := hu (by rw [hs0]; norm_num [roundTest]) (by rw [hs1]; norm_num [roundTest])
      abs_le_T := hu (by norm_num [roundTest, abs_div]) (by norm_num [roundTest, abs_div])
      le_belowUp := hu le_top (WithTop.coe_le_coe.2 (by norm_num [roundRows]))
      le_aboveUp := hu le_top (WithTop.coe_le_coe.2 (by norm_num [roundRows]))
      room_of_nonneg := hu (fun _ => le_top) fun _ => WithTop.coe_le_coe.2 (by norm_num)
      room_of_nonpos := hu (fun _ => le_top) fun _ => le_rfl
      kappaDn_le := hu (by rw [hk0]; norm_num [roundTest]) (by rw [hk1]; norm_num [roundTest])
      X_le_D := hu (fun _ => WithTop.coe_le_coe.2 (by norm_num)) fun _ => le_top
      quot_le_D := hu (fun _ => WithTop.coe_le_coe.2 (by norm_num [roundTest])) fun _ => le_top
      D_eq_top := hu (fun h => absurd (by norm_num [roundTest]) h) fun _ => rfl
      m_eq := hu (min_eq_left le_top).symm (min_eq_right le_top).symm
      m_ne_top := hu WithTop.coe_ne_top WithTop.coe_ne_top
      sum_bound := by
        rw [show roundTest.used = {0, 1} from rfl, Finset.sum_pair (by decide)]
        refine ⟨(?_ : 6 / 1000 * (101 / 100) + 1 / 1000 * (2001 / 1000) ≤ (11 / 1000 : ℝ)), ?_⟩ <;>
          norm_num [roundTest]
      compare_bound := by norm_num [roundTest] }
  have hp : roundTest.Pass := by norm_num [RoundedTest.Pass, roundTest]
  exact ⟨hS, hp, rfl, by rw [hk1]; norm_num, by rw [hs1]; norm_num, hS.accepts hp⟩

/-- The rows `1 + d = 0` and `1 − d / 2 = 0` at `0`, without bounds. With `y = (1, 1)`, `B = |J|`
and `X = 1`: `θ = 2`, `t = 1/2`, `κ = 3/2`, and the radius of the rule is `4/3`. -/
noncomputable def downRows : Rows (Fin 1) (Fin 2) (Fin 0) :=
  { cE := ![1, 1], cI := 0, JE := !![1; -1 / 2], JI := 0, x := 0
    lo := fun _ => none, hi := fun _ => none }

/-- **A radius rounded DOWN is not enough** (LOGICAL COUNTERMODEL: it shows that `quot_le_D` is
needed; `ε` is chosen after the error). For every `D` below the exact radius `4/3`, however near,
the comparison with `D` passes for the threshold `ε = D / 4`, in exact arithmetic otherwise, while
`Accepts` is false, and so is `|t| ≤ ε κ`, which `Accepts` implies in a column without bounds.
Radii `≤ 0` also satisfy the hypothesis; they are degenerate, and the instances just below the
exact radius are the ones that matter. -/
theorem radius_down_countermodel {D : ℝ} (hD : D < 4 / 3) :
    radius downRows 1 (absMat downRows.JE) (absMat downRows.JI) ⟨![1, 1], 0⟩ 0 = 4 / 3 ∧
    downRows.theta - lowerC downRows ⟨![1, 1], 0⟩ (fun _ => D) ≤ D / 4 * downRows.theta ∧
    ¬ Accepts downRows 1 (absMat downRows.JE) (absMat downRows.JI) (D / 4) ⟨![1, 1], 0⟩ ∧
    ¬ |slope downRows ⟨![1, 1], 0⟩ 0|
      ≤ D / 4 * kappa (absMat downRows.JE) (absMat downRows.JI) ⟨![1, 1], 0⟩ 0 := by
  have hθ : downRows.theta = 2 := by simp [Rows.theta, viol, downRows]; norm_num
  have hs : slope downRows ⟨![1, 1], 0⟩ 0 = 1 / 2 := by simp [slope, downRows]; norm_num
  have hv : value downRows ⟨![1, 1], 0⟩ = 2 := by simp [value, downRows]; norm_num
  have hk : kappa (absMat downRows.JE) (absMat downRows.JI) ⟨![1, 1], 0⟩ 0 = 3 / 2 := by
    norm_num [kappa, absMat, downRows, abs_div]
  have hr : radius downRows 1 (absMat downRows.JE) (absMat downRows.JI) ⟨![1, 1], 0⟩ 0 = 4 / 3 := by
    rw [radius, hk, hθ]; norm_num
  have hL : ∀ D' : Fin 1 → ℝ, lowerC downRows ⟨![1, 1], 0⟩ D' = 2 - 1 / 2 * D' 0 := fun D' => by
    have ht : travel downRows ⟨![1, 1], 0⟩ D' 0 = D' 0 := by simp [travel, room, downRows]
    rw [lowerC, Fin.sum_univ_one, hv, hs, ht]; norm_num
  refine ⟨hr, ?_, fun h => ?_, ?_⟩
  · rw [hL, hθ]; linarith
  · have h1 := h.2
    rw [hL, hr, hθ] at h1
    linarith
  · rw [hs, hk, abs_of_pos (by norm_num)]
    intro h
    linarith

end QpKernelProofs.RestoRadius
