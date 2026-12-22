import GlobalizationProofs.FilterFeasibility

/-!
# A filter line search with a budget of slack accepts

This file studies a rule in the abstract; it does not say that a solver uses it. The rule: a step
that leaves the filter unchanged must pass the exact Armijo test (20), except for at most
`B` f-type steps per barrier problem. Each of these must have a small promise (the gate) and must
pass (20) with the slack `δ`. The test (18) has no slack. After an h-type step the filter stays
unchanged only if (19) and the exact (20) hold; otherwise the filter is augmented.

1. `entry_or_armijo_tendsto`: `θ → 0` from two facts per step.
2. `budget_theta_tendsto`: `θ → 0` for the rule, also with runs of steps without a test (soft steps,
   a restoration) that begin at a point entered in the filter.
3. `budget_no_cycle`: the measures `(θ, φ)` do not become periodic.
4. `slack_count`, `slack_rise`: at most `B` steps use the slack, and `φ` rises through them by at
   most `B` times the largest slack.
5. `detour_without_entry` (RULE-LEVEL): without the entry in 2 the conclusion is false.
6. `budget_run_exists`: a run that meets all hypotheses of 2 and 3.

The data are indexed by the step: nothing is asked of the way the next point was found.

**Scope.** Exact reals, one barrier problem, no filter clear. Nothing is said about trials that are
refused, so nothing about the end of a line search or about optimality.
-/

namespace GlobalizationProofs

namespace LsBudget

open Filter Topology

/-! ## The engine -/

/-- The step from `p` to `q` satisfies the switching condition (19), without the gate
`θ ≤ θ_min`, and the exact Armijo test (20), for the step length `α` and the slope `s`. -/
def Exact (P : FilterParams) (η α s : ℝ) (p q : Meas) : Prop :=
  P.switching p (α * s) α ∧ q.φ - p.φ ≤ η * (α * s)

open Classical in
/-- **`θ → 0` from two facts per step.** The filters grow and contain `F_0`; no point lies in its
filter; and each point is either entered in the next filter or left by a step that passes (19) and
the exact (20), with a bounded slope. `φ` is bounded below. -/
theorem entry_or_armijo_tendsto (P : FilterParams) {η M L : ℝ} (hη : 0 < η) (hM : 0 < M)
    {p : ℕ → Meas} {F : ℕ → Set (ℝ × ℝ)} (hF0 : P.F0 ⊆ F 0) (hmono : ∀ k, F k ⊆ F (k + 1))
    (hmem : ∀ k, (p k).pair ∉ F k)
    (hstep : ∀ k, P.openRegion (p k) ⊆ F (k + 1) ∨
      ∃ α s, 0 < α ∧ |s| ≤ M ∧ Exact P η α s (p k) (p (k + 1)))
    (hL : ∀ k, L ≤ (p k).φ) : Tendsto (fun k => (p k).θ) atTop (𝓝 0) := by
  let A : ℕ → Prop := fun k => ∃ α s, 0 < α ∧ |s| ≤ M ∧ Exact P η α s (p k) (p (k + 1))
  let sl : ℕ → ℝ := fun k => if h : A k then h.choose_spec.choose else 0
  let D : LSData ℕ := { meas := p, trial := fun k _ => k + 1, model := fun k α => α * sl k }
  let G : ℕ → Set (ℝ × ℝ) := fun k => Nat.rec P.F0
    (fun k S => if A k then S else S ∪ P.openRegion (p k)) k
  have hG : ∀ k, G (k + 1) = if A k then G k else G k ∪ P.openRegion (p k) := fun _ => rfl
  have hsub : ∀ k, G k ⊆ F k := by
    intro k
    induction k with
    | zero => exact hF0
    | succ k ih =>
      rw [hG]
      split_ifs with h
      · exact ih.trans (hmono k)
      · exact Set.union_subset (ih.trans (hmono k)) ((hstep k).resolve_right h)
  have hnot : ∀ k, (p (k + 1)).pair ∉ G k := fun k h => hmem (k + 1) (hmono k (hsub k h))
  have hrun : IsRun (FilterRef P η D) (fun k => ⟨k, G k⟩) := by
    intro k
    show FilterRef P η D ⟨k, G k⟩ ⟨k + 1, G (k + 1)⟩
    rw [hG]
    split_ifs with h
    · obtain ⟨hα, _, hsw, ha⟩ := h.choose_spec.choose_spec
      have hsl : sl k = h.choose_spec.choose := dite_eq_left h
      refine RefStep.f (σ := P.strategy P.openRegion) (η := η) (D := D) ⟨k, G k⟩ h.choose hα
        ⟨hnot k, ?_, ?_⟩
      · show P.switching (p k) (h.choose * sl k) h.choose
        rw [hsl]; exact hsw
      · show (p (k + 1)).φ ≤ (p k).φ + η * (h.choose * sl k)
        rw [hsl]; linarith
    · have hsl : sl k = 0 := dite_eq_right h
      refine RefStep.h (σ := P.strategy P.openRegion) (η := η) (D := D) ⟨k, G k⟩ 1 one_pos
        ⟨hnot k, ?_, ?_⟩
      · rintro ⟨hneg, _⟩
        have h1 : 1 * sl k < 0 := hneg
        rw [hsl] at h1; linarith
      · show P.suffRed (p k) (p (k + 1))
        by_contra hc
        obtain ⟨h1, h2⟩ := not_or.mp hc
        exact hmem (k + 1) ((hstep k).resolve_right h ⟨not_le.mp h1, not_le.mp h2⟩)
  have hinit : FilterInit P D (⟨0, G 0⟩ : St ℕ (Set (ℝ × ℝ))) :=
    ⟨rfl, not_le.mp fun h => hmem 0 (hF0 h)⟩
  refine WB_theorem1 P η D hη hM (s := sl) (fun _ _ => rfl) hrun hinit ⟨L, hL⟩ fun k => ?_
  show |sl k| ≤ M
  by_cases h : A k
  · rw [show sl k = h.choose_spec.choose from dite_eq_left h]
    exact h.choose_spec.choose_spec.2.1
  · rw [show sl k = 0 from dite_eq_right h, abs_zero]; exact hM.le

/-! ## The rule -/

/-- The measures of the current point, the filter, and the number of slack steps used so far. -/
structure BSt where
  p : Meas
  F : Set (ℝ × ℝ)
  used : ℕ

/-- **One accepted, tested step of the rule**, with step length `α` and slope `s`; the promise is
`-(α * s)`. In every case the trial lies outside the filter.

* `f_exact`, `f_slack`: the f-type branch, `θ ≤ θ_min` and (19). `f_slack` needs a unit of the
  budget, a promise of at most `κ δ`, and (20) with the slack `δ`.
* `h_keep`, `h_augment`: the h-type branch, taken when `θ > θ_min` or (19) fails. (18) has no slack.
  The filter stays unchanged exactly if (19), here WITHOUT the gate `θ ≤ θ_min`, and the exact (20)
  hold.

`δ` is the slack, a function of the current point, for example `10 · 2⁻⁵² · |φ|`. -/
inductive BudgetStep (P : FilterParams) (θmin η κ : ℝ) (δ : Meas → ℝ) (B : ℕ) (α s : ℝ) :
    BSt → BSt → Prop
  | f_exact {st : BSt} {q : Meas} (hq : q.pair ∉ st.F) (hθ : st.p.θ ≤ θmin)
      (h : Exact P η α s st.p q) : BudgetStep P θmin η κ δ B α s st ⟨q, st.F, st.used⟩
  | f_slack {st : BSt} {q : Meas} (hq : q.pair ∉ st.F) (hθ : st.p.θ ≤ θmin)
      (hsw : P.switching st.p (α * s) α) (hno : ¬ Exact P η α s st.p q) (hB : st.used < B)
      (hgate : -(α * s) ≤ κ * δ st.p) (h : q.φ - st.p.φ - η * (α * s) ≤ δ st.p) :
      BudgetStep P θmin η κ δ B α s st ⟨q, st.F, st.used + 1⟩
  | h_keep {st : BSt} {q : Meas} (hq : q.pair ∉ st.F) (hθ : θmin < st.p.θ)
      (h18 : P.suffRed st.p q) (h : Exact P η α s st.p q) :
      BudgetStep P θmin η κ δ B α s st ⟨q, st.F, st.used⟩
  | h_augment {st : BSt} {q : Meas} (hq : q.pair ∉ st.F)
      (hh : ¬ (st.p.θ ≤ θmin ∧ P.switching st.p (α * s) α)) (h18 : P.suffRed st.p q)
      (hno : ¬ Exact P η α s st.p q) :
      BudgetStep P θmin η κ δ B α s st ⟨q, st.F ∪ P.openRegion st.p, st.used⟩

/-- **From one tested point to the next.** Either one step of the rule, or a detour: a run of any
length of steps without a test, which ends in the state `u`, and then one step of the rule from `u`.
The filter at `u` must contain the old filter and the entry of the point `st` where the detour
began, and the count must not have changed. The point `u.p` is arbitrary. A returned restoration is
such a detour. -/
inductive RunStep (P : FilterParams) (θmin η κ : ℝ) (δ : Meas → ℝ) (B : ℕ) (α s : ℝ) :
    BSt → BSt → Prop
  | direct {st st' : BSt} (h : BudgetStep P θmin η κ δ B α s st st') :
      RunStep P θmin η κ δ B α s st st'
  | detour {st u st' : BSt} (hF : st.F ∪ P.openRegion st.p ⊆ u.F) (hused : u.used = st.used)
      (h : BudgetStep P θmin η κ δ B α s u st') : RunStep P θmin η κ δ B α s st st'

variable {P : FilterParams} {θmin η κ : ℝ} {δ : Meas → ℝ} {B : ℕ}

private theorem budget_basic {α s : ℝ} {st st' : BSt} (h : BudgetStep P θmin η κ δ B α s st st') :
    st.F ⊆ st'.F ∧ st'.p.pair ∉ st'.F ∧
      (st'.used = st.used ∨ st'.used = st.used + 1 ∧ st.used < B) ∧
      (st'.used = st.used → P.openRegion st.p ⊆ st'.F ∨ Exact P η α s st.p st'.p) := by
  cases h with
  | f_exact hq _ h => exact ⟨subset_rfl, hq, Or.inl rfl, fun _ => Or.inr h⟩
  | f_slack hq _ _ _ hB =>
    exact ⟨subset_rfl, hq, Or.inr ⟨rfl, hB⟩, fun h => absurd h (Nat.succ_ne_self _)⟩
  | h_keep hq _ _ h => exact ⟨subset_rfl, hq, Or.inl rfl, fun _ => Or.inr h⟩
  | h_augment hq _ h18 _ =>
    refine ⟨Set.subset_union_left, ?_, Or.inl rfl, fun _ => Or.inl Set.subset_union_right⟩
    rintro (h | h)
    · exact hq h
    · rcases h18 with h1 | h1
      · exact absurd h1 (not_le.mpr h.1)
      · exact absurd h1 (not_le.mpr h.2)

private theorem run_basic {α s : ℝ} {st st' : BSt} (h : RunStep P θmin η κ δ B α s st st') :
    st.F ⊆ st'.F ∧ st'.p.pair ∉ st'.F ∧
      (st'.used = st.used ∨ st'.used = st.used + 1 ∧ st.used < B) ∧
      (st'.used = st.used → P.openRegion st.p ⊆ st'.F ∨ Exact P η α s st.p st'.p) := by
  cases h with
  | direct h => exact budget_basic h
  | detour hF hused h =>
    obtain ⟨h1, h2, h3, _⟩ := budget_basic h
    rw [hused] at h3
    exact ⟨(Set.subset_union_left.trans hF).trans h1, h2, h3,
      fun _ => Or.inl ((Set.subset_union_right.trans hF).trans h1)⟩

private theorem used_stops {seq : ℕ → BSt} {α s : ℕ → ℝ}
    (hrun : ∀ k, RunStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1))) :
    ∃ K, ∀ k ≥ K, (seq (k + 1)).used = (seq k).used := by
  classical
  have hmono : Monotone fun k => (seq k).used := monotone_nat_of_le_succ fun k => by
    rcases (run_basic (hrun k)).2.2.1 with h | h <;> omega
  have hbd : ∃ v, ∀ k, (seq k).used ≤ v := by
    refine ⟨max B (seq 0).used, fun k => ?_⟩
    induction k with
    | zero => exact le_max_right _ _
    | succ k ih => rcases (run_basic (hrun k)).2.2.1 with h | h <;> omega
  have hmin : ∃ K, (seq K).used = Nat.find hbd := by
    by_contra hc
    push Not at hc
    have hv := Nat.find_spec hbd
    have h0 : 0 < Nat.find hbd := by have := hv 0; have := hc 0; omega
    refine Nat.find_min hbd (Nat.sub_lt h0 one_pos) fun k => ?_
    have := hv k; have := hc k; omega
  obtain ⟨K, hK⟩ := hmin
  refine ⟨K, fun k hk => ?_⟩
  have h1 : (seq K).used ≤ (seq k).used := hmono hk
  have h2 : (seq k).used ≤ (seq (k + 1)).used := hmono (Nat.le_succ k)
  have h3 := Nat.find_spec hbd (k + 1)
  omega

/-! ## Feasibility and cycles -/

/-- **`θ → 0` along the tested points**, for a run that mixes exact steps, at most `B` slack steps,
augmenting steps, and any number of detours of any length. The start needs a filter that contains
`F_0` and not the first point. `φ` is bounded below and the slopes are bounded, both only at the
tested points. Nothing is said about the points inside a detour. -/
theorem budget_theta_tendsto {M L : ℝ} (hη : 0 < η) (hM : 0 < M) {seq : ℕ → BSt} {α s : ℕ → ℝ}
    (hrun : ∀ k, RunStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1)))
    (hF0 : P.F0 ⊆ (seq 0).F) (h0 : (seq 0).p.pair ∉ (seq 0).F) (hα : ∀ k, 0 < α k)
    (hslope : ∀ k, |s k| ≤ M) (hL : ∀ k, L ≤ (seq k).p.φ) :
    Tendsto (fun k => (seq k).p.θ) atTop (𝓝 0) := by
  have hF : ∀ k, P.F0 ⊆ (seq k).F := fun k => by
    induction k with
    | zero => exact hF0
    | succ k ih => exact ih.trans (run_basic (hrun k)).1
  have hm : ∀ k, (seq k).p.pair ∉ (seq k).F := fun k => by
    cases k with
    | zero => exact h0
    | succ k => exact (run_basic (hrun k)).2.1
  obtain ⟨K, hK⟩ := used_stops hrun
  refine (tendsto_add_atTop_iff_nat K).mp ?_
  refine entry_or_armijo_tendsto P hη hM (p := fun n => (seq (n + K)).p)
    (F := fun n => (seq (n + K)).F) (hF _) (fun n => ?_) (fun n => hm _) (fun n => ?_)
    (fun n => hL _)
  · show _ ⊆ (seq (n + 1 + K)).F
    rw [show n + 1 + K = n + K + 1 by ring]; exact (run_basic (hrun _)).1
  · show _ ⊆ (seq (n + 1 + K)).F ∨ ∃ α s, _ ∧ _ ∧ Exact P η α s _ (seq (n + 1 + K)).p
    rw [show n + 1 + K = n + K + 1 by ring]
    exact ((run_basic (hrun _)).2.2.2 (hK _ (by omega))).imp_right
      fun h => ⟨_, _, hα _, hslope _, h⟩

/-- **The measures `(θ, φ)` do not become periodic.** `hzero`: at a tested point with `θ = 0` the
direction is a descent direction, and no detour begins there. A detour that begins at a point with
`θ = 0` could end at the same point: an entry at `θ = 0` does not block the point itself. -/
theorem budget_no_cycle (hη : 0 < η) (hθmin : 0 ≤ θmin) {seq : ℕ → BSt} {α s : ℕ → ℝ}
    (hrun : ∀ k, RunStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1))) (hα : ∀ k, 0 < α k)
    (hzero : ∀ k, (seq k).p.θ = 0 →
      s k < 0 ∧ BudgetStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1))) :
    ¬ ∃ K n, 0 < n ∧ ∀ k ≥ K, (seq (k + n)).p.pair = (seq k).p.pair := by
  rintro ⟨K, n, hn, hper⟩
  obtain ⟨K', hK'⟩ := used_stops hrun
  have hF : ∀ i j, i ≤ j → (seq i).F ⊆ (seq j).F := fun i j hij =>
    monotone_nat_of_le_succ (f := fun k => (seq k).F) (fun k => (run_basic (hrun k)).1) hij
  have hdec : ∀ k ≥ max K K', (seq (k + 1)).p.φ < (seq k).p.φ := by
    intro k hk
    have hex : Exact P η (α k) (s k) (seq k).p (seq (k + 1)).p := by
      rcases (seq k).p.θ_nonneg.lt_or_eq with hpos | hz
      · refine ((run_basic (hrun k)).2.2.2 (hK' k ((le_max_right _ _).trans hk))).resolve_left
          fun hin => ?_
        have h1 : (seq (k + n)).p.pair ∉ (seq (k + n)).F := by
          obtain ⟨j, rfl⟩ := Nat.exists_eq_add_of_lt hn
          rw [show k + (0 + j + 1) = k + j + 1 by ring]
          exact (run_basic (hrun _)).2.1
        rw [hper k ((le_max_left _ _).trans hk)] at h1
        exact h1 (hF (k + 1) (k + n) (by omega) (hin (P.self_mem_openRegion _ hpos)))
      · obtain ⟨hs, hb⟩ := hzero k hz.symm
        have hused := hK' k ((le_max_right _ _).trans hk)
        have hsw : P.switching (seq k).p (α k * s k) (α k) := by
          have hneg : α k * s k < 0 := mul_neg_of_pos_of_neg (hα k) hs
          refine ⟨hneg, ?_⟩
          rw [← hz, Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
          exact mul_pos (Real.rpow_pos_of_pos (by linarith) _) (Real.rpow_pos_of_pos (hα k) _)
        generalize seq (k + 1) = st' at hb hused ⊢
        cases hb with
        | f_exact _ _ h => exact h
        | f_slack => exact absurd hused (Nat.succ_ne_self _)
        | h_keep _ _ _ h => exact h
        | h_augment _ hh => exact absurd ⟨hz ▸ hθmin, hsw⟩ hh
    have h1 := hex.1.1
    have h2 := hex.2
    nlinarith
  have hlt : ∀ i, 0 < i → (seq (max K K' + i)).p.φ < (seq (max K K')).p.φ := by
    intro i hi
    induction i with
    | zero => exact absurd hi (lt_irrefl 0)
    | succ i ih =>
      have h1 := hdec (max K K' + i) (Nat.le_add_right _ _)
      rcases Nat.eq_zero_or_pos i with h | h
      · subst h; exact h1
      · exact lt_trans h1 (ih h)
  exact (hlt n hn).ne (congrArg Prod.snd (hper _ (le_max_left _ _)))

/-! ## The count -/

/-- **At most `B` steps use the slack**, whatever the other steps do: exact, augmenting, or detours.
So a loop in which every round uses the slack ends after at most `B` rounds. -/
theorem slack_count {seq : ℕ → BSt} {α s : ℕ → ℝ}
    (hrun : ∀ k, RunStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).used = 0) (n : ℕ) :
    ((Finset.range n).filter fun k => (seq (k + 1)).used ≠ (seq k).used).card ≤ B := by
  have h : ((Finset.range n).filter fun k => (seq (k + 1)).used ≠ (seq k).used).card =
      (seq n).used ∧ (seq n).used ≤ B := by
    induction n with
    | zero => simp [h0]
    | succ n ih =>
      rw [Finset.range_add_one, Finset.filter_insert]
      rcases (run_basic (hrun n)).2.2.1 with h1 | ⟨h1, h2⟩
      · rw [ite_eq_right (not_not.mpr h1), h1]; exact ih
      · rw [ite_eq_left (by omega), Finset.card_insert_of_notMem (by simp), ih.1, h1]
        exact ⟨rfl, h2⟩
  exact h.1.trans_le h.2

/-- **The total rise of `φ` through the slack is at most `B` times the largest slack.** Only the
rise at the slack steps is counted. Between them `φ` can rise without a bound, at an h-type step
that lowers `θ` (18a). Stated for runs without a detour. -/
theorem slack_rise {seq : ℕ → BSt} {α s : ℕ → ℝ} {Δ : ℝ} (hη : 0 ≤ η) (hΔ : 0 ≤ Δ)
    (hrun : ∀ k, BudgetStep P θmin η κ δ B (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).used = 0) (hδ : ∀ k, δ (seq k).p ≤ Δ) (n : ℕ) :
    ∑ k ∈ (Finset.range n).filter (fun k => (seq (k + 1)).used ≠ (seq k).used),
      ((seq (k + 1)).p.φ - (seq k).p.φ) ≤ B * Δ := by
  have h1 : ∀ k ∈ (Finset.range n).filter (fun k => (seq (k + 1)).used ≠ (seq k).used),
      (seq (k + 1)).p.φ - (seq k).p.φ ≤ Δ := by
    intro k hk
    have hne := (Finset.mem_filter.mp hk).2
    have hb := hrun k
    have hd := hδ k
    generalize seq (k + 1) = st' at hb hne ⊢
    cases hb with
    | f_exact => exact absurd rfl hne
    | h_keep => exact absurd rfl hne
    | h_augment => exact absurd rfl hne
    | f_slack _ _ hsw _ _ _ h =>
      have h2 : α k * s k < 0 := hsw.1
      nlinarith
  refine (Finset.sum_le_card_nsmul _ _ Δ h1).trans ?_
  rw [nsmul_eq_mul]
  exact mul_le_mul_of_nonneg_right
    (by exact_mod_cast slack_count (fun k => .direct (hrun k)) h0 n) hΔ

/-! ## The entry is needed -/

/-- **RULE-LEVEL. A detour whose starting point is not entered in the filter can keep `θ` away from
zero.** Every step from an odd to an even index is a tested, augmenting step of the rule; every
step from an even to an odd index is without a test and leaves the filter unchanged. `φ` is
constant and no slack is used. Degenerate: abstract data with zero slopes. -/
theorem detour_without_entry (P : FilterParams) (hP : 0 < P.θmax) (θmin η κ : ℝ) (δ : Meas → ℝ)
    (B : ℕ) : ∃ seq : ℕ → BSt,
      (seq 0).F = P.F0 ∧ (seq 0).p.pair ∉ (seq 0).F ∧
      (∀ n, (seq (2 * n + 1)).F = (seq (2 * n)).F) ∧
      (∀ n, BudgetStep P θmin η κ δ B 1 0 (seq (2 * n + 1)) (seq (2 * n + 2))) ∧
      (∀ k, (seq k).p.φ = 0) ∧ ¬ Tendsto (fun k => (seq k).p.θ) atTop (𝓝 0) := by
  have hq : 0 < 1 - P.γθ := sub_pos.mpr P.hγθ1
  have hT : 0 < P.θmax / 2 := half_pos hP
  let b : Meas := ⟨P.θmax / 2, 0, hT.le⟩
  let a : Meas := ⟨(1 - P.γθ) * (P.θmax / 2), 0, (mul_pos hq hT).le⟩
  let F : ℕ → Set (ℝ × ℝ) := fun n => Nat.rec P.F0 (fun _ S => S ∪ P.openRegion b) n
  have ha : ∀ n, a.pair ∉ F n := by
    intro n
    induction n with
    | zero =>
      intro h
      have h1 : P.θmax ≤ (1 - P.γθ) * (P.θmax / 2) := h
      nlinarith [P.hγθ0]
    | succ n ih =>
      rintro (h | h)
      · exact ih h
      · exact lt_irrefl _ h.1
  let seq : ℕ → BSt := fun k => ⟨if k % 2 = 0 then a else b, F (k / 2), 0⟩
  have hev : ∀ n, seq (2 * n) = ⟨a, F n, 0⟩ := fun n => by
    simp only [seq, Nat.mul_mod_right, ite_true, Nat.mul_div_cancel_left n two_pos]
  have hod : ∀ n, seq (2 * n + 1) = ⟨b, F n, 0⟩ := fun n => by
    have h1 : (2 * n + 1) % 2 = 1 := by omega
    have h2 : (2 * n + 1) / 2 = n := by omega
    simp only [seq, h1, h2, one_ne_zero, ite_false]
  have hns : ¬ P.switching b (1 * 0) 1 := fun h => by have := h.1; simp at this
  refine ⟨seq, rfl, ha 0, fun n => by rw [hev, hod], fun n => ?_, fun k => ?_, fun h => ?_⟩
  · rw [show 2 * n + 2 = 2 * (n + 1) by ring, hev, hod]
    exact .h_augment (st := ⟨b, F n, 0⟩) (ha n) (fun h => hns h.2) (Or.inl le_rfl) fun h => hns h.1
  · show (if k % 2 = 0 then a else b).φ = 0
    split_ifs <;> rfl
  · have h1 := h.comp (tendsto_id.const_mul_atTop' (two_pos : 0 < 2))
    have h2 : (fun k => (seq k).p.θ) ∘ (fun n => 2 * id n) =
        fun _ => (1 - P.γθ) * (P.θmax / 2) := by
      funext n
      show (seq (2 * n)).p.θ = _
      rw [hev]
    rw [h2] at h1
    exact (mul_pos hq hT).ne (tendsto_nhds_unique h1 tendsto_const_nhds)

/-! ## The hypotheses can be met -/

/-- **A run that meets all hypotheses** of `budget_theta_tendsto` and `budget_no_cycle`, with the
slack `10 · 2⁻⁵² · |φ|`. Step 0 uses the slack; step 1 is an exact f-type step, which raises `θ`;
step 2 is a detour through a point with a larger `φ`; all later steps augment the filter. `θ` is
positive from step 2 on. The measures are abstract: no smooth problem is given. -/
theorem budget_run_exists (P : FilterParams) (hP : 0 < P.θmax) {θmin η κ : ℝ} (hθmin : 0 ≤ θmin)
    (hη : 0 < η) (hη1 : η ≤ 1) (hκ : 1 ≤ κ) {B : ℕ} (hB : 1 ≤ B) :
    ∃ (seq : ℕ → BSt) (s : ℕ → ℝ),
      (∀ k, RunStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B 1 (s k) (seq k) (seq (k + 1))) ∧
      (seq 0).F = P.F0 ∧ (seq 0).p.pair ∉ (seq 0).F ∧ (seq 0).used = 0 ∧ (∀ k, |s k| ≤ 1) ∧
      (∀ k, 1 ≤ (seq k).p.φ) ∧
      (∀ k, (seq k).p.θ = 0 → s k < 0 ∧ BudgetStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B 1
        (s k) (seq k) (seq (k + 1))) ∧
      (seq 1).used = 1 ∧ ∀ k ≥ 2, 0 < (seq k).p.θ := by
  have hq0 : 0 < 1 - P.γθ := sub_pos.mpr P.hγθ1
  have hq1 : 1 - P.γθ ≤ 1 := by linarith [P.hγθ0]
  have hT : 0 < P.θmax / 2 := half_pos hP
  let z : Meas := ⟨0, 2, le_rfl⟩
  let g : ℕ → Meas := fun n =>
    ⟨(1 - P.γθ) ^ n * (P.θmax / 2), 1, (mul_pos (pow_pos hq0 n) hT).le⟩
  let v : Meas := ⟨P.θmax / 2, 5, hT.le⟩
  let G : ℕ → Set (ℝ × ℝ) := fun n => Nat.rec (P.F0 ∪ P.openRegion (g 0) ∪ P.openRegion v)
    (fun n S => S ∪ P.openRegion (g (n + 1))) n
  have hg : ∀ n, (g n).θ ≤ P.θmax / 2 := fun n =>
    mul_le_of_le_one_left hT.le (pow_le_one₀ hq0.le hq1)
  have hgF : ∀ n, (g n).pair ∉ P.F0 := fun n h => by
    have h1 : P.θmax ≤ (g n).θ := h
    linarith [hg n]
  have hgs : ∀ n, (g (n + 1)).θ = (1 - P.γθ) * (g n).θ := fun n => by
    show (1 - P.γθ) ^ (n + 1) * (P.θmax / 2) = (1 - P.γθ) * ((1 - P.γθ) ^ n * (P.θmax / 2))
    ring
  have hanti : ∀ n, (g (n + 1)).θ ≤ (g n).θ := fun n => by
    rw [hgs]; exact mul_le_of_le_one_left (g n).θ_nonneg hq1
  have hGn : ∀ n (y : Meas), y.θ ≤ (g (n + 1)).θ → y.pair ∉ G n := by
    intro n
    induction n with
    | zero =>
      intro y (hy : y.θ ≤ (g 1).θ)
      have h1 : (g 1).θ = (1 - P.γθ) * (P.θmax / 2) := by
        show (1 - P.γθ) ^ 1 * (P.θmax / 2) = _; rw [pow_one]
      have h0 : (g 0).θ = P.θmax / 2 := by
        show (1 - P.γθ) ^ 0 * (P.θmax / 2) = _; rw [pow_zero, one_mul]
      rintro ((h | h) | h)
      · have h2 : P.θmax ≤ y.θ := h
        linarith [hg 1]
      · have h2 : (1 - P.γθ) * (g 0).θ < y.θ := h.1
        rw [h0] at h2; linarith
      · have h2 : (1 - P.γθ) * (P.θmax / 2) < y.θ := h.1
        linarith
    | succ n ih =>
      intro y hy
      rintro (h | h)
      · exact ih y (hy.trans (hanti _)) h
      · have h2 : (1 - P.γθ) * (g (n + 1)).θ < y.θ := h.1
        rw [← hgs] at h2; linarith
  let seq : ℕ → BSt := fun k => match k with
    | 0 => ⟨z, P.F0, 0⟩
    | 1 => ⟨z, P.F0, 1⟩
    | 2 => ⟨g 0, P.F0, 1⟩
    | n + 3 => ⟨g (n + 1), G n, 1⟩
  let s : ℕ → ℝ := fun k => match k with
    | 0 => -(10 / 2 ^ 52)
    | 1 => -1
    | _ + 2 => 0
  have hsw : ∀ t : ℝ, t < 0 → P.switching z (1 * t) 1 := fun t ht => by
    refine ⟨by linarith, ?_⟩
    show P.δ * (0 : ℝ) ^ P.sθ < _
    rw [Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
    exact mul_pos (Real.rpow_pos_of_pos (by linarith) _) (Real.rpow_pos_of_pos one_pos _)
  have hns : ∀ c : Meas, ¬ P.switching c (1 * 0) 1 := fun c h => by
    have h1 := h.1; simp at h1
  have hc : (0 : ℝ) < 10 / 2 ^ 52 := by positivity
  have hzF : z.pair ∉ P.F0 := fun h => absurd h (not_le.mpr hP)
  have h01 : BudgetStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B 1 (s 0) (seq 0) (seq 1) := by
    refine .f_slack (st := ⟨z, P.F0, 0⟩) hzF hθmin (hsw _ (neg_neg_of_pos hc)) ?_ hB ?_ ?_
    · rintro ⟨_, h⟩
      have h1 : (2 : ℝ) - 2 ≤ η * (1 * -(10 / 2 ^ 52)) := h
      nlinarith [mul_pos hη hc]
    · show -(1 * -(10 / 2 ^ 52)) ≤ κ * (10 / 2 ^ 52 * |(2 : ℝ)|)
      rw [abs_of_pos (by norm_num : (0 : ℝ) < 2)]
      nlinarith [mul_le_mul_of_nonneg_right hκ hc.le]
    · show (2 : ℝ) - 2 - η * (1 * -(10 / 2 ^ 52)) ≤ 10 / 2 ^ 52 * |(2 : ℝ)|
      rw [abs_of_pos (by norm_num : (0 : ℝ) < 2)]
      nlinarith [mul_le_mul_of_nonneg_right hη1 hc.le]
  have h12 : BudgetStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B 1 (s 1) (seq 1) (seq 2) := by
    refine .f_exact (st := ⟨z, P.F0, 1⟩) (hgF 0) hθmin ⟨hsw _ (by norm_num), ?_⟩
    show (1 : ℝ) - 2 ≤ η * (1 * -1)
    linarith
  refine ⟨seq, s, fun k => ?_, rfl, hzF, rfl, fun k => ?_, fun k => ?_, fun k hk => ?_, rfl,
    fun k hk => ?_⟩
  · match k with
    | 0 => exact .direct h01
    | 1 => exact .direct h12
    | 2 =>
      refine .detour (st := ⟨g 0, P.F0, 1⟩) (u := ⟨v, P.F0 ∪ P.openRegion (g 0), 1⟩) subset_rfl rfl
        (.h_augment (st := ⟨v, P.F0 ∪ P.openRegion (g 0), 1⟩)
          (fun h => hGn 0 (g 1) le_rfl (Or.inl h)) (fun h => hns _ h.2) (Or.inl ?_)
          fun h => hns _ h.1)
      show (1 - P.γθ) ^ 1 * (P.θmax / 2) ≤ (1 - P.γθ) * (P.θmax / 2)
      rw [pow_one]
    | n + 3 =>
      exact .direct (.h_augment (st := ⟨g (n + 1), G n, 1⟩) (hGn n _ (hanti _))
        (fun h => hns _ h.2) (Or.inl (hgs _).le) fun h => hns _ h.1)
  · match k with
    | 0 =>
      show |(-(10 / 2 ^ 52) : ℝ)| ≤ 1
      rw [abs_neg, abs_of_pos hc]; norm_num
    | 1 => show |(-1 : ℝ)| ≤ 1; norm_num
    | n + 2 => show |(0 : ℝ)| ≤ 1; norm_num
  · match k with
    | 0 => show (1 : ℝ) ≤ 2; norm_num
    | 1 => show (1 : ℝ) ≤ 2; norm_num
    | 2 => exact le_rfl
    | n + 3 => exact le_rfl
  · obtain _ | _ | _ | n := k
    · exact ⟨neg_neg_of_pos hc, h01⟩
    · exact ⟨neg_one_lt_zero, h12⟩
    · exact absurd hk (mul_pos (pow_pos hq0 _) hT).ne'
    · exact absurd hk (mul_pos (pow_pos hq0 _) hT).ne'
  · obtain _ | _ | _ | n := k
    · omega
    · omega
    · exact mul_pos (pow_pos hq0 _) hT
    · exact mul_pos (pow_pos hq0 _) hT

end LsBudget

end GlobalizationProofs
