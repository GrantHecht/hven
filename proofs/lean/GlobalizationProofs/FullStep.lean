import GlobalizationProofs.Filter
import GlobalizationProofs.FunnelConvergence

/-!
# The funnel switching condition read at the full step

KLV24's switching condition (10), `δ h² ≤ -m_f(d)`, can be read at the trial step `α d` or at the
full step `d`. `klv_cert` and `KLV_theorem1` use the trial step. The remark on the line search in
the proof of KLV24 Theorem 1 uses the full step, and so does hven's interior-point funnel when
`ipm.line_search_alpha_min` is on (`SwitchingAcceptance::compute_switching_holds`). For a linear
model (`-m_f(d) = -s` for the slope `s`) this module gives:

1. `filter_switching_one`: at `s_f = 1` the condition W&B05 (9), the one of `wb_cert_alphaMin`,
   reads the trial step. That theorem therefore does not cover the full-step reading.
2. `full_step_cert`: the decrease of one f-type step with `α ≥ α_min`.
3. `full_step_run`: `θ → 0` along a run whose f-type steps all have `α ≥ α_min`.
4. `full_step_needs_floor` (RULE-LEVEL): without a lower bound of the f-type steps this is false.

A separate fact about the filter and restoration:

5. `soft_entries_repeat` (RULE-LEVEL): if a step without a filter test leads to the point where
   restoration is entered, entries at one and the same `θ` can repeat for ever.

**What this does not cover.** hven (@ d6ed36021) compares every trial of a line search with `α_min`
except the first one. An f-type step can therefore have `α < α_min`, and `full_step_run` does not
apply to the interior-point funnel as it stands; nor does `KLV_theorem1`, which reads (10) at the
trial step. A second reason holds for both theorems: the Armijo test there has the round-off slack
`10 ε |φ|`, so an f-type step with `α = 1` can leave `φ` as it is when `η δ θ² ≤ 10 ε |φ|`.
Remark: the hypothesis on `α` would hold if the first trial were compared with `α_min`
too, or if a trial below `α_min` were judged by the h-type test. Also outside: steps that are
accepted without the funnel test (soft steps, the tiny step), second-order corrections, changes of
the barrier parameter, a width that is set anew, and a model with curvature.
All statements are about exact reals.
-/

namespace GlobalizationProofs

namespace FullStep

open Filter Topology

/-- At `s_f = 1` the switching condition W&B05 (9) of a trial `α` with the linear model `α s` is a
condition on the model value `α s` of the TRIAL step. -/
theorem filter_switching_one (Q : FilterParams) (h : Q.sφ = 1) (cur : Meas) (α s : ℝ) :
    Q.switching cur (α * s) α ↔ α * s < 0 ∧ Q.δ * cur.θ ^ Q.sθ < -(α * s) := by
  unfold FilterParams.switching
  rw [h, Real.rpow_one, sub_self, Real.rpow_zero, mul_one]

/-- KLV24 (10) at the full step: `m` is the model value of the trial step `α d`, and `m / α` is the
one of `d` when the model is linear. -/
def fullSwitching (P : FunnelParams) (cur : Meas) (m α : ℝ) : Prop :=
  P.δ * cur.θ ^ 2 ≤ -(m / α)

/-- **One f-type step, (10) read at the full step.** With the slope `s`, `δ θ² ≤ -s`,
`α ≥ α_min > 0` and Armijo at the trial step, the step decreases `φ` by at least `η δ α_min θ²`.
It is `klv_cert` with `δ α_min` for `δ`. It says nothing about a step with `α < α_min`. -/
theorem full_step_cert (P : FunnelParams) {η αmin : ℝ} (hη : 0 < η) (hαmin : 0 < αmin)
    (cur t : Meas) {α s : ℝ} (hα : αmin ≤ α) (hsw : P.δ * cur.θ ^ 2 ≤ -s)
    (harm : armijo η cur t (α * s)) :
    η * (P.δ * αmin) * cur.θ ^ (2 : ℝ) ≤ cur.φ - t.φ := by
  refine FunnelParams.klv_cert { P with δ := P.δ * αmin, hδ := mul_pos P.hδ hαmin } hη cur t
    (α * s) α ?_ harm
  show P.δ * αmin * cur.θ ^ 2 ≤ -(α * s)
  have h0 : 0 ≤ P.δ * cur.θ ^ 2 := mul_nonneg P.hδ.le (sq_nonneg _)
  have h1 := mul_le_mul_of_nonneg_left hsw (hαmin.le.trans hα)
  have h2 := mul_le_mul_of_nonneg_right hα h0
  linarith

/-- **KLV24 Theorem 1 with (10) read at the full step.** Published funnel (membership, h-type test,
width update (13), initial width (9)), linear model, `φ` bounded below on the run, and `α ≥ α_min`
on every f-type step: then `θ → 0`. A restoration that returns is one step of the run; its return
point must lie in the funnel with `θ ≤ β τ`.

The condition on `α` is part of the switching test here. So a run whose f-type steps all satisfy it
is a run of this relation, and so is one in which a trial below `α_min` is judged by the h-type
test. It is a hypothesis about the line search; the module comment says why hven's interior-point
funnel does not meet it. -/
theorem full_step_run {X : Type} (P : FunnelParams) {η αmin L : ℝ} (hη : 0 < η) (hαmin : 0 < αmin)
    {D : LSData X} {s : X → ℝ} (hlin : D.Linear s) {seq : ℕ → St X ℝ}
    (hrun : IsRun
      (RefStep (P.strategyS (fun c m α => fullSwitching P c m α ∧ αmin ≤ α) P.klvUpdate) η D) seq)
    (h0 : FunnelInit P D (seq 0)) (hbdd : ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  refine funnel_run_feasible P η D (P.strategyS_lawful _ _ P.klv_lawful) P.ρ_lt_one
    (mul_pos hη (mul_pos P.hδ hαmin)) two_pos (fun τ cur t _ hp => P.klv_contract τ cur t hp) hrun
    (funnel_init_member P D h0) hbdd ?_
  rintro k α hα ⟨hsw, hfl⟩ harm
  rw [hlin] at hsw harm
  refine full_step_cert P hη hαmin _ _ hfl ?_ harm
  unfold fullSwitching at hsw
  rwa [mul_div_cancel_left₀ _ hα.ne'] at hsw

/-- Data for `full_step_needs_floor`: `θ = 1` everywhere, the slope is `-δ`, and `φ` falls by
exactly the Armijo amount of the step `2^-(k+1)`. -/
noncomputable def floorData (P : FunnelParams) (η : ℝ) : LSData ℕ where
  meas k := ⟨1, η * P.δ * (1 / 2) ^ k, zero_le_one⟩
  trial k _ := k + 1
  model _ α := α * -P.δ

/-- **RULE-LEVEL.** With (10) read at the full step and no lower bound of the f-type steps, `θ → 0`
fails: every step of the run is an accepted f-type step, the model is linear with a constant slope,
`φ ≥ 0` on the run, the accepted steps `α k` tend to zero, and `θ = 1` for ever. A bound of the
slopes does not help. The data are abstract, not those of a problem, and no run of hven is
claimed. -/
theorem full_step_needs_floor (P : FunnelParams) {η : ℝ} (hη : 0 < η) :
    ∃ (seq : ℕ → St ℕ ℝ) (α : ℕ → ℝ), FunnelInit P (floorData P η) (seq 0) ∧
      (∀ k, 0 < α k ∧
        FStep (P.strategyS (fullSwitching P) P.klvUpdate) η (floorData P η) (seq k) (α k) ∧
        seq (k + 1) = ⟨(floorData P η).trial (seq k).x (α k), (seq k).s⟩) ∧
      Tendsto α atTop (𝓝 0) ∧ (floorData P η).Linear (fun _ => -P.δ) ∧
      (∀ k, 0 ≤ (curM (floorData P η) (seq k)).φ) ∧
      ∀ k, (curM (floorData P η) (seq k)).θ = 1 := by
  have hδ := P.hδ
  refine ⟨fun k => ⟨k, P.initWidth 1⟩, fun k => (1 / 2) ^ (k + 1), rfl, fun k => ?_, ?_,
    fun _ _ => rfl, fun k => ?_, fun _ => rfl⟩
  · have hα : (0 : ℝ) < (1 / 2) ^ (k + 1) := by positivity
    refine ⟨hα, ⟨?_, ?_, ?_⟩, rfl⟩
    · show (1 : ℝ) ≤ P.initWidth 1
      exact le_max_of_le_right (by linarith [P.hκbar])
    · show P.δ * (1 : ℝ) ^ 2 ≤ -((1 / 2) ^ (k + 1) * -P.δ / (1 / 2) ^ (k + 1))
      rw [mul_div_cancel_left₀ _ hα.ne']; linarith
    · show η * P.δ * (1 / 2) ^ (k + 1) ≤ η * P.δ * (1 / 2) ^ k + η * ((1 / 2) ^ (k + 1) * -P.δ)
      rw [pow_succ]; linarith
  · exact (tendsto_pow_atTop_nhds_zero_of_lt_one (by norm_num) (by norm_num)).comp
      (tendsto_add_atTop_nat 1)
  · show 0 ≤ η * P.δ * (1 / 2) ^ k
    positivity

/-! ## Restoration entries after a step without a filter test -/

/-- The point where the `k`-th soft stage starts; for `k ≥ 1` also the point that restoration
returned. -/
noncomputable def stageStart (k : ℕ) : Meas := ⟨(1 / 2) ^ k, 0, by positivity⟩

/-- The point that every soft step leads to, and where restoration is entered. -/
def entryPoint : Meas := ⟨1, 0, zero_le_one⟩

/-- The filter after the start of the `k`-th soft stage, which adds the corner of `stageStart k`.
With `b = true` it also has the corner of `entryPoint`. -/
noncomputable def stageFilter (P : FilterParams) (b : Bool) : ℕ → Set (ℝ × ℝ)
  | 0 => P.F0 ∪ P.openRegion (stageStart 0) ∪ (if b then P.openRegion entryPoint else ∅)
  | k + 1 => stageFilter P b k ∪ P.openRegion (stageStart (k + 1))

/-- **RULE-LEVEL.** Restoration is entered at `entryPoint`, with `θ = 1`, again and again, although
every return `stageStart (k + 1)` is outside the filter, satisfies (18) against the entry point and
has at most half of its `θ`. The entry point lies in the filter; only a step without a filter test
can lead to it. The corner of the entry point in the filter (`b = true`) changes nothing.

So a positive lower bound of `θ` at the entries does not bound their number once such steps exist.
The theorem states these facts for every `k`; that the stages follow one another is described here
and is not an object in Lean.
Not modelled: the soft step's own test (a reduction of the primal-dual error) and the line search
that fails before it. The data are abstract, and no run of hven is claimed. -/
theorem soft_entries_repeat (P : FilterParams) (h1 : 1 < P.θmax) (hγ : P.γθ ≤ 1 / 2) (b : Bool)
    (k : ℕ) :
    (stageStart (k + 1)).pair ∉ stageFilter P b k ∧ P.suffRed entryPoint (stageStart (k + 1)) ∧
      (stageStart (k + 1)).θ ≤ 1 / 2 * entryPoint.θ ∧ entryPoint.pair ∈ stageFilter P b k := by
  have hp : ∀ n : ℕ, (0 : ℝ) < (1 / 2) ^ n ∧ ((1 : ℝ) / 2) ^ n ≤ 1 := fun n =>
    ⟨by positivity, pow_le_one₀ (by norm_num) (by norm_num)⟩
  have hs : ∀ n : ℕ, ((1 : ℝ) / 2) ^ (n + 1) = (1 / 2) ^ n * (1 / 2) := fun n => pow_succ _ _
  have hreg : ∀ j n, j < n → (stageStart n).pair ∉ P.openRegion (stageStart j) :=
    fun j n hj h => by
      have h2 : (1 - P.γθ) * (1 / 2 : ℝ) ^ j < (1 / 2) ^ n := h.1
      have h3 : ((1 : ℝ) / 2) ^ n ≤ (1 / 2) ^ (j + 1) :=
        pow_le_pow_of_le_one (by norm_num) (by norm_num) hj
      rw [hs] at h3
      nlinarith [(hp j).1]
  have hout : ∀ k n, k < n → (stageStart n).pair ∉ stageFilter P b k := by
    intro k
    induction k with
    | zero =>
      rintro n hn ((h | h) | h)
      · have : P.θmax ≤ (1 / 2 : ℝ) ^ n := h
        linarith [(hp n).2]
      · exact hreg 0 n hn h
      · cases b
        · exact h
        · have h2 : (1 - P.γθ) * 1 < (1 / 2 : ℝ) ^ n := h.1
          have h3 : ((1 : ℝ) / 2) ^ n ≤ (1 / 2) ^ 1 :=
            pow_le_pow_of_le_one (by norm_num) (by norm_num) hn
          linarith
    | succ k ih =>
      rintro n hn (h | h)
      · exact ih n (by omega) h
      · exact hreg _ n hn h
  have hle : (stageStart (k + 1)).θ ≤ 1 / 2 * entryPoint.θ := by
    show (1 / 2 : ℝ) ^ (k + 1) ≤ 1 / 2 * 1
    rw [hs]; linarith [(hp k).2]
  refine ⟨hout k _ (by omega), Or.inl (hle.trans ?_), hle, ?_⟩
  · show 1 / 2 * (1 : ℝ) ≤ (1 - P.γθ) * 1
    linarith
  · have h0 : entryPoint.pair ∈ stageFilter P b 0 := Or.inl (Or.inr ⟨by
      show (1 - P.γθ) * (1 / 2 : ℝ) ^ 0 < 1
      rw [pow_zero]; linarith [P.hγθ0], by
      show (0 : ℝ) - P.γφ * (1 / 2 : ℝ) ^ 0 < 0
      rw [pow_zero]; linarith [P.hγφ0]⟩)
    clear hle
    induction k with
    | zero => exact h0
    | succ k ih => exact Or.inl ih

end FullStep

end GlobalizationProofs
