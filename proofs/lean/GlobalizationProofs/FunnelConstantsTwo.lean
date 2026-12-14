import GlobalizationProofs.FunnelRate
import GlobalizationProofs.IpmWipe

/-!
# SF-7: two funnels under one citation — per-engine contraction constants (strat F10)

Menu entry SF-7, code pinned at `m8-api-round` @ f651ed1f8. The two engines ship DIFFERENT
funnel constants under the same KLV citation:
* SQP: `β = 0.99`, `κ = 0.5`, `τ̄ = 100`, `κ̄ = 1.25`
  (`include/hven/detail/sqp/globalization/funnel.h:90-113` — KLV Table 1 verbatim);
* IPM: `β = 0.9999`, `κ = 0.5`, `τ̄ = 1.0`, `κ̄ = 1.5`
  (`include/hven/detail/ipm/globalization/funnel_acceptance.h:14-23` — the reference
  implementation's option defaults).

The contraction-rate lemmas are PROVED (`klv_contract`, `max_contract`,
`ρ = 1 − (1−β)(1−κ)`); what SF-7 adds is the instantiation at both constant sets as NAMED
corollaries, so the cross-engine claim "which funnel is this?" is a checked artifact:
* SQP: `ρ = 1 − 0.01·0.5 = 0.995` — an accepted h-type step contracts the width by at least
  half a percent (`sqp_rho_eq`, `sqp_klv_contract`);
* IPM: `ρ = 1 − 0.0001·0.5 = 0.99995` — two hundred times weaker per step (`ipm_rho_eq`;
  `ipm_max_contract` at the SHIPPED max-form update under membership — review SF-7 addition;
  `ipm_klv_contract` as the (13)-form shared-citation comparison point), and `rho_gap`:
  ρ_IPM > ρ_SQP.
The constants DECISION (which β) is the register's A/B; these corollaries only pin what each
choice buys per accepted h-type step.

`hvenSqpFunnelParams` is the SQP constant set as a `FunnelParams` (with KLV's own δ = 0.999,
`funnel.h:95`); the IPM set is `IpmWipe.ipmWipeParams` (its δ is inhabited, not shipped — the
IPM switching is the W&B form; see that module's note).
-/

namespace GlobalizationProofs

namespace FunnelConstantsTwo

/-- The SQP engine's funnel constants (`funnel.h:90-113`, KLV Table 1 verbatim):
τ̄ = 100, κ̄ = 1.25, β = 0.99, κ = 0.5, δ = 0.999. -/
noncomputable def hvenSqpFunnelParams : FunnelParams where
  τbar := 100
  κbar := 5 / 4
  β := 99 / 100
  κ := 1 / 2
  δ := 999 / 1000
  hτbar := by norm_num
  hκbar := by norm_num
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := by norm_num

/-- SQP contraction factor: `ρ = 1 − (1 − 0.99)(1 − 0.5) = 0.995`. -/
theorem sqp_rho_eq : hvenSqpFunnelParams.ρ = 199 / 200 := by
  unfold FunnelParams.ρ hvenSqpFunnelParams; norm_num

/-- IPM contraction factor: `ρ = 1 − (1 − 0.9999)(1 − 0.5) = 0.99995`. -/
theorem ipm_rho_eq : IpmWipe.ipmWipeParams.ρ = 19999 / 20000 := by
  unfold FunnelParams.ρ IpmWipe.ipmWipeParams; norm_num

/-- **SQP named corollary**: an accepted h-type step of the SQP funnel (update (13)) contracts
the width to at most `0.995·τ`. -/
theorem sqp_klv_contract (τ : ℝ) (cur t : Meas) (hp : t.θ ≤ hvenSqpFunnelParams.β * τ) :
    hvenSqpFunnelParams.klvUpdate τ cur t ≤ (199 / 200) * τ := by
  rw [← sqp_rho_eq]
  exact hvenSqpFunnelParams.klv_contract τ cur t hp

/-- **IPM (13)-form comparison point**: an accepted h-type step under KLV's published update
(13) at the IPM constants contracts the width to at most `0.99995·τ` — two hundred times weaker
per step than the SQP funnel's bound. NOTE: the shipped IPM update is the MAX form, not (13) —
this lemma is the shared-citation comparison point only; the shipped-update corollary is
`ipm_max_contract` below. -/
theorem ipm_klv_contract (τ : ℝ) (cur t : Meas) (hp : t.θ ≤ IpmWipe.ipmWipeParams.β * τ) :
    IpmWipe.ipmWipeParams.klvUpdate τ cur t ≤ (19999 / 20000) * τ := by
  rw [← ipm_rho_eq]
  exact IpmWipe.ipmWipeParams.klv_contract τ cur t hp

/-- **IPM named corollary at the SHIPPED update** (review SF-7): an accepted h-type step of the
IPM funnel's max-form update (`register_accepted_step`,
`ipm_solver_globalization.cpp:1935-1950`) contracts the width to at most `0.99995·τ`, under the
membership proviso `cur.θ ≤ τ` that `max_contract` needs (`max_contract_needs_membership`). -/
theorem ipm_max_contract (τ : ℝ) (cur t : Meas) (hc : cur.θ ≤ τ)
    (hp : t.θ ≤ IpmWipe.ipmWipeParams.β * τ) :
    IpmWipe.ipmWipeParams.maxUpdate τ cur t ≤ (19999 / 20000) * τ := by
  rw [← ipm_rho_eq]
  exact IpmWipe.ipmWipeParams.max_contract τ cur t hc hp

/-- The gap, as a checked inequality: the IPM funnel's per-step contraction bound is strictly
weaker than the SQP funnel's. -/
theorem rho_gap : hvenSqpFunnelParams.ρ < IpmWipe.ipmWipeParams.ρ := by
  rw [sqp_rho_eq, ipm_rho_eq]; norm_num

end FunnelConstantsTwo

end GlobalizationProofs
