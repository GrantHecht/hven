# IF-2 — the filter / WB05 instantiation of the CriticalityRun skeleton: theorem statements

Status (updated 2026-12-18): **statements APPROVED TO PROVE at `9c7dd8293`; PROVED (§8; the
§9 pair, §9 addendum); REVIEWED 2026-12-14** with the IF-2 entries of
`GlobalizationProofs/README.md` ("Criticality sign-off"; §11 carries its own review record).
§1, §7 and the opening of §9 record the state at the time they were written. Status at
release, as written then: **STATEMENTS FOR REVIEW — no substantive proof has been attempted** (released
2026-12-14, on the SQ-1 hand-back review: "IF-2 is RELEASED, statements-first"). Every
signature below type-checks against the tree at this commit via the sorry-scratch method
(the scratch is never committed). The only committed Lean content is the green structural
core in `GlobalizationProofs/FilterCriticality.lean`: the certificate definition `Wb05Cert`,
the (51a) wrapper `wb_crit_run_theta_tendsto`, and the monotone-membership helper
`mem_of_pair_le` — nothing beyond genuinely cheap structural pieces.

Reference discipline: **judged against WB05 only** — Wächter & Biegler, "Line search filter
methods for nonlinear programming: motivation and global convergence", SIAM J. Optim.
16(1):1–31 (2005). All display/lemma numbers below are that paper's unless prefixed "code".
The local-convergence companion (WB05b, SIAM J. Optim. 16(1):32–48) is held in the paper
store but NOT consumed here. No KLV26/funnel material appears in this document; the funnel
instantiation is SQ-1 (`criticality-statements.md`). Code anchors are pinned at
commit f651ed1f8; the IPM tree these statements were written against is diff-identical to that pin.

## 0. What is instantiated, what is reused (the "instantiate, don't duplicate" ledger)

- The skeleton (`CriticalityRun`, `CritData`, `StepKind`, `Certified`, `fIdx`/`fFilter`/
  `critSeq`, `kind_dichotomy`, `fstep_decrease`, `fTail_pred_floor_false`,
  `fTail_width_const`) is SQ-1's, used verbatim at `σ := P.strategy P.openRegion`
  (`S = Set (ℝ × ℝ)`: the state IS the filter). `fTail_width_const` reads here as "an all-f
  tail freezes the filter" — the fact WB05 Lemma 8 uses at (40).
- The filter strategy, its lawfulness, T0 (the printed-region erratum), T1 (the invariant:
  admissibility, monotone growth, up-closedness (19), θ < θ_max), no-cycling, `wb_cert`
  (Lemma 5's (31) certificate), `filter_step_class`, `filter_aug_finite` (Lemma 6),
  `WB_theorem1` (Theorem 1) are all pre-existing green (`Filter.lean`,
  `FilterFeasibility.lean`, `FunnelConvergence.lean`); none is restated.
- The criticality oracle `D.crit` is read as WB05 (24), `χ(x_k) = ‖p_k‖₂`. WB05 sets
  `χ := ∞` on `R_inc` (restoration from step 3); the oracle is real-valued — on `restore`
  majors its value is never consumed by any statement below, which renders the same
  convention.
- The certificate slot is instantiated by `Wb05Cert ε₂ := fun _χ α pred => ε₂ * α ≤ pred` —
  WB05 Lemma 2's conclusion `m_k(α) ≤ −ε₂·α` (the (18)/Lemma 5 lineage: (18)'s α_min and
  Lemma 5's (31) both run through this slope bound and the switching (9)). A slot-arity note
  for the reviewer: Lemma 5's committed-step decrease (31) is a function of θ_k, which the
  slot `C (χ, Δ, pred)` cannot see — (31) therefore stays where it already is
  (`wb_cert`/`filter_step_class`, feeding Theorem 1), and the slot carries the slope form,
  which is what the OPTIMALITY half (Lemmas 7–10) consumes.

## 1. Inventory

Committed green (this commit): `Wb05Cert` (def), `wb_crit_run_theta_tendsto` (IF2-T1,
(51a) for classified runs), `mem_of_pair_le` (the (19)/(42)/(43) membership mechanism).

Signatures awaiting review (§2, in dependency order): IF2-PM (`wb_crit_run_pos_margin`),
IF2-T2 (`wb_accept_window`), IF2-T2b (`wb_ladder_floor`), IF2-T3 (`wb_fTail_false`),
IF2-T3c (`wb_fTail_crit_tendsto`), IF2-T10 (`wb_nonopt_eventually_fstep`), IF2-T5
(`wb_theorem2`, the headline).

Structural differences from SQ-1, stated up front:

1. **No labelled h-branch hypothesis.** WB05 proves its optimality statement outright:
   infinitely many augmentations are handled by Lemma 10 (eventually-not-augmented at
   criticality), not by an MFCQ-escape disjunct. IF-2 therefore has NO `HBranchCriticality`
   analogue — `wb_theorem2` concludes unconditionally from the IL hypotheses. The price is
   the weaker conclusion: liminf χ = 0 ((51b)), not a trichotomy; WB05 Remark 7 explains why
   nothing stronger is available.
2. **No SQ-1 T4 analogue.** On an all-f tail WB05 Lemma 8 gives the FULL limit
   `lim χ = 0` (IF2-T3c), which subsumes any liminf reading over the named f-filter.
3. **The acceptance window's two ends BOTH move with θ_k.** The window is
   `(μw·θ_k^{s_θ}, min(ᾱ, c₆·θ_k)]` — lower end from switching (9) under the slope
   certificate, upper end from Lemma 9's (43) membership bound `c₆·θ_k` and Lemma 7's ᾱ.
   It is nonempty for small θ_k because s_θ > 1 (Lemma 10's (46)); there is no constant
   committed-α floor, and the all-f-tail contradiction is NOT SQ-1's divergent telescoping:
   it is WB05 Lemma 8's last-rejected-rung analysis (telescoping CONVERGES ⇒ α_k → 0 ⇒ the
   last rejected rung eventually has no admissible rejection cause). The skeleton's
   `fTail_pred_floor_false` is therefore NOT the closing lemma here; `fstep_decrease` is
   still the telescoping step.
4. **No compatibility constant μc.** The filter's trial family is a line search: the trial
   `x + α·d` exists for every α ∈ (0,1] (no radius-Δ QP to be infeasible below a scale).
   The per-trial hypotheses are gated by `0 < α ≤ 1` only. The counterpart of R1's concern
   is the un-evaluable-trial rejection path, recorded as a finding (§5, F7), not a gate.

## 2. Theorem statements (signatures)

All in `namespace GlobalizationProofs.FilterCriticality`, `variable {X : Type}`, with
`open Filter Topology SqpQuadratic SqpCriticality SqpCriticality.CriticalityRun`. The model
value is `m(α) = −pred(α)` (`PredData.toLS`); `θ^P.sθ`, `ε₂^P.sφ` are real powers, exactly
as `FilterParams.switching` writes (9).

### IF2-PM — WB05 Lemma 4 (29) at the oracle: positive filter θ-margin

```lean
theorem wb_crit_run_pos_margin
    (P : FilterParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → D.toLS.model (R.seq k).x α < 0) :
    ∀ k, ∃ τ, 0 < τ ∧ ∀ m : Meas, m.θ < τ → m.pair ∉ (R.seq k).s
```

(29): `τ_k := min{θ : (θ, f) ∈ F_k} > 0`, rendered margin-style (no min over a set).
Induction: `F_0`'s margin is `θmax > 0` (positive because `FilterInit` gives
`0 ≤ θ_0 < θmax`); an f-step leaves the filter unchanged; an h-step augments by the open
region of a point with `θ_k > 0` — positivity via `hL4`, WB05 Lemma 4 (28) as a hypothesis,
exactly as the existing `filter_step_cases`/`filter_no_cycle` take it — new margin
`min τ ((1−γθ)·θ_k)`; a restore carries `0 < θ_k` in `r_coh`. This is the filter analogue of
SQ-1's `crit_run_width_pos`, and it is what Lemma 8's (40) case consumes against the FROZEN
tail filter.

### IF2-T2 — WB05 Lemmas 7 + 9 with Lemma 10's (46)/(47): the acceptance window

```lean
theorem wb_accept_window
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    (hmem : ∀ k, (curM D.toLS (R.seq k)).pair ∉ (R.seq k).s)
    (hup : ∀ k, FilterParams.UpClosed (R.seq k).s) :
    ∃ μw αhi c₆, 0 < μw ∧ 0 < αhi ∧ 0 < c₆ ∧
      ∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        ∀ α, 0 < α → μw * (curM D.toLS (R.seq k)).θ ^ P.sθ < α →
          α ≤ min αhi (c₆ * (curM D.toLS (R.seq k)).θ) →
          FStep (P.strategy P.openRegion) η D.toLS (R.seq k) α
```

Intended constants (named in the proof, existential in the signature):
`μw = P.δ / ε₂^P.sφ` (switching: with `pred ≥ ε₂α`, (9)'s RHS `(−m)^{s_φ}·α^{1−s_φ} ≥
ε₂^{s_φ}·α`, so (9) holds strictly above `μw·θ^{s_θ}`); `αhi = min ((1−η)·ε₂/Cφ) 1`
(Lemma 7's ᾱ with `Md²·Cf` folded into Cφ, capped at 1 for the IL gates); `c₆ = 1/Cθ`
(Lemma 9's (43): `α ≤ θ/Cθ` gives `θ(trial) ≤ θ_k`; with (42)'s `φ(trial) ≤ φ_k` — implied
by Armijo at `η > 0` and `pred > 0` — membership follows by `mem_of_pair_le` from `hmem` and
`hup` (19)). `hmem`/`hup` are per-run facts of T1; they are explicit here so T2 carries no
`FilterInit`/`isRun` baggage — T3/T5 discharge them from `h0` via `T1_filter_invariant`.
The strict lower end is deliberate: (9) is strict. Nonemptiness for small θ is NOT part of
T2; it is Lemma 10's (46), used where needed (T3/T10/T5) from `s_θ > 1`.

### IF2-T2b — the backtracking ladder floor (first accepted rung, start α = 1)

```lean
theorem wb_ladder_floor {r lo hi : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hhi : 0 < hi) (hhi1 : hi ≤ 1) (hgap : lo < r * hi)
    (Acc : ℝ → Prop) (hAcc : ∀ α, 0 < α → lo < α → α ≤ hi → Acc α)
    {j : ℕ} (hleast : ∀ i < j, ¬ Acc (r ^ i)) :
    r * hi ≤ r ^ j
```

The filter-side analogue of SQ-1's `sq1_ladder_floor`, simpler in both directions: the
ladder always starts at rung `1` (code: `alpha = 1.0`; WB05 step 4.1 `α_{k,0} = 1`), so
there is no `Δstart` binder and no L5-style start floor — the SQP/IPM asymmetry is real and
recorded in §4 (IL5); and no compatibility clause — every rung is a judgeable trial, so
`hleast` is unconditional rejection of ALL earlier rungs. `hgap` (`lo < r·hi`) is (46)'s
role: the factor-r ladder cannot step over the window. Conclusion `r·hi ≤ r^j`: the
committed rung sits at most one shrink below the window's top. Pure real arithmetic,
induction as in `sq1_ladder_floor` (every rung before the first accepted one is `> hi`);
genuinely cheap, but held as a statement with the rest.

### IF2-T3 — WB05 Lemma 8, the contradiction core

```lean
theorem wb_fTail_false
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → D.toLS.model (R.seq k).x α < 0)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hfreq : ∃ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x) : False
```

The frequently-form names its subsequence in the binder (`hfreq`), per the standing
convention. Proof plan (WB05 Lemma 8's, at the oracle): the tail filter is frozen
(`fTail_width_const`) with a positive θ-margin τ (IF2-PM at the freeze index, via `h0`,
`hL4`); θ → 0 (IF2-T1); every tail step pays `η·pred_k` (`fstep_decrease`), φ is bounded
below (`hL1`) and monotone on the tail, so `pred_k → 0`, and on the frequent subsequence
(where `hIL2` activates once `θ_k ≤ ε₁`) `α_k = R.Δ k → 0`; eventually `α_k < 1`, so
`hIL6`'s ladder gives a LAST REJECTED rung `r^{j−1} = α_k/r ≤ 1`; for large k that rung
satisfies (9) (slope certificate + `α_k/r > α_k > μw·θ_k^{s_θ}` via T2b/(46)), satisfies
(11) (Lemma 7: `α_k/r ≤ ᾱ` eventually, by `hIL7φ` + certificate), and is admissible to the
frozen filter (the (40) case: `hIL7θ` drives `θ(trial) → 0 < τ`) — so it was not rejectable:
contradiction with `hIL6`'s `hleast`. No labelled hypothesis appears; every analytic input
is an IL row.

### IF2-T3c — WB05 Lemma 8's conclusion: the FULL limit on an all-f tail

Same hypothesis block as IF2-T3 except: `hIL2` in the ∀ε packaged form (WB05 Lemma 2's own
shape — see IF2-T5's `hIL2` for the exact binder), and WITHOUT `hfreq`; conclusion

```lean
    Tendsto R.critSeq atTop (𝓝 0)
```

(by contradiction through IF2-T3 at each ε; subsumes any liminf reading — §1 note 2).

### IF2-T10 — WB05 Lemma 10 at the oracle: nonoptimal majors are eventually f-type

```lean
theorem wb_nonopt_eventually_fstep
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    {ε ε₁ ε₂ : ℝ} (hε : 0 < ε) (hε₁ : 0 < ε₁) (hε₂ : 0 < ε₂)
    (hIL2 : ∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    {αmin : ℕ → ℝ}
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j))
    (hαmin : ∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
      αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ) :
    ∀ᶠ k in Filter.atTop, ε ≤ D.crit (R.seq k).x → R.kind k = .fStep
```

Lemma 10's subsequence statement rendered as an eventual implication over all majors (the
constants ε₁, ε₂ are ε-specific, as in Lemma 2 — the theorem is per-ε). Proof plan: θ → 0
(IF2-T1); eventually `θ_k ≤ ε₁` and (46)/(47) hold (`s_θ > 1`), so the window is nonempty
and wider than one r-shrink; T1 supplies `hmem`/`hup` for T2; above the window's lower end
switching HOLDS (certificate), so an h-type accept (¬(9)) would need its committed rung
BELOW `μw·θ^{s_θ}` — but the ladder cannot pass the window (T2 accepts every rung in it,
against `hIL6`'s least-rung clause); a restore would need every rung above `α_min` rejected
(`hIL6R`, WB05 steps 4.2/8), yet `hαmin` ((18)'s third min-term under the slope bound, with
`γ_α ≤ 1` dropped) puts the window rungs above `α_min` — same contradiction. What remains is
`.fStep`.

### IF2-T5 — WB05 Theorem 2: the headline

```lean
theorem wb_theorem2
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M)
    (hL4 : ∀ k, (curM D.toLS (R.seq k)).θ = 0 →
      ∀ α, 0 < α → D.toLS.model (R.seq k).x α < 0)
    {αmin : ℕ → ℝ}
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (R.seq k).x α) ∧
      (∀ k, ε ≤ D.crit (R.seq k).x → (curM D.toLS (R.seq k)).θ ≤ ε₁ →
        αmin k ≤ P.δ * (curM D.toLS (R.seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).θ ≤ (1 - α) * (curM D.toLS (R.seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM D.toLS (R.seq k) α).φ ≤
        (curM D.toLS (R.seq k)).φ - D.pred (R.seq k).x α + Cφ * α ^ 2)
    {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1)
    (hIL6 : ∀ k, ∃ j, R.Δ k = r ^ j ∧
      ∀ i < j, ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ i))
    (hIL6R : ∀ k, R.kind k = .restore → ∀ j : ℕ, αmin k ≤ r ^ j →
      ¬ Acceptable (P.strategy P.openRegion) η D.toLS (R.seq k) (r ^ j)) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      Filter.liminf R.critSeq Filter.atTop = 0
```

(51a) ∧ (51b), unconditionally from the IL rows — no labelled hypothesis, no restore-free
tail cap (Lemma 10 itself rules restores out at criticality). `hIL2` is WB05 Lemma 2's own
∃-form: per ε, named existential constants ε₁ ε₂ with positivity, the slope certificate, and
(18)'s α_min bound — the uniformity over k inside each package is where (G2)–(G5) (the CQ
and compactness content) enter; nothing is hidden in an unnamed constant. Proof plan
(Theorem 2's): (51a) = IF2-T1. (51b): liminf ≥ 0 from `crit_nonneg`; for ≤: by cases on
`∃ᶠ k, R.kind k ≠ .fStep`. If NO (all-f tail): IF2-T3c gives the full limit. If YES: given
ε > 0, IF2-T10's eventual implication forces `D.crit (R.seq k).x < ε` frequently (at the
frequently-non-f indices), so liminf ≤ ε for every ε. Well-definedness bookkeeping (the S3
discipline): `IsBoundedUnder (· ≥ ·)` from `crit_nonneg`; `IsCoboundedUnder (· ≥ ·)` from
the frequent small values — same `Filter.isBoundedUnder_of` / `liminf_le_of_frequently_le` /
`le_liminf_of_le` toolkit as SQ-1's T4, over `Filter.atTop` directly (NeBot free).

## 3. The two run-model branches and what each needs

- **All-f tail** (finitely many augmentations, `|A| < ∞`): IF2-T3/T3c. Needs the frozen
  filter (`fTail_width_const`), its positive margin (IF2-PM ← `hL4`), the telescoping
  (`fstep_decrease` + `hL1`), the certificate (IL2), accuracy (IL7), the ladder (IL6).
- **Infinitely many augmentations**: IF2-T10 (per ε). Needs T1's invariant (from `h0`),
  the window (IL2 + IL7), the ladder (IL6), the restore rule (IL6R + the (18) bound).
  An augmenting major is `.hStep` or `.restore` (`kind_dichotomy` + step 6's "otherwise
  leave the filter unchanged"); both are excluded at criticality for large k.

## 4. The hypothesis list IL1–IL7 (anchors @ f651ed1f8; assert shapes for the Linux replay)

Every constant is a named binder (or a named existential with positivity, where that is
WB05's own statement shape — IL2). File = `src/ipm/ipm_solver_globalization.cpp` unless
noted; `sa.h` = `include/hven/detail/ipm/globalization/switching_acceptance.h`,
`fa.h` = `.../filter_acceptance.h`, `opts` = `include/hven/detail/ipm/ipm_options_fields.h`.

| Row | Content (WB05) | Binders | Anchors @ f651ed1f8 | Assert/test shape |
|---|---|---|---|---|
| IL1 | φ_μ bounded below along the run (Assumption G1's consequence for the fixed-μ phase) | `L` | φ = objective + auxiliary, `:1035-1038`; barrier objective split per `modern_merit.h` | monitor: running min of φ_μ per phase is finite |
| IL2 | Lemma 2: `χ_k ≥ ε ∧ θ_k ≤ ε₁ ⇒ m_k(α) ≤ −ε₂α ∀α ∈ (0,1]` | per-ε `ε₁, ε₂ > 0` (∃-form = Lemma 2's own) | slope = `dirderiv`, `:1043`; model linear: `pred.objective = −α·dirderiv`, `:1069-1071` | NOT code-assertable as stated (ε₂ is an analysis constant). Observable shadow: `dirderiv < 0` at near-feasible, non-converged iterates — probe assert at `:1043` |
| IL3 | (10) linear model + Lemma 1 slope bound `|g_kᵀd_k| ≤ M` | `s, M` | same anchors; `D.toLS.Linear s` is structural in code (the ONE `dirderiv` feeds pred and Armijo) | assert `std::isfinite(dirderiv)`; budget `|dirderiv| ≤ M_budget` per phase |
| IL4 | Lemma 4 (28): `θ_k = 0 ⇒ m_k(α) < 0` | — | code gate: switching requires `m_f > 0`, `:1800`; (28) itself is G3/G5 content | probe: `dirderiv < 0` whenever `theta == 0` and not converged |
| IL5 | step 4.1: ladder starts at α = 1 — **no start-radius floor is needed** (the SQP L5 asymmetry) | — | `alpha = 1.0`, `:1045`; the direction is PRE-SCALED by fraction-to-boundary (`max_primal_dual_step` mutates DXSL, `:982`, `ctx.opts_.fraction_to_boundary`) | structural: assert first trial uses α = 1; the α_max pre-scaling is absorbed into the trial family — see finding F1 |
| IL6 | steps 4.2/4.5: factor-r ladder from 1, commit = FIRST accepted rung; WB05's τ₁ = τ₂ = r | `r` | loop `:1046-1097`; `alpha /= backtrack_divisor` `:1061`,`:1084`; first-accept break `:1079-1082`; defaults r = 1/2, N = 2 (`opts:211-215`) | replay: committed α ∈ {r^j}, all earlier rungs rejected. Findings F2, F3 (the N-cap and the fallback) |
| IL6R | steps 4.2/8 with (18): a restore means every rung ≥ α_min was rejected; `α_min ≤ δθ^{s_θ}/ε₂^{s_φ}` at criticality ((18) third term, γ_α ≤ 1) | `αmin : ℕ → ℝ` | **(18) is deliberately NOT implemented** — `sa.h:80-88` callout; actual trigger: `FeasibilitySwitchRecovery` on UNRESOLVED ladder exhaustion `:1693-1745`, gated by `entry_permitted` (near-feasible guard + budget, `opts:205-210`, default 2/phase) | finding F3 — the shipped restore rule is ladder-exhaustion, not (18); the hypothesis is stated per WB05 and the gap is a FINDING, not a weakened row |
| IL7 | Lemma 3 (27a)/(27b) with Lemma 1's `Md` folded: `θ(x+αd) ≤ (1−α)θ_k + Cθα²`, `φ(x+αd) ≤ φ_k − pred(α) + Cφα²` | `Cθ, Cφ > 0` | trial eval `modern_eval_trial_point` `:1051-1057`; measures mapping `:1033-1038` | NOT code-assertable (Taylor/G1 content); test shape: finite-difference check of both one-sided bounds on sampled accepted steps. Un-evaluable trials: finding F7 |

Where the constraint qualification lives (the R1(d) convention, carried over): in the
uniformity over k of IL2's per-ε packages (Lemma 2 ← (G2)–(G5)) and of IL7's `Cθ, Cφ`
(Lemma 3 ← (G1)). Hypotheses, not theorems; the oracle model proves nothing about them.

Code-vs-WB05 constant map: code (19)/(20)/(21)/(23) [WB06 numbering, `sa.h:11-25`] =
WB05 (9)/(11)/θ_min-θ_max/(18); δ = 1, s_φ = 2.3, s_θ = 1.1, η_φ = 1e-8 (`sa.h:13-20`);
γ_θ = 1e-5, γ_φ = 1e-8 (`fa.h:18-21`); s_θ > 1 and s_φ ≥ 1 hold ✓ (`FilterParams.hsθ/hsφ`).

## 5. Per-accept-type findings — the IPM accept/step-size sites @ f651ed1f8

The exercise mirrors SQ-1's §5 L5 audit. "Satisfies" means: the discipline the §2
statements consume holds at that site as shipped. All in
`src/ipm/ipm_solver_globalization.cpp` unless noted.

**F1 — trial family (all accept types): the fraction-to-boundary pre-scaling.**
`BacktrackingLineSearch` scales DXSL IN PLACE by the fraction-to-boundary step
(`max_primal_dual_step`, `:982`; riskiest-seam note `:961-993`) BEFORE the acceptance
ladder; `generic_line_search` then backtracks α ∈ {1, r, r², …} on the scaled direction.
The oracle's trial family `trial x α` is therefore the SCALED family, and IL2/IL3/IL7's
uniform-in-k constants quantify over it — the interior-point uniformity (α_max,k not
degenerating) is part of IL2's uniformity content, exactly where WB05's barrier adaptation
(§4.3: start from α_max,k) parks the same issue. Not a deviation; a scoping fact the
reviewer should sign off on.

**F2 — f-type accepts: the θ_min switching gate (code (19) vs WB05 (9)).** SATISFIES the
statements on the tail; MIS-CLASSIFIES early majors. `compute_switching_holds` (`:1795-1807`)
tests (9) only when `θ_k ≤ θ_min = 1e-4·max(1, θ₀)` (`:1830-1836`, `sa.h:22-25`) AND
`m_f > 0` — WB05 Remark 4's variant, already flagged "not modelled" in `Filter.lean`'s
switching docstring. Consequence: at `θ_k > θ_min` the code classifies EVERY accept h-type,
including trials where the oracle's (9) holds — such a code h-accept is NOT an oracle
`HStep` (its `¬switching` clause fails), so the run-model transcription of `kind` is
faithful only on the `θ_k ≤ θ_min` tail. θ → 0 ((51a)) makes the gate eventually inactive,
and every §2 asymptotic statement is a tail statement — but a mid-run classified replay must
classify by the CODE's verdict. FINDING (model-faithfulness, early majors
only); not a weakened hypothesis.

**F3 — the ladder cap and the commit-as-is fallback (f/h accepts and the restore trigger).**
DOES NOT SATISFY the reference discipline as shipped, in two coupled ways; this is the IPM
analogue of SQ-1's Δ°-floor finding and the central item of this audit.
(i) The ladder is CAPPED at `max_line_search_backtracks` = **2** by default (`opts:211-212`),
rungs {1, 1/2} at the default divisor 2 (`opts:213-215`). WB05's backtracking is uncapped
(terminating via (18)/Remark 1).
(ii) On ladder exhaustion the rejection is handed to the recovery chain; if it comes back
UNRESOLVED (`kAcceptAsIs` with depth unresolved), either `FeasibilitySwitchRecovery`
switches to restoration (`:1693-1745`) — gated by `entry_permitted`: a NEAR-FEASIBLE
current iterate REFUSES entry, and the per-phase budget (default 2, `opts:205-210`) refuses
beyond it — or the solver COMMITS THE UNTESTED RUNG `r^N` as-is (the `commitFb` fallback;
`Core.lean`'s audit-entry-29 model, `CapStep`/`commitFb`). A committed untested rung is not
an accepted step of the reference relation at all; `FilterCounterexample.lean` already
documents what fails under it.
Consequence for the §2 statements: once `min(ᾱ, c₆·θ_k) < r^N` (i.e. `c₆·θ_k < 1/4` at the
defaults), the acceptance window lies BELOW every tested rung — the shipped default path
can neither f-accept in the window (never reaches it) nor restore per (18) (the trigger is
exhaustion, and near-feasible entry is refused): it commits untested steps. The
acceptance-governed asymptotics (IF2-T3/T10/T5) describe runs whose ladder is deep enough;
at the shipped default N = 2 they stop binding once θ_k < r^N/c₆. FINDING,
quantified; the candidate remediations (raise N for the filter mode; or implement (18) as
the restore trigger) are solver-side decisions, not statement weakenings.

**F4 — h-type accepts: augmentation.** SATISFIES. Augment ONLY on h-accepts
(`:2157-2164`), with the CURRENT iterate's margined pair, strict-dominance blocking
(`fa.h:42-48`, `:53-60`) — exactly the LAWFUL open region `FilterParams.openRegion` (the
T0 erratum is avoided by the code, as `Filter.lean:50-53` already records). The code's
h-progress adds the log10 objective ceiling (`fa.h:25`, `:2072-2088`) to (8a)∨(8b)
(`:2101-2109`): code-stricter, so every code h-accept is an oracle `HStep` — the run model
over-approximates, as designed. One caveat shares F2's tail scope: at `θ_k > θ_min` the
h-classification itself diverges (F2).

**F5 — the filter reset heuristic (runs on EVERY accept).** DOES NOT SATISFY T1's
monotonicity as shipped, boundedly. `register_accepted_step` (`:2136-2153`) clears the
filter after 5 successive filter-caused rejections, at most 5 times per phase
(`fa.h:28-31`). A clear breaks `F_j ⊆ F_k` (T1 (ii)) and Lemma 6's separation argument.
The cap makes it a FINITE perturbation: after the last clear the reference analysis applies
to the tail — `IpmFilterBudget.lean`'s `clears_eventually_stop` is exactly this fact, green.
The §2 statements are stated for the reference (clear-free) run; the finding records that a
shipped run is reference-faithful only from its last clear onward (and per phase).

**F6 — restoration entry/exit.** Entry SATISFIES WB05 step 8's filter discipline: the
optimality filter is augmented with the ENTRY pair before the phase switch
(`notify_switch_to_feasibility`, `:2221-2254`; A ⊇ R as in §3.1). Exit SATISFIES the run
model's `RefStep.restore` shape: the stash is restored and augmented with the EXIT pair
(`notify_switch_to_optimality`, `:2256-2282`), and the exit test
(`is_infeasibility_sufficiently_reduced`, `:2188-2219`) checks membership against the
PRESERVED optimality filter plus the margined entry pair — `r_coh`'s member ∧ hProgress ∧
hUpdate, transcribed. (Positive contrast: the IPM FUNNEL's exit re-base does NOT transcribe
`RefStep.restore` — `Core.lean:166-172`; the filter's does.) Two tolerance-level caveats:
the exit floor `max(κ_resto·θ_ref, feasibility_tol)` can pass a trial the pure relative test
would not (disclosed divergence, `fa.h` header), and the θ_max ceiling retains
feasibility-phase values until the next reset (ditto). Entry REFUSAL (near-feasible or
budget-exhausted) falls back to F3(ii)'s commit-as-is — counted under F3.

**F7 — un-evaluable trials.** A trial that throws `EvaluationError` is REJECTED and the
ladder continues (`:1051-1057`). WB05 (G1) assumes evaluability on the segment; an
eval-error rejection is none of WB05's three causes ((9)/(11)/filter), so `hIL6`'s
"all earlier rungs rejected" clause absorbs it ONLY as a rejection — fine for the floor
(T2b needs rejections, not reasons) but it can defeat T3's last-rejected-rung analysis
(the rung may have been rejected for evaluability, not (39)/(40)). Statement-level
treatment: IL7 presumes evaluable trials (G1); a run with eval-error rejections on the
judged tail is outside the hypotheses. FINDING-level note for replays.

**F8 — adjacent mechanisms outside the judged run model.** SOC re-runs the SAME acceptance
on a corrected direction (`:1466-1495`) — a different trial family mid-major; the watchdog
can resolve a rejection by accepting a relaxed step (resolved `kAcceptAsIs`, `:1711-1722`)
— bypassing the strategy verdict. Both are outside `RefStep`/`CriticalityRun`, as the SQP
watchdog was in SQ-1's audit; replays classifying `kind` must exclude majors these
mechanisms decided (the existing `IpmWatchdog.lean` models the watchdog's own discipline).

**F9 — barrier updates (μ-events).** Scoping, not a deviation: `acceptance_->reset()` runs
per barrier subproblem (`src/ipm/ipm_solver.cpp:4455`, `:7004`), clearing the filter and
re-arming θ_min/θ_max (`:2050-2056`, `:1830-1836`). WB05's analysis is for a FIXED
objective; its barrier reading (§4.3) applies Algorithm I to φ_μ at fixed μ. The IF-2 run
model is therefore ONE barrier subproblem (between μ-events); the infinite-run asymptotics
bind the final/frozen-μ phase or rule-level fixed-μ runs. Cross-μ composition is a separate
(IPM-convergence) question, out of IF-2's scope.

## 6. References and labels

- WB05 (global): Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005). Held in the paper
  store (a working copy outside the repository: `papers-stage3` / `audit/papers`, text in `audit/txt2`). Displays used:
  (8), (9), (11), (12), (13), (18), (19) [up-closedness], (24), (27a)/(27b), (28), (29),
  (30), (31), (36)–(40), (42)/(43), (45)–(47), (51a)/(51b); Lemmas 1–10, Theorems 1–2,
  Remarks 1–4, 7. Consulted directly for this document; the statements transcribe its
  argument structure at the oracle. No UNVERIFIED-AGAINST-SOURCE label is needed for WB05
  itself (the source is held and was read); the label regime on FLT02 (SQ-1) is unaffected.
- WB05b (local): held (`papers-batch6/wachter-biegler-2005-line-search-filter-local-convergence.pdf`),
  NOT consumed.
- WB06 (Ipopt implementation paper, Math. Program. 106(1):25–57): the CODE's constant/display
  numbering (`sa.h`, `fa.h` cite it); used here only for the §4 constant map.
- Code anchors pinned @ f651ed1f8; the `src/ipm` tree read was verified diff-identical to the pin.

## 7. Status

- Green and committed: `Wb05Cert`, `wb_crit_run_theta_tendsto` (IF2-T1), `mem_of_pair_le`.
- Signatures type-checked, AWAITING STATEMENT REVIEW — no proof attempted:
  IF2-PM, T2, T2b, T3, T3c, T10, T5.
- Findings F1–F9 (§5) go to review with the statements; F3 (ladder cap + commit-as-is +
  exhaustion-triggered restoration) is the headline gap, the IPM analogue of SQ-1 §5's
  Δ°-floor findings.
- After approval, the expected proof order is PM → T2b → T2 → T3 → T3c → T10 → T5, with the
  same per-commit green/audit discipline as SQ-1's proof push.

---

## 8. Proof push — 2026-12-14 (statement review @ 9c7dd8293: APPROVED TO PROVE)

All seven are PROVED GREEN in `GlobalizationProofs/FilterCriticality.lean`, in the decided
order PM → T2b → T2 → T3 → T3c → T10 → T5, plus three helpers (`toLS_model`,
`cert_rpow_bound`, `switch_rpow_linear`). Audit: every one lists exactly
`[propext, Classical.choice, Quot.sound]` (or a subset), zero `sorryAx`.

### N1 verdict (T3's switching at the last rejected rung)

The hlin route SUFFICED, exactly as decided. Under `hlin`, (9)'s right side at a
linear model is `(-(α·s))^{s_φ}·α^{1−s_φ} = (−s)^{s_φ}·α` (`switch_rpow_linear`, proved via
`Real.mul_rpow` + `Real.rpow_add`), i.e. strictly increasing linear in α. The committed
rung is an accepted f-step, so (9) holds there; `ρ = α_k/r > α_k` then inherits it by
`mul_lt_mul` on the positive coefficient. No STOP condition arose: (9) IS monotone in α
under hlin. T3's docstring states the route.

### N2 (hL4 gating) — one consequential signature delta

`hL4` is now gated `∀ α, 0 < α → α ≤ 1 → model < 0` in PM, T3, T3c, T5 (T10 never had an
hL4 row). CONSEQUENTIAL DELTA vs the §2 signatures: IF2-PM gained the binder
`hΔ1 : ∀ k, R.Δ k ≤ 1` — the gate must be fed at the committed rung, and PM (unlike
T3/T3c/T5) carries no IL6 ladder row to derive it from. Every consumer derives `hΔ1` from
IL6 (`pow_le_one₀`), so the delta is PM-local and cost-free at the use sites. No other
signature moved.

### N3 — FilterParams fields consumed (direct uses, file line anchors)

| Theorem | Fields consumed directly |
|---|---|
| IF2-PM  | `P.θmax` (:119, base margin via `FilterInit`), `P.hγθ1` (:133, margin positivity), `P.hsθ` (:152, `zero_rpow` at θ=0) |
| IF2-T2b | none (pure ladder arithmetic) |
| IF2-T2  | `P.hδ` (:227, `μw = δ/ε₂^{s_φ} > 0`), `P.hsφ` (:260, `cert_rpow_bound` needs `s_φ ≥ 0`) |
| IF2-T3  | none directly — inherits PM's set; the N1 switching route (`switch_rpow_linear`) constrains `s_φ` not at all |
| IF2-T3c | none directly (calls T3) |
| IF2-T10 | `P.hsθ` (:565, `s_θ − 1 > 0` for the (46)-regime threshold exponent; :657, `zero_rpow` at θ=0), `P.hsφ` (:631, `cert_rpow_bound`) |
| IF2-T5  | none directly (calls T1/T3c/T10) |

Upstream, `wb_crit_run_theta_tendsto` = `WB_theorem1` consumes the γ-margins
(`hγθ0/hγθ1/hγφ0/hγφ1`) and `hsθ` through `Filter.lean`/`FilterFeasibility.lean`; the
table above is this file's own surface.

### F9 disposition

Folded into T5's docstring verbatim scope note: the result is per barrier subproblem
(fixed μ; hven clears the filter at every μ-event, `ipm_solver.cpp:4455`, `:7004`) and
claims nothing across μ updates.

---

## 9. F3 "what the cap costs" — NEGATIVE SIGNATURE (F3 confirmed 2026-12-14)

**SIGNATURE AWAITING DECISION — DO NOT PROVE.** Type-checked (sorry-scratch, exit clean);
nothing of it is committed to the Lean tree. Decided order: written AFTER T5; a decision is taken
on the statement before any proof attempt.

```lean
theorem wb_cap_cost_theta_stall_exists :
    ∃ (P : FilterParams) (D : CritData ℝ) (η : ℝ) (seq : ℕ → St ℝ (Set (ℝ × ℝ)))
      (L : ℝ) (s : ℝ → ℝ) (M Cθ Cφ : ℝ),
      0 < η ∧ η < 1 ∧
      IsRun (CapStep (P.strategy P.openRegion) η D.toLS 2 (1/2)
        (commitFb D.toLS 2 (1/2))) seq ∧
      FilterInit P D.toLS (seq 0) ∧
      (∀ k, L ≤ (curM D.toLS (seq k)).φ) ∧
      D.toLS.Linear s ∧ 0 < M ∧ (∀ k, |s (seq k).x| ≤ M) ∧
      (∀ k, (curM D.toLS (seq k)).θ = 0 →
        ∀ α, 0 < α → α ≤ 1 → D.toLS.model (seq k).x α < 0) ∧
      (∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
        ∀ k α, ε ≤ D.crit (seq k).x → (curM D.toLS (seq k)).θ ≤ ε₁ →
          0 < α → α ≤ 1 → ε₂ * α ≤ D.pred (seq k).x α) ∧
      0 < Cθ ∧ 0 < Cφ ∧
      (∀ k α, 0 < α → α ≤ 1 →
        (trialM D.toLS (seq k) α).θ ≤ (1 - α) * (curM D.toLS (seq k)).θ + Cθ * α ^ 2) ∧
      (∀ k α, 0 < α → α ≤ 1 →
        (trialM D.toLS (seq k) α).φ ≤
          (curM D.toLS (seq k)).φ - D.pred (seq k).x α + Cφ * α ^ 2) ∧
      ∃ θlo, 0 < θlo ∧ ∀ k, θlo ≤ (curM D.toLS (seq k)).θ
```

Row map: the `IsRun (CapStep … 2 (1/2) (commitFb …))` clause is IL5+IL6 REPLACED by the
shipped ladder (start α = 1 structural in `CapStep`; N = 2 cap; commit-untested fallback);
the remaining clauses are IL1 (`L`), IL3 (`Linear` + slope bound `M`), IL4 (gated), IL2
(the per-ε package), IL7θ/IL7φ. Conclusion: θ stays ≥ θlo > 0 — the "(51a) fails" horn of
the brief (stronger than ¬Tendsto); the "χ ≥ ε forever" horn is not needed when θ itself
stalls.

**Classification (standing rule of 2026-12-14): RULE-LEVEL, conditional on the oracle abstraction.**
- SHIPPED FACTS in the statement: the cap N = 2 and divisor 2 (= r = 1/2) are the shipped
  DEFAULTS (`ipm_options_fields.h:211-215`), and `commitFb` is the shipped fallback
  (ladder returns α = r^N, `NoopRecovery` answers `kAcceptAsIs`, `XSL += alpha*DXSL`
  commits — audit entry 29, `generic_line_search :1069-1082`). No value in the planned
  witness is excluded by shipped option validation (lens (d)): the cap and divisor are the
  defaults, the witness measures are finite and θmax-admissible.
- ORACLE ABSTRACTIONS: everything else — the toy measure/trial family, `pred ≡ 0`,
  the IL rows as hypotheses, and the planned witness's IL2 dodge (`ε₁ < θlo`: the run
  never enters the near-feasible region, so Lemma 2's package holds vacuously — honest
  note: WB05's `ε₁` IS near-feasibility, and the cap defeats the FEASIBILITY half of the
  analysis, which needs no criticality certificate).
- The statement therefore claims exactly: the shipped ladder structure (cap + fallback),
  as a RULE, is consistent with permanent infeasibility stall under IL1–IL5, IL7 — i.e.
  the acceptance-governed asymptotics (T5) genuinely NEED the uncapped ladder/restore
  rows. It does NOT claim any shipped solver run stalls (the shipped system has the
  restoration interceptor and the θ_max machinery outside this rule), and it does not
  license any code change — it bounds what the cap costs in the oracle model.

Planned witness (for the eventual proof, recorded for the decision): constant run at
`x = 1`, `meas x = ⟨|x|, 0⟩`-shaped θ-recursion with `trial x α = (1−α)x + 4α²` (Cθ = 4),
`s ≡ 0` (`pred ≡ 0`, so the strict (9) never holds and (8a)/(8b) fail at rungs 1 and 1/2),
`θmax = 6`, fallback moves to `trial(1, 1/4) = 1` — a fixed point; `ε₁ := 1/2 < θlo = 1`.

### §8 addendum (same day): review-lens clarifier

Lens (a) of the tranche-1 review addendum, applied to this doc's own prose: "PROVED GREEN"
above means proved AS STATED — every IF-2 theorem is a CONDITIONAL SCHEMA whose IL rows are
hypotheses about the oracle run (several not code-assertable, §4); none of them is a
solver-run or whole-system claim, and none licenses a code change. T5's docstring now
carries this clarifier verbatim.

### §9 addendum (same day): decided PROVE — proved, with the paired positive

PROVE was decided on the §9 signature, plus a paired positive showing the cap is the sole
cause. Both are green in `FilterCriticality.lean`: `wb_cap_cost_theta_stall_exists` (the §9
signature verbatim) and `wb_uncapped_first_accept_on_cap_witness` (same oracle data, same
state, same η: the uncapped factor-1/2 ladder rejects rungs 0–2 and accepts rung 3, where θ
strictly decreases), with the shared helper `cap_rung_rejected`. Witness upgraded from §9's
sketch to FULL SHIPPED constants (`capP`: γθ = 1e-5, γφ = 1e-8, δ = 1, sθ = 1.1, sφ = 2.3,
θmax = 1e4 — fa.h:18-21, sa.h:13-20, :1830-1836 at θ₀ = 1; `capD`: θ = |x|, φ ≡ 0,
trial(x,α) = (1−α)x + 4α², pred ≡ 0). Margin check requested at review: α = 1/8 CLEARS the
shipped (8a) — trial θ = 7/8 + 4/64 = 15/16 = 0.9375 ≤ 0.99999 = (1 − 1e-5)·1 — while
α = 1/4 does NOT (trial θ = 3/4 + 4/16 = 1 > 0.99999; (8b) needs 0 ≤ −1e-8). So the first
accepting rung of the uncapped ladder is j = 3 (α = 1/8, h-type), one rung past the one the
shipped fallback commits UNTESTED. Classification RULE-LEVEL and the ε₁ < θlo disclosure are
in the theorem's docstring verbatim; it states plainly that the cap defeats the FEASIBILITY
half (Theorem 1), not the optimality half.

## 10. Fix round (faithfulness review, 2026-12-14) — IF-2 side corrections

The review judged IF-2 well calibrated; three touch-ups land here, all same-day:

- **Cap-cost pair, honest η**: the three cap theorems now run the SHIPPED Armijo constant
  `η = ηφ = 1e-8` (`switching_acceptance.h:13-25`) in place of the previous η = 1/2, which was
  NOT a shipped constant — §9's "FULL SHIPPED constants" claim was wrong about η and is
  corrected by this note. η enters no branch of any of the three proofs (the f-branch is
  refuted on (9)'s `m < 0` clause; the h-branch and the accepting rung are η-free), so the
  change is purely the honest constant. "The cap is the sole cause" is tightened to "the sole
  cause OF THIS FIXED POINT": the positive half exhibits one accepted θ-decreasing rung on the
  witness state, not θ → 0. Also disclosed: at θ = 1 the shipped solver would enter
  RESTORATION for the first two ladder exhaustions of a phase (`max_restoration_entries = 2`,
  `ipm_options_fields.h:205-210`), so the modelled commit-untested fallback is the
  POST-REFUSAL one.
- **IL7θ vs constraint regularization (T5 scope)**: IL7θ's `(1 − α)θ` contraction is WB05
  (27a) under EXACT constraint linearization; hven's IPM regularizes the KKT constraint block
  (WB06 (13), `δ_c > 0` on inertia correction), under which the direction solves a PERTURBED
  linearization and the exact contraction need not hold. DISCLOSED in `wb_theorem2`'s
  docstring, not checked against the code: the theorem binds runs whose oracle satisfies IL7θ
  as stated.
- **Positive consistency witness**: `CriticalityModels.wb_theorem2_pos_consistent` adds the
  reviewer-requested model with `θ_k = |x_k| > 0` at every major and one genuine backtrack
  (major 0 rejects α = 1 on the filter's θmax ceiling and commits α = 1/2); the earlier
  `ifRun` witness is relabelled "consistent (DEGENERATE witness)" with its non-exercised
  features listed (θ ≡ 0, α ≡ 1). [Scoped re-review, 2026-12-14:] the positive witness has its
  own non-exercised list (its docstring): the IL2 certificate clause is vacuous (χ = θ makes
  the two gates contradict), `hL4` is vacuous, and `αmin ≡ 0`.

## 11. P-2 — `wb_theorem2` with the IL2 certificate NON-VACUOUS (2026-12-14, reviewed 2026-12-14)

**Reviewed 2026-12-14**: independent review at `50bb2c149`; fix round verified by a diff
check at `418fcb6e7`; the R6 witness `sq1_noSub_propagates_consistent` and the ungated-ladder
lemma were checked at statement level only. Reviewed means the statements and prose
are faithful as scoped, nothing more: not a solver-run convergence claim; a conditional schema
stays conditional. [CHANGED 2026-12-14, flag 4: the heading said "USED". On `if2Run` (all f-steps)
`wb_theorem2` consumes the IL2 rows only inside branches the run does not realize:
`wb_fTail_crit_tendsto`'s `by_contra` branch (`χ ↛ 0`, false here) and, in the unrealized T10
case, the h-step/restore `exfalso` branches. The certificate is non-vacuous: the gate opens at
major 0, so the row is a genuinely true inequality there.]

Module: `GlobalizationProofs/CriticalityFiringModels.lean`. RULE-LEVEL.

`wb_theorem2_cert_fires` re-instantiates `wb_theorem2` on the reviewed run `if2Run`, with
everything the same as `wb_theorem2_pos_consistent` except two choices:
- the IL2 package is `ε₁ = 1`, `ε₂ = ε²`, instead of `ε₁ = ε/2`, which made the gates
  contradictory;
- `αmin k = ¼·θ_k²` is POSITIVE, instead of `αmin ≡ 0`.

The run itself has `θ_k = |x_k| > 0` at every major and one genuine `θmax` backtrack at
major 0. For every `ε ≤ 1` the gate `ε ≤ χ_k ∧ θ_k ≤ ε₁` OPENS at major 0
(`if2_gate_opens`: `χ_0 = θ_0 = 1`). There the certificate `ε²·α ≤ x_k²·α` is a real
inequality, from `ε ≤ |x_k|`. The `αmin` clause holds because `ε₂ ≤ 1` at gated majors.

NOT exercised (PROCESS rule 5):
- `hL4`, which is vacuous at `θ > 0`;
- `hIL6R`: there are no restores, so `αmin` never binds;
- h-steps and filter growth: the filter is frozen at `F₀`;
- any rejection other than the `θmax` membership one, and any backtrack after major 0;
- a gate open on a whole tail, which is inherent;
- `ε > 1`, where the package is vacuous;
- the IL7θ-vs-`δ_c` regularization regime.
