import Mathlib

/-!
# IM-1: the classic-merit acceptance admits a 2-cycle (strat Q11)

Menu entry IM-1 (`proofs/lean/notes/globalization-menu.md` §11). Code pinned at `m8-api-round`
@ f651ed1f8: `ClassicMeritAcceptance`, `src/ipm/ipm_solver_globalization.cpp:255-506`. The
shipped l1 variant (`ls_l1`, `:350-410`) accepts a trial iff

    LangTest < LangInit  OR  secondary_accept(...)                        (:391)

with `LangTest/LangInit = f + barrier + Σ|λ_i||c_i| + ‖c‖²·sc` (`compute_penalties` `:255-259`:
`l1 = |λ|·|c|`, `l2 = ‖c‖²` — the SQUARED norm — `linf = ‖c‖_∞`; scale
`sc = 0.1 + |vv − cv|/init.l2`, or `1.0` when `init.l2 = 0`, `:361-363` — in every case
`sc ≥ 0.1`), and the hven-original SECONDARY rule (`secondary_accept`, `:261-265`):

    ptest < prim_obj  AND  (test.l2 < init.l2  OR  test.linf < init.linf)

— no sufficient-decrease margin anywhere, and the secondary disjunction mixes two infeasibility
norms. **Q11's claim, PROVED here at RULE LEVEL: the acceptance RELATION admits a 2-cycle (a
non-well-foundedness witness).** With smooth (affine) `f` and `c` on ℝ — `f(t) = t/100`,
`c(t) = (3 + 3t/2, 4 − 4t)`, two equality rows, no inequalities (so no barrier/slack terms),
`λ = 0` (so the `l1` penalty vanishes) — the two points `x = 0`, `x′ = 1` satisfy
`ACC(x, x′) ∧ ACC(x′, x)`:

* `x → x′` fires the MERIT arm for EVERY scale `sc ≥ 0.1` (both code branches):
  `‖c‖²` falls `25 → 20.25` while `f` rises only `0 → 0.01`, so
  `f + sc·‖c‖²` strictly falls whenever `sc > 1/475`;
* `x′ → x` fires the SECONDARY arm, scale-free: `f` falls (`0.01 → 0`) and `‖c‖_∞` falls
  (`4.5 → 4`) — while `‖c‖²` RISES (`20.25 → 25`): the two norms of the secondary OR move in
  opposite directions, which is exactly what lets the pair cycle.

So the alternating sequence `x, x′, x, x′, …` is an infinite run of the acceptance RELATION
with no measure decreasing monotonically — the rule-level retire rationale the menu assigns
(the value is already a retire candidate gated on tycho's pin). **Classification: RULE-LEVEL,
not a shipped solver run** — the theorem supplies the offers `0 → 1` and `1 → 0` as arbitrary
trials with `λ = 0` at both ends; Newton/KKT direction generation, multiplier evolution and the
line-search ray are not modelled, so nothing shows the shipped KKT solve generates these
alternating directions. Each proposed transition WOULD be accepted by the shipped predicate;
a solver-reachability claim would additionally need the direction and multiplier dynamics.
`secondary_not_cyclic` sharpens it: the
secondary arm ALONE cannot 2-cycle (its objective comparison is antisymmetric), so any 2-cycle
necessarily mixes the merit arm with the secondary arm — the defect is the DISJUNCTION, not
either test in isolation.

## Code hypotheses

M1. The acceptance transcription above (`:391`, `:261-265`, `:255-259`, `:361-363`); the
    instance's slice: two equality rows, no inequality slacks (barrier terms vanish), `λ = 0`
    at both points (the l1 penalty term vanishes; multipliers enter `compute_penalties` only
    through `|λ|`).
M2. The merit arm compares `LangInit` at the current iterate against `LangTest` at the trial
    with the CURRENT iterate's scale `sc`; the theorem quantifies over every `sc ≥ 0.1`, which
    covers both code branches (`0.1 + nonneg` and `1.0`), so no step-data modelling is needed.
M3. Exact arithmetic.
-/

namespace GlobalizationProofs

namespace IpmClassicMerit

/-- The instance's objective: `f(t) = t/100` (affine, hence C^∞). -/
noncomputable def f (t : ℝ) : ℝ := t / 100

/-- First equality residual: `c₁(t) = 3 + 3t/2`. -/
noncomputable def c1 (t : ℝ) : ℝ := 3 + 3 * t / 2

/-- Second equality residual: `c₂(t) = 4 − 4t`. -/
noncomputable def c2 (t : ℝ) : ℝ := 4 - 4 * t

/-- `compute_penalties`' `l2_`: the SQUARED residual norm `‖c‖²` (`squaredNorm`, `:257`). -/
noncomputable def l2 (t : ℝ) : ℝ := c1 t ^ 2 + c2 t ^ 2

/-- `compute_penalties`' `linf_`: `‖c‖_∞` (`:258`). -/
noncomputable def linf (t : ℝ) : ℝ := max |c1 t| |c2 t|

/-- The shipped l1-variant acceptance (`:391`) on the instance's slice (M1: `λ = 0`, no
slacks): merit arm `f + sc·‖c‖²` strictly decreasing, OR the secondary rule (`:261-265`)
`f` decreasing AND (`‖c‖²` decreasing OR `‖c‖_∞` decreasing). -/
def ACC (sc x y : ℝ) : Prop :=
  f y + sc * l2 y < f x + sc * l2 x ∨
    (f y < f x ∧ (l2 y < l2 x ∨ linf y < linf x))

/-- The instance's values, computed once. -/
theorem instance_values :
    f 0 = 0 ∧ f 1 = 1 / 100 ∧ l2 0 = 25 ∧ l2 1 = 81 / 4 ∧ linf 0 = 4 ∧ linf 1 = 9 / 2 := by
  refine ⟨by norm_num [f], by norm_num [f], by norm_num [l2, c1, c2], by norm_num [l2, c1, c2],
    ?_, ?_⟩
  · show max |(3 : ℝ) + 3 * 0 / 2| |4 - 4 * 0| = 4
    rw [show |(3 : ℝ) + 3 * 0 / 2| = 3 by rw [abs_of_pos] <;> norm_num,
      show |(4 : ℝ) - 4 * 0| = 4 by rw [abs_of_pos] <;> norm_num]
    norm_num
  · show max |(3 : ℝ) + 3 * 1 / 2| |4 - 4 * 1| = 9 / 2
    rw [show |(3 : ℝ) + 3 * 1 / 2| = 9 / 2 by rw [abs_of_pos] <;> norm_num,
      show |(4 : ℝ) - 4 * 1| = 0 by rw [abs_of_nonneg] <;> norm_num]
    norm_num

/-- **IM-1 / Q11: the 2-cycle in the acceptance RELATION (rule-level).** For every merit scale
`sA ≥ 0.1` (both code branches of `sc`) and EVERY scale `sB` (the return direction never reads
it): `ACC(0, 1) ∧ ACC(1, 0)` with `0 ≠ 1`. Forward: the merit arm (`‖c‖²` falls 25 → 20.25
against a 0.01 objective rise). Back: the secondary arm (`f` falls 0.01 → 0 and `‖c‖_∞` falls
4.5 → 4, while `‖c‖²` RISES). The shipped disjunction is not well-founded as a relation:
`0, 1, 0, 1, …` is an infinite accepted run OF THE RELATION. No shipped solver run is
exhibited: the direction/multiplier dynamics that would have to produce these offers are not
modelled (M1). -/
theorem classic_merit_two_cycle {sA : ℝ} (hsA : 1 / 10 ≤ sA) (sB : ℝ) :
    ACC sA 0 1 ∧ ACC sB 1 0 ∧ (0 : ℝ) ≠ 1 := by
  obtain ⟨h1, h2, h3, h4, h5, h6⟩ := instance_values
  refine ⟨Or.inl ?_, Or.inr ⟨?_, Or.inr ?_⟩, by norm_num⟩
  · rw [h1, h2, h3, h4]; nlinarith
  · rw [h1, h2]; norm_num
  · rw [h5, h6]; norm_num

/-- **The secondary arm alone cannot 2-cycle**: its objective comparison is antisymmetric. So
any 2-cycle of the shipped acceptance necessarily mixes the merit arm with the secondary arm —
the defect is the DISJUNCTION of the two tests, not either test alone. -/
theorem secondary_not_cyclic {fx fy l2x l2y lix liy : ℝ}
    (hA : fy < fx ∧ (l2y < l2x ∨ liy < lix)) (hB : fx < fy ∧ (l2x < l2y ∨ lix < liy)) :
    False := absurd hB.1 (not_lt.mpr hA.1.le)

end IpmClassicMerit

end GlobalizationProofs
