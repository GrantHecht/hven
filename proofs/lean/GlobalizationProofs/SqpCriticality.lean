import GlobalizationProofs.SqpQuadratic
import GlobalizationProofs.SqpCauchy

/-!
# SQ-1 layer 3, part 1: the shared CriticalityRun skeleton and its cheap green core

Menu entry SQ-1 layer 3 (`proofs/lean/notes/globalization-menu.md` §2), the criticality /
trichotomy program, APPROVED-WITH-CONDITIONS (lead, 2026-12-14); the statement review came back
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
with a notation map). Per the lead's condition 6 the FLT02 correspondence is marked
UNVERIFIED-AGAINST-SOURCE; note for the lead (2026-12-14): a PDF of FLT02 was found in this
session's scratchpad (papers-batch4) after that condition was issued and was consulted for the
branch structure only — the label is retained PENDING the lead's ruling on that copy's standing.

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
given here. The IF-2 (filter / W&B05) instantiation is HELD until the skeleton is reviewed
(lead condition 1): nothing filter-specific appears below.

**Branches (lead condition 2).** The FLT02-Thm-7-style argument this program proves at the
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
    (`Certified (Sq1Cert c₁ κH)`), and — for the trichotomy — on every COMPATIBLE offered trial
    of the family, `μc·h_k ≤ Δ` with `μc > 0` a named compatibility constant (review change R1:
    below that scale the radius-Δ QP can be infeasible and no trial exists; the uniformity over
    k of μc and c₁ is where MFCQ/compactness enters — a hypothesis, not a theorem). The
    contract is the v0.2.1 safeguard's (`SqpCauchy` C1/C2).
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
    `:11864`); review change R1(c): a rung below `μc·h_k` is an infeasible QP — a restoration
    request (kind = restore), NOT a rejected rung — so the earlier-rung rejection clause is
    asserted at compatible rungs only.
L7. Model accuracy, KLV26 Lemma 2's exact displays (binders n, m, M all named), at COMPATIBLE
    trial radii only (R1): (18) `Δf ≥ Δm_f − n·M·Δ²` and (19, summed as in Lemma 3)
    `h(x+d) ≤ ½·n·m·M·Δ²`.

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

/-- **The shared CriticalityRun skeleton** over any acceptance strategy `σ` (lead condition 1:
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
"along accepted f-steps" ranges over THIS filter, named in the binder (lead condition 2 — the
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

/-- **The abstract per-step decrease certificate** (lead condition 1): `C χ Δ pred` is whatever
the instantiation asserts of an accepted f-step's predicted decrease, as a function of the
criticality oracle's value, the committed radius and the committed `pred_df`. `Certified R C`:
every accepted f-step of the classified run carries it. SQ-1's instantiation is `Sq1Cert`;
IF-2's is HELD. -/
def Certified (R : CriticalityRun σ η D) (C : ℝ → ℝ → ℝ → Prop) : Prop :=
  ∀ k, R.kind k = .fStep → C (D.crit (R.seq k).x) (R.Δ k) (D.pred (R.seq k).x (R.Δ k))

/-- **The run-level dichotomy behind the trichotomy's case split** (lead condition 2): every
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
compactness for it. -/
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
binder: the frequent indices are accepted f-steps (lead condition 2). The liminf reading over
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

/-- **SQ1-HB — LABELLED HYPOTHESIS, not a theorem of this tree** (lead condition 2: the h-branch
is stated, not absorbed). The criticality content of the OTHER branch — infinitely many accepted
h-type steps (with, in its intended use, only finitely many accepted f-steps): along the
accepted-h subsequence (named in the binder) the criticality oracle frequently falls below every
`ε > 0`, OR the abstract degeneracy escape `degenerate` (the MFCQ-failure disjunct of KLV26
Theorem 2 outcome 3, as an oracle predicate) frequently holds there. The published argument for
this branch is FLT02 Thm 7's first case as reported by KLV26 (UNVERIFIED-AGAINST-SOURCE per lead
condition 6; see the module header's note) — it needs the Lemma-4/5 localization machinery,
which the oracle run model does not carry. Any theorem consuming this predicate must take it as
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

end SqpCriticality

end GlobalizationProofs
