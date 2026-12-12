import GlobalizationProofs.Filter
import GlobalizationProofs.Example

/-!
# T2: the capped line search with "commit after all trials are rejected" breaks the filter invariant

hven's rule (audit entry 29): trials `α = 1, 1/2` (`max_line_search_backtracks = 2`,
`backtrack_divisor = 2`); if both are rejected, the step `α = 1/4` is committed with no acceptance
test and no filter augmentation (`commitFb`). We exhibit, on the feasible one-dimensional problem of
`Example` and with hven's filter constants (γ_θ = 1e-5, γ_φ = 1e-8, δ = 1, s_θ = 1.1, s_φ = 2.3,
θ_max = 1e4 · max(1, θ_0)), an infinite run of that relation which
* commits, at every even iteration `k ≥ 2`, an iterate whose `(θ, φ)` lies INSIDE the filter
  (`T2_inside_filter`: the T1 invariant fails), and
* is periodic with period 2 from the start (`T2_periodic`): it revisits forever the pair
  `(θ, φ)(x_0)` that the filter entry added at iteration 0 was meant to exclude — the cycling the
  filter exists to prevent (W&B05 section 2.2, (15)).
Consequently the run is not a run of W&B05 Algorithm I (`T2_not_reference_run`) and the commit
fallback is not a sound fallback (`T2_commit_not_sound`).

What this shows and does not show: the hypotheses of W&B05's convergence proof (Remark 3's
invariant, used at (41) in Lemma 9 and (35) in Theorem 1; the non-cycling argument of section 2.2)
are not guaranteed by the capped relation — a legitimate run violates them. It does NOT show that
hven diverges or cycles on this or any problem: the model abstracts away hven's barrier update,
filter resets, θ_min gating and everything outside the acceptance core, and the instance has not
been run through hven.

The run, in points: `x_0 = 0` (θ = 1), `x_1 = 1` (θ = 1/2, an accepted h-type step at α = 1 that
adds `x_0`'s corner to the filter), then the trials from `x_1` along `d = −4` at α = 1 (x = −3,
θ = 4) and α = 1/2 (x = −1, θ = 9/4) are both inside the filter, and the commit at α = 1/4 lands
on `x = 0` again.
-/

namespace GlobalizationProofs.Example

noncomputable section

/-- hven's filter constants (filter_acceptance.h, switching_acceptance.h): γ_θ = 1e-5,
γ_φ = 1e-8, δ = 1, s_θ = 1.1, s_φ = 2.3, and θ_max = 1e4 · max(1, θ_0) = 1e4 here (θ_0 = 1). -/
def hvenFilterP : FilterParams where
  γθ := 1 / 100000
  γφ := 1 / 100000000
  δ := 1
  sθ := 11 / 10
  sφ := 23 / 10
  θmax := 10000
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := by norm_num
  hsφ := by norm_num

/-- The filter after iteration 0: `F_0` plus the corner of `x_0 = 0`. -/
def F1 : Set (ℝ × ℝ) := hvenFilterP.F0 ∪ hvenFilterP.openRegion (meas 0)

/-- The filter strategy with hven's constants. -/
abbrev σF : Strategy (Set (ℝ × ℝ)) := hvenFilterP.strategy hvenFilterP.openRegion

/-- The run: `x_0 = 0` with `F_0`; then alternately `x = 1` and `x = 0`, with filter `F1`. -/
def filterRun : ℕ → St ℝ (Set (ℝ × ℝ))
  | 0 => ⟨0, hvenFilterP.F0⟩
  | n + 1 => if n % 2 = 0 then ⟨1, F1⟩ else ⟨0, F1⟩

theorem pair_mem_F1 (p : ℝ × ℝ) : p ∈ F1 ↔
    10000 ≤ p.1 ∨ ((1 - 1 / 100000) * |c 0| < p.1 ∧ 0 - 1 / 100000000 * |c 0| < p.2) := by
  simp [F1, FilterParams.F0, FilterParams.openRegion, hvenFilterP, meas]

theorem F0_sub_F1 : hvenFilterP.F0 ⊆ F1 := Set.subset_union_left

theorem F1_union : F1 ∪ hvenFilterP.openRegion (meas 0) = F1 := by
  rw [F1, Set.union_assoc, Set.union_self]

/-- The pair of `x = 1` is admissible to `F1` (hence to `F_0`). -/
theorem one_not_mem_F1 : (meas 1).pair ∉ F1 := by
  rw [pair_mem_F1]
  simp only [Meas.pair, meas, c_one, c_zero]
  norm_num

/-- The pair of `x_0 = 0` lies in `F1`. -/
theorem zero_mem_F1 : (meas 0).pair ∈ F1 := by
  rw [pair_mem_F1]
  simp only [Meas.pair, meas, c_zero]
  norm_num

/-- The step from `x = 0`: an h-type acceptance of the first rung `α = 1`. -/
theorem step_from_zero (η : ℝ) (F : Set (ℝ × ℝ)) (hF : F ⊆ F1) :
    CapStep σF η D 2 (1 / 2) (commitFb D 2 (1 / 2)) ⟨0, F⟩ ⟨1, F ∪ hvenFilterP.openRegion (meas 0)⟩ := by
  have htrial : D.trial 0 ((1 / 2 : ℝ) ^ 0) = 1 := by rw [D_trial, dir_zero]; norm_num
  have hH : HStep σF D ⟨0, F⟩ ((1 / 2 : ℝ) ^ 0) := by
    refine ⟨?_, ?_, ?_⟩
    · show (trialM D ⟨0, F⟩ _).pair ∉ F
      rw [trialM, htrial]; exact fun h => one_not_mem_F1 (hF h)
    · rintro ⟨hm, _⟩
      simp [D_slope] at hm
    · show hvenFilterP.suffRed (meas 0) (D.meas (D.trial 0 _))
      rw [htrial]
      left
      simp only [D_meas, meas, c_one, c_zero, hvenFilterP]
      norm_num
  have h := CapStep.h (σ := σF) (η := η) (D := D) (N := 2) (r := 1 / 2)
    (Fb := commitFb D 2 (1 / 2)) ⟨0, F⟩ 0 (by norm_num)
    (fun i hi => absurd hi (Nat.not_lt_zero i)) hH
  have htrial1 : D.trial 0 1 = 1 := by simpa using htrial
  simpa [htrial1, D_meas, σF, FilterParams.strategy, curM] using h

/-- The step from `x = 1` with filter `F1`: both rungs are rejected (their trial pairs are in
`F1`), and the commit fallback moves to `x = 0` without a test. -/
theorem step_from_one (η : ℝ) :
    CapStep σF η D 2 (1 / 2) (commitFb D 2 (1 / 2)) ⟨1, F1⟩ ⟨0, F1⟩ := by
  have htr0 : D.trial 1 ((1 / 2 : ℝ) ^ 0) = -3 := by rw [D_trial, dir_one]; norm_num
  have htr1 : D.trial 1 ((1 / 2 : ℝ) ^ 1) = -1 := by rw [D_trial, dir_one]; norm_num
  have htr2 : D.trial 1 ((1 / 2 : ℝ) ^ 2) = 0 := by rw [D_trial, dir_one]; norm_num
  have hrej : ∀ j < 2, ¬ Acceptable σF η D ⟨1, F1⟩ ((1 / 2 : ℝ) ^ j) := by
    intro j hj
    have hin : (trialM D ⟨1, F1⟩ ((1 / 2 : ℝ) ^ j)).pair ∈ F1 := by
      interval_cases j
      · rw [trialM, htr0, D_meas, pair_mem_F1]
        simp only [Meas.pair, meas, c_m3, c_zero]; norm_num
      · rw [trialM, htr1, D_meas, pair_mem_F1]
        simp only [Meas.pair, meas, c_m1, c_zero]; norm_num
    rintro (hf | hh)
    · exact hf.1 hin
    · exact hh.1 hin
  refine CapStep.fallback _ _ hrej ?_
  show (⟨0, F1⟩ : St ℝ (Set (ℝ × ℝ))) = ⟨D.trial 1 ((1 / 2) ^ 2), F1⟩
  rw [htr2]

/-- **T2 (the run exists).** `filterRun` is an infinite run of hven's capped relation with the
commit fallback (for every Armijo constant `η`), from a legitimate initial state of W&B05
Algorithm I. -/
theorem T2_run (η : ℝ) :
    IsRun (CapStep σF η D 2 (1 / 2) (commitFb D 2 (1 / 2))) filterRun ∧
      FilterInit hvenFilterP D (filterRun 0) := by
  refine ⟨?_, rfl, ?_⟩
  · intro k
    rcases k with _ | n
    · simpa [filterRun, F1] using step_from_zero η hvenFilterP.F0 F0_sub_F1
    · rcases Nat.mod_two_eq_zero_or_one n with h | h
      · have h' : (n + 1) % 2 = 1 := by omega
        simp only [filterRun, h, h', ↓reduceIte]
        exact step_from_one η
      · have h' : (n + 1) % 2 = 0 := by omega
        simp only [filterRun, h, h', one_ne_zero, ↓reduceIte]
        simpa [F1_union] using step_from_zero η F1 subset_rfl
  · show |c 0| < 10000
    rw [c_zero]; norm_num

theorem filterRun_even (n : ℕ) : filterRun (2 * n + 2) = ⟨0, F1⟩ := by
  simp [filterRun, Nat.add_mod]

theorem filterRun_odd (n : ℕ) : filterRun (2 * n + 1) = ⟨1, F1⟩ := by
  simp [filterRun]

/-- **T2 (invariant fails).** At every even iteration `k = 2n + 2` the committed iterate's pair
lies inside the current filter: `(θ_k, φ_k) ∈ F_k`, the negation of W&B05 Remark 3 / T1 (i). -/
theorem T2_inside_filter (n : ℕ) :
    (curM D (filterRun (2 * n + 2))).pair ∈ (filterRun (2 * n + 2)).s := by
  rw [filterRun_even]; exact zero_mem_F1

/-- **T2 (cycling).** The run is periodic with period 2 in its measures from `k = 0`, so it
revisits `(θ, φ)(x_0)` infinitely often after `x_0`'s corner entered the filter. -/
theorem T2_periodic (k : ℕ) : (curM D (filterRun (k + 2))).pair = (curM D (filterRun k)).pair := by
  rcases Nat.even_or_odd' k with ⟨n, rfl | rfl⟩
  · rcases n with _ | n
    · simp [filterRun, curM]
    · have : 2 * (n + 1) + 2 = 2 * (n + 1) + 2 := rfl
      rw [show 2 * (n + 1) = 2 * n + 2 by ring, filterRun_even,
        show 2 * n + 2 + 2 = 2 * (n + 1) + 2 by ring, filterRun_even]
  · rw [show 2 * n + 1 + 2 = 2 * (n + 1) + 1 by ring, filterRun_odd, filterRun_odd]

/-- **T2 (not a run of W&B05 Algorithm I).** For any Armijo constant `η > 0`, `filterRun` is not
a run of the reference filter relation — by `filter_no_cycle` (all iterates have `θ > 0`, so the
Lemma 4 hypothesis is vacuous). -/
theorem T2_not_reference_run (η : ℝ) (hη : 0 < η) : ¬ IsRun (FilterRef hvenFilterP η D) filterRun := by
  intro hrun
  have hθ : ∀ k, 0 < (curM D (filterRun k)).θ := by
    intro k
    rcases k with _ | n
    · show 0 < |c 0|; rw [c_zero]; norm_num
    · show 0 < |c (filterRun (n + 1)).x|
      rcases Nat.mod_two_eq_zero_or_one n with h | h <;> simp [filterRun, h, c_one, c_zero]
  refine filter_no_cycle hvenFilterP η D hη hrun (T2_run η).2
    (fun k h => absurd h (ne_of_gt (hθ k))) ⟨0, 2, by norm_num, fun k _ => T2_periodic k⟩

/-- **T2 (the commit is not a sound fallback).** hven's commit rule violates the T3 specification
`FallbackSound`: its transition from `(x = 1, F1)` is neither a step of W&B05 Algorithm I nor a
stay. -/
theorem T2_commit_not_sound (η : ℝ) : ¬ FallbackSound σF η D (commitFb D 2 (1 / 2)) := by
  intro hs
  have hfb : commitFb D 2 (1 / 2) (⟨1, F1⟩ : St ℝ (Set (ℝ × ℝ))) ⟨0, F1⟩ := by
    show (⟨0, F1⟩ : St ℝ (Set (ℝ × ℝ))) = ⟨D.trial 1 ((1 / 2) ^ 2), F1⟩
    rw [D_trial, dir_one]; norm_num
  rcases hs _ _ hfb with hR | hS
  · have hv : σF.member F1 (curM D ⟨1, F1⟩) := one_not_mem_F1
    exact (refStep_preserves hvenFilterP.strategy_lawful hv hR).1 zero_mem_F1
  · have := congrArg St.x hS
    norm_num at this

end

end GlobalizationProofs.Example
