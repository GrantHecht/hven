/-
QPD amendments A0-A2: termination of the walk's band accounting, as a small state machine.

This is NOT a model of the walk engine. It models only the per-pass accounting that the design's
termination argument (QPD-AMEND-DESIGN section 2.3, restated by rider R2) rests on: the band's
lifetime budget, R's descent potential, the per-solve rank-repair budget, R's other per-solve
one-shot allowances, and the per-point memory (its event count and its released set).

Every link from this model to the code is a constructor precondition or effect, NAMED in the
docstring of the constructor (h_...), and backed in the repository by a fixture, a mutant or a
Debug assert (listed in the design's section 2.3 table). The theorem assumes nothing else.

THE FALSE L1 PREMISE. Design v3.1 / A2-draft L1 said "each member is released at most once per
point". That holds for the drop releases (a re-entered member is drop-exempt) but NOT for the
dead-end rank repair, which may release a member that already was released and re-entered at the
same point. The model does NOT assume it: `repairRelease` has no `i ∉ rel` precondition, and
`l1_premise_fails` exhibits a run that releases the same member twice at one point.
-/
import Mathlib.Tactic

namespace QpdProofs

/-- The accounting state. -/
structure St where
  /-- band lifetime units left (kBandBudget = 2 (n + mi) at solve start) -/
  B : ℕ
  /-- R's descent potential (abstract; strictly decreased by an unflagged moving pass) -/
  Φ : ℕ
  /-- rank repairs left (kRankRepairBudget = 8 per solve) -/
  R : ℕ
  /-- R's other per-solve one-shot allowances (border retreat, refused-blocker exchange, ...) -/
  O : ℕ
  /-- pt_events at this point -/
  E : ℕ
  /-- members not yet entered at this point -/
  N : ℕ
  /-- members released at this point (kPtReleased) -/
  rel : Finset ℕ
  /-- the closing flag -/
  flag : Bool

/-- One pass of the walk, as the accounting sees it. `Ecap` = 2 (n + mi), `Nmax` = n + mi. -/
inductive Step (Ecap Nmax : ℕ) : St → St → Prop
  /-- h_billed: a CLOSING commit (rho > phi + E) or a flagged pass after the first spends one
  band unit (band_commit / band_pass_top). Whatever else the pass does -- including an ascent
  step, a move that clears the point memory, or a re-pick -- is unconstrained below the budget in
  the measure. Code: band_commit, band_exchange_commit, band_pass_top. Backed by fixtures
  RatioBand.EngineBudgetExhaustion, QpdWalkSeam.BudgetExhaustsOnTheLedger (mutants M1a-19/20). -/
  | billed (s t : St) (hB : 0 < s.B) (hBt : t.B = s.B - 1) (hR : t.R ≤ s.R) (hO : t.O ≤ s.O) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_descent: an UNFLAGGED pass that MOVES strictly decreases R's potential and clears the
  point memory (A2: whether or not a flag was held at its top, the memory clears; an unflagged
  pass is never billed). This is R's premise in R's idealization (exact-arithmetic descent;
  sub-tolerance residuals, including the post-exhaustion open residuals of design risk 3, are
  treated as R treats its own). Code: the pt_clear on a moving step (A2). Backed by
  QpdWalkSeam.ClosingFlagLifetime (mutant M-A2-1). -/
  | move (s t : St) (hΦ : t.Φ < s.Φ) (hB : t.B = s.B) (hR : t.R ≤ s.R) (hO : t.O ≤ s.O)
      (hE : t.E = 0) (hN : t.N = Nmax) (hrel : t.rel = ∅) (hf : s.flag = false) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_repair_budget: a dead-end rank repair spends one of the per-solve repairs and marks its
  release (pt_release: one point event). NO precondition that the member was not released here
  before: this is where L1 fails. Code: rank_repairs_left, pt_release at the repair. Backed by
  the scratch R1 measurements (exhaustion scenario: 8 repairs, then the dead end); fixtures to build. -/
  | repairRelease (s t : St) (i : ℕ) (hR : 0 < s.R) (hRt : t.R = s.R - 1) (hB : t.B = s.B)
      (hΦ : t.Φ = s.Φ) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = insert i s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_drop_once: a drop (drop_worst, or the exchange's leaver) releases a member not released
  at this point (a re-entered member is drop-exempt) and counts one point event. Code: the drop
  exemption, pt_release. -/
  | dropRelease (s t : St) (i : ℕ) (hi : i ∉ s.rel) (hB : t.B = s.B) (hΦ : t.Φ = s.Φ)
      (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = insert i s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_reentry_billed: an add of a member released at this point -- in particular the band's
  free re-pick (an exact tie or a demoted rho <= phi + E) of a member the rank repair just
  released -- is a re-entry and counts one point event. Code: pt_admit. Backed by the
  scratch R1 measurements (reentry_exemptions 13 on the exhaustion scenario); fixtures to build. -/
  | reentry (s t : St) (i : ℕ) (hi : i ∈ s.rel) (hB : t.B = s.B) (hΦ : t.Φ = s.Φ)
      (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E + 1) (hN : t.N = s.N)
      (hrel : t.rel = s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_first_entry: an add of a member not entered at this point (every exit from W at a point
  is a release: the pt_release sites cover drops, the exchange's leaver and the repair). -/
  | firstEntry (s t : St) (hN : 0 < s.N) (hNt : t.N = s.N - 1) (hB : t.B = s.B)
      (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E) (hrel : t.rel = s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_free_no_reentry (THE R1 REMEDY): a FREE band re-pick (an exact tie rho <= phi, or a demoted
  phi < rho <= phi + E; no band unit) never re-enters a member released at this point -- it reverts
  to production's pick j_min -- so it is an add of a member NOT released here, i.e. a first entry.
  Code: band_released_here in band_repick and PassOverScan::next. NOT YET BACKED: the R1 fixtures
  and mutant M-R1-1 (remedy removed) are still to be built (the remedy is a WIP commit). Production's own re-entries and BILLED
  re-picks of released members remain, as `reentry` and `billed`. -/
  | freeRepick (s t : St) (i : ℕ) (hi : i ∉ s.rel) (hN : 0 < s.N) (hNt : t.N = s.N - 1)
      (hB : t.B = s.B) (hΦ : t.Φ = s.Φ) (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E)
      (hrel : t.rel = s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t
  /-- h_one_shot: R's other zero-motion mechanisms each spend a per-solve allowance. -/
  | oneShot (s t : St) (hO : 0 < s.O) (hOt : t.O = s.O - 1) (hB : t.B = s.B) (hΦ : t.Φ = s.Φ)
      (hR : t.R = s.R) (hE : t.E = s.E) (hN : t.N = s.N) (hrel : t.rel = s.rel) :
      s.E ≤ Ecap → Step Ecap Nmax s t

/-- The explicit measure, lexicographic: (B, Φ, R, O, Ecap + 1 - E, N). -/
def μ (Ecap : ℕ) (s : St) : ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ ×ₗ ℕ :=
  toLex (s.B, toLex (s.Φ, toLex (s.R, toLex (s.O, toLex (Ecap + 1 - s.E, s.N)))))

/-- Every pass strictly decreases the measure. -/
theorem step_decreases {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax s t) :
    μ Ecap t < μ Ecap s := by
  cases h <;> simp only [μ, Prod.Lex.toLex_lt_toLex] <;> omega

/-- TERMINATION. There is no infinite run: the reversed step relation is well-founded. A run
therefore stops, and it stops only where no constructor applies -- a natural exit of the walk, or
the zero-motion cap (every constructor needs E <= Ecap; pt_events > 2 (n + mi) ends the solve).
The minor cap is not used. -/
theorem step_wf (Ecap Nmax : ℕ) : WellFounded (fun t s => Step Ecap Nmax s t) :=
  Subrelation.wf (fun h => step_decreases h) (InvImage.wf (μ Ecap) wellFounded_lt)

/-- The billed passes (closing commits + flagged passes after the first) of any run number at
most the starting budget: the measure's first component only decreases, by one per billed pass. -/
theorem B_monotone {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax s t) : t.B ≤ s.B := by
  cases h <;> omega

/-- The explicit bound on a zero-motion stretch: a pass that is neither billed nor moving
decreases nu = R + O + (Ecap + 1 - E) + N by at least one, and none increases it; so the passes
at one point with no billed pass among them number at most R + O + Ecap + 1 + Nmax. -/
def ν (Ecap : ℕ) (s : St) : ℕ := s.R + s.O + (Ecap + 1 - s.E) + s.N

theorem zero_motion_decreases {Ecap Nmax : ℕ} {s t : St} (h : Step Ecap Nmax s t)
    (hnb : t.B = s.B) (hnm : t.Φ = s.Φ) : ν Ecap t < ν Ecap s := by
  unfold ν
  cases h <;> omega

/-- THE FALSE L1 PREMISE ("each member is released at most once per point"), refuted in the
model. A run the model admits: repair-release member 4, re-enter it (the free re-pick), repair-release
it again -- all at one point, with no band unit spent. Member 4 is released twice at one point. -/
theorem l1_premise_fails :
    let s0 : St := ⟨0, 0, 2, 0, 0, 0, ∅, false⟩
    let s1 : St := ⟨0, 0, 1, 0, 1, 0, {4}, false⟩
    let s2 : St := ⟨0, 0, 1, 0, 2, 0, {4}, false⟩
    let s3 : St := ⟨0, 0, 0, 0, 3, 0, {4}, false⟩
    Step 24 12 s0 s1 ∧ Step 24 12 s1 s2 ∧ Step 24 12 s2 s3 ∧ 4 ∈ s2.rel := by
  refine ⟨?_, ?_, ?_, by simp⟩
  · exact Step.repairRelease _ _ 4 (by decide) rfl rfl rfl rfl rfl rfl (by simp) (by decide)
  · exact Step.reentry _ _ 4 (by simp) rfl rfl rfl rfl rfl rfl rfl (by decide)
  · exact Step.repairRelease _ _ 4 (by decide) rfl rfl rfl rfl rfl rfl (by simp) (by decide)


/-- Under the remedy a free re-pick never re-enters: every `freeRepick` step adds a member that was
not released at this point (immediate from the constructor; stated for the record). -/
theorem free_repick_not_reentry {Ecap Nmax : ℕ} {s t : St} {i : ℕ}
    (hi : i ∉ s.rel) (hN : 0 < s.N) (hNt : t.N = s.N - 1) (hB : t.B = s.B) (hΦ : t.Φ = s.Φ)
    (hR : t.R = s.R) (hO : t.O = s.O) (hE : t.E = s.E) (hrel : t.rel = s.rel) (hc : s.E ≤ Ecap) :
    Step Ecap Nmax s t ∧ i ∉ s.rel :=
  ⟨Step.freeRepick s t i hi hN hNt hB hΦ hR hO hE hrel hc, hi⟩

end QpdProofs
