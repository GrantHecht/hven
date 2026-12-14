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
  signature; L6's earlier-rung clause asserts rejection only at compatible rungs. [CORRECTED
  2026-12-14, faithfulness review: the original R1(c) prose "an incompatible rung is an
  infeasible QP → restoration request, kind = restore — not a rejected rung" is WRONG about the
  code — an infeasible QP goes to the ELASTIC ladder (`run_elastic_ladder`,
  `sqp_solver.cpp:2044ff`) and the elastic step IS judged (`:11465-11467`); restoration only
  when the ladder is unusable (`:10974-11000`) or via `elastic_funnel_restoration`
  (`:11497-11510`, default on). See the corrected L6 row.] The former claim that no
  constraint-qualification hypothesis appears was WRONG and is deleted: the CQ lives in the
  per-ε tail uniformity of μc, c₁ and the per-trial certificate (compactness covering of
  KLV26 Lemma 4 at the run's feasible non-KKT MFCQ accumulation points supplies only part of
  it — NOT "exactly Lemma 3/4's content": the lemmas give point-dependent constants in a
  NEIGHBOURHOOD of a feasible non-KKT MFCQ point, never one global constant pair, and only on
  the ceilinged range `ξ·h ≤ Δ ≤ ν` of FLT02 (3.7); above ν the rows need more [scoped
  re-review, 2026-12-14]) — see the L3/L7 rows and the 2026-12-14 re-gating note below.
- **S1**: `HBranchCriticality` vacuity/mixed-case notes (§3 and the Lean docstring).
- **S2**: hL5 is consumed on a tail only and is now stated `∀ k ≥ K₀` with `K₀` a binder.
- **S3**: T4 carries the liminf well-definedness (`IsBoundedUnder`) facts explicitly.
- FLT02 standing (lead's ruling): the Mac scratchpad copy has standing and may be consulted for
  structure; the UNVERIFIED-AGAINST-SOURCE label is LIFTED (faithfulness review, 2026-12-14):
  the reviewer verified Theorem 7's branch structure against the SIAM PDF (case 1 pp. 55–56,
  case 2 pp. 56–57), noting KLV26 cites "[16, Lemma 4]" for what is Lemma 5 in the SIAM
  version. IF-2 was later RELEASED (statements-first) and is proved in
  `FilterCriticality.lean`.

**Re-gating (faithfulness review SIGNOFF, 2026-12-14 — finding A, lead co-owned):** the
previous global, χ-ungated hL3/hL7f/hL7h rows were STRICTLY STRONGER than the sources and
unsatisfiable on ordinary runs: KLV26 Lemma 4 (p. 340) / FLT02 Lemma 5 (p. 52) supply the
certificate only in a NEIGHBOURHOOD of a feasible non-KKT MFCQ point, with point-dependent
constants (reviewer's witness: f = x₁ + ½x₂², c = x₁ at (−h, 0) has pred = −h < 0 on every
compatible step with χ = 0, so an ungated hL3 demands 0 ≤ −h; near a KKT point approached from
the infeasible side with λᵀc < 0 the needed μc is unbounded). The three rows are now
PER-ε-PACKAGED: `∀ ε > 0, ∃ K₀ c₁ μc, ∀ k ≥ K₀, ε ≤ χ_k → ∀ Δ ≥ μc·h_k, …`, each package's
constants valid only on the ε-criticality tail; hL6's compatibility gate carries its own
constant μ₆. T2 gained the `K₀` tail index and the ε-gate on its rows and conclusion;
T3/T4/T5 consume the packages at their contradiction's ε. Also recorded under L3: the
certificate applies GT 2010 (2.24) — a TANGENTIAL decrease bound measured from x_k + n_k — to
the TOTAL pred_df, a strictly stronger reading (see the L3 row and `Sq1Cert`'s docstring).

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

[CHANGED 2026-12-14, P-3] The signature block below is the P-3(b) form (§12): every row is
ceilinged at `ν`, the T2 conclusion gains `Δacc ≤ ν`, and the T3/T4/T5 hL3 package gains a
separate above-`ν` clause. The pre-P-3 text is at `df2b4b024`.

```lean
theorem sq1_accept_radius
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {ε : ℝ} (hε : 0 < ε) {K₀ : ℕ}
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc) {ν : ℝ} (hν : 0 < ν)
    (hL3 : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {τlo : ℝ} (hτlo : 0 < τlo) :
    ∃ μ Δacc, μc ≤ μ ∧ 0 < Δacc ∧ Δacc ≤ ν ∧ ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      τlo ≤ (R.seq k).s →
      ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
        FStep (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ
```

Hypotheses used: L2+L3 (per-trial certificate, binders c₁/κH, gated at the compatibility scale
`μc·h_k ≤ Δ` — R1(a) — and, per the 2026-12-14 re-gating, at the tail `K₀ ≤ k` and criticality
level `ε ≤ χ_k`, which also gate the conclusion), L4 (η ∈ (0,1) is the shared σ), L7 (binders
n, m, M, same gates). The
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
Per R1(c), `hleast` asserts rejection only at COMPATIBLE rungs (`μ·h ≤ rung`): below the
compatibility scale the radius-Δ QP can be infeasible and the oracle's trial there describes
no non-elastic code trial, so the clause no longer silently covers incompatible rungs.
[CORRECTED 2026-12-14: in code an infeasible QP is NOT a restoration request — it goes to the
elastic ladder and the elastic step IS judged; see the L6 row. The run model's ladder clause
models non-elastic majors only.] The localization argument survives the weakening: starting from `hstart` the rungs
cannot cross below `μ·h` without first standing in `[μ·h, Δacc]` (where `hAcc` forces
acceptance) or above `Δacc` (whence one γ-shrink stays `≥ γ·Δacc ≥ μ·h` by `hgap`), so every
rung before the first accepted one is in fact compatible and `> Δacc`. `hgap` is what `h → 0`
supplies eventually. With L5 (`Δfl ≤ Δstart`) the bound is the history-independent
`min(Δfl, γ·Δacc)`.

### SQ1-T2c — width positivity

Already proved green: `crit_run_width_pos` (§1). In an all-f tail the width is constant, so
T2's `τlo` is the tail's own (positive) width.

### SQ1-T3 — the trichotomy headline (f-side half of KLV26 Theorem 2)

[CHANGED 2026-12-14, P-3: rows ceilinged at `ν`; hL3 gains the separate above-`ν` clause (§12).]

```lean
theorem sq1_trichotomy
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    -- L1
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    -- L2 (κH) + L3: the per-ε-packaged SQ-1 certificate at compatible radii on an ε-tail
    -- (re-gated 2026-12-14; c₁, μc and the tail index live INSIDE each ε-package)
    {κH : ℝ} (hκH : 0 ≤ κH)
    (hL3 : ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁ μc ν : ℝ), 0 < c₁ ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)))
    -- L5 (Δfl, tail K₀ — S2) + L6 (γ, Δstart, first-accepted-COMPATIBLE-rung — R1(c),
    -- with its OWN code-side gate constant μ₆, split from the packages' constants)
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    {μ₆ : ℝ} (hμ₆ : 0 < μ₆)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    -- L7: KLV26 Lemma 2, displays (18)/(19), per-ε-packaged exactly as L3
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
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
§3. Where the constraint qualification lives (R1(d), re-gated 2026-12-14): in each ε-package's
TAIL uniformity of the named constants — one μc, one c₁, one certificate contract for all
iterates k ≥ K₀(ε) with ε ≤ χ_k — carried here as a hypothesis, not proved. The hL3 row is
STRONGER than the compactness-covering consequence of KLV26 Lemma 4 / FLT02 Lemma 5 at the
run's feasible non-KKT MFCQ accumulation points (the lemmas themselves give only
point-dependent constants in a neighbourhood of one such point, on FLT02 (3.7)'s ceilinged
range `ξ·h ≤ Δ ≤ ν`, for a feasible QP solution): T3 applies hL3 at the committed radius,
which has no ceiling [scoped re-review, 2026-12-14]; see the L3/L7 rows. [CHANGED 2026-12-14, P-3: the rows
now carry the ceiling `ν`. T3 applies the band row at a committed radius `≤ ν` and the
separate above-`ν` clause above it (§12).] The MFCQ caveat of outcome 3 additionally survives in the C++-side reading of χ
(what a small χ certifies at a near-degenerate point).

Proof plan: `kind_dichotomy`; in the all-f tail, by contradiction take ε with eventually χ ≥ ε
on the tail; width constant and positive (`crit_run_width_pos`), `h → 0` (`crit_run_h_tendsto`)
makes T2's interval nonempty and T2b's `hgap`/`hstart` eventually true; T2 (with μ ≥ μc) + T2b
+ L5 give the committed-radius floor `min(Δfl, γ·Δacc)`, which eventually dominates `μc·h_k`,
so hL3 applies at the COMMITTED radius and `cauchy_pred_floor` + `fTail_pred_floor_false`
close. Nothing beyond the statements above plus the green core is needed.

### SQ1-T4 — the liminf reading over the named accepted-f filter

[CHANGED 2026-12-14, P-3: rows ceilinged at `ν`; hL3 gains the separate above-`ν` clause (§12).]

```lean
theorem sq1_fTail_liminf
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {κH : ℝ} (hκH : 0 ≤ κH)
    (hL3 : ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁ μc ν : ℝ), 0 < c₁ ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    {μ₆ : ℝ} (hμ₆ : 0 < μ₆)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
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

[CHANGED 2026-12-14, P-3: rows ceilinged at `ν`; hL3 gains the separate above-`ν` clause (§12).]

```lean
theorem sq1_trichotomy_with_hb
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (hη0 : 0 < η) (hη1 : η < 1)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    {κH : ℝ} (hκH : 0 ≤ κH)
    (hL3 : ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁ μc ν : ℝ), 0 < c₁ ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)))
    {Δfl γ : ℝ} (hΔfl : 0 < Δfl) (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ} {K₀ : ℕ}
    (hL5 : ∀ k, K₀ ≤ k → Δfl ≤ Δstart k)
    {μ₆ : ℝ} (hμ₆ : 0 < μ₆)
    (hL6 : ∀ k, ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ₆ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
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
counterexample found while type-checking. What this pins down [RESTATED 2026-12-14,
faithfulness review]: carry-forward + `hNoSub` SUFFICES for the floor, and the Δ° reset
REMOVES THE NEED for `hNoSub`; whether the reset buys EXACTLY that removal is NOT proved.
`SqpCauchy.carry_forward_vanishing_run` is NOT T6's complement — it fails through a SHRINKING
acceptance threshold (Δacc k = 2^{-(k+1)}), which T6's uniform `hAcc` excludes. What IS
settled: `hNoSub` is genuinely load-bearing —
`CriticalityModels.carry_forward_vanishing_without_floor` exhibits a run satisfying `hcf`,
uniform `hAcc`, `hgap` and gated `hL6` whose committed radii vanish while `hNoSub` fails at
every major, so the remaining rows cannot replace it. Necessity of the reset itself (vs some
other guard) is OPEN. Also note `hcf` itself fails at restoration resumes in shipped code (the
restart radius `sqp_solver.cpp:8484` can be below Δ_k), so the shipped keep-or-grow reading
holds only on restore-free tails. PROVED GREEN per the ruling, together with the one-line
corollary:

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

**L3 — the SQ-1 decrease certificate** (L2's `κH` a global binder; `c₁`, `μc` and the tail
index live inside each ε-package — re-gated 2026-12-14).
- Lean: `Certified R (Sq1Cert c₁ κH)` (accepted steps; enough for the green core) and, for
  T2/T3/T4/T5, the PER-ε-PACKAGED compatible-per-trial form
  `hL3 : ∀ ε > 0, ∃ K₀ c₁ μc > 0, ∀ k ≥ K₀, ε ≤ χ_k → ∀ Δ > 0, μc·h_k ≤ Δ →
  Sq1Cert c₁ κH χ_k Δ (pred_k Δ)`: below `μc·h_k` the radius-Δ QP can be infeasible and the
  oracle's values describe no non-elastic trial; off the ε-criticality tail the sources supply
  nothing (the previously-stated global ungated form was UNSATISFIABLE on ordinary runs —
  pred < 0 happens at legitimate iterates with χ = 0, and μc blows up near KKT points
  approached from the infeasible side; finding A, 2026-12-14).
- Source: GT 2010 (2.24) (modified Cauchy condition); KLV26 Remark 1 (Cauchy decrease in place
  of the global QP solution); the compatibility scale is KLV26 Lemma 3/4's `κ̃·h(x) ≤ Δ_TR`.
  **Total-vs-tangential (labelled 2026-12-14)**: GT 2010 (2.24) (p. 161) bounds the TANGENTIAL
  decrease measured from the normal point x_k + n_k; `Sq1Cert` applies that shape to the TOTAL
  `pred_df`, which includes the normal component's possibly NEGATIVE contribution — a strictly
  stronger reading. The Lean proofs NEED the total-pred form (they pay Armijo/decrease with the
  judged total `pred` via `cauchy_pred_floor`), and only under the ε-gate on the tail.
- **Per-ε tail-uniform constants = where MFCQ/compactness enters; hypothesis, not theorem**
  (R1(d)): the lemmas themselves give point-dependent constants near one feasible non-KKT
  MFCQ point. No CQ is proved or discharged anywhere in this program. [Scoped re-review,
  2026-12-14:] each package is STRONGER than the compactness-covering consequence of KLV26
  Lemma 4 / FLT02 Lemma 5 at the run's feasible non-KKT MFCQ accumulation points. Both lemmas
  hold only on the two-sided range `ξ·h ≤ Δ ≤ ν` of FLT02 (3.7), and they bound A FEASIBLE
  solution `d` of the radius-Δ QP, reaching the committed step only through GLOBAL QP
  optimality. They supply the compatibility scale and a linear decrease on `[μc·h, ν]`. hL3
  has no ceiling (every `Δ ≥ μc·h`), and T3 consumes it at the committed `R.Δ k`, unbounded
  above. Above `ν` the row is either the monotonicity of `Δq` in Δ (global optimality — the
  second missing ingredient named under SQ1-HB in `HBranchCriticality`'s docstring) or the
  v0.2.1 safeguard's Cauchy contract taken as a hypothesis. [CHANGED 2026-12-14, P-3: the
  package now carries the ceiling `ν` and a SEPARATE above-`ν` clause; see §12.]
- Anchor: the v0.2.1 Cauchy safeguard's contract (SqpCauchy C1/C2) on every offered step class
  — kOptimal, kInexact (`include/hven/detail/sqp/qp_inexact_acceptance.h:39-64`), failed-QP
  (`src/sqp/sqp_solver.cpp:11236-11238`) — against the one `ctx.pred_df`
  (`sqp_solver.cpp:11415-11416`). NOT in the shipped tree at f651ed1f8 (gap (i), `SqpCauchy`).
  [CORRECTED 2026-12-14: "offered steps exist only at QP-feasible radii" is FALSE as a blanket
  claim — ELASTIC steps are offered and judged at QP-infeasible radii
  (`run_elastic_ladder`, `sqp_solver.cpp:2044ff`, judged `:11465-11467`); the compatible range
  covers only trials with `elastic_applied == false`.]
- Assert shape [CORRECTED 2026-12-14 — the previous row "the safeguard's own acceptance check
  is the assert" is WRONG as written]: an UNCONDITIONAL per-step assert on the total `pred_df`
  would fire on legitimate iterates (pred < 0 at χ = 0 — reviewer's witness under finding A).
  What is code-measurable for the v0.2.1 safeguard: the TANGENTIAL bound measured from the
  normal point (GT 2010 (2.24)'s own form), or a χ-gated probe (a diagnostic only); restricted
  to trials with `elastic_applied == false`. The Lean rows themselves (ε-tail constants) are
  not assertable. Until a tangential-form safeguard ships, nothing. A tangential-form assert
  does NOT by itself deliver the gated total-pred row [scoped re-review, 2026-12-14]. The
  bridge (not proved in this tree) needs a normal-step bound `‖n_k‖ ≤ κn·h_k`, a bound on
  `∇f` along the run (so the normal component costs at most `C·h_k` of model decrease, `C`
  named from κn, that bound and κH), `μc ≥ 2C/(c₁ε)`, and `h_k` small on the tail.
  [CHANGED 2026-12-14, P-3: the bridge is now PROVED (`SqpCauchyBridge`, §12) with exactly
  these named constants, at constant `c₁/2`.]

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

**L6 — first-accepted-COMPATIBLE-rung ladder** (binders `γ`, `Δstart`, and its OWN gate
constant `μ₆`, split 2026-12-14 from the packages' analysis constants; R1(c)).
- Lean: `hL6` in T3/T4/T5 — the committed `Δ k` is `Δstart k · γ^j`, and every earlier rung
  THAT IS COMPATIBLE (`μ₆·h_k ≤ Δstart k·γ^i`) was rejected:
  `∀ i < j, μ₆·h_k ≤ Δstart k·γ^i → ¬ Acceptable …`.
- What a rung below `μ₆·h_k` is [CORRECTED 2026-12-14, faithfulness review — the previous
  reading "an infeasible QP is a restoration request (kind = restore)" is WRONG about the
  code]: in shipped code an infeasible QP goes to the ELASTIC ladder (`run_elastic_ladder`,
  `sqp_solver.cpp:2044ff`), and the elastic step IS judged (`:11465-11467`); restoration
  happens only when the ladder is unusable (`:10974-11000`) or via
  `elastic_funnel_restoration` (`:11497-11510`, default on). The gated clause therefore does
  NOT describe what happens below the scale — it merely refrains from asserting rejection
  there; elastic-judged majors are outside the clause's reach, and the run model's ladder
  models NON-elastic majors only.
- Anchor: shrink ×`kTrShrinkFactor = 0.5`
  (`include/hven/detail/sqp/globalization/trust_region.h:27`; `shrunk_radius`
  `sqp_solver.cpp:12452-12454`; reject path `:11864`); floor exit `shrink_hits_floor`
  `:12448-12450` becomes a restoration request; the infeasible-QP exit goes to the elastic
  ladder (see above), with restoration only on the ladder-unusable and
  elastic-funnel-restoration paths.
- Assert shape: replay checks each major's committed radius is `Δstart·2^{−j}` for some j with
  all earlier JUDGED NON-ELASTIC rungs rejected — the assert is RESTRICTED to trials with
  `elastic_applied == false` (an elastic-judged rung is a judged rung but not a rung of this
  ladder model); the driver's loop already enforces the transcription.

**L7 — model accuracy, KLV26 Lemma 2's exact displays** (per-ε-packaged with tail index and
own `μc`, exactly as L3 — re-gated 2026-12-14): see §6. [CHANGED 2026-12-14, P-3: each L7
package now also carries a ceiling `ν` (`Δ ≤ ν`). KLV26 Lemma 2 itself has none, so this only
weakens the rows.]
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
- Assert shape (Linux replay, per judged NON-ELASTIC trial) [CORRECTED 2026-12-14: "every
  judged trial is at a QP-feasible radius" is FALSE — elastic steps are judged at
  QP-infeasible radii; the assert is RESTRICTED to trials with `elastic_applied == false`]:
  `actual_df >= pred_df - n*M*Δ²` and `h_new <= 0.5*n*m*M*Δ²`, with n, m the fixture's
  dimensions and M a fixture-declared curvature constant; the two-sided
  `|actual_df − pred_df| ≤ n·M·Δ²` may be logged, but only the (18)-direction is asserted (it
  is what the theorem consumes).

## 5. L5 FINDINGS — per accept type at f651ed1f8 (lead condition 5)

Verified by reading the pinned code this pass:

1. [SUPERSEDED by §10, 2026-12-14] **f-type accepts (kAcceptObjectiveStep): L5 NOT
   satisfied.** The accept-site radius update
   is keep-or-grow only: `src/sqp/sqp_solver.cpp:12127-12147` — on acceptance the radius either
   stays, or grows ×`kTrGrowFactor = 2` capped at `trust_region_max` (`:12146`) under
   `trust_region_grows` (`trust_region.h:37-53`). There is NO reset to a floor Δ°; the radius
   the next major starts from can be arbitrarily small (the carry-forward policy —
   `SqpCauchy.carry_forward_vanishing_run` is its formal consequence). This is gap (ii) of the
   SQ-1 menu entry, confirmed at the accept site itself: the Δ° reset of the v0.2.1 plan is
   NOT in the pinned tree.
2. [SUPERSEDED by §10, 2026-12-14] **h-type accepts (kAcceptFeasibilityStep): L5 NOT
   satisfied — same site.** The same
   `:12127-12147` block handles both verdicts (the growth rule receives
   `verdict == kAcceptFeasibilityStep` at `:12145` only to widen the GROW condition under
   `kRatioOrFeasibilityStep`); no floor on either verdict.

   **Restatement of items 1–2 (2026-12-14, lead's final L5 ruling).** hL5 holds with
   Δfl = trust_region_min on every major the run model represents. A radius collapse is not
   prevented; it becomes a restoration request or one of the finite stops below, all outside the
   infinite-run model. (The stops are listed in §10, FINDING.) What items 1–2 correctly record is
   narrower: the accept site (`:12127-12147`) has no reset to a Δ° above `trust_region_min`, so
   the floor that `hL5` gets is `trust_region_min` (default `1e-10`, engine units), not a
   user-scale Δ°. The sentence "the radius the next major starts from can be arbitrarily small"
   is false at the pin. §10 gives the radius-write census and what a Δ° reset would still add.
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
5. (Added 2026-12-14, faithfulness review — further commits OUTSIDE the run model; `f_coh`
   requires `seq(k+1) = trial(x_k, Δ_k)`, which none of these satisfies:)
   - **SOC-accepted commits**: the committed point is the second-order-corrected trial, not
     `trial(x_k, Δ_k)`;
   - **zero-step commits labelled kAcceptObjectiveStep WITHOUT judgement**
     (`sqp_solver.cpp:11465-11467`);
   - **full-step mode** (`src/sqp/globalization/funnel.cpp:58-60`);
   - **elastic-ACCEPTED commits** (`elastic_applied == true`, judged at
     `sqp_solver.cpp:11465-11467`) [added on the scoped re-review, 2026-12-14]: the committed
     point is the elastic subproblem's step, not the radius-Δ QP trial that `trial`, the L3/L7
     rows and the L6 ladder read (the L6 row's exclusion is one instance of this).
   - **accepted commits later undone by the non-finite rollback**
     (`sqp_solver.cpp:9433-9470`) [added 2026-12-14, P-1/2/3 review R2]: when the next major's
     gradient or subproblem is not finite, the accepted step is rolled back to `x_k` and the
     radius restarts at `½·Δ_k` (`:9452`). No `kind` describes that major.
   A shipped solve containing any of these majors is not a `CriticalityRun`, and T3/T4/T5 say
   nothing about it.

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
KLV26 Lemma 4 ↔ FLT02 Lemma 5, KLV26 Lemma 3 ↔ FLT02 Lemma 4). The UNVERIFIED-AGAINST-SOURCE
label is **LIFTED** (faithfulness review, 2026-12-14): the reviewer verified Theorem 7's
branch structure against the SIAM PDF — case 1 pp. 55–56, case 2 pp. 56–57 — noting KLV26
cites "[16, Lemma 4]" for what is Lemma 5 in the SIAM version. The Lean development remains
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

**Lifted (2026-12-14):** the faithfulness reviewer verified Theorem 7's branch structure
against the SIAM PDF (case 1 pp. 55–56, case 2 pp. 56–57); the label is lifted on that
authority, with the citation note that KLV26's "[16, Lemma 4]" is Lemma 5 in the SIAM
version.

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
- [SUPERSEDED by §10, 2026-12-14] C++-side: the v0.2.1 safeguard (L3) and Δ° reset (L5)
  themselves, with the §4 assert shapes; findings §5 items 1-2 are the shipping gap they close;
  SQ1-T6 delimits what the reset buys against a cheaper `hNoSub` guard.
  **Restatement (2026-12-14):** C++-side, the v0.2.1 safeguard (L3) remains open, with the §4
  assert shapes. `hL5` is not a shipping gap: the shipped floor gives it at
  Δfl = trust_region_min (§5 restatement, §10). A Δ° reset is a question of scale, not of the
  row's validity; §10 lists what it would add over the floor.

## 9. Fix round (faithfulness review SIGNOFF NO → fixes, 2026-12-14)

One fix round on `mac/lean-glob-crit`, per the review's three findings; every correction above
is marked inline with [CORRECTED 2026-12-14] or a re-gating note. Summary:

- **A (blocker, lead co-owned)**: hL3/hL7f/hL7h re-gated to per-ε packages (hIL2 style); T2
  gained the `K₀`/ε gates; T3/T4/T5 re-proved under the packaged rows; hL6's gate constant μ₆
  split out; "exactly Lemma 3/4 content" reworded to the compactness-covering consequence of
  KLV26 Lemma 4 at the run's feasible non-KKT MFCQ accumulation points; the total-vs-tangential
  GT 2010 (2.24) difference labelled in `Sq1Cert` and the L3 row; the L3 assert row corrected
  (an unconditional total-pred assert fires on legitimate iterates — the code-measurable form
  is the tangential bound from the normal point, or a χ-gated probe). **Answer for the v0.2.1
  safeguard design: the Lean proofs need the gated TOTAL-pred form** (they pay the decrease
  accounting with the judged total `pred_df` through `cauchy_pred_floor`), which is exactly why
  the per-step assert cannot be the ungated total-pred inequality.
- **B**: the infeasible-QP → restoration prose corrected everywhere (elastic ladder; judged
  elastic steps; restoration only on ladder-unusable / elastic_funnel_restoration paths);
  planned asserts restricted to `elastic_applied == false`; SOC commits, unjudged zero-step
  kAcceptObjectiveStep commits and full-step mode added to the outside-the-run-model list.
- **C**: T6's reading restated (carry-forward + hNoSub SUFFICES; the reset removes the need
  for hNoSub; exactness/necessity OPEN); the "cheaper guard would do the same job" sentence
  deleted (it contradicted "hNoSub is not assertable"); the load-bearing question settled by
  `CriticalityModels.carry_forward_vanishing_without_floor` (a run with hcf, uniform hAcc,
  hgap, gated hL6, vanishing radii, and ¬hNoSub at every major).

## 10. P-1 — does `hNoSub` propagate from one tail index? (2026-12-14, reviewed 2026-12-14)

**Reviewed 2026-12-14** (§10–§12, P-1/P-2/P-3, and the R1–R9 fix-round marks in them): review by
Opus at `50bb2c149`; fix round verified by the lead's diff check at `418fcb6e7`; the R6 witness
`sq1_noSub_propagates_consistent` and the ungated-ladder lemma were checked by the lead at
statement level only. Reviewed means the statements and prose are faithful as scoped, nothing
more: not a solver-run convergence claim; a conditional schema stays conditional.

Lead's new proof work P-1 (statements-first not required; signatures sent with the result).
Module: `GlobalizationProofs/SqpNoSubPropagation.lean`, built and audited (three standard
axioms). Everything in this section is reviewed 2026-12-14 (provenance above).

**Verdict: PROVED, with one quantifier correction to the sketch.** The sketch's step "L7h ⇒
`h_{k+1} ≤ ½·n·m·M·Δ_k²`; with `h → 0` and `hcf`, `μ·h_{k+1} ≤ Δstart(k+1)`" is right in
direction but needs a case split. Write `C = ½·n·m·M`. The quadratic bound gives
`μ·h_{k+1} ≤ (μ·C·Δ_k)·Δ_k`, which is `≤ Δ_k` only while `μ·C·Δ_k ≤ 1`, and only while
`Δ_k ≤ ν` once the rows carry FLT02 (3.7)'s ceiling (P-3(b)). For a larger committed radius the
bound is too weak (scalar witness: `μ = C = 1`, `Δ_k = 2`, `h_{k+1} = 3 ≤ 4 = C·Δ_k²`, yet
`μ·h_{k+1} = 3 > 2 = Δ_k`). That case is closed by `h`-smallness at the NEXT index:
`μ·h_{k+1} ≤ ν` and `μ·C·(μ·h_{k+1}) ≤ 1` (`noSub_arith`). `h → 0` supplies this only past an
index `K⋆` that depends on the analysis constants `μ`, `C`, `ν` and (for `hgap`) `γ·Δacc`. So
"`hNoSub` once" means once at an index `K₁ ≥ K⋆` that is also past the per-ε package tails.
`K⋆` is not code-known.

**The quantifier is load-bearing (RULE-LEVEL countermodel, below):** a compatible commit before
`K⋆` does not propagate, even with `h → 0`.

### Signatures (type-checked, proved; `namespace GlobalizationProofs.SqpCriticality`)

```lean
theorem noSub_arith {μ C ν Δ hp : ℝ} (hμ : 0 < μ) (hC : 0 < C) (hΔ : 0 < Δ)
    (hquad : Δ ≤ ν → hp ≤ C * Δ ^ 2)
    (hsν : μ * hp ≤ ν) (hsC : μ * C * (μ * hp) ≤ 1) : μ * hp ≤ Δ

theorem sq1_noSub_step
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc μc ν : ℝ} (hμ : 0 < μ) (hacc : 0 < Δacc) (hμc : μc ≤ μ)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    {k : ℕ} (hfk : R.kind k = .fStep)
    (hNoSub : μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k)
    (hL7h : ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hsν : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ ν)
    (hsC : μ * (1 / 2 * n * m * M) * (μ * (curM D.toLS (R.seq (k + 1))).θ) ≤ 1)
    (hcf : R.Δ k ≤ Δstart (k + 1))
    (hgap : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ γ * Δacc)
    (hAcc : ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq (k + 1))).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (k + 1)) Δ)
    (hL6 : ∃ j, R.Δ (k + 1) = Δstart (k + 1) * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq (k + 1))).θ ≤ Δstart (k + 1) * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (k + 1))
          (Δstart (k + 1) * γ ^ i)) :
    μ * (curM D.toLS (R.seq (k + 1))).θ ≤ R.Δ (k + 1) ∧
      min (R.Δ k) (γ * Δacc) ≤ R.Δ (k + 1)

theorem sq1_noSub_propagates
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc μc ν : ℝ} (hμ : 0 < μ) (hacc : 0 < Δacc) (hμc : μc ≤ μ)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    {K₁ : ℕ} (hf : ∀ k, K₁ ≤ k → R.kind k = .fStep)
    {ε : ℝ} (hχ : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x)
    (hL7h : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
        (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hsmall : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ ν ∧
      μ * (1 / 2 * n * m * M) * (μ * (curM D.toLS (R.seq k)).θ) ≤ 1)
    (hcf : ∀ k, K₁ ≤ k → R.Δ k ≤ Δstart (k + 1))
    (hgap : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ γ * Δacc)
    (hAcc : ∀ k, K₁ ≤ k → ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hL6 : ∀ k, K₁ ≤ k → ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hNoSub₁ : μ * (curM D.toLS (R.seq K₁)).θ ≤ R.Δ K₁) :
    ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k ∧
      min (R.Δ K₁) (γ * Δacc) ≤ R.Δ k

theorem sq1_noSub_once_fTail_false   -- SQ1-T6c's shape, hNoSub once
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {c₁ κH : ℝ} (hc : 0 < c₁) (hκ : 0 ≤ κH)
    (hcert : R.Certified (Sq1Cert c₁ κH))
    -- … then exactly sq1_noSub_propagates' block, with (hε : 0 < ε) added …
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) : False

theorem sq1_noSub_of_start_floor
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc Δfl : ℝ} (hμ : 0 ≤ μ) (hacc : 0 < Δacc) (hΔfl : 0 < Δfl)
    {k : ℕ} (hfl : Δfl ≤ Δstart k)
    (hsm : μ * (curM D.toLS (R.seq k)).θ ≤ min Δfl (γ * Δacc))
    (hAcc : ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hL6 : ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i)) :
    μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k ∧ min Δfl (γ * Δacc) ≤ R.Δ k
```

Reading. `sq1_noSub_step` is the sketch with the quantifier repaired. `hNoSub` at `k`, with
`μc ≤ μ`, puts the committed `Δ_k` inside L7h's gate. `noSub_arith` then gives
`μ·h_{k+1} ≤ Δ_k`, and `hcf` gives `≤ Δstart(k+1)`. That is T2b's `hstart` at `k+1`. T2b with
`hgap` then commits `Δ_{k+1} ≥ min(Δstart(k+1), γ·Δacc) ≥ μ·h_{k+1}`. No L5 and no
monotonicity of `h` are used. `sq1_noSub_propagates` is the corollary the lead asked for:
carry-forward + `hNoSub` at ONE index `K₁ ≥ K⋆` + L7h gives the f-branch committed-radius
floor `min(Δ_{K₁}, γ·Δacc)` with no reset. `sq1_noSub_once_fTail_false` is SQ1-T6c with
`hNoSub` assumed once. Its certificate is T6c's, so the comparison with T6c is exact. The
propagated `hNoSub` also opens the L3 gate at every committed tail radius.

### Refutation side — `sq1_noSub_early_index_countermodel` (RULE-LEVEL)

The model `p1Run` is in the P-1 regime. Its states are `Option ℕ`. Every major is an accepted
f-step, `χ ≡ 1`, and `pred = ½·χ·min(χ, Δ) > 0`. The trial is RADIUS-DEPENDENT: from major
`k ≥ 1` a compatible radius reaches a feasible point, and a sub-compatible one goes to the
next iterate. Also `φ ≥ 1`, `h → 0` and `FunnelInit` hold. At `μ = μc = 1`, `γ = 1/2`,
`Δacc = 6`, `ν = 4`, `n = 2`, `m = M = 1`, it satisfies every row of `sq1_noSub_propagates`
from `K₁ = 0`, the certificate in T6c's form, and `hNoSub` at major 0. The one exception is
`hsmall` at majors 1–2: `h` rises from 2 to 3, which L7h allows at every compatible `Δ ≥ 2`.
`hsmall` holds from major 3 on. Yet `hNoSub` fails at EVERY major `k ≥ 1`
(`Δ_k = 2·4^{-k} < h_k = 3·2^{-(k-1)}`), and the committed radii vanish. Once the radius is
below the compatibility scale, `h → 0` does not bring it back.

**Classification: RULE-LEVEL.** This is toy oracle data that no shipped solver produces. In
particular the shipped `trust_region_min` floor exit (FINDING below) would turn the vanishing radii
into a restoration request.

[Added 2026-12-14, review R6.] The "radii vanish" conjunct cannot happen in shipped code,
because the floor intervenes. Reading the model's radii as engine units at the default
`trust_region_min = 1e-10`, the first shrink that would cross the floor is at major 18. This is
the reviewer's count, checked here: `Δ_17 = 2·4^{-17} ≈ 1.16e-10`, and halving it falls below
`1e-10`. The solve then takes one of the outcomes listed in the FINDING below.
`sq1_noSub_early_index_countermodel_ungated_ladder` (proved) shows that the countermodel also
fits an UNGATED first-acceptable-rung ladder: at every major `k ≥ 1`, rungs 0–1 fail Armijo
while switching holds (`p1_rung_rejected`).

### Consistency side — `sq1_noSub_propagates_consistent` (R6, RULE-LEVEL)

The countermodel violates `hsmall`, so it is not a consistency model for
`sq1_noSub_propagates` (PROCESS rule 5). The witness `nsRun` satisfies the theorem's whole
hypothesis set together, `hsmall` included. The theorem's conclusion is then obtained by
applying it.

```lean
theorem sq1_noSub_propagates_consistent :
    FunnelInit p1P nsD.toLS (nsRun.seq 0) ∧
    (∀ k, 0 < (curM nsD.toLS (nsRun.seq k)).θ) ∧
    (∀ L : ℝ, ∃ k, (curM nsD.toLS (nsRun.seq k)).φ < L) ∧
    nsRun.Certified (Sq1Cert (1/2) 0) ∧
    (∀ k, (1 : ℝ) < 1 * (1 / 2 * 2 * 1 * 4) * nsRun.Δ k) ∧
    -- then hf, hχ, hL7h, hsmall, hcf, hgap, hAcc, hL6 (each `∀ k, 0 ≤ k → …`) and hNoSub₁,
    -- verbatim at the constants below, then the theorem's conclusion:
    … ∧
    (∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ nsRun.Δ k ∧
      min (nsRun.Δ 0) (1/2 * (1/2)) ≤ nsRun.Δ k)
```

The witness:
- The state is `(y, z) ∈ ℝ²`, with `θ = |y|`, `φ = z`, `χ ≡ 1` and `pred = ½·min(1, Δ)`.
- The trial is radius-dependent: `(y, z) ↦ (y², z − min(1, Δ) + 2·max(2Δ − 1, 0))`.
- Along the run, `y_k = 2^{-2^{k+1}} > 0` and `z_k = −k/2`, so `φ` is unbounded below.
- Every major is an accepted f-step at `Δ_k = 1/2`. It is reached from `Δstart ≡ 1`, whose
  rung is rejected (Armijo fails, switching holds), so `hcf` holds strictly.
- The funnel constants are `p1P`, with `η = 1/2` and width `τ ≡ 1` (= `FunnelInit`).
- The constants are `K₁ = 0`, `ε = 1`, `γ = 1/2`, `μ = μc = 1`, `Δacc = 1/2`, `ν = 1`,
  `n = 2`, `m = 1` and `M = 4`, so `C = 4`.

`μ·C·Δ_k = 2 > 1` at every major, so the quadratic bound alone is too weak, and `hsmall`'s
second clause carries every step of `noSub_arith`. The ungated certificate also holds. With
`hbdd` dropped, the witness therefore satisfies `sq1_noSub_once_fTail_false`'s other rows too.
`φ` unbounded below is forced: with the certificate and `φ` bounded below, that theorem gives
`False`.

NOT exercised (PROCESS rule 5):
- h-steps and restores, so the width never updates;
- radius variation: the floor `min(Δ_{K₁}, γ·Δacc) = 1/4` never binds, and propagation never
  rescues a falling radius;
- `noSub_arith`'s quadratic branch (`μ·C·Δ_k ≤ 1`) and its above-`ν` branch (`Δ_k > ν`);
- `K₁ > 0`, since `hsmall` holds from major 0;
- a compatibility gate that binds at a committed or rejected rung;
- rejections other than Armijo, and ladders deeper than one rung;
- `ε < 1` with `χ` varying;
- `φ` bounded below, which is inherent once the certificate holds;
- the decoupled product oracle.

### FINDING (code, verified at f651ed1f8): the shipped radius floor already satisfies L5

The pinned radius never goes below `trust_region_min`:
- `trust_region_min` is validated `> 0` and `≤` both `trust_region_initial` and
  `trust_region_max` (`src/sqp/sqp_options.cpp:202-215`).
- Every shrink is guarded by `shrink_hits_floor`
  (`delta * kTrShrinkFactor < trust_region_min`, `src/sqp/sqp_solver.cpp:12448-12450`). The
  guarded sites are: the judged-rejection path (`:11830`, guard before the shrink at `:11864`);
  the routed QP-failure shrink rung (`:11042`, `:11319`, executed at `:10820`); and the
  non-finite rollback (`:9435`, executed at `:9452`).
- Lead's ruling (2026-12-14, verbatim): hL5 holds with Δfl = trust_region_min on every major
  the run model represents. [CHANGED 2026-12-14, flag 3; replaces: "A radius collapse is not
  prevented; it becomes a restoration request or one of the finite stops below, all outside the
  infinite-run model."] A
  radius collapse is not prevented. A floor-triggered restoration that RESUMES at h > 0 is a
  `restore` major inside the run model (r_coh); a restoration that does not resume, and every
  finite stop listed below, is outside the infinite-run model. Either way it ends the all-f tail
  the f-branch theorem reasons about.
- A shrink that would cross the floor is NOT taken. [CORRECTED 2026-12-14, review R1: the
  earlier text listed only "a restoration request or the `kTrustRegionFloor` exit".] Its
  outcomes, by site:
  - **judged reject** (`:11830`): the `kTrustRegionFloor` exit when the point is feasible and
    `pred` is at the rounding floor (`:11833-11837`); otherwise a QN reset and a restoration
    request (`:11847`), which, if not resumed (refused or exited), ends `kFinishRestorationQp`
    (`:11861`);
  - **routed QP failure** (`:11318-11319`): the `kTrustRegionFloor` exit (`:11328-11332`); or
    `kFinishQpFailure` at a feasible point with NO restoration (`:11337-11341`); or a
    restoration request (`:11347`), which, if not resumed, is terminal (`:11363`);
  - **elastic-terminal ladder**: the shrink rung is skipped (`:11041-11043`); then
    `kFinishQpFailure` at a feasible point (`:11070-11074`) or a restoration request
    (`:11077`), which, if not resumed, ends `kFinishRestorationSeed` (`:11111`);
  - **non-finite rollback blocked by the floor** (`:9435`): `kNonFiniteIterate` or
    `kNonFiniteStart`, status `kNumericalError` (`:9494-9504`; on the non-finite-subproblem
    path `:10242-10250`, ending through `:10277`).
- The `kTrustRegionFloor` exit is the terminal feasible-point stop. It is not a restoration.
- The restoration restart radius is `max(trust_region_min, 0.1·Δ_base)` (`:8484`,
  `:12456-12460`).
- The initial radius is `trust_region_initial` (`:6089`), and a warm radius is clamped to
  `[trust_region_min, trust_region_initial]` (`:6091`).
- Accepts keep or grow the radius (`:12146`).

So `Δstart k ≥ trust_region_min > 0` at every major that the run model represents, and T3's
`hL5` holds at `Δfl = trust_region_min` on every tail. §5 items 1–2 say "L5 NOT satisfied …
the radius the next major starts from can be arbitrarily small". As a statement about the Lean
row `hL5 : Δfl ≤ Δstart k` with ANY `Δfl > 0`, that is incorrect at the pin. What those items
correctly record is that there is no reset to a `Δ°` LARGER than `trust_region_min`: a would-be
collapse is converted into a restoration request or a finite stop instead of being prevented.
[UPDATED 2026-12-14, review R3: the lead ruled. §5 items 1–2 and §8 now carry
"[SUPERSEDED by §10, 2026-12-14]", with their original text kept and a restatement added.]

Model caveats on this finding:
- A floor-triggered restoration request that resumes is a `restore` major in the model only
  when `h > 0` (`r_coh` needs `θ > 0`). The `kTrustRegionFloor` exit ends the solve.
- A `+inf` "no trust region" radius is not a real radius, so those majors are outside the
  model.
- The model already excludes SOC, elastic, zero-step, full-step and watchdog commits, and
  accepted commits later undone by the non-finite rollback (`:9433-9470`) (§5 item 5).
- Tolerance gap: the floor test is floating point, and `delta` is in engine units under column
  scaling.
- Scale (rule 7, review R4): the model's `Δ` is in engine (column-scaled) units. At the
  default `trust_region_min = 1e-10` (`include/hven/sqp/sqp_options.h:708`), the regime where
  the floor makes `hNoSub` automatic, `μ·h_k ≤ 1e-10`, lies far below the default
  `common.feasibility_tol = 1e-6` (`include/hven/solver/common_options.h:87`): four orders
  below it at `μ = 1`. A finite solve reaches it, if at all, only long after its convergence
  test already counts the point feasible.

### What a code-side "hNoSub once" condition looks like, and what it discharges

The shape is `sq1_noSub_of_start_floor`: a start radius `Δstart_k ≥ Δfl > 0` at ONE major `k`
at which `μ·h_k ≤ min(Δfl, γ·Δacc)`. Code instances, both already in the pinned tree:
- (a) every major's start radius, with `Δfl = trust_region_min`. Assert shape (`HVEN_TESTING`
  replay): `st.delta >= opts_.trust_region_min` at every major start.
- (b) the first major after a restoration resume, with `Δfl = max(trust_region_min,
  0.1·Δ_base)` (`:8484`). Assert shape: `st.delta == restoration_restart_radius()` on the
  resume path.

**Discharged** once `k` is past `K⋆` and `h_k ≤ min(Δfl, γ·Δacc)/μ`:
- `hNoSub` at that `k`;
- through P-1, `hNoSub` on the whole tail and the committed-radius floor;
- hence SQ1-T6's `hNoSub` row, and the need for any per-accept reset on that tail.

**NOT discharged:**
- the index condition `k ≥ K⋆`, and `h_k ≤ min(Δfl, γ·Δacc)/μ`. Both are analysis-scale and
  not code-checkable. For (b) neither is guaranteed: a restore-free all-f tail can begin before
  `K⋆`, and the countermodel shows that a compatible commit at such an early index does not
  propagate.
- the L3/L7 rows and T2's window (`hAcc`);
- `hcf` across restoration resumes, where the restart can be below `Δ_k`, and across a
  non-finite rollback, which restarts at `½·Δ_k < Δ_k` (`:9452`);
- the elastic, SOC, zero-step, full-step, watchdog and non-finite-rollback exclusions;
- the restore-cap branch.

Instance (a) holds at EVERY major. It therefore meets the index condition automatically, past
the index where `μ·h_k ≤ min(trust_region_min, γ·Δacc)`, which `h → 0` supplies.

### What this decides for v0.2.1 (the lead's question: reset, or only a guard at re-entry?)

1. **The f-branch conclusion of T3 needs NEITHER a Δ° reset NOR a new re-entry guard.** The
   shipped `trust_region_min > 0` floor already satisfies `hL5` (finding above). With the
   floor, `hNoSub` becomes automatic at every major past the index where
   `μ·h_k ≤ min(trust_region_min, γ·Δacc)`. [QUALIFIED 2026-12-14, review R5: this holds for
   the `hL5` ROW only. T3 stays a conditional schema on L3, L6 and L7 and on the run-model
   exclusions; it is not a claim that T3's conclusion holds for shipped solves.]
2. **A re-entry guard ALONE is not a substitute for a floor** (the RULE-LEVEL countermodel).
   One compatible commit before the analysis tail does not keep the radius up. The shipped
   restart radius (`:8484`) is such a one-shot guard.
3. **A Δ° reset changes scale, not validity.** It moves the threshold at which `hNoSub` becomes
   automatic from `trust_region_min/μ` (default `1e-10/μ`) to `Δ°/μ`. P-1 adds that past
   `K⋆`, whose threshold involves `μ`, `C`, `ν` and `γ·Δacc` but NOT the floor, ONE compatible
   commit is as good as a reset for the rest of the tail. So the reset can only matter before
   the first compatible commit past `K⋆`. [QUALIFIED 2026-12-14, review R5: this holds for
   VALIDITY only. A reset still raises the committed-radius floor that P-1 propagates, from
   `min(Δ_{K₁}, γ·Δacc)` to `min(Δ°, γ·Δacc)`; see the list below.]
4. **NOT decided here.** Whether a collapse at `χ ≥ ε` before `K⋆` converts into spurious
   restoration entries (floor-triggered restoration requests; not the `kTrustRegionFloor`
   exit, which is the terminal feasible-point stop) [CORRECTED 2026-12-14, review R1] in
   practice is a quantitative question about finite solves, outside the infinite-run model,
   and is not settled by these proofs. Neither is the necessity of any reset.

**What a KLV26 Δ° reset provides that the shipped floor does not** (review R5, 2026-12-14;
cited by page, section and algorithm number from the held journal copy, Math. Program.
217:323-367, and the held SIAM copy of FLT02):
1. **The same `hL5` at a user-scale Δ°.** KLV26 resets the radius on acceptance to a value above
   a preset `Δ°_TR > 0` (§2.3.1, p. 329), and Algorithm 3 (p. 336) enforces the bound at the
   start of every outer iteration. With `Δfl = Δ°`, the f-tail committed-radius floor
   `min(Δ°, γ·Δacc)` and the per-step decrease it guarantees are at analysis scale. With the
   shipped floor, `Δfl = trust_region_min`, they are at the `1e-10` scale.
2. **No floor inside the ladder at all.** KLV26's trust-region method shrinks until the trial
   is accepted or the QP becomes infeasible, and restores only on an incompatible QP (§2.3.1,
   p. 329). Lemma 5 (p. 340) gives finite termination of the inner iterations. hven's
   floor-triggered restoration request has no analogue in KLV26's trust-region method. (The
   code comment at `sqp_solver.cpp:11826-11829` names "KLV Algorithm 4's alpha_min trigger"
   as its model; in KLV26 that is the LINE-SEARCH Algorithm 4, p. 337.)
3. **Theorem 2's outcome 1 (p. 342) is defined relative to Δ°.** It speaks of compatibility at
   radii of at least `Δ°_TR`. Without a reset that scale is not fixed.
4. **An upward reset after small accepted steps.** Algorithm 3 (p. 336) raises the radius back
   to at least Δ° after an acceptance at a small radius. FLT02 relies on the same property of
   its ρ° in the proof of Theorem 7 (p. 56, the inner loop's starting radius against the
   interval (3.13)). The shipped accept rule only keeps or doubles (`:12146`, with doubling
   gated by `trust_region_grows`), so after a small accepted step the radius can stay small.

## 11. P-2 — a consistency witness that FIRES the certificate (2026-12-14, reviewed 2026-12-14)

Module: `GlobalizationProofs/CriticalityFiringModels.lean`, built and audited. The IF-2 half is
recorded in `filter-criticality-statements.md` §11. Everything here is reviewed 2026-12-14
(§10 provenance) and RULE-LEVEL: toy oracle data, no solver-run claim.

**Witness `sq3Run`** on `ℝ × ℝ`:
- the oracle is `θ = |y|`, `φ = z²`, `χ = |z|` and `pred((y,z), Δ) = ½·χ·min(χ, Δ)`;
- the trial is radius-dependent: `(y, z) ↦ (y², z − min(z, Δ)/2 + max(2Δ − 1, 0)/2)`;
- along the run, `y_k = 2^{-2^{k+1}}` and `z_k = 2^{-(k+1)}`;
- funnel constants are `sqP` (δ = 1), `η = 1/2`, width `τ ≡ 1 = FunnelInit`.

At every major the start rung `Δ = 1` is rejected (`sq3_rung0_rejected`). It is not an f-step,
because the bump makes Armijo fail. It is not an h-step, because switching holds, so `¬switching`
fails. The major then commits `Δ = 1/2` as an f-step with `pred_k = ½·z_k² > 0`.

Rows:
- hL3 (`c₁ = 1/2`, `κH = 0`, `μc = 1`): holds at every radius (`sq3_L3`).
- hL7f (`n = 1`, `M = 4`): holds at every radius (`sq3_L7f`), with the bump absorbed by
  `n·M·Δ²`.
- hL7h (`n = m = 1`, `M = 4`): holds at every COMPATIBLE radius (`sq3_L7h`). Its gate is
  genuinely needed: the bound fails below `Δ = h_k/√2`.
- The packages have tail index `K = 0`, and their gates open wherever `ε ≤ χ_k`. For
  `ε ≤ 1/2` this includes major 0, whose committed radius is compatible (`sq3_gate_opens`).
  [CORRECTED 2026-12-14, review R8: the earlier "fire"/"USED" overstated this.] The rows are
  non-vacuous: the gates open at major 0, so the rows are genuinely true inequalities there.
  T3 consumes rows only inside a contradiction branch no consistent model realizes.

Theorems:
- `sq1_trichotomy_fires_consistent`: T3 instantiated, ending in its second disjunct.
- `sq1_fTail_liminf_fires_consistent`: T4 instantiated, giving `liminf χ = 0` along
  `fFilter`.

NOT exercised (PROCESS rule 5):
- h-steps and restores, so the width never updates, and HB and the restore cap are untouched;
- the realized branch "`χ ≥ ε` on a tail", which is inherent because T3 argues by contradiction
  there;
- package tail indices `K > 0`, and `ε`-dependent constants;
- a compatibility gate that binds at a committed or rejected rung;
- rejections other than Armijo, and ladders deeper than one rung;
- carry-forward and growth (`Δstart ≡ Δfl = 1`);
- `κH = 0`;
- a certificate with slack: it is tight (`pred` equals the contract value);
- the decoupled product oracle;
- any regime above a ceiling `ν`: the rows hold at all radii, so the P-3(b) above-ν row is
  satisfied trivially.

## 12. P-3 — the tangential bridge, and the ν ceiling on the rows (2026-12-14, reviewed 2026-12-14)

### P-3(a) — the tangential → gated-total-pred bridge (`SqpCauchyBridge.lean`)

These are the lead's named constants, all binders:
- `κn` — the normal-step bound `‖n_k‖ ≤ κn·h_k`;
- `G` — the bound on `∇f`, `‖g_k‖ ≤ G`;
- `κH` — L2;
- `hb` — the `h` level used to linearize the quadratic normal cost;
- `C = κn·(G + ½·κH·κn·hb)`;
- `μc = max(μt, 2C/(c₁ε), 1)`, so `μc ≥ 2C/(c₁ε)`;
- "`h` small on the tail" means `h_k ≤ min(hb, c₁ε²/(2(C+1)(1+κH)))`.

The output constant is `c₁/2`.

```lean
theorem normal_model_cost {E : Type*} [NormedAddCommGroup E] [InnerProductSpace ℝ E]
    (g nstep : E) (q : E → ℝ) {G κH κn h : ℝ}
    (hG : ‖g‖ ≤ G) (hκH : 0 ≤ κH)
    (hq : |q nstep| ≤ κH * ‖nstep‖ ^ 2) (hn : ‖nstep‖ ≤ κn * h) :
    -(G * (κn * h) + 1 / 2 * κH * (κn * h) ^ 2) ≤ -(inner ℝ g nstep + 1 / 2 * q nstep)

theorem tangential_total_bridge {c₁ κH ε χ Δ h C μc pN pT : ℝ}
    (hc : 0 < c₁) (hκ : 0 ≤ κH) (hε : 0 < ε) (hχ : ε ≤ χ) (hΔ : 0 < Δ) (hh : 0 ≤ h)
    (htang : Sq1Cert c₁ κH χ Δ pT) (hnorm : -(C * h) ≤ pN)
    (hμc : 2 * C / (c₁ * ε) ≤ μc) (hgate : μc * h ≤ Δ)
    (hsmall : 2 * C * (1 + κH) * h ≤ c₁ * ε ^ 2) :
    Sq1Cert (c₁ / 2) κH χ Δ (pN + pT)

theorem sq1_tangential_bridge_package {σ : Strategy S} {η : ℝ} {D : CritData X}
    (R : CriticalityRun σ η D)
    (hh0 : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0))
    {c₁ κH : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH)
    (pN pT : X → ℝ → ℝ)
    (hsplit : ∀ k Δ, D.pred (R.seq k).x Δ = pN (R.seq k).x Δ + pT (R.seq k).x Δ)
    {μt : ℝ}
    (htang : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (pT (R.seq k).x Δ))
    {G κn hb : ℝ} (hG : 0 ≤ G) (hκn : 0 ≤ κn) (hhb : 0 < hb)
    (hnormal : ∀ k Δ, 0 < Δ → μt * (curM D.toLS (R.seq k)).θ ≤ Δ →
      -(G * (κn * (curM D.toLS (R.seq k)).θ) +
        1 / 2 * κH * (κn * (curM D.toLS (R.seq k)).θ) ^ 2) ≤ pN (R.seq k).x Δ) :
    ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁' μc : ℝ), 0 < c₁' ∧ 0 < μc ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ →
          Sq1Cert c₁' κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)
```

Also in the module:
- `sq1_tangential_bridge_ceil_package`: the same output in P-3(b)'s two-part form, with
  `ν = 1`.
- `sq1Cert_anchor_mono` and `above_row_of_monotone`: the two routes to the above-`ν` clause.
- `sq1_trichotomy_tangential`: T3 with its hL3 row replaced by the bridge hypotheses. `h → 0`
  comes from `crit_run_h_tendsto`.

**What the v0.2.1 safeguard's assert is justified by.** A per-step tangential assert (GT 2010
(2.24) shape, measured from the normal point; code-measurable, restricted to trials with
`elastic_applied == false`), plus three run-level facts:
- `‖n_k‖ ≤ κn·h_k`, which can be logged;
- `‖∇f‖ ≤ G`, which can be logged;
- `h → 0`, which is a theorem for funnel runs.

Together these deliver the gated total row. `κn`, `G` and the tail are not code-known.

Disclosure (rules 7/8): the model norm is Euclidean (`InnerProductSpace ℝ E`). The code's
trust region is l∞ and its `h` is l1, so the conversion factors must be folded into `κn`, `G`
and `κH`.

Disclosure (rule 8, same point; review R9, 2026-12-14): `htang` is stated with
`χ_k = crit(x_k)`, the measure at the current point. GT 2010 (2.24) uses `π_k` at the normal
point `x_k + n_k`. The two differ by `O(‖n_k‖)` for a Lipschitz measure, which is itself not
stated. An assert taken at the normal point therefore discharges `htang` only up to that gap,
and no named row closes it. Constraint qualification (rule 6) enters through the EXISTENCE of a
finite `κn` with `‖n_k‖ ≤ κn·h_k` on the tail. It is assumed, never derived.

### P-3(b) — the ν ceiling (STATEMENT CHANGE to T2/T3/T4/T5 and the models)

Source:
- KLV26 Lemma 4 holds on `ξ·h(x) ≤ Δ_TR ≤ ν`.
- In FLT02 Lemma 5 this range is (3.7), printed `µ·h(c(x)) ≤ ρ ≤ κ` in the SIAM version.
  The lead's `ξ·h ≤ Δ ≤ ν` is the KLV26 notation.
- FLT02 defines the ceiling as the least of several analysis constants, so it is analysis-small
  and not choosable.

The changes:
- **Rows.** Every hL3/hL7f/hL7h package gains its own `ν > 0` and the gate `Δ ≤ ν`. For L7
  this only weakens the row: KLV26 Lemma 2 has no ceiling.
- **Above `ν` — the route chosen.** hL3's package gains a SEPARATE second clause:
  `∀ k ≥ K, ε ≤ χ_k → μc·h_k ≤ ν → ∀ Δ > ν, Sq1Cert c₁ κH χ_k ν (pred_k Δ)`. That is the
  contract value frozen at `ν`, at every radius above it, gated by the compatibility of `ν`
  itself.

Why this route rather than a radius cap:
- It is a common consequence of both sources the scoped re-review named, so assuming it is
  weaker than assuming either. Monotone `Δq` (global QP optimality) with the band row at `ν`
  gives it (`above_row_of_monotone`). The safeguard's Cauchy contract at the radius `Δ` gives
  it (`sq1Cert_anchor_mono`). [CORRECTED 2026-12-14, review R7.]
- A cap is not faithful. Shipped radii are capped by `trust_region_max`. The proof would need
  `R.Δ k ≤ ν`, which ties a code option to an analysis constant that is not choosable. Capping
  the committed radius in the MODEL would change the run model away from the code.
- T6/T6c/T2b are UNCHANGED: they consume no L3/L7 row.

**NEW T2 signature (verbatim):**

```lean
theorem sq1_accept_radius
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη0 : 0 < η) (hη1 : η < 1)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {ε : ℝ} (hε : 0 < ε) {K₀ : ℕ}
    {c₁ κH μc : ℝ} (hc₁ : 0 < c₁) (hκH : 0 ≤ κH) (hμc : 0 < μc) {ν : ℝ} (hν : 0 < ν)
    (hL3 : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ))
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    (hL7f : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    {τlo : ℝ} (hτlo : 0 < τlo) :
    ∃ μ Δacc, μc ≤ μ ∧ 0 < Δacc ∧ Δacc ≤ ν ∧ ∀ k, K₀ ≤ k → ε ≤ D.crit (R.seq k).x →
      τlo ≤ (R.seq k).s →
      ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
        FStep (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ
```

**NEW hL3/hL7 rows of T3/T4/T5** (the rest of each signature is unchanged; §2's blocks are
updated and marked):

```lean
    (hL3 : ∀ ε, 0 < ε → ∃ (K : ℕ) (c₁ μc ν : ℝ), 0 < c₁ ∧ 0 < μc ∧ 0 < ν ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ)) ∧
      (∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x → μc * (curM D.toLS (R.seq k)).θ ≤ ν →
        ∀ Δ, ν < Δ → Sq1Cert c₁ κH (D.crit (R.seq k).x) ν (D.pred (R.seq k).x Δ)))
    (hL7f : ∀ ε, 0 < ε → ∃ (K : ℕ) (n M μc ν : ℝ), 0 < n ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          D.pred (R.seq k).x Δ - n * M * Δ ^ 2 ≤
            (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ)
    (hL7h : ∀ ε, 0 < ε → ∃ (K : ℕ) (n m M μc ν : ℝ),
      0 < n ∧ 0 < m ∧ 0 < M ∧ 0 < μc ∧ 0 < ν ∧
      ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x →
        ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
          (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
```

How T3 uses them:
- the ceilings merge to `νA = min(ν₃, ν_f, ν_h)`;
- T2 runs at `νA` and returns `Δacc ≤ νA`;
- the committed-radius floor `min(Δfl, γ·Δacc) ≤ γ·Δacc ≤ ν₃`;
- at a committed radius `R.Δ k ≤ ν₃`, T3 uses the band row;
- at `R.Δ k > ν₃` it uses the above-`ν` clause, with `μ₃·h_k ≤ γ·Δacc ≤ ν₃` on the tail.
  `cauchy_pred_floor` closes both cases at the same `p⋆`.

Re-proved models, all green:
- `sq1_trichotomy_consistent`, `sq1_trichotomy_with_hb_consistent` and
  `sq1_trichotomy_pos_consistent`, with `ν = 1` (still vacuous; marked);
- `sq1_trichotomy_fires_consistent` and `sq1_fTail_liminf_fires_consistent`, with `ν = 1`. The
  above-`ν` clause holds by monotone `pred` (`sq3_L3_above`) but is never consumed, since the
  committed radius is `1/2`.

**Statement-change edits to reviewed text.** All are marked `[CHANGED 2026-12-14, P-3]`:
- `SqpCriticality.lean`: the module header L3/L7, `Sq1Cert`, and the T2, T3, T4 and T5
  docstrings;
- `CriticalityModels.lean`: three model docstrings;
- this document: the §2 blocks for T2–T5, the T3 reading, and the §4 L3 row (twice) and L7 row.
