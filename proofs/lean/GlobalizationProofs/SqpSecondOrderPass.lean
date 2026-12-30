import GlobalizationProofs.SqpSecondOrderArc

/-!
# What a pass of the second-order check says

The word "infeasible" is given only where the second-order check ran at the point of least violation
and did not refute it. That can be a pass (`kPassed`) or a check that could not decide (`kLimited`).
This file gives a conditional interpretation of a dense `kPassed`. Its anchors are
`Checker::classify`, `Checker::run_dense` and `Checker::composite`
(`src/sqp/globalization/second_order_certificate.cpp` @ `550bcbccf`). The restoration prices
give a generator `H` and strong and weak rows for a face search.

* `critical_in_cone`: for the snapped model and exact prices, a direction with zero slope that
  also is tangent to the box and meets the exact signs of the bound prices, as required in
  `pass_is_second_order`, lies in the exact-price inner cone `CodeCone`: `d` vanishes along
  interior-priced kink rows and priced bounds and has the required sign at endpoint-priced kink
  rows and at active bounds. Zero slope alone does not suffice: an outward direction at an unpriced
  active bound can have slope zero.
* `every_face_covered`: the search from each face to those with one more row of a larger number
  leaves out no face but those inside a face without negative curvature and those with the span of a
  smaller one.
* `search_is_exhaustive`: **if on no face an eigenvector of an eigenvalue below `-ε` lies in the
  cone, then `d'Hd ≥ -ε |d|²` in the whole cone.** The eigenvectors may be any orthonormal basis of
  them, so a multiple eigenvalue does no harm. No compactness is used: from a direction of negative
  curvature one goes along an eigenvector until a further row is met.
* `price_along`: a critical `d` takes a row off its kink only to the side where the row pays its
  price in full.
* `pass_is_second_order`: given exact bound-price signs, inclusion in the searched cone and the
  ideal search bound, the snapped model's right-hand second-order coefficient for a critical
  `d` is at least `-eps_gen * ‖d‖²`, in the normalization with quadratic term `t² / 2`.
  `pass_example` uses a row that leaves its kink.
* `one_face_is_not_enough`: LOGICAL COUNTERMODEL. Without the smaller faces the search is not
  exhaustive.

**Gaps.** The dense search uses tolerance-based SVD ranks even on exact input data. The
interpretation requires exact ranks for the strong rows and the examined weak faces, and inclusion
of the exact-price inner cone in the search cone. The weak-row test admits directions outside
the exact cone within `kSecondOrderConeTol`. The price margins can leave nonzero prices weak,
and `stationarity_tol` can admit a nonzero free-column slope. Rows within `feas_tol` are snapped
to their kink and nearby bounds are treated as active. The derivative claim concerns this
snapped model in the checker's coordinates, so a pass can miss a fall of the original violation.
The quadratic bound uses the generator's `eps_gen`, and a zero-dimensional search passes
vacuously, before any Hessian evaluation. The large tier and `kLimited` are outside this result.
Even in the exact model this bound does not prove local minimality or infeasibility. -/

namespace GlobalizationProofs.SqpSecondOrderPass

open Finset SqpSecondOrderArc

/-! ### The critical directions lie in the cone -/

section Cone

variable {ι κ : Type*} [Fintype ι] [Fintype κ]

/-- Rows with prices `y`, `J'y = z`, and `z j * d j ≥ 0`: a direction with slope at most 0 has slope
exactly `y k * s k` on each row, and `z j * d j = 0` for each bound. -/
theorem critical_rows {b : κ → Bool} {σ : κ → Side} {c y : κ → ℝ} {J : κ → ι → ℝ} {z d : ι → ℝ}
    (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k)) (hs : ∀ j, ∑ k, y k * J k j = z j)
    (hz : ∀ j, 0 ≤ z j * d j)
    (h0 : ∑ k, part (b k) (σ k) (c k) (∑ j, J k j * d j) ≤ 0) :
    (∀ k, part (b k) (σ k) (c k) (∑ j, J k j * d j) = y k * ∑ j, J k j * d j) ∧
      ∀ j, z j * d j = 0 := by
  have h1 : ∑ k, y k * ∑ j, J k j * d j = ∑ j, z j * d j := by
    rw [swap_sum]; simp only [hs]
  have h2 : ∀ k ∈ univ, 0 ≤ part (b k) (σ k) (c k) (∑ j, J k j * d j) - y k * ∑ j, J k j * d j :=
    fun k _ => sub_nonneg.2 (price_mul_le (hy k) _)
  have h3 : 0 ≤ ∑ j, z j * d j := sum_nonneg fun j _ => hz j
  have h4 : ∑ k, (part (b k) (σ k) (c k) (∑ j, J k j * d j) - y k * ∑ j, J k j * d j) = 0 :=
    le_antisymm (by rw [sum_sub_distrib, h1]; linarith) (sum_nonneg h2)
  have h5 : ∑ j, z j * d j = 0 := by
    rw [sum_sub_distrib, h1] at h4; linarith
  exact ⟨fun k => sub_eq_zero.1 ((sum_eq_zero_iff_of_nonneg h2).1 h4 k (mem_univ k)),
    fun j => (sum_eq_zero_iff_of_nonneg fun j _ => hz j).1 h5 j (mem_univ j)⟩

/-- **A critical direction lies in the cone of `classify`.** At `x` every row on its kink is counted
as `held`. A price inside its interval holds the row, a price at an end gives a sign, and a bound
with a price holds the variable.

The code counts a row as on its kink up to `|c| ≤ feas_tol`, and a bound as active up to `feas_tol`.
The hypothesis `h0` reads such a row as `held` too. If its `c` is not exactly 0 and `d` moves the
row towards 0, the slope of `h` itself is smaller than the one in `h0`. So a direction along which
`h` has slope 0, or falls, can miss `h0` and lie outside the cone of the code. -/
theorem critical_in_cone {b : κ → Bool} {σ : κ → Side} {c y : κ → ℝ} {J : κ → ι → ℝ}
    {z d : ι → ℝ} (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k))
    (hs : ∀ j, ∑ k, y k * J k j = z j) (hz : ∀ j, 0 ≤ z j * d j)
    (h0 : ∑ k, part (b k) (σ k) (c k) (∑ j, J k j * d j) ≤ 0) :
    (∀ k, σ k = .held → b k = true → |y k| < 1 → ∑ j, J k j * d j = 0) ∧
      (∀ k, σ k = .held → b k = true → y k = 1 → 0 ≤ ∑ j, J k j * d j) ∧
      (∀ k, σ k = .held → b k = true → y k = -1 → ∑ j, J k j * d j ≤ 0) ∧
      (∀ k, σ k = .held → b k = false → 0 < y k → y k < 1 → ∑ j, J k j * d j = 0) ∧
      (∀ k, σ k = .held → b k = false → y k = 0 → ∑ j, J k j * d j ≤ 0) ∧
      (∀ k, σ k = .held → b k = false → y k = 1 → 0 ≤ ∑ j, J k j * d j) ∧
      ∀ j, z j ≠ 0 → d j = 0 := by
  obtain ⟨h1, h2⟩ := critical_rows hy hs hz h0
  have hE : ∀ k, σ k = .held → b k = true →
      |∑ j, J k j * d j| = y k * ∑ j, J k j * d j := fun k h h' => by
    have := h1 k; rwa [h, h'] at this
  have hI : ∀ k, σ k = .held → b k = false →
      max 0 (∑ j, J k j * d j) = y k * ∑ j, J k j * d j := fun k h h' => by
    have := h1 k; rwa [h, h'] at this
  refine ⟨fun k h h' hk => ?_, fun k h h' hk => ?_, fun k h h' hk => ?_, fun k h h' hk hk' => ?_,
    fun k h h' hk => ?_, fun k h h' hk => ?_, fun j hj => (mul_eq_zero.1 (h2 j)).resolve_left hj⟩
  · by_contra hne
    have h3 := hE k h h'
    have h4 : 0 < |∑ j, J k j * d j| := abs_pos.2 hne
    have h5 : |∑ j, J k j * d j| ≤ |y k| * |∑ j, J k j * d j| := by
      rw [← abs_mul, ← h3]; exact le_of_eq (abs_abs _).symm
    nlinarith
  · have h3 := hE k h h'; rw [hk, one_mul] at h3; rw [← h3]; exact abs_nonneg _
  · have h3 := hE k h h'; rw [hk] at h3; linarith [abs_nonneg (∑ j, J k j * d j)]
  · have h3 := hI k h h'
    rcases le_total 0 (∑ j, J k j * d j) with h4 | h4
    · rw [max_eq_right h4] at h3; nlinarith
    · rw [max_eq_left h4] at h3
      exact (mul_eq_zero.1 h3.symm).resolve_left hk.ne'
  · have h3 := hI k h h'; rw [hk, zero_mul] at h3; exact max_eq_left_iff.1 h3
  · have h3 := hI k h h'; rw [hk, one_mul] at h3; exact max_eq_right_iff.1 h3

/-- First-order side of a snapped row along a direction with slope `s` in the checker's
coordinates. At the kink the model uses `s = 0`, while `Checker::composite` can count a small
nonzero slope as on-face (`|s| ≤ kSecondOrderConeTol * s_scale`). The second-order coefficient
formed using `along` agrees with the composite formula under exact face classification and
exact row readings. -/
noncomputable def along (σ : Side) (s : ℝ) : Side :=
  match σ with
  | .held => if s = 0 then .held else if 0 < s then .up else .down
  | σ => σ

/-- A row that pays exactly its price along `d` has the price of the side to which `d` takes it: the
end 1 of the interval if the row goes up, the other end if it goes down. -/
theorem price_along {b : Bool} {σ : Side} {c y s : ℝ} (h : RowPrice b σ c y)
    (h1 : part b σ c s = y * s) : RowPrice b (along σ s) c y := by
  cases σ
  case held =>
    unfold along
    rcases lt_trichotomy s 0 with h2 | h2 | h2
    · simp only [h2.ne, ite_false, not_lt.2 h2.le]
      cases b
      · simp only [part, term, max_eq_left h2.le] at h1
        exact (mul_eq_zero.1 h1.symm).resolve_right h2.ne
      · simp only [part, term, abs_of_neg h2] at h1
        have h3 : (y + 1) * s = 0 := by linarith
        have h4 := (mul_eq_zero.1 h3).resolve_right h2.ne
        change y = -1
        linarith
    · simpa only [h2, ite_true] using h
    · simp only [h2.ne', h2, ite_false, ite_true]
      have h3 : (y - 1) * s = 0 := by
        cases b
        · simp only [part, term, max_eq_right h2.le] at h1; linarith
        · simp only [part, term, abs_of_pos h2] at h1; linarith
      have h4 := (mul_eq_zero.1 h3).resolve_right h2.ne'
      cases b <;> (change y = 1; linarith)
  all_goals exact h

/-- **Exact-price inner cone** for the snapped model. Its row signs come from
`critical_in_cone`, and every nonzero bound price forces the corresponding direction entry to
vanish. In `Checker::classify`, `atLo`, `atUp` and `held` use `feas_tol`; price margins can
leave some priced bounds and kink rows weak. A free column can also have nonzero slope within
`stationarity_tol`. Inclusion in the searched cone is a separate premise. -/
def CodeCone (b : κ → Bool) (σ : κ → Side) (y : κ → ℝ) (J : κ → ι → ℝ) (z : ι → ℝ)
    (atLo atUp : ι → Prop) (d : ι → ℝ) : Prop :=
  ((∀ k, σ k = .held → b k = true → |y k| < 1 → ∑ j, J k j * d j = 0) ∧
      (∀ k, σ k = .held → b k = true → y k = 1 → 0 ≤ ∑ j, J k j * d j) ∧
      (∀ k, σ k = .held → b k = true → y k = -1 → ∑ j, J k j * d j ≤ 0) ∧
      (∀ k, σ k = .held → b k = false → 0 < y k → y k < 1 → ∑ j, J k j * d j = 0) ∧
      (∀ k, σ k = .held → b k = false → y k = 0 → ∑ j, J k j * d j ≤ 0) ∧
      (∀ k, σ k = .held → b k = false → y k = 1 → 0 ≤ ∑ j, J k j * d j) ∧
      ∀ j, z j ≠ 0 → d j = 0) ∧
    ∀ j, (atLo j → 0 ≤ d j) ∧ (atUp j → d j ≤ 0)

end Cone

/-! ### The search of the faces -/

section Faces

variable {E : Type*} [NormedAddCommGroup E] [InnerProductSpace ℝ E] {ρ : Type*}

/-- The cone, within the span of the held rows: `w r d ≤ 0` for each weak row `r`. -/
def Cone (w : ρ → E →ₗ[ℝ] ℝ) (d : E) : Prop := ∀ r, w r d ≤ 0

/-- The span of a face: the rows of `T` are 0. -/
def Face (w : ρ → E →ₗ[ℝ] ℝ) (T : Finset ρ) (d : E) : Prop := ∀ r ∈ T, w r d = 0

/-- The quadratic form `q` with an orthonormal basis `e` of eigenvectors on a face, and none of an
eigenvalue below `-ε` in the cone, in neither direction. -/
def FoundNothing (w : ρ → E →ₗ[ℝ] ℝ) (q : E → ℝ) (ε : ℝ) (T : Finset ρ) : Prop :=
  ∃ (m : ℕ) (e : Fin m → E) (μ : Fin m → ℝ), Orthonormal ℝ e ∧ (∀ i, Face w T (e i)) ∧
    (∀ d, Face w T d → ∃ a : Fin m → ℝ, d = ∑ i, a i • e i) ∧
    (∀ a : Fin m → ℝ, q (∑ i, a i • e i) = ∑ i, μ i * a i ^ 2) ∧
    ∀ i, μ i < -ε → ¬Cone w (e i) ∧ ¬Cone w (-e i)

/-- The norm in the basis. -/
theorem norm_sq_sum {m : ℕ} {e : Fin m → E} (he : Orthonormal ℝ e) (a : Fin m → ℝ) :
    ‖∑ i, a i • e i‖ ^ 2 = ∑ i, a i ^ 2 := by
  rw [← real_inner_self_eq_norm_sq, he.inner_sum]
  exact sum_congr rfl fun i _ => by simp [pow_two]

/-- Along a direction `v` that leaves the cone, from a point of the cone: a further row is met. -/
theorem meets_a_row [Fintype ρ] {w : ρ → E →ₗ[ℝ] ℝ} {d v : E} (hd : Cone w d) (hv : ¬Cone w v) :
    ∃ s : ℝ, 0 ≤ s ∧ Cone w (d + s • v) ∧ ∃ r, 0 < w r v ∧ w r (d + s • v) = 0 := by
  classical
  let P := univ.filter fun r => 0 < w r v
  have hP : P.Nonempty := by
    unfold Cone at hv; push Not at hv
    obtain ⟨r, hr⟩ := hv
    exact ⟨r, mem_filter.2 ⟨mem_univ r, hr⟩⟩
  obtain ⟨r, hr, hmin⟩ := exists_min_image P (fun r => -(w r d) / w r v) hP
  have hr' : 0 < w r v := (mem_filter.1 hr).2
  have hs : 0 ≤ -(w r d) / w r v := div_nonneg (neg_nonneg.2 (hd r)) hr'.le
  refine ⟨-(w r d) / w r v, hs, fun r' => ?_, r, hr', ?_⟩
  · rw [map_add, map_smul, smul_eq_mul]
    by_cases h : 0 < w r' v
    · have h1 := hmin r' (mem_filter.2 ⟨mem_univ _, h⟩)
      rw [le_div_iff₀ h] at h1
      linarith
    · nlinarith [hd r', mul_nonneg hs (neg_nonneg.2 (not_lt.1 h))]
  · rw [map_add, map_smul, smul_eq_mul, div_mul_cancel₀ _ hr'.ne']; ring

/-- **The search is exhaustive.** Each face has no curvature below `-ε`, or an eigenbasis in which
nothing was found. Then the cone has none. -/
theorem search_is_exhaustive [Fintype ρ] {w : ρ → E →ₗ[ℝ] ℝ} {q : E → ℝ} {ε : ℝ}
    (h : ∀ T : Finset ρ, (∀ d, Face w T d → -ε * ‖d‖ ^ 2 ≤ q d) ∨ FoundNothing w q ε T) (d : E)
    (hd : Cone w d) : -ε * ‖d‖ ^ 2 ≤ q d := by
  classical
  have key : ∀ (n : ℕ) (T : Finset ρ), (univ \ T).card = n → ∀ d, Cone w d → Face w T d →
      -ε * ‖d‖ ^ 2 ≤ q d := by
    intro n
    induction n using Nat.strong_induction_on with
    | _ n ih =>
      intro T hT d hd hF
      rcases h T with h | ⟨m, e, μ, he, heF, hspan, hq, hno⟩
      · exact h d hF
      by_contra hlt
      rw [not_le] at hlt
      obtain ⟨a, rfl⟩ := hspan d hF
      rw [hq, norm_sq_sum he, mul_sum] at hlt
      obtain ⟨i, -, hi⟩ := exists_lt_of_sum_lt hlt
      have ha : a i ≠ 0 := fun h0 => by simp [h0] at hi
      have ha2 : 0 < a i ^ 2 := by positivity
      have hμ : μ i < -ε := lt_of_mul_lt_mul_right hi ha2.le
      -- the direction of the eigenvector on the side of `d`
      obtain ⟨τ, hτ, hτa, hτC⟩ : ∃ τ : ℝ, τ ^ 2 = 1 ∧ 0 < τ * a i ∧ ¬Cone w (τ • e i) := by
        rcases lt_or_gt_of_ne ha with h0 | h0
        · exact ⟨-1, by norm_num, by linarith, by simpa using (hno i hμ).2⟩
        · exact ⟨1, by norm_num, by linarith, by simpa using (hno i hμ).1⟩
      obtain ⟨s, hs, hsC, r, hr, hr0⟩ := meets_a_row hd hτC
      have hrT : r ∉ T := fun hrT => by
        have : w r (τ • e i) = 0 := by rw [map_smul, heF i r hrT, smul_zero]
        exact hr.ne' this
      have hF' : Face w (insert r T) (∑ j, a j • e j + s • τ • e i) := by
        intro r' hr'
        rcases mem_insert.1 hr' with rfl | hr'
        · exact hr0
        · rw [map_add, map_smul, map_smul, heF i r' hr', hF r' hr']; simp
      have hcard : (univ \ insert r T).card < n := by
        rw [← hT]
        refine card_lt_card ⟨sdiff_subset_sdiff subset_rfl (subset_insert r T), fun hsub => ?_⟩
        have := hsub (mem_sdiff.2 ⟨mem_univ r, hrT⟩)
        exact (mem_sdiff.1 this).2 (mem_insert_self r T)
      have hge := ih _ hcard (insert r T) rfl _ hsC hF'
      -- the new point in the basis
      have hnew : ∑ j, a j • e j + s • τ • e i = ∑ j, (a j + if j = i then s * τ else 0) • e j := by
        simp only [add_smul, sum_add_distrib, ite_smul, zero_smul, sum_ite_eq', mem_univ, ite_true,
          smul_smul]
      rw [hnew, hq, norm_sq_sum he] at hge
      have hdiff : ∀ g : Fin m → ℝ, ∑ j, g j * (a j + if j = i then s * τ else 0) ^ 2 =
          ∑ j, g j * a j ^ 2 + g i * (2 * s * (τ * a i) + s ^ 2) := by
        intro g
        have : ∀ j, g j * (a j + if j = i then s * τ else 0) ^ 2 =
            g j * a j ^ 2 + if j = i then g i * (2 * s * (τ * a i) + s ^ 2) else 0 := by
          intro j
          by_cases hj : j = i
          · subst hj
            simp only [ite_true]
            linear_combination (g j * s ^ 2) * hτ
          · simp [hj]
        simp only [this, sum_add_distrib, sum_ite_eq', mem_univ, ite_true]
      have h1 := hdiff μ
      have h2 := hdiff fun _ => 1
      simp only [one_mul] at h2
      rw [h1, h2] at hge
      have h3 : 0 ≤ 2 * s * (τ * a i) + s ^ 2 := by positivity
      have h4 : μ i * (2 * s * (τ * a i) + s ^ 2) ≤ -ε * (2 * s * (τ * a i) + s ^ 2) :=
        mul_le_mul_of_nonneg_right hμ.le h3
      rw [← mul_sum] at hlt
      linarith [mul_add (-ε) (∑ j, a j ^ 2) (2 * s * (τ * a i) + s ^ 2)]
  exact key _ ∅ rfl d hd fun r hr => absurd hr (notMem_empty r)

/-- A face that the search examines: none held, or a face that was examined and has curvature below
the tolerance, with one more row of a larger number. A face whose rows are dependent is taken from
the queue and left (`Indep`). -/
inductive Examined [LinearOrder ρ] (w : ρ → E →ₗ[ℝ] ℝ) (Flat : Finset ρ → Prop) : Finset ρ → Prop
  | none : Examined w Flat ∅
  | more {T : Finset ρ} {r : ρ} (h : Examined w Flat T) (hn : ¬∃ P ⊆ T, Flat P)
      (hr : ∀ r' ∈ T, r' < r) (hi : ∀ B ⊂ insert r T, ∃ d, Face w B d ∧ ¬Face w (insert r T) d) :
      Examined w Flat (insert r T)

/-- **No face is left out**: each has the span of a face that was examined, or of one that has a
flat face among its subsets (and so is flat itself). -/
theorem every_face_covered [LinearOrder ρ] (w : ρ → E →ₗ[ℝ] ℝ) (Flat : Finset ρ → Prop)
    (T : Finset ρ) : ∃ B ⊆ T, (∀ d, Face w B d ↔ Face w T d) ∧
      ((∃ P ⊆ B, Flat P) ∨ Examined w Flat B) := by
  classical
  -- a least subset with the same span
  obtain ⟨B, hB, hmin⟩ := exists_min_image
    (T.powerset.filter fun B => ∀ d, Face w B d ↔ Face w T d) card
    ⟨T, mem_filter.2 ⟨mem_powerset.2 subset_rfl, fun _ => Iff.rfl⟩⟩
  obtain ⟨hBT, hBs⟩ := mem_filter.1 hB
  have hind : ∀ C ⊂ B, ∃ d, Face w C d ∧ ¬Face w B d := by
    intro C hC
    by_contra hno
    push Not at hno
    have h1 : ∀ d, Face w C d ↔ Face w T d := fun d =>
      ⟨fun h => (hBs d).1 (hno d h), fun h r hr => (hBs d).2 h r (hC.1 hr)⟩
    have := hmin C (mem_filter.2
      ⟨mem_powerset.2 (hC.1.trans (mem_powerset.1 hBT)), h1⟩)
    exact absurd (card_lt_card hC) (not_lt.2 this)
  refine ⟨B, mem_powerset.1 hBT, hBs, ?_⟩
  clear hB hmin hBT hBs
  induction B using Finset.induction_on_max with
  | empty => exact Or.inr .none
  | insert a s ha ih =>
    have has : a ∉ s := fun h => lt_irrefl a (ha a h)
    have hs : ∀ C ⊂ s, ∃ d, Face w C d ∧ ¬Face w s d := by
      intro C hC
      have haC : a ∉ C := fun h => has (hC.1 h)
      have h1 : insert a C ⊂ insert a s := by
        refine ⟨insert_subset_insert a hC.1, fun hsub => hC.2 fun r hr => ?_⟩
        rcases mem_insert.1 (hsub (mem_insert_of_mem hr)) with rfl | h
        · exact absurd hr has
        · exact h
      obtain ⟨d, h2, h3⟩ := hind _ h1
      refine ⟨d, fun r hr => h2 r (mem_insert_of_mem hr), fun h4 => h3 fun r hr => ?_⟩
      rcases mem_insert.1 hr with rfl | hr
      · exact h2 r (mem_insert_self r C)
      · exact h4 r hr
    rcases ih hs with ⟨P, hP, hF⟩ | hex
    · exact Or.inl ⟨P, hP.trans (subset_insert a s), hF⟩
    · by_cases hn : ∃ P ⊆ s, Flat P
      · obtain ⟨P, hP, hF⟩ := hn
        exact Or.inl ⟨P, hP.trans (subset_insert a s), hF⟩
      · exact Or.inr (.more hex hn ha hind)

/-- Ideal dense face search with exact row dependence, eigenspaces and cone membership. If every
examined face satisfies the bound or has an exact `FoundNothing` witness, the cone satisfies the
bound. The C++ SVD rank thresholds can discard independent rows. -/
theorem search_of_code [Fintype ρ] [LinearOrder ρ] {w : ρ → E →ₗ[ℝ] ℝ} {q : E → ℝ} {ε : ℝ}
    (h : ∀ T, Examined w (fun P => ∀ d, Face w P d → -ε * ‖d‖ ^ 2 ≤ q d) T →
      (∀ d, Face w T d → -ε * ‖d‖ ^ 2 ≤ q d) ∨ FoundNothing w q ε T) (d : E) (hd : Cone w d) :
    -ε * ‖d‖ ^ 2 ≤ q d := by
  refine search_is_exhaustive (fun T => ?_) d hd
  obtain ⟨B, -, hs, ⟨P, hP, hF⟩ | hex⟩ :=
    every_face_covered w (fun P => ∀ d, Face w P d → -ε * ‖d‖ ^ 2 ≤ q d) T
  · exact Or.inl fun d hd => hF d fun r hr => (hs d).2 hd r (hP hr)
  · rcases h B hex with h | ⟨m, e, μ, h1, h2, h3, h4, h5⟩
    · exact Or.inl fun d hd => h d ((hs d).2 hd)
    · exact Or.inr ⟨m, e, μ, h1, fun i => (hs _).1 (h2 i), fun d hd => h3 d ((hs d).2 hd), h4, h5⟩

end Faces

/-- **Conditional dense-pass bound.** `hExactBoundPrices` requires the exact signs for
`z = J'y`: positive only at an active lower bound and negative only at an active upper bound.
It is extra to the toleranced stationarity check. `S` is the null space of the strong rows
(including strong bounds), and the weak rows `w` act on `S`. `hcone` requires the exact-price
inner cone to lie in this search cone. `hsearch` is the bound furnished by `search_of_code`
for the exact-Hessian dense search when the SVD rank decisions give the exact ranks (strong
rows and weak faces) and the face curvature tests establish its exact premises. Its threshold
is `eps_gen = max (64 * n * kEpsD * ‖H‖_F) asym`, with zero `asym` for the exact Hessian.
If `S = {0}`, inclusion leaves only the zero direction and the code passes without a Hessian.

For a box-tangent direction with nonpositive first-order slope, the sum on the right is the
right-hand second-order coefficient of the snapped model in the checker's coordinates, with
the quadratic term written as `t² / 2` times that coefficient. Its row formula agrees with
`Checker::composite` under exact face classification and exact readings. The code can treat a
small nonzero row slope as on-face. Rows within `feas_tol` count as on their kink and bounds
within `feas_tol` as active, so the bound can miss a fall of the original violation. -/
theorem pass_is_second_order {ι κ ρ : Type*} [Fintype ι] [Fintype κ] {b : κ → Bool}
    {σ : κ → Side} {c y : κ → ℝ} {J : κ → ι → ℝ} {z : ι → ℝ} {atLo atUp : ι → Prop}
    (hy : ∀ k, RowPrice (b k) (σ k) (c k) (y k)) (hs : ∀ j, ∑ k, y k * J k j = z j)
    (hExactBoundPrices : ∀ j, (0 < z j → atLo j) ∧ (z j < 0 → atUp j))
    {S : Submodule ℝ (EuclideanSpace ℝ ι)} {w : ρ → S →ₗ[ℝ] ℝ}
    {quad : κ → EuclideanSpace ℝ ι → ℝ} {eps_gen : ℝ}
    (hcone : ∀ d : EuclideanSpace ℝ ι, CodeCone b σ y J z atLo atUp (fun j => d j) →
      ∃ hd : d ∈ S, Cone w ⟨d, hd⟩)
    (hsearch : ∀ d : S, Cone w d → -eps_gen * ‖d‖ ^ 2 ≤ ∑ k, y k * quad k d)
    (d : EuclideanSpace ℝ ι) (hbox : ∀ j, (atLo j → 0 ≤ d j) ∧ (atUp j → d j ≤ 0))
    (h0 : ∑ k, part (b k) (σ k) (c k) (∑ j, J k j * d j) ≤ 0) :
    -eps_gen * ‖d‖ ^ 2 ≤
      ∑ k, part (b k) (along (σ k) (∑ j, J k j * d j)) (c k) (quad k d) := by
  have hzd : ∀ j, 0 ≤ z j * d j := fun j => by
    rcases lt_trichotomy (z j) 0 with h | h | h
    · exact mul_nonneg_of_nonpos_of_nonpos h.le ((hbox j).2 ((hExactBoundPrices j).2 h))
    · rw [h, zero_mul]
    · exact mul_nonneg h.le ((hbox j).1 ((hExactBoundPrices j).1 h))
  obtain ⟨h1, h2⟩ := hcone d ⟨critical_in_cone (d := fun j => d j) hy hs hzd h0, hbox⟩
  exact (hsearch ⟨d, h1⟩ h2).trans
    (straight_line fun k => price_along (hy k) ((critical_rows hy hs hzd h0).1 k))

/-- A consistency model with a row that leaves its kink. At `(x,u) = (0,0)` the violation is
`max 0 (x - x²/2) + |1 - x + 2^44 u²|`, with prices 1 and 1. There are no bounds or strong
rows, and the unit weak row is `-d₀ ≤ 0`. For the exact Hessian the generator is diagonal with
entries `-1, 2^45`. Its Frobenius norm sets `eps_gen` by the dense checker's formula with
`n = 2`, `kEpsD = 2^-52` and zero asymmetry. This puts both eigenvalues at or above
`-eps_gen`, so the root suffices in the ideal search. Along `d = (1,0)` the slope is zero
and the right-hand second-order coefficient is -1. Freezing the kink side would give 0.
This model does not exercise rank pruning, bound prices or floating-point error. -/
theorem pass_example :
    let eps_gen : ℝ := 64 * 2 * (1 / 2 ^ 52) * Real.sqrt (1 + (2 ^ 45) ^ 2)
    ∃ (b : Fin 2 → Bool) (σ : Fin 2 → Side) (c y : Fin 2 → ℝ)
      (J : Fin 2 → Fin 2 → ℝ) (w : Fin 1 → (⊤ : Submodule ℝ (EuclideanSpace ℝ (Fin 2))) →ₗ[ℝ] ℝ)
      (quad : Fin 2 → EuclideanSpace ℝ (Fin 2) → ℝ) (d : EuclideanSpace ℝ (Fin 2)),
      (∀ k, RowPrice (b k) (σ k) (c k) (y k)) ∧ (∀ j, ∑ k, y k * J k j = 0) ∧
      (∀ d : EuclideanSpace ℝ (Fin 2),
        CodeCone b σ y J 0 (fun _ => False) (fun _ => False) (fun j => d j) →
          ∃ hd : d ∈ (⊤ : Submodule ℝ (EuclideanSpace ℝ (Fin 2))), Cone w ⟨d, hd⟩) ∧
      (∀ d : (⊤ : Submodule ℝ (EuclideanSpace ℝ (Fin 2))), Cone w d →
        -eps_gen * ‖d‖ ^ 2 ≤ ∑ k, y k * quad k d) ∧
      ∑ k, part (b k) (σ k) (c k) (∑ j, J k j * d j) ≤ 0 ∧ ‖d‖ = 1 ∧
      ∑ k, part (b k) (along (σ k) (∑ j, J k j * d j)) (c k) (quad k d) = -1 ∧
      ∑ k, part (b k) (σ k) (c k) (quad k d) = 0 := by
  intro eps_gen
  have he : 1 ≤ eps_gen := by
    have h : (2 : ℝ) ^ 45 ≤ Real.sqrt (1 + (2 ^ 45) ^ 2) := by
      rw [← Real.sqrt_sq (by positivity : 0 ≤ (2 : ℝ) ^ 45)]
      exact Real.sqrt_le_sqrt (by norm_num)
    calc
      1 = 64 * 2 * (1 / (2 : ℝ) ^ 52) * 2 ^ 45 := by norm_num
      _ ≤ eps_gen := mul_le_mul_of_nonneg_left h (by positivity)
  let pr : EuclideanSpace ℝ (Fin 2) →ₗ[ℝ] ℝ := (EuclideanSpace.proj (0 : Fin 2)).toLinearMap
  refine ⟨![false, true], ![.held, .viol], ![0, 1], ![1, 1], ![![1, 0], ![-1, 0]],
    fun _ => -(pr.comp (Submodule.subtype _)), ![fun d => -(d 0) ^ 2, fun d => 2 ^ 45 * (d 1) ^ 2],
    EuclideanSpace.single 0 1, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · intro k; fin_cases k <;> simp [RowPrice, sg]
  · intro j; fin_cases j <;> simp [Fin.sum_univ_two]
  · intro d hd
    refine ⟨trivial, fun r => ?_⟩
    have h := hd.1.2.2.2.2.2.1 0 rfl rfl rfl
    simpa [pr, Fin.sum_univ_two] using h
  · intro d _
    have hn : ‖d‖ ^ 2 = (d.1 0) ^ 2 + (d.1 1) ^ 2 := by
      change ‖d.1‖ ^ 2 = _
      rw [EuclideanSpace.norm_sq_eq]
      simp [Fin.sum_univ_two]
    rw [hn]
    simp only [Fin.sum_univ_two, Matrix.cons_val_zero, Matrix.cons_val_one, one_mul]
    nlinarith [mul_nonneg (sub_nonneg.mpr he) (sq_nonneg (d.1 0)),
      mul_nonneg (sub_nonneg.mpr he) (sq_nonneg (d.1 1)), sq_nonneg (d.1 1)]
  · simp [Fin.sum_univ_two, part, term, sg]
  · simp
  · simp [Fin.sum_univ_two, part, along]
  · simp [Fin.sum_univ_two, part, term]

/-- LOGICAL COUNTERMODEL. The span of the cone alone does not decide it. The form
`x² - 4 x y + y²` has one negative eigenvalue, its eigenvector `(1, 1)` lies outside the cone
`y ≤ 0, x - 3 y ≤ 0` in both directions, and still the form is negative at `(-3, -1)`, on the face
of the second row. -/
theorem one_face_is_not_enough :
    let q : ℝ → ℝ → ℝ := fun x y => x ^ 2 - 4 * x * y + y ^ 2
    let C : ℝ → ℝ → Prop := fun x y => y ≤ 0 ∧ x - 3 * y ≤ 0
    -- the eigenvector of the only negative eigenvalue is outside, in both directions
    (∀ x y, q x y = -1 * ((x + y) ^ 2 / 2) + 3 * ((x - y) ^ 2 / 2)) ∧ ¬C 1 1 ∧ ¬C (-1) (-1) ∧
      -- and the cone has a direction of negative curvature, on the face of the second row
      C (-3) (-1) ∧ (-3 : ℝ) - 3 * -1 = 0 ∧ q (-3) (-1) < 0 := by
  intro q C
  refine ⟨fun x y => by simp only [q]; ring, ?_, ?_, ?_, by norm_num, ?_⟩
  all_goals simp only [q, C]; norm_num

end GlobalizationProofs.SqpSecondOrderPass
