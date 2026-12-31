import QpKernelProofs.RestoRadius

/-!
# Curvature of the rows in the l1 violation certificate

`RestoRadius` bounds the linearised violation from below, with the slope `t = Jᵀy`. For the
violation of nonlinear rows it needs affine equality rows and convex inequality rows. Here second
derivatives take the place of that condition. `H = Σ_i y_i ∇²c_i` is the Hessian of the rows
ALONE: no objective, no proximal term, no barrier term, no inertia correction, no quasi-Newton
approximation. For a step `d`

  `viol c(x + d) ≥ yᵀc + tᵀd + dᵀH d / 2 − R`,

where `c`, `t` and `H` belong to the rows as the solver scales them and to the same `y`, and `R`
bounds the remainder for this step. A statement about all steps needs one `R` for all of them. For
quadratic rows `R = 0` (`quadratic_rows`). For other rows the bound `R` is an explicit hypothesis;
this file gives no way to find it. No solver procedure uses this bound.

If `H − diag m` is positive semidefinite, the right side splits into columns:

* `viol_ge_of_cost`: the general form. `m` may have any sign, and `cost_j` is any bound of the
  loss `−(t_j d_j + m_j d_j² / 2)` over the steps considered.
* `m_j ≥ 0` (`loss_le_curvCost`, `viol_ge_curvLower`): the loss is at most `curvCost`, the maximum
  of `|t_j| s − m_j s² / 2` over `0 ≤ s ≤ min(D_j, room_j)` (`curvCost_isGreatest`). Only the
  bound on one side counts. Without a radius it is `t² / (2 m)` for `m > 0` (`curvCost_free`, and
  `loss_le_free` for a step); for `m = 0` and `t ≠ 0` there is no bound (`linear_cost_unbounded`).
* `m_j < 0` (`neg_curvature_cost`): the loss is largest at an end of the interval of steps. The
  column needs a finite step on both sides, from the radius or a bound, also where `t_j = 0`: the
  loss is not bounded otherwise (a remark, not a theorem here).
* `posSemidef_sub_diagonal`: for symmetric `H`, a choice of `m` from its rows (diagonal
  dominance).

## When `H` is not positive semidefinite

`H − diag m` positive semidefinite with `m ≥ 0` makes `H` positive semidefinite
(`posSemidef_of_sub_diagonal`). So an `H` that is not positive semidefinite admits NO `m ≥ 0`:
neither `m = 0`, the closed form of `RestoRadius`, nor any other. If the check of `H` fails and no
`m` with negative entries is used, only the first-order statement of `RestoRadius` about the
linearised violation holds, and a verdict must not be called valid to second order. If the check
passes, "to second order at this point" means the bound above, with `H` at `x` and up to `R`.
`cap_not_covered` is an example: the first-order rule accepts, and a feasible point lies within
the radius.

## What is not proved

How to choose `m`, `R` or the radii; that a point rejected by the first-order rule is accepted
here; anything about rounding, in particular in the check that `H − diag m` is positive
semidefinite.
-/

namespace QpKernelProofs.RestoCurvature

open Matrix Finset RestoCertificate RestoRadius

variable {ι κE κI : Type*}

/-! ### The cost of one column -/

/-- The largest value of `|t| s − m s² / 2` for `0 ≤ s ≤ ρ`, for `m ≥ 0`. -/
noncomputable def curvCost (t m ρ : ℝ) : ℝ :=
  if |t| ≤ m * ρ then t ^ 2 / (2 * m) else |t| * ρ - m * ρ ^ 2 / 2

/-- `|t| s − m s² / 2` at `s = |t| / m`. -/
theorem loss_at_vertex {t m : ℝ} (hm : 0 < m) :
    |t| * (|t| / m) - m * (|t| / m) ^ 2 / 2 = t ^ 2 / (2 * m) := by
  rw [← sq_abs t]
  field_simp
  ring

/-- `|t| s − m s² / 2 ≤ t² / (2 m)` for every `s`. -/
theorem loss_le_vertex {t m : ℝ} (hm : 0 < m) (s : ℝ) :
    |t| * s - m * s ^ 2 / 2 ≤ t ^ 2 / (2 * m) := by
  rw [le_div_iff₀ (by linarith), ← sq_abs t]
  nlinarith [sq_nonneg (|t| - m * s)]

/-- **The cost formula**, for `m ≥ 0` and `ρ ≥ 0`: the maximum, and it is attained. (`m = 0` and
`t = 0` gives `0`.) -/
theorem curvCost_isGreatest {t m ρ : ℝ} (hm : 0 ≤ m) (hρ : 0 ≤ ρ) :
    IsGreatest ((fun s => |t| * s - m * s ^ 2 / 2) '' Set.Icc 0 ρ) (curvCost t m ρ) := by
  have h0 := abs_nonneg t
  by_cases h : |t| ≤ m * ρ
  · rcases hm.eq_or_lt with rfl | hpos
    · have ht : |t| = 0 := le_antisymm (by simpa using h) h0
      have ht' := abs_eq_zero.1 ht
      refine ⟨⟨0, ⟨le_rfl, hρ⟩, by simp [curvCost, ht']⟩, ?_⟩
      rintro _ ⟨s, _, rfl⟩
      simp [curvCost, ht']
    · have hc : curvCost t m ρ = t ^ 2 / (2 * m) := ite_eq_left h
      rw [hc]
      exact ⟨⟨|t| / m, ⟨by positivity, by rwa [div_le_iff₀ hpos, mul_comm]⟩,
        loss_at_vertex hpos⟩, by rintro _ ⟨s, _, rfl⟩; exact loss_le_vertex hpos s⟩
  · have hc : curvCost t m ρ = |t| * ρ - m * ρ ^ 2 / 2 := ite_eq_right h
    rw [hc]
    refine ⟨⟨ρ, ⟨hρ, le_rfl⟩, rfl⟩, ?_⟩
    rintro _ ⟨s, ⟨hs0, hs1⟩, rfl⟩
    have h1 := not_le.1 h
    have h2 : 0 ≤ (ρ - s) * (|t| - m * ρ) := mul_nonneg (by linarith) (by linarith)
    have h3 : 0 ≤ m * (ρ - s) ^ 2 := mul_nonneg hm (sq_nonneg _)
    show |t| * s - m * s ^ 2 / 2 ≤ |t| * ρ - m * ρ ^ 2 / 2
    nlinarith

/-- **Without a radius, `m > 0`**: the maximum over all `s ≥ 0` is `t² / (2 m)`. -/
theorem curvCost_free {t m : ℝ} (hm : 0 < m) :
    IsGreatest ((fun s => |t| * s - m * s ^ 2 / 2) '' Set.Ici 0) (t ^ 2 / (2 * m)) := by
  refine ⟨⟨|t| / m, by have := abs_nonneg t; exact div_nonneg this hm.le, loss_at_vertex hm⟩, ?_⟩
  rintro _ ⟨s, _, rfl⟩
  exact loss_le_vertex hm s

/-- The loss of any step is at most `t² / (2 m)` for `m > 0`: a `cost_j` for `viol_ge_of_cost` that
needs no radius and no bound. -/
theorem loss_le_free {t m : ℝ} (hm : 0 < m) (s : ℝ) :
    -(t * s + m * s ^ 2 / 2) ≤ t ^ 2 / (2 * m) := by
  have h := loss_le_vertex (t := t) hm |s|
  rw [sq_abs, ← abs_mul] at h
  linarith [neg_abs_le (t * s)]

/-- **Without a radius, `m = 0`**: there is no bound unless `t = 0`. -/
theorem linear_cost_unbounded {t : ℝ} (ht : t ≠ 0) :
    ¬ BddAbove ((fun s => |t| * s - 0 * s ^ 2 / 2) '' Set.Ici 0) := by
  rintro ⟨B, hB⟩
  have hpos := abs_pos.2 ht
  have h := hB ⟨(|B| + 1) / |t|, div_nonneg (by positivity) hpos.le, rfl⟩
  simp only [zero_mul, zero_div, sub_zero] at h
  rw [mul_div_cancel₀ _ hpos.ne'] at h
  linarith [le_abs_self B]

/-- For `m = 0` the cost is that of the closed form, `|t| ρ`. -/
theorem curvCost_zero (t ρ : ℝ) : curvCost t 0 ρ = |t| * ρ := by
  rw [curvCost]
  split_ifs with h
  · have ht : |t| = 0 := le_antisymm (by simpa using h) (abs_nonneg t)
    simp [abs_eq_zero.1 ht]
  · ring

/-- Curvature never raises the cost of a column, and the cost is not negative. -/
theorem curvCost_le {t m ρ : ℝ} (hm : 0 ≤ m) (hρ : 0 ≤ ρ) :
    0 ≤ curvCost t m ρ ∧ curvCost t m ρ ≤ |t| * ρ := by
  have h := curvCost_isGreatest (t := t) hm hρ
  refine ⟨h.2 ⟨0, ⟨le_rfl, hρ⟩, by ring⟩, ?_⟩
  obtain ⟨s, ⟨hs0, hs1⟩, hs⟩ := h.1
  rw [← hs]
  have h1 := mul_le_mul_of_nonneg_left hs1 (abs_nonneg t)
  have h2 := mul_nonneg hm (sq_nonneg s)
  show |t| * s - m * s ^ 2 / 2 ≤ |t| * ρ
  linarith

/-- **Negative curvature, both sides.** For `m ≤ 0` and `−a ≤ s ≤ b` the loss is at most the
larger of its values at the two ends. With `m < 0` this holds for `t = 0` too: the slope alone
does not show the loss. -/
theorem neg_curvature_cost {t m a b s : ℝ} (hm : m ≤ 0) (ha : -a ≤ s) (hb : s ≤ b) :
    -(t * s + m * s ^ 2 / 2) ≤ max (t * a - m * a ^ 2 / 2) (-(t * b) - m * b ^ 2 / 2) := by
  have hab : 0 ≤ a + b := by linarith
  rcases le_total (-t - m * (s - a) / 2) 0 with h | h
  · refine le_max_of_le_left ?_
    have h1 := mul_nonneg (by linarith : 0 ≤ s + a) (neg_nonneg.2 h)
    linarith
  · refine le_max_of_le_right ?_
    have h2 := mul_nonneg (neg_nonneg.2 hm) hab
    have h1 := mul_nonneg (by linarith : 0 ≤ b - s) (by linarith : 0 ≤ -t - m * (s + b) / 2)
    linarith

/-! ### The bound -/

section Bound

variable [Fintype ι] [Fintype κE] [Fintype κI] [DecidableEq ι]
variable {P : Rows ι κE κI} {y : RowMult κE κI} {H : Matrix ι ι ℝ} {m D d cost : ι → ℝ} {R : ℝ}
  {vE : κE → ℝ} {vI : κI → ℝ}

/-- `H = Σ_i y_i ∇²c_i`, over the rows only: `HE i`, `HI i` are the Hessians of the rows. -/
def rowHess (HE : κE → Matrix ι ι ℝ) (HI : κI → Matrix ι ι ℝ) (y : RowMult κE κI) : Matrix ι ι ℝ :=
  ∑ i, y.yE i • HE i + ∑ i, y.yI i • HI i

omit [DecidableEq ι] in
/-- One block of rows: the quadratic form of `Σ_i v_i H_i`. -/
theorem dot_sum_smul_mulVec {κ₀ : Type*} [Fintype κ₀] (v : κ₀ → ℝ) (Q : κ₀ → Matrix ι ι ℝ)
    (d : ι → ℝ) :
    d ⬝ᵥ ((∑ i, v i • Q i) *ᵥ d) = ∑ i, v i * (d ⬝ᵥ (Q i *ᵥ d)) := by
  rw [sum_mulVec, dotProduct_sum]
  exact Finset.sum_congr rfl fun i _ => by rw [smul_mulVec, dotProduct_smul, smul_eq_mul]

omit [DecidableEq ι] in
/-- For quadratic rows the expansion is exact (`R = 0`). -/
theorem quadratic_rows (HE : κE → Matrix ι ι ℝ) (HI : κI → Matrix ι ι ℝ)
    (hE : ∀ i, vE i = P.cE i + (P.JE *ᵥ d) i + d ⬝ᵥ (HE i *ᵥ d) / 2)
    (hI : ∀ i, vI i = P.cI i + (P.JI *ᵥ d) i + d ⬝ᵥ (HI i *ᵥ d) / 2) :
    value P y + slope P y ⬝ᵥ d + d ⬝ᵥ (rowHess HE HI y *ᵥ d) / 2 - 0
      ≤ y.yE ⬝ᵥ vE + y.yI ⬝ᵥ vI := by
  have hE' : vE = P.cE + P.JE *ᵥ d + fun i => d ⬝ᵥ (HE i *ᵥ d) / 2 := funext hE
  have hI' : vI = P.cI + P.JI *ᵥ d + fun i => d ⬝ᵥ (HI i *ᵥ d) / 2 := funext hI
  have h := dot_sum_smul_mulVec y.yE HE d
  have h' := dot_sum_smul_mulVec y.yI HI d
  rw [hE', hI', rowHess, add_mulVec, dotProduct_add, h, h']
  have q : y.yE ⬝ᵥ (fun i => d ⬝ᵥ (HE i *ᵥ d) / 2) = (∑ i, y.yE i * (d ⬝ᵥ (HE i *ᵥ d))) / 2 := by
    rw [Finset.sum_div]
    exact Finset.sum_congr rfl fun i _ => (mul_div_assoc _ _ _).symm
  have q' : y.yI ⬝ᵥ (fun i => d ⬝ᵥ (HI i *ᵥ d) / 2) = (∑ i, y.yI i * (d ⬝ᵥ (HI i *ᵥ d))) / 2 := by
    rw [Finset.sum_div]
    exact Finset.sum_congr rfl fun i _ => (mul_div_assoc _ _ _).symm
  rw [dotProduct_add, dotProduct_add, dotProduct_add, dotProduct_add, q, q', value,
    RestoRadius.slope, add_dotProduct, ← dotProduct_mulVec, ← dotProduct_mulVec]
  linarith

/-- **The general form.** `vE, vI` are the values of the rows after the step `d`, and `hrem` is
the expansion with the remainder bound `R`. If `H − diag m` is positive semidefinite and `cost_j`
bounds the loss `−(t_j d_j + m_j d_j² / 2)` of every column, the violation is at least
`yᵀc − Σ_j cost_j − R`. No sign of `m` is assumed. -/
theorem viol_ge_of_cost (hy : y.Valid)
    (hrem : value P y + slope P y ⬝ᵥ d + d ⬝ᵥ (H *ᵥ d) / 2 - R ≤ y.yE ⬝ᵥ vE + y.yI ⬝ᵥ vI)
    (hH : (H - diagonal m).PosSemidef)
    (hcost : ∀ j, -(slope P y j * d j + m j * d j ^ 2 / 2) ≤ cost j) :
    value P y - ∑ j, cost j - R ≤ viol vE vI := by
  have h1 := hH.dotProduct_mulVec_nonneg d
  rw [star_trivial, sub_mulVec, dotProduct_sub] at h1
  have h2 : d ⬝ᵥ (diagonal m *ᵥ d) = ∑ j, m j * d j ^ 2 :=
    Finset.sum_congr rfl fun j _ => by rw [mulVec_diagonal]; ring
  have h3 := Finset.sum_le_sum fun j (_ : j ∈ Finset.univ) => hcost j
  have h4 : ∑ j, -(slope P y j * d j + m j * d j ^ 2 / 2)
      = -(slope P y ⬝ᵥ d) - (∑ j, m j * d j ^ 2) / 2 := by
    rw [Finset.sum_neg_distrib, Finset.sum_add_distrib, Finset.sum_div, dotProduct]
    ring
  have h5 := dot_le_viol hy vE vI
  linarith

omit [Fintype ι] [DecidableEq ι] in
/-- **One column with `m_j ≥ 0`**: the loss of an admissible step is at most `curvCost`. This is the
`cost_j` for such a column in `viol_ge_of_cost`, whatever the signs of the other entries. -/
theorem loss_le_curvCost {j : ι} (hm : 0 ≤ m j) (hx : P.InBox P.x) (hd : P.InBox (P.x + d))
    (hD0 : ∀ j, 0 ≤ D j) (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ D j) :
    -(slope P y j * d j + m j * d j ^ 2 / 2)
      ≤ curvCost (slope P y j) (m j) (travel P y D j) := by
  have htr := travel_nonneg (P := P) (y := y) hx (hD0 j)
  have hG := (curvCost_isGreatest (t := slope P y j) (hm) htr).2
  have hsq := mul_nonneg (hm) (sq_nonneg (d j))
  rcases le_or_gt 0 (slope P y j * d j) with h | h
  · have h0 := (curvCost_le (t := slope P y j) (hm) htr).1
    linarith
  · have hne : slope P y j ≠ 0 := fun h0 => by simp [h0] at h
    have hpos := abs_pos.2 hne
    have h1 : slope P y j * d j = -(|slope P y j| * |d j|) := by
      rw [← abs_mul, abs_of_neg h, neg_neg]
    have h2 : |d j| ≤ travel P y D j := by
      have h3 := neg_travel_le (D := D) hd j (hD j)
      rw [h1] at h3
      exact le_of_mul_le_mul_left (by linarith) hpos
    have h4 := hG ⟨|d j|, ⟨abs_nonneg _, h2⟩, rfl⟩
    simp only [sq_abs] at h4
    rw [h1]
    linarith

/-- **The bound with curvature `m ≥ 0`**, for a step that ends in the box and satisfies
`|d_j| ≤ D_j` where `t_j ≠ 0`; `x` in the box and `D ≥ 0`. `m = 0` gives the closed form of
`RestoRadius`; it is admissible exactly if `H` is positive semidefinite. -/
theorem viol_ge_curvLower (hy : y.Valid)
    (hrem : value P y + slope P y ⬝ᵥ d + d ⬝ᵥ (H *ᵥ d) / 2 - R ≤ y.yE ⬝ᵥ vE + y.yI ⬝ᵥ vI)
    (hH : (H - diagonal m).PosSemidef) (hm : ∀ j, 0 ≤ m j) (hx : P.InBox P.x)
    (hd : P.InBox (P.x + d)) (hD0 : ∀ j, 0 ≤ D j) (hD : ∀ j, slope P y j ≠ 0 → |d j| ≤ D j) :
    value P y - ∑ j, curvCost (slope P y j) (m j) (travel P y D j) - R ≤ viol vE vI :=
  viol_ge_of_cost hy hrem hH fun j => loss_le_curvCost (hm j) hx hd hD0 hD

omit [Fintype ι] [Fintype κE] [Fintype κI] in
/-- **`m ≥ 0` needs `H` positive semidefinite.** An `H` that is not positive semidefinite, such as
an indefinite one, admits no `m ≥ 0` at all. -/
theorem posSemidef_of_sub_diagonal (hH : (H - diagonal m).PosSemidef) (hm : ∀ j, 0 ≤ m j) :
    H.PosSemidef := by
  have h := hH.add (PosSemidef.diagonal (show 0 ≤ m from hm))
  rwa [sub_add_cancel] at h

omit [Fintype κE] [Fintype κI] in
/-- **Diagonal dominance.** For symmetric `H`, every `m_j ≤ H_jj − Σ_{k ≠ j} |H_jk|` makes
`H − diag m` positive semidefinite. The sign of `m_j` is free; `viol_ge_curvLower` needs `m_j ≥ 0`
in addition. -/
theorem posSemidef_sub_diagonal (hs : H.IsSymm)
    (hm : ∀ j, m j ≤ H j j - ∑ k ∈ Finset.univ.erase j, |H j k|) :
    (H - diagonal m).PosSemidef := by
  refine PosSemidef.of_dotProduct_mulVec_nonneg ?_ fun x => ?_
  · rw [IsHermitian, conjTranspose_eq_transpose_of_trivial, transpose_sub, hs.eq,
      diagonal_transpose]
  let a : ι → ι → ℝ := fun j k => if k = j then 0 else |H j k|
  have ha : ∀ j, ∑ k, a j k = ∑ k ∈ Finset.univ.erase j, |H j k| := fun j => by
    rw [← Finset.add_sum_erase _ _ (Finset.mem_univ j)]
    simp only [a, ite_true, zero_add]
    exact Finset.sum_congr rfl fun k hk => ite_eq_right (Finset.ne_of_mem_erase hk)
  have hsymm : ∑ j, ∑ k, a j k * x k ^ 2 = ∑ j, ∑ k, a j k * x j ^ 2 := by
    rw [Finset.sum_comm]
    refine Finset.sum_congr rfl fun j _ => Finset.sum_congr rfl fun k _ => ?_
    simp only [a, eq_comm (a := j), hs.apply j k]
  -- One entry: the products are at least `−|H_jk| (x_j² + x_k²) / 2` off the diagonal.
  have hterm : ∀ j k, (if k = j then H j j * x j ^ 2 else 0) - a j k * (x j ^ 2 + x k ^ 2) / 2
      ≤ x j * (H j k * x k) := fun j k => by
    by_cases h : k = j
    · subst h
      simp only [a, ite_true]
      linarith
    · simp only [a, ite_eq_right h]
      have h1 := neg_abs_le (H j k)
      have h2 := le_abs_self (H j k)
      nlinarith [mul_nonneg (by linarith : 0 ≤ |H j k| + H j k) (sq_nonneg (x j + x k)),
        mul_nonneg (by linarith : 0 ≤ |H j k| - H j k) (sq_nonneg (x j - x k))]
  have hrow : ∀ j, H j j * x j ^ 2 - (∑ k, a j k * x j ^ 2 + ∑ k, a j k * x k ^ 2) / 2
      ≤ x j * (H *ᵥ x) j := fun j => by
    have h1 := Finset.sum_le_sum fun k (_ : k ∈ Finset.univ) => hterm j k
    rw [Finset.sum_sub_distrib, Finset.sum_ite_eq' Finset.univ j, ite_eq_left (Finset.mem_univ j),
      ← Finset.sum_div, ← Finset.mul_sum] at h1
    simp only [mul_add, Finset.sum_add_distrib] at h1
    exact h1
  have hdiag : ∀ j, m j * x j ^ 2 + ∑ k, a j k * x j ^ 2 ≤ H j j * x j ^ 2 := fun j => by
    rw [← Finset.sum_mul, ← add_mul, ha j]
    exact mul_le_mul_of_nonneg_right (by linarith [hm j]) (sq_nonneg _)
  have h1 := Finset.sum_le_sum fun j (_ : j ∈ Finset.univ) => hrow j
  have h2 := Finset.sum_le_sum fun j (_ : j ∈ Finset.univ) => hdiag j
  rw [Finset.sum_sub_distrib, ← Finset.sum_div, Finset.sum_add_distrib, hsymm] at h1
  rw [Finset.sum_add_distrib] at h2
  have h3 : x ⬝ᵥ (diagonal m *ᵥ x) = ∑ j, m j * x j ^ 2 :=
    Finset.sum_congr rfl fun j _ => by rw [mulVec_diagonal]; ring
  rw [star_trivial, sub_mulVec, dotProduct_sub, h3, dotProduct]
  linarith

end Bound

/-! ### Instances -/

/-- **`1 + z² ≤ 0` near its minimiser is accepted** without an entry from another point
(RULE-LEVEL: about the certificate). At `z = s` the Hessian is `2` and `m = 2` is admissible. For
`0 ≤ s`, `99 s² ≤ 1` and any radius `D ≥ s` the test passes with `ε = 1/100`; the bound is `1`,
the true minimum of the violation. Compare `square_row`. Not exercised: more than one row or
column, an equality row, a finite bound, `m_j < 0`, `H − diag m ≠ 0`, `R > 0`. -/
theorem square_accepted {s : ℝ} (hs : 0 ≤ s) (hs1 : 99 * s ^ 2 ≤ 1) {D : ℝ} (hD : s ≤ D) :
    ((!![2] : Matrix (Fin 1) (Fin 1) ℝ) - diagonal ![2]).PosSemidef ∧
    value (squareRows s) ⟨0, ![1]⟩ - ∑ j, curvCost (slope (squareRows s) ⟨0, ![1]⟩ j) (![2] j)
      (travel (squareRows s) ⟨0, ![1]⟩ (fun _ => D) j) = 1 ∧
    (squareRows s).theta - 1 ≤ 1 / 100 * (squareRows s).theta := by
  have hp : (0 : ℝ) ≤ 1 + s ^ 2 := by positivity
  have hsl : ∀ j, slope (squareRows s) ⟨0, ![1]⟩ j = 2 * s := fun j => by
    fin_cases j; simp [RestoRadius.slope, squareRows]
  have hv : value (squareRows s) ⟨0, ![1]⟩ = 1 + s ^ 2 := by simp [value, squareRows]
  have htr : ∀ j, travel (squareRows s) ⟨0, ![1]⟩ (fun _ => D) j = D := fun j => by
    simp [travel, room, squareRows]
  refine ⟨?_, ?_, ?_⟩
  · have h : (!![2] : Matrix (Fin 1) (Fin 1) ℝ) - diagonal ![2] = 0 := by
      ext i j; fin_cases i; fin_cases j; simp
    rw [h]
    exact PosSemidef.zero
  · have hc : curvCost (2 * s) 2 D = s ^ 2 := by
      rw [curvCost, ite_eq_left (by rw [abs_of_nonneg (by linarith)]; linarith)]
      ring
    simp only [hsl, hv, htr, Fin.sum_univ_one, cons_val_fin_one, hc]
    ring
  · have hθ : (squareRows s).theta = 1 + s ^ 2 := by simp [Rows.theta, viol, squareRows, hp]
    rw [hθ]
    linarith

/-- **`1 − d/1000 = 0` is refused** (RULE-LEVEL). The row has no curvature, so `m = 0` is the
largest admissible value, and the bound with the radius `1000` is `0`. No other admissible `m`
helps, and no other multiplier `a` of the row: with any `cost` that covers the steps up to a radius
`ρ ≥ 1000` the bound is at most `0`, so a test with `ε < 1` refuses. Only `|a| ≤ 1` is valid. For
`a ≤ 0` the claim is plain: the value `a` is not positive. For `0 < |a| ≤ 1` the radius of the rule
is at least `1000` here with `B = |J|`. -/
theorem line_refused :
    (∀ m : Fin 1 → ℝ, ((0 : Matrix (Fin 1) (Fin 1) ℝ) - diagonal m).PosSemidef → m 0 ≤ 0) ∧
    value farRows ⟨![1], 0⟩ - ∑ j, curvCost (slope farRows ⟨![1], 0⟩ j) 0
      (travel farRows ⟨![1], 0⟩ (fun _ => 1000) j) = 0 ∧
    ∀ (a : ℝ) (m : Fin 1 → ℝ) (cost ρ : ℝ),
      ((0 : Matrix (Fin 1) (Fin 1) ℝ) - diagonal m).PosSemidef → 1000 ≤ ρ →
      (∀ s, |s| ≤ ρ → -(slope farRows ⟨![a], 0⟩ 0 * s + m 0 * s ^ 2 / 2) ≤ cost) →
      value farRows ⟨![a], 0⟩ - cost ≤ 0 := by
  refine ⟨fun m h => ?_, ?_, fun a m cost ρ h hρ hc => ?_⟩
  · have h1 := h.diag_nonneg (i := 0)
    simpa using h1
  · have hs : ∀ j, slope farRows ⟨![1], 0⟩ j = -1 / 1000 := fun j => by
      fin_cases j; simp [RestoRadius.slope, farRows]
    have hv : value farRows ⟨![1], 0⟩ = 1 := by simp [value, farRows]
    have ht : ∀ j, travel farRows ⟨![1], 0⟩ (fun _ => 1000) j = 1000 := fun j => by
      simp [travel, room, farRows]
    simp only [hs, hv, ht, curvCost_zero]
    norm_num [abs_div]
  · have h1 : m 0 ≤ 0 := by simpa using h.diag_nonneg (i := 0)
    have h2 := hc 1000 (by rwa [abs_of_pos (by norm_num)])
    have hs : slope farRows ⟨![a], 0⟩ 0 = a * (-1 / 1000) := by simp [RestoRadius.slope, farRows]
    have hv : value farRows ⟨![a], 0⟩ = a := by simp [value, farRows]
    rw [hs] at h2
    rw [hv]
    linarith

/-- **`1 − z² = 0` at `z = 0` is not covered** (RULE-LEVEL: about the certificate). `z = 1`
satisfies the row, and the first-order rule accepts (`cap_row_accepted`). The Hessian `−2` admits
no `m ≥ 0`. With `m = −2` and steps `−1 ≤ d ≤ 1` the general form gives the bound `0`. For every
multiplier `a` of the row, whose Hessian is then `−2 a`, every admissible `m`, and any `cost` that
covers the steps up to a radius `ρ ≥ 1`, the bound is at most `0`, so a test with `ε < 1`
refuses. Only `|a| ≤ 1` is valid. For `a ≤ 0` the claim is plain: the value `a` is not
positive. -/
theorem cap_not_covered :
    HasDerivAt (fun z => -2 * z) (-2) (0 : ℝ) ∧ (∀ z, HasDerivAt capRow (-2 * z) z) ∧
    (∀ m : Fin 1 → ℝ, ((!![-2] : Matrix (Fin 1) (Fin 1) ℝ) - diagonal m).PosSemidef → m 0 ≤ -2) ∧
    value capRows ⟨![1], 0⟩ - max (slope capRows ⟨![1], 0⟩ 0 * 1 - (-2) * 1 ^ 2 / 2)
      (-(slope capRows ⟨![1], 0⟩ 0 * 1) - (-2) * 1 ^ 2 / 2) = 0 ∧
    ∀ (a : ℝ) (m : Fin 1 → ℝ) (cost ρ : ℝ),
      ((!![-2 * a] : Matrix (Fin 1) (Fin 1) ℝ) - diagonal m).PosSemidef → 1 ≤ ρ →
      (∀ s, |s| ≤ ρ → -(slope capRows ⟨![a], 0⟩ 0 * s + m 0 * s ^ 2 / 2) ≤ cost) →
      value capRows ⟨![a], 0⟩ - cost ≤ 0 := by
  have hs : slope capRows ⟨![1], 0⟩ 0 = 0 := by simp [RestoRadius.slope, capRows]
  have hv : value capRows ⟨![1], 0⟩ = 1 := by simp [value, capRows]
  refine ⟨by simpa using (hasDerivAt_id (0 : ℝ)).const_mul (-2), fun z => ?_, fun m h => ?_, ?_,
    fun a m cost ρ h hρ hc => ?_⟩
  · have h := ((hasDerivAt_id z).pow 2).const_sub 1
    simp only [id_eq, Nat.cast_ofNat, Nat.add_one_sub_one, pow_one, mul_one] at h
    rw [show -2 * z = -(2 * z) by ring]
    exact h
  · have h1 := h.diag_nonneg (i := 0)
    simp at h1
    linarith
  · rw [hs, hv]; norm_num
  · have h1 := h.diag_nonneg (i := 0)
    simp at h1
    have h2 := hc 1 (by simpa using hρ)
    have hs' : slope capRows ⟨![a], 0⟩ 0 = 0 := by simp [RestoRadius.slope, capRows]
    have hv' : value capRows ⟨![a], 0⟩ = a := by simp [value, capRows]
    rw [hs'] at h2
    rw [hv']
    linarith

end QpKernelProofs.RestoCurvature
