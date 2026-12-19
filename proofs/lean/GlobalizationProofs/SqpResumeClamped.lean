import GlobalizationProofs.SqpResume

/-!
# SR-1: the CLAMPED resume re-base (the conform candidate), and what the shipped form lacks

Menu entry SR-1 (`proofs/lean/notes/globalization-menu.md` §3), code pinned at f651ed1f8. The menu's recommendation is CONFORM (clamp) + PROVE the clamped form: hven's
watchdog exit already clamps its re-base argument —
`resume_from_restoration(std::min(violation_l1, width))`, `src/sqp/sqp_solver.cpp:9706-9708` —
while the restoration resume re-bases UNCLAMPED (`src/sqp/globalization/funnel.cpp:129`, called
from `sqp_solver.cpp:8479`). [ANCHOR-DRIFT 2026-12-14: this citation read `:8384` region, the
a1bcf9a30 number of the call, left stale in this f651ed1f8-pinned header; at f651ed1f8 `:8384` is
`const double h_r = constraint_violation_l1(ev_r);`, the measurement of the restored point, 95
lines above the call. The call `st.strategy->resume_from_restoration(h_r);` is unchanged at
`:8479`, so the statement still describes the code.] [RE-PIN 2026-12-18, `af040ad00`: the
restoration resume is no longer bare Eq. (13): `resume_from_restoration(h_r)` (`:8756`) is followed
by `admit_restored_point(h_r)` (`:8761-8763`, `funnel.cpp:139-154`), the floored re-base
`floorRebase`. This module's statements about the unclamped form are facts of the 0.2.1 resume;
the candidate below is not what shipped.] `ClampedResume` below is hven's resume relation
(`SqpResume.HvenResume`, clause-by-clause faithful: feasibility arm `kkt_r.feasibility ≤ εf` at
`sqp_solver.cpp:8435`; reduction arm gated on the REQUESTING iterate's violation
`excursion_h_in` (`:7364`), comparison `h_r ≤ κ_r·excursion_h_in` (`:8444`), box conjunct
(`:8443`), no-claim conjunct (`:8445-8447`)) with ONE change: the re-base argument is clamped,
`τ⁺ = (1−κ)·min(h_r, τ) + κτ` (`FunnelParams.clampRebase`).

**The corrected statement set (i)–(iii)** the menu carries (the 2026-12-12 review's two
blockers were already resolved in this tree's `SqpResume`; the algebra is PROVED there):
(i) membership at the requesting iterate (`h_e ≤ τ`) forces `τ⁺ ≤ [κ + κ_r(1−κ)]τ` — `= 0.55τ`
at the defaults `κ = 0.5` (`funnel.h:113`), `κ_r = 0.1` (`restoration_resume_reduction`) — and
the clamp candidate is INACTIVE: `SqpResume.gate_contract`, `SqpResume.clamp_gate` (both
PROVED in `SqpResume`). (ii) the only widening route for the reduction arm runs through a
requesting iterate with `h_e > τ/κ_r` (`= 10τ` at default): pointwise
`SqpResume.gate_widen_iff` (PROVED); the RUN-level half is NEW here
(`reduction_run_never_widens`): along any run of reference steps and gated reduction resumes
from inside the funnel, membership is invariant and no transition widens — so a widening resume
is reachable ONLY through a transition outside that set (code: warm full-step accepts,
`funnel.cpp:58-60` — SF-3's armed mode — the watchdog restore, or unjudged zero-step commits;
README model–code item 16; this list is incomplete, corrected 2026-12-18 in K3 below). (iii) resumes are capped per solve (`max_restoration_entries = 10`,
`include/hven/sqp/sqp_options.h:544`; entry rule `restoration.h:129-132`, applied
`sqp_solver.cpp:7214-7222`): the capped run-level outcomes are
`SqpResume.sqp_capped_resume_outcome_of_reference_steps` /
`..._of_eventual_reference_steps` (PROVED there; conditional, kind B), and the abstract
infinite-resume counterexamples say nothing about a shipped solve.

**What the clamped form adds (NEW, this file) — a WIDTH-MONOTONICITY repair ONLY.** The 0.2.1
unclamped re-base (`rebase`, pin `907091f84`; the shipped re-base at `af040ad00` is floored,
`floorRebase`, and is not this candidate) loses KLV's run-wide width monotonicity: `rebase_widens` (PROVED,
`FunnelRate`) exhibits `τ⁺ > τ` whenever `h_r > τ`, with the resumed point outside the re-based
funnel. The clamped form restores that monotonicity BY CONSTRUCTION, with no hypothesis on
`h_r`. **It does NOT restore funnel membership at the resume**: `clamp_member_iff`
(`FunnelRate`) is exactly `h_r ≤ τ⁺ ↔ h_r ≤ τ` — at `h_r = 2τ` the clamped update keeps
`τ⁺ = τ` and the resumed point stays outside. A KLV-CONFORMING restoration exit needs `h_r ≤ τ`
or the KLV gate `h_r ≤ β·min(τ, h_entry)` (`klvExit`). (The 0.2.1 SQP update was unclamped at
`funnel.cpp:117-132`; the watchdog's clamp is the caller's, `sqp_solver.cpp:9706-9708`. At
`af040ad00` the restoration resume is floored instead, `floorRebase`, which does restore
membership, `floorRebase_member`, at the cost of a larger widening, `floorRebase_widens`.)
* `clampRebase_cap`: for `h_r ≥ τ` the clamp is exactly "keep the old width" (`τ⁺ = τ`), and
  the clamped and unclamped forms agree iff `h_r ≤ τ` — so the clamp changes nothing on every
  contractive resume (with `clamp_gate`: nothing on any gated resume from inside) and only
  removes the widening.
* `clampedResume_never_widens`: every clamped resume (either arm) has `τ⁺ ≤ τ`.
* `refStep_klv_width_le`: a reference step of the published funnel never widens, with NO
  membership hypothesis (the accepted trial's membership, part of the h-type test, suffices).
* `clamped_run_width_mono`: along ANY run of reference steps and clamped resumes, the width is
  non-increasing over the whole run — the invariant KLV26 states for its τ ("monotone over the
  entire run") and the shipped re-base does not have.
* `clamped_capped_theorem1`: with the per-solve cap and `f` bounded below, `h → 0` — both arms,
  no membership hypothesis. It holds because resumes are assumed FINITE and the first later
  reference step repairs membership (`resume_finite_theorem1` absorbs the prefix); it does NOT
  establish that every resumed state satisfies the KLV invariant, and for the asymptotic
  `h → 0` it does not distinguish the clamp from any other finite-prefix disturbance.
* `reduction_run_never_widens`: statement (ii)'s run half, for the 0.2.1 (unclamped, Eq. (13))
  reduction arm; `reduction_run_never_widens_floor` (added 2026-12-18): the same for the shipped
  floored arm at `af040ad00` (`ReductionArmF`).

**Code hypotheses** (beyond `SqpResume`'s, which carry over):
K1. The conform candidate changes exactly one call site: `funnel.cpp:129`'s argument becomes
    `min(h_restored, width_)` (the watchdog caller's own form, `sqp_solver.cpp:9706-9708`).
    Nothing else in the resume path moves.
K2. For `clamped_capped_theorem1`: every accepted transition of the modelled run is a reference
    step or a (clamped) resume, resumes counted against `max_restoration_entries = 10`; warm
    full-step accepts, the watchdog restore and unjudged zero-step commits are outside this run
    relation (model–code item 16) — as for the shipped-form conditional theorems.
K3. For `reduction_run_never_widens` read against the driver: a widening resume needs a
    transition outside {reference steps, reduction-arm resumes}, this lemma's run relation; in
    the driver these are exactly the classes {seed, wdRestore, boxProject, fullStep, zeroStep},
    undone commits, AND feasibility-arm resumes that fail the reduction inequality. The
    reachability identification of a widening resume is this lemma plus that enumeration
    (`SqpDriverSr2`'s class table and `sr2_major`; item 16).
    CONTENT CORRECTION, 2026-12-18 (reviewed in P4; `sqp-driver-p3p5-statements.md` §2.6): this
    item read "requires the requesting iterate to have left the funnel through one of the
    transitions in K2" (warm full-step accepts, the watchdog restore, unjudged zero-step
    commits), with the identification "h_e > 10τ only via SF-3's armed mode". That list omitted
    the feasibility-arm resume: its gate reads the inf-norm feasibility, its re-base the l1 `h_r`,
    so `h_r > τ` is possible, and such a resume widens and leaves the resumed point outside
    (`resumeStep_widens`, `SqpDriverSr2`). Text only; no statement changed. [RE-PIN 2026-12-18,
    `af040ad00`: such a resume still widens, by `h_r − τ`, but the floor puts the resumed point
    ON the re-based boundary (`resumeStep_widens`, restated; `floorRebase_widens`).]

SR-2 status under these results: CONDITIONALLY closed — `clamped_capped_theorem1` and the
existing capped theorems cover both arms UNDER K2 (every accepted transition a reference step
or a capped resume); the driver-level transition enumeration (warm/full-step and zero-step
commits included) is still needed, and the clamp does not restore membership at the resume
itself.
-/

namespace GlobalizationProofs

namespace SqpResume

open Filter Topology

variable {X : Type}

/-- **The conform candidate**: hven's 0.2.1 resume (`HvenResume`'s arms with the bare Eq. (13)
re-base; the shipped resume at `af040ad00` is floored, `floorRebase`) with the re-base argument
clamped at the current width — the watchdog caller's own form
(`sqp_solver.cpp:9706-9708`) applied at `funnel.cpp:129`'s site. -/
inductive ClampedResume (P : FunnelParams) (O : ResumeObs X) (εf κr : ℝ) (D : LSData X) :
    St X ℝ → St X ℝ → Prop
  /-- The feasibility arm (`sqp_solver.cpp:8435`, `:8456` region), clamped re-base. -/
  | feasibility (st : St X ℝ) (y : X) (hf : O.feas y ≤ εf) (hu : O.unstopped y) :
      ClampedResume P O εf κr D st ⟨y, P.clampRebase st.s (D.meas y).θ⟩
  /-- The reduction arm (`sqp_solver.cpp:8440-8447`, gate at `:8444` against the requesting
  iterate's `excursion_h_in`, `:7364`), clamped re-base. -/
  | reduction (st : St X ℝ) (y : X) (hκ : 0 < κr) (he : ResumeEligible O εf y)
      (hred : (D.meas y).θ ≤ κr * (curM D st).θ) :
      ClampedResume P O εf κr D st ⟨y, P.clampRebase st.s (D.meas y).θ⟩

variable (P : FunnelParams)

/-- The clamp is exactly "cap the re-base at the old width": for `h_r ≥ τ` it keeps `τ⁺ = τ`
(where the 0.2.1 unclamped form widens, `rebase_widens`), and the two forms agree iff `h_r ≤ τ` —
the clamp alters no contractive resume, it only removes the widening. -/
theorem clampRebase_cap (τ hr : ℝ) :
    (τ ≤ hr → P.clampRebase τ hr = τ) ∧ (P.clampRebase τ hr = P.rebase τ hr ↔ hr ≤ τ) := by
  constructor
  · intro h
    unfold FunnelParams.clampRebase
    rw [min_eq_right h]; ring
  · constructor
    · intro heq
      by_contra hne
      have hlt : τ < hr := lt_of_not_ge hne
      have hcl : P.clampRebase τ hr = τ := by
        unfold FunnelParams.clampRebase; rw [min_eq_right hlt.le]; ring
      rw [hcl] at heq
      have hw := P.rebase_widens τ hr hlt
      linarith [hw.2.1]
    · intro hle
      unfold FunnelParams.clampRebase FunnelParams.rebase; rw [min_eq_left hle]

/-- Every clamped resume — either arm, any returned violation — keeps `τ⁺ ≤ τ`. -/
theorem clampedResume_never_widens {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {st st' : St X ℝ} (h : ClampedResume P O εf κr D st st') : st'.s ≤ st.s := by
  cases h with
  | feasibility y _ _ => exact P.clamp_le st.s (D.meas y).θ
  | reduction y _ _ _ => exact P.clamp_le st.s (D.meas y).θ

/-- A reference step of the published funnel (update (13)) never widens the width, with NO
membership hypothesis on the current point: an accepted h-type trial satisfies Eq. (12)
(`h ≤ βτ`, part of the h-type test and of the restoration postcondition), which (13) turns into
`τ⁺ ≤ τ` (`klv_update_le_any`). -/
theorem refStep_klv_width_le {η : ℝ} {D : LSData X} {st st' : St X ℝ}
    (h : RefStep (P.strategy P.klvUpdate) η D st st') : st'.s ≤ st.s := by
  cases h with
  | f α _ _ => exact le_rfl
  | h α _ hh => exact P.klv_update_le_any st.s (curM D st) _ hh.2.2
  | restore y _ _ hp => exact P.klv_update_le_any st.s (curM D st) _ hp

/-- **KLV's run-wide width monotonicity, restored by the clamp.** Along ANY run whose steps are
reference steps of the published funnel or clamped resumes (either arm, no gate or membership
hypothesis anywhere), the width is non-increasing over the entire run — the published invariant
(KLV26: τ monotone over the entire run) that the 0.2.1 unclamped re-base loses
(`rebase_widens`), and the shipped floored re-base loses too (`floorRebase_widens`). -/
theorem clamped_run_width_mono {η : ℝ} {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ClampedResume P O εf κr D (seq k) (seq (k + 1))) :
    ∀ k, ∀ j ≤ k, (seq k).s ≤ (seq j).s := by
  intro k
  induction k with
  | zero => intro j hj; have hj0 := Nat.le_zero.mp hj; subst hj0; exact le_rfl
  | succ n ih =>
    have hstepn : (seq (n + 1)).s ≤ (seq n).s := by
      rcases hstep n with hR | hC
      · exact refStep_klv_width_le P hR
      · exact clampedResume_never_widens P hC
    intro j hj
    rcases Nat.lt_or_ge j (n + 1) with hlt | hge
    · exact le_trans hstepn (ih j (Nat.lt_succ_iff.mp hlt))
    · rw [le_antisymm hj hge]

/-- **The clamped form's capped run outcome**: reference steps and clamped resumes (either arm),
resumes capped (at most `Mcap` in every prefix; one solve: `max_restoration_entries = 10`),
`f` bounded below — then `h → 0`, with no membership hypothesis (the finite resume prefix is
absorbed by `resume_finite_theorem1`). Same conditional reading as the shipped form's capped
theorems (code hypothesis K2 = model–code item 16). -/
theorem clamped_capped_theorem1 (η : ℝ) (D : LSData X) (hη : 0 < η) {O : ResumeObs X}
    {εf κr : ℝ} {R : ℕ → Prop} [DecidablePred R] (Mcap : ℕ) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ ClampedResume P O εf κr D (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0) := by
  obtain ⟨K, hK⟩ := eventually_of_count_le Mcap hcap
  exact resume_finite_theorem1 P η D hη (K := K)
    (fun k hk => (hstep k).resolve_right (fun h => hK k hk h.1)) hbdd

/-- **Statement (ii), run half, for the 0.2.1 (unclamped, Eq. (13)) reduction arm.** A fact about
the bare Eq. (13) re-base (relabelled 2026-12-18); the shipped floored form is
`reduction_run_never_widens_floor`. Along any run of
reference steps and gated reduction resumes (`h_r ≤ κr·h_e`, `0 ≤ κr < 1`) started inside the
funnel: every iterate keeps membership AND no transition ever widens the width. Hence a widening
resume (`gate_widen_iff`: possible only at `h_e > τ/κr`, `= 10τ` at the default `κr = 0.1`) is
reachable only through a transition OUTSIDE this set — in the driver, the classes {seed,
wdRestore, boxProject, fullStep, zeroStep}, an undone commit, or a feasibility-arm resume that
fails the reduction inequality (code hypothesis K3). Content correction, 2026-12-18: this list
read "a warm full-step accept (SF-3's armed mode), the watchdog restore, or an unjudged zero-step
commit" and omitted the feasibility-arm resume, which widens when `h_r > τ` (`resumeStep_widens`,
`SqpDriverSr2`). -/
theorem reduction_run_never_widens (η : ℝ) (D : LSData X) {κr : ℝ} (hκr0 : 0 ≤ κr)
    (hκr1 : κr < 1) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArm P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) :
    ∀ k, (curM D (seq k)).θ ≤ (seq k).s ∧ (seq (k + 1)).s ≤ (seq k).s := by
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | ⟨y, hg, he⟩
      · exact (refStep_preserves P.klv_lawful ih hR).1
      · rw [he]
        exact (gate_contract P _ _ _ κr hκr0 hκr1 (curM D (seq n)).θ_nonneg ih hg).1
  intro k
  refine ⟨hmem k, ?_⟩
  rcases hstep k with hR | ⟨y, hg, he⟩
  · exact refStep_klv_width_le P hR
  · rw [he]
    have hc := (gate_contract P _ _ _ κr hκr0 hκr1 (curM D (seq k)).θ_nonneg (hmem k) hg).2
    have hτ : 0 ≤ (seq k).s := le_trans (curM D (seq k)).θ_nonneg (hmem k)
    have : ρr P κr * (seq k).s ≤ 1 * (seq k).s := by
      apply mul_le_mul_of_nonneg_right _ hτ
      exact le_of_lt (ρr_lt_one P hκr1)
    simpa using le_trans hc this

/-- **Statement (ii), run half, for the shipped FLOORED reduction arm** (`af040ad00`,
`ReductionArmF`). Along any run of reference steps and gated floored reduction resumes
(`h_r ≤ κr·h_e`, `0 ≤ κr < 1`) started inside the funnel, every iterate keeps membership and no
transition widens: the floor is inactive along such a run (`gate_floor_inactive`), so the proof is
`reduction_run_never_widens`' with `gate_contract_floor`. -/
theorem reduction_run_never_widens_floor (η : ℝ) (D : LSData X) {κr : ℝ} (hκr0 : 0 ≤ κr)
    (hκr1 : κr < 1) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArmF P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) :
    ∀ k, (curM D (seq k)).θ ≤ (seq k).s ∧ (seq (k + 1)).s ≤ (seq k).s := by
  have hmem : ∀ k, (curM D (seq k)).θ ≤ (seq k).s := by
    intro k
    induction k with
    | zero => exact h0
    | succ n ih =>
      rcases hstep n with hR | ⟨y, hg, he⟩
      · exact (refStep_preserves P.klv_lawful ih hR).1
      · rw [he]
        exact (gate_contract_floor P _ _ _ κr hκr0 hκr1 (curM D (seq n)).θ_nonneg ih hg).1
  intro k
  refine ⟨hmem k, ?_⟩
  rcases hstep k with hR | ⟨y, hg, he⟩
  · exact refStep_klv_width_le P hR
  · rw [he]
    have hc := (gate_contract_floor P _ _ _ κr hκr0 hκr1 (curM D (seq k)).θ_nonneg (hmem k) hg).2
    have hτ : 0 ≤ (seq k).s := le_trans (curM D (seq k)).θ_nonneg (hmem k)
    have : ρr P κr * (seq k).s ≤ 1 * (seq k).s := by
      apply mul_le_mul_of_nonneg_right _ hτ
      exact le_of_lt (ρr_lt_one P hκr1)
    simpa using le_trans hc this

end SqpResume

end GlobalizationProofs
