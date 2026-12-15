import GlobalizationProofs.SqpRestorationGuards
import GlobalizationProofs.SqpTrustRegion

/-!
# SE-1, SE-2, SE-3: the elastic tier — trigger conservativity, signed slack, prices

Code pinned at `m8-api-round` @ f651ed1f8.

## SE-1 — elastic funnel-restoration trigger (sqp-rep #28)

`elastic_step_requests_restoration` (`funnel.h:487-495`): fires iff lever ∧ may_restore ∧
`entry_admissible` ∧ elastic_applied ∧ weight_exhausted ∧ refused_for_decrease ∧
`h_old > feasibility_tol` ∧ `h_lin` present ∧ `h_lin > β·width` (STRICT: at equality it does
not fire). Call `sqp_solver.cpp:11499-11506`. No published analogue (KLV26 goes to restoration
directly at the infeasible QP).
* `trigger_implies_admissible` and `trigger_strict_at_boundary`: the trigger carries the entry
  rule inside it, and is strict at `h_lin = β·width`.
* `infeasible_persists_under_shrink`: the radius-feasible set only shrinks with the radius, so
  a QP infeasible at Δ stays infeasible along the whole shrink ladder — the floor route from a
  trigger-firing state can never again commit a (feasible-)QP step.
* `elastic_trigger_floor_equivalent`: a CONDITIONAL REFINEMENT lemma, not an equivalence of
  shipped routes — from a trigger-firing state, the floor route (shrink ×0.5) reaches, after
  finitely many shrinks, a restoration request admissible with the SAME counters the trigger's
  admissibility was evaluated at, GIVEN TWO unproved routing hypotheses: N1 (no intervening
  commit or resume changes the counters along the way) and N2 = `hforce` (below the floor the
  driver ISSUES a restoration request at all — the shipped failed-QP branch can instead FINISH
  DIRECTLY at the floor, `trust_region_floor_exit`, `sqp_solver.cpp:11327-11340`, before the
  restoration offer at `:11346`; ST-2's corrected reading). Neither is proved here (the
  failed-QP offer route is `sqp_solver.cpp:11223-11258`; the retry-trial half of N1 is only
  empirically pinned; the QP-step route is closed by the persistence lemma). The "accelerator,
  not a new exit" reading holds under N1 + N2; without a concrete driver model proving both,
  the equivalence-of-routes claim is withdrawn.

## SE-2 — signed-slack elastic (sqp-rep #25 / F7; strat Q4)

`build_elastic_subproblem` (`elastic.h:146-215`): violated rows only; EQUALITY row gets ONE
signed slack `aᵀp + σ·s = b, s ≥ 0` with `σ = sign(b − aᵀp_ref)`; the penalty entry is scaled
so the objective term is `ρ·‖violation‖₁` in original row units (`set_elastic_penalty`,
`:216-234`); the TR is folded into the ORIGINAL box only, never capping slacks. One row is
modelled (`row : X → ℝ` the row value `aᵀp`, `b` the target); the row sum is a sum of
independent single-row facts.
* (a) `no_loss`: an original-feasible step stays feasible with `s = 0` — the relaxed row is a
  superset of the original;
* (b) `witness_feasible`: `(p_ref, |residual|)` satisfies the relaxed row — PER RELAXED ROW, at
  any radius (the slack is not radius-capped; `p_ref` in the folded box is construction,
  hypothesis E2). The COMPLETE elastic QP is thereby feasible only TO THE CONFIGURED ROW
  TOLERANCE: the builder relaxes only rows violated beyond `tol` at `p_ref`
  (`elastic.h:146-170`), so a row with residual within `tol` gets no slack and is not exactly
  satisfied by the witness — tolerance-feasible for the code, not exact-feasible in the Lean
  sense. A full exact-feasibility theorem would cover all rows, inequalities, the original box
  and the solver's feasibility convention;
* (c) `relaxed_iff_no_overshoot` + `slack_determined`: the relaxed row's projection is EXACTLY
  `{p : σ(b − row p) ≥ 0}` with the slack forced to `σ(b − row p)` — what the signed slack
  gives up relative to the textbook pair is precisely paid overshoot, nothing else;
* (d) `penalty_in_violation_units`: at any relaxed-feasible `(p, s)`, `ρ·s = ρ·|b − row p|` —
  the slack objective equals `ρ·‖violation‖₁` in original row units;
* (e) `exact_penalty_zero_slack`: if `ρ > |λ|` for a multiplier `λ` satisfying the standard
  Lagrangian lower bound (hypothesis E1: `λ` is an optimal multiplier of the original QP —
  convex duality, recorded as a hypothesis, not re-proved) AND an original-feasible comparison
  point exists (also a hypothesis), every elastic optimum has `s = 0`. Neither fact is
  established here for every shipped nonconvex QP.

## SE-3 — open-relaxation prices and the exhaustion predicate (sqp-rep F8; strat Q5)

`elastic.h:256-271` (multipliers carried only when closed), `:85-100`
(`elastic_weight_gain_exhausted`, `kElasticWeightGainRel = 1e-3`).
* `open_slack_price` (F8): stationarity in an OPEN slack (`s > 0`, so its bound multiplier is
  zero) forces `|λ| = ρ·c` — in original row units `|λ| = ρ`: the price is the penalty
  parameter's, not the problem's. **Derived for OPEN rows only.** The code zeros the WHOLE
  multiplier vector whenever the relaxation stays open, relying on empirically observed
  contamination of other, possibly closed, rows (`elastic.h:256-269`); that broader action
  remains an empirical safeguard, NOT derived-correct here — a coupled KKT theorem would be
  needed. (KLV Alg. 5's `λ ← 0` is the published analogue for the rows this theorem covers.)
* Q5: `exhaustion_gain_symmetric` (the test reads `|gain|`: a gain and a worsening of equal
  size are the same verdict — the rounding-robustness the header argues),
  `exhaustion_eps_mono` (monotone in the tolerance), `real_worsening_not_exhausted` and
  `real_gain_not_exhausted` (a real change of either sign is never exhaustion).

## Code hypotheses

N1 (SE-1). Along the floor route from the trigger state, no retry trial is committed (the
    failed-QP gate refuses them) and no resume happens — the counters the entry rule reads are
    unchanged. The QP-step route is closed by `infeasible_persists_under_shrink`.
N2 (SE-1, the theorem's `hforce`). UNPROVED ROUTING: below the floor the driver issues a
    restoration request. The shipped failed-QP branch can instead FINISH DIRECTLY at the floor
    (`trust_region_floor_exit`, `sqp_solver.cpp:11327-11340`, before the restoration offer at
    `:11346`) — ST-2's corrected reading: the floor forces a finite terminal action, not
    necessarily a restoration request. `hforce` is carried as an explicit hypothesis of
    `elastic_trigger_floor_equivalent`, never discharged.
E1 (SE-2e). `λ` satisfies the Lagrangian lower bound `q(p̂) − λ·σ·s ≤ q(p)` over the relaxed
    feasible set, with `p̂` original-feasible — the standard convex-duality fact for an optimal
    multiplier of the original QP; not re-proved here.
E2 (SE-2b). `p_ref = clamp(0, l, u)` lies in the TR-folded box (the window is computed ABOUT
    `p_ref`, `elastic.h:184-190`), and the slack block is never radius-capped.
E3 (SE-3). The stationarity equation `ρ·c − λ·σ − μ = 0` is the elastic QP's KKT row for the
    slack column (penalty entry `ρ·c`, constraint coefficient `σ`, bound multiplier `μ ≥ 0`,
    `μ = 0` when `s > 0`).
E4. Exact arithmetic throughout.
-/

namespace GlobalizationProofs

namespace SqpElastic

/-! ## SE-2: the signed slack, one row -/

section SignedSlack

variable {X : Type}

/-- The relaxed equality row: `row p + σ·s = b`, `s ≥ 0` (`elastic.h:157-159`). -/
def Relaxed (row : X → ℝ) (b σ : ℝ) (p : X) (s : ℝ) : Prop :=
  row p + σ * s = b ∧ 0 ≤ s

/-- **(a) No loss**: an original-feasible step stays feasible with `s = 0`. -/
theorem no_loss (row : X → ℝ) (b σ : ℝ) (p : X) (h : row p = b) : Relaxed row b σ p 0 := by
  constructor
  · rw [mul_zero, add_zero, h]
  · exact le_rfl

/-- **(b) Witness feasibility, PER RELAXED ROW**: with `σ = sign(b − row p_ref)` (the code's
sign convention, written `if 0 ≤ r then 1 else −1`), the point `(p_ref, |b − row p_ref|)`
satisfies the relaxed row at any radius (E2). The COMPLETE elastic QP is feasible only to the
configured row tolerance: rows violated within `tol` get no slack (`elastic.h:146-170`) and are
not exactly satisfied by the witness. -/
theorem witness_feasible (row : X → ℝ) (b : ℝ) (pRef : X) :
    Relaxed row b (if 0 ≤ b - row pRef then 1 else -1) pRef |b - row pRef| := by
  constructor
  · by_cases hr : 0 ≤ b - row pRef
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hr), abs_of_nonneg hr]
      ring
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hr),
        abs_of_neg (not_le.mp hr)]
      ring
  · exact abs_nonneg _

/-- **(c) The slack is determined and the exclusion is exactly overshoot**: for `σ ∈ {±1}`, the
relaxed row holds at `(p, s)` iff `s = σ·(b − row p)` and that value is nonnegative. So the
relaxed row's projection onto the original variables is exactly
`{p : σ·(b − row p) ≥ 0}` — violation is bought only on the side the row was already violated
on; what the signed slack excludes, relative to the textbook pair, is precisely overshoot past
the target. -/
theorem relaxed_iff_no_overshoot (row : X → ℝ) (b σ : ℝ) (hσ : σ = 1 ∨ σ = -1) (p : X)
    (s : ℝ) : Relaxed row b σ p s ↔ s = σ * (b - row p) ∧ 0 ≤ σ * (b - row p) := by
  have hσ2 : σ * σ = 1 := by rcases hσ with h | h <;> rw [h] <;> norm_num
  constructor
  · rintro ⟨heq, hs⟩
    have hval : s = σ * (b - row p) := by
      have hs' : σ * s = b - row p := by linarith
      calc s = σ * σ * s := by rw [hσ2]; ring
        _ = σ * (σ * s) := by ring
        _ = σ * (b - row p) := by rw [hs']
    exact ⟨hval, hval ▸ hs⟩
  · rintro ⟨hval, hpos⟩
    constructor
    · rw [hval, ← mul_assoc, hσ2]; ring
    · rw [hval]; exact hpos

/-- **(d) The penalty is the violation, in original row units**: at any relaxed-feasible
`(p, s)` the slack objective term is `ρ·s = ρ·|b − row p|` — exactly `ρ·‖violation‖₁` for this
row (`set_elastic_penalty`'s scale accounting, `elastic.h:216-234`). -/
theorem penalty_in_violation_units (row : X → ℝ) (b σ : ℝ) (hσ : σ = 1 ∨ σ = -1) (p : X)
    (s ρ : ℝ) (h : Relaxed row b σ p s) : ρ * s = ρ * |b - row p| := by
  obtain ⟨hval, hpos⟩ := (relaxed_iff_no_overshoot row b σ hσ p s).mp h
  have habs : |b - row p| = σ * (b - row p) := by
    rcases hσ with hs1 | hs1
    · rw [hs1, one_mul] at hpos ⊢
      exact abs_of_nonneg hpos
    · rw [hs1] at hpos ⊢
      rw [show -1 * (b - row p) = -(b - row p) by ring] at hpos ⊢
      exact abs_of_nonpos (by linarith)
  rw [hval, habs]

/-- **(e) The exact-penalty threshold**: if `ρ > |λ|` for a multiplier satisfying the
Lagrangian lower bound E1, then every optimum of the elastic objective `q + ρ·s` over the
relaxed set has `s = 0` — above the threshold the elastic tier solves the ORIGINAL problem. -/
theorem exact_penalty_zero_slack {X : Type} (q : X → ℝ) (Feas : X → ℝ → Prop)
    (ρ lam σ : ℝ) (hσ : σ = 1 ∨ σ = -1) (hρ : |lam| < ρ)
    (pHat : X) (hFeasHat : Feas pHat 0)
    (pStar : X) (sStar : ℝ) (hFeasStar : Feas pStar sStar) (hsnn : 0 ≤ sStar)
    (hlower : ∀ p s, Feas p s → q pHat - lam * (σ * s) ≤ q p)      -- E1
    (hopt : ∀ p s, Feas p s → q pStar + ρ * sStar ≤ q p + ρ * s) :
    sStar = 0 := by
  have h1 : q pStar + ρ * sStar ≤ q pHat + ρ * 0 := hopt pHat 0 hFeasHat
  have h2 : q pHat - lam * (σ * sStar) ≤ q pStar := hlower pStar sStar hFeasStar
  -- λ·σ ≤ |λ| < ρ, so (ρ − λσ)·s* ≤ 0 forces s* = 0
  have hls : lam * σ ≤ |lam| := by
    rcases hσ with h | h <;> rw [h]
    · simpa using le_abs_self lam
    · simpa using neg_le_abs lam
  by_contra hne
  have hspos : 0 < sStar := lt_of_le_of_ne hsnn (Ne.symm hne)
  nlinarith [mul_le_mul_of_nonneg_right hls hsnn, mul_lt_mul_of_pos_right hρ hspos]

end SignedSlack

/-! ## SE-3: open-slack price and the exhaustion predicate -/

/-- **F8: an open slack's price is the penalty parameter's — OPEN rows only.** With the slack
strictly positive its bound multiplier vanishes (E3), and the stationarity row
`ρ·c − λ·σ − μ = 0` forces `|λ| = ρ·c` — in original row units, `|λ| = ρ`. THIS row's carried
multiplier says nothing about the problem, so zeroing IT on hand-back (KLV Alg. 5's `λ ← 0`) is
derived-correct. The code's broader action — zeroing the WHOLE vector while the relaxation
stays open (`elastic.h:256-269`) — rests on empirically observed contamination of other,
possibly closed, rows and is NOT derived here. -/
theorem open_slack_price (ρ c lam σ μ : ℝ) (hσ : σ = 1 ∨ σ = -1) (hc : 0 ≤ ρ * c)
    (hstat : ρ * c - lam * σ - μ = 0) (hopen : μ = 0) : |lam| = ρ * c := by
  subst hopen
  rcases hσ with h | h <;> subst h
  · rw [show lam = ρ * c by linarith]
    exact abs_of_nonneg hc
  · rw [show lam = -(ρ * c) by linarith, abs_neg]
    exact abs_of_nonneg hc

/-- `elastic_weight_gain_exhausted`'s test (`elastic.h:93-100`): `|prev − cur| ≤ ε·max(1, cur)`
(ε = `kElasticWeightGainRel` = 1e-3). -/
def Exhausted (ε prev cur : ℝ) : Prop := |prev - cur| ≤ ε * max 1 cur

/-- **Q5: the test is symmetric in the gain's sign** — a gain and a worsening of the same size
get the same verdict (the rounding-robustness the header argues from HS99EXP). -/
theorem exhaustion_gain_symmetric (ε cur g : ℝ) :
    Exhausted ε (cur + g) cur ↔ Exhausted ε (cur - g) cur := by
  unfold Exhausted
  rw [show cur + g - cur = g by ring, show cur - g - cur = -g by ring, abs_neg]

/-- **Q5: monotone in the tolerance**: a verdict at ε stands at any ε' ≥ ε. -/
theorem exhaustion_eps_mono {ε ε' prev cur : ℝ} (hε : ε ≤ ε') (h : Exhausted ε prev cur) :
    Exhausted ε' prev cur := by
  unfold Exhausted at *
  have hmax : (0 : ℝ) ≤ max 1 cur := le_trans zero_le_one (le_max_left _ _)
  exact le_trans h (mul_le_mul_of_nonneg_right hε hmax)

/-- A REAL worsening — beyond the tolerance — is never exhaustion. -/
theorem real_worsening_not_exhausted {ε prev cur : ℝ}
    (h : ε * max 1 cur < cur - prev) : ¬ Exhausted ε prev cur := by
  unfold Exhausted
  intro habs
  have := neg_abs_le (prev - cur)
  nlinarith

/-- A real gain — beyond the tolerance — is never exhaustion either. -/
theorem real_gain_not_exhausted {ε prev cur : ℝ}
    (h : ε * max 1 cur < prev - cur) : ¬ Exhausted ε prev cur := by
  unfold Exhausted
  intro habs
  have := le_abs_self (prev - cur)
  nlinarith

/-! ## SE-1: the trigger and its refusal-equivalence to the floor route -/

/-- `elastic_step_requests_restoration` (`funnel.h:487-495`), transcribed: the eight boolean
conjuncts plus the strict width test on the present `h_lin`. -/
def Trigger (lever mayRestore entryAdm applied exhausted refused : Prop)
    (hOld feasTol : ℝ) (hLin : Option ℝ) (β width : ℝ) : Prop :=
  lever ∧ mayRestore ∧ entryAdm ∧ applied ∧ exhausted ∧ refused ∧
    feasTol < hOld ∧ ∃ v, hLin = some v ∧ β * width < v

/-- The trigger carries the entry rule inside it: a fired trigger's request is admissible. -/
theorem trigger_implies_admissible {lever mayRestore entryAdm applied exhausted refused : Prop}
    {hOld feasTol : ℝ} {hLin : Option ℝ} {β width : ℝ}
    (h : Trigger lever mayRestore entryAdm applied exhausted refused hOld feasTol hLin β width) :
    entryAdm :=
  h.2.2.1

/-- STRICT at the boundary: at `h_lin = β·width` the trigger does not fire. -/
theorem trigger_strict_at_boundary {lever mayRestore entryAdm applied exhausted refused : Prop}
    {hOld feasTol : ℝ} {β width : ℝ} :
    ¬ Trigger lever mayRestore entryAdm applied exhausted refused hOld feasTol
        (some (β * width)) β width := by
  rintro ⟨-, -, -, -, -, -, -, v, hv, hlt⟩
  rw [Option.some_inj] at hv
  exact absurd hlt (by rw [hv]; exact lt_irrefl _)

/-- **The radius-feasible set only shrinks with the radius**: a QP infeasible at `Δ` is
infeasible at every `Δ' ≤ Δ` — along the whole shrink ladder the floor route can never again
commit a QP step. (`n` is the trust-region gauge, `C` the remaining constraints.) -/
theorem infeasible_persists_under_shrink {X : Type} (n : X → ℝ) (C : X → Prop) {Δ Δ' : ℝ}
    (hΔ : Δ' ≤ Δ) (hinf : ∀ d, ¬ (n d ≤ Δ ∧ C d)) : ∀ d, ¬ (n d ≤ Δ' ∧ C d) := by
  rintro d ⟨hn, hC⟩
  exact hinf d ⟨le_trans hn hΔ, hC⟩

/-- **SE-1: CONDITIONAL refinement toward the floor route** (not an equivalence of shipped
routes). From a trigger-firing state — the QP infeasible at the current radius — the floor
route reaches, after finitely many shrinks, a restoration request (`rejection_run_ends`, fed by
`hforce` = N2: that the driver ISSUES a request below the floor is itself an UNPROVED routing
hypothesis — the shipped failed-QP branch can finish directly at the floor,
`sqp_solver.cpp:11327-11340`, before the restoration offer at `:11346`); the QP stays
infeasible the whole way (`infeasible_persists_under_shrink`, radii `Δ₀·(1/2)^k ≤ Δ₀`); and
GIVEN the counters frozen along the way (N1: no intervening commit or resume — also a driver
behaviour NOT proved here; the failed-QP offer route is `sqp_solver.cpp:11223-11258`), the
floor request is admissible exactly as the trigger's was. Under N1 + N2 the trigger is an
accelerator, not a new exit; proving both from a concrete driver model is the open
obligation. -/
theorem elastic_trigger_floor_equivalent {X : Type} {Δ0 Δmin : ℝ} (h0 : 0 < Δ0)
    (hm : 0 < Δmin) (n : X → ℝ) (C : X → Prop)
    (hinf : ∀ d, ¬ (n d ≤ Δ0 ∧ C d))
    (request : ℕ → Prop)
    (hforce : ∀ k, Δ0 * (1 / 2) ^ k * (1 / 2) < Δmin → request k)
    (book : ℕ → SqpRestorationGuards.Book) (maxE : ℕ)
    (hfrozen : ∀ k, book k = book 0)                                   -- N1
    (hadm : SqpRestorationGuards.EntryAdmissible (book 0).entries maxE (book 0).accepted
      (book 0).acceptedAtResume) :
    ∃ k, request k ∧
      SqpRestorationGuards.EntryAdmissible (book k).entries maxE (book k).accepted
        (book k).acceptedAtResume ∧
      (∀ d, ¬ (n d ≤ Δ0 * (1 / 2) ^ k ∧ C d)) := by
  obtain ⟨k, hk⟩ := SqpTrustRegion.rejection_run_ends h0 hm request hforce
  refine ⟨k, hk, by rw [hfrozen k]; exact hadm, ?_⟩
  refine infeasible_persists_under_shrink n C ?_ hinf
  calc Δ0 * (1 / 2) ^ k ≤ Δ0 * 1 := by
        have : ((1 : ℝ) / 2) ^ k ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
        nlinarith
    _ = Δ0 := mul_one Δ0

end SqpElastic

end GlobalizationProofs
