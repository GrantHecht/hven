import GlobalizationProofs.SqpQuadratic
import GlobalizationProofs.SqpCauchy

/-!
# SQ-1 layer 3, part 1: the shared CriticalityRun skeleton and its cheap green core

Menu entry SQ-1 layer 3 (`proofs/lean/notes/globalization-menu.md` §2), the criticality /
trichotomy program, APPROVED-WITH-CONDITIONS (2026-12-14); the statement review came back
APPROVED TO PROVE the same day with changes R1 + S1–S3, applied here and in the statements
document. Code pinned at `m8-api-round` @ f651ed1f8. This file holds the SKELETON, the cheap
green core, and — as the approved proof push lands — the SQ-1 trichotomy theorems themselves;
the reviewed signatures with hypothesis anchors live in
`proofs/lean/notes/criticality-statements.md` (the repo stays sorry-free throughout).

**Published references.** KLV26 = Kiessling, Leyffer & Vanaret, Math. Prog. B 217:323–367
(2026) [held]: Theorem 2 (the three-outcome trichotomy), Lemmas 2–5, Remark 1 (Cauchy-point
decrease in place of the global QP solution), §2.3.1 (the on-acceptance radius reset to
`Δ̄_TR > 0`). GT 2010 (2.24) [held] is the certificate's form (see `SqpCauchy`). The trichotomy's
structure follows FLT02 Thm 7 (Fletcher, Leyffer & Toint, SIAM J. Optim. 13(1):44–59) as
reported by KLV26 (KLV26 Theorem 2's proof: "follows directly from the proof of [16, Theorem 7]"
with a notation map). The UNVERIFIED-AGAINST-SOURCE label (approval condition 6) is LIFTED
(2026-12-14): the faithfulness review verified the branch structure against the SIAM FLT02 PDF
— Theorem 7 case 1 pp. 55–56, case 2 pp. 56–57 — noting that KLV26 cites "[16, Lemma 4]" for
what is Lemma 5 in the SIAM version.

**Conditional schemas, not solver-run claims.** Every trichotomy-family theorem below (T3, T4,
T5) is a conditional schema: the L-rows are hypotheses about the oracle run, several of them
not code-assertable, and nothing here claims the shipped solver satisfies them. The theorems
license a mathematical direction, never a specific code change.

**The run model.** `CriticalityRun` is `SqpQuadratic`'s run model (reference runs of the Core
relation at the `pred_df` oracle) upgraded with the three things layer 3 needs and SF-1 did not:
1. a CLASSIFICATION of each committed major (`kind k ∈ {fStep, hStep, restore}`) with per-kind
   coherence fields — so "along accepted f-steps" is a formal index set, not prose;
2. the committed trial index `Δ k` read as the RADIUS of the radius-limited QP whose full step
   major `k` committed (`PredData`'s `α`, as SF-1 reads it);
3. the criticality ORACLE `crit` (`CritData` extends `PredData`): χ_k, read as KLV26's
   optimality measure (GT 2010's π_k), never computed in Lean. Like `pred`, it is a per-point
   real number the C++ side computes; the Lean theorems consume only the per-step contract.

The skeleton is parameterized by an ABSTRACT per-step decrease certificate
(`CriticalityRun.Certified`, any `C : ℝ → ℝ → ℝ → Prop` over (χ, Δ, pred)); only the SQ-1
instantiation `Sq1Cert c₁ κH` — the `SqpCauchy.CauchyContract` in GT 2010 (2.24) form — is
given here. The IF-2 (filter / W&B05) instantiation was HELD until the skeleton review
(approval condition 1) and RELEASED statements-first on 2026-12-14; it lives in
`FilterCriticality.lean` + `notes/filter-criticality-statements.md` — nothing
filter-specific appears below.

**Branches (approval condition 2).** The FLT02-Thm-7-style argument this program proves at the
oracle covers the branch "χ ≥ ε along an all-f tail": its cheap core is green below
(`sq1_fTail_false`, `sq1_fTail_crit_frequently_small` — with the per-f-accept radius floor as an
explicit hypothesis; discharging that floor from L5+L6+L7 is the long proof,
`criticality-statements.md` SQ1-T2/T2b/T3). The OTHER branch — infinitely many accepted h-type
steps with only finitely many accepted f-steps — is NOT absorbed: its criticality content is the
LABELLED HYPOTHESIS `HBranchCriticality` (see its docstring), and `kind_dichotomy` is the formal
case split. A frequently-restore run is the third sub-case: rule-level only — one shipped solve
caps restoration entries (`SqpRestorationGuards.entries_le_max`, default 10), so a run with
infinitely many restores is unreachable in a shipped solve.

**Hypotheses L1–L7** (full list, anchors and assert shapes: `criticality-statements.md` §4; the
constants of every hypothesis are named binders — nothing is folded into an unnamed Lipschitz
constant):
L1. `f` bounded below along the run (binder `L`; KLV26 Assumption 1's consequence).
L2. Model-Hessian bound `‖H_k‖ ≤ κ_H` (binder `κH`) — a hypothesis, full stop. Remark, not a
    theorem: exact-Hessian mode relies on KLV26 Assumption 1's compactness for it.
L3. The SQ-1 decrease certificate at (c₁, χ_k, κ_H, Δ): on accepted f-steps
    (`Certified (Sq1Cert c₁ κH)`), and — for the trichotomy — PER-ε-PACKAGED and GATED
    (2026-12-14 faithfulness review): for each criticality level ε > 0 there exist a tail
    index K₀ and constants c₁, μc > 0 valid on `k ≥ K₀` at `ε ≤ χ_k`, on every COMPATIBLE
    offered trial `μc·h_k ≤ Δ` (review change R1: below that scale the radius-Δ QP can be
    infeasible and no trial exists). The ungated global form previously used here is strictly
    stronger than the sources and unsatisfiable on ordinary runs (pred can be negative at
    feasible-side-approached near-KKT points with χ = 0, and the needed μc is unbounded near a
    KKT point approached from the infeasible side). The per-ε tail uniformity of μc and c₁ is
    a hypothesis, not a theorem, and the row is STRONGER than what KLV26 Lemma 4 (p. 340) /
    FLT02 Lemma 5 (p. 52) supply even after compactness covering at the run's feasible
    non-KKT MFCQ accumulation points (scoped re-review, 2026-12-14): both lemmas hold only on
    the two-sided range `ξ·h ≤ Δ ≤ ν` of FLT02 (3.7), and they bound A FEASIBLE solution `d`
    of the radius-Δ QP, reaching the committed step only through GLOBAL QP optimality. They
    supply the compatibility scale and a linear decrease on `[μc·h, ν]`. hL3 has no ceiling
    (every `Δ ≥ μc·h`), and T3 consumes it at the committed `R.Δ k`, unbounded above. Above
    `ν` the row is either the monotonicity of `Δq` in Δ (global optimality — the second
    missing ingredient named in `HBranchCriticality`) or the v0.2.1 safeguard's Cauchy
    contract taken as a hypothesis. [CHANGED 2026-12-14, P-3: the "no ceiling" sentence no
    longer holds. Each package now carries its own ceiling `ν` (KLV26 Lemma 4's
    `ξ·h ≤ Δ_TR ≤ ν`; FLT02 (3.7), printed `µh ≤ ρ ≤ κ` in the SIAM version), and the band row
    holds on `[μc·h, ν]` only. Above `ν` a SEPARATE clause of the same package states
    `Sq1Cert c₁ κH χ_k ν (pred_k Δ)` for `Δ > ν`, gated by `μc·h_k ≤ ν`: the contract value
    frozen at `ν`. Both named sources imply it: monotone `Δq` with the band row at `ν`
    (`SqpCauchyBridge.above_row_of_monotone`), or the safeguard's contract at `Δ`
    (`SqpCauchyBridge.sq1Cert_anchor_mono`). T3 consumes the band row when `R.Δ k ≤ ν` and the
    above-`ν` clause otherwise.] The contract shape is the v0.2.1 safeguard's (`SqpCauchy`
    C1/C2); see `Sq1Cert`'s docstring for the total-vs-tangential caveat against
    GT 2010 (2.24).
L4. Switching (10) and Armijo (11) read the ONE `pred_df` with σ = η ∈ (0,1) (SF-1's H1/H2;
    `funnel.cpp:86`, `:88-92`, computed once `sqp_solver.cpp:11415-11416`).
L5. Start-of-major radius floor `Δ° ≤ Δstart k` on a tail `k ≥ K₀` (review change S2) after
    EVERY accept type — per-accept-type anchors and the two shipped-code FINDINGS in
    `criticality-statements.md` §5: at f651ed1f8 f-accepts and h-accepts carry NO floor
    (keep-or-grow, `sqp_solver.cpp:12127-12147`); the restoration re-entry DOES (`:8484`,
    `max(trust_region_min, 0.1·Δ_base)`, `:12456-12461`, `restoration.h:38`). L5 is the v0.2.1
    Δ° reset's contract (SqpCauchy C3), KLV26 §2.3.1's "reset to a value larger than a preset
    Δ̄_TR > 0".
L6. The committed radius is the first accepted COMPATIBLE rung of the shrink ladder
    `Δstart·γ^j`, γ = 1/2 (`trust_region.h:27`, `sqp_solver.cpp:12452-12454`, reject path
    `:11864`); the compatibility gate carries its OWN code-side constant `μ₆`, split from the
    packages' analysis constants (2026-12-14). CORRECTED (faithfulness review, 2026-12-14): in
    shipped code an infeasible QP is NOT automatically a restoration request — it goes to the
    elastic ladder (`run_elastic_ladder`, `sqp_solver.cpp:2044ff`) and the elastic step IS
    judged (`:11465-11467`); restoration happens only when the ladder is unusable
    (`:10974-11000`) or via `elastic_funnel_restoration` (`:11497-11510`, default on). The
    gated clause therefore models the sub-compatible rungs of NON-elastic majors only; any
    planned replay assert on the ladder is restricted to trials with
    `elastic_applied == false`.
L7. Model accuracy, KLV26 Lemma 2's exact displays (binders n, m, M all named), at COMPATIBLE
    trial radii only (R1), per-ε-packaged with tail index and own μc exactly as L3 (2026-12-14):
    (18) `Δf ≥ Δm_f − n·M·Δ²` and (19, summed as in Lemma 3) `h(x+d) ≤ ½·n·m·M·Δ²`.
    [CHANGED 2026-12-14, P-3: both L7 packages now carry their own ceiling `ν` too
    (`Δ ≤ ν`). KLV26 Lemma 2 itself has no ceiling, so this only WEAKENS the rows. T2 consumes
    them on `[μ·h, Δacc]` with `Δacc ≤ ν`.]

The theorems below consume only L1, L4 and (via the certificate) L2+L3 — the cheap half; L5–L7
enter the signatures of the statements document.
-/

namespace GlobalizationProofs

namespace SqpCriticality

open Filter Topology SqpQuadratic

/-- Classification of one committed major of the reference run: an accepted f-type step
(KLV26 (10)∧(11), width untouched), an accepted h-type step (¬(10)∧(12), width update (13)),
or a restoration-oracle step (the collapsed restoration phase of SF-1's run model). -/
inductive StepKind
  | fStep
  | hStep
  | restore
  deriving DecidableEq

/-- The criticality oracle: SF-1's `pred_df` oracle (`PredData`) extended by the per-point
criticality measure `crit = χ`, read as KLV26's optimality measure (GT 2010's `π_k`). How the
C++ side computes χ is NOT modelled — only that it is one nonnegative real per point, consumed
through the per-step certificate (`Certified`). This is the same simplification `pred` makes. -/
structure CritData (X : Type) extends PredData X where
  crit : X → ℝ
  crit_nonneg : ∀ x, 0 ≤ crit x

variable {X S : Type}

/-- The induced line-search data (SF-1's `PredData.toLS` through the parent). -/
def CritData.toLS (D : CritData X) : LSData X := D.toPredData.toLS

/-- **The shared CriticalityRun skeleton** over any acceptance strategy `σ` (approval condition 1:
the skeleton is strategy-generic; SQ-1 instantiates it at the funnel, IF-2's filter
instantiation is HELD). A classified run: `seq` is the state sequence, `kind k` the
classification of the commit from state `k`, `Δ k` the committed trial radius, and the three
coherence fields tie each classification to the Core relation's constructor at that radius —
so a `CriticalityRun` IS a reference run (`isRun`) that additionally knows, formally, which
majors are accepted f-steps. Restores carry no radius meaning (the oracle point `y` is
existential, as in `RefStep.restore`). -/
structure CriticalityRun (σ : Strategy S) (η : ℝ) (D : CritData X) where
  seq : ℕ → St X S
  kind : ℕ → StepKind
  Δ : ℕ → ℝ
  Δ_pos : ∀ k, 0 < Δ k
  f_coh : ∀ k, kind k = .fStep →
    FStep σ η D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k), (seq k).s⟩
  h_coh : ∀ k, kind k = .hStep →
    HStep σ D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k),
        σ.hUpdate (seq k).s (curM D.toLS (seq k)) (trialM D.toLS (seq k) (Δ k))⟩
  r_coh : ∀ k, kind k = .restore →
    ∃ y, 0 < (curM D.toLS (seq k)).θ ∧ σ.member (seq k).s (D.toLS.meas y) ∧
      σ.hProgress (seq k).s (curM D.toLS (seq k)) (D.toLS.meas y) ∧
      seq (k + 1) = ⟨y, σ.hUpdate (seq k).s (curM D.toLS (seq k)) (D.toLS.meas y)⟩

namespace CriticalityRun

variable {σ : Strategy S} {η : ℝ} {D : CritData X}

/-- A classified run is a run of the reference relation: every conclusion of the SF-1 layer
(invariant, width monotonicity, h → 0) applies to it verbatim. -/
theorem isRun (R : CriticalityRun σ η D) : IsRun (RefStep σ η D.toLS) R.seq := by
  intro k
  cases hk : R.kind k with
  | fStep =>
    obtain ⟨hstep, heq⟩ := R.f_coh k hk
    rw [heq]
    exact RefStep.f _ _ (R.Δ_pos k) hstep
  | hStep =>
    obtain ⟨hstep, heq⟩ := R.h_coh k hk
    rw [heq]
    exact RefStep.h _ _ (R.Δ_pos k) hstep
  | restore =>
    obtain ⟨y, hθ, hm, hp, heq⟩ := R.r_coh k hk
    rw [heq]
    exact RefStep.restore _ y hθ hm hp

/-- The accepted-f index set: "along accepted f-steps" is a statement about THIS set. -/
def fIdx (R : CriticalityRun σ η D) : Set ℕ := {k | R.kind k = .fStep}

/-- The accepted-h index set. -/
def hIdx (R : CriticalityRun σ η D) : Set ℕ := {k | R.kind k = .hStep}

/-- The filter of large accepted-f indices, `atTop ⊓ 𝓟 fIdx`: every liminf/limsup claim
"along accepted f-steps" ranges over THIS filter, named in the binder (approval condition 2 — the
subsequence is part of the statement, never implicit). -/
def fFilter (R : CriticalityRun σ η D) : Filter ℕ := Filter.atTop ⊓ Filter.principal R.fIdx

/-- The filter of large accepted-h indices. -/
def hFilter (R : CriticalityRun σ η D) : Filter ℕ := Filter.atTop ⊓ Filter.principal R.hIdx

/-- The criticality sequence of the run: `χ_k = crit(x_k)`. -/
def critSeq (R : CriticalityRun σ η D) : ℕ → ℝ := fun k => D.crit (R.seq k).x

/-- The f-filter is nontrivial exactly when accepted f-steps are infinite — the bridge between
the frequently form the theorems use and the named-filter form the liminf corollaries use. -/
theorem fFilter_neBot_iff (R : CriticalityRun σ η D) :
    R.fFilter.NeBot ↔ ∃ᶠ k in Filter.atTop, R.kind k = .fStep :=
  Filter.frequently_iff_neBot.symm

/-- **The abstract per-step decrease certificate** (approval condition 1): `C χ Δ pred` is whatever
the instantiation asserts of an accepted f-step's predicted decrease, as a function of the
criticality oracle's value, the committed radius and the committed `pred_df`. `Certified R C`:
every accepted f-step of the classified run carries it. SQ-1's instantiation is `Sq1Cert`;
IF-2's is HELD. -/
def Certified (R : CriticalityRun σ η D) (C : ℝ → ℝ → ℝ → Prop) : Prop :=
  ∀ k, R.kind k = .fStep → C (D.crit (R.seq k).x) (R.Δ k) (D.pred (R.seq k).x (R.Δ k))

/-- **The run-level dichotomy behind the trichotomy's case split** (approval condition 2): every
classified run has frequently-non-f majors, or an all-f tail. Nothing analytic — the formal
fork at which the FLT02-style all-f-tail argument (`sq1_fTail_false` and the statements
document's SQ1-T3) separates from the h-branch (`HBranchCriticality`). -/
theorem kind_dichotomy (R : CriticalityRun σ η D) :
    (∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep) ∨ ∃ K, ∀ k, K ≤ k → R.kind k = .fStep := by
  by_cases h : ∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep
  · exact Or.inl h
  · right
    rw [Filter.not_frequently] at h
    simp only [not_not] at h
    rw [Filter.eventually_atTop] at h
    exact h

/-- **Per-step Armijo decrease at the oracle** (L4): an accepted f-step decreases the judged
objective by at least `η·pred_df` — KLV26 (11) read through SF-1's one-value oracle. -/
theorem fstep_decrease (R : CriticalityRun σ η D) {k : ℕ} (hk : R.kind k = .fStep) :
    η * D.pred (R.seq k).x (R.Δ k) ≤
      (curM D.toLS (R.seq k)).φ - (curM D.toLS (R.seq (k + 1))).φ := by
  obtain ⟨hstep, heq⟩ := R.f_coh k hk
  have harm : (trialM D.toLS (R.seq k) (R.Δ k)).φ ≤
      (curM D.toLS (R.seq k)).φ + η * -(D.pred (R.seq k).x (R.Δ k)) := hstep.2.2
  have hcur : curM D.toLS (R.seq (k + 1)) = trialM D.toLS (R.seq k) (R.Δ k) := by
    rw [heq]; rfl
  rw [hcur]
  linarith

/-- **The all-f-tail contradiction at an abstract pred floor** (the skeleton's share of the
FLT02-Thm-7-style branch; instantiation-free). If from some index on every major is an accepted
f-step whose committed `pred_df` is at least a fixed `p⋆ > 0`, and the judged objective is
bounded below along the run (L1), the run cannot exist: each tail step pays `η·p⋆` and the
telescoped total diverges. The instantiations' only job is to produce `p⋆` from their
certificate — SQ-1's does in `sq1_fTail_false`. -/
theorem fTail_pred_floor_false (R : CriticalityRun σ η D) (hη : 0 < η)
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {pstar : ℝ} (hp : 0 < pstar)
    (hpred : ∀ k, K ≤ k → pstar ≤ D.pred (R.seq k).x (R.Δ k))
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) : False := by
  have hdec : ∀ k, K ≤ k →
      η * pstar ≤ (curM D.toLS (R.seq k)).φ - (curM D.toLS (R.seq (k + 1))).φ := by
    intro k hk
    have h1 := R.fstep_decrease (hf k hk)
    have h2 := mul_le_mul_of_nonneg_left (hpred k hk) hη.le
    linarith
  have htel : ∀ N : ℕ,
      (curM D.toLS (R.seq (K + N))).φ ≤ (curM D.toLS (R.seq K)).φ - N * (η * pstar) := by
    intro N
    induction N with
    | zero => simp
    | succ n ih =>
      have hd := hdec (K + n) (Nat.le_add_right K n)
      have heq : K + (n + 1) = (K + n) + 1 := by omega
      rw [heq]
      push_cast
      linarith
  obtain ⟨N, hN⟩ := exists_nat_gt (((curM D.toLS (R.seq K)).φ - L) / (η * pstar))
  have hpos : 0 < η * pstar := mul_pos hη hp
  rw [div_lt_iff₀ hpos] at hN
  have h1 := htel N
  have h2 := hbdd (K + N)
  nlinarith

end CriticalityRun

/-! ## The SQ-1 instantiation: the Cauchy-contract certificate -/

/-- **SQ-1's per-step decrease certificate**: the `SqpCauchy.CauchyContract` in GT 2010 (2.24)
form at the criticality oracle's value — `pred ≥ c₁·χ·min(χ/(1+κH), Δ)` — with the safeguard
constant `c₁` and the model-Hessian bound `κH` (L2) as named binders. L2 is a hypothesis, full
stop; remark (not a theorem): hven's exact-Hessian mode relies on KLV26 Assumption 1's
compactness for it.

**Total-vs-tangential (faithfulness review, 2026-12-14):** GT 2010 (2.24) (p. 161) bounds the
TANGENTIAL model decrease, measured from the normal point `x_k + n_k`; this predicate applies
that bound shape to the TOTAL `pred_df` of the judged step, which includes the normal
component's possibly NEGATIVE contribution — a strictly stronger reading than the source.
The Lean theorems consume the certificate through `cauchy_pred_floor`, i.e. they NEED the
total-pred form (the Armijo/decrease accounting pays with the judged total `pred`), and only
under the ε-criticality + tail gates of the re-gated rows. Consequence for the v0.2.1
safeguard: an UNCONDITIONAL per-step assert on total `pred` would fire on legitimate iterates
(e.g. `f = x₁ + ½x₂²`, `c = x₁` at `(−h, 0)`: every compatible step has `pred = −h < 0` with
`χ = 0`). What is code-measurable is the tangential bound from the normal point, or a χ-gated
probe (a diagnostic only: the row's ε-tail constants are not code-known); until a
tangential-form safeguard ships, nothing. A tangential-form assert does NOT by itself deliver
the gated total-pred row this predicate states. The bridge (not proved in this tree) needs a
normal-step bound `‖n_k‖ ≤ κn·h_k`, a bound on `∇f` along the run (so the normal component
costs at most `C·h_k` of model decrease, `C` named from κn, that bound and κH),
`μc ≥ 2C/(c₁ε)`, and `h_k` small on the tail. [CHANGED 2026-12-14, P-3: the bridge is now
proved in `SqpCauchyBridge`, with exactly these named constants, at constant `c₁/2`.] -/
def Sq1Cert (c₁ κH : ℝ) : ℝ → ℝ → ℝ → Prop :=
  fun χ Δ pred => SqpCauchy.CauchyContract c₁ χ κH Δ pred

/-- **Monotone floor of the Cauchy contract**: at criticality `χ ≥ ε` and radius `Δ ≥ Δ⋆` the
contract's threshold dominates its value at `(ε, Δ⋆)` — the inequality the trichotomy's f-branch
pays with (positivity is `SqpCauchy.contract_threshold_pos` at `(ε, Δ⋆)`). -/
theorem cauchy_pred_floor {c₁ κH ε Δstar χ Δ pred : ℝ} (hc : 0 ≤ c₁) (hκ : 0 ≤ κH)
    (hε : 0 ≤ ε) (hεχ : ε ≤ χ) (hΔstar : 0 ≤ Δstar) (hΔ : Δstar ≤ Δ)
    (hC : Sq1Cert c₁ κH χ Δ pred) :
    c₁ * (ε * min (ε / (1 + κH)) Δstar) ≤ pred := by
  have h1 : (0 : ℝ) < 1 + κH := by linarith
  have hdiv : ε / (1 + κH) ≤ χ / (1 + κH) := by
    rw [div_le_div_iff₀ h1 h1]
    nlinarith
  have hmin : min (ε / (1 + κH)) Δstar ≤ min (χ / (1 + κH)) Δ := min_le_min hdiv hΔ
  have hmin0 : 0 ≤ min (ε / (1 + κH)) Δstar := le_min (div_nonneg hε h1.le) hΔstar
  have hmul : ε * min (ε / (1 + κH)) Δstar ≤ χ * min (χ / (1 + κH)) Δ :=
    mul_le_mul hεχ hmin hmin0 (le_trans hε hεχ)
  exact le_trans (mul_le_mul_of_nonneg_left hmul hc) hC

section Sq1

open CriticalityRun

variable {σ : Strategy S} {η : ℝ} {D : CritData X}

/-- **The SQ-1 all-f-tail contradiction with the radius floor as a hypothesis** (the green core
of the trichotomy's f-branch; strategy-generic — the funnel enters only through the run). A
classified run certified by `Sq1Cert c₁ κH` on accepted f-steps cannot have a tail that is all
accepted f-steps with criticality bounded away from zero (`ε ≤ χ_k`) AND committed radii bounded
below (`Δ⋆ ≤ Δ_k`), while the judged objective stays bounded below (L1): each such step pays at
least `η·c₁·ε·min(ε/(1+κH), Δ⋆) > 0`. The radius-floor hypothesis `hΔ` is the obligation the
long proof discharges from L5 (start-radius floor) + L6 (first-accepted-rung ladder) + L7
(KLV26 Lemma 2 accuracy) — statements SQ1-T2/T2b/T3 of `criticality-statements.md`. -/
theorem sq1_fTail_false (R : CriticalityRun σ η D) (hη : 0 < η)
    {c₁ κH : ℝ} (hc : 0 < c₁) (hκ : 0 ≤ κH)
    (hcert : R.Certified (Sq1Cert c₁ κH))
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x)
    {Δstar : ℝ} (hΔstar : 0 < Δstar) (hΔ : ∀ k, K ≤ k → Δstar ≤ R.Δ k)
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) : False := by
  refine R.fTail_pred_floor_false hη hf
    (pstar := c₁ * (ε * min (ε / (1 + κH)) Δstar))
    (SqpCauchy.contract_threshold_pos hc hε hκ hΔstar) (fun k hk => ?_) hbdd
  exact cauchy_pred_floor hc.le hκ hε.le (hχ k hk) hΔstar.le (hΔ k hk)
    (hcert k (hf k hk))

/-- **The f-branch, positive form** (green; the floor still hypothesized): along a certified
all-f tail with committed radii bounded below and the objective bounded below, the criticality
oracle is frequently below every `ε > 0` — and the conclusion names its subsequence in the
binder: the frequent indices are accepted f-steps (approval condition 2). The liminf reading over
the named filter `R.fFilter` is corollary SQ1-T4 of `criticality-statements.md`. -/
theorem sq1_fTail_crit_frequently_small (R : CriticalityRun σ η D) (hη : 0 < η)
    {c₁ κH : ℝ} (hc : 0 < c₁) (hκ : 0 ≤ κH)
    (hcert : R.Certified (Sq1Cert c₁ κH))
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {Δstar : ℝ} (hΔstar : 0 < Δstar) (hΔ : ∀ k, K ≤ k → Δstar ≤ R.Δ k)
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) :
    ∀ ε, 0 < ε →
      ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε := by
  intro ε hε
  by_contra hcon
  rw [Filter.not_frequently] at hcon
  rw [Filter.eventually_atTop] at hcon
  obtain ⟨a, ha⟩ := hcon
  refine sq1_fTail_false R hη hc hκ hcert (K := max K a)
    (fun k hk => hf k (le_trans (le_max_left _ _) hk)) hε (fun k hk => ?_) hΔstar
    (fun k hk => hΔ k (le_trans (le_max_left _ _) hk)) hbdd
  have hkind := hf k (le_trans (le_max_left _ _) hk)
  have hnk := ha k (le_trans (le_max_right _ _) hk)
  rcases not_and_or.mp hnk with h | h
  · exact absurd hkind h
  · exact not_lt.mp h

end Sq1

/-! ## The funnel instantiation of the run (SF-1's conclusions carried over) -/

section FunnelRun

open CriticalityRun

variable (P : FunnelParams) {η : ℝ} (D : CritData X)

/-- **Feasibility along every classified funnel run** (KLV26 Theorem 1 at the oracle, outcome
(a) of the trichotomy; the index ranges over ALL majors): a `CriticalityRun` of the published
funnel (update (13), switching (10)) from `τ₀ = max(τ̄, κ̄h₀)` with `σ = η > 0` and the judged
objective bounded below has `h_k → 0`. Direct from `isRun` + SF-1's `sqp_KLV_theorem1`. -/
theorem crit_run_h_tendsto (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (h0 : FunnelInit P D.toLS (R.seq 0))
    (hbdd : ∃ L, ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) :=
  sqp_KLV_theorem1 P η D.toPredData hη R.isRun h0 hbdd

/-- **Width positivity along classified funnel runs** (SQ1-T2c; the fact that discharges
SQ1-T2's `τlo` hypothesis in an all-f tail, where the width is constant): from
`τ₀ = max(τ̄, κ̄h₀) ≥ τ̄ > 0`, the published update (13) — an affine blend of a nonnegative `h`
and a positive width with `κ ∈ (0,1)` — keeps every width positive, through f-steps (width
untouched), h-steps and restores alike. -/
theorem crit_run_width_pos (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    (h0 : FunnelInit P D.toLS (R.seq 0)) : ∀ k, 0 < (R.seq k).s := by
  intro k
  induction k with
  | zero =>
    rw [h0]
    exact lt_of_lt_of_le P.hτbar (le_max_left _ _)
  | succ n ih =>
    cases hn : R.kind n with
    | fStep =>
      obtain ⟨_, heq⟩ := R.f_coh n hn
      rw [heq]
      exact ih
    | hStep =>
      obtain ⟨_, heq⟩ := R.h_coh n hn
      rw [heq]
      show 0 < P.klvUpdate (R.seq n).s (curM D.toLS (R.seq n)) (trialM D.toLS (R.seq n) (R.Δ n))
      unfold FunnelParams.klvUpdate
      have hθ := (trialM D.toLS (R.seq n) (R.Δ n)).θ_nonneg
      have h1 : 0 ≤ (1 - P.κ) * (trialM D.toLS (R.seq n) (R.Δ n)).θ :=
        mul_nonneg (by linarith [P.hκ1]) hθ
      have h2 : 0 < P.κ * (R.seq n).s := mul_pos P.hκ0 ih
      linarith
    | restore =>
      obtain ⟨y, _, _, _, heq⟩ := R.r_coh n hn
      rw [heq]
      show 0 < P.klvUpdate (R.seq n).s (curM D.toLS (R.seq n)) (D.toLS.meas y)
      unfold FunnelParams.klvUpdate
      have hθ := (D.toLS.meas y).θ_nonneg
      have h1 : 0 ≤ (1 - P.κ) * (D.toLS.meas y).θ := mul_nonneg (by linarith [P.hκ1]) hθ
      have h2 : 0 < P.κ * (R.seq n).s := mul_pos P.hκ0 ih
      linarith

end FunnelRun

/-- **SQ1-HB — LABELLED HYPOTHESIS, not a theorem of this tree** (approval condition 2: the h-branch
is stated, not absorbed). The criticality content of the OTHER branch — infinitely many accepted
h-type steps (with, in its intended use, only finitely many accepted f-steps): along the
accepted-h subsequence (named in the binder) the criticality oracle frequently falls below every
`ε > 0`, OR the abstract degeneracy escape `degenerate` (the MFCQ-failure disjunct of KLV26
Theorem 2 outcome 3, as an oracle predicate) frequently holds there. The published argument for
this branch is FLT02 Thm 7's first case (verified against the SIAM PDF, p. 56, by the
2026-12-14 faithfulness review; the module header's UNVERIFIED label is lifted) — it needs the
Lemma-4/5 localization machinery, which the oracle run model does not carry, AND a SECOND
missing ingredient (faithfulness review, 2026-12-14): FLT02 Thm 7 case 1 also uses the ρ° reset
and the monotonicity of the model decrease `Δq` in ρ, which comes from GLOBAL optimality of the
QP solution `d` — neither KLV26 Remark 1's Cauchy-point replacement nor local QP solutions
supply that monotonicity. Any theorem consuming this predicate must take it as
an explicit, so-named hypothesis. Two consumer warnings (review change S1): the predicate is
VACUOUS at `degenerate := fun _ => True` — instantiate `degenerate` with a real MFCQ-failure
predicate for it to say anything; and it also carries the MIXED case (infinitely many accepted
f-steps AND h-steps), which `sq1_trichotomy` hands over through its first disjunct — the f-side
theorem makes no claim there. -/
def HBranchCriticality {σ : Strategy S} {η : ℝ} {D : CritData X}
    (R : CriticalityRun σ η D) (degenerate : X → Prop) : Prop :=
  (∃ᶠ k in Filter.atTop, R.kind k = .hStep) →
    ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
      R.kind k = .hStep ∧ (D.crit (R.seq k).x < ε ∨ degenerate (R.seq k).x)

/-! ## The approved proof push (statement review, 2026-12-14): SQ1-T2b, T2, T3, T4, T5

Signatures as reviewed (`criticality-statements.md` §2, post-R1/S1–S3). SQ1-T6 was decided
PROVE AS STATED on the hand-back review (2026-12-14) and is proved at the end of this
file with its corollary SQ1-T6c. -/

namespace CriticalityRun

variable {σ : Strategy S} {η : ℝ} {D : CritData X}

/-- **The tail width is constant on an all-f tail**: accepted f-steps never touch the strategy
state, so from the first all-f index on, `s` is frozen. With `crit_run_width_pos` this
discharges SQ1-T2's `τlo` on the trichotomy's f-branch. -/
theorem fTail_width_const (R : CriticalityRun σ η D) {K : ℕ}
    (hf : ∀ k, K ≤ k → R.kind k = .fStep) :
    ∀ k, K ≤ k → (R.seq k).s = (R.seq K).s := by
  intro k
  induction k with
  | zero =>
    intro hk
    rw [Nat.le_zero.mp hk]
  | succ n ih =>
    intro hk
    rcases Nat.lt_or_ge K (n + 1) with hlt | hge
    · have hKn : K ≤ n := Nat.lt_succ_iff.mp hlt
      obtain ⟨_, heq⟩ := R.f_coh n (hf n hKn)
      rw [heq]
      exact ih hKn
    · rw [le_antisymm hge hk]

end CriticalityRun

/-- **SQ1-T2b: ladder localization** — the first-accepted-rung floor against the acceptance
INTERVAL `[μ·h, Δacc]` (the interval upgrade of `SqpCauchy.accepted_radius_lb`). Per review
change R1(c), `hleast` asserts rejection only at COMPATIBLE rungs (`μ·h ≤ rung`): starting from
`hstart`, the factor-γ rungs cannot cross below `μ·h` without standing in `[μ·h, Δacc]` (where
`hAcc` forces acceptance) or above `Δacc` (whence one shrink stays `≥ γ·Δacc ≥ μ·h` by `hgap`),
so every rung before the first accepted one is compatible and exceeds `Δacc` — the accepted
rung is at least `min(Δstart, γ·Δacc)`. -/
theorem sq1_ladder_floor {γ Δstart Δacc μ h : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1)
    (hΔs : 0 < Δstart) (hacc : 0 < Δacc) (hμ : 0 ≤ μ) (hh : 0 ≤ h)
    (hgap : μ * h ≤ γ * Δacc) (hstart : μ * h ≤ Δstart)
    (Acc : ℝ → Prop) (hAcc : ∀ Δ, 0 < Δ → μ * h ≤ Δ → Δ ≤ Δacc → Acc Δ)
    {j : ℕ} (hleast : ∀ i < j, μ * h ≤ Δstart * γ ^ i → ¬ Acc (Δstart * γ ^ i)) :
    min Δstart (γ * Δacc) ≤ Δstart * γ ^ j := by
  have key : ∀ i, i < j → μ * h ≤ Δstart * γ ^ i ∧ Δacc < Δstart * γ ^ i := by
    intro i
    induction i with
    | zero =>
      intro hij
      have hμh : μ * h ≤ Δstart * γ ^ 0 := by simpa using hstart
      refine ⟨hμh, ?_⟩
      by_contra hle
      exact hleast 0 hij hμh
        (hAcc _ (mul_pos hΔs (pow_pos hγ0 0)) hμh (not_lt.mp hle))
    | succ i ih =>
      intro hij
      have hi := ih (Nat.lt_of_succ_lt hij)
      have h1 : γ * Δacc < Δstart * γ ^ (i + 1) := by
        calc γ * Δacc < γ * (Δstart * γ ^ i) := mul_lt_mul_of_pos_left hi.2 hγ0
          _ = Δstart * γ ^ (i + 1) := by ring
      have hμh : μ * h ≤ Δstart * γ ^ (i + 1) := le_trans hgap h1.le
      refine ⟨hμh, ?_⟩
      by_contra hle
      exact hleast (i + 1) hij hμh
        (hAcc _ (mul_pos hΔs (pow_pos hγ0 (i + 1))) hμh (not_lt.mp hle))
  cases j with
  | zero =>
    have he : Δstart * γ ^ 0 = Δstart := by simp
    rw [he]
    exact min_le_left _ _
  | succ i =>
    have hi := key i (Nat.lt_succ_self i)
    calc min Δstart (γ * Δacc) ≤ γ * Δacc := min_le_right _ _
      _ ≤ γ * (Δstart * γ ^ i) := mul_le_mul_of_nonneg_left hi.2.le hγ0.le
      _ = Δstart * γ ^ (i + 1) := by ring

/-- **SQ1-T2: the uniform acceptance interval** (the compactness-covering consequence of
KLV26 Lemma 4 at the oracle; per review change R1 all per-trial hypotheses are gated at the
compatibility scale `μc·h_k ≤ Δ` and the produced `μ` is `≥ μc`; per the 2026-12-14
faithfulness review the certificate and accuracy rows are additionally gated by the tail
index `K₀` and the criticality level `ε ≤ χ_k` — the rows are consumed, and now stated, only
on the ε-criticality tail where KLV26 Lemma 4 / FLT02 Lemma 5 operate, but with no ceiling
`ν`: see the module header's L3). [CHANGED 2026-12-14, P-3: the three rows now hold only up to a
ceiling `ν > 0` (KLV26 Lemma 4's `ξ·h ≤ Δ_TR ≤ ν`; FLT02 (3.7)). `ν` enters `Δacc`, and the
conclusion adds `Δacc ≤ ν`.] At criticality `ε ≤ χ_k` on the `K₀`-tail
and width `τlo ≤ τ_k`, every compatible trial radius in `[μ·h_k, Δacc]` is accepted as a FULL
f-type step: membership from L7h against `τlo`, switching (10) from the certificate against
`δ·h²`, Armijo (11) from L7f with `(1−η)·pred ≥ n·M·Δ²`. -/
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
        FStep (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ := by
  have hnm : (0 : ℝ) < n * m * M := by positivity
  have hnM : (0 : ℝ) < n * M := by positivity
  have h1κ : (0 : ℝ) < 1 + κH := by linarith
  have hc₁ε : (0 : ℝ) < c₁ * ε := mul_pos hc₁ hε
  have h1η : (0 : ℝ) < 1 - η := by linarith
  -- the acceptance ceiling: Δacc := min(ν, 1, 2τlo/(nmM), ε/(1+κH), (1−η)c₁ε/(nM))
  -- [CHANGED 2026-12-14, P-3: the ceiling ν of the rows' range enters Δacc]
  set Δacc0 : ℝ :=
    min 1 (min (2 * τlo / (n * m * M)) (min (ε / (1 + κH)) ((1 - η) * c₁ * ε / (n * M))))
    with hΔacc0def
  have hacc0pos : 0 < Δacc0 := by
    refine lt_min one_pos (lt_min (by positivity) (lt_min (by positivity) ?_))
    exact div_pos (mul_pos (mul_pos h1η hc₁) hε) hnM
  set Δacc : ℝ := min ν Δacc0 with hΔaccdef
  have haccpos : 0 < Δacc := lt_min hν hacc0pos
  -- the compatibility slope: μ := max(μc, 1, δ·Δacc/(c₁ε))
  set μ : ℝ := max μc (max 1 (P.δ * Δacc / (c₁ * ε))) with hμdef
  have hμμc : μc ≤ μ := le_max_left _ _
  have hμ1 : (1 : ℝ) ≤ μ := le_trans (le_max_left 1 _) (le_max_right μc _)
  have hμpos : (0 : ℝ) < μ := lt_of_lt_of_le one_pos hμ1
  have hμb : P.δ * Δacc / (c₁ * ε) ≤ μ := le_trans (le_max_right 1 _) (le_max_right μc _)
  -- μ² absorbs the switching budget: δ·Δacc ≤ c₁·ε·(μ·μ)
  have hμsq : P.δ * Δacc ≤ c₁ * ε * (μ * μ) := by
    have hμμ : μ ≤ μ * μ := by nlinarith
    have h2 : P.δ * Δacc / (c₁ * ε) ≤ μ * μ := le_trans hμb hμμ
    have h3 := (div_le_iff₀ hc₁ε).mp h2
    linarith
  refine ⟨μ, Δacc, hμμc, haccpos, min_le_left _ _, ?_⟩
  intro k hK hχ hτ Δ hΔ0 hμΔ hΔle'
  have hΔν : Δ ≤ ν := le_trans hΔle' (min_le_left _ _)
  have hΔle : Δ ≤ Δacc0 := le_trans hΔle' (min_le_right _ _)
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  -- the compatibility gate at Δ (R1): μc·h ≤ μ·h ≤ Δ
  have hgate : μc * (curM D.toLS (R.seq k)).θ ≤ Δ :=
    le_trans (mul_le_mul_of_nonneg_right hμμc hθ0) hμΔ
  -- the four Δ ceilings
  have hΔ1 : Δ ≤ 1 := le_trans hΔle (min_le_left _ _)
  have hΔT : Δ ≤ 2 * τlo / (n * m * M) :=
    le_trans hΔle (le_trans (min_le_right _ _) (min_le_left _ _))
  have hΔB : Δ ≤ ε / (1 + κH) :=
    le_trans hΔle (le_trans (min_le_right _ _) (le_trans (min_le_right _ _) (min_le_left _ _)))
  have hΔC : Δ ≤ (1 - η) * c₁ * ε / (n * M) :=
    le_trans hΔle (le_trans (min_le_right _ _) (le_trans (min_le_right _ _) (min_le_right _ _)))
  -- the certificate's linear floor: c₁·ε·Δ ≤ pred
  have hpred : c₁ * (ε * Δ) ≤ D.pred (R.seq k).x Δ := by
    have hfloor := cauchy_pred_floor hc₁.le hκH hε.le hχ hΔ0.le le_rfl
      (hL3 k hK hχ Δ hΔ0 hgate hΔν)
    rwa [min_eq_right hΔB] at hfloor
  -- (1) membership: θ(trial) ≤ ½nmMΔ² ≤ τlo ≤ τ_k
  have hmem : (trialM D.toLS (R.seq k) Δ).θ ≤ (R.seq k).s := by
    have h7h := hL7h k hK hχ Δ hΔ0 hgate hΔν
    have hΔsq : Δ ^ 2 ≤ 2 * τlo / (n * m * M) := by
      nlinarith [mul_le_mul_of_nonneg_left hΔ1 hΔ0.le]
    have h2 : Δ ^ 2 * (n * m * M) ≤ 2 * τlo := (le_div_iff₀ hnm).mp hΔsq
    have h3 : 1 / 2 * n * m * M * Δ ^ 2 ≤ τlo := by nlinarith
    exact le_trans h7h (le_trans h3 hτ)
  -- (2) switching: δ·h² ≤ c₁·ε·Δ ≤ pred
  have hswitch : P.δ * (curM D.toLS (R.seq k)).θ ^ 2 ≤ D.pred (R.seq k).x Δ := by
    have hμθ0 : (0 : ℝ) ≤ μ * (curM D.toLS (R.seq k)).θ := mul_nonneg hμpos.le hθ0
    have hsq : (μ * (curM D.toLS (R.seq k)).θ) * (μ * (curM D.toLS (R.seq k)).θ) ≤ Δ * Δ :=
      mul_self_le_mul_self hμθ0 hμΔ
    have hμ2 : (0 : ℝ) < μ * μ := mul_pos hμpos hμpos
    have key : P.δ * ((curM D.toLS (R.seq k)).θ * (curM D.toLS (R.seq k)).θ) * (μ * μ) ≤
        c₁ * ε * Δ * (μ * μ) := by
      have e2 : P.δ * ((μ * (curM D.toLS (R.seq k)).θ) * (μ * (curM D.toLS (R.seq k)).θ)) ≤
          P.δ * (Δ * Δ) := mul_le_mul_of_nonneg_left hsq P.hδ.le
      have e3 : P.δ * (Δ * Δ) ≤ c₁ * ε * (μ * μ) * Δ := by
        calc P.δ * (Δ * Δ) = P.δ * Δ * Δ := by ring
          _ ≤ P.δ * Δacc * Δ :=
            mul_le_mul_of_nonneg_right (mul_le_mul_of_nonneg_left hΔle' P.hδ.le) hΔ0.le
          _ ≤ c₁ * ε * (μ * μ) * Δ := mul_le_mul_of_nonneg_right hμsq hΔ0.le
      calc P.δ * ((curM D.toLS (R.seq k)).θ * (curM D.toLS (R.seq k)).θ) * (μ * μ)
          = P.δ * ((μ * (curM D.toLS (R.seq k)).θ) * (μ * (curM D.toLS (R.seq k)).θ)) := by
            ring
        _ ≤ P.δ * (Δ * Δ) := e2
        _ ≤ c₁ * ε * (μ * μ) * Δ := e3
        _ = c₁ * ε * Δ * (μ * μ) := by ring
    have h6 : P.δ * ((curM D.toLS (R.seq k)).θ * (curM D.toLS (R.seq k)).θ) ≤ c₁ * ε * Δ :=
      le_of_mul_le_mul_right key hμ2
    calc P.δ * (curM D.toLS (R.seq k)).θ ^ 2
        = P.δ * ((curM D.toLS (R.seq k)).θ * (curM D.toLS (R.seq k)).θ) := by ring
      _ ≤ c₁ * ε * Δ := h6
      _ = c₁ * (ε * Δ) := by ring
      _ ≤ D.pred (R.seq k).x Δ := hpred
  -- (3) Armijo: η·pred ≤ ared, via L7f and (1−η)·pred ≥ n·M·Δ²
  have harm : η * D.pred (R.seq k).x Δ ≤
      (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ := by
    have h7f := hL7f k hK hχ Δ hΔ0 hgate hΔν
    have h8 : Δ * (n * M) ≤ (1 - η) * c₁ * ε := (le_div_iff₀ hnM).mp hΔC
    have h7 : n * M * Δ ^ 2 ≤ (1 - η) * (c₁ * (ε * Δ)) := by
      have := mul_le_mul_of_nonneg_right h8 hΔ0.le
      nlinarith
    have h9 : (1 - η) * (c₁ * (ε * Δ)) ≤ (1 - η) * D.pred (R.seq k).x Δ :=
      mul_le_mul_of_nonneg_left hpred h1η.le
    linarith
  -- assemble through the SF-1 transcription
  exact (SqpQuadratic.fStep_iff_code P P.klvUpdate η D.toPredData (R.seq k) Δ).mpr
    ⟨hmem, hswitch, harm⟩

/-- **SQ1-T3: the trichotomy headline — the f-side half of KLV26 Theorem 2** (structure follows
FLT02 Thm 7; the branch structure is VERIFIED against the SIAM FLT02 PDF by the 2026-12-14
faithfulness review — case 1 pp. 55–56, case 2 pp. 56–57; note KLV26 cites "[16, Lemma 4]"
for what is Lemma 5 in the SIAM version). Along every classified funnel run under L1–L7 (R1
compatibility gates in force; constants all named binders, the certificate and accuracy rows
per-ε-packaged as re-gated by the 2026-12-14 faithfulness review): (a) `h → 0` over ALL
majors, and (b) either non-f majors recur (the branch handed to `HBranchCriticality` and the
restore cap — never absorbed), or the criticality oracle falls below every `ε > 0` frequently
ALONG ACCEPTED F-STEPS (the kind is inside the frequently).

**A conditional schema, not a solver-run claim**: the L-rows are hypotheses about the oracle
run (several not code-assertable — statements document §4); nothing here claims the shipped
solver satisfies them. Where the constraint qualification lives: in each ε-package's tail
uniformity of `μc`, `c₁` and the certificate; hypothesized, never proved. The hL3 row is
stronger than the compactness-covering consequence of KLV26 Lemma 4 (p. 340) / FLT02 Lemma 5
(p. 52): those lemmas hold only on FLT02 (3.7)'s `ξ·h ≤ Δ ≤ ν` and bound a feasible QP
solution, while this proof applies hL3 at the committed `R.Δ k`, which has no ceiling. Above
`ν` the row stands in for global QP optimality (monotone `Δq`) or the safeguard's Cauchy
contract (module header, L3). `hL6`'s compatibility gate carries its own code-side
constant `μ₆`, no longer conflated with the packages' analysis constants.
[CHANGED 2026-12-14, P-3: the rows now carry the ceiling `ν`. The above-`ν` case is a SEPARATE
clause of the hL3 package (the contract value frozen at `ν`, gated by `μc·h_k ≤ ν`), used only
at committed radii `R.Δ k > ν`. The band row is used at `R.Δ k ≤ ν`. The floor value
`min(Δfl, γ·Δacc)` sits under `ν` in both cases.] -/
theorem sq1_trichotomy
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
          (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, R.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε →
          ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε) := by
  have hfeas := crit_run_h_tendsto P D hη0 R h0 ⟨L, hL1⟩
  refine ⟨hfeas, ?_⟩
  rcases R.kind_dichotomy with hfreq | ⟨K, hK⟩
  · exact Or.inl hfreq
  right
  intro ε hε
  by_contra hcon
  rw [Filter.not_frequently, Filter.eventually_atTop] at hcon
  obtain ⟨a, ha⟩ := hcon
  -- unpack the ε-packages and merge their constants (gates only weaken upward)
  obtain ⟨K₃, c₁, μ₃, ν₃, hc₁, hμ₃, hν₃, h3, h3hi⟩ := hL3 ε hε
  obtain ⟨Kf, nf, Mf, μf, νf, hnf, hMf, hμf, hνf, h7f⟩ := hL7f ε hε
  obtain ⟨Kh, nh, mh, Mh, μh, νh, hnh, hmh, hMh, hμh, hνh, h7h⟩ := hL7h ε hε
  -- [CHANGED 2026-12-14, P-3] the rows' ceilings merge to the least one
  set νA := min ν₃ (min νf νh) with hνAdef
  have hνA : 0 < νA := lt_min hν₃ (lt_min hνf hνh)
  set KL := max K₃ (max Kf Kh) with hKLdef
  set μA := max μ₆ (max μ₃ (max μf μh)) with hμAdef
  have hμ₃A : μ₃ ≤ μA := le_trans (le_max_left _ _) (le_max_right _ _)
  have hμfA : μf ≤ μA :=
    le_trans (le_trans (le_max_left _ _) (le_max_right _ _)) (le_max_right _ _)
  have hμhA : μh ≤ μA :=
    le_trans (le_trans (le_max_right _ _) (le_max_right _ _)) (le_max_right _ _)
  have hμ₆A : μ₆ ≤ μA := le_max_left _ _
  have hμA : 0 < μA := lt_of_lt_of_le hμ₆ hμ₆A
  have hn' : 0 < max nf nh := lt_of_lt_of_le hnf (le_max_left _ _)
  have hM' : 0 < max Mf Mh := lt_of_lt_of_le hMf (le_max_left _ _)
  have h3' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      Sq1Cert c₁ κH (D.crit (R.seq k).x) Δ (D.pred (R.seq k).x Δ) := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    exact h3 k (le_trans (le_max_left _ _) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμ₃A (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (min_le_left _ _))
  have h7f' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      D.pred (R.seq k).x Δ - max nf nh * max Mf Mh * Δ ^ 2 ≤
        (curM D.toLS (R.seq k)).φ - (trialM D.toLS (R.seq k) Δ).φ := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    have h1 := h7f k (le_trans (le_trans (le_max_left _ _) (le_max_right _ _)) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμfA (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (le_trans (min_le_right _ _) (min_le_left _ _)))
    have h2 : nf * Mf * Δ ^ 2 ≤ max nf nh * max Mf Mh * Δ ^ 2 :=
      mul_le_mul_of_nonneg_right
        (mul_le_mul (le_max_left _ _) (le_max_left _ _) hMf.le hn'.le) (sq_nonneg Δ)
    linarith
  have h7h' : ∀ k, KL ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μA * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ νA →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * max nf nh * mh * max Mf Mh * Δ ^ 2 := by
    intro k hk hχ Δ hΔ0 hΔge hΔν
    have h1 := h7h k (le_trans (le_trans (le_max_right _ _) (le_max_right _ _)) hk) hχ Δ hΔ0
      (le_trans (mul_le_mul_of_nonneg_right hμhA (curM D.toLS (R.seq k)).θ_nonneg) hΔge)
      (le_trans hΔν (le_trans (min_le_right _ _) (min_le_right _ _)))
    have hA : nh * Mh ≤ max nf nh * max Mf Mh :=
      mul_le_mul (le_max_right _ _) (le_max_right _ _) hMh.le hn'.le
    nlinarith [mul_le_mul_of_nonneg_right hA (mul_nonneg hmh.le (sq_nonneg Δ))]
  -- the all-f, χ-bounded-away tail from K₁ := max K (max a (max K₀ KL))
  have hfK₁ : ∀ k, max K (max a (max K₀ KL)) ≤ k → R.kind k = .fStep := fun k hk =>
    hK k (le_trans (le_max_left _ _) hk)
  have hχK₁ : ∀ k, max K (max a (max K₀ KL)) ≤ k → ε ≤ D.crit (R.seq k).x := by
    intro k hk
    have hak : a ≤ k := le_trans (le_trans (le_max_left a _) (le_max_right K _)) hk
    rcases not_and_or.mp (ha k hak) with h | h
    · exact absurd (hfK₁ k hk) h
    · exact not_lt.mp h
  have hKLk : ∀ k, max K (max a (max K₀ KL)) ≤ k → KL ≤ k := fun k hk =>
    le_trans (le_trans (le_trans (le_max_right K₀ KL) (le_max_right a _))
      (le_max_right K _)) hk
  -- constant positive width on that tail (SQ1-T2c)
  have hwconst := R.fTail_width_const hfK₁
  have hwpos := crit_run_width_pos P D R h0 (max K (max a (max K₀ KL)))
  have hτ : ∀ k, max K (max a (max K₀ KL)) ≤ k →
      (R.seq (max K (max a (max K₀ KL)))).s ≤ (R.seq k).s := fun k hk => (hwconst k hk).ge
  -- SQ1-T2: the acceptance interval
  obtain ⟨μ, Δacc, hμμA, haccpos, haccν, hacc⟩ :=
    sq1_accept_radius P D hη0 hη1 R hε hc₁ hκH hμA hνA h3' hn' hmh hM' h7f' h7h' hwpos
  have hμpos : 0 < μ := lt_of_lt_of_le hμA hμμA
  -- h → 0 puts μ·h below min(γ·Δacc, Δfl) from K₂ on
  have hcpos : 0 < min (γ * Δacc) Δfl / μ :=
    div_pos (lt_min (mul_pos hγ0 haccpos) hΔfl) hμpos
  obtain ⟨K₂, hK₂⟩ := (Metric.tendsto_atTop.mp hfeas) _ hcpos
  have hsmall : ∀ k, max (max K (max a (max K₀ KL))) K₂ ≤ k →
      μ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl := by
    intro k hk
    have h1 := hK₂ k (le_trans (le_max_right _ _) hk)
    rw [Real.dist_eq, sub_zero] at h1
    have h2 : (curM D.toLS (R.seq k)).θ < min (γ * Δacc) Δfl / μ :=
      lt_of_le_of_lt (le_abs_self _) h1
    exact ((lt_div_iff₀' hμpos).mp h2).le
  -- SQ1-T2b + L5 + L6: the committed-radius floor on the joint tail
  have hΔstarpos : 0 < min Δfl (γ * Δacc) := lt_min hΔfl (mul_pos hγ0 haccpos)
  have hfloor : ∀ k, max (max K (max a (max K₀ KL))) K₂ ≤ k →
      min Δfl (γ * Δacc) ≤ R.Δ k := by
    intro k hk
    have hk₁ : max K (max a (max K₀ KL)) ≤ k := le_trans (le_max_left _ _) hk
    have hk₀ : K₀ ≤ k := le_trans (le_trans (le_trans (le_max_left K₀ KL)
      (le_max_right a _)) (le_trans (le_max_right K _) (le_max_left _ _))) hk
    have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
    obtain ⟨j, hjeq, hjleast⟩ := hL6 k
    have hsm := hsmall k hk
    have hΔspos : 0 < Δstart k := lt_of_lt_of_le hΔfl (hL5 k hk₀)
    have hlocal := sq1_ladder_floor hγ0 hγ1 hΔspos haccpos hμpos.le hθ0
      (le_trans hsm (min_le_left _ _))
      (le_trans hsm (le_trans (min_le_right _ _) (hL5 k hk₀)))
      (Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k))
      (fun Δ hΔ0 hμΔ hΔle =>
        Or.inl (hacc k (hKLk k hk₁) (hχK₁ k hk₁) (hτ k hk₁) Δ hΔ0 hμΔ hΔle))
      (fun i hij hgi => hjleast i hij
        (le_trans (mul_le_mul_of_nonneg_right (le_trans hμ₆A hμμA) hθ0) hgi))
    rw [hjeq]
    calc min Δfl (γ * Δacc) ≤ min (Δstart k) (γ * Δacc) := min_le_min (hL5 k hk₀) le_rfl
      _ ≤ Δstart k * γ ^ j := hlocal
  -- the pred floor at the committed radius, and the all-f-tail contradiction
  refine R.fTail_pred_floor_false hη0 (K := max (max K (max a (max K₀ KL))) K₂)
    (fun k hk => hfK₁ k (le_trans (le_max_left _ _) hk))
    (pstar := c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))))
    (SqpCauchy.contract_threshold_pos hc₁ hε hκH hΔstarpos)
    (fun k hk => ?_) hL1
  have hk₁ : max K (max a (max K₀ KL)) ≤ k := le_trans (le_max_left _ _) hk
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  have hμ₃small : μ₃ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl :=
    le_trans (mul_le_mul_of_nonneg_right (le_trans hμ₃A hμμA) hθ0) (hsmall k hk)
  have hgate : μ₃ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k := by
    calc μ₃ * (curM D.toLS (R.seq k)).θ ≤ min (γ * Δacc) Δfl := hμ₃small
      _ = min Δfl (γ * Δacc) := min_comm _ _
      _ ≤ R.Δ k := hfloor k hk
  have hK3 : K₃ ≤ k := le_trans (le_max_left _ _) (hKLk k hk₁)
  -- [CHANGED 2026-12-14, P-3] the floor value sits under the L3 ceiling ν₃
  have hγacc : γ * Δacc ≤ ν₃ :=
    le_trans (mul_le_of_le_one_left haccpos.le hγ1.le) (le_trans haccν (min_le_left _ _))
  rcases le_or_gt (R.Δ k) ν₃ with hle | hgt
  · -- the committed radius is inside the rows' range [μc·h, ν]: the band row
    exact cauchy_pred_floor hc₁.le hκH hε.le (hχK₁ k hk₁) hΔstarpos.le (hfloor k hk)
      (h3 k hK3 (hχK₁ k hk₁) (R.Δ k) (R.Δ_pos k) hgate hle)
  · -- above the ceiling: the separate above-ν row, anchored at ν₃
    have hgateν : μ₃ * (curM D.toLS (R.seq k)).θ ≤ ν₃ :=
      le_trans hμ₃small (le_trans (min_le_left _ _) hγacc)
    exact cauchy_pred_floor hc₁.le hκH hε.le (hχK₁ k hk₁) hΔstarpos.le
      (le_trans (min_le_right _ _) hγacc)
      (h3hi k hK3 (hχK₁ k hk₁) hgateν (R.Δ k) hgt)

/-- **SQ1-T4: the liminf reading over the NAMED accepted-f filter.** On an all-f tail under
T3's hypotheses (per-ε-packaged and gated, 2026-12-14; [CHANGED 2026-12-14, P-3] ceilinged at
`ν` with the separate above-`ν` clause, as in T3), `liminf χ` along
`R.fFilter = atTop ⊓ 𝓟 fIdx` is exactly 0. A conditional schema, not a solver-run claim: the
L-rows are hypotheses about the oracle run, and nothing here claims the shipped solver
satisfies them. S3 (well-definedness in the conditionally complete ℝ) is carried explicitly:
χ ≥ 0 bounds the sequence below along the filter (`IsBoundedUnder (· ≥ ·)`), and the frequent
small values cobound it (`IsCoboundedUnder (· ≥ ·)`), so no sInf/sSup junk case is touched. -/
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
    Filter.liminf R.critSeq R.fFilter = 0 := by
  -- the named filter is nontrivial on an all-f tail
  have hinf : ∃ᶠ k in Filter.atTop, R.kind k = .fStep := by
    rw [Filter.frequently_atTop]
    exact fun b => ⟨max b K, le_max_left _ _, hf _ (le_max_right _ _)⟩
  haveI hne : R.fFilter.NeBot := R.fFilter_neBot_iff.mpr hinf
  -- frequent small values, from T3 (whose first branch contradicts the all-f tail)
  have hsmall : ∀ ε : ℝ, 0 < ε →
      ∃ᶠ k in Filter.atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε := by
    rcases (sq1_trichotomy P D R hη0 hη1 h0 hL1 hκH hL3 hΔfl hγ0 hγ1 hL5 hμ₆ hL6
        hL7f hL7h).2 with hfreq | h
    · exfalso
      rw [Filter.frequently_atTop] at hfreq
      obtain ⟨b, hb, hbne⟩ := hfreq K
      exact hbne (hf b hb)
    · exact h
  -- transferred to the named filter
  have hsmall' : ∀ ε : ℝ, 0 < ε → ∃ᶠ k in R.fFilter, R.critSeq k < ε := fun ε hε =>
    Filter.frequently_inf_principal.mpr ((hsmall ε hε).mono fun k hk => ⟨hk.1, hk.2⟩)
  -- S3: bounded below along the filter…
  have hbdd : R.fFilter.IsBoundedUnder (· ≥ ·) R.critSeq :=
    Filter.isBoundedUnder_of ⟨0, fun k => D.crit_nonneg _⟩
  -- …and cobounded (any eventual lower bound sits under a frequent value < 1)
  have hcob : R.fFilter.IsCoboundedUnder (· ≥ ·) R.critSeq := by
    refine ⟨1, fun b hb => ?_⟩
    rw [Filter.eventually_map] at hb
    obtain ⟨k, hk1, hk2⟩ := ((hsmall' 1 one_pos).and_eventually hb).exists
    exact le_trans hk2 hk1.le
  have hub : ∀ ε : ℝ, 0 < ε → Filter.liminf R.critSeq R.fFilter ≤ ε := fun ε hε =>
    Filter.liminf_le_of_frequently_le ((hsmall' ε hε).mono fun k hk => hk.le) hbdd
  have hlb : (0 : ℝ) ≤ Filter.liminf R.critSeq R.fFilter :=
    Filter.le_liminf_of_le hcob (Filter.Eventually.of_forall fun k => D.crit_nonneg _)
  refine le_antisymm ?_ hlb
  by_contra hgt
  push Not at hgt
  have h2 := hub (Filter.liminf R.critSeq R.fFilter / 2) (by linarith)
  linarith

/-- **SQ1-T5: the trichotomy under the LABELLED h-branch hypothesis** — the full
KLV26-Theorem-2-outcome-3 shape at the oracle. `hHB` (`HBranchCriticality`) is assumed BY NAME,
never proved (§3 of the statements document); `hcap` is the eventual restore-free tail — a code
fact for shipped solves by SR-3's entry cap (`SqpRestorationGuards.entries_le_max`), a genuine
restriction only for rule-level budget-free runs. Each disjunct of the conclusion names its own
step kind inside the frequently. A conditional schema, not a solver-run claim: the L-rows
(per-ε-packaged and gated, 2026-12-14) and `hHB` are hypotheses about the oracle run; nothing
here claims the shipped solver satisfies them. [CHANGED 2026-12-14, P-3: the rows are
ceilinged at `ν` with the separate above-`ν` clause in hL3, as in T3.] -/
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
        (R.kind k = .hStep ∧ (D.crit (R.seq k).x < ε ∨ degenerate (R.seq k).x)) := by
  obtain ⟨hfeas, hdich⟩ := sq1_trichotomy P D R hη0 hη1 h0 hL1 hκH hL3 hΔfl hγ0 hγ1
    hL5 hμ₆ hL6 hL7f hL7h
  refine ⟨hfeas, ?_⟩
  intro ε hε
  rcases hdich with hfreq | hfs
  · -- frequently non-f; the restore-free tail turns that into frequently h-step
    have hh : ∃ᶠ k in Filter.atTop, R.kind k = .hStep := by
      have hcap' : ∀ᶠ k in Filter.atTop, R.kind k ≠ .restore :=
        Filter.eventually_atTop.mpr ⟨Kr, hcap⟩
      refine (hfreq.and_eventually hcap').mono fun k hk => ?_
      cases hkind : R.kind k with
      | fStep => exact absurd hkind hk.1
      | hStep => rfl
      | restore => exact absurd hkind hk.2
    exact (hHB hh ε hε).mono fun k hk => Or.inr hk
  · exact (hfs ε hε).mono fun k hk => Or.inl hk

/-- **SQ1-T6: the carry-forward floor — the no-reset alternative** (decided PROVE AS STATED
2026-12-14). Without any start-radius floor (NO L5), carry-forward alone (`hcf`: each
major's start radius is at least the previous committed radius) keeps every committed radius
above `min(Δ_{K₀}, γ·Δacc)`, PROVIDED the run never commits below its own compatibility scale
(`hNoSub`: `μ·h_k ≤ Δ_k`). Induction with that min as the invariant; at major `k+1` the ladder
floor `sq1_ladder_floor` needs `hstart : μ·h_{k+1} ≤ Δstart (k+1)`, which comes from `hNoSub`
at `k+1` together with the fact that a committed rung never exceeds its own start
(`Δ_{k+1} = Δstart(k+1)·γ^j ≤ Δstart(k+1)`, since `γ < 1`) — NOT from `hcf`, and no
monotonicity of `h` is used anywhere. `hcf` enters only to carry the invariant into the next
start radius. **`hNoSub` is NOT assertable in code as stated**: `μ` is an analysis constant
(produced by SQ1-T2, never computed by the solver), so no shipped assert can check
`μ·h_k ≤ Δ_k`.

**Reading, as corrected by the faithfulness review (2026-12-14)**: carry-forward + `hNoSub`
SUFFICES for the floor; the Δ° reset (L5, `SqpCauchy` C3) removes the NEED for `hNoSub`.
Whether the reset buys EXACTLY the removal of `hNoSub` is NOT proved here, and
`SqpCauchy.carry_forward_vanishing_run` is NOT this theorem's complement — that run fails
through a SHRINKING acceptance threshold (`Δacc k = 2^{-(k+1)}`), which this theorem's uniform
`hAcc` excludes. What IS settled: `hNoSub` is genuinely load-bearing —
`CriticalityModels.carry_forward_vanishing_without_floor` exhibits a run with `hcf`, uniform
`hAcc`, `hgap`, gated `hL6` and vanishing committed radii in which `hNoSub` fails at EVERY
major, so the remaining rows cannot replace it. Two further caveats: necessity of the reset
itself (vs some other guard) is OPEN, and `hcf` fails at restoration resumes in shipped code
(the restart radius can be below `Δ_k`, `sqp_solver.cpp:8484`), so the shipped keep-or-grow
reading of `hcf` holds only on restore-free tails. -/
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
    ∀ k, K₀ ≤ k → min (R.Δ K₀) (γ * Δacc) ≤ R.Δ k := by
  intro k hk
  induction k, hk using Nat.le_induction with
  | base => exact min_le_left _ _
  | succ n hn ih =>
    have hn1 : K₀ ≤ n + 1 := Nat.le_succ_of_le hn
    obtain ⟨j, hΔeq, hleast⟩ := hL6 (n + 1) hn1
    have hΔsn : 0 < Δstart (n + 1) := hΔs (n + 1) hn1
    -- a committed rung never exceeds its own start: Δstart·γ^j ≤ Δstart (γ < 1)
    have hrung : Δstart (n + 1) * γ ^ j ≤ Δstart (n + 1) :=
      mul_le_of_le_one_right hΔsn.le (pow_le_one₀ hγ0.le hγ1.le)
    -- hstart from hNoSub at k+1 + the rung bound (the route flagged at review; hcf NOT used here)
    have hstart : μ * (curM D.toLS (R.seq (n + 1))).θ ≤ Δstart (n + 1) := by
      have h1 := hNoSub (n + 1) hn1
      rw [hΔeq] at h1
      exact le_trans h1 hrung
    have hfloor := sq1_ladder_floor hγ0 hγ1 hΔsn hacc hμ
      (curM D.toLS (R.seq (n + 1))).θ_nonneg (hgap (n + 1) hn1) hstart
      (Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (n + 1)))
      (hAcc (n + 1) hn1) hleast
    rw [hΔeq]
    -- the invariant flows through hcf into the next start radius
    exact le_trans (le_min (le_trans ih (hcf n hn)) (min_le_right _ _)) hfloor

/-- **SQ1-T6c: the f-branch contradiction under carry-forward + `hNoSub`, with NO L5** —
`sq1_carry_forward_floor`'s floor discharges the committed-radius floor hypothesis `hΔ` of
`sq1_fTail_false` verbatim (at `Δ⋆ = min(Δ_{K₀}, γ·Δacc) > 0`, positive by `Δ_pos`), so the
all-f-tail contradiction — and with it the f-branch of the trichotomy — holds with the Δ° reset
replaced by carry-forward plus the (NOT code-assertable) `hNoSub`. One line over the two. -/
theorem sq1_carry_forward_fTail_false
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {c₁ κH : ℝ} (hc : 0 < c₁) (hκ : 0 ≤ κH)
    (hcert : R.Certified (Sq1Cert c₁ κH))
    {K : ℕ} (hf : ∀ k, K ≤ k → R.kind k = .fStep)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, K ≤ k → ε ≤ D.crit (R.seq k).x)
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
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) : False := by
  have hfloor := sq1_carry_forward_floor P D R hγ0 hγ1 hμ hacc hΔs hcf hNoSub hAcc hgap hL6
  exact sq1_fTail_false R hη hc hκ hcert (K := max K K₀)
    (fun k hk => hf k (le_trans (le_max_left _ _) hk)) hε
    (fun k hk => hχ k (le_trans (le_max_left _ _) hk))
    (Δstar := min (R.Δ K₀) (γ * Δacc)) (lt_min (R.Δ_pos K₀) (mul_pos hγ0 hacc))
    (fun k hk => hfloor k (le_trans (le_max_right _ _) hk)) hbdd

end SqpCriticality

end GlobalizationProofs
