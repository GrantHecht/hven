import GlobalizationProofs.Filter

/-!
# Non-monotone filter events: what each does to T1

hven's IPM filter is not monotone (README, model–code item 3). Three events can remove entries:
* the **reset heuristic** (`kFilterResetTrigger` / `kFilterMaxResets`, `Filter::clear`): after 5
  successive filter-caused rejections the filter is emptied, at most 5 times per phase; the θ_max
  ceiling is kept. The per-phase counter is zeroed by `reset_bounds`, so over a run with infinitely
  many μ-phases the clears are not bounded;
* **retraction** (`restore_acceptance_state`): the filter returns to its state before the last
  acceptance;
* **`reset_bounds`** at a μ change: the filter is emptied and θ_max re-derived from the next θ —
  a re-initialization with new constants (and a new merit function φ_μ).

The first two are modelled as a `Shrink` (`F ← G` with `F_0 ⊆ G ⊆ F`, `G` up-closed); the third as
a restart from `FilterInit` for new parameters. Results: membership, up-closedness and the θ_max
bound (T1 (i), (iii), (iv)) survive every shrink (`shrink_keeps`); monotonicity (ii) does not
(`shrink_not_monotone`); no-cycling survives finitely many shrinks or restarts
(`filter_no_cycle_tail`) and FAILS with infinitely many clears (`clear_cycle_counterexample`).
-/

namespace GlobalizationProofs

open Filter Topology

namespace FilterParams

variable (P : FilterParams)

/-- A filter shrink event: `F ← G` with `F_0 ⊆ G ⊆ F` and `G` up-closed. Covers hven's clear
(`G = F_0`) and retraction (`G` = the filter before the last augmentation, an earlier `F_j`,
which contains `F_0` and is up-closed by `T1_filter_invariant` (ii), (iii)). -/
def Shrink (F G : Set (ℝ × ℝ)) : Prop := P.F0 ⊆ G ∧ G ⊆ F ∧ UpClosed G

/-- T1 (i), (iii), (iv) survive a shrink: a point outside `F` is outside `G`, `G` is up-closed,
and the point's θ is below θ_max. -/
theorem shrink_keeps {F G : Set (ℝ × ℝ)} (h : P.Shrink F G) {m : Meas} (hm : m.pair ∉ F) :
    m.pair ∉ G ∧ UpClosed G ∧ m.θ < P.θmax := by
  refine ⟨fun hG => hm (h.2.1 hG), h.2.2, ?_⟩
  by_contra hc
  exact hm (h.2.1 (h.1 (not_lt.mp hc)))

/-- T1 (ii) (monotonicity) does not survive: a shrink can remove pairs. -/
theorem shrink_not_monotone : ∃ F G : Set (ℝ × ℝ), P.Shrink F G ∧ ¬ F ⊆ G := by
  refine ⟨Set.univ, P.F0, ⟨subset_rfl, Set.subset_univ _, P.upClosed_F0⟩, fun h => ?_⟩
  have := h (Set.mem_univ (P.θmax - 1, 0))
  simp only [F0, Set.mem_ofPred_eq] at this
  linarith

end FilterParams

section Tail

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- `filter_no_cycle` from any admissible start (not only `F_0`): the proof uses only T1 (i) and
(ii), which `refRun_invariant` gives from membership at the start. -/
theorem filter_no_cycle_of_member (hη : 0 < η) {seq : ℕ → St X (Set (ℝ × ℝ))}
    (hrun : IsRun (FilterRef P η D) seq) (hm0 : (curM D (seq 0)).pair ∉ (seq 0).s)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  rintro ⟨K, p, hp, hper⟩
  have hcase := fun k => filter_step_cases P η D hη (hL4 k) (hrun k)
  have hinv := refRun_invariant P.strategy_lawful hrun hm0
  by_cases hall : ∀ j ≥ K, (curM D (seq (j + 1))).φ < (curM D (seq j)).φ
  · have hdec : ∀ n, 0 < n → (curM D (seq (K + n))).φ < (curM D (seq K)).φ := by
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
  · push Not at hall
    obtain ⟨j, hj, hnot⟩ := hall
    obtain ⟨hθ, hF⟩ := (hcase j).resolve_left (not_lt.mpr hnot)
    have hsub : (seq (j + 1)).s ⊆ (seq (j + p)).s := (hinv (j + p)).2 (j + 1) (by omega)
    apply (hinv (j + p)).1
    show (curM D (seq (j + p))).pair ∈ (seq (j + p)).s
    rw [hper j hj]
    exact hsub (hF ▸ Or.inr (P.self_mem_openRegion _ hθ))

/-- **No cycling survives finitely many non-monotone events.** If from some index `K` on every
step is a reference filter step and the iterate at `K` is admissible — e.g. after the last clear,
retraction or `reset_bounds` (a restart from `F_0` for the then-current constants) — the run is
not eventually periodic in `(θ, φ)`. -/
theorem filter_no_cycle_tail (hη : 0 < η) {seq : ℕ → St X (Set (ℝ × ℝ))} {K : ℕ}
    (hstep : ∀ k ≥ K, FilterRef P η D (seq k) (seq (k + 1)))
    (hmK : (curM D (seq K)).pair ∉ (seq K).s)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K' p, 0 < p ∧ ∀ k ≥ K', (curM D (seq (k + p))).pair = (curM D (seq k)).pair := by
  rintro ⟨K', p, hp, hper⟩
  refine filter_no_cycle_of_member P η D hη (seq := fun n => seq (n + K)) (fun n => ?_) (by rwa [Nat.zero_add])
    (fun n => hL4 (n + K)) ⟨K', p, hp, fun k hk => ?_⟩
  · have := hstep (n + K) (by omega); rwa [show n + K + 1 = n + 1 + K by omega] at this
  · have := hper (k + K) (by omega); rwa [show k + K + p = k + p + K by omega] at this

/-- T1 restarts after a `reset_bounds` re-initialization: if the state at `K` is an initial state
for (possibly new) parameters `P'` and the run is a reference run for `P'` from `K` on, T1 holds
for `P'` at every `k ≥ K`. -/
theorem T1_after_restart (P' : FilterParams) {seq : ℕ → St X (Set (ℝ × ℝ))} {K : ℕ}
    (hstep : ∀ k ≥ K, FilterRef P' η D (seq k) (seq (k + 1))) (h0 : FilterInit P' D (seq K))
    (k : ℕ) (hk : K ≤ k) :
    (curM D (seq k)).pair ∉ (seq k).s ∧ (∀ j, K ≤ j → j ≤ k → (seq j).s ⊆ (seq k).s) ∧
      FilterParams.UpClosed (seq k).s ∧ (curM D (seq k)).θ < P'.θmax := by
  have hrun : IsRun (FilterRef P' η D) (fun n => seq (n + K)) := fun n => by
    have := hstep (n + K) (by omega); rwa [show n + K + 1 = n + 1 + K by omega] at this
  have h := T1_filter_invariant P' η D hrun (by rwa [Nat.zero_add]) (k - K)
  rw [show k - K + K = k by omega] at h
  refine ⟨h.1, fun j hj1 hj2 => ?_, h.2.2⟩
  have := h.2.1 (j - K) (by omega)
  rwa [show j - K + K = j by omega] at this

end Tail

section ClearCycle

variable (P : FilterParams)

noncomputable section

/-- Two measure values: `A = (t, 0)` and `B = (t/(1−γ_θ), −γ_φ t)` with `t = θ_max(1−γ_θ)/2`. -/
def tA : ℝ := P.θmax * (1 - P.γθ) / 2

def clearD (hθ : 0 < P.θmax) : LSData ℕ where
  meas n := if n % 2 = 0 then ⟨tA P, 0, by unfold tA; nlinarith [P.hγθ1]⟩
    else ⟨tA P / (1 - P.γθ), -(P.γφ * tA P), by unfold tA; have := sub_pos.mpr P.hγθ1; positivity⟩
  trial x _ := x + 1
  model _ α := α * 0

def clearSeq (hθ : 0 < P.θmax) (k : ℕ) : St ℕ (Set (ℝ × ℝ)) :=
  ⟨(k + 1) / 2, if k % 2 = 0 then P.F0 else P.F0 ∪ P.openRegion ((clearD P hθ).meas (k / 2))⟩

/-- **Infinitely many clears break no-cycling — in the ABSTRACT clear relation.** For every
`FilterParams` with `θ_max > 0`, there is a run alternating an accepted h-type reference filter
step with a clear (`F ← F_0`, a `Shrink` that keeps the point), starting from `F_0` with the
point admissible, that is periodic in `(θ, φ)` with period 4 and has `θ ≥ θ_max(1−γ_θ)/2 > 0`
forever. A valid abstract warning, NOT a fixed-phase hven run: the relation allows a clear after
every step, while hven clears only after `kFilterResetTrigger = 5` successive filter rejections
and at most `kFilterMaxResets = 5` times per phase (`src/ipm/ipm_solver_globalization.cpp:2141-2146`).
Reachability: `FilterAcceptance::reset_bounds` zeroes the clear count (`:2050-2055`), and it is
reached through `reset()` on two channels: a μ change, and entry into the feasibility phase
(`notify_switch_to_feasibility`, `:2221-2253`, which stashes the optimality-phase count and then
calls `reset()`; the exit restores the stashed count, `:2282-2285`). [ANCHOR-DRIFT 2026-12-14:
all four @ f651ed1f8, re-anchored from a1bcf9a30 `:2145-2150`, `:2054-2059`, `:2225-2257`,
`:2286-2289`; cited lines unchanged.] So infinitely many clears need
infinitely many reset epochs — μ changes or feasibility-phase entries. One shipped solve is finite
(its iteration budget), so this is not reachable in one shipped solve. The witness models
neither the actual phase triggers, nor the entry/exit filter augmentations, nor the cross-segment
merit: across μ-phases `φ_μ` changes where this instance keeps `φ` fixed. -/
theorem clear_cycle_counterexample (hθ : 0 < P.θmax) (η : ℝ) :
    FilterInit P (clearD P hθ) (clearSeq P hθ 0) ∧
    (∀ k, FilterRef P η (clearD P hθ) (clearSeq P hθ k) (clearSeq P hθ (k + 1)) ∨
      ((clearSeq P hθ (k + 1)).x = (clearSeq P hθ k).x ∧
        P.Shrink (clearSeq P hθ k).s (clearSeq P hθ (k + 1)).s)) ∧
    (∀ k, (curM (clearD P hθ) (clearSeq P hθ (k + 4))).pair =
      (curM (clearD P hθ) (clearSeq P hθ k)).pair) ∧
    (∀ k, tA P ≤ (curM (clearD P hθ) (clearSeq P hθ k)).θ) := by
  have hg := sub_pos.mpr P.hγθ1
  have ht : 0 < tA P := by unfold tA; positivity
  have htB : tA P / (1 - P.γθ) = P.θmax / 2 := by unfold tA; field_simp
  have hAB : tA P ≤ tA P / (1 - P.γθ) := by
    rw [htB]; unfold tA; nlinarith [P.hγθ0]
  have hlt : ∀ n, ((clearD P hθ).meas n).θ < P.θmax := by
    intro n; simp only [clearD]; split_ifs
    · show tA P < P.θmax; unfold tA; nlinarith [P.hγθ0]
    · show tA P / (1 - P.γθ) < P.θmax; rw [htB]; linarith
  have hge : ∀ n, tA P ≤ ((clearD P hθ).meas n).θ := by
    intro n; simp only [clearD]; split_ifs
    · exact le_rfl
    · exact hAB
  refine ⟨⟨by simp [clearSeq], hlt 0⟩, fun k => ?_, fun k => ?_, fun k => hge _⟩
  · obtain ⟨j, rfl | rfl⟩ := Nat.even_or_odd' k
    · left
      have e0 : clearSeq P hθ (2 * j) = ⟨j, P.F0⟩ := by
        simp only [clearSeq, show (2 * j + 1) / 2 = j by omega, show 2 * j % 2 = 0 by omega,
          ↓reduceIte]
      have e1 : clearSeq P hθ (2 * j + 1) = ⟨(clearD P hθ).trial j 1,
          P.F0 ∪ P.openRegion (curM (clearD P hθ) (⟨j, P.F0⟩ : St ℕ (Set (ℝ × ℝ))))⟩ := by
        simp only [clearSeq, show (2 * j + 1 + 1) / 2 = j + 1 by omega,
          show (2 * j + 1) % 2 = 1 by omega, show (2 * j + 1) / 2 = j by omega]
        rfl
      rw [e0, e1]
      refine RefStep.h (σ := P.strategy P.openRegion) ⟨j, P.F0⟩ 1 one_pos ⟨?_, ?_, ?_⟩
      · show ¬ P.θmax ≤ ((clearD P hθ).meas (j + 1)).θ
        exact not_le.mpr (hlt _)
      · show ¬ ((1 : ℝ) * 0 < 0 ∧ _)
        simp
      · show ((clearD P hθ).meas (j + 1)).θ ≤ (1 - P.γθ) * ((clearD P hθ).meas j).θ ∨
          ((clearD P hθ).meas (j + 1)).φ ≤ ((clearD P hθ).meas j).φ - P.γφ * ((clearD P hθ).meas j).θ
        rcases Nat.mod_two_eq_zero_or_one j with hj | hj
        · right
          simp only [clearD, hj, show (j + 1) % 2 = 1 by omega, ↓reduceIte]
          norm_num
        · left
          simp only [clearD, hj, show (j + 1) % 2 = 0 by omega, ↓reduceIte]
          norm_num
          field_simp
          rfl
    · right
      refine ⟨?_, ?_, ?_, ?_⟩
      · simp only [clearSeq]; omega
      · simp only [clearSeq, show (2 * j + 1 + 1) % 2 = 0 by omega, ↓reduceIte]
        exact subset_rfl
      · simp only [clearSeq, show (2 * j + 1 + 1) % 2 = 0 by omega,
          show (2 * j + 1) % 2 = 1 by omega, ↓reduceIte]
        exact Set.subset_union_left
      · simp only [clearSeq, show (2 * j + 1 + 1) % 2 = 0 by omega, ↓reduceIte]
        exact P.upClosed_F0
  · simp only [clearSeq, curM, clearD, Meas.pair,
      show (k + 4 + 1) / 2 % 2 = (k + 1) / 2 % 2 by omega]

end

end ClearCycle

end GlobalizationProofs
