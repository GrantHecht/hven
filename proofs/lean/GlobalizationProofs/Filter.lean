import GlobalizationProofs.Core

/-!
# The filter instance (Wächter & Biegler 2005, section 2)

Definitions D, the erratum T0, the invariant T1 for the filter, and the non-cycling theorem of
W&B05 section 2.2. Citations are to W&B05 (see `Core`).
-/

namespace GlobalizationProofs

/-- Constants of W&B05 Algorithm I ("Given:" line of section 2.4) that the acceptance core reads:
`γθ, γφ ∈ (0,1)` (W&B05 γ_θ, γ_f), `δ > 0`, `sθ > 1`, `sφ ≥ 1` (W&B05 s_f), and
`θmax` (W&B05 θ_max). Simplified: `η_f`, `γ_α`, `τ_1, τ_2` are passed where used. -/
structure FilterParams where
  γθ : ℝ
  γφ : ℝ
  δ : ℝ
  sθ : ℝ
  sφ : ℝ
  θmax : ℝ
  hγθ0 : 0 < γθ
  hγθ1 : γθ < 1
  hγφ0 : 0 < γφ
  hγφ1 : γφ < 1
  hδ : 0 < δ
  hsθ : 1 < sθ
  hsφ : 1 ≤ sφ

namespace FilterParams

variable (P : FilterParams)

/-- The f-type switching condition W&B05 (9):
`m_k(α) < 0 ∧ [−m_k(α)]^{s_f} α^{1−s_f} > δ [θ(x_k)]^{s_θ}` (real powers). Exact transcription;
hven additionally gates it on `θ ≤ θ_min` (W&B05 Remark 4's variant), which is not modelled. -/
def switching (cur : Meas) (m α : ℝ) : Prop :=
  m < 0 ∧ P.δ * cur.θ ^ P.sθ < (-m) ^ P.sφ * α ^ (1 - P.sφ)

/-- Sufficient reduction with respect to the current iterate, W&B05 (8a) ∨ (8b), with `φ` for `f`.
Exact transcription. -/
def suffRed (cur t : Meas) : Prop :=
  t.θ ≤ (1 - P.γθ) * cur.θ ∨ t.φ ≤ cur.φ - P.γφ * cur.θ

/-- The region added to the filter by W&B05 (13), exactly as printed: the CLOSED quadrant
`{(θ, f) : θ ≥ (1−γ_θ)θ(x_k) and f ≥ f(x_k) − γ_f θ(x_k)}`. See `T0_closed_region_not_lawful`. -/
def closedRegion (cur : Meas) : Set (ℝ × ℝ) :=
  {p | (1 - P.γθ) * cur.θ ≤ p.1 ∧ cur.φ - P.γφ * cur.θ ≤ p.2}

/-- The OPEN version of the W&B05 (13) region, `{θ > (1−γ_θ)θ_k and f > f_k − γ_f θ_k}`. This is
the one deviation from the printed text, and it is forced by T0. It is also what hven's code
implements (`Filter::acceptable` rejects only when `phi > e.phi && theta > e.theta`,
include/hven/detail/ipm/globalization/filter_acceptance.h). -/
def openRegion (cur : Meas) : Set (ℝ × ℝ) :=
  {p | (1 - P.γθ) * cur.θ < p.1 ∧ cur.φ - P.γφ * cur.θ < p.2}

/-- The initial filter of W&B05 Algorithm I step 1: `F_0 = {(θ, f) : θ ≥ θ_max}`. -/
def F0 : Set (ℝ × ℝ) := {p | P.θmax ≤ p.1}

/-- The filter as an acceptance strategy (W&B05 section 2.2). The state is the taboo set
`F ⊆ ℝ²`; admissible means `(θ, φ) ∉ F` (W&B05 (12)); the h-type test is (8); the update adds the
corner region `region cur` (W&B05 (13)); the order is inclusion. `region` is `openRegion` (the
lawful choice) or `closedRegion` (the printed one). -/
def strategy (region : Meas → Set (ℝ × ℝ)) : Strategy (Set (ℝ × ℝ)) where
  member F m := m.pair ∉ F
  switching := P.switching
  hProgress _ cur t := P.suffRed cur t
  hUpdate F cur _ := F ∪ region cur
  le F F' := F ⊆ F'

/-- **T0 (erratum in W&B05 Algorithm I, step 6's parenthetical note).** With the region (13) as
printed (closed, `≥`) and (8) as printed (`≤`), the note "steps 4.3 and 4.4.2 ensure
(θ(x_{k+1}), f(x_{k+1})) ∉ F_{k+1}" fails on the boundary: a trial with
`θ = (1−γ_θ)θ_k` exactly passes (8a) and lies in the added region. So the printed strategy is not
`Lawful`. The defect is a boundary inconsistency between (8) and (13), cured by compatible
strictness: the open region (hven's strict blocking comparison, `filter_acceptance.h:38-57`) or
strict inequalities in (8). Deterministic and floating-point arithmetic can hit the boundary
exactly, so it is not dismissed as negligible; the convergence analysis does not otherwise
depend on it. -/
theorem T0_closed_region_not_lawful : ¬ (P.strategy P.closedRegion).Lawful := by
  intro hL
  let cur : Meas := ⟨1, 0, zero_le_one⟩
  let t : Meas := ⟨1 - P.γθ, 0, by linarith [P.hγθ1]⟩
  have hcur : (P.strategy P.closedRegion).member ∅ cur := fun h => h
  have ht : (P.strategy P.closedRegion).member ∅ t := fun h => h
  have hp : (P.strategy P.closedRegion).hProgress ∅ cur t := Or.inl (by simp [cur, t])
  apply hL.update_member ∅ cur t hcur ht hp
  refine Or.inr ⟨by simp [cur, t, Meas.pair], ?_⟩
  simp only [Meas.pair, cur, t]
  linarith [P.hγφ0]

/-- The filter strategy with the open region is lawful (the abstract content of W&B05 step 6's
note, corrected per T0). -/
theorem strategy_lawful : (P.strategy P.openRegion).Lawful where
  le_refl _ := subset_rfl
  le_trans _ _ _ h1 h2 := h1.trans h2
  member_anti _ _ _ hle hm hin := hm (hle hin)
  update_le _ _ _ _ _ _ := Set.subset_union_left
  update_member s cur t _ ht hp := by
    intro hin
    rcases hin with hin | hin
    · exact ht hin
    · obtain ⟨h1, h2⟩ := hin
      rcases hp with hp | hp
      · exact absurd hp (not_le.mpr h1)
      · exact absurd hp (not_le.mpr h2)

/-- W&B05 Remark 3, (19): every filter is closed upward and to the right — if `(θ̄, f̄) ∈ F` then
every `(θ, f)` with `θ ≥ θ̄, f ≥ f̄` is in `F`. (The PDF text extraction loses the inequality
direction; this is the property the proofs use.) -/
def UpClosed (F : Set (ℝ × ℝ)) : Prop :=
  ∀ p ∈ F, ∀ q : ℝ × ℝ, p.1 ≤ q.1 → p.2 ≤ q.2 → q ∈ F

theorem upClosed_F0 : UpClosed P.F0 := fun _ hp _ h1 _ => le_trans hp h1

theorem upClosed_openRegion (cur : Meas) : UpClosed (P.openRegion cur) :=
  fun _ hp _ h1 h2 => ⟨lt_of_lt_of_le hp.1 h1, lt_of_lt_of_le hp.2 h2⟩

theorem upClosed_union {F G : Set (ℝ × ℝ)} (hF : UpClosed F) (hG : UpClosed G) :
    UpClosed (F ∪ G) := by
  rintro p (hp | hp) q h1 h2
  · exact Or.inl (hF p hp q h1 h2)
  · exact Or.inr (hG p hp q h1 h2)

/-- The current point's own pair lies in the region it adds when `θ > 0` (why W&B05 section 2.2
says "a point x_k can never be reached again if the filter is augmented in iteration k"). -/
theorem self_mem_openRegion (cur : Meas) (h : 0 < cur.θ) : cur.pair ∈ P.openRegion cur := by
  constructor
  · show (1 - P.γθ) * cur.θ < cur.θ; nlinarith [P.hγθ0]
  · show cur.φ - P.γφ * cur.θ < cur.φ; nlinarith [P.hγφ0]

end FilterParams

section FilterRuns

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- The reference filter relation: W&B05 Algorithm I's iteration, over-approximated (see
`RefStep`), with the corrected (open) filter region. -/
abbrev FilterRef := RefStep (P.strategy P.openRegion) η D

/-- An initial state of W&B05 Algorithm I: filter `F_0` (step 1) and `θ(x_0) < θ_max`. -/
def FilterInit (st : St X (Set (ℝ × ℝ))) : Prop :=
  st.s = P.F0 ∧ (curM D st).θ < P.θmax

/-- **T1 for the filter.** Along every run of W&B05 Algorithm I (over-approximated) from an initial
state:
(i) `(θ_k, φ_k) ∉ F_k` (W&B05 Remark 3; used as (41) in Lemma 9 and at (35) in Theorem 1);
(ii) the filter only grows, `F_j ⊆ F_k` for `j ≤ k` (W&B05 section 2.2);
(iii) every `F_k` is up-closed (W&B05 Remark 3, (19));
(iv) `θ_k < θ_max` (from (i), (ii) and F_0). -/
theorem T1_filter_invariant {seq : ℕ → St X (Set (ℝ × ℝ))} (hrun : IsRun (FilterRef P η D) seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    (curM D (seq k)).pair ∉ (seq k).s ∧ (∀ j ≤ k, (seq j).s ⊆ (seq k).s) ∧
      FilterParams.UpClosed (seq k).s ∧ (curM D (seq k)).θ < P.θmax := by
  have hm0 : (P.strategy P.openRegion).member (seq 0).s (curM D (seq 0)) := by
    show (curM D (seq 0)).pair ∉ (seq 0).s
    rw [h0.1]; exact fun h => absurd h (not_le.mpr h0.2)
  obtain ⟨hmem, hle⟩ := refRun_invariant P.strategy_lawful hrun hm0 k
  have hup : ∀ n, FilterParams.UpClosed (seq n).s := by
    intro n
    induction n with
    | zero => rw [h0.1]; exact P.upClosed_F0
    | succ n ih =>
      rcases refStep_dichotomy (hrun n) with ⟨hs, _⟩ | ⟨hs, _⟩
      · rw [hs]; exact ih
      · rw [hs]; exact FilterParams.upClosed_union ih (P.upClosed_openRegion _)
  refine ⟨hmem, hle, hup k, ?_⟩
  by_contra hc
  have h0k : P.F0 ⊆ (seq k).s := h0.1 ▸ hle 0 (Nat.zero_le k)
  exact hmem (h0k (not_lt.mp hc))

/-- Each filter reference step either strictly decreases `φ` (an f-type step: (9) gives `m < 0`,
then (11) with `η > 0`), or augments the filter by the open region of a point with `θ > 0`. The
second alternative uses the conclusion (28) of W&B05 Lemma 4 at the current iterate
(`θ_k = 0 ⇒ m_k(α) < 0` for every `α > 0`, which makes (9) hold, so an h-type step needs
`θ_k > 0`); W&B prove (28) from Assumptions G, here it is a hypothesis. It is stated on the model
value, so no linearity of the model is used. -/
theorem filter_step_cases (hη : 0 < η) {st st' : St X (Set (ℝ × ℝ))}
    (hL4 : (curM D st).θ = 0 → ∀ α, 0 < α → D.model st.x α < 0) (h : FilterRef P η D st st') :
    (curM D st').φ < (curM D st).φ ∨
      (0 < (curM D st).θ ∧ st'.s = st.s ∪ P.openRegion (curM D st)) := by
  cases h with
  | f α _ hf =>
    left
    have hm : D.model st.x α < 0 := hf.2.1.1
    have harm := hf.2.2
    unfold armijo at harm
    show (trialM D st α).φ < (curM D st).φ
    nlinarith
  | h α hα hh =>
    right
    refine ⟨?_, rfl⟩
    rcases (curM D st).θ_nonneg.lt_or_eq with hpos | hzero
    · exact hpos
    · exfalso
      apply hh.2.1
      have hs := hL4 hzero.symm α hα
      have hm : 0 < -(D.model st.x α) := by linarith
      refine ⟨by linarith, ?_⟩
      rw [← hzero, Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
      exact mul_pos (Real.rpow_pos_of_pos hm _) (Real.rpow_pos_of_pos hα _)
  | restore y hθ _ _ => exact Or.inr ⟨hθ, rfl⟩

/-- **No cycling (W&B05 section 2.2, the argument around (15)).** No run of the reference filter
relation from an initial state is eventually periodic in its measures: there are no `K` and
period `p > 0` with `(θ, φ)(x_{k+p}) = (θ, φ)(x_k)` for all `k ≥ K`. Hypotheses: `η > 0`, and
W&B05 Lemma 4's conclusion (28) at the iterates of the run. -/
theorem filter_no_cycle (hη : 0 < η) {seq : ℕ → St X (Set (ℝ × ℝ))}
    (hrun : IsRun (FilterRef P η D) seq) (h0 : FilterInit P D (seq 0))
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  rintro ⟨K, p, hp, hper⟩
  have hcase := fun k => filter_step_cases P η D hη (hL4 k) (hrun k)
  by_cases hall : ∀ j ≥ K, (curM D (seq (j + 1))).φ < (curM D (seq j)).φ
  · -- every step from K on is f-type: φ strictly decreases over one period
    have hdec : ∀ n, 0 < n → (curM D (seq (K + n))).φ < (curM D (seq K)).φ := by
      intro n hn
      induction n with
      | zero => exact absurd hn (lt_irrefl 0)
      | succ n ih =>
        rcases Nat.eq_zero_or_pos n with h | h
        · subst h; exact hall K le_rfl
        · exact lt_trans (hall (K + n) (Nat.le_add_right K n)) (ih h)
    have heq := congrArg Prod.snd (hper K le_rfl)
    simp only [Meas.pair] at heq
    have := hdec p hp
    linarith
  · -- some step j ≥ K augments the filter with x_j's own region; x_{j+p} = x_j is then in F
    push Not at hall
    obtain ⟨j, hj, hnot⟩ := hall
    obtain ⟨hθ, hF⟩ := (hcase j).resolve_left (not_lt.mpr hnot)
    have hinv := T1_filter_invariant P η D hrun h0 (j + p)
    have hsub : (seq (j + 1)).s ⊆ (seq (j + p)).s := hinv.2.1 (j + 1) (by omega)
    apply hinv.1
    rw [hper j hj]
    exact hsub (hF ▸ Or.inr (P.self_mem_openRegion _ hθ))

end FilterRuns

end GlobalizationProofs
