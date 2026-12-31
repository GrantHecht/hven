import QpKernelProofs.TermQpEpochs
import QpKernelProofs.TermQpModels

/-!
# When the least-label rule has to be switched on: a repeated departure

Exact arithmetic, the setting of `TermQpLeast` and `TermQpEpochs`. The least-label rule ends every
run, but it restricts every step that keeps the point. Here the choices are free until there is a
sign of a cycle.

The repeat rule. The method keeps a list of keys, one for each departure since the point last
changed. A step that changes the point and a change of the epoch empty the list; nothing else does.
When the key of a departure is already in the list, a stall begins (`TermModel.InStall`). It lasts
until the list is emptied. In a stall every step that keeps the point obeys the least-label rule,
also the DELETE that begins the stall. The rule is about BOTH choices: the label that is deleted,
and the blocker that is held, also at a step that deletes nothing.

* `QpData.no_infinite_run_repeat`: every run through states of the method that follows the repeat
  rule is finite. `budget_repeat`: the same with a budget for the changes of the epoch, and with ONE
  order of the labels for all epochs.
* `no_infinite_run_repeat_rank`, `budget_repeat_rank`: the same if the labels of a set `X`, for
  example equality rows, are never deleted in a stall. In `budget_repeat_rank` each epoch has its
  own order.
* `budget_repeat_now`: the stall need not last. It is enough that the least-label rule is obeyed
  from a departure whose key is in the list up to the next departure. What matters is that the list
  is kept: `wheel_short_memory` has a run that cycles for ever if keys are forgotten too early.
* `budget_count`: the same if a stall begins after a fixed number of departures at one point.
  `budget_trigger` is the common form: any sign that is on from some index on in a run that rests at
  one point and deletes for ever.
* `leastRank_last_iff`: if the labels of `X` come last in the order, the rule that never deletes
  them is the least-label rule without exceptions, on a step that deletes none of them.

The key is an arbitrary function of the index with FINITELY MANY values, so it may contain more than
the state of the machine or less, and it may be a hash. This is part of the theorems.

Not stated as theorems, but clear from the definition of `InStall`: a finer key can only make a
stall begin later, a coarser one earlier. Only DELETEs are counted as departures here. A method that
also keeps the keys of other steps, or that keeps the list at a change of the epoch, is in a stall
whenever `InStall` holds; so it is covered, if it obeys the rule in all its stalls.

The limits are those of `TermQpLeast` and `TermQpEpochs`: sides fixed during an epoch, exact ratio
test, every label with a nonzero rate takes part, a threshold of exactly zero, no skipped blocker,
no capped step; that a budget exists is a hypothesis. Nothing is said about where a run ends, about
the number of steps, or about rounding.
-/

namespace QpKernelProofs

open Matrix

namespace TermModel

section

variable {ι V K : Type*} (f : ℕ → MState ι V) (β : ℕ → ℕ)

/-- The step at index `k` keeps the point and the budget `β`. In the theorems below `β` drops at
every change of the epoch, so such a step is no change of the epoch. -/
def Quiet (k : ℕ) : Prop := (f (k + 1)).x = (f k).x ∧ β (k + 1) = β k

/-- The step at index `k` is a DELETE: a label leaves the working set. -/
def Deletes (k : ℕ) : Prop := ∃ j ∈ (f k).W, j ∉ (f (k + 1)).W

/-- **In a stall at index `k`**, for the repeat rule with the key `key`: two DELETEs `i < j ≤ k`
have the same key, and from `i` on every step before `k` keeps the point and the epoch. So the list
is emptied only by a change of the point or of the epoch, the stall begins with the DELETE `j`
itself, and it lasts until the list is emptied. -/
def InStall (key : ℕ → K) (k : ℕ) : Prop :=
  ∃ i j, i < j ∧ j ≤ k ∧ Deletes f i ∧ Deletes f j ∧ key i = key j ∧
    ∀ l, i ≤ l → l < k → Quiet f β l

/-- As `InStall`, but `j` is the last DELETE up to `k`: the least-label rule is asked only from a
DELETE with a repeated key up to the next DELETE. -/
def RepeatNow (key : ℕ → K) (k : ℕ) : Prop :=
  ∃ i j, i < j ∧ j ≤ k ∧ Deletes f i ∧ Deletes f j ∧ key i = key j ∧
    (∀ l, i ≤ l → l < k → Quiet f β l) ∧ ∀ l, j < l → l ≤ k → ¬ Deletes f l

/-- At least `z` DELETEs up to index `k` since the point or the epoch last changed. -/
def ManyDeletes (z k : ℕ) : Prop :=
  ∃ s : Finset ℕ, z ≤ s.card ∧ ∀ i ∈ s, i ≤ k ∧ Deletes f i ∧ ∀ l, i ≤ l → l < k → Quiet f β l

variable {f β}

theorem RepeatNow.inStall {key : ℕ → K} {k : ℕ} (h : RepeatNow f β key k) : InStall f β key k := by
  obtain ⟨i, j, h1, h2, h3, h4, h5, h6, -⟩ := h
  exact ⟨i, j, h1, h2, h3, h4, h5, h6⟩

/-- In a run that rests from index `N` on and deletes for ever, from some index on the last DELETE
has a key that is in the list. Only the finite number of keys is used. -/
theorem repeatNow_eventually [Finite K] (key : ℕ → K) {N : ℕ} (hq : ∀ k ≥ N, Quiet f β k)
    (hd : ∀ M, ∃ k ≥ M, Deletes f k) : ∃ M, ∀ k ≥ M, RepeatNow f β key k := by
  classical
  cases nonempty_fintype K
  -- for each key that occurs, one DELETE with this key
  have h1 : ∀ c, ∃ n, ∀ j ≥ N, Deletes f j → key j = c → N ≤ n ∧ Deletes f n ∧ key n = c := by
    intro c
    by_cases h : ∃ j ≥ N, Deletes f j ∧ key j = c
    · obtain ⟨n, h⟩ := h
      exact ⟨n, fun _ _ _ _ => h⟩
    · exact ⟨0, fun j h2 h3 h4 => absurd ⟨j, h2, h3, h4⟩ h⟩
  choose n hn using h1
  have hle : ∀ c, n c ≤ ∑ c, n c := fun c =>
    Finset.single_le_sum (fun _ _ => Nat.zero_le _) (Finset.mem_univ c)
  obtain ⟨M, hM, hMd⟩ := hd (N + ∑ c, n c + 1)
  refine ⟨M, fun k hk => ?_⟩
  have hj := Nat.findGreatest_spec (P := Deletes f) hk hMd
  have hMj : M ≤ Nat.findGreatest (Deletes f) k := Nat.le_findGreatest hk hMd
  have hlast : ∀ l, Nat.findGreatest (Deletes f) k < l → l ≤ k → ¬ Deletes f l :=
    fun l h1 h2 => Nat.findGreatest_is_greatest h1 h2
  have hjk : Nat.findGreatest (Deletes f) k ≤ k := Nat.findGreatest_le k
  generalize Nat.findGreatest (Deletes f) k = j at hj hMj hlast hjk
  obtain ⟨h1, h2, h3⟩ := hn (key j) j (by omega) hj rfl
  have := hle (key j)
  exact ⟨n (key j), j, by omega, hjk, h2, hj, h3, fun l hl _ => hq l (by omega), hlast⟩

theorem manyDeletes_eventually (z : ℕ) {N : ℕ} (hq : ∀ k ≥ N, Quiet f β k)
    (hd : ∀ M, ∃ k ≥ M, Deletes f k) : ∃ M, ∀ k ≥ M, ManyDeletes f β z k := by
  have hinf : {k | N ≤ k ∧ Deletes f k}.Infinite := by
    refine Set.infinite_of_not_bddAbove fun ⟨B, hB⟩ => ?_
    obtain ⟨k, hk, hkd⟩ := hd (N + B + 1)
    have := hB (show k ∈ {k | N ≤ k ∧ Deletes f k} from ⟨by omega, hkd⟩)
    omega
  obtain ⟨s, hs, hc⟩ := hinf.exists_subset_card_eq z
  refine ⟨s.sup id, fun k hk => ⟨s, hc.ge, fun i hi => ?_⟩⟩
  exact ⟨(Finset.le_sup (f := id) hi).trans hk, (hs hi).2, fun l hl _ => hq l ((hs hi).1.trans hl)⟩

end

end TermModel

namespace QpLink.QpData

open TermModel

section

variable {κ ι E K : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι]

/-- **The common form.** `On k` says that the least-label rule is switched on at index `k`. Suppose:
if the run rests at one point in one epoch and deletes for ever, the rule is on from some index on
(`hon`); and every step that is made while it is on and that keeps the point and the epoch obeys the
rule. Then the run is finite. Budget, rank and the sets `X e` as in `budget_rank`. -/
theorem budget_trigger (D : E → QpData κ ι) (app : E → MState ι (κ → ℝ) → ι → Prop)
    (rk : E → ι → ℕ) (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E)
    (β : ℕ → ℕ) (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (On : ℕ → Prop)
    (hon : ∀ N, (∀ k ≥ N, Quiet f β k) → (∀ M, ∃ k ≥ M, Deletes f k) → ∃ M, ∀ k ≥ M, On k)
    (hr : ∀ k, On k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False := by
  obtain ⟨N, hN⟩ := TermModel.budget (fun e => (D e).model (app e)) ep β f hI hs
  obtain ⟨B, hB⟩ := TermModel.eventually_const β fun k =>
    (hs k).elim (fun h => h.2.1.le) le_of_lt
  have hq : ∀ k ≥ N + B, Quiet f β k := fun k hk =>
    ⟨(hN (k + 1) (by omega)).2.2.1.trans (hN k (by omega)).2.2.1.symm,
      (hB (k + 1) (by omega)).trans (hB k (by omega)).symm⟩
  have hd : ∀ M, ∃ k ≥ M, Deletes f k := fun M => by
    obtain ⟨k, hk, -, -, j, hj, -, hW, -⟩ := TermModel.infinite_runZ_deletes
      (fun k => f (N + k)) (hI N) (fun k => (hN (N + k) (by omega)).2.1) M
    refine ⟨N + k, by omega, j, hj, ?_⟩
    have hW : (f (N + k + 1)).W = (f (N + k)).W.erase j := hW
    simp [hW]
  obtain ⟨M, hM⟩ := hon _ hq hd
  exact budget_rank D app rk hrk X ep β f hI hs
    ⟨M, fun k hk hβ hx => hr k (hM k hk) ⟨hx, hβ⟩⟩

/-- **The repeat rule in its weakest form**: the least-label rule is asked only from a DELETE whose
key is in the list up to the next DELETE, for the deleted label and for every blocker that is held
in between. The keys of ALL DELETEs, also of those made under the rule, have to be kept until the
point or the epoch changes, but the stall need not last that long. -/
theorem budget_repeat_now [Finite K] (D : E → QpData κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : E → ι → ℕ)
    (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (key : ℕ → K)
    (hr : ∀ k, RepeatNow f β key k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False :=
  budget_trigger D app rk hrk X ep β f hI hs _ (fun _ h1 h2 => repeatNow_eventually key h1 h2) hr

/-- **The repeat rule with a budget for the changes of the epoch**, an order for each epoch, and
sets `X e` of labels that are never deleted in a stall. -/
theorem budget_repeat_rank [Finite K] (D : E → QpData κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : E → ι → ℕ)
    (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (key : ℕ → K)
    (hr : ∀ k, InStall f β key k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False :=
  budget_repeat_now D app rk hrk X ep β f hI hs key fun k h => hr k h.inStall

/-- **A fixed count instead of a repeat**: the least-label rule is on once `z` DELETEs were made
since the point or the epoch last changed, the present one included. Every `z` gives a finite run.
A rule that is on once `z₀` steps in a row have kept the point is covered with `z = z₀ + 1` (an
argument, not a theorem). -/
theorem budget_count (z : ℕ) (D : E → QpData κ ι) (app : E → MState ι (κ → ℝ) → ι → Prop)
    (rk : E → ι → ℕ) (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E)
    (β : ℕ → ℕ) (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (hr : ∀ k, ManyDeletes f β z k → Quiet f β k →
      (D (ep k)).LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False :=
  budget_trigger D app rk hrk X ep β f hI hs _ (fun _ h1 h2 => manyDeletes_eventually z h1 h2) hr

/-- **The repeat rule within one epoch**, with a set `X` of labels that are never deleted in a
stall. The epoch never changes. Of the start only the counting invariant is asked. -/
theorem no_infinite_run_repeat_rank [Finite K] {D : QpData κ ι}
    {app : MState ι (κ → ℝ) → ι → Prop} {rk : ι → ℕ} (hrk : Function.Injective rk) (X : Set ι)
    (f : ℕ → MState ι (κ → ℝ)) (h0 : (D.model app).Inv (f 0))
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1))) (key : ℕ → K)
    (hr : ∀ k, InStall f (fun _ => 0) key k → (f (k + 1)).x = (f k).x →
      D.LeastRank app rk X (f k) (f (k + 1))) : False :=
  budget_repeat_rank (E := Unit) (fun _ => D) (fun _ => app) (fun _ => rk) (fun _ => hrk)
    (fun _ => X) (fun _ => ()) (fun _ => 0) f (TermModel.runZ_inv h0 hf)
    (fun k => Or.inl ⟨rfl, rfl, hf k⟩) key fun k h hq => hr k h hq.1

end

section

variable {κ ι E K : Type*} [Fintype κ] [Fintype ι] {D : QpData κ ι}
  {app : MState ι (κ → ℝ) → ι → Prop} {rk : ι → ℕ} {σ σ' : MState ι (κ → ℝ)}

/-- **Labels that are never deleted, placed last in the order.** If every label outside `X` comes
before every label of `X`, the rule that takes the least label outside `X` is the least-label rule
with no exception, on a step that deletes no label of `X`. Blockers may be labels of `X`; for them
the two rules ask the same. -/
theorem leastRank_last_iff [DecidableEq ι] {X : Set ι} (hX : ∀ i ∉ X, ∀ j ∈ X, rk i < rk j) :
    D.LeastRank app rk X σ σ' ↔
      D.LeastRank app rk ∅ σ σ' ∧ ∀ j ∈ σ.W, j ∉ σ'.W → j ∉ X := by
  constructor
  · rintro ⟨h1, h2⟩
    refine ⟨⟨fun j hj hj' => ⟨id, fun i hi _ hok => ?_⟩, h2⟩, fun j hj hj' => (h1 j hj hj').1⟩
    by_cases hiX : i ∈ X
    · exact (hX j (h1 j hj hj').1 i hiX).le
    · exact (h1 j hj hj').2 i hi hiX hok
  · rintro ⟨⟨h1, h2⟩, h3⟩
    exact ⟨fun j hj hj' => ⟨h3 j hj hj', fun i hi _ hok => (h1 j hj hj').2 i hi id hok⟩, h2⟩

/-- Without exceptions the rule for ranks is the rule for the order that the ranks describe. -/
theorem leastRank_empty_iff [LinearOrder ι] (hrk : StrictMono rk) :
    D.LeastRank app rk ∅ σ σ' ↔ D.Least app σ σ' := by
  constructor
  · rintro ⟨h1, h2⟩
    exact ⟨fun j hj hj' i hi hok => hrk.le_iff_le.1 ((h1 j hj hj').2 i hi id hok),
      fun b hb hb' => (h2 b hb hb').imp fun p hp =>
        ⟨hp.1, hp.2.1, hp.2.2.1, fun i hi => hrk.le_iff_le.1 (hp.2.2.2 i hi)⟩⟩
  · rintro ⟨h1, h2⟩
    exact ⟨fun j hj hj' => ⟨id, fun i hi _ hok => hrk.monotone (h1 j hj hj' i hi hok)⟩,
      fun b hb hb' => (h2 b hb hb').imp fun p hp =>
        ⟨hp.1, hp.2.1, hp.2.2.1, fun i hi => hrk.monotone (hp.2.2.2 i hi)⟩⟩

/-- Every finite linear order is described by ranks. -/
theorem exists_strictMono_rank (ι : Type*) [Fintype ι] [LinearOrder ι] :
    ∃ rk : ι → ℕ, StrictMono rk :=
  ⟨fun i => ((Fintype.orderIsoFinOfCardEq ι rfl).symm i : ℕ),
    fun _ _ h => (Fintype.orderIsoFinOfCardEq ι rfl).symm.strictMono h⟩

variable [LinearOrder ι]

/-- **The repeat rule with a budget for the changes of the epoch**, with one order of the labels in
all epochs and no exceptions. If the order changes with the epoch, use `budget_repeat_rank`. -/
theorem budget_repeat [Finite K] (D : E → QpData κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (ep : ℕ → E) (β : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((D (ep k)).model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ β (k + 1) = β k ∧
        ((D (ep k)).model (app (ep k))).StepZ (f k) (f (k + 1))) ∨ β (k + 1) < β k)
    (key : ℕ → K)
    (hr : ∀ k, InStall f β key k → Quiet f β k →
      (D (ep k)).Least (app (ep k)) (f k) (f (k + 1))) : False := by
  obtain ⟨rk, hrk⟩ := exists_strictMono_rank ι
  exact budget_repeat_rank D app (fun _ => rk) (fun _ => hrk.injective) (fun _ => ∅) ep β f hI hs
    key fun k h hq => (leastRank_empty_iff hrk).2 (hr k h hq)

/-- **The repeat rule ends every run.** The run is free until the key of a DELETE is among the keys
of the DELETEs made since the point last changed. From this DELETE on, until the point changes, the
least-label rule is obeyed. The keys take finitely many values and are otherwise arbitrary. -/
theorem no_infinite_run_repeat [Finite K] (f : ℕ → MState ι (κ → ℝ)) (hg : ∀ k, D.Good (f k))
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1))) (key : ℕ → K)
    (hr : ∀ k, InStall f (fun _ => 0) key k → (f (k + 1)).x = (f k).x →
      D.Least app (f k) (f (k + 1))) : False :=
  budget_repeat (E := Unit) (fun _ => D) (fun _ => app) (fun _ => ()) (fun _ => 0) f
    (fun k => (hg k).inv) (fun k => Or.inl ⟨rfl, rfl, hf k⟩) key fun k h hq => hr k h hq.1

/-- The repeat rule with the key of the machine: the working set and the temporaries. A key that
also says at which side each label is has finitely many values too (`no_infinite_run_repeat`). -/
theorem no_infinite_run_repeat_sets (f : ℕ → MState ι (κ → ℝ)) (hg : ∀ k, D.Good (f k))
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1)))
    (hr : ∀ k, InStall f (fun _ => 0) (fun k => ((f k).W, (f k).T)) k → (f (k + 1)).x = (f k).x →
      D.Least app (f k) (f (k + 1))) : False :=
  no_infinite_run_repeat f hg hf _ hr

end

/-- **The list has to be kept.** On `wheel` there is an infinite run at one point in which DELETEs
and steps that add a label alternate, and two DELETEs with the same key `(W, T)` are at least twelve
steps apart. A method that keeps only these keys of the last five DELETEs, or empties the list when
a label is added, never sees a repeat and may follow this run for ever. Class: RULE-LEVEL, for such
a rule with free choices outside a stall (exact arithmetic; a degenerate vertex). -/
theorem wheel_short_memory (app : MState (Fin 6) (Fin 3 → ℝ) → Fin 6 → Prop) :
    ∃ f : ℕ → MState (Fin 6) (Fin 3 → ℝ), (∀ k, wheel.Good (f k) ∧
        (wheel.model app).StepZ (f k) (f (k + 1)) ∧ (f k).x = 0) ∧
      (∀ i, Deletes f (2 * i) ∧ (f (2 * i + 1)).W ⊂ (f (2 * i + 2)).W) ∧
      ∀ i j, i < j → Deletes f i → Deletes f j → ((f i).W, (f i).T) = ((f j).W, (f j).T) →
        i + 12 ≤ j := by
  have hm : ∀ k, (wheelRun (k % 12)).W = (wheelRun k).W := fun k => by
    simp only [wheelRun, Nat.mod_mod]
  refine ⟨wheelRun, wheel_cycles app, fun i => ?_, fun i j hij _ _ h => ?_⟩
  · have key : ∀ a < 6, (∃ j ∈ (wheelRun (2 * a)).W, j ∉ (wheelRun (2 * a + 1)).W) ∧
        (wheelRun (2 * a + 1)).W ⊂ (wheelRun ((2 * a + 2) % 12)).W := by
      intro a ha
      interval_cases a <;> simp only [wheelRun] <;> decide
    have := key (i % 6) (Nat.mod_lt _ (by norm_num))
    rw [show 2 * (i % 6) = 2 * i % 12 by omega, show 2 * i % 12 + 1 = (2 * i + 1) % 12 by omega,
      show (2 * i % 12 + 2) % 12 = (2 * i + 2) % 12 by omega, hm, hm, hm] at this
    exact this
  have hW : (wheelRun i).W = (wheelRun j).W := congrArg Prod.fst h
  have key : ∀ a < 12, ∀ b < 12, (wheelRun a).W = (wheelRun b).W → a = b := by
    intro a ha b hb
    interval_cases a <;> interval_cases b <;> simp only [wheelRun] <;> decide
  have := key (i % 12) (Nat.mod_lt _ (by norm_num)) (j % 12) (Nat.mod_lt _ (by norm_num))
    ((hm i).trans (hW.trans (hm j).symm))
  omega

end QpLink.QpData

end QpKernelProofs
