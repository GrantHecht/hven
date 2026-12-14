import GlobalizationProofs.FunnelConvergence
import GlobalizationProofs.SqpSignature

/-!
# SS-1, ST-1, ST-2: SOC conservativity, growth-rule dominance, radius well-ordering

Code pinned at `m8-api-round` @ f651ed1f8.

## SS-1 — one-shot SOC on h-increasing rejects (sqp-rep #19)

Gate `sqp_solver.cpp:11529-11531`: `kReject ∧ second_order_correction ∧ ¬elastic_applied ∧
h_new > h_old ∧ all_finite`; the SOC trial is judged by the UNCHANGED funnel at genuine values
with the ORIGINAL `pred_df` reused. FL02 §3.1 fires SOC after EVERY rejection [held].
* `soc_step_sound`: acceptance soundness is INHERITED — the SOC trial enters the same reference
  step relation as any trial, so `refStep_preserves` applies verbatim: membership preserved,
  width never widened. The statement is quantified over the `LSData` oracle, so the reused
  ORIGINAL `pred_df` is covered: the invariant conclusions never read the model value.
* `soc_trigger_subset`: hven's five-conjunct one-shot trigger is contained in FL02's
  every-rejection trigger — hven's SOC can only remove trials relative to FL02's schedule,
  never add a commit route (any commit still passes the unchanged judge).

## ST-1 — growth-rule dominance (sqp-rep #16 / F11)

`trust_region_grows` (`trust_region.h:37-55`): never on failure steps, never TR-inactive or
infinite; under `kRatio` additionally `pred_df > 0 ∧ actual ≥ 0.75·pred_df`
(`kTrGrowThreshold = 0.75`, `:21`); growth ×2 capped at `trust_region_max` (`:24`); shrink ×0.5
on every reject (`kTrShrinkFactor`, `:28`). KLV26 Alg. 3 grows iff the TR is active at an
accepted step [held], factor a free parameter ≥ 1.
* `hven_grows_klv_grows`: hven's conjuncts are strictly stronger — hven-grows ⇒ the KLV growth
  condition (TR active at an accepted step).
* `hven_step_klv_compliant` / `hven_run_klv_compliant`: every radius transition (and hence
  every radius trajectory) hven produces, cap included, satisfies the KLV-compliant step
  relation (accept: keep, or grow only when the TR was active; reject: halve) — the
  dominance/simulation lemma: the deviation is conservative and cannot enlarge the step set.

## ST-2 — radius well-ordering: the funnel's α_min answered by the floor

Shrink ×0.5 (`trust_region.h:28`); floor exit `shrink_hits_floor`
(`sqp_solver.cpp:12449`: `Δ·0.5 < trust_region_min`), which becomes a restoration request at
every budget (`:11282` region). KLV26 Alg. 4's `α < α_min` exit [held]; the IPM-side
`funnelAlphaMin_nonpos_inside` showed a model-derived α_min is vacuous inside the funnel, so a
FLOOR is the correct funnel-side terminal — what this driver ships.
* `shrink_count_bound`: a rejection run still above the floor after `n` shrinks forces
  `2ⁿ ≤ Δ₀/Δ_min` — at most `⌈log₂(Δ₀/Δ_min)⌉` shrinks ever happen;
* `shrink_run_finite` / `rejection_run_ends`: the floor predicate fires after finitely many
  shrinks, so every maximal rejection run that neither accepts nor requests restoration
  earlier is FORCED to exit — the loop is well-ordered, no unbounded α-ladder exists (the
  SQP engine's structural answer to the IPM's capped ladder, IC-1);
* `judge_verdict_total`: the judge's verdict set is exactly
  {acceptF, acceptH, reject, restore} — there is no third exit at the verdict level, and a
  rejected trial is never a commit (commits are the two accept constructors; the commit-site
  sweep is sqp-rep A.6's, hypothesis T3).

## Code hypotheses

T1. SS-1 transcription: the gate's five conjuncts as at `:11529-11531`; the SOC trial is judged
    by the same `FunnelStrategy::judge` with genuine (f, h) at the corrected point and the
    original `pred_df` (SLIQUE's practice; not verified against the SLIQUE paper — not held).
T2. ST-1 transcription: `trust_region_grows`'s conjuncts and constants as at
    `trust_region.h:37-55`; the caller invokes it on ACCEPTED steps only (its contract).
T3. ST-2: each rejection-loop iteration's outcome is accept, restoration request, or shrink ×0.5
    (the driver's loop body; commit sites per sqp-rep A.6), the floor predicate
    `Δ·0.5 < trust_region_min` forces the restoration-request exit at every budget, and
    `trust_region_min > 0` (validated option).

**2026-12-14 flag closure (dated append; T1's wording above left as reviewed).** The SLIQUE
papers are now held. Byrd–Gould–Nocedal–Waltz 2004 (Math. Program. Ser. B 100(1):27–48),
§7 "Step acceptance, trust region update and SOC" (pp. 36–37): a SOC step is attempted
after EVERY rejected trial step, from the ORIGINAL trial point (not the EQP point); the
corrected step is `d ← d + τ^SOC·d^SOC` (the unnumbered display between (7.1) and (7.2);
`d^SOC` from (7.2), minimum-norm on the working set) and the corrected trial re-enters the
SAME acceptance test (7.1). That licenses the "same judge, genuine measures at the
corrected point" half of T1's deferred claim. On whether (7.1)'s denominator
`pred = q(0) − q(d)` is re-evaluated at the corrected `d`, the paper CONFLICTS WITH ITSELF
(precision per the 2026-12-14 faithfulness review, replacing this append's earlier "not
explicit"): Algorithm 10.1 (p. 40) Steps 9–11 keep `q_k(d_k)` UNCHANGED after the SOC
correction — Step 11 updates only the trial point `x_T ← x_k + d_k + τ^SOC·d^SOC` and loops
to Step 8, so Step 9's ratio reuses `q_k(0) − q_k(d_k)` — which SUPPORTS the original-pred
reading; while §7's step update `d ← d + τ^SOC·d^SOC` (the display before (7.2)) redefines
`d` itself, pointing the other way. hven's original-`pred_df` SOC judging therefore conforms
to the Algorithm 10.1 reading of BGNW04, against a conflicting §7 display — the residual is
a source-internal conflict, not an absence. Byrd–Gould–Nocedal–Waltz 2005 (SIAM J. Optim.
16(2):471–489) contains no SOC treatment: the published SLQP convergence analysis does not
cover the correction step, so no convergence claim about the SOC path is licensed by either
paper. Citations license this note's wording only — no new mathematical claim, and nothing
about hven's code beyond what T1 already hypothesizes.
-/

namespace GlobalizationProofs

namespace SqpTrustRegion

open SqpSignature

/-! ## SS-1 -/

/-- **SOC acceptance soundness is inherited** (sqp-rep #19): the SOC trial is judged by the
UNCHANGED strategy, so when accepted it is a reference step like any other and
`refStep_preserves` applies: membership is preserved and the width never widens. `D` is any
oracle — in particular one presenting the ORIGINAL `pred_df` at the corrected trial point: the
conclusions never read the model value. -/
theorem soc_step_sound {X : Type} (P : FunnelParams) (η : ℝ) (D : LSData X)
    {st st' : St X ℝ} (hv : (P.strategy P.klvUpdate).member st.s (curM D st))
    (h : RefStep (P.strategy P.klvUpdate) η D st st') :
    (P.strategy P.klvUpdate).member st'.s (curM D st') ∧
      (P.strategy P.klvUpdate).le st.s st'.s :=
  refStep_preserves P.klv_lawful hv h

/-- **One-shot conservativity**: hven's SOC trigger (`:11529-11531`) is contained in FL02 §3.1's
every-rejection trigger — hven can only SKIP corrections FL02 would attempt. -/
theorem soc_trigger_subset (reject opt elastic finite : Prop) (hOld hNew : ℝ)
    (h : reject ∧ opt ∧ ¬elastic ∧ hOld < hNew ∧ finite) : reject :=
  h.1

/-! ## ST-1 -/

/-- `trust_region_grows` under `kRatio` (`trust_region.h:37-55`), on an accepted step (T2). -/
def HvenGrows (failure trBinding finite : Prop) (pred actual : ℝ) : Prop :=
  ¬failure ∧ trBinding ∧ finite ∧ 0 < pred ∧ (3 / 4 : ℝ) * pred ≤ actual

/-- **hven-grows ⇒ KLV-grows**: hven's growth conjuncts are strictly stronger than KLV26
Alg. 3's "the TR is active at the accepted step". -/
theorem hven_grows_klv_grows {failure trBinding finite : Prop} {pred actual : ℝ}
    (h : HvenGrows failure trBinding finite pred actual) : trBinding :=
  h.2.1

/-- The KLV-compliant radius transition at an iteration: an accepted step keeps the radius or
grows it only if the TR was active (factor free, ≥ 1); a rejected step halves it
(hven's `kTrShrinkFactor = 0.5` as the contraction). -/
def KlvCompliantStep (accepted trActive : Prop) (Δ Δ' : ℝ) : Prop :=
  (accepted → Δ' = Δ ∨ (trActive ∧ Δ ≤ Δ')) ∧ (¬accepted → Δ' = (1 / 2) * Δ)

/-- hven's radius update: grow ×2 capped at `Δmax` when `trust_region_grows`, keep otherwise,
halve on reject. -/
noncomputable def hvenUpdate (accepted grows : Prop) [Decidable accepted] [Decidable grows]
    (Δmax Δ : ℝ) : ℝ :=
  if accepted then (if grows then min (2 * Δ) Δmax else Δ) else (1 / 2) * Δ

/-- **Dominance (one step)**: every radius transition hven produces — the capped growth
included — is a KLV-compliant transition, because growth happens only under `HvenGrows`, which
implies the TR was active, and the capped factor still does not shrink an in-cap radius. -/
theorem hven_step_klv_compliant {failure trBinding finite : Prop} {pred actual : ℝ}
    (accepted : Prop) [Decidable accepted]
    [Decidable (HvenGrows failure trBinding finite pred actual)]
    {Δmax Δ : ℝ} (hΔ : 0 ≤ Δ) (hcap : Δ ≤ Δmax) :
    KlvCompliantStep accepted trBinding Δ
      (hvenUpdate accepted (HvenGrows failure trBinding finite pred actual) Δmax Δ) := by
  constructor
  · intro hacc
    unfold hvenUpdate
    rw [ite_eq_left_of_eq_true _ _ (by simpa using hacc)]
    by_cases hg : HvenGrows failure trBinding finite pred actual
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hg)]
      exact Or.inr ⟨hven_grows_klv_grows hg, le_min (by linarith) hcap⟩
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hg)]
      exact Or.inl rfl
  · intro hacc
    unfold hvenUpdate
    rw [ite_eq_right_of_eq_false _ _ (by simpa using hacc)]

/-- **Dominance (trajectories)**: every radius trajectory hven produces is a KLV-compliant
trajectory — the simulation lemma sqp-rep F11 asks for. (`acc k`/`bind k` etc. are iteration
`k`'s observations; the radii stay nonnegative and in-cap along the run.) -/
theorem hven_run_klv_compliant (acc fail bind fin : ℕ → Prop) (pred actual : ℕ → ℝ)
    [DecidablePred acc] [∀ k, Decidable (HvenGrows (fail k) (bind k) (fin k) (pred k) (actual k))]
    {Δmax : ℝ} (Δ : ℕ → ℝ) (h0 : 0 ≤ Δ 0) (hcap0 : Δ 0 ≤ Δmax) (hmax : 0 ≤ Δmax)
    (hupd : ∀ k, Δ (k + 1) =
      hvenUpdate (acc k) (HvenGrows (fail k) (bind k) (fin k) (pred k) (actual k)) Δmax (Δ k)) :
    ∀ k, KlvCompliantStep (acc k) (bind k) (Δ k) (Δ (k + 1)) := by
  -- the radii stay in [0, Δmax] along the run
  have hinv : ∀ k, 0 ≤ Δ k ∧ Δ k ≤ Δmax := by
    intro k
    induction k with
    | zero => exact ⟨h0, hcap0⟩
    | succ n ih =>
      rw [hupd n]
      unfold hvenUpdate
      by_cases ha : acc n
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using ha)]
        by_cases hg : HvenGrows (fail n) (bind n) (fin n) (pred n) (actual n)
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hg)]
          exact ⟨le_min (by linarith [ih.1]) hmax, min_le_right _ _⟩
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hg)]
          exact ih
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using ha)]
        constructor <;> linarith [ih.1, ih.2]
  intro k
  rw [hupd k]
  exact hven_step_klv_compliant (acc k) (hinv k).1 (hinv k).2

/-! ## ST-2 -/

/-- **The shrink count is bounded**: a rejection run still at or above the floor after `n`
shrinks forces `2ⁿ ≤ Δ₀/Δ_min` — no run performs more than `⌈log₂(Δ₀/Δ_min)⌉` shrinks. -/
theorem shrink_count_bound {Δ0 Δmin : ℝ} (_h0 : 0 < Δ0) (hm : 0 < Δmin) {n : ℕ}
    (h : Δmin ≤ Δ0 * (1 / 2) ^ n) : (2 : ℝ) ^ n ≤ Δ0 / Δmin := by
  rw [le_div_iff₀ hm]
  have hkey : Δmin * 2 ^ n ≤ Δ0 * (1 / 2) ^ n * 2 ^ n :=
    mul_le_mul_of_nonneg_right h (by positivity)
  calc (2 : ℝ) ^ n * Δmin = Δmin * 2 ^ n := by ring
    _ ≤ Δ0 * (1 / 2) ^ n * 2 ^ n := hkey
    _ = Δ0 * ((1 / 2) * 2) ^ n := by rw [mul_pow]; ring
    _ = Δ0 := by norm_num

/-- The floor predicate `shrink_hits_floor` (`sqp_solver.cpp:12449`) fires after finitely many
shrinks: the pure-shrink radius sequence falls below any positive floor. -/
theorem shrink_run_finite {Δ0 Δmin : ℝ} (h0 : 0 < Δ0) (hm : 0 < Δmin) :
    ∃ n : ℕ, Δ0 * (1 / 2) ^ n * (1 / 2) < Δmin := by
  obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one (x := Δmin / Δ0) (y := (1 / 2 : ℝ))
    (div_pos hm h0) (by norm_num)
  refine ⟨n, ?_⟩
  have h2 : Δ0 * (1 / 2) ^ n < Δ0 * (Δmin / Δ0) := mul_lt_mul_of_pos_left hn h0
  rw [mul_div_cancel₀ _ (ne_of_gt h0)] at h2
  nlinarith [pow_pos (by norm_num : (0:ℝ) < 1/2) n]

/-- **Every maximal rejection run ends** (T3): in a loop whose only non-exiting outcome halves
the radius, and where the floor predicate forces the restoration-request exit, SOME exit is
reached — there is no infinite rejection run; combined with `judge_verdict_total` the exits are
exactly {accept, restoration request, floor} and a rejected trial is never a commit. -/
theorem rejection_run_ends {Δ0 Δmin : ℝ} (h0 : 0 < Δ0) (hm : 0 < Δmin) (exited : ℕ → Prop)
    (hforce : ∀ k, Δ0 * (1 / 2) ^ k * (1 / 2) < Δmin → exited k) : ∃ k, exited k := by
  obtain ⟨n, hn⟩ := shrink_run_finite h0 hm
  exact ⟨n, hforce n hn⟩

/-- **No third verdict**: the judge's codomain is exactly the four constructors — at the
verdict level there is no exit beyond accept (two forms), reject, and restoration request. -/
theorem judge_verdict_total (v : Verdict) :
    v = Verdict.acceptF ∨ v = Verdict.acceptH ∨ v = Verdict.reject ∨ v = Verdict.restore := by
  cases v
  · exact Or.inl rfl
  · exact Or.inr (Or.inl rfl)
  · exact Or.inr (Or.inr (Or.inl rfl))
  · exact Or.inr (Or.inr (Or.inr rfl))

end SqpTrustRegion

end GlobalizationProofs
