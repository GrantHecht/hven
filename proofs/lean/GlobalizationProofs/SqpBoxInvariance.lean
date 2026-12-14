import Mathlib

/-!
# SF-5: box invariance of the funnel measure (sqp-rep F6)

Menu entry SF-5, code pinned at `m8-api-round` @ f651ed1f8. hven SQP's funnel measure is
`h = ‖c_E‖₁ + Σ max(0, c_I⁺)` with NO bound terms; KLV26 assumes bounds-only (NCO) feasibility
of every iterate, hven derives it. The commit-site facts (code hypotheses B1–B5 below, the
sqp-rep A.6 enumeration) are UNPROVED code hypotheses — this module does not define the actual
commit sites or discharge any of B1–B5:

B1. The QP box is HARD: every QP solution satisfies `l ≤ x + p ≤ u` (`sqp_solver.cpp:1201-1206`
    builds the shifted box into the subproblem; the kernels never violate it; the documented
    box-rounding re-projection preserves membership).
B2. The failed-QP offer route requires the trial in-box (`sqp_solver.cpp:11227-11258`; an
    earlier `:1291` anchor was stale — review fix).
B3. The elastic subproblem folds the trust region into the ORIGINAL box only
    (`include/hven/detail/sqp/globalization/elastic.h:182-190` region): elastic steps stay
    in-box.
B4. Restoration carries the box (its phase problem keeps `l ≤ x ≤ u`), and its hand-back is
    box-checked (the resume's box conjunct, `sqp_solver.cpp:8434-8447`).
B5. The start point is projected onto the box before the first major.

The formal content proved here is an invariant-propagation SCHEMA plus the measure identity —
conditional on the unproved C++ audit above:
* `box_run_invariant`: a GENERIC induction over an abstract commit-site family — along any run
  whose every transition is one of the sites, each HYPOTHESIZED to preserve box feasibility
  (the blanket per-site hypothesis is exactly B1–B4, assumed, not proved), from a box-feasible
  start (B5), every committed iterate is box-feasible. A concrete `CommitSite`/driver
  transition type with one proof per constructor is the open follow-up.
* `h_eq_full_on_box`: on box-feasible points the bound-free h equals the bound-including h
  (the box-violation term vanishes), so hven's h is the correct KLV h along every run the
  invariant covers: `hFull x = h x + boxViol x` with `boxViol x = 0` when in-box.
* `boxViol_eq_zero_iff`: the box-violation sum vanishes exactly on box-feasible points (for the
  l1 form `Σ max(0, l−x) + max(0, x−u)`), so the identity is tight: off the box the two
  measures genuinely differ.

The documented box-rounding re-projection (the "up to re-projection" clause in the menu) is a
code hypothesis inside B1 (the installed point is the QP point possibly re-projected, which
preserves membership).
-/

namespace GlobalizationProofs

namespace SqpBoxInvariance

variable {X : Type}

/-- **The invariant-propagation SCHEMA over an ABSTRACT commit-site family** (conditional on
the unproved C++ audit). `sites` is any family of commit relations (intended: ordinary accepted
QP steps, failed-QP trials, elastic trials, SOC trials, zero-step commits, restoration
hand-backs — sqp-rep A.6, not defined here); `hpres` ASSUMES the per-site facts B1–B4: a commit
from a box-feasible iterate lands box-feasible. Conclusion: every iterate of every run built
from the sites is box-feasible. The theorem is the induction only; the audit is the content it
awaits. -/
theorem box_run_invariant {I : Type} (inBox : X → Prop) (sites : I → X → X → Prop)
    (hpres : ∀ i x y, inBox x → sites i x y → inBox y) (seq : ℕ → X)
    (hstep : ∀ k, ∃ i, sites i (seq k) (seq (k + 1))) (h0 : inBox (seq 0)) :
    ∀ k, inBox (seq k) := by
  intro k
  induction k with
  | zero => exact h0
  | succ n ih =>
    obtain ⟨i, hi⟩ := hstep n
    exact hpres i _ _ ih hi

section Measure

/-- The box-violation l1 term for one variable: `max(0, l−x) + max(0, x−u)`. -/
noncomputable def boxViol1 (l u x : ℝ) : ℝ := max 0 (l - x) + max 0 (x - u)

/-- The one-variable violation vanishes exactly on the box (for `l ≤ u`). -/
theorem boxViol1_eq_zero_iff {l u x : ℝ} : boxViol1 l u x = 0 ↔ l ≤ x ∧ x ≤ u := by
  unfold boxViol1
  constructor
  · intro h
    have h1 : max 0 (l - x) = 0 ∧ max 0 (x - u) = 0 := by
      constructor <;> nlinarith [le_max_left (0:ℝ) (l - x), le_max_left (0:ℝ) (x - u),
        le_max_right (0:ℝ) (l - x), le_max_right (0:ℝ) (x - u)]
    constructor
    · nlinarith [le_max_right (0:ℝ) (l - x), h1.1]
    · nlinarith [le_max_right (0:ℝ) (x - u), h1.2]
  · rintro ⟨h1, h2⟩
    rw [max_eq_left (by linarith), max_eq_left (by linarith)]
    ring

/-- **The measure identity**: with `hFull = h + Σ boxViol1` over the bound set, box feasibility
makes the sum vanish, so the bound-free h IS the bound-including h on every iterate the
invariant covers — hven's h is the correct KLV h. -/
theorem h_eq_full_on_box {n : ℕ} (l u x : Fin n → ℝ) (h : ℝ)
    (hin : ∀ j, l j ≤ x j ∧ x j ≤ u j) :
    h + ∑ j, boxViol1 (l j) (u j) (x j) = h := by
  have hz : ∀ j, boxViol1 (l j) (u j) (x j) = 0 := fun j => boxViol1_eq_zero_iff.mpr (hin j)
  rw [Finset.sum_congr rfl (fun j _ => hz j), Finset.sum_const_zero, add_zero]

/-- Off the box the two measures genuinely differ: a point outside its box carries a strictly
positive violation term. -/
theorem boxViol1_pos_of_outside {l u x : ℝ} (h : x < l ∨ u < x) : 0 < boxViol1 l u x := by
  unfold boxViol1
  rcases h with h | h
  · have h1 : max 0 (l - x) = l - x := max_eq_right (by linarith)
    nlinarith [le_max_left (0:ℝ) (x - u)]
  · have h2 : max 0 (x - u) = x - u := max_eq_right (by linarith)
    nlinarith [le_max_left (0:ℝ) (l - x)]

end Measure

end SqpBoxInvariance

end GlobalizationProofs
