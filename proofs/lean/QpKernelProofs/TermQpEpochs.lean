import QpKernelProofs.TermQpLeast

/-!
# Runs with finitely many changes of the epoch

Exact arithmetic. `TermRep` joins epochs by basis repairs, which keep the point. Here a change of
the epoch is arbitrary, as long as the new state satisfies the counting invariant: it may move the
point, raise `q` and replace the working labels, the temporaries and all data. All epochs have the
same variables and the same labels.

* The bookkeeping is a number `β k`. At each index either `β` drops, and then nothing at all is
  asked of the step; or `β` and the epoch stay and the step is one of `TermModel.StepZ` for the data
  of that epoch. So an epoch cannot change without a drop of `β`.
* `TermModel.budget`: an infinite run stays, from some index on, in one epoch, at one point, with
  one set of temporaries. `QpLink.QpData.budget_least`: under the least-label rule there is no
  infinite run. `QpLink.QpData.budget_rank`: the same if each epoch has its own order of the labels
  and its own set of labels that the rule never deletes.

That a budget exists is a HYPOTHESIS: some natural number has to drop at every change of the epoch.
If only a limit on the number of iterations supplies it, the theorem says no more than this limit.
Events that change neither the abstract state nor `β` are not steps of the run; they have to be left
out of the sequence and bounded separately (`TermRep.stutter_bound`).

Inside an epoch everything is as in `TermQpLeast`: sides fixed, exact ratio test, every label with a
nonzero rate takes part, a threshold of exactly zero, no skipped blocker, no capped step. Nothing is
said about where a run ends, nor about rounding.
-/

namespace QpKernelProofs

open Matrix

namespace TermModel

variable {ι V : Type*} [DecidableEq ι]

/-- **With a budget for the changes of the epoch an infinite run comes to rest.** `ep k` is the
epoch and `β k` the budget left at index `k`. At each index the epoch and the budget stay and the
step is one of the machine for the data of the epoch, or the budget drops and the step is arbitrary.
Then from some index on the epoch, the point and the set of temporaries do not change. The counting
invariant is asked at every index, because a change of the epoch need not keep it. No condition on
the active rows. -/
theorem budget {E : Type*} (M : E → TermModel ι V) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι V) (hI : ∀ k, (M (ep k)).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧ (M (ep k)).StepZ (f k) (f (k + 1))) ∨
      β (k + 1) < β k) :
    ∃ N, ∀ k ≥ N, ep k = ep N ∧ (M (ep N)).StepZ (f k) (f (k + 1)) ∧ (f k).x = (f N).x ∧
      (f k).T = (f N).T := by
  obtain ⟨N, hN⟩ := eventually_const β fun k =>
    (hs k).elim (fun h => h.2.1.le) le_of_lt
  have hk : ∀ k ≥ N, ep (k + 1) = ep k ∧ (M (ep k)).StepZ (f k) (f (k + 1)) := fun k hk => by
    have h1 := hN k hk
    have h2 := hN (k + 1) (by omega)
    rcases hs k with h | h
    · exact ⟨h.1, h.2.2⟩
    · omega
  have he : ∀ k ≥ N, ep k = ep N := fun k hkN => by
    induction k, hkN using Nat.le_induction with
    | base => rfl
    | succ k hkN ih => exact (hk k hkN).1.trans ih
  obtain ⟨L, hL⟩ := infinite_runZ_stalls (M := M (ep N)) (fun k => f (N + k)) (hI N)
    fun k => he (N + k) (by omega) ▸ (hk (N + k) (by omega)).2
  refine ⟨N + L, fun k hkL => ?_⟩
  obtain ⟨i, rfl⟩ := Nat.exists_eq_add_of_le (show N ≤ k by omega)
  have e := he (N + L) (by omega)
  exact ⟨(he _ (by omega)).trans e.symm,
    by rw [e, ← he (N + i) (by omega)]; exact (hk _ (by omega)).2,
    hL i (by omega)⟩

end TermModel

namespace QpLink.QpData

/-- **Finite runs across arbitrary changes of the epoch, with an order and a set of kept labels for
each epoch.** `rk e` ranks the labels in the epoch `e`; the labels of `X e` are never deleted there
at a step that keeps the point. If a budget drops at every change of the epoch, and if from some
index on every step that keeps the point and is made while the budget stays obeys the rule of its
epoch, then the run is finite. -/
theorem budget_rank {κ ι E : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι]
    (D : E → QpData κ ι) (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : E → ι → ℕ)
    (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (hr : ∃ N, ∀ k ≥ N, β (k + 1) = β k → (f (k + 1)).x = (f k).x →
      (D (ep k)).LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False := by
  obtain ⟨N, hN⟩ := TermModel.budget (fun e => (D e).model (app e)) ep β f hI hs
  obtain ⟨B, hB⟩ := TermModel.eventually_const β fun k =>
    (hs k).elim (fun h => h.2.1.le) le_of_lt
  obtain ⟨L, hr⟩ := hr
  refine no_infinite_run_rank (D := D (ep N)) (app := app (ep N)) (hrk (ep N)) (X (ep N))
    (fun k => f (N + k)) (hI N) (fun k => (hN (N + k) (by omega)).2.1) ⟨L + B, fun k hk hx => ?_⟩
  have hβ : β (N + k + 1) = β (N + k) :=
    (hB _ (by omega)).trans (hB _ (by omega)).symm
  have := hr (N + k) (by omega) hβ hx
  rwa [(hN (N + k) (by omega)).1] at this

/-- **The least-label rule with a budget for the changes of the epoch.** Each epoch has its own data
`D e`; a change of the epoch may move the point, raise `q` and replace the working labels, but a
natural number drops at it. If from some index on every step that keeps the point obeys the rule,
the run is finite, with no condition on the active rows. The states need not be `Good`: only the
counting invariant is asked. The order of the labels is one and the same; since the rule is asked
only from some index on, it may be taken to be the order in force after the last change. -/
theorem budget_least {κ ι E : Type*} [Fintype κ] [Fintype ι] [LinearOrder ι]
    (D : E → QpData κ ι) (app : E → MState ι (κ → ℝ) → ι → Prop) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (hr : ∃ N, ∀ k ≥ N, (f (k + 1)).x = (f k).x →
      (D (ep k)).Least (app (ep k)) (f k) (f (k + 1))) : False := by
  let e : ι ≃o Fin (Fintype.card ι) := (Fintype.orderIsoFinOfCardEq ι rfl).symm
  refine budget_rank D app (fun _ i => (e i : ℕ)) (fun _ i j h => e.injective (Fin.ext h))
    (fun _ => ∅) ep β f hI hs (hr.imp fun N h k hk _ hx => ?_)
  obtain ⟨h1, h2⟩ := h k hk hx
  exact ⟨fun j hj hj' => ⟨id, fun i hi _ hok => e.monotone (h1 j hj hj' i hi hok)⟩,
    fun b hb hb' => (h2 b hb hb').imp fun p hp =>
      ⟨hp.1, hp.2.1, hp.2.2.1, fun i hi => e.monotone (hp.2.2.2 i hi)⟩⟩

end QpLink.QpData

end QpKernelProofs
