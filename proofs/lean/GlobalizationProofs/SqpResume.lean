import GlobalizationProofs.FunnelConvergence

/-!
# hven SQP's restoration resume, as the code does it

This module models hven SQP's restoration resume clause by clause; every clause cites the code it
transcribes. Citations are to the hven tree at f651ed1f8 (re-anchored
2026-12-14 from the earlier pin a1bcf9a30; see the ANCHOR-DRIFT note below), read from the commit
itself (`git show f651ed1f8:<path>`; `src/sqp/sqp_solver.cpp` unless another file is named). It
replaces, as the model of hven, the candidate-relative relation
of an earlier revision (now `FunnelVariants.CandidateRelativeResume`, a hypothetical rule).

What the code does, in order:
1. **Entry** (`:7214-7220`, rule in `include/hven/detail/sqp/globalization/restoration.h:129-132`): a
   first request is serviced; a later one only if `entries < max_restoration_entries` and a step
   has been accepted since the previous resume. Otherwise the request is REFUSED and the solve ends
   `kNumericalError` / `kRestorationRefused` (`:7220-7244`). The count is incremented on entry
   (`:7264`). `max_restoration_entries` is per SOLVE, default 10, `0` refuses
   (`include/hven/sqp/sqp_options.h:530-544`). `eventually_of_count_le` turns the cap into a last
   resume.
2. **The comparison value** (`:7361-7364`): `excursion_h_in = constraint_violation_l1(st.ev)`, the
   ℓ₁ row violation AT THE REQUESTING ITERATE, recorded before the seed guard. In the model it is
   `(curM D st).θ`.
3. **The start point** (`:7366-7424`): an offered candidate (possibly a rejected trial) becomes the
   phase's start iff its values are finite and its violation is strictly below the requesting
   iterate's. `SeedStart` over-approximates this (every code seed is a `SeedStart`; not
   conversely). The start point never enters the resume test.
4. **The two arms** (re-pinned to `af040ad00`, 2026-12-18: `:8711-8728`), read at the phase's
   returned point `x_r` with `h_r = constraint_violation_l1(ev_r)`: the FEASIBILITY arm
   `feasible_resume = kkt_r.feasibility ≤ feas_tol` (inf-norm over rows and box, `:8712`), and the
   REDUCTION arm (`:8718-8724`) `restoration_resume_reduction > 0 ∧ ¬feasible ∧ box_r ≤ feas_tol
   ∧ h_r ≤ κ_r · excursion_h_in ∧` (the sub-solve certified nothing) (box `:8711`, `:8720`; gate
   `:8721`; the certifies-nothing conjuncts `:8722-8724` with `optimal_claims` at `:8715-8717`),
   with `excursion_h_in` the requesting iterate's violation (`:7613`). Both are refused for a
   stopped phase (`:8728`). The funnel width appears in NEITHER test.
5. **The re-base** (re-pinned to `af040ad00`, 2026-12-18): `resume_from_restoration(h_r)` (`:8756`
   → `src/sqp/globalization/funnel.cpp:133`, `τ' = (1−κ)h_r + κτ`, `κ = 0.5`,
   `include/hven/detail/sqp/globalization/funnel.h:113`), then, under
   `dynamic_cast<FunnelStrategy*>`, `admit_restored_point(h_r)` (`:8761-8763` → `funnel.cpp:152`,
   `τ⁺ = max(τ', h_r)`): Eq. (13) floored at the resumed point, `FunnelParams.floorRebase`. The
   0.2.1 resume (pin `907091f84`) was the bare Eq. (13) re-base `FunnelParams.rebase`; the
   statements about `rebase` below are facts of Eq. (13) alone. The floor is inactive under the
   gate from inside the funnel (`gate_floor_inactive`), so they transfer there.
6. **The watchdog caller** (`:9651-9708`, a different path: leaving warm full-step mode, not a
   restoration): re-base with `min(h_best, τ)` — `FunnelParams.clampRebase`. Armed only at funnel
   start (`:9568`) on a warm-state ingest (`:9607-9611`) and cleared on exit (`:9708`) or by a
   resume (`:8483`).

Units: `excursion_h_in` and `h_r` are both engine-unit ℓ₁ row violations (`:7355-7359`); the seed
guard compares CALLER-unit violations (`:7366-7371`). `SeedStart` therefore takes its own measure
`hc`; the two coincide when row scaling is off.

Exact real arithmetic throughout, as in the rest of the development.

**[ANCHOR-DRIFT 2026-12-14] Re-anchoring a1bcf9a30 → f651ed1f8 (prose only; no statement
changed).** Every `sqp_solver.cpp` citation in this module drifted between the two pins
(+95 to +215 lines), as did `sqp_options.h:541-555` (now `:530-544`) and
`sqp_options_fields.h:388-398` (now `:362-372`); `restoration.h:129-132`, `funnel.cpp:58-60`,
`funnel.cpp:129` (the re-base; `funnel.cpp:133` at `af040ad00`, re-anchored 2026-12-18),
`funnel.h:110` and `funnel.h:113` did not move. Each citation was located by
content, and the cited lines are byte-identical at their new anchors, so every statement
here still describes the code at f651ed1f8. Read at f651ed1f8, the OLD numbers land on
different code, so an old-number reading would mislead: e.g. the entry rule's old `:7116-7122`
is now the `RestorationOutcome` contract comment; the old count `:7166` is an exception-scope
comment, while the old comparison-value `:7263-7266` is now the entry count itself; the old arms
`:8339-8352` are now the `return_entry_point` stash restore; the old re-base `:8384` is now the
`h_r` measurement; the old watchdog `:9456-9513` is now the non-finite-rollback / budget-best
handling; and the old zero-step commit lines `:11224-11226`, `:11250-11252`, `:11298-11302` now
land on the QP-FAILURE-STEP gate (its entry conditions, `:11222-11228`), the accept branch of
that step's `judge` call (`:11246-11252`) and the `qp_failures_routed` counter — a JUDGED path,
the opposite of the unjudged zero-step commit the text describes. The zero-step commit itself
is unchanged at `:11439-11441`, `:11465-11467`, `:11513-11517` (`zero_step`, the
`kAcceptObjectiveStep` verdict without `judge`, and `note_unjudged_commit`). Docstrings below carrying re-anchored numbers are tagged
`[ANCHOR-DRIFT 2026-12-14]`.
-/

namespace GlobalizationProofs

namespace SqpResume

open Filter Topology

variable {X : Type}

/-! ## The relations -/

/-- **The phase's start point, over-approximated** (`sqp_solver.cpp:7366-7424`). `hc` is the
caller-unit ℓ₁ violation the guard reads. The phase starts at the requesting iterate `xreq`, or at
an offered candidate `c` whose violation is strictly lower (`:7382`, `:7394`:
`constraint_violation_l1(...) < h_entry`). This is an OVER-APPROXIMATION: every code seed is a
`SeedStart` (the finiteness screens `:7370`, `:7381`, `:7383`, `:7406` can only refuse a
candidate), but not conversely — when a finite candidate is strictly less violated the code must
take it (`:7413-7415`), while `SeedStart` also admits `xreq`. It has no finiteness predicate and
does not make the choice deterministic; `seedStart_le` needs neither. [ANCHOR-DRIFT 2026-12-14:
re-anchored from a1bcf9a30; cited lines unchanged, statement still describes the code; module
header.] -/
def SeedStart (hc : X → ℝ) (xreq : X) (cand : Option X) (start : X) : Prop :=
  start = xreq ∨ ∃ c, cand = some c ∧ hc c < hc xreq ∧ start = c

/-- The start point is never worse than the requesting iterate (in the guard's measure). -/
theorem seedStart_le {hc : X → ℝ} {xreq start : X} {cand : Option X}
    (h : SeedStart hc xreq cand start) : hc start ≤ hc xreq := by
  rcases h with rfl | ⟨c, _, hlt, rfl⟩
  · exact le_rfl
  · exact hlt.le

/-- What the resume tests read at the returned point beyond its measures. -/
structure ResumeObs (X : Type) where
  /-- `kkt_r.feasibility`: inf-norm over rows and box (`sqp_solver.cpp:8435`). -/
  feas : X → ℝ
  /-- `box_violation_l1(x_r, ...)` (`sqp_solver.cpp:8434`). -/
  box : X → ℝ
  /-- The sub-solve certified nothing: `kNumericalError`, `kStalled`, the phase's own work limit
  with a stall, or a `kOptimal` inside the no-claim margin (`sqp_solver.cpp:8445-8447`, with
  `optimal_claims` at `:8438-8440`). -/
  noClaim : X → Prop
  /-- The phase was not stopped in recovery (`sqp_solver.cpp:8451`). [ANCHOR-DRIFT 2026-12-14:
  this structure's field anchors re-anchored from a1bcf9a30; cited lines unchanged.] -/
  unstopped : X → Prop

/-- **`ResumeEligible`**: the reduction arm's conditions other than the violation comparison
(`sqp_solver.cpp:8441-8451`): not feasible by the convergence test's measure (`!feasible_resume`,
`:8442`), box held (`box_r ≤ feas_tol`, `:8443`), the sub-solve certified nothing (`:8445-8447`),
not stopped (`:8451`). [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; cited lines
unchanged, statement still describes the code.] -/
def ResumeEligible (O : ResumeObs X) (εf : ℝ) (y : X) : Prop :=
  ¬ O.feas y ≤ εf ∧ O.box y ≤ εf ∧ O.noClaim y ∧ O.unstopped y

/-- **hven SQP's restoration resume** (`sqp_solver.cpp:8711-8775` at `af040ad00`; re-pinned
2026-12-18 with the floored re-base). `εf` is
`common.feasibility_tol`; `κr` is `advanced.restoration_resume_reduction` (default 0.1, validated
to `[0, 1)`, `include/hven/detail/sqp/sqp_options_fields.h:362-372`). The state before the step is
the REQUESTING iterate with the width in force; the returned point is `y`. [ANCHOR-DRIFT
2026-12-14: this relation's and its constructors' anchors re-anchored from a1bcf9a30; cited lines
unchanged, statement still describes the code; module header.] -/
inductive HvenResume (P : FunnelParams) (O : ResumeObs X) (εf κr : ℝ) (D : LSData X) :
    St X ℝ → St X ℝ → Prop
  /-- The feasibility arm: `feasible_resume = kkt_r.feasibility <= feas_tol` (S:8712), not
  stopped (S:8728); re-base S:8756 → FC:133, then the floor S:8761-8763 → FC:152. -/
  | feasibility (st : St X ℝ) (y : X) (hf : O.feas y ≤ εf) (hu : O.unstopped y) :
      HvenResume P O εf κr D st ⟨y, P.floorRebase st.s (D.meas y).θ⟩
  /-- The reduction arm: `restoration_resume_reduction > 0` (S:8719), `ResumeEligible`
  (S:8719-8724, S:8728), and `h_r <= restoration_resume_reduction * excursion_h_in` (S:8721) with
  `excursion_h_in` the REQUESTING iterate's violation (S:7613); re-base and floor as above. -/
  | reduction (st : St X ℝ) (y : X) (hκ : 0 < κr) (he : ResumeEligible O εf y)
      (hred : (D.meas y).θ ≤ κr * (curM D st).θ) :
      HvenResume P O εf κr D st ⟨y, P.floorRebase st.s (D.meas y).θ⟩

/-- The reduction arm's content that the width argument uses: some `y` with
`h(y) ≤ κr · h(requesting iterate)`, re-based by Eq. (13). A superset of the 0.2.1 code's arm
(the eligibility conditions are dropped), so positive results about it held for that arm. This is
the 0.2.1 (Eq. (13)) arm, kept for the historical statements; the shipped arm at `af040ad00` is
floored (`ReductionArmF`), and from inside the funnel the two coincide
(`reductionArm_of_memberF`). -/
def ReductionArm (P : FunnelParams) (κr : ℝ) (D : LSData X) (st st' : St X ℝ) : Prop :=
  ∃ y, (D.meas y).θ ≤ κr * (curM D st).θ ∧ st' = ⟨y, P.rebase st.s (D.meas y).θ⟩

/-- The reduction arm with the shipped floored re-base (`af040ad00`, `floorRebase`). A superset
of the code's arm (the eligibility conditions are dropped). -/
def ReductionArmF (P : FunnelParams) (κr : ℝ) (D : LSData X) (st st' : St X ℝ) : Prop :=
  ∃ y, (D.meas y).θ ≤ κr * (curM D st).θ ∧ st' = ⟨y, P.floorRebase st.s (D.meas y).θ⟩

/-- Every hven resume is a reduction-arm step or a feasibility-arm step (both floored,
`af040ad00`; definitional). -/
theorem hvenResume_cases {P : FunnelParams} {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {st st' : St X ℝ} (h : HvenResume P O εf κr D st st') :
    ReductionArmF P κr D st st' ∨
      ∃ y, O.feas y ≤ εf ∧ st' = ⟨y, P.floorRebase st.s (D.meas y).θ⟩ := by
  cases h with
  | feasibility y hf _ => exact Or.inr ⟨y, hf, rfl⟩
  | reduction y _ _ hred => exact Or.inl ⟨y, hred, rfl⟩

/-! ## The re-base under the ACTUAL gate `h_r ≤ κr · h_e` (`h_e` = requesting iterate) -/

variable (P : FunnelParams)

/-- The contraction factor of a reduction resume from inside the funnel: `κ + (1−κ)κr`. -/
def ρr (κr : ℝ) : ℝ := P.κ + (1 - P.κ) * κr

theorem ρr_lt_one {κr : ℝ} (hκr1 : κr < 1) : ρr P κr < 1 := by
  unfold ρr; nlinarith [mul_lt_mul_of_pos_left hκr1 (sub_pos.mpr P.hκ1)]

/-- The re-base under the gate is bounded by its value at the gate: `τ⁺ ≤ (1−κ)κr·h_e + κτ`;
equivalently `τ⁺ − τ ≤ (1−κ)(κr·h_e − τ)`.
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. The floored form is `gate_floorRebase_bound`. -/
theorem gate_rebase_bound (τ he hr κr : ℝ) (hg : hr ≤ κr * he) :
    P.rebase τ hr ≤ (1 - P.κ) * (κr * he) + P.κ * τ ∧
      P.rebase τ hr - τ ≤ (1 - P.κ) * (κr * he - τ) := by
  have := mul_le_mul_of_nonneg_left hg (sub_pos.mpr P.hκ1).le
  unfold FunnelParams.rebase
  constructor <;> nlinarith

/-- **Contraction from inside the funnel.** If the requesting iterate is inside the funnel
(`h_e ≤ τ`) and `0 ≤ κr < 1`, every reduction resume keeps the resumed point inside the re-based
funnel and contracts the width: `h_r ≤ τ⁺ ≤ (κ + (1−κ)κr)·τ`. At hven's defaults (`κ = 0.5`,
`κr = 0.1`) the factor is `0.55`.
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. The floored form is `gate_contract_floor`. -/
theorem gate_contract (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (hκr1 : κr < 1) (he0 : 0 ≤ he)
    (hin : he ≤ τ) (hg : hr ≤ κr * he) :
    hr ≤ P.rebase τ hr ∧ P.rebase τ hr ≤ ρr P κr * τ := by
  have hτ : 0 ≤ τ := le_trans he0 hin
  have h1 : κr * he ≤ κr * τ := mul_le_mul_of_nonneg_left hin hκr0
  have h2 : κr * τ ≤ τ := by nlinarith
  refine ⟨P.rebase_member τ hr (by linarith), ?_⟩
  have hb := (gate_rebase_bound P τ he hr κr hg).1
  have h3 := mul_le_mul_of_nonneg_left h1 (sub_pos.mpr P.hκ1).le
  unfold ρr; nlinarith

/-- **When the re-base can widen, exactly.** For a requesting violation `h_e ≥ 0` and
`κr ≥ 0`, some admissible `h_r ∈ [0, κr·h_e]` widens the funnel iff `τ < κr·h_e`. At the default
`κr = 0.1` that needs the REQUESTING iterate to carry `h_e > 10τ` — a point far outside its own
funnel (reached, e.g., after a feasibility-arm resume with `h_r > τ`, a watchdog exit with
`h_best > τ`, or a warm full-step commit), never merely a large candidate start. The widening is
then at most `(1−κ)(κr·h_e − τ)` (`gate_rebase_bound`).
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. The floored form is
`gate_widen_iff_floor`. -/
theorem gate_widen_iff (τ he κr : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) :
    (∃ hr, 0 ≤ hr ∧ hr ≤ κr * he ∧ τ < P.rebase τ hr) ↔ τ < κr * he := by
  constructor
  · rintro ⟨hr, _, hg, hw⟩
    have : τ < hr := not_le.mp (fun hc => absurd ((P.rebase_le_iff τ hr).mpr hc) (not_le.mpr hw))
    linarith
  · intro h
    exact ⟨κr * he, mul_nonneg hκr0 he0, le_rfl, by linarith [(P.rebase_widens τ _ h).2.1]⟩

/-- **Uniform contraction, exactly.** For any `c`, every admissible `h_r ∈ [0, κr·h_e]` gives
`τ⁺ ≤ (κ + (1−κ)c)·τ` iff `κr·h_e ≤ c·τ`. So the re-base never widens (`c = 1`) iff
`κr·h_e ≤ τ`, and it contracts by `ρr` (`c = κr`) whenever `h_e ≤ τ`.
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. The floored
form is `gate_uniform_iff_floor` (for `c ≤ 1`, `0 ≤ τ` only). -/
theorem gate_uniform_iff (τ he κr c : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) :
    (∀ hr, 0 ≤ hr → hr ≤ κr * he → P.rebase τ hr ≤ (P.κ + (1 - P.κ) * c) * τ) ↔
      κr * he ≤ c * τ := by
  have hk := sub_pos.mpr P.hκ1
  constructor
  · intro h
    have h1 := h (κr * he) (mul_nonneg hκr0 he0) le_rfl
    unfold FunnelParams.rebase at h1
    by_contra hc
    have hc' := not_le.mp hc
    nlinarith [mul_pos hk (sub_pos.mpr hc')]
  · intro h hr _ hg
    have hb := (gate_rebase_bound P τ he hr κr hg).1
    nlinarith [mul_le_mul_of_nonneg_left h hk.le]

/-! ## The shipped floored re-base under the actual gate (pin `af040ad00`)

`floorRebase τ h_r = max(rebase τ h_r, h_r)` (S:8756 then S:8761-8763; FC:133, FC:152). These are
the `gate_*` facts carried over to it; the `rebase` forms above stay as facts of Eq. (13) alone. -/

/-- **From inside the funnel the floor never acts**: a gated resume from a requester inside its
funnel is Eq. (13) bit for bit. The hypothesis `0 ≤ κr` of the approved statement was dropped as
unused (2026-12-18): `h_r ≤ κr·h_e ≤ h_e ≤ τ` needs only `κr ≤ 1` and `0 ≤ h_e`. -/
theorem gate_floor_inactive {τ he hr κr : ℝ} (hκr1 : κr ≤ 1) (he0 : 0 ≤ he) (hin : he ≤ τ)
    (hg : hr ≤ κr * he) : P.floorRebase τ hr = P.rebase τ hr :=
  P.floorRebase_of_le (by nlinarith)

/-- The floored re-base under the gate: `τ⁺ ≤ max((1−κ)κr·h_e + κτ, κr·h_e)`; equivalently
`τ⁺ − τ ≤ max((1−κ)(κr·h_e − τ), κr·h_e − τ)`. -/
theorem gate_floorRebase_bound (τ he hr κr : ℝ) (hg : hr ≤ κr * he) :
    P.floorRebase τ hr ≤ max ((1 - P.κ) * (κr * he) + P.κ * τ) (κr * he) ∧
      P.floorRebase τ hr - τ ≤ max ((1 - P.κ) * (κr * he - τ)) (κr * he - τ) := by
  have h1 : P.floorRebase τ hr ≤ max ((1 - P.κ) * (κr * he) + P.κ * τ) (κr * he) :=
    max_le_max (gate_rebase_bound P τ he hr κr hg).1 hg
  refine ⟨h1, ?_⟩
  have e : max ((1 - P.κ) * (κr * he - τ)) (κr * he - τ) =
      max ((1 - P.κ) * (κr * he) + P.κ * τ) (κr * he) - τ := by
    rw [← max_sub_sub_right]; congr 1; ring
  rw [e]; linarith

/-- **Contraction from inside the funnel, floored**: `h_r ≤ τ⁺ ≤ (κ + (1−κ)κr)·τ` (the floor is
inactive there, `gate_floor_inactive`, so this is `gate_contract`). -/
theorem gate_contract_floor (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (hκr1 : κr < 1) (he0 : 0 ≤ he)
    (hin : he ≤ τ) (hg : hr ≤ κr * he) :
    hr ≤ P.floorRebase τ hr ∧ P.floorRebase τ hr ≤ ρr P κr * τ := by
  rw [gate_floor_inactive P hκr1.le he0 hin hg]
  exact gate_contract P τ he hr κr hκr0 hκr1 he0 hin hg

/-- **When the floored re-base can widen, exactly**: as `gate_widen_iff`, some admissible
`h_r ∈ [0, κr·h_e]` widens the funnel iff `τ < κr·h_e` (`floorRebase_widen_iff`). -/
theorem gate_widen_iff_floor (τ he κr : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) :
    (∃ hr, 0 ≤ hr ∧ hr ≤ κr * he ∧ τ < P.floorRebase τ hr) ↔ τ < κr * he := by
  constructor
  · rintro ⟨hr, _, hg, hw⟩
    exact lt_of_lt_of_le ((P.floorRebase_widen_iff τ hr).mp hw) hg
  · intro h
    exact ⟨κr * he, mul_nonneg hκr0 he0, le_rfl, (P.floorRebase_widen_iff τ _).mpr h⟩

/-- **Uniform contraction, floored.** The iff holds for the floored re-base only for `c ≤ 1` and
`0 ≤ τ` (for `c > 1` an admissible `h_r = c·τ` exceeds `(κ + (1−κ)c)·τ`). -/
theorem gate_uniform_iff_floor (τ he κr c : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he)
    (hc1 : c ≤ 1) (hτ : 0 ≤ τ) :
    (∀ hr, 0 ≤ hr → hr ≤ κr * he → P.floorRebase τ hr ≤ (P.κ + (1 - P.κ) * c) * τ) ↔
      κr * he ≤ c * τ := by
  have hk := sub_pos.mpr P.hκ1
  constructor
  · intro h
    have h1 := le_trans (le_max_left _ _) (h (κr * he) (mul_nonneg hκr0 he0) le_rfl)
    unfold FunnelParams.rebase at h1
    by_contra hc
    have hc' := not_le.mp hc
    nlinarith [mul_pos hk (sub_pos.mpr hc')]
  · intro h hr _ hg
    have hb := (gate_rebase_bound P τ he hr κr hg).1
    refine max_le (by nlinarith [mul_le_mul_of_nonneg_left h hk.le]) ?_
    nlinarith [mul_nonneg (mul_nonneg P.hκ0.le (sub_nonneg.mpr hc1)) hτ]

/-! ## The three candidate repairs under the actual gate -/

/-- Repair 1, the clamp, is INACTIVE under the gate from inside the funnel: `min(h_r, τ) = h_r`,
so it equals the unclamped re-base and inherits `gate_contract`. (In hven the clamp is on the
watchdog path only, `sqp_solver.cpp:9651-9708`, whose argument `h_best` is not gated: there it
never widens, `clamp_le`, restores membership only if `h_best ≤ τ`, `clamp_member_iff`, and gives
no contraction at `h_best = τ`, `clamp_no_contraction`.) [ANCHOR-DRIFT 2026-12-14: watchdog
lines re-anchored from a1bcf9a30 `:9456-9513`; unchanged code.]
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. -/
theorem clamp_gate (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (hκr1 : κr < 1) (he0 : 0 ≤ he)
    (hin : he ≤ τ) (hg : hr ≤ κr * he) :
    P.clampRebase τ hr = P.rebase τ hr ∧ hr ≤ P.clampRebase τ hr ∧
      P.clampRebase τ hr ≤ ρr P κr * τ := by
  have hτ : 0 ≤ τ := le_trans he0 hin
  have hle : hr ≤ τ := by nlinarith [mul_le_mul_of_nonneg_left hin hκr0]
  have heq : P.clampRebase τ hr = P.rebase τ hr := by
    unfold FunnelParams.clampRebase FunnelParams.rebase; rw [min_eq_left hle]
  rw [heq]
  exact ⟨rfl, gate_contract P τ he hr κr hκr0 hκr1 he0 hin hg⟩

/-- Repair 3, FL02's cut `max(h_r, τ/10)`, under the gate from inside the funnel: membership and
contraction by `max(κr, 1/10)`.
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. -/
theorem flCut_gate (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) (hin : he ≤ τ)
    (hg : hr ≤ κr * he) :
    hr ≤ FunnelParams.flCut τ hr ∧ FunnelParams.flCut τ hr ≤ max κr (1 / 10) * τ := by
  have hτ : 0 ≤ τ := le_trans he0 hin
  refine ⟨FunnelParams.flCut_member τ hr, max_le ?_ ?_⟩
  · nlinarith [mul_le_mul_of_nonneg_left hin hκr0,
      mul_le_mul_of_nonneg_right (le_max_left κr (1 / 10)) hτ]
  · nlinarith [mul_le_mul_of_nonneg_right (le_max_right κr (1 / 10 : ℝ)) hτ]

/-- ... and at `κr ≤ 1/10` (hven's default `0.1`) the cut is exactly `τ/10`.
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. -/
theorem flCut_gate_eq (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (hκr : κr ≤ 1 / 10) (he0 : 0 ≤ he)
    (hin : he ≤ τ) (hg : hr ≤ κr * he) : FunnelParams.flCut τ hr = τ / 10 := by
  have hτ : 0 ≤ τ := le_trans he0 hin
  have : hr ≤ τ / 10 := by
    nlinarith [mul_le_mul_of_nonneg_left hin hκr0, mul_le_mul_of_nonneg_right hκr hτ]
  exact max_eq_right this

/-- Repair 2, KLV24's exit test, is IMPLIED by hven's gate from inside the funnel whenever
`κr ≤ β` (hven: `κr = 0.1 ≤ β = 0.99`, `funnel.h:110`): `h_r ≤ β·min(τ, h_e)`; so `klvExit`'s
membership, contraction by `ρ` and interior margin hold as well. The two differ only when
`h_e > τ`: KLV's test still bounds `h_r ≤ βτ` (contraction), hven's gate does not
(`gate_widen_iff`).
A fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is
inactive under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers
there. -/
theorem gate_implies_klvExit (τ he hr κr : ℝ) (hκrβ : κr ≤ P.β) (he0 : 0 ≤ he) (hin : he ≤ τ)
    (hg : hr ≤ κr * he) : hr ≤ P.β * min τ he := by
  rw [min_eq_right hin]
  exact le_trans hg (mul_le_mul_of_nonneg_right hκrβ he0)

/-! ## Runs -/

section Runs

variable (η : ℝ) (D : LSData X)

/-- **Reduction resumes, as a RULE (uncapped).** Runs whose steps are reference steps of the
published funnel (hven SQP: (8), (10), (11), (12), (13)) or reduction-arm resumes under the ACTUAL
gate `h_r ≤ κr · h(requesting iterate)` with `0 ≤ κr < 1`, started inside the funnel, with `f`
bounded below: `h → 0`. No hypothesis on how often resumes recur: membership is preserved by both
kinds of step, so every resume contracts by `ρr` and `resume_contractive_theorem1` applies.
Infinitely many resumes are not reachable in one shipped solve (the cap; see
`sqp_capped_resume_outcome_of_reference_steps`); this says the reduction arm would be safe without
the cap. This is the 0.2.1 (Eq. (13)) resume, `ReductionArm`; the shipped floored form is
`reduction_theorem1_floor`. -/
theorem reduction_theorem1 (hη : 0 < η) {κr : ℝ} (hκr0 : 0 ≤ κr) (hκr1 : κr < 1)
    {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArm P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | ⟨y, hg, he⟩
      · exact (refStep_preserves P.klv_lawful ih hR).1
      · rw [he]
        exact (gate_contract P _ _ _ κr hκr0 hκr1 (curM D (seq n)).θ_nonneg ih hg).1
  refine resume_contractive_theorem1 P η D hη (ρr_lt_one P hκr1) (fun k => ?_) h0 hbdd
  rcases hstep k with hR | ⟨y, hg, he⟩
  · exact Or.inl hR
  · right
    rw [he]
    exact gate_contract P _ _ _ κr hκr0 hκr1 (curM D (seq k)).θ_nonneg (hmem k) hg

/-- **A floored reduction step from inside the funnel is an Eq. (13) step**: the floor is
inactive there (`gate_floor_inactive`), so the historical statements about `ReductionArm` apply to
it. The hypothesis `0 ≤ κr` of the approved statement was dropped as unused (2026-12-18): the
derivation `h_r ≤ κr·h_e ≤ h_e` reads only `θ ≥ 0` and `κr ≤ 1`. -/
theorem reductionArm_of_memberF {κr : ℝ} {st st' : St X ℝ} (h_kr1 : κr ≤ 1)
    (hin : (curM D st).θ ≤ st.s) (h : ReductionArmF P κr D st st') : ReductionArm P κr D st st' := by
  obtain ⟨y, hg, he⟩ := h
  refine ⟨y, hg, ?_⟩
  rw [he, gate_floor_inactive P h_kr1 (curM D st).θ_nonneg hin hg]

/-- **`reduction_theorem1` for the shipped floored re-base**: reference steps and floored
reduction-arm resumes (`ReductionArmF`), started inside the funnel, `f` bounded below: `h → 0`.
Proved as `reduction_theorem1`, with `gate_contract_floor` in place of `gate_contract` (the
`_floor` run lemma `reduction_run_never_widens_floor` lives in `SqpResumeClamped`, which imports
this module). -/
theorem reduction_theorem1_floor (hη : 0 < η) {κr : ℝ} (hκr0 : 0 ≤ κr) (hκr1 : κr < 1)
    {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArmF P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | ⟨y, hg, he⟩
      · exact (refStep_preserves P.klv_lawful ih hR).1
      · rw [he]
        exact (gate_contract_floor P _ _ _ κr hκr0 hκr1 (curM D (seq n)).θ_nonneg ih hg).1
  refine resume_contractive_theorem1 P η D hη (ρr_lt_one P hκr1) (fun k => ?_) h0 hbdd
  rcases hstep k with hR | ⟨y, hg, he⟩
  · exact Or.inl hR
  · right
    rw [he]
    exact gate_contract_floor P _ _ _ κr hκr0 hκr1 (curM D (seq k)).θ_nonneg (hmem k) hg

/-- A predicate on indices whose every prefix has at most `M` members holds only finitely often. -/
theorem eventually_of_count_le {R : ℕ → Prop} [DecidablePred R] (M : ℕ)
    (h : ∀ n, ((Finset.range n).filter R).card ≤ M) : ∃ K, ∀ k ≥ K, ¬ R k := by
  by_contra hne
  have hinf : ∀ K, ∃ k ≥ K, R k := by
    intro K
    by_contra hK
    exact hne ⟨K, fun k hk hR => hK ⟨k, hk, hR⟩⟩
  have key : ∀ m : ℕ, ∃ n, m ≤ ((Finset.range n).filter R).card := by
    intro m
    induction m with
    | zero => exact ⟨0, Nat.zero_le _⟩
    | succ m ih =>
      obtain ⟨n, hn⟩ := ih
      obtain ⟨k, hk, hRk⟩ := hinf n
      refine ⟨k + 1, ?_⟩
      have hsub : (Finset.range n).filter R ⊆ (Finset.range k).filter R :=
        Finset.filter_subset_filter _ (Finset.range_mono hk)
      have hins : (Finset.range (k + 1)).filter R = insert k ((Finset.range k).filter R) := by
        rw [Finset.range_add_one, Finset.filter_insert]; simp [hRk]
      have hnot : k ∉ (Finset.range k).filter R := by simp
      rw [hins, Finset.card_insert_of_notMem hnot]
      have := Finset.card_le_card hsub
      omega
  obtain ⟨n, hn⟩ := key (M + 1)
  have := h n
  omega

/-- **CONDITIONAL (kind B): the capped resume outcome, given that every other accepted transition
is a reference step.** Index the main loop by its accepted transitions (rejected trials, which keep
the point and the width, collapsed — the indexing KLV24 Theorem 1 uses). HYPOTHESIS: every
transition is a reference step of the published funnel or an hven resume (either arm), and the
resume indices are capped: at most `Mcap` in every prefix (one solve: `max_restoration_entries`,
default 10, `include/hven/sqp/sqp_options.h:530-544`, enforced at `sqp_solver.cpp:7214-7220` with
the count at `:7264`). CONCLUSION: the resumes stop, and with `f` bounded below `h → 0` — no
membership hypothesis anywhere (`resume_finite_theorem1`). A later request refused by the cap ends
the solve (`sqp_solver.cpp:7220-7244`), a finite run.

This is NOT a theorem about every shipped run: hven SQP also takes accepted transitions that are
neither a reference step nor a resume — warm full-step accepts (`src/sqp/globalization/funnel.cpp:58-60`),
the watchdog restore (`sqp_solver.cpp:9651-9708`) and unjudged zero-step commits
(`sqp_solver.cpp:11439-11441`, `:11465-11467`, `:11513-11517`). For a run in which these occur
only finitely often see `sqp_capped_resume_outcome_of_eventual_reference_steps`.
[ANCHOR-DRIFT 2026-12-14: anchors re-anchored from a1bcf9a30. The old zero-step numbers
`:11224-11226`, `:11250-11252`, `:11298-11302` read at f651ed1f8 land on the QP-failure-step
gate, the accept branch of its `judge` call and its routing counter (a judged path); the unjudged zero-step commit is unchanged at the new
anchors above, so the statement still describes the code.] -/
theorem sqp_capped_resume_outcome_of_reference_steps (hη : 0 < η) {O : ResumeObs X} {εf κr : ℝ}
    {R : ℕ → Prop} [DecidablePred R] (Mcap : ℕ) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ HvenResume P O εf κr D (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := eventually_of_count_le Mcap hcap
  exact resume_finite_theorem1 P η D hη (K := K)
    (fun k hk => (hstep k).resolve_right (fun h => hK k hk h.1)) hbdd

/-- **CONDITIONAL (kind B): the capped resume outcome after a finite non-reference prefix.** As
`sqp_capped_resume_outcome_of_reference_steps`, but the transition hypothesis is required only
from some index `K₀` on: before `K₀` the transitions are ARBITRARY. So the conclusion (`h → 0`
with `f` bounded below) holds for any run in which warm full-step accepts, the watchdog restore,
unjudged zero-step commits and every other transition outside the reference relation occur only
finitely often, and resumes are capped. Whether hven's shipped runs satisfy that hypothesis is
NOT established: the watchdog restore happens at most once per solve, but full-step mode and
zero-step commits have no per-solve bound independent of the iteration budget (README, model–code
item 16). -/
theorem sqp_capped_resume_outcome_of_eventual_reference_steps (hη : 0 < η) {O : ResumeObs X}
    {εf κr : ℝ} {R : ℕ → Prop} [DecidablePred R] (Mcap : ℕ) {seq : ℕ → St X ℝ} {K₀ : ℕ}
    (hstep : ∀ k ≥ K₀, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ HvenResume P O εf κr D (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := eventually_of_count_le Mcap hcap
  exact resume_finite_theorem1 P η D hη (K := max K K₀)
    (fun k hk => (hstep k (le_trans (le_max_right K K₀) hk)).resolve_right
      (fun h => hK k (le_trans (le_max_left K K₀) hk) h.1)) hbdd

end Runs

end SqpResume

end GlobalizationProofs
