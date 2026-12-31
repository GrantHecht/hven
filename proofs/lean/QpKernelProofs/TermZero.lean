import QpKernelProofs.TermRep

/-!
# The active-set machine with departures of zero length

Exact arithmetic, abstract states. `TermNd` and `TermRep` ask that a departure strictly lowers `q`
(T3). At a degenerate point the step after a DELETE or a THAW can have length zero. This file adds
such departures to the machine and says when its runs are still finite.

* `TermModel.StepZ`: the machine with departures of zero length; `stepZ_measure_lt`,
  `no_infinite_runZ`: no infinite run if `Need` holds at every state of the run. For a quadratic
  program `Need` follows from the independence of all rows at a side together with the frozen rows
  (`TermQp`).
* `reaches_terminalZ`: some finite run ends at a terminal state, if the states with a condition `P`
  satisfy the invariant and `Need`, and each of them that is not terminal has a step to another one.
* Without `Need`: a THAW of length zero lowers the measure of `TermNd` (`stepZ_mu_lt`), so T3 is
  not needed for THAW; an infinite run has a DELETE of length zero after every index
  (`infinite_runZ_deletes`) and comes to rest at one point with one set of temporaries
  (`infinite_runZ_stalls`).
* `TermRep.StepZ`: the same across basis repairs. `no_infinite_run_repZ` under `Need`;
  `infinite_run_repZ_epoch`: from some index on an infinite run stays in one epoch.

`Need` cannot be dropped: `TermQpModels` has a run that cycles for ever on a strictly convex
quadratic program (`wheel_cycles`).

Not modelled: tolerances, minimum steps, sides that change during an epoch, a ratio test that
ignores small rates, a step that is cut short with no blocker, the skip of a blocker, resets,
release moves, rounding.
-/

namespace QpKernelProofs

namespace TermModel

variable {ι V : Type*} [DecidableEq ι] (M : TermModel ι V)

/-- The machine with departures of zero length. `base`: a step of `TermModel.Step` that keeps the
point or lowers `q`. `thawZero`, `deleteZero`: the label leaves, the point stays, and the blocker of
the zero-length move is held. -/
inductive StepZ : MState ι V → MState ι V → Prop
  | base {σ σ' : MState ι V} : M.Step σ σ' → (σ'.x = σ.x ∨ M.q σ'.x < M.q σ.x) → StepZ σ σ'
  | thawZero {σ : MState ι V} {j a : ι} {car' : Bool} :
      σ.blk = none → σ.car = false → M.done σ → (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) →
      j ∈ σ.T → M.thawOk σ j → a ∉ σ.W ∪ σ.T.erase j → (σ.W ∪ σ.T.erase j).card + 1 ≤ M.n →
      StepZ σ ⟨σ.W, σ.T.erase j, σ.x, car', some a⟩
  | deleteZero {σ : MState ι V} {j a : ι} {car' : Bool} :
      σ.blk = none → σ.car = false → M.done σ → (∀ i ∈ σ.T, ¬ M.thawAppOk σ i) →
      (∀ i ∈ σ.T, ¬ M.thawOk σ i) → j ∈ σ.W → M.delOk σ j → a ≠ j →
      a ∉ σ.W.erase j ∪ σ.T → (σ.W.erase j ∪ σ.T).card + 1 ≤ M.n →
      StepZ σ ⟨σ.W.erase j, σ.T, σ.x, car', some a⟩

/-- What replaces T3. `need T x` is a set of labels that depends on the temporaries and
the point only (for a quadratic program with independent active rows: the labels whose multiplier at
`x` is not zero). At a stationary state in P all of them are working or frozen; a label that may be
deleted is one of them; and there is room for them next to the working labels and the held
blocker. -/
structure Need (need : Finset ι → V → Finset ι) (σ : MState ι V) : Prop where
  sub : σ.car = false → σ.blk = none → M.done σ → need σ.T σ.x ⊆ σ.W ∪ σ.T
  del : σ.car = false → σ.blk = none → M.done σ → ∀ j ∈ σ.W, M.delOk σ j → j ∈ need σ.T σ.x
  room : (σ.W ∪ σ.T ∪ need σ.T σ.x).card ≤ M.n
  roomB : ∀ a, σ.blk = some a → (insert a (σ.W ∪ σ.T ∪ need σ.T σ.x)).card ≤ M.n

variable {M}

theorem stepZ_inv {σ σ' : MState ι V} (h : M.StepZ σ σ') (hI : M.Inv σ) : M.Inv σ' := by
  cases h with
  | base h _ => exact step_inv h hI
  | thawZero _ _ _ _ _ _ ha hc =>
    exact ⟨(Finset.card_le_card (union_erase_right_sub _ _ _)).trans hI.1,
      fun a' h' => by cases h'; exact ⟨ha, hc⟩⟩
  | deleteZero _ _ _ _ _ _ _ _ ha hc =>
    exact ⟨(Finset.card_le_card (union_erase_left_sub _ _ _)).trans hI.1,
      fun a' h' => by cases h'; exact ⟨ha, hc⟩⟩

open Classical in
/-- Is the value of `q` outside the list of stationary values? -/
noncomputable def offN (M : TermModel ι V) (σ : MState ι V) : ℕ := if M.q σ.x ∈ M.Sig then 0 else 1

/-- Weight of a held blocker: 1 if it is needed at the point, 3 if not. -/
def wB (need : Finset ι → V → Finset ι) (σ : MState ι V) : ℕ :=
  match σ.blk with
  | none => 0
  | some a => if a ∈ need σ.T σ.x then 1 else 3

open Classical in
/-- Room left, minus the held blocker, minus the needed labels that are not working. -/
noncomputable def roomN (M : TermModel ι V) (need : Finset ι → V → Finset ι) (σ : MState ι V) : ℕ :=
  if M.q σ.x ∈ M.Sig then
    4 * (M.n - (σ.W ∪ σ.T).card) - wB need σ - 2 * (need σ.T σ.x \ (σ.W ∪ σ.T)).card
  else 4 * (M.n - (σ.W ∪ σ.T).card) - 3 * bN σ

/-- The measure of the machine with zero-length departures. -/
noncomputable def muZ (M : TermModel ι V) (need : Finset ι → V → Finset ι) (σ : MState ι V) :
    ℕ × ℕ × ℕ × ℕ × ℕ × ℕ :=
  (M.vN σ, σ.T.card, M.offN σ, M.roomN need σ, cN σ, M.sN σ)

theorem lexZ_iff (a b : ℕ × ℕ × ℕ × ℕ × ℕ × ℕ) :
    TermRep.LexRep a b ↔ a.1 < b.1 ∨ a.1 = b.1 ∧ (a.2.1 < b.2.1 ∨ a.2.1 = b.2.1 ∧
      (a.2.2.1 < b.2.2.1 ∨ a.2.2.1 = b.2.2.1 ∧ (a.2.2.2.1 < b.2.2.2.1 ∨
        a.2.2.2.1 = b.2.2.2.1 ∧ (a.2.2.2.2.1 < b.2.2.2.2.1 ∨ a.2.2.2.2.1 = b.2.2.2.2.1 ∧
          a.2.2.2.2.2 < b.2.2.2.2.2)))) := by
  simp only [TermRep.LexRep, Lex5, Prod.lex_def]

theorem card_room {need : Finset ι → V → Finset ι} {σ : MState ι V} (h : M.Need need σ) :
    (σ.W ∪ σ.T).card + (need σ.T σ.x \ (σ.W ∪ σ.T)).card ≤ M.n := by
  have h1 := h.room
  rwa [← Finset.union_sdiff_self_eq_union, Finset.card_union_of_disjoint
    Finset.disjoint_sdiff] at h1

theorem card_roomB {need : Finset ι → V → Finset ι} {σ : MState ι V} (h : M.Need need σ) {a : ι}
    (hb : σ.blk = some a) (ha : a ∉ σ.W ∪ σ.T) (hn : a ∉ need σ.T σ.x) :
    (σ.W ∪ σ.T).card + (need σ.T σ.x \ (σ.W ∪ σ.T)).card + 1 ≤ M.n := by
  have h1 := h.roomB a hb
  rw [Finset.card_insert_of_notMem (by simp only [Finset.mem_union] at ha ⊢; tauto),
    ← Finset.union_sdiff_self_eq_union, Finset.card_union_of_disjoint
    Finset.disjoint_sdiff] at h1
  exact h1

/-- **Every step of the machine with zero-length departures lowers the measure.** -/
theorem stepZ_measure_lt {need : Finset ι → V → Finset ι} {σ σ' : MState ι V} (h : M.StepZ σ σ')
    (hI : M.Inv σ) (hN : M.Need need σ) (hN' : M.Need need σ') :
    TermRep.LexRep (M.muZ need σ') (M.muZ need σ) := by
  have hI' := stepZ_inv h hI
  obtain ⟨hn, hb⟩ := hI
  have hr := card_room hN
  have hr' := card_room hN'
  rw [lexZ_iff]
  simp only [muZ]
  cases h with
  | base h hx =>
    -- a move that changes the value from a listed one lowers `v`
    have hv := vN_le (M := M) (step_q_le h)
    by_cases hsig : M.q σ.x ∈ M.Sig
    · rcases hx with hx | hx
      swap
      · exact Or.inl (vN_lt hsig hx)
      -- the point stays
      have hv' : M.vN σ' = M.vN σ := by simp only [vN, hx]
      have ho : M.offN σ' = M.offN σ := by simp only [offN, hx]
      have hsig' : M.q σ'.x ∈ M.Sig := by rwa [hx]
      cases h with
      | @moveBlk a x' h0 hs hq ha hc =>
        obtain rfl : x' = σ.x := hx
        refine Or.inr ⟨hv', Or.inr ⟨rfl, Or.inr ⟨ho, Or.inl ?_⟩⟩⟩
        simp only [roomN, hsig, ↓reduceIte, wB, h0]
        by_cases han : a ∈ need σ.T σ.x
        · have : 0 < (need σ.T σ.x \ (σ.W ∪ σ.T)).card :=
            Finset.card_pos.mpr ⟨a, Finset.mem_sdiff.mpr ⟨han, ha⟩⟩
          simp only [han, ↓reduceIte]
          omega
        · have := card_roomB hN' (a := a) rfl ha han
          simp only [han, ↓reduceIte] at this ⊢
          omega
      | @moveMin x' h0 hs hq hd =>
        obtain rfl : x' = σ.x := hx
        exact absurd hd hs
      | @add a car' h0 hc =>
        obtain ⟨ha, hk⟩ := hb a h0
        refine Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inl ?_⟩⟩⟩
        have hcard : (insert a σ.W ∪ σ.T).card = (σ.W ∪ σ.T).card + 1 := by
          rw [Finset.insert_union, Finset.card_insert_of_notMem ha]
        simp only [roomN, hsig, ↓reduceIte, wB, h0, hcard]
        by_cases han : a ∈ need σ.T σ.x
        · have e : (need σ.T σ.x \ (insert a σ.W ∪ σ.T)).card + 1 =
              (need σ.T σ.x \ (σ.W ∪ σ.T)).card := by
            rw [Finset.insert_union, Finset.sdiff_insert]
            exact Finset.card_erase_add_one (Finset.mem_sdiff.mpr ⟨han, ha⟩)
          simp only [han, ↓reduceIte]
          omega
        · have e : need σ.T σ.x \ (insert a σ.W ∪ σ.T) = need σ.T σ.x \ (σ.W ∪ σ.T) := by
            rw [Finset.insert_union, Finset.sdiff_insert_of_notMem han]
          have := card_roomB hN h0 ha han
          simp only [han, ↓reduceIte, e]
          omega
      | @thawAppend j h0 hc hd hj _ =>
        exact Or.inr ⟨rfl, Or.inl (Finset.card_erase_lt_of_mem hj)⟩
      | append h0 hc hd =>
        refine Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inr ⟨?_, Or.inl ?_⟩⟩⟩⟩
        · simp only [roomN, wB, hsig, ↓reduceIte]
        · simp [cN, hc]
      | thawMove h0 hc hd _ _ _ hq _ =>
        exact Or.inl (vN_lt (M.factC σ hc h0 hd) hq)
      | deleteMove h0 hc hd _ _ _ _ hq _ =>
        exact Or.inl (vN_lt (M.factC σ hc h0 hd) hq)
    · rcases hv.lt_or_eq with hv | hv
      · exact Or.inl hv
      refine Or.inr ⟨hv, ?_⟩
      have ho : M.offN σ = 1 := by simp [offN, hsig]
      have hT : σ'.T.card ≤ σ.T.card := Finset.card_le_card (step_T_sub h)
      rcases hT.lt_or_eq with hT | hT
      · exact Or.inl hT
      refine Or.inr ⟨hT, ?_⟩
      by_cases hsig' : M.q σ'.x ∈ M.Sig
      · exact Or.inl (by simp [offN, hsig, hsig'])
      have ho' : M.offN σ' = 1 := by simp [offN, hsig']
      refine Or.inr ⟨ho'.trans ho.symm, ?_⟩
      cases h with
      | @moveBlk a x' h0 hs hq ha hc =>
        refine Or.inl ?_
        simp only [roomN, bN, h0, reduceCtorEq, ↓reduceIte] at hsig hsig' ⊢
        simp only [hsig, hsig', ↓reduceIte]
        omega
      | @moveMin x' h0 hs hq hd =>
        refine Or.inr ⟨?_, Or.inr ⟨rfl, ?_⟩⟩
        · simp only [roomN, bN, h0, ↓reduceIte] at hsig hsig' ⊢
          simp only [hsig, hsig', ↓reduceIte]
        · simp [sN, hd, hs]
      | @add a car' h0 hc =>
        obtain ⟨ha, hk⟩ := hb a h0
        refine Or.inl ?_
        have hcard : (insert a σ.W ∪ σ.T).card = (σ.W ∪ σ.T).card + 1 := by
          rw [Finset.insert_union, Finset.card_insert_of_notMem ha]
        simp only [roomN, bN, h0, reduceCtorEq, ↓reduceIte, hcard, hsig]
        omega
      | @thawAppend j h0 hc hd hj _ => exact absurd (M.factC σ hc h0 hd) hsig
      | append h0 hc hd =>
        refine Or.inr ⟨?_, Or.inl ?_⟩
        · simp [roomN, bN, hsig]
        · simp [cN, hc]
      | thawMove h0 hc hd _ _ _ hq _ => exact absurd (M.factC σ hc h0 hd) hsig
      | deleteMove h0 hc hd _ _ _ _ hq _ => exact absurd (M.factC σ hc h0 hd) hsig
  | thawZero h0 hc hd _ hj _ _ _ =>
    exact Or.inr ⟨rfl, Or.inl (Finset.card_erase_lt_of_mem hj)⟩
  | @deleteZero j a car' h0 hc hd _ _ hj hok haj ha hk =>
    have hsig := M.factC σ hc h0 hd
    have hsub := hN.sub hc h0 hd
    have hjn := hN.del hc h0 hd j hj hok
    have haWT : a ∉ σ.W ∪ σ.T := by
      simp only [Finset.mem_union, Finset.mem_erase, not_or, not_and] at ha ⊢
      exact ⟨ha.1 haj, ha.2⟩
    have han : a ∉ need σ.T σ.x := fun h => haWT (hsub h)
    have e0 : (need σ.T σ.x \ (σ.W ∪ σ.T)).card = 0 := by
      rw [Finset.sdiff_eq_empty_iff_subset.mpr hsub, Finset.card_empty]
    refine Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inr ⟨rfl, Or.inl ?_⟩⟩⟩
    have hB := card_roomB hN' (a := a) rfl ha han
    simp only [roomN, hsig, ↓reduceIte, wB, h0, han, e0] at hB ⊢
    by_cases hjT : j ∈ σ.T
    · have e1 : σ.W.erase j ∪ σ.T = σ.W ∪ σ.T := by
        ext i; simp only [Finset.mem_union, Finset.mem_erase]
        by_cases hij : i = j
        · subst hij; simp [hjT]
        · simp [hij]
      rw [e1] at hB ⊢
      omega
    · have e1 : σ.W.erase j ∪ σ.T = (σ.W ∪ σ.T).erase j := by
        rw [Finset.erase_union_distrib, Finset.erase_eq_of_notMem hjT]
      have e2 : ((σ.W ∪ σ.T).erase j).card + 1 = (σ.W ∪ σ.T).card :=
        Finset.card_erase_add_one (Finset.mem_union_left _ hj)
      have e3 : 1 ≤ (need σ.T σ.x \ (σ.W.erase j ∪ σ.T)).card :=
        Finset.card_pos.mpr ⟨j, Finset.mem_sdiff.mpr ⟨hjn, by simp [hjT]⟩⟩
      rw [e1] at hB e3 ⊢
      omega

/-- **No infinite run, zero-length departures included.** -/
theorem no_infinite_runZ {need : Finset ι → V → Finset ι} (f : ℕ → MState ι V) (h0 : M.Inv (f 0))
    (hN : ∀ k, M.Need need (f k)) (hf : ∀ k, M.StepZ (f k) (f (k + 1))) : False := by
  have hinv : ∀ k, M.Inv (f k) := fun k => by
    induction k with
    | zero => exact h0
    | succ k ih => exact stepZ_inv (hf k) ih
  obtain ⟨k, hk⟩ := (InvImage.wf (M.muZ need) TermRep.lexRep_wf).not_rel_apply_succ f
  exact hk (stepZ_measure_lt (hf k) (hinv k) (hN k) (hN (k + 1)))

/-- **A run reaches a terminal state** if, on the states with `P`, `Need` holds and every state that
is not terminal has a step that keeps `P`. -/
theorem reaches_terminalZ {need : Finset ι → V → Finset ι} {P : MState ι V → Prop}
    (hPN : ∀ σ, P σ → M.Inv σ ∧ M.Need need σ)
    (hstep : ∀ σ, P σ → ¬ M.Terminal σ → ∃ σ', M.StepZ σ σ' ∧ P σ') (σ₀ : MState ι V)
    (h₀ : P σ₀) : ∃ σ, Relation.ReflTransGen M.StepZ σ₀ σ ∧ M.Terminal σ ∧ P σ := by
  induction σ₀ using (InvImage.wf (M.muZ need) TermRep.lexRep_wf).induction with
  | _ σ ih =>
    by_cases ht : M.Terminal σ
    · exact ⟨σ, Relation.ReflTransGen.refl, ht, h₀⟩
    · obtain ⟨σ', hs, hP'⟩ := hstep σ h₀ ht
      obtain ⟨τ, hr, hτ⟩ := ih σ' (stepZ_measure_lt hs (hPN σ h₀).1 (hPN σ h₀).2 (hPN σ' hP').2) hP'
      exact ⟨τ, Relation.ReflTransGen.head hs hr, hτ⟩

/-! ### Without `Need` -/

/-- **Only a DELETE of length zero can fail to lower the measure of `Step`.** No condition on the
active rows. In particular a THAW of length zero lowers it. -/
theorem stepZ_mu_lt {σ σ' : MState ι V} (h : M.StepZ σ σ') (hI : M.Inv σ) :
    Lex5 (M.mu σ') (M.mu σ) ∨
      (σ.car = false ∧ σ.blk = none ∧ M.done σ ∧ σ'.x = σ.x ∧ σ'.T = σ.T ∧
        ∃ j ∈ σ.W, M.delOk σ j ∧ σ'.W = σ.W.erase j) := by
  cases h with
  | base h _ => exact Or.inl (step_measure_lt h hI)
  | thawZero _ _ _ _ hj _ _ _ =>
    refine Or.inl ((lex5_iff _ _).mpr (Or.inr ⟨rfl, Or.inl (Finset.card_erase_lt_of_mem hj)⟩))
  | @deleteZero j a car' h0 hc hd _ _ hj hok _ _ _ =>
    exact Or.inr ⟨hc, h0, hd, rfl, rfl, j, hj, hok, rfl⟩

theorem stepZ_q {σ σ' : MState ι V} (h : M.StepZ σ σ') :
    (σ'.x = σ.x ∨ M.q σ'.x < M.q σ.x) ∧ σ'.T ⊆ σ.T := by
  cases h with
  | base h hx => exact ⟨hx, step_T_sub h⟩
  | thawZero => exact ⟨Or.inl rfl, Finset.erase_subset _ _⟩
  | deleteZero => exact ⟨Or.inl rfl, subset_rfl⟩

theorem runZ_inv {f : ℕ → MState ι V} (h0 : M.Inv (f 0))
    (hf : ∀ k, M.StepZ (f k) (f (k + 1))) (k : ℕ) : M.Inv (f k) := by
  induction k with
  | zero => exact h0
  | succ k ih => exact stepZ_inv (hf k) ih

/-- **T3 is not needed for THAW, and an infinite run deletes for ever.** No condition on the active
rows: an infinite run has a DELETE of length zero after every index. -/
theorem infinite_runZ_deletes (f : ℕ → MState ι V) (h0 : M.Inv (f 0))
    (hf : ∀ k, M.StepZ (f k) (f (k + 1))) (N : ℕ) :
    ∃ k ≥ N, M.done (f k) ∧ (f (k + 1)).x = (f k).x ∧
      ∃ j ∈ (f k).W, M.delOk (f k) j ∧ (f (k + 1)).W = (f k).W.erase j ∧
        M.q (f k).x ∈ M.Sig := by
  have hinv := runZ_inv h0 hf
  by_contra hno
  push Not at hno
  obtain ⟨k, hk⟩ := (InvImage.wf M.mu lex5_wf).not_rel_apply_succ fun k => f (N + k)
  rcases stepZ_mu_lt (hf (N + k)) (hinv _) with h | ⟨hc, hb, hd, hx, -, j, hj, hok, hW⟩
  · exact hk h
  · exact hno (N + k) (by omega) hd hx j hj hok hW (M.factC _ hc hb hd)

/-- A sequence of numbers that never grows is constant from some index on. -/
theorem eventually_const (u : ℕ → ℕ) (hu : ∀ k, u (k + 1) ≤ u k) : ∃ N, ∀ k ≥ N, u k = u N := by
  have hm : ∀ k i, u (k + i) ≤ u k := fun k i => by
    induction i with
    | zero => exact le_rfl
    | succ i ih => exact (hu (k + i)).trans ih
  obtain ⟨N, hN⟩ := (wellFounded_lt (α := ℕ)).has_min (Set.range u) ⟨_, 0, rfl⟩ |>.imp
    fun _ h => h
  obtain ⟨⟨N, rfl⟩, hmin⟩ := hN
  refine ⟨N, fun k hk => ?_⟩
  obtain ⟨i, rfl⟩ := Nat.exists_eq_add_of_le hk
  exact le_antisymm (hm N i) (not_lt.mp (hmin _ ⟨_, rfl⟩))

/-- **An infinite run comes to rest at one point.** From some index on neither the point nor the
set of temporaries changes. No condition on the active rows. -/
theorem infinite_runZ_stalls (f : ℕ → MState ι V) (h0 : M.Inv (f 0))
    (hf : ∀ k, M.StepZ (f k) (f (k + 1))) :
    ∃ N, ∀ k ≥ N, (f k).x = (f N).x ∧ (f k).T = (f N).T := by
  have hv : ∀ k, M.vN (f (k + 1)) ≤ M.vN (f k) := fun k => by
    rcases (stepZ_q (hf k)).1 with h | h
    · simp only [vN, h, le_refl]
    · exact vN_le h.le
  obtain ⟨N₁, h₁⟩ := eventually_const (fun k => M.vN (f k)) hv
  obtain ⟨N₂, h₂⟩ := eventually_const (fun k => (f k).T.card)
    fun k => Finset.card_le_card (stepZ_q (hf k)).2
  obtain ⟨N, hN, -, -, -, -, -, -, hS⟩ := infinite_runZ_deletes f h0 hf (max N₁ N₂)
  refine ⟨N, fun k hk => ?_⟩
  induction k, hk using Nat.le_induction with
  | base => exact ⟨rfl, rfl⟩
  | succ k hk ih =>
    have e1 := (h₁ (k + 1) (by omega)).trans (h₁ k (by omega)).symm
    have e2 := (h₂ (k + 1) (by omega)).trans (h₂ k (by omega)).symm
    obtain ⟨hx, hT⟩ := stepZ_q (hf k)
    refine ⟨?_, (Finset.eq_of_subset_of_card_le hT e2.ge).trans ih.2⟩
    rcases hx with hx | hx
    · exact hx.trans ih.1
    · exact absurd e1 (vN_lt (by rwa [ih.1]) hx).ne

end TermModel

/-! ### Across repairs -/

namespace TermRep

variable {ι V κ E : Type*} [DecidableEq ι] [DecidableEq κ] [Fintype κ]

/-- `TermRep.Step` with the steps of `TermModel.StepZ` inside an epoch. -/
inductive StepZ (M : E → TermModel ι V) : RState ι V κ E → RState ι V κ E → Prop
  | abs {s : RState ι V κ E} {a' : MState ι V} {B' : Finset κ} :
      (M s.ep).StepZ s.ab a' → EntryOk s.cnt s.bas B' → StepZ M s ⟨a', s.ep, B', s.cnt⟩
  | repair {s s' : RState ι V κ E} {J : Finset κ} : Repair M s s' J → StepZ M s s'

/-- **No infinite run across repairs, zero-length departures included.** The set `need` may depend
on the epoch. -/
theorem no_infinite_run_repZ {M : E → TermModel ι V} (need : E → Finset ι → V → Finset ι)
    (f : ℕ → RState ι V κ E) (h0 : Inv M (f 0))
    (hN : ∀ k, (M (f k).ep).Need (need (f k).ep) (f k).ab)
    (hf : ∀ k, StepZ M (f k) (f (k + 1))) : False := by
  have hstep : ∀ s s' : RState ι V κ E, StepZ M s s' → Inv M s → Inv M s' := by
    intro s s' h hI
    cases h with
    | abs hs hB =>
      refine ⟨TermModel.stepZ_inv hs hI.core, fun l hl => ?_, hI.cap⟩
      by_cases hb : l ∈ s.bas
      · exact hI.open_ l hb
      · exact hB l hl hb
    | repair hr => exact step_inv_rep (.repair hr) hI
  have hinv : ∀ k, Inv M (f k) := fun k => by
    induction k with
    | zero => exact h0
    | succ k ih => exact hstep _ _ (hf k) ih
  have hwf : WellFounded (Prod.Lex (· < ·) LexRep : ℕ × _ → ℕ × _ → Prop) :=
    WellFounded.prod_lex wellFounded_lt lexRep_wf
  obtain ⟨k, hk⟩ := (InvImage.wf (fun s : RState ι V κ E =>
    (rho s, (M s.ep).muZ (need s.ep) s.ab)) hwf).not_rel_apply_succ f
  refine hk ?_
  have hN0 := hN k
  have hN1 := hN (k + 1)
  have hI := hinv k
  have hI' := hinv (k + 1)
  have hs := hf k
  show Prod.Lex _ _ _ _
  generalize f k = s at hs hN0 hI
  generalize f (k + 1) = s' at hs hN1 hI'
  cases hs with
  | abs hs _ => exact Prod.Lex.right _ (TermModel.stepZ_measure_lt hs hI.core hN0 hN1)
  | repair hr =>
    refine Prod.Lex.left _ _ ?_
    have h1 := repair_total hr
    have h2 := total_le hI'.cap
    have h3 := hr.removed.card_pos
    simp only [rho]
    omega

omit [Fintype κ] in
theorem stepZ_inv_rep {M : E → TermModel ι V} {s s' : RState ι V κ E} (h : StepZ M s s')
    (hI : Inv M s) : Inv M s' := by
  cases h with
  | abs hs hB =>
    refine ⟨TermModel.stepZ_inv hs hI.core, fun l hl => ?_, hI.cap⟩
    by_cases hb : l ∈ s.bas
    · exact hI.open_ l hb
    · exact hB l hl hb
  | repair hr => exact step_inv_rep (.repair hr) hI

/-- **After finitely many repairs all steps lie in one epoch.** No condition on the active rows. -/
theorem infinite_run_repZ_epoch {M : E → TermModel ι V} (f : ℕ → RState ι V κ E)
    (h0 : Inv M (f 0)) (hf : ∀ k, StepZ M (f k) (f (k + 1))) :
    ∃ N, ∀ k ≥ N, (f k).ep = (f N).ep ∧ (M (f N).ep).StepZ (f k).ab (f (k + 1)).ab := by
  have hinv : ∀ k, Inv M (f k) := fun k => by
    induction k with
    | zero => exact h0
    | succ k ih => exact stepZ_inv_rep (hf k) ih
  have hrep : ∀ s s' : RState ι V κ E, StepZ M s s' → Inv M s' →
      rho s' < rho s ∨ (rho s' = rho s ∧ s'.ep = s.ep ∧ (M s.ep).StepZ s.ab s'.ab) := by
    intro s s' h hI'
    cases h with
    | abs hs _ => exact Or.inr ⟨rfl, rfl, hs⟩
    | repair hr =>
      have h1 := repair_total hr
      have h2 := total_le hI'.cap
      have h3 := hr.removed.card_pos
      left
      simp only [rho]
      omega
  have hstep := fun k => hrep _ _ (hf k) (hinv (k + 1))
  obtain ⟨N, hN⟩ := TermModel.eventually_const (fun k => rho (f k)) fun k =>
    (hstep k).elim le_of_lt fun h => h.1.le
  have hk : ∀ k ≥ N, (f (k + 1)).ep = (f k).ep ∧ (M (f k).ep).StepZ (f k).ab (f (k + 1)).ab := by
    intro k hk
    have h1 : rho (f k) = rho (f N) := hN k hk
    have h2 : rho (f (k + 1)) = rho (f N) := hN (k + 1) (by omega)
    exact ((hstep k).resolve_left (by omega)).2
  refine ⟨N, fun k hkN => ?_⟩
  have he : (f k).ep = (f N).ep := by
    induction k, hkN using Nat.le_induction with
    | base => rfl
    | succ k hkN ih => exact (hk k hkN).1.trans ih
  exact ⟨he, he ▸ (hk k hkN).2⟩

end TermRep

end QpKernelProofs
