import GlobalizationProofs.FunnelConvergence

/-!
# hven SQP's restoration resume, as the code does it

This module models hven SQP's restoration resume clause by clause; every clause cites the code it
transcribes. Citations are to the hven tree at `m8-api-round` @ a1bcf9a30 (`src/sqp/sqp_solver.cpp`
unless another file is named). It replaces, as the model of hven, the candidate-relative relation
of an earlier revision (now `FunnelVariants.CandidateRelativeResume`, a hypothetical rule).

What the code does, in order:
1. **Entry** (`:7122-7130`, rule in `include/hven/detail/sqp/globalization/restoration.h:129-132`): a
   first request is serviced; a later one only if `entries < max_restoration_entries` and a step
   has been accepted since the previous resume. Otherwise the request is REFUSED and the solve ends
   `kNumericalError` / `kRestorationRefused` (`:7134-7157`). The count is incremented on entry
   (`:7178`). `max_restoration_entries` is per SOLVE, default 10, `0` refuses
   (`include/hven/sqp/sqp_options.h:541-555`). `eventually_of_count_le` turns the cap into a last
   resume.
2. **The comparison value** (`:7265-7268`): `excursion_h_in = constraint_violation_l1(st.ev)`, the
   ℓ₁ row violation AT THE REQUESTING ITERATE, recorded before the seed guard. In the model it is
   `(curM D st).θ`.
3. **The start point** (`:7270-7301`): an offered candidate (possibly a rejected trial) becomes the
   phase's start iff its values are finite and its violation is strictly below the requesting
   iterate's (`SeedStart`). The start point never enters the resume test.
4. **The two arms** (`:8346-8364`), read at the phase's returned point `x_r` with `h_r =
   constraint_violation_l1(ev_r)` (`:8301`): the FEASIBILITY arm `kkt_r.feasibility ≤ feas_tol`
   (inf-norm over rows and box, `:8347`), and the REDUCTION arm (`:8358-8364`)
   `restoration_resume_reduction > 0 ∧ ¬feasible ∧ box_r ≤ feas_tol ∧ h_r ≤ κ_r · excursion_h_in ∧`
   (the sub-solve certified nothing). Both are refused for a stopped phase (`:8368`). The funnel
   width appears in NEITHER test.
5. **The re-base** (`:8396` → `src/sqp/globalization/funnel.cpp:129`): `τ⁺ = (1−κ)h_r + κτ`,
   unconditionally, `κ = 0.5` (`include/hven/detail/sqp/globalization/funnel.h:113`).
6. **The watchdog caller** (`:9478-9524`, a different path: leaving warm full-step mode, not a
   restoration): re-base with `min(h_best, τ)` — `FunnelParams.clampRebase`. Armed only at funnel
   start on a warm-state ingest (`:9424-9428`) and cleared on exit (`:9525`) or by a resume
   (`:8400`).

Units: `excursion_h_in` and `h_r` are both engine-unit ℓ₁ row violations (`:7259-7264`); the seed
guard compares CALLER-unit violations (`:7270-7272`). `SeedStart` therefore takes its own measure
`hc`; the two coincide when row scaling is off.

Exact real arithmetic throughout, as in the rest of the development.
-/

namespace GlobalizationProofs

namespace SqpResume

open Filter Topology

variable {X : Type}

/-! ## The relations -/

/-- **The phase's start point** (`sqp_solver.cpp:7270-7301`). `hc` is the caller-unit ℓ₁
violation the guard reads. The phase starts at the requesting iterate `xreq`, or at an offered
candidate `c` whose violation is strictly lower (`:7286`, `:7299`: `constraint_violation_l1(...) <
h_entry`). The finiteness screens (`:7281`, `:7287`, `:7308`) can only refuse a candidate, so
refusal is always allowed here. -/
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
  /-- `kkt_r.feasibility`: inf-norm over rows and box (`sqp_solver.cpp:8347`). -/
  feas : X → ℝ
  /-- `box_violation_l1(x_r, ...)` (`sqp_solver.cpp:8345`). -/
  box : X → ℝ
  /-- The sub-solve certified nothing: `kNumericalError`, `kStalled`, the phase's own work limit
  with a stall, or a `kOptimal` inside the no-claim margin (`sqp_solver.cpp:8362-8364`, with
  `optimal_claims` at `:8355-8357`). -/
  noClaim : X → Prop
  /-- The phase was not stopped in recovery (`sqp_solver.cpp:8368`). -/
  unstopped : X → Prop

/-- **`ResumeEligible`**: the reduction arm's conditions other than the violation comparison
(`sqp_solver.cpp:8358-8368`): not feasible by the convergence test's measure (`!feasible_resume`,
`:8359`), box held (`box_r ≤ feas_tol`, `:8360`), the sub-solve certified nothing (`:8362-8364`),
not stopped (`:8368`). -/
def ResumeEligible (O : ResumeObs X) (εf : ℝ) (y : X) : Prop :=
  ¬ O.feas y ≤ εf ∧ O.box y ≤ εf ∧ O.noClaim y ∧ O.unstopped y

/-- **hven SQP's restoration resume** (`sqp_solver.cpp:8346-8412`). `εf` is
`common.feasibility_tol`; `κr` is `advanced.restoration_resume_reduction` (default 0.1, validated
to `[0, 1)`, `include/hven/detail/sqp/sqp_options_fields.h:388-398`). The state before the step is
the REQUESTING iterate with the width in force; the returned point is `y`. -/
inductive HvenResume (P : FunnelParams) (O : ResumeObs X) (εf κr : ℝ) (D : LSData X) :
    St X ℝ → St X ℝ → Prop
  /-- The feasibility arm: `feasible_resume = kkt_r.feasibility <= feas_tol` (`:8347`), not
  stopped (`:8368`); re-base `funnel.cpp:129` via `:8396`. -/
  | feasibility (st : St X ℝ) (y : X) (hf : O.feas y ≤ εf) (hu : O.unstopped y) :
      HvenResume P O εf κr D st ⟨y, P.rebase st.s (D.meas y).θ⟩
  /-- The reduction arm: `restoration_resume_reduction > 0` (`:8359`), `ResumeEligible`
  (`:8359-8364`, `:8368`), and `h_r <= restoration_resume_reduction * excursion_h_in` (`:8361`)
  with `excursion_h_in` the REQUESTING iterate's violation (`:7268`); re-base as above. -/
  | reduction (st : St X ℝ) (y : X) (hκ : 0 < κr) (he : ResumeEligible O εf y)
      (hred : (D.meas y).θ ≤ κr * (curM D st).θ) :
      HvenResume P O εf κr D st ⟨y, P.rebase st.s (D.meas y).θ⟩

/-- The reduction arm's content that the width argument uses: some `y` with
`h(y) ≤ κr · h(requesting iterate)`, re-based by Eq. (13). A superset of the code's arm (the
eligibility conditions are dropped), so positive results about it hold for the code's arm. -/
def ReductionArm (P : FunnelParams) (κr : ℝ) (D : LSData X) (st st' : St X ℝ) : Prop :=
  ∃ y, (D.meas y).θ ≤ κr * (curM D st).θ ∧ st' = ⟨y, P.rebase st.s (D.meas y).θ⟩

/-- Every hven resume is a reduction-arm step or a feasibility-arm step. -/
theorem hvenResume_cases {P : FunnelParams} {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {st st' : St X ℝ} (h : HvenResume P O εf κr D st st') :
    ReductionArm P κr D st st' ∨ ∃ y, O.feas y ≤ εf ∧ st' = ⟨y, P.rebase st.s (D.meas y).θ⟩ := by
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
equivalently `τ⁺ − τ ≤ (1−κ)(κr·h_e − τ)`. -/
theorem gate_rebase_bound (τ he hr κr : ℝ) (hg : hr ≤ κr * he) :
    P.rebase τ hr ≤ (1 - P.κ) * (κr * he) + P.κ * τ ∧
      P.rebase τ hr - τ ≤ (1 - P.κ) * (κr * he - τ) := by
  have := mul_le_mul_of_nonneg_left hg (sub_pos.mpr P.hκ1).le
  unfold FunnelParams.rebase
  constructor <;> nlinarith

/-- **Contraction from inside the funnel.** If the requesting iterate is inside the funnel
(`h_e ≤ τ`) and `0 ≤ κr < 1`, every reduction resume keeps the resumed point inside the re-based
funnel and contracts the width: `h_r ≤ τ⁺ ≤ (κ + (1−κ)κr)·τ`. At hven's defaults (`κ = 0.5`,
`κr = 0.1`) the factor is `0.55`. -/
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
then at most `(1−κ)(κr·h_e − τ)` (`gate_rebase_bound`). -/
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
`κr·h_e ≤ τ`, and it contracts by `ρr` (`c = κr`) whenever `h_e ≤ τ`. -/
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

/-! ## The three candidate repairs under the actual gate -/

/-- Repair 1, the clamp, is INACTIVE under the gate from inside the funnel: `min(h_r, τ) = h_r`,
so it equals the unclamped re-base and inherits `gate_contract`. (In hven the clamp is on the
watchdog path only, `sqp_solver.cpp:9478-9524`, whose argument `h_best` is not gated: there it
never widens, `clamp_le`, restores membership only if `h_best ≤ τ`, `clamp_member_iff`, and gives
no contraction at `h_best = τ`, `clamp_no_contraction`.) -/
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
contraction by `max(κr, 1/10)`. -/
theorem flCut_gate (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) (hin : he ≤ τ)
    (hg : hr ≤ κr * he) :
    hr ≤ FunnelParams.flCut τ hr ∧ FunnelParams.flCut τ hr ≤ max κr (1 / 10) * τ := by
  have hτ : 0 ≤ τ := le_trans he0 hin
  refine ⟨FunnelParams.flCut_member τ hr, max_le ?_ ?_⟩
  · nlinarith [mul_le_mul_of_nonneg_left hin hκr0,
      mul_le_mul_of_nonneg_right (le_max_left κr (1 / 10)) hτ]
  · nlinarith [mul_le_mul_of_nonneg_right (le_max_right κr (1 / 10 : ℝ)) hτ]

/-- ... and at `κr ≤ 1/10` (hven's default `0.1`) the cut is exactly `τ/10`. -/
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
(`gate_widen_iff`). -/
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
Infinitely many resumes are not reachable in one shipped solve (`sqp_shipped_resume_outcome`); this
says the reduction arm would be safe without the cap. -/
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

/-- **hven SQP AS SHIPPED: the resume outcome.** Index the main loop by its accepted transitions
(rejected trials, which keep the point and the width, collapsed — the indexing KLV24 Theorem 1
uses). Suppose every transition is a reference step of the published funnel or an hven resume
(either arm), and the resume indices are capped: at most `Mcap` in every prefix (one solve:
`max_restoration_entries`, default 10, `include/hven/sqp/sqp_options.h:541-555`, enforced at
`sqp_solver.cpp:7122-7130` with the count at `:7178`). Then the resumes stop, and with `f` bounded
below `h → 0` — no membership hypothesis anywhere (`resume_finite_theorem1`). The shipped
alternative is a finite run: a later request refused by the cap ends the solve
(`sqp_solver.cpp:7134-7157`), and no asymptotic claim is needed. Outside this model: warm
full-step mode and its watchdog exit (model–code list). -/
theorem sqp_shipped_resume_outcome (hη : 0 < η) {O : ResumeObs X} {εf κr : ℝ} {R : ℕ → Prop}
    [DecidablePred R] (Mcap : ℕ) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ HvenResume P O εf κr D (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := eventually_of_count_le Mcap hcap
  exact resume_finite_theorem1 P η D hη (K := K)
    (fun k hk => (hstep k).resolve_right (fun h => hK k hk h.1)) hbdd

end Runs

end SqpResume

end GlobalizationProofs
