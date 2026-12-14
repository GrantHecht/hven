import GlobalizationProofs.SqpResume

/-!
# IF-1 (remaining): budgeted filter clears — the period-4 cycle is unreachable

Code pinned at `m8-api-round` @ f651ed1f8. Constants
`include/hven/detail/ipm/globalization/filter_acceptance.h:17-30` (max resets per working
state = 5); the cap counter `n_filter_resets_` is zeroed by `reset_bounds`
(`ipm_solver_globalization.cpp:2039-2056`).

**The counting unit is the RESET EPOCH — a working filter/reset-counter instance as ARMED —
not the μ-phase.** A fresh instance is armed on THREE channels: a μ-event
(`ipm_solver.cpp:4454-4456`, via `reset()` → `reset_bounds`), every feasibility-phase entry
(`notify_switch_to_feasibility` stashes the optimality state and calls `reset()`,
`ipm_solver_globalization.cpp:2221-2254`), AND every acceptance-state RETRACTION, which rolls
the clear counter back and so re-arms the cap (`restore_acceptance_state`, `:2176-2181` —
review correction: clears CAN be retracted); the feasibility EXIT restores the stashed
optimality instance with its counters (`:2282-2285`), resuming an earlier epoch rather than
opening one. A μ-event-only phase count is NOT a valid budget: two feasibility entries at one
fixed μ carry two fresh working filters, each worth 5 clears — 10 clears at zero μ-events.
(This corrects an earlier revision of this entry, which bounded clears by `5·(μ-events + 1)`;
this review round.) Epoch count per solve ≤ 1 + μ-events + feasibility entries + retractions,
each bounded by the iteration budget.

Shrink-survival, no-cycling-while-membership-holds, and the infinite-clears counterexample are
already PROVED (`shrink_keeps`, `filter_no_cycle_of_member`, `clear_cycle_counterexample`).
What remained was the budget composition, proved here:
* `budgeted_clears_bound`: in a run whose iterations are mapped to reset epochs `0..m` (the
  map need not be monotone — a feasibility exit resumes an earlier epoch — and the theorem
  never uses monotonicity) with at most 5 clears per epoch, every prefix holds at most
  `5·(m + 1)` clears;
* `clears_eventually_stop`: hence the clears stop — some iteration is the last clear
  (`SqpResume.eventually_of_count_le`); the period-4 clear cycle of
  `clear_cycle_counterexample`, which needs infinitely many clears, is unreachable in ANY
  budgeted run, terminating or not — in particular in every run whose μ-events, feasibility
  entries and retractions are each ≤ the iteration budget.

## Code hypotheses

V1. The epoch function: `epoch k` is the index of the working filter/reset-counter INSTANCE
    armed at iteration `k`; instances are opened at μ-events (`ipm_solver.cpp:4454-4456`), at
    feasibility-phase entries (`ipm_solver_globalization.cpp:2221-2254`), and — review
    correction — at acceptance-state RETRACTIONS, which roll the live counters back
    (`restore_acceptance_state`, `:2176-2181`) and so re-arm the cap; the feasibility exit
    restores the stashed instance (`:2282-2285`). The instance count is bounded by `m`
    (≤ 1 + μ-events + feasibility entries + retractions ≤ `max_iterations` terms in a budgeted
    solve; the theorems are generic over the epoch map, so the extra channel only grows `m`).
V2. The per-instance cap: at most 5 filter clears are dispatched within one ARMED instance
    (`filter_acceptance.h:17-30`'s `max resets = 5`). `n_filter_resets_` is zeroed at
    `initialize_bounds` (`:2039-2048`) AND at `reset_bounds` (`:2050-2056`), moved whole by
    stash/restore, and ROLLED BACK by `restore_acceptance_state` (`:2176-2181`) — the earlier
    "zeroed only at reset_bounds / clears never retracted" reading was WRONG; a retraction
    re-arms the cap, which is why V1 counts retractions as instance openings.
-/

namespace GlobalizationProofs

namespace IpmFilterBudget

/-- **The budget composition**: with iterations mapped to reset epochs `0..m` (V1 — μ-events,
feasibility entries AND retractions arm epochs; the map need not be monotone) and at most 5
clears per
epoch (V2), every prefix holds at most `5·(m + 1)` clears. -/
theorem budgeted_clears_bound {m : ℕ} (epoch : ℕ → ℕ) (hepoch : ∀ k, epoch k ≤ m)
    (clear : ℕ → Prop) [DecidablePred clear]
    (hcap : ∀ p N, ((Finset.range N).filter (fun k => clear k ∧ epoch k = p)).card ≤ 5) :
    ∀ N, ((Finset.range N).filter clear).card ≤ 5 * (m + 1) := by
  classical
  intro N
  have hsub : (Finset.range N).filter clear ⊆
      (Finset.range (m + 1)).biUnion
        (fun p => (Finset.range N).filter (fun k => clear k ∧ epoch k = p)) := by
    intro k hk
    rw [Finset.mem_filter] at hk
    rw [Finset.mem_biUnion]
    exact ⟨epoch k, Finset.mem_range.mpr (Nat.lt_succ_of_le (hepoch k)),
      Finset.mem_filter.mpr ⟨hk.1, hk.2, rfl⟩⟩
  calc ((Finset.range N).filter clear).card
      ≤ ((Finset.range (m + 1)).biUnion
          (fun p => (Finset.range N).filter (fun k => clear k ∧ epoch k = p))).card :=
        Finset.card_le_card hsub
    _ ≤ ∑ p ∈ Finset.range (m + 1),
          ((Finset.range N).filter (fun k => clear k ∧ epoch k = p)).card :=
        Finset.card_biUnion_le
    _ ≤ ∑ _p ∈ Finset.range (m + 1), 5 :=
        Finset.sum_le_sum (fun p _ => hcap p N)
    _ = 5 * (m + 1) := by rw [Finset.sum_const, Finset.card_range]; ring

/-- **The clears stop**: under the budget over reset epochs, some iteration is the last clear —
the period-4 clear cycle (infinitely many clears, `clear_cycle_counterexample`) is unreachable
in any budgeted run. -/
theorem clears_eventually_stop {m : ℕ} (epoch : ℕ → ℕ) (hepoch : ∀ k, epoch k ≤ m)
    (clear : ℕ → Prop) [DecidablePred clear]
    (hcap : ∀ p N, ((Finset.range N).filter (fun k => clear k ∧ epoch k = p)).card ≤ 5) :
    ∃ K, ∀ k ≥ K, ¬ clear k :=
  SqpResume.eventually_of_count_le (5 * (m + 1))
    (budgeted_clears_bound epoch hepoch clear hcap)

end IpmFilterBudget

end GlobalizationProofs
