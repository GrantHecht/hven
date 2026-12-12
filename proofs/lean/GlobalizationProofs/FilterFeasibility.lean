import GlobalizationProofs.FunnelConvergence

/-!
# G4: the feasibility half of the filter method's convergence (W&B05 Lemmas 5, 6 and Theorem 1)

W&B05 Theorem 1: under Assumptions G, `lim θ(x_k) = 0` for Algorithm I. Its proof uses Lemma 5
(finitely many augmentations ⇒ θ → 0, from (9), (11) and Lemma 1's bound `M_m` on the model),
Lemma 6 (along augmenting iterates θ → 0; proved in Fletcher, Leyffer & Toint 2002, Lemma 3.3,
by an area/packing argument), and a subsequence argument with (33)–(35). Of Assumptions G only
two consequences are used, and they are the hypotheses here: the objective is bounded below
along the run, and the model slope is bounded, `|g_kᵀd_k| ≤ M` (W&B05 Lemma 1 for model (10);
for hven's Lagrangian model, `T4_lemma1` under bounded multipliers). W&B05 Lemma 4 (28) is NOT
needed for this half. Restoration is the oracle step of `RefStep` (W&B05 step 8 augments the
filter, as `RefStep.restore` does).

Two deviations in the proof, both simplifications:
* Lemma 6 is proved by pigeonhole on the θ-axis alone (cells of width `γ_θ ε`): two augmenting
  iterates with θ ≥ ε in the same cell must be separated in φ by `γ_φ ε`, so infinitely many
  would drive φ to −∞. This needs only φ bounded below (as W&B05 Lemma 6 states), not above.
* The subsequence argument (32)–(35) is replaced by a direct chain: after the last augmenting
  iterate with θ ≥ ε, every iterate with θ ≥ ε is followed by another one with φ smaller by
  `c ε^{s_θ}`.
-/

namespace GlobalizationProofs

open Filter Topology

section WB

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- Per-step classification of a reference filter step: an f-type step keeps the filter and
certifies W&B05 (31), `φ_k − φ_{k+1} ≥ c θ_k^{s_θ}` with `c = η δ M^{1−s_f}`; otherwise the filter
is augmented by the current iterate's region (W&B05 (13); restoration included). -/
theorem filter_step_class (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    {st st' : St X (Set (ℝ × ℝ))} (hs : |s st.x| ≤ M) (h : FilterRef P η D st st') :
    η * P.δ / M ^ (P.sφ - 1) * (curM D st).θ ^ P.sθ ≤ (curM D st).φ - (curM D st').φ ∨
      st'.s = st.s ∪ P.openRegion (curM D st) := by
  cases h with
  | f α hα hf =>
    have h1 := hf.2.1; have h2 := hf.2.2
    rw [hlin] at h1 h2
    exact Or.inl (wb_cert P hη hM _ _ hα hs h1 h2)
  | h α _ _ => exact Or.inr rfl
  | restore y _ _ _ => exact Or.inr rfl

/-- The separation property every later iterate has from an augmenting one (T1 (i)+(ii)). -/
theorem filter_separation {seq : ℕ → St X (Set (ℝ × ℝ))}
    (hrun : IsRun (FilterRef P η D) seq) (h0 : FilterInit P D (seq 0)) {i j : ℕ} (hij : i < j)
    (haug : (seq (i + 1)).s = (seq i).s ∪ P.openRegion (curM D (seq i))) :
    ¬ ((1 - P.γθ) * (curM D (seq i)).θ < (curM D (seq j)).θ ∧
      (curM D (seq i)).φ - P.γφ * (curM D (seq i)).θ < (curM D (seq j)).φ) := by
  intro hin
  have hT := T1_filter_invariant P η D hrun h0 j
  exact hT.1 (hT.2.1 (i + 1) hij (haug ▸ Or.inr hin))

/-- **W&B05 Lemma 6 (pigeonhole form).** Along a reference filter run from `F_0` with `φ` bounded
below, for every `ε > 0` only finitely many iterations augment the filter at an iterate with
`θ ≥ ε`. -/
theorem filter_aug_finite {seq : ℕ → St X (Set (ℝ × ℝ))}
    (hrun : IsRun (FilterRef P η D) seq) (h0 : FilterInit P D (seq 0)) {L : ℝ}
    (hbdd : ∀ k, L ≤ (curM D (seq k)).φ) {ε : ℝ} (hε : 0 < ε) :
    Set.Finite {i | (seq (i + 1)).s = (seq i).s ∪ P.openRegion (curM D (seq i)) ∧
      ε ≤ (curM D (seq i)).θ} := by
  by_contra hinf
  set S := {i | (seq (i + 1)).s = (seq i).s ∪ P.openRegion (curM D (seq i)) ∧
      ε ≤ (curM D (seq i)).θ} with hSdef
  have hw : 0 < P.γθ * ε := mul_pos P.hγθ0 hε
  set B := ⌊P.θmax / (P.γθ * ε)⌋₊
  have : Infinite S := Set.infinite_coe_iff.mpr hinf
  have hθlt : ∀ k, (curM D (seq k)).θ < P.θmax := fun k => (T1_filter_invariant P η D hrun h0 k).2.2.2
  let f : S → Fin (B + 1) := fun i => ⟨⌊(curM D (seq i.1)).θ / (P.γθ * ε)⌋₊,
    Nat.lt_succ_of_le (Nat.floor_le_floor (div_le_div_of_nonneg_right (hθlt i.1).le hw.le))⟩
  obtain ⟨y, hy⟩ := Finite.exists_infinite_fiber f
  have hT : (Subtype.val '' (f ⁻¹' {y})).Infinite :=
    (Set.infinite_coe_iff.mp hy).image Subtype.val_injective.injOn
  -- two members of the fiber, in index order, are φ-separated by γ_φ ε
  have key : ∀ i ∈ Subtype.val '' (f ⁻¹' {y}), ∀ j ∈ Subtype.val '' (f ⁻¹' {y}), i < j →
      (curM D (seq j)).φ ≤ (curM D (seq i)).φ - P.γφ * ε := by
    rintro _ ⟨⟨i, hiS⟩, hi, rfl⟩ _ ⟨⟨j, hjS⟩, hj, rfl⟩ hij
    simp only [Set.mem_preimage, Set.mem_singleton_iff, f, Fin.ext_iff] at hi hj
    have hθi := hiS.2
    have hθj := hjS.2
    have hcell : (curM D (seq i)).θ < (curM D (seq j)).θ + P.γθ * ε := by
      have h1 := Nat.lt_floor_add_one ((curM D (seq i)).θ / (P.γθ * ε))
      have h2 := Nat.floor_le (div_nonneg (curM D (seq j)).θ_nonneg hw.le)
      rw [hi, ← hj] at h1
      have : (curM D (seq i)).θ / (P.γθ * ε) < (curM D (seq j)).θ / (P.γθ * ε) + 1 := by linarith
      rw [div_lt_iff₀ hw, add_mul, div_mul_cancel₀ _ hw.ne', one_mul] at this
      exact this
    have hsep := filter_separation P η D hrun h0 hij hiS.1
    have hfirst : (1 - P.γθ) * (curM D (seq i)).θ < (curM D (seq j)).θ := by
      nlinarith [mul_le_mul_of_nonneg_left hθi P.hγθ0.le]
    have := not_and.mp hsep hfirst
    push Not at this
    nlinarith [mul_le_mul_of_nonneg_left hθi P.hγφ0.le]
  obtain ⟨t0, ht0⟩ := hT.nonempty
  have chain : ∀ m : ℕ, ∃ j ∈ Subtype.val '' (f ⁻¹' {y}),
      (curM D (seq j)).φ ≤ (curM D (seq t0)).φ - m * (P.γφ * ε) := by
    intro m
    induction m with
    | zero => exact ⟨t0, ht0, by simp⟩
    | succ m ih =>
      obtain ⟨j, hj, hφj⟩ := ih
      obtain ⟨j', hj', hlt⟩ := hT.exists_gt j
      refine ⟨j', hj', ?_⟩
      have := key j hj j' hj' hlt
      push_cast; linarith
  obtain ⟨m, hm⟩ := exists_nat_gt (((curM D (seq t0)).φ - L) / (P.γφ * ε))
  obtain ⟨j, _, hφj⟩ := chain m
  rw [div_lt_iff₀ (mul_pos P.hγφ0 hε)] at hm
  linarith [hbdd j]

/-- **W&B05 Theorem 1 (the feasibility half of the filter method's global convergence).** Along
every run of the reference filter relation (W&B05 Algorithm I with the open region (13),
over-approximated per `RefStep`, restoration as the augmenting oracle) from `F_0`, with `η > 0`,
`φ` bounded below along the run, the model LINEAR (W&B05 (10), `D.Linear s`) and its slope
bounded, `|g_kᵀd_k| ≤ M`: `θ(x_k) → 0`. -/
theorem WB_theorem1 (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    {seq : ℕ → St X (Set (ℝ × ℝ))}
    (hrun : IsRun (FilterRef P η D) seq) (h0 : FilterInit P D (seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  classical
  obtain ⟨L, hL⟩ := hbdd
  set c := η * P.δ / M ^ (P.sφ - 1) with hcdef
  have hc : 0 < c := div_pos (mul_pos hη P.hδ) (Real.rpow_pos_of_pos hM _)
  have hsθ : 0 < P.sθ := by linarith [P.hsθ]
  have hcls := fun k => filter_step_class P η D hη hM hlin (hslope k) (hrun k)
  set Aug : ℕ → Prop := fun k => (seq (k + 1)).s = (seq k).s ∪ P.openRegion (curM D (seq k))
  have hθlt : ∀ k, (curM D (seq k)).θ < P.θmax :=
    fun k => (T1_filter_invariant P η D hrun h0 k).2.2.2
  by_cases hfin : ∃ K1, ∀ k ≥ K1, ¬ Aug k
  · -- W&B05 Lemma 5
    obtain ⟨K1, hK1⟩ := hfin
    refine funnel_seq_feasible (K := K1) (ρ := 0) (c := c) (p := P.sθ) (L := L)
      (τ := fun _ => P.θmax) zero_lt_one hc hsθ
      (fun k _ => ⟨(curM D (seq k)).θ_nonneg, (hθlt k).le⟩) (fun k _ => hL k) (fun k hk => ?_)
    exact Or.inr ⟨le_rfl, (hcls k).resolve_right (hK1 k hk)⟩
  push Not at hfin
  by_contra hnt
  -- a level ε that θ reaches infinitely often
  obtain ⟨ε, hε, hfreq⟩ : ∃ ε > 0, ∀ N, ∃ k ≥ N, ε ≤ (curM D (seq k)).θ := by
    rw [Metric.tendsto_atTop] at hnt
    push Not at hnt
    obtain ⟨ε, hε, h⟩ := hnt
    refine ⟨ε, hε, fun N => ?_⟩
    obtain ⟨k, hk, hd⟩ := h N
    simp only [hSeq] at hd
    rw [Real.dist_eq, sub_zero, abs_of_nonneg (curM D (seq k)).θ_nonneg] at hd
    exact ⟨k, hk, hd⟩
  -- after K0, augmenting iterates have θ < ε (Lemma 6)
  obtain ⟨K0, hK0⟩ := (filter_aug_finite P η D hrun h0 hL hε).bddAbove
  have haugsmall : ∀ l > K0, Aug l → (curM D (seq l)).θ < ε := by
    intro l hl ha
    by_contra hge; push Not at hge
    exact absurd (hK0 ⟨ha, hge⟩) (not_le.mpr hl)
  have hcert : ∀ k, ¬ Aug k → c * (curM D (seq k)).θ ^ P.sθ ≤
      (curM D (seq k)).φ - (curM D (seq (k + 1))).φ := fun k hk => (hcls k).resolve_right hk
  -- the descent step of the chain
  have hnext : ∀ k > K0, ε ≤ (curM D (seq k)).θ → ∃ k' > K0, ε ≤ (curM D (seq k')).θ ∧
      (curM D (seq k')).φ ≤ (curM D (seq k)).φ - c * ε ^ P.sθ := by
    intro k hk hθk
    have hnk : ¬ Aug k := fun ha => absurd (haugsmall k hk ha) (not_lt.mpr hθk)
    have hdec : (curM D (seq (k + 1))).φ ≤ (curM D (seq k)).φ - c * ε ^ P.sθ := by
      have := hcert k hnk
      have := mul_le_mul_of_nonneg_left
        (Real.rpow_le_rpow hε.le hθk hsθ.le) hc.le
      linarith
    have hex : ∃ l, k < l ∧ Aug l := by
      obtain ⟨l, hl, ha⟩ := hfin (k + 1); exact ⟨l, by omega, ha⟩
    set l := Nat.find hex with hldef
    have hl := Nat.find_spec hex
    have hmono : ∀ d, k + 1 + d ≤ l → (curM D (seq (k + 1 + d))).φ ≤ (curM D (seq (k + 1))).φ := by
      intro d
      induction d with
      | zero => intro _; exact le_rfl
      | succ d ih =>
        intro hd
        have hna : ¬ Aug (k + 1 + d) := fun ha =>
          Nat.find_min hex (show k + 1 + d < l by omega) ⟨by omega, ha⟩
        have := hcert _ hna
        have hnn : 0 ≤ c * (curM D (seq (k + 1 + d))).θ ^ P.sθ :=
          mul_nonneg hc.le (Real.rpow_nonneg (curM D (seq _)).θ_nonneg _)
        rw [show k + 1 + (d + 1) = k + 1 + d + 1 by omega]
        linarith [ih (by omega)]
    have hφl : (curM D (seq l)).φ ≤ (curM D (seq (k + 1))).φ := by
      have := hmono (l - (k + 1)) (by omega)
      rwa [show k + 1 + (l - (k + 1)) = l by omega] at this
    obtain ⟨k', hk', hθk'⟩ := hfreq (l + 1)
    refine ⟨k', by omega, hθk', ?_⟩
    have hsep := filter_separation P η D hrun h0 (show l < k' by omega) hl.2
    have hθl := haugsmall l (by omega) hl.2
    have hfirst : (1 - P.γθ) * (curM D (seq l)).θ < (curM D (seq k')).θ := by
      nlinarith [P.hγθ0, (curM D (seq l)).θ_nonneg]
    have := not_and.mp hsep hfirst
    push Not at this
    nlinarith [P.hγφ0, (curM D (seq l)).θ_nonneg]
  obtain ⟨k0, hk0, hθk0⟩ := hfreq (K0 + 1)
  have chain : ∀ m : ℕ, ∃ k > K0, ε ≤ (curM D (seq k)).θ ∧
      (curM D (seq k)).φ ≤ (curM D (seq k0)).φ - m * (c * ε ^ P.sθ) := by
    intro m
    induction m with
    | zero => exact ⟨k0, by omega, hθk0, by simp⟩
    | succ m ih =>
      obtain ⟨k, hk, hθ, hφ⟩ := ih
      obtain ⟨k', hk', hθ', hφ'⟩ := hnext k hk hθ
      exact ⟨k', hk', hθ', by push_cast; linarith⟩
  have hpos : 0 < c * ε ^ P.sθ := mul_pos hc (Real.rpow_pos_of_pos hε _)
  obtain ⟨m, hm⟩ := exists_nat_gt (((curM D (seq k0)).φ - L) / (c * ε ^ P.sθ))
  obtain ⟨k, _, _, hφ⟩ := chain m
  rw [div_lt_iff₀ hpos] at hm
  linarith [hL k]

end WB

end GlobalizationProofs
