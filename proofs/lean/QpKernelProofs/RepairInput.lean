import QpKernelProofs.PhaseOneArith

/-!
# Basis repair: why a round removes structural columns only

A factorization is given an ordered selection of basic columns. The library marks as a *library slack* a
column with a single entry `±1` whose row has no library slack yet, scanning in selection order. Its
answer (flagged columns, or the column of the smallest diagonal) never names a library slack, and every
library slack is pivoted on its own row. Repair replaces each named column by the slack of its pivot row.

* `slack_isLib`: when every kernel slack precedes every structural column in the selection
  (`SlacksFirst`), every kernel slack is a library slack.
* `round_spec`: hence a round removes structural columns only, the inserted slacks are new and distinct,
  and the structural set loses exactly the named labels.
* `rounds_le`: with a nonempty answer in every round there are at most as many rounds as structural columns
  at the start. An answer is a datum of its round, so it may depend on the threshold, on the slack set, on
  the whole history and on which factorization object gave it.
* `slacks_first_needed`: without the ordering a kernel slack can be named and the round removes nothing.
* `remove_ne_fails`: an answer need not be nonempty when a structural column is basic: if all columns are
  library slacks there is nothing to name. Nonemptiness is a fact about rejected bases only.

The two library facts (fields `not_lib` and `row_lib` of `Answer`) and the injectivity of the pivot rows are
hypotheses about the library. Numerical values are not modelled. Two facts that `RepairRule` assumes
are NOT derived here: that a rejected basis has a nonempty answer, and that the all-slack basis is
accepted.
-/

namespace QpKernelProofs

namespace RepairInput

/-- A basic column: a structural variable or the slack of a row. -/
inductive Lab (n : Type*) (m : ℕ)
  | str (k : n)
  | slk (i : Fin m)

variable {n : Type*} {m : ℕ}

/-- The row of a column with a single entry `±1`. `u k` is that row for a structural `k`, after the
factorization's drop tolerance, and `none` for any other structural column. -/
def unitRow (u : n → Option (Fin m)) : Lab n m → Option (Fin m)
  | .str k => u k
  | .slk i => some i

/-- Column `j` of the selection is marked as a library slack. -/
def IsLib (u : n → Option (Fin m)) (sel : Fin m → Lab n m) (j : Fin m) : Prop :=
  ∃ r, unitRow u (sel j) = some r ∧ ∀ j' < j, unitRow u (sel j') ≠ some r

/-- Every kernel slack precedes every structural column: a property of the INPUT of a factorization, not
of the basis order between factorizations. -/
def SlacksFirst (sel : Fin m → Lab n m) : Prop :=
  ∀ j j' i k, sel j = .slk i → sel j' = .str k → j < j'

/-- What a factorization of the selection returns: the named columns and the pivot row of each column. -/
structure Answer (u : n → Option (Fin m)) (sel : Fin m → Lab n m) where
  named : Finset (Fin m)
  row : Fin m → Fin m
  not_lib : ∀ j ∈ named, ¬ IsLib u sel j
  row_inj : Function.Injective row
  row_lib : ∀ j r, IsLib u sel j → unitRow u (sel j) = some r → row j = r

/-- The basis after the round, before it is reordered. -/
def Answer.next {u : n → Option (Fin m)} {sel : Fin m → Lab n m} (A : Answer u sel) :
    Fin m → Lab n m := fun j => if j ∈ A.named then .slk (A.row j) else sel j

open Classical in
/-- The structural columns of a selection. -/
noncomputable def strSet [Fintype n] (sel : Fin m → Lab n m) : Finset n :=
  Finset.univ.filter fun k => ∃ j, sel j = .str k

open Classical in
/-- The structural labels that an answer names. -/
noncomputable def Answer.removed [Fintype n] {u : n → Option (Fin m)} {sel : Fin m → Lab n m}
    (A : Answer u sel) : Finset n :=
  Finset.univ.filter fun k => ∃ j ∈ A.named, sel j = .str k

theorem mem_strSet [Fintype n] {sel : Fin m → Lab n m} {k : n} :
    k ∈ strSet sel ↔ ∃ j, sel j = .str k := by simp [strSet]

variable {u : n → Option (Fin m)} {sel : Fin m → Lab n m}

/-- **Every kernel slack is a library slack**, for a slacks-first selection of distinct columns. -/
theorem slack_isLib (hinj : Function.Injective sel) (hfirst : SlacksFirst sel) {j i : Fin m}
    (hj : sel j = .slk i) : IsLib u sel j := by
  refine ⟨i, by rw [hj]; rfl, fun j' hlt h => ?_⟩
  cases hs : sel j' with
  | str k => exact absurd (hfirst j j' i k hj hs) (by omega)
  | slk i' =>
    rw [hs] at h
    have : i' = i := Option.some.inj h
    subst this
    exact absurd (hinj (hs.trans hj.symm)) (by omega)

/-- **One round**, for a slacks-first selection of distinct columns: every named column is structural, the
new basis again has distinct columns, and the structural set loses exactly the named labels, at least one
if any column is named. -/
theorem round_spec [Fintype n] [DecidableEq n] (hinj : Function.Injective sel)
    (hfirst : SlacksFirst sel) (A : Answer u sel) :
    (∀ j ∈ A.named, ∃ k, sel j = .str k) ∧ Function.Injective A.next ∧
      A.removed ⊆ strSet sel ∧ strSet A.next = strSet sel \ A.removed ∧
      (A.named.Nonempty → A.removed.Nonempty) := by
  have hstr : ∀ j ∈ A.named, ∃ k, sel j = .str k := by
    intro j hj
    cases hs : sel j with
    | str k => exact ⟨k, rfl⟩
    | slk i => exact absurd (slack_isLib hinj hfirst hs) (A.not_lib j hj)
  -- an inserted slack differs from every slack that stays
  have hnew : ∀ j j', j ∉ A.named → j' ∈ A.named → sel j ≠ .slk (A.row j') := by
    intro j j' hj hj' h
    have h1 := A.row_lib j _ (slack_isLib hinj hfirst h) (by rw [h]; rfl)
    exact hj (A.row_inj h1 ▸ hj')
  refine ⟨hstr, ?_, ?_, ?_, ?_⟩
  · intro j j' h
    unfold Answer.next at h
    split_ifs at h with h1 h2 h2
    · exact A.row_inj (Lab.slk.inj h)
    · exact absurd h.symm (hnew j' j h2 h1)
    · exact absurd h (hnew j j' h1 h2)
    · exact hinj h
  · intro k hk
    simp only [Answer.removed, strSet, Finset.mem_filter, Finset.mem_univ, true_and] at hk ⊢
    obtain ⟨j, _, hj⟩ := hk
    exact ⟨j, hj⟩
  · ext k
    simp only [Answer.removed, strSet, Finset.mem_sdiff, Finset.mem_filter, Finset.mem_univ, true_and]
    constructor
    · rintro ⟨j, hj⟩
      unfold Answer.next at hj
      split_ifs at hj with h1
      refine ⟨⟨j, hj⟩, ?_⟩
      rintro ⟨j', hj', h⟩
      exact h1 (hinj (hj.trans h.symm) ▸ hj')
    · rintro ⟨⟨j, hj⟩, hno⟩
      refine ⟨j, ?_⟩
      unfold Answer.next
      rw [ite_eq_right fun h => hno ⟨j, h, hj⟩]
      exact hj
  · rintro ⟨j, hj⟩
    obtain ⟨k, hk⟩ := hstr j hj
    refine ⟨k, ?_⟩
    simp only [Answer.removed, Finset.mem_filter, Finset.mem_univ, true_and]
    exact ⟨j, hj, hk⟩

/-- One round and the reordering before the next factorization. -/
def Round (u : n → Option (Fin m)) (sel sel' : Fin m → Lab n m) : Prop :=
  ∃ (A : Answer u sel) (e : Equiv.Perm (Fin m)), A.named.Nonempty ∧ sel' = A.next ∘ e ∧ SlacksFirst sel'

/-- **At most as many rounds as structural columns**, whatever the answers depend on. The ordering is
assumed for the first selection only: every round re-establishes it. -/
theorem rounds_le [Fintype n] [DecidableEq n] (s : ℕ → Fin m → Lab n m) (T : ℕ)
    (hinj : Function.Injective (s 0)) (hfirst : SlacksFirst (s 0))
    (hround : ∀ t < T, Round u (s t) (s (t + 1))) :
    (∀ t < T, (strSet (s (t + 1))).card < (strSet (s t)).card) ∧ T ≤ (strSet (s 0)).card := by
  have hgood : ∀ t ≤ T, Function.Injective (s t) ∧ SlacksFirst (s t) := by
    intro t
    induction t with
    | zero => exact fun _ => ⟨hinj, hfirst⟩
    | succ t ih =>
      intro ht
      obtain ⟨h1, h2⟩ := ih (by omega)
      obtain ⟨A, e, _, he, h3⟩ := hround t (by omega)
      exact ⟨he ▸ (round_spec h1 h2 A).2.1.comp e.injective, h3⟩
  have hstep : ∀ t < T, ∃ J, J ⊆ strSet (s t) ∧ J.Nonempty ∧ strSet (s (t + 1)) = strSet (s t) \ J := by
    intro t ht
    obtain ⟨h1, h2⟩ := hgood t ht.le
    obtain ⟨A, e, hne, he, _⟩ := hround t ht
    obtain ⟨_, _, h3, h4, h5⟩ := round_spec h1 h2 A
    refine ⟨A.removed, h3, h5 hne, ?_⟩
    rw [← h4, he]
    ext k
    simp only [strSet, Finset.mem_filter, Finset.mem_univ, true_and, Function.comp]
    exact ⟨fun ⟨j, hj⟩ => ⟨e j, hj⟩, fun ⟨j, hj⟩ => ⟨e.symm j, by rwa [e.apply_symm_apply]⟩⟩
  choose! J hJ using hstep
  exact repair_potential (fun t => strSet (s t)) J T hJ

/-! ### The two failures, in dimension two and one -/

/-- One structural column, equal to the unit vector of row `0`. -/
def u₀ : Fin 1 → Option (Fin 2) := fun _ => some 0

/-- The structural column before the slack of the same row. -/
def bad : Fin 2 → Lab (Fin 1) 2 := ![.str 0, .slk 0]

/-- **The ordering is needed** (RULE-LEVEL counterexample; that the library gives this answer is not
claimed): for the selection `[x₀, slack₀]`, `x₀ = e₀`, an answer that satisfies every
library fact names the kernel slack, and the round leaves the structural set as it was. -/
theorem slacks_first_needed : Function.Injective bad ∧ ∃ A : Answer u₀ bad,
    A.named = {1} ∧ strSet A.next = strSet bad ∧ (strSet bad).Nonempty := by
  have hlib : ¬ IsLib u₀ bad 1 := by
    rintro ⟨r, h1, h2⟩
    exact h2 0 (by decide) h1
  have hinj : Function.Injective bad := by
    intro i j h
    fin_cases i <;> fin_cases j <;> simp [bad] at h ⊢
  refine ⟨hinj, ⟨{1}, id, ?_, Function.injective_id, ?_⟩, rfl, ?_, ⟨0, ?_⟩⟩
  · intro j hj
    rw [Finset.mem_singleton.mp hj]; exact hlib
  · intro j r hj hr
    fin_cases j
    · exact Option.some.inj hr
    · exact absurd hj hlib
  · ext k
    have hk : k = 0 := Subsingleton.elim _ _
    rw [mem_strSet, mem_strSet, hk]
    exact ⟨fun _ => ⟨0, rfl⟩, fun _ => ⟨0, rfl⟩⟩
  · rw [mem_strSet]
    exact ⟨0, rfl⟩

/-- The other order: the same columns, slack first. The only column an answer can name is `x₀`, and a round
that names it exists, so the hypotheses of `rounds_le` can be met with `T = 1`.
A degenerate instance: one structural column, equal to a unit vector. Not exercised: a second round
and a structural column that stays. -/
theorem slacks_first_works :
    SlacksFirst (![.slk 0, .str 0] : Fin 2 → Lab (Fin 1) 2) ∧
      ∃ s', Round u₀ (![.slk 0, .str 0] : Fin 2 → Lab (Fin 1) 2) s' := by
  set sel : Fin 2 → Lab (Fin 1) 2 := ![.slk 0, .str 0] with hsel
  have hlib : ¬ IsLib u₀ sel 1 := by
    rintro ⟨r, h1, h2⟩
    exact h2 0 (by decide) h1
  have hs : SlacksFirst sel := by
    intro j j' i k h1 h2
    fin_cases j <;> fin_cases j' <;> simp [hsel] at h1 h2 ⊢
  let A : Answer u₀ sel := ⟨{1}, id, fun j hj => by rw [Finset.mem_singleton.mp hj]; exact hlib,
    Function.injective_id, fun j r hj hr => by
      fin_cases j
      · exact Option.some.inj hr
      · exact absurd hj hlib⟩
  refine ⟨hs, A.next, A, 1, ⟨1, Finset.mem_singleton_self 1⟩, rfl, ?_⟩
  intro j j' i k _ h2
  fin_cases j' <;> simp [A, Answer.next, hsel] at h2

/-- **An empty answer with a structural column in the basis** (RULE-LEVEL counterexample): for the
basis `[e₀]` in dimension one the column is a library slack, so no answer names anything. "The
removal set is nonempty whenever a structural column is basic" is therefore false; it can hold only
for bases that were not accepted. -/
theorem remove_ne_fails (A : Answer (fun _ : Fin 1 => some (0 : Fin 1)) fun _ : Fin 1 => .str 0) :
    A.named = ∅ ∧ A.removed = ∅ ∧
      (strSet fun _ : Fin 1 => (Lab.str (0 : Fin 1) : Lab (Fin 1) 1)).Nonempty := by
  have h : A.named = ∅ := by
    refine Finset.eq_empty_of_forall_notMem fun j hj => A.not_lib j hj ⟨0, rfl, fun j' hlt => ?_⟩
    exact absurd hlt (by omega)
  refine ⟨h, ?_, ⟨0, ?_⟩⟩
  · unfold Answer.removed; rw [h]; simp
  · simp [strSet]

end RepairInput

end QpKernelProofs
