import Mathlib

/-!
# IC-3: the two-sided slack reset vs the progress measures (prove-or-refute)

Menu entry IC-3 (`proofs/lean/notes/globalization-menu.md` §7; ipm-rep #17/#31 / C.4). Code
pinned at `m8-api-round` @ f651ed1f8: `apply_reset_slacks`
(`include/hven/detail/barrier/barrier_math.h:35-55`), run on EVERY trial — the θ the filter, the
funnel, the recovery chain and termination see is the post-reset residual. Per component, with
`r = neg_slack_reset > 0`, raw inequality residual `g = FXI[i]`, stored slack `s = S[i]`:

* `s < r` clamps the LOCAL copy of `s` to `r` (the stored `S[i]` is NOT written on this branch);
* `g < 0`: the measured residual is set to `0` and the stored slack is RESET to
  `max(|g|, r)` — DOWNWARD whenever `s > max(|g|, r)` (the half with no precedent);
* `g ≥ 0`: the measured residual becomes `g + max(s, r)`; the stored slack is unchanged.

Published reference: WMNO06 §3.3 (3.13) resets UPWARD only, justified by "may only cause the
merit function to decrease further" [held]; WB05 Lemma 3 (27a) is the trial-residual contraction
`θ(x_k(α)) ≤ (1−α)θ(x_k) + O(α²)` [held].

## Verdicts (the prove-or-refute asked by C.4)

**(ii) REFUTED, as the menu expected — SHIPPED-BEHAVIOUR** (at the shipped floor `r = 1e−12`,
`ipm_options.h:345-346`, the inputs `μ > 0`, `g = −1`, stored `s = 2` take the shipped downward
branch; the path runs on every trial, e.g. `ipm_solver_globalization.cpp:316-318`) —
`reset_raises_barrier`: a downward reset strictly RAISES the barrier merit `φ_μ` (its
`−μ ln s_i` term grows as `s_i` falls), by exactly `μ·ln(s/(−g)) > 0`, for every `μ > 0` and
every component in the shipped downward branch (`g < 0`, `r ≤ −g < s`); `x` and every other
component are untouched, so the full `φ_μ = f − μ Σ ln s_i` rises by the same amount. The same
reset sets that component's measured residual to 0 (`reset_exact_zero`), so the two-sided reset
trades the infeasibility measure DOWN for the merit measure UP on the same trial — exactly the
cross-contamination WMNO06's upward-only rule is justified to avoid, and the formal retire
rationale for the downward half. `upward_reset_barrier_monotone` proves WMNO06 (3.13)'s own
justification (an upward reset never raises the barrier term) — the CONFORM candidate's GUARD
only: it does not define the concrete replacement rule nor prove the resulting measured
residual is the stored state's; a concrete `upwardReset` definition plus a residual/state
theorem is still needed before the whole code change counts as proved.

**(i) SPLIT, with the boundary made exact.** Above the floor the reset is measure-exact and
non-increasing, so a (27a)-type bound transfers:
* `reset_exact_normal` (`g ≥ 0`, `s ≥ r`): measured = true residual `g + s`, state unchanged;
* `reset_exact_zero` (`g < 0`, `−g ≥ r`): measured `0` = the TRUE residual of the post-reset
  state (`g + s' = 0`: the reset moves the slack onto the slacked manifold);
* `reset_measured_le` (`s ≥ r`): the measured residual's magnitude never exceeds the unreset
  `|g + s|` — θ_R ≤ θ componentwise, so a (27a) bound on the unreset trial θ bounds the
  post-reset trial θ.
At the floor the measured θ_R is NOT the violation of ANY stored state — (27a), a statement
relating states, cannot transfer there:
* `reset_zero_misreport` (`−r < g < 0`): measured `0`, but the post-reset state's true residual
  is `g + r > 0` (under-report by exactly `r + g`);
* `reset_clamp_misreport` (`g ≥ 0`, `s < r`): measured `g + r`, but the stored state's true
  residual is `g + s < g + r` (over-report by exactly `r − s`).

## Code hypotheses

J1. The component model transcribes `apply_reset_slacks` exactly (branch order: local clamp,
    then the `g < 0` test; `S[i]` written only on the `g < 0` branch) — `barrier_math.h:40-55`.
J2. θ is the l1 sum of the measured residuals' magnitudes and `φ_μ`'s barrier part is
    `−μ Σ ln S[i]` over the stored slacks; `f` does not read `s` (so a slack-only change moves
    `φ_μ` by the barrier term alone).
J3. `neg_slack_reset > 0` and stored slacks are positive (interiority; IC-5's Q2 covers the
    step rules that maintain it).
J4. Exact arithmetic (IEEE not modelled).
-/

namespace GlobalizationProofs

namespace IpmSlackReset

open Real

/-- One component of the shipped reset (`barrier_math.h:40-55`): from floor `r`, raw residual
`g` and stored slack `s`, the pair (measured residual, stored slack after the call). -/
noncomputable def resetSlack (r g s : ℝ) : ℝ × ℝ :=
  if g < 0 then (0, max (-g) r) else (g + max s r, s)

/-- Normal branch above the floor (`g ≥ 0`, `s ≥ r`): the reset is the identity — the measured
residual is the true residual `g + s` and the stored slack is unchanged. -/
theorem reset_exact_normal {r g s : ℝ} (hg : 0 ≤ g) (hs : r ≤ s) :
    resetSlack r g s = (g + s, s) := by
  unfold resetSlack
  rw [ite_eq_right_of_eq_false _ _ (by simpa using not_lt.mpr hg), max_eq_left hs]

/-- Zeroing branch above the floor (`g < 0`, `−g ≥ r`): the measured residual `0` IS the true
residual of the post-reset state — the reset moves the slack onto the slacked manifold
(`g + s' = 0`). -/
theorem reset_exact_zero {r g s : ℝ} (hg : g < 0) (hr : r ≤ -g) :
    (resetSlack r g s).1 = 0 ∧ g + (resetSlack r g s).2 = 0 := by
  unfold resetSlack
  rw [ite_eq_left_of_eq_true _ _ (by simpa using hg), max_eq_left hr]
  constructor <;> simp

/-- **Misreport 1 (under-report), the zeroing branch at the floor** (`−r < g < 0`): the measured
residual is `0`, but the post-reset state's true residual is `g + r > 0`. The measured θ_R is
the violation of no stored state, so a (27a)-type statement about states does not transfer. -/
theorem reset_zero_misreport {r g s : ℝ} (hg : g < 0) (hgr : -r < g) :
    (resetSlack r g s).1 = 0 ∧ 0 < g + (resetSlack r g s).2 ∧
      g + (resetSlack r g s).2 = g + r := by
  unfold resetSlack
  rw [ite_eq_left_of_eq_true _ _ (by simpa using hg), max_eq_right (by linarith : -g ≤ r)]
  refine ⟨rfl, by simpa using by linarith, rfl⟩

/-- **Misreport 2 (over-report), the clamp branch** (`g ≥ 0`, `s < r`): the measured residual is
`g + r`, but the stored slack is still `s`, whose true residual `g + s` is strictly smaller. -/
theorem reset_clamp_misreport {r g s : ℝ} (hg : 0 ≤ g) (hs : s < r) :
    (resetSlack r g s).1 = g + r ∧ (resetSlack r g s).2 = s ∧
      g + s < (resetSlack r g s).1 := by
  unfold resetSlack
  rw [ite_eq_right_of_eq_false _ _ (by simpa using not_lt.mpr hg), max_eq_right hs.le]
  exact ⟨rfl, rfl, by simpa using hs⟩

/-- **Above the floor the reset never raises the measured infeasibility**: for `s ≥ r > 0` the
measured residual's magnitude is at most the unreset `|g + s|` (the zeroing branch zeroes it,
the normal branch keeps it). Summed, θ_R ≤ θ: any (27a)-type upper bound on the unreset trial θ
bounds the post-reset trial θ. -/
theorem reset_measured_le {r g s : ℝ} (_hr : 0 < r) (hs : r ≤ s) :
    |(resetSlack r g s).1| ≤ |g + s| := by
  unfold resetSlack
  rcases lt_or_ge g 0 with hg | hg
  · rw [ite_eq_left_of_eq_true _ _ (by simpa using hg)]; simp
  · rw [ite_eq_right_of_eq_false _ _ (by simpa using not_lt.mpr hg), max_eq_left hs]

/-- **IC-3 (ii), REFUTED as expected: a downward reset strictly raises `φ_μ`.** On the shipped
downward branch (`g < 0`, `r ≤ −g < s`) the stored slack falls from `s` to `−g`, and the barrier
term rises by exactly `μ·(ln s − ln(−g)) > 0` for every `μ > 0`. With `x` and the other
components untouched, `φ_μ = f − μ Σ ln s_i` rises by the same amount — while the SAME reset
sets this component's measured residual to 0 (`reset_exact_zero`): merit up, infeasibility
measure down, on one trial. **SHIPPED-BEHAVIOUR**: at the shipped floor `r = 1e−12`
(`ipm_options.h:345-346`), the inputs `μ > 0`, `g = −1`, stored `s = 2` take the shipped
downward branch, and the path runs on every trial (e.g.
`ipm_solver_globalization.cpp:316-318`). Stated against the shipped formulas; the shipped
default floor only needs `0 < r`. -/
theorem reset_raises_barrier {μ r g s : ℝ} (hμ : 0 < μ) (hg : g < 0) (hr : r ≤ -g)
    (hs : -g < s) :
    (resetSlack r g s).2 < s ∧
      -μ * Real.log s < -μ * Real.log (resetSlack r g s).2 ∧
      (-μ * Real.log (resetSlack r g s).2) - (-μ * Real.log s) =
        μ * (Real.log s - Real.log (-g)) ∧
      0 < μ * (Real.log s - Real.log (-g)) := by
  have hgpos : 0 < -g := by linarith
  have hslack : (resetSlack r g s).2 = -g := by
    unfold resetSlack; rw [ite_eq_left_of_eq_true _ _ (by simpa using hg), max_eq_left hr]
  have hlog : Real.log (-g) < Real.log s := Real.log_lt_log hgpos hs
  rw [hslack]
  refine ⟨hs, ?_, by ring, ?_⟩
  · nlinarith
  · nlinarith

/-- **WMNO06's own justification, proved — the CONFORM candidate's GUARD, and only that**
(WMNO06 (3.13), p.399): an UPWARD-only reset (`s' ≥ s`) never raises the barrier term
(`−μ ln` is non-increasing), for every `μ ≥ 0`. It licenses the barrier-monotonicity guard of
an upward-only implementation — it does NOT define the concrete replacement rule, nor prove
that the resulting measured residual is the residual of the stored state; a concrete
`upwardReset` definition plus a residual/state theorem is still needed before the whole code
change counts as proved. -/
theorem upward_reset_barrier_monotone {μ s s' : ℝ} (hμ : 0 ≤ μ) (hs : 0 < s) (hup : s ≤ s') :
    -μ * Real.log s' ≤ -μ * Real.log s := by
  have := Real.log_le_log hs hup
  nlinarith

end IpmSlackReset

end GlobalizationProofs
