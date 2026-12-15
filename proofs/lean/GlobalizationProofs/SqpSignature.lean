import GlobalizationProofs.Funnel

/-!
# SF-2: the restoration signature — hven's five-conjunct trigger (sqp-rep #15 / F4)

Menu entry SF-2, code pinned at `m8-api-round` @ f651ed1f8: the judge's rejection branch
(`src/sqp/globalization/funnel.cpp:63-77`). When a trial fails Eq. (8) (`h_new > τ`), the five
conjuncts decide between `kReject` and `kRestore`:
(a) Eq. (8) already failed (the branch's guard, `:63`);
(b) `h_old > kFunnelFeasEps` (`:67`; `kFunnelFeasEps = 1e-6`, `funnel.h:120`);
(c) `pred_df ≤ 0` (`:68`);
(d) `h_new ≥ h_old` (`:69`);
(e) `rejections_at_iterate ≥ kRestoreMinRejections = 4` (`:70`; `funnel.h:152`), coupled to the
    radius shrink `kTrShrinkFactor = 0.5` (`trust_region.h:28`).
Published reference: replaces KLV26's trigger set {QP infeasible (Alg. 5), α < α_min (Alg. 4)};
FL02 §3's "usually after rejecting a number of consecutive steps" [held]. The count/shrink
coupling (count ≥ 4 ≡ radius factor ≤ 2⁻⁴ under shrink 1/2) PINS A HEURISTIC 16× SHRINK; it
does NOT discharge KLV26 Lemma 5's "Δ sufficiently small" (p.340), whose threshold is problem-
and iterate-dependent, not one decimal order — the C++ commentary itself records the threshold
as unknown (`funnel.h:123-152`), and the rejection count can include routed QP failures no
strategy judged (`funnel.h:139-147`). An hven quantification (in-code derivation, never
A/B-measured; the lever's VALUE stays with the register).

The statements [sqp-rep F4], all fail-safety, all proved here on the transcribed verdict
function `judge`:
(a) `no_restore_without_rejections`: with `rejections_at_iterate = 0` (indeed `< 4`), the judge
    never returns `kRestore`;
(b) `restore_only_outside_funnel`: `kRestore` implies the trial failed Eq. (8) — no accepted
    step is ever converted into a restoration request (acceptance and `kRestore` are disjoint
    by construction);
(c) `restore_monotone_in_rejections`: the verdict is monotone in the rejection count — raising
    the count never turns `kRestore` off and never creates one from data that lacks conjuncts
    (b)–(d) (`restore_needs_signature`). On data CARRYING the full signature, crossing the
    threshold does change the verdict from reject to restore: the gate delays such requests;
    it never manufactures one from data lacking the signature;
(d) `shrink_four_iff`: the coupled-constant identity `(1/2)^r ≤ 1/10 ⟺ r ≥ 4`: four shrinks
    at factor 1/2 are exactly what reduces the radius by more than one decimal order — a
    heuristic pin, not KLV26 Lemma 5's threshold.

## Code hypotheses

S1. The transcription: `judge` below is `FunnelStrategy::judge` (`funnel.cpp:33-115`) on the
    non-armed path with all judged quantities finite (the non-finite guard `:47-52` and
    full-step mode `:58-60` return before this branch; menu SF-3 covers the armed mode).
S2. Constants: `kFunnelFeasEps = 1e-6 > 0`, `kRestoreMinRejections = 4`,
    `kTrShrinkFactor = 1/2`; the statements are parametric where possible and instantiated at
    these values.
S3. `rejections_at_iterate` counts consecutive rejections at the SAME iterate and is reset on
    every commit and resume (`sqp_solver.cpp:9709-9710` region and the commit sites) — the
    count the monotonicity statement quantifies over. The count can include ROUTED QP FAILURES
    no strategy judged (`funnel.h:139-147`), so "count ≥ 4" does not certify four judged
    strategy rejections, and the count-to-radius identity in (d) reads the shrink bookkeeping,
    not the judging history.
S4. Exact arithmetic.
-/

namespace GlobalizationProofs

namespace SqpSignature

/-- The judge's verdict set (`StepVerdict`, `funnel.h`). -/
inductive Verdict
  | acceptF
  | acceptH
  | reject
  | restore
deriving DecidableEq

/-- The judged trial's data as the strategy reads it (`StepContext`): current and trial
measures, the predicted decrease, and the consecutive-rejection count at the iterate. -/
structure Ctx where
  fOld : ℝ
  fNew : ℝ
  hOld : ℝ
  hNew : ℝ
  pred : ℝ
  rej : ℕ

/-- `FunnelStrategy::judge` (`funnel.cpp:62-115`), non-armed path, transcribed: Eq. (8) is
necessary for any acceptance (`:63`); on its failure the five-conjunct signature picks
`kRestore` or `kReject` (`:66-77`); otherwise switching Eq. (10) (`:86`) routes to the Armijo
test Eq. (11) (`:90`) or the h-type test Eq. (12) (`:98`). `ε` is `kFunnelFeasEps`, `minRej` is
`kRestoreMinRejections`, `τ` the width. The width update (13) is not needed by F4's statements;
`σ` is the Armijo constant (`kFunnelSigma = 1e-4`); F4's statements never read it. -/
noncomputable def judge (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ) (c : Ctx) : Verdict :=
  if c.hNew ≤ τ then
    (if P.δ * c.hOld ^ 2 ≤ c.pred then
      (if σ * c.pred ≤ c.fOld - c.fNew then .acceptF else .reject)
    else if c.hNew ≤ P.β * τ then .acceptH else .reject)
  else
    (if ε < c.hOld ∧ c.pred ≤ 0 ∧ c.hOld ≤ c.hNew ∧ minRej ≤ c.rej then .restore else .reject)

/-- The verdict is `kRestore` exactly when Eq. (8) fails AND the whole signature holds — the
characterization every F4 statement reads off. (The code writes the (8) test as
`!(h_new <= width)`, `funnel.cpp:63`; `judge` above uses the equivalent positive-condition
form.) -/
theorem judge_eq_restore_iff (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ) (c : Ctx) :
    judge P σ ε minRej τ c = .restore ↔
      ¬ (c.hNew ≤ τ) ∧ ε < c.hOld ∧ c.pred ≤ 0 ∧ c.hOld ≤ c.hNew ∧ minRej ≤ c.rej := by
  unfold judge
  by_cases h8 : c.hNew ≤ τ
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using h8)]
    constructor
    · intro h
      exfalso
      by_cases hsw : P.δ * c.hOld ^ 2 ≤ c.pred
      · rw [ite_eq_left_of_eq_true _ _ (by simpa using hsw)] at h
        by_cases har : σ * c.pred ≤ c.fOld - c.fNew
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using har)] at h; exact Verdict.noConfusion h
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using har)] at h; exact Verdict.noConfusion h
      · rw [ite_eq_right_of_eq_false _ _ (by simpa using hsw)] at h
        by_cases hht : c.hNew ≤ P.β * τ
        · rw [ite_eq_left_of_eq_true _ _ (by simpa using hht)] at h; exact Verdict.noConfusion h
        · rw [ite_eq_right_of_eq_false _ _ (by simpa using hht)] at h; exact Verdict.noConfusion h
    · intro h; exact absurd h8 h.1
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using h8)]
    by_cases hsig : ε < c.hOld ∧ c.pred ≤ 0 ∧ c.hOld ≤ c.hNew ∧ minRej ≤ c.rej
    · rw [ite_eq_left_of_eq_true _ _ (by simpa using hsig)]
      exact ⟨fun _ => ⟨h8, hsig⟩, fun _ => rfl⟩
    · rw [ite_eq_right_of_eq_false _ _ (by simpa using hsig)]
      exact ⟨fun h => Verdict.noConfusion h, fun h => absurd h.2 hsig⟩

/-- **(a) No request without rejections**: below the gate (`rej < minRej`, in particular
`rej = 0` at `minRej = 4`), the judge never returns `kRestore`. -/
theorem no_restore_without_rejections (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ)
    (c : Ctx) (h : c.rej < minRej) : judge P σ ε minRej τ c ≠ .restore := fun hr =>
  absurd ((judge_eq_restore_iff P σ ε minRej τ c).mp hr).2.2.2.2 (not_le.mpr h)

/-- **(b) A request only from a trial that failed Eq. (8)**: `kRestore` implies `h_new > τ` —
the signature can never convert an accepted step (which passed (8)) into a restoration
request. -/
theorem restore_only_outside_funnel (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ) (c : Ctx)
    (h : judge P σ ε minRej τ c = .restore) : τ < c.hNew :=
  not_le.mp ((judge_eq_restore_iff P σ ε minRej τ c).mp h).1

/-- `kRestore` carries the whole signature: (b) infeasible-stationary data `ε < h_old`,
(c) `pred ≤ 0`, (d) `h_old ≤ h_new`, (e) the count at the gate — raising the count can never
CREATE a request from data missing (b)–(d). -/
theorem restore_needs_signature (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ) (c : Ctx)
    (h : judge P σ ε minRej τ c = .restore) :
    ε < c.hOld ∧ c.pred ≤ 0 ∧ c.hOld ≤ c.hNew ∧ minRej ≤ c.rej :=
  ((judge_eq_restore_iff P σ ε minRej τ c).mp h).2

/-- **(c) Monotone in the rejection count**: on the same trial data, if the judge requests
restoration at count `r`, it requests it at every `r' ≥ r` — the gate delays requests on
signature-carrying data (where crossing the threshold does flip reject → restore) and never
manufactures one from data lacking the signature. -/
theorem restore_monotone_in_rejections (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ)
    (c : Ctx) {r' : ℕ} (hr : c.rej ≤ r') (h : judge P σ ε minRej τ c = .restore) :
    judge P σ ε minRej τ { c with rej := r' } = .restore := by
  obtain ⟨h8, hb, hc, hd, he⟩ := (judge_eq_restore_iff P σ ε minRej τ c).mp h
  exact (judge_eq_restore_iff P σ ε minRej τ { c with rej := r' }).mpr
    ⟨h8, hb, hc, hd, le_trans he hr⟩

/-- The verdicts other than the signature's are count-independent: the count is read nowhere
else, so on an (8)-passing trial two counts give the same verdict. -/
theorem verdict_count_independent (P : FunnelParams) (σ ε : ℝ) (minRej : ℕ) (τ : ℝ) (c : Ctx)
    (r' : ℕ) (h8 : c.hNew ≤ τ) :
    judge P σ ε minRej τ { c with rej := r' } = judge P σ ε minRej τ c := by
  unfold judge
  by_cases hsw : P.δ * c.hOld ^ 2 ≤ c.pred <;>
    by_cases har : σ * c.pred ≤ c.fOld - c.fNew <;>
      by_cases hht : c.hNew ≤ P.β * τ <;>
        simp [h8, hsw, har, hht]

/-- **(d) The coupled-constant identity**: with the shrink factor 1/2 (`kTrShrinkFactor`,
`trust_region.h:28`), `(1/2)^r ≤ 1/10 ⟺ r ≥ 4` — the gate `count ≥ 4` is exactly "the radius
has fallen by more than one decimal order since the last accept". A HEURISTIC 16× shrink pin:
it does not establish KLV26 Lemma 5's problem- and iterate-dependent "sufficiently small"
threshold (the C++ header records that threshold as unknown, `funnel.h:123-152`). -/
theorem shrink_four_iff (r : ℕ) : (1 / 2 : ℝ) ^ r ≤ 1 / 10 ↔ 4 ≤ r := by
  constructor
  · intro h
    by_contra hlt
    push Not at hlt
    interval_cases r <;> norm_num at h
  · intro h
    calc (1 / 2 : ℝ) ^ r ≤ (1 / 2 : ℝ) ^ 4 :=
          pow_le_pow_of_le_one (by norm_num) (by norm_num) h
      _ ≤ 1 / 10 := by norm_num

end SqpSignature

end GlobalizationProofs
