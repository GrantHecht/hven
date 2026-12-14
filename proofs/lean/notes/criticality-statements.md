# SQ-1 criticality / trichotomy — theorem statements for review

Date: 2026-12-14. Status: **APPROVED TO PROVE** (lead's statement review, 2026-12-14) with the
required change R1 and small changes S1–S3 applied in this revision (same day). The shared
`CriticalityRun` skeleton and the cheap green core are in the tree
(`GlobalizationProofs/SqpCriticality.lean`, built and audited); §2's signatures are the approved
proof obligations. Every code anchor is pinned at `m8-api-round` @ f651ed1f8. Every Lean
signature below was type-checked against this tree (elaborated with a `sorry` body in a scratch
file, not committed); they are copy-paste-ready.

Review changes applied (lead, 2026-12-14):
- **R1 (required)**: the per-trial hypotheses hL3/hL7h — and, by the choice recorded under
  SQ1-T2, hL7f too — are restricted to COMPATIBLE trial radii `μc·h_k ≤ Δ`, with `μc > 0` a
  named compatibility constant: for `Δ` below that scale the radius-Δ QP can be infeasible (no
  trial point exists; the unrestricted hL7h contradicted continuity as Δ → 0 at `h_k > 0`,
  against KLV26 Lemma 2's "for d feasible in the QP"). T2's `μ` comes out `≥ μc` in the
  signature; L6's earlier-rung clause asserts rejection only at compatible rungs (an
  incompatible rung is an infeasible QP → restoration request, kind = restore — not a rejected
  rung). The former claim that no constraint-qualification hypothesis appears was WRONG and is
  deleted: the CQ lives in the UNIFORMITY over k of μc, c₁ and the per-trial certificate
  (exactly KLV26's Lemma 3/4 neighbourhood content) — see the L3/L7 rows.
- **S1**: `HBranchCriticality` vacuity/mixed-case notes (§3 and the Lean docstring).
- **S2**: hL5 is consumed on a tail only and is now stated `∀ k ≥ K₀` with `K₀` a binder.
- **S3**: T4 carries the liminf well-definedness (`IsBoundedUnder`) facts explicitly.
- FLT02 standing (lead's ruling): the Mac scratchpad copy has standing and may be consulted for
  structure; the UNVERIFIED-AGAINST-SOURCE label STAYS and is lifted only by the faithfulness
  reviewer. IF-2 stays HELD.

Conditions compliance map (lead, 2026-12-14):
1. Skeleton first, abstract certificate, SQ-1 instantiation only — §1; the IF-2 (filter/WB05)
   instantiation is HELD: nothing filter-specific exists in `SqpCriticality.lean`.
2. Branch coverage and named subsequences — §2 (every `∃ᶠ`/`liminf` names its index set in the
   binder), §3 (the h-branch as the labelled hypothesis `HBranchCriticality`, never absorbed
   into outcome (ii)).
3. L7 added, KLV26's exact form — §4 (L7), §6; all constants are named binders everywhere.
4. L2 is a hypothesis, full stop — §4 (L2). No quasi-Newton claim appears anywhere in this
   work; remark only: exact-Hessian mode relies on KLV26 Assumption 1's compactness.
5. L5 anchored per accept type, findings not weakened hypotheses — §5 (two findings).
6. FLT02 citation discipline — §7 (including a disclosure the lead must rule on).
7. This document is deliverable (b); deliverable (a) is the green module of §1.

## 1. Already green in the tree (module `SqpCriticality`, audited, three allowed axioms only)

Definitions (defs need no proofs; these are the reviewable skeleton):

- `StepKind` — `fStep | hStep | restore`, the per-major classification.
- `CritData X extends PredData X` — SF-1's `pred_df` oracle plus the criticality oracle
  `crit : X → ℝ` with `crit_nonneg`. χ is read as KLV26's optimality measure (GT 2010's π_k);
  it is never computed in Lean.
- `CriticalityRun σ η D` — the strategy-generic classified run: `seq`, `kind`, committed radius
  `Δ` with `Δ_pos`, and per-kind coherence fields (`f_coh`, `h_coh`, `r_coh`) tying each
  classification to the Core relation's constructor at that radius.
- `fIdx`, `hIdx` (index sets), `fFilter := atTop ⊓ 𝓟 fIdx`, `hFilter` (the NAMED subsequence
  filters), `critSeq` (χ along the run).
- `Certified R C` — the ABSTRACT per-step decrease certificate `C : ℝ → ℝ → ℝ → Prop` over
  (χ, Δ, pred), asserted at every accepted f-step.
- `Sq1Cert c₁ κH` — the SQ-1 instantiation: `SqpCauchy.CauchyContract c₁ χ κH Δ pred`,
  GT 2010 (2.24) form; binders `c₁` (safeguard constant) and `κH` (L2's Hessian bound).
- `HBranchCriticality R degenerate` — the LABELLED branch-2 hypothesis, §3.

Proved green (names as audited in `globalization-axioms.txt`):

- `CriticalityRun.isRun` — a classified run is a reference run; all SF-1 conclusions apply.
- `CriticalityRun.fFilter_neBot_iff` — f-filter nontrivial ↔ infinitely many accepted f-steps.
- `CriticalityRun.kind_dichotomy` — frequently-non-f, or an all-f tail (the trichotomy's
  formal case split).
- `CriticalityRun.fstep_decrease` — accepted f-step pays `η·pred_df` (L4 at the oracle).
- `CriticalityRun.fTail_pred_floor_false` — instantiation-free: an all-f tail with
  `pred ≥ p⋆ > 0` and `f` bounded below (L1) is impossible (telescoped divergence).
- `cauchy_pred_floor` — the Cauchy contract's threshold is monotone: χ ≥ ε and Δ ≥ Δ⋆ give
  `pred ≥ c₁·ε·min(ε/(1+κH), Δ⋆)`.
- `sq1_fTail_false` — the SQ-1 f-branch core: all-f tail + `Certified (Sq1Cert c₁ κH)` +
  `ε ≤ χ` + committed-radius floor `Δ⋆ ≤ Δ_k` + L1 → False.
- `sq1_fTail_crit_frequently_small` — positive form: under the same floor,
  `∀ ε > 0, ∃ᶠ k in atTop, kind k = fStep ∧ χ_k < ε` (the frequent indices are accepted
  f-steps, named in the binder).
- `crit_run_h_tendsto` — outcome (a): `h → 0` along EVERY classified funnel run (all majors);
  direct from `isRun` + SF-1's `sqp_KLV_theorem1`.
- `crit_run_width_pos` — τ_k > 0 along every classified funnel run (discharges SQ1-T2's `τlo`
  in an all-f tail, where τ is constant).

The only thing separating the green `sq1_fTail_*` pair from the headline trichotomy is the
committed-radius floor `Δ⋆ ≤ Δ_k`, taken there as a hypothesis. Discharging it from L5+L6+L7 is
exactly SQ1-T2/T2b/T3 below.

**Proof-push status (2026-12-14, same day, after the APPROVED-TO-PROVE ruling):** SQ1-T2
(`sq1_accept_radius`), T2b (`sq1_ladder_floor`), T3 (`sq1_trichotomy`), T4
(`sq1_fTail_liminf`), T5 (`sq1_trichotomy_with_hb`) and the helper
`CriticalityRun.fTail_width_const` are all PROVED GREEN in `SqpCriticality.lean` and audited
(three standard axioms only), with the signatures exactly as revised in §2. SQ1-T6 was ruled
PROVE AS STATED on the hand-back review (lead, same day) and is now PROVED GREEN too, with its
one-line corollary SQ1-T6c (`sq1_carry_forward_fTail_false`) — see its §2 subsection.

## 2. Theorem statements (signatures; one subsection per theorem)

All live in `namespace GlobalizationProofs.SqpCriticality`, `variable {X : Type}`, with
`open Filter Topology SqpQuadratic CriticalityRun`.

### SQ1-T2 — the uniform acceptance interval (KLV26 Lemma 4 analogue at the oracle)

```lean
theorem sq1_accept_radius
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc)
    (hL3 : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {ε τlo : ℝ} (hε : 0 < ε) (hτlo : 0 < τlo) :
    ∃ μ Δacc, μc ≤ μ ∧ 0 < Δacc ∧ ∀ k, ε ≤ D.crit (R.seq k).x → τlo ≤ (R.seq k).s →
      ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
        FStep (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ
```

Hypotheses used: L2+L3 (per-trial certificate, binders c₁/κH, gated at the compatibility scale
`μc·h_k ≤ Δ` — R1(a)), L4 (η ∈ (0,1) is the shared σ), L7 (binders n, m, M, same gate). The
interval is the (3.7)-shaped `μ·h_k ≤ Δ ≤ Δacc` (as reported by KLV26 Lemma 4's
`κ̃·h(x) ≤ Δ_TR ≤ δ̃`); per R1(b) the produced `μ` is `≥ μc` IN THE SIGNATURE, so every radius
the conclusion touches is in the hypotheses' restricted range. The conclusion is a full f-type
acceptance — funnel membership (via L7h and `τlo`), switching (10) (via the certificate against
`δh²` with `h ≤ Δ/μ`), and Armijo (11) (via L7f with `(1−η)·pred ≥ n·M·Δ²`). The certificate is
needed on every COMPATIBLE trial here, not only on accepted steps: the v0.2.1 safeguard's
per-offered-step contract (SqpCauchy C1/C2) — which is why `Certified` (accepted-only) suffices
for the green core but not for the trichotomy.

**hL7f restriction choice (R1(a))**: hL7f is RESTRICTED to the compatible range too.
Justification: below the compatibility scale the radius-Δ QP can be infeasible, so the oracle's
`trial`/`pred` values there are total-function artifacts with no code meaning; asserting (18) of
them would be an assertion about fictitious trials, exactly the defect R1 removed from hL7h. No
proof in this program reads any L7 fact below the gate (T2's interval sits inside it), so the
restriction costs nothing and keeps all three per-trial hypotheses satisfiable by real code on
the same domain.

### SQ1-T2b — ladder localization (first-accepted-rung floor against an interval)

```lean
theorem sq1_ladder_floor {γ Δstart Δacc μ h : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1)
    (hΔs : 0 < Δstart) (hacc : 0 < Δacc) (hμ : 0 ≤ μ) (hh : 0 ≤ h)
    (hgap : μ * h ≤ γ * Δacc) (hstart : μ * h ≤ Δstart)
    (Acc : ℝ → Prop) (hAcc : ∀ Δ, 0 < Δ → μ * h ≤ Δ → Δ ≤ Δacc → Acc Δ)
    {j : ℕ} (hleast : ∀ i < j, μ * h ≤ Δstart * γ ^ i → ¬ Acc (Δstart * γ ^ i)) :
    min Δstart (γ * Δacc) ≤ Δstart * γ ^ j
```

The interval upgrade of `SqpCauchy.accepted_radius_lb` (which took the one-sided `(0, Δacc]`).
Per R1(c), `hleast` asserts rejection only at COMPATIBLE rungs (`μ·h ≤ rung`): in code a rung
below the compatibility scale is an infeasible QP, which is a restoration request
(kind = restore), NOT a rejected rung — the clause no longer silently covers incompatible
rungs. The localization argument survives the weakening: starting from `hstart` the rungs
cannot cross below `μ·h` without first standing in `[μ·h, Δacc]` (where `hAcc` forces
acceptance) or above `Δacc` (whence one γ-shrink stays `≥ γ·Δacc ≥ μ·h` by `hgap`), so every
rung before the first accepted one is in fact compatible and `> Δacc`. `hgap` is what `h → 0`
supplies eventually. With L5 (`Δfl ≤ Δstart`) the bound is the history-independent
`min(Δfl, γ·Δacc)`.

### SQ1-T2c — width positivity

Already proved green: `crit_run_width_pos` (§1). In an all-f tail the width is constant, so
T2's `τlo` is the tail's own (positive) width.

### SQ1-T3 — the trichotomy headline (f-side half of KLV26 Theorem 2)

```lean
theorem sq1_trichotomy
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    -- L1
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    -- L2 (κH) + L3 (c₁, μc): the per-trial SQ-1 certificate at compatible radii (R1)
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc)
    (hL3 : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    -- L5 (Δfl, tail K₀ — S2) + L6 (γ, Δstart, first-accepted-COMPATIBLE-rung — R1(c))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μc * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    -- L7 (n, m, M): KLV26 Lemma 2, displays (18)/(19), at compatible radii (R1)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε →
          ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε)
```

Subsequence clarification (lead condition 2), read directly off the statement:
- the `Tendsto` conclusion ranges over ALL majors (plain `atTop`);
- the first disjunct's `∃ᶠ` ranges over all majors and asserts kind ≠ fStep frequently — the
  NON-f branch, handed to §3, never absorbed;
- the second disjunct's `∃ᶠ` carries `kind k = .fStep` INSIDE the frequently: the small-χ
  indices are accepted f-steps by the statement itself.

Outcome mapping against KLV26 Theorem 2: outcome 1 (restoration fails) and outcome 2 (finite
termination at a KKT point) are outside this run model by construction — a `CriticalityRun` is
an infinite run whose restores are the successful oracle exits; a failing restoration or a
finite stop means no such run exists. Outcome 3's f-side is the second disjunct; its h-side is
§3. Where the constraint qualification lives (R1(d)): in the UNIFORMITY over k of the named
constants — one μc, one c₁, one certificate contract for every iterate of the run. That
uniformity is exactly KLV26's Lemma 3/4 neighbourhood content (compatibility and Cauchy decrease
at a uniform scale near a feasible MFCQ point), carried here as a hypothesis, not proved; see
the L3/L7 rows. The MFCQ caveat of outcome 3 additionally survives in the C++-side reading of χ
(what a small χ certifies at a near-degenerate point).

Proof plan: `kind_dichotomy`; in the all-f tail, by contradiction take ε with eventually χ ≥ ε
on the tail; width constant and positive (`crit_run_width_pos`), `h → 0` (`crit_run_h_tendsto`)
makes T2's interval nonempty and T2b's `hgap`/`hstart` eventually true; T2 (with μ ≥ μc) + T2b
+ L5 give the committed-radius floor `min(Δfl, γ·Δacc)`, which eventually dominates `μc·h_k`,
so hL3 applies at the COMMITTED radius and `cauchy_pred_floor` + `fTail_pred_floor_false`
close. Nothing beyond the statements above plus the green core is needed.

### SQ1-T4 — the liminf reading over the named accepted-f filter

```lean
theorem sq1_fTail_liminf
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc)
    (hL3 : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μc * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep) :
    Filter.liminf R.critSeq R.fFilter = 0
```

The liminf ranges over `R.fFilter = atTop ⊓ 𝓟 R.fIdx` — the accepted-f index filter, named in
the binder; `fFilter_neBot_iff` + the all-f tail make it nontrivial. S3 (well-definedness of
liminf in the conditionally complete ℝ): `critSeq` is bounded below along `fFilter` by 0
(`crit_nonneg` gives `IsBoundedUnder (· ≥ ·) R.fFilter R.critSeq`), and the frequent
below-every-ε values give the matching cobounded fact
(`IsCoboundedUnder (· ≤ ·) R.fFilter R.critSeq`); both are carried as explicit facts inside the
proof (as lemmas if reusable), so the sInf/sSup junk cases of `Filter.liminf` are never
touched.

### SQ1-T5 — the trichotomy under the labelled h-branch hypothesis (full outcome-3 shape)

```lean
theorem sq1_trichotomy_with_hb
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc)
    (hL3 : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μc * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {degenerate : X → Prop} (hHB : HBranchCriticality R degenerate)
    {Kr : ℕ} (hcap : ∀ k, Kr ≤ k → R.kind k ≠ .restore) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
        (R.kind k = .fStep ∧ D.crit (R.seq k).x < ε) ∨
        (R.kind k = .hStep ∧ (D.crit (R.seq k).x < ε ∨ degenerate (R.seq k).x))
```

`hHB` is the LABELLED HYPOTHESIS of §3 — it appears by name in the binder, exactly as the lead
required: any consumer sees that branch 2 is assumed, not proved. `hcap` (an eventual
restore-free tail) is the oracle-level reading of SR-3's shipped entry cap
(`SqpRestorationGuards.entries_le_max`, default 10, `sqp_options.h:544`): in one shipped solve,
kind = restore occurs at most `max_restoration_entries` times, so the hypothesis is a code
fact for shipped runs and a genuine restriction only for rule-level budget-free runs.

### SQ1-T6 — the no-reset alternative. RULED PROVE AS STATED (lead, 2026-12-14) — PROVED GREEN

Added at the lead's request, strictly after T2–T5, signature first; the lead's ruling on the
hand-back review was PROVE AS STATED, and the proof is now green in `SqpCriticality.lean`. The
lead's flagged step was the one needed: `hstart` at major k+1 comes from `hNoSub` at k+1 PLUS
the rung bound `R.Δ(k+1) = Δstart(k+1)·γ^j ≤ Δstart(k+1)` (γ < 1) — NOT from `hcf`, which
enters only to carry the invariant into the next start radius — and the proof uses no
monotonicity of `h`. The theorem's docstring states plainly that `hNoSub` is NOT assertable in
code as stated (`μ` is an analysis constant, produced by SQ1-T2, never computed by the solver);
its role is to identify what the Δ° reset buys.

```lean
theorem sq1_carry_forward_floor
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc : ℝ} (hμ : 0 ≤ μ) (hacc : 0 < Δacc) {K₀ : ℕ}
    (hΔs : ∀ k, K₀ ≤ k → 0 < Δstart k)
    (hcf : ∀ k, K₀ ≤ k → R.Δ k ≤ Δstart (k + 1))
    (hNoSub : ∀ k, K₀ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k)
    (hAcc : ∀ k, K₀ ≤ k → ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hgap : ∀ k, K₀ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ γ * Δacc)
    (hL6 : ∀ k, K₀ ≤ k → ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i)) :
    ∀ k, K₀ ≤ k → min (R.Δ K₀) (γ * Δacc) ≤ R.Δ k
```

Reading: under CARRY-FORWARD (`hcf`: the next major starts at least at the committed radius —
hven's shipped keep-or-grow accept policy) plus the NAMED hypothesis `hNoSub` (the committed
radius never sits below the compatibility scale on the tail), the same all-f-tail floor
`min(Δ_{K₀}, γ·Δacc)` holds by induction with NO Δ° reset: `hNoSub` at k+1 plus
`R.Δ(k+1) ≤ Δstart(k+1)` (a committed rung never exceeds its start) supply T2b's `hstart` at
every major, and T2b propagates the floor through `hcf`. On its truth: the statement appears
TRUE as written (sketch: induction with invariant `min(R.Δ K₀, γ·Δacc) ≤ R.Δ k`; base trivial;
step: `Δstart(k+1) ≥ R.Δ k ≥` invariant, T2b at major k+1 with `hstart` from `hNoSub`/ladder
monotonicity and `hgap` gives `R.Δ(k+1) ≥ min(Δstart(k+1), γ·Δacc) ≥` invariant) — no
counterexample found while type-checking. What this pins down, with
`SqpCauchy.carry_forward_vanishing_run` as the other half: the v0.2.1 Δ° reset buys EXACTLY the
removal of `hNoSub` — the `Δ < μ·h` circularity (a committed radius that slips below the
compatibility scale can keep the next major's whole ladder below it) is the only failure mode
the reset closes; a cheaper guard enforcing `hNoSub` directly would do the same job for the
floor. PROVED GREEN per the ruling, together with the one-line corollary:

**SQ1-T6c (`sq1_carry_forward_fTail_false`)**: T6's floor discharges the committed-radius floor
hypothesis `hΔ` of `sq1_fTail_false` verbatim (at `Δ⋆ = min(Δ_{K₀}, γ·Δacc) > 0`, positive by
the run's `Δ_pos`), so the all-f-tail contradiction — the f-branch conclusion — holds under
carry-forward + `hNoSub` with NO L5. Signature: `sq1_fTail_false`'s hypothesis block (hη, c₁/κH
certificate, all-f tail from K, `ε ≤ χ` on the tail, L1) plus T6's hypothesis block (hγ0, hγ1,
hμ, hacc, hΔs, hcf, hNoSub, hAcc, hgap, gated hL6 on the K₀-tail), conclusion `False`.

## 3. Branch 2 — infinitely many accepted h-steps, finitely many accepted f-steps

The non-f branch of T3's dichotomy splits as:
- **frequently hStep** — the FLT02-Thm-7-first-case branch. Its criticality content is the
  definition (green as a DEFINITION, labelled in its docstring and here):

```lean
def HBranchCriticality {σ : Strategy S} {η : ℝ} {D : CritData X}
    (R : CriticalityRun σ η D) (degenerate : X → Prop) : Prop :=
  (∃ᶠ k in Filter.atTop, R.kind k = .hStep) →
    ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
      R.kind k = .hStep ∧ (D.crit (R.seq k).x < ε ∨ degenerate (R.seq k).x)
```

  **SQ1-HB is a HYPOTHESIS, not a theorem of this tree.** The published argument for it (the
  h-subsequence accumulates at a feasible point that is KKT or fails MFCQ) is FLT02 Theorem 7's
  first case as reported by KLV26 Theorem 2; it needs the Lemma-4/5 neighborhood localization —
  properties of points near a feasible non-KKT MFCQ point — which the oracle run model cannot
  express (χ and pred are per-point oracles; the model has no topology on X). `degenerate` is
  the abstract MFCQ-failure escape of KLV26's outcome 3, carried as an oracle predicate. What
  IS proved on this branch without SQ1-HB: `h → 0` along all majors (`crit_run_h_tendsto`),
  hence along the h-subsequence.

  Two consumer warnings (S1): (i) SQ1-HB is VACUOUS at `degenerate := fun _ => True` — the
  disjunct is then free — so a consumer must instantiate `degenerate` with a real MFCQ-failure
  predicate for the hypothesis to say anything; (ii) SQ1-HB also carries the MIXED case
  (infinitely many accepted f-steps AND infinitely many accepted h-steps): T3's dichotomy hands
  that case over through its FIRST disjunct (frequently non-f), so the f-side theorem makes no
  claim there and SQ1-HB is the only criticality statement covering it.
- **frequently restore** — rule-level only: SR-3's entry cap makes it unreachable in a shipped
  solve (`entries_le_max`; a refused entry ends the solve). T5 takes the eventual restore-free
  tail as the explicit hypothesis `hcap`.

## 4. The hypothesis list L1–L7 (anchors @ f651ed1f8; assert/test shapes for the Linux lane)

Every constant is a named binder; no hypothesis hides a Lipschitz or dimension constant.

**L1 — objective bounded below along the run** (binder `L`).
- Lean: `hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ`.
- Source: consequence of KLV26 Assumption 1 (compact X, C² functions).
- Anchor: none — a mathematical assumption about the instance, not a code property.
- Assert shape: not assertable in general; the Linux battery can monitor `st.ev.f` against a
  fixture-declared lower bound where one is known, as a diagnostic only.

**L2 — model-Hessian bound** (binder `κH`). **A hypothesis, full stop.**
- Lean: the `κH` of `Sq1Cert c₁ κH` (GT 2010's `‖G_k‖` slot) with `0 ≤ κH`.
- Source: KLV26 Assumption 1.3 (`‖H(x)‖₂ ≤ M` on X).
- Anchor: the QP model Hessian is the `qp` object the kernels and `detail::predicted_decrease`
  read (`src/sqp/sqp_solver.cpp:1218-1226`); κH bounds that object's norm per major.
- Assert shape: per-major `HVEN_TESTING` replay computes an inf-norm bound of the assembled H
  and asserts it ≤ κH_config for fixtures that declare one; otherwise logged to the ledger.
- Remark (not a theorem): exact-Hessian mode relies on Assumption 1's compactness for L2.

**L3 — the SQ-1 decrease certificate** (binders `c₁`, `μc`, with L2's `κH`).
- Lean: `Certified R (Sq1Cert c₁ κH)` (accepted steps; enough for the green core) and, for
  T2/T3/T4/T5, the COMPATIBLE-per-trial form (R1(a))
  `hL3 : ∀ k Δ, 0 < Δ → μc·h_k ≤ Δ → Sq1Cert c₁ κH χ_k Δ (pred_k Δ)` with `μc > 0` the named
  compatibility constant: below `μc·h_k` the radius-Δ QP can be infeasible and no trial exists.
- Source: GT 2010 (2.24) (modified Cauchy condition); KLV26 Remark 1 (Cauchy decrease in place
  of the global QP solution); the compatibility scale is KLV26 Lemma 3/4's `κ̃·h(x) ≤ Δ_TR`.
- **Uniform-in-k constants = where MFCQ/compactness enters; hypothesis, not theorem** (R1(d)):
  one μc and one c₁ serving every iterate is exactly the Lemma 3/4 neighbourhood content near a
  feasible MFCQ point. No CQ is proved or discharged anywhere in this program.
- Anchor: the v0.2.1 Cauchy safeguard's contract (SqpCauchy C1/C2) on every offered step class
  — kOptimal, kInexact (`include/hven/detail/sqp/qp_inexact_acceptance.h:39-64`), failed-QP
  (`src/sqp/sqp_solver.cpp:11236-11238`) — against the one `ctx.pred_df`
  (`sqp_solver.cpp:11415-11416`). NOT in the shipped tree at f651ed1f8 (gap (i), `SqpCauchy`).
  Offered steps exist only at QP-feasible radii, so the safeguard's domain IS the compatible
  range — the gate costs the assert nothing.
- Assert shape: the safeguard's own acceptance check is the assert; until it ships, nothing.

**L4 — one `pred_df`, shared σ = η ∈ (0,1)** (binder `η`).
- Lean: built into `CriticalityRun` via `f_coh`/`FStep` at the `PredData` oracle (SF-1 H1/H2);
  `hη0 : 0 < η`, `hη1 : η < 1`.
- Anchor: switching `src/sqp/globalization/funnel.cpp:86`, Armijo `:88-92`, computed once
  `sqp_solver.cpp:11415-11416`, non-finite guard `funnel.cpp:47-52`; σ = 1e-4
  (`include/hven/detail/sqp/globalization/funnel.h:90-113`).
- Assert shape: SF-1's H1/H2 shapes (one computation site; finiteness guard precedes judging).

**L5 — start-of-major radius floor after EVERY accept** (binder `Δfl`): see §5. The contract is
KLV26 §2.3.1: upon acceptance the radius is reset to a value larger than a preset `Δ̄_TR > 0`
(the v0.2.1 Δ° reset, SqpCauchy C3).
- Lean (S2 — only a tail is consumed): `hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k` with `K₀` a binder,
  so the shipped post-restoration-only floor (§5 item 3) is not accidentally demanded of early
  majors.
- Assert shape (once the reset ships): on every accept commit and every restoration resume,
  assert the next major's start radius ≥ Δ° (a validated option > trust_region_min); until
  then the Linux replay can only log the carried radius.

**L6 — first-accepted-COMPATIBLE-rung ladder** (binders `γ`, `Δstart`; R1(c)).
- Lean: `hL6` in T3/T4/T5 — the committed `Δ k` is `Δstart k · γ^j`, and every earlier rung
  THAT IS COMPATIBLE (`μc·h_k ≤ Δstart k·γ^i`) was rejected:
  `∀ i < j, μc·h_k ≤ Δstart k·γ^i → ¬ Acceptable …`.
- What a rung below `μc·h_k` is (R1(c)): NOT a rejected rung. In code an infeasible QP at a
  shrunken radius is a restoration request — the major commits nothing and the run records
  kind = restore (`RefStep.restore` via `r_coh`), so no f/h major's ladder contains such a
  rung before its committed one; the gated clause makes that explicit instead of silently
  asserting rejection of a trial that never existed.
- Anchor: shrink ×`kTrShrinkFactor = 0.5`
  (`include/hven/detail/sqp/globalization/trust_region.h:27`; `shrunk_radius`
  `sqp_solver.cpp:12452-12454`; reject path `:11864`); floor exit `shrink_hits_floor`
  `:12448-12450` and the infeasible-QP exit both become restoration requests (kind = restore,
  not a committed rung).
- Assert shape: replay checks each major's committed radius is `Δstart·2^{−j}` for some j with
  all earlier JUDGED rungs rejected (the driver's loop already enforces this; the assert is a
  transcription check; a rung whose QP was infeasible is not a judged rung).

**L7 — model accuracy, KLV26 Lemma 2's exact displays** (binders `n`, `m`, `M`, with L3's
`μc`): see §6.
- Lean: `hL7f` (display (18)) and `hL7h` (display (19) summed as in Lemma 3), both quantified
  over COMPATIBLE trial radii only (`μc·h_k ≤ Δ` — R1(a)): KLV26 Lemma 2 is stated "for d
  feasible in the QP", and the unrestricted hL7h contradicted continuity as Δ → 0 at
  `h_k > 0`. hL7f carries the same gate by the recorded choice under SQ1-T2 (the oracle's
  values below the scale describe no real trial).
- **Uniform-in-k constants = where MFCQ/compactness enters; hypothesis, not theorem** (R1(d)):
  one (n, m, M) triple for the whole run is KLV26 Assumption 1.3 + the Lemma 2 estimates held
  uniformly — assumed, never derived.
- Anchor: `pred_df` = `detail::predicted_decrease(qp, p)` (`sqp_solver.cpp:1218-1226`);
  `actual_df = st.ev.f - mj.ctx.f_new` (`sqp_solver.cpp:12141`); `h_new` is the judge's l1 row
  measure (`funnel.cpp:63`, `:98` inputs).
- Assert shape (Linux replay, per judged trial — every judged trial is at a QP-feasible, hence
  compatible, radius, so the gate costs the assert nothing): `actual_df >= pred_df - n*M*Δ²`
  and `h_new <= 0.5*n*m*M*Δ²`, with n, m the fixture's dimensions and M a fixture-declared
  curvature constant; the two-sided `|actual_df − pred_df| ≤ n·M·Δ²` may be logged, but only
  the (18)-direction is asserted (it is what the theorem consumes).

## 5. L5 FINDINGS — per accept type at f651ed1f8 (lead condition 5)

Verified by reading the pinned code this pass:

1. **f-type accepts (kAcceptObjectiveStep): L5 NOT satisfied.** The accept-site radius update
   is keep-or-grow only: `src/sqp/sqp_solver.cpp:12127-12147` — on acceptance the radius either
   stays, or grows ×`kTrGrowFactor = 2` capped at `trust_region_max` (`:12146`) under
   `trust_region_grows` (`trust_region.h:37-53`). There is NO reset to a floor Δ°; the radius
   the next major starts from can be arbitrarily small (the carry-forward policy —
   `SqpCauchy.carry_forward_vanishing_run` is its formal consequence). This is gap (ii) of the
   SQ-1 menu entry, confirmed at the accept site itself: the Δ° reset of the v0.2.1 plan is
   NOT in the pinned tree.
2. **h-type accepts (kAcceptFeasibilityStep): L5 NOT satisfied — same site.** The same
   `:12127-12147` block handles both verdicts (the growth rule receives
   `verdict == kAcceptFeasibilityStep` at `:12145` only to widen the GROW condition under
   `kRatioOrFeasibilityStep`); no floor on either verdict.
3. **Post-restoration re-entry: L5 SATISFIED.** `sqp_solver.cpp:8484`
   (`st.delta = restoration_restart_radius()`) with `restoration_restart_radius()` =
   `max(trust_region_min, kRestoreRadiusFactor · Δ_base)` (`:12456-12461`),
   `kRestoreRadiusFactor = 0.1`
   (`include/hven/detail/sqp/globalization/restoration.h:38`), `Δ_base` = `trust_region_initial`
   (or `trust_region_max` when the initial is +inf) — the "≥ 0.1·Δ0" reset, floor
   `max(trust_region_min, 0.1·Δ_base) > 0`.
4. (Adjacent, outside the judged run model:) **the watchdog restore deliberately KEEPS the
   carried radius** — `sqp_solver.cpp:9706-9708` resumes the funnel, and the comment block at
   `:9725-9741` records "`delta` IS ALSO KEPT" as a deliberate difference from the restoration
   resume. Watchdog restores are unjudged commits (SF-3's entries, outside `CriticalityRun`),
   so they do not weaken T3's hypotheses — but any future widening of the run model to unjudged
   commits inherits this as a third L5 gap.

Per the lead's instruction these are findings, not weakened hypotheses: T3/T4/T5 keep L5 as
stated (the repair's contract), and at f651ed1f8 the trichotomy's conclusions are NOT claimed
for shipped accept paths 1–2.

## 6. L7 — the form matched from KLV26 (lead condition 3)

KLV26 Lemma 2 (held journal PDF, re-read this pass), for `d` feasible in the radius-`Δ_TR` QP:

- display **(18)**: `Δf^(k) ≥ Δm_f^(k) − n·(Δ_TR)²·M` — the actual reduction undershoots the
  predicted reduction by at most `n·M·Δ²`. This is ONE-SIDED, not the two-sided
  `|ared − pred| ≤ M·Δ²` of the condition's first suggestion; the Lean hypothesis `hL7f`
  matches (18) exactly (the proof consumes only this direction).
- display **(19)**: `|c_i(x^(k) + d)| ≤ ½·n·(Δ_TR)²·M` per constraint; summed over the `m`
  rows as KLV26 Lemma 3 does, `h(x+d) ≤ ½·n·m·M·Δ²` — the Lean hypothesis `hL7h`.

Constants: `n` (variable dimension), `m` (constraint rows), `M` (KLV26 Assumption 1.3's
uniform Hessian bound — the same letter serves objective and constraints there). All three are
named binders in every signature; none is folded into the others.

## 7. FLT02 correspondence (lead condition 6) — and a disclosure

Citation discipline as ordered: the trichotomy's structure follows **FLT02 Theorem 7 as
reported by KLV26** (KLV26 Theorem 2's proof defers to [16, Theorem 7] with a notation map;
KLV26 Lemma 4 ↔ FLT02 Lemma 5, KLV26 Lemma 3 ↔ FLT02 Lemma 4). The FLT02 correspondence is
marked **UNVERIFIED-AGAINST-SOURCE** in the module header and here. The Lean development is
self-contained: every statement stands on the L1–L7 hypotheses above, none imports an FLT02
fact.

**Disclosure for the lead (2026-12-14):** condition 6's premise was that FLT02 is held on
neither machine. A PDF of FLT02 (SIAM J. Optim. 13(1):44-59) was found in this session's
scratchpad (`papers-batch4/fletcher-leyffer-toint-2002-filter-sqp-global-convergence.pdf`),
i.e. it appears to be held on the Mac after all. It was consulted for the branch structure of
Theorem 7 only (which branch uses which lemma; the all-f-tail summability argument). The
UNVERIFIED-AGAINST-SOURCE label is RETAINED pending the lead's ruling on that copy's standing;
no FLT02 text is copied into the repository.

**Lead's ruling (2026-12-14, statement review):** the Mac copy HAS standing and may be
consulted for structure. The UNVERIFIED-AGAINST-SOURCE label STAYS regardless — it is lifted
only by the faithfulness reviewer, never by this lane.

## 8. Status after the statement review (2026-12-14)

- Proofs of SQ1-T2, T2b, T3, T4, T5: **APPROVED TO PROVE — and LANDED GREEN the same day**
  (see the status note in §1; the T3 plan went through unchanged, with
  `CriticalityRun.fTail_width_const` the one helper added).
- SQ1-T6: ruled PROVE AS STATED (lead, 2026-12-14, hand-back review) — **PROVED GREEN**, with
  the one-line corollary SQ1-T6c (`sq1_carry_forward_fTail_false`): f-branch conclusion under
  carry-forward + `hNoSub` with NO L5.
- The liminf bridge lemmas around `fFilter` (T4's `NeBot`/boundedness bookkeeping — S3).
- The IF-2 (filter/WB05) instantiation of the skeleton — RELEASED, statements-first (lead,
  2026-12-14, hand-back review); its statements document is separate
  (`filter-criticality-statements.md`), judged against WB05 only — no KLV26/funnel material.
- C++-side: the v0.2.1 safeguard (L3) and Δ° reset (L5) themselves, with the §4 assert shapes;
  findings §5 items 1-2 are the shipping gap they close; SQ1-T6 delimits what the
  reset buys against a cheaper `hNoSub` guard.
