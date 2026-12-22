import QpKernelProofs.RestoRadius

/-!
# One distance for the radius certificate

A pass of the test in `RestoRadius` speaks about steps within radii that differ from column to
column. This file is about ONE distance `R`: no step that ends in the box and changes no variable by
more than `R` brings the linearised violation below `(1 − ε) θ`. The variables may be scaled: `f_j`
is the size of a change of the variable `j` in the units of `R` (`f = 1` without scaling).

The columns of a set `A` are charged with their whole distance to the bound, `|t_j| room_j`, the
others with `|t_j| R / f_j`. `Reach` is the inequality that this sum, with `θ − yᵀc`, is at most
`ε θ`.

* `linViol_ge_charge`: the bound for steps of any length, from which the others follow.
* `Reach.linViol_ge`, `Reach.linViol_ge_box`: the claim, and its form without a distance if no
  column with `t_j ≠ 0` is charged with `R` (`R = ∞`).
* `Reach.linViol_ge_dilated`, `Reach.far`: within `s R` the violation stays at least `(1 − s ε) θ`;
  a step in the box to an exact solution of the linearised rows changes some variable by AT LEAST
  `R / ε`. `far_attained`: equality occurs, so "more than" is false.
* `Accepts.reach`: a pass gives `R = X` (with scaling, the smallest `X f_j`) without computing it.
  There is one `X` for all columns; a reference size per column is not covered.
* `Reach.of_rounded`, `Reach.of_rounded_top`: the computed `R` of the one-pass form.

Only the linearised rows at the point are concerned. That `R` is the largest such distance is not
claimed; the one-pass form can be smaller. Overflow and the arithmetic itself are not modelled: the
rounded numbers enter through the inequalities that they satisfy.
-/

namespace QpKernelProofs.RestoRadius

open Matrix Finset RestoCertificate

variable {ι κE κI : Type*} [Fintype ι] [DecidableEq ι] [Fintype κE] [Fintype κI]
variable {P : Rows ι κE κI} {y : RowMult κE κI} {A : Finset ι} {f d : ι → ℝ} {R ε s : ℝ}

/-- `Σ_{j ∈ A} |t_j| room_j`. -/
noncomputable def roomCharge (P : Rows ι κE κI) (y : RowMult κE κI) (A : Finset ι) : ℝ :=
  ∑ j ∈ A, |slope P y j| * (room P (slope P y j) j).getD 0

/-- `Σ_{j ∉ A} |t_j| / f_j`. -/
noncomputable def slopeCharge (P : Rows ι κE κI) (y : RowMult κE κI) (f : ι → ℝ) (A : Finset ι) :
    ℝ := ∑ j ∈ Aᶜ, |slope P y j| / f j

/-- **The inequality of the one-pass form.** The columns of `A` have a finite distance to the bound
that the step meets; `θ − yᵀc + Σ_A |t_j| room_j + R Σ_{∉A} |t_j| / f_j ≤ ε θ`. -/
def Reach (P : Rows ι κE κI) (y : RowMult κE κI) (f : ι → ℝ) (R ε : ℝ) (A : Finset ι) : Prop :=
  (∀ j ∈ A, slope P y j ≠ 0 → room P (slope P y j) j ≠ none) ∧
    P.theta - value P y + roomCharge P y A + R * slopeCharge P y f A ≤ ε * P.theta

/-- **Steps of any length.** If `f_j |d_j| ≤ T` in the columns outside `A` with `t_j ≠ 0`, the
violation after the step is at least `yᵀc − Σ_A |t_j| room_j − T Σ_{∉A} |t_j| / f_j`. In the columns
of `A` nothing is asked but that the step ends in the box. -/
theorem linViol_ge_charge (hy : y.Valid) (hf : ∀ j, 0 < f j) (hd : P.InBox (P.x + d))
    (hA : ∀ j ∈ A, slope P y j ≠ 0 → room P (slope P y j) j ≠ none) {T : ℝ}
    (hT : ∀ j ∉ A, slope P y j ≠ 0 → f j * |d j| ≤ T) :
    value P y - roomCharge P y A - T * slopeCharge P y f A ≤ P.linViol d := by
  refine le_trans ?_ (linViol_ge_lowerC (D := fun j => |d j|) hy hd fun _ _ => le_rfl)
  have h1 : ∑ j ∈ A, |slope P y j| * travel P y (fun j => |d j|) j ≤ roomCharge P y A := by
    refine Finset.sum_le_sum fun j hj => ?_
    rcases eq_or_ne (slope P y j) 0 with h0 | h0
    · simp [h0]
    · refine mul_le_mul_of_nonneg_left ?_ (abs_nonneg _)
      obtain ⟨r, hr⟩ := Option.ne_none_iff_exists'.mp (hA j hj h0)
      rw [travel, hr]
      exact min_le_right _ _
  have h2 : ∑ j ∈ Aᶜ, |slope P y j| * travel P y (fun j => |d j|) j ≤
      T * slopeCharge P y f A := by
    rw [slopeCharge, Finset.mul_sum]
    refine Finset.sum_le_sum fun j hj => ?_
    rcases eq_or_ne (slope P y j) 0 with h0 | h0
    · simp [h0]
    · have h3 : travel P y (fun j => |d j|) j ≤ |d j| := by
        rw [travel]
        cases room P (slope P y j) j with
        | none => exact le_rfl
        | some r => exact min_le_left _ _
      have h4 : |d j| ≤ T / f j := by
        rw [le_div_iff₀ (hf j), mul_comm]
        exact hT j (Finset.mem_compl.mp hj) h0
      calc _ ≤ |slope P y j| * (T / f j) :=
            mul_le_mul_of_nonneg_left (h3.trans h4) (abs_nonneg _)
        _ = _ := by ring
  rw [lowerC, ← Finset.sum_add_sum_compl A]
  linarith

theorem slopeCharge_nonneg (hf : ∀ j, 0 < f j) : 0 ≤ slopeCharge P y f A :=
  Finset.sum_nonneg fun j _ => div_nonneg (abs_nonneg _) (hf j).le

omit [Fintype ι] [DecidableEq ι] in
theorem roomCharge_nonneg (hx : P.InBox P.x) : 0 ≤ roomCharge P y A := by
  refine Finset.sum_nonneg fun j _ => mul_nonneg (abs_nonneg _) ?_
  rw [room]
  split_ifs
  · cases hs : P.lo j with
    | none => exact le_rfl
    | some a => exact sub_nonneg.2 ((hx j).1 a hs)
  · cases hs : P.hi j with
    | none => exact le_rfl
    | some b => exact sub_nonneg.2 ((hx j).2 b hs)

/-- **What the distance says**: every step that ends in the box, with `f_j |d_j| ≤ R` in the columns
outside `A` with `t_j ≠ 0`, leaves at least `(1 − ε) θ`. `x` need not lie in the box. -/
theorem Reach.linViol_ge (h : Reach P y f R ε A) (hy : y.Valid) (hf : ∀ j, 0 < f j)
    (hd : P.InBox (P.x + d)) (hR : ∀ j ∉ A, slope P y j ≠ 0 → f j * |d j| ≤ R) :
    (1 - ε) * P.theta ≤ P.linViol d := by
  have h1 := linViol_ge_charge hy hf hd h.1 hR
  have h2 := h.2
  linarith

/-- **`R = ∞`**: if every column with `t_j ≠ 0` is in `A`, every step that ends in the box leaves at
least `(1 − ε) θ`. -/
theorem Reach.linViol_ge_box (h : Reach P y f R ε A) (hy : y.Valid) (hf : ∀ j, 0 < f j)
    (hA : ∀ j ∉ A, slope P y j = 0) (hd : P.InBox (P.x + d)) :
    (1 - ε) * P.theta ≤ P.linViol d :=
  h.linViol_ge hy hf hd fun j hj h0 => absurd (hA j hj) h0

/-- **Longer steps**: within `s R`, `s ≥ 1`, the violation stays at least `(1 − s ε) θ`. -/
theorem Reach.linViol_ge_dilated (h : Reach P y f R ε A) (hy : y.Valid) (hf : ∀ j, 0 < f j)
    (hx : P.InBox P.x) (hs : 1 ≤ s) (hd : P.InBox (P.x + d))
    (hR : ∀ j ∉ A, slope P y j ≠ 0 → f j * |d j| ≤ s * R) :
    (1 - s * ε) * P.theta ≤ P.linViol d := by
  have h1 := linViol_ge_charge hy hf hd h.1 hR
  have h2 := mul_le_mul_of_nonneg_left h.2 (by linarith : (0 : ℝ) ≤ s)
  have h3 := value_le_theta (P := P) hy
  have h4 := roomCharge_nonneg (y := y) (A := A) hx
  nlinarith

/-- **An exact solution is at least `R / ε` away**: a step that ends in the box and satisfies the
linearised rows changes some variable, in a column outside `A` with `t_j ≠ 0`, by at least `R / ε`
in the units of `R`. Here `x` lies in the box, `θ > 0` and `0 < ε < 1`. The distances in `A` do not
weaken the constant, because their charges do not grow with the step. `ε` is the stored threshold:
the double nearest to `1/100` is a little larger than `1/100`, so for it `R / ε` is a little less
than `100 R`; it is more than `99 R` if `R > 0`. -/
theorem Reach.far (h : Reach P y f R ε A) (hy : y.Valid) (hf : ∀ j, 0 < f j) (hx : P.InBox P.x)
    (hθ : 0 < P.theta) (hε : 0 < ε) (hε1 : ε < 1) (hd : P.InBox (P.x + d))
    (h0 : P.linViol d = 0) : ∃ j ∉ A, slope P y j ≠ 0 ∧ R / ε ≤ f j * |d j| := by
  by_contra hc
  push Not at hc
  set K := Aᶜ.filter fun j => slope P y j ≠ 0 with hK
  rcases K.eq_empty_or_nonempty with he | hne
  · have h1 := h.linViol_ge_box hy hf (fun j hj => by
      by_contra h2
      have : j ∈ K := by rw [hK, Finset.mem_filter, Finset.mem_compl]; exact ⟨hj, h2⟩
      rw [he] at this
      exact absurd this (Finset.notMem_empty j)) hd
    rw [h0] at h1
    nlinarith
  · obtain ⟨i, hi, hmax⟩ := K.exists_max_image (fun j => f j * |d j|) hne
    rw [hK, Finset.mem_filter, Finset.mem_compl] at hi
    have hlt := hc i hi.1 hi.2
    have h1 := linViol_ge_charge hy hf hd h.1 (T := f i * |d i|) fun j hj h2 =>
      hmax j (by rw [hK, Finset.mem_filter, Finset.mem_compl]; exact ⟨hj, h2⟩)
    have hS : 0 < slopeCharge P y f A := by
      refine lt_of_lt_of_le (div_pos (abs_pos.mpr hi.2) (hf i)) ?_
      exact Finset.single_le_sum (f := fun j => |slope P y j| / f j)
        (fun j _ => div_nonneg (abs_nonneg _) (hf j).le) (Finset.mem_compl.mpr hi.1)
    have h2 := mul_lt_mul_of_pos_right hlt hS
    have h3 := value_le_theta (P := P) hy
    have h4 := roomCharge_nonneg (y := y) (A := A) hx
    have h5 := h.2
    have h6 : R / ε * slopeCharge P y f A * ε = R * slopeCharge P y f A := by
      field_simp
    rw [h0] at h1
    nlinarith

/-- **A pass gives the distance `X`** without any computation, for the multiplier that passed; with
scaled variables every `R ≤ X f_j` for all `j`. `A` is the set of the columns whose distance to the
bound is at most `R / f_j`. -/
theorem Accepts.reach {X : ℝ} {BE : Matrix κE ι ℝ} {BI : Matrix κI ι ℝ}
    (h : Accepts P X BE BI ε y) (hf : ∀ j, 0 < f j) (hR : ∀ j, R ≤ X * f j) :
    ∃ A, Reach P y f R ε A := by
  classical
  let A := Finset.univ.filter fun j => ∃ r, room P (slope P y j) j = some r ∧ r ≤ R / f j
  have hD : ∀ j, R / f j ≤ radius P X BE BI y j := fun j =>
    ((div_le_iff₀ (hf j)).mpr (hR j)).trans (le_max_left _ _)
  refine ⟨A, fun j hj _ => ?_, ?_⟩
  · obtain ⟨r, hr, -⟩ := (Finset.mem_filter.mp hj).2
    simp [hr]
  have h1 : roomCharge P y A ≤ ∑ j ∈ A, |slope P y j| * travel P y (radius P X BE BI y) j := by
    refine Finset.sum_le_sum fun j hj => mul_le_mul_of_nonneg_left ?_ (abs_nonneg _)
    obtain ⟨r, hr, hr1⟩ := (Finset.mem_filter.mp hj).2
    rw [travel, hr]
    exact le_min (hr1.trans (hD j)) le_rfl
  have h2 : R * slopeCharge P y f A ≤
      ∑ j ∈ Aᶜ, |slope P y j| * travel P y (radius P X BE BI y) j := by
    rw [slopeCharge, Finset.mul_sum]
    refine Finset.sum_le_sum fun j hj => ?_
    rw [show R * (|slope P y j| / f j) = |slope P y j| * (R / f j) by ring]
    refine mul_le_mul_of_nonneg_left ?_ (abs_nonneg _)
    rw [travel]
    cases hr : room P (slope P y j) j with
    | none => exact hD j
    | some r =>
      refine le_min (hD j) (le_of_not_ge fun hc => ?_)
      exact Finset.mem_compl.mp hj (Finset.mem_filter.mpr ⟨Finset.mem_univ j, r, hr, hc⟩)
  have h3 := h.2
  rw [lowerC, ← Finset.sum_add_sum_compl A] at h3
  linarith

/-! ### The computed distance -/

omit [Fintype ι] [DecidableEq ι] in
/-- In a used column with `t_j ≠ 0` and a finite stored distance, the exact distance is finite and
at most the stored one. -/
theorem RoundedTest.Sound.room_le {r : RoundedTest ι} {X : ℝ} {BE : Matrix κE ι ℝ}
    {BI : Matrix κI ι ℝ} (h : r.Sound P X BE BI ε y) {j : ι} (hj : j ∈ r.used)
    (h0 : slope P y j ≠ 0) (hr : r.roomUp j ≠ ⊤) :
    ∃ v, room P (slope P y j) j = some v ∧ v ≤ (r.roomUp j).untopD 0 := by
  obtain ⟨w, hw⟩ := WithTop.ne_top_iff_exists.1 hr
  rcases lt_or_gt_of_ne h0 with hn | hn
  · have h1 := (h.le_aboveUp j hj).trans
      (h.room_of_nonpos j hj ((h.tLo_le j hj).trans hn.le))
    rw [← hw, aboveSide] at h1
    rw [room, ite_eq_right hn.not_gt, ← hw]
    cases hb : P.hi j with
    | none => rw [hb] at h1; exact absurd (top_le_iff.1 h1) WithTop.coe_ne_top
    | some b => rw [hb] at h1; exact ⟨_, rfl, WithTop.coe_le_coe.1 h1⟩
  · have h1 := (h.le_belowUp j hj).trans
      (h.room_of_nonneg j hj (hn.le.trans (h.le_tHi j hj)))
    rw [← hw, belowSide] at h1
    rw [room, ite_eq_left hn, ← hw]
    cases ha : P.lo j with
    | none => rw [ha] at h1; exact absurd (top_le_iff.1 h1) WithTop.coe_ne_top
    | some a => rw [ha] at h1; exact ⟨_, rfl, WithTop.coe_le_coe.1 h1⟩

/-- **The one-pass form in rounded arithmetic.** `r` are the numbers of the test, with the
obligations of `RoundedTest.Sound`. `A` is any set of used columns with a finite stored distance
`roomUp`; `bud` is a lower reading of `limit − (θ − yᵀc)`, `bnd` and `slo` are upper readings of
`Σ_A T_j roomUp_j` and of `Σ T_j / f_j` over the other used columns. If `R ≥ 0` and
`bnd + R·slo ≤ bud`, then `R` is a distance. The code takes `R = (bud −dn bnd) /dn slo` if both
are positive (`le_div_iff₀` gives the hypothesis). That the test passed is not needed. Where the
code reports `X` instead, because `X` is larger or there is no such quotient, the claim comes from
the pass (`Accepts.reach`). -/
theorem Reach.of_rounded {r : RoundedTest ι} {X : ℝ} {BE : Matrix κE ι ℝ} {BI : Matrix κI ι ℝ}
    (h : r.Sound P X BE BI ε y) (hf : ∀ j, 0 < f j) (hA : A ⊆ r.used)
    (hAr : ∀ j ∈ A, r.roomUp j ≠ ⊤) {bud bnd slo : ℝ}
    (hbud : bud ≤ r.limitDn - (r.thetaUp - r.valueDn))
    (hbnd : ∑ j ∈ A, r.T j * (r.roomUp j).untopD 0 ≤ bnd)
    (hslo : ∑ j ∈ r.used \ A, r.T j / f j ≤ slo) (hR : 0 ≤ R) (hle : bnd + R * slo ≤ bud) :
    Reach P y f R ε A := by
  have hb := h.bounds (D' := radius P X BE BI y) fun _ hj _ => h.radius_le hj
  refine ⟨fun j hj h0 => ?_, ?_⟩
  · obtain ⟨v, hv, -⟩ := h.room_le (hA hj) h0 (hAr j hj)
    simp [hv]
  have h1 : roomCharge P y A ≤ bnd := by
    refine le_trans (Finset.sum_le_sum fun j hj => ?_) hbnd
    have hT := hb.slope_bound.1 j (hA hj)
    rcases eq_or_ne (slope P y j) 0 with h0 | h0
    · rw [h0, abs_zero, zero_mul]
      refine mul_nonneg ((abs_nonneg _).trans hT) ?_
      obtain ⟨w, hw⟩ := WithTop.ne_top_iff_exists.1 (hAr j hj)
      have h2 := hb.m_nonneg j (hA hj)
      rw [h.m_eq j (hA hj)] at h2
      have h3 := h2.trans (min_le_right _ _)
      rw [← hw] at h3 ⊢
      exact WithTop.coe_le_coe.1 h3
    · obtain ⟨v, hv, hv1⟩ := h.room_le (hA hj) h0 (hAr j hj)
      have hv0 : 0 ≤ v := by
        rw [room] at hv
        split_ifs at hv
        · cases ha : P.lo j with
          | none => simp [ha] at hv
          | some a =>
            simp only [ha, Option.map_some, Option.some.injEq] at hv
            rw [← hv]; exact sub_nonneg.2 ((h.x_mem j).1 a ha)
        · cases ha : P.hi j with
          | none => simp [ha] at hv
          | some a =>
            simp only [ha, Option.map_some, Option.some.injEq] at hv
            rw [← hv]; exact sub_nonneg.2 ((h.x_mem j).2 a ha)
      rw [hv]
      exact mul_le_mul hT hv1 hv0 ((abs_nonneg _).trans hT)
  have h2 : slopeCharge P y f A ≤ slo := by
    refine le_trans ?_ hslo
    have hsub : r.used \ A ⊆ Aᶜ := fun j hj =>
      Finset.mem_compl.mpr (Finset.mem_sdiff.mp hj).2
    rw [slopeCharge, ← Finset.sum_subset hsub fun j hj hj2 => ?_]
    · exact Finset.sum_le_sum fun j hj => div_le_div_of_nonneg_right
        (hb.slope_bound.1 j (Finset.mem_sdiff.mp hj).1) (hf j).le
    · have : j ∉ r.used := fun hu =>
        hj2 (Finset.mem_sdiff.mpr ⟨hu, Finset.mem_compl.mp hj⟩)
      rw [hb.slope_bound.2 j this, abs_zero, zero_div]
  have h3 := mul_le_mul_of_nonneg_left h2 hR
  have h4 := h.value_bound
  have h5 := h.theta_bounds.2.2
  have h6 := h.compare_bound.2
  have h7 := mul_le_mul_of_nonneg_left h.theta_bounds.2.1 h.eps_nonneg
  linarith

/-- **`R = ∞`**: every used column has a finite stored distance, and the sum of all charges is
within the budget. Then every step that ends in the box leaves at least `(1 − ε) θ`. -/
theorem Reach.of_rounded_top {r : RoundedTest ι} {X : ℝ} {BE : Matrix κE ι ℝ}
    {BI : Matrix κI ι ℝ} (h : r.Sound P X BE BI ε y) (hy : y.Valid)
    (hAr : ∀ j ∈ r.used, r.roomUp j ≠ ⊤) {bud full : ℝ}
    (hbud : bud ≤ r.limitDn - (r.thetaUp - r.valueDn))
    (hfull : ∑ j ∈ r.used, r.T j * (r.roomUp j).untopD 0 ≤ full) (hle : full ≤ bud)
    (hd : P.InBox (P.x + d)) : (1 - ε) * P.theta ≤ P.linViol d := by
  have h1 : Reach P y (fun _ => 1) 0 ε r.used :=
    Reach.of_rounded h (fun _ => one_pos) Finset.Subset.rfl hAr hbud hfull (slo := 0) (by simp)
      le_rfl (by linarith)
  exact h1.linViol_ge_box hy (fun _ => one_pos)
    (h.bounds (D' := radius P X BE BI y) fun _ hj _ => h.radius_le hj).slope_bound.2 hd

/-! ### Instances -/

/-- The equality row `1 + t d = 0` at `0`, without bounds. -/
def lineRows (t : ℝ) : Rows (Fin 1) (Fin 1) (Fin 0) :=
  { cE := ![1], cI := 0, JE := !![t], JI := 0, x := 0, lo := fun _ => none, hi := fun _ => none }

/-- **`R / ε` is attained** (RULE-LEVEL: about the statement `Reach.far`): for the row
`1 + t d = 0`, `t > 0`, and the multiplier 1, `R = ε / t` is a distance, and the step `−1/t` of size
exactly `R / ε` solves the row. So "more than `R / ε`" is false. Degenerate: one variable, no
bounds. -/
theorem far_attained {t ε : ℝ} (ht : 0 < t) (h0 : ε ≠ 0) :
    Reach (lineRows t) ⟨![1], 0⟩ (fun _ => 1) (ε / t) ε ∅ ∧
      (lineRows t).linViol ![-1 / t] = 0 ∧ |(![-1 / t] : Fin 1 → ℝ) 0| = ε / t / ε := by
  refine ⟨⟨by simp, ?_⟩, ?_, ?_⟩
  · have hs : slope (lineRows t) ⟨![1], 0⟩ = fun _ => t := by
      funext j; fin_cases j; simp [slope, lineRows]
    have hv : value (lineRows t) ⟨![1], 0⟩ = 1 := by simp [value, lineRows]
    have hθ : (lineRows t).theta = 1 := by simp [Rows.theta, viol, lineRows]
    rw [hθ, hv, roomCharge, slopeCharge, hs]
    simp [abs_of_pos ht, ht.ne']
  · simp [Rows.linViol, viol, lineRows]
    field_simp
    simp
  · simp only [Matrix.cons_val_zero]
    rw [abs_div, abs_neg, abs_one, abs_of_pos ht]
    field_simp

/-- **The computed form on the numbers of `rounded_example`**: with the column `1` charged with its
distance to the bound, `R = 2` is a distance; `f = 1`, and the third column is skipped. The set
`{1}` is an allowed choice, not that of the rule that charges a column with its distance if this is
at most `X`: here the stored distance is `2001/1000` and `X = 1`. Not exercised: size factors other
than 1, `R = ∞`, more than one column of either kind. -/
theorem reach_example : Reach roundRows ⟨![1], ![1]⟩ (fun _ => 1) 2 (1 / 100) {1} := by
  refine Reach.of_rounded rounded_example.1 (fun _ => one_pos) (by simp [roundTest]) ?_
    (bud := 17 / 1000) (bnd := 2001 / 10 ^ 6) (slo := 6 / 1000) (by norm_num [roundTest]) ?_ ?_
    (by norm_num) (by norm_num)
  · intro j hj
    rw [Finset.mem_singleton.1 hj]
    exact WithTop.coe_ne_top
  · rw [Finset.sum_singleton]
    show (1 / 1000 : ℝ) * (2001 / 1000) ≤ _
    norm_num
  · have : roundTest.used \ {1} = {0} := by simp only [roundTest]; decide
    rw [this, Finset.sum_singleton]
    norm_num [roundTest]

end QpKernelProofs.RestoRadius
