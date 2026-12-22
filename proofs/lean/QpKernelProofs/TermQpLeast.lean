import QpKernelProofs.TermQpReach

/-!
# The least-label rule: finite runs without independent active rows

Exact arithmetic, the setting of `TermQp`. With free choices of the deleted label and of the blocker
a run can cycle at a degenerate point (`wheel_cycles`). This file shows that a least-label rule
prevents this.

* `QpData.Least`: the rule. One order of the labels; among the labels that may be deleted the least
  one leaves; among the labels that block the direction at the point the least one is held.
* `no_infinite_run_least`: no infinite run obeys the rule from some index on at the steps that keep
  the point. Steps that change the point are free. A rule that is switched on after some steps of
  length zero and off only by a step of positive length is therefore covered.
* `Good.progress_least`: the rule is never stuck, if the objective is bounded below.
  `qp_reaches_least`: some run that obeys it ends at a first-order point.
* `TermRep.no_infinite_run_rep_least`: the same across basis repairs, each epoch with its own data.

The argument: an infinite run comes to rest at one point. Take the largest label `r` that leaves and
enters for ever, the multipliers when `r` leaves and the direction that `r` blocks before it enters.
In the slope along this direction, written with these multipliers, the term of `r` is positive and
no other term is negative; but the slope is not positive.

The conditions are strict: a threshold of exactly zero for the multipliers, every label with a
nonzero rate takes part in the ratio test, no blocker is skipped, no step is cut short with no
blocker, and the sides stay fixed during an epoch. With sides that were widened at the start of
the epoch, first-order refers to the widened sides. Not modelled: resets, a mode with expanding
tolerances before the rule, release moves, rounding.

`QpData.LeastRank`, `no_infinite_run_rank`: the form from which `no_infinite_run_least` follows. The
order is a rank, and labels of a set `X` are never deleted. It is needed for an equality row whose
interval was widened: the method never deletes it, but `Least` would count it as a candidate. Only
finiteness is proved for such runs: the method can stop where the machine could still delete such a
row; that state is not terminal here, so `Good.kkt` does not apply to it.
-/

namespace QpKernelProofs

namespace QpLink

open Matrix

namespace QpData

section

variable {κ ι : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι] {D : QpData κ ι}
  {app : MState ι (κ → ℝ) → ι → Prop}

/-- The least-label rule on a step that keeps the point, with one order of the labels for both
parts. `del`: the deleted label is the least working label that may be deleted (a multiplier of the
wrong sign, with threshold zero). `blk`: there is a direction that keeps the values of the remaining
labels and along which the objective does not increase to first order, and the blocker is the least
of ALL labels that block it at the point, however small their rates are. The machine does not record
the direction of a step, so the rule asks only that there is one. -/
structure Least [LinearOrder ι] (D : QpData κ ι) (app : MState ι (κ → ℝ) → ι → Prop)
    (σ σ' : MState ι (κ → ℝ)) : Prop where
  del : ∀ j ∈ σ.W, j ∉ σ'.W → ∀ i ∈ σ.W, (D.model app).delOk σ i → j ≤ i
  blk : ∀ b, σ.blk = none → σ'.blk = some b → ∃ p : κ → ℝ, (∀ i ∈ σ'.W ∪ σ'.T, D.a i ⬝ᵥ p = 0) ∧
    qGrad D.H D.g σ.x ⬝ᵥ p ≤ 0 ∧ D.Blocks σ.x p b ∧ ∀ i, D.Blocks σ.x p i → b ≤ i

/-- The least-label rule with the order given by a rank `rk`, and with a set `X` of labels that the
rule never deletes, for example equality rows whose interval was widened at the start of the epoch.
Such labels still take part as blockers. -/
structure LeastRank (D : QpData κ ι) (app : MState ι (κ → ℝ) → ι → Prop) (rk : ι → ℕ) (X : Set ι)
    (σ σ' : MState ι (κ → ℝ)) : Prop where
  del : ∀ j ∈ σ.W, j ∉ σ'.W →
    j ∉ X ∧ ∀ i ∈ σ.W, i ∉ X → (D.model app).delOk σ i → rk j ≤ rk i
  blk : ∀ b, σ.blk = none → σ'.blk = some b → ∃ p : κ → ℝ, (∀ i ∈ σ'.W ∪ σ'.T, D.a i ⬝ᵥ p = 0) ∧
    qGrad D.H D.g σ.x ⬝ᵥ p ≤ 0 ∧ D.Blocks σ.x p b ∧ ∀ i, D.Blocks σ.x p i → rk b ≤ rk i

/-- **No infinite run under the least-label rule, the order given by a rank.** As
`no_infinite_run_least`, with three differences: the order is an injective rank, the labels of a set
`X` are never deleted at a step that keeps the point, and only the counting invariant at the start
is needed, not `Good`. -/
theorem no_infinite_run_rank {rk : ι → ℕ} (hrk : Function.Injective rk) (X : Set ι)
    (f : ℕ → MState ι (κ → ℝ)) (h0 : (D.model app).Inv (f 0))
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1)))
    (hr : ∃ N, ∀ k ≥ N, (f (k + 1)).x = (f k).x → D.LeastRank app rk X (f k) (f (k + 1))) :
    False := by
  classical
  obtain ⟨N₀, hr⟩ := hr
  obtain ⟨N₁, hN⟩ := TermModel.infinite_runZ_stalls f h0 hf
  set x := (f N₁).x
  set T := (f N₁).T
  -- how a label leaves and enters
  have hx : ∀ k ≥ N₁, (f (k + 1)).x = (f k).x := fun k hk =>
    (hN _ (by omega)).1.trans (hN k hk).1.symm
  have hout : ∀ k ≥ N₁, ∀ j ∈ (f k).W, j ∉ (f (k + 1)).W → (D.model app).delOk (f k) j := by
    intro k hk j hj hj'
    have hs := hf k
    have hxk := hx k hk
    generalize f k = s at hs hj hxk ⊢
    generalize f (k + 1) = s' at hs hj' hxk
    cases hs with
    | base h _ =>
      cases h with
      | add => exact absurd (Finset.mem_insert_of_mem hj) hj'
      | deleteMove _ _ _ _ _ _ _ hq _ =>
        exact absurd hq (by simp only at hxk; rw [hxk]; exact lt_irrefl _)
      | _ => exact absurd hj hj'
    | thawZero => exact absurd hj hj'
    | @deleteZero j₀ _ _ _ _ _ _ _ _ hok =>
      obtain rfl : j = j₀ := by
        by_contra hne
        exact hj' (Finset.mem_erase.mpr ⟨hne, hj⟩)
      exact hok
  have hin : ∀ k, ∀ j ∉ (f k).W, j ∈ (f (k + 1)).W → (f k).blk = some j := by
    intro k j hj hj'
    have hs := hf k
    generalize f k = s at hs hj ⊢
    generalize f (k + 1) = s' at hs hj'
    cases hs with
    | base h _ =>
      cases h with
      | @add a _ hb _ =>
        rcases Finset.mem_insert.mp hj' with rfl | h
        · exact hb
        · exact absurd h hj
      | deleteMove => exact absurd (Finset.mem_of_mem_erase hj') hj
      | _ => exact absurd hj' hj
    | thawZero => exact absurd hj' hj
    | deleteZero => exact absurd (Finset.mem_of_mem_erase hj') hj
  have hheld : ∀ k b, (f (k + 1)).blk = some b → (f k).blk = none := by
    intro k b hb
    have hs := hf k
    generalize f k = s at hs ⊢
    generalize f (k + 1) = s' at hs hb
    cases hs with
    | base h _ => cases h <;> first | assumption | cases hb
    | thawZero => assumption
    | deleteZero => assumption
  -- the labels that change for ever
  let F : Finset ι := Finset.univ.filter fun i =>
    (∀ N, ∃ k ≥ N, i ∈ (f k).W) ∧ ∀ N, ∃ k ≥ N, i ∉ (f k).W
  have hleave : ∀ i ∈ F, ∀ N, ∃ k ≥ N, i ∈ (f k).W ∧ i ∉ (f (k + 1)).W := by
    intro i hi N
    obtain ⟨-, h1, h2⟩ := Finset.mem_filter.mp hi
    obtain ⟨k, hk, hik⟩ := h1 N
    by_contra hno
    push Not at hno
    obtain ⟨l, hl, hil⟩ := h2 k
    refine hil ?_
    induction l, hl using Nat.le_induction with
    | base => exact hik
    | succ l hl ih =>
      by_cases h : i ∈ (f l).W
      · exact hno l (by omega) h
      · exact absurd (ih h) h
  have henter : ∀ i ∈ F, ∀ N, ∃ k ≥ N, i ∉ (f k).W ∧ i ∈ (f (k + 1)).W := by
    intro i hi N
    obtain ⟨-, h1, h2⟩ := Finset.mem_filter.mp hi
    obtain ⟨k, hk, hik⟩ := h2 N
    by_contra hno
    push Not at hno
    obtain ⟨l, hl, hil⟩ := h1 k
    revert hil
    induction l, hl using Nat.le_induction with
    | base => exact hik
    | succ l hl ih => exact hno l (by omega) ih
  -- from some index on the other labels are settled
  have hset : ∀ i, ∃ N, i ∉ F → (∀ k ≥ N, i ∈ (f k).W) ∨ ∀ k ≥ N, i ∉ (f k).W := by
    intro i
    by_cases hi : i ∈ F
    · exact ⟨0, fun h => absurd hi h⟩
    · have : ¬ ((∀ N, ∃ k ≥ N, i ∈ (f k).W) ∧ ∀ N, ∃ k ≥ N, i ∉ (f k).W) := fun h =>
        hi (Finset.mem_filter.mpr ⟨Finset.mem_univ _, h⟩)
      rcases not_and_or.mp this with h | h
      · push Not at h
        obtain ⟨N, h⟩ := h
        exact ⟨N, fun _ => Or.inr h⟩
      · push Not at h
        obtain ⟨N, h⟩ := h
        exact ⟨N, fun _ => Or.inl h⟩
  choose n hn using hset
  set K := N₀ + N₁ + ∑ i, n i
  have hnK : ∀ i, n i ≤ K := fun i =>
    (Finset.single_le_sum (fun _ _ => Nat.zero_le _) (Finset.mem_univ i)).trans
      (Nat.le_add_left _ _)
  have hF : F.Nonempty := by
    obtain ⟨k, hk, -, -, j, hj, -, hW, -⟩ :=
      TermModel.infinite_runZ_deletes f h0 hf K
    refine ⟨j, by_contra fun h => ?_⟩
    rcases hn j h with h | h
    · have := h (k + 1) (by have := hnK j; omega)
      simp [hW] at this
    · exact h k (by have := hnK j; omega) hj
  obtain ⟨r, hrF, hmax⟩ := F.exists_max_image rk hF
  -- `r` leaves at `s`, and enters after it has blocked `p`
  obtain ⟨s, hs, hrs, hrs'⟩ := hleave r hrF K
  obtain ⟨t', ht, hrt, hrt'⟩ := henter r hrF (K + 1)
  obtain ⟨t, rfl⟩ : ∃ t, t' = t + 1 := ⟨t' - 1, by omega⟩
  have hbt := hin _ r hrt hrt'
  have hsx : (f s).x = x := (hN s (by omega)).1
  have hsT : (f s).T = T := (hN s (by omega)).2
  have htx : (f t).x = x := (hN t (by omega)).1
  have htT : (f (t + 1)).T = T := (hN _ (by omega)).2
  obtain ⟨p, hp0, hpd, hpb, hpl⟩ :=
    (hr t (by omega) (hx t (by omega))).blk r (hheld t r hbt) hbt
  have hleast := (hr s (by omega) (hx s (by omega))).del r hrs hrs' |>.2
  obtain ⟨μ, hμ, hsgn⟩ := hout s (by omega) r hrs hrs'
  rw [htx] at hpd hpb hpl
  rw [hsx] at hμ hsgn
  have hpos : 0 < μ r * (D.a r ⬝ᵥ p) := by
    rcases hsgn with ⟨h1, h2, h3⟩ | ⟨h1, h2, h3⟩ <;> rcases hpb with ⟨h4, h5⟩ | ⟨h4, h5⟩
    · exact absurd h4 h2.ne
    · exact mul_pos_of_neg_of_neg h3 h5
    · exact mul_pos h3 h5
    · exact absurd h4 h2.ne'
  have hnn : ∀ i ∈ Finset.univ, 0 ≤ μ i * (D.a i ⬝ᵥ p) := by
    intro i _
    by_cases hiJ : i ∈ (f s).W ∪ (f s).T
    swap
    · rw [hμ.1 i hiJ, zero_mul]
    by_cases hit : i ∈ (f (t + 1)).W ∪ (f (t + 1)).T
    · rw [hp0 i hit, mul_zero]
    have hiW : i ∈ (f s).W := by
      rcases Finset.mem_union.mp hiJ with h | h
      · exact h
      · exact absurd (Finset.mem_union_right _ (by rwa [htT, ← hsT])) hit
    have hiF : i ∈ F := by
      by_contra h
      rcases hn i h with h | h
      · exact hit (Finset.mem_union_left _ (h _ (by have := hnK i; omega)))
      · exact h s (by have := hnK i; omega) hiW
    rcases (hmax i hiF).lt_or_eq with hlt | hir
    swap
    · rw [hrk hir]; exact hpos.le
    have hnb : ¬ D.Blocks x p i := fun h => absurd (hpl i h) (not_le.mpr hlt)
    -- the sides of `i` are not equal, because `i` leaves at some time
    obtain ⟨u, hu, hiu, hiu'⟩ := hleave i hiF K
    have hiX : i ∉ X := ((hr u (by omega) (hx u (by omega))).del i hiu hiu').1
    have hnd : ¬ (D.model app).delOk (f s) i := fun h =>
      absurd (hleast i hiW hiX h) (not_le.mpr hlt)
    obtain ⟨_, -, hside⟩ := hout u (by omega) i hiu hiu'
    rw [(hN u (by omega)).1] at hside
    rcases hside with ⟨h1, h2, -⟩ | ⟨h1, h2, -⟩
    · refine mul_nonneg (not_lt.mp fun h => hnd ⟨μ, by rwa [hsx], Or.inl ?_⟩)
        (not_lt.mp fun h => hnb (Or.inr ⟨h1, h⟩))
      rw [hsx]; exact ⟨h1, h2, h⟩
    · refine mul_nonneg_of_nonpos_of_nonpos (not_lt.mp fun h => hnd ⟨μ, by rwa [hsx], Or.inr ?_⟩)
        (not_lt.mp fun h => hnb (Or.inl ⟨h1, h⟩))
      rw [hsx]; exact ⟨h1, h2, h⟩
  have hsum : qGrad D.H D.g x ⬝ᵥ p = ∑ i, μ i * (D.a i ⬝ᵥ p) := by
    rw [hμ.2, sum_dotProduct]
    simp only [smul_dotProduct, smul_eq_mul]
  have := Finset.sum_pos' hnn ⟨r, Finset.mem_univ _, hpos⟩
  linarith

end

section

variable {κ ι : Type*} [Fintype κ] [Fintype ι] [LinearOrder ι] {D : QpData κ ι}
  {app : MState ι (κ → ℝ) → ι → Prop}

/-- **Every run is finite under the least-label rule, with no condition on the active rows.** The
sides are fixed and the ratio test is exact, as everywhere here; the rule is asked only of steps
that keep the point, from some index on. `H` may have any sign, and the objective need not be
bounded below. Not covered: a threshold above zero for the multipliers, a ratio test that ignores
small rates, a preference for large pivots at a tie, the skip of a blocker, a step that is cut short
with no blocker. -/
theorem no_infinite_run_least (f : ℕ → MState ι (κ → ℝ)) (hg : ∀ k, D.Good (f k))
    (hf : ∀ k, (D.model app).StepZ (f k) (f (k + 1)))
    (hr : ∃ N, ∀ k ≥ N, (f (k + 1)).x = (f k).x → D.Least app (f k) (f (k + 1))) : False := by
  let e : ι ≃o Fin (Fintype.card ι) := (Fintype.orderIsoFinOfCardEq ι rfl).symm
  refine no_infinite_run_rank (rk := fun i => (e i : ℕ)) (fun i j h => e.injective (Fin.ext h)) ∅ f
    (hg 0).inv hf (hr.imp fun N h k hk hx => ?_)
  obtain ⟨h1, h2⟩ := h k hk hx
  exact ⟨fun j hj hj' => ⟨id, fun i hi _ hok => e.monotone (h1 j hj hj' i hi hok)⟩,
    fun b hb hb' => (h2 b hb hb').imp fun p hp =>
      ⟨hp.1, hp.2.1, hp.2.2.1, fun i hi => e.monotone (hp.2.2.2 i hi)⟩⟩

omit [Fintype ι] in
/-- Among the blockers at the point itself the least label can be taken, with a step of length
zero. -/
theorem least_blocker [Finite ι] {x p : κ → ℝ} {α : ℝ} {blk : Option ι} (hx : D.Feas x)
    (h0 : 0 ≤ α) (hd : qGrad D.H D.g x ⬝ᵥ p ≤ 0)
    (hmin : α * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g x ⬝ᵥ p)) (hf : D.Feas (x + α • p))
    (hbl : ∀ b, blk = some b → D.Blocks (x + α • p) p b) :
    ∃ (α' : ℝ) (blk' : Option ι), 0 ≤ α' ∧
      α' * (p ⬝ᵥ (D.H *ᵥ p)) ≤ -(qGrad D.H D.g x ⬝ᵥ p) ∧ D.Feas (x + α' • p) ∧
      (∀ b, blk' = some b → D.Blocks (x + α' • p) p b) ∧ (blk' = none → α' = α ∧ blk = none) ∧
      ∀ b, x + α' • p = x → blk' = some b → D.Blocks x p b ∧ ∀ i, D.Blocks x p i → b ≤ i := by
  classical
  cases nonempty_fintype ι
  by_cases h : ∃ b, D.Blocks x p b
  · have hne : (Finset.univ.filter fun b => D.Blocks x p b).Nonempty :=
      h.imp fun b hb => Finset.mem_filter.mpr ⟨Finset.mem_univ _, hb⟩
    have h1 := (Finset.mem_filter.mp (Finset.min'_mem _ hne)).2
    refine ⟨0, some (Finset.min' _ hne), le_rfl, by linarith, by simpa using hx,
      fun b hb => ?_, by simp, fun b _ hb => ?_⟩
    · cases hb; simpa using h1
    · cases hb
      exact ⟨h1, fun i hi =>
        Finset.min'_le _ _ (Finset.mem_filter.mpr ⟨Finset.mem_univ _, hi⟩)⟩
  · refine ⟨α, blk, h0, hmin, hf, hbl, fun h => ⟨rfl, h⟩, fun b hxe hb => ?_⟩
    have := hbl b hb
    rw [hxe] at this
    exact absurd ⟨b, this⟩ h

/-- **The least-label rule is never stuck**: `Good.progress` with a step that obeys the rule. -/
theorem Good.progress_least {σ : MState ι (κ → ℝ)} (h : D.Good σ)
    (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y) (ht : ¬ (D.model app).Terminal σ) :
    ∃ σ', (D.model app).StepZ σ σ' ∧ D.Good σ' ∧ (σ'.x = σ.x → D.Least app σ σ') := by
  classical
  -- the steps that keep the point and the working labels
  have easy : (∃ σ', (D.model app).StepZ σ σ' ∧ D.Good σ' ∧ σ.W ⊆ σ'.W ∧
      (σ.blk = none → σ'.blk = none)) →
      ∃ σ', (D.model app).StepZ σ σ' ∧ D.Good σ' ∧ (σ'.x = σ.x → D.Least app σ σ') := by
    rintro ⟨σ', h1, h2, h3, h4⟩
    exact ⟨σ', h1, h2, fun _ => ⟨fun j hj hj' => absurd (h3 hj) hj',
      fun b hb hb' => by rw [h4 hb] at hb'; cases hb'⟩⟩
  rcases hb : σ.blk with _ | b
  swap
  · obtain ⟨σ', hs, hg⟩ := h.progress hbd ht
    refine easy ⟨σ', hs, hg, ?_, by simp [hb]⟩
    cases hs with
    | base hs _ => cases hs <;> first | exact Finset.subset_insert _ _ | simp_all
    | thawZero h => simp_all
    | deleteZero h => simp_all
  by_cases hd : (D.model app).done σ
  swap
  · obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      exists_move h.feas (fun h' => hd (h.done_iff.mpr h')) hbd
    have hd0 : qGrad D.H D.g σ.x ⬝ᵥ p ≤ 0 := hds.elim le_of_lt fun h => h.1.le
    obtain ⟨α', blk', h0', hmin', hf', hbl', hend', hl⟩ :=
      least_blocker h.feas h0 hd0 hmin hf hbl
    obtain ⟨h1, h2⟩ := move_stepZ (app := app) h hb (fun h' => hd (h.done_iff.mpr h')) hp h0' hds
      hmin' hf' hbl' fun h => by rw [(hend' h).1]; exact hend (hend' h).2
    exact ⟨_, h1, h2, fun hx => ⟨fun j hj hj' => absurd hj hj', fun b _ hb' =>
      ⟨p, hp, hd0, hl b hx hb'⟩⟩⟩
  have hs := h.done_iff.mp hd
  cases hc : σ.car
  swap
  · exact easy ⟨_, .base (.append hb hc hd) (Or.inl rfl), ⟨h.disj, h.temps, h.feas, h.face,
      h.frozen, h.indep, h.held⟩, subset_rfl, id⟩
  by_cases hta : ∃ j ∈ σ.T, (D.model app).thawAppOk σ j
  · obtain ⟨j, hj, hok⟩ := hta
    have hg := h.step (W := σ.W) (T := σ.T.erase j) subset_rfl (Finset.erase_subset _ _) (p := 0)
      (by simp) (α := 0) (by simpa using h.feas) σ.car (blk := σ.blk) (by simp [hb])
    exact easy ⟨_, .base (.thawAppend hb hc hd hj hok) (Or.inl rfl), by simpa using hg,
      subset_rfl, id⟩
  push Not at hta
  by_cases hth : ∃ j ∈ σ.T, (D.model app).thawOk σ j
  · obtain ⟨j, hj, hok⟩ := hth
    obtain ⟨μ, hμ, hμj⟩ := id hok
    obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      release_step h.feas h.indep hμ (Finset.mem_union_right _ hj) hμj
    obtain ⟨α', blk', h0', hmin', hf', hbl', hend', hl⟩ :=
      least_blocker h.feas h0 hds.le hmin hf hbl
    have hjW : j ∉ σ.W := fun h' => Finset.disjoint_left.mp h.disj h' hj
    have hp' : ∀ i ∈ σ.W ∪ σ.T.erase j, D.a i ⬝ᵥ p = 0 := fun i hi =>
      hp i (TermModel.union_erase_right_sub _ _ _ hi) (by rintro rfl; simp [hjW] at hi)
    obtain ⟨h1, h2⟩ := thaw_stepZ h hb hc hs hta hj hok hp' h0' hds hmin' hf' hbl'
      (fun h => by rw [(hend' h).1]; exact hend (hend' h).2) false
    exact ⟨_, h1, h2, fun hx => ⟨fun j hj hj' => absurd hj hj', fun b _ hb' =>
      ⟨p, hp', hds.le, hl b hx hb'⟩⟩⟩
  push Not at hth
  by_cases hdl : ∃ j ∈ σ.W, (D.model app).delOk σ j
  · have hne : (σ.W.filter fun j => (D.model app).delOk σ j).Nonempty :=
      hdl.imp fun j hj => Finset.mem_filter.mpr hj
    obtain ⟨hj, hok⟩ := Finset.mem_filter.mp (Finset.min'_mem _ hne)
    have hjl : ∀ i ∈ σ.W, (D.model app).delOk σ i → Finset.min' _ hne ≤ i := fun i hi hi' =>
      Finset.min'_le _ _ (Finset.mem_filter.mpr ⟨hi, hi'⟩)
    generalize Finset.min' _ hne = j at hj hok hjl
    obtain ⟨μ, hμ, hsg⟩ := id hok
    have hμj : μ j ≠ 0 := by rcases hsg with h | h <;> [exact h.2.2.ne; exact h.2.2.ne']
    obtain ⟨p, α, blk, hp, h0, hds, hmin, hf, hbl, hend⟩ :=
      release_step h.feas h.indep hμ (Finset.mem_union_left _ hj) hμj
    obtain ⟨α', blk', h0', hmin', hf', hbl', hend', hl⟩ :=
      least_blocker h.feas h0 hds.le hmin hf hbl
    have hjT : j ∉ σ.T := fun h' => Finset.disjoint_left.mp h.disj hj h'
    have hp' : ∀ i ∈ σ.W.erase j ∪ σ.T, D.a i ⬝ᵥ p = 0 := fun i hi =>
      hp i (TermModel.union_erase_left_sub _ _ _ hi) (by rintro rfl; simp [hjT] at hi)
    obtain ⟨h1, h2⟩ := delete_stepZ h hb hc hs hta hth hj hok hp' h0' hds hmin' hf' hbl'
      (fun h => by rw [(hend' h).1]; exact hend (hend' h).2) false
    refine ⟨_, h1, h2, fun hx => ⟨fun i hi hi' => ?_, fun b _ hb' => ⟨p, hp', hds.le, hl b hx hb'⟩⟩⟩
    obtain rfl : i = j := by
      by_contra hne
      exact hi' (Finset.mem_erase.mpr ⟨hne, hi⟩)
    exact hjl
  push Not at hdl
  exact absurd ⟨hb, hc, hd, hta, hth, hdl⟩ ht

/-- **Under the least-label rule some run ends at a first-order point, with no condition on the
active rows**: from every state of the method some finite run that obeys the rule ends at a terminal
state, if the objective is bounded below. By `no_infinite_run_least` no run that obeys the rule goes
on for ever; by `Good.progress_least` and `Good.kkt` a state of the method from which no step obeys
the rule and leads to a state of the method is terminal and first-order optimal. -/
theorem qp_reaches_least (hbd : ∃ m, ∀ y, D.Feas y → m ≤ qModel D.H D.g y)
    (σ₀ : MState ι (κ → ℝ)) (h₀ : D.Good σ₀) :
    ∃ σ, Relation.ReflTransGen (fun s s' => (D.model app).StepZ s s' ∧ D.Good s' ∧
        (s'.x = s.x → D.Least app s s')) σ₀ σ ∧
      (D.model app).Terminal σ ∧ D.Good σ ∧ D.Kkt σ.x := by
  classical
  by_contra hno
  push Not at hno
  let G := {σ : MState ι (κ → ℝ) // D.Good σ ∧
    Relation.ReflTransGen (fun s s' => (D.model app).StepZ s s' ∧ D.Good s' ∧
        (s'.x = s.x → D.Least app s s')) σ₀ σ}
  have hnext : ∀ s : G, ∃ s' : G, (D.model app).StepZ s.1 s'.1 ∧
      (s'.1.x = s.1.x → D.Least app s.1 s'.1) := by
    rintro ⟨s, hg, hr⟩
    obtain ⟨s', h1, h2, h3⟩ :=
      hg.progress_least (app := app) hbd fun ht => hno s hr ht hg (hg.kkt ht)
    exact ⟨⟨s', h2, hr.tail ⟨h1, h2, h3⟩⟩, h1, h3⟩
  choose nx hnx using hnext
  let f : ℕ → G := fun k => nx^[k] ⟨σ₀, h₀, .refl⟩
  have hfs : ∀ k, f (k + 1) = nx (f k) := fun k => Function.iterate_succ_apply' nx k _
  refine no_infinite_run_least (D := D) (app := app) (fun k => (f k).1) (fun k => (f k).2.1)
    (fun k => ?_) ⟨0, fun k _ => ?_⟩
  · rw [hfs]; exact (hnx (f k)).1
  · rw [hfs]; exact (hnx (f k)).2

end

end QpData

end QpLink

namespace TermRep

variable {ι V κ E : Type*} [DecidableEq ι] [DecidableEq κ] [Fintype κ]

/-- **The least-label rule across repairs**: every epoch has its own data `D e`; each state is a
state of the method for the data of its epoch; from some index on the steps that keep the point obey
the rule. Then the run is finite, with no condition on the active rows. The order of the labels is
the same in all epochs. A repair keeps the point; a reset that moves the point is not covered. -/
theorem no_infinite_run_rep_least {κ' : Type*} [Fintype κ'] {ι : Type*} [Fintype ι]
    [LinearOrder ι] (D : E → QpLink.QpData κ' ι)
    (app : E → MState ι (κ' → ℝ) → ι → Prop) (f : ℕ → RState ι (κ' → ℝ) κ E)
    (h0 : Inv (fun e => (D e).model (app e)) (f 0)) (hg : ∀ k, (D (f k).ep).Good (f k).ab)
    (hf : ∀ k, StepZ (fun e => (D e).model (app e)) (f k) (f (k + 1)))
    (hr : ∃ N, ∀ k ≥ N, (f (k + 1)).ab.x = (f k).ab.x →
      (D (f k).ep).Least (app (f k).ep) (f k).ab (f (k + 1)).ab) : False := by
  obtain ⟨N, hN⟩ := infinite_run_repZ_epoch f h0 hf
  obtain ⟨N', hr⟩ := hr
  refine QpLink.QpData.no_infinite_run_least (D := D (f N).ep) (app := app (f N).ep)
    (fun k => (f (N + k)).ab) (fun k => ?_) (fun k => (hN (N + k) (by omega)).2)
    ⟨N', fun k hk hx => ?_⟩
  · have := hg (N + k)
    rwa [(hN (N + k) (by omega)).1] at this
  · have := hr (N + k) (by omega) hx
    rwa [(hN (N + k) (by omega)).1] at this

end TermRep

end QpKernelProofs
