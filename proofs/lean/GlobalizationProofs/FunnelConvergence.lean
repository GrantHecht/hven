import GlobalizationProofs.FunnelRate
import GlobalizationProofs.FunnelSeq
import GlobalizationProofs.Filter

/-!
# G2 / G3: feasibility convergence of funnel line searches, published and as hven ships them

**What KLV24 proves (Theorem 1, §4.1).** Read verbatim from arXiv:2409.09208v1: "Assume that the
algorithm does not terminate finitely at a KKT point, and consider sequences {τ(k)}, {h(k)}, and
{f(k)} such that h(k) ≥ 0, f(k) is bounded below and h(k+n) ≤ βτ(k) for all k, n ∈ N. [...] It
holds either that (16) [h-type] or that (17) [f-type: τ(k+1) = τ(k), f(k) − f(k+1) ≥ σδ(h(k))²].
In both cases, it follows that h(k) → 0." Its proof is the two-case argument formalized in
`FunnelSeq`. Assumptions used: Assumption 1 only for "f bounded below"; well-definedness (the
inner loop terminates; for the line search "because we switch to a restoration phase once α <
α_min") is assumed, not proved, for the line-search variant.

**Three precise remarks on the printed statement** (findings; see the README):
1. The standing hypothesis `h(k+n) ≤ βτ(k)` for all `k, n` is NOT a property of the algorithm's
   runs: an f-type step only requires `h ≤ τ` (KLV24 (8)), so `h(k+1) ∈ (βτ(k), τ(k)]` is
   allowed. The proof needs only `h(k) ≤ τ(k)` (the funnel invariant, `F1_funnel_invariant`), and
   that is what the theorems here assume. A defect in applicability: the printed conditional
   theorem is not false, but its hypothesis can fail on legitimate runs, so it does not apply to
   them as stated.
2. In Algorithm 2 (10) and (11) read the same `Δm_f(d)`, and (17) follows directly. The
   ambiguity is confined to the LINE-SEARCH reading (model scaling along `α`): (17)'s
   `f(k) − f(k+1) ≥ σδ(h(k))²` follows from (10)+(11) when both read the predicted reduction of the
   SAME trial step. The proof's line-search remark (`Δf ≥ ασΔm_f(d) >
   α_min σΔm_f(d)`) reads (10) at the full step `d` and needs every accepted f-type `α ≥ α_min >
   0`. The reading formalized here (switching at the trial step `αd`, as Uno's
   `SwitchingMethod::switching_condition` does at commit a51dab43 with exponent 1) needs no
   `α_min`. It needs no linearity either: `klv_cert` reads one model value, so it holds for
   KLV24's quadratic (5b)/(6b) model (`LSData.Quadratic`) as for a linear one. The full-step
   reading, with a linear model and `α ≥ α_min`, is `FullStep.full_step_cert` and
   `FullStep.full_step_run`; `wb_cert_alphaMin` reads the trial step.
3. The restoration phase is outside (16)/(17): restoration iterates are accepted on an Armijo
   condition on `h` and may increase `f`. The theorem therefore concerns the optimality-phase
   sequence with each restoration phase collapsed into one step whose exit satisfies (16)
   (KLV24 Algorithm 2's exit test makes it one: `FunnelParams.klvExit`), and an infinite
   restoration phase is Theorem 2's outcome 1, not covered by Theorem 1. The `RefStep.restore`
   oracle encodes exactly this collapse.

Everything below is stated for the over-approximating relation `RefStep` (any accepted `α > 0`),
so it holds a fortiori for the published algorithm's runs. -/

namespace GlobalizationProofs

open Filter Topology

namespace FunnelParams

variable (P : FunnelParams)

/-- The funnel strategy with an arbitrary switching condition `sw` (KLV24 (10), or the W&B05 (9)
form hven's IPM funnel inherits from its filter skeleton). `strategy upd` is the case
`sw = P.switching` (`strategy_eq`). -/
def strategyS (sw : Meas → ℝ → ℝ → Prop) (upd : ℝ → Meas → Meas → ℝ) : Strategy ℝ where
  member τ m := m.θ ≤ τ
  switching := sw
  hProgress τ _ t := t.θ ≤ P.β * τ
  hUpdate := upd
  le τ τ' := τ' ≤ τ

theorem strategy_eq (upd : ℝ → Meas → Meas → ℝ) : P.strategy upd = P.strategyS P.switching upd :=
  rfl

/-- Lawfulness does not depend on the switching condition. -/
theorem strategyS_lawful (sw : Meas → ℝ → ℝ → Prop) (upd : ℝ → Meas → Meas → ℝ)
    (hL : (P.strategy upd).Lawful) : (P.strategyS sw upd).Lawful where
  le_refl := hL.le_refl
  le_trans := hL.le_trans
  member_anti := hL.member_anti
  update_le := hL.update_le
  update_member := hL.update_member

/-- **The f-type certificate of KLV24 (17)** from (10) + (11) at the same trial step:
`f_k − f(x̂) ≥ σδ h_k²` (σ is the shared Armijo constant `η`). -/
theorem klv_cert {η : ℝ} (hη : 0 < η) (cur t : Meas) (m α : ℝ) (hsw : P.switching cur m α)
    (harm : armijo η cur t m) : η * P.δ * cur.θ ^ (2 : ℝ) ≤ cur.φ - t.φ := by
  rw [Real.rpow_two]
  have h1 : P.δ * cur.θ ^ 2 ≤ -m := hsw
  unfold armijo at harm
  nlinarith [mul_le_mul_of_nonneg_left h1 hη.le]

end FunnelParams

/-- **The f-type certificate under the W&B05 (9) switching form (IPM audit C.9a, bounded-slope
form).** If the model slope is bounded, `|gᵀd| ≤ M` (W&B05 Lemma 1's consequence of Assumptions
G; for hven's Lagrangian model it needs a bound on the true objective slope AND bounded
multipliers, `T4_lemma1`), an f-type step
(switching (9) at `α > 0` plus Armijo) decreases the merit function by at least
`η δ M^{1−s_f} θ_k^{s_θ}`. Proof: `α^{1−s_f}(−m)^{s_f} = (−m)·(−m/α)^{s_f−1} ≤ (−m) M^{s_f−1}`. -/
theorem wb_cert (Q : FilterParams) {η M : ℝ} (hη : 0 < η) (hM : 0 < M) (cur t : Meas) {α s : ℝ}
    (hα : 0 < α) (hs : |s| ≤ M) (hsw : Q.switching cur (α * s) α)
    (harm : armijo η cur t (α * s)) :
    η * Q.δ / M ^ (Q.sφ - 1) * cur.θ ^ Q.sθ ≤ cur.φ - t.φ := by
  obtain ⟨hneg, hgt⟩ := hsw
  have hupos : 0 < -(α * s) := by linarith
  have hsneg : -s ≤ M := le_trans (neg_le_abs s) hs
  have hratio : -(α * s) / α ≤ M := by rw [div_le_iff₀ hα]; nlinarith
  have hrpos : 0 < -(α * s) / α := div_pos hupos hα
  have he : 0 ≤ Q.sφ - 1 := by linarith [Q.hsφ]
  have hαp : 0 < α ^ (Q.sφ - 1) := Real.rpow_pos_of_pos hα _
  have hMp : 0 < M ^ (Q.sφ - 1) := Real.rpow_pos_of_pos hM _
  have hs0 : s ≠ 0 := by rintro rfl; simp at hneg
  have hu1 : (-(α * s)) ^ (Q.sφ - 1) = (-(α * s)) ^ Q.sφ / (-(α * s)) :=
    Real.rpow_sub_one hupos.ne' _
  have key : (-(α * s)) ^ Q.sφ * α ^ (1 - Q.sφ) = -(α * s) * (-(α * s) / α) ^ (Q.sφ - 1) := by
    rw [Real.div_rpow hupos.le hα.le, hu1, show (1 - Q.sφ) = -(Q.sφ - 1) by ring,
      Real.rpow_neg hα.le]
    field_simp
  have hbound : (-(α * s)) ^ Q.sφ * α ^ (1 - Q.sφ) ≤ -(α * s) * M ^ (Q.sφ - 1) := by
    rw [key]
    exact mul_le_mul_of_nonneg_left (Real.rpow_le_rpow hrpos.le hratio he) hupos.le
  have h1 : Q.δ * cur.θ ^ Q.sθ / M ^ (Q.sφ - 1) ≤ -(α * s) := by
    rw [div_le_iff₀ hMp]; linarith
  unfold armijo at harm
  calc η * Q.δ / M ^ (Q.sφ - 1) * cur.θ ^ Q.sθ
      = η * (Q.δ * cur.θ ^ Q.sθ / M ^ (Q.sφ - 1)) := by ring
    _ ≤ η * -(α * s) := mul_le_mul_of_nonneg_left h1 hη.le
    _ ≤ cur.φ - t.φ := by linarith

/-- **IPM audit C.9a, α_min form.** Under the W&B05 (9) switching form, an f-type step whose step
size is at least a positive floor, `α ≥ α_min > 0` (KLV24 Algorithm 4 accepts no smaller step),
decreases the merit function by at least `η (δ α_min^{s_f−1})^{1/s_f} θ_k^{s_θ/s_f}` — the
audit's `η_φ δ^{1/s_φ} α_min^{(s_φ−1)/s_φ} θ^{s_θ/s_φ}`. No slope bound is needed. -/
theorem wb_cert_alphaMin (Q : FilterParams) {η αmin : ℝ} (hη : 0 < η) (hαmin : 0 < αmin)
    (cur t : Meas) {α s : ℝ} (hα : αmin ≤ α) (hsw : Q.switching cur (α * s) α)
    (harm : armijo η cur t (α * s)) :
    η * (Q.δ * αmin ^ (Q.sφ - 1)) ^ (1 / Q.sφ) * cur.θ ^ (Q.sθ / Q.sφ) ≤ cur.φ - t.φ := by
  obtain ⟨hneg, hgt⟩ := hsw
  have hα0 : 0 < α := lt_of_lt_of_le hαmin hα
  have hupos : 0 < -(α * s) := by linarith
  have hsφ : 0 < Q.sφ := by linarith [Q.hsφ]
  have he : 0 ≤ Q.sφ - 1 := by linarith [Q.hsφ]
  have hθ := cur.θ_nonneg
  have hαp : 0 < α ^ (Q.sφ - 1) := Real.rpow_pos_of_pos hα0 _
  -- multiply (9) by α^{s_f−1}
  have hinv : α ^ (1 - Q.sφ) * α ^ (Q.sφ - 1) = 1 := by
    rw [← Real.rpow_add hα0]; simp
  have h1 : Q.δ * cur.θ ^ Q.sθ * α ^ (Q.sφ - 1) < (-(α * s)) ^ Q.sφ := by
    have := mul_lt_mul_of_pos_right hgt hαp
    rwa [mul_assoc ((-(α * s)) ^ Q.sφ), hinv, mul_one] at this
  have hmono : αmin ^ (Q.sφ - 1) ≤ α ^ (Q.sφ - 1) := Real.rpow_le_rpow hαmin.le hα he
  have h2 : Q.δ * αmin ^ (Q.sφ - 1) * cur.θ ^ Q.sθ ≤ (-(α * s)) ^ Q.sφ := by
    have := mul_le_mul_of_nonneg_left hmono (mul_nonneg Q.hδ.le (Real.rpow_nonneg hθ Q.sθ))
    nlinarith
  -- take the 1/s_f-th power
  have hA : 0 ≤ Q.δ * αmin ^ (Q.sφ - 1) := mul_nonneg Q.hδ.le (Real.rpow_nonneg hαmin.le _)
  have h3 := Real.rpow_le_rpow (mul_nonneg hA (Real.rpow_nonneg hθ _)) h2
    (le_of_lt (one_div_pos.mpr hsφ))
  rw [Real.mul_rpow hA (Real.rpow_nonneg hθ _), ← Real.rpow_mul hθ, ← Real.rpow_mul hupos.le,
    mul_one_div_cancel hsφ.ne', Real.rpow_one, mul_one_div] at h3
  unfold armijo at harm
  nlinarith [mul_le_mul_of_nonneg_left h3 hη.le]

section Runs

variable {X : Type} (P : FunnelParams) (η : ℝ) (D : LSData X)

/-- The infeasibility, width and objective sequences of a run. -/
def hSeq {S : Type} (seq : ℕ → St X S) : ℕ → ℝ := fun k => (curM D (seq k)).θ
def τSeq (seq : ℕ → St X ℝ) : ℕ → ℝ := fun k => (seq k).s
def fSeq {S : Type} (seq : ℕ → St X S) : ℕ → ℝ := fun k => (curM D (seq k)).φ

/-- Per-step form of KLV24 Theorem 1's dichotomy (16)/(17) for a reference funnel step from a
point inside the funnel, given a contraction bound for the width update and an f-type
certificate for the switching condition. -/
theorem refStep_class {sw : Meas → ℝ → ℝ → Prop} {upd : ℝ → Meas → Meas → ℝ} {ρ c p : ℝ}
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ ρ * τ)
    {st st' : St X ℝ} (hm : (curM D st).θ ≤ st.s)
    (hcert : ∀ α, 0 < α → sw (curM D st) (D.model st.x α) α →
      armijo η (curM D st) (trialM D st α) (D.model st.x α) →
      c * (curM D st).θ ^ p ≤ (curM D st).φ - (trialM D st α).φ)
    (h : RefStep (P.strategyS sw upd) η D st st') :
    st'.s ≤ ρ * st.s ∨ (st'.s ≤ st.s ∧ c * (curM D st).θ ^ p ≤ (curM D st).φ - (curM D st').φ) := by
  cases h with
  | f α hα hf => exact Or.inr ⟨le_rfl, hcert α hα hf.2.1 hf.2.2⟩
  | h α _ hh => exact Or.inl (hcon _ _ _ hm hh.2.2)
  | restore y _ _ hp => exact Or.inl (hcon _ _ _ hm hp)

/-- The f-type certificate along a run, as a hypothesis on each iterate. -/
def RunCert (sw : Meas → ℝ → ℝ → Prop) (c p : ℝ) (seq : ℕ → St X ℝ) : Prop :=
  ∀ k α, 0 < α → sw (curM D (seq k)) (D.model (seq k).x α) α →
    armijo η (curM D (seq k)) (trialM D (seq k) α) (D.model (seq k).x α) →
    c * (curM D (seq k)).θ ^ p ≤ (curM D (seq k)).φ - (trialM D (seq k) α).φ

/-- **Generic funnel feasibility theorem, runs with stays.** For any lawful funnel strategy whose
width update contracts by `ρ < 1` on h-type steps from inside the funnel, and whose switching
condition yields an f-type certificate `c·h^p` along the run: every run whose steps are reference
steps or stays (the shape of the capped line search under a SOUND fallback, `capStep_ref_or_stay`),
started inside the funnel, with the objective bounded below, either has `h_k → 0` or eventually
stops moving (all later steps are stays). -/
theorem funnel_run_feasible_or_stays {sw : Meas → ℝ → ℝ → Prop} {upd : ℝ → Meas → Meas → ℝ}
    (hL : (P.strategyS sw upd).Lawful) {ρ c p L : ℝ} (hρ : ρ < 1) (hc : 0 < c) (hp : 0 < p)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ ρ * τ) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategyS sw upd) η D (seq k) (seq (k + 1)) ∨ seq (k + 1) = seq k)
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∀ k, L ≤ (curM D (seq k)).φ)
    (hcert : RunCert η D sw c p seq) :
    Tendsto (hSeq D seq) atTop (𝓝 0) ∨
      ∃ N, ∀ k ≥ N, SeqStay (hSeq D seq) (τSeq seq) (fSeq D seq) k := by
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | hS
      · exact (refStep_preserves hL ih hR).1
      · rw [hS]; exact ih
  refine funnel_seq_feasible_or_stays (K := 0) (L := L) hρ hc hp
    (fun k _ => ⟨(curM D (seq k)).θ_nonneg, hmem k⟩) (fun k _ => hbdd k) (fun k _ => ?_)
  rcases hstep k with hR | hS
  · exact Or.inl (refStep_class P η D hcon (hmem k) (hcert k) hR)
  · refine Or.inr ⟨?_, ?_, ?_⟩ <;> simp only [hSeq, τSeq, fSeq, hS]

/-- **Generic funnel feasibility theorem (reference runs).** As above, for runs of the reference
relation: `h_k → 0`. -/
theorem funnel_run_feasible {sw : Meas → ℝ → ℝ → Prop} {upd : ℝ → Meas → Meas → ℝ}
    (hL : (P.strategyS sw upd).Lawful) {ρ c p L : ℝ} (hρ : ρ < 1) (hc : 0 < c) (hp : 0 < p)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ ρ * τ) {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategyS sw upd) η D) seq)
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∀ k, L ≤ (curM D (seq k)).φ)
    (hcert : RunCert η D sw c p seq) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  have hmem := refRun_invariant hL hrun h0
  exact funnel_seq_feasible (K := 0) (L := L) hρ hc hp
    (fun k _ => ⟨(curM D (seq k)).θ_nonneg, (hmem k).1⟩) (fun k _ => hbdd k)
    (fun k _ => refStep_class P η D hcon (hmem k).1 (hcert k) (hrun k))

/-- **G2: KLV24 Theorem 1 for the line-search funnel method (Algorithm 4 with Algorithm 2), with
the corrected hypothesis.** Along every run of the reference relation with the published width
update (13) and switching (10), started from `τ_0 = max(τ̄, κ̄h_0)` (9), with `σ = η > 0` and `f`
bounded below along the run (KLV24 Assumption 1): `h(x_k) → 0`. Hypotheses beyond the paper's:
none; the paper's `h(k+n) ≤ βτ(k)` is replaced by the funnel invariant, which is proved
(`F1_funnel_invariant`), not assumed. -/
theorem KLV_theorem1 (hη : 0 < η) {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategy P.klvUpdate) η D) seq) (h0 : FunnelInit P D (seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  exact funnel_run_feasible P η D (P.strategyS_lawful _ _ P.klv_lawful) P.ρ_lt_one
    (mul_pos hη P.hδ) two_pos (fun τ cur t _ hp => P.klv_contract τ cur t hp) hrun
    (funnel_init_member P D h0) hL
    (fun k α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm)

/-- **G3(a): the max-form update (KLV24 (14) / GT10 (2.41), hven IPM's "standard"), reference
runs.** Same conclusion as `KLV_theorem1`. The contraction consumes the funnel invariant
(`max_contract`), which reference runs keep. Verdict: preserved. -/
theorem max_theorem1 (hη : 0 < η) {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategy P.maxUpdate) η D) seq) (h0 : FunnelInit P D (seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hL⟩ := hbdd
  exact funnel_run_feasible P η D (P.strategyS_lawful _ _ P.max_lawful) P.ρ_lt_one
    (mul_pos hη P.hδ) two_pos (fun τ cur t hc hp => P.max_contract τ cur t hc hp) hrun
    (funnel_init_member P D h0) hL
    (fun k α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm)

/-- **G3(a), capped line search under a SOUND fallback** (restoration or stay; `FallbackSound`).
For either width update and any cap `N`: `h(x_k) → 0`, or from some index on the three modelled
measures `h`, `τ`, `f` stay constant (`SeqStay`; this does not say the points or the solver state
stop changing). With hven's commit fallback the premise fails (`F2_commit_not_sound`). -/
theorem cap_theorem1 (upd : ℝ → Meas → Meas → ℝ) (hL : (P.strategy upd).Lawful)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ P.ρ * τ) (hη : 0 < η)
    {N : ℕ} {r : ℝ} (hr : 0 < r) {Fb : St X ℝ → St X ℝ → Prop}
    (hFb : FallbackSound (P.strategy upd) η D Fb) {seq : ℕ → St X ℝ}
    (hrun : IsRun (CapStep (P.strategy upd) η D N r Fb) seq) (h0 : FunnelInit P D (seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) ∨
      ∃ N, ∀ k ≥ N, SeqStay (hSeq D seq) (τSeq seq) (fSeq D seq) k := by
  obtain ⟨L, hLb⟩ := hbdd
  exact funnel_run_feasible_or_stays P η D (P.strategyS_lawful _ _ hL) P.ρ_lt_one
    (mul_pos hη P.hδ) two_pos hcon (fun k => capStep_ref_or_stay hr hFb (hrun k))
    (funnel_init_member P D h0) hLb (fun k α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm)

/-- **G3(b): the W&B05-form switching condition (9) in place of KLV24 (10)** (hven IPM's funnel
inherits it from the shared switching skeleton), either width update with a contraction bound.
Preserved UNDER the extra hypotheses that the model is linear (W&B05 (10), as hven's IPM
`dirderiv` model is) and its slope is bounded along the run, `|g_kᵀd_k| ≤ M` (W&B05 Lemma 1; for
hven's Lagrangian model `T4_lemma1` derives it from a bound on the TRUE objective slope `|∇φᵀd|`
TOGETHER WITH bounded multipliers — bounded multipliers alone control only the `λᵀc` term). The
certificate becomes `η δ M^{1−s_f} h_k^{s_θ}`. A slope bound is sufficient, not the only route: a
positive floor on accepted f-type step sizes also gives a certificate (`wb_cert_alphaMin`), and a
capped ladder `r^j, j < N`, under a sound fallback supplies such a floor (`r^{N−1}`). Without either,
the conclusion fails for the unrestricted relation: `FunnelVariants.wb_unbounded_slope_counterexample`
(a run with `α_k → 0`, which hven's capped ladder cannot produce). -/
theorem wb_theorem1 (Q : FilterParams) (upd : ℝ → Meas → Meas → ℝ)
    (hL : (P.strategy upd).Lawful)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ P.ρ * τ) (hη : 0 < η)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.Linear s) {seq : ℕ → St X ℝ}
    (hrun : IsRun (RefStep (P.strategyS Q.switching upd) η D) seq) (h0 : FunnelInit P D (seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hLb⟩ := hbdd
  exact funnel_run_feasible P η D (P.strategyS_lawful _ _ hL) P.ρ_lt_one
    (div_pos (mul_pos hη Q.hδ) (Real.rpow_pos_of_pos hM _)) (by linarith [Q.hsθ]) hcon hrun
    (funnel_init_member P D h0) hLb
    (fun k α hα hsw harm => wb_cert Q hη hM _ _ hα (hslope k) (by rwa [hlin] at hsw) (by rwa [hlin] at harm))

/-- **G3(c): width wipes (hven IPM's μ-event `reset_bounds`), positive half.** Runs whose steps are
reference steps or WIPES — a wipe may move the width anywhere at most `ω_k` provided the current
point is inside the new funnel (hven re-derives `τ` by (9) from the current `θ`, so membership
holds) — keep `h → 0` provided the wipe bound tends to zero, `ω_k → 0`. With finitely many wipes
the bound is irrelevant. This is a SUFFICIENT condition in the abstract wipe relation, which has
no μ-event trigger, no θ–μ coupling at an event, no μ schedule and a single objective `f`. hven's
wipe value is `max(τ̄, κ̄θ) ≥ τ̄ = 1`; the abstract relation with that floor admits a non-convergent
run (`FunnelVariants.wipe_floor_counterexample`), but whether hven's monitored μ-event schedule
admits such a run is not decided here (see the README's model–code list). -/
theorem wipe_theorem1 (upd : ℝ → Meas → Meas → ℝ) (hL : (P.strategy upd).Lawful)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ P.ρ * τ) (hη : 0 < η)
    {ω : ℕ → ℝ} (hω : Tendsto ω atTop (𝓝 0)) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy upd) η D (seq k) (seq (k + 1)) ∨
      ((curM D (seq (k + 1))).θ ≤ (seq (k + 1)).s ∧ (seq (k + 1)).s ≤ ω k))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  classical
  obtain ⟨L, hLb⟩ := hbdd
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | hW
      · exact (refStep_preserves hL ih hR).1
      · exact hW.1
  refine funnel_seq_feasible_wipes (K := 0) (L := L) (ω := ω) P.ρ_lt_one (mul_pos hη P.hδ)
    two_pos (fun k => ¬ RefStep (P.strategy upd) η D (seq k) (seq (k + 1))) hω
    (fun k _ => ⟨(curM D (seq k)).θ_nonneg, hmem k⟩) (fun k _ => hLb k) ?_ ?_
  · intro k _ hW; exact ((hstep k).resolve_left hW).2
  · intro k _ hR
    push Not at hR
    exact refStep_class P η D (sw := P.switching) hcon (hmem k)
      (fun α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm) hR

/-- The published update keeps every accepted point inside the new funnel even from a current
point outside it (so one ordinary step after a widening resume restores the invariant). -/
theorem klv_refStep_member {sw : Meas → ℝ → ℝ → Prop} {st st' : St X ℝ}
    (h : RefStep (P.strategyS sw P.klvUpdate) η D st st') : (curM D st').θ ≤ st'.s := by
  have key : ∀ (τ : ℝ) (cur t : Meas), t.θ ≤ τ → t.θ ≤ P.klvUpdate τ cur t := by
    intro τ cur t ht; unfold FunnelParams.klvUpdate; nlinarith [P.hκ0]
  cases h with
  | f α _ hf => exact hf.1
  | h α _ hh => exact key _ (curM D st) _ hh.1
  | restore y _ hm _ => exact key _ (curM D st) _ hm

/-- **G3(d), finitely many resumes (any re-base rule, including hven SQP's widening one).** If from
some index on every step is a reference step of the published funnel (hven SQP: update (13),
switching (10)), then `h → 0` — no membership hypothesis at that index: a resume may have left the
point outside a widened funnel, and the first ordinary step repairs it (`klv_refStep_member`,
`klv_update_le_any`). This is the tail theorem behind the CONDITIONAL hven SQP results: restoration
entries are capped per solve (`max_restoration_entries`, default 10, `include/hven/sqp/sqp_options.h:530-544`;
admission `restoration.h:129-132`, applied `sqp_solver.cpp:7214-7220`; a refused request ends the
solve, `sqp_solver.cpp:7220-7244`; these three anchors @ f651ed1f8 [ANCHOR-DRIFT 2026-12-14:
re-anchored from a1bcf9a30 `sqp_options.h:541-555`, `:7116-7122`, `:7122-7146`; cited lines
unchanged]), so a continuing run has a last resume, and its tail is ordinary
IF every other accepted transition is a reference step — which warm full-step accepts, the
watchdog restore and unjudged zero-step commits are not; see
`SqpResume.sqp_capped_resume_outcome_of_reference_steps` and
`SqpResume.sqp_capped_resume_outcome_of_eventual_reference_steps`. -/
theorem resume_finite_theorem1 (hη : 0 < η) {seq : ℕ → St X ℝ} {K : ℕ}
    (hstep : ∀ k ≥ K, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hLb⟩ := hbdd
  have hmem : ∀ k ≥ K + 1, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k hk
    have := klv_refStep_member P η D (hstep (k - 1) (by omega))
    rwa [show k - 1 + 1 = k by omega] at this
  exact funnel_seq_feasible (K := K + 1) (L := L) P.ρ_lt_one (mul_pos hη P.hδ) two_pos
    (fun k hk => ⟨(curM D (seq k)).θ_nonneg, hmem k hk⟩) (fun k _ => hLb k)
    (fun k hk => refStep_class P η D (sw := P.switching)
      (fun τ cur t _ hp => P.klv_contract τ cur t hp) (hmem k hk)
      (fun α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm) (hstep k (by omega)))

/-- **G3(d), infinitely many resumes: a CONTRACTIVE resume preserves the theorem.** Runs whose
steps are reference steps of the published funnel or resumes that land inside the new funnel and
contract the width by some `ρ' < 1` keep `h → 0`. Repair 2 (KLV24's exit test `h_r ≤ β·min(τ,
h_entry)` with the (13) re-base) qualifies with `ρ' = ρ` (`klvExit`); repair 3 (FL02's cut) only
together with `h_r ≤ βτ` (`flCut_contract`); the clamp and FL02's cut under its own guard do not
(`clamp_no_contraction`, `flCut_no_rate`, and the candidate-relative run in `FunnelVariants`).
hven SQP's ACTUAL reduction gate `h_r ≤ κ_r·h(requesting iterate)` qualifies with
`ρ' = κ + (1−κ)κ_r` (`SqpResume.reduction_theorem1`). A RULE-LEVEL result: infinitely many resumes
are not reachable in one shipped hven solve (restoration-entry cap). -/
theorem resume_contractive_theorem1 (hη : 0 < η) {ρ' : ℝ} (hρ' : ρ' < 1) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ((curM D (seq (k + 1))).θ ≤ (seq (k + 1)).s ∧ (seq (k + 1)).s ≤ ρ' * (seq k).s))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨L, hLb⟩ := hbdd
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | hW
      · exact (refStep_preserves (P.strategyS_lawful _ _ P.klv_lawful) ih hR).1
      · exact hW.1
  have hτ : ∀ k, 0 ≤ (seq k).s := fun k => le_trans (curM D (seq k)).θ_nonneg (hmem k)
  refine funnel_seq_feasible (K := 0) (L := L) (ρ := max P.ρ ρ') (max_lt P.ρ_lt_one hρ')
    (mul_pos hη P.hδ) two_pos (fun k _ => ⟨(curM D (seq k)).θ_nonneg, hmem k⟩)
    (fun k _ => hLb k) (fun k _ => ?_)
  rcases hstep k with hR | hW
  · rcases refStep_class P η D (sw := P.switching) (fun τ cur t _ hp => P.klv_contract τ cur t hp)
      (hmem k) (fun α _ hsw harm => P.klv_cert hη _ _ _ α hsw harm) hR with h1 | h1
    · exact Or.inl (le_trans h1 (mul_le_mul_of_nonneg_right (le_max_left _ _) (hτ k)))
    · exact Or.inr h1
  · exact Or.inl (le_trans hW.2 (mul_le_mul_of_nonneg_right (le_max_right _ _) (hτ k)))

/-- Repair 2 as a run-level resume: KLV24's exit test plus the (13) re-base is a contractive
resume with `ρ' = ρ` (so `resume_contractive_theorem1` applies). -/
theorem klvResume_contractive {st st' : St X ℝ}
    (hx : (curM D st').θ ≤ P.β * st.s) (hs : st'.s = P.rebase st.s (curM D st').θ) :
    (curM D st').θ ≤ st'.s ∧ st'.s ≤ P.ρ * st.s := by
  have := P.klvExit st.s (curM D st').θ st.s (curM D st').θ_nonneg (by rwa [min_self])
  rw [hs]; exact ⟨this.1, this.2.1⟩

/-- **hven's IPM funnel with a sound fallback** (G3(a)+(b) together): the max-form update, the
W&B05 (9) switching form, any cap `N`, any sound fallback (restoration or stay), the model slope
bounded along the run. Then `h → 0`, or from some index on the three modelled measures `h`, `τ`,
`f` stay constant (`SeqStay`: a statement about the measures only, not that points, directions,
multipliers or the solver state stop changing). The two hypotheses hven's code does not
currently satisfy or establish: the fallback must be sound (the shipped commit is not,
`F2_commit_not_sound`), and the slope bound needs a bound on the true objective slope together
with bounded multipliers (`T4_lemma1`). The slope bound is sufficient, stronger than needed for
the capped ladder (whose smallest rung `r^{N−1}` is a positive step floor, `wb_cert_alphaMin`). -/
theorem ipm_cap_theorem1 (Q : FilterParams) (hη : 0 < η) {M : ℝ} (hM : 0 < M) {N : ℕ} {r : ℝ}
    (hr : 0 < r) {Fb : St X ℝ → St X ℝ → Prop}
    (hFb : FallbackSound (P.strategyS Q.switching P.maxUpdate) η D Fb) {seq : ℕ → St X ℝ}
    (hrun : IsRun (CapStep (P.strategyS Q.switching P.maxUpdate) η D N r Fb) seq)
    (h0 : FunnelInit P D (seq 0)) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    {s : X → ℝ} (hlin : D.Linear s) (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) ∨
      ∃ N, ∀ k ≥ N, SeqStay (hSeq D seq) (τSeq seq) (fSeq D seq) k := by
  obtain ⟨L, hLb⟩ := hbdd
  exact funnel_run_feasible_or_stays P η D (P.strategyS_lawful _ _ P.max_lawful) P.ρ_lt_one
    (div_pos (mul_pos hη Q.hδ) (Real.rpow_pos_of_pos hM _)) (by linarith [Q.hsθ])
    (fun τ cur t hc hp => P.max_contract τ cur t hc hp)
    (fun k => capStep_ref_or_stay hr hFb (hrun k)) (funnel_init_member P D h0) hLb
    (fun k α hα hsw harm => wb_cert Q hη hM _ _ hα (hslope k) (by rwa [hlin] at hsw) (by rwa [hlin] at harm))

end Runs

end GlobalizationProofs
