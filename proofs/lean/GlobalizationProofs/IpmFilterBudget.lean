import GlobalizationProofs.SqpResume

/-!
# IF-1 (remaining): budgeted filter clears — the period-4 cycle is unreachable

Code pinned at `m8-api-round` @ f651ed1f8. Constants
`include/hven/detail/ipm/globalization/filter_acceptance.h:17-30` (max resets per phase = 5);
the per-phase cap is enforced in `ipm_solver_globalization.cpp` (~`:2145` region); a μ-event
resets the phase (`ipm_solver.cpp:4454-4456`); μ-events are bounded by the iteration budget.

Shrink-survival, no-cycling-while-membership-holds, and the infinite-clears counterexample are
already PROVED (`shrink_keeps`, `filter_no_cycle_of_member`, `clear_cycle_counterexample`).
What remained was the budget composition, proved here:
* `budgeted_clears_bound`: in a run whose iterations are partitioned into phases `0..m` with at
  most 5 clears per phase, every prefix holds at most `5·(m + 1)` clears;
* `clears_eventually_stop`: hence the clears stop — some iteration is the last clear
  (`SqpResume.eventually_of_count_le`); the period-4 clear cycle of
  `clear_cycle_counterexample`, which needs infinitely many clears, is unreachable in ANY
  budgeted run, terminating or not — in particular in every run with μ-events ≤ the iteration
  budget. The audit's code-fact paragraph, promoted to a theorem over the event-schedule
  model.

## Code hypotheses

V1. The phase function: `phase k` is the number of μ-events at or before iteration `k`,
    bounded by `m` (≤ `max_iterations` in a budgeted solve, `ipm_solver.cpp:4454-4456`).
V2. The per-phase cap: at most 5 filter clears are dispatched within one phase
    (`filter_acceptance.h:17-30`'s `max resets = 5`, enforced at the ~`:2145` region).
-/

namespace GlobalizationProofs

namespace IpmFilterBudget

/-- **The budget composition**: with iterations partitioned into phases `0..m` (V1) and at most
5 clears per phase (V2), every prefix holds at most `5·(m + 1)` clears. -/
theorem budgeted_clears_bound {m : ℕ} (phase : ℕ → ℕ) (hphase : ∀ k, phase k ≤ m)
    (clear : ℕ → Prop) [DecidablePred clear]
    (hcap : ∀ p N, ((Finset.range N).filter (fun k => clear k ∧ phase k = p)).card ≤ 5) :
    ∀ N, ((Finset.range N).filter clear).card ≤ 5 * (m + 1) := by
  classical
  intro N
  have hsub : (Finset.range N).filter clear ⊆
      (Finset.range (m + 1)).biUnion
        (fun p => (Finset.range N).filter (fun k => clear k ∧ phase k = p)) := by
    intro k hk
    rw [Finset.mem_filter] at hk
    rw [Finset.mem_biUnion]
    exact ⟨phase k, Finset.mem_range.mpr (Nat.lt_succ_of_le (hphase k)),
      Finset.mem_filter.mpr ⟨hk.1, hk.2, rfl⟩⟩
  calc ((Finset.range N).filter clear).card
      ≤ ((Finset.range (m + 1)).biUnion
          (fun p => (Finset.range N).filter (fun k => clear k ∧ phase k = p))).card :=
        Finset.card_le_card hsub
    _ ≤ ∑ p ∈ Finset.range (m + 1),
          ((Finset.range N).filter (fun k => clear k ∧ phase k = p)).card :=
        Finset.card_biUnion_le
    _ ≤ ∑ _p ∈ Finset.range (m + 1), 5 :=
        Finset.sum_le_sum (fun p _ => hcap p N)
    _ = 5 * (m + 1) := by rw [Finset.sum_const, Finset.card_range]; ring

/-- **The clears stop**: under the budget, some iteration is the last clear — the period-4
clear cycle (infinitely many clears, `clear_cycle_counterexample`) is unreachable in any
budgeted run. -/
theorem clears_eventually_stop {m : ℕ} (phase : ℕ → ℕ) (hphase : ∀ k, phase k ≤ m)
    (clear : ℕ → Prop) [DecidablePred clear]
    (hcap : ∀ p N, ((Finset.range N).filter (fun k => clear k ∧ phase k = p)).card ≤ 5) :
    ∃ K, ∀ k ≥ K, ¬ clear k :=
  SqpResume.eventually_of_count_le (5 * (m + 1))
    (budgeted_clears_bound phase hphase clear hcap)

end IpmFilterBudget

end GlobalizationProofs
