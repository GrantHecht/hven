import GlobalizationProofs.Nonsmooth.OneSided

/-!
# Nonsmooth composites, file 2: the max rule

One-sided second-order expansions of `max(g₁, g₂)` and of finite maxima, from the expansions
of the pieces. The ACTIVE-SET condition is explicit throughout (condition 2 of the module's
approval): the expansion of a max is governed by the functions ATTAINING the max at `0` —
`p` is the max of `pᵢ` over the active set, `q` the max of `qᵢ` over the active functions
TYING in `p`. Inactive functions are handled by an explicit eventually-strictly-below
neighbourhood lemma (`eventually_lt_of_value_lt`, n-ary `eventually_lt_sup'_of_inactive`),
never silently ignored.

The tie enumeration, as separate lemmas:
* `max_of_value_lt` — strict separation at `0` (the loser is locally strictly below);
* `max_of_slope_lt` — tie in value, split in slope (the slope decides);
* `max_of_tie` — full tie in value and slope (`q = max q₁ q₂`), proved via the half-sum
  identity `max x y = (x + y + |x−y|)/2` and the degenerate-kink absolute-value expansion
  `abs_of_degenerate` (proved here; file 3 restates it as the ℓ1 kink case);
* `sup'_expansion_spec` / `sup'_hasRightExpansionAt` — n-ary, by induction on the
  two-function lemmas over `Finset.sup'`, with the active set `A = {i | gᵢ(0) = M}` and the
  slope-tie set `B = {i ∈ A | pᵢ = P}` explicit.

Everything is per-arc (per fixed one-variable family); no uniformity over directions is
stated or used.
-/

namespace GlobalizationProofs

namespace Nonsmooth

open Filter Topology Asymptotics

/-! ## The neighbourhood lemmas (inactive pieces are eventually strictly below) -/

/-- **Strict separation at `0` is locally strict**: a piece whose value at `0` is strictly
below stays strictly below on a right neighbourhood. -/
theorem eventually_lt_of_value_lt {g₁ g₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt g₁ p₁ q₁) (h₂ : HasRightExpansionAt g₂ p₂ q₂)
    (hv : g₂ 0 < g₁ 0) : ∀ᶠ t in 𝓝[>] (0 : ℝ), g₂ t < g₁ t := by
  have hD := h₁.sub h₂
  have hpos := hD.eventually_pos_of_pos (sub_pos.mpr hv)
  filter_upwards [hpos] with t ht
  linarith [ht]

/-- **A slope split at a value tie is locally strict**: at `g₁ 0 = g₂ 0` with `p₂ < p₁`, the
smaller slope's piece is strictly below on a right neighbourhood. -/
theorem eventually_lt_of_slope_lt {g₁ g₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt g₁ p₁ q₁) (h₂ : HasRightExpansionAt g₂ p₂ q₂)
    (hv : g₁ 0 = g₂ 0) (hp : p₂ < p₁) : ∀ᶠ t in 𝓝[>] (0 : ℝ), g₂ t < g₁ t := by
  have hD := h₁.sub h₂
  have hpos := hD.eventually_pos_of_slope_pos (sub_eq_zero_of_eq hv) (sub_pos.mpr hp)
  filter_upwards [hpos] with t ht
  linarith [ht]

/-! ## The two-function lemmas, one per tie case -/

/-- **Case 1 — strict separation at `0`** (`g₂ 0 < g₁ 0`): the max expands as the winner;
the loser is inactive and eventually strictly below (`eventually_lt_of_value_lt`). -/
theorem HasRightExpansionAt.max_of_value_lt {g₁ g₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt g₁ p₁ q₁) (h₂ : HasRightExpansionAt g₂ p₂ q₂)
    (hv : g₂ 0 < g₁ 0) :
    HasRightExpansionAt (fun t => max (g₁ t) (g₂ t)) p₁ q₁ := by
  refine h₁.congr_right ?_ (max_eq_left hv.le)
  filter_upwards [eventually_lt_of_value_lt h₁ h₂ hv] with t ht
  exact max_eq_left ht.le

/-- **Case 2 — tie in value, split in slope** (`g₁ 0 = g₂ 0`, `p₂ < p₁`): the larger slope
wins; the other piece is eventually strictly below (`eventually_lt_of_slope_lt`). -/
theorem HasRightExpansionAt.max_of_slope_lt {g₁ g₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt g₁ p₁ q₁) (h₂ : HasRightExpansionAt g₂ p₂ q₂)
    (hv : g₁ 0 = g₂ 0) (hp : p₂ < p₁) :
    HasRightExpansionAt (fun t => max (g₁ t) (g₂ t)) p₁ q₁ := by
  refine h₁.congr_right ?_ (max_eq_left hv.ge)
  filter_upwards [eventually_lt_of_slope_lt h₁ h₂ hv hp] with t ht
  exact max_eq_left ht.le

/-- **The degenerate-kink absolute value** (`u 0 = 0`, slope `0`): `|u|` expands with `p = 0`
and the one-sided second coefficient `|q|` — including the `q = 0` subcase, where the
expansion is identically zero to second order. Proved here because the full-tie max case is
its corollary via the half-sum identity; file 3 restates it as the ℓ1 kink case. -/
theorem HasRightExpansionAt.abs_of_degenerate {u : ℝ → ℝ} {q : ℝ}
    (h : HasRightExpansionAt u 0 q) (h0 : u 0 = 0) :
    HasRightExpansionAt (fun t => |u t|) 0 |q| := by
  have hbig : (fun t => |u t| - |u 0| - 0 * t - |q| / 2 * t ^ 2) =O[𝓝[>] (0 : ℝ)]
      fun t => u t - u 0 - 0 * t - q / 2 * t ^ 2 := by
    refine IsBigO.of_bound 1 ?_
    filter_upwards [eventually_mem_set.mpr self_mem_nhdsWithin] with t _
    rw [one_mul, Real.norm_eq_abs, Real.norm_eq_abs, h0]
    simp only [abs_zero, zero_mul, sub_zero]
    have habs2 : |q| / 2 * t ^ 2 = |q / 2 * t ^ 2| := by
      rw [abs_mul, abs_div, abs_two, abs_of_nonneg (sq_nonneg t)]
    rw [habs2]
    exact abs_abs_sub_abs_le_abs_sub _ _
  exact hbig.trans_isLittleO h.isLittleO

/-- **Case 3 — full tie** (`g₁ 0 = g₂ 0`, `p₁ = p₂`): the max expands with the common value
and slope, and `q = max q₁ q₂`. Via `max x y = (x + y + |x − y|)/2` and
`abs_of_degenerate`. -/
theorem HasRightExpansionAt.max_of_tie {g₁ g₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt g₁ p₁ q₁) (h₂ : HasRightExpansionAt g₂ p₂ q₂)
    (hv : g₁ 0 = g₂ 0) (hp : p₁ = p₂) :
    HasRightExpansionAt (fun t => max (g₁ t) (g₂ t)) p₁ (max q₁ q₂) := by
  have hD : HasRightExpansionAt (fun t => g₁ t - g₂ t) 0 (q₁ - q₂) :=
    (h₁.sub h₂).imp_coeff (by rw [hp]; ring) rfl
  have hD0 : (fun t => g₁ t - g₂ t) 0 = 0 := sub_eq_zero_of_eq hv
  have habs := hD.abs_of_degenerate hD0
  have hsum := (h₁.add h₂).add habs
  have hhalf := hsum.const_mul (1 / 2)
  have hfin : HasRightExpansionAt (fun t => max (g₁ t) (g₂ t))
      (1 / 2 * (p₁ + p₂ + 0)) (1 / 2 * (q₁ + q₂ + |q₁ - q₂|)) := by
    refine hhalf.congr_fun fun t => ?_
    show max (g₁ t) (g₂ t) = 1 / 2 * (g₁ t + g₂ t + |g₁ t - g₂ t|)
    rcases le_total (g₁ t) (g₂ t) with h | h
    · rw [max_eq_right h, abs_of_nonpos (by linarith)]; ring
    · rw [max_eq_left h, abs_of_nonneg (by linarith)]; ring
  refine hfin.imp_coeff (by rw [hp]; ring) ?_
  rcases le_total q₁ q₂ with h | h
  · rw [max_eq_right h, abs_of_nonpos (by linarith)]; ring
  · rw [max_eq_left h, abs_of_nonneg (by linarith)]; ring

/-! ## The n-ary rule, by induction on the two-function lemmas

`sup'_expansion_spec` carries the active-set data as explicit bound/attainment hypotheses —
`M` bounds and is attained among the values at `0`, `P` bounds and is attained among the
slopes of ACTIVE indices, `Q` bounds and is attained among the curvatures of active indices
TYING in slope. `sup'_hasRightExpansionAt` instantiates it with the `Finset.filter` form of
the active and tie sets. -/

/-- The n-ary workhorse, by induction on nonempty finsets over the three two-function
lemmas. -/
theorem sup'_expansion_spec {ι : Type*} {s : Finset ι} (hs : s.Nonempty)
    {g : ι → ℝ → ℝ} {p q : ι → ℝ} :
    ∀ M P Q : ℝ,
      (∀ i ∈ s, HasRightExpansionAt (g i) (p i) (q i)) →
      (∀ i ∈ s, g i 0 ≤ M) →
      (∀ i ∈ s, g i 0 = M → p i ≤ P) →
      (∀ i ∈ s, g i 0 = M → p i = P → q i ≤ Q) →
      (∃ i ∈ s, g i 0 = M ∧ p i = P ∧ q i = Q) →
      HasRightExpansionAt (fun t => s.sup' hs fun i => g i t) P Q := by
  induction hs using Finset.Nonempty.cons_induction with
  | singleton a =>
    intro M P Q hexp _ _ _ hmem
    obtain ⟨i, hi, _, hiP, hiQ⟩ := hmem
    rw [Finset.mem_singleton] at hi
    subst hi
    have h2 : HasRightExpansionAt
        (fun t => ({i} : Finset ι).sup' (Finset.singleton_nonempty i) fun j => g j t)
        (p i) (q i) := by
      refine (hexp i (Finset.mem_singleton_self i)).congr_fun fun t => ?_
      simp
    exact h2.imp_coeff hiP hiQ
  | cons a s ha hs ih =>
    intro M P Q hexp hM hP hQ hmem
    have hsub : ∀ i ∈ s, i ∈ Finset.cons a s ha := fun i hi =>
      Finset.mem_cons.mpr (Or.inr hi)
    have hamem : a ∈ Finset.cons a s ha := Finset.mem_cons_self a s
    have hexpa := hexp a hamem
    -- the s-level maxima and their attaining indices
    obtain ⟨j, hj, hjM⟩ := Finset.exists_mem_eq_sup' hs fun i => g i 0
    have hAne : (s.filter fun i => g i 0 = s.sup' hs fun i => g i 0).Nonempty :=
      ⟨j, Finset.mem_filter.mpr ⟨hj, hjM.symm⟩⟩
    obtain ⟨k, hk, hkmax⟩ :=
      Finset.exists_max_image (s.filter fun i => g i 0 = s.sup' hs fun i => g i 0) p hAne
    have hBne : ((s.filter fun i => g i 0 = s.sup' hs fun i => g i 0).filter
        fun i => p i = p k).Nonempty := ⟨k, Finset.mem_filter.mpr ⟨hk, rfl⟩⟩
    obtain ⟨l, hl, hlmax⟩ := Finset.exists_max_image _ q hBne
    obtain ⟨hlA, hlP⟩ := Finset.mem_filter.mp hl
    obtain ⟨hls, hlM⟩ := Finset.mem_filter.mp hlA
    obtain ⟨hks, hkM⟩ := Finset.mem_filter.mp hk
    -- the s-level sup has the expansion (p k, q l), by the IH
    have hGs : HasRightExpansionAt (fun t => s.sup' hs fun i => g i t) (p k) (q l) := by
      refine ih (s.sup' hs fun i => g i 0) (p k) (q l)
        (fun i hi => hexp i (hsub i hi))
        (fun i hi => Finset.le_sup' (f := fun i => g i 0) hi)
        (fun i hi hiM => hkmax i (Finset.mem_filter.mpr ⟨hi, hiM⟩))
        (fun i hi hiM hiP => hlmax i (Finset.mem_filter.mpr
          ⟨Finset.mem_filter.mpr ⟨hi, hiM⟩, hiP⟩))
        ⟨l, hls, hlM, hlP, rfl⟩
    -- the witness index for (M, P, Q) over the cons
    obtain ⟨i0, hi0, hi0M, hi0P, hi0Q⟩ := hmem
    have hMs_le_M : (s.sup' hs fun i => g i 0) ≤ M := by
      rw [hjM]; exact hM j (hsub j hj)
    have ha_le_M : g a 0 ≤ M := hM a hamem
    -- the glue: reduce `sup'` over the cons to a binary max with the s-level sup
    have hglue : ∀ pp qq : ℝ,
        HasRightExpansionAt (fun t => max (g a t) (s.sup' hs fun i => g i t)) pp qq →
        HasRightExpansionAt
          (fun t => (Finset.cons a s ha).sup' (Finset.cons_nonempty ha) fun i => g i t)
          pp qq := by
      intro pp qq hmax
      refine hmax.congr_fun fun t => ?_
      rw [Finset.sup'_cons hs]
    rcases lt_trichotomy (g a 0) (s.sup' hs fun i => g i 0) with hlt | heq | hgt
    · -- a INACTIVE (strictly below the s-level max): the s-level expansion carries over
      have hi0s : i0 ∈ s := by
        rcases Finset.mem_cons.mp hi0 with rfl | hi0s
        · exfalso; linarith
        · exact hi0s
      have hM_eq : M = s.sup' hs fun i => g i 0 :=
        le_antisymm (hi0M ▸ Finset.le_sup' (f := fun i => g i 0) hi0s) hMs_le_M
      have hP_eq : P = p k := by
        refine le_antisymm (hi0P ▸ hkmax i0 (Finset.mem_filter.mpr
          ⟨hi0s, hi0M.trans hM_eq⟩)) ?_
        exact hP k (hsub k hks) (hkM.trans hM_eq.symm)
      have hQ_eq : Q = q l := by
        refine le_antisymm (hi0Q ▸ hlmax i0 (Finset.mem_filter.mpr
          ⟨Finset.mem_filter.mpr ⟨hi0s, hi0M.trans hM_eq⟩, hi0P.trans hP_eq⟩)) ?_
        exact hQ l (hsub l hls) (hlM.trans hM_eq.symm) (hlP.trans hP_eq.symm)
      have hmax := hGs.max_of_value_lt hexpa hlt
      have hcomm : HasRightExpansionAt
          (fun t => max (g a t) (s.sup' hs fun i => g i t)) (p k) (q l) := by
        refine hmax.congr_fun fun t => ?_
        exact max_comm _ _
      exact (hglue _ _ hcomm).imp_coeff hP_eq.symm hQ_eq.symm
    · -- a TIES the s-level max in value: the slope decides
      rcases lt_trichotomy (p a) (p k) with hplt | hpeq | hpgt
      · -- slope split, s-side wins
        have hM_eq : M = s.sup' hs fun i => g i 0 := by
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · rw [← hi0M]; exact heq
          · exact le_antisymm (hi0M ▸ Finset.le_sup' (f := fun i => g i 0) hi0s) hMs_le_M
        have hP_eq : P = p k := by
          refine le_antisymm ?_ (hP k (hsub k hks) (hkM.trans hM_eq.symm))
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0P ▸ hplt.le
          · exact hi0P ▸ hkmax i0 (Finset.mem_filter.mpr ⟨hi0s, hi0M.trans hM_eq⟩)
        have hQ_eq : Q = q l := by
          refine le_antisymm ?_ (hQ l (hsub l hls) (hlM.trans hM_eq.symm)
            (hlP.trans hP_eq.symm))
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact absurd (hi0P.trans hP_eq) (ne_of_lt hplt)
          · exact hi0Q ▸ hlmax i0 (Finset.mem_filter.mpr
              ⟨Finset.mem_filter.mpr ⟨hi0s, hi0M.trans hM_eq⟩, hi0P.trans hP_eq⟩)
        have hmax := hGs.max_of_slope_lt hexpa heq.symm hplt
        have hcomm : HasRightExpansionAt
            (fun t => max (g a t) (s.sup' hs fun i => g i t)) (p k) (q l) := by
          refine hmax.congr_fun fun t => ?_
          exact max_comm _ _
        exact (hglue _ _ hcomm).imp_coeff hP_eq.symm hQ_eq.symm
      · -- full slope tie: q is the max over both tie sets
        have hM_eq : M = g a 0 := by
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0M.symm
          · refine le_antisymm ?_ ha_le_M
            calc M = g i0 0 := hi0M.symm
              _ ≤ s.sup' hs fun i => g i 0 := Finset.le_sup' (f := fun i => g i 0) hi0s
              _ = g a 0 := heq.symm
        have hP_eq : P = p a := by
          refine le_antisymm ?_ (hP a hamem hM_eq.symm)
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0P.ge
          · calc P = p i0 := hi0P.symm
              _ ≤ p k := hkmax i0 (Finset.mem_filter.mpr
                  ⟨hi0s, hi0M.trans (hM_eq.trans heq)⟩)
              _ = p a := hpeq.symm
        have hQ_eq : Q = max (q a) (q l) := by
          refine le_antisymm ?_ (max_le (hQ a hamem hM_eq.symm hP_eq.symm)
            (hQ l (hsub l hls) (hlM.trans (hM_eq.trans heq).symm)
              (hlP.trans (hpeq.symm.trans hP_eq.symm))))
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0Q ▸ le_max_left _ _
          · calc Q = q i0 := hi0Q.symm
              _ ≤ q l := hlmax i0 (Finset.mem_filter.mpr
                  ⟨Finset.mem_filter.mpr ⟨hi0s, hi0M.trans (hM_eq.trans heq)⟩,
                    hi0P.trans (hP_eq.trans hpeq)⟩)
              _ ≤ max (q a) (q l) := le_max_right _ _
        have hmax := hexpa.max_of_tie hGs heq hpeq
        exact (hglue _ _ hmax).imp_coeff hP_eq.symm hQ_eq.symm
      · -- slope split, a wins
        have hM_eq : M = g a 0 := by
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0M.symm
          · refine le_antisymm ?_ ha_le_M
            calc M = g i0 0 := hi0M.symm
              _ ≤ s.sup' hs fun i => g i 0 := Finset.le_sup' (f := fun i => g i 0) hi0s
              _ = g a 0 := heq.symm
        have hP_eq : P = p a := by
          refine le_antisymm ?_ (hP a hamem hM_eq.symm)
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0P.ge
          · calc P = p i0 := hi0P.symm
              _ ≤ p k := hkmax i0 (Finset.mem_filter.mpr
                  ⟨hi0s, hi0M.trans (hM_eq.trans heq)⟩)
              _ ≤ p a := hpgt.le
        have hQ_eq : Q = q a := by
          refine le_antisymm ?_ (hQ a hamem hM_eq.symm hP_eq.symm)
          rcases Finset.mem_cons.mp hi0 with rfl | hi0s
          · exact hi0Q.ge
          · exfalso
            have h1 : p i0 ≤ p k := hkmax i0 (Finset.mem_filter.mpr
              ⟨hi0s, hi0M.trans (hM_eq.trans heq)⟩)
            have h2 : p i0 = P := hi0P
            rw [hP_eq] at h2
            linarith
        have hmax := hexpa.max_of_slope_lt hGs heq hpgt
        exact (hglue _ _ hmax).imp_coeff hP_eq.symm hQ_eq.symm
    · -- a STRICTLY DOMINANT: a's expansion carries over
      have hi0a : i0 = a := by
        rcases Finset.mem_cons.mp hi0 with rfl | hi0s
        · rfl
        · exfalso
          have h1 : g i0 0 ≤ s.sup' hs fun i => g i 0 :=
            Finset.le_sup' (f := fun i => g i 0) hi0s
          linarith [hM a hamem, hi0M]
      subst hi0a
      have hmax := hexpa.max_of_value_lt hGs hgt
      exact (hglue _ _ hmax).imp_coeff hi0P hi0Q

/-- The active set `A = {i ∈ s | gᵢ(0) = M}` is nonempty. -/
theorem active_nonempty {ι : Type*} {s : Finset ι} (hs : s.Nonempty) (g : ι → ℝ → ℝ) :
    (s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).Nonempty := by
  obtain ⟨i, hi, hieq⟩ := Finset.exists_mem_eq_sup' hs fun j => g j 0
  exact ⟨i, Finset.mem_filter.mpr ⟨hi, hieq.symm⟩⟩

/-- The slope-tie set `B = {i ∈ A | pᵢ = P}` is nonempty. -/
theorem tie_nonempty {ι : Type*} {A : Finset ι} (hA : A.Nonempty) (p : ι → ℝ) :
    (A.filter fun i => p i = A.sup' hA p).Nonempty := by
  obtain ⟨i, hi, hieq⟩ := Finset.exists_mem_eq_sup' hA p
  exact ⟨i, Finset.mem_filter.mpr ⟨hi, hieq.symm⟩⟩

/-- **The n-ary max rule, active sets explicit** (condition 2's statement): with
`M = maxᵢ gᵢ(0)`, active set `A = {i | gᵢ(0) = M}`, `P = max_{i ∈ A} pᵢ`, tie set
`B = {i ∈ A | pᵢ = P}`, the pointwise max `t ↦ maxᵢ gᵢ(t)` has the one-sided expansion
`(P, max_{i ∈ B} qᵢ)`. Inactive indices do not appear — they are eventually strictly below
(`eventually_lt_sup'_of_inactive`). -/
theorem sup'_hasRightExpansionAt {ι : Type*} {s : Finset ι} (hs : s.Nonempty)
    {g : ι → ℝ → ℝ} {p q : ι → ℝ}
    (hexp : ∀ i ∈ s, HasRightExpansionAt (g i) (p i) (q i))
    (hA : (s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).Nonempty)
    (hB : ((s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).filter fun i =>
        p i = (s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).sup' hA p).Nonempty) :
    HasRightExpansionAt (fun t => s.sup' hs fun i => g i t)
      ((s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).sup' hA p)
      (((s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).filter fun i =>
        p i = (s.filter fun i => g i 0 = s.sup' hs fun j => g j 0).sup' hA p).sup' hB q) := by
  refine sup'_expansion_spec hs (s.sup' hs fun j => g j 0) _ _ hexp
    (fun i hi => Finset.le_sup' (f := fun j => g j 0) hi)
    (fun i hi hiM => Finset.le_sup' (f := p) (Finset.mem_filter.mpr ⟨hi, hiM⟩))
    (fun i hi hiM hiP => Finset.le_sup' (f := q) (Finset.mem_filter.mpr
      ⟨Finset.mem_filter.mpr ⟨hi, hiM⟩, hiP⟩))
    ?_
  obtain ⟨i, hi, hieq⟩ := Finset.exists_mem_eq_sup' hB q
  obtain ⟨hiA, hiP⟩ := Finset.mem_filter.mp hi
  obtain ⟨his, hiM⟩ := Finset.mem_filter.mp hiA
  exact ⟨i, his, hiM, hiP, hieq.symm⟩

/-- **The inactive pieces of an n-ary max are eventually strictly below it** (the explicit
neighbourhood lemma of condition 2, n-ary form). -/
theorem eventually_lt_sup'_of_inactive {ι : Type*} {s : Finset ι} (hs : s.Nonempty)
    {g : ι → ℝ → ℝ} {p q : ι → ℝ}
    (hexp : ∀ i ∈ s, HasRightExpansionAt (g i) (p i) (q i))
    {i₀ : ι} (hi₀ : i₀ ∈ s) (hlt : g i₀ 0 < s.sup' hs fun j => g j 0) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), g i₀ t < s.sup' hs fun j => g j t := by
  have hA := active_nonempty hs g
  have hB := tie_nonempty hA p
  have hsup := sup'_hasRightExpansionAt hs hexp hA hB
  exact eventually_lt_of_value_lt hsup (hexp i₀ hi₀) hlt

end Nonsmooth

end GlobalizationProofs
