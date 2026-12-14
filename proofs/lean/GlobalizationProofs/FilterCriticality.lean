import GlobalizationProofs.SqpCriticality
import GlobalizationProofs.FilterFeasibility

/-!
# IF-2: the filter / WB05 instantiation of the CriticalityRun skeleton — green core only

IF-2 was RELEASED statements-first by the lead (2026-12-14, ruling on the SQ-1 hand-back).
This file holds ONLY the genuinely cheap structural pieces; every substantive theorem of the
program is a SIGNATURE in `proofs/lean/notes/filter-criticality-statements.md` (type-checked
there via the sorry-scratch method), awaiting the lead's statement review before any proof.

**Judged against WB05 only** (Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005), the line
search filter method's global convergence analysis; display and lemma numbers cited are that
paper's). No KLV26/funnel material appears here or in the statements document — the funnel
instantiation is SQ-1 (`SqpCriticality`); the skeleton (`CriticalityRun`, `CritData`,
`Certified`) is shared, exactly as it was built to be.

The criticality oracle `crit` is read as WB05 (24), `χ(x_k) = ‖p_k‖₂` (the tangential
component of the decomposed step). The per-step decrease certificate is WB05 Lemma 2's
conclusion — the uniformly negative model slope `m_k(α) ≤ −ε₂·α`, i.e. `ε₂·α ≤ pred(α)` —
instantiating the skeleton's abstract certificate slot (`Wb05Cert` below); WB05's committed-step
decrease (Lemma 5's (31)) is already green as `wb_cert` / `filter_step_class`
(`FunnelConvergence` / `FilterFeasibility`) and is NOT duplicated. The feasibility half,
WB05 Theorem 1, is already green as `WB_theorem1`; `wb_crit_run_theta_tendsto` below carries
it over to classified runs — outcome (51a) of WB05 Theorem 2.

Hypotheses IL1–IL7 (constants, anchors @ f651ed1f8, assert shapes, and the per-accept-type
IPM findings) live in the statements document, §4–§5.
-/

namespace GlobalizationProofs

namespace FilterCriticality

open Filter Topology SqpQuadratic SqpCriticality SqpCriticality.CriticalityRun

variable {X : Type}

/-- **IF-2's per-step decrease certificate** (WB05 Lemma 2's conclusion at the oracle): the
model slope is uniformly negative on the activated set — `m_k(α) ≤ −ε₂·α` for all trial step
sizes, i.e. `ε₂·α ≤ pred(α)` with `pred = −m`. The χ slot of the skeleton's certificate
signature is unused: activation (`χ_k ≥ ε`, `θ_k ≤ ε₁`) is carried by the theorems' gates,
matching WB05 Lemma 2's own hypothesis shape. WB05 proves the conclusion from Assumptions
(G2)–(G5); at the oracle it is a HYPOTHESIS (IL2) — the uniformity over `k` of `ε₁, ε₂` is
where the constraint qualification and compactness enter, exactly as SQ-1's L3 row records
for the funnel side. -/
def Wb05Cert (ε₂ : ℝ) : ℝ → ℝ → ℝ → Prop := fun _χ α pred => ε₂ * α ≤ pred

/-- **IF2-T1 — WB05 Theorem 2 outcome (51a) for classified runs**: a `CriticalityRun` of the
filter strategy is a reference filter run (`isRun`), so WB05 Theorem 1 applies verbatim —
`θ(x_k) → 0` under `η > 0`, the linear model (10) with bounded slope (Lemma 1), and `φ`
bounded below along the run. -/
theorem wb_crit_run_theta_tendsto
    (P : FilterParams) (D : CritData X) {η : ℝ} (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.openRegion) η D)
    (h0 : FilterInit P D.toLS (R.seq 0))
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : D.toLS.Linear s)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D.toLS (R.seq k)).φ)
    (hslope : ∀ k, |s (R.seq k).x| ≤ M) :
    Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) :=
  WB_theorem1 P η D.toLS hη hM hlin R.isRun h0 hbdd hslope

/-- **Monotone-trial membership** (the WB05 (19)/(42)/(43) route, the filter-admissibility
step of Lemma 9): a trial no worse than the current pair in BOTH coordinates inherits the
current pair's admissibility to an up-closed filter. This is the membership mechanism of the
acceptance-window statement IF2-T2. -/
theorem mem_of_pair_le {F : Set (ℝ × ℝ)} (hup : FilterParams.UpClosed F)
    {cur t : Meas} (hcur : cur.pair ∉ F) (hθ : t.θ ≤ cur.θ) (hφ : t.φ ≤ cur.φ) :
    t.pair ∉ F :=
  fun hin => hcur (hup t.pair hin cur.pair hθ hφ)

end FilterCriticality

end GlobalizationProofs
