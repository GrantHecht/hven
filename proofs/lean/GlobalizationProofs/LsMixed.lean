import GlobalizationProofs.FilterFeasibility
import GlobalizationProofs.FunnelConvergence
import GlobalizationProofs.LsSlack

/-!
# The carried round-off slack in runs that mix f-type and h-type steps

`LsSlack` treats one stretch of f-type accepts. Here f-type steps (carried rule), h-type steps and
restorations alternate. The state is the point, the filter (or width) and the debt `e`.

* `DebtStep`: the filter and the h-type test read the measures as they are; `u` says what remains
  of the debt after a step that updates the filter. `u = 0`: the debt is forgiven. `u = e`: it is
  kept. Every rule in between is allowed, also "forgiven only when `φ` fell". Only the f-type test
  has a slack here.
* `ChargedStep`: the filter entry and the test (18b) read `φ(x_k) - e` in the place of `φ(x_k)`.
  The overrun of (18b), at most one slack, becomes the new debt.

Results.
1. `debt_no_cycle`, `charged_no_cycle`: with either rule no run is eventually periodic in the
   measures AND the promises. This is weaker than `filter_no_cycle`, which excludes a period in the
   measures alone. That is false here: null steps whose promises are small and have a small sum are
   all accepted. "No cycle" means not for ever; it gives no useful limit on the number of steps
   (`carry_null_steps`).
2. `uncharged_theta_not_tendsto` (**RULE-LEVEL**): with `DebtStep` and ANY `u`, `θ → 0` fails.
3. `charged_isRun`: a run of `ChargedStep` IS a run of the exact reference method for the values
   `φ - e`. So `charged_theta_tendsto` and `charged_T1` follow from `WB_theorem1` and
   `T1_filter_invariant`. Results about which trials are REFUSED (termination of the line search,
   the minimum step, criticality) do not carry over: a trial is tested against the filter with its
   own `φ`, so the charged rule can refuse a trial that the exact method for `φ - e` accepts.
4. `funnel_theta_tendsto`: the funnel needs no charge, for any `u`: its state does not read `φ`.

**Scope.** Exact reals; one barrier parameter; no step without a test: every step of a run is one of
the three constructors, so a step that raises `φ` and leaves the debt alone is outside. No removal
of filter entries, no second-order correction, no statement on criticality. The f-type test
carries a slack in both rules, (18b) in `ChargedStep` only; (18a) and the filter test carry none.
The code at 22b0d355d relaxes (18a) too, by `10 ε θ(x_k)`: a step that passes only through that
slack is not a `ChargedStep`, and it ends inside the region that it adds. Neither rule is in that
code.
-/

namespace GlobalizationProofs

namespace LsSlack

open Filter Topology

/-- Point, strategy state, debt. -/
structure DSt (X S : Type) where
  x : X
  s : S
  e : ℝ

/-- The measures with the debt taken off the objective. -/
def owing (cur : Meas) (e : ℝ) : Meas := ⟨cur.θ, cur.φ - e, cur.θ_nonneg⟩

section Rules

variable {X S : Type} (σ : Strategy S) (η κ : ℝ) (δ : Meas → ℝ) (D : LSData X)

/-- **The carried rule with an uncharged filter.** `u cur t e` is the debt after a step that updates
the state. The label is the promise of the step, 0 for a restoration. The h-type test is the exact
one. -/
inductive DebtStep (u : Meas → Meas → ℝ → ℝ) : ℝ → DSt X S → DSt X S → Prop
  | f (st : DSt X S) (α : ℝ) (hα : 0 < α) (hm : σ.member st.s (D.meas (D.trial st.x α)))
      (hsw : σ.switching (D.meas st.x) (D.model st.x α) α)
      (ha : carryAccept η κ (δ (D.meas st.x)) (D.meas st.x).φ (D.meas (D.trial st.x α)).φ
        (-D.model st.x α) st.e) :
      DebtStep u (-D.model st.x α) st ⟨D.trial st.x α, st.s,
        debtNext η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e⟩
  | h (st : DSt X S) (α : ℝ) (hα : 0 < α) (hm : σ.member st.s (D.meas (D.trial st.x α)))
      (hsw : ¬ σ.switching (D.meas st.x) (D.model st.x α) α)
      (hp : σ.hProgress st.s (D.meas st.x) (D.meas (D.trial st.x α))) :
      DebtStep u (-D.model st.x α) st ⟨D.trial st.x α,
        σ.hUpdate st.s (D.meas st.x) (D.meas (D.trial st.x α)),
        u (D.meas st.x) (D.meas (D.trial st.x α)) st.e⟩
  | restore (st : DSt X S) (y : X) (hθ : 0 < (D.meas st.x).θ) (hm : σ.member st.s (D.meas y))
      (hp : σ.hProgress st.s (D.meas st.x) (D.meas y)) :
      DebtStep u 0 st ⟨y, σ.hUpdate st.s (D.meas st.x) (D.meas y),
        u (D.meas st.x) (D.meas y) st.e⟩

end Rules

section Charged

variable {X : Type} (P : FilterParams) (η κ : ℝ) (δ : Meas → ℝ) (D : LSData X)

/-- What (18b) lacks against `φ(x_k) - e`. -/
def overrun (cur t : Meas) (e : ℝ) : ℝ := t.φ - cur.φ + P.γφ * cur.θ + e

/-- The h-type test of the charged rule: (18a) without a slack, or (18b) from `φ(x_k) - e` with
the slack. -/
def chargedProgress (cur t : Meas) (e : ℝ) : Prop :=
  t.θ ≤ (1 - P.γθ) * cur.θ ∨ overrun P cur t e ≤ δ cur

open Classical in
/-- The debt after an h-type step or a restoration: none after (18a), else the overrun. -/
noncomputable def chargeNext (cur t : Meas) (e : ℝ) : ℝ :=
  if t.θ ≤ (1 - P.γθ) * cur.θ then 0 else max 0 (overrun P cur t e)

/-- **The charged rule.** f-type steps as in `DebtStep`; the h-type test and the filter entry read
`φ(x_k) - e`. The filter test of a trial reads its own `φ`, as before. All quantities are values
that a program has: `θ` and `φ` of the current point and of the trial, the model value, the debt.
With the gate `θ ≤ θ_min` in (19), a step from above `θ_min` that satisfies (19), passes (18) and
augments the filter has the shape of `restore`, since `θ > 0` there; its label is then 0. -/
inductive ChargedStep : ℝ → DSt X (Set (ℝ × ℝ)) → DSt X (Set (ℝ × ℝ)) → Prop
  | f (st : DSt X (Set (ℝ × ℝ))) (α : ℝ) (hα : 0 < α)
      (hm : (D.meas (D.trial st.x α)).pair ∉ st.s)
      (hsw : P.switching (D.meas st.x) (D.model st.x α) α)
      (ha : carryAccept η κ (δ (D.meas st.x)) (D.meas st.x).φ (D.meas (D.trial st.x α)).φ
        (-D.model st.x α) st.e) :
      ChargedStep (-D.model st.x α) st ⟨D.trial st.x α, st.s,
        debtNext η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e⟩
  | h (st : DSt X (Set (ℝ × ℝ))) (α : ℝ) (hα : 0 < α)
      (hm : (D.meas (D.trial st.x α)).pair ∉ st.s)
      (hsw : ¬ P.switching (D.meas st.x) (D.model st.x α) α)
      (hp : chargedProgress P δ (D.meas st.x) (D.meas (D.trial st.x α)) st.e) :
      ChargedStep (-D.model st.x α) st ⟨D.trial st.x α,
        st.s ∪ P.openRegion (owing (D.meas st.x) st.e),
        chargeNext P (D.meas st.x) (D.meas (D.trial st.x α)) st.e⟩
  | restore (st : DSt X (Set (ℝ × ℝ))) (y : X) (hθ : 0 < (D.meas st.x).θ)
      (hm : (D.meas y).pair ∉ st.s) (hp : chargedProgress P δ (D.meas st.x) (D.meas y) st.e) :
      ChargedStep 0 st ⟨y, st.s ∪ P.openRegion (owing (D.meas st.x) st.e),
        chargeNext P (D.meas st.x) (D.meas y) st.e⟩

/-! ## The charged rule is the exact method for `φ - e` -/

open Classical in
/-- Line-search data on pairs (point, debt), with the objective `φ - e`. -/
noncomputable def owingLS : LSData (X × ℝ) where
  meas p := owing (D.meas p.1) p.2
  trial p α := (D.trial p.1 α,
    if P.switching (D.meas p.1) (D.model p.1 α) α then
      debtNext η (D.meas p.1).φ (D.meas (D.trial p.1 α)).φ (-D.model p.1 α) p.2
    else chargeNext P (D.meas p.1) (D.meas (D.trial p.1 α)) p.2)
  model p α := D.model p.1 α

/-- A state with debt, read as a state of the exact method. -/
def asRef (st : DSt X (Set (ℝ × ℝ))) : St (X × ℝ) (Set (ℝ × ℝ)) := ⟨(st.x, st.e), st.s⟩

variable {P η κ δ D}

theorem chargeNext_nonneg (cur t : Meas) (e : ℝ) : 0 ≤ chargeNext P cur t e := by
  unfold chargeNext; split_ifs
  · exact le_rfl
  · exact le_max_left _ _

private theorem not_mem_owing {s : Set (ℝ × ℝ)} (hs : FilterParams.UpClosed s) {t : Meas} {e : ℝ}
    (he : 0 ≤ e) (h : t.pair ∉ s) : (owing t e).pair ∉ s := fun hin =>
  h (hs _ hin _ le_rfl (by show t.φ - e ≤ t.φ; linarith))

private theorem suffRed_owing (cur t : Meas) (e : ℝ) :
    P.suffRed (owing cur e) (owing t (chargeNext P cur t e)) := by
  by_cases h : t.θ ≤ (1 - P.γθ) * cur.θ
  · exact Or.inl h
  · right
    show t.φ - chargeNext P cur t e ≤ cur.φ - e - P.γφ * cur.θ
    have h1 : overrun P cur t e ≤ chargeNext P cur t e := by
      unfold chargeNext; rw [ite_eq_right h]; exact le_max_right _ _
    unfold overrun at h1
    linarith

/-- One charged step is one step of the exact reference method for `φ - e`. -/
theorem charged_refStep {m : ℝ} {st st' : DSt X (Set (ℝ × ℝ))}
    (hs : FilterParams.UpClosed st.s) (h : ChargedStep P η κ δ D m st st') :
    FilterRef P η (owingLS P η D) (asRef st) (asRef st') := by
  cases h with
  | f st α hα hm hsw ha =>
    have ht : (owingLS P η D).trial (st.x, st.e) α = (D.trial st.x α,
        debtNext η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e) := by
      simp only [owingLS, ite_eq_left hsw]
    have h1 := RefStep.f (σ := P.strategy P.openRegion) (η := η) (D := owingLS P η D)
      (asRef st) α hα ⟨?_, hsw, ?_⟩
    · have h2 : (owingLS P η D).trial (asRef st).x α = _ := ht
      rw [h2] at h1
      exact h1
    · show ((owingLS P η D).meas ((owingLS P η D).trial (st.x, st.e) α)).pair ∉ st.s
      rw [ht]; exact not_mem_owing hs (le_max_left _ _) hm
    · show ((owingLS P η D).meas ((owingLS P η D).trial (st.x, st.e) α)).φ ≤
        (D.meas st.x).φ - st.e + η * D.model st.x α
      rw [ht]
      have h3 := le_max_right 0
        (owed η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e)
      show (D.meas (D.trial st.x α)).φ - debtNext _ _ _ _ _ ≤ _
      unfold debtNext
      unfold owed at h3 ⊢
      linarith
  | h st α hα hm hsw hp =>
    have ht : (owingLS P η D).trial (st.x, st.e) α = (D.trial st.x α,
        chargeNext P (D.meas st.x) (D.meas (D.trial st.x α)) st.e) := by
      simp only [owingLS, ite_eq_right hsw]
    have h1 := RefStep.h (σ := P.strategy P.openRegion) (η := η) (D := owingLS P η D)
      (asRef st) α hα ⟨?_, hsw, ?_⟩
    · have h2 : (owingLS P η D).trial (asRef st).x α = _ := ht
      rw [h2] at h1
      exact h1
    · show ((owingLS P η D).meas ((owingLS P η D).trial (st.x, st.e) α)).pair ∉ st.s
      rw [ht]; exact not_mem_owing hs (chargeNext_nonneg _ _ _) hm
    · show P.suffRed (owing (D.meas st.x) st.e)
        ((owingLS P η D).meas ((owingLS P η D).trial (st.x, st.e) α))
      rw [ht]; exact suffRed_owing _ _ _
  | restore st y hθ hm hp =>
    exact RefStep.restore (σ := P.strategy P.openRegion) (η := η) (D := owingLS P η D)
      (asRef st) (y, chargeNext P (D.meas st.x) (D.meas y) st.e) hθ
      (not_mem_owing hs (chargeNext_nonneg _ _ _) hm) (suffRed_owing _ _ _)

/-- An initial state: filter `F_0`, `θ(x_0) < θ_max`, no debt. -/
def DebtInit (P : FilterParams) (D : LSData X) (st : DSt X (Set (ℝ × ℝ))) : Prop :=
  st.s = P.F0 ∧ (D.meas st.x).θ < P.θmax ∧ st.e = 0

private theorem charged_upClosed {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))}
    (h0 : DebtInit P D (seq 0)) (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1)))
    (k : ℕ) : FilterParams.UpClosed (seq k).s := by
  induction k with
  | zero => rw [h0.1]; exact P.upClosed_F0
  | succ k ih =>
    have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    cases h with
    | f => exact ih
    | h => exact FilterParams.upClosed_union ih (P.upClosed_openRegion _)
    | restore => exact FilterParams.upClosed_union ih (P.upClosed_openRegion _)

/-- **A run of the charged rule is a run of the exact method for the values `φ - e`.** Every
statement about runs of `FilterRef` then holds for it, read with `φ - e` in the place of `φ`; for
example, by `filter_no_cycle`, no run is eventually periodic in `(θ, φ - e)`. This is about accepted
steps only (see the head of the module). Nothing is assumed about the slack `δ`. -/
theorem charged_isRun {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))} (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) :
    IsRun (FilterRef P η (owingLS P η D)) (fun k => asRef (seq k)) ∧
      FilterInit P (owingLS P η D) (asRef (seq 0)) :=
  ⟨fun k => charged_refStep (charged_upClosed h0 hrun k) (hrun k), h0.1, h0.2.1⟩

/-- **T1 for the charged rule**: the pair `(θ_k, φ_k - e_k)` is never in the filter, although (18b)
has the slack. -/
theorem charged_T1 {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))} (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) (k : ℕ) :
    ((D.meas (seq k).x).θ, (D.meas (seq k).x).φ - (seq k).e) ∉ (seq k).s ∧
      ∀ j ≤ k, (seq j).s ⊆ (seq k).s := by
  obtain ⟨h1, h2⟩ := charged_isRun h0 hrun
  have h3 := T1_filter_invariant P η (owingLS P η D) h1 h2 k
  exact ⟨h3.1, h3.2.1⟩

/-- The debt is between zero and one slack. The slacks are bounded at the iterates; for
`10 ε |φ(x_k)|` this says that `|φ(x_k)|` is bounded on the run. -/
theorem charged_debt {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))} (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) {Δ : ℝ}
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ) (k : ℕ) :
    0 ≤ (seq k).e ∧ (seq k).e ≤ Δ := by
  have hΔ : 0 ≤ Δ := (hδ 0).1.trans (hδ 0).2
  have hc : ∀ (cur t : Meas) (e : ℝ), δ cur ≤ Δ → chargedProgress P δ cur t e →
      0 ≤ chargeNext P cur t e ∧ chargeNext P cur t e ≤ Δ := fun cur t e hd hp => by
    refine ⟨chargeNext_nonneg _ _ _, ?_⟩
    unfold chargeNext
    split_ifs with h
    · exact hΔ
    · exact max_le hΔ ((hp.resolve_left h).trans hd)
  cases k with
  | zero => rw [h0.2.2]; exact ⟨le_rfl, hΔ⟩
  | succ k =>
    have h := hrun k
    have hd := (hδ k).2
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    cases h with
    | f _ α _ _ _ ha =>
      refine ⟨le_max_left _ _, max_le hΔ (ha.trans ?_)⟩
      split_ifs
      · exact hd
      · exact hΔ
    | h _ _ _ _ _ hp => exact hc _ _ _ hd hp
    | restore _ _ _ _ hp => exact hc _ _ _ hd hp

/-- **`θ → 0` for the charged rule** (W&B05 Theorem 1 with the slack in (20) and in (18b)). The
hypotheses are those of `WB_theorem1`; new is that the slacks are bounded, for `10 ε |φ(x_k)|` that
`φ` is bounded on the run from above too. -/
theorem charged_theta_tendsto {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))}
    (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) (hη : 0 < η) {Δ L M : ℝ}
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ)
    (hL : ∀ k, L ≤ (D.meas (seq k).x).φ) (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  obtain ⟨h1, h2⟩ := charged_isRun h0 hrun
  refine WB_theorem1 P η (owingLS P η D) hη hM (s := fun p => s p.1) (fun p α => hlin p.1 α) h1 h2
    ⟨L - Δ, fun k => ?_⟩ hslope
  show L - Δ ≤ (D.meas (seq k).x).φ - (seq k).e
  linarith [hL k, (charged_debt h0 hrun hδ k).2]

end Charged

/-! ## The funnel: no charge is needed -/

section Funnel

variable {X : Type}

open Classical in
/-- **`θ → 0` for the funnel**, whatever remains of the debt after a width update (`u` between zero
and the old debt): the width and the h-type test do not read `φ`. The width update is (13) and the
switching condition (10) of the published funnel. The hypothesis `hδ`: see `charged_debt`. -/
theorem funnel_theta_tendsto (P : FunnelParams) {η κ : ℝ} {δ : Meas → ℝ} {D : LSData X}
    {u : Meas → Meas → ℝ → ℝ} (hu : ∀ c t e, 0 ≤ e → 0 ≤ u c t e ∧ u c t e ≤ e) {m : ℕ → ℝ}
    {seq : ℕ → DSt X ℝ} (hinit : (seq 0).s = P.initWidth (D.meas (seq 0).x).θ)
    (he0 : (seq 0).e = 0)
    (hrun : ∀ k, DebtStep (P.strategy P.klvUpdate) η κ δ D u (m k) (seq k) (seq (k + 1)))
    (hη : 0 < η) {Δ L : ℝ}
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ)
    (hL : ∀ k, L ≤ (D.meas (seq k).x).φ) :
    Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  have hΔ : 0 ≤ Δ := (hδ 0).1.trans (hδ 0).2
  have he : ∀ k, 0 ≤ (seq k).e ∧ (seq k).e ≤ Δ := by
    intro k
    induction k with
    | zero => rw [he0]; exact ⟨le_rfl, hΔ⟩
    | succ k ih =>
      have h := hrun k
      have hd := (hδ k).2
      generalize seq (k + 1) = st' at h ⊢
      generalize m k = mk at h
      cases h with
      | f _ α _ _ _ ha =>
        refine ⟨le_max_left _ _, max_le hΔ (ha.trans ?_)⟩
        split_ifs
        · exact hd
        · exact hΔ
      | h => exact ⟨(hu _ _ _ ih.1).1, (hu _ _ _ ih.1).2.trans ih.2⟩
      | restore => exact ⟨(hu _ _ _ ih.1).1, (hu _ _ _ ih.1).2.trans ih.2⟩
  let D' : LSData (X × ℝ) :=
    { meas := fun p => owing (D.meas p.1) p.2
      trial := fun p α => (D.trial p.1 α,
        if P.switching (D.meas p.1) (D.model p.1 α) α then
          debtNext η (D.meas p.1).φ (D.meas (D.trial p.1 α)).φ (-D.model p.1 α) p.2
        else u (D.meas p.1) (D.meas (D.trial p.1 α)) p.2)
      model := fun p α => D.model p.1 α }
  let sq : ℕ → St (X × ℝ) ℝ := fun k => ⟨((seq k).x, (seq k).e), (seq k).s⟩
  have hR : IsRun (RefStep (P.strategy P.klvUpdate) η D') sq := by
    intro k
    show RefStep _ _ _ ⟨((seq k).x, (seq k).e), (seq k).s⟩
      ⟨((seq (k + 1)).x, (seq (k + 1)).e), (seq (k + 1)).s⟩
    have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    generalize seq k = st at h ⊢
    cases h with
    | f st α hα hm hsw ha =>
      have hsw' : P.switching (D.meas st.x) (D.model st.x α) α := hsw
      have ht : D'.trial (st.x, st.e) α = (D.trial st.x α,
          debtNext η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e) := by
        simp only [D', ite_eq_left hsw']
      have h1 := RefStep.f (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ α hα ⟨hm, hsw, ?_⟩
      · dsimp only at h1; rw [ht] at h1; exact h1
      · show (D'.meas (D'.trial (st.x, st.e) α)).φ ≤ (D.meas st.x).φ - st.e + η * D.model st.x α
        rw [ht]
        have h3 := le_max_right 0
          (owed η (D.meas st.x).φ (D.meas (D.trial st.x α)).φ (-D.model st.x α) st.e)
        show (D.meas (D.trial st.x α)).φ - debtNext _ _ _ _ _ ≤ _
        unfold debtNext
        unfold owed at h3 ⊢
        linarith
    | h st α hα hm hsw hp =>
      have hsw' : ¬ P.switching (D.meas st.x) (D.model st.x α) α := hsw
      have ht : D'.trial (st.x, st.e) α = (D.trial st.x α,
          u (D.meas st.x) (D.meas (D.trial st.x α)) st.e) := by
        simp only [D', ite_eq_right hsw']
      have h1 := RefStep.h (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ α hα ⟨hm, hsw, hp⟩
      dsimp only at h1; rw [ht] at h1; exact h1
    | restore st y hθ hm hp =>
      exact RefStep.restore (σ := P.strategy P.klvUpdate) (η := η) (D := D')
        ⟨(st.x, st.e), st.s⟩ (y, u (D.meas st.x) (D.meas y) st.e) hθ hm hp
  refine KLV_theorem1 P η D' hη hR hinit ⟨L - Δ, fun k => ?_⟩
  show L - Δ ≤ (D.meas (seq k).x).φ - (seq k).e
  linarith [hL k, (he k).2]

end Funnel

/-! ## No cycle, with either rule -/

/-- The argument, on sequences: `R k` is `φ_k - e_k`. -/
private theorem no_cycle_core {pr : ℕ → ℝ × ℝ} {R m : ℕ → ℝ} {s : ℕ → Set (ℝ × ℝ)} {η Δ : ℝ}
    (hη : 0 < η) (hmem : ∀ k, pr (k + 1) ∉ s k) (hmono : ∀ k, s k ⊆ s (k + 1))
    (hstep : ∀ k, pr k ∈ s (k + 1) ∨ (0 < m k ∧ R (k + 1) ≤ R k - η * m k))
    (hR : ∀ k, (pr k).2 - Δ ≤ R k) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, pr (k + p) = pr k ∧ m (k + p) = m k := by
  rintro ⟨K, p, hp, hper⟩
  have hmn : ∀ i j, i ≤ j → s i ⊆ s j := fun i j h => monotone_nat_of_le_succ hmono h
  have hall : ∀ k ≥ K, 0 < m k ∧ R (k + 1) ≤ R k - η * m k := by
    intro k hk
    refine (hstep k).resolve_left (fun hin => ?_)
    have h1 : pr (k + p + p) = pr k := by
      rw [(hper (k + p) (by omega)).1, (hper k hk).1]
    have h2 := hmem (k + p + p - 1)
    rw [show k + p + p - 1 + 1 = k + p + p by omega, h1] at h2
    exact h2 (hmn (k + 1) _ (by omega) hin)
  have hdec : ∀ n, R (K + n) ≤ R K := by
    intro n
    induction n with
    | zero => exact le_rfl
    | succ n ih =>
      have := hall (K + n) (Nat.le_add_right _ _)
      have h3 := mul_pos hη this.1
      rw [← Nat.add_assoc]; linarith [this.2]
  have hn : ∀ n : ℕ, pr (K + n * p) = pr K ∧ m (K + n * p) = m K ∧
      R (K + n * p) ≤ R K - n * (η * m K) := by
    intro n
    induction n with
    | zero => simp
    | succ n ih =>
      have h1 := hper (K + n * p) (Nat.le_add_right _ _)
      have h2 : K + (n + 1) * p = K + n * p + p := by ring
      refine ⟨by rw [h2, h1.1, ih.1], by rw [h2, h1.2, ih.2.1], ?_⟩
      have h3 : ∀ i, R (K + n * p + 1 + i) ≤ R (K + n * p + 1) := by
        intro i
        induction i with
        | zero => exact le_rfl
        | succ i ih2 =>
          have h4 := hall (K + n * p + 1 + i) (by omega)
          have h5 := mul_pos hη h4.1
          rw [← Nat.add_assoc]; linarith [h4.2]
      have h4 := h3 (p - 1)
      rw [show K + n * p + 1 + (p - 1) = K + (n + 1) * p by rw [h2]; omega] at h4
      have h5 := (hall (K + n * p) (Nat.le_add_right _ _)).2
      rw [ih.2.1] at h5
      push_cast
      linarith [ih.2.2]
  have hpos := mul_pos hη (hall K le_rfl).1
  obtain ⟨n, hlt⟩ := exists_nat_gt ((R K - ((pr K).2 - Δ)) / (η * m K))
  rw [div_lt_iff₀ hpos] at hlt
  have h1 := hR (K + n * p)
  rw [(hn n).1] at h1
  linarith [(hn n).2.2]

private theorem owed_le_next (η F Ft m e : ℝ) :
    Ft - debtNext η F Ft m e ≤ F - e - η * m := by
  have := le_max_right 0 (owed η F Ft m e)
  unfold debtNext; unfold owed at this ⊢; linarith

private theorem theta_pos_of_h (P : FilterParams) {cur : Meas} {m α : ℝ} (hα : 0 < α)
    (hL4 : cur.θ = 0 → m < 0) (hsw : ¬ P.switching cur m α) : 0 < cur.θ := by
  rcases cur.θ_nonneg.lt_or_eq with h | h
  · exact h
  · have hm := hL4 h.symm
    refine absurd ⟨hm, ?_⟩ hsw
    rw [← h, Real.zero_rpow (by linarith [P.hsθ]), mul_zero]
    exact mul_pos (Real.rpow_pos_of_pos (by linarith) _) (Real.rpow_pos_of_pos hα _)

/-- **No cycle with an uncharged filter**, for any `u` between zero and the old debt: no run is
eventually periodic in the measures and the promises together. A period in the measures alone is not
excluded. `hL4` is the hypothesis of `filter_no_cycle`; `hδ`: see `charged_debt`. -/
theorem debt_no_cycle {X : Type} (P : FilterParams) {η κ : ℝ} {δ : Meas → ℝ} {D : LSData X}
    {u : Meas → Meas → ℝ → ℝ} (hu : ∀ c t e, 0 ≤ e → 0 ≤ u c t e ∧ u c t e ≤ e) {m : ℕ → ℝ}
    {seq : ℕ → DSt X (Set (ℝ × ℝ))} (h0 : (seq 0).e = 0)
    (hrun : ∀ k, DebtStep (P.strategy P.openRegion) η κ δ D u (m k) (seq k) (seq (k + 1)))
    (hη : 0 < η) {Δ : ℝ}
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ)
    (hL4 : ∀ k, (D.meas (seq k).x).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (D.meas (seq (k + p)).x).pair = (D.meas (seq k).x).pair ∧ m (k + p) = m k := by
  have hΔ : 0 ≤ Δ := (hδ 0).1.trans (hδ 0).2
  have he : ∀ k, 0 ≤ (seq k).e ∧ (seq k).e ≤ Δ := by
    intro k
    induction k with
    | zero => rw [h0]; exact ⟨le_rfl, hΔ⟩
    | succ k ih =>
      have h := hrun k
      have hd := (hδ k).2
      generalize seq (k + 1) = st' at h ⊢
      generalize m k = mk at h
      cases h with
      | f _ α _ _ _ ha =>
        refine ⟨le_max_left _ _, max_le hΔ (ha.trans ?_)⟩
        split_ifs
        · exact hd
        · exact hΔ
      | h => exact ⟨(hu _ _ _ ih.1).1, (hu _ _ _ ih.1).2.trans ih.2⟩
      | restore => exact ⟨(hu _ _ _ ih.1).1, (hu _ _ _ ih.1).2.trans ih.2⟩
  refine no_cycle_core (pr := fun k => (D.meas (seq k).x).pair)
    (R := fun k => (D.meas (seq k).x).φ - (seq k).e) (s := fun k => (seq k).s) hη
    (fun k => ?_) (fun k => ?_) (fun k => ?_)
    (fun k => by show (D.meas (seq k).x).φ - Δ ≤ _; linarith [(he k).2])
  · have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    cases h with
    | f _ _ _ hm => exact hm
    | h _ _ _ hm => exact hm
    | restore _ _ _ hm => exact hm
  · have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    cases h with
    | f => exact subset_rfl
    | h => exact Set.subset_union_left
    | restore => exact Set.subset_union_left
  · have h := hrun k
    have h4 := hL4 k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h ⊢
    cases h with
    | f _ α _ _ hsw _ => exact Or.inr ⟨by linarith [hsw.1], owed_le_next _ _ _ _ _⟩
    | h _ α hα _ hsw _ =>
      exact Or.inl (Or.inr (P.self_mem_openRegion _
        (theta_pos_of_h P hα (fun h => h4 h α hα) hsw)))
    | restore _ _ hθ => exact Or.inl (Or.inr (P.self_mem_openRegion _ hθ))

/-- **No cycle with the charged rule**, in the measures and the promises together. The measures
`(θ, φ)` alone can repeat for ever while the promises tend to zero; `(θ, φ - e)` cannot
(`charged_isRun`). The hypothesis `hδ`: see `charged_debt`. -/
theorem charged_no_cycle {X : Type} {P : FilterParams} {η κ : ℝ} {δ : Meas → ℝ} {D : LSData X}
    {m : ℕ → ℝ} {seq : ℕ → DSt X (Set (ℝ × ℝ))} (h0 : DebtInit P D (seq 0))
    (hrun : ∀ k, ChargedStep P η κ δ D (m k) (seq k) (seq (k + 1))) (hη : 0 < η) {Δ : ℝ}
    (hδ : ∀ k, 0 ≤ δ (D.meas (seq k).x) ∧ δ (D.meas (seq k).x) ≤ Δ)
    (hL4 : ∀ k, (D.meas (seq k).x).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K,
      (D.meas (seq (k + p)).x).pair = (D.meas (seq k).x).pair ∧ m (k + p) = m k := by
  have he := charged_debt h0 hrun hδ
  have hself : ∀ (cur : Meas) (e : ℝ), 0 ≤ e → 0 < cur.θ →
      cur.pair ∈ P.openRegion (owing cur e) := fun cur e h1 h2 =>
    P.upClosed_openRegion _ _ (P.self_mem_openRegion (owing cur e) h2) _ le_rfl
      (by show cur.φ - e ≤ cur.φ; linarith)
  refine no_cycle_core (pr := fun k => (D.meas (seq k).x).pair)
    (R := fun k => (D.meas (seq k).x).φ - (seq k).e) (s := fun k => (seq k).s) hη
    (fun k => ?_) (fun k => (charged_T1 h0 hrun (k + 1)).2 k (Nat.le_succ k)) (fun k => ?_)
    (fun k => by show (D.meas (seq k).x).φ - Δ ≤ _; linarith [(he k).2])
  · have h := hrun k
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h
    cases h with
    | f _ _ _ hm => exact hm
    | h _ _ _ hm => exact hm
    | restore _ _ _ hm => exact hm
  · have h := hrun k
    have h4 := hL4 k
    have h5 := (he k).1
    generalize seq (k + 1) = st' at h ⊢
    generalize m k = mk at h ⊢
    cases h with
    | f _ α _ _ hsw _ => exact Or.inr ⟨by linarith [hsw.1], owed_le_next _ _ _ _ _⟩
    | h _ α hα _ hsw _ =>
      exact Or.inl (Or.inr (hself _ _ h5 (theta_pos_of_h P hα (fun h => h4 h α hα) hsw)))
    | restore _ _ hθ => exact Or.inl (Or.inr (hself _ _ h5 hθ))

/-! ## `θ → 0` fails when the filter is not charged

Period four in `φ`: `B` (`θ = b`, `φ = 0`) →f, by the slack, up to `A` (`θ` small, `φ = γ_φ θ`)
→h, by (18a), to `A'` (`φ` higher) →f, with a real decrease that pays any debt, to `A''`
(`φ = γ_φ θ`) →h, by (18b), back to `B`. The values of `θ` at `A`, `A'`, `A''` tend to zero, so
the filter never blocks `B`. -/

section Uncharged

/-- `c (1 - γ_θ)^j`. -/
private noncomputable def lad (P : FilterParams) (c : ℝ) (j : ℕ) : ℝ := c * (1 - P.γθ) ^ j

/-- `θ` along the run; `b` is the level that is reached for ever. -/
private noncomputable def uTh (P : FilterParams) (b c : ℝ) (k : ℕ) : ℝ :=
  if k % 4 = 0 then b else lad P c (2 * (k / 4) + if k % 4 = 1 then 0 else 1)

private noncomputable def uPh (P : FilterParams) (b c d : ℝ) (k : ℕ) : ℝ :=
  if k % 4 = 0 then 0 else P.γφ * uTh P b c k + if k % 4 = 2 then 2 * d else 0

private theorem lad_pos (P : FilterParams) {c : ℝ} (hc : 0 < c) (j : ℕ) : 0 < lad P c j :=
  mul_pos hc (pow_pos (by linarith [P.hγθ1]) j)

private theorem lad_succ (P : FilterParams) (c : ℝ) (j : ℕ) :
    lad P c (j + 1) = (1 - P.γθ) * lad P c j := by unfold lad; ring

private theorem lad_anti (P : FilterParams) {c : ℝ} (hc : 0 < c) {i j : ℕ} (h : i ≤ j) :
    lad P c j ≤ lad P c i :=
  mul_le_mul_of_nonneg_left
    (pow_le_pow_of_le_one (by linarith [P.hγθ1]) (by linarith [P.hγθ0]) h) hc.le

private theorem uTh_pos (P : FilterParams) {b c : ℝ} (hb : 0 < b) (hc : 0 < c) (k : ℕ) :
    0 < uTh P b c k := by
  unfold uTh; split_ifs
  · exact hb
  · exact lad_pos P hc _
  · exact lad_pos P hc _

/-- Points `0, 1, 2, …`; the full step goes from `k` to `k + 1`; linear model with slope `-κ d` at
the even points and the largest descent for which (9) fails at the odd points. -/
private noncomputable def uLS (P : FilterParams) (κ b c d : ℝ) (hb : 0 < b) (hc : 0 < c) :
    LSData ℕ where
  meas k := ⟨uTh P b c k, uPh P b c d k, (uTh_pos P hb hc k).le⟩
  trial k _ := k + 1
  model k α := α * -(if k % 2 = 0 then κ * d else (P.δ * uTh P b c k ^ P.sθ) ^ (P.sφ)⁻¹)

/-- **RULE-LEVEL. With the debt but without the charge, `θ → 0` fails**, whatever remains of the
debt after a filter update (`u` anything between zero and the old debt: forgiven, kept, or
forgiven only when `φ` fell). For all filter constants, every slack `d > 0` and `η κ < 1` there
are line-search data with a linear model of bounded, negative slope and a run from `F_0` by full
steps on which `φ` stays between `0` and a bound, while `θ` returns to one positive level at every
fourth iterate. The exact test excludes this (`WB_theorem1`). The slack is a constant here, not
`10 ε |φ|`. The data are abstract: no smooth problem with these values is given, and the steps back
to the level hold (18b), and miss (9), with equality. The gate `θ ≤ θ_min` is not modelled. -/
theorem uncharged_theta_not_tendsto (P : FilterParams) (hP : 0 < P.θmax) {η κ d : ℝ}
    (hκ : 0 < κ) (hηκ : η * κ < 1) (hd : 0 < d) (u : Meas → Meas → ℝ → ℝ)
    (hu : ∀ c t e, 0 ≤ e → 0 ≤ u c t e ∧ u c t e ≤ e) :
    ∃ (D : LSData ℕ) (s : ℕ → ℝ) (m : ℕ → ℝ) (seq : ℕ → DSt ℕ (Set (ℝ × ℝ))) (b M : ℝ),
      0 < b ∧ DebtInit P D (seq 0) ∧
      (∀ k, DebtStep (P.strategy P.openRegion) η κ (fun _ => d) D u (m k) (seq k)
        (seq (k + 1))) ∧
      D.Linear s ∧ (∀ k, s k < 0 ∧ |s k| ≤ M) ∧
      (∀ k, 0 ≤ (D.meas (seq k).x).φ ∧ (D.meas (seq k).x).φ ≤ M) ∧
      (∀ i, (D.meas (seq (4 * i)).x).θ = b) ∧
      ¬ Tendsto (fun k => (D.meas (seq k).x).θ) atTop (𝓝 0) := by
  have hsθ : 0 < P.sθ := by linarith [P.hsθ]
  have hsφ : 0 < P.sφ := by linarith [P.hsφ]
  have hq0 : 0 < 1 - P.γθ := by linarith [P.hγθ1]
  have hκd : 0 < κ * d := mul_pos hκ hd
  -- the level `b`: small enough for the switching condition with promise `κ d`
  obtain ⟨b, hb, hbθ, hbs⟩ : ∃ b, 0 < b ∧ b < P.θmax ∧ P.δ * b ^ P.sθ < (κ * d) ^ P.sφ := by
    have hT : Tendsto (fun x : ℝ => P.δ * x ^ P.sθ) (𝓝[>] 0) (𝓝 (P.δ * 0 ^ P.sθ)) :=
      (((Real.continuousAt_rpow_const 0 P.sθ (Or.inr hsθ.le)).tendsto.const_mul P.δ)).mono_left
        nhdsWithin_le_nhds
    rw [Real.zero_rpow hsθ.ne', mul_zero] at hT
    have h1 := hT.eventually (gt_mem_nhds (Real.rpow_pos_of_pos hκd P.sφ))
    have h2 : ∀ᶠ x in 𝓝[>] (0 : ℝ), x < P.θmax :=
      nhdsWithin_le_nhds (gt_mem_nhds hP)
    obtain ⟨x, hx⟩ := (h1.and (h2.and self_mem_nhdsWithin)).exists
    exact ⟨x, hx.2.2, hx.2.1, hx.1⟩
  -- the start `c` of the decreasing levels
  obtain ⟨c, hc, hcb, hcd⟩ : ∃ c, 0 < c ∧ c ≤ b ∧ P.γφ * c ≤ d * (1 - η * κ) := by
    have h1 : 0 < d * (1 - η * κ) := mul_pos hd (by linarith)
    refine ⟨min b (d * (1 - η * κ) / P.γφ), lt_min hb (div_pos h1 P.hγφ0), min_le_left _ _, ?_⟩
    rw [mul_comm, ← le_div_iff₀ P.hγφ0]; exact min_le_right _ _
  set D := uLS P κ b c d hb hc with hD
  set th := uTh P b c with hth
  set ph := uPh P b c d with hph
  set sl : ℕ → ℝ := fun k => if k % 2 = 0 then κ * d else (P.δ * th k ^ P.sθ) ^ (P.sφ)⁻¹ with hsl
  have hthpos : ∀ k, 0 < th k := uTh_pos P hb hc
  have hthb : ∀ k, th k ≤ b := by
    intro k
    have h1 : ∀ j, lad P c j ≤ b := fun j =>
      (lad_anti P hc (Nat.zero_le j)).trans (by simpa [lad] using hcb)
    show uTh P b c k ≤ b
    unfold uTh; split_ifs
    · exact le_rfl
    · exact h1 _
    · exact h1 _
  have hslpos : ∀ k, 0 < sl k := by
    intro k
    show 0 < if k % 2 = 0 then κ * d else _
    split_ifs
    · exact hκd
    · exact Real.rpow_pos_of_pos (mul_pos P.hδ (Real.rpow_pos_of_pos (hthpos k) _)) _
  have hmeas : ∀ k, D.meas k = ⟨th k, ph k, (hthpos k).le⟩ := fun k => rfl
  have hmodel : ∀ k α, D.model k α = α * -sl k := fun k α => rfl
  -- the values, by position in the period
  have t0 : ∀ i, th (4 * i) = b := fun i => by
    show uTh P b c (4 * i) = b
    unfold uTh; rw [ite_eq_left (by omega)]
  have t1 : ∀ i, th (4 * i + 1) = lad P c (2 * i) := fun i => by
    show uTh P b c (4 * i + 1) = _
    unfold uTh
    rw [ite_eq_right (by omega), ite_eq_left (by omega), show (4 * i + 1) / 4 = i by omega]
    rfl
  have t2 : ∀ i, th (4 * i + 2) = lad P c (2 * i + 1) := fun i => by
    show uTh P b c (4 * i + 2) = _
    unfold uTh
    rw [ite_eq_right (by omega), ite_eq_right (by omega), show (4 * i + 2) / 4 = i by omega]
  have t3 : ∀ i, th (4 * i + 3) = lad P c (2 * i + 1) := fun i => by
    show uTh P b c (4 * i + 3) = _
    unfold uTh
    rw [ite_eq_right (by omega), ite_eq_right (by omega), show (4 * i + 3) / 4 = i by omega]
  have p0 : ∀ i, ph (4 * i) = 0 := fun i => by
    show uPh P b c d (4 * i) = 0
    unfold uPh; rw [ite_eq_left (by omega)]
  have p1 : ∀ i, ph (4 * i + 1) = P.γφ * th (4 * i + 1) := fun i => by
    show uPh P b c d (4 * i + 1) = _
    unfold uPh; rw [ite_eq_right (by omega), ite_eq_right (by omega), add_zero]
  have p2 : ∀ i, ph (4 * i + 2) = P.γφ * th (4 * i + 2) + 2 * d := fun i => by
    show uPh P b c d (4 * i + 2) = _
    unfold uPh; rw [ite_eq_right (by omega), ite_eq_left (by omega)]
  have p3 : ∀ i, ph (4 * i + 3) = P.γφ * th (4 * i + 3) := fun i => by
    show uPh P b c d (4 * i + 3) = _
    unfold uPh; rw [ite_eq_right (by omega), ite_eq_right (by omega), add_zero]
  -- the run
  let nxt : ℕ → Set (ℝ × ℝ) × ℝ → Set (ℝ × ℝ) × ℝ := fun k z =>
    if k % 2 = 0 then (z.1, debtNext η (ph k) (ph (k + 1)) (sl k) z.2)
    else (z.1 ∪ P.openRegion (D.meas k), u (D.meas k) (D.meas (k + 1)) z.2)
  let z : ℕ → Set (ℝ × ℝ) × ℝ := fun k => Nat.rec (P.F0, 0) (fun k y => nxt k y) k
  have hz : ∀ k, z (k + 1) = nxt k (z k) := fun _ => rfl
  have zev : ∀ k, k % 2 = 0 →
      z (k + 1) = ((z k).1, debtNext η (ph k) (ph (k + 1)) (sl k) (z k).2) := fun k hk => by
    rw [hz]; exact ite_eq_left hk
  have zod : ∀ k, ¬ k % 2 = 0 → z (k + 1) =
      ((z k).1 ∪ P.openRegion (D.meas k), u (D.meas k) (D.meas (k + 1)) (z k).2) := fun k hk => by
    rw [hz]; exact ite_eq_right hk
  let U : ℕ → Set (ℝ × ℝ) := fun j => P.F0 ∪ {p | lad P c j < p.1 ∧ 0 < p.2}
  have hUmono : ∀ i j, i ≤ j → U i ⊆ U j := fun i j h => Set.union_subset_union_right _
    (fun p hp => ⟨(lad_anti P hc h).trans_lt hp.1, hp.2⟩)
  -- a point is outside `U j` if its `θ` is at most the level `j`, or its `φ` is zero
  have hout : ∀ j k, (th k ≤ lad P c j ∨ ph k = 0) → (D.meas k).pair ∉ U j := by
    rintro j k h (hin | hin)
    · exact absurd ((hthb k).trans_lt hbθ) (not_lt.mpr hin)
    · rcases h with h | h
      · exact absurd hin.1 (not_lt.mpr h)
      · exact absurd hin.2 (by show ¬ 0 < ph k; rw [h]; exact lt_irrefl 0)
  -- the region added at an odd point
  have hreg : ∀ k j, th k = lad P c j → ph k = P.γφ * th k →
      P.openRegion (D.meas k) ⊆ U (j + 1) := by
    intro k j h1 h2 p hp
    have h3 : (1 - P.γθ) * th k < p.1 := hp.1
    have h4 : ph k - P.γφ * th k < p.2 := hp.2
    rw [h1, ← lad_succ] at h3
    rw [h2, sub_self] at h4
    exact Or.inr ⟨h3, h4⟩
  have hηκd : η * (κ * d) = d * (η * κ) := by ring
  have slev : ∀ k, k % 2 = 0 → sl k = κ * d := fun k hk => ite_eq_left hk
  have hper : ∀ i, (z (4 * i)).1 ⊆ U (2 * i) ∧ (z (4 * i)).2 = 0 ∧
      (z (4 * i + 1)).1 ⊆ U (2 * i) ∧ (0 ≤ (z (4 * i + 1)).2 ∧ (z (4 * i + 1)).2 ≤ d) ∧
      (z (4 * i + 2)).1 ⊆ U (2 * i + 1) ∧ (0 ≤ (z (4 * i + 2)).2 ∧ (z (4 * i + 2)).2 ≤ d) ∧
      (z (4 * i + 3)).1 ⊆ U (2 * i + 1) ∧ (z (4 * i + 3)).2 = 0 := by
    have hone : ∀ i, (z (4 * i)).1 ⊆ U (2 * i) → (z (4 * i)).2 = 0 →
      (z (4 * i + 1)).1 ⊆ U (2 * i) ∧ (0 ≤ (z (4 * i + 1)).2 ∧ (z (4 * i + 1)).2 ≤ d) ∧
      (z (4 * i + 2)).1 ⊆ U (2 * i + 1) ∧ (0 ≤ (z (4 * i + 2)).2 ∧ (z (4 * i + 2)).2 ≤ d) ∧
      (z (4 * i + 3)).1 ⊆ U (2 * i + 1) ∧ (z (4 * i + 3)).2 = 0 := by
      intro i h1 h2
      have e1 := zev (4 * i) (by omega)
      have e2 := zod (4 * i + 1) (by omega)
      have e3 := zev (4 * i + 2) (by omega)
      have a1 : (z (4 * i + 1)).1 ⊆ U (2 * i) := by rw [e1]; exact h1
      have a2 : 0 ≤ (z (4 * i + 1)).2 ∧ (z (4 * i + 1)).2 ≤ d := by
        rw [e1]
        refine ⟨le_max_left _ _, max_le hd.le ?_⟩
        unfold owed
        rw [h2, p0, p1, t1, slev _ (by omega), hηκd]
        have := mul_le_mul_of_nonneg_left (lad_anti P hc (Nat.zero_le (2 * i))) P.hγφ0.le
        have h3 : lad P c 0 = c := by simp [lad]
        rw [h3] at this
        linarith
      have a3 : (z (4 * i + 2)).1 ⊆ U (2 * i + 1) := by
        rw [e2]
        exact Set.union_subset (a1.trans (hUmono _ _ (Nat.le_succ _)))
          (hreg _ _ (t1 i) (p1 i))
      have a4 : 0 ≤ (z (4 * i + 2)).2 ∧ (z (4 * i + 2)).2 ≤ d := by
        rw [e2]; exact ⟨(hu _ _ _ a2.1).1, (hu _ _ _ a2.1).2.trans a2.2⟩
      refine ⟨a1, a2, a3, a4, by rw [e3]; exact a3, ?_⟩
      rw [e3]
      refine max_eq_left ?_
      unfold owed
      rw [p2, show 4 * i + 2 + 1 = 4 * i + 3 by ring, p3, t2, t3, slev _ (by omega), hηκd]
      have := mul_lt_mul_of_pos_left hηκ hd
      linarith [a4.2]
    intro i
    induction i with
    | zero =>
      have h1 : (z (4 * 0)).1 ⊆ U (2 * 0) := Set.subset_union_left
      exact ⟨h1, rfl, hone 0 h1 rfl⟩
    | succ i ih =>
      have e4 := zod (4 * i + 3) (by omega)
      have h1 : (z (4 * (i + 1))).1 ⊆ U (2 * (i + 1)) := by
        rw [show 4 * (i + 1) = 4 * i + 3 + 1 by ring, e4]
        exact Set.union_subset (ih.2.2.2.2.2.2.1.trans (hUmono _ _ (by omega)))
          (hreg _ _ (t3 i) (p3 i))
      have h2 : (z (4 * (i + 1))).2 = 0 := by
        rw [show 4 * (i + 1) = 4 * i + 3 + 1 by ring, e4]
        have h3 := hu (D.meas (4 * i + 3)) (D.meas (4 * i + 3 + 1)) _
          ih.2.2.2.2.2.2.2.ge
        exact le_antisymm (h3.2.trans ih.2.2.2.2.2.2.2.le) h3.1
      exact ⟨h1, h2, hone _ h1 h2⟩
  -- switching at even points, no switching at odd points
  have hswev : ∀ k, k % 2 = 0 → P.switching (D.meas k) (D.model k 1) 1 := by
    intro k hk
    have h1 : D.model k 1 = -(κ * d) := by rw [hmodel, slev k hk, one_mul]
    rw [h1]
    refine ⟨by linarith, ?_⟩
    rw [Real.one_rpow, mul_one, neg_neg]
    exact (mul_le_mul_of_nonneg_left (Real.rpow_le_rpow (hthpos k).le (hthb k) hsθ.le)
      P.hδ.le).trans_lt hbs
  have hswod : ∀ k, ¬ k % 2 = 0 → ¬ P.switching (D.meas k) (D.model k 1) 1 := by
    rintro k hk ⟨-, h⟩
    have h1 : sl k = (P.δ * th k ^ P.sθ) ^ (P.sφ)⁻¹ := ite_eq_right hk
    rw [hmodel, one_mul, neg_neg, Real.one_rpow, mul_one, h1,
      Real.rpow_inv_rpow (mul_pos P.hδ (Real.rpow_pos_of_pos (hthpos k) _)).le hsφ.ne'] at h
    exact lt_irrefl _ h
  have hm1 : ∀ k, -D.model k 1 = sl k := fun k => by rw [hmodel]; ring
  let seq : ℕ → DSt ℕ (Set (ℝ × ℝ)) := fun k => ⟨k, (z k).1, (z k).2⟩
  -- the two kinds of step
  have hF : ∀ k, k % 2 = 0 → (D.meas (k + 1)).pair ∉ (z k).1 →
      owed η (ph k) (ph (k + 1)) (sl k) (z k).2 ≤ d →
      DebtStep (P.strategy P.openRegion) η κ (fun _ => d) D u (sl k) (seq k) (seq (k + 1)) := by
    intro k hk hmem ho
    have h1 := DebtStep.f (σ := P.strategy P.openRegion) (η := η) (κ := κ) (δ := fun _ => d)
      (D := D) (u := u) (seq k) 1 one_pos hmem (hswev k hk) (by
        show carryAccept η κ d (ph k) (ph (k + 1)) (-D.model k 1) (z k).2
        rw [hm1]; unfold carryAccept
        rw [ite_eq_left (slev k hk).le]; exact ho)
    have h2 : -D.model (seq k).x 1 = sl k := hm1 k
    rw [h2] at h1
    have h3 : seq (k + 1) = ⟨k + 1, (z k).1, debtNext η (ph k) (ph (k + 1)) (sl k) (z k).2⟩ := by
      show (⟨k + 1, (z (k + 1)).1, (z (k + 1)).2⟩ : DSt ℕ (Set (ℝ × ℝ))) = _
      rw [zev k hk]
    rw [h3]; exact h1
  have hH : ∀ k, ¬ k % 2 = 0 → (D.meas (k + 1)).pair ∉ (z k).1 →
      P.suffRed (D.meas k) (D.meas (k + 1)) →
      DebtStep (P.strategy P.openRegion) η κ (fun _ => d) D u (sl k) (seq k) (seq (k + 1)) := by
    intro k hk hmem hp
    have h1 := DebtStep.h (σ := P.strategy P.openRegion) (η := η) (κ := κ) (δ := fun _ => d)
      (D := D) (u := u) (seq k) 1 one_pos hmem (hswod k hk) hp
    have h2 : -D.model (seq k).x 1 = sl k := hm1 k
    rw [h2] at h1
    have h3 : seq (k + 1) = ⟨k + 1, (z k).1 ∪ P.openRegion (D.meas k),
        u (D.meas k) (D.meas (k + 1)) (z k).2⟩ := by
      show (⟨k + 1, (z (k + 1)).1, (z (k + 1)).2⟩ : DSt ℕ (Set (ℝ × ℝ))) = _
      rw [zod k hk]
    rw [h3]; exact h1
  have hrun : ∀ k, DebtStep (P.strategy P.openRegion) η κ (fun _ => d) D u (sl k) (seq k)
      (seq (k + 1)) := by
    intro k
    obtain ⟨i, hi⟩ : ∃ i, k = 4 * i ∨ k = 4 * i + 1 ∨ k = 4 * i + 2 ∨ k = 4 * i + 3 :=
      ⟨k / 4, by omega⟩
    obtain ⟨b0, c0, b1, c1, b2, c2, b3, c3⟩ := hper i
    rcases hi with rfl | rfl | rfl | rfl
    · refine hF _ (by omega) (fun h => hout (2 * i) _ (Or.inl (t1 i).le) (b0 h)) ?_
      have h1 := c1.2
      rw [zev _ (by omega)] at h1
      exact (le_max_right _ _).trans h1
    · refine hH _ (by omega) (fun h => hout (2 * i) (4 * i + 2) (Or.inl ?_) (b1 h)) (Or.inl ?_)
      · rw [t2]; exact lad_anti P hc (Nat.le_succ _)
      · show th (4 * i + 2) ≤ (1 - P.γθ) * th (4 * i + 1)
        rw [t1, t2, lad_succ]
    · refine hF _ (by omega) (fun h => hout (2 * i + 1) (4 * i + 3) (Or.inl (t3 i).le) (b2 h)) ?_
      have h1 := c3
      rw [zev (4 * i + 2) (by omega)] at h1
      exact ((le_max_right _ _).trans h1.le).trans hd.le
    · refine hH _ (by omega) (fun h => hout (2 * i + 1) (4 * (i + 1)) (Or.inr (p0 _)) (b3 h))
        (Or.inr ?_)
      show ph (4 * (i + 1)) ≤ ph (4 * i + 3) - P.γφ * th (4 * i + 3)
      rw [p0, p3, sub_self]
  have hlev : ∀ i, (D.meas (seq (4 * i)).x).θ = b := t0
  refine ⟨D, fun k => -sl k, sl, seq, b, max (κ * d) ((P.δ * b ^ P.sθ) ^ (P.sφ)⁻¹) + (b + 2 * d),
    hb, ⟨rfl, ?_, rfl⟩, hrun, hmodel, fun k => ⟨by linarith [hslpos k], ?_⟩, fun k => ⟨?_, ?_⟩,
    hlev, fun hT => ?_⟩
  · show th 0 < P.θmax
    exact (hthb 0).trans_lt hbθ
  · rw [abs_neg, abs_of_pos (hslpos k)]
    have h1 : sl k ≤ max (κ * d) ((P.δ * b ^ P.sθ) ^ (P.sφ)⁻¹) := by
      show (if k % 2 = 0 then κ * d else _) ≤ _
      split_ifs
      · exact le_max_left _ _
      · refine le_trans (Real.rpow_le_rpow (mul_pos P.hδ (Real.rpow_pos_of_pos (hthpos k) _)).le
          (mul_le_mul_of_nonneg_left (Real.rpow_le_rpow (hthpos k).le (hthb k) hsθ.le) P.hδ.le)
          (inv_pos.mpr hsφ).le) (le_max_right _ _)
    linarith
  · show 0 ≤ uPh P b c d k
    have h1 := mul_pos P.hγφ0 (hthpos k)
    unfold uPh; split_ifs
    · exact le_rfl
    · have : 0 < P.γφ * uTh P b c k := h1
      linarith
    · have : 0 < P.γφ * uTh P b c k := h1
      linarith
  · show uPh P b c d k ≤ _
    have h0 : 0 < max (κ * d) ((P.δ * b ^ P.sθ) ^ (P.sφ)⁻¹) := lt_max_of_lt_left hκd
    have h1 : P.γφ * uTh P b c k ≤ b := by
      have h2 : uTh P b c k ≤ b := hthb k
      have h3 : 0 < uTh P b c k := hthpos k
      nlinarith [P.hγφ1, P.hγφ0]
    unfold uPh; split_ifs <;> linarith
  · have h1 : Tendsto (fun i : ℕ => 4 * i) atTop atTop :=
      tendsto_atTop_mono (fun i => by show i ≤ 4 * i; omega) tendsto_id
    have h2 := hT.comp h1
    have h3 : (fun k => (D.meas (seq k).x).θ) ∘ (fun i : ℕ => 4 * i) = fun _ => b :=
      funext hlev
    rw [h3] at h2
    exact hb.ne (tendsto_nhds_unique h2 tendsto_const_nhds)

end Uncharged

end LsSlack

end GlobalizationProofs
