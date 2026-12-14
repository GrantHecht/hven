import GlobalizationProofs.FunnelConvergence
import GlobalizationProofs.SqpSignature

/-!
# SS-1, ST-1, ST-2: SOC conservativity, growth-rule dominance, radius well-ordering

Code pinned at `m8-api-round` @ f651ed1f8.

## SS-1 — one-shot SOC on h-increasing rejects (sqp-rep #19)

Gate `sqp_solver.cpp:11529-11531`: `kReject ∧ second_order_correction ∧ ¬elastic_applied ∧
h_new > h_old ∧ all_finite`; the SOC trial is judged by the UNCHANGED funnel at genuine values
with the ORIGINAL `pred_df` reused. FL02 §3.1 (pp.245-246) computes SOC after a rejected trial
with positive violation, and may run a SEQUENCE of corrections [held].
* `soc_step_sound`: acceptance soundness is INHERITED — the SOC trial enters the same reference
  step relation as any trial, so `refStep_preserves` applies verbatim: membership preserved,
  width never widened. The statement is quantified over the `LSData` oracle, so the reused
  ORIGINAL `pred_df` is covered: the invariant conclusions never read the model value.
* `HvenSocTrigger` / `FL02SocTrigger` / `soc_trigger_subset`: both triggers defined; with
  `h_old ≥ 0` (a violation measure), hven's five-conjunct trigger implies FL02's
  rejected-with-positive-violation trigger (`h_old < h_new` gives `0 < h_new`). The SCHEDULE
  half is one-sided by construction: hven is one-shot where FL02 may run a sequence, so hven's
  SOC attempts are a subset of FL02's; nothing here models FL02's full correction sequence.

## ST-1 — growth-rule conservativity (sqp-rep #16 / F11)

`trust_region_grows` (`trust_region.h:37-55`): the COMMON GUARD (`:38-42`) refuses growth on
failure steps, TR-inactive steps and non-finite radii FOR EVERY RULE; then `kRatio` asks
`pred_df > 0 ∧ actual ≥ 0.75·pred_df` (`kTrGrowThreshold = 0.75`, `:21`),
`kRatioOrFeasibilityStep` the ratio OR an accepted h-type step, `kAnyAccepted` nothing further
(`:45-52`). Growth ×2 capped at `trust_region_max` (`:24`); shrink ×0.5 on every reject
(`kTrShrinkFactor`, `:28`). KLV26 Alg. 3 (p.336) INCREASES the radius whenever the TR is active
at an accepted step [held], factor a free parameter ≥ 1.
* `hven_grows_tr_active`: growth under ANY of the three shipped rules implies the TR was active
  (the common guard) — all three rules are covered, none excluded.
* `hven_step_no_growth_unless_active` / `hven_run_no_growth_unless_active`: every radius
  transition (and trajectory) hven produces, any rule, cap included, satisfies the CONSERVATIVE
  relation `NoGrowthUnlessActiveStep` (accept: keep, or grow only when the TR was active;
  reject: halve). **This is NOT KLV compliance**: KLV26 Alg. 3 mandates an INCREASE on an
  accepted TR-active step, while this relation permits keeping the radius — a shipped `kRatio`
  step that is active but fails the 0.75 ratio keeps its radius, satisfying this relation and
  violating Alg. 3's rule. Whether conservative non-growth preserves KLV26's convergence
  results is NOT proved here; the lemmas say only that hven never grows an inactive radius and
  never deviates from the ×0.5 shrink.

## ST-2 — radius well-ordering: the floor forces a finite terminal action

Shrink ×0.5 (`trust_region.h:28`); floor predicate `shrink_hits_floor`
(`sqp_solver.cpp:12449`: `Δ·0.5 < trust_region_min`). **The floor forces a TERMINAL ACTION,
not necessarily restoration**: a rejected regular trial at the floor may finish the solve
directly (`trust_region_floor_exit` → `kFinishQpFailure`, `:11830-11838`), a failed-QP floor
likewise (`:11328-11340`); the restoration request is one later branch (`:11346-11363`,
`:11846-11861`). KLV26 Alg. 4's `α < α_min` exit [held]; the IPM-side
`funnelAlphaMin_nonpos_inside` showed a model-derived α_min is vacuous inside the funnel, so a
FLOOR is the funnel-side terminal this driver ships.
* `shrink_count_bound`: a rejection run still above the floor after `n` shrinks forces
  `2ⁿ ≤ Δ₀/Δ_min` — at most `⌈log₂(Δ₀/Δ_min)⌉` shrinks ever happen;
* `shrink_run_finite` / `rejection_run_ends`: the floor predicate fires after finitely many
  shrinks, so every maximal rejection run that neither accepts nor exits earlier is FORCED to
  some exit — the loop is well-ordered, no unbounded α-ladder exists (the SQP engine's
  structural answer to the IPM's capped ladder, IC-1). WHICH exit (direct finish or
  restoration request) is the driver's routing, hypothesis T3 — not proved here;
* `judge_verdict_total`: enum exhaustiveness only — the judge's verdict set is exactly
  {acceptF, acceptH, reject, restore}. It proves NEITHER the driver's exit routing NOR that a
  rejected trial is never committed; the commit-site sweep stays sqp-rep A.6's obligation
  (hypothesis T3).

## Code hypotheses

T1. SS-1 transcription: the gate's five conjuncts as at `:11529-11531`; the SOC trial is judged
    by the same `FunnelStrategy::judge` with genuine (f, h) at the corrected point and the
    original `pred_df` (SLIQUE's practice; not verified against the SLIQUE paper — not held);
    `h_old ≥ 0` (a violation measure).
T2. ST-1 transcription: `trust_region_grows`'s common guard, three rules and constants as at
    `trust_region.h:37-55`; the caller invokes it on ACCEPTED steps only (its contract).
T3. ST-2 (the driver's routing, NOT proved here): each rejection-loop iteration's outcome is
    accept, a terminal exit, or shrink ×0.5 (the driver's loop body; commit sites per sqp-rep
    A.6); the floor predicate `Δ·0.5 < trust_region_min` forces a terminal action — direct
    finish (`:11830-11838`, `:11328-11340`) or restoration request (`:11346-11363`,
    `:11846-11861`); `trust_region_min > 0` (validated, `sqp_options.cpp:202-215`).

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

/-- hven's SOC trigger (`sqp_solver.cpp:11529-11531`): a rejected trial, SOC enabled, no
elastic applied, the violation increased, all judged values finite. -/
def HvenSocTrigger (reject socEnabled elastic finite : Prop) (hOld hNew : ℝ) : Prop :=
  reject ∧ socEnabled ∧ ¬elastic ∧ hOld < hNew ∧ finite

/-- FL02 §3.1's trigger (pp.245-246): a rejected trial with positive violation. (FL02 may then
run a SEQUENCE of corrections; the sequence is not modelled here.) -/
def FL02SocTrigger (reject : Prop) (hNew : ℝ) : Prop := reject ∧ 0 < hNew

/-- **One-shot conservativity, trigger containment**: with `h_old ≥ 0` (a violation measure,
T1), hven's five-conjunct trigger implies FL02's rejected-with-positive-violation trigger —
`h_old < h_new` gives `0 < h_new`. hven can only SKIP corrections FL02 would attempt (and runs
at most one where FL02 may run several); any commit still passes the unchanged judge. -/
theorem soc_trigger_subset {reject socEnabled elastic finite : Prop} {hOld hNew : ℝ}
    (h0 : 0 ≤ hOld) (h : HvenSocTrigger reject socEnabled elastic finite hOld hNew) :
    FL02SocTrigger reject hNew :=
  ⟨h.1, lt_of_le_of_lt h0 h.2.2.2.1⟩

/-! ## ST-1 -/

/-- The shipped growth-rule selector (`SqpTrustRegionGrowth`). -/
inductive GrowthRule
  | ratio
  | ratioOrFeasibilityStep
  | anyAccepted

/-- `trust_region_grows` (`trust_region.h:37-55`), ALL THREE shipped rules, on an accepted step
(T2): the COMMON GUARD (`:38-42` — no failure step, TR active, radius finite) applies to every
rule; `kRatio` then asks the 0.75 ratio, `kRatioOrFeasibilityStep` the ratio or an accepted
h-type step, `kAnyAccepted` nothing further. -/
def HvenGrows (rule : GrowthRule) (failure trBinding finite feasStep : Prop)
    (pred actual : ℝ) : Prop :=
  ¬failure ∧ trBinding ∧ finite ∧
    match rule with
    | .ratio => 0 < pred ∧ (3 / 4 : ℝ) * pred ≤ actual
    | .ratioOrFeasibilityStep => (0 < pred ∧ (3 / 4 : ℝ) * pred ≤ actual) ∨ feasStep
    | .anyAccepted => True

/-- **Growth implies an active TR, under every shipped rule**: the common guard (`:38-42`)
refuses growth on an inactive radius whatever the rule — `kAnyAccepted` included. -/
theorem hven_grows_tr_active {rule : GrowthRule} {failure trBinding finite feasStep : Prop}
    {pred actual : ℝ}
    (h : HvenGrows rule failure trBinding finite feasStep pred actual) : trBinding :=
  h.2.1

/-- The CONSERVATIVE radius transition: an accepted step keeps the radius or grows it only if
the TR was active; a rejected step halves it (hven's `kTrShrinkFactor = 0.5`). **Deliberately
weaker than KLV26 Alg. 3** (p.336), which INCREASES the radius on every accepted TR-active
step: this relation permits keeping it there (hven's `kRatio` does exactly that when the 0.75
ratio fails), so satisfying it is a "no growth unless active" simulation, NOT KLV compliance.
Whether conservative non-growth preserves KLV26's convergence results is not proved here. -/
def NoGrowthUnlessActiveStep (accepted trActive : Prop) (Δ Δ' : ℝ) : Prop :=
  (accepted → Δ' = Δ ∨ (trActive ∧ Δ ≤ Δ')) ∧ (¬accepted → Δ' = (1 / 2) * Δ)

/-- hven's radius update: grow ×2 capped at `Δmax` when `trust_region_grows`, keep otherwise,
halve on reject. -/
noncomputable def hvenUpdate (accepted grows : Prop) [Decidable accepted] [Decidable grows]
    (Δmax Δ : ℝ) : ℝ :=
  if accepted then (if grows then min (2 * Δ) Δmax else Δ) else (1 / 2) * Δ

/-- **Conservativity (one step)**: every radius transition hven produces — any shipped rule,
the capped growth included — satisfies the conservative relation, because growth happens only
under `HvenGrows`, whose common guard implies the TR was active, and the capped factor still
does not shrink an in-cap radius. -/
theorem hven_step_no_growth_unless_active (rule : GrowthRule)
    {failure trBinding finite feasStep : Prop} {pred actual : ℝ}
    (accepted : Prop) [Decidable accepted]
    [Decidable (HvenGrows rule failure trBinding finite feasStep pred actual)]
    {Δmax Δ : ℝ} (hΔ : 0 ≤ Δ) (hcap : Δ ≤ Δmax) :
    NoGrowthUnlessActiveStep accepted trBinding Δ
      (hvenUpdate accepted (HvenGrows rule failure trBinding finite feasStep pred actual)
        Δmax Δ) := by
  constructor
  · intro hacc
    unfold hvenUpdate
    rw [ite_eq_left_of_eq_true _ _ (by simpa using hacc)]
    by_cases hg : HvenGrows rule failure trBinding finite feasStep pred actual
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hg)]
      exact Or.inr ⟨hven_grows_tr_active hg, le_min (by linarith) hcap⟩
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hg)]
      exact Or.inl rfl
  · intro hacc
    unfold hvenUpdate
    rw [ite_eq_right_of_eq_false _ _ (by simpa using hacc)]

/-- **Conservativity (trajectories)**: every radius trajectory hven produces — any shipped
rule — satisfies the conservative relation stepwise; the simulation half of sqp-rep F11, with
the KLV-compliance claim withdrawn (see `NoGrowthUnlessActiveStep`). (`acc k`/`bind k` etc. are
iteration `k`'s observations; the radii stay nonnegative and in-cap along the run.) -/
theorem hven_run_no_growth_unless_active (rule : GrowthRule)
    (acc fail bind fin feas : ℕ → Prop) (pred actual : ℕ → ℝ)
    [DecidablePred acc]
    [∀ k, Decidable (HvenGrows rule (fail k) (bind k) (fin k) (feas k) (pred k) (actual k))]
    {Δmax : ℝ} (Δ : ℕ → ℝ) (h0 : 0 ≤ Δ 0) (hcap0 : Δ 0 ≤ Δmax) (hmax : 0 ≤ Δmax)
    (hupd : ∀ k, Δ (k + 1) =
      hvenUpdate (acc k)
        (HvenGrows rule (fail k) (bind k) (fin k) (feas k) (pred k) (actual k)) Δmax (Δ k)) :
    ∀ k, NoGrowthUnlessActiveStep (acc k) (bind k) (Δ k) (Δ (k + 1)) := by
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
        by_cases hg : HvenGrows rule (fail n) (bind n) (fin n) (feas n) (pred n) (actual n)
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hg)]
          exact ⟨le_min (by linarith [ih.1]) hmax, min_le_right _ _⟩
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hg)]
          exact ih
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using ha)]
        constructor <;> linarith [ih.1, ih.2]
  intro k
  rw [hupd k]
  exact hven_step_no_growth_unless_active rule (acc k) (hinv k).1 (hinv k).2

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
the radius, and where the floor predicate forces SOME terminal action — in the driver, a direct
finish (`:11830-11838`, `:11328-11340`) or a restoration request (`:11346-11363`,
`:11846-11861`) — an exit is reached: there is no infinite rejection run. WHICH action is the
driver's routing (T3), not proved here. -/
theorem rejection_run_ends {Δ0 Δmin : ℝ} (h0 : 0 < Δ0) (hm : 0 < Δmin) (exited : ℕ → Prop)
    (hforce : ∀ k, Δ0 * (1 / 2) ^ k * (1 / 2) < Δmin → exited k) : ∃ k, exited k := by
  obtain ⟨n, hn⟩ := shrink_run_finite h0 hm
  exact ⟨n, hforce n hn⟩

/-- **No third verdict — enum exhaustiveness only**: the judge's codomain is exactly the four
constructors. This proves NEITHER the driver's exit routing NOR that a rejected trial is never
committed (the commit-site sweep stays sqp-rep A.6's obligation, hypothesis T3). -/
theorem judge_verdict_total (v : Verdict) :
    v = Verdict.acceptF ∨ v = Verdict.acceptH ∨ v = Verdict.reject ∨ v = Verdict.restore := by
  cases v
  · exact Or.inl rfl
  · exact Or.inr (Or.inl rfl)
  · exact Or.inr (Or.inr (Or.inl rfl))
  · exact Or.inr (Or.inr (Or.inr rfl))

end SqpTrustRegion

end GlobalizationProofs
