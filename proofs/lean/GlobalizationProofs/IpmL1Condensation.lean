import Mathlib

/-!
# IR-5: condensed l1 restoration — the block-elimination step identity (ipm-rep #37 / C.8)

Code pinned at `m8-api-round` @ f651ed1f8:
`include/hven/detail/ipm/globalization/l1_restoration.h:60-125` (the reformulation and the
disclosed deviations (a)–(f)); `src/ipm/ipm_solver_globalization.cpp:2628-2633`
(`update_pivots`: pivot = `n/z_n + p/z_p`), `:2708-2726` (`condensed_residuals`:
`r̃ = (c+n−p) + μ/z_n − (n/z_n)(ρ+y) − μ/z_p + (p/z_p)(ρ−y)`), `:2754-2784`
(`recover_elastic_steps`: `Δn = μ/z_n − (n/z_n)(ρ+y) − (n/z_n)Δy`,
`Δp = μ/z_p − (p/z_p)(ρ−y) + (p/z_p)Δy`, `Δz_n = Δy + ρ + y − z_n`,
`Δz_p = −Δy + ρ − y − z_p`). Published reference: WB06 §3.3's explicit elastic reformulation
[held] — IPOPT solves a separate nested instance with (n, p, z_n, z_p) as real variables.

The relaxed row is `c + n − p = 0`, `n, p ≥ 0`, objective `ρ·Σ(n+p)` plus barrier `−μ ln n −
μ ln p` plus the proximal term (on x only). The ENLARGED per-row Newton system, with `y` the
row multiplier and `A` the x-block's contribution (`aᵀΔx`) to the linearized row:

* (E1) row:      `A + Δn − Δp = −(c + n − p)`
* (E2) n-compl:  `z_n·Δn + n·Δz_n = μ − n·z_n`
* (E3) p-compl:  `z_p·Δp + p·Δz_p = μ − p·z_p`
* (E4) n-stat:   `Δy − Δz_n = −(ρ + y − z_n)`
* (E5) p-stat:   `−Δy − Δz_p = −(ρ − y − z_p)`

Elastic groups of different rows never couple (each row owns its own (n, p, z_n, z_p)), so the
scalar per-row identity IS the block identity. Proved, in exact arithmetic:

* `pivot_pos`: the pivot `n/z_n + p/z_p` is positive (the seam negates it into the (y,y)
  diagonal);
* `recovered_satisfy_eliminated`: the shipped recovery formulas satisfy (E2)–(E5) for EVERY
  `Δy` — the eliminated equations are honored exactly, whatever the condensed solve returns;
* `eliminated_forces_recovery`: conversely (E2)–(E5) FORCE the recovery formulas (`z_n, z_p ≠
  0`) — the elimination is invertible, the recovered steps are the unique consistent ones;
* `condensed_iff_row`: with the recovered `Δn, Δp`, the enlarged row equation (E1) holds IFF
  the condensed row equation `A − pivot·Δy = −r̃` holds — the shipped pivot and `r̃` are
  algebraically exact;
* `step_identity` (C.8, per-row): `(A, Δy)` satisfies the condensed row equation IFF there
  exist elastic steps — necessarily the recovered ones — making the full enlarged ROW system
  (E1)–(E5) hold. **Scope: the LOCAL row Schur-complement formulas are algebraically exact at
  the same state and μ** (one row, abstract scalar `A`). The full x/y vector-system
  projected-step identity is one lifting step beyond this lemma (not proved); and a full-run
  divergence — STEENBRD's 116.7× objective miss included — is NOT diagnosed from this lemma:
  trajectories also differ through initialization, barrier schedules, regularization, line
  search and the documented restoration deviations, on top of floating-point (the conditioning
  asymmetry in deviation (a), the pivot growing like 1/μ). STEENBRD stays empirical and gates
  the 0.2.0 decision.

## Code hypotheses

C1. The transcription: (E1)–(E5) are the enlarged system's elastic rows (WB06 §3.3 with hven's
    one-row-at-a-time grouping); the shipped formulas are as cited above. The x-block equations
    are IDENTICAL in both systems (the elimination touches only elastic rows), so `A` may be
    abstracted as the x-contribution.
C2. Interior iterates: `n, p, z_n, z_p > 0` (the fraction-to-boundary caps keep them so —
    `n, p` on the primal leg, `z_n, z_p` on the dual leg, `l1_restoration.h:85-86`).
C3. Exact arithmetic (the identity's content is precisely that divergence is FP-only).
-/

namespace GlobalizationProofs

namespace IpmL1Condensation

variable {n p zn zp μ ρ y A dy c : ℝ}

/-- The shipped recovery (`recover_elastic_steps`). -/
noncomputable def dnRec (μ ρ y zn n dy : ℝ) : ℝ := μ / zn - n / zn * (ρ + y) - n / zn * dy

noncomputable def dpRec (μ ρ y zp p dy : ℝ) : ℝ := μ / zp - p / zp * (ρ - y) + p / zp * dy

def dznRec (ρ y zn dy : ℝ) : ℝ := dy + ρ + y - zn

def dzpRec (ρ y zp dy : ℝ) : ℝ := -dy + ρ - y - zp

/-- The shipped pivot (`update_pivots`). -/
noncomputable def pivot (n p zn zp : ℝ) : ℝ := n / zn + p / zp

/-- The shipped condensed row RHS (`condensed_residuals`). -/
noncomputable def rtilde (μ ρ c n p zn zp y : ℝ) : ℝ :=
  (c + n - p) + μ / zn - n / zn * (ρ + y) - μ / zp + p / zp * (ρ - y)

/-- The pivot is positive on interior iterates (C2) — the seam's negation puts `−pivot` on the
(y,y) diagonal. -/
theorem pivot_pos (hn : 0 < n) (hp : 0 < p) (hzn : 0 < zn) (hzp : 0 < zp) :
    0 < pivot n p zn zp :=
  add_pos (div_pos hn hzn) (div_pos hp hzp)

/-- **The recovered steps satisfy every eliminated equation** (E2)–(E5), for every `Δy` the
condensed solve may return. -/
theorem recovered_satisfy_eliminated (hzn : zn ≠ 0) (hzp : zp ≠ 0) (μ ρ y n p dy : ℝ) :
    zn * dnRec μ ρ y zn n dy + n * dznRec ρ y zn dy = μ - n * zn ∧
    zp * dpRec μ ρ y zp p dy + p * dzpRec ρ y zp dy = μ - p * zp ∧
    dy - dznRec ρ y zn dy = -(ρ + y - zn) ∧
    -dy - dzpRec ρ y zp dy = -(ρ - y - zp) := by
  unfold dnRec dpRec dznRec dzpRec
  refine ⟨?_, ?_, by ring, by ring⟩
  · field_simp
    ring
  · field_simp
    ring

/-- **The eliminated equations force the recovery**: any elastic steps satisfying (E2)–(E5)
equal the shipped formulas — the elimination is invertible on interior iterates, so the
recovered steps are the UNIQUE consistent completion of the condensed solve's `(Δx, Δy)`. -/
theorem eliminated_forces_recovery (hzn : zn ≠ 0) (hzp : zp ≠ 0)
    {dn dp dzn dzp : ℝ}
    (hE2 : zn * dn + n * dzn = μ - n * zn)
    (hE3 : zp * dp + p * dzp = μ - p * zp)
    (hE4 : dy - dzn = -(ρ + y - zn))
    (hE5 : -dy - dzp = -(ρ - y - zp)) :
    dn = dnRec μ ρ y zn n dy ∧ dp = dpRec μ ρ y zp p dy ∧
      dzn = dznRec ρ y zn dy ∧ dzp = dzpRec ρ y zp dy := by
  have hdzn : dzn = dznRec ρ y zn dy := by unfold dznRec; linarith
  have hdzp : dzp = dzpRec ρ y zp dy := by unfold dzpRec; linarith
  subst hdzn hdzp
  refine ⟨?_, ?_, rfl, rfl⟩
  · have hdn : zn * dn = μ - n * zn - n * dznRec ρ y zn dy := by linarith
    unfold dznRec at hdn
    unfold dnRec
    field_simp [hzn]
    linarith [hdn]
  · have hdp : zp * dp = μ - p * zp - p * dzpRec ρ y zp dy := by linarith
    unfold dzpRec at hdp
    unfold dpRec
    field_simp [hzp]
    linarith [hdp]

/-- **The condensed row equation is the enlarged row equation**, after substituting the
recovered `Δn, Δp`: `A + Δn − Δp = −(c + n − p)` ⟺ `A − pivot·Δy = −r̃` — the shipped pivot
and condensed RHS are algebraically exact. -/
theorem condensed_iff_row :
    (A + dnRec μ ρ y zn n dy - dpRec μ ρ y zp p dy = -(c + n - p)) ↔
      (A - pivot n p zn zp * dy = -rtilde μ ρ c n p zn zp y) := by
  unfold dnRec dpRec pivot rtilde
  constructor <;> intro h <;> nlinarith [h]

/-- **C.8, the per-row step identity**: `(A, Δy)` satisfies the condensed row equation IFF
there exist elastic steps — necessarily the recovered ones (`eliminated_forces_recovery`) —
completing it to a solution of the full enlarged ROW system (E1)–(E5). Scope: ONE row and an
abstract scalar `A` — the LOCAL row Schur-complement formulas are algebraically exact at the
same state and μ. The full x/y VECTOR system's projected-step identity is one lifting step
beyond this lemma and is not proved here; and a full-RUN divergence between the two algorithms
(STEENBRD's included) is NOT diagnosed from this lemma alone — whole trajectories also differ
through initialization, barrier schedules, regularization, line search and the documented
restoration deviations. -/
theorem step_identity (hzn : zn ≠ 0) (hzp : zp ≠ 0) (μ ρ y c n p A dy : ℝ) :
    (A - pivot n p zn zp * dy = -rtilde μ ρ c n p zn zp y) ↔
      ∃ dn dp dzn dzp : ℝ,
        (A + dn - dp = -(c + n - p)) ∧
        (zn * dn + n * dzn = μ - n * zn) ∧
        (zp * dp + p * dzp = μ - p * zp) ∧
        (dy - dzn = -(ρ + y - zn)) ∧
        (-dy - dzp = -(ρ - y - zp)) := by
  constructor
  · intro h
    obtain ⟨h2, h3, h4, h5⟩ := recovered_satisfy_eliminated hzn hzp μ ρ y n p dy
    exact ⟨dnRec μ ρ y zn n dy, dpRec μ ρ y zp p dy, dznRec ρ y zn dy, dzpRec ρ y zp dy,
      condensed_iff_row.mpr h, h2, h3, h4, h5⟩
  · rintro ⟨dn, dp, dzn, dzp, h1, h2, h3, h4, h5⟩
    obtain ⟨hdn, hdp, -, -⟩ := eliminated_forces_recovery hzn hzp h2 h3 h4 h5
    rw [hdn, hdp] at h1
    exact condensed_iff_row.mp h1

end IpmL1Condensation

end GlobalizationProofs
