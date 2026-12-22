import GlobalizationProofs.IpmV021Commit
import GlobalizationProofs.LsSlack
import GlobalizationProofs.LsMixed

/-!
# The charged round-off slack: sharper hypotheses, periods, and steps without a test

Additions to `LsMixed`.

1. `charged_step_debt`: after a step the debt is at most the slack of that step, with no bound over
   the run.
2. `charged_no_cycle_all`, `debt_no_cycle_all`: no bound of the slacks is needed for "no cycle",
   because periodic measures have bounded slacks.
3. `charged_no_period_owing`: under the charged rule no run is eventually periodic in
   `(θ, φ - e)`. `measures_can_repeat` (RULE-LEVEL): in `(θ, φ)` it can be.
4. `charged_step_owing`, `charged_tail`: finitely many steps of any other kind do no harm to
   `θ → 0`.
5. `charged_tail_rel`, `charged_theta_tendsto_rel`, `funnel_theta_tendsto_rel`: for a slack
   `ρ |φ(x_k)|` with a small `ρ` it is enough that `φ` is bounded BELOW on the run, as in
   `WB_theorem1` and `KLV_theorem1`. For `ρ = 10 · 2⁻⁵²` the condition on `ρ` holds whenever
   `η κ ≤ 1`.

**Scope.** As `LsMixed`: exact reals, one barrier parameter, accepted steps only. The two tail
theorems ask this only from an iterate `K` on.
-/

namespace GlobalizationProofs

namespace LsSlack

open Filter Topology

variable {X : Type} {P : FilterParams} {η κ : ℝ} {δ : Meas → ℝ} {D : LSData X} {m : ℕ → ℝ}
  {seq : ℕ → DSt X (Set (ℝ × ℝ))}

/-! ## The debt after one step -/

/-- After a charged step the debt is between zero and the slack of that step. -/
theorem charged_step_debt {mk : ℝ} {st st' : DSt X (Set (ℝ × ℝ))}
    (h : ChargedStep P η κ δ D mk st st') (hδ : 0 ≤ δ (D.meas st.x)) :
    0 ≤ st'.e ∧ st'.e ≤ δ (D.meas st.x) := by
  have hc : ∀ t : Meas, chargedProgress P δ (D.meas st.x) t st.e →
      0 ≤ chargeNext P (D.meas st.x) t st.e ∧
        chargeNext P (D.meas st.x) t st.e ≤ δ (D.meas st.x) := fun t hp => by
    refine ⟨chargeNext_nonneg _ _ _, ?_⟩
    unfold chargeNext
    split_ifs with h
    · exact hδ
    · exact max_le hδ (hp.resolve_left h)
  cases h with
  | f _ α _ _ _ ha =>
    refine ⟨le_max_left _ _, max_le hδ (ha.trans ?_)⟩
    split_ifs
    · exact le_rfl
    · exact hδ
  | h _ _ _ _ _ hp => exact hc _ hp
  | restore _ _ _ _ hp => exact hc _ hp

/-! ## Periods -/

private theorem bdd_of_periodic {d : ℕ → ℝ} (h0 : ∀ k, 0 ≤ d k) {K p : ℕ} (hp : 0 < p)
    (hper : ∀ k ≥ K, d (k + p) = d k) : ∃ Δ, ∀ k, d k ≤ Δ := by
  refine ⟨∑ i ∈ Finset.range (K + p), d i, fun k => ?_⟩
  induction k using Nat.strong_induction_on with
  | _ k ih =>
    by_cases hk : k < K + p
    · exact Finset.single_le_sum (f := d) (fun i _ => h0 i) (Finset.mem_range.mpr hk)
    · have h1 := hper (k - p) (by omega)
      rw [show k - p + p = k by omega] at h1
      rw [h1]; exact ih _ (by omega)

private theorem slack_periodic {x : ℕ → X} {K p : ℕ}
    (h : ∀ k ≥ K, (D.meas (x (k + p))).pair = (D.meas (x k)).pair ∧ m (k + p) = m k) :
    ∀ k ≥ K, δ (D.meas (x (k + p))) = δ (D.meas (x k)) := by
  intro k hk
  have h1 := (h k hk).1
  have h2 : D.meas (x (k + p)) = D.meas (x k) := by
    have h3 := congrArg Prod.fst h1
    have h4 := congrArg Prod.snd h1
    revert h3 h4
    generalize D.meas (x (k + p)) = a
    generalize D.meas (x k) = b
    rintro h3 h4
    cases a; cases b
    simp only [Meas.pair] at h3 h4
    subst h3; subst h4; rfl
  rw [h2]

/-- `charged_no_cycle` without a bound on the slacks. -/
theorem charged_no_cycle_all (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) (hη : 0 < η)
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x))
    (hL4 : ∀ k, (D.meas (seq k).x).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (D.meas (seq (k + p)).x).pair = (D.meas (seq k).x).pair ∧ m (k + p) = m k := by
  rintro ⟨K, p, hp, hper⟩
  obtain ⟨Δ, hΔ⟩ := bdd_of_periodic hδ hp (slack_periodic (x := fun k => (seq k).x) hper)
  exact charged_no_cycle h0 hrun hη (fun k => ⟨hδ k, hΔ k⟩) hL4 ⟨K, p, hp, hper⟩

/-- `debt_no_cycle` without a bound on the slacks. -/
theorem debt_no_cycle_all {u : Meas → Meas → ℝ → ℝ}
    (hu : ∀ c t e, 0 ≤ e → 0 ≤ u c t e ∧ u c t e ≤ e) (h0 : (seq 0).e = 0)
    (hrun : ∀ k, DebtStep (P.strategy P.openRegion) η κ δ D u (m k) (seq k) (seq (k + 1)))
    (hη : 0 < η) (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x))
    (hL4 : ∀ k, (D.meas (seq k).x).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (D.meas (seq (k + p)).x).pair = (D.meas (seq k).x).pair ∧ m (k + p) = m k := by
  rintro ⟨K, p, hp, hper⟩
  obtain ⟨Δ, hΔ⟩ := bdd_of_periodic hδ hp (slack_periodic (x := fun k => (seq k).x) hper)
  exact debt_no_cycle P hu h0 hrun hη (fun k => ⟨hδ k, hΔ k⟩) hL4 ⟨K, p, hp, hper⟩

/-- **No period in `(θ, φ - e)`**, the exact analogue of `filter_no_cycle`, without the promises and
without a hypothesis on the slack. -/
theorem charged_no_period_owing (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) (hη : 0 < η)
    (hL4 : ∀ k, (D.meas (seq k).x).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (owing (D.meas (seq (k + p)).x) (seq (k + p)).e).pair =
      (owing (D.meas (seq k).x) (seq k).e).pair :=
  filter_no_cycle P η (owingLS P η D) hη (charged_isRun h0 hrun).1 (charged_isRun h0 hrun).2 hL4

/-- Data with constant measures `(0, 1)` and promises `2⁻ᵏ/4`. -/
noncomputable def constLS : LSData ℕ where
  meas _ := ⟨0, 1, le_rfl⟩
  trial k _ := k + 1
  model k α := α * -(1 / 4 * (1 / 2) ^ k)

/-- **RULE-LEVEL. The measures `(θ, φ)` alone can repeat for ever** under the charged rule, here
they are constant: null steps whose promises have a small sum are all accepted. So
`filter_no_cycle`, read literally, is false for this rule. Degenerate: `θ = 0`, a constant slack,
abstract data. -/
theorem measures_can_repeat (P : FilterParams) (hP : 0 < P.θmax) {η κ : ℝ} (hη : 0 < η)
    (hη1 : η ≤ 1) (hκ : 1 ≤ κ) :
    ∃ (m : ℕ → ℝ) (seq : ℕ → DSt ℕ (Set (ℝ × ℝ))), DebtInit P constLS (seq 0) ∧
      (∀ k, ChargedStep P η κ (fun _ => 1) constLS (m k) (seq k) (seq (k + 1))) ∧
      (∀ k α, 0 < α → constLS.model (seq k).x α < 0) ∧
      ∀ k, (constLS.meas (seq (k + 1)).x).pair = (constLS.meas (seq k).x).pair := by
  let e : ℕ → ℝ := fun k => η * (1 / 2 * (1 - (1 / 2) ^ k))
  have hp : ∀ k : ℕ, 0 < ((1 : ℝ) / 2) ^ k ∧ ((1 : ℝ) / 2) ^ k ≤ 1 := fun k =>
    ⟨by positivity, pow_le_one₀ (by norm_num) (by norm_num)⟩
  refine ⟨fun k => -constLS.model k 1, fun k => ⟨k, P.F0, e k⟩, ⟨rfl, hP, by simp [e]⟩, fun k => ?_,
    fun k α hα => ?_, fun _ => rfl⟩
  · have ho : owed η 1 1 (-constLS.model k 1) (e k) = e (k + 1) := by
      simp only [owed, constLS, e, pow_succ]; ring
    have he0 : 0 ≤ e (k + 1) := mul_nonneg hη.le (by linarith [(hp (k + 1)).2])
    have he1 : e (k + 1) ≤ 1 := by
      have := mul_le_mul hη1 (show 1 / 2 * (1 - (1 / 2 : ℝ) ^ (k + 1)) ≤ 1 by
        linarith [(hp (k + 1)).1]) (by linarith [(hp (k + 1)).2]) zero_le_one
      simpa [e] using this
    have h := ChargedStep.f (P := P) (η := η) (κ := κ) (δ := fun _ => 1) (D := constLS)
      ⟨k, P.F0, e k⟩ 1 one_pos (show ¬ P.θmax ≤ (0 : ℝ) from not_le.mpr hP) (by
        have hm : constLS.model k 1 < 0 := by simp only [constLS]; linarith [(hp k).1]
        refine ⟨hm, ?_⟩
        show P.δ * (0 : ℝ) ^ P.sθ < _
        rw [Real.zero_rpow (by linarith [P.hsθ]), mul_zero, Real.one_rpow, mul_one]
        exact Real.rpow_pos_of_pos (by linarith) _) (by
        show carryAccept η κ 1 1 1 (-constLS.model k 1) (e k)
        unfold carryAccept
        rw [ho, ite_eq_left (by simp only [constLS]; linarith [(hp k).2])]
        exact he1)
    have h2 : debtNext η 1 1 (-constLS.model k 1) (e k) = e (k + 1) := by
      unfold debtNext; rw [ho, max_eq_right he0]
    change ChargedStep P η κ (fun _ => 1) constLS (-constLS.model k 1) ⟨k, P.F0, e k⟩
      ⟨k + 1, P.F0, debtNext η 1 1 (-constLS.model k 1) (e k)⟩ at h
    rw [h2] at h
    exact h
  · show α * -(1 / 4 * (1 / 2 : ℝ) ^ k) < 0
    nlinarith [mul_pos hα (hp k).1]

/-! ## Finitely many steps without a test -/

private theorem owing_not_mem {s : Set (ℝ × ℝ)} (hs : FilterParams.UpClosed s) {t : Meas} {e : ℝ}
    (he : 0 ≤ e) (h : t.pair ∉ s) : (owing t e).pair ∉ s := fun hin =>
  h (hs _ hin _ le_rfl (by show t.φ - e ≤ t.φ; linarith))

/-- After ONE charged step the pair `(θ, φ - e)` is outside the filter, whatever it was before. -/
theorem charged_step_owing {mk : ℝ} {st st' : DSt X (Set (ℝ × ℝ))}
    (hs : FilterParams.UpClosed st.s) (h : ChargedStep P η κ δ D mk st st') :
    FilterParams.UpClosed st'.s ∧ st.s ⊆ st'.s ∧ (owing (D.meas st'.x) st'.e).pair ∉ st'.s := by
  have hc : ∀ t : Meas, t.pair ∉ st.s → (owing t (chargeNext P (D.meas st.x) t st.e)).pair ∉
      st.s ∪ P.openRegion (owing (D.meas st.x) st.e) := by
    rintro t ht (hin | hin)
    · exact owing_not_mem hs (chargeNext_nonneg _ _ _) ht hin
    · have h1 : (1 - P.γθ) * (D.meas st.x).θ < t.θ := hin.1
      have h2 : (D.meas st.x).φ - st.e - P.γφ * (D.meas st.x).θ <
          t.φ - chargeNext P (D.meas st.x) t st.e := hin.2
      have h3 : overrun P (D.meas st.x) t st.e ≤ chargeNext P (D.meas st.x) t st.e := by
        unfold chargeNext; rw [ite_eq_right (not_le.mpr h1)]; exact le_max_right _ _
      unfold overrun at h3
      linarith
  have hu := FilterParams.upClosed_union hs (P.upClosed_openRegion (owing (D.meas st.x) st.e))
  cases h with
  | f _ _ _ hm => exact ⟨hs, subset_rfl, owing_not_mem hs (le_max_left _ _) hm⟩
  | h _ _ _ hm => exact ⟨hu, Set.subset_union_left, hc _ hm⟩
  | restore _ _ _ hm => exact ⟨hu, Set.subset_union_left, hc _ hm⟩

private theorem tail_core {K : ℕ}
    (hrun : ∀ k ≥ K, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1)))
    (hup : FilterParams.UpClosed (seq K).s) (hF0 : P.F0 ⊆ (seq K).s) (n : ℕ) :
    FilterParams.UpClosed (seq (K + n)).s ∧ P.F0 ⊆ (seq (K + n)).s ∧
      (0 < n → (owing (D.meas (seq (K + n)).x) (seq (K + n)).e).pair ∉ (seq (K + n)).s) := by
  induction n with
  | zero => exact ⟨hup, hF0, fun h => absurd h (lt_irrefl 0)⟩
  | succ n ih =>
    have h := charged_step_owing ih.1 (hrun (K + n) (Nat.le_add_right _ _))
    exact ⟨h.1, ih.2.1.trans h.2.1, fun _ => h.2.2⟩

private theorem tail_tendsto {K : ℕ}
    (hrun : ∀ k ≥ K, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1)))
    (hup : FilterParams.UpClosed (seq K).s) (hF0 : P.F0 ⊆ (seq K).s) (hη : 0 < η) {L M : ℝ}
    (hL : ∀ n, L ≤ (D.meas (seq (K + 1 + n)).x).φ - (seq (K + 1 + n)).e) (hM : 0 < M)
    {s : X → ℝ} (hlin : D.Linear s) (hslope : ∀ k ≥ K, |s (seq k).x| ≤ M) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  have hc := tail_core hrun hup hF0
  have hR : IsRun (FilterRef P η (owingLS P η D)) (fun n => asRef (seq (K + 1 + n))) := fun n =>
    charged_refStep (by rw [Nat.add_assoc]; exact (hc (1 + n)).1) (hrun (K + 1 + n) (by omega))
  have h := IpmV021.WB_theorem1_from P η (owingLS P η D) hη hM (s := fun p => s p.1)
    (fun p α => hlin p.1 α) hR (hc 1).2.1 ((hc 1).2.2 one_pos) ⟨L, hL⟩
    (fun n => hslope _ (by omega))
  have h2 : Tendsto (fun n => (D.meas (seq (n + (K + 1))).x).θ) atTop (𝓝 0) := by
    refine h.congr fun n => ?_
    rw [Nat.add_comm n (K + 1)]; rfl
  exact (tendsto_add_atTop_iff_nat (K + 1)).mp h2

/-- **Finitely many steps of any other kind do no harm to `θ → 0`.** From the iterate `K` on every
step is a charged step, and the bounds are asked from `K` on only. Of the iterate `K` it is only
asked that the filter is up-closed and contains `F_0`: the point may lie in the filter, the debt may
be any number, and nothing is asked of the steps before `K`. So `K` can be the first iterate after
the last step without a test, after the last removal of filter entries, or after the last change of
the barrier parameter. Infinitely many such events are not covered. -/
theorem charged_tail (K : ℕ)
    (hrun : ∀ k ≥ K, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1)))
    (hup : FilterParams.UpClosed (seq K).s) (hF0 : P.F0 ⊆ (seq K).s) (hη : 0 < η) {Δ L M : ℝ}
    (hδ : ∀ k ≥ K, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ)
    (hL : ∀ k ≥ K, L ≤ (D.meas (seq k).x).φ) (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    (hslope : ∀ k ≥ K, |s (seq k).x| ≤ M) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  refine tail_tendsto hrun hup hF0 hη (L := L - Δ) (fun n => ?_) hM hlin hslope
  have h1 := charged_step_debt (hrun (K + n) (by omega)) (hδ (K + n) (by omega)).1
  rw [show K + n + 1 = K + 1 + n by ring] at h1
  linarith [hL (K + 1 + n) (by omega), h1.2, (hδ (K + n) (by omega)).2]

/-! ## The slack `ρ |φ|`: `φ` need only be bounded below -/

/-- If the slack is `ρ |φ|` and `φ` is bounded below, a large debt goes with a large `φ`. -/
private theorem owing_bdd {φ e : ℕ → ℝ} {ρ q G L : ℝ} (hρ0 : 0 ≤ ρ) (hq : 0 ≤ q)
    (hρ : q + 2 * ρ ≤ 1 / 2) (hL : ∀ n, L ≤ φ n) (h1 : ∀ n, e (n + 1) ≤ ρ * |φ n|)
    (h2 : ∀ n, e (n + 1) ≤ max 0 (φ (n + 1) - φ n + G + q * |φ n| + e n)) :
    ∃ L', ∀ n, L' ≤ φ n - e n := by
  set c := max |L| (2 * G)
  set b := max (max 0 (e 0)) (ρ * c)
  have hb0 : 0 ≤ b := (le_max_left _ _).trans (le_max_left _ _)
  have hneg : ∀ n, φ n < 0 → |φ n| ≤ |L| := fun n hn => by
    rw [abs_of_neg hn]; linarith [neg_abs_le L, hL n]
  have key : ∀ n, e n ≤ 2 * ρ * |φ n| + b := by
    intro n
    induction n with
    | zero =>
      have : 0 ≤ 2 * ρ * |φ 0| := by positivity
      linarith [(le_max_right 0 (e 0)).trans (le_max_left _ (ρ * c))]
    | succ n ih =>
      have h0 : 0 ≤ 2 * ρ * |φ (n + 1)| := by positivity
      by_cases hc : |φ n| ≤ 2 * |φ (n + 1)| + c
      · have h3 := mul_le_mul_of_nonneg_left hc hρ0
        linarith [h1 n, le_max_right (max 0 (e 0)) (ρ * c)]
      · rw [not_le] at hc
        have hcL : |L| ≤ c := le_max_left _ _
        have hcG : 2 * G ≤ c := le_max_right _ _
        have hpos : 0 ≤ φ n := by
          by_contra hn
          linarith [hneg n (not_le.mp hn), abs_nonneg (φ (n + 1))]
        have h3 := h2 n
        rw [abs_of_nonneg hpos] at h3 hc ih
        refine h3.trans (max_le (by linarith) ?_)
        have h4 := mul_le_mul_of_nonneg_right hρ hpos
        linarith [le_abs_self (φ (n + 1))]
  refine ⟨-(2 * |L|) - b, fun n => ?_⟩
  have h3 := key n
  rcases lt_or_ge (φ n) 0 with h | h
  · have h4 := hneg n h
    have h5 : 2 * ρ * |φ n| ≤ 1 / 2 * |φ n| :=
      mul_le_mul_of_nonneg_right (by linarith) (abs_nonneg _)
    rw [abs_of_neg h] at h3 h4 h5
    linarith [abs_nonneg L]
  · have h5 : 2 * ρ * |φ n| ≤ 1 / 2 * |φ n| :=
      mul_le_mul_of_nonneg_right (by linarith) (abs_nonneg _)
    rw [abs_of_nonneg h] at h3 h5
    linarith [abs_nonneg L]

private theorem f_debt_rel {η κ ρ F Ft mk e G : ℝ} (hη : 0 ≤ η)
    (hG : 0 ≤ G) (h : carryAccept η κ (ρ * |F|) F Ft mk e) :
    debtNext η F Ft mk e ≤ max 0 (Ft - F + G + η * κ * ρ * |F| + e) := by
  unfold carryAccept at h
  unfold debtNext
  split_ifs at h with hm
  · refine max_le_max le_rfl ?_
    unfold owed
    have := mul_le_mul_of_nonneg_left hm hη
    linarith
  · rw [max_eq_left h]; exact le_max_left _ _

/-- **`charged_tail` for a slack `ρ |φ(x_k)|`**, with `φ` bounded below only. -/
theorem charged_tail_rel {ρ : ℝ} (hρ0 : 0 ≤ ρ) (hκ : 0 ≤ κ) (hρ : η * κ * ρ + 2 * ρ ≤ 1 / 2)
    (K : ℕ)
    (hrun : ∀ k ≥ K, ChargedStep P η κ (fun c => ρ * |c.φ|) D (m k) (seq k) (seq (k + 1)))
    (hup : FilterParams.UpClosed (seq K).s) (hF0 : P.F0 ⊆ (seq K).s) (hη : 0 < η) {L M : ℝ}
    (hL : ∀ k ≥ K, L ≤ (D.meas (seq k).x).φ) (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s)
    (hslope : ∀ k ≥ K, |s (seq k).x| ≤ M) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  have hc := tail_core hrun hup hF0
  have hθ : ∀ n, (D.meas (seq (K + 1 + n)).x).θ < P.θmax := fun n => by
    by_contra h
    have h1 := hc (1 + n)
    rw [← Nat.add_assoc] at h1
    exact h1.2.2 (by omega) (h1.2.1 (not_lt.mp h))
  have hmax : 0 ≤ P.θmax := (D.meas (seq (K + 1 + 0)).x).θ_nonneg.trans (hθ 0).le
  have hG : 0 ≤ P.γφ * P.θmax := mul_nonneg P.hγφ0.le hmax
  have hq : 0 ≤ η * κ * ρ := by positivity
  obtain ⟨L', hL'⟩ := owing_bdd (φ := fun n => (D.meas (seq (K + 1 + n)).x).φ)
    (e := fun n => (seq (K + 1 + n)).e) hρ0 hq hρ (fun n => hL _ (by omega))
    (fun n => (charged_step_debt (hrun (K + 1 + n) (by omega))
      (mul_nonneg hρ0 (abs_nonneg _))).2) (fun n => by
      have h := hrun (K + 1 + n) (by omega)
      have ht := hθ n
      show (seq (K + 1 + n + 1)).e ≤ max 0 ((D.meas (seq (K + 1 + n + 1)).x).φ - _ + _ + _ + _)
      generalize seq (K + 1 + n + 1) = st' at h ⊢
      generalize m (K + 1 + n) = mk at h
      generalize seq (K + 1 + n) = st at h ht ⊢
      have hc : ∀ t : Meas, chargeNext P (D.meas st.x) t st.e ≤ max 0 (t.φ - (D.meas st.x).φ +
          P.γφ * P.θmax + η * κ * ρ * |(D.meas st.x).φ| + st.e) := fun t => by
        unfold chargeNext
        split_ifs
        · exact le_max_left _ _
        · refine max_le_max le_rfl ?_
          unfold overrun
          have h1 := mul_le_mul_of_nonneg_left ht.le P.hγφ0.le
          have h2 := mul_nonneg hq (abs_nonneg (D.meas st.x).φ)
          linarith
      cases h with
      | f _ α _ _ _ ha => exact f_debt_rel hη.le hG ha
      | h => exact hc _
      | restore => exact hc _)
  exact tail_tendsto hrun hup hF0 hη hL' hM hlin hslope

/-- **`θ → 0` for the charged rule with the slack `ρ |φ(x_k)|`, under the hypotheses of
`WB_theorem1`**: `φ` bounded below and bounded slopes. An upper bound of `φ` is not needed. For
`ρ = 10 · 2⁻⁵²` the slack is `eps10`. -/
theorem charged_theta_tendsto_rel {ρ : ℝ} (hρ0 : 0 ≤ ρ) (hκ : 0 ≤ κ)
    (hρ : η * κ * ρ + 2 * ρ ≤ 1 / 2) (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ (fun c => ρ * |c.φ|) D (m k) (seq k) (seq (k + 1)))
    (hη : 0 < η) {L M : ℝ} (hL : ∀ k, L ≤ (D.meas (seq k).x).φ) (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) :=
  charged_tail_rel hρ0 hκ hρ 0 (fun k _ => hrun k) (by rw [h0.1]; exact P.upClosed_F0)
    h0.1.ge hη (fun k _ => hL k) hM hlin (fun k _ => hslope k)

open Classical in
/-- **`θ → 0` for the funnel with the slack `ρ |φ(x_k)|`**, the debt set to zero at every width
update, under the hypotheses of `KLV_theorem1`: `φ` bounded below. -/
theorem funnel_theta_tendsto_rel {X : Type} (P : FunnelParams) {η κ ρ : ℝ} {D : LSData X}
    {m : ℕ → ℝ} {seq : ℕ → DSt X ℝ} (hρ0 : 0 ≤ ρ) (hκ : 0 ≤ κ) (hρ : η * κ * ρ + 2 * ρ ≤ 1 / 2)
    (hinit : (seq 0).s = P.initWidth (D.meas (seq 0).x).θ)
    (hrun : ∀ k, DebtStep (P.strategy P.klvUpdate) η κ (fun c => ρ * |c.φ|) D (fun _ _ _ => 0)
      (m k) (seq k) (seq (k + 1)))
    (hη : 0 < η) {L : ℝ} (hL : ∀ k, L ≤ (D.meas (seq k).x).φ) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  have hq : 0 ≤ η * κ * ρ := by positivity
  obtain ⟨L', hL'⟩ := owing_bdd (φ := fun n => (D.meas (seq n).x).φ) (e := fun n => (seq n).e)
    (G := 0) hρ0 hq hρ hL (fun n => by
      have h := hrun n
      have h0 : 0 ≤ ρ * |(D.meas (seq n).x).φ| := mul_nonneg hρ0 (abs_nonneg _)
      show (seq (n + 1)).e ≤ _
      generalize seq (n + 1) = st' at h ⊢
      generalize m n = mk at h
      cases h with
      | f _ α _ _ _ ha =>
        refine max_le h0 (ha.trans ?_)
        split_ifs
        · exact le_rfl
        · exact h0
      | h => exact h0
      | restore => exact h0) (fun n => by
      have h := hrun n
      show (seq (n + 1)).e ≤ max 0 ((D.meas (seq (n + 1)).x).φ - _ + _ + _ + _)
      generalize seq (n + 1) = st' at h ⊢
      generalize m n = mk at h
      cases h with
      | f _ α _ _ _ ha => exact f_debt_rel hη.le le_rfl ha
      | h => exact le_max_left _ _
      | restore => exact le_max_left _ _)
  let D' : LSData (X × ℝ) :=
    { meas := fun p => owing (D.meas p.1) p.2
      trial := fun p α => (D.trial p.1 α,
        if P.switching (D.meas p.1) (D.model p.1 α) α then
          debtNext η (D.meas p.1).φ (D.meas (D.trial p.1 α)).φ (-D.model p.1 α) p.2
        else 0)
      model := fun p α => D.model p.1 α }
  let sq : ℕ → St (X × ℝ) ℝ := fun k => ⟨((seq k).x, (seq k).e), (seq k).s⟩
  have hR : IsRun (RefStep (P.strategy P.klvUpdate) η D') sq := by
    intro k
    show RefStep _ _ _ ⟨((seq k).x, (seq k).e), (seq k).s⟩
      ⟨((seq (k + 1)).x, (seq (k + 1)).e), (seq (k + 1)).s⟩
    have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    generalize seq k = st at h ⊢
    cases h with
    | f st α hα hm hsw ha =>
      have hsw' : P.switching (D.meas st.x) (D.model st.x α) α := hsw
      have ht : D'.trial (st.x, st.e) α = (D.trial st.x α,
          debtNext η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e) := by
        simp only [D', ite_eq_left hsw']
      have h1 := RefStep.f (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ α hα ⟨hm, hsw, ?_⟩
      · dsimp only at h1; rw [ht] at h1; exact h1
      · show (D'.meas (D'.trial (st.x, st.e) α)).φ ≤ (D.meas st.x).φ - st.e + η * D.model st.x α
        rw [ht]
        have h3 := le_max_right 0
          (owed η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e)
        show (D.meas (D.trial st.x α)).φ - debtNext _ _ _ _ _ ≤ _
        unfold debtNext
        unfold owed at h3 ⊢
        linarith
    | h st α hα hm hsw hp =>
      have hsw' : ¬ P.switching (D.meas st.x) (D.model st.x α) α := hsw
      have ht : D'.trial (st.x, st.e) α = (D.trial st.x α,
          0) := by
        simp only [D', ite_eq_right hsw']
      have h1 := RefStep.h (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ α hα ⟨hm, hsw, hp⟩
      dsimp only at h1; rw [ht] at h1; exact h1
    | restore st y hθ hm hp =>
      exact RefStep.restore (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ (y, 0) hθ hm hp
  exact KLV_theorem1 P η D' hη hR hinit ⟨L', hL'⟩

end LsSlack

end GlobalizationProofs
